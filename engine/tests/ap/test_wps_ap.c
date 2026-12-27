/* SPDX-License-Identifier: BSD-3-Clause
 * The access point against simulated devices. radio.h is replaced: frames we
 * send go to a "printer" thread that speaks 802.11, EAP and, through hostapd's
 * own enrollee code, WPS. Give a case number to run only that one. */
#include "includes.h"
#include "common.h"
#include "wpabuf.h"
#include "crypto/random.h"
#include "wps/wps.h"
#include "wps/wps_i.h"
#include "eap_common/eap_wsc_common.h"
#include "../../ap/ap_priv.h"
#include "../../ap/beacon.h"
#include "../../include/radio.h"

static volatile LONG failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static const u8 AP[6] = { 2, 0xaa, 0, 0, 0, 1 }, PRN[6] = { 2, 0xbb, 0, 0, 0, 2 };
#define KEY "own-secret-1234"
#define HOME_KEY "home-secret-5678"

/* ---- the radio ---- */
static struct radio_cb cb;
static volatile LONG radio_up, unplugged, beacons;
static HANDLE air;				/* frames for the device */
static CRITICAL_SECTION air_lock;
static struct pkt { struct pkt *next; size_t len; u8 f[]; } *air_head;
static u8 beacon[1024];
static size_t beacon_len;
static volatile LONG leds[RADIO_LED_ERROR + 1];

int radio_open(const char *fw, const struct radio_cb *c, void *ctx) { if (!strcmp(fw, "none")) return -1; cb = *c; radio_up = 1; return 0; }
void radio_close(void) { radio_up = 0; }
int radio_get_mac(uint8_t m[6]) { memcpy(m, AP, 6); return radio_up && !unplugged ? 0 : -1; }
int radio_set_channel(int c) { return c >= 1 && c <= 13 ? 0 : -1; }
int radio_set_bssid(const uint8_t b[6]) { return 0; }
int radio_set_led(enum radio_led l) { leds[l]++; return 0; }
int radio_set_beacon(const uint8_t *f, size_t n, int tu)
{
	CHECK(n <= 512 && tu == (f[32] | f[33] << 8));
	EnterCriticalSection(&air_lock);
	memcpy(beacon, f, beacon_len = n);
	LeaveCriticalSection(&air_lock);
	beacons++;
	return 0;
}
int radio_tx(const uint8_t *f, size_t n, uint32_t cookie)
{
	struct pkt *p = malloc(sizeof(*p) + n), **q = &air_head;

	memcpy(p->f, f, p->len = n);
	p->next = NULL;
	EnterCriticalSection(&air_lock);
	while (*q)
		q = &(*q)->next;
	*q = p;
	LeaveCriticalSection(&air_lock);
	ReleaseSemaphore(air, 1, NULL);
	cb.tx_status(NULL, cookie, 1);
	return 0;
}
static size_t listen_for(u8 *f, u8 fc, DWORD ms)	/* next frame of that type to us */
{
	while (WaitForSingleObject(air, ms) == WAIT_OBJECT_0) {
		struct pkt *p;
		size_t n;

		EnterCriticalSection(&air_lock);
		p = air_head;
		air_head = p->next;
		LeaveCriticalSection(&air_lock);
		memcpy(f, p->f, n = p->len);
		free(p);
		if (f[0] == fc || f[0] == 0xc0)
			return n;
	}
	return 0;
}

/* ---- the device ---- */
static struct device {
	const char *maker;
	int pin, wps1, no_wps_ie, fragment_m1;
	int decoy;		/* first a stray M1 that says "Canon" */
	int no_done;		/* take the details, then say nothing */
	u8 uuid;		/* 0: from the address */
	u8 mac[6];
} dev;
static struct wps_credential got;
static int n_got;
static u16 seq;

static int on_cred(void *ctx, const struct wps_credential *c) { got = *c; n_got++; return 0; }

static int on_band(void *ctx) { return WPS_RF_24GHZ; }

static void transmit(u8 fc, u8 fc1, const u8 *da, const void *body, size_t len)
{
	u8 f[2400] = { fc, fc1 };

	memcpy(f + 4, da, 6);
	memcpy(f + 10, dev.mac, 6);
	memcpy(f + 16, da, 6);
	WPA_PUT_LE16(f + 22, seq++ << 4);
	memcpy(f + 24, body, len);
	cb.rx(NULL, f, 24 + len, -40);
}

static void send_eapol(u8 type, const u8 *p, size_t n)
{
	u8 b[2000] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e, 1, type };

	WPA_PUT_BE16(b + 10, n);
	if (n)
		memcpy(b + 12, p, n);
	transmit(0x08, 1, AP, b, 12 + n);
}

static void send_wsc(u8 id, u8 op, u8 flags, const u8 *p, size_t n)
{
	u8 e[1900] = { 2, id, 0, 0, 254, 0, 0x37, 0x2a, 0, 0, 0, 1, op, flags };

	WPA_PUT_BE16(e + 2, 14 + n);
	if (n)
		memcpy(e + 14, p, n);
	send_eapol(0, e, 14 + n);
}

static size_t assoc_body(u8 *b, int rsn)
{
	size_t n = 4;
	struct wpabuf *ie = dev.no_wps_ie || rsn ? NULL : wps_build_assoc_req_ie(WPS_REQ_ENROLLEE);

	WPA_PUT_LE16(b, 0x11);
	WPA_PUT_LE16(b + 2, 10);
	memcpy(b + n, "\0\13Canon-Print\1\2\x82\x84", 17);
	n += 17;
	if (rsn) {
		memcpy(b + n, "\60\2\1\0", 4);
		n += 4;
	}
	if (ie) {
		memcpy(b + n, wpabuf_head(ie), wpabuf_len(ie));
		n += wpabuf_len(ie);
		wpabuf_free(ie);
	}
	return n;
}

static int join(int rsn)	/* status from the AP, or -1 */
{
	u8 f[2400], b[600];
	size_t n;

	transmit(0xb0, 0, AP, "\0\0\1\0\0\0", 6);
	if (!listen_for(f, 0xb0, 2000) || f[0] != 0xb0 || f[28])
		return -1;
	transmit(0x00, 0, AP, b, assoc_body(b, rsn));
	n = listen_for(f, 0x10, 2000);
	return n && f[0] == 0x10 ? WPA_GET_LE16(f + 26) : -1;
}

/* Runs WPS until told to leave. 1 if it was given details. */
static int wps(void)
{
	static struct wps_context w;
	struct wps_config c = { .wps = &w };
	struct wps_data *d;
	enum wsc_op_code op;
	struct wpabuf *m, in;
	u8 f[2400];
	size_t n;

	memset(&w, 0, sizeof(w));
	memcpy(w.dev.mac_addr, dev.mac, 6);
	memset(w.uuid, dev.uuid ? dev.uuid : dev.mac[5], 16);
	w.dev.manufacturer = (char *)dev.maker;
	w.dev.model_name = "iP8700 series";
	w.dev.device_name = "Printer";
	w.dev.model_number = w.dev.serial_number = "1";
	w.dev.rf_bands = WPS_RF_24GHZ;
	w.config_methods = WPS_CONFIG_PUSHBUTTON | WPS_CONFIG_VIRT_PUSHBUTTON;
	w.cred_cb = on_cred;
	w.rf_band_cb = on_band;
	w.auth_types = WPS_AUTH_WPA2PSK | WPS_AUTH_OPEN;
	w.encr_types = WPS_ENCR_AES | WPS_ENCR_NONE;
	c.pbc = !dev.pin;
	if (dev.pin) {
		c.pin = (const u8 *)"12345670";
		c.pin_len = 8;
	}
	d = wps_init(&c);
	n_got = 0;
	if (dev.wps1)
		send_eapol(1, NULL, 0);
	while ((n = listen_for(f, 0x08, 4000)) && f[0] == 0x08) {
		const u8 *e = f + 36;
		size_t len;

		CHECK(n >= 40 && !memcmp(f + 24, "\xaa\xaa\3\0\0\0\x88\x8e", 8) && f[1] == 2);
		if (f[33] != 0 || e[0] != 1)
			continue;
		len = WPA_GET_BE16(e + 2);
		if (e[4] == 1) {
			u8 r[40] = { 2, e[1], 0, 5 + WSC_ID_ENROLLEE_LEN, 1 };

			memcpy(r + 5, WSC_ID_ENROLLEE, WSC_ID_ENROLLEE_LEN);
			send_eapol(0, r, 5 + WSC_ID_ENROLLEE_LEN);
			continue;
		}
		if (e[4] != 254)
			break;
		if (e[12] != WSC_Start) {
			wpabuf_set(&in, e + 14, len - 14);
			wps_process_msg(d, e[12], &in);
		}
		if (n_got && dev.no_done)
			break;
		m = wps_get_msg(d, &op);
		if (!m)
			break;
		if (dev.wps1 && e[12] == WSC_Start) {	/* M1 ends with Version2; WPS 1.0 has none */
			CHECK(!memcmp(wpabuf_mhead_u8(m) + wpabuf_len(m) - 10, "\x10\x49\0\6\0\x37\x2a\0\1\x20", 10));
			m->used -= 10;
			d->last_msg->used -= 10;
		}
		if (dev.decoy) {
			struct wpabuf *x = wpabuf_dup(m);
			u8 *b = wpabuf_mhead_u8(x);

			for (size_t i = 0; i + 5 < wpabuf_len(x); i++)
				if (!memcmp(b + i, dev.maker, 5))
					memcpy(b + i, "Canon", 5);
			send_wsc(e[1] + 1, op, 0, b, wpabuf_len(x));	/* wrong id: discarded */
			wpabuf_free(x);
			dev.decoy = 0;
		}
		if (dev.fragment_m1) {		/* a first piece, claiming more to come */
			u8 part[202];

			WPA_PUT_BE16(part, wpabuf_len(m));
			memcpy(part + 2, wpabuf_head(m), 200);
			send_wsc(e[1], op, WSC_FLAGS_LF | WSC_FLAGS_MF, part, 202);
			dev.fragment_m1 = 0;
		} else {
			send_wsc(e[1], op, 0, wpabuf_head(m), wpabuf_len(m));
		}
		wpabuf_free(m);
	}
	wps_deinit(d);
	wpabuf_free(w.dh_pubkey);
	wpabuf_clear_free(w.dh_privkey);
	return n_got;
}

/* ---- one session ---- */
static volatile LONG events[16];
static char last_who[16][128];
static HANDLE opened;
static int stop_on_device;
static DWORD WINAPI (*scene)(void *);

static void on_ap_event(void *ctx, enum wps_ap_event ev, const char *who)
{
	os_strlcpy(last_who[ev], who, 128);
	events[ev]++;
	if (ev == WPS_AP_OPEN)
		SetEvent(opened);
	if (ev == WPS_AP_DEVICE && stop_on_device)
		wps_ap_stop();
}

static DWORD WINAPI play(void *arg)
{
	WaitForSingleObject(opened, 5000);
	return scene ? scene(arg) : 0;
}

static enum wps_ap_result run(struct wps_ap_config *c, DWORD (WINAPI *s)(void *), char *who)
{
	enum wps_ap_result r;
	HANDLE t;

	memset((void *)events, 0, sizeof(events));
	memset((void *)leds, 0, sizeof(leds));
	memset(last_who, 0, sizeof(last_who));
	beacons = unplugged = 0;
	while (air_head) {
		struct pkt *p = air_head;

		air_head = p->next;
		free(p);
	}
	if (air)
		CloseHandle(air);
	air = CreateSemaphoreW(NULL, 0, 100000, NULL);
	ResetEvent(opened);
	scene = s;
	c->event = on_ap_event;
	t = CreateThread(NULL, 0, play, NULL, 0, NULL);
	r = wps_ap_run(c, who);
	SetEvent(opened);
	CHECK(WaitForSingleObject(t, 15000) == WAIT_OBJECT_0);
	CloseHandle(t);
	CHECK(!radio_up);
	return r;
}

static struct wps_ap_config config(int home)
{
	struct wps_ap_config c = { "fw", "Canon-Print", KEY, home ? "Home Net" : NULL, home ? HOME_KEY : NULL, 6, 10 };

	c.home_maker = home ? "Canon" : NULL;
	dev = (struct device){ "Canon Inc." };
	memcpy(dev.mac, PRN, 6);
	return c;
}

static DWORD WINAPI press_button(void *a)
{
	CHECK(join(0) == 0);
	wps();
	return 0;
}

static DWORD WINAPI press_twice(void *a)	/* first try refused, then a Canon */
{
	press_button(a);
	CHECK(n_got == 0);
	dev.maker = "Canon";
	dev.mac[5]++;
	press_button(a);
	return 0;
}

static void test_success(void)
{
	char who[128];
	struct wps_ap_config c = config(0);

	CHECK(run(&c, press_button, who) == WPS_AP_DONE);
	CHECK(n_got == 1 && got.ssid_len == 11 && !memcmp(got.ssid, "Canon-Print", 11));
	CHECK(got.key_len == strlen(KEY) && !memcmp(got.key, KEY, got.key_len));
	CHECK(got.auth_type == WPS_AUTH_WPA2PSK && got.encr_type == WPS_ENCR_AES);
	CHECK(!strcmp(who, "Canon Inc. iP8700 series (Printer)") && events[WPS_AP_JOINING] == 1);
	CHECK(leds[RADIO_LED_JOINED] == 1);

	/* a WPS 1.0 device that speaks first, one that does not announce WPS,
	 * and, on our own network, any make */
	c = config(0);
	dev.wps1 = dev.no_wps_ie = 1;
	dev.maker = "Acme";
	CHECK(run(&c, press_button, who) == WPS_AP_DONE && n_got == 1 && !strncmp(who, "Acme", 4));
}

static void test_home(void)
{
	char who[128];
	struct wps_ap_config c = config(1);

	CHECK(run(&c, press_button, who) == WPS_AP_DONE && n_got == 1);
	CHECK(got.ssid_len == 8 && !memcmp(got.ssid, "Home Net", 8));
	CHECK(!memcmp(got.mac_addr, PRN, 6));	/* WPS 2.0 wants the receiver's own address */
	CHECK(got.key_len == strlen(HOME_KEY) && !memcmp(got.key, HOME_KEY, got.key_len));

	/* not a Canon: refused before any details, and the window stays open */
	c = config(1);
	dev.maker = "Acme";
	CHECK(run(&c, press_twice, who) == WPS_AP_DONE && n_got == 1);
	CHECK(events[WPS_AP_REFUSED] == 1 && !strncmp(last_who[WPS_AP_REFUSED], "Acme", 4) && !strncmp(who, "Canon", 5));

	/* other makes, by a whole word of the name */
	c = config(1);
	c.home_maker = "epson";
	dev.maker = "SEIKO EPSON CORPORATION";
	CHECK(run(&c, press_button, who) == WPS_AP_DONE && n_got == 1 && !strncmp(who, "SEIKO", 5));
	c = config(1);
	c.home_maker = "HP";
	c.window_sec = 2;
	dev.maker = "SHPrint";
	CHECK(run(&c, press_button, who) == WPS_AP_TIMEOUT && n_got == 0 && events[WPS_AP_REFUSED] == 1);
	c = config(1);			/* the make must be named */
	c.home_maker = NULL;
	CHECK(run(&c, NULL, NULL) == WPS_AP_BAD_CONFIG);

	/* nor may it hide its make by sending M1 in pieces */
	c = config(1);
	dev.maker = "Acme";
	dev.fragment_m1 = 1;
	c.window_sec = 2;
	CHECK(run(&c, press_button, who) == WPS_AP_TIMEOUT && n_got == 0 && events[WPS_AP_REFUSED] == 1);
}

static DWORD WINAPI use_pin(void *a) { dev.pin = 1; return press_button(a); }
static DWORD WINAPI ordinary(void *a) { CHECK(join(1) > 0); return 0; }

static void test_refusals(void)
{
	struct wpabuf *ie;
	struct beacon b;
	struct wps_ap_config c = config(0);

	c.window_sec = 2;
	CHECK(run(&c, use_pin, NULL) == WPS_AP_TIMEOUT && n_got == 0);
	CHECK(beacon_parse(beacon, beacon_len, &b) && b.wps && b.rsn && b.channel == 6 && !strcmp(b.ssid, "Canon-Print"));
	ie = mlme_wps_ie(beacon + 36, beacon_len - 36);
	CHECK(ie && wps_is_selected_pbc_registrar(ie));
	wpabuf_free(ie);

	c = config(0);
	c.window_sec = 1;
	CHECK(run(&c, ordinary, NULL) == WPS_AP_TIMEOUT);	/* wants WPA2, not WPS */
	c.firmware = "none";
	CHECK(run(&c, NULL, NULL) == WPS_AP_RADIO);
	c = config(0);
	c.passphrase = "short";
	CHECK(run(&c, NULL, NULL) == WPS_AP_BAD_CONFIG);
	c = config(1);
	c.home_passphrase = NULL;
	CHECK(run(&c, NULL, NULL) == WPS_AP_BAD_CONFIG);
}

static void search(u8 last)	/* another device whose button was pressed */
{
	struct wps_device_data d = { { 0 }, "x", "x", "x", "1", "1" };
	u8 uuid[16], old[6], b[600] = { 0 };
	struct wpabuf *ie;

	memset(uuid, last, 16);
	ie = wps_build_probe_req_ie(DEV_PW_PUSHBUTTON, &d, uuid, WPS_REQ_ENROLLEE, 0, NULL);
	memcpy(b + 2, wpabuf_head(ie), wpabuf_len(ie));
	memcpy(old, dev.mac, 6);
	dev.mac[5] = last;
	transmit(0x40, 0, (const u8 *)"\xff\xff\xff\xff\xff\xff", b, 2 + wpabuf_len(ie));
	memcpy(dev.mac, old, 6);
	wpabuf_free(ie);
}

static DWORD WINAPI two_devices(void *a)
{
	u8 f[2400];
	struct beacon b;
	size_t n;

	search(0x77);
	n = listen_for(f, 0x50, 1000);
	CHECK(n && f[0] == 0x50 && beacon_parse(f, n, &b) && b.wps && f[9] == 0x77);
	return press_button(a);
}
static DWORD WINAPI unplug(void *a) { unplugged = 1; return 0; }
static DWORD WINAPI cancel(void *a) { wps_ap_stop(); return 0; }

static void test_endings(void)
{
	struct wps_ap_config c = config(0);
	ULONGLONG t = GetTickCount64();

	CHECK(run(&c, two_devices, NULL) == WPS_AP_OVERLAP && n_got == 0 && leds[RADIO_LED_ERROR] == 1);
	c = config(0);
	CHECK(run(&c, unplug, NULL) == WPS_AP_RADIO);
	c = config(0);
	CHECK(run(&c, cancel, NULL) == WPS_AP_STOPPED);
	CHECK(GetTickCount64() - t < 9000);
}

static int first_got;
static DWORD WINAPI silent_then_other(void *a)	/* the second must get nothing */
{
	dev.no_done = 1;
	dev.uuid = 9;			/* the same, so that it is not an overlap */
	press_button(a);
	first_got = n_got;
	dev.no_done = 0;
	dev.maker = "Canon Two";
	dev.mac[5]++;
	return press_button(a);
}
static DWORD WINAPI silent_then_again(void *a)	/* the same device may retry */
{
	dev.no_done = 1;
	press_button(a);
	dev.no_done = 0;
	return press_button(a);
}
static DWORD WINAPI flood(void *a)
{
	u8 b[2] = { 0 };
	ULONGLONG t = GetTickCount64();

	while (radio_up && GetTickCount64() - t < 8000)
		transmit(0x40, 0, (const u8 *)"\xff\xff\xff\xff\xff\xff", b, 2);
	return 0;
}
static void test_delivery(void)
{
	char who[128];
	struct wps_ap_config c = config(1);
	struct os_reltime now;
	ULONGLONG t;

	/* The details went out but were never confirmed: say so, and give them to
	 * nobody else. */
	c.window_sec = 7;
	CHECK(run(&c, silent_then_other, who) == WPS_AP_TIMEOUT && first_got == 1 && n_got == 0);
	CHECK(!strncmp(who, "Canon Inc.", 10) && events[WPS_AP_REFUSED] == 1);
	c = config(1);
	CHECK(run(&c, silent_then_again, who) == WPS_AP_DONE && n_got == 1);

	/* a discarded message does not vouch for the one that counts */
	c = config(1);
	c.window_sec = 2;
	dev.maker = "Acme5";
	dev.decoy = 1;
	CHECK(run(&c, press_button, who) == WPS_AP_TIMEOUT && n_got == 0 && !who[0]);

	c = config(1);
	stop_on_device = 1;
	CHECK(run(&c, press_button, who) == WPS_AP_STOPPED && n_got == 0 && !who[0]);
	stop_on_device = 0;

	/* constant traffic does not keep the window open */
	c = config(0);
	c.window_sec = 1;
	t = GetTickCount64();
	CHECK(run(&c, flood, NULL) == WPS_AP_TIMEOUT && GetTickCount64() - t < 3000);

	/* nor does setting the PC's clock back */
	os_get_reltime(&now);
	CHECK(llabs((long long)now.sec - (long long)(GetTickCount64() / 1000)) < 5);
}

/* Random and damaged frames, some from a device that has joined; each buffer
 * ends at an unreadable page. Afterwards a real printer still gets through. */
static DWORD WINAPI noise(void *a)
{
	static const u8 types[] = { 0x00, 0x20, 0x40, 0xb0, 0xa0, 0xc0, 0x08, 0x88, 0x48, 0xd4, 0x80 };
	u8 *page = VirtualAlloc(NULL, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE), f[2400];
	DWORD old;

	VirtualProtect(page + 4096, 4096, PAGE_NOACCESS, &old);
	srand(7);
	for (int i = 0; i < 30000; i++) {
		size_t n = 24 + (size_t)rand() % 600;
		u8 *p = page + 4096 - n;

		if (i % 500 == 0) {
			dev.mac[5] = (u8)(i / 500);
			join(0);
		}
		for (size_t j = 0; j < n; j++)
			p[j] = (u8)rand();
		p[0] = types[(size_t)rand() % sizeof(types)];
		p[1] &= 0x0b;
		p[22] &= 0xf0;
		memcpy(p + 4, AP, 6);
		memcpy(p + 16, AP, 6);
		memcpy(p + 10, dev.mac, 6);
		if (rand() % 3 && n > 100 && (p[0] == 0x08)) {	/* nearly valid EAP */
			memcpy(p + 24, "\xaa\xaa\3\0\0\0\x88\x8e\1\0\0", 11);
			p[1] = 1;
			p[35] = (u8)rand();
			memcpy(p + 36, "\2", 1);
			WPA_PUT_BE16(p + 38, rand() % 80);
			if (rand() % 2)
				memcpy(p + 40, "\xfe\0\x37\x2a\0\0\0\1\4", 9);
		} else if (n > 60 && rand() % 2 && (p[0] == 0 || p[0] == 0x40)) {	/* nearly valid elements */
			memcpy(p + (p[0] ? 24 : 28), "\0\13Canon-Print\335\60\0\120\362\4", 19);
		}
		if (p[0] == 0xc0 || p[0] == 0xa0 || p[0] == 0xb0)
			if (rand() % 20)
				p[0] = 0x08;
		cb.rx(NULL, p, n, -40);
		if (i % 60 == 0)
			Sleep(1);
	}
	Sleep(200);
	while (listen_for(f, 0xff, 0))
		;
	dev.mac[5] = 0xee;
	return press_button(a);
}

static void test_noise(void)
{
	struct wps_ap_config c = config(0);

	c.window_sec = 40;
	CHECK(run(&c, noise, NULL) == WPS_AP_DONE && n_got == 1);
}

/* The protocol log never contains a password, as text or as hex. */
static void test_log(void)
{
	static char log[4000000];
	char hex[2][80];
	struct wps_ap_config c = config(1);
	FILE *f;
	size_t n;
	int fd = _dup(1);

	fflush(stdout);
	CHECK(freopen("wps_log.tmp", "w", stdout) != NULL);
	c.verbose = 1;
	CHECK(run(&c, press_button, NULL) == WPS_AP_DONE);
	c = config(0);
	c.verbose = 1;
	CHECK(run(&c, press_button, NULL) == WPS_AP_DONE);
	fflush(stdout);
	_dup2(fd, 1);
	f = fopen("wps_log.tmp", "rb");
	n = fread(log, 1, sizeof(log) - 1, f);
	fclose(f);
	remove("wps_log.tmp");
	CHECK(n > 10000 && strstr(log, "WPS: Received M7"));
	CHECK(!strstr(log, "secret-"));
	for (int i = 0; i < 2; i++) {
		const char *k = i ? "secret" : "cret-5";
		char *h = hex[i];

		for (int j = 0; k[j]; j++)
			h += sprintf(h, j ? " %02x" : "%02x", k[j]);
		CHECK(!strstr(log, hex[i]));
	}
}

static DWORD WINAPI watchdog(void *a)
{
	Sleep(55000);
	printf("FAIL: stuck\n");
	ExitProcess(9);
}

/* A network that stays: the window closes after one device, the network does not. */
static DWORD WINAPI press_then_another(void *a)
{
	press_button(a);
	for (int i = 0; i < 3000 && !events[WPS_AP_CLOSED]; i++)
		Sleep(1);
	CHECK(events[WPS_AP_CLOSED] == 1 && n_got == 1);
	dev.mac[5]++;
	if (!join(0))
		CHECK(!wps());
	Sleep(200);
	CHECK(radio_up);
	wps_ap_stop();
	return 0;
}
static DWORD WINAPI let_it_close(void *a)
{
	for (int i = 0; i < 4000 && !events[WPS_AP_CLOSED]; i++)
		Sleep(1);
	CHECK(events[WPS_AP_CLOSED] == 1 && radio_up);
	wps_ap_stop();
	return 0;
}
static void test_stay(void)
{
	struct wps_ap_config c = config(0);

	c.stay = 1;
	CHECK(run(&c, press_then_another, NULL) == WPS_AP_STOPPED);	/* it counts what each device got */
	CHECK(got.key_len == strlen(KEY) && !memcmp(got.key, KEY, got.key_len));
	CHECK(!strncmp(last_who[WPS_AP_CLOSED], "Canon", 5) && events[WPS_AP_CLOSED] == 1);
	c = config(0);
	c.stay = 1;
	c.window_sec = 1;
	CHECK(run(&c, let_it_close, NULL) == WPS_AP_STOPPED && !last_who[WPS_AP_CLOSED][0]);
	c = config(1);			/* never for the home network's details */
	c.stay = 1;
	CHECK(run(&c, NULL, NULL) == WPS_AP_BAD_CONFIG);
	c = config(0);
	c.window_sec = -1;
	CHECK(run(&c, NULL, NULL) == WPS_AP_BAD_CONFIG);
}

int main(int argc, char **argv)
{
	static void (*const tests[])(void) = { test_success, test_home, test_refusals, test_endings, test_noise, test_log, test_delivery, test_stay };

	setvbuf(stdout, NULL, _IONBF, 0);
	InitializeCriticalSection(&air_lock);
	opened = CreateEventW(NULL, TRUE, FALSE, NULL);
	CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
	for (int i = 0; i < 8; i++)
		if (argc < 2 || atoi(argv[1]) == i)
			tests[i]();
	if (!failures)
		printf("all checks passed\n");
	return failures != 0;
}
