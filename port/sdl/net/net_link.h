// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
#pragma once

// An address on the internet; IP holds 4 or 16 bytes, by Family.
struct RA2Endpoint {
	unsigned char Family;
	unsigned char IP[16];
	unsigned short Port;
};
bool RA2_Endpoint_Same(RA2Endpoint const & a, RA2Endpoint const & b);

// A UDP socket that talks to one named host and to other players, over IPv4 where the host has it.
// The name is looked up in the background.
struct RA2NetLink;

enum RA2LinkState { RA2LINK_LOOKING_UP, RA2LINK_OPEN, RA2LINK_FAILED };

RA2NetLink * RA2_Link_Open(char const * host, int port);
void RA2_Link_Close(RA2NetLink * link);
RA2LinkState RA2_Link_State(RA2NetLink * link);
void RA2_Link_Send(RA2NetLink * link, void const * data, int length);
// Returns the size of the next packet, or 0 when none waits.
int RA2_Link_Receive(RA2NetLink * link, void * buffer, int size, RA2Endpoint & from);
void RA2_Link_Send_To(RA2NetLink * link, RA2Endpoint const & to, void const * data, int length);
bool RA2_Link_Is_Host(RA2NetLink * link, RA2Endpoint const & from);
unsigned short RA2_Link_Local_Port(RA2NetLink * link);
