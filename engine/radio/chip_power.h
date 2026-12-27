/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef PRINTERWIFI_CHIP_POWER_H
#define PRINTERWIFI_CHIP_POWER_H
#include "reg_io.h"

/* Bring the RTL8821A/8811A from its idle state to active (USB). */
int chip_power_on(const struct reg_io *io);
#endif
