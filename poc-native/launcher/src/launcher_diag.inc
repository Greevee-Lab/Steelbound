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
static int g_dg_test;        /* Selbsttest: Erkennung auch im Testbetrieb */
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
    if (g_dg_show && g_dg_step[0] && lst_under_wine()) {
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
    if ((id == ID_UPD_YES || id == ID_UPD_NO || id == ID_UPD_OPEN) && g_dg_show) {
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
            g_upd_ask = 1; /* Update-Erstabfrage weicht der Absturz-Karte */
            if (ui_visible_on(ui_find(ID_UPD_YES), P_PLAY)) {
                ok = 0;
                strcpy_s(why, sizeof why, "Update-Knoepfe trotz Absturz-Karte");
            }
            g_upd_ask = 0;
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
