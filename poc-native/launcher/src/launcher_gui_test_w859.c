/* launcher_gui_test_w859.c - W859 SLOW-PC (#259): GUI-Selbsttest (Fall 77m). Laeuft im offenen Test-Fenster
 * (ausserhalb des Bildschirms, ohne Fokus), nur Temp-Dateien (eigener Ausgabeordner + user.cfg), kein Client. Prueft:
 *  1 Regel des Knopfs (spq_plan): nur wenn Grafik hilft (GPU, CPU im Renderer) und vom Stand abweicht
 *  2 ohne Datei / kaputte Datei: keine Karte; SB-Reiter oder andere Frage offen: keine Karte
 *  3 Warnung: Karte mit Zeitpunkt, Spielschritten, Bildern/s, Ursache und Rat; nur ihre Knoepfe sichtbar
 *  4 Wegklicken: gemerkt (user.cfg), kommt mit derselben Datei nicht wieder (auch nach Neuladen)
 *  5 erneutes Auftreten (neuer Zeitpunkt): Karte wieder da; Esc klickt weg
 *  6 Knopf: Rueckfrage "Nein" aendert nichts; "Ja" setzt nur Grafik (Preset Original, Bildrate 20), Karte weg, Undo
 *    stellt den alten Stand her; CPU (Emulation): kein Knopf
 *  7 Texte EN/DE vorhanden, ohne "we" */
#include "launcher_gui_int.h"
#include "loc_slowpc_core.h"

static void w859_rec(lspc_rec *r, unsigned long long t, int cause, int bneck)
{
    memset(r, 0, sizeof *r);
    r->t = t;
    r->dur = 190;
    r->n = 2;
    r->tps10 = 176;
    r->fps10 = 176;
    r->cause = cause;
    r->bneck = bneck;
    r->cpu = 22;
    r->gpu = 96;
    r->pre = 5;
    r->w = 1920;
    r->h = 1080;
}

static int w859_vis(int id)
{
    HWND h = ctl(id);
    return h && IsWindowVisible(h);
}

__declspec(noinline) void w859_gui_selftest(int *pass, int *fail)
{
    char why[400] = "", tmp[1024], dir[1200], cfg[1200], keep_ucfg[1200], t[4096], txt[2400];
    int keep_game = g_game, keep_page = g_page, keep_conf = g_confirm_auto;
    launcher_settings_t s0, s;
    lspc_rec r;
    int o = 0, ip = 0;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw859_spq_%lu", tmp, GetCurrentProcessId());
    _snprintf_s(cfg, sizeof cfg, _TRUNCATE, "%sw859_user_%lu.cfg", tmp, GetCurrentProcessId());
    CreateDirectoryA(dir, NULL);
    lspc_file_delete(dir, 1);
    strcpy_s(keep_ucfg, sizeof keep_ucfg, g_ucfg_test);
    write_file(cfg, "[display]\nwidth=1280\n");
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, cfg);
    strcpy_s(g_spq_test_logs, sizeof g_spq_test_logs, dir);
    g_spq_test = 1;
    spq_load();
    loctab_set_game(LGAME_LOC);
    show_page(P_PLAY);
    snap_settings(&s0);

    /* 1. Regel des Knopfs */
    if (!spq_plan(LSPC_C_GPU, SBPR_B_GPU, 0, 0, &o, &ip) || !o || ip ||
        !spq_plan(LSPC_C_GPU, SBPR_B_GPU, 1, 120, &o, &ip) || o || !ip ||
        spq_plan(LSPC_C_GPU, SBPR_B_GPU, 1, 0, &o, &ip) ||
        !spq_plan(LSPC_C_CPU, SBPR_B_RENDER, 0, 60, &o, &ip) || !o || !ip ||
        spq_plan(LSPC_C_CPU, SBPR_B_CPU_EMU, 0, 60, &o, &ip) || spq_plan(LSPC_C_CPU, SBPR_B_CPU_BOTS, 0, 0, &o, &ip) ||
        spq_plan(LSPC_C_UNKNOWN, SBPR_B_PACING, 0, 60, &o, &ip))
        strcpy_s(why, sizeof why, "1: Regel spq_plan");

    /* 2. keine Datei / kaputt / SB / andere Frage */
    if (!why[0]) {
        g_spq_dismissed = 0;
        spq_eval();
        if (g_spq_open) strcpy_s(why, sizeof why, "2: Karte ohne Datei");
    }
    if (!why[0]) {
        wchar_t p[700];
        FILE *f = NULL;
        if (sbct_path(p, 700, dir, 1, LSPC_FILE) && _wfopen_s(&f, p, L"wb") == 0 && f) {
            fputs("v=1;t=5;dur=1;name=Seeker\n", f);
            fclose(f);
        }
        spq_eval();
        if (g_spq_open) strcpy_s(why, sizeof why, "2: Karte mit kaputter Datei");
    }
    w859_rec(&r, 1797070000ull, LSPC_C_GPU, SBPR_B_GPU);
    if (!why[0] && !lspc_file_write(dir, 1, &r)) strcpy_s(why, sizeof why, "2: Datei nicht geschrieben");
    if (!why[0]) {
        loctab_set_game(LGAME_SB);
        spq_eval();
        if (g_spq_open) strcpy_s(why, sizeof why, "2: Karte auf dem SB-Reiter");
        loctab_set_game(LGAME_LOC); /* Reiterwechsel prueft selbst (spq_eval) */
        if (!why[0] && !g_spq_open) strcpy_s(why, sizeof why, "2: Wechsel auf LoC zeigt die Karte nicht");
        if (g_spq_open) spq_command(ID_SPQ_CLOSE);
        g_spq_dismissed = 0;
        g_prq_open = 1;
        spq_eval();
        if (!why[0] && g_spq_open) strcpy_s(why, sizeof why, "2: Karte ueber der Frage Leistungsberichte");
        g_prq_open = 0;
    }

    /* 3. Warnung */
    if (!why[0]) {
        sb_lang_set("en");
        spq_eval();
        pump();
        if (!g_spq_open || !w859_vis(ID_SPQ_CLOSE) || !w859_vis(ID_SPQ_APPLY) || w859_vis(ID_START_BIG))
            _snprintf_s(why, sizeof why, _TRUNCATE, "3: Karte offen %d Knoepfe %d/%d Start %d", g_spq_open,
                        w859_vis(ID_SPQ_CLOSE), w859_vis(ID_SPQ_APPLY), w859_vis(ID_START_BIG));
        spq_text(&r, txt, sizeof txt);
        if (!why[0] && (!strstr(txt, "17.6 of 20") || !strstr(txt, "(17.6 frames") || !strstr(txt, "3 minutes") ||
                        !strstr(txt, "graphics card") || !strstr(txt, "96 %") || !strstr(txt, "driver") ||
                        !strstr(txt, "2026-")))
            _snprintf_s(why, sizeof why, _TRUNCATE, "3: Text %.300s", txt);
        if (!why[0]) {
            w859_rec(&r, 1797070000ull, LSPC_C_CPU, SBPR_B_CPU_EMU);
            r.dur = 45;
            spq_text(&r, txt, sizeof txt);
            if (!strstr(txt, "processor") || !strstr(txt, "45 seconds") || !strstr(txt, "background"))
                _snprintf_s(why, sizeof why, _TRUNCATE, "3: CPU-Text %.300s", txt);
            w859_rec(&r, 1797070000ull, LSPC_C_GPU, SBPR_B_GPU);
        }
    }

    /* 4. Wegklicken */
    if (!why[0]) {
        on_command(ID_SPQ_CLOSE, BN_CLICKED);
        pump();
        gt_read(cfg, t, sizeof t);
        if (g_spq_open || w859_vis(ID_SPQ_CLOSE) || !strstr(t, "launcher_slowpc_dismissed=1797070000"))
            strcpy_s(why, sizeof why, "4: Wegklicken nicht gemerkt");
        g_spq_dismissed = 0;
        spq_load();
        spq_eval();
        if (!why[0] && (g_spq_dismissed != 1797070000ull || g_spq_open))
            strcpy_s(why, sizeof why, "4: kommt mit derselben Datei wieder");
    }

    /* 5. erneutes Auftreten, Esc */
    if (!why[0]) {
        w859_rec(&r, 1797073600ull, LSPC_C_GPU, SBPR_B_GPU);
        lspc_file_write(dir, 1, &r);
        spq_after_exit();
        if (!g_spq_open) strcpy_s(why, sizeof why, "5: neues Auftreten ohne Karte");
        spq_dismiss(); /* = Esc */
        if (!why[0] && (g_spq_open || g_spq_dismissed != 1797073600ull)) strcpy_s(why, sizeof why, "5: Esc");
    }

    /* 6. Knopf: Rueckfrage, nur Grafik, Undo */
    if (!why[0]) {
        launcher_settings_t a = s0;
        lcfg_gfx_apply(&a, LGP_ENHANCED | LGP_VIVID);
        a.interp_fps = 120;
        ui_from_settings(&a);
        snap_settings(&a); /* Stand vor dem Knopf */
        w859_rec(&r, 1797077200ull, LSPC_C_GPU, SBPR_B_GPU);
        lspc_file_write(dir, 1, &r);
        spq_eval();
        spq_test_plan(&o, &ip);
        if (!g_spq_open || !o || !ip) _snprintf_s(why, sizeof why, _TRUNCATE, "6: Plan %d/%d offen %d", o, ip, g_spq_open);
        g_confirm_auto = 0; /* Rueckfrage: Nein */
        if (!why[0]) {
            on_command(ID_SPQ_APPLY, BN_CLICKED);
            snap_settings(&s);
            if (!g_spq_open || memcmp(&s, &a, sizeof s) != 0) strcpy_s(why, sizeof why, "6: Nein hat etwas geaendert");
        }
        g_confirm_auto = 1;
        if (!why[0]) {
            launcher_settings_t e;
            on_command(ID_SPQ_APPLY, BN_CLICKED);
            pump();
            snap_settings(&s);
            e = s; /* nur Grafik: gleiche Werte bis auf Preset-Felder und Bildrate */
            if (g_spq_open || lcfg_gfx_preset(&s, gfx_lock_now()) != LGP_ORIGINAL || s.interp_fps != 0 ||
                g_spq_dismissed != 1797077200ull)
                _snprintf_s(why, sizeof why, _TRUNCATE, "6: Ja - offen %d Preset %d Bildrate %d", g_spq_open,
                            lcfg_gfx_preset(&s, gfx_lock_now()), s.interp_fps);
            lcfg_gfx_apply(&e, LGP_ENHANCED | LGP_VIVID);
            e.interp_fps = a.interp_fps;
            e.gfx_custom = a.gfx_custom;
            if (!why[0] && (e.width != a.width || e.height != a.height || e.window_mode != a.window_mode ||
                            strcmp(e.media_root, a.media_root) != 0 || e.rt_scale != a.rt_scale))
                strcpy_s(why, sizeof why, "6: Knopf hat mehr als Grafik geaendert");
            if (!why[0] && !g_undo_on) strcpy_s(why, sizeof why, "6: kein Undo");
        }
        if (!why[0]) {
            on_command(ID_UNDO, BN_CLICKED);
            pump();
            snap_settings(&s);
            if (lcfg_gfx_preset(&s, gfx_lock_now()) != lcfg_gfx_preset(&a, gfx_lock_now()) || s.interp_fps != 120)
                _snprintf_s(why, sizeof why, _TRUNCATE, "6: Undo - Preset %d Bildrate %d", lcfg_gfx_preset(&s, gfx_lock_now()),
                            s.interp_fps);
        }
        if (!why[0]) { /* CPU (Emulation): Grafik hilft nicht -> kein Knopf */
            w859_rec(&r, 1797080800ull, LSPC_C_CPU, SBPR_B_CPU_EMU);
            lspc_file_write(dir, 1, &r);
            spq_eval();
            pump();
            if (!g_spq_open || w859_vis(ID_SPQ_APPLY) || !w859_vis(ID_SPQ_CLOSE))
                strcpy_s(why, sizeof why, "6: CPU-Emulation mit Knopf");
            spq_dismiss();
        }
        g_confirm_auto = keep_conf;
    }

    /* 7. Texte EN/DE */
    if (!why[0]) {
        static const char *const keys[] = {"gui.spc_title", "gui.spc_text", "gui.spc_num", "gui.spc_dur_s", "gui.spc_dur_m",
                                           "gui.spc_c_gpu", "gui.spc_c_cpu", "gui.spc_c_unk", "gui.spc_r_gpu",
                                           "gui.spc_r_cpu", "gui.spc_r_unk", "gui.spc_apply", "gui.spc_close",
                                           "gui.spc_confirm_title", "gui.spc_confirm", "gui.spc_ch_preset",
                                           "gui.spc_ch_ipf", "gui.spc_applied"};
        int l, i;
        for (l = 0; l < 2 && !why[0]; l++) {
            sb_lang_set(l ? "de" : "en");
            for (i = 0; i < (int)(sizeof keys / sizeof keys[0]) && !why[0]; i++)
                if (!LT(keys[i])[0] || strcmp(LT(keys[i]), keys[i]) == 0 || strstr(LT(keys[i]), " we ") ||
                    strstr(LT(keys[i]), "We "))
                    _snprintf_s(why, sizeof why, _TRUNCATE, "7: Text %s (%s)", keys[i], l ? "DE" : "EN");
            if (!why[0]) {
                spq_text(&r, txt, sizeof txt);
                if (!strstr(txt, l ? "17,6" : "17.6")) _snprintf_s(why, sizeof why, _TRUNCATE, "7: Zahl (%s)", l ? "DE" : "EN");
            }
        }
        sb_lang_set("en");
    }

    g_spq_open = 0;
    g_spq_test = 0;
    g_spq_test_logs[0] = 0;
    g_spq_dismissed = 0;
    ui_from_settings(&s0);
    g_confirm_auto = keep_conf;
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, keep_ucfg);
    u8_DeleteFile(cfg);
    lspc_file_delete(dir, 1);
    RemoveDirectoryA(dir);
    loctab_set_game(keep_game);
    show_page(keep_page);
    ui_refresh_visibility();
    if (!why[0]) {
        GT_OK("77m W859 SLOW-PC (Regel Knopf, keine Karte ohne/kaputte Datei, SB-Reiter, Frage offen; Warnung mit Zeitpunkt/"
              "Spielschritten/Bildern/Ursache/Rat; Wegklicken gemerkt; erneutes Auftreten; Esc; Rueckfrage Nein/Ja, nur "
              "Grafik, Undo; CPU ohne Knopf; Texte EN/DE)");
    } else {
        GT_FAIL("77m W859 SLOW-PC", "%s", why);
    }
}
