// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include "always.h"
#include "voxlib.h"
#include "voxdrsys.h"
#include <stdint.h>

namespace {

enum VoxelSpanKind {
	VOXEL_NORMALS,
	VOXEL_LIGHTING,
	VOXEL_PLAIN,
	VOXEL_PLAIN_DOUBLE
};

// A transform vector's I and J as one 32-bit word, J in the high half, added with carry.
inline uint32_t Packed(Vector3i16 const & v)
{
	return (uint32_t)(uint16_t)v.I | ((uint32_t)(uint16_t)v.J << 16);
}

inline void Store_Packed(Vector3i16 & v, uint32_t value)
{
	v.I = (unsigned short)value;
	v.J = (unsigned short)(value >> 16);
}

inline uint32_t Delta(uint8_t index)
{
	return (uint32_t)(uint16_t)VoxelPixelDeltaTable[index][0] | ((uint32_t)(uint16_t)VoxelPixelDeltaTable[index][1] << 16);
}

inline uint32_t Pixel_Index(uint32_t pos)
{
	return ((pos >> 16) & 0xFF00) | ((pos >> 8) & 0xFF);
}

inline uint8_t Light(uint8_t color, uint8_t normal)
{
	uint32_t index = ((uint32_t)VoxelNormalTranslateTable[normal] << 8) | color;
	return (&VoxelPaletteTranslateTable[0][0])[index];
}

template<int Kind>
void Draw_Forward(unsigned char const * p, uint8_t zc, uint32_t pos, uint32_t step)
{
	while (zc != 0) {
		uint8_t skip = *p++;
		zc = (uint8_t)(zc - skip);
		pos += Delta(skip);
		uint8_t count = *p++;
		while (count != 0) {
			uint32_t index = Pixel_Index(pos);
			--zc;
			uint8_t color;
			if (Kind == VOXEL_LIGHTING) {
				color = Light(p[0], p[1]);
				p += 2;
			} else if (Kind == VOXEL_NORMALS) {
				color = p[0];
				p += 2;
			} else {
				color = p[0];
				p += 1;
			}
			pos += step;
			--count;
			VoxelDrawBuffer[index] = color;
			if (Kind == VOXEL_PLAIN_DOUBLE) VoxelDrawBuffer[index + 1] = color;
		}
		++p;
	}
}

template<int Kind>
void Draw_Reverse(unsigned char const * p, uint8_t zc, uint32_t pos, uint32_t step)
{
	while (zc != 0) {
		uint8_t count = *p--;
		while (count != 0) {
			uint32_t index = Pixel_Index(pos);
			--zc;
			uint8_t color;
			if (Kind == VOXEL_LIGHTING) {
				color = Light(p[-1], p[0]);
				p -= 2;
			} else if (Kind == VOXEL_NORMALS) {
				--p;
				color = *p;
				--p;
			} else {
				color = *p;
				--p;
			}
			pos += step;
			--count;
			VoxelDrawBuffer[index] = color;
			if (Kind == VOXEL_PLAIN_DOUBLE) VoxelDrawBuffer[index + 1] = color;
		}
		--p;
		uint8_t skip = *p--;
		zc = (uint8_t)(zc - skip);
		pos += Delta(skip);
	}
}

template<int Kind, bool Reverse>
void Draw_Voxel_Spans(VoxelFuncArgumentStruct * state)
{
	int32_t step_i = (int16_t)state->TransformMatrix[3].I;
	int32_t step_j = (int16_t)state->TransformMatrix[3].J;
	uint32_t entries = (Kind == VOXEL_PLAIN || Kind == VOXEL_PLAIN_DOUBLE) ? (uint8_t)(0xFF - state->ZSize) : state->ZSize;
	short * delta = &VoxelPixelDeltaTable[0][0];
	uint32_t di = 0;
	uint32_t dj = 0;
	do {
		*delta++ = (short)di;
		di += (uint32_t)step_i;
		*delta++ = (short)dj;
		dj += (uint32_t)step_j;
	} while (--entries != 0);

	uint32_t local1 = Packed(state->TransformMatrix[0]);
	uint8_t rows = state->YSize;
	do {
		int32_t local3 = state->StartIndex;
		uint32_t local2 = local1;
		uint8_t cols = state->XSize;
		do {
			Store_Packed(state->TransformMatrix[0], local1);
			int32_t const * offsets = (int32_t const *)(Reverse ? state->EndOffset : state->StartOffset);
			int32_t offset = offsets[state->StartIndex];
			if (offset >= 0) {
				unsigned char const * p = state->DataOffset + offset;
				uint32_t pos = Packed(state->TransformMatrix[0]);
				uint32_t step = Packed(state->TransformMatrix[3]);
				if (Reverse) {
					Draw_Reverse<Kind>(p, state->ZSize, pos, step);
				} else {
					Draw_Forward<Kind>(p, state->ZSize, pos, step);
				}
			}
			local1 += Packed(state->TransformMatrix[1]);
			state->StartIndex += state->StrideX;
		} while (--cols != 0);
		local1 = local2 + Packed(state->TransformMatrix[2]);
		state->StartIndex = local3 + state->StrideY;
	} while (--rows != 0);
}

}

extern "C" {

void __cdecl Draw_Voxel_Regular_Normals_ASM(VoxelFuncArgumentStruct * state) {Draw_Voxel_Spans<VOXEL_NORMALS, false>(state);}
void __cdecl Draw_Voxel_Reverse_Normals_ASM(VoxelFuncArgumentStruct * state) {Draw_Voxel_Spans<VOXEL_NORMALS, true>(state);}
void __cdecl Draw_Voxel_Regular_Lighting_Normals_ASM(VoxelFuncArgumentStruct * state) {Draw_Voxel_Spans<VOXEL_LIGHTING, false>(state);}
void __cdecl Draw_Voxel_Reverse_Lighting_Normals_ASM(VoxelFuncArgumentStruct * state) {Draw_Voxel_Spans<VOXEL_LIGHTING, true>(state);}
void __cdecl Draw_Voxel_Regular_ASM(VoxelFuncArgumentStruct * state) {Draw_Voxel_Spans<VOXEL_PLAIN, false>(state);}
void __cdecl Draw_Voxel_Reverse_ASM(VoxelFuncArgumentStruct * state) {Draw_Voxel_Spans<VOXEL_PLAIN, true>(state);}
void __cdecl Draw_Voxel_Regular_UNUSED_ASM(VoxelFuncArgumentStruct * state) {Draw_Voxel_Spans<VOXEL_PLAIN_DOUBLE, false>(state);}
void __cdecl Draw_Voxel_Reverse_UNUSED_ASM(VoxelFuncArgumentStruct * state) {Draw_Voxel_Spans<VOXEL_PLAIN_DOUBLE, true>(state);}

}
