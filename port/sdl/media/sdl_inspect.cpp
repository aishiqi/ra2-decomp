// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

// Main-thread requests from port/inspect: files through the game's file system, and crops of the
// tactical view around a world coordinate.

#include "always.h"
#include "ccfile.h"
#include "dsurface.h"
#include "_surface.h"
#include "tactical.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern Tactical * TacticalMap;

static int Read_Game_File(char const * name, void ** data, size_t * size)
{
	CCFileClass file(name);
	if (!file.Is_Available()) return 0;
	int length = file.Size();
	if (length <= 0) return 0;
	void * buffer = malloc((size_t)length);
	if (buffer == NULL) return 0;
	int got = file.Read(buffer, length);
	file.Close();
	if (got != length) {
		free(buffer);
		return 0;
	}
	*data = buffer;
	*size = (size_t)length;
	return 1;
}

// Replies with the crop's width and height as two ints, then its RGB565 pixels, row by row.
static int Crop_Tactical_View(int x, int y, int z, int width, int height, void ** data, size_t * size)
{
	if (TacticalMap == NULL || CompositeSurface == NULL || CompositeSurface->Bytes_Per_Pixel() != 2) return 0;
	if (width <= 0 || height <= 0 || width > 1024 || height > 1024) return 0;
	Point2D pixel;
	if (!TacticalMap->Coord_To_Pixel(Coord(x, y, z), pixel)) return 0;

	size_t bytes = 8 + (size_t)width * height * 2;
	unsigned char * reply = (unsigned char *)calloc(1, bytes);
	if (reply == NULL) return 0;
	memcpy(reply, &width, 4);
	memcpy(reply + 4, &height, 4);
	unsigned short * out = (unsigned short *)(reply + 8);

	unsigned char * pixels = (unsigned char *)CompositeSurface->Lock();
	if (pixels == NULL) {
		free(reply);
		return 0;
	}
	int left = pixel.X - width / 2;
	int top = pixel.Y - height / 2;
	int surface_width = CompositeSurface->Get_Width();
	int surface_height = CompositeSurface->Get_Height();
	for (int row = 0; row < height; row++) {
		int sy = top + row;
		if (sy < 0 || sy >= surface_height) continue;
		unsigned short const * line = (unsigned short const *)(pixels + (size_t)sy * CompositeSurface->Stride());
		for (int col = 0; col < width; col++) {
			int sx = left + col;
			if (sx >= 0 && sx < surface_width) out[row * width + col] = line[sx];
		}
	}
	CompositeSurface->Unlock();
	*data = reply;
	*size = bytes;
	return 1;
}

extern "C" int RA2_Inspect_Handle(char const * request, void ** data, size_t * size)
{
	if (strncmp(request, "FILE ", 5) == 0) return Read_Game_File(request + 5, data, size);
	int x, y, z, width, height;
	if (sscanf(request, "VIEW %d %d %d %d %d", &x, &y, &z, &width, &height) == 5) {
		return Crop_Tactical_View(x, y, z, width, height, data, size);
	}
	return 0;
}
