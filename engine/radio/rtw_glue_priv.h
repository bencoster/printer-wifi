/* SPDX-License-Identifier: BSD-3-Clause
 * State shared by rtw_glue.c (start, receive) and rtw_ap.c (transmit, beacon). */
#ifndef PRINTERWIFI_RTW_GLUE_PRIV_H
#define PRINTERWIFI_RTW_GLUE_PRIV_H
#include "main.h"
#include "usb.h"
#include "rtw_glue.h"

#define TX_PENDING 64	/* the report's sequence number has 6 bits */
#define BEACON_MAX 512
#define TX_REPORT_LEN 7	/* bytes of a delivery report that we read */

/* A sent frame whose delivery report has not come back yet. Its index is the
 * sequence number the report will carry. */
struct tx_wait {
	int waiting;		/* the caller has not had its answer */
	int reserved;		/* a report with this number may still arrive */
	u32 cookie;
	unsigned long sent;
};

struct rtw_glue {
	struct usb_dev *usb;
	struct reg_io io;
	struct radio_cb cb;
	void *cb_ctx;
	struct ieee80211_hw hw;
	struct wiphy wiphy;
	struct device dev;
	struct usb_device udev;
	struct rtw_dev *rtwdev;
	unsigned io_errors;
	int core_ready, running, ap_on;
	u8 bssid[6];
	u8 beacon[BEACON_MAX];
	struct ieee80211_vif *vif;
	struct tx_wait wait[TX_PENDING];
	unsigned next_sn;
};

static inline struct rtw_glue *to_glue(struct rtw_dev *rtwdev)
{
	return container_of(rtwdev->hw, struct rtw_glue, hw);
}

/* rtw_ap.c */
int ap_init(struct rtw_glue *g);
void ap_free(struct rtw_glue *g);
void ap_tx_expire(struct rtw_glue *g);
/* The firmware's delivery report, without its two-byte header. */
void ap_tx_report(struct rtw_glue *g, const u8 *p, size_t len);
int op_write_data_rsvd_page(struct rtw_dev *rtwdev, u8 *buf, u32 size);
int op_write_data_h2c(struct rtw_dev *rtwdev, u8 *buf, u32 size);
#endif
