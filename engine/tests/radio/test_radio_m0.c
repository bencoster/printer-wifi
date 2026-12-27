/* SPDX-License-Identifier: BSD-3-Clause
 * Power-on and factory-data code against a fake register file. */
#include <stdio.h>
#include <string.h>
#include "../../radio/chip_power.h"
#include "../../radio/efuse.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

struct fake {
	uint8_t reg[0x10000];
	uint8_t phys[EFUSE_PHYS_SIZE];
	int never_ready, efuse_dead, unplugged;
};

static int f_read(void *ctx, uint16_t a, void *b, uint16_t n)
{
	struct fake *f = ctx;

	if (f->unplugged)
		return -1;
	memcpy(b, f->reg + a, n);
	return 0;
}

static int f_write(void *ctx, uint16_t a, const void *b, uint16_t n)
{
	struct fake *f = ctx;

	if (f->unplugged)
		return -1;
	memcpy(f->reg + a, b, n);
	if (a == 0x05 && !f->never_ready)
		f->reg[5] &= (uint8_t)~1;	/* chip clears the start bit */
	if (a == 0x30 && n == 4 && !f->efuse_dead) {
		unsigned addr = (f->reg[0x31] | f->reg[0x32] << 8) & 0x3ff;

		f->reg[0x30] = f->phys[addr % EFUSE_PHYS_SIZE];
		f->reg[0x33] |= 0x80;
	}
	return 0;
}

static void f_sleep(void *ctx, unsigned ms) { (void)ctx; (void)ms; }

static struct fake f;
static const struct reg_io io = { &f, f_read, f_write, f_sleep };

static void reset(void)
{
	memset(&f, 0, sizeof(f));
	memset(f.phys, 0xff, sizeof(f.phys));
	f.reg[6] = 0x02;	/* power ready */
}

int main(void)
{
	static const uint8_t mac[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
	uint8_t phys[EFUSE_PHYS_SIZE], log[EFUSE_LOG_SIZE];

	reset();
	CHECK(chip_power_on(&io) == 0);
	CHECK(f.reg[0x2e] == 0x82 && (f.reg[0x10] & 0x40));
	reset();
	f.never_ready = 1;
	CHECK(chip_power_on(&io) != 0);
	reset();
	f.unplugged = 1;
	CHECK(chip_power_on(&io) != 0);
	CHECK(efuse_read_physical(&io, phys) != 0);

	/* MAC at 0x107..0x10c: block 0x20 word 3, block 0x21 words 0-2 (2-byte headers) */
	reset();
	{
		const uint8_t d[] = { 0x0f, 0x47, 0xaa, mac[0],
				      0x2f, 0x48, mac[1], mac[2], mac[3], mac[4], mac[5], 0xbb };
		memcpy(f.phys, d, sizeof(d));
	}
	CHECK(efuse_read_physical(&io, phys) == 0);
	CHECK(memcmp(phys, f.phys, sizeof(phys)) == 0);
	CHECK(f.reg[0xcf] == 0x00);
	CHECK(efuse_decode(phys, log) == 0);
	CHECK(memcmp(log + EFUSE_MAC_OFFSET, mac, 6) == 0);
	CHECK(log[0] == 0xff);

	/* 1-byte header: block 1, word 0 only */
	memset(phys, 0xff, sizeof(phys));
	phys[0] = 0x1e; phys[1] = 0x12; phys[2] = 0x34;
	CHECK(efuse_decode(phys, log) == 0 && log[8] == 0x12 && log[9] == 0x34 && log[10] == 0xff);

	/* blank, out of range and truncated data */
	memset(phys, 0xff, sizeof(phys));
	CHECK(efuse_decode(phys, log) == 0 && log[EFUSE_MAC_OFFSET] == 0xff);
	phys[0] = 0xef; phys[1] = 0xf0;		/* block 127: past the end */
	CHECK(efuse_decode(phys, log) == -1);
	memset(phys, 0x1f - 0x10, sizeof(phys));	/* valid-looking headers to the end */
	(void)efuse_decode(phys, log);
	memset(phys, 0x10, sizeof(phys));
	CHECK(efuse_decode(phys, log) == -1);

	reset();
	f.efuse_dead = 1;
	CHECK(efuse_read_physical(&io, phys) == -2);
	CHECK(f.reg[0xcf] == 0x00);

	printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
	return failures != 0;
}
