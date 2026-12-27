/* SPDX-License-Identifier: BSD-3-Clause
 * The adapter has a single one-colour light, so each state gets its own rhythm. */
#include "led_pattern.h"

int led_pattern_on(enum radio_led led, uint64_t ms)
{
	uint64_t t;

	switch (led) {
	case RADIO_LED_WAITING:		/* slow blink */
		return ms % 2000 < 1000;
	case RADIO_LED_JOINING:		/* fast blink */
		return ms % 250 < 125;
	case RADIO_LED_JOINED:		/* steady */
		return 1;
	case RADIO_LED_PRINTING:	/* on, with a short double wink */
		t = ms % 1500;
		return !(t < 120 || (t >= 240 && t < 360));
	case RADIO_LED_ERROR:		/* three flashes, then a pause */
		t = ms % 2400;
		return t < 1200 && t % 400 < 200;
	default:
		return 0;
	}
}
