// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

// DSurface members of the SDL build, included by src/dsurface.cpp: every surface, the primary
// included, is a plain RGB565 buffer in memory; the primary is presented through SDL.

#include "bsurface.h"
#include "sdl_hidpi.h"

extern int VideoModeWidth;
extern int VideoModeHeight;

DSurface::DSurface(int width, int height, unsigned char system_memory, bool device_3d) :
	BASECLASS(width, height),
	BytesPerPixel(2),
	LockPtr(NULL),
	IsPrimary(false),
	IsVideoRam(false),
	SurfacePtr(NULL),
	Pitch(width * 2),
	ProxyPtr(NULL),
	MirrorPtr(NULL),
	BlockIDs(NULL)
{
	if (width > 0 && height > 0) {
		RA2_HiDPI_Allocate(this);
	}
}

DSurface::~DSurface(void)
{
	if (IsPrimary) {
		RA2_Video_Set_Primary(NULL, 0, 0, 0);
	}
	free(SurfacePtr);
	free(ProxyPtr);
	free(MirrorPtr);
	free(BlockIDs);
	SurfacePtr = NULL;
	ProxyPtr = NULL;
	MirrorPtr = NULL;
	BlockIDs = NULL;
}

DSurface::DSurface(void) :
	BytesPerPixel(2),
	LockPtr(NULL),
	IsPrimary(false),
	IsVideoRam(false),
	SurfacePtr(NULL),
	Pitch(0),
	ProxyPtr(NULL),
	MirrorPtr(NULL),
	BlockIDs(NULL)
{
}

DSurface * DSurface::Create_Primary(DSurface ** backsurface1)
{
	DebugString("DSurface::Create_Primary\n");
	AllowStretchBlits = false;
	AllowHWFill = false;

	int width = VideoModeWidth > 0 ? VideoModeWidth : 800;
	int height = VideoModeHeight > 0 ? VideoModeHeight : 600;
	DSurface * surface = new DSurface(width, height);
	if (surface->SurfacePtr == NULL) {
		delete surface;
		return(NULL);
	}
	surface->IsPrimary = true;
	if (backsurface1 != NULL) {
		*backsurface1 = new DSurface(width, height);
	}

	RedRight = 11;
	RedLeft = 3;
	GreenRight = 5;
	GreenLeft = 2;
	BlueRight = 0;
	BlueLeft = 3;
	PrimaryColorMode = COLORMODE_565;
	HalfbrightMask = (unsigned short)Build_Hicolor_Pixel(127, 127, 127);
	QuarterbrightMask = (unsigned short)Build_Hicolor_Pixel(63, 63, 63);
	EighthbrightMask = (unsigned short)Build_Hicolor_Pixel(31, 31, 31);

	RA2_Video_Set_Primary(surface->SurfacePtr, width * surface->HiScale, height * surface->HiScale, surface->Pitch);
	DebugString("DSurface::Create_Primary done\n");
	return(surface);
}

inline bool Restore_Surface(DSurface const * surface)
{
	return(surface->SurfacePtr != NULL);
}

int DSurface::Bytes_Per_Pixel(void) const
{
	return(BytesPerPixel);
}

int DSurface::Stride(void) const
{
	return(HiScale > 1 ? Width * BytesPerPixel : Pitch);
}

void * DSurface::Lock(Point2D point) const
{
	if (SurfacePtr == NULL) return(NULL);
	if (point.X < 0 || point.Y < 0) return(NULL);

	if (LockCount == 0) {
		LockPtr = HiScale > 1 ? RA2_HiDPI_Open_Proxy(this) : SurfacePtr;
	} else if (HiScale > 1) {
		RA2_HiDPI_Lend_Proxy(this);
	}
	BASECLASS::Lock();
	return(((char*)LockPtr) + point.Y * Stride() + point.X * Bytes_Per_Pixel());
}

bool DSurface::Can_Lock(int x, int y) const
{
	return(SurfacePtr != NULL);
}

bool DSurface::Can_Blit(void) const
{
	return(SurfacePtr != NULL);
}

bool DSurface::Unlock(void) const
{
	if (LockCount > 0) {
		BASECLASS::Unlock();
		if (LockCount == 0) {
			if (HiScale > 1) RA2_HiDPI_Release_Proxy(this);
			LockPtr = NULL;
			if (IsPrimary) {
				RA2_Video_Mark_Dirty();
			}
		}
		return(true);
	}
	return(false);
}

bool DSurface::Is_Lost(void) const
{
	return(false);
}

bool DSurface::Restore_Check(void) const
{
	return(Restore_Surface(this));
}

bool DSurface::Blit_From(Rect const & destrect, Surface const & ssource, Rect const & sourcerect, bool trans, bool unknown)
{
	return(Blit_From(Get_Rect(), destrect, ssource, ssource.Get_Rect(), sourcerect, trans, unknown));
}

// Copies the source rectangle resized to the destination's size, repeating or dropping pixels.
static bool Stretch(DSurface & dest, Rect const & dcliprect, Rect const & destrect, Surface const & ssource, Rect const & scliprect, Rect const & sourcerect)
{
	Surface & source = const_cast<Surface &>(ssource);
	Rect from(sourcerect.X + scliprect.X, sourcerect.Y + scliprect.Y, sourcerect.Width, sourcerect.Height);
	Rect whole = source.Get_Rect();
	if (from.X < 0 || from.Y < 0 || from.X + from.Width > whole.Width || from.Y + from.Height > whole.Height) return(false);

	BSurface resized(destrect.Width, destrect.Height, 2);
	unsigned char const * in = (unsigned char const *)source.Lock();
	if (in == NULL) return(false);
	unsigned char * out = (unsigned char *)resized.Lock();
	for (int y = 0; y < destrect.Height; y++) {
		unsigned short const * from_row = (unsigned short const *)(in + (from.Y + y * from.Height / destrect.Height) * source.Stride());
		unsigned short * to_row = (unsigned short *)(out + y * resized.Stride());
		for (int x = 0; x < destrect.Width; x++) {
			to_row[x] = from_row[from.X + x * from.Width / destrect.Width];
		}
	}
	resized.Unlock();
	source.Unlock();
	return(dest.Blit_From(dcliprect, destrect, resized, resized.Get_Rect(), resized.Get_Rect(), false, true));
}

bool DSurface::Blit_From(Rect const & dcliprect, Rect const & destrect, Surface const & ssource, Rect const & scliprect, Rect const & sourcerect, bool trans, bool unknown)
{
	if (!dcliprect.Is_Valid() || !scliprect.Is_Valid() || !destrect.Is_Valid() || !sourcerect.Is_Valid()) return(false);
	if (SurfacePtr == NULL) return(false);
	bool resized = destrect.Width != sourcerect.Width || destrect.Height != sourcerect.Height;
	if (resized && !trans && ssource.Is_Direct_Draw() && Bytes_Per_Pixel() == 2 && ssource.Bytes_Per_Pixel() == 2) {
		return(Stretch(*this, dcliprect, destrect, ssource, scliprect, sourcerect));
	}
	return(BASECLASS::Blit_From(dcliprect, destrect, ssource, scliprect, sourcerect, trans, unknown));
}

bool DSurface::Fill_Rect(Rect const & fillrect, int color)
{
	return(DSurface::Fill_Rect(Get_Rect(), fillrect, color));
}

bool DSurface::Fill_Rect(Rect const & cliprect, Rect const & fillrect, int color)
{
	if (SurfacePtr == NULL || !fillrect.Is_Valid()) return(false);
	return(BASECLASS::Fill_Rect(cliprect, fillrect, color));
}
