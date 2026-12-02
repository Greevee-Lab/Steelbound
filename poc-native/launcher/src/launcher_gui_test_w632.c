/* launcher_gui_test_w632.c - W632 LAUNCHER-POLISH: GUI-Selbsttest (Fall 74p). Laeuft im offenen Test-Fenster
 * (ausserhalb des Bildschirms, ohne Fokus), nur Fixtures (keine Spieldaten, keine Eingaben). Prueft:
 *  1 Bildformat (LoC) auf der Seite Display: Zeile in der Karte Breitbild, nur LoC/Teil Display, Lage je Spiel
 *  2 Display > Advanced: Unterpunkte nur auf Display, Feinabstimmung nur dort (nicht mehr auf Erweitert), Auswahl
 *    breit genug fuer "Monitor sync (recommended)" (EN/DE), Schalter "Erweitert" nur im Teil Display, SB-Erweitert
 *    mit Diagnose oben
 *  3 Profilnamen lesbar/lokalisiert (Auswahl, Zeile Steuerung, Export), interne ID bleibt; Gamepad-Karte ohne Rohwerte
 *  4 Test tools: Testpartner unter Tools (intern), Teststart in LoC aus, Cockpit-Statustexte ohne zweiten
 *    "not the original look"-Hinweis
 *  5 Launcher-Dialog (statt MessageBox): Knoepfe je Typ aus en/de.lang, Standard-/Esc-Knopf, Tasten, Lage, Zeichnung,
 *    Testbetrieb ohne Fenster mit automatischer Antwort */
#include "launcher_gui_int.h"

const char *alpha_w632_check(void); /* launcher_diag.inc */

static int w632_vis(int id, int page)
{
    return ui_visible_on(ui_find(id), page);
}

/* Text passt einzeilig in die Auswahl (Breite minus Pfeil und Rand) */
static int w632_combo_fits(int id, const char *u8)
{
    uictl_t *u = ui_find(id);
    HDC dc;
    SIZE sz = { 0, 0 };
    wchar_t *w;
    if (!u || !u->h) {
        return 0;
    }
    w = u8_wdup(u8);
    dc = GetDC(u->h);
    SelectObject(dc, (HFONT)SendMessageW(u->h, WM_GETFONT, 0, 0));
    if (w) {
        GetTextExtentPoint32W(dc, w, (int)wcslen(w), &sz);
        free(w);
    }
    ReleaseDC(u->h, dc);
    return sz.cx > 0 && sz.cx + SX(34) <= SX(u->w);
}

static void w632_part1(char *why, size_t cap)
{
    int g;
    for (g = 0; g < 2 && !why[0]; g++) {
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        disp_tab_open(0);
        pump();
        if (w632_vis(ID_LOC_WIDE, P_DISPLAY) != g || w632_vis(ID_LOC_WIDE, P_ADV)) {
            _snprintf_s(why, cap, _TRUNCATE, "W632 1 %s: Bildformat sichtbar %d auf Display", g ? "LoC" : "SB",
                        w632_vis(ID_LOC_WIDE, P_DISPLAY));
        }
        if (!why[0] && disp_layout_check()) {
            _snprintf_s(why, cap, _TRUNCATE, "W632 1 %s: %s", g ? "LoC" : "SB", disp_layout_check());
        }
        if (!why[0] && g) { /* Zeile Bildformat ueber "Widescreen sides", gleiche Spalte */
            uictl_t *w = ui_find(ID_LOC_WIDE), *e = ui_find(ID_EDGE);
            if (!w || !e || w->x != e->x || w->y + w->h_ > e->y - 40 || w->y != CY0 + 44)
                strcpy_s(why, cap, "W632 1: Bildformat nicht oben in der Karte Breitbild");
        }
    }
    if (!why[0]) { /* Text je Modus (Kurztext) passt in die Zeile unter der Auswahl (EN/DE) */
        static const char *const kK[] = { "gui.loc_pf_43", "gui.loc_pf_169", "gui.loc_pf_720" };
        int li, k;
        char keep[8];
        strcpy_s(keep, sizeof keep, sb_lang_code());
        for (li = 0; li < 2 && !why[0]; li++) {
            sb_lang_set(li ? "de" : "en");
            for (k = 0; k < 3 && !why[0]; k++) {
                if (!ui_text_fits(F_TINY, LT(kK[k]), COL2 + 18, CY0 + 80, COLW - 36, DISP_LOC_DY + 12, 0))
                    _snprintf_s(why, cap, _TRUNCATE, "W632 1 %s: %s zu lang", li ? "de" : "en", kK[k]);
            }
        }
        sb_lang_set(keep);
    }
}

static void w632_part2(char *why, size_t cap)
{
    static const int kFt[] = { ID_VSYNC, ID_FPS, ID_PACING };
    int g, k;
    for (g = 0; g < 2 && !why[0]; g++) {
        uictl_t *ad, *d1;
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        show_page(P_CTRL);
        pump();
        if (w632_vis(ID_NAVSUB_DISP0, P_CTRL) || IsWindowVisible(ctl(ID_NAVSUB_DISP0)))
            _snprintf_s(why, cap, _TRUNCATE, "W632 2 %s: Unterpunkte ausserhalb von Display", g ? "LoC" : "SB");
        on_command(ID_NAV0 + P_DISPLAY, BN_CLICKED); /* Elternpunkt = Teil Display */
        pump();
        if (!why[0] && (g_page != P_DISPLAY || g_disp_tab != 0 || !IsWindowVisible(ctl(ID_NAVSUB_DISP0 + 1)) ||
                        !IsWindowVisible(ctl(ID_RTSCALE)))) /* W635: Schalter Show advanced entfernt */
            _snprintf_s(why, cap, _TRUNCATE, "W632 2 %s: Elternpunkt Display", g ? "LoC" : "SB");
        for (k = 0; k < 3 && !why[0]; k++) {
            if (IsWindowVisible(ctl(kFt[k])) || w632_vis(kFt[k], P_ADV))
                _snprintf_s(why, cap, _TRUNCATE, "W632 2 %s: Feinabstimmung %d im Teil Display/auf Erweitert",
                            g ? "LoC" : "SB", kFt[k]);
        }
        on_command(ID_NAVSUB_DISP0 + 1, BN_CLICKED);
        pump();
        if (!why[0] && (g_page != P_DISPLAY || g_disp_tab != 1 || IsWindowVisible(ctl(ID_RTSCALE)) ||
                        IsWindowVisible(ctl(ID_EDGE)) ||
                        IsWindowVisible(ctl(ID_LOC_WIDE))))
            _snprintf_s(why, cap, _TRUNCATE, "W632 2 %s: Teil Advanced zeigt Display-Elemente", g ? "LoC" : "SB");
        for (k = 0; k < 3 && !why[0]; k++) {
            if (!IsWindowVisible(ctl(kFt[k])))
                _snprintf_s(why, cap, _TRUNCATE, "W632 2 %s: Feinabstimmung %d fehlt", g ? "LoC" : "SB", kFt[k]);
        }
        if (!why[0]) { /* Bildtakt-Texte passen (vorher "Monitor sync (recomme" abgeschnitten) */
            int li;
            char keep[8];
            strcpy_s(keep, sizeof keep, sb_lang_code());
            for (li = 0; li < 2 && !why[0]; li++) {
                sb_lang_set(li ? "de" : "en");
                if (!w632_combo_fits(ID_PACING, LT("gui.pacing_monitor")) || !w632_combo_fits(ID_PACING, LT("gui.pacing_vrr")) ||
                    !w632_combo_fits(ID_PACING, LT("gui.pacing_timer")) || !w632_combo_fits(ID_FPS, LT("gui.fps_off")))
                    _snprintf_s(why, cap, _TRUNCATE, "W632 2 %s: Bildtakt-Text abgeschnitten", li ? "de" : "en");
                if (!why[0] && !ui_text_fits(F_SMALL, LT("gui.adv_fpslimit"), CX0 + 18, 0, DISP_FT_LBL_W, 30, 1))
                    _snprintf_s(why, cap, _TRUNCATE, "W632 2 %s: Beschriftung zu lang", li ? "de" : "en");
            }
            sb_lang_set(keep);
        }
        /* Leiste: Unterpunkte unter Display, letzter Punkt im Fenster */
        ad = ui_find(ID_NAV0 + P_ADV);
        d1 = ui_find(ID_NAVSUB_DISP0 + 1);
        if (!why[0] && (!ad || !d1 || d1->y <= ui_find(ID_NAV0 + P_DISPLAY)->y || ad->y + ad->h_ > WIN_H - 6))
            _snprintf_s(why, cap, _TRUNCATE, "W632 2 %s: Leiste (Advanced bei %d)", g ? "LoC" : "SB", ad ? ad->y : -1);
        disp_tab_open(0);
    }
    if (!why[0]) { /* SB-Erweitert: Diagnose oben rechts, Spielablauf darunter */
        uictl_t *dg, *al;
        loctab_set_game(LGAME_SB);
        show_page(P_ADV);
        pump();
        dg = ui_find(ID_DIAG);
        al = ui_find(ID_CTRL_ALLY);
        if (!dg || !al || dg->y != CY0 + 9 || al->y != ADV_PLAY_Y + 40 || !IsWindowVisible(ctl(ID_DIAG)))
            strcpy_s(why, cap, "W632 2: SB-Erweitert Diagnose/Spielablauf nicht oben");
    }
}

static void w632_part3(char *why, size_t cap)
{
    char d[160], id[64], keep[8], t[16384];
    lctrl_pad_t p;
    strcpy_s(keep, sizeof keep, sb_lang_code());
    sb_lang_set("de");
    if (strcmp(ctrl_prof_disp("default_full", d, sizeof d), "Standard (Tastatur + Maus)") != 0)
        _snprintf_s(why, cap, _TRUNCATE, "W632 3: DE '%s'", d);
    sb_lang_set("en");
    if (!why[0] && strcmp(ctrl_prof_disp("default_full", d, sizeof d), "Standard (keyboard + mouse)") != 0)
        _snprintf_s(why, cap, _TRUNCATE, "W632 3: EN '%s'", d);
    if (!why[0] && (strcmp(ctrl_prof_disp("user_hotas", d, sizeof d), "hotas (own)") != 0 ||
                    strcmp(ctrl_prof_disp("weird_x", d, sizeof d), "weird_x") != 0 ||
                    strcmp(ctrl_prof_disp("", d, sizeof d), LT("gui.prof_n_default_full")) != 0 || /* W636: leer = Standard */
                    strcmp(ctrl_prof_disp("xbox_pad_default", d, sizeof d), LT("gui.prof_n_xbox_pad_default")) != 0))
        _snprintf_s(why, cap, _TRUNCATE, "W632 3: Namen eigene/unbekannt/eingebaut '%s'", d);
    if (!why[0]) { /* Auswahl: Anzeige lesbar, ID bleibt (auch nach Sprachwechsel) */
        int li;
        for (li = 0; li < 2 && !why[0]; li++) {
            sb_lang_set(li ? "de" : "en");
            ui_apply_language();
            refresh_ctrl_profiles(li ? NULL : "default_full");
            ui_gettext(ctl(ID_CTRL_PROF), d, sizeof d);
            ctrl_profile_from_ui(id, sizeof id);
            if (strcmp(id, "default_full") != 0 || strcmp(d, LT("gui.prof_n_default_full")) != 0 || strstr(d, "default_full"))
                _snprintf_s(why, cap, _TRUNCATE, "W632 3 %s: Auswahl '%s' ID '%s'", li ? "de" : "en", d, id);
        }
        sb_lang_set("en");
        ui_apply_language();
        refresh_ctrl_profiles(""); /* W636: kein eingebauter Eintrag mehr - leer waehlt das Standardprofil */
        ctrl_profile_from_ui(id, sizeof id);
        ui_gettext(ctl(ID_CTRL_PROF), d, sizeof d);
        if (!why[0] && (strcmp(id, "default_full") != 0 || ComboBox_FindStringExact(ctl(ID_CTRL_PROF), -1,
                                                                                   "Classic (built-in)") != CB_ERR))
            _snprintf_s(why, cap, _TRUNCATE, "W632 3: leer liefert ID '%s' (Auswahl '%s')", id, d);
    }
    if (!why[0]) { /* Export (Browser) nennt den lesbaren Namen, Escaping eigener Namen */
        keyshtml_build(LT("gui.keys_memo"), "user_hotas", NULL, NULL, LT("gui.mouse_abs"), 4, "", "", "", t, sizeof t);
        if (!strstr(t, "hotas (own)") || strstr(t, "user_hotas"))
            strcpy_s(why, cap, "W632 3: Export ohne lesbaren Namen");
        keyshtml_build(LT("gui.keys_memo"), "x&y", NULL, NULL, LT("gui.mouse_abs"), 4, "", "", "", t, sizeof t);
        if (!why[0] && !strstr(t, "x&amp;y"))
            strcpy_s(why, cap, "W632 3: Export ohne Escaping");
    }
    if (!why[0]) { /* Gamepad-Karte: keine Rohwerte, gedrueckte Tasten lesbar (synthetisches Muster) */
        memset(&p, 0, sizeof p);
        p.lx = 12000;
        p.ly = -3000;
        p.rt = 255;
        p.buttons = LCTRL_PB_A;
        lctrl_pad_format_keys(&p, t, sizeof t);
        if (strstr(t, "LX") || strstr(t, "LY") || strstr(t, "RX") || strstr(t, "+0.") || !strstr(t, LT("gui.pad_keys")))
            _snprintf_s(why, cap, _TRUNCATE, "W632 3: Gamepad-Zeile '%.80s'", t);
        memset(&p, 0, sizeof p);
        lctrl_pad_format_keys(&p, t, sizeof t);
        if (!why[0] && strcmp(t, LT("gui.pad_nokey")) != 0)
            _snprintf_s(why, cap, _TRUNCATE, "W632 3: Gamepad ohne Taste '%.80s'", t);
    }
    sb_lang_set(keep);
    ui_apply_language();
}

static void w632_part4(char *why, size_t cap)
{
    const char *a;
    loctab_set_game(LGAME_LOC);
#if defined(SB_HAVE_LOCTP) && SB_HAVE_LOCTP
    if (w632_vis(ID_LOCTP_OPEN, P_PLAY) || !w632_vis(ID_LOCTP_OPEN, P_TOOLS) || !w632_vis(ID_LOCTP_STOP, P_TOOLS))
        strcpy_s(why, cap, "W632 4: Testpartner nicht unter Tools");
    loctab_set_game(LGAME_SB);
    if (!why[0] && (w632_vis(ID_LOCTP_OPEN, P_TOOLS) || w632_vis(ID_LOCTP_OPEN, P_PLAY)))
        strcpy_s(why, cap, "W632 4: Testpartner im SB-Bereich");
#endif
    /* W635: Sprungknopf "Choose steelnet ..." entfernt (Lage-Pruefung der Community-Ausgabe entfaellt) */
    if (!why[0] && (a = alpha_w632_check()) != NULL)
        _snprintf_s(why, cap, _TRUNCATE, "W632 4: Test tools %s", a);
    if (!why[0]) {
        static const char *const kK[] = { "gui.chide_on", "gui.mview_on", "gui.mview2_on" };
        int k, li;
        char keep[8];
        strcpy_s(keep, sizeof keep, sb_lang_code());
        for (li = 0; li < 2 && !why[0]; li++) {
            sb_lang_set(li ? "de" : "en");
            for (k = 0; k < 3 && !why[0]; k++) {
                if (strstr(LT(kK[k]), "original look") || strstr(LT(kK[k]), "Original-Look"))
                    _snprintf_s(why, cap, _TRUNCATE, "W632 4 %s: %s doppelt zum Hinweisband", li ? "de" : "en", kK[k]);
            }
        }
        sb_lang_set(keep);
    }
}

static void w632_part5(char *why, size_t cap)
{
    sbdlg_t d;
    canvas_t c;
    char keep[8];
    int i, a0 = g_dlg_auto, n0 = g_dlg_count;
    strcpy_s(keep, sizeof keep, sb_lang_code());
    sb_lang_set("de");
    if (sbdlg_layout(&d, LT("gui.rule_r14"), LT("gui.gfx_preset_card"), MB_ICONQUESTION | MB_YESNO, 0) != 0 || d.n != 2 ||
        d.id[0] != IDYES || d.id[1] != IDNO || strcmp(d.lbl[0], "Ja") != 0 || strcmp(d.lbl[1], "Nein") != 0 ||
        d.def != 0 || d.focus != 0 || d.esc != IDNO || d.icon != 4)
        strcpy_s(why, cap, "W632 5: Ja/Nein (DE) falsch aufgebaut");
    /* Tasten: J = Ja, N = Nein, Esc = Nein, Tab -> Nein, Enter = Knopf mit Fokus */
    if (!why[0] && (sbdlg_key(&d, 'J', 0) != IDYES || sbdlg_key(&d, 'N', 0) != IDNO || sbdlg_key(&d, VK_ESCAPE, 0) != IDNO ||
                    sbdlg_key(&d, VK_RETURN, 0) != IDYES || sbdlg_key(&d, VK_TAB, 0) != 0 || d.focus != 1 ||
                    sbdlg_key(&d, VK_RETURN, 0) != IDNO || sbdlg_key(&d, VK_TAB, 1) != 0 || d.focus != 0 ||
                    sbdlg_key(&d, 'Q', 0) != 0))
        strcpy_s(why, cap, "W632 5: Tasten (DE)");
    /* Lage: Knoepfe im Dialog, rechtsbuendig, ohne Ueberlappung, Text darueber */
    if (!why[0]) {
        for (i = 0; i < d.n; i++) {
            if (d.bx[i] < 0 || d.bx[i] + d.bw[i] > d.w || d.by + SX(32) > d.h || d.ty + d.th > d.by ||
                (i && d.bx[i] < d.bx[i - 1] + d.bw[i - 1]) || sbdlg_hit(&d, d.bx[i] + 4, d.by + 4) != i)
                _snprintf_s(why, cap, _TRUNCATE, "W632 5: Knopf %d liegt falsch", i);
        }
        if (!why[0] && (sbdlg_hit(&d, 2, 2) != -1 || d.bx[d.n - 1] + d.bw[d.n - 1] != d.w - SX(24)))
            strcpy_s(why, cap, "W632 5: Trefferflaeche/Rand");
    }
    sb_lang_set("en");
    if (!why[0] && (sbdlg_layout(&d, "x", "t", MB_ICONERROR | MB_OK, 0) != 0 || d.n != 1 || d.id[0] != IDOK ||
                    d.esc != IDOK || strcmp(d.lbl[0], "OK") != 0 || d.icon != 3 || sbdlg_key(&d, VK_ESCAPE, 0) != IDOK))
        strcpy_s(why, cap, "W632 5: OK-Dialog");
    if (!why[0] && (sbdlg_layout(&d, "x", "t", MB_ICONWARNING | MB_YESNOCANCEL | MB_DEFBUTTON2, 0) != 0 || d.n != 3 ||
                    d.id[2] != IDCANCEL || d.esc != IDCANCEL || d.def != 1 || d.focus != 1 || strcmp(d.lbl[2], "Cancel") != 0 ||
                    sbdlg_key(&d, VK_RETURN, 0) != IDNO || sbdlg_key(&d, 'Y', 0) != IDYES))
        strcpy_s(why, cap, "W632 5: Ja/Nein/Abbrechen (MB_DEFBUTTON2)");
    if (!why[0]) { /* sehr langer Text: Hoehe begrenzt, gekuerzt */
        static char lng[6000];
        for (i = 0; i < 5900; i++) lng[i] = (char)(i % 61 == 60 ? ' ' : 'a' + i % 26);
        lng[5900] = '\0';
        if (sbdlg_layout(&d, lng, "t", MB_OKCANCEL, SX(300)) != 0 || d.h != SX(300) || !d.clipped || d.w > SX(560) ||
            d.ty + d.th > d.by)
            strcpy_s(why, cap, "W632 5: langer Text nicht begrenzt");
    }
    if (!why[0]) { /* Zeichnung: dunkle Karte, Standardknopf in Akzentfarbe */
        sbdlg_layout(&d, LT("gui.rule_r14"), LT("gui.gfx_preset_card"), MB_ICONQUESTION | MB_YESNO, 0);
        memset(&c, 0, sizeof c);
        if (!cv_make(&c, d.w, d.h)) {
            strcpy_s(why, cap, "W632 5: Leinwand");
        } else {
            uint32_t bg, bt;
            cv_fill(&c, 0, 0, d.w, d.h, RGB(255, 0, 255), 255, 0);
            sbdlg_paint(&c, &d, 0, 0);
            GdiFlush();
            bg = c.px[(size_t)(d.h / 2) * c.w + SX(12)];
            bt = c.px[(size_t)(d.by + SX(6)) * c.w + d.bx[0] + SX(6)];
            if (((bg >> 16) & 255) > 60 || (bg & 255) > 60 || ((bt >> 16) & 255) < 180 || ((bt >> 8) & 255) < 110 ||
                (bt & 255) > 90)
                _snprintf_s(why, cap, _TRUNCATE, "W632 5: Farben Hintergrund %06X Knopf %06X", bg, bt);
            cv_free(&c);
        }
    }
    /* Testbetrieb: kein Fenster, automatische Antwort, gezaehlt */
    if (!why[0]) {
        int r1, r2, r3;
        g_dlg_auto = IDYES;
        r1 = ui_msgbox(g_hwnd, "w632 test", "W632", MB_YESNO | MB_ICONQUESTION);
        g_dlg_auto = 0;
        r2 = ui_msgbox(g_hwnd, "w632 test", "W632", MB_YESNO | MB_ICONQUESTION);
        r3 = ui_msgbox(g_hwnd, "w632 test", "W632", MB_OK);
        if (r1 != IDYES || r2 != IDNO || r3 != IDOK || g_dlg_count != n0 + 3 || strcmp(g_dlg_last_title, "W632") != 0 ||
            FindWindowW(L"SbDialog", NULL) != NULL || sbdlg_modal(g_hwnd, "x", "t", MB_OK) != -1)
            _snprintf_s(why, cap, _TRUNCATE, "W632 5: Testbetrieb %d/%d/%d Zaehler %d", r1, r2, r3, g_dlg_count - n0);
    }
    g_dlg_auto = a0;
    sb_lang_set(keep);
}

__declspec(noinline) void w632_gui_selftest(int *pass, int *fail)
{
    char why[400] = "";
    int keep_game = g_game, keep_page = g_page, shot0 = g_o.shot;
    char keep_prof[64];
    ctrl_profile_from_ui(keep_prof, sizeof keep_prof);
    w632_part1(why, sizeof why);
    if (!why[0]) w632_part2(why, sizeof why);
    if (!why[0]) w632_part3(why, sizeof why);
    if (!why[0]) w632_part4(why, sizeof why);
    if (!why[0]) w632_part5(why, sizeof why);
    g_o.shot = shot0;
    refresh_ctrl_profiles(keep_prof);
    disp_tab_open(0);
    loctab_set_game(keep_game);
    show_page(keep_page);
    if (!why[0]) {
        GT_OK("74p W632 LAUNCHER-POLISH (Bildformat auf Display, Display > Advanced ohne Abschneiden, lesbare Profilnamen "
              "EN/DE, Gamepad ohne Rohwerte, Testpartner unter Tools, Teststart nicht in LoC, Launcher-Dialog statt "
              "MessageBox: Knoepfe/Tasten/Lage/Zeichnung/Testbetrieb)");
    } else {
        GT_FAIL("74p W632 LAUNCHER-POLISH", "%s", why);
    }
}
