/* SPDX-License-Identifier: BSD-3-Clause
 * Power-on sequence, USB steps only. Derived from Linux 6.18 rtw88
 * (rtw8821a_table.c card_enable_flow_8821a, GPL-2.0 OR BSD-3-Clause),
 * Copyright(c) 2024 Realtek Corporation. */
#include <stddef.h>
#include "chip_power.h"

enum op { OP_WRITE, OP_POLL, OP_DELAY_MS };

struct step {
	uint16_t addr;	/* milliseconds for OP_DELAY_MS */
	uint8_t op, mask, value;
};

static const struct step power_on_steps[] = {
	/* disabled -> emulation */
	{ 0x0005, OP_WRITE, 0x88, 0x00 },
	{ 0x004a, OP_WRITE, 0x01, 0x00 },
	{ 0x0005, OP_WRITE, 0x18, 0x00 },
	/* emulation -> active */
	{ 0x0020, OP_WRITE, 0x01, 0x01 },
	{ 0x0067, OP_WRITE, 0x10, 0x00 },
	{ 1, OP_DELAY_MS, 0, 0 },
	{ 0x0000, OP_WRITE, 0x20, 0x00 },
	{ 0x0005, OP_WRITE, 0x1c, 0x00 },
	{ 0x0006, OP_POLL, 0x02, 0x02 },
	{ 0x0006, OP_WRITE, 0x01, 0x01 },
	{ 0x0005, OP_WRITE, 0x80, 0x00 },
	{ 0x0005, OP_WRITE, 0x18, 0x00 },
	{ 0x0005, OP_WRITE, 0x01, 0x01 },
	{ 0x0005, OP_POLL, 0x01, 0x00 },
	{ 0x004f, OP_WRITE, 0x01, 0x01 },
	{ 0x0067, OP_WRITE, 0x30, 0x30 },
	{ 0x0025, OP_WRITE, 0x40, 0x00 },
	{ 0x0049, OP_WRITE, 0x02, 0x02 },
	{ 0x0063, OP_WRITE, 0x02, 0x02 },
	{ 0x0062, OP_WRITE, 0x02, 0x00 },
	{ 0x0058, OP_WRITE, 0x01, 0x01 },
	{ 0x005a, OP_WRITE, 0x02, 0x02 },
	{ 0x002e, OP_WRITE, 0xff, 0x82 },
	{ 0x0010, OP_WRITE, 0x40, 0x40 },
};

static int poll8(const struct reg_io *io, uint16_t addr, uint8_t mask, uint8_t want)
{
	for (int i = 0; i < 200; i++) {
		uint8_t v;
		int ret = reg_read8(io, addr, &v);

		if (ret)
			return ret;
		if ((v & mask) == want)
			return 0;
		io->sleep_ms(io->ctx, 1);
	}
	return -2;
}

int chip_power_on(const struct reg_io *io)
{
	for (size_t i = 0; i < sizeof(power_on_steps) / sizeof(power_on_steps[0]); i++) {
		const struct step *s = &power_on_steps[i];
		int ret = 0;

		if (s->op == OP_WRITE)
			ret = reg_update8(io, s->addr, s->mask, s->value);
		else if (s->op == OP_POLL)
			ret = poll8(io, s->addr, s->mask, s->value);
		else
			io->sleep_ms(io->ctx, s->addr);
		if (ret)
			return ret;
	}
	return 0;
}
