// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include <stdint.h>

namespace {

inline uint32_t Sign(uint32_t value)
{
	return value >> 31;
}

// Sutherland outcode: bit 3 left, bit 2 right, bit 1 bottom, bit 0 top, set when outside.
inline uint32_t Outcode(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
	uint32_t code = (Sign(x) << 3) | (Sign(x - width - 1) << 2) | (Sign(y) << 1) | Sign(y - height - 1);
	return code ^ 5;
}

}

extern "C" {

// Clips the rectangle to the window: -1 when it lies outside, 0 when it was inside, 1 when
// it was cut to fit.
int __cdecl Clip_Rect(int * x, int * y, int * w, int * h, int width, int height)
{
	uint32_t x0 = (uint32_t)*x;
	uint32_t y0 = (uint32_t)*y;
	uint32_t x1 = x0 + (uint32_t)*w;
	uint32_t y1 = y0 + (uint32_t)*h;
	uint32_t code0 = Outcode(x0, y0, (uint32_t)width, (uint32_t)height);
	uint32_t code1 = Outcode(x1, y1, (uint32_t)width, (uint32_t)height);

	if (code0 & code1) return -1;
	if ((code0 | code1) == 0) return 0;

	if (code0 & 8) {
		int left = *x;
		*x = 0;
		*w = (int)((uint32_t)*w + (uint32_t)left);
	}
	if (code0 & 2) {
		int top = *y;
		*y = 0;
		*h = (int)((uint32_t)*h + (uint32_t)top);
	}
	if (code1 & 4) {
		int left = *x;
		*w = (int)((uint32_t)width - (uint32_t)left);
		if (width <= left) return -1;
	}
	if (code1 & 1) {
		int top = *y;
		*h = (int)((uint32_t)height - (uint32_t)top);
		if (height <= top) return -1;
	}
	return 1;
}

// Moves the rectangle inside the window along each axis it sticks out of; returns 1 when it
// was moved.
int __cdecl Confine_Rect(int * x, int * y, int w, int h, int width, int height)
{
	int result = 0;

	uint32_t neg = 0u - (uint32_t)*x;
	uint32_t over = (uint32_t)w + (uint32_t)*x - (uint32_t)width - 1;
	if ((int32_t)(neg & over) >= 0) {
		result = 1;
		if ((int32_t)neg < 0) {
			*x = (int)((uint32_t)*x - (over + 1));
		} else {
			*x = 0;
		}
	}

	neg = 0u - (uint32_t)*y;
	over = (uint32_t)h + (uint32_t)*y - (uint32_t)height - 1;
	if ((int32_t)(neg & over) >= 0) {
		result = 1;
		if ((int32_t)neg < 0) {
			*y = (int)((uint32_t)*y - (over + 1));
		} else {
			*y = 0;
		}
	}
	return result;
}

}
