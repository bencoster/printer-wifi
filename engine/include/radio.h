/* SPDX-License-Identifier: BSD-3-Clause
 * The only interface between ap/ + mac/ and radio/. See docs/design.md.
 *
 * Functions return 0 on success and a negative value on failure.
 * Callbacks run on the radio's own thread: copy the data and do not block. From
 * one, call only radio_tx(), radio_set_led() and radio_get_mac(); the others are
 * refused. Frame pointers are valid only for the call. Any other thread may call
 * any function at any time. When the adapter is unplugged everything returns
 * -ENODEV until radio_close() and a new radio_open().
 */
#ifndef PRINTERWIFI_RADIO_H
#define PRINTERWIFI_RADIO_H
#include <stddef.h>
#include <stdint.h>

struct radio_cb {
	void (*rx)(void *ctx, const uint8_t *frame, size_t len, int rssi_dbm);
	void (*tx_status)(void *ctx, uint32_t cookie, int acked);
};

/* What the adapter's one-colour light shows. */
enum radio_led {
	RADIO_LED_OFF,
	RADIO_LED_WAITING,	/* network is up, no printer yet */
	RADIO_LED_JOINING,	/* WPS or the handshake is running */
	RADIO_LED_JOINED,
	RADIO_LED_PRINTING,	/* print data is moving */
	RADIO_LED_ERROR,
};

/* firmware: path of rtw8821a_fw.bin; any other file is refused. */
int  radio_open(const char *firmware, const struct radio_cb *cb, void *ctx);
int  radio_get_mac(uint8_t mac[6]);
int  radio_set_channel(int channel);            /* 1-13, 20 MHz */
int  radio_set_bssid(const uint8_t bssid[6]);
int  radio_set_beacon(const uint8_t *frame, size_t len, int interval_tu); /* NULL stops it */
/* Queues an 802.11 frame, no FCS. If it returns 0, tx_status follows exactly
 * once, at the latest during radio_close(). -EAGAIN: 64 frames are waiting. */
int  radio_tx(const uint8_t *frame, size_t len, uint32_t cookie);
int  radio_set_led(enum radio_led led);          /* returns at once; safe in a callback */
void radio_close(void);

#endif
