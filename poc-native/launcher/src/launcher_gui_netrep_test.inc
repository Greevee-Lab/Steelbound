/* launcher_gui_netrep_test.inc - GUI-Selbsttests Netzberichte (sc_gate_gui_selftest, w866_gui_selftest).
 * W939 V9: mechanisch aus launcher_gui_netrep.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_gui_netrep.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* W857 Selbsttest (Oberflaeche, Test-Modus ohne Fenster): Probe auf Windows ohne Dialog; simulierte Wine-Zustaende
 * (7.0 kein SM4, 8.0 zu alt, fehlende DLL) -> Dialog mit Version/Code/Mindestversion/winetricks, Nein = kein Start +
 * Statuszeile, Ja = Start und in diesem Lauf keine zweite Frage; ok -> kein Dialog. */
void sc_gate_gui_selftest(const char *client_override, int *pass, int *fail)
{
    gui_opts_t o;
    char why[300] = "", t[1600];
    int n0, keep_auto = g_dlg_auto;
    unsigned hr = 1;
    memset(&o, 0, sizeof o);
    o.shot = 5;
    g_o = o;
    if (!gui_init(client_override) || !gui_create(1)) {
        strcpy_s(why, sizeof why, "Fenster");
    } else {
        build_controls();
        g_sc_ok = 0;
        lst_shader_sim(-1, 0, NULL);
        n0 = g_dlg_count;
        if (lst_under_wine() || lst_shader_check(&hr, t, sizeof t) != SB_CS_OK || hr != 0 || xw_shader_gate() != 1 ||
            g_dlg_count != n0 || xw_shader_text(t, sizeof t, 1) != 0) {
            strcpy_s(why, sizeof why, "Windows: Probe nicht ok bzw. Dialog");
        }
        if (!why[0]) { /* Wine 7.0: kein SM4 (E_NOTIMPL), Nein */
            lst_shader_sim(SB_CS_FAILED, 0x80004001u, "7.0");
            g_dlg_auto = IDNO;
            n0 = g_dlg_count;
            g_status[0] = '\0';
            if (!xw_shader_text(t, sizeof t, 1) || !strstr(t, "Wine 7.0") || !strstr(t, "0x80004001") ||
                !strstr(t, "9.0") || !strstr(t, "winetricks d3dcompiler_47")) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Text 7.0: %.200s", t);
            } else if (xw_shader_gate() != 0 || g_dlg_count != n0 + 1 || strcmp(g_dlg_last_title, LT("gui.sc_title")) != 0 ||
                       !(g_dlg_last_flags & MB_YESNO) || !(g_dlg_last_flags & MB_DEFBUTTON2) || !strstr(g_status, "Wine 7.0") ||
                       !strstr(g_status, "9.0")) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Nein 7.0: Dialoge %d, Status '%.120s'", g_dlg_count - n0, g_status);
            } else if (xw_shader_gate() != 0 || g_dlg_count != n0 + 2) {
                strcpy_s(why, sizeof why, "Nein 7.0: zweiter Versuch fragt nicht erneut");
            }
        }
        if (!why[0]) { /* Wine 8.0: zu alt (Merkmal-Shader), Ja -> Start, danach keine Frage mehr */
            lst_shader_sim(SB_CS_OLD, 0x80004005u, "8.0");
            g_dlg_auto = IDYES;
            n0 = g_dlg_count;
            if (xw_shader_gate() != 1 || g_dlg_count != n0 + 1 || xw_shader_gate() != 1 || g_dlg_count != n0 + 1) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Ja 8.0: Dialoge %d", g_dlg_count - n0);
            }
            g_sc_ok = 0;
        }
        if (!why[0]) { /* DLL fehlt, Version unbekannt; ok -> nie ein Dialog */
            lst_shader_sim(SB_CS_MISSING, 0x8007007Eu, "");
            if (!xw_shader_text(t, sizeof t, 0) || strncmp(t, "Wine:", 5) != 0 || !strstr(t, "0x8007007E")) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Text ohne Version: %.200s", t);
            }
            lst_shader_sim(SB_CS_OK, 0, "9.0");
            n0 = g_dlg_count;
            if (!why[0] && (xw_shader_gate() != 1 || g_dlg_count != n0 || xw_shader_text(t, sizeof t, 1) != 0)) {
                strcpy_s(why, sizeof why, "Wine 9.0 ok: Dialog bzw. Text");
            }
            if (!why[0] && (lst_shader_blocks(SB_CS_UNTESTED) || lst_shader_blocks(SB_CS_OK) || !lst_shader_blocks(SB_CS_NOENTRY))) {
                strcpy_s(why, sizeof why, "lst_shader_blocks");
            }
        }
        lst_shader_sim(-1, 0, NULL);
        g_dlg_auto = keep_auto;
        g_sc_ok = 0;
        gui_teardown();
    }
    if (!why[0]) {
        printf("PASS W857 shader gate (Windows probe ok without dialog; simulated Wine 7.0/8.0/missing DLL -> warning with "
               "version, code, Wine 9.0 and winetricks d3dcompiler_47; No = no start + status, Yes = start, asked once)\n");
        (*pass)++;
    } else {
        printf("FAIL W857 shader gate: %s\n", why);
        (*fail)++;
    }
}

/* W866 (#262) Selbsttest (Test-Modus ohne Fenster): reines Wine/Flatpak (simuliert) -> Steam-Hinweis bei fehlendem
 * sb_ldr.exe, bei gescheitertem CreateProcess und in der Statuszeile nach einem Startabbruch; Windows/Proton nicht. */
void w866_gui_selftest(const char *client_override, int *pass, int *fail)
{
    gui_opts_t o;
    char why[300] = "", err[1400];
    int k, keep_auto = g_dlg_auto, keep_ldr;
    memset(&o, 0, sizeof o);
    o.shot = 5;
    g_o = o;
    if (!gui_init(client_override) || !gui_create(1)) {
        strcpy_s(why, sizeof why, "Fenster");
    } else {
        const char *hint = LT("gui.wine_steam_hint");
        build_controls();
        keep_ldr = g_has_ldr;
        g_dlg_auto = IDOK;
        for (k = LST_RT_WINDOWS; k <= LST_RT_FLATPAK && !why[0]; k++) {
            int steam = k == LST_RT_WINE || k == LST_RT_FLATPAK;
            g_lst_rt_sim = k;
            g_has_ldr = 0;
            g_status[0] = '\0';
            if (do_start_ex(1, 0, NULL) != 1 || (strstr(g_status, hint) != NULL) != steam) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "ohne sb_ldr.exe, Art %d: '%.150s'", k, g_status);
                break;
            }
            g_has_ldr = keep_ldr;
            err[0] = '\0';
            if (app_launch_client_proc("C:\\w866_no_such_dir", "x.xbe", "", err, sizeof err, NULL) != 1 ||
                (strstr(err, hint) != NULL) != steam) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "CreateProcess, Art %d: '%.150s'", k, err);
                break;
            }
            strcpy_s(g_status, sizeof g_status, "-");
            dg_wine_status("d3d11");
            if (strcmp(g_status, k == LST_RT_WINDOWS ? "-" : steam ? LT("gui.dg_wine_steam") : LT("gui.dg_wine_hint")) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Status nach Abbruch, Art %d: '%.150s'", k, g_status);
            }
        }
        g_has_ldr = keep_ldr;
        g_lst_rt_sim = -1;
        g_dlg_auto = keep_auto;
        gui_teardown();
    }
    if (!why[0]) {
        printf("PASS W866 Steam hint under plain Wine/Flatpak (missing sb_ldr.exe, failed CreateProcess, status after a "
               "stopped start; not on Windows/Proton)\n");
        (*pass)++;
    } else {
        printf("FAIL W866 Steam hint: %s\n", why);
        (*fail)++;
    }
}
