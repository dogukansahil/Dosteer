/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Self-installer. The program installs itself: it copies itself to
 * %ProgramFiles%\<APP_DIR_W>, adds a Start menu shortcut and registers in
 * "Installed apps". No external installer technology is used. All names
 * come from version.h.
 *
 * Calling order in wWinMain (see the notes at each function):
 *   1. inst_handle_command_line()   first thing, before the mutex
 *   2. inst_wait_for_previous()     before the mutex
 *   3. inst_startup_offer()         before the mutex
 *   4. the single-instance mutex and the rest of the start-up
 */
#ifndef INSTALL_H
#define INSTALL_H

#include <windows.h>
#include "version.h"

/* Window class of the hidden main window. The installer finds a running
 * installed copy by this class and asks it to close before replacing or
 * removing the file. Keep it equal to CLASS_NAME in main.c. */
#define INST_WINDOW_CLASS APP_NAME_W L".Runtime"

/* Full path of the install folder and of the installed executable. */
void inst_install_dir(wchar_t *out, size_t cap);
void inst_installed_exe(wchar_t *out, size_t cap);

/* 1 if this process is the installed copy (runs from the install folder). */
int  inst_running_installed(void);

/* 1 if an installation is registered and its file exists; copies its
 * version string (DisplayVersion) into out, or "" if it has none. */
int  inst_installed_version(wchar_t *out, size_t cap);

/* Handles --install and --uninstall (with --quiet: no dialogs). An
 * uninstall asks for confirmation first unless --quiet is given. Elevates
 * itself through UAC when needed. Returns 1 if the command line was handled;
 * the process must then return *exit_code at once, without creating the
 * mutex, a window or anything else. Returns 0 for any other command line. */
int  inst_handle_command_line(int argc, wchar_t **argv, int *exit_code);

/* A copy started by the installer carries "--wait-pid <pid>" (the process
 * that started it). This waits up to 10 seconds for that process to end, so
 * the single-instance mutex is free. Does nothing without that argument.
 * Call it before creating the mutex. */
void inst_wait_for_previous(void);

/* Shows the "Install / Run without installing" dialog (with "Don't ask me
 * again", or "Update the installed copy" when an older or different version
 * is installed). Does nothing, and returns 0, when this is the installed
 * copy, --portable is on the command line, the user chose "don't ask
 * again", a config.ini sits beside the exe (portable on purpose), or the
 * installed copy has this very version. Returns 1 if the installed copy was
 * started: the caller must exit at once (return 0 from wWinMain) without
 * creating the mutex. The choice "don't ask again" is stored in
 * HKCU\Software\<APP_DIR_W>, value NoInstallPrompt (DWORD 1). */
int  inst_startup_offer(void);

/* Installs (or updates) from a running copy, e.g. from the About page.
 * Shows the UAC prompt. Returns 1 if the installed copy was started: the
 * caller must then quit this process (post WM_CLOSE to its main window); the
 * new copy waits for it. Returns 0 on cancel or failure (a message was
 * shown) and when this already is the installed copy (a message is shown). */
int  inst_interactive_install(HWND owner);

/* Uninstalls from a running copy, after a confirmation. Needs UAC. If this
 * process is the installed copy it is asked to close (the main loop gets
 * WM_CLOSE), so just keep running the message loop. Settings are kept. */
void inst_interactive_uninstall(HWND owner);

#endif
