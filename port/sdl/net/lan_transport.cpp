// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

#include "lan_transport.h"

#include "_keyboar.h"
#include "ipxaddr.h"
#include "keyboard.h"

#include <stdio.h>
#include <string.h>

#include <TargetConditionals.h>

int RA2_Local_Networks(unsigned int * addresses, unsigned int * masks, int count);

RA2LanInterfaceClass * RA2_Lan = NULL;

enum {
	LAN_FIRST_PORT = 1234,
	LAN_PORT_COUNT = 4,
	LAN_MAX_PEERS = 64,
	LAN_HELLO_PEERS = 16,
	LAN_HELLO_MS = 1000,
	LAN_SILENT_MS = 10000,
	LAN_SWEEP_MS = 50,
	LAN_SWEEP_HOSTS = 16,
	LAN_SO_BROADCAST = 0x20,
};

static char const HelloMagic[8] = { 'R', 'A', '2', 'L', 'A', 'N', '0', '1' };

#pragma pack(push, 1)
struct HelloPacket {
	char Magic[8];
	unsigned char IsReply;
	unsigned char Count;
	struct {
		unsigned int IP;
		unsigned short Port;
	} Known[LAN_HELLO_PEERS];
};
#pragma pack(pop)

enum { HELLO_HEADER = 10, HELLO_ENTRY = 6 };

static bool Trace(void)
{
	static bool const on = SDL_getenv("RA2_TRACE_LAN") != NULL;
	return on;
}

static unsigned char const * Bytes(unsigned int const & ip)
{
	return (unsigned char const *)&ip;
}

RA2LanInterfaceClass::RA2LanInterfaceClass(void) :
	Port(0),
	Searching(false),
	LastHello(0),
	LastSweep(0),
	SweepHost(0)
{
	RA2_Lan = this;
}

RA2LanInterfaceClass::~RA2LanInterfaceClass(void)
{
	Close();
	if (RA2_Lan == this) RA2_Lan = NULL;
}

bool RA2LanInterfaceClass::Open_Socket(SOCKET)
{
	if (!WinsockInitialised && !Init()) return false;
	Close_Socket();

	Socket = socket(AF_INET, SOCK_DGRAM, 0);
	if (Socket == INVALID_SOCKET) return false;

	// Each copy on one machine takes the next free port.
	bool bound = false;
	for (int i = 0; i < LAN_PORT_COUNT && !bound; i++) {
		struct sockaddr_in addr;
		memset(&addr, 0, sizeof(addr));
		addr.sin_family = AF_INET;
		addr.sin_port = htons((unsigned short)(LAN_FIRST_PORT + i));
		addr.sin_addr.s_addr = htonl(INADDR_ANY);
		if (bind(Socket, (LPSOCKADDR)&addr, sizeof(addr)) == 0) {
			Port = (unsigned short)(LAN_FIRST_PORT + i);
			bound = true;
		}
	}
	if (!bound) {
		Close_Socket();
		return false;
	}

	Set_Socket_Options();
	int on = 1;
	setsockopt(Socket, SOL_SOCKET, LAN_SO_BROADCAST, (char *)&on, sizeof(on));
	ULONG nonblocking = 1;
	ioctlsocket(Socket, FIONBIO, &nonblocking);
	if (Trace()) fprintf(stderr, "[lan] listening on port %d\n", Port);
	return true;
}

bool RA2LanInterfaceClass::Start_Listening(void)
{
	return Socket != INVALID_SOCKET;
}

void RA2LanInterfaceClass::Stop_Listening(void)
{
}

void RA2LanInterfaceClass::Set_Searching(bool searching)
{
	Searching = searching;
	LastHello = 0;
	LastSweep = 0;
	unsigned int now = SDL_GetTicks();
	for (size_t i = 0; i < Peers.size(); i++) Peers[i].LastHeard = now;
}

void RA2LanInterfaceClass::Send_Raw(void const *data, int length, unsigned int ip, unsigned short port)
{
	if (Socket == INVALID_SOCKET) return;
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	addr.sin_addr.s_addr = ip;
	sendto(Socket, (char const *)data, length, 0, (LPSOCKADDR)&addr, sizeof(addr));
}

void RA2LanInterfaceClass::Send_Game(void const *data, int length, unsigned int ip, unsigned short port)
{
	if (length <= 0 || length >= WS_INTERNET_BUFFER_LEN) return;
	WinsockBufferType packet;
	memset(&packet, 0, sizeof(packet));
	memcpy(packet.Buffer, data, length);
	packet.BufferLen = length;
	Build_Packet_CRC(&packet);

	unsigned char wire[WS_INTERNET_BUFFER_LEN + sizeof(packet.CRC)];
	memcpy(wire, &packet.CRC, sizeof(packet.CRC));
	memcpy(wire + sizeof(packet.CRC), data, length);
	Send_Raw(wire, length + (int)sizeof(packet.CRC), ip, port);
}

void RA2LanInterfaceClass::Send_Hello(unsigned int ip, unsigned short port, bool reply)
{
	HelloPacket hello;
	memset(&hello, 0, sizeof(hello));
	memcpy(hello.Magic, HelloMagic, sizeof(HelloMagic));
	hello.IsReply = reply;
	for (size_t i = 0; i < Peers.size() && hello.Count < LAN_HELLO_PEERS; i++) {
		if (Peers[i].IP == ip && Peers[i].Port == port) continue;
		hello.Known[hello.Count].IP = Peers[i].IP;
		hello.Known[hello.Count].Port = Peers[i].Port;
		hello.Count++;
	}
	Send_Raw(&hello, HELLO_HEADER + hello.Count * HELLO_ENTRY, ip, port);
}

RA2LanInterfaceClass::Peer *RA2LanInterfaceClass::Find_Peer(unsigned int ip, unsigned short port)
{
	for (size_t i = 0; i < Peers.size(); i++) {
		if (Peers[i].IP == ip && Peers[i].Port == port) return &Peers[i];
	}
	return NULL;
}

bool RA2LanInterfaceClass::Is_Self(unsigned int ip, unsigned short port) const
{
	if (port != Port) return false;
	for (size_t i = 0; i < Networks.size(); i++) {
		if (Networks[i].IP == ip) return true;
	}
	return false;
}

bool RA2LanInterfaceClass::Is_On_Network(unsigned int ip) const
{
	for (size_t i = 0; i < Networks.size(); i++) {
		if (((Networks[i].IP ^ ip) & Networks[i].Mask) == 0) return true;
	}
	return false;
}

void RA2LanInterfaceClass::Hear_Hello(unsigned char const *data, int length, unsigned int ip, unsigned short port)
{
	HelloPacket hello;
	memset(&hello, 0, sizeof(hello));
	memcpy(&hello, data, length < (int)sizeof(hello) ? length : (int)sizeof(hello));

	Peer *peer = Find_Peer(ip, port);
	if (peer == NULL) {
		if (Peers.size() >= LAN_MAX_PEERS) return;
		Peer fresh = { ip, port, 0 };
		Peers.push_back(fresh);
		peer = &Peers.back();
		if (Trace()) fprintf(stderr, "[lan] found %d.%d.%d.%d port %d\n", Bytes(ip)[0], Bytes(ip)[1], Bytes(ip)[2], Bytes(ip)[3], port);
	}
	peer->LastHeard = SDL_GetTicks();
	if (!hello.IsReply) Send_Hello(ip, port, true);

	// A copy that another copy knows is greeted directly, but only inside this local network.
	int count = (length - HELLO_HEADER) / HELLO_ENTRY;
	if (count > hello.Count) count = hello.Count;
	if (count > LAN_HELLO_PEERS) count = LAN_HELLO_PEERS;
	for (int i = 0; i < count; i++) {
		unsigned int other = hello.Known[i].IP;
		unsigned short other_port = hello.Known[i].Port;
		if (other_port < LAN_FIRST_PORT || other_port >= LAN_FIRST_PORT + LAN_PORT_COUNT) continue;
		if (!Is_Self(other, other_port) && Is_On_Network(other) && Find_Peer(other, other_port) == NULL) {
			Send_Hello(other, other_port, false);
		}
	}
}

void RA2LanInterfaceClass::Search(void)
{
	unsigned int now = SDL_GetTicks();
	if (LastHello == 0 || now - LastHello >= LAN_HELLO_MS) {
		LastHello = now ? now : 1;

		unsigned int ips[16];
		unsigned int masks[16];
		int count = RA2_Local_Networks(ips, masks, 16);
		Networks.clear();
		for (int i = 0; i < count; i++) {
			Network network = { ips[i], masks[i] };
			Networks.push_back(network);
		}

		if (!Searching) return;
		for (size_t i = 0; i < Peers.size(); ) {
			if (now - Peers[i].LastHeard > LAN_SILENT_MS) {
				if (Trace()) fprintf(stderr, "[lan] lost port %d\n", Peers[i].Port);
				Peers.erase(Peers.begin() + i);
			} else {
				i++;
			}
		}
		for (size_t n = 0; n < Networks.size(); n++) {
			for (int p = 0; p < LAN_PORT_COUNT; p++) {
				Send_Hello(Networks[n].IP | ~Networks[n].Mask, (unsigned short)(LAN_FIRST_PORT + p), false);
			}
		}
		for (size_t i = 0; i < Peers.size(); i++) {
			for (int p = 0; p < LAN_PORT_COUNT; p++) {
				unsigned short port = (unsigned short)(LAN_FIRST_PORT + p);
				if (!Is_Self(Peers[i].IP, port)) Send_Hello(Peers[i].IP, port, false);
			}
		}
	}

#if TARGET_OS_IPHONE
	// iOS neither sends nor receives broadcasts, so each address of the network is tried in turn.
	if (Searching && (LastSweep == 0 || now - LastSweep >= LAN_SWEEP_MS)) {
		LastSweep = now ? now : 1;
		for (int k = 0; k < LAN_SWEEP_HOSTS; k++) {
			SweepHost++;
			for (size_t n = 0; n < Networks.size(); n++) {
				unsigned int mask = ntohl(Networks[n].Mask);
				if (mask < 0xFFFFFC00u) mask = 0xFFFFFF00u;
				unsigned int span = ~mask;
				if (span < 2) continue;
				unsigned int host = htonl((ntohl(Networks[n].IP) & mask) | (SweepHost % (span - 1) + 1));
				if (host != Networks[n].IP) Send_Hello(host, LAN_FIRST_PORT, false);
			}
		}
	}
#endif
}

int RA2LanInterfaceClass::Read(void *buffer, int &buffer_len, void *address, int &address_len, unsigned short &port)
{
	Keyboard->Check();
	Search();

	if (Socket == INVALID_SOCKET) return 0;
	for (;;) {
		struct sockaddr_in from;
		int from_len = sizeof(from);
		int length = recvfrom(Socket, (char *)ReceiveBuffer, sizeof(ReceiveBuffer), 0, (LPSOCKADDR)&from, &from_len);
		if (length == SOCKET_ERROR) {
			// An unreachable peer reports here once; the packets behind it are still read.
			int error = WSAGetLastError();
			if (error == WSAECONNREFUSED || error == WSAEHOSTUNREACH || error == WSAEMSGSIZE) continue;
			return 0;
		}

		unsigned int ip = from.sin_addr.s_addr;
		unsigned short from_port = ntohs(from.sin_port);
		if (Is_Self(ip, from_port)) continue;
		if (length >= HELLO_HEADER && memcmp(ReceiveBuffer, HelloMagic, sizeof(HelloMagic)) == 0) {
			Hear_Hello(ReceiveBuffer, length, ip, from_port);
			continue;
		}

		Peer *peer = Find_Peer(ip, from_port);
		if (peer != NULL) peer->LastHeard = SDL_GetTicks();
		int size = Deliver(ReceiveBuffer, length, ip, from_port, buffer, buffer_len, address, address_len, port);
		if (size > 0) return size;
	}
}

int RA2LanInterfaceClass::Deliver(void const *data, int length, unsigned int ip, unsigned short from_port, void *buffer, int &buffer_len, void *address, int &address_len, unsigned short &port)
{
	WinsockBufferType packet;
	int size = length - (int)sizeof(packet.CRC);
	if (size <= 0 || size > buffer_len || size >= WS_INTERNET_BUFFER_LEN) return 0;
	memset(packet.Buffer, 0, sizeof(packet.Buffer));
	packet.BufferLen = size;
	memcpy(&packet.CRC, data, sizeof(packet.CRC));
	memcpy(packet.Buffer, (unsigned char const *)data + sizeof(packet.CRC), size);
	if (!Passes_CRC_Check(&packet)) return 0;

	// The game's address of a player: the port as its network, the IP as its node.
	unsigned char where[16];
	memset(where, 0, sizeof(where));
	memcpy(where, &from_port, sizeof(from_port));
	memcpy(where + sizeof(NetNumType), &ip, sizeof(ip));
	if (address_len > (int)sizeof(where)) address_len = sizeof(where);
	memcpy(address, where, address_len);

	memcpy(buffer, packet.Buffer, size);
	buffer_len = size;
	port = from_port;
	return size;
}

void RA2LanInterfaceClass::WriteTo(void *buffer, int buffer_len, void *address, int, bool alternate, bool, unsigned short port)
{
	if (address == NULL || ((IPXAddressClass *)address)->Is_Broadcast()) {
		Broadcast(buffer, buffer_len, alternate);
		return;
	}
	NetNumType net;
	NetNodeType node;
	((IPXAddressClass *)address)->Get_Address(net, node);
	unsigned int ip;
	memcpy(&ip, node, sizeof(ip));
	if (port == 0) memcpy(&port, net, sizeof(port));
	Send_Game(buffer, buffer_len, ip, port ? port : (unsigned short)LAN_FIRST_PORT);
}

void RA2LanInterfaceClass::Broadcast(void *buffer, int buffer_len, bool)
{
	for (size_t i = 0; i < Peers.size(); i++) {
		Send_Game(buffer, buffer_len, Peers[i].IP, Peers[i].Port);
	}
}
