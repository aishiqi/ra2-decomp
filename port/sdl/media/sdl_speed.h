// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors

// The 90 and 120 frames a second game speeds, between 60 and unlimited. The game itself keeps
// the 60 setting's value, so its rules are the same, and only the wait between frames is shorter.

#pragma once

enum { RA2_SPEED_STEPS = 8, RA2_SPEED_90_POS = 6, RA2_SPEED_120_POS = 7 };

// The rate a speed setting of 60 stands for, 90 or 120, or 0 for 60 itself: the one in use, and
// the one for the next skirmish.
extern int RA2_Speed_Fast;
extern int RA2_Skirmish_Speed_Fast;

// Slider positions run from 0, the slowest, to RA2_SPEED_STEPS, unlimited.
int RA2_Speed_To_Slider(int speed, int fast);
int RA2_Slider_To_Speed(int position, int * fast);

// The frame rate a slider position gives; network games have their own rates, up to 60.
wchar_t const * RA2_Speed_Name(int position, bool network);

void RA2_Speed_Load(void);
void RA2_Speed_Save(void);

// True while the game is to run at 90 or 120 frames a second.
bool RA2_Speed_Is_Fast(void);
bool RA2_Speed_Is_Unlimited(void);
// Waits for the next frame's time when running at 90 or 120, or unlimited behind other windows.
void RA2_Speed_Wait(void);
