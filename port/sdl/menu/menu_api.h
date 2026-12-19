// SPDX-License-Identifier: MIT
// Entry points of the SDL shell menus that game code calls in place of its Win32 dialogs.
#pragma once

// Main menu: returns the selection Main_Menu returns (1 single player ... 6 exit, 7 quit).
int RA2Menu_Main_Menu(bool (*cheat_key)(char chr));

// Campaign selection: returns the chosen CampaignType, or -1 when backed out.
int RA2Menu_Choose_Campaign(void);

// Version information screen.
void RA2Menu_Version_Dialog(void);

// Nonzero once the reconnect dialog's abort button was pressed.
int RA2Menu_Reconnect_Abort_Requested(void);
