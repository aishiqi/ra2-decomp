// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

extern "C" {

long __cdecl AudioUnzap(void * source, void * dest, long count);

// Decodes Westwood delta-compressed audio exactly as AudioUnzap does, the same routine
// assembled twice; returns the number of source bytes read.
int __cdecl Decompress_Frame(void * source, void * dest, int size)
{
	return (int)AudioUnzap(source, dest, size);
}

}
