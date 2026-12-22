// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

#include "supabase_lobby.h"

#import <CommonCrypto/CommonDigest.h>
#import <Foundation/Foundation.h>
#import <Security/Security.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <string.h>

enum { HEARTBEAT_SECONDS = 20, SILENT_SECONDS = 45, WAITING_MAX = 512 };

static NSString * const LobbyTopic = @"realtime:ra2-lobby-1";

@interface RA2LobbySocket : NSObject <NSURLSessionWebSocketDelegate> {
	@public
	std::mutex Lock;
	std::deque<RA2LobbyMessage> Waiting;
	std::atomic<bool> Open;
	unsigned int ID;
}
- (instancetype)initWithURL:(NSURL *)url;
- (void)setTopics:(NSSet<NSString *> *)topics;
- (void)sendTopic:(NSString *)topic payload:(NSDictionary *)payload;
- (void)stop;
@end

// Everything but Lock, Waiting and Open is used only on Queue.
@implementation RA2LobbySocket {
	dispatch_queue_t Queue;
	NSURL * Address;
	NSURLSession * Session;
	NSURLSessionWebSocketTask * Task;
	dispatch_source_t Timer;
	NSSet<NSString *> * Wanted;
	NSMutableDictionary<NSString *, NSNumber *> * Joined;
	NSUInteger Reference;
	NSUInteger Ticks;
	NSUInteger LastHeard;
	BOOL Up;
	BOOL Stopped;
}

- (instancetype)initWithURL:(NSURL *)url
{
	self = [super init];
	Open = false;
	Address = url;
	Queue = dispatch_queue_create("ra2.lobby", DISPATCH_QUEUE_SERIAL);
	Wanted = [NSSet setWithObject:LobbyTopic];
	Joined = [NSMutableDictionary dictionary];
	NSOperationQueue * operations = [[NSOperationQueue alloc] init];
	operations.underlyingQueue = Queue;
	operations.maxConcurrentOperationCount = 1;
	Session = [NSURLSession sessionWithConfiguration:[NSURLSessionConfiguration ephemeralSessionConfiguration] delegate:self delegateQueue:operations];
	Timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, Queue);
	dispatch_source_set_timer(Timer, DISPATCH_TIME_NOW, NSEC_PER_SEC, NSEC_PER_SEC / 10);
	__weak RA2LobbySocket * weak = self;
	dispatch_source_set_event_handler(Timer, ^{ [weak tick]; });
	dispatch_resume(Timer);
	return self;
}

- (void)stop
{
	dispatch_async(Queue, ^{
		self->Stopped = YES;
		dispatch_source_cancel(self->Timer);
		[self->Task cancelWithCloseCode:NSURLSessionWebSocketCloseCodeNormalClosure reason:nil];
		[self->Session finishTasksAndInvalidate];
	});
}

- (void)send:(NSString *)topic event:(NSString *)event payload:(NSDictionary *)payload
{
	NSString * reference = [NSString stringWithFormat:@"%lu", (unsigned long)++Reference];
	NSDictionary * message = @{ @"topic": topic, @"event": event, @"payload": payload, @"ref": reference, @"join_ref": [NSNull null] };
	NSData * json = [NSJSONSerialization dataWithJSONObject:message options:0 error:nil];
	NSString * text = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
	[Task sendMessage:[[NSURLSessionWebSocketMessage alloc] initWithString:text] completionHandler:^(NSError *) {}];
}

- (void)join
{
	for (NSString * topic in Joined.allKeys) {
		if (![Wanted containsObject:topic]) {
			[self send:topic event:@"phx_leave" payload:@{}];
			[Joined removeObjectForKey:topic];
		}
	}
	for (NSString * topic in Wanted) {
		if (Joined[topic] != nil) continue;
		Joined[topic] = @NO;
		[self send:topic event:@"phx_join" payload:@{ @"config": @{ @"broadcast": @{ @"self": @NO, @"ack": @NO }, @"presence": @{ @"key": @"" }, @"private": @NO } }];
	}
}

// Once a second: opens the connection when it is down, joins missing channels, and shows life.
- (void)tick
{
	if (Stopped) return;
	Ticks++;
	if (Task != nil && Ticks - LastHeard > SILENT_SECONDS) [self dropped:Task];
	if (Task == nil) {
		LastHeard = Ticks;
		Task = [Session webSocketTaskWithURL:Address];
		[Task resume];
		return;
	}
	if (!Up) return;
	if (Ticks % HEARTBEAT_SECONDS == 0) [self send:@"phoenix" event:@"heartbeat" payload:@{}];
	[self join];
}

- (void)dropped:(NSURLSessionTask *)task
{
	if (task != Task) return;
	[Task cancel];
	Task = nil;
	Up = NO;
	Open = false;
	[Joined removeAllObjects];
}

- (void)listen:(NSURLSessionWebSocketTask *)task
{
	__weak RA2LobbySocket * weak = self;
	[task receiveMessageWithCompletionHandler:^(NSURLSessionWebSocketMessage * message, NSError * error) {
		RA2LobbySocket * strong = weak;
		if (strong == nil) return;
		dispatch_async(strong->Queue, ^{
			if (task != strong->Task) return;
			if (error != nil || message == nil) {
				[strong dropped:task];
				return;
			}
			strong->LastHeard = strong->Ticks;
			NSData * data = message.type == NSURLSessionWebSocketMessageTypeString ? [message.string dataUsingEncoding:NSUTF8StringEncoding] : message.data;
			[strong heard:data];
			[strong listen:task];
		});
	}];
}

- (void)heard:(NSData *)data
{
	NSDictionary * message = data != nil ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
	if (![message isKindOfClass:[NSDictionary class]]) return;
	NSString * topic = message[@"topic"];
	NSString * event = message[@"event"];
	NSDictionary * payload = message[@"payload"];
	if (![topic isKindOfClass:[NSString class]] || ![event isKindOfClass:[NSString class]] || ![payload isKindOfClass:[NSDictionary class]]) return;

	if ([event isEqualToString:@"phx_reply"]) {
		NSNumber * joined = Joined[topic];
		if (joined == nil || joined.boolValue) return;
		if ([payload[@"status"] isEqual:@"ok"]) {
			Joined[topic] = @YES;
			if ([topic isEqualToString:LobbyTopic]) Open = true;
		} else {
			[Joined removeObjectForKey:topic];
		}
		return;
	}
	if ([event isEqualToString:@"phx_error"] || [event isEqualToString:@"phx_close"]) {
		if ([Wanted containsObject:topic]) [Joined removeObjectForKey:topic];
		return;
	}
	if (![event isEqualToString:@"broadcast"]) return;

	NSDictionary * body = payload[@"payload"];
	if (![body isKindOfClass:[NSDictionary class]]) return;
	NSNumber * from = body[@"f"];
	NSNumber * to = body[@"t"];
	NSNumber * kind = body[@"k"];
	NSString * text = body[@"d"];
	if (![from isKindOfClass:[NSNumber class]] || ![to isKindOfClass:[NSNumber class]] || ![kind isKindOfClass:[NSNumber class]] || ![text isKindOfClass:[NSString class]]) return;
	NSData * bytes = [[NSData alloc] initWithBase64EncodedString:text options:0];
	if (bytes == nil || bytes.length == 0 || bytes.length > RA2_LOBBY_DATA_MAX) return;

	RA2LobbyMessage heard;
	heard.From = from.unsignedIntValue;
	heard.To = to.unsignedIntValue;
	heard.Kind = kind.intValue;
	heard.Paired = ![topic isEqualToString:LobbyTopic];
	if (heard.From == 0 || heard.From == ID || (heard.To != 0 && heard.To != ID)) return;
	heard.Length = (int)bytes.length;
	memcpy(heard.Data, bytes.bytes, bytes.length);
	std::lock_guard<std::mutex> hold(Lock);
	if (Waiting.size() < WAITING_MAX) Waiting.push_back(heard);
}

- (void)setTopics:(NSSet<NSString *> *)topics
{
	dispatch_async(Queue, ^{
		self->Wanted = topics;
		if (self->Up) [self join];
	});
}

- (void)sendTopic:(NSString *)topic payload:(NSDictionary *)payload
{
	dispatch_async(Queue, ^{
		if (self->Up && self->Joined[topic].boolValue) {
			[self send:topic event:@"broadcast" payload:@{ @"type": @"broadcast", @"event": @"m", @"payload": payload }];
		}
	});
}

- (void)URLSession:(NSURLSession *)session webSocketTask:(NSURLSessionWebSocketTask *)task didOpenWithProtocol:(NSString *)protocol
{
	if (task != Task) return;
	Up = YES;
	LastHeard = Ticks;
	[self listen:task];
	[self join];
}

- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error
{
	[self dropped:task];
}

- (void)URLSession:(NSURLSession *)session webSocketTask:(NSURLSessionWebSocketTask *)task didCloseWithCode:(NSURLSessionWebSocketCloseCode)code reason:(NSData *)reason
{
	[self dropped:task];
}
@end

struct RA2Lobby {
	RA2LobbySocket * Socket;
	SecKeyRef PrivateKey;
	NSData * PublicKey;
};

unsigned int RA2_Lobby_Key_ID(unsigned char const * key)
{
	unsigned char hash[CC_SHA256_DIGEST_LENGTH];
	CC_SHA256(key, RA2_LOBBY_KEY_SIZE, hash);
	unsigned int id;
	memcpy(&id, hash, sizeof(id));
	return id;
}

RA2Lobby * RA2_Lobby_Open(char const * url, char const * key)
{
	@autoreleasepool {
		NSURLComponents * address = [NSURLComponents componentsWithString:@(url)];
		if (address.host == nil) return NULL;
		address.scheme = @"wss";
		address.path = @"/realtime/v1/websocket";
		address.queryItems = @[ [NSURLQueryItem queryItemWithName:@"apikey" value:@(key)], [NSURLQueryItem queryItemWithName:@"vsn" value:@"1.0.0"] ];

		NSDictionary * attributes = @{ (id)kSecAttrKeyType: (id)kSecAttrKeyTypeECSECPrimeRandom, (id)kSecAttrKeySizeInBits: @256, (id)kSecPrivateKeyAttrs: @{ (id)kSecAttrIsPermanent: @NO } };
		SecKeyRef secret = SecKeyCreateRandomKey((__bridge CFDictionaryRef)attributes, NULL);
		if (secret == NULL) return NULL;
		SecKeyRef open = SecKeyCopyPublicKey(secret);
		RA2Lobby * lobby = new RA2Lobby;
		lobby->PrivateKey = secret;
		lobby->PublicKey = (__bridge_transfer NSData *)SecKeyCopyExternalRepresentation(open, NULL);
		CFRelease(open);
		lobby->Socket = [[RA2LobbySocket alloc] initWithURL:address.URL];
		lobby->Socket->ID = RA2_Lobby_Key_ID((unsigned char const *)lobby->PublicKey.bytes);
		return lobby;
	}
}

void RA2_Lobby_Close(RA2Lobby * lobby)
{
	if (lobby == NULL) return;
	[lobby->Socket stop];
	CFRelease(lobby->PrivateKey);
	delete lobby;
}

bool RA2_Lobby_Is_Open(RA2Lobby * lobby)
{
	return lobby != NULL && lobby->Socket->Open;
}

unsigned int RA2_Lobby_ID(RA2Lobby * lobby)
{
	return lobby != NULL ? lobby->Socket->ID : 0;
}

void RA2_Lobby_Public_Key(RA2Lobby * lobby, unsigned char * key)
{
	memcpy(key, lobby->PublicKey.bytes, RA2_LOBBY_KEY_SIZE);
}

static NSString * Pair_Topic(unsigned int a, unsigned int b)
{
	return [NSString stringWithFormat:@"realtime:ra2-pair-1-%08x-%08x", a < b ? a : b, a < b ? b : a];
}

void RA2_Lobby_Set_Channels(RA2Lobby * lobby, bool in_lobby, unsigned int const * pairs, int count)
{
	if (lobby == NULL) return;
	@autoreleasepool {
		NSMutableSet<NSString *> * topics = [NSMutableSet set];
		if (in_lobby) [topics addObject:LobbyTopic];
		for (int i = 0; i < count; i++) [topics addObject:Pair_Topic(lobby->Socket->ID, pairs[i])];
		[lobby->Socket setTopics:topics];
	}
}

void RA2_Lobby_Send(RA2Lobby * lobby, int kind, unsigned int to, bool paired, void const * data, int length)
{
	if (lobby == NULL || length <= 0 || length > RA2_LOBBY_DATA_MAX) return;
	@autoreleasepool {
		NSString * text = [[NSData dataWithBytes:data length:length] base64EncodedStringWithOptions:0];
		NSString * topic = paired ? Pair_Topic(lobby->Socket->ID, to) : LobbyTopic;
		[lobby->Socket sendTopic:topic payload:@{ @"f": @(lobby->Socket->ID), @"t": @(to), @"k": @(kind), @"d": text }];
	}
}

bool RA2_Lobby_Receive(RA2Lobby * lobby, RA2LobbyMessage & message)
{
	if (lobby == NULL) return false;
	std::lock_guard<std::mutex> hold(lobby->Socket->Lock);
	if (lobby->Socket->Waiting.empty()) return false;
	message = lobby->Socket->Waiting.front();
	lobby->Socket->Waiting.pop_front();
	return true;
}

static SecKeyRef Import_Public(unsigned char const * key)
{
	NSDictionary * attributes = @{ (id)kSecAttrKeyType: (id)kSecAttrKeyTypeECSECPrimeRandom, (id)kSecAttrKeyClass: (id)kSecAttrKeyClassPublic, (id)kSecAttrKeySizeInBits: @256 };
	return SecKeyCreateWithData((__bridge CFDataRef)[NSData dataWithBytes:key length:RA2_LOBBY_KEY_SIZE], (__bridge CFDictionaryRef)attributes, NULL);
}

// A sealed message is the sender's public key, the signature's size, the signature, and the
// encrypted data that it signs.
int RA2_Lobby_Seal(RA2Lobby * lobby, unsigned char const * their_key, void const * data, int length, unsigned char * sealed, int size)
{
	@autoreleasepool {
		SecKeyRef theirs = Import_Public(their_key);
		if (theirs == NULL) return 0;
		NSData * secret = (__bridge_transfer NSData *)SecKeyCreateEncryptedData(theirs, kSecKeyAlgorithmECIESEncryptionCofactorVariableIVX963SHA256AESGCM, (__bridge CFDataRef)[NSData dataWithBytes:data length:length], NULL);
		CFRelease(theirs);
		if (secret == nil) return 0;
		NSData * signature = (__bridge_transfer NSData *)SecKeyCreateSignature(lobby->PrivateKey, kSecKeyAlgorithmECDSASignatureMessageX962SHA256, (__bridge CFDataRef)secret, NULL);
		if (signature == nil || signature.length > 255) return 0;
		int total = RA2_LOBBY_KEY_SIZE + 1 + (int)signature.length + (int)secret.length;
		if (total > size) return 0;
		RA2_Lobby_Public_Key(lobby, sealed);
		sealed += RA2_LOBBY_KEY_SIZE;
		*sealed++ = (unsigned char)signature.length;
		memcpy(sealed, signature.bytes, signature.length);
		memcpy(sealed + signature.length, secret.bytes, secret.length);
		return total;
	}
}

int RA2_Lobby_Unseal(RA2Lobby * lobby, unsigned int from, void const * sealed, int length, unsigned char * data, int size)
{
	@autoreleasepool {
		unsigned char const * bytes = (unsigned char const *)sealed;
		if (length <= RA2_LOBBY_KEY_SIZE + 1 || RA2_Lobby_Key_ID(bytes) != from) return 0;
		int signed_size = bytes[RA2_LOBBY_KEY_SIZE];
		int start = RA2_LOBBY_KEY_SIZE + 1 + signed_size;
		if (length <= start) return 0;
		SecKeyRef theirs = Import_Public(bytes);
		if (theirs == NULL) return 0;
		NSData * signature = [NSData dataWithBytes:bytes + RA2_LOBBY_KEY_SIZE + 1 length:signed_size];
		NSData * secret = [NSData dataWithBytes:bytes + start length:length - start];
		bool genuine = SecKeyVerifySignature(theirs, kSecKeyAlgorithmECDSASignatureMessageX962SHA256, (__bridge CFDataRef)secret, (__bridge CFDataRef)signature, NULL);
		CFRelease(theirs);
		if (!genuine) return 0;
		NSData * plain = (__bridge_transfer NSData *)SecKeyCreateDecryptedData(lobby->PrivateKey, kSecKeyAlgorithmECIESEncryptionCofactorVariableIVX963SHA256AESGCM, (__bridge CFDataRef)secret, NULL);
		if (plain == nil || plain.length == 0 || (int)plain.length > size) return 0;
		memcpy(data, plain.bytes, plain.length);
		return (int)plain.length;
	}
}
