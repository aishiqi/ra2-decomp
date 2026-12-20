// SPDX-License-Identifier: MIT
// Fullscreen 1:1 pixel test: a checkerboard of NxN-pixel blocks (--block=N, default 1) drawn one
// texel per screen pixel. The display switches to its native mode unless --desktop is given.
// Esc, Q, a click or a key quits; the display mode is restored on exit.

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int Block = 1;

static Uint32 Expected(int x, int y)
{
	return(((x / Block + y / Block) & 1) ? 0xFFFFFFFFu : 0xFF000000u);
}

// The display's largest mode at its highest refresh rate.
static int Native_Mode(int display, SDL_DisplayMode * best)
{
	int found = 0;
	for (int i = 0; i < SDL_GetNumDisplayModes(display); i++) {
		SDL_DisplayMode m;
		if (SDL_GetDisplayMode(display, i, &m) != 0) continue;
		long area = (long)m.w * m.h, best_area = found ? (long)best->w * best->h : -1;
		if (!found || area > best_area || (area == best_area && m.refresh_rate > best->refresh_rate)) {
			*best = m;
			found = 1;
		}
	}
	return(found);
}

int main(int argc, char ** argv)
{
	int desktop = 0;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--desktop") == 0) desktop = 1;
		if (strncmp(argv[i], "--block=", 8) == 0) Block = atoi(argv[i] + 8) < 1 ? 1 : atoi(argv[i] + 8);
	}
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
	if (SDL_Init(SDL_INIT_VIDEO) != 0) {
		fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
		return(1);
	}

	SDL_DisplayMode current;
	SDL_GetDesktopDisplayMode(0, &current);
	fprintf(stderr, "desktop mode %dx%d @%d Hz\n", current.w, current.h, current.refresh_rate);

	Uint32 flags = SDL_WINDOW_ALLOW_HIGHDPI | (desktop ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
	SDL_Window * window = SDL_CreateWindow("Checkerboard", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, current.w, current.h, flags);
	if (window == NULL) {
		fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
		return(1);
	}
	if (!desktop) {
		SDL_DisplayMode native;
		if (Native_Mode(0, &native)) {
			SDL_SetWindowDisplayMode(window, &native);
			fprintf(stderr, "switching to native mode %dx%d @%d Hz\n", native.w, native.h, native.refresh_rate);
		}
		if (SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN) != 0) {
			fprintf(stderr, "native fullscreen failed (%s); using the desktop mode\n", SDL_GetError());
			SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP);
		}
	}

	SDL_Renderer * renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if (renderer == NULL) {
		fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
		return(1);
	}
	SDL_ShowCursor(SDL_DISABLE);

	// Settle the fullscreen transition before reading the drawable size.
	for (int i = 0; i < 30; i++) {
		SDL_Event e;
		while (SDL_PollEvent(&e)) {}
		SDL_RenderClear(renderer);
		SDL_RenderPresent(renderer);
	}

	int width = 0, height = 0, points_w = 0, points_h = 0;
	SDL_GetRendererOutputSize(renderer, &width, &height);
	SDL_GetWindowSize(window, &points_w, &points_h);
	SDL_GetWindowDisplayMode(window, &current);
	fprintf(stderr, "blocks of %dx%d pixels\n", Block, Block);
	fprintf(stderr, "window %dx%d points, drawing %dx%d pixels, display mode %dx%d @%d Hz\n",
		points_w, points_h, width, height, current.w, current.h, current.refresh_rate);

	SDL_Texture * texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width, height);
	SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest);
	void * texels;
	int pitch;
	SDL_LockTexture(texture, NULL, &texels, &pitch);
	for (int y = 0; y < height; y++) {
		Uint32 * row = (Uint32 *)((char *)texels + (size_t)y * pitch);
		for (int x = 0; x < width; x++) row[x] = Expected(x, y);
	}
	SDL_UnlockTexture(texture);

	// Draw once and read the frame back to confirm every texel landed on its own pixel.
	SDL_RenderClear(renderer);
	SDL_RenderCopy(renderer, texture, NULL, NULL);
	Uint32 * frame = (Uint32 *)malloc((size_t)width * height * 4);
	if (frame != NULL && SDL_RenderReadPixels(renderer, NULL, SDL_PIXELFORMAT_ARGB8888, frame, width * 4) == 0) {
		long wrong = 0;
		for (int y = 0; y < height; y++) {
			for (int x = 0; x < width; x++) wrong += frame[(size_t)y * width + x] != Expected(x, y);
		}
		fprintf(stderr, "read back %dx%d: %ld of %ld pixels differ from the pattern\n", width, height, wrong, (long)width * height);
	}
	free(frame);
	SDL_RenderPresent(renderer);
	if (width != current.w || height != current.h) {
		fprintf(stderr, "note: %dx%d drawn pixels != %dx%d display mode, so macOS rescales the picture\n", width, height, current.w, current.h);
	}

	for (int running = 1; running;) {
		SDL_Event e;
		while (SDL_PollEvent(&e)) {
			if (e.type == SDL_QUIT || e.type == SDL_KEYDOWN || e.type == SDL_MOUSEBUTTONDOWN) running = 0;
		}
		SDL_RenderClear(renderer);
		SDL_RenderCopy(renderer, texture, NULL, NULL);
		SDL_RenderPresent(renderer);
	}

	SDL_DestroyTexture(texture);
	SDL_DestroyRenderer(renderer);
	SDL_DestroyWindow(window);
	SDL_Quit();
	return(0);
}
