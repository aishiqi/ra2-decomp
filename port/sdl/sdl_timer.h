// SPDX-License-Identifier: MIT
// Window timers: a timer posts WM_TIMER with its id to the window's message queue every period.
#pragma once

void RA2_Set_Timer(HWND window, UINT_PTR id, UINT period);
void RA2_Kill_Timer(HWND window, UINT_PTR id);
