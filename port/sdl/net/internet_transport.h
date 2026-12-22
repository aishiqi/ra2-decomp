// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
#pragma once

#include "lan_transport.h"
#include "net_link.h"

// Carries the same traffic as the local network over the internet. A game server gives every player
// an address and introduces the players of a game, who then connect directly; packets for a player
// without a direct connection go through the server.
class RA2InternetInterfaceClass : public RA2LanInterfaceClass {
	public:
		enum StateType { CONNECTING, CONNECTED, LOST, NOT_FOUND, FULL };

		RA2InternetInterfaceClass(char const *host, int port);
		virtual ~RA2InternetInterfaceClass(void) override;

		virtual int Read(void *buffer, int &buffer_len, void *address, int &address_len, unsigned short &port) override;
		virtual void Broadcast(void *buffer, int buffer_len, bool alternate) override;
		virtual bool Start_Listening(void) override { return true; }
		virtual bool Open_Socket(SOCKET socketnum) override;
		virtual void Set_Searching(bool searching) override;

		StateType State(void) const { return Condition; }
		int Players_Online(void) const { return Online; }

		// Names the players to connect to directly, by the addresses the server gave them.
		void Set_Partners(unsigned int const *ids, int count);
		bool Is_Direct(unsigned int id);

	protected:
		virtual void Send_Raw(void const *data, int length, unsigned int ip, unsigned short port) override;

		struct Partner {
			unsigned int ID;
			bool Introduced;
			bool WasDirect;
			unsigned char Key[8];
			std::vector<RA2Endpoint> Candidates;
			// Addresses the partner has proved it sends from.
			std::vector<RA2Endpoint> Proved;
			RA2Endpoint Direct;
			unsigned int LastAnswer;
			unsigned int LastPunch;
			unsigned int LastWant;
			unsigned int Since;
			// This player's part of the key, where the players make it between them.
			unsigned char KeyPart[8];
			// Whether the partner has been heard on the channel of the two players.
			bool OnChannel;
		};

		// What the way of finding each other decides: keeping in touch with it, asking to be
		// introduced, sending a game packet by it (to 0 is everyone), and reading it.
		virtual void Service_Link(void);
		virtual void Send_Want(void);
		virtual void Send_Through_Server(unsigned int id, void const *data, int length);
		virtual int Read_Server(void *, int &, void *, int &, unsigned short &) { return 0; }
		virtual bool Hear_Host(unsigned char const *, int) { return false; }

		bool Reaches_Partner(void) const;
		void Introduce(Partner &partner, std::vector<RA2Endpoint> const &candidates, unsigned char const *key);

		Partner *Find_Partner(unsigned int id);
		bool Is_Direct(Partner const &partner) const;
		bool Has_Proved(Partner const &partner, RA2Endpoint const &from) const;
		void Prove(Partner &partner, RA2Endpoint const &from);
		void Service_Partners(void);
		void Send_Punch(Partner &partner, RA2Endpoint const &to, bool answer);
		void Hear_Peer(unsigned char const *packet, int length);
		void Hear_Punch(unsigned char const *packet, int length, RA2Endpoint const &from);
		void Send_Hello_To_Server(void);

		char Host[256];
		int ServerPort;
		RA2NetLink *Link;
		StateType Condition;
		int Online;
		bool InLobby;
		unsigned char Token[16];
		unsigned char Cookie[8];
		unsigned int LastHello;
		unsigned int LastHeard;
		unsigned int LastOpened;
		unsigned int MyID;
		unsigned int LastWant;
		std::vector<Partner> Partners;
};

// Whether network play goes through the server. False is returned when no server is set.
bool RA2_Internet_Select(bool internet);
bool RA2_Internet_Selected(void);
bool RA2_Internet_Argument(char const * arg);

// The transport for the kind of network play selected.
RA2LanInterfaceClass * RA2_New_Transport(void);
