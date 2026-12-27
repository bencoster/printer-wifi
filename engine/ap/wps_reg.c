/* SPDX-License-Identifier: BSD-3-Clause
 * Joins hostapd's WPS registrar and EAP server to our stations. Follows
 * hostapd's src/ap/wps_hostapd.c and ieee802_1x.c, push button only. */
#include <ctype.h>
#include "ap_priv.h"
#include "common/eapol_common.h"
#include "common/ieee802_11_defs.h"
#include "eap_common/eap_defs.h"
#include "eap_common/eap_wsc_common.h"
#include "eap_server/eap_methods.h"
#include "utils/uuid.h"
#include "wps/wps_defs.h"
#include "wps/wps_attr_parse.h"

#define DISCONNECT_MS 100

static void append(char *out, const char *what, const u8 *v, size_t n)
{
	size_t at = os_strlen(out);

	if (!v || !n)
		return;
	if (at && at < DEVICE_LEN - 1)
		out[at++] = ' ';
	if (*what && at < DEVICE_LEN - 1)
		out[at++] = *what;
	for (size_t i = 0; i < n && v[i] && at < DEVICE_LEN - 2; i++)
		out[at++] = v[i] >= 32 && v[i] < 127 ? (char)v[i] : '?';
	if (*what)
		out[at++] = ')';
	out[at] = '\0';
}

/* The type of the WPS message in an EAP packet; 0 if it holds none, -1 if it is
 * in pieces or damaged. attr points into eap. */
static int message_type(const u8 *eap, size_t len, u8 code, struct wps_parse_attr *attr)
{
	static const u8 wsc[8] = { EAP_TYPE_EXPANDED, 0x00, 0x37, 0x2a, 0, 0, 0, EAP_VENDOR_TYPE_WSC };
	struct wpabuf msg;
	size_t at = 14;

	if (len < at || eap[0] != code || os_memcmp(eap + 4, wsc, 8) || eap[12] != WSC_MSG)
		return 0;
	if (eap[13] & WSC_FLAGS_LF)
		at += 2;
	if (len < at || (eap[13] & WSC_FLAGS_MF))
		return -1;
	wpabuf_set(&msg, eap + at, len - at);
	return wps_parse_msg(&msg, attr) < 0 || !attr->msg_type ? -1 : *attr->msg_type;
}

/* Looks at the messages before the registrar does. M1 says, unencrypted, what
 * the device is. Returns 0 to turn the device away. */
/* Is word a whole word in the maker's name? Capitals do not matter. */
static int made_by(const struct wps_parse_attr *attr, const char *word)
{
	const char *m = (const char *)attr->manufacturer;
	size_t len = m ? attr->manufacturer_len : 0, n = os_strlen(word);

	for (size_t i = 0; i + n <= len; i++)
		if (!os_strncasecmp(m + i, word, n) && (!i || !isalnum((unsigned char)m[i - 1])) &&
		    (i + n == len || !isalnum((unsigned char)m[i + n])))
			return 1;
	return 0;
}

static int check_device(struct sta *s, const u8 *eap, size_t len)
{
	int home = s->ap->cfg->home_ssid != NULL;
	struct wps_parse_attr attr;
	int type = message_type(eap, len, EAP_CODE_RESPONSE, &attr);

	if (!type)
		return 1;
	if (type != WPS_M1)
		return !home || s->approved;	/* M1 must come first, in one piece */
	s->approved = 0;
	if (attr.mac_addr)
		os_memcpy(s->wps_mac, attr.mac_addr, 6);
	if (attr.enrollee_nonce)
		os_memcpy(s->nonce, attr.enrollee_nonce, sizeof(s->nonce));
	s->device[0] = '\0';
	append(s->device, "", attr.manufacturer, attr.manufacturer_len);
	append(s->device, "", attr.model_name, attr.model_name_len);
	append(s->device, "(", attr.dev_name, attr.dev_name_len);
	ap_event(s->ap, WPS_AP_DEVICE, s->device);
	s->approved = !home || made_by(&attr, s->ap->cfg->home_maker);
	return s->approved;
}

/* Every message to a device passes here. M8 holds the details: it goes out only
 * while the window is open, in the exchange whose M1 was accepted, and to one
 * device. That device may ask again if it missed them. */
static int may_send(struct sta *s, const u8 *eap, size_t len)
{
	struct ap *ap = s->ap;
	struct wps_parse_attr attr;
	int type = message_type(eap, len, EAP_CODE_REQUEST, &attr);

	if (type >= 0 && type != WPS_M8)
		return 1;
	if (type < 0 || ap_closed(ap) || (ap->sent && os_memcmp(ap->sent_to, s->addr, 6)))
		return 0;
	if (ap->cfg->home_ssid && (!s->approved || !attr.enrollee_nonce ||
				   os_memcmp(attr.enrollee_nonce, s->nonce, sizeof(s->nonce))))
		return 0;
	ap->sent = 1;
	os_memcpy(ap->sent_to, s->addr, 6);
	os_memcpy(ap->sent_wps_mac, s->wps_mac, 6);
	os_strlcpy(ap->device, s->device, sizeof(ap->device));
	return 1;
}

static void disconnect(void *ctx, void *unused)
{
	(void)unused;
	mlme_drop(ctx, WLAN_REASON_IEEE_802_1X_AUTH_FAILED);
}

void reg_eapol_rx(struct sta *s, const u8 *p, size_t len)
{
	struct eapol_state_machine *sm = s->sm;
	size_t n;

	if (!sm || len < 4 || (n = WPA_GET_BE16(p + 2)) > len - 4)
		return;
	if (p[1] == IEEE802_1X_TYPE_EAPOL_START) {
		sm->flags &= ~EAPOL_SM_WAIT_START;
		sm->eapolStart = true;
	} else if (p[1] == IEEE802_1X_TYPE_EAPOL_LOGOFF) {
		sm->eapolLogoff = true;
	} else if (p[1] == IEEE802_1X_TYPE_EAP_PACKET) {
		const u8 *eap = p + 4;
		size_t eap_len = n < 5 ? 0 : WPA_GET_BE16(eap + 2);

		if (eap_len < 5 || eap_len > n || eap[0] != EAP_CODE_RESPONSE)
			return;
		if (!check_device(s, eap, eap_len)) {
			ap_event(s->ap, WPS_AP_REFUSED, s->device);
			mlme_drop(s, WLAN_REASON_UNSPECIFIED);
			return;
		}
		sm->eap_type_supp = eap[4];
		wpabuf_free(sm->eap_if->eapRespData);
		sm->eap_if->eapRespData = wpabuf_alloc_copy(eap, eap_len);
		sm->eapolEap = sm->eap_if->eapRespData != NULL;
	} else {
		return;
	}
	eapol_auth_step(sm);
}

int reg_sta_start(struct sta *s)
{
	int flags = s->wps_ie && wps_is_20(s->wps_ie) ? 0 : EAPOL_SM_WAIT_START;
	char who[18];

	s->sm = eapol_auth_alloc(s->ap->eapol, s->addr, flags, s->wps_ie, NULL, s, NULL, NULL);
	if (!s->sm)
		return -1;
	os_memcpy(s->wps_mac, s->addr, 6);	/* until its M1 says */
	os_snprintf(who, sizeof(who), MACSTR, MAC2STR(s->addr));
	ap_event(s->ap, WPS_AP_JOINING, who);
	s->sm->eap_if->portEnabled = true;
	eapol_auth_step(s->sm);
	return 0;
}

void reg_sta_stop(struct sta *s)
{
	eloop_cancel_timeout(disconnect, s, NULL);
	eapol_auth_free(s->sm);
	s->sm = NULL;
	s->approved = 0;
	s->device[0] = '\0';
}

void reg_probe_req(struct ap *ap, const u8 *addr, const struct wpabuf *ie)
{
	wps_registrar_probe_req_rx(ap->wps.registrar, addr, ie, 0);
}

/* Calls from the EAPOL state machine */
static void on_send(void *ctx, void *sta, u8 type, const u8 *data, size_t len)
{
	struct sta *s = sta;

	(void)ctx;
	if (type != IEEE802_1X_TYPE_EAP_PACKET || may_send(s, data, len)) {
		mlme_send_eapol(s, type, data, len);
		return;
	}
	ap_event(s->ap, WPS_AP_REFUSED, s->device);
	/* later, because we are inside its state machine */
	eloop_cancel_timeout(disconnect, s, NULL);
	eloop_register_timeout(0, 0, disconnect, s, NULL);
}

/* WPS always ends in an EAP failure, also when it worked. */
static bool on_finished(void *ctx, void *sta, int success, int preauth, bool logoff)
{
	(void)ctx; (void)success; (void)preauth; (void)logoff;
	eloop_cancel_timeout(disconnect, sta, NULL);
	eloop_register_timeout(0, DISCONNECT_MS * 1000, disconnect, sta, NULL);
	return false;
}

/* Only a device asking for details. One that wants to configure us is refused. */
static int on_get_user(void *ctx, const u8 *id, size_t len, int phase2, struct eap_user *user)
{
	(void)ctx; (void)phase2;
	if (len != WSC_ID_ENROLLEE_LEN || os_memcmp(id, WSC_ID_ENROLLEE, len))
		return -1;
	os_memset(user, 0, sizeof(*user));
	user->methods[0].vendor = EAP_VENDOR_WFA;
	user->methods[0].method = EAP_VENDOR_TYPE_WSC;
	return 0;
}

static int on_alive(void *ctx, const u8 *addr) { return mlme_find(ctx, addr) != NULL; }
static void on_authorized(void *ctx, void *sta, int yes) { (void)ctx; (void)sta; (void)yes; }
static void on_abort(void *ctx, void *sta) { (void)ctx; (void)sta; }
static void on_eapol_event(void *ctx, void *sta, enum eapol_event e) { (void)ctx; (void)sta; (void)e; }

/* Calls from the registrar */
static int on_set_ie(void *ctx, struct wpabuf *beacon, struct wpabuf *probe)
{
	struct ap *ap = ctx;

	wpabuf_free(ap->beacon_ie);
	wpabuf_free(ap->probe_ie);
	ap->beacon_ie = beacon;
	ap->probe_ie = probe;
	return ap_update_beacon(ap);
}

static void on_success(void *ctx, const u8 *mac, const u8 *uuid, const u8 *pw, size_t pw_len)
{
	struct ap *ap = ctx;

	(void)uuid; (void)pw; (void)pw_len;
	if (ap->sent && !os_memcmp(ap->sent_wps_mac, mac, 6))
		ap_finish(ap, WPS_AP_DONE, 1000);	/* let the goodbye go out */
}

static void on_event(void *ctx, enum wps_event ev, union wps_event_data *data)
{
	struct ap *ap = ctx;

	(void)data;
	if (ev == WPS_EV_PBC_OVERLAP)
		ap_finish(ap, WPS_AP_OVERLAP, 1000);
	else if (ev == WPS_EV_FAIL || ev == WPS_EV_PWD_AUTH_FAIL)
		ap_event(ap, WPS_AP_ATTEMPT_FAILED, "");
}

static int on_band(void *ctx) { (void)ctx; return WPS_RF_24GHZ; }

int reg_start(struct ap *ap)
{
	static const u8 ap_type[8] = { 0, 6, 0x00, 0x50, 0xf2, 0x04, 0, 1 };
	const struct wps_ap_config *cfg = ap->cfg;
	struct wps_context *w = &ap->wps;
	struct wps_registrar_config rc;
	struct eapol_auth_config ec;
	struct eapol_auth_cb cb;
	const char *ssid = cfg->home_ssid ? cfg->home_ssid : cfg->ssid;
	const char *key = cfg->home_ssid ? cfg->home_passphrase : cfg->passphrase;

	w->ap = 1;
	w->wps_state = WPS_STATE_CONFIGURED;
	uuid_gen_mac_addr(ap->bssid, w->uuid);
	/* the registrar only uses these for the details it hands out */
	w->ssid_len = os_strlen(ssid);
	os_memcpy(w->ssid, ssid, w->ssid_len);
	w->network_key = (u8 *)key;
	w->network_key_len = os_strlen(key);
	os_memcpy(w->dev.mac_addr, ap->bssid, 6);
	w->dev.device_name = "Canon-Print";
	w->dev.manufacturer = "Printer Wi-Fi";
	w->dev.model_name = "Printer Wi-Fi";
	w->dev.model_number = "1";
	w->dev.serial_number = "1";
	os_memcpy(w->dev.pri_dev_type, ap_type, 8);
	w->dev.rf_bands = WPS_RF_24GHZ;
	w->config_methods = WPS_CONFIG_PUSHBUTTON | WPS_CONFIG_VIRT_PUSHBUTTON;
	w->auth_types = w->ap_auth_type = WPS_AUTH_WPA2PSK;
	w->encr_types = w->encr_types_rsn = w->ap_encr_type = WPS_ENCR_AES;
	w->event_cb = on_event;
	w->rf_band_cb = on_band;
	w->cb_ctx = ap;

	os_memset(&rc, 0, sizeof(rc));
	rc.set_ie_cb = on_set_ie;
	rc.reg_success_cb = on_success;
	rc.cb_ctx = ap;
	w->registrar = wps_registrar_init(w, &rc);
	if (!w->registrar || eap_server_identity_register() || eap_server_wsc_register())
		return -1;

	ap->eap_cfg.eap_server = 1;
	ap->eap_cfg.wps = w;
	ap->eap_cfg.max_auth_rounds = 100;
	ap->eap_cfg.max_auth_rounds_short = 50;
	os_memset(&ec, 0, sizeof(ec));
	ec.eap_cfg = &ap->eap_cfg;
	ec.wpa = 2;
	ec.ctx = ap;
	os_memset(&cb, 0, sizeof(cb));
	cb.eapol_send = on_send;
	cb.finished = on_finished;
	cb.get_eap_user = on_get_user;
	cb.sta_entry_alive = on_alive;
	cb.set_port_authorized = on_authorized;
	cb.abort_auth = on_abort;
	cb.eapol_event = on_eapol_event;
	ap->eapol = eapol_auth_init(&ec, &cb);
	return ap->eapol ? 0 : -1;
}

int reg_open_window(struct ap *ap)
{
	return wps_registrar_button_pushed(ap->wps.registrar, NULL);
}

void reg_stop(struct ap *ap)
{
	eapol_auth_deinit(ap->eapol);
	wps_registrar_deinit(ap->wps.registrar);
	eap_server_unregister_methods();
	wpabuf_free(ap->wps.dh_pubkey);
	wpabuf_clear_free(ap->wps.dh_privkey);
	wpabuf_free(ap->beacon_ie);
	wpabuf_free(ap->probe_ie);
}
