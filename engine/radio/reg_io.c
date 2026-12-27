/* SPDX-License-Identifier: BSD-3-Clause */
#include "reg_io.h"

int reg_read8(const struct reg_io *io, uint16_t addr, uint8_t *v)
{
	return io->read(io->ctx, addr, v, 1);
}

int reg_read32(const struct reg_io *io, uint16_t addr, uint32_t *v)
{
	uint8_t b[4];
	int ret = io->read(io->ctx, addr, b, 4);

	if (!ret)
		*v = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
	return ret;
}

int reg_write8(const struct reg_io *io, uint16_t addr, uint8_t v)
{
	return io->write(io->ctx, addr, &v, 1);
}

int reg_write32(const struct reg_io *io, uint16_t addr, uint32_t v)
{
	uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };

	return io->write(io->ctx, addr, b, 4);
}

int reg_update8(const struct reg_io *io, uint16_t addr, uint8_t mask, uint8_t v)
{
	uint8_t cur;
	int ret = reg_read8(io, addr, &cur);

	return ret ? ret : reg_write8(io, addr, (uint8_t)((cur & ~mask) | (v & mask)));
}
