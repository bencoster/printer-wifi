/* SPDX-License-Identifier: BSD-3-Clause
 * Milestone M5: the private network, until Ctrl+C or for a number of seconds.
 * usage: private_net <rtw8821a_fw.bin> <password file> <event log> [wps | nowps] [seconds]
 * The password is shown in the terminal only; the event log never has it. */
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../ap/wps_ap.h"
#include "own_key.h"

static FILE *event_log;

static void say(const char *fmt, ...)
{
	SYSTEMTIME t;
	va_list ap;

	GetLocalTime(&t);
	for (int i = 0; i < 2; i++) {
		FILE *f = i ? event_log : stdout;

		fprintf(f, "%02d:%02d:%02d  ", t.wHour, t.wMinute, t.wSecond);
		va_start(ap, fmt);
		vfprintf(f, fmt, ap);
		va_end(ap);
		fputc('\n', f);
		fflush(f);
	}
}

static void on_event(void *ctx, enum wps_ap_event ev, const char *who)
{
	static const char *const said[] = {
		[WPS_AP_OPEN] = "Push-button window open for 2 minutes",
		[WPS_AP_JOINING] = "Asks for Wi-Fi details:",
		[WPS_AP_DEVICE] = "It says it is:",
		[WPS_AP_REFUSED] = "Refused:",
		[WPS_AP_ATTEMPT_FAILED] = "That attempt failed. The window is still open.",
		[WPS_AP_CLOSED] = "Push-button window closed. Details went to:",
		[WPS_AP_WRONG_PASSWORD] = "Wrong password:",
		[WPS_AP_JOINED] = "Joined:",
		[WPS_AP_ADDRESS] = "Address:",
		[WPS_AP_LEFT] = "Left:",
		[WPS_AP_ON_AIR] = "On the air",
		[WPS_AP_PRINTER] = "Is a printer:",
		[WPS_AP_STATUS] = "State and ink:",
	};

	(void)ctx;
	say("%s %s", said[ev], ev == WPS_AP_CLOSED && !who[0] ? "nobody" : who);
}

static BOOL WINAPI on_ctrl_c(DWORD type)
{
	(void)type;
	wps_ap_stop();
	return TRUE;
}

static DWORD WINAPI stop_after(void *seconds)
{
	Sleep((DWORD)(uintptr_t)seconds * 1000);
	wps_ap_stop();
	return 0;
}

int main(int argc, char **argv)
{
	struct wps_ap_config c = { .ssid = "Canon-Print", .channel = 6, .stay = 1, .event = on_event };
	char key[OWN_KEY_LEN + 1];
	enum wps_ap_result r;

	if (argc < 4) {
		printf("usage: private_net <firmware> <password file> <event log> [wps | nowps] [seconds]\n");
		return 2;
	}
	if (own_key_load(argv[2], key)) {
		printf("The password file cannot be used: %s\n", argv[2]);
		return 3;
	}
	event_log = fopen(argv[3], "a");
	if (!event_log) {
		SecureZeroMemory(key, sizeof(key));
		printf("Cannot write %s\n", argv[3]);
		return 3;
	}
	c.firmware = argv[1];
	c.passphrase = key;
	c.window_sec = argc > 4 && !strcmp(argv[4], "nowps") ? -1 : 0;
	printf("\n  Network:   %s\n  Password:  %s\n\n", c.ssid, key);
	if (!c.window_sec)
		printf("Printer: hold its Wi-Fi button until the power light flashes, then let go.\n");
	printf("Phone: choose %s and type the password. It has no internet; stay connected.\n"
	       "Ctrl+C stops the network.\n\n", c.ssid);
	SetConsoleCtrlHandler(on_ctrl_c, TRUE);
	if (argc > 5 && atoi(argv[5]) > 0)
		CloseHandle(CreateThread(NULL, 0, stop_after, (void *)(uintptr_t)atoi(argv[5]), 0, NULL));
	say("Starting");
	r = wps_ap_run(&c, NULL);
	SecureZeroMemory(key, sizeof(key));
	say(r == WPS_AP_STOPPED ? "Stopped" : r == WPS_AP_RADIO ? "The adapter is missing, in use or failed" :
	    "The network could not be started");
	fclose(event_log);
	return r == WPS_AP_STOPPED ? 0 : 1;
}
