/* launcher_diag.inc - W279 DIAG-CRASH: Oberflaeche der Absturzberichte und des
 * Diagnosepakets. Eingebunden in launcher_gui.c (nutzt mk, card, label, LT,
 * set_status_k, ui_msgbox, ui_refresh_visibility ...); Logik ohne Fenster in
 * launcher_diag.c.
 *  - Spielen: Karte "The last session crashed" an der Stelle der Update-Karte
 *    (hat Vorrang), einmal je Bericht (last_seen.txt beim Zeigen).
 *  - Alpha Test: Karte "Problem reports" mit "Create diagnostic package" und
 *    "Open reports folder". Nichts wird hochgeladen. */

#define ID_DG_OPEN 1320
#define ID_DG_GH 1321
#define ID_DG_DISMISS 1322
#define ID_DG_PKG 1323
#define ID_DG_REPORTS 1324
#define ID_DG_SEND 1325 /* W713: anonymen Bericht senden (Startbericht) */
#define ID_DG_PKG2 1326 /* W713: Diagnosepaket direkt von der Karte */

#define DG_X (g_game == LGAME_LOC ? CX0 : AL_C2) /* Alpha Test: rechte Haelfte unter dem Teststart (W632: LoC links oben) */
#define DG_W (CX0 + CW - AL_C2)
#define DG_SHOT_NAME "20261115-071503-crash"

static int g_dg_show;        /* Karte auf Spielen sichtbar */
static sb_crash_ent_t g_dg_ent;
static char g_dg_sum[400];
static int g_dg_nrep = -1;   /* Berichte im Ordner (Alpha-Karte), -1 = ungeprueft */
static char g_dg_newest[64];
static char g_dg_step[32];   /* W713: Startbericht - Schritt, an dem der Start stand ("" = Absturz/Haenger danach) */

/* W713: Schritt -> Anzeigename (feste Schluessel, lang_check sieht sie) */
static const char *dg_step_disp(const char *step)
{
    static const char *const k[SB_MS_N] = {NULL, "gui.dg_step_launcher", "gui.dg_step_settings", "gui.dg_step_gamedata",
                                           "gui.dg_step_spawn", "gui.dg_step_loader", "gui.dg_step_config",
                                           "gui.dg_step_d3d11", "gui.dg_step_shader", "gui.dg_step_image",
                                           "gui.dg_step_memory", "gui.dg_step_audio", "gui.dg_step_input",
                                           "gui.dg_step_net", "gui.dg_step_frame", "gui.dg_step_menu"};
    int id = sb_ms_from_name(step);
    return id > 0 && id < SB_MS_N ? LT(k[id]) : step;
}

static void dg_crash_dir(char *out, size_t cap)
{
    ld_dirs(g_client_disp, out, NULL, NULL, cap);
}

/* Start: neuer Bericht seit dem letzten Hinweis? Shots: --state crash = Fixture. */
static void dg_init(void)
{
    char cd[1100];
    const char *st = strncmp(g_o.state, "loc_", 4) == 0 ? g_o.state + 4 : g_o.state; /* W720: loc_crash/loc_startfail */
    g_dg_show = 0;
    g_dg_nrep = -1;
    g_dg_step[0] = '\0';
    if (g_o.shot == 2 && (strcmp(st, "startfail") == 0 || strcmp(st, "starthang") == 0)) { /* W713 */
        int hang = st[5] == 'h';
        memset(&g_dg_ent, 0, sizeof g_dg_ent);
        strcpy_s(g_dg_ent.name, sizeof g_dg_ent.name, hang ? "20261203-211503-hang" : DG_SHOT_NAME);
        g_dg_ent.kind = hang ? SB_CRASH_KIND_HANG : SB_CRASH_KIND_CRASH;
        g_dg_ent.fatal = !hang;
        strcpy_s(g_dg_step, sizeof g_dg_step, hang ? "memory" : "d3d11");
        strcpy_s(g_dg_sum, sizeof g_dg_sum, hang ? "start_hang: no progress during the start, at memory - mapping the game "
                                                   "into memory / reserving its address ranges did not finish"
                                                 : "start_fail: the start stopped at d3d11 - no Direct3D 11 device (hr "
                                                   "0x887A0004) - exit code 0x00000007");
        g_dg_show = 1;
        return;
    }
    if (g_o.shot == 2 && strcmp(st, "crash") == 0) {
        memset(&g_dg_ent, 0, sizeof g_dg_ent);
        strcpy_s(g_dg_ent.name, sizeof g_dg_ent.name, DG_SHOT_NAME);
        g_dg_ent.fatal = 1;
        g_dg_ent.has_dump = 1;
        strcpy_s(g_dg_sum, sizeof g_dg_sum, "exception: code=0xC0000005 at 0x0012ABCD (no module) game code");
        g_dg_show = 1;
        return;
    }
    if (g_o.shot != 0 && !g_dg_test) {
        return;
    }
    dg_crash_dir(cd, sizeof cd);
    if (ld_crash_new(cd, &g_dg_ent)) {
        ld_crash_summary(cd, g_dg_ent.name, g_dg_sum, sizeof g_dg_sum);
        ld_crash_start_step(cd, g_dg_ent.name, g_dg_step, sizeof g_dg_step); /* W713 */
        g_dg_show = 1;
        ld_crash_mark_seen(cd, g_dg_ent.name); /* einmalig: naechster Start zeigt ihn nicht mehr */
    }
}

/* W644 EXIT-WATCH: das Spiel ist ungeordnet beendet und es liegt ein (neuer) Bericht -> Karte gleich zeigen statt
 * erst beim naechsten Launcher-Start. */
void dg_after_exit(void)
{
    if (g_o.shot != 0 && !g_dg_test) { return; } /* W720: Selbsttest beider Tabs (Test-Ordner) */
    dg_init();
    if (g_dg_show && g_hwnd) {
        dg_relabel(); /* W713: Knopf "Send anonymous report" je nach Zustimmung */
        ui_refresh_visibility();
        redraw_all();
    }
    /* W720: die Karte steht in beiden Tabs an derselben Stelle; die Statuszeile setzt xw_finish (xw_end_status) */
    if (g_dg_show && g_dg_step[0]) dg_wine_status(g_dg_step);
}

/* Statuszeile nach einem Startabbruch unter Wine/Proton (Windows: nichts). */
void dg_wine_status(const char *step)
{
    char t[600];
    if (lst_runtime_kind() == LST_RT_WINDOWS) return;
    if (strcmp(step, "shader") == 0 && xw_shader_text(t, sizeof t, 0)) {
        set_status_k(t, 2); /* W857 (#253): Compiler des Prefix zu alt - Mindestversion statt allgemeiner Bitte */
    } else if (lst_plain_wine()) {
        set_status_k(LT("gui.dg_wine_steam"), 1); /* W866 (#262): reines Wine/Flatpak -> als Nicht-Steam-Spiel */
    } else {
        set_status_k(LT("gui.dg_wine_hint"), 1); /* W713: Hinweis nur unter Wine/Proton */
    }
}

/* W632: Knoepfe der Karte Problem reports an ihre Lage je Spiel (Aufbau, Spielwechsel loctab_nav_layout) */
void alpha_game_layout(void)
{
    static const int kId[2] = { ID_DG_PKG, ID_DG_REPORTS };
    static const int kDy[2] = { 110, 146 };
    int i;
    for (i = 0; i < 2; i++) {
        uictl_t *u = ui_find(kId[i]);
        if (u && (u->y != al_dg_y() + kDy[i] || u->x != DG_X + 18)) {
            u->y = al_dg_y() + kDy[i];
            u->x = DG_X + 18;
            ui_place(u);
        }
    }
}

/* W632 Selbsttest (Fall 74p): Test tools je Spiel - SB mit Teststart, Problem reports darunter; LoC ohne Teststart,
 * Problem reports direkt unter dem Kopf. NULL = ok. */
#if SB_LAUNCHER_SELFTEST
const char *alpha_w632_check(void)
{
    static char why[160];
    int g, k;
    static const int kAl[] = { ID_AL_MIS, ID_AL_VT, ID_AL_DIFF, ID_AL_SKIP, ID_AL_START };
    for (g = 0; g < 2; g++) {
        uictl_t *pk = ui_find(ID_DG_PKG), *rp = ui_find(ID_DG_REPORTS);
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        for (k = 0; k < (int)(sizeof kAl / sizeof kAl[0]); k++) {
            if (ui_visible_on(ui_find(kAl[k]), P_ALPHA) != !g) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Teststart-Element %d %s", g ? "LoC" : "SB", kAl[k],
                            g ? "sichtbar" : "unsichtbar");
                return why;
            }
        }
        if (!pk || !rp || pk->y != (g ? AL_Y1 : AL_Y2) + 110 || rp->y != (g ? AL_Y1 : AL_Y2) + 146 || pk->x != DG_X + 18 ||
            !ui_visible_on(pk, P_ALPHA)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Problem reports y=%d (soll %d)", g ? "LoC" : "SB", pk ? pk->y : -1,
                        (g ? AL_Y1 : AL_Y2) + 110);
            return why;
        }
    }
    return NULL;
}
#endif

/* W720: Knopf der Absturz-Karte (Spielen, beide Tabs)? */
int dg_card_ctl(int id)
{
    return id == ID_DG_OPEN || id == ID_DG_GH || id == ID_DG_DISMISS || id == ID_DG_SEND || id == ID_DG_PKG2;
}

/* W720: Absturz-Karte sichtbar (deckt rechts auf Spielen Update-/Multiplayer-Karte) */
int dg_card_shown(void)
{
    return g_dg_show;
}

/* ui_visible_on: Knoepfe der Karten (Update-Karte weicht der Absturz-Karte). */
int dg_ctl_visible(int id)
{
    if (id >= ID_AL_MIS && id <= ID_AL_START && g_game == LGAME_LOC) {
        return 0; /* W632: Teststart (Mission + VT) ist ein reines SB-Werkzeug - in LoC ausgeblendet */
    }
    if (dg_card_ctl(id)) { /* W720: eine Karte fuer beide Tabs, jeder Bericht mit Send/Diagnostics/GitHub */
        return g_dg_show;
    }
    if (id == ID_UPD_OPEN && g_dg_show) { /* W896: die Erstabfrage ist eine Frage (Dialog), kein Kartenknopf mehr */
        return 0;
    }
    return 1;
}

/* Spielen: 1 = Karte gezeichnet (Update-Karte entfaellt). */
int dg_paint_play(void)
{
    char t[600];
    if (!g_dg_show) {
        return 0;
    }
    if (g_dg_step[0]) { /* W713: Startbericht - Schritt im Titel, Ursache darunter, zweite Knopfreihe */
        _snprintf_s(t, sizeof t, _TRUNCATE,
                    LT(g_dg_ent.kind == SB_CRASH_KIND_HANG ? "gui.dg_title_start_hang" : "gui.dg_title_start"),
                    dg_step_disp(g_dg_step));
        card(UPD_X, UPD_Y, UPD_W, 134, t);
        L_fill(UPD_X + 4, UPD_Y + 14, 3, 20, C_WARN, 255, 1);
        L_text(F_TINY, g_dg_sum[0] ? g_dg_sum : g_dg_ent.name, UPD_X + 18, UPD_Y + 36, UPD_W - 36, 16, C_DIM,
               DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        return 1;
    }
    /* W720: gleiche Bauart wie der Startbericht (zweite Knopfreihe Send anonymously / Diagnostics / Dismiss); die
     * Kurzzeile aus info.txt steht im Bericht und in der vorbereiteten GitHub-Seite */
    card(UPD_X, UPD_Y, UPD_W, 134,
         LT(g_dg_ent.kind == SB_CRASH_KIND_HANG ? "gui.dg_title_hang" : "gui.dg_title"));
    L_fill(UPD_X + 4, UPD_Y + 14, 3, 20, C_WARN, 255, 1);
    label1(F_TINY, LT(g_dg_ent.kind == SB_CRASH_KIND_HANG ? "gui.dg_saved_hang" : "gui.dg_saved"), UPD_X + 18,
           UPD_Y + 36, UPD_W - 36, 16, C_TEXT);
    return 1;
}

/* Alpha Test: Karte "Problem reports" (rechte Haelfte unter dem Teststart). */
static void dg_paint_alpha(int y, int h)
{
    char t[300];
    card(DG_X, y, DG_W, h, LT("gui.dg_card"));
    label(F_TINY, LT("gui.dg_card_txt"), DG_X + 18, y + 38, DG_W - 36, 48, C_DIM);
    if (g_dg_nrep < 0) {
        char cd[1100];
        sb_crash_ent_t l[1];
        if (g_o.shot == 2) { /* Bild: Beispielstand (kein Nutzerordner) */
            g_dg_nrep = 2;
            strcpy_s(g_dg_newest, sizeof g_dg_newest, DG_SHOT_NAME);
        } else {
            static sb_crash_ent_t all[64];
            dg_crash_dir(cd, sizeof cd);
            g_dg_nrep = sb_diag_crash_list(cd, all, 64);
            g_dg_newest[0] = '\0';
            if (g_dg_nrep > 0) {
                strcpy_s(g_dg_newest, sizeof g_dg_newest, all[0].name);
            }
            (void)l;
        }
    }
    if (g_dg_nrep > 0 && strlen(g_dg_newest) >= 15) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.dg_count"), g_dg_nrep, g_dg_newest[6], g_dg_newest[7],
                    g_dg_newest[4], g_dg_newest[5], g_dg_newest[9], g_dg_newest[10], g_dg_newest[11],
                    g_dg_newest[12]);
    } else {
        strcpy_s(t, sizeof t, LT("gui.dg_none"));
    }
    label1(F_TINY, t, DG_X + 18, y + 88, DG_W - 36, 16, C_TEXT);
}

void dg_build_controls(HWND w)
{
    mk(w, K_BTN, ID_DG_OPEN, P_PLAY, UPD_X + 18, UPD_Y + 58, 160, 28, LT("gui.dg_open"), 0);
    mk(w, K_BTN, ID_DG_GH, P_PLAY, UPD_X + 18 + 160 + 8, UPD_Y + 58, UPD_W - 36 - 168, 28, LT("gui.dg_gh"), 0);
    mk(w, K_BTN, ID_DG_DISMISS, P_PLAY, UPD_X + UPD_W - 18 - 88, UPD_Y + 96, 88, 28, LT("gui.dg_dismiss"), 0);
    { /* W713: zweite Reihe der Startbericht-Karte (links neben Dismiss) */
        int bw = (UPD_W - 36 - 88 - 16) / 2;
        mk(w, K_ACCENT, ID_DG_SEND, P_PLAY, UPD_X + 18, UPD_Y + 96, bw, 28, LT("gui.dg_send"), 0);
        mk(w, K_BTN, ID_DG_PKG2, P_PLAY, UPD_X + 18 + bw + 8, UPD_Y + 96, bw, 28, LT("gui.dg_pkg_short"), 0);
    }
    mk(w, K_ACCENT, ID_DG_PKG, P_ALPHA, DG_X + 18, AL_Y2 + 110, DG_W - 36, 30, LT("gui.dg_pkg"), 0);
    mk(w, K_BTN, ID_DG_REPORTS, P_ALPHA, DG_X + 18, AL_Y2 + 146, DG_W - 36, 28, LT("gui.dg_reports"), 0);
    alpha_game_layout(); /* W632: LoC ohne Teststart - Karte oben */
}

void dg_relabel(void)
{
    ui_settext(ctl(ID_DG_OPEN), LT("gui.dg_open"));
    ui_settext(ctl(ID_DG_GH), LT("gui.dg_gh"));
    ui_settext(ctl(ID_DG_DISMISS), LT("gui.dg_dismiss"));
    ui_settext(ctl(ID_DG_PKG), LT("gui.dg_pkg"));
    ui_settext(ctl(ID_DG_REPORTS), LT("gui.dg_reports"));
    if (ctl(ID_DG_SEND)) { /* W713: mit Zustimmung ist der Bericht schon vorgemerkt */
        ui_settext(ctl(ID_DG_SEND), LT(!nrq_consent() ? "gui.dg_send" : nrq_flush_sent() ? "gui.dg_send_sent" : "gui.dg_send_queued"));
    }
    if (ctl(ID_DG_PKG2)) { ui_settext(ctl(ID_DG_PKG2), LT("gui.dg_pkg_short")); }
}

/* Ordner im Explorer (sel = Datei markieren). Shots/Tests: nur Konsole. */
static void dg_explore(const char *path, int sel)
{
    wchar_t wp[1100], arg[1200];
    if (g_o.shot != 0) {
        printf("[open] %s\n", path);
        return;
    }
    u8_to_w(path, wp, 1100);
    if (sel) {
        _snwprintf_s(arg, 1200, _TRUNCATE, L"/select,\"%s\"", wp);
        ShellExecuteW(g_hwnd, L"open", L"explorer.exe", arg, NULL, SW_SHOWNORMAL);
    } else {
        ShellExecuteW(g_hwnd, L"open", wp, NULL, NULL, SW_SHOWNORMAL);
    }
}

static void dg_report_github(void)
{
    char cd[1100], zip[1200], url[8192], t[1400];
    const char *zn;
    dg_crash_dir(cd, sizeof cd);
    if (!ld_crash_zip(cd, g_dg_ent.name, zip, sizeof zip)) {
        set_status_k(LT("gui.dg_zip_fail"), 2);
        return;
    }
    zn = strrchr(zip, '\\');
    zn = zn ? zn + 1 : zip;
    if (!ld_issue_url(cd, g_dg_ent.name, zn, url, sizeof url)) {
        set_status_k(LT("gui.dg_zip_fail"), 2);
        return;
    }
    dg_explore(zip, 1);
    if (g_o.shot != 0) {
        printf("[url] %s\n", url);
    } else {
        wchar_t *wu = u8_wdup(url);
        if (wu) {
            ShellExecuteW(g_hwnd, L"open", wu, NULL, NULL, SW_SHOWNORMAL); /* Nutzeraktion, nur die Issue-Seite */
            free(wu);
        }
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.dg_gh_done"), zn);
    set_status_k(t, 1);
}

/* Diagnosepaket: Inhalt zeigen, bestaetigen lassen, bauen, Ordner oeffnen. */
static int dg_package(int ask)
{
    ld_pkg_t r;
    char pj[1100], t[1600];
    if (ask && ui_msgbox(g_hwnd, LT("gui.dg_pkg_confirm"), LT("gui.dg_pkg_title"), MB_ICONINFORMATION | MB_OKCANCEL) !=
                   IDOK) {
        return 0;
    }
    packs_json_path(pj, sizeof pj);
    { /* W312: Joystick-Geraetezeilen (Metadaten, keine Werte) */
        static char dev[32768];
        dev[0] = 0;
        if (!g_o.shot && ijoy_init() == 0) {
            int i;
            g_joy_demo = 0;
            g_joy_n = ijoy_scan();
            if (g_joy_n > IJOY_MAX_DEV) { g_joy_n = IJOY_MAX_DEV; }
            for (i = 0; i < g_joy_n; i++) {
                const ijoy_info_t *in = ijoy_info(i);
                if (in) { g_joy_list[i] = *in; }
            }
            g_joy_nxi = ijoy_skipped_xinput(g_joy_xi, 8);
            if (g_joy_nxi > 8) { g_joy_nxi = 8; }
            joy_devinfo_all(dev, (int)sizeof dev, -1);
        }
        ld_pkg_set_devices(dev);
    }
    if (!ld_pkg_build(g_client_disp, pj, &r)) {
        ld_pkg_set_devices(NULL);
        set_status_k(LT("gui.dg_pkg_fail"), 2);
        return 0;
    }
    ld_pkg_set_devices(NULL);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.dg_pkg_done"), r.files, (unsigned)((r.bytes + 1023) / 1024));
    set_status_k(t, 1);
    dg_explore(r.zip, 1);
    return 1;
}

/* 1 = Element dieses Moduls (behandelt). */
static int dg_on_command(int id)
{
    char cd[1100], sub[1200];
    switch (id) {
    case ID_DG_OPEN:
        dg_crash_dir(cd, sizeof cd);
        _snprintf_s(sub, sizeof sub, _TRUNCATE, "%s\\%s", cd, g_dg_ent.name);
        dg_explore(is_dir_u8(sub) ? sub : cd, 0);
        return 1;
    case ID_DG_GH:
        dg_report_github();
        return 1;
    case ID_DG_DISMISS:
        g_dg_show = 0;
        ui_refresh_visibility();
        redraw_all();
        return 1;
    case ID_DG_PKG:
    case ID_DG_PKG2: /* W713 */
        dg_package(1);
        return 1;
    case ID_DG_SEND: /* W713: mit Zustimmung schon vorgemerkt; sonst dieselbe Frage wie beim Erststart (ein Klick) */
        if (nrq_consent()) { /* W757: schon gesendet (Konto-Dienst) bzw. vorgemerkt bis steelnet erreichbar */
            set_status_k(LT(nrq_flush_sent() ? "gui.dg_send_sent_done" : "gui.dg_send_done"), 1);
        } else {
            set_status_k(LT("gui.dg_send_ask"), 1);
            nrq_ask_now();
        }
        dg_relabel();
        return 1;
    case ID_DG_REPORTS:
        dg_crash_dir(cd, sizeof cd);
        if (!is_dir_u8(cd)) {
            set_status_k(LT("gui.dg_none"), 0);
        } else {
            dg_explore(cd, 0);
        }
        return 1;
    }
    return 0;
}

/* CLI --diag-package: Paket ohne Fenster (Pfade wie die Oberflaeche). */
int gui_diag_package_cli(const char *client_override)
{
    gui_opts_t o;
    ld_pkg_t r;
    char pj[1100];
    int ok = 0;
    memset(&o, 0, sizeof o);
    o.shot = 5;
    g_o = o;
    if (gui_init(client_override)) {
        packs_json_path(pj, sizeof pj);
        ok = ld_pkg_build(g_client_disp, pj, &r);
        if (ok) {
            printf("diag: %s (%d Dateien, %llu Bytes, %d Logs, %d Berichte, Profil %d, %d Ersetzungen, %d Eingabe-Zeilen "
                   "entfernt, Nachpruefung Benutzername %d)\n",
                   r.zip, r.files, r.bytes, r.logs, r.crashes, r.profile, r.repl, r.dropped, r.clean_hits);
        } else {
            printf("diag: Paket nicht geschrieben\n");
        }
    }
    return ok ? 0 : 1;
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_diag_gui_test.inc"
#endif
