// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include <stdint.h>
#include <string.h>
#include "asm_support.h"

namespace {

struct ColorFormat {
	// Masks and shifts of the plain, CMOV and MMX palette paths.
	uint32_t RMask, GMask, BMask;
	int RShift, GShift, BShift;
	int RShiftMMX, GShiftMMX, BShiftMMX;
	int RShiftCMOV, GShiftCMOV, BShiftCMOV;
};

const ColorFormat Format565 = {0xF8, 0xFC, 0xF8, 8, 3, 3, 8, 5, 19, 8, 13, 19};
const ColorFormat Format555 = {0xF8, 0xF8, 0xF8, 7, 2, 3, 7, 6, 19, 9, 14, 19};
const ColorFormat Format556 = {0xF8, 0xF8, 0xFC, 8, 3, 2, 8, 5, 18, 8, 13, 18};
const ColorFormat Format655 = {0xFC, 0xF8, 0xF8, 8, 2, 3, 8, 6, 19, 8, 14, 19};

inline int16_t Saturate_Word(int32_t value)
{
	if (value > 32767) return 32767;
	if (value < -32768) return -32768;
	return (int16_t)value;
}

inline uint8_t Saturate_Unsigned_Byte(int32_t value)
{
	if (value > 255) return 255;
	if (value < 0) return 0;
	return (uint8_t)value;
}

inline uint32_t Clamp_Byte_Plain(uint32_t value)
{
	return value <= 255 ? (value & 0xFF) : 0xFF;
}

void Adjust_Color(ColorFormat const & f, void * srcpal, void * dstpal, int red, int green, int blue, int intensity, bool * mask)
{
	uint8_t const * src = (uint8_t const *)srcpal + 3;
	uint8_t const * msk = (uint8_t const *)mask + 1;
	uint16_t * dst = (uint16_t *)dstpal;

	if (UseMMX) {
		int16_t const scale[3] = {Saturate_Word(red >> 4), Saturate_Word(green >> 4), Saturate_Word(blue >> 4)};
		int16_t const iscale = Saturate_Word(intensity >> 4);
		uint32_t c[3] = {0, 0, 0};
		for (int index = 0; ; ++index) {
			uint32_t value = ((c[0] & f.RMask) << f.RShiftMMX)
				| (((c[1] << 8) & (f.GMask << 8)) >> f.GShiftMMX)
				| (((c[2] << 16) & (f.BMask << 16)) >> f.BShiftMMX);
			dst[index] = (uint16_t)value;
			if (index == 255) break;
			bool tinted = *msk != 0;
			for (int lane = 0; lane < 3; ++lane) {
				int32_t product = (int32_t)(int16_t)(src[lane] << 4) * (tinted ? scale[lane] : iscale);
				c[lane] = Saturate_Unsigned_Byte((int16_t)(product >> 16));
			}
			src += 3;
			++msk;
		}
		return;
	}

	if (UseCMOV) {
		dst[0] = 0;
		++dst;
		for (int counter = 255; counter != 0; --counter) {
			uint32_t r = src[0];
			uint32_t g = src[1];
			uint32_t b = src[2];
			if (*msk != 0) {
				r *= (uint32_t)red;
				g *= (uint32_t)green;
				b *= (uint32_t)blue;
			} else {
				r *= (uint32_t)intensity;
				g *= (uint32_t)intensity;
				b *= (uint32_t)intensity;
			}
			src += 3;
			if (r & 0xFF000000) r = 0x00FF0000;
			if (g & 0xFF000000) g = 0x00FF0000;
			if (b & 0xFF000000) b = 0x00FF0000;
			r = (r & (f.RMask << 16)) >> f.RShiftCMOV;
			g = (g & (f.GMask << 16)) >> f.GShiftCMOV;
			b = (b & (f.BMask << 16)) >> f.BShiftCMOV;
			++msk;
			*dst++ = (uint16_t)(r | g | b);
		}
		return;
	}

	dst[0] = 0;
	for (int counter = 255; counter != 0; --counter) {
		uint32_t r = src[0];
		uint32_t g = src[1];
		uint32_t b = src[2];
		if (*msk != 0) {
			r *= (uint32_t)red;
			g *= (uint32_t)green;
			b *= (uint32_t)blue;
		} else {
			r *= (uint32_t)intensity;
			g *= (uint32_t)intensity;
			b *= (uint32_t)intensity;
		}
		++msk;
		src += 3;
		r = Clamp_Byte_Plain(r >> 16);
		g = Clamp_Byte_Plain(g >> 16);
		b = Clamp_Byte_Plain(b >> 16);
		r = (r & f.RMask) << f.RShift;
		g = (g & f.GMask) << f.GShift;
		b = (b & f.BMask) >> f.BShift;
		++dst;
		*dst = (uint16_t)(r | g | b);
	}
}

struct BrightenFormat {
	int C0, C1;
	uint32_t C2, C3;
	int C6, C7, C8, C9, C10, C12;
};

const BrightenFormat Brighten565 = {8, 3, 0xF8, 0xFC, 3, 2, 11, 5, 3, 3};
const BrightenFormat Brighten655 = {8, 2, 0xFC, 0xF8, 2, 3, 10, 5, 3, 3};
const BrightenFormat Brighten556 = {8, 3, 0xF8, 0xF8, 3, 3, 11, 6, 2, 2};
const BrightenFormat Brighten555 = {7, 2, 0xF8, 0xF8, 3, 3, 10, 5, 3, 3};

inline uint32_t Add_Saturate_Byte(uint32_t scaled, uint32_t base)
{
	uint32_t sum = (scaled & 0xFF) + (base & 0xFF);
	uint32_t low = sum > 0xFF ? 0xFF : (sum & 0xFF);
	return (scaled & ~0xFFu) | low;
}

void Brighten_Color(BrightenFormat const & f, unsigned char * mul_buffer, unsigned short * color_buffer, int mulbuff_width, int color_buff_width, int width, int height)
{
	uint8_t const * srow = mul_buffer;
	uint8_t * drow = (uint8_t *)color_buffer;
	uint32_t rows = (uint32_t)height;
	do {
		uint8_t const * s = srow;
		uint16_t * d = (uint16_t *)drow;
		uint32_t cols = (uint32_t)width;
		do {
			uint32_t a = *s;
			if (a != 0) {
				uint32_t p = *d;
				uint32_t r = (p >> f.C0) & f.C2;
				uint32_t g = (p >> f.C1) & f.C3;
				uint32_t rr = Add_Saturate_Byte((r * a) >> 8, r);
				uint32_t gg = Add_Saturate_Byte((g * a) >> 8, g);
				uint32_t value = ((gg >> f.C7) << f.C9) | ((rr >> f.C6) << f.C8);
				uint32_t b = (p << f.C10) & 0xFF;
				uint32_t bb = Add_Saturate_Byte((b * a) >> 8, b);
				value |= bb >> f.C12;
				*d = (uint16_t)value;
			}
			++s;
			++d;
		} while (--cols != 0);
		srow += mulbuff_width;
		drow += color_buff_width;
	} while (--rows != 0);
}

struct MMXBrightenFormat {
	int C2, C3, C4, C5;
	uint32_t C6;
	bool MaskGreen;
};

const MMXBrightenFormat MMXBrighten565 = {2, 1, 5, 10, 0xF8, false};
const MMXBrightenFormat MMXBrighten555 = {3, 0, 5, 10, 0x7C, false};
const MMXBrightenFormat MMXBrighten556 = {2, 0, 6, 10, 0xF8, false};
const MMXBrightenFormat MMXBrighten655 = {2, 1, 4, 10, 0x423A0A60, true};

void MMX_Brighten_Color(MMXBrightenFormat const & f, unsigned char * mul_buffer, unsigned short * color_buffer, int mulbuff_width, int color_buff_width, int dst_width, int dst_height, int * mmx_buffer)
{
	uint8_t const * srow = mul_buffer;
	uint8_t * drow = (uint8_t *)color_buffer;
	uint8_t const * table = (uint8_t const *)mmx_buffer;
	uint32_t rows = (uint32_t)dst_height;
	do {
		uint8_t const * s = srow;
		uint8_t * d = drow;
		uint32_t cols = (uint32_t)dst_width;
		uint32_t ebx = 0;
		do {
			uint32_t a = *s;
			if (a != 0) {
				ebx = (ebx & 0xFFFF0000) | *(uint16_t *)d;
				uint8_t const * entry = table + (uint32_t)(ebx * 4);
				uint32_t w[3];
				for (int lane = 0; lane < 3; ++lane) {
					uint32_t m = entry[lane];
					uint32_t scaled = (m * a) >> 8;
					uint32_t sum = scaled + m;
					w[lane] = (sum > 0xFF ? 0xFF : sum) >> f.C2;
				}
				uint32_t blue = (uint8_t)w[0];
				if (f.C3 > 0) blue = (uint8_t)(blue >> f.C3);
				uint32_t green = (w[1] & 0xFF) << f.C4;
				uint32_t red = (w[2] & 0xFF) << f.C5;
				if (f.MaskGreen) {
					ebx = blue | (green & f.C6);
				} else {
					ebx = blue | green;
					red &= f.C6 * 256;
				}
				ebx |= red;
				*(uint16_t *)d = (uint16_t)ebx;
			}
			++s;
			d += 2;
		} while (--cols != 0);
		srow += mulbuff_width;
		drow += color_buff_width;
	} while (--rows != 0);
}

// Interpolates a row of 8-bit pixels to double width through the blend table.
inline uint8_t * Interpolate_Pairs(uint8_t const * & src, uint8_t * dst, uint8_t * copy, uint32_t count, uint8_t const * table)
{
	do {
		uint8_t b0 = src[0], b1 = src[1], b2 = src[2];
		src += 2;
		uint8_t out[4] = {b0, table[b0 | (b1 << 8)], b1, table[b1 | (b2 << 8)]};
		memcpy(dst, out, 4);
		dst += 4;
		if (copy) {
			memcpy(copy, out, 4);
			copy += 4;
		}
	} while (--count != 0);
	uint8_t b0 = src[0], b1 = src[1];
	src += 2;
	uint8_t out[4] = {b0, table[b0 | (b1 << 8)], b1, 0};
	memcpy(dst, out, 4);
	if (copy) memcpy(copy, out, 4);
	return dst;
}

uint32_t TopLine[640];
uint32_t BottomLine[640];
uint32_t LineBuffer[640];

void Interpolate_Single_Line(uint8_t const * source, uint8_t * dest, int source_width, uint8_t const * table)
{
	Interpolate_Pairs(source, dest, NULL, ((uint32_t)source_width - 2) >> 1, table);
}

void Interpolate_Between_Lines(uint8_t const * source1, uint8_t const * source2, uint8_t * destination, int source_width, uint8_t const * table)
{
	uint32_t count = (uint32_t)source_width + (uint32_t)source_width;
	do {
		*destination++ = table[*source1++ | (*source2++ << 8)];
	} while (--count != 0);
}

inline void Copy_Dwords(void * dst, void const * src, uint32_t count)
{
	memcpy(dst, src, (size_t)count * 4);
}

}

extern "C" {

void __cdecl _Int3(void)
{
}

extern unsigned char PaletteInterpolationTable[256][256];
extern unsigned char * InterpolationPalette;

void __cdecl Adjust_Color_565(void * srcpal, void * dstpal, int red, int green, int blue, int intensity, bool * mask) {Adjust_Color(Format565, srcpal, dstpal, red, green, blue, intensity, mask);}
void __cdecl Adjust_Color_555(void * srcpal, void * dstpal, int red, int green, int blue, int intensity, bool * mask) {Adjust_Color(Format555, srcpal, dstpal, red, green, blue, intensity, mask);}
void __cdecl Adjust_Color_556(void * srcpal, void * dstpal, int red, int green, int blue, int intensity, bool * mask) {Adjust_Color(Format556, srcpal, dstpal, red, green, blue, intensity, mask);}
void __cdecl Adjust_Color_655(void * srcpal, void * dstpal, int red, int green, int blue, int intensity, bool * mask) {Adjust_Color(Format655, srcpal, dstpal, red, green, blue, intensity, mask);}

void __cdecl Brighten_Color_565(unsigned char * mul_buffer, unsigned short * color_buffer, int mulbuff_width, int color_buff_width, int width, int height) {Brighten_Color(Brighten565, mul_buffer, color_buffer, mulbuff_width, color_buff_width, width, height);}
void __cdecl Brighten_Color_655(unsigned char * mul_buffer, unsigned short * color_buffer, int mulbuff_width, int color_buff_width, int width, int height) {Brighten_Color(Brighten655, mul_buffer, color_buffer, mulbuff_width, color_buff_width, width, height);}
void __cdecl Brighten_Color_556(unsigned char * mul_buffer, unsigned short * color_buffer, int mulbuff_width, int color_buff_width, int width, int height) {Brighten_Color(Brighten556, mul_buffer, color_buffer, mulbuff_width, color_buff_width, width, height);}
void __cdecl Brighten_Color_555(unsigned char * mul_buffer, unsigned short * color_buffer, int mulbuff_width, int color_buff_width, int width, int height) {Brighten_Color(Brighten555, mul_buffer, color_buffer, mulbuff_width, color_buff_width, width, height);}

void __cdecl MMX_Brighten_Color_565(unsigned char * mul_buffer, unsigned short * color_buffer, int mulbuff_width, int color_buff_width, int dst_width, int dst_height, int * mmx_buffer) {MMX_Brighten_Color(MMXBrighten565, mul_buffer, color_buffer, mulbuff_width, color_buff_width, dst_width, dst_height, mmx_buffer);}
void __cdecl MMX_Brighten_Color_555(unsigned char * mul_buffer, unsigned short * color_buffer, int mulbuff_width, int color_buff_width, int dst_width, int dst_height, int * mmx_buffer) {MMX_Brighten_Color(MMXBrighten555, mul_buffer, color_buffer, mulbuff_width, color_buff_width, dst_width, dst_height, mmx_buffer);}
void __cdecl MMX_Brighten_Color_556(unsigned char * mul_buffer, unsigned short * color_buffer, int mulbuff_width, int color_buff_width, int dst_width, int dst_height, int * mmx_buffer) {MMX_Brighten_Color(MMXBrighten556, mul_buffer, color_buffer, mulbuff_width, color_buff_width, dst_width, dst_height, mmx_buffer);}
void __cdecl MMX_Brighten_Color_655(unsigned char * mul_buffer, unsigned short * color_buffer, int mulbuff_width, int color_buff_width, int dst_width, int dst_height, int * mmx_buffer) {MMX_Brighten_Color(MMXBrighten655, mul_buffer, color_buffer, mulbuff_width, color_buff_width, dst_width, dst_height, mmx_buffer);}

void __cdecl Asm_Interpolate(unsigned char * src_ptr, unsigned char * dest_ptr, int lines, int src_width, int dest_width)
{
	uint8_t const * table = &PaletteInterpolationTable[0][0];
	uint8_t const * src = src_ptr;
	uint8_t * old_dest = dest_ptr;
	uint32_t height = (uint32_t)lines;
	do {
		Interpolate_Pairs(src, old_dest, NULL, ((uint32_t)src_width - 2) >> 1, table);
		old_dest += dest_width;
	} while (--height != 0);
}

void __cdecl Asm_Interpolate_Line_Double(unsigned char * src_ptr, unsigned char * dest_ptr, int lines, int src_width, int dest_width)
{
	uint8_t const * table = &PaletteInterpolationTable[0][0];
	uint8_t const * src = src_ptr;
	uint8_t * old_dest = dest_ptr;
	uint32_t height = (uint32_t)lines;
	uint32_t half = (uint32_t)dest_width >> 1;
	do {
		Interpolate_Pairs(src, old_dest, (uint8_t *)LineBuffer, ((uint32_t)src_width - 2) >> 1, table);
		old_dest += half;
		Copy_Dwords(old_dest, LineBuffer, (uint32_t)src_width >> 1);
		old_dest += half;
	} while (--height != 0);
}

void __cdecl Asm_Interpolate_Line_Interpolate(unsigned char * src_ptr, unsigned char * dest_ptr, int lines, int src_width, int dest_width)
{
	uint8_t const * table = &PaletteInterpolationTable[0][0];
	uint8_t * old_dest = dest_ptr;
	uint8_t * next_line = (uint8_t *)TopLine;
	uint8_t * last_line = (uint8_t *)BottomLine;
	uint32_t pixel_count = (uint32_t)src_width >> 1;
	uint32_t half = (uint32_t)dest_width >> 1;
	uint32_t source_lines = (uint32_t)lines;
	uint8_t * swap;

	Interpolate_Single_Line(src_ptr, next_line, src_width, table);
	swap = next_line; next_line = last_line; last_line = swap;
	src_ptr += src_width;
	--source_lines;
	do {
		Interpolate_Single_Line(src_ptr, next_line, src_width, table);
		Interpolate_Between_Lines(last_line, next_line, (uint8_t *)LineBuffer, src_width, table);
		Copy_Dwords(old_dest, last_line, pixel_count);
		old_dest += half;
		Copy_Dwords(old_dest, LineBuffer, pixel_count);
		old_dest += half;
		src_ptr += src_width;
		swap = next_line; next_line = last_line; last_line = swap;
	} while (--source_lines != 0);
	Interpolate_Single_Line(src_ptr, next_line, src_width, table);
	Copy_Dwords(old_dest, next_line, pixel_count);
}

void __cdecl Asm_Create_Palette_Interpolation_Table(void)
{
	uint8_t * dest = &PaletteInterpolationTable[0][0];
	uint8_t const * first = InterpolationPalette;
	for (int outer = 0; outer < 256; ++outer, first += 3) {
		uint8_t const * second = InterpolationPalette;
		for (int inner = 0; inner < 256; ++inner, second += 3) {
			uint8_t r = (uint8_t)(first[0] + second[0]) >> 1;
			uint8_t g = (uint8_t)(first[1] + second[1]) >> 1;
			uint8_t b = (uint8_t)(first[2] + second[2]) >> 1;
			uint32_t closest = 0;
			uint32_t distance = 0xFFFFFFFF;
			uint8_t const * cmp = InterpolationPalette;
			for (uint32_t count = 0; count < 256; ++count, cmp += 3) {
				int32_t dr = (int8_t)(uint8_t)(cmp[0] - r);
				int32_t dg = (int8_t)(uint8_t)(cmp[1] - g);
				int32_t db = (int8_t)(uint8_t)(cmp[2] - b);
				uint32_t d = (uint32_t)(uint16_t)(dr * dr) + (uint32_t)(uint16_t)(dg * dg) + (uint32_t)(uint16_t)(db * db);
				if (d <= distance) {
					distance = d;
					closest = count;
					if (d == 0) break;
				}
			}
			*dest++ = (uint8_t)closest;
		}
	}
}

}
