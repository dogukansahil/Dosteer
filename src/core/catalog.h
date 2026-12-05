/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * The actions a user can pick for a button in the settings window, grouped,
 * so the editor never shows raw action syntax. A free key combination is
 * not in the catalog: the editor builds "keys ctrl+shift+x" text itself and
 * passes it to action_parse.
 */
#ifndef CATALOG_H
#define CATALOG_H

#include <stddef.h>
#include "mapper.h"

typedef enum { CAT_MOUSE, CAT_WINDOWS, CAT_TABS, CAT_MEDIA, CAT_KEYS, CAT_APP, CAT_COUNT } catalog_group;

typedef struct {
    unsigned char group;      /* catalog_group */
    const char   *text;       /* action syntax for action_parse, e.g. "keys ctrl+t" */
    const char   *label;      /* human label, or NULL to use action_label() */
} catalog_entry;

/* "Mouse", "Windows", "Tabs and pages", "Media", "Keys", "Program"; "" if out of range. */
const char *catalog_group_name(int group);

/* Entries are ordered by group, so one group is a contiguous run of indexes. */
int catalog_count(void);
const catalog_entry *catalog_get(int i);                 /* NULL if out of range */

/* Index of the entry whose action equals a (same text form), or -1. */
int catalog_find(const action *a);

/* Human label of entry i (UTF-8, always terminated); returns the length
 * needed, like action_label. The entry for "none" is labelled "Nothing". */
size_t catalog_label(int i, char *buf, size_t cap);

#endif
