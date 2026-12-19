// SPDX-License-Identifier: MIT
// Shared helpers of the portable replacements for the game's assembly routines.
#pragma once

#include <stdint.h>

extern "C" {
	// A monotonic counter standing in for the processor time stamp counter.
	uint64_t RA2_Read_Timestamp(void);
	extern char UseCMOV;
	extern char HasCMOV;
	extern char UseMMX;
	extern char CPUType;
	extern char CPUModel;
}
