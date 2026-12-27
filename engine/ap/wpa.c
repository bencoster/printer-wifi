/* SPDX-License-Identifier: BSD-3-Clause
 * Joins hostapd's WPA2 authenticator to our stations: password only, AES only.
 * Follows hostapd's src/ap/wpa_auth_glue.c. */
#include "ap_priv.h"
#include "common/defs.h"
#include "common/ieee802_11_defs.h"
#include "ap/wpa_auth.h"
#include "ap/wpa_auth_i.h"
#include "ap/wpa_auth_ie.h"
#include "crypto/sha1.h"
#include "beacon.h"

#define REKEY_SEC 86400

/* hostapd's key cache refers to this; there are no VLANs and no cached keys. */
struct hostapd_data;
struct sta_info;
struct vlan_description;
int ap_sta_set_vlan(struct hostapd_data *h, struct sta_info *s, struct vlan_description *v);
int ap_sta_set_vlan(struct hostapd_data *h, struct sta_info *s, struct vlan_description *v)
{
	(void)h; (void)s; (void)v;
	return -1;
}

static void on_log(void *ctx, const u8 *addr, logger_level level, const char *txt)
{
	(void)ctx; (void)addr; (void)level;
	wpa_printf(MSG_DEBUG, "WPA: %s", txt);
}

static void drop_later(void *ctx, void *unused)
{
	struct sta *s = ctx;

	(void)unused;
	os_snprintf(s->why, sizeof(s->why), "the handshake failed (802.11 reason %u)", s->drop_reason);
	mlme_drop(s, s->drop_reason);
}

/* Comes from inside the station's state machine, so it is dropped afterwards. */
static void on_disconnect(void *ctx, const u8 *addr, u16 reason)
{
	struct sta *s = mlme_find(ctx, addr);

	if (!s)
		return;
	s->drop_reason = reason ? reason : WLAN_REASON_UNSPECIFIED;
	eloop_cancel_timeout(drop_later, s, NULL);
	eloop_register_timeout(0, 0, drop_later, s, NULL);
}

static void on_psk_failure(void *ctx, const u8 *addr)
{
	char who[18];

	os_snprintf(who, sizeof(who), MACSTR, MAC2STR(addr));
	ap_event(ctx, WPS_AP_WRONG_PASSWORD, who);
}

static void on_set_eapol(void *ctx, const u8 *addr, wpa_eapol_variable var, int value)
{
	struct sta *s = mlme_find(ctx, addr);
	char who[DEVICE_LEN];

	if (!s || var != WPA_EAPOL_authorized || s->authorized == !!value)
		return;
	s->authorized = !!value;
	os_snprintf(who, sizeof(who), MACSTR "%s%s", MAC2STR(addr), !value && s->why[0] ? " " : "", value ? "" : s->why);
	ap_event(ctx, value ? WPS_AP_JOINED : WPS_AP_LEFT, who);
}

static int on_get_eapol(void *ctx, const u8 *addr, wpa_eapol_variable var)
{
	(void)ctx; (void)addr; (void)var;
	return -1;
}

static const u8 *on_get_psk(void *ctx, const u8 *addr, const u8 *p2p, const u8 *prev, size_t *len, int *vlan)
{
	struct ap *ap = ctx;

	(void)addr; (void)p2p;
	if (len)
		*len = PMK_LEN;
	if (vlan)
		*vlan = 0;
	return prev ? NULL : ap->pmk;
}

/* The group key is made and handed out, but never used: see data.c. */
static int on_set_key(void *ctx, int vlan, enum wpa_alg alg, const u8 *addr, int idx, u8 *key, size_t len,
		      enum key_flag flag)
{
	struct sta *s;

	(void)vlan; (void)idx; (void)flag;
	if (!addr || is_broadcast_ether_addr(addr) || !(s = mlme_find(ctx, addr)))
		return 0;
	if (alg == WPA_ALG_CCMP && key && len == sizeof(s->tk)) {
		data_set_key(s, key);
		return 0;
	}
	if (alg != WPA_ALG_NONE)
		return -1;
	data_set_key(s, NULL);
	return 0;
}

static int on_get_seqnum(void *ctx, const u8 *addr, int idx, u8 *seq)
{
	(void)ctx; (void)addr; (void)idx;
	os_memset(seq, 0, WPA_KEY_RSC_LEN);
	return 0;
}

static int on_send_eapol(void *ctx, const u8 *addr, const u8 *data, size_t len, int encrypt)
{
	struct ap *ap = ctx;
	struct sta *s = mlme_find(ap, addr);

	if (!s)
		return -1;
	s->key_cookie = data_send(s, ap->bssid, ETH_P_EAPOL, data, len, encrypt);
	return 0;
}

static int on_each_sta(void *ctx, int (*cb)(struct wpa_state_machine *sm, void *ctx), void *cb_ctx)
{
	struct ap *ap = ctx;

	for (int i = 0; i < MAX_STA; i++)
		if (ap->sta[i].used && ap->sta[i].wpa && cb(ap->sta[i].wpa, cb_ctx))
			return 1;
	return 0;
}

static int on_each_auth(void *ctx, int (*cb)(struct wpa_authenticator *a, void *ctx), void *cb_ctx)
{
	struct ap *ap = ctx;

	return ap->wpa ? cb(ap->wpa, cb_ctx) : 0;
}

/* The handshake repeats the RSN element, and devices compare it with the beacon's. */
static int same_rsn_as_beacon(struct ap *ap)
{
	u8 buf[BEACON_BUF];
	size_t len, n = beacon_build(buf, NULL, ap->bssid, ap->cfg->ssid, ap->cfg->channel, 0, NULL, 0);
	const u8 *ie = wpa_auth_get_wpa_ie(ap->wpa, &len);

	for (size_t p = 36; ie && p + 2 <= n; p += 2u + buf[p + 1])
		if (buf[p] == WLAN_EID_RSN)
			return len == 2u + buf[p + 1] && !os_memcmp(ie, buf + p, len);
	return 0;
}

int wpa_start(struct ap *ap)
{
	static const struct wpa_auth_callbacks cb = {
		.logger = on_log,
		.disconnect = on_disconnect,
		.psk_failure_report = on_psk_failure,
		.set_eapol = on_set_eapol,
		.get_eapol = on_get_eapol,
		.get_psk = on_get_psk,
		.set_key = on_set_key,
		.get_seqnum = on_get_seqnum,
		.send_eapol = on_send_eapol,
		.for_each_sta = on_each_sta,
		.for_each_auth = on_each_auth,
	};
	const struct wps_ap_config *cfg = ap->cfg;
	struct wpa_auth_config c;

	os_memset(&c, 0, sizeof(c));
	c.msg_ctx = ap;
	c.wpa = WPA_PROTO_RSN;
	c.wpa_key_mgmt = WPA_KEY_MGMT_PSK;
	c.wpa_pairwise = c.rsn_pairwise = c.wpa_group = WPA_CIPHER_CCMP;
	c.wpa_group_rekey = REKEY_SEC;
	c.wpa_group_update_count = c.wpa_pairwise_update_count = 4;
	c.eapol_version = 2;
	c.disable_pmksa_caching = 1;
	c.tx_status = 1;
	c.ssid_len = os_strlen(cfg->ssid);
	os_memcpy(c.ssid, cfg->ssid, c.ssid_len);
	if (pbkdf2_sha1(cfg->passphrase, c.ssid, c.ssid_len, 4096, ap->pmk, PMK_LEN))
		return -1;
	ap->wpa = wpa_init(ap->bssid, &c, &cb, ap);
	return ap->wpa && !wpa_init_keys(ap->wpa) && same_rsn_as_beacon(ap) ? 0 : -1;
}

void wpa_stop(struct ap *ap)
{
	if (ap->wpa)
		wpa_deinit(ap->wpa);
	ap->wpa = NULL;
	forced_memzero(ap->pmk, sizeof(ap->pmk));
}

/* rsn: the whole element of the device's association request. Returns the status
 * code for the answer. */
u16 wpa_sta_check(struct sta *s, const u8 *rsn, size_t len)
{
	wpa_sta_stop(s);
	s->wpa = wpa_auth_sta_init(s->ap->wpa, s->addr, NULL);
	if (!s->wpa)
		return WLAN_STATUS_UNSPECIFIED_FAILURE;
	switch (wpa_validate_wpa_ie(s->ap->wpa, s->wpa, 2407 + 5 * s->ap->cfg->channel, rsn, len, NULL, 0, NULL, 0,
				    NULL, 0, NULL, false, NULL)) {
	case WPA_IE_OK:
		return WLAN_STATUS_SUCCESS;
	case WPA_INVALID_GROUP:
		return WLAN_STATUS_INVALID_GROUP_CIPHER;
	case WPA_INVALID_PAIRWISE:
		return WLAN_STATUS_INVALID_PAIRWISE_CIPHER;
	case WPA_INVALID_AKMP:
		return WLAN_STATUS_INVALID_AKMP;
	default:
		return WLAN_STATUS_INVALID_ELEMENT;
	}
}

int wpa_sta_start(struct sta *s)
{
	return wpa_auth_sm_event(s->wpa, WPA_ASSOC) || wpa_auth_sta_associated(s->ap->wpa, s->wpa) ? -1 : 0;
}

void wpa_sta_stop(struct sta *s)
{
	eloop_cancel_timeout(drop_later, s, NULL);
	if (s->authorized)
		on_set_eapol(s->ap, s->addr, WPA_EAPOL_authorized, 0);
	if (s->wpa)
		wpa_auth_sta_deinit(s->wpa);
	s->wpa = NULL;
	data_stop(s);
}

void wpa_sta_rx(struct sta *s, const u8 *p, size_t len)
{
	u8 buf[1024];

	if (len > sizeof(buf))
		return;
	os_memcpy(buf, p, len);		/* it decrypts in place */
	wpa_receive(s->ap->wpa, s->wpa, buf, len);
}

void wpa_sta_tx_status(struct sta *s, int acked)
{
	wpa_auth_eapol_key_tx_status(s->ap->wpa, s->wpa, acked);
}
