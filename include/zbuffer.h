// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).
#pragma once

#include "rect.h"

class Surface;

#define ZBUFFER_MAX    0x8000

class ZBuffer
{
		friend class IsometricTileTypeClass;
#ifdef RA2_SDL
		friend struct RA2_HiDPI_Access;
#endif
	public:

		ZBuffer(Rect rect);
		~ZBuffer(void) { Release_Surface(); }

		unsigned short Get_Scroll(void) const { return(ScrollOffset); }
		void Set_Scroll(int position) { ScrollOffset = position; }
		int Get_Scroll_Delta(int position) const { return(ScrollOffset - position); }

		void Copy_To(Surface * surface, Rect rect);

		void Set(PtrUInt dst, int size, unsigned short value);

		void Pan(int x_delta, int y_delta, unsigned short value);

		bool Fill(unsigned short value);
		bool Fill(unsigned short value, Rect rect);

		void Update(Rect rect);

		PtrUInt Get_Buffer_Offset(Point2D position);

		PtrUInt Wrap_Overflow(PtrUInt position) const;
		PtrUInt Wrap_Underflow(PtrUInt position) const;

		Surface * Get_Surface(void) const { return(SurfacePtr); }

		Rect const & Get_Bounds(void) const { return(Bounds); }
		unsigned int Get_Buffer_Width(void) const { return(BufferWidth); }
		PtrUInt Get_Buffer_End(void) const { return(BufferEnd); }
		int Get_Buffer_Height(void) const { return(BufferHeight); }

	private:
		void Release_Surface(void);

	public:

		Rect Bounds;

	private:

		int SurfaceOffset;

		Surface *SurfacePtr;

		PtrUInt BufferStart;
		PtrUInt BufferEnd;
		unsigned int BufferSize;

		unsigned int ScrollOffset;

		int BufferWidth;
		int BufferHeight;
};

inline PtrUInt ZBuffer::Wrap_Overflow(PtrUInt position) const
{
	if (position >= BufferEnd) {
		position -= BufferSize;
	}
	return(position);
}

inline PtrUInt ZBuffer::Wrap_Underflow(PtrUInt position) const
{
	if (position < BufferStart) {
		position += BufferSize;
	}
	return(position);
}

extern ZBuffer *DepthBuffer;

inline unsigned short *Blit_Wrap_Z_Buffer(unsigned short *buf)
{
	return((unsigned short *)DepthBuffer->Wrap_Overflow((PtrUInt)buf));
}

