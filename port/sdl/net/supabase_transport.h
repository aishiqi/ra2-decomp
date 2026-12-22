// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
#pragma once

#include "internet_transport.h"
#include "supabase_lobby.h"

extern bool RA2_Internet_Direct_Allowed;
bool RA2_Is_Private(unsigned char const * ip);

// Internet play without a game server. Players meet over a Supabase project, learn their public
// addresses from a STUN server, and tell them to each other encrypted. Packets for a player without
// a direct connection go over Supabase.
class RA2SupabaseInterfaceClass : public RA2InternetInterfaceClass {
	public:
		RA2SupabaseInterfaceClass(char const *url, char const *key);
		virtual ~RA2SupabaseInterfaceClass(void) override;

	protected:
		virtual void Service_Link(void) override;
		virtual void Send_Want(void) override;
		virtual void Send_Through_Server(unsigned int id, void const *data, int length) override;
		virtual int Read_Server(void *buffer, int &buffer_len, void *address, int &address_len, unsigned short &port) override;
		virtual bool Hear_Host(unsigned char const *packet, int length) override;

	private:
		struct Announcement {
			unsigned int Hash;
			unsigned int Time;
		};

		void Set_Channels(void);
		void Tell_Address(Partner &partner, unsigned char const *their_key);
		void Hear_Address(Partner &partner, unsigned char const *data, int length);

		RA2Lobby *Lobby;
		int StunServer;
		unsigned char StunID[12];
		unsigned int LastStun;
		unsigned int Started;
		bool HasPublic;
		RA2Endpoint Public;
		bool ChannelLobby;
		std::vector<unsigned int> ChannelPartners;
		std::vector<Announcement> Announced;
		int Sent;
		unsigned int LastReport;
};
