// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include <stdint.h>
#include <string.h>

extern "C" unsigned short * HicolorTable;

namespace {

inline void Put32(uint8_t * dst, uint32_t value)
{
	memcpy(dst, &value, 4);
}

inline void Put16(uint8_t * dst, uint16_t value)
{
	memcpy(dst, &value, 2);
}

inline void Copy32(uint8_t * dst, uint8_t const * src)
{
	memcpy(dst, src, 4);
}

inline uint32_t Byte4(uint8_t value)
{
	return value * 0x01010101u;
}

// Walks the pointer table, one block per entry: the low byte of each block's index comes
// from the first half of the table and the high byte from the second; at least one row.
template<class Block>
void UnVQ(uint8_t const * codebook, uint8_t const * pointers, uint8_t * buffer, uint32_t blocksperrow, uint32_t numrows, uint32_t rowoffset, Block block)
{
	uint32_t entries = numrows * blocksperrow;
	uint8_t const * src = pointers;
	uint8_t const * data_end = pointers + entries;
	uint8_t * row = buffer;
	do {
		uint8_t * dst = row;
		uint32_t count = blocksperrow;
		do {
			uint8_t lo = src[0];
			uint8_t hi = src[entries];
			src++;
			dst = block(dst, codebook, lo, hi);
		} while (--count != 0);
		row += rowoffset;
	} while (src < data_end);
}

// 16-bit 4x4 blocks: a codebook entry of four 8-byte rows, or a HicolorTable colour.
uint8_t * C1_Table_Block(uint8_t * dst, uint8_t const * codebook, uint32_t bw, uint8_t lo, uint8_t hi, bool alt)
{
	uint32_t index = (uint32_t)lo | ((uint32_t)hi << 8);
	if (hi & 0x80) {
		uint16_t c = HicolorTable[index & 0x7FFF];
		uint32_t v = (uint32_t)c | ((uint32_t)c << 16);
		Put32(dst, v); Put32(dst + 4, v);
		if (alt) {
			Put32(dst + bw * 2, v); Put32(dst + bw * 2 + 4, v);
		} else {
			Put32(dst + bw, v); Put32(dst + bw + 4, v);
			Put32(dst + bw * 2, v); Put32(dst + bw * 2 + 4, v);
			Put32(dst + bw * 3, v); Put32(dst + bw * 3 + 4, v);
		}
	} else {
		uint8_t const * e = codebook + index * 32;
		Copy32(dst, e); Copy32(dst + 4, e + 4);
		if (alt) {
			Copy32(dst + bw * 2, e + 16); Copy32(dst + bw * 2 + 4, e + 20);
		} else {
			Copy32(dst + bw, e + 8); Copy32(dst + bw + 4, e + 12);
			Copy32(dst + bw * 2, e + 16); Copy32(dst + bw * 2 + 4, e + 20);
			Copy32(dst + bw * 3, e + 24); Copy32(dst + bw * 3 + 4, e + 28);
		}
	}
	return dst + 8;
}

}

extern "C" {

void __cdecl ASM_UnVQ1_C1_TABLE(unsigned char * codebook, unsigned char * pointers, unsigned char * buffer, unsigned long blocksperrow, unsigned long numrows, unsigned long bufwidth)
{
	uint32_t bw = (uint32_t)bufwidth * 2;
	UnVQ(codebook, pointers, buffer, (uint32_t)blocksperrow, (uint32_t)numrows, bw * 4,
		[bw](uint8_t * dst, uint8_t const * cb, uint8_t lo, uint8_t hi) {return C1_Table_Block(dst, cb, bw, lo, hi, false);});
}

// Writes only the first and third rows of each block.
void __cdecl ASM_UnVQ1_C1_TABLE_ALT(unsigned char * codebook, unsigned char * pointers, unsigned char * buffer, unsigned long blocksperrow, unsigned long numrows, unsigned long bufwidth)
{
	uint32_t bw = (uint32_t)bufwidth * 2;
	UnVQ(codebook, pointers, buffer, (uint32_t)blocksperrow, (uint32_t)numrows, bw * 4,
		[bw](uint8_t * dst, uint8_t const * cb, uint8_t lo, uint8_t hi) {return C1_Table_Block(dst, cb, bw, lo, hi, true);});
}

void __cdecl ASM_UnVQ_4x2(unsigned char * codebook, unsigned char * pointers, unsigned char * buffer, unsigned long blocksperrow, unsigned long numrows, unsigned long bufwidth)
{
	uint32_t bw = (uint32_t)bufwidth;
	UnVQ(codebook, pointers, buffer, (uint32_t)blocksperrow, (uint32_t)numrows, bw * 2,
		[bw](uint8_t * dst, uint8_t const * cb, uint8_t lo, uint8_t hi) {
			if (hi == 0xFF) {
				uint32_t v = Byte4(lo);
				Put32(dst, v); Put32(dst + bw, v);
			} else {
				uint8_t const * e = cb + ((uint32_t)lo | ((uint32_t)hi << 8)) * 8;
				Copy32(dst, e); Copy32(dst + bw, e + 4);
			}
			return dst + 4;
		});
}

void __cdecl ASM_UnVQ_4x4(unsigned char * codebook, unsigned char * pointers, unsigned char * buffer, unsigned long blocksperrow, unsigned long numrows, unsigned long bufwidth)
{
	uint32_t bw = (uint32_t)bufwidth;
	UnVQ(codebook, pointers, buffer, (uint32_t)blocksperrow, (uint32_t)numrows, bw * 4,
		[bw](uint8_t * dst, uint8_t const * cb, uint8_t lo, uint8_t hi) {
			if (hi == 0xFF) {
				uint32_t v = Byte4(lo);
				Put32(dst, v); Put32(dst + bw, v); Put32(dst + bw * 2, v); Put32(dst + bw * 3, v);
			} else {
				uint8_t const * e = cb + ((uint32_t)lo | ((uint32_t)hi << 8)) * 16;
				Copy32(dst, e); Copy32(dst + bw, e + 4); Copy32(dst + bw * 2, e + 8); Copy32(dst + bw * 3, e + 12);
			}
			return dst + 4;
		});
}

// Draws every other pixel of the first and third rows of each 4x4 block.
void __cdecl ASM_UnVQ_4x4_HALF(unsigned char * codebook, unsigned char * pointers, unsigned char * buffer, unsigned long blocksperrow, unsigned long numrows, unsigned long bufwidth)
{
	uint32_t bw = (uint32_t)bufwidth;
	UnVQ(codebook, pointers, buffer, (uint32_t)blocksperrow, (uint32_t)numrows, bw * 2,
		[bw](uint8_t * dst, uint8_t const * cb, uint8_t lo, uint8_t hi) {
			if (hi == 0xFF) {
				uint16_t v = (uint16_t)(lo | (lo << 8));
				Put16(dst, v); Put16(dst + bw, v);
			} else {
				uint8_t const * e = cb + ((uint32_t)lo | ((uint32_t)hi << 8)) * 16;
				Put16(dst, (uint16_t)(e[0] | (e[2] << 8)));
				Put16(dst + bw, (uint16_t)(e[8] | (e[10] << 8)));
			}
			return dst + 2;
		});
}

// As ASM_UnVQ_4x4_HALF with 8-byte codebook entries, still reading bytes 8 and 10.
void __cdecl ASM_UnVQ_6(unsigned char * codebook, unsigned char * pointers, unsigned char * buffer, unsigned long blocksperrow, unsigned long numrows, unsigned long bufwidth)
{
	uint32_t bw = (uint32_t)bufwidth;
	UnVQ(codebook, pointers, buffer, (uint32_t)blocksperrow, (uint32_t)numrows, bw * 2,
		[bw](uint8_t * dst, uint8_t const * cb, uint8_t lo, uint8_t hi) {
			if (hi == 0xFF) {
				uint16_t v = (uint16_t)(lo | (lo << 8));
				Put16(dst, v); Put16(dst + bw, v);
			} else {
				uint8_t const * e = cb + ((uint32_t)lo | ((uint32_t)hi << 8)) * 8;
				Put16(dst, (uint16_t)(e[0] | (e[2] << 8)));
				Put16(dst + bw, (uint16_t)(e[8] | (e[10] << 8)));
			}
			return dst + 2;
		});
}

// 16-bit 4x4 blocks whose one-colour entries hold the pixel itself in the low 15 bits.
void __cdecl ASM_UnVQ1_C1_4x4(unsigned char * codebook, unsigned char * pointers, unsigned char * buffer, unsigned long blocksperrow, unsigned long numrows, unsigned long bufwidth)
{
	uint32_t bw = (uint32_t)bufwidth * 2;
	UnVQ(codebook, pointers, buffer, (uint32_t)blocksperrow, (uint32_t)numrows, bw * 4,
		[bw](uint8_t * dst, uint8_t const * cb, uint8_t lo, uint8_t hi) {
			uint32_t index = (uint32_t)lo | ((uint32_t)hi << 8);
			if (hi & 0x80) {
				uint32_t c = index & 0x7FFF;
				uint32_t v = c | (c << 16);
				for (uint32_t r = 0; r < 4; r++) {
					Put32(dst + bw * r, v); Put32(dst + bw * r + 4, v);
				}
			} else {
				uint8_t const * e = cb + index * 32;
				for (uint32_t r = 0; r < 4; r++) {
					Copy32(dst + bw * r, e + r * 8); Copy32(dst + bw * r + 4, e + r * 8 + 4);
				}
			}
			return dst + 8;
		});
}

// 16-bit 4x2 blocks.
void __cdecl ASM_UnVQ_8(unsigned char * codebook, unsigned char * pointers, unsigned char * buffer, unsigned long blocksperrow, unsigned long numrows, unsigned long bufwidth)
{
	uint32_t bw = (uint32_t)bufwidth * 2;
	UnVQ(codebook, pointers, buffer, (uint32_t)blocksperrow, (uint32_t)numrows, bw * 2,
		[bw](uint8_t * dst, uint8_t const * cb, uint8_t lo, uint8_t hi) {
			uint32_t index = (uint32_t)lo | ((uint32_t)hi << 8);
			if (hi & 0x80) {
				uint32_t c = index & 0x7FFF;
				uint32_t v = c | (c << 16);
				Put32(dst, v); Put32(dst + 4, v);
				Put32(dst + bw, v); Put32(dst + bw + 4, v);
			} else {
				uint8_t const * e = cb + index * 16;
				Copy32(dst, e); Copy32(dst + 4, e + 4);
				Copy32(dst + bw, e + 8); Copy32(dst + bw + 4, e + 12);
			}
			return dst + 8;
		});
}

// 8-bit 4x8 blocks.
void __cdecl ASM_UnVQ_9(unsigned char * codebook, unsigned char * pointers, unsigned char * buffer, unsigned long blocksperrow, unsigned long numrows, unsigned long bufwidth)
{
	uint32_t bw = (uint32_t)bufwidth;
	UnVQ(codebook, pointers, buffer, (uint32_t)blocksperrow, (uint32_t)numrows, bw * 8,
		[bw](uint8_t * dst, uint8_t const * cb, uint8_t lo, uint8_t hi) {
			if (hi == 0xFF) {
				uint32_t v = Byte4(lo);
				for (uint32_t r = 0; r < 8; r++) Put32(dst + bw * r, v);
			} else {
				uint8_t const * e = cb + ((uint32_t)lo | ((uint32_t)hi << 8)) * 32;
				for (uint32_t r = 0; r < 8; r++) Copy32(dst + bw * r, e + r * 4);
			}
			return dst + 4;
		});
}

// 8-bit 8x4 blocks.
void __cdecl ASM_UnVQ_10(unsigned char * codebook, unsigned char * pointers, unsigned char * buffer, unsigned long blocksperrow, unsigned long numrows, unsigned long bufwidth)
{
	uint32_t bw = (uint32_t)bufwidth;
	UnVQ(codebook, pointers, buffer, (uint32_t)blocksperrow, (uint32_t)numrows, bw * 4,
		[bw](uint8_t * dst, uint8_t const * cb, uint8_t lo, uint8_t hi) {
			if (hi == 0xFF) {
				uint32_t v = Byte4(lo);
				for (uint32_t r = 0; r < 4; r++) {
					Put32(dst + bw * r, v); Put32(dst + bw * r + 4, v);
				}
			} else {
				uint8_t const * e = cb + ((uint32_t)lo | ((uint32_t)hi << 8)) * 32;
				for (uint32_t r = 0; r < 4; r++) {
					Copy32(dst + bw * r, e + r * 8); Copy32(dst + bw * r + 4, e + r * 8 + 4);
				}
			}
			return dst + 8;
		});
}

}
