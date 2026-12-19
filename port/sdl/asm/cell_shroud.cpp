// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

#include "always.h"
#include "globals.h"
#include "cell.h"
#include "_rect.h"
#include "abuffer.h"
#include "filesystem.h"
#include "msanim.h"
#include "scenario.h"

extern "C" {
	extern bool CellShroudShapesLoaded;
	extern SHPStruct const * CellShadowShapes;
	extern SHPStruct const * CellFogShapes;
}
// The shroud pixel value that leaves the alpha buffer unchanged.
extern int const DAT_007E4EB8;

// Fills the alpha buffer from a frame of SHROUD.SHP, or of FOG.SHP under fog of war, clipped
// to the rectangle; pixel 0FEh leaves the buffer as it is.
void CellClass::Draw_Shroud_Or_Fog_Shape(Point2D const & xpoint, Rect const & cliprect, int index)
{
	typedef decltype(AlphaBuffer->Get_Buffer_End()) BufferPos;
	auto advance = [](BufferPos pos, int bytes) {return (BufferPos)(pos + (BufferPos)(ptrdiff_t)bytes);};

	if (!CellShroudShapesLoaded) {
		CellShroudShapesLoaded = true;
		CellShadowShapes = (SHPStruct const *)FileSystem::LoadFile("SHROUD.SHP", false);
		CellFogShapes = (SHPStruct const *)FileSystem::LoadFile("FOG.SHP", false);
	}
	SHPStruct const * shapes = Scen->Special.IsFogOfWar ? CellFogShapes : CellShadowShapes;

	Rect frame = shapes->GetFrameBounds(index);

	int shape_bottom = xpoint.Y + frame.Height + frame.Y;
	if (shape_bottom < cliprect.Y + 1) return;
	int clip_bottom = cliprect.Height + cliprect.Y;
	if (xpoint.Y >= clip_bottom) return;
	int shape_right = frame.Width + xpoint.X + frame.X;
	if (shape_right < cliprect.X + 1) return;
	int clip_right = cliprect.Width + cliprect.X;
	if (xpoint.X >= clip_right) return;

	int top = cliprect.Y;
	if (top <= frame.Y + xpoint.Y) top = frame.Y + xpoint.Y;
	int src_y = top - xpoint.Y - frame.Y;
	int bottom = (clip_bottom < shape_bottom) ? clip_bottom : shape_bottom;

	int left = cliprect.X;
	if (left <= frame.X + xpoint.X) left = frame.X + xpoint.X;
	int src_x = left - xpoint.X - frame.X;
	int right = (clip_right < shape_right) ? clip_right : shape_right;

	int shape_skip = xpoint.X - right + src_x + frame.Width + frame.X;
	int alpha_skip = (int)AlphaBuffer->Get_Buffer_Width() - right + left;

	unsigned char const * src = shapes->GetPixels(index);
	BufferPos dst = (BufferPos)AlphaBuffer->Get_Buffer_Offset(Point2D(left, top - TacticalRect.Y));
	src += src_y * frame.Width + src_x;
	int height = bottom - top;

	BufferPos last = advance(dst, ((right - left) + (int)AlphaBuffer->Get_Buffer_Width() * height) * 2 + 4);
	if (last >= AlphaBuffer->Get_Buffer_End()) {
		if (top >= bottom) return;
		for (int rows = height; rows != 0; rows--) {
			if (left < right) {
				for (int count = right - left; count != 0; count--) {
					unsigned char pixel = *src++;
					if (pixel != 0xFE) {
						*(unsigned short *)dst = pixel;
					}
					dst = AlphaBuffer->Wrap_Overflow(advance(dst, 2));
				}
			}
			dst = AlphaBuffer->Wrap_Overflow(advance(dst, alpha_skip * 2));
			src += shape_skip;
		}
		return;
	}

	unsigned short * out = (unsigned short *)dst;
	int rows = height;
	do {
		int count = right - left;
		do {
			unsigned int pixel = *src++;
			if (pixel != (unsigned int)DAT_007E4EB8) {
				*out = (unsigned short)pixel;
			}
			out++;
		} while (--count > 0);
		src += shape_skip;
		out += alpha_skip;
	} while (--rows > 0);
}
