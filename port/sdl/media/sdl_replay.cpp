// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

// Skirmish recording and playback on the game's own RECORD.BIN machinery: with --record a skirmish
// is written to Replays/, and --replay plays one back in an inspector mode that gives no orders.

#include "always.h"
#include "ccfile.h"
#include "globals.h"
#include "goptions.h"
#include "multiplayer.h"
#include "options.h"
#include "scenario.h"
#include "session.h"
#include "mouse.h"
#include "keyboard.h"
#include "rect.h"
#include "tab.h"
#include "ra2_sdl.h"
#include <dirent.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <string>
#include <vector>

bool Load_Recording_Values(CCFileClass & file);
bool Set_Scenario_Info_From_Index(int index);
extern MouseClass Map;
void Compute_Game_CRC(void);
extern unsigned int DAT_00AC51FC;
extern int Frame;
void RA2_Window_Set_Title(char const * title);
std::string RA2_Window_Get_Title(void);
void RA2_Set_Clock_Scale(double scale);
void __fastcall FUN_006CFD20(int button, int slot);
extern Rect * DAT_00B0FC68;
extern int DAT_00B0CC24;
extern int DAT_00B0CC38;
extern int DAT_00B0CD38;
extern int DAT_00B0CB50;

static char const SETUP_MAGIC[8] = { 'R', 'A', '2', 'S', 'E', 'T', 'U', 'P' };
static int const SETUP_VERSION = 1;
static char const REPLAY_DIR[] = "Replays";
static void Set_Speed(int index);
static double const SPEEDS[] = { 0.25, 0.5, 1, 2, 4, 8, 1000 };
static int const SPEED_STEPS = sizeof(SPEEDS) / sizeof(SPEEDS[0]);
static int const NORMAL_SPEED = 2;

static struct {
	bool Record;
	char RecordPath[512];
	bool Pending;
	char ReplayPath[512];
	int StartSpeed;
	int Speed;
	bool StatusShown;
	std::vector<unsigned char> Setup;
	char ActivePath[512];
	bool Playing;
	bool Paused;
	std::string BaseTitle;
	OptionsClass SavedOptions;
	FILE * CrcLog;
	bool CrcOpened;
	bool HavePrevious;
	int PreviousFrame;
	bool BarCleared;
	bool CenterRequest;
} Replay = { false, "", false, "", NORMAL_SPEED, NORMAL_SPEED };

static char const * Session_Block(void)
{
	return Session.Handle;
}

static size_t Session_Block_Size(void)
{
	return (char const *)(&Session.Side2 + 1) - Session.Handle;
}

static void Append(std::vector<unsigned char> & out, void const * data, size_t size)
{
	unsigned char const * bytes = (unsigned char const *)data;
	out.insert(out.end(), bytes, bytes + size);
}

static std::string Newest_Replay(void)
{
	std::string best;
	time_t best_time = 0;
	DIR * dir = opendir(REPLAY_DIR);
	if (dir == NULL) return best;
	while (struct dirent * entry = readdir(dir)) {
		size_t n = strlen(entry->d_name);
		if (n < 5 || strcasecmp(entry->d_name + n - 4, ".rec") != 0) continue;
		std::string path = std::string(REPLAY_DIR) + "/" + entry->d_name;
		struct stat info;
		if (stat(path.c_str(), &info) == 0 && info.st_mtime >= best_time) {
			best_time = info.st_mtime;
			best = path;
		}
	}
	closedir(dir);
	return best;
}

bool RA2_Replay_Argument(char const * arg)
{
	char const * value = strchr(arg, '=');
	value = value != NULL ? value + 1 : "";
	if (strcmp(arg, "--record") == 0 || strncmp(arg, "--record=", 9) == 0) {
		Replay.Record = true;
		snprintf(Replay.RecordPath, sizeof(Replay.RecordPath), "%s", value);
	} else if (strcmp(arg, "--no-record") == 0) {
		Replay.Record = false;
	} else if (strcmp(arg, "--replay") == 0 || strncmp(arg, "--replay=", 9) == 0) {
		Replay.Pending = true;
		snprintf(Replay.ReplayPath, sizeof(Replay.ReplayPath), "%s", value);
	} else if (strncmp(arg, "--replay-speed=", 15) == 0) {
		double scale = strcmp(value, "max") == 0 ? SPEEDS[SPEED_STEPS - 1] : atof(value);
		Replay.StartSpeed = NORMAL_SPEED;
		for (int i = 0; i < SPEED_STEPS; i++) {
			if (scale >= SPEEDS[i]) Replay.StartSpeed = i;
		}
	} else {
		return false;
	}
	return true;
}

bool RA2_Replay_Pending(void)
{
	return Replay.Pending;
}

/*
** Called when the skirmish screen starts a game: with --record, keeps the setup the game is about
** to be built from and turns on the game's recording into a new file.
*/
void RA2_Replay_Begin_Recording(void)
{
	if (!Replay.Record) return;
	if (Replay.RecordPath[0] != 0) {
		snprintf(Replay.ActivePath, sizeof(Replay.ActivePath), "%s", Replay.RecordPath);
	} else {
		mkdir(REPLAY_DIR, 0755);
		time_t now = time(NULL);
		char stamp[32];
		strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", localtime(&now));
		snprintf(Replay.ActivePath, sizeof(Replay.ActivePath), "%s/%s.rec", REPLAY_DIR, stamp);
	}

	std::vector<unsigned char> & setup = Replay.Setup;
	setup.clear();
	Append(setup, SETUP_MAGIC, sizeof(SETUP_MAGIC));
	Append(setup, &SETUP_VERSION, sizeof(SETUP_VERSION));
	int type = Session.Type;
	Append(setup, &type, sizeof(type));
	Append(setup, &Session.Options, sizeof(Session.Options));
	Append(setup, Session_Block(), Session_Block_Size());
	int count = Session.Players.Count();
	Append(setup, &count, sizeof(count));
	for (int i = 0; i < count; i++) {
		Append(setup, Session.Players[i], sizeof(NodeNameType));
	}

	Session.RecordFile.Set_Name(Replay.ActivePath);
	Session.Record = true;
	fprintf(stderr, "[replay] recording to %s\n", Replay.ActivePath);
}

void RA2_Replay_Write_Setup(CCFileClass & file)
{
	if (!Replay.Setup.empty()) {
		file.Write(&Replay.Setup[0], (int)Replay.Setup.size());
	}
}

template <class T> static bool Read_Value(CCFileClass & file, T & value)
{
	return file.Read(&value, sizeof(value)) == (int)sizeof(value);
}

static void Set_Game_Mode(int index)
{
	MultiplayerGameMode * mode = MultiplayerGameMode::Get(index);
	if (mode != Session.MPGameMode) {
		if (Session.MPGameMode != NULL) Session.MPGameMode->vt_entry_9C();
		if (mode != NULL) mode->vt_entry_20();
	}
	Session.MPGameMode = mode;
}

/*
** Called from the skirmish screen when --replay was given: reads the recording's header and
** setup and leaves the game set to play it back instead of starting a new one.
*/
bool RA2_Replay_Start(void)
{
	Replay.Pending = false;
	std::string path = Replay.ReplayPath[0] != 0 ? std::string(Replay.ReplayPath) : Newest_Replay();
	if (path.empty()) {
		fprintf(stderr, "[replay] no recording found in %s/\n", REPLAY_DIR);
		return false;
	}
	snprintf(Replay.ActivePath, sizeof(Replay.ActivePath), "%s", path.c_str());

	CCFileClass & file = Session.RecordFile;
	file.Set_Name(Replay.ActivePath);
	if (!file.Is_Available() || !file.Open(FileClass::READ)) {
		fprintf(stderr, "[replay] cannot open %s\n", Replay.ActivePath);
		return false;
	}

	Replay.SavedOptions = Options;
	Load_Recording_Values(file);

	char magic[sizeof(SETUP_MAGIC)];
	int version = 0;
	int type = 0;
	GameOptionsType options;
	std::vector<char> block(Session_Block_Size());
	int count = 0;
	bool ok = file.Read(magic, sizeof(magic)) == (int)sizeof(magic) && memcmp(magic, SETUP_MAGIC, sizeof(magic)) == 0
		&& Read_Value(file, version) && version == SETUP_VERSION
		&& Read_Value(file, type) && Read_Value(file, options)
		&& file.Read(&block[0], (int)block.size()) == (int)block.size()
		&& Read_Value(file, count) && count >= 0 && count <= MAX_PLAYERS;
	std::vector<NodeNameType> players(ok ? count : 0);
	for (int i = 0; ok && i < count; i++) {
		ok = Read_Value(file, players[i]);
	}
	if (!ok) {
		fprintf(stderr, "[replay] %s is not a skirmish recording from this build\n", Replay.ActivePath);
		file.Close();
		(OptionsClass &)Options = Replay.SavedOptions;
		return false;
	}

	char scenario[sizeof(Scen->ScenarioName)];
	memcpy(scenario, Scen->ScenarioName, sizeof(scenario));
	Set_Scenario_Info_From_Index(options.ScenarioIndex);
	memcpy(Scen->ScenarioName, scenario, sizeof(scenario));

	Session.Type = (GameType)type;
	Session.Options = options;
	memcpy((char *)Session_Block(), &block[0], block.size());
	Set_Game_Mode(options.MPModeIndex);
	for (int i = 0; i < Session.Players.Count(); i++) {
		delete Session.Players[i];
	}
	Session.Players.Clear();
	for (int i = 0; i < count; i++) {
		NodeNameType * who = new NodeNameType;
		*who = players[i];
		Session.Players.Add(who);
	}

	Session.TrapFrame = 0x7FFFFFFF;
	Session.TrapPrintCRC = 0x7FFFFFFF;
	Session.Record = false;
	Session.Play = true;
	Replay.Playing = true;
	Replay.Paused = false;
	Replay.StatusShown = false;
	Set_Speed(Replay.StartSpeed);
	Replay.BaseTitle = RA2_Window_Get_Title();
	fprintf(stderr, "[replay] playing %s (%s)\n", Replay.ActivePath, Scen->ScenarioName);
	return true;
}

static void Show_Status(void)
{
	char speed[32];
	double scale = SPEEDS[Replay.Speed];
	if (Replay.Speed == SPEED_STEPS - 1) snprintf(speed, sizeof(speed), "max speed");
	else if (scale < 1) snprintf(speed, sizeof(speed), "1/%gx", 1 / scale);
	else snprintf(speed, sizeof(speed), "%gx", scale);
	char title[700];
	snprintf(title, sizeof(title), "Replay %s - %s%s  (+/- speed, Space pause, Esc stop)",
		Replay.ActivePath, Replay.Paused ? "paused at " : "", speed);
	RA2_Window_Set_Title(title);
	Replay.StatusShown = true;
}

// Runs the game clock fast or slow so a logic frame, GameSpeed ticks of 16 ms, takes 1/fps s.
void RA2_Pace_Logic(int fps)
{
	static int paced_speed = -1;
	if (Frame <= 0 || Session.Play) return;
	if (Options.GameSpeed < 1) Options.GameSpeed = 1;
	if (Options.GameSpeed == paced_speed) return;
	paced_speed = Options.GameSpeed;
	RA2_Set_Clock_Scale(fps * paced_speed * 0.016);
}

static void Set_Speed(int index)
{
	Replay.Speed = index < 0 ? 0 : (index >= SPEED_STEPS ? SPEED_STEPS - 1 : index);
	RA2_Set_Clock_Scale(SPEEDS[Replay.Speed]);
}

static void Log_Crc(int frame, unsigned int crc)
{
	if (!Replay.CrcOpened) {
		Replay.CrcOpened = true;
		char const * path = SDL_getenv("RA2_REPLAY_CRC");
		if (path != NULL) Replay.CrcLog = fopen(path, "w");
	}
	if (Replay.CrcLog != NULL) {
		fprintf(Replay.CrcLog, "%d %08x\n", frame, crc);
		fflush(Replay.CrcLog);
	}
}

/*
** Called at the start of every Queue_AI. Recording computes the game CRC as playback does, since
** it draws random numbers; playback runs the sidebar and credits logic that player input drives.
*/
bool RA2_Replay_Inspecting(void)
{
	return Session.Play && Replay.Playing;
}

/*
** The command bar's buttons give orders, so a replay takes them off; the speed buttons are drawn
** over the bar's empty slots instead.
*/
static void Clear_Command_Bar(void)
{
	Replay.BarCleared = true;
	Map.Hide_Buttons();
	for (int i = 0; i < 25; i++) {
		FUN_006CFD20(i, -1);
	}
	Map.Setup_Command_Buttons();
	if (Map.IsSidebarActive && Map.ThumbActive) Map.Show_Buttons();
	Map.Redraw_Tab();
}

/*
** Runs the interface work of a replay frame: sidebar, credits and edge scrolling, with no input
** reaching the sidebar; F centres the view on the selection as the game's CenterView does.
*/
void RA2_Replay_Idle(void)
{
	if (!RA2_Replay_Inspecting()) return;
	if (!Replay.StatusShown) Show_Status();
	if (!Replay.BarCleared) Clear_Command_Bar();
	KeyNumType key = KN_NONE;
	Map.AI(key, Point2D(Get_Mouse_X(), Get_Mouse_Y()));
	if (Replay.CenterRequest) {
		Replay.CenterRequest = false;
		if (CurrentObject.Count() > 0) {
			Map.Center_Map();
			Map.Flag_To_Redraw(GS_REDRAW_TACTICAL);
		}
	}
}

void RA2_Replay_Frame(void)
{
	if (Session.Play) {
		if (Replay.HavePrevious) Log_Crc(Replay.PreviousFrame, DAT_00AC51FC);
		Replay.HavePrevious = true;
		Replay.PreviousFrame = Frame;
		RA2_Replay_Idle();
	} else if (Session.Record) {
		Compute_Game_CRC();
		Log_Crc(Frame, DAT_00AC51FC);
	}
}

/*
** Keys handled during playback; returns true for a key it took, which the game never sees.
** Speed scales the game clock only: GameSpeed feeds the simulation, so it keeps its recorded value.
*/
bool RA2_Replay_Key(int key)
{
	if (!Session.Play || !Replay.Playing) return false;
	switch (key) {
		case SDLK_PLUS: case SDLK_EQUALS: case SDLK_KP_PLUS: case SDLK_RIGHTBRACKET:
			Set_Speed(Replay.Speed + 1);
			break;
		case SDLK_MINUS: case SDLK_KP_MINUS: case SDLK_LEFTBRACKET:
			Set_Speed(Replay.Speed - 1);
			break;
		case SDLK_SPACE: case SDLK_p:
			Replay.Paused = !Replay.Paused;
			if (Replay.Paused) Scen->HoldCount++;
			else if (Scen->HoldCount > 0) Scen->HoldCount--;
			break;
		case SDLK_f:
			Replay.CenterRequest = true;
			return true;
		default:
			return false;
	}
	Show_Status();
	return true;
}

static int const BAR_BUTTONS = 2;

static bool Bar_Visible(void)
{
	return RA2_Replay_Inspecting() && ScenarioActive && Replay.BarCleared && Map.IsSidebarActive
		&& Map.ThumbActive && DAT_00B0FC68 != NULL && DAT_00B0CD38 > 0 && DAT_00B0CB50 > 0;
}

static SDL_Rect Bar_Button(int index)
{
	SDL_Rect r = { DAT_00B0FC68->X + index * DAT_00B0CC38, DAT_00B0CC24, DAT_00B0CD38, DAT_00B0CB50 };
	return r;
}

static bool Inside(SDL_Rect const & r, int x, int y)
{
	return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

/*
** A left click in game pixels; returns true when it landed on a speed button and was used.
*/
bool RA2_Replay_Click(int x, int y)
{
	if (!Bar_Visible()) return false;
	for (int i = 0; i < BAR_BUTTONS; i++) {
		if (Inside(Bar_Button(i), x, y)) {
			Set_Speed(Replay.Speed + (i == 0 ? -1 : 1));
			Show_Status();
			return true;
		}
	}
	return false;
}

static void Fill(SDL_Renderer * renderer, int x, int y, int w, int h)
{
	SDL_Rect r = { x, y, w, h };
	SDL_RenderFillRect(renderer, &r);
}

static void Triangle(SDL_Renderer * renderer, int x, int y, int w, int h, bool right, SDL_Color color)
{
	SDL_Vertex v[3];
	memset(v, 0, sizeof(v));
	float tip = (float)(right ? x + w : x);
	float base = (float)(right ? x : x + w);
	v[0].position.x = base; v[0].position.y = (float)y;
	v[1].position.x = base; v[1].position.y = (float)(y + h);
	v[2].position.x = tip; v[2].position.y = y + h / 2.0f;
	for (int i = 0; i < 3; i++) v[i].color = color;
	SDL_RenderGeometry(renderer, NULL, v, 3, NULL, 0);
}

/*
** Glyphs of a 3x5 pixel font for the speed label, one row per three bits.
*/
static void Text(SDL_Renderer * renderer, char const * text, int x, int y, int scale)
{
	static char const CHARS[] = "0123456789/XMA|";
	static unsigned short const GLYPHS[] = {
		0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF,
		0x12A4, 0x5AAD, 0x5FED, 0x2BED, 0x2492,
	};
	for (; *text != 0; text++, x += 4 * scale) {
		char const * at = strchr(CHARS, *text);
		if (at == NULL) continue;
		unsigned bits = GLYPHS[at - CHARS];
		for (int row = 0; row < 5; row++) {
			for (int col = 0; col < 3; col++) {
				if (bits & (1u << (14 - row * 3 - col))) Fill(renderer, x + col * scale, y + row * scale, scale, scale);
			}
		}
	}
}

// Draws text in the 3x5 font with a dark backing, its right edge at x, in game pixels.
void RA2_Draw_Corner_Text(SDL_Renderer * renderer, char const * text, int right, int y, int scale)
{
	int width = (int)strlen(text) * 4 * scale - scale;
	SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(renderer, 0, 0, 0, 170);
	Fill(renderer, right - width - 2 * scale, y - scale, width + 3 * scale, 7 * scale);
	SDL_SetRenderDrawColor(renderer, 120, 255, 120, 255);
	Text(renderer, text, right - width - scale / 2, y, scale);
}

/*
** Draws the slower and faster buttons and the current speed over the command bar, in game pixels.
*/
void RA2_Replay_Draw_Overlay(SDL_Renderer * renderer, int mouse_x, int mouse_y)
{
	if (!Bar_Visible()) return;
	SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
	for (int i = 0; i < BAR_BUTTONS; i++) {
		SDL_Rect r = Bar_Button(i);
		bool enabled = i == 0 ? Replay.Speed > 0 : Replay.Speed < SPEED_STEPS - 1;
		bool hot = enabled && Inside(r, mouse_x, mouse_y);
		SDL_SetRenderDrawColor(renderer, 18, 20, 24, 255);
		SDL_RenderFillRect(renderer, &r);
		SDL_SetRenderDrawColor(renderer, hot ? 230 : 120, hot ? 200 : 120, hot ? 90 : 128, 255);
		SDL_RenderDrawRect(renderer, &r);
		SDL_Color color = { (Uint8)(enabled ? (hot ? 255 : 220) : 90), (Uint8)(enabled ? (hot ? 220 : 210) : 90),
			(Uint8)(enabled ? (hot ? 120 : 190) : 90), 255 };
		int h = r.h * 5 / 9;
		int w = h * 3 / 5;
		int x = r.x + (r.w - 2 * w) / 2;
		int y = r.y + (r.h - h) / 2;
		Triangle(renderer, x, y, w, h, i == 1, color);
		Triangle(renderer, x + w, y, w, h, i == 1, color);
	}
	char label[16];
	double scale = SPEEDS[Replay.Speed];
	if (Replay.Paused) snprintf(label, sizeof(label), "||");
	else if (Replay.Speed == SPEED_STEPS - 1) snprintf(label, sizeof(label), "MAX");
	else if (scale < 1) snprintf(label, sizeof(label), "1/%gX", 1 / scale);
	else snprintf(label, sizeof(label), "%gX", scale);
	SDL_Rect last = Bar_Button(BAR_BUTTONS - 1);
	int size = last.h >= 20 ? 2 : 1;
	SDL_SetRenderDrawColor(renderer, 230, 210, 150, 255);
	Text(renderer, label, last.x + last.w + 6, last.y + (last.h - 5 * size) / 2, size);
}

/*
** Called when the main menu opens: ends any recording and restores what playback replaced.
*/
void RA2_Replay_Menu(void)
{
	Session.Record = false;
	if (Replay.Playing) {
		Replay.Playing = false;
		Replay.HavePrevious = false;
		Replay.BarCleared = false;
		Replay.CenterRequest = false;
		if (Replay.Paused && Scen->HoldCount > 0) Scen->HoldCount--;
		Replay.Paused = false;
		Set_Speed(NORMAL_SPEED);
		(OptionsClass &)Options = Replay.SavedOptions;
		RA2_Window_Set_Title(Replay.BaseTitle.c_str());
	}
}
