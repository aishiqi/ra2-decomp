// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

#include "always.h"
#include "dsurface.h"
#include "_surface.h"
#include "ra2_sdl.h"
#include "abuffer.h"
#include <vector>
#include <SDL.h>
#include <string.h>

/*
** Writes one of the game's surfaces (composite, tile, hidden, sidebar, alternate, visible)
** to a BMP file; returns false if the name is unknown or the surface does not exist.
*/
bool RA2_Debug_Dump_Surface(char const * name, char const * path)
{
	if (strcmp(name, "alpha") == 0 && AlphaBuffer != NULL) {
		int w = AlphaBuffer->Get_Bounds().Width;
		int h = AlphaBuffer->Get_Bounds().Height;
		size_t size = (size_t)w * h * 2;
		unsigned char const * end = (unsigned char const *)AlphaBuffer->Get_Buffer_End();
		unsigned char const * start = end - size;
		unsigned char const * first = (unsigned char const *)AlphaBuffer->Get_Buffer_Offset(Point2D(0, 0));
		std::vector<unsigned char> ring(size);
		memcpy(&ring[0], first, end - first);
		memcpy(&ring[end - first], start, first - start);
		std::vector<unsigned char> gray((size_t)w * h * 3);
		for (size_t i = 0; i < (size_t)w * h; i++) {
			unsigned v = ((unsigned short const *)&ring[0])[i];
			unsigned char g = (unsigned char)(v > 0x7F ? 255 : v * 2);
			gray[i * 3] = gray[i * 3 + 1] = gray[i * 3 + 2] = g;
		}
		SDL_Surface * image = SDL_CreateRGBSurfaceWithFormatFrom(&gray[0], w, h, 24, w * 3, SDL_PIXELFORMAT_RGB24);
		bool ok = image != NULL && SDL_SaveBMP(image, path) == 0;
		if (image != NULL) SDL_FreeSurface(image);
		return ok;
	}

	Surface * surface = NULL;
	if (strcmp(name, "composite") == 0) surface = CompositeSurface;
	else if (strcmp(name, "tile") == 0) surface = TileSurface;
	else if (strcmp(name, "hidden") == 0) surface = HiddenSurface;
	else if (strcmp(name, "sidebar") == 0) surface = SidebarSurface;
	else if (strcmp(name, "alternate") == 0) surface = AlternateSurface;
	else if (strcmp(name, "visible") == 0) surface = VisibleSurface;
	if (surface == NULL || surface->Bytes_Per_Pixel() != 2) return false;

	void * pixels = surface->Lock();
	if (pixels == NULL) return false;
	SDL_Surface * image = SDL_CreateRGBSurfaceWithFormatFrom(pixels, surface->Get_Width(), surface->Get_Height(), 16, surface->Stride(), SDL_PIXELFORMAT_RGB565);
	bool ok = image != NULL && SDL_SaveBMP(image, path) == 0;
	if (image != NULL) SDL_FreeSurface(image);
	surface->Unlock();
	return ok;
}
