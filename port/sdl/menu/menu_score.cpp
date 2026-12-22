// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

// The score table shown after a skirmish or network battle.

#include "menu_dialog.h"

#include "globals.h"
#include "scenario.h"
#include "scheme.h"
#include "session.h"
#include "stringtable.h"
#include "surface.h"
#include "theme.h"

#include <algorithm>

enum {
	ID_CONTINUE = 0x6d1,
	ID_TITLE = 0x694,
	ID_GAME = 0x6d2,
	ID_TIME = 0x3ea,
	ROWS = 8,
};

static int const RowControls[ROWS][5] = {
	{ 0x411, 0x419, 0x6a3, 0x6a5, 0x6a6 },
	{ 0x412, 0x41a, 0x6a4, 0x6a7, 0x6a8 },
	{ 0x413, 0x41b, 0x6a9, 0x6aa, 0x6ab },
	{ 0x414, 0x41c, 0x6ac, 0x6ad, 0x6ae },
	{ 0x415, 0x41d, 0x6af, 0x6b0, 0x6b1 },
	{ 0x416, 0x41e, 0x6b2, 0x6b3, 0x6b4 },
	{ 0x417, 0x41f, 0x6b5, 0x6b6, 0x6b7 },
	{ 0x418, 0x420, 0x6b8, 0x6b9, 0x6ba },
};
// The header's two pictures, then one bar behind each row.
static int const Pictures[2 + ROWS] = { 0x790, 0x791, 0x78f, 0x792, 0x793, 0x794, 0x795, 0x796, 0x797, 0x798 };

void MP_Tally_Scores(void);
void __fastcall Format_Time(wchar_t * buffer, int seconds);
Surface * __fastcall FUN_005CA110(int index);
void __fastcall ODFillRectTrans(Rect * rect, Surface * surface, unsigned short color, int alpha);

static wchar_t const * Text(char const * label)
{
	return StringTable::LoadString(label, NULL, __FILE__, __LINE__);
}

static bool Higher_Score(MPlayerScoreType const * a, MPlayerScoreType const * b)
{
	return a->Score[0] > b->Score[0];
}

static void Draw_Table(RA2MenuDialog & dialog, Surface & surface, void *)
{
	RA2MenuControl * first = dialog.Control(ID_GAME);
	RA2MenuControl * last = Session.NumScores > 0 ? dialog.Control(RowControls[Session.NumScores - 1][4]) : NULL;
	if (first != NULL && last != NULL) {
		Rect area(first->Area.X - 4, first->Area.Y - 8, last->Area.X + last->Area.Width - first->Area.X + 8,
			last->Area.Y + last->Area.Height - first->Area.Y + 16);
		ODFillRectTrans(&area, &surface, 0, 0x9f);
	}
	for (int i = 0; i < 2 + Session.NumScores; i++) {
		RA2MenuControl * control = dialog.Control(Pictures[i]);
		Surface * picture = FUN_005CA110(i);
		if (control == NULL || picture == NULL) continue;
		Rect source = picture->Get_Rect();
		surface.Blit_From(Rect(control->Area.X, control->Area.Y, source.Width, source.Height), *picture, source, false, true);
	}
}

void RA2Menu_Score_Init(RA2MenuDialog & dialog)
{
	wchar_t text[64];
	Theme.Play_Song(Theme.From_Name("SCORE"));
	swprintf(text, Text("TXT_GAME"), Session.GamesPlayed);
	dialog.Set_Text(ID_GAME, text);
	dialog.Set_Text(ID_TITLE, Text(Session.Type == GAME_SKIRMISH ? "GUI:SkirmishScore" : "GUI:MultiplayerScore"));
	Format_Time(text, Scen->ElapsedTimer.Value() / 60);
	dialog.Set_Text(ID_TIME, text);

	MP_Tally_Scores();
	MPlayerScoreType * order[MAX_MULTI_NAMES];
	for (int i = 0; i < Session.NumScores; i++) order[i] = &Session.Score[i];
	std::stable_sort(order, order + Session.NumScores, Higher_Score);

	for (int i = 0; i < Session.NumScores && i < ROWS; i++) {
		MPlayerScoreType const & score = *order[i];
		int const value[4] = { score.Kills[0], score.Lost[0], score.Built[0], score.Score[0] };
		RGBClass rgb = ColorSchemes[score.Scheme]->HSV;
		dialog.Set_Text(RowControls[i][0], score.Name);
		for (int k = 0; k < 5; k++) {
			if (k > 0) {
				swprintf(text, L"%d", value[k - 1]);
				dialog.Set_Text(RowControls[i][k], text);
			}
			RA2MenuControl * control = dialog.Control(RowControls[i][k]);
			if (control != NULL) control->TextColor = RGB(rgb.Get_Red(), rgb.Get_Green(), rgb.Get_Blue());
		}
	}
	dialog.Draw_Callback = Draw_Table;
}
