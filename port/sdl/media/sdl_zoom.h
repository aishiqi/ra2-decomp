// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

// Battlefield zoom. Screen coordinates are game pixels of the unzoomed layout; canvas coordinates
// are those of the surfaces the game draws, whose battlefield is larger while zoomed out.

#pragma once

struct SDL_Renderer;

// A part of the screen and the part of the canvas shown in it.
struct RA2_Zoom_Region {
	float ScreenX, ScreenY, ScreenW, ScreenH;
	float CanvasX, CanvasY, CanvasW, CanvasH;
	// The battlefield, drawn scaled; other regions are pixel for pixel.
	bool Scaled;
};

// True while the screen shows regions of the canvas instead of the canvas as it is.
bool RA2_Zoom_Active(void);
int RA2_Zoom_Screen_Width(void);
int RA2_Zoom_Screen_Height(void);
int RA2_Zoom_Regions(RA2_Zoom_Region * regions, int max);

void RA2_Zoom_Screen_To_Canvas(int sx, int sy, int * cx, int * cy);
void RA2_Zoom_Canvas_To_Screen(int cx, int cy, int * sx, int * sy);
// True when a screen point is on the shown battlefield.
bool RA2_Zoom_In_Field(int sx, int sy);
// The battlefield's canvas point for a screen point, held to the shown battlefield's edges.
void RA2_Zoom_Field_Point(int sx, int sy, int * cx, int * cy);
// The canvas's command bar top less the screen's, for overlays laid out in canvas coordinates.
int RA2_Zoom_Command_Bar_Shift(void);

// Command and the wheel at a screen point: zooms by steps (positive in) and returns true when in a game.
bool RA2_Zoom_Wheel(float steps, int sx, int sy);
// A drag of the battlefield by screen pixels, moving the map with it; true when in a game.
bool RA2_Zoom_Drag(float dx, float dy);
// A pinch at a screen point: zooms by the ratio of the fingers' new spread to their old one.
bool RA2_Zoom_Pinch(float ratio, int sx, int sy);
// A left button press or release at a screen point; true when the zoom buttons took it.
bool RA2_Zoom_Click(int sx, int sy, bool down);
// Commands for input scripts: "in", "out", "reset", or a zoom level such as "0.5".
void RA2_Zoom_Command(char const * text);

// The zoom buttons, the battlefield tooltip and, while zoomed, the cursor, in screen coordinates.
void RA2_Zoom_Draw_Overlay(SDL_Renderer * renderer, int mouse_sx, int mouse_sy);

// Whether the port draws the pointer in the menus, where iOS has no system pointer to show.
bool RA2_Menu_Pointer_Shown(void);
// A new primary of this many game pixels; any primary the zoom did not ask for ends the zoom.
void RA2_Zoom_Primary(int width, int height);
// True while the zoom itself is changing the game's video mode.
bool RA2_Zoom_Changing_Mode(void);
// Called when the game has drawn a frame.
void RA2_Zoom_Frame_Drawn(void);
// The game's request to move its view; true when the screen shows it between game frames instead.
bool RA2_Zoom_Scroll(int dx, int dy);
// Moves the view by the scrolling due since the last call, before each present.
void RA2_Zoom_Step_Scroll(void);
// True while there is scrolling left to show.
bool RA2_Zoom_Scrolling(void);
// True between handing the view to the game and the game drawing it there.
bool RA2_Zoom_Awaiting_Draw(void);
