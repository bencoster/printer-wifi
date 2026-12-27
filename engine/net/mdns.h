/* SPDX-License-Identifier: BSD-3-Clause
 * Asks a device whether it is a printer (multicast DNS, service _ipp._tcp). */
#ifndef PRINTERWIFI_MDNS_H
#define PRINTERWIFI_MDNS_H
#include <stddef.h>
#include <stdint.h>

#define MDNS_NAME 64
/* Builds the question as an IPv4 packet from ip. out needs 128 bytes. */
size_t mdns_ask(const uint8_t ip[4], uint8_t *out);
/* 1 if this IPv4 packet is a printer's answer; name gets what it calls itself. */
int mdns_is_printer(const uint8_t *p, size_t len, char name[MDNS_NAME]);
#endif
