/* SPDX-License-Identifier: BSD-3-Clause
 * Joins the unmodified rtw88 driver to our USB layer. One thread only. */
#ifndef PRINTERWIFI_RTW_GLUE_H
#define PRINTERWIFI_RTW_GLUE_H
#include "../include/radio.h"
#include "../usb/usb_dev.h"

struct rtw_glue;

/* Loads the firmware and starts the radio on channel 1. NULL on failure. */
struct rtw_glue *rtw_glue_start(struct usb_dev *usb, const struct radio_cb *cb, void *ctx);
void rtw_glue_mac(struct rtw_glue *g, uint8_t mac[6]);
int rtw_glue_set_channel(struct rtw_glue *g, int channel);
void rtw_glue_led(struct rtw_glue *g, int on);
int rtw_glue_set_bssid(struct rtw_glue *g, const uint8_t bssid[6]);
/* Start or update the beacon; NULL stops it. */
int rtw_glue_set_beacon(struct rtw_glue *g, const uint8_t *frame, size_t len, int interval_tu);
/* How many more frames can wait for their report now. */
int rtw_glue_tx_room(struct rtw_glue *g);
int rtw_glue_tx(struct rtw_glue *g, const uint8_t *frame, size_t len, uint32_t cookie);
/* Answer "not acknowledged" for every frame still waiting for its report. */
void rtw_glue_tx_abort(struct rtw_glue *g);
/* Receive and run the driver's background work. -1 when the adapter is gone. */
int rtw_glue_poll(struct rtw_glue *g, unsigned timeout_ms, void *wake);
void rtw_glue_stop(struct rtw_glue *g);
#endif
