/* SPDX-License-Identifier: BSD-3-Clause
 * One USB read holds several received packets, each with a 24-byte descriptor.
 * Find them without ever trusting a length field past the end of the read. */
#ifndef PRINTERWIFI_RX_SPLIT_H
#define PRINTERWIFI_RX_SPLIT_H
#include <stddef.h>
#include <stdint.h>

#define RX_DESC_SIZE 24

struct rx_item {
	const uint8_t *desc;	/* descriptor, then PHY status, then the packet */
	size_t offset;		/* descriptor start -> packet */
	size_t len;		/* packet length, FCS included */
	int is_c2h;		/* message from the firmware, not a frame */
};

/* Returns the number of items passed to fn. */
int rx_split(const uint8_t *buf, size_t len, void (*fn)(void *ctx, const struct rx_item *it), void *ctx);
#endif
