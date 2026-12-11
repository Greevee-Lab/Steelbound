/* launcher_gui_test_w755.c - W755 LINUX-SETUP: GUI-Selbsttest (Fall 75i) fuer den Einrichtungsassistenten. Laeuft im
 * offenen Test-Fenster (ausserhalb des Bildschirms, ohne Fokus), nur Fixtures: das Linux-Dateisystem ist ein Ordner
 * im eigenen TEMP (g_lxs_sim_root), Laufzeit und Bridge-Antwort sind vorgetaeuscht. Nie ein Prozess (Befehle werden
 * nur gemerkt), nie die echte Zwischenablage, nie ein Browser, nie ein Fenster (Dialoge antworten per g_dlg_auto).
 *  1 Befehle: Windows-Quoting rund ueber CommandLineToArgvW (Leerzeichen, ", Backslashes, ', $), Steuerzeichen
 *    abgelehnt; Bridge-Befehl; pkexec-Befehl zerfaellt in genau 4 Argumente, Skript fest (Regel eingebaut, kein
 *    Nutzerpfad); eingebauter Hash/Groesse plausibel
 *  2 Dateipruefung: gleich / ein Byte anders / andere Groesse / fehlt
 *  3 reines Wine, alles da (Controller an xpad, Bridge aus): Ampeln, "Start now", Layout passt (EN/DE, auch in
 *    1024x728), Zeichnung (Ampelfarben), Tasten/Treffer
 *  4 Start: Zustimmung abgelehnt -> nichts; zugestimmt -> genau der feste Befehl; Bridge laeuft -> nichts;
 *    veraenderte Datei -> kein Start, kein Knopf
 *  5 Option "Start the SBC bridge with Steelbound": abgelehnt bleibt aus, zugestimmt -> launcher_ui.cfg, aus ohne
 *    Rueckfrage; lxs_autostart startet im Test nie
 *  6 udev: Zugriff verweigert -> "Set up..." (pkexec), abgelehnt -> nichts, zugestimmt -> fester pkexec-Befehl;
 *    ohne pkexec -> Befehl in die (Test-)Zwischenablage
 *  7 Proton im Container: Host unter /run/host geprueft, kein Start, kein pkexec, Option gesperrt, "Copy launch
 *    option" -> Steam-Startoption
 *  8 fehlende Teile: leeres System -> rot/grau, kein Start; Hilfe-Links; Zusammenfassung ohne Pfade; lxw_open im
 *    Test ohne Fenster */
#include "launcher_gui_int.h"
#include "launcher_start.h"
#include "sb_sha256.h"
#include "lx_bundle.h"
#include <shellapi.h>

static wchar_t s_root[MAX_PATH];
static wchar_t s_base[MAX_PATH];

static int w755_mkfile(const char *unix_path, const char *content)
{
    wchar_t w[1200], *s;
    FILE *f = NULL;
    if (!lxs_map(unix_path, w, 1200)) {
        return 0;
    }
    for (s = w + wcslen(s_base) + 1; *s; s++) { /* mkdir -p below the fixture base */
        if (*s == L'\\') {
            *s = L'\0';
            CreateDirectoryW(w, NULL);
            *s = L'\\';
        }
    }
    if (!content) {
        return CreateDirectoryW(w, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
    }
    if (_wfopen_s(&f, w, L"wb") != 0 || !f) {
        return 0;
    }
    fputs(content, f);
    fclose(f);
    return 1;
}

static void w755_rmtree(const wchar_t *dir)
{
    wchar_t pat[1200], p[1200];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    _snwprintf_s(pat, 1200, _TRUNCATE, L"%ls\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) {
                continue;
            }
            _snwprintf_s(p, 1200, _TRUNCATE, L"%ls\\%ls", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                w755_rmtree(p);
            } else {
                DeleteFileW(p);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}

/* neues, leeres Fixture-System */
static void w755_fresh(void)
{
    w755_rmtree(s_root);
    CreateDirectoryW(s_base, NULL);
    CreateDirectoryW(s_root, NULL);
}

static void w755_full_system(void)
{
    w755_mkfile("/usr/bin/python3", "elf");
    w755_mkfile("/usr/lib/x86_64-linux-gnu/libusb-1.0.so.0", "elf");
    w755_mkfile("/etc/udev/rules.d/60-steel-battalion-controller.rules", LX_UDEV_RULE "\n");
    w755_mkfile("/usr/bin/pkexec", "elf");
    w755_mkfile("/sys/bus/usb/devices/usb1/idVendor", "1d6b\n");
    w755_mkfile("/sys/bus/usb/devices/usb1/idProduct", "0002\n");
    w755_mkfile("/sys/bus/usb/devices/1-2.1/idVendor", "045e\n"); /* another device first */
    w755_mkfile("/sys/bus/usb/devices/1-2.1/idProduct", "028e\n");
    w755_mkfile("/sys/bus/usb/devices/1-2/idVendor", "0a7b\n");
    w755_mkfile("/sys/bus/usb/devices/1-2/idProduct", "d000\n");
    w755_mkfile("/sys/bus/usb/devices/1-2/busnum", "1\n");
    w755_mkfile("/sys/bus/usb/devices/1-2/devnum", "5\n");
    w755_mkfile("/proc/bus/input/devices",
                "I: Bus=0011 Vendor=0001 Product=0001 Version=ab41\n"
                "N: Name=\"AT Translated Set 2 keyboard\"\n\n"
                "I: Bus=0003 Vendor=0a7b Product=d000 Version=0110\n"
                "N: Name=\"Generic X-Box pad\"\nH: Handlers=event7 js0\n\n");
    w755_mkfile("/dev/bus/usb/001/005", "");
}

static const char kBridge[] = "#!/usr/bin/env python3\n# fixture bridge\nprint('hi')\n";
static char s_sha[65];
#define W755_UNIX "/home/pilot/Steel Bound/linux/sbc-bridge.py"
#define W755_CMD "/usr/bin/python3 -I '/home/pilot/Steel Bound/linux/sbc-bridge.py' --idle-exit"

static void w755_bridge_file(const char *content)
{
    w755_mkfile("/opt/sb/linux/sbc-bridge.py", content);
}

static int w755_argv_eq(const char *win, const char *const *want, int n)
{
    wchar_t *w = u8_wdup(win), **av;
    int ac = 0, i, ok;
    char a[2400];
    if (!w) {
        return 0;
    }
    av = CommandLineToArgvW(w, &ac);
    free(w);
    if (!av) {
        return 0;
    }
    ok = ac == n;
    for (i = 0; ok && i < n; i++) {
        WideCharToMultiByte(CP_UTF8, 0, av[i], -1, a, sizeof a, NULL, NULL);
        ok = strcmp(a, want[i]) == 0;
    }
    LocalFree(av);
    return ok;
}

static void w755_cmds(char *why, size_t cap)
{
    static const char *const tricky[] = { "a b", "q\"x", "back\\", "x\\\"y", "it's $HOME `id`", "", "c:\\a b\\",
                                          "/home/pilot/Steel Bound/it's/linux/sbc-bridge.py" };
    char q[400], win[2400], sh[2400];
    int i;
    for (i = 0; i < (int)(sizeof tricky / sizeof tricky[0]) && !why[0]; i++) {
        const char *want[2];
        char line[500];
        if (lxs_win_quote(tricky[i], q, sizeof q) != 0) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 1 quote %d abgelehnt", i);
            break;
        }
        _snprintf_s(line, sizeof line, _TRUNCATE, "prog %s", q);
        want[0] = "prog";
        want[1] = tricky[i];
        if (!w755_argv_eq(line, want, 2)) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 1 quote %d rund '%s'", i, q);
        }
    }
    if (!why[0] && (lxs_win_quote("a\nb", q, sizeof q) != -1 || lxs_win_quote("a\x7f", q, sizeof q) != -1 ||
                    lxs_win_quote("abcdef", q, 6) != -1)) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 1 Steuerzeichen/Puffer nicht abgelehnt");
    }
    if (!why[0]) {
        const char *a[3] = { "-I", W755_UNIX, "--idle-exit" };
        const char *want[4] = { "/usr/bin/python3", "-I", W755_UNIX, "--idle-exit" };
        if (lxs_build_cmd("/usr/bin/python3", a, 3, win, sizeof win, sh, sizeof sh) != 0 || strcmp(sh, W755_CMD) != 0 ||
            !w755_argv_eq(win, want, 4)) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 1 Bridge-Befehl '%s'", sh);
        } else if (lxs_build_cmd("python3", a, 3, win, sizeof win, sh, sizeof sh) != -1) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 1 relatives Programm nicht abgelehnt");
        }
    }
    if (!why[0]) {
        /* pkexec: 4 arguments, fixed script with the built-in rule, no path from the user's folder */
        const char *a[3];
        const char *want[4];
        char script[1200];
        _snprintf_s(script, sizeof script, _TRUNCATE,
                    "printf '%%s\\n' '%s' > /etc/udev/rules.d/60-steel-battalion-controller.rules && udevadm control "
                    "--reload-rules && udevadm trigger --subsystem-match=usb --attr-match=idVendor=0a7b",
                    LX_UDEV_RULE);
        a[0] = "/bin/sh";
        a[1] = "-c";
        a[2] = script;
        want[0] = "/usr/bin/pkexec";
        want[1] = "/bin/sh";
        want[2] = "-c";
        want[3] = script;
        if (lxs_build_cmd("/usr/bin/pkexec", a, 3, win, sizeof win, sh, sizeof sh) != 0 || !w755_argv_eq(win, want, 4)) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 1 pkexec-Befehl '%.200s'", win);
        } else if (!strstr(LX_UDEV_RULE, "ATTR{idVendor}==\"0a7b\"") || !strstr(LX_UDEV_RULE, "ATTR{idProduct}==\"d000\"") ||
                   !strstr(LX_UDEV_RULE, "TAG+=\"uaccess\"") || strchr(LX_UDEV_RULE, '\'') ||
                   strstr(LX_UDEV_RULE, "RUN") || strstr(LX_UDEV_RULE, "PROGRAM")) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 1 eingebaute Regel '%s'", LX_UDEV_RULE);
        } else if (strlen(LX_BRIDGE_SHA256) != 64 || LX_BRIDGE_SIZE < 4000 || LX_BRIDGE_SIZE > 1024 * 1024) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 1 eingebauter Hash/Groesse (%d)", (int)LX_BRIDGE_SIZE);
        }
    }
}

static void w755_probe(lxs_t *r)
{
    lxs_probe(r);
}

static int w755_px_near(const canvas_t *c, int x, int y, COLORREF want)
{
    uint32_t p;
    int dr, dg, db;
    if (x < 0 || y < 0 || x >= c->w || y >= c->h || !c->px) {
        return 0;
    }
    p = c->px[(size_t)y * c->w + x];
    dr = (int)((p >> 16) & 255) - GetRValue(want);
    dg = (int)((p >> 8) & 255) - GetGValue(want);
    db = (int)(p & 255) - GetBValue(want);
    return dr * dr + dg * dg + db * db < 40 * 40;
}

static void w755_full(char *why, size_t cap)
{
    lxw_t d;
    static const int want[LXS_N] = { LXS_OK, LXS_OK, LXS_OK, LXS_OK, LXS_OK, LXS_WARN, LXS_BAD };
    int i, li, avail_w, avail_h;
    MONITORINFO mi;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    avail_w = mi.rcWork.right - mi.rcWork.left;
    avail_h = mi.rcWork.bottom - mi.rcWork.top;
    if (g_lay_work_h > 0 && g_lay_work_h < avail_h) {
        avail_h = g_lay_work_h;
    }
    if (g_lay_work_w > 0 && g_lay_work_w < avail_w) {
        avail_w = g_lay_work_w;
    }
    memset(&d, 0, sizeof d);
    w755_probe(&d.s);
    for (i = 0; i < LXS_N && !why[0]; i++) {
        if (d.s.st[i] != want[i]) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 3 Zeile %d Ampel %d statt %d (%s)", i, d.s.st[i], want[i],
                        d.s.key[i] ? d.s.key[i] : "-");
        }
    }
    if (!why[0] && (d.s.proton || d.s.container || d.s.file != 1 || strcmp(d.s.python, "/usr/bin/python3") != 0 ||
                    !d.s.libusb || !d.s.rule || !d.s.pkexec || !d.s.dev_found || d.s.dev_access != 1 || !d.s.xpad ||
                    d.s.running || !d.s.can_start || strcmp(d.s.key[LXS_DEVICE], "gui.lxs_dev_xpad") != 0)) {
        char s[700];
        lxs_summary(&d.s, s, sizeof s);
        _snprintf_s(why, cap, _TRUNCATE, "W755 3 Zustand %s", s);
    }
    for (li = 0; li < 2 && !why[0]; li++) {
        canvas_t c;
        int k, ib;
        sb_lang_set(li ? "de" : "en");
        d.focus = -1;
        if (lxw_layout(&d, 0) != 0 || !d.fits) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 3 %s Layout", li ? "de" : "en");
            break;
        }
        ib = lxw_find(&d, LXW_ACT0 + LXS_BRIDGE);
        if (ib < 0 || strcmp(d.it[ib].label, LT("gui.lxs_b_start")) != 0 || lxw_find(&d, LXW_ACT0 + LXS_ACCESS) >= 0 ||
            lxw_find(&d, LXW_CHECK) < 0 || d.it[lxw_find(&d, LXW_CHECK)].kind != LXW_K_CHECK) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 3 %s Knoepfe (Start/kein Setup/Option)", li ? "de" : "en");
            break;
        }
        if (d.w > avail_w || d.h > avail_h - SX(16)) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 3 %s Dialog %dx%d passt nicht in %dx%d", li ? "de" : "en", d.w, d.h,
                        avail_w, avail_h);
            break;
        }
        for (k = 0; k < LXS_N; k++) {
            if (d.row_h[k] > SX(64) || d.det_w[k] < SX(250)) {
                _snprintf_s(why, cap, _TRUNCATE, "W755 3 %s Zeile %d zu hoch/schmal (%d/%d)", li ? "de" : "en", k,
                            d.row_h[k], d.det_w[k]);
                break;
            }
        }
        for (k = 0; k < d.n && !why[0]; k++) { /* buttons: label fits, inside the dialog, no overlap */
            const lxw_item_t *it = &d.it[k];
            int j, tw = 0;
            if (it->x < 0 || it->y < 0 || it->x + it->w > d.w || it->y + it->h > d.h) {
                _snprintf_s(why, cap, _TRUNCATE, "W755 3 %s Element %d ausserhalb", li ? "de" : "en", it->id);
            }
            if (it->kind == LXW_K_BTN || it->kind == LXW_K_ACCENT) {
                HDC dc = GetDC(NULL);
                wchar_t *wt = u8_wdup(it->label);
                SIZE sz = { 0, 0 };
                SelectObject(dc, g_f[F_SEMI]);
                if (wt) {
                    GetTextExtentPoint32W(dc, wt, (int)wcslen(wt), &sz);
                    free(wt);
                }
                ReleaseDC(NULL, dc);
                tw = sz.cx;
                if (tw > it->w - SX(12)) {
                    _snprintf_s(why, cap, _TRUNCATE, "W755 3 %s Knopf '%s' zu schmal", li ? "de" : "en", it->label);
                }
            }
            for (j = k + 1; j < d.n && !why[0]; j++) {
                const lxw_item_t *o = &d.it[j];
                if (it->x < o->x + o->w && o->x < it->x + it->w && it->y < o->y + o->h && o->y < it->y + it->h) {
                    _snprintf_s(why, cap, _TRUNCATE, "W755 3 %s Elemente %d/%d ueberlappen", li ? "de" : "en", it->id,
                                o->id);
                }
            }
        }
        if (why[0]) {
            break;
        }
        memset(&c, 0, sizeof c);
        if (!cv_make(&c, d.w, d.h)) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 3 Zeichenflaeche");
            break;
        }
        lxw_paint(&c, &d, 0, 0);
        GdiFlush();
        {
            int dx = SX(24) + SX(6);
            int ok0 = w755_px_near(&c, dx, d.row_y[LXS_RUNTIME] + d.row_h[LXS_RUNTIME] / 2, C_OK);
            int ok5 = w755_px_near(&c, dx, d.row_y[LXS_DEVICE] + d.row_h[LXS_DEVICE] / 2, C_WARN);
            int ok6 = w755_px_near(&c, dx, d.row_y[LXS_BRIDGE] + d.row_h[LXS_BRIDGE] / 2, C_ERR);
            if (!ok0 || !ok5 || !ok6) {
                _snprintf_s(why, cap, _TRUNCATE, "W755 3 %s Ampelfarben %d/%d/%d", li ? "de" : "en", ok0, ok5, ok6);
            }
        }
        cv_free(&c);
        /* keys + hits: Esc closes, Tab moves only over usable items, click on Close */
        {
            int ic = lxw_find(&d, LXW_CLOSE), f0, steps, usable;
            const lxw_item_t *cl = &d.it[ic];
            if (lxw_key(&d, VK_ESCAPE, 0) != LXW_CLOSE || d.it[d.focus].id != LXW_CLOSE ||
                lxw_key(&d, VK_RETURN, 0) != LXW_CLOSE || lxw_hit(&d, cl->x + cl->w / 2, cl->y + cl->h / 2) != ic ||
                lxw_hit(&d, 2, 2) != -1) {
                _snprintf_s(why, cap, _TRUNCATE, "W755 3 Tasten/Treffer Close");
                break;
            }
            f0 = d.focus;
            for (steps = 0, usable = 0; steps < d.n; steps++) {
                usable += d.it[steps].kind != LXW_K_NONE;
            }
            for (steps = 0; steps < usable; steps++) {
                lxw_key(&d, VK_TAB, 0);
                if (d.it[d.focus].kind == LXW_K_NONE) {
                    _snprintf_s(why, cap, _TRUNCATE, "W755 3 Tab auf gesperrtes Element");
                    break;
                }
            }
            if (!why[0] && d.focus != f0) {
                _snprintf_s(why, cap, _TRUNCATE, "W755 3 Tab-Runde endet nicht am Start");
            }
        }
    }
    sb_lang_set("en");
}

static void w755_start(char *why, size_t cap)
{
    lxw_t d;
    int n0;
    memset(&d, 0, sizeof d);
    w755_probe(&d.s);
    lxw_layout(&d, 0);
    n0 = g_lxs_exec_count;
    g_dlg_auto = IDNO;
    g_lxs_dlg_text[0] = '\0';
    lxw_activate(&d, NULL, LXW_ACT0 + LXS_BRIDGE);
    if (g_lxs_exec_count != n0 || strcmp(d.msg, LT("gui.lxs_s_refused")) != 0 || !strstr(g_lxs_dlg_text, W755_CMD)) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 4 abgelehnt: exec %d->%d msg '%s'", n0, g_lxs_exec_count, d.msg);
        return;
    }
    g_dlg_auto = IDYES;
    g_lxs_last_exec[0] = '\0';
    lxw_activate(&d, NULL, LXW_ACT0 + LXS_BRIDGE);
    if (g_lxs_exec_count != n0 + 1 || strcmp(g_lxs_last_exec, W755_CMD) != 0 ||
        strcmp(d.msg, LT("gui.lxs_s_started")) != 0 || d.refresh <= 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 4 zugestimmt: exec %d '%s' msg '%s'", g_lxs_exec_count - n0,
                    g_lxs_last_exec, d.msg);
        return;
    }
    /* bridge already running (no controller): nothing is started, no Start button */
    g_lxs_sim_br_rc = SBC_ERR_NODEVICE;
    g_lxs_sim_br_state = SBC_BST_NO_CTRL;
    lxw_activate(&d, NULL, LXW_ACT0 + LXS_BRIDGE);
    lxw_layout(&d, 0);
    if (g_lxs_exec_count != n0 + 1 || strcmp(d.msg, LT("gui.lxs_s_running")) != 0 || lxs_start_bridge() != 0 ||
        lxw_find(&d, LXW_ACT0 + LXS_BRIDGE) >= 0 || d.s.st[LXS_BRIDGE] != LXS_WARN || d.s.st[LXS_DEVICE] != LXS_OK) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 4 Bridge laeuft: exec %d msg '%s'", g_lxs_exec_count - n0, d.msg);
        return;
    }
    g_lxs_sim_br_rc = SBC_ERR_NODEVICE;
    g_lxs_sim_br_state = SBC_BST_NO_ANSWER;
    /* changed file: never started */
    w755_bridge_file("#!/usr/bin/env python3\n# fixture bridge\nprint('HI')\n");
    w755_probe(&d.s);
    lxw_layout(&d, 0);
    if (d.s.file != 2 || d.s.st[LXS_FILE] != LXS_BAD || d.s.can_start || lxw_find(&d, LXW_ACT0 + LXS_BRIDGE) >= 0 ||
        lxs_start_bridge() != 0 || g_lxs_exec_count != n0 + 1) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 4 veraenderte Datei: file %d can_start %d", d.s.file, d.s.can_start);
    }
    g_dlg_auto = IDYES;
    lxw_activate(&d, NULL, LXW_ACT0 + LXS_BRIDGE); /* even if called anyway */
    if (!why[0] && (g_lxs_exec_count != n0 + 1 || strcmp(d.msg, LT("gui.lxs_s_cannot")) != 0)) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 4 veraenderte Datei per Aufruf gestartet");
    }
    w755_bridge_file(kBridge);
    g_dlg_auto = 0;
}

static void w755_option(char *why, size_t cap)
{
    lxw_t d;
    char v[16];
    int n0 = g_lxs_exec_count;
    memset(&d, 0, sizeof d);
    w755_probe(&d.s);
    lxw_layout(&d, 0);
    g_lx_autostart = 0;
    g_dlg_auto = IDNO;
    lxw_activate(&d, NULL, LXW_CHECK);
    if (g_lx_autostart || strcmp(d.msg, LT("gui.lxs_s_refused")) != 0 || !strstr(g_lxs_dlg_text, W755_CMD)) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 5 Option abgelehnt: an=%d", g_lx_autostart);
        return;
    }
    g_dlg_auto = IDYES;
    lxw_activate(&d, NULL, LXW_CHECK);
    ui_cfg_load_str(g_client_dir, "lx_bridge_start", v, sizeof v);
    if (!g_lx_autostart || strcmp(v, "1") != 0 || ui_cfg_load_key(g_client_dir, "lx_bridge_start", 0) != 1 ||
        g_lxs_exec_count != n0 + 1 || strcmp(g_lxs_last_exec, W755_CMD) != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 5 Option zugestimmt: an=%d cfg '%s' exec %d", g_lx_autostart, v,
                    g_lxs_exec_count - n0);
        return;
    }
    {
        char det[600];
        lxw_detail(&d.s, LXS_BRIDGE, det, sizeof det);
        if (!strstr(det, LT("gui.lxs_br_auto_on"))) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 5 Hinweis 'startet mit dem Launcher' fehlt");
            return;
        }
    }
    lxs_autostart(); /* test mode: never starts */
    g_dlg_auto = IDNO; /* turning it off needs no question */
    lxw_activate(&d, NULL, LXW_CHECK);
    ui_cfg_load_str(g_client_dir, "lx_bridge_start", v, sizeof v);
    if (g_lx_autostart || v[0] || g_lxs_exec_count != n0 + 1 || strcmp(d.msg, LT("gui.lxs_s_auto_off")) != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 5 Option aus: an=%d cfg '%s' exec %d", g_lx_autostart, v,
                    g_lxs_exec_count - n0);
    }
    g_dlg_auto = 0;
}

static void w755_udev(char *why, size_t cap)
{
    lxw_t d;
    wchar_t w[1200];
    int n0 = g_lxs_exec_count, ia;
    /* no rule, node not openable (a directory: ERROR_ACCESS_DENIED like a node without permission) */
    lxs_map("/etc/udev/rules.d/60-steel-battalion-controller.rules", w, 1200);
    DeleteFileW(w);
    lxs_map("/dev/bus/usb/001/005", w, 1200);
    DeleteFileW(w);
    CreateDirectoryW(w, NULL);
    memset(&d, 0, sizeof d);
    w755_probe(&d.s);
    lxw_layout(&d, 0);
    ia = lxw_find(&d, LXW_ACT0 + LXS_ACCESS);
    if (d.s.rule || d.s.dev_access != 0 || d.s.st[LXS_ACCESS] != LXS_BAD ||
        strcmp(d.s.key[LXS_ACCESS], "gui.lxs_acc_denied") != 0 || ia < 0 ||
        strcmp(d.it[ia].label, LT("gui.lxs_b_setup")) != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 6 Zugriff verweigert: rule %d access %d st %d", d.s.rule, d.s.dev_access,
                    d.s.st[LXS_ACCESS]);
        return;
    }
    g_dlg_auto = IDNO;
    g_lxs_dlg_text[0] = '\0';
    lxw_activate(&d, NULL, LXW_ACT0 + LXS_ACCESS);
    if (g_lxs_exec_count != n0 || !strstr(g_lxs_dlg_text, LX_UDEV_RULE) ||
        !strstr(g_lxs_dlg_text, "/etc/udev/rules.d/60-steel-battalion-controller.rules") ||
        !strstr(g_lxs_dlg_text, "pkexec")) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 6 abgelehnt: exec %d, Text zeigt Regel/Ziel/pkexec nicht",
                    g_lxs_exec_count - n0);
        return;
    }
    g_dlg_auto = IDYES;
    lxw_activate(&d, NULL, LXW_ACT0 + LXS_ACCESS);
    if (g_lxs_exec_count != n0 + 1 || strncmp(g_lxs_last_exec, "/usr/bin/pkexec /bin/sh -c 'printf ", 35) != 0 ||
        !strstr(g_lxs_last_exec, "udevadm trigger --subsystem-match=usb --attr-match=idVendor=0a7b'") ||
        strstr(g_lxs_last_exec, "pilot") || strcmp(d.msg, LT("gui.lxs_s_pkexec")) != 0 || d.refresh <= 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 6 zugestimmt: '%.160s'", g_lxs_last_exec);
        return;
    }
    /* rule installed, but the node still refuses: replug */
    w755_mkfile("/etc/udev/rules.d/60-steel-battalion-controller.rules", LX_UDEV_RULE "\n");
    w755_probe(&d.s);
    if (d.s.st[LXS_ACCESS] != LXS_BAD || strcmp(d.s.key[LXS_ACCESS], "gui.lxs_acc_replug") != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 6 Regel da, Knoten zu: '%s'", d.s.key[LXS_ACCESS]);
        return;
    }
    /* without pkexec: command into the (test) clipboard, nothing started */
    lxs_map("/etc/udev/rules.d/60-steel-battalion-controller.rules", w, 1200);
    DeleteFileW(w);
    lxs_map("/usr/bin/pkexec", w, 1200);
    DeleteFileW(w);
    w755_probe(&d.s);
    lxw_layout(&d, 0);
    ia = lxw_find(&d, LXW_ACT0 + LXS_ACCESS);
    g_lx_clip[0] = '\0';
    if (ia >= 0) {
        lxw_activate(&d, NULL, LXW_ACT0 + LXS_ACCESS);
    }
    if (ia < 0 || strcmp(d.it[ia].label, LT("gui.lxs_b_copy_cmd")) != 0 || d.s.pkexec ||
        g_lxs_exec_count != n0 + 1 || !strstr(g_lx_clip, "sudo cp '/home/pilot/Steel Bound/linux/60-steel-battalion-controller.rules' "
                                         "/etc/udev/rules.d/") ||
        strcmp(d.msg, LT("gui.lxs_s_copied_udev")) != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 6 ohne pkexec: clip '%.120s'", g_lx_clip);
    }
    g_dlg_auto = 0;
}

static void w755_proton(char *why, size_t cap)
{
    lxw_t d;
    int n0 = g_lxs_exec_count, ib;
    w755_fresh();
    w755_bridge_file(kBridge);
    w755_mkfile("/usr/bin/python3", "elf"); /* the runtime's own python must not count */
    w755_mkfile("/run/host/usr/bin/python3", "elf");
    w755_mkfile("/run/host/usr/lib64/libusb-1.0.so.0", "elf");
    w755_mkfile("/run/host/usr/bin/pkexec", "elf");
    w755_mkfile("/run/host/etc/udev/rules.d/60-steel-battalion-controller.rules", LX_UDEV_RULE "\n");
    g_lxs_sim_proton = 1;
    memset(&d, 0, sizeof d);
    w755_probe(&d.s);
    lxw_layout(&d, 0);
    ib = lxw_find(&d, LXW_ACT0 + LXS_BRIDGE);
    if (!d.s.proton || !d.s.container || strcmp(d.s.python, "/usr/bin/python3") != 0 || !d.s.libusb || !d.s.rule ||
        d.s.pkexec || d.s.can_start || d.s.st[LXS_RUNTIME] != LXS_OK ||
        strcmp(d.s.key[LXS_RUNTIME], "gui.lxs_rt_proton") != 0 ||
        strcmp(d.s.key[LXS_BRIDGE], "gui.lxs_br_none_steam") != 0 || ib < 0 ||
        strcmp(d.it[ib].label, LT("gui.lxs_b_copy_steam")) != 0 || d.it[lxw_find(&d, LXW_CHECK)].kind != LXW_K_NONE) {
        char s[700];
        lxs_summary(&d.s, s, sizeof s);
        _snprintf_s(why, cap, _TRUNCATE, "W755 7 Proton %s", s);
        g_lxs_sim_proton = 0;
        return;
    }
    /* host python missing -> red even though the container has one */
    {
        wchar_t w[1200];
        lxs_map("/run/host/usr/bin/python3", w, 1200);
        DeleteFileW(w);
        w755_probe(&d.s);
        if (d.s.st[LXS_PYTHON] != LXS_BAD) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 7 Container-Python zaehlt als Host-Python");
        }
    }
    g_lx_clip[0] = '\0';
    g_lx_autostart = 0;
    g_dlg_auto = IDYES;
    lxw_activate(&d, NULL, LXW_ACT0 + LXS_BRIDGE);
    lxw_activate(&d, NULL, LXW_CHECK);
    if (!why[0] && (strcmp(g_lx_clip, "python3 '" W755_UNIX "' --idle-exit & %command%") != 0 ||
                    g_lxs_exec_count != n0 || g_lx_autostart || lxs_start_bridge() != 0 ||
                    strcmp(d.msg, LT("gui.lxs_s_copied_steam")) != 0)) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 7 Proton-Aktion: clip '%.120s' exec %d auto %d", g_lx_clip,
                    g_lxs_exec_count - n0, g_lx_autostart);
    }
    /* Proton without the container (no /run/host): checked on the root, still no start */
    if (!why[0]) {
        w755_fresh();
        w755_bridge_file(kBridge);
        w755_mkfile("/usr/bin/python3", "elf");
        w755_probe(&d.s);
        if (!d.s.proton || d.s.container || d.s.st[LXS_PYTHON] != LXS_OK || d.s.can_start) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 7 Proton ohne Container");
        }
    }
    g_lxs_sim_proton = 0;
    g_dlg_auto = 0;
}

static void w755_missing(char *why, size_t cap)
{
    lxw_t d;
    char s[700];
    int i;
    w755_fresh();
    memset(&d, 0, sizeof d);
    w755_probe(&d.s);
    lxw_layout(&d, 0);
    if (d.s.st[LXS_FILE] != LXS_BAD || strcmp(d.s.key[LXS_FILE], "gui.lxs_f_missing") != 0 ||
        d.s.st[LXS_PYTHON] != LXS_BAD || d.s.st[LXS_LIBUSB] != LXS_BAD || d.s.st[LXS_ACCESS] != LXS_WARN ||
        d.s.st[LXS_DEVICE] != LXS_GREY || d.s.st[LXS_BRIDGE] != LXS_BAD || d.s.can_start ||
        lxw_find(&d, LXW_ACT0 + LXS_BRIDGE) >= 0 || lxw_find(&d, LXW_ACT0 + LXS_ACCESS) < 0) {
        lxs_summary(&d.s, s, sizeof s);
        _snprintf_s(why, cap, _TRUNCATE, "W755 8 fehlende Teile %s", s);
        return;
    }
    /* help links: fixed README address + the row's anchor */
    for (i = 0; i < LXS_N && !why[0]; i++) {
        char want[300];
        g_lxs_last_url[0] = '\0';
        lxw_activate(&d, NULL, LXW_HELP0 + i);
        _snprintf_s(want, sizeof want, _TRUNCATE, "%s%s", LX_README_URL, lxs_help_anchor(i));
        if (strcmp(g_lxs_last_url, want) != 0 || strncmp(lxs_help_anchor(i), "#check-", 7) != 0) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 8 Hilfe %d '%s'", i, g_lxs_last_url);
        }
    }
    /* summary without paths; lxw_open in test mode builds the dialog without a window */
    w755_full_system();
    w755_bridge_file(kBridge);
    w755_probe(&d.s);
    lxs_summary(&d.s, s, sizeof s);
    if (!why[0] && (strchr(s, '/') || strchr(s, '\\') || strstr(s, "pilot") || !strstr(s, "can_start=1"))) {
        _snprintf_s(why, cap, _TRUNCATE, "W755 8 Zusammenfassung '%s'", s);
    }
    if (!why[0]) {
        int n0 = g_lxs_exec_count;
        lxw_open();
        if (g_lxs_exec_count != n0) {
            _snprintf_s(why, cap, _TRUNCATE, "W755 8 lxw_open startete etwas");
        }
    }
}

__declspec(noinline) void w755_gui_selftest(int *pass, int *fail)
{
    char why[500] = "", keep_lang[8];
    wchar_t tmp[MAX_PATH], bridge[MAX_PATH + 64];
    int keep_auto = g_lx_autostart, keep_sim = g_lx_sim_wine;
    uint8_t h[32];
    strcpy_s(keep_lang, sizeof keep_lang, sb_lang_code());
    GetTempPathW(MAX_PATH, tmp);
    _snwprintf_s(s_base, MAX_PATH, _TRUNCATE, L"%lsw755_lxs_%lu", tmp, GetCurrentProcessId());
    _snwprintf_s(s_root, MAX_PATH, _TRUNCATE, L"%ls\\root", s_base);
    _snwprintf_s(bridge, MAX_PATH + 64, _TRUNCATE, L"%ls\\opt\\sb\\linux\\sbc-bridge.py", s_root);
    sb_sha256(kBridge, sizeof kBridge - 1, h);
    sb_sha256_hex(h, s_sha);
    g_lxs_sim_root = s_root;
    g_lxs_sim_proton = 0;
    g_lxs_sim_bridge = bridge;
    g_lxs_sim_bridge_unix = W755_UNIX;
    g_lxs_expect_sha = s_sha;
    g_lxs_expect_size = (long)(sizeof kBridge - 1);
    g_lxs_sim_br_rc = SBC_ERR_NODEVICE;
    g_lxs_sim_br_state = SBC_BST_NO_ANSWER;
    g_lx_sim_wine = 1;
    g_lx_autostart = 0;
    g_lx_test_unix = W755_UNIX; /* W748 guide/clipboard commands use the same path */
    sb_lang_set("en");

    w755_cmds(why, sizeof why);
    if (!why[0]) { /* 2: file check */
        w755_fresh();
        w755_bridge_file(kBridge);
        if (lxs_file_check(bridge, s_sha, (long)(sizeof kBridge - 1)) != 1) {
            strcpy_s(why, sizeof why, "W755 2 gleiche Datei nicht erkannt");
        } else if (lxs_file_check(bridge, s_sha, (long)(sizeof kBridge)) != 2 ||
                   lxs_file_check(bridge, LX_BRIDGE_SHA256, (long)(sizeof kBridge - 1)) != 2) {
            strcpy_s(why, sizeof why, "W755 2 andere Groesse/anderer Hash nicht erkannt");
        } else if (lxs_file_check(s_base, s_sha, 1) != 0 || /* a folder, not the file */
                   lxs_file_check(NULL, s_sha, 1) != 0) {
            strcpy_s(why, sizeof why, "W755 2 fehlende Datei");
        }
    }
    if (!why[0]) {
        w755_full_system();
        w755_full(why, sizeof why);
    }
    if (!why[0]) {
        w755_start(why, sizeof why);
    }
    if (!why[0]) {
        w755_option(why, sizeof why);
    }
    if (!why[0]) {
        w755_udev(why, sizeof why);
    }
    if (!why[0]) {
        w755_proton(why, sizeof why);
    }
    if (!why[0]) {
        w755_missing(why, sizeof why);
    }

    /* restore */
    if (g_lx_autostart != keep_auto) {
        g_lx_autostart = keep_auto;
        ui_cfg_save_bg(g_client_dir, g_bg_on);
    }
    g_dlg_auto = 0;
    g_lxs_sim_root = NULL;
    g_lxs_sim_proton = -1;
    g_lxs_sim_bridge = NULL;
    g_lxs_sim_bridge_unix = NULL;
    g_lxs_expect_sha = NULL;
    g_lxs_expect_size = -1;
    g_lxs_sim_br_rc = 99;
    g_lx_sim_wine = keep_sim;
    g_lx_test_unix = NULL;
    g_lx_clip[0] = '\0';
    w755_rmtree(s_root);
    RemoveDirectoryW(s_base);
    sb_lang_set(keep_lang);
    if (!why[0]) {
        GT_OK("75i W755 LINUX-SETUP (Assistent: Ampeln Wine/Proton/Container, Bridge nur mitgeliefert+geprueft und "
              "nach Zustimmung, udev per pkexec mit fester Regel, Steam-Startoption, fehlende Teile, Layout EN/DE)");
    } else {
        GT_FAIL("75i W755 LINUX-SETUP", "%s", why);
    }
}
