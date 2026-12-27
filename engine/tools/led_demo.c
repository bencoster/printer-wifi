/* SPDX-License-Identifier: BSD-3-Clause
 * Shows every status light pattern on the adapter.
 * usage: led_demo <rtw8821a_fw.bin> [seconds per pattern] */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "../include/radio.h"

int main(int argc, char **argv)
{
	static const struct { enum radio_led led; const char *what; } show[] = {
		{ RADIO_LED_WAITING, "waiting for the printer: slow blink" },
		{ RADIO_LED_JOINING, "printer is joining:      fast blink" },
		{ RADIO_LED_JOINED, "joined:                  steady on" },
		{ RADIO_LED_PRINTING, "printing:                on, double wink" },
		{ RADIO_LED_ERROR, "problem:                 three flashes, pause" },
		{ RADIO_LED_OFF, "off" },
	};
	const struct radio_cb cb = { 0 };
	int sec = argc > 2 ? atoi(argv[2]) : 6, ret;

	if (argc < 2) {
		printf("usage: led_demo <firmware> [seconds per pattern]\n");
		return 2;
	}
	if ((ret = radio_open(argv[1], &cb, NULL))) {
		printf("radio_open failed: %d\n", ret);
		return 3;
	}
	for (int i = 0; i < 6; i++) {
		printf("%s\n", show[i].what);
		fflush(stdout);
		radio_set_led(show[i].led);
		Sleep(show[i].led == RADIO_LED_OFF ? 1000 : sec * 1000);
	}
	radio_close();
	return 0;
}
