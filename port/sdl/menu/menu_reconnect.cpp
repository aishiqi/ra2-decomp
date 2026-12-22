// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

// The screen shown over a network battle while another player does not answer.

#include "menu_api.h"
#include "menu_dialog.h"

#include "_surface.h"
#include "dsurface.h"
#include "globals.h"
#include "session.h"
#include "stringtable.h"
#include "wwmouse.h"

#include <string.h>

enum {
	ID_LEAVE = 2,
	ID_TIME = 0x650,
	ID_LIST = 0x651,
	ID_BAR = 0x648,
};

static int const NameButtons[MAX_PLAYERS] = { 0x640, 0x642, 0x641, 0x643, 0x644, 0x645, 0x646, 0x647 };

static RA2MenuDialog * Dialog = NULL;
static int Percent[MAX_PLAYERS];
static bool WasTactical = false;
static bool WasCaptured = false;

static wchar_t const * Text(char const * label)
{
	return StringTable::LoadString(label, NULL, __FILE__, __LINE__);
}

static void Draw_Bars(RA2MenuDialog & dialog, Surface & surface, void *)
{
	for (int i = 0; i < Session.Players.Count() && i < MAX_PLAYERS; i++) {
		RA2MenuControl * control = dialog.Control(ID_BAR + i);
		if (control == NULL) continue;
		Rect bar = control->Area;
		int color = Percent[i] > 80 ? DSurface::Build_Hicolor_Pixel(0, 200, 0) :
			Percent[i] > 60 ? DSurface::Build_Hicolor_Pixel(200, 200, 0) : DSurface::Build_Hicolor_Pixel(200, 0, 0);
		surface.Draw_Rect(surface.Get_Rect(), bar, DSurface::Build_Hicolor_Pixel(200, 200, 200));
		int width = (bar.Width - 4) * Percent[i] / 100;
		surface.Fill_Rect(surface.Get_Rect(), Rect(bar.X + 2, bar.Y + 2, width < 2 ? 2 : width, bar.Height - 4), color);
	}
}

// Adds one message to the screen's list, broken at spaces to the list's width.
void _DrawMessage(int, const wchar_t * message, HWND)
{
	if (Dialog == NULL) return;
	int const limit = 70;
	do {
		wchar_t line[limit + 1];
		int length = 0;
		int space = 0;
		while (message[length] && length < limit) {
			if (message[length] == L' ') space = length;
			line[length] = message[length];
			length++;
		}
		if (message[length] && space > 0) length = space;
		line[length] = 0;
		Dialog->List_Add(ID_LIST, line);
		message += length;
		while (*message == L' ') message++;
	} while (*message);
	RA2MenuControl * list = Dialog->Control(ID_LIST);
	int hidden = Dialog->List_Count(ID_LIST) - list->Visible_Rows();
	list->TopIndex = hidden > 0 ? hidden : 0;
}

static void Open(wchar_t const * waiting_for)
{
	WasCaptured = MouseCursor->Is_Captured();
	if (WasCaptured) MouseCursor->Release_Mouse();

	// The dialog returns the battlefield to the screen's size, which it does only while a battle shows.
	Dialog = new RA2MenuDialog(0xEA);
	WasTactical = TacticalActive;
	TacticalActive = false;
	Dialog->Draw_Callback = Draw_Bars;
	for (int i = 0; i < MAX_PLAYERS; i++) {
		bool present = i < Session.Players.Count();
		Dialog->Show(NameButtons[i], present);
		Dialog->Show(ID_BAR + i, false);
		if (present) Dialog->Set_Text(NameButtons[i], Session.Players[i]->Name);
	}

	wchar_t line[512];
	if (waiting_for != NULL) {
		swprintf(line, Text("TXT_RECONNECTING_TO"), waiting_for);
		_DrawMessage(-1, line, NULL);
		swprintf(line, L"%s %s", Text("TXT_RECONNECT_HELP2"), Text("TXT_RECONNECT_HELP4"));
		_DrawMessage(-1, line, NULL);
		_DrawMessage(-1, Text("TXT_RECONNECT_HELP5"), NULL);
		_DrawMessage(-1, Text("TXT_RECONNECT_HELP1"), NULL);
	} else {
		_DrawMessage(-1, Text("TXT_WAITING_FOR_CONNECTIONS"), NULL);
	}
}

int RA2Menu_Reconnect(bool fresh, int seconds, wchar_t const * waiting_for, int const * percent, int * kick)
{
	if (fresh) RA2Menu_Reconnect_Close();
	if (Dialog == NULL) Open(waiting_for);

	memcpy(Percent, percent, Session.Players.Count() * sizeof(int));
	wchar_t line[128];
	swprintf(line, Text("TXT_TIME_ALLOWED"), seconds);
	Dialog->Set_Text(ID_TIME, line);

	int id = Dialog->Process();
	for (int i = 1; i < Session.Players.Count(); i++) {
		if (id == NameButtons[i]) *kick = i;
	}
	return id == ID_LEAVE || Dialog->Quit_Requested();
}

void RA2Menu_Reconnect_Close(void)
{
	if (Dialog == NULL) return;
	TacticalActive = WasTactical;
	delete Dialog;
	Dialog = NULL;
	if (WasCaptured) MouseCursor->Capture_Mouse();
}
