/* SPDX-License-Identifier: BSD-3-Clause */
#include <stdio.h>
#include <string.h>
#include "canon.h"
#include "net.h"

#define PORT 8611
#define HEAD 16		/* "BJNP", kind, command, error (2), number (2), session (2), length (4) */
#define GET_STATUS 0x20

static unsigned get16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

size_t canon_ask(const uint8_t from[4], const uint8_t to[4], uint8_t out[CANON_ASK])
{
	memset(out, 0, CANON_ASK);
	memcpy(out + 28, "BJNP\1", 5);
	out[33] = GET_STATUS;
	out[37] = 1;
	return net_udp_build(out, HEAD, from, PORT, to, PORT);
}

/* Appends what is between `before` and the character `end` as one word. */
static size_t word(const uint8_t *d, size_t len, const char *before, char end, size_t max, char *out)
{
	size_t b = strlen(before), n = 0;

	for (size_t i = 0; i + b < len; i++) {
		if (memcmp(d + i, before, b))
			continue;
		for (i += b; i < len && d[i] != (uint8_t)end && n < max; i++)
			out[n++] = d[i] > 32 && d[i] < 127 ? (char)d[i] : '_';
		break;
	}
	if (!n)
		out[n++] = '-';
	return n;
}

int canon_status(const uint8_t *p, size_t len, char out[CANON_STATUS])
{
	size_t h = net_ip_header(p, &len), n;
	const uint8_t *d = p + h + 8;
	char call[21], *code;		/* "4,01,2103"; without an error "4,00,NO" */

	if (!h || p[9] != 17 || len < h + 8 + HEAD || get16(p + h) != PORT)
		return 0;
	if (memcmp(d, "BJNP", 4) || d[5] != GET_STATUS || get16(d + 6))
		return 0;
	d += HEAD;
	len -= h + 8 + HEAD;
	n = word(d, len, "<ivec:status>", '<', 20, out);
	out[n++] = ' ';
	n += word(d, len, "<ivec:status_detail>", '<', 60, out + n);
	out[n++] = ' ';
	n += word(d, len, "DWS:", ';', 30, out + n);
	out[n++] = ' ';
	n += word(d, len, "CIR:", ';', 80, out + n);
	out[n++] = ' ';
	call[word(d, len, "DOC:", ';', sizeof(call) - 1, call)] = '\0';
	code = strrchr(call, ',');
	snprintf(out + n, 9, "%s", code && code[1] && strcmp(code, ",NO") ? code + 1 : "-");
	return strcmp(out, "- - - - -") != 0;
}
