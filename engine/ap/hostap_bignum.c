/* SPDX-License-Identifier: BSD-3-Clause
 * hostapd's big numbers use 60-bit digits in a long when __x86_64__ is set, but
 * a Windows long has 32 bits. Without it they use 28-bit digits, which fit. The
 * headers come first because the system ones do need __x86_64__. */
#include "includes.h"
#include "common.h"
#include "bignum.h"
#undef __x86_64__
#include "tls/bignum.c"
