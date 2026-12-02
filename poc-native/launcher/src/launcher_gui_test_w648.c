/* launcher_gui_test_w648.c - W648 INTRO-PLUS: GUI-Selbsttest (Fall 74v). Laeuft im offenen Test-Fenster (ausserhalb
 * des Bildschirms, ohne Fokus), nur Fixtures (keine Spieldaten, keine Eingaben, kein hoerbarer Ton). Prueft:
 *  1 Vorspann-Form: nichts bei 0, Punkt (klein, mittig), Linie (volle Breite, flach), Flaeche oeffnet sich monoton,
 *    bei INTRO_PRE_MS volles Rechteck
 *  2 Vorspann-Bild: Kern von Punkt/Linie hell, Aufleuchten beim Oeffnen, Ende bildgleich mit dem ersten Bild der
 *    Animation (nahtlos), Shot-Bild: ausserhalb der Form Platzhalter, am Ende innen = Animation t = 0
 *  3 Startsound: WAV-Kopf (PCM 16 bit mono), Laenge kuerzer als die Animation, leise (Spitze INTRO_SND_PEAK),
 *    kein Knacken an Anfang/Ende, Verlauf (Einrasten lauter als der Beginn), bei jedem Start gleich
 *  4 Schalter "Start sound": Interface > Karte Launcher (beide Spiele, nur dort), Standard an, Klick schaltet Wert und
 *    launcher_ui.cfg (Temp-Ordner) um, Texte EN/DE
 *  5 Abschaltwege: Schalter aus, --no-intro, Windows "Animationen reduzieren", Shots, Selbsttest (ohne Test-Haken)
 *  6 Fenster: Launcher waehrend des Vorspanns verborgen, Klick im Vorspann beendet alles (Launcher sichtbar, kein Ton),
 *    Uebergang nach ~INTRO_PRE_MS (Launcher sichtbar, Ton laeuft - simuliert), Klick beendet den Ton, Gesamtdauer
 *    INTRO_PRE_MS + INTRO_REAL_MS (Ton klingt danach aus und endet von selbst), Schalter aus = kein Ton, kein
 *    Fokuswechsel */
#include "launcher_gui_int.h"
#include <math.h>

static int w648_lum(uint32_t p)
{
    return (int)(((p >> 16) & 255) * 3 + ((p >> 8) & 255) * 6 + (p & 255)) / 10;
}

static int w648_s16(const unsigned char *b, size_t i)
{
    return (short)(b[44 + i * 2] | (b[44 + i * 2 + 1] << 8));
}

static unsigned long w648_u32(const unsigned char *b)
{
    return (unsigned long)b[0] | ((unsigned long)b[1] << 8) | ((unsigned long)b[2] << 16) | ((unsigned long)b[3] << 24);
}

static double w648_rms(const unsigned char *b, size_t n, double t0, double t1)
{
    size_t a = (size_t)(t0 * INTRO_SND_RATE), e = (size_t)(t1 * INTRO_SND_RATE), i;
    double s = 0.0;
    if (e > n) {
        e = n;
    }
    if (e <= a) {
        return 0.0;
    }
    for (i = a; i < e; i++) {
        double v = w648_s16(b, i);
        s += v * v;
    }
    return sqrt(s / (double)(e - a));
}

/* Vordergrund nach einem Schritt: beim ersten Wechsel Schritt, Prozess (eigen/fremd) und Fensterklasse merken */
static void w648_fg(HWND fg, const char *step, char *note, size_t cap)
{
    HWND now = GetForegroundWindow();
    DWORD pid = 0;
    wchar_t cls[64] = L"";
    if (note[0] || now == fg) {
        return;
    }
    if (now) {
        GetWindowThreadProcessId(now, &pid);
        GetClassNameW(now, cls, 64);
    }
    _snprintf_s(note, cap, _TRUNCATE, "nach Schritt %s -> %s Fenster, Klasse '%ls'", step,
                !now ? "kein" : pid == GetCurrentProcessId() ? "EIGENES" : "fremdes", cls);
}

/* Startanimation bis Bedingung oder Ende pumpen; Rueckgabe ms */
static int w648_run_until(int want_main, int max_ms)
{
    ULONGLONG t0 = GetTickCount64();
    while (intro_active() && (int)(GetTickCount64() - t0) < max_ms) {
        if (want_main && !intro_in_pre()) {
            break;
        }
        pump();
        Sleep(2);
    }
    return (int)(GetTickCount64() - t0);
}

__declspec(noinline) void w648_gui_selftest(int *pass, int *fail)
{
    char why[300] = "", tmp[1024], dir[1100], cd0[sizeof g_client_dir], keep_lang[8], ev[8];
    int keep_game = g_game, keep_page = g_page, keep_ss = g_start_sound, keep_st = g_intro_snd_test;
    int keep_ni = g_o.no_intro, keep_shot = g_o.shot, keep_fr = g_intro_force_reduced;
    int env_off = GetEnvironmentVariableA("SB_NO_INTRO", ev, sizeof ev) > 0 && ev[0] == '1';
    int li, vis_note = 0;
    strcpy_s(keep_lang, sizeof keep_lang, sb_lang_code());

    /* 1: Form */
    {
        int w = 1150, h = 786, p, k, prev_w = 0, prev_h = 0, bad = 0;
        RECT r;
        if (intro_pre_shape(w, h, 0, &r) != 0 || !IsRectEmpty(&r)) {
            strcpy_s(why, sizeof why, "W648 1: bei 0 ms schon etwas zu sehen");
        }
        k = intro_pre_shape(w, h, INTRO_PRE_DOT / 2, &r);
        if (!why[0] && (k != 1 || r.right - r.left > SX(20) || r.bottom - r.top > SX(20) || r.right - r.left < 2 ||
                        abs((r.left + r.right) / 2 - w / 2) > 1 || abs((r.top + r.bottom) / 2 - h / 2) > 1)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W648 1: Punkt k%d %ldx%ld bei %ld/%ld", k, r.right - r.left,
                        r.bottom - r.top, r.left, r.top);
        }
        k = intro_pre_shape(w, h, INTRO_PRE_LINE - 5, &r);
        if (!why[0] && (k != 1 || r.right - r.left < w * 9 / 10 || r.bottom - r.top > SX(5) + 1)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W648 1: Linie k%d %ldx%ld", k, r.right - r.left, r.bottom - r.top);
        }
        for (p = 5; p <= INTRO_PRE_MS && !why[0]; p += 5) {
            int cw, ch;
            k = intro_pre_shape(w, h, p, &r);
            cw = r.right - r.left;
            ch = r.bottom - r.top;
            if (k == 0) {
                continue;
            }
            bad |= cw < prev_w; /* Breite waechst immer */
            if (p > INTRO_PRE_LINE) {
                bad |= k != 2 || cw != w || ch < prev_h || abs((r.top + r.bottom) / 2 - h / 2) > 1;
            }
            prev_w = cw;
            prev_h = p > INTRO_PRE_LINE ? ch : 0;
        }
        if (!why[0] && bad) {
            strcpy_s(why, sizeof why, "W648 1: Form nicht monoton/mittig");
        }
        k = intro_pre_shape(w, h, INTRO_PRE_MS, &r);
        if (!why[0] && (k != 2 || r.left != 0 || r.top != 0 || r.right != w || r.bottom != h)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W648 1: Ende k%d %ld/%ld-%ld/%ld", k, r.left, r.top, r.right, r.bottom);
        }
        k = intro_pre_shape(w, h, (INTRO_PRE_LINE + INTRO_PRE_MS) / 2, &r);
        if (!why[0] && (k != 2 || r.bottom - r.top <= SX(3) || r.bottom - r.top >= h)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W648 1: Oeffnung Mitte %ld", r.bottom - r.top);
        }
    }

    /* 2: Bild */
    if (!why[0]) {
        canvas_t a, b, u;
        int w = 640, h = 400, n = w * h, i, diff = 0, cy = h / 2;
        memset(&a, 0, sizeof a);
        memset(&b, 0, sizeof b);
        memset(&u, 0, sizeof u);
        if (!cv_make(&a, w, h) || !cv_make(&b, w, h) || !cv_make(&u, w, h)) {
            strcpy_s(why, sizeof why, "W648 2: Zeichenflaeche");
        } else {
            intro_render(a.dc, w, h, 0);
            intro_pre_render(&b, INTRO_PRE_MS);
            GdiFlush();
            for (i = 0; i < n; i++) {
                diff += (a.px[i] & 0xFFFFFF) != (b.px[i] & 0xFFFFFF);
            }
            if (diff) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W648 2: Ende des Vorspanns != Animation t=0 (%d Pixel)", diff);
            }
            if (!why[0]) {
                intro_pre_render(&b, INTRO_PRE_DOT / 2);
                if (w648_lum(b.px[cy * w + w / 2]) < 225) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W648 2: Punkt-Kern dunkel (%d)", w648_lum(b.px[cy * w + w / 2]));
                }
            }
            if (!why[0]) {
                intro_pre_render(&b, (INTRO_PRE_DOT + INTRO_PRE_LINE) / 2);
                if (w648_lum(b.px[cy * w + w / 2]) < 225) {
                    strcpy_s(why, sizeof why, "W648 2: Linien-Kern dunkel");
                }
            }
            if (!why[0]) { /* Aufleuchten: Mittelzeile kurz nach dem Oeffnen deutlich heller als im Endbild */
                long s0 = 0, s1 = 0;
                intro_pre_render(&b, INTRO_PRE_LINE + 40);
                for (i = 0; i < w; i++) {
                    s0 += w648_lum(a.px[cy * w + i]);
                    s1 += w648_lum(b.px[cy * w + i]);
                }
                if (s1 < s0 + 80L * w) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W648 2: kein Aufleuchten (%ld/%ld)", s1 / w, s0 / w);
                }
            }
            if (!why[0]) { /* Shot: ausserhalb Platzhalter, am Ende innen = Animation (intro_compose bei t = 0) */
                uint32_t c0;
                intro_pre_compose(&b, 30);
                c0 = b.px[0] & 0xFFFFFF;
                if (c0 != 0x585C62 && c0 != 0x6A6E74) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W648 2: Shot p=30 Ecke %06X", (unsigned)c0);
                }
                for (i = 0; i < n && !why[0]; i++) {
                    u.px[i] = 0x00123456;
                }
                if (!why[0] && (intro_pre_compose(&b, INTRO_PRE_MS) != 0 || intro_compose(&u, 0) != 0)) {
                    strcpy_s(why, sizeof why, "W648 2: Shot-Zusammensetzung");
                }
                for (i = 0; i < w && !why[0]; i++) { /* Mittelzeile und -spalte (ohne runde Ecken) */
                    if ((b.px[cy * w + i] & 0xFFFFFF) != (u.px[cy * w + i] & 0xFFFFFF)) {
                        _snprintf_s(why, sizeof why, _TRUNCATE, "W648 2: Shot-Ende Zeile x=%d", i);
                    }
                }
                for (i = 0; i < h && !why[0]; i++) {
                    if ((b.px[i * w + w / 2] & 0xFFFFFF) != (u.px[i * w + w / 2] & 0xFFFFFF)) {
                        _snprintf_s(why, sizeof why, _TRUNCATE, "W648 2: Shot-Ende Spalte y=%d", i);
                    }
                }
            }
        }
        cv_free(&a);
        cv_free(&b);
        cv_free(&u);
    }

    /* 3: Startsound */
    if (!why[0]) {
        unsigned char *b = NULL, *b2 = NULL;
        size_t len = 0, len2 = 0, n, i;
        if (intro_snd_make(&b, &len) != 0 || !b || len < 44) {
            strcpy_s(why, sizeof why, "W648 3: kein Ton erzeugt");
        } else {
            int peak = 0, lim = (int)(INTRO_SND_PEAK * 32767.0 + 1.5), ms;
            n = (len - 44) / 2;
            ms = (int)(n * 1000 / INTRO_SND_RATE);
            if (memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVEfmt ", 8) || memcmp(b + 36, "data", 4) ||
                w648_u32(b + 4) != len - 8 || w648_u32(b + 16) != 16 || b[20] != 1 || b[22] != 1 ||
                w648_u32(b + 24) != INTRO_SND_RATE || b[34] != 16 || w648_u32(b + 40) != len - 44) {
                strcpy_s(why, sizeof why, "W648 3: WAV-Kopf");
            } else if (ms < 1200 || ms >= INTRO_REAL_MS) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W648 3: Laenge %d ms", ms);
            }
            for (i = 0; i < n && !why[0]; i++) {
                int v = abs(w648_s16(b, i));
                peak = v > peak ? v : peak;
            }
            if (!why[0] && (peak > lim || peak < lim - 400)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W648 3: Spitze %d (Soll <= %d, INTRO_SND_PEAK)", peak, lim);
            }
            for (i = 0; i < 20 && !why[0]; i++) {
                if (abs(w648_s16(b, i)) > 200 || abs(w648_s16(b, n - 1 - i)) > 100) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W648 3: Knacken am Rand (%d/%d)", w648_s16(b, i),
                                w648_s16(b, n - 1 - i));
                }
            }
            if (!why[0]) {
                double r0 = w648_rms(b, n, 0.0, 0.10), rl = w648_rms(b, n, 0.58, 0.72), rd = w648_rms(b, n, 0.95, 1.20),
                       re = w648_rms(b, n, 1.43, 1.45);
                if (!(rl > 3.0 * r0) || rd < 30.0 || re > rd || rl > 0.5 * lim) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W648 3: Verlauf RMS Beginn %.0f, um 0,6 s %.0f, Tueren %.0f, Ende %.0f",
                                r0, rl, rd, re);
                }
            }
            if (!why[0] && (intro_snd_make(&b2, &len2) != 0 || len2 != len || memcmp(b, b2, len) != 0)) {
                strcpy_s(why, sizeof why, "W648 3: Ton nicht bei jedem Start gleich");
            }
        }
        free(b);
        free(b2);
    }

    /* 4: Schalter (launcher_ui.cfg nur im Temp-Ordner) */
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw648_uicfg_%lu", tmp, GetCurrentProcessId());
    lcfg_mkdir_p(dir);
    strcpy_s(cd0, sizeof cd0, g_client_dir);
    strcpy_s(g_client_dir, sizeof g_client_dir, dir);
    if (!why[0]) {
        const uictl_t *u = ui_find(ID_IF_SNDSTART), *sk = ui_find(ID_OVLSKIN);
        int g;
        if (!u || !sk) {
            strcpy_s(why, sizeof why, "W648 4: Schalter fehlt");
        } else if (ui_cfg_load_key(dir, "start_sound", 1) != 1) {
            strcpy_s(why, sizeof why, "W648 4: Standard nicht an");
        } else if (u->page != P_IFACE || u->kind != K_TOGGLE || u->x != sk->x || u->y < IF_LCARD_Y ||
                   u->y + u->h_ > IF_LCARD_Y + IF_LCARD_H || u->x + u->w > CX0 + CW - 18) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W648 4: Lage %d/%d %dx%d (Karte %d..%d)", u->x, u->y, u->w, u->h_,
                        IF_LCARD_Y, IF_LCARD_Y + IF_LCARD_H);
        }
        for (g = 0; g < 2 && !why[0]; g++) {
            loctab_set_game(g ? LGAME_LOC : LGAME_SB);
            show_page(P_IFACE);
            pump();
            if (!IsWindowVisible(u->h) || !ui_visible_on(u, P_IFACE) || ui_visible_on(u, P_AUDIO) ||
                ui_visible_on(u, P_ADV) || ui_visible_on(u, P_PLAY)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W648 4: Sichtbarkeit %s", g ? "LoC" : "SB");
            }
        }
        if (!why[0]) {
            g_start_sound = 1;
            ui_set_checked(ID_IF_SNDSTART, 1);
            on_command(ID_IF_SNDSTART, BN_CLICKED);
            if (g_start_sound || ui_checked(ID_IF_SNDSTART) || ui_cfg_load_key(dir, "start_sound", 1) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W648 4: aus -> %d/%d cfg %d", g_start_sound,
                            ui_checked(ID_IF_SNDSTART), ui_cfg_load_key(dir, "start_sound", 1));
            } else {
                on_command(ID_IF_SNDSTART, BN_CLICKED);
                if (!g_start_sound || !ui_checked(ID_IF_SNDSTART) || ui_cfg_load_key(dir, "start_sound", 1) != 1 ||
                    ui_cfg_load_key(dir, "start_sound", -1) != -1) {
                    strcpy_s(why, sizeof why, "W648 4: an nicht zurueckgesetzt (Zeile soll fehlen)");
                }
            }
        }
        for (li = 0; li < 2 && !why[0]; li++) {
            static const char *const kK[] = { "gui.if_lcard", "gui.if_snd", "gui.if_snd_on", "gui.if_snd_off" };
            int k;
            sb_lang_set(li ? "de" : "en");
            for (k = 0; k < 4 && !why[0]; k++) {
                const char *t = LT(kK[k]);
                if (!t || !t[0] || strcmp(t, kK[k]) == 0) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W648 4: Text %s %s fehlt", li ? "de" : "en", kK[k]);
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
    g_start_sound = keep_ss;
    ui_set_checked(ID_IF_SNDSTART, keep_ss);
    sb_lang_set(keep_lang);
    ui_apply_language();
    loctab_set_game(keep_game);
    show_page(keep_page);
    pump();

    /* 5: Abschaltwege */
    if (!why[0]) {
        g_o.shot = 0;
        g_o.no_intro = 0;
        g_intro_force_reduced = 0;
        g_start_sound = 1;
        g_intro_snd_test = 1;
        if (!env_off && !intro_snd_wanted()) {
            strcpy_s(why, sizeof why, "W648 5: Startsound trotz Standard aus");
        }
        g_start_sound = 0;
        if (!why[0] && intro_snd_wanted()) {
            strcpy_s(why, sizeof why, "W648 5: Schalter aus wirkt nicht");
        }
        g_start_sound = 1;
        g_o.no_intro = 1;
        if (!why[0] && intro_snd_wanted()) {
            strcpy_s(why, sizeof why, "W648 5: --no-intro wirkt nicht");
        }
        g_o.no_intro = 0;
        g_intro_force_reduced = 1;
        if (!why[0] && intro_snd_wanted()) {
            strcpy_s(why, sizeof why, "W648 5: 'Animationen reduzieren' wirkt nicht");
        }
        g_intro_force_reduced = 0;
        g_o.shot = 2;
        if (!why[0] && intro_snd_wanted()) {
            strcpy_s(why, sizeof why, "W648 5: Startsound im Shot-Betrieb");
        }
        g_o.shot = 0;
        g_intro_snd_test = -1;
        if (!why[0] && intro_snd_wanted()) {
            strcpy_s(why, sizeof why, "W648 5: Startsound im Selbsttest");
        }
    }

    /* 6: Fenster (Ton nur simuliert: g_intro_snd_test = 1) */
    if (!why[0]) {
        HWND fg = GetForegroundWindow(), iw;
        int vis = IsWindowVisible(g_hwnd) != 0, ms;
        char fgn[160] = "";
        g_o.shot = 0;
        g_o.no_intro = 0;
        g_intro_force_reduced = 0;
        g_start_sound = 1;
        g_intro_snd_test = 1;
        /* a: Klick im Vorspann */
        if (!intro_begin(g_hwnd) || (iw = intro_hwnd()) == NULL) {
            strcpy_s(why, sizeof why, "W648 6: Start");
        } else if (!intro_in_pre() || !intro_owner_cloaked()) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W648 6: Vorspann %d, Launcher verborgen %d", intro_in_pre(),
                        intro_owner_cloaked());
        } else {
            w648_fg(fg, "a0 (Start, Launcher verborgen)", fgn, sizeof fgn);
            SendMessageW(iw, WM_LBUTTONDOWN, MK_LBUTTON, 0);
            if (intro_active() || IsWindow(iw) || intro_owner_cloaked() || intro_snd_playing()) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W648 6: Klick im Vorspann -> aktiv %d, verborgen %d, Ton %d",
                            intro_active(), intro_owner_cloaked(), intro_snd_playing());
            }
        }
        intro_skip();
        w648_fg(fg, "a", fgn, sizeof fgn);
        if (!why[0] && vis) { /* b: Uebergang, Ton, Klick beendet den Ton */
            intro_begin(g_hwnd);
            ms = w648_run_until(1, 3000);
            if (!intro_active() || intro_in_pre()) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W648 6: kein Uebergang (aktiv %d, %d ms)", intro_active(), ms);
            } else if (ms < INTRO_PRE_MS - 20 || ms > INTRO_PRE_MS + 400) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W648 6: Uebergang nach %d ms", ms);
            } else if (intro_owner_cloaked() || (!env_off && !intro_snd_playing())) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W648 6: nach Uebergang verborgen %d, Ton %d", intro_owner_cloaked(),
                            intro_snd_playing());
            } else {
                SendMessageW(intro_hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, 0);
                if (intro_active() || intro_snd_playing()) {
                    strcpy_s(why, sizeof why, "W648 6: Klick beendet Animation/Ton nicht");
                }
            }
            intro_skip();
            w648_fg(fg, "b", fgn, sizeof fgn);
        }
        if (!why[0] && vis) { /* c: Ende von selbst, Gesamtdauer */
            intro_begin(g_hwnd);
            ms = w648_run_until(0, 4500);
            if (intro_active()) {
                strcpy_s(why, sizeof why, "W648 6: endet nicht von selbst");
            } else if (ms < INTRO_PRE_MS + INTRO_REAL_MS - 150 || ms > INTRO_PRE_MS + INTRO_REAL_MS + 1000) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W648 6: Gesamtdauer %d ms", ms);
            } else if (intro_owner_cloaked()) {
                strcpy_s(why, sizeof why, "W648 6: nach dem Ende verborgen");
            } else { /* Ton klingt nach dem natuerlichen Ende aus (kuerzer als die Animation), endet von selbst */
                ULONGLONG t1 = GetTickCount64();
                while (intro_snd_playing() && GetTickCount64() - t1 < 400) {
                    pump();
                    Sleep(5);
                }
                if (intro_snd_playing()) {
                    strcpy_s(why, sizeof why, "W648 6: Ton laeuft nach dem Ende weiter");
                }
            }
            intro_skip();
            w648_fg(fg, "c", fgn, sizeof fgn);
        }
        if (!why[0] && vis) { /* d: Schalter aus = kein Ton */
            g_start_sound = 0;
            intro_begin(g_hwnd);
            w648_run_until(1, 3000);
            if (intro_snd_playing()) {
                strcpy_s(why, sizeof why, "W648 6: Ton trotz Schalter aus");
            }
            intro_skip();
            w648_fg(fg, "d", fgn, sizeof fgn);
        }
        vis_note = !vis;
        if (!why[0] && fgn[0]) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W648 6: Vordergrund gewechselt (%s)", fgn);
        }
    }
    intro_skip();
    g_o.shot = keep_shot;
    g_o.no_intro = keep_ni;
    g_intro_force_reduced = keep_fr;
    g_start_sound = keep_ss;
    g_intro_snd_test = keep_st;

    if (!why[0]) {
        GT_OK(vis_note ? "74v W648 INTRO-PLUS (Vorspann Punkt->Linie->Flaeche nahtlos, Startsound leise/kurz/abschaltbar, "
                         "Schalter Interface; Fensterablauf nur Klick - Testfenster unsichtbar)"
                       : "74v W648 INTRO-PLUS (Vorspann Punkt->Linie->Flaeche nahtlos, Launcher bis dahin verborgen, "
                         "Startsound leise/kurz/abschaltbar/endet beim Ueberspringen, Schalter Interface, ohne Fokuswechsel)");
    } else {
        GT_FAIL("74v W648 INTRO-PLUS", "%s", why);
    }
}
