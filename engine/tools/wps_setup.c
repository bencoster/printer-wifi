/* SPDX-License-Identifier: BSD-3-Clause
 * Gives a printer Wi-Fi details when its Wi-Fi button is pressed.
 * usage: wps_setup <rtw8821a_fw.bin> private | home  [log] [make=Canon]
 * private: details of a "Canon-Print" network with a new random password
 * home:    pick your network and type its password; it is not shown or saved
 * make:    who made the printer, one word: make=Epson. Only used with home */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/radio.h"
#include "../ap/beacon.h"
#include "../ap/wps_ap.h"
#include "own_key.h"

#define NETS 32

static CRITICAL_SECTION lock;
static struct net { struct beacon b; int rssi; } nets[NETS];
static int n_nets;

static void on_event(void *ctx, enum wps_ap_event ev, const char *who)
{
	(void)ctx;
	switch (ev) {
	case WPS_AP_OPEN:
		printf("\nReady. Within 2 minutes, hold the printer's Wi-Fi button until its\n"
		       "power light flashes, then let go.\n");
		break;
	case WPS_AP_JOINING:
		printf("A device is joining (%s)\n", who);
		break;
	case WPS_AP_DEVICE:
		printf("It says it is: %s\n", who);
		break;
	case WPS_AP_REFUSED:
		printf("Refused: %s\n", who);
		printf("If this is your printer, stop with Ctrl+C and start again with make= and one\n"
		       "word of the maker's name shown here.\n");
		break;
	case WPS_AP_ATTEMPT_FAILED:
		printf("That attempt failed. Still waiting.\n");
		break;
	default:		/* events of a private network that stays */
		break;
	}
	fflush(stdout);
}

static void on_scan(void *ctx, const uint8_t *f, size_t len, int rssi)
{
	struct beacon b;
	int i;

	(void)ctx;
	if ((f[0] != 0x80 && f[0] != 0x50) || !beacon_parse(f, len, &b) || !b.psk || !b.exact)
		return;
	EnterCriticalSection(&lock);
	for (i = 0; i < n_nets && strcmp(nets[i].b.ssid, b.ssid); i++)
		;
	if (i < NETS && (i == n_nets || rssi > nets[i].rssi)) {
		nets[i].b = b;
		nets[i].rssi = rssi;
		n_nets += i == n_nets;
	}
	LeaveCriticalSection(&lock);
}

static int scan(const char *firmware)
{
	static const struct radio_cb cb = { on_scan, NULL };

	if (radio_open(firmware, &cb, NULL))
		return -1;
	printf("Looking for networks...\n");
	for (int ch = 1; ch <= 13; ch++)
		if (!radio_set_channel(ch))
			Sleep(350);
	radio_close();
	return 0;
}

/* Nothing typed here is echoed, saved or logged. 0 on success. */
static int read_password(char *out, size_t size)
{
	HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
	DWORD mode;
	size_t n = 0;
	int ok;

	if (!GetConsoleMode(in, &mode)) {
		printf("Run this in a terminal window, so that the password is not shown.\n");
		return -1;
	}
	if (!SetConsoleMode(in, (mode | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT) & ~(DWORD)ENABLE_ECHO_INPUT)) {
		printf("This terminal cannot hide the password, so it was not asked for.\n");
		return -1;
	}
	printf("Password (not shown as you type): ");
	fflush(stdout);
	ok = fgets(out, (int)size, stdin) != NULL;
	SetConsoleMode(in, mode);
	printf("\n");
	if (ok)
		n = strcspn(out, "\r\n");
	out[n] = '\0';
	for (size_t i = 0; i < n; i++)
		ok &= out[i] >= 32 && out[i] < 127;
	if (!ok || n < 8 || n > 63) {
		printf("A Wi-Fi password has 8 to 63 plain characters.\n");
		return -1;
	}
	return 0;
}

static int choose_home(const char *firmware, struct wps_ap_config *c, char *key, size_t size)
{
	char line[16];
	int i;

	if (scan(firmware)) {
		printf("The adapter could not be started.\n");
		return -1;
	}
	if (!n_nets) {
		printf("No 2.4 GHz network with a WPA2 password was found.\n");
		return -1;
	}
	for (i = 0; i < n_nets; i++)
		printf("%2d  %-32s %d dBm\n", i + 1, nets[i].b.ssid, nets[i].rssi);
	printf("Your network's number: ");
	fflush(stdout);
	if (!fgets(line, sizeof(line), stdin) || (i = atoi(line)) < 1 || i > n_nets) {
		printf("That is not in the list.\n");
		return -1;
	}
	c->home_ssid = nets[i - 1].b.ssid;
	if (nets[i - 1].b.channel >= 1 && nets[i - 1].b.channel <= 11)
		c->channel = nets[i - 1].b.channel;
	if (read_password(key, size))
		return -1;
	c->home_passphrase = key;
	printf("%s's password will be sent, encrypted, to one device that says it was made by %s.\n",
	       c->home_ssid, c->home_maker);
	return 0;
}

static BOOL WINAPI on_ctrl_c(DWORD type)
{
	(void)type;
	wps_ap_stop();
	return TRUE;
}

int main(int argc, char **argv)
{
	static const char *const said[] = {
		[WPS_AP_DONE] = "Done. The details went to",
		[WPS_AP_TIMEOUT] = "Nobody took the details in time.",
		[WPS_AP_OVERLAP] = "Two devices pressed their buttons at once. Wait 2 minutes and try again.",
		[WPS_AP_STOPPED] = "Stopped.",
		[WPS_AP_RADIO] = "The adapter is missing, in use or failed.",
		[WPS_AP_BAD_CONFIG] = "WPS could not be started.",
	};
	struct wps_ap_config c = { .ssid = "Canon-Print", .channel = 6, .event = on_event };
	char own[OWN_KEY_LEN + 1], home[130] = "", who[128] = "";
	enum wps_ap_result r;
	int is_home = argc > 2 && !strcmp(argv[2], "home");

	if (argc < 3 || (!is_home && strcmp(argv[2], "private"))) {
		printf("usage: wps_setup <firmware> private | home  [log] [make=Canon]\n");
		return 2;
	}
	InitializeCriticalSection(&lock);
	c.firmware = argv[1];
	c.home_maker = "Canon";
	for (int i = 3; i < argc; i++) {
		if (!strcmp(argv[i], "log")) {
			c.verbose = 1;
		} else if (!strncmp(argv[i], "make=", 5) && strlen(argv[i]) >= 7) {
			c.home_maker = argv[i] + 5;
		} else {
			printf("Not understood: %s\n", argv[i]);
			return 2;
		}
	}
	if (own_key_random(own) || (is_home && choose_home(argv[1], &c, home, sizeof(home)))) {
		SecureZeroMemory(home, sizeof(home));
		return 3;
	}
	c.passphrase = own;
	SetConsoleCtrlHandler(on_ctrl_c, TRUE);
	r = wps_ap_run(&c, who);
	SecureZeroMemory(own, sizeof(own));
	SecureZeroMemory(home, sizeof(home));
	printf("%s", said[r]);
	if (r == WPS_AP_DONE)
		printf(" %s.", who[0] ? who : "a device that gave no name");
	printf("\n");
	if (r != WPS_AP_DONE && who[0])
		printf("The details were sent to %s, but it did not confirm them. It may have them.\n", who);
	return r == WPS_AP_DONE ? 0 : 1;
}
