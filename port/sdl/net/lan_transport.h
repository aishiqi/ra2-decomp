// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
#pragma once

#include "wsproto.h"

#include <vector>

// Carries the game's local-network traffic over UDP. Copies find each other with small hello
// packets, and a game broadcast goes to each copy found.
class RA2LanInterfaceClass : public WinsockInterfaceClass {
	public:
		RA2LanInterfaceClass(void);
		virtual ~RA2LanInterfaceClass(void) override;

		virtual int Read(void *buffer, int &buffer_len, void *address, int &address_len, unsigned short &port) override;
		virtual void WriteTo(void *buffer, int buffer_len, void *address, int address_len, bool alternate, bool flag, unsigned short port) override;
		virtual void Broadcast(void *buffer, int buffer_len, bool alternate) override;
		virtual bool Start_Listening(void) override;
		virtual void Stop_Listening(void) override;
		virtual ProtocolEnum Get_Protocol(void) override { return PROTOCOL_UDP; }
		virtual bool Open_Socket(SOCKET socketnum) override;

		// While searching, looks for other copies and forgets those gone silent.
		virtual void Set_Searching(bool searching);
		int Peer_Count(void) const { return (int)Peers.size(); }

	protected:
		virtual void Send_Raw(void const *data, int length, unsigned int ip, unsigned short port);
		void Send_Game(void const *data, int length, unsigned int ip, unsigned short port);
		// Hands a received game packet to the game; returns its size, or 0 if it is damaged.
		int Deliver(void const *data, int length, unsigned int ip, unsigned short from_port, void *buffer, int &buffer_len, void *address, int &address_len, unsigned short &port);

	private:
		// Addresses are in network byte order, ports in host byte order.
		struct Peer {
			unsigned int IP;
			unsigned short Port;
			unsigned int LastHeard;
		};
		struct Network {
			unsigned int IP;
			unsigned int Mask;
		};

		void Search(void);
		void Send_Hello(unsigned int ip, unsigned short port, bool reply);
		void Hear_Hello(unsigned char const *data, int length, unsigned int ip, unsigned short port);
		Peer *Find_Peer(unsigned int ip, unsigned short port);
		bool Is_Self(unsigned int ip, unsigned short port) const;
		bool Is_On_Network(unsigned int ip) const;

		std::vector<Peer> Peers;
		std::vector<Network> Networks;
		unsigned short Port;
		bool Searching;
		unsigned int LastHello;
		unsigned int LastSweep;
		unsigned int SweepHost;
};

// The LAN transport in use, or NULL when the game is not in local network play.
extern RA2LanInterfaceClass * RA2_Lan;
