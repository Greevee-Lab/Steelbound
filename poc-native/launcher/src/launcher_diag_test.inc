/* launcher_diag_test.inc - Selbsttest Diagnose/Absturzpaket (ld_selftest, ld_exit_selftest).
 * W939 V9: mechanisch aus launcher_diag.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_diag.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

void ld_test_dirs(const char *crash, const char *logs, const char *data)
{
    strcpy_s(g_t_crash, sizeof g_t_crash, crash ? crash : "");
    strcpy_s(g_t_logs, sizeof g_t_logs, logs ? logs : "");
    strcpy_s(g_t_data, sizeof g_t_data, data ? data : "");
}
/* ------------------------------------------------------------------ */
/* Selbsttests                                                         */
/* ------------------------------------------------------------------ */
static int mk_crash(const char *root, const char *name, const char *status, int recovered)
{
    char d[LD_P], p[LD_P], info[600];
    _snprintf_s(d, sizeof d, _TRUNCATE, "%s\\%s", root, name);
    lcfg_mkdir_p(d);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\status.txt", d);
    wr_file(p, status, strlen(status));
    _snprintf_s(info, sizeof info, _TRUNCATE,
                "Steelbound crash report (W279)\r\nstatus: %s\r\nreason: last_chance: test\r\n"
                "exception: code=0xC0000005 at 0x30012345 (sb_emu.dll+0x12345) thread=T0001\r\n"
                "state: scene=0x2C loadcount=3 in_mission=1\r\nclient: Steelbound private edition, version dev\r\n"
                "game: Steel Battalion (Europe, PAL) [EU]\r\ngpu: Test GPU (vendor 0x10DE)\r\n",
                status);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\info.txt", d);
    wr_file(p, info, strlen(info));
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\crash_1.dmp", d);
    wr_file(p, "MDMP-test", 9);
    if (recovered) {
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\recovered.txt", d);
        wr_file(p, "ok", 2);
    }
    return 1;
}

static void rm_tree(const char *dir)
{
    char pat[LD_P];
    u8_find_t fd;
    wchar_t w[LD_P];
    _snprintf_s(pat, sizeof pat, _TRUNCATE, "%s\\*", dir);
    if (u8_find_first(pat, &fd)) {
        do {
            char p[LD_P];
            if (strcmp(fd.name, ".") == 0 || strcmp(fd.name, "..") == 0) { continue; }
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s", dir, fd.name);
            if ((fd.attr & FILE_ATTRIBUTE_DIRECTORY) && !(fd.attr & FILE_ATTRIBUTE_REPARSE_POINT)) {
                rm_tree(p);
            } else {
                u8_DeleteFile(p);
            }
        } while (u8_find_next(&fd));
        u8_find_close(&fd);
    }
    if (u8_to_w(dir, w, LD_P)) { RemoveDirectoryW(w); }
}

/* Namen der ZIP-Eintraege (Zentralverzeichnis) als "\n"-Liste. */
static int zip_names(const char *zip, char *out, size_t cap, unsigned char **all, unsigned *alen)
{
    unsigned len = 0, i, n, off, k;
    unsigned char *b = (unsigned char *)rd_file(zip, 0, 0, &len, NULL);
    out[0] = '\0';
    if (!b || len < 22) {
        free(b);
        return -1;
    }
    for (i = len - 22 + 1; i-- > 0;) {
        if (*(unsigned *)(b + i) == 0x06054b50u) { break; }
    }
    if (i == (unsigned)-1 || i + 22 > len) {
        free(b);
        return -1;
    }
    n = *(unsigned short *)(b + i + 10);
    off = *(unsigned *)(b + i + 16);
    for (k = 0; k < n && off + 46 <= len; k++) {
        unsigned nl = *(unsigned short *)(b + off + 28), xl = *(unsigned short *)(b + off + 30),
                 cl = *(unsigned short *)(b + off + 32);
        size_t used = strlen(out);
        if (off + 46 + nl > len || used + nl + 2 >= cap) { break; }
        memcpy(out + used, b + off + 46, nl);
        out[used + nl] = '\n';
        out[used + nl + 1] = '\0';
        off += 46 + nl + xl + cl;
    }
    if (all) {
        *all = b;
        *alen = len;
    } else {
        free(b);
    }
    return (int)n;
}

static int mem_has(const unsigned char *b, unsigned n, const char *s)
{
    size_t l = strlen(s), i;
    for (i = 0; l && i + l <= n; i++) {
        if (memcmp(b + i, s, l) == 0) { return 1; }
    }
    return 0;
}

/* W644: Hilfsfenster fuer den Fall "reagiert nicht" - unsichtbar (nie gezeigt, kein Fokus), Klasse wie der Client,
 * holt nach dem Anlegen ~8 s keine Nachrichten ab. */
static volatile LONG g_xt_ready;
static DWORD WINAPI xt_hung_thread(LPVOID p)
{
    WNDCLASSW wc;
    HWND h;
    MSG msg;
    (void)p;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"SB_NATIVE";
    RegisterClassW(&wc);
    h = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"SB_NATIVE", L"w644 test", WS_POPUP, -32000, -32000, 8, 8,
                        NULL, NULL, wc.hInstance, NULL);
    PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE);
    InterlockedExchange(&g_xt_ready, h ? 1 : -1);
    Sleep(8000); /* "haengt": keine Nachrichten */
    if (h) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { DispatchMessageW(&msg); }
        DestroyWindow(h);
    }
    UnregisterClassW(L"SB_NATIVE", wc.hInstance);
    return 0;
}

static int xt_has(const char *dir, const char *name, const char *file, const char *needle)
{
    char p[LD_P];
    unsigned len = 0;
    char *b;
    int r;
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s\\%s", dir, name, file);
    b = rd_file(p, 0, 0, &len, NULL);
    if (!b) { return 0; }
    r = !needle || strstr(b, needle) != NULL;
    free(b);
    return r;
}

/* W644 EXIT-WATCH: Bedeutung, kein Bericht bei geordnetem Ende, eigener Bericht bei hartem Abbruch (Fenster haengt,
 * minimiert, Log-Ende ohne Eingabe-Zeilen, Pfade ersetzt), exit.txt im Bericht des Clients, erholte erste Chance
 * erklaert nichts, echter Kindprozess mit Exitcode 0xC0000409, Fenster "reagiert nicht" live erkannt. */
static void ld_exit_selftest(const char *root, int *pass, int *fail)
{
    char crash[LD_P], logs[LD_P], client[LD_P], data[LD_P], p[LD_P], nm[64] = "", why[300] = "", lg[1400];
    sb_crash_ent_t e;
    ld_exit_t x;
    int ok = 1, r;
    _snprintf_s(data, sizeof data, _TRUNCATE, "%s\\xdata", root);
    _snprintf_s(crash, sizeof crash, _TRUNCATE, "%s\\crash", data);
    _snprintf_s(logs, sizeof logs, _TRUNCATE, "%s\\logs", data);
    _snprintf_s(client, sizeof client, _TRUNCATE, "%s\\xclient", root);
    lcfg_mkdir_p(crash);
    lcfg_mkdir_p(logs);
    lcfg_mkdir_p(client);
    _snprintf_s(lg, sizeof lg, _TRUNCATE,
                "[ 1.000] [INFO ] [T0001] VERSION: test\r\n[ 2.000] [INFO ] [T0001] INPUT key 0x41 down\r\n"
                "[ 3.000] [INFO ] [T0001] GAME: bild aus %s\\out\\x.png\r\n[ 4.000] [INFO ] [T0002] letzte Zeile\r\n", client);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\sb_harness.log", logs);
    wr_file(p, lg, strlen(lg));
    memset(&x, 0, sizeof x);
    if (ld_exit_meaning(0) || ld_exit_meaning(2) || ld_exit_meaning(5) || ld_exit_meaning(8) || !ld_exit_meaning(1) ||
        !strstr(ld_exit_meaning(0xC0000409ul), "fail-fast") || !strstr(ld_exit_meaning(0xCFFFFFFFul), "stopped responding")) {
        ok = 0;
        strcpy_s(why, sizeof why, "Bedeutung der Exitcodes");
    }
    if (ok && ((r = ld_exit_report(client, crash, logs, data, "", &x, nm, sizeof nm)) != 0 ||
               sb_diag_crash_list(crash, &e, 1) != 0)) {
        ok = 0;
        _snprintf_s(why, sizeof why, _TRUNCATE, "geordnetes Ende (0) schrieb etwas (r=%d)", r);
    }
    if (ok) { /* harter Abbruch, Fenster haengt + minimiert, kein Client-Bericht */
        x.code = 0xC0000409ul;
        x.game = 1;
        x.run_s = 263;
        x.win_seen = 1;
        x.hung_s = 7;
        x.hung_end = 1;
        x.iconic_end = 1;
        r = ld_exit_report(client, crash, logs, data, "", &x, nm, sizeof nm);
        if (r != 1 || !sb_diag_crash_name_ok(nm) || !xt_has(crash, nm, "status.txt", "fatal") ||
            !xt_has(crash, nm, "info.txt", "exit code 0xC0000409") || !xt_has(crash, nm, "info.txt", "NOT RESPONDING") ||
            !xt_has(crash, nm, "info.txt", "minimized") || !xt_has(crash, nm, "info.txt", "Line of Contact") ||
            !xt_has(crash, nm, "log_tail.txt", "letzte Zeile") || xt_has(crash, nm, "log_tail.txt", "INPUT key") ||
            !xt_has(crash, nm, "log_tail.txt", "<client>\\out") || xt_has(crash, nm, "log_tail.txt", client)) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Launcher-Bericht (r=%d, '%s')", r, nm);
        }
        if (ok && (!ld_crash_new(crash, &e) || strcmp(e.name, nm) != 0 || !e.fatal)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Karte erkennt den Launcher-Bericht nicht");
        }
    }
    if (ok) { /* Client hat in dieser Sitzung selbst einen Absturzbericht geschrieben -> nur exit.txt */
        char since[64];
        strcpy_s(since, sizeof since, nm);
        mk_crash(crash, "29991231-235958-crash", "fatal", 0);
        x.code = 1;
        x.hung_end = 0;
        r = ld_exit_report(client, crash, logs, data, since, &x, nm, sizeof nm);
        if (r != 2 || strcmp(nm, "29991231-235958-crash") != 0 ||
            !xt_has(crash, nm, "exit.txt", "exit code: 0x00000001") || !xt_has(crash, nm, "exit.txt", "earlier not responding")) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "exit.txt im Client-Bericht (r=%d, '%s')", r, nm);
        }
        if (ok) { /* gefangene erste Chance (erholt) erklaert das Ende nicht -> eigener Bericht */
            mk_crash(crash, "29991231-235959-crash", "first-chance", 1);
            r = ld_exit_report(client, crash, logs, data, "29991231-235958-crash", &x, nm, sizeof nm);
            if (r != 1 || strncmp(nm, "2999", 4) == 0) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "erholte erste Chance: r=%d '%s'", r, nm);
            }
        }
    }
    if (ok) { /* echter Kindprozess: Exitcode 0xC0000409 (wie __fastfail), unsichtbar */
        STARTUPINFOW si;
        PROCESS_INFORMATION pi;
        wchar_t cmd[] = L"cmd.exe /d /c exit -1073740791";
        ld_watch_t w;
        DWORD code = 0;
        memset(&si, 0, sizeof si);
        si.cb = sizeof si;
        if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Kindprozess nicht startbar");
        } else {
            ld_watch_begin(&w, pi.hProcess, crash);
            ld_watch_tick(&w);
            WaitForSingleObject(pi.hProcess, 10000);
            GetExitCodeProcess(pi.hProcess, &code);
            x = w.x;
            x.code = code;
            r = ld_exit_report(client, crash, logs, data, w.since, &x, nm, sizeof nm);
            if (code != 0xC0000409ul || r != 1 || !xt_has(crash, nm, "info.txt", "fail-fast") ||
                !xt_has(crash, nm, "info.txt", "window: not seen")) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Kindprozess: code=0x%lX r=%d", code, r);
            }
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    if (ok) { /* Fenster "reagiert nicht" live (eigenes unsichtbares Fenster, Klasse SB_NATIVE) */
        ld_watch_t w;
        HANDLE th;
        int i;
        memset(&w, 0, sizeof w);
        w.pid = GetCurrentProcessId();
        InterlockedExchange(&g_xt_ready, 0);
        th = CreateThread(NULL, 0, xt_hung_thread, NULL, 0, NULL);
        for (i = 0; th && i < 200 && !g_xt_ready; i++) { Sleep(10); }
        ld_watch_tick(&w);
        if (g_xt_ready != 1 || !w.x.win_seen || w.x.hung_end) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Fenster frisch: bereit=%ld gesehen=%d haengt=%d", g_xt_ready,
                        w.x.win_seen, w.x.hung_end);
        }
        for (i = 0; ok && i < 70 && !w.x.hung_end; i++) { Sleep(100); ld_watch_tick(&w); }
        if (ok && (!w.x.hung_end || w.x.hung_s < 5)) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "haengendes Fenster nicht erkannt (haengt=%d, %u s)", w.x.hung_end,
                        w.x.hung_s);
        }
        if (th) {
            WaitForSingleObject(th, 15000);
            CloseHandle(th);
        }
    }
    if (ok) {
        printf("PASS W644 exit watch (no report on orderly end, launcher report on hard end with exit code, hung/minimized "
               "window, log tail without input lines and paths, exit.txt in the client's own report, live child 0xC0000409, "
               "live not-responding window)\n");
        (*pass)++;
    } else {
        printf("FAIL W644 exit watch: %s\n", why);
        (*fail)++;
    }
}

void ld_selftest(int *pass, int *fail)
{
    char tmp[LD_P], root[LD_P], crash[LD_P], logs[LD_P], client[LD_P], why[400] = "", p[LD_P];
    sb_crash_ent_t e;
    int ok = 1;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(root, sizeof root, _TRUNCATE, "%sw279_diag_%lu", tmp, GetCurrentProcessId());
    rm_tree(root);
    _snprintf_s(crash, sizeof crash, _TRUNCATE, "%s\\data\\crash", root);
    _snprintf_s(logs, sizeof logs, _TRUNCATE, "%s\\data\\logs", root);
    _snprintf_s(client, sizeof client, _TRUNCATE, "%s\\client", root);
    lcfg_mkdir_p(crash);
    lcfg_mkdir_p(logs);
    lcfg_mkdir_p(client);

    /* (a) Erkennung + Hinweis einmalig */
    mk_crash(crash, "20261115-060000-hang", "hang", 0);
    mk_crash(crash, "20261115-070000-crash", "fatal", 0);
    mk_crash(crash, "20261115-080000-crash", "first-chance", 1); /* gefangen -> zaehlt nicht */
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\not-a-report", crash);
    lcfg_mkdir_p(p);
    if (!ld_crash_new(crash, &e) || strcmp(e.name, "20261115-070000-crash") != 0 || !e.fatal || !e.has_dump) {
        ok = 0;
        _snprintf_s(why, sizeof why, _TRUNCATE, "neuester zaehlender Bericht '%s'", e.name);
    }
    if (ok && (!ld_crash_mark_seen(crash, e.name) || ld_crash_new(crash, &e))) {
        ok = 0;
        strcpy_s(why, sizeof why, "nach dem Hinweis erneut gemeldet");
    }
    if (ok) {
        mk_crash(crash, "20261115-090000-hang", "hang", 0); /* neuer Haenger ohne Erholung */
        if (!ld_crash_new(crash, &e) || strcmp(e.name, "20261115-090000-hang") != 0 || e.kind != SB_CRASH_KIND_HANG) {
            ok = 0;
            strcpy_s(why, sizeof why, "neuer Haenger nicht erkannt");
        }
        ld_crash_mark_seen(crash, "20261115-090000-hang");
        if (ok && ld_crash_new(crash, &e)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Haenger zweimal gemeldet");
        }
    }
    if (ok && (sb_diag_crash_name_ok("not-a-report") || !sb_diag_crash_name_ok("20261115-090000-001-crash") ||
               sb_diag_crash_name_ok("20261115-090000-crash.zip"))) {
        ok = 0;
        strcpy_s(why, sizeof why, "Ordnernamen-Pruefung");
    }
    if (ok) {
        printf("PASS W279 crash notice (newest fatal/hang report, recovered first-chance ignored, once per report)\n");
        (*pass)++;
    } else {
        printf("FAIL W279 crash notice: %s\n", why);
        (*fail)++;
    }

    /* (b) Issue-Link + Bericht-ZIP */
    ok = 1;
    {
        char url[8192], zip[LD_P], names[2048];
        if (!ld_crash_zip(crash, "20261115-070000-crash", zip, sizeof zip) ||
            zip_names(zip, names, sizeof names, NULL, NULL) != 3 || !strstr(names, "20261115-070000-crash/info.txt") ||
            !strstr(names, "20261115-070000-crash/crash_1.dmp")) {
            ok = 0;
            strcpy_s(why, sizeof why, "Bericht-ZIP");
        }
        if (ok && (!ld_issue_url(crash, "20261115-070000-crash", "20261115-070000-crash.zip", url, sizeof url) ||
                   strncmp(url, "https://github.com/" SB_FEEDBACK_REPO_DEFAULT "/issues/new?template=bug_report.yml&title=%5BCrash%5D",
                           strlen("https://github.com/" SB_FEEDBACK_REPO_DEFAULT
                                  "/issues/new?template=bug_report.yml&title=%5BCrash%5D")) != 0 ||
                   !strstr(url, "20261115-070000-crash.zip") || !strstr(url, "&version=") || strstr(url, "&files="))) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Issue-Link '%.150s'", url);
        }
        if (ok && (ld_url_ok("https://github.com/evil/x/issues/new?a=b") ||
                   ld_url_ok("https://github.com/" SB_FEEDBACK_REPO_DEFAULT "/issues/new?a=b c") ||
                   ld_url_ok("http://github.com/" SB_FEEDBACK_REPO_DEFAULT "/issues/new?a=b") ||
                   ld_url_ok("https://github.com/" SB_FEEDBACK_REPO_DEFAULT "/issues/new?a=<b>"))) {
            ok = 0;
            strcpy_s(why, sizeof why, "fremde/verbogene URL angenommen");
        }
        if (ok && ld_issue_url(crash, "..\\..\\x", "", url, sizeof url)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Ordnername mit Pfad angenommen");
        }
    }
    if (ok) {
        printf("PASS W279 report on GitHub (report ZIP, prefilled bug_report.yml link without attachments, URL check)\n");
        (*pass)++;
    } else {
        printf("FAIL W279 report on GitHub: %s\n", why);
        (*fail)++;
    }

    /* (c) Bereinigung (Testpfade mit Benutzername) + Eingabe-Zeilen */
    ok = 1;
    {
        wchar_t old_u[260] = L"", old_p[600] = L"";
        DWORD hu = GetEnvironmentVariableW(L"USERNAME", old_u, 260), hp = GetEnvironmentVariableW(L"USERPROFILE", old_p, 600);
        char s[2048], raw[2048];
        sb_diag_root_t rr[1];
        int n;
        SetEnvironmentVariableW(L"USERNAME", L"W279TestUser");
        SetEnvironmentVariableW(L"USERPROFILE", L"C:\\Users\\W279TestUser");
        rr[0].path = "C:\\Users\\W279TestUser\\AppData\\Local\\Steelbound";
        rr[0].tag = "<data>";
        strcpy_s(s, sizeof s,
                 "[1.0] [INFO ] [T1] cfg: C:\\Users\\W279TestUser\\AppData\\Local\\Steelbound\\user.cfg geladen\n"
                 "[1.1] [INFO ] [T1] INPUT: Taste W gedrueckt\n"
                 "[1.2] [INFO ] [T1] ISO: D:/Games/W279TestUser/Steel Battalion.iso offen von w279testuser\n"
                 "[1.3] [INFO ] [T1] MOUSE: dx=3 dy=-1\n"
                 "[1.4] [INFO ] [T1] watchdog: 5s, Frames=150\n");
        strcpy_s(raw, sizeof raw, s);
        n = sb_diag_drop_input_lines(s);
        sb_diag_sanitize(s, sizeof s, rr, 1);
        if (n != 2 || strstr(s, "INPUT:") || strstr(s, "MOUSE:") || !strstr(s, "watchdog: 5s") ||
            !strstr(s, "<data>\\user.cfg") || strstr(s, "W279TestUser") || strstr(s, "w279testuser") ||
            sb_diag_clean_hits(s) != 0) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Text n=%d '%.200s'", n, s);
        }
        /* (d) Diagnosepaket mit Testdaten */
        if (ok) {
            ld_pkg_t r;
            char names[8192], q[LD_P];
            unsigned char *all = NULL;
            unsigned alen = 0;
            static const char *const want[] = { "README.txt", "system.txt", "settings_changed.txt", "packs.txt",
                                                "bindings/w279test.ini", "logs/sb_harness.log", "logs/sb_harness.prev.log",
                                                "logs/sb_harness.prev2.log" };
            size_t w;
            _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\sb_native.cfg", client);
            wr_file(q, "width=640\nlang=en\n", 18);
            _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\user.cfg", client);
            {
                const char *u = "width=1280\nlang=en\ninput_profile=w279test\n"
                                "game_image=C:\\Users\\W279TestUser\\Games\\Steel Battalion (Europe).iso\n"
                                "replay_steps=10:a;20:b\n";
                wr_file(q, u, strlen(u));
            }
            _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\profiles", client);
            lcfg_mkdir_p(q);
            _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\profiles\\w279test.ini", client);
            wr_file(q, "[keys]\nfire=MOUSE1\n", 19);
            _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\HDD\\TDATA\\43430002", client); /* Spielstand: nie im Paket */
            lcfg_mkdir_p(q);
            _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\HDD\\TDATA\\43430002\\user00.sav", client);
            wr_file(q, "SAVE", 4);
            _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\sb_harness.log", logs);
            wr_file(q, raw, strlen(raw));
            {
                const char *l2 = "[2.0] [INFO ] [T1] KEY: F11\n[2.1] [INFO ] [T1] out C:\\Users\\W279TestUser\\x.txt\n";
                _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\sb_harness.prev.log", logs);
                wr_file(q, l2, strlen(l2));
                _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\sb_harness.prev2.log", logs);
                wr_file(q, l2, strlen(l2));
            }
            _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\data", root);
            ld_test_dirs(crash, logs, q);
            {
                char uc[LD_P];
                lcfg_user_cfg_path(client, uc, sizeof uc); /* Selbsttest: legacy -> <client>/user.cfg */
            }
            if (!ld_pkg_build(client, NULL, &r)) {
                ok = 0;
                strcpy_s(why, sizeof why, "Paket nicht geschrieben");
            } else if (zip_names(r.zip, names, sizeof names, &all, &alen) < 10) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "zu wenige Eintraege '%.200s'", names);
            } else {
                for (w = 0; w < sizeof want / sizeof want[0] && ok; w++) {
                    if (!strstr(names, want[w])) {
                        ok = 0;
                        _snprintf_s(why, sizeof why, _TRUNCATE, "fehlt %s", want[w]);
                    }
                }
                /* die 3 neuesten Berichte (von 4), keine Spielstaende */
                if (ok && (!strstr(names, "crash/20261115-090000-hang/") || !strstr(names, "crash/20261115-080000-crash/") ||
                           !strstr(names, "crash/20261115-070000-crash/") || strstr(names, "20261115-060000-hang") ||
                           strstr(names, ".sav") || strstr(names, "TDATA") || r.crashes != 3 || r.logs != 3 ||
                           !r.profile)) {
                    ok = 0;
                    _snprintf_s(why, sizeof why, _TRUNCATE, "Auswahl Berichte/Spielstaende '%.300s'", names);
                }
                if (ok && (mem_has(all, alen, "W279TestUser") || mem_has(all, alen, "INPUT:") ||
                           mem_has(all, alen, "KEY: F11") || mem_has(all, alen, "MOUSE:") || mem_has(all, alen, "10:a;20:b") ||
                           !mem_has(all, alen, "width=1280") || !mem_has(all, alen, "Games\\Steel Battalion (Europe).iso") ||
                           !mem_has(all, alen, "fire=MOUSE1") || r.clean_hits != 0 || r.dropped < 4)) {
                    ok = 0;
                    _snprintf_s(why, sizeof why, _TRUNCATE, "Inhalt: Name %d Eingaben %d/%d width %d iso %d hits %d dropped %d",
                                mem_has(all, alen, "W279TestUser"), mem_has(all, alen, "INPUT:"),
                                mem_has(all, alen, "KEY: F11"), mem_has(all, alen, "width=1280"),
                                mem_has(all, alen, "Games\\Steel Battalion (Europe).iso"), r.clean_hits, r.dropped);
                }
                if (ok && !mem_has(all, alen, "cpu: ")) {
                    ok = 0;
                    strcpy_s(why, sizeof why, "system.txt ohne CPU");
                }
                /* W780: Grafikspeicher je GPU nur aus dem 64-Bit-Weg ("memory N MB") oder "memory unknown" */
                if (ok && mem_has(all, alen, "gpu0: ") && !mem_has(all, alen, ", memory ")) {
                    ok = 0;
                    strcpy_s(why, sizeof why, "system.txt: GPU ohne Grafikspeicher-Angabe (W780)");
                }
                printf("     (W279 d: Paket %d Dateien, %llu Bytes, %d Ersetzungen, %d Eingabe-Zeilen entfernt)\n",
                       r.files, r.bytes, r.repl, r.dropped);
            }
            ld_test_dirs(NULL, NULL, NULL);
            /* echter Benutzername ebenfalls nicht im Paket (Umgebung zurueck) */
            if (hu) { SetEnvironmentVariableW(L"USERNAME", old_u); } else { SetEnvironmentVariableW(L"USERNAME", NULL); }
            if (hp) { SetEnvironmentVariableW(L"USERPROFILE", old_p); } else { SetEnvironmentVariableW(L"USERPROFILE", NULL); }
            if (ok && all) {
                char *zt = (char *)malloc((size_t)alen + 1);
                if (zt) {
                    unsigned i;
                    for (i = 0; i < alen; i++) { zt[i] = all[i] ? (char)all[i] : ' '; }
                    zt[alen] = '\0';
                    if (sb_diag_clean_hits(zt) != 0) {
                        ok = 0;
                        strcpy_s(why, sizeof why, "echter Benutzername/Profilpfad im Paket");
                    }
                    free(zt);
                }
            }
            free(all);
        }
        if (hu) { SetEnvironmentVariableW(L"USERNAME", old_u); }
        if (hp) { SetEnvironmentVariableW(L"USERPROFILE", old_p); }
    }
    if (ok) {
        printf("PASS W279 diagnostic package (system/versions/settings/packs/bindings, 3 logs, 3 newest reports, no saves, "
               "test paths with user name replaced, input lines removed)\n");
        (*pass)++;
    } else {
        printf("FAIL W279 diagnostic package: %s\n", why);
        (*fail)++;
    }
    ld_exit_selftest(root, pass, fail); /* W644 EXIT-WATCH */
    rm_tree(root);
}
