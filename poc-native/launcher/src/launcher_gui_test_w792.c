/* launcher_gui_test_w792.c - W792 LAUNCHER-XMAS: GUI-Selbsttest (Fall 75l) fuer den Weihnachts-Skin (launcher_xmas.c).
 * Laeuft im offenen Test-Fenster (ausserhalb des Bildschirms, ohne Fokus), launcher_ui.cfg nur in einem eigenen
 * Temp-Ordner, keine Spieldaten, keine Eingaben. Prueft:
 *  1 Zeitraum: Grenzen 09.12. aus / 10.12. an / 24.12. an / 25.12. aus (auch ueber xmas_init mit --sim-date),
 *    Datumsformat streng, Selbsttest ohne --sim-date nutzt nie das echte Datum;
 *  2 Lage (SB und LoC): Schalter nur auf Optionen, unter "Background image" in derselben Spalte, keine
 *    Ueberlappung mit anderen Elementen der Seite;
 *  3 Standard an (Datei/Schluessel fehlt), Klick schaltet aus/an, launcher_ui.cfg: aus = genau eine Zeile
 *    seasonal=0, an = keine Zeile;
 *  4 Bild: im Zeitraum mit Schalter an zeichnet der Skin Lichterkette, Schnee und (wenn er passt) den Gruss, aber
 *    nur auf freiem Hintergrund (Seitenbild == Grundbild) und nie in einem sichtbaren Bedienelement; Schalter aus
 *    bzw. ausserhalb des Zeitraums: Ausgabe bitgleich zum Seitenbild; g_bb selbst bleibt unveraendert;
 *  5 Bewegung: Flocken fallen, bleiben in der Schneeflaeche (auch nach langer Zeit), im Selbsttest kein Takt. */
#include "launcher_gui_int.h"

static int w792_ov(const uictl_t *a, const uictl_t *b)
{
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h_ && b->y < a->y + a->h_;
}

static void w792_dates(char *why, size_t cap)
{
    static const struct { int ymd, on; } kD[] = {
        { 20261209, 0 }, { 20261210, 1 }, { 20261215, 1 }, { 20261224, 1 }, { 20261225, 0 }, { 20261110, 0 },
        { 20270101, 0 }, { 20251210, 1 }, { 20271224, 1 }, { 20261231, 0 }, { 20260610, 0 } };
    static const struct { const char *s; int ymd; } kP[] = {
        { "2026-12-15", 20261215 }, { "2026-13-01", 0 }, { "2026-02-29", 0 }, { "2028-02-29", 20280229 },
        { "15.12.2026", 0 }, { "", 0 }, { "2026-12-1", 0 }, { "2026-12-32", 0 }, { "2026-11-31", 0 }, { "20261215", 0 } };
    static const int kSim[][2] = { { 20261209, 0 }, { 20261210, 1 }, { 20261224, 1 }, { 20261225, 0 } };
    int i, sim0 = g_xmas_sim, t0 = g_xmas_test;
    for (i = 0; i < (int)(sizeof kD / sizeof kD[0]); i++) {
        if (xmas_season_for(kD[i].ymd) != kD[i].on) {
            _snprintf_s(why, cap, _TRUNCATE, "W792 1: %d -> %d (soll %d)", kD[i].ymd, !kD[i].on, kD[i].on);
            return;
        }
    }
    for (i = 0; i < (int)(sizeof kP / sizeof kP[0]); i++) {
        if (xmas_parse_date(kP[i].s) != kP[i].ymd) {
            _snprintf_s(why, cap, _TRUNCATE, "W792 1: Datum '%s' -> %d (soll %d)", kP[i].s, xmas_parse_date(kP[i].s),
                        kP[i].ymd);
            return;
        }
    }
    g_xmas_test = -1;
    for (i = 0; i < 4 && !why[0]; i++) {
        g_xmas_sim = kSim[i][0];
        xmas_init();
        if (xmas_season() != kSim[i][1]) {
            _snprintf_s(why, cap, _TRUNCATE, "W792 1: --sim-date %d -> Zeitraum %d", kSim[i][0], xmas_season());
        }
    }
    g_xmas_sim = 0;
    xmas_init();
    if (!why[0] && xmas_season() != 0) {
        strcpy_s(why, cap, "W792 1: Selbsttest ohne --sim-date nutzt das echte Datum");
    }
    g_xmas_sim = sim0;
    xmas_init();
    g_xmas_test = t0;
}

static void w792_layout(int g, char *why, size_t cap)
{
    const uictl_t *u = ui_find(ID_XMAS), *bg = ui_find(ID_BG);
    const char *gn = g == LGAME_LOC ? "LoC" : "SB";
    int i;
    loctab_set_game(g);
    lset_open();
    pump();
    if (!u || !bg || g_page != P_LSET || !IsWindowVisible(u->h) || !IsWindowVisible(bg->h)) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 2 %s: Schalter auf Optionen nicht sichtbar", gn);
        return;
    }
    if (ui_visible_on(u, P_PLAY) || ui_visible_on(u, P_IFACE) || ui_visible_on(u, P_ADV)) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 2 %s: Schalter ausserhalb von Optionen sichtbar", gn);
        return;
    }
    if (u->x != bg->x || u->y < bg->y + bg->h_ || u->y > bg->y + bg->h_ + 12 || u->w != bg->w) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 2 %s: Lage %d,%d %dx%d nicht unter Background image (%d,%d %dx%d)", gn, u->x,
                    u->y, u->w, u->h_, bg->x, bg->y, bg->w, bg->h_);
        return;
    }
    for (i = 0; i < g_ui_n; i++) {
        const uictl_t *o = &g_ui[i];
        if (o == u || !o->h || o->parent != g_hwnd || !IsWindowVisible(o->h) || !ui_visible_on(o, P_LSET)) {
            continue;
        }
        if (w792_ov(u, o)) {
            _snprintf_s(why, cap, _TRUNCATE, "W792 2 %s: Schalter ueberlappt Element %d (%d,%d %dx%d)", gn, o->id, o->x,
                        o->y, o->w, o->h_);
            return;
        }
    }
}

static int w792_lines(const char *dir, int *val)
{
    char p[1200], line[256];
    FILE *f = NULL;
    int n = 0;
    ui_cfg_path(dir, p, sizeof p);
    if (u8_fopen_s(&f, p, "r") != 0 || !f) {
        return 0;
    }
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "seasonal=", 9) == 0) {
            n++;
            *val = atoi(line + 9);
        }
    }
    fclose(f);
    return n;
}

static void w792_toggle(char *why, size_t cap)
{
    char tmp[1024], dir[1100], cd0[sizeof g_client_dir], p[1200];
    int on0 = g_xmas_on, v = -9, n;
    strcpy_s(cd0, sizeof cd0, g_client_dir);
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw792_uicfg_%lu", tmp, GetCurrentProcessId());
    lcfg_mkdir_p(dir);
    ui_cfg_path(dir, p, sizeof p);
    u8_DeleteFile(p);
    strcpy_s(g_client_dir, sizeof g_client_dir, dir); /* launcher_ui.cfg nur im Temp-Ordner */
    if (ui_cfg_load_key(dir, "seasonal", 1) != 1) {
        strcpy_s(why, cap, "W792 3: Standard nicht an");
    }
    g_xmas_on = 1;
    ui_set_checked(ID_XMAS, 1);
    if (!why[0]) {
        on_command(ID_XMAS, BN_CLICKED);
        n = w792_lines(dir, &v);
        if (g_xmas_on != 0 || ui_checked(ID_XMAS) || n != 1 || v != 0 || ui_cfg_load_key(dir, "seasonal", 1) != 0) {
            _snprintf_s(why, cap, _TRUNCATE, "W792 3: Klick aus -> on %d, Schalter %d, %d Zeilen seasonal (%d)", g_xmas_on,
                        ui_checked(ID_XMAS), n, v);
        }
    }
    if (!why[0]) {
        on_command(ID_XMAS, BN_CLICKED);
        v = -9;
        n = w792_lines(dir, &v);
        if (g_xmas_on != 1 || !ui_checked(ID_XMAS) || n != 0 || ui_cfg_load_key(dir, "seasonal", 1) != 1) {
            _snprintf_s(why, cap, _TRUNCATE, "W792 3: Klick an -> on %d, Schalter %d, %d Zeilen seasonal", g_xmas_on,
                        ui_checked(ID_XMAS), n);
        }
    }
    u8_DeleteFile(p);
    {
        wchar_t *wd = u8_wdup(dir);
        if (wd) {
            RemoveDirectoryW(wd); /* eigener, leerer Temp-Ordner */
            free(wd);
        }
    }
    strcpy_s(g_client_dir, sizeof g_client_dir, cd0);
    g_xmas_on = on0;
    ui_set_checked(ID_XMAS, on0);
}

/* sichtbare Kindfenster (Client-Pixel) */
static int w792_children(RECT *r, int cap)
{
    HWND c;
    int n = 0;
    for (c = GetWindow(g_hwnd, GW_CHILD); c && n < cap; c = GetWindow(c, GW_HWNDNEXT)) {
        RECT q;
        if (!IsWindowVisible(c) || !GetWindowRect(c, &q)) {
            continue;
        }
        MapWindowPoints(NULL, g_hwnd, (POINT *)&q, 2);
        r[n++] = q;
    }
    return n;
}

static void w792_image(int g, int page, uint32_t *buf, uint32_t *keep, char *why, size_t cap)
{
    static RECT ch[512];
    const char *gn = g == LGAME_LOC ? "LoC" : "SB";
    int W, H, x, y, k, nch, chg = 0, band = 0, snow = 0, greet = 0, rc;
    RECT a, gr, gp;
    loctab_set_game(g);
    if (page == P_LSET) {
        lset_open();
    } else {
        show_page(page);
    }
    pump();
    W = g_bb.w;
    H = g_bb.h;
    if (!g_bb.px || !g_base.px || g_base.w != W || g_base.h != H) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 4 %s/%d: kein Seitenbild", gn, page);
        return;
    }
    GdiFlush();
    memcpy(keep, g_bb.px, (size_t)W * H * 4);
    /* aus: Schalter aus bzw. ausserhalb des Zeitraums -> bitgleich */
    g_xmas_test = 1;
    g_xmas_on = 0;
    rc = xmas_render_full(buf);
    if (rc || memcmp(buf, g_bb.px, (size_t)W * H * 4) != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 4 %s/%d: Schalter aus nicht bitgleich", gn, page);
        return;
    }
    g_xmas_test = 0;
    g_xmas_on = 1;
    rc = xmas_render_full(buf);
    if (rc || memcmp(buf, g_bb.px, (size_t)W * H * 4) != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 4 %s/%d: ausserhalb des Zeitraums nicht bitgleich", gn, page);
        return;
    }
    /* an */
    g_xmas_test = 1;
    if (!xmas_render_full(buf)) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 4 %s/%d: Skin im Zeitraum nicht aktiv", gn, page);
        return;
    }
    if (memcmp(keep, g_bb.px, (size_t)W * H * 4) != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 4 %s/%d: Seitenbild g_bb veraendert", gn, page);
        return;
    }
    nch = w792_children(ch, 512);
    xmas_test_area(&a);
    if (!xmas_greet_rect(&gr)) {
        SetRectEmpty(&gp);
    } else {
        gp.left = SX(gr.left);
        gp.top = SX(gr.top);
        gp.right = SX(gr.right);
        gp.bottom = SX(gr.bottom);
    }
    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            size_t i = (size_t)y * W + x;
            if (buf[i] == g_bb.px[i]) {
                continue;
            }
            chg++;
            if (g_bb.px[i] != g_base.px[i]) {
                _snprintf_s(why, cap, _TRUNCATE, "W792 4 %s/%d: Skin ueber Seiteninhalt bei %d,%d", gn, page, x, y);
                return;
            }
            for (k = 0; k < nch; k++) {
                if (x >= ch[k].left && x < ch[k].right && y >= ch[k].top && y < ch[k].bottom) {
                    _snprintf_s(why, cap, _TRUNCATE, "W792 4 %s/%d: Skin im Bedienelement bei %d,%d (%ld,%ld-%ld,%ld)", gn,
                                page, x, y, ch[k].left, ch[k].top, ch[k].right, ch[k].bottom);
                    return;
                }
            }
            if (y >= SX(TITLE_H) - SX(4) && y < SX(TITLE_H) + SX(16)) {
                band++;
            } else if (x >= a.left && y >= a.top && y < a.bottom) {
                snow++;
            }
            if (x >= gp.left && x < gp.right && y >= gp.top && y < gp.bottom) {
                greet++;
            }
        }
    }
    if (band < 200 || snow < 20 || (!IsRectEmpty(&gp) && greet < 20)) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 4 %s/%d: zu wenig Skin (Lichterkette %d, Schnee %d, Gruss %d px)", gn, page,
                    band, snow, greet);
    }
    if (!why[0] && chg > W * H / 12) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 4 %s/%d: nicht dezent (%d von %d Pixeln)", gn, page, chg, W * H);
    }
}

static double g_w792_us = -1.0;

static void w792_motion(char *why, size_t cap)
{
    RECT a;
    int n = xmas_test_flakes(), i, moved = 0, t;
    float x0[96], y0[96], x, y, m = (float)SX(30);
    xmas_test_area(&a);
    if (n < 20 || n > 96) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 5: %d Flocken", n);
        return;
    }
    for (i = 0; i < n; i++) {
        xmas_test_flake(i, &x0[i], &y0[i]);
    }
    xmas_step(1.0);
    for (i = 0; i < n; i++) {
        xmas_test_flake(i, &x, &y);
        if (y > y0[i] + 0.5f || y < y0[i] - 1.0f) { /* gefallen oder oben neu */
            moved++;
        }
    }
    if (moved < n) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 5: nur %d von %d Flocken bewegt", moved, n);
        return;
    }
    for (t = 0; t < 600; t++) { /* 5 Minuten */
        xmas_step(0.5);
        for (i = 0; i < n; i++) {
            xmas_test_flake(i, &x, &y);
            if (x < (float)a.left - m || x > (float)a.right + m || y < (float)a.top - m || y > (float)a.bottom + m) {
                _snprintf_s(why, cap, _TRUNCATE, "W792 5: Flocke %d nach %d s ausserhalb (%.0f,%.0f)", i, t / 2, x, y);
                return;
            }
        }
    }
    if (xmas_anim_ok()) {
        strcpy_s(why, cap, "W792 5: Takt im Selbsttest aktiv");
        return;
    }
    /* Takt-Bilder wie im Fenster (Ausgabe ins Testfenster ausserhalb des Bildschirms): Aufwand je Bild */
    g_w792_us = xmas_test_ticks(100);
    if (g_w792_us < 0.0 || g_w792_us > 3000.0) {
        _snprintf_s(why, cap, _TRUNCATE, "W792 5: Takt-Bild %.0f us (Grenze 3000)", g_w792_us);
    }
}

__declspec(noinline) void w792_gui_selftest(int *pass, int *fail)
{
    char why[300] = "";
    int keep_game = g_game, keep_page = g_page, on0 = g_xmas_on, t0 = g_xmas_test, k;
    static const int kPages[][2] = { { LGAME_SB, P_PLAY }, { LGAME_SB, P_IFACE }, { LGAME_SB, P_LSET },
                                     { LGAME_LOC, P_PLAY }, { LGAME_LOC, P_LSET } };
    size_t px = (size_t)(g_bb.w > 0 ? g_bb.w : 1) * (size_t)(g_bb.h > 0 ? g_bb.h : 1);
    uint32_t *buf = NULL, *keep = NULL;
    w792_dates(why, sizeof why);
    if (!why[0]) { w792_layout(LGAME_SB, why, sizeof why); }
    if (!why[0]) { w792_layout(LGAME_LOC, why, sizeof why); }
    if (!why[0]) { w792_toggle(why, sizeof why); }
    for (k = 0; k < 5 && !why[0]; k++) {
        size_t need;
        loctab_set_game(kPages[k][0]);
        pump();
        need = (size_t)g_bb.w * (size_t)g_bb.h;
        if (need > px || !buf) {
            free(buf);
            free(keep);
            px = need > px ? need : px;
            buf = (uint32_t *)malloc(px * 4);
            keep = (uint32_t *)malloc(px * 4);
            if (!buf || !keep) { strcpy_s(why, sizeof why, "W792 4: kein Speicher"); break; }
        }
        w792_image(kPages[k][0], kPages[k][1], buf, keep, why, sizeof why);
    }
    if (!why[0]) {
        g_xmas_test = 1;
        g_xmas_on = 1;
        loctab_set_game(LGAME_SB); /* Spielen: die meisten sichtbaren Flocken (unguenstigster Fall fuer den Takt) */
        show_page(P_PLAY);
        pump();
        xmas_render_full(buf); /* Saat fuer die aktuelle Groesse */
        w792_motion(why, sizeof why);
    }
    free(buf);
    free(keep);
    g_xmas_test = t0;
    g_xmas_on = on0;
    ui_set_checked(ID_XMAS, on0);
    xmas_init();
    loctab_set_game(keep_game);
    show_page(keep_page);
    pump();
    if (!why[0]) {
        char ok[512];
        _snprintf_s(ok, sizeof ok, _TRUNCATE,
                    "75l W792 LAUNCHER-XMAS (Zeitraum 10.-24.12. Grenzen, Datumsformat, Selbsttest ohne echtes Datum; Schalter "
                    "nur Optionen unter Background image, Standard an, seasonal=0 nur wenn aus; Skin nur auf freiem Hintergrund, "
                    "nie in Bedienelementen, aus/ausserhalb bitgleich, g_bb unveraendert; Flocken bleiben in der Flaeche; "
                    "Takt-Bild %.0f us bei 20 Hz)", g_w792_us);
        GT_OK(ok);
    } else {
        GT_FAIL("75l W792 LAUNCHER-XMAS", "%s", why);
    }
}
