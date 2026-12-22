// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include "menu_dialog.h"
#include "menu_game.h"
#include "media/sdl_speed.h"

#include "_rules.h"
#include "_surface.h"
#include "data.h"
#include "dialog.h"
#include "draw.h"
#include "dsurface.h"
#include "filesystem.h"
#include "globals.h"
#include "houstype.h"
#include "init.h"
#include "msgbox.h"
#include "multiplayer.h"
#include "netshare.h"
#include "options.h"
#include "goptions.h"
#include "preview.h"
#include "rules.h"
#include "scenario.h"
#include "scheme.h"
#include "session.h"
#include "shapeset.h"
#include "skirmish.h"
#include "stringtable.h"

#include <algorithm>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

extern HWND SkirmishDialog;
class Surface;

int __fastcall AI_Combo_ID(int slot);
int __fastcall AI_Combo_Index(int id);
int __fastcall FUN_004E3320(int index);
int __fastcall FUN_004E37D0(int index);
int __fastcall FUN_004E3830(int id);
int __fastcall FUN_004E41D0(int index);
int __fastcall FUN_004E4E60(int index);
int __fastcall FUN_004E5940(int index);
void __fastcall FUN_004E3690(HWND dialog, int side);
void __fastcall FUN_004E3F70(HWND dialog, int id, int value);
int __fastcall FUN_004E4170(HWND dialog, int id, int index);
void __fastcall FUN_004E4820(HWND dialog);
void __fastcall FUN_004E49A0(HWND dialog, int id, int value);
void __fastcall FUN_004E4C20(HWND dialog, int id);
int __fastcall FUN_004E4E20(HWND dialog, int id, int index);
void FUN_004E4F50(void);
void __fastcall FUN_004E4FC0(int count);
void __fastcall FUN_004E5310(HWND dialog);
void __fastcall FUN_004E53D0(HWND dialog, int slot);
int __fastcall FUN_004E5900(HWND dialog, int id, int index);
void FUN_004E5AC0(void);
void __fastcall FUN_004E5D60(HWND dialog);
void __fastcall FUN_004E5E20(HWND dialog, int slot);
void __fastcall FUN_004E5ED0(HWND dialog, int id, int value);
int __fastcall FUN_004E6030(HWND dialog, int id, int index);
void __fastcall Fill_Side_Combos(HWND dialog);
void Init_Color_Entries(void);
void __fastcall Select_Player_Side(HWND dialog, int side);
void __fastcall Select_Player_Color(HWND dialog, int side);
void __fastcall Select_Start_Combo(HWND dialog, int id, int value);
void __fastcall Start_Combo_Changed(HWND dialog, int id);
void __fastcall FUN_006ACE80(HWND dialog, int first);
void __fastcall FUN_006ADDF0(HWND dialog, int from, int to);
MultiplayerGameMode * First_Game_Mode(void);
int Game_Mode_Total(void);
MultiplayerGameMode * Get_Current_Game_Mode(void);
void Clear_Vector(DynamicVectorClass<NodeNameType *> * vector);
int RandomMapWaypointCount(int index);
bool Set_Scenario_Info_From_Index(int index);
void FUN_0072CF40(void);
void FUN_0072CF90(void);
void FUN_0072D120(void);
void FUN_0072D170(void);
void FUN_0058BB30(void);
bool Net2Callback(void);
void __fastcall Darken_Surface(Surface * surface, bool flag);
void __fastcall WideToCharString(char * dest, wchar_t const * src, int count);

ConvertClass * FUN_0072E280(void);

static std::vector<RA2MenuDialog *> OpenDialogs;

RA2MenuDialog * RA2Menu_From_Handle(HWND window)
{
	RA2MenuDialog * dialog = reinterpret_cast<RA2MenuDialog *>(window);
	if (dialog == NULL) return NULL;
	return std::find(OpenDialogs.begin(), OpenDialogs.end(), dialog) != OpenDialogs.end() ? dialog : NULL;
}

void RA2Menu_Register_Handle(RA2MenuDialog * dialog)
{
	OpenDialogs.push_back(dialog);
}

void RA2Menu_Unregister_Handle(RA2MenuDialog * dialog)
{
	OpenDialogs.erase(std::remove(OpenDialogs.begin(), OpenDialogs.end(), dialog), OpenDialogs.end());
}

static wchar_t const * Text(char const * label)
{
	return StringTable::LoadString(label, NULL, __FILE__, __LINE__);
}

static int AI_Level(RA2MenuDialog * dialog, int slot)
{
	int id = AI_Combo_ID(slot);
	int sel = dialog->List_Get_Sel(id);
	return sel < 0 ? -1 : (int)dialog->List_Data(id, sel);
}

static inline bool Is_Computer(int level)
{
	return level == 0 || level == 1 || level == 2;
}

static inline int Skirmish_Spot_Limit(int count)
{
	if (Session.MPGameMode->vt_entry_04() && Scen->NumCoopHumanStartSpots <= count) {
		return Scen->NumCoopHumanStartSpots;
	}
	return count;
}

void __fastcall FUN_006ACD60(HWND window)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window != NULL ? window : SkirmishDialog);
	if (dialog == NULL) return;
	bool flag = Session.MPGameMode != NULL && Session.MPGameMode->AlliesAllowed;
	if (dialog->Control(0x76d) == NULL) return;
	dialog->Enable(0x76d, flag);
	for (int i = 1; i < 8; i++) {
		int team = FUN_004E5940(i);
		dialog->Enable(team, AI_Level(dialog, i - 1) != -1 && flag);
	}
}

void __fastcall FUN_006ADC20(HWND window, int id)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	int slot = AI_Combo_Index(id) + 1;
	int color = FUN_004E41D0(slot);
	int country = FUN_004E37D0(slot);
	int start = FUN_004E4E60(slot);
	int team = FUN_004E5940(slot);

	FUN_006ACE80(window, slot);

	bool enable = Is_Computer(AI_Level(dialog, slot - 1));
	if (!enable) {
		FUN_004E49A0(window, color, -2);
		FUN_004E3F70(window, country, -2);
		Select_Start_Combo(window, start, -2);
	}
	dialog->Enable(color, enable);
	dialog->Enable(country, enable);
	dialog->Enable(start, enable);
	dialog->Enable(team, enable);
}

static void Show_Slot(RA2MenuDialog * dialog, int slot, bool show)
{
	dialog->Show(AI_Combo_ID(slot - 1), show);
	dialog->Show(FUN_004E3320(slot), show);
	dialog->Show(FUN_004E37D0(slot), show);
	dialog->Show(FUN_004E41D0(slot), show);
	dialog->Show(FUN_004E4E60(slot), show);
	dialog->Show(FUN_004E5940(slot), show);
}

void __fastcall FUN_006ADF00(HWND window, int first, int count)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	for (int i = first; i < first + count; i++) {
		Show_Slot(dialog, i, true);
		FUN_006ADC20(window, AI_Combo_ID(i - 1));
	}
}

void __fastcall FUN_006AE080(HWND window, int first)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog == NULL) return;
	for (int i = first; i < 8; i++) {
		int id = AI_Combo_ID(i - 1);
		int index = dialog->List_Find_Data(id, -1);
		if (index >= 0) dialog->List_Set_Sel(id, index);
		FUN_006ADC20(window, id);
	}
	for (int i = first; i < 8; i++) {
		Show_Slot(dialog, i, false);
	}
}

void __fastcall FUN_005E2EF0(HWND window, MultiplayerGameMode * mode)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog != NULL && mode != NULL) {
		dialog->Set_Text(0x6ec, mode->UIName.text());
	}
}

void __fastcall Set_Skirmish_Dialog_Text(HWND window)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	if (dialog != NULL) {
		dialog->Set_Text(0x5a8, Session.Options.ScenarioDescription);
	}
}

static void Fill_Maps(RA2MenuDialog & dialog, MultiplayerGameMode * mode)
{
	dialog.List_Clear(0x553);
	if (mode == NULL) return;
	for (int i = 0; i < Session.Scenarios.Count(); i++) {
		MultiMission const * map = Session.Scenarios[i];
		if (mode->IsMapAllowed(map)) {
			dialog.List_Add(0x553, map->Description(), i);
		}
	}
	int index = dialog.List_Find_Data(0x553, Session.Options.ScenarioIndex);
	dialog.List_Set_Sel(0x553, index < 0 ? 0 : index);
}

// Draws the map picture centred in the dialog's preview frame, with a numbered marker on each
// start position.
void MapPreviewClass::Blit_Preview(HWND window)
{
	RA2MenuDialog * dialog = RA2Menu_From_Handle(window);
	RA2MenuControl * control = dialog != NULL ? dialog->Control(0x468) : NULL;
	if (SurfacePtr == NULL || control == NULL) return;
	Rect const & frame = control->Area;
	Rect source = SurfacePtr->Get_Rect();
	if (source.Width <= 0 || source.Height <= 0) return;

	int scale = std::min(1000 * frame.Width / source.Width, 1000 * frame.Height / source.Height);
	Rect dest;
	dest.X = frame.X + frame.Width / 2 - (scale * source.Width) / 2000;
	dest.Y = frame.Y + frame.Height / 2 - (scale * source.Height) / 2000;
	dest.Width = (scale * source.Width) / 1000;
	dest.Height = (scale * source.Height) / 1000;
	AlternateSurface->Fill_Rect(frame, 0);
	AlternateSurface->Blit_From(dest, *SurfacePtr, source, false, false);

	static bool allocated = false;
	static ShapeSet * button = static_cast<ShapeSet *>(FileSystem::LoadWholeFileEx("STARTBUT.SHP", allocated));
	ConvertClass * convert = FUN_0072E280();
	ColorScheme * scheme = Fetch_Scheme_By_Name("Yellow", 1);
	if (Scen->NumberStartingPoints > 8 || Scen->Width <= 0 || Scen->Height <= 0) return;
	Rect bounds = AlternateSurface->Get_Rect();
	for (int i = 0; i < Scen->NumberStartingPoints; i++) {
		int x = ((Scen->StartingPoints[i].X - Scen->StartX) * 1000 / Scen->Width) * dest.Width / 1000 + dest.X;
		int y = ((Scen->StartingPoints[i].Y - Scen->StartY) * 1000 / Scen->Height) * dest.Height / 1000 + dest.Y;
		if (button != NULL && convert != NULL) {
			Draw_Shape(*AlternateSurface, *convert, button, 0, Point2D(x - 9, y - 6), bounds, SHAPE_WIN_REL);
		}
		Point2D at(x - 2, y - 6);
		Fancy_Text_Print_Wide(L"%d", AlternateSurface, &bounds, &at, scheme, 8, TextPrintType(0x19), i + 1);
	}
}

static void Draw_Map_Preview(RA2MenuDialog & dialog, Surface &, void *)
{
	if (MultiplayerMapPreview != NULL) {
		MultiplayerMapPreview->Blit_Preview(RA2Menu_Handle(&dialog));
	}
}

// Loads the picture and start positions of the chosen map; a random map has its own picture file.
static void Load_Map_Preview(char const * filename, bool random)
{
	delete MultiplayerMapPreview;
	MultiplayerMapPreview = new MapPreviewClass;
	if (random) {
		FUN_0058BB30();
		MultiplayerMapPreview->Read_PCX_Preview("RandMap.img");
	} else {
		MultiplayerMapPreview->Read_INI_Preview(filename);
	}
}

static void Load_Map_Preview(void)
{
	Load_Map_Preview(Session.ScenarioFileName, Session.Is_Random_Map());
}

static void Preview_Highlighted_Map(RA2MenuDialog & dialog)
{
	int sel = dialog.List_Get_Sel(0x553);
	if (sel < 0) return;
	MultiMission * map = Session.Scenarios[(int)dialog.List_Data(0x553, sel)];
	Load_Map_Preview(map->Get_Filename(), map->Is_Random_Map());
}

static int Run_Scenario_Dialog(RA2MenuDialog & dialog)
{
	dialog.Enable(0x583, false);

	int current = 0;
	for (int i = 1; i <= Game_Mode_Total(); i++) {
		MultiplayerGameMode * mode = MultiplayerGameMode::Get(i);
		if (mode == NULL) continue;
		// Cooperative campaigns have no lobby of their own on a local network.
		if (Session.Type == GAME_IPX && mode->vt_entry_04()) continue;
		int row = dialog.List_Add(0x6eb, mode->UIName.text(), i);
		if (i == Session.Options.MPModeIndex) current = row;
	}
	dialog.List_Set_Sel(0x6eb, current);
	MultiplayerGameMode * mode = MultiplayerGameMode::Get((int)dialog.List_Data(0x6eb, current));
	Fill_Maps(dialog, mode);
	Preview_Highlighted_Map(dialog);
	dialog.Draw_Callback = Draw_Map_Preview;

	for (;;) {
		int id = dialog.Process();
		if (Session.Type == GAME_IPX) Net2Callback();
		if (dialog.Quit_Requested() || id == 0x5c0) {
			return IDCANCEL;
		}
		if (id == 0x6eb) {
			int sel = dialog.List_Get_Sel(0x6eb);
			MultiplayerGameMode * picked = sel < 0 ? NULL : MultiplayerGameMode::Get((int)dialog.List_Data(0x6eb, sel));
			if (picked != NULL) {
				WideWstring error;
				if (picked->vt_entry_0C(&error)) {
					picked->vt_entry_10();
					mode = picked;
					Fill_Maps(dialog, mode);
					Preview_Highlighted_Map(dialog);
				} else {
					WWMessageBox().Process(error.get(), Text("TXT_OK"), NULL, NULL);
				}
			}
		} else if (id == 0x553) {
			Preview_Highlighted_Map(dialog);
		} else if (id == 0x6c5) {
			int sel = dialog.List_Get_Sel(0x553);
			if (sel >= 0 && mode != NULL) {
				int index = (int)dialog.List_Data(0x553, sel);
				Session.Options.MPModeIndex = mode->MPModeIndex;
				Session.Options.ScenarioIndex = index;
				Set_Scenario_Info_From_Index(index);
				return IDOK;
			}
		}
	}
}

int Scenario_Dialog(HWND)
{
	FUN_0072D120();
	int result = IDCANCEL;
	{
		RA2MenuDialog dialog(0x6b);
		if (dialog.Is_Valid()) {
			RA2Menu_Register_Handle(&dialog);
			result = Run_Scenario_Dialog(dialog);
			RA2Menu_Unregister_Handle(&dialog);
		}
	}
	FUN_0072D170();
	return result;
}

static void Skirmish_Init(RA2MenuDialog & dialog)
{
	HWND window = RA2Menu_Handle(&dialog);
	Session.Options.FUN_0069B540();

	dialog.Edit_Set_Limit(0x6a0, 0x13);
	dialog.Set_Text(0x6a0, Narrow_To_Wide(Session.Handle));

	for (int slot = 0; slot < 7; slot++) {
		int combo = AI_Combo_ID(slot);
		dialog.List_Clear(combo);
		dialog.List_Add(combo, Text("GUI:None"), -1);
		dialog.List_Add(combo, Text("GUI:AIEasy"), 2);
		dialog.List_Add(combo, Text("GUI:AINormal"), 1);
		dialog.List_Add(combo, Text("GUI:AIHard"), 0);
		dialog.List_Set_Sel(combo, 0);
	}

	Fill_Side_Combos(window);
	Init_Color_Entries();
	FUN_004E4820(window);
	FUN_004E4F50();
	FUN_004E5310(window);
	FUN_004E5AC0();
	FUN_004E5D60(window);
	Select_Player_Side(window, 0);
	Select_Player_Color(window, 0);
	FUN_004E53D0(window, 0);
	FUN_004E5E20(window, 0);

	for (int i = 1; i < 8; i++) {
		int id = AI_Combo_ID(i - 1);
		int type = Session.Skirmish.SlotData[i][0];
		int level;
		if (type == 4) {
			level = 0;
		} else if (type == 5) {
			level = 1;
		} else if (type == 6) {
			level = 2;
		} else {
			level = -1;
		}
		int index = dialog.List_Find_Data(id, level);
		if (index >= 0) dialog.List_Set_Sel(id, index);
		int country = FUN_004E37D0(i);
		int color = FUN_004E41D0(i);
		int start = FUN_004E4E60(i);
		int team = FUN_004E5940(i);
		if (level == -1) {
			FUN_004E3F70(window, country, -2);
			FUN_004E49A0(window, color, -2);
			Select_Start_Combo(window, start, -2);
			FUN_004E5ED0(window, team, -2);
			dialog.Enable(country, false);
			dialog.Enable(color, false);
			dialog.Enable(start, false);
			dialog.Enable(team, false);
		} else {
			FUN_004E3F70(window, country, Session.Skirmish.SlotData[i][1]);
			FUN_004E49A0(window, color, Session.Skirmish.SlotData[i][2]);
		}
	}

	if (Session.Skirmish.MPGameMode <= 0 || Session.Skirmish.MPGameMode > Game_Mode_Total()) {
		Session.Skirmish.MPGameMode = First_Game_Mode()->MPModeIndex;
	}
	Session.Options.MPModeIndex = Session.Skirmish.MPGameMode;

	MultiplayerGameMode * mode = Get_Current_Game_Mode();
	Session.Skirmish.MPGameMode = mode->MPModeIndex;
	Session.Options.MPModeIndex = mode->MPModeIndex;
	FUN_004E5AC0();
	FUN_004E5D60(window);
	FUN_004E5E20(window, 0);

	if (Session.Skirmish.ScenIndex < 0 || Session.Skirmish.ScenIndex >= Session.Scenarios.Count()) {
		Session.Skirmish.ScenIndex = 0;
	}
	Session.Options.ScenarioIndex = Set_Scenario_Info_From_Index(Session.Skirmish.ScenIndex) ? Session.Skirmish.ScenIndex : 0;

	MultiMission * map = Session.Scenarios[Session.Options.ScenarioIndex];
	if (!mode->IsMapAllowed(map)) {
		int index = mode->FirstValidMapIndex();
		if (index == -1) {
			mode = First_Game_Mode();
			Session.Skirmish.MPGameMode = mode->MPModeIndex;
			Session.Options.MPModeIndex = mode->MPModeIndex;
			index = mode->FirstValidMapIndex();
		}
		map = Session.Scenarios[index];
		Session.Skirmish.ScenIndex = index;
		Session.Options.ScenarioIndex = index;
		strcpy(Session.ScenarioFileName, map->Get_Filename());
	}

	Session.MPGameMode = mode;
	FUN_004E4FC0(Skirmish_Spot_Limit(RandomMapWaypointCount(Session.Options.ScenarioIndex)));
	FUN_004E5310(window);
	FUN_004E5D60(window);
	FUN_006ACE80(window, 0);
	FUN_006ADDF0(window, -1, Session.Options.ScenarioIndex);

	Session.MPGameMode = mode;
	mode->vt_entry_20();
	FUN_006ACD60(window);
	FUN_005E2EF0(window, mode);
	Set_Skirmish_Dialog_Text(window);
	Clear_Vector(&Session.Players);

	Session.Options.GameSpeed = Session.Skirmish.GameSpeed;
	Session.Options.Credits = Session.Skirmish.Credits;
	Session.Options.UnitCount = Session.Skirmish.UnitCount;

	dialog.Slider_Set_Range(0x529, 0, RA2_SPEED_STEPS);
	dialog.Slider_Set_Pos(0x529, RA2_Speed_To_Slider(Session.Options.GameSpeed, RA2_Skirmish_Speed_Fast));
	dialog.Slider_Set_Range(0x511, Rule->MinMoney, Rule->MPMaxMoney);
	dialog.Slider_Set_Pos(0x511, Session.Options.Credits);
	dialog.Slider_Set_Range(0x50c, Rule->MinUnitCount, Rule->MaxUnitCount);
	dialog.Slider_Set_Pos(0x50c, Session.Options.UnitCount);

	Session.Options.ShortGame = Session.Skirmish.ShortGame;
	Session.Options.SWAllowed = Session.Skirmish.SuperWeaponsAllowed;
	Session.Options.BuildOffAlly = Session.Skirmish.BuildOffAlly;
	Session.Options.MCVRedeploy = Session.Skirmish.MCVRepacks;
	Session.Options.Goodies = Session.Skirmish.CratesAppear;
	dialog.Set_Check(0x54e, Session.Options.ShortGame);
	dialog.Set_Check(0x69a, Session.Options.SWAllowed);
	dialog.Set_Check(0x69d, Session.Options.BuildOffAlly);
	dialog.Set_Check(0x693, Session.Options.MCVRedeploy);
	dialog.Set_Check(0x696, Session.Options.Goodies);

	if (map->Is_Random_Map()) {
		FUN_0058BB30();
	}
}

static int Skirmish_Start(RA2MenuDialog & dialog, int id)
{
	HWND window = RA2Menu_Handle(&dialog);
	wchar_t buffer[256];
	int i;

	int waypoints = RandomMapWaypointCount(Session.Options.ScenarioIndex);
	int computers = 0;
	for (i = 0; i < 7; i++) {
		if (Is_Computer(AI_Level(&dialog, i))) computers++;
	}
	int players = computers + 1;
	Session.Options.AIPlayers = computers;

	if (id == 0x617) {
		if (waypoints < players) {
			swprintf(buffer, Text("TXT_SCENARIO_TOO_SMALL"), waypoints);
			WWMessageBox().Process(buffer, Text("TXT_OK"), NULL, NULL);
			return 0;
		}
		if (players <= 1) {
			swprintf(buffer, Text("TXT_NEED_AT_LEAST_TWO_PLAYERS"), waypoints);
			WWMessageBox().Process(buffer, Text("TXT_OK"), NULL, NULL);
			return 0;
		}
		int mine = FUN_004E6030(window, 0x76d, -1);
		if (mine >= 0) {
			bool enemy = false;
			for (i = 0; i < 7; i++) {
				if (Is_Computer(AI_Level(&dialog, i)) && FUN_004E6030(window, FUN_004E5940(i + 1), -1) != mine) {
					enemy = true;
					break;
				}
			}
			if (!enemy) {
				swprintf(buffer, Text("TXT_CANNOT_ALLY"), waypoints);
				WWMessageBox().Process(buffer, Text("TXT_OK"), NULL, NULL);
				return 0;
			}
		}
	}

	MultiplayerGameMode * mode = Session.MPGameMode;
	WideWstring message;
	if (!mode->vt_entry_14(&message)) {
		if (id == 0x617) {
			WWMessageBox().Process(message.get(), Text("TXT_OK"), NULL, NULL);
			return 0;
		}
		First_Game_Mode();
	}

	Session.Skirmish.MPGameMode = Session.Options.MPModeIndex;
	Session.Skirmish.ScenIndex = Session.Options.ScenarioIndex;
	if (Session.Skirmish.ScenIndex >= Session.Scenarios.Count()) {
		Session.Skirmish.ScenIndex = 0;
	}

	wchar_t name[20];
	wcsncpy(name, dialog.Get_Text(0x6a0), 19);
	name[19] = 0;
	::WideToCharString(Session.Handle, name, -1);
	Session.Set_Side(FUN_004E4170(window, 0x6a1, -1), true);

	for (i = 0; i < 7; i++) {
		int slot = i + 1;
		int level = AI_Level(&dialog, i);
		if (Is_Computer(level)) {
			Session.Options.AISlots.Difficulties[slot] = level;
			Session.Options.AISlots.Countries[slot] = FUN_004E4170(window, FUN_004E37D0(slot), -1);
			Session.Options.AISlots.Colors[slot] = FUN_004E4E20(window, FUN_004E41D0(slot), -1);
			Session.Options.AISlots.Starts[slot] = FUN_004E5900(window, FUN_004E4E60(slot), -1);
			Session.Options.AISlots.Allies[slot] = FUN_004E6030(window, FUN_004E5940(slot), -1);
		}
	}

	for (i = 1; i < 8; i++) {
		int level = AI_Level(&dialog, i - 1);
		int type;
		if (level == -1) {
			type = 1;
		} else if (level == 0) {
			type = 4;
		} else if (level == 1) {
			type = 5;
		} else if (level == 2) {
			type = 6;
		} else {
			type = 0;
		}
		Session.Skirmish.SlotData[i][0] = type;
		Session.Skirmish.SlotData[i][1] = FUN_004E4170(window, FUN_004E37D0(i), -1);
		Session.Skirmish.SlotData[i][2] = FUN_004E4E20(window, FUN_004E41D0(i), -1);
	}

	Session.Set_Color(FUN_004E4E20(window, 0x6a2, -1), true);
	Session.Start = FUN_004E5900(window, 0x6a3, -1);
	Session.Team = FUN_004E6030(window, 0x76d, -1);

	NodeNameType * who = new NodeNameType;
	wcscpy(who->Name, Narrow_To_Wide(Session.Handle));
	who->Slot.Country = Session.House;
	who->Slot.ColorIdx = Session.PrefColor;
	who->Slot.Start = Session.Start;
	who->Slot.Team = Session.Team;
	who->Slot.Time = -1;
	Session.Players.Add(who);
	Session.Assign_Random_Choices();

	Session.Options.GameSpeed = RA2_Slider_To_Speed(dialog.Slider_Get_Pos(0x529), &RA2_Skirmish_Speed_Fast);
	RA2_Speed_Fast = RA2_Skirmish_Speed_Fast;
	RA2_Speed_Save();
	Options.GameSpeed = Session.Options.GameSpeed;
	Session.Options.Credits = dialog.Slider_Get_Pos(0x511);
	Session.Options.UnitCount = dialog.Slider_Get_Pos(0x50c);
	Session.Skirmish.GameSpeed = Session.Options.GameSpeed;
	Session.Skirmish.Credits = Session.Options.Credits;
	Session.Skirmish.UnitCount = Session.Options.UnitCount;

	Session.Options.ShortGame = dialog.Is_Checked(0x54e);
	Session.Options.SWAllowed = dialog.Is_Checked(0x69a);
	Session.Options.BuildOffAlly = dialog.Is_Checked(0x69d);
	Session.Options.MCVRedeploy = dialog.Is_Checked(0x693);
	Session.Options.Goodies = dialog.Is_Checked(0x696);
	Session.Skirmish.ShortGame = Session.Options.ShortGame;
	Session.Skirmish.SuperWeaponsAllowed = Session.Options.SWAllowed;
	Session.Skirmish.BuildOffAlly = Session.Options.BuildOffAlly;
	Session.Skirmish.MCVRepacks = Session.Options.MCVRedeploy;
	Session.Skirmish.CratesAppear = Session.Options.Goodies;
	Session.Options.FogOfWar = false;
	Session.Options.BridgeDestruction = true;
	Session.Options.HarvTruce = false;
	Session.Options.CrapEngineers = false;

	if (MultiplayerMapPreview) {
		delete MultiplayerMapPreview;
		MultiplayerMapPreview = NULL;
	}
	return id;
}

static void Skirmish_Choose_Map(RA2MenuDialog & dialog)
{
	HWND window = RA2Menu_Handle(&dialog);
	int old_scen = Session.Options.ScenarioIndex;
	int old_mode = Session.Options.MPModeIndex;
	if (Scenario_Dialog(NULL) == IDCANCEL) {
		Session.Options.MPModeIndex = old_mode;
		Session.Options.ScenarioIndex = old_scen;
		Set_Scenario_Info_From_Index(old_scen);
		Load_Map_Preview();
		return;
	}
	FUN_004E4FC0(Skirmish_Spot_Limit(RandomMapWaypointCount(Session.Options.ScenarioIndex)));
	FUN_004E5310(window);
	FUN_004E5D60(window);
	FUN_006ADDF0(window, old_scen, Session.Options.ScenarioIndex);
	if (Set_Scenario_Info_From_Index(Session.Options.ScenarioIndex)) {
		FUN_005E2EF0(window, MultiplayerGameMode::Get(Session.Options.MPModeIndex));
		Set_Skirmish_Dialog_Text(window);
		FUN_006ACD60(NULL);
	} else {
		Session.Options.ScenarioIndex = old_scen;
		Session.Options.MPModeIndex = old_mode;
	}
	Load_Map_Preview();
}

/*
** Command-line skirmish: --skirmish starts one at boot without showing the menus. Settings
** not given keep the values saved from the last skirmish.
*/
static struct {
	bool Pending;
	char Map[64];
	char Name[20];
	int AI[7];
	int AICount;
	int Side, Color, Start, Credits, Speed, Units;
	int ShortGame, Crates, SuperWeapons, MCVRepacks, BuildOffAlly;
} Auto = {false, "", "", {0}, 0, -2, -2, -2, -1, -1, -1, -1, -1, -1, -1, -1};

static int AI_Level_From_Name(char const * name)
{
	if (strcasecmp(name, "hard") == 0) return 0;
	if (strcasecmp(name, "normal") == 0) return 1;
	if (strcasecmp(name, "easy") == 0) return 2;
	return -1;
}

bool RA2_Skirmish_Argument(char const * arg)
{
	char const * value = strchr(arg, '=');
	value = value != NULL ? value + 1 : "";
	if (strcmp(arg, "--skirmish") == 0) {
		Auto.Pending = true;
	} else if (strncmp(arg, "--map=", 6) == 0) {
		snprintf(Auto.Map, sizeof(Auto.Map), "%s", value);
	} else if (strncmp(arg, "--name=", 7) == 0) {
		snprintf(Auto.Name, sizeof(Auto.Name), "%s", value);
	} else if (strncmp(arg, "--ai=", 5) == 0) {
		char list[128];
		snprintf(list, sizeof(list), "%s", value);
		Auto.AICount = 0;
		for (char * item = strtok(list, ","); item != NULL && Auto.AICount < 7; item = strtok(NULL, ",")) {
			Auto.AI[Auto.AICount++] = AI_Level_From_Name(item);
		}
	} else if (strncmp(arg, "--side=", 7) == 0) {
		Auto.Side = atoi(value);
	} else if (strncmp(arg, "--color=", 8) == 0) {
		Auto.Color = atoi(value);
	} else if (strncmp(arg, "--start=", 8) == 0) {
		Auto.Start = atoi(value);
	} else if (strncmp(arg, "--credits=", 10) == 0) {
		Auto.Credits = atoi(value);
	} else if (strncmp(arg, "--speed=", 8) == 0) {
		Auto.Speed = atoi(value);
	} else if (strncmp(arg, "--units=", 8) == 0) {
		Auto.Units = atoi(value);
	} else if (strncmp(arg, "--short-game=", 13) == 0) {
		Auto.ShortGame = atoi(value);
	} else if (strncmp(arg, "--crates=", 9) == 0) {
		Auto.Crates = atoi(value);
	} else if (strncmp(arg, "--superweapons=", 15) == 0) {
		Auto.SuperWeapons = atoi(value);
	} else if (strncmp(arg, "--mcv-repacks=", 14) == 0) {
		Auto.MCVRepacks = atoi(value);
	} else if (strncmp(arg, "--build-off-ally=", 17) == 0) {
		Auto.BuildOffAlly = atoi(value);
	} else {
		return false;
	}
	return true;
}

bool RA2_Replay_Pending(void);
bool RA2_Replay_Start(void);
void RA2_Replay_Begin_Recording(void);

bool RA2_Skirmish_Pending(void)
{
	return Auto.Pending || RA2_Replay_Pending();
}

static void Auto_Select_Map(RA2MenuDialog & dialog)
{
	if (Auto.Map[0] == 0) return;
	int index = -1;
	for (int i = 0; i < Session.Scenarios.Count(); i++) {
		char description[128];
		wcstombs(description, Session.Scenarios[i]->Description(), sizeof(description) - 1);
		description[sizeof(description) - 1] = 0;
		if (strcasecmp(Session.Scenarios[i]->Get_Filename(), Auto.Map) == 0 || strcasecmp(description, Auto.Map) == 0) {
			index = i;
			break;
		}
	}
	if (index < 0) {
		fprintf(stderr, "[skirmish] no map %s; maps are:\n", Auto.Map);
		for (int i = 0; i < Session.Scenarios.Count(); i++) {
			char description[128];
			wcstombs(description, Session.Scenarios[i]->Description(), sizeof(description) - 1);
			description[sizeof(description) - 1] = 0;
			fprintf(stderr, "  %s  %s\n", Session.Scenarios[i]->Get_Filename(), description);
		}
		return;
	}
	HWND window = RA2Menu_Handle(&dialog);
	int old_scen = Session.Options.ScenarioIndex;
	int old_mode = Session.Options.MPModeIndex;
	Session.Options.ScenarioIndex = index;
	FUN_004E4FC0(Skirmish_Spot_Limit(RandomMapWaypointCount(index)));
	FUN_004E5310(window);
	FUN_004E5D60(window);
	FUN_006ADDF0(window, old_scen, index);
	if (Set_Scenario_Info_From_Index(index)) {
		FUN_005E2EF0(window, MultiplayerGameMode::Get(Session.Options.MPModeIndex));
		Set_Skirmish_Dialog_Text(window);
		FUN_006ACD60(NULL);
	} else {
		fprintf(stderr, "[skirmish] map %s does not fit the current game mode\n", Auto.Map);
		Session.Options.ScenarioIndex = old_scen;
		Session.Options.MPModeIndex = old_mode;
		Set_Scenario_Info_From_Index(old_scen);
	}
}

static void Auto_Apply(RA2MenuDialog & dialog)
{
	HWND window = RA2Menu_Handle(&dialog);
	Auto_Select_Map(dialog);
	if (Auto.Name[0] != 0) {
		wchar_t name[20];
		mbstowcs(name, Auto.Name, 19);
		name[19] = 0;
		dialog.Set_Text(0x6a0, name);
	}
	if (Auto.AICount > 0) {
		for (int slot = 0; slot < 7; slot++) {
			int level = slot < Auto.AICount ? Auto.AI[slot] : -1;
			int id = AI_Combo_ID(slot);
			int index = dialog.List_Find_Data(id, level);
			if (index >= 0 && dialog.Control(id) != NULL && dialog.Control(id)->IsVisible) {
				dialog.List_Set_Sel(id, index);
				FUN_004E4C20(window, id);
			}
		}
	}
	if (Auto.Side != -2) FUN_004E3F70(window, 0x6a1, Auto.Side);
	if (Auto.Color != -2) FUN_004E49A0(window, 0x6a2, Auto.Color);
	if (Auto.Start != -2) Select_Start_Combo(window, 0x6a3, Auto.Start);
	if (Auto.Speed >= 0) dialog.Slider_Set_Pos(0x529, Auto.Speed >= 90 ? RA2_Speed_To_Slider(1, Auto.Speed) : RA2_Speed_To_Slider(Auto.Speed, 0));
	if (Auto.Credits >= 0) dialog.Slider_Set_Pos(0x511, Auto.Credits);
	if (Auto.Units >= 0) dialog.Slider_Set_Pos(0x50c, Auto.Units);
	if (Auto.ShortGame >= 0) dialog.Set_Check(0x54e, Auto.ShortGame != 0);
	if (Auto.SuperWeapons >= 0) dialog.Set_Check(0x69a, Auto.SuperWeapons != 0);
	if (Auto.BuildOffAlly >= 0) dialog.Set_Check(0x69d, Auto.BuildOffAlly != 0);
	if (Auto.MCVRepacks >= 0) dialog.Set_Check(0x693, Auto.MCVRepacks != 0);
	if (Auto.Crates >= 0) dialog.Set_Check(0x696, Auto.Crates != 0);
}

bool Skirmish_Mode_Dialog(void)
{
	int result = -1;

	Rule->Do_HouseTypes(*RuleINI);
	Rule->Do_Sides(*RuleINI);
	for (int i = 0; i < HouseTypes.Count(); i++) {
		HouseTypes[i]->Read_INI(*RuleINI);
	}

	if (RA2_Replay_Pending()) {
		if (RA2_Replay_Start()) return true;
		fprintf(stderr, "[replay] showing the skirmish screen instead\n");
	}

	FUN_0072CF40();
	{
		RA2MenuDialog dialog(0x102);
		if (dialog.Is_Valid()) {
			RA2Menu_Register_Handle(&dialog);
			SkirmishDialog = RA2Menu_Handle(&dialog);
			Skirmish_Init(dialog);
			HWND window = SkirmishDialog;
			if (Auto.Pending) {
				Auto.Pending = false;
				Auto_Apply(dialog);
				result = Skirmish_Start(dialog, 0x617);
				if (result != 0x617) {
					fprintf(stderr, "[skirmish] these settings cannot start; showing the skirmish screen\n");
					result = -1;
				}
			}
			if (result != 0x617) {
				Load_Map_Preview();
				dialog.Draw_Callback = Draw_Map_Preview;
			}
			while (result != 0x617 && result != 0x5c0) {
				int id = dialog.Process();
				if (dialog.Quit_Requested()) break;
				switch (id) {
					case 0x50b: case 0x50e: case 0x516: case 0x51a: case 0x51b: case 0x51c: case 0x51d:
						FUN_006ADC20(window, id);
						FUN_006ACD60(NULL);
						break;
					case 0x617:
					case 0x5c0: {
						int done = Skirmish_Start(dialog, id);
						if (done != 0) result = done;
						break;
					}
					case 0x5aa:
						Skirmish_Choose_Map(dialog);
						break;
					case 0x522: case 0x523: case 0x524: case 0x525: case 0x526: case 0x527: case 0x528:
					case 0x6a2:
						FUN_004E4C20(window, id);
						break;
					case 0x6a3: case 0x6a4: case 0x6a5: case 0x6a6: case 0x6a7: case 0x6a8:
					case 0x6aa: case 0x6ab:
						Start_Combo_Changed(window, id);
						break;
				}
			}
			SkirmishDialog = NULL;
			RA2Menu_Unregister_Handle(&dialog);
		}
	}

	if (MultiplayerMapPreview != NULL) {
		delete MultiplayerMapPreview;
		MultiplayerMapPreview = NULL;
	}

	FUN_0072CF90();
	Session.Write_MultiPlayer_Settings();

	if (result == 0x5c0) {
		Darken_Surface(NULL, true);
	}
	if (result == 0x617) {
		RA2_Replay_Begin_Recording();
	}
	return result == 0x617;
}
