// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

#include "always.h"
#include "dsurface.h"
#include "_surface.h"
#include "ra2_sdl.h"
#include <SDL.h>
#include <string.h>

/*
** Writes one of the game's surfaces (composite, tile, hidden, sidebar, alternate, visible)
** to a BMP file; returns false if the name is unknown or the surface does not exist.
*/
bool RA2_Debug_Dump_Surface(char const * name, char const * path)
{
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
