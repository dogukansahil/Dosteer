/* SPDX-License-Identifier: GPL-3.0-only */
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "sys.h"
#include "version.h"

static wchar_t  s_dir[MAX_PATH];
static wchar_t  s_config[MAX_PATH];
static wchar_t  s_words[MAX_PATH];
static FILETIME s_cfg_time;
static ULONGLONG s_cfg_size;
static int      s_cfg_known;

static const wchar_t k_run_key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

/* ---- Paths and files ------------------------------------------------------ */

static int file_exists(const wchar_t *path)
{
    DWORD a = GetFileAttributesW(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int join(wchar_t *out, size_t cap, const wchar_t *dir, const wchar_t *name)
{
    int n = _snwprintf(out, cap, L"%s\\%s", dir, name);
    if (n < 0 || (size_t)n >= cap) { out[0] = 0; return 0; }
    return 1;
}

/* The program was called "PC Control" before it was named. Its settings
 * folder moves to the new name once, untouched, and a "Start with Windows"
 * entry under the old name is replaced by one under the new name. */
#define OLD_APP_NAME_W L"PC Control"

static void migrate_old_folder(const wchar_t *appdata)
{
    wchar_t oldp[MAX_PATH], newp[MAX_PATH];
    DWORD a;
    if (!join(oldp, MAX_PATH, appdata, OLD_APP_NAME_W) || !join(newp, MAX_PATH, appdata, APP_DIR_W))
        return;
    a = GetFileAttributesW(oldp);
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) return;
    if (GetFileAttributesW(newp) != INVALID_FILE_ATTRIBUTES) return;
    MoveFileExW(oldp, newp, 0);
}

static void migrate_old_autostart(void)
{
    HKEY k;
    DWORD type, size = 0;
    int had = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, k_run_key, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &k) != ERROR_SUCCESS)
        return;
    if (RegQueryValueExW(k, OLD_APP_NAME_W, NULL, &type, NULL, &size) == ERROR_SUCCESS) {
        RegDeleteValueW(k, OLD_APP_NAME_W);
        had = 1;
    }
    RegCloseKey(k);
    if (had) sys_autostart_set(1);
}

int sys_init(void)
{
    wchar_t exe[MAX_PATH], probe[MAX_PATH];
    wchar_t *slash;
    PWSTR appdata = NULL;
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);

    if (n > 0 && n < MAX_PATH) {
        slash = wcsrchr(exe, L'\\');
        if (slash) {
            *slash = 0;
            if (join(probe, MAX_PATH, exe, L"config.ini") && file_exists(probe))
                wcscpy_s(s_dir, MAX_PATH, exe);
        }
    }
    if (!s_dir[0]) {
        if (FAILED(SHGetKnownFolderPath(&FOLDERID_RoamingAppData, KF_FLAG_CREATE, NULL, &appdata)))
            return 0;
        if (!join(s_dir, MAX_PATH, appdata, APP_DIR_W)) {
            CoTaskMemFree(appdata);
            return 0;
        }
        migrate_old_folder(appdata);
        CoTaskMemFree(appdata);
        CreateDirectoryW(s_dir, NULL);
    }
    migrate_old_autostart();
    return join(s_config, MAX_PATH, s_dir, L"config.ini") &&
           join(s_words, MAX_PATH, s_dir, L"words.txt");
}

const wchar_t *sys_config_path(void) { return s_config; }
const wchar_t *sys_words_path(void)  { return s_words; }

/* Reads a whole file into a malloc'ed, NUL-terminated buffer. */
static char *read_file(const wchar_t *path, size_t *len)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    LARGE_INTEGER size;
    char *buf;
    DWORD got = 0;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    if (!GetFileSizeEx(h, &size) || size.QuadPart > 16 * 1024 * 1024) {
        CloseHandle(h);
        return NULL;
    }
    buf = (char *)malloc((size_t)size.QuadPart + 1);
    if (!buf) { CloseHandle(h); return NULL; }
    if (!ReadFile(h, buf, (DWORD)size.QuadPart, &got, NULL)) {
        free(buf);
        CloseHandle(h);
        return NULL;
    }
    CloseHandle(h);
    buf[got] = 0;
    *len = got;
    return buf;
}

/* Writes through a temporary file and renames it over the target, so a
 * crash never leaves a half-written file. */
static int write_file(const wchar_t *path, const void *data, size_t len)
{
    wchar_t tmp[MAX_PATH];
    HANDLE h;
    DWORD put = 0;
    BOOL ok;
    if (_snwprintf(tmp, MAX_PATH, L"%s.tmp", path) < 0) return 0;
    tmp[MAX_PATH - 1] = 0;
    h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(h, data, (DWORD)len, &put, NULL) && put == (DWORD)len;
    ok = FlushFileBuffers(h) && ok;
    CloseHandle(h);
    if (!ok || !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp);
        return 0;
    }
    return 1;
}

static int stat_file(const wchar_t *path, FILETIME *t, ULONGLONG *size)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &d)) return 0;
    *t = d.ftLastWriteTime;
    *size = ((ULONGLONG)d.nFileSizeHigh << 32) | d.nFileSizeLow;
    return 1;
}

/* ---- Settings ------------------------------------------------------------- */

static int write_default_config(void)
{
    size_t need = config_default_text(NULL, 0);
    char *buf = (char *)malloc(need + 1);
    int ok = 0;
    if (!buf) return 0;
    if (config_default_text(buf, need + 1) == need)
        ok = write_file(s_config, buf, need);
    free(buf);
    return ok;
}

int sys_config_load(config *c, char *msg, size_t msgcap, int keep_on_error)
{
    static config tmp;   /* large; keep it off the stack */
    char *text;
    size_t len = 0;
    FILETIME t;
    ULONGLONG size;
    int problems;

    if (msg && msgcap) msg[0] = 0;
    if (!file_exists(s_config))
        write_default_config();

    /* Stat before reading: if the file changes while we read, the next
     * poll sees a newer time and reads it again. */
    if (!stat_file(s_config, &t, &size))
        { if (!keep_on_error) config_defaults(c); return -1; }
    if ((text = read_file(s_config, &len)) == NULL) {
        /* Remember this version anyway, or a locked or oversized file
         * would trigger a reload (and reset everything) every second. */
        s_cfg_time = t;
        s_cfg_size = size;
        s_cfg_known = 1;
        if (!keep_on_error) config_defaults(c);
        return -1;
    }
    config_defaults(&tmp);
    problems = config_parse(&tmp, text, len, msg, msgcap);
    free(text);
    memcpy(c, &tmp, sizeof tmp);
    s_cfg_time = t;
    s_cfg_size = size;
    s_cfg_known = 1;
    return problems;
}

int sys_config_save(const config *c, char *err, size_t errcap)
{
    size_t need, got;
    char *buf;
    FILETIME t;
    ULONGLONG size;
    if (err && errcap) err[0] = 0;
    if (!s_config[0]) {
        if (err && errcap) strncpy_s(err, errcap, "no settings folder", _TRUNCATE);
        return 0;
    }
    need = config_write(c, NULL, 0);
    buf = (char *)malloc(need + 1);
    if (!buf) {
        if (err && errcap) strncpy_s(err, errcap, "out of memory", _TRUNCATE);
        return 0;
    }
    got = config_write(c, buf, need + 1);
    if (got != need) {
        free(buf);
        if (err && errcap) strncpy_s(err, errcap, "could not format the settings", _TRUNCATE);
        return 0;
    }
    if (!write_file(s_config, buf, need)) {
        free(buf);
        if (err && errcap) strncpy_s(err, errcap, "could not write the settings file", _TRUNCATE);
        return 0;
    }
    free(buf);
    /* Our own write is not an outside change. */
    if (stat_file(s_config, &t, &size)) {
        s_cfg_time = t;
        s_cfg_size = size;
        s_cfg_known = 1;
    }
    return 1;
}

int sys_config_changed(void)
{
    FILETIME t;
    ULONGLONG size;
    if (!stat_file(s_config, &t, &size)) return 0;
    if (!s_cfg_known) return 1;
    return CompareFileTime(&t, &s_cfg_time) != 0 || size != s_cfg_size;
}

/* ---- Words ---------------------------------------------------------------- */

int sys_words_load(predict *p)
{
    size_t len = 0;
    char *text = read_file(s_words, &len);
    int n;
    if (!text) return 0;
    n = predict_load(p, text, len);
    free(text);
    return n;
}

int sys_words_save(const predict *p)
{
    size_t cap = 64 * 1024, need;
    char *buf = (char *)malloc(cap);
    int ok;
    if (!buf) return 0;
    need = predict_save(p, buf, cap);   /* length without the terminator */
    if (need >= cap) {
        char *bigger = (char *)realloc(buf, need + 1);
        if (!bigger) { free(buf); return 0; }
        buf = bigger;
        cap = need + 1;
        need = predict_save(p, buf, cap);
        if (need >= cap) { free(buf); return 0; }
    }
    ok = write_file(s_words, buf, need);
    free(buf);
    return ok;
}

/* ---- Foreground application ----------------------------------------------- */

#define EXE_CACHE 8

typedef struct {
    HWND  hwnd;
    DWORD pid;
    char  exe[MAX_PATH];
} exe_entry;

static exe_entry s_exe_cache[EXE_CACHE];
static int       s_exe_next;

static void exe_of_pid(DWORD pid, char *out, size_t cap)
{
    wchar_t path[MAX_PATH], *name;
    DWORD n = MAX_PATH;
    HANDLE h;
    out[0] = 0;
    h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return;
    if (QueryFullProcessImageNameW(h, 0, path, &n)) {
        name = wcsrchr(path, L'\\');
        name = name ? name + 1 : path;
        CharLowerW(name);
        if (!WideCharToMultiByte(CP_UTF8, 0, name, -1, out, (int)cap, NULL, NULL))
            out[0] = 0;
    }
    CloseHandle(h);
}

HWND sys_foreground_exe(char *out, size_t cap)
{
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    int i;
    if (cap) out[0] = 0;
    if (!fg || !cap) return fg;
    GetWindowThreadProcessId(fg, &pid);
    for (i = 0; i < EXE_CACHE; i++) {
        if (s_exe_cache[i].hwnd == fg && s_exe_cache[i].pid == pid) {
            strncpy_s(out, cap, s_exe_cache[i].exe, _TRUNCATE);
            return fg;
        }
    }
    {
        exe_entry *e = &s_exe_cache[s_exe_next];
        s_exe_next = (s_exe_next + 1) % EXE_CACHE;
        e->hwnd = fg;
        e->pid = pid;
        exe_of_pid(pid, e->exe, sizeof e->exe);
        strncpy_s(out, cap, e->exe, _TRUNCATE);
    }
    return fg;
}

/* ---- Full screen ---------------------------------------------------------- */

static int is_shell_window(HWND w)
{
    wchar_t cls[64];
    if (w == GetDesktopWindow() || w == GetShellWindow()) return 1;
    if (!GetClassNameW(w, cls, 64)) return 0;
    if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
        wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
        /* Task view, Start, search and similar shell surfaces. */
        wcscmp(cls, L"XamlExplorerHostIslandWindow") == 0 ||
        wcscmp(cls, L"Windows.UI.Core.CoreWindow") == 0 ||
        wcscmp(cls, L"MultitaskingViewFrame") == 0)
        return 1;
    return 0;
}

/* Windows' own full-screen surfaces (task view, the screen snip overlay)
 * must not pause the controller: that is exactly when it is needed. */
static int is_shell_process(HWND w)
{
    static const wchar_t *const names[] = {
        L"explorer.exe", L"shellexperiencehost.exe", L"startmenuexperiencehost.exe",
        L"searchhost.exe", L"screenclippinghost.exe", L"snippingtool.exe",
        L"textinputhost.exe", L"lockapp.exe"
    };
    DWORD pid = 0;
    HANDLE h;
    wchar_t path[MAX_PATH];
    DWORD n = MAX_PATH;
    const wchar_t *base;
    size_t i;
    int hit = 0;
    GetWindowThreadProcessId(w, &pid);
    if (!pid) return 0;
    h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return 0;
    if (QueryFullProcessImageNameW(h, 0, path, &n)) {
        base = wcsrchr(path, L'\\');
        base = base ? base + 1 : path;
        for (i = 0; i < sizeof names / sizeof names[0]; i++)
            if (_wcsicmp(base, names[i]) == 0) { hit = 1; break; }
    }
    CloseHandle(h);
    return hit;
}

int sys_is_fullscreen(void)
{
    QUERY_USER_NOTIFICATION_STATE q;
    HWND fg;
    RECT wr;
    MONITORINFO mi;
    HMONITOR mon;
    LONG style;

    if (SUCCEEDED(SHQueryUserNotificationState(&q)) &&
        (q == QUNS_RUNNING_D3D_FULL_SCREEN || q == QUNS_PRESENTATION_MODE))
        return 1;

    fg = GetForegroundWindow();
    if (!fg || is_shell_window(fg) || !IsWindowVisible(fg) || IsIconic(fg)) return 0;
    if (is_shell_process(fg)) return 0;
    if (!GetWindowRect(fg, &wr)) return 0;
    mon = MonitorFromWindow(fg, MONITOR_DEFAULTTONULL);
    if (!mon) return 0;
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(mon, &mi)) return 0;
    if (wr.left > mi.rcMonitor.left || wr.top > mi.rcMonitor.top ||
        wr.right < mi.rcMonitor.right || wr.bottom < mi.rcMonitor.bottom)
        return 0;
    /* A maximised window with a title bar can cover the monitor when the
     * taskbar hides itself; that is not full screen. */
    style = GetWindowLongW(fg, GWL_STYLE);
    if (IsZoomed(fg) && (style & WS_CAPTION) == WS_CAPTION) return 0;
    return 1;
}

/* ---- Autostart ------------------------------------------------------------ */

int sys_autostart_get(void)
{
    HKEY k;
    DWORD type = 0, size = 0;
    LONG r;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, k_run_key, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS)
        return 0;
    r = RegQueryValueExW(k, APP_NAME_W, NULL, &type, NULL, &size);
    RegCloseKey(k);
    return r == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && size > 2;
}

int sys_autostart_set(int on)
{
    return sys_autostart_set_exe(on, NULL);
}

int sys_autostart_set_exe(int on, const wchar_t *path)
{
    HKEY k;
    LONG r;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, k_run_key, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) !=
        ERROR_SUCCESS)
        return 0;
    if (on) {
        wchar_t exe[MAX_PATH], cmd[MAX_PATH + 4];
        if (path) {
            if (wcslen(path) >= MAX_PATH) { RegCloseKey(k); return 0; }
            wcscpy_s(exe, MAX_PATH, path);
        } else {
            DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
            if (n == 0 || n >= MAX_PATH) { RegCloseKey(k); return 0; }
        }
        _snwprintf(cmd, MAX_PATH + 4, L"\"%s\"", exe);
        cmd[MAX_PATH + 3] = 0;
        r = RegSetValueExW(k, APP_NAME_W, 0, REG_SZ, (const BYTE *)cmd,
                           (DWORD)((wcslen(cmd) + 1) * sizeof(wchar_t)));
    } else {
        r = RegDeleteValueW(k, APP_NAME_W);
        if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
    }
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}

/* ---- Misc ----------------------------------------------------------------- */

int sys_ui_turkish(void)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_TURKISH;
}

void sys_open(const wchar_t *path_or_url)
{
    HINSTANCE r = ShellExecuteW(NULL, L"open", path_or_url, NULL, NULL, SW_SHOWNORMAL);
    if ((INT_PTR)r <= 32 && wcsncmp(path_or_url, L"http", 4) != 0) {
        /* No program is registered for the file type: use Notepad. */
        ShellExecuteW(NULL, L"open", L"notepad.exe", path_or_url, NULL, SW_SHOWNORMAL);
    }
}

void sys_utf8_to_wide(const char *s, wchar_t *out, int cap)
{
    if (cap <= 0) return;
    out[0] = 0;
    if (!s) return;
    if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap)) {
        /* Too long: convert what fits. */
        int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
        if (n > 0) {
            wchar_t *tmp = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
            if (tmp) {
                MultiByteToWideChar(CP_UTF8, 0, s, -1, tmp, n);
                wcsncpy_s(out, (size_t)cap, tmp, _TRUNCATE);
                free(tmp);
            }
        }
    }
}

double sys_now_ms(void)
{
    static LARGE_INTEGER freq;
    LARGE_INTEGER c;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)freq.QuadPart;
}
