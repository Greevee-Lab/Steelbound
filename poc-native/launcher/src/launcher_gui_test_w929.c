/* launcher_gui_test_w929.c - W929 LAUNCHER-PHOTOS-PAGE: GUI-Selbsttest (Fall 74br). Laeuft im offenen Test-Fenster
 * (ausserhalb des Bildschirms, ohne Fokus), keine Dateien, keine Eingaben.
 * Die Karte "Photos & screenshots" steht auf einer eigenen Seite Photos (vorher unter Ton auf Audio):
 *  1 Navigation beider Spiele: Photos direkt nach Music (SB vor Extras, LoC vor Multiplayer), voller Abstand NAV_PITCH,
 *    Strg+Tab Music -> Photos -> naechster Punkt und zurueck, Seitenname "photos", Symbol Kamera, Text EN "Photos" /
 *    DE "Fotos"; LoC mit offenen Multiplayer-Unterpunkten endet die Leiste im Fenster.
 *  2 Seite: alle Elemente der Karte (Ordner, Browse, Open folder, View, Size, Format, Bildformat, Cinematic, Grain GIF,
 *    Replay-Schalter, HUD, Experimental-Symbol) sichtbar nur auf Photos (nicht Audio), innerhalb der Karte, Karte vor
 *    der Fusszeile. Audio: nur noch Ton - jedes Element der Seite liegt in der Tonkarte (keine Luecke, kein Rest).
 *  3 Layout 1366x768 bei 100/125/150 % (Arbeitsflaeche ohne Taskleiste), EN/DE, SB/LoC: Fenster passt, Photos und
 *    Audio ohne Element ausserhalb/Ueberlappung, gemalte Beschriftungen, Kartentitel, Hinweise und Schaltertexte passen. */
#include "launcher_gui_int.h"

static const int kW929Ids[] = { ID_PH_DIR,   ID_PH_BROWSE, ID_PH_OPEN, ID_PH_VIEW,  ID_PH_RES,   ID_PH_FMT,
                                ID_PH_ASP,   ID_PH_CSELF,  ID_GG_SIZE, ID_GG_SECS,  ID_RP_LABEL, ID_RP_LOGO,
                                ID_WM_MEDIA, ID_PH_HUD,    ID_XEXP_PHOTO };
#define W929_NIDS ((int)(sizeof kW929Ids / sizeof kW929Ids[0]))

static int w929_shown(int id)
{
    const uictl_t *u = ui_find(id);
    return u && IsWindowVisible(u->h);
}

/* 1: Leiste, Strg+Tab, Name, Symbol */
static void w929_nav(char *why, size_t cap)
{
    int g;
    if (gui_page_from_name("photos") != P_PHOTOS || strcmp(gui_page_key(P_PHOTOS), "photos") != 0 ||
        kPageIcon[P_PHOTOS] != 0xE722) {
        strcpy_s(why, cap, "W929 1: Seitenname/Symbol");
        return;
    }
    for (g = 0; g < 2 && !why[0]; g++) {
        const char *gn = g ? "LoC" : "SB";
        int li;
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        show_page(P_PHOTOS);
        pump();
        if (g_page != P_PHOTOS || !w929_shown(ID_NAV0 + P_PHOTOS)) {
            _snprintf_s(why, cap, _TRUNCATE, "W929 1 %s: Seite %d, Leistenpunkt %d", gn, g_page,
                        w929_shown(ID_NAV0 + P_PHOTOS));
            return;
        }
        if (nav_next(P_MUSIC, 1) != P_PHOTOS || nav_next(P_PHOTOS, -1) != P_MUSIC ||
            nav_next(P_PHOTOS, 1) != (g ? P_LNET : P_EXTRAS) || nav_order_n() != (g ? 13 : 12)) {
            _snprintf_s(why, cap, _TRUNCATE, "W929 1 %s: Strg+Tab Music->%d, Photos->%d, Punkte %d", gn,
                        nav_next(P_MUSIC, 1), nav_next(P_PHOTOS, 1), nav_order_n());
            return;
        }
        {
            const uictl_t *m = ui_find(ID_NAV0 + P_MUSIC), *p = ui_find(ID_NAV0 + P_PHOTOS),
                          *n = ui_find(ID_NAV0 + (g ? P_LNET : P_EXTRAS));
            if (!m || !p || !n || p->y - m->y != NAV_PITCH || n->y - p->y != NAV_PITCH || p->x != m->x || p->w != m->w) {
                _snprintf_s(why, cap, _TRUNCATE, "W929 1 %s: Leiste Music/Photos/naechster nicht lueckenlos", gn);
                return;
            }
        }
        for (li = 0; li < 2 && !why[0]; li++) {
            char t[200];
            sb_lang_set(li ? "de" : "en");
            ui_apply_language();
            ui_gettext(ctl(ID_NAV0 + P_PHOTOS), t, sizeof t);
            if (strncmp(t, li ? "Fotos" : "Photos", li ? 5 : 6) != 0 || strcmp(LT("gui.page_photos"), li ? "Fotos" : "Photos")) {
                _snprintf_s(why, cap, _TRUNCATE, "W929 1 %s/%s: Leistentext '%.60s'", gn, li ? "de" : "en", t);
            }
        }
        sb_lang_set("en");
        ui_apply_language();
    }
    if (!why[0]) { /* LoC, Multiplayer offen (laengste Leiste): letzter Punkt endet im Fenster */
        const int *o;
        const uictl_t *last;
        loctab_set_game(LGAME_LOC);
        show_page(P_LNET);
        pump();
        o = nav_order();
        last = ui_find(ID_NAV0 + o[nav_order_n() - 1]);
        if (!last || last->y + last->h_ > WIN_H - 6) {
            _snprintf_s(why, cap, _TRUNCATE, "W929 1 LoC: Leiste mit Multiplayer-Unterpunkten endet bei %d (Fenster %d)",
                        last ? last->y + last->h_ : -1, WIN_H);
        }
    }
}

/* 2: Elemente nur auf Photos und in der Karte; Audio nur Ton */
static void w929_page(char *why, size_t cap)
{
    int g, k, i;
    if (PHY_TOP + PHY_CARD_H > WIN_H - BOT_H - 8 || PHY_TOP + PHY_TXT + PHY_TXTH > PHY_TOP + PHY_CARD_H - 4 ||
        PHY_CS - 2 + PHY_HINT_H > PHY_GG - 2 || PHY_GG - 2 + PHY_HINT_H > PHY_RP) { /* Hinweise ragen nicht in die naechste Zeile */
        strcpy_s(why, cap, "W929 2: Karte reicht in die Fusszeile bzw. Hinweis aus der Karte");
        return;
    }
    for (g = 0; g < 2 && !why[0]; g++) {
        const char *gn = g ? "LoC" : "SB";
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        show_page(P_PHOTOS);
        pump();
        for (k = 0; k < W929_NIDS && !why[0]; k++) {
            const uictl_t *u = ui_find(kW929Ids[k]);
            if (!u || u->page != P_PHOTOS || !IsWindowVisible(u->h) || ui_visible_on(u, P_AUDIO)) {
                _snprintf_s(why, cap, _TRUNCATE, "W929 2 %s: Element %d fehlt/falsche Seite", gn, kW929Ids[k]);
            } else if (u->x < CX0 + 18 || u->x + u->w > CX0 + CW - 18 || u->y < PHY_TOP + 12 ||
                       u->y + u->h_ > PHY_TOP + PHY_CARD_H - 4) {
                _snprintf_s(why, cap, _TRUNCATE, "W929 2 %s: Element %d ausserhalb der Karte (%d,%d %dx%d)", gn,
                            kW929Ids[k], u->x, u->y, u->w, u->h_);
            }
        }
        show_page(P_AUDIO);
        pump();
        for (k = 0; k < W929_NIDS && !why[0]; k++) {
            if (w929_shown(kW929Ids[k])) {
                _snprintf_s(why, cap, _TRUNCATE, "W929 2 %s: Element %d auf Audio sichtbar", gn, kW929Ids[k]);
            }
        }
        for (i = 0; i < g_ui_n && !why[0]; i++) { /* Audio: alles in der Tonkarte */
            const uictl_t *u = &g_ui[i];
            if (u->page == P_AUDIO && u->parent == g_hwnd && IsWindowVisible(u->h) &&
                (u->y < CY0 || u->y + u->h_ > CY0 + 140 + EXY || u->x < CX0 || u->x + u->w > CX0 + CW)) {
                _snprintf_s(why, cap, _TRUNCATE, "W929 2 %s: Audio-Element %d ausserhalb der Tonkarte (y %d..%d)", gn,
                            u->id, u->y, u->y + u->h_);
            }
        }
    }
}

/* 3: ein gemalter Text passt; sonst "Schluessel braucht/hat px" an bad anhaengen (alle Funde in einem Lauf) */
static int w929_fit(int font, const char *txt, const char *key, int x, int y, int w, int h, int single, char *bad,
                    size_t cap)
{
    int nd = 0, hv = 0;
    size_t n = strlen(bad);
    if (ui_text_need(font, txt, x, y, w, h, single, &nd, &hv)) {
        return 1;
    }
    _snprintf_s(bad + n, cap - n, _TRUNCATE, "%s%s braucht %d hat %d", n ? "; " : "", key, nd, hv);
    return 0;
}

/* 3: gemalte Texte der Seite (Positionen wie paint_photos/paint_audio) */
static int w929_texts(int page, char *bad, size_t cap)
{
    char d[600], t[900];
    int k, ok = 1;
    if (page == P_PHOTOS) {
        const struct {
            int font;
            const char *key;
            int w, h, single;
        } kT[] = {
            { F_TINY, "gui.extras_dir", CW - 36, 16, 1 },   { F_SMALL, "gui.extras_view", 110, 30, 1 },
            { F_SMALL, "gui.extras_res", 66, 30, 1 },       { F_SMALL, "gui.extras_fmt", 110, 30, 1 },
            { F_SMALL, "gui.extras_asp", 188, 30, 1 },      { F_SMALL, "gui.extras_cself", 226, 30, 1 },
            { F_SMALL, "gui.gg_label", 108, 30, 1 },        { F_TINY, "gui.extras_rp", CW - 36, 16, 1 },
            { F_TINY, "gui.extras_cself_txt", PHY_HINT_W, PHY_HINT_H, 0 },
            { F_CARD, "gui.extras_card", CW - 36 - XI_W - 8, 24, 1 },
            { F_BODY, "gui.rp_label", COLW - 36 - 60, 28, 1 }, { F_BODY, "gui.rp_logo", COLW - 36 - 60, 28, 1 },
            { F_BODY, "gui.wm_media", COLW - 36 - 60, 28, 1 }, { F_BODY, "gui.ph_hud", COLW - 36 - 60, 28, 1 },
        };
        for (k = 0; k < (int)(sizeof kT / sizeof kT[0]); k++) {
            ok &= w929_fit(kT[k].font, LT(kT[k].key), kT[k].key, CX0, PHY_TOP, kT[k].w, kT[k].h, kT[k].single, bad, cap);
        }
        extras_default_dir(d, sizeof d);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.extras_txt"), d);
        ok &= w929_fit(F_TINY, t, "gui.extras_txt", CX0 + 18, PHY_TOP + PHY_TXT, CW - 36, PHY_TXTH, 0, bad, cap);
        for (k = 0; k < SB_GGIF_NSIZES; k++) { /* Satz zur Dateigroesse, alle Groessen bei 3 s */
            sb_ggif_estimate_text(k, 3, LT("gui.gg_est"), LT("gui.gg_est_full"), LT("gui.gg_est_mem"), LT("gui.gg_dec")[0],
                                  t, sizeof t);
            ok &= w929_fit(F_TINY, t, "gui.gg_est", PHY_HINT_X, PHY_TOP + PHY_GG - 2, PHY_HINT_W, PHY_HINT_H, 0, bad, cap);
        }
        return ok;
    }
    ok &= w929_fit(F_CARD, LT("gui.audio_card"), "gui.audio_card", CX0, CY0, CW - 36, 24, 1, bad, cap);
    ok &= w929_fit(F_BODY, LT("gui.ton_on"), "gui.ton_on", CX0, CY0, 150 - 60, 28, 1, bad, cap);
    ok &= w929_fit(F_BODY, LT("gui.hrtf"), "gui.hrtf", CX0, CY0, COLW - 196 - 60, 28, 1, bad, cap);
    for (k = 0; k < 4; k++) {
        ok &= w929_fit(F_SMALL, LT(kVolKey[k]), kVolKey[k], AUD_VOL_X(k), AUD_VOL_Y, AUD_VOL_LW, 30, 1, bad, cap);
    }
    return ok;
}

/* 3: sichtbare Elemente im Client-Bereich, ohne Ueberlappung (wie Fall 67, nur diese Seite) */
static int w929_overlap(char *bad, size_t cap)
{
    static RECT r[UI_MAX];
    static int id[UI_MAX];
    RECT cr;
    int n = 0, i, j;
    GetClientRect(g_hwnd, &cr);
    for (i = 0; i < g_ui_n && n < UI_MAX; i++) {
        uictl_t *u = &g_ui[i];
        RECT q;
        if (u->parent != g_hwnd || !IsWindowVisible(u->h)) {
            continue;
        }
        GetWindowRect(u->h, &q);
        MapWindowPoints(NULL, g_hwnd, (POINT *)&q, 2);
        if (q.right <= q.left || q.bottom <= q.top) {
            continue;
        }
        if (q.left < 0 || q.top < 0 || q.right > cr.right || q.bottom > cr.bottom) {
            _snprintf_s(bad, cap, _TRUNCATE, "Element %d ausserhalb", u->id);
            return 0;
        }
        r[n] = q;
        id[n++] = u->id;
    }
    for (i = 0; i < n; i++) {
        for (j = 0; j < i; j++) {
            RECT x;
            if (IntersectRect(&x, &r[i], &r[j])) {
                _snprintf_s(bad, cap, _TRUNCATE, "Elemente %d/%d ueberlappen", id[i], id[j]);
                return 0;
            }
        }
    }
    return 1;
}

static void w929_dpi(int dpi)
{
    RECT wr;
    GetWindowRect(g_hwnd, &wr);
    SendMessageW(g_hwnd, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), (LPARAM)&wr); /* wie ein Monitorwechsel (ohne Fokus) */
    pump();
}

static void w929_layout(char *why, size_t cap)
{
    static const int kDpi[3] = { 96, 120, 144 };
    int d, li, g, p, dpi0 = gui_dpi_mon(), ww0 = g_lay_work_w, wh0 = g_lay_work_h;
    for (d = 0; d < 3; d++) {
        RECT wr;
        g_lay_work_w = 1366;
        g_lay_work_h = 768 - MulDiv(40, kDpi[d], 96); /* Taskleiste */
        w929_dpi(kDpi[d]);
        GetWindowRect(g_hwnd, &wr);
        if (wr.right - wr.left > g_lay_work_w || wr.bottom - wr.top > g_lay_work_h) {
            _snprintf_s(why, cap, _TRUNCATE, "W929 3 %d dpi: Fenster %ldx%ld > %dx%d", kDpi[d], wr.right - wr.left,
                        wr.bottom - wr.top, g_lay_work_w, g_lay_work_h);
            break;
        }
        for (li = 0; li < 2; li++) {
            sb_lang_set(li ? "de" : "en");
            ui_apply_language();
            for (g = 0; g < 2; g++) {
                loctab_set_game(g ? LGAME_LOC : LGAME_SB);
                for (p = 0; p < 2; p++) {
                    char bad[300] = "";
                    show_page(p ? P_AUDIO : P_PHOTOS);
                    pump();
                    if (!w929_overlap(bad, sizeof bad) || !w929_texts(p ? P_AUDIO : P_PHOTOS, bad, sizeof bad)) {
                        printf("  W929 3 %d dpi %s %s %s: %s\n", kDpi[d], li ? "de" : "en", g ? "LoC" : "SB",
                               p ? "audio" : "photos", bad); /* alle Funde zeigen, Fall meldet den ersten */
                        if (!why[0]) {
                            _snprintf_s(why, cap, _TRUNCATE, "W929 3 %d dpi %s %s %s: %s", kDpi[d], li ? "de" : "en",
                                        g ? "LoC" : "SB", p ? "audio" : "photos", bad);
                        }
                    }
                }
            }
        }
    }
    g_lay_work_w = ww0;
    g_lay_work_h = wh0;
    w929_dpi(dpi0);
    sb_lang_set("en");
    ui_apply_language();
}

__declspec(noinline) void w929_gui_selftest(int *pass, int *fail)
{
    char why[400] = "", keep_lang[8];
    int keep_game = g_game, keep_page = g_page;
    strcpy_s(keep_lang, sizeof keep_lang, sb_lang_code());
    w929_nav(why, sizeof why);
    if (!why[0]) {
        w929_page(why, sizeof why);
    }
    if (!why[0]) {
        w929_layout(why, sizeof why);
    }
    sb_lang_set(keep_lang);
    ui_apply_language();
    loctab_set_game(keep_game);
    show_page(keep_page);
    pump();
    if (!why[0]) {
        GT_OK("74br W929 LAUNCHER-PHOTOS-PAGE (Photos eigene Seite nach Music in SB/LoC, Strg+Tab, Elemente nur auf "
              "Photos in der Karte, Audio nur Ton, 1366x768 bei 100/125/150 % EN/DE ohne Ueberlappung/abgeschnittene Texte)");
    } else {
        GT_FAIL("74br W929 LAUNCHER-PHOTOS-PAGE", "%s", why);
    }
}
