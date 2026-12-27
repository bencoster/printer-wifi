/* SPDX-License-Identifier: BSD-3-Clause */
#include <windows.h>
#include <bcrypt.h>
#include <dpapi.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "own_key.h"

static const char set[33] = "abcdefghijkmnpqrstuvwxyz23456789";

int own_key_random(char out[OWN_KEY_LEN + 1])
{
	uint8_t b[OWN_KEY_LEN];

	if (BCryptGenRandom(NULL, b, sizeof(b), BCRYPT_USE_SYSTEM_PREFERRED_RNG))
		return -1;
	for (int i = 0; i < OWN_KEY_LEN; i++)
		out[i] = set[b[i] % 32];
	out[OWN_KEY_LEN] = '\0';
	SecureZeroMemory(b, sizeof(b));
	return 0;
}

static int decrypt(uint8_t *enc, size_t n, char *out)
{
	DATA_BLOB in = { (DWORD)n, enc }, plain;
	int ok;

	if (!CryptUnprotectData(&in, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &plain))
		return -1;
	ok = plain.cbData == OWN_KEY_LEN;
	for (DWORD i = 0; ok && i < OWN_KEY_LEN; i++)
		ok = plain.pbData[i] && strchr(set, plain.pbData[i]);
	if (ok) {
		memcpy(out, plain.pbData, OWN_KEY_LEN);
		out[OWN_KEY_LEN] = '\0';
	}
	SecureZeroMemory(plain.pbData, plain.cbData);
	LocalFree(plain.pbData);
	return ok ? 0 : -1;
}

int own_key_load(const char *file, char out[OWN_KEY_LEN + 1])
{
	uint8_t enc[2048];
	DATA_BLOB in = { OWN_KEY_LEN, (BYTE *)out }, blob;
	size_t n;
	int ok;
	FILE *f = fopen(file, "rb");

	if (f) {
		n = fread(enc, 1, sizeof(enc), f);
		fclose(f);
		return decrypt(enc, n, out);	/* a damaged file is reported, not replaced */
	}
	if (GetFileAttributesA(file) != INVALID_FILE_ATTRIBUTES || own_key_random(out))
		return -1;
	if (!CryptProtectData(&in, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &blob))
		return -1;
	f = fopen(file, "wb");
	ok = f && fwrite(blob.pbData, 1, blob.cbData, f) == blob.cbData;
	if (f && fclose(f))
		ok = 0;
	LocalFree(blob.pbData);
	if (!ok)
		remove(file);
	return ok ? 0 : -1;
}
