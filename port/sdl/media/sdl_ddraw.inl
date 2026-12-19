// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

// Video mode services of the SDL build, included by src/ddraw.cpp. The display is an SDL window
// presenting a 16-bit RGB565 frame scaled to fit; any mode the game asks for is accepted.

#include "media/sdl_media.h"

void Process_DD_Result(HRESULT result, int display_ok_msg)
{
	if (result == 0) {
		if (display_ok_msg) {
			RA2_Message_Box(MainWindow, "Direct Draw operation processed without error", "Note", MB_OK);
		}
		return;
	}

	if (DirectDrawErrorHandler) {
		DirectDrawErrorHandler(result);
		return;
	}

	char str[80];
	sprintf(str, "Video error code = %08X", (unsigned)result);
	RA2_Message_Box(MainWindow, str, "Video", MB_ICONEXCLAMATION|MB_OK);
}

void Prep_Direct_Draw(void)
{
	DebugString("Prep direct draw.\n");
}

void Destroy_Direct_Draw(void)
{
}

DWORD GetVideoMemory(void)
{
	return(256u << 20);
}

bool Set_Video_Mode(HWND , int w, int h, int bits_per_pixel)
{
	DebugString("SetDisplayMode: %dx%dx%d\n", w, h, bits_per_pixel);
	if (!RA2_Video_Set_Mode(w, h, bits_per_pixel)) {
		DebugString("SetDisplayMode failed\n");
		return(false);
	}

	VideoModeWidth = w;
	VideoModeHeight = h;
	VideoModeBitsPerPixel = bits_per_pixel;

	Check_Overlapped_Blit_Capability();
	DebugString("Display mode set\n");
	return(true);
}

void Reset_Video_Mode(void)
{
	RA2_Video_Reset_Mode();
	VideoModeWidth = 0;
	VideoModeHeight = 0;
	VideoModeBitsPerPixel = 0;
}

unsigned int Get_Free_Video_Memory(void)
{
	return(256u << 20);
}

unsigned Get_Video_Hardware_Capabilities(void)
{
	return(VIDEO_NO_HARDWARE_ASSIST);
}

void Wait_Vert_Blank(void)
{
}

void Set_Palette(void const * palette)
{
	if (&CurrentPalette[0] != palette) {
		memmove(CurrentPalette, palette, sizeof(CurrentPalette));
	}
	RA2_Video_Set_Palette(CurrentPalette);
}

void Wait_Blit(void)
{
}

int __cdecl CompareModes(const void *p1, const void *p2)
{
	int w1 = *((int *)p1);
	int h1 = *((int *)p1 + 1);
	int w2 = *((int *)p2);
	int h2 = *((int *)p2 + 1);

	if (w1 < w2) return(-1);
	if (w2 < w1) return(1);

	if (h1 < h2) return(-1);
	if (h2 < h1) return(1);

	return(0);
}

int * EnumDisplayModes(DWORD minw, DWORD minh, DWORD maxw, DWORD maxh, DWORD bitdepth)
{
	static int const _modes[][2] = {
		{640, 480}, {800, 600}, {1024, 768}, {1152, 864}, {1280, 720}, {1280, 800}, {1280, 960},
		{1280, 1024}, {1366, 768}, {1440, 900}, {1600, 900}, {1600, 1200}, {1680, 1050},
		{1920, 1080}, {1920, 1200}, {2560, 1440}
	};
	int const total = sizeof(_modes) / sizeof(_modes[0]);

	if (bitdepth != 16 && bitdepth != 8) return(NULL);

	int * list = new int[2 * total + 1];
	int count = 0;
	for (int i = 0; i < total; i++) {
		DWORD w = (DWORD)_modes[i][0];
		DWORD h = (DWORD)_modes[i][1];
		if (w >= minw && h >= minh && w <= maxw && h <= maxh) {
			list[count * 2] = (int)w;
			list[count * 2 + 1] = (int)h;
			count++;
		}
	}
	list[count * 2] = 0;
	if (count == 0) {
		delete [] list;
		return(NULL);
	}
	qsort(list, count, sizeof(int) + sizeof(int), CompareModes);
	return(list);
}
