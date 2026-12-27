/* SPDX-License-Identifier: BSD-3-Clause
 * Included before every hostapd file (see CMakeLists.txt): which parts to
 * build, and what its Windows support lacks with a current compiler. */
#ifndef PRINTERWIFI_HOSTAP_CONFIG_H
#define PRINTERWIFI_HOSTAP_CONFIG_H

#define CONFIG_NATIVE_WINDOWS
#define CONFIG_WPS
#define EAP_SERVER
#define EAP_SERVER_IDENTITY
#define EAP_SERVER_WSC
#define CONFIG_CRYPTO_INTERNAL
#define CONFIG_INTERNAL_LIBTOMMATH
#define CONFIG_SHA256
#define CONFIG_NO_RADIUS
#define CONFIG_NO_RANDOM_POOL	/* use Windows' generator directly */

#include <io.h>
#include <stddef.h>
typedef ptrdiff_t ssize_t;
#endif
