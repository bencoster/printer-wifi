/* SPDX-License-Identifier: BSD-3-Clause
 * Read and decode the adapter's factory data. Derived from Linux 6.18 rtw88
 * (efuse.c, rtw88xxa.c, GPL-2.0 OR BSD-3-Clause),
 * Copyright(c) 2018-2024 Realtek Corporation. */
#include <string.h>
#include "efuse.h"

#define REG_SYS_FUNC_EN_HI 0x0003	/* bit 12 of the 16-bit register at 0x02 */
#define REG_SYS_CLKR       0x0008
#define REG_EFUSE_CTRL     0x0030
#define REG_EFUSE_BANK     0x0035	/* bits 8-9 of REG_LDO_EFUSE_CTRL */
#define REG_EFUSE_ACCESS   0x00cf
#define EF_FLAG            0x80000000u

int efuse_read_physical(const struct reg_io *io, uint8_t phys[EFUSE_PHYS_SIZE])
{
	uint32_t ctl = 0;
	int ret;

	if ((ret = reg_write8(io, REG_EFUSE_ACCESS, 0x69)) ||
	    (ret = reg_update8(io, REG_SYS_FUNC_EN_HI, 0x10, 0x10)) ||
	    (ret = reg_update8(io, REG_SYS_CLKR, 0x22, 0x22)) ||
	    (ret = reg_update8(io, REG_EFUSE_BANK, 0x03, 0x00)) ||
	    (ret = reg_read32(io, REG_EFUSE_CTRL, &ctl)))
		goto out;

	for (unsigned addr = 0; addr < EFUSE_PHYS_SIZE; addr++) {
		int tries = 1000;

		ctl = (ctl & ~(0x3ff00u | 0xffu | EF_FLAG)) | addr << 8;
		if ((ret = reg_write32(io, REG_EFUSE_CTRL, ctl)))
			goto out;
		do {
			if ((ret = reg_read32(io, REG_EFUSE_CTRL, &ctl)))
				goto out;
		} while (!(ctl & EF_FLAG) && --tries);
		if (!tries) {
			ret = -2;
			goto out;
		}
		phys[addr] = (uint8_t)ctl;
	}
out:
	reg_write8(io, REG_EFUSE_ACCESS, 0x00);
	return ret;
}

int efuse_decode(const uint8_t phys[EFUSE_PHYS_SIZE], uint8_t log[EFUSE_LOG_SIZE])
{
	unsigned p = 0;

	memset(log, 0xff, EFUSE_LOG_SIZE);
	while (p < EFUSE_PHYS_SIZE) {
		uint8_t h1 = phys[p++], words;
		unsigned block;

		if (h1 == 0xff)
			return 0;
		if ((h1 & 0x1f) == 0x0f) {
			uint8_t h2;

			if (p >= EFUSE_PHYS_SIZE)
				return -1;
			h2 = phys[p++];
			if (h2 == 0xff)
				return 0;
			block = (h2 & 0xf0) >> 1 | h1 >> 5;
			words = h2 & 0x0f;
		} else {
			block = h1 >> 4;
			words = h1 & 0x0f;
		}
		for (unsigned i = 0; i < 4; i++) {
			unsigned l = block * 8 + i * 2;

			if (words & 1u << i)	/* 1 = word not stored */
				continue;
			if (p + 1 >= EFUSE_PHYS_SIZE || l + 1 >= EFUSE_LOG_SIZE)
				return -1;
			log[l] = phys[p++];
			log[l + 1] = phys[p++];
		}
	}
	return 0;
}
