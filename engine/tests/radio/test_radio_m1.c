/* SPDX-License-Identifier: BSD-3-Clause
 * Received-data splitting, beacon parsing and the compatibility runtime. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../linux_shim/wifi.h"
#include "../../radio/rx_split.h"
#include "../../ap/beacon.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static struct rx_item items[8];
static int n_items;
static void keep(void *ctx, const struct rx_item *it) { (void)ctx; if (n_items < 8) items[n_items++] = *it; }

/* The data ends right before an unreadable page: any read past it crashes. */
static int split(const uint8_t *b, size_t n)
{
	static uint8_t *page;
	DWORD old;

	if (!page) {
		page = VirtualAlloc(NULL, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		VirtualProtect(page + 4096, 4096, PAGE_NOACCESS, &old);
	}
	memcpy(page + 4096 - n, b, n);
	n_items = 0;
	return rx_split(page + 4096 - n, n, keep, NULL);
}

static size_t put_pkt(uint8_t *p, unsigned len, int phy, int c2h, uint8_t fc)
{
	uint32_t w0 = len | (phy ? 4u << 16 | 1u << 26 : 0), w2 = c2h ? 1u << 28 : 0;

	memset(p, 0, 24 + 32 + len + 8);
	memcpy(p, &w0, 4);
	memcpy(p + 8, &w2, 4);
	p[24 + (phy ? 32 : 0)] = fc;
	return (24 + (phy ? 32u : 0) + len + 7) & ~7u;
}

static void test_split(void)
{
	uint8_t b[1024];
	size_t a, n;

	a = put_pkt(b, 100, 1, 0, 0x80);
	n = a + put_pkt(b + a, 10, 0, 1, 0);
	CHECK(split(b, n) == 2);
	CHECK(items[0].offset == 56 && items[0].len == 100 && !items[0].is_c2h);
	CHECK(items[1].offset == 24 && items[1].len == 10 && items[1].is_c2h);
	CHECK(split(b, a - 8) == 0);		/* packet cut short */
	CHECK(split(b, a + 12) == 1);		/* second descriptor cut short */
	CHECK(split(b, 0) == 0 && split(b, 23) == 0);
	put_pkt(b, 100, 1, 0, 0x80);
	b[0] = 0xff;
	b[1] = 0x3f;
	CHECK(split(b, 200) == 0);		/* length past the end */
	put_pkt(b, 20, 1, 0, 0x80);
	CHECK(split(b, 80) == 0);		/* too short for a management header */
	put_pkt(b, 14, 1, 0, 0xd4);
	CHECK(split(b, 72) == 1);		/* an ACK is allowed to be that short */
	srand(1);
	for (int i = 0; i < 20000; i++) {
		n = (size_t)rand() % sizeof(b);
		for (size_t j = 0; j < n; j++)
			b[j] = (uint8_t)rand();
		split(b, n);
	}
}

static void test_beacon(void)
{
	uint8_t f[128] = { 0x80 };
	struct beacon b;
	size_t n = 36;
	const uint8_t ies[] = { 0, 4, 'T', 'e', 's', 't', 3, 1, 6, 48, 2, 1, 0, 221, 5, 0, 0x50, 0xf2, 4, 9 };

	memcpy(f + n, ies, sizeof(ies));
	n += sizeof(ies);
	f[16] = 0x02;
	CHECK(beacon_parse(f, n, &b) == 1);
	CHECK(!strcmp(b.ssid, "Test") && b.channel == 6 && b.rsn && b.wps && b.bssid[0] == 2);
	CHECK(beacon_parse(f, n - 1, &b) == 0);
	CHECK(beacon_parse(f, 35, &b) == 0);
	f[37] = 33;
	CHECK(beacon_parse(f, n, &b) == 0);
	f[0] = 0x08;
	CHECK(beacon_parse(f, n, &b) == 0);
}

static int runs;
static struct delayed_work dw, later;
static void nothing(struct work_struct *w) { (void)w; }
static void count(struct work_struct *w) { runs++; if (runs == 1) shim_queue(w, 0); }

static void test_shim(void)
{
	struct sk_buff_head q;
	struct sk_buff *s, *t;
	DECLARE_BITMAP(map, 40) = { 0 };

	INIT_DELAYED_WORK(&dw, count);
	INIT_DELAYED_WORK(&later, nothing);
	queue_delayed_work(shim_wq(), &later, 10000);
	CHECK(queue_delayed_work(shim_wq(), &dw, 0));
	CHECK(!queue_delayed_work(shim_wq(), &dw, 0));
	shim_run();
	CHECK(runs == 1);	/* requeued work waits for the next run */
	shim_run();
	CHECK(runs == 2);
	queue_delayed_work(shim_wq(), &dw, 10000);
	shim_run();
	CHECK(runs == 2 && cancel_delayed_work_sync(&dw) && !cancel_delayed_work_sync(&dw));

	skb_queue_head_init(&q);
	s = alloc_skb(16, 0);
	skb_reserve(s, 4);
	memcpy(skb_put(s, 4), "abcd", 4);
	*skb_push(s, 1) = 'X';
	t = skb_copy(s, 0);
	CHECK(t->len == 5 && !memcmp(t->data, "Xabcd", 5));
	skb_queue_tail(&q, s);
	skb_queue_tail(&q, t);
	CHECK(skb_dequeue(&q) == s && skb_queue_len(&q) == 1);
	kfree_skb(s);
	skb_queue_purge(&q);
	CHECK(skb_dequeue(&q) == NULL);

	CHECK(u32_get_bits(0x12345678, GENMASK(15, 8)) == 0x56);
	CHECK(u32_encode_bits(0x5, GENMASK(6, 4)) == 0x50);
	CHECK(FIELD_GET(BIT(31), 0x80000000u) == 1 && sign_extend32(0x1f, 4) == -1);
	set_bit(35, map);
	CHECK(test_bit(35, map) && find_first_bit(map, 40) == 35 && find_first_zero_bit(map, 40) == 0);
	CHECK(sizeof(struct ieee80211_hdr) == 30 && sizeof(struct ieee80211_mcs_info) == 16);
	CHECK(offsetof(struct ieee80211_mgmt, u.beacon.variable) == 36);
}

int main(void)
{
	test_split();
	test_beacon();
	test_shim();
	if (failures)
		printf("%d checks failed\n", failures);
	else
		printf("all checks passed\n");
	return failures != 0;
}
