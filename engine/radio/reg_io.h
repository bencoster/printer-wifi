/* SPDX-License-Identifier: BSD-3-Clause
 * Register access, so chip code can run on the real adapter or on a fake. */
#ifndef PRINTERWIFI_REG_IO_H
#define PRINTERWIFI_REG_IO_H
#include <stdint.h>

struct reg_io {
	void *ctx;
	int (*read)(void *ctx, uint16_t addr, void *buf, uint16_t len);
	int (*write)(void *ctx, uint16_t addr, const void *buf, uint16_t len);
	void (*sleep_ms)(void *ctx, unsigned ms);
};

int reg_read8(const struct reg_io *io, uint16_t addr, uint8_t *v);
int reg_read32(const struct reg_io *io, uint16_t addr, uint32_t *v);
int reg_write8(const struct reg_io *io, uint16_t addr, uint8_t v);
int reg_write32(const struct reg_io *io, uint16_t addr, uint32_t v);
int reg_update8(const struct reg_io *io, uint16_t addr, uint8_t mask, uint8_t v);
#endif
