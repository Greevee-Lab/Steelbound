/* loc_botnotify_rule.h - W802 BOT-NOTIFY (GitHub #238): reine Regel, welche Bot-Ereignisse eines Befehls-Ticks auf DIESEM
 * Client als Benachrichtigung (W787, notify.h) erscheinen - ohne Spielspeicher, ohne Overlay, ohne Netz.
 * Selbsttest tests/bot_selftest.c "s67" (bot_scen802.h), Anbindung loc_bot.c (lb_comm_say), Doku LOC_BOT_AI §33.
 *
 * Eingang: die Ereignisse eines Befehls-Ticks (bot_squad_tick, BOT_EV_*). Sie entstehen im Lockstep auf jedem Client gleich
 * (W731/W737); jeder Client entscheidet hier lokal aus dem Ereignis und seinem EIGENEN Platz/Team, ob er etwas zeigt.
 * Kein zusaetzlicher Netzverkehr, nichts fliesst zurueck in die Simulation (alles const, Ausgabe nur Meldungsliste).
 *
 * Regel:
 *  - Wiedergabe (Replay-Viewer, Titel-Demo): nichts.
 *  - Eigener Befehl (fuehrer == ich): Rueckmeldung LBN_REPLY - COPY eines Bots ("<Bot>: copy, backing you up"), Befehl an
 *    mehrere Bots als EINE Zeile ("Backup: 2 units following you"), "All units assigned" / "No units available".
 *  - Ruf eines Bots an seinen Fuehrer (HELP "requesting disengage", LOST, ARRIVED): LBN_CALL, nur beim Fuehrer.
 *  - Befehl eines verbuendeten Piloten (fuehrer != ich, gleiche Seite, eigene Seite gueltig): LBN_TEAM, eine Zeile je
 *    Befehl ("<Pilot>: Backup (2 units)"), nur wenn der Befehl Bots erreicht hat (COPY) - ohne freie Bots aendert sich
 *    nichts, das Team braucht dann keine Info. Rufe der Bots bleiben beim Fuehrer.
 *  - Gegner (andere Seite) und Battle Royal (keine Seite): nie eine Team-Info. RELEASED (Fuehrer/Bot zerstoert): nichts.
 * Schluessel (notify "bereich.art.wer"):
 *  - "bot.<s>.cmd.<fuehrer>": Befehlszeile eines Piloten - beim Fuehrer seine Rueckmeldung, bei Verbuendeten die Team-Info.
 *    Ein neuer Befehl desselben Piloten ersetzt die Zeile an Ort und Stelle (kurz nacheinander: ersetzt statt gestapelt),
 *    derselbe Befehl erneut = gleicher Schluessel + gleicher Text -> notify verlaengert nur (keine Wiederholung).
 *  - "bot.<s>.<bot>": Ruf eines Bots (eine Zeile je Bot, wie W787 empfiehlt) - zwei Bots, die kurz nacheinander rufen,
 *    verdraengen sich nicht.
 *  <s> = eigene Seite 0/1, 2 = ohne Seite (Battle Royal). Gleicher Schluessel im selben Tick: der spaetere ersetzt den
 *  frueheren schon hier (gebuendelt).
 *  Kein NF_F_COUNT: "x2" bei wiederholtem Befehl sagt nichts Neues (es folgen nicht mehr Bots) und waere unruhiger. */
#pragma once
#include "bot/bot_api.h"
#include <stdio.h>
#include <string.h>

#define LBN_MAX 16        /* Meldungen je Tick (10 Plaetze: hoechstens ein Befehl je Mensch + Rufe je Bot) */
#define LBN_TTL_MS 3500u  /* Anzeigedauer (kurz, Info) */
#define LBN_KEY 24

enum { LBN_REPLY = 1, LBN_CALL = 2, LBN_TEAM = 3 };
/* Platzhalter des Texts: keiner, Rufname des Bots (%s), Zahl der Bots (%d), Pilotname + Einheiten (%s, %s) */
enum { LBN_ARG_NONE = 0, LBN_ARG_BOT, LBN_ARG_N, LBN_ARG_PILOT };

typedef struct lbn_in {
    const bot_comm_ev *ev;
    int n_ev;
    int me;                           /* eigener Platz */
    int replay;                       /* 1 = Wiedergabe (Replay-Viewer/Titel-Demo) */
    int side[BOT_MAX_VT];             /* Seite je Platz (VT-Team), -1 = keine (Battle Royal) */
    unsigned char no_tgt[BOT_MAX_VT]; /* ATTACK ohne Ziel: Bot kaempft nahe dem Fuehrer ("engaging near you") */
} lbn_in;

typedef struct lbn_msg {
    int kind, arg;          /* LBN_*, LBN_ARG_* */
    int leader, bot, ord, n;
    const char *lang;       /* Textschluessel (lang/*.lang) */
    char key[LBN_KEY];      /* notify-Schluessel */
} lbn_msg;

typedef struct lbn_stat {
    unsigned enemy, replay; /* nicht gezeigt: Befehle der Gegenseite / Ereignisse in der Wiedergabe */
} lbn_stat;

static __inline const char *lbn_kind_name(int k) { return k == LBN_REPLY ? "eigen" : k == LBN_CALL ? "ruf" : k == LBN_TEAM ? "team" : "?"; }

static __inline void lbn_put(lbn_msg *out, int *n, int cap, const lbn_msg *m)
{
    int i;
    for (i = 0; i < *n; i++)
        if (strcmp(out[i].key, m->key) == 0) { out[i] = *m; return; } /* gleicher Schluessel im Tick: ersetzt */
    if (*n < cap) out[(*n)++] = *m;
}

/* Rueckgabe = Zahl der Meldungen in out (Reihenfolge der Ereignisse). st (optional) zaehlt Ausgeblendetes. */
static __inline int lbn_plan(const lbn_in *in, lbn_msg *out, int cap, lbn_stat *st)
{
    static const char *const k_copy[5] = { NULL, "loc.botcomm.backup", "loc.botcomm.attack", "loc.botcomm.disperse", "loc.botcomm.disengage" };
    static const char *const k_group[5] = { NULL, "loc.botcomm.n_backup", "loc.botcomm.n_attack", "loc.botcomm.n_disperse", "loc.botcomm.n_disengage" };
    static const char *const k_team[5] = { NULL, "loc.botcomm.team_backup", "loc.botcomm.team_attack", "loc.botcomm.team_disperse",
                                           "loc.botcomm.team_disengage" };
    int e, n = 0, ms, sk;
    if (!in || !out || cap <= 0 || !in->ev || in->n_ev <= 0 || in->me < 0 || in->me >= BOT_MAX_VT) return 0;
    if (in->replay) {
        if (st) st->replay += (unsigned)in->n_ev;
        return 0;
    }
    ms = in->side[in->me];
    sk = ms == 0 || ms == 1 ? ms : 2;
    for (e = 0; e < in->n_ev; e++) {
        const bot_comm_ev *ev = &in->ev[e], *pv = e > 0 ? &in->ev[e - 1] : NULL;
        int L = ev->leader, bot_ok = ev->bot >= 0 && ev->bot < BOT_MAX_VT, nt;
        /* Befehl an mehrere Bots: die COPY-Ereignisse eines Befehls stehen hintereinander -> nur das erste zaehlt */
        int same_cmd = pv && ev->kind == BOT_EV_COPY && pv->kind == BOT_EV_COPY && pv->leader == L && pv->ord == ev->ord;
        lbn_msg m;
        if (L < 0 || L >= BOT_MAX_VT || same_cmd) continue;
        memset(&m, 0, sizeof m);
        m.leader = L;
        m.bot = ev->bot;
        m.ord = ev->ord;
        m.n = ev->n;
        nt = ev->ord == BOT_ORD_ATTACK && bot_ok && in->no_tgt[ev->bot];
        if (L == in->me) {
            switch (ev->kind) {
            case BOT_EV_COPY:
                if (ev->ord < 1 || ev->ord > 4) continue;
                m.kind = LBN_REPLY;
                if (ev->n > 1) {
                    m.arg = LBN_ARG_N;
                    m.lang = nt ? "loc.botcomm.n_attack_near" : k_group[ev->ord];
                } else {
                    if (!bot_ok) continue;
                    m.arg = LBN_ARG_BOT;
                    m.lang = nt ? "loc.botcomm.attack_near" : k_copy[ev->ord];
                }
                break;
            case BOT_EV_ALL_ASSIGNED: m.kind = LBN_REPLY; m.lang = "loc.botcomm.all_assigned"; break;
            case BOT_EV_NO_UNITS: m.kind = LBN_REPLY; m.lang = "loc.botcomm.no_units"; break;
            case BOT_EV_HELP: m.kind = LBN_CALL; m.lang = "loc.botcomm.help"; break;
            case BOT_EV_LOST: m.kind = LBN_CALL; m.lang = "loc.botcomm.lost"; break;
            case BOT_EV_ARRIVED: m.kind = LBN_CALL; m.lang = "loc.botcomm.arrived"; break;
            default: continue; /* RELEASED: Fuehrer oder Bot zerstoert - keine Meldung */
            }
            if (m.kind == LBN_CALL) {
                if (!bot_ok) continue;
                m.arg = LBN_ARG_BOT;
                _snprintf_s(m.key, sizeof m.key, _TRUNCATE, "bot.%d.%d", sk, ev->bot);
            } else _snprintf_s(m.key, sizeof m.key, _TRUNCATE, "bot.%d.cmd.%d", sk, L);
        } else {
            if (ev->kind != BOT_EV_COPY || ev->ord < 1 || ev->ord > 4) continue; /* Team sieht nur Befehle, die Bots erreicht haben */
            if (ms < 0 || in->side[L] != ms) { /* Gegner bzw. Battle Royal: nie */
                if (st) st->enemy++;
                continue;
            }
            m.kind = LBN_TEAM;
            m.arg = LBN_ARG_PILOT;
            m.lang = k_team[ev->ord];
            _snprintf_s(m.key, sizeof m.key, _TRUNCATE, "bot.%d.cmd.%d", sk, L);
        }
        lbn_put(out, &n, cap, &m);
    }
    return n;
}
