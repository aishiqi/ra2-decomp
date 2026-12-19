// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors; 2026 OpenTS contributors

#include <fenv.h>
#include <math.h>
#include <stdint.h>

extern "C" int FPU_FLAG;

namespace {

// The x87 control word as the process starts: all exceptions masked, 53-bit precision,
// round to nearest. Its rounding field is kept in the host floating-point environment.
uint32_t ControlWord = 0x027F;

uint32_t Read_Control_Word(void)
{
	uint32_t rc = 0x0000;
	switch (fegetround()) {
		case FE_DOWNWARD: rc = 0x0400; break;
		case FE_UPWARD: rc = 0x0800; break;
		case FE_TOWARDZERO: rc = 0x0C00; break;
		default: break;
	}
	return (ControlWord & ~0x0C00u) | rc;
}

void Load_Control_Word(uint32_t word)
{
	static const int modes[4] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
	ControlWord = word & 0xFFFF;
	fesetround(modes[(word >> 10) & 3]);
}

// Loads FPU_FLAG into the control word when it differs, as the original's _ftol does.
void Sync_Control_Word(void)
{
	if (Read_Control_Word() != (uint32_t)FPU_FLAG) {
		Load_Control_Word((uint32_t)FPU_FLAG);
	}
}

}

extern "C" {

// Returns the address its caller resumes at.
__attribute__((noinline)) uintptr_t __cdecl sub_6B2310(void)
{
	return (uintptr_t)__builtin_return_address(0);
}

// Float-to-integer casts before this point have loaded FPU_FLAG into the control word
// through _ftol; the word in force is then recorded in FPU_FLAG.
void __cdecl set_control_word(void)
{
	Sync_Control_Word();
	FPU_FLAG = (int)(Read_Control_Word() & 0xFFFF);
}

// Converts to a 64-bit integer in the rounding mode of FPU_FLAG, leaving that mode in force;
// out of range gives 8000000000000000h.
int64_t __cdecl _ftol(double value)
{
	Sync_Control_Word();
	double r = nearbyint(value);
	if (!(r >= -9223372036854775808.0 && r < 9223372036854775808.0)) return INT64_MIN;
	return (int64_t)r;
}

}
