/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdlib.h>
#include <string.h>
#include "predict.h"
#include "utf8.h"

#define COUNT_MAX 1000000000u

typedef struct {
    char     w[PREDICT_WORD_MAX];
    unsigned c;
} entry;

struct predict {
    entry  *e;     /* sorted by w (byte order) */
    size_t  n, cap;
    int     tr;
};

/* ---- case mapping (Latin, Cyrillic basics, Turkish aware) ---- */

static unsigned lower_cp(unsigned c, int tr)
{
    if (c < 0x80) {
        if (c >= 'A' && c <= 'Z') return (tr && c == 'I') ? 0x0131u : c + 32u;
        return c;
    }
    if (c == 0x0130) return 'i';
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 32u;
    if (c >= 0x100 && c <= 0x137) return (c & 1u) ? c : c + 1u;
    if (c >= 0x139 && c <= 0x148) return (c & 1u) ? c + 1u : c;
    if (c >= 0x14A && c <= 0x177) return (c & 1u) ? c : c + 1u;
    if (c == 0x178) return 0xFF;
    if (c >= 0x179 && c <= 0x17E) return (c & 1u) ? c + 1u : c;
    if (c >= 0x410 && c <= 0x42F) return c + 0x20u;
    if (c >= 0x400 && c <= 0x40F) return c + 0x50u;
    return c;
}

static unsigned upper_cp(unsigned c, int tr)
{
    if (c < 0x80) {
        if (c >= 'a' && c <= 'z') return (tr && c == 'i') ? 0x0130u : c - 32u;
        return c;
    }
    if (c == 0x0131) return 'I';
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32u;
    if (c == 0xFF) return 0x178;
    if (c >= 0x100 && c <= 0x137) return (c & 1u) ? c - 1u : c;
    if (c >= 0x139 && c <= 0x148) return (c & 1u) ? c : c - 1u;
    if (c >= 0x14A && c <= 0x177) return (c & 1u) ? c - 1u : c;
    if (c >= 0x179 && c <= 0x17E) return (c & 1u) ? c : c - 1u;
    if (c >= 0x430 && c <= 0x44F) return c - 0x20u;
    if (c >= 0x450 && c <= 0x45F) return c - 0x50u;
    return c;
}

/* Folds in (UTF-8) into out; returns the number of characters, or -1 if the
 * text is invalid, too long for PREDICT_WORD_MAX, or has digits / blanks /
 * control characters. */
static int fold(const predict *p, const char *in, char *out)
{
    size_t len = 0;
    int chars = 0;
    while (*in) {
        int cp = utf8_decode(&in);
        char tmp[4];
        int n;
        if (cp < 0x21 || cp == 0x7F || (cp >= '0' && cp <= '9')) return -1;
        n = utf8_encode(lower_cp((unsigned)cp, p->tr), tmp);
        if (n == 0 || len + (size_t)n >= PREDICT_WORD_MAX) return -1;
        memcpy(out + len, tmp, (size_t)n);
        len += (size_t)n;
        chars++;
    }
    out[len] = '\0';
    return chars;
}

predict *predict_new(const char *lang)
{
    predict *p = (predict *)calloc(1, sizeof *p);
    if (p) p->tr = lang && lang[0] == 't' && lang[1] == 'r' && !lang[2];
    return p;
}

void predict_free(predict *p)
{
    if (!p) return;
    free(p->e);
    free(p);
}

void predict_clear(predict *p)
{
    p->n = 0;
}

/* First index whose word is >= w. */
static size_t lower_bound(const predict *p, const char *w)
{
    size_t lo = 0, hi = p->n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (strcmp(p->e[mid].w, w) < 0) lo = mid + 1; else hi = mid;
    }
    return lo;
}

static void remove_at(predict *p, size_t i)
{
    memmove(p->e + i, p->e + i + 1, (p->n - i - 1) * sizeof(entry));
    p->n--;
}

static void evict_least_used(predict *p)
{
    size_t i, best = 0;
    for (i = 1; i < p->n; i++)
        if (p->e[i].c < p->e[best].c) best = i;
    remove_at(p, best);
}

static int add_word(predict *p, const char *folded, unsigned count)
{
    size_t i = lower_bound(p, folded);
    if (i < p->n && strcmp(p->e[i].w, folded) == 0) {
        unsigned long long t = (unsigned long long)p->e[i].c + count;
        p->e[i].c = t > COUNT_MAX ? COUNT_MAX : (unsigned)t;
        return 1;
    }
    if (p->n >= PREDICT_MAX_WORDS) {
        evict_least_used(p);
        i = lower_bound(p, folded);
    }
    if (p->n == p->cap) {
        size_t ncap = p->cap ? p->cap * 2 : 256;
        entry *ne = (entry *)realloc(p->e, ncap * sizeof(entry));
        if (!ne) return 0;
        p->e = ne;
        p->cap = ncap;
    }
    memmove(p->e + i + 1, p->e + i, (p->n - i) * sizeof(entry));
    memset(&p->e[i], 0, sizeof(entry));
    strcpy(p->e[i].w, folded);
    p->e[i].c = count > COUNT_MAX ? COUNT_MAX : count;
    p->n++;
    return 1;
}

void predict_learn(predict *p, const char *word)
{
    char f[PREDICT_WORD_MAX];
    int chars;
    if (!p || !word) return;
    chars = fold(p, word, f);
    if (chars < 2) return;
    add_word(p, f, 1);
}


int predict_complete(const predict *p, const char *prefix,
                     char out[][PREDICT_WORD_MAX], int max)
{
    char f[PREDICT_WORD_MAX];
    size_t plen, i;
    size_t best[16];
    int nb = 0, k;
    int style = 0;   /* 0 lower, 1 capitalised, 2 all upper */
    if (!p || !prefix || max <= 0) return 0;
    if (max > 16) max = 16;
    {
        /* Case style of the prefix, from the original text. */
        const char *s = prefix;
        int letters = 0, uppers = 0, first_upper = 0, idx = 0;
        while (*s) {
            int cp = utf8_decode(&s);
            unsigned c = cp < 0 ? 0u : (unsigned)cp;
            int up = lower_cp(c, p->tr) != c;
            int lo = upper_cp(c, p->tr) != c;
            if (up || lo) {
                letters++;
                if (up) uppers++;
                if (idx == 0 && up) first_upper = 1;
            }
            idx++;
        }
        if (letters >= 2 && uppers == letters) style = 2;
        else if (first_upper) style = 1;
    }
    {
        /* Fold the prefix (digits are not allowed inside words). */
        int chars = fold(p, prefix, f);
        if (chars < 1) return 0;
    }
    plen = strlen(f);
    for (i = lower_bound(p, f); i < p->n; i++) {
        const entry *e = &p->e[i];
        int pos;
        if (strncmp(e->w, f, plen) != 0) break;
        if (e->w[plen] == '\0') continue;
        /* Entries arrive alphabetically; insert only when strictly better. */
        pos = nb;
        while (pos > 0 && p->e[best[pos - 1]].c < e->c) pos--;
        if (pos >= max) continue;
        if (nb < max) nb++;
        for (k = nb - 1; k > pos; k--) best[k] = best[k - 1];
        best[pos] = i;
    }
    for (k = 0; k < nb; k++) {
        const char *s = p->e[best[k]].w;
        size_t len = 0;
        int idx = 0;
        while (*s) {
            int cp = utf8_decode(&s);
            unsigned c = cp < 0 ? 0u : (unsigned)cp;
            char tmp[4];
            int n;
            if (style == 2 || (style == 1 && idx == 0)) c = upper_cp(c, p->tr);
            n = utf8_encode(c, tmp);
            if (len + (size_t)n >= PREDICT_WORD_MAX) break;
            memcpy(out[k] + len, tmp, (size_t)n);
            len += (size_t)n;
            idx++;
        }
        out[k][len] = '\0';
    }
    return nb;
}

int predict_load(predict *p, const char *text, size_t len)
{
    size_t i = 0;
    int loaded = 0;
    while (i < len) {
        char word[PREDICT_WORD_MAX], folded[PREDICT_WORD_MAX];
        size_t wn = 0;
        unsigned count = 1;
        int ok = 1;
        while (i < len && text[i] != '\t' && text[i] != '\n' && text[i] != '\r') {
            if (wn + 1 < sizeof word) word[wn++] = text[i]; else ok = 0;
            i++;
        }
        word[wn] = '\0';
        if (i < len && text[i] == '\t') {
            unsigned long long v = 0;
            int digits = 0;
            i++;
            while (i < len && text[i] >= '0' && text[i] <= '9') {
                if (v < COUNT_MAX) v = v * 10u + (unsigned)(text[i] - '0');
                digits++;
                i++;
            }
            if (digits > 0) count = v > COUNT_MAX ? COUNT_MAX : (unsigned)v;
            if (count == 0) count = 1;
        }
        while (i < len && text[i] != '\n') i++;
        if (i < len) i++;
        if (ok && fold(p, word, folded) >= 2 && add_word(p, folded, count)) loaded++;
    }
    return loaded;
}

static size_t put_str(char *buf, size_t cap, size_t pos, const char *s, size_t n)
{
    if (buf && pos + n < cap) memcpy(buf + pos, s, n);
    return pos + n;
}

size_t predict_save(const predict *p, char *buf, size_t cap)
{
    size_t pos = 0, i;
    for (i = 0; i < p->n; i++) {
        char num[16];
        int nd = 0;
        unsigned c = p->e[i].c;
        pos = put_str(buf, cap, pos, p->e[i].w, strlen(p->e[i].w));
        pos = put_str(buf, cap, pos, "\t", 1);
        do { num[nd++] = (char)('0' + c % 10u); c /= 10u; } while (c);
        while (nd > 0) { pos = put_str(buf, cap, pos, &num[--nd], 1); }
        pos = put_str(buf, cap, pos, "\n", 1);
    }
    if (buf && cap > 0) buf[pos < cap ? pos : cap - 1] = '\0';
    return pos;
}
