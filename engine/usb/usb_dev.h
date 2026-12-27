/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef PRINTERWIFI_USB_DEV_H
#define PRINTERWIFI_USB_DEV_H
#include "../radio/reg_io.h"

/* Interface GUID that driverctl registers for the adapter. */
#define PRINTERWIFI_IFACE_GUID_STR L"{5A0E0A4B-3F0C-4C0B-9C61-7E6C0B7D4E21}"

struct usb_dev;

/* Returns NULL on failure, with the Windows error in *err. */
struct usb_dev *usb_dev_open(unsigned long *err);
void usb_dev_close(struct usb_dev *d);
void usb_dev_reg_io(struct usb_dev *d, struct reg_io *io);
/* 1 when the link is USB 2 high speed. */
int usb_dev_is_high_speed(struct usb_dev *d);
/* Bulk endpoints: fills in[1] and up to 4 out addresses, returns the out count. */
int usb_dev_bulk_pipes(struct usb_dev *d, uint8_t *in, uint8_t out[4]);

/* Send one transfer and wait for it, at most 500 ms. */
int usb_bulk_write(struct usb_dev *d, uint8_t pipe, const uint8_t *buf, size_t len);

/* Receive: several overlapped reads stay queued on the bulk-in endpoint. */
typedef void (*usb_rx_fn)(void *ctx, const uint8_t *buf, size_t len);
int usb_rx_start(struct usb_dev *d, uint8_t pipe);
/* Wait up to timeout_ms for data or for `wake`; deliver every finished read.
 * Returns the number delivered, or -1 when the adapter is gone. */
int usb_rx_poll(struct usb_dev *d, unsigned timeout_ms, void *wake, usb_rx_fn fn, void *ctx);
void usb_rx_stop(struct usb_dev *d);

int usb_dev_print_pipes(struct usb_dev *d);
#endif
