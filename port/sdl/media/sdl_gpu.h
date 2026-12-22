// SPDX-License-Identifier: MIT
// GPU presentation of the RGB565 primary through SDL's Metal renderer.

#pragma once

struct SDL_Renderer;

// A part of the texture, in texels, and where it goes, in the renderer's logical coordinates within
// its viewport. Scaled parts at a fractional zoom are smoothed; shrinking always averages.
struct RA2_Gpu_Quad {
	float SrcX, SrcY, SrcW, SrcH;
	float DstX, DstY, DstW, DstH;
	bool Scaled;
};

// Draws parts of the top-left width x height of a buffer of `rows` RGB565 rows, converted and
// scaled by a shader. Returns false when the GPU cannot, and the caller uses the CPU.
bool RA2_Gpu_Draw(SDL_Renderer * renderer, void const * pixels, int pitch, int rows, int width, int height, RA2_Gpu_Quad const * quads, int count, bool nearest);
// Has a thread of its own wait for the display to free each next picture, instead of the game.
void RA2_Gpu_Fetch_Ahead(SDL_Renderer * renderer);
// False while drawing a new picture would wait for the display.
bool RA2_Gpu_Present_Ready(void);
// Drops the GPU's view of a primary that is about to be freed.
void RA2_Gpu_Forget_Primary(void);
