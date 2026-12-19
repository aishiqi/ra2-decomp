// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

// Direct3D set-up of the SDL build, included by src/dsurface.cpp: no 3D device exists, so every
// probe fails and the game keeps its software paths.

int FUN_004C1440(void)
{
	return(-1);
}

int FUN_004C14D0(void)
{
	return(-1);
}

int FUN_004C1600(void)
{
	return(-1);
}

int FUN_004C16A0(void)
{
	return(-1);
}

void FUN_004C19B0(void)
{
	Texture3DCache * cache = DAT_008A0E10;
	if (cache != NULL) {
		cache->FUN_004A3640();
		operator delete(cache);
		DAT_008A0E10 = NULL;
	}
	Texture3D ** textures[3] = { &DAT_008A0E0C, &DAT_008A0E08, &DAT_008A0E04 };
	for (int i = 0; i < 3; i++) {
		if (*textures[i] != NULL) {
			(*textures[i])->FUN_004A3370();
			operator delete(*textures[i]);
			*textures[i] = NULL;
		}
	}
}
