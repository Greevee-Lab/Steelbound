/* launcher_gui_netrep.c - W496 NET-TELEMETRY: Launcher-Frage "anonyme Netzwerkstatistik" (Stufe 2) und Schalter.
 *
 * Einmaliger Dialog (Karte ueber dem Fenster, alles andere ausgeblendet) mit zwei Knoepfen; "Yes" ist der
 * Standard-Knopf (Fokus, Enter). Keine vorab gesetzte Zustimmung: bis zur Antwort sendet der Client nichts
 * (net_report=0 im Start-Set). Esc bzw. Fenster schliessen = "No" fuer jetzt; dann beim naechsten Start noch genau
 * einmal fragen (launcher_net_report_dismiss), danach nicht mehr. Gefragt wird nur mit Stufe "Mit steelnet verbinden"
 * und nach der Erstabfrage "Online & Updates" (Netzbericht geht nur ueber steelnet).
 *
 * user.cfg: launcher_net_report (fehlt = nie beantwortet, 0 nein, 1 ja), launcher_net_report_dismiss (Zahl).
 * LoC-Start: net_report=0/1 im --set (launcher_gui_loc.c), der Client liest sonst nichts davon.
 * Schalter: LoC-Bereich Multiplayer > Match & Netzwerk > Reiter Netzwerk, Zeile mit dem Dialogtitel als Kurztext. */
#include "launcher_gui_int.h"
#include "sb_crashtel.h" /* W522 */
#include "launcher_start.h" /* W713 PROTON-DIAG */
#include "sb_compat.h"      /* W857: SB_CS_* */
#include "sb_perfrep_core.h" /* W768 PERF-REPORT */

#define NRQ_KEY "launcher_net_report"
#define NRQ_DISMISS_KEY "launcher_net_report_dismiss"
#define NRQ_X (CX0 + 8)
#define NRQ_W (CW - 16)
#define NRQ_Y (CY0 + 56)
#define NRQ_H 312
#define NRQ_YES_W 280
#define NRQ_NO_W 160
#define SBCQ_KEY "launcher_sbc_ask" /* W629: 1 = Frage Original-Controller beantwortet */
#define SBCQ_Y (CY0 + 96)
#define SBCQ_H 222

int g_nrq_cfg = -1;      /* -1 nie beantwortet, 0 nein, 1 ja */
int g_nrq_dismiss = 0;   /* Schliessen ohne Antwort (Esc/X) */
int g_nrq_open = 0;      /* Dialog sichtbar */
int g_nrq_asked_now = 0; /* in diesem Launcher-Lauf schon gezeigt (nur einmal je Start) */

/* Frage zeigen? Rein, fuer den Selbsttest. */
int nrq_should_ask(int cfg, int dismiss, int steel, int upd_ask)
{
    return cfg < 0 && dismiss < 2 && steel && !upd_ask;
}

/* Wert fuer den LoC-Start: nur genau "ja" sendet. */
int nrq_consent(void)
{
    return g_nrq_cfg == 1;
}

/* ";net_report=0/1" an den --set des LoC-Starts: 1 genau mit Zustimmung, sonst ausdruecklich 0 (ein alter Wert in
 * user_loc.cfg zaehlt nicht). W757 REPORT-FLUSH: auch LAN/offline 1 - vorher gab es dort 0, und der Client loeschte
 * Warteschlange und Absturz-Datensatz wie bei zurueckgezogener Zustimmung. Ohne Treffpunkt reiht der Client nur ein
 * (kein Versand); geschickt wird ueber steelnet (online) bzw. den Launcher (nrq_flush_kick). */
void nrq_set_append(char *set, size_t cap)
{
    size_t k = strlen(set);
    _snprintf_s(set + k, cap - k, _TRUNCATE, "%snet_report=%d", k ? ";" : "", nrq_consent() ? 1 : 0);
}

/* ------------------------------------------------------------------ W522 CRASH-TELEMETRY Stufe 2 */
/* Der Launcher ueberlebt einen Absturz des Spiels: nach dem Prozessende den Exitcode einordnen und den Datensatz des
 * Clients (net_crash.txt im Ausgabeordner) ergaenzen bzw. anlegen (von aussen beendet, Fenster zu ohne geordnetes Ende,
 * Absturz ohne Datensatz). Nur mit Zustimmung; der Launcher sendet nichts (Versand beim naechsten LoC-Start ueber
 * steelnet). Shots/Selbsttest beruehren nie die echten Ordner. */
static HANDLE g_ct_proc; /* LoC-Spiel (eigenes Handle aus CreateProcess) */
static ULONGLONG g_ct_t0;
ULONGLONG g_client_t0;   /* Start des SB-Spiels (do_start_ex) */

int nrq_crash_note_dir(const char *dir_u8, unsigned long code, int game, unsigned run_s)
{
    if (!nrq_consent()) return 0;
    return sbct_launcher_note(dir_u8, code, game, run_s);
}

static int ct_real_dirs(void)
{
    return g_o.shot == 0 && !g_ucfg_test[0];
}

void nrq_crash_after_exit(unsigned long code, int game, ULONGLONG t0)
{
    char logs[1200];
    unsigned s = t0 ? (unsigned)((GetTickCount64() - t0) / 1000u) : 0u;
    if (!ct_real_dirs() || !nrq_consent()) return;
    ld_dirs(g_client_dir, NULL, logs, NULL, sizeof logs);
    nrq_crash_note_dir(logs, code, game, s);
}

/* Zustimmung aus: liegender Datensatz weg (die Warteschlange loescht der naechste LoC-Start, W496) */
static void nrq_crash_forget(void)
{
    char logs[1200];
    wchar_t cp[700];
    if (!ct_real_dirs()) return;
    ld_dirs(g_client_dir, NULL, logs, NULL, sizeof logs);
    if (sbct_path(cp, 700, logs, 1, SBCT_FILE)) DeleteFileW(cp);
    lnrq_forget(logs); /* W757: auch Warteschlange, Versand-Ablage und Laufmarke (wie der Client ohne Zustimmung) */
}

/* ------------------------------------------------------------------ W757 REPORT-FLUSH */
/* Vorgemerkte Berichte (Warteschlange des Spiels, Absturz-Datensatz) ueber den Konto-Dienst senden, auch wenn nie
 * online gespielt wird (LAN/System Link, Bots, SB). Nur mit Zustimmung, Stufe "Mit steelnet verbinden" und Online-
 * Dienst an; echter Fensterbetrieb (Shots/Selbsttest: g_nrq_fl_dry zaehlt nur). Ein Auftrag zur Zeit (Konto-Weg
 * lach_run "netrep", Hintergrund-Thread); ohne Netz still - die Berichte bleiben liegen. */
typedef struct {
    HWND h;
    char dir[1200];
    lnrq_res_t r;
    int net, perf;  /* W768: Netzbericht-Warteschlange (W496/W522) bzw. Leistungsberichte (eigene Zustimmung) senden */
    lnrq_res_t pr;  /* W768: Ergebnis Leistungsberichte */
} nrq_fl_job;
static int g_nrq_fl_busy, g_nrq_fl_again, g_nrq_fl_sent;

static DWORD WINAPI nrq_fl_thread(LPVOID p)
{
    nrq_fl_job *j = (nrq_fl_job *)p;
    lach_res_t *res = (lach_res_t *)calloc(1, sizeof *res);
    char e[48];
    if (res) {
        if (j->net) {
            lach_run("netrep", j->dir, SB_NET_VERSION, NULL, NULL, SB_EDITION_COMMUNITY ? 1 : 0, 60000, NULL, res, e, sizeof e);
            j->r = res->nrq;
        }
        if (j->perf) { /* W768: eigener Auftrag, POST /v1/perf_report */
            memset(res, 0, sizeof *res);
            lach_run("perfrep", j->dir, SB_NET_VERSION, NULL, NULL, 0, 60000, NULL, res, e, sizeof e);
            j->pr = res->nrq;
        }
        free(res);
    } else {
        j->r.left = 1;
    }
    if (!PostMessageW(j->h, WM_APP_NRQ, 0, (LPARAM)j)) free(j);
    return 0;
}

int nrq_flush_kick(void)
{
    nrq_fl_job *j;
    HANDLE th;
    int net = nrq_consent(), perf = prq_level() == 2; /* W768: Leistungsberichte erst nach der Vorschau */
    if ((!net && !perf) || netm_get() != NETM_STEEL || !onl_srv_on()) return 0;
#if SB_LAUNCHER_SELFTEST /* W939 V8: Trockenlauf nur im Test-Launcher (launcher_testhooks.h) */
    if (g_nrq_fl_dry) {
        g_nrq_fl_dry_n++;
        return 1;
    }
#endif
    if (!g_hwnd || !g_snp_live || !ct_real_dirs()) return 0;
    if (g_nrq_fl_busy) { /* laeuft schon: danach noch einmal (z. B. Spielende waehrend des Start-Versands) */
        g_nrq_fl_again = 1;
        return 0;
    }
    j = (nrq_fl_job *)calloc(1, sizeof *j);
    if (!j) return 0;
    j->h = g_hwnd;
    ld_dirs(g_client_dir, NULL, j->dir, NULL, sizeof j->dir);
    j->net = net && j->dir[0] && lnrq_pending(j->dir);
    j->perf = perf && j->dir[0] && lprq_pending(j->dir); /* W768 */
    if (!j->net && !j->perf) {
        free(j);
        return 0;
    }
    g_nrq_fl_busy = 1;
    if (j->net) g_nrq_fl_sent = 0; /* W768: ein reiner Leistungsbericht-Versand laesst "Report sent" stehen */
    th = CreateThread(NULL, 0, nrq_fl_thread, j, 0, NULL);
    if (!th) {
        g_nrq_fl_busy = 0;
        free(j);
        return 0;
    }
    CloseHandle(th);
    return 1;
}

void nrq_flush_msg(LPARAM lp)
{
    nrq_fl_job *j = (nrq_fl_job *)lp;
    g_nrq_fl_busy = 0;
    if (j) {
        if (j->net) {
            g_nrq_fl_sent = j->r.sent > 0 && j->r.left == 0 && !j->r.busy;
            printf("[netrep] W757: %d gesendet, %d verworfen, %d liegen%s%s%s\n", j->r.sent, j->r.dropped, j->r.left,
                   j->r.busy ? " (Spiel laeuft)" : "", j->r.error[0] ? ", " : "", j->r.error);
        }
        if (j->perf)
            printf("[perfrep] W768: %d Leistungsbericht(e) gesendet, %d verworfen, %d liegen%s%s%s\n", j->pr.sent,
                   j->pr.dropped, j->pr.left, j->pr.busy ? " (Spiel laeuft)" : "", j->pr.error[0] ? ", " : "", j->pr.error);
        free(j);
    }
    if (g_nrq_fl_again) {
        g_nrq_fl_again = 0;
        nrq_flush_kick();
    }
    dg_relabel(); /* Karte: "Report sent" */
}

int nrq_flush_sent(void)
{
    return g_nrq_fl_sent && nrq_consent();
}

/* ------------------------------------------------------------------ W644 EXIT-WATCH */
/* Unabhaengig von der Zustimmung (nichts verlaesst den Rechner): Ende des Spiels einordnen, bei ungeordnetem Ende
 * ohne Client-Bericht einen Bericht im lokalen Absturz-Ordner anlegen (launcher_diag.c ld_exit_report). Shots und
 * Selbsttests beruehren nie die echten Ordner. */
static ld_watch_t g_xw[2];
static int g_xw_on[2];
/* W713 PROTON-DIAG: Start-Meilensteine des Spielprozesses (launcher_start.c), Haenger beim Start, start_fail */
static lst_watch_t g_lst[2];
static struct { int on, cls, game, ms; unsigned long code; unsigned run_s; sb_ms_state g; } g_ct_pend; /* letzter Startbericht */

/* W713: opt-in-Datensatz um Start-Meilenstein/compat ergaenzen bzw. anlegen - nur mit Zustimmung; sonst fuer den Knopf
 * "Send anonymous report" merken (Zustimmung per Klick, dann einmal nachtragen). */
static void xw_ct_note(int cls, unsigned long code, int game, unsigned run_s, int ms, const sb_ms_state *g, int remember)
{
    char logs[1200], tok[32];
    int dx = 0;
    if (remember) { /* W720: nur im Speicher (auch im Selbsttest); geschrieben wird erst unten mit echten Ordnern */
        memset(&g_ct_pend, 0, sizeof g_ct_pend);
        g_ct_pend.on = 1;
        g_ct_pend.cls = cls;
        g_ct_pend.code = code;
        g_ct_pend.game = game;
        g_ct_pend.run_s = run_s;
        g_ct_pend.ms = ms;
        if (g) g_ct_pend.g = *g;
    }
    if (!ct_real_dirs() || !nrq_consent()) return;
    ld_dirs(g_client_dir, NULL, logs, NULL, sizeof logs);
    lst_compat_token(g, tok, sizeof tok, &dx);
    sbct_launcher_note_ex(logs, cls, code, game ? SBCT_G_LOC : SBCT_G_SB, run_s, ms, tok, dx);
}

/* W713: Zustimmung eben erteilt (Knopf auf der Karte): gemerkten Startbericht einmal als Datensatz ablegen */
void xw_ct_pending_flush(void)
{
    if (!g_ct_pend.on || !nrq_consent()) return;
    g_ct_pend.on = 0;
    xw_ct_note(g_ct_pend.cls, g_ct_pend.code, g_ct_pend.game, g_ct_pend.run_s, g_ct_pend.ms,
               g_ct_pend.g.pid ? &g_ct_pend.g : NULL, 0);
}

int xw_ct_pending(void)
{
    return g_ct_pend.on;
}

/* W713: Start-Versuch (vor CreateProcess) bzw. sein Ergebnis - start_launcher.txt im Log-Ordner */
void xw_launch_begin(int game, const char *image_u8)
{
    char logs[1200];
    if (!ct_real_dirs()) return;
    ld_dirs(g_client_dir, NULL, logs, NULL, sizeof logs);
    lst_launch_begin(logs, game, image_u8);
}

/* W857 (#253): Text zur Shader-Compiler-Probe (Wine-Version, Mindestversion, Abhilfe). 1 = Start endet beim Schritt
 * shader (Text gesetzt), 0 = in Ordnung. */
int xw_shader_text(char *out, size_t cap, int full)
{
    char ver[24], v[40];
    unsigned hr = 0;
    int st = lst_shader_check(&hr, ver, sizeof ver);
    if (!lst_shader_blocks(st)) {
        if (out && cap) out[0] = '\0';
        return 0;
    }
    if (ver[0]) _snprintf_s(v, sizeof v, _TRUNCATE, "Wine %s", ver);
    else strcpy_s(v, sizeof v, "Wine");
    _snprintf_s(out, cap, _TRUNCATE, LT(full ? "gui.sc_text" : "gui.sc_status"), v, hr);
    return 1;
}

/* W857 (#253): vor dem Start unter Wine/Proton - mit diesem Shader-Compiler endet das Spiel beim Schritt shader.
 * Klar sagen, was fehlt (Mindestversion, winetricks d3dcompiler_47), statt still abzubrechen. Start trotzdem moeglich
 * (z. B. eigener Compiler im Spielordner); einmal bestaetigt, fragt der Launcher in diesem Lauf nicht mehr.
 * 1 = starten, 0 = abgebrochen (Statuszeile gesetzt). */
static int g_sc_ok;
int xw_shader_gate(void)
{
    char t[1600];
    if (g_sc_ok || !xw_shader_text(t, sizeof t, 1)) return 1;
    strcat_s(t, sizeof t, "\n\n");
    strcat_s(t, sizeof t, LT("gui.sc_ask"));
    if (ui_msgbox(g_hwnd, t, LT("gui.sc_title"), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES) {
        g_sc_ok = 1;
        return 1;
    }
    xw_shader_text(t, sizeof t, 0);
    set_status_k(t, 2);
    return 0;
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_gui_netrep_test.inc"
#endif

void xw_launch_spawned(int ok, unsigned gle, void *proc)
{
    if (!ct_real_dirs()) return;
    lst_launch_spawned(ok, gle, proc);
}

/* W713: Launcher-Start - voriger Lauf ohne beobachtetes Ende (Launcher war zu bzw. wurde mit beendet)? */
static int g_fb_ms, g_fb_game, g_fb_done;
void xw_fallback(void)
{
    char crash[1200], logs[1200], data[1200], nm[64];
    if (!ct_real_dirs()) return;
    ld_dirs(g_client_dir, crash, logs, data, sizeof crash);
    g_fb_done = lst_fallback(g_client_dir, logs, crash, data, nm, sizeof nm, &g_fb_ms, &g_fb_game) == 1;
}

void xw_fallback_note(void) /* nach nrq_load (Zustimmung bekannt) */
{
    if (!g_fb_done) return;
    g_fb_done = 0;
    xw_ct_note(SBCT_C_OTHER, 0, g_fb_game, 0, g_fb_ms, NULL, 1);
}

void xw_begin(int game, void *proc)
{
    char crash[1200], logs[1200], data[1200];
    int g = game ? 1 : 0;
    g_xw_on[g] = 0;
    if (!proc || !ct_real_dirs()) return;
    ld_dirs(g_client_dir, crash, logs, data, sizeof crash);
    ld_watch_begin(&g_xw[g], proc, crash);
    lst_watch_begin(&g_lst[g], g_client_dir, logs, crash, data, proc, g); /* W713 */
    g_xw_on[g] = 1;
}

void xw_tick(int game)
{
    int g = game ? 1 : 0;
    if (!g_xw_on[g]) return;
    ld_watch_tick(&g_xw[g]);
    if (lst_watch_tick(&g_lst[g], &g_xw[g].x) == 1) { /* W713: Haenger beim Start - Bericht liegt, Spiel laeuft weiter */
        int st = sb_ms_stop_step(&g_lst[g].l, &g_lst[g].g);
        xw_ct_note(SBCT_C_HANG, 0, g, (unsigned)((GetTickCount64() - g_lst[g].t0) / 1000u), st ? st : SB_MS_MENU,
                   &g_lst[g].g, 1);
        /* Hinweis erst nach dem Ende des Spiels (kein Fokuswechsel, solange es laeuft): xw_end -> dg_after_exit */
    }
}

/* W713: Spiel ist zu Ende und es gibt einen neuen Bericht - Launcher sichtbar machen, ohne Fokus zu nehmen
 * (minimiert -> wiederherstellen ohne Aktivieren, Taskleiste blinkt). Nur echter Betrieb, nie in Tests. */
static void xw_attention(void)
{
    FLASHWINFO fi;
    if (!g_hwnd || gui_offscreen()) return;
    if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_SHOWNOACTIVATE);
    memset(&fi, 0, sizeof fi);
    fi.cbSize = sizeof fi;
    fi.hwnd = g_hwnd;
    fi.dwFlags = FLASHW_TRAY | FLASHW_TIMERNOFG;
    FlashWindowEx(&fi);
}

/* W720 LOC-CRASHCARD: Statuszeile nach dem Spielende - beide Spiele gleich; nie "Client started" stehen lassen.
 * r wie xw_finish. Eigene Meldung zum Exitcode (lcfg_exit_msg_key) hat Vorrang. */
static void xw_end_status(int g, unsigned long code, int r)
{
    const char *k = lcfg_exit_msg_key(code, g ? LCFG_ED_NONE : g_client_ed);
    if (k) {
        set_status_k(LT(k), 2);
    } else if (r > 0) {
        set_status_k(LT("gui.st_game_crash"), 2);
    } else if (r < 0) {
        set_status_k(LT("gui.st_game_crash_norep"), 2);
    } else {
        set_status_k(LT("gui.st_game_closed"), 0);
    }
}

/* W720 LOC-CRASHCARD: eine Regel fuer beide Tabs (SB und LoC). Endet das Spiel per Absturz, Haenger oder Abbruch vor
 * dem Menue - auch mitten im Match -, liegt danach ein Bericht und die Karte (Send anonymously / Diagnostics / GitHub)
 * erscheint sofort; normales Ende zeigt nichts. lst = Start-Beobachtung (W713) auswerten (Selbsttest: 0).
 * Rueckgabe: 0 geordnet, 1 Startbericht, 2 exit.txt im Bericht des Clients, 3 eigener Bericht des Clients bei
 * geordnetem Exitcode, 4 Bericht des Launchers, -1 Fehler (Ende ungeordnet, Bericht nicht geschrieben). */
int xw_finish(int game, unsigned long code, ld_exit_t *x, const char *since, int lst)
{
    char crash[1200], logs[1200], data[1200], nm[64];
    int g = game ? 1 : 0, r = 0, ms = 0;
    ld_dirs(g_client_dir, crash, logs, data, sizeof crash);
    if (lst) {
        r = lst_watch_end(&g_lst[g], code, x, nm, sizeof nm, &ms); /* W713: Abbruch vor dem Menue -> Startbericht */
    }
    if (r != 1) {
        r = ld_exit_report(g_client_dir, crash, logs, data, since, x, nm, sizeof nm);
        if (r == 1) r = 4;
        if (r == 0 && ld_crash_since(crash, since, nm, sizeof nm)) r = 3; /* W720: Client-Bericht, Exitcode geordnet */
    }
    /* Datensatz nur mit Zustimmung; mit Bericht fuer "Send anonymously" merken (Zustimmung per Klick, W713) */
    xw_ct_note(r == 3 ? SBCT_C_OTHER : -1, code, g, x->run_s, ms, lst ? &g_lst[g].g : NULL, r > 0);
    xw_end_status(g, code, r);
    if (r > 0) {
        dg_after_exit(); /* Karte "The last session crashed" bzw. "The last start stopped" gleich zeigen */
        xw_attention();
    }
    return r;
}

int xw_end(int game, unsigned long code)
{
    int g = game ? 1 : 0;
    ld_exit_t x;
    if (!g_xw_on[g]) return 0;
    g_xw_on[g] = 0;
    x = g_xw[g].x;
    x.code = code;
    x.game = g;
    x.run_s = (unsigned)((GetTickCount64() - g_xw[g].t0) / 1000u);
    return xw_finish(g, code, &x, g_xw[g].since, 1);
}

int nrq_ct_running(void) /* W792: LoC-Spiel laeuft (Weihnachts-Skin bewegt sich dann nicht) */
{
    return g_ct_proc != NULL;
}

void nrq_ct_watch(void *proc)
{
    if (g_ct_proc) CloseHandle(g_ct_proc);
    g_ct_proc = (HANDLE)proc;
    g_ct_t0 = GetTickCount64();
    xw_begin(1, proc); /* W644 */
    if (g_ct_proc && g_hwnd) SetTimer(g_hwnd, NRQ_CT_TIMER, 1000, NULL);
}

void nrq_ct_tick(void)
{
    DWORD code = 0;
    if (!g_ct_proc) {
        KillTimer(g_hwnd, NRQ_CT_TIMER);
        return;
    }
    if (WaitForSingleObject(g_ct_proc, 0) != WAIT_OBJECT_0) {
        xw_tick(1); /* W644: Fensterzustand je Sekunde */
        return;
    }
    GetExitCodeProcess(g_ct_proc, &code);
    CloseHandle(g_ct_proc);
    g_ct_proc = NULL;
    KillTimer(g_hwnd, NRQ_CT_TIMER);
    nrq_crash_after_exit(code, SBCT_G_LOC, g_ct_t0);
    xw_end(1, code); /* W644 */
    prq_after_exit(); /* W768: Leistungsbericht liegt, Vorschau fehlt -> Hinweis */
    spq_after_exit(); /* W859: eigener PC hat ein Online-Match gebremst -> Warnung */
    nrq_flush_kick(); /* W757: Warteschlange (auch nach LAN-Spielen) ueber den Konto-Dienst */
}

/* SB-Start: ";net_report=1" nur mit Zustimmung und Stufe steelnet (SB sendet nie selbst; der Absturz-Datensatz geht
 * mit dem naechsten LoC-Start raus). Ohne Zustimmung bleibt der Start unveraendert. 1 = angehaengt. */
int nrq_sb_set_append(char *set, size_t cap)
{
    size_t k = strlen(set);
    if (!nrq_consent() || netm_get() != NETM_STEEL || !onl_srv_on()) return 0;
    _snprintf_s(set + k, cap - k, _TRUNCATE, "%snet_report=1", k ? ";" : "");
    return 1;
}

void nrq_load(void)
{
    char up[1200], line[256];
    FILE *f = NULL;
    g_nrq_cfg = -1;
    g_nrq_dismiss = 0;
    user_cfg_path(up, sizeof up);
    if (u8_fopen_s(&f, up, "r") != 0 || !f) return;
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, NRQ_KEY "=", sizeof NRQ_KEY) == 0) { /* letzte Zeile gewinnt; nur 0/1 */
            const char *v = line + sizeof NRQ_KEY;
            g_nrq_cfg = v[0] == '1' ? 1 : v[0] == '0' ? 0 : -1;
        } else if (strncmp(line, NRQ_DISMISS_KEY "=", sizeof NRQ_DISMISS_KEY) == 0) {
            int d = atoi(line + sizeof NRQ_DISMISS_KEY);
            g_nrq_dismiss = d < 0 ? 0 : d > 9 ? 9 : d;
        }
    }
    fclose(f);
    if (g_nrq_cfg != 1) nrq_crash_forget(); /* W522: ohne Zustimmung kein liegender Absturz-Datensatz */
    prq_load(); /* W768: eigene Zustimmung Leistungsberichte */
    spq_load(); /* W859: zuletzt weggeklickte Langsamer-PC-Warnung */
}

static void nrq_show(int on)
{
    g_nrq_open = on;
    ui_refresh_visibility();
    if (on && g_hwnd && ctl(ID_NRQ_YES) && g_o.shot == 0) {
        SetFocus(ctl(ID_NRQ_YES)); /* Standard-Knopf im eigenen Fenster (kein Fensterwechsel) */
    }
    redraw_all();
}

/* Pruefen und ggf. zeigen (Start, nach der Erstabfrage, nach Stufenwechsel). W629: ist diese Frage erledigt bzw. nicht
 * dran, folgt die Frage nach dem Original-Controller (sbcq_eval). */
void nrq_eval(void)
{
    if (g_nrq_open) return;
    if (!g_nrq_asked_now && nrq_should_ask(g_nrq_cfg, g_nrq_dismiss, netm_get() == NETM_STEEL, g_upd_ask)) {
        g_nrq_asked_now = 1;
        nrq_show(1);
        return;
    }
    prq_eval(); /* W768: danach die Frage zu den Leistungsberichten (sie ruft sbcq_eval) */
}

void nrq_set(int yes)
{
    g_nrq_cfg = yes ? 1 : 0;
    onl_save_key(NRQ_KEY, g_nrq_cfg); /* Shots/Selbsttest: nie geschrieben */
    if (!g_nrq_cfg) nrq_crash_forget(); /* W522 */
    if (g_nrq_cfg) xw_ct_pending_flush(); /* W713: Zustimmung per Knopf auf der Startbericht-Karte */
    if (g_nrq_cfg) nrq_flush_kick(); /* W757: eben vorgemerkten Bericht gleich senden */
    if (ctl(ID_LNET_NETREP)) ui_set_checked(ID_LNET_NETREP, g_nrq_cfg == 1);
}

static void nrq_answer(int yes)
{
    nrq_set(yes);
    set_status_k(LT(yes ? "gui.nrq_done_yes" : "gui.nrq_done_no"), 1);
    nrq_show(0);
    prq_eval(); /* W768: Leistungsberichte, danach W629 Original-Controller */
}

/* Esc bzw. Fenster zu ohne Antwort: wie "No" (nichts senden), naechster Start fragt hoechstens noch einmal. */
void nrq_dismiss(void)
{
    if (!g_nrq_open) return;
    g_nrq_dismiss++;
    onl_save_key(NRQ_DISMISS_KEY, g_nrq_dismiss);
    g_nrq_open = 0;
    if (g_hwnd) {
        ui_refresh_visibility();
        redraw_all();
    }
    if (g_hwnd && g_o.shot == 0) prq_eval(); /* W768/W629 (nicht beim Schliessen des Fensters: dann ist g_hwnd weg) */
}

/* W713: Knopf "Send anonymous report" ohne bestehende Zustimmung - dieselbe Frage wie beim Erststart (ein Klick auf
 * "Yes" erteilt sie, xw_ct_pending_flush legt dann den Datensatz des Startberichts ab). */
void nrq_ask_now(void)
{
    if (g_nrq_open) return;
    nrq_show(1);
}

void nrq_build(HWND w)
{
    int by = NRQ_Y + NRQ_H - 52;
    mk(w, K_ACCENT, ID_NRQ_YES, P_PLAY, NRQ_X + NRQ_W - 22 - NRQ_YES_W, by, NRQ_YES_W, 34, LT("gui.nrq_yes"), 0);
    mk(w, K_BTN, ID_NRQ_NO, P_PLAY, NRQ_X + NRQ_W - 22 - NRQ_YES_W - 12 - NRQ_NO_W, by, NRQ_NO_W, 34, LT("gui.nrq_no"), 0);
    by = SBCQ_Y + SBCQ_H - 52; /* W629: Frage Original-Controller (gleiche Bauart) */
    mk(w, K_ACCENT, ID_SBCQ_YES, P_PLAY, NRQ_X + NRQ_W - 22 - NRQ_YES_W, by, NRQ_YES_W, 34, LT("gui.sbcq_yes"), 0);
    mk(w, K_BTN, ID_SBCQ_NO, P_PLAY, NRQ_X + NRQ_W - 22 - NRQ_YES_W - 12 - NRQ_NO_W, by, NRQ_NO_W, 34, LT("gui.sbcq_no"), 0);
    prq_build(w); /* W768 */
    spq_build(w); /* W859 */
}

void nrq_relabel(void)
{
    if (ctl(ID_NRQ_YES)) ui_settext(ctl(ID_NRQ_YES), LT("gui.nrq_yes"));
    if (ctl(ID_NRQ_NO)) ui_settext(ctl(ID_NRQ_NO), LT("gui.nrq_no"));
    if (ctl(ID_SBCQ_YES)) ui_settext(ctl(ID_SBCQ_YES), LT("gui.sbcq_yes")); /* W629 */
    if (ctl(ID_SBCQ_NO)) ui_settext(ctl(ID_SBCQ_NO), LT("gui.sbcq_no"));
    prq_relabel(); /* W768 */
    spq_relabel(); /* W859 */
}

/* Sichtbarkeit: offen = nur die beiden Knoepfe (und Fenster-Knoepfe), alles andere aus; sonst Knoepfe aus.
 * W629: ebenso fuer die Frage nach dem Original-Controller. */
int nrq_visible(int id)
{
    int pv = prq_visible(id); /* W768: Frage Leistungsberichte offen = nur ihre Knoepfe */
    if (pv >= 0) return pv;
    pv = spq_visible(id); /* W859: Langsamer-PC-Warnung offen = nur ihre Knoepfe */
    if (pv >= 0) return pv;
    if (id == ID_NRQ_YES || id == ID_NRQ_NO) return g_nrq_open;
    if (id == ID_SBCQ_YES || id == ID_SBCQ_NO) return g_sbcq_open && !g_nrq_open;
    if ((!g_nrq_open && !g_sbcq_open) || id == ID_CLOSE || id == ID_MIN) return -1;
    return 0;
}

int nrq_command(int id)
{
    if (id == ID_NRQ_YES || id == ID_NRQ_NO) {
        nrq_answer(id == ID_NRQ_YES);
        return 1;
    }
    if (id == ID_SBCQ_YES || id == ID_SBCQ_NO) { /* W629 */
        sbcq_answer(id == ID_SBCQ_YES);
        return 1;
    }
    if (spq_command(id)) return 1; /* W859 */
    return prq_command(id); /* W768 */
}

void nrq_paint(void)
{
    if (g_prq_open) { /* W768 */
        prq_paint();
        return;
    }
    if (g_spq_open) { /* W859 */
        spq_paint();
        return;
    }
    if (g_sbcq_open && !g_nrq_open) { /* W629 */
        L_fill(0, TITLE_H, WIN_W, WIN_H - TITLE_H, C_DIALOG, 235, 0);
        L_fill(NRQ_X, SBCQ_Y, NRQ_W, SBCQ_H, C_DIALOG, 255, 12);
        card(NRQ_X, SBCQ_Y, NRQ_W, SBCQ_H, LT("gui.sbcq_title"));
        label(F_SMALL, LT(lx_under_wine() ? "gui.sbcq_text_linux" : "gui.sbcq_text"), NRQ_X + 22, /* W748 */ SBCQ_Y + 50, NRQ_W - 44, SBCQ_H - 50 - 70, C_TEXT);
        return;
    }
    if (!g_nrq_open) return;
    L_fill(0, TITLE_H, WIN_W, WIN_H - TITLE_H, C_DIALOG, 235, 0);
    L_fill(NRQ_X, NRQ_Y, NRQ_W, NRQ_H, C_DIALOG, 255, 12); /* deckender Grund unter der Karte */
    card(NRQ_X, NRQ_Y, NRQ_W, NRQ_H, LT("gui.nrq_title"));
    label(F_SMALL, LT("gui.nrq_text"), NRQ_X + 22, NRQ_Y + 50, NRQ_W - 44, NRQ_H - 50 - 70, C_TEXT);
}

/* ------------------------------------------------------------------ W629 SBC-ASK */
/* Ersteinrichtung (Nutzer 30.11.): nach der Erstabfrage "Online & updates" und der Frage zur Netzwerkstatistik, wenn
 * der Original-Controller (USB-Adapter) nicht eingerichtet ist (sbc_usb aus): einmal fragen, ob er eingerichtet werden
 * soll. "Open setup guide" = Seite Steuerung + vorhandene Einrichtungsanleitung (Zadig, zadig_open); "Not now" (auch
 * Esc) merkt sich die Antwort. Beides schreibt launcher_sbc_ask=1 in user.cfg (Shots/Selbsttest: Temp-Datei bzw. nie). */
int g_sbcq_cfg = 0;       /* 1 = beantwortet (nie wieder fragen) */
int g_sbcq_open = 0;      /* Dialog sichtbar */
int g_sbcq_asked_now = 0; /* in diesem Launcher-Lauf schon gezeigt */

int sbcq_should_ask(int answered, int sbc_on, int upd_ask, int nrq_open)
{
    return !answered && !sbc_on && !upd_ask && !nrq_open;
}

void sbcq_load(void)
{
    char up[1200], line[256];
    FILE *f = NULL;
    g_sbcq_cfg = 0;
    user_cfg_path(up, sizeof up);
    if (u8_fopen_s(&f, up, "r") != 0 || !f) return;
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, SBCQ_KEY "=", sizeof SBCQ_KEY) == 0) { /* letzte Zeile gewinnt */
            g_sbcq_cfg = line[sizeof SBCQ_KEY] == '1';
        }
    }
    fclose(f);
}

static void sbcq_show(int on)
{
    g_sbcq_open = on;
    if (g_hwnd) {
        ui_refresh_visibility();
        if (on && ctl(ID_SBCQ_YES) && g_o.shot == 0) {
            SetFocus(ctl(ID_SBCQ_YES)); /* Standard-Knopf im eigenen Fenster (kein Fensterwechsel) */
        }
        redraw_all();
    }
}

void sbcq_eval(void)
{
    if (g_sbcq_open || g_prq_open) return; /* W768: nicht ueber der Frage Leistungsberichte */
    if (!g_sbcq_asked_now && (g_sbcq_test || !gui_offscreen()) && /* Shots nur per --state sbc_ask */
        sbcq_should_ask(g_sbcq_cfg, g_s.sbc_usb, g_upd_ask, g_nrq_open)) {
        g_sbcq_asked_now = 1;
        sbcq_show(1);
        return;
    }
    spq_eval(); /* W859: Ende der Fragen-Kette - danach die Langsamer-PC-Warnung (prueft selbst Shots/Selbsttest) */
}

void sbcq_answer(int guide)
{
    if (!g_sbcq_open) return;
    g_sbcq_cfg = 1;
    onl_save_key(SBCQ_KEY, 1); /* Shots: nie geschrieben (loctab_may_write) */
    sbcq_show(0);
    if (guide) {
        show_page(P_CTRL);
        zadig_open(); /* vorhandene Anleitung (HTML im Datenordner; Shots/Selbsttest: nur schreiben; W748: unter
                       * Wine die Linux-Anleitung) */
    } else {
        set_status_k(LT(lx_under_wine() ? "gui.sbcq_later_linux" : "gui.sbcq_later"), 1);
    }
    spq_eval(); /* W859 */
}
