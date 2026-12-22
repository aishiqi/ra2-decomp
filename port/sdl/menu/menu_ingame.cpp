// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include "menu_dialog.h"
#include "media/sdl_speed.h"

#include "_command.h"
#include "_keyboar.h"
#include "_map.h"
#include "_tooltip.h"
#include "ccfile.h"
#include "ccini.h"
#include "command.h"
#include "event.h"
#include "gamedlg.h"
#include "globals.h"
#include "goptions.h"
#include "house.h"
#include "init.h"
#include "keyboard.h"
#include "loaddlg.h"
#include "options.h"
#include "scenario.h"
#include "session.h"
#include "sounddlg.h"
#include "special.hh"
#include "stringtable.h"
#include "techno.h"
#include "theme.h"
#include "cctooltip.h"
#include "queue.h"
#include "language/language.h"
#define IDC_LOAD_GAME 1310
#define IDC_SAVE_GAME 1311
#define IDC_DELETE_GAME 1312
#define IDC_GAME_CONTROLS 1313
#define IDC_ABORT_MISSION 1314
#define IDC_GAME_SPEED_SLIDER 1321
#define IDC_GAME_SPEED_LABEL 1649
#define IDC_SCROLL_SPEED_LABEL 1650

#include <stdio.h>

extern char const * DAT_00822730[7];
extern char const * DAT_0082274C[7];
extern char const * DAT_00822768[3];
extern char const * DAT_00822774[3];
extern char const * DAT_0082A248[3];
extern char const * DAT_0082A254[3];
extern char const * DAT_0082A260[7];
extern char const * DAT_00823FD4[4];
extern bool DAT_00A8EDDC;
extern int WestwoodOnline_Tournament;
extern bool ScenarioActive;
extern bool UserInputLocked;
extern char * MissionININame;
extern char * BriefingKey;
extern wchar_t const * RestateText;
extern GameOptionsClass TempOptions;
int FUN_00407000(void);
bool __fastcall Command_Allows_Modified_Key(CommandClass const * command, int key);
bool __fastcall Command_Allows_Key(int key);
void Title_Screen_Restore(bool flag);

static void Set_Label(RA2MenuDialog & dialog, int id, char const * name)
{
	if (dialog.Control(id) != NULL) {
		dialog.Set_Text(id, StringTable::LoadString(name, NULL, __FILE__, __LINE__));
	}
}

static void Init_Slider(RA2MenuDialog & dialog, int id, int maximum, int position)
{
	dialog.Slider_Set_Range(id, 0, maximum);
	dialog.Slider_Set_Pos(id, position);
}

// Names a settings slider's position beside it.
static void Label_Setting(RA2MenuDialog & dialog, int id, bool network)
{
	int pos = dialog.Slider_Get_Pos(id);
	switch (id) {
		case 0x529:
			if (!network && pos == RA2_SPEED_120_POS) {
				dialog.Set_Text(0x671, L"120 FPS");
			} else {
				Set_Label(dialog, 0x671, DAT_00822730[pos > 6 ? 6 : pos]);
			}
			break;
		case 0x52A:
			Set_Label(dialog, 0x672, DAT_0082274C[pos]);
			break;
		case 0x52B:
			Set_Label(dialog, 0x673, DAT_00822768[pos]);
			break;
		case 0x50F:
			if (GameActive == false) Set_Label(dialog, 0x670, DAT_00822774[pos]);
			break;
	}
}

void __fastcall Restate_Mission(ScenarioClass * scen)
{
	bool started = ScenarioActive;
	ScenarioActive = false;

	CCFileClass file;
	CCINIClass ini;
	file.Close();
	file.Set_Name(MissionININame);
	if (file.Is_Available(0)) {
		ini.Load(file, false, false);
		char const * section = scen->ScenarioName;
		bool found;
		if (BriefingKey == NULL) {
			found = ini.Is_Present(section);
		} else {
			found = ini.Is_Present(section, BriefingKey);
		}
		wchar_t const * text;
		if (found) {
			char buffer[256];
			ini.Get_String(section, BriefingKey, "", buffer, sizeof(buffer));
			text = StringTable::LoadString(buffer, NULL, __FILE__, __LINE__);
		} else {
			text = StringTable::LoadString("Brief:Error", NULL, __FILE__, __LINE__);
		}
		RestateText = text;

		UserInputLocked = true;
		Keyboard->WWKeyboardClass::Clear();
		{
			RA2MenuDialog dialog(0x10c);
			if (dialog.Is_Valid()) {
				dialog.Set_Text(0x6e7, RestateText);
				for (;;) {
					int id = dialog.Process();
					if (dialog.Quit_Requested() || id == 0x423) break;
				}
			}
		}
		Keyboard->WWKeyboardClass::Clear();
		UserInputLocked = Scen->IsInputLocked;
		Map.GScreenClass::Flag_To_Redraw(GS_REDRAW_ALL);
	}
	ScenarioActive = started;
}

static void Game_Options_Init(RA2MenuDialog & dialog)
{
	if (Session.Type == GAME_NORMAL || Session.Type == GAME_SKIRMISH) {
		bool present = LoadOptionsClass().Files_Present();
		dialog.Enable(IDC_LOAD_GAME, present);
		dialog.Enable(IDC_DELETE_GAME, present);
	} else if (Session.Type == GAME_INTERNET && !Session.MultiplayerObserver) {
		Init_Slider(dialog, 0x3EF, 3, 3 - Session.LatencyFudge);
		Init_Slider(dialog, 0x529, 6, 6 - Options.GameSpeed);
	}
}

void Game_Options_Dialog(void)
{
	int rc = 0;
	int resource;
	if (Session.Type == GAME_NORMAL || Session.Type == GAME_SKIRMISH) {
		resource = 181;
	} else if (Session.Type == GAME_INTERNET) {
		resource = Session.MultiplayerObserver ? 3002 : 255;
	} else {
		resource = 3002;
	}

	static CDTimerClass<SystemTimerClass> SpeedTimer;
	static CDTimerClass<SystemTimerClass> LatencyTimer;

	{
		RA2MenuDialog dialog(resource);
		if (dialog.Is_Valid()) {
			Game_Options_Init(dialog);
			while (rc == 0) {
				int id = dialog.Process();
				if (dialog.Quit_Requested()) {
					rc = IDOK;
					break;
				}
				switch (id) {
					case IDC_DELETE_GAME:
						LoadOptionsClass().Delete();
						Game_Options_Init(dialog);
						break;

					case IDC_SAVE_GAME:
						if (Session.Type == GAME_NORMAL || Session.Type == GAME_SKIRMISH) {
							wchar_t description[512];
							if (Session.Type == GAME_NORMAL) {
								swprintf(description, L"%s", Scen->UINameLoaded);
							} else {
								swprintf(description, L"%s", Scen->Description);
							}
							LoadOptionsClass().Save(description);
							Game_Options_Init(dialog);
						} else {
							OutList.Add(EventClass(PlayerPtr->HeapID, EventClass::SAVEGAME));
							rc = IDC_SAVE_GAME;
						}
						break;

					case IDC_LOAD_GAME:
						if (LoadOptionsClass().Load()) {
							rc = IDC_LOAD_GAME;
						}
						break;

					case IDC_BRIEFING:
						rc = IDC_BRIEFING;
						break;

					case IDC_RESUME_MISSION:
					case 0x686:
						if (Session.Type == GAME_INTERNET && !Session.MultiplayerObserver) {
							if (dialog.Control(IDC_CTRLWOL_CONNECTION) != NULL) {
								int fudge = 3 - dialog.Slider_Get_Pos(IDC_CTRLWOL_CONNECTION);
								if (fudge != Session.LatencyFudge && !LatencyTimer) {
									CDTimerClass<SystemTimerClass> fresh(900);
									LatencyTimer = fresh;
									OutList.Add(EventClass(PlayerPtr->HeapID, EventClass::LATENCYFUDGE, fudge));
								}
							}
							if (dialog.Control(IDC_GAME_SPEED_SLIDER) != NULL) {
								int speed = 6 - dialog.Slider_Get_Pos(IDC_GAME_SPEED_SLIDER);
								if (Options.GameSpeed != speed && !SpeedTimer) {
									CDTimerClass<SystemTimerClass> fresh(900);
									SpeedTimer = fresh;
									OutList.Add(EventClass(PlayerPtr->HeapID, EventClass::GAMESPEED, speed));
								}
							}
						}
						rc = IDOK;
						break;

					case IDC_ABORT_MISSION:
						if (Session.Type == GAME_INTERNET) {
							SpecialDialog = SDLG_SURRENDER;
							if (!WestwoodOnline_Tournament) {
								SpecialDialog = SDLG_ABORT;
							}
						} else {
							SpecialDialog = SDLG_ABORT;
						}
						rc = IDCANCEL;
						break;

					case IDC_GAME_CONTROLS:
						SpecialDialog = SDLG_SETTINGS;
						rc = IDOK;
						break;

					case IDC_GAME_SPEED_SLIDER:
						Set_Label(dialog, IDC_GAME_SPEED_LABEL, DAT_00822730[dialog.Slider_Get_Pos(id)]);
						break;

					case IDC_CTRLWOL_CONNECTION:
						Set_Label(dialog, IDC_SCROLL_SPEED_LABEL, DAT_00823FD4[dialog.Slider_Get_Pos(id)]);
						break;
				}
			}
		}
	}

	if (rc == IDC_BRIEFING) {
		Restate_Mission(Scen);
	}

	Map.Flag_To_Redraw(GS_REDRAW_ALL);
}

int Abort_Dialog(void)
{
	int rc = 0;
	int leave = 2;
	int restart = 0;

	RA2MenuDialog dialog(182);
	if (!dialog.Is_Valid()) {
		return rc;
	}

	dialog.Set_Text(0x6C9, StringTable::LoadString("GUI:Leave", NULL, __FILE__, __LINE__));
	if (Session.Type == GAME_NORMAL) {
		dialog.Set_Text(0x712, StringTable::LoadString("GUI:Restart", NULL, __FILE__, __LINE__));
		restart = 5;
	} else if (Session.Type == GAME_SKIRMISH) {
		dialog.Show(0x712, false);
	} else if (Session.Type == GAME_IPX || Session.Type == GAME_INTERNET) {
		int humans = 0;
		for (int i = 0; i < Houses.Count(); i++) {
			if (Houses[i]->IsHuman && !Houses[i]->IsDefeated) {
				humans++;
			}
		}
		if (humans >= 2 && !PlayerPtr->IsDefeated) {
			leave = 3;
			dialog.Set_Text(0x712, StringTable::LoadString("GUI:Observe", NULL, __FILE__, __LINE__));
			restart = 4;
		} else {
			dialog.Show(0x712, false);
		}
	}

	while (rc == 0) {
		int id = dialog.Process();
		if (dialog.Quit_Requested()) {
			rc = IDOK;
			break;
		}
		switch (id) {
			case 1:
			case 0x686:
				rc = 1;
				break;
			case 0x6C9:
				rc = leave;
				break;
			case 0x712:
				rc = restart;
				break;
		}
	}
	return rc;
}

void GameControlsClass::Dialog(void)
{
	int res = -1;

	RA2MenuDialog dialog(GameActive == true ? 3003 : 245);
	if (!dialog.Is_Valid()) {
		return;
	}

	// Network games agree on one of the original speeds, which end at 60.
	bool network = GameActive == true && Session.Type != GAME_NORMAL && Session.Type != GAME_SKIRMISH;
	if ((Session.Type == GAME_NORMAL && !DAT_00A8EDDC) || Session.MultiplayerObserver) {
		dialog.Show(0x529, false);
		dialog.Show(0x714, false);
		dialog.Show(0x671, false);
	} else if (network) {
		Init_Slider(dialog, 0x529, 6, 6 - Options.GameSpeed);
	} else {
		Init_Slider(dialog, 0x529, RA2_SPEED_STEPS, RA2_Speed_To_Slider(Options.GameSpeed, RA2_Speed_120));
	}
	Init_Slider(dialog, 0x52A, 6, 6 - Options.ScrollRate);
	Init_Slider(dialog, 0x52B, 2, Options.DetailLevel);
	dialog.Set_Check(0x601, Options.ActionLines != false);
	dialog.Set_Check(0x604, Options.ShowHidden != false);
	dialog.Set_Check(0x602, Options.ToolTips != false);
	if (GameActive == true) {
		dialog.Enable(0x52D, FUN_00407000() != 0);
	} else {
		Init_Slider(dialog, 0x50F, 2, Options.Difficulty);
	}

	static int const sliders[] = { 0x529, 0x52A, 0x52B, 0x50F };
	for (int i = 0; i < 4; i++) {
		if (dialog.Control(sliders[i]) != NULL) Label_Setting(dialog, sliders[i], network);
	}

	while (res == -1) {
		int id = dialog.Process();
		if (dialog.Quit_Requested()) {
			res = 2;
			break;
		}
		switch (id) {
			case 0x52C:
				if (GameActive == true) {
					SpecialDialog = SDLG_KEYBOARD;
					res = 1;
				}
				break;
			case 0x52D:
				if (GameActive == true) {
					SpecialDialog = SDLG_SOUND;
					res = 1;
				}
				break;
			case 0x686:
				res = 1;
				break;
			case 0x529:
			case 0x52A:
			case 0x52B:
			case 0x50F:
				Label_Setting(dialog, id, network);
				break;
		}
	}

	if (res == 1) {
		if (dialog.Control(0x529) != NULL && dialog.Control(0x529)->IsVisible) {
			bool is_120 = false;
			int gamespeed = network ? 6 - dialog.Slider_Get_Pos(0x529) : RA2_Slider_To_Speed(dialog.Slider_Get_Pos(0x529), &is_120);
			if (!network) {
				RA2_Speed_120 = is_120;
				RA2_Speed_Save();
			}
			if (Options.GameSpeed != gamespeed) {
				if (network) {
					OutList.Add(EventClass(PlayerPtr->HeapID, EventClass::GAMESPEED, gamespeed));
				} else {
					Options.GameSpeed = gamespeed;
				}
			}
		}
		if (dialog.Control(0x52A) != NULL) {
			Options.ScrollRate = 6 - dialog.Slider_Get_Pos(0x52A);
		}
		if (dialog.Control(0x52B) != NULL) {
			int detail = dialog.Slider_Get_Pos(0x52B);
			if (Options.DetailLevel != detail) {
				Options.DetailLevel = detail;
				Map.Reinit_Cell_Drawers();
			}
		}
		if (dialog.Control(0x601) != NULL) {
			Options.ActionLines = dialog.Is_Checked(0x601);
			TechnoClass::Set_Action_Lines(Options.ActionLines);
		}
		if (dialog.Control(0x604) != NULL) {
			Options.ShowHidden = dialog.Is_Checked(0x604);
		}
		if (dialog.Control(0x602) != NULL) {
			Options.ToolTips = dialog.Is_Checked(0x602);
			if (ToolTips != NULL && GameActive == true) {
				ToolTips->Activate(Options.ToolTips);
			}
		}
		if (GameActive == false && dialog.Control(0x50F) != NULL) {
			Options.Difficulty = dialog.Slider_Get_Pos(0x50F);
		}
		Options.Save_Settings();
	}
}

static void Apply_Main_Options(RA2MenuDialog & dialog)
{
	if (dialog.Control(0x52B) != NULL) {
		int v = dialog.Slider_Get_Pos(0x52B) ? 2 : 0;
		if (Options.DetailLevel != v) {
			Options.DetailLevel = v;
			Map.Reinit_Cell_Drawers();
		}
	}
	if (dialog.Control(0x50F) != NULL) {
		Options.Difficulty = dialog.Slider_Get_Pos(0x50F);
	}
	if (dialog.Control(0x601) != NULL) {
		Options.ActionLines = dialog.Is_Checked(0x601);
		TechnoClass::Set_Action_Lines(Options.ActionLines);
	}
	if (dialog.Control(0x604) != NULL) {
		Options.ShowHidden = dialog.Is_Checked(0x604);
	}
	if (dialog.Control(0x602) != NULL) {
		Options.ToolTips = dialog.Is_Checked(0x602);
	}
	if (dialog.Control(0x52A) != NULL) {
		Options.ScrollRate = 6 - dialog.Slider_Get_Pos(0x52A);
	}
	if (dialog.Control(0x52F) != NULL) {
		Options.Set_Score_Volume(dialog.Slider_Get_Pos(0x52F) * 0.1, false);
		if (Options.ScoreVolume == 0.0f) {
			Theme.Queue_Song(Theme.What_Is_Playing());
			Theme.Stop(false);
		}
	}
	if (dialog.Control(0x532) != NULL) {
		Options.Set_Sound_Volume(dialog.Slider_Get_Pos(0x532) * 0.1, false);
	}
	if (dialog.Control(0x536) != NULL) {
		Options.Set_Voice_Volume(dialog.Slider_Get_Pos(0x536) * 0.1, false);
	}
}

// Lists the songs the player may pick, with the one playing selected.
static void Fill_Song_List(RA2MenuDialog & dialog)
{
	int active = 0;
	int number = 1;

	dialog.List_Clear(0x530);
	for (int index = THEME_FIRST; index < Theme.Max_Themes(); index++) {
		if (!Theme.Is_Allowed((ThemeType)index)) continue;
		wchar_t buffer[100];
		int length = Theme.Track_Length((ThemeType)index);
		swprintf(buffer, L"%02d - %ls [%d:%02d]", number++, Theme.Full_Name((ThemeType)index), length / 60, length % 60);
		int row = dialog.List_Add(0x530, buffer, index);
		if (Theme.What_Is_Playing() == index) active = row;
	}
	dialog.List_Set_Sel(0x530, active);
}

void SoundControlsClass::Dialog(void)
{
	RA2MenuDialog dialog(GameActive ? 0xB8 : 0xD6);
	if (!dialog.Is_Valid()) {
		return;
	}

	bool available = FUN_00407000() != 0;
	Init_Slider(dialog, 0x52F, VOLUME_LEVELS, (int)(Options.ScoreVolume * (double)VOLUME_LEVELS + 0.5));
	Init_Slider(dialog, 0x532, VOLUME_LEVELS, (int)(Options.SoundVolume * (double)VOLUME_LEVELS + 0.5));
	Init_Slider(dialog, 0x536, VOLUME_LEVELS, (int)(Options.VoiceVolume * (double)VOLUME_LEVELS + 0.5));
	dialog.Enable(0x52F, available);
	dialog.Enable(0x532, available);
	dialog.Enable(0x536, available);
	if (GameActive) {
		dialog.Set_Check(0x533, Options.IsScoreShuffle);
		dialog.Set_Check(0x534, Options.IsScoreRepeat);
		dialog.Enable(0x533, available);
		dialog.Enable(0x534, available);
		Fill_Song_List(dialog);
		dialog.Enable(0x530, available);
	}

	bool done = false;
	while (!done) {
		int id = dialog.Process();
		if (dialog.Quit_Requested()) break;
		switch (id) {
			case 0x533:
				Options.Set_Shuffle(dialog.Is_Checked(0x533));
				if (dialog.Is_Checked(0x533)) {
					dialog.Set_Check(0x534, false);
					Options.Set_Repeat(false);
				}
				break;
			case 0x534:
				Options.Set_Repeat(dialog.Is_Checked(0x534));
				if (dialog.Is_Checked(0x534)) {
					dialog.Set_Check(0x533, false);
					Options.Set_Shuffle(false);
				}
				break;
			case 0x535:
				Theme.Stop(true);
				Theme.Queue_Song(THEME_QUIET);
				Options.InGameMusic = false;
				break;
			case 0x531: {
				int row = dialog.List_Get_Sel(0x530);
				if (row >= 0) {
					ThemeType theme = (ThemeType)dialog.List_Data(0x530, row);
					Options.InGameMusic = true;
					if (Theme.What_Is_Playing() != theme) {
						Theme.Stop(true);
						Theme.Queue_Song(theme);
					}
				}
				break;
			}
			case 0x52F:
				Options.Set_Score_Volume(dialog.Slider_Get_Pos(id) * 0.1, true);
				break;
			case 0x532:
				Options.Set_Sound_Volume(dialog.Slider_Get_Pos(id) * 0.1, true);
				break;
			case 0x536:
				Options.Set_Voice_Volume(dialog.Slider_Get_Pos(id) * 0.1, true);
				break;
			case 0x686:
				if (Options.ScoreVolume == 0.0f) {
					Theme.Queue_Song(Theme.What_Is_Playing());
					Theme.Stop();
				}
				done = true;
				break;
		}
	}
}

// The key bound to a command, or 0.
static int Hotkey_Of(CommandClass const * command)
{
	for (int i = 0; i < HotkeyCommands.Count(); i++) {
		if (HotkeyCommands.Fetch_By_Position(i) == command) {
			return HotkeyCommands.Fetch_ID_By_Position(i);
		}
	}
	return 0;
}

// Names a key with its modifiers, such as "Ctrl+Shift+F1"; no key gives an empty name.
static void Hotkey_Name(int key, wchar_t * out, int size)
{
	static struct { int Key; char const * Name; } const names[] = {
		{VK_BACK, "Backspace"}, {VK_TAB, "Tab"}, {VK_RETURN, "Enter"}, {VK_PAUSE, "Pause"},
		{VK_CAPITAL, "Caps Lock"}, {VK_ESCAPE, "Esc"}, {VK_SPACE, "Space"}, {VK_PRIOR, "Page Up"},
		{VK_NEXT, "Page Down"}, {VK_END, "End"}, {VK_HOME, "Home"}, {VK_LEFT, "Left"}, {VK_UP, "Up"},
		{VK_RIGHT, "Right"}, {VK_DOWN, "Down"}, {VK_SNAPSHOT, "Prnt Scrn"}, {VK_INSERT, "Insert"},
		{VK_DELETE, "Delete"}, {VK_MULTIPLY, "Num *"}, {VK_ADD, "Num +"}, {VK_SUBTRACT, "Num -"},
		{VK_DECIMAL, "Num ."}, {VK_DIVIDE, "Num /"}, {VK_NUMLOCK, "Num Lock"}, {VK_SCROLL, "Scroll Lock"},
		{0xBA, ";"}, {0xBB, "="}, {0xBC, ","}, {0xBD, "-"}, {0xBE, "."}, {0xBF, "/"}, {0xC0, "`"},
		{0xDB, "["}, {0xDC, "\\"}, {0xDD, "]"}, {0xDE, "'"}
	};

	int plain = key & 0xFF;
	char name[24] = "";
	if ((plain >= '0' && plain <= '9') || (plain >= 'A' && plain <= 'Z')) {
		snprintf(name, sizeof(name), "%c", plain);
	} else if (plain >= VK_NUMPAD0 && plain <= VK_NUMPAD9) {
		snprintf(name, sizeof(name), "Num %d", plain - VK_NUMPAD0);
	} else if (plain >= VK_F1 && plain <= VK_F24) {
		snprintf(name, sizeof(name), "F%d", plain - VK_F1 + 1);
	} else if (plain != 0) {
		snprintf(name, sizeof(name), "Key %d", plain);
		for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
			if (names[i].Key == plain) snprintf(name, sizeof(name), "%s", names[i].Name);
		}
	}

	out[0] = 0;
	if (plain == 0) return;
	char text[64];
	int length = snprintf(text, sizeof(text), "%s%s%s%s", (key & WWKEY_ALT_BIT) ? "Alt+" : "", (key & WWKEY_CTRL_BIT) ? "Ctrl+" : "",
		(key & WWKEY_SHIFT_BIT) ? "Shift+" : "", name);
	for (int i = 0; i <= length && i < size; i++) out[i] = text[i];
}

static CommandClass const * Selected_Command(RA2MenuDialog & dialog)
{
	int row = dialog.List_Get_Sel(0x4C8);
	return row < 0 ? NULL : (CommandClass const *)dialog.List_Data(0x4C8, row);
}

// Shows a key as the one about to be assigned, with the command that holds it now.
static void Set_New_Hotkey(RA2MenuDialog & dialog, int key)
{
	wchar_t name[64];
	Hotkey_Name(key, name, sizeof(name) / sizeof(name[0]));
	dialog.Set_Text(0x4CD, name);
	bool taken = key != 0 && HotkeyCommands.Is_Present(key);
	dialog.Set_Text(0x63B, taken ? HotkeyCommands[key]->Get_Display_Name() : L"");
}

// Shows the selected command's description and current key, and empties the new key.
static void Show_Command(RA2MenuDialog & dialog)
{
	CommandClass const * command = Selected_Command(dialog);
	wchar_t name[64] = {0};
	if (command != NULL) Hotkey_Name(Hotkey_Of(command), name, sizeof(name) / sizeof(name[0]));
	dialog.Set_Text(0x4CB, command != NULL ? command->Get_Description() : L"");
	dialog.Set_Text(0x63C, name);
	Set_New_Hotkey(dialog, 0);
}

static void Fill_Command_List(RA2MenuDialog & dialog)
{
	wchar_t const * category = dialog.Get_Text(0x4C7);
	dialog.List_Clear(0x4C8);
	for (int i = 0; i < AllCommands.Count(); i++) {
		CommandClass const * command = AllCommands[i];
		if (wcsicmp(command->Get_Category(), category) == 0) {
			dialog.List_Add(0x4C8, command->Get_Display_Name(), (intptr_t)command);
		}
	}
	Show_Command(dialog);
}

static void Fill_Category_List(RA2MenuDialog & dialog)
{
	dialog.List_Clear(0x4C7);
	for (int i = 0; i < AllCommands.Count(); i++) {
		wchar_t const * category = AllCommands[i]->Get_Category();
		bool listed = false;
		for (int j = 0; j < dialog.List_Count(0x4C7); j++) {
			if (wcsicmp(dialog.List_Text(0x4C7, j), category) == 0) listed = true;
		}
		if (!listed) dialog.List_Add(0x4C7, category);
	}
	dialog.List_Set_Sel(0x4C7, 0);
	Fill_Command_List(dialog);
}

// Binds the key to the selected command in place of its old one; no key unbinds the command.
static void Assign_Hotkey(RA2MenuDialog & dialog, int key)
{
	CommandClass const * command = Selected_Command(dialog);
	if (command == NULL) return;
	if (!Command_Allows_Modified_Key(command, key)) {
		Set_Label(dialog, 0x63D, "Error:CannotMap");
	} else if (!Command_Allows_Key(key)) {
		Set_Label(dialog, 0x63D, "Error:CannotRemap");
	} else {
		int old = Hotkey_Of(command);
		if (old != 0) HotkeyCommands.Remove_Index(old);
		if (key != 0) {
			HotkeyCommands.Remove_Index(key);
			HotkeyCommands.Add_Index(key, command);
		}
	}
}

static void Save_Hotkeys(void)
{
	CCINIClass ini;
	for (int i = 0; i < HotkeyCommands.Count(); i++) {
		ini.Put_Int("Hotkey", HotkeyCommands.Fetch_By_Position(i)->Get_Unique_Name(), HotkeyCommands.Fetch_ID_By_Position(i));
	}
	RawFileClass file("KeyboardMD.ini");
	ini.Save(file, false);
}

bool OptionsClass::Hotkey_Dialog(void)
{
	RA2MenuDialog dialog(163);
	if (!dialog.Is_Valid()) {
		return true;
	}

	int pending = 0;
	Fill_Category_List(dialog);

	for (;;) {
		int id = dialog.Process();
		if (dialog.Quit_Requested()) break;
		switch (id) {
			case 0x4C7:
				pending = 0;
				Fill_Command_List(dialog);
				break;
			case 0x4C8:
				pending = 0;
				Show_Command(dialog);
				break;
			case 0x4CF:
				Assign_Hotkey(dialog, pending);
				pending = 0;
				Show_Command(dialog);
				break;
			case 0x4D0:
				CCFileClass("KEYBOARDMD.INI").Delete();
				Init_Hotkeys();
				pending = 0;
				dialog.Set_Text(0x63D, L"");
				Fill_Category_List(dialog);
				break;
			case 0x686:
				Save_Hotkeys();
				return true;
			case 0: {
				int key = dialog.Last_Key();
				int plain = key & 0xFF;
				if (plain <= VK_MBUTTON || (key & (KN_RLSE_BIT | KN_BUTTON))) break;
				if (plain == VK_SHIFT || plain == VK_CONTROL || plain == VK_MENU || (plain >= 0xA0 && plain <= 0xA5)) break;
				if (key == VK_ESCAPE) {
					Init_Hotkeys();
					return true;
				}
				// Keys that edit or confirm on their own clear the box, as the hotkey control does.
				bool clears = key == VK_BACK || key == VK_DELETE || key == VK_SPACE || key == VK_RETURN || key == VK_TAB;
				pending = clears ? 0 : key & (0xFF | WWKEY_SHIFT_BIT | WWKEY_CTRL_BIT | WWKEY_ALT_BIT);
				dialog.Set_Text(0x63D, L"");
				Set_New_Hotkey(dialog, pending);
				break;
			}
		}
	}
	return true;
}

void Main_Options_Dialog(void)
{
	bool old_game_active = GameActive;
	GameActive = false;

	for (;;) {
		TempOptions = Options;
		int rc = -1;
		{
			RA2MenuDialog dialog(0xD5);
			if (!dialog.Is_Valid()) {
				break;
			}

			Init_Slider(dialog, 0x52B, 1, Options.DetailLevel != 0);
			wchar_t mode[64];
			swprintf(mode, L"%d x %d x 16", Options.ScreenWidth, Options.ScreenHeight);
			dialog.List_Add(0x6ED, mode, 0);
			dialog.List_Set_Sel(0x6ED, 0);
			Init_Slider(dialog, 0x50F, 2, Options.Difficulty);
			dialog.Set_Check(0x601, Options.ActionLines != false);
			dialog.Set_Check(0x604, Options.ShowHidden != false);
			dialog.Set_Check(0x602, Options.ToolTips != false);
			Init_Slider(dialog, 0x52A, 6, 6 - Options.ScrollRate);
			bool available = FUN_00407000() != 0;
			Init_Slider(dialog, 0x52F, 10, (int)(Options.ScoreVolume * 10.0 + 0.5));
			dialog.Enable(0x52F, available);
			Init_Slider(dialog, 0x532, 10, (int)(Options.SoundVolume * 10.0 + 0.5));
			dialog.Enable(0x532, available);
			Init_Slider(dialog, 0x536, 10, (int)(Options.VoiceVolume * 10.0 + 0.5));
			dialog.Enable(0x536, available);

			while (rc < 0) {
				int id = dialog.Process();
				if (dialog.Quit_Requested()) break;
				switch (id) {
					case 0x5CD:
					case 0x5CE:
						rc = id;
						break;
					case 0x686:
						rc = 0x5CB;
						break;
					case 0x52B:
						Set_Label(dialog, 0x673, DAT_0082A248[dialog.Slider_Get_Pos(id) ? 2 : 0]);
						break;
					case 0x50F:
						Set_Label(dialog, 0x670, DAT_0082A254[dialog.Slider_Get_Pos(id)]);
						break;
					case 0x52A:
						Set_Label(dialog, 0x672, DAT_0082A260[dialog.Slider_Get_Pos(id)]);
						break;
					case 0x52F:
						Options.Set_Score_Volume(dialog.Slider_Get_Pos(id) * 0.1, true);
						break;
					case 0x532:
						Options.Set_Sound_Volume(dialog.Slider_Get_Pos(id) * 0.1, true);
						break;
					case 0x536:
						Options.Set_Voice_Volume(dialog.Slider_Get_Pos(id) * 0.1, true);
						break;
				}
			}
			Apply_Main_Options(dialog);
		}

		if (rc == 0x5CE) {
			Options.Hotkey_Dialog();
			continue;
		}
		if (rc == 0x5CD) {
			continue;
		}
		break;
	}
	Options.Save_Settings();
	GameActive = old_game_active;
}
