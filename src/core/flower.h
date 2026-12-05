/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Flower keyboard: the left stick picks one of eight petals, the four face
 * buttons type the four characters on that petal. Logic only; drawing is
 * done by the platform layer from flower_char().
 */
#ifndef FLOWER_H
#define FLOWER_H

#include "pad.h"

#define FLOWER_PETALS 8   /* petal 0 = up, then clockwise */
#define FLOWER_FACES  4   /* face order: FACE_NORTH, FACE_EAST, FACE_SOUTH, FACE_WEST */

enum { FACE_NORTH, FACE_EAST, FACE_SOUTH, FACE_WEST };

typedef enum { FLOWER_LOWER, FLOWER_UPPER, FLOWER_SYMBOLS, FLOWER_LAYER_COUNT } flower_layer;

typedef enum {
    FLE_TEXT,             /* code = Unicode code point to type */
    FLE_KEY,              /* code = key_code (backspace, enter, left, right), repeats */
    FLE_CLOSE,            /* close the keyboard */
    FLE_ACCEPT,           /* accept the highlighted suggestion */
    FLE_NEXT_SUGGESTION,
    FLE_PREV_SUGGESTION,
    FLE_VOICE             /* start voice typing */
} flower_event_kind;

typedef struct {
    unsigned char kind;   /* flower_event_kind */
    unsigned      code;
} flower_event;

#define FLOWER_MAX_EVENTS 16

/* Plain data; fields after `layer` are private to flower.c. */
typedef struct {
    unsigned chars[FLOWER_LAYER_COUNT][FLOWER_PETALS][FLOWER_FACES]; /* 0 = empty slot */
    char     lang[8];      /* "en" or "tr" */
    int      petal;        /* highlighted petal, -1 = none (stick centred) */
    int      layer;        /* flower_layer shown right now */
    int      caps_lock;
    int      symbols;      /* symbols layer toggled on */
    unsigned prev_buttons;
    double   repeat_ms[4];
    int      repeat_key[4];
} flower;

/* lang: "en" or "tr"; anything else means "en". */
void     flower_init(flower *f, const char *lang);
int      flower_update(flower *f, const pad_state *s, double now_ms, flower_event *out, int max);
unsigned flower_char(const flower *f, int petal, int face);  /* in f->layer */

#endif
