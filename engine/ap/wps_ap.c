/* SPDX-License-Identifier: BSD-3-Clause
 * Runs the access point. hostapd's code and our stations
 * live on the caller's thread; the radio's thread only fills a queue. */
#include "ap_priv.h"
#include "../include/radio.h"
#include "beacon.h"

#define QUEUE_MAX 128
#define BATCH 32		/* then the timers get a turn */
#define BEACON_TU 100

struct item {
	struct item *next;
	int is_status, acked;
	u32 cookie;
	size_t len;
	u8 frame[];
};

/* Permanent, so that wps_ap_stop() and late radio calls are always safe. */
static SRWLOCK lock = SRWLOCK_INIT;
static struct {
	HANDLE event;		/* NULL when not running */
	struct item *head, **tail;
	int count, stop, open;	/* what other threads ask for */
	int busy;		/* on_queue() is due and needs no signal */
	u8 bssid[6];
} q;

/* Frames that are not searches must be addressed to us. */
static void enqueue(const u8 *frame, size_t len, u32 cookie, int acked)
{
	struct item *it = malloc(sizeof(*it) + len);

	if (!it)
		return;
	it->next = NULL;
	it->is_status = !frame;
	it->acked = acked;
	it->cookie = cookie;
	it->len = len;
	if (frame)
		memcpy(it->frame, frame, len);
	AcquireSRWLockExclusive(&lock);
	/* status reports are bounded by the frames we send */
	if (q.event && (!frame || (q.count < QUEUE_MAX && (frame[0] == 0x40 || !memcmp(frame + 4, q.bssid, 6))))) {
		*q.tail = it;
		q.tail = &it->next;
		q.count++;
		if (!q.busy)
			SetEvent(q.event);
		it = NULL;
	}
	ReleaseSRWLockExclusive(&lock);
	free(it);
}

static void on_rx(void *ctx, const uint8_t *f, size_t len, int rssi)
{
	(void)ctx; (void)rssi;
	/* Broadcast frames other than searches are most of the traffic. */
	if (len >= 16 && len <= 2346 && (len >= 24 || f[0] == 0xa4) && (f[0] == 0x40 || !(f[4] & 1)))
		enqueue(f, len, 0, 0);
}

static void on_status(void *ctx, uint32_t cookie, int acked)
{
	(void)ctx;
	enqueue(NULL, 0, cookie, acked);
}

/* NULL if there is none; the next frame then signals the event. */
static struct item *dequeue(void)
{
	struct item *it;

	AcquireSRWLockExclusive(&lock);
	it = q.head;
	if (it && !(q.head = it->next))
		q.tail = &q.head;
	q.count -= !!it;
	if (!it)
		q.busy = 0;
	ReleaseSRWLockExclusive(&lock);
	return it;
}

static int stop_asked(void)
{
	int stop;

	AcquireSRWLockShared(&lock);
	stop = q.stop;
	ReleaseSRWLockShared(&lock);
	return stop;
}

int ap_closed(struct ap *ap)
{
	struct os_reltime now;

	os_get_reltime(&now);
	return ap->finished || ap->window_over || stop_asked() || !os_reltime_before(&now, &ap->deadline);
}

void wps_ap_stop(void)
{
	AcquireSRWLockExclusive(&lock);
	q.stop = 1;
	if (q.event)
		SetEvent(q.event);
	ReleaseSRWLockExclusive(&lock);
}

void wps_ap_open_window(void)
{
	AcquireSRWLockExclusive(&lock);
	q.open = 1;
	if (q.event)
		SetEvent(q.event);
	ReleaseSRWLockExclusive(&lock);
}

static int open_asked(void)
{
	int open;

	AcquireSRWLockExclusive(&lock);
	open = q.open;
	q.open = 0;
	ReleaseSRWLockExclusive(&lock);
	return open;
}

void ap_event(struct ap *ap, enum wps_ap_event ev, const char *who)
{
	if (ap->finished)
		return;
	if (ev == WPS_AP_JOINING) {
		radio_set_led(RADIO_LED_JOINING);
	} else if (ev != WPS_AP_DEVICE && ev != WPS_AP_STATUS) {
		int joined = 0;

		for (int i = 0; i < MAX_STA; i++)
			joined |= ap->sta[i].authorized;
		radio_set_led(joined ? RADIO_LED_JOINED : RADIO_LED_WAITING);
	}
	if (ap->cfg->event)
		ap->cfg->event(ap->cfg->ctx, ev, who);
}

static void end(void *ctx, void *unused)
{
	(void)ctx; (void)unused;
	eloop_terminate();
}

/* The first result counts. A private network outlives its WPS window. */
void ap_finish(struct ap *ap, enum wps_ap_result r, unsigned delay_ms)
{
	if (ap->finished)
		return;
	if (ap->cfg->stay && (r == WPS_AP_DONE || r == WPS_AP_TIMEOUT || r == WPS_AP_OVERLAP)) {
		if (!ap->window_over) {
			ap->window_over = 1;
			ap_event(ap, WPS_AP_CLOSED, r == WPS_AP_DONE ? ap->device : "");
		}
		return;
	}
	ap->finished = 1;
	ap->result = r;
	radio_set_led(r == WPS_AP_DONE ? RADIO_LED_JOINED : RADIO_LED_ERROR);
	if (eloop_register_timeout(delay_ms / 1000, delay_ms % 1000 * 1000, end, ap, NULL))
		eloop_terminate();
}

int ap_update_beacon(struct ap *ap)
{
	u8 buf[BEACON_BUF];
	size_t n;

	if (!ap->on_air)
		return 0;
	n = beacon_build(buf, NULL, ap->bssid, ap->cfg->ssid, ap->cfg->channel, ap->tim,
			 wpabuf_head(ap->beacon_ie), wpabuf_len(ap->beacon_ie));
	return n && !radio_set_beacon(buf, n, BEACON_TU) ? 0 : -1;
}

static void on_window_end(void *ctx, void *unused)
{
	(void)unused;
	ap_finish(ctx, WPS_AP_TIMEOUT, 0);
}

static int open_window(struct ap *ap)
{
	int sec = ap->cfg->window_sec > 0 ? ap->cfg->window_sec : 120;

	eloop_cancel_timeout(on_window_end, ap, NULL);
	ap->sent = 0;
	ap->device[0] = '\0';
	os_get_reltime(&ap->deadline);
	ap->deadline.sec += sec;
	ap->window_over = 0;
	if (reg_open_window(ap) || eloop_register_timeout((unsigned)sec, 0, on_window_end, ap, NULL))
		return -1;
	return 0;
}

static void on_queue(void *ctx, void *unused)
{
	struct ap *ap = ctx;
	struct item *it;

	(void)unused;
	for (int i = 0; ; i++) {
		if (stop_asked()) {
			ap_finish(ap, WPS_AP_STOPPED, 0);
			return;
		}
		if (open_asked() && ap->cfg->stay && ap->window_over && !ap->finished) {
			if (open_window(ap))		/* two buttons were pressed just now */
				ap_finish(ap, WPS_AP_OVERLAP, 0);
			else
				ap_event(ap, WPS_AP_OPEN, "");
		}
		if (i == BATCH) {
			if (eloop_register_timeout(0, 0, on_queue, ap, NULL))
				ap_finish(ap, WPS_AP_RADIO, 0);
			return;
		}
		if (!(it = dequeue()))
			return;
		if (it->is_status)
			mlme_tx_status(ap, it->cookie, it->acked);
		else
			mlme_rx(ap, it->frame, it->len);
		free(it);
	}
}

/* The event loop repeats this for as long as the event is signalled, and only
 * then looks at its timers. So the work is done from a timer. */
static void on_signal(void *ctx, void *unused)
{
	(void)unused;
	AcquireSRWLockExclusive(&lock);
	q.busy = 1;
	ReleaseSRWLockExclusive(&lock);
	eloop_cancel_timeout(on_queue, ctx, NULL);
	if (eloop_register_timeout(0, 0, on_queue, ctx, NULL))
		ap_finish(ctx, WPS_AP_RADIO, 0);
}

/* Notices an unplugged adapter while nothing else is going on. */
static void on_tick(void *ctx, void *unused)
{
	struct ap *ap = ctx;
	u8 mac[6];

	(void)unused;
	data_tick(ap);
	if (radio_get_mac(mac))
		ap_finish(ap, WPS_AP_RADIO, 0);
	else if (eloop_register_timeout(1, 0, on_tick, ap, NULL))
		ap_finish(ap, WPS_AP_RADIO, 0);
}

static int name_ok(const char *ssid, const char *key)
{
	size_t s = ssid ? strlen(ssid) : 0, k = key ? strlen(key) : 0;

	return s >= 1 && s <= 32 && k >= 8 && k <= 63;
}

static enum wps_ap_result session(struct ap *ap)
{
	const struct wps_ap_config *cfg = ap->cfg;
	int window = cfg->window_sec >= 0;

	if (radio_get_mac(ap->bssid))
		return WPS_AP_RADIO;
	AcquireSRWLockExclusive(&lock);
	memcpy(q.bssid, ap->bssid, 6);
	ReleaseSRWLockExclusive(&lock);
	net_init(&ap->net, ap->bssid);
	if (reg_start(ap) || (cfg->stay && wpa_start(ap)))
		return WPS_AP_BAD_CONFIG;
	if (radio_set_channel(cfg->channel) || radio_set_bssid(ap->bssid))
		return WPS_AP_RADIO;
	ap->window_over = 1;
	if (window && open_window(ap))
		return WPS_AP_BAD_CONFIG;
	ap->on_air = 1;
	if (ap_update_beacon(ap))
		return WPS_AP_RADIO;
	if (cfg->stay)
		ap_event(ap, WPS_AP_ON_AIR, "");
	if (window)
		ap_event(ap, WPS_AP_OPEN, "");
	if (eloop_register_event(q.event, sizeof(q.event), (eloop_event_handler)on_signal, ap, NULL) ||
	    eloop_register_timeout(1, 0, on_tick, ap, NULL))
		return WPS_AP_BAD_CONFIG;
	eloop_run();
	eloop_unregister_event(q.event, sizeof(q.event));
	return ap->finished ? ap->result : WPS_AP_RADIO;
}

enum wps_ap_result wps_ap_run(const struct wps_ap_config *cfg, char *device)
{
	static const struct radio_cb cb = { on_rx, on_status };
	enum wps_ap_result ret = WPS_AP_RADIO;
	struct item *it;
	struct ap *ap;
	HANDLE event;

	if (!name_ok(cfg->ssid, cfg->passphrase) || cfg->channel < 1 || cfg->channel > 13 ||
	    cfg->window_sec < (cfg->stay ? -1 : 0) || cfg->window_sec > 120 || (cfg->stay && cfg->home_ssid) ||
	    ((cfg->home_ssid || cfg->home_passphrase) && !name_ok(cfg->home_ssid, cfg->home_passphrase)) ||
	    (cfg->home_ssid && (!cfg->home_maker || os_strlen(cfg->home_maker) < 2)))
		return WPS_AP_BAD_CONFIG;
	ap = calloc(1, sizeof(*ap));
	event = CreateEventW(NULL, FALSE, FALSE, NULL);
	if (!ap || !event || eloop_init()) {
		free(ap);
		if (event)
			CloseHandle(event);
		return WPS_AP_BAD_CONFIG;
	}
	ap->cfg = cfg;
	wpa_debug_level = cfg->verbose ? MSG_DEBUG : MSG_ERROR;
	AcquireSRWLockExclusive(&lock);
	memset(&q, 0, sizeof(q));
	q.tail = &q.head;
	q.event = event;
	ReleaseSRWLockExclusive(&lock);

	if (!radio_open(cfg->firmware, &cb, NULL)) {
		ret = session(ap);
		for (int i = 0; i < MAX_STA; i++)
			mlme_drop(&ap->sta[i], 0);
		ap->on_air = 0;
		wpa_stop(ap);
		reg_stop(ap);
		radio_close();
	}
	if (device)
		os_strlcpy(device, ap->device, DEVICE_LEN);
	AcquireSRWLockExclusive(&lock);
	q.event = NULL;
	ReleaseSRWLockExclusive(&lock);
	while ((it = dequeue()))
		free(it);
	eloop_destroy();
	CloseHandle(event);
	forced_memzero(ap, sizeof(*ap));
	free(ap);
	return ret;
}
