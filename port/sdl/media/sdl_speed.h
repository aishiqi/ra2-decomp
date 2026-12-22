// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

// The 120 frames a second game speed, between 60 and unlimited. The game itself keeps the
// 60 setting's value, so its rules are the same, and only the wait between frames is halved.

#pragma once

enum { RA2_SPEED_STEPS = 7, RA2_SPEED_120_POS = 6 };

// Whether a speed setting of 60 means 120: the one in use, and the one for the next skirmish.
extern bool RA2_Speed_120;
extern bool RA2_Skirmish_Speed_120;

// Slider positions run from 0, the slowest, to RA2_SPEED_STEPS, unlimited.
int RA2_Speed_To_Slider(int speed, bool is_120);
int RA2_Slider_To_Speed(int position, bool * is_120);

void RA2_Speed_Load(void);
void RA2_Speed_Save(void);

// True while the game is to run at 120 frames a second.
bool RA2_Speed_Is_120(void);
// Waits for the next frame's time when running at 120.
void RA2_Speed_Wait(void);
