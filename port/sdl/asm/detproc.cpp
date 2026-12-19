// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include <stdint.h>
#include <string.h>
#include "asm_support.h"

// The processor is reported as a Pentium Pro class Intel part with MMX and CMOV,
// which is what the original's CPUID probe sees on any machine that runs it.
static const uint8_t PortCPUFamily = 6;
static const uint8_t PortCPUModel = 8;

extern "C" {

char UseCMOV = 0;
char HasCMOV = 0;
char UseMMX = 0;
char CPUType = 0;
char CPUModel = 0;
char VendorID[19] = "Not available";

bool __cdecl Detect_MMX_Availability(void)
{
	CPUModel = 0;
	memcpy(&VendorID[0], "Genu", 4);
	memcpy(&VendorID[4], "ineI", 4);
	memcpy(&VendorID[8], "ntel", 4);
	memcpy(&VendorID[12], " \0\0\0", 4);
	CPUModel = (char)PortCPUModel;
	CPUType = (char)PortCPUFamily;
	UseMMX = 1;
	return true;
}

bool __cdecl Detect_CMOV_Availability(void)
{
	if ((unsigned char)CPUType < 5) {
		UseCMOV = 0;
		HasCMOV = 0;
		return false;
	}
	if ((unsigned char)CPUType <= 5) {
		UseCMOV = 0;
		HasCMOV = 1;
		return true;
	}
	UseCMOV = 1;
	HasCMOV = 1;
	return true;
}

unsigned int __cdecl Get_CPU_Clock(unsigned int & high)
{
	uint64_t stamp = RA2_Read_Timestamp();
	high = (unsigned int)(stamp >> 32);
	return (unsigned int)stamp;
}

unsigned short __cdecl Processor(void)
{
	return 2;
}

}
