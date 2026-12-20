// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).
#pragma once

#include "rect.h"

class Surface;

class ABuffer
{
		friend class IsometricTileTypeClass;
#ifdef RA2_SDL
		friend struct RA2_HiDPI_Access;
#endif
	public:

		ABuffer(Rect rect);
		~ABuffer(void) { Release_Surface(); }

		unsigned Get_Scroll(void) const { return(ScrollOffset); }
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

inline PtrUInt ABuffer::Wrap_Overflow(PtrUInt position) const
{
	if (position >= BufferEnd) {
		position -= BufferSize;
	}
	return(position);
}

inline PtrUInt ABuffer::Wrap_Underflow(PtrUInt position) const
{
	if (position < BufferStart) {
		position += BufferSize;
	}
	return(position);
}

extern ABuffer * AlphaBuffer;

inline unsigned short *Blit_Wrap_A_Buffer(unsigned short *buf)
{
	return((unsigned short *)AlphaBuffer->Wrap_Overflow((PtrUInt)buf));
}
