/* SPDX-License-Identifier: BSD-3-Clause */
#include <string.h>
#include "net.h"

#define FIRST_HOST 10
#define LEASE_SEC 86400
#define DHCP_MIN 240		/* up to and including the magic number */

enum { DISCOVER = 1, OFFER, REQUEST, DECLINE, ACK, NAK, RELEASE, INFORM };
enum { FREE, OFFERED, GIVEN, FOREIGN };

static unsigned get16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v >> 16); put16(p + 2, v & 0xffff); }

void net_init(struct net *n, const uint8_t mac[6])
{
	static const uint8_t ip[4] = { 192, 168, 77, 1 };

	memset(n, 0, sizeof(*n));
	memcpy(n->mac, mac, 6);
	memcpy(n->ip, ip, 4);
}

void net_lease_ip(const struct net *n, const struct net_lease *l, uint8_t ip[4])
{
	memcpy(ip, n->ip, 3);
	ip[3] = (uint8_t)(FIRST_HOST + (l - n->lease));
}

static uint32_t sum(uint32_t s, const uint8_t *p, size_t len)
{
	for (; len > 1; p += 2, len -= 2)
		s += get16(p);
	return len ? s + ((uint32_t)p[0] << 8) : s;
}

static unsigned fold(uint32_t s)
{
	while (s >> 16)
		s = (s & 0xffff) + (s >> 16);
	return ~s & 0xffff;
}

/* A whole IPv4 packet that is not a fragment: its header length, else 0. */
size_t net_ip_header(const uint8_t *p, size_t *len)
{
	size_t h, total;

	if (*len < 20 || p[0] >> 4 != 4)
		return 0;
	h = (p[0] & 15u) * 4u;
	total = get16(p + 2);
	if (h < 20 || total < h || total > *len || (get16(p + 6) & 0x3fff) || fold(sum(0, p, h)))
		return 0;
	*len = total;
	return h;
}

static void ip_build(uint8_t *p, size_t total, uint8_t proto, const uint8_t src[4], const uint8_t dst[4])
{
	memset(p, 0, 20);
	p[0] = 0x45;
	put16(p + 2, (unsigned)total);
	p[8] = 64;
	p[9] = proto;
	memcpy(p + 12, src, 4);
	memcpy(p + 16, dst, 4);
	put16(p + 10, fold(sum(0, p, 20)));
}

/* Puts the headers in front of the len bytes at p + 28. */
size_t net_udp_build(uint8_t *p, size_t len, const uint8_t src[4], unsigned from, const uint8_t dst[4], unsigned to)
{
	unsigned c;

	put16(p + 20, from);
	put16(p + 22, to);
	put16(p + 24, (unsigned)len + 8);
	put16(p + 26, 0);
	ip_build(p, 28 + len, 17, src, dst);
	c = fold(sum(sum(17 + (uint32_t)len + 8, p + 12, 8), p + 20, len + 8));
	put16(p + 26, c ? c : 0xffff);
	return 28 + len;
}

int net_is_dhcp_request(uint16_t type, const uint8_t *p, size_t len)
{
	size_t h = type == NET_IPV4 ? net_ip_header(p, &len) : 0;

	return h && p[9] == 17 && len >= h + 8 && get16(p + h + 2) == 67;
}

static struct net_lease *find(struct net *n, const uint8_t mac[6])
{
	for (int i = 0; i < NET_LEASES; i++)
		if ((n->lease[i].state == OFFERED || n->lease[i].state == GIVEN) && !memcmp(n->lease[i].mac, mac, 6))
			return &n->lease[i];
	return NULL;
}

static struct net_lease *by_ip(struct net *n, const uint8_t ip[4])
{
	if (memcmp(ip, n->ip, 3) || ip[3] < FIRST_HOST || ip[3] >= FIRST_HOST + NET_LEASES)
		return NULL;
	return &n->lease[ip[3] - FIRST_HOST];
}

/* The device's address, else the one it asks for if free, else the one unused
 * for longest. */
static struct net_lease *assign(struct net *n, const uint8_t mac[6], const uint8_t *want)
{
	struct net_lease *l = find(n, mac), *w = want ? by_ip(n, want) : NULL;

	if (!l && w && w->state == FREE)
		l = w;
	for (int state = FREE; !l && state <= FOREIGN; state++)
		for (int i = 0; i < NET_LEASES; i++)
			if (n->lease[i].state == state && (!l || n->lease[i].used < l->used))
				l = &n->lease[i];
	if (memcmp(l->mac, mac, 6) || l->state == FREE || l->state == FOREIGN) {
		memset(l, 0, sizeof(*l));
		memcpy(l->mac, mac, 6);
		l->state = OFFERED;
	}
	l->used = ++n->uses;
	return l;
}

struct options {
	int type;
	const uint8_t *want, *server, *name;
	size_t name_len;
};

static int read_options(const uint8_t *p, size_t len, struct options *o)
{
	memset(o, 0, sizeof(*o));
	while (len && p[0] != 255) {
		size_t n;

		if (p[0] == 0) {
			p++;
			len--;
			continue;
		}
		if (len < 2 || (n = p[1]) > len - 2)
			return 0;
		if (p[0] == 53 && n == 1)
			o->type = p[2];
		else if (p[0] == 50 && n == 4)
			o->want = p + 2;
		else if (p[0] == 54 && n == 4)
			o->server = p + 2;
		else if (p[0] == 12) {
			o->name = p + 2;
			o->name_len = n;
		}
		p += 2 + n;
		len -= 2 + n;
	}
	return o->type != 0;
}

static uint8_t *option(uint8_t *p, uint8_t code, const void *v, uint8_t n)
{
	p[0] = code;
	p[1] = n;
	memcpy(p + 2, v, n);
	return p + 2 + n;
}

/* We name ourselves as router and DNS server although this network leads nowhere.
 * Android counts a network without them as not connected, and leaves it. */
static size_t dhcp_reply(struct net *n, const uint8_t *req, uint8_t type, const uint8_t *yours, uint8_t *out)
{
	static const uint8_t mask[4] = { 255, 255, 255, 0 }, all[4] = { 255, 255, 255, 255 }, zero[4];
	const uint8_t *dst = all;
	uint8_t *d = out + 28, *p = d + DHCP_MIN, t[4];
	size_t len;

	memset(out, 0, 28 + 300);
	d[0] = 2;
	d[1] = 1;
	d[2] = 6;
	memcpy(d + 4, req + 4, 4);		/* transaction */
	memcpy(d + 10, req + 10, 2);		/* flags */
	if (type != NAK) {
		memcpy(d + 12, req + 12, 4);
		if (yours)
			memcpy(d + 16, yours, 4);
		if (memcmp(req + 12, zero, 4))
			dst = req + 12;
		else if (yours && !(req[10] & 0x80))
			dst = yours;
	}
	memcpy(d + 28, req + 28, 16);
	memcpy(d + 236, "\x63\x82\x53\x63", 4);
	p = option(p, 53, &type, 1);
	p = option(p, 54, n->ip, 4);
	if (type != NAK) {
		if (yours) {
			put32(t, LEASE_SEC);
			p = option(p, 51, t, 4);
		}
		p = option(p, 1, mask, 4);
		p = option(p, 3, n->ip, 4);
		p = option(p, 6, n->ip, 4);
	}
	*p++ = 255;
	len = (size_t)(p - d) < 300 ? 300 : (size_t)(p - d);
	return net_udp_build(out, len, n->ip, 67, dst, 68);
}

/* Every name lookup is refused at once, so that nobody waits for an answer. */
static size_t dns(struct net *n, const uint8_t *ip, const uint8_t *q, size_t len, unsigned port, uint8_t *out)
{
	size_t end = 12;

	if (len < 12 || (q[2] & 0x80) || get16(q + 4) != 1)
		return 0;
	while (end < len && q[end] && q[end] < 64)
		end += 1u + q[end];
	if (end + 5 > len || q[end] || end > 12 + 254)
		return 0;
	end += 5;			/* the name's end, type and class */
	memcpy(out + 28, q, end);
	out[30] = (uint8_t)(0x80 | (q[2] & 0x79));	/* an answer */
	out[31] = 5;					/* refused */
	memset(out + 34, 0, 6);
	return net_udp_build(out, end, n->ip, 53, ip + 12, port);
}

static size_t dhcp(struct net *n, const uint8_t from[6], const uint8_t *d, size_t len, uint8_t *out,
		   const struct net_lease **given)
{
	static const uint8_t zero[4];
	const uint8_t *want;
	struct net_lease *l;
	struct options o;
	uint8_t ip[4];

	if (len < DHCP_MIN || d[0] != 1 || d[1] != 1 || d[2] != 6 || memcmp(d + 28, from, 6) ||
	    memcmp(d + 236, "\x63\x82\x53\x63", 4) || !read_options(d + DHCP_MIN, len - DHCP_MIN, &o))
		return 0;
	l = find(n, from);
	switch (o.type) {
	case DISCOVER:
		l = assign(n, from, o.want);
		net_lease_ip(n, l, ip);
		return dhcp_reply(n, d, OFFER, ip, out);
	case REQUEST:
		if (o.server && memcmp(o.server, n->ip, 4)) {
			if (l && l->state == OFFERED)
				l->state = FREE;	/* it chose another server */
			return 0;
		}
		want = o.want ? o.want : memcmp(d + 12, zero, 4) ? d + 12 : NULL;
		if (!want)
			return 0;
		/* It may remember an address from before we were started. */
		l = assign(n, from, want);
		net_lease_ip(n, l, ip);
		if (memcmp(ip, want, 4))
			return dhcp_reply(n, d, NAK, NULL, out);
		l->state = GIVEN;
		if (o.name) {
			size_t k = o.name_len < sizeof(l->name) - 1 ? o.name_len : sizeof(l->name) - 1;

			for (size_t i = 0; i < k; i++)
				l->name[i] = o.name[i] >= 32 && o.name[i] < 127 ? (char)o.name[i] : '?';
			l->name[k] = '\0';
		}
		*given = l;
		return dhcp_reply(n, d, ACK, ip, out);
	case DECLINE:			/* it found another device using the address */
		if (l && o.want && by_ip(n, o.want) == l)
			l->state = FOREIGN;
		return 0;
	case RELEASE:
		if (l)
			l->state = FREE;
		return 0;
	case INFORM:
		return memcmp(d + 12, zero, 4) ? dhcp_reply(n, d, ACK, NULL, out) : 0;
	default:
		return 0;
	}
}

/* A device that was here before we restarted may go on using its address without
 * asking again. Note it, so that nobody else is offered it. */
static const struct net_lease *learn(struct net *n, const uint8_t from[6], const uint8_t ip[4])
{
	struct net_lease *l = by_ip(n, ip);

	if (!l || l->state != FREE || find(n, from))
		return NULL;
	memset(l, 0, sizeof(*l));
	memcpy(l->mac, from, 6);
	l->state = GIVEN;
	l->used = ++n->uses;
	return l;
}

static size_t arp(struct net *n, const uint8_t from[6], const uint8_t *p, size_t len, uint8_t *out,
		  const struct net_lease **given)
{
	static const uint8_t head[8] = { 0, 1, 8, 0, 6, 4, 0, 1 };

	if (len < 28 || memcmp(p, head, 7) || p[7] < 1 || p[7] > 2 || memcmp(p + 8, from, 6))
		return 0;
	*given = learn(n, from, p + 14);
	if (p[7] != 1 || memcmp(p + 24, n->ip, 4))
		return 0;
	memcpy(out, head, 8);
	out[7] = 2;
	memcpy(out + 8, n->mac, 6);
	memcpy(out + 14, n->ip, 4);
	memcpy(out + 18, p + 8, 10);
	return 28;
}

size_t net_input(struct net *n, const uint8_t from[6], uint16_t type, const uint8_t *p, size_t len,
		 uint8_t reply[NET_REPLY_MAX], const struct net_lease **given)
{
	size_t h;

	*given = NULL;
	if (type == NET_ARP)
		return arp(n, from, p, len, reply, given);
	if (type != NET_IPV4 || !(h = net_ip_header(p, &len)))
		return 0;
	if (net_is_dhcp_request(type, p, len)) {
		size_t udp = get16(p + h + 4);

		return udp < 8 || udp > len - h ? 0 : dhcp(n, from, p + h + 8, udp - 8, reply, given);
	}
	*given = learn(n, from, p + 12);
	if (p[9] == 17 && len >= h + 8 && get16(p + h + 2) == 53 && !memcmp(p + 16, n->ip, 4)) {
		size_t udp = get16(p + h + 4);

		return udp < 8 || udp > len - h ? 0 : dns(n, p, p + h + 8, udp - 8, get16(p + h), reply);
	}
	/* ping */
	if (p[9] != 1 || memcmp(p + 16, n->ip, 4) || len < h + 8 || p[h] != 8 || p[h + 1] || fold(sum(0, p + h, len - h)) ||
	    20 + len - h > NET_REPLY_MAX)
		return 0;
	memcpy(reply + 20, p + h, len - h);
	reply[20] = 0;
	put16(reply + 22, 0);
	put16(reply + 22, fold(sum(0, reply + 20, len - h)));
	ip_build(reply, 20 + len - h, 1, n->ip, p + 12);
	return 20 + len - h;
}
