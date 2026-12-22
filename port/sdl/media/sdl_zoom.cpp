// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

// Battlefield zoom: the battlefield scales while the sidebar and command bar stay pixel for pixel.
// Zoomed out, the game draws a larger battlefield, the canvas, which the presentation scales to fit.

#include "always.h"
#include "sdl_zoom.h"

#include "dsurface.h"
#include "globals.h"
#include "goptions.h"
#include "convert.h"
#include "_convert.h"
#include "mouse.h"
#include "msanim.h"
#include "msglist.h"
#include "rect.h"
#include "session.h"
#include "tactical.h"
#include "wwmous.h"
#include "_surface.h"

#include <SDL.h>
#include <TargetConditionals.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern Rect TacticalRect;
extern Rect VisibleRect;
extern Tactical * TacticalMap;
extern MouseClass Map;
extern WWMouseClass * _Mouse;
extern int RA2_HiDPI_Scale;
extern int RA2_HiDPI_Base_Scale;
extern float RA2_Wheel_Zoom_Factor;
extern Rect * DAT_00B0FC58;
extern int DAT_00B0CC24;
bool Change_Display_Mode(int width, int height);
void __fastcall Relayout_Sidebar_Art(int width, int height);
bool FUN_0072F430(void);
bool RA2_Mouse_Draw_Frame(DSurface * surface, Rect * frame);
bool RA2Menu_On_Screen(void);
bool RA2_Cursor_High_Refresh(void);
bool RA2_Port_Draws_Rubber_Band(void);
void RA2_Video_Game_Step(void);
bool RA2_Video_Left_Release(int * x, int * y);

namespace {

int const SIDEBAR_WIDTH = 168;
int const BAR_HEIGHT = 32;
float const MAX_ZOOM = 4.0f;
// The levels the buttons step through.
float const LEVELS[] = { 0.25f, 1.0f / 3.0f, 0.5f, 1.0f, 2.0f, 3.0f, 4.0f };
int const LEVEL_COUNT = sizeof(LEVELS) / sizeof(LEVELS[0]);
// Canvas pixels beyond which zooming out stops: what the GPU can sample and memory can hold.
int const MAX_TEXTURE = 16384;
double const MAX_CANVAS_PIXELS = 128.0 * 1024 * 1024;

// The screen, in game pixels of the unzoomed layout.
int BaseW = 0, BaseH = 0;
// Zoom levels: what the buttons and wheel asked for, what is shown, and what the canvas holds.
float Target = 1.0f, Shown = 1.0f, Canvas = 1.0f;
// Pixels per game pixel the game's surfaces were last made with.
int Density = 1;
// How far below the screen's the canvas's command bar sits while the canvas is larger.
int CanvasShift = 0;
// The canvas point at the centre of the screen's battlefield, from the canvas battlefield's centre.
double OffX = 0.0, OffY = 0.0;
// The screen point that stays over the same spot of the map while the zoom changes.
int AnchorX = 0, AnchorY = 0;
bool Changing = false;
bool Recentre = false;
Uint32 LastTick = 0, SettledAt = 0;
int Pressed = -1;
// Open menu dialogs, and the zoom to return to when the last one closes.
int SuspendDepth = 0;
bool Suspended = false;
float ResumeLevel = 1.0f;

// The battlefield tooltip, drawn on a surface of its own while zoomed.
DSurface * TipSurface = NULL;
Rect TipWhere;
unsigned TipFrame = 0, Serial = 1;
bool TipVisible = false;

// The cursor's current frame as a texture with alpha.
SDL_Texture * CursorTexture = NULL;
SDL_Renderer * CursorRenderer = NULL;
SHPStruct const * CursorImage = NULL;
int CursorFrameIndex = -1;
Rect CursorFrame;
DSurface * CursorBlack = NULL;
DSurface * CursorWhite = NULL;

// Canvas pixels drawn beyond each side of the screen's battlefield, which the view slides over
// between game frames while the cursor is drawn at the display's rate.
int const SCROLL_MARGIN = 160;
int Margin = 0;
// Map scrolling the game asked for that the screen has not shown yet, and how fast to show it.
double ScrollLeftX = 0.0, ScrollLeftY = 0.0, ScrollRateX = 0.0, ScrollRateY = 0.0;
Uint64 ScrollTick = 0, FrameStart = 0;
double FramePeriod = 1.0 / 30.0;
// The game's view when scrolling was last handed to it, and whether its redraw is still to come.
Point2D HandedAt(0, 0);
bool AwaitingDraw = false;
bool Scrolled = false;

SDL_Texture * TipTexture = NULL;
int TipTextureW = 0, TipTextureH = 0;

// Text the game draws at the battlefield's edges, kept at the screen's edges at its own size.
struct TextLayer {
	DSurface * Surf;
	int Width, Height;
	unsigned Frame;
	bool Visible, Fresh;
	SDL_Texture * Texture;
	SDL_Renderer * Owner;
};
TextLayer MessageLayer, TimerLayer;
int const MESSAGE_HEIGHT = 160;
int const TIMER_HEIGHT = 240;
// The layer's color for pixels the game drew nothing on.
unsigned short const LAYER_CLEAR = 0xF81F;

int Screen_Field_W(void) { return BaseW - SIDEBAR_WIDTH; }
int Screen_Field_H(void) { return BaseH - BAR_HEIGHT; }
int Canvas_W(void) { return VisibleRect.Width; }
int Canvas_H(void) { return VisibleRect.Height; }
int Field_W(void) { return Canvas_W() - SIDEBAR_WIDTH; }
int Field_H(void) { return Canvas_H() - BAR_HEIGHT; }

bool In_Battle(void)
{
	return GameActive && TacticalActive && TacticalMap != NULL && Options.IsSidebarOnRight && !Debug_Map
		&& BaseW > SIDEBAR_WIDTH * 2 && BaseH > BAR_HEIGHT * 4;
}

// The battlefield is on screen with nothing over it that needs the canvas shown as it is.
bool Battle_View(void)
{
	return In_Battle() && _dialog_count == 0 && SuspendDepth == 0;
}

// Menus are laid out for the screen's own size, so the canvas has no margin under them.
int Want_Margin(void)
{
	return RA2_Cursor_High_Refresh() && In_Battle() && SuspendDepth == 0 ? SCROLL_MARGIN : 0;
}

bool Canvas_Differs(void)
{
	return BaseW > 0 && (VisibleRect.Width != BaseW || VisibleRect.Height != BaseH || Density != RA2_HiDPI_Base_Scale);
}

// Where a dialog, laid out for the canvas, puts the screen's top left on the canvas.
void Dialog_Origin(int * x, int * y)
{
	int cw = Canvas_W(), ch = Canvas_H();
	int cx = cw >= 1024 ? cw / 2 : 400;
	int cy = ch >= 768 ? ch / 2 : 300;
	int ox = cx - BaseW / 2, oy = cy - BaseH / 2;
	if (ox > cw - BaseW) ox = cw - BaseW;
	if (oy > ch - BaseH) oy = ch - BaseH;
	if (ox < 0) ox = 0;
	if (oy < 0) oy = 0;
	*x = ox;
	*y = oy;
}

float Min_Zoom(void)
{
	float z = LEVELS[0];
	int s = RA2_HiDPI_Base_Scale > 0 ? RA2_HiDPI_Base_Scale : 1;
	float sw = (float)Screen_Field_W(), sh = (float)Screen_Field_H();
	int maxw = MAX_TEXTURE / s - SIDEBAR_WIDTH - 16, maxh = MAX_TEXTURE / s - BAR_HEIGHT;
	if (maxw > 0) z = fmaxf(z, sw / maxw);
	if (maxh > 0) z = fmaxf(z, sh / maxh);
	z = fmaxf(z, (float)sqrt((double)sw * sh * s * s / MAX_CANVAS_PIXELS));
	// Past the size of the map the game's view no longer fits it.
	int mapw = 60 * Map.LocalRect.Width;
	int maph = 30 * (2 * Map.LocalRect.Height + 9) / 2;
	if (mapw > 0) z = fmaxf(z, sw / mapw);
	if (maph > 0) z = fmaxf(z, sh / maph);
	return fminf(z, 1.0f);
}

// The canvas zoom for a level: the next coarser of 1, 1/2, 1/3 and 1/4, so a zoom out rarely
// needs a new canvas, never below what the map and memory allow.
float Canvas_For(float level)
{
	float least = Min_Zoom();
	if (level >= 1.0f) return 1.0f;
	float pick = least;
	for (int i = LEVEL_COUNT - 1; i >= 0; i--) {
		if (LEVELS[i] <= 1.0f && LEVELS[i] <= level + 1e-4f && LEVELS[i] >= least - 1e-4f) {
			pick = LEVELS[i];
			break;
		}
	}
	return pick;
}

// The scale the game draws at for a level: zoomed in, enough pixels to show the art 1:1 on
// the display, up to 4, within the texture and memory limits.
int Density_For(float level)
{
	int base = RA2_HiDPI_Base_Scale > 0 ? RA2_HiDPI_Base_Scale : 1;
	if (level <= 1.0f) return base;
	int s = (int)ceilf(base * level - 0.05f);
	if (s > 4) s = 4;
	while (s > base && ((BaseW + 16) * s > MAX_TEXTURE || BaseH * s > MAX_TEXTURE || (double)BaseW * BaseH * s * s > MAX_CANVAS_PIXELS)) s--;
	return s < base ? base : s;
}

void Anchor_At(int sx, int sy)
{
	if (sx < 0 || sy < 0 || sx >= Screen_Field_W() || sy >= Screen_Field_H()) {
		sx = Screen_Field_W() / 2;
		sy = Screen_Field_H() / 2;
	}
	AnchorX = sx;
	AnchorY = sy;
}

void Set_Target(float level)
{
	float least = Min_Zoom();
	if (level < least) level = least;
	if (level > MAX_ZOOM) level = MAX_ZOOM;
	Target = level;
	LastTick = SDL_GetTicks();
}

void Step(int direction)
{
	float least = Min_Zoom();
	float pick = Target;
	if (direction > 0) {
		for (int i = 0; i < LEVEL_COUNT; i++) {
			if (LEVELS[i] > Target * 1.01f) { pick = LEVELS[i]; break; }
		}
	} else {
		for (int i = LEVEL_COUNT - 1; i >= 0; i--) {
			if (LEVELS[i] < Target / 1.01f && LEVELS[i] >= least - 1e-4f) { pick = LEVELS[i]; break; }
		}
	}
	Anchor_At(-1, -1);
	Set_Target(pick);
}

// Makes the game draw a canvas for zoom z at a scale, keeping the map under the anchor where it is.
void Apply_Canvas(float z, int density)
{
	double sw = Screen_Field_W(), sh = Screen_Field_H();
	double ax = AnchorX + 0.5, ay = AnchorY + 0.5;
	double cx = Field_W() / 2.0 + OffX + (ax - sw / 2.0) / Shown;
	double cy = Field_H() / 2.0 + OffY + (ay - sh / 2.0) / Shown;
	double wx = cx + TacticalMap->TacPixelX;
	double wy = cy + TacticalMap->TacPixelY;

	int fw = Screen_Field_W(), fh = Screen_Field_H();
	int margin = Want_Margin();
	if (z < 1.0f) {
		fw = (int)ceil(fw / z);
		fh = (int)ceil(fh / z);
	}
	fw += 2 * margin;
	fh += 2 * margin;
	// Rows of whole 16-pixel groups keep the primary's rows aligned for the GPU.
	if (fw != Screen_Field_W()) fw += (16 - (fw + SIDEBAR_WIDTH) % 16) % 16;
	Canvas = z;
	Margin = margin;
	CanvasShift = fh + BAR_HEIGHT - BaseH;
	fprintf(stderr, "[zoom] the game draws a %dx%d battlefield at %dx for %.3gx\n", fw, fh, density, z);

	Changing = true;
	RA2_HiDPI_Scale = density;
	Density = density;
	if (FUN_0072F430()) {
		Relayout_Sidebar_Art(Options.ScreenWidth, Options.ScreenHeight);
		if (DAT_00B0FC58 != NULL) DAT_00B0CC24 = DAT_00B0FC58->Y;
	}
	// The mode change makes a new game cursor; it keeps the old one's hold on the pointer.
	bool captured = _Mouse != NULL && _Mouse->Is_Captured();
	Change_Display_Mode(fw + SIDEBAR_WIDTH, fh + BAR_HEIGHT);
	Changing = false;
	if (captured && _Mouse != NULL) _Mouse->Capture_Mouse();

	OffX = wx - TacticalMap->TacPixelX - (ax - sw / 2.0) / Shown - Field_W() / 2.0;
	OffY = wy - TacticalMap->TacPixelY - (ay - sh / 2.0) / Shown - Field_H() / 2.0;
	Recentre = true;
}

// Moves the game's view by whole pixels for the part of the offset the canvas cannot show.
void Pan(bool all)
{
	double hw = Screen_Field_W() / (2.0 * Shown), hh = Screen_Field_H() / (2.0 * Shown);
	double limx = Field_W() / 2.0 - hw, limy = Field_H() / 2.0 - hh;
	if (limx < 0) limx = 0;
	if (limy < 0) limy = 0;
	double ex = all ? OffX : OffX - fmax(-limx, fmin(limx, OffX));
	double ey = all ? OffY : OffY - fmax(-limy, fmin(limy, OffY));
	int dx = (int)lround(ex), dy = (int)lround(ey);
	if (dx != 0 || dy != 0) {
		int px = TacticalMap->TacPixelX, py = TacticalMap->TacPixelY;
		Point2D at = TacticalMap->Get_Tactical_Position();
		TacticalMap->Set_Tactical_Position(Point2D(at.X + dx, at.Y + dy));
		OffX -= TacticalMap->TacPixelX - px;
		OffY -= TacticalMap->TacPixelY - py;
	}
	// Where the map's edge stops the view, the offset gives way rather than show past the canvas.
	OffX = fmax(-limx, fmin(limx, OffX));
	OffY = fmax(-limy, fmin(limy, OffY));
	if (all) {
		if (fabs(OffX) < 1.0) OffX = 0.0;
		if (fabs(OffY) < 1.0) OffY = 0.0;
	}
}

// Hands the scrolling the screen has shown, and any it has yet to show, to the game's view.
void Hand_Scroll_To_Game(void)
{
	if (TacticalMap == NULL) return;
	Point2D at = TacticalMap->Get_Tactical_Position();
	// The game moved its view itself, so what was still to show no longer applies.
	if (at.X != HandedAt.X || at.Y != HandedAt.Y) ScrollLeftX = ScrollLeftY = 0.0;
	if (Scrolled) {
		Scrolled = false;
		OffX += ScrollLeftX;
		OffY += ScrollLeftY;
		ScrollLeftX = ScrollLeftY = ScrollRateX = ScrollRateY = 0.0;
		Pan(true);
		Point2D now = TacticalMap->Get_Tactical_Position();
		if (now.X != at.X || now.Y != at.Y) AwaitingDraw = true;
	}
}

void Reset_Levels(void)
{
	Target = Shown = Canvas = 1.0f;
	ScrollLeftX = ScrollLeftY = ScrollRateX = ScrollRateY = 0.0;
	AwaitingDraw = false;
	OffX = OffY = 0.0;
	Recentre = false;
	Pressed = -1;
}

// The zoom buttons on the right of the command bar, in screen coordinates.
SDL_Rect Button(int index)
{
	static int const WIDTHS[3] = { 20, 30, 20 };
	int x = Screen_Field_W() - 8;
	for (int i = 2; i >= index; i--) x -= WIDTHS[i] + (i < 2 ? 2 : 0);
	SDL_Rect r = { x, Screen_Field_H() + 6, WIDTHS[index], 20 };
	return r;
}

int Button_At(int sx, int sy)
{
	for (int i = 0; i < 3; i++) {
		SDL_Rect r = Button(i);
		if (sx >= r.x && sy >= r.y && sx < r.x + r.w && sy < r.y + r.h) return i;
	}
	return -1;
}

void Fill(SDL_Renderer * renderer, int x, int y, int w, int h)
{
	SDL_Rect r = { x, y, w, h };
	SDL_RenderFillRect(renderer, &r);
}

// A 3x5 pixel font, one row per three bits.
int Text_Width(char const * text, int scale)
{
	int n = (int)strlen(text);
	return n > 0 ? n * 4 * scale - scale : 0;
}

void Text(SDL_Renderer * renderer, char const * text, int x, int y, int scale)
{
	static char const CHARS[] = "0123456789/x.-+";
	static unsigned short const GLYPHS[] = {
		0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF,
		0x12A4, 0x0AA8, 0x0002, 0x01C0, 0x05D0,
	};
	for (; *text != 0; text++, x += 4 * scale) {
		char const * at = strchr(CHARS, *text);
		if (at == NULL) continue;
		unsigned bits = GLYPHS[at - CHARS];
		for (int row = 0; row < 5; row++) {
			for (int col = 0; col < 3; col++) {
				if (bits & (1u << (14 - row * 3 - col))) Fill(renderer, x + col * scale, y + row * scale, scale, scale);
			}
		}
	}
}

void Level_Label(float level, char * text, size_t size)
{
	float rounded = roundf(level);
	if (fabsf(level - rounded) < 0.01f && rounded >= 1.0f) {
		snprintf(text, size, "%dx", (int)rounded);
	} else if (level < 1.0f && fabsf(1.0f / level - roundf(1.0f / level)) < 0.02f) {
		snprintf(text, size, "1/%d", (int)roundf(1.0f / level));
	} else {
		snprintf(text, size, "%.1fx", level);
	}
}

void Draw_Buttons(SDL_Renderer * renderer, int mouse_sx, int mouse_sy)
{
	int hot = Button_At(mouse_sx, mouse_sy);
	float least = Min_Zoom();
	for (int i = 0; i < 3; i++) {
		SDL_Rect r = Button(i);
		bool enabled = i == 0 ? Target > least * 1.01f : (i == 2 ? Target < MAX_ZOOM / 1.01f : true);
		bool lit = enabled && (hot == i || Pressed == i);
		SDL_SetRenderDrawColor(renderer, Pressed == i && hot == i ? 40 : 18, Pressed == i && hot == i ? 36 : 20, 24, 255);
		SDL_RenderFillRect(renderer, &r);
		SDL_SetRenderDrawColor(renderer, lit ? 230 : 120, lit ? 200 : 120, lit ? 90 : 128, 255);
		SDL_RenderDrawRect(renderer, &r);
		Uint8 shade = enabled ? (lit ? 255 : 225) : 90;
		SDL_SetRenderDrawColor(renderer, shade, enabled ? (lit ? 225 : 210) : 90, enabled ? (lit ? 130 : 170) : 90, 255);
		char label[16];
		if (i == 0) snprintf(label, sizeof(label), "-");
		else if (i == 2) snprintf(label, sizeof(label), "+");
		else Level_Label(Target, label, sizeof(label));
		int scale = (i == 1 && Text_Width(label, 2) > r.w - 4) ? 1 : 2;
		Text(renderer, label, r.x + (r.w - Text_Width(label, scale) + 1) / 2, r.y + (r.h - 5 * scale) / 2, scale);
	}
}

Uint32 Pixel(unsigned short p)
{
	Uint32 r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
	return ((r * 255 + 15) / 31) << 16 | ((g * 255 + 31) / 63) << 8 | ((b * 255 + 15) / 31);
}

// Uploads a surface's scaled pixels as an opaque texture, or with alpha from a copy drawn on white.
SDL_Texture * Upload(SDL_Renderer * renderer, SDL_Texture * texture, int * tw, int * th, DSurface * surface, DSurface * white, int w, int h)
{
	int s = surface->HiScale > 0 ? surface->HiScale : 1;
	int pw = w * s, ph = h * s;
	if (texture == NULL || *tw < pw || *th < ph) {
		if (texture != NULL) SDL_DestroyTexture(texture);
		texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, pw, ph);
		if (texture == NULL) return NULL;
		SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
		*tw = pw;
		*th = ph;
	}
	void * texels = NULL;
	int pitch = 0;
	SDL_Rect area = { 0, 0, pw, ph };
	if (SDL_LockTexture(texture, &area, &texels, &pitch) != 0) return texture;
	for (int y = 0; y < ph; y++) {
		unsigned short const * row = (unsigned short const *)((unsigned char const *)surface->SurfacePtr + (size_t)y * surface->Pitch);
		unsigned short const * wrow = white != NULL ? (unsigned short const *)((unsigned char const *)white->SurfacePtr + (size_t)y * white->Pitch) : NULL;
		Uint32 * out = (Uint32 *)((unsigned char *)texels + (size_t)y * pitch);
		for (int x = 0; x < pw; x++) {
			Uint32 black = Pixel(row[x]);
			if (wrow == NULL) {
				out[x] = 0xFF000000u | black;
				continue;
			}
			Uint32 bright = Pixel(wrow[x]);
			int bg = (black >> 8) & 255, wg = (bright >> 8) & 255;
			int alpha = 255 - (wg - bg);
			if (alpha <= 0) {
				out[x] = 0;
			} else if (alpha >= 255) {
				out[x] = 0xFF000000u | black;
			} else {
				Uint32 r = ((black >> 16) & 255) * 255 / alpha, g = bg * 255 / alpha, b = (black & 255) * 255 / alpha;
				if (r > 255) r = 255;
				if (g > 255) g = 255;
				if (b > 255) b = 255;
				out[x] = (Uint32)alpha << 24 | r << 16 | g << 8 | b;
			}
		}
	}
	SDL_UnlockTexture(texture);
	return texture;
}

bool Fit_Surface(DSurface ** surface, int w, int h)
{
	if (*surface != NULL && ((*surface)->Get_Width() < w || (*surface)->Get_Height() < h)) {
		delete *surface;
		*surface = NULL;
	}
	if (*surface == NULL) *surface = new DSurface(w, h);
	return *surface != NULL && (*surface)->SurfacePtr != NULL;
}

// The layer's surface for this frame, cleared the first time the frame asks for it.
DSurface * Open_Layer(TextLayer & layer, int height)
{
	if (!RA2_Zoom_Active() || !Battle_View()) return NULL;
	int width = Screen_Field_W();
	if (height > Screen_Field_H()) height = Screen_Field_H();
	if (layer.Surf == NULL || layer.Width != width || layer.Height != height || layer.Surf->HiScale != RA2_HiDPI_Base_Scale) {
		delete layer.Surf;
		int scale = RA2_HiDPI_Scale;
		RA2_HiDPI_Scale = RA2_HiDPI_Base_Scale;
		layer.Surf = new DSurface(width, height);
		RA2_HiDPI_Scale = scale;
		layer.Width = width;
		layer.Height = height;
		layer.Frame = 0;
	}
	if (layer.Surf->SurfacePtr == NULL) return NULL;
	if (layer.Frame != Serial) {
		layer.Surf->Fill(LAYER_CLEAR);
		layer.Frame = Serial;
	}
	return layer.Surf;
}

void Draw_Layer(SDL_Renderer * renderer, TextLayer & layer, int sy)
{
	if (!layer.Visible || layer.Surf == NULL || !Battle_View()) return;
	int s = layer.Surf->HiScale > 0 ? layer.Surf->HiScale : 1;
	int pw = layer.Width * s, ph = layer.Height * s;
	if (renderer != layer.Owner) {
		layer.Texture = NULL;
		layer.Owner = renderer;
	}
	int tw = 0, th = 0;
	if (layer.Texture != NULL) SDL_QueryTexture(layer.Texture, NULL, NULL, &tw, &th);
	if (layer.Texture == NULL || tw != pw || th != ph) {
		if (layer.Texture != NULL) SDL_DestroyTexture(layer.Texture);
		layer.Texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, pw, ph);
		if (layer.Texture == NULL) return;
		SDL_SetTextureBlendMode(layer.Texture, SDL_BLENDMODE_BLEND);
		layer.Fresh = true;
	}
	if (layer.Fresh) {
		void * texels = NULL;
		int pitch = 0;
		if (SDL_LockTexture(layer.Texture, NULL, &texels, &pitch) != 0) return;
		for (int y = 0; y < ph; y++) {
			unsigned short const * row = (unsigned short const *)((unsigned char const *)layer.Surf->SurfacePtr + (size_t)y * layer.Surf->Pitch);
			Uint32 * out = (Uint32 *)((unsigned char *)texels + (size_t)y * pitch);
			for (int x = 0; x < pw; x++) out[x] = row[x] == LAYER_CLEAR ? 0 : 0xFF000000u | Pixel(row[x]);
		}
		SDL_UnlockTexture(layer.Texture);
		layer.Fresh = false;
	}
	SDL_Rect dst = { 0, sy, layer.Width, layer.Height };
	SDL_RenderCopy(renderer, layer.Texture, NULL, &dst);
}

void Draw_Cursor(SDL_Renderer * renderer, int mouse_sx, int mouse_sy)
{
	if (_Mouse == NULL) return;
	Rect frame;
	if (!RA2_Mouse_Draw_Frame(NULL, &frame) || frame.Width <= 0 || frame.Height <= 0) return;
	if (renderer != CursorRenderer) {
		CursorTexture = NULL;
		CursorRenderer = renderer;
		CursorImage = NULL;
	}
	static int texture_w = 0, texture_h = 0;
	static bool cursor_menu = false;
	bool menu = RA2_Menu_Pointer_Shown();
	if (CursorTexture == NULL || menu != cursor_menu || _Mouse->Image != CursorImage || _Mouse->ImageFrameIndex != CursorFrameIndex
		|| frame.Width != CursorFrame.Width || frame.Height != CursorFrame.Height) {
		if (!Fit_Surface(&CursorBlack, frame.Width, frame.Height) || !Fit_Surface(&CursorWhite, frame.Width, frame.Height)) return;
		CursorBlack->Fill(0);
		CursorWhite->Fill(0xFFFF);
		RA2_Mouse_Draw_Frame(CursorBlack, &frame);
		RA2_Mouse_Draw_Frame(CursorWhite, &frame);
		if (CursorTexture == NULL) texture_w = texture_h = 0;
		CursorTexture = Upload(renderer, CursorTexture, &texture_w, &texture_h, CursorBlack, CursorWhite, frame.Width, frame.Height);
		cursor_menu = menu;
		CursorImage = _Mouse->Image;
		CursorFrameIndex = _Mouse->ImageFrameIndex;
		CursorFrame = frame;
	}
	if (CursorTexture == NULL) return;
	int s = CursorBlack->HiScale > 0 ? CursorBlack->HiScale : 1;
	SDL_Rect src = { 0, 0, frame.Width * s, frame.Height * s };
	SDL_Rect dst = { mouse_sx + frame.X, mouse_sy + frame.Y, frame.Width, frame.Height };
	SDL_RenderCopy(renderer, CursorTexture, &src, &dst);
}

// The selection box from where the game started it to where the pointer is now, on the battlefield.
void Draw_Rubber_Band(SDL_Renderer * renderer, int mouse_sx, int mouse_sy)
{
	if (!In_Battle() || _dialog_count != 0 || TacticalMap == NULL || NormalDrawer == NULL) return;
	Point2D start = TacticalMap->RubberBandStart;
	if (start == Point2D(0, 0)) return;
	int x0, y0;
	RA2_Zoom_Canvas_To_Screen(start.X, start.Y, &x0, &y0);
	// Once the button is up the box stays where it was released while the game catches up.
	int rx, ry;
	if (RA2_Video_Left_Release(&rx, &ry)) RA2_Zoom_Canvas_To_Screen(rx, ry, &mouse_sx, &mouse_sy);
	int right = Screen_Field_W() - 1, bottom = Screen_Field_H() - 1;
	int x1 = mouse_sx < 0 ? 0 : (mouse_sx > right ? right : mouse_sx);
	int y1 = mouse_sy < 0 ? 0 : (mouse_sy > bottom ? bottom : mouse_sy);
	if (x1 < x0) { int t = x0; x0 = x1; x1 = t; }
	if (y1 < y0) { int t = y0; y0 = y1; y1 = t; }
	Uint32 color = Pixel((unsigned short)NormalDrawer->Convert_Pixel(15));
	SDL_SetRenderDrawColor(renderer, (color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF, 255);
	int w = x1 - x0 + 1, h = y1 - y0 + 1;
	SDL_Rect edges[4] = { { x0, y0, w, 1 }, { x0, y1, w, 1 }, { x0, y0, 1, h }, { x1, y0, 1, h } };
	SDL_RenderFillRects(renderer, edges, 4);
}

void Draw_Tooltip(SDL_Renderer * renderer, int mouse_sx, int mouse_sy)
{
	if (!TipVisible || TipSurface == NULL || !Battle_View()) return;
	static SDL_Renderer * owner = NULL;
	if (renderer != owner) {
		TipTexture = NULL;
		owner = renderer;
	}
	TipTexture = Upload(renderer, TipTexture, &TipTextureW, &TipTextureH, TipSurface, NULL, TipWhere.Width, TipWhere.Height);
	if (TipTexture == NULL) return;
	int cx, cy;
	RA2_Zoom_Screen_To_Canvas(mouse_sx, mouse_sy, &cx, &cy);
	int x = mouse_sx + TipWhere.X - cx;
	int y = mouse_sy + TipWhere.Y - cy;
	if (x + TipWhere.Width > Screen_Field_W()) x = Screen_Field_W() - TipWhere.Width;
	if (y + TipWhere.Height > BaseH) y = BaseH - TipWhere.Height;
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	int s = TipSurface->HiScale > 0 ? TipSurface->HiScale : 1;
	SDL_Rect src = { 0, 0, TipWhere.Width * s, TipWhere.Height * s };
	SDL_Rect dst = { x, y, TipWhere.Width, TipWhere.Height };
	SDL_RenderCopy(renderer, TipTexture, &src, &dst);
}

}

/*
** Game side.
*/

// Each pass of the main loop: steps the zoom animation, sizes the canvas and moves the view.
void RA2_Zoom_Main_Loop(void)
{
	RA2_Video_Game_Step();
	if (BaseW <= 0) return;
	Uint64 start = SDL_GetPerformanceCounter();
	if (FrameStart != 0) {
		double period = (start - FrameStart) / (double)SDL_GetPerformanceFrequency();
		if (period > 0.25) period = 0.25;
		if (period < 1.0 / 480.0) period = 1.0 / 480.0;
		FramePeriod += (period - FramePeriod) * 0.25;
	}
	FrameStart = start;
	Uint32 now = SDL_GetTicks();
	float dt = LastTick != 0 ? (now - LastTick) / 1000.0f : 0.0f;
	if (dt > 0.1f) dt = 0.1f;
	LastTick = now;

	if (SuspendDepth != 0) return;
	if (!In_Battle()) {
		if (_dialog_count == 0 && Canvas_Differs() && TacticalMap != NULL) {
			Shown = Target = 1.0f;
			Apply_Canvas(1.0f, RA2_HiDPI_Base_Scale);
		}
		if (!Canvas_Differs()) Reset_Levels();
		return;
	}
	if (_dialog_count != 0) return;

	if (Shown != Target) {
		float before = Shown;
		Shown = Target * powf(Shown / Target, expf(-dt / 0.06f));
		if (fabsf(logf(Shown / Target)) < 0.002f) Shown = Target;
		double sw = Screen_Field_W(), sh = Screen_Field_H();
		OffX += (AnchorX + 0.5 - sw / 2.0) * (1.0 / before - 1.0 / Shown);
		OffY += (AnchorY + 0.5 - sh / 2.0) * (1.0 / before - 1.0 / Shown);
		if (Shown == Target) {
			SettledAt = now;
			Recentre = true;
		}
	}

	// A zoom out needs the larger canvas at once; a finer canvas or a new scale waits until the zoom rests.
	float want = Canvas;
	int density = Density;
	if (Target < Canvas - 1e-4f) {
		want = Canvas_For(Target);
		density = Density_For(Target);
	} else if (Shown == Target && now - SettledAt > 300) {
		want = Canvas_For(Target);
		density = Density_For(Target);
	}
	if (fabsf(want - Canvas) > 1e-4f || density != Density || Want_Margin() != Margin) Apply_Canvas(want, density);

	bool all = Recentre && Shown == Target;
	if (Margin != 0 && Shown == Target) {
		Hand_Scroll_To_Game();
		Pan(all);
		Recentre = false;
	} else {
		Pan(all);
		if (all) Recentre = false;
	}
	HandedAt = TacticalMap->Get_Tactical_Position();
}

// The command bar's top on the canvas for a screen of this height.
int RA2_Zoom_Canvas_Bottom(int height)
{
	return height + CanvasShift;
}

// The bottom of the screen for this bottom of the canvas.
int RA2_Zoom_Screen_Bottom(int bottom)
{
	return bottom - CanvasShift;
}

// A menu dialog opens: the battlefield goes back to the screen's size until the last one closes.
void RA2_Zoom_Suspend(void)
{
	if (SuspendDepth++ != 0 || Changing || !In_Battle() || BaseW <= 0) return;
	ResumeLevel = Target;
	if (!Canvas_Differs()) return;
	Suspended = true;
	Anchor_At(-1, -1);
	Apply_Canvas(1.0f, RA2_HiDPI_Base_Scale);
	Shown = Target = 1.0f;
	Pan(true);
}

void RA2_Zoom_Resume(void)
{
	if (SuspendDepth == 0 || --SuspendDepth != 0) return;
	if (!Suspended) return;
	Suspended = false;
	if (!In_Battle() || Canvas_Differs()) return;
	Anchor_At(-1, -1);
	Shown = Target = fmaxf(ResumeLevel, Min_Zoom());
	Apply_Canvas(Canvas_For(Shown), Density_For(Shown));
	Pan(true);
	LastTick = SDL_GetTicks();
}

bool RA2_Zoom_Draws_Cursor(void)
{
	return RA2_Zoom_Active() || RA2_Cursor_High_Refresh();
}

// Menus show the game's own cursor, drawn by the port, on every platform.
bool RA2_Menu_Pointer_Shown(void)
{
	return _Mouse != NULL && RA2Menu_On_Screen() && (!_Mouse->Is_Captured() || _Mouse->Is_Hidden());
}

// The game leaves the selection box to the port when the port draws the cursor between frames.
bool RA2_Port_Draws_Rubber_Band(void)
{
	return RA2_Cursor_High_Refresh();
}

// A surface for a battlefield tooltip of this canvas rectangle, drawn at its top left, or NULL
// for the game to draw it on the battlefield as usual.
Surface * RA2_Zoom_Tooltip_Surface(Rect const & where)
{
	if (!RA2_Zoom_Active() || !Battle_View() || where.Width <= 0 || where.Height <= 0) return NULL;
	if (!Fit_Surface(&TipSurface, where.Width, where.Height)) return NULL;
	TipWhere = where;
	TipFrame = Serial;
	return TipSurface;
}

// Draws the message list for the top of the screen; false when the game should draw it as usual.
bool RA2_Zoom_Draw_Messages(void)
{
	if (!RA2_Zoom_Active() || !Battle_View()) return false;
	if (Session.Messages.Num_Messages() == 0 && !Session.Messages.Is_Edit()) return true;
	DSurface * own = Open_Layer(MessageLayer, MESSAGE_HEIGHT);
	if (own == NULL) return false;
	Surface * page = LogicalSurface;
	LogicalSurface = own;
	Session.Messages.Draw();
	LogicalSurface = page;
	return true;
}

// A surface for the countdowns at the battlefield's bottom right corner, or NULL for the game's own.
Surface * RA2_Zoom_Timer_Surface(int * width, int * height)
{
	DSurface * own = Open_Layer(TimerLayer, TIMER_HEIGHT);
	if (own == NULL) return NULL;
	*width = TimerLayer.Width;
	*height = TimerLayer.Height;
	return own;
}

/*
** Presentation side.
*/

bool RA2_Zoom_Active(void)
{
	if (BaseW <= 0) return false;
	if (Canvas_Differs()) return true;
	return Shown != 1.0f && Battle_View();
}

int RA2_Zoom_Screen_Width(void)
{
	return BaseW;
}

int RA2_Zoom_Screen_Height(void)
{
	return BaseH;
}

int RA2_Zoom_Regions(RA2_Zoom_Region * regions, int max)
{
	if (max < 3) return 0;
	if (!Battle_View()) {
		int ox, oy;
		Dialog_Origin(&ox, &oy);
		RA2_Zoom_Region r = { 0, 0, (float)BaseW, (float)BaseH, (float)ox, (float)oy, (float)BaseW, (float)BaseH, false };
		regions[0] = r;
		return 1;
	}
	float sw = (float)Screen_Field_W(), sh = (float)Screen_Field_H();
	float fw = (float)Field_W(), fh = (float)Field_H();
	int count = 0;

	// The battlefield, clipped to what the canvas has.
	float vw = sw / Shown, vh = sh / Shown;
	float x0 = (float)(fw / 2.0 + OffX - vw / 2.0), y0 = (float)(fh / 2.0 + OffY - vh / 2.0);
	float x1 = x0 + vw, y1 = y0 + vh;
	float cx0 = fmaxf(x0, 0.0f), cy0 = fmaxf(y0, 0.0f), cx1 = fminf(x1, fw), cy1 = fminf(y1, fh);
	if (cx1 > cx0 && cy1 > cy0) {
		RA2_Zoom_Region r = { (cx0 - x0) * Shown, (cy0 - y0) * Shown, (cx1 - cx0) * Shown, (cy1 - cy0) * Shown,
			cx0, cy0, cx1 - cx0, cy1 - cy0, true };
		regions[count++] = r;
	}
	RA2_Zoom_Region side = { sw, 0, (float)SIDEBAR_WIDTH, (float)BaseH, fw, 0, (float)SIDEBAR_WIDTH, (float)BaseH, false };
	regions[count++] = side;
	RA2_Zoom_Region bar = { 0, sh, sw, (float)BAR_HEIGHT, 0, fh, sw, (float)BAR_HEIGHT, false };
	regions[count++] = bar;
	return count;
}

void RA2_Zoom_Screen_To_Canvas(int sx, int sy, int * cx, int * cy)
{
	*cx = sx;
	*cy = sy;
	if (!RA2_Zoom_Active()) return;
	int cw = Canvas_W(), ch = Canvas_H();
	if (!Battle_View()) {
		int ox, oy;
		Dialog_Origin(&ox, &oy);
		*cx = sx + ox;
		*cy = sy + oy;
		return;
	}
	int sw = Screen_Field_W(), sh = Screen_Field_H();
	int fw = Field_W(), fh = Field_H();
	// The screen's edges are the canvas's, so the game scrolls the map, toward where along them.
	if (sx <= 0 || sy <= 0 || sx >= BaseW - 1 || sy >= BaseH - 1) {
		*cx = sx <= 0 ? 0 : (sx >= BaseW - 1 ? cw - 1 : (int)((int64_t)sx * (cw - 1) / (BaseW - 1)));
		*cy = sy <= 0 ? 0 : (sy >= BaseH - 1 ? ch - 1 : (int)((int64_t)sy * (ch - 1) / (BaseH - 1)));
		return;
	}
	if (sx >= sw) {
		*cx = fw + (sx - sw);
		*cy = sy;
	} else if (sy >= sh) {
		*cx = sx;
		*cy = fh + (sy - sh);
	} else {
		double x = fw / 2.0 + OffX + (sx + 0.5 - sw / 2.0) / Shown;
		double y = fh / 2.0 + OffY + (sy + 0.5 - sh / 2.0) / Shown;
		int ix = (int)floor(x), iy = (int)floor(y);
		*cx = ix < 0 ? 0 : (ix >= fw ? fw - 1 : ix);
		*cy = iy < 0 ? 0 : (iy >= fh ? fh - 1 : iy);
	}
}

bool RA2_Zoom_In_Field(int sx, int sy)
{
	return Battle_View() && sx >= 0 && sy >= 0 && sx < Screen_Field_W() && sy < Screen_Field_H();
}

void RA2_Zoom_Field_Point(int sx, int sy, int * cx, int * cy)
{
	int sw = Screen_Field_W(), sh = Screen_Field_H();
	sx = sx < 0 ? 0 : (sx >= sw ? sw - 1 : sx);
	sy = sy < 0 ? 0 : (sy >= sh ? sh - 1 : sy);
	if (!RA2_Zoom_Active()) {
		*cx = sx;
		*cy = sy;
		return;
	}
	int fw = Field_W(), fh = Field_H();
	int ix = (int)floor(fw / 2.0 + OffX + (sx + 0.5 - sw / 2.0) / Shown);
	int iy = (int)floor(fh / 2.0 + OffY + (sy + 0.5 - sh / 2.0) / Shown);
	*cx = ix < 0 ? 0 : (ix >= fw ? fw - 1 : ix);
	*cy = iy < 0 ? 0 : (iy >= fh ? fh - 1 : iy);
}

void RA2_Zoom_Canvas_To_Screen(int cx, int cy, int * sx, int * sy)
{
	*sx = cx;
	*sy = cy;
	if (!RA2_Zoom_Active()) return;
	if (!Battle_View()) {
		int ox, oy;
		Dialog_Origin(&ox, &oy);
		*sx = cx - ox;
		*sy = cy - oy;
		return;
	}
	int sw = Screen_Field_W(), sh = Screen_Field_H();
	int fw = Field_W(), fh = Field_H();
	if (cx >= fw) {
		*sx = sw + (cx - fw);
		*sy = cy;
	} else if (cy >= fh) {
		*sx = cx < sw ? cx : sw - 1;
		*sy = sh + (cy - fh);
	} else {
		*sx = (int)floor(sw / 2.0 + (cx + 0.5 - fw / 2.0 - OffX) * Shown);
		*sy = (int)floor(sh / 2.0 + (cy + 0.5 - fh / 2.0 - OffY) * Shown);
		if (*sx >= sw) *sx = sw - 1;
		if (*sy >= sh) *sy = sh - 1;
	}
	if (*sx < 0) *sx = 0;
	if (*sy < 0) *sy = 0;
	if (*sx >= BaseW) *sx = BaseW - 1;
	if (*sy >= BaseH) *sy = BaseH - 1;
}

int RA2_Zoom_Command_Bar_Shift(void)
{
	if (!RA2_Zoom_Active() || !Battle_View()) return 0;
	return Field_H() - Screen_Field_H();
}

bool RA2_Zoom_Wheel(float steps, int sx, int sy)
{
	if (!Battle_View()) return false;
	Anchor_At(sx, sy);
	// Scrolling down zooms in, scrolling up zooms out, by a quarter octave a step times the factor.
	Set_Target(Target * powf(2.0f, -steps * 0.25f * RA2_Wheel_Zoom_Factor));
	return true;
}

// Whole pixels of a drag not yet handed to the view, in canvas pixels.
static double DragLeftX = 0.0, DragLeftY = 0.0;

bool RA2_Zoom_Drag(float dx, float dy)
{
	if (!Battle_View()) return false;
	DragLeftX -= dx / Shown;
	DragLeftY -= dy / Shown;
	double wx = trunc(DragLeftX), wy = trunc(DragLeftY);
	DragLeftX -= wx;
	DragLeftY -= wy;
	if (wx != 0.0 || wy != 0.0) {
		OffX += wx;
		OffY += wy;
		Pan(false);
	}
	return true;
}

bool RA2_Zoom_Pinch(float ratio, int sx, int sy)
{
	if (!Battle_View() || !(ratio > 0.0f)) return false;
	Anchor_At(sx, sy);
	Set_Target(Target * ratio);
	return true;
}

bool RA2_Zoom_Click(int sx, int sy, bool down)
{
	if (down) {
		Pressed = Battle_View() ? Button_At(sx, sy) : -1;
		return Pressed >= 0;
	}
	if (Pressed < 0) return false;
	int was = Pressed;
	Pressed = -1;
	if (Battle_View() && Button_At(sx, sy) == was) {
		if (was == 0) Step(-1);
		else if (was == 2) Step(1);
		else {
			Anchor_At(-1, -1);
			Set_Target(1.0f);
		}
	}
	return true;
}

void RA2_Zoom_Command(char const * text)
{
	if (!Battle_View()) {
		fprintf(stderr, "[zoom] not in a battle\n");
		return;
	}
	float steps = 0;
	int x = -1, y = -1;
	if (strcmp(text, "in") == 0) Step(1);
	else if (strcmp(text, "out") == 0) Step(-1);
	else if (strcmp(text, "reset") == 0) { Anchor_At(-1, -1); Set_Target(1.0f); }
	else if (sscanf(text, "wheel %f %d %d", &steps, &x, &y) >= 1) RA2_Zoom_Wheel(steps, x, y);
	else { Anchor_At(-1, -1); Set_Target((float)atof(text)); }
}

void RA2_Zoom_Draw_Overlay(SDL_Renderer * renderer, int mouse_sx, int mouse_sy)
{
	bool menu_pointer = RA2_Menu_Pointer_Shown();
	if (BaseW <= 0) {
		if (menu_pointer) Draw_Cursor(renderer, mouse_sx, mouse_sy);
		return;
	}
	SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
	if (RA2_Zoom_Active()) {
		Draw_Layer(renderer, MessageLayer, 0);
		Draw_Layer(renderer, TimerLayer, Screen_Field_H() - TimerLayer.Height);
		Draw_Tooltip(renderer, mouse_sx, mouse_sy);
	}
	if (Battle_View()) Draw_Buttons(renderer, mouse_sx, mouse_sy);
	if (RA2_Port_Draws_Rubber_Band()) Draw_Rubber_Band(renderer, mouse_sx, mouse_sy);
	if (menu_pointer || RA2_Zoom_Draws_Cursor()) Draw_Cursor(renderer, mouse_sx, mouse_sy);
}

void RA2_Zoom_Primary(int width, int height)
{
	if (Changing || width <= 0 || height <= 0) return;
	bool shifted = CanvasShift != 0;
	BaseW = width;
	BaseH = height;
	CanvasShift = 0;
	Density = RA2_HiDPI_Scale;
	Margin = 0;
	Suspended = false;
	Reset_Levels();
	if (shifted && FUN_0072F430()) {
		Relayout_Sidebar_Art(Options.ScreenWidth, Options.ScreenHeight);
		if (DAT_00B0FC58 != NULL) DAT_00B0CC24 = DAT_00B0FC58->Y;
	}
}

bool RA2_Zoom_Changing_Mode(void)
{
	return Changing;
}

// Whether the zoomed view can still move by (dx, dy) toward the map's edge once the game's view stops.
bool RA2_Zoom_Scroll_Room(int dx, int dy)
{
	if (Changing || !Battle_View() || Shown != Target || TacticalMap == NULL) return false;
	double limx = fmax(0.0, Field_W() / 2.0 - Screen_Field_W() / (2.0 * Shown));
	double limy = fmax(0.0, Field_H() / 2.0 - Screen_Field_H() / (2.0 * Shown));
	if (Margin == 0 && limx < 0.5 && limy < 0.5) return false;
	if (Debug_Map) return true;
	Point2D lo(-0x3FFFFFFF, -0x3FFFFFFF), hi(0x3FFFFFFF, 0x3FFFFFFF);
	TacticalMap->Clamp_To_Tactical_Rect(lo);
	TacticalMap->Clamp_To_Tactical_Rect(hi);
	Point2D at = TacticalMap->Get_Tactical_Position();
	double x = at.X + OffX + ScrollLeftX, y = at.Y + OffY + ScrollLeftY;
	if (dx > 0 && x < hi.X + limx - 0.5) return true;
	if (dx < 0 && x > lo.X - limx + 0.5) return true;
	if (dy > 0 && y < hi.Y + limy - 0.5) return true;
	if (dy < 0 && y > lo.Y - limy + 0.5) return true;
	return false;
}

bool RA2_Zoom_Scroll(int dx, int dy)
{
	if (Changing || !Battle_View() || Shown != Target || TacticalMap == NULL) return false;
	// The screen's view may reach the map's edges, a margin past where the canvas's view stops.
	double limx = fmax(0.0, Field_W() / 2.0 - Screen_Field_W() / (2.0 * Shown));
	double limy = fmax(0.0, Field_H() / 2.0 - Screen_Field_H() / (2.0 * Shown));
	if (Margin == 0 && limx < 0.5 && limy < 0.5) return false;
	Point2D lo(-0x3FFFFFFF, -0x3FFFFFFF), hi(0x3FFFFFFF, 0x3FFFFFFF);
	TacticalMap->Clamp_To_Tactical_Rect(lo);
	TacticalMap->Clamp_To_Tactical_Rect(hi);
	if (Margin == 0) {
		// Zoomed in, the scroll moves the view within the canvas; Pan moves the game's view once it
		// reaches the canvas's edge, and the map's edge stops it.
		Point2D at = TacticalMap->Get_Tactical_Position();
		double bx = at.X + OffX, by = at.Y + OffY;
		double x = bx + dx, y = by + dy;
		if (!Debug_Map) {
			x = fmax(lo.X - limx, fmin(hi.X + limx, x));
			y = fmax(lo.Y - limy, fmin(hi.Y + limy, y));
		}
		OffX += x - bx;
		OffY += y - by;
		Pan(false);
		return true;
	}
	// Scrolling that starts from rest is shown from now, not from the last present.
	if (fabs(ScrollLeftX) < 0.01 && fabs(ScrollLeftY) < 0.01) ScrollTick = SDL_GetPerformanceCounter();
	Point2D at = TacticalMap->Get_Tactical_Position();
	double bx = at.X + OffX + ScrollLeftX, by = at.Y + OffY + ScrollLeftY;
	double x = floor(bx + dx + 0.5), y = floor(by + dy + 0.5);
	if (!Debug_Map) {
		x = fmax(lo.X - limx, fmin(hi.X + limx, x));
		y = fmax(lo.Y - limy, fmin(hi.Y + limy, y));
	}
	ScrollLeftX += x - bx;
	ScrollLeftY += y - by;
	ScrollRateX = ScrollLeftX / FramePeriod;
	ScrollRateY = ScrollLeftY / FramePeriod;
	Scrolled = true;
	return true;
}

void RA2_Zoom_Step_Scroll(void)
{
	Uint64 now = SDL_GetPerformanceCounter();
	double dt = ScrollTick != 0 ? (now - ScrollTick) / (double)SDL_GetPerformanceFrequency() : 0.0;
	ScrollTick = now;
	if (AwaitingDraw || Margin == 0 || !Battle_View()) return;
	if (dt > 0.1) dt = 0.1;
	double limx = fmax(0.0, Field_W() / 2.0 - Screen_Field_W() / (2.0 * Shown));
	double limy = fmax(0.0, Field_H() / 2.0 - Screen_Field_H() / (2.0 * Shown));
	double sx = ScrollRateX * dt, sy = ScrollRateY * dt;
	if (fabs(sx) > fabs(ScrollLeftX)) sx = ScrollLeftX;
	if (fabs(sy) > fabs(ScrollLeftY)) sy = ScrollLeftY;
	sx = fmax(-limx, fmin(limx, OffX + sx)) - OffX;
	sy = fmax(-limy, fmin(limy, OffY + sy)) - OffY;
	OffX += sx;
	OffY += sy;
	ScrollLeftX -= sx;
	ScrollLeftY -= sy;
}

bool RA2_Zoom_Scrolling(void)
{
	return !AwaitingDraw && Margin != 0 && (fabs(ScrollLeftX) > 0.01 || fabs(ScrollLeftY) > 0.01);
}

bool RA2_Zoom_Awaiting_Draw(void)
{
	return AwaitingDraw;
}

void RA2_Zoom_Frame_Drawn(void)
{
	AwaitingDraw = false;
	TipVisible = TipFrame == Serial;
	MessageLayer.Visible = MessageLayer.Fresh = MessageLayer.Frame == Serial;
	TimerLayer.Visible = TimerLayer.Fresh = TimerLayer.Frame == Serial;
	Serial++;
}
