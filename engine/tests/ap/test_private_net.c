/* SPDX-License-Identifier: BSD-3-Clause
 * The private network against simulated devices, each with its own small WPA2
 * client. radio.h is replaced. Give a case number to run only that one. */
#include "includes.h"
#include "common.h"
#include "crypto/aes_wrap.h"
#include "crypto/sha1.h"
#include "../../ap/wps_ap.h"
#include "../../ap/beacon.h"
#include "../../include/radio.h"

static volatile LONG failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define KEY "own-secret-1234"

struct ieee80211_hdr;
u8 *ccmp_decrypt(const u8 *tk, const struct ieee80211_hdr *hdr, const u8 *a1, const u8 *a2, const u8 *a3, const u8 *data, size_t data_len, size_t *decrypted_len);
u8 *ccmp_encrypt(const u8 *tk, u8 *frame, size_t len, size_t hdrlen, const u8 *qos, const u8 *a1, const u8 *a2, const u8 *a3, const u8 *pn, int keyid, size_t *encrypted_len);

static const u8 AP[6] = { 2, 0xaa, 0, 0, 0, 1 }, ALL[6] = { 255, 255, 255, 255, 255, 255 };
static const u8 rsne[22] = { 48, 20, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 2, 0, 0 };

/* ---- the radio ---- */
static struct radio_cb cb;
static volatile LONG up, unplugged, deaf;	/* deaf: nothing is acknowledged */
static CRITICAL_SECTION lock;
static struct pkt { struct pkt *next; size_t len; u8 f[]; } *air;
static u8 beacon[1024];
static size_t beacon_len;
static volatile LONG led;

int radio_open(const char *fw, const struct radio_cb *c, void *ctx) { cb = *c; up = 1; return 0; }
void radio_close(void) { up = 0; }
int radio_get_mac(uint8_t m[6]) { memcpy(m, AP, 6); return up && !unplugged ? 0 : -1; }
int radio_set_channel(int c) { return 0; }
int radio_set_bssid(const uint8_t b[6]) { return 0; }
int radio_set_led(enum radio_led l) { led = l; return 0; }
int radio_set_beacon(const uint8_t *f, size_t n, int tu)
{
	CHECK(n <= 512);
	EnterCriticalSection(&lock);
	memcpy(beacon, f, beacon_len = n);
	LeaveCriticalSection(&lock);
	return 0;
}
int radio_tx(const uint8_t *f, size_t n, uint32_t cookie)
{
	struct pkt *p = malloc(sizeof(*p) + n), **q = &air;

	CHECK(!(f[4] & 1));			/* nothing goes to the group */
	memcpy(p->f, f, p->len = n);
	p->next = NULL;
	EnterCriticalSection(&lock);
	while (*q)
		q = &(*q)->next;
	*q = p;
	LeaveCriticalSection(&lock);
	cb.tx_status(NULL, cookie, !deaf);
	return 0;
}
/* The next frame for this device, whatever it is; 0 after ms. */
static size_t take(const u8 *mac, u8 *f, int ms)
{
	for (ULONGLONG end = GetTickCount64() + (unsigned)ms;; Sleep(1)) {
		EnterCriticalSection(&lock);
		for (struct pkt **q = &air; *q; q = &(*q)->next)
			if (!memcmp((*q)->f + 4, mac, 6)) {
				struct pkt *p = *q;
				size_t n = p->len;

				*q = p->next;
				LeaveCriticalSection(&lock);
				memcpy(f, p->f, n);
				free(p);
				return n;
			}
		LeaveCriticalSection(&lock);
		if (GetTickCount64() >= end)
			return 0;
	}
}
static int tim_bit(int aid)
{
	int bit = 0;

	EnterCriticalSection(&lock);
	for (size_t p = 36; p < beacon_len; p += 2u + beacon[p + 1])
		if (beacon[p] == 5)
			bit = beacon[p + 5 + aid / 8] >> aid % 8 & 1;
	LeaveCriticalSection(&lock);
	return bit;
}

/* ---- a device ---- */
struct dev {
	u8 mac[6], ptk[48], ip[4];
	const char *key;
	int joined, aid, asleep;
	u64 pn, seen_pn;
	u16 seq;
};

static void put(struct dev *d, u8 fc, u8 fc1, const u8 *a3, const void *body, size_t len)
{
	u8 f[2400] = { fc, fc1 | (d->asleep ? 0x10 : 0) };

	memcpy(f + 4, AP, 6);
	memcpy(f + 10, d->mac, 6);
	memcpy(f + 16, a3, 6);
	WPA_PUT_LE16(f + 22, d->seq++ << 4);
	memcpy(f + 24, body, len);
	cb.rx(NULL, f, 24 + len, -40);
}
static u8 last_sent[2400];
static size_t last_len;
static void send_data(struct dev *d, const u8 *to, u16 type, const u8 *p, size_t len, int encrypt)
{
	u8 f[2400] = { 0x08, 1 | (d->asleep ? 0x10 : 0) }, pn[6], *e;
	size_t n;

	memcpy(f + 4, AP, 6);
	memcpy(f + 10, d->mac, 6);
	memcpy(f + 16, to, 6);
	memcpy(f + 24, "\xaa\xaa\3\0\0\0", 6);
	WPA_PUT_BE16(f + 30, type);
	memcpy(f + 32, p, len);
	WPA_PUT_LE16(f + 22, d->seq++ << 4);
	if (!encrypt) {
		cb.rx(NULL, f, 32 + len, -40);
		return;
	}
	d->pn++;
	for (int i = 0; i < 6; i++)
		pn[i] = (u8)(d->pn >> (40 - 8 * i));
	e = ccmp_encrypt(d->ptk + 32, f, 32 + len, 24, NULL, NULL, NULL, NULL, pn, 0, &n);
	memcpy(last_sent, e, last_len = n);
	cb.rx(NULL, e, n, -40);
	free(e);
}
/* The next data packet for the device, decrypted. Returns its length. */
static int more;
static size_t get_data(struct dev *d, u8 *from, u16 *type, u8 *out, int ms)
{
	u8 f[2400], *p;
	size_t n;

	while ((n = take(d->mac, f, ms))) {
		u64 pn = 0;

		more = f[1] & 0x20;
		if (f[0] == 0x48) {
			*type = 0;
			return 1;
		}
		if (f[0] != 0x08)
			continue;
		CHECK((f[1] & 0x42) == 0x42 && !memcmp(f + 10, AP, 6));
		if (!(f[1] & 0x40))
			continue;
		pn = (u64)f[29] << 24 | (u64)f[28] << 16 | (u64)f[25] << 8 | f[24];
		CHECK(pn > d->seen_pn);
		d->seen_pn = pn;
		p = ccmp_decrypt(d->ptk + 32, (void *)f, NULL, NULL, NULL, f + 24, n - 24, &n);
		CHECK(p != NULL);
		if (!p)
			continue;
		memcpy(from, f + 16, 6);
		*type = WPA_GET_BE16(p + 6);
		memcpy(out, p + 8, n - 8);
		free(p);
		return n - 8;
	}
	return 0;
}

static void send_key(struct dev *d, u16 info, const u8 *replay, const u8 *nonce, const u8 *data, size_t len)
{
	u8 e[200] = { 1, 3, 0, (u8)(95 + len), 2 }, mic[20];

	WPA_PUT_BE16(e + 5, info);
	memcpy(e + 9, replay, 8);
	if (nonce)
		memcpy(e + 17, nonce, 32);
	WPA_PUT_BE16(e + 97, len);
	if (len)
		memcpy(e + 99, data, len);
	hmac_sha1(d->ptk, 16, e, 99 + len, mic);
	memcpy(e + 81, mic, 16);
	send_data(d, AP, 0x888e, e, 99 + len, 0);
}

static int associate(struct dev *d, const u8 *rsn, size_t rsn_len)
{
	u8 f[2400], b[200] = { 0x11, 0, 10, 0, 0, 11 };
	size_t n;

	while (take(d->mac, f, 0))
		;
	d->joined = d->asleep = 0;
	d->pn = d->seen_pn = 0;
	put(d, 0xb0, 0, AP, "\0\0\1\0\0\0", 6);
	n = take(d->mac, f, 3000);
	if (!n || f[0] != 0xb0 || f[28])
		return -1;
	memcpy(b + 6, "Canon-Print\1\2\x82\x84", 15);
	memcpy(b + 21, rsn, rsn_len);
	put(d, 0, 0, AP, b, 21 + rsn_len);
	n = take(d->mac, f, 3000);
	if (!n || f[0] != 0x10)
		return -1;
	d->aid = WPA_GET_LE16(f + 28) & 0x3fff;
	return WPA_GET_LE16(f + 26);
}

/* 1 once the handshake is complete, 0 if we were turned away. */
static int join(struct dev *d)
{
	u8 f[2400], pmk[32], snonce[32], seed[76], mic[20], plain[300];
	size_t n;

	if (associate(d, rsne, sizeof(rsne)))
		return 0;
	pbkdf2_sha1(d->key, (const u8 *)"Canon-Print", 11, 4096, pmk, 32);
	memset(snonce, d->mac[5], 32);
	while ((n = take(d->mac, f, 6000)) && f[0] != 0xc0) {
		u8 *e = f + 32;
		u16 info;

		CHECK(f[0] == 0x08 && WPA_GET_BE16(f + 30) == 0x888e && n >= 32 + 99 && e[1] == 3);
		info = WPA_GET_BE16(e + 5);
		if (info == 0x008a) {				/* 1 of 4 */
			int first = memcmp(AP, d->mac, 6) < 0, nf = memcmp(e + 17, snonce, 32) < 0;

			memcpy(seed, first ? AP : d->mac, 6);
			memcpy(seed + 6, first ? d->mac : AP, 6);
			memcpy(seed + 12, nf ? e + 17 : snonce, 32);
			memcpy(seed + 44, nf ? snonce : e + 17, 32);
			sha1_prf(pmk, 32, "Pairwise key expansion", seed, 76, d->ptk, 48);
			send_key(d, 0x010a, e + 9, snonce, rsne, sizeof(rsne));
		} else if (info == 0x13ca) {			/* 3 of 4 */
			size_t len = WPA_GET_BE16(e + 97);
			u8 got[16];

			memcpy(got, e + 81, 16);
			memset(e + 81, 0, 16);
			hmac_sha1(d->ptk, 16, e, 99 + len, mic);
			CHECK(!memcmp(got, mic, 16) && len < 200);
			CHECK(!aes_unwrap(d->ptk + 16, 16, (int)len / 8 - 1, e + 99, plain));
			CHECK(!memcmp(plain, rsne, sizeof(rsne)) && !memcmp(plain + 24, "\0\x0f\xac\1", 4));
			send_key(d, 0x030a, e + 9, NULL, NULL, 0);
			d->joined = 1;
			return 1;
		} else {
			CHECK(!"unexpected key message");
		}
	}
	return 0;
}

static u32 csum(const u8 *p, size_t n, u32 s)
{
	for (size_t i = 0; i < n; i++)
		s += i & 1 ? p[i] : (u32)p[i] << 8;
	while (s >> 16)
		s = (s & 0xffff) + (s >> 16);
	return s;
}
static size_t ip_packet(u8 *p, int proto, const u8 *src, const u8 *dst, size_t body)
{
	u32 c;

	memset(p, 0, 20);
	p[0] = 0x45;
	WPA_PUT_BE16(p + 2, 20 + body);
	p[8] = 64;
	p[9] = (u8)proto;
	memcpy(p + 12, src, 4);
	memcpy(p + 16, dst, 4);
	c = ~csum(p, 20, 0);
	WPA_PUT_BE16(p + 10, c & 0xffff);
	return 20 + body;
}
static int dhcp(struct dev *d)
{
	u8 p[400] = { 0 }, r[2400], from[6];
	u16 type;

	p[21] = 68; p[23] = 67;
	WPA_PUT_BE16(p + 24, 8 + 256);
	p[28] = p[29] = 1; p[30] = 6;
	memcpy(p + 56, d->mac, 6);
	memcpy(p + 264, "\x63\x82\x53\x63\x35\1\1\xc\5Phone\xff", 15);
	ip_packet(p, 17, (u8 *)"\0\0\0", ALL, 264);
	for (int i = 0; i < 2; i++) {
		send_data(d, ALL, 0x0800, p, 284 + (size_t)i, 1);
		if (!get_data(d, from, &type, r, 3000) || type != 0x0800 || memcmp(from, AP, 6))
			return 0;
		memcpy(d->ip, r + 44, 4);
		p[270] = 3;
		memcpy(p + 278, "\x32\4", 2);
		memcpy(p + 280, d->ip, 4);
		p[284] = 255;
		WPA_PUT_BE16(p + 24, 8 + 257);
		ip_packet(p, 17, (u8 *)"\0\0\0", ALL, 265);
	}
	return r[270] == 5;
}

/* ---- running it ---- */
static volatile LONG events[16];
static char last_who[16][128];
static struct wps_ap_config cfg;
static HANDLE thread;
static volatile LONG result;

static void on_event(void *ctx, enum wps_ap_event ev, const char *who) { os_strlcpy(last_who[ev], who, 128); events[ev]++; }
static DWORD WINAPI run(void *a) { result = wps_ap_run(&cfg, NULL); return 0; }
static int wait_for(volatile LONG *v, LONG n, int ms)
{
	for (ULONGLONG end = GetTickCount64() + (unsigned)ms; *v < n && GetTickCount64() < end; Sleep(2))
		;
	return *v >= n;
}
static void start(void)
{
	cfg = (struct wps_ap_config){ "fw", "Canon-Print", KEY, NULL, NULL, 6, -1, 1, cfg.verbose, on_event };
	memset((void *)events, 0, sizeof(events));
	unplugged = deaf = 0;
	beacon_len = 0;
	result = -1;
	thread = CreateThread(NULL, 0, run, NULL, 0, NULL);
	for (int i = 0; i < 2000 && !beacon_len; i++)
		Sleep(2);
	CHECK(beacon_len);
	Sleep(20);
}
static void finish(enum wps_ap_result want)
{
	if (want == WPS_AP_STOPPED)
		wps_ap_stop();
	CHECK(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0 && result == want && !up);
	CloseHandle(thread);
}
static struct dev device(u8 last) { struct dev d = { { 2, 0xbb, 0, 0, 0, last } }; d.key = KEY; return d; }

/* ---- the cases ---- */
static void test_join(void)
{
	struct dev a = device(1), b = device(2), bad = device(3);
	static const u8 tkip[22] = { 48, 20, 1, 0, 0, 0x0f, 0xac, 2, 1, 0, 0, 0x0f, 0xac, 2, 1, 0, 0, 0x0f, 0xac, 2, 0, 0 };
	u8 arp[28] = { 0, 1, 8, 0, 6, 4, 0, 1 }, p[1500], from[6];
	u16 type;
	size_t n;

	start();
	CHECK(join(&a) && wait_for(&events[WPS_AP_JOINED], 1, 1000) && led == RADIO_LED_JOINED && dhcp(&a));
	CHECK(a.ip[0] == 192 && events[WPS_AP_ADDRESS] == 1 && strstr(last_who[WPS_AP_ADDRESS], "192.168.77.1"));
	CHECK(strstr(last_who[WPS_AP_ADDRESS], "Phone"));
	CHECK(join(&b) && dhcp(&b) && memcmp(a.ip, b.ip, 4));

	/* a asks everyone who has b's address; only b hears it, and answers */
	memcpy(arp + 8, a.mac, 6);
	memcpy(arp + 14, a.ip, 4);
	memcpy(arp + 24, b.ip, 4);
	send_data(&a, ALL, 0x0806, arp, 28, 1);
	CHECK(get_data(&b, from, &type, p, 1000) == 28 && type == 0x0806 && !memcmp(from, a.mac, 6) && !memcmp(p, arp, 28));
	memset(p, 'x', 1500);
	send_data(&b, a.mac, 0x0800, p, 1500, 1);
	CHECK(get_data(&a, from, &type, p, 1000) == 1500 && !memcmp(from, b.mac, 6) && p[1499] == 'x');
	CHECK(!get_data(&b, from, &type, p, 100));

	/* heard twice, delivered once */
	last_sent[22] ^= 0x10;
	cb.rx(NULL, last_sent, last_len, -40);
	CHECK(!get_data(&a, from, &type, p, 100));

	/* our own address answers */
	memcpy(arp + 24, "\xc0\xa8\x4d\1", 4);
	send_data(&a, ALL, 0x0806, arp, 28, 1);
	CHECK(get_data(&a, from, &type, p, 1000) == 28 && p[7] == 2 && !memcmp(p + 8, AP, 6));
	memset(p, 0, 100);
	p[20] = 8; p[22] = 0xf7; p[23] = 0xff;
	n = ip_packet(p, 1, a.ip, (u8 *)"\xc0\xa8\x4d\1", 64);
	send_data(&a, AP, 0x0800, p, n, 1);
	CHECK(get_data(&a, from, &type, p, 1000) == n && p[20] == 0 && p[9] == 1);

	/* without the password there is nothing to be had */
	while (get_data(&b, from, &type, p, 20))
		;
	send_data(&bad, b.mac, 0x0800, p, 60, 0);
	CHECK(take(bad.mac, p, 1000) && p[0] == 0xc0);	/* told that it has not joined */
	CHECK(associate(&bad, tkip, 22) == 41);
	bad.key = "wrong-password";
	CHECK(!join(&bad) && events[WPS_AP_WRONG_PASSWORD] >= 1 && !strncmp(last_who[WPS_AP_WRONG_PASSWORD], "02:bb:00:00:00:03", 17));
	CHECK(!associate(&bad, rsne, 22));
	send_data(&bad, b.mac, 0x0800, p, 60, 0);
	send_data(&bad, b.mac, 0x0800, p, 60, 1);
	send_data(&a, b.mac, 0x0800, p, 60, 0);		/* nor in the clear once joined */
	while (get_data(&b, from, &type, p, 150))
		CHECK(type == 0);			/* only our question whether it is there */
	CHECK(events[WPS_AP_JOINED] == 2);

	/* a printer is asked, and recognised */
	{
		static const char yes[] = "\0\0\x84\0\0\0\0\1\0\0\0\0\4_ipp\4_tcp\5local\0\0\x0c\0\1\0\0\0\x78\0\x0f\x0c" "Canon iP8700\xc0\x0c";
		static const char state[] = "BJNP\x81\x20\0\0\0\1\0\0\0\0\0\x20" "<ivec:status>idle<>CIR:C=000;DWS:1570;";
		int asked = 0;

		CHECK(events[WPS_AP_ON_AIR] == 1 && !events[WPS_AP_PRINTER]);
		while (!asked && get_data(&b, from, &type, p, 11000))
			asked = type == 0x0800 && p[8] == 255 && !memcmp(p + 16, "\xe0\0\0\xfb", 4) && !memcmp(p + 41, "_ipp", 4);
		CHECK(asked);
		memset(p, 0, 28);
		p[20] = p[22] = 0x14; p[21] = p[23] = 0xe9;
		WPA_PUT_BE16(p + 24, 8 + sizeof(yes) - 1);
		memcpy(p + 28, yes, sizeof(yes) - 1);
		n = ip_packet(p, 17, b.ip, (u8 *)"\xe0\0\0\xfb", 8 + sizeof(yes) - 1);
		send_data(&b, ALL, 0x0800, p, n, 1);
		send_data(&b, ALL, 0x0800, p, n, 1);
		CHECK(wait_for(&events[WPS_AP_PRINTER], 1, 1000) && strstr(last_who[WPS_AP_PRINTER], "Canon iP8700"));

		/* being a Canon, it is asked for its state, which is told once */
		for (asked = 0; !asked && get_data(&b, from, &type, p, 1000);)
			asked = type == 0x0800 && !memcmp(p + 16, b.ip, 4) && !memcmp(p + 28, "BJNP\1\x20", 6);
		CHECK(asked);
		for (int i = 0; i < 3; i++) {
			memset(p, 0, 28);
			p[20] = p[22] = 0x21; p[21] = p[23] = 0xa3;
			WPA_PUT_BE16(p + 24, 8 + sizeof(state) - 1);
			memcpy(p + 28, state, sizeof(state) - 1);
			p[28 + 16 + 26] = i < 2 ? '0' : '7';	/* the ink level's middle digit */
			n = ip_packet(p, 17, b.ip, (u8 *)"\xc0\xa8\x4d\1", 8 + sizeof(state) - 1);
			send_data(&b, AP, 0x0800, p, n, 1);
		}
		CHECK(wait_for(&events[WPS_AP_STATUS], 2, 1000) && strstr(last_who[WPS_AP_STATUS], " idle - 1570 C=070"));
		Sleep(50);
		CHECK(events[WPS_AP_STATUS] == 2);
	}

	/* the push-button window can be opened while they are here, more than once */
	CHECK(!events[WPS_AP_OPEN]);
	wps_ap_open_window();
	CHECK(wait_for(&events[WPS_AP_OPEN], 1, 1000));
	wps_ap_open_window();
	Sleep(100);
	CHECK(events[WPS_AP_OPEN] == 1 && !events[WPS_AP_CLOSED] && events[WPS_AP_PRINTER] == 1);

	/* a leaves and comes back */
	put(&a, 0xc0, 0, AP, "\3\0", 2);
	CHECK(wait_for(&events[WPS_AP_LEFT], 1, 1000) && strstr(last_who[WPS_AP_LEFT], "goodbye (802.11 reason 3)"));
	CHECK(join(&a) && dhcp(&a));
	finish(WPS_AP_STOPPED);
}

static void ps_poll(struct dev *d)
{
	u8 f[16] = { 0xa4, 0x10, (u8)d->aid, 0xc0 };

	memcpy(f + 4, AP, 6);
	memcpy(f + 10, d->mac, 6);
	cb.rx(NULL, f, 16, -40);
}

static void test_sleep(void)
{
	struct dev a = device(1), b = device(2);
	u8 p[1500] = { 0 }, from[6];
	u16 type;

	start();
	CHECK(join(&a) && join(&b) && a.aid != b.aid);
	Sleep(50);
	b.asleep = 1;
	put(&b, 0x48, 1, AP, "", 0);
	for (u8 i = 1; i <= 4; i++) {
		p[0] = i;
		send_data(&a, i == 2 ? ALL : b.mac, 0x0800, p, 60, 1);
	}
	CHECK(!get_data(&b, from, &type, p, 200) && tim_bit(b.aid) && !tim_bit(a.aid));
	ps_poll(&b);
	CHECK(get_data(&b, from, &type, p, 500) == 60 && p[0] == 1 && more && !get_data(&b, from, &type, p, 100));
	ps_poll(&b);
	CHECK(get_data(&b, from, &type, p, 500) == 60 && p[0] == 2 && more && tim_bit(b.aid));
	b.asleep = 0;
	put(&b, 0x48, 1, AP, "", 0);
	CHECK(get_data(&b, from, &type, p, 500) == 60 && p[0] == 3 && get_data(&b, from, &type, p, 500) == 60 && p[0] == 4);
	Sleep(20);
	CHECK(!tim_bit(b.aid));
	b.asleep = 1;
	put(&b, 0x48, 1, AP, "", 0);
	Sleep(20);
	ps_poll(&b);
	CHECK(get_data(&b, from, &type, p, 500) == 1 && !type);	/* an answer, though empty */

	/* far too much for it: the newest 64 are kept */
	for (int i = 0; i < 200; i++) {
		p[0] = (u8)i;
		send_data(&a, b.mac, 0x0800, p, 60, 1);
		if (i % 50 == 0)
			Sleep(30);
	}
	Sleep(100);
	b.asleep = 0;
	put(&b, 0x48, 1, AP, "", 0);
	for (int i = 136; i < 200; i++)
		CHECK(get_data(&b, from, &type, p, 500) == 60 && p[0] == i);
	finish(WPS_AP_STOPPED);
}

static void test_leave(void)	/* times are short here: see data_fast.c */
{
	struct dev a = device(1), many[12];

	start();
	CHECK(join(&a) && wait_for(&events[WPS_AP_JOINED], 1, 1000));
	Sleep(3500);
	CHECK(events[WPS_AP_LEFT] == 0);	/* it acknowledges our questions */
	for (u8 i = 0; i < 12; i++) {		/* others that never finish do not push it out */
		many[i] = device(50 + i);
		put(&many[i], 0xb0, 0, AP, "\0\0\1\0\0\0", 6);
	}
	Sleep(100);
	CHECK(events[WPS_AP_LEFT] == 0);
	deaf = 1;
	CHECK(wait_for(&events[WPS_AP_LEFT], 1, 9000) && strstr(last_who[WPS_AP_LEFT], "no answer, last seen awake"));
	deaf = 0;
	CHECK(join(&a) && wait_for(&events[WPS_AP_JOINED], 2, 1000));
	unplugged = 1;
	finish(WPS_AP_RADIO);
}

static void test_noise(void)
{
	static const u8 types[] = { 0x00, 0x20, 0x40, 0x08, 0x88, 0x48, 0xa4, 0xc8 };
	struct dev a = device(1), b = device(2), c = device(3);
	u8 p[700], from[6];
	u16 type;

	start();
	CHECK(join(&a) && join(&b));
	srand(11);
	for (int i = 0; i < 15000; i++) {
		size_t n = 16 + (size_t)rand() % 500;

		if (!a.joined || i % 1500 == 0)
			CHECK(join(&a));
		if (i % 1000 == 0)
			associate(&c, rsne, 22);
		for (size_t j = 0; j < n; j++)
			p[j] = (u8)rand();
		if (i % 3 == 0) {		/* properly encrypted nonsense */
			if (i % 2) {
				ip_packet(p, i % 4 ? 17 : 1, a.ip, ALL, n > 60 ? n - 20 : 40);
				p[22] = 0; p[23] = 67;
			}
			send_data(&a, i % 5 ? AP : ALL, i % 7 ? 0x0800 : 0x0806, p, n, 1);
		} else if (i % 3 == 1) {	/* a nearly valid key message */
			struct dev *d = rand() % 2 ? &a : &c;

			memcpy(p, "\1\3\0", 3);
			p[3] = (u8)(rand() % 2 ? n - 4 : (size_t)rand());
			p[4] = 2;
			p[5] = (u8)(rand() % 4);
			p[6] = 0x0a;
			send_data(d, AP, 0x888e, p, n, 0);
		} else {
			struct dev *d = rand() % 2 ? &b : &c;

			p[0] = types[rand() % sizeof(types)];
			p[1] &= 0x59;
			p[1] |= 1;
			p[22] &= 0xf0;
			memcpy(p + 4, AP, 6);
			memcpy(p + 10, d->mac, 6);
			memcpy(p + 16, AP, 6);
			cb.rx(NULL, p, n, -40);
		}
		if (i % 40 == 0) {
			Sleep(1);
			while (take(b.mac, p, 0) || take(c.mac, p, 0))
				;
		}
	}
	Sleep(300);
	CHECK(join(&a) && join(&b) && dhcp(&b));
	while (get_data(&b, from, &type, p, 20))
		;
	send_data(&a, b.mac, 0x0800, p, 60, 1);
	CHECK(get_data(&b, from, &type, p, 1000) == 60);
	finish(WPS_AP_STOPPED);
}

static void test_log(void)
{
	static char log[2000000];
	struct dev a = device(1);
	int fd = _dup(1);
	u8 pmk[32];
	char hex[3][60];
	size_t n;
	FILE *f;

	fflush(stdout);
	CHECK(freopen("net_log.tmp", "w", stdout) != NULL);
	cfg.verbose = 1;
	start();
	n = join(&a) && dhcp(&a);
	finish(WPS_AP_STOPPED);
	fflush(stdout);
	_dup2(fd, 1);
	CHECK(n);
	f = fopen("net_log.tmp", "rb");
	n = fread(log, 1, sizeof(log) - 1, f);
	fclose(f);
	remove("net_log.tmp");
	pbkdf2_sha1(KEY, (const u8 *)"Canon-Print", 11, 4096, pmk, 32);
	CHECK(n > 1000 && strstr(log, "4-Way Handshake") && !strstr(log, "secret-"));
	for (int i = 0; i < 3; i++) {		/* password, master key, session key */
		const u8 *k = i == 0 ? (const u8 *)KEY : i == 1 ? pmk : a.ptk + 32;

		for (int j = 0; j < 8; j++)
			sprintf(hex[i] + 3 * j, j == 7 ? "%02x" : "%02x ", k[j]);
		CHECK(!strstr(log, hex[i]));
	}
}

static DWORD WINAPI watchdog(void *a) { Sleep(55000); printf("FAIL: stuck\n"); ExitProcess(9); }

int main(int argc, char **argv)
{
	static void (*const tests[])(void) = { test_join, test_sleep, test_leave, test_noise, test_log };

	setvbuf(stdout, NULL, _IONBF, 0);
	InitializeCriticalSection(&lock);
	CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
	for (int i = 0; i < 5; i++)
		if (argc < 2 || atoi(argv[1]) == i)
			tests[i]();
	if (!failures)
		printf("all checks passed\n");
	return failures != 0;
}
