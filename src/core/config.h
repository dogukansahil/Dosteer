/* SPDX-License-Identifier: GPL-3.0-only */
/* Settings: defaults, INI parsing, profile matching. Format in docs/CONTROLS.md. */
#ifndef CONFIG_H
#define CONFIG_H

#include <stddef.h>
#include "mapper.h"
#include "mouse.h"
#include "stick.h"

#define CONFIG_MAX_PROFILES 16
#define RADIAL_MAX 8
#define RADIAL_LABEL_MAX 32

typedef struct {
    char   label[RADIAL_LABEL_MAX];  /* UTF-8 */
    action act;
} radial_item;

typedef struct {
    int           start_enabled;      /* [general] enabled */
    int           rumble;             /* [general] rumble */
    int           pause_fullscreen;   /* [general] pause_in_fullscreen */
    char          pause_apps[256];    /* [general] pause_apps (lowercase exe names) */
    char          fullscreen_apps[512]; /* [general] fullscreen_apps: full screen never pauses these */
    char          keyboard_lang[8];   /* [keyboard] layout: auto | en | tr */
    int           learn_words;        /* [keyboard] learn_words */
    mouse_config  mouse;              /* [mouse] */
    stick_shape   left, right;        /* [sticks] */
    mapper_timing timing;             /* [timing] */
    radial_item   radial[RADIAL_MAX]; /* [radial], slot 0 = up, clockwise */
    int           radial_count;
    profile       profiles[CONFIG_MAX_PROFILES]; /* [0] is the default profile */
    int           profile_count;
} config;

void config_defaults(config *c);

/* Parses UTF-8 INI text (a UTF-8 BOM is skipped) on top of the defaults.
 * Every app profile starts as a copy of the final default profile, wherever
 * the sections appear in the file. Bad lines are skipped; the first few
 * problems are described in msg ("line 12: unknown button 'foo'", one per
 * line). Returns the number of problems. */
int config_parse(config *c, const char *text, size_t len, char *msg, size_t msgcap);

/* Writes the commented default INI (what a new user gets). Returns the
 * length needed, excluding the terminator; writes nothing if cap is too
 * small. Parsing this text must give exactly config_defaults(). */
size_t config_default_text(char *buf, size_t cap);

/* Writes the whole config as INI text that config_parse reads back to an
 * identical config (settings, radial items, every profile). App profiles
 * list only what differs from the default profile (a cleared binding is
 * written as "none"); the default profile lists what differs from the
 * built-in defaults. Same return convention as config_default_text: the
 * length needed excluding the terminator; nothing is written if cap is too
 * small. Text is UTF-8 with \n line ends. Labels must not contain '|' (layer
 * labels) or " ;" (comment start) to survive. Typical output is a few
 * KB; the absolute worst case (16 profiles, every binding and label
 * different) is about 250 KB. Call with buf NULL / cap 0 to measure, then
 * allocate. */
size_t config_write(const config *c, char *buf, size_t cap);

/* Profile for an executable name (lowercase, e.g. "chrome.exe"); falls back
 * to the default profile. */
const profile *config_match(const config *c, const char *exe_lower);

/* 1 if exe_lower is one of the space separated names in list. */
int config_exe_listed(const char *list, const char *exe_lower);

#endif
