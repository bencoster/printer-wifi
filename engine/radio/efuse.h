/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef PRINTERWIFI_EFUSE_H
#define PRINTERWIFI_EFUSE_H
#include "reg_io.h"

#define EFUSE_PHYS_SIZE 512
#define EFUSE_LOG_SIZE  512
#define EFUSE_MAC_OFFSET 0x107	/* rtw8821au_efuse.mac_addr */

int efuse_read_physical(const struct reg_io *io, uint8_t phys[EFUSE_PHYS_SIZE]);
/* Expand the packed on-chip format; unwritten bytes are 0xff. */
int efuse_decode(const uint8_t phys[EFUSE_PHYS_SIZE], uint8_t log[EFUSE_LOG_SIZE]);
#endif
