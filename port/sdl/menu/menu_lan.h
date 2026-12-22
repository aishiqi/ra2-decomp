// SPDX-License-Identifier: MIT
// What the game's own lobby code asks of the local network screens.
#pragma once

// The lobby screen now open by its dialog resource: 0xbb game list, 0xbc host, 0xbd guest, or 0.
int RA2Lan_Dialog_ID(void);

// Opens the guest's lobby after the host lets this player in.
void RA2Lan_Open_Guest(void);

// Lets the player choose again after a refused request to join.
void RA2Lan_Join_Failed(void);
