// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include <stdint.h>

namespace {

// A deform point as the routine reads it: the height, then a flag dword whose bit 0 marks
// the point rigid and whose bit 1 the routine sets on a point it moved.
struct DeformPointRaw {
	int32_t Height;
	uint8_t Flags[4];
};

static_assert(sizeof(DeformPointRaw) == 8, "deform points are eight bytes");

const uint32_t RampHalfHeight = 12;

inline uint32_t Abs_Difference(int32_t a, int32_t b)
{
	int32_t diff = (int32_t)((uint32_t)a - (uint32_t)b);
	return diff < 0 ? 0u - (uint32_t)diff : (uint32_t)diff;
}

}

extern "C" {

extern void * DeformPoints;

int DeformPointHeight = 0;
int DeformPointWidth = 0;
int DeformPointXAdd = 0;
int DeformPointYAdd = 0;

// Pulls the eight neighbours of the point to within a ramp's half height of it, recursing
// into each one moved; fails on a rigid neighbour too far away unless forced.
bool Asm_Ripple_Deform_Points(int startpointx, int startpointy, int general_direction, bool forced)
{
	DeformPointRaw * points = (DeformPointRaw *)DeformPoints;
	int32_t start = points[(int32_t)((uint32_t)startpointy * (uint32_t)DeformPointWidth + (uint32_t)startpointx)].Height;

	for (int dy = -1; dy < 2; dy++) {
		for (int dx = -1; dx < 2; dx++) {
			if ((dy | dx) == 0) continue;
			int x = startpointx + dx;
			int y = startpointy + dy;
			DeformPointRaw * point = &points[(int32_t)((uint32_t)y * (uint32_t)DeformPointWidth + (uint32_t)x)];

			if (point->Flags[0] & 1) {
				if (forced) continue;
				if (Abs_Difference(point->Height, start) <= RampHalfHeight) continue;
				return false;
			}

			if (Abs_Difference(point->Height, start) <= RampHalfHeight) continue;
			if (general_direction == 1) {
				if ((uint32_t)point->Height < (uint32_t)start) {
					point->Height = (int32_t)((uint32_t)start - RampHalfHeight);
					point->Flags[0] |= 2;
				}
			} else {
				if ((uint32_t)point->Height > (uint32_t)start) {
					point->Height = (int32_t)((uint32_t)start + RampHalfHeight);
					point->Flags[0] |= 2;
				}
			}
			if (Asm_Ripple_Deform_Points(x, y, general_direction, forced)) continue;
			if (forced) continue;
			return false;
		}
	}
	return true;
}

}
