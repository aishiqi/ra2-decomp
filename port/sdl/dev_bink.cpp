// SPDX-License-Identifier: MIT
// binkw32 entry points without a Bink decoder: BinkOpen always fails, so no movie ever plays.
#include <windows.h>

struct BinkInfo;

extern "C" {

BinkInfo *WINAPI BinkOpen(void const *, unsigned int)
{
	return NULL;
}

int WINAPI BinkSetSoundSystem(void *, unsigned int)
{
	return 0;
}

void *WINAPI BinkOpenDirectSound(unsigned int)
{
	return NULL;
}

int WINAPI BinkSetVolume(BinkInfo *, int)
{
	return 0;
}

int WINAPI BinkDDSurfaceType(void *)
{
	return -1;
}

int WINAPI BinkDoFrame(BinkInfo *)
{
	return 0;
}

void WINAPI BinkNextFrame(BinkInfo *)
{
}

void WINAPI BinkClose(BinkInfo *)
{
}

void WINAPI BinkGoto(BinkInfo *, unsigned int, int)
{
}

int WINAPI BinkPause(BinkInfo *, int)
{
	return 0;
}

int WINAPI BinkWait(BinkInfo *)
{
	return 0;
}

char *WINAPI BinkGetError(void)
{
	static char message[] = "Bink video is not available in this build";
	return message;
}

int WINAPI BinkCopyToBuffer(BinkInfo *, void *, int, unsigned int, unsigned int, unsigned int, unsigned int)
{
	return 0;
}

}
