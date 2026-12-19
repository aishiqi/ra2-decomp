// SPDX-License-Identifier: MIT

#include <stdint.h>
#include <time.h>

// Nanoseconds of a monotonic clock, so the counter runs at a steady 1 GHz.
extern "C" uint64_t RA2_Read_Timestamp(void)
{
	return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
}
