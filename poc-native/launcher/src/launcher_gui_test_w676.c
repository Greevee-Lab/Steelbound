/* launcher_gui_test_w676.c - W676 MONQ-SHARP: GUI-Selbsttest (Fall 75a) fuer den Schalter "Sharp monitor image"
 * (cfg monitor_sharp, Karte Graphics > Monitor image, beide Spiele). Laeuft im offenen Test-Fenster (ausserhalb des
 * Bildschirms, ohne Fokus), nur eigene Testbilder und eigene Dateien im TEMP (keine Spieldaten, keine Eingaben); Klicks
 * als WM_COMMAND an das eigene Fenster (kein SendInput). Prueft:
 *  1 Lage (SB und LoC): Schalter nur im Reiter Monitor image sichtbar, W683: linke Haelfte der Leiste unter dem
 *    Raster, Erklaerung darunter innerhalb der Karte (MONQ_CARD_H), keine Ueberlappung mit Kacheln, Optionsfeldern
 *    und der Auswahl Grain timing;
 *  2 Grau-Regel (sb_monq_sharp.h, wie ESC): Stufen 0/1 bedienbar, 2..4 grau (Klick aendert nichts, Text "schon
 *    scharf"); Wert bleibt beim Wechsel gemerkt; Klick schaltet und meldet in der Statuszeile;
 *  3 Datei: 0/1 je Spiel ueber Oberflaeche -> Datei -> Oberflaeche, genau eine Zeile monitor_sharp unter [render];
 *  4 ESC <-> Launcher: Datei, wie ESC > Display sie schreibt (Zeile ersetzen bzw. unter [render] anhaengen), uebernimmt
 *    der Launcher wie nach dem Spielende (lcfg_merge_external) und zeigt den Schalter;
 *  5 Presets (Original/Enhanced/Remastered, SB und LoC) lassen den Schalter stehen; Experimental (Gruppe Monitor),
 *    "Back to original" setzt ihn zurueck; Tooltip nennt Experimental;
 *  6 Vorschau: Original/High resolution ohne Schalter mit Fokus-Unschaerfe (sichtbar verschieden), 2..4 gleich;
 *  7 Layout EN/DE, normale und grosse Schrift: Schaltertext und Erklaerungen passen ins Feld. */
#include "launcher_gui_int.h"
#include "launcher_orig.h"
#include "sb_monq_sharp.h"
#include "sb_cfgline.h"

static int w676_overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static void w676_open(int g)
{
    loctab_set_game(g);
    show_page(P_GFX);
    on_command(ID_NAVSUB_GFX0 + 2, BN_CLICKED); /* Unterpunkt Monitor image */
    pump();
}

static void w676_level(int q)
{
    on_command(ID_MONQ_R0 + q, BN_CLICKED); /* W683: Optionsfeld statt Auswahlliste */
    pump();
}

/* Zeilen "monitor_sharp=" in der Datei; letzter Wert nach *last */
static int w676_lines(const char *path, int *last)
{
    FILE *fp = NULL;
    char line[1024];
    int n = 0;
    if (u8_fopen_s(&fp, path, "r") != 0 || !fp) { return -1; }
    while (fgets(line, sizeof line, fp)) {
        line[strcspn(line, "\r\n")] = 0;
        if (sb_cfg_line_is_key(line, "monitor_sharp")) {
            n++;
            if (last) { *last = atoi(strchr(line, '=') + 1); }
        }
    }
    fclose(fp);
    return n;
}

/* wie das ESC-Menue (sb_ovl_cfg_write mit sb_cfgline.h): vorhandene Zeile ersetzen, sonst unter [render] anhaengen */
static int w676_esc_write(const char *f, int v, int drop)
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
        if (sb_cfg_line_is_key(line, "monitor_sharp")) {
            if (drop || done) { continue; } /* aelterer Launcher ohne Schluessel bzw. Dublette */
            ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "monitor_sharp=%d\n", v);
            done = 1;
            continue;
        }
        ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "%s\n", line);
    }
    if (!done) { /* fehlt (aelterer Launcher): unter [render] anhaengen */
        if (!strstr(out, "[render]\n")) { ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "[render]\n"); }
        ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "monitor_sharp=%d\n", v);
    }
    write_file(f, out);
    return 1;
}

/* 1: Lage im Reiter Monitor image */
static void w676_layout_pos(int g, char *why, size_t cap)
{
    const uictl_t *t = ui_find(ID_MONQ_SHARP), *q = ui_find(ID_GCLOCK);
    int i, ty;
    w676_open(g);
    if (!t || !ui_visible_on(t, P_GFX) || !IsWindowVisible(t->h)) {
        _snprintf_s(why, cap, _TRUNCATE, "W676 1 %s: Schalter nicht sichtbar", g == LGAME_LOC ? "LoC" : "SB");
        return;
    }
    on_command(ID_NAVSUB_GFX0 + 0, BN_CLICKED); /* Reiter Preset: Schalter verborgen */
    pump();
    if (IsWindowVisible(t->h) || ui_visible_on(t, P_DISPLAY)) {
        strcpy_s(why, cap, "W676 1: Schalter ausserhalb des Reiters Monitor image sichtbar");
    }
    w676_open(g);
    ty = MONQ_HINT_Y + MONQ_HINT_H; /* Unterkante der Erklaerung (W683: unter der Leiste) */
    if (!why[0] && (t->x != MONQ_SHARP_X || t->y != MONQ_SHARP_Y || t->w != MONQ_SHARP_W || t->x + t->w > CX0 + 18 + MONQ_BAR_HALF ||
                    t->y < MONQ_BAR_Y || t->y + t->h_ > MONQ_BAR_Y + MONQ_BAR_H || ty > GFX_Y0 + MONQ_CARD_H)) {
        _snprintf_s(why, cap, _TRUNCATE, "W676 1: Schalter (%d,%d %dx%d, Text bis %d) nicht in der linken Haelfte der Leiste", t->x,
                    t->y, t->w, t->h_, ty);
    }
    for (i = 0; i < MONQ_PV_N && !why[0]; i++) {
        const uictl_t *v = ui_find(ID_MONQ_PV0 + i);
        const uictl_t *r = ui_find(ID_MONQ_R0 + i);
        if ((v && w676_overlap(t->x, t->y, t->w, ty - t->y, v->x, v->y, v->w, v->h_)) ||
            (r && w676_overlap(t->x, t->y, t->w, ty - t->y, r->x, r->y, r->w, r->h_))) {
            _snprintf_s(why, cap, _TRUNCATE, "W676 1: Schalter ueberlappt Vorschau %d", i);
        }
    }
    if (!why[0] && q && w676_overlap(t->x, t->y, t->w, ty - t->y, q->x, q->y, q->w, q->h_)) {
        strcpy_s(why, cap, "W676 1: Schalter ueberlappt die Auswahl Grain timing");
    }
}

/* 2: Grau-Regel + Klick */
static void w676_gray(int g, char *why, size_t cap)
{
    int q;
    w676_open(g);
    w676_level(0);
    ui_set_checked(ID_MONQ_SHARP, 0);
    for (q = 0; q < LCFG_MONQ_N_SB && !why[0]; q++) {
        int en, was;
        w676_level(q);
        en = IsWindowEnabled(ctl(ID_MONQ_SHARP)) != FALSE;
        if (en != !sb_monq_focus_fixed(q) || en != (q < 2)) {
            _snprintf_s(why, cap, _TRUNCATE, "W676 2 %s: Stufe %d Schalter %s", g == LGAME_LOC ? "LoC" : "SB", q,
                        en ? "bedienbar" : "grau");
            break;
        }
        was = ui_checked(ID_MONQ_SHARP);
        g_status[0] = 0;
        on_command(ID_MONQ_SHARP, BN_CLICKED);
        pump();
        if (en && (ui_checked(ID_MONQ_SHARP) == was || !strstr(g_status, LT("gui.monq_sharp_st_on")))) {
            _snprintf_s(why, cap, _TRUNCATE, "W676 2: Stufe %d Klick schaltet nicht / Statuszeile '%.60s'", q, g_status);
        } else if (!en && ui_checked(ID_MONQ_SHARP) != was) {
            _snprintf_s(why, cap, _TRUNCATE, "W676 2: Stufe %d grau, Klick schaltet trotzdem", q);
        }
        if (en) { /* zurueck auf aus, Status "aus" */
            on_command(ID_MONQ_SHARP, BN_CLICKED);
            pump();
            if (!why[0] && (ui_checked(ID_MONQ_SHARP) || !strstr(g_status, LT("gui.monq_sharp_st_off")))) {
                _snprintf_s(why, cap, _TRUNCATE, "W676 2: Stufe %d zurueck auf aus", q);
            }
        }
    }
    if (!why[0]) { /* Wert bleibt gemerkt: an bei Stufe 1, Wechsel auf 4 (grau) und zurueck */
        w676_level(1);
        on_command(ID_MONQ_SHARP, BN_CLICKED);
        w676_level(LCFG_MONQ_CLEAR);
        if (!ui_checked(ID_MONQ_SHARP) || IsWindowEnabled(ctl(ID_MONQ_SHARP))) {
            strcpy_s(why, cap, "W676 2: bei Clear CRT nicht grau oder Wert verloren");
        }
        w676_level(1);
        if (!why[0] && (!ui_checked(ID_MONQ_SHARP) || !IsWindowEnabled(ctl(ID_MONQ_SHARP)))) {
            strcpy_s(why, cap, "W676 2: zurueck auf High resolution - Wert verloren");
        }
        on_command(ID_MONQ_SHARP, BN_CLICKED);
    }
}

/* 3 + 4: Datei, ESC -> Launcher */
static void w676_file(char *why, size_t cap)
{
    char tmp[1024], f[1100];
    int g, v, last = -1, nl;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(f, sizeof f, _TRUNCATE, "%sw676_user_%lu.cfg", tmp, GetCurrentProcessId());
    for (g = 0; g < 2 && !why[0]; g++) {
        for (v = 0; v < 2 && !why[0]; v++) {
            launcher_settings_t a, b;
            w676_open(g ? LGAME_LOC : LGAME_SB);
            w676_level(v ? 1 : 0);
            ui_set_checked(ID_MONQ_SHARP, v);
            snap_settings(&a);
            u8_DeleteFile(f);
            if (a.monitor_sharp != v || lcfg_save_user(f, &a) != 0) {
                _snprintf_s(why, cap, _TRUNCATE, "W676 3: Oberflaeche -> Einstellung %d (soll %d) / Datei", a.monitor_sharp, v);
                break;
            }
            nl = w676_lines(f, &last);
            lcfg_defaults(&b);
            b.monitor_sharp = !v;
            lcfg_load_file(f, &b);
            ui_set_checked(ID_MONQ_SHARP, !v);
            ui_from_settings(&b);
            if (nl != 1 || last != v || b.monitor_sharp != v || ui_checked(ID_MONQ_SHARP) != v) {
                _snprintf_s(why, cap, _TRUNCATE, "W676 3 %s: Wert %d - %d Zeilen, letzte %d, gelesen %d, Schalter %d",
                            g ? "LoC" : "SB", v, nl, last, b.monitor_sharp, ui_checked(ID_MONQ_SHARP));
            }
        }
    }
    for (v = 0; v < 2 && !why[0]; v++) { /* ESC schreibt (v = 0: Zeile ersetzt, v = 1: aelterer Launcher, angehaengt) */
        launcher_settings_t base, ui, disk;
        int n;
        lcfg_defaults(&base);
        if (lcfg_save_user(f, &base) != 0 || !w676_esc_write(f, 1, v)) {
            strcpy_s(why, cap, "W676 4: Datei");
            break;
        }
        ui = base;
        disk = base;
        w676_open(LGAME_SB);
        ui_from_settings(&base);
        lcfg_load_file(f, &disk);
        n = lcfg_merge_external(&ui, &base, &disk);
        ui_from_settings(&ui);
        if (n < 1 || ui.monitor_sharp != 1 || !ui_checked(ID_MONQ_SHARP) || w676_lines(f, NULL) != 1) {
            _snprintf_s(why, cap, _TRUNCATE, "W676 4 Fall %d: uebernommen %d, Wert %d, Schalter %d, Zeilen %d", v, n,
                        ui.monitor_sharp, ui_checked(ID_MONQ_SHARP), w676_lines(f, NULL));
        }
    }
    u8_DeleteFile(f);
}

/* 5: Presets lassen den Schalter stehen; Experimental */
static void w676_preset(char *why, size_t cap)
{
    static const struct { int g, p; } kp[] = {
        { LGAME_SB, LGP_ORIGINAL }, { LGAME_SB, LGP_ENHANCED }, { LGAME_SB, LGP_REMASTERED },
        { LGAME_LOC, LGP_ORIGINAL }, { LGAME_LOC, LGP_ENHANCED }, { LGAME_LOC, LGP_REMASTERED },
    };
    int i, keep_conf = g_confirm_auto;
    char tt[900];
    g_confirm_auto = 1;
    for (i = 0; i < (int)(sizeof kp / sizeof kp[0]) && !why[0]; i++) {
        launcher_settings_t s;
        w676_open(kp[i].g);
        w676_level(1);
        ui_set_checked(ID_MONQ_SHARP, 1);
        show_page(P_GFX);
        on_command(ID_NAVSUB_GFX0 + 0, BN_CLICKED);
        pump();
        on_command(ID_GP0 + kp[i].p, BN_CLICKED);
        pump();
        snap_settings(&s);
        if (!ui_checked(ID_MONQ_SHARP) || s.monitor_sharp != 1) {
            _snprintf_s(why, cap, _TRUNCATE, "W676 5: %s Preset %d setzt den Schalter auf %d", kp[i].g == LGAME_LOC ? "LoC" : "SB",
                        kp[i].p, s.monitor_sharp);
        }
        ui_set_checked(ID_MONQ_SHARP, 0);
    }
    g_confirm_auto = keep_conf;
    if (!why[0]) {
        launcher_settings_t d, x;
        unsigned mon = 1u << SB_OFG_MONITOR;
        lcfg_defaults(&d);
        x = d;
        x.monitor_sharp = 1;
        if ((lorig_mask(&d, 0) & mon) || !(lorig_mask(&x, 0) & mon)) {
            strcpy_s(why, cap, "W676 5: Experimental (Gruppe Monitor) falsch");
        }
        lorig_reset(&x);
        if (!why[0] && x.monitor_sharp != 0) {
            strcpy_s(why, cap, "W676 5: Back to original laesst den Schalter an");
        }
    }
    if (!why[0]) {
        xtip_text(ID_MONQ_SHARP, tt, sizeof tt);
        if (!strstr(tt, LT("gui.exp_tip")) || !strstr(tt, LT("gui.monq_sharp_tip"))) {
            strcpy_s(why, cap, "W676 5: Tooltip ohne Experimental-Hinweis");
        }
    }
}

/* 6: Vorschau */
static void w676_preview(char *why, size_t cap)
{
    int q;
    for (q = 0; q < LCFG_MONQ_N_SB && !why[0]; q++) {
        int d = monq_preview_sharp_diff(q, MONQ_PV_W, MONQ_PV_H);
        if (d < 0 || (q < 2 && d < 1) || (q >= 2 && d != 0)) {
            _snprintf_s(why, cap, _TRUNCATE, "W676 6: Vorschau Stufe %d ohne/mit Schalter Abw. %d", q, d);
        }
    }
}

/* 7: Layout EN/DE, normale und grosse Schrift */
static void w676_layout_txt(char *why, size_t cap)
{
    int li, big, id0 = g_lay.id, sz0 = g_lay.size;
    const int th = MONQ_HINT_H; /* W683: Erklaerung unter der Leiste */
    for (big = 0; big < 2 && !why[0]; big++) {
        if (big) { lay_switch(LLAY_A, LLAY_SZ_LARGE); }
        for (li = 0; li < 2 && !why[0]; li++) {
            sb_lang_set(li ? "de" : "en");
            ui_apply_language();
            w676_open(LGAME_SB);
            if (!ui_text_fits(F_BODY, LT("gui.monq_sharp"), 0, 0, MONQ_SHARP_W - 50, MONQ_SHARP_H, 1) ||
                !ui_text_fits(F_TINY, LT("gui.monq_sharp_txt"), 0, 0, MONQ_BAR_HALF - 16, th, 0) ||
                !ui_text_fits(F_TINY, LT("gui.monq_sharp_fixed"), 0, 0, MONQ_BAR_HALF - 16, th, 0)) {
                _snprintf_s(why, cap, _TRUNCATE, "W676 7 %s%s: Schalter-/Erklaerungstext zu lang", li ? "de" : "en",
                            big ? "/gross" : "");
            }
        }
    }
    lay_switch(id0, sz0);
    pump();
    sb_lang_set("en");
    ui_apply_language();
}

__declspec(noinline) void w676_gui_selftest(int *pass, int *fail)
{
    char why[300] = "";
    int keep_game = g_game, keep_page = g_page, keep_tab = g_gfx_tab, g;
    static launcher_settings_t keep_s[2];
    for (g = 0; g < 2; g++) {
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        snap_settings(&keep_s[g]);
    }
    w676_layout_pos(LGAME_SB, why, sizeof why);
    if (!why[0]) { w676_layout_pos(LGAME_LOC, why, sizeof why); }
    if (!why[0]) { w676_gray(LGAME_SB, why, sizeof why); }
    if (!why[0]) { w676_gray(LGAME_LOC, why, sizeof why); }
    if (!why[0]) { w676_file(why, sizeof why); }
    if (!why[0]) { w676_preset(why, sizeof why); }
    if (!why[0]) { w676_preview(why, sizeof why); }
    if (!why[0]) { w676_layout_txt(why, sizeof why); }
    for (g = 0; g < 2; g++) { /* Stand beider Spiele wiederherstellen */
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        ui_from_settings(&keep_s[g]);
    }
    loctab_set_game(keep_game);
    g_gfx_tab = keep_tab;
    show_page(keep_page);
    pump();
    if (!why[0]) {
        GT_OK("75a W676 MONQ-SHARP (Sharp monitor image: SB/LoC links in der Leiste unter dem Raster, nur Reiter Monitor image, grau bei "
              "Stufen 2..4 mit Wert gemerkt, Datei 0/1 eine Zeile, ESC-Wert -> Launcher, Presets lassen ihn stehen, "
              "Experimental + Back to original, Vorschau 0/1 mit/ohne Fokus-Unschaerfe, Layout EN/DE normal/gross)");
    } else {
        GT_FAIL("75a W676 MONQ-SHARP", "%s", why);
    }
}
