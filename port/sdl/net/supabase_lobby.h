// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
#pragma once

// Messages between players over a Supabase project's Realtime channels: one for the lobby, and one
// for each pair of players in a game. Anyone with the project's public key can read them.
struct RA2Lobby;

enum { RA2_LOBBY_DATA_MAX = 1024, RA2_LOBBY_KEY_SIZE = 65 };

struct RA2LobbyMessage {
	unsigned int From;
	unsigned int To;
	int Kind;
	bool Paired;
	int Length;
	unsigned char Data[RA2_LOBBY_DATA_MAX];
};

RA2Lobby * RA2_Lobby_Open(char const * url, char const * key);
void RA2_Lobby_Close(RA2Lobby * lobby);
bool RA2_Lobby_Is_Open(RA2Lobby * lobby);

// This player's address, made from its public key, which is new in every run.
unsigned int RA2_Lobby_ID(RA2Lobby * lobby);
void RA2_Lobby_Public_Key(RA2Lobby * lobby, unsigned char * key);

void RA2_Lobby_Set_Channels(RA2Lobby * lobby, bool in_lobby, unsigned int const * pairs, int count);
// A message whose channel is not open is lost. To 0 is everyone in the lobby.
void RA2_Lobby_Send(RA2Lobby * lobby, int kind, unsigned int to, bool paired, void const * data, int length);
bool RA2_Lobby_Receive(RA2Lobby * lobby, RA2LobbyMessage & message);

// Encrypts for the owner of a public key, and signs; return the size, or 0 on failure. Unsealing
// fails unless the sender's address belongs to the key that signed.
int RA2_Lobby_Seal(RA2Lobby * lobby, unsigned char const * their_key, void const * data, int length, unsigned char * sealed, int size);
int RA2_Lobby_Unseal(RA2Lobby * lobby, unsigned int from, void const * sealed, int length, unsigned char * data, int size);
unsigned int RA2_Lobby_Key_ID(unsigned char const * key);
