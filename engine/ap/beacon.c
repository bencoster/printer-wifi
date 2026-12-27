/* SPDX-License-Identifier: BSD-3-Clause */
#include <string.h>
#include "beacon.h"

/* 1 if an RSN element offers AES with a WPA2 password (key type 2). */
static int rsn_has_psk(const uint8_t *v, size_t n)
{
	static const uint8_t oui[3] = { 0x00, 0x0f, 0xac };
	size_t p = 6, count;
	int aes = 0, psk = 0;

	for (int list = 0; list < 2; list++) {
		if (n < p + 2)
			return 0;
		count = v[p] | (size_t)v[p + 1] << 8;
		p += 2;
		if (count > (n - p) / 4)
			return 0;
		for (; count; count--, p += 4) {
			if (memcmp(v + p, oui, 3))
				continue;
			aes |= list == 0 && v[p + 3] == 4;
			psk |= list == 1 && v[p + 3] == 2;
		}
	}
	return aes && psk;
}

int beacon_parse(const uint8_t *f, size_t len, struct beacon *b)
{
	static const uint8_t wps[4] = { 0x00, 0x50, 0xf2, 0x04 };
	size_t p = 36;

	if (len < p || (f[0] != 0x80 && f[0] != 0x50))
		return 0;
	memset(b, 0, sizeof(*b));
	memcpy(b->bssid, f + 16, 6);
	b->privacy = f[34] >> 4 & 1;
	while (p < len) {
		const uint8_t *v = f + p + 2;
		size_t n;

		if (len - p < 2 || (n = f[p + 1]) > len - p - 2)
			return 0;
		if (f[p] == 0) {
			if (n > 32)
				return 0;
			b->exact = n > 0;
			for (size_t i = 0; i < n; i++) {
				b->exact &= v[i] >= 32 && v[i] < 127;
				b->ssid[i] = v[i] == 0 && !b->ssid[0] ? '\0' : v[i] >= 32 && v[i] < 127 ? (char)v[i] : '?';
			}
		} else if (f[p] == 3 && n == 1) {
			b->channel = v[0];
		} else if (f[p] == 48) {
			b->rsn = 1;
			b->psk = rsn_has_psk(v, n);
		} else if (f[p] == 221 && n >= 4 && !memcmp(v, wps, 4)) {
			b->wps = 1;
		}
		p += 2 + n;
	}
	return 1;
}

static uint8_t *ie(uint8_t *p, uint8_t id, const void *v, size_t n)
{
	*p++ = id;
	*p++ = (uint8_t)n;
	memcpy(p, v, n);
	return p + n;
}

size_t beacon_build(uint8_t buf[BEACON_BUF], const uint8_t *da, const uint8_t bssid[6], const char *ssid,
		    int channel, uint16_t tim, const uint8_t *extra, size_t extra_len)
{
	static const uint8_t rates[] = { 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24 };
	static const uint8_t ext_rates[] = { 0x30, 0x48, 0x60, 0x6c };
	static const uint8_t rsn[] = { 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 2, 0, 0 };
	uint8_t waiting[] = { 0, 1, 0, (uint8_t)(tim & 0xfe), (uint8_t)(tim >> 8) };
	uint8_t ch = (uint8_t)channel, erp = 0, *p = buf + 36;
	size_t n = strlen(ssid);

	if (!n || n > 32 || extra_len > BEACON_BUF - 256)
		return 0;
	memset(buf, 0, 36);
	buf[0] = da ? 0x50 : 0x80;
	if (da)
		memcpy(buf + 4, da, 6);
	else
		memset(buf + 4, 0xff, 6);
	memcpy(buf + 10, bssid, 6);
	memcpy(buf + 16, bssid, 6);
	buf[32] = 100;			/* beacon interval, about 102 ms */
	buf[34] = 0x11;			/* access point, encrypted */
	buf[35] = 0x04;			/* short slot */
	p = ie(p, 0, ssid, n);
	p = ie(p, 1, rates, sizeof(rates));
	p = ie(p, 3, &ch, 1);
	if (!da)
		p = ie(p, 5, waiting, sizeof(waiting));
	p = ie(p, 42, &erp, 1);
	p = ie(p, 48, rsn, sizeof(rsn));
	p = ie(p, 50, ext_rates, sizeof(ext_rates));
	if (extra_len)
		memcpy(p, extra, extra_len);
	p += extra_len;
	return (size_t)(p - buf);
}

int probe_req_matches(const uint8_t *f, size_t len, const char *ssid)
{
	size_t n;

	if (len < 26 || f[0] != 0x40 || f[24] != 0)
		return 0;
	n = f[25];
	if (n > len - 26)
		return 0;
	return n == 0 || (n == strlen(ssid) && !memcmp(f + 26, ssid, n));
}
