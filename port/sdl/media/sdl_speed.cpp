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

bool RA2_Speed_120 = false;
bool RA2_Skirmish_Speed_120 = false;

int RA2_Video_Target_Fps(void);

int RA2_Speed_To_Slider(int speed, bool is_120)
{
	if (speed <= 0) return RA2_SPEED_STEPS;
	if (speed == 1 && is_120) return RA2_SPEED_120_POS;
	return 6 - speed;
}

int RA2_Slider_To_Speed(int position, bool * is_120)
{
	*is_120 = position == RA2_SPEED_120_POS;
	if (position >= RA2_SPEED_STEPS) return 0;
	return *is_120 ? 1 : 6 - position;
}

void RA2_Speed_Load(void)
{
	RA2_Speed_120 = RA2MDINI.Get_Bool("Options", "GameSpeed120", false);
	RA2_Skirmish_Speed_120 = RA2MDINI.Get_Bool("Skirmish", "GameSpeed120", false);
}

void RA2_Speed_Save(void)
{
	RA2MDINI.Put_Bool("Options", "GameSpeed120", RA2_Speed_120);
	RA2MDINI.Put_Bool("Skirmish", "GameSpeed120", RA2_Skirmish_Speed_120);
}

// Network games, replays and --fps keep their own pace.
bool RA2_Speed_Is_120(void)
{
	return RA2_Speed_120 && Options.GameSpeed == 1 && !Session.Play && RA2_Video_Target_Fps() == 0
		&& (Session.Type == GAME_NORMAL || Session.Type == GAME_SKIRMISH);
}

void RA2_Speed_Wait(void)
{
	static Uint64 next = 0;
	if (!RA2_Speed_Is_120()) return;
	Uint64 frequency = SDL_GetPerformanceFrequency();
	Uint64 step = frequency / 120;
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
