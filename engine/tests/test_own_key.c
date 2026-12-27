/* SPDX-License-Identifier: BSD-3-Clause */
#include <stdio.h>
#include <string.h>
#include "../tools/own_key.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

int main(void)
{
	const char *file = "own_key.tmp";
	char a[21] = "", b[21] = "", raw[2048];
	size_t n;
	FILE *f;

	remove(file);
	CHECK(!own_key_load(file, a) && strlen(a) == 20);
	CHECK(!own_key_load(file, b) && !strcmp(a, b));		/* kept */
	f = fopen(file, "rb");
	n = fread(raw, 1, sizeof(raw), f);
	fclose(f);
	for (size_t i = 0; i + 20 <= n; i++)
		CHECK(memcmp(raw + i, a, 20));			/* but not readable */
	raw[n / 2] ^= 1;
	f = fopen(file, "wb");
	fwrite(raw, 1, n, f);
	fclose(f);
	CHECK(own_key_load(file, b));				/* damaged */
	f = fopen(file, "rb");
	CHECK(fread(b, 1, 1, f) == 1);				/* and still there */
	fclose(f);
	remove(file);
	CHECK(own_key_load("no/such/folder/key", b));
	CHECK(!own_key_random(b) && strcmp(a, b));
	if (!failures)
		printf("all checks passed\n");
	return failures != 0;
}
