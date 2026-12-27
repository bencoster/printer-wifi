/* SPDX-License-Identifier: BSD-3-Clause
 * An access point over radio.h: hands Wi-Fi details to one device by WPS push
 * button and, if asked to stay, is the private network that devices join.
 *
 * Two uses of WPS: give the device this network's own details, or (home_ssid set) the
 * details of the home network, and then only to a device that says it is of the
 * make the user named.
 * That claim can be faked, so show the user who received them. */
#ifndef PRINTERWIFI_WPS_AP_H
#define PRINTERWIFI_WPS_AP_H
#include <stdint.h>

enum wps_ap_event {
	WPS_AP_OPEN,		/* the 2-minute window is open: press the printer's button */
	WPS_AP_JOINING,		/* a device has started; who is its address */
	WPS_AP_DEVICE,		/* it has said what it is; who is maker, model and name */
	WPS_AP_REFUSED,		/* turned away: not the named make, or another device already has them */
	WPS_AP_ATTEMPT_FAILED,	/* that try failed; the window is still open */
	/* only with stay; who starts with the device's address */
	WPS_AP_CLOSED,		/* the WPS window has closed; who is the device that got details, or empty */
	WPS_AP_WRONG_PASSWORD,
	WPS_AP_JOINED,
	WPS_AP_ADDRESS,		/* it was given an address; who: address, IP address, name */
	WPS_AP_LEFT,		/* who: address and why */
	WPS_AP_ON_AIR,		/* the network can be seen and joined */
	WPS_AP_PRINTER,		/* a joined device is a printer; who: address, IP address, name */
	WPS_AP_STATUS,		/* a Canon's state has changed; who: address, then as canon_status() */
};

enum wps_ap_result {
	WPS_AP_DONE,		/* a device took the details */
	WPS_AP_TIMEOUT,		/* nobody did within the window */
	WPS_AP_OVERLAP,		/* two devices pressed at once; wait 2 minutes and retry */
	WPS_AP_STOPPED,		/* wps_ap_stop() */
	WPS_AP_RADIO,		/* the adapter is missing, failed or was unplugged */
	WPS_AP_BAD_CONFIG,
};

struct wps_ap_config {
	const char *firmware;
	const char *ssid, *passphrase;		/* this network: 1-32 bytes, 8-63 characters */
	const char *home_ssid, *home_passphrase;	/* or NULL */
	int channel;				/* 1-13 */
	int window_sec;				/* 0 means 120, the most WPS allows; -1, with stay: no WPS */
	int stay;				/* let devices join, until wps_ap_stop() */
	int verbose;				/* protocol log on stdout, without keys */
	void (*event)(void *ctx, enum wps_ap_event ev, const char *who);	/* may be NULL */
	void *ctx;
	/* Required with home_ssid: a word in the name of the printer's maker, such as
	 * "Canon". Only a device that says it was made by them gets the details. */
	const char *home_maker;
};

/* Opens the radio, runs until there is a result, closes the radio. One at a
 * time per process. device (128 bytes, may be NULL) gets who was sent the details. If
 * it is set and the result is not DONE, that device never confirmed them. */
enum wps_ap_result wps_ap_run(const struct wps_ap_config *cfg, char *device);
/* Ends wps_ap_run() early, from any thread. */
void wps_ap_stop(void);
/* With stay: opens the push-button window (again) for 2 minutes, from any thread.
 * Does nothing while one is open. */
void wps_ap_open_window(void);
#endif
