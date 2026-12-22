// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

#include "internet_transport.h"
#include "supabase_transport.h"

#include "_keyboar.h"
#include "ccini.h"
#include "keyboard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef RA2_INTERNET_SERVER
#define RA2_INTERNET_SERVER ""
#endif
#ifndef RA2_INTERNET_KEY
#define RA2_INTERNET_KEY ""
#endif

extern CCINIClass RA2MDINI;

int RA2_Local_Networks(unsigned int * addresses, unsigned int * masks, int count);

enum {
	NET_DEFAULT_PORT = 8054,
	NET_VERSION = 1,
	NET_HELLO_FAST_MS = 1000,
	NET_HELLO_SLOW_MS = 5000,
	NET_SILENT_MS = 12000,
	NET_REOPEN_MS = 6000,
	NET_PACKET_MAX = 2048,
	NET_WANT_MS = 1000,
	NET_PUNCH_MS = 200,
	NET_PUNCH_FAST_FOR_MS = 15000,
	NET_PUNCH_SLOW_MS = 3000,
	NET_DIRECT_SILENT_MS = 4000,
	NET_MAX_PARTNERS = 7,
	NET_MAX_LOCALS = 4,
	NET_MAX_PROVED = 4,
};

enum { NET_HELLO = 1, NET_COOKIE, NET_WELCOME, NET_DATA, NET_BYE, NET_FULL, NET_WANT, NET_PEER, NET_PUNCH, NET_ANSWER, NET_DIRECT };

static char const NetMagic[4] = { 'R', '2', 'N', 'T' };

#pragma pack(push, 1)
struct NetHello {
	char Magic[4];
	unsigned char Type;
	unsigned char InLobby;
	unsigned short Version;
	unsigned char Token[16];
	unsigned char Cookie[8];
};
struct NetCookie {
	char Magic[4];
	unsigned char Type;
	unsigned char Unused[3];
	unsigned char Cookie[8];
};
struct NetWelcome {
	char Magic[4];
	unsigned char Type;
	unsigned char Unused[3];
	unsigned int Address;
	unsigned short Online;
	unsigned short Unused2;
};
struct NetData {
	char Magic[4];
	unsigned char Type;
	unsigned int Address;
};
struct NetWant {
	char Magic[4];
	unsigned char Type;
	unsigned char Wanted;
	unsigned char Locals;
	unsigned char Unused;
};
struct NetLocal {
	unsigned char IP[4];
	unsigned short Port;
};
struct NetPeer {
	char Magic[4];
	unsigned char Type;
	unsigned char Family;
	unsigned char Locals;
	unsigned char Unused;
	unsigned int ID;
	unsigned char Key[8];
	unsigned short Port;
	unsigned char IP[16];
};
struct NetPunch {
	char Magic[4];
	unsigned char Type;
	unsigned char Unused[3];
	unsigned int From;
	unsigned char Key[8];
};
struct NetBye {
	char Magic[4];
	unsigned char Type;
	unsigned char Unused[3];
	unsigned char Token[16];
};
#pragma pack(pop)

static bool Selected = false;
static char ServerArgument[256] = "";
static char KeyArgument[256] = "";
bool RA2_Internet_Direct_Allowed = true;

static bool Trace(void)
{
	static bool const on = SDL_getenv("RA2_TRACE_LAN") != NULL;
	return on;
}

static void Get_Setting(char const * name, char const * argument, char const * built_in, char * text, int size)
{
	if (argument[0]) snprintf(text, size, "%s", argument);
	else RA2MDINI.Get_String("Internet", name, built_in, text, size);
}

// A server given as a web address is a Supabase project, and needs its public key.
static bool Get_Project(char * url, char * key, int size)
{
	Get_Setting("Server", ServerArgument, RA2_INTERNET_SERVER, url, size);
	Get_Setting("Key", KeyArgument, RA2_INTERNET_KEY, key, size);
	return strncmp(url, "https://", 8) == 0 && key[0] != 0;
}

// Splits HOST, HOST:PORT or [IPV6]:PORT; false when no server is set.
static bool Get_Server(char * host, int size, int & port)
{
	char text[256];
	Get_Setting("Server", ServerArgument, RA2_INTERNET_SERVER, text, sizeof(text));
	if (strncmp(text, "https://", 8) == 0) return false;
	port = NET_DEFAULT_PORT;
	char * name = text;
	while (*name == ' ') name++;
	char * colon = strchr(name, ':');
	if (*name == '[') {
		name++;
		char * end = strchr(name, ']');
		if (end == NULL) return false;
		*end = 0;
		colon = end[1] == ':' ? end + 1 : NULL;
	} else if (colon != NULL && strchr(colon + 1, ':') != NULL) {
		colon = NULL;
	}
	if (colon != NULL) {
		*colon = 0;
		port = atoi(colon + 1);
	}
	snprintf(host, size, "%s", name);
	return host[0] != 0 && port > 0 && port < 65536;
}

bool RA2_Internet_Select(bool internet)
{
	char host[256];
	int port;
	char url[256];
	char key[256];
	Selected = internet && (Get_Project(url, key, sizeof(url)) || Get_Server(host, sizeof(host), port));
	return Selected == internet;
}

bool RA2_Internet_Selected(void)
{
	return Selected;
}

bool RA2_Internet_Argument(char const * arg)
{
	if (strncmp(arg, "--server=", 9) == 0) {
		snprintf(ServerArgument, sizeof(ServerArgument), "%s", arg + 9);
		return true;
	}
	if (strncmp(arg, "--server-key=", 13) == 0) {
		snprintf(KeyArgument, sizeof(KeyArgument), "%s", arg + 13);
		return true;
	}
	if (strcmp(arg, "--no-direct") == 0) {
		RA2_Internet_Direct_Allowed = false;
		return true;
	}
	if (strcmp(arg, "--internet") == 0) {
		Selected = true;
		return true;
	}
	return false;
}

RA2LanInterfaceClass * RA2_New_Transport(void)
{
	char host[256];
	int port;
	char url[256];
	char key[256];
	if (Selected && Get_Project(url, key, sizeof(url))) return new RA2SupabaseInterfaceClass(url, key);
	if (Selected && Get_Server(host, sizeof(host), port)) return new RA2InternetInterfaceClass(host, port);
	Selected = false;
	return new RA2LanInterfaceClass;
}

RA2InternetInterfaceClass::RA2InternetInterfaceClass(char const *host, int port) :
	ServerPort(port),
	Link(NULL),
	Condition(CONNECTING),
	Online(0),
	InLobby(true),
	LastHello(0),
	LastHeard(0),
	LastOpened(0),
	MyID(0),
	LastWant(0)
{
	snprintf(Host, sizeof(Host), "%s", host);
	arc4random_buf(Token, sizeof(Token));
	memset(Cookie, 0, sizeof(Cookie));
}

RA2InternetInterfaceClass::~RA2InternetInterfaceClass(void)
{
	NetBye bye;
	memset(&bye, 0, sizeof(bye));
	memcpy(bye.Magic, NetMagic, sizeof(NetMagic));
	bye.Type = NET_BYE;
	memcpy(bye.Token, Token, sizeof(Token));
	RA2_Link_Send(Link, &bye, sizeof(bye));
	RA2_Link_Close(Link);
}

bool RA2InternetInterfaceClass::Open_Socket(SOCKET)
{
	if (Link == NULL) {
		LastOpened = LastHeard = SDL_GetTicks();
		Link = RA2_Link_Open(Host, ServerPort);
	}
	return true;
}

void RA2InternetInterfaceClass::Set_Searching(bool searching)
{
	InLobby = searching;
	LastHello = 0;
}

void RA2InternetInterfaceClass::Send_Hello_To_Server(void)
{
	NetHello hello;
	memset(&hello, 0, sizeof(hello));
	memcpy(hello.Magic, NetMagic, sizeof(NetMagic));
	hello.Type = NET_HELLO;
	hello.InLobby = InLobby;
	hello.Version = NET_VERSION;
	memcpy(hello.Token, Token, sizeof(Token));
	memcpy(hello.Cookie, Cookie, sizeof(Cookie));
	RA2_Link_Send(Link, &hello, sizeof(hello));
}

void RA2InternetInterfaceClass::Service_Link(void)
{
	if (Link == NULL) return;
	unsigned int now = SDL_GetTicks();
	RA2LinkState link = RA2_Link_State(Link);

	// A silent connection is opened anew: the device may have changed networks. One that still
	// reaches a partner is kept, since the partner knows this player by it.
	if (!Reaches_Partner() && link != RA2LINK_LOOKING_UP && now - LastHeard > NET_REOPEN_MS && now - LastOpened > NET_REOPEN_MS) {
		RA2_Link_Close(Link);
		Link = RA2_Link_Open(Host, ServerPort);
		LastOpened = now;
		LastHello = 0;
		return;
	}
	if (now - LastHeard > NET_SILENT_MS) Condition = link == RA2LINK_FAILED ? NOT_FOUND : LOST;
	if (link == RA2LINK_FAILED && Condition == CONNECTING) Condition = NOT_FOUND;
	if (link != RA2LINK_OPEN) return;

	unsigned int wait = Condition == CONNECTED && now - LastHeard < NET_HELLO_SLOW_MS + 1000 ? NET_HELLO_SLOW_MS : NET_HELLO_FAST_MS;
	if (LastHello == 0 || now - LastHello >= wait) {
		LastHello = now ? now : 1;
		Send_Hello_To_Server();
	}
}

void RA2InternetInterfaceClass::Set_Partners(unsigned int const *ids, int count)
{
	for (size_t i = 0; i < Partners.size(); ) {
		bool kept = false;
		for (int k = 0; k < count; k++) kept = kept || ids[k] == Partners[i].ID;
		if (kept) i++;
		else Partners.erase(Partners.begin() + i);
	}
	for (int k = 0; k < count && Partners.size() < NET_MAX_PARTNERS; k++) {
		if (ids[k] == 0 || ids[k] == MyID || Find_Partner(ids[k]) != NULL) continue;
		Partner fresh = Partner();
		fresh.ID = ids[k];
		fresh.Since = SDL_GetTicks();
		arc4random_buf(fresh.KeyPart, sizeof(fresh.KeyPart));
		Partners.push_back(fresh);
		LastWant = 0;
	}
}

RA2InternetInterfaceClass::Partner *RA2InternetInterfaceClass::Find_Partner(unsigned int id)
{
	for (size_t i = 0; i < Partners.size(); i++) {
		if (Partners[i].ID == id) return &Partners[i];
	}
	return NULL;
}

bool RA2InternetInterfaceClass::Is_Direct(Partner const &partner) const
{
	return partner.LastAnswer != 0 && SDL_GetTicks() - partner.LastAnswer < NET_DIRECT_SILENT_MS;
}

bool RA2InternetInterfaceClass::Reaches_Partner(void) const
{
	for (size_t i = 0; i < Partners.size(); i++) {
		if (Is_Direct(Partners[i])) return true;
	}
	return false;
}

bool RA2InternetInterfaceClass::Is_Direct(unsigned int id)
{
	Partner *partner = Find_Partner(id);
	return partner != NULL && Is_Direct(*partner);
}

bool RA2InternetInterfaceClass::Has_Proved(Partner const &partner, RA2Endpoint const &from) const
{
	for (size_t i = 0; i < partner.Proved.size(); i++) {
		if (RA2_Endpoint_Same(partner.Proved[i], from)) return true;
	}
	return false;
}

void RA2InternetInterfaceClass::Prove(Partner &partner, RA2Endpoint const &from)
{
	if (Has_Proved(partner, from)) return;
	if (partner.Proved.size() >= NET_MAX_PROVED) partner.Proved.erase(partner.Proved.begin());
	partner.Proved.push_back(from);
}

void RA2InternetInterfaceClass::Send_Punch(Partner &partner, RA2Endpoint const &to, bool answer)
{
	NetPunch punch;
	memset(&punch, 0, sizeof(punch));
	memcpy(punch.Magic, NetMagic, sizeof(NetMagic));
	punch.Type = answer ? NET_ANSWER : NET_PUNCH;
	punch.From = MyID;
	memcpy(punch.Key, partner.Key, sizeof(punch.Key));
	RA2_Link_Send_To(Link, to, &punch, sizeof(punch));
}

// Both players send to each other at once, which opens the way through their routers.
void RA2InternetInterfaceClass::Service_Partners(void)
{
	if (Partners.empty() || Link == NULL || MyID == 0) return;
	unsigned int now = SDL_GetTicks();
	bool missing = false;
	for (size_t i = 0; i < Partners.size(); i++) {
		Partner &partner = Partners[i];
		bool direct = Is_Direct(partner);
		if (direct != partner.WasDirect && (direct || Condition == CONNECTED)) {
			partner.WasDirect = direct;
			if (Trace()) fprintf(stderr, "[net] player %08x: %s\n", partner.ID, direct ? "direct" : "through the server");
		}
		if (!direct) missing = true;
		if (!partner.Introduced) continue;
		unsigned int wait = direct ? 1000 : (now - partner.Since < NET_PUNCH_FAST_FOR_MS ? NET_PUNCH_MS : NET_PUNCH_SLOW_MS);
		if (now - partner.LastPunch < wait) continue;
		partner.LastPunch = now;
		if (direct) {
			Send_Punch(partner, partner.Direct, false);
			continue;
		}
		for (size_t k = 0; k < partner.Candidates.size(); k++) Send_Punch(partner, partner.Candidates[k], false);
		for (size_t k = 0; k < partner.Proved.size(); k++) Send_Punch(partner, partner.Proved[k], false);
	}

	if (!missing || (LastWant != 0 && now - LastWant < NET_WANT_MS)) return;
	LastWant = now ? now : 1;
	Send_Want();
}

void RA2InternetInterfaceClass::Send_Want(void)
{
	if (!RA2_Internet_Direct_Allowed) return;
	unsigned char packet[sizeof(NetWant) + NET_MAX_PARTNERS * 4 + NET_MAX_LOCALS * sizeof(NetLocal)];
	unsigned int ips[NET_MAX_LOCALS];
	unsigned int masks[NET_MAX_LOCALS];
	NetWant want;
	memset(&want, 0, sizeof(want));
	memcpy(want.Magic, NetMagic, sizeof(NetMagic));
	want.Type = NET_WANT;
	want.Wanted = (unsigned char)Partners.size();
	want.Locals = (unsigned char)RA2_Local_Networks(ips, masks, NET_MAX_LOCALS);
	int size = 0;
	memcpy(packet, &want, sizeof(want));
	size += (int)sizeof(want);
	for (size_t i = 0; i < Partners.size(); i++, size += 4) memcpy(packet + size, &Partners[i].ID, 4);
	for (int i = 0; i < want.Locals; i++, size += (int)sizeof(NetLocal)) {
		NetLocal local;
		memcpy(local.IP, &ips[i], sizeof(local.IP));
		local.Port = RA2_Link_Local_Port(Link);
		memcpy(packet + size, &local, sizeof(local));
	}
	RA2_Link_Send(Link, packet, size);
}

bool RA2_Is_Private(unsigned char const * ip)
{
	return ip[0] == 10 || (ip[0] == 172 && (ip[1] & 0xF0) == 16) || (ip[0] == 192 && ip[1] == 168) || (ip[0] == 169 && ip[1] == 254);
}

void RA2InternetInterfaceClass::Hear_Peer(unsigned char const *packet, int length)
{
	NetPeer peer;
	if (length < (int)sizeof(peer)) return;
	memcpy(&peer, packet, sizeof(peer));
	if (peer.Locals > NET_MAX_LOCALS || length != (int)(sizeof(peer) + peer.Locals * sizeof(NetLocal))) return;
	Partner *partner = Find_Partner(peer.ID);
	if (partner == NULL || Is_Direct(*partner)) return;

	std::vector<RA2Endpoint> candidates;
	RA2Endpoint endpoint;
	memset(&endpoint, 0, sizeof(endpoint));
	endpoint.Family = peer.Family;
	endpoint.Port = peer.Port;
	memcpy(endpoint.IP, peer.IP, peer.Family == 6 ? 16 : 4);
	candidates.push_back(endpoint);
	for (int i = 0; i < peer.Locals; i++) {
		NetLocal local;
		memcpy(&local, packet + sizeof(peer) + i * sizeof(local), sizeof(local));
		if (!RA2_Is_Private(local.IP) || local.Port < 1024) continue;
		memset(&endpoint, 0, sizeof(endpoint));
		endpoint.Family = 4;
		endpoint.Port = local.Port;
		memcpy(endpoint.IP, local.IP, sizeof(local.IP));
		candidates.push_back(endpoint);
	}
	Introduce(*partner, candidates, peer.Key);
}

void RA2InternetInterfaceClass::Introduce(Partner &partner, std::vector<RA2Endpoint> const &candidates, unsigned char const *key)
{
	bool changed = !partner.Introduced || memcmp(partner.Key, key, sizeof(partner.Key)) != 0 || !RA2_Endpoint_Same(partner.Candidates[0], candidates[0]);
	if (changed) partner.Since = SDL_GetTicks();
	partner.Introduced = true;
	partner.Candidates = candidates;
	memcpy(partner.Key, key, sizeof(partner.Key));
}

void RA2InternetInterfaceClass::Hear_Punch(unsigned char const *packet, int length, RA2Endpoint const &from)
{
	NetPunch punch;
	if (length != (int)sizeof(punch)) return;
	memcpy(&punch, packet, sizeof(punch));
	Partner *partner = Find_Partner(punch.From);
	if (partner == NULL || !partner->Introduced || memcmp(punch.Key, partner->Key, sizeof(punch.Key)) != 0) return;
	Prove(*partner, from);
	if (punch.Type == NET_PUNCH) {
		Send_Punch(*partner, from, true);
		return;
	}
	// The first address to answer is kept for as long as it goes on answering.
	unsigned int now = SDL_GetTicks();
	if (!Is_Direct(*partner)) partner->Direct = from;
	if (RA2_Endpoint_Same(partner->Direct, from)) partner->LastAnswer = now ? now : 1;
}

int RA2InternetInterfaceClass::Read(void *buffer, int &buffer_len, void *address, int &address_len, unsigned short &port)
{
	Keyboard->Check();
	Service_Link();
	Service_Partners();

	int waiting = Read_Server(buffer, buffer_len, address, address_len, port);
	if (waiting > 0) return waiting;

	unsigned char packet[NET_PACKET_MAX];
	int length;
	RA2Endpoint from;
	while ((length = RA2_Link_Receive(Link, packet, sizeof(packet), from)) > 0) {
		if (RA2_Link_Is_Host(Link, from) && Hear_Host(packet, length)) continue;
		if (length < 5 || memcmp(packet, NetMagic, sizeof(NetMagic)) != 0) continue;
		int type = packet[4];
		if (type == NET_PUNCH || type == NET_ANSWER) {
			Hear_Punch(packet, length, from);
			continue;
		}
		if (type == NET_DIRECT && length > (int)sizeof(NetData)) {
			NetData header;
			memcpy(&header, packet, sizeof(header));
			Partner *partner = Find_Partner(header.Address);
			if (partner == NULL || !Has_Proved(*partner, from)) continue;
			int size = Deliver(packet + sizeof(header), length - (int)sizeof(header), header.Address, 1, buffer, buffer_len, address, address_len, port);
			if (size > 0) return size;
			continue;
		}
		if (!RA2_Link_Is_Host(Link, from)) continue;
		if (type == NET_DATA && length > (int)sizeof(NetData)) {
			LastHeard = SDL_GetTicks();
			NetData header;
			memcpy(&header, packet, sizeof(header));
			int size = Deliver(packet + sizeof(header), length - (int)sizeof(header), header.Address, 1, buffer, buffer_len, address, address_len, port);
			if (size > 0) return size;
		} else if (type == NET_COOKIE && length == (int)sizeof(NetCookie)) {
			NetCookie cookie;
			memcpy(&cookie, packet, sizeof(cookie));
			memcpy(Cookie, cookie.Cookie, sizeof(Cookie));
			Send_Hello_To_Server();
		} else if (type == NET_WELCOME && length == (int)sizeof(NetWelcome)) {
			NetWelcome welcome;
			memcpy(&welcome, packet, sizeof(welcome));
			LastHeard = SDL_GetTicks();
			Condition = CONNECTED;
			Online = welcome.Online;
			MyID = welcome.Address;
		} else if (type == NET_PEER) {
			LastHeard = SDL_GetTicks();
			Hear_Peer(packet, length);
		} else if (type == NET_FULL) {
			LastHeard = SDL_GetTicks();
			Condition = FULL;
		}
	}
	return 0;
}

void RA2InternetInterfaceClass::Send_Raw(void const *data, int length, unsigned int ip, unsigned short)
{
	// With the server gone, a direct connection that has fallen silent is still the better way.
	Partner *partner = ip != 0 ? Find_Partner(ip) : NULL;
	bool direct = partner != NULL && (Is_Direct(*partner) || (partner->WasDirect && Condition != CONNECTED));
	if (!direct) {
		Send_Through_Server(ip, data, length);
		return;
	}
	unsigned char packet[NET_PACKET_MAX];
	NetData header;
	memcpy(header.Magic, NetMagic, sizeof(NetMagic));
	header.Type = NET_DIRECT;
	header.Address = MyID;
	if (length <= 0 || length > (int)(sizeof(packet) - sizeof(header))) return;
	memcpy(packet, &header, sizeof(header));
	memcpy(packet + sizeof(header), data, length);
	RA2_Link_Send_To(Link, partner->Direct, packet, length + (int)sizeof(header));
}

void RA2InternetInterfaceClass::Send_Through_Server(unsigned int id, void const *data, int length)
{
	unsigned char packet[NET_PACKET_MAX];
	NetData header;
	memcpy(header.Magic, NetMagic, sizeof(NetMagic));
	header.Type = NET_DATA;
	header.Address = id;
	if (length <= 0 || length > (int)(sizeof(packet) - sizeof(header))) return;
	memcpy(packet, &header, sizeof(header));
	memcpy(packet + sizeof(header), data, length);
	RA2_Link_Send(Link, packet, length + (int)sizeof(header));
}

void RA2InternetInterfaceClass::Broadcast(void *buffer, int buffer_len, bool)
{
	Send_Game(buffer, buffer_len, 0, 0);
}
