/* loc_hostmig.c - W520 HOSTMIG (GitHub #123, LOC_BOOT §96): Host-Wechsel der LoC-Lobby im Spiel.
 *
 * Der Dienst (steelnet) waehlt bei Weggang des Hosts den stabilsten Spieler als neuen Host und behaelt die Lobby
 * (Raumcode, Sichtbarkeit, Modus, Mitspieler-Verbindungen). Das Spiel selbst kennt keine Host-Migration: verliert ein
 * Client in der Lobby den Host, geht der Lobby-Automat in den Zustand 0x31 („expelled“, LOC_RE1 §6.3, FUN_000511E0).
 * Dieses Modul baut die Spiel-Session danach selbst neu auf, ohne Neustart und ohne Eingabe des Spielers:
 *   - neuer Host: Meldung bestaetigen, Create Match, Mission, CREATE (wie die Testfolge W344 „Ersteller“),
 *   - uebrige: Meldung bestaetigen, Search Match, Eintrag waehlen, Seite, beitreten (wie „Mitspieler“), mit
 *     Wiederholung, bis der neue Host sein Match anbietet.
 * Tasten gehen nur an das virtuelle Menue-Pad (loc_pad.c, unabhaengig von der Tastenbelegung), echte Eingaben bleiben
 * aktiv. Im Match (Zustand 0x4E) passiert nichts: der Host hat dort keine Spielrolle (BERICHT_M2 „W520“ §Stufe 2); die
 * Mission laeuft fuer die uebrigen weiter, der Neuaufbau folgt nach dem Match.
 * Zusaetzlich: Hinweis „<Name> left – <Name> is now the host“ (de/en) und host_gone an den Dienst, sobald das Spiel den
 * Host verloren hat (beschleunigt die Wahl bei Absturz/Spielende ohne Abmeldung). Keine Eingaben im Log.
 * W523 HOSTMIG-SCOPE (0.6.3, Nutzerentscheid 26.11.): Neuaufbau ueber die Menues und Auto-Host nur noch mit dem
 * internen Schalter loc_hostmig_rebuild=1 (TEST, Grundlage fuer 0.7.0 HOSTMIG-MEM). Standard: Wechsel im Match ->
 * Mission laeuft weiter, nach der Mission Hinweis auf den neuen Host; Wechsel in der Lobby -> Hinweis, das Spiel zeigt
 * seine Meldung (0x31), Match von Hand neu (Lobby, Raumcode und Verbindungen bleiben bei steelnet). */
#include "loc_hostmig.h"
#include "loc_hostmig_prog.h" /* Ablaufe + Zerleger (rein, auch im Selbsttest) */
#include "loc_net.h"
#include "hcfg.h"
#include "hlog.h"
#include "sb_lang.h"
#include "notify.h" /* W787 NOTIFY (Host-Wechsel-Meldungen) */
#include "loc_sync.h" /* TEST: Fortsetzung der Testfolge */
#include "loc_rulenet.h" /* W689: Bot-Liste geht an den neuen Host */
#include "loc_campbots.h" /* W836 K32 */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define HM_MAX 48
/* HM_LS_EXPELLED 0x31 / HM_LS_CANCELED 0x51 (Meldungen, warten auf A) und hm_ls_ingame: loc_hostmig_prog.h (W777) */
#define HM_LS_INGAME 0x4E /* nur noch fuer den Menue-Neuaufbau (TEST loc_hostmig_rebuild, unveraendert) */

static hm_step s_st[HM_MAX];
static int s_n, s_cur, s_hit, s_jumps, s_run;
static unsigned s_hitf, s_since, s_t0;
static volatile LONG s_bits;
static unsigned s_rel_at; /* Bild, ab dem die Tasten wieder los sind */
static int s_pend;        /* 1 = Ereignis erhalten, Neuaufbau wartet auf Zustand 0x31 */
static unsigned s_pend_at;
static int s_pend_new;    /* dieser Client ist der neue Host */
static int s_prev_ls = -1;
static unsigned s_ho_since; /* Auto-Host: Bild, seit dem alle Mitglieder im Match des Hosts stehen */
static int s_ho_sent;
static int s_hint_pend;     /* W523: HM_ACT_HINT_AFTER/_31 - Hinweis „von Hand weiter“ nach der Mission bzw. zur Meldung 0x31 */
static unsigned s_hint_at;
static int s_hint_new;
static int s_hint_live;     /* W655: Hinweis fuer eine Xbox-Live-Lobby (kein Raumcode, Quick Match/OptiMatch) */
static char s_hint_host[24];
static int s_watch;         /* W523: Lobby-Zustaende nach einem Wechsel protokollieren (Diagnose, keine Eingaben) */
static int s_mem_on;         /* W540: Wechsel im Spielspeicher beauftragt */
static unsigned s_mem_at;
static int s_gone_skip;     /* W523: naechstes 0x31 folgt aus dem gemeldeten Wechsel - kein host_gone gegen den neuen Host */

/* ====================================================================== W540 HOSTMIG-MEM
 * Wechsel im Spielspeicher (loc_hostmig_prog.h „W540“, BERICHT_M2 „W540“). Der Spiel-Thread ruft je Lobby-Bild den
 * Hook hmm_hk_dispatch statt FUN_00057710 auf; loc_hostmig_frame (je Bild, Ereignis des Transports) legt nur den
 * Auftrag ab. Spieladressen (LoC-XBE, w245_decall.txt): */
#define HMM_VA_LOOP 0x57DA0u     /* FUN_00057DA0 Lobby-Schleife (enthaelt den einzigen Aufruf des Verteilers) */
#define HMM_VA_LOOP_LEN 310u
#define HMM_VA_DISPATCH 0x57710u /* FUN_00057710(Menue-Ergebnis): Verteiler nach G+0x15 */
#define HMM_VA_REMOVE 0x511E0u   /* FUN_000511E0(Grund, Platz): Platz entfernen (7 = Stillegrenze, FUN_000520B0) */
#define HMM_VA_SEARCH 0x53DD0u   /* FUN_00053DD0: Suche (Typ 1, neue Nonce G+0x55DC) senden */
#define HMM_VA_RESTART 0x5CCD0u  /* FUN_0005CCD0: Lobby-Zustand 1 (Netz neu, danach MatchMaking) */
#define HMM_VA_RULEDEF 0x0F3C80u  /* FUN_000F3C80(Modus): Standardwerte des Regel-Menues je Modus (Spielzeit, Punkte, ...) */
static const unsigned hmm_hx_va[HMM_HX_N] = {0x307280u, 0x3067D4u, 0x3071C8u, 0x73AD00u, 0x73ACDCu}; /* Regel-Menue */
#define HMM_VA_PROFILE 0x72702Cu  /* *: eigener Spielerdatensatz, +0x24 Seite beim Beitritt */
#define HMM_VA_CONN 0x3116ACu     /* *: Verbindungstabelle, 16 B je Platz, Bit 0 = verbunden */
typedef int(__cdecl *hmm_disp_fn)(int);
typedef void(__cdecl *hmm_rm_fn)(int, unsigned);
typedef int(__cdecl *hmm_v_fn)(void);
typedef void(__cdecl *hmm_i_fn)(int);

static CRITICAL_SECTION s_hmm_cs;
static int s_hmm_ok;            /* Hook installiert */
static struct {                 /* Auftrag aus loc_hostmig_frame (unter s_hmm_cs) */
    int have, role, post;
    unsigned seq0;
    unsigned at_ms;
} s_hmm_req;
static int s_hmm_cancel;        /* loc_hostmig_frame: Auftrag verfallen (unter s_hmm_cs) */
static volatile LONG s_hmm_res; /* Ergebnis fuer loc_hostmig_frame: 1 fertig (Mitspieler), 2 fertig (neuer Host), 3 gescheitert */
/* Zustand des Treibers (nur Spiel-Thread) */
static int h_role, h_post, h_ls = -1, h_in, h_active, h_dropped, h_joined, h_retries, h_flips, h_side = -1;
static int h_rules_done, h_rules_wait, h_accept;
static unsigned h_seq0, h_frames;
static unsigned char h_local_s[8];
static long h_local_hx[HMM_HX_N];
static int h_local_hx_ok;
static int h_local_ok;
static int h_side_last = -1; /* Seite in der laufenden Session (Spielerdatensatz +0x24, 0x2E) */

static int hm_lstate(void)
{
    int v = -1;
    __try {
        const unsigned char *g = *(const unsigned char *const *)(uintptr_t)0x361708u;
        if (g) v = g[0x15];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        v = -1;
    }
    return v;
}

/* W777: Host der Session (Platz 0) im Spiel nicht mehr verbunden, dieser Client ist selbst nicht Host (G+0x18).
 * 1 = verloren, 0 = verbunden bzw. selbst Host, -1 = unbekannt. */
static int hm_session_host_lost(void)
{
    int r = -1;
    __try {
        const unsigned char *g = *(const unsigned char *const *)(uintptr_t)0x361708u;
        const unsigned char *conn = *(const unsigned char *const *)(uintptr_t)HMM_VA_CONN;
        if (g && conn) r = g[0x18] != 1 && !(conn[0] & 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        r = -1;
    }
    return r;
}

static int hm_menu0(unsigned *w)
{
    int ok = 0;
    __try {
        const unsigned *m = *(const unsigned *const *)(uintptr_t)0x6DC678u; /* LOC_BOOT §30.1 */
        *w = m ? m[0] : 0xFFFFFFFFu;
        ok = m != NULL;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return ok;
}

/* Vorlage mit bis zu zwei %s (Namen) fuellen. */
static void hm_fill(const wchar_t *tpl, const char *a, const char *b, wchar_t *out, int cap)
{
    const char *nm[2] = {a, b};
    int k = 0, o = 0, i;
    for (i = 0; tpl[i] && o < cap - 1; i++) {
        if (tpl[i] == L'%' && tpl[i + 1] == L's' && k < 2) {
            const char *s = nm[k++] ? nm[k - 1] : "";
            while (*s && o < cap - 1) out[o++] = (wchar_t)(unsigned char)*s++;
            i++;
            continue;
        }
        out[o++] = tpl[i];
    }
    out[o] = 0;
}

static void hm_toast(const char *kt, const char *kd, const char *a, const char *b, unsigned ms)
{
    wchar_t t1[160], t2[240], f1[200];
    sb_lang_w(kt, t1, 160);
    sb_lang_w(kd, t2, 240);
    hm_fill(t1, a, b, f1, 200);
    /* W787 NOTIFY: ein Schluessel fuer den Ablauf (neuer Host -> gelungen/gescheitert ersetzen sich), Prioritaet aus dem
     * Ergebnis (gescheitert = Problem, gelungen = gute Nachricht, laufend = Warnung) */
    notify_post(strstr(kt, "_fail") ? NF_PROBLEM : strstr(kt, "_ok") ? NF_INFO : NF_WARN, "net.hostmig", f1, t2, ms,
                strstr(kt, "_ok") ? NF_F_GOOD : 0u);
}

/* host: 1 = neuer Host, 0 = Mitspieler, 3 = abgebender Host (Auto-Host) */
static void hm_start(int host, unsigned f)
{
    const char *p = host == 3 ? HM_PROG_LEAVE : host ? HM_PROG_HOST : HM_PROG_JOIN;
    if (host == 1 && g_cfg.loc_hostmig_prog_host[0]) p = g_cfg.loc_hostmig_prog_host; /* TEST: anderer Ablauf */
    if (!host && g_cfg.loc_hostmig_prog_join[0]) p = g_cfg.loc_hostmig_prog_join;
    s_n = hm_parse(p, s_st, HM_MAX);
    if (s_n <= 0) {
        HLOG_W("LOCHOSTMIG: Ablauf ungueltig - kein Neuaufbau");
        s_n = 0;
        return;
    }
    s_cur = s_hit = s_jumps = 0;
    s_since = s_hitf = s_t0 = f;
    s_run = host == 3 ? 3 : host ? 1 : 2;
    loc_net_test_rearm(); /* rx:/tx: ab jetzt (alte Suche zaehlt nicht) */
    HLOG_I("LOCHOSTMIG: Neuaufbau der Spiel-Session gestartet (%s, %d Schritte, Bild %u)",
           host == 3 ? "Auto-Host: eigenes Match verlassen, beim neuen Host beitreten" :
           host ? "neuer Host: Match erstellen" : "Mitspieler: neuen Host suchen und beitreten", s_n, f);
}

static void hm_end(int ok, unsigned f, const char *why)
{
    int role = s_run;
    HLOG_I("LOCHOSTMIG: Neuaufbau %s nach %u Bildern (%s)", ok ? "fertig" : "gescheitert", f - s_t0, why);
    s_run = 0;
    s_n = 0;
    InterlockedExchange(&s_bits, 0);
    if (!ok) hm_toast("loc.hostmig_fail_t", "loc.hostmig_fail_d", NULL, NULL, 12000u);
    else hm_toast("loc.hostmig_ok_t", "loc.hostmig_ok_d", NULL, NULL, 6000u);
    if (ok && g_cfg.loc_hostmig_test) { /* TEST: Testfolge fortsetzen (naechstes Match bis zum Debriefing) */
        const char *c = role == 1 ? g_cfg.loc_hostmig_cont_host : g_cfg.loc_hostmig_cont_join;
        if (c[0]) loc_sync_steps_replace(c);
    }
}

static void hm_step_run(unsigned f, int ls)
{
    if (s_rel_at && f >= s_rel_at) {
        InterlockedExchange(&s_bits, 0);
        s_rel_at = 0;
    }
    while (s_run && s_cur < s_n) {
        hm_step *st = &s_st[s_cur];
        int hit = 0;
        if (!s_hit && (st->kind == HM_K_J || (st->to > 0 && st->to_j > 0 && f - s_since >= (unsigned)st->to))) {
            int to = st->kind == HM_K_J ? st->arg : st->to_j;
            if (to == 99 || to < 1 || to > s_n || ++s_jumps > 40) {
                hm_end(0, f, to == 99 ? "Zeitgrenze" : "zu viele Wiederholungen");
                return;
            }
            s_cur = to - 1;
            s_since = s_hitf = f;
            return;
        }
        if (!s_hit) {
            long acc = 0, con = 0;
            switch (st->kind) {
            case HM_K_F: hit = 1; break;
            case HM_K_LS: hit = ls == st->arg; break;
            case HM_K_LSN: hit = ls >= 0 && ls != st->arg; break;
            case HM_K_RX: hit = loc_net_test_state(&acc, &con, 0, (unsigned)st->arg) == 2; break;
            case HM_K_TX: hit = loc_net_test_state(&acc, &con, 1, (unsigned)st->arg) == 2; break;
            case HM_K_MN0: {
                unsigned w = 0;
                hit = hm_menu0(&w) && w == (unsigned)st->arg;
                break;
            }
            }
            if (!hit) return;
            s_hit = 1;
            s_hitf = f;
        }
        if (f < s_hitf + (unsigned)st->delay) return;
        if (st->btn == HM_B_SHOT) {
            extern unsigned g_shot_census;
            if (g_cfg.loc_hostmig_test) g_shot_census = 1;
        } else if (st->btn) {
            InterlockedExchange(&s_bits, (LONG)st->btn);
            s_rel_at = f + (unsigned)st->len;
        }
        if (g_cfg.loc_net_diag) HLOG_I("LOCHOSTMIG: Schritt %d/%d bei Bild %u (Zustand 0x%02X)", s_cur + 1, s_n, f, ls & 0xFF);
        s_cur++;
        s_hit = 0;
        s_hitf = s_since = f;
    }
    if (s_run && s_cur >= s_n) hm_end(1, f, s_run == 1 ? "Match angeboten" : "beim neuen Host in der Lobby");
}

/* ---------------------------------------------------------------------- W540 Treiber (Spiel-Thread) */
static unsigned h_logn;
static void hmm_log(const char *why, int ls, int param)
{
    if (h_logn >= 96) return;
    h_logn++;
    if (param >= 0)
        HLOG_I("LOCHOSTMIG: Speicher-Wechsel - %s (Zustand 0x%02X, Menue-Ergebnis 0x%02X, Lobby-Bild %u)", why, ls & 0xFF,
               param, h_frames);
    else
        HLOG_I("LOCHOSTMIG: Speicher-Wechsel - %s (Zustand 0x%02X, Lobby-Bild %u)", why, ls & 0xFF, h_frames);
}

/* Regeln fuer den neuen Host: aus dem Lobby-Zustand von steelnet (rules des ersten Hosts), sonst aus dem eigenen
 * Spielspeicher (Eintrag des Hosts in der Suchliste, mit dem dieser Client beigetreten war). */
static void hmm_write_rules(unsigned char *g)
{
    unsigned char s[8];
    long hx[HMM_HX_N];
    unsigned seq = 0;
    int r, hx_ok = 0, i;
    const char *src = "keine (Standardregeln)";
    r = loc_net_hostmig_rules(s, hx, &seq);
    if (r && hmm_rules_ok(s)) {
        src = seq != h_seq0 ? "steelnet" : "steelnet (vor dem Wechsel)";
        hx_ok = r == 3 && hmm_hx_ok(hx);
    } else if (h_local_ok) {
        memcpy(s, h_local_s, 8);
        memcpy(hx, h_local_hx, sizeof hx);
        hx_ok = h_local_hx_ok && hmm_hx_ok(hx);
        src = "eigener Spielspeicher";
    } else {
        HLOG_W("LOCHOSTMIG: Speicher-Wechsel - keine Regeln des ersten Hosts bekannt, Standardregeln");
        return;
    }
    memcpy(g + 0x5624, s, 8);
    /* wie das Regel-Menue: zuerst die Standardwerte des Modus (Strategiepunkte, Einsatzzeit, Spielzeit ...), dann - falls
     * bekannt - die Werte des ersten Hosts */
    ((hmm_i_fn)(uintptr_t)HMM_VA_RULEDEF)((int)s[4]);
    if (hx_ok)
        for (i = 0; i < HMM_HX_N; i++) *(volatile LONG *)(uintptr_t)hmm_hx_va[i] = (LONG)hx[i];
    for (i = 0; i < HMM_HX_N; i++) h_local_hx[i] = *(volatile const LONG *)(uintptr_t)hmm_hx_va[i];
    h_local_hx_ok = hmm_hx_ok(h_local_hx);
    if (h_side_last >= 0) { /* Seite wie zuvor: Host-Seite +9 (FUN_00052CA0, Seitentabelle *0x37A4E4 Platz 0), Seite +0x24
                             * (Platz 0 +0x70 = Datensatz +0x24, so lesen die Mitspieler sie), Lager +7 */
        unsigned char *prof = *(unsigned char *const *)(uintptr_t)HMM_VA_PROFILE;
        if (prof) {
            prof[9] = (unsigned char)h_side_last;
            prof[0x24] = (unsigned char)h_side_last;
            prof[7] = h_side_last ? s[1] : s[0];
        }
    }
    HLOG_I("LOCHOSTMIG: Speicher-Wechsel - Regeln des ersten Hosts uebernommen (Quelle %s): Lager %u/%u, Sitze %d/%d, "
           "Modus %u, Mission %u, Bestaetigung %u, Option %u; Regel-Menue %s: Spielzeit %ld s, %ld/%ld/%ld/%ld",
           src, s[0], s[1], (signed char)s[2], (signed char)s[3], s[4], s[5], s[6], s[7],
           hx_ok ? "vom ersten Host" : "Standard des Modus", h_local_hx[0] / 20, h_local_hx[1], h_local_hx[2], h_local_hx[3],
           h_local_hx[4]);
}

static int hmm_drive(int param)
{
    unsigned char *g = NULL;
    int ls = -1, out = param;
    h_frames++;
    EnterCriticalSection(&s_hmm_cs);
    if (s_hmm_cancel) {
        if (h_role == HMM_NEW || h_role == HMM_JOIN) {
            HLOG_I("LOCHOSTMIG: Speicher-Wechsel verfallen (nach dem Match nicht ins MatchMaking zurueckgekehrt)");
            InterlockedExchange(&s_hmm_res, 3);
        }
        h_role = 0;
        s_hmm_cancel = 0;
    }
    if (s_hmm_req.have) {
        s_hmm_req.have = 0;
        h_role = s_hmm_req.role;
        h_post = s_hmm_req.post;
        h_seq0 = s_hmm_req.seq0;
        h_ls = -1;
        h_in = h_active = h_dropped = h_joined = h_retries = h_flips = h_rules_done = h_accept = 0;
        h_side = h_side_last;
        h_logn = 0;
        h_rules_wait = 0;
    }
    LeaveCriticalSection(&s_hmm_cs);
    __try {
        g = *(unsigned char *const *)(uintptr_t)0x361708u;
        if (g) ls = g[0x15];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g = NULL;
    }
    if (!g) return param;
    __try {
        int host_flag = g[0x18] == 1;
        const unsigned char *conn = *(const unsigned char *const *)(uintptr_t)HMM_VA_CONN;
        int slot0 = conn ? (conn[0] & 1) : 0;
        if (!h_role) { /* Regeln der laufenden Session merken (Rueckfall, falls steelnet keine hat) */
            if (ls == 0x2E && !host_flag) {
                unsigned sel = g[0x55E5];
                const unsigned char *prof = *(const unsigned char *const *)(uintptr_t)HMM_VA_PROFILE;
                if (prof) h_side_last = prof[0x24] ? 1 : 0;
                if (sel < 49u && hmm_rules_ok(g + 0x55E8 + sel * 0x58u + 0x3C)) {
                    memcpy(h_local_s, g + 0x55E8 + sel * 0x58u + 0x3C, 8);
                    h_local_ok = 1;
                }
            } else if ((ls == 0x22 || ls == 0x23) && host_flag && hmm_rules_ok(g + 0x5624)) {
                int i;
                memcpy(h_local_s, g + 0x5624, 8);
                for (i = 0; i < HMM_HX_N; i++) h_local_hx[i] = *(volatile const LONG *)(uintptr_t)hmm_hx_va[i];
                h_local_hx_ok = hmm_hx_ok(h_local_hx);
                h_local_ok = 1;
            }
            return param;
        }
        if (ls != h_ls) {
            if (h_role == HMM_JOIN && ls == 0x26) h_retries++;
            if (ls == 0x24) h_joined = 1;
            if (h_role != HMM_ACCEPT && h_logn < 96) {
                h_logn++;
                HLOG_I("LOCHOSTMIG: Speicher-Wechsel - Lobby-Zustand 0x%02X (vorher 0x%02X, Lobby-Bild %u)", ls & 0xFF,
                       h_ls & 0xFF, h_frames);
            }
            h_ls = ls;
            h_in = 0;
        } else {
            h_in++;
        }
        if (h_role == HMM_ACCEPT && --h_accept <= 0) {
            h_role = 0;
            return param;
        }
        {
            hmm_in in;
            hmm_out o;
            unsigned ina[49];
            int n = (signed char)g[0x55E4], i;
            unsigned char rs[8];
            long hx[HMM_HX_N];
            unsigned seq = 0;
            int have_rules = loc_net_hostmig_rules(rs, hx, &seq) && hmm_rules_ok(rs);
            if (n < 0) n = 0;
            if (n > 49) n = 49;
            for (i = 0; i < n; i++) ina[i] = *(const unsigned *)(g + 0x55E8 + (unsigned)i * 0x58u + 0x18);
            memset(&in, 0, sizeof in);
            in.role = h_role;
            in.ls = ls;
            in.host_flag = host_flag;
            in.slot0 = slot0;
            in.dropped = h_dropped;
            in.in_state = h_in;
            in.active = h_active;
            in.post = h_post;
            in.rules_ok = (have_rules && (seq != h_seq0 || h_post)) || (ls == 0x02 && h_in >= HMM_RULES_WAIT);
            in.pick = (ls == 0x05 || ls == 0x06) ? hmm_pick(ina, n, loc_net_hostmig_host_vip()) : -1;
            in.joined = h_joined;
            in.retries = h_retries;
            in.flips = h_flips;
            in.confirm = g[0x562A] != 0;
            hmm_step(&in, &o);
            if (!(o.act & HMM_A_WAIT) && h_role != HMM_ACCEPT) h_active++;
            if (o.act & HMM_A_DROP) {
                ((hmm_rm_fn)(uintptr_t)HMM_VA_REMOVE)(7, 0u);
                h_dropped = 1;
            }
            if (o.act & HMM_A_RULES) hmm_write_rules(g);
            if (o.act & HMM_A_SEARCH_AGAIN) {
                ((hmm_v_fn)(uintptr_t)HMM_VA_SEARCH)();
                *(volatile int *)(g + 0x51B4) = 0;
            }
            if (o.act & HMM_A_SEARCH_END) *(volatile int *)(g + 0x51B4) = 0x5B;
            if (o.act & HMM_A_FLIP) {
                h_flips++;
                h_side = h_side == 1 ? 0 : 1;
            }
            if (o.act & HMM_A_PICK) {
                unsigned char *prof = *(unsigned char *const *)(uintptr_t)HMM_VA_PROFILE;
                const unsigned char *e = g + 0x55E8 + (unsigned)in.pick * 0x58u;
                int side = h_flips ? h_side : hmm_side(h_side, (signed char)e[0x54], (signed char)e[0x55]);
                g[0x55E5] = (unsigned char)in.pick;
                if (prof) prof[0x24] = (unsigned char)side;
                if (!h_flips) h_side = side;
                HLOG_I("LOCHOSTMIG: Speicher-Wechsel - Seite %c beim Beitritt (bisher %c, beim neuen Host %d/%d Spieler)",
                       side ? 'B' : 'A', h_side_last < 0 ? '?' : h_side_last ? 'B' : 'A', (signed char)e[0x54],
                       (signed char)e[0x55]);
            }
            if (o.act & HMM_A_RESTART) {
                ((hmm_v_fn)(uintptr_t)HMM_VA_RESTART)();
                h_retries++;
            }
            if (o.param >= 0) out = o.param;
            if ((o.act & ~HMM_A_WAIT) || o.param >= 0) hmm_log(o.why, ls, o.param);
            if (o.act & HMM_A_DONE) {
                HLOG_I("LOCHOSTMIG: Speicher-Wechsel fertig nach %d Lobby-Bildern (%s, Suche neu gestartet %d mal)", h_active,
                       o.why, h_retries);
                if (h_role == HMM_NEW) {
                    if (h_local_hx_ok) { /* Werte des Regel-Menues nach dem Anlegen erneut (falls die Oberflaeche sie aenderte) */
                        int i;
                        for (i = 0; i < HMM_HX_N; i++) *(volatile LONG *)(uintptr_t)hmm_hx_va[i] = (LONG)h_local_hx[i];
                    }
                    h_role = HMM_ACCEPT;
                    h_accept = HMM_ACCEPT_T;
                    InterlockedExchange(&s_hmm_res, 2);
                } else {
                    h_role = 0;
                    InterlockedExchange(&s_hmm_res, 1);
                }
            } else if (o.act & HMM_A_FAIL) {
                HLOG_W("LOCHOSTMIG: Speicher-Wechsel gescheitert (%s, Zustand 0x%02X, nach %d Lobby-Bildern) - von Hand weiter",
                       o.why, ls & 0xFF, h_active);
                h_role = 0;
                InterlockedExchange(&s_hmm_res, 3);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        HLOG_E("LOCHOSTMIG: Speicher-Wechsel - Ausnahme beim Spielzugriff (Zustand 0x%02X) - abgebrochen", ls & 0xFF);
        h_role = 0;
        InterlockedExchange(&s_hmm_res, 3);
        out = param;
    }
    return out;
}

static int __cdecl hmm_hk_dispatch(int param)
{
    return ((hmm_disp_fn)(uintptr_t)HMM_VA_DISPATCH)(hmm_drive(param));
}

void loc_hostmig_install(void)
{
    const unsigned char *p = (const unsigned char *)(uintptr_t)HMM_VA_LOOP;
    unsigned i, site = 0, hits = 0;
    if (!g_cfg.loc_lobby[0] || !g_cfg.loc_host_migration || !g_cfg.loc_hostmig_mem || g_cfg.loc_hostmig_rebuild) return;
    __try {
        for (i = 0; i + 5 <= HMM_VA_LOOP_LEN; i++) {
            int rel;
            if (p[i] != 0xE8) continue;
            memcpy(&rel, p + i + 1, 4);
            if (HMM_VA_LOOP + i + 5u + (unsigned)rel == HMM_VA_DISPATCH) {
                site = HMM_VA_LOOP + i;
                hits++;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        hits = 0;
    }
    if (hits != 1) {
        HLOG_W("LOCBYTES LOCHOSTMIG: Aufruf des Lobby-Verteilers nicht eindeutig (%u Treffer) - Wechsel im Spielspeicher aus", hits);
        return;
    }
    InitializeCriticalSection(&s_hmm_cs);
    {
        unsigned char *q = (unsigned char *)(uintptr_t)site;
        int rel = (int)((unsigned)(uintptr_t)hmm_hk_dispatch - (site + 5u));
        DWORD old;
        VirtualProtect(q, 5, PAGE_EXECUTE_READWRITE, &old);
        memcpy(q + 1, &rel, 4);
        VirtualProtect(q, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), q, 5);
    }
    s_hmm_ok = 1;
    HLOG_I("LOCHOSTMIG: Wechsel im Spielspeicher bereit (Lobby-Verteiler @0x%X)", site);
}

void loc_hostmig_frame(unsigned f)
{
    loc_hostmig_ev ev;
    int ls;
    if (!loc_net_online()) return;
    ls = hm_lstate();
    if (ls != s_prev_ls) {
        /* Dienst entscheidet; zaehlt nur, wenn auch er den Host verlor. Nicht nach einem schon gemeldeten Wechsel (dann
         * ist der Host des Transports bereits der neue). */
        /* W777: auch die Meldung 0x51 (Session in VT-Auswahl/Briefing abgebrochen), wenn das Spiel dabei den Host der
         * Session verlor - sonst kam der Wechsel erst nach der Haltefrist des Dienstes (~120 s) */
        int lost = ls == HM_LS_CANCELED ? hm_session_host_lost() : 0;
        if (ls == HM_LS_CANCELED)
            HLOG_I("LOCHOSTMIG: Spiel hat die Session abgebrochen (Lobby-Zustand 0x51, vorher 0x%02X) - Host der Session %s",
                   s_prev_ls & 0xFF, lost == 1 ? "verloren" : lost == 0 ? "verbunden bzw. selbst Host" : "unbekannt");
        if ((ls == HM_LS_EXPELLED || lost == 1) && !s_pend && !s_run && !s_gone_skip) loc_net_host_gone();
        /* W523: 0x31 als Folge eines schon gemeldeten Wechsels zaehlt nicht gegen den neuen Host (einmal); eine neue
         * Session (Host bietet an / beigetreten) beendet die Ausnahme */
        if (hm_ls_lost_msg(ls) || ls == 0x22 || ls == 0x23 || ls == 0x2E) s_gone_skip = 0;
        if (s_watch > 0) {
            s_watch--;
            HLOG_I("LOCHOSTMIG: Lobby-Zustand 0x%02X nach dem Host-Wechsel (Bild %u)", ls & 0xFF, f);
        }
        s_prev_ls = ls;
    }
    /* W523 HOSTMIG-SCOPE (0.6.3): ohne loc_hostmig_rebuild kein Neuaufbau ueber die Menues. Wechsel im Match: die Mission
     * laeuft weiter; verlaesst das Spiel danach die Mission, nennt ein Hinweis den neuen Host (Match von Hand erstellen bzw.
     * suchen, wie zwischen zwei Runden ueblich; Lobby, Raumcode und Verbindungen bleiben bei steelnet). */
    if (s_hmm_ok) { /* W540: Ergebnis des Wechsels im Spielspeicher, Verfall nach dem Match (10 min) */
        LONG r = InterlockedExchange(&s_hmm_res, 0);
        if (r == 1) hm_toast("loc.hostmig_ok_t", "loc.hostmig_ok_d", NULL, NULL, 6000u);
        else if (r == 2) hm_toast("loc.hostmig_ok_t", "loc.hostmig_mem_ok_new_d", NULL, NULL, 6000u);
        else if (r == 3) hm_toast("loc.hostmig_fail_t", "loc.hostmig_fail_d", NULL, NULL, 12000u);
        if (r) s_mem_on = 0;
        if ((r == 1 || r == 2) && g_cfg.loc_hostmig_test) { /* TEST: Bild + Testfolge fortsetzen (naechstes Match) */
            extern unsigned g_shot_census;
            const char *c = r == 2 ? g_cfg.loc_hostmig_cont_host : g_cfg.loc_hostmig_cont_join;
            g_shot_census = 1;
            if (c[0]) loc_sync_steps_replace(c);
        }
        if (s_mem_on && f - s_mem_at > 60u * 60u * 10u) {
            EnterCriticalSection(&s_hmm_cs);
            s_hmm_cancel = 1;
            s_hmm_req.have = 0;
            LeaveCriticalSection(&s_hmm_cs);
            s_mem_on = 0;
        }
    }
    if (s_hint_pend == HM_ACT_HINT_31 && f - s_hint_at > 60u * 60u) s_hint_pend = 0; /* kein 0x31 binnen 60 s */
    if ((s_hint_pend == HM_ACT_HINT_AFTER && ls >= 0 && !hm_ls_ingame(ls)) || (s_hint_pend == HM_ACT_HINT_31 && hm_ls_lost_msg(ls))) {
        hm_toast("loc.hostmig_now_t", s_hint_live ? (s_hint_new ? "loc.hostmig_live_new_d" : "loc.hostmig_live_d")
                                                  : (s_hint_new ? "loc.hostmig_hand_new_d" : "loc.hostmig_hand_d"),
                 s_hint_host, NULL, 15000u);
        HLOG_I("LOCHOSTMIG: %s (Lobby-Zustand 0x%02X) - Hinweis: Match von Hand %s (kein Neuaufbau, Bild %u)",
               s_hint_pend == HM_ACT_HINT_31 ? "Meldung des Spiels" : "Mission verlassen", ls & 0xFF,
               s_hint_new ? "erstellen" : "suchen", f);
        s_hint_pend = 0;
    }
    if (loc_net_hostmig_poll(&ev)) {
        const char *kt = ev.reason == 3 ? "loc.hostmig_auto_t" : ev.reason == 2 ? "loc.hostmig_lost_t" : "loc.hostmig_left_t";
        int rb = g_cfg.loc_hostmig_rebuild;
        const char *kd = "";
        int act = ev.live ? hm_decide_live(ls, ev.me_new, ev.me_old, &kd) /* W655: Xbox Live, nie System-Link-Wege */
                  : s_hmm_ok ? hm_decide_mem(rb, g_cfg.loc_hostmig_mem, ls, ev.me_new, ev.me_old, ev.reason, s_run, &kd) /* W540 */
                             : hm_decide(rb, ls, ev.me_new, ev.me_old, ev.reason, s_run, &kd); /* W523 (loc_hostmig_prog.h) */
        if (ev.reason == 3) hm_toast(kt, kd, ev.host, NULL, 9000u);
        else hm_toast(kt, kd, ev.old, ev.host, (rb && !ev.live) || hm_ls_ingame(ls) ? 9000u : 15000u);
        HLOG_I("LOCHOSTMIG: Host-Wechsel erhalten (%s, %s, Lobby-Zustand 0x%02X)%s%s",
               ev.reason == 3 ? "Auto-Host" : ev.reason == 2 ? "Host verloren" : "Host gegangen",
               ev.me_new ? "neuer Host" : ev.me_old ? "bisheriger Host" : "Mitspieler", ls & 0xFF, ev.live ? " - Xbox Live" : "",
               act == HM_ACT_MEM ? (hm_ls_ingame(ls) ? " - Mission laeuft weiter, danach Wechsel im Spielspeicher"
                                                       : " - Wechsel im Spielspeicher")
               : rb && !ev.live ? "" : hm_ls_ingame(ls) ? " - Mission laeuft weiter, kein Neuaufbau" : " - kein Neuaufbau (von Hand weiter)");
        loc_rule_bots_hostmig(ev.me_new, ev.live); /* W689: System Link - Lobby behaelt ihre Bots; W864: Live Free Play auch */
        loc_campbots_host_changed(); /* W836 K32: Bot-Plan/-Ergebnis des Start-Hosts verwerfen (ungepaart, K17) */
        s_ho_sent = 0;
        s_watch = 24;
        s_hint_pend = 0;
        s_gone_skip = !hm_ls_lost_msg(ls);
        if (act == HM_ACT_HINT_AFTER || act == HM_ACT_HINT_31) { /* W523: Hinweis nach der Mission bzw. zur Meldung 0x31 */
            s_hint_pend = act;
            s_hint_at = f;
            s_hint_new = ev.me_new;
            s_hint_live = ev.live;
            strcpy_s(s_hint_host, sizeof s_hint_host, ev.host);
        } else if (act == HM_ACT_MEM) { /* W540: Auftrag an den Treiber im Lobby-Verteiler (Spiel-Thread) */
            EnterCriticalSection(&s_hmm_cs);
            s_hmm_req.have = 1;
            s_hmm_req.role = ev.me_new ? HMM_NEW : HMM_JOIN;
            s_hmm_req.post = hm_ls_post(ls);
            s_hmm_req.seq0 = ev.rules_seq;
            s_hmm_req.at_ms = GetTickCount();
            s_hmm_cancel = 0;
            LeaveCriticalSection(&s_hmm_cs);
            InterlockedExchange(&s_hmm_res, 0);
            s_mem_on = 1;
            s_mem_at = f;
        } else if (act == HM_ACT_LEAVE) {
            hm_start(3, f); /* Auto-Host: eigenes Match verlassen, die anderen folgen ueber 0x31 */
        } else if (act == HM_ACT_PEND) {
            s_pend = 1;
            s_pend_at = f;
            s_pend_new = ev.me_new;
        }
    }
    if (s_pend && !s_run) {
        if (ls == HM_LS_EXPELLED) {
            s_pend = 0;
            hm_start(s_pend_new, f);
        } else if (ls >= HM_LS_INGAME) {
            s_pend_at = f; /* im Match bzw. danach (0x4F/0x50 Ergebnis, Garage): Neuaufbau, sobald die Lobby fehlt */
        } else if (f - s_pend_at > 60u * 60u) {
            s_pend = 0; /* 60 s ohne Host-Verlust im Spiel: Session lief weiter (z. B. Host war im Spiel schon weg) */
            HLOG_I("LOCHOSTMIG: kein Host-Verlust im Spiel binnen 60 s - kein Neuaufbau noetig");
        }
    }
    /* W520 Auto-Host: als Host einer Auto-Host-Lobby, Match angeboten (0x22/0x23) und alle Mitglieder der steelnet-Lobby
     * stehen im Match (Spieler je Seite G+0xA4/A5) seit 5 s -> Uebergabe anfragen (der Dienst waehlt und erlaubt das nur
     * einmal je Lobby; bleibt der Host der stabilste, aendert sich nichts). */
    if (g_cfg.loc_hostmig_rebuild && /* W523: Auto-Host nur TEST/0.7.0 */
        !s_run && !s_pend && !s_ho_sent && (ls == 0x22 || ls == 0x23) && (f & 15u) == 0) { /* Lobby-Einstellung zaehlt */
        int mig = 0, autoh = 0, sme = 0, amh = 0, nmem = 0, pl = 0;
        if (loc_net_hostmig_info(&mig, &autoh, &sme, &amh) && autoh && amh) {
            nmem = loc_net_hostmig_members();
            __try {
                const unsigned char *g = *(const unsigned char *const *)(uintptr_t)0x361708u;
                if (g) pl = (int)(signed char)g[0xA4] + (int)(signed char)g[0xA5];
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                pl = 0;
            }
        }
        if (nmem >= 2 && pl >= nmem) {
            if (!s_ho_since) s_ho_since = f;
            else if (f - s_ho_since >= 300u) {
                s_ho_sent = 1;
                loc_net_handover();
                HLOG_I("LOCHOSTMIG: Auto-Host - alle %d Spieler im Match, Uebergabe angefragt (Bild %u)", nmem, f);
            }
        } else {
            s_ho_since = 0;
        }
    }
    if (s_run) hm_step_run(f, ls);
}

unsigned loc_hostmig_pad_bits(void)
{
    return (unsigned)InterlockedCompareExchange(&s_bits, 0, 0);
}
