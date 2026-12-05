/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Self-installer: copy to Program Files, Start menu shortcut, "Installed
 * apps" entry, uninstall. The design follows the author's Domdly installer.
 */
#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "install.h"
#include "rt_res.h"
#include "sys.h"
#include "version.h"

#define PATH_CAP 520

#define UNINSTALL_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" APP_DIR_W
#define SETTINGS_KEY  L"Software\\" APP_DIR_W
#define NOPROMPT_VAL  L"NoInstallPrompt"
#define SETUP_TITLE   APP_NAME_W L" Setup"

enum { BTN_INSTALL = 100, BTN_RUN = 101 };

/* ---- Paths ----------------------------------------------------------------- */

void inst_install_dir(wchar_t *out, size_t cap)
{
    PWSTR pf = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_ProgramFiles, 0, NULL, &pf)) && pf) {
        swprintf(out, cap, L"%s\\%s", pf, APP_DIR_W);
        CoTaskMemFree(pf);
    } else {
        swprintf(out, cap, L"C:\\Program Files\\%s", APP_DIR_W);
    }
}

void inst_installed_exe(wchar_t *out, size_t cap)
{
    wchar_t dir[PATH_CAP];
    inst_install_dir(dir, PATH_CAP);
    swprintf(out, cap, L"%s\\%s", dir, APP_EXE_W);
}

static void self_path(wchar_t *out, DWORD cap)
{
    DWORD n = GetModuleFileNameW(NULL, out, cap);
    if (n == 0 || n >= cap) out[0] = 0;
}

static int same_path(const wchar_t *a, const wchar_t *b)
{
    wchar_t fa[PATH_CAP], fb[PATH_CAP];
    if (!GetFullPathNameW(a, PATH_CAP, fa, NULL)) return 0;
    if (!GetFullPathNameW(b, PATH_CAP, fb, NULL)) return 0;
    return CompareStringOrdinal(fa, -1, fb, -1, TRUE) == CSTR_EQUAL;
}

static int file_exists(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

int inst_running_installed(void)
{
    wchar_t self[PATH_CAP], target[PATH_CAP];
    self_path(self, PATH_CAP);
    inst_installed_exe(target, PATH_CAP);
    return self[0] && same_path(self, target);
}

int inst_installed_version(wchar_t *out, size_t cap)
{
    HKEY k;
    wchar_t exe[PATH_CAP];
    if (cap) out[0] = 0;
    inst_installed_exe(exe, PATH_CAP);
    if (!file_exists(exe)) return 0;
    if (cap && RegOpenKeyExW(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        DWORD type = 0, bytes = (DWORD)((cap - 1) * sizeof(wchar_t));
        if (RegQueryValueExW(k, L"DisplayVersion", NULL, &type, (BYTE *)out, &bytes) == ERROR_SUCCESS &&
            type == REG_SZ)
            out[bytes / sizeof(wchar_t)] = 0;
        else
            out[0] = 0;
        RegCloseKey(k);
    }
    return 1;
}

/* ---- Elevation ------------------------------------------------------------- */

static int is_elevated(void)
{
    HANDLE token;
    TOKEN_ELEVATION e;
    DWORD size = 0;
    int elevated = 0;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        if (GetTokenInformation(token, TokenElevation, &e, sizeof e, &size))
            elevated = e.TokenIsElevated != 0;
        CloseHandle(token);
    }
    return elevated;
}

/* Runs this executable elevated and waits, keeping the caller's windows
 * responsive. Returns 1 if the elevated process ran. A WM_QUIT that arrives
 * meanwhile (the elevated copy closed us) is passed on afterwards. */
static int run_elevated(HWND owner, const wchar_t *args, DWORD *exit_code)
{
    wchar_t self[PATH_CAP];
    SHELLEXECUTEINFOW sei;
    DWORD code = 1;
    int quit = 0, quit_code = 0;
    self_path(self, PATH_CAP);
    memset(&sei, 0, sizeof sei);
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    sei.hwnd = owner;
    sei.lpVerb = L"runas";
    sei.lpFile = self;
    sei.lpParameters = args;
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) return 0;
    for (;;) {
        MSG msg;
        DWORD r = MsgWaitForMultipleObjects(1, &sei.hProcess, FALSE, INFINITE, QS_ALLINPUT);
        if (r == WAIT_OBJECT_0 || r == WAIT_FAILED) break;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                quit = 1;
                quit_code = (int)msg.wParam;
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    if (quit) PostQuitMessage(quit_code);
    if (exit_code) *exit_code = code;
    return 1;
}

/* ---- Registry helpers ------------------------------------------------------ */

static int reg_sz(HKEY root, const wchar_t *key, const wchar_t *name, const wchar_t *value)
{
    HKEY k;
    LONG r;
    if (RegCreateKeyExW(root, key, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS) return 0;
    r = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)value, (DWORD)((wcslen(value) + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}

static int reg_dword(HKEY root, const wchar_t *key, const wchar_t *name, DWORD value)
{
    HKEY k;
    LONG r;
    if (RegCreateKeyExW(root, key, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) != ERROR_SUCCESS) return 0;
    r = RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE *)&value, sizeof value);
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}

static int no_prompt_get(void)
{
    HKEY k;
    DWORD type = 0, v = 0, size = sizeof v;
    LONG r;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, SETTINGS_KEY, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return 0;
    r = RegQueryValueExW(k, NOPROMPT_VAL, NULL, &type, (BYTE *)&v, &size);
    RegCloseKey(k);
    return r == ERROR_SUCCESS && type == REG_DWORD && v != 0;
}

/* ---- Shortcut -------------------------------------------------------------- */

static int shortcut_path(wchar_t *out, size_t cap)
{
    PWSTR dir = NULL;
    if (FAILED(SHGetKnownFolderPath(&FOLDERID_CommonPrograms, 0, NULL, &dir)) || !dir) return 0;
    swprintf(out, cap, L"%s\\%s.lnk", dir, APP_NAME_W);
    CoTaskMemFree(dir);
    return 1;
}

static int create_shortcut(const wchar_t *lnk, const wchar_t *target, const wchar_t *workdir)
{
    IShellLinkW *sl = NULL;
    IPersistFile *pf = NULL;
    int ok = 0;
    HRESULT init = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW,
                                   (void **)&sl))) {
        sl->lpVtbl->SetPath(sl, target);
        sl->lpVtbl->SetWorkingDirectory(sl, workdir);
        sl->lpVtbl->SetDescription(sl, APP_NAME_W);
        sl->lpVtbl->SetIconLocation(sl, target, 0);
        if (SUCCEEDED(sl->lpVtbl->QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
            ok = SUCCEEDED(pf->lpVtbl->Save(pf, lnk, TRUE));
            pf->lpVtbl->Release(pf);
        }
        sl->lpVtbl->Release(sl);
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return ok;
}

/* ---- Running copies -------------------------------------------------------- */

/* Asks every running copy whose executable is exe to close, and waits for it
 * (up to 8 seconds each). Other copies are left alone. */
static void close_running(const wchar_t *exe)
{
    HWND w = NULL;
    while ((w = FindWindowExW(NULL, w, INST_WINDOW_CLASS, NULL)) != NULL) {
        DWORD pid = 0;
        HANDLE h;
        wchar_t path[PATH_CAP];
        DWORD n = PATH_CAP;
        int match = 0;
        GetWindowThreadProcessId(w, &pid);
        if (!pid || pid == GetCurrentProcessId()) continue;
        h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
        if (!h) continue;
        if (QueryFullProcessImageNameW(h, 0, path, &n)) match = same_path(path, exe);
        if (match) {
            PostMessageW(w, WM_CLOSE, 0, 0);
            WaitForSingleObject(h, 8000);
        }
        CloseHandle(h);
    }
}

void inst_wait_for_previous(void)
{
    int argc = 0, i;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return;
    for (i = 1; i + 1 < argc; i++) {
        if (CompareStringOrdinal(argv[i], -1, L"--wait-pid", -1, TRUE) == CSTR_EQUAL) {
            DWORD pid = (DWORD)wcstoul(argv[i + 1], NULL, 10);
            if (pid && pid != GetCurrentProcessId()) {
                HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
                if (h) {
                    WaitForSingleObject(h, 10000);
                    CloseHandle(h);
                }
            }
            break;
        }
    }
    LocalFree(argv);
}

/* ---- Autostart ------------------------------------------------------------- */

/* If "Start with Windows" is on, make it start the installed copy. */
static void repoint_autostart(void)
{
    wchar_t exe[PATH_CAP];
    if (!sys_autostart_get()) return;
    inst_installed_exe(exe, PATH_CAP);
    sys_autostart_set_exe(1, exe);
}

/* ---- Install / uninstall (administrator) ----------------------------------- */

static void fail(int quiet, const wchar_t *what)
{
    wchar_t msg[512];
    DWORD err = GetLastError();
    if (quiet) return;
    swprintf(msg, 512, L"%s\n\nWindows error code: %lu", what, err);
    MessageBoxW(NULL, msg, SETUP_TITLE, MB_ICONERROR | MB_OK);
}

static int do_install(int quiet)
{
    wchar_t dir[PATH_CAP], self[PATH_CAP], target[PATH_CAP], old[PATH_CAP], lnk[PATH_CAP];
    wchar_t quoted[PATH_CAP + 4], value[PATH_CAP + 64];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    SYSTEMTIME st;
    wchar_t date[16];
    inst_install_dir(dir, PATH_CAP);
    inst_installed_exe(target, PATH_CAP);
    self_path(self, PATH_CAP);
    if (!self[0]) return 1;

    if (!CreateDirectoryW(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        fail(quiet, L"Could not create the installation folder.");
        return 2;
    }
    if (!same_path(self, target)) {
        close_running(target);
        swprintf(old, PATH_CAP, L"%s\\old-%s", dir, APP_EXE_W);
        DeleteFileW(old);
        if (file_exists(target)) {
            /* A running executable can be renamed but not overwritten. */
            if (!MoveFileExW(target, old, MOVEFILE_REPLACE_EXISTING)) {
                fail(quiet, L"Could not replace the installed program. Close it and try again.");
                return 3;
            }
        }
        if (!CopyFileW(self, target, FALSE)) {
            fail(quiet, L"Could not copy the program to Program Files.");
            if (file_exists(old)) MoveFileExW(old, target, MOVEFILE_REPLACE_EXISTING);
            return 4;
        }
        if (file_exists(old) && !DeleteFileW(old)) MoveFileExW(old, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
    }

    if (shortcut_path(lnk, PATH_CAP)) create_shortcut(lnk, target, dir);

    /* "Installed apps" entry */
    swprintf(quoted, PATH_CAP + 4, L"\"%s\"", target);
    reg_sz(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"DisplayName", APP_NAME_W);
    reg_sz(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"DisplayVersion", APP_VERSION_W);
    reg_sz(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"Publisher", APP_NAME_W L" contributors");
    reg_sz(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"DisplayIcon", target);
    reg_sz(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"InstallLocation", dir);
    reg_sz(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"URLInfoAbout", APP_REPO_URL_W);
    swprintf(value, PATH_CAP + 64, L"%s --uninstall", quoted);
    reg_sz(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"UninstallString", value);
    swprintf(value, PATH_CAP + 64, L"%s --uninstall --quiet", quoted);
    reg_sz(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"QuietUninstallString", value);
    reg_dword(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"NoModify", 1);
    reg_dword(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"NoRepair", 1);
    if (GetFileAttributesExW(target, GetFileExInfoStandard, &fa))
        reg_dword(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"EstimatedSize", (fa.nFileSizeLow + 1023) / 1024);
    GetLocalTime(&st);
    swprintf(date, 16, L"%04u%02u%02u", st.wYear, st.wMonth, st.wDay);
    reg_sz(HKEY_LOCAL_MACHINE, UNINSTALL_KEY, L"InstallDate", date);

    repoint_autostart();
    return 0;
}

/* Starts a hidden command interpreter that removes the program file and its
 * folder once this process has ended (a running exe cannot delete itself).
 * It retries once a second for a quarter of an hour. */
static int delete_after_exit(const wchar_t *target, const wchar_t *dir)
{
    wchar_t sysdir[MAX_PATH], cmd[PATH_CAP * 3 + 160];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    GetSystemDirectoryW(sysdir, MAX_PATH);
    swprintf(cmd, sizeof cmd / sizeof cmd[0],
             L"\"%s\\cmd.exe\" /d /s /c \"for /l %%i in (1,1,900) do @(if exist \"%s\" (del /f /q \"%s\" "
             L">nul 2>nul & ping -n 2 127.0.0.1 >nul) else (rmdir \"%s\" >nul 2>nul & exit))\"",
             sysdir, target, target, dir);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, sysdir, &si, &pi)) return 0;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}

static int do_uninstall(void)
{
    wchar_t dir[PATH_CAP], target[PATH_CAP], path[PATH_CAP], self[PATH_CAP];
    inst_install_dir(dir, PATH_CAP);
    inst_installed_exe(target, PATH_CAP);
    self_path(self, PATH_CAP);

    close_running(target);
    if (shortcut_path(path, PATH_CAP)) DeleteFileW(path);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, UNINSTALL_KEY);
    sys_autostart_set(0);

    swprintf(path, PATH_CAP, L"%s\\old-%s", dir, APP_EXE_W);
    DeleteFileW(path);
    if (same_path(self, target)) {
        if (!delete_after_exit(target, dir)) {
            MoveFileExW(target, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
            MoveFileExW(dir, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
        }
    } else {
        DeleteFileW(target);
        RemoveDirectoryW(dir);
    }
    return 0;
}

/* ---- Command line ---------------------------------------------------------- */

static int has_arg(int argc, wchar_t **argv, const wchar_t *flag)
{
    int i;
    for (i = 1; i < argc; i++)
        if (CompareStringOrdinal(argv[i], -1, flag, -1, TRUE) == CSTR_EQUAL) return 1;
    return 0;
}

static int confirm_uninstall(HWND owner)
{
    return MessageBoxW(owner, L"Remove " APP_NAME_W L" from this computer?\n\nYour settings are kept.",
                       L"Uninstall " APP_NAME_W, MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) == IDYES;
}

int inst_handle_command_line(int argc, wchar_t **argv, int *exit_code)
{
    int install = has_arg(argc, argv, L"--install");
    int uninstall = has_arg(argc, argv, L"--uninstall");
    int quiet = has_arg(argc, argv, L"--quiet");
    if (!install && !uninstall) return 0;

    if (install) {
        if (!is_elevated()) {
            DWORD code = 1;
            if (!run_elevated(NULL, quiet ? L"--install --quiet" : L"--install", &code)) code = 1223;
            if (code == 0) repoint_autostart();   /* our own user, in case the admin differs */
            *exit_code = (int)code;
            return 1;
        }
        *exit_code = do_install(quiet);
        if (*exit_code == 0 && !quiet)
            MessageBoxW(NULL, APP_NAME_W L" is installed. You can start it from the Start menu.", SETUP_TITLE,
                        MB_ICONINFORMATION | MB_OK);
        return 1;
    }

    /* Uninstall: ask first (before the UAC prompt), then work quietly. */
    if (!quiet && !confirm_uninstall(NULL)) {
        *exit_code = 10;
        return 1;
    }
    if (!is_elevated()) {
        DWORD code = 1;
        if (!run_elevated(NULL, L"--uninstall --quiet", &code)) code = 1223;
        if (code == 0) sys_autostart_set(0);
        *exit_code = (int)code;
    } else {
        *exit_code = do_uninstall();
    }
    if (*exit_code == 0 && !quiet)
        MessageBoxW(NULL, APP_NAME_W L" has been removed from this computer.", L"Uninstall " APP_NAME_W,
                    MB_ICONINFORMATION | MB_OK);
    return 1;
}

/* ---- Interactive ----------------------------------------------------------- */

static HRESULT CALLBACK offer_cb(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LONG_PTR data)
{
    (void)wp;
    (void)lp;
    (void)data;
    if (msg == TDN_CREATED)
        SendMessageW(hwnd, TDM_SET_BUTTON_ELEVATION_REQUIRED_STATE, BTN_INSTALL, TRUE);
    return S_OK;
}

static int launch_installed(void)
{
    wchar_t exe[PATH_CAP], dir[PATH_CAP], cmd[PATH_CAP * 2 + 32];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    inst_installed_exe(exe, PATH_CAP);
    inst_install_dir(dir, PATH_CAP);
    swprintf(cmd, sizeof cmd / sizeof cmd[0], L"\"%s\" --wait-pid %lu", exe, GetCurrentProcessId());
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) return 0;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}

/* Returns 1 if the installed copy is now starting. */
static int elevated_install_and_launch(HWND owner)
{
    DWORD code = 1;
    if (!run_elevated(owner, L"--install --quiet", &code)) return 0;   /* UAC declined */
    if (code != 0) {
        MessageBoxW(owner, APP_NAME_W L" could not be installed. You can keep using this copy.", SETUP_TITLE,
                    MB_ICONWARNING | MB_OK);
        return 0;
    }
    repoint_autostart();
    return launch_installed();
}

static int exe_dir_has_config(void)
{
    wchar_t exe[PATH_CAP], *slash, probe[PATH_CAP];
    self_path(exe, PATH_CAP);
    slash = wcsrchr(exe, L'\\');
    if (!slash) return 0;
    *slash = 0;
    swprintf(probe, PATH_CAP, L"%s\\config.ini", exe);
    return file_exists(probe);
}

int inst_startup_offer(void)
{
    TASKDIALOG_BUTTON buttons[2];
    TASKDIALOGCONFIG tc;
    wchar_t ver[64];
    int argc = 0, installed, button = 0;
    BOOL never = FALSE;
    wchar_t **argv;

    if (inst_running_installed() || no_prompt_get() || exe_dir_has_config()) return 0;
    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        int portable = has_arg(argc, argv, L"--portable");
        LocalFree(argv);
        if (portable) return 0;
    }
    installed = inst_installed_version(ver, 64);
    if (installed && wcscmp(ver, APP_VERSION_W) == 0) return 0;

    buttons[0].nButtonID = BTN_INSTALL;
    buttons[0].pszButtonText = installed
        ? L"Update the installed copy\nReplaces the version in Program Files with this one."
        : L"Install\nCopies the program to Program Files and adds it to the Start menu.";
    buttons[1].nButtonID = BTN_RUN;
    buttons[1].pszButtonText = L"Run without installing\nUse this copy as a portable program.";

    memset(&tc, 0, sizeof tc);
    tc.cbSize = sizeof tc;
    tc.hInstance = GetModuleHandleW(NULL);
    tc.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION;
    tc.pszWindowTitle = APP_NAME_W;
    tc.pszMainIcon = MAKEINTRESOURCEW(IDI_APP);
    tc.pszMainInstruction = installed ? L"Update " APP_NAME_W L" on this PC?" : L"Install " APP_NAME_W L" on this PC?";
    tc.pszContent = L"Installing takes a second and needs administrator approval. "
                    L"You can uninstall it any time from Settings, Apps.";
    tc.cButtons = 2;
    tc.pButtons = buttons;
    tc.nDefaultButton = BTN_INSTALL;
    tc.pszVerificationText = L"Don't ask me again";
    tc.pfCallback = offer_cb;

    if (FAILED(TaskDialogIndirect(&tc, &button, NULL, &never))) return 0;
    if (never) reg_dword(HKEY_CURRENT_USER, SETTINGS_KEY, NOPROMPT_VAL, 1);
    if (button != BTN_INSTALL) return 0;
    return elevated_install_and_launch(NULL);
}

int inst_interactive_install(HWND owner)
{
    if (inst_running_installed()) {
        MessageBoxW(owner, L"This copy of " APP_NAME_W L" is already the installed one.", APP_NAME_W,
                    MB_ICONINFORMATION | MB_OK);
        return 0;
    }
    if (elevated_install_and_launch(owner)) {
        MessageBoxW(owner, APP_NAME_W L" is installed and starts from Program Files.", SETUP_TITLE,
                    MB_ICONINFORMATION | MB_OK);
        return 1;
    }
    return 0;
}

void inst_interactive_uninstall(HWND owner)
{
    wchar_t ver[64];
    DWORD code = 1;
    if (!inst_installed_version(ver, 64)) {
        MessageBoxW(owner, APP_NAME_W L" is not installed on this computer. A portable copy can simply be deleted.",
                    APP_NAME_W, MB_ICONINFORMATION | MB_OK);
        return;
    }
    if (!confirm_uninstall(owner)) return;
    if (run_elevated(owner, L"--uninstall --quiet", &code) && code == 0) {
        sys_autostart_set(0);
        MessageBoxW(IsWindow(owner) ? owner : NULL, APP_NAME_W L" has been removed from this computer.",
                    L"Uninstall " APP_NAME_W, MB_ICONINFORMATION | MB_OK);
    }
}
