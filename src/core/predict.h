/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Word prediction learned only from what the user types with the on-screen
 * keyboard. No bundled word list. All text is UTF-8; words are stored case
 * folded with the language's rules (Turkish: I -> ı, İ -> i).
 */
#ifndef PREDICT_H
#define PREDICT_H

#include <stddef.h>

#define PREDICT_WORD_MAX 48   /* bytes, including the terminator */
#define PREDICT_MAX_WORDS 20000

typedef struct predict predict;

predict *predict_new(const char *lang);    /* "en" or "tr" */
void     predict_free(predict *p);

/* Counts one use of a word. Words shorter than 2 characters, longer than
 * PREDICT_WORD_MAX-1 bytes, or containing digits are ignored. When full, the
 * least used words are dropped. */
void predict_learn(predict *p, const char *word);

/* Up to max completions of prefix (prefix itself excluded), most used first,
 * ties alphabetical. The result keeps the case style of the prefix: all
 * upper if the prefix has 2+ letters and is all upper, capitalised if its
 * first letter is upper, else lower. Returns the count. */
int predict_complete(const predict *p, const char *prefix,
                     char out[][PREDICT_WORD_MAX], int max);

/* Storage text: one "word<TAB>count" per line, UTF-8. */
int    predict_load(predict *p, const char *text, size_t len);  /* returns words loaded */
size_t predict_save(const predict *p, char *buf, size_t cap);   /* returns bytes needed */
void   predict_clear(predict *p);

#endif
