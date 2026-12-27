/* SPDX-License-Identifier: BSD-3-Clause
 * DHCP, ARP and ping, on packets that end at an unreadable page. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../net/net.h"
#include "../../net/mdns.h"
#include "../../net/canon.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static const uint8_t US[6] = { 2, 0xaa, 0, 0, 0, 1 }, ANY[4], ALL[4] = { 255, 255, 255, 255 };
static struct net n;
static const struct net_lease *given;
static uint8_t out[NET_REPLY_MAX], *page;

static size_t input(const uint8_t *mac, uint16_t type, const uint8_t *p, size_t len)
{
	uint8_t *g = page + 4096 - len;

	memcpy(g, p, len);
	return net_input(&n, mac, type, g, len, out, &given);
}

static unsigned csum(const uint8_t *p, size_t len, uint32_t s)
{
	for (size_t i = 0; i < len; i++)
		s += i & 1 ? p[i] : (uint32_t)p[i] << 8;
	while (s >> 16)
		s = (s & 0xffff) + (s >> 16);
	return s;
}

static size_t ip(uint8_t *p, int proto, const uint8_t *src, const uint8_t *dst, size_t body)
{
	unsigned c;

	memset(p, 0, 20);
	p[0] = 0x45;
	p[2] = (uint8_t)((20 + body) >> 8);
	p[3] = (uint8_t)(20 + body);
	p[8] = 64;
	p[9] = (uint8_t)proto;
	memcpy(p + 12, src, 4);
	memcpy(p + 16, dst, 4);
	c = ~csum(p, 20, 0);
	p[10] = (uint8_t)(c >> 8);
	p[11] = (uint8_t)c;
	return 20 + body;
}

/* Sends one DHCP message; returns the reply's type, its address in got. */
static uint8_t got[4];
static int dhcp(uint8_t who, int type, const uint8_t *want, const uint8_t *server, const uint8_t *ciaddr)
{
	uint8_t mac[6] = { 2, 0, 0, 0, 0, who }, p[600] = { 0 }, *d = p + 28, *o = d + 240;
	size_t len, r;

	d[0] = d[1] = 1;
	d[2] = 6;
	memcpy(d + 4, "abcd", 4);
	if (ciaddr)
		memcpy(d + 12, ciaddr, 4);
	memcpy(d + 28, mac, 6);
	memcpy(d + 236, "\x63\x82\x53\x63", 4);
	*o++ = 53; *o++ = 1; *o++ = (uint8_t)type;
	*o++ = 12; *o++ = 5; memcpy(o, "Pho\ne", 5); o += 5;
	if (want) { *o++ = 50; *o++ = 4; memcpy(o, want, 4); o += 4; }
	if (server) { *o++ = 54; *o++ = 4; memcpy(o, server, 4); o += 4; }
	*o++ = 255;
	len = (size_t)(o - p) - 20;
	p[21] = 68;
	p[23] = 67;
	p[24] = (uint8_t)(len >> 8);
	p[25] = (uint8_t)len;
	len = ip(p, 17, ANY, ALL, len);
	CHECK(net_is_dhcp_request(NET_IPV4, p, len));
	r = input(mac, NET_IPV4, p, len);
	if (!r)
		return 0;
	CHECK(csum(out, 20, 0) == 0xffff && (size_t)(out[2] << 8 | out[3]) == r && r >= 328);
	CHECK(csum(out + 20, r - 20, csum(out + 12, 8, 17 + (uint32_t)r - 20)) == 0xffff);
	CHECK(!memcmp(out + 28 + 4, "abcd", 4) && !memcmp(out + 28 + 28, mac, 6) && out[21] == 67 && out[23] == 68);
	memcpy(got, out + 28 + 16, 4);
	{	/* Android wants a router and a DNS server, or it leaves */
		int n_ours = 0;

		for (uint8_t *q = out + 268; *q != 255; q += 2 + q[1])
			n_ours += (*q == 3 || *q == 6) && q[1] == 4 && !memcmp(q + 2, n.ip, 4);
		CHECK(n_ours == (out[270] == 6 ? 0 : 2));
	}
	return out[270];
}

static int printer(const uint8_t *p, size_t len, char *name)
{
	uint8_t *g = page + 4096 - len;

	memcpy(g, p, len);
	return mdns_is_printer(g, len, name);
}

/* As the iP8700 sends it, shortened. */
static void test_canon(void)
{
	static const char head[] = "BJNP\x81\x20\0\0\0\1\0\0\0\0\1\0";
	static const char xml[] = "<ivec:response>OK</ivec:response><ivec:status>idle</ivec:status><ivec:status_detail>MarkerSupplyAttention</ivec:status_detail>"
		"<![CDATA[BST:04;CTK:PBK,SET,/,C,IO;CIR:PBK=100,GY=090,Y=070,BK=090,C=000,M=090;DJS:NO;DWS:1570;DOC:4,00,NO;]]>";
	static const uint8_t us[4] = { 192, 168, 77, 1 }, it[4] = { 192, 168, 77, 11 };
	uint8_t p[700];
	char out[CANON_STATUS];
	size_t len = 16 + sizeof(xml) - 1;

	CHECK(canon_ask(us, it, p) == CANON_ASK && !memcmp(p + 28, "BJNP\1\x20", 6) && !memcmp(p + 16, it, 4) && p[22] == 0x21 && p[23] == 0xa3);
	CHECK(!canon_status(p, CANON_ASK, out));	/* a question is no answer */
	memcpy(p + 28, head, 16);
	memcpy(p + 44, xml, len - 16);
	len = net_udp_build(p, len, it, 8611, us, 8611);
	CHECK(canon_status(p, len, out) && !strcmp(out, "idle MarkerSupplyAttention 1570 PBK=100,GY=090,Y=070,BK=090,C=000,M=090 -"));
	p[35] = 1;				/* it reports an error instead */
	CHECK(!canon_status(p, len, out));
	/* only a state; cut off anywhere; far too long */
	memcpy(p + 28, head, 16);
	memcpy(p + 44, "<ivec:status>a b", 16);
	CHECK(canon_status(p, net_udp_build(p, 32, it, 8611, us, 8611), out) && !strcmp(out, "a_b - - - -"));
	memcpy(p + 28, head, 16);
	memcpy(p + 44, "DOC:4,01,2103;", 14);		/* as the iP8700 sends it */
	CHECK(canon_status(p, net_udp_build(p, 30, it, 8611, us, 8611), out) && !strcmp(out, "- - - - 2103"));
	for (size_t n = 0; n < sizeof(xml) - 1; n++) {
		memcpy(p + 28, head, 16);
		memcpy(p + 44, xml, n);
		canon_status(p, net_udp_build(p, 16 + n, it, 8611, us, 8611), out);
		CHECK(strlen(out) < CANON_STATUS);
	}
	memset(p + 44, 'x', 600);
	memcpy(p + 44, "<ivec:status>", 13);
	memcpy(p + 144, "<ivec:status_detail>", 20);
	memcpy(p + 344, "DWS:", 4);
	memcpy(p + 444, "CIR:", 4);
	memcpy(p + 604, "DOC:,", 5);
	CHECK(canon_status(p, net_udp_build(p, 616, it, 8611, us, 8611), out) && strlen(out) == 20 + 60 + 30 + 80 + 4 + 8);
}

static void test_mdns(void)
{
	static const uint8_t from[4] = { 192, 168, 77, 11 }, group[4] = { 224, 0, 0, 251 };
	/* an unrelated record, then _ipp._tcp.local PTR "Canon iP8700 series" */
	static const char answer[] = "\0\0\x84\0\0\0\0\2\0\0\0\0" "\1x\5local\0\0\1\0\1\0\0\0\x78\0\4\1\2\3\4"
		"\4_IPP\4_tcp\xc0\x0e\0\x0c\0\1\0\0\0\x78\0\x16\x13" "Canon iP8700 series\xc0\x23";
	/* as the iP8700 sends it: the second name only refers to the first */
	static const char canon[] = "\0\0\x84\0\0\0\0\2\0\0\0\0" "\x0a_universal\4_sub\4_ipp\4_tcp\5local\0\0\x0c\0\1\0\0\0\0\0\x16\x13" "Canon iP8700 series\xc0\x1c"
		"\xc0\x1c\0\x0c\0\1\0\0\0\0\0\2\xc0\x37";
	uint8_t p[600], ask[128];
	char name[MDNS_NAME] = "";
	size_t len = sizeof(canon) - 1;

	memcpy(p + 28, canon, len);
	len = net_udp_build(p, len, from, 5353, group, 5353);
	CHECK(len == 119 && printer(p, len, name) && !strcmp(name, "Canon iP8700 series"));
	p[len - 1] = 0x59;			/* refers to itself */
	CHECK(!printer(p, len, name));
	name[0] = '\0';
	len = sizeof(answer) - 1;

	memcpy(p + 28, answer, len);
	len = net_udp_build(p, len, from, 5353, group, 5353);
	CHECK(printer(p, len, name) && !strcmp(name, "Canon iP8700 series"));
	p[28 + 2] = 0;				/* a question, not an answer */
	CHECK(!printer(p, len, name));
	p[28 + 2] = 0x84;
	p[21] ^= 1;				/* not from the right port */
	CHECK(!printer(p, len, name));
	p[21] ^= 1;
	p[28 + 36] = 'X';			/* another service */
	CHECK(!printer(p, len, name));
	p[28 + 36] = '_';

	len = mdns_ask(from, ask);
	CHECK(len == 28 + 12 + 17 + 4 && ask[8] == 255 && csum(ask, 20, 0) == 0xffff && csum(ask + 20, len - 20, csum(ask + 12, 8, 17 + (uint32_t)len - 20)) == 0xffff);
	CHECK(!printer(ask, len, name));
	/* damaged answers, and names that point at themselves */
	srand(3);
	for (int i = 0; i < 200000; i++) {
		uint8_t q[200];
		size_t n = sizeof(answer) - 1;

		memcpy(q + 28, answer, n);
		if (i % 3 == 0)
			n = 12 + (size_t)rand() % (n - 12);
		for (int j = rand() % 4; j >= 0; j--)
			q[28 + 2 + rand() % (n - 2)] = (uint8_t)(rand() % 3 ? rand() : 0xc0);
		printer(q, net_udp_build(q, n, from, 5353, group, 5353), name);
		CHECK(strlen(name) < MDNS_NAME);
	}
}

int main(void)
{
	static const uint8_t other[4] = { 10, 0, 0, 5 };
	uint8_t a[4], b[4], p[400] = { 0 }, dev[6] = { 2, 0, 0, 0, 0, 1 };
	DWORD old;

	page = VirtualAlloc(NULL, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	VirtualProtect(page + 4096, 4096, PAGE_NOACCESS, &old);
	net_init(&n, US);

	CHECK(dhcp(1, 1, NULL, NULL, NULL) == 2 && !given);
	memcpy(a, got, 4);
	CHECK(!memcmp(a, n.ip, 3) && a[3] >= 10 && !memcmp(out + 16, a, 4));
	CHECK(dhcp(1, 3, a, n.ip, NULL) == 5 && !memcmp(got, a, 4) && given && !strcmp(given->name, "Pho?e"));
	CHECK(dhcp(2, 1, a, NULL, NULL) == 2 && memcmp(got, a, 4));	/* taken */
	memcpy(b, got, 4);
	CHECK(dhcp(2, 3, b, other, NULL) == 0);			/* chose another server */
	CHECK(dhcp(2, 3, a, NULL, NULL) == 6 && !given);		/* not its address */
	CHECK(dhcp(1, 3, NULL, NULL, a) == 5 && !memcmp(out + 16, a, 4));	/* renews */
	CHECK(dhcp(3, 3, other, NULL, NULL) == 6);			/* from another network */
	a[3] = 30;
	CHECK(dhcp(4, 3, a, NULL, NULL) == 5 && !memcmp(got, a, 4));	/* had it before we restarted */
	CHECK(dhcp(4, 4, a, n.ip, NULL) == 0);				/* someone else uses it */
	CHECK(dhcp(4, 1, a, NULL, NULL) == 2 && memcmp(got, a, 4));
	CHECK(dhcp(5, 8, NULL, NULL, a) == 5 && !memcmp(got, ANY, 4));
	for (int i = 20; i < 120; i++) {				/* more devices than addresses */
		CHECK(dhcp((uint8_t)i, 1, NULL, NULL, NULL) == 2);
		memcpy(b, got, 4);
		CHECK(dhcp((uint8_t)i, 3, b, n.ip, NULL) == 5 && b[3] < 10 + NET_LEASES);
	}

	/* a device that kept its address over our restart, without asking for it */
	net_init(&n, US);
	memcpy(p, "\0\1\10\0\6\4\0\1", 8);
	memcpy(p + 8, dev, 6);
	memcpy(p + 14, "\xc0\xa8\x4d\12", 4);
	memcpy(p + 24, "\xc0\xa8\x4d\14", 4);
	CHECK(input(dev, NET_ARP, p, 28) == 0 && given && !memcmp(given->mac, dev, 6));
	CHECK(input(dev, NET_ARP, p, 28) == 0 && !given);
	CHECK(dhcp(2, 1, NULL, NULL, NULL) == 2 && got[3] == 11);
	CHECK(dhcp(1, 1, NULL, NULL, NULL) == 2 && got[3] == 10);
	dev[5] = 9;			/* nor can another claim it that way */
	memcpy(p + 8, dev, 6);
	CHECK(input(dev, NET_ARP, p, 28) == 0 && !given);
	dev[5] = 1;

	/* ARP */
	memcpy(p, "\0\1\10\0\6\4\0\1", 8);
	memcpy(p + 8, dev, 6);
	memcpy(p + 14, a, 4);
	memcpy(p + 24, n.ip, 4);
	CHECK(input(dev, NET_ARP, p, 28) == 28 && out[7] == 2 && !memcmp(out + 8, US, 6) && !memcmp(out + 18, dev, 6));
	p[27]++;
	CHECK(input(dev, NET_ARP, p, 28) == 0 && input(dev, NET_ARP, p, 20) == 0);

	/* ping */
	memset(p, 0, sizeof(p));
	p[20] = 8;
	memset(p + 28, 'x', 57);
	{
		unsigned c = ~csum(p + 20, 65, 0);

		p[22] = (uint8_t)(c >> 8);
		p[23] = (uint8_t)c;
	}
	CHECK(input(dev, NET_IPV4, p, ip(p, 1, a, n.ip, 65)) == 85 && out[20] == 0 && csum(out + 20, 65, 0) == 0xffff);
	CHECK(!memcmp(out + 16, a, 4) && !memcmp(out + 12, n.ip, 4));
	CHECK(input(dev, NET_IPV4, p, ip(p, 1, a, other, 65)) == 0);

	/* a name lookup is refused at once */
	memset(p, 0, sizeof(p));
	memcpy(p + 20, "\x30\x39\0\65\0\45\0\0" "\xab\xcd\1\0\0\1\0\0\0\0\0\1" "\7example\3com\0\0\1\0\1", 37);
	CHECK(input(dev, NET_IPV4, p, ip(p, 17, a, n.ip, 37)) == 57 && !memcmp(out + 28, "\xab\xcd\x81\5\0\1\0\0\0\0\0\0\7example", 20));
	CHECK(out[21] == 53 && out[22] == 0x30 && out[23] == 0x39 && !memcmp(out + 16, a, 4));
	CHECK(csum(out + 20, 37, csum(out + 12, 8, 17 + 37)) == 0xffff);
	p[40] = 60;				/* a name longer than the packet */
	CHECK(input(dev, NET_IPV4, p, ip(p, 17, a, n.ip, 37)) == 0);

	test_mdns();
	test_canon();

	/* damaged and random packets */
	srand(5);
	for (int i = 0; i < 300000; i++) {
		size_t len = (size_t)rand() % 380;
		uint8_t q[400];

		for (size_t j = 0; j < len; j++)
			q[j] = (uint8_t)rand();
		if (len > 40 && rand() % 4) {
			ip(q, rand() % 2 ? 17 : 1, ANY, n.ip, len - 20);
			q[22] = 0;
			q[23] = rand() % 4 ? 67 : 53;
			if (len > 300) {
				size_t u = len - 20 - (size_t)(rand() % 3);

				q[24] = (uint8_t)(u >> 8);
				q[25] = (uint8_t)u;
				memcpy(q + 28, "\1\1\6", 3);
				memcpy(q + 56, dev, 6);
				memcpy(q + 264, "\x63\x82\x53\x63\x35\1", 6);
				q[270] = (uint8_t)(rand() % 9);
				q[272] = (uint8_t)(rand() % 40);
			}
		}
		CHECK(input(dev, rand() % 8 ? NET_IPV4 : NET_ARP, q, len) <= NET_REPLY_MAX);
	}
	if (!failures)
		printf("all checks passed\n");
	return failures != 0;
}
