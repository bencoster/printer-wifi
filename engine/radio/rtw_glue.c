/* SPDX-License-Identifier: BSD-3-Clause
 * The parts of rtw88's usb.c and mac80211.c that this project needs, over
 * WinUSB. Register sequences are derived from Linux 6.18 rtw88 usb.c (GPL-2.0
 * OR BSD-3-Clause), Copyright(c) 2018-2019 Realtek Corporation. */
#include "rtw_glue_priv.h"
#include "reg.h"
#include "fw.h"
#include "mac.h"
#include "rx.h"
#include "tx.h"
#include "debug.h"
#include "rtw8821a.h"
#include "rx_split.h"

static struct rtw_glue *active;	/* for the wait hook, which has no argument */

static u32 reg_read(struct rtw_dev *rtwdev, u32 addr, u16 len)
{
	struct rtw_glue *g = to_glue(rtwdev);
	u32 v = 0;

	if (g->io.read(g->io.ctx, (u16)addr, &v, len) && g->io_errors++ < 4)
		rtw_err(rtwdev, "read register 0x%x failed\n", addr);
	return v;
}

static void reg_write(struct rtw_dev *rtwdev, u32 addr, const void *v, u16 len)
{
	struct rtw_glue *g = to_glue(rtwdev);

	if (g->io.write(g->io.ctx, (u16)addr, v, len) && g->io_errors++ < 4)
		rtw_err(rtwdev, "write register 0x%x failed\n", addr);
}

static u8 op_read8(struct rtw_dev *d, u32 a) { return (u8)reg_read(d, a, 1); }
static u16 op_read16(struct rtw_dev *d, u32 a) { return (u16)reg_read(d, a, 2); }
static u32 op_read32(struct rtw_dev *d, u32 a) { return reg_read(d, a, 4); }
static void op_write8(struct rtw_dev *d, u32 a, u8 v) { reg_write(d, a, &v, 1); }
static void op_write16(struct rtw_dev *d, u32 a, u16 v) { reg_write(d, a, &v, 2); }
static void op_write32(struct rtw_dev *d, u32 a, u32 v) { reg_write(d, a, &v, 4); }

static void op_firmware_page(struct rtw_dev *rtwdev, u32 page, const u8 *data, u32 size)
{
	u32 addr = FW_START_ADDR_LEGACY;

	rtw_write32_mask(rtwdev, REG_MCUFW_CTRL, BIT_ROM_PGE, page);
	while (size) {
		u16 n = size >= 196 ? 196 : size >= 8 ? 8 : 1;

		reg_write(rtwdev, addr, data, n);
		addr += n;
		data += n;
		size -= n;
	}
}

static int op_ok(struct rtw_dev *rtwdev) { (void)rtwdev; return 0; }
static void op_nothing(struct rtw_dev *rtwdev) { (void)rtwdev; }
static void op_ps(struct rtw_dev *rtwdev, bool enter) { (void)rtwdev; (void)enter; }

static void op_interface_cfg(struct rtw_dev *rtwdev)
{
	u8 burst = to_glue(rtwdev)->udev.speed == USB_SPEED_HIGH ? BIT_DMA_BURST_SIZE_512 : BIT_DMA_BURST_SIZE_64;
	u8 rxdma = BIT_DMA_BURST_CNT | BIT_DMA_MODE;

	u8p_replace_bits(&rxdma, burst, BIT_DMA_BURST_SIZE);
	rtw_write8(rtwdev, REG_RXDMA_MODE, rxdma);
	rtw_write16_set(rtwdev, REG_TXDMA_OFFSET_CHK, BIT_DROP_DATA_EN);
}

static void op_rx_agg(struct rtw_dev *rtwdev, bool enable)
{
	u16 v = u16_encode_bits(enable ? 0x5 : 0x0, BIT_RXDMA_AGG_PG_TH) |
		u16_encode_bits(enable ? 0x20 : 0x1, BIT_DMA_AGG_TO_V1);

	rtw_write16(rtwdev, REG_RXDMA_AGG_PG_TH, v);
	rtw_write8_set(rtwdev, REG_TXDMA_PQ_MAP, BIT_RXDMA_AGG_EN);
}

/* Only mac80211's queues use this; rtw_glue_tx() sends our frames. */
static int op_tx(struct rtw_dev *rtwdev, struct rtw_tx_pkt_info *i, struct sk_buff *s)
{
	(void)rtwdev; (void)i; (void)s;
	return -EOPNOTSUPP;
}

static const struct rtw_hci_ops glue_ops = {
	.tx_write = op_tx, .tx_kick_off = op_nothing, .setup = op_ok, .start = op_ok, .stop = op_nothing,
	.deep_ps = op_ps, .link_ps = op_ps, .interface_cfg = op_interface_cfg, .dynamic_rx_agg = op_rx_agg,
	.write_firmware_page = op_firmware_page, .write_data_rsvd_page = op_write_data_rsvd_page, .write_data_h2c = op_write_data_h2c,
	.read8 = op_read8, .read16 = op_read16, .read32 = op_read32,
	.write8 = op_write8, .write16 = op_write16, .write32 = op_write32,
};

static void on_item(void *ctx, const struct rx_item *it)
{
	struct rtw_glue *g = ctx;
	struct rtw_dev *rtwdev = g->rtwdev;
	struct ieee80211_rx_status st = { 0 };
	struct rtw_rx_pkt_stat stat;
	struct sk_buff *skb;

	if (!g->running)
		return;
	if (it->is_c2h) {
		const u8 *msg = it->desc + it->offset;

		/* The other messages are for Bluetooth sharing, power saving and
		 * scans that we do not use, and the driver trusts their length. */
		if (msg[0] == C2H_CCX_TX_RPT)
			ap_tx_report(g, msg + 2, it->len - 2);
		return;
	}
	rtw_rx_query_rx_desc(rtwdev, (void *)it->desc, &stat, &st);
	skb = alloc_skb((u32)(it->offset + it->len), GFP_ATOMIC);
	if (!skb)
		return;
	skb_put_data(skb, it->desc, (u32)(it->offset + it->len));
	skb_pull(skb, (u32)it->offset);
	rtw_rx_stats(rtwdev, stat.vif, skb);
	if (!stat.crc_err && g->cb.rx)
		g->cb.rx(g->cb_ctx, skb->data, skb->len - FCS_LEN, st.signal);
	kfree_skb(skb);
}

static void on_usb(void *ctx, const uint8_t *buf, size_t len)
{
	rx_split(buf, len, on_item, ctx);
}

static void pump(void)
{
	if (active && active->running)
		usb_rx_poll(active->usb, 0, NULL, on_usb, active);
}

static int fail(const char *what, int ret)
{
	shim_log(0, "%s failed: %d\n", what, ret);
	return ret;
}

static int bring_up(struct rtw_glue *g)
{
	struct rtw_dev *rtwdev = g->rtwdev;
	struct rtw_usb *rtwusb = rtw_get_usb_priv(rtwdev);
	u8 in, out[4];
	int ret, n = usb_dev_bulk_pipes(g->usb, &in, out);

	if (n < 1)
		return fail("reading USB endpoints", -EINVAL);
	rtwdev->hw = &g->hw;
	rtwdev->dev = &g->dev;
	rtwdev->chip = &rtw8821a_hw_spec;
	rtwdev->hci.ops = &glue_ops;
	rtwdev->hci.type = RTW_HCI_TYPE_USB;
	rtwdev->hci.bulkout_num = (u8)n;
	rtwusb->rtwdev = rtwdev;
	rtwusb->udev = &g->udev;
	rtwusb->pipe_in = in & 0x0f;
	for (int i = 0; i < n; i++)
		rtwusb->out_ep[i] = out[i];

	if ((ret = ap_init(g)))
		return fail("preparing the access point", ret);

	if ((ret = rtw_core_init(rtwdev)))
		return fail("driver setup", ret);
	g->core_ready = 1;
	if ((ret = rtw_chip_info_setup(rtwdev)))
		return fail("reading chip information", ret);
	if ((ret = rtw_register_hw(rtwdev, &g->hw)))
		return fail("registering the radio", ret);
	if (!g->wiphy.bands[NL80211_BAND_2GHZ])
		return fail("setting up 2.4 GHz", -ENOMEM);
	g->hw.conf.chandef.chan = &g->wiphy.bands[NL80211_BAND_2GHZ]->channels[0];
	g->hw.conf.chandef.width = NL80211_CHAN_WIDTH_20;
	g->hw.conf.chandef.center_freq1 = g->hw.conf.chandef.chan->center_freq;
	if ((ret = rtw_core_start(rtwdev)))
		return fail("starting the radio", ret);
	g->running = 1;
	if (g->io_errors)
		return fail("USB register access", -EIO);
	if (usb_rx_start(g->usb, in))
		return fail("starting USB receive", -EIO);
	rtw_glue_led(g, 0);	/* known state; radio.c only writes changes */
	return rtw_glue_set_channel(g, 1);
}

struct rtw_glue *rtw_glue_start(struct usb_dev *usb, const struct radio_cb *cb, void *ctx)
{
	struct rtw_glue *g = calloc(1, sizeof(*g));

	if (!g)
		return NULL;
	g->rtwdev = calloc(1, sizeof(struct rtw_dev) + sizeof(struct rtw_usb));
	if (!g->rtwdev) {
		free(g);
		return NULL;
	}
	g->usb = usb;
	g->cb = *cb;
	g->cb_ctx = ctx;
	usb_dev_reg_io(usb, &g->io);
	g->udev.speed = usb_dev_is_high_speed(usb) ? USB_SPEED_HIGH : USB_SPEED_FULL;
	g->hw.priv = g->rtwdev;
	g->hw.wiphy = &g->wiphy;
	g->wiphy.hw = &g->hw;
	g->wiphy.rts_threshold = U32_MAX;
	active = g;
	shim_pump = pump;
	if (bring_up(g)) {
		rtw_glue_stop(g);
		return NULL;
	}
	return g;
}

void rtw_glue_mac(struct rtw_glue *g, uint8_t mac[6])
{
	memcpy(mac, g->rtwdev->efuse.addr, 6);
}

int rtw_glue_set_channel(struct rtw_glue *g, int channel)
{
	struct ieee80211_supported_band *b = g->wiphy.bands[NL80211_BAND_2GHZ];
	unsigned before = g->io_errors;

	if (channel < 1 || channel > 13)
		return -EINVAL;
	g->hw.conf.chandef.chan = &b->channels[channel - 1];
	g->hw.conf.chandef.center_freq1 = b->channels[channel - 1].center_freq;
	rtw_set_channel(g->rtwdev);
	if (g->ap_on)
		g->rtwdev->chip->ops->phy_calibration(g->rtwdev);
	return g->io_errors == before ? 0 : -EIO;
}

void rtw_glue_led(struct rtw_glue *g, int on)
{
	g->rtwdev->chip->ops->led_set(&g->rtwdev->led_cdev, (enum led_brightness)!!on);
}

int rtw_glue_poll(struct rtw_glue *g, unsigned timeout_ms, void *wake)
{
	int n = usb_rx_poll(g->usb, timeout_ms, wake, on_usb, g);

	shim_run();
	ap_tx_expire(g);
	return n < 0 ? -1 : 0;
}

void rtw_glue_stop(struct rtw_glue *g)
{
	if (g->running) {
		rtw_glue_led(g, 0);
		rtw_glue_set_beacon(g, NULL, 0, 0);
		rtw_core_stop(g->rtwdev);
		g->running = 0;
		usb_rx_stop(g->usb);
	}
	if (g->core_ready) {
		if (g->wiphy.bands[NL80211_BAND_2GHZ])
			rtw_unregister_hw(g->rtwdev, &g->hw);
		rtw_core_deinit(g->rtwdev);
	}
	ap_free(g);
	active = NULL;
	shim_pump = NULL;
	free(g->rtwdev);
	free(g);
}
