/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef PRINTERWIFI_LED_PATTERN_H
#define PRINTERWIFI_LED_PATTERN_H
#include <stdint.h>
#include "../include/radio.h"

/* Should the light be on, `ms` after this state began? */
int led_pattern_on(enum radio_led led, uint64_t ms);
#endif
