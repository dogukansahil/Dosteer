/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * Renders every overlay state to PNG files so the drawing can be checked
 * without a controller. Shows no window, sends no input and activates
 * nothing.
 *
 *   overlay_preview [output folder]     (default: build\windows\preview)
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "platform/win32/ui_internal.h"
#include "core/config.h"
#include "core/flower.h"
#include "core/catalog.h"
#include "version.h"

static wchar_t out_dir[MAX_PATH];
static int failures;

static void make_dirs(const wchar_t *path)
{
    wchar_t buf[MAX_PATH];
    size_t i, n = wcslen(path);
    if (n >= MAX_PATH) return;
    for (i = 0; i <= n; i++) {
        buf[i] = path[i];
        if (path[i] == L'\\' || path[i] == L'/' || path[i] == 0) {
            buf[i] = 0;
            if (i > 0 && buf[i - 1] != L':') CreateDirectoryW(buf, NULL);
            buf[i] = path[i];
        }
    }
}

static void render(int which, const wchar_t *name, const void *arg, float s, int backdrop)
{
    wchar_t path[MAX_PATH];
    _snwprintf(path, MAX_PATH, L"%ls\\%ls.png", out_dir, name);
    path[MAX_PATH - 1] = 0;
    if (ui_debug_render_png(which, path, arg, s, backdrop)) {
        wprintf(L"wrote %ls\n", path);
    } else {
        wprintf(L"FAILED %ls\n", path);
        failures++;
    }
}

static void osk(const wchar_t *name, const char *lang, int petal, int layer, int caps,
                const char (*sugg)[PREDICT_WORD_MAX], int n, int sel, int password, float s)
{
    flower f;
    osk_view v;
    flower_init(&f, lang);
    f.petal = petal;
    f.layer = layer;
    f.caps_lock = caps;
    f.symbols = layer == FLOWER_SYMBOLS;
    memset(&v, 0, sizeof v);
    v.fl = &f;
    v.sugg = sugg;
    v.sugg_count = n;
    v.sugg_sel = sel;
    v.password = password;
    render(UI_DEBUG_OSK, name, &v, s, 1);
}

/* Settings window pages and dialogs. focus is the n-th item that can take
 * focus (the five sidebar pages come first), or the n-th item of an open
 * dialog. */
static void settings_previews(void)
{
    static config scfg;
    ui_debug_settings ds;
    config_defaults(&scfg);
    /* make the default profile show the "types a letter" warning once */
    action_parse(&scfg.profiles[0].base[PAD_WEST].hold, "keys f");
    memset(&ds, 0, sizeof ds);
    ds.cfg = &scfg;
    ds.page = 0; ds.focus = 6;                    /* second toggle */
    render(UI_DEBUG_SETTINGS, L"settings_general", &ds, 1.0f, 0);
    ds.page = 1; ds.focus = 5;                    /* pointer speed slider */
    render(UI_DEBUG_SETTINGS, L"settings_pointer", &ds, 1.0f, 0);
    ds.page = 2; ds.focus = 14;                   /* a chip in the button grid */
    render(UI_DEBUG_SETTINGS, L"settings_buttons", &ds, 1.0f, 0);
    ds.profile = 1; ds.focus = 9;                 /* browser profile, name field */
    render(UI_DEBUG_SETTINGS, L"settings_buttons_browser", &ds, 1.0f, 0);
    ds.profile = 0;
    ds.modal = UI_DSET_PICKER; ds.group = CAT_WINDOWS; ds.focus = 10;
    render(UI_DEBUG_SETTINGS, L"settings_picker", &ds, 1.0f, 0);
    ds.modal = UI_DSET_KEYS; ds.focus = 1;
    render(UI_DEBUG_SETTINGS, L"settings_keys", &ds, 1.0f, 0);
    ds.modal = UI_DSET_BUTTON; ds.focus = 4;
    render(UI_DEBUG_SETTINGS, L"settings_combo", &ds, 1.0f, 0);
    ds.modal = UI_DSET_APPS; ds.focus = 2;
    render(UI_DEBUG_SETTINGS, L"settings_apps", &ds, 1.0f, 0);
    ds.modal = UI_DSET_NONE;
    ds.page = 3; ds.focus = 6;
    render(UI_DEBUG_SETTINGS, L"settings_radial", &ds, 1.0f, 0);
    ds.page = 4; ds.focus = 5;
    render(UI_DEBUG_SETTINGS, L"settings_about", &ds, 1.0f, 0);
    ds.modal = UI_DSET_CONFIRM; ds.focus = 1;
    render(UI_DEBUG_SETTINGS, L"settings_confirm", &ds, 1.0f, 0);
    ds.modal = UI_DSET_NONE;
    ds.page = 2; ds.focus = 14;
    render(UI_DEBUG_SETTINGS, L"settings_buttons_150", &ds, 1.5f, 0);
    ds.w = 980; ds.h = 640; ds.focus = 40;        /* smallest window, scrolled */
    render(UI_DEBUG_SETTINGS, L"settings_buttons_min", &ds, 1.0f, 0);
}

int wmain(int argc, wchar_t **argv)
{
    static const char en_sugg[3][PREDICT_WORD_MAX] = { "the", "there", "therefore" };
    static const char en_caps[3][PREDICT_WORD_MAX] = { "Thanks", "That", "Thursday" };
    static const char tr_sugg[3][PREDICT_WORD_MAX] = { "\xc5\x9fimdi", "\xc3\xa7\xc3\xbcnk\xc3\xbc",
                                                       "\xc4\x9f\xc3\xbczel" };   /* şimdi çünkü ğüzel */
    static const char tr_up[2][PREDICT_WORD_MAX] = { "\xc4\xb0stanbul", "I\xc5\x9fIk" };  /* İstanbul IşIk */
    config cfg;
    ui_debug_radial rad;
    ui_debug_card cards[7];
    ui_debug_switcher sw;

    setvbuf(stdout, NULL, _IONBF, 0);   /* progress shows even if a render crashes */
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    lstrcpynW(out_dir, argc > 1 ? argv[1] : L"build\\windows\\preview", MAX_PATH);
    make_dirs(out_dir);

    if (!ui_init(GetModuleHandleW(NULL))) {
        fwprintf(stderr, L"ui_init failed\n");
        return 1;
    }

    settings_previews();

    /* flower keyboard */
    osk(L"osk_en_idle", "en", -1, FLOWER_LOWER, 0, NULL, 0, -1, 0, 1.0f);
    osk(L"osk_en_petal0", "en", 0, FLOWER_LOWER, 0, en_sugg, 3, 0, 0, 1.0f);
    osk(L"osk_en_petal3_upper_caps", "en", 3, FLOWER_UPPER, 1, en_caps, 3, 2, 0, 1.0f);
    osk(L"osk_en_symbols_petal6", "en", 6, FLOWER_SYMBOLS, 0, NULL, 0, -1, 0, 1.0f);
    osk(L"osk_en_password", "en", 1, FLOWER_LOWER, 0, en_sugg, 3, 0, 1, 1.0f);
    osk(L"osk_tr_petal2", "tr", 2, FLOWER_LOWER, 0, tr_sugg, 3, 1, 0, 1.0f);
    osk(L"osk_tr_upper_petal5", "tr", 5, FLOWER_UPPER, 0, tr_up, 2, 0, 0, 1.0f);
    osk(L"osk_tr_symbols", "tr", -1, FLOWER_SYMBOLS, 0, NULL, 0, -1, 0, 1.0f);
    osk(L"osk_en_petal4_150", "en", 4, FLOWER_LOWER, 0, en_sugg, 2, 1, 0, 1.5f);

    /* radial menu with the default items */
    config_defaults(&cfg);
    rad.items = cfg.radial;
    rad.count = cfg.radial_count;
    rad.selected = -1;
    render(UI_DEBUG_RADIAL, L"radial_none", &rad, 1.0f, 1);
    rad.selected = 2;
    render(UI_DEBUG_RADIAL, L"radial_sel2", &rad, 1.0f, 1);
    rad.selected = 5;
    render(UI_DEBUG_RADIAL, L"radial_sel5_150", &rad, 1.5f, 1);
    rad.count = 5;
    strcpy(cfg.radial[4].label, "Kapat \xc4\xb0\xc5\x9fle\xc3\xa7");   /* Turkish label */
    rad.selected = 4;
    render(UI_DEBUG_RADIAL, L"radial_5_tr", &rad, 1.0f, 1);

    /* toast and flash */
    render(UI_DEBUG_TOAST, L"toast_paused", APP_NAME_W L" paused", 1.0f, 1);
    render(UI_DEBUG_TOAST, L"toast_tr", L"Duraklat\x131ld\x131: \x15f\x131k \xe7\xf6z\xfcm \x130\x11f", 1.5f, 1);
    render(UI_DEBUG_FLASH, L"nav_flash", NULL, 1.0f, 1);
    render(UI_DEBUG_TOAST, L"toast_transparent", L"Keyboard: English", 1.0f, 0);

    /* layer hints, built from the default settings exactly as the program does */
    {
        static config hcfg;
        static const struct { int held; const wchar_t *name; float s; int prof; } hs[] = {
            { PAD_BACK, L"hint_back", 1.0f, 0 }, { PAD_BACK, L"hint_back_150", 1.5f, 0 },
            { PAD_RT, L"hint_rt", 1.0f, 0 }, { PAD_LT, L"hint_lt", 1.0f, 0 },
            { PAD_LB, L"hint_lb", 1.0f, 0 },
            { PAD_LT, L"hint_lt_browser", 1.0f, 1 } };
        size_t k;
        config_defaults(&hcfg);
        for (k = 0; k < sizeof hs / sizeof hs[0]; k++) {
            static hint_item items[PAD_BUTTON_COUNT];
            const profile *pr = &hcfg.profiles[hs[k].prof];
            ui_debug_hint hd;
            int bt, n = 0;
            for (bt = 0; bt < PAD_BUTTON_COUNT; bt++) {
                const action *la = &pr->layer[hs[k].held][bt];
                if (la->type == ACT_NONE) continue;
                memset(&items[n], 0, sizeof items[n]);
                items[n].button = (unsigned char)bt;
                if (pr->layer_label[hs[k].held][bt][0])
                    strncpy(items[n].label, pr->layer_label[hs[k].held][bt], HINT_LABEL_MAX - 1);
                else
                    action_label(la, items[n].label, HINT_LABEL_MAX);
                n++;
            }
            hd.held = hs[k].held; hd.items = items; hd.count = n;
            render(UI_DEBUG_HINT, hs[k].name, &hd, hs[k].s, 1);
        }
    }

    /* controls guide, with the items main.c passes */
    {
        static guide_item gi[] = {
            { PAD_LT, "Previous tab", "Hold: media" },
            { PAD_LB, "Left click", "Hold + d-pad: window size" },
            { PAD_BACK, "All windows", "Hold: window tools" },
            { PAD_LSTICK, "Move the pointer", "Press: middle click" },
            { PAD_UP, "Arrow up", "" }, { PAD_DOWN, "Arrow down", "" },
            { PAD_LEFT, "Arrow left", "" }, { PAD_RIGHT, "Arrow right", "" },
            { PAD_RT, "Next tab", "Hold: tabs and pages" },
            { PAD_RB, "Right click", "" },
            { PAD_START, "Start menu", "Hold 1 s: pause" },
            { PAD_NORTH, "Keyboard", "Hold: address bar" }, { PAD_EAST, "Back", "" },
            { PAD_WEST, "Command menu", "Hold, aim, release" }, { PAD_SOUTH, "Click", "Hold to drag" },
            { PAD_RSTICK, "Scroll", "Press: voice typing" } };
        ui_debug_guide gd;
        gd.items = gi;
        gd.count = (int)(sizeof gi / sizeof gi[0]);
        gd.work_w = 1920; gd.work_h = 1032;
        render(UI_DEBUG_GUIDE, L"guide", &gd, 1.0f, 1);
        render(UI_DEBUG_GUIDE, L"guide_150", &gd, 1.5f, 1);
        gd.work_w = 3840; gd.work_h = 2088;
        render(UI_DEBUG_GUIDE, L"guide_4k_200", &gd, 2.0f, 1);
        /* long labels, and the last three buttons (west, south, rstick) missing */
        strcpy(gi[0].more, "Pull gently to slow the pointer down a lot");
        strcpy(gi[3].main, "Move the mouse pointer around the screen");
        strcpy(gi[10].more, "Hold one second to pause everything");
        strcpy(gi[12].main, "Go back to the previous page or folder");
        gd.work_w = 1920; gd.work_h = 1032;
        gd.count = 13;
        render(UI_DEBUG_GUIDE, L"guide_long", &gd, 1.0f, 1);
    }

    /* switcher with placeholder thumbnails */
    memset(cards, 0, sizeof cards);
    cards[0].title = L"Documents - File Explorer";        cards[0].thumb_w = 1600; cards[0].thumb_h = 1000;
    cards[1].title = L"Notes.txt - Notepad";              cards[1].thumb_w = 1200; cards[1].thumb_h = 900;
    cards[2].title = L"\x130\x15fler ve \xe7\xf6z\xfcmler: \x11f\xfc\xe7l\xfc bir ba\x15fl\x131k \xf6rne\x11fi";
    cards[2].thumb_w = 1920; cards[2].thumb_h = 1080;
    cards[3].title = L"Calculator";                       cards[3].thumb_w = 400;  cards[3].thumb_h = 640;
    cards[4].title = L"Minimised window";                 cards[4].thumb_w = 0;    cards[4].thumb_h = 0;
    cards[5].title = L"Settings";                         cards[5].thumb_w = 1100; cards[5].thumb_h = 800;
    cards[6].title = L"A very long window title that will not fit on the card at all";
    cards[6].thumb_w = 1600; cards[6].thumb_h = 1000;
    {
        int i;
        LPCWSTR ids[4] = { (LPCWSTR)IDI_APPLICATION, (LPCWSTR)IDI_INFORMATION, (LPCWSTR)IDI_WARNING,
                           (LPCWSTR)IDI_SHIELD };
        for (i = 0; i < 7; i++) cards[i].icon = LoadIconW(NULL, ids[i % 4]);
    }
    sw.cards = cards;
    sw.count = 7;
    sw.selected = 1;
    render(UI_DEBUG_SWITCHER, L"switcher_7", &sw, 1.0f, 1);
    sw.count = 2;
    sw.selected = 1;
    render(UI_DEBUG_SWITCHER, L"switcher_2", &sw, 1.0f, 1);

    ui_shutdown();
    return failures ? 1 : 0;
}
