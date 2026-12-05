/* SPDX-License-Identifier: GPL-3.0-only */
#include "inject.h"
#include "core/mapper.h"

typedef struct {
    unsigned char vk;
    unsigned char ext;   /* needs KEYEVENTF_EXTENDEDKEY */
} vk_entry;

static const vk_entry k_vk[KEY_COUNT] = {
    [KEY_A] = {'A', 0}, [KEY_B] = {'B', 0}, [KEY_C] = {'C', 0}, [KEY_D] = {'D', 0},
    [KEY_E] = {'E', 0}, [KEY_F] = {'F', 0}, [KEY_G] = {'G', 0}, [KEY_H] = {'H', 0},
    [KEY_I] = {'I', 0}, [KEY_J] = {'J', 0}, [KEY_K] = {'K', 0}, [KEY_L] = {'L', 0},
    [KEY_M] = {'M', 0}, [KEY_N] = {'N', 0}, [KEY_O] = {'O', 0}, [KEY_P] = {'P', 0},
    [KEY_Q] = {'Q', 0}, [KEY_R] = {'R', 0}, [KEY_S] = {'S', 0}, [KEY_T] = {'T', 0},
    [KEY_U] = {'U', 0}, [KEY_V] = {'V', 0}, [KEY_W] = {'W', 0}, [KEY_X] = {'X', 0},
    [KEY_Y] = {'Y', 0}, [KEY_Z] = {'Z', 0},
    [KEY_0] = {'0', 0}, [KEY_1] = {'1', 0}, [KEY_2] = {'2', 0}, [KEY_3] = {'3', 0},
    [KEY_4] = {'4', 0}, [KEY_5] = {'5', 0}, [KEY_6] = {'6', 0}, [KEY_7] = {'7', 0},
    [KEY_8] = {'8', 0}, [KEY_9] = {'9', 0},
    [KEY_F1] = {VK_F1, 0}, [KEY_F2] = {VK_F2, 0}, [KEY_F3] = {VK_F3, 0},
    [KEY_F4] = {VK_F4, 0}, [KEY_F5] = {VK_F5, 0}, [KEY_F6] = {VK_F6, 0},
    [KEY_F7] = {VK_F7, 0}, [KEY_F8] = {VK_F8, 0}, [KEY_F9] = {VK_F9, 0},
    [KEY_F10] = {VK_F10, 0}, [KEY_F11] = {VK_F11, 0}, [KEY_F12] = {VK_F12, 0},
    [KEY_ENTER] = {VK_RETURN, 0}, [KEY_ESCAPE] = {VK_ESCAPE, 0},
    [KEY_BACKSPACE] = {VK_BACK, 0}, [KEY_TAB] = {VK_TAB, 0}, [KEY_SPACE] = {VK_SPACE, 0},
    [KEY_INSERT] = {VK_INSERT, 1}, [KEY_DELETE] = {VK_DELETE, 1},
    [KEY_HOME] = {VK_HOME, 1}, [KEY_END] = {VK_END, 1},
    [KEY_PAGE_UP] = {VK_PRIOR, 1}, [KEY_PAGE_DOWN] = {VK_NEXT, 1},
    [KEY_LEFT] = {VK_LEFT, 1}, [KEY_RIGHT] = {VK_RIGHT, 1},
    [KEY_UP] = {VK_UP, 1}, [KEY_DOWN] = {VK_DOWN, 1},
    [KEY_CTRL] = {VK_LCONTROL, 0}, [KEY_SHIFT] = {VK_LSHIFT, 0},
    [KEY_ALT] = {VK_LMENU, 0}, [KEY_SUPER] = {VK_LWIN, 1},
    [KEY_CAPS_LOCK] = {VK_CAPITAL, 0}, [KEY_PRINT_SCREEN] = {VK_SNAPSHOT, 1},
    [KEY_CONTEXT_MENU] = {VK_APPS, 1},
    [KEY_VOLUME_UP] = {VK_VOLUME_UP, 1}, [KEY_VOLUME_DOWN] = {VK_VOLUME_DOWN, 1},
    [KEY_VOLUME_MUTE] = {VK_VOLUME_MUTE, 1},
    [KEY_MEDIA_PLAY_PAUSE] = {VK_MEDIA_PLAY_PAUSE, 1},
    [KEY_MEDIA_NEXT] = {VK_MEDIA_NEXT_TRACK, 1},
    [KEY_MEDIA_PREV] = {VK_MEDIA_PREV_TRACK, 1},
    [KEY_MEDIA_STOP] = {VK_MEDIA_STOP, 1},
    [KEY_BROWSER_BACK] = {VK_BROWSER_BACK, 1},
    [KEY_BROWSER_FORWARD] = {VK_BROWSER_FORWARD, 1},
    [KEY_BROWSER_REFRESH] = {VK_BROWSER_REFRESH, 1},
    [KEY_BROWSER_HOME] = {VK_BROWSER_HOME, 1},
};

#define MOUSE_BUTTONS 5

static int s_key_count[KEY_COUNT];
static int s_btn_count[MOUSE_BUTTONS];

static int key_valid(unsigned k)
{
    return k > KEY_NONE && k < KEY_COUNT && k_vk[k].vk != 0;
}

static void make_key(INPUT *in, unsigned k, int up)
{
    const vk_entry *e = &k_vk[k];
    ZeroMemory(in, sizeof *in);
    in->type = INPUT_KEYBOARD;
    in->ki.wVk = e->vk;
    in->ki.wScan = (WORD)(MapVirtualKeyW(e->vk, MAPVK_VK_TO_VSC) & 0xFF);
    in->ki.dwFlags = (e->ext ? KEYEVENTF_EXTENDEDKEY : 0) | (up ? KEYEVENTF_KEYUP : 0);
    in->ki.dwExtraInfo = INJ_MAGIC;
}

static void make_unit(INPUT *in, WORD unit, int up)
{
    ZeroMemory(in, sizeof *in);
    in->type = INPUT_KEYBOARD;
    in->ki.wScan = unit;
    in->ki.dwFlags = KEYEVENTF_UNICODE | (up ? KEYEVENTF_KEYUP : 0);
    in->ki.dwExtraInfo = INJ_MAGIC;
}

static void send(INPUT *in, int n)
{
    if (n > 0)
        SendInput((UINT)n, in, sizeof(INPUT));
}

void inj_keys_down(const unsigned short *keys, int n)
{
    INPUT in[ACTION_MAX_KEYS];
    int i, c = 0;
    if (n > ACTION_MAX_KEYS) n = ACTION_MAX_KEYS;
    for (i = 0; i < n; i++) {
        unsigned k = keys[i];
        if (!key_valid(k)) continue;
        if (s_key_count[k]++ == 0)
            make_key(&in[c++], k, 0);
    }
    send(in, c);
}

void inj_keys_up(const unsigned short *keys, int n)
{
    INPUT in[ACTION_MAX_KEYS];
    int i, c = 0;
    if (n > ACTION_MAX_KEYS) n = ACTION_MAX_KEYS;
    for (i = n - 1; i >= 0; i--) {
        unsigned k = keys[i];
        if (!key_valid(k) || s_key_count[k] == 0) continue;
        if (--s_key_count[k] == 0)
            make_key(&in[c++], k, 1);
    }
    send(in, c);
}

void inj_keys_repeat(const unsigned short *keys, int n)
{
    INPUT in;
    unsigned k;
    if (n <= 0) return;
    k = keys[n - 1];
    if (!key_valid(k) || s_key_count[k] == 0) return;
    make_key(&in, k, 0);
    send(&in, 1);
}

void inj_keys_tap(const unsigned short *keys, int n)
{
    INPUT in[ACTION_MAX_KEYS * 2];
    int i, c = 0;
    if (n > ACTION_MAX_KEYS) n = ACTION_MAX_KEYS;
    /* A key we already hold for another binding is neither pressed nor
     * released here, so the other binding keeps it. */
    for (i = 0; i < n; i++)
        if (key_valid(keys[i]) && s_key_count[keys[i]] == 0)
            make_key(&in[c++], keys[i], 0);
    for (i = n - 1; i >= 0; i--)
        if (key_valid(keys[i]) && s_key_count[keys[i]] == 0)
            make_key(&in[c++], keys[i], 1);
    send(in, c);
}

void inj_key_tap(key_code k)
{
    unsigned short key = (unsigned short)k;
    inj_keys_tap(&key, 1);
}

void inj_char(unsigned cp)
{
    INPUT in[4];
    int c = 0;
    switch (cp) {
    case ' ':  inj_key_tap(KEY_SPACE); return;
    case '\t': inj_key_tap(KEY_TAB); return;
    case '\r':
    case '\n': inj_key_tap(KEY_ENTER); return;
    case '\b': inj_key_tap(KEY_BACKSPACE); return;
    default: break;
    }
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return;
    if (cp >= 0x10000) {
        unsigned v = cp - 0x10000;
        WORD hi = (WORD)(0xD800 + (v >> 10));
        WORD lo = (WORD)(0xDC00 + (v & 0x3FF));
        make_unit(&in[c++], hi, 0);
        make_unit(&in[c++], lo, 0);
        make_unit(&in[c++], hi, 1);
        make_unit(&in[c++], lo, 1);
    } else {
        make_unit(&in[c++], (WORD)cp, 0);
        make_unit(&in[c++], (WORD)cp, 1);
    }
    send(in, c);
}

void inj_text_utf8(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    while (p && *p) {
        unsigned cp;
        int extra;
        if (*p < 0x80)      { cp = *p; extra = 0; }
        else if (*p < 0xC0) { p++; continue; }
        else if (*p < 0xE0) { cp = *p & 0x1Fu; extra = 1; }
        else if (*p < 0xF0) { cp = *p & 0x0Fu; extra = 2; }
        else                { cp = *p & 0x07u; extra = 3; }
        p++;
        while (extra > 0 && (*p & 0xC0) == 0x80) {
            cp = (cp << 6) | (*p & 0x3Fu);
            p++;
            extra--;
        }
        if (extra == 0)
            inj_char(cp);
    }
}

void inj_mouse_to(int x, int y)
{
    INPUT in;
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    LONGLONG nx, ny;
    if (vw <= 0 || vh <= 0) return;
    if (x < vx) x = vx;
    if (y < vy) y = vy;
    if (x > vx + vw - 1) x = vx + vw - 1;
    if (y > vy + vh - 1) y = vy + vh - 1;
    /* Normalised 0..65535; aim at the middle of the target pixel so the
     * system's back conversion lands exactly on it. */
    nx = ((LONGLONG)(x - vx) * 65536 + 32768) / vw;
    ny = ((LONGLONG)(y - vy) * 65536 + 32768) / vh;
    if (nx > 65535) nx = 65535;
    if (ny > 65535) ny = 65535;
    ZeroMemory(&in, sizeof in);
    in.type = INPUT_MOUSE;
    in.mi.dx = (LONG)nx;
    in.mi.dy = (LONG)ny;
    in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    in.mi.dwExtraInfo = INJ_MAGIC;
    send(&in, 1);
}

void inj_mouse_move(int dx, int dy)
{
    POINT p;
    if (dx == 0 && dy == 0) return;
    if (!GetCursorPos(&p)) return;
    inj_mouse_to(p.x + dx, p.y + dy);
}

static void send_button(int button, int down)
{
    INPUT in;
    ZeroMemory(&in, sizeof in);
    in.type = INPUT_MOUSE;
    in.mi.dwExtraInfo = INJ_MAGIC;
    switch (button) {
    case MOUSE_LEFT:   in.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP; break;
    case MOUSE_RIGHT:  in.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP; break;
    case MOUSE_MIDDLE: in.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP; break;
    case MOUSE_X1:
    case MOUSE_X2:
        in.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
        in.mi.mouseData = button == MOUSE_X1 ? XBUTTON1 : XBUTTON2;
        break;
    default: return;
    }
    send(&in, 1);
}

void inj_mouse_button(int button, int down)
{
    if (button < 0 || button >= MOUSE_BUTTONS) return;
    if (down) {
        if (s_btn_count[button]++ == 0)
            send_button(button, 1);
    } else if (s_btn_count[button] > 0) {
        if (--s_btn_count[button] == 0)
            send_button(button, 0);
    }
}

void inj_wheel(int wheel, int hwheel)
{
    INPUT in[2];
    int c = 0;
    if (wheel != 0) {
        ZeroMemory(&in[c], sizeof in[c]);
        in[c].type = INPUT_MOUSE;
        in[c].mi.dwFlags = MOUSEEVENTF_WHEEL;
        in[c].mi.mouseData = (DWORD)wheel;
        in[c].mi.dwExtraInfo = INJ_MAGIC;
        c++;
    }
    if (hwheel != 0) {
        ZeroMemory(&in[c], sizeof in[c]);
        in[c].type = INPUT_MOUSE;
        in[c].mi.dwFlags = MOUSEEVENTF_HWHEEL;
        in[c].mi.mouseData = (DWORD)hwheel;
        in[c].mi.dwExtraInfo = INJ_MAGIC;
        c++;
    }
    send(in, c);
}

void inj_release_all(void)
{
    INPUT in[KEY_COUNT];
    int c = 0, k, b;
    for (b = 0; b < MOUSE_BUTTONS; b++) {
        if (s_btn_count[b] > 0) {
            s_btn_count[b] = 0;
            send_button(b, 0);
        }
    }
    /* Main keys first, modifiers last, so nothing turns into a stray
     * shortcut while lifting. */
    for (k = KEY_NONE + 1; k < KEY_COUNT; k++)
        if (s_key_count[k] > 0 && !key_is_modifier((key_code)k)) {
            s_key_count[k] = 0;
            make_key(&in[c++], (unsigned)k, 1);
        }
    for (k = KEY_NONE + 1; k < KEY_COUNT; k++)
        if (s_key_count[k] > 0) {
            s_key_count[k] = 0;
            make_key(&in[c++], (unsigned)k, 1);
        }
    send(in, c);
}

int inj_anything_held(void)
{
    int i;
    for (i = 0; i < MOUSE_BUTTONS; i++) if (s_btn_count[i]) return 1;
    for (i = 0; i < KEY_COUNT; i++) if (s_key_count[i]) return 1;
    return 0;
}
