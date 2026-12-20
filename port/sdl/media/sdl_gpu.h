// SPDX-License-Identifier: MIT
// GPU presentation of the RGB565 primary through SDL's Metal renderer.

#pragma once

struct SDL_Renderer;

// Draws the top-left width x height of a buffer of `rows` RGB565 rows over the renderer's viewport,
// converted and scaled by a shader. Returns false when the GPU cannot, and the caller uses the CPU.
bool RA2_Gpu_Draw(SDL_Renderer * renderer, void const * pixels, int pitch, int rows, int width, int height, bool nearest);
// Drops the GPU's view of a primary that is about to be freed.
void RA2_Gpu_Forget_Primary(void);
