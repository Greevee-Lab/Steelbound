/* loc_netwarn.c - W726 NET-INDICATOR: Netz-Hinweis im Spiel (Beschreibung in loc_netwarn.h, Regeln in
 * loc_netwarn_rule.h). W787 NOTIFY: Anzeige ueber das gemeinsame Benachrichtigungssystem (notify.h) - je Meldung ein
 * Banner mit Schluessel "net.<art>.<wer>.<platz>" (Verbindung weg/zurueck teilen sich "net.conn.*": "ist zurueck"
 * ersetzt "weg - warte" an Ort und Stelle). Keine Eingriffe ins Spiel, keine Eingaben. */
#include "render_int.h"
#include "overlay_style.h"
#include "sb_lang.h"
#include "loc_net.h"
#include "loc_netpanel.h"
#include "loc_netwarn.h"
#include "loc_netwarn_rule.h"
#include "notify.h"
#include "loc_slowpc.h" /* W859 SLOW-PC */
#include "hlog.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef uint32_t u32;

#define NW_COLS 96
#define NW_SAMPLE_MS 250u /* Abtastung 4x/s */

/* Zeilen einer Abtastung (Text, Prioritaet, Schluessel) */
typedef struct nw_snap {
    int n;
    wchar_t row[LNW_LINES][NW_COLS];
    int prio[LNW_LINES];
    unsigned flags[LNW_LINES];
    char key[LNW_LINES][32];
    float a[LNW_LINES]; /* Deckung laut Regeln (sinkt = Regel blendet aus -> Aufloesung) */
} nw_snap;

static void nw_lw(const char *key, wchar_t *o, int cap)
{
    if (sb_lang_w(key, o, cap) != 0) o[0] = 0;
}

/* Pilotname der Zeile (Form wie Infopanel), leer = unbekannt */
static void nw_pilot(const lnw_msg *m, const lnw_in *in, char names[][24], wchar_t *o, int cap)
{
    int i;
    o[0] = 0;
    for (i = 0; i < in->npeer; i++)
        if (in->p[i].id == m->id && names[i][0]) loc_netpanel_name(names[i], o, cap);
}

/* Zeile bauen. Drei Formen je Art: "<Pilot>: ...", eigene Verbindung ("Your connection: ..."/eigener Satz) und neutral
 * ohne Namen (nicht zuordenbar oder kein Name bekannt - nie geraten). */
static void nw_line(nw_snap *s, const lnw_msg *m, const lnw_in *in, char names[][24])
{
    static const struct { const char *peer, *self, *anon; int sub_self; } kKey[LNW_K_N] = {
        { NULL, NULL, NULL, 0 },
        { "ovl.nw_ping", "ovl.nw_ping", "ovl.nw_a_ping", 1 },     /* Ping: "Your connection: high ping (..)" */
        { "ovl.nw_unst", "ovl.nw_unst_you", "ovl.nw_a_unst", 0 },
        { "ovl.nw_loss", "ovl.nw_loss", "ovl.nw_a_loss", 1 },
        { "ovl.nw_slow", "ovl.nw_slow", "ovl.nw_a_slow", 1 },
        { "ovl.nw_lost", "ovl.nw_lost_you", "ovl.nw_a_lost", 0 },
        { "ovl.nw_back", "ovl.nw_back_you", "ovl.nw_a_back", 0 },
    };
    wchar_t fmt[NW_COLS], subj[48];
    int i = s->n, form;
    if (i >= LNW_LINES || m->kind <= LNW_K_NONE || m->kind >= LNW_K_N) return;
    subj[0] = 0;
    if (m->who == LNW_WHO_PEER) nw_pilot(m, in, names, subj, 48);
    form = m->who == LNW_WHO_SELF ? 1 : subj[0] ? 0 : 2; /* 0 Pilot, 1 eigene Verbindung, 2 neutral */
    switch (m->kind) { /* Prioritaet: weg/bremst = Problem, Strecke = Warnung, zurueck = gute Nachricht */
    case LNW_K_PING: case LNW_K_UNSTABLE: case LNW_K_LOSS: s->prio[i] = NF_WARN; s->flags[i] = 0; break;
    case LNW_K_SLOW: s->prio[i] = NF_PROBLEM; s->flags[i] = 0; break;
    case LNW_K_LOST: s->prio[i] = NF_PROBLEM; s->flags[i] = NF_F_STICKY | NF_F_ESSENTIAL; break;
    default: s->prio[i] = NF_INFO; s->flags[i] = NF_F_GOOD | NF_F_ESSENTIAL; break; /* LNW_K_BACK */
    }
    { /* Schluessel ohne Namen: Art (weg/zurueck gemeinsam), wer, Platz in der Mitspielerliste */
        int j, slot = -1;
        for (j = 0; j < in->npeer; j++)
            if (in->p[j].id == m->id) slot = j;
        _snprintf_s(s->key[i], sizeof s->key[i], _TRUNCATE, "net.%s.%d.%d",
                    m->kind == LNW_K_LOST || m->kind == LNW_K_BACK ? "conn" : m->kind == LNW_K_PING ? "ping"
                    : m->kind == LNW_K_UNSTABLE ? "unst" : m->kind == LNW_K_LOSS ? "loss" : "slow", m->who, slot);
    }
    nw_lw(form == 0 ? kKey[m->kind].peer : form == 1 ? kKey[m->kind].self : kKey[m->kind].anon, fmt, NW_COLS);
    if (form == 1 && kKey[m->kind].sub_self) nw_lw("ovl.nw_you", subj, 48);
    if (form == 0 || (form == 1 && kKey[m->kind].sub_self))
        _snwprintf_s(s->row[i], NW_COLS, _TRUNCATE, fmt, subj, m->value);
    else
        _snwprintf_s(s->row[i], NW_COLS, _TRUNCATE, fmt, m->value); /* eigener Satz bzw. neutral: nur der Wert */
    s->a[i] = m->alpha;
    s->n++;
}

/* TEST (loc_net_warn_test >= 2): feste Probezeilen ohne Netz - Lage in Lobby und Match pruefen */
static void nw_test_lines(nw_snap *s, lnw_in *in, char names[][24])
{
    static const lnw_msg km[3] = {
        { LNW_K_LOST, LNW_WHO_PEER, 0x0A00007Fu, 42, 0, 1.0f, 9999 },
        { LNW_K_SLOW, LNW_WHO_PEER, 0x0B00007Fu, 0, 0, 1.0f, 9999 },
        { LNW_K_UNSTABLE, LNW_WHO_SELF, 0, 0, 0, 1.0f, 9999 }, /* eigener Satz: "Your connection is unstable" */
    };
    int k;
    memset(in, 0, sizeof *in);
    in->npeer = 2;
    in->p[0].id = km[0].id;
    in->p[1].id = km[1].id;
    strcpy_s(names[0], 24, "Pilot-Alpha");
    strcpy_s(names[1], 24, "Guest-Bravo");
    for (k = 0; k < 3; k++) nw_line(s, &km[k], in, names);
}

void loc_netwarn_frame(unsigned f)
{
    static lnw_state st;
    static int have;
    static DWORD last;
    static int s_log[1 + 3 * LNW_LINES];
    lnw_in in;
    lnw_msg m[LNW_LINES];
    char names[LNW_MAXP][24];
    nw_snap n;
    DWORD now = GetTickCount();
    int k, cnt = 0, ok;
    (void)f;
    if (!g_sba_loc) return;
    if (have && now - last < NW_SAMPLE_MS) return;
    last = now;
    if (!have) {
        lnw_reset(&st);
        have = 1;
    }
    memset(&n, 0, sizeof n);
    memset(names, 0, sizeof names);
    if (g_cfg.loc_net_warn_test >= 2) {
        nw_test_lines(&n, &in, names);
    } else {
        ok = loc_net_warn_sample(&in, names, LNW_MAXP);
        if (!ok) {
            lnw_reset(&st); /* ohne eigenen Transport keine Zuordnung - nichts zeigen */
            loc_net_pilots_slow(NULL, 0, 0);
            loc_slowpc_sample(now, 0, 0, 0, 0); /* W859: kein Netzspiel */
        } else {
            in.now_ms = now;
            loc_slowpc_sample(now, in.npeer > 0, in.in_match, in.hold_active, in.stall_ms); /* W859 SLOW-PC (#259) */
            cnt = lnw_step(&st, &in, m, LNW_LINES);
            { /* W788: "bremst" fuer das F3-Panel aus derselben Regel (auch mit Schalter aus, wie die Erkennung) - ohne
               * Namen zuordenbar nur mit genau einem Mitspieler (dann ist es die einzige Verbindung) */
                uint32_t sid[LNW_MAXP];
                int ns = 0, self = 0;
                for (k = 0; k < cnt; k++) {
                    if (m[k].kind != LNW_K_SLOW) continue;
                    if (m[k].who == LNW_WHO_PEER && ns < LNW_MAXP) sid[ns++] = m[k].id;
                    else if (m[k].who == LNW_WHO_SELF) self = 1;
                    else if (in.npeer == 1 && ns < LNW_MAXP) sid[ns++] = in.p[0].id;
                }
                loc_net_pilots_slow(sid, ns, self);
            }
            { /* Stand alle 30 s (nur Zahlen): Werte fliessen, auch wenn nichts sichtbar ist (Gegenprobe/Schwellen) */
                static DWORD s_st_t;
                static unsigned s_slow0, s_self0;
                unsigned slow = 0;
                int rtt = -1, loss = -1, age = -1, up = 0;
                for (k = 0; k < in.npeer; k++) {
                    up += in.p[k].up != 0;
                    slow += in.p[k].slow_ms;
                    if (in.p[k].rtt_ms > rtt) rtt = in.p[k].rtt_ms;
                    if (in.p[k].loss_pm > loss) loss = in.p[k].loss_pm;
                    if (in.p[k].rx_age_ms > age) age = in.p[k].rx_age_ms;
                }
                if (in.npeer > 0 && (!s_st_t || now - s_st_t >= 30000u)) {
                    HLOG_I("LOCNETWARN: Stand Mitspieler %d (verbunden %d), RTT max %d ms, Verlust max %d.%d %%, letztes Paket "
                           "max vor %d ms, Wartezeit +%u ms (alle +%u ms), match=%d, gehalten %d/%d",
                           in.npeer, up, rtt, loss < 0 ? 0 : loss / 10, loss < 0 ? 0 : loss % 10, age, slow - s_slow0,
                           in.self_slow_ms - s_self0, in.in_match, in.hold_active, in.hold_tracked);
                    s_st_t = now | 1u;
                    s_slow0 = slow;
                    s_self0 = in.self_slow_ms;
                }
            }
            for (k = 0; k < cnt; k++) {
                if (!g_cfg.loc_net_warn && m[k].kind != LNW_K_LOST && m[k].kind != LNW_K_BACK)
                    continue; /* Schalter aus: nur noch "Verbindung weg - warte" (W519) */
                nw_line(&n, &m[k], &in, names);
            }
        }
    }
    { /* Log nur bei Aenderung der Arten/Gegenstaende (Restzeit zaehlt nicht), keine Namen */
        int cur[1 + 3 * LNW_LINES];
        memset(cur, 0, sizeof cur);
        cur[0] = g_cfg.loc_net_warn_test >= 2 ? -1 : cnt;
        for (k = 0; k < cnt && g_cfg.loc_net_warn_test < 2; k++) {
            int j;
            cur[1 + 3 * k] = m[k].kind;
            cur[2 + 3 * k] = m[k].who;
            for (j = 0, cur[3 + 3 * k] = -1; j < in.npeer; j++)
                if (in.p[j].id == m[k].id) cur[3 + 3 * k] = j;
        }
        if (memcmp(cur, s_log, sizeof cur) != 0) {
            memcpy(s_log, cur, sizeof cur);
            if (g_cfg.loc_net_warn_test >= 2) {
                HLOG_I("LOCNETWARN: Probezeilen (TEST loc_net_warn_test=%d)", g_cfg.loc_net_warn_test);
            } else {
                static const char *const kk[LNW_K_N] = { "-", "ping", "unstable", "loss", "slow", "lost", "back" };
                static const char *const kw[3] = { "peer", "self", "anon" };
                char b[200];
                int o = 0;
                b[0] = 0;
                for (k = 0; k < cnt && o < (int)sizeof b - 48; k++)
                    o += _snprintf_s(b + o, sizeof b - (size_t)o, _TRUNCATE, " [%s %s%d v=%d]",
                                     kk[m[k].kind >= 0 && m[k].kind < LNW_K_N ? m[k].kind : 0],
                                     kw[m[k].who >= 0 && m[k].who < 3 ? m[k].who : 2], cur[3 + 3 * k], m[k].value);
                HLOG_I("LOCNETWARN: %d Meldung(en)%s, sichtbar %d, match=%d, Schalter %d, f=%u", cnt, b, n.n, in.in_match,
                       g_cfg.loc_net_warn, f);
            }
        }
    }
    { /* W787: an das Benachrichtigungssystem - neue/geaenderte Zeilen posten, verschwundene bzw. von der Regel
       * ausgeblendete aufloesen (Text mit Restzeit aendert sich je Sekunde: Ersetzen an Ort und Stelle) */
        static char s_key[LNW_LINES][32];
        static float s_a[LNW_LINES];
        static int s_fade[LNW_LINES], s_nk;
        char nk[LNW_LINES][32];
        float na[LNW_LINES];
        int nf[LNW_LINES], nn = 0, j;
        for (k = 0; k < n.n && nn < LNW_LINES; k++) {
            int pj = -1, fade;
            for (j = 0; j < s_nk; j++)
                if (strcmp(s_key[j], n.key[k]) == 0) pj = j;
            fade = pj >= 0 && (n.a[k] < s_a[pj] || (s_fade[pj] && n.a[k] <= s_a[pj])); /* Regel blendet aus */
            if (fade) {
                if (!s_fade[pj]) notify_clear(n.key[k]);
            } else {
                notify_post(n.prio[k], n.key[k], n.row[k], NULL, n.prio[k] == NF_INFO ? 4000u : 0u, n.flags[k]);
            }
            strcpy_s(nk[nn], sizeof nk[nn], n.key[k]);
            na[nn] = n.a[k];
            nf[nn++] = fade;
        }
        for (j = 0; j < s_nk; j++) {
            int still = 0;
            for (k = 0; k < nn; k++) still |= strcmp(s_key[j], nk[k]) == 0;
            if (!still && !s_fade[j]) notify_clear(s_key[j]);
        }
        memcpy(s_key, nk, sizeof nk);
        memcpy(s_a, na, sizeof na);
        memcpy(s_fade, nf, sizeof nf);
        s_nk = nn;
    }
}
