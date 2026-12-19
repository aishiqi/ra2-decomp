// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include <stdint.h>

namespace {

const int8_t VQA_2bitdecode[4] = {-2, -1, 0, 1};
const int8_t VQA_4bitdecode[16] = {-9, -8, -6, -5, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 6, 8};

inline uint8_t Add_Delta(uint8_t sample, int8_t delta)
{
	int value = sample + delta;
	if (value > 255) return 255;
	if (value < 0) return 0;
	return (uint8_t)value;
}

// Byte-by-byte forward copy, so an overlapping source repeats the bytes just written.
inline void Copy_Forward(uint8_t * & dst, uint8_t const * src, uint32_t count)
{
	while (count--) *dst++ = *src++;
}

inline uint16_t Read_Word(uint8_t const * & src)
{
	uint16_t value = (uint16_t)(src[0] | (src[1] << 8));
	src += 2;
	return value;
}

}

extern "C" {

long __cdecl AudioUnzap(void * source, void * dest, long count)
{
	int32_t incount = 0;
	if (source == 0 || dest == 0 || (int32_t)count == 0) return incount;

	uint8_t const * src = (uint8_t const *)source;
	uint8_t * dst = (uint8_t *)dest;
	int32_t remaining = (int32_t)count;
	uint8_t previous = 0x80;

	while (remaining > 0) {
		uint8_t code = *src++;
		++incount;
		uint8_t type = code >> 6;
		uint8_t data = code & 0x3F;

		if (type == 2) {
			if (data & 0x20) {
				previous = (uint8_t)(previous + (int8_t)(uint8_t)(data << 3) / 8);
				*dst++ = previous;
				--remaining;
			} else {
				uint32_t n = (uint32_t)data + 1;
				Copy_Forward(dst, src, n);
				src += n;
				incount += (int32_t)n;
				remaining -= (int32_t)n;
				previous = dst[-1];
			}
			continue;
		}

		uint8_t n = (uint8_t)(data + 1);
		if (type == 1) {
			do {
				uint8_t packed = *src++;
				++incount;
				uint8_t first = Add_Delta(previous, VQA_4bitdecode[packed & 0x0F]);
				uint8_t second = Add_Delta(first, VQA_4bitdecode[packed >> 4]);
				dst[0] = first;
				dst[1] = second;
				remaining -= 2;
				dst += 2;
				previous = second;
			} while (--n != 0);
		} else if (type == 0) {
			do {
				uint8_t packed = *src++;
				++incount;
				uint8_t s0 = Add_Delta(previous, VQA_2bitdecode[packed & 3]);
				uint8_t s1 = Add_Delta(s0, VQA_2bitdecode[(packed >> 2) & 3]);
				uint8_t s2 = Add_Delta(s1, VQA_2bitdecode[(packed >> 4) & 3]);
				uint8_t s3 = Add_Delta(s2, VQA_2bitdecode[(packed >> 6) & 3]);
				dst[0] = s0;
				dst[1] = s1;
				dst[2] = s2;
				dst[3] = s3;
				remaining -= 4;
				dst += 4;
				previous = s3;
			} while (--n != 0);
		} else {
			remaining -= n;
			for (uint32_t i = 0; i < n; ++i) *dst++ = previous;
		}
	}
	return incount;
}

// Decompresses as VQA_LCW_Uncompress does for absolute data, except that a short copy's
// offset and a medium copy's index keep the high half of the remaining count, as the
// original's partial register loads leave it.
unsigned long __cdecl OLD_VQA_LCW_Uncompress(char const * source, char * dest, unsigned long length)
{
	uint8_t const * src = (uint8_t const *)source;
	uint8_t * dst = (uint8_t *)dest;
	uint8_t * const first = dst;
	uint8_t * const lastbyte = dst + (uint32_t)length;

	for (;;) {
		uint32_t remaining = (uint32_t)(lastbyte - dst);
		if (remaining == 0) break;
		uint32_t maxlen = remaining;
		uint32_t code = *src++;
		uint32_t count;

		if (!(code & 0x80)) {
			count = (code >> 4) + 3;
			if (count > maxlen) count = maxlen;
			uint32_t offset = (remaining & 0xFFFF0000u) | ((code & 0x0F) << 8) | *src++;
			Copy_Forward(dst, dst - offset, count);
		} else if (!(code & 0x40)) {
			if (code == 0x80) break;
			count = code & 0x3F;
			if (count > maxlen) count = maxlen;
			Copy_Forward(dst, src, count);
			src += count;
		} else if (code == 0xFE) {
			count = Read_Word(src);
			uint8_t value = *src++;
			if (count > maxlen) count = maxlen;
			while (count--) *dst++ = value;
		} else {
			uint32_t high = remaining & 0xFFFF0000u;
			count = (code & 0x3F) + 3;
			if (code == 0xFF) {
				count = Read_Word(src);
				high = 0;
			}
			uint32_t index = high | Read_Word(src);
			if (count > maxlen) count = maxlen;
			Copy_Forward(dst, first + index, count);
		}
	}
	return (uint32_t)(dst - first);
}

unsigned long __cdecl VQA_LCW_Uncompress(char const * source, char * dest, unsigned long length)
{
	uint8_t const * src = (uint8_t const *)source;
	uint8_t * dst = (uint8_t *)dest;
	uint8_t * const first = dst;
	bool relative = (*src == 0);
	if (relative) ++src;
	uint8_t * const lastbyte = dst + (uint32_t)length;

	for (;;) {
		uint32_t remaining = (uint32_t)(lastbyte - dst);
		if (remaining == 0) break;
		if (!relative && (int32_t)remaining < 0) break;
		uint32_t maxlen = remaining;
		uint32_t code = *src++;
		uint32_t count;

		if (!(code & 0x80)) {
			count = (code >> 4) + 3;
			if (count > maxlen) count = maxlen;
			uint32_t offset = ((code & 0x0F) << 8) | *src++;
			Copy_Forward(dst, dst - offset, count);
		} else if (!(code & 0x40)) {
			if (code == 0x80) break;
			count = code & 0x3F;
			if (count > maxlen) count = maxlen;
			Copy_Forward(dst, src, count);
			src += count;
		} else if (code == 0xFE) {
			count = Read_Word(src);
			uint8_t value = *src++;
			if (count > maxlen) count = maxlen;
			while (count--) *dst++ = value;
		} else {
			count = (code & 0x3F) + 3;
			if (code == 0xFF) count = Read_Word(src);
			uint32_t index = Read_Word(src);
			uint8_t const * from = relative ? dst - index : first + index;
			if (count > maxlen) count = maxlen;
			Copy_Forward(dst, from, count);
		}
	}
	return (uint32_t)(dst - first);
}

}
