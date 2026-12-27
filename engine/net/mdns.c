/* SPDX-License-Identifier: BSD-3-Clause */
#include <ctype.h>
#include <string.h>
#include "mdns.h"
#include "net.h"

#define PORT 5353
#define PTR 12

static const uint8_t service[] = "\4_ipp\4_tcp\5local";	/* with its final 0 */

static unsigned get16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

size_t mdns_ask(const uint8_t ip[4], uint8_t *out)
{
	static const uint8_t group[4] = { 224, 0, 0, 251 };
	uint8_t *q = out + 28;
	uint32_t s = 0;
	size_t len = 12 + sizeof(service) + 4;

	memset(out, 0, 28 + len);
	q[5] = 1;				/* one question */
	memcpy(q + 12, service, sizeof(service));
	q[13 + sizeof(service)] = PTR;
	q[14 + sizeof(service)] = 0x80;		/* the answer may come to us alone */
	q[15 + sizeof(service)] = 1;
	len = net_udp_build(out, len, ip, PORT, group, PORT);
	out[8] = 255;				/* some ignore anything less */
	out[10] = out[11] = 0;
	for (int i = 0; i < 20; i += 2)
		s += get16(out + i);
	s = (s & 0xffff) + (s >> 16);
	s = ~(s + (s >> 16)) & 0xffff;
	out[10] = (uint8_t)(s >> 8);
	out[11] = (uint8_t)s;
	return len;
}

/* Where the name at `at` ends, or 0 if it is damaged. */
static size_t skip(const uint8_t *d, size_t len, size_t at)
{
	while (at < len) {
		if (d[at] >= 0xc0)
			return at + 2 <= len ? at + 2 : 0;
		if (d[at] > 63)
			return 0;
		if (!d[at])
			return at + 1;
		at += 1u + d[at];
	}
	return 0;
}

/* Where the name's first part is; a name may be a reference to an earlier one. */
static size_t follow(const uint8_t *d, size_t len, size_t at)
{
	for (int jumps = 0; at + 2 <= len && jumps < 8; jumps++) {
		if (d[at] < 0xc0)
			return at;
		at = get16(d + at) & 0x3fff;
	}
	return len;
}

static int is_service(const uint8_t *d, size_t len, size_t at)
{
	size_t k = 0;

	for (int jumps = 0; at < len;) {
		size_t n = d[at];

		if (n >= 0xc0) {
			if (at + 2 > len || ++jumps > 8)
				return 0;
			at = get16(d + at) & 0x3fff;
			continue;
		}
		if (n > 63 || n != service[k] || at + 1 + n > len)
			return 0;
		if (!n)
			return 1;
		for (size_t i = 1; i <= n; i++)
			if (tolower(d[at + i]) != service[k + i])
				return 0;
		at += 1 + n;
		k += 1 + n;
	}
	return 0;
}

int mdns_is_printer(const uint8_t *p, size_t len, char name[MDNS_NAME])
{
	size_t h = net_ip_header(p, &len), at = 12, udp;
	const uint8_t *d;
	unsigned records;

	if (!h || p[9] != 17 || len < h + 8 + 12 || get16(p + h) != PORT)
		return 0;
	udp = get16(p + h + 4);
	if (udp < 8 + 12 || udp > len - h)
		return 0;
	d = p + h + 8;
	len = udp - 8;
	if (!(d[2] & 0x80))
		return 0;
	for (unsigned i = get16(d + 4); i; i--)
		if (!(at = skip(d, len, at)) || (at += 4) > len)
			return 0;
	records = get16(d + 6) + get16(d + 8) + get16(d + 10);
	while (records--) {
		size_t owner = at, first, n, size;

		if (!(at = skip(d, len, at)) || at + 10 > len)
			return 0;
		size = get16(d + at + 8);
		if (size > len - at - 10)
			return 0;
		first = follow(d, len, at + 10);
		n = first < len ? d[first] : 0;
		if (get16(d + at) == PTR && size && n && n < 64 && first + 1 + n <= len && is_service(d, len, owner)) {
			for (size_t i = 0; i < n; i++) {
				uint8_t c = d[first + 1 + i];

				name[i] = c >= 32 && c < 127 ? (char)c : '?';
			}
			name[n] = '\0';
			return 1;
		}
		at += 10 + size;
	}
	return 0;
}
