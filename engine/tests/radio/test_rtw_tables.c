/* SPDX-License-Identifier: BSD-3-Clause
 * The driver's settings tables contain condition markers. If the bit layouts
 * are wrong, markers are written to the chip as settings (see docs/design.md). */
#include <stdio.h>
#include <stdlib.h>
#include "main.h"
#include "phy.h"
#include "rtw8821a.h"

static int failures, writes, odd;
static u32 got[8];
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static void on_cfg(struct rtw_dev *d, const struct rtw_table *t, u32 addr, u32 data)
{
	(void)d; (void)t;
	got[writes++ & 7] = data;
	if (addr != 0x81c)
		odd++;
}

int main(void)
{
	static const u32 rows[] = {
		0x81c, 1,
		0x9000020c, 0, 0x40000000, 0,	/* if: a board we are not */
		0x81c, 2,
		0xa0000000, 0,			/* else */
		0x81c, 3,
		0xb0000000, 0,			/* end if */
		0x81c, 4,
	};
	struct rtw_table t = { .data = rows, .size = ARRAY_SIZE(rows), .do_cfg = on_cfg };
	struct rtw_dev *d = calloc(1, sizeof(*d));
	struct rtw_phy_cond c = { 0 };
	u32 raw = 0x80000001;

	d->chip = &rtw8821a_hw_spec;
	rtw_parse_tbl_phy_cond(d, &t);
	CHECK(odd == 0);
	CHECK(writes == 3 && got[0] == 1 && got[1] == 3 && got[2] == 4);
	memcpy(&c, &raw, 4);
	CHECK(c.pos == 1 && c.rfe == 1);
	free(d);
	if (!failures)
		printf("all checks passed\n");
	return failures != 0;
}
