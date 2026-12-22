// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include "menu_api.h"
#include "menu_dialog.h"
#include "ra2_sdl.h"

#include "_keyboar.h"
#include "_rules.h"
#include "_surface.h"
#include "_xmouse.h"
#include "campaign.h"
#include "cd.h"
#include "globals.h"
#include "goptions.h"
#include "init.h"
#include "keyboard.h"
#include "loaddlg.h"
#include "msgbox.h"
#include "options.h"
#include "rndstraw.h"
#include "rules.h"
#include "scenario.h"
#include "stringtable.h"
#include "version.h"
#include "voc.h"
#include "media/sdl_media.h"
#include "net/internet_transport.h"

#include <stdio.h>
#include <string.h>

extern char const * DAT_00822774[3];
extern const char * DAT_00825C68;
extern const char * DAT_00825C6C;
extern const char * DAT_00825C70;
extern unsigned char DAT_00A8F7AD;
extern bool GameActive;
void FUN_0072D9A0(void);
void FUN_0072DAA0(void);

namespace UI { bool Updated(void); }

bool RA2_Skirmish_Pending(void);
bool RA2_Lan_Pending(void);
void RA2_Replay_Menu(void);
void RA2Menu_Score_Init(RA2MenuDialog & dialog);

int RA2Menu_Main_Menu(bool (*cheat_key)(char chr))
{
	RA2_Replay_Menu();
	if (RA2_Skirmish_Pending()) {
		return 1;
	}
	if (RA2_Lan_Pending()) {
		return 3;
	}
	int retval = 0x12;
	RA2MenuDialog dialog(0xE2);
	if (!dialog.Is_Valid()) {
		return 7;
	}

	wchar_t text[128];
	swprintf(text, L"%s %S", StringTable::LoadString("GUI:Version", NULL, __FILE__, __LINE__), VerNum.Version_Name());
	dialog.Set_Text(0x71D, text);

	do {
		int id = dialog.Process();
		if (dialog.Quit_Requested()) {
			retval = 7;
			break;
		}
		switch (id) {
			case 0x683: retval = 1; break;
			// Internet play is the network lobby, reached through the game server.
			case 0x684:
				if (RA2_Internet_Select(true)) {
					retval = 3;
				} else {
					WWMessageBox().Process(L"No game server is set.\n\nAdd Server=address to the [Internet] section of RA2MD.INI.", StringTable::LoadString("TXT_OK", NULL, __FILE__, __LINE__), NULL, NULL);
				}
				break;
			case 0x578: RA2_Internet_Select(false); retval = 3; break;
			case 0x686: retval = 4; break;
			case 0x55C: retval = 5; break;
			case 0x3EE: retval = 6; break;
		}
		int key = dialog.Last_Key();
		if (key != 0 && (key & 0x800) == 0 && (key & KN_BUTTON) == 0 && cheat_key != NULL) {
			if (cheat_key((char)Keyboard->To_ASCII((KeyNumType)key))) {
				VocClass::PlayGlobal(Rule->OptionsChanged, 1.0f, 0x2000);
			}
		}
	} while (retval == 0x12);

	SYSTEMTIME t;
	GetSystemTime(&t);
	CryptRandom.Seed_Byte(t.wMilliseconds);
	return retval;
}

static void Set_Difficulty_Label(RA2MenuDialog & dialog)
{
	int pos = dialog.Slider_Get_Pos(0x50F);
	if (pos < 0) pos = 0;
	if (pos > 2) pos = 2;
	dialog.Set_Text(0x670, StringTable::LoadString(DAT_00822774[pos], NULL, __FILE__, __LINE__));
}

int RA2Menu_Choose_Campaign(void)
{
	int choice = -1;
	bool done = false;

	if (Campaigns.Count() == 0) {
		Init_Campaigns();
		if (Campaigns.Count() == 0) {
			return -1;
		}
	}

	FUN_0072D9A0();
	{
		RA2MenuDialog dialog(0x94);
		if (!dialog.Is_Valid()) {
			FUN_0072DAA0();
			return -1;
		}

		if (DAT_00A8F7AD) {
			for (int index = 0; index < Campaigns.Count(); index++) {
				wchar_t name[128];
				swprintf(name, L"%s", Campaigns[index]->Description);
				dialog.List_Add(0x455, name, index);
			}
			dialog.List_Set_Sel(0x455, 0);
		} else {
			dialog.Show(0x455, false);
			dialog.Show(0x40E, false);
			dialog.Enable(0x40E, false);
		}
		dialog.Slider_Set_Range(0x50F, 0, 2);
		dialog.Slider_Set_Pos(0x50F, Options.Difficulty);
		Set_Difficulty_Label(dialog);

		int allied = VocClass::FindIndex("AlliedCampaignSelect");
		int soviet = VocClass::FindIndex("SovietCampaignSelect");
		int boot = VocClass::FindIndex("BootCampSelect");

		while (!done) {
			int id = dialog.Process();
			if (dialog.Quit_Requested()) break;
			int voice = -1;
			switch (id) {
				case 0x50F:
					Set_Difficulty_Label(dialog);
					break;
				case 0x686:
					choice = -1;
					done = true;
					break;
				case 0x40E:
					choice = dialog.List_Get_Sel(0x455);
					done = true;
					break;
			}
			if (!done) {
				if (dialog.Was_Clicked(0x6EA)) {
					choice = CampaignClass::From_Name(DAT_00825C68);
					voice = allied;
					done = true;
				} else if (dialog.Was_Clicked(0x6EC)) {
					choice = CampaignClass::From_Name(DAT_00825C6C);
					voice = soviet;
					done = true;
				} else if (dialog.Was_Clicked(0x6EB)) {
					choice = CampaignClass::From_Name(DAT_00825C70);
					voice = boot;
					done = true;
				}
				if (done) {
					ScenarioClass::WasGameSaved = false;
					VocClass::PlayGlobal(Rule->GUIMainButtonSound, 1.0f, 0x2000);
					if (voice != -1) VocClass::PlayGlobal(voice, 1.0f, 0x2000);
				}
			}
			if (done && id != 0x686) {
				Options.Difficulty = dialog.Slider_Get_Pos(0x50F);
			}
		}
	}
	FUN_0072DAA0();
	return choice;
}

void RA2Menu_Version_Dialog(void)
{
	RA2MenuDialog dialog(0xD4);
	if (!dialog.Is_Valid()) return;

	wchar_t line[256];
	dialog.List_Add(0x5B5, StringTable::LoadString("TXT_SHORT_TITLE", NULL, __FILE__, __LINE__));
	swprintf(line, L"Version %S", Version_Name());
	dialog.List_Add(0x5B5, line);
	swprintf(line, L"Internal Version %S", VerNum.Version_Name());
	dialog.List_Add(0x5B5, line);

	for (;;) {
		int id = dialog.Process();
		if (dialog.Quit_Requested() || id == IDOK || id == IDCANCEL) break;
	}
}

int __fastcall FUN_0060D380(int resource, DLGPROC proc, bool focus)
{
	if (resource == 0x129) {
		return -1;
	}
	if (resource == 0x100 && RA2_Skirmish_Pending()) {
		return 0xB;
	}
	RA2MenuDialog dialog(resource);
	if (!dialog.Is_Valid()) {
		return 0x12;
	}
	if (resource == 0x100) {
		dialog.Enable(0x689, LoadOptionsClass().Files_Present());
	}
	if (resource == 0x108) {
		RA2Menu_Score_Init(dialog);
	}
	for (;;) {
		int id = dialog.Process();
		if (dialog.Quit_Requested()) return 7;
		if (resource == 0x100) {
			switch (id) {
				case 0x686: return 0x12;
				case 0x579: return 0xB;
				case 0x688: return 8;
				case 0x689: return 9;
				case 0x68A: return 10;
			}
		} else if (resource == 0x101) {
			switch (id) {
				case 0x68D: return 0xD;
				case 0x68E: return 0xE;
				case 0x68F: return 0xF;
				case 0x686: return 0x12;
			}
		} else if (id != 0) {
			return id;
		}
	}
}

int WWMessageBox::Process(wchar_t const * msg, wchar_t const * b1txt, wchar_t const * b2txt, wchar_t const * b3txt, bool preserve)
{
	bool has1 = (b1txt != NULL && b1txt[0] != L'\0');
	bool has2 = (b2txt != NULL && b2txt[0] != L'\0');
	bool has3 = (b3txt != NULL && b3txt[0] != L'\0');

	int id = 0xCE;
	if (has3) {
		id = 0x121;
	} else if (has2) {
		id = 0x120;
	}

	if (AlternateSurface == NULL || RA2Menu_Find_Template(id) == NULL) {
		RA2_Message_Box_Wide(NULL, msg != NULL ? msg : L"", Caption, has2 ? 1 : 0);
		return 0;
	}

	if (SDL_getenv("RA2_TRACE_MENU") != NULL && msg != NULL) {
		fprintf(stderr, "[menu] message: ");
		for (int i = 0; msg[i] != 0; i++) fputc(msg[i] < 128 ? (char)msg[i] : '?', stderr);
		fputc('\n', stderr);
	}
	int mousestate = MouseCursor->Get_Mouse_State();
	RA2MenuDialog dialog(id);
	dialog.Set_Text(0x5B0, msg);
	if (has1) dialog.Set_Text(0x5AE, b1txt);
	if (has2) dialog.Set_Text(2, b2txt);
	if (has3) dialog.Set_Text(0x5AF, b3txt);

	int retval = -1;
	if (has1 || has2 || has3) {
		while (MouseCursor->Get_Mouse_State()) {
			MouseCursor->Show_Mouse();
		}
		while (retval < 0) {
			int pressed = dialog.Process();
			if (dialog.Quit_Requested()) break;
			switch (pressed) {
				case 1:
				case 2:
					retval = 1;
					break;
				case 0x5AE:
					retval = 0;
					break;
				case 0x5AF:
					retval = 2;
					break;
			}
		}
	} else {
		dialog.Render();
		retval = 0;
	}

	while (mousestate < MouseCursor->Get_Mouse_State()) {
		MouseCursor->Hide_Mouse();
	}
	return retval;
}
