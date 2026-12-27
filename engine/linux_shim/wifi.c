/* SPDX-License-Identifier: BSD-3-Clause
 * Calls the driver makes into the 802.11 stack. There is at most
 * one interface, the access point. Stations are not registered with the driver,
 * so station lookups find nothing. */
#include "wifi.h"

int cfg80211_get_ies_channel_number(const u8 *ie, size_t len, enum nl80211_band band)
{
	(void)band;
	while (len >= 2 && len - 2 >= ie[1]) {
		if (ie[0] == 3 && ie[1] == 1)
			return ie[2];
		len -= 2u + ie[1];
		ie += 2 + ie[1];
	}
	return -1;
}

u32 cfg80211_calculate_bitrate(struct rate_info *r) { return r->legacy; }
struct ieee80211_sta *ieee80211_find_sta(struct ieee80211_vif *v, const u8 *a) { (void)v; (void)a; return NULL; }
struct ieee80211_sta *ieee80211_find_sta_by_ifaddr(struct ieee80211_hw *h, const u8 *a, const u8 *l) { (void)h; (void)a; (void)l; return NULL; }
void ieee80211_iterate_active_interfaces_atomic(struct ieee80211_hw *h, u32 f, void (*it)(void *, u8 *, struct ieee80211_vif *), void *d) { (void)f; if (h->shim_vif) it(d, h->shim_vif->addr, h->shim_vif); }
void ieee80211_iterate_active_interfaces(struct ieee80211_hw *h, u32 f, void (*it)(void *, u8 *, struct ieee80211_vif *), void *d) { (void)f; if (h->shim_vif) it(d, h->shim_vif->addr, h->shim_vif); }
void ieee80211_iterate_stations_atomic(struct ieee80211_hw *h, void (*it)(void *, struct ieee80211_sta *), void *d) { (void)h; (void)it; (void)d; }
void ieee80211_iter_keys(struct ieee80211_hw *h, struct ieee80211_vif *v,
	void (*it)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_sta *, struct ieee80211_key_conf *, void *), void *d) { (void)h; (void)v; (void)it; (void)d; }
void ieee80211_tx_status_irqsafe(struct ieee80211_hw *h, struct sk_buff *s) { (void)h; kfree_skb(s); }
void ieee80211_free_txskb(struct ieee80211_hw *h, struct sk_buff *s) { (void)h; kfree_skb(s); }
struct sk_buff *ieee80211_tx_dequeue(struct ieee80211_hw *h, struct ieee80211_txq *q) { (void)h; (void)q; return NULL; }
void ieee80211_txq_get_depth(struct ieee80211_txq *q, unsigned long *f, unsigned long *b) { (void)q; if (f) *f = 0; if (b) *b = 0; }

/* The chip keeps the TIM element current, so the driver needs its offset. */
struct sk_buff *ieee80211_beacon_get_tim(struct ieee80211_hw *h, struct ieee80211_vif *v, u16 *o, u16 *l, unsigned k)
{
	struct sk_buff *s;

	(void)v; (void)k;
	if (!h->shim_beacon || !(s = alloc_skb(h->shim_beacon_len, 0)))
		return NULL;
	skb_put_data(s, h->shim_beacon, h->shim_beacon_len);
	for (u32 p = 36; p + 2 <= s->len && p + 2 + s->data[p + 1] <= s->len; p += 2u + s->data[p + 1]) {
		if (s->data[p] != 5)
			continue;
		if (o)
			*o = (u16)p;
		if (l)
			*l = (u16)(2 + s->data[p + 1]);
		break;
	}
	return s;
}

struct sk_buff *ieee80211_probereq_get(struct ieee80211_hw *h, const u8 *a, const u8 *s, size_t l, size_t r) { (void)h; (void)a; (void)s; (void)l; (void)r; return NULL; }
struct sk_buff *ieee80211_proberesp_get(struct ieee80211_hw *h, struct ieee80211_vif *v) { (void)h; (void)v; return NULL; }
struct sk_buff *ieee80211_pspoll_get(struct ieee80211_hw *h, struct ieee80211_vif *v) { (void)h; (void)v; return NULL; }
struct sk_buff *ieee80211_nullfunc_get(struct ieee80211_hw *h, struct ieee80211_vif *v, int l, bool q) { (void)h; (void)v; (void)l; (void)q; return NULL; }
void ieee80211_restart_hw(struct ieee80211_hw *h) { (void)h; shim_log(0, "driver asked for a restart\n"); }
