// SPDX-License-Identifier: MIT
// winmm timers: timeGetTime reads the monotonic clock, and each timeSetEvent runs on its own thread.
#include <windows.h>
#include <mmsystem.h>
#include <pthread.h>
#include <mach/mach_time.h>
#include <errno.h>

namespace {

enum { MAX_TIMERS = 64 };

struct MMTimer {
	bool used;
	bool stop;
	bool reap;
	bool periodic;
	bool wide;
	UINT id;
	UINT delay;
	LPTIMECALLBACK callback;
	LPTIMECALLBACK32 callback32;
	DWORD_PTR user;
	pthread_t thread;
	pthread_cond_t wake;
};

MMTimer Timers[MAX_TIMERS];
pthread_mutex_t TimerLock = PTHREAD_MUTEX_INITIALIZER;
unsigned Generation;

uint64_t Now_Nanoseconds(void)
{
	static mach_timebase_info_data_t base;
	if (base.denom == 0) mach_timebase_info(&base);
	return mach_absolute_time() * base.numer / base.denom;
}

// Runs one timer: waits out each period against a fixed schedule so periodic callbacks do not drift.
void *Timer_Thread(void *param)
{
	MMTimer &t = Timers[(intptr_t)param];
	uint64_t period = (uint64_t)t.delay * 1000000u;
	uint64_t due = Now_Nanoseconds() + period;

	pthread_mutex_lock(&TimerLock);
	for (;;) {
		while (!t.stop) {
			uint64_t now = Now_Nanoseconds();
			if (now >= due) break;
			uint64_t wait = due - now;
			struct timespec ts = { (time_t)(wait / 1000000000u), (long)(wait % 1000000000u) };
			pthread_cond_timedwait_relative_np(&t.wake, &TimerLock, &ts);
		}
		if (t.stop) break;

		UINT id = t.id;
		DWORD_PTR user = t.user;
		bool wide = t.wide;
		LPTIMECALLBACK cb = t.callback;
		LPTIMECALLBACK32 cb32 = t.callback32;
		pthread_mutex_unlock(&TimerLock);
		if (wide) {
			cb(id, 0, user, 0, 0);
		} else {
			cb32(id, 0, (DWORD)user, 0, 0);
		}
		pthread_mutex_lock(&TimerLock);

		if (!t.periodic) break;
		due += period;
		uint64_t now = Now_Nanoseconds();
		if (due + period < now) due = now;
	}
	if (t.reap || (!t.periodic && !t.stop)) {
		t.used = false;
		pthread_detach(t.thread);
		pthread_cond_destroy(&t.wake);
	}
	pthread_mutex_unlock(&TimerLock);
	return NULL;
}

MMRESULT Add_Timer(UINT delay, LPTIMECALLBACK cb, LPTIMECALLBACK32 cb32, DWORD_PTR user, UINT flags)
{
	if (cb == NULL && cb32 == NULL) return 0;
	if (delay == 0) delay = 1;

	pthread_mutex_lock(&TimerLock);
	int slot = -1;
	for (int i = 0; i < MAX_TIMERS; i++) {
		if (!Timers[i].used) {
			slot = i;
			break;
		}
	}
	if (slot < 0) {
		pthread_mutex_unlock(&TimerLock);
		return 0;
	}
	MMTimer &t = Timers[slot];
	Generation = (Generation + 1) & 0xFFFFFF;
	if (Generation == 0) Generation = 1;
	t.used = true;
	t.stop = false;
	t.reap = false;
	t.periodic = (flags & TIME_PERIODIC) != 0;
	t.wide = cb != NULL;
	t.callback = cb;
	t.callback32 = cb32;
	t.user = user;
	t.delay = delay;
	t.id = (UINT)(slot + 1) | (Generation << 8);
	pthread_cond_init(&t.wake, NULL);
	UINT id = t.id;
	if (pthread_create(&t.thread, NULL, Timer_Thread, (void *)(intptr_t)slot) != 0) {
		pthread_cond_destroy(&t.wake);
		t.used = false;
		id = 0;
	}
	pthread_mutex_unlock(&TimerLock);
	return id;
}

}

/*
** timeGetTime runs at ClockScale times real time; changing the scale keeps the clock continuous.
*/
static pthread_mutex_t ClockLock = PTHREAD_MUTEX_INITIALIZER;
static double ClockScale = 1.0;
static uint64_t ClockRealBase;
static uint64_t ClockBase;

static uint64_t Scaled_Nanoseconds(uint64_t now)
{
	if (ClockScale == 1.0 && ClockRealBase == 0) return now;
	return ClockBase + (uint64_t)((double)(now - ClockRealBase) * ClockScale);
}

void RA2_Set_Clock_Scale(double scale)
{
	pthread_mutex_lock(&ClockLock);
	uint64_t now = Now_Nanoseconds();
	ClockBase = Scaled_Nanoseconds(now);
	ClockRealBase = now;
	ClockScale = scale;
	pthread_mutex_unlock(&ClockLock);
}

DWORD WINAPI timeGetTime(void)
{
	pthread_mutex_lock(&ClockLock);
	uint64_t now = Scaled_Nanoseconds(Now_Nanoseconds());
	pthread_mutex_unlock(&ClockLock);
	return (DWORD)(now / 1000000u);
}

MMRESULT WINAPI timeBeginPeriod(UINT uPeriod)
{
	return (uPeriod == 0 || uPeriod > 1000000) ? TIMERR_NOCANDO : TIMERR_NOERROR;
}

MMRESULT WINAPI timeEndPeriod(UINT uPeriod)
{
	return (uPeriod == 0 || uPeriod > 1000000) ? TIMERR_NOCANDO : TIMERR_NOERROR;
}

MMRESULT WINAPI timeGetDevCaps(LPTIMECAPS ptc, UINT cbtc)
{
	if (ptc == NULL || cbtc < sizeof(TIMECAPS)) return TIMERR_STRUCT;
	ptc->wPeriodMin = 1;
	ptc->wPeriodMax = 1000000;
	return TIMERR_NOERROR;
}

MMRESULT WINAPI timeSetEvent(UINT uDelay, UINT, LPTIMECALLBACK fptc, DWORD_PTR dwUser, UINT fuEvent)
{
	return Add_Timer(uDelay, fptc, NULL, dwUser, fuEvent);
}

MMRESULT WINAPI timeSetEvent(UINT uDelay, UINT, LPTIMECALLBACK32 fptc, DWORD dwUser, UINT fuEvent)
{
	return Add_Timer(uDelay, NULL, fptc, dwUser, fuEvent);
}

// Stops the timer and, unless called from its own callback, waits until that callback has returned.
MMRESULT WINAPI timeKillEvent(UINT uTimerID)
{
	int slot = (int)(uTimerID & 0xFF) - 1;
	if (slot < 0 || slot >= MAX_TIMERS) return MMSYSERR_INVALPARAM;

	pthread_mutex_lock(&TimerLock);
	MMTimer &t = Timers[slot];
	if (!t.used || t.stop || t.id != uTimerID) {
		pthread_mutex_unlock(&TimerLock);
		return MMSYSERR_INVALPARAM;
	}
	t.stop = true;
	if (pthread_equal(t.thread, pthread_self())) {
		t.reap = true;
		pthread_mutex_unlock(&TimerLock);
		return TIMERR_NOERROR;
	}
	pthread_cond_signal(&t.wake);
	pthread_t thread = t.thread;
	pthread_mutex_unlock(&TimerLock);
	pthread_join(thread, NULL);

	pthread_mutex_lock(&TimerLock);
	pthread_cond_destroy(&t.wake);
	t.used = false;
	pthread_mutex_unlock(&TimerLock);
	return TIMERR_NOERROR;
}
