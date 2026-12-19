// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

// The game-setup combo helpers, working on an SDL shell dialog passed as the dialog handle.

#include "menu_dialog.h"
#include "menu_game.h"

#include "houstype.h"
#include "multiplayer.h"
#include "session.h"
#include "stringtable.h"

struct GDColorEntry { wchar_t const * Abbrev; int Value; int Owner; };
struct GDNameEntry { char const * Name; int Value; int Owner; };
struct GDLetterEntry { void const * Text; int Value; int Owner; };
extern GDColorEntry DAT_008B4038[9];
extern GDNameEntry DAT_008B3F30[9];
extern GDLetterEntry DAT_008B3FC0[5];
extern NodeNameType * LobbyObserverEntry;
extern char DAT_00822BF8[];

int __fastcall FUN_004E37D0(int side);
int __fastcall FUN_004E3830(int id);
int __fastcall FUN_004E41D0(int side);
int __fastcall FUN_004E4230(int id);
int __fastcall FUN_004E4E60(int slot);
int __fastcall FUN_004E4EC0(int id);
int __fastcall FUN_004E5000(int id);
int __fastcall FUN_004E5940(int slot);
int __fastcall FUN_004E59A0(int id);
int __fastcall Combo_Color(int id);
MultiplayerGameMode * Get_Current_Game_Mode(void);

static wchar_t const * Text(char const * label)
{
	return StringTable::LoadString(label, NULL, __FILE__, __LINE__);
}

static bool Is_Observer_Slot(int slot)
{
	return (Session.Type == GAME_IPX || Session.Type == GAME_INTERNET) && (Session.Slots[slot] == LobbyObserverEntry || Session.Slots[slot]->Slot.SpectatorFlag == -1);
}

static void Select_Data(RA2MenuDialog * dialog, int id, int wanted)
{
	for (int i = 0; i < dialog->List_Count(id); i++) {
		if ((int)dialog->List_Data(id, i) == wanted) {
			dialog->List_Set_Sel(id, i);
			break;
		}
	}
}

static int Selected_Data(RA2MenuDialog * dialog, int id, int index)
{
	if (index == -1) {
		index = dialog->List_Get_Sel(id);
	}
	if (index < 0 || index >= dialog->List_Count(id)) {
		return -1;
	}
	return (int)dialog->List_Data(id, index);
}

void __fastcall Set_Player_Ping(HWND dialog, int side, int flag)
{
}

void __fastcall FUN_004E3690(HWND dialog, int side)
{
}

void __fastcall Fill_Side_Combos(HWND window)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	for (int slot = 0; slot < 8; slot++) {
		int id = FUN_004E37D0(slot);
		bool hidden = dialog->Control(id) != NULL && !dialog->Control(id)->IsVisible;
		dialog->List_Clear(id);
		dialog->List_Add(id, Text("GUI:RandomEx"), -2);
		for (int i = 0; i < HouseTypes.Count(); i++) {
			HouseTypeClass * type = HouseTypes[i];
			if (type && type->IsMultiplay && type->House > -3 && type->House <= 9 && *type->UIName) {
				dialog->List_Add(id, type->UIName, type->House);
			}
		}
		dialog->List_Set_Sel(id, 0);
		if (hidden) dialog->Show(id, false);
	}
}

void __fastcall FUN_004E3F70(HWND window, int combo, int wanted)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	Select_Data(dialog, combo, wanted);
}

int __fastcall FUN_004E4170(HWND window, int combo, int selection)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	selection = dialog ? Selected_Data(dialog, combo, selection) : -2;
	if (selection < -3 || selection > 9) {
		if (Session.MPGameMode) {
			selection = Session.MPGameMode->vt_entry_28();
		} else {
			selection = -2;
		}
	}
	return selection;
}

static void Fill_Color_Combo(RA2MenuDialog * dialog, int id)
{
	int keep = dialog->List_Count(id) > 0 ? Selected_Data(dialog, id, -1) : -2;
	dialog->List_Clear(id);
	dialog->List_Add(id, Text("GUI:RandomAsSymbols"), -2);
	int owner = FUN_004E4230(id);
	int selected = 0;
	for (int i = 0; i < 8; i++) {
		bool mine = DAT_008B4038[i].Owner == owner;
		if (mine || DAT_008B4038[i].Owner == -1) {
			int index = dialog->List_Add(id, DAT_008B4038[i].Abbrev ? DAT_008B4038[i].Abbrev : L"", i);
			if (mine) selected = index;
		}
	}
	(void)keep;
	dialog->List_Set_Sel(id, selected);
}

void __fastcall FUN_004E4820(HWND window)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	for (int i = 0; i < 8; i++) {
		int id = FUN_004E41D0(i);
		if (Is_Observer_Slot(i)) {
			dialog->List_Clear(id);
			dialog->List_Add(id, Text("GUI:RandomAsSymbols"), -2);
			dialog->List_Set_Sel(id, 0);
		} else {
			Fill_Color_Combo(dialog, id);
		}
	}
}

void __fastcall FUN_004E49A0(HWND window, int id, int wanted)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	int owned = Combo_Color(id);
	if (owned != -1) {
		DAT_008B4038[owned].Owner = -1;
	}
	for (int i = 0; i < dialog->List_Count(id); i++) {
		int data = (int)dialog->List_Data(id, i);
		if (data == wanted) {
			dialog->List_Set_Sel(id, i);
			if (data != -2) {
				DAT_008B4038[data].Owner = FUN_004E4230(id);
			}
			break;
		}
	}
	FUN_004E4820(window);
}

void __fastcall FUN_004E4C20(HWND window, int id)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	int owned = Combo_Color(id);
	if (owned != -1) {
		DAT_008B4038[owned].Owner = -1;
	}
	int data = Selected_Data(dialog, id, -1);
	if (data >= 0) {
		DAT_008B4038[data].Owner = FUN_004E4230(id);
	}
	FUN_004E4820(window);
}

int __fastcall FUN_004E4E20(HWND window, int id, int index)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	return dialog ? Selected_Data(dialog, id, index) : -2;
}

static void Fill_Start_Combo(RA2MenuDialog * dialog, int id)
{
	dialog->List_Clear(id);
	dialog->List_Add(id, Text("GUI:RandomAsSymbols"), -2);
	int owner = FUN_004E4EC0(id);
	int selected = 0;
	for (int i = 0; i < 8; i++) {
		bool mine = DAT_008B3F30[i].Owner == owner;
		if (mine || DAT_008B3F30[i].Owner == -1) {
			wchar_t name[16];
			swprintf(name, L"%S", DAT_008B3F30[i].Name ? DAT_008B3F30[i].Name : "");
			int index = dialog->List_Add(id, name, i);
			if (mine) selected = index;
		}
	}
	dialog->List_Set_Sel(id, selected);
}

void __fastcall FUN_004E5310(HWND window)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	for (int i = 0; i < 8; i++) {
		int id = FUN_004E4E60(i);
		if (Is_Observer_Slot(i)) {
			dialog->List_Clear(id);
			dialog->List_Add(id, Text("GUI:RandomAsSymbols"), -2);
			dialog->List_Set_Sel(id, 0);
		} else {
			Fill_Start_Combo(dialog, id);
		}
	}
}

void __fastcall Select_Start_Combo(HWND window, int id, int wanted)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	int owned = FUN_004E5000(id);
	if (owned != -1) {
		DAT_008B3F30[owned].Owner = -1;
	}
	for (int i = 0; i < dialog->List_Count(id); i++) {
		int data = (int)dialog->List_Data(id, i);
		if (data == wanted) {
			dialog->List_Set_Sel(id, i);
			if (data != -2) {
				DAT_008B3F30[data].Owner = FUN_004E4EC0(id);
			}
			break;
		}
	}
	FUN_004E5310(window);
}

void __fastcall Start_Combo_Changed(HWND window, int id)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	int owned = FUN_004E5000(id);
	if (owned != -1) {
		DAT_008B3F30[owned].Owner = -1;
	}
	int data = Selected_Data(dialog, id, -1);
	if (data >= 0) {
		DAT_008B3F30[data].Owner = FUN_004E4EC0(id);
	}
	FUN_004E5310(window);
}

int __fastcall FUN_004E5900(HWND window, int id, int index)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	return dialog ? Selected_Data(dialog, id, index) : -2;
}

void __fastcall FUN_004E5D60(HWND window)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	for (int i = 0; i < 8; i++) {
		int id = FUN_004E5940(i);
		dialog->List_Clear(id);
		if (Is_Observer_Slot(i)) {
			dialog->List_Add(id, Text(DAT_00822BF8), -2);
		} else {
			MultiplayerGameMode * mode = (Session.Type == GAME_IPX || Session.Type == GAME_INTERNET) ? Session.MPGameMode : Get_Current_Game_Mode();
			if (mode && mode->vt_entry_2C() < 0) {
				dialog->List_Add(id, Text(DAT_00822BF8), -2);
			}
			for (int k = 0; k < 4; k++) {
				dialog->List_Add(id, (wchar_t const *)DAT_008B3FC0[k].Text, k);
			}
		}
		dialog->List_Set_Sel(id, 0);
	}
}

void __fastcall FUN_004E5ED0(HWND window, int id, int wanted)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	for (int i = 0; i < dialog->List_Count(id); i++) {
		int data = (int)dialog->List_Data(id, i);
		if (data == wanted) {
			dialog->List_Set_Sel(id, i);
			if (data != -2) {
				DAT_008B3FC0[data].Owner = FUN_004E59A0(id);
			}
			break;
		}
	}
}

int __fastcall FUN_004E6030(HWND window, int id, int index)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	return dialog ? Selected_Data(dialog, id, index) : -2;
}
