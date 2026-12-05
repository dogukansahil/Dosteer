/* SPDX-License-Identifier: GPL-3.0-only */
/* Tiny UTF-8 helpers and ASCII string helpers (private to src/core). */
#ifndef UTF8_H
#define UTF8_H

#include <stddef.h>

/* Decodes one code point at *p and advances *p. Returns -1 for an invalid
 * sequence (and advances by one byte). Must not be called at the terminator. */
int utf8_decode(const char **p);

/* Encodes cp into out (at least 4 bytes). Returns the byte count (0 if cp is
 * not encodable). Does not write a terminator. */
int utf8_encode(unsigned cp, char *out);

/* ASCII-only helpers, independent of the C locale. */
int  cu_lower(int c);
int  cu_ieq(const char *a, const char *b);

#endif
