/* launcher_questions.c - W896 QUESTIONS: Fragenregister und Ablauf des Abfragesystems.
 *
 * Nutzerwunsch 14.12.: jede kuenftige Opt-in-/Einstellungsfrage des Launchers laeuft ueber diese eine Stelle - einmal
 * stellen, Antwort lokal speichern (launcher_qstore.c, Abschnitt in user.cfg), spaeter an der normalen Stelle im Launcher
 * aendern. Keine eigene Uebersichtsseite: jede Frage nennt im Text, wo man die Einstellung aendert (hint_key, Pflicht).
 * Kein Netz, keine Uebertragung von Antworten, keine Eingaben im Log.
 *
 * Ablauf: beim Launcher-Start nach dem Zeigen des Fensters (lq_kick -> Takt LQ_TIMER) - erst nach der Startanimation,
 * nie waehrend ein Spiel laeuft oder ein Download installiert wird, nie ueber einem anderen modalen Dialog, nie solange
 * der Hangar offen ist (R1, lq_gate; apply prueft das vor dem Anwenden erneut, LQA_LATER). Offene Fragen
 * der Reihe nach, eine pro Dialog (Kopf "Question k of n"). Letzter Knopf "Ask me later" (auch Esc/Schliessen): beim
 * naechsten Start erneut, hoechstens LQ_LATER_MAX-mal, danach gilt der Standardwert der Frage (aendert nichts).
 * Neuinstallation und Upgrade gleich; Fragen, deren Bedingung nicht zutrifft, warten, bis sie zutrifft. Danach die
 * bisherigen Erstabfragen (Netzwerkstatistik -> Leistungsberichte -> Original-Controller, nrq_eval).
 *
 * Neue Frage hinzufuegen: poc-native/docs/QUESTIONS.md. ASCII only. */
#include "launcher_gui_int.h"
#include "launcher_questions.h"
#include <time.h>

#ifndef SB_NET_VERSION
#define SB_NET_VERSION ""
#endif

void netm_set(int m);                 /* launcher_gui.c (W397): Stufe Online & updates */
int wpx_comm_in_use(void);            /* launcher_gui_wpshare.c */
int hangar_q_community(void);         /* launcher_gui_hangar.c */
void wpl_default_path(wchar_t *out, size_t cap);

#if SB_LAUNCHER_SELFTEST
static int s_test_k; /* naechster Eintrag in g_lq_test_pick */
#endif

int lq_busy(void)
{
    long long d, t;
    int ph;
    if (g_lq_test_busy >= 0) return g_lq_test_busy;
    return client_running() || gbc_busy_mod(&d, &t, &ph) != 0;
}

/* ------------------------------------------------------------------ Frage 1: Online & updates (W250/W397) */
/* Bisher eine Karte auf der Seite Spielen (beide Spiele). Vorhandene Antwort (update_check bzw. Online an) wird
 * uebernommen, nicht erneut gefragt. Entwickler-Builds ohne Release-Version fragen nie (wie bisher). */
static const char *const kNetVal[NETM_N] = { "steelnet", "version", "offline" };

static int q_net_cond(char *val, size_t cap)
{
    if (!g_upd_ver || !g_upd_ver[0]) return LQC_NOT_NOW;
    if (!netq_should_ask(g_upd_ver, g_upd_cfg, g_loc_online)) {
        strcpy_s(val, cap, kNetVal[netm_get()]);
        return LQC_SETTLED;
    }
    return LQC_ASK;
}

static int q_net_avail(int i)
{
    return i != NETM_STEEL || onl_srv_on(); /* ohne eingerichteten Dienst nur Version/Offline */
}

static int q_net_apply(const char *v)
{
    int m;
    for (m = 0; m < NETM_N; m++)
        if (strcmp(v, kNetVal[m]) == 0) netm_set(m);
    return LQA_DONE;
}

/* ------------------------------------------------------------------ Frage 2: Community-Loadouts (0.10.0, LoC) */
static int q_comm_cond(char *val, size_t cap)
{
    wchar_t w[1200];
    char p[1300], id[40];
    if (wpx_comm_in_use()) { /* nutzt sie schon: nicht fragen */
        strcpy_s(val, cap, "in_use");
        return LQC_SETTLED;
    }
    wpl_default_path(w, 1200);
    if (!mlib_bundled_vt(p, sizeof p, id, sizeof id, NULL, 0) && GetFileAttributesW(w) == INVALID_FILE_ATTRIBUTES)
        return LQC_NOT_NOW; /* keine Community-Saetze im Paket */
    return LQC_ASK; /* W930: "Included with Steelbound" ist nie ausgeblendet (frueher W896 R1: dann nicht fragen) */
}

static int q_comm_apply(const char *v)
{
    int n;
    if (strcmp(v, "yes") != 0) return LQA_DONE; /* No / Standard: nichts aendern */
    /* R1: unmittelbar vor dem Anwenden erneut pruefen - nie ueber einer (evtl. ungespeicherten) Hangar-Auswahl, nie
     * waehrend ein Spiel laeuft oder ein Mod installiert wird. Dann nichts aendern, die Frage kommt wieder. */
    if (hangar_is_open() || lq_busy()) {
        set_status_k(LT("gui.q_apply_later"), 2);
        return LQA_LATER;
    }
    n = hangar_q_community();
    set_status_k(LT(n < 0 ? "gui.q_comm_fail" : n == 0 ? "gui.q_comm_done_new" : "gui.q_comm_done_dlg"), n < 0 ? 2 : 1);
    return LQA_DONE;
}

/* ------------------------------------------------------------------ Register (Reihenfolge = Reihenfolge der Fragen) */
static const lq_def_t kReg[] = {
    { "launcher.online_updates", "", LQ_GAME_BOTH, "gui.netq_title", "gui.q_net_text", "gui.q_net_hint", 3,
      { { "steelnet", "gui.netq_steel" }, { "version", "gui.netq_ver" }, { "offline", "gui.netq_off" } },
      "offline", q_net_cond, q_net_avail, q_net_apply },
    { "loadouts.community.v2", "0.10.0", LQ_GAME_LOC, "gui.q_comm_title", "gui.q_comm_text", "gui.q_comm_hint", 2,
      { { "yes", "gui.q_comm_yes" }, { "no", "gui.q_comm_no" } },
      "no", q_comm_cond, NULL, q_comm_apply },
};
#define LQ_NREG ((int)(sizeof kReg / sizeof kReg[0]))

int lq_reg_count(void) { return LQ_NREG; }
const lq_def_t *lq_reg_get(int i) { return i >= 0 && i < LQ_NREG ? &kReg[i] : NULL; }

/* ------------------------------------------------------------------ Ablauf */
static int s_active;
int lq_flow_active(void) { return s_active; }

static const char *cur_ver(void)
{
    return g_lq_test_ver ? g_lq_test_ver : SB_NET_VERSION;
}

/* Spiel der Frage eingerichtet? (LoC: Abbild startklar) */
static int game_ready(const lq_def_t *q)
{
    if (q->game != LQ_GAME_LOC) return 1;
    return g_lq_test_loc_ready >= 0 ? g_lq_test_loc_ready : loc_img_gate(NULL, 0) == 0;
}

/* Antwort speichern (Shots ohne Test-Datei: nie). 0 = ok. */
static int save_ans(const char *id, const char *val)
{
    lq_ans_t a;
    char p[1200];
    if (!loctab_may_write()) return 0;
    memset(&a, 0, sizeof a);
    strcpy_s(a.id, sizeof a.id, id);
    strcpy_s(a.val, sizeof a.val, val);
    a.ts = g_in_gui_selftest ? 1765800000LL : (long long)_time64(NULL);
    if (lq_ver_ok(cur_ver())) strcpy_s(a.ver, sizeof a.ver, cur_ver());
    user_cfg_path(p, sizeof p);
    if (lq_store(p, &a) != 0) {
        set_status_k(LT("gui.q_save_fail"), 2);
        return -1;
    }
    return 0;
}

int lq_dialog_parts(const lq_def_t *q, int k, int n, char *head, size_t hcap, char *text, size_t tcap,
                    const char *lbl[SBDLG_MAXB_Q], int map[SBDLG_MAXB_Q])
{
    int i, nb = 0;
    _snprintf_s(head, hcap, _TRUNCATE, LT("gui.q_head"), k + 1, n, LT(q->title_key));
    _snprintf_s(text, tcap, _TRUNCATE, "%s\n\n%s", LT(q->text_key), LT(q->hint_key));
    for (i = 0; i < q->nchoice && i < LQ_MAX_CHOICES; i++) {
        if (q->avail && !q->avail(i)) continue;
        lbl[nb] = LT(q->choice[i].label_key);
        map[nb++] = i;
    }
    lbl[nb] = LT("gui.q_later");
    map[nb++] = -1;
    return nb;
}

/* Standardknopf (Akzent, Enter) = die Antwort, die nichts aendert (dflt) - Opt-in nie vorausgewaehlt */
int lq_dialog_default(const lq_def_t *q, const int map[SBDLG_MAXB_Q], int nb)
{
    int b;
    for (b = 0; b < nb; b++)
        if (map[b] >= 0 && strcmp(q->choice[map[b]].val, q->dflt) == 0) return b;
    return nb - 1; /* sonst "Ask me later" */
}

/* Frage stellen: Index der Antwort, -1 = Ask me later, -2 = kein Dialog moeglich (spaeter erneut) */
static int ask(const lq_def_t *q, int k, int n)
{
    char head[300], text[2000];
    const char *lbl[SBDLG_MAXB_Q];
    int map[SBDLG_MAXB_Q], nb, r;
    nb = lq_dialog_parts(q, k, n, head, sizeof head, text, sizeof text, lbl, map);
    if (g_o.shot != 0) { /* Selbsttest/Shots: nie ein Fenster */
#if SB_LAUNCHER_SELFTEST /* Selbsttest: Antwort aus g_lq_test_pick, Protokoll g_lq_test_log */
        const size_t l = strlen(g_lq_test_log);
        const int pick = s_test_k < g_lq_test_npick ? g_lq_test_pick[s_test_k] : LQ_PICK_LATER;
        s_test_k++;
        if (l < sizeof g_lq_test_log)
            _snprintf_s(g_lq_test_log + l, sizeof g_lq_test_log - l, _TRUNCATE, "%s|%s|%s\n", head, q->id, text);
        if (pick == LQ_PICK_LATER) return -1;
        for (r = 0; r < nb; r++)
            if (map[r] == pick) return pick;
        return -1; /* nicht waehlbar -> wie spaeter */
#else
        return -1; /* Shots: wie "Ask me later" */
#endif
    }
    sbdlg_set_choices(lbl, nb, lq_dialog_default(q, map, nb));
    r = sbdlg_modal(g_hwnd, text, head, MB_ICONQUESTION);
    sbdlg_set_choices(NULL, 0, 0);
    if (r < SBDLG_CHOICE0 || r >= SBDLG_CHOICE0 + nb) return -2;
    return map[r - SBDLG_CHOICE0];
}

int lq_run(void)
{
    static lq_ans_t ans[LQ_MAX_ANS];
    lq_qstate_t st[LQ_NREG];
    char sv[LQ_NREG][LQ_VAL_MAX + 1];
    int idx[LQ_NREG], na, n, i, k, asked = 0;
    char p[1200];
    if (s_active) return 0;
    user_cfg_path(p, sizeof p);
    na = lq_load(p, ans, LQ_MAX_ANS);
    if (na < 0) return 0; /* Einstellungen nicht lesbar: nichts fragen (Antwort liesse sich nicht speichern) */
    s_active = 1;
#if SB_LAUNCHER_SELFTEST
    s_test_k = 0;
#endif
    for (i = 0; i < LQ_NREG; i++) {
        st[i].id = kReg[i].id;
        st[i].since = kReg[i].since;
        sv[i][0] = 0;
        if (lq_answered(ans, na, kReg[i].id) || !game_ready(&kReg[i])) {
            st[i].cond = LQC_NOT_NOW;
            continue;
        }
        st[i].cond = kReg[i].cond ? kReg[i].cond(sv[i], sizeof sv[i]) : LQC_ASK;
        if (st[i].cond == LQC_SETTLED && lq_val_ok(sv[i]) && lq_since_due(kReg[i].since, cur_ver()))
            save_ans(kReg[i].id, sv[i]); /* ohne Frage erledigt (Antwort uebernommen bzw. schon in Benutzung) */
    }
    n = lq_queue(st, LQ_NREG, ans, na, cur_ver(), idx, LQ_NREG);
    for (k = 0; k < n; k++) {
        const lq_def_t *q = &kReg[idx[k]];
        const lq_ans_t *prev = lq_find(ans, na, q->id);
        char v[LQ_VAL_MAX + 1];
        int pick, fin = 0;
        if (k > 0) { /* eine vorige Antwort kann den Zustand geaendert haben */
            const int c = q->cond ? q->cond(v, sizeof v) : LQC_ASK;
            if (c == LQC_SETTLED && lq_val_ok(v)) save_ans(q->id, v);
            if (c != LQC_ASK) continue;
        }
        pick = ask(q, k, n);
        if (pick == -2) break; /* kein Dialog moeglich: alles beim naechsten Start */
        asked++;
        if (pick >= 0) {
            /* R1: erst anwenden, dann speichern - geht es gerade nicht (LQA_LATER), bleibt die Frage offen */
            if (!q->apply || q->apply(q->choice[pick].val) != LQA_LATER) save_ans(q->id, q->choice[pick].val);
        } else if (lq_later_next(prev ? prev->val : "", q->dflt, v, sizeof v, &fin) == 0) {
            save_ans(q->id, v);
            if (fin && q->apply) q->apply(q->dflt); /* zum dritten Mal spaeter: Standardwert (aendert nichts) */
        }
    }
    s_active = 0;
    return asked;
}

void lq_kick(void)
{
    if (gui_offscreen() || !g_hwnd) return;
    SetTimer(g_hwnd, LQ_TIMER, 400, NULL);
}

int lq_gate(void)
{
    if (hangar_is_open()) return LQG_HANGAR; /* R1: eigenes Fenster, das Hauptfenster bleibt dabei bedienbar */
    if (intro_active() || !g_hwnd || !IsWindowVisible(g_hwnd) || IsIconic(g_hwnd) || !IsWindowEnabled(g_hwnd))
        return LQG_WAIT;
    if (lq_busy()) return LQG_BUSY; /* zuletzt: Prozessliste ist teurer als die Fensterpruefungen */
    return LQG_GO;
}

void lq_on_timer(void)
{
    const int g = lq_gate();
    if (g == LQG_HANGAR || g == LQG_BUSY) {
        SetTimer(g_hwnd, LQ_TIMER, 3000, NULL); /* Hangar/Spiel/Download: seltener pruefen (Prozessliste) */
        return;
    }
    if (g != LQG_GO) return; /* spaeter erneut (Takt laeuft weiter) */
    KillTimer(g_hwnd, LQ_TIMER);
    lq_run();
    nrq_eval(); /* danach die bisherigen Erstabfragen (Netzwerkstatistik -> Leistungsberichte -> Controller) */
}
