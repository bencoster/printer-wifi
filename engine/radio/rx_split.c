/* SPDX-License-Identifier: BSD-3-Clause */
#include "rx_split.h"

#define MIN_FRAME 14	/* shortest 802.11 control frame, with FCS */
#define MIN_FULL_HDR 28	/* data and management: 24-byte header, with FCS */

static uint32_t le32(const uint8_t *p)
{
	return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

int rx_split(const uint8_t *buf, size_t len, void (*fn)(void *ctx, const struct rx_item *it), void *ctx)
{
	size_t pos = 0;
	int n = 0;

	while (pos < len && len - pos >= RX_DESC_SIZE) {
		const uint8_t *d = buf + pos;
		uint32_t w0 = le32(d), w2 = le32(d + 8);
		size_t pkt = w0 & 0x3fff;
		size_t info = (w0 >> 16 & 0xf) * 8, shift = w0 >> 24 & 3;
		struct rx_item it = { d, RX_DESC_SIZE + info + shift, pkt, w2 >> 28 & 1 };
		int has_phy = w0 >> 26 & 1, ok;

		if (it.offset + pkt > len - pos)
			break;
		ok = it.is_c2h ? pkt >= 2 : pkt >= MIN_FRAME && (!has_phy || info >= 32);
		if (ok && !it.is_c2h && (d[it.offset] & 0x0c) != 0x04)
			ok = pkt >= MIN_FULL_HDR;
		if (ok) {
			fn(ctx, &it);
			n++;
		}
		pos += (it.offset + pkt + 7) & ~(size_t)7;
	}
	return n;
}
