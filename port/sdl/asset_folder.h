// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
#pragma once

#include <stddef.h>
#include <stdint.h>

// An extracted asset folder stands in for the game's MIX files: each top-level directory named
// like an archive is served to the game as that archive, rebuilt from the files inside it.
extern "C" {

// Reads the folder; returns false when it holds no archive directory.
bool RA2_Assets_Load(char const * folder);
bool RA2_Assets_Active(void);

// The archive the game opens under this name, or NULL when the folder has none.
void * RA2_Assets_Open(char const * name, char const * resolved);
uint64_t RA2_Assets_Size(void * archive);
size_t RA2_Assets_Read(void * archive, uint64_t offset, void * buffer, size_t count);

// The archives at the top of the folder, for directory listings of the game folder.
size_t RA2_Assets_Count(void);
char const * RA2_Assets_Name(size_t index);
uint64_t RA2_Assets_Size_At(size_t index);
}
