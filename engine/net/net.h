/* SPDX-License-Identifier: BSD-3-Clause
 * The private network's own address: hands out addresses (DHCP), answers ARP
 * and ping, and refuses name lookups (DNS). Only packets in and out; no radio, no clock, no threads. */
#ifndef PRINTERWIFI_NET_H
#define PRINTERWIFI_NET_H
#include <stddef.h>
#include <stdint.h>

#define NET_LEASES 32
#define NET_REPLY_MAX 1500
#define NET_ARP 0x0806
#define NET_IPV4 0x0800

struct net {
	uint8_t mac[6];
	uint8_t ip[4];		/* ours; devices get .10 and up of the same /24 */
	struct net_lease {
		int state;	/* 0 free, 1 offered, 2 given, 3 in use by someone else */
		uint8_t mac[6];
		char name[33];	/* what the device calls itself, printable */
		unsigned long used;	/* larger is more recent */
	} lease[NET_LEASES];
	unsigned long uses;
};

void net_init(struct net *n, const uint8_t mac[6]);
/* Handles a packet that was sent to us or to everyone. type is NET_ARP or
 * NET_IPV4. Returns the length of a reply of the same type for that device, or 0.
 * *given is set to the lease when this confirmed an address, or showed that the
 * device already uses one, else to NULL. */
size_t net_input(struct net *n, const uint8_t from[6], uint16_t type, const uint8_t *p, size_t len,
		 uint8_t reply[NET_REPLY_MAX], const struct net_lease **given);
void net_lease_ip(const struct net *n, const struct net_lease *l, uint8_t ip[4]);
/* 1 for a message to a DHCP server. These go to us, not to the other devices. */
int net_is_dhcp_request(uint16_t type, const uint8_t *p, size_t len);
/* For whole IPv4 packets that are not fragments: the header's length, else 0. *len
 * becomes the packet's own length. */
size_t net_ip_header(const uint8_t *p, size_t *len);
/* Puts IPv4 and UDP headers in front of the len bytes at p + 28. */
size_t net_udp_build(uint8_t *p, size_t len, const uint8_t src[4], unsigned from, const uint8_t dst[4], unsigned to);
#endif
