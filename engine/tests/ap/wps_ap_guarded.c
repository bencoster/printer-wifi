/* SPDX-License-Identifier: BSD-3-Clause
 * wps_ap.c with every queued frame ending at an unreadable page, so that reading
 * past a frame crashes the test. */
#include "includes.h"
#include "common.h"

static void *guard_malloc(size_t n)
{
	size_t room = (n + 4095) & ~(size_t)4095;
	u8 *p = VirtualAlloc(NULL, room + 4096, MEM_RESERVE, PAGE_NOACCESS);

	if (!p || !VirtualAlloc(p, room, MEM_COMMIT, PAGE_READWRITE))
		return NULL;
	return p + room - n;
}

static void *guard_calloc(size_t n, size_t size) { return guard_malloc(n * size); }

static void guard_free(void *p)
{
	MEMORY_BASIC_INFORMATION m;

	if (p && VirtualQuery(p, &m, sizeof(m)))
		VirtualFree(m.AllocationBase, 0, MEM_RELEASE);
}

#define malloc guard_malloc
#define calloc guard_calloc
#define free guard_free
#include "../../ap/wps_ap.c"
