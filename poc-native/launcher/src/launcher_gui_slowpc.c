/* launcher_gui_slowpc.c - W859 SLOW-PC (GitHub #259): wegklickbare Warnung "Dein PC hat ein Online-Match gebremst".
 *
 * Das Spiel legt nach einer erkannten Episode (loc_slowpc.c, Regeln loc_slowpc_core.h) die Datei slow_pc.txt in seinen
 * Ausgabeordner (wie Perf-/Netzbericht-Ablage): Zeitpunkt, erreichte Spielschritte/s, Bilder/s, Ursache GPU/CPU,
 * Einstellungen - nur Zahlen, bleibt lokal. Der Launcher zeigt danach (nach dem Spielende bzw. beim naechsten Start, nur
 * auf dem LoC-Reiter und wenn keine andere Frage offen ist) eine Karte mit Zeitpunkt, Spielschritten, Bildern/s,
 * Ursache und konkretem Rat. Knoepfe:
 *  - "Dismiss" (Esc): weg bis zum naechsten Auftreten (user.cfg launcher_slowpc_dismissed = Zeitpunkt der Datei);
 *  - "Apply recommended settings" (nur wenn Einstellungen helfen und vom Stand abweichen): Rueckfrage mit der Liste
 *    der Aenderungen, dann NUR Grafikwerte (Preset Original, Bildrate 20 Original) und "Undo" in der Statuszeile
 *    (set_status_undo wie die Preset-Knoepfe). Gespeichert wird wie bei jeder Grafik-Aenderung beim Start/Speichern.
 * Fenster schliessen ohne Antwort = kein Wegklicken (Karte kommt beim naechsten Start wieder).
 * Shots/Selbsttest beruehren nie die echten Ordner (Testordner g_spq_test_logs). Quelltext ASCII. */
#include "launcher_gui_int.h"
#include "loc_slowpc_core.h"
#include <time.h>

int onl_save_keystr(const char *key, const char *val); /* launcher_gui_loc.c */

#define SPQ_KEY "launcher_slowpc_dismissed"
#define SPQ_X (CX0 + 8)
#define SPQ_W (CW - 16)
#define SPQ_Y (CY0 + 24)
#define SPQ_H 440
#define SPQ_APPLY_W 280
#define SPQ_CLOSE_W 160

int g_spq_open = 0;
unsigned long long g_spq_dismissed = 0;
static lspc_rec s_rec;
static int s_plan_orig, s_plan_ipf; /* geplante Aenderungen des Knopfs */
static char s_text[2400];

/* Ausgabeordner des Clients; 0 = nicht verfuegbar (Shots/Selbsttest ohne Testordner) */
static int spq_logs(char *logs, size_t cap)
{
    logs[0] = 0;
    if (g_spq_test_logs[0]) {
        strcpy_s(logs, cap, g_spq_test_logs);
        return 1;
    }
    if (g_o.shot != 0 || g_ucfg_test[0]) return 0;
    ld_dirs(g_client_dir, NULL, logs, NULL, cap);
    return logs[0] != 0;
}

void spq_load(void)
{
    char up[1200], line[256];
    FILE *f = NULL;
    g_spq_dismissed = 0;
    user_cfg_path(up, sizeof up);
    if (u8_fopen_s(&f, up, "r") != 0 || !f) return;
    while (fgets(line, sizeof line, f)) /* letzte Zeile gewinnt */
        if (strncmp(line, SPQ_KEY "=", sizeof SPQ_KEY) == 0) g_spq_dismissed = _strtoui64(line + sizeof SPQ_KEY, NULL, 10);
    fclose(f);
}

/* Rein (Selbsttest): was der Knopf aendern wuerde. Nur wenn Grafik hilft: GPU, oder CPU im Renderer (Renderarbeit des
 * Spiel-Threads); Emulation/Bots: Grafik hilft nicht -> kein Knopf. Rueckgabe 1 = Knopf zeigen. */
int spq_plan(int cause, int bneck, int cur_original, int cur_ipf, int *set_orig, int *ipf_off)
{
    int helps = cause == LSPC_C_GPU || (cause == LSPC_C_CPU && bneck == SBPR_B_RENDER);
    *set_orig = helps && !cur_original;
    *ipf_off = helps && cur_ipf != 0;
    return *set_orig || *ipf_off;
}

/* Rein (Selbsttest): Kartentext aus dem Datensatz (UTF-8). */
void spq_text(const lspc_rec *r, char *out, size_t cap)
{
    char when[64], tps[16], fps[16], dur[32], cause[256];
    const char *rk;
    struct tm tmv;
    __time64_t t = (__time64_t)r->t;
    when[0] = 0;
    if (_localtime64_s(&tmv, &t) == 0) strftime(when, sizeof when, "%Y-%m-%d %H:%M", &tmv);
    _snprintf_s(tps, sizeof tps, _TRUNCATE, LT("gui.spc_num"), r->tps10 / 10u, r->tps10 % 10u);
    _snprintf_s(fps, sizeof fps, _TRUNCATE, LT("gui.spc_num"), r->fps10 / 10u, r->fps10 % 10u);
    if (r->dur < 120u) _snprintf_s(dur, sizeof dur, _TRUNCATE, LT("gui.spc_dur_s"), (int)r->dur);
    else _snprintf_s(dur, sizeof dur, _TRUNCATE, LT("gui.spc_dur_m"), (int)((r->dur + 30u) / 60u));
    if (r->cause == LSPC_C_GPU) {
        _snprintf_s(cause, sizeof cause, _TRUNCATE, LT("gui.spc_c_gpu"), (int)r->gpu);
        rk = "gui.spc_r_gpu";
    } else if (r->cause == LSPC_C_CPU) {
        _snprintf_s(cause, sizeof cause, _TRUNCATE, LT("gui.spc_c_cpu"), (int)r->cpu);
        rk = "gui.spc_r_cpu";
    } else {
        strcpy_s(cause, sizeof cause, LT("gui.spc_c_unk"));
        rk = "gui.spc_r_unk";
    }
    _snprintf_s(out, cap, _TRUNCATE, LT("gui.spc_text"), when, tps, fps, dur, cause, LT(rk));
}

static int spq_cur_original(void)
{
    launcher_settings_t s;
    snap_settings(&s);
    return lcfg_gfx_preset(&s, gfx_lock_now()) == LGP_ORIGINAL;
}

static int spq_cur_ipf(void)
{
    launcher_settings_t s;
    snap_settings(&s);
    return s.interp_fps;
}

static void spq_show(int on)
{
    g_spq_open = on;
    if (!g_hwnd) return;
    if (ctl(ID_SPQ_APPLY)) ui_settext(ctl(ID_SPQ_APPLY), LT("gui.spc_apply"));
    ui_refresh_visibility();
    if (on && g_o.shot == 0) {
        HWND f = ctl(s_plan_orig || s_plan_ipf ? ID_SPQ_APPLY : ID_SPQ_CLOSE);
        if (f) SetFocus(f); /* eigenes Fenster, kein Fensterwechsel */
    }
    redraw_all();
}

/* Datei liegt, ist neuer als das letzte Wegklicken, LoC-Reiter, keine andere Frage offen -> zeigen */
void spq_eval(void)
{
    char logs[1200];
    lspc_rec r;
    if (g_spq_open || g_nrq_open || g_prq_open || g_sbcq_open || !g_hwnd) return;
    if (!g_spq_test && gui_offscreen()) return;
    if (g_game != LGAME_LOC || !spq_logs(logs, sizeof logs) || !lspc_file_read(logs, 1, &r)) return;
    if (r.t <= g_spq_dismissed) return;
    s_rec = r;
    spq_plan(r.cause, r.bneck, spq_cur_original(), spq_cur_ipf(), &s_plan_orig, &s_plan_ipf);
    spq_text(&s_rec, s_text, sizeof s_text);
    spq_show(1);
}

void spq_dismiss(void)
{
    if (!g_spq_open) return;
    g_spq_dismissed = s_rec.t;
    {
        char v[32];
        _snprintf_s(v, sizeof v, _TRUNCATE, "%llu", s_rec.t);
        onl_save_keystr(SPQ_KEY, v); /* Shots: nie geschrieben (loctab_may_write); Selbsttest: eigene user.cfg */
    }
    spq_show(0);
}

/* Knopf: Rueckfrage mit der Liste, dann nur Grafikwerte setzen; "Undo" in der Statuszeile */
static void spq_apply(void)
{
    launcher_settings_t before, after;
    char list[400], q[900];
    int was_open = g_spq_open;
    list[0] = 0;
    if (s_plan_orig) strcat_s(list, sizeof list, LT("gui.spc_ch_preset"));
    if (s_plan_ipf) strcat_s(list, sizeof list, LT("gui.spc_ch_ipf"));
    if (!list[0]) return;
    _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.spc_confirm"), list);
    if (!ui_confirm(q, LT("gui.spc_confirm_title"))) return; /* Nein: Karte bleibt offen */
    snap_settings(&before);
    after = before;
    if (s_plan_orig) {
        lcfg_gfx_apply(&after, LGP_ORIGINAL);
        if (pergame_box_169()) { /* W414: LoC 16:9 - gesperrte Raender bleiben (wie die Preset-Knoepfe) */
            after.edge_mode = before.edge_mode;
            after.edge_fade_width = before.edge_fade_width;
            after.edge_fade_strength = before.edge_fade_strength;
        }
    }
    if (s_plan_ipf) after.interp_fps = 0;
    ui_from_settings(&after);
    if (was_open) spq_dismiss(); /* erledigt: kommt erst bei erneutem Auftreten wieder */
    set_status_undo(LT("gui.spc_applied"), &before);
    ui_refresh_visibility();
    redraw_all();
}

void spq_after_exit(void) { spq_eval(); }

void spq_build(HWND w)
{
    int by = SPQ_Y + SPQ_H - 52;
    mk(w, K_ACCENT, ID_SPQ_APPLY, P_PLAY, SPQ_X + SPQ_W - 22 - SPQ_APPLY_W, by, SPQ_APPLY_W, 34, LT("gui.spc_apply"), 0);
    mk(w, K_BTN, ID_SPQ_CLOSE, P_PLAY, SPQ_X + SPQ_W - 22 - SPQ_APPLY_W - 12 - SPQ_CLOSE_W, by, SPQ_CLOSE_W, 34,
       LT("gui.spc_close"), 0);
}

void spq_relabel(void)
{
    if (ctl(ID_SPQ_APPLY)) ui_settext(ctl(ID_SPQ_APPLY), LT("gui.spc_apply"));
    if (ctl(ID_SPQ_CLOSE)) ui_settext(ctl(ID_SPQ_CLOSE), LT("gui.spc_close"));
    if (g_spq_open) spq_text(&s_rec, s_text, sizeof s_text);
}

/* offen = nur ihre Knoepfe (Knopf "Apply" nur mit Plan) und Fenster-Knoepfe; -1 = keine Aussage */
int spq_visible(int id)
{
    if (id == ID_SPQ_CLOSE) return g_spq_open;
    if (id == ID_SPQ_APPLY) return g_spq_open && (s_plan_orig || s_plan_ipf);
    if (!g_spq_open || id == ID_CLOSE || id == ID_MIN) return -1;
    return 0;
}

void spq_paint(void)
{
    if (!g_spq_open) return;
    L_fill(0, TITLE_H, WIN_W, WIN_H - TITLE_H, C_DIALOG, 235, 0);
    L_fill(SPQ_X, SPQ_Y, SPQ_W, SPQ_H, C_DIALOG, 255, 12);
    card(SPQ_X, SPQ_Y, SPQ_W, SPQ_H, LT("gui.spc_title"));
    label(F_SMALL, s_text, SPQ_X + 22, SPQ_Y + 50, SPQ_W - 44, SPQ_H - 50 - 70, C_TEXT);
}

int spq_command(int id)
{
    if (id == ID_SPQ_CLOSE) {
        spq_dismiss();
        return 1;
    }
    if (id == ID_SPQ_APPLY) {
        spq_apply();
        return 1;
    }
    return 0;
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_gui_slowpc_test.inc"
#endif
