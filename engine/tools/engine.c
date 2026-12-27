/* SPDX-License-Identifier: BSD-3-Clause
 * The private network for the tray app, which starts this as a hidden child.
 * usage: printerwifi-engine <firmware> <password file> <network name> <channel>
 *
 * stdout: one JSON object a line, {"event":"joined","who":"..."}. Only the first,
 * "network", holds the password; stdout is a pipe that only the app can read.
 * stdin: "wps" opens the push-button window, "stop" ends. So does the end of stdin,
 * which comes when the app has gone. */
#include <windows.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../ap/wps_ap.h"
#include "own_key.h"

static void text(const char *s)
{
	putchar('"');
	for (; *s; s++) {
		if (*s == '"' || *s == '\\')
			putchar('\\');
		if ((unsigned char)*s < 32)
			printf("\\u%04x", (unsigned)*s);
		else
			putchar(*s);
	}
	putchar('"');
}

static void say(const char *event, const char *who)
{
	printf("{\"event\":\"%s\",\"who\":", event);
	text(who);
	printf("}\n");
	fflush(stdout);
}

static void on_event(void *ctx, enum wps_ap_event ev, const char *who)
{
	static const char *const name[] = {
		[WPS_AP_OPEN] = "wps-open", [WPS_AP_JOINING] = "wps-joining", [WPS_AP_DEVICE] = "wps-device",
		[WPS_AP_REFUSED] = "wps-refused", [WPS_AP_ATTEMPT_FAILED] = "wps-failed", [WPS_AP_CLOSED] = "wps-closed",
		[WPS_AP_WRONG_PASSWORD] = "wrong-password", [WPS_AP_JOINED] = "joined", [WPS_AP_ADDRESS] = "address",
		[WPS_AP_LEFT] = "left", [WPS_AP_ON_AIR] = "on-air", [WPS_AP_PRINTER] = "printer",
		[WPS_AP_STATUS] = "status",
	};

	(void)ctx;
	say(name[ev], who);
}

static DWORD WINAPI commands(void *unused)
{
	char line[32];

	(void)unused;
	while (fgets(line, sizeof(line), stdin) && strcmp(line, "stop\n"))
		if (!strcmp(line, "wps\n"))
			wps_ap_open_window();
	for (;; Sleep(200))		/* again, in case the network was still starting */
		wps_ap_stop();
}

int wmain(int argc, wchar_t **argv)
{
	struct wps_ap_config c = { .stay = 1, .window_sec = -1, .event = on_event };
	char arg[3][1024], key[OWN_KEY_LEN + 1];
	enum wps_ap_result r;

	setlocale(LC_CTYPE, ".UTF8");		/* so that fopen takes any file name */
	if (argc != 5)
		return 2;
	for (int i = 0; i < 3; i++)
		if (!WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, arg[i], sizeof(arg[i]), NULL, NULL))
			return 2;
	c.firmware = arg[0];
	c.ssid = arg[2];
	c.channel = _wtoi(argv[4]);
	if (own_key_load(arg[1], key)) {
		say("ended", "password-file");
		return 3;
	}
	c.passphrase = key;
	printf("{\"event\":\"network\",\"who\":");
	text(c.ssid);
	printf(",\"password\":");
	text(key);
	printf("}\n");
	fflush(stdout);
	CloseHandle(CreateThread(NULL, 0, commands, NULL, 0, NULL));
	r = wps_ap_run(&c, NULL);
	SecureZeroMemory(key, sizeof(key));
	say("ended", r == WPS_AP_STOPPED ? "stopped" : r == WPS_AP_RADIO ? "adapter" : "settings");
	return r == WPS_AP_STOPPED ? 0 : 1;
}
