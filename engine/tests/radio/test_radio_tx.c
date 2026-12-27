/* SPDX-License-Identifier: BSD-3-Clause
 * What goes to the adapter when we transmit, with the USB layer replaced. */
#include <windows.h>
#undef min
#undef max
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../radio/rtw_glue_priv.h"
#include "../../ap/beacon.h"
#include "rtw8821a.h"
#include "reg.h"
#include "tx.h"

static int failures, writes, fail_write, no_confirm, statuses, last_ack;
static u32 last_cookie;
static u8 last_pipe, last[4096];
static size_t last_len;
static u8 regs[0x10000];
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int usb_bulk_write(struct usb_dev *d, uint8_t pipe, const uint8_t *buf, size_t len)
{
	if (fail_write)
		return -1;
	writes++;
	last_pipe = pipe;
	last_len = len;
	memcpy(last, buf, len);
	if (pipe == 5 && !no_confirm)
		regs[REG_DWBCN0_CTRL + 2] |= 1;	/* the chip confirms a beacon upload */
	return 0;
}
struct usb_dev *usb_dev_open(unsigned long *e) { return NULL; }
void usb_dev_close(struct usb_dev *d) {}
void usb_dev_reg_io(struct usb_dev *d, struct reg_io *io) {}
int usb_dev_is_high_speed(struct usb_dev *d) { return 1; }
int usb_dev_bulk_pipes(struct usb_dev *d, uint8_t *in, uint8_t out[4]) { return -1; }
int usb_rx_start(struct usb_dev *d, uint8_t pipe) { return -1; }

/* What the adapter "sends" on the next poll. */
static u8 *rx_data;
static size_t rx_len;
int usb_rx_poll(struct usb_dev *d, unsigned ms, void *w, usb_rx_fn fn, void *c)
{
	size_t n = rx_len;

	rx_len = 0;
	if (n)
		fn(c, rx_data, n);
	return 0;
}
void usb_rx_stop(struct usb_dev *d) {}

static u8 r8(struct rtw_dev *d, u32 a) { return regs[a]; }
static u16 r16(struct rtw_dev *d, u32 a) { return regs[a] | regs[a + 1] << 8; }
static u32 r32(struct rtw_dev *d, u32 a) { return r16(d, a) | (u32)r16(d, a + 2) << 16; }
static struct rtw_glue *glue;
static u32 bad_reg;		/* writing here fails, as when unplugged */
static void put(u32 a, const void *v, size_t n)
{
	const u32 valid = REG_DWBCN0_CTRL + 2;	/* bit 0: upload confirmed; writing 1 clears it */
	u8 was = regs[valid];

	memcpy(regs + a, v, n);
	if (a <= valid && valid < a + n)
		regs[valid] = regs[valid] & 1 ? regs[valid] & ~1 : regs[valid] | (was & 1);
	glue->io_errors += a == bad_reg;
}
static void w8(struct rtw_dev *d, u32 a, u8 v) { put(a, &v, 1); }
static void w16(struct rtw_dev *d, u32 a, u16 v) { put(a, &v, 2); }
static void w32(struct rtw_dev *d, u32 a, u32 v) { put(a, &v, 4); }
static const struct rtw_hci_ops ops = { .read8 = r8, .read16 = r16, .read32 = r32, .write8 = w8, .write16 = w16,
	.write32 = w32, .write_data_rsvd_page = op_write_data_rsvd_page, .write_data_h2c = op_write_data_h2c };

static void on_status(void *c, uint32_t cookie, int ok) { statuses++; last_cookie = cookie; last_ack = ok; }
static void no_calibration(struct rtw_dev *d) {}

static u32 word(int i) { u32 v; memcpy(&v, last + i * 4, 4); return v; }

/* A firmware message in a USB read that ends at an unreadable page. */
static void message(struct rtw_glue *g, u8 id, const u8 *payload, size_t n)
{
	static u8 *page;
	u32 w0 = (u32)(n + 2), w2 = 1u << 28;

	if (!page) {
		DWORD old;

		page = VirtualAlloc(NULL, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		VirtualProtect(page + 4096, 4096, PAGE_NOACCESS, &old);
	}
	rx_len = 26 + n;
	rx_data = page + 4096 - rx_len;
	memset(rx_data, 0, rx_len);
	memcpy(rx_data, &w0, 4);
	memcpy(rx_data + 8, &w2, 4);
	rx_data[24] = id;
	memcpy(rx_data + 26, payload, n);
	rtw_glue_poll(g, 0, NULL);
}

static void report(struct rtw_glue *g, unsigned sn, int ok)
{
	u8 p[7] = { ok ? 0 : 0x40, 0, 0, 0, 0, 0, (u8)(sn << 2) };

	message(g, 3, p, 7);
}

static void age(struct rtw_glue *g, unsigned ms)
{
	for (int i = 0; i < TX_PENDING; i++)
		g->wait[i].sent -= msecs_to_jiffies(ms);
	rtw_glue_poll(g, 0, NULL);
}

static void test_reports(struct rtw_glue *g, const u8 *f, size_t n)
{
	unsigned a, b;

	/* answered by the report with its own number, once */
	statuses = 0;
	CHECK(rtw_glue_tx(g, f, n, 77) == 0);
	a = g->next_sn - 1;
	CHECK(rtw_glue_tx(g, f, n, 78) == 0);
	b = g->next_sn - 1;
	report(g, b, 0);
	CHECK(statuses == 1 && last_cookie == 78 && last_ack == 0);
	report(g, a, 1);
	report(g, a, 1);
	report(g, 50, 1);
	CHECK(statuses == 2 && last_cookie == 77 && last_ack == 1);

	/* a lost report: answered after a second; its number is not reused at
	 * once, so a late report cannot vouch for another frame */
	CHECK(rtw_glue_tx(g, f, n, 100) == 0);
	a = (g->next_sn + TX_PENDING - 1) % TX_PENDING;
	age(g, 0);
	CHECK(statuses == 2);
	age(g, 2000);
	age(g, 0);
	CHECK(statuses == 3 && last_cookie == 100 && last_ack == 0);
	for (u32 i = 0; i < 200; i++) {
		CHECK(rtw_glue_tx(g, f, n, 1000 + i) == 0);
		b = (g->next_sn + TX_PENDING - 1) % TX_PENDING;
		CHECK(b != a);
		report(g, b, 1);
		CHECK(last_cookie == 1000 + i && last_ack == 1);
	}
	report(g, a, 1);
	CHECK(statuses == 203);

	/* no room for a 65th frame; an abort answers all 64 */
	for (u32 i = 0; i < 64; i++)
		CHECK(rtw_glue_tx(g, f, n, i) == 0);
	CHECK(rtw_glue_tx_room(g) == 0 && rtw_glue_tx(g, f, n, 9) == -EAGAIN && statuses == 203);
	rtw_glue_tx_abort(g);
	CHECK(statuses == 267);
	age(g, 5000);
	CHECK(statuses == 267 && rtw_glue_tx_room(g) == 64);

	/* every message, however short, is safe to receive */
	CHECK(rtw_glue_tx(g, f, n, 5) == 0);
	for (int id = 0; id < 256; id++)
		for (size_t len = 0; len < 7; len++) {
			u8 p[7] = { 1, 1, 1, 1, 1, 1, 0xff };

			message(g, (u8)id, p, len);
		}
	CHECK(statuses == 267 && skb_queue_len(&g->rtwdev->c2h_queue) == 0);
	rtw_glue_tx_abort(g);
	age(g, 5000);
}

static void test_frames(void)
{
	static const u8 me[6] = { 2, 1, 1, 1, 1, 1 }, you[6] = { 2, 9, 9, 9, 9, 9 };
	u8 f[BEACON_BUF], req[40] = { 0x40 };
	struct beacon b;
	size_t n = beacon_build(f, NULL, me, "Canon-Print", 6, 0, NULL, 0);

	CHECK(n && beacon_parse(f, n, &b) && !strcmp(b.ssid, "Canon-Print") && b.channel == 6 && b.rsn && b.privacy);
	CHECK(f[4] == 0xff && !memcmp(b.bssid, me, 6) && b.exact && b.psk);
	for (size_t p = 36; p < n; p += 2u + f[p + 1])
		if (f[p] == 48) {
			f[p + 2 + 17] = 8;		/* WPA3 only */
			CHECK(beacon_parse(f, n, &b) && b.rsn && !b.psk);
			f[p + 2 + 12] = 200;		/* a count past the end */
			CHECK(beacon_parse(f, n, &b) && !b.psk);
		}
	f[40] = 0xc3;
	CHECK(beacon_parse(f, n, &b) && !b.exact);
	n = beacon_build(f, you, me, "Canon-Print", 6, 0, NULL, 0);
	CHECK(n && f[0] == 0x50 && !memcmp(f + 4, you, 6) && beacon_parse(f, n, &b));
	CHECK(beacon_build(f, NULL, me, "", 6, 0, NULL, 0) == 0);
	CHECK(beacon_build(f, NULL, me, "123456789012345678901234567890123", 6, 0, NULL, 0) == 0);
	CHECK(beacon_build(f, NULL, me, "12345678901234567890123456789012", 6, 0, NULL, 0) <= BEACON_BUF);

	CHECK(probe_req_matches(req, 26, "Canon-Print"));	/* any name */
	req[25] = 11;
	memcpy(req + 26, "Canon-Print", 11);
	CHECK(probe_req_matches(req, 37, "Canon-Print") && !probe_req_matches(req, 37, "Other"));
	CHECK(!probe_req_matches(req, 36, "Canon-Print") && !probe_req_matches(req, 25, "x"));
}

int main(void)
{
	struct rtw_glue *g = calloc(1, sizeof(*g));
	struct rtw_dev *d = calloc(1, sizeof(*d) + sizeof(struct rtw_usb));
	struct rtw_chip_info chip = rtw8821a_hw_spec;
	struct rtw_chip_ops cops = *chip.ops;
	u8 f[BEACON_BUF], bssid[6] = { 2, 1, 1, 1, 1, 1 };
	u16 sum = 0;
	size_t n;

	cops.phy_calibration = no_calibration;
	chip.ops = &cops;
	d->chip = &chip;
	d->hw = &g->hw;
	d->hci.ops = &ops;
	d->hci.type = RTW_HCI_TYPE_USB;
	d->hci.bulkout_num = 4;
	memcpy(rtw_get_usb_priv(d)->out_ep, "\5\6\10\11", 4);
	d->fifo.rsvd_drv_pg_num = 8;
	INIT_LIST_HEAD(&d->rsvd_page_list);
	skb_queue_head_init(&d->c2h_queue);
	glue = g;
	g->running = 1;
	g->rtwdev = d;
	g->hw.priv = d;
	g->cb.tx_status = on_status;
	CHECK(ap_init(g) == 0);

	test_frames();

	/* a probe response: descriptor, checksum, queue and report */
	n = beacon_build(f, bssid, bssid, "Canon-Print", 6, 0, NULL, 0);
	CHECK(rtw_glue_tx(g, f, n, 77) == 0);
	CHECK(last_len == 40 + n && !memcmp(last + 40, f, n));
	CHECK((word(0) & 0xffff) == n && (word(0) >> 16 & 0xff) == 40);
	CHECK((word(1) >> 8 & 0x1f) == TX_DESC_QSEL_MGMT && last_pipe == 9);
	for (int i = 0; i < 16; i++)
		sum ^= last[2 * i] | last[2 * i + 1] << 8;
	CHECK(sum == 0);
	CHECK(word(2) >> 19 & 1);			/* ask for a report */
	CHECK((word(4) >> 17 & 0x7f) == (4 << 1 | 1));	/* few tries: others wait behind it */
	CHECK(statuses == 0);
	report(g, 0, 1);
	CHECK(statuses == 1 && last_cookie == 77 && last_ack == 1);
	CHECK(rtw_glue_tx(g, f, n, 77) == 0);
	CHECK((word(6) & 0xfff) == 1 << 2);		/* the number the report returns */
	report(g, 1, 1);
	test_reports(g, f, n);

	/* other frames keep the chip's own number of tries */
	f[0] = 0x08;
	CHECK(rtw_glue_tx(g, f, n, 78) == 0 && !(word(4) >> 17 & 0x7f));
	f[0] = 0xb0;
	CHECK(rtw_glue_tx(g, f, n, 78) == 0 && !(word(4) >> 17 & 0x7f));
	f[0] = 0x50;
	rtw_glue_tx_abort(g);
	age(g, 5000);

	/* a USB failure is returned and leaves nothing pending */
	fail_write = 1;
	CHECK(rtw_glue_tx(g, f, n, 79) < 0 && rtw_glue_tx_room(g) == 64);
	fail_write = 0;

	/* beacon: refused when malformed, else uploaded through the beacon queue */
	n = beacon_build(f, NULL, bssid, "Canon-Print", 6, 0, NULL, 0);
	CHECK(rtw_glue_set_beacon(g, f, 35, 100) < 0 && rtw_glue_set_beacon(g, f, 513, 100) < 0);
	CHECK(rtw_glue_set_beacon(g, f, n, 0) < 0 && rtw_glue_set_beacon(g, f, n, 200) < 0 && !g->ap_on);
	CHECK(rtw_glue_set_beacon(g, f, 36, 100) < 0 && rtw_glue_set_beacon(g, f, n - 1, 100) < 0);
	for (size_t p = 36; p < n; p += 2u + f[p + 1])
		if (f[p] == 5) {
			f[p] = 6;	/* no TIM */
			CHECK(rtw_glue_set_beacon(g, f, n, 100) < 0);
			f[p] = 5;
			f[p + 3] = 0;	/* no DTIM period */
			CHECK(rtw_glue_set_beacon(g, f, n, 100) < 0);
			f[p + 3] = 1;
		}
	no_confirm = 1;
	regs[REG_DWBCN0_CTRL + 2] = 0;
	CHECK(rtw_glue_set_beacon(g, f, n, 100) < 0 && !g->ap_on);
	no_confirm = 0;
	bad_reg = REG_FWHW_TXQ_CTRL;		/* unplugged at the last step */
	CHECK(rtw_glue_set_beacon(g, f, n, 100) == -EIO && !g->ap_on);
	bad_reg = 0;
	CHECK(rtw_glue_set_bssid(g, (const u8 *)"\1\0\0\0\0\0") < 0 && rtw_glue_set_bssid(g, bssid) == 0);
	CHECK(rtw_glue_set_beacon(g, f, n, 100) == 0 && g->ap_on);
	CHECK(last_pipe == 5 && last_len == 40 + n && !memcmp(last + 40, f, n));
	CHECK((word(1) >> 8 & 0x1f) == TX_DESC_QSEL_BEACON);
	CHECK(!memcmp(regs + 0x610, bssid, 6) && !memcmp(regs + 0x618, bssid, 6));
	CHECK(r16(d, 0x554) == 100 && (regs[0x550] & BIT_EN_BCN_FUNCTION) && (r32(d, 0x100) >> 16 & 3) == RTW_NET_AP_MODE);
	CHECK(rtw_glue_set_bssid(g, bssid) < 0);
	bad_reg = REG_TCR;
	CHECK(rtw_glue_set_beacon(g, NULL, 0, 0) == -EIO && !g->ap_on);
	bad_reg = 0;
	CHECK(rtw_glue_set_beacon(g, f, n, 100) == 0 && g->ap_on);
	CHECK(rtw_glue_set_beacon(g, NULL, 0, 0) == 0 && !g->ap_on);
	CHECK(!(regs[0x550] & BIT_EN_BCN_FUNCTION) && (r32(d, 0x100) >> 16 & 3) == 0);

	/* radio.h refuses bad frames and calls made before radio_open() */
	CHECK(radio_tx(f, 23, 0) == -EINVAL && radio_tx(f, 2347, 0) == -EINVAL && radio_tx(NULL, 30, 0) == -EINVAL);
	CHECK(radio_tx(f, n, 0) == -ENODEV && radio_set_beacon(f, n, 100) == -ENODEV);
	if (!failures)
		printf("all checks passed\n");
	return failures != 0;
}
