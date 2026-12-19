// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include <stdint.h>

namespace {

// The state block as the assembly routines read it, with pointer-sized cursors.
struct IsoAsmState {
	int32_t InnerCount;
	int32_t OuterCount;
	int32_t ShapeBase;
	int32_t ShapeIndexBias;
	int32_t ZDepthBias;
	int32_t ZBufferRowStride;
	int32_t RemapSourceRowStride;
	int32_t SurfaceRowStride;
	int32_t SourceByteStride;
	uint16_t * ZBufferCursor;
	uint16_t * RemapIndexCursor;
	uint16_t * SurfaceCursor;
	uint8_t const * SourceByteCursor;
	uint8_t const * ZSourceByteCursor;
	uint8_t const * TileShapeRowPtr;
	uint16_t const * PaletteToHicolor;
	int32_t const * ExtraStrideTable1;
	int32_t const * ExtraStrideTable2;
	uint8_t const * SavedRowPtr;
	int32_t CombinedFlag;
	int32_t ExtraBlockFlag2;
	int32_t ExtraBlockFlag1;
	uint16_t const * DepthShadingLUT;
};

template<class T>
inline T * Step_Bytes(T * ptr, int32_t bytes)
{
	return (T *)((uint8_t *)ptr + bytes);
}

template<class T>
inline T const * Step_Bytes(T const * ptr, int32_t bytes)
{
	return (T const *)((uint8_t const *)ptr + bytes);
}

// Writes the pixel and its depth when the source depth lies nearer than the buffer's.
inline void Plot(IsoAsmState * s, uint8_t pixel)
{
	uint16_t depth = (uint16_t)(*s->ZSourceByteCursor + s->ZDepthBias);
	if (depth < *s->ZBufferCursor) {
		*s->ZBufferCursor = depth;
		uint32_t index = (s->DepthShadingLUT[*s->RemapIndexCursor] & 0xFF00u) | pixel;
		*s->SurfaceCursor = s->PaletteToHicolor[index];
	}
}

inline void Next_Row(IsoAsmState * s)
{
	s->SurfaceCursor = Step_Bytes(s->SurfaceCursor, s->SurfaceRowStride);
	s->ZBufferCursor = Step_Bytes(s->ZBufferCursor, s->ZBufferRowStride);
	s->ZBufferCursor = Step_Bytes(s->ZBufferCursor, s->ZBufferRowStride);
	s->RemapIndexCursor = Step_Bytes(s->RemapIndexCursor, s->RemapSourceRowStride);
	s->RemapIndexCursor = Step_Bytes(s->RemapIndexCursor, s->RemapSourceRowStride);
}

}

extern "C" {

// Draws the span through the tile shape mask, stepping the mask row by the span width.
void __cdecl Iso_Blit_Asm1(void * arg)
{
	IsoAsmState * s = (IsoAsmState *)arg;
	s->CombinedFlag = s->ExtraBlockFlag1 | s->ExtraBlockFlag2;
	uint8_t row = 0;
	s->SavedRowPtr = s->TileShapeRowPtr;
	do {
		uint8_t col = 0;
		uint8_t const * shape = s->TileShapeRowPtr;
		do {
			uint8_t mask = *shape++;
			if (mask != 0) {
				Plot(s, *s->SourceByteCursor);
				s->ZSourceByteCursor++;
				s->SourceByteCursor++;
			}
			col++;
			s->SurfaceCursor++;
			s->ZBufferCursor++;
			s->RemapIndexCursor++;
		} while ((int8_t)col < (int8_t)s->InnerCount);
		Next_Row(s);
		s->SavedRowPtr = s->SavedRowPtr + s->InnerCount;
		s->TileShapeRowPtr = s->SavedRowPtr;
		if (s->CombinedFlag != 0) {
			int32_t base = ((int32_t)row + s->ShapeIndexBias) * 48 + s->ShapeBase;
			if (s->ExtraBlockFlag1 != 0) {
				int32_t step = s->ExtraStrideTable2[base + s->InnerCount];
				s->SourceByteCursor += step;
				s->ZSourceByteCursor += step;
			}
			if (s->ExtraBlockFlag2 != 0) {
				int32_t step = s->ExtraStrideTable1[base + s->InnerCount];
				s->SourceByteCursor += step;
				s->ZSourceByteCursor += step;
			}
		}
		row++;
	} while ((int8_t)row < (int8_t)s->OuterCount);
}

// Draws every nonzero source pixel of the span.
void __cdecl Iso_Blit_Asm2(void * arg)
{
	IsoAsmState * s = (IsoAsmState *)arg;
	uint8_t const * src = s->SourceByteCursor;
	uint8_t row = 0;
	do {
		uint8_t col = 0;
		do {
			uint8_t pixel = *src++;
			if (pixel != 0) {
				Plot(s, pixel);
			}
			col++;
			s->ZSourceByteCursor++;
			s->SurfaceCursor++;
			s->ZBufferCursor++;
			s->RemapIndexCursor++;
		} while ((int8_t)col < (int8_t)s->InnerCount);
		Next_Row(s);
		src += s->SourceByteStride;
		s->ZSourceByteCursor += s->SourceByteStride;
		row++;
	} while ((int8_t)row < (int8_t)s->OuterCount);
}

}
