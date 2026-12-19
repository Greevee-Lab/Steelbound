/* launcher_alpha_gui_test.inc - GUI-Selbsttest Seite Alpha Test (alpha_gui_selftest).
 * W939 V9: mechanisch aus launcher_alpha.inc verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_alpha.inc). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* Selbsttest (a): Seite vorhanden + in der Navigation (bei alpha_tools=0
 * weg), Auswahllisten, Start-Kette der Seite, ungueltig/laufender Client
 * ohne Start, A/B-Schalter schreiben user.cfg, launcher_ui.cfg alpha_tools. */
void alpha_gui_selftest(const char *client_override, int *pass, int *fail)
{
    gui_opts_t o;
    char why[300] = "";
    int ok = 0;
    memset(&o, 0, sizeof o);
    o.shot = 5;
    g_o = o;
    if (gui_init(client_override) && gui_create(1)) {
        uictl_t *nav;
        char t[200] = "", tmp[1024] = "";
        la_sel_t s = { 5, 16, -1, 1 };
        int keep_busy = g_save_test_busy;
        build_controls();
        ok = 1;
        nav = ui_find(ID_NAV0 + P_ALPHA);
        if (nav) {
            ui_gettext(nav->h, t, sizeof t);
        }
        /* W397 LAUNCHER-STRUCT: kein Navigationseintrag mehr; Zugang ueber Zahnrad > Test tools */
        if (!nav || ui_visible_on(nav, P_PLAY) || strcmp(t, LT("gui.alpha_page")) != 0 ||
            !ui_visible_on(ui_find(ID_LSET_TOOLS), P_LSET)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Zugang (Zahnrad > Test tools)");
        }
        on_command(ID_LSET_TOOLS, BN_CLICKED);
        if (ok && (g_page != P_ALPHA || !ui_visible_on(ui_find(ID_AL_START), P_ALPHA) ||
                   ui_visible_on(ui_find(ID_AL_START), P_ADV) || !ui_visible_on(ui_find(ID_AL_MIS), P_ALPHA))) {
            ok = 0;
            strcpy_s(why, sizeof why, "Seite/Elemente");
        }
        if (ok && (nav_next(P_ADV, 1) != P_PLAY || nav_next(P_ALPHA, 1) != P_PLAY || /* W397: nicht im Zyklus */
                   nav_next(P_PLAY, -1) != P_ADV || gui_page_from_name("alpha") != P_ALPHA ||
                   gui_page_from_name("testtools") != P_ALPHA || /* W301: neuer Name + alter Alias; W573: testtools */
                   strcmp(gui_page_key(P_ALPHA), "testtools") != 0)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Navigation/Name");
        }
        if (ok && (ComboBox_GetCount(ctl(ID_AL_MIS)) != 24 || ComboBox_GetCount(ctl(ID_AL_DIFF)) != 7 ||
                   ComboBox_GetCount(ctl(ID_AL_VT)) != 1 + g_al_vt.n || g_al_vt.n < 1 ||
                   ComboBox_GetCurSel(ctl(ID_AL_MIS)) != 1 || !ui_checked(ID_AL_SKIP))) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Listen %d/%d/%d", ComboBox_GetCount(ctl(ID_AL_MIS)),
                        ComboBox_GetCount(ctl(ID_AL_DIFF)), ComboBox_GetCount(ctl(ID_AL_VT)));
        }
        /* Kette der Seite: Pfade wie der Startweg */
        if (ok) {
            char root[1100], eu[1100], us[1100], reu[1100], rus[1100], x[1600];
            alpha_paths(root, eu, us, sizeof root, reu, rus, sizeof reu);
            static const char pre[] = "mission_autostart=5;mission_vt=16;mission_difficulty=-1;"
                                      "mission_skip_intro=1;hdd_root=";
            if (la_extra_args(&s, eu, us, x, sizeof x) != 0 || strncmp(x, pre, sizeof pre - 1) != 0 ||
                !strstr(x, "\\alpha_test\\HDD;hdd_root_us=") || la_path_rel(root, reu) != 0) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Kette '%.120s'", x);
            }
        }
        /* ungueltig bzw. laufender Client: kein Start (Kette bleibt) */
        if (ok) {
            la_sel_t bad = { 5, 12, -1, 1 };
            int r1, r2;
            strcpy_s(g_start_args, sizeof g_start_args, "unveraendert");
            r1 = alpha_start(1, &bad);
            g_save_test_busy = 1;
            r2 = alpha_start(0, &s);
            g_save_test_busy = keep_busy;
            if (r1 != 3 || r2 != 1 || strcmp(g_start_args, "unveraendert") != 0 ||
                strcmp(g_status, LT("gui.alpha_running")) != 0) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "kein Start: rc %d/%d", r1, r2);
            }
            set_status_k("", 0);
        }
        /* alpha_tools=0: Seite + Navigation weg, Strg+Tab ueberspringt sie */
        if (ok) {
            g_alpha_tools = 0;
            alpha_tools_apply();
            show_page(P_ALPHA);
            if (ui_visible_on(nav, P_PLAY) || g_page == P_ALPHA || ui_visible_on(ui_find(ID_LSET_TOOLS), P_LSET) || nav_next(P_ADV, 1) != P_PLAY ||
                nav_next(P_PLAY, -1) != P_ADV) {
                ok = 0;
                strcpy_s(why, sizeof why, "alpha_tools=0");
            }
            g_alpha_tools = 1;
            alpha_tools_apply();
            if (ok && (!ui_visible_on(ui_find(ID_LSET_TOOLS), P_LSET) || ui_visible_on(nav, P_PLAY))) { /* W397 */
                ok = 0;
                strcpy_s(why, sizeof why, "alpha_tools=1 zurueck");
            }
        }
        /* launcher_ui.cfg: alpha_tools bleibt beim Speichern erhalten */
        if (ok) {
            char d[1100], p[1200];
            _snprintf_s(d, sizeof d, _TRUNCATE, "%sw272_ui_%lu", tmp, GetCurrentProcessId());
            lcfg_mkdir_p(d);
            g_alpha_tools = 0;
            ui_cfg_save_bg(d, 1);
            g_alpha_tools = 1;
            if (ui_cfg_load_tools(d) != 0 || ui_cfg_load_key(d, "test_tools", 1) != 0 || ui_cfg_load_bg(d) != 1) {
                ok = 0;
                strcpy_s(why, sizeof why, "launcher_ui.cfg test_tools");
            }
            ui_cfg_path(d, p, sizeof p);
            u8_DeleteFile(p);
            if (ok && ui_cfg_load_tools(d) != 1) {
                ok = 0;
                strcpy_s(why, sizeof why, "test_tools Standard");
            }
            /* W301: alte launcher_ui.cfg (nur alpha_tools) gilt weiter; test_tools gewinnt */
            if (ok) {
                FILE *f = NULL;
                if (u8_fopen_s(&f, p, "w") == 0 && f) {
                    fputs("bg_image=1\nalpha_tools=0\n", f);
                    fclose(f);
                }
                if (ui_cfg_load_tools(d) != 0) {
                    ok = 0;
                    strcpy_s(why, sizeof why, "alte cfg alpha_tools=0 nicht gelesen");
                }
                if (ok && u8_fopen_s(&f, p, "w") == 0 && f) {
                    fputs("alpha_tools=0\ntest_tools=1\n", f);
                    fclose(f);
                }
                if (ok && ui_cfg_load_tools(d) != 1) {
                    ok = 0;
                    strcpy_s(why, sizeof why, "test_tools gewinnt nicht");
                }
                u8_DeleteFile(p);
            }
            {
                wchar_t wd[1100];
                u8_to_w(d, wd, 1100);
                RemoveDirectoryW(wd);
            }
        }
        printf("     (W272 a: %d Elemente im Fenster, VT-Liste %d Modelle, Quelle %d)\n", g_ui_n, g_al_vt.n, g_al_vt.src);
        gui_teardown();
    } else {
        strcpy_s(why, sizeof why, "Fenster");
    }
    if (ok) {
        printf("PASS W272 test tools page (navigation after Advanced, name tools + alias alpha, lists, page start args, no start when invalid/running, A/B -> user.cfg, test_tools=0 hides, old alpha_tools read)\n");
        (*pass)++;
    } else {
        printf("FAIL W272 alpha page: %s\n", why);
        (*fail)++;
    }
}
