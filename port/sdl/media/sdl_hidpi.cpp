// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

// High-DPI drawing: scaled surfaces keep N x N pixels per game pixel; code that locks one
// draws on a game-sized proxy whose changed pixels are written back as N x N blocks.

#include "always.h"
#include "sdl_hidpi.h"

#include "abuffer.h"
#include "blitter.h"
#include "blitblit.h"
#include "bsurface.h"
#include "convert.h"
#include "dsurface.h"
#include "isotype.h"
#include "msanim.h"
#include "zbuffer.h"
#include "_zbuffer.h"

#include <math.h>
#include <SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <dispatch/dispatch.h>
#include <atomic>
#include <string>
#include <mutex>
#include <unordered_map>
#include <vector>

void RA2_Video_Mark_Dirty(void);

int RA2_HiDPI_Scale = 1;
int RA2_HiDPI_Base_Scale = 1;
float RA2_Window_Scale = 1.0f;
float RA2_Wheel_Zoom_Factor = 1.0f;
bool RA2_Native_Fullscreen = false;
int RA2_Fullscreen_Scaling = RA2_FULLSCREEN_FIT;
static bool ScaleFromCommandLine = false;
static bool WindowScaleFromCommandLine = false;
static bool NativeFromCommandLine = false;
static bool ScalingFromCommandLine = false;
static bool WheelFromCommandLine = false;
static bool LaunchWindowed = false;

static int Clamp_Scale(int scale)
{
	return(scale < 1 ? 1 : (scale > 4 ? 4 : scale));
}

static float Clamp_Window_Scale(float scale)
{
	return(scale < 0.5f ? 0.5f : (scale > 4.0f ? 4.0f : scale));
}

static float Clamp_Wheel_Factor(float factor)
{
	return(!(factor >= 0.01f) ? 0.01f : (factor > 100.0f ? 100.0f : factor));
}

static bool Parse_Yes(char const * value)
{
	return(strcasecmp(value, "yes") == 0 || strcasecmp(value, "true") == 0 || strcmp(value, "1") == 0);
}

static int Parse_Scaling(char const * value, int fallback)
{
	if (strncasecmp(value, "pixel", 5) == 0) return(RA2_FULLSCREEN_PIXEL);
	if (strncasecmp(value, "fit", 3) == 0) return(RA2_FULLSCREEN_FIT);
	return(fallback);
}

// The game resolution given by --resolution=WxH, or 0 to keep the one in RA2MD.INI.
static int Resolution_Width = 0, Resolution_Height = 0;
// What RA2MD.INI held when the command line replaced it, so saving keeps the file's value.
static int File_Width = 0, File_Height = 0;

void RA2_Resolution_Override(int * width, int * height)
{
	if (Resolution_Width <= 0 || Resolution_Height <= 0) return;
	File_Width = *width;
	File_Height = *height;
	*width = Resolution_Width;
	*height = Resolution_Height;
}

void RA2_Resolution_To_Save(int * width, int * height)
{
	if (Resolution_Width <= 0 || *width != Resolution_Width || *height != Resolution_Height) return;
	*width = File_Width;
	*height = File_Height;
}

bool RA2_HiDPI_Argument(char const * arg)
{
	static char const prefix[] = "--high_dpi_scale=";
	static char const resolution[] = "--resolution=";
	if (strncmp(arg, resolution, sizeof(resolution) - 1) == 0) {
		int w = 0, h = 0;
		if (sscanf(arg + sizeof(resolution) - 1, "%dx%d", &w, &h) == 2 && w >= 640 && h >= 400) {
			Resolution_Width = w;
			Resolution_Height = h;
			fprintf(stderr, "[video] game resolution %dx%d\n", w, h);
		} else {
			fprintf(stderr, "[video] --resolution wants WIDTHxHEIGHT, at least 640x400\n");
		}
		return true;
	}
	static char const window[] = "--window_scale=";
	static char const scaling[] = "--fullscreen_scaling=";
	static char const wheel[] = "--wheel_zoom_factor=";
	static char const wheel_short[] = "--wheelzoomfactor=";
	if (strncmp(arg, wheel, sizeof(wheel) - 1) == 0 || strncmp(arg, wheel_short, sizeof(wheel_short) - 1) == 0) {
		RA2_Wheel_Zoom_Factor = Clamp_Wheel_Factor((float)atof(strchr(arg, '=') + 1));
		WheelFromCommandLine = true;
		return true;
	}
	if (strcasecmp(arg, "-win") == 0) {
		LaunchWindowed = true;
		return false;
	}
	if (strcmp(arg, "--native_fullscreen") == 0 || strncmp(arg, "--native_fullscreen=", 20) == 0) {
		RA2_Native_Fullscreen = arg[19] == 0 || Parse_Yes(arg + 20);
		NativeFromCommandLine = true;
		return true;
	}
	if (strncmp(arg, scaling, sizeof(scaling) - 1) == 0) {
		RA2_Fullscreen_Scaling = Parse_Scaling(arg + sizeof(scaling) - 1, RA2_FULLSCREEN_FIT);
		ScalingFromCommandLine = true;
		return true;
	}
	if (strncmp(arg, prefix, sizeof(prefix) - 1) == 0) {
		RA2_HiDPI_Scale = Clamp_Scale(atoi(arg + sizeof(prefix) - 1));
		ScaleFromCommandLine = true;
		return true;
	}
	if (strncmp(arg, window, sizeof(window) - 1) == 0) {
		RA2_Window_Scale = Clamp_Window_Scale((float)atof(arg + sizeof(window) - 1));
		WindowScaleFromCommandLine = true;
		return true;
	}
	return false;
}

// Physical pixels per point on the main display, read from a hidden window's renderer.
static float Display_Density(void)
{
	SDL_Window * probe = SDL_CreateWindow("", 0, 0, 100, 100, SDL_WINDOW_HIDDEN | SDL_WINDOW_ALLOW_HIGHDPI);
	if (probe == NULL) return 1.0f;
	float density = 1.0f;
	SDL_Renderer * renderer = SDL_CreateRenderer(probe, -1, SDL_RENDERER_ACCELERATED);
	if (renderer != NULL) {
		int w = 0, h = 0;
		if (SDL_GetRendererOutputSize(renderer, &w, &h) == 0 && w > 0) density = w / 100.0f;
		SDL_DestroyRenderer(renderer);
	}
	SDL_DestroyWindow(probe);
	return density;
}

bool RA2_Native_Mode(SDL_DisplayMode * mode)
{
	int count = SDL_GetNumDisplayModes(0);
	bool found = false;
	for (int i = 0; i < count; i++) {
		SDL_DisplayMode m;
		if (SDL_GetDisplayMode(0, i, &m) != 0) continue;
		int64_t area = (int64_t)m.w * m.h, best = found ? (int64_t)mode->w * mode->h : -1;
		if (!found || area > best || (area == best && m.refresh_rate > mode->refresh_rate)) {
			*mode = m;
			found = true;
		}
	}
	return(found);
}

// Pixels the fullscreen game is shown on: the native mode's, or the desktop's times its density.
static void Fullscreen_Pixels(int * width, int * height)
{
	SDL_DisplayMode mode;
	if (RA2_Native_Fullscreen && RA2_Native_Mode(&mode)) {
		*width = mode.w;
		*height = mode.h;
		return;
	}
	SDL_Rect bounds = { 0, 0, 800, 600 };
	SDL_GetDisplayBounds(0, &bounds);
	float density = Display_Density();
	*width = (int)(bounds.w * density);
	*height = (int)(bounds.h * density);
}

// The largest window scale whose window, title bar included, fits the display's usable area.
static double Window_Fit(int screen_width, int screen_height, double zoom)
{
	SDL_Rect usable;
	if (SDL_GetDisplayUsableBounds(0, &usable) == 0 && screen_width > 0 && screen_height > 0) {
		if ((double)usable.w / screen_width < zoom) zoom = (double)usable.w / screen_width;
		if ((double)(usable.h - 32) / screen_height < zoom) zoom = (double)(usable.h - 32) / screen_height;
	}
	return(zoom);
}

// Reads HighDpiScale and WindowScale from [Video] in RA2MD.INI unless the command line gave them;
// a missing scale follows the window's physical pixels, and a missing window scale the scale's.
void RA2_HiDPI_Configure(void)
{
	bool scale_given = ScaleFromCommandLine;
	bool window_given = WindowScaleFromCommandLine;
	int screen_width = 800, screen_height = 600;
	FILE * file = fopen("RA2MD.INI", "r");
	if (file == NULL) file = fopen("ra2md.ini", "r");
	if (file != NULL) {
		char line[256];
		bool video = false;
		while (fgets(line, sizeof(line), file) != NULL) {
			char * text = line;
			while (*text == ' ' || *text == '\t') text++;
			char * value = strchr(text, '=');
			if (*text == '[') {
				video = strncasecmp(text, "[Video]", 7) == 0;
			} else if (video && value != NULL && strncasecmp(text, "HighDpiScale", 12) == 0) {
				if (!ScaleFromCommandLine) RA2_HiDPI_Scale = Clamp_Scale(atoi(value + 1));
				scale_given = true;
			} else if (video && value != NULL && strncasecmp(text, "WheelZoomFactor", 15) == 0) {
				if (!WheelFromCommandLine) RA2_Wheel_Zoom_Factor = Clamp_Wheel_Factor((float)atof(value + 1));
			} else if (video && value != NULL && strncasecmp(text, "WindowScale", 11) == 0) {
				if (!WindowScaleFromCommandLine) RA2_Window_Scale = Clamp_Window_Scale((float)atof(value + 1));
				window_given = true;
			} else if (video && value != NULL && strncasecmp(text, "NativeFullscreen", 16) == 0) {
				char * v = value + 1;
				v[strcspn(v, "\r\n \t")] = 0;
				if (!NativeFromCommandLine) RA2_Native_Fullscreen = Parse_Yes(v);
			} else if (video && value != NULL && strncasecmp(text, "FullscreenScaling", 17) == 0) {
				if (!ScalingFromCommandLine) RA2_Fullscreen_Scaling = Parse_Scaling(value + 1, RA2_FULLSCREEN_FIT);
			} else if (video && value != NULL && strncasecmp(text, "ScreenWidth", 11) == 0) {
				screen_width = atoi(value + 1);
			} else if (video && value != NULL && strncasecmp(text, "ScreenHeight", 12) == 0) {
				screen_height = atoi(value + 1);
			}
		}
		fclose(file);
	}
	RA2_Resolution_Override(&screen_width, &screen_height);
	if (!scale_given && !LaunchWindowed && screen_width > 0 && screen_height > 0) {
		int pw, ph;
		Fullscreen_Pixels(&pw, &ph);
		double fit = MIN((double)pw / screen_width, (double)ph / screen_height);
		int pick = RA2_Fullscreen_Scaling == RA2_FULLSCREEN_PIXEL ? (int)floor(fit + 0.001) : (int)ceil(fit - 0.05);
		RA2_HiDPI_Scale = Clamp_Scale(pick);
		fprintf(stderr, "[hidpi] fullscreen on %dx%d pixels picks %dx\n", pw, ph, RA2_HiDPI_Scale);
	} else if (!scale_given) {
		double zoom = Window_Fit(screen_width, screen_height, RA2_Window_Scale);
		float density = Display_Density();
		RA2_HiDPI_Scale = Clamp_Scale((int)ceil(zoom * density - 0.05));
		fprintf(stderr, "[hidpi] %.2fx zoom on a %gx display picks %dx\n", zoom, density, RA2_HiDPI_Scale);
	} else if (LaunchWindowed && !window_given) {
		float density = Display_Density();
		double want = MAX(1.0, RA2_HiDPI_Scale / (double)density);
		double zoom = MAX(1.0, Window_Fit(screen_width, screen_height, want));
		RA2_Window_Scale = Clamp_Window_Scale((float)(floor(zoom * 100.0 + 0.001) / 100.0));
		fprintf(stderr, "[hidpi] %dx on a %gx display sizes the window %gx\n", RA2_HiDPI_Scale, density, RA2_Window_Scale);
	}
	RA2_HiDPI_Base_Scale = RA2_HiDPI_Scale;
	if (RA2_HiDPI_Scale > 1) fprintf(stderr, "[hidpi] drawing at %dx\n", RA2_HiDPI_Scale);
	if (RA2_Wheel_Zoom_Factor != 1.0f) fprintf(stderr, "[zoom] each wheel step zooms %gx as far as usual\n", RA2_Wheel_Zoom_Factor);
	if (RA2_Window_Scale != 1.0f && LaunchWindowed) fprintf(stderr, "[hidpi] window at %gx the game size\n", RA2_Window_Scale);
	if (!LaunchWindowed) {
		fprintf(stderr, "[video] fullscreen%s, %s\n", RA2_Native_Fullscreen ? " in the display's native mode" : "",
			RA2_Fullscreen_Scaling == RA2_FULLSCREEN_PIXEL ? "pixel to pixel in the centre" : "scaled to fit");
	}
}

/*
** Scaled surfaces and their game-sized proxy.
*/
static inline DSurface & Scaled(Surface & surface) { return(static_cast<DSurface &>(surface)); }
static inline DSurface const & Scaled(Surface const & surface) { return(static_cast<DSurface const &>(surface)); }

static inline unsigned short * Row(DSurface const & surface, int y)
{
	return((unsigned short *)((char *)surface.SurfacePtr + (size_t)y * surface.Pitch));
}

static Rect Union_Rect(Rect const & a, Rect const & b)
{
	if (!a.Is_Valid()) return(b);
	if (!b.Is_Valid()) return(a);
	int x0 = MIN(a.X, b.X);
	int y0 = MIN(a.Y, b.Y);
	int x1 = MAX(a.X + a.Width, b.X + b.Width);
	int y1 = MAX(a.Y + a.Height, b.Y + b.Height);
	return(Rect(x0, y0, x1 - x0, y1 - y0));
}

static void Sync_Proxy(DSurface & surface, Rect const & area);

// Each block of a scaled surface has a number for its content: blocks with the same number hold
// the same pixels, so a copy between them has nothing to do.
int const BLOCK_W = 64;
int const BLOCK_H = 32;

static unsigned __int64 New_Content(void)
{
	static std::atomic<unsigned __int64> next(1);
	return(next.fetch_add(1, std::memory_order_relaxed));
}

static inline int Blocks_Across(DSurface const & surface) { return((surface.Get_Width() + BLOCK_W - 1) / BLOCK_W); }
static inline int Blocks_Down(DSurface const & surface) { return((surface.Get_Height() + BLOCK_H - 1) / BLOCK_H); }
static inline unsigned __int64 * Content(DSurface const & surface) { return(surface.BlockIDs); }
static inline unsigned __int64 * Proxy_Content(DSurface const & surface) { return(surface.BlockIDs + (size_t)Blocks_Across(surface) * Blocks_Down(surface)); }

// The blocks of `area`, which lies within the surface, get new numbers. With `proxy_too` the
// proxy was given the same change, so where it was current it stays so.
static void New_Contents(DSurface & surface, Rect const & area, bool proxy_too)
{
	if (surface.BlockIDs == NULL) return;
	int across = Blocks_Across(surface);
	unsigned __int64 * content = Content(surface);
	unsigned __int64 * proxy = Proxy_Content(surface);
	for (int by = area.Y / BLOCK_H; by <= (area.Y + area.Height - 1) / BLOCK_H; by++) {
		for (int bx = area.X / BLOCK_W; bx <= (area.X + area.Width - 1) / BLOCK_W; bx++) {
			int i = by * across + bx;
			unsigned __int64 number = New_Content();
			if (proxy_too && proxy[i] == content[i]) proxy[i] = number;
			content[i] = number;
		}
	}
}

// Before drawing straight to the scaled pixels of a locked surface, writes what the locking
// code has changed so far, so that the drawing lands on top of it.
static void Before_Write(DSurface & surface)
{
	if (surface.Is_Locked() && surface.ProxyLent) {
		RA2_HiDPI_Close_Proxy(&surface);
		surface.ProxyLent = false;
	}
}

// Records game pixels written straight to the scaled pixels; the proxy catches up when a Lock()
// next hands it out.
static void Touched(DSurface & surface, Rect const & rect)
{
	Rect area = Intersect(rect, surface.Get_Rect());
	if (!area.Is_Valid()) return;
	New_Contents(surface, area, false);
	if (surface.Is_Primary()) RA2_Video_Mark_Dirty();
}

// Zeroed, page-aligned and a whole number of pages, so the GPU can read a primary in place.
static void * Surface_Alloc(size_t bytes)
{
	size_t page = (size_t)getpagesize();
	size_t size = (bytes + page - 1) / page * page;
	void * pixels = NULL;
	if (posix_memalign(&pixels, page, size) != 0) return(NULL);
	memset(pixels, 0, size);
	return(pixels);
}

void RA2_HiDPI_Allocate(DSurface * surface)
{
	int width = surface->Get_Width();
	int height = surface->Get_Height();
	int scale = RA2_HiDPI_Scale;
	surface->HiScale = scale;
	surface->ProxyLent = false;
	surface->ProxyLentArea = Rect(0, 0, 0, 0);
	surface->ProxyLentEver = Rect(0, 0, 0, 0);
	surface->ProxyHint = Rect(0, 0, 0, 0);
	surface->ProxyUnused = false;
	if (scale > 1) {
		surface->Pitch = width * scale * 2;
		surface->SurfacePtr = Surface_Alloc((size_t)height * scale * surface->Pitch);
		surface->ProxyPtr = calloc((size_t)height, (size_t)width * 2);
		surface->MirrorPtr = calloc((size_t)height, (size_t)width * 2);
		surface->BlockIDs = (unsigned __int64 *)calloc((size_t)Blocks_Across(*surface) * Blocks_Down(*surface) * 2, sizeof(unsigned __int64));
	} else {
		surface->Pitch = width * 2;
		surface->SurfacePtr = Surface_Alloc((size_t)height * surface->Pitch);
	}
}

struct Sync_Job {
	DSurface * Surface;
	Rect const * Areas;
	int Count, Bands;
};

static void Sync_Band(void * context, size_t band)
{
	Sync_Job const * job = (Sync_Job const *)context;
	DSurface & surface = *job->Surface;
	int scale = surface.HiScale;
	int width = surface.Get_Width();
	int first = (int)((size_t)job->Count * band / job->Bands);
	int last = (int)((size_t)job->Count * (band + 1) / job->Bands);
	for (int i = first; i < last; i++) {
		Rect const & area = job->Areas[i];
		for (int y = area.Y; y < area.Y + area.Height; y++) {
			unsigned short const * source = Row(surface, y * scale) + area.X * scale;
			unsigned short * proxy = (unsigned short *)surface.ProxyPtr + (size_t)y * width + area.X;
			unsigned short * mirror = (unsigned short *)surface.MirrorPtr + (size_t)y * width + area.X;
			for (int x = 0; x < area.Width; x++) {
				proxy[x] = mirror[x] = source[x * scale];
			}
		}
	}
}

// Brings the proxy and its mirror up to date in the blocks `area` reaches, on all cores when
// there are many.
static void Sync_Proxy(DSurface & surface, Rect const & area)
{
	if (!area.Is_Valid()) return;
	static thread_local std::vector<Rect> stale;
	stale.clear();
	int across = Blocks_Across(surface);
	unsigned __int64 const * content = Content(surface);
	unsigned __int64 * proxy = Proxy_Content(surface);
	size_t pixels = 0;
	for (int by = area.Y / BLOCK_H; by <= (area.Y + area.Height - 1) / BLOCK_H; by++) {
		int height = MIN(BLOCK_H, surface.Get_Height() - by * BLOCK_H);
		for (int bx = area.X / BLOCK_W; bx <= (area.X + area.Width - 1) / BLOCK_W; bx++) {
			int i = by * across + bx;
			if (proxy[i] == content[i]) continue;
			proxy[i] = content[i];
			int width = MIN(BLOCK_W, surface.Get_Width() - bx * BLOCK_W);
			pixels += (size_t)width * height;
			if (!stale.empty() && stale.back().Y == by * BLOCK_H && stale.back().X + stale.back().Width == bx * BLOCK_W) stale.back().Width += width;
			else stale.push_back(Rect(bx * BLOCK_W, by * BLOCK_H, width, height));
		}
	}
	if (stale.empty()) return;
	Sync_Job job = { &surface, &stale[0], (int)stale.size(), pixels >= 65536 ? 8 : 1 };
	if (job.Bands > 1) {
		dispatch_apply_f(job.Bands, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), &job, Sync_Band);
	} else {
		Sync_Band(&job, 0);
	}
}

// The area the proxy about to be handed out may be written in: the promised bound, or all of it.
static void Lend_Area(DSurface & surface)
{
	Rect area = surface.ProxyHint.Is_Valid() ? Intersect(surface.ProxyHint, surface.Get_Rect()) : surface.Get_Rect();
	surface.ProxyHint = Rect(0, 0, 0, 0);
	if (surface.ProxyUnused) area = Rect(0, 0, 0, 0);
	surface.ProxyUnused = false;
	Sync_Proxy(surface, area);
	surface.ProxyLentArea = surface.ProxyLent ? Union_Rect(surface.ProxyLentArea, area) : area;
	surface.ProxyLentEver = Union_Rect(surface.ProxyLentEver, area);
}

// Promises that the next Lock()'s pointer is not used: it only holds the surface for later ones.
void RA2_HiDPI_Lock_Unused(Surface & surface)
{
	if (surface.HiScale > 1) static_cast<DSurface &>(surface).ProxyUnused = true;
}

void RA2_HiDPI_Lock_Hint(Surface & surface, Rect const & area)
{
	if (surface.HiScale <= 1) return;
	DSurface & dsurface = static_cast<DSurface &>(surface);
	dsurface.ProxyHint = area.Is_Valid() ? area : Rect(0, 0, 0, 0);
}

void * RA2_HiDPI_Open_Proxy(DSurface const * csurface)
{
	DSurface * surface = (DSurface *)csurface;
	surface->ProxyLent = false;
	surface->ProxyLentEver = Rect(0, 0, 0, 0);
	Lend_Area(*surface);
	surface->ProxyLent = true;
	return(surface->ProxyPtr);
}

void RA2_HiDPI_Lend_Proxy(DSurface const * csurface)
{
	DSurface * surface = (DSurface *)csurface;
	// While still lent nothing was drawn scaled in the lent blocks, so refreshing loses no change made there.
	Lend_Area(*surface);
	surface->ProxyLent = true;
}

void RA2_HiDPI_Release_Proxy(DSurface const * csurface)
{
	DSurface * surface = (DSurface *)csurface;
	// The last unlock folds everything lent since the first lock, whose pointers may still be written to.
	surface->ProxyLent = true;
	surface->ProxyLentArea = surface->ProxyLentEver;
	RA2_HiDPI_Close_Proxy(surface);
	surface->ProxyLent = false;
}

void RA2_HiDPI_Close_Proxy(DSurface const * csurface)
{
	DSurface * surface = (DSurface *)csurface;
	int scale = surface->HiScale;
	int width = surface->Get_Width();
	Rect area = surface->ProxyLent ? Intersect(surface->ProxyLentArea, surface->Get_Rect()) : surface->Get_Rect();
	if (!area.Is_Valid()) return;
	size_t row_bytes = (size_t)area.Width * 2;
	for (int y = area.Y; y < area.Y + area.Height; y++) {
		unsigned short * proxy = (unsigned short *)surface->ProxyPtr + (size_t)y * width;
		unsigned short * mirror = (unsigned short *)surface->MirrorPtr + (size_t)y * width;
		if (memcmp(proxy + area.X, mirror + area.X, row_bytes) == 0) continue;
		int marked = -1;
		for (int x = area.X; x < area.X + area.Width; x++) {
			if (proxy[x] == mirror[x]) continue;
			if (x / BLOCK_W != marked) {
				marked = x / BLOCK_W;
				New_Contents(*surface, Rect(x, y, 1, 1), true);
			}
			unsigned short color = proxy[x];
			mirror[x] = color;
			for (int dy = 0; dy < scale; dy++) {
				unsigned short * pixel = Row(*surface, y * scale + dy) + x * scale;
				for (int dx = 0; dx < scale; dx++) pixel[dx] = color;
			}
		}
	}
}

/*
** Fills and single pixels.
*/
bool RA2_HiDPI_Fill_Rect(Surface & surface, Rect const & cliprect, Rect const & fillrect, int color)
{
	if (!fillrect.Is_Valid()) return(false);
	Rect wrect = Intersect(cliprect, surface.Get_Rect());
	Rect crect = Intersect(wrect, fillrect.Bias_To(cliprect));
	if (!crect.Is_Valid()) return(false);

	DSurface & dest = Scaled(surface);
	int scale = dest.HiScale;
	// With the proxy handed out, the fill goes into it and its mirror as well, so the proxy stays
	// lent and nothing is left to fold.
	bool through = dest.Is_Locked() && dest.ProxyLent && dest.ProxyPtr != NULL;
	if (!through) Before_Write(dest);
	for (int y = crect.Y * scale; y < (crect.Y + crect.Height) * scale; y++) {
		unsigned short * pixel = Row(dest, y) + crect.X * scale;
		for (int x = 0; x < crect.Width * scale; x++) pixel[x] = (unsigned short)color;
	}
	if (through) {
		int width = dest.Get_Width();
		for (int y = crect.Y; y < crect.Y + crect.Height; y++) {
			unsigned short * proxy = (unsigned short *)dest.ProxyPtr + (size_t)y * width + crect.X;
			unsigned short * mirror = (unsigned short *)dest.MirrorPtr + (size_t)y * width + crect.X;
			for (int x = 0; x < crect.Width; x++) proxy[x] = mirror[x] = (unsigned short)color;
		}
		New_Contents(dest, crect, true);
		if (dest.Is_Primary()) RA2_Video_Mark_Dirty();
		return(true);
	}
	Touched(dest, crect);
	return(true);
}

bool RA2_HiDPI_Put_Pixel(Surface & surface, Point2D const & point, int color)
{
	if (point.X < 0 || point.Y < 0 || point.X >= surface.Get_Width() || point.Y >= surface.Get_Height()) return(false);
	DSurface & dest = Scaled(surface);
	int scale = dest.HiScale;
	Before_Write(dest);
	for (int dy = 0; dy < scale; dy++) {
		unsigned short * pixel = Row(dest, point.Y * scale + dy) + point.X * scale;
		for (int dx = 0; dx < scale; dx++) pixel[dx] = (unsigned short)color;
	}
	Touched(dest, Rect(point.X, point.Y, 1, 1));
	return(true);
}

int RA2_HiDPI_Get_Pixel(Surface const & surface, Point2D const & point)
{
	if (point.X < 0 || point.Y < 0 || point.X >= surface.Get_Width() || point.Y >= surface.Get_Height()) return(0);
	DSurface const & source = Scaled(surface);
	return(Row(source, point.Y * source.HiScale)[point.X * source.HiScale]);
}

/*
** Depth and shroud rows stay game-sized: each blitted row gets them widened, and written depth
** is folded back; while a blitter runs, the globals point at unwrapped local copies.
*/
struct RA2_HiDPI_Access {
	static void Unbound(ZBuffer & buffer) { buffer.BufferStart = 0; buffer.BufferEnd = ~(PtrUInt)0; buffer.BufferSize = 0; }
	static void Unbound(ABuffer & buffer) { buffer.BufferStart = 0; buffer.BufferEnd = ~(PtrUInt)0; buffer.BufferSize = 0; }
	template<class B> static bool Inside(B const * buffer, PtrUInt at) { return(at >= buffer->BufferStart && at + 2 <= buffer->BufferEnd); }
	template<class B> static PtrUInt Start(B const * buffer) { return(buffer->BufferStart); }
	template<class B> static PtrUInt End(B const * buffer) { return(buffer->BufferEnd); }
};

// Scaled blits swap the global depth and shroud buffers, so the mouse thread's blits wait for them.
static std::recursive_mutex Blit_Lock;

class Local_Rows
{
	public:
		Local_Rows(void) : SavedDepth(DepthBuffer), SavedAlpha(AlphaBuffer)
		{
			if (SavedDepth != NULL) {
				memcpy(DepthCopy, (void *)SavedDepth, sizeof(ZBuffer));
				RA2_HiDPI_Access::Unbound(*(ZBuffer *)DepthCopy);
			}
			if (SavedAlpha != NULL) {
				memcpy(AlphaCopy, (void *)SavedAlpha, sizeof(ABuffer));
				RA2_HiDPI_Access::Unbound(*(ABuffer *)AlphaCopy);
			}
		}
		void Enter(void)
		{
			if (SavedDepth != NULL) DepthBuffer = (ZBuffer *)DepthCopy;
			if (SavedAlpha != NULL) AlphaBuffer = (ABuffer *)AlphaCopy;
		}
		void Leave(void)
		{
			DepthBuffer = SavedDepth;
			AlphaBuffer = SavedAlpha;
		}

	private:
		ZBuffer * SavedDepth;
		ABuffer * SavedAlpha;
		alignas(16) unsigned char DepthCopy[sizeof(ZBuffer)];
		alignas(16) unsigned char AlphaCopy[sizeof(ABuffer)];
};

// Reads `count` entries of a game-sized ring row starting at `offset`.
// Rows outside the buffer, as for surfaces other than the battlefield, read as zero.
template<class B>
static void Read_Ring(B const * buffer, PtrUInt offset, int count, unsigned short * out)
{
	PtrUInt start = RA2_HiDPI_Access::Start(buffer);
	PtrUInt end = RA2_HiDPI_Access::End(buffer);
	int i = 0;
	while (i < count) {
		if (offset >= start && offset + 2 <= end) {
			int run = (int)MIN((PtrUInt)(count - i), (end - offset) / 2);
			memcpy(out + i, (void const *)offset, (size_t)run * 2);
			i += run;
			offset += (PtrUInt)run * 2;
		} else {
			out[i++] = 0;
			offset += 2;
		}
		offset = buffer->Wrap_Overflow(offset);
	}
}

template<class B>
static void Write_Ring(B const * buffer, PtrUInt offset, int count, unsigned short const * in)
{
	PtrUInt start = RA2_HiDPI_Access::Start(buffer);
	PtrUInt end = RA2_HiDPI_Access::End(buffer);
	int i = 0;
	while (i < count) {
		if (offset >= start && offset + 2 <= end) {
			int run = (int)MIN((PtrUInt)(count - i), (end - offset) / 2);
			memcpy((void *)offset, in + i, (size_t)run * 2);
			i += run;
			offset += (PtrUInt)run * 2;
		} else {
			i++;
			offset += 2;
		}
		offset = buffer->Wrap_Overflow(offset);
	}
}

template<class T>
static bool Ignores_Buffers_As(Blitter const & blitter)
{
	return(dynamic_cast<BlitPlain<T> const *>(&blitter) != NULL
		|| dynamic_cast<BlitTrans<T> const *>(&blitter) != NULL
		|| dynamic_cast<BlitPlainXlat<T> const *>(&blitter) != NULL
		|| dynamic_cast<BlitTransXlat<T> const *>(&blitter) != NULL
		|| dynamic_cast<BlitTransRemapXlat<T> const *>(&blitter) != NULL);
}

// Plain, transparent and translated copies never read or write the depth and shroud rows.
static bool Ignores_Buffers(Blitter const & blitter)
{
	return(Ignores_Buffers_As<unsigned short>(blitter) || Ignores_Buffers_As<unsigned char>(blitter));
}

// Maps scaled pixel columns onto game columns for one blitted span.
struct Span_Map {
	int Scale;
	int PhysX;
	int GameX;
	int GameWidth;
	int Width;

	int Game_Index(int i) const
	{
		int index = (PhysX + i) / Scale - GameX;
		return(index < 0 ? 0 : (index >= GameWidth ? GameWidth - 1 : index));
	}
};

// One game row of depth, shroud and depth-shape values, widened to a span of scaled pixels.
class Wide_Rows
{
	public:
		void Load(Span_Map const & map, PtrUInt zoffset, PtrUInt aoffset, signed char const * zshape)
		{
			Map = map;
			ZOffset = zoffset;
			GameZ.resize(map.GameWidth + 1);
			GameA.resize(map.GameWidth + 1);
			WideZ.resize(map.Width + 8);
			WideA.resize(map.Width + 8);
			Original.resize(map.Width + 8);
			WideS.resize(map.Width + 8);
			if (DepthBuffer != NULL) Read_Ring(DepthBuffer, zoffset, map.GameWidth, &GameZ[0]);
			if (AlphaBuffer != NULL) Read_Ring(AlphaBuffer, aoffset, map.GameWidth, &GameA[0]);
			// Game_Index stepped one physical pixel at a time instead of divided out for each.
			int q = map.PhysX >= 0 ? map.PhysX / map.Scale : 0;
			int r = map.PhysX >= 0 ? map.PhysX % map.Scale : 0;
			int last = 0;
			unsigned short const * game_z = &GameZ[0];
			unsigned short const * game_a = &GameA[0];
			unsigned short * original = &Original[0];
			unsigned short * wide_a = &WideA[0];
			signed char * wide_s = &WideS[0];
			int width = map.Width, game_x = map.GameX, game_width = map.GameWidth, scale = map.Scale;
			bool divide = map.PhysX < 0;
			Changed = false;
			// A span of whole game pixels needs no index per scaled pixel.
			if (!divide && r == 0 && q == game_x && width == game_width * scale) {
				Widen(game_z, original, game_width, scale);
				Widen(game_a, wide_a, game_width, scale);
				if (zshape != NULL) Widen(zshape, wide_s, game_width, scale);
				else memset(wide_s, 0, (size_t)width);
				for (int i = width; i < width + 8; i++) {
					original[i] = game_z[game_width - 1];
					wide_a[i] = game_a[game_width - 1];
					wide_s[i] = zshape != NULL ? zshape[game_width - 1] : 0;
				}
				return;
			}
			for (int i = 0; i < width + 8; i++) {
				int g;
				if (i >= width) {
					g = last;
				} else if (divide) {
					g = map.Game_Index(i);
				} else {
					g = q - game_x;
					g = g < 0 ? 0 : (g >= game_width ? game_width - 1 : g);
					if (++r == scale) { r = 0; q++; }
				}
				last = g;
				original[i] = game_z[g];
				wide_a[i] = game_a[g];
				wide_s[i] = zshape != NULL ? zshape[g] : 0;
			}
		}
		unsigned short * Depth(void)
		{
			WideZ = Original;
			return(&WideZ[0]);
		}
		unsigned short * Alpha(void) { return(&WideA[0]); }
		signed char * Shape(void) { return(&WideS[0]); }
		void Collect(void)
		{
			if (memcmp(&WideZ[0], &Original[0], (size_t)Map.Width * 2) == 0) return;
			for (int i = 0; i < Map.Width; i++) {
				if (WideZ[i] != Original[i]) {
					int g = Map.Game_Index(i);
					GameZ[g] = WideZ[i];
					Changed = true;
				}
			}
		}
		void Store(void)
		{
			if (DepthBuffer == NULL) return;
			if (Changed) Write_Ring(DepthBuffer, ZOffset, Map.GameWidth, &GameZ[0]);
		}

	private:
		template<class T>
		static void Widen(T const * in, T * out, int count, int scale)
		{
			if (scale == 2) {
				for (int i = 0; i < count; i++) out[i * 2] = out[i * 2 + 1] = in[i];
			} else {
				for (int i = 0; i < count; i++) for (int k = 0; k < scale; k++) out[i * scale + k] = in[i];
			}
		}

		Span_Map Map;
		PtrUInt ZOffset;
		std::vector<unsigned short> GameZ, GameA, WideZ, WideA, Original;
		std::vector<signed char> WideS;
		bool Changed = false;
};

// The per-row depth of a blit, stepped exactly as the game's blitters step it.
class Depth_Steps
{
	public:
		Depth_Steps(void) : Grad(NULL), Current(0), Fraction(0), Stepping(false) {}

		void Bit_Start(ZGradientType zgrad, int zdepth, Rect const & dcliprect, Rect const & drect)
		{
			Grad = &ZGradients[zgrad];
			Stepping = true;
			Fraction = 0;
			int ratio = Grad->StepNumerator / Grad->StepDenominator;
			if (Grad->IsTopDown) {
				Current = (unsigned short)DepthBuffer->Get_Scroll_Delta(dcliprect.Y + drect.Y - DepthBuffer->Bounds.Y);
				Current += zdepth;
				Current = (Current / Grad->LineIncrement) * Grad->LineIncrement;
			} else {
				Current = (unsigned short)DepthBuffer->Get_Scroll_Delta(dcliprect.Y + drect.Y + drect.Height - 1 - DepthBuffer->Bounds.Y);
				Current += zdepth;
				Current = (Current / ratio) * ratio;
				Current -= drect.Height / ratio;
				Fraction = Grad->StepNumerator - drect.Height % ratio;
				if (Fraction == Grad->StepNumerator) {
					Fraction = 0;
					Current += Grad->WrapIncrement;
				}
			}
		}

		void RLE_Start(ZGradientType zgrad, int zdepth, Rect const & dcliprect, Rect const & ddrect, Rect const & drect, bool zshape)
		{
			Grad = &ZGradients[zgrad];
			Stepping = !zshape;
			Fraction = 0;
			int ratio = Grad->StepNumerator / Grad->StepDenominator;
			if (Grad->IsTopDown) {
				Current = (unsigned short)DepthBuffer->Get_Scroll_Delta(dcliprect.Y + drect.Y - DepthBuffer->Bounds.Y);
				Current += zdepth;
				Current = (Current / Grad->LineIncrement) * Grad->LineIncrement;
			} else {
				Current = (unsigned short)DepthBuffer->Get_Scroll_Delta(dcliprect.Y + ddrect.Y + ddrect.Height - 1 - DepthBuffer->Bounds.Y);
				Current += zdepth;
				if (!zshape) {
					Current = (Current / ratio) * ratio;
					int zy = ddrect.Y + ddrect.Height - drect.Y;
					Current -= zy / ratio;
					Fraction = Grad->StepNumerator - zy % ratio;
					if (Fraction == Grad->StepNumerator) {
						Fraction = 0;
						Current += Grad->WrapIncrement;
					}
				}
			}
		}

		int Value(void) const { return(Current); }

		void Next_Row(void)
		{
			if (Grad == NULL || !Stepping) return;
			Fraction += Grad->StepDenominator;
			if (Fraction >= Grad->StepNumerator) {
				Current += Grad->WrapIncrement;
				Fraction -= Grad->StepNumerator;
			}
		}

	private:
		ZGradStruct * Grad;
		int Current;
		int Fraction;
		bool Stepping;
};

// The depth and shroud addresses of successive game rows, stepped as the game's blitters step them.
class Buffer_Rows
{
	public:
		Buffer_Rows(int x, int y) : Depth(0), Alpha(0)
		{
			if (DepthBuffer != NULL) Depth = DepthBuffer->Get_Buffer_Offset(Point2D(x, y - DepthBuffer->Bounds.Y));
			if (AlphaBuffer != NULL) Alpha = AlphaBuffer->Get_Buffer_Offset(Point2D(x, y - AlphaBuffer->Bounds.Y));
		}
		void Next(void)
		{
			if (DepthBuffer != NULL) Depth = DepthBuffer->Wrap_Overflow(Depth + 2 * DepthBuffer->Get_Buffer_Width());
			if (AlphaBuffer != NULL) Alpha = AlphaBuffer->Wrap_Overflow(Alpha + 2 * AlphaBuffer->Get_Buffer_Width());
		}
		PtrUInt Depth;
		PtrUInt Alpha;
};

static inline int Warp(int x, int y)
{
	return(((y ^ x) & 1) | ((y & 1) << 1));
}

// Rows of a copy between two scaled surfaces, split into bands that run on separate cores.
struct Band_Copy {
	Blitter const * Blit;
	DSurface const * Dest;
	DSurface const * Source;
	int DestX, DestY, SourceX, SourceY, Width, Rows, Bands, Alpha;
};

static void Copy_Rows(void * context, size_t band)
{
	Band_Copy const * job = (Band_Copy const *)context;
	int first = (int)((size_t)job->Rows * band / job->Bands);
	int last = (int)((size_t)job->Rows * (band + 1) / job->Bands);
	for (int r = first; r < last; r++) {
		int py = job->DestY + r;
		unsigned short * drow = Row(*job->Dest, py) + job->DestX;
		unsigned short const * srow = Row(*job->Source, job->SourceY + r) + job->SourceX;
		job->Blit->BlitForward(drow, srow, job->Width, 0, NULL, NULL, job->Alpha, Warp(job->DestX, py));
	}
}

struct Block_Copy {
	DSurface const * Dest;
	DSurface const * Source;
	Rect const * Areas;
	int Count, Bands;
};

static void Copy_Blocks(void * context, size_t band)
{
	Block_Copy const * job = (Block_Copy const *)context;
	int scale = job->Dest->HiScale;
	int first = (int)((size_t)job->Count * band / job->Bands);
	int last = (int)((size_t)job->Count * (band + 1) / job->Bands);
	for (int i = first; i < last; i++) {
		Rect const & area = job->Areas[i];
		for (int y = area.Y * scale; y < (area.Y + area.Height) * scale; y++) {
			memcpy(Row(*job->Dest, y) + area.X * scale, Row(*job->Source, y) + area.X * scale, (size_t)area.Width * scale * 2);
		}
	}
}

// Copies `area` between two surfaces at the same place, leaving out blocks that already match.
static void Copy_Changed(DSurface & dest, DSurface const & source, Rect const & area)
{
	static thread_local std::vector<Rect> changed;
	changed.clear();
	int dacross = Blocks_Across(dest), sacross = Blocks_Across(source);
	unsigned __int64 * to = Content(dest);
	unsigned __int64 const * from = Content(source);
	size_t pixels = 0;
	for (int by = area.Y / BLOCK_H; by <= (area.Y + area.Height - 1) / BLOCK_H; by++) {
		for (int bx = area.X / BLOCK_W; bx <= (area.X + area.Width - 1) / BLOCK_W; bx++) {
			Rect block(bx * BLOCK_W, by * BLOCK_H, BLOCK_W, BLOCK_H);
			Rect dblock = Intersect(block, dest.Get_Rect());
			Rect sblock = Intersect(block, source.Get_Rect());
			Rect part = Intersect(block, area);
			bool alike = dblock == sblock;
			unsigned __int64 & id = to[by * dacross + bx];
			unsigned __int64 sid = from[by * sacross + bx];
			if (alike && id == sid) continue;
			id = alike && part == dblock ? sid : New_Content();
			pixels += (size_t)part.Width * part.Height;
			if (!changed.empty() && changed.back().Y == part.Y && changed.back().X + changed.back().Width == part.X) changed.back().Width += part.Width;
			else changed.push_back(part);
		}
	}
	if (changed.empty()) return;
	Block_Copy job = { &dest, &source, &changed[0], (int)changed.size(), pixels * dest.HiScale * dest.HiScale >= 1048576 ? 8 : 1 };
	if (job.Bands > 1) dispatch_apply_f(job.Bands, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), &job, Copy_Blocks);
	else Copy_Blocks(&job, 0);
	if (dest.Is_Primary()) RA2_Video_Mark_Dirty();
}

/*
** Source rows.
*/
// Copies one row of a game-sized source, each pixel repeated `scale` times.
static void Widen_Row(void const * source, int bpp, int width, int scale, std::vector<unsigned char> & out)
{
	out.resize((size_t)width * scale * bpp + 16);
	if (bpp == 1) {
		unsigned char const * in = (unsigned char const *)source;
		unsigned char * dst = &out[0];
		for (int x = 0; x < width; x++) for (int k = 0; k < scale; k++) *dst++ = in[x];
	} else {
		unsigned short const * in = (unsigned short const *)source;
		unsigned short * dst = (unsigned short *)&out[0];
		for (int x = 0; x < width; x++) for (int k = 0; k < scale; k++) *dst++ = in[x];
	}
}

// Decodes one compressed shape row (pixels, or 0 and a count of transparent pixels).
static void Decode_RLE_Row(unsigned char const * row, int width, std::vector<unsigned char> & out)
{
	out.assign((size_t)width, 0);
	int x = 0;
	unsigned char const * end = row + *(unsigned short const *)row;
	row += 2;
	while (x < width && row < end) {
		unsigned char value = *row++;
		if (value == 0) {
			x += *row++;
		} else {
			out[x++] = value;
		}
	}
}

// Encodes indexed pixels as one compressed shape row, its byte length first.
static void Encode_RLE_Row(unsigned char const * pixels, int width, std::vector<unsigned char> & out)
{
	out.resize(2);
	int x = 0;
	while (x < width) {
		if (pixels[x] == 0) {
			int run = 0;
			while (x < width && pixels[x] == 0 && run < 255) {
				run++;
				x++;
			}
			out.push_back(0);
			out.push_back((unsigned char)run);
		} else {
			out.push_back(pixels[x++]);
		}
	}
	unsigned short length = (unsigned short)out.size();
	memcpy(&out[0], &length, 2);
	for (int i = 0; i < 8; i++) out.push_back(0);
}

// Repeats each pixel of a compressed shape row `scale` times, as another compressed row.
static void Widen_RLE_Row(unsigned char const * row, int width, int scale, std::vector<unsigned char> & out)
{
	size_t most = (size_t)width * scale + (size_t)width * scale / 255 * 2 + 16;
	if (out.size() < most) out.resize(most);
	unsigned char * to = &out[2];
	unsigned char const * end = row + *(unsigned short const *)row;
	row += 2;
	int x = 0, zeros = 0;
	while (x < width) {
		unsigned char value = row < end ? *row++ : 0;
		if (value == 0) {
			int run = row < end ? *row++ : width - x;
			if (run > width - x) run = width - x;
			x += run;
			zeros += run * scale;
			continue;
		}
		for (; zeros > 0; zeros -= MIN(zeros, 255)) {
			*to++ = 0;
			*to++ = (unsigned char)MIN(zeros, 255);
		}
		for (int k = 0; k < scale; k++) *to++ = value;
		x++;
	}
	for (; zeros > 0; zeros -= MIN(zeros, 255)) {
		*to++ = 0;
		*to++ = (unsigned char)MIN(zeros, 255);
	}
	unsigned short length = (unsigned short)(to - &out[0]);
	memcpy(&out[0], &length, 2);
	memset(to, 0, 8);
}

/*
** Plain blits.
*/
// The scaled copy of a game-sized picture surface, in that surface's pixel format.
struct Surface_Detail {
	int Scale;
	int Bpp;
	int Pitch;
	std::vector<unsigned char> Pixels;
};

static Surface_Detail const * Find_Detail(Surface const & surface, int scale, int bpp);

bool RA2_HiDPI_Bit_Blit(Surface & dest, Rect const & dcliprect, Rect const & ddrect, Surface const & source, Rect const & scliprect, Rect const & ssrect, Blitter const & blitter, int zdepth, ZGradientType zgrad, int alpha, unsigned short tint)
{
	std::lock_guard<std::recursive_mutex> guard(Blit_Lock);
	Rect drect = ddrect;
	Rect srect = ssrect;
	if (!drect.Is_Valid() || !dcliprect.Is_Valid() || !srect.Is_Valid() || !scliprect.Is_Valid()) return(false);
	if (!Blit_Clip(drect, dcliprect, srect, scliprect)) return(false);

	int dscale = dest.HiScale;
	int sscale = source.HiScale;
	int bpp = source.Bytes_Per_Pixel();
	int height = MIN(srect.Height, drect.Height);
	int width = srect.Width;
	int gx = dcliprect.X + drect.X;
	int gy = dcliprect.Y + drect.Y;
	int sx = scliprect.X + srect.X;
	int sy = scliprect.Y + srect.Y;

	// A scaled source drawn into a game-sized surface: sample one pixel of each block.
	if (dscale == 1) {
		void * dbuffer = dest.Lock(Point2D(gx, gy));
		if (dbuffer == NULL) return(false);
		DSurface const & src = Scaled(source);
		std::vector<unsigned short> row((size_t)width + 8);
		for (int y = 0; y < height; y++) {
			unsigned short const * in = Row(src, (sy + y) * sscale) + sx * sscale;
			for (int x = 0; x < width; x++) row[x] = in[x * sscale];
			blitter.BlitForward((char *)dbuffer + (size_t)y * dest.Stride(), &row[0], width);
		}
		dest.Unlock();
		return(true);
	}

	DSurface & dst = Scaled(dest);
	Before_Write(dst);
	bool same = &source == &dest;
	bool overlapped = same && srect.Is_Overlapping(drect) && (srect.Y < drect.Y || (srect.Y == drect.Y && srect.X < drect.X));

	void const * sbuffer = NULL;
	Surface_Detail const * detail = sscale == 1 ? Find_Detail(source, dscale, bpp) : NULL;
	if (sscale == 1) {
		sbuffer = source.Lock(Point2D(sx, sy));
		if (sbuffer == NULL) return(false);
	}

	Depth_Steps steps;
	if (DepthBuffer != NULL) steps.Bit_Start(zgrad, zdepth, dcliprect, drect);
	Span_Map map = { dscale, gx * dscale, gx, width, width * dscale };
	// A source kept at another scale is resampled to the destination's, nearest pixel first.
	bool resample = sscale > 1 && sscale != dscale;
	std::vector<unsigned short> resampled(resample ? (size_t)map.Width : 0);
	Wide_Rows wide;
	Local_Rows local;
	std::vector<unsigned char> widened;

	std::vector<PtrUInt> depth_rows(height), alpha_rows(height);
	Buffer_Rows buffer_rows(gx, gy);
	for (int y = 0; y < height; y++) {
		depth_rows[y] = buffer_rows.Depth;
		alpha_rows[y] = buffer_rows.Alpha;
		buffer_rows.Next();
	}
	bool buffers = !Ignores_Buffers(blitter);

	if (!same && sscale == dscale && sx == gx && sy == gy && dst.BlockIDs != NULL && Scaled(source).BlockIDs != NULL
		&& dynamic_cast<BlitPlain<unsigned short> const *>(&blitter) != NULL) {
		Copy_Changed(dst, Scaled(source), Rect(gx, gy, width, height));
		return(true);
	}

	// A large copy that reads no depth or alpha rows has independent rows, so it runs on all cores.
	bool sharing = same && srect.Is_Overlapping(drect);
	if (!buffers && !sharing && !tint && sscale == dscale && (size_t)height * dscale * map.Width >= 262144) {
		Band_Copy job = { &blitter, &dst, &Scaled(source), gx * dscale, gy * dscale, sx * sscale, sy * sscale, map.Width, height * dscale, 8, alpha };
		dispatch_apply_f(job.Bands, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), &job, Copy_Rows);
		Touched(dst, Rect(gx, gy, width, height));
		return(true);
	}

	for (int n = 0; n < height; n++) {
		int y = overlapped ? height - 1 - n : n;
		if (buffers) wide.Load(map, depth_rows[y], alpha_rows[y], NULL);
		void const * srow;
		if (sscale == 1 && detail == NULL) {
			Widen_Row((char const *)sbuffer + (size_t)y * source.Stride(), bpp, width, dscale, widened);
		}
		for (int k = 0; k < dscale; k++) {
			int sub = overlapped ? dscale - 1 - k : k;
			int py = (gy + y) * dscale + sub;
			unsigned short * drow = Row(dst, py) + gx * dscale;
			if (detail != NULL) {
				srow = &detail->Pixels[(size_t)((sy + y) * dscale + sub) * detail->Pitch + (size_t)sx * dscale * bpp];
			} else if (sscale == 1) {
				srow = &widened[0];
			} else if (resample) {
				unsigned short const * in = Row(Scaled(source), (sy + y) * sscale + sub * sscale / dscale) + sx * sscale;
				for (int i = 0; i < map.Width; i++) resampled[i] = in[i * sscale / dscale];
				srow = &resampled[0];
			} else {
				srow = Row(Scaled(source), (sy + y) * sscale + sub) + sx * sscale;
			}
			void * zrow = buffers && DepthBuffer != NULL ? (void *)wide.Depth() : NULL;
			void * arow = buffers && AlphaBuffer != NULL ? (void *)wide.Alpha() : NULL;
			int warp = Warp(gx * dscale, py);
			if (buffers) local.Enter();
			if (overlapped) {
				if (tint) {
					blitter.Blit_Move_Tinted(drow, srow, map.Width, steps.Value(), zrow, arow, alpha, tint);
				} else {
					blitter.BlitBackward(drow, srow, map.Width, steps.Value(), zrow, arow, alpha);
				}
			} else {
				if (tint) {
					blitter.Blit_Copy_Tinted(drow, srow, map.Width, steps.Value(), zrow, arow, alpha, warp, tint);
				} else {
					blitter.BlitForward(drow, srow, map.Width, steps.Value(), zrow, arow, alpha, warp);
				}
			}
			if (buffers) local.Leave();
			if (zrow != NULL) wide.Collect();
		}
		if (buffers) wide.Store();
		steps.Next_Row();
	}

	if (sscale == 1) source.Unlock();
	Touched(dst, Rect(gx, gy, width, height));
	return(true);
}

/*
** Compressed shape blits.
*/
// Scaled source rows of a compressed shape, either pre-scaled art or the game-sized rows widened.
struct RLE_Rows {
	virtual ~RLE_Rows(void) {}
	virtual unsigned char const * Get(int physical_row) = 0;
};

struct Widened_RLE_Rows : RLE_Rows {
	unsigned char const * First;
	int FirstRow;
	int GameWidth;
	int Scale;
	int CachedRow;
	std::vector<unsigned char> Encoded;
	std::vector<unsigned char const *> Rows;

	unsigned char const * Get(int physical_row) override
	{
		int game_row = physical_row / Scale;
		if (game_row != CachedRow) {
			while ((int)Rows.size() <= game_row) {
				unsigned char const * last = Rows.empty() ? First : Rows.back();
				Rows.push_back(Rows.empty() ? last : last + *(unsigned short const *)last);
			}
			Widen_RLE_Row(Rows[game_row], GameWidth, Scale, Encoded);
			CachedRow = game_row;
		}
		return(&Encoded[0]);
	}
};

// The game's RLE_Blit on scaled pixels. Clipping, depth and shroud follow the game-sized
// arguments; `rows` supplies the source frame's scaled rows, placed `delta` from its scaled origin.
static bool Scaled_RLE_Blit(DSurface & dst, Rect const & dcliprect, Rect const & ddrect, Rect const & scliprect, Rect const & ssrect,
	RLE_Rows & rows, Point2D delta, int frame_width, int frame_height,
	RLEBlitter const & blitter, int zdepth, ZGradientType zgrad, int alpha,
	Surface * zshape, Point2D zpoint, unsigned short tint)
{
	Rect drect = ddrect;
	Rect srect = ssrect;
	if (!Blit_Clip(drect, dcliprect, srect, scliprect)) return(false);
	int leftmargin = srect.X - scliprect.X;
	int topmargin = srect.Y - scliprect.Y;
	int scale = dst.HiScale;
	Before_Write(dst);
	int gx = dcliprect.X + drect.X;
	int gy = dcliprect.Y + drect.Y;
	int game_width = MIN(srect.Width, drect.Width);
	int game_height = MIN(srect.Height, drect.Height);

	Rect phys((gx - leftmargin) * scale + delta.X, (gy - topmargin) * scale + delta.Y, frame_width, frame_height);
	Rect pclip(gx * scale, gy * scale, game_width * scale, game_height * scale);
	Rect draw = Intersect(phys, pclip);
	if (!draw.Is_Valid()) return(false);
	int pleft = draw.X - phys.X;

	int gx0 = draw.X / scale;
	int gx1 = (draw.X + draw.Width - 1) / scale;
	int gy0 = draw.Y / scale;
	int gy1 = (draw.Y + draw.Height - 1) / scale;
	Span_Map map = { scale, draw.X, gx0, gx1 - gx0 + 1, draw.Width };

	Depth_Steps steps;
	if (DepthBuffer != NULL) steps.RLE_Start(zgrad, zdepth, dcliprect, ddrect, drect, zshape != NULL);
	for (int row = gy; row < gy0; row++) steps.Next_Row();

	// The depth shape's pixel for the first clipped game pixel, as the game locks it.
	char * zshape_base = NULL;
	int zshape_width = 0;
	int zshape_height = 0;
	Point2D zfirst = zpoint + Point2D(leftmargin, topmargin);
	if (zshape != NULL && DepthBuffer != NULL) {
		Rect zrect = zshape->Get_Rect();
		zshape_width = zrect.Width;
		zshape_height = zrect.Height;
		zfirst += Point2D(zrect.X, zrect.Y);
		zshape_base = (char *)zshape->Lock();
	}
	static signed char const flat[4096] = {0};

	Wide_Rows wide;
	Local_Rows local;
	Buffer_Rows buffer_rows(gx0, gy);
	for (int row = gy; row < gy0; row++) buffer_rows.Next();
	for (int row = gy0; row <= gy1; row++) {
		signed char const * zs = NULL;
		if (zshape_base != NULL) {
			int zy = zfirst.Y + (row - gy);
			int zx = zfirst.X + (gx0 - gx);
			zs = (zy >= 0 && zy < zshape_height && zx >= 0 && zx < zshape_width) ? (signed char const *)zshape_base + (size_t)zy * zshape_width + zx : flat;
		}
		wide.Load(map, buffer_rows.Depth, buffer_rows.Alpha, zs);
		buffer_rows.Next();
		int py_first = MAX(draw.Y, row * scale);
		int py_last = MIN(draw.Y + draw.Height - 1, row * scale + scale - 1);
		for (int py = py_first; py <= py_last; py++) {
			unsigned char const * source = rows.Get(py - phys.Y);
			void * zrow = DepthBuffer != NULL ? (void *)wide.Depth() : NULL;
			void * arow = AlphaBuffer != NULL ? (void *)wide.Alpha() : NULL;
			void * zsrow = (void *)wide.Shape();
			unsigned short * drow = Row(dst, py) + draw.X;
			int warp = Warp(draw.X, py);
			local.Enter();
			if (tint) {
				blitter.Blit_Copy_Tinted(drow, source + 2, draw.Width, pleft, steps.Value(), zrow, arow, alpha, warp, zsrow, tint);
			} else {
				blitter.Blit(drow, source + 2, draw.Width, pleft, steps.Value(), zrow, arow, alpha, warp, zsrow);
			}
			local.Leave();
			if (zrow != NULL) wide.Collect();
		}
		wide.Store();
		steps.Next_Row();
	}
	if (zshape_base != NULL) zshape->Unlock();
	Touched(dst, Rect(gx0, gy0, gx1 - gx0 + 1, gy1 - gy0 + 1));
	return(true);
}

bool RA2_HiDPI_RLE_Blit(Surface & dest, Rect const & dcliprect, Rect const & ddrect, Surface const & source, Rect const & scliprect, Rect const & ssrect, RLEBlitter const & blitter, int zdepth, ZGradientType zgrad, int alpha, Surface * zshape, Point2D zpoint, unsigned short tint)
{
	std::lock_guard<std::recursive_mutex> guard(Blit_Lock);
	DSurface & dst = Scaled(dest);
	int scale = dst.HiScale;
	unsigned char const * first = (unsigned char const *)source.Lock();
	if (first == NULL) return(false);

	Widened_RLE_Rows rows;
	rows.First = first;
	rows.GameWidth = source.Get_Width();
	rows.Scale = scale;
	rows.CachedRow = -1;
	bool result = Scaled_RLE_Blit(dst, dcliprect, ddrect, scliprect, ssrect, rows, Point2D(0, 0), source.Get_Width() * scale, source.Get_Height() * scale,
		blitter, zdepth, zgrad, alpha, zshape, zpoint, tint);
	source.Unlock();
	return(result);
}

/*
** Pre-scaled shape art.
*/
struct Scaled_Frame {
	Rect Bounds;
	bool Compressed;
	std::vector<unsigned char> Data;
	std::vector<size_t> RowStart;
};

struct Scaled_Shape {
	int Width;
	int Height;
	std::vector<Scaled_Frame> Frames;
};

static std::unordered_map<uint64_t, Scaled_Shape> ScaledShapes[5];
static std::unordered_map<void const *, Scaled_Shape const *> ShapeLookup[5];

// Identifies a shape by its header and frame table, which every copy of the file shares.
static uint64_t Shape_Key(unsigned char const * data)
{
	SHPFile const * file = (SHPFile const *)data;
	size_t size = 8 + (size_t)(file->Count > 0 ? file->Count : 0) * sizeof(SHPFrame);
	uint64_t hash = (uint64_t)1469598103934665603u;
	for (size_t i = 0; i < size; i++) {
		hash ^= data[i];
		hash *= (uint64_t)1099511628211u;
	}
	return(hash);
}

void RA2_HiDPI_Register_Shape(unsigned char const * original, size_t original_size, unsigned char const * scaled, size_t scaled_size, int scale)
{
	if (original_size < 8 || scaled_size < 8 || scale < 2 || scale > 4) return;
	SHPFile const * file = (SHPFile const *)scaled;
	SHPFile const * base = (SHPFile const *)original;
	if (file->Count != base->Count || file->Count <= 0) return;
	if (8 + (size_t)file->Count * sizeof(SHPFrame) > scaled_size) return;

	Scaled_Shape shape;
	shape.Width = file->Width;
	shape.Height = file->Height;
	shape.Frames.resize(file->Count);
	for (int f = 0; f < file->Count; f++) {
		SHPFrame const & header = file->Frames[f];
		Scaled_Frame & frame = shape.Frames[f];
		frame.Bounds = Rect(header.Left, header.Top, header.Width, header.Height);
		frame.Compressed = (header.Flags & 2) != 0;
		if (header.Offset <= 0 || header.Width <= 0 || header.Height <= 0) {
			frame.Bounds = Rect(0, 0, 0, 0);
			continue;
		}
		unsigned char const * pixels = scaled + header.Offset;
		unsigned char const * end = scaled + scaled_size;
		std::vector<unsigned char> decoded;
		std::vector<unsigned char> encoded;
		for (int y = 0; y < header.Height; y++) {
			frame.RowStart.push_back(frame.Data.size());
			if (frame.Compressed) {
				if (pixels + 2 > end) break;
				unsigned short length = *(unsigned short const *)pixels;
				if (length < 2 || pixels + length > end) break;
				Decode_RLE_Row(pixels, header.Width, decoded);
				pixels += length;
				Encode_RLE_Row(&decoded[0], header.Width, encoded);
				frame.Data.insert(frame.Data.end(), encoded.begin(), encoded.end());
			} else {
				if (pixels + header.Width > end) break;
				frame.Data.insert(frame.Data.end(), pixels, pixels + header.Width);
				pixels += header.Width;
			}
		}
		if ((int)frame.RowStart.size() != header.Height) frame.Bounds = Rect(0, 0, 0, 0);
	}
	ScaledShapes[scale][Shape_Key(original)] = shape;
	ShapeLookup[scale].clear();
}

static Scaled_Shape const * Find_Scaled(SHPStruct const * shp, int scale)
{
	if (scale < 2 || scale > 4 || ScaledShapes[scale].empty()) return(NULL);
	auto found = ShapeLookup[scale].find(shp);
	if (found != ShapeLookup[scale].end()) return(found->second);
	auto entry = ScaledShapes[scale].find(Shape_Key((unsigned char const *)shp));
	Scaled_Shape const * shape = entry != ScaledShapes[scale].end() ? &entry->second : NULL;
	ShapeLookup[scale][shp] = shape;
	return(shape);
}

struct Scaled_RLE_Rows : RLE_Rows {
	Scaled_Frame const * Frame;
	unsigned char const * Get(int physical_row) override
	{
		int row = physical_row;
		if (row < 0) row = 0;
		if (row >= (int)Frame->RowStart.size()) row = (int)Frame->RowStart.size() - 1;
		return(&Frame->Data[Frame->RowStart[row]]);
	}
};

bool RA2_HiDPI_Draw_Shape(Surface & surface, ConvertClass & convert, ShapeSet const * shapefile, int shapenum, Point2D const & point, Rect const & window, ShapeFlags_Type flags, unsigned char const * remap, int height_offset, ZGradientType zgrad, int intensity, unsigned short tint_color, ShapeSet const * z_shapefile, int z_shapenum, Point2D z_off)
{
	std::lock_guard<std::recursive_mutex> guard(Blit_Lock);
	if (surface.HiScale <= 1 || surface.HiScale > 4 || ScaledShapes[surface.HiScale].empty()) return(false);
	SHPStruct * shp = (SHPStruct *)shapefile;
	if (shp == NULL) return(false);
	if (shp->Flags == -1) {
		SHPReference * ref = (SHPReference *)shp;
		if (!ref->Loaded) ref->Load();
		shp = ref->Data;
	}
	if (shp == NULL) return(false);
	Scaled_Shape const * scaled = Find_Scaled(shp, surface.HiScale);
	if (scaled == NULL || shapenum < 0 || shapenum >= (int)scaled->Frames.size()) return(false);
	Scaled_Frame const & frame = scaled->Frames[shapenum];
	if (!shp->HasCompression(shapenum) || !frame.Compressed) return(false);

	DSurface & dst = Scaled(surface);
	int scale = dst.HiScale;
	Rect surfrect = surface.Get_Rect();
	Rect bounds = Intersect(window, surfrect);
	if (bounds.Width <= 0 || bounds.Height <= 0) return(true);
	if (!frame.Bounds.Is_Valid()) return(true);

	convert.Set_Remap(remap);
	int x = point.X;
	int y = point.Y;
	Rect rect = shp->GetFrameBounds(shapenum);
	int width = shp->Get_Width();
	int height = shp->Get_Height();
	if (flags & SHAPE_CENTER) {
		x -= width / 2;
		y -= height / 2;
	}

	// From here on the game's own steps, with the scaled frame in place of the game-sized one.
	Rect scaled_bounds = frame.Bounds;
	Point2D zpoint = z_off;
	BSurface * z_shape = NULL;
	SHPStruct * zshp = (SHPStruct *)z_shapefile;
	Rect z_rect = RECT_NONE;
	if (zshp != NULL) {
		z_rect = zshp->GetFrameBounds(z_shapenum);
		z_shape = new BSurface(z_rect.Width, z_rect.Height, 1, zshp->GetPixels(z_shapenum));
		zpoint -= ((Point2D(width, height) / 2) - Point2D(rect.X, rect.Y));
	}
	Point2D delta(scaled_bounds.X - rect.X * scale, scaled_bounds.Y - rect.Y * scale);
	x += rect.X;
	y += rect.Y;
	rect.X = 0;
	rect.Y = 0;
	bool drawn = true;
	if (zshp != NULL) {
		zpoint += z_rect.Top_Left();
		Rect zr(-zpoint.X, -zpoint.Y, z_rect.Width, z_rect.Height);
		rect = Intersect(rect, zr);
		if (rect.Width <= 0 || rect.Height <= 0) {
			delete z_shape;
			return(true);
		}
	}
	if (remap != NULL) flags = ShapeFlags_Type(flags | SHAPE_REMAP);
	RLEBlitter const * blitter = convert.RLEBlitter_From_Flags(flags);
	if (blitter != NULL) {
		Scaled_RLE_Rows rows;
		rows.Frame = &frame;
		Scaled_RLE_Blit(dst, bounds, Rect(x, y, rect.Width, rect.Height), rect, rect, rows, delta, scaled_bounds.Width, scaled_bounds.Height,
			*blitter, height_offset, zgrad, intensity, z_shape, zpoint, tint_color);
	}
	if (z_shape != NULL) delete z_shape;
	return(drawn);
}

/*
** Pre-scaled terrain tiles. A tile draws at game size as before; then every game pixel it
** wrote is drawn again as an N x N block from the scaled art, lit by the same shroud value.
*/
struct Scaled_Tile {
	std::vector<unsigned char> Diamond;
	std::vector<unsigned char> Extra;
};

struct Scaled_Tile_Set {
	int Scale;
	int BlockWidth;
	int BlockHeight;
	std::unordered_map<int, Scaled_Tile> Tiles;
};

static std::unordered_map<uint64_t, Scaled_Tile_Set> ScaledTileSets[5];
static std::unordered_map<void const *, Scaled_Tile_Set const *> TileSetLookup[5];

static int Tile_Cells(unsigned char const * data)
{
	int const * header = (int const *)data;
	if (header[0] <= 0 || header[1] <= 0 || header[0] * header[1] > 4096) return(0);
	return(header[0] * header[1]);
}

// Identifies a tile set by its header, offset table and tile records.
static uint64_t Tile_Set_Key(unsigned char const * data)
{
	uint64_t hash = (uint64_t)1469598103934665603u;
	auto mix = [&](unsigned char const * bytes, size_t count) {
		for (size_t i = 0; i < count; i++) {
			hash ^= bytes[i];
			hash *= (uint64_t)1099511628211u;
		}
	};
	int cells = Tile_Cells(data);
	mix(data, 16 + 4 * (size_t)cells);
	int const * offsets = (int const *)(data + 16);
	for (int i = 0; i < cells; i++) {
		if (offsets[i] > 0) mix(data + offsets[i], 52);
	}
	return(hash);
}

void * RA2_HiDPI_Begin_Tiles(unsigned char const * original, size_t original_size, int scale)
{
	if (original_size < 16 || Tile_Cells(original) == 0) return(NULL);
	int cells = Tile_Cells(original);
	if (16 + 4 * (size_t)cells > original_size) return(NULL);
	int const * offsets = (int const *)(original + 16);
	for (int i = 0; i < cells; i++) {
		if (offsets[i] < 0 || (size_t)offsets[i] + 52 > original_size) return(NULL);
	}
	if (scale < 2 || scale > 4) return(NULL);
	Scaled_Tile_Set & set = ScaledTileSets[scale][Tile_Set_Key(original)];
	set.Scale = scale;
	set.BlockWidth = ((int const *)original)[2];
	set.BlockHeight = ((int const *)original)[3];
	set.Tiles.clear();
	TileSetLookup[scale].clear();
	return(&set);
}

void RA2_HiDPI_Add_Tile(void * handle, int offset, unsigned char const * diamond, unsigned char const * extra, size_t extra_size)
{
	if (handle == NULL) return;
	Scaled_Tile_Set & set = *(Scaled_Tile_Set *)handle;
	Scaled_Tile & tile = set.Tiles[offset];
	tile.Diamond.assign(diamond, diamond + (size_t)set.BlockWidth * set.BlockHeight * set.Scale * set.Scale);
	if (extra != NULL) tile.Extra.assign(extra, extra + extra_size);
}

static Scaled_Tile_Set const * Find_Tile_Set(void const * data, int scale)
{
	if (scale < 2 || scale > 4 || ScaledTileSets[scale].empty() || data == NULL) return(NULL);
	auto found = TileSetLookup[scale].find(data);
	if (found != TileSetLookup[scale].end()) return(found->second);
	Scaled_Tile_Set const * set = NULL;
	if (Tile_Cells((unsigned char const *)data) != 0) {
		auto entry = ScaledTileSets[scale].find(Tile_Set_Key((unsigned char const *)data));
		if (entry != ScaledTileSets[scale].end()) set = &entry->second;
	}
	TileSetLookup[scale][data] = set;
	return(set);
}

// Steps through the depth or shroud buffer from a game pixel as the tile drawing does.
template<class B>
class Ring_Cursor
{
	public:
		Ring_Cursor(B * buffer, int x, int y) : Buffer(buffer), At(0)
		{
			if (buffer != NULL) At = buffer->Get_Buffer_Offset(Point2D(x, y));
		}
		unsigned short Read(int column) const
		{
			if (Buffer == NULL) return(0);
			PtrUInt at = Buffer->Wrap_Overflow(At + 2 * column);
			return(RA2_HiDPI_Access::Inside(Buffer, at) ? *(unsigned short *)at : 0);
		}
		void Next_Row(void)
		{
			if (Buffer != NULL) At = Buffer->Wrap_Overflow(At + 2 * Buffer->Get_Buffer_Width());
		}
	private:
		B * Buffer;
		PtrUInt At;
};

struct Tile_Paint {
	DSurface * Dest;
	int Scale;
	unsigned short const * Translate;
	unsigned short const * Light;
	bool UseZ;
	unsigned short BaseDepth;
	int TacticalY;
};

// Redraws the game pixels of `area` (tile coordinates `origin`) that the tile wrote. `source`
// and `depth` give the game-sized pixel and depth at a tile position, -1 where the tile has none.
template<class SourceFn, class DepthFn>
static void Paint_Tile_Area(Tile_Paint const & paint, Rect const & area, Point2D origin, unsigned char const * art, int art_width, bool transparent, SourceFn source, DepthFn depth)
{
	int s = paint.Scale;
	Ring_Cursor<ZBuffer> depth_row(paint.UseZ ? DepthBuffer : NULL, area.X, area.Y - paint.TacticalY);
	Ring_Cursor<ABuffer> alpha_row(AlphaBuffer, area.X, area.Y - paint.TacticalY);
	for (int gy = area.Y; gy < area.Y + area.Height; gy++) {
		int ty = gy - origin.Y;
		for (int gx = area.X; gx < area.X + area.Width; gx++) {
			int tx = gx - origin.X;
			int pixel = source(tx, ty);
			if (pixel < 0 || (transparent && pixel == 0)) continue;
			if (paint.UseZ) {
				int z = depth(tx, ty);
				if (z < 0 || depth_row.Read(gx - area.X) != (unsigned short)(paint.BaseDepth + z)) continue;
			}
			unsigned short light = paint.Light[alpha_row.Read(gx - area.X)];
			for (int dy = 0; dy < s; dy++) {
				unsigned char const * from = art + (size_t)(ty * s + dy) * art_width + tx * s;
				unsigned short * to = Row(*paint.Dest, gy * s + dy) + gx * s;
				for (int dx = 0; dx < s; dx++) {
					if (transparent && from[dx] == 0) continue;
					to[dx] = paint.Translate[from[dx] | light];
				}
			}
		}
		depth_row.Next_Row();
		alpha_row.Next_Row();
	}
}

void RA2_HiDPI_Draw_Tile_Detail(Surface & surface, void const * tileset, void const * tilerecord, int x, int y, Rect const & cliprect, bool use_z, unsigned int base_depth, unsigned short const * light_remap, unsigned short const * translate, int tactical_y)
{
	std::lock_guard<std::recursive_mutex> guard(Blit_Lock);
	if (surface.HiScale <= 1 || surface.Bytes_Per_Pixel() != 2) return;
	Scaled_Tile_Set const * set = Find_Tile_Set(tileset, surface.HiScale);
	if (set == NULL) return;
	unsigned char const * base = (unsigned char const *)tileset;
	unsigned char const * rec = (unsigned char const *)tilerecord;
	auto found = set->Tiles.find((int)(rec - base));
	if (found == set->Tiles.end()) return;
	Scaled_Tile const & tile = found->second;
	IsoTileRecord const * record = (IsoTileRecord const *)tilerecord;

	DSurface & dest = Scaled(surface);
	Before_Write(dest);
	Tile_Paint paint = { &dest, set->Scale, translate, light_remap, use_z && record->IsHasZData, (unsigned short)base_depth, tactical_y };
	Rect clip = Intersect(cliprect, dest.Get_Rect());

	int bw = set->BlockWidth;
	int bh = set->BlockHeight;
	std::vector<int> row_left(bh), row_start(bh + 1);
	int rx = bw / 2, rw = 0;
	row_start[0] = 0;
	for (int r = 0; r < bh; r++) {
		if (r < bh / 2) { rw += 4; rx -= 2; } else { rw -= 4; rx += 2; }
		row_left[r] = rx;
		row_start[r + 1] = row_start[r] + MAX(rw, 0);
	}
	unsigned char const * pixels = rec + 52;
	unsigned char const * zdata = record->IsHasZData ? rec + record->ZDataOffset : NULL;
	auto diamond_index = [&](int tx, int ty) -> int {
		if (ty < 0 || ty >= bh) return(-1);
		int i = tx - row_left[ty];
		if (i < 0 || row_start[ty] + i >= row_start[ty + 1]) return(-1);
		return(row_start[ty] + i);
	};
	Rect area = Intersect(Rect(x, y, bw, bh), clip);
	if (area.Is_Valid()) {
		Paint_Tile_Area(paint, area, Point2D(x, y), &tile.Diamond[0], bw * set->Scale, false,
			[&](int tx, int ty) { int i = diamond_index(tx, ty); return(i < 0 ? -1 : (int)pixels[i]); },
			[&](int tx, int ty) { int i = diamond_index(tx, ty); return(i < 0 || zdata == NULL ? -1 : (int)zdata[i]); });
	}

	if (record->IsHasExtraData && !tile.Extra.empty() && record->ExtraWidth > 0 && record->ExtraHeight > 0) {
		int ex = record->ExtraX - record->X + x;
		int ey = record->ExtraY - record->Y + y;
		int ew = record->ExtraWidth;
		int eh = record->ExtraHeight;
		unsigned char const * epixels = rec + record->ExtraOffset;
		unsigned char const * ezdata = record->IsHasZData ? rec + record->ExtraZOffset : NULL;
		Rect earea = Intersect(Rect(ex, ey, ew, eh), clip);
		if (earea.Is_Valid() && tile.Extra.size() >= (size_t)ew * eh * set->Scale * set->Scale) {
			Paint_Tile_Area(paint, earea, Point2D(ex, ey), &tile.Extra[0], ew * set->Scale, true,
				[&](int tx, int ty) { return((int)epixels[ty * ew + tx]); },
				[&](int tx, int ty) { return(ezdata == NULL ? -1 : (int)ezdata[ty * ew + tx]); });
		}
	}
	Rect touched = Intersect(Rect(x, y, bw, bh), clip);
	if (touched.Is_Valid()) New_Contents(dest, touched, true);
	if (record->IsHasExtraData) {
		touched = Intersect(Rect(record->ExtraX - record->X + x, record->ExtraY - record->Y + y, record->ExtraWidth, record->ExtraHeight), clip);
		if (touched.Is_Valid()) New_Contents(dest, touched, true);
	}
	if (dest.Is_Primary()) RA2_Video_Mark_Dirty();
}

/*
** Pre-scaled pictures. A game-sized picture surface keeps a scaled copy of its pixels beside
** it, in its own pixel format, which blits into a scaled surface draw from.
*/
struct Scaled_Picture {
	int Scale;
	int Width;
	int Height;
	int Channels;
	std::vector<unsigned char> Pixels;
};

static std::unordered_map<std::string, Scaled_Picture> ScaledPictures;
// Never destroyed: the game's own surfaces look themselves up here as the program ends.
static std::unordered_map<Surface const *, Surface_Detail> & SurfaceDetails = *new std::unordered_map<Surface const *, Surface_Detail>;

static std::string Lower_Name(char const * name)
{
	std::string text = name != NULL ? name : "";
	size_t slash = text.find_last_of("/\\");
	if (slash != std::string::npos) text = text.substr(slash + 1);
	for (char & c : text) c = (char)tolower((unsigned char)c);
	return(text);
}

void RA2_HiDPI_Register_Picture(char const * name, int scale, int width, int height, int channels, unsigned char const * pixels)
{
	Scaled_Picture & picture = ScaledPictures[Lower_Name(name)];
	picture.Scale = scale;
	picture.Width = width;
	picture.Height = height;
	picture.Channels = channels;
	picture.Pixels.assign(pixels, pixels + (size_t)width * height * channels);
}

void RA2_HiDPI_Attach_Picture(Surface * surface, char const * name)
{
	if (surface == NULL || ScaledPictures.empty()) return;
	auto found = ScaledPictures.find(Lower_Name(name));
	if (found == ScaledPictures.end()) return;
	Scaled_Picture const & picture = found->second;
	int s = picture.Scale;
	int bpp = surface->Bytes_Per_Pixel();
	int width = surface->Get_Width() * s;
	int height = surface->Get_Height() * s;
	if (s != RA2_HiDPI_Base_Scale || picture.Width != width || picture.Height < height) return;
	if ((bpp == 1) != (picture.Channels == 1)) return;
	Surface_Detail & detail = SurfaceDetails[surface];
	detail.Scale = s;
	detail.Bpp = bpp;
	detail.Pitch = width * bpp;
	detail.Pixels.resize((size_t)detail.Pitch * height);
	for (int y = 0; y < height; y++) {
		unsigned char const * in = &picture.Pixels[(size_t)y * picture.Width * picture.Channels];
		unsigned char * out = &detail.Pixels[(size_t)y * detail.Pitch];
		if (bpp == 1) {
			memcpy(out, in, (size_t)width);
		} else {
			for (int x = 0; x < width; x++) {
				((unsigned short *)out)[x] = (unsigned short)DSurface::Build_Hicolor_Pixel(in[x * 3], in[x * 3 + 1], in[x * 3 + 2]);
			}
		}
	}
}

void RA2_HiDPI_Convert_Picture(Surface const * from, Surface * to, unsigned short const * hicolor, unsigned char const * bytes)
{
	auto found = SurfaceDetails.find(from);
	if (found == SurfaceDetails.end() || found->second.Bpp != 1) return;
	Surface_Detail source = found->second;
	Surface_Detail & detail = SurfaceDetails[to];
	int width = source.Pitch;
	int height = (int)(source.Pixels.size() / width);
	detail.Scale = source.Scale;
	detail.Bpp = hicolor != NULL ? 2 : 1;
	detail.Pitch = width * detail.Bpp;
	detail.Pixels.resize((size_t)detail.Pitch * height);
	for (size_t i = 0; i < (size_t)width * height; i++) {
		unsigned char index = source.Pixels[i];
		if (hicolor != NULL) {
			((unsigned short *)&detail.Pixels[0])[i] = hicolor[index];
		} else {
			detail.Pixels[i] = bytes[index];
		}
	}
}

void RA2_HiDPI_Forget_Surface(Surface const * surface)
{
	if (!SurfaceDetails.empty()) SurfaceDetails.erase(surface);
}

static Surface_Detail const * Find_Detail(Surface const & surface, int scale, int bpp)
{
	if (SurfaceDetails.empty()) return(NULL);
	auto found = SurfaceDetails.find(&surface);
	if (found == SurfaceDetails.end() || found->second.Scale != scale || found->second.Bpp != bpp) return(NULL);
	return(&found->second);
}
