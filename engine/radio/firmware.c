/* SPDX-License-Identifier: BSD-3-Clause
 * Loads the adapter firmware for the driver, only if it is the expected file. */
#include <windows.h>
#include <bcrypt.h>
#undef min
#undef max
#include "kernel.h"

const char *shim_firmware_path;

static const u8 want[32] = {	/* rtw8821a_fw.bin, linux-firmware */
	0x46, 0x93, 0xec, 0xe6, 0x55, 0x04, 0x4d, 0x96, 0xf8, 0x1b, 0xd3, 0xf3, 0xe8, 0xdb, 0x14, 0xdc,
	0x35, 0x2b, 0x49, 0x32, 0x19, 0xc4, 0xfd, 0x0a, 0x75, 0x78, 0x8a, 0x6f, 0xbd, 0x9e, 0xac, 0x3c,
};

static struct firmware *load(const char *path)
{
	struct firmware *fw = calloc(1, sizeof(*fw));
	u8 *data = malloc(65536), got[32];
	FILE *f = path ? fopen(path, "rb") : NULL;

	if (fw && data && f) {
		fw->size = fread(data, 1, 65536, f);
		if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, NULL, 0, data, (ULONG)fw->size, got, 32) == 0 &&
		    !memcmp(got, want, 32)) {
			fclose(f);
			fw->data = data;
			return fw;
		}
	}
	if (f)
		fclose(f);
	free(data);
	free(fw);
	return NULL;
}

int request_firmware_nowait(void *mod, bool uevent, const char *name, struct device *dev, gfp_t g,
			    void *ctx, void (*cb)(const struct firmware *, void *))
{
	struct firmware *fw = load(shim_firmware_path);

	(void)mod; (void)uevent; (void)dev; (void)g;
	if (!fw)
		shim_log(0, "firmware %s is missing or is not the expected file\n", name);
	cb(fw, ctx);
	return 0;
}

void release_firmware(const struct firmware *fw)
{
	if (fw)
		free((void *)fw->data);
	free((void *)fw);
}
