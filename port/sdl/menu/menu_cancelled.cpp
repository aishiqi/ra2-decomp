// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

// Dialog entry points the SDL shell does not draw: each behaves as if the player cancelled it,
// and the Win32 window helpers behind them do nothing.

#include "menu_api.h"
#include "menu_dialog.h"

#include "campaignscore.h"
#include "globals.h"
#include "modemgst.h"
#include "modemhst.h"
#include "mpcoop.h"
#include "msgbox.h"
#include "options.h"
#include "radar.h"
#include "session.h"
#include "sounddlg.h"
#include "stringtable.h"
#include "widewstring.h"

#include <stdarg.h>

class BitFont;
class Surface;

int DAT_00B76B14;

static wchar_t const * Text(char const * label)
{
	return StringTable::LoadString(label, NULL, __FILE__, __LINE__);
}

int RA2Menu_Reconnect_Abort_Requested(void)
{
	return 0;
}

namespace UI {
	void __fastcall EndDialog(HWND window) {}
	int __fastcall StandardWndProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) { return 0; }
}

namespace OwnerDraw {
	void Display_Dialog(HWND window) {}
	HWND Custom_Message_Box(wchar_t const * btn1txt, wchar_t const * btn2txt, bool * cancelled) { return NULL; }
	void Set_Custom_Message_Box_Text(HWND window, wchar_t const * text) {}
	char const * __fastcall GetTooltipStringLabel(HWND window, HWND control) { return NULL; }
}

bool __fastcall FUN_00623CD0(wchar_t const * text)
{
	return WWMessageBox().Process(text, Text("TXT_OK"), Text("TXT_CANCEL"), NULL) == 0;
}

bool __fastcall FUN_006242B0(HWND control)
{
	return false;
}

int ODMessageBox(const wchar_t * text, int type, bool (*callback)(void), bool large)
{
	if (type == 4) {
		return WWMessageBox().Process(text, Text("TXT_YES"), Text("TXT_NO"), NULL) == 0 ? 6 : 7;
	}
	if (type == 1) {
		return WWMessageBox().Process(text, Text("TXT_OK"), Text("TXT_CANCEL"), NULL) == 0 ? 1 : 2;
	}
	WWMessageBox().Process(text, Text("TXT_OK"), NULL, NULL);
	return 1;
}

int CALLBACK FUN_00470D30(HWND window, UINT message, WPARAM wparam, LPARAM lparam) { return 0; }
int CALLBACK FUN_005C9B10(HWND window, UINT message, WPARAM wparam, LPARAM lparam) { return 0; }
int CALLBACK Score_Dialog_Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) { return 0; }

void CampaignScoreClass::Show(DynamicVectorClass<MPlayerScoreType *> list, int a6, bool a7, int a8, wchar_t const * name)
{
}

bool OptionsClass::Hotkey_Dialog(void)
{
	return false;
}

void SoundControlsClass::Dialog(void)
{
}

void RadarClass::FUN_00658330(HWND dialog, int index, HouseClass * house)
{
}

void RadarClass::FUN_006586D0(void)
{
}

HFONT Ez_Create_Font(HDC hdc, const char * face_name, int decipt_width, int decipt_height, int angle)
{
	return NULL;
}

bool WS_Destroy_Dialog(HWND window, int id)
{
	return false;
}

int __fastcall Do_Random_Map_Dialog(bool (*callback)())
{
	return IDCANCEL;
}

void __fastcall Do_Web_Page_Dialog(const char * page)
{
}

bool ModemGuest::Dialog(void) { return false; }
void ModemGuest::ReadDialog(void) {}
void ModemGuest::SetOther(const wchar_t * name, int color, int house) {}
void ModemGuest::SetSettings(void) {}
void ModemGuest::DrawMessage(const wchar_t * name, int color, const wchar_t * message) {}
void ModemGuest::ReceivePreview(void) {}
bool ModemHost::Dialog(void) { return false; }
bool ModemHost::Receive(bool silent) { return false; }
void ModemHost::SendGameOptions(void) {}
void ModemHost::DrawMessage(const wchar_t * name, int color, const wchar_t * message) {}

void MPCooperative::vt_entry_78(HWND dialog) {}
void MPCooperative::FUN_005C21D0(HWND dialog, bool show) {}
void MPCooperative::FUN_005C23B0(HWND dialog, int control) {}
void MPCooperative::DrawTeamDropdown(HWND list, DynamicVectorClass<MultiMission const *> * maps, MultiMission const * selected) {}
void MPCooperative::vt_entry_90(void) {}
void MPCooperative::vt_entry_94(void) {}

bool Net2Remote_Connect(void) { return false; }
void Net2DisplayGameList(void) {}
void __fastcall _Net2DisplayUsers(bool x) {}
void FUN_005E2340(void) {}
void FUN_005E23A0(void) {}

void __cdecl PMessagePrintf(int color, const wchar_t * fmt, ...) {}
void _DrawMessage(int color, const wchar_t * message, HWND window) {}
int Get_Selected_Scenario_Row(void) { return -1; }
void __fastcall FUN_005EBA00(HWND dialog) {}
void __fastcall FUN_005EBC00(HWND dialog, int start) {}
void __fastcall FUN_005EC9F0(HWND dialog, int id, NodeNameType * node, int mode) {}
void __fastcall FUN_005EDDE0(HWND dialog, bool enable) {}
bool __fastcall Slots_Need_Confirm(HWND dialog, int limit, bool arg1, bool arg2) { return false; }
void __fastcall Update_Observer_Buttons(HWND dialog) {}

void DoFindPage(void) {}
bool WOL_Wait_Callback(void) { return false; }
void __fastcall Close_Wonline_Wait(unsigned int mask) {}
void __fastcall Show_Wait_Window(int id, WideWstring const & text, char flag) {}
void __fastcall Draw_Player_List(int keep_selection, bool flag) {}
void Show_Joiner_Status(void) {}
void Open_Buddy_Dialog(void) {}
int Login_WOL(void) { return -1; }
int __fastcall Join_WOL_Lobby(HWND win, bool flag) { return 0; }
int __fastcall Request_And_Wait_Server_List(int sku) { return 0; }
int Select_WDT_Location(void) { return 0; }
int __fastcall WDT_Setup_Game(bool first_time) { return 0; }
int FUN_00798DE0(void) { return -1; }
int FUN_00799D30(void) { return -1; }
int FUN_0079F140(bool first_time) { return 0; }
int FUN_0079FC40(void) { return 0; }
void FUN_007A27D0(void) {}
