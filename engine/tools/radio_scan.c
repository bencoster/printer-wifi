/* SPDX-License-Identifier: BSD-3-Clause
 * Milestone M1: listen on each 2.4 GHz channel and list the networks heard.
 * usage: radio_scan <rtw8821a_fw.bin> [ms per channel] [log level]
 * exit 0 only if at least one network was decoded */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "../include/radio.h"
#include "../ap/beacon.h"

extern int shim_log_level;

static CRITICAL_SECTION lock;
static struct entry { struct beacon b; int rssi, count; } nets[128];
static int n_nets, beacons, bad;
static volatile LONG frames;

static void on_rx(void *ctx, const uint8_t *f, size_t len, int rssi)
{
	struct beacon b;
	int i;

	(void)ctx;
	EnterCriticalSection(&lock);
	InterlockedIncrement(&frames);
	if (f[0] == 0x80 || f[0] == 0x50) {
		if (!beacon_parse(f, len, &b)) {
			bad++;
		} else {
			beacons++;
			for (i = 0; i < n_nets && memcmp(nets[i].b.bssid, b.bssid, 6); i++)
				;
			if (i < 128) {
				if (i == n_nets) {
					n_nets++;
					nets[i].rssi = -200;
				}
				nets[i].b = b;
				nets[i].count++;
				if (rssi > nets[i].rssi)
					nets[i].rssi = rssi;
			}
		}
	}
	LeaveCriticalSection(&lock);
}

static void on_status(void *ctx, uint32_t cookie, int acked)
{
	(void)ctx; (void)cookie; (void)acked;
}

int main(int argc, char **argv)
{
	const struct radio_cb cb = { on_rx, on_status };
	int ms = argc > 2 ? atoi(argv[2]) : 400, ret;
	ULONGLONG t0 = GetTickCount64();
	uint8_t m[6];

	if (argc < 2) {
		printf("usage: radio_scan <firmware> [ms per channel] [log level]\n");
		return 2;
	}
	shim_log_level = argc > 3 ? atoi(argv[3]) : 2;
	InitializeCriticalSection(&lock);
	if ((ret = radio_open(argv[1], &cb, NULL))) {
		printf("radio_open failed: %d\n", ret);
		return 3;
	}
	radio_set_led(RADIO_LED_WAITING);
	radio_get_mac(m);
	printf("radio up in %llu ms, MAC %02x:%02x:%02x:%02x:%02x:%02x\n", GetTickCount64() - t0,
	       m[0], m[1], m[2], m[3], m[4], m[5]);
	for (int ch = 1; ch <= 13; ch++) {
		LONG before = frames;

		if ((ret = radio_set_channel(ch))) {
			printf("channel %d failed: %d\n", ch, ret);
			break;
		}
		Sleep(ms);
		printf("channel %2d: %ld frames\n", ch, frames - before);
	}
	radio_close();
	printf("%ld frames, %d beacons, %d malformed, %d networks\n", frames, beacons, bad, n_nets);
	for (int i = 0; i < n_nets; i++) {
		const struct entry *e = &nets[i];
		const uint8_t *a = e->b.bssid;

		printf("%02x:%02x:%02x:%02x:%02x:%02x ch %2d %4d dBm x%-3d %-8s%-4s %s\n", a[0], a[1], a[2], a[3],
		       a[4], a[5], e->b.channel, e->rssi, e->count, e->b.psk ? "WPA2" : e->b.rsn ? "WPA3" : e->b.privacy ? "old" : "open",
		       e->b.wps ? "WPS" : "", e->b.ssid[0] ? e->b.ssid : "(hidden)");
	}
	return n_nets && !ret ? 0 : 1;
}
