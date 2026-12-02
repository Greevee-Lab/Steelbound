/* launcher_gui_test_w639.c - W639 LAUNCHER-POLISH2: GUI-Selbsttest (Fall 74s). Laeuft im offenen Test-Fenster
 * (ausserhalb des Bildschirms, ohne Fokus), nur Fixtures (keine Spieldaten, keine Eingaben). Prueft:
 *  1 Name: die Startdatei heisst Steelbound.exe (Modulpfad + VERSIONINFO OriginalFilename)
 *  2 Kein Konsolenfenster: CreateProcess-Flags des Spiels (CREATE_NO_WINDOW; Log-Fenster/eigene Konsole: keine)
 *  3 Schalter "Show log window": nur SB > Advanced > Diagnose aufgeklappt, in der Karte, Standard aus, Klick schaltet
 *    Spielstart-Flags und launcher_ui.cfg (Temp-Ordner) um, Texte EN/DE vorhanden
 *  4 Startanimation abschaltbar: --no-intro, Windows "Animationen reduzieren", Shots/Selbsttest nie
 *  5 Startanimation Bild: Tuer-Rechnung (0 bis Naht, offen bei 500 ms, monoton), Zeichnung animiert, Amber-Anteil,
 *    Ueberlagerung gibt die Oberflaeche frei (Mitte bei 360 ms, ganz bei 500 ms)
 *  6 Startanimation Fenster: gehoert dem Launcher, nie aktiv (kein Fokuswechsel), Klick ueberspringt, endet von selbst */
#include "launcher_gui_int.h"

static int w639_amber(uint32_t p)
{
    int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
    return r > 170 && g > 100 && g < 200 && b < 120 && r - b > 90;
}

/* VERSIONINFO der eigenen Exe enthaelt den UTF-16-Text s? */
static int w639_verinfo_has(const wchar_t *s)
{
    HRSRC rs = FindResourceW(NULL, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(16) /* RT_VERSION */);
    HGLOBAL hg;
    const wchar_t *p;
    size_t n, k, sl = wcslen(s);
    if (!rs || (hg = LoadResource(NULL, rs)) == NULL || (p = (const wchar_t *)LockResource(hg)) == NULL) {
        return 0;
    }
    n = SizeofResource(NULL, rs) / sizeof(wchar_t);
    for (k = 0; k + sl <= n; k++) {
        if (memcmp(p + k, s, sl * sizeof(wchar_t)) == 0) {
            return 1;
        }
    }
    return 0;
}

__declspec(noinline) void w639_gui_selftest(int *pass, int *fail)
{
    char why[300] = "", tmp[1024], dir[1100], cd0[sizeof g_client_dir], keep_lang[8];
    int keep_game = g_game, keep_page = g_page, keep_diag = g_diag_open, keep_lw = g_log_window;
    int keep_sc = g_app_show_console, keep_ni = g_o.no_intro, keep_shot = g_o.shot, keep_fr = g_intro_force_reduced;
    int li;
    strcpy_s(keep_lang, sizeof keep_lang, sb_lang_code());

    /* 1: Name */
    {
        wchar_t me[MAX_PATH], *b;
        DWORD n = GetModuleFileNameW(NULL, me, MAX_PATH);
        b = n ? wcsrchr(me, L'\\') : NULL;
        b = b ? b + 1 : me;
        if (!n || _wcsicmp(b, L"Steelbound.exe") != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W639 1: Startdatei heisst '%ls' (erwartet Steelbound.exe)", b);
        } else if (!w639_verinfo_has(L"Steelbound.exe")) {
            strcpy_s(why, sizeof why, "W639 1: VERSIONINFO ohne OriginalFilename Steelbound.exe");
        }
    }

    /* 2: Spielstart ohne Konsolenfenster */
    if (!why[0] && (app_client_spawn_flags(0, 0) != CREATE_NO_WINDOW || app_client_spawn_flags(1, 0) != 0 ||
                    app_client_spawn_flags(0, 1) != 0 || app_client_spawn_flags(1, 1) != 0)) {
        _snprintf_s(why, sizeof why, _TRUNCATE, "W639 2: Flags %lX/%lX/%lX", app_client_spawn_flags(0, 0),
                    app_client_spawn_flags(1, 0), app_client_spawn_flags(0, 1));
    }

    /* 3: Schalter Log-Fenster (launcher_ui.cfg nur im Temp-Ordner) */
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw639_uicfg_%lu", tmp, GetCurrentProcessId());
    lcfg_mkdir_p(dir);
    strcpy_s(cd0, sizeof cd0, g_client_dir);
    strcpy_s(g_client_dir, sizeof g_client_dir, dir);
    if (!why[0]) {
        const uictl_t *u = ui_find(ID_LOGWIN), *lv = ui_find(ID_LIVE), *al = ui_find(ID_CTRL_ALLY);
        g_log_window = 0;
        g_app_show_console = 0;
        ui_set_checked(ID_LOGWIN, 0);
        loctab_set_game(LGAME_SB);
        g_diag_open = 0;
        show_page(P_ADV);
        pump();
        if (!u || !lv || !al) {
            strcpy_s(why, sizeof why, "W639 3: Schalter/Bezug fehlt");
        } else if (IsWindowVisible(u->h)) {
            strcpy_s(why, sizeof why, "W639 3: Schalter bei eingeklappter Diagnose sichtbar");
        } else {
            g_diag_open = 1;
            show_page(P_ADV);
            pump();
            if (!IsWindowVisible(u->h) || u->page != P_ADV || u->x != COL2 + 18 ||
                u->y < lv->y + lv->h_ + 12 || u->y + u->h_ > ADV_PLAY_Y - 12 || al->y != ADV_PLAY_Y + 40) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W639 3: Lage %d/%d h%d sichtbar %d (Live %d, Karte bis %d)",
                            u->x, u->y, u->h_, IsWindowVisible(u->h) != 0, lv->y, ADV_PLAY_Y - 12);
            } else if (ui_checked(ID_LOGWIN) || app_client_spawn_flags(g_app_show_console, 0) != CREATE_NO_WINDOW) {
                strcpy_s(why, sizeof why, "W639 3: Standard nicht aus");
            } else {
                on_command(ID_LOGWIN, BN_CLICKED);
                if (!g_log_window || !g_app_show_console || !ui_checked(ID_LOGWIN) ||
                    app_client_spawn_flags(g_app_show_console, 0) != 0 || ui_cfg_load_key(dir, "log_window", 0) != 1) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W639 3: an -> %d/%d/%d cfg %d", g_log_window,
                                g_app_show_console, ui_checked(ID_LOGWIN), ui_cfg_load_key(dir, "log_window", 0));
                } else {
                    on_command(ID_LOGWIN, BN_CLICKED);
                    if (g_log_window || g_app_show_console || ui_checked(ID_LOGWIN) ||
                        ui_cfg_load_key(dir, "log_window", 0) != 0) {
                        strcpy_s(why, sizeof why, "W639 3: aus nicht zurueckgesetzt");
                    }
                }
            }
        }
        if (!why[0]) { /* LoC > Advanced hat keine Diagnose-Karte (Einstellung gilt fuer beide Spiele) */
            loctab_set_game(LGAME_LOC);
            show_page(P_ADV);
            pump();
            if (u && IsWindowVisible(u->h)) {
                strcpy_s(why, sizeof why, "W639 3: Schalter bei LoC sichtbar");
            }
        }
        for (li = 0; li < 2 && !why[0]; li++) {
            static const char *const kK[] = { "gui.log_window", "gui.log_window_on", "gui.log_window_off" };
            int k;
            sb_lang_set(li ? "de" : "en");
            for (k = 0; k < 3 && !why[0]; k++) {
                const char *t = LT(kK[k]);
                if (!t || !t[0] || strcmp(t, kK[k]) == 0 || (k > 0 && !strstr(t, "sb_harness.log"))) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W639 3: Text %s %s fehlt", li ? "de" : "en", kK[k]);
                }
            }
        }
    }
    {
        char f[1200];
        ui_cfg_path(dir, f, sizeof f);
        u8_DeleteFile(f);
        RemoveDirectoryA(dir);
    }
    strcpy_s(g_client_dir, sizeof g_client_dir, cd0);
    g_log_window = keep_lw;
    g_app_show_console = keep_sc;
    ui_set_checked(ID_LOGWIN, keep_lw);
    g_diag_open = keep_diag;
    sb_lang_set(keep_lang);
    ui_apply_language();
    loctab_set_game(keep_game);
    show_page(keep_page);
    pump();

    /* 4: abschaltbar */
    if (!why[0]) {
        char ev[8];
        int env_off = GetEnvironmentVariableA("SB_NO_INTRO", ev, sizeof ev) > 0 && ev[0] == '1';
        g_o.shot = 0;
        g_intro_force_reduced = 0;
        g_o.no_intro = 1;
        if (intro_wanted()) {
            strcpy_s(why, sizeof why, "W639 4: --no-intro wirkt nicht");
        }
        g_o.no_intro = 0;
        if (!why[0] && !env_off && !intro_wanted()) {
            strcpy_s(why, sizeof why, "W639 4: Startanimation trotz Standard aus");
        }
        g_intro_force_reduced = 1;
        if (!why[0] && (intro_wanted() || !intro_reduced_motion())) {
            strcpy_s(why, sizeof why, "W639 4: 'Animationen reduzieren' wirkt nicht");
        }
        g_intro_force_reduced = 0;
        g_o.shot = 2;
        if (!why[0] && intro_wanted()) {
            strcpy_s(why, sizeof why, "W639 4: Startanimation im Shot-Betrieb");
        }
        g_o.shot = keep_shot;
        g_o.no_intro = keep_ni;
        g_intro_force_reduced = keep_fr;
    }

    /* 5: Bild */
    if (!why[0]) {
        int t, prev = -1, bad = 0;
        if (intro_door_gap(800, 0) != 0 || intro_door_gap(800, 220) != 0 || intro_door_gap(800, INTRO_MS) != 400 ||
            intro_door_gap(801, INTRO_MS) != 401 || intro_door_gap(800, 360) <= 0 || intro_door_gap(800, 360) >= 400) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W639 5: Tueren %d/%d/%d/%d", intro_door_gap(800, 0),
                        intro_door_gap(800, 220), intro_door_gap(800, 360), intro_door_gap(800, INTRO_MS));
        }
        for (t = 0; t <= INTRO_MS + 40 && !why[0]; t += 10) {
            int g = intro_door_gap(800, t);
            bad |= g < prev;
            prev = g;
        }
        if (!why[0] && bad) {
            strcpy_s(why, sizeof why, "W639 5: Tueren nicht monoton");
        }
    }
    if (!why[0]) {
        canvas_t a, b;
        int w = 640, h = 400, i, n = w * h, amb = 0, diff = 0, mid = 0, edge = 0;
        memset(&a, 0, sizeof a);
        memset(&b, 0, sizeof b);
        if (!cv_make(&a, w, h) || !cv_make(&b, w, h)) {
            strcpy_s(why, sizeof why, "W639 5: Zeichenflaeche");
        } else {
            intro_render(a.dc, w, h, 0);
            intro_render(b.dc, w, h, 200);
            GdiFlush();
            for (i = 0; i < n; i++) {
                amb += w639_amber(b.px[i]);
                diff += (a.px[i] & 0xFFFFFF) != (b.px[i] & 0xFFFFFF);
            }
            if (amb < 200 || diff < n / 100) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W639 5: Bild t=200 Amber %d, Aenderung %d", amb, diff);
            }
            /* Ueberlagerung: Oberflaeche = Markierungsfarbe */
            for (i = 0; i < n && !why[0]; i++) {
                b.px[i] = 0x00123456;
            }
            if (!why[0] && intro_compose(&b, INTRO_MS) == 0) {
                for (i = 0; i < n; i++) {
                    diff = (b.px[i] & 0xFFFFFF) != 0x123456;
                    if (diff) {
                        break;
                    }
                }
                if (i < n) {
                    strcpy_s(why, sizeof why, "W639 5: t=500 deckt die Oberflaeche noch ab");
                }
            }
            if (!why[0] && intro_compose(&b, 360) == 0) {
                mid = (b.px[(h / 2) * w + w / 2] & 0xFFFFFF) == 0x123456;
                edge = (b.px[2 * w + w / 2] & 0xFFFFFF) != 0x123456 && (b.px[(h - 3) * w + w / 2] & 0xFFFFFF) != 0x123456;
                if (!mid || !edge) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W639 5: t=360 Mitte frei %d, Tueren %d", mid, edge);
                }
            }
            if (!why[0] && intro_compose(&b, 0) == 0) {
                for (i = 0; i < n; i++) {
                    if ((b.px[i] & 0xFFFFFF) == 0x123456) {
                        break;
                    }
                }
                if (i < n) {
                    strcpy_s(why, sizeof why, "W639 5: t=0 laesst Oberflaeche durch");
                }
            }
        }
        cv_free(&a);
        cv_free(&b);
    }

    /* 6: Fenster */
    if (!why[0]) {
        HWND fg = GetForegroundWindow(), iw;
        ULONGLONG t0;
        int ms;
        if (!intro_begin(g_hwnd) || !intro_active() || (iw = intro_hwnd()) == NULL) {
            strcpy_s(why, sizeof why, "W639 6: Start");
        } else {
            LONG_PTR ex = GetWindowLongPtrW(iw, GWL_EXSTYLE);
            if (GetWindow(iw, GW_OWNER) != g_hwnd || !(ex & WS_EX_NOACTIVATE) || !(ex & WS_EX_TOOLWINDOW) ||
                GetForegroundWindow() != fg || GetActiveWindow() == iw) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W639 6: Besitzer %d, Stil %lX, Fokus %d",
                            GetWindow(iw, GW_OWNER) == g_hwnd, (unsigned long)ex, GetForegroundWindow() == fg);
            }
            SendMessageW(iw, WM_LBUTTONDOWN, MK_LBUTTON, 0);
            if (!why[0] && (intro_active() || IsWindow(iw))) {
                strcpy_s(why, sizeof why, "W639 6: Klick ueberspringt nicht");
            }
            intro_skip();
        }
        if (!why[0]) {
            int vis = IsWindowVisible(g_hwnd) != 0;
            t0 = GetTickCount64();
            intro_begin(g_hwnd);
            while (intro_active() && GetTickCount64() - t0 < 3000) {
                pump();
                Sleep(5);
            }
            ms = (int)(GetTickCount64() - t0);
            if (intro_active()) {
                intro_skip();
                strcpy_s(why, sizeof why, "W639 6: endet nicht von selbst");
            } else if (ms > INTRO_PRE_MS + INTRO_REAL_MS + 1000 || (vis && ms < INTRO_REAL_MS - 150)) { /* W648: + Vorspann */
                _snprintf_s(why, sizeof why, _TRUNCATE, "W639 6: Dauer %d ms (sichtbar %d)", ms, vis);
            }
            if (!why[0] && GetForegroundWindow() != fg) {
                strcpy_s(why, sizeof why, "W639 6: Vordergrund gewechselt");
            }
        }
    }

    if (!why[0]) {
        GT_OK("74s W639 LAUNCHER-POLISH2 (Startdatei Steelbound.exe, Spiel ohne Konsolenfenster, Schalter Log-Fenster "
              "in der Diagnose, Startanimation abschaltbar/ueberspringbar/endet nach ~0,5 s, ohne Fokuswechsel)");
    } else {
        GT_FAIL("74s W639 LAUNCHER-POLISH2", "%s", why);
    }
}
