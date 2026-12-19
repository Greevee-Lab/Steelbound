/* launcher_cli_selftest.c - W939 V7: CLI-Selbsttest des Launchers (--selftest) mit seinen Hilfsfunktionen und
 * Attrappen (W432-HOTAS-Geraete), aus launcher.c ausgelagert - Faelle wortgleich, Reihenfolge gleich. Nur im
 * Test-/Entwickler-Launcher gebaut (SB_LAUNCHER_SELFTEST_SOURCES, launcher_sources.cmake); Aufruf aus WinMain
 * (--selftest, launcher.c). Ausgabe ueber cli_printf wie die uebrige Kommandozeile. Quelltext ASCII. */
#include "launcher_saves.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "launcher_cfg.h"
#include "sb_gfxpreset.h" /* W173: Selbsttest 52 (gleiche Tabelle wie der Client) */
#include "sb_fpsrate.h" /* W223: Selbsttest FPS-RATES */
#include "launcher_ctrl.h"
#include "launcher_wpjson.h" /* W892 --loadout-check */
#include "launcher_u8.h"
#include "launcher_app.h"
#include "launcher_rules.h" /* W171 */
#include "sb_lang.h" /* W142 L10N */
#include "launcher_assist.h" /* W143 Assistent-cfg */
#include "sb_edition.h" /* W116 EDITIONS */
#include "sb_userdata.h" /* W150 USER-DATA */
#include "sb_gamever.h" /* W231 US-LAUNCHER: Selbsttest */
#include "sb_pack.h" /* W582: --pack-check */
#include "launcher_update.h" /* W250 UPDATE-CHECK */
#include "launcher_gbanana.h" /* W650 PACK-MGR */
#include "launcher_campwar.h" /* W827 KAMP-K40 */
#include "launcher_camppilot.h" /* W839 KAMP-K40b */
#include "launcher_camptrade.h" /* W850 KAMP-HANDEL */
#include "launcher_alpha.h" /* W272 ALPHA-TEST: Teststart Mission + VT */
#include "launcher_games.h" /* W276 LOC-LAUNCH */
#include "launcher_diag.h" /* W279 DIAG-CRASH */
#include "launcher_start.h" /* W713 PROTON-DIAG */
#include "sb_compat.h"     /* W857: --shader-check */
#include "launcher_orig.h" /* W278 ORIG-FLAG */
#include "launcher_layout.h" /* W281 LAUNCHER-SIZE */
#include "launcher_account.h"
#include "launcher_acchelp.h" /* W537 */ /* W328 STEELNET-ACCOUNT */
#if defined(SB_HAVE_LOCTP) && SB_HAVE_LOCTP
#include "launcher_loctp.h" /* W336 LOC-TESTPARTNER (nur interne Ausgabe) */
#endif

#define printf cli_printf /* wie launcher.c: Konsole bzw. umgeleitete Ausgabe */

#if SB_EDITION_COMMUNITY
/* W116 EDITIONS: Der Community-Build hat keine Standardpfade (sb_edition.h).
 * Der Selbsttest nimmt das eigene Spiel-Image aus SB_TEST_XBE/SB_TEST_MEDIA;
 * ohne sie scheitern die Validierungs-Tests (4/5/8/8b/15: "Kein XBE-Pfad").
 * Private Edition: unveraendert (lcfg_defaults). */
static void selftest_defaults(launcher_settings_t *s)
{
    char v[1024];
    lcfg_defaults(s);
    if (u8_GetEnv("SB_TEST_XBE", v, sizeof v) > 0) {
        strcpy_s(s->xbe_path, sizeof s->xbe_path, v);
    }
    if (u8_GetEnv("SB_TEST_MEDIA", v, sizeof v) > 0) {
        strcpy_s(s->media_root, sizeof s->media_root, v);
    }
}
#define lcfg_defaults selftest_defaults
#endif

/* COMM-SELFTEST2 (W171): gueltige Spieldateien fuer die Validierungsfaelle
 * 5/8/8b/15. Private: Edition-Standardpfade (echte Daten auf dem
 * Entwicklungsrechner, wie bisher). Community: es gibt keine Standardpfade
 * (Spieler waehlt sein Abbild) -> Temp-Ordner mit leerer default.xbe und
 * Media/ (leere XBE: Versionsabgleich entfaellt, Pfadpruefung greift). */
static char g_st_game[1024];

static void st_valid_base(launcher_settings_t *b)
{
    lcfg_defaults(b);
#if SB_EDITION_COMMUNITY
    {
        char p[1200];
        FILE *f = NULL;
        if (!g_st_game[0]) {
            u8_GetTempPath(g_st_game, sizeof g_st_game);
            strcat_s(g_st_game, sizeof g_st_game, "w171_st_game");
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s/Media", g_st_game);
            lcfg_mkdir_p(p);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s/default.xbe", g_st_game);
            if (u8_fopen_s(&f, p, "wb") == 0 && f) {
                fclose(f);
            }
        }
        _snprintf_s(b->xbe_path, sizeof b->xbe_path, _TRUNCATE, "%s/default.xbe",
                    g_st_game);
        strcpy_s(b->media_root, sizeof b->media_root, g_st_game);
    }
#endif
}

static void st_valid_cleanup(void)
{
    if (g_st_game[0]) {
        char p[1200];
        wchar_t w[1200];
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/default.xbe", g_st_game);
        u8_DeleteFile(p);
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/Media", g_st_game);
        u8_to_w(p, w, 1200);
        RemoveDirectoryW(w);
        u8_to_w(g_st_game, w, 1200);
        RemoveDirectoryW(w);
        g_st_game[0] = '\0';
    }
}

/* W226: Lerner mit einer Folge von Abtastungen einer Achse fuettern (alle
 * anderen Achsen ruhen auf rest_other). Rueckgabe = erstes Ergebnis != 0,
 * *at = Index der Abtastung (-1 = nichts gelernt). */
static int w226_feed(lctrl_joy_learner_t *L, int idx, unsigned mask, int ax,
                     int rest_other, const int *v, int n, char *o, size_t cap,
                     int *at)
{
    int k, i;
    for (k = 0; k < n; k++) {
        imap_joy_state_t st;
        int r;
        memset(&st, 0, sizeof st);
        for (i = 0; i < IJOY_POVS; i++) {
            st.pov[i] = -1;
        }
        for (i = 0; i < IJOY_AXES; i++) {
            st.axis[i] = (int16_t)rest_other;
        }
        st.axis[ax] = (int16_t)v[k];
        r = lctrl_joy_learner_step(L, 1, &st, mask, 0, idx, o, cap);
        if (r) {
            *at = k;
            return r;
        }
    }
    *at = -1;
    return 0;
}

/* W281: Meldungen des reinen Layout-Selbsttests zaehlen */
static int g_llay_pass, g_llay_fail;
static void llay_rep(const char *name, int ok, const char *detail)
{
    if (ok) {
        printf("PASS %s\n", name);
        g_llay_pass++;
    } else {
        printf("FAIL %s: %s\n", name, detail ? detail : "");
        g_llay_fail++;
    }
}

/* Fix Tastenbelegung (Community 17.11.): Ersetzen/Hinzufuegen stuerzte ohne
 * Original-Controller ab - gui.sbc_none (258 Byte) passte nicht in den
 * 256-Byte-Puffer, strcpy_s beendete den Prozess. Uebersetzte Texte werden
 * jetzt gekuerzt; jede Pufferlaenge muss ohne Absturz durchgehen. */
static __declspec(noinline) void st_sbc_trunc(int *pass_, int *fail_)
{
    static const size_t caps[] = {1, 2, 8, 16, 64, 128, 256};
    char buf[256];
    int i, ok = 1;
    for (i = 0; i < (int)(sizeof caps / sizeof caps[0]); i++) {
        memset(buf, 'x', sizeof buf);
        (void)lctrl_sbc_status(buf, caps[i]);
        if (strlen(buf) >= caps[i]) { ok = 0; }
    }
    if (ok) { printf("PASS sbc_status_trunc\n"); (*pass_)++; }
    else { printf("FAIL sbc_status_trunc: Text nicht gekuerzt\n"); (*fail_)++; }
}

/* W309 FPS-MONITOR: angebotene Liste je Monitorrate (sb_fps_list, gleich in
 * Launcher und ESC), Kennzeichen, alter cfg-Wert ueber dem Monitor, R10.
 * Eigene Funktion (noinline, Puffer static): der Stapelrahmen von
 * cli_selftest ist bereits gross, die GUI-Faelle laufen darunter. */
static __declspec(noinline) void st_w309_fpsmon(int *pass_, int *fail_)
{
#define ST_OK(name) do { printf("PASS %s\n", name); (*pass_)++; } while (0)
#define ST_FAIL(name, fmt, ...) do { printf("FAIL %s: " fmt "\n", name, __VA_ARGS__); (*fail_)++; } while (0)
    static launcher_settings_t a, b;
    static char tmp[1024];
    /* Erwartung je Monitor: Wert (J = kann ruckeln, A = ueber Monitor, nur keep) */
    static const struct { int hz, keep; const char *want; } c[] = {
        { 60, -1, "auto 0 60" },
        { 59, -1, "auto 0 60" },                                      /* 59,94 Hz (abgeschnitten) */
        { 144, -1, "auto 0 60J 75J 90J 100J 120J 144" },
        { 143, -1, "auto 0 60J 75J 90J 100J 120J 144" },
        { 165, -1, "auto 0 60J 75J 90J 100J 120J 144J 165" },         /* Tester: 60/120 ruckeln, 165 nicht */
        { 164, -1, "auto 0 60J 75J 90J 100J 120J 144J 165" },
        { 240, -1, "auto 0 60 75J 90J 100J 120 144J 165J 240" },
        { 120, -1, "auto 0 60 75J 90J 100J 120" },
        { 50, -1, "auto 0" },
        { 0, -1, "auto 0 60 75 90 100 120 144 165 240" },              /* unbekannt: wie bisher */
        { 144, 240, "auto 0 60J 75J 90J 100J 120J 144 240A" },         /* Alt-cfg 240 bleibt */
        { 60, 165, "auto 0 60 165A" },
        { 144, 0, "auto 0 60J 75J 90J 100J 120J 144" },
    };
    int ok = 1, i, k;
    char why[200] = "";
    lr_env_t env;
    lr_res_t rr[LR_N];
    for (i = 0; i < (int)(sizeof c / sizeof c[0]) && ok; i++) {
        SbFpsItem l[SB_FPS_LIST_MAX];
        char got[160] = "";
        int n = sb_fps_list(c[i].hz, c[i].keep, l, SB_FPS_LIST_MAX);
        for (k = 0; k < n; k++) {
            char t[16];
            if (l[k].v == SB_FPS_AUTO) { strcpy_s(t, sizeof t, "auto"); }
            else { _snprintf_s(t, sizeof t, _TRUNCATE, "%d%s%s", l[k].v, (l[k].flags & SB_FPS_F_JUDDER) ? "J" : "",
                               (l[k].flags & SB_FPS_F_ABOVE) ? "A" : ""); }
            if (k) { strcat_s(got, sizeof got, " "); }
            strcat_s(got, sizeof got, t);
        }
        if (strcmp(got, c[i].want) != 0) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "%d Hz keep %d: '%s' statt '%s'", c[i].hz, c[i].keep, got, c[i].want);
        }
    }
    /* Alt-cfg mit zu hohem Wert: Laden/Speichern aendert ihn nicht (keine stille Migration) */
    if (ok) {
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w309_fps.cfg");
        u8_DeleteFile(tmp);
        lcfg_defaults(&a);
        a.interp_fps = 240;
        if (lcfg_save_user(tmp, &a) != 0) { ok = 0; strcpy_s(why, sizeof why, "save 240"); }
        lcfg_defaults(&b);
        lcfg_load_file(tmp, &b);
        lcfg_gfx_migrate_fps(&b);
        if (b.interp_fps != 240) { ok = 0; _snprintf_s(why, sizeof why, _TRUNCATE, "240 geladen als %d", b.interp_fps); }
        st_valid_base(&b);
        b.interp_fps = 240;
        {
            char e[256];
            if (lcfg_validate(&b, e, sizeof e) != 0) { ok = 0; _snprintf_s(why, sizeof why, _TRUNCATE, "240 ungueltig: %.60s", e); }
        }
        u8_DeleteFile(tmp);
    }
    /* R10 (Fenster/randlos): ueber Monitor oder kein glatter Teiler warnt */
    if (ok) {
        static const struct { int hz, fps, warn; } r[] = {
            { 165, 120, 1 }, { 165, 60, 1 }, { 165, 165, 0 }, { 164, 165, 0 }, { 144, 240, 1 },
            { 240, 120, 0 }, { 240, 60, 0 }, { 120, 60, 0 }, { 59, 60, 0 }, { 144, 120, 1 }, { 60, 0, 0 },
            { 165, SB_FPS_AUTO, 0 },
        };
        lcfg_defaults(&b);
        b.window_mode = 0;
        lrules_env_default(&env, &b);
        for (i = 0; i < (int)(sizeof r / sizeof r[0]); i++) {
            env.display_hz = r[i].hz;
            b.interp_fps = r[i].fps;
            lrules_eval(&env, rr);
            if (rr[10].active != r[i].warn) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "r10 %d@%d = %d", r[i].fps, r[i].hz, rr[10].active);
                break;
            }
        }
        b.window_mode = 2; /* exklusiv: Rate folgt dem Modus (R9), keine R10 */
        env.display_hz = 165;
        b.interp_fps = 120;
        lrules_eval(&env, rr);
        if (ok && rr[10].active) { ok = 0; strcpy_s(why, sizeof why, "r10 exklusiv"); }
    }
    if (ok) { ST_OK("W309 fps-monitor (Liste 60/144/165/240/120/50/unbekannt Hz, Kennzeichen, Alt-cfg 240, R10)"); }
    else { ST_FAIL("W309 fps-monitor", "%s", why); }
#undef ST_OK
#undef ST_FAIL
}

/* W312 JOY-CALIB: Pad-Lerner ab Ruhestellung (Hori-Diagonale), Partner-
 * Pruefung aim_x/aim_y, joy_cal-Zeilen in user.cfg (Temp), Kalibrierung im
 * Joystick-Lerner. Nur reine Logik, keine Geraete, keine echten Dateien. */
static __declspec(noinline) void st_w312_joycalib(int *pass_, int *fail_)
{
#define W312_OK(name) do { printf("PASS %s\n", name); (*pass_)++; } while (0)
#define W312_FAIL(name, fmt, ...) do { printf("FAIL %s: " fmt "\n", name, __VA_ARGS__); (*fail_)++; } while (0)
    static char tmp[1024], buf[4096], lines[8][96], back[40][96];
    /* 1: Flugstick im Xbox-Modus, Schub auf RY am Anschlag (-32768) */
    {
        lctrl_pad_t rest, cur;
        lctrl_pad_learner_t L;
        char nm[16], nx[16] = "", ny[16] = "";
        int i, old_rest, new_rest = 0, ok;
        memset(&rest, 0, sizeof rest);
        rest.ry = -32768;
        old_rest = lctrl_pad_deflected(&rest, nm, sizeof nm) && strcmp(nm, "RY") == 0;
        /* aim_x lernen: 3 ruhige Abtastungen, dann Stick rechts */
        lctrl_pad_learner_reset(&L);
        for (i = 0; i < 6; i++) {
            new_rest |= lctrl_pad_learner_axis(&L, &rest, nm, sizeof nm);
        }
        cur = rest;
        cur.lx = 32000;
        if (lctrl_pad_learner_axis(&L, &cur, nm, sizeof nm)) {
            strcpy_s(nx, sizeof nx, nm);
        }
        /* aim_y lernen: Stick vorn */
        lctrl_pad_learner_reset(&L);
        for (i = 0; i < 4; i++) {
            new_rest |= lctrl_pad_learner_axis(&L, &rest, nm, sizeof nm);
        }
        cur = rest;
        cur.ly = 31000;
        if (lctrl_pad_learner_axis(&L, &cur, nm, sizeof nm)) {
            strcpy_s(ny, sizeof ny, nm);
        }
        ok = old_rest && !new_rest && strcmp(nx, "LX") == 0 && strcmp(ny, "LY") == 0;
        if (ok) {
            W312_OK("W312 JOY-CALIB pad-rest (alt: Ruhe-Schub RY sofort gelernt -> diagonal; neu: LX/LY)");
        } else {
            W312_FAIL("W312 JOY-CALIB pad-rest", "old=%d new_rest=%d x=%s y=%s", old_rest, new_rest, nx, ny);
        }
    }
    /* 2: normales Pad unveraendert (Mitte ruht), Diagonale bleibt uneindeutig,
     * Trigger ab Ruhe, gehaltene Auslenkung beim Start lernt nicht sofort */
    {
        lctrl_pad_t z, c;
        lctrl_pad_learner_t L;
        char nm[16];
        int i, ok = 1;
        memset(&z, 0, sizeof z);
        lctrl_pad_learner_reset(&L);
        for (i = 0; i < 3; i++) { lctrl_pad_learner_axis(&L, &z, nm, sizeof nm); }
        c = z; c.rx = -30000;
        ok = ok && lctrl_pad_learner_axis(&L, &c, nm, sizeof nm) && strcmp(nm, "RX") == 0;
        c = z; c.lx = 25000; c.ly = 25000; /* diagonal: zwei heisse Achsen */
        ok = ok && !lctrl_pad_learner_axis(&L, &c, nm, sizeof nm);
        c = z; c.rt = 250;
        ok = ok && lctrl_pad_learner_axis(&L, &c, nm, sizeof nm) && strcmp(nm, "RT") == 0;
        c = z; c.lx = 32000; /* beim Start gehalten -> Basis, kein Lernen */
        lctrl_pad_learner_reset(&L);
        for (i = 0; i < 5; i++) { ok = ok && !lctrl_pad_learner_axis(&L, &c, nm, sizeof nm); }
        if (ok) {
            W312_OK("W312 JOY-CALIB pad-normal (Mitte/Diagonale/Trigger/gehalten)");
        } else {
            W312_FAIL("W312 JOY-CALIB pad-normal", "%s", "Abweichung");
        }
    }
    /* 3: Partner-Pruefung (gleiche Achse auf aim_x und aim_y) */
    {
        lctrl_bind_t b;
        int ax = lctrl_bind_elem_index("aim_x"), ay = lctrl_bind_elem_index("aim_y");
        int sx = lctrl_bind_elem_index("sight_x"), sy = lctrl_bind_elem_index("sight_y");
        int ok = ax >= 0 && ay >= 0 && lctrl_axis_partner(ax) == ay && lctrl_axis_partner(ay) == ax &&
                 lctrl_axis_partner(sx) == sy && lctrl_axis_partner(lctrl_bind_elem_index("rot")) == -1;
        ok = ok && lctrl_alt_same_axis("PAD:RY:dz=0.15:curve=1.5:inv=1", "PAD:RY:dz=0.15:curve=1.5") &&
             !lctrl_alt_same_axis("PAD:RY", "PAD:LY") &&
             lctrl_alt_same_axis("JOY0:X:dz=0.05", "JOY0:X:dz=0.05:inv=1") &&
             !lctrl_alt_same_axis("JOY0:X", "JOY1:X") && !lctrl_alt_same_axis("JOY0:X+", "JOY0:X") &&
             !lctrl_alt_same_axis("KEY:LEFT", "KEY:LEFT");
        lctrl_bind_init(&b);
        lctrl_bind_set(&b, ax, "JOY0:Y:dz=0.05, KEY:RIGHT");
        ok = ok && lctrl_bind_axis_used_by(&b, ax, "JOY0:Y:dz=0.05:inv=1") &&
             !lctrl_bind_axis_used_by(&b, ax, "JOY0:X:dz=0.05") && !lctrl_bind_axis_used_by(&b, ay, "JOY0:Y");
        if (ok) {
            W312_OK("W312 JOY-CALIB same-axis (aim_x/aim_y, sight_x/sight_y)");
        } else {
            W312_FAIL("W312 JOY-CALIB same-axis", "ax=%d ay=%d", ax, ay);
        }
    }
    /* 4: joy_cal-Zeilen in user.cfg (Temp): fremde Zeilen und Assistent bleiben */
    {
        FILE *f = NULL;
        int ok = 1, n, k;
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w312_joycal_test.cfg");
        u8_DeleteFile(tmp);
        if (u8_fopen_s(&f, tmp, "w") != 0 || !f) {
            ok = 0;
        } else {
            fputs("# Kopf\r\n[input]\r\nsbc_usb=1\r\npad_dz_stick=10\r\njoy_cal5=0001:0002,X,-1,-,1,0,0\r\n"
                  "joy_calx=fremd\r\n\r\n[audio]\r\nvol=80\r\n", f);
            fclose(f);
        }
        strcpy_s(lines[0], sizeof lines[0], "joy_cal0=046D:C283,X,-26000,1500,30500,5,0");
        strcpy_s(lines[1], sizeof lines[1], "joy_cal1=046D:C283,S0,-32000,-,32000,0,1");
        ok = ok && joycal_cfg_apply(tmp, lines, 2) == 0;
        memset(buf, 0, sizeof buf);
        if (u8_fopen_s(&f, tmp, "r") == 0 && f) {
            (void)fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
        }
        ok = ok && strstr(buf, "joy_cal0=046D:C283,X") && strstr(buf, "joy_cal1=046D:C283,S0") &&
             !strstr(buf, "joy_cal5=") && strstr(buf, "joy_calx=fremd") && strstr(buf, "pad_dz_stick=10") &&
             strstr(buf, "sbc_usb=1") && strstr(buf, "[audio]") && strstr(buf, "vol=80") && strstr(buf, "# Kopf");
        n = joycal_cfg_read(tmp, back, 40);
        ok = ok && n == 2;
        for (k = 0; k < n && ok; k++) {
            unsigned short v, p;
            int a;
            ijoy_cal_t c;
            const char *eq = strchr(back[k], '=');
            ok = eq && ijoy_cal_parse(eq + 1, &v, &p, &a, &c) && v == 0x046D && p == 0xC283;
        }
        ok = ok && assist_cfg_read(tmp, back, 8) == 1; /* Assistent sieht nur pad_dz_stick */
        ok = ok && joycal_cfg_apply(tmp, lines, 0) == 0 && joycal_cfg_read(tmp, back, 40) == 0 &&
             assist_cfg_read(tmp, back, 8) == 1;
        strcpy_s(lines[2], sizeof lines[2], "pad_dz_stick=3"); /* fremder Key -> abgelehnt */
        ok = ok && joycal_cfg_apply(tmp, (const char (*)[96])lines + 2, 1) != 0 &&
             !joycal_cfg_owns("joy_cal32") && !joycal_cfg_owns("joy_calx") && joycal_cfg_owns("joy_cal31");
        u8_DeleteFile(tmp);
        if (ok) {
            W312_OK("W312 JOY-CALIB cfg (joy_calN ersetzt, fremde Zeilen/Assistent intakt)");
        } else {
            W312_FAIL("W312 JOY-CALIB cfg", "n=%d", n);
        }
    }
    /* 5: Kalibrierung im Joystick-Lerner: Achse mit kleinem Weg (+-12000,
     * Treiber/Windows-Kalibrierung daneben) lernt erst kalibriert */
    {
        lctrl_joy_learner_t L;
        imap_joy_state_t st;
        ijoy_cal_t c = { -12000, 0, 12000, 0, 0 };
        char out[48] = "", out2[48] = "";
        int idx = lctrl_bind_elem_index("aim_x"), i, r_raw = 0, r_cal = 0, v;
        for (i = 0; i < 2; i++) {
            lctrl_joy_learner_reset(&L);
            for (v = 0; v < 12; v++) {
                int r;
                memset(&st, 0, sizeof st);
                st.axis[0] = (int16_t)(v < 4 ? 0 : 12000); /* Ruhe, dann voll rechts (roh) */
                st.axis[1] = 100;
                if (i == 1) {
                    st.axis[0] = ijoy_cal_apply(&c, st.axis[0]);
                }
                r = lctrl_joy_learner_step(&L, 1, &st, 0x03, 0, idx, i ? out2 : out, 48);
                if (r) {
                    if (i) { r_cal = r; } else { r_raw = r; }
                    break;
                }
            }
        }
        if (r_raw == 0 && r_cal == 3 && strncmp(out2, "X:", 2) == 0) {
            W312_OK("W312 JOY-CALIB cal-learn (roh 12000 nicht lernbar, kalibriert X)");
        } else {
            W312_FAIL("W312 JOY-CALIB cal-learn", "raw=%d cal=%d '%s'", r_raw, r_cal, out2);
        }
    }
#undef W312_OK
#undef W312_FAIL
}

/* W432 HOTAS-AXES (GitHub #6, 0.3.1): Joystick-Achsen im Belegungsdialog.
 * Nachbau der Tester-Geraete als Fake-DirectInput (ijoy_test_*, keine
 * Hardware, keine Eingabewerte in Dateien): WingMan Force 3D (X Y RZ S0,
 * logisch 0..255, 7 Tasten, POV) und Arduino Micro (X Y + Throttle 02:BB,
 * logisch 0..65535, 8 Tasten, POV). Beide Geraete laufen gleichzeitig, je
 * 50-ms-Takt wie bind_cap_joy: ijoy_read -> lctrl_joy_learner_step. */
#define W432_ABS 0x02u
#define W432_BTN 0x04u
#define W432_POV 0x10u
#define W432_INST(n) ((unsigned)(n) << 8)
#define W432_NDEV 2
static ijoy_obj_t g_w432_o[W432_NDEV][IJOY_OBJ_MAX];
static long g_w432_rest[W432_NDEV][IJOY_OBJ_MAX];
static long g_w432_lmax[W432_NDEV];
static int g_w432_acc[W432_NDEV], g_w432_n[W432_NDEV];
static lctrl_joy_learner_t g_w432_L[W432_NDEV];

static int w432_add(ijoy_obj_t *o, int n, int kind, unsigned type, unsigned short up, unsigned short u,
                    const char *nm, long lmax, int acc)
{
    memset(&o[n], 0, sizeof o[n]);
    o[n].kind = kind;
    o[n].type = type;
    o[n].upage = up;
    o[n].usage = u;
    strncpy_s(o[n].name, sizeof o[n].name, nm, _TRUNCATE);
    if (kind <= IJOY_K_AXIS) {
        /* acc = Treiber nimmt DIPROP_RANGE an (Fake: lo == hi -> Werte
         * -32768..32767, DirectInput skaliert), sonst Rohbereich 0..lmax */
        o[n].lo = 0;
        o[n].hi = acc ? 0 : lmax;
        o[n].llo = 0;
        o[n].lhi = lmax;
    }
    o[n].read = -1;
    return n + 1;
}

static int w432_btns(ijoy_obj_t *o, int n, int count)
{
    int b;
    for (b = 0; b < count; b++) {
        n = w432_add(o, n, IJOY_K_BTN, W432_BTN | W432_INST(b), 0x09, (unsigned short)(b + 1), "Button", 0, 0);
    }
    return n;
}

/* Geraet d einrichten: 0 = WingMan Force 3D, 1 = Arduino Micro. thr_unk =
 * Arduino-Throttle mit unbekannter GUID (nur Usage 02:BB). Ruhewerte in
 * logischen Einheiten (Mitte bzw. Schub am Ende). */
static void w432_dev(int d, int acc, int thr_unk)
{
    ijoy_obj_t *o = g_w432_o[d];
    int n = 0;
    g_w432_acc[d] = acc;
    if (d == 0) {
        g_w432_lmax[d] = 255;
        n = w432_add(o, n, IJOY_K_X, W432_ABS | W432_INST(0), 0x01, 0x30, "X Axis", 255, acc);
        n = w432_add(o, n, IJOY_K_Y, W432_ABS | W432_INST(1), 0x01, 0x31, "Y Axis", 255, acc);
        n = w432_add(o, n, IJOY_K_RZ, W432_ABS | W432_INST(5), 0x01, 0x35, "Rz Axis", 255, acc);
        n = w432_add(o, n, IJOY_K_SLIDER, W432_ABS | W432_INST(6), 0x01, 0x36, "Slider", 255, acc);
        n = w432_add(o, n, IJOY_K_POV, W432_POV | W432_INST(0), 0x01, 0x39, "Hat Switch", 0, 0);
        n = w432_btns(o, n, 7);
        g_w432_rest[d][0] = g_w432_rest[d][1] = g_w432_rest[d][2] = 128;
        g_w432_rest[d][3] = 255; /* Schub ganz zurueck */
    } else {
        g_w432_lmax[d] = 65535;
        n = w432_add(o, n, IJOY_K_X, W432_ABS | W432_INST(0), 0x01, 0x30, "X", 65535, acc);
        n = w432_add(o, n, IJOY_K_Y, W432_ABS | W432_INST(1), 0x01, 0x31, "Y", 65535, acc);
        n = w432_add(o, n, thr_unk ? IJOY_K_AXIS : IJOY_K_SLIDER, W432_ABS | W432_INST(2), 0x02, 0xBB, "Throttle",
                     65535, acc);
        n = w432_add(o, n, IJOY_K_POV, W432_POV | W432_INST(0), 0x01, 0x39, "Hat Switch", 0, 0);
        n = w432_btns(o, n, 8);
        g_w432_rest[d][0] = g_w432_rest[d][1] = 32768;
        g_w432_rest[d][2] = 6000; /* Schiebepoti nahe Minimum */
    }
    g_w432_n[d] = n;
}

/* Beide Geraete einstecken (Fake) und aufzaehlen. */
static int w432_plug(void)
{
    static const char specs[IMAP_JOY_MAX][96] = { "", "", "", "" };
    int d;
    ijoy_test_begin(W432_NDEV, specs, 0u);
    for (d = 0; d < W432_NDEV; d++) {
        ijoy_test_objects(d, g_w432_o[d], g_w432_n[d]);
    }
    return ijoy_scan();
}

static void w432_put(int d, int k, long raw)
{
    long m = g_w432_lmax[d], v = raw < 0 ? 0 : raw > m ? m : raw;
    if (g_w432_acc[d]) { /* DirectInput skaliert logisch 0..m auf -32768..32767 */
        v = -32768 + (long)(((long long)v * 65535 + m / 2) / m);
    }
    ijoy_test_obj_value(d, k, v);
}

/* Ein Lernvorgang: 8 Takte Ruhe, dann bewegt sich Objekt obj von Geraet dev
 * in 4 Takten von der Ruhe auf peak (logisch) und bleibt dort; btn >= 0:
 * statt Achse diese Taste ab Takt 8 gedrueckt. noise = Rauschen auf allen
 * Achsen beider Geraete (logisch, abwechselnd +/-). Rueckgabe wie
 * lctrl_joy_learner_step, *who = Geraet, out = Teil hinter "JOYn:". */
/* Fake-Takt t setzen (auch fuer den Dialog-Selbsttest in launcher_gui.c). */
void w432_fixture_tick(int t, int dev, int obj, long peak, int btn, long noise)
{
    int d, k;
    for (d = 0; d < W432_NDEV; d++) {
        for (k = 0; k < g_w432_n[d]; k++) {
            const ijoy_obj_t *b = &g_w432_o[d][k];
            if (b->kind <= IJOY_K_AXIS) {
                long v = g_w432_rest[d][k];
                if (d == dev && k == obj && btn < 0 && t >= 8) {
                    int s = t - 8;
                    v = s >= 3 ? peak : v + (peak - v) * (s + 1) / 4;
                }
                if (noise) {
                    v += ((t + k) & 1) ? noise : -noise;
                }
                w432_put(d, k, v);
            } else if (b->kind == IJOY_K_POV) {
                ijoy_test_obj_value(d, k, -1);
            } else if (b->kind == IJOY_K_BTN) {
                ijoy_test_obj_value(d, k, (d == dev && k == btn && t >= 8) ? 1 : 0);
            }
        }
    }
}

/* WingMan (Geraet 0) + Arduino (Geraet 1) als Fake einstecken; Anzahl. */
int w432_fixture_plug(int acc, int thr_unk)
{
    w432_dev(0, acc, 0);
    w432_dev(1, acc, thr_unk);
    return w432_plug();
}

static int w432_learn(int idx, int dev, int obj, long peak, int btn, long noise, char *out, size_t cap, int *who)
{
    int t, d, r;
    *who = -1;
    out[0] = '\0';
    for (d = 0; d < W432_NDEV; d++) {
        lctrl_joy_learner_reset(&g_w432_L[d]);
    }
    for (t = 0; t < 40; t++) {
        w432_fixture_tick(t, dev, obj, peak, btn, noise);
        for (d = 0; d < W432_NDEV; d++) {
            imap_joy_state_t st;
            const ijoy_info_t *in = ijoy_info(d);
            int ok;
            if (!in) {
                continue;
            }
            ok = ijoy_read(d, &st);
            r = lctrl_joy_learner_step(&g_w432_L[d], ok, &st, in->axmask, in->npov, idx, out, cap);
            if (r) {
                *who = d;
                return r;
            }
        }
    }
    return 0;
}

static __declspec(noinline) void st_w432_hotas(int *pass_, int *fail_)
{
#define W432_OK(name) do { printf("PASS %s\n", name); (*pass_)++; } while (0)
#define W432_FAIL(name, fmt, ...) do { printf("FAIL %s: " fmt "\n", name, __VA_ARGS__); (*fail_)++; } while (0)
    /* Erwartung je Fall: Element, Geraet, Objekt, Ziel (logisch), Ergebnis */
    static const struct {
        const char *elem;
        int dev, obj;
        long peak;
        const char *want; /* Teil hinter JOYn: */
        const char *what;
    } c[] = {
        /* WingMan: Mitte 128, Weg 75 % bzw. 55 % des Halbwegs (alt: 80 % noetig) */
        { "aim_x", 0, 0, 223, "X:dz=0.05", "WingMan X Mitte->rechts 75%" },
        { "aim_y", 0, 1, 33, "Y:dz=0.05", "WingMan Y Mitte->vorn 75%" },
        { "rot", 0, 2, 198, "RZ:dz=0.05", "WingMan RZ Drehung 55%" },
        { "rot", 0, 2, 58, "RZ:dz=0.05:inv=1", "WingMan RZ Drehung links 55%" },
        { "pedal_r", 0, 3, 0, "S0:dz=0.05:inv=1", "WingMan Schub Ende->Ende" },
        /* Arduino: Mitte 32768, Weg 70 %; Schiebepoti 6000 -> 30000 (37 %) */
        { "aim_x", 1, 0, 55705, "X:dz=0.05", "Arduino X Mitte->rechts 70%" },
        { "aim_y", 1, 1, 9830, "Y:dz=0.05", "Arduino Y Mitte->vorn 70%" },
        { "pedal_r", 1, 2, 30000, "S0:dz=0.05", "Arduino Throttle 02:BB 37%" },
    };
    static const char *const mode[4] = { "DIPROP_RANGE angenommen", "Rohbereich (Software-Umrechnung)",
                                         "Throttle ohne GUID", "Rauschen +-1 %" };
    char out[64], why[600];
    int m, i, who, r, n, ok;
    for (m = 0; m < 4; m++) {
        int acc = m != 1, nok = 0, ncase = 0;
        why[0] = '\0';
        n = w432_fixture_plug(acc, m == 2);
        if (n != 2) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "%d Geraete statt 2", n);
        }
        for (i = 0; i < (int)(sizeof c / sizeof c[0]) && n == 2; i++) { /* alle Faelle, Fehler gesammelt */
            long noise = m == 3 ? (c[i].dev ? 640 : 3) : 0; /* 16 Bit: +-1 %, 8 Bit: +-3 LSB */
            int idx = lctrl_bind_elem_index(c[i].elem);
            ncase++;
            r = w432_learn(idx, c[i].dev, c[i].obj, c[i].peak, -1, noise, out, sizeof out, &who);
            if (r == 3 && who == c[i].dev && strcmp(out, c[i].want) == 0) {
                nok++;
            } else {
                size_t L = strlen(why);
                _snprintf_s(why + L, sizeof why - L, _TRUNCATE, "%s%s->'%s'", L ? "; " : "", c[i].what, out);
            }
        }
        if (n == 2) { /* Taste am Arduino (alt bei Rauschen: keine Basis -> auch keine Taste) */
            ncase++;
            r = w432_learn(lctrl_bind_elem_index("bi0"), 1, 4 + 2, 0, 4 + 2, m == 3 ? 640 : 0, out, sizeof out,
                           &who);
            if (r == 1 && who == 1 && strcmp(out, "B3") == 0) {
                nok++;
            } else {
                size_t L = strlen(why);
                _snprintf_s(why + L, sizeof why - L, _TRUNCATE, "%sArduino Taste 3->'%s'", L ? "; " : "", out);
            }
        }
        if (!why[0]) { /* Ruhe (mit Rauschen) und kleine Bewegung (10 %) lernen nichts */
            r = w432_learn(lctrl_bind_elem_index("aim_x"), 0, 0, 128, -1, m == 3 ? 3 : 0, out, sizeof out, &who);
            if (r == 0) {
                r = w432_learn(lctrl_bind_elem_index("aim_x"), 1, 0, 32768 + 6554, -1, m == 3 ? 640 : 0, out,
                               sizeof out, &who);
            }
            if (r != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Ruhe/10 %% lernte '%s' (Geraet %d)", out, who);
            }
        }
        ijoy_test_end();
        ok = !why[0];
        {
            char name[160];
            _snprintf_s(name, sizeof name, _TRUNCATE,
                        "W432 HOTAS-AXES %s (WingMan X/Y/RZ/S0 + Arduino X/Y/Throttle, Taste, Ruhe; %d/%d)", mode[m],
                        nok, ncase);
            if (ok) {
                W432_OK(name);
            } else {
                W432_FAIL(name, "%s", why);
            }
        }
    }
    /* Gamepad-Weg (HORI Flight Stick im Xbox-Modus): Stick, Drehachse mit
     * kurzem Weg, Schub am Anschlag, Trigger als Ruder. Rest: Stick Mitte,
     * Schub RY = -32768 (Annahme, Belegung je Geraet verschieden). */
    {
        static const struct {
            short lx, ly, rx, ry;
            unsigned char lt, rt;
            const char *want; /* "" = nichts lernen */
            const char *what;
        } p[] = {
            { 24000, 11000, 0, -32768, 0, 0, "LX", "Stick rechts mit Nebenweg Y 34 %" },
            { -3000, -26000, 0, -32768, 0, 0, "LY", "Stick vorn 80 %" },
            { 0, 0, 16000, -32768, 0, 0, "RX", "Drehachse 49 %" },
            { 0, 0, 0, 0, 0, 0, "RY", "Schub Anschlag->Mitte" },
            { 0, 0, 0, -32768, 0, 120, "RT", "Trigger 47 %" },
            { 20000, 20000, 0, -32768, 0, 0, "", "Diagonale" },
            { 3000, -2000, 2500, -32000, 3, 4, "", "Rauschen/kleiner Weg" },
        };
        char why[600] = "", nm[16];
        int i, k, nok = 0;
        for (i = 0; i < (int)(sizeof p / sizeof p[0]); i++) {
            lctrl_pad_t rest, cur;
            lctrl_pad_learner_t L;
            int got = 0;
            memset(&rest, 0, sizeof rest);
            rest.ry = -32768;
            lctrl_pad_learner_reset(&L);
            nm[0] = '\0';
            for (k = 0; k < 12 && !got; k++) {
                cur = rest;
                if (k & 1) { /* leichtes Rauschen in der Ruhe (+-600) */
                    cur.lx = 600;
                    cur.rx = -600;
                }
                if (k >= 4) {
                    cur.lx = p[i].lx;
                    cur.ly = p[i].ly;
                    cur.rx = p[i].rx;
                    cur.ry = p[i].ry;
                    cur.lt = p[i].lt;
                    cur.rt = p[i].rt;
                }
                got = lctrl_pad_learner_axis(&L, &cur, nm, sizeof nm);
            }
            if (got ? strcmp(nm, p[i].want) == 0 : !p[i].want[0]) {
                nok++;
            } else {
                size_t L2 = strlen(why);
                _snprintf_s(why + L2, sizeof why - L2, _TRUNCATE, "%s%s->'%s'", L2 ? "; " : "", p[i].what,
                            got ? nm : "");
            }
        }
        if (!why[0]) {
            char name[160];
            _snprintf_s(name, sizeof name, _TRUNCATE,
                        "W432 HOTAS-AXES Gamepad-Weg (Xbox-Modus: Stick, Drehachse, Schub, Trigger, Diagonale; %d/%d)",
                        nok, (int)(sizeof p / sizeof p[0]));
            W432_OK(name);
        } else {
            W432_FAIL("W432 HOTAS-AXES Gamepad-Weg", "%s", why);
        }
    }
#undef W432_OK
#undef W432_FAIL
}

static int st_file_has(const char *path, const char *needle);

/* W438 Selbsttest: Datei (bis 16 KB) lesen; -1 = fehlt. */
static int st_file_read(const char *path, char *buf, size_t cap)
{
    FILE *f = NULL;
    size_t n;
    buf[0] = '\0';
    if (u8_fopen_s(&f, path, "rb") != 0 || !f) {
        return -1;
    }
    n = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[n] = '\0';
    return (int)n;
}

static int st_file_write(const char *path, const char *text)
{
    FILE *f = NULL;
    if (u8_fopen_s(&f, path, "wb") != 0 || !f) {
        return -1;
    }
    fputs(text, f);
    fclose(f);
    return 0;
}

static int st_count(const char *hay, const char *needle)
{
    int c = 0;
    const char *p = hay;
    size_t l = strlen(needle);
    while ((p = strstr(p, needle)) != NULL) {
        c++;
        p += l;
    }
    return c;
}

/* W438 CTRL-RESET-040: Reset genau einmal, user_*.ini unveraendert, neue Installation ohne Reset. */
static int w438_ctrl_reset_selftest(const char *tmp, char *why, size_t wcap)
{
    static char a[16384], b[16384];
    char dir[1100], uc[1200], lc[1200], ini[1200], psb[96], ploc[96];
    static const char kIni[] = "# eigene Belegung (Testdaten)\r\n[buttons]\r\nbi6 = KEY:ENTER\r\n";
    launcher_settings_t s;
    int r;
    why[0] = '\0';
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw438_ctrl", tmp);
    lcfg_mkdir_p(dir);
    _snprintf_s(uc, sizeof uc, _TRUNCATE, "%s/user.cfg", dir);
    _snprintf_s(lc, sizeof lc, _TRUNCATE, "%s/user_loc.cfg", dir);
    _snprintf_s(ini, sizeof ini, _TRUNCATE, "%s/user_mein.ini", dir);
    u8_DeleteFile(uc);
    u8_DeleteFile(lc);
    /* a: neue Installation (keine user.cfg): nichts, nichts angelegt */
    r = lgame_ctrl040_reset(uc, lc, psb, sizeof psb, ploc, sizeof ploc);
    if (r != 0 || st_file_read(uc, a, sizeof a) >= 0 || lgame_ctrl040_mark(uc) != 1 || st_file_read(uc, a, sizeof a) >= 0) {
        _snprintf_s(why, wcap, _TRUNCATE, "a: neue Installation rc=%d", r);
    }
    /* b: erstes Speichern legt user.cfg an + Markierung -> danach nie ein Reset */
    if (!why[0]) {
        lcfg_defaults(&s);
        strcpy_s(s.input_profile, sizeof s.input_profile, "user_mein");
        if (lcfg_save_user(uc, &s) != 0 || lgame_ctrl040_mark(uc) != 0 || !lgame_ctrl040_marked(uc) ||
            lgame_ctrl040_reset(uc, lc, psb, sizeof psb, ploc, sizeof ploc) != 0 ||
            !st_file_has(uc, "input_profile=user_mein"))
            _snprintf_s(why, wcap, _TRUNCATE, "%s", "b: gespeicherte neue Installation wurde zurueckgesetzt");
    }
    /* c: bestehende Installation (0.3.x, ohne Markierung), eigene Belegung in beiden Spielen */
    if (!why[0]) {
        st_file_write(ini, kIni);
        st_file_write(uc, "# user.cfg\r\n[input]\r\ninput_profile=user_mein\r\nfoo=1\r\n[display]\r\nwidth=1280\r\n");
        st_file_write(lc, "# user_loc.cfg\r\n[input]\r\ninput_profile = keyboard_default\r\n");
        r = lgame_ctrl040_reset(uc, lc, psb, sizeof psb, ploc, sizeof ploc);
        st_file_read(uc, a, sizeof a);
        st_file_read(lc, b, sizeof b);
        if (r != 3 || strcmp(psb, "user_mein") != 0 || strcmp(ploc, "keyboard_default") != 0)
            _snprintf_s(why, wcap, _TRUNCATE, "c: rc=%d alt='%s'/'%s'", r, psb, ploc);
        else if (st_count(a, "input_profile=") != 1 || !strstr(a, "input_profile=default_full") ||
                 st_count(a, LGAME_KEY_CTRL040 "=1") != 1 || !strstr(a, "foo=1") || !strstr(a, "width=1280") ||
                 st_count(b, "input_profile") != 1 || !strstr(b, "input_profile=default_full") ||
                 strstr(b, LGAME_KEY_CTRL040))
            _snprintf_s(why, wcap, _TRUNCATE, "%s", "c: Dateiinhalt nach dem Reset falsch");
        else if (st_file_read(ini, b, sizeof b) < 0 || strcmp(b, kIni) != 0)
            _snprintf_s(why, wcap, _TRUNCATE, "%s", "c: user_mein.ini veraendert");
    }
    /* d: zweiter Start: nichts, Dateien bitgleich */
    if (!why[0]) {
        static char a2[16384], b2[16384];
        st_file_read(lc, b, sizeof b);
        r = lgame_ctrl040_reset(uc, lc, psb, sizeof psb, ploc, sizeof ploc);
        st_file_read(uc, a2, sizeof a2);
        st_file_read(lc, b2, sizeof b2);
        if (r != 0 || strcmp(a, a2) != 0 || strcmp(b, b2) != 0 || psb[0] || ploc[0])
            _snprintf_s(why, wcap, _TRUNCATE, "d: zweiter Start rc=%d", r);
    }
    /* e: Spieler waehlt die alte Belegung, Launcher speichert (auch eine aeltere Fassung behaelt fremde
     *    launcher_*-Zeilen): Markierung bleibt, kein erneuter Reset */
    if (!why[0]) {
        lcfg_defaults(&s);
        lcfg_load_file(uc, &s);
        strcpy_s(s.input_profile, sizeof s.input_profile, "user_mein");
        if (lcfg_save_user(uc, &s) != 0 || !lgame_ctrl040_marked(uc) ||
            lgame_ctrl040_reset(uc, lc, psb, sizeof psb, ploc, sizeof ploc) != 0 ||
            !st_file_has(uc, "input_profile=user_mein"))
            _snprintf_s(why, wcap, _TRUNCATE, "%s", "e: Reset nach Speichern erneut");
    }
    /* f: schon default_full (z. B. W431-Erststart mit 0.3.4) -> nur markiert, kein Hinweis; Legacy ohne Zeile */
    if (!why[0]) {
        u8_DeleteFile(lc);
        st_file_write(uc, "[input]\r\ninput_profile=default_full\r\n");
        r = lgame_ctrl040_reset(uc, lc, psb, sizeof psb, ploc, sizeof ploc);
        if (r != 0x100 || !lgame_ctrl040_marked(uc) || st_file_read(lc, b, sizeof b) >= 0)
            _snprintf_s(why, wcap, _TRUNCATE, "f: schon default_full rc=%d", r);
    }
    if (!why[0]) {
        st_file_write(uc, "[display]\r\nwidth=1280\r\n");
        r = lgame_ctrl040_reset(uc, lc, psb, sizeof psb, ploc, sizeof ploc);
        if (r != 1 || psb[0] || !st_file_has(uc, "input_profile=default_full"))
            _snprintf_s(why, wcap, _TRUNCATE, "f: Legacy rc=%d alt='%s'", r, psb);
    }
    u8_DeleteFile(uc);
    u8_DeleteFile(lc);
    u8_DeleteFile(ini);
    RemoveDirectoryA(dir);
    return why[0] ? 1 : 0;
}

/* W332 Selbsttest: enthaelt die Datei (bis 64 KB) den Text? */
static int st_file_has(const char *path, const char *needle)
{
    static char buf[65536];
    FILE *f = NULL;
    size_t n = 0;
    if (u8_fopen_s(&f, path, "rb") != 0 || !f) {
        return 0;
    }
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    return strstr(buf, needle) != NULL;
}

int cli_selftest(const char *client_override)
{
    /* Jeder Test meldet PASS/FAIL; Exit 0 nur wenn alle PASS. */
    int pass = 0, fail = 0;
    launcher_settings_t a, b;
    /* W150 USER-DATA: Selbsttests arbeiten in Temp-Client-Ordnern und duerfen
     * nie das echte Profil (Community: %LOCALAPPDATA%) beschreiben. */
    SetEnvironmentVariableA("SB_USERDATA", "legacy");
    sb_userdata_reset();
    sb_lang_set("de"); /* W142: feste Sprache (Fehltexte deutsch pruefen) */
    char tmp[1024], err[1024], buf[4096];
    char client[1024];
    int has_ldr;
    FILE *f;

#define T_OK(name)                                   \
    do {                                             \
        printf("PASS %s\n", name);                   \
        pass++;                                      \
    } while (0)
#define T_FAIL(name, fmt, ...)                       \
    do {                                             \
        printf("FAIL %s: " fmt "\n", name, __VA_ARGS__); \
        fail++;                                      \
    } while (0)

    /* 1: Defaults */
    lcfg_defaults(&a);
    if (a.width == 2560 && a.height == 1080 && a.fps_limit == 120 &&
        a.audio == 1 && a.audio_live == 1 && a.present_interval == 0 &&
        a.aspect_mode == 1) {
        T_OK("1 defaults");
    } else {
        T_FAIL("1 defaults", "%s", "falsche Startwerte");
    }

    /* 2: save -> load Roundtrip */
    u8_GetTempPath(tmp, sizeof tmp);
    strcat_s(tmp, sizeof tmp, "w47_lcfg_test.cfg");
    u8_DeleteFile(tmp);
    a.width = 1920;
    a.height = 1080;
    a.fps_limit = 60;
    a.audio = 0;
    a.aspect_mode = 1;
    a.edge_mode = 2; /* W107 */
    a.edge_fade_width = 8;
    a.edge_fade_strength = 90;
    a.cockpit_persp = 40; /* W191 */
    a.cockpit_panini = 30;
    a.cockpit_width = 7; /* W235 */
    if (lcfg_save_user(tmp, &a) != 0) {
        T_FAIL("2 roundtrip", "%s", "save scheiterte");
    } else {
        lcfg_defaults(&b);
        lcfg_load_file(tmp, &b);
        if (memcmp(&a, &b, sizeof a) == 0) {
            T_OK("2 roundtrip");
        } else {
            T_FAIL("2 roundtrip", "%s", "Werte ungleich nach load");
        }
    }

    /* 3: fremde Keys/Kommentare bleiben erhalten */
    f = NULL;
    if (u8_fopen_s(&f, tmp, "a") == 0 && f) {
        fputs("# Kommentar bleibt\nfremder_key=42\n", f);
        fclose(f);
    }
    lcfg_defaults(&b);
    b.width = 1280;
    b.height = 720;
    if (lcfg_save_user(tmp, &b) != 0) {
        T_FAIL("3 preserve", "%s", "save scheiterte");
    } else {
        FILE *g = NULL;
        size_t n = 0;
        memset(buf, 0, sizeof buf);
        if (u8_fopen_s(&g, tmp, "r") == 0 && g) {
            n = fread(buf, 1, sizeof buf - 1, g);
            fclose(g);
        }
        (void)n;
        if (strstr(buf, "# Kommentar bleibt") && strstr(buf, "fremder_key=42") &&
            strstr(buf, "width=1280")) {
            T_OK("3 preserve");
        } else {
            T_FAIL("3 preserve", "%s", "fremde Zeile fehlt oder Key fehlt");
        }
    }
    u8_DeleteFile(tmp);

    /* 4: --set */
    lcfg_defaults(&b);
    lcfg_apply_set(&b, "width=3440;height=1440;audio=0;unbekannt=1");
    /* COMM-SELFTEST2: nicht gesetzte Keys behalten den Edition-Standard
     * (private: Pfad, community: leer). */
    if (b.width == 3440 && b.height == 1440 && b.audio == 0 &&
        strcmp(b.media_root, SB_DEFAULT_MEDIA_ROOT) == 0 &&
        strcmp(b.xbe_path, SB_DEFAULT_XBE_PATH) == 0) {
        T_OK("4 applyset");
    } else {
        T_FAIL("4 applyset", "%s", "Keys nicht " U8_UE "bernommen");
    }

    /* 5: Validierung ok (private: echte Pfade aus den Defaults; community:
     * Standard ohne Spieldateien wird verstaendlich abgelehnt, gueltiger
     * Ordner wird angenommen - COMM-SELFTEST2) */
#if SB_EDITION_COMMUNITY
    lcfg_defaults(&b);
    if (lcfg_validate(&b, err, sizeof err) == 0 ||
        strcmp(err, LT("cfg.no_media")) != 0) { /* W172: XBE optional */
        T_FAIL("5 validate-ok", "Standard ohne Spieldateien nicht abgelehnt: %.100s", err);
    } else
#endif
    {
        st_valid_base(&b);
        if (lcfg_validate(&b, err, sizeof err) == 0) {
            T_OK("5 validate-ok");
        } else {
            T_FAIL("5 validate-ok", "%.120s", err);
        }
    }

    /* 6: Validierung schlaegt verstaendlich fehl */
    strcpy_s(b.xbe_path, sizeof b.xbe_path, "C:/gibt/es/nicht.xbe");
    strcpy_s(b.media_root, sizeof b.media_root, "C:/gibt/es/nicht");
    if (lcfg_validate(&b, err, sizeof err) != 0 && strstr(err, "existiert nicht")) {
        T_OK("6 validate-bad");
    } else {
        T_FAIL("6 validate-bad", "%s", "kein/kryptischer Fehler");
    }

    /* 7: Client-Suche */
    lcfg_find_client_dir(client_override, client, sizeof client, &has_ldr);
    if (has_ldr) {
        T_OK("7 find-client");
    } else {
        T_FAIL("7 find-client", "kein sb_ldr.exe bei '%.120s'", client);
    }

    /* 8 (W47): Strecken wird abgelehnt (Regel S3.10) */
    st_valid_base(&b);
    b.aspect_mode = 0;
    if (lcfg_validate(&b, err, sizeof err) != 0 && strstr(err, "Strecken")) {
        T_OK("8 no-stretch");
    } else {
        T_FAIL("8 no-stretch", "%s", "aspect_mode=0 nicht abgelehnt");
    }

    /* 8b (W107): Bildraender ausserhalb 0..2 / Verlauf ausserhalb abgelehnt */
    st_valid_base(&b);
    b.edge_mode = 3;
    if (lcfg_validate(&b, err, sizeof err) != 0 && strstr(err, "Breitbild")) { /* W173: Glossar "Breitbild-Raender" */
        b.edge_mode = 2;
        b.edge_fade_width = 60;
        if (lcfg_validate(&b, err, sizeof err) != 0 && strstr(err, "Verlaufsbreite")) {
            T_OK("8b edge-range");
        } else {
            T_FAIL("8b edge-range", "%s", "edge_fade_width=60 nicht abgelehnt");
        }
    } else {
        T_FAIL("8b edge-range", "%s", "edge_mode=3 nicht abgelehnt");
    }

    /* 8c (W191 UW-PERSP): Cockpit-Perspektive 0..100 gueltig, -1/101 abgelehnt;
     * Standard = Original (0) */
    st_valid_base(&b);
    lcfg_defaults(&a);
    b.cockpit_persp = 0;
    if (a.cockpit_persp == 0 && lcfg_validate(&b, err, sizeof err) == 0) {
        b.cockpit_persp = 100;
        if (lcfg_validate(&b, err, sizeof err) == 0) {
            b.cockpit_persp = 101;
            if (lcfg_validate(&b, err, sizeof err) != 0 && strstr(err, "Cockpit") &&
                (b.cockpit_persp = -1, lcfg_validate(&b, err, sizeof err) != 0)) {
                T_OK("8c cpersp-range");
            } else {
                T_FAIL("8c cpersp-range", "%s", "cockpit_persp=101/-1 nicht abgelehnt");
            }
        } else {
            T_FAIL("8c cpersp-range", "%s", "cockpit_persp=100 abgelehnt");
        }
    } else {
        T_FAIL("8c cpersp-range", "%s", "Standard != 0 oder 0 abgelehnt");
    }

    /* 8d (W235 COCKPIT-WIDTH): Cockpit-Breite 0..10 gueltig, -1/11 abgelehnt;
     * Standard = Original (0) */
    st_valid_base(&b);
    lcfg_defaults(&a);
    b.cockpit_width = 0;
    if (a.cockpit_width == 0 && lcfg_validate(&b, err, sizeof err) == 0) {
        b.cockpit_width = 10;
        if (lcfg_validate(&b, err, sizeof err) == 0) {
            b.cockpit_width = 11;
            if (lcfg_validate(&b, err, sizeof err) != 0 && strstr(err, "Cockpit") &&
                (b.cockpit_width = -1, lcfg_validate(&b, err, sizeof err) != 0)) {
                T_OK("8d cwidth-range");
            } else {
                T_FAIL("8d cwidth-range", "%s", "cockpit_width=11/-1 nicht abgelehnt");
            }
        } else {
            T_FAIL("8d cwidth-range", "%s", "cockpit_width=10 abgelehnt");
        }
    } else {
        T_FAIL("8d cwidth-range", "%s", "Standard != 0 oder 0 abgelehnt");
    }

    /* 9 (W47): fehlende + kaputte cfg sind robust */
    {
        char missing[1024];
        int keys = -1;
        u8_GetTempPath(missing, sizeof missing);
        strcat_s(missing, sizeof missing, "w47_gibt_es_nicht_12345.cfg");
        u8_DeleteFile(missing);
        lcfg_defaults(&b);
        if (lcfg_load_file_count(missing, &b, &keys) == 1 &&
            b.width == 2560) {
            /* fehlt: Defaults unberuehrt */
            char brok[1024];
            u8_GetTempPath(brok, sizeof brok);
            strcat_s(brok, sizeof brok, "w47_brok_test.cfg");
            f = NULL;
            if (u8_fopen_s(&f, brok, "w") == 0 && f) {
                fputs("das ist keine cfg-zeile\nwidth=800\n"
                      "noch mehr muell ohne gleich\nheight=600\n",
                      f);
                fclose(f);
            }
            lcfg_defaults(&b);
            keys = -1;
            if (lcfg_load_file_count(brok, &b, &keys) == 0 &&
                b.width == 800 && b.height == 600 && keys == 2) {
                T_OK("9 broken-cfg");
            } else {
                T_FAIL("9 broken-cfg", "w=%u h=%u keys=%d", b.width,
                       b.height, keys);
            }
            u8_DeleteFile(brok);
        } else {
            T_FAIL("9 broken-cfg", "%s", "fehlende Datei nicht robust");
        }
    }

    /* 10-13 (W47): Profile in einem temporaeren Client-Ordner */
    {
        char tdir[1024], ppath[1200];
        char names[8][64];
        int n;
        u8_GetTempPath(tdir, sizeof tdir);
        strcat_s(tdir, sizeof tdir, "w47_prof_test");
        _snprintf_s(ppath, sizeof ppath, _TRUNCATE, "%s/profiles/a.cfg",
                    tdir);
        u8_DeleteFile(ppath);
        _snprintf_s(ppath, sizeof ppath, _TRUNCATE, "%s/profiles/b.cfg",
                    tdir);
        u8_DeleteFile(ppath);
        _snprintf_s(ppath, sizeof ppath, _TRUNCATE,
                    "%s/profiles/standard.txt", tdir);
        u8_DeleteFile(ppath);

        lcfg_defaults(&a);
        a.width = 1920;
        a.height = 1080;
        a.fps_limit = 60;
        if (lcfg_profile_save(tdir, "b", &a, err, sizeof err) == 0 &&
            lcfg_profile_save(tdir, "a", &a, err, sizeof err) == 0) {
            lcfg_defaults(&b);
            if (lcfg_profile_load(tdir, "b", &b, err, sizeof err) == 0 &&
                memcmp(&a, &b, sizeof a) == 0) {
                n = lcfg_profile_list(tdir, names, 8);
                if (n == 2 && strcmp(names[0], "a") == 0 &&
                    strcmp(names[1], "b") == 0) {
                    T_OK("10 profile-roundtrip");
                } else {
                    T_FAIL("10 profile-roundtrip", "liste n=%d", n);
                }
            } else {
                T_FAIL("10 profile-roundtrip", "%.80s", err);
            }
        } else {
            T_FAIL("10 profile-roundtrip", "%.80s", err);
        }

        if (!lcfg_profile_name_ok("a/b") && !lcfg_profile_name_ok("") &&
            !lcfg_profile_name_ok("..") &&
            lcfg_profile_save(tdir, "x/y", &a, err, sizeof err) != 0 &&
            strstr(err, "Name") && strstr(err, "x/y")) { /* W173: Glossar */
            T_OK("11 profile-badname");
        } else {
            T_FAIL("11 profile-badname", "%s", "Name nicht abgelehnt");
        }

        if (lcfg_profile_set_default(tdir, "a", err, sizeof err) == 0) {
            char dflt[64] = { 0 };
            if (lcfg_profile_get_default(tdir, dflt, sizeof dflt) == 0 &&
                strcmp(dflt, "a") == 0 &&
                lcfg_profile_set_default(tdir, "gibt-es-nicht", err,
                                         sizeof err) != 0) {
                T_OK("12 profile-default");
            } else {
                T_FAIL("12 profile-default", "%s", "get/set falsch");
            }
        } else {
            T_FAIL("12 profile-default", "%.80s", err);
        }

        if (lcfg_profile_delete(tdir, "a", err, sizeof err) == 0) {
            char dflt[64] = { 0 };
            n = lcfg_profile_list(tdir, names, 8);
            /* "a" war Standard: Markierung muss mit weg sein. */
            if (n == 1 && strcmp(names[0], "b") == 0 &&
                lcfg_profile_get_default(tdir, dflt, sizeof dflt) != 0) {
                T_OK("13 profile-delete");
            } else {
                T_FAIL("13 profile-delete", "n=%d dflt='%s'", n, dflt);
            }
            lcfg_profile_delete(tdir, "b", NULL, 0);
        } else {
            T_FAIL("13 profile-delete", "%.80s", err);
        }
    }

    /* W218 SIMPLE-CONTROLS: aim_turn/auto_gear Standard 0, Roundtrip 1 und 0 */
    {
        int ok = 1;
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w218_simple_test.cfg");
        u8_DeleteFile(tmp);
        lcfg_defaults(&a);
        ok = a.aim_assist == 0 && a.auto_gear == 0;
        a.aim_assist = 2;
        a.auto_gear = 1;
        if (ok && lcfg_save_user(tmp, &a) == 0) {
            lcfg_defaults(&b);
            lcfg_load_file(tmp, &b);
            ok = b.aim_assist == 2 && b.auto_gear == 1;
            b.aim_assist = 0;
            if (ok && lcfg_save_user(tmp, &b) == 0) {
                lcfg_defaults(&a);
                a.aim_assist = 1;
                lcfg_load_file(tmp, &a);
                ok = a.aim_assist == 0 && a.auto_gear == 1;
            } else {
                ok = 0;
            }
        } else {
            ok = 0;
        }
        if (ok) {
            T_OK("W218 simple-controls cfg (Standard 0, Roundtrip)");
        } else {
            T_FAIL("W218 simple-controls cfg", "%s", "Werte falsch");
        }
        u8_DeleteFile(tmp);
    }

    /* W424 SB-ALLIED-SQUADS: Standard 1, Roundtrip 0 -> 1 ([gameplay]) */
    {
        int ok;
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w424_ally_test.cfg");
        u8_DeleteFile(tmp);
        lcfg_defaults(&a);
        ok = a.sb_allied_squads == 1;
        a.sb_allied_squads = 0;
        if (ok && lcfg_save_user(tmp, &a) == 0) {
            lcfg_defaults(&b);
            lcfg_load_file(tmp, &b);
            ok = b.sb_allied_squads == 0;
            b.sb_allied_squads = 1;
            if (ok && lcfg_save_user(tmp, &b) == 0) {
                lcfg_defaults(&a);
                a.sb_allied_squads = 0;
                lcfg_load_file(tmp, &a);
                ok = a.sb_allied_squads == 1;
            } else {
                ok = 0;
            }
        } else {
            ok = 0;
        }
        if (ok) {
            T_OK("W424 allied-squads cfg (Standard 1, Roundtrip)");
        } else {
            T_FAIL("W424 allied-squads cfg", "%s", "Werte falsch");
        }
        u8_DeleteFile(tmp);
    }

    /* W268 COCKPIT-HIDE: cockpit_hide Standard 0, Roundtrip 1 -> 0 ([render]) */
    {
        int ok;
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w268_chide_test.cfg");
        u8_DeleteFile(tmp);
        lcfg_defaults(&a);
        ok = a.cockpit_hide == 0;
        a.cockpit_hide = 1;
        if (ok && lcfg_save_user(tmp, &a) == 0) {
            lcfg_defaults(&b);
            lcfg_load_file(tmp, &b);
            ok = b.cockpit_hide == 1;
            b.cockpit_hide = 0;
            if (ok && lcfg_save_user(tmp, &b) == 0) {
                lcfg_defaults(&a);
                a.cockpit_hide = 1;
                lcfg_load_file(tmp, &a);
                ok = a.cockpit_hide == 0;
            } else {
                ok = 0;
            }
        } else {
            ok = 0;
        }
        if (ok) {
            T_OK("W268 cockpit_hide cfg (Standard 0, Roundtrip)");
        } else {
            T_FAIL("W268 cockpit_hide cfg", "%s", "Werte falsch");
        }
        u8_DeleteFile(tmp);
    }
    /* W319 MONITOR-VIEW: monitor_view Standard 0, Roundtrip 2 -> 1 -> 0, ungueltige Werte -> 0 ([render]) */
    {
        int ok, k;
        static const int kv[3] = { 2, 1, 0 };
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w319_mview_test.cfg");
        lcfg_defaults(&a);
        ok = a.monitor_view == 0;
        for (k = 0; k < 3 && ok; k++) {
            u8_DeleteFile(tmp);
            lcfg_defaults(&a);
            a.monitor_view = kv[k];
            ok = lcfg_save_user(tmp, &a) == 0;
            lcfg_defaults(&b);
            b.monitor_view = 7;
            if (ok) { lcfg_load_file(tmp, &b); }
            ok = ok && b.monitor_view == kv[k];
        }
        if (ok) { /* ungueltiger Wert in der Datei -> 0 */
            FILE *f = NULL;
            u8_DeleteFile(tmp);
            if (u8_fopen_s(&f, tmp, "w") == 0 && f) {
                fputs("[render]\nmonitor_view=5\n", f);
                fclose(f);
                lcfg_defaults(&b);
                lcfg_load_file(tmp, &b);
                ok = b.monitor_view == 0;
            } else {
                ok = 0;
            }
        }
        if (ok) {
            T_OK("W319 monitor_view cfg (Standard 0, Roundtrip 2/1/0, Klemmung)");
        } else {
            T_FAIL("W319 monitor_view cfg", "%s", "Werte falsch");
        }
        u8_DeleteFile(tmp);
    }
    /* W271 STICK-RELATIVE: stick_aim/stick_aim_sens (Standard position/4,
     * Roundtrip, Klemmung) + Stick-Modus je Quelle im Belegungsdialog
     * (lctrl_stick_mode_get/_set) + Aktion aim_center. */
    {
        static lctrl_bind_t sb;
        int ok = 1, ix, ir, ic;
        char why[96] = "";
        FILE *f = NULL;
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w271_stick_test.cfg");
        u8_DeleteFile(tmp);
        lcfg_defaults(&a);
        if (a.stick_aim != 0 || a.stick_aim_sens != 4) { ok = 0; strcpy_s(why, sizeof why, "Standard"); }
        a.stick_aim = 1;
        a.stick_aim_sens = 9;
        if (ok && lcfg_save_user(tmp, &a) == 0) {
            char buf[8192];
            size_t n = 0;
            lcfg_defaults(&b);
            lcfg_load_file(tmp, &b);
            if (b.stick_aim != 1 || b.stick_aim_sens != 9) { ok = 0; strcpy_s(why, sizeof why, "Roundtrip"); }
            if (u8_fopen_s(&f, tmp, "rb") == 0 && f) {
                n = fread(buf, 1, sizeof buf - 1, f);
                fclose(f);
            }
            buf[n] = '\0';
            if (ok && !strstr(buf, "relative")) { ok = 0; strcpy_s(why, sizeof why, "Datei ohne relative"); }
        } else if (ok) {
            ok = 0;
            strcpy_s(why, sizeof why, "speichern");
        }
        if (ok && (f = NULL, u8_fopen_s(&f, tmp, "wb") == 0) && f) {
            fputs("[input]\nstick_aim=position\nstick_aim_sens=99\n", f);
            fclose(f);
            lcfg_defaults(&b);
            b.stick_aim = 1;
            lcfg_load_file(tmp, &b);
            if (b.stick_aim != 0 || b.stick_aim_sens != 16) { ok = 0; strcpy_s(why, sizeof why, "position/Klemmung"); }
        }
        u8_DeleteFile(tmp);
        memset(&sb, 0, sizeof sb);
        ix = lctrl_bind_elem_index("aim_x");
        ir = lctrl_bind_elem_index("rot");
        ic = lctrl_bind_elem_index("aim_center");
        if (ok && (ix < 0 || ir < 0 || ic < 0 || kCtrlElems[ic].kind != LCTRL_ACT)) {
            ok = 0; strcpy_s(why, sizeof why, "Elemente");
        }
        if (ok) {
            lctrl_bind_set(&sb, ix, "MOUSE:X:mode=aim, PAD:LX:dz=0.15:curve=1.5, JOY0:X:dz=0.05");
            lctrl_bind_set(&sb, ir, "PAD:RX:dz=0.12");
            if (lctrl_stick_mode_get(&sb, ix) != 0 || lctrl_stick_mode_get(&sb, ir) != -1 ||
                !(lctrl_bind_detail_vis(&sb, ix) & LCTRL_VIS_SMODE) ||
                (lctrl_bind_detail_vis(&sb, ir) & LCTRL_VIS_SMODE)) {
                ok = 0; strcpy_s(why, sizeof why, "get/vis");
            }
        }
        if (ok && (lctrl_stick_mode_set(&sb, ix, 2) != 0 || lctrl_stick_mode_get(&sb, ix) != 2 ||
                   strcmp(sb.row[ix].alt[0], "MOUSE:X:mode=aim") != 0 ||
                   strcmp(sb.row[ix].alt[1], "PAD:LX:dz=0.15:curve=1.5:mode=rate") != 0 ||
                   strcmp(sb.row[ix].alt[2], "JOY0:X:dz=0.05:mode=rate") != 0)) {
            ok = 0; _snprintf_s(why, sizeof why, _TRUNCATE, "set rate: %s", sb.row[ix].alt[1]);
        }
        if (ok && (lctrl_stick_mode_set(&sb, ix, 1) != 0 || lctrl_stick_mode_get(&sb, ix) != 1 ||
                   !strstr(sb.row[ix].alt[2], ":mode=position"))) {
            ok = 0; strcpy_s(why, sizeof why, "set position");
        }
        if (ok && (lctrl_stick_mode_set(&sb, ix, 0) != 0 || lctrl_stick_mode_get(&sb, ix) != 0 ||
                   strstr(sb.row[ix].alt[1], "mode=") || lctrl_stick_mode_set(&sb, ir, 2) == 0 ||
                   lctrl_stick_src("PAD:LT:dz=0.05") || lctrl_stick_src("JOY0:Z+") ||
                   !lctrl_stick_src("PAD:RY:inv=1"))) {
            ok = 0; strcpy_s(why, sizeof why, "global/rot/Quellen");
        }
        if (ok) {
            T_OK("W271 stick-aim cfg + Stick-Modus je Quelle + aim_center");
        } else {
            T_FAIL("W271 stick-aim", "%s", why);
        }
    }

    /* W236 AIM-ASSIST: Altwert aim_turn=1 (alpha.6) -> Stufe 1; Speichern
     * schreibt aim_assist und neutralisiert aim_turn (=0). */
    {
        int ok = 0;
        FILE *f = NULL;
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w236_assist_test.cfg");
        u8_DeleteFile(tmp);
        if (u8_fopen_s(&f, tmp, "wb") == 0 && f) {
            fputs("[input]\r\naim_turn=1\r\n", f);
            fclose(f);
            lcfg_defaults(&a);
            lcfg_load_file(tmp, &a);
            ok = a.aim_assist == 1;
            if (ok && lcfg_save_user(tmp, &a) == 0) {
                lcfg_defaults(&b);
                lcfg_load_file(tmp, &b);
                ok = b.aim_assist == 1;
                b.aim_assist = 0;
                ok = ok && lcfg_save_user(tmp, &b) == 0;
                lcfg_defaults(&a);
                lcfg_load_file(tmp, &a);
                ok = ok && a.aim_assist == 0; /* aim_turn=0 geschrieben */
            } else {
                ok = 0;
            }
        }
        if (ok) {
            T_OK("W236 aim-assist cfg (Altwert aim_turn=1 -> 1, neutralisiert)");
        } else {
            T_FAIL("W236 aim-assist cfg", "%s", "Abbildung/Roundtrip falsch");
        }
        u8_DeleteFile(tmp);
    }

    /* W234 PAL50: game_tick Standard 30, Roundtrip 25 und 30, fremde Werte -> 30 */
    {
        int ok = 1;
        FILE *f = NULL;
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w234_pal50_test.cfg");
        u8_DeleteFile(tmp);
        lcfg_defaults(&a);
        ok = a.game_tick == 30;
        a.game_tick = 25;
        if (ok && lcfg_save_user(tmp, &a) == 0) {
            lcfg_defaults(&b);
            lcfg_load_file(tmp, &b);
            ok = b.game_tick == 25;
            b.game_tick = 30;
            if (ok && lcfg_save_user(tmp, &b) == 0) {
                lcfg_defaults(&a);
                a.game_tick = 25;
                lcfg_load_file(tmp, &a);
                ok = a.game_tick == 30;
            } else {
                ok = 0;
            }
        } else {
            ok = 0;
        }
        if (ok && u8_fopen_s(&f, tmp, "w") == 0 && f) { /* Handwert 50 -> Standard 30 */
            fputs("[game]\ngame_tick=50\n", f);
            fclose(f);
            lcfg_defaults(&a);
            a.game_tick = 25;
            lcfg_load_file(tmp, &a);
            ok = a.game_tick == 30;
        }
        if (ok) {
            T_OK("W234 pal50 cfg (Standard 30, Roundtrip 25/30, 50 -> 30)");
        } else {
            T_FAIL("W234 pal50 cfg", "%s", "Werte falsch");
        }
        u8_DeleteFile(tmp);
    }

    /* 14 (W78): neue Keys Roundtrip + fremde Keys bleiben erhalten */
    {
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w78_ctrl_test.cfg");
        u8_DeleteFile(tmp);
        lcfg_defaults(&a);
        strcpy_s(a.input_profile, sizeof a.input_profile, "xbox_pad_default");
        a.sbc_usb = 1;
        a.sbc_mouse_off = 0; /* W128: Roundtrip auch fuer 0 */
        a.interp_fps = 60;
        if (lcfg_save_user(tmp, &a) != 0) {
            T_FAIL("14 ctrl-roundtrip", "%s", "save scheiterte");
        } else {
            lcfg_defaults(&b);
            lcfg_load_file(tmp, &b);
            if (memcmp(&a, &b, sizeof a) == 0) {
                f = NULL;
                if (u8_fopen_s(&f, tmp, "a") == 0 && f) {
                    fputs("[input]\nfremder_ctrl_key=7\n", f);
                    fclose(f);
                }
                lcfg_defaults(&b);
                strcpy_s(b.input_profile, sizeof b.input_profile,
                         "user_mein");
                b.sbc_usb = 0;
                b.interp_fps = 0;
                if (lcfg_save_user(tmp, &b) == 0) {
                    FILE *g = NULL;
                    size_t n = 0;
                    memset(buf, 0, sizeof buf);
                    if (u8_fopen_s(&g, tmp, "r") == 0 && g) {
                        n = fread(buf, 1, sizeof buf - 1, g);
                        fclose(g);
                    }
                    (void)n;
                    if (strstr(buf, "fremder_ctrl_key=7") &&
                        strstr(buf, "input_profile=user_mein") &&
                        strstr(buf, "sbc_usb=0") &&
                        strstr(buf, "interp_fps=0")) {
                        T_OK("14 ctrl-roundtrip");
                    } else {
                        T_FAIL("14 ctrl-roundtrip", "%s", "Keys fehlen");
                    }
                } else {
                    T_FAIL("14 ctrl-roundtrip", "%s", "save 2 scheiterte");
                }
            } else {
                T_FAIL("14 ctrl-roundtrip", "%s", "Werte ungleich");
            }
        }
        u8_DeleteFile(tmp);
    }

    /* 15 (W78): Validierung der neuen Keys */
    {
        int ok = 1;
        st_valid_base(&b);
        b.interp_fps = 30;
        if (lcfg_validate(&b, err, sizeof err) == 0 ||
            !strstr(err, "Bildrate")) {
            ok = 0;
        }
        st_valid_base(&b);
        b.sbc_usb = 2;
        if (lcfg_validate(&b, err, sizeof err) == 0 ||
            !strstr(err, "sbc_usb")) {
            ok = 0;
        }
        st_valid_base(&b);
        b.sbc_mouse_off = 3; /* W128 */
        if (lcfg_validate(&b, err, sizeof err) == 0 ||
            !strstr(err, "sbc_mouse_off")) {
            ok = 0;
        }
        st_valid_base(&b);
        strcpy_s(b.input_profile, sizeof b.input_profile, "a;b");
        if (lcfg_validate(&b, err, sizeof err) == 0 ||
            !strstr(err, "Tastenbelegung")) { /* W173: Glossar "Tastenbelegung" */
            ok = 0;
        }
        st_valid_base(&b);
        strcpy_s(b.input_profile, sizeof b.input_profile, "user_mein");
        b.interp_fps = 0;
        if (lcfg_validate(&b, err, sizeof err) != 0) {
            ok = 0;
        }
        if (ok) {
            T_OK("15 ctrl-validate");
        } else {
            T_FAIL("15 ctrl-validate", "%.100s", err);
        }
    }

    /* 16 (W78): Bind-Modell parsen/setzen/speichern */
    {
        char bp[1024];
        static lctrl_bind_t bd; /* W414: static (Stapelrahmen cli_selftest) */
        char row[420];
        u8_GetTempPath(bp, sizeof bp);
        strcat_s(bp, sizeof bp, "w78_bind_test.ini");
        f = NULL;
        if (u8_fopen_s(&f, bp, "w") == 0 && f) {
            fputs("# Kommentar\n[buttons]\n"
                  "bi0 = KEY:SPACE, MOUSE:LEFT # inline\n"
                  "lockon = KEY:L\n; semikolon\nmuell ohne gleich\n"
                  "aim_x.neg = KEY:LEFT:cond=!SHIFT\n"
                  "gear.up = KEY:E, PAD:BACK+PAD:RB\n",
                  f);
            fclose(f);
        }
        lctrl_bind_init(&bd);
        if (lctrl_bind_load_file(bp, &bd) == 0 &&
            lctrl_bind_elem_index("bi0") == 0 &&
            lctrl_bind_elem_index("mainweapon") == 0 &&
            lctrl_bind_elem_index("LOCKON") == 2 &&
            lctrl_bind_elem_index("aim_x_neg") ==
                lctrl_bind_elem_index("aim_x.neg") &&
            lctrl_bind_elem_index("gibt-es-nicht") < 0) {
            lctrl_bind_row_text(&bd, 0, row, sizeof row);
            if (strcmp(row, "KEY:SPACE, MOUSE:LEFT") == 0 &&
                bd.row[2].n_alt == 1 &&
                lctrl_bind_add(&bd, 2, "PAD:LB") == 0 &&
                lctrl_bind_add(&bd, 2, "PAD:LB") == 1) {
                char sp[1024], err2[256];
                static lctrl_bind_t bd2; /* W414: static */
                u8_GetTempPath(sp, sizeof sp);
                strcat_s(sp, sizeof sp, "w78_bind_out.ini");
                u8_DeleteFile(sp);
                if (lctrl_bind_save(sp, &bd, "t", err2, sizeof err2) == 0 &&
                    lctrl_bind_load_file(sp, &bd2) == 0) {
                    char r1[420], r2[420];
                    lctrl_bind_row_text(&bd, 2, r1, sizeof r1);
                    lctrl_bind_row_text(&bd2, 2, r2, sizeof r2);
                    if (strcmp(r1, r2) == 0 &&
                        strcmp(r1, "KEY:L, PAD:LB") == 0) {
                        T_OK("16 bind-model");
                    } else {
                        T_FAIL("16 bind-model", "%.50s vs %.50s", r1, r2);
                    }
                } else {
                    T_FAIL("16 bind-model", "%.80s", err2);
                }
                u8_DeleteFile(sp);
            } else {
                T_FAIL("16 bind-model", "%.80s", row);
            }
        } else {
            T_FAIL("16 bind-model", "%s", "parse/index falsch");
        }
        u8_DeleteFile(bp);
    }

    /* 17 (W78): Element-Tabelle + Namen + Konflikte */
    {
        int i, ok = 1;
        for (i = 0; i < LCTRL_ELEM_N; i++) {
            if (lctrl_bind_elem_index(kCtrlElems[i].key) != i) {
                ok = 0;
                break;
            }
        }
        {
            char nm[32], c[4][160];
            static lctrl_bind_t bc; /* W414: static */
            int nc;
            lctrl_key_name(VK_SPACE, nm, sizeof nm);
            if (strcmp(nm, "SPACE") != 0) {
                ok = 0;
            }
            lctrl_key_name('G', nm, sizeof nm);
            if (strcmp(nm, "G") != 0) {
                ok = 0;
            }
            lctrl_key_name(VK_F5, nm, sizeof nm);
            if (strcmp(nm, "F5") != 0) {
                ok = 0;
            }
            lctrl_key_name(VK_LCONTROL, nm, sizeof nm);
            if (strcmp(nm, "LCTRL") != 0) {
                ok = 0;
            }
            lctrl_key_name(VK_RCONTROL, nm, sizeof nm);
            if (strcmp(nm, "RCTRL") != 0) {
                ok = 0;
            }
            if (!lctrl_user_rest_ok("mein") || lctrl_user_rest_ok("a/b") ||
                lctrl_user_rest_ok("") ||
                !lctrl_name_shipped("keyboard_default") ||
                !lctrl_name_shipped("xbox_pad_default") ||
                !lctrl_name_shipped("default_full") ||
                lctrl_name_shipped("user_mein")) {
                ok = 0;
            }
            lctrl_bind_init(&bc);
            lctrl_bind_set(&bc, 0, "KEY:G");
            lctrl_bind_set(&bc, 5, "KEY:G");
            lctrl_bind_set(&bc, 6, "KEY:H");
            nc = lctrl_bind_conflicts(&bc, c, 4);
            if (nc != 1 || !strstr(c[0], "KEY:G") || !strstr(c[0], "bi0") ||
                !strstr(c[0], "bi5")) {
                ok = 0;
            }
        }
        if (ok) {
            T_OK("17 bind-names");
        } else {
            T_FAIL("17 bind-names", "%s", "Tabelle/Name/Konflikt falsch");
        }
    }

    /* 18 (W78): Eingabe-Profile auflisten (*.ini, sortiert) */
    {
        char td[1024], p1[1200], p2[1200], px[1200], dd[1200];
        char names[8][64];
        int n;
        u8_GetTempPath(td, sizeof td);
        strcat_s(td, sizeof td, "w78_scan_test");
        _snprintf_s(dd, sizeof dd, _TRUNCATE, "%s/profiles", td);
        lcfg_mkdir_p(dd);
        _snprintf_s(p1, sizeof p1, _TRUNCATE, "%s/profiles/b.ini", td);
        _snprintf_s(p2, sizeof p2, _TRUNCATE, "%s/profiles/a.ini", td);
        _snprintf_s(px, sizeof px, _TRUNCATE, "%s/profiles/x.cfg", td);
        f = NULL;
        if (u8_fopen_s(&f, p1, "w") == 0 && f) {
            fputs("bi0 = KEY:G\n", f);
            fclose(f);
        }
        if (u8_fopen_s(&f, p2, "w") == 0 && f) {
            fputs("bi0 = KEY:H\n", f);
            fclose(f);
        }
        if (u8_fopen_s(&f, px, "w") == 0 && f) {
            fputs("width=1\n", f);
            fclose(f);
        }
        n = lctrl_input_profiles(td, names, 8);
        if (n == 2 && strcmp(names[0], "a") == 0 &&
            strcmp(names[1], "b") == 0) {
            T_OK("18 input-scan");
        } else {
            T_FAIL("18 input-scan", "n=%d", n);
        }
        u8_DeleteFile(px);
        u8_DeleteFile(p1);
        u8_DeleteFile(p2);
    }

    /* 19 (W79): Spielerbetrieb-Block neutralisiert Test-Vorgaben, fremde
     * Zeilen bleiben, Roundtrip der Launcher-Keys bleibt intakt. */
    {
        char pb[1024];
        int ok = 1, k;
        u8_GetTempPath(pb, sizeof pb);
        strcat_s(pb, sizeof pb, "w79_player_test.cfg");
        f = NULL;
        if (u8_fopen_s(&f, pb, "w") == 0 && f) {
            fputs("# bleibt\n[input]\nreplay_steps=f+500>73,20\n"
                  "movie_skip=1\nwidth=800\nreplay_steps=dublette\n", f);
            fclose(f);
        }
        if (lcfg_write_player_block(pb) != 0) ok = 0;
        lcfg_defaults(&a);
        a.width = 1280;
        if (ok && lcfg_save_user(pb, &a) != 0) ok = 0;
        memset(buf, 0, sizeof buf);
        f = NULL;
        if (u8_fopen_s(&f, pb, "r") == 0 && f) {
            (void)fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
        }
        for (k = 0; ok && k < lcfg_player_block_n(); k++) {
            const char *v = NULL;
            const char *key = lcfg_player_block_key(k, &v);
            char want[128];
            _snprintf_s(want, sizeof want, _TRUNCATE, "\n%s=%s\n", key, v);
            if (!strstr(buf, want)) ok = 0;
        }
        if (ok && (strstr(buf, "f+500") || strstr(buf, "dublette") ||
                   !strstr(buf, "# bleibt") || !strstr(buf, "width=1280")))
            ok = 0;
        lcfg_defaults(&b);
        lcfg_load_file(pb, &b);
        if (ok && memcmp(&a, &b, sizeof a) != 0) ok = 0;
        if (ok) {
            T_OK("19 player-block");
        } else {
            T_FAIL("19 player-block", "%.200s", buf);
        }
        u8_DeleteFile(pb);
    }

    /* 19b (W87): Maus-Modus - sb_native.cfg (relative, Test-Standard)
     * ueberdeckt den Spieler-Standard absolut nicht; user.cfg gewinnt. */
    {
        char td[1024], pp[1200];
        int ok = 1;
        u8_GetTempPath(td, sizeof td);
        strcat_s(td, sizeof td, "w87_mouse_test");
        lcfg_mkdir_p(td);
        _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s/sb_native.cfg", td);
        f = NULL;
        if (u8_fopen_s(&f, pp, "w") == 0 && f) {
            fputs("[input]\nmouse_mode=relative\nmouse_sens=4\n", f);
            fclose(f);
        } else {
            ok = 0;
        }
        _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s/user.cfg", td);
        u8_DeleteFile(pp);
        app_load_effective(td, &a, NULL, 0, NULL, "de");
        if (a.mouse_mode != 1 || a.mouse_sens != 4) ok = 0;
        a.mouse_mode = 0;
        a.mouse_sens = 9;
        if (ok && lcfg_save_user(pp, &a) != 0) ok = 0;
        app_load_effective(td, &b, NULL, 0, NULL, "de");
        if (b.mouse_mode != 0 || b.mouse_sens != 9) ok = 0;
        memset(buf, 0, sizeof buf);
        f = NULL;
        if (u8_fopen_s(&f, pp, "r") == 0 && f) {
            (void)fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
        }
        if (!strstr(buf, "\nmouse_mode=relative\n") ||
            !strstr(buf, "\nmouse_sens=9\n"))
            ok = 0;
        u8_DeleteFile(pp);
        _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s/sb_native.cfg", td);
        u8_DeleteFile(pp);
        if (ok) {
            T_OK("19b mouse-mode");
        } else {
            T_FAIL("19b mouse-mode", "mode=%d/%d sens=%d/%d", a.mouse_mode,
                   b.mouse_mode, a.mouse_sens, b.mouse_sens);
        }
    }

    /* 19c (W170 LAUNCHER-P1/B12): Startfolge (save + Spielerbetrieb-Block)
     * laesst eine feste Render-Skalierung stehen; auto bleibt auto. */
    {
        char pb[1024];
        int ok = 1;
        u8_GetTempPath(pb, sizeof pb);
        strcat_s(pb, sizeof pb, "w170_rtscale_test.cfg");
        u8_DeleteFile(pb);
        lcfg_defaults(&a);
        a.rt_scale = 2;
        a.rt_scale_dyn = 0;
        if (lcfg_save_user(pb, &a) != 0) ok = 0;
        if (ok && lcfg_write_player_block(pb) != 0) ok = 0;
        memset(buf, 0, sizeof buf);
        f = NULL;
        if (u8_fopen_s(&f, pb, "r") == 0 && f) {
            (void)fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
        } else {
            ok = 0;
        }
        if (ok && (!strstr(buf, "\nrt_scale=2\n") ||
                   strstr(buf, "rt_scale=auto")))
            ok = 0;
        lcfg_defaults(&b);
        lcfg_load_file(pb, &b);
        if (ok && (b.rt_scale != 2 || b.rt_scale_dyn != 0)) ok = 0;
        /* UI-Wert auto (Spieler-Standard) -> auto in der Datei. */
        lcfg_defaults(&a);
        if (ok && lcfg_save_user(pb, &a) != 0) ok = 0;
        if (ok && lcfg_write_player_block(pb) != 0) ok = 0;
        memset(buf, 0, sizeof buf);
        f = NULL;
        if (u8_fopen_s(&f, pb, "r") == 0 && f) {
            (void)fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
        } else {
            ok = 0;
        }
        if (ok && !strstr(buf, "\nrt_scale=auto\n")) ok = 0;
        u8_DeleteFile(pb);
        /* Ladeweg: sb_native.cfg mit rt_scale=1 (Testlaeufe) setzt den
         * Spieler-Standard nicht auf 1; user.cfg mit 2 gewinnt. */
        {
            char td[1024], sp[1200];
            u8_GetTempPath(td, sizeof td);
            strcat_s(td, sizeof td, "w170_rtscale_load");
            lcfg_mkdir_p(td);
            _snprintf_s(sp, sizeof sp, _TRUNCATE, "%s/sb_native.cfg", td);
            f = NULL;
            if (u8_fopen_s(&f, sp, "w") == 0 && f) {
                fputs("[render]\nrt_scale=1\n", f);
                fclose(f);
            } else {
                ok = 0;
            }
            _snprintf_s(sp, sizeof sp, _TRUNCATE, "%s/user.cfg", td);
            u8_DeleteFile(sp);
            app_load_effective(td, &a, NULL, 0, NULL, "de");
            if (a.rt_scale != 0 || a.rt_scale_dyn != 0) ok = 0;
            lcfg_defaults(&b);
            b.rt_scale = 2;
            if (ok && lcfg_save_user(sp, &b) != 0) ok = 0;
            app_load_effective(td, &a, NULL, 0, NULL, "de");
            if (a.rt_scale != 2) ok = 0;
            u8_DeleteFile(sp);
            _snprintf_s(sp, sizeof sp, _TRUNCATE, "%s/sb_native.cfg", td);
            u8_DeleteFile(sp);
        }
        if (ok) {
            T_OK("19c player-rtscale");
        } else {
            T_FAIL("19c player-rtscale", "%.200s", buf);
        }
    }

    /* 26 (W103 REM-FRAME, W173): [remaster]-Keys Roundtrip, Standard = Original, Ableitungen (remaster = HD-Texturen,
     * fx_enhanced = Effekte an, Platzhalter 0), Section [remaster]. W626: Texturen gehoeren nicht mehr zum Preset. */
    {
        int ok = 1;
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w103_rem_test.cfg");
        u8_DeleteFile(tmp);
        lcfg_defaults(&a);
        if (a.remaster != 0 || a.hd_textures != 0 || a.hd_scale != 4 ||
            lcfg_gfx_preset(&a, 0) != LGP_ORIGINAL) {
            ok = 0;
        }
        lcfg_gfx_apply(&a, LGP_REMASTERED);
        a.remaster = a.hd_textures = 1; /* Seite Packs: Texturen = Packs */
        lcfg_gfx_normalize(&a);
        if (a.remaster != 1 || a.hd_textures != 1 || a.fx_enhanced != 1 || a.ultrawide != 0 || a.postfx != 0 ||
            a.fx[LFX_EMBERS] != 80 || lcfg_gfx_preset(&a, 0) != LGP_REMASTERED) {
            ok = 0;
        }
        a.hd_scale = 2;
        if (ok && lcfg_save_user(tmp, &a) == 0) {
            FILE *g = NULL;
            lcfg_defaults(&b);
            lcfg_load_file(tmp, &b);
            if (memcmp(&a, &b, sizeof a) != 0) {
                ok = 0;
            }
            memset(buf, 0, sizeof buf);
            if (u8_fopen_s(&g, tmp, "r") == 0 && g) {
                (void)fread(buf, 1, sizeof buf - 1, g);
                fclose(g);
            }
            if (!strstr(buf, "[remaster]\nremaster=1\n") || !strstr(buf, "hd_scale=2") || !strstr(buf, "postfx=0") ||
                !strstr(buf, "fx_embers=80")) {
                ok = 0;
            }
            lcfg_gfx_apply(&b, LGP_ORIGINAL); /* W626: Preset laesst die Texturen stehen */
            if (b.remaster != 1 || b.hd_textures != 1 || b.fx_enhanced != 0 || lcfg_gfx_preset(&b, 0) != LGP_ORIGINAL) {
                ok = 0;
            }
            b.remaster = b.hd_textures = 0;
            if (lcfg_save_user(tmp, &b) != 0) {
                ok = 0;
            }
            lcfg_defaults(&a);
            lcfg_load_file(tmp, &a);
            if (a.remaster != 0 || a.hd_textures != 0 || a.hd_scale != 2 || a.fx[LFX_EMBERS] != 0) {
                ok = 0;
            }
            /* W114: alte cfg mit hd_scale=0 (W111 Auswahl) laeuft weiter als 4x (Freigaben gelten immer) */
            a.remaster = 1;
            a.hd_scale = 0;
            if (lcfg_save_user(tmp, &a) != 0) {
                ok = 0;
            }
            lcfg_defaults(&b);
            lcfg_load_file(tmp, &b);
            if (b.hd_scale != 4) {
                ok = 0;
            }
        } else {
            ok = 0;
        }
        u8_DeleteFile(tmp);
        if (ok) {
            T_OK("26 remaster-roundtrip");
        } else {
            T_FAIL("26 remaster-roundtrip", "%s", "Keys/Ableitungen falsch");
        }
    }

    /* 52 (W173 LAUNCHER-P4, W626 GFX-SIMPLE): Original / Enhanced / Remastered (+ Vivid) in SB und LoC - Erkennung,
     * Sollwerte = Client-Tabelle (sb_gfxpreset.h), jede Einzelaenderung -> Custom mit passender Basis, Vivid-Schalter,
     * Etikett/Bildrate/Aufloesung/Texturen unabhaengig, Effect-Pack-Ausnahme, Effekt-Stufen, Speichern/Laden. */
    {
        char why[240] = "";
        int g, i, k, r;
        for (g = 0; g < 2 && !why[0]; g++) {
            lcfg_gfx_set_loc(g);
            for (i = 0; i < SB_GP_NCODE && !why[0]; i++) {
                int c = kSbGpCode[i];
                lcfg_defaults(&a);
                lcfg_gfx_apply(&a, c);
                if (lcfg_gfx_preset(&a, 0) != c || lcfg_gfx_diff(&a, c, 0, NULL) != 0 ||
                    lcfg_gfx_vivid(&a, 0) != ((c & LGP_VIVID) != 0) || a.aa_msaa != sb_gp_msaa(c, g) ||
                    (g && a.loc_menu_glow != (LGP_COL(c) != LGP_ORIGINAL))) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Preset %d nicht erkannt (%d)", g ? "LoC" : "SB", c,
                                lcfg_gfx_preset(&a, 0));
                }
                for (k = 0; k < LGK_N && !why[0]; k++) { /* Sollwerte = Client-Tabelle */
                    int want;
                    r = sb_gp_find(lcfg_gfx_key(k));
                    if (!lcfg_gfx_owned(k)) {
                        if (r >= 0 || lcfg_gfx_preset_value(c, k) != -1) {
                            _snprintf_s(why, sizeof why, _TRUNCATE, "%s gehoert nicht zum Preset", lcfg_gfx_key(k));
                        }
                        continue;
                    }
                    want = r >= 0 ? sb_gp_val(r, c, g) : -99;
                    if (k == LGK_FX0 + LFX_INTERP) { want = want != 0; }
                    if (r < 0 || lcfg_gfx_value(&a, k) != want) {
                        _snprintf_s(why, sizeof why, _TRUNCATE, "%s P%d %s=%d, Tabelle %d", g ? "LoC" : "SB", c,
                                    lcfg_gfx_key(k), lcfg_gfx_value(&a, k), want);
                    }
                }
                for (r = 0; r < SB_GP_NEXT && !why[0]; r++) {
                    int want = sb_gp_ext_val(r, c, g);
                    if (want != SB_GP_FREE && lcfg_gfx_ext_value(&a, r) != want) {
                        _snprintf_s(why, sizeof why, _TRUNCATE, "%s P%d %s=%d statt %d", g ? "LoC" : "SB", c, kSbGpExt[r].key,
                                    lcfg_gfx_ext_value(&a, r), want);
                    }
                }
                for (k = 0; k < LGK_N && !why[0]; k++) { /* jede Einzelaenderung -> Custom, Basis bleibt nahe */
                    b = a;
                    if (!lcfg_gfx_owned(k)) {
                        continue;
                    }
                    if (k < LSHX_N) {
                        b.shx[k] = b.shx[k] == 37 ? 38 : 37;
                    } else if (k == LGK_FX0 + LFX_INTERP) {
                        b.fx[LFX_INTERP] = !b.fx[LFX_INTERP];
                    } else if (k < LGK_FX0 + LFX_N) {
                        b.fx[k - LGK_FX0] += 7;
                    } else if (k == LGK_MFX) { b.monitor_fx = !b.monitor_fx; /* W252 */
                    } else if (k == LGK_EDGE) { b.edge_mode = b.edge_mode == 2 ? 0 : 2; /* W266 */
                    } else if (k == LGK_EDGEW) { b.edge_fade_width += 4;
                    } else { b.edge_fade_strength -= 10;
                    }
                    if (lcfg_gfx_preset(&b, 0) != LGP_CUSTOM || lcfg_gfx_diff(&b, lcfg_gfx_base(&b, 0), 0, NULL) != 1) {
                        _snprintf_s(why, sizeof why, _TRUNCATE, "%s P%d: %s geaendert -> %d/Basis %d", g ? "LoC" : "SB", c,
                                    lcfg_gfx_key(k), lcfg_gfx_preset(&b, 0), lcfg_gfx_base(&b, 0));
                    }
                }
                b = a; /* nicht im Preset: Etikett (PO 7.11.), Bildrate/Aufloesung/Hz (W626), Texturen (W626) */
                b.shx[LSHX_LABEL] = 1;
                b.interp_fps = 60;
                b.rt_scale = 3;
                b.rt_scale_dyn = 1;
                b.fs_interp_match = 0;
                b.remaster = b.hd_textures = 1;
                if (!why[0] && (lcfg_gfx_preset(&b, 0) != c || lcfg_gfx_diff(&b, c, 0, NULL) != 0)) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "%s P%d: Etikett/Bildrate/Texturen machen Custom", g ? "LoC" : "SB", c);
                }
                lcfg_gfx_apply(&b, kSbGpCode[(i + 1) % SB_GP_NCODE]);
                if (!why[0] && (b.shx[LSHX_LABEL] != 1 || b.interp_fps != 60 || b.rt_scale != 3 || !b.hd_textures)) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "%s P%d: Preset setzt Etikett/Bildrate/Texturen", g ? "LoC" : "SB", c);
                }
            }
            if (!why[0]) { /* Vivid-Schalter: nicht bei Original, Wechsel Enhanced <-> Remastered behaelt ihn (Oberflaeche) */
                lcfg_defaults(&a);
                lcfg_gfx_apply(&a, LGP_ORIGINAL); /* LoC-Original = mit den Schatten des Spiels */
                if (lcfg_gfx_vivid_set(&a, 1, 0) || lcfg_gfx_preset(&a, 0) != LGP_ORIGINAL) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Vivid bei Original", g ? "LoC" : "SB");
                }
                lcfg_gfx_apply(&a, LGP_REMASTERED);
                if (!why[0] && (!lcfg_gfx_vivid_set(&a, 1, 0) || lcfg_gfx_preset(&a, 0) != (LGP_REMASTERED | LGP_VIVID) ||
                                a.shx[LSHX_CON] != 110 || a.shx[LSHX_SAT] != 110 || a.shx[LSHX_TEMP] != 6 ||
                                a.shx[LSHX_GAIN] != 105 || a.shx[LSHX_BLOOM] != 150 || a.shx[LSHX_SUN] != 140)) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Remastered + Vivid (%d)", g ? "LoC" : "SB", lcfg_gfx_preset(&a, 0));
                }
                a.shx[LSHX_SSAO] += 5; /* Custom auf Basis Remastered + Vivid: Schalter aus nimmt nur Vivid zurueck */
                if (!why[0] && (lcfg_gfx_preset(&a, 0) != LGP_CUSTOM || !lcfg_gfx_vivid(&a, 0) || !lcfg_gfx_vivid_set(&a, 0, 0) ||
                                lcfg_gfx_vivid(&a, 0) || lcfg_gfx_base(&a, 0) != LGP_REMASTERED ||
                                lcfg_gfx_diff(&a, LGP_REMASTERED, 0, NULL) != 1)) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Vivid aus bei Custom", g ? "LoC" : "SB");
                }
            }
        }
        lcfg_gfx_set_loc(0);
        if (!why[0]) { /* Effect-Pack-Ausnahme */
            lgp_mask_t lock = 0;
            int p;
            lcfg_defaults(&a);
            a.shx[LSHX_SAT] = 140;
            a.fx[LFX_EMBERS] = 200;
            p = lcfg_gfx_preset(&a, 0);
            lcfg_gfx_lock_key(&lock, "color_sat");
            k = lcfg_gfx_preset(&a, lock);
            lcfg_gfx_lock_key(&lock, "fx_embers");
            lcfg_gfx_lock_key(&lock, "unknown_key");
            if (p != LGP_CUSTOM || k != LGP_CUSTOM || lcfg_gfx_preset(&a, lock) != LGP_ORIGINAL ||
                lcfg_fx_level(&a, lock) != LGP_ORIGINAL || lcfg_fx_level(&a, 0) != LGP_CUSTOM) {
                strcpy_s(why, sizeof why, "Effect-Pack-Ausnahme");
            }
        }
        if (!why[0]) { /* Effekt-Stufen (SB 3, LoC 2), Migration fx_enhanced, Ableitungen */
            lcfg_defaults(&a);
            lcfg_fx_apply_level(&a, LGP_REMASTERED);
            if (lcfg_fx_levels() != 3 || lcfg_gfx_preset(&a, 0) != LGP_CUSTOM || lcfg_fx_level(&a, 0) != LGP_REMASTERED ||
                lcfg_gfx_base(&a, 0) != LGP_ORIGINAL) {
                strcpy_s(why, sizeof why, "Effekt-Stufe SB");
            }
            lcfg_gfx_set_loc(1);
            lcfg_defaults(&a);
            lcfg_gfx_apply(&a, LGP_REMASTERED);
            if (!why[0] && (lcfg_fx_levels() != 2 || lcfg_fx_level(&a, 0) != LGP_ENHANCED)) {
                strcpy_s(why, sizeof why, "Effekt-Stufe LoC (Remastered = Effekte von Enhanced)");
            }
            lcfg_gfx_set_loc(0);
            lcfg_defaults(&a); /* alte Datei: Remastered-Modus ohne fx-Werte */
            a.remaster = 1;
            a.hd_textures = 1;
            a.fx_enhanced = 1;
            lcfg_gfx_migrate(&a);
            if (!why[0] && (a.fx[LFX_EMBERS] != 80 || a.fx[LFX_INTERP] != 1)) {
                strcpy_s(why, sizeof why, "Migration fx_enhanced");
            }
            lcfg_defaults(&a); /* alte Datei: Original-Modus mit Haken-Resten */
            a.remaster = 0;
            a.hd_textures = 1;
            a.ultrawide = 1;
            lcfg_gfx_normalize(&a);
            if (!why[0] && (a.hd_textures || a.ultrawide || a.fx_enhanced || lcfg_gfx_preset(&a, 0) != LGP_ORIGINAL)) {
                strcpy_s(why, sizeof why, "Ableitungen");
            }
            lcfg_apply_set(&a, "monitor_fx=2"); /* W252: DIAG-Altpfad = Custom */
            if (!why[0] && (lcfg_gfx_preset(&a, 0) != LGP_CUSTOM || lcfg_gfx_base(&a, 0) != LGP_ORIGINAL)) {
                strcpy_s(why, sizeof why, "monitor_fx 2");
            }
        }
        if (!why[0]) { /* Speichern/Laden: Remastered + Vivid (SB) bleibt erkannt, Zusatzwerte bleiben */
            u8_GetTempPath(tmp, sizeof tmp);
            strcat_s(tmp, sizeof tmp, "w626_gfx.cfg");
            u8_DeleteFile(tmp);
            lcfg_defaults(&a);
            lcfg_gfx_apply(&a, LGP_REMASTERED | LGP_VIVID);
            if (lcfg_save_user(tmp, &a) != 0) {
                strcpy_s(why, sizeof why, "Speichern");
            } else {
                lcfg_defaults(&b);
                lcfg_load_file(tmp, &b);
                if (memcmp(&a, &b, sizeof a) != 0 || lcfg_gfx_preset(&b, 0) != (LGP_REMASTERED | LGP_VIVID)) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "nach Laden %d", lcfg_gfx_preset(&b, 0));
                }
            }
            u8_DeleteFile(tmp);
        }
        if (!why[0]) {
            T_OK("52 gfx-simple (Original/Enhanced/Remastered + Vivid in SB und LoC, Client-Tabelle, Custom/Basis, Vivid-Schalter, Effect Pack, Effekt-Stufen, Rundweg)");
        } else {
            T_FAIL("52 gfx-simple", "%s", why);
        }
    }

    /* 52v (W626 GFX-SIMPLE): alte cfg-Dateien funktionieren weiter. Werte der Presets bis W625 (wie gespeichert) ->
     * Erkennung nach dem Laden: Enhanced Vivid -> Enhanced + Vivid, Modern -> Remastered (LoC: + Vivid), Performance ->
     * Original (Bildrate/Aufloesung bleiben), Klare Sicht -> Custom mit ihren Werten (Basis Original), ausdrueckliches
     * Custom bleibt Custom, Remastered dezent (bis W465) -> Custom, unbekannte Schluessel ohne Wirkung. */
    {
        static const struct { int loc; const char *set; int want, base; const char *name; } kOld[] = {
            { 1, "world_contrast=110;world_sharpen=40;bloom_strength=150;cockpit_glow=100;cockpit_spill=70;cockpit_light=80;"
                 "bloom_threshold=20;aa_mode=1;color_sat=110;color_temp=6;color_gain=105;shade_shadow=1;shadow_soft=1;"
                 "shadow_sun=140;fx_light_cockpit=150;aa_msaa=4;loc_menu_glow=1;interp_fps=-1",
              LGP_ENHANCED | LGP_VIVID, -1, "LoC Enhanced Vivid" },
            { 1, "world_sharpen=40;bloom_strength=130;cockpit_glow=100;cockpit_spill=70;cockpit_light=80;bloom_threshold=20;"
                 "aa_mode=1;color_sat=95;shade_shadow=1;shadow_soft=1;shadow_sun=115;fx_light_cockpit=150;aa_msaa=4;"
                 "loc_menu_glow=1", LGP_ENHANCED, -1, "LoC Enhanced" },
            { 1, "world_contrast=110;world_sharpen=40;bloom_strength=150;cockpit_glow=100;cockpit_spill=70;cockpit_light=80;"
                 "bloom_threshold=20;aa_mode=1;color_sat=110;color_temp=6;color_gain=105;shade_shadow=1;shadow_soft=1;"
                 "shadow_sun=140;fx_light_cockpit=150;aa_msaa=4;loc_menu_glow=1;view_dist=150",
              LGP_REMASTERED | LGP_VIVID, -1, "LoC Modern" },
            { 0, "ssao=60;shade_shadow=1;shadow_soft=1;fx_embers=80;fx_light=60;fx_light_cockpit=60;fx_interp=1;aa_msaa=4;"
                 "aa_ss=150;tex_aniso=4;world_ao=100;fx_glow=100;fx_plight=100;shadow_hq=1;world_rays=50;world_hfog=50;"
                 "view_dist=150;monitor_quality=1;interp_fps=-1", LGP_REMASTERED, -1, "SB Modern" },
            { 0, "interp_fps=60;rt_scale=1;rt_scale_dyn=0;fs_interp_match=0", LGP_ORIGINAL, -1, "SB Performance" },
            { 0, "shading=0;monitor_fx=0;interp_fps=120", LGP_CUSTOM, LGP_ORIGINAL, "SB Klare Sicht" },
            { 0, "world_sharpen=60;aa_mode=3;ssao=25;color_sat=105;color_gain=103;shade_shadow=1;fx_soft=60;fx_embers=50;"
                 "fx_light=40;fx_light_cockpit=30;fx_interp=1;remaster=1;hd_textures=1;interp_fps=120",
              LGP_CUSTOM, -1, "SB Remastered dezent" },
            { 1, "world_sharpen=40;bloom_strength=130;cockpit_glow=100;cockpit_spill=70;cockpit_light=80;bloom_threshold=20;"
                 "aa_mode=1;color_sat=95;shade_shadow=1;shadow_soft=1;shadow_sun=115;fx_light_cockpit=150;aa_msaa=4;"
                 "loc_menu_glow=1;launcher_gfx_custom=1", LGP_CUSTOM, LGP_ENHANCED, "LoC Custom (ausdruecklich)" },
            { 0, "color_sat=120;gfx_vivid=1;gfx_preset=modern", LGP_CUSTOM, LGP_ORIGINAL, "SB Custom + unbekannte Schluessel" },
        };
        char why[240] = "";
        int i;
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w626_old.cfg");
        for (i = 0; i < (int)(sizeof kOld / sizeof kOld[0]) && !why[0]; i++) {
            lcfg_gfx_set_loc(kOld[i].loc);
            lcfg_defaults(&a);
            if (kOld[i].loc) { lcfg_gfx_apply(&a, LGP_ORIGINAL); } /* LoC-Original (Schatten des Spiels) als Ausgang */
            lcfg_apply_set(&a, kOld[i].set);
            u8_DeleteFile(tmp);
            if (lcfg_save_user(tmp, &a) != 0) { strcpy_s(why, sizeof why, "Speichern"); break; }
            lcfg_defaults(&b);
            b.gfx_preset_rev = 0;
            if (lcfg_load_file(tmp, &b) != 0) { strcpy_s(why, sizeof why, "Laden"); break; }
            lcfg_gfx_migrate_fps(&b);
            if (lcfg_gfx_preset(&b, 0) != kOld[i].want ||
                (kOld[i].base >= 0 && lcfg_gfx_base(&b, 0) != kOld[i].base) ||
                (i == 4 && (b.interp_fps != 60 || b.rt_scale != 1 || b.fs_interp_match != 0)) ||
                (i == 5 && (b.shx[LSHX_SHADING] != 0 || b.monitor_fx != 0 || b.interp_fps != 120)) ||
                (i == 6 && (!b.hd_textures || !b.remaster))) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Preset %d (erwartet %d), Basis %d", kOld[i].name,
                            lcfg_gfx_preset(&b, 0), kOld[i].want, lcfg_gfx_base(&b, 0));
            }
        }
        lcfg_gfx_set_loc(0);
        u8_DeleteFile(tmp);
        if (!why[0]) {
            T_OK("52v gfx-migration (Enhanced Vivid, Modern SB/LoC, Performance, Klare Sicht, Remastered dezent, Custom, unbekannte Schluessel)");
        } else {
            T_FAIL("52v gfx-migration", "%s", why);
        }
    }

    /* W266 PRESET-EDGE: Breitbild-Raender (4:3 seit W278, Breite 8 %, Staerke 100 %) gehoeren zu allen Presets; alte cfg
     * mit anderen Randwerten = Custom (Basis Original, nur Rand-Schluessel weichen ab); Preset-Wahl setzt die Raender. */
    {
        char why[96] = "", keep[8];
        int i, li;
        lgp_mask_t dm = 0;
        const lgp_mask_t em = ((lgp_mask_t)1 << LGK_EDGE) | ((lgp_mask_t)1 << LGK_EDGEW) |
                              ((lgp_mask_t)1 << LGK_EDGES);
        lcfg_defaults(&a);
        if (a.edge_mode != 1 || a.edge_fade_width != 8 || a.edge_fade_strength != 100 ||
            lcfg_gfx_preset(&a, 0) != LGP_ORIGINAL) { strcpy_s(why, sizeof why, "Standard"); }
        for (i = 0; i < SB_GP_NCODE && !why[0]; i++) {
            b = a;
            b.edge_mode = 0;
            b.edge_fade_width = 12;
            b.edge_fade_strength = 60;
            lcfg_gfx_apply(&b, kSbGpCode[i]);
            if (b.edge_mode != 1 || b.edge_fade_width != 8 || b.edge_fade_strength != 100 ||
                lcfg_gfx_diff(&b, kSbGpCode[i], 0, NULL) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Preset %d setzt Raender nicht", kSbGpCode[i]);
            }
        }
        lcfg_defaults(&b); /* alte cfg (vor W266): Rand aus bzw. 12 % -> Custom, Basis Original */
        lcfg_apply_set(&b, "edge_mode=0;edge_fade_width=12;edge_fade_strength=100");
        if (!why[0] && (lcfg_gfx_preset(&b, 0) != LGP_CUSTOM || lcfg_gfx_base(&b, 0) != LGP_ORIGINAL ||
                        lcfg_gfx_diff(&b, LGP_ORIGINAL, 0, &dm) != 2 || (dm & ~em) != 0)) {
            strcpy_s(why, sizeof why, "alte cfg aus/12");
        }
        strcpy_s(keep, sizeof keep, sb_lang_code()); /* Namen EN/DE ohne "(HD)" */
        for (li = 0; li < 2 && !why[0]; li++) {
            static const char *const nk[4] = { "gui.gfx_p_orig", "ovl.v_orig_hd", "gui.gfx_p_rem", "ovl.v_remastered" };
            sb_lang_set(li ? "de" : "en");
            for (i = 0; i < 4 && !why[0]; i++) {
                const char *t = LT(nk[i]);
                if (strstr(t, "(HD)") || strstr(t, "xperiment") || strcmp(t, i < 2 ? "Original" : "Remastered") != 0) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "Name %s %s", li ? "de" : "en", nk[i]);
                }
            }
        }
        sb_lang_set(keep);
        if (!why[0]) { T_OK("W266 preset-edge (Raender 1/8/100 in allen Presets, alte cfg Custom, Namen ohne Zusatz)"); }
        else { T_FAIL("W266 preset-edge", "%s", why); }
    }

    /* W296 PRESET-ORIG: Original = Monitor (auto) als Standard; alte Dateien (ohne gfx_preset_rev) mit dem bisherigen
     * Original 120 + fs_interp_match=1 werden beim Laden auto, jede andere Rate und jede neue Datei bleiben. W626: die
     * Bildrate gehoert nicht mehr zum Preset (jede Rate bleibt Original). */
    {
        char why[120] = "", buf2[16384] = "";
        int p;
        launcher_settings_t c;
        FILE *g = NULL;
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w296_orig.cfg");
        lcfg_defaults(&a);
        if (a.interp_fps != SB_FPS_AUTO || a.gfx_preset_rev != SB_GP_REV || lcfg_gfx_preset(&a, 0) != LGP_ORIGINAL) {
            strcpy_s(why, sizeof why, "Standard != auto/Original");
        }
        for (p = 0; p < 6 && !why[0]; p++) {
            /* 0: altes Original 120+Match -> auto; 1: alte 60 bleibt; 2: alte 120 ohne Match bleibt;
             * 3: alte 120 mit Breitbild bleibt; 4: neue Datei mit 120 bleibt (bewusst); 5: alte 144 bleibt */
            static const int fps_in[6] = { 120, 60, 120, 120, 120, 144 };
            const int want = p == 0 ? SB_FPS_AUTO : fps_in[p];
            FILE *w = NULL;
            char line[512], tmp2[1100];
            int drop = p != 4, mig;
            lcfg_defaults(&a);
            a.interp_fps = fps_in[p];
            if (p == 2) { a.fs_interp_match = 0; }
            if (p == 3) { a.edge_mode = 2; }
            u8_DeleteFile(tmp);
            if (lcfg_save_user(tmp, &a) != 0) { strcpy_s(why, sizeof why, "speichern"); break; }
            _snprintf_s(tmp2, sizeof tmp2, _TRUNCATE, "%s.old", tmp);
            u8_DeleteFile(tmp2);
            if (u8_fopen_s(&g, tmp, "r") == 0 && g && u8_fopen_s(&w, tmp2, "w") == 0 && w) {
                while (fgets(line, sizeof line, g)) {
                    if (drop && strncmp(line, SB_GP_REV_KEY "=", strlen(SB_GP_REV_KEY) + 1) == 0) { continue; }
                    fputs(line, w);
                }
            }
            if (g) { fclose(g); g = NULL; }
            if (w) { fclose(w); }
            lcfg_defaults(&b);
            b.gfx_preset_rev = 0; /* wie app_load_effective / lcfg_profile_load */
            lcfg_load_file(tmp2, &b);
            c = b;
            mig = lcfg_gfx_migrate_fps(&b);
            if (b.interp_fps != want || b.gfx_preset_rev != SB_GP_REV || mig != (p == 0) ||
                c.gfx_preset_rev != (drop ? 0 : SB_GP_REV)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Migration Fall %d: %d -> %d (rev %d, mig %d)", p, fps_in[p],
                            b.interp_fps, c.gfx_preset_rev, mig);
            }
            if (!why[0] && p != 3 && lcfg_gfx_preset(&b, 0) != LGP_ORIGINAL) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Fall %d: Bildrate macht Custom", p);
            }
            u8_DeleteFile(tmp2);
        }
        if (!why[0]) { /* gespeicherte Datei traegt den Stand, Rundweg auto */
            lcfg_defaults(&a);
            u8_DeleteFile(tmp);
            lcfg_save_user(tmp, &a);
            if (u8_fopen_s(&g, tmp, "r") == 0 && g) {
                (void)fread(buf2, 1, sizeof buf2 - 1, g);
                fclose(g);
            }
            lcfg_defaults(&b);
            b.gfx_preset_rev = 0;
            lcfg_load_file(tmp, &b);
            if (!strstr(buf2, "interp_fps=-1") || !strstr(buf2, SB_GP_REV_KEY "=1") || memcmp(&a, &b, sizeof a)) {
                strcpy_s(why, sizeof why, "Rundweg auto/gfx_preset_rev");
            }
        }
        u8_DeleteFile(tmp);
        if (!why[0]) { T_OK("W296 preset-orig (Original = Monitor auto, altes Original 120 -> auto, bewusste 60/120/144 bleiben Original, gfx_preset_rev)"); }
        else { T_FAIL("W296 preset-orig", "%s", why); }
    }

    /* W259 SETTINGS-RESET: 3-Wege-Abgleich (reine Logik). ui == base ->
     * Dateiwert (ESC "Als Standard speichern"), ui != base -> Launcher
     * gewinnt, Pfade bleiben beim Launcher. */
    {
        launcher_settings_t ui, base, disk;
        char why[96] = "";
        int n;
        lcfg_defaults(&base);
        strcpy_s(base.media_root, sizeof base.media_root, "C:/spiel");
        ui = base;
        disk = base;
        disk.shx[LSHX_LWORLD] = 150;   /* im Spiel gespeichert */
        disk.shx[LSHX_SAT] = 130;      /* im Spiel gespeichert, im Launcher auch geaendert */
        disk.cockpit_width = 4;
        strcpy_s(disk.media_root, sizeof disk.media_root, "C:/anders");
        ui.shx[LSHX_SAT] = 90;         /* Launcher-Aenderung */
        ui.width = 1600;               /* Launcher-Aenderung, Datei unveraendert */
        n = lcfg_merge_external(&ui, &base, &disk);
        if (n != 2) { _snprintf_s(why, sizeof why, _TRUNCATE, "n=%d statt 2", n); }
        if (!why[0] && (ui.shx[LSHX_LWORLD] != 150 || ui.cockpit_width != 4)) { strcpy_s(why, sizeof why, "Spielwert verloren"); }
        if (!why[0] && (ui.shx[LSHX_SAT] != 90 || ui.width != 1600)) { strcpy_s(why, sizeof why, "Launcher-Aenderung verloren"); }
        if (!why[0] && strcmp(ui.media_root, "C:/spiel") != 0) { strcpy_s(why, sizeof why, "Pfad uebernommen"); }
        if (!why[0] && lcfg_merge_external(&ui, &disk, &disk) != 0) { strcpy_s(why, sizeof why, "zweiter Abgleich nicht leer"); }
        if (!why[0]) { T_OK("W259 settings-merge (ESC-Wert bleibt, Launcher-Aenderung gewinnt, Pfade beim Launcher)"); }
        else { T_FAIL("W259 settings-merge", "%s", why); }
    }

    /* W223 FPS-RATES: Liste, auto-Aufloesung, Pruefung, Speichern, Preset, R10. */
    {
        static const int want[SB_FPS_NCHOICE] = { -1, 0, 60, 75, 90, 100, 120, 144, 165, 240 };
        static const int hz_in[] = { 0, 1, 50, 59, 60, 74, 75, 119, 143, 144, 164, 239, 240, 360 };
        static const int hz_out[] = { 60, 60, 60, 60, 60, 75, 75, 120, 144, 144, 165, 240, 240, 240 };
        static const int bad[] = { -2, 1, 30, 50, 59, 61, 120 + 1, 250, 1000 };
        int ok = 1, i;
        char e[256], why[96] = "";
        lr_env_t env;
        lr_res_t rr[LR_N];
        for (i = 0; i < SB_FPS_NCHOICE; i++) {
            if (kSbFpsChoice[i] != want[i] || sb_fps_choice_idx(want[i]) != i) { ok = 0; strcpy_s(why, sizeof why, "list"); }
            /* W227: gueltige Basis beider Editionen (community: Test-Spielordner
             * wie Fall 5; der Standard dort hat bewusst keine Spieldateien) */
            st_valid_base(&a);
            a.interp_fps = want[i];
            if (lcfg_validate(&a, e, sizeof e) != 0) { ok = 0; _snprintf_s(why, sizeof why, _TRUNCATE, "valid %d: %.60s", want[i], e); }
        }
        for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++) {
            st_valid_base(&a); /* W227: sonst lehnt community schon die Spieldaten ab */
            a.interp_fps = bad[i];
            if (lcfg_validate(&a, e, sizeof e) == 0) { ok = 0; strcpy_s(why, sizeof why, "invalid accepted"); }
        }
        for (i = 0; i < (int)(sizeof hz_in / sizeof hz_in[0]); i++) {
            if (sb_fps_auto_from_hz(hz_in[i]) != hz_out[i]) { ok = 0; strcpy_s(why, sizeof why, "auto hz"); }
        }
        /* Speichern/Laden: 120 und 144 (W626: feste Raten bleiben Original); Standard auto/Original (W296). */
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w223_fps.cfg");
        for (i = 0; i < 2; i++) {
            u8_DeleteFile(tmp);
            lcfg_defaults(&a);
            a.interp_fps = i ? 144 : 120; /* W296: auto ist jetzt Original */
            if (lcfg_save_user(tmp, &a) != 0) { ok = 0; }
            lcfg_defaults(&b);
            lcfg_load_file(tmp, &b);
            if (memcmp(&a, &b, sizeof a) || b.interp_fps != a.interp_fps) { ok = 0; strcpy_s(why, sizeof why, "roundtrip"); }
            if (lcfg_gfx_preset(&b, 0) != LGP_ORIGINAL) { /* W626: Bildrate gehoert nicht zum Preset */
                ok = 0; strcpy_s(why, sizeof why, "original");
            }
        }
        u8_DeleteFile(tmp);
        lcfg_defaults(&b);
        if (b.interp_fps != SB_FPS_AUTO || lcfg_gfx_preset(&b, 0) != LGP_ORIGINAL) { ok = 0; strcpy_s(why, sizeof why, "default"); } /* W296 */
        lcfg_gfx_apply(&b, LGP_REMASTERED); /* W626: Preset laesst die Bildrate stehen */
        if (b.interp_fps != SB_FPS_AUTO) { ok = 0; strcpy_s(why, sizeof why, "preset fps"); }
        lcfg_apply_set(&b, "interp_fps=-1");
        if (b.interp_fps != SB_FPS_AUTO) { ok = 0; strcpy_s(why, sizeof why, "set auto"); }
        /* R10: feste Rate ueber Monitor-Hz im Fenster warnt; auto/gleich/59 Hz nicht. */
        lcfg_defaults(&b);
        b.window_mode = 0;
        lrules_env_default(&env, &b);
        env.display_hz = 60;
        b.interp_fps = 75;
        lrules_eval(&env, rr);
        if (!rr[10].active) { ok = 0; strcpy_s(why, sizeof why, "r10 75@60"); }
        b.interp_fps = SB_FPS_AUTO;
        lrules_eval(&env, rr);
        if (rr[10].active) { ok = 0; strcpy_s(why, sizeof why, "r10 auto"); }
        env.display_hz = 59;
        b.interp_fps = 60;
        lrules_eval(&env, rr);
        if (rr[10].active) { ok = 0; strcpy_s(why, sizeof why, "r10 60@59"); }
        env.display_hz = 144;
        b.interp_fps = 144;
        lrules_eval(&env, rr);
        if (rr[10].active) { ok = 0; strcpy_s(why, sizeof why, "r10 144@144"); }
        if (ok) { T_OK("W223 fps-rates (auto + 30..240, validate, save/load, Custom, R10)"); }
        else { T_FAIL("W223 fps-rates", "%s", why); }
    }
    { /* W468 PERF-PACING: Bildtakt frame_pacing (Standard Monitor, Roundtrip, Pruefung, Namen, R10 mit VRR) */
        int ok = 1, i;
        char e[256], why[96] = "";
        lr_env_t env;
        lr_res_t rr[LR_N];
        lcfg_defaults(&b);
        if (b.frame_pacing != 1) { ok = 0; strcpy_s(why, sizeof why, "default"); }
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w468_pacing.cfg");
        for (i = 0; i < 3; i++) {
            u8_DeleteFile(tmp);
            lcfg_defaults(&a);
            a.frame_pacing = i;
            if (lcfg_save_user(tmp, &a) != 0) { ok = 0; }
            lcfg_defaults(&b);
            lcfg_load_file(tmp, &b);
            if (memcmp(&a, &b, sizeof a) || b.frame_pacing != i) { ok = 0; strcpy_s(why, sizeof why, "roundtrip"); }
            st_valid_base(&a);
            a.frame_pacing = i;
            if (lcfg_validate(&a, e, sizeof e) != 0) { ok = 0; _snprintf_s(why, sizeof why, _TRUNCATE, "valid %d: %.60s", i, e); }
        }
        u8_DeleteFile(tmp);
        st_valid_base(&a);
        a.frame_pacing = 3;
        if (lcfg_validate(&a, e, sizeof e) == 0) { ok = 0; strcpy_s(why, sizeof why, "3 accepted"); }
        lcfg_defaults(&b);
        lcfg_apply_set(&b, "frame_pacing=vrr");
        if (b.frame_pacing != 2) { ok = 0; strcpy_s(why, sizeof why, "set vrr"); }
        lcfg_apply_set(&b, "frame_pacing=timer");
        if (b.frame_pacing != 0) { ok = 0; strcpy_s(why, sizeof why, "set timer"); }
        /* R10: 120 auf 165 Hz warnt mit Monitor-Takt, mit VRR nicht; 240 auf 165 Hz warnt auch mit VRR */
        lcfg_defaults(&b);
        b.window_mode = 0;
        lrules_env_default(&env, &b);
        env.display_hz = 165;
        b.interp_fps = 120;
        lrules_eval(&env, rr);
        if (!rr[10].active) { ok = 0; strcpy_s(why, sizeof why, "r10 120@165"); }
        b.frame_pacing = 2;
        lrules_eval(&env, rr);
        if (rr[10].active) { ok = 0; strcpy_s(why, sizeof why, "r10 vrr 120@165"); }
        b.interp_fps = 240;
        lrules_eval(&env, rr);
        if (!rr[10].active) { ok = 0; strcpy_s(why, sizeof why, "r10 vrr 240@165"); }
        if (ok) { T_OK("W468 frame pacing (default monitor, save/load, validate, names, R10 with VRR)"); }
        else { T_FAIL("W468 frame pacing", "%s", why); }
    }

    st_w309_fpsmon(&pass, &fail); /* W309 FPS-MONITOR */
    st_sbc_trunc(&pass, &fail); /* Tastenbelegung ohne SBC */
    st_w312_joycalib(&pass, &fail); /* W312 JOY-CALIB */
    st_w432_hotas(&pass, &fail);    /* W432 HOTAS-AXES */

    /* 29 (W143): Assistent-cfg Speichern/Zuruecksetzen erhaelt fremde Zeilen */
    {
        static const char *own[] = { "sbc_cal_rot", "sbc_dead_rot", "pad_dz_stick" };
        char lines[4][96], back[8][96];
        int ok = 1, n;
        size_t i;
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w143_assist_cfg_test.cfg");
        u8_DeleteFile(tmp);
        if (u8_fopen_s(&f, tmp, "w") != 0 || !f) {
            ok = 0;
        } else {
            fputs("# Kopf\r\n[video]\r\nfs_hz=120\r\n\r\n[input]\r\nsbc_usb=1\r\n"
                  "sbc_cal_rot=-100,0,100\r\nsbc_dead_rot=5\r\npad_dz_stick=10\r\n"
                  "fremd=1\r\n\r\n[audio]\r\nvol=80\r\n", f);
            fclose(f);
        }
        strcpy_s(lines[0], sizeof lines[0], "sbc_cal_rot=0,0,240");
        strcpy_s(lines[1], sizeof lines[1], "sbc_dead_rot=7");
        strcpy_s(lines[2], sizeof lines[2], "pad_dz_stick=15");
        if (assist_cfg_apply(tmp, lines, 3) != 0) {
            ok = 0;
        }
        memset(buf, 0, sizeof buf);
        if (u8_fopen_s(&f, tmp, "r") == 0 && f) {
            (void)fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
        }
        /* Eigene Zeilen ersetzt, fremde Zeilen + Abschnitte intakt. */
        if (!strstr(buf, "sbc_cal_rot=0,0,240") || !strstr(buf, "sbc_dead_rot=7") ||
            !strstr(buf, "pad_dz_stick=15") || !strstr(buf, "fremd=1") ||
            !strstr(buf, "sbc_usb=1") || !strstr(buf, "[audio]") ||
            !strstr(buf, "vol=80") || !strstr(buf, "# Kopf")) {
            ok = 0;
        }
        if (assist_cfg_reset(tmp) != 0) {
            ok = 0;
        }
        memset(buf, 0, sizeof buf);
        if (u8_fopen_s(&f, tmp, "r") == 0 && f) {
            (void)fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
        }
        /* Eigene Zeilen weg, fremde Zeilen + Abschnitte intakt. */
        for (i = 0; i < sizeof own / sizeof own[0]; i++) {
            if (strstr(buf, own[i])) {
                ok = 0;
            }
        }
        if (!strstr(buf, "fremd=1") || !strstr(buf, "sbc_usb=1") ||
            !strstr(buf, "[audio]") || !strstr(buf, "vol=80")) {
            ok = 0;
        }
        /* assist_cfg_read liest das Geschriebene zurueck. */
        if (assist_cfg_apply(tmp, lines, 3) != 0) {
            ok = 0;
        }
        n = assist_cfg_read(tmp, back, 8);
        if (n != 3 || strcmp(back[0], "sbc_cal_rot=0,0,240") != 0 ||
            strcmp(back[1], "sbc_dead_rot=7") != 0 ||
            strcmp(back[2], "pad_dz_stick=15") != 0) {
            ok = 0;
        }
        u8_DeleteFile(tmp);
        if (ok) {
            T_OK("29 assist-cfg");
        } else {
            T_FAIL("29 assist-cfg", "%s", "Speichern/Ruecksetzen falsch");
        }
    }

    /* 40 (W159): Start-Parameter je Weg (Bildschirm/VR), user.cfg bleibt. */
    {
        char set_args[128], cmd[3600], before[4096], after[4096];
        size_t nb = 0, na = 0;
        int ok = 1;
        FILE *g = NULL;
        lcfg_defaults(&b);
        if (strcmp(b.vr_preview, "left") != 0) { /* Standard ein Auge */
            ok = 0;
        }
        app_vr_set_args(0, b.vr_preview, set_args, sizeof set_args);
        if (strcmp(set_args, "vr_enable=0") != 0) {
            ok = 0;
        }
        app_vr_set_args(1, "sbs", set_args, sizeof set_args);
        if (strcmp(set_args, "vr_enable=1;vr_preview=sbs") != 0) {
            ok = 0;
        }
        app_vr_set_args(1, "", set_args, sizeof set_args);
        if (strcmp(set_args, "vr_enable=1;vr_preview=left") != 0) {
            ok = 0;
        }
        /* user.cfg mit gespeichertem vr_enable=1: Start baut nur die
         * Kommandozeile, die Datei bleibt Byte-fuer-Byte gleich. */
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w159_launch_test.cfg");
        u8_DeleteFile(tmp);
        b.vr_enable = 1;
        strcpy_s(b.vr_preview, sizeof b.vr_preview, "sbs");
        if (lcfg_save_user(tmp, &b) != 0) {
            ok = 0;
        } else {
            if (u8_fopen_s(&g, tmp, "r") == 0 && g) {
                nb = fread(before, 1, sizeof before - 1, g);
                fclose(g);
                g = NULL;
            }
            before[nb] = '\0';
            app_vr_set_args(0, b.vr_preview, set_args, sizeof set_args);
            app_client_cmdline("C:/client", "D:/default.xbe",
                               set_args, cmd, sizeof cmd);
            if (!strstr(cmd, "--set \"vr_enable=0\"") ||
                !strstr(cmd, "--xbe")) {
                ok = 0;
            }
            app_vr_set_args(1, b.vr_preview, set_args, sizeof set_args);
            app_client_cmdline("C:/client", "D:/default.xbe",
                               set_args, cmd, sizeof cmd);
            if (!strstr(cmd, "--set \"vr_enable=1;vr_preview=sbs\"")) {
                ok = 0;
            }
            if (u8_fopen_s(&g, tmp, "r") == 0 && g) {
                na = fread(after, 1, sizeof after - 1, g);
                fclose(g);
                g = NULL;
            }
            if (nb == 0 || na != nb || memcmp(before, after, nb) != 0 ||
                !strstr(before, "vr_enable=1")) {
                ok = 0;
            }
        }
        u8_DeleteFile(tmp);
        if (ok) {
            T_OK("40 vr-launch");
        } else {
            T_FAIL("40 vr-launch", "%s", "Start-Parameter/user.cfg falsch");
        }
    }

    /* 41 (W159): Bind-Aktion vr_recenter speichern + laden. */
    {
        static lctrl_bind_t b1, b2; /* W414: static, je ~31 KB (Stapelrahmen cli_selftest) */
        char row[256], conf[4][160], err2[256];
        int ok = 1, n, vr, bi0;
        vr = lctrl_bind_elem_index("vr_recenter");
        bi0 = lctrl_bind_elem_index("bi0");
        if (vr < 0 || vr >= LCTRL_ELEM_N || bi0 < 0 ||
            kCtrlElems[vr].kind != LCTRL_ACT ||
            strcmp(kCtrlElems[vr].key, "vr_recenter") != 0) {
            ok = 0;
        } else {
            lctrl_bind_init(&b1);
            if (lctrl_bind_set(&b1, vr, "KEY:F8, SBC:CHAFF") != 0) {
                ok = 0;
            }
            lctrl_bind_row_text(&b1, vr, row, sizeof row);
            if (!strstr(row, "KEY:F8") || !strstr(row, "SBC:CHAFF")) {
                ok = 0;
            }
            u8_GetTempPath(tmp, sizeof tmp);
            strcat_s(tmp, sizeof tmp, "w159_bind_test.ini");
            u8_DeleteFile(tmp);
            if (lctrl_bind_save(tmp, &b1, "keyboard_default", err2,
                                sizeof err2) != 0) {
                ok = 0;
            } else {
                memset(buf, 0, sizeof buf);
                if (u8_fopen_s(&f, tmp, "r") == 0 && f) {
                    (void)fread(buf, 1, sizeof buf - 1, f);
                    fclose(f);
                }
                if (!strstr(buf, "[vr]") ||
                    !strstr(buf, "vr_recenter = KEY:F8, SBC:CHAFF")) {
                    ok = 0;
                }
                lctrl_bind_init(&b2);
                if (lctrl_bind_load_file(tmp, &b2) != 0) {
                    ok = 0;
                } else {
                    char row2[256];
                    lctrl_bind_row_text(&b2, vr, row2, sizeof row2);
                    if (strcmp(row, row2) != 0) {
                        ok = 0;
                    }
                }
            }
            u8_DeleteFile(tmp);
            /* Konflikt-Suche sieht die neue Zeile (gleiche Quelle). */
            lctrl_bind_init(&b1);
            lctrl_bind_set(&b1, bi0, "KEY:F8");
            lctrl_bind_set(&b1, vr, "KEY:F8");
            n = lctrl_bind_conflicts(&b1, conf, 4);
            if (n < 1 || !strstr(conf[0], "KEY:F8") ||
                !strstr(conf[0], "vr_recenter")) {
                ok = 0;
            }
            /* SBC-Erkennung fuer die Doppelbelegungs-Warnung. */
            if (!lctrl_bind_alt_is_sbc("SBC:CHAFF") ||
                !lctrl_bind_alt_is_sbc("sbc:bi5+KEY:X") ||
                lctrl_bind_alt_is_sbc("KEY:F8") ||
                lctrl_bind_alt_is_sbc("PAD:RB") ||
                lctrl_bind_alt_is_sbc("SBCX:1") ||
                lctrl_bind_alt_is_sbc(NULL)) {
                ok = 0;
            }
        }
        if (ok) {
            T_OK("41 vr-bind");
        } else {
            T_FAIL("41 vr-bind", "%s", "Aktion speichern/laden falsch");
        }
    }

    /* 57 (W188 GAME-MENU): Client-Aktion pause - Element, Abschnitt [client],
     * Tastenname PAUSE, Konflikt mit einem Spiel-Element wird gemeldet. */
    {
        static lctrl_bind_t b1, b2; /* W414: static, je ~31 KB (Stapelrahmen cli_selftest) */
        char row[256], conf[4][160], err2[256], nm[32];
        int ok = 1, n, pa, bi0;
        const char *why = "";
        pa = lctrl_bind_elem_index("pause");
        bi0 = lctrl_bind_elem_index("bi0");
        lctrl_key_name(VK_PAUSE, nm, sizeof nm);
        if (pa < 0 || bi0 < 0 || kCtrlElems[pa].kind != LCTRL_ACT || strcmp(nm, "PAUSE") != 0) {
            ok = 0; why = "Element/Tastenname";
        } else {
            lctrl_bind_init(&b1);
            lctrl_bind_set(&b1, pa, "KEY:PAUSE, PAD:BACK+PAD:Y");
            lctrl_bind_row_text(&b1, pa, row, sizeof row);
            u8_GetTempPath(tmp, sizeof tmp);
            strcat_s(tmp, sizeof tmp, "w188_bind_test.ini");
            u8_DeleteFile(tmp);
            if (lctrl_bind_save(tmp, &b1, "keyboard_default", err2, sizeof err2) != 0) {
                ok = 0; why = "speichern";
            } else {
                memset(buf, 0, sizeof buf);
                if (u8_fopen_s(&f, tmp, "r") == 0 && f) {
                    (void)fread(buf, 1, sizeof buf - 1, f);
                    fclose(f);
                }
                if (!strstr(buf, "[client]") || !strstr(buf, "pause = KEY:PAUSE, PAD:BACK+PAD:Y")) {
                    ok = 0; why = "Abschnitt [client]";
                }
                lctrl_bind_init(&b2);
                if (lctrl_bind_load_file(tmp, &b2) != 0) {
                    ok = 0; why = "laden";
                } else {
                    char row2[256];
                    lctrl_bind_row_text(&b2, pa, row2, sizeof row2);
                    if (strcmp(row, row2) != 0) { ok = 0; why = "laden != speichern"; }
                }
            }
            u8_DeleteFile(tmp);
            lctrl_bind_init(&b1);
            lctrl_bind_set(&b1, bi0, "KEY:P");
            lctrl_bind_set(&b1, pa, "KEY:P");
            n = lctrl_bind_conflicts(&b1, conf, 4);
            if (n < 1 || !strstr(conf[0], "KEY:P") || !strstr(conf[0], "pause")) {
                ok = 0; why = "Konflikt nicht gemeldet";
            }
        }
        if (ok) {
            T_OK("57 pause-bind");
        } else {
            T_FAIL("57 pause-bind", "%s", why);
        }
    }

    /* 60 (W195 PHOTO-MODE): Client-Aktion photo - Element, Abschnitt [client],
     * Tastenname F12, Rundweg, Konflikt mit einem Spiel-Element wird gemeldet. */
    {
        static lctrl_bind_t b1, b2; /* W414: static, je ~31 KB (Stapelrahmen cli_selftest) */
        char row[256], conf[4][160], err2[256], nm[32];
        int ok = 1, n, ph, bi0;
        const char *why = "";
        ph = lctrl_bind_elem_index("photo");
        bi0 = lctrl_bind_elem_index("bi0");
        lctrl_key_name(VK_F12, nm, sizeof nm);
        if (ph < 0 || bi0 < 0 || kCtrlElems[ph].kind != LCTRL_ACT || strcmp(nm, "F12") != 0) {
            ok = 0; why = "Element/Tastenname";
        } else {
            lctrl_bind_init(&b1);
            lctrl_bind_set(&b1, ph, "KEY:F12, PAD:BACK+PAD:LB");
            lctrl_bind_row_text(&b1, ph, row, sizeof row);
            u8_GetTempPath(tmp, sizeof tmp);
            strcat_s(tmp, sizeof tmp, "w195_bind_test.ini");
            u8_DeleteFile(tmp);
            if (lctrl_bind_save(tmp, &b1, "keyboard_default", err2, sizeof err2) != 0) {
                ok = 0; why = "speichern";
            } else {
                memset(buf, 0, sizeof buf);
                if (u8_fopen_s(&f, tmp, "r") == 0 && f) {
                    (void)fread(buf, 1, sizeof buf - 1, f);
                    fclose(f);
                }
                if (!strstr(buf, "[client]") || !strstr(buf, "photo = KEY:F12, PAD:BACK+PAD:LB")) {
                    ok = 0; why = "Abschnitt [client]";
                }
                lctrl_bind_init(&b2);
                if (lctrl_bind_load_file(tmp, &b2) != 0) {
                    ok = 0; why = "laden";
                } else {
                    char row2[256];
                    lctrl_bind_row_text(&b2, ph, row2, sizeof row2);
                    if (strcmp(row, row2) != 0) { ok = 0; why = "laden != speichern"; }
                }
            }
            u8_DeleteFile(tmp);
            lctrl_bind_init(&b1);
            lctrl_bind_set(&b1, bi0, "KEY:F12");
            lctrl_bind_set(&b1, ph, "KEY:F12");
            n = lctrl_bind_conflicts(&b1, conf, 4);
            if (n < 1 || !strstr(conf[0], "KEY:F12") || !strstr(conf[0], "photo")) {
                ok = 0; why = "Konflikt nicht gemeldet";
            }
        }
        if (ok) {
            T_OK("60 photo-bind");
        } else {
            T_FAIL("60 photo-bind", "%s", why);
        }
    }

    {
        static lctrl_bind_t b1, b2; /* W414: static, je ~31 KB (Stapelrahmen cli_selftest) */
        char row[256], conf[4][160], err2[256], nm[32];
        int ok = 1, n, ph, bi0;
        const char *why = "";
        ph = lctrl_bind_elem_index("feedback_shot");
        bi0 = lctrl_bind_elem_index("bi0");
        lctrl_key_name(VK_F11, nm, sizeof nm);
        if (ph < 0 || bi0 < 0 || kCtrlElems[ph].kind != LCTRL_ACT || strcmp(nm, "F11") != 0) {
            ok = 0; why = "Element/Tastenname";
        } else {
            lctrl_bind_init(&b1);
            lctrl_bind_set(&b1, ph, "KEY:F11, PAD:BACK+PAD:LB");
            lctrl_bind_row_text(&b1, ph, row, sizeof row);
            u8_GetTempPath(tmp, sizeof tmp);
            strcat_s(tmp, sizeof tmp, "w211_feedback_shot_bind_test.ini");
            u8_DeleteFile(tmp);
            if (lctrl_bind_save(tmp, &b1, "keyboard_default", err2, sizeof err2) != 0) {
                ok = 0; why = "speichern";
            } else {
                memset(buf, 0, sizeof buf);
                if (u8_fopen_s(&f, tmp, "r") == 0 && f) {
                    (void)fread(buf, 1, sizeof buf - 1, f);
                    fclose(f);
                }
                if (!strstr(buf, "[client]") || !strstr(buf, "feedback_shot = KEY:F11, PAD:BACK+PAD:LB")) {
                    ok = 0; why = "Abschnitt [client]";
                }
                lctrl_bind_init(&b2);
                if (lctrl_bind_load_file(tmp, &b2) != 0) {
                    ok = 0; why = "laden";
                } else {
                    char row2[256];
                    lctrl_bind_row_text(&b2, ph, row2, sizeof row2);
                    if (strcmp(row, row2) != 0) { ok = 0; why = "laden != speichern"; }
                }
            }
            u8_DeleteFile(tmp);
            lctrl_bind_init(&b1);
            lctrl_bind_set(&b1, bi0, "KEY:F11");
            lctrl_bind_set(&b1, ph, "KEY:F11");
            n = lctrl_bind_conflicts(&b1, conf, 4);
            if (n < 1 || !strstr(conf[0], "KEY:F11") || !strstr(conf[0], "feedback_shot")) {
                ok = 0; why = "Konflikt nicht gemeldet";
            }
        }
        if (ok) {
            T_OK("W211 feedback_shot-bind");
        } else {
            T_FAIL("W211 feedback_shot-bind", "%s", why);
        }
    }

    {
        static lctrl_bind_t b1, b2; /* W414: static, je ~31 KB (Stapelrahmen cli_selftest) */
        char row[256], conf[4][160], err2[256], nm[32];
        int ok = 1, n, ph, bi0;
        const char *why = "";
        ph = lctrl_bind_elem_index("feedback_clip");
        bi0 = lctrl_bind_elem_index("bi0");
        lctrl_key_name(VK_F9, nm, sizeof nm);
        if (ph < 0 || bi0 < 0 || kCtrlElems[ph].kind != LCTRL_ACT || strcmp(nm, "F9") != 0) {
            ok = 0; why = "Element/Tastenname";
        } else {
            lctrl_bind_init(&b1);
            lctrl_bind_set(&b1, ph, "KEY:F9, PAD:BACK+PAD:LB");
            lctrl_bind_row_text(&b1, ph, row, sizeof row);
            u8_GetTempPath(tmp, sizeof tmp);
            strcat_s(tmp, sizeof tmp, "w211_feedback_clip_bind_test.ini");
            u8_DeleteFile(tmp);
            if (lctrl_bind_save(tmp, &b1, "keyboard_default", err2, sizeof err2) != 0) {
                ok = 0; why = "speichern";
            } else {
                memset(buf, 0, sizeof buf);
                if (u8_fopen_s(&f, tmp, "r") == 0 && f) {
                    (void)fread(buf, 1, sizeof buf - 1, f);
                    fclose(f);
                }
                if (!strstr(buf, "[client]") || !strstr(buf, "feedback_clip = KEY:F9, PAD:BACK+PAD:LB")) {
                    ok = 0; why = "Abschnitt [client]";
                }
                lctrl_bind_init(&b2);
                if (lctrl_bind_load_file(tmp, &b2) != 0) {
                    ok = 0; why = "laden";
                } else {
                    char row2[256];
                    lctrl_bind_row_text(&b2, ph, row2, sizeof row2);
                    if (strcmp(row, row2) != 0) { ok = 0; why = "laden != speichern"; }
                }
            }
            u8_DeleteFile(tmp);
            lctrl_bind_init(&b1);
            lctrl_bind_set(&b1, bi0, "KEY:F9");
            lctrl_bind_set(&b1, ph, "KEY:F9");
            n = lctrl_bind_conflicts(&b1, conf, 4);
            if (n < 1 || !strstr(conf[0], "KEY:F9") || !strstr(conf[0], "feedback_clip")) {
                ok = 0; why = "Konflikt nicht gemeldet";
            }
        }
        if (ok) {
            T_OK("W211 feedback_clip-bind");
        } else {
            T_FAIL("W211 feedback_clip-bind", "%s", why);
        }
    }

    /* 54 (W183 VR-FIX3): VR-Leistungs-Preset <-> Werte (Spiegel der Client-
     * Tabelle kVrPreset), Standard "Ausgewogen", Speichern/Laden. */
    {
        static const int want[4][6] = { { 0 }, { 65, 72, 50, 1, 0, 1 }, { 80, 0, 100, 1, 1, 2 }, { 100, 0, 100, 0, 1, 0 } };
        launcher_settings_t v1, v2;
        int ok = 1, pr, k;
        char why[96] = "";
        lcfg_defaults(&v1);
        if (v1.vr_preset != 2 || v1.vr_render_scale != 80 || lcfg_vr_preset_match(&v1) != 2) {
            ok = 0; strcpy_s(why, sizeof why, "Standard nicht Ausgewogen/80 %");
        }
        for (pr = 1; ok && pr <= 3; pr++) {
            for (k = 0; k < 6; k++) {
                if (lcfg_vr_preset_value(pr, k) != want[pr][k]) {
                    ok = 0; _snprintf_s(why, sizeof why, _TRUNCATE, "Tabelle Preset %d Wert %d", pr, k);
                }
            }
            lcfg_vr_preset_apply(&v1, pr);
            if (lcfg_vr_preset_match(&v1) != pr || v1.vr_preset != pr) {
                ok = 0; _snprintf_s(why, sizeof why, _TRUNCATE, "apply/match Preset %d", pr);
            }
        }
        lcfg_vr_preset_apply(&v1, 1);
        v1.vr_render_scale = 90;
        if (ok && lcfg_vr_preset_match(&v1) != 0) { ok = 0; strcpy_s(why, sizeof why, "eigene Werte nicht erkannt"); }
        lcfg_vr_preset_apply(&v1, 1);
        u8_GetTempPath(tmp, sizeof tmp);
        strcat_s(tmp, sizeof tmp, "w183_vrperf_test.cfg");
        u8_DeleteFile(tmp);
        if (ok && lcfg_save_user(tmp, &v1) != 0) { ok = 0; strcpy_s(why, sizeof why, "save scheiterte"); }
        if (ok) {
            memset(buf, 0, sizeof buf);
            f = NULL;
            if (u8_fopen_s(&f, tmp, "r") == 0 && f) { (void)fread(buf, 1, sizeof buf - 1, f); fclose(f); }
            lcfg_defaults(&v2);
            lcfg_load_file(tmp, &v2);
            if (!strstr(buf, "vr_preset=1") || !strstr(buf, "vr_render_scale=65") || !strstr(buf, "vr_refresh_hz=72") ||
                !strstr(buf, "vr_world_tick=1") || !strstr(buf, "vr_shading=0")) {
                ok = 0; strcpy_s(why, sizeof why, "Schluessel fehlen in user.cfg");
            } else if (v2.vr_preset != 1 || v2.vr_render_scale != 65 || v2.vr_mirror_res != 50 || v2.vr_rt_scale != 1 ||
                       lcfg_vr_preset_match(&v2) != 1) {
                ok = 0; strcpy_s(why, sizeof why, "Werte nach Laden ungleich");
            }
        }
        u8_DeleteFile(tmp);
        if (ok) {
            T_OK("54 vr-perf");
        } else {
            T_FAIL("54 vr-perf", "%s", why);
        }
    }

    /* 46 (W172 LAUNCHER-P6): Spieldaten-Validierung. Abbild hat Vorrang
     * (ungueltig -> Abbild-Fehler, Ordnerfelder egal); Ordner ohne
     * XBE-Feld -> <Ordner>/default.xbe abgeleitet, user.cfg bekommt den
     * aufgeloesten Pfad; Ordner ohne default.xbe -> cfg.no_xbe; nichts
     * gesetzt -> cfg.no_media; ein gesetztes Feld bleibt massgeblich. */
    {
        char gd[1024], gx[1200], gm[1200], cfgp[1200], eff[1024], want[1300];
        int ok = 1;
        char why[200] = "";
        u8_GetTempPath(gd, sizeof gd);
        strcat_s(gd, sizeof gd, "w172_game_test");
        {
            char *q; /* Trenner einheitlich '/' (Ableitung folgt dem Ordner) */
            for (q = gd; *q; q++) {
                if (*q == '\\') {
                    *q = '/';
                }
            }
        }
        _snprintf_s(gm, sizeof gm, _TRUNCATE, "%s/Media", gd);
        lcfg_mkdir_p(gm);
        _snprintf_s(gx, sizeof gx, _TRUNCATE, "%s/default.xbe", gd);
        f = NULL;
        if (u8_fopen_s(&f, gx, "wb") == 0 && f) {
            fclose(f);
        }
        /* a) Ordner ohne XBE-Feld */
        lcfg_defaults(&b);
        b.game_image[0] = '\0';
        b.xbe_path[0] = '\0';
        strcpy_s(b.media_root, sizeof b.media_root, gd);
        lcfg_xbe_effective(&b, eff, sizeof eff);
        _snprintf_s(want, sizeof want, _TRUNCATE, "%s/default.xbe", gd);
        if (lcfg_validate(&b, err, sizeof err) != 0 || strcmp(eff, want) != 0) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "a) %.60s / %.60s", err, eff);
        }
        u8_GetTempPath(cfgp, sizeof cfgp);
        strcat_s(cfgp, sizeof cfgp, "w172_xbe_test.cfg");
        u8_DeleteFile(cfgp);
        if (ok && lcfg_save_user(cfgp, &b) == 0) {
            lcfg_defaults(&a);
            lcfg_load_file(cfgp, &a);
            if (strcmp(a.xbe_path, want) != 0) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "a) user.cfg xbe_path='%.80s'",
                            a.xbe_path);
            }
        } else if (ok) {
            ok = 0;
            strcpy_s(why, sizeof why, "a) save");
        }
        u8_DeleteFile(cfgp);
        if (ok) { /* Ordner mit Backslash -> Trenner Backslash */
            char bsd[1024], *q;
            strcpy_s(bsd, sizeof bsd, gd);
            for (q = bsd; *q; q++) {
                if (*q == '/') {
                    *q = '\\';
                }
            }
            strcpy_s(b.media_root, sizeof b.media_root, bsd);
            lcfg_xbe_effective(&b, eff, sizeof eff);
            _snprintf_s(want, sizeof want, _TRUNCATE, "%s\\default.xbe", bsd);
            if (strcmp(eff, want) != 0 || lcfg_validate(&b, err, sizeof err) != 0) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "a2) %.80s", eff);
            }
            strcpy_s(b.media_root, sizeof b.media_root, gd);
        }
        /* b) gesetztes Feld bleibt massgeblich */
        if (ok) {
            strcpy_s(b.xbe_path, sizeof b.xbe_path, "C:/gibt/es/nicht/x.xbe");
            lcfg_xbe_effective(&b, eff, sizeof eff);
            if (strcmp(eff, b.xbe_path) != 0 ||
                lcfg_validate(&b, err, sizeof err) == 0 || !strstr(err, "x.xbe")) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "b) %.80s", err);
            }
            b.xbe_path[0] = '\0';
        }
        /* c) Ordner ohne default.xbe -> cfg.no_xbe mit Ordnername */
        if (ok) {
            strcpy_s(b.media_root, sizeof b.media_root, gm); /* Media/ ohne XBE */
            _snprintf_s(want, sizeof want, _TRUNCATE, LT("cfg.no_xbe"), gm);
            if (lcfg_validate(&b, err, sizeof err) == 0 || strcmp(err, want) != 0) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "c) %.80s", err);
            }
            strcpy_s(b.media_root, sizeof b.media_root, gd);
        }
        /* d) nichts gesetzt -> cfg.no_media (Abbild empfohlen) */
        if (ok) {
            launcher_settings_t e2 = b;
            e2.xbe_path[0] = e2.media_root[0] = e2.game_image[0] = '\0';
            if (lcfg_validate(&e2, err, sizeof err) == 0 ||
                strcmp(err, LT("cfg.no_media")) != 0) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "d) %.80s", err);
            }
        }
        /* e) ungueltiges Abbild hat Vorrang vor dem gueltigen Ordner */
        if (ok) {
            launcher_settings_t e3 = b;
            _snprintf_s(e3.game_image, sizeof e3.game_image, _TRUNCATE,
                        "%s/gibt_es_nicht.xiso", gd);
            lcfg_xbe_effective(&e3, eff, sizeof eff);
            if (lcfg_validate(&e3, err, sizeof err) == 0 || eff[0] ||
                strstr(err, "default.xbe")) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "e) %.80s", err);
            }
        }
        u8_DeleteFile(gx);
        {
            wchar_t w[1200];
            u8_to_w(gm, w, 1200);
            RemoveDirectoryW(w);
            u8_to_w(gd, w, 1200);
            RemoveDirectoryW(w);
        }
        if (ok) {
            T_OK("46 game-data (Abbild / Ordner ohne XBE-Feld / ungueltig)");
        } else {
            T_FAIL("46 game-data", "%s", why);
        }
    }

    /* W636 INPUT-ONE: die feste Legacy-Belegung ist entfernt - Standard default_full; leer bzw. "(Legacy)" aus alten
     * cfg-Dateien wird beim Lesen default_full, eigene/mitgelieferte Profile bleiben. */
    {
        char cf[1200], why[160] = "";
        launcher_settings_t fs;
        FILE *pfh = NULL;
        lcfg_defaults(&fs);
        if (strcmp(fs.input_profile, "default_full") != 0) strcpy_s(why, sizeof why, "Standard nicht default_full");
        if (!why[0] && (lcfg_apply_set(&fs, "input_profile=user_mein") < 0 || strcmp(fs.input_profile, "user_mein") != 0))
            strcpy_s(why, sizeof why, "eigenes Profil nicht uebernommen");
        if (!why[0] && (lcfg_apply_set(&fs, "input_profile=(Legacy)") < 0 || strcmp(fs.input_profile, "default_full") != 0))
            strcpy_s(why, sizeof why, "(Legacy) nicht migriert");
        strcpy_s(fs.input_profile, sizeof fs.input_profile, "keyboard_default");
        if (!why[0] && (lcfg_apply_set(&fs, "input_profile=") < 0 || strcmp(fs.input_profile, "default_full") != 0))
            strcpy_s(why, sizeof why, "leer nicht migriert");
        u8_GetTempPath(tmp, sizeof tmp);
        _snprintf_s(cf, sizeof cf, _TRUNCATE, "%sw636_user.cfg", tmp);
        if (!why[0] && fopen_s(&pfh, cf, "wb") == 0 && pfh) {
            fputs("[input]\r\ninput_profile=\r\n", pfh);
            fclose(pfh);
            lcfg_defaults(&fs);
            strcpy_s(fs.input_profile, sizeof fs.input_profile, "xbox_pad_default");
            if (lcfg_load_file(cf, &fs) != 0 || strcmp(fs.input_profile, "default_full") != 0)
                strcpy_s(why, sizeof why, "user.cfg mit leerem input_profile nicht migriert");
            if (!why[0] && (lcfg_save_user(cf, &fs) != 0 || !st_file_has(cf, "input_profile=default_full")))
                strcpy_s(why, sizeof why, "Speichern schreibt nicht input_profile=default_full");
            u8_DeleteFile(cf);
        } else if (!why[0]) {
            strcpy_s(why, sizeof why, "Temp-Datei");
        }
        if (!why[0]) {
            T_OK("W636 input-one (Standard default_full, leer/(Legacy) -> default_full, eigenes Profil bleibt, Speichern)");
        } else {
            T_FAIL("W636 input-one", "%s", why);
        }
    }

    /* W438 CTRL-RESET-040: einmaliger Reset auf default_full (genau einmal, user_*.ini unveraendert) */
    {
        char why[200];
        u8_GetTempPath(tmp, sizeof tmp);
        if (w438_ctrl_reset_selftest(tmp, why, sizeof why) == 0) {
            T_OK("W438 ctrl-reset-040 (genau einmal, user_*.ini unveraendert, neue Installation ohne Reset, Markierung bleibt beim Speichern)");
        } else {
            T_FAIL("W438 ctrl-reset-040", "%s", why);
        }
    }

    /* W217 FIRST-RUN: frischer Nutzerordner (Profil-Modus mit leerer Wurzel
     * wie ein neuer PC; nie das echte %LOCALAPPDATA%). Laden schreibt nichts,
     * Standardwerte + Erststart-Regeln, erstes Speichern legt die Wurzel an,
     * danach gilt user.cfg; Laufzeit-Pruefung und statische Launcher-CRT. */
    {
        char root[1100], td[1100], up[1200], q[1200], miss[64], why[240] = "";
        launcher_settings_t fs, f2;
        int kind = -1, r;
        DWORD at;
        u8_GetTempPath(tmp, sizeof tmp);
        _snprintf_s(root, sizeof root, _TRUNCATE, "%sw217_fresh_ud", tmp);
        _snprintf_s(td, sizeof td, _TRUNCATE, "%sw217_fresh_client", tmp);
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s/user.cfg", root);
        u8_DeleteFile(q);
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s/packs", root);
        RemoveDirectoryA(q);
        RemoveDirectoryA(root);
        SetEnvironmentVariableA("SB_USERDATA", "profile");
        SetEnvironmentVariableA("SB_USERDATA_ROOT", root);
        sb_userdata_reset();
        app_load_effective(td, &fs, NULL, 0, &kind, NULL);
        lcfg_user_cfg_path(td, up, sizeof up);
        at = u8_GetFileAttributes(up);
        if (kind != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "kind=%d statt 0", kind);
        } else if (at != INVALID_FILE_ATTRIBUTES) {
            strcpy_s(why, sizeof why, "Laden hat user.cfg angelegt");
        } else if (_strnicmp(up, root, strlen(root)) != 0) {
            strcpy_s(why, sizeof why, "user.cfg nicht in der frischen Wurzel");
        } else if (fs.game_image[0] || fs.window_mode != 0 || strcmp(fs.input_profile, LCFG_PROFILE_DEFAULT) != 0 ||
                   fs.sbc_usb != 0 || fs.interp_fps != SB_FPS_AUTO || fs.aspect_mode != 1 || /* W296: Original = auto */
                   lcfg_gfx_preset(&fs, 0) != LGP_ORIGINAL) {
            strcpy_s(why, sizeof why, "Standardwerte (Abbild leer, Fenster, Tastatur, Original auto)");
        }
        if (!why[0]) { /* Erststart-Regeln: Sprache + Fenster passt / randlos */
            f2 = fs;
            r = app_firstrun_defaults(&f2, 0x0407 /* de-DE */, 1920, 1040);
            if (f2.window_mode != 1 || !(r & 2) ||
                strcmp(f2.lang, SB_EDITION_COMMUNITY ? "de" : fs.lang) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "1920x1040 de: r=%d mode=%d lang=%s",
                            r, f2.window_mode, f2.lang);
            }
            f2 = fs;
            r = app_firstrun_defaults(&f2, 0x0409 /* en-US */, 3440, 1400);
            if (r != 0 || f2.window_mode != 0 || strcmp(f2.lang, fs.lang) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "3440x1400 en: r=%d mode=%d", r,
                            f2.window_mode);
            }
            f2 = fs;
            f2.window_mode = 2; /* Vollbild bleibt Vollbild */
            if (!why[0] && (app_firstrun_defaults(&f2, 0, 800, 600) & 2)) {
                strcpy_s(why, sizeof why, "exklusives Vollbild wurde umgestellt");
            }
        }
        if (!why[0]) { /* erstes Speichern legt Wurzel + user.cfg an */
            fs.width = 1600;
            fs.height = 900;
            if (lcfg_save_user(up, &fs) != 0) {
                strcpy_s(why, sizeof why, "Speichern in frische Wurzel scheitert");
            } else {
                app_load_effective(td, &f2, NULL, 0, &kind, NULL);
                if (kind != 1 || f2.width != 1600 || f2.height != 900) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "neu geladen: kind=%d %ux%u",
                                kind, f2.width, f2.height);
                }
            }
        }
        if (!why[0]) { /* Laufzeit-Pruefung: fehlende DLL melden, vorhandene nicht */
            if (app_client_runtime_missing(td, "sb_w217_gibt_es_nicht.dll", miss, sizeof miss) != 1 ||
                strcmp(miss, "sb_w217_gibt_es_nicht.dll") != 0 ||
                app_client_runtime_missing(td, "kernel32.dll", miss, sizeof miss) != 0 ||
                app_client_runtime_missing(td, NULL, miss, sizeof miss) != 0) {
                strcpy_s(why, sizeof why, "Laufzeit-Pruefung falsch");
            } else if (app_pe_imports(NULL, GetModuleHandleW(NULL), "KERNEL32.dll") != 1 ||
                       app_pe_imports(NULL, GetModuleHandleW(NULL), "VCRUNTIME140.dll") != 0) {
                strcpy_s(why, sizeof why, "Launcher importiert VCRUNTIME140.dll (CRT nicht statisch)");
            }
        }
        if (!why[0]) { /* Ordner statt Abbild: eigener Hinweis */
            char m[1200], want[1200];
            _snprintf_s(want, sizeof want, _TRUNCATE, LT("cfg.image_isdir"), tmp);
            if (lcfg_image_check(tmp, m, sizeof m) != 1 || strcmp(m, want) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Ordner als Abbild: %.120s", m);
            }
        }
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s/user.cfg", root);
        u8_DeleteFile(q);
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s/packs", root);
        RemoveDirectoryA(q);
        RemoveDirectoryA(root);
        SetEnvironmentVariableA("SB_USERDATA", "legacy");
        SetEnvironmentVariableA("SB_USERDATA_ROOT", NULL);
        sb_userdata_reset();
        sb_lang_set("de");
        if (!why[0]) {
            T_OK("W217 first-run (frischer Nutzerordner: Standardwerte, Erststart-Regeln, Speichern, Laufzeit)");
        } else {
            T_FAIL("W217 first-run", "%s", why);
        }
    }

    /* W221 HOTAS (experimentell): joyN-Zeilen + JOY-Belegungen laden,
     * aendern, speichern, neu laden; Lernhilfe/Slot/Parameter rein (ohne
     * Hardware); Geraeteliste ohne Geraet = leer, kein Fehler. */
    {
        static const char *jt =
            "# W221-Test\n[joystick]\njoy0 = Saitek X52 Throttle # Kommentar\n"
            "joy2 = {11223344-0000-0000-0000-504944564944}@2\n"
            "[buttons]\nbi0 = KEY:SPACE, JOY0:B1\n"
            "[axes]\nrot = JOY0:X:dz=0.05:inv=1\n"
            "[gear]\ngear.3 = JOY0:Z:zone=40-60\n";
        static lctrl_bind_t j1, j2, j3;
        char why[240] = "", jerr[256], jp[1100], jb[8192], t1[400], t2[400];
        int rot = lctrl_bind_elem_index("rot");
        int pl = lctrl_bind_elem_index("pedal_l");
        int ax = lctrl_bind_elem_index("aim_x");
        int b0 = lctrl_bind_elem_index("bi0"), b1 = lctrl_bind_elem_index("bi1");
        int g3 = lctrl_bind_elem_index("gear.3"), i, n, sl, ax2 = -1;
        FILE *jf = NULL;
        lctrl_bind_load_text(jt, &j1);
        if (strcmp(j1.joy[0], "Saitek X52 Throttle") != 0 || j1.joy[1][0] ||
            strcmp(j1.joy[2], "{11223344-0000-0000-0000-504944564944}@2") != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "joy-Zeilen: '%s' '%s'", j1.joy[0], j1.joy[2]);
        } else if (j1.row[rot].n_alt != 1 ||
                   strcmp(j1.row[rot].alt[0], "JOY0:X:dz=0.05:inv=1") != 0 ||
                   j1.row[b0].n_alt != 2 || j1.row[g3].n_alt != 1) {
            strcpy_s(why, sizeof why, "JOY-Belegungen nicht geladen");
        } else if (lctrl_bind_add(&j1, pl, "JOY1:Y:half=1") != 0 ||
                   lctrl_bind_set(&j1, b1, "JOY0:POV1U, JOY0:Z+") != 0) {
            strcpy_s(why, sizeof why, "lctrl_bind_add/set");
        }
        u8_GetTempPath(jp, sizeof jp);
        strcat_s(jp, sizeof jp, "w221_joy_test.ini");
        if (!why[0]) {
            u8_DeleteFile(jp);
            memset(jb, 0, sizeof jb);
            if (lctrl_bind_save(jp, &j1, "t", jerr, sizeof jerr) != 0) {
                strcpy_s(why, sizeof why, "speichern");
            } else if (u8_fopen_s(&jf, jp, "r") == 0 && jf) {
                (void)fread(jb, 1, sizeof jb - 1, jf);
                fclose(jf);
            }
        }
        if (!why[0] &&
            (!strstr(jb, "\n[joystick]\njoy0 = Saitek X52 Throttle\n"
                         "joy2 = {11223344-0000-0000-0000-504944564944}@2\n") ||
             !strstr(jb, "pedal_l = JOY1:Y:half=1\n") ||
             !strstr(jb, "bi1 = JOY0:POV1U, JOY0:Z+\n") ||
             !strstr(jb, "rot = JOY0:X:dz=0.05:inv=1\n"))) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Datei: %.160s", jb);
        }
        if (!why[0]) {
            if (lctrl_bind_load_file(jp, &j2) != 0) {
                strcpy_s(why, sizeof why, "neu laden");
            } else {
                for (i = 0; i < IMAP_JOY_MAX && !why[0]; i++) {
                    if (strcmp(j1.joy[i], j2.joy[i]) != 0) {
                        _snprintf_s(why, sizeof why, _TRUNCATE, "joy%d nach Neuladen", i);
                    }
                }
                for (i = 0; i < LCTRL_ELEM_N && !why[0]; i++) {
                    lctrl_bind_row_text(&j1, i, t1, sizeof t1);
                    lctrl_bind_row_text(&j2, i, t2, sizeof t2);
                    if (strcmp(t1, t2) != 0) {
                        _snprintf_s(why, sizeof why, _TRUNCATE, "%s: '%s' != '%s'",
                                    kCtrlElems[i].key, t1, t2);
                    }
                }
            }
        }
        if (!why[0]) { /* ohne Joystick: kein [joystick]-Abschnitt */
            lctrl_bind_init(&j3);
            lctrl_bind_set(&j3, b0, "KEY:SPACE");
            memset(jb, 0, sizeof jb);
            if (lctrl_bind_save(jp, &j3, "t", jerr, sizeof jerr) == 0 &&
                u8_fopen_s(&jf, jp, "r") == 0 && jf) {
                (void)fread(jb, 1, sizeof jb - 1, jf);
                fclose(jf);
            }
            if (strstr(jb, "joystick") || strstr(jb, "joy0") ||
                !strstr(jb, "bi0 = KEY:SPACE\n")) {
                strcpy_s(why, sizeof why, "Profil ohne Joystick veraendert");
            }
        }
        u8_DeleteFile(jp);
        if (!why[0]) { /* Lernhilfe mit simulierten Zustaenden */
            imap_joy_state_t jb0, jpv, jc;
            char o[48];
            int r;
            memset(&jb0, 0, sizeof jb0);
            for (i = 0; i < IJOY_POVS; i++) {
                jb0.pov[i] = -1;
            }
            jpv = jb0;
            jc = jb0;
            jc.btn[0] = 1u << 2;
            r = lctrl_joy_learn(&jb0, &jpv, &jc, 0xFF, 1, b0, o, sizeof o);
            if (r != 1 || strcmp(o, "B3") != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Taste: %d '%s'", r, o);
            }
            jpv = jc;
            jc.pov[0] = 9000;
            r = lctrl_joy_learn(&jb0, &jpv, &jc, 0xFF, 1, b0, o, sizeof o);
            if (!why[0] && (r != 2 || strcmp(o, "POV1R") != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "POV: %d '%s'", r, o);
            }
            r = lctrl_joy_learn(&jb0, &jpv, &jc, 0xFF, 1, pl, o, sizeof o);
            if (!why[0] && r != 0) { /* Taste/POV auf Achsen-Element: nichts */
                _snprintf_s(why, sizeof why, _TRUNCATE, "Taste auf Achse: %d '%s'", r, o);
            }
            /* Schubhebel ruht am Minimum: Gang-Direktwahl -> Zone um die Stellung */
            jb0 = jpv = jc = (imap_joy_state_t){ 0 };
            for (i = 0; i < IJOY_POVS; i++) {
                jb0.pov[i] = jpv.pov[i] = jc.pov[i] = -1;
            }
            jb0.axis[2] = jpv.axis[2] = -32768;
            jc.axis[2] = 32767;
            r = lctrl_joy_learn(&jb0, &jpv, &jc, 0xFF, 0, g3, o, sizeof o);
            if (!why[0] && (r != 3 || strcmp(o, "Z:zone=88-100") != 0)) { /* W226: Gang = Zone */
                _snprintf_s(why, sizeof why, _TRUNCATE, "Gang voll: %d '%s'", r, o);
            }
            jc.axis[2] = 0;
            r = lctrl_joy_learn(&jb0, &jpv, &jc, 0xFF, 0, g3, o, sizeof o);
            if (!why[0] && (r != 3 || strcmp(o, "Z:zone=38-62") != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Zone: %d '%s'", r, o);
            }
            /* Pedal ruht am Maximum, Weg zum Minimum -> invertiert */
            jb0.axis[2] = jpv.axis[2] = jc.axis[2] = 0;
            jb0.axis[1] = 32767;
            jc.axis[1] = -32768;
            r = lctrl_joy_learn(&jb0, &jpv, &jc, 0xFF, 0, pl, o, sizeof o);
            if (!why[0] && (r != 3 || strcmp(o, "Y:dz=0.05:inv=1") != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Pedal: %d '%s'", r, o);
            }
            jb0.axis[1] = jc.axis[1] = 0;
            jc.axis[0] = 30000; /* 46 % */
            r = lctrl_joy_learn(&jb0, &jpv, &jc, 0xFF, 0, ax, o, sizeof o);
            if (!why[0] && (r != 3 || strcmp(o, "X:dz=0.05") != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Achse: %d '%s'", r, o);
            }
            jc.axis[0] = 5000; /* unter 40 %: nichts */
            r = lctrl_joy_learn(&jb0, &jpv, &jc, 0xFF, 0, ax, o, sizeof o);
            if (!why[0] && r != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Rauschen: %d '%s'", r, o);
            }
            jc.axis[0] = 30000; /* Achse fehlt am Geraet: nichts */
            r = lctrl_joy_learn(&jb0, &jpv, &jc, 0xFE, 0, ax, o, sizeof o);
            if (!why[0] && r != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "fehlende Achse: %d", r);
            }
        }
        if (!why[0]) { /* Slot-Zuordnung */
            ijoy_info_t jl[3];
            memset(jl, 0, sizeof jl);
            strcpy_s(jl[0].product, sizeof jl[0].product, "Saitek X52 Throttle");
            strcpy_s(jl[1].product, sizeof jl[1].product, "Pedals");
            strcpy_s(jl[2].product, sizeof jl[2].product, "Pedals");
            strcpy_s(jl[2].guid, sizeof jl[2].guid, "{A}");
            sl = lctrl_joy_slot_for(&j1, jl, 3, 0);
            n = lctrl_joy_slot_for(&j1, jl, 3, 1); /* JOY1 implizit = Geraet 2 */
            if (sl != 0 || n != 1 || j1.joy[1][0]) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Slot: %d %d '%s'", sl, n, j1.joy[1]);
            }
            lctrl_bind_init(&j3);
            sl = lctrl_joy_slot_for(&j3, jl, 3, 2);
            if (!why[0] && (sl != 0 || strcmp(j3.joy[0], "Pedals@2") != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "neuer Slot: %d '%s'", sl, j3.joy[0]);
            }
            sl = lctrl_joy_slot_for(&j3, jl, 3, 2); /* zweites Mal: dieselbe Zeile */
            n = lctrl_joy_slot_for(&j3, jl, 3, 0);
            if (!why[0] && (sl != 0 || n != 1 ||
                            strcmp(j3.joy[1], "Saitek X52 Throttle") != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Slot 2: %d %d '%s'", sl, n, j3.joy[1]);
            }
        }
        if (!why[0]) { /* Parameter + Erkennung */
            char a[96] = "JOY0:X:dz=0.05:inv=1";
            int s2 = -1;
            lctrl_joy_param_set(a, sizeof a, "dz", "0.10");
            if (strcmp(a, "JOY0:X:dz=0.10:inv=1") != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "dz setzen: '%s'", a);
            }
            lctrl_joy_param_set(a, sizeof a, "inv", NULL);
            if (!why[0] && strcmp(a, "JOY0:X:dz=0.10") != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "inv weg: '%s'", a);
            }
            lctrl_joy_param_set(a, sizeof a, "inv", "1");
            lctrl_joy_param_set(a, sizeof a, "dz", NULL);
            if (!why[0] && strcmp(a, "JOY0:X:inv=1") != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "inv/dz: '%s'", a);
            }
            if (!why[0] &&
                (!lctrl_joy_is_axis("JOY:RX", &s2, &ax2) || s2 != 0 || ax2 != 3 ||
                 lctrl_joy_is_axis("JOY0:Z+", NULL, NULL) ||
                 lctrl_joy_is_axis("JOY0:Z-", NULL, NULL) ||
                 lctrl_joy_is_axis("JOY1:Z:zone=20-40", NULL, NULL) ||
                 lctrl_joy_is_axis("JOY0:B3", NULL, NULL) ||
                 lctrl_joy_is_axis("PAD:LX", NULL, NULL) ||
                 !lctrl_joy_is_axis("JOY3:S1:dz=0.1", &s2, &ax2) || s2 != 3 || ax2 != 7)) {
                strcpy_s(why, sizeof why, "lctrl_joy_is_axis");
            }
            if (!why[0] && (!lctrl_joy_atom_text("JOY1:B3", t1, sizeof t1) ||
                            !strstr(t1, "2") || !strstr(t1, "3") ||
                            !lctrl_joy_atom_text("JOY0:POV1L", t1, sizeof t1) ||
                            !lctrl_joy_atom_text("JOY0:Z:zone=20-40", t1, sizeof t1) ||
                            !strstr(t1, "20-40") ||
                            lctrl_joy_atom_text("KEY:A", t2, sizeof t2))) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "lesbar: '%s'", t1);
            }
        }
        if (!why[0]) { /* echte Geraeteliste: ohne Geraet leer, nie Fehler */
            if (ijoy_init() == 0) {
                n = ijoy_scan();
                if (n < 0 || n != ijoy_count() || (n > 0 && !ijoy_info(0))) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "ijoy_scan %d", n);
                }
                printf("  W221: %d DirectInput-Geraet(e) erkannt\n", n);
            }
        }
        if (!why[0]) {
            T_OK("W221 HOTAS: joyN-Zeilen + JOY-Belegungen erhalten, Lernhilfe, Slots, dz/inv, lesbar");
        } else {
            T_FAIL("W221 HOTAS", "%s", why);
        }
    }
    /* W226 JOY-AXIS-DIR: Lern-Richtung (inv automatisch), Richtung statt
     * Zone bei Tasten/.pos/.neg, Basis einschwingen, Spitze/Stabilitaet,
     * Vorschau Roh -> Ergebnis wie im Client. Ohne Hardware. */
    {
        char why[240] = "", o[48], t[200];
        imap_joy_state_t b0, c0;
        lctrl_joy_learner_t L;
        int pr = lctrl_bind_elem_index("pedal_r");
        int pl = lctrl_bind_elem_index("pedal_l");
        int ax = lctrl_bind_elem_index("aim_x");
        int ay = lctrl_bind_elem_index("aim_y");
        int rot = lctrl_bind_elem_index("rot");
        int rp = lctrl_bind_elem_index("rot.pos");
        int rn = lctrl_bind_elem_index("rot.neg");
        int b0i = lctrl_bind_elem_index("bi0");
        int g2 = lctrl_bind_elem_index("gear.2");
        int r, i, at;
        float v;
        memset(&b0, 0, sizeof b0);
        for (i = 0; i < IJOY_POVS; i++) {
            b0.pov[i] = -1;
        }
        c0 = b0;
        /* 1. Umgekehrter Schubhebel: Ruhe 32767, Vollgas -32768 -> inv=1 */
        b0.axis[2] = 32767;
        c0.axis[2] = -32768;
        r = lctrl_joy_learn(&b0, &b0, &c0, 0xFF, 0, pr, o, sizeof o);
        if (r != 3 || strcmp(o, "Z:dz=0.05:inv=1") != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Schub umgekehrt: %d '%s'", r, o);
        }
        /* Schubhebel richtig herum (Ruhe -32768) -> kein inv */
        b0.axis[2] = -32768;
        c0.axis[2] = 32767;
        r = lctrl_joy_learn(&b0, &b0, &c0, 0xFF, 0, pr, o, sizeof o);
        if (!why[0] && (r != 3 || strcmp(o, "Z:dz=0.05") != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Schub richtig: %d '%s'", r, o);
        }
        b0.axis[2] = c0.axis[2] = 0;
        /* 2. Zentrierte Achse nach links, verlangt rechts -> inv=1 */
        c0.axis[0] = -30000;
        r = lctrl_joy_learn(&b0, &b0, &c0, 0xFF, 0, ax, o, sizeof o);
        if (!why[0] && (r != 3 || strcmp(o, "X:dz=0.05:inv=1") != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "X links: %d '%s'", r, o);
        }
        c0.axis[0] = 30000; /* richtig -> kein inv */
        r = lctrl_joy_learn(&b0, &b0, &c0, 0xFF, 0, ax, o, sizeof o);
        if (!why[0] && (r != 3 || strcmp(o, "X:dz=0.05") != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "X rechts: %d '%s'", r, o);
        }
        c0.axis[0] = 0;
        c0.axis[1] = -30000; /* Zielhebel Y: vorn verlangt, vorn = Minimum */
        r = lctrl_joy_learn(&b0, &b0, &c0, 0xFF, 0, ay, o, sizeof o);
        if (!why[0] && (r != 3 || strcmp(o, "Y:dz=0.05") != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Y vorn: %d '%s'", r, o);
        }
        c0.axis[1] = 30000; /* gezogen -> inv */
        r = lctrl_joy_learn(&b0, &b0, &c0, 0xFF, 0, ay, o, sizeof o);
        if (!why[0] && (r != 3 || strcmp(o, "Y:dz=0.05:inv=1") != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Y gezogen: %d '%s'", r, o);
        }
        c0.axis[1] = 0;
        /* Kombinierte Ruderachse (Ruhe Mitte) auf Pedal: half=1, links inv */
        c0.axis[5] = -30000;
        r = lctrl_joy_learn(&b0, &b0, &c0, 0xFF, 0, pl, o, sizeof o);
        if (!why[0] && (r != 3 || strcmp(o, "RZ:dz=0.05:inv=1:half=1") != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Ruder: %d '%s'", r, o);
        }
        c0.axis[5] = 0;
        /* 3. .pos/.neg/Taste: Richtung, nie Zone um die Ruhe */
        c0.axis[5] = 32767;
        r = lctrl_joy_learn(&b0, &b0, &c0, 0xFF, 0, rp, o, sizeof o);
        if (!why[0] && (r != 3 || strcmp(o, "RZ+") != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "rot.pos: %d '%s'", r, o);
        }
        c0.axis[5] = -32768;
        r = lctrl_joy_learn(&b0, &b0, &c0, 0xFF, 0, rn, o, sizeof o);
        if (!why[0] && (r != 3 || strcmp(o, "RZ-") != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "rot.neg: %d '%s'", r, o);
        }
        /* Schub ruht am Minimum, nur bis Mitte bewegt: Taste -> Zone ab
         * halbem Weg (Ruhe ausserhalb), Gang -> Zone um die Stellung */
        b0.axis[2] = -32768;
        c0 = b0;
        c0.axis[2] = 0; /* 50 % */
        r = lctrl_joy_learn(&b0, &b0, &c0, 0xFF, 0, b0i, o, sizeof o);
        if (!why[0] && (r != 3 || strcmp(o, "Z:zone=25-100") != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Taste halb: %d '%s'", r, o);
        }
        r = lctrl_joy_learn(&b0, &b0, &c0, 0xFF, 0, g2, o, sizeof o);
        if (!why[0] && (r != 3 || strcmp(o, "Z:zone=38-62") != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Gang-Zone: %d '%s'", r, o);
        }
        /* 4. Nutzerbefund: Basis veraltet (alle Achsen -32768 vor dem ersten
         * Geraete-Bericht), Drehachse ruht bei 55 %. Einmal-Lernen alt:
         * Zone 43-67 um die Ruhe. Lerner: erste Aenderung = neue Basis,
         * danach Drehen nach rechts -> RZ+. */
        {
            static const int seqA[] = { -32768, -32768, -32768, -32768, 3277,
                                        3277, 9000, 20000, 30000, 32767,
                                        32767, 32767 };
            lctrl_joy_learner_reset(&L);
            r = w226_feed(&L, rp, 0x3F, 5, -32768, seqA, 12, o, sizeof o, &at);
            if (!why[0] && (r != 3 || strcmp(o, "RZ+") != 0 || at < 10)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "veraltete Basis: %d '%s' @%d", r, o, at);
            }
        }
        /* Einzelachse exakt am Endwert, Sprung > 25 % = erster Bericht */
        {
            static const int seqB[] = { -32768, -32768, -32768, 3277, 3277,
                                        3277, 3277 };
            lctrl_joy_learner_reset(&L);
            r = w226_feed(&L, rp, 0x01, 0, 0, seqB, 7, o, sizeof o, &at);
            if (!why[0] && r != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Endwert-Sprung: %d '%s'", r, o);
            }
        }
        /* Umgekehrter Schubhebel langsam geschoben (Ruhe 32767 exakt): kein
         * Fehl-Rebase, erst bei Ruhe uebernehmen -> inv=1 */
        {
            static const int seqC[] = { 32767, 32767, 32767, 28000, 20000,
                                        8000, -6000, -20000, -32768, -32768,
                                        -32768 };
            lctrl_joy_learner_reset(&L);
            r = w226_feed(&L, pr, 0x07, 2, 0, seqC, 11, o, sizeof o, &at);
            if (!why[0] && (r != 3 || strcmp(o, "Z:dz=0.05:inv=1") != 0 || at < 9)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Schub langsam: %d '%s' @%d", r, o, at);
            }
        }
        /* In Bewegung (erster Wert > 40 %) nicht uebernehmen; Achse federt
         * zurueck -> Spitze zaehlt (rot.pos -> RZ+) */
        {
            static const int seqD[] = { 0, 0, 0, 27000, 32767, 12000, 0, 0 };
            lctrl_joy_learner_reset(&L);
            r = w226_feed(&L, rp, 0x3F, 5, 100, seqD, 8, o, sizeof o, &at);
            if (!why[0] && (r != 3 || strcmp(o, "RZ+") != 0 || at != 5)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "zurueckgefedert: %d '%s' @%d", r, o, at);
            }
        }
        /* Unruhige Basis bzw. Lesefehler: kein Lernen */
        {
            static const int seqE[] = { 0, 30000, -30000, 30000, -30000 };
            imap_joy_state_t z;
            lctrl_joy_learner_reset(&L);
            r = w226_feed(&L, ax, 0x01, 0, 0, seqE, 5, o, sizeof o, &at);
            memset(&z, 0, sizeof z);
            for (i = 0; i < 10 && !r; i++) {
                r = lctrl_joy_learner_step(&L, 0, &z, 0x01, 0, ax, o, sizeof o);
            }
            if (!why[0] && (r != 0 || L.have_base)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "ohne Basis gelernt: %d '%s'", r, o);
            }
        }
        /* 5. Vorschau Roh -> Ergebnis (wie input_map.c) */
        if (!why[0]) {
            int k1 = lctrl_joy_eval("JOY0:Z:inv=1", 1, 32767, &v);
            int ok = k1 == 1 && v < 0.01f;
            ok = ok && lctrl_joy_eval("JOY0:Z:inv=1", 1, -32768, &v) == 1 && v > 0.99f;
            ok = ok && lctrl_joy_eval("JOY0:X:dz=0.05", 0, -32768, &v) == 1 && v < -0.99f;
            ok = ok && lctrl_joy_eval("JOY0:X:dz=0.05:inv=1", 0, 32767, &v) == 1 && v < -0.99f;
            ok = ok && lctrl_joy_eval("JOY0:RZ:half=1:inv=1", 1, -32768, &v) == 1 && v > 0.99f;
            ok = ok && lctrl_joy_eval("JOY0:Z+", 0, 32767, &v) == 2 && v > 0.5f;
            ok = ok && lctrl_joy_eval("JOY0:Z+:inv=1", 0, 32767, &v) == 2 && v < 0.5f;
            ok = ok && lctrl_joy_eval("JOY0:Z+:inv=1", 0, -32768, &v) == 2 && v > 0.5f;
            ok = ok && lctrl_joy_eval("JOY0:Z:zone=0-10:inv=1", 0, 32767, &v) == 2 && v > 0.5f;
            ok = ok && lctrl_joy_eval("JOY0:B3", 0, 0, &v) == 0;
            if (!ok) {
                strcpy_s(why, sizeof why, "lctrl_joy_eval");
            }
        }
        /* 6. inv an Achse-als-Taste setzen, lesbar markiert, Hinweise */
        if (!why[0]) {
            char a[96] = "JOY0:Z+";
            lctrl_joy_param_set(a, sizeof a, "inv", "1");
            if (strcmp(a, "JOY0:Z+:inv=1") != 0 ||
                lctrl_joy_src_axis(a, NULL, NULL) != 2 ||
                lctrl_joy_src_axis("JOY0:Z++JOY0:B1", NULL, NULL) != 0 ||
                lctrl_joy_src_axis("JOY1:RZ:dz=0.1", NULL, NULL) != 1 ||
                !lctrl_joy_atom_text("JOY0:X:inv=1", t, sizeof t) ||
                !strstr(t, LT("gui.joy_src_inv")) ||
                !lctrl_joy_atom_text("JOY0:X", t, sizeof t) ||
                strstr(t, LT("gui.joy_src_inv")) ||
                !lctrl_joy_dir_hint(rot) || !lctrl_joy_dir_hint(rp) ||
                strcmp(lctrl_joy_dir_hint(rp), LT("gui.joy_hint_dig")) != 0 ||
                lctrl_joy_dir_hint(b0i) != NULL ||
                lctrl_joy_dir_expect(ay) != -1 || lctrl_joy_dir_expect(pr) != 1) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "inv/Text/Hinweis: '%s' '%s'", a, t);
            }
        }
        if (!why[0]) {
            T_OK("W226 JOY-AXIS-DIR: Lern-Richtung/inv, Richtung statt Zone, Basis einschwingen, Vorschau");
        } else {
            T_FAIL("W226 JOY-AXIS-DIR", "%s", why);
        }
    }

    /* W228 BIND-DIALOG: Gruppen der Liste, Sichtbarkeit im Detailbereich je
     * Aktionsart (Maus X/Y, Joystick, Hinweis), Quelle einzeln entfernen,
     * Konflikte nur der gewaehlten Aktion. Reine Logik, ohne Fenster. */
    {
        static lctrl_bind_t b;
        lctrl_conf1_t cf[LCTRL_ALT_N];
        char why[240] = "";
        int cnt[LCTRL_GROUP_N] = { 0 }, i, n;
        int bi0 = lctrl_bind_elem_index("bi0"), bi1 = lctrl_bind_elem_index("bi1");
        int bi2 = lctrl_bind_elem_index("bi2"), ax = lctrl_bind_elem_index("aim_x");
        int ay = lctrl_bind_elem_index("aim_y"), rot = lctrl_bind_elem_index("rot");
        int rp = lctrl_bind_elem_index("rot.pos"), pr = lctrl_bind_elem_index("pedal_r");
        int g1 = lctrl_bind_elem_index("gear.1"), tu = lctrl_bind_elem_index("tuner.up");
        int pa = lctrl_bind_elem_index("pause"), ph = lctrl_bind_elem_index("photo");
        unsigned v;
        for (i = 0; i < LCTRL_ELEM_N; i++) {
            int g = lctrl_elem_group(i);
            if (g < 0 || g >= LCTRL_GROUP_N) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Gruppe %s = %d", kCtrlElems[i].key, g);
                break;
            }
            cnt[g]++;
        }
        if (!why[0] && (lctrl_elem_group(bi0) != 0 || lctrl_elem_group(rot) != 1 ||
                        lctrl_elem_group(rp) != 2 || lctrl_elem_group(g1) != 3 ||
                        lctrl_elem_group(tu) != 4 || lctrl_elem_group(pa) != 5 ||
                        lctrl_elem_group(ph) != 5 || cnt[0] != 39 || cnt[1] != 8 ||
                        cnt[2] != 10 || cnt[3] != 9 || cnt[4] != 2 ||
                        cnt[6] != 22 || /* W882: Gruppe Replay camera = replay_freecam + 21 rcam_* */
                        lctrl_elem_group(lctrl_bind_elem_index("replay_freecam")) != 6 ||
                        lctrl_elem_group(lctrl_bind_elem_index("rcam_clean")) != 6 ||
                        lctrl_elem_group(lctrl_bind_elem_index("replay_help")) != 5 ||
                        lctrl_elem_group(-1) != -1 || lctrl_elem_group(LCTRL_ELEM_N) != -1)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Gruppen %d/%d/%d/%d/%d/%d/%d", cnt[0],
                        cnt[1], cnt[2], cnt[3], cnt[4], cnt[5], cnt[6]);
        }
        if (!why[0] && (lctrl_helper_axis(rp) != rot ||
                        lctrl_helper_axis(lctrl_bind_elem_index("aim_x.neg")) != ax ||
                        lctrl_helper_axis(bi0) != -1 || lctrl_helper_axis(rot) != -1)) {
            strcpy_s(why, sizeof why, "Achse zum Tasten-Helfer");
        }
        /* Sichtbarkeit je Aktionsart */
        lctrl_bind_init(&b);
        lctrl_bind_set(&b, bi0, "KEY:SPACE, MOUSE:LEFT, PAD:A");
        lctrl_bind_set(&b, ax, "MOUSE:X:mode=aim");
        lctrl_bind_set(&b, pr, "KEY:W, JOY0:Z:dz=0.05:inv=1");
        lctrl_bind_set(&b, rp, "KEY:D, JOY0:Z+");
        lctrl_bind_set(&b, ay, "MOUSE:Y:mode=aim, JOY0:Y:dz=0.10");
        if (!why[0] && (v = lctrl_bind_detail_vis(&b, bi0)) != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Taste: vis=%u (Maus/Joystick sichtbar)", v);
        }
        if (!why[0] && (v = lctrl_bind_detail_vis(&b, ax)) !=
                           (LCTRL_VIS_MOUSE | LCTRL_VIS_JOYHINT)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "aim_x ohne JOY: vis=%u", v);
        }
        if (!why[0] && (v = lctrl_bind_detail_vis(&b, rot)) != LCTRL_VIS_JOYHINT) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "rot leer: vis=%u (Maus nur aim/sight)", v);
        }
        if (!why[0] && (v = lctrl_bind_detail_vis(&b, pr)) !=
                           (LCTRL_VIS_JOY | LCTRL_VIS_JOYDZ)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "pedal_r mit JOY: vis=%u", v);
        }
        if (!why[0] && (v = lctrl_bind_detail_vis(&b, rp)) != LCTRL_VIS_JOY) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "rot.pos mit JOY0:Z+: vis=%u", v);
        }
        if (!why[0] && (v = lctrl_bind_detail_vis(&b, ay)) !=
                           (LCTRL_VIS_MOUSE | LCTRL_VIS_JOY | LCTRL_VIS_JOYDZ |
                            LCTRL_VIS_SMODE)) { /* W271: Stick-Modus (JOY-Achse auf aim_y) */
            _snprintf_s(why, sizeof why, _TRUNCATE, "aim_y Maus+JOY: vis=%u", v);
        }
        if (!why[0] && (lctrl_bind_detail_vis(&b, pa) != 0 ||
                        lctrl_bind_detail_vis(&b, -1) != 0 ||
                        lctrl_bind_detail_vis(NULL, bi0) != 0)) {
            strcpy_s(why, sizeof why, "Client-Aktion/ungueltig: vis != 0");
        }
        /* Konflikte nur der gewaehlten Aktion (Gross/klein egal) */
        lctrl_bind_set(&b, bi1, "key:space");
        n = lctrl_bind_conflicts_for(&b, bi0, cf, LCTRL_ALT_N);
        if (!why[0] && (n != 1 || cf[0].alt != 0 || cf[0].n != 1 || cf[0].other[0] != bi1)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Konflikte bi0: n=%d", n);
        }
        if (!why[0] && lctrl_bind_conflicts_for(&b, bi2, cf, LCTRL_ALT_N) != 0) {
            strcpy_s(why, sizeof why, "Konflikte bi2 (unbelegt) != 0");
        }
        /* Quelle einzeln entfernen: Rest rueckt auf, Grenzen */
        if (!why[0] && (lctrl_bind_remove_alt(&b, bi0, 1) != 0 || b.row[bi0].n_alt != 2 ||
                        strcmp(b.row[bi0].alt[0], "KEY:SPACE") != 0 ||
                        strcmp(b.row[bi0].alt[1], "PAD:A") != 0)) {
            strcpy_s(why, sizeof why, "Entfernen MOUSE:LEFT (Mitte)");
        }
        if (!why[0] && (lctrl_bind_remove_alt(&b, bi0, 2) != 1 ||
                        lctrl_bind_remove_alt(&b, bi0, -1) != 1 ||
                        lctrl_bind_remove_alt(NULL, bi0, 0) != 1)) {
            strcpy_s(why, sizeof why, "Entfernen ausserhalb nicht abgelehnt");
        }
        if (!why[0] && (lctrl_bind_remove_alt(&b, pr, 1) != 0 ||
                        lctrl_bind_detail_vis(&b, pr) != LCTRL_VIS_JOYHINT)) {
            strcpy_s(why, sizeof why, "JOY-Quelle entfernt: Hinweis statt Joystick");
        }
        if (!why[0] && (lctrl_bind_remove_alt(&b, bi0, 0) != 0 ||
                        lctrl_bind_remove_alt(&b, bi0, 0) != 0 || b.row[bi0].n_alt != 0 ||
                        lctrl_bind_remove_alt(&b, bi0, 0) != 1)) {
            strcpy_s(why, sizeof why, "Entfernen bis leer");
        }
        if (!why[0] && lctrl_bind_conflicts_for(&b, bi1, cf, LCTRL_ALT_N) != 0) {
            strcpy_s(why, sizeof why, "Konflikt nach Entfernen nicht weg");
        }
        if (!why[0]) {
            T_OK("W228 BIND-DIALOG: Gruppen, Sichtbarkeit Maus/Joystick je Art, Quelle einzeln entfernen, Konflikte je Aktion");
        } else {
            T_FAIL("W228 BIND-DIALOG", "%s", why);
        }
    }

    { /* W231 US-LAUNCHER: Einordnung, Saveordner, Startparameter, Exit-Schluessel,
       * Spielertexte EN/DE (konstruierte Pruefergebnisse, keine Spielbytes) */
        sb_gamever_t gv;
        lcfg_gameinfo_t gi;
        char why[200] = "", o[1600], m[1200], keep[16];
        int li;
        memset(&gv, 0, sizeof gv);
        gv.xbe_ok = 1; gv.title_id = 0x43430002u; gv.region = 4u; gv.supported = 1;
        lcfg_gameinfo_from(&gv, &gi);
        if (gi.edition != LCFG_ED_EU || !gi.startable || gi.needs_allow) strcpy_s(why, sizeof why, "EU");
        gv.supported = 0; gv.region = 1u; gv.ntsc_u = 1;
        lcfg_gameinfo_from(&gv, &gi);
        if (gi.edition != LCFG_ED_US || !gi.startable || !gi.needs_allow) strcpy_s(why, sizeof why, "US exp");
        gv.supported = 1; gv.ntsc_u = 0; /* spaeter: Client fuehrt US als supported */
        lcfg_gameinfo_from(&gv, &gi);
        if (gi.edition != LCFG_ED_US || !gi.startable || gi.needs_allow) strcpy_s(why, sizeof why, "US supported");
        gv.supported = 0;
        lcfg_gameinfo_from(&gv, &gi);
        if (gi.edition != LCFG_ED_US_OTHER || gi.startable) strcpy_s(why, sizeof why, "US fremd");
        gv.region = 2u;
        lcfg_gameinfo_from(&gv, &gi);
        if (gi.edition != LCFG_ED_OTHER || gi.startable) strcpy_s(why, sizeof why, "Japan");
        gv.region = 4u; gv.title_id = 0x12345678u;
        lcfg_gameinfo_from(&gv, &gi);
        if (gi.edition != LCFG_ED_OTHER || gi.startable) strcpy_s(why, sizeof why, "fremdes Spiel");
        memset(&gv, 0, sizeof gv);
        lcfg_gameinfo_from(&gv, &gi);
        if (gi.edition != LCFG_ED_NONE || gi.startable) strcpy_s(why, sizeof why, "leer");
        /* Saveordner */
        lcfg_hdd_for_edition("C:\\D\\hdd", LCFG_ED_US, o, sizeof o);
        if (strcmp(o, "C:\\D\\hdd\\us") != 0) strcpy_s(why, sizeof why, "hdd us");
        lcfg_hdd_for_edition("C:\\D\\hdd\\", LCFG_ED_US, o, sizeof o);
        if (strcmp(o, "C:\\D\\hdd\\us") != 0) strcpy_s(why, sizeof why, "hdd us Trenner");
        lcfg_hdd_for_edition("C:\\D\\hdd", LCFG_ED_EU, o, sizeof o);
        if (strcmp(o, "C:\\D\\hdd") != 0) strcpy_s(why, sizeof why, "hdd eu");
        /* Startparameter */
        memset(&gi, 0, sizeof gi);
        gi.edition = LCFG_ED_US; gi.startable = 1; gi.needs_allow = 1;
        strcpy_s(o, sizeof o, "vr_enable=0");
        if (lcfg_edition_set_args(&gi, "C:\\a;b\\hdd\\us", o, sizeof o) != 0 ||
            strcmp(o, "vr_enable=0;allow_ntsc_u=1;hdd_root_us=C:\\a\\;b\\hdd\\us") != 0)
            strcpy_s(why, sizeof why, "args us");
        gi.needs_allow = 0;
        strcpy_s(o, sizeof o, "vr_enable=0");
        if (lcfg_edition_set_args(&gi, "C:\\h\\us", o, sizeof o) != 0 ||
            strcmp(o, "vr_enable=0;hdd_root_us=C:\\h\\us") != 0)
            strcpy_s(why, sizeof why, "args us supported (ohne allow)");
        gi.edition = LCFG_ED_EU;
        strcpy_s(o, sizeof o, "vr_enable=0");
        if (lcfg_edition_set_args(&gi, "C:\\h\\us", o, sizeof o) != 0 || strcmp(o, "vr_enable=0") != 0)
            strcpy_s(why, sizeof why, "args eu");
        gi.edition = LCFG_ED_US; gi.needs_allow = 1;
        strcpy_s(o, 24, "vr_enable=0");
        if (lcfg_edition_set_args(&gi, "C:\\h\\us", o, 24) != 1 || strcmp(o, "vr_enable=0") != 0)
            strcpy_s(why, sizeof why, "args zu lang");
        /* Exit-Schluessel */
        if (strcmp(lcfg_exit_msg_key(5, LCFG_ED_EU) ? lcfg_exit_msg_key(5, LCFG_ED_EU) : "", "gui.exit5") ||
            strcmp(lcfg_exit_msg_key(5, LCFG_ED_US) ? lcfg_exit_msg_key(5, LCFG_ED_US) : "", "gui.exit5_us") ||
            strcmp(lcfg_exit_msg_key(8, LCFG_ED_US) ? lcfg_exit_msg_key(8, LCFG_ED_US) : "", "gui.exit8") ||
            strcmp(lcfg_exit_msg_key(39, LCFG_ED_EU) ? lcfg_exit_msg_key(39, LCFG_ED_EU) : "", "gui.exit39") || /* W339 */
            strcmp(lcfg_exit_msg_key(16, LCFG_ED_EU) ? lcfg_exit_msg_key(16, LCFG_ED_EU) : "", "gui.exit16") || /* W516 */
            lcfg_exit_msg_key(0, LCFG_ED_US) || lcfg_exit_msg_key(1, LCFG_ED_EU) ||
            lcfg_exit_msg_key(4, LCFG_ED_US))
            strcpy_s(why, sizeof why, "exit-Schluessel");
        /* Spielertexte EN/DE */
        strcpy_s(keep, sizeof keep, sb_lang_code());
        for (li = 0; li < 2 && !why[0]; li++) {
            sb_lang_set(li ? "de" : "en");
            memset(&gv, 0, sizeof gv);
            gv.xbe_ok = 1; gv.title_id = 0x43430002u; gv.region = 1u; gv.ntsc_u = 1; gv.version = 7;
            strcpy_s(gv.label, sizeof gv.label, "Steel Battalion (USA, NTSC-U)");
            if (!lcfg_gamever_msg(&gv, m, sizeof m) ||
                !strstr(m, "Steel Battalion (USA, NTSC-U)") ||
                !strstr(m, li ? "experimentell" : "experimental"))
                strcpy_s(why, sizeof why, li ? "Text US de" : "Text US en");
            gv.ntsc_u = 0;
            if (lcfg_gamever_msg(&gv, m, sizeof m) || !strstr(m, li ? "Diese US-Fassung" : "This US copy") ||
                !strstr(m, "NTSC-U") || !strstr(m, "43430002"))
                strcpy_s(why, sizeof why, "Text US fremd");
            gv.region = 2u;
            if (lcfg_gamever_msg(&gv, m, sizeof m) ||
                !strstr(m, li ? "nicht unterst" : "not supported") || !strstr(m, "NTSC-J") ||
                !strstr(m, "Steel Battalion (Europe, PAL)") || !strstr(m, "Steel Battalion (USA, NTSC-U)"))
                strcpy_s(why, sizeof why, "Text Japan");
        }
        sb_lang_set(keep);
        { /* optional: echtes US-Abbild (nur lokal, Pfad aus der Umgebung, nie geloggt) */
            char us[1024];
            DWORD n = GetEnvironmentVariableA("SB_TEST_US_IMAGE", us, sizeof us);
            if (!why[0] && n > 0 && n < sizeof us) {
                launcher_settings_t su;
                lcfg_defaults(&su);
                su.xbe_path[0] = su.media_root[0] = '\0';
                strcpy_s(su.game_image, sizeof su.game_image, us);
                if (lcfg_image_check(us, m, sizeof m) != 0 || !lcfg_game_info(&su, &gi) ||
                    gi.edition != LCFG_ED_US || !gi.needs_allow)
                    strcpy_s(why, sizeof why, "echtes US-Abbild nicht erkannt");
                else
                    printf("     (W231: echtes US-Abbild erkannt: %s)\n", m);
            }
        }
        if (!why[0]) {
            T_OK("W231 US-LAUNCHER: Einordnung EU/US/US-fremd/Japan, Saveordner us, allow_ntsc_u nur solange experimental, Exit 5/8/39, Texte EN/DE");
        } else {
            T_FAIL("W231 US-LAUNCHER", "%s", why);
        }
    }

    /* 20-25 (W82): UTF-8-Pfade, cfg-ANSI, Oberflaeche, Hintergrundbild,
     * Launcher-Einstellung, Vorschau/Offscreen (launcher_gui.c). */
    gui_selftest(client_override, &pass, &fail);
    /* 42 (W171 LAUNCHER-P2P3): Regelwerk R1-R30 als reine Logik. */
    lrules_selftest(&pass, &fail);
    /* 30-37 (W148): Packs-Seite + Render-Skalierung (launcher_packtest.c). */
    packs_selftest(&pass, &fail);
    lupd_selftest(&pass, &fail); /* W250 UPDATE-CHECK (ohne Netz) */
    lgb_selftest(&pass, &fail); /* W650 PACK-MGR: GameBanana-Client (Attrappen, ohne Netz) */
    lcw_selftest(&pass, &fail); /* W827 KAMP-K40: Kampagnen-Tab, Datenschicht (Attrappen, ohne Netz) */
    lcp_selftest(&pass, &fail); /* W839 KAMP-K40b: eigene Kampagnendaten, Uebertrag (ohne Netz) */
    ltr_selftest(&pass, &fail); /* W850 KAMP-HANDEL: Handel der eigenen Seite (ohne Netz) */
    lgame_selftest(&pass, &fail); /* W276 LOC-LAUNCH (Spielauswahl, LoC-Abbild, Startsperre) */
    lacc_selftest(&pass, &fail); /* W328 STEELNET-ACCOUNT (Krypto, Pin, DPAPI, Discord-Rueckleitung, Kind-Umgebung) */
    lach_selftest(&pass, &fail); /* W537 LAUNCHER-SLIM: Konto-Hilfsprogramm sb_account.exe (Protokoll, Abbruch) */
#if defined(SB_HAVE_LOCTP) && SB_HAVE_LOCTP
    loctp_selftest(&pass, &fail); /* W336 LOC-TESTPARTNER (Profile, Ketten, Auswertung, Start/Stopp mit Attrappe) */
#endif
    lorig_selftest(&pass, &fail); /* W278 ORIG-FLAG (Einordnung, Hinweis, Back to original, 4:3, Einmal-Start) */
    g_llay_pass = g_llay_fail = 0; /* W281 LAUNCHER-SIZE: Layout 0/a/b (rein) */
    llay_selftest(llay_rep);
    pass += g_llay_pass;
    fail += g_llay_fail;
    { /* W250: user.cfg nur mit der Update-Antwort = weiter Erststart */
        char d[1100], uc[1200];
        int k1 = -1, k2 = -1;
        launcher_settings_t s1;
        u8_GetTempPath(d, sizeof d);
        strcat_s(d, sizeof d, "w250_firstrun");
        lcfg_mkdir_p(d);
        _snprintf_s(uc, sizeof uc, _TRUNCATE, "%s/user.cfg", d);
        u8_DeleteFile(uc);
        if (lupd_cfg_set(uc, 0) == 0) {
            app_load_effective(d, &s1, NULL, 0, &k1, "de");
        }
        if ((f = NULL, u8_fopen_s(&f, uc, "a")) == 0 && f) {
            fputs("width=1280\n", f);
            fclose(f);
            app_load_effective(d, &s1, NULL, 0, &k2, "de");
        }
        u8_DeleteFile(uc);
        if (k1 == 0 && k2 == 1 && s1.width == 1280) {
            T_OK("W250 update: user.cfg nur mit Update-Antwort bleibt Erststart, mit weiteren Werten nicht");
        } else {
            T_FAIL("W250 update Erststart", "kind %d/%d", k1, k2);
        }
        sb_lang_set("de");
    }

    la_selftest(&pass, &fail); /* W272 ALPHA-TEST: VT-Liste, Pruefung, Kette, Testordner, A/B */
    alpha_gui_selftest(client_override, &pass, &fail); /* W272: Seite Alpha Test */
    ld_selftest(&pass, &fail); /* W279 DIAG-CRASH: Erkennung, einmalig, Issue-Link, Paket, Bereinigung */
    lst_selftest(&pass, &fail); /* W713 PROTON-DIAG: Start-Meilensteine, start_fail, Haenger beim Start, Rueckfall */
    dg_gui_selftest(client_override, &pass, &fail); /* W279: Absturz-Karte */
    dg_start_gui_selftest(client_override, &pass, &fail); /* W713: Startbericht-Karte */
    sc_gate_gui_selftest(client_override, &pass, &fail); /* W857 (#253): Wine-Shader-Compiler vor dem Start */
    lst_alone_selftest(&pass, &fail); /* W866 (#262): Laufzeit-Art, Portal-Pfade, Text "Launcher allein" */
    w866_gui_selftest(client_override, &pass, &fail); /* W866 (#262): Steam-Hinweis unter reinem Wine/Flatpak */
    dg_w720_gui_selftest(client_override, &pass, &fail); /* W720: Absturz-Karte in beiden Tabs */
    w282_gui_selftest(client_override, &pass, &fail); /* W282 ISSUE6 */
    w283_gui_selftest(client_override, &pass, &fail); /* W283 ORIG-KEY-BIND */
    w290_gui_selftest(client_override, &pass, &fail); /* W290 QUICK-SHOT */
    w303_gui_selftest(client_override, &pass, &fail); /* W303 AUDIO-VOLUME */
    w299_bind_selftest(&pass, &fail); /* W299 REPLAY */
    w365_gui_selftest(client_override, &pass, &fail); /* W365 BIND-COMBO */
    w432_gui_selftest(client_override, &pass, &fail); /* W432 HOTAS-AXES: Belegungsdialog */
    w560_gui_selftest(client_override, &pass, &fail); /* W560: VR-Zentrieren auf Pad/HOTAS/Controller */
    w419_gui_selftest(client_override, &pass, &fail); /* W419 CTRL-EXPORT */
    w438_gui_selftest(client_override, &pass, &fail); /* W438 CTRL-RESET-040 */
    w430_selftest(&pass, &fail); /* W430 CTRL-IMPORT-FUZZ (kurz) */
    if (!ls_replay_selftest()) { T_OK("W254 replay list (folders, SaveMeta name, mission, signature state, order, set args)"); }
    else { T_FAIL("W254 replay list", "%s", "failed"); }
    if (!ls_selftest()) { T_OK("W199 save-import layouts, conflicts, backup, ZIP roundtrip, rejection"); }
    else { T_FAIL("W199 save-import", "%s", "failed"); }
    { /* W332 SEC: Funde aus dem Fuzzing der Launcher-Parser (tests/fuzz/proj_launcher) - frueher Absturz
       * (strcpy_s-Abbruch) bzw. Lesen/Schreiben hinter den Puffer */
        /* static: cli_selftest hat schon einen grossen Rahmen; mehr Stack laesst die GUI-Pruefung (Fenster-
         * Callbacks) ueberlaufen (0xC000041D) */
        static char longv[3000], ln[3200], d[1100], uc[1200];
        static launcher_settings_t s1;
        static lgame_state_t g1;
        static lctrl_bind_t b1;
        char why[160] = "", u8o[64];
        size_t k;
        memset(longv, 'A', sizeof longv - 1);
        longv[sizeof longv - 1] = '\0';
        u8_GetTempPath(d, sizeof d);
        strcat_s(d, sizeof d, "w332_fuzz");
        lcfg_mkdir_p(d);
        _snprintf_s(uc, sizeof uc, _TRUNCATE, "%s/user.cfg", d);
        /* a) user.cfg / Profil: Pfadwert 600 Zeichen (Feld 512) wird verworfen, Rest gilt */
        if ((f = NULL, u8_fopen_s(&f, uc, "w")) == 0 && f) {
            fprintf(f, "xbe_path=%.600s\nwidth=1280\nlauncher_loc_image=%.1000s\n", longv, longv);
            fclose(f);
        }
        lcfg_defaults(&s1);
        if (lcfg_load_file(uc, &s1) != 0 || s1.width != 1280 || strlen(s1.xbe_path) >= 512)
            strcpy_s(why, sizeof why, "user.cfg langer Pfad");
        if (!why[0] && (lgame_cfg_load(uc, &g1) != 0 || g1.loc_image[0]))
            strcpy_s(why, sizeof why, "LoC-Abbild langer Pfad");
        u8_from_acp(longv, u8o, sizeof u8o);
        if (!why[0] && u8o[0])
            strcpy_s(why, sizeof why, "u8_from_acp zu lang");
        /* b) lcfg_save_user: leere alte Datei, und alte Datei, deren verwaltete Zeilen beim Ersetzen stark wachsen */
        if (!why[0]) {
            if ((f = NULL, u8_fopen_s(&f, uc, "w")) == 0 && f) {
                fclose(f);
            }
            lcfg_defaults(&s1);
            if (lcfg_save_user(uc, &s1) != 0 || !st_file_has(uc, "width="))
                strcpy_s(why, sizeof why, "save_user leere Datei");
        }
        if (!why[0]) {
            lcfg_defaults(&s1);
            memset(s1.xbe_path, 'x', 500);
            s1.xbe_path[500] = '\0';
            strcpy_s(s1.media_root, sizeof s1.media_root, s1.xbe_path);
            strcpy_s(s1.hdd_root, sizeof s1.hdd_root, s1.xbe_path);
            strcpy_s(s1.game_image, sizeof s1.game_image, s1.xbe_path);
            memset(s1.photo_dir, 'p', 390);
            s1.photo_dir[390] = '\0';
            if ((f = NULL, u8_fopen_s(&f, uc, "w")) == 0 && f) {
                fputs("xbe_path=\nmedia_root=\nhdd_root=\ngame_image=\n", f);
                fclose(f);
            }
            /* vorher: Reserve fest 4 KB -> letzte Schluessel ([ui] lang) abgeschnitten/verstuemmelt */
            if (lcfg_save_user(uc, &s1) != 0 || !st_file_has(uc, "\nlang=") ||
                !st_file_has(uc, "game_image=xxxxxxxxxx"))
                strcpy_s(why, sizeof why, "save_user Wachstum");
        }
        u8_DeleteFile(uc);
        /* c) Eingabe-Profil: Alternative > 95 Zeichen wird verworfen, kurze bleibt */
        if (!why[0]) {
            _snprintf_s(ln, sizeof ln, _TRUNCATE, "photo = KEY:%.200s, KEY:F11\n", longv);
            lctrl_bind_load_text(ln, &b1);
            k = (size_t)lctrl_bind_elem_index("photo");
            if (k >= LCTRL_ELEM_N || b1.row[k].n_alt != 1 || strcmp(b1.row[k].alt[0], "KEY:F11") != 0)
                strcpy_s(why, sizeof why, "Profil lange Alternative");
        }
        {
            wchar_t w1[1200];
            u8_to_w(d, w1, 1200);
            RemoveDirectoryW(w1);
        }
        if (!why[0]) {
            T_OK("W332 fuzz findings: overlong cfg path values/profile alternatives ignored (no strcpy_s abort), lcfg_save_user empty file + growth, u8_from_acp bound");
        } else {
            T_FAIL("W332 fuzz findings", "%s", why);
        }
    }
    st_valid_cleanup(); /* COMM-SELFTEST2 */
    /* W455 UNICODE-PATHS: Prozess mit UTF-8-Codepage (Manifest); Ordner mit Kyrillisch, Japanisch und Akzent
     * per A-API und CRT anlegen/schreiben/umbenennen/loeschen, cfg-Rundlauf in UTF-8, alte ANSI-cfg lesbar,
     * Umgebung (SB_USERDATA_ROOT-Weg) verlustfrei. Nur im Temp-Ordner. */
    {
#define W455_DIR "\xD0\x98" "\xD0\xB3" "\xD0\xBE" "\xD1\x80" "\xD1\x8C" " " "\xE3\x83\x86" "\xE3\x82\xB9" "\xE3\x83\x88" " " "\xC3\xA9"
        static char base[1200], dir[1400], p1[1500], p2[1500], cfgp[1500], raw[8192], ev[1500];
        static wchar_t wd[1400], we[1500];
        const char *why = NULL;
        size_t n = 0;
        FILE *fh = NULL;
        u8_GetTempPath(base, sizeof base);
        _snprintf_s(dir, sizeof dir, _TRUNCATE, "%ssb_w455_%lu", base, GetCurrentProcessId());
        CreateDirectoryA(dir, NULL);
        _snprintf_s(dir, sizeof dir, _TRUNCATE, "%ssb_w455_%lu\\" W455_DIR, base, GetCurrentProcessId());
        if (!u8_acp_is_utf8()) {
            why = "GetACP != 65001 (Manifest activeCodePage fehlt?)";
        } else if (!CreateDirectoryA(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
            why = "CreateDirectoryA (UTF-8) scheitert";
        } else if (u8_to_w(dir, wd, 1400) <= 0 || !(GetFileAttributesW(wd) & FILE_ATTRIBUTE_DIRECTORY) ||
                   GetFileAttributesW(wd) == INVALID_FILE_ATTRIBUTES) {
            why = "Ordner per W-API nicht unter dem Unicode-Namen";
        }
        if (!why) { /* CRT (fopen, schmal): Replay-artige Datei schreiben, lesen, umbenennen, loeschen */
            _snprintf_s(p1, sizeof p1, _TRUNCATE, "%s\\replay_\xC3\xA9.bin", dir);
            _snprintf_s(p2, sizeof p2, _TRUNCATE, "%s\\replay_\xD0\x98.bin", dir);
            if (fopen_s(&fh, p1, "wb") != 0 || !fh) {
                why = "fopen(w) im Unicode-Ordner";
            } else {
                fwrite("W455", 1, 4, fh);
                fclose(fh);
                fh = NULL;
                memset(raw, 0, 8);
                if (fopen_s(&fh, p1, "rb") != 0 || !fh) {
                    why = "fopen(r)";
                } else {
                    n = fread(raw, 1, 8, fh);
                    fclose(fh);
                    if (n != 4 || memcmp(raw, "W455", 4) != 0) why = "Inhalt";
                    else if (!MoveFileA(p1, p2)) why = "MoveFileA (umbenennen)";
                    else if (!DeleteFileA(p2) || GetFileAttributesA(p2) != INVALID_FILE_ATTRIBUTES) why = "DeleteFileA";
                }
            }
        }
        if (!why) { /* cfg-Rundlauf: Pfade UTF-8 in der Datei, gleich zurueck */
            _snprintf_s(cfgp, sizeof cfgp, _TRUNCATE, "%s\\user.cfg", dir);
            lcfg_defaults(&a);
            _snprintf_s(a.hdd_root, sizeof a.hdd_root, _TRUNCATE, "%s\\HDD", dir);
            _snprintf_s(a.game_image, sizeof a.game_image, _TRUNCATE, "%s\\game.iso", dir);
            memset(raw, 0, sizeof raw);
            if (lcfg_save_user(cfgp, &a) != 0) {
                why = "lcfg_save_user";
            } else if (u8_fopen_s(&fh, cfgp, "rb") != 0 || !fh) {
                why = "cfg nicht lesbar";
            } else {
                n = fread(raw, 1, sizeof raw - 1, fh);
                fclose(fh);
                lcfg_defaults(&b);
                lcfg_load_file(cfgp, &b);
                if (!strstr(raw, W455_DIR)) why = "cfg enthaelt den Pfad nicht als UTF-8";
                else if (strcmp(a.hdd_root, b.hdd_root) != 0 || strcmp(a.game_image, b.game_image) != 0)
                    why = "cfg-Rundlauf ungleich";
            }
        }
        if (!why) { /* alte cfg aus der ANSI-Zeit: Bytes der System-Codepage -> UTF-8 */
            static const char old1252[] = "hdd_root=w455_J\xF6rg_HDD\n";
            if (u8_fopen_s(&fh, cfgp, "wb") != 0 || !fh) {
                why = "alte cfg schreiben";
            } else {
                fwrite(old1252, 1, sizeof old1252 - 1, fh);
                fclose(fh);
                lcfg_defaults(&b);
                lcfg_load_file(cfgp, &b);
                if (u8_legacy_acp() == 1252 && strcmp(b.hdd_root, "w455_J\xC3\xB6rg_HDD") != 0) why = "alte ANSI-cfg falsch gelesen";
                else if (!u8_valid(b.hdd_root)) why = "alte ANSI-cfg ergibt ungueltiges UTF-8";
            }
        }
        if (!why) { /* Umgebung (Launcher -> Client, z. B. SB_USERDATA_ROOT): A setzen, W lesen */
            SetEnvironmentVariableA("SB_W455_TEST", dir);
            if (GetEnvironmentVariableW(L"SB_W455_TEST", we, 1500) == 0 || wcscmp(we, wd) != 0) why = "Umgebung A->W";
            else if (GetEnvironmentVariableA("SB_W455_TEST", ev, sizeof ev) == 0 || strcmp(ev, dir) != 0) why = "Umgebung W->A";
            SetEnvironmentVariableA("SB_W455_TEST", NULL);
        }
        if (cfgp[0]) u8_DeleteFile(cfgp);
        RemoveDirectoryA(dir);
        _snprintf_s(dir, sizeof dir, _TRUNCATE, "%ssb_w455_%lu", base, GetCurrentProcessId());
        RemoveDirectoryA(dir);
        printf("     (W455: Codepage %u, Alt-Codepage %u)\n", GetACP(), u8_legacy_acp());
        if (!why) {
            T_OK("W455 unicode paths (UTF-8 codepage, Cyrillic/Japanese/accent folder: create/write/read/rename/delete, cfg UTF-8 roundtrip, legacy ANSI cfg, env)");
        } else {
            T_FAIL("W455 unicode paths", "%s", why);
        }
#undef W455_DIR
    }
    /* W414: Stapel-Reserve des Hauptthreads. Vorher lag die Spitze bei ~1008 von 1024 KB (cli_selftest
     * hatte 13 lctrl_bind_t a ~31 KB auf dem Stapel, Rahmen 640 KB), kleine Zusaetze liefen in C00000FD.
     * Spitze = festgeschriebener Stapel (TIB StackBase - StackLimit); Grenze 75 % der PE-Reserve,
     * damit Zuwachs als FAIL auffaellt statt als Absturz. Stapelgroesse bleibt Standard (kein /STACK). */
    {
        NT_TIB *tib = (NT_TIB *)NtCurrentTeb();
        const IMAGE_DOS_HEADER *dh = (const IMAGE_DOS_HEADER *)GetModuleHandleW(NULL);
        const IMAGE_NT_HEADERS *nh = (const IMAGE_NT_HEADERS *)((const char *)dh + dh->e_lfanew);
        unsigned long peak = (unsigned long)(((char *)tib->StackBase - (char *)tib->StackLimit) / 1024);
        unsigned long resv = (unsigned long)(nh->OptionalHeader.SizeOfStackReserve / 1024);
        printf("     (W414: Stapel-Spitze %lu KB von %lu KB Reserve)\n", peak, resv);
        if (resv && peak * 4 <= resv * 3) {
            T_OK("W414 stack headroom (main thread peak <= 75 % of the default reserve, big test buffers static)");
        } else {
            T_FAIL("W414 stack headroom", "Spitze %lu KB von %lu KB", peak, resv);
        }
    }
    printf("selftest: %d PASS, %d FAIL\n", pass, fail);
    return fail ? 1 : 0;
#undef T_OK
#undef T_FAIL
}
