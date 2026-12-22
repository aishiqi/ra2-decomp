// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

#include "supabase_transport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int RA2_Local_Networks(unsigned int * addresses, unsigned int * masks, int count);

enum {
	STUN_FAST_MS = 1000,
	STUN_SLOW_MS = 10000,
	STUN_FIRST_MS = 5000,
	STUN_SILENT_MS = 25000,
	LOBBY_WAIT_MS = 12000,
	WANT_FAST_FOR_MS = 15000,
	WANT_SLOW_MS = 5000,
	ANNOUNCE_MS = 3000,
	MAX_LOCALS = 4,
};

enum { KIND_GAME = 1, KIND_WANT, KIND_ADDRESS };

static struct { char const * Host; int Port; } const StunServers[] = {
	{ "stun.l.google.com", 19302 },
	{ "stun.cloudflare.com", 3478 },
};

#pragma pack(push, 1)
// What a player tells another, encrypted: where it is, and its part of their key.
struct AddressNote {
	unsigned int To;
	unsigned char KeyPart[8];
	unsigned char Family;
	unsigned char Locals;
	unsigned short Port;
	unsigned char IP[16];
	struct {
		unsigned char IP[4];
		unsigned short Port;
	} Local[MAX_LOCALS];
};
#pragma pack(pop)

RA2SupabaseInterfaceClass::RA2SupabaseInterfaceClass(char const *url, char const *key) :
	RA2InternetInterfaceClass(StunServers[0].Host, StunServers[0].Port),
	Lobby(RA2_Lobby_Open(url, key)),
	StunServer(0),
	LastStun(0),
	Started(SDL_GetTicks()),
	HasPublic(false),
	ChannelLobby(true),
	Sent(0),
	LastReport(0)
{
	MyID = RA2_Lobby_ID(Lobby);
	arc4random_buf(StunID, sizeof(StunID));
}

RA2SupabaseInterfaceClass::~RA2SupabaseInterfaceClass(void)
{
	RA2_Lobby_Close(Lobby);
}

// In battle the lobby is left, and only the channels to the other players stay open.
void RA2SupabaseInterfaceClass::Set_Channels(void)
{
	std::vector<unsigned int> partners;
	for (size_t i = 0; i < Partners.size(); i++) partners.push_back(Partners[i].ID);
	bool in_lobby = InLobby;
	if (in_lobby == ChannelLobby && partners == ChannelPartners) return;
	ChannelLobby = in_lobby;
	ChannelPartners = partners;
	RA2_Lobby_Set_Channels(Lobby, in_lobby, partners.empty() ? NULL : &partners[0], (int)partners.size());
}

void RA2SupabaseInterfaceClass::Service_Link(void)
{
	unsigned int now = SDL_GetTicks();
	Set_Channels();
	if (RA2_Lobby_Is_Open(Lobby)) Condition = CONNECTED;
	else if (Condition == CONNECTED || now - Started > LOBBY_WAIT_MS) Condition = LOST;

	if (SDL_getenv("RA2_TRACE_LAN") != NULL && now - LastReport >= 5000) {
		fprintf(stderr, "[net] %d messages sent over Supabase\n", Sent);
		Sent = 0;
		LastReport = now;
	}

	if (Link == NULL) return;
	RA2LinkState link = RA2_Link_State(Link);
	// Without an answer the other STUN server is tried, on a new socket. One that still reaches a
	// partner is kept, since the partner knows this player by it.
	unsigned int patience = HasPublic ? STUN_SILENT_MS : STUN_FIRST_MS;
	if (!Reaches_Partner() && link != RA2LINK_LOOKING_UP && now - LastHeard > patience && now - LastOpened > STUN_FIRST_MS) {
		StunServer = (StunServer + 1) % (int)(sizeof(StunServers) / sizeof(StunServers[0]));
		RA2_Link_Close(Link);
		Link = RA2_Link_Open(StunServers[StunServer].Host, StunServers[StunServer].Port);
		LastOpened = now;
		LastStun = 0;
		HasPublic = false;
		return;
	}
	if (link != RA2LINK_OPEN) return;
	if (LastStun == 0 || now - LastStun >= (unsigned int)(HasPublic ? STUN_SLOW_MS : STUN_FAST_MS)) {
		LastStun = now ? now : 1;
		unsigned char request[20] = { 0x00, 0x01, 0x00, 0x00, 0x21, 0x12, 0xA4, 0x42 };
		memcpy(request + 8, StunID, sizeof(StunID));
		RA2_Link_Send(Link, request, sizeof(request));
	}
}

// Reads this player's public address from a STUN answer (RFC 8489).
bool RA2SupabaseInterfaceClass::Hear_Host(unsigned char const *packet, int length)
{
	if (length < 20 || packet[0] != 0x01 || packet[1] != 0x01 || memcmp(packet + 8, StunID, sizeof(StunID)) != 0) return true;
	int at = 20;
	while (at + 4 <= length) {
		int type = packet[at] << 8 | packet[at + 1];
		int size = packet[at + 2] << 8 | packet[at + 3];
		unsigned char const * value = packet + at + 4;
		if (at + 4 + size > length) break;
		if (type == 0x0020 && size >= 8 && (value[1] == 1 || (value[1] == 2 && size >= 20))) {
			RA2Endpoint found;
			memset(&found, 0, sizeof(found));
			found.Family = value[1] == 1 ? 4 : 6;
			found.Port = (unsigned short)((value[2] << 8 | value[3]) ^ 0x2112);
			for (int i = 0; i < (found.Family == 4 ? 4 : 16); i++) found.IP[i] = value[4 + i] ^ packet[4 + i];
			LastHeard = SDL_GetTicks();
			if (!HasPublic || !RA2_Endpoint_Same(found, Public)) LastWant = 0;
			Public = found;
			HasPublic = true;
			break;
		}
		at += 4 + ((size + 3) & ~3);
	}
	return true;
}

// Greets each partner on the channel of the two players, which also asks for its address.
void RA2SupabaseInterfaceClass::Send_Want(void)
{
	unsigned int now = SDL_GetTicks();
	unsigned char key[RA2_LOBBY_KEY_SIZE];
	if (Lobby == NULL) return;
	RA2_Lobby_Public_Key(Lobby, key);
	for (size_t i = 0; i < Partners.size(); i++) {
		Partner &partner = Partners[i];
		if (Is_Direct(partner)) continue;
		bool slow = partner.OnChannel && (!RA2_Internet_Direct_Allowed || now - partner.Since > WANT_FAST_FOR_MS);
		if (slow && now - partner.LastWant < WANT_SLOW_MS) continue;
		partner.LastWant = now;
		RA2_Lobby_Send(Lobby, KIND_WANT, partner.ID, true, key, sizeof(key));
		Sent++;
	}
}

void RA2SupabaseInterfaceClass::Tell_Address(Partner &partner, unsigned char const *their_key)
{
	if (!HasPublic || !RA2_Internet_Direct_Allowed) return;
	AddressNote note;
	memset(&note, 0, sizeof(note));
	note.To = partner.ID;
	memcpy(note.KeyPart, partner.KeyPart, sizeof(note.KeyPart));
	note.Family = Public.Family;
	note.Port = Public.Port;
	memcpy(note.IP, Public.IP, sizeof(note.IP));
	unsigned int ips[MAX_LOCALS];
	unsigned int masks[MAX_LOCALS];
	note.Locals = (unsigned char)RA2_Local_Networks(ips, masks, MAX_LOCALS);
	for (int i = 0; i < note.Locals; i++) {
		memcpy(note.Local[i].IP, &ips[i], 4);
		note.Local[i].Port = RA2_Link_Local_Port(Link);
	}
	unsigned char sealed[RA2_LOBBY_DATA_MAX];
	int size = RA2_Lobby_Seal(Lobby, their_key, &note, sizeof(note), sealed, sizeof(sealed));
	if (size > 0) RA2_Lobby_Send(Lobby, KIND_ADDRESS, partner.ID, true, sealed, size);
	Sent++;
}

void RA2SupabaseInterfaceClass::Hear_Address(Partner &partner, unsigned char const *data, int length)
{
	if (!RA2_Internet_Direct_Allowed || !HasPublic || Is_Direct(partner)) return;
	AddressNote note;
	if (RA2_Lobby_Unseal(Lobby, partner.ID, data, length, (unsigned char *)&note, sizeof(note)) != (int)sizeof(note)) return;
	if (note.To != MyID || note.Locals > MAX_LOCALS || (note.Family != 4 && note.Family != 6) || note.Port < 1024) return;

	std::vector<RA2Endpoint> candidates;
	RA2Endpoint endpoint;
	memset(&endpoint, 0, sizeof(endpoint));
	endpoint.Family = note.Family;
	endpoint.Port = note.Port;
	memcpy(endpoint.IP, note.IP, sizeof(endpoint.IP));
	candidates.push_back(endpoint);
	// Local addresses help only players behind the same router.
	bool same_router = Public.Family == 4 && note.Family == 4 && memcmp(Public.IP, note.IP, 4) == 0;
	for (int i = 0; same_router && i < note.Locals; i++) {
		if (!RA2_Is_Private(note.Local[i].IP) || note.Local[i].Port < 1024) continue;
		memset(&endpoint, 0, sizeof(endpoint));
		endpoint.Family = 4;
		endpoint.Port = note.Local[i].Port;
		memcpy(endpoint.IP, note.Local[i].IP, 4);
		candidates.push_back(endpoint);
	}
	unsigned char key[8];
	for (int i = 0; i < 8; i++) key[i] = note.KeyPart[i] ^ partner.KeyPart[i];
	Introduce(partner, candidates, key);
}

int RA2SupabaseInterfaceClass::Read_Server(void *buffer, int &buffer_len, void *address, int &address_len, unsigned short &port)
{
	RA2LobbyMessage message;
	while (RA2_Lobby_Receive(Lobby, message)) {
		Partner *partner = Find_Partner(message.From);
		if (partner != NULL && message.Paired) partner->OnChannel = true;
		if (message.Kind == KIND_GAME) {
			int size = Deliver(message.Data, message.Length, message.From, 1, buffer, buffer_len, address, address_len, port);
			if (size > 0) return size;
		} else if (message.Kind == KIND_WANT && partner != NULL && message.Length == RA2_LOBBY_KEY_SIZE) {
			if (RA2_Lobby_Key_ID(message.Data) == partner->ID) Tell_Address(*partner, message.Data);
		} else if (message.Kind == KIND_ADDRESS && partner != NULL) {
			Hear_Address(*partner, message.Data, message.Length);
		}
	}
	return 0;
}

void RA2SupabaseInterfaceClass::Send_Through_Server(unsigned int id, void const *data, int length)
{
	if (length <= 0 || length > RA2_LOBBY_DATA_MAX) return;
	if (id == 0) {
		if (!InLobby) return;
		// The game repeats its announcements often; the same one again soon is left out. Its
		// checksum and packet number, the first 12 bytes, differ every time.
		unsigned int now = SDL_GetTicks();
		unsigned int hash = 2166136261u;
		for (int i = 12; i < length; i++) hash = (hash ^ ((unsigned char const *)data)[i]) * 16777619u;
		for (size_t i = 0; i < Announced.size(); ) {
			if (now - Announced[i].Time >= ANNOUNCE_MS) {
				Announced.erase(Announced.begin() + i);
				continue;
			}
			if (Announced[i].Hash == hash) return;
			i++;
		}
		Announcement fresh = { hash, now };
		Announced.push_back(fresh);
	}
	Partner *partner = id != 0 ? Find_Partner(id) : NULL;
	RA2_Lobby_Send(Lobby, KIND_GAME, id, partner != NULL && (partner->OnChannel || !InLobby), data, length);
	Sent++;
}
