/* SPDX-License-Identifier: BSD-3-Clause
 * radio.h over the real adapter. The driver is not thread safe, so it lives on
 * one thread and other threads hand it one command at a time.
 *
 * Two locks, both permanent, so a late caller never meets a destroyed one:
 * cmd_lock is held for a whole open, command or close; q_lock covers `up` and
 * the queue, is held briefly, and is the only one a callback may take. */
#include <windows.h>
#include <errno.h>
#include "../include/radio.h"
#include "rtw_glue.h"
#include "led_pattern.h"

enum cmd { CMD_NONE, CMD_CHANNEL, CMD_BSSID, CMD_BEACON, CMD_CLOSE };

#define TX_QUEUE_MAX 64
#define TX_BATCH 16
#define FRAME_MIN 24
#define FRAME_MAX 2346

extern const char *shim_firmware_path;

struct tx_node {
	struct tx_node *next;
	uint32_t cookie;
	size_t len;
	uint8_t frame[];
};

static SRWLOCK cmd_lock = SRWLOCK_INIT, q_lock = SRWLOCK_INIT;
static volatile LONG radio_tid;		/* the radio thread, while it runs */

static struct {
	/* under cmd_lock */
	HANDLE thread, wake, done;
	int arg, ret;
	const uint8_t *data;
	size_t len;
	volatile LONG cmd;
	/* under q_lock */
	int up;				/* frames are accepted */
	struct tx_node *tx_head, **tx_tail;
	int tx_count;
	uint8_t mac[6];
	volatile LONG led;		/* enum radio_led */
	/* radio thread only */
	int gone;
	LONG led_shown;
	ULONGLONG led_since;
	int led_on;
	struct radio_cb cb;
	void *ctx;
} r;

static int on_radio_thread(void)
{
	return (DWORD)radio_tid == GetCurrentThreadId();
}

/* Runs at least every 20 ms; touches the adapter only when the light changes. */
static void update_led(struct rtw_glue *g)
{
	LONG led = InterlockedCompareExchange(&r.led, 0, 0);
	int want;

	if (led != r.led_shown) {
		r.led_shown = led;
		r.led_since = GetTickCount64();
	}
	want = led_pattern_on((enum radio_led)led, GetTickCount64() - r.led_since);
	if (want != r.led_on)
		rtw_glue_led(g, want);
	r.led_on = want;
}

static struct tx_node *next_queued(void)
{
	struct tx_node *n;

	AcquireSRWLockExclusive(&q_lock);
	n = r.tx_head;
	if (n && !(r.tx_head = n->next))
		r.tx_tail = &r.tx_head;
	r.tx_count -= !!n;
	ReleaseSRWLockExclusive(&q_lock);
	return n;
}

static void not_sent(struct tx_node *n)
{
	if (r.cb.tx_status)
		r.cb.tx_status(r.ctx, n->cookie, 0);
}

/* One batch, so that a callback which queues a retry cannot keep us here.
 * Frames the adapter has no room for stay queued. */
static void send_queued(struct rtw_glue *g)
{
	struct tx_node *n;

	for (int i = 0; i < TX_BATCH; i++) {
		if (rtw_glue_tx_room(g) < 1 || !(n = next_queued()))
			return;
		if (rtw_glue_tx(g, n->frame, n->len, n->cookie))
			not_sent(n);
		free(n);
	}
	SetEvent(r.wake);	/* perhaps more */
}

/* Accept nothing more, and answer for every frame accepted so far. */
static void stop_sending(struct rtw_glue *g)
{
	struct tx_node *n;

	AcquireSRWLockExclusive(&q_lock);
	r.up = 0;
	ReleaseSRWLockExclusive(&q_lock);
	rtw_glue_tx_abort(g);
	while ((n = next_queued())) {
		not_sent(n);
		free(n);
	}
}

static int run_command(struct rtw_glue *g, LONG cmd)
{
	switch (cmd) {
	case CMD_CHANNEL:
		return rtw_glue_set_channel(g, r.arg);
	case CMD_BSSID:
		return rtw_glue_set_bssid(g, r.data);
	case CMD_BEACON:
		return rtw_glue_set_beacon(g, r.data, r.len, r.arg);
	default:
		return 0;
	}
}

static DWORD WINAPI radio_thread(void *unused)
{
	unsigned long err;
	struct usb_dev *usb;
	struct rtw_glue *g;
	LONG cmd = CMD_NONE;

	(void)unused;
	InterlockedExchange(&radio_tid, (LONG)GetCurrentThreadId());
	usb = usb_dev_open(&err);
	g = usb ? rtw_glue_start(usb, &r.cb, r.ctx) : NULL;
	if (g) {
		AcquireSRWLockExclusive(&q_lock);
		rtw_glue_mac(g, r.mac);
		r.up = 1;
		ReleaseSRWLockExclusive(&q_lock);
	}
	r.ret = g ? 0 : usb ? -EIO : -ENODEV;
	SetEvent(r.done);
	while (g && cmd != CMD_CLOSE) {
		if (r.gone) {
			WaitForSingleObject(r.wake, INFINITE);
		} else {
			update_led(g);
			if (rtw_glue_poll(g, 20, r.wake)) {
				r.gone = 1;
				stop_sending(g);
			}
		}
		ResetEvent(r.wake);	/* before looking, so nothing is missed */
		if (!r.gone)
			send_queued(g);
		cmd = InterlockedExchange(&r.cmd, CMD_NONE);
		if (cmd == CMD_NONE || cmd == CMD_CLOSE)
			continue;
		r.ret = r.gone ? -ENODEV : run_command(g, cmd);
		SetEvent(r.done);
	}
	if (g) {
		stop_sending(g);
		rtw_glue_stop(g);
	}
	usb_dev_close(usb);
	InterlockedExchange(&radio_tid, 0);
	return 0;
}

static int command(enum cmd cmd, int arg, const uint8_t *data, size_t len)
{
	int ret = -ENODEV;

	if (on_radio_thread())
		return -EDEADLK;	/* from a callback: it would wait for itself */
	AcquireSRWLockExclusive(&cmd_lock);
	if (r.thread) {
		r.arg = arg;
		r.data = data;
		r.len = len;
		InterlockedExchange(&r.cmd, cmd);
		SetEvent(r.wake);
		WaitForSingleObject(r.done, INFINITE);
		ret = r.ret;
	}
	ReleaseSRWLockExclusive(&cmd_lock);
	return ret;
}

/* Under cmd_lock. The thread has been told to end, or never started. */
static void cleanup(void)
{
	if (r.thread) {
		WaitForSingleObject(r.thread, INFINITE);
		CloseHandle(r.thread);
	}
	if (r.wake)
		CloseHandle(r.wake);
	if (r.done)
		CloseHandle(r.done);
	AcquireSRWLockExclusive(&q_lock);
	ZeroMemory(&r, sizeof(r));
	ReleaseSRWLockExclusive(&q_lock);
}

int radio_open(const char *firmware, const struct radio_cb *cb, void *ctx)
{
	int ret = -ENOMEM;

	if (!firmware || !cb)
		return -EINVAL;
	if (on_radio_thread())
		return -EDEADLK;
	AcquireSRWLockExclusive(&cmd_lock);
	if (r.thread) {
		ReleaseSRWLockExclusive(&cmd_lock);
		return -EBUSY;
	}
	shim_firmware_path = firmware;
	r.cb = *cb;
	r.ctx = ctx;
	r.tx_tail = &r.tx_head;
	r.wake = CreateEventW(NULL, TRUE, FALSE, NULL);	/* manual reset: polled in two places */
	r.done = CreateEventW(NULL, FALSE, FALSE, NULL);
	if (r.wake && r.done)
		r.thread = CreateThread(NULL, 0, radio_thread, NULL, 0, NULL);
	if (r.thread) {
		WaitForSingleObject(r.done, INFINITE);
		ret = r.ret;
	}
	if (ret)
		cleanup();
	ReleaseSRWLockExclusive(&cmd_lock);
	return ret;
}

int radio_get_mac(uint8_t mac[6])
{
	int up;

	AcquireSRWLockExclusive(&q_lock);
	up = r.up;
	if (up)
		memcpy(mac, r.mac, 6);
	ReleaseSRWLockExclusive(&q_lock);
	return up ? 0 : -ENODEV;
}

int radio_set_channel(int channel)
{
	return command(CMD_CHANNEL, channel, NULL, 0);
}

int radio_set_led(enum radio_led led)
{
	int up;

	if ((int)led < RADIO_LED_OFF || led > RADIO_LED_ERROR)
		return -EINVAL;
	AcquireSRWLockExclusive(&q_lock);
	up = r.up;
	if (up)
		InterlockedExchange(&r.led, led);
	ReleaseSRWLockExclusive(&q_lock);
	return up ? 0 : -ENODEV;
}

int radio_set_bssid(const uint8_t bssid[6])
{
	return command(CMD_BSSID, 0, bssid, 6);
}

int radio_set_beacon(const uint8_t *frame, size_t len, int interval_tu)
{
	return command(CMD_BEACON, interval_tu, frame, len);
}

int radio_tx(const uint8_t *frame, size_t len, uint32_t cookie)
{
	struct tx_node *n;
	int ret = 0;

	if (!frame || len < FRAME_MIN || len > FRAME_MAX)
		return -EINVAL;
	n = malloc(sizeof(*n) + len);
	if (!n)
		return -ENOMEM;
	n->next = NULL;
	n->cookie = cookie;
	n->len = len;
	memcpy(n->frame, frame, len);
	AcquireSRWLockExclusive(&q_lock);
	if (!r.up) {
		ret = -ENODEV;
	} else if (r.tx_count >= TX_QUEUE_MAX) {
		ret = -EAGAIN;
	} else {
		*r.tx_tail = n;
		r.tx_tail = &n->next;
		r.tx_count++;
		SetEvent(r.wake);	/* under the lock: `up` keeps the handle open */
	}
	ReleaseSRWLockExclusive(&q_lock);
	if (ret)
		free(n);
	return ret;
}

void radio_close(void)
{
	if (on_radio_thread())
		return;		/* from a callback: it would wait for itself */
	AcquireSRWLockExclusive(&cmd_lock);
	if (r.thread) {
		InterlockedExchange(&r.cmd, CMD_CLOSE);
		SetEvent(r.wake);
		cleanup();
	}
	ReleaseSRWLockExclusive(&cmd_lock);
}
