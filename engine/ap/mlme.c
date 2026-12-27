/* SPDX-License-Identifier: BSD-3-Clause
 * Search, authenticate, associate, and what arrives from joined devices. */
#include "ap_priv.h"
#include "common/ieee802_11_defs.h"
#include "../include/radio.h"
#include "beacon.h"

#define HDR 24

static const u8 llc_eapol[8] = { 0xaa, 0xaa, 0x03, 0, 0, 0, 0x88, 0x8e };

struct ies {
	const u8 *ssid;
	size_t ssid_len;
	const u8 *rsn;		/* the whole element */
};

/* 0 if any element runs past the end. */
static int parse_ies(const u8 *p, size_t len, struct ies *o)
{
	os_memset(o, 0, sizeof(*o));
	while (len) {
		if (len < 2 || len - 2 < p[1])
			return 0;
		if (p[0] == WLAN_EID_SSID && !o->ssid) {
			o->ssid = p + 2;
			o->ssid_len = p[1];
		} else if (p[0] == WLAN_EID_RSN) {
			o->rsn = p;
		}
		len -= 2u + p[1];
		p += 2 + p[1];
	}
	return 1;
}

struct wpabuf *mlme_wps_ie(const u8 *ies, size_t len)
{
	struct wpabuf *out = NULL;

	for (; len >= 2; len -= 2u + ies[1], ies += 2 + ies[1]) {
		if (ies[0] != WLAN_EID_VENDOR_SPECIFIC || ies[1] < 4 || WPA_GET_BE32(ies + 2) != WPS_DEV_OUI_WFA)
			continue;
		if (!out && !(out = wpabuf_alloc(len)))
			return NULL;
		wpabuf_put_data(out, ies + 6, ies[1] - 4u);
	}
	return out;
}

struct sta *mlme_find(struct ap *ap, const u8 *addr)
{
	for (int i = 0; i < MAX_STA; i++)
		if (ap->sta[i].used && !os_memcmp(ap->sta[i].addr, addr, 6))
			return &ap->sta[i];
	return NULL;
}

/* A free place, else the one of the device silent longest that is neither in
 * WPS nor joined. */
static struct sta *add_sta(struct ap *ap, const u8 *addr)
{
	struct sta *s = NULL;

	for (int i = 0; i < MAX_STA; i++) {
		struct sta *t = &ap->sta[i];

		if (!t->used) {
			s = t;
			break;
		}
		if (!t->sm && !t->authorized && (!s || os_reltime_before(&t->seen, &s->seen)))
			s = t;
	}
	if (!s)
		return NULL;
	if (s->used)
		mlme_drop(s, 0);
	s->used = 1;
	s->ap = ap;
	s->last_seq = -1;
	os_memcpy(s->addr, addr, 6);
	os_get_reltime(&s->seen);
	return s;
}

void mlme_tx(struct ap *ap, u8 *f, size_t len, u32 cookie)
{
	WPA_PUT_LE16(f + 22, (u16)(ap->seq++ << 4));
	radio_tx(f, len, cookie);
}

/* Fills in the header's addresses and number, then sends. */
static void tx_frame(struct ap *ap, u8 *f, size_t len, const u8 *da, u32 *cookie)
{
	os_memcpy(f + 4, da, 6);
	os_memcpy(f + 10, ap->bssid, 6);
	os_memcpy(f + 16, ap->bssid, 6);
	*cookie = ++ap->cookie;
	mlme_tx(ap, f, len, *cookie);
}

static void send_mgmt(struct ap *ap, u8 type, const u8 *da, const u8 *body, size_t len, u32 *cookie)
{
	u8 f[256] = { type };
	u32 unused;

	if (len > sizeof(f) - HDR)
		return;
	os_memcpy(f + HDR, body, len);
	tx_frame(ap, f, HDR + len, da, cookie ? cookie : &unused);
}

static void send_deauth(struct ap *ap, const u8 *da, u16 reason)
{
	u8 b[2];

	WPA_PUT_LE16(b, reason);
	send_mgmt(ap, 0xc0, da, b, 2, NULL);
}

void mlme_send_eapol(struct sta *sta, u8 type, const u8 *data, size_t len)
{
	u8 f[2304] = { 0x08, FC1_FROMDS };
	u32 cookie;

	if (!sta->used || len > sizeof(f) - HDR - 12)
		return;
	os_memcpy(f + HDR, llc_eapol, 8);
	f[HDR + 8] = 2;			/* EAPOL version */
	f[HDR + 9] = type;
	WPA_PUT_BE16(f + HDR + 10, (u16)len);
	if (len)
		os_memcpy(f + HDR + 12, data, len);
	tx_frame(sta->ap, f, HDR + 12 + len, sta->addr, &cookie);
}

void mlme_drop(struct sta *sta, u16 reason)
{
	if (!sta->used)
		return;
	reg_sta_stop(sta);
	wpa_sta_stop(sta);
	if (reason)
		send_deauth(sta->ap, sta->addr, reason);
	wpabuf_free(sta->wps_ie);
	os_memset(sta, 0, sizeof(*sta));
}

static void rx_probe_req(struct ap *ap, const u8 *f, size_t len)
{
	u8 buf[BEACON_BUF];
	struct wpabuf *wps;
	struct ies e;
	size_t n;
	u32 cookie;

	if (!parse_ies(f + HDR, len - HDR, &e) || !probe_req_matches(f, len, ap->cfg->ssid))
		return;
	n = beacon_build(buf, f + 10, ap->bssid, ap->cfg->ssid, ap->cfg->channel, 0,
			 wpabuf_head(ap->probe_ie), wpabuf_len(ap->probe_ie));
	if (n)
		tx_frame(ap, buf, n, f + 10, &cookie);
	wps = mlme_wps_ie(f + HDR, len - HDR);
	if (wps && wpabuf_len(wps))
		reg_probe_req(ap, f + 10, wps);
	wpabuf_free(wps);
}

static void rx_auth(struct ap *ap, const u8 *f, size_t len)
{
	u8 r[6];
	int open;
	struct sta *s;

	if (len < HDR + 6 || WPA_GET_LE16(f + HDR + 2) != 1)
		return;
	open = WPA_GET_LE16(f + HDR) == WLAN_AUTH_OPEN;
	s = mlme_find(ap, f + 10);
	if (open && s)
		mlme_drop(s, 0);	/* it starts afresh */
	if (open && !add_sta(ap, f + 10))
		return;
	os_memcpy(r, f + HDR, 2);
	WPA_PUT_LE16(r + 2, 2);
	WPA_PUT_LE16(r + 4, open ? WLAN_STATUS_SUCCESS : WLAN_STATUS_NOT_SUPPORTED_AUTH_ALG);
	send_mgmt(ap, 0xb0, f + 10, r, 6, NULL);
}

static void rx_assoc(struct ap *ap, struct sta *s, const u8 *f, size_t len, int again)
{
	static const u8 rates[] = { 1, 8, 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24, 50, 4, 0x30, 0x48, 0x60, 0x6c };
	size_t fixed = again ? 10 : 4, n = 6, ssid_len = os_strlen(ap->cfg->ssid);
	struct wpabuf *wps, *ie;
	u8 r[200];
	struct ies e;
	u16 status;

	if (len < HDR + fixed)
		return;
	f += HDR + fixed;
	len -= HDR + fixed;
	if (!parse_ies(f, len, &e) || !e.ssid || e.ssid_len != ssid_len || os_memcmp(e.ssid, ap->cfg->ssid, ssid_len))
		return;
	wps = mlme_wps_ie(f, len);
	reg_sta_stop(s);
	wpa_sta_stop(s);
	/* Some devices start WPS without saying so here; none sends RSN then. */
	if (e.rsn && ap->wpa)
		status = wpa_sta_check(s, e.rsn, 2u + e.rsn[1]);
	else
		status = wps || !e.rsn ? WLAN_STATUS_SUCCESS : WLAN_STATUS_UNSPECIFIED_FAILURE;
	wpabuf_free(s->wps_ie);
	s->wps_ie = wps;
	s->assoc = status == WLAN_STATUS_SUCCESS;
	s->ready = 0;
	WPA_PUT_LE16(r, WLAN_CAPABILITY_ESS | WLAN_CAPABILITY_PRIVACY | WLAN_CAPABILITY_SHORT_SLOT_TIME);
	WPA_PUT_LE16(r + 2, status);
	WPA_PUT_LE16(r + 4, (u16)((s - ap->sta + 1) | 0xc000));
	os_memcpy(r + n, rates, sizeof(rates));
	n += sizeof(rates);
	ie = wps ? wps_build_assoc_resp_ie() : NULL;
	if (ie && wpabuf_len(ie) <= sizeof(r) - n) {
		os_memcpy(r + n, wpabuf_head(ie), wpabuf_len(ie));
		n += wpabuf_len(ie);
	}
	wpabuf_free(ie);
	send_mgmt(ap, again ? 0x30 : 0x10, s->addr, r, n, &s->assoc_cookie);
}

/* The device knows it is associated; before that it would miss our first message. */
static int sta_ready(struct sta *s)
{
	if (!s->assoc)
		return 0;
	if (!s->ready) {
		s->ready = 1;
		if (s->wpa ? wpa_sta_start(s) : reg_sta_start(s)) {
			mlme_drop(s, WLAN_REASON_UNSPECIFIED);
			return 0;
		}
	}
	return s->used;
}

void mlme_tx_status(struct ap *ap, u32 cookie, int acked)
{
	for (int i = 0; i < MAX_STA; i++) {
		struct sta *s = &ap->sta[i];

		if (!s->used)
			continue;
		if (s->wpa && s->key_cookie == cookie)
			wpa_sta_tx_status(s, acked);
		if (acked && s->probe_cookie == cookie) {
			os_get_reltime(&s->seen);
			s->probes = 0;
		}
		if (acked && s->assoc && !s->ready && s->assoc_cookie == cookie) {
			sta_ready(s);
			return;
		}
	}
}

static void rx_data(struct ap *ap, struct sta *s, const u8 *f, size_t len)
{
	size_t h = HDR;

	if ((f[1] & (FC1_TODS | FC1_FROMDS)) != FC1_TODS || (f[1] & FC1_MORE_FRAG) || (f[22] & 0x0f))
		return;
	if (!s || !s->assoc) {
		send_deauth(ap, f + 10, WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA);
		return;
	}
	if (s->wpa)
		data_power(s, !!(f[1] & FC1_POWER_MGMT));
	if (f[0] == 0x88) {
		if (len < HDR + 2 || (f[HDR] & 0x80))	/* several frames in one */
			return;
		h += 2;
	} else if (f[0] != 0x08) {
		return;				/* no data in it */
	}
	if (sta_ready(s))
		data_rx(s, f, len, h);
}

void mlme_rx(struct ap *ap, const u8 *f, size_t len)
{
	int to_us, seq;
	struct sta *s;

	if (len >= 16 && f[0] == 0xa4) {		/* PS-Poll has a short header */
		s = !os_memcmp(f + 4, ap->bssid, 6) ? mlme_find(ap, f + 10) : NULL;
		if (s && s->wpa) {
			os_get_reltime(&s->seen);
			s->probes = 0;
			data_ps_poll(s);
		}
		return;
	}
	if (len < HDR || (f[0] & 3) || (f[10] & 1) || !os_memcmp(f + 10, ap->bssid, 6))
		return;
	to_us = !os_memcmp(f + 4, ap->bssid, 6);
	if (f[0] == 0x40) {
		if (to_us || (is_broadcast_ether_addr(f + 4) && is_broadcast_ether_addr(f + 16)))
			rx_probe_req(ap, f, len);
		return;
	}
	if (!to_us || ((f[0] & 0x0c) == 0 && (os_memcmp(f + 16, ap->bssid, 6) || (f[1] & FC1_PROTECTED))))
		return;
	s = mlme_find(ap, f + 10);
	if (ap->finished && !(s && s->ready))
		return;				/* nobody new */
	seq = WPA_GET_LE16(f + 22);
	if (s) {
		if ((f[1] & FC1_RETRY) && s->last_seq == seq)
			return;
		s->last_seq = seq;
		os_get_reltime(&s->seen);
		s->probes = 0;
	}
	switch (f[0]) {
	case 0xb0:
		rx_auth(ap, f, len);
		if ((s = mlme_find(ap, f + 10)))
			s->last_seq = seq;
		break;
	case 0x00:
	case 0x20:
		if (s)
			rx_assoc(ap, s, f, len, f[0] == 0x20);
		else
			send_deauth(ap, f + 10, WLAN_REASON_CLASS2_FRAME_FROM_NONAUTH_STA);
		break;
	case 0xa0:
	case 0xc0:
		if (s) {
			os_snprintf(s->why, sizeof(s->why), "it said goodbye (802.11 reason %u)",
				    len >= HDR + 2 ? WPA_GET_LE16(f + HDR) : 0);
			mlme_drop(s, 0);
		}
		break;
	default:
		if ((f[0] & 0x0c) == 0x08)
			rx_data(ap, s, f, len);
	}
}
