// SPDX-License-Identifier: MIT
// GPU presentation of the RGB565 primary through SDL's Metal renderer.

#pragma once

struct SDL_Renderer;

// Draws width x height RGB565 pixels over the renderer's viewport, converted and scaled by a
// shader. Returns false when the GPU cannot do it, and from then on the caller converts on the CPU.
bool RA2_Gpu_Draw(SDL_Renderer * renderer, void const * pixels, int pitch, int width, int height, bool nearest);
