/* SPDX-License-Identifier: BSD-3-Clause
 * Asks a Canon printer for its state and ink, with BJNP on UDP port 8611: what
 * Canon's own programs use. The question changes nothing in the printer. */
#ifndef PRINTERWIFI_CANON_H
#define PRINTERWIFI_CANON_H
#include <stddef.h>
#include <stdint.h>

#define CANON_ASK 44
#define CANON_STATUS 220
/* Builds the question as an IPv4 packet. */
size_t canon_ask(const uint8_t from[4], const uint8_t to[4], uint8_t out[CANON_ASK]);
/* 1 if this IPv4 packet is the answer. out gets five words, "-" where the
 * printer says nothing: state, detail, warning codes, ink levels and the support
 * code of an error, such as "stopped AttentionRequired NO BK=090,C=100 2103". */
int canon_status(const uint8_t *p, size_t len, char out[CANON_STATUS]);
#endif
