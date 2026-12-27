/* SPDX-License-Identifier: BSD-3-Clause
 * hostapd's own crypto as built here, against published vectors. */
#include "includes.h"
#include "common.h"
#include "crypto/sha256.h"
#include "crypto/sha1.h"
#include "crypto/aes_wrap.h"
#include "crypto/dh_group5.h"
#include "crypto/random.h"
#include "crypto/crypto.h"
#include "common/eapol_common.h"
#include "common/ieee802_11_defs.h"
#include "eap_common/eap_defs.h"
#include "wpabuf.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static int is(const u8 *got, const char *hex, size_t n)
{
	u8 want[64];

	return hexstr2bin(hex, want, n) == 0 && !memcmp(got, want, n);
}

struct ieee80211_hdr;
u8 *ccmp_decrypt(const u8 *tk, const struct ieee80211_hdr *hdr, const u8 *a1, const u8 *a2, const u8 *a3,
		 const u8 *data, size_t data_len, size_t *decrypted_len);
u8 *ccmp_encrypt(const u8 *tk, u8 *frame, size_t len, size_t hdrlen, const u8 *qos, const u8 *a1, const u8 *a2,
		 const u8 *a3, const u8 *pn, int keyid, size_t *encrypted_len);

/* The CCMP example in IEEE 802.11, annex M. */
static void test_ccmp(void)
{
	static const u8 tk[16] = { 0xc9, 0x7c, 0x1f, 0x67, 0xce, 0x37, 0x11, 0x85, 0x51, 0x4a, 0x8a, 0x19, 0xf2, 0xbd, 0xd5, 0x2f };
	static const u8 pn[6] = { 0xb5, 0x03, 0x97, 0x76, 0xe7, 0x0c };
	u8 f[44] = { 0x08, 0x48, 0xc3, 0x2c, 0x0f, 0xd2, 0xe1, 0x28, 0xa5, 0x7c, 0x50, 0x30, 0xf1, 0x84, 0x44, 0x08, 0xab, 0xae,
		     0xa5, 0xb8, 0xfc, 0xba, 0x80, 0x33, 0xf8, 0xba, 0x1a, 0x55, 0xd0, 0x2f, 0x85, 0xae, 0x96, 0x7b, 0xb6, 0x2f,
		     0xb6, 0xcd, 0xa8, 0xeb, 0x7e, 0x78, 0xa0, 0x50 };
	size_t n = 0, m = 0;
	u8 *e = ccmp_encrypt(tk, f, sizeof(f), 24, NULL, NULL, NULL, NULL, pn, 0, &n), *d;

	CHECK(e && n == 60);
	CHECK(is(e + 24, "0ce700207697" "03b5" "f3d0a2fe9a3dbf2342a643e43246e80c3c04d019" "7845ce0b16f97623", 36));
	d = ccmp_decrypt(tk, (const struct ieee80211_hdr *)e, NULL, NULL, NULL, e + 24, 36, &m);
	CHECK(d && m == 20 && !memcmp(d, f + 24, 20));
	free(d);
	e[40] ^= 1;
	CHECK(!ccmp_decrypt(tk, (const struct ieee80211_hdr *)e, NULL, NULL, NULL, e + 24, 36, &m));
	free(e);
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);	/* keep messages if something aborts */
	const u8 *addr[1] = { (const u8 *)"what do ya want for nothing?" };
	size_t len[1] = { 28 };
	u8 out[64], kek[16], data[16];
	struct wpabuf *pub[2] = { 0 }, *priv[2] = { 0 }, *a, *b;
	void *dh[2];

	/* RFC 4231 test case 2 */
	hmac_sha256_vector((const u8 *)"Jefe", 4, 1, addr, len, out);
	CHECK(is(out, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", 32));
	/* IEEE 802.11i annex H.4 */
	CHECK(pbkdf2_sha1("password", (const u8 *)"IEEE", 4, 4096, out, 32) == 0);
	CHECK(is(out, "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e", 32));
	/* RFC 3394 4.1 */
	hexstr2bin("000102030405060708090a0b0c0d0e0f", kek, 16);
	hexstr2bin("00112233445566778899aabbccddeeff", data, 16);
	CHECK(aes_wrap(kek, 16, 2, data, out) == 0);
	CHECK(is(out, "1fa68b0a8112b447aef34bd8fb5a7b829d3e862371d2cfe5", 24));
	/* 3^(2^64 + 5) mod (2^127 - 1): needs correct digit sizes */
	{
		u8 g = 3, e[9] = { 1, 0, 0, 0, 0, 0, 0, 0, 5 }, m[16], r[16] = { 0 };
		size_t rl = 16;

		memset(m, 0xff, 16);
		m[0] = 0x7f;
		CHECK(crypto_mod_exp(&g, 1, e, 9, m, 16, r, &rl) == 0 && rl == 16);
		CHECK(is(r, "2618ea9c970cd752e4ec450bac8a5878", 16));
	}
	/* both sides of the WPS key agreement reach the same secret */
	for (int i = 0; i < 2; i++)
		dh[i] = dh5_init(&priv[i], &pub[i]);
	CHECK(dh[0] && dh[1] && wpabuf_len(pub[0]) == 192 && memcmp(wpabuf_head(pub[0]), wpabuf_head(pub[1]), 192));
	a = dh5_derive_shared(dh[0], pub[1], priv[0]);
	b = dh5_derive_shared(dh[1], pub[0], priv[1]);
	CHECK(a && b && wpabuf_len(a) == wpabuf_len(b) && !memcmp(wpabuf_head(a), wpabuf_head(b), wpabuf_len(a)));
	/* layouts that depend on the compiler's packing rules */
	CHECK(sizeof(struct eap_hdr) == 4 && sizeof(struct ieee802_1x_hdr) == 4);
	CHECK(offsetof(struct ieee80211_mgmt, u.assoc_req.variable) == 28);
	test_ccmp();
	if (!failures)
		printf("all checks passed\n");
	return failures != 0;
}
