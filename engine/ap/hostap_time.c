/* SPDX-License-Identifier: BSD-3-Clause
 * hostapd's timers on Windows follow the PC's clock, so setting it back would
 * keep the WPS window open. This gives them time since start-up instead. */
#define os_get_reltime os_get_reltime_from_clock
#include "utils/os_win32.c"
#undef os_get_reltime

int os_get_reltime(struct os_reltime *t);
int os_get_reltime(struct os_reltime *t)
{
	ULONGLONG ms = GetTickCount64();

	t->sec = (os_time_t)(ms / 1000);
	t->usec = (os_time_t)(ms % 1000 * 1000);
	return 0;
}
