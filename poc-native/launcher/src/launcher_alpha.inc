/* launcher_alpha.inc - W272 ALPHA-TEST: Seite "Test tools" (W301 BETA-VERSION,
 * vorher "Alpha Test"; Testwerkzeuge, nicht Teil des Originalspiels). Eingebunden in launcher_gui.c
 * an einer Stelle vor den Selbsttests (nutzt die statischen Helfer: mk,
 * card, label, do_start_ex, client_running, user_cfg_path, nav_next ...;
 * Vorwaertsdeklarationen oben in launcher_gui.c). Logik ohne Fenster:
 * launcher_alpha.c (VT-Liste, Pruefung, Testordner, Start-Kette).
 *  - Teststart: Mission + VT + Schwierigkeit direkt, frischer Testordner
 *    <Datenordner>\alpha_test\HDD(+_US), Start ueber do_start_ex mit
 *    Zusatz-Kette (nur dieser Start, user.cfg bleibt).
 *  - launcher_ui.cfg test_tools=0 blendet die Seite aus (W301; alte cfg mit
 *    alpha_tools=0 gelten weiter, ui_cfg_load_tools). Seitenname "tools",
 *    Alias "alpha" (--ui-shot/--page). */

#define ID_AL_MIS 1300
#define ID_AL_VT 1301
#define ID_AL_DIFF 1302
#define ID_AL_SKIP 1303
#define ID_AL_START 1304

#define AL_Y1 (CY0 + 78)           /* Karte Teststart (W279: Kopf 12 px flacher) */
#define AL_H1 226
#define AL_Y2 (AL_Y1 + AL_H1 + 12) /* Karte Problem reports */
#define AL_LW 96                   /* Beschriftung links */
#define AL_CW 230                  /* Auswahl */
#define AL_C2 (CX0 + 364)          /* rechte Spalte */
#define AL_W2 (CX0 + CW - 18 - AL_C2)
#define AL_W1 (AL_C2 - 12 - CX0)
/* W632: Karte Problem reports - SB unter dem Teststart, LoC (ohne Teststart) direkt unter dem Kopf */
static int al_dg_y(void)
{
    return g_game == LGAME_LOC ? AL_Y1 : AL_Y2;
}
static void dg_paint_alpha(int y, int h); /* launcher_diag.inc */
#define AL_SHOT_ROOT "D:\\Steelbound\\alpha_test" /* Bild: Beispielordner (kein Nutzerpfad) */

static la_vtlist_t g_al_vt;
static char g_al_vt_key[2200];
static int g_al_vt_valid;
static int g_al_model[LA_VT_MAX + 2]; /* Combo-Index -> Modell (-1 = Vorgabe) */
static int g_al_nmodel;


/* Einstellungen der Oberflaeche (auch ungespeicherte Spielwahl). */
static void alpha_ui_settings(launcher_settings_t *s)
{
    *s = g_s;
    if (g_hwnd && ui_find(ID_IMAGE)) {
        ui_to_settings(s);
    }
}

static void alpha_vt_fill(void)
{
    HWND c = ctl(ID_AL_VT);
    int keep = -1, i, m, sel = 0;
    if (!c) {
        return;
    }
    i = ComboBox_GetCurSel(c);
    if (i >= 0 && i < g_al_nmodel) {
        keep = g_al_model[i];
    }
    ComboBox_ResetContent(c);
    g_al_nmodel = 0;
    g_al_model[g_al_nmodel++] = -1;
    combo_add(c, LT("gui.alpha_vt_default"));
    for (m = 1; m <= LA_VT_MAX; m++) {
        char t[120];
        if (!g_al_vt.m[m].present) {
            continue;
        }
        if (g_al_vt.m[m].gen >= 0 && g_al_vt.m[m].gen <= 2) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.alpha_vt_entry"), m, la_vt_name(m),
                        g_al_vt.m[m].gen + 1);
        } else {
            _snprintf_s(t, sizeof t, _TRUNCATE, "%02d %s", m, la_vt_name(m));
        }
        if (m == keep) {
            sel = g_al_nmodel;
        }
        g_al_model[g_al_nmodel++] = m;
        combo_add(c, t);
    }
    ComboBox_SetCurSel(c, sel);
}

/* VT-Liste aus dem eingestellten Spiel (Cache je Abbild/Ordner). Bilder
 * (--ui-shot): feste Tabelle als Beispiel der Spieldaten (kein Nutzerpfad). */
static void alpha_vt_refresh(int force)
{
    launcher_settings_t s;
    char key[2200];
    alpha_ui_settings(&s);
    _snprintf_s(key, sizeof key, _TRUNCATE, "%d|%s|%s", g_o.shot == 2, s.game_image, s.media_root);
    if (!force && g_al_vt_valid && strcmp(key, g_al_vt_key) == 0) {
        return;
    }
    if (g_o.shot == 2) {
        la_vt_fallback(&g_al_vt);
        g_al_vt.src = LA_SRC_IMAGE;
    } else {
        la_vt_scan(&s, &g_al_vt);
    }
    strcpy_s(g_al_vt_key, sizeof g_al_vt_key, key);
    g_al_vt_valid = 1;
    alpha_vt_fill();
}

static void alpha_sel_from_ui(la_sel_t *sel)
{
    int i = ComboBox_GetCurSel(ctl(ID_AL_VT));
    sel->mission = ComboBox_GetCurSel(ctl(ID_AL_MIS));
    sel->vt = (i >= 0 && i < g_al_nmodel) ? g_al_model[i] : -1;
    sel->diff = ComboBox_GetCurSel(ctl(ID_AL_DIFF)) - 1;
    sel->skip_intro = ui_checked(ID_AL_SKIP);
    if (sel->mission < 0) {
        sel->mission = 0;
    }
    if (sel->diff < -1) {
        sel->diff = -1;
    }
}

/* Testordner + echte Spielstand-Ordner (EU und US) wie der Startweg. */
static void alpha_paths(char *root, char *eu, char *us, size_t cap, char *real_eu, char *real_us,
                        size_t rcap)
{
    launcher_settings_t s;
    char data[1100];
    alpha_ui_settings(&s);
    la_data_root(g_client_disp, data, sizeof data);
    la_test_dirs(data, root, eu, us, cap);
    app_hdd_base(g_client_disp, s.hdd_root, real_eu, rcap);
    lcfg_hdd_for_edition(real_eu, LCFG_ED_US, real_us, rcap);
}

/* Teststart (Knopf, --gui-start-dry --alpha-mission). sel = NULL: Wahl der
 * Seite. 0 = ok, 1 = Fehler, 3 = ungueltige Kombination (kein Start). */
static int alpha_start(int dry, const la_sel_t *sel_in)
{
    la_sel_t sel;
    la_check_t r;
    char msg[2000], root[1100], eu[1100], us[1100], reu[1100], rus[1100], extra[1600];
    const char *reals[2];
    const char *ek = NULL;
    int rc;
    if (sel_in) {
        sel = *sel_in;
    } else {
        alpha_sel_from_ui(&sel);
    }
    alpha_vt_refresh(sel_in != NULL);
    if (la_check(&sel, &g_al_vt, &r)) {
        la_check_text(&sel, &r, msg, sizeof msg);
        set_status_k(msg, 2);
        ui_msgbox(g_hwnd, msg, LT("gui.alpha_page"), MB_ICONWARNING | MB_OK);
        return 3;
    }
    if (!dry && client_running()) { /* wie beim Replay-Start */
        set_status_k(LT("gui.alpha_running"), 2);
        ui_msgbox(g_hwnd, LT("gui.alpha_running"), LT("gui.alpha_page"), MB_ICONWARNING | MB_OK);
        return 1;
    }
    alpha_paths(root, eu, us, sizeof root, reu, rus, sizeof reu);
    reals[0] = reu;
    reals[1] = rus;
    if (la_prepare(root, reals, 2, dry, &ek) != 0) {
        set_status_k(LT(ek), 2);
        ui_msgbox(g_hwnd, LT(ek), LT("gui.alpha_page"), MB_ICONERROR | MB_OK);
        return 1;
    }
    if (la_extra_args(&sel, eu, us, extra, sizeof extra) != 0) {
        set_status_k(LT("gui.alpha_err_path"), 2);
        ui_msgbox(g_hwnd, LT("gui.alpha_err_path"), LT("gui.alpha_page"), MB_ICONERROR | MB_OK);
        return 1;
    }
    rc = do_start_ex(dry, 0, extra); /* Bildschirmweg, Zusatz nur fuer diesen Start */
    if (rc == 0 && !dry) {
        char m[200];
        if (sel.mission == 0) {
            strcpy_s(m, sizeof m, LT("gui.alpha_mis_training"));
        } else {
            _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.alpha_mis_n"), sel.mission);
        }
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.alpha_started"), m);
        set_status_k(msg, 1);
    }
    return rc;
}


/* launcher_ui.cfg test_tools (Rueckfall alpha_tools): 0 = Seite + Navigation aus. */
static void alpha_tools_apply(void)
{
    uictl_t *n = ui_find(ID_NAV0 + P_ALPHA);
    if (n) {
        n->page = g_alpha_tools ? PG_ALL : PG_DIALOG;
        ShowWindow(n->h, ui_visible_on(n, g_page) ? SW_SHOWNA : SW_HIDE);
    }
    if (!g_alpha_tools && g_page == P_ALPHA) {
        show_page(P_ADV);
    }
}

void alpha_page_shown(void)
{
    alpha_vt_refresh(0);
    if (g_o.shot == 2 && strcmp(g_o.state, "alpha_demo") == 0) { /* Bild: Mission 05, VT 13 */
        int i;
        ComboBox_SetCurSel(ctl(ID_AL_MIS), 5);
        for (i = 0; i < g_al_nmodel; i++) {
            if (g_al_model[i] == 13) {
                ComboBox_SetCurSel(ctl(ID_AL_VT), i);
            }
        }
    }
}

void paint_alpha(void)
{
    char t[1400];
    int vt = -1, i = ComboBox_GetCurSel(ctl(ID_AL_VT));
    if (i >= 0 && i < g_al_nmodel) {
        vt = g_al_model[i];
    }
    /* Kopf: klar als Testwerkzeug gekennzeichnet */
    card(CX0, CY0, CW, 66, LT("gui.alpha_head"));
    L_fill(CX0 + CW - 18 - 64, CY0 + 14, 64, 20, C_ACCENT, 34, 3);
    L_text(F_TINY, "BETA", CX0 + CW - 18 - 64, /* W301: Beta statt Alpha */ CY0 + 14, 64, 20, C_ACCENT,
           DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    label1(F_SMALL, LT("gui.alpha_notice"), CX0 + 18, CY0 + 36, CW - 36, 20, C_WARN);

    if (g_game == LGAME_LOC) { /* W632: Teststart (Mission + VT) nur SB - in LoC steht Problem reports oben */
        dg_paint_alpha(al_dg_y(), CY0 + 496 - AL_Y2);
        return;
    }
    /* Teststart */
    card(CX0, AL_Y1, CW, AL_H1, LT("gui.alpha_start_card"));
    label1(F_TINY, LT("gui.alpha_start_txt"), CX0 + 18, AL_Y1 + 38, CW - 36, 16, C_DIM);
    label1(F_SMALL, LT("gui.alpha_mission"), CX0 + 18, AL_Y1 + 62, AL_LW - 6, 30, C_DIM);
    label1(F_SMALL, LT("gui.alpha_vt"), CX0 + 18, AL_Y1 + 100, AL_LW - 6, 30, C_DIM);
    label1(F_SMALL, LT("gui.alpha_diff"), CX0 + 18, AL_Y1 + 138, AL_LW - 6, 30, C_DIM);
    if (vt < 1) {
        label1(F_TINY, LT("gui.alpha_vt_def_info"), CX0 + 18, AL_Y1 + 172, AL_LW + AL_CW, 16, C_DIM);
    } else {
        if (g_al_vt.m[vt].gen >= 0 && g_al_vt.m[vt].gen <= 2) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.alpha_vt_gen"), g_al_vt.m[vt].gen + 1);
            label1(F_TINY, t, CX0 + 18, AL_Y1 + 172, AL_LW + AL_CW, 16, C_TEXT);
        }
        if (g_al_vt.m[vt].size && g_al_vt.m[vt].size < LA_VT_FULL_SIZE) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.alpha_vt_reduced"), g_al_vt.m[vt].size);
            label1(F_TINY, t, CX0 + 18, AL_Y1 + 188, AL_LW + AL_CW, 16, C_WARN);
        }
    }
    if (g_al_vt.src == LA_SRC_FALLBACK) {
        label1(F_TINY, LT("gui.alpha_vt_src_fallback"), CX0 + 18, AL_Y1 + 204, AL_LW + AL_CW, 16, C_WARN);
    } else {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.alpha_vt_src_game"), g_al_vt.n);
        label1(F_TINY, t, CX0 + 18, AL_Y1 + 204, AL_LW + AL_CW, 16, C_FAINT);
    }
    label1(F_TINY, LT("gui.alpha_skip_txt"), AL_C2, AL_Y1 + 90, AL_W2, 16, C_DIM);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.alpha_edition"),
                LT(g_edition == LCFG_ED_US ? "gui.ed_us" : "gui.ed_eu"));
    label1(F_TINY, t, AL_C2, AL_Y1 + 116, AL_W2, 16, C_DIM);
    label1(F_TINY, LT("gui.alpha_folder"), AL_C2, AL_Y1 + 136, AL_W2, 16, C_DIM);
    if (g_o.shot == 2) {
        strcpy_s(t, sizeof t, AL_SHOT_ROOT);
    } else {
        char data[1100];
        la_data_root(g_client_disp, data, sizeof data);
        la_test_dirs(data, t, NULL, NULL, sizeof t);
    }
    L_text(F_TINY, t, AL_C2, AL_Y1 + 152, AL_W2, 16, C_TEXT,
           DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_PATH_ELLIPSIS);

    dg_paint_alpha(al_dg_y(), CY0 + 496 - AL_Y2); /* W279 DIAG-CRASH: Karte "Problem reports" */
}

static void alpha_fill_static(void)
{
    HWND c = ctl(ID_AL_MIS);
    int i, sel;
    if (c) {
        sel = ComboBox_GetCurSel(c);
        ComboBox_ResetContent(c);
        combo_add(c, LT("gui.alpha_mis_training"));
        for (i = 1; i <= LA_MISSION_MAX; i++) {
            char t[64];
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.alpha_mis_n"), i);
            combo_add(c, t);
        }
        ComboBox_SetCurSel(c, sel >= 0 ? sel : 1);
    }
    c = ctl(ID_AL_DIFF);
    if (c) {
        sel = ComboBox_GetCurSel(c);
        ComboBox_ResetContent(c);
        combo_add(c, LT("gui.alpha_diff_default"));
        for (i = 0; i <= LA_DIFF_MAX; i++) {
            combo_add(c, la_diff_name(i));
        }
        ComboBox_SetCurSel(c, sel >= 0 ? sel : 0);
    }
}

void alpha_build_controls(HWND w)
{
    /* Reihenfolge = Tab-Reihenfolge: links Mission/VT/Schwierigkeit, rechts Schalter + Start (W618: A/B-Schalter der
     * Zwischenbild-Fixes entfernt - das Kamera-Modell hat keine Varianten mehr) */
    mk(w, K_COMBO, ID_AL_MIS, P_ALPHA, CX0 + 18 + AL_LW, AL_Y1 + 62, AL_CW, 30, "", 0);
    mk(w, K_COMBO, ID_AL_VT, P_ALPHA, CX0 + 18 + AL_LW, AL_Y1 + 100, AL_CW, 30, "", 0);
    mk(w, K_COMBO, ID_AL_DIFF, P_ALPHA, CX0 + 18 + AL_LW, AL_Y1 + 138, AL_CW, 30, "", 0);
    mk(w, K_TOGGLE, ID_AL_SKIP, P_ALPHA, AL_C2, AL_Y1 + 62, AL_W2, 28, LT("gui.alpha_skip"), 0);
    mk(w, K_ACCENT, ID_AL_START, P_ALPHA, AL_C2, AL_Y1 + 178, 170, 34, LT("gui.alpha_btn_start"), 0);
    alpha_fill_static();
    ui_set_checked(ID_AL_SKIP, 1);
    g_al_vt_valid = 0; /* VT-Liste beim Zeigen der Seite (Spiel steht dann fest) */
    g_al_nmodel = 0;
    alpha_vt_fill();
    alpha_tools_apply();
}

void alpha_relabel(void)
{
    ui_settext(ctl(ID_AL_SKIP), LT("gui.alpha_skip"));
    ui_settext(ctl(ID_AL_START), LT("gui.alpha_btn_start"));
    alpha_fill_static();
    alpha_vt_fill();
}

/* 1 = Element der Seite (behandelt). */
static int alpha_on_command(int id, int code)
{
    switch (id) {
    case ID_AL_VT:
        if (code == CBN_SELCHANGE) {
            redraw_all(); /* Cockpit-Generation / Hinweis */
        }
        return 1;
    case ID_AL_MIS:
    case ID_AL_DIFF:
        return 1;
    case ID_AL_SKIP:
        ui_set_checked(ID_AL_SKIP, !ui_checked(ID_AL_SKIP));
        return 1;
    case ID_AL_START:
        alpha_start(0, NULL);
        return 1;
    }
    return 0;
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_alpha_gui_test.inc"
#endif
