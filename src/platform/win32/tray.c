/* SPDX-License-Identifier: GPL-3.0-only */
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <wchar.h>
#include "tray.h"
#include "version.h"

#define TRAY_UID 1

static NOTIFYICONDATAW s_nid;
static HICON           s_icon;
static int             s_added;

static HICON load_icon(HINSTANCE inst)
{
    HICON icon = NULL;
    if (SUCCEEDED(LoadIconMetric(inst, MAKEINTRESOURCEW(IDI_APP), LIM_SMALL, &icon)))
        return icon;
    icon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                             GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    return icon ? icon : LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
}

int tray_add(HWND hwnd, UINT msg, HINSTANCE inst)
{
    if (!s_icon) s_icon = load_icon(inst);
    ZeroMemory(&s_nid, sizeof s_nid);
    s_nid.cbSize = sizeof s_nid;
    s_nid.hWnd = hwnd;
    s_nid.uID = TRAY_UID;
    s_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    s_nid.uCallbackMessage = msg;
    s_nid.hIcon = s_icon;
    wcsncpy_s(s_nid.szTip, ARRAYSIZE(s_nid.szTip), APP_NAME_W, _TRUNCATE);
    tray_readd();
    return s_added;
}

void tray_readd(void)
{
    if (!s_nid.hWnd) return;
    s_added = Shell_NotifyIconW(NIM_ADD, &s_nid) ? 1 : 0;
    if (s_added) {
        s_nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &s_nid);
    }
}

void tray_remove(void)
{
    if (s_added) Shell_NotifyIconW(NIM_DELETE, &s_nid);
    s_added = 0;
    if (s_icon) {
        DestroyIcon(s_icon);
        s_icon = NULL;
    }
}

void tray_set_tip(const wchar_t *text)
{
    if (!s_nid.hWnd || wcsncmp(s_nid.szTip, text, ARRAYSIZE(s_nid.szTip) - 1) == 0) return;
    wcsncpy_s(s_nid.szTip, ARRAYSIZE(s_nid.szTip), text, _TRUNCATE);
    if (s_added) Shell_NotifyIconW(NIM_MODIFY, &s_nid);
}

int tray_menu(const tray_menu_state *st)
{
    HMENU m = CreatePopupMenu();
    POINT pt;
    int cmd;
    if (!m) return TRAY_CMD_NONE;

    AppendMenuW(m, MF_STRING | (st->enabled ? MF_CHECKED : 0), TRAY_CMD_ENABLED, L"&Enabled");
    if (st->profile && st->profile[0]) {
        wchar_t line[96];
        _snwprintf(line, ARRAYSIZE(line), L"Profile: %s", st->profile);
        line[ARRAYSIZE(line) - 1] = 0;
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, line);
    }
    AppendMenuW(m, MF_STRING | (st->magnet ? MF_CHECKED : 0), TRAY_CMD_MAGNET, L"Pointer &magnet");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, TRAY_CMD_SETTINGS, L"&Settings...");
    AppendMenuW(m, MF_STRING, TRAY_CMD_RELOAD, L"&Reload settings");
    AppendMenuW(m, MF_STRING | (st->autostart ? MF_CHECKED : 0), TRAY_CMD_AUTOSTART,
                L"Start with &Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, TRAY_CMD_HELP, L"Show &controls");
    AppendMenuW(m, MF_STRING, TRAY_CMD_ABOUT, L"&About");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, TRAY_CMD_QUIT, L"&Quit");

    /* Bold: what a double click on the icon does. */
    SetMenuDefaultItem(m, TRAY_CMD_SETTINGS, FALSE);

    GetCursorPos(&pt);
    /* Without this the menu does not close when the user clicks elsewhere. */
    SetForegroundWindow(s_nid.hWnd);
    cmd = (int)TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON |
                                    (GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN),
                                pt.x, pt.y, s_nid.hWnd, NULL);
    PostMessageW(s_nid.hWnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    return cmd;
}
