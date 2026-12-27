/* SPDX-License-Identifier: BSD-3-Clause
 * Data of joined devices: encryption, sleeping devices, and passing packets
 * between them and our own address.
 *
 * Nothing is ever sent to the group: each device gets its own copy, encrypted
 * with its own key. That is acknowledged, unlike group frames, reaches sleeping
 * devices the same way as other data, and needs no timing by the chip. */
#include "ap_priv.h"
#include "common/ieee802_11_defs.h"
#include "../include/radio.h"
#include "../net/mdns.h"

#define HDR 24
#define SLEEP_QUEUE 64
#ifndef IDLE_SEC		/* the test uses shorter times */
#define IDLE_SEC 60		/* then ask whether it is still there */
#define PROBE_SEC 15
#endif
#define PROBES 4
#define ASK_SEC 10		/* whether it is a printer */
#define STATUS_SEC 15		/* a Canon's state and ink */

u8 *ccmp_decrypt(const u8 *tk, const struct ieee80211_hdr *hdr, const u8 *a1, const u8 *a2, const u8 *a3,
		 const u8 *data, size_t data_len, size_t *decrypted_len);
u8 *ccmp_encrypt(const u8 *tk, u8 *frame, size_t len, size_t hdrlen, const u8 *qos, const u8 *a1, const u8 *a2,
		 const u8 *a3, const u8 *pn, int keyid, size_t *encrypted_len);

struct held {
	struct held *next;
	u32 cookie;
	size_t len;
	u8 frame[];
};

static const u8 snap[6] = { 0xaa, 0xaa, 0x03, 0, 0, 0 };

/* The beacon tells sleeping devices whether we hold something for them. */
static void update_tim(struct ap *ap)
{
	u16 tim = 0;

	for (int i = 0; i < MAX_STA; i++)
		if (ap->sta[i].used && ap->sta[i].held)
			tim |= (u16)(2u << i);
	if (tim == ap->tim)
		return;
	ap->tim = tim;
	if (!ap->finished && ap_update_beacon(ap))
		ap_finish(ap, WPS_AP_RADIO, 0);
}

static void send_held(struct sta *s, int more)
{
	struct held *h = s->held;

	s->held = h->next;
	s->n_held--;
	if (more && s->held)
		h->frame[1] |= FC1_MORE_DATA;
	mlme_tx(s->ap, h->frame, h->len, h->cookie);
	bin_clear_free(h, sizeof(*h) + h->len);
}

static void transmit(struct sta *s, const u8 *f, size_t len, u32 cookie)
{
	struct held *h, **q = &s->held;
	u8 copy[2400];

	if (len > sizeof(copy))
		return;
	if (!s->sleeping) {
		os_memcpy(copy, f, len);	/* its number is filled in */
		mlme_tx(s->ap, copy, len, cookie);
		return;
	}
	if (!(h = os_malloc(sizeof(*h) + len)))
		return;
	h->next = NULL;
	h->cookie = cookie;
	h->len = len;
	os_memcpy(h->frame, f, len);
	if (s->n_held == SLEEP_QUEUE) {		/* the oldest is the least useful */
		struct held *old = s->held;

		s->held = old->next;
		s->n_held--;
		os_free(old);
	}
	while (*q)
		q = &(*q)->next;
	*q = h;
	s->n_held++;
	update_tim(s->ap);
}

static void header(struct sta *s, u8 *f, u8 fc, const u8 *from)
{
	os_memset(f, 0, HDR);
	f[0] = fc;
	f[1] = FC1_FROMDS;
	os_memcpy(f + 4, s->addr, 6);
	os_memcpy(f + 10, s->ap->bssid, 6);
	os_memcpy(f + 16, from, 6);
}

u32 data_send(struct sta *s, const u8 *from, u16 type, const u8 *p, size_t len, int encrypt)
{
	u8 f[HDR + 8 + 1500 + 64], pn[6], *enc;
	u32 cookie = ++s->ap->cookie;
	size_t n;

	if (len > sizeof(f) - HDR - 8)
		return cookie;
	header(s, f, 0x08, from);
	os_memcpy(f + HDR, snap, 6);
	WPA_PUT_BE16(f + HDR + 6, type);
	os_memcpy(f + HDR + 8, p, len);
	len += HDR + 8;
	if (!encrypt || !s->has_tk) {
		if (type == ETH_P_EAPOL)	/* nothing else goes out in the clear */
			transmit(s, f, len, cookie);
		return cookie;
	}
	s->tx_pn++;
	for (int i = 0; i < 6; i++)
		pn[i] = (u8)(s->tx_pn >> (40 - 8 * i));
	enc = ccmp_encrypt(s->tk, f, len, HDR, NULL, NULL, NULL, NULL, pn, 0, &n);
	if (enc)
		transmit(s, enc, n, cookie);
	os_free(enc);
	return cookie;
}

void data_set_key(struct sta *s, const u8 *tk)
{
	/* Installing the same key again must not start the counters afresh. */
	if (tk && s->has_tk && !os_memcmp_const(tk, s->tk, sizeof(s->tk)))
		return;
	s->has_tk = tk != NULL;
	s->tx_pn = 0;
	os_memset(s->rx_pn, 0, sizeof(s->rx_pn));
	if (tk)
		os_memcpy(s->tk, tk, sizeof(s->tk));
	else
		forced_memzero(s->tk, sizeof(s->tk));
}

void data_stop(struct sta *s)
{
	data_set_key(s, NULL);
	while (s->held) {
		struct held *h = s->held;

		s->held = h->next;
		bin_clear_free(h, sizeof(*h) + h->len);
	}
	s->n_held = s->sleeping = s->probes = s->printer = s->canon = 0;
	s->status[0] = '\0';
	s->probe_cookie = 0;
	update_tim(s->ap);
}

void data_power(struct sta *s, int sleeping)
{
	if (sleeping == s->sleeping)
		return;
	s->sleeping = sleeping;
	while (!sleeping && s->held)
		send_held(s, 0);
	update_tim(s->ap);
}

static void send_null(struct sta *s)
{
	u8 f[HDR];

	header(s, f, 0x48, s->ap->bssid);
	s->probe_cookie = ++s->ap->cookie;
	transmit(s, f, sizeof(f), s->probe_cookie);
}

/* A sleeping device asks for one frame. */
void data_ps_poll(struct sta *s)
{
	if (!s->sleeping)
		return;
	if (s->held) {
		send_held(s, 1);
	} else {			/* it waits for an answer */
		s->sleeping = 0;
		send_null(s);
		s->sleeping = 1;
	}
	update_tim(s->ap);
}

static void ask_if_printer(struct ap *ap)
{
	u8 p[128];
	size_t n = mdns_ask(ap->net.ip, p);

	for (int i = 0; i < MAX_STA; i++)
		if (ap->sta[i].used && ap->sta[i].authorized && !ap->sta[i].printer)
			data_send(&ap->sta[i], ap->bssid, ETH_P_IP, p, n, 1);
}

static void ask_status(struct sta *s)
{
	u8 p[CANON_ASK];

	data_send(s, s->ap->bssid, ETH_P_IP, p, canon_ask(s->ap->net.ip, s->ip, p), 1);
}

/* Says so only when something has changed. */
static void read_status(struct sta *s, const u8 *p, size_t len)
{
	char now[CANON_STATUS], who[CANON_STATUS + 20];

	if (!canon_status(p, len, now) || !os_strcmp(now, s->status))
		return;
	os_strlcpy(s->status, now, sizeof(s->status));
	os_snprintf(who, sizeof(who), MACSTR " %s", MAC2STR(s->addr), now);
	ap_event(s->ap, WPS_AP_STATUS, who);
}

/* Once a second: a device that left without a word is let go. */
void data_tick(struct ap *ap)
{
	struct os_reltime now;

	if (++ap->ticks % ASK_SEC == 0)
		ask_if_printer(ap);
	for (int i = 0; ap->ticks % STATUS_SEC == 0 && i < MAX_STA; i++)
		if (ap->sta[i].used && ap->sta[i].authorized && ap->sta[i].canon)
			ask_status(&ap->sta[i]);
	os_get_reltime(&now);
	for (int i = 0; i < MAX_STA; i++) {
		struct sta *s = &ap->sta[i];

		if (!s->used || (s->sm && !ap_closed(ap)) || !os_reltime_expired(&now, &s->seen, IDLE_SEC + PROBE_SEC * (int)s->probes))
			continue;
		if (!s->authorized || s->probes == PROBES) {
			os_snprintf(s->why, sizeof(s->why), "no answer, %s, %d packets waiting",
				    s->sleeping ? "last seen asleep" : "last seen awake", s->n_held);
			mlme_drop(s, WLAN_REASON_DISASSOC_DUE_TO_INACTIVITY);
			continue;
		}
		s->probes++;
		send_null(s);
	}
}

static void deliver(struct sta *s, const u8 *to, u16 type, const u8 *p, size_t len)
{
	struct ap *ap = s->ap;
	int everyone = to[0] & 1;
	char name[MDNS_NAME];

	if (type == ETH_P_IP && !s->printer && mdns_is_printer(p, len, name)) {
		char who[DEVICE_LEN];

		s->printer = 1;
		os_snprintf(who, sizeof(who), MACSTR " %u.%u.%u.%u %s", MAC2STR(s->addr), p[12], p[13], p[14], p[15], name);
		ap_event(ap, WPS_AP_PRINTER, who);
		s->canon = strstr(name, "Canon") != NULL;
		os_memcpy(s->ip, p + 12, 4);
		if (s->canon)
			ask_status(s);
	}
	if (type == ETH_P_IP && s->canon && !os_memcmp(to, ap->bssid, 6))
		read_status(s, p, len);
	if (everyone || !os_memcmp(to, ap->bssid, 6)) {
		u8 reply[NET_REPLY_MAX];
		const struct net_lease *given;
		size_t n = net_input(&ap->net, s->addr, type, p, len, reply, &given);

		if (n)
			data_send(s, ap->bssid, type, reply, n, 1);
		if (given) {
			char who[DEVICE_LEN];
			u8 ip[4];

			net_lease_ip(&ap->net, given, ip);
			os_snprintf(who, sizeof(who), MACSTR " %u.%u.%u.%u %s", MAC2STR(s->addr), ip[0], ip[1], ip[2], ip[3],
				    given->name);
			ap_event(ap, WPS_AP_ADDRESS, who);
		}
		if (!everyone || net_is_dhcp_request(type, p, len))
			return;
	}
	for (int i = 0; i < MAX_STA; i++) {
		struct sta *t = &ap->sta[i];

		if (t != s && t->used && t->authorized && (everyone || !os_memcmp(to, t->addr, 6)))
			data_send(t, s->addr, type, p, len, 1);
	}
}

/* f is a data frame from s to us, h its header's length, checked by the caller. */
void data_rx(struct sta *s, const u8 *f, size_t len, size_t h)
{
	const u8 *p = f + h;
	u8 to[6], *plain = NULL;
	size_t n = len - h;
	int encrypted = f[1] & FC1_PROTECTED;
	u16 type;

	if (encrypted) {
		int tid = h > HDR ? 1 + (f[HDR] & 15) : 0;
		u64 pn;

		if (!s->has_tk || n < 16 || !(p[3] & 0x20) || p[3] >> 6)
			return;
		pn = (u64)p[7] << 40 | (u64)p[6] << 32 | (u64)p[5] << 24 | (u64)p[4] << 16 | (u64)p[1] << 8 | p[0];
		if (pn <= s->rx_pn[tid])
			return;			/* heard before */
		plain = ccmp_decrypt(s->tk, (const struct ieee80211_hdr *)f, NULL, NULL, NULL, p, n, &n);
		if (!plain)
			return;
		s->rx_pn[tid] = pn;
		p = plain;
	}
	if (n >= 8 && !os_memcmp(p, snap, 6)) {
		type = WPA_GET_BE16(p + 6);
		os_memcpy(to, f + 16, 6);
		if (type == ETH_P_EAPOL) {
			if (s->wpa)
				wpa_sta_rx(s, p + 8, n - 8);
			else if (s->sm)
				reg_eapol_rx(s, p + 8, n - 8);
		} else if (encrypted && s->authorized) {
			deliver(s, to, type, p + 8, n - 8);
		}
	}
	os_free(plain);
}
