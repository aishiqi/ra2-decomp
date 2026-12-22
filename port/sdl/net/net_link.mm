// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

#include "net_link.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <memory>
#include <string>
#include <thread>

struct Lookup {
	std::atomic<int> State{RA2LINK_LOOKING_UP};
	std::atomic<bool> Abandoned{false};
	int Socket = -1;
	RA2Endpoint Host;
};

struct RA2NetLink {
	std::shared_ptr<Lookup> Shared;
};

bool RA2_Endpoint_Same(RA2Endpoint const & a, RA2Endpoint const & b)
{
	return a.Family == b.Family && a.Port == b.Port && memcmp(a.IP, b.IP, a.Family == 6 ? 16 : 4) == 0;
}

static RA2Endpoint To_Endpoint(sockaddr const * address)
{
	RA2Endpoint endpoint;
	memset(&endpoint, 0, sizeof(endpoint));
	if (address->sa_family == AF_INET6) {
		sockaddr_in6 const * in6 = (sockaddr_in6 const *)address;
		endpoint.Family = 6;
		memcpy(endpoint.IP, &in6->sin6_addr, 16);
		endpoint.Port = ntohs(in6->sin6_port);
	} else {
		sockaddr_in const * in = (sockaddr_in const *)address;
		endpoint.Family = 4;
		memcpy(endpoint.IP, &in->sin_addr, 4);
		endpoint.Port = ntohs(in->sin_port);
	}
	return endpoint;
}

static bool Has_Route(addrinfo const * address)
{
	int fd = socket(address->ai_family, SOCK_DGRAM, 0);
	if (fd < 0) return false;
	bool reached = connect(fd, address->ai_addr, address->ai_addrlen) == 0;
	close(fd);
	return reached;
}

static int Open_Socket(int family)
{
	int fd = socket(family, SOCK_DGRAM, 0);
	if (fd < 0) return -1;
	sockaddr_storage any;
	memset(&any, 0, sizeof(any));
	any.ss_family = family;
	any.ss_len = family == AF_INET6 ? sizeof(sockaddr_in6) : sizeof(sockaddr_in);
	if (bind(fd, (sockaddr *)&any, any.ss_len) != 0) {
		close(fd);
		return -1;
	}
	int on = 1;
	setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
	int size = 256 * 1024;
	setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
	return fd;
}

static void Look_Up(std::shared_ptr<Lookup> shared, std::string host, int port)
{
	addrinfo hints;
	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_DGRAM;
	char service[16];
	snprintf(service, sizeof(service), "%d", port);
	addrinfo * list = NULL;
	int found = -1;
	if (getaddrinfo(host.c_str(), service, &hints, &list) == 0) {
		int const families[] = { AF_INET, AF_INET6 };
		for (int family : families) {
			for (addrinfo * i = list; i != NULL && found < 0; i = i->ai_next) {
				if (i->ai_family == family && Has_Route(i)) {
					found = Open_Socket(family);
					shared->Host = To_Endpoint(i->ai_addr);
				}
			}
		}
		freeaddrinfo(list);
	}
	shared->Socket = found;
	shared->State = found >= 0 ? RA2LINK_OPEN : RA2LINK_FAILED;
	if (shared->Abandoned.exchange(true) && found >= 0) close(found);
}

RA2NetLink * RA2_Link_Open(char const * host, int port)
{
	RA2NetLink * link = new RA2NetLink;
	link->Shared = std::make_shared<Lookup>();
	std::thread(Look_Up, link->Shared, std::string(host), port).detach();
	return link;
}

void RA2_Link_Close(RA2NetLink * link)
{
	if (link == NULL) return;
	// Whichever of this and the lookup comes second closes the socket.
	if (link->Shared->Abandoned.exchange(true) && link->Shared->Socket >= 0) close(link->Shared->Socket);
	delete link;
}

RA2LinkState RA2_Link_State(RA2NetLink * link)
{
	return link == NULL ? RA2LINK_FAILED : (RA2LinkState)link->Shared->State.load();
}

void RA2_Link_Send(RA2NetLink * link, void const * data, int length)
{
	if (RA2_Link_State(link) == RA2LINK_OPEN) RA2_Link_Send_To(link, link->Shared->Host, data, length);
}

void RA2_Link_Send_To(RA2NetLink * link, RA2Endpoint const & to, void const * data, int length)
{
	if (RA2_Link_State(link) != RA2LINK_OPEN || to.Family != link->Shared->Host.Family) return;
	if (to.Family == 6) {
		sockaddr_in6 address;
		memset(&address, 0, sizeof(address));
		address.sin6_len = sizeof(address);
		address.sin6_family = AF_INET6;
		address.sin6_port = htons(to.Port);
		memcpy(&address.sin6_addr, to.IP, 16);
		sendto(link->Shared->Socket, data, length, 0, (sockaddr *)&address, sizeof(address));
	} else {
		sockaddr_in address;
		memset(&address, 0, sizeof(address));
		address.sin_len = sizeof(address);
		address.sin_family = AF_INET;
		address.sin_port = htons(to.Port);
		memcpy(&address.sin_addr, to.IP, 4);
		sendto(link->Shared->Socket, data, length, 0, (sockaddr *)&address, sizeof(address));
	}
}

bool RA2_Link_Is_Host(RA2NetLink * link, RA2Endpoint const & from)
{
	return RA2_Link_State(link) == RA2LINK_OPEN && RA2_Endpoint_Same(link->Shared->Host, from);
}

unsigned short RA2_Link_Local_Port(RA2NetLink * link)
{
	if (RA2_Link_State(link) != RA2LINK_OPEN) return 0;
	sockaddr_storage address;
	socklen_t size = sizeof(address);
	if (getsockname(link->Shared->Socket, (sockaddr *)&address, &size) != 0) return 0;
	return To_Endpoint((sockaddr *)&address).Port;
}

int RA2_Link_Receive(RA2NetLink * link, void * buffer, int size, RA2Endpoint & from)
{
	if (RA2_Link_State(link) != RA2LINK_OPEN) return 0;
	// An error left by an earlier packet reports here once; the packets behind it are still read.
	for (int tries = 0; tries < 4; tries++) {
		sockaddr_storage address;
		socklen_t address_size = sizeof(address);
		ssize_t length = recvfrom(link->Shared->Socket, buffer, size, 0, (sockaddr *)&address, &address_size);
		if (length > 0) {
			from = To_Endpoint((sockaddr *)&address);
			return (int)length;
		}
		if (length < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
	}
	return 0;
}
