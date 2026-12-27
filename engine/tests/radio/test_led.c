/* SPDX-License-Identifier: BSD-3-Clause */
#include <stdio.h>
#include "../../radio/led_pattern.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static void count(enum radio_led led, int *on_ms, int *flashes)
{
	int prev = led_pattern_on(led, 11999);

	*on_ms = *flashes = 0;
	for (int t = 0; t < 12000; t++) {	/* a whole number of every period */
		int on = led_pattern_on(led, t);

		*on_ms += on;
		*flashes += on && !prev;
		prev = on;
	}
}

int main(void)
{
	int on, n;

	count(RADIO_LED_OFF, &on, &n);
	CHECK(on == 0);
	count(RADIO_LED_WAITING, &on, &n);
	CHECK(on == 6000 && n == 6);
	count(RADIO_LED_JOINING, &on, &n);
	CHECK(on == 6000 && n == 48);
	count(RADIO_LED_JOINED, &on, &n);
	CHECK(on == 12000 && n == 0);
	count(RADIO_LED_PRINTING, &on, &n);
	CHECK(on == 12000 - 8 * 240 && n == 16);
	count(RADIO_LED_ERROR, &on, &n);
	CHECK(on == 5 * 600 && n == 15);
	CHECK(led_pattern_on((enum radio_led)99, 0) == 0);
	CHECK(radio_set_led((enum radio_led)99) < 0 && radio_set_led((enum radio_led)-1) < 0);
	CHECK(radio_set_led(RADIO_LED_WAITING) < 0);	/* radio not open */
	if (!failures)
		printf("all checks passed\n");
	return failures != 0;
}
