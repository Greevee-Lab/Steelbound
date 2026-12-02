/* launcher_gui_test_w646.c - W646 MONQ-CLEAR / W664 MONQ-CLEAR2: GUI-Selbsttest (Fall 74u) fuer die 5. Stufe
 * "Monitor image" (klare Bildroehre, seit W664 in beiden Spielen) und die Speicher-Kette. Laeuft im offenen
 * Test-Fenster (ausserhalb des Bildschirms, ohne Fokus), nur eigene Testbilder und eigene Dateien im TEMP (keine
 * Spieldaten, keine Eingaben); Klicks als WM_COMMAND an das eigene Fenster (kein SendInput). Prueft:
 *  1 SB: Auswahl mit 5 Stufen, 5 Vorschaubilder sichtbar, Klick auf das 5. waehlt Stufe 4 (Auswahl + Einstellung);
 *  2 Vorschau: Stufe 4 sichtbar verschieden von 1, 2 und 3 (gemeinsamer Renderer launcher_gui_monq.c);
 *  3 Lage: 3 x 2 Raster ohne Ueberlappung, Bilder + Unterschriften innerhalb der Karte (Hoehe 428);
 *  4 LoC (W664): Auswahl mit 5 Stufen, alle 5 Vorschaubilder sichtbar, Klick auf das 5. waehlt Stufe 4;
 *  5 Datei: je Stufe 0..4 bleibt der Wert nach Speichern/Lesen, 5 wird verworfen (Original);
 *  6 Dubletten (W664-Ursache): steht monitor_quality zweimal in der Datei (alter ESC-Stand), schreibt Speichern genau
 *    eine Zeile mit dem neuen Wert, Lesen ergibt ihn; frisch geschriebene Datei: jeder Schluessel hoechstens einmal;
 *  7 Preset-Wechsel (W664): Original/Enhanced lassen eine gewaehlte Stufe stehen; SB Remastered setzt sie sichtbar
 *    auf 1 (Auswahl + Statuszeile nennt das Monitorbild); LoC Remastered laesst sie stehen. */
#include "launcher_gui_int.h"
#include "sb_cfgline.h" /* W664: sb_cfg_line_is_key */

static int w646_rect_overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

/* W664: Zeilen "key=" in der Datei zaehlen (wie sb_cfg_line_is_key); letzter Wert nach *last */
static int w664_key_lines(const char *path, const char *key, int *last)
{
    FILE *fp = NULL;
    char line[1024];
    int n = 0;
    if (u8_fopen_s(&fp, path, "r") != 0 || !fp) { return -1; }
    while (fgets(line, sizeof line, fp)) {
        line[strcspn(line, "\r\n")] = 0;
        if (sb_cfg_line_is_key(line, key)) {
            n++;
            if (last) { *last = atoi(strchr(line, '=') + 1); }
        }
    }
    fclose(fp);
    return n;
}

/* W664: Monitorbild-Seite des Spiels g oeffnen */
static void w664_open_monq(int g)
{
    loctab_set_game(g);
    show_page(P_GFX);
    on_command(ID_NAVSUB_GFX0 + 2, BN_CLICKED); /* Unterpunkt Monitor image */
    pump();
}

/* W664 7: Preset p im Spiel g auf Stufe 4 anwenden; Rueckgabe Stufe danach, *named = Statuszeile nennt das Monitorbild */
static int w664_preset_after(int g, int p, int *named)
{
    char want[200];
    w664_open_monq(g);
    on_command(ID_MONQ_R0 + LCFG_MONQ_CLEAR, BN_CLICKED); /* W683: Optionsfeld statt Auswahlliste */
    show_page(P_GFX);
    on_command(ID_NAVSUB_GFX0 + 0, BN_CLICKED); /* Unterpunkt Preset */
    pump();
    g_status[0] = 0;
    on_command(ID_GP0 + p, BN_CLICKED);
    pump();
    _snprintf_s(want, sizeof want, _TRUNCATE, LT("gui.gfx_monq_by_preset"), LT(monq_key(g_gfx.monitor_quality)));
    *named = strstr(g_status, want) != NULL;
    return monq_sel() == g_gfx.monitor_quality ? g_gfx.monitor_quality : -1;
}

/* W683: sichtbare Optionsfelder der Stufen (frueher Eintraege der Auswahlliste); *nsel = davon gewaehlt */
static int w646_nradio(int *nsel)
{
    int i, n = 0;
    *nsel = 0;
    for (i = 0; i < MONQ_PV_N + 2; i++) {
        const uictl_t *u = ui_find(ID_MONQ_R0 + i);
        if (u && ui_visible_on(u, P_GFX)) {
            n++;
            *nsel += ui_checked(ID_MONQ_R0 + i) != 0;
        }
    }
    return n;
}

__declspec(noinline) void w646_gui_selftest(int *pass, int *fail)
{
    char why[300] = "";
    int keep_game = g_game, keep_page = g_page, keep_tab = g_gfx_tab, keep_conf = g_confirm_auto, m0, i, g, nr, ns;
    static launcher_settings_t keep_s[2]; /* W664: Einstellungen beider Spiele (Abschnitt 7 wendet Presets an) */
    for (g = 0; g < 2; g++) {
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        snap_settings(&keep_s[g]);
    }
    w664_open_monq(LGAME_SB);
    m0 = monq_sel();
    /* 1: SB */
    nr = w646_nradio(&ns);
    if (nr != LCFG_MONQ_N_SB || ns != 1 || monq_count() != LCFG_MONQ_N_SB) {
        _snprintf_s(why, sizeof why, _TRUNCATE, "W646 1: SB hat %d Optionsfelder (%d gewaehlt)", nr, ns);
    }
    for (i = 0; i < MONQ_PV_N && !why[0]; i++) { /* W683: Optionsfeld waehlt, immer genau eins */
        on_command(ID_MONQ_R0 + i, BN_CLICKED);
        w646_nradio(&ns);
        if (monq_sel() != i || g_gfx.monitor_quality != i || ns != 1) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W683 1: Optionsfeld %d -> Stufe %d, Wert %d, %d gewaehlt", i, monq_sel(),
                        g_gfx.monitor_quality, ns);
        }
    }
    if (!why[0]) { /* erneuter Klick auf das gewaehlte Feld laesst es gewaehlt */
        on_command(ID_MONQ_R0 + 2, BN_CLICKED);
        on_command(ID_MONQ_R0 + 2, BN_CLICKED);
        w646_nradio(&ns);
        if (monq_sel() != 2 || ns != 1) { strcpy_s(why, sizeof why, "W683 1: zweiter Klick hebt die Wahl auf"); }
    }
    for (i = 0; i < MONQ_PV_N && !why[0]; i++) {
        if (!ui_visible_on(ui_find(ID_MONQ_PV0 + i), P_GFX)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W646 1: SB-Vorschau %d unsichtbar", i);
        }
    }
    if (!why[0]) {
        on_command(ID_MONQ_PV0 + LCFG_MONQ_CLEAR, STN_CLICKED);
        if (monq_sel() != LCFG_MONQ_CLEAR || g_gfx.monitor_quality != LCFG_MONQ_CLEAR) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W646 1: Klick auf Vorschau 5 -> Auswahl %d, Wert %d",
                        monq_sel(), g_gfx.monitor_quality);
        }
    }
    /* 2: Vorschau */
    if (!why[0]) {
        canvas_t pc;
        int d14, d24, d34;
        memset(&pc, 0, sizeof pc);
        if (cv_make(&pc, 160, 100)) {
            for (i = 0; i < MONQ_PV_N; i++) { monq_preview_paint(&pc, 160, 100, i, 0, 0); }
            cv_free(&pc);
        }
        d14 = monq_preview_diff(1, 4);
        d24 = monq_preview_diff(2, 4);
        d34 = monq_preview_diff(3, 4);
        if (d14 < 2 || d24 < 2 || d34 < 2) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W646 2: Vorschau 4 kaum verschieden (Abw. %d/%d/%d)", d14, d24, d34);
        }
    }
    /* 3: Lage */
    for (i = 0; i < MONQ_PV_N && !why[0]; i++) {
        const uictl_t *u = ui_find(ID_MONQ_PV0 + i);
        int j;
        if (!u || u->x != MONQ_PV_X(i) || u->y != MONQ_PV_Y(i) || u->w != MONQ_PV_W || u->h_ != MONQ_PV_H) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W646 3: Vorschau %d nicht an ihrer Stelle", i);
            break;
        }
        if (u->x < CX0 || u->x + u->w > CX0 + CW || u->y < GFX_Y0 || u->y + u->h_ + 4 + MONQ_R_H > GFX_Y0 + MONQ_CARD_H) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W646 3: Vorschau %d (%d,%d %dx%d) ausserhalb der Karte", i, u->x, u->y,
                        u->w, u->h_);
        }
        for (j = 0; j < i && !why[0]; j++) {
            const uictl_t *v = ui_find(ID_MONQ_PV0 + j);
            if (v && w646_rect_overlap(u->x, u->y, u->w, u->h_ + 4 + MONQ_R_H, v->x, v->y, v->w, v->h_ + 4 + MONQ_R_H)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W646 3: Vorschau %d ueberlappt %d", i, j);
            }
        }
    }
    if (!why[0]) {
        for (i = 0; i < MONQ_PV_N && !why[0]; i++) { /* W683: Optionsfeld direkt unter seiner Kachel, ueberlappt keine */
            const uictl_t *r = ui_find(ID_MONQ_R0 + i);
            int j;
            if (!r || r->x != MONQ_PV_X(i) || r->w != MONQ_PV_W || r->y != MONQ_PV_Y(i) + MONQ_PV_H + 4 || r->h_ != MONQ_R_H) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W683 3: Optionsfeld %d nicht unter seiner Kachel", i);
            }
            for (j = 0; j < MONQ_PV_N && !why[0]; j++) {
                const uictl_t *v = ui_find(ID_MONQ_PV0 + j);
                if (r && v && w646_rect_overlap(r->x, r->y, r->w, r->h_, v->x, v->y, v->w, v->h_)) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W683 3: Optionsfeld %d ueberlappt Kachel %d", i, j);
                }
            }
        }
    }
    on_command(ID_MONQ_R0 + m0, BN_CLICKED);
    /* 4: LoC (W664: 5 Stufen wie SB) */
    if (!why[0]) {
        w664_open_monq(LGAME_LOC);
        m0 = monq_sel();
        nr = w646_nradio(&ns);
        if (nr != LCFG_MONQ_N_LOC || ns != 1 || monq_count() != LCFG_MONQ_N_LOC || LCFG_MONQ_N_LOC != 5) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W664 4: LoC hat %d Optionsfelder (%d gewaehlt)", nr, ns);
        }
        for (i = 0; i < MONQ_PV_N && !why[0]; i++) {
            if (!ui_visible_on(ui_find(ID_MONQ_PV0 + i), P_GFX)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W664 4: LoC-Vorschau %d unsichtbar", i);
            }
        }
        if (!why[0]) {
            on_command(ID_MONQ_PV0 + LCFG_MONQ_CLEAR, STN_CLICKED);
            if (monq_sel() != LCFG_MONQ_CLEAR || g_gfx.monitor_quality != LCFG_MONQ_CLEAR) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W664 4: LoC Klick auf Vorschau 5 -> Auswahl %d, Wert %d",
                            monq_sel(), g_gfx.monitor_quality);
            }
        }
        on_command(ID_MONQ_R0 + m0, BN_CLICKED);
    }
    /* 5 + 6: Datei */
    if (!why[0]) {
        char tmp[1024], f[1100];
        launcher_settings_t a, b;
        FILE *fp = NULL;
        int last = -1, nl;
        u8_GetTempPath(tmp, sizeof tmp);
        _snprintf_s(f, sizeof f, _TRUNCATE, "%sw664_user_%lu.cfg", tmp, GetCurrentProcessId());
        for (i = 0; i < LCFG_MONQ_N_SB && !why[0]; i++) {
            u8_DeleteFile(f);
            lcfg_defaults(&a);
            a.monitor_quality = i;
            if (lcfg_save_user(f, &a) != 0) {
                strcpy_s(why, sizeof why, "W646 5: Testdatei nicht schreibbar");
                break;
            }
            lcfg_defaults(&b);
            b.monitor_quality = -7;
            lcfg_load_file(f, &b);
            if (b.monitor_quality != i) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W646 5: monitor_quality %d -> %d nach Lesen", i, b.monitor_quality);
            }
        }
        if (!why[0] && u8_fopen_s(&fp, f, "w") == 0 && fp) {
            fputs("[render]\nmonitor_quality=5\n", fp);
            fclose(fp);
            lcfg_defaults(&b);
            b.monitor_quality = 2;
            lcfg_load_file(f, &b);
            if (b.monitor_quality != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W646 5: monitor_quality 5 -> %d statt Original", b.monitor_quality);
            }
        }
        /* 6: alte Datei mit Dublette (Stand vor W664: ESC schrieb monitor_quality zweimal) */
        if (!why[0] && u8_fopen_s(&fp, f, "w") == 0 && fp) {
            fputs("[render]\nmonitor_quality=1\nmonitor_glass=0\n[overlay]\nmonitor_quality=1\n  monitor_quality = 2\n", fp);
            fclose(fp);
            lcfg_defaults(&a);
            a.monitor_quality = LCFG_MONQ_CLEAR;
            lcfg_save_user(f, &a);
            nl = w664_key_lines(f, "monitor_quality", &last);
            lcfg_defaults(&b);
            lcfg_load_file(f, &b);
            if (nl != 1 || last != LCFG_MONQ_CLEAR || b.monitor_quality != LCFG_MONQ_CLEAR ||
                w664_key_lines(f, "monitor_glass", NULL) != 1) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W664 6: Dublette - %d Zeilen, letzte %d, gelesen %d", nl, last,
                            b.monitor_quality);
            }
        }
        if (!why[0]) { /* frisch geschriebene Datei: jeder Schluessel hoechstens einmal (Tabelle ohne Dubletten) */
            static const char *const probe[] = { "monitor_quality", "world_focus", "world_sharpen", "monitor_grain",
                                                 "aa_ss", "view_dist", "shading", "interp_fps" };
            u8_DeleteFile(f);
            lcfg_defaults(&a);
            lcfg_save_user(f, &a);
            for (i = 0; i < (int)(sizeof probe / sizeof probe[0]) && !why[0]; i++) {
                if ((nl = w664_key_lines(f, probe[i], NULL)) > 1) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W664 6: neue Datei hat %s %d-mal", probe[i], nl);
                }
            }
        }
        u8_DeleteFile(f);
    }
    /* 7: Preset-Wechsel */
    if (!why[0]) {
        static const struct { int g, p, want, named; } kp[] = {
            { LGAME_SB, LGP_ORIGINAL, LCFG_MONQ_CLEAR, 0 }, { LGAME_SB, LGP_ENHANCED, LCFG_MONQ_CLEAR, 0 },
            { LGAME_SB, LGP_REMASTERED, 1, 1 },
            { LGAME_LOC, LGP_ORIGINAL, LCFG_MONQ_CLEAR, 0 }, { LGAME_LOC, LGP_REMASTERED, LCFG_MONQ_CLEAR, 0 },
        };
        g_confirm_auto = 1; /* Rueckfrage "eigene Werte ersetzen?" mit Ja */
        for (i = 0; i < (int)(sizeof kp / sizeof kp[0]) && !why[0]; i++) {
            int named = 0, got = w664_preset_after(kp[i].g, kp[i].p, &named);
            if (got != kp[i].want || named != kp[i].named) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W664 7: %s Preset %d -> Stufe %d (erwartet %d), Statuszeile %s",
                            kp[i].g == LGAME_LOC ? "LoC" : "SB", kp[i].p, got, kp[i].want, named ? "nennt sie" : "still");
            }
        }
        g_confirm_auto = keep_conf;
    }
    for (g = 0; g < 2; g++) { /* Stand beider Spiele wiederherstellen */
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        ui_from_settings(&keep_s[g]);
    }
    loctab_set_game(keep_game);
    g_gfx_tab = keep_tab;
    show_page(keep_page);
    pump();
    if (!why[0]) {
        GT_OK("74u W646/W664 MONQ-CLEAR (Monitor image: SB und LoC je 5 Stufen + 5 Vorschaubilder, Klick waehlt die "
              "klare Bildroehre, Vorschau verschieden, 3 x 2 Raster, Datei 0..4, Dublette wird zu einer Zeile, neue Datei "
              "ohne Dubletten, Preset-Wechsel: nur SB Remastered setzt 1 und meldet es)");
    } else {
        GT_FAIL("74u W646/W664 MONQ-CLEAR", "%s", why);
    }
}
