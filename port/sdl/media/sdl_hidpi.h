// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

// High-DPI drawing: with a scale N above 1, every DSurface keeps N x N pixels for each game
// pixel. Game coordinates stay as they are; the drawing calls map them onto the scaled pixels.

#pragma once

#include "rect.h"
#include "zgrad.hh"
#include "draw.hh"
#include <stddef.h>

class Surface;
class DSurface;
class Blitter;
class RLEBlitter;
class ConvertClass;
class ShapeSet;

// The scale new surfaces get; the zoom raises it above the starting scale while zoomed in.
extern int RA2_HiDPI_Scale;
extern int RA2_HiDPI_Base_Scale;

enum { RA2_FULLSCREEN_FIT, RA2_FULLSCREEN_PIXEL };
// Fullscreen switches the display to its native pixel mode instead of keeping the desktop's.
extern bool RA2_Native_Fullscreen;
// Fullscreen fills the screen keeping proportions, or shows every scaled pixel 1:1 in the centre.
extern int RA2_Fullscreen_Scaling;


// How far each Cmd+wheel step zooms, as a multiple of the usual quarter octave: 0.01 to 100.
extern float RA2_Wheel_Zoom_Factor;

// Takes --high_dpi_scale=N, --window_scale=X, --native_fullscreen, --fullscreen_scaling=fit|pixel,
// --wheel_zoom_factor=X and --resolution=WxH.
bool RA2_HiDPI_Argument(char const * arg);
// Reads the same settings under [Video] in RA2MD.INI unless the command line gave them.
void RA2_HiDPI_Configure(void);

void RA2_HiDPI_Allocate(DSurface * surface);
void * RA2_HiDPI_Open_Proxy(DSurface const * surface);
void RA2_HiDPI_Close_Proxy(DSurface const * surface);
// The next Lock() of this surface writes only inside `area`, so folding its writes scans only that.
void RA2_HiDPI_Lock_Hint(Surface & surface, Rect const & area);
void RA2_HiDPI_Lock_Unused(Surface & surface);
// A nested Lock(): folds earlier proxy writes and brings the proxy up to date before handing it out.
void RA2_HiDPI_Lend_Proxy(DSurface const * surface);
// The last Unlock(): folds proxy writes and leaves areas drawn since for the next lock to refresh.
void RA2_HiDPI_Release_Proxy(DSurface const * surface);

bool RA2_HiDPI_Fill_Rect(Surface & surface, Rect const & cliprect, Rect const & fillrect, int color);
bool RA2_HiDPI_Put_Pixel(Surface & surface, Point2D const & point, int color);
int RA2_HiDPI_Get_Pixel(Surface const & surface, Point2D const & point);

bool RA2_HiDPI_Bit_Blit(Surface & dest, Rect const & dcliprect, Rect const & ddrect, Surface const & source, Rect const & scliprect, Rect const & ssrect, Blitter const & blitter, int zdepth, ZGradientType zgrad, int alpha, unsigned short tint);
bool RA2_HiDPI_RLE_Blit(Surface & dest, Rect const & dcliprect, Rect const & ddrect, Surface const & source, Rect const & scliprect, Rect const & ssrect, RLEBlitter const & blitter, int zdepth, ZGradientType zgrad, int alpha, Surface * zshape, Point2D zpoint, unsigned short tint);

// Draws a shape from its pre-scaled art, if the asset folder has one for this scale.
bool RA2_HiDPI_Draw_Shape(Surface & surface, ConvertClass & convert, ShapeSet const * shapefile, int shapenum, Point2D const & point, Rect const & window, ShapeFlags_Type flags, unsigned char const * remap, int height_offset, ZGradientType zgrad, int intensity, unsigned short tint_color, ShapeSet const * z_shapefile, int z_shapenum, Point2D z_off);

// Pre-scaled shape art from the asset folder, keyed by the original file's header.
void RA2_HiDPI_Register_Shape(unsigned char const * original, size_t original_size, unsigned char const * scaled, size_t scaled_size, int scale);

// Pre-scaled terrain tile art: a set is keyed by the original file, each tile by its offset.
void * RA2_HiDPI_Begin_Tiles(unsigned char const * original, size_t original_size, int scale);
void RA2_HiDPI_Add_Tile(void * set, int offset, unsigned char const * diamond, unsigned char const * extra, size_t extra_size);
// Redraws the pixels a terrain tile just drew from its pre-scaled art, if there is one.
void RA2_HiDPI_Draw_Tile_Detail(Surface & surface, void const * tileset, void const * tilerecord, int x, int y, Rect const & cliprect, bool use_z, unsigned int base_depth, unsigned short const * light_remap, unsigned short const * translate, int tactical_y);

// Pre-scaled pictures, by file name; attached to the surface a picture is read into.
void RA2_HiDPI_Register_Picture(char const * name, int scale, int width, int height, int channels, unsigned char const * pixels);
void RA2_HiDPI_Attach_Picture(Surface * surface, char const * name);
// Gives `to` the scaled copy of `from` passed through a colour table, as the game converted it.
void RA2_HiDPI_Convert_Picture(Surface const * from, Surface * to, unsigned short const * hicolor, unsigned char const * bytes);
void RA2_HiDPI_Forget_Surface(Surface const * surface);
