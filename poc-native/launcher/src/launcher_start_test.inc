/* launcher_start_test.inc - Selbsttests Startablauf (lst_selftest, lst_alone_selftest, Testprozess).
 * W939 V9: mechanisch aus launcher_start.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_start.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

void lst_alone_selftest(int *pass, int *fail)
{
    static const char *const yes[] = {"Z:\\run\\user\\1000\\doc\\3f1a9c2e", "/run/user/1000/doc/ab12/Steelbound",
                                      "Z:\\RUN\\FLATPAK\\DOC\\x1\\Steelbound.exe", "\\\\?\\unix\\run\\user\\0\\doc\\a"};
    static const char *const no[] = {"Z:\\home\\deck\\Games\\Steelbound", "C:\\Games\\doc\\x",
                                     "Z:\\run\\user\\deck\\doc\\x", "Z:\\run\\user\\1000\\docs\\x", "", NULL};
    char t[2000], why[300] = "";
    int i, k, keep = g_lst_rt_sim;
    for (i = 0; i < (int)(sizeof yes / sizeof *yes) && !why[0]; i++)
        if (!lst_portal_path(yes[i])) _snprintf_s(why, sizeof why, _TRUNCATE, "Portal nicht erkannt: %s", yes[i]);
    for (i = 0; i < (int)(sizeof no / sizeof *no) && !why[0]; i++)
        if (lst_portal_path(no[i])) _snprintf_s(why, sizeof why, _TRUNCATE, "falsch als Portal: %s", no[i] ? no[i] : "NULL");
    for (k = LST_RT_WINDOWS; k <= LST_RT_FLATPAK && !why[0]; k++) {
        int steam = k == LST_RT_WINE || k == LST_RT_FLATPAK;
        lst_alone_text(k, t, sizeof t);
        if (!strstr(t, "lang\\en.lang") || !strstr(t, "sb_ldr.exe") ||
            (steam != (strstr(t, "Add Steelbound to Steam as a non-Steam game") != NULL)) ||
            (steam && (!strstr(t, "Proton") || !strstr(t, "Steam Deck"))) ||
            ((k == LST_RT_FLATPAK) != (strstr(t, "Flatpak sandbox") != NULL)) ||
            (k == LST_RT_WINDOWS && !strstr(t, "ZIP"))) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Text Art %d: %.120s", k, t);
        }
        for (i = 0; t[i] && !why[0]; i++)
            if ((unsigned char)t[i] > 0x7E) _snprintf_s(why, sizeof why, _TRUNCATE, "Text Art %d nicht ASCII", k);
    }
    for (k = LST_RT_WINDOWS; k <= LST_RT_FLATPAK && !why[0]; k++) {
        g_lst_rt_sim = k;
        if (lst_runtime_kind() != k || lst_plain_wine() != (k == LST_RT_WINE || k == LST_RT_FLATPAK))
            _snprintf_s(why, sizeof why, _TRUNCATE, "Simulation Art %d", k);
    }
    g_lst_rt_sim = keep;
    if (!why[0] && keep < 0 && !lst_under_wine() && lst_runtime_kind() != LST_RT_WINDOWS) strcpy_s(why, sizeof why, "Windows");
    if (why[0]) {
        printf("FAIL W866 launcher alone / runtime kind: %s\n", why);
        (*fail)++;
    } else {
        printf("PASS W866 launcher alone / runtime kind (Flatpak document portal paths, built-in English text per "
               "runtime with Steam steps under plain Wine/Flatpak, ASCII, simulation)\n");
        (*pass)++;
    }
}
/* ------------------------------------------------------------------ Selbsttest */
/* Testprozess (Steelbound.exe --w713-child <logs> <modus> <schritt>): schreibt start_game.txt bis vor <schritt>,
 * beginnt ihn und - hang: wartet (der Test beendet ihn per eigener PID), exit: endet mit 7, recover: geht nach
 * 2,5 s weiter. Nur im Selbsttest-Build. */
int lst_child_main(int argc, char **argv)
{
    wchar_t p[LS_P];
    int step, i;
    const char *mode;
    if (argc < 5) return 90;
    mode = argv[3];
    step = sb_ms_from_name(argv[4]);
    if (!step || !ms_path(argv[2], SB_MS_FILE_GAME, p, LS_P) || !sb_ms_open(p, SB_MSR_GAME, 0)) return 91;
    sb_ms_compat("win", 1);
    for (i = SB_MS_LOADER; i < step; i++) sb_ms_mark(i, i == SB_MS_NET ? SB_MSS_SKIP : SB_MSS_OK, 0);
    sb_ms_begin(step);
    if (strcmp(mode, "exit") == 0) {
        sb_ms_mark(step, SB_MSS_FAIL, 0x887A0004u);
        ExitProcess(7);
    }
    if (strcmp(mode, "recover") == 0) {
        Sleep(2500);
        sb_ms_mark(step, SB_MSS_OK, 0);
    }
    for (;;) Sleep(1000); /* haengt (der Test beendet den Prozess) */
}

static int child_start(const char *logs, const char *mode, const char *step, PROCESS_INFORMATION *pi)
{
    wchar_t exe[LS_P], cmd[2 * LS_P], wl[LS_P], wm[32], ws[32];
    STARTUPINFOW si;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    GetModuleFileNameW(NULL, exe, LS_P);
    u8_to_w(logs, wl, LS_P);
    u8_to_w(mode, wm, 32);
    u8_to_w(step, ws, 32);
    _snwprintf_s(cmd, 2 * LS_P, _TRUNCATE, L"\"%s\" --w713-child \"%s\" %s %s", exe, wl, wm, ws);
    return CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, pi) != 0;
}

static void rm_dir(const char *dir)
{
    char pat[LS_P];
    u8_find_t fd;
    wchar_t w[LS_P];
    _snprintf_s(pat, sizeof pat, _TRUNCATE, "%s\\*", dir);
    if (u8_find_first(pat, &fd)) {
        do {
            char q[LS_P];
            if (strcmp(fd.name, ".") == 0 || strcmp(fd.name, "..") == 0) continue;
            _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\%s", dir, fd.name);
            if (fd.attr & FILE_ATTRIBUTE_DIRECTORY) rm_dir(q);
            else u8_DeleteFile(q);
        } while (u8_find_next(&fd));
        u8_find_close(&fd);
    }
    if (u8_to_w(dir, w, LS_P)) RemoveDirectoryW(w);
}

static int file_has(const char *crash, const char *name, const char *file, const char *needle)
{
    char p[LS_P], b[20000];
    FILE *f = NULL;
    size_t n;
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s\\%s", crash, name, file);
    if (u8_fopen_s(&f, p, "rb") != 0 || !f) return 0;
    n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    return !needle || strstr(b, needle) != NULL;
}

/* Launcher-Datei wie nach einem echten Start (Kindprozess pid/ctime) */
static void fake_launcher(const char *logs, unsigned long pid, unsigned long long ct, int end)
{
    wchar_t p[LS_P];
    sb_ms_state l;
    sb_ms_init(&l, SB_MSR_LAUNCHER);
    l.pid = GetCurrentProcessId();
    l.child_pid = pid;
    l.child_ctime = ct;
    l.end = end;
    sb_ms_set(&l, SB_MS_LAUNCHER, SB_MSS_OK, 0, 5);
    sb_ms_set(&l, SB_MS_SETTINGS, SB_MSS_OK, 0, 6);
    sb_ms_set(&l, SB_MS_GAMEDATA, SB_MSS_OK, 0, 7);
    sb_ms_set(&l, SB_MS_SPAWN, SB_MSS_OK, 0, 9);
    ms_path(logs, SB_MS_FILE_LAUNCHER, p, LS_P);
    sb_ms_write_file(p, &l);
}

static void fake_game(const char *logs, unsigned long pid, int stop, int fail)
{
    wchar_t p[LS_P];
    sb_ms_state g;
    int i;
    sb_ms_init(&g, SB_MSR_GAME);
    g.pid = pid;
    strcpy_s(g.cmp, sizeof g.cmp, "proton9.0");
    g.dxvk = 2;
    for (i = SB_MS_LOADER; i < SB_MS_N && i != stop; i++) sb_ms_set(&g, i, i == SB_MS_NET ? SB_MSS_SKIP : SB_MSS_OK, 0, 20u + 10u * (unsigned)i);
    if (stop && fail) sb_ms_set(&g, stop, SB_MSS_FAIL, 0x887A0004u, 400);
    ms_path(logs, SB_MS_FILE_GAME, p, LS_P);
    sb_ms_write_file(p, &g);
}

void lst_selftest(int *pass, int *fail)
{
    char tmp[LS_P], root[LS_P], logs[LS_P], crash[LS_P], data[LS_P], client[LS_P], nm[64], why[400] = "", st[32];
    int ok = 1, k, r, ms = 0, gm = 0;
    lst_watch_t w;
    ld_exit_t x;
    sb_crash_ent_t e;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(root, sizeof root, _TRUNCATE, "%sw713_lst_%lu", tmp, GetCurrentProcessId());
    rm_dir(root);
    _snprintf_s(data, sizeof data, _TRUNCATE, "%s\\data", root);
    _snprintf_s(logs, sizeof logs, _TRUNCATE, "%s\\logs", data);
    _snprintf_s(crash, sizeof crash, _TRUNCATE, "%s\\crash", data);
    _snprintf_s(client, sizeof client, _TRUNCATE, "%s\\client", root);
    lcfg_mkdir_p(logs);
    lcfg_mkdir_p(crash);
    lcfg_mkdir_p(client);
    memset(&x, 0, sizeof x);
    { /* a) gamedata-Code: vorhanden, fehlt, Ordner, Schreibweise */
        FILE *f = NULL;
        char img[LS_P], q[LS_P];
        _snprintf_s(img, sizeof img, _TRUNCATE, "%s\\W713Img.iso", root);
        if (u8_fopen_s(&f, img, "wb") == 0 && f) { fputs("x", f); fclose(f); }
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\w713img.ISO", root);
        if (lst_gamedata_code(img) != 0 || lst_gamedata_code(q) != SB_MSG_CASE ||
            !(lst_gamedata_code(root) & SB_MSG_FOLDER) || lst_gamedata_code("") != SB_MSG_MISSING) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "gamedata %u/%u/%u", lst_gamedata_code(img), lst_gamedata_code(q),
                        lst_gamedata_code(root));
        }
    }
    /* b) simulierte Abbrueche je Meilenstein (Exitcode bekannt): Startbericht mit start_step, Menue = keiner */
    for (k = SB_MS_LOADER; ok && k <= SB_MS_MENU + 1; k++) {
        int stop = k <= SB_MS_MENU ? k : 0;
        fake_launcher(logs, 4242, 0, 0);
        fake_game(logs, 4242, stop, 0);
        lst_watch_begin(&w, client, logs, crash, data, NULL, 0);
        w.pid = 4242;
        r = lst_watch_end(&w, 0xC0000005ul, &x, nm, sizeof nm, &ms);
        if (stop == 0) {
            if (r != 0 || ms != SB_MS_MENU) { ok = 0; _snprintf_s(why, sizeof why, _TRUNCATE, "Menue erreicht: r=%d", r); }
            break;
        }
        ld_crash_start_step(crash, nm, st, sizeof st);
        if (r != 1 || ms != k || strcmp(st, sb_ms_name(k)) != 0 || !file_has(crash, nm, "info.txt", "start_fail") ||
            !file_has(crash, nm, "info.txt", "exit code 0xC0000005") || !file_has(crash, nm, "start_game.txt", "SBMS1") ||
            !file_has(crash, nm, "info.txt", "game compat: proton9.0, DXVK yes") ||
            file_has(crash, nm, "info.txt", tmp) || !file_has(crash, nm, "status.txt", "fatal")) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Abbruch vor %s: r=%d ms=%d step='%s' '%s'", sb_ms_name(k), r, ms, st, nm);
        }
    }
    if (ok) { /* geordnetes Ende vor dem Menue (0) und Startfehler mit eigener Meldung (5): kein Bericht */
        fake_launcher(logs, 4243, 0, 0);
        fake_game(logs, 4243, SB_MS_FRAME, 0);
        lst_watch_begin(&w, client, logs, crash, data, NULL, 0);
        w.pid = 4243;
        if (lst_watch_end(&w, 0, &x, nm, sizeof nm, &ms) != 0 || lst_watch_end(&w, 5, &x, nm, sizeof nm, &ms) != 0) {
            ok = 0;
            strcpy_s(why, sizeof why, "geordnetes Ende schrieb einen Startbericht");
        }
    }
    if (ok) { /* fremde/alte Spiel-Datei (andere PID) zaehlt nicht: Halt beim Loader */
        fake_launcher(logs, 4244, 0, 0);
        fake_game(logs, 999, 0, 0);
        lst_watch_begin(&w, client, logs, crash, data, NULL, 0);
        w.pid = 4244;
        r = lst_watch_end(&w, 14, &x, nm, sizeof nm, &ms);
        if (r != 1 || ms != SB_MS_LOADER || !file_has(crash, nm, "info.txt", "sb_emu.dll could not be loaded")) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "alte Spiel-Datei: r=%d ms=%d", r, ms);
        }
    }
    if (ok) { /* c) Abschuss: echter Testprozess beginnt "memory" und haengt, Test beendet ihn per eigener PID */
        PROCESS_INFORMATION pi;
        int i;
        if (!child_start(logs, "hang", "memory", &pi)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Testprozess nicht startbar");
        } else {
            fake_launcher(logs, pi.dwProcessId, sb_ms_proc_ctime(pi.hProcess), 0);
            lst_watch_begin(&w, client, logs, crash, data, pi.hProcess, 0);
            for (i = 0; i < 100 && !w.g.e[SB_MS_MEMORY].st; i++) { Sleep(30); lst_watch_tick(&w, &x); }
            TerminateProcess(pi.hProcess, 1); /* eigener Testprozess (PID aus CreateProcess) */
            WaitForSingleObject(pi.hProcess, 5000);
            r = lst_watch_end(&w, 1, &x, nm, sizeof nm, &ms);
            ld_crash_start_step(crash, nm, st, sizeof st);
            if (r != 1 || strcmp(st, "memory") != 0 || !file_has(crash, nm, "info.txt", "exit code 0x00000001")) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Abschuss: r=%d step='%s' (gelesen %d)", r, st, w.g.e[SB_MS_MEMORY].st);
            }
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    if (ok) { /* d) Haenger: Testprozess steht nach dem ersten Bild; Frist verkuerzt; Bericht + Minidump, Spiel laeuft weiter */
        PROCESS_INFORMATION pi;
        int i, t = 0;
        char hn[64];
        if (!child_start(logs, "hang", "menu", &pi)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Testprozess (Haenger) nicht startbar");
        } else {
            fake_launcher(logs, pi.dwProcessId, sb_ms_proc_ctime(pi.hProcess), 0);
            lst_watch_begin(&w, client, logs, crash, data, pi.hProcess, 0);
            w.ms_per_s = 25; /* Frist 90 s -> 2,25 s */
            for (i = 0; i < 120 && t != 1; i++) { Sleep(50); t = lst_watch_tick(&w, &x); }
            strcpy_s(hn, sizeof hn, w.hang_name);
            ld_crash_start_step(crash, hn, st, sizeof st);
            if (t != 1 || strcmp(st, "menu") != 0 || !file_has(crash, hn, "status.txt", "hang") ||
                !file_has(crash, hn, "info.txt", "the game was NOT closed") || !file_has(crash, hn, "hang.dmp", NULL) ||
                WaitForSingleObject(pi.hProcess, 0) != WAIT_TIMEOUT || !ld_crash_new(crash, &e) || strcmp(e.name, hn) != 0 ||
                e.kind != SB_CRASH_KIND_HANG) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Haenger: t=%d step='%s' name='%s' laeuft=%d", t, st, hn,
                            WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT);
            }
            TerminateProcess(pi.hProcess, 1); /* eigener Testprozess */
            WaitForSingleObject(pi.hProcess, 5000);
            if (ok && lst_watch_end(&w, 1, &x, nm, sizeof nm, &ms) != 0) { /* Bericht liegt: ld_exit_report traegt nach */
                ok = 0;
                strcpy_s(why, sizeof why, "Haenger: zweiter Bericht beim Ende");
            }
            if (ok) {
                ld_exit_t xe = x;
                xe.code = 1;
                r = ld_exit_report(client, crash, logs, data, "", &xe, nm, sizeof nm);
                if (r != 2 || strcmp(nm, hn) != 0 || !file_has(crash, hn, "exit.txt", "exit code: 0x00000001")) {
                    ok = 0;
                    _snprintf_s(why, sizeof why, _TRUNCATE, "Haenger: Ende nicht nachgetragen r=%d '%s'", r, nm);
                }
            }
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    if (ok) { /* e) Haenger erholt sich: recovered.txt, zaehlt nicht mehr */
        PROCESS_INFORMATION pi;
        int i, t = 0, rec = 0;
        char hn[64] = "";
        if (child_start(logs, "recover", "d3d11", &pi)) {
            fake_launcher(logs, pi.dwProcessId, sb_ms_proc_ctime(pi.hProcess), 0);
            lst_watch_begin(&w, client, logs, crash, data, pi.hProcess, 0);
            w.ms_per_s = 15; /* Frist 60 s -> 0,9 s */
            for (i = 0; i < 100 && !rec; i++) {
                Sleep(50);
                if (lst_watch_tick(&w, &x) == 1) strcpy_s(hn, sizeof hn, w.hang_name);
                if (hn[0] && w.hang_done && !w.hang_name[0]) rec = 1;
            }
            (void)t;
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 5000);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
        if (!rec || !file_has(crash, hn, "recovered.txt", "continued")) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "erholter Haenger: rec=%d '%s'", rec, hn);
        }
    }
    if (ok) { /* f) Rueckfall beim naechsten Start: Launcher war zu, Spiel endete bei d3d11 (Exitcode unbekannt) */
        PROCESS_INFORMATION pi;
        if (!child_start(logs, "exit", "d3d11", &pi)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Testprozess (exit) nicht startbar");
        } else {
            unsigned long long ct = sb_ms_proc_ctime(pi.hProcess);
            DWORD pid = pi.dwProcessId;
            WaitForSingleObject(pi.hProcess, 5000);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess); /* kein Handle mehr: Exitcode wirklich unbekannt */
            fake_launcher(logs, pid, ct, 0);
            r = lst_fallback(client, logs, crash, data, nm, sizeof nm, &ms, &gm);
            ld_crash_start_step(crash, nm, st, sizeof st);
            /* Exitcode: normal unbekannt; haelt ein fremder Prozess (Virenscanner, Prozessliste) das Prozessobjekt noch,
             * liest der Rueckfall ihn sauber aus (7) - beides richtig */
            if (r != 1 || ms != SB_MS_D3D11 || strcmp(st, "d3d11") != 0 || !file_has(crash, nm, "info.txt", "887A0004") ||
                !(file_has(crash, nm, "info.txt", "exit code unknown") ||
                  file_has(crash, nm, "info.txt", "exit code 0x00000007"))) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Rueckfall: r=%d ms=%d step='%s'", r, ms, st);
            } else if (lst_fallback(client, logs, crash, data, nm, sizeof nm, &ms, &gm) != 0) {
                ok = 0;
                strcpy_s(why, sizeof why, "Rueckfall doppelt");
            }
        }
    }
    if (ok) { /* g) Rueckfall, aber das Spiel laeuft noch: nichts auswerten, Datei bleibt */
        PROCESS_INFORMATION pi;
        wchar_t lp[LS_P];
        sb_ms_state l2;
        if (child_start(logs, "hang", "menu", &pi)) {
            int i;
            fake_launcher(logs, pi.dwProcessId, sb_ms_proc_ctime(pi.hProcess), 0);
            for (i = 0; i < 50; i++) { /* warten, bis der Testprozess seine Datei hat */
                sb_ms_state g2;
                if (read_game(logs, pi.dwProcessId, 0, &g2)) break;
                Sleep(20);
            }
            r = lst_fallback(client, logs, crash, data, nm, sizeof nm, &ms, &gm);
            ms_path(logs, SB_MS_FILE_LAUNCHER, lp, LS_P);
            if (r != 0 || sb_ms_read(lp, &l2) != 1 || l2.end != 0) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Rueckfall bei laufendem Spiel: r=%d end=%d", r, l2.end);
            }
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 5000);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    if (ok) { /* h) Launcher-Datei ueber den Schreiber: launcher/settings/gamedata/spawn */
        wchar_t lp[LS_P];
        sb_ms_state l2;
        lst_launch_begin(logs, 1, root);
        lst_launch_spawned(0, 2, NULL);
        ms_path(logs, SB_MS_FILE_LAUNCHER, lp, LS_P);
        if (sb_ms_read(lp, &l2) != 1 || l2.e[SB_MS_GAMEDATA].code != SB_MSG_FOLDER || l2.e[SB_MS_SPAWN].st != SB_MSS_FAIL ||
            l2.e[SB_MS_SPAWN].code != 2 || l2.end != 2 || l2.game != 1) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Launcher-Datei: gamedata=0x%X spawn=%d end=%d", l2.e[SB_MS_GAMEDATA].code,
                        l2.e[SB_MS_SPAWN].st, l2.end);
        }
        sb_ms_close();
    }
    if (ok) { /* i) Client-Suche: eingebauter absoluter Buildpfad gilt unter Wine nicht; Bericht nennt Arten, keine Pfade */
        char rep[400], cdir[LS_P];
        int hl = 0;
        lcfg_find_client_dir(root, cdir, sizeof cdir, &hl);
        lcfg_client_dir_report(rep, sizeof rep);
        if (!lcfg_build_dir_applicable("D:\\x", 0) ||
            lcfg_build_dir_applicable("E:/y", 1) ||
            lcfg_build_dir_applicable("D:\\x", 1) || !lcfg_build_dir_applicable("relative/dir", 1) ||
            (hl ? lcfg_client_dir_kind() == LCFG_CD_OVERRIDE : lcfg_client_dir_kind() != LCFG_CD_OVERRIDE) ||
            !strstr(rep, "--client-dir=no sb_ldr.exe") || strstr(rep, root) || strstr(rep, tmp)) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Client-Suche: '%s'", rep);
        }
    }
    rm_dir(root);
    if (ok) {
        printf("PASS W713 start diagnosis (gamedata codes, simulated abort per milestone, orderly end, stale game file, "
               "kill of a test process, start hang with minidump while the game keeps running, recovered hang, fallback "
               "on the next start, still running game untouched, launcher milestone file)\n");
        (*pass)++;
    } else {
        printf("FAIL W713 start diagnosis: %s\n", why);
        (*fail)++;
    }
}
