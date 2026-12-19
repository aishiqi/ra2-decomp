// SPDX-License-Identifier: MIT
// Game-setup code passes an SDL shell dialog where the game passes its dialog handle.
#pragma once

#include "menu_dialog.h"

inline HWND RA2Menu_Handle(RA2MenuDialog * dialog)
{
	return reinterpret_cast<HWND>(dialog);
}

// The shell dialog behind a handle, or NULL when no SDL dialog is open for it.
RA2MenuDialog * RA2Menu_From_Handle(HWND window);

// Marks a dialog as the one game-setup handles resolve to while it is open.
void RA2Menu_Register_Handle(RA2MenuDialog * dialog);
void RA2Menu_Unregister_Handle(RA2MenuDialog * dialog);
