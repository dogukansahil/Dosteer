/* SPDX-License-Identifier: GPL-3.0-only */
#include "utf8.h"

int utf8_decode(const char **p)
{
    const unsigned char *s = (const unsigned char *)*p;
    unsigned c = s[0];
    unsigned cp;
    int extra, i;
    if (c < 0x80) { *p += 1; return (int)c; }
    if (c >= 0xC2 && c <= 0xDF) { cp = c & 0x1Fu; extra = 1; }
    else if (c >= 0xE0 && c <= 0xEF) { cp = c & 0x0Fu; extra = 2; }
    else if (c >= 0xF0 && c <= 0xF4) { cp = c & 0x07u; extra = 3; }
    else { *p += 1; return -1; }
    for (i = 1; i <= extra; i++) {
        if ((s[i] & 0xC0u) != 0x80u) { *p += 1; return -1; }
        cp = (cp << 6) | (s[i] & 0x3Fu);
    }
    if ((extra == 2 && cp < 0x800u) || (extra == 3 && (cp < 0x10000u || cp > 0x10FFFFu))
        || (cp >= 0xD800u && cp <= 0xDFFFu)) {
        *p += 1;
        return -1;
    }
    *p += extra + 1;
    return (int)cp;
}

int utf8_encode(unsigned cp, char *out)
{
    if (cp < 0x80u) { out[0] = (char)cp; return 1; }
    if (cp < 0x800u) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp < 0x10000u) {
        if (cp >= 0xD800u && cp <= 0xDFFFu) return 0;
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    if (cp <= 0x10FFFFu) {
        out[0] = (char)(0xF0u | (cp >> 18));
        out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[3] = (char)(0x80u | (cp & 0x3Fu));
        return 4;
    }
    return 0;
}

int cu_lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

int cu_ieq(const char *a, const char *b)
{
    while (*a && *b) {
        if (cu_lower((unsigned char)*a) != cu_lower((unsigned char)*b)) return 0;
        a++; b++;
    }
    return *a == *b;
}
