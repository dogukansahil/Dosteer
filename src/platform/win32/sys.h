/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * System services for the runtime: settings and word files, foreground
 * application, full-screen detection, autostart, UI language.
 */
#ifndef SYS_H
#define SYS_H

#include <windows.h>
#include <stddef.h>
#include "core/config.h"
#include "core/predict.h"

/* Works out the settings folder: config.ini beside the exe (portable) or
 * %APPDATA%\<APP_DIR_W>\config.ini. Returns 0 on failure. */
int sys_init(void);
const wchar_t *sys_config_path(void);
const wchar_t *sys_words_path(void);

/* Loads the settings into *c (defaults first). Writes the default file if
 * it does not exist. Returns the number of problems found (msg holds the
 * first lines), or -1 if the file could not be read (c then holds the
 * defaults, or is left unchanged if keep_on_error). */
int sys_config_load(config *c, char *msg, size_t msgcap, int keep_on_error);

/* Writes *c to the settings file atomically (temporary file in the same
 * folder, then a replacing rename), UTF-8. Returns 1 on success; on failure
 * returns 0 and puts a short reason in err. After a successful save the
 * saved file counts as already loaded: sys_config_changed() does not report
 * it, so the program is not reloaded because of its own write. The caller
 * must therefore apply *c itself. */
int sys_config_save(const config *c, char *err, size_t errcap);

/* Call about once per second: 1 if the settings file changed on disk since
 * the last successful load. */
int sys_config_changed(void);

/* words.txt. load returns the number of words; save returns 1 on success. */
int sys_words_load(predict *p);
int sys_words_save(const predict *p);

/* Foreground window and its executable name, lowercase UTF-8 ("" if
 * unknown). Cached per window. */
HWND sys_foreground_exe(char *out, size_t cap);

/* 1 if a full-screen game, video or presentation is in front. */
int sys_is_fullscreen(void);

int sys_autostart_get(void);
int sys_autostart_set(int on);
/* Like sys_autostart_set, but the Run value points at exe (NULL: this
 * program's own path). Used by the installer to point it at the installed copy. */
int sys_autostart_set_exe(int on, const wchar_t *exe);

/* 1 if the Windows display language is Turkish. */
int sys_ui_turkish(void);

void sys_open(const wchar_t *path_or_url);

/* UTF-8 <-> UTF-16 helpers; always terminate the output. */
void sys_utf8_to_wide(const char *s, wchar_t *out, int cap);

/* High resolution clock in milliseconds. */
double sys_now_ms(void);

#endif
