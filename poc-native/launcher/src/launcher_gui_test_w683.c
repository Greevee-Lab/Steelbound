/* launcher_gui_test_w683.c - W683 GRAIN-CLOCK: GUI-Selbsttest (Fall 75f) fuer die Auswahl "Grain timing"
 * (cfg monitor_grain_clock, Karte Graphics > Monitor image, beide Spiele). Laeuft im offenen Test-Fenster (ausserhalb
 * des Bildschirms, ohne Fokus), nur eigene Dateien im TEMP (keine Spieldaten, keine Eingaben); Auswahl als
 * CBN_SELCHANGE an das eigene Fenster (kein SendInput). Prueft:
 *  1 Lage (SB und LoC): Auswahl nur im Reiter Monitor image sichtbar, rechte Haelfte der Leiste unter dem Kachel-
 *    Raster (Beschriftung davor, Erklaerung darunter) in der Karte (Hoehe MONQ_CARD_H, ueber der Fussleiste); keine
 *    Auswahlliste "Monitor image" mehr (Nutzer 2.12.), keine Ueberlappung mit Kacheln, Optionsfeldern und dem Schalter
 *    Sharp monitor image; zwei Eintraege in der Reihenfolge des Schluessels (0 Every frame, 1 Game rate);
 *  2 Auswahl: Stufe 1/0 meldet sich in der Statuszeile, Einstellung folgt;
 *  3 Datei: 0/1 je Spiel ueber Oberflaeche -> Datei -> Oberflaeche, genau eine Zeile monitor_grain_clock unter
 *    [render]; Werte ausserhalb 0..1 begrenzt wie der Client (hcfg.c HK_C 0..1);
 *  4 ESC <-> Launcher: Datei, wie ESC > Display sie schreibt (Zeile ersetzen bzw. unter [render] anhaengen), uebernimmt
 *    der Launcher wie nach dem Spielende (lcfg_merge_external) und zeigt die Auswahl; eigene Aenderung gewinnt;
 *  5 Presets (Original/Enhanced/Remastered, SB und LoC) lassen die Auswahl stehen; Experimental (Gruppe Monitor) nur
 *    bei Game rate, "Back to original" setzt Every frame; Tooltip nennt Experimental und beide Stufen;
 *  6 Layout EN/DE, normale und grosse Schrift: Beschriftung, Eintraege und Erklaerung passen. */
#include "launcher_gui_int.h"
#include "launcher_orig.h"
#include "sb_cfgline.h"

static int w683_overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static void w683_open(int g)
{
    loctab_set_game(g);
    show_page(P_GFX);
    on_command(ID_NAVSUB_GFX0 + 2, BN_CLICKED); /* Unterpunkt Monitor image */
    pump();
}

static void w683_pick(int v)
{
    ComboBox_SetCurSel(ctl(ID_GCLOCK), v);
    on_command(ID_GCLOCK, CBN_SELCHANGE);
    pump();
}

/* Zeilen "monitor_grain_clock=" in der Datei; letzter Wert nach *last, *in_render = alle unter [render] */
static int w683_lines(const char *path, int *last, int *in_render)
{
    FILE *fp = NULL;
    char line[1024], sec[64] = "";
    int n = 0, ok = 1;
    if (u8_fopen_s(&fp, path, "r") != 0 || !fp) { return -1; }
    while (fgets(line, sizeof line, fp)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '[') { strncpy_s(sec, sizeof sec, line, _TRUNCATE); continue; }
        if (sb_cfg_line_is_key(line, "monitor_grain_clock")) {
            n++;
            if (last) { *last = atoi(strchr(line, '=') + 1); }
            if (strcmp(sec, "[render]") != 0) { ok = 0; }
        }
    }
    fclose(fp);
    if (in_render) { *in_render = ok; }
    return n;
}

/* wie das ESC-Menue (sb_ovl_cfg_write mit sb_cfgline.h): vorhandene Zeile ersetzen, sonst unter [render] anhaengen */
static int w683_esc_write(const char *f, int v, int drop)
{
    static char in[65536], out[65536];
    FILE *fp = NULL;
    size_t got = 0, ol = 0;
    int done = 0;
    char *p, *e;
    if (u8_fopen_s(&fp, f, "rb") != 0 || !fp) { return 0; }
    got = fread(in, 1, sizeof in - 1, fp);
    in[got] = 0;
    fclose(fp);
    out[0] = 0;
    for (p = in; *p; p = e ? e + 1 : p + strlen(p)) {
        char line[1024];
        size_t ll;
        e = strchr(p, '\n');
        ll = e ? (size_t)(e - p) : strlen(p);
        if (ll >= sizeof line) { ll = sizeof line - 1; }
        memcpy(line, p, ll);
        line[ll] = 0;
        if (ll && line[ll - 1] == '\r') { line[ll - 1] = 0; }
        if (sb_cfg_line_is_key(line, "monitor_grain_clock")) {
            if (drop || done) { continue; } /* aelterer Launcher ohne Schluessel bzw. Dublette */
            ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "monitor_grain_clock=%d\n", v);
            done = 1;
            continue;
        }
        ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "%s\n", line);
    }
    if (!done) { /* fehlt (aelterer Launcher): anhaengen, [render] nur anlegen, wenn er fehlt (wie sb_ovl_cfg_write) */
        if (!strstr(out, "[render]\n")) { ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "[render]\n"); }
        ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "monitor_grain_clock=%d\n", v);
    }
    write_file(f, out);
    return 1;
}

/* 1: Lage im Reiter Monitor image */
static void w683_layout_pos(int g, char *why, size_t cap)
{
    const uictl_t *t = ui_find(ID_GCLOCK), *s = ui_find(ID_MONQ_SHARP);
    const char *gn = g == LGAME_LOC ? "LoC" : "SB";
    const int hx = CX0 + 18 + MONQ_BAR_HALF + 8, hw = GP_GRID_W - MONQ_BAR_HALF - 12; /* Erklaerung (paint_gfx) */
    int i, card_b = GFX_Y0 + MONQ_CARD_H;
    w683_open(g);
    if (!t || !ui_visible_on(t, P_GFX) || !IsWindowVisible(t->h)) {
        _snprintf_s(why, cap, _TRUNCATE, "W683 1 %s: Auswahl nicht sichtbar", gn);
        return;
    }
    on_command(ID_NAVSUB_GFX0 + 0, BN_CLICKED); /* Reiter Preset: Auswahl verborgen */
    pump();
    if (IsWindowVisible(t->h) || ui_visible_on(t, P_DISPLAY)) {
        strcpy_s(why, cap, "W683 1: Auswahl ausserhalb des Reiters Monitor image sichtbar");
    }
    w683_open(g);
    if (!why[0] && (t->x != GCLOCK_X || t->y != GCLOCK_Y || t->w != GCLOCK_W || t->h_ != 30 ||
                    t->x < CX0 + 18 + MONQ_BAR_HALF || t->x + t->w > CX0 + 18 + GP_GRID_W || t->y < MONQ_BAR_Y ||
                    t->y + t->h_ > MONQ_BAR_Y + MONQ_BAR_H || GCLOCK_LBL_X + GCLOCK_LBL_W > t->x ||
                    MONQ_HINT_Y + MONQ_HINT_H > card_b || card_b > WIN_H - BOT_H - 8)) {
        _snprintf_s(why, cap, _TRUNCATE, "W683 1 %s: Auswahl (%d,%d %dx%d) nicht in der rechten Haelfte der Leiste / Karte (unten %d)",
                    gn, t->x, t->y, t->w, t->h_, card_b);
    }
    for (i = 0; i < MONQ_PV_N + 2 && !why[0]; i++) { /* Kacheln + Optionsfelder (i >= 5: keine weiteren Felder) */
        const uictl_t *v = ui_find(ID_MONQ_PV0 + i), *r = ui_find(ID_MONQ_R0 + i);
        if (i >= MONQ_PV_N) {
            if (r && ui_visible_on(r, P_GFX)) { _snprintf_s(why, cap, _TRUNCATE, "W683 1: zusaetzliches Optionsfeld %d", i); }
            continue;
        }
        if ((v && (w683_overlap(t->x, t->y, t->w, t->h_, v->x, v->y, v->w, v->h_) || w683_overlap(hx, MONQ_HINT_Y, hw, MONQ_HINT_H, v->x, v->y, v->w, v->h_))) ||
            (r && (w683_overlap(t->x, t->y, t->w, t->h_, r->x, r->y, r->w, r->h_) || w683_overlap(hx, MONQ_HINT_Y, hw, MONQ_HINT_H, r->x, r->y, r->w, r->h_)))) {
            _snprintf_s(why, cap, _TRUNCATE, "W683 1: Zeile ueberlappt Kachel/Optionsfeld %d", i);
        }
    }
    if (!why[0] && s && (w683_overlap(t->x, t->y, t->w, t->h_, s->x, s->y, s->w, s->h_) ||
                         w683_overlap(GCLOCK_LBL_X, MONQ_BAR_Y, GCLOCK_LBL_W, MONQ_BAR_H, s->x, s->y, s->w, s->h_) ||
                         w683_overlap(hx, MONQ_HINT_Y, hw, MONQ_HINT_H, CX0 + 22, MONQ_HINT_Y, MONQ_BAR_HALF - 16, MONQ_HINT_H))) {
        strcpy_s(why, cap, "W683 1: Grain timing ueberlappt den Schalter Sharp monitor image / seine Erklaerung");
    }
    if (!why[0]) {
        wchar_t it[2][128];
        wchar_t *w0 = u8_wdup(LT("gui.grain_clock_0")), *w1 = u8_wdup(LT("gui.grain_clock_1"));
        it[0][0] = it[1][0] = 0;
        if (ComboBox_GetCount(ctl(ID_GCLOCK)) == 2) {
            SendMessageW(ctl(ID_GCLOCK), CB_GETLBTEXT, 0, (LPARAM)it[0]);
            SendMessageW(ctl(ID_GCLOCK), CB_GETLBTEXT, 1, (LPARAM)it[1]);
        }
        if (ComboBox_GetCount(ctl(ID_GCLOCK)) != 2 || !w0 || !w1 || wcscmp(it[0], w0) != 0 || wcscmp(it[1], w1) != 0) {
            _snprintf_s(why, cap, _TRUNCATE, "W683 1 %s: %d Eintraege / Reihenfolge falsch", gn, ComboBox_GetCount(ctl(ID_GCLOCK)));
        }
        free(w0);
        free(w1);
    }
}

/* 2: Auswahl + Statuszeile */
static void w683_select(int g, char *why, size_t cap)
{
    int v;
    w683_open(g);
    for (v = 1; v >= 0 && !why[0]; v--) {
        launcher_settings_t a;
        g_status[0] = 0;
        w683_pick(v);
        snap_settings(&a);
        if (a.monitor_grain_clock != v || !strstr(g_status, LT(v ? "gui.grain_clock_st_1" : "gui.grain_clock_st_0"))) {
            _snprintf_s(why, cap, _TRUNCATE, "W683 2 %s: Stufe %d -> Einstellung %d, Statuszeile '%.60s'",
                        g == LGAME_LOC ? "LoC" : "SB", v, a.monitor_grain_clock, g_status);
        }
    }
}

/* 3 + 4: Datei, ESC -> Launcher */
static void w683_file(char *why, size_t cap)
{
    char tmp[1024], f[1100];
    int g, v, last = -1, nl, inr = 0;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(f, sizeof f, _TRUNCATE, "%sw683_user_%lu.cfg", tmp, GetCurrentProcessId());
    for (g = 0; g < 2 && !why[0]; g++) {
        for (v = 0; v < 2 && !why[0]; v++) {
            launcher_settings_t a, b;
            w683_open(g ? LGAME_LOC : LGAME_SB);
            w683_pick(v);
            snap_settings(&a);
            u8_DeleteFile(f);
            if (a.monitor_grain_clock != v || lcfg_save_user(f, &a) != 0) {
                _snprintf_s(why, cap, _TRUNCATE, "W683 3: Oberflaeche -> Einstellung %d (soll %d) / Datei", a.monitor_grain_clock, v);
                break;
            }
            nl = w683_lines(f, &last, &inr);
            lcfg_defaults(&b);
            b.monitor_grain_clock = !v;
            lcfg_load_file(f, &b);
            w683_pick(!v);
            ui_from_settings(&b);
            if (nl != 1 || !inr || last != v || b.monitor_grain_clock != v || ComboBox_GetCurSel(ctl(ID_GCLOCK)) != v) {
                _snprintf_s(why, cap, _TRUNCATE, "W683 3 %s: Wert %d - %d Zeilen (render %d), letzte %d, gelesen %d, Auswahl %d",
                            g ? "LoC" : "SB", v, nl, inr, last, b.monitor_grain_clock, ComboBox_GetCurSel(ctl(ID_GCLOCK)));
            }
        }
    }
    if (!why[0]) { /* Werte ausserhalb 0..1 wie der Client begrenzt */
        static const struct { const char *txt; int want; } kv[] = { { "5", 1 }, { "-3", 0 }, { "1", 1 }, { "0", 0 } };
        int k;
        for (k = 0; k < (int)(sizeof kv / sizeof kv[0]) && !why[0]; k++) {
            launcher_settings_t b;
            char body[128];
            _snprintf_s(body, sizeof body, _TRUNCATE, "[render]\nmonitor_grain_clock=%s\n", kv[k].txt);
            write_file(f, body);
            lcfg_defaults(&b);
            b.monitor_grain_clock = !kv[k].want;
            lcfg_load_file(f, &b);
            if (b.monitor_grain_clock != kv[k].want) {
                _snprintf_s(why, cap, _TRUNCATE, "W683 3: Datei '%s' -> %d (soll %d)", kv[k].txt, b.monitor_grain_clock, kv[k].want);
            }
        }
    }
    for (v = 0; v < 2 && !why[0]; v++) { /* ESC schreibt (v = 0: Zeile ersetzt, v = 1: aelterer Launcher, angehaengt) */
        launcher_settings_t base, ui, disk;
        int n;
        lcfg_defaults(&base);
        if (lcfg_save_user(f, &base) != 0 || !w683_esc_write(f, 1, v)) {
            strcpy_s(why, cap, "W683 4: Datei");
            break;
        }
        ui = base;
        disk = base;
        w683_open(LGAME_SB);
        ui_from_settings(&base);
        lcfg_load_file(f, &disk);
        n = lcfg_merge_external(&ui, &base, &disk);
        ui_from_settings(&ui);
        if (n < 1 || ui.monitor_grain_clock != 1 || ComboBox_GetCurSel(ctl(ID_GCLOCK)) != 1 || w683_lines(f, NULL, NULL) != 1) {
            _snprintf_s(why, cap, _TRUNCATE, "W683 4 Fall %d: uebernommen %d, Wert %d, Auswahl %d, Zeilen %d", v, n,
                        ui.monitor_grain_clock, ComboBox_GetCurSel(ctl(ID_GCLOCK)), w683_lines(f, NULL, NULL));
        }
    }
    if (!why[0]) { /* eigene Aenderung in der Oberflaeche gewinnt gegen den ESC-Wert */
        launcher_settings_t base, ui, disk;
        lcfg_defaults(&base);
        ui = base;
        ui.monitor_grain_clock = 1; /* im Launcher geaendert */
        if (lcfg_save_user(f, &base) == 0 && w683_esc_write(f, 0, 0)) {
            disk = base;
            lcfg_load_file(f, &disk);
            disk.monitor_grain_clock = 0;
            (void)lcfg_merge_external(&ui, &base, &disk);
            if (ui.monitor_grain_clock != 1) { strcpy_s(why, cap, "W683 4: eigene Aenderung vom ESC-Wert ueberschrieben"); }
        }
    }
    u8_DeleteFile(f);
}

/* 5: Presets lassen die Auswahl stehen; Experimental */
static void w683_preset(char *why, size_t cap)
{
    static const struct { int g, p; } kp[] = {
        { LGAME_SB, LGP_ORIGINAL }, { LGAME_SB, LGP_ENHANCED }, { LGAME_SB, LGP_REMASTERED },
        { LGAME_LOC, LGP_ORIGINAL }, { LGAME_LOC, LGP_ENHANCED }, { LGAME_LOC, LGP_REMASTERED },
    };
    int i, keep_conf = g_confirm_auto;
    char tt[1200];
    g_confirm_auto = 1;
    for (i = 0; i < (int)(sizeof kp / sizeof kp[0]) && !why[0]; i++) {
        launcher_settings_t s;
        w683_open(kp[i].g);
        w683_pick(1);
        show_page(P_GFX);
        on_command(ID_NAVSUB_GFX0 + 0, BN_CLICKED);
        pump();
        on_command(ID_GP0 + kp[i].p, BN_CLICKED);
        pump();
        snap_settings(&s);
        if (ComboBox_GetCurSel(ctl(ID_GCLOCK)) != 1 || s.monitor_grain_clock != 1) {
            _snprintf_s(why, cap, _TRUNCATE, "W683 5: %s Preset %d setzt Grain timing auf %d", kp[i].g == LGAME_LOC ? "LoC" : "SB",
                        kp[i].p, s.monitor_grain_clock);
        }
        w683_pick(0);
    }
    g_confirm_auto = keep_conf;
    if (!why[0]) {
        launcher_settings_t d, x;
        unsigned mon = 1u << SB_OFG_MONITOR;
        lcfg_defaults(&d);
        x = d;
        x.monitor_grain_clock = 1;
        if (d.monitor_grain_clock != 0 || (lorig_mask(&d, 0) & mon) || !(lorig_mask(&x, 0) & mon)) {
            strcpy_s(why, cap, "W683 5: Standard / Experimental (Gruppe Monitor) falsch");
        }
        lorig_reset(&x);
        if (!why[0] && x.monitor_grain_clock != 0) {
            strcpy_s(why, cap, "W683 5: Back to original laesst Game rate stehen");
        }
    }
    if (!why[0]) {
        xtip_text(ID_GCLOCK, tt, sizeof tt);
        if (!strstr(tt, LT("gui.exp_tip")) || !strstr(tt, LT("gui.grain_clock_tip"))) {
            strcpy_s(why, cap, "W683 5: Tooltip ohne Experimental-Hinweis / Erklaerung");
        }
    }
}

/* 6: Layout EN/DE, normale und grosse Schrift */
static void w683_layout_txt(char *why, size_t cap)
{
    int li, big, id0 = g_lay.id, sz0 = g_lay.size;
    for (big = 0; big < 2 && !why[0]; big++) {
        if (big) { lay_switch(LLAY_A, LLAY_SZ_LARGE); }
        for (li = 0; li < 2 && !why[0]; li++) {
            sb_lang_set(li ? "de" : "en");
            ui_apply_language();
            w683_open(LGAME_SB);
            if (!ui_text_fits(F_SMALL, LT("gui.grain_clock"), 0, 0, GCLOCK_LBL_W, MONQ_BAR_H, 1) ||
                !ui_text_fits(F_BODY, LT("gui.grain_clock_0"), 0, 0, GCLOCK_W - 40, 30, 1) ||
                !ui_text_fits(F_BODY, LT("gui.grain_clock_1"), 0, 0, GCLOCK_W - 40, 30, 1) ||
                !ui_text_fits(F_TINY, LT("gui.grain_clock_txt"), 0, 0, GP_GRID_W - MONQ_BAR_HALF - 12, MONQ_HINT_H, 0) ||
                !ui_text_fits(F_TINY, LT(g_game == LGAME_LOC ? "gui.gfx_monq_txt_loc" : "gui.gfx_monq_txt"), 0, 0,
                              MONQ_PV_W - 8, MONQ_PV_H + 4 + MONQ_R_H, 0) ||
                !ui_text_fits(F_TINY, LT("gui.gfx_monq_txt_loc"), 0, 0, MONQ_PV_W - 8, MONQ_PV_H + 4 + MONQ_R_H, 0)) {
                _snprintf_s(why, cap, _TRUNCATE, "W683 6 %s%s: Beschriftung/Eintrag/Erklaerung zu lang", li ? "de" : "en",
                            big ? "/gross" : "");
            }
            {
                int q;
                for (q = 0; q < MONQ_PV_N && !why[0]; q++) { /* Optionsfeld: Kreis + Name in einer Zeile */
                    if (!ui_text_fits(F_BODY, LT(monq_key(q)), 0, 0, MONQ_PV_W - 34, MONQ_R_H, 1)) {
                        _snprintf_s(why, cap, _TRUNCATE, "W683 6 %s%s: Name der Stufe %d passt nicht ins Optionsfeld",
                                    li ? "de" : "en", big ? "/gross" : "", q);
                    }
                }
            }
        }
    }
    lay_switch(id0, sz0);
    pump();
    sb_lang_set("en");
    ui_apply_language();
}

__declspec(noinline) void w683_gui_selftest(int *pass, int *fail)
{
    char why[300] = "";
    int keep_game = g_game, keep_page = g_page, keep_tab = g_gfx_tab, g;
    static launcher_settings_t keep_s[2];
    for (g = 0; g < 2; g++) {
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        snap_settings(&keep_s[g]);
    }
    w683_layout_pos(LGAME_SB, why, sizeof why);
    if (!why[0]) { w683_layout_pos(LGAME_LOC, why, sizeof why); }
    if (!why[0]) { w683_select(LGAME_SB, why, sizeof why); }
    if (!why[0]) { w683_select(LGAME_LOC, why, sizeof why); }
    if (!why[0]) { w683_file(why, sizeof why); }
    if (!why[0]) { w683_preset(why, sizeof why); }
    if (!why[0]) { w683_layout_txt(why, sizeof why); }
    for (g = 0; g < 2; g++) { /* Stand beider Spiele wiederherstellen */
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        ui_from_settings(&keep_s[g]);
    }
    loctab_set_game(keep_game);
    g_gfx_tab = keep_tab;
    show_page(keep_page);
    pump();
    if (!why[0]) {
        GT_OK("75f W683 GRAIN-CLOCK (Grain timing: SB/LoC rechts in der Leiste unter den Kacheln, ohne Auswahlliste Monitor "
              "image, nur Reiter Monitor image, "
              "Every frame/Game rate mit Statuszeile, Datei 0/1 eine Zeile unter [render], Werte begrenzt wie der Client, "
              "ESC-Wert -> Launcher, eigene Aenderung gewinnt, Presets lassen sie stehen, Experimental + Back to original, "
              "Layout EN/DE normal/gross)");
    } else {
        GT_FAIL("75f W683 GRAIN-CLOCK", "%s", why);
    }
}
