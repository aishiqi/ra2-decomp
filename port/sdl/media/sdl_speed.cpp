// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

#include "sdl_speed.h"
#include "ccini.h"
#include "globals.h"
#include "goptions.h"
#include "options.h"
#include "session.h"
#include <SDL.h>
#include <time.h>

extern CCINIClass RA2MDINI;

int RA2_Speed_Fast = 0;
int RA2_Skirmish_Speed_Fast = 0;

int RA2_Video_Target_Fps(void);
bool RA2_Runs_Unfocused(void);

int RA2_Speed_To_Slider(int speed, int fast)
{
	if (speed <= 0) return RA2_SPEED_STEPS;
	if (speed == 1 && fast == 90) return RA2_SPEED_90_POS;
	if (speed == 1 && fast == 120) return RA2_SPEED_120_POS;
	return 6 - speed;
}

int RA2_Slider_To_Speed(int position, int * fast)
{
	*fast = position == RA2_SPEED_90_POS ? 90 : (position == RA2_SPEED_120_POS ? 120 : 0);
	if (position >= RA2_SPEED_STEPS) return 0;
	return *fast ? 1 : 6 - position;
}

wchar_t const * RA2_Speed_Name(int position, bool network)
{
	static wchar_t const * const single[] = { L"10 FPS", L"12 FPS", L"15 FPS", L"20 FPS", L"30 FPS", L"60 FPS", L"90 FPS", L"120 FPS", L"Unlimited" };
	static wchar_t const * const lan[] = { L"10 FPS", L"12 FPS", L"15 FPS", L"20 FPS", L"30 FPS", L"45 FPS", L"60 FPS" };
	int last = network ? 6 : RA2_SPEED_STEPS;
	if (position < 0) position = 0;
	if (position > last) position = last;
	return network ? lan[position] : single[position];
}

// GameSpeed120 is read where no GameSpeedFast is saved.
static int Load_Fast(char const * section)
{
	int fast = RA2MDINI.Get_Int(section, "GameSpeedFast", RA2MDINI.Get_Bool(section, "GameSpeed120", false) ? 120 : 0);
	return fast == 90 || fast == 120 ? fast : 0;
}

void RA2_Speed_Load(void)
{
	RA2_Speed_Fast = Load_Fast("Options");
	RA2_Skirmish_Speed_Fast = Load_Fast("Skirmish");
}

void RA2_Speed_Save(void)
{
	RA2MDINI.Put_Int("Options", "GameSpeedFast", RA2_Speed_Fast);
	RA2MDINI.Put_Int("Skirmish", "GameSpeedFast", RA2_Skirmish_Speed_Fast);
}

// Network games, replays and --fps keep their own pace.
bool RA2_Speed_Is_Fast(void)
{
	return RA2_Speed_Fast != 0 && Options.GameSpeed == 1 && !Session.Play && RA2_Video_Target_Fps() == 0
		&& (Session.Type == GAME_NORMAL || Session.Type == GAME_SKIRMISH);
}

bool RA2_Speed_Is_Unlimited(void)
{
	return Options.GameSpeed == 0 && !Session.Play && RA2_Video_Target_Fps() == 0
		&& (Session.Type == GAME_NORMAL || Session.Type == GAME_SKIRMISH);
}

void RA2_Speed_Wait(void)
{
	static Uint64 next = 0;
	int rate = RA2_Speed_Is_Fast() ? RA2_Speed_Fast : 0;
	// With nothing to draw, unlimited speed would race ahead unseen.
	if (rate == 0 && Options.GameSpeed == 0 && !Session.Play && RA2_Runs_Unfocused()) rate = 60;
	if (rate == 0) return;
	Uint64 frequency = SDL_GetPerformanceFrequency();
	Uint64 step = frequency / rate;
	Uint64 now = SDL_GetPerformanceCounter();
	// A slow frame is not made up for by a burst of fast ones.
	if (next == 0 || now > next + step || next > now + step) next = now;
	while (now < next) {
		double left = (double)(next - now) / frequency;
		if (left > 0.002) {
			Sleep(1);
		} else {
			struct timespec ts = { 0, (int)(left * 1e9) };
			nanosleep(&ts, NULL);
		}
		now = SDL_GetPerformanceCounter();
	}
	next += step;
}
