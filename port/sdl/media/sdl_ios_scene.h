// SPDX-License-Identifier: MIT
// The iOS application scene: the game's window joins it once iOS has connected it.

#pragma once

struct SDL_Window;

void RA2_iOS_Attach_Window(SDL_Window * window);

// The rate at which iOS now shows the game's pictures, or 0 while unknown.
int RA2_iOS_Refresh_Rate(void);
