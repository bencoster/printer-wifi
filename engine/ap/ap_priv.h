/* SPDX-License-Identifier: BSD-3-Clause
 * Shared by wps_ap.c (run loop), mlme.c (joining), wps_reg.c (WPS), wpa.c (the
 * WPA2 handshake) and data.c (data of joined devices). */
#ifndef PRINTERWIFI_AP_PRIV_H
#define PRINTERWIFI_AP_PRIV_H
#include "includes.h"
#include "common.h"
#include "utils/eloop.h"
#include "wpabuf.h"
#include "wps/wps.h"
#include "eap_server/eap.h"
#include "eapol_auth/eapol_auth_sm.h"
#include "eapol_auth/eapol_auth_sm_i.h"
#include "../net/net.h"
#include "../net/canon.h"
#include "wps_ap.h"

#define MAX_STA 8
#define DEVICE_LEN 128
#define PMK_BYTES 32
#define FC1_TODS 0x01
#define FC1_FROMDS 0x02
#define FC1_MORE_FRAG 0x04
#define FC1_RETRY 0x08
#define FC1_POWER_MGMT 0x10
#define FC1_MORE_DATA 0x20
#define FC1_PROTECTED 0x40

struct ap;
struct held;

struct sta {
	struct ap *ap;
	int used, assoc, ready;		/* ready: WPS may start, the reply has arrived */
	u8 addr[6];
	int last_seq;			/* -1 none; to drop repeats */
	u32 assoc_cookie;
	struct wpabuf *wps_ie;		/* from its association request, or NULL */
	struct eapol_state_machine *sm;
	int approved;			/* its latest M1 is acceptable */
	u8 nonce[16];			/* from that M1; names the exchange */
	u8 wps_mac[6];			/* the address in its M1; need not be addr */
	char device[DEVICE_LEN];
	struct os_reltime seen;

	/* a device with the password; it has either sm or wpa */
	struct wpa_state_machine *wpa;
	int authorized;
	u16 drop_reason;
	char why[64];			/* it leaves, for the event; empty: we stopped or it joins again */
	u32 key_cookie, probe_cookie;	/* to recognise their reports */
	unsigned probes;		/* unanswered questions whether it is there */
	int has_tk;
	u8 tk[16];
	u64 tx_pn, rx_pn[17];		/* counters: received without, and per, priority */
	int sleeping, n_held;
	int printer;			/* it said so */
	int canon;			/* made by Canon, so it can be asked for its state */
	u8 ip[4];			/* of a printer */
	char status[CANON_STATUS];	/* its latest */
	struct held *held;		/* waiting for it to wake up */
};

struct ap {
	const struct wps_ap_config *cfg;
	u8 bssid[6];
	int on_air;
	struct sta sta[MAX_STA];
	u32 cookie;
	u16 seq;
	struct wps_context wps;
	struct eap_config eap_cfg;
	struct eapol_authenticator *eapol;
	struct wpabuf *beacon_ie, *probe_ie;
	struct wpa_authenticator *wpa;	/* NULL when only WPS is offered */
	u8 pmk[PMK_BYTES];
	struct net net;
	u16 tim;			/* bit n: something waits for device number n */
	unsigned ticks;			/* seconds on the air */
	struct os_reltime deadline;
	int sent;			/* the details went out, to this address: */
	u8 sent_to[6], sent_wps_mac[6];
	int window_over;		/* no more WPS in this run */
	int finished;
	enum wps_ap_result result;
	char device[DEVICE_LEN];	/* who that was */
};

/* wps_ap.c */
int ap_closed(struct ap *ap);	/* no details may go out any more */
void ap_event(struct ap *ap, enum wps_ap_event ev, const char *who);
void ap_finish(struct ap *ap, enum wps_ap_result r, unsigned delay_ms);
int ap_update_beacon(struct ap *ap);

/* mlme.c */
void mlme_rx(struct ap *ap, const u8 *f, size_t len);
void mlme_tx_status(struct ap *ap, u32 cookie, int acked);
void mlme_send_eapol(struct sta *sta, u8 type, const u8 *data, size_t len);
void mlme_drop(struct sta *sta, u16 reason);	/* reason 0: tell it nothing */
/* All WPS elements joined, NULL if there are none. ies must be well formed. */
struct wpabuf *mlme_wps_ie(const u8 *ies, size_t len);
struct sta *mlme_find(struct ap *ap, const u8 *addr);
void mlme_tx(struct ap *ap, u8 *f, size_t len, u32 cookie);	/* fills in its number */

/* wps_reg.c */
int reg_start(struct ap *ap);
int reg_open_window(struct ap *ap);
void reg_stop(struct ap *ap);
void reg_probe_req(struct ap *ap, const u8 *addr, const struct wpabuf *wps_ie);
int reg_sta_start(struct sta *sta);
void reg_sta_stop(struct sta *sta);
void reg_eapol_rx(struct sta *sta, const u8 *p, size_t len);

/* wpa.c */
int wpa_start(struct ap *ap);
void wpa_stop(struct ap *ap);
u16 wpa_sta_check(struct sta *s, const u8 *rsn, size_t len);
int wpa_sta_start(struct sta *s);
void wpa_sta_stop(struct sta *s);
void wpa_sta_rx(struct sta *s, const u8 *p, size_t len);
void wpa_sta_tx_status(struct sta *s, int acked);

/* data.c */
u32 data_send(struct sta *s, const u8 *from, u16 type, const u8 *p, size_t len, int encrypt);
void data_set_key(struct sta *s, const u8 *tk);
void data_rx(struct sta *s, const u8 *f, size_t len, size_t h);
void data_power(struct sta *s, int sleeping);
void data_ps_poll(struct sta *s);
void data_tick(struct ap *ap);
void data_stop(struct sta *s);
#endif
