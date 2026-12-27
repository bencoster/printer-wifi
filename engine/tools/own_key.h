/* SPDX-License-Identifier: BSD-3-Clause
 * The private network's password. */
#ifndef PRINTERWIFI_OWN_KEY_H
#define PRINTERWIFI_OWN_KEY_H
#define OWN_KEY_LEN 20
/* 20 letters and digits, about 100 bits. 0 on success. */
int own_key_random(char out[OWN_KEY_LEN + 1]);
/* Reads the password kept in file, or makes one and keeps it there, encrypted so
 * that only this Windows user on this PC can read it. 0 on success. */
int own_key_load(const char *file, char out[OWN_KEY_LEN + 1]);
#endif
