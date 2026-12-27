/* SPDX-License-Identifier: BSD-3-Clause
 * Transmit and access point mode: what rtw88's usb.c and mac80211.c do for one
 * AP on port 0. Derived from Linux 6.18 rtw88 (GPL-2.0 OR BSD-3-Clause),
 * Copyright(c) 2018-2019 Realtek Corporation. */
#include "rtw_glue_priv.h"
#include "reg.h"
#include "fw.h"
#include "tx.h"
#include "debug.h"

#define REG_BCN_INTERVAL 0x0554
#define REPORT_TIMEOUT_MS 1000
#define REPORT_LATE_MS 3000	/* a number is not used again before this */

/* Bits of the descriptor's word 4 that rtw88 does not use. */
#define DESC_W4_RETRY_LIMIT_ENABLE BIT(17)
#define DESC_W4_RETRY_LIMIT GENMASK(23, 18)
#define PROBE_RESP_RETRIES 4

static const struct rtw_vif_port port0 = {
	.mac_addr = { .addr = 0x0610 },
	.bssid = { .addr = 0x0618 },
	.net_type = { .addr = 0x0100, .mask = 0x30000 },
	.aid = { .addr = 0x06a8, .mask = 0x7ff },
	.bcn_ctrl = { .addr = 0x0550, .mask = 0xff },
};

/* Which of the chip's queues, and so which USB endpoint, a frame goes to. */
static int queue_to_pipe(struct rtw_dev *rtwdev, u8 qsel)
{
	const struct rtw_rqpn *map = &rtwdev->chip->rqpn_table[rtwdev->hci.bulkout_num];
	enum rtw_dma_mapping dma;

	switch (qsel) {
	case TX_DESC_QSEL_BEACON:
	case TX_DESC_QSEL_HIGH:
	case TX_DESC_QSEL_H2C:
		dma = map->dma_map_hi;
		break;
	case TX_DESC_QSEL_MGMT:
		dma = map->dma_map_mg;
		break;
	default:
		dma = map->dma_map_be;
	}
	switch (dma) {
	case RTW_DMA_MAPPING_HIGH:
		return rtw_get_usb_priv(rtwdev)->out_ep[0];
	case RTW_DMA_MAPPING_NORMAL:
		return rtw_get_usb_priv(rtwdev)->out_ep[1];
	case RTW_DMA_MAPPING_LOW:
		return rtw_get_usb_priv(rtwdev)->out_ep[2];
	case RTW_DMA_MAPPING_EXTRA:
		return rtw_get_usb_priv(rtwdev)->out_ep[3];
	default:
		return -EINVAL;
	}
}

/* Puts the descriptor in front of the frame and sends both. */
static int send_skb(struct rtw_dev *rtwdev, struct rtw_tx_pkt_info *info, struct sk_buff *skb)
{
	u32 desc = rtwdev->chip->tx_pkt_desc_sz;
	int pipe = queue_to_pipe(rtwdev, info->qsel), ret;

	if (pipe <= 0)
		return -EINVAL;
	memset(skb_push(skb, desc), 0, desc);
	rtw_tx_fill_tx_desc(rtwdev, info, skb);
	/* A searching device has often left our channel. The chip's usual 48
	 * tries take 0.1 s, and everything else waits behind them. */
	if (info->qsel == TX_DESC_QSEL_MGMT && skb->data[desc] == 0x50)
		((struct rtw_tx_desc *)skb->data)->w4 |= cpu_to_le32(DESC_W4_RETRY_LIMIT_ENABLE) |
			le32_encode_bits(PROBE_RESP_RETRIES, DESC_W4_RETRY_LIMIT);
	rtw_tx_fill_txdesc_checksum(rtwdev, info, skb->data);
	ret = usb_bulk_write(to_glue(rtwdev)->usb, (u8)pipe, skb->data, skb->len);
	skb_pull(skb, desc);
	return ret ? -EIO : 0;
}

static struct sk_buff *frame_skb(struct rtw_dev *rtwdev, const u8 *data, u32 len)
{
	u32 desc = rtwdev->chip->tx_pkt_desc_sz;
	struct sk_buff *skb = alloc_skb(desc + len, GFP_KERNEL);

	if (skb) {
		skb_reserve(skb, desc);
		skb_put_data(skb, data, len);
	}
	return skb;
}

static int send_buf(struct rtw_dev *rtwdev, struct rtw_tx_pkt_info *info, const u8 *buf, u32 size)
{
	struct sk_buff *skb = frame_skb(rtwdev, buf, size);
	int ret;

	if (!skb)
		return -ENOMEM;
	info->tx_pkt_size = size;
	ret = send_skb(rtwdev, info, skb);
	kfree_skb(skb);
	return ret;
}

int op_write_data_rsvd_page(struct rtw_dev *rtwdev, u8 *buf, u32 size)
{
	struct rtw_tx_pkt_info info = { .qsel = TX_DESC_QSEL_BEACON, .ls = true };

	info.offset = rtwdev->chip->tx_pkt_desc_sz;
	return send_buf(rtwdev, &info, buf, size);
}

int op_write_data_h2c(struct rtw_dev *rtwdev, u8 *buf, u32 size)
{
	struct rtw_tx_pkt_info info = { .qsel = TX_DESC_QSEL_H2C };

	return send_buf(rtwdev, &info, buf, size);
}

static void finish(struct rtw_glue *g, struct tx_wait *w, int acked)
{
	if (!w->waiting)
		return;
	w->waiting = 0;
	if (g->cb.tx_status)
		g->cb.tx_status(g->cb_ctx, w->cookie, acked);
}

/* We match reports ourselves. The driver's own list may match a report to an
 * older frame with the same number, and drops frames without saying so. */
void ap_tx_report(struct rtw_glue *g, const u8 *p, size_t len)
{
	struct tx_wait *w;

	if (len < TX_REPORT_LEN)
		return;
	w = &g->wait[GET_CCX_REPORT_SEQNUM_V0(p) >> 2];
	w->reserved = 0;
	finish(g, w, GET_CCX_REPORT_STATUS_V0(p) == 0);
}

/* The firmware can lose a report; the caller still gets an answer. */
void ap_tx_expire(struct rtw_glue *g)
{
	for (int i = 0; i < TX_PENDING; i++) {
		struct tx_wait *w = &g->wait[i];

		if (w->reserved && time_after(jiffies, w->sent + msecs_to_jiffies(REPORT_LATE_MS)))
			w->reserved = 0;
		if (w->waiting && time_after(jiffies, w->sent + msecs_to_jiffies(REPORT_TIMEOUT_MS)))
			finish(g, w, 0);
	}
}

void rtw_glue_tx_abort(struct rtw_glue *g)
{
	for (int i = 0; i < TX_PENDING; i++)
		finish(g, &g->wait[i], 0);
}

int rtw_glue_tx_room(struct rtw_glue *g)
{
	int n = 0;

	for (int i = 0; i < TX_PENDING; i++)
		n += !g->wait[i].reserved;
	return n;
}

int rtw_glue_tx(struct rtw_glue *g, const uint8_t *frame, size_t len, uint32_t cookie)
{
	struct rtw_dev *rtwdev = g->rtwdev;
	struct ieee80211_hdr *hdr;
	struct rtw_tx_pkt_info info = { 0 };
	struct sk_buff *skb;
	unsigned sn = g->next_sn;
	int ret;

	while (g->wait[sn].reserved)
		if ((sn = (sn + 1) % TX_PENDING) == g->next_sn)
			return -EAGAIN;
	skb = frame_skb(rtwdev, frame, (u32)len);
	if (!skb)
		return -ENOMEM;
	hdr = (struct ieee80211_hdr *)skb->data;
	IEEE80211_SKB_CB(skb)->flags = IEEE80211_TX_CTL_REQ_TX_STATUS;
	IEEE80211_SKB_CB(skb)->control.vif = g->hw.shim_vif;
	rtw_tx_pkt_info_update(rtwdev, &info, NULL, skb);
	info.sn = sn << 2;
	if (ieee80211_is_mgmt(hdr->frame_control)) {
		info.qsel = TX_DESC_QSEL_MGMT;
	} else {
		/* no per-station rate control: one rate every 2.4 GHz device has */
		info.qsel = is_multicast_ether_addr(hdr->addr1) ? TX_DESC_QSEL_HIGH : TX_DESC_QSEL_TID0;
		info.rate = DESC_RATE11M;
		info.use_rate = true;
	}
	ret = send_skb(rtwdev, &info, skb);
	kfree_skb(skb);
	if (ret)
		return ret;
	g->wait[sn] = (struct tx_wait){ 1, 1, cookie, jiffies };
	g->next_sn = (sn + 1) % TX_PENDING;
	return 0;
}

int ap_init(struct rtw_glue *g)
{
	g->vif = calloc(1, sizeof(*g->vif) + sizeof(struct rtw_vif));
	if (!g->vif)
		return -ENOMEM;
	return 0;
}

void ap_free(struct rtw_glue *g)
{
	free(g->vif);
	g->vif = NULL;
}

int rtw_glue_set_bssid(struct rtw_glue *g, const uint8_t bssid[6])
{
	if (g->ap_on)
		return -EBUSY;
	if (bssid[0] & 1)
		return -EINVAL;
	memcpy(g->bssid, bssid, 6);
	return 0;
}

static int beacon_download(struct rtw_glue *g, const u8 *frame, u32 len)
{
	int ret;

	memcpy(g->beacon, frame, len);
	g->hw.shim_beacon = g->beacon;
	g->hw.shim_beacon_len = len;
	rtw_set_dtim_period(g->rtwdev, 1);
	ret = rtw_fw_download_rsvd_page(g->rtwdev);
	if (!ret)
		rtw_send_rsvd_page_h2c(g->rtwdev);
	return ret;
}

static void ap_start(struct rtw_glue *g)
{
	struct rtw_dev *rtwdev = g->rtwdev;
	struct rtw_vif *v = (struct rtw_vif *)g->vif->drv_priv;

	if (!is_valid_ether_addr(g->bssid))
		memcpy(g->bssid, rtwdev->efuse.addr, 6);
	memset(g->vif, 0, sizeof(*g->vif) + sizeof(*v));
	g->vif->type = NL80211_IFTYPE_AP;
	memcpy(g->vif->addr, g->bssid, 6);
	g->vif->bss_conf.bssid = g->bssid;
	INIT_LIST_HEAD(&v->rsvd_page_list);
	v->conf = &port0;
	memcpy(v->mac_addr, g->bssid, 6);
	memcpy(v->bssid, g->bssid, 6);
	v->net_type = RTW_NET_AP_MODE;
	v->bcn_ctrl = BIT_EN_BCN_FUNCTION | BIT_DIS_TSF_UDT;
	g->hw.shim_vif = g->vif;
	rtw_add_rsvd_page_bcn(rtwdev, v);
	rtw_vif_port_config(rtwdev, v, PORT_SET_MAC_ADDR | PORT_SET_BSSID | PORT_SET_NET_TYPE | PORT_SET_BCN_CTRL);
	rtw_write32_set(rtwdev, REG_TCR, BIT_TCR_UPDATE_HGQMD);
	rtwdev->ap_active = true;
	rtwdev->chip->ops->phy_calibration(rtwdev);
	g->ap_on = 1;
}

static void ap_stop(struct rtw_glue *g)
{
	struct rtw_dev *rtwdev = g->rtwdev;
	struct rtw_vif *v = (struct rtw_vif *)g->vif->drv_priv;

	rtw_write32_clr(rtwdev, REG_FWHW_TXQ_CTRL, BIT_EN_BCNQ_DL);
	rtw_write32_clr(rtwdev, REG_TCR, BIT_TCR_UPDATE_HGQMD);
	v->net_type = RTW_NET_NO_LINK;
	v->bcn_ctrl = BIT_DIS_TSF_UDT;
	rtw_vif_port_config(rtwdev, v, PORT_SET_NET_TYPE | PORT_SET_BCN_CTRL);
	rtw_remove_rsvd_page(rtwdev, v);
	rtwdev->ap_active = false;
	g->hw.shim_vif = NULL;
	g->hw.shim_beacon = NULL;
	g->ap_on = 0;
}

/* Every element must fit, and one must be a usable TIM: devices that sleep need
 * it to know when to listen. */
static int beacon_ok(const u8 *f, size_t len, int interval_tu)
{
	size_t p = 36;
	int tim = 0;

	if (len < p || len > BEACON_MAX || f[0] != 0x80 || interval_tu < 20 || interval_tu > 1000 ||
	    (f[32] | f[33] << 8) != interval_tu)
		return 0;
	while (p < len) {
		if (len - p < 2 || len - p - 2 < f[p + 1])
			return 0;
		if (f[p] == 5)
			tim += f[p + 1] >= 4 && f[p + 3] >= 1 ? 1 : 2;
		p += 2u + f[p + 1];
	}
	return tim == 1;
}

int rtw_glue_set_beacon(struct rtw_glue *g, const uint8_t *frame, size_t len, int interval_tu)
{
	unsigned before = g->io_errors;
	int ret = 0;

	if (frame) {
		if (!beacon_ok(frame, len, interval_tu))
			return -EINVAL;
		if (!g->ap_on)
			ap_start(g);
		rtw_write16(g->rtwdev, REG_BCN_INTERVAL, (u16)interval_tu);
		ret = beacon_download(g, frame, (u32)len);
		if (!ret)
			rtw_write32_set(g->rtwdev, REG_FWHW_TXQ_CTRL, BIT_EN_BCNQ_DL);
	}
	if (!ret && g->io_errors != before)
		ret = -EIO;
	if (g->ap_on && (ret || !frame))
		ap_stop(g);
	return g->io_errors != before ? -EIO : ret;
}
