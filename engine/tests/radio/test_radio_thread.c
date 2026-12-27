/* SPDX-License-Identifier: BSD-3-Clause
 * radio.c's thread, queue and shutdown, with the driver behind it replaced. */
#include <windows.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../radio/rtw_glue.h"

static volatile LONG failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* The fake adapter. It holds up to 8 frames until their report is due. */
#define HOLD 8
static volatile LONG no_adapter, unplugged, tx_fails, reports = 1, polls;
static struct radio_cb cb;
static uint32_t held[HOLD];
static int n_held;
static void *cb_ctx;
const char *shim_firmware_path;

struct usb_dev *usb_dev_open(unsigned long *err) { *err = 0; return no_adapter ? NULL : (void *)&cb; }
void usb_dev_close(struct usb_dev *d) { (void)d; }
struct rtw_glue *rtw_glue_start(struct usb_dev *u, const struct radio_cb *c, void *ctx)
{
	(void)u;
	cb = *c;
	cb_ctx = ctx;
	n_held = 0;
	return (void *)&cb;
}
void rtw_glue_mac(struct rtw_glue *g, uint8_t mac[6]) { (void)g; memset(mac, 2, 6); }
int rtw_glue_set_channel(struct rtw_glue *g, int ch) { (void)g; return ch > 13 ? -EINVAL : 0; }
void rtw_glue_led(struct rtw_glue *g, int on) { (void)g; (void)on; }
int rtw_glue_set_bssid(struct rtw_glue *g, const uint8_t b[6]) { (void)g; (void)b; return 0; }
int rtw_glue_set_beacon(struct rtw_glue *g, const uint8_t *f, size_t n, int i) { (void)g; (void)f; (void)n; (void)i; return 0; }
int rtw_glue_tx_room(struct rtw_glue *g) { (void)g; return HOLD - n_held; }
int rtw_glue_tx(struct rtw_glue *g, const uint8_t *f, size_t n, uint32_t cookie)
{
	(void)g; (void)f; (void)n;
	if (tx_fails || n_held == HOLD)
		return -EIO;
	held[n_held++] = cookie;
	return 0;
}
static void finish_all(int ok)
{
	int n = n_held;

	n_held = 0;
	for (int i = 0; i < n; i++)
		cb.tx_status(cb_ctx, held[i], ok);
}
void rtw_glue_tx_abort(struct rtw_glue *g) { (void)g; finish_all(0); }
int rtw_glue_poll(struct rtw_glue *g, unsigned ms, void *wake)
{
	static const uint8_t frame[24] = { 0x80 };

	(void)g;
	polls++;
	if (unplugged)
		return -1;
	WaitForSingleObject(wake, ms);
	if (cb.rx)
		cb.rx(cb_ctx, frame, sizeof(frame), -40);
	if (reports)
		finish_all(1);
	return 0;
}
void rtw_glue_stop(struct rtw_glue *g) { (void)g; }

static volatile LONG sent, acked, lost, retry, close_in_rx;
static const uint8_t frame[30] = { 0x40 };

static void on_status(void *ctx, uint32_t cookie, int ok)
{
	(void)ctx;
	InterlockedIncrement(ok ? &acked : &lost);
	if (retry && !ok && !radio_tx(frame, sizeof(frame), cookie))
		InterlockedIncrement(&sent);
}
static void on_rx(void *ctx, const uint8_t *f, size_t n, int rssi)
{
	(void)ctx; (void)f; (void)n; (void)rssi;
	if (InterlockedExchange(&close_in_rx, 0)) {
		radio_close();
		CHECK(radio_set_channel(1) == -EDEADLK);
	}
}
static const struct radio_cb my_cb = { on_rx, on_status };

static int open_radio(void) { sent = acked = lost = 0; return radio_open("fw", &my_cb, NULL); }
static void send_n(int n)
{
	for (int i = 0; i < n; i++)
		if (!radio_tx(frame, sizeof(frame), (uint32_t)i))
			InterlockedIncrement(&sent);
}

static void test_shutdown(void)
{
	/* closing answers frames still waiting for a report, and queued ones */
	reports = 0;
	CHECK(open_radio() == 0);
	send_n(30);
	Sleep(50);
	CHECK(acked == 0);
	radio_close();
	CHECK(sent == 30 && lost == 30);
	CHECK(radio_tx(frame, sizeof(frame), 0) == -ENODEV && radio_set_channel(1) == -ENODEV);

	/* so does unplugging; after that nothing is accepted */
	CHECK(open_radio() == 0);
	send_n(30);
	Sleep(50);
	unplugged = 1;
	Sleep(100);
	CHECK(sent == 30 && lost == 30);
	CHECK(radio_tx(frame, sizeof(frame), 0) == -ENODEV && radio_set_channel(1) == -ENODEV);
	CHECK(radio_set_led(RADIO_LED_OFF) == -ENODEV);
	radio_close();
	unplugged = 0;
	reports = 1;

	/* a full adapter makes frames wait instead of failing */
	CHECK(open_radio() == 0);
	send_n(40);
	Sleep(300);
	CHECK(sent == 40 && acked == 40 && lost == 0);
	radio_close();
}

static void test_retry_in_callback(void)
{
	LONG before;

	tx_fails = retry = 1;
	CHECK(open_radio() == 0);
	send_n(5);
	Sleep(30);
	before = polls;
	Sleep(100);
	CHECK(polls > before);		/* still receiving */
	CHECK(radio_set_channel(6) == 0);
	radio_close();
	CHECK(sent == lost);
	tx_fails = retry = 0;
}

static void test_open(void)
{
	uint8_t mac[6] = { 0 };

	no_adapter = 1;
	CHECK(open_radio() == -ENODEV);
	no_adapter = 0;
	CHECK(radio_open(NULL, &my_cb, NULL) == -EINVAL);
	CHECK(radio_get_mac(mac) == -ENODEV);
	CHECK(open_radio() == 0);
	CHECK(radio_open("fw", &my_cb, NULL) == -EBUSY);
	CHECK(radio_get_mac(mac) == 0 && mac[5] == 2);
	close_in_rx = 1;		/* refused: it would wait for itself */
	Sleep(60);
	CHECK(!close_in_rx && radio_set_channel(3) == 0 && radio_set_channel(14) < 0);
	radio_close();
	radio_close();
}

static volatile LONG stop;
static DWORD WINAPI hammer(void *arg)
{
	uint8_t mac[6];

	while (!stop) {
		if (!radio_tx(frame, sizeof(frame), 1))
			InterlockedIncrement(&sent);
		if (arg)
			radio_set_channel(1 + rand() % 13);
		radio_set_led(RADIO_LED_WAITING);
		radio_get_mac(mac);
	}
	return 0;
}

/* Other threads keep calling while the radio opens and closes. */
static void test_races(void)
{
	HANDLE t[4];

	sent = acked = lost = 0;
	for (int i = 0; i < 4; i++)
		t[i] = CreateThread(NULL, 0, hammer, i & 1 ? t : NULL, 0, NULL);
	for (int i = 0; i < 300; i++) {
		CHECK(radio_open("fw", &my_cb, NULL) == 0);
		if (i % 3)
			Sleep(1);
		radio_close();
	}
	stop = 1;
	CHECK(WaitForMultipleObjects(4, t, TRUE, 5000) == WAIT_OBJECT_0);
	CHECK(sent > 0 && sent == acked + lost);
}

static DWORD WINAPI watchdog(void *unused)
{
	(void)unused;
	Sleep(20000);
	printf("FAIL: stuck\n");
	ExitProcess(9);
}

int main(int argc, char **argv)
{
	static void (*const tests[])(void) = { test_open, test_shutdown, test_retry_in_callback, test_races };

	setvbuf(stdout, NULL, _IONBF, 0);
	CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
	for (int i = 0; i < 4; i++)
		if (argc < 2 || atoi(argv[1]) == i)
			tests[i]();
	if (!failures)
		printf("all checks passed\n");
	return failures != 0;
}
