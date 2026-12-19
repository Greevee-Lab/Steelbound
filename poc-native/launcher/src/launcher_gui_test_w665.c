/* launcher_gui_test_w665.c - W665 LAUNCHER-MOTION: GUI-Selbsttest (Fall 74z). Laeuft im offenen Test-Fenster
 * (ausserhalb des Bildschirms, ohne Fokus), nur Fixtures (launcher_ui.cfg im TEMP-Ordner). Prueft:
 *  1 Hoehe: Layout a/normal, b/normal, a/gross, EN/DE: in jedem Zustand der Leiste (alle Seiten beider Spiele, jede
 *    Unterseite offen) gleiche Client-Groesse; Leiste nie gequetscht (Hauptpunkte im vollen Abstand NAV_PITCH, kein
 *    Element ueberlappt, letzter Punkt mit Rand ueber der Unterkante), Texte der Leiste ganz (nicht abgeschnitten).
 *  2 Animation (erzwungen, feste Uhr): Unterpunkte fahren aus (Zwischenlage, oben abgeschnitten, Folgepunkte rueckten
 *    nur teilweise), Popup des Wechsels mausdurchlaessig/nie aktiv, Ende nach der Dauer mit genau der Lage ohne
 *    Animation; Eingabe waehrend der Animation wirkt sofort (Seite gewechselt, Endlage stimmt, zugeklappte Unterpunkte
 *    danach verborgen); Spielwechsel: Fensterhoehe gleich, Leiste sofort im Endzustand, Wischen endet; kein
 *    Fokuswechsel.
 *  3 Abschaltwege: Selbsttest/Shots, Windows "Animationen reduzieren", Launcher-Schalter "Animations" (auch die
 *    Startanimation), Schalter auf Interface > Launcher (beide Spiele) schreibt animations=0 bzw. Zeile weg, Texte EN/DE.
 *  4 Bild des Wechsels (rein): Beginn = altes Bild in der Wischflaeche, ausserhalb und in den runden Ecken frei, Ende
 *    frei; Spielwechsel wischt in Richtung des neuen Reiters. */
#include "launcher_gui_int.h"

static const int kW665Mp[4] = { ID_NAVSUB_MATCH, ID_NAVSUB_NET, ID_NAVSUB_LOBBY, ID_NAVSUB_ACC };

static int w665_is_nav(int id)
{
    return (id >= ID_NAV0 && id < ID_NAV0 + P_N) || motion_nav_group(id) >= 0;
}

/* Zustaende der Leiste: Seite + Unterseite (-1 = keine) */
static int w665_states(int st[][2], int cap)
{
    const int *o = nav_order();
    int k, n = 0, i;
    for (k = 0; k < nav_order_n() && n < cap; k++) {
        int p = o[k], subs = p == P_GFX ? GFX_NTAB : p == P_DISPLAY ? DISP_NTAB : p == P_MODS ? MOD_NTAB /* W894 */
                           : p == P_CTRL ? CTL_NTAB /* W882 */ : (p == P_LNET && g_game == LGAME_LOC) ? 4 : 0;
        if (!subs) {
            st[n][0] = p;
            st[n++][1] = -1;
        }
        for (i = 0; i < subs && n < cap; i++) {
            st[n][0] = p;
            st[n++][1] = i;
        }
    }
    return n;
}

static void w665_open(int p, int sub)
{
    if (p == P_GFX && sub >= 0) {
        gfx_tab_open(sub);
    } else if (p == P_DISPLAY && sub >= 0) {
        disp_tab_open(sub);
    } else if (p == P_MODS && sub >= 0) {
        mod_tab_open(sub);
    } else if (p == P_CTRL && sub >= 0) {
        ctl_tab_open(sub); /* W882 */
    } else if (p == P_LNET && sub >= 0) {
        mp_nav_sub(sub == 0 ? MPS_MATCH : sub == 1 ? MPS_NET : sub == 2 ? MPS_LOBBY : MPS_ACC);
    } else {
        show_page(p);
    }
    pump();
}

/* Text eines Leistenpunkts passt (Haupt: Symbolspalte 46 + Warnsymbol 40, Unterpunkt: Einzug 24 + Rand 30) */
static int w665_text_fits(const uictl_t *u, int *need, int *avail)
{
    wchar_t t[256], *nl;
    int n = GetWindowTextW(u->h, t, 256), sub = motion_nav_group(u->id) >= 0;
    RECT q;
    HDC dc = GetDC(u->h);
    SIZE sz = { 0, 0 };
    if (!dc) {
        return 1;
    }
    GetClientRect(u->h, &q);
    nl = wcschr(t, L'\n');
    if (nl) {
        n = (int)(nl - t);
    }
    if (sub) {
        int gx = SX(g_has_icons ? 25 : 12);
        SelectObject(dc, g_f[F_SMALL]);
        *avail = q.right - gx - SX(30);
    } else {
        int warn = xwarn_page_mask(u->id - ID_NAV0) != 0;
        SelectObject(dc, g_f[F_SEMI]); /* gewaehlt = halbfett (breiteste Form) */
        *avail = q.right - SX(g_has_icons ? 46 : 18) - (warn ? SX(40) : 0);
    }
    GetTextExtentPoint32W(dc, t, n, &sz);
    ReleaseDC(u->h, dc);
    *need = sz.cx;
    return sz.cx <= *avail;
}

/* 1: Leiste im aktuellen Zustand */
static void w665_nav_check(char *why, size_t cap, const char *tag, const RECT *cr0)
{
    const int *o = nav_order();
    RECT cr, r[32];
    int id[32], n = 0, i, j, k, prev_y = -1, open_between = 0;
    GetClientRect(g_hwnd, &cr);
    if (cr.right != cr0->right || cr.bottom != cr0->bottom) {
        _snprintf_s(why, cap, _TRUNCATE, "W665 1 %s: Fenster %ldx%ld statt %ldx%ld", tag, cr.right, cr.bottom,
                    cr0->right, cr0->bottom);
        return;
    }
    for (k = 0; k < nav_order_n(); k++) { /* Hauptpunkte im vollen Abstand */
        const uictl_t *u = ui_find(ID_NAV0 + o[k]);
        if (!u || !IsWindowVisible(u->h)) {
            continue;
        }
        if (prev_y >= 0 && (u->y - prev_y < NAV_PITCH || (!open_between && u->y - prev_y != NAV_PITCH))) {
            _snprintf_s(why, cap, _TRUNCATE, "W665 1 %s: Punkt %d Abstand %d (Soll %d%s)", tag, u->id, u->y - prev_y,
                        NAV_PITCH, open_between ? " + Unterpunkte" : "");
            return;
        }
        prev_y = u->y;
        open_between = (o[k] == P_GFX && g_page == P_GFX) || (o[k] == P_DISPLAY && g_page == P_DISPLAY) ||
                       (o[k] == P_MODS && g_page == P_MODS) || (o[k] == P_CTRL && g_page == P_CTRL) || /* W882 */
                       (o[k] == P_LNET && g_page == P_LNET);
    }
    for (i = 0; i < g_ui_n && n < 32; i++) { /* sichtbare Leistenpunkte: echte Fensterrechtecke */
        uictl_t *u = &g_ui[i];
        int need, avail;
        if (!w665_is_nav(u->id) || !IsWindowVisible(u->h)) {
            continue;
        }
        if (u->cut != 0) {
            _snprintf_s(why, cap, _TRUNCATE, "W665 1 %s: Punkt %d ruhend abgeschnitten (%d)", tag, u->id, u->cut);
            return;
        }
        GetWindowRect(u->h, &r[n]);
        MapWindowPoints(NULL, g_hwnd, (POINT *)&r[n], 2);
        if (u->y + u->h_ > WIN_H - 12 || r[n].bottom > cr.bottom - SX(12)) {
            _snprintf_s(why, cap, _TRUNCATE, "W665 1 %s: Punkt %d endet bei %d (Fenster %d, Rand 12)", tag, u->id,
                        u->y + u->h_, WIN_H);
            return;
        }
        if (!w665_text_fits(u, &need, &avail)) {
            _snprintf_s(why, cap, _TRUNCATE, "W665 1 %s: Text von Punkt %d abgeschnitten (%d > %d px)", tag, u->id, need,
                        avail);
            return;
        }
        id[n++] = u->id;
    }
    for (i = 0; i < n; i++) {
        for (j = 0; j < i; j++) {
            RECT x;
            if (IntersectRect(&x, &r[i], &r[j])) {
                _snprintf_s(why, cap, _TRUNCATE, "W665 1 %s: Punkte %d/%d ueberlappen", tag, id[i], id[j]);
                return;
            }
        }
    }
}

/* Lage aller Leistenpunkte (logisch) */
static void w665_nav_pos(int *ys, int cap)
{
    int i, n = 0;
    for (i = 0; i < g_ui_n && n < cap; i++) {
        if (w665_is_nav(g_ui[i].id)) {
            ys[n++] = g_ui[i].y * 1000 + g_ui[i].cut + (IsWindowVisible(g_ui[i].h) ? 500 : 0);
        }
    }
}

static void w665_tick(double t)
{
    g_motion_clock = t;
    SendMessageW(g_hwnd, WM_TIMER, 0x665, 0); /* Takt wie im Betrieb (MOTION_TIMER) */
    pump();
}

/* 2: Ablaeufe mit Animation */
static void w665_anim(char *why, size_t cap)
{
    int ref_gfx[64], ref_aud[64], now[64], k;
    HWND fg = GetForegroundWindow(), mw;
    RECT cr0, cr1;
    const uictl_t *pk = ui_find(ID_NAV0 + P_PACKS), *s0 = ui_find(ID_NAVSUB_GFX0);
    int pk_closed, pk_open, mid_ok = 0;
    memset(ref_gfx, 0, sizeof ref_gfx);
    memset(ref_aud, 0, sizeof ref_aud);
    memset(now, 0, sizeof now);
    /* Referenz ohne Animation */
    g_motion_force = 0;
    loctab_set_game(LGAME_SB);
    w665_open(P_PLAY, -1);
    pk_closed = pk->y;
    w665_open(P_GFX, 0);
    pk_open = pk->y;
    w665_nav_pos(ref_gfx, 64);
    w665_open(P_AUDIO, -1);
    w665_nav_pos(ref_aud, 64);
    w665_open(P_PLAY, -1);
    GetClientRect(g_hwnd, &cr0);
    /* a: Play -> Graphics */
    g_motion_force = 1;
    g_motion_clock = 1000.0;
    on_command(ID_NAV0 + P_GFX, BN_CLICKED);
    mw = motion_hwnd();
    if (g_page != P_GFX || !motion_switch_active() || !mw) {
        _snprintf_s(why, cap, _TRUNCATE, "W665 2a: nach Klick Seite %d, Wechsel %d, Popup %p", g_page,
                    motion_switch_active(), (void *)mw);
        return;
    }
    {
        LONG_PTR ex = GetWindowLongPtrW(mw, GWL_EXSTYLE);
        if ((ex & (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)) !=
                (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW) ||
            GetWindow(mw, GW_OWNER) != g_hwnd) {
            _snprintf_s(why, cap, _TRUNCATE, "W665 2a: Popup-Stil %08lx / Besitzer", (unsigned long)ex);
            return;
        }
    }
    w665_tick(1000.0 + MOTION_NAV_MS / 2);
    mid_ok = pk->y > pk_closed && pk->y < pk_open && s0->cut > 0 && IsWindowVisible(s0->h) && motion_active();
    if (!mid_ok) {
        _snprintf_s(why, cap, _TRUNCATE, "W665 2a: Mitte Packs %d (zu %d, offen %d), Preset cut %d sichtbar %d", pk->y,
                    pk_closed, pk_open, s0->cut, IsWindowVisible(s0->h) != 0);
        return;
    }
    w665_tick(1000.0 + MOTION_PAGE_MS + 5);
    w665_nav_pos(now, 64);
    if (motion_active() || motion_hwnd() || memcmp(now, ref_gfx, sizeof now) != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W665 2a: Ende aktiv %d Popup %p Lage %s", motion_active(),
                    (void *)motion_hwnd(), memcmp(now, ref_gfx, sizeof now) ? "anders" : "gleich");
        return;
    }
    /* b: Eingabe waehrend der Animation (Graphics -> Play, sofort -> Audio) */
    g_motion_clock = 2000.0;
    on_command(ID_NAV0 + P_PLAY, BN_CLICKED);
    w665_tick(2000.0 + 60);
    on_command(ID_NAV0 + P_AUDIO, BN_CLICKED);
    if (g_page != P_AUDIO) {
        _snprintf_s(why, cap, _TRUNCATE, "W665 2b: Klick waehrend der Animation ohne Wirkung (Seite %d)", g_page);
        return;
    }
    w665_tick(2060.0 + MOTION_PAGE_MS + 5);
    w665_nav_pos(now, 64);
    if (motion_active() || memcmp(now, ref_aud, sizeof now) != 0 || IsWindowVisible(s0->h)) {
        _snprintf_s(why, cap, _TRUNCATE, "W665 2b: Ende aktiv %d, Lage %s, Preset sichtbar %d", motion_active(),
                    memcmp(now, ref_aud, sizeof now) ? "anders" : "gleich", IsWindowVisible(s0->h) != 0);
        return;
    }
    /* c: Spielwechsel auf Graphics (SB -> LoC) */
    g_motion_force = 0;
    w665_open(P_GFX, 0);
    g_motion_force = 1;
    g_motion_clock = 3000.0;
    on_command(ID_GAME_LOC, BN_CLICKED);
    GetClientRect(g_hwnd, &cr1);
    if (g_game != LGAME_LOC || !motion_switch_active() || cr1.right != cr0.right || cr1.bottom != cr0.bottom ||
        nav_order_n() != NAV_ORDER_N) {
        _snprintf_s(why, cap, _TRUNCATE, "W665 2c: Spiel %d Wechsel %d Fenster %ldx%ld (vorher %ldx%ld)", g_game,
                    motion_switch_active(), cr1.right, cr1.bottom, cr0.right, cr0.bottom);
        return;
    }
    for (k = 0; k < NG_N; k++) {
        if (motion_nav_visible(k)) {
            _snprintf_s(why, cap, _TRUNCATE, "W665 2c: Gruppe %d faehrt beim Spielwechsel", k);
            return;
        }
    }
    w665_tick(3000.0 + MOTION_GAME_MS / 2);
    if (!motion_switch_active()) {
        strcpy_s(why, cap, "W665 2c: Wischen schon vor der Haelfte vorbei");
        return;
    }
    w665_tick(3000.0 + MOTION_GAME_MS + 5);
    if (motion_active() || motion_hwnd()) {
        strcpy_s(why, cap, "W665 2c: Wischen endet nicht");
        return;
    }
    /* d: gewaehlter Punkt erneut = kein Wechsel, Popup sofort weg */
    on_command(ID_NAVSUB_GFX0, BN_CLICKED);
    if (motion_hwnd() || motion_active()) {
        strcpy_s(why, cap, "W665 2d: Klick ohne Wechsel laesst Popup stehen");
        return;
    }
    if (GetForegroundWindow() != fg) {
        strcpy_s(why, cap, "W665 2: Vordergrund gewechselt");
    }
}

/* 4: Bild des Wechsels (rein) */
static void w665_frame(char *why, size_t cap)
{
    canvas_t old, out;
    RECT wr = { 20, 10, 180, 90 };
    int x, y;
    memset(&old, 0, sizeof old);
    memset(&out, 0, sizeof out);
    if (!cv_make(&old, 200, 100)) {
        strcpy_s(why, cap, "W665 4: Bild");
        return;
    }
    for (y = 0; y < 100; y++) {
        for (x = 0; x < 200; x++) {
            old.px[y * 200 + x] = (uint32_t)((x & 255) << 16 | (y & 255) << 8 | 0x40);
        }
    }
    if (motion_compose(&old, MW_PAGE, 0, &wr, 0.0, &out) != 0 || out.px[50 * 200 + 100] != (old.px[50 * 200 + 100] | 0xFF000000u) ||
        out.px[50 * 200 + 5] != 0 || out.px[0] != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W665 4: Beginn innen %08x (alt %08x), aussen %08x", out.px[50 * 200 + 100],
                    old.px[50 * 200 + 100], out.px[50 * 200 + 5]);
    } else if (motion_compose(&old, MW_PAGE, 0, &wr, 0.999, &out) != 0 || (out.px[85 * 200 + 100] >> 24) > 160 ||
               out.px[20 * 200 + 100] != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W665 4: Ende nicht frei (%08x / %08x)", out.px[85 * 200 + 100],
                    out.px[20 * 200 + 100]);
    } else if (motion_compose(&old, MW_GAME, 1, &wr, 0.2, &out) != 0 || out.px[50 * 200 + 25] != 0 ||
               (out.px[50 * 200 + 175] >> 24) != 255) {
        _snprintf_s(why, cap, _TRUNCATE, "W665 4: Spielwechsel links %08x rechts %08x", out.px[50 * 200 + 25],
                    out.px[50 * 200 + 175]);
    } else if (motion_compose(&old, MW_GAME, -1, &wr, 0.2, &out) != 0 || out.px[50 * 200 + 175] != 0 ||
               (out.px[50 * 200 + 25] >> 24) != 255) {
        strcpy_s(why, cap, "W665 4: Spielwechsel nach links wischt falsch herum");
    } else {
        RECT all = { 0, 0, 200, 100 };
        if (motion_compose(&old, MW_PAGE, 0, &all, 0.0, &out) != 0 || out.px[0] != 0 || out.px[199] != 0 ||
            out.px[99 * 200] != 0 || out.px[99 * 200 + 199] != 0 || (out.px[50 * 200 + 100] >> 24) != 255) {
            strcpy_s(why, cap, "W665 4: runde Ecken nicht frei");
        }
    }
    cv_free(&old);
    cv_free(&out);
}

__declspec(noinline) void w665_gui_selftest(int *pass, int *fail)
{
    static const int kLay[3][2] = { { LLAY_A, LLAY_SZ_NORMAL }, { LLAY_B, LLAY_SZ_NORMAL }, { LLAY_A, LLAY_SZ_LARGE } };
    char why[400] = "", tag[64], keep_lang[8], tmp[1024], dir[1100], cd0[sizeof g_client_dir];
    int keep_game = g_game, keep_page = g_page, id0 = g_lay.id, sz0 = g_lay.size, shot0 = g_o.shot;
    int mon0 = g_motion_on, fr0 = g_intro_force_reduced, sel0 = g_in_gui_selftest, ni0 = g_o.no_intro;
    int k, li, g, s, st[40][2], ns;
    strcpy_s(keep_lang, sizeof keep_lang, sb_lang_code());
    g_o.shot = 2; /* Layoutwechsel speichert nichts */
    /* 1: Hoehe, Leiste */
    for (k = 0; k < 3 && !why[0]; k++) {
        RECT cr0;
        lay_switch(kLay[k][0], kLay[k][1]);
        pump();
        GetClientRect(g_hwnd, &cr0);
        if (lay_th() != (lay_b() ? g_lay.th : WIN_H) || (!lay_b() && cr0.bottom != SX(WIN_H))) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W665 1: Fensterhoehe %ld (Soll %d)", cr0.bottom, SX(WIN_H));
        }
        for (li = 0; li < 2 && !why[0]; li++) {
            sb_lang_set(li ? "de" : "en");
            ui_apply_language();
            for (g = 0; g < 2 && !why[0]; g++) {
                loctab_set_game(g ? LGAME_LOC : LGAME_SB);
                ns = w665_states(st, 40);
                for (s = 0; s < ns && !why[0]; s++) {
                    w665_open(st[s][0], st[s][1]);
                    _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s %s %d/%d %s/%d", g ? "LoC" : "SB", li ? "de" : "en",
                                kLay[k][0], kLay[k][1], gui_page_key(st[s][0]), st[s][1]);
                    w665_nav_check(why, sizeof why, tag, &cr0);
                }
            }
        }
    }
    lay_switch(id0, sz0);
    sb_lang_set("en");
    ui_apply_language();
    pump();
    g_o.shot = shot0;
    /* 2: Animation (erzwungen, feste Uhr) */
    if (!why[0]) {
        w665_anim(why, sizeof why);
    }
    motion_cancel();
    g_motion_force = -1;
    g_motion_clock = -1.0;
    /* 3: Abschaltwege */
    if (!why[0] && motion_enabled()) {
        strcpy_s(why, sizeof why, "W665 3: Animation im Selbsttest an");
    }
    if (!why[0]) {
        g_in_gui_selftest = 0;
        g_o.shot = 0;
        g_o.no_intro = 0;
        g_intro_force_reduced = 1;
        if (motion_enabled()) {
            strcpy_s(why, sizeof why, "W665 3: an trotz Windows \"Animationen reduzieren\"");
        }
        g_intro_force_reduced = 0;
        g_motion_on = 0;
        if (!why[0] && (motion_enabled() || intro_wanted())) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W665 3: Schalter aus - Menues %d, Startanimation %d",
                        motion_enabled(), intro_wanted());
        }
        g_motion_on = 1;
        if (!why[0] && (!intro_wanted() || motion_enabled() != (IsWindowVisible(g_hwnd) && !IsIconic(g_hwnd)))) {
            strcpy_s(why, sizeof why, "W665 3: Schalter an - nicht an");
        }
        g_o.shot = 2;
        if (!why[0] && motion_enabled()) {
            strcpy_s(why, sizeof why, "W665 3: an in Shots");
        }
        g_in_gui_selftest = sel0;
        g_o.shot = shot0;
        g_o.no_intro = ni0;
        g_intro_force_reduced = fr0;
        g_motion_on = mon0;
    }
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw665_uicfg_%lu", tmp, GetCurrentProcessId());
    lcfg_mkdir_p(dir);
    strcpy_s(cd0, sizeof cd0, g_client_dir);
    strcpy_s(g_client_dir, sizeof g_client_dir, dir);
    if (!why[0]) {
        const uictl_t *u = ui_find(ID_IF_ANIM), *sn = ui_find(ID_IF_SNDSTART), *sc = ui_find(ID_OVLSCHEME);
        if (!u || !sn || !sc || u->page != P_IFACE || u->kind != K_TOGGLE || u->y != sn->y || u->x != sc->x ||
            u->x + u->w > CX0 + CW - 18) {
            strcpy_s(why, sizeof why, "W665 3: Schalter Animations fehlt/Lage");
        }
        for (g = 0; g < 2 && !why[0]; g++) {
            loctab_set_game(g ? LGAME_LOC : LGAME_SB);
            show_page(P_IFACE);
            pump();
            if (!IsWindowVisible(u->h) || ui_visible_on(u, P_AUDIO) || ui_visible_on(u, P_PLAY)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W665 3: Sichtbarkeit Schalter %s", g ? "LoC" : "SB");
            }
        }
        if (!why[0]) {
            g_motion_on = 1;
            ui_set_checked(ID_IF_ANIM, 1);
            on_command(ID_IF_ANIM, BN_CLICKED);
            if (g_motion_on || ui_checked(ID_IF_ANIM) || ui_cfg_load_key(dir, "animations", 1) != 0) {
                strcpy_s(why, sizeof why, "W665 3: Schalter aus wirkt nicht");
            }
            on_command(ID_IF_ANIM, BN_CLICKED);
            if (!why[0] && (!g_motion_on || !ui_checked(ID_IF_ANIM) || ui_cfg_load_key(dir, "animations", -1) != -1)) {
                strcpy_s(why, sizeof why, "W665 3: Schalter an nicht zurueck (Zeile soll fehlen)");
            }
        }
        for (li = 0; li < 2 && !why[0]; li++) {
            static const char *const kK[] = { "gui.if_anim", "gui.if_anim_on", "gui.if_anim_off" };
            sb_lang_set(li ? "de" : "en");
            for (k = 0; k < 3 && !why[0]; k++) {
                const char *t = LT(kK[k]);
                if (!t || !t[0] || strcmp(t, kK[k]) == 0) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W665 3: Text %s fehlt (%s)", kK[k], li ? "de" : "en");
                }
            }
        }
        sb_lang_set("en");
    }
    {
        char pth[1200];
        wchar_t wd[1100];
        ui_cfg_path(dir, pth, sizeof pth);
        u8_DeleteFile(pth);
        u8_to_w(dir, wd, 1100);
        RemoveDirectoryW(wd);
    }
    strcpy_s(g_client_dir, sizeof g_client_dir, cd0);
    g_motion_on = mon0;
    ui_set_checked(ID_IF_ANIM, g_motion_on);
    /* 4: Bild */
    if (!why[0]) {
        w665_frame(why, sizeof why);
    }
    sb_lang_set(keep_lang);
    ui_apply_language();
    loctab_set_game(keep_game);
    show_page(keep_page);
    if (!why[0]) {
        GT_OK("74z W665 LAUNCHER-MOTION (Fenster 784 hoch (W894/W929), gleich fuer SB/LoC und jede offene Unterseite, Leiste nie "
              "gequetscht/abgeschnitten a/b/gross EN/DE; Unterpunkte fahren aus/ein, Wechsel wischt, endet nach der Dauer "
              "in der Endlage, Eingabe waehrend der Animation wirkt, ohne Fokuswechsel; aus mit Windows/Schalter/Shots)");
    } else {
        GT_FAIL("74z W665 LAUNCHER-MOTION", "%s", why);
    }
}
