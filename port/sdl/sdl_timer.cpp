// SPDX-License-Identifier: MIT
// Window timers on SDL timer callbacks, delivered through the media message queue.
#include "ra2_sdl.h"
#include "sdl_timer.h"
#include "media/sdl_media.h"

namespace {

struct WindowTimer {
	HWND Window;
	UINT_PTR ID;
	SDL_TimerID Timer;
};

const int MAX_TIMERS = 32;
WindowTimer Timers[MAX_TIMERS];
SDL_mutex * TimerLock = NULL;

void Lock(void)
{
	if (TimerLock == NULL) TimerLock = SDL_CreateMutex();
	SDL_LockMutex(TimerLock);
}

Uint32 SDLCALL Timer_Callback(Uint32 interval, void * param)
{
	WindowTimer * timer = (WindowTimer *)param;
	RA2_Post_Message(timer->Window, WM_TIMER, timer->ID, 0);
	return interval;
}

}

void RA2_Set_Timer(HWND window, UINT_PTR id, UINT period)
{
	RA2_Kill_Timer(window, id);
	Lock();
	for (int i = 0; i < MAX_TIMERS; i++) {
		if (Timers[i].Timer == 0) {
			Timers[i].Window = window;
			Timers[i].ID = id;
			Timers[i].Timer = SDL_AddTimer(period > 0 ? period : 1, Timer_Callback, &Timers[i]);
			break;
		}
	}
	SDL_UnlockMutex(TimerLock);
}

void RA2_Kill_Timer(HWND window, UINT_PTR id)
{
	Lock();
	for (int i = 0; i < MAX_TIMERS; i++) {
		if (Timers[i].Timer != 0 && Timers[i].Window == window && Timers[i].ID == id) {
			SDL_RemoveTimer(Timers[i].Timer);
			Timers[i].Timer = 0;
		}
	}
	SDL_UnlockMutex(TimerLock);
}
