/* launcher_diag_gui_test.inc - GUI-Selbsttests Absturz-Karte (dg_*_gui_selftest).
 * W939 V9: mechanisch aus launcher_diag.inc verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_diag.inc). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* W713 Selbsttest (Oberflaeche): Startbericht (info.txt "start_step") -> Karte mit Schritt im Titel, Knoepfe "Send
 * anonymous report" + "Diagnostic package"; gewoehnlicher Absturzbericht ohne diese Knoepfe; Wine-Hinweis nur unter Wine;
 * Knopftext folgt der Zustimmung. */
void dg_start_gui_selftest(const char *client_override, int *pass, int *fail)
{
    gui_opts_t o;
    char why[300] = "", tmp[1024], cd[1200], sub[1300], p[1300];
    int ok = 0, keep = g_nrq_cfg;
    memset(&o, 0, sizeof o);
    o.shot = 5;
    g_o = o;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(cd, sizeof cd, _TRUNCATE, "%sw713_gui_%lu\\crash", tmp, GetCurrentProcessId());
    if (gui_init(client_override) && gui_create(1)) {
        FILE *f = NULL;
        char lbl[200];
        build_controls();
        lcfg_mkdir_p(cd);
        _snprintf_s(sub, sizeof sub, _TRUNCATE, "%s\\20261203-211503-crash", cd);
        lcfg_mkdir_p(sub);
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\status.txt", sub);
        if (u8_fopen_s(&f, p, "wb") == 0 && f) { fputs("fatal", f); fclose(f); }
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\info.txt", sub);
        if (u8_fopen_s(&f, p, "wb") == 0 && f) {
            fputs("Steelbound start report (W713)\r\nstatus: fatal\r\nreason: start_fail: the start stopped at d3d11 - no "
                  "Direct3D 11 device\r\nstart_step: d3d11\r\n", f);
            fclose(f);
        }
        ld_test_dirs(cd, NULL, NULL);
        g_dg_test = 1;
        g_nrq_cfg = 0;
        dg_init();
        dg_relabel();
        ui_refresh_visibility();
        show_page(P_PLAY);
        ui_gettext(ctl(ID_DG_SEND), lbl, sizeof lbl);
        ok = g_dg_show && strcmp(g_dg_step, "d3d11") == 0 && ui_visible_on(ui_find(ID_DG_SEND), P_PLAY) &&
             ui_visible_on(ui_find(ID_DG_PKG2), P_PLAY) && strcmp(lbl, LT("gui.dg_send")) == 0 &&
             strstr(g_dg_sum, "start_fail") != NULL && strcmp(dg_step_disp("d3d11"), LT("gui.dg_step_d3d11")) == 0;
        if (!ok) { _snprintf_s(why, sizeof why, _TRUNCATE, "Startkarte: show=%d step='%s' label='%s'", g_dg_show, g_dg_step, lbl); }
        if (ok) { /* mit Zustimmung: Knopf zeigt "vorgemerkt" */
            g_nrq_cfg = 1;
            dg_relabel();
            ui_gettext(ctl(ID_DG_SEND), lbl, sizeof lbl);
            if (strcmp(lbl, LT("gui.dg_send_queued")) != 0) { ok = 0; strcpy_s(why, sizeof why, "Knopftext mit Zustimmung"); }
        }
        if (ok && !lst_under_wine() && strcmp(g_status, LT("gui.dg_wine_hint")) == 0) {
            ok = 0;
            strcpy_s(why, sizeof why, "Wine-Hinweis auf Windows");
        }
        if (ok) { /* W720: gewoehnlicher Absturzbericht (ohne start_step) hat dieselben Knoepfe */
            g_dg_step[0] = '\0';
            ui_refresh_visibility();
            if (!ui_visible_on(ui_find(ID_DG_SEND), P_PLAY) || !ui_visible_on(ui_find(ID_DG_PKG2), P_PLAY) ||
                !ui_visible_on(ui_find(ID_DG_GH), P_PLAY)) {
                ok = 0;
                strcpy_s(why, sizeof why, "Knoepfe auf einem Absturzbericht (W720: wie Startbericht)");
            }
        }
        g_dg_test = 0;
        g_nrq_cfg = keep;
        ld_test_dirs(NULL, NULL, NULL);
        {
            wchar_t w[1300];
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\status.txt", sub);
            u8_DeleteFile(p);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\info.txt", sub);
            u8_DeleteFile(p);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\last_seen.txt", cd);
            u8_DeleteFile(p);
            u8_to_w(sub, w, 1300);
            RemoveDirectoryW(w);
            u8_to_w(cd, w, 1300);
            RemoveDirectoryW(w);
            *wcsrchr(w, L'\\') = 0;
            RemoveDirectoryW(w);
        }
        gui_teardown();
    } else {
        strcpy_s(why, sizeof why, "Fenster");
    }
    if (ok) {
        printf("PASS W713 start report card (step in the title, Send anonymous report + Diagnostic package - W720: on every "
               "report -, label follows consent, no Wine hint on Windows)\n");
        (*pass)++;
    } else {
        printf("FAIL W713 start report card: %s\n", why);
        (*fail)++;
    }
}

/* W720 Selbsttest: Ordner rekursiv loeschen (nur unter dem eigenen Temp-Wurzelordner w720_gui_<pid>) */
static void dg_t_rmtree(const wchar_t *dir)
{
    wchar_t pat[1300], sub[1300];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    if (!wcsstr(dir, L"w720_gui_")) return;
    _snwprintf_s(pat, 1300, _TRUNCATE, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            _snwprintf_s(sub, 1300, _TRUNCATE, L"%s\\%s", dir, fd.cFileName);
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                dg_t_rmtree(sub);
            } else {
                DeleteFileW(sub);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}

/* W720: eigener Bericht des Clients (Ordner + status.txt) im Test-Absturzordner; Name mit aktueller Zeit + Endung */
static void dg_t_client_report(const char *cd, const char *suffix, const char *status, char *name, size_t cap)
{
    SYSTEMTIME lt;
    char p[1300];
    FILE *f = NULL;
    GetLocalTime(&lt);
    _snprintf_s(name, cap, _TRUNCATE, "%04u%02u%02u-%02u%02u%02u-%s", lt.wYear, lt.wMonth, lt.wDay, lt.wHour, lt.wMinute,
                lt.wSecond, suffix);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s", cd, name);
    lcfg_mkdir_p(p);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s\\status.txt", cd, name);
    if (u8_fopen_s(&f, p, "wb") == 0 && f) { fputs(status, f); fclose(f); }
}

/* W720: alle Knoepfe der Absturz-Karte auf Spielen sichtbar (on = 1) bzw. keiner (on = 0) */
static int dg_t_card_btns(int on)
{
    static const int k[] = { ID_DG_OPEN, ID_DG_GH, ID_DG_DISMISS, ID_DG_SEND, ID_DG_PKG2 };
    int i;
    for (i = 0; i < (int)(sizeof k / sizeof k[0]); i++) {
        if ((ui_visible_on(ui_find(k[i]), P_PLAY) != 0) != (on != 0)) return 0;
    }
    return 1;
}

/* W720 LOC-CRASHCARD Selbsttest (beide Tabs, Test-Ordner, nichts Echtes): Spielende ueber denselben Weg wie das echte
 * Ende (xw_finish ohne Start-Beobachtung) - a) normales Ende: keine Karte, Status "Game closed" statt "Client started";
 * b) Absturz nach dem Menue (Exit 0xC0000005, kein Client-Bericht): Launcher-Bericht, Karte mit Send anonymously /
 * Diagnostics / GitHub / Ordner / Dismiss sofort sichtbar, Status "ended unexpectedly", Multiplayer-Knopf (LoC) weicht,
 * Datensatz fuer "Send" vorgemerkt; c) Haenger mitten im Match mit eigenem Client-Bericht (-hang, dann beendet):
 * Karte "stopped responding"; d) vom Launcher erkannter Haenger (Fenster reagiert nicht, beendet): Bericht + Karte;
 * e) Client-Bericht bei geordnetem Exitcode: Karte; f) Rueckfall beim naechsten Launcher-Start: Karte im Tab. */
void dg_w720_gui_selftest(const char *client_override, int *pass, int *fail)
{
    gui_opts_t o;
    char why[300] = "", tmp[1024], root[1100];
    int ok = 0, keep = g_nrq_cfg, g;
    memset(&o, 0, sizeof o);
    o.shot = 5;
    g_o = o;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(root, sizeof root, _TRUNCATE, "%sw720_gui_%lu", tmp, GetCurrentProcessId());
    if (gui_init(client_override) && gui_create(1)) {
        build_controls();
        g_dg_test = 1;
        g_nrq_cfg = 0;
        ok = 1;
        for (g = 0; g < 2 && ok; g++) {
            static const char *const kCase[] = { "a", "b", "c", "d", "e", "f" };
            int c;
            loctab_set_game(g ? LGAME_LOC : LGAME_SB);
            show_page(P_PLAY);
            for (c = 0; c < 6 && ok; c++) {
                char cd[1200], lg[1200], dt[1200], nm[64] = "", since[64] = "", lbl[200];
                ld_exit_t x;
                int r = 0;
                _snprintf_s(cd, sizeof cd, _TRUNCATE, "%s\\%s%s\\crash", root, g ? "loc" : "sb", kCase[c]);
                _snprintf_s(lg, sizeof lg, _TRUNCATE, "%s\\%s%s\\logs", root, g ? "loc" : "sb", kCase[c]);
                _snprintf_s(dt, sizeof dt, _TRUNCATE, "%s\\%s%s", root, g ? "loc" : "sb", kCase[c]);
                lcfg_mkdir_p(cd);
                lcfg_mkdir_p(lg);
                ld_test_dirs(cd, lg, dt);
                g_dg_show = 0;
                g_dg_step[0] = '\0';
                ui_refresh_visibility();
                set_status_k("Client started (PID 4242).", 1);
                memset(&x, 0, sizeof x);
                x.game = g;
                x.run_s = 600;
                x.win_seen = 1;
                if (c == 5) { /* f) Launcher war zu: Bericht liegt beim Start (lst_fallback/W644) -> dg_init */
                    dg_t_client_report(cd, "crash", "fatal", nm, sizeof nm);
                    dg_init();
                    dg_relabel();
                    ui_refresh_visibility();
                    if (!g_dg_show || !dg_t_card_btns(1) || (g && ui_visible_on(ui_find(ID_LOC_MP_ACC), P_PLAY))) {
                        ok = 0;
                        _snprintf_s(why, sizeof why, _TRUNCATE, "%s f) Rueckfall beim Start: show=%d", g ? "LoC" : "SB",
                                    g_dg_show);
                    }
                    continue;
                }
                if (c == 2 || c == 4) { /* c/e) Client hat in der Sitzung selbst berichtet */
                    dg_t_client_report(cd, c == 2 ? "hang" : "crash", c == 2 ? "hang" : "fatal", nm, sizeof nm);
                }
                if (c == 1) { /* Datensatz-Vormerkung zuruecksetzen (mit Zustimmung geleert, ohne Schreiben im Test) */
                    g_nrq_cfg = 1;
                    xw_ct_pending_flush();
                    g_nrq_cfg = 0;
                }
                x.code = c == 1 ? 0xC0000005ul : (c == 2 || c == 3) ? 1ul : 0ul;
                if (c == 3) { x.hung_s = 30; x.hung_end = 1; }
                r = xw_finish(g, x.code, &x, since, 0);
                ui_gettext(ctl(ID_DG_SEND), lbl, sizeof lbl);
                switch (c) {
                case 0:
                    if (r != 0 || g_dg_show || dg_t_card_btns(1) || strcmp(g_status, LT("gui.st_game_closed")) != 0 ||
                        (g && (ui_visible_on(ui_find(ID_LOC_MP_ACC), P_PLAY) != 0) != (mp_card_acc_btn() && !g_upd_ask))) {
                        ok = 0;
                    }
                    break;
                case 1:
                    if (r != 4 || !g_dg_show || !dg_t_card_btns(1) || g_dg_ent.kind != SB_CRASH_KIND_CRASH ||
                        strcmp(g_status, LT("gui.st_game_crash")) != 0 || strcmp(lbl, LT("gui.dg_send")) != 0 ||
                        !xw_ct_pending() || (g && ui_visible_on(ui_find(ID_LOC_MP_ACC), P_PLAY)) ||
                        strstr(g_dg_sum, "0xC0000005") == NULL) {
                        ok = 0;
                    }
                    if (ok) { /* Dismiss blendet aus, Multiplayer-Karte (LoC) kommt zurueck */
                        on_command(ID_DG_DISMISS, BN_CLICKED);
                        if (g_dg_show || dg_t_card_btns(0) == 0 ||
                            (g && (ui_visible_on(ui_find(ID_LOC_MP_ACC), P_PLAY) != 0) != (mp_card_acc_btn() && !g_upd_ask))) {
                            ok = 0;
                        }
                    }
                    break;
                case 2:
                    if (r != 2 || !g_dg_show || !dg_t_card_btns(1) || g_dg_ent.kind != SB_CRASH_KIND_HANG ||
                        strcmp(g_dg_ent.name, nm) != 0 || strcmp(g_status, LT("gui.st_game_crash")) != 0) {
                        ok = 0;
                    }
                    break;
                case 3:
                    if (r != 4 || !g_dg_show || !dg_t_card_btns(1) || strcmp(g_status, LT("gui.st_game_crash")) != 0) {
                        ok = 0;
                    }
                    if (ok) { /* Bericht nennt "reagiert nicht" (Fensterzustand) */
                        static char b[16384];
                        char ip[1300];
                        size_t n = 0;
                        FILE *f = NULL;
                        _snprintf_s(ip, sizeof ip, _TRUNCATE, "%s\\%s\\info.txt", cd, g_dg_ent.name);
                        if (u8_fopen_s(&f, ip, "rb") == 0 && f) {
                            n = fread(b, 1, sizeof b - 1, f);
                            fclose(f);
                        }
                        b[n] = '\0';
                        if (!strstr(b, "NOT RESPONDING")) ok = 0;
                    }
                    break;
                case 4:
                    if (r != 3 || !g_dg_show || !dg_t_card_btns(1) || strcmp(g_dg_ent.name, nm) != 0 ||
                        strcmp(g_status, LT("gui.st_game_crash")) != 0) {
                        ok = 0;
                    }
                    break;
                }
                if (!ok) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "%s %s): r=%d show=%d kind=%d status='%.80s' send='%s' pend=%d",
                                g ? "LoC" : "SB", kCase[c], r, g_dg_show, g_dg_ent.kind, g_status, lbl, xw_ct_pending());
                }
            }
        }
        g_dg_show = 0;
        g_dg_step[0] = '\0';
        g_dg_test = 0;
        g_nrq_cfg = keep;
        ld_test_dirs(NULL, NULL, NULL);
        loctab_set_game(LGAME_SB);
        {
            wchar_t w[1100];
            u8_to_w(root, w, 1100);
            dg_t_rmtree(w);
        }
        gui_teardown();
    } else {
        strcpy_s(why, sizeof why, "Fenster");
    }
    if (ok) {
        printf("PASS W720 crash card in both tabs (SB + LoC: normal end -> no card + 'Game closed'; crash after the menu, "
               "hang with client report, hang seen by the launcher, client report with orderly exit -> card with Send "
               "anonymously / Diagnostics / GitHub at once, status 'ended unexpectedly', Multiplayer button yields; "
               "fallback on the next launcher start)\n");
        (*pass)++;
    } else {
        printf("FAIL W720 crash card in both tabs: %s\n", why);
        (*fail)++;
    }
}

/* Selbsttest (Oberflaeche): Karte erscheint einmal, Knoepfe nur mit Karte,
 * Update-Knoepfe weichen, Verwerfen blendet aus, Alpha-Karte vorhanden. */
void dg_gui_selftest(const char *client_override, int *pass, int *fail)
{
    gui_opts_t o;
    char why[300] = "", tmp[1024], cd[1200];
    int ok = 0;
    memset(&o, 0, sizeof o);
    o.shot = 5;
    g_o = o;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(cd, sizeof cd, _TRUNCATE, "%sw279_gui_%lu\\crash", tmp, GetCurrentProcessId());
    if (gui_init(client_override) && gui_create(1)) {
        char sub[1300], sp[1300];
        FILE *f = NULL;
        build_controls();
        lcfg_mkdir_p(cd);
        _snprintf_s(sub, sizeof sub, _TRUNCATE, "%s\\20261115-071503-crash", cd);
        lcfg_mkdir_p(sub);
        _snprintf_s(sp, sizeof sp, _TRUNCATE, "%s\\status.txt", sub);
        if (u8_fopen_s(&f, sp, "wb") == 0 && f) {
            fputs("fatal", f);
            fclose(f);
        }
        ld_test_dirs(cd, NULL, NULL);
        g_dg_test = 1;
        ok = 1;
        dg_init(); /* 1. Start nach dem Absturz */
        ui_refresh_visibility();
        show_page(P_PLAY);
        if (!g_dg_show || !ui_visible_on(ui_find(ID_DG_GH), P_PLAY) || !ui_visible_on(ui_find(ID_DG_DISMISS), P_PLAY) ||
            ui_visible_on(ui_find(ID_DG_GH), P_ADV)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Karte/Knoepfe nach dem Absturz");
        }
        if (ok) {
            const int res0 = g_upd_res.result; /* W896 R1: Update-Hinweis (ID_UPD_OPEN) weicht der Absturz-Karte */
            g_upd_res.result = LUPD_R_NEWER;
            if (ui_visible_on(ui_find(ID_UPD_OPEN), P_PLAY)) {
                ok = 0;
                strcpy_s(why, sizeof why, "Update-Knoepfe trotz Absturz-Karte");
            }
            g_upd_res.result = res0;
        }
        if (ok) {
            on_command(ID_DG_DISMISS, BN_CLICKED);
            if (g_dg_show || ui_visible_on(ui_find(ID_DG_GH), P_PLAY)) {
                ok = 0;
                strcpy_s(why, sizeof why, "Verwerfen");
            }
        }
        if (ok) {
            dg_init(); /* 2. Start: derselbe Bericht nicht noch einmal */
            if (g_dg_show) {
                ok = 0;
                strcpy_s(why, sizeof why, "Hinweis beim zweiten Start erneut");
            }
        }
        if (ok && (!ui_visible_on(ui_find(ID_DG_PKG), P_ALPHA) || !ui_visible_on(ui_find(ID_DG_REPORTS), P_ALPHA) ||
                   ui_visible_on(ui_find(ID_DG_PKG), P_PLAY))) {
            ok = 0;
            strcpy_s(why, sizeof why, "Alpha-Karte Problem reports");
        }
        g_dg_test = 0;
        ld_test_dirs(NULL, NULL, NULL);
        u8_DeleteFile(sp);
        _snprintf_s(sp, sizeof sp, _TRUNCATE, "%s\\last_seen.txt", cd);
        u8_DeleteFile(sp);
        {
            wchar_t w[1300];
            u8_to_w(sub, w, 1300);
            RemoveDirectoryW(w);
            u8_to_w(cd, w, 1300);
            RemoveDirectoryW(w);
            *wcsrchr(w, L'\\') = 0;
            RemoveDirectoryW(w);
        }
        gui_teardown();
    } else {
        strcpy_s(why, sizeof why, "Fenster");
    }
    if (ok) {
        printf("PASS W279 crash card (shown once after a crash, update card yields, Dismiss hides, Problem reports on "
               "Alpha Test)\n");
        (*pass)++;
    } else {
        printf("FAIL W279 crash card: %s\n", why);
        (*fail)++;
    }
}
