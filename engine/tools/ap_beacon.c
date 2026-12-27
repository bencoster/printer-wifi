/* SPDX-License-Identifier: BSD-3-Clause
 * Milestone M2: put "Canon-Print" on the air and answer devices that search.
 * Nothing can join yet.
 * usage: ap_beacon <rtw8821a_fw.bin> [seconds] [channel] [name] */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "../include/radio.h"
#include "../ap/beacon.h"

static const char *name = "Canon-Print";
static uint8_t mac[6];
static int channel = 6;
static volatile LONG ready, asked, answered, acked, lost;
static struct { uint8_t mac[6]; } peers[64];
static struct { uint8_t mac[6]; int busy; } who[256];	/* cookie -> asker; radio thread only */
static volatile LONG n_peers;

static void on_rx(void *ctx, const uint8_t *f, size_t len, int rssi)
{
	uint8_t buf[BEACON_BUF];
	uint8_t slot;

	(void)ctx; (void)rssi;
	if (!ready || !probe_req_matches(f, len, name))
		return;
	slot = (uint8_t)InterlockedIncrement(&asked);
	if (who[slot].busy || radio_tx(buf, beacon_build(buf, f + 10, mac, name, channel, 0, NULL, 0), slot))
		return;
	who[slot].busy = 1;
	memcpy(who[slot].mac, f + 10, 6);
	InterlockedIncrement(&answered);
}

static void on_status(void *ctx, uint32_t cookie, int ok)
{
	LONG i;

	(void)ctx;
	who[cookie].busy = 0;
	InterlockedIncrement(ok ? &acked : &lost);
	if (!ok)
		return;
	for (i = 0; i < n_peers && memcmp(peers[i].mac, who[cookie].mac, 6); i++)
		;
	if (i == n_peers && i < 64) {
		memcpy(peers[i].mac, who[cookie].mac, 6);
		InterlockedIncrement(&n_peers);
	}
}

int main(int argc, char **argv)
{
	const struct radio_cb cb = { on_rx, on_status };
	int sec = argc > 2 ? atoi(argv[2]) : 60, ret;
	uint8_t buf[BEACON_BUF];
	size_t len;

	if (argc < 2) {
		printf("usage: ap_beacon <firmware> [seconds] [channel] [name]\n");
		return 2;
	}
	if (argc > 3)
		channel = atoi(argv[3]);
	if (argc > 4)
		name = argv[4];
	if ((ret = radio_open(argv[1], &cb, NULL))) {
		printf("radio_open failed: %d\n", ret);
		return 3;
	}
	radio_get_mac(mac);
	len = beacon_build(buf, NULL, mac, name, channel, 0, NULL, 0);
	if (!len || (ret = radio_set_channel(channel)) || (ret = radio_set_bssid(mac)) ||
	    (ret = radio_set_beacon(buf, len, 100))) {
		printf("could not start the network: %d\n", ret);
		radio_close();
		return 4;
	}
	ready = 1;
	radio_set_led(RADIO_LED_WAITING);
	printf("\"%s\" is on channel %d for %d seconds\n", name, channel, sec);
	fflush(stdout);
	for (int t = 1; t <= sec; t++) {
		Sleep(1000);
		if (t % 10 && t != sec)
			continue;
		printf("%3d s: %ld searches heard, %ld answered, %ld confirmed by %ld devices, %ld unconfirmed\n",
		       t, asked, answered, acked, n_peers, lost);
		fflush(stdout);
	}
	radio_close();
	return 0;
}
