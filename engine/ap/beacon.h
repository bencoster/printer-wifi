/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef PRINTERWIFI_BEACON_H
#define PRINTERWIFI_BEACON_H
#include <stddef.h>
#include <stdint.h>

struct beacon {
	uint8_t bssid[6];
	char ssid[33];		/* unprintable bytes shown as '?', empty when hidden */
	int channel;		/* 0 when not advertised */
	int exact;		/* ssid is the exact name: nothing was replaced */
	int rsn, wps, privacy;
	int psk;		/* takes a WPA2 password */
};

/* 1 for a well-formed beacon or probe response, 0 for anything else. */
int beacon_parse(const uint8_t *f, size_t len, struct beacon *b);

#define BEACON_BUF 1024
/* Builds a WPA2 network's beacon (da NULL, tim: bit n is set when something waits
 * for device number n, 1 to 15) or its probe response to da, ending
 * with the given extra elements. Returns the length, or 0 if the name is not 1
 * to 32 bytes or it does not fit. */
size_t beacon_build(uint8_t buf[BEACON_BUF], const uint8_t *da, const uint8_t bssid[6], const char *ssid,
		    int channel, uint16_t tim, const uint8_t *extra, size_t extra_len);

/* 1 if the frame is a probe request for this name or for any name. */
int probe_req_matches(const uint8_t *f, size_t len, const char *ssid);
#endif
