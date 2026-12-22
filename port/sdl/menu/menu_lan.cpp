// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

// Local network play: the game list, host and guest screens. The session's slots, players and
// options are the lobby's state; the screens are redrawn from them after every change.

#include "menu_dialog.h"
#include "menu_game.h"
#include "menu_lan.h"
#include "net/internet_transport.h"

#include <algorithm>

#include "_rules.h"
#include "_surface.h"
#include "_timer.h"
#include "bitfont.h"
#include "ccfile.h"
#include "ccini.h"
#include "conquer.h"
#include "data.h"
#include "globals.h"
#include "goptions.h"
#include "houstype.h"
#include "init.h"
#include "ipxmgr.h"
#include "msgbox.h"
#include "multiplayer.h"
#include "netdlg.h"
#include "netdlg2.h"
#include "netshare.h"
#include "options.h"
#include "preview.h"
#include "rules.h"
#include "scenario.h"
#include "sendfile.h"
#include "session.h"
#include "srfcache.h"
#include "stringtable.h"
#include "timer.h"
#include "version.h"
#include "voc.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

enum {
	SCREEN_LIST = 0xbb,
	SCREEN_HOST = 0xbc,
	SCREEN_GUEST = 0xbd,

	ID_BACK = 0x5c0,
	ID_CANCEL = 2,
	ID_NEW = 0x6cc,
	ID_JOIN = 0x6cd,
	ID_OBSERVE = 0x6ce,
	ID_NAME = 0x541,
	ID_CHAT = 0x540,
	ID_MESSAGES = 0x53f,
	ID_USERS = 0x53e,
	ID_GAMES = 0x549,
	ID_START = 0x588,
	ID_CHOOSE_MAP = 0x5aa,
	ID_ACCEPT = 0x59f,
	ID_SPEED = 0x529,
	ID_CREDITS = 0x402,
	ID_UNITS = 0x54f,
	ID_SHORT_GAME = 0x54e,
	ID_CRATES = 0x54d,
	ID_MCV = 0x3e8,
	ID_BUILD_OFF_ALLY = 0x69d,
	ID_SUPERWEAPONS = 0x69a,
	ID_STATUS = 0x6d2,
	ID_FLAG = 0x6da,

	SLOTS = 8,
	RANDOM = -2,
	NAME_LIMIT = 16,
	CHAT_LIMIT = 100,
	MESSAGE_LINES = 200,
};

struct GDColorEntry { wchar_t const * Abbrev; int Value; int Owner; };
struct GDLetterEntry { void const * Text; int Value; int Owner; };
extern GDColorEntry DAT_008B4038[9];
extern GDLetterEntry DAT_008B3FC0[5];
extern char DAT_00822BF8[];

extern NodeNameType * LobbyOpenEntry;
extern NodeNameType * LobbyClosedEntry;
extern NodeNameType * LobbyEasyAIEntry;
extern NodeNameType * LobbyNormalAIEntry;
extern NodeNameType * LobbyHardAIEntry;
extern NodeNameType * LobbyWaitingEntry;

extern int CurGame;
extern int _netresponse;
extern JoinStateType JoinState;
extern bool Net2IsGameListActive;
extern bool Net2GameStarted;
extern int RulesID;
extern int ArtID;
extern int AIID;
extern char SerialNumber[SERIAL_MAX];
extern CDTimerClass<SystemTimerClass> DAT_00AC0230;
extern int DAT_008316A4;
extern bool DAT_00AC11C2;
extern Random2Class NonCriticalRandomNumber;
namespace Game { extern int ObserverMode; }

unsigned int Compute_Name_CRC_W(wchar_t * name);
void Set_Player_Map_State(char * name, int status);
int __fastcall FUN_004E37D0(int slot);
int __fastcall FUN_004E3830(int id);
int __fastcall FUN_004E41D0(int slot);
int __fastcall FUN_004E4230(int id);
int __fastcall FUN_004E4E60(int slot);
int __fastcall FUN_004E4EC0(int id);
int __fastcall FUN_004E5940(int slot);
int __fastcall FUN_004E59A0(int id);
int __fastcall Slot_Control_Id(int slot);
int __fastcall Control_Slot(int id);
void Init_Color_Entries(void);
void FUN_004E5AC0(void);
void FUN_0072CF40(void);
void FUN_0072CF90(void);
void FUN_0058BB30(void);
void __fastcall Darken_Surface(Surface * surface, bool flag);
bool Decrypt_Serial(char * buffer);
void Clear_Slot_Lists(void);
void Fill_Slots(void);
void Reset_Slots(void);
void Clear_Vector(DynamicVectorClass<NodeNameType *> * vector);
void Send_Join_Queries(int gamenow, int playernow, int chatnow, int init = 0);
int __fastcall Request_To_Join(int index, char flag);
void __fastcall Unjoin_Game(int game_index);
void __fastcall Reject_Join(NodeNameType * node);
bool Net2ReadyToGo(int load_game);
bool Net2Callback(void);
void Net2ServiceGameList(void);
void __fastcall Net2SetAccept(char * who, int status);
int __fastcall Net2GetAccept(char * who);
void RA2Lan_Get_Join_Responses(void);
void Send_Slot_Names(void);
void PregameSetup(void);
void Handle_Reset_Ready(void);
void FUN_005E3630(void);
void __fastcall Seat_First_Player(int slot);
bool __fastcall FUN_005E93F0(NodeNameType * slot);
bool __fastcall Is_AI_Entry(NodeNameType * slot);
bool __fastcall FUN_005E9470(NodeNameType * slot);
int __fastcall Get_AI_Difficulty(NodeNameType * slot);
int Count_AI_Slots(void);
bool __fastcall FUN_005E96A0(int color);
bool __fastcall Is_Color_Taken(int start);
int __fastcall FUN_005E97A0(NodeNameType * slot);
NodeNameType * __fastcall FUN_005E9800(int kind);
NodeNameType * __fastcall FUN_005E8BF0(wchar_t const * name);
NodeNameType * __fastcall FUN_005EDFC0(WideWstring * name);
int __fastcall Is_Host_Name(wchar_t const * name);
bool Is_Host(void);
MultiplayerGameMode * First_Game_Mode(void);
int Game_Mode_Total(void);
wchar_t * __fastcall Narrow_To_Wide(char const * text);
char * __fastcall FUN_007350C0(wchar_t const * text);
WideWstring __fastcall Wide_From_7_Bit(Wstring const & text);
void __fastcall WideToCharString(char * dest, wchar_t const * src, int count);
void __fastcall FUN_005E2EF0(HWND window, MultiplayerGameMode * mode);
void __fastcall Set_Skirmish_Dialog_Text(HWND window);
bool __fastcall FUN_005EE100(Wstring const & name);
extern "C" uint32_t arc4random_uniform(uint32_t);

static RA2MenuDialog * Lobby = NULL;
static int Screen = 0;
static std::vector<RA2MenuItem> Messages;
static bool OwnControlsLocked = false;
static bool AcceptFlashing = false;

static struct {
	bool Host;
	bool Join;
	int Players;
	char Name[20];
	char Map[64];
	unsigned int Next;
} Auto = { false, false, 2, "", "", 0 };

static wchar_t const * Text(char const * label)
{
	return StringTable::LoadString(label, NULL, __FILE__, __LINE__);
}

int RA2Lan_Dialog_ID(void)
{
	return Screen;
}

/*
** Messages
*/

static void Show_Messages(void)
{
	if (Lobby == NULL || Lobby->Control(ID_MESSAGES) == NULL) return;
	Lobby->List_Clear(ID_MESSAGES);
	for (size_t i = 0; i < Messages.size(); i++) Lobby->List_Add(ID_MESSAGES, Messages[i].Text);
	RA2MenuControl * list = Lobby->Control(ID_MESSAGES);
	int hidden = (int)Messages.size() - list->Visible_Rows();
	list->TopIndex = hidden > 0 ? hidden : 0;
}

// Adds one message, broken at spaces into lines that fit the message list.
static void Add_Message(wchar_t const * text)
{
	int width = 560;
	while (*text) {
		RA2MenuItem line;
		int length = 0;
		int space = 0;
		while (text[length] && text[length] != L'\n' && length < 126) {
			line.Text[length] = text[length];
			line.Text[length + 1] = 0;
			if (BitFont::Instance != NULL && BitFont::Instance->String_Pixel_Width(line.Text, 0) > width) break;
			if (text[length] == L' ') space = length;
			length++;
		}
		bool ended = text[length] == 0 || text[length] == L'\n';
		if (!ended && space > 0) length = space;
		if (length == 0 && !ended) length = 1;
		line.Text[length] = 0;
		line.Data = 0;
		Messages.push_back(line);
		text += length;
		while (*text == L' ' || *text == L'\n') text++;
	}
	if (Messages.size() > MESSAGE_LINES) Messages.erase(Messages.begin(), Messages.end() - MESSAGE_LINES);
	Show_Messages();
}

void __cdecl PMessagePrintf(int, const wchar_t * fmt, ...)
{
	wchar_t buffer[1024];
	memset(buffer, 0, sizeof(buffer));
	va_list va;
	va_start(va, fmt);
	vswprintf(buffer, fmt, va);
	va_end(va);
	buffer[1023] = 0;
	Add_Message(buffer);
}

static void Send_Chat(void)
{
	wchar_t text[CHAT_LIMIT + 1];
	wcsncpy(text, Lobby->Get_Text(ID_CHAT), CHAT_LIMIT);
	text[CHAT_LIMIT] = 0;
	Lobby->Set_Text(ID_CHAT, L"");
	if (text[0] == 0) return;
	PMessagePrintf(ColorMe, L"[%s] %s", Narrow_To_Wide(Session.Handle), text);

	GlobalPacketType packet;
	memset(&packet, 0, sizeof(packet));
	packet.Command = NET_MESSAGE;
	strcpy(packet.Name, Session.Handle);
	memcpy(packet.Message.Buf, text, (wcslen(text) + 1) * sizeof(wchar_t));
	packet.Message.Color = ColorUser;
	packet.Message.NameCRC = Compute_Name_CRC_W(Session.GameName);

	DynamicVectorClass<NodeNameType *> & list = JoinState == JOIN_CONFIRMED ? Session.Players : Session.Chat;
	for (int i = 1; i < list.Count(); i++) {
		Ipx.Send_Global_Message(&packet, sizeof(packet), 1, &list[i]->Address);
		Call_Back();
	}
}

/*
** Screens
*/

static void Draw_Status(Surface & surface, int id, char const * picture)
{
	RA2MenuControl * control = Lobby->Control(id);
	Surface * image = SurfaceCache.GetSurface(picture, NULL);
	if (control == NULL || !control->IsVisible || image == NULL) return;
	Rect const & area = control->Area;
	Rect source = image->Get_Rect();
	int left = area.X + (area.Width - source.Width) / 2;
	int top = area.Y + (area.Height - source.Height) / 2;
	for (int y = 0; y < source.Height; y++) {
		for (int x = 0; x < source.Width; x++) {
			int color = image->Get_Pixel(Point2D(x, y));
			if (color != 0xF81F) surface.Put_Pixel(Point2D(left + x, top + y), color);
		}
	}
}

// Draws the map picture, and beside each slot the host or accepted mark of its player.
static void Draw_Lobby(RA2MenuDialog & dialog, Surface & surface, void *)
{
	if (Screen != SCREEN_HOST && Screen != SCREEN_GUEST) return;
	if (MultiplayerMapPreview != NULL) MultiplayerMapPreview->Blit_Preview(RA2Menu_Handle(&dialog));
	for (int i = 0; i < SLOTS; i++) {
		NodeNameType * slot = Session.Slots[i];
		if (!FUN_005E93F0(slot)) continue;
		if (Is_Host_Name(slot->Name)) {
			Draw_Status(surface, ID_STATUS + i, "wolhost.pcx");
		} else if (slot->Slot.Unknown77) {
			Draw_Status(surface, ID_STATUS + i, "wolacpt.pcx");
		}
	}
}

static bool Teams_Allowed(void)
{
	return Session.MPGameMode != NULL && Session.MPGameMode->AlliesAllowed;
}

static int Slot_Limit(void)
{
	int limit = Session.ScenarioMaxPlayers;
	return limit < 0 ? 0 : limit > SLOTS ? SLOTS : limit;
}

struct SlotSetup {
	int Country;
	int Color;
	int Start;
	int Team;
};

static SlotSetup Get_Setup(int i)
{
	SlotSetup setup = { RANDOM, RANDOM, RANDOM, RANDOM };
	NodeNameType * slot = Session.Slots[i];
	if (FUN_005E93F0(slot)) {
		setup.Country = slot->Get_Country();
		setup.Color = slot->Get_Color();
		setup.Start = slot->Get_Start();
		setup.Team = slot->Get_Team();
	} else if (Is_AI_Entry(slot)) {
		setup.Country = Session.Options.AISlots.Countries[i];
		setup.Color = Session.Options.AISlots.Colors[i];
		setup.Start = Session.Options.AISlots.Starts[i];
		setup.Team = Session.Options.AISlots.Allies[i];
	}
	return setup;
}

static bool Color_Free(int color, int slot)
{
	return Get_Setup(slot).Color == color || !FUN_005E96A0(color);
}

static bool Start_Free(int start, int slot)
{
	return Get_Setup(slot).Start == start || !Is_Color_Taken(start);
}

static void Select_Data(int id, int data)
{
	int index = Lobby->List_Find_Data(id, data);
	Lobby->List_Set_Sel(id, index < 0 ? 0 : index);
}

static bool Combo_Is_Open(int id)
{
	RA2MenuControl * control = Lobby->Control(id);
	return control != NULL && control->IsPressed;
}

static void Refresh_Slot(int i)
{
	NodeNameType * slot = Session.Slots[i];
	bool shown = i < Slot_Limit();
	bool person = FUN_005E93F0(slot);
	bool computer = Is_AI_Entry(slot);
	bool host = Screen == SCREEN_HOST;
	bool mine = i == Session.LocalSlot;
	bool editable = host ? (mine || computer) : (mine && !OwnControlsLocked);
	SlotSetup setup = Get_Setup(i);

	int type = Slot_Control_Id(i);
	int country = FUN_004E37D0(i);
	int color = FUN_004E41D0(i);
	int start = FUN_004E4E60(i);
	int team = FUN_004E5940(i);

	Lobby->Show(type, shown);
	Lobby->Show(ID_STATUS + i, shown);
	Lobby->Show(country, shown);
	Lobby->Show(color, shown);
	Lobby->Show(start, shown);
	Lobby->Show(team, shown);
	Lobby->Enable(type, person || host);
	Lobby->Enable(country, editable);
	Lobby->Enable(color, editable);
	Lobby->Enable(start, editable);
	Lobby->Enable(team, editable && Teams_Allowed());

	if (!Combo_Is_Open(type)) {
		Lobby->List_Clear(type);
		if (person) Lobby->List_Add(type, slot->Name, 0);
		if (host && !mine) {
			Lobby->List_Add(type, LobbyOpenEntry->Name, 2);
			Lobby->List_Add(type, LobbyClosedEntry->Name, 3);
			Lobby->List_Add(type, LobbyEasyAIEntry->Name, 4);
			Lobby->List_Add(type, LobbyNormalAIEntry->Name, 5);
			Lobby->List_Add(type, LobbyHardAIEntry->Name, 6);
			Select_Data(type, person ? 0 : FUN_005E97A0(slot));
		} else {
			if (!person && slot != NULL) Lobby->List_Add(type, slot->Name, 0);
			Lobby->List_Set_Sel(type, 0);
		}
	}

	if (!Combo_Is_Open(country)) {
		Lobby->List_Clear(country);
		Lobby->List_Add(country, Text("GUI:RandomEx"), RANDOM);
		for (int k = 0; k < HouseTypes.Count(); k++) {
			HouseTypeClass * house = HouseTypes[k];
			if (house && house->IsMultiplay && house->House >= 0 && house->House <= 9 && *house->UIName) {
				Lobby->List_Add(country, house->UIName, house->House);
			}
		}
		Select_Data(country, setup.Country);
	}

	if (!Combo_Is_Open(color)) {
		Lobby->List_Clear(color);
		Lobby->List_Add(color, Text("GUI:RandomAsSymbols"), RANDOM);
		for (int k = 0; k < 8; k++) {
			if (Color_Free(k, i)) Lobby->List_Add(color, DAT_008B4038[k].Abbrev ? DAT_008B4038[k].Abbrev : L"", k);
		}
		Select_Data(color, setup.Color);
	}

	if (!Combo_Is_Open(start)) {
		Lobby->List_Clear(start);
		Lobby->List_Add(start, Text("GUI:RandomAsSymbols"), RANDOM);
		for (int k = 0; k < Slot_Limit(); k++) {
			wchar_t name[8];
			swprintf(name, L"%d", k + 1);
			if (Start_Free(k, i)) Lobby->List_Add(start, name, k);
		}
		Select_Data(start, setup.Start);
	}

	if (!Combo_Is_Open(team)) {
		Lobby->List_Clear(team);
		if (Session.MPGameMode == NULL || Session.MPGameMode->vt_entry_2C() < 0) Lobby->List_Add(team, Text(DAT_00822BF8), RANDOM);
		for (int k = 0; k < 4; k++) Lobby->List_Add(team, (wchar_t const *)DAT_008B3FC0[k].Text, k);
		Select_Data(team, setup.Team);
	}
}

static void Refresh_Slots(void)
{
	if (Lobby == NULL || (Screen != SCREEN_HOST && Screen != SCREEN_GUEST)) return;
	for (int i = 0; i < SLOTS; i++) Refresh_Slot(i);
	if (Screen == SCREEN_GUEST) {
		bool accepted = Session.Players.Count() > 0 && Session.Players[0]->Slot.Unknown77 != 0;
		Lobby->Enable(ID_ACCEPT, DAT_00AC11C2 && !accepted);
	}
}

void __fastcall _Net2DisplayUsers(bool)
{
	if (Lobby == NULL) return;
	if (Screen != SCREEN_LIST) {
		Refresh_Slots();
		return;
	}
	Lobby->List_Clear(ID_USERS);
	if (CurGame == 0) {
		Lobby->List_Add(ID_USERS, Narrow_To_Wide(Session.Handle));
		for (int i = 1; i < Session.Chat.Count(); i++) Lobby->List_Add(ID_USERS, Session.Chat[i]->Name);
	} else {
		for (int i = 0; i < Session.Players.Count(); i++) Lobby->List_Add(ID_USERS, Session.Players[i]->Name);
	}
}

void Net2DisplayGameList(void)
{
	if (Lobby == NULL || Screen != SCREEN_LIST) return;
	int count = Session.Games.Count();
	if (CurGame >= count) CurGame = count - 1;
	if (CurGame < 0) CurGame = 0;

	Lobby->List_Clear(ID_GAMES);
	Lobby->List_Add(ID_GAMES, Text("TXT_LOBBY"));
	for (int i = 1; i < count; i++) {
		NodeNameType * game = Session.Games[i];
		wchar_t line[80];
		swprintf(line, Text(game->Game.IsOpen ? "TXT_THATGUYS_GAME" : "TXT_THATGUYS_GAME_BRACKET"), game->Name);
		Lobby->List_Add(ID_GAMES, line);
	}
	Lobby->List_Set_Sel(ID_GAMES, CurGame);
}

void DisplayGameopts(HWND, BOOL initialize)
{
	if (Lobby == NULL || (Screen != SCREEN_HOST && Screen != SCREEN_GUEST)) return;
	if (initialize) {
		Lobby->Slider_Set_Range(ID_SPEED, 0, 6);
		Lobby->Slider_Set_Range(ID_CREDITS, Rule->MinMoney, Rule->MPMaxMoney);
		Lobby->Slider_Set_Range(ID_UNITS, Rule->MinUnitCount, Rule->MaxUnitCount);
	}
	Lobby->Slider_Set_Pos(ID_SPEED, 6 - Session.Options.GameSpeed);
	Lobby->Slider_Set_Pos(ID_CREDITS, Session.Options.Credits);
	Lobby->Slider_Set_Pos(ID_UNITS, Session.Options.UnitCount);
	Lobby->Set_Check(ID_SHORT_GAME, Session.Options.ShortGame);
	Lobby->Set_Check(ID_SUPERWEAPONS, Session.Options.SWAllowed);
	Lobby->Set_Check(ID_BUILD_OFF_ALLY, Session.Options.BuildOffAlly);
	Lobby->Set_Check(ID_MCV, Session.Options.MCVRedeploy);
	Lobby->Set_Check(ID_CRATES, Session.Options.Goodies);
}

static void Load_Preview(void)
{
	delete MultiplayerMapPreview;
	MultiplayerMapPreview = NULL;
	if (Session.ScenarioFileName[0] == 0 || !CCFileClass(Session.ScenarioFileName).Is_Available()) return;
	MultiplayerMapPreview = new MapPreviewClass;
	MultiplayerMapPreview->Read_INI_Preview(Session.ScenarioFileName);
}

static void Show_Map(void)
{
	if (Lobby == NULL) return;
	FUN_005E2EF0(RA2Menu_Handle(Lobby), Session.MPGameMode);
	Set_Skirmish_Dialog_Text(RA2Menu_Handle(Lobby));
	Load_Preview();
}

static void Close_Screen(void)
{
	if (Lobby != NULL) {
		RA2Menu_Unregister_Handle(Lobby);
		delete Lobby;
		Lobby = NULL;
		if (Screen != SCREEN_LIST) FUN_0072CF90();
	}
	Screen = 0;
	delete MultiplayerMapPreview;
	MultiplayerMapPreview = NULL;
}

static void Open_Screen(int screen)
{
	Close_Screen();
	if (screen != SCREEN_LIST) FUN_0072CF40();
	Lobby = new RA2MenuDialog(screen);
	Screen = screen;
	RA2Menu_Register_Handle(Lobby);
	Lobby->Draw_Callback = Draw_Lobby;
	Lobby->Set_Text(0x695, L"");
	Lobby->Edit_Set_Limit(ID_CHAT, CHAT_LIMIT);
	Show_Messages();
}

static void Enable_List(bool enable)
{
	if (Lobby == NULL || Screen != SCREEN_LIST) return;
	Lobby->Enable(ID_NAME, enable);
	Lobby->Enable(ID_JOIN, enable);
	Lobby->Enable(ID_NEW, enable);
	Lobby->Enable(ID_GAMES, enable);
}

void RA2Lan_Join_Failed(void)
{
	Enable_List(true);
}

static void Open_List(void)
{
	Open_Screen(SCREEN_LIST);
	Lobby->Show(ID_OBSERVE, false);
	Lobby->Show(0x75f, false);
	Lobby->Show(0x760, false);
	Lobby->Edit_Set_Limit(ID_NAME, NAME_LIMIT);
	Lobby->Set_Text(ID_NAME, Narrow_To_Wide(Session.Handle));

	CurGame = 0;
	Net2IsGameListActive = true;
	Session.Options.ScenarioDescription[0] = 0;
	Session.PrefColor = Session.Color;
	Session.ColorIdx = Session.Color2;
	Session.GameName[0] = 0;
	Clear_Vector(&Session.Games);
	Clear_Vector(&Session.Players);
	Clear_Vector(&Session.Chat);

	NodeNameType * who = new NodeNameType;
	memset(who, 0, sizeof(*who));
	wcscpy(who->Name, Narrow_To_Wide(Session.Handle));
	Session.Chat.Add(who);

	NodeNameType * game = new NodeNameType;
	memset(game, 0, sizeof(*game));
	Session.Games.Add(game);

	Send_Join_Queries(1, 0, 1, 1);
	Net2DisplayGameList();
	_Net2DisplayUsers(false);
}

void RA2Lan_Open_Guest(void)
{
	Open_Screen(SCREEN_GUEST);
	Init_Color_Entries();
	FUN_004E5AC0();
	OwnControlsLocked = false;
	AcceptFlashing = false;
	DAT_00AC11C2 = false;
	static int const host_only[] = { ID_SPEED, ID_CREDITS, ID_UNITS, ID_SHORT_GAME, ID_CRATES, ID_MCV, ID_BUILD_OFF_ALLY, ID_SUPERWEAPONS };
	for (int id : host_only) Lobby->Enable(id, false);
	Set_Scenario_Info_From_Index(-1);
	Session.ScenarioMaxPlayers = SLOTS;
	Net2SetAccept(NULL, 0);
	DisplayGameopts(NULL, TRUE);
	Refresh_Slots();
}

/*
** Lobby state
*/

static void Clear_AI(int i)
{
	Session.Options.AISlots.Difficulties[i] = -1;
	Session.Options.AISlots.Countries[i] = -1;
	Session.Options.AISlots.Colors[i] = -1;
	Session.Options.AISlots.Starts[i] = -1;
	Session.Options.AISlots.Allies[i] = -1;
}

static void Set_Entry(int i, NodeNameType * entry)
{
	NodeNameType * old = Session.Slots[i];
	if (entry == NULL || entry == old) return;
	Session.Slots[i] = entry;
	if (FUN_005E93F0(old)) Reject_Join(old);
	Clear_AI(i);
	if (Is_AI_Entry(entry)) {
		Session.Options.AISlots.Difficulties[i] = Get_AI_Difficulty(entry);
		Session.Options.AISlots.Countries[i] = RANDOM;
		Session.Options.AISlots.Colors[i] = RANDOM;
		Session.Options.AISlots.Starts[i] = RANDOM;
		Session.Options.AISlots.Allies[i] = Session.MPGameMode ? Session.MPGameMode->vt_entry_30() : RANDOM;
	}
	Session.Options.AIPlayers = Count_AI_Slots();
}

// Withdraws the acceptance of every player but the host.
void FUN_005E9850(void)
{
	for (int i = 0; i < Session.Players.Count(); i++) {
		if (!Is_Host_Name(Session.Players[i]->Name)) Session.Players[i]->Slot.Unknown77 = 0;
	}
	Refresh_Slots();
}

// Locks a guest's own choices once accepted, and frees them again.
void __fastcall FUN_005EDDE0(HWND, bool enable)
{
	OwnControlsLocked = !enable;
	Refresh_Slots();
}

void Refresh_Selected_Mode(void)
{
	if (Session.MPGameMode != NULL) Session.MPGameMode->vt_entry_94();
}

void Receive_Random_Map_Preview(void)
{
}

// Lights the accept button on and off once the host has asked for it, until it is pressed.
static void Flash_Accept(void)
{
	if (!AcceptFlashing || Lobby == NULL || Screen != SCREEN_GUEST) return;
	static bool lit = false;
	bool now = Lobby->Is_Enabled(ID_ACCEPT) && SDL_GetTicks() / 400 % 2 != 0;
	if (now != lit) Lobby->Control(ID_ACCEPT)->IsHover = now;
	lit = now;
	if (!Lobby->Is_Enabled(ID_ACCEPT)) AcceptFlashing = false;
}

// The host's request to accept the game.
void FUN_005E2340(void)
{
	if (Net2GetAccept(NULL) == 1) return;
	PMessagePrintf(-1, Text("GUI:HostGameStartJoiner"));
	AcceptFlashing = true;
}

void FUN_005E23A0(void)
{
}

void __fastcall Set_Slot_Names(wchar_t * list)
{
	wchar_t text[200];
	int length = 0;
	while (length < 199) {
		wchar_t c;
		memcpy(&c, (char const *)list + length * sizeof(wchar_t), sizeof(c));
		if (c == 0) break;
		text[length++] = c;
	}
	text[length] = 0;
	if (length == 0) return;
	Fill_Slots();

	wchar_t * token = text;
	for (int i = 0; i < SLOTS && *token; i++) {
		wchar_t * end = wcschr(token, L',');
		if (end != NULL) *end = 0;
		WideWstring wide(token);
		NodeNameType * node = FUN_005EDFC0(&wide);
		if (node == NULL) node = FUN_005E8BF0(token);
		Session.Slots[i] = node != NULL ? node : LobbyWaitingEntry;
		if (Session.Players.Count() > 0 && node == Session.Players[0]) Session.LocalSlot = i;
		if (end == NULL) break;
		token = end + 1;
	}
}

static bool Set_Player(char const * who, SlotSetup const & setup)
{
	bool changed = false;
	for (int i = 0; i < SLOTS; i++) {
		NodeNameType * slot = Session.Slots[i];
		if (!FUN_005E93F0(slot) || stricmp(FUN_007350C0(slot->Name), who) != 0) continue;
		if (slot->Get_Country() != setup.Country) { slot->Set_Country(setup.Country); changed = true; }
		if (slot->Get_Start() != setup.Start) { slot->Set_Start(setup.Start); changed = true; }
		if (slot->Get_Team() != setup.Team) { slot->Set_Team(setup.Team); changed = true; }
		if (slot->Get_Color() != setup.Color) slot->Set_Color(setup.Color);
		if (slot == Session.Players[0]) Session.PrefColor = setup.Color;
		break;
	}
	return changed;
}

static bool Next_Int(char ** save, char const * stops, int & value)
{
	char * token = strtok_r(NULL, stops, save);
	if (token == NULL) return false;
	value = atoi(token);
	return true;
}

// Whether this copy holds the very map the host chose; fills in the map's local description.
static bool Find_Map(void)
{
	for (int i = 0; i < Session.Scenarios.Count(); i++) {
		MultiMission * map = Session.Scenarios[i];
		if (stricmp(Session.ScenarioFileName, map->Get_Filename()) != 0) continue;
		CCFileClass file(map->Get_Filename());
		if (!file.Is_Available() || file.Size() != (int)Session.ScenarioFileLength) continue;
		if (Session.ScenarioDigest[0] != 0 && map->Get_Digest()[0] != 0 && strcmp(Session.ScenarioDigest, map->Get_Digest()) != 0) continue;
		wcscpy(Session.Options.ScenarioDescription, map->Description());
		return true;
	}
	return false;
}

static void Withdraw_Acceptance(void)
{
	Handle_Reset_Ready();
	if (Net2GetAccept(NULL) == 1) {
		Net2SetAccept(NULL, 0);
		char reply[] = "A0";
		SendPublicGameopts(reply);
	}
	FUN_005EDDE0(NULL, true);
}

// The host's full description of the game: options, map, players and computer players.
static bool Decode_Options(char * string)
{
	static char last[520];
	char * save = NULL;
	int value[12];
	char * token = strtok_r(string, ",", &save);
	if (token == NULL) return false;
	value[0] = atoi(token);
	for (int i = 1; i < 12; i++) {
		if (!Next_Int(&save, ",", value[i])) return false;
	}
	char * description = strtok_r(NULL, ",", &save);
	int max_players, official, length;
	if (description == NULL || !Next_Int(&save, ",", max_players) || !Next_Int(&save, ",", official) || !Next_Int(&save, ",", length)) return false;
	char * file = strtok_r(NULL, ",", &save);
	if (file == NULL || strpbrk(file, "/\\") != NULL) return false;
	char * digest = save;
	char * players = digest != NULL ? strchr(digest, ':') : NULL;
	if (players == NULL) return false;
	*players++ = 0;

	bool same_map = max_players == Session.ScenarioMaxPlayers && (official != 0) == Session.ScenarioIsOfficial &&
		(unsigned)length == Session.ScenarioFileLength && stricmp(file, Session.ScenarioFileName) == 0 &&
		strcmp(digest, Session.ScenarioDigest) == 0 && Session.Options.ScenarioDescription[0] != 0;

	Seed = value[0];
	Options.GameSpeed = value[1];
	Session.Options.GameSpeed = value[2];
	Session.Options.Credits = value[3];
	Session.Options.UnitCount = value[4];
	Session.Options.ShortGame = value[5] != 0;
	Session.Options.SWAllowed = value[6] != 0;
	Session.Options.BuildOffAlly = value[7] != 0;
	Session.Options.MCVRedeploy = value[8] != 0;
	Session.Options.Goodies = value[9] != 0;
	Session.Options.MPModeIndex = value[10];
	Options.CampDifficulty = (decltype(Options.CampDifficulty))value[11];
	Session.Options.FogOfWar = false;
	Session.Options.BridgeDestruction = true;
	Session.Options.HarvTruce = false;
	Session.Options.CrapEngineers = false;

	Session.ScenarioMaxPlayers = max_players;
	Session.ScenarioIsOfficial = official != 0;
	Session.ScenarioFileLength = length;
	snprintf(Session.ScenarioFileName, sizeof(Session.ScenarioFileName), "%s", file);
	snprintf(Session.ScenarioDigest, sizeof(Session.ScenarioDigest), "%s", digest);
	strcpy(Scen->ScenarioName, Session.ScenarioFileName);
	Scen->Scenario = -1;
	Frame = 0;
	Session.CommProtocol = COMM_PROTOCOL_MULTI_E_COMP;

	MultiplayerGameMode * mode = MultiplayerGameMode::Get(Session.Options.MPModeIndex);
	bool same_mode = mode == Session.MPGameMode;
	if (!same_mode) {
		if (Session.MPGameMode != NULL) Session.MPGameMode->vt_entry_9C();
		Session.MPGameMode = mode;
		if (mode != NULL) mode->vt_entry_20();
	}
	if (mode != NULL && (!same_map || !same_mode)) {
		mode->vt_entry_24();
		mode->UnfixAlliances();
	}

	if (!same_map) {
		bool found = Find_Map();
		if (!found) {
			WideWstring wide = Wide_From_7_Bit(description);
			wcsncpy(Session.Options.ScenarioDescription, wide.get(), 44);
			Session.Options.ScenarioDescription[44] = 0;
		}
		DAT_00AC11C2 = found || !Session.ScenarioIsOfficial;
		char const * state = found ? "K1" : DAT_00AC11C2 ? "K2" : "K0";
		if (!found) PMessagePrintf(-1, Text(DAT_00AC11C2 ? "GUI:JoinerMapTransfer" : "GUI:JoinerNoMap"), Session.Options.ScenarioDescription);
		SendPublicGameopts(state);
	}
	if (!same_map || !same_mode) Show_Map();

	// Anything but the random seed that differs from the last description needs accepting again.
	char * rest = strchr(last, ',');
	char now[520];
	snprintf(now, sizeof(now), "0,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,", value[2], value[3], value[4], value[5], value[6], value[7], value[8], value[9], value[10], value[11]);
	char * computers = strstr(players, "@:");
	if (computers != NULL) snprintf(now + strlen(now), sizeof(now) - strlen(now), "%s", computers);
	bool changed = !same_map || rest == NULL || strcmp(last, now) != 0;
	snprintf(last, sizeof(last), "%s", now);

	char const * stops = ",:";
	token = strtok_r(players, stops, &save);
	while (token != NULL && strcmp(token, "@") != 0) {
		SlotSetup setup;
		if (!Next_Int(&save, stops, setup.Country) || !Next_Int(&save, stops, setup.Color) ||
			!Next_Int(&save, stops, setup.Start) || !Next_Int(&save, stops, setup.Team)) return false;
		for (int i = 0; i < 3; i++) strtok_r(NULL, stops, &save);
		if (stricmp(token, Session.Handle) == 0) Session.Color = setup.Color;
		if (Set_Player(token, setup)) changed = true;
		token = strtok_r(NULL, stops, &save);
	}

	AISlotsType & ai = Session.Options.AISlots;
	Session.Options.AIPlayers = 0;
	for (int k = 0; k < SLOTS; k++) {
		if (!Next_Int(&save, stops, ai.Difficulties[k]) || !Next_Int(&save, stops, ai.Countries[k]) ||
			!Next_Int(&save, stops, ai.Colors[k]) || !Next_Int(&save, stops, ai.Starts[k]) || !Next_Int(&save, stops, ai.Allies[k])) break;
		if (ai.Countries[k] != -1) Session.Options.AIPlayers++;
	}

	DisplayGameopts(NULL, FALSE);
	if (changed) Withdraw_Acceptance();
	Refresh_Slots();
	return !same_map;
}

bool DecodePubGameopt(char * options, char * name)
{
	char string[520];
	snprintf(string, sizeof(string), "%s", options);
	switch (string[0]) {
		case 'A':
			Net2SetAccept(name, atoi(string + 1));
			return false;
		case 'K':
			if (Is_Host()) Set_Player_Map_State(name, string[1] == '1' ? 1 : string[1] == '2' ? 2 : 0);
			return false;
		default:
			if (Is_Host() || !Is_Host_Name(Narrow_To_Wide(name))) return false;
			return Decode_Options(string);
	}
}

/*
** Host
*/

// Leaves the computer players and choices ready for the next time this copy hosts.
static void Save_Options(void)
{
	SessionOptionsClass & lan = Session.LAN;
	lan.MPGameMode = Session.Options.MPModeIndex;
	lan.ScenIndex = Session.Options.ScenarioIndex;
	for (int i = 1; i < SLOTS; i++) {
		lan.SlotData[i][0] = FUN_005E97A0(Session.Slots[i]);
		SlotSetup setup = Get_Setup(i);
		lan.SlotData[i][1] = setup.Country;
		lan.SlotData[i][2] = setup.Color;
	}
	lan.GameSpeed = Session.Options.GameSpeed;
	lan.Credits = Session.Options.Credits;
	lan.UnitCount = Session.Options.UnitCount;
	lan.ShortGame = Session.Options.ShortGame;
	lan.SuperWeaponsAllowed = Session.Options.SWAllowed;
	lan.BuildOffAlly = Session.Options.BuildOffAlly;
	lan.MCVRepacks = Session.Options.MCVRedeploy;
	lan.CratesAppear = Session.Options.Goodies;
}

static bool Mode_Offered(MultiplayerGameMode * mode)
{
	return mode != NULL && !mode->vt_entry_04();
}

static void Auto_Choose_Map(void)
{
	for (int i = 0; i < Session.Scenarios.Count(); i++) {
		if (strcasecmp(Session.Scenarios[i]->Get_Filename(), Auto.Map) == 0) Session.LAN.ScenIndex = i;
	}
}

static void Restore_Options(void)
{
	SessionOptionsClass & lan = Session.LAN;
	if (Auto.Host && Auto.Map[0]) Auto_Choose_Map();
	MultiplayerGameMode * mode = lan.MPGameMode >= 1 && lan.MPGameMode <= Game_Mode_Total() ? MultiplayerGameMode::Get(lan.MPGameMode) : NULL;
	if (!Mode_Offered(mode)) mode = First_Game_Mode();

	int index = lan.ScenIndex >= 0 && lan.ScenIndex < Session.Scenarios.Count() ? lan.ScenIndex : 0;
	if (!mode->IsMapAllowed(Session.Scenarios[index]) || Session.Scenarios[index]->Is_Random_Map()) {
		index = mode->FirstValidMapIndex();
		if (index == -1) {
			mode = First_Game_Mode();
			index = mode->FirstValidMapIndex();
		}
	}
	Session.MPGameMode = mode;
	Session.Options.MPModeIndex = mode->MPModeIndex;
	Session.Options.ScenarioIndex = index;
	Set_Scenario_Info_From_Index(index);
	mode->vt_entry_20();
	mode->vt_entry_24();
	mode->vt_entry_18();
	mode->UnfixAlliances();
	Session.Players[0]->Set_Team(mode->vt_entry_2C());

	for (int i = 1; i < SLOTS; i++) {
		int kind = lan.SlotData[i][0];
		if (kind < 3 || kind > 6 || i >= Slot_Limit()) continue;
		Set_Entry(i, FUN_005E9800(kind));
		if (kind == 3) continue;
		int country = lan.SlotData[i][1];
		int color = lan.SlotData[i][2];
		if (country >= 0 && country <= 9) Session.Options.AISlots.Countries[i] = country;
		if (color >= 0 && color < 8 && !FUN_005E96A0(color)) Session.Options.AISlots.Colors[i] = color;
	}

	Session.Options.GameSpeed = lan.GameSpeed;
	Session.Options.Credits = lan.Credits;
	Session.Options.UnitCount = lan.UnitCount;
	Session.Options.ShortGame = lan.ShortGame;
	Session.Options.SWAllowed = lan.SuperWeaponsAllowed;
	Session.Options.BuildOffAlly = lan.BuildOffAlly;
	Session.Options.MCVRedeploy = lan.MCVRepacks;
	Session.Options.Goodies = lan.CratesAppear;
	Session.Options.FogOfWar = false;
	Session.Options.BridgeDestruction = true;
	Session.Options.HarvTruce = false;
	Session.Options.CrapEngineers = false;
}

static void Tell_Guests(bool names)
{
	if (names) Send_Slot_Names();
	PumpGameopts(true, false);
	Refresh_Slots();
}

static bool Host_Game(void)
{
	if (Session.Handle[0] == 0) {
		WWMessageBox().Process(Text("TXT_NAME_BLANK"), Text("TXT_OK"), NULL, NULL);
		return false;
	}
	for (int i = 0; i < Session.Games.Count(); i++) {
		if (stricmp(FUN_007350C0(Session.Games[i]->Name), Session.Handle) == 0) {
			WWMessageBox().Process(Text("TXT_GAMENAME_MUSTBE_UNIQUE"), Text("TXT_OK"), NULL, NULL);
			return false;
		}
	}

	wcscpy(Session.GameName, Narrow_To_Wide(Session.Handle));
	Session.NetOpen = true;
	Session.NetStealth = false;
	Session.PlayingAgainstVersion = VerNum.Version_Number();
	VerNum.Init_Clipping();
	Clear_Vector(&Session.Players);

	NodeNameType * who = new NodeNameType;
	memset(who, 0, sizeof(*who));
	wcscpy(who->Name, Narrow_To_Wide(Session.Handle));
	strcpy(who->Player.Serial, SerialNumber);
	int country = Session.Chosen_House();
	who->Set_Country(country == -3 ? RANDOM : country);
	who->Set_Color(Session.Chosen_Color());
	who->Set_Start(RANDOM);
	who->Set_Team(RANDOM);
	who->Slot.Unknown77 = 1;
	Session.Players.Add(who);

	DAT_008316A4 = -1;
	Clear_Slot_Lists();
	Reset_Slots();
	Seat_First_Player(0);
	JoinState = JOIN_CONFIRMED;

	NodeNameType * game = new NodeNameType;
	memset(game, 0, sizeof(*game));
	wcscpy(game->Name, Narrow_To_Wide(Session.Handle));
	game->Game.IsOpen = true;
	game->Game.LastTime = TickCount;
	Session.Games.Add(game);
	CurGame = Session.Games.Count() - 1;

	Seed = (int)arc4random_uniform(0x7fff);
	Open_Screen(SCREEN_HOST);
	Init_Color_Entries();
	FUN_004E5AC0();
	Restore_Options();
	DisplayGameopts(NULL, TRUE);
	Show_Map();
	Refresh_Slots();
	return true;
}

static void Choose_Map(void)
{
	int old_map = Session.Options.ScenarioIndex;
	int old_mode = Session.Options.MPModeIndex;
	bool chosen = Scenario_Dialog(NULL) == IDOK;
	if (chosen) {
		int limit = Slot_Limit();
		bool eject = false;
		for (int i = limit; i < SLOTS; i++) {
			if (FUN_005E9470(Session.Slots[i])) eject = true;
		}
		if (eject && WWMessageBox().Process(Text("GUI:EjectPlayers"), Text("GUI:Ok"), Text("GUI:Cancel"), NULL) != 0) chosen = false;
	}
	if (!chosen) {
		Session.Options.MPModeIndex = old_mode;
		Session.Options.ScenarioIndex = old_map;
		Set_Scenario_Info_From_Index(old_map);
		Show_Map();
		return;
	}

	MultiplayerGameMode * mode = MultiplayerGameMode::Get(Session.Options.MPModeIndex);
	if (mode != Session.MPGameMode) {
		if (Session.MPGameMode != NULL) Session.MPGameMode->vt_entry_9C();
		Session.MPGameMode = mode;
		mode->vt_entry_20();
	}
	mode->vt_entry_24();
	mode->vt_entry_18();
	mode->UnfixAlliances();
	Set_Scenario_Info_From_Index(Session.Options.ScenarioIndex);

	int limit = Slot_Limit();
	for (int i = 0; i < SLOTS; i++) {
		NodeNameType * slot = Session.Slots[i];
		if (i >= limit && slot != LobbyOpenEntry) Set_Entry(i, LobbyOpenEntry);
		slot = Session.Slots[i];
		if (FUN_005E93F0(slot)) {
			if (slot->Get_Start() >= limit) slot->Set_Start(RANDOM);
			slot->Set_Team(mode->vt_entry_2C());
		} else if (Is_AI_Entry(slot)) {
			if (Session.Options.AISlots.Starts[i] >= limit) Session.Options.AISlots.Starts[i] = RANDOM;
			Session.Options.AISlots.Allies[i] = mode->vt_entry_30();
		}
	}
	FUN_005E9850();
	Show_Map();
	Tell_Guests(true);
}

// The player's new choice in a country, colour, start or team list, or false for another control.
static bool Read_Choice(int id, int & slot, SlotSetup & setup)
{
	int country = FUN_004E3830(id);
	int color = FUN_004E4230(id);
	int start = FUN_004E4EC0(id);
	int team = FUN_004E59A0(id);
	slot = country >= 0 ? country : color >= 0 ? color : start >= 0 ? start : team;
	if (slot < 0) return false;
	int picked = (int)Lobby->List_Data(id, Lobby->List_Get_Sel(id));
	setup = Get_Setup(slot);
	if (country >= 0) setup.Country = picked;
	else if (color >= 0) setup.Color = picked;
	else if (start >= 0) setup.Start = picked;
	else setup.Team = picked;
	return true;
}

static void Store_Setup(int i, SlotSetup const & setup)
{
	NodeNameType * slot = Session.Slots[i];
	if (FUN_005E93F0(slot)) {
		slot->Set_Country(setup.Country);
		slot->Set_Color(setup.Color);
		slot->Set_Start(setup.Start);
		slot->Set_Team(setup.Team);
		if (i == Session.LocalSlot) {
			Session.Set_Side(setup.Country, true);
			Session.Set_Color(setup.Color, true);
			Session.PrefColor = setup.Color;
		}
	} else if (Is_AI_Entry(slot)) {
		Session.Options.AISlots.Countries[i] = setup.Country;
		Session.Options.AISlots.Colors[i] = setup.Color;
		Session.Options.AISlots.Starts[i] = setup.Start;
		Session.Options.AISlots.Allies[i] = setup.Team;
	}
}

static void Host_Control(int id)
{
	int slot;
	SlotSetup setup;
	int entry = Control_Slot(id);
	if (entry > 0) {
		int kind = (int)Lobby->List_Data(id, Lobby->List_Get_Sel(id));
		if (kind != 0) {
			Set_Entry(entry, FUN_005E9800(kind));
			Tell_Guests(true);
		}
		return;
	}
	if (Read_Choice(id, slot, setup)) {
		Store_Setup(slot, setup);
		Tell_Guests(false);
		return;
	}
	switch (id) {
		case ID_CHOOSE_MAP:
			Choose_Map();
			return;
		case ID_START:
			_netresponse = ID_START;
			return;
		case ID_CANCEL:
			_netresponse = ID_CANCEL;
			return;
	}
	Session.Options.GameSpeed = 6 - Lobby->Slider_Get_Pos(ID_SPEED);
	Session.Options.Credits = Lobby->Slider_Get_Pos(ID_CREDITS);
	Session.Options.UnitCount = Lobby->Slider_Get_Pos(ID_UNITS);
	Session.Options.ShortGame = Lobby->Is_Checked(ID_SHORT_GAME);
	Session.Options.SWAllowed = Lobby->Is_Checked(ID_SUPERWEAPONS);
	Session.Options.BuildOffAlly = Lobby->Is_Checked(ID_BUILD_OFF_ALLY);
	Session.Options.MCVRedeploy = Lobby->Is_Checked(ID_MCV);
	Session.Options.Goodies = Lobby->Is_Checked(ID_CRATES);
}

static void Accept_Game(void)
{
	if (Session.Players.Count() == 0) return;
	Session.Players[0]->Slot.Unknown77 = 1;
	char reply[] = "A1";
	SendPublicGameopts(reply);
	FUN_005EDDE0(NULL, false);
}

static void Guest_Control(int id)
{
	int slot;
	SlotSetup setup;
	if (id == ID_CANCEL) {
		_netresponse = ID_CANCEL;
	} else if (id == ID_ACCEPT) {
		Accept_Game();
	} else if (Read_Choice(id, slot, setup) && slot == Session.LocalSlot) {
		Store_Setup(slot, setup);
		char choice[64];
		sprintf(choice, "R%d,%d,%d,%d", setup.Country, setup.Color, setup.Start, setup.Team);
		SendPrivateGameopts(FUN_007350C0(Session.GameName), choice);
		Refresh_Slots();
	}
}

/*
** Game list
*/

// Takes the typed name, without the characters the game's messages use as separators.
static void Take_Name(void)
{
	wchar_t const * typed = Lobby->Get_Text(ID_NAME);
	wchar_t name[NAME_LIMIT + 1];
	int length = 0;
	for (; *typed && length < NAME_LIMIT; typed++) {
		if (*typed == L',' || *typed == L':' || *typed == L'@' || (*typed == L' ' && length == 0)) continue;
		name[length++] = *typed;
	}
	name[length] = 0;
	char handle[MPLAYER_NAME_MAX];
	::WideToCharString(handle, name, -1);
	if (strcmp(handle, Session.Handle) == 0) return;
	strcpy(Session.Handle, handle);
	wcscpy(Session.Chat[0]->Name, Narrow_To_Wide(Session.Handle));
	Send_Join_Queries(0, 0, 1, 0);
	_Net2DisplayUsers(false);
}

static void Select_Game(int index)
{
	if (index < 0 || index >= Session.Games.Count() || JoinState > JOIN_NOTHING) return;
	bool changed = index != CurGame;
	CurGame = index;
	Lobby->List_Set_Sel(ID_GAMES, index);
	wcscpy(Session.GameName, Session.Games[index]->Name);
	if (changed) {
		Clear_Vector(&Session.Players);
		Send_Join_Queries(1, 1, 1, 0);
	}
	_Net2DisplayUsers(false);
}

static void Join_Game(void)
{
	Take_Name();
	Session.NetStealth = false;
	Session.Write_MultiPlayer_Settings();
	if (Request_To_Join(CurGame, 0)) {
		JoinState = JOIN_WAIT_CONFIRM;
		Enable_List(false);
	}
}

static void List_Control(int id)
{
	static unsigned int last_click = 0;
	switch (id) {
		case ID_GAMES: {
			int index = Lobby->List_Get_Sel(ID_GAMES);
			unsigned int now = SDL_GetTicks();
			bool twice = index == CurGame && index > 0 && now - last_click < 500;
			last_click = now;
			Select_Game(index);
			if (twice) Join_Game();
			break;
		}
		case ID_JOIN:
			Join_Game();
			break;
		case ID_NEW:
			Take_Name();
			Host_Game();
			break;
		case ID_BACK:
			_netresponse = ID_BACK;
			break;
	}
}

/*
** Command line: --lan-host starts a game once enough players have accepted; --lan-join joins the
** first open game and accepts it.
*/

bool RA2_Lan_Argument(char const * arg)
{
	char const * value = strchr(arg, '=');
	value = value != NULL ? value + 1 : "";
	if (strncmp(arg, "--lan-host", 10) == 0) {
		Auto.Host = true;
		if (atoi(value) > 1) Auto.Players = atoi(value);
	} else if (strcmp(arg, "--lan-join") == 0) {
		Auto.Join = true;
	} else if (strncmp(arg, "--lan-name=", 11) == 0) {
		snprintf(Auto.Name, NAME_LIMIT + 1, "%s", value);
	} else if (strncmp(arg, "--lan-map=", 10) == 0) {
		snprintf(Auto.Map, sizeof(Auto.Map), "%s", value);
	} else {
		return false;
	}
	return true;
}

bool RA2_Lan_Pending(void)
{
	return Auto.Host || Auto.Join;
}

static void Auto_Step(void)
{
	unsigned int now = SDL_GetTicks();
	if (!RA2_Lan_Pending() || now < Auto.Next) return;
	Auto.Next = now + 1000;
	if (Auto.Host) {
		if (Screen == SCREEN_LIST) {
			if (!Host_Game()) Auto.Host = false;
		} else if (Screen == SCREEN_HOST && Session.Players.Count() >= Auto.Players) {
			bool ready = true;
			for (int i = 1; i < Session.Players.Count(); i++) {
				if (!Session.Players[i]->Slot.Unknown77 || !Session.Players[i]->Slot.Unknown7F) ready = false;
			}
			if (ready) {
				Auto.Host = false;
				_netresponse = ID_START;
			}
		}
	} else if (Screen == SCREEN_LIST && JoinState == JOIN_NOTHING) {
		for (int i = 1; i < Session.Games.Count(); i++) {
			if (Session.Games[i]->Game.IsOpen) {
				Select_Game(i);
				Join_Game();
				break;
			}
		}
	} else if (Screen == SCREEN_GUEST && Lobby->Is_Enabled(ID_ACCEPT)) {
		Accept_Game();
	}
}

/*
** Entry point
*/

// Every player starts at the chosen speed; the host's timing events adjust it from there.
static void Set_Frame_Timing(void)
{
	int speed = Session.Options.GameSpeed;
	Options.GameSpeed = speed;
	Session.DesiredFrameRate = speed <= 0 ? 60 : (speed == 1 ? 45 : 60 / speed);
	Session.FrameSendRate = 5;
	Session.LatencyFudge = 0;
	Session.PrecalcMaxAhead = 0;
	Session.PrecalcDesiredFrameRate = 0;
	int response = (int)Ipx.Global_Response_Time() / 8;
	int rounded = (response + Session.FrameSendRate - 1) / Session.FrameSendRate * Session.FrameSendRate;
	Session.MaxAhead = MAX(rounded, NETWORK_MIN_MAX_AHEAD * Session.FrameSendRate);
}

// Whether the game can start now; says why not in the message list.
static bool Can_Start(void)
{
	int count = Session.Players.Count();
	if (count <= 1) {
		PMessagePrintf(-1, Text("TXT_ONLY_ONE"));
		return false;
	}
	for (int i = 1; i < count; i++) {
		if (Session.Players[i]->Slot.Unknown7F == 0) {
			PMessagePrintf(-1, Text("GUI:HostNoMap"), Session.Players[i]->Name, Session.Options.ScenarioDescription);
			return false;
		}
	}
	int waypoints = RandomMapWaypointCount(Session.Options.ScenarioIndex);
	if (waypoints < Session.Options.AIPlayers + count) {
		PMessagePrintf(-1, Text("TXT_SCENARIO_TOO_SMALL"), waypoints);
		return false;
	}
	WideWstring message;
	if (!Session.MPGameMode->vt_entry_14(&message)) {
		PMessagePrintf(-1, L"%s", message.get());
		return false;
	}
	int team = Get_Setup(0).Team;
	bool enemies = team < 0;
	for (int i = 1; i < SLOTS; i++) {
		if (FUN_005E9470(Session.Slots[i]) && Get_Setup(i).Team != team) enemies = true;
	}
	if (!enemies) {
		PMessagePrintf(-1, Text("TXT_CANNOT_ALLY"));
		return false;
	}
	for (int i = 0; i < count; i++) {
		if (Session.Players[i]->Slot.Unknown77 == 0) {
			FUN_005E3630();
			PMessagePrintf(-1, Text("GUI:HostGameStartHost"));
			return false;
		}
	}
	return true;
}

static void Start_Host(void)
{
	int i;
	Net2GameStarted = true;
	Save_Options();
	MultiplayerGameMode * mode = Session.MPGameMode;
	mode->vt_entry_68();
	Session.Assign_Random_Choices();
	PumpGameopts(true, true);
	Send_Slot_Names();
	mode->vt_entry_64();
	PregameSetup();
	Set_Frame_Timing();
	Ipx.Set_Timing(MAX(TIMER_SECOND / 2, (int)Ipx.Global_Response_Time() + 2), (unsigned int)-1, 10 * TIMER_SECOND);

	GlobalPacketType packet;
	memset(&packet, 0, sizeof(packet));
	packet.Command = NET_GO;
	packet.ResponseTime.OneWay = Session.MaxAhead;
	for (i = 1; i < Session.Players.Count(); i++) {
		Ipx.Send_Global_Message(&packet, sizeof(packet), 1, &Session.Players[i]->Address);
	}

	int responses[MAX_PLAYERS];
	memset(responses, 0, sizeof(responses));
	int answered = 0;
	CDTimerClass<SystemTimerClass> timer;
	timer = 20 * TIMER_SECOND;
	while (answered < Session.Players.Count() - 1 && timer) {
		Lobby->Process();
		Call_Back();
		while (Ipx.Get_Global_Message(&Session.GPacket, &Session.GPacketlen, &Session.GAddress, &Session.GProductID)) {
			int command = Session.GPacket.Command;
			if (command != NET_REQ_SCENARIO && command != NET_READY_TO_GO) continue;
			for (i = 1; i < Session.Players.Count(); i++) {
				if (Session.Players[i]->Address == Session.GAddress && !responses[i]) {
					responses[i] = command;
					answered++;
				}
			}
		}
	}
	Close_Screen();
	Darken_Surface(NULL, true);

	memset(Session.ScenarioRequests, 0, sizeof(Session.ScenarioRequests));
	Session.RequestCount = 0;
	for (i = 1; i < Session.Players.Count(); i++) {
		if (responses[i] == NET_REQ_SCENARIO) Session.ScenarioRequests[Session.RequestCount++] = i;
	}
	if (Session.RequestCount > 0) Send_Remote_File(Scen->ScenarioName, GAME_IPX, false, true);

	Ipx.Set_Timing(MAX((int)Ipx.Global_Response_Time() + 2, TIMER_SECOND / 2), (unsigned int)-1, MAX(2 * TIMER_SECOND, (int)Ipx.Global_Response_Time() * 8));
}

static void Leave_Game(void)
{
	if (Screen == SCREEN_HOST) Save_Options();
	Unjoin_Game(CurGame);
	CDTimerClass<SystemTimerClass> timeout;
	timeout = 2 * TIMER_SECOND;
	while (Ipx.Global_Num_Send() > 0 && timeout) {
		if (Ipx.Service() == 0) break;
		Call_Back();
	}
	JoinState = JOIN_NOTHING;
	Net2GameStarted = false;
	Reset_Slots();
}

// Connects directly to the other players of this game, and tells the player about each.
static void Connect_Players(void)
{
	if (!RA2_Internet_Selected() || RA2_Lan == NULL) return;
	static std::vector<unsigned int> told;
	RA2InternetInterfaceClass * server = (RA2InternetInterfaceClass *)RA2_Lan;
	unsigned int ids[MAX_PLAYERS];
	int count = 0;
	if (Screen == SCREEN_HOST || Screen == SCREEN_GUEST || Net2GameStarted) {
		for (int i = 1; i < Session.Players.Count() && count < MAX_PLAYERS; i++) {
			NetNumType net;
			NetNodeType node;
			Session.Players[i]->Address.Get_Address(net, node);
			memcpy(&ids[count], node, sizeof(ids[count]));
			bool direct = ids[count] != 0 && server->Is_Direct(ids[count]);
			if (direct && std::find(told.begin(), told.end(), ids[count]) == told.end()) {
				told.push_back(ids[count]);
				PMessagePrintf(ColorSystem, L"Connected directly to %s.", Session.Players[i]->Name);
			}
			count++;
		}
	}
	if (count == 0) told.clear();
	server->Set_Partners(ids, count);
}

// Tells the player when the connection to the game server changes.
static void Watch_Server(void)
{
	static int shown = -1;
	if (!RA2_Internet_Selected() || RA2_Lan == NULL) return;
	RA2InternetInterfaceClass * server = (RA2InternetInterfaceClass *)RA2_Lan;
	if (Messages.empty()) shown = -1;
	int state = server->State();
	if (state == shown) return;
	shown = state;
	switch (state) {
		case RA2InternetInterfaceClass::CONNECTING: PMessagePrintf(ColorSystem, L"Connecting to the game server..."); break;
		case RA2InternetInterfaceClass::CONNECTED:
			if (server->Players_Online() > 0) PMessagePrintf(ColorSystem, L"Connected to the game server. Players online: %d", server->Players_Online());
			else PMessagePrintf(ColorSystem, L"Connected to the game server.");
			if (Screen == SCREEN_LIST) Send_Join_Queries(1, 0, 1, 1);
			break;
		case RA2InternetInterfaceClass::LOST: PMessagePrintf(ColorSystem, L"The game server does not answer. Still trying..."); break;
		case RA2InternetInterfaceClass::NOT_FOUND: PMessagePrintf(ColorSystem, L"The game server was not found. Still trying..."); break;
		case RA2InternetInterfaceClass::FULL: PMessagePrintf(ColorSystem, L"The game server is full."); break;
	}
}

static bool Finish(bool started)
{
	Auto.Host = Auto.Join = false;
	if (started) Connect_Players();
	Close_Screen();
	Messages.clear();
	if (RA2_Lan != NULL) RA2_Lan->Set_Searching(false);
	Session.NetOpen = false;
	Session.Write_MultiPlayer_Settings();
	return started;
}

static void Choose_Identity(void)
{
	// The host turns away a second player with the same serial, so every run has its own.
	for (int i = 0; i < SERIAL_MAX - 1; i++) SerialNumber[i] = (char)('0' + arc4random_uniform(10));
	SerialNumber[SERIAL_MAX - 1] = 0;

	char unnamed[MPLAYER_NAME_MAX];
	::WideToCharString(unnamed, Text("TXT_NONAME"), -1);
	if (Auto.Name[0]) {
		strcpy(Session.Handle, Auto.Name);
	} else if (Session.Handle[0] == 0 || strcmp(Session.Handle, unnamed) == 0) {
		sprintf(Session.Handle, "Player %d", 100 + (int)arc4random_uniform(900));
	}
}

bool Net2Remote_Connect(void)
{
	RulesID = RulesClass::Get_Rule_Unique_ID();
	RulesClass::Load_Art_INI();
	ArtID = RulesClass::Get_Art_Unique_ID();
	AIID = RulesClass::Get_AI_Unique_ID();
	Choose_Identity();
	if (RA2_Lan != NULL) RA2_Lan->Set_Searching(true);

	Ipx.Set_Timing(TIMER_SECOND / 2, (unsigned int)-1, 10 * TIMER_SECOND);
	Session.NetStealth = false;
	Session.GameName[0] = 0;
	Session.NetOpen = true;
	Game::ObserverMode = 0;
	Net2GameStarted = false;
	JoinState = JOIN_NOTHING;
	_netresponse = 0;
	Messages.clear();
	Open_List();

	for (;;) {
		Ipx.Service();
		int id = Lobby->Process();
		if (Lobby->Quit_Requested()) id = Screen == SCREEN_LIST ? ID_BACK : ID_CANCEL;
		// Return is the key that reports the chat line while taking its focus away.
		RA2MenuControl * chat = Lobby->Control(ID_CHAT);
		if (id == ID_CHAT && chat->Edit != NULL && !chat->Edit->Has_Focus()) {
			Send_Chat();
			chat->Edit->Set_Focus();
		}
		Flash_Accept();
		if (Screen == SCREEN_LIST) {
			RA2MenuControl * name = Lobby->Control(ID_NAME);
			if (name->Edit != NULL && !name->Edit->Has_Focus()) Take_Name();
			List_Control(id);
		} else if (id != 0) {
			if (Screen == SCREEN_HOST) Host_Control(id);
			else Guest_Control(id);
		}

		if (_netresponse == 0) {
			Call_Back();
			Send_Join_Queries(0, 0, 0, 0);
			RA2Lan_Get_Join_Responses();
			if (Screen == SCREEN_HOST) PumpGameopts(false, false);
			Net2ServiceGameList();
			Watch_Server();
			Connect_Players();
			Auto_Step();
			if (JoinState == JOIN_WAIT_CONFIRM && !DAT_00AC0230) {
				Unjoin_Game(CurGame);
				JoinState = JOIN_NOTHING;
				Send_Join_Queries(0, 0, 1, 0);
				PMessagePrintf(ColorSystem, Text("TXT_REQUEST_DENIED"));
				VocClass::PlayGlobal(Rule->SystemError, 1.0f, 0x2000);
				Enable_List(true);
			}
			if (JoinState == JOIN_REJECTED && Screen == SCREEN_LIST) JoinState = JOIN_NOTHING;
		}

		int response = _netresponse;
		_netresponse = 0;
		if (response == ID_BACK && Screen == SCREEN_LIST) {
			if (JoinState > JOIN_NOTHING) Unjoin_Game(CurGame);
			Clear_Slot_Lists();
			Fill_Slots();
			Clear_Vector(&Session.Players);
			Clear_Vector(&Session.Games);
			Clear_Vector(&Session.Chat);
			JoinState = JOIN_NOTHING;
			Ipx.Service();
			return Finish(false);
		}
		if (response == ID_CANCEL && Screen != SCREEN_LIST) {
			Leave_Game();
			Open_List();
		}
		if (response == ID_START && Screen == SCREEN_HOST && Can_Start()) {
			Start_Host();
			return Finish(true);
		}
		if (response == IDOK && Screen == SCREEN_GUEST) {
			Close_Screen();
			Net2GameStarted = true;
			if (!Net2ReadyToGo(0)) {
				Leave_Game();
				Open_List();
				continue;
			}
			PregameSetup();
			int max_ahead = Session.MaxAhead;
			Set_Frame_Timing();
			Session.MaxAhead = MAX(max_ahead, Session.MaxAhead);
			return Finish(true);
		}
	}
}
