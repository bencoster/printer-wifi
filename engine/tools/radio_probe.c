/* SPDX-License-Identifier: BSD-3-Clause
 * Milestone M0: read the adapter's own MAC address through WinUSB.
 * usage: radio_probe [aa:bb:cc:dd:ee:ff]   exit 0 only if it matches */
#include <stdio.h>
#include <string.h>
#include "../radio/chip_power.h"
#include "../radio/efuse.h"
#include "../usb/usb_dev.h"

int main(int argc, char **argv)
{
	uint8_t phys[EFUSE_PHYS_SIZE], log[EFUSE_LOG_SIZE];
	const uint8_t *m = log + EFUSE_MAC_OFFSET;
	unsigned long err;
	uint32_t cfg = 0;
	char mac[18];
	struct reg_io io;
	struct usb_dev *d = usb_dev_open(&err);
	int ret;

	if (!d) {
		printf("open failed, Windows error %lu\n", err);
		return 2;
	}
	usb_dev_print_pipes(d);
	usb_dev_reg_io(d, &io);
	if ((ret = reg_read32(&io, 0x00f0, &cfg)) == 0)
		printf("SYS_CFG1 0x%08x\n", cfg);
	if (!ret && (ret = chip_power_on(&io)))
		printf("power on failed: %d\n", ret);
	if (!ret && (ret = efuse_read_physical(&io, phys)))
		printf("efuse read failed: %d\n", ret);
	usb_dev_close(d);
	if (ret)
		return 3;
	if (efuse_decode(phys, log)) {
		printf("efuse data is malformed\n");
		return 4;
	}
	snprintf(mac, sizeof(mac), "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
	printf("chip id 0x%02x%02x, usb id %02x%02x:%02x%02x\nMAC %s\n", log[1], log[0],
	       log[0x101], log[0x100], log[0x103], log[0x102], mac);
	if (argc > 1) {
		int same = !_stricmp(mac, argv[1]);

		printf("%s\n", same ? "MATCH" : "MISMATCH");
		return same ? 0 : 1;
	}
	return 0;
}
