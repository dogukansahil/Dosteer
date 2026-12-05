/* SPDX-License-Identifier: GPL-3.0-only */
#include <math.h>
#include <string.h>
#include "flower.h"
#include "keys.h"
#include "stick.h"

#define PICK_ON      0.5f
#define PICK_OFF     0.35f
#define REPEAT_DELAY 400.0
#define REPEAT_EVERY 55.0
#define FIRST_UPDATE 0xFFFFFFFFu   /* prev_buttons sentinel: adopt the first state silently */

/* Lower case orders: 32 characters each (code points). */
static const unsigned g_en[32] = {
    'e', 't', 'a', 'o', 'i', 'n', 's', 'h', 'r', 'd', 'l', 'c', 'u', 'm', 'w', 'f',
    'g', 'y', 'p', 'b', 'v', 'k', 'j', 'x', 'q', 'z', '.', ',', '?', '!', '\'', '-'
};
static const unsigned g_tr[32] = {
    'a', 'e', 'i', 'n', 'r', 'l',
    0x0131,   /* dotless i */
    'd', 'k', 'm', 'u', 'y', 't', 's', 'b', 'o',
    0x00FC,   /* u with diaeresis */
    0x015F,   /* s with cedilla */
    'z', 'g',
    0x00E7,   /* c with cedilla */
    'h',
    0x011F,   /* g with breve */
    'v', 'c',
    0x00F6,   /* o with diaeresis */
    'p', 'f', 'j', 'q', 'w', 'x'
};
static const unsigned g_sym[32] = {
    '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '.', ',', '?', '!', '@', '-',
    '\'', '"', ':', ';', '/', '(', ')', '_', '+', '=', '*', '&', '#', '%', '$',
    0x20AC    /* euro sign (Turkish layout uses 0x20BA, lira sign) */
};

static unsigned upper_of(unsigned c, int tr)
{
    if (c >= 'a' && c <= 'z') return (tr && c == 'i') ? 0x0130u : c - 32u;
    if (tr) {
        switch (c) {
        case 0x0131: return 'I';
        case 0x00FC: return 0x00DC;
        case 0x015F: return 0x015E;
        case 0x00E7: return 0x00C7;
        case 0x011F: return 0x011E;
        case 0x00F6: return 0x00D6;
        default: break;
        }
    }
    return c;
}

void flower_init(flower *f, const char *lang)
{
    static const int face_order[4] = { FACE_SOUTH, FACE_EAST, FACE_WEST, FACE_NORTH };
    static const int petal_order[8] = { 0, 2, 4, 6, 1, 3, 5, 7 };
    int tr = lang && lang[0] == 't' && lang[1] == 'r' && lang[2] == '\0';
    int k;

    memset(f, 0, sizeof *f);
    strcpy(f->lang, tr ? "tr" : "en");
    for (k = 0; k < 32; k++) {
        int face = face_order[k / 8];
        int petal = petal_order[k % 8];
        unsigned lo = tr ? g_tr[k] : g_en[k];
        unsigned sym = g_sym[k];
        if (tr && sym == 0x20AC) sym = 0x20BA;
        f->chars[FLOWER_LOWER][petal][face] = lo;
        f->chars[FLOWER_UPPER][petal][face] = upper_of(lo, tr);
        f->chars[FLOWER_SYMBOLS][petal][face] = sym;
    }
    f->petal = -1;
    f->layer = FLOWER_LOWER;
    f->prev_buttons = FIRST_UPDATE;
}

unsigned flower_char(const flower *f, int petal, int face)
{
    if (petal < 0 || petal >= FLOWER_PETALS || face < 0 || face >= FLOWER_FACES) return 0;
    return f->chars[f->layer][petal][face];
}

typedef struct { flower_event *out; int n, max; } fout;

static void put(fout *o, int kind, unsigned code)
{
    if (o->n >= o->max) return;
    o->out[o->n].kind = (unsigned char)kind;
    o->out[o->n].code = code;
    o->n++;
}

static int layer_now(const flower *f, unsigned buttons)
{
    if (f->symbols) return FLOWER_SYMBOLS;
    if (f->caps_lock || (buttons & PAD_BIT(PAD_LT))) return FLOWER_UPPER;
    return FLOWER_LOWER;
}

/* Repeating buttons: slot 0 = west (backspace), 1 = left, 2 = right. */
static const int g_rep_button[3] = { PAD_WEST, PAD_LEFT, PAD_RIGHT };

static void start_repeat(flower *f, int slot, int key, double now)
{
    f->repeat_key[slot] = key;
    f->repeat_ms[slot] = now + REPEAT_DELAY;
}

int flower_update(flower *f, const pad_state *s, double now_ms, flower_event *out, int max)
{
    fout o;
    unsigned cur = s->connected ? s->buttons : 0u;
    unsigned prev, pressed;
    float mag = sqrtf(s->lx * s->lx + s->ly * s->ly);
    int slot;

    o.out = out; o.n = 0; o.max = max;
    prev = (f->prev_buttons == FIRST_UPDATE) ? cur : f->prev_buttons;
    pressed = cur & ~prev;

    /* Petal with hysteresis. */
    if (f->petal < 0) {
        if (mag > PICK_ON) f->petal = stick_sector(s->lx, s->ly, FLOWER_PETALS, 0.0f);
    } else if (mag < PICK_OFF) {
        f->petal = -1;
    } else {
        f->petal = stick_sector(s->lx, s->ly, FLOWER_PETALS, 0.0f);
    }

    if (pressed & PAD_BIT(PAD_LSTICK)) f->caps_lock = !f->caps_lock;
    if (pressed & PAD_BIT(PAD_LB)) f->symbols = !f->symbols;
    f->layer = layer_now(f, cur);

    /* Face buttons. */
    {
        static const struct { int btn, face; unsigned plain_kind, plain_code; } faces[4] = {
            { PAD_SOUTH, FACE_SOUTH, FLE_TEXT, ' ' },
            { PAD_EAST,  FACE_EAST,  FLE_CLOSE, 0 },
            { PAD_WEST,  FACE_WEST,  FLE_KEY, KEY_BACKSPACE },
            { PAD_NORTH, FACE_NORTH, FLE_TEXT, '.' }
        };
        int i;
        for (i = 0; i < 4; i++) {
            if (!(pressed & PAD_BIT(faces[i].btn))) continue;
            if (f->petal >= 0) {
                unsigned ch = f->chars[f->layer][f->petal][faces[i].face];
                if (ch) put(&o, FLE_TEXT, ch);
            } else {
                put(&o, (int)faces[i].plain_kind, faces[i].plain_code);
                if (faces[i].btn == PAD_WEST) start_repeat(f, 0, KEY_BACKSPACE, now_ms);
            }
        }
    }

    if (pressed & PAD_BIT(PAD_RB)) put(&o, FLE_ACCEPT, 0);
    if (pressed & PAD_BIT(PAD_UP)) put(&o, FLE_PREV_SUGGESTION, 0);
    if (pressed & PAD_BIT(PAD_DOWN)) put(&o, FLE_NEXT_SUGGESTION, 0);
    if (pressed & PAD_BIT(PAD_LEFT)) { put(&o, FLE_KEY, KEY_LEFT); start_repeat(f, 1, KEY_LEFT, now_ms); }
    if (pressed & PAD_BIT(PAD_RIGHT)) { put(&o, FLE_KEY, KEY_RIGHT); start_repeat(f, 2, KEY_RIGHT, now_ms); }
    if (pressed & PAD_BIT(PAD_START)) put(&o, FLE_KEY, KEY_ENTER);
    if (pressed & PAD_BIT(PAD_BACK)) put(&o, FLE_CLOSE, 0);
    if (pressed & PAD_BIT(PAD_RSTICK)) put(&o, FLE_VOICE, 0);

    /* Auto-repeat of backspace and the arrows. */
    for (slot = 0; slot < 3; slot++) {
        if (!f->repeat_key[slot]) continue;
        if (!(cur & PAD_BIT(g_rep_button[slot]))) { f->repeat_key[slot] = 0; continue; }
        if (pressed & PAD_BIT(g_rep_button[slot])) continue;
        if (now_ms >= f->repeat_ms[slot]) {
            put(&o, FLE_KEY, (unsigned)f->repeat_key[slot]);
            f->repeat_ms[slot] += REPEAT_EVERY;
            if (f->repeat_ms[slot] <= now_ms) f->repeat_ms[slot] = now_ms + REPEAT_EVERY;
        }
    }

    f->prev_buttons = cur;
    return o.n;
}
