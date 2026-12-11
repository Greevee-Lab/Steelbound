/* bot_scen802.h - W802 BOT-NOTIFY (GitHub #238): Bot-Befehle und -Antworten als Benachrichtigung (loc_botnotify_rule.h), Anzeige im
 * W787-Kern (notify_core.c). Ersatzwelt: echte Ereignisse aus bot_squad_tick, je Client (eigener Platz) entschieden. LOC_BOT_AI §33.
 * A Team-Filter (eigenes Team ja, Gegner nie, Wiedergabe nie, Battle Royal), B Schluessel/Ersetzen/Buendeln, C kein Doppel (eine Zeile je
 * Befehl), D notify_level 0/1 unsichtbar, E keine Rueckwirkung (Schnappschuss-Hash, zwei Welten mit/ohne Anzeige). */
#include "loc_botnotify_rule.h"
#include "notify_core.h"

/* lbn_in aus der Ersatzwelt fuer den Client auf Platz me (Seite = VT-Team, Battle Royal ohne Seite) */
static void n_in(const sim_world *w, int me, int replay, lbn_in *in)
{
    int i;
    memset(in, 0, sizeof *in);
    in->ev = w->squad.ev;
    in->n_ev = w->squad.n_ev;
    in->me = me;
    in->replay = replay;
    for (i = 0; i < BOT_MAX_VT; i++) {
        in->side[i] = !w->vt[i].present || w->mode == BOT_MODE_FFA ? -1 : w->vt[i].side;
        in->no_tgt[i] = (unsigned char)(w->vt[i].present && w->vt[i].ctl == SIM_CTL_BOT && w->bot[i].ord_tgt < 0);
    }
}

static int n_plan(const sim_world *w, int me, int replay, lbn_msg *m, lbn_stat *st)
{
    lbn_in in;
    n_in(w, me, replay, &in);
    return lbn_plan(&in, m, LBN_MAX, st);
}

static uint32_t n_fnv(uint32_t h, const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    for (i = 0; i < n; i++) { h ^= b[i]; h *= 16777619u; }
    return h;
}
/* Schnappschuss der Bot-Seite: alle Bot-Zustaende + Befehlsstand (Ereignisse, Fuehrung) */
static uint32_t n_hash(const sim_world *w) { return n_fnv(n_fnv(2166136261u, w->bot, sizeof w->bot), &w->squad, sizeof w->squad); }

/* Taste druecken und genau den Befehls-Tick mit Ereignissen abwarten (Ereignisse stehen danach in w->squad.ev) */
static void n_press(sim_world *w, int h, int ord, int raste)
{
    int t;
    w->comm_raste[h] = raste;
    w->comm_hold[h] = 1 << (ord - 1);
    sim_step(w);
    w->comm_hold[h] = 0;
    for (t = 0; t < 4; t++) {
        sim_step(w);
        if (w->squad.n_ev) return;
    }
}

static void s67_notify(void)
{
    bot_map *m = new_map();
    sim_world *w;
    lbn_msg msg[LBN_MAX];
    lbn_stat st;
    int t, n, i;
    bot_mission_init(m, 802);

    /* A. Team-Filter: Seite 0 = Menschen 0 und 4, Bots 1 2; Seite 1 = Mensch 5, Bots 6 7 */
    w = c_world(m, 8021);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 0, 0);
    sim_add(w, 4, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 120, 0, 0);
    sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 200, 100, 0);
    sim_add(w, 2, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), -200, 100, 0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 3000, 0);
    sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_BOT, P(1), 200, 3100, 0);
    sim_add(w, 7, 1, ST_MEDIUM, SIM_CTL_BOT, P(1), -200, 3100, 0);
    w->humans = (1u << 0) | (1u << 4) | (1u << 5);
    for (t = 0; t < 40; t++) sim_step(w);
    n_press(w, 0, BOT_ORD_BACKUP, R_CH5); /* Mensch 0: Kanal 5 BACKUP -> Bots 1 und 2 (zwei COPY) */
    CHECK(w->squad.n_ev == 2 && w->squad.ev[0].kind == BOT_EV_COPY && w->squad.ev[0].n == 2, "S67A zwei COPY mit n=2 (n_ev %d)", w->squad.n_ev);
    memset(&st, 0, sizeof st);
    n = n_plan(w, 0, 0, msg, &st);
    CHECK(n == 1 && msg[0].kind == LBN_REPLY && msg[0].arg == LBN_ARG_N && msg[0].n == 2 && strcmp(msg[0].lang, "loc.botcomm.n_backup") == 0 &&
          strcmp(msg[0].key, "bot.0.cmd.0") == 0, "S67A Befehlender: eine Zeile \"Backup: 2 units\" (n %d key %s)", n, n ? msg[0].key : "-");
    n = n_plan(w, 4, 0, msg, &st);
    CHECK(n == 1 && msg[0].kind == LBN_TEAM && msg[0].arg == LBN_ARG_PILOT && msg[0].leader == 0 && msg[0].n == 2 &&
          strcmp(msg[0].lang, "loc.botcomm.team_backup") == 0 && strcmp(msg[0].key, "bot.0.cmd.0") == 0,
          "S67A Verbuendeter: Team-Info \"Pilot: Backup (2 units)\" (n %d)", n);
    n = n_plan(w, 5, 0, msg, &st);
    CHECK(n == 0 && st.enemy == 1, "S67A Gegner sieht nichts (n %d, ausgeblendet %u)", n, st.enemy);
    n = n_plan(w, 1, 0, msg, &st); /* Bot-Platz (kein Client) waere Team: Regel kennt keine Clients, nur Plaetze */
    CHECK(n == 1 && msg[0].kind == LBN_TEAM, "S67A Platz derselben Seite = Team");
    n = n_plan(w, 0, 1, msg, &st);
    CHECK(n == 0 && st.replay == 2, "S67A Wiedergabe: nichts, auch nicht beim Befehlenden (n %d, %u)", n, st.replay);
    n = n_plan(w, 4, 1, msg, &st);
    CHECK(n == 0, "S67A Wiedergabe: keine Team-Info");
    n_press(w, 5, BOT_ORD_ATTACK, R_CH4); /* Gegenseite: Kanal 4 ATTACK -> ein Bot (Rufname) */
    n = n_plan(w, 5, 0, msg, &st);
    CHECK(n == 1 && msg[0].kind == LBN_REPLY && msg[0].arg == LBN_ARG_BOT && (msg[0].bot == 6 || msg[0].bot == 7) && strcmp(msg[0].key, "bot.1.cmd.5") == 0 &&
          (strcmp(msg[0].lang, "loc.botcomm.attack") == 0 || strcmp(msg[0].lang, "loc.botcomm.attack_near") == 0),
          "S67A Einzelbefehl: Rueckmeldung mit Rufname (n %d key %s)", n, n ? msg[0].key : "-");
    memset(&st, 0, sizeof st);
    CHECK(n_plan(w, 0, 0, msg, &st) == 0 && n_plan(w, 4, 0, msg, &st) == 0 && st.enemy == 2, "S67A Befehl der Gegenseite: Seite 0 sieht nichts (%u)", st.enemy);
    /* Bot-Ruf "requesting disengage" (< 50 % LP): nur beim Fuehrer, Schluessel je Bot */
    w->vt[1].hp = 0.4 * w->vt[1].hp_max;
    for (t = 0; t < 4 && !c_ev(w, BOT_EV_HELP, 0, 1); t++) sim_step(w);
    CHECK(c_ev(w, BOT_EV_HELP, 0, 1), "S67A Hilferuf im Ereignis");
    n = n_plan(w, 0, 0, msg, &st);
    CHECK(n == 1 && msg[0].kind == LBN_CALL && msg[0].bot == 1 && strcmp(msg[0].key, "bot.0.1") == 0 && strcmp(msg[0].lang, "loc.botcomm.help") == 0,
          "S67A Ruf beim Fuehrer, Schluessel je Bot (n %d key %s)", n, n ? msg[0].key : "-");
    CHECK(n_plan(w, 4, 0, msg, &st) == 0 && n_plan(w, 5, 0, msg, &st) == 0, "S67A Ruf nicht beim Team, nicht beim Gegner");
    /* Mensch 4 ohne freien Bot: "All units assigned" nur bei ihm, keine Team-Info (Befehl ohne Wirkung) */
    n_press(w, 4, BOT_ORD_DISPERSE, R_CH4);
    CHECK(c_ev(w, BOT_EV_ALL_ASSIGNED, 4, -1), "S67A all assigned im Ereignis");
    n = n_plan(w, 4, 0, msg, &st);
    CHECK(n == 1 && msg[0].kind == LBN_REPLY && strcmp(msg[0].lang, "loc.botcomm.all_assigned") == 0 && strcmp(msg[0].key, "bot.0.cmd.4") == 0,
          "S67A all units assigned beim Befehlenden");
    CHECK(n_plan(w, 0, 0, msg, &st) == 0, "S67A keine Team-Info ohne erreichte Bots");
    free(w);

    /* A2. Battle Royal: keine Seiten - eigener Befehl "No units available", nie Team-Info */
    {
        bot_comm_ev ev[1] = { { BOT_EV_NO_UNITS, 3, -1, BOT_ORD_BACKUP, 0 } };
        bot_comm_ev ec[1] = { { BOT_EV_COPY, 3, 6, BOT_ORD_BACKUP, 1 } };
        lbn_in in;
        memset(&in, 0, sizeof in);
        for (i = 0; i < BOT_MAX_VT; i++) in.side[i] = -1;
        in.ev = ev; in.n_ev = 1; in.me = 3;
        n = lbn_plan(&in, msg, LBN_MAX, NULL);
        CHECK(n == 1 && strcmp(msg[0].lang, "loc.botcomm.no_units") == 0 && strcmp(msg[0].key, "bot.2.cmd.3") == 0, "S67A2 Battle Royal: No units (eigener)");
        in.ev = ec; in.me = 4;
        CHECK(lbn_plan(&in, msg, LBN_MAX, NULL) == 0, "S67A2 Battle Royal: keine Team-Info");
    }

    /* B. Buendeln im Tick: ein Befehl an drei Bots + zwei Rufe -> drei Zeilen (eine je Befehl, eine je rufendem Bot); doppelter Schluessel ersetzt */
    {
        bot_comm_ev ev[6] = { { BOT_EV_COPY, 0, 1, BOT_ORD_ATTACK, 3 }, { BOT_EV_COPY, 0, 2, BOT_ORD_ATTACK, 3 }, { BOT_EV_COPY, 0, 3, BOT_ORD_ATTACK, 3 },
                              { BOT_EV_HELP, 0, 7, BOT_ORD_BACKUP, 1 }, { BOT_EV_ARRIVED, 0, 8, BOT_ORD_DISENGAGE, 1 }, { BOT_EV_LOST, 0, 7, BOT_ORD_BACKUP, 1 } };
        lbn_in in;
        memset(&in, 0, sizeof in);
        in.ev = ev; in.n_ev = 6; in.me = 0;
        in.no_tgt[1] = 1; /* erster Bot ohne Ziel -> "engaging near you" */
        n = lbn_plan(&in, msg, LBN_MAX, NULL);
        CHECK(n == 3 && strcmp(msg[0].key, "bot.0.cmd.0") == 0 && strcmp(msg[0].lang, "loc.botcomm.n_attack_near") == 0 && msg[0].n == 3 &&
              strcmp(msg[1].key, "bot.0.7") == 0 && strcmp(msg[1].lang, "loc.botcomm.lost") == 0 && strcmp(msg[2].key, "bot.0.8") == 0,
              "S67B Tick gebuendelt: %d Zeilen (Gruppe, Bot 7 zuletzt LOST, Bot 8)", n);
        in.me = 5; /* Verbuendeter: eine Team-Zeile, Rufe nicht */
        n = lbn_plan(&in, msg, LBN_MAX, NULL);
        CHECK(n == 1 && msg[0].kind == LBN_TEAM && msg[0].n == 3 && strcmp(msg[0].lang, "loc.botcomm.team_attack") == 0, "S67B Team: eine Zeile je Befehl");
        in.n_ev = 0;
        CHECK(lbn_plan(&in, msg, LBN_MAX, NULL) == 0, "S67B ohne Ereignis nichts");
    }

    /* B2/C/D. Anzeige im W787-Kern: gleicher Schluessel ersetzt, gleicher Befehl verlaengert nur, mehrere Befehle kurz nacheinander = eine
     * Zeile, verschiedene Bots = eigene Zeilen; notify_level 0/1 blendet Bot-Meldungen (NF_INFO ohne NF_F_ESSENTIAL) aus */
    {
        nf_state *q = (nf_state *)calloc(1, sizeof(nf_state));
        nf_view v[NF_VIEW_MAX];
        uint32_t k0 = nf_hash("bot.0.cmd.0"), kb = nf_hash("bot.0.1");
        int r1, r2, r3, nv;
        if (!q) { printf("kein Speicher\n"); exit(2); }
        nf_reset(q);
        r1 = nf_post(q, 1000, NF_LEVEL_ALL, k0, NF_INFO, L"Backup: 2 units following you", NULL, LBN_TTL_MS, 0);
        nf_step(q, 1100, NF_LEVEL_ALL);
        r2 = nf_post(q, 1300, NF_LEVEL_ALL, k0, NF_INFO, L"Backup: 2 units following you", NULL, LBN_TTL_MS, 0); /* gleicher Befehl */
        nf_step(q, 1400, NF_LEVEL_ALL);
        nv = nf_view_list(q, 1400, v, NF_VIEW_MAX);
        CHECK(r1 == NF_R_NEW && r2 == NF_R_UPDATE && q->n == 1 && nv == 1 && v[0].count <= 1, "S67C gleicher Befehl: eine Zeile, kein Zaehler (r %d/%d n %d)", r1, r2, q->n);
        r3 = nf_post(q, 1500, NF_LEVEL_ALL, k0, NF_INFO, L"Attack: 2 units, engaging your target", NULL, LBN_TTL_MS, 0);
        nf_post(q, 1600, NF_LEVEL_ALL, k0, NF_INFO, L"Disperse: 2 units", NULL, LBN_TTL_MS, 0);
        nf_post(q, 1700, NF_LEVEL_ALL, k0, NF_INFO, L"Disengage: 2 units falling back to base", NULL, LBN_TTL_MS, 0);
        nf_step(q, 1800, NF_LEVEL_ALL);
        nv = nf_view_list(q, 1800, v, NF_VIEW_MAX);
        CHECK(r3 == NF_R_UPDATE && q->n == 1 && nv == 1 && wcscmp(v[0].t1, L"Disengage: 2 units falling back to base") == 0,
              "S67B neue Befehle kurz nacheinander ersetzen an Ort und Stelle (r %d n %d)", r3, q->n);
        nf_post(q, 1900, NF_LEVEL_ALL, kb, NF_INFO, L"Kilo: taking damage, requesting disengage", NULL, LBN_TTL_MS, 0);
        nf_post(q, 1950, NF_LEVEL_ALL, nf_hash("bot.0.2"), NF_INFO, L"Lima: taking damage, requesting disengage", NULL, LBN_TTL_MS, 0);
        nf_step(q, 2000, NF_LEVEL_ALL);
        CHECK(q->n == 3, "S67B Befehlszeile + zwei Rufe verschiedener Bots (%d)", q->n);
        nf_step(q, 2000 + LBN_TTL_MS + 50, NF_LEVEL_ALL);                   /* Anzeigedauer ab Sichtbarkeit (2000) vorbei: gleiten aus */
        nf_step(q, 2000 + LBN_TTL_MS + 50 + NF_FADE_OUT_MS + 10, NF_LEVEL_ALL); /* ausgeglitten */
        CHECK(q->n == 0, "S67B kurze Anzeigedauer: %u ms nach dem Einblenden alles weg (%d)", LBN_TTL_MS + NF_FADE_OUT_MS + 60, q->n);
        nf_reset(q);
        CHECK(nf_post(q, 5000, NF_LEVEL_OFF, k0, NF_INFO, L"Backup: 2 units following you", NULL, LBN_TTL_MS, 0) == NF_R_DROP &&
              nf_post(q, 5000, NF_LEVEL_WARN, nf_hash("bot.1.cmd.3"), NF_INFO, L"Pilot: Backup (2 units)", NULL, LBN_TTL_MS, 0) == NF_R_DROP &&
              nf_post(q, 5000, NF_LEVEL_WARN, kb, NF_INFO, L"Kilo: taking damage, requesting disengage", NULL, LBN_TTL_MS, 0) == NF_R_DROP && q->n == 0,
              "S67D notify_level 0/1: Bot-Meldungen unsichtbar (%d)", q->n);
        CHECK(!nf_level_ok(NF_LEVEL_OFF, NF_INFO, 0) && !nf_level_ok(NF_LEVEL_WARN, NF_INFO, 0) && nf_level_ok(NF_LEVEL_ALL, NF_INFO, 0),
              "S67D Stufen 0/1/2 fuer NF_INFO");
        free(q);
    }

    /* E. Keine Rueckwirkung: Schnappschuss-Hash vor/nach der Anzeige gleich; zwei gleiche Welten, eine mit Anzeige fuer jeden Platz in jedem
     *    Tick, eine ohne - nach 900 Ticks mit Befehlen beider Seiten bitgleich */
    {
        sim_world *a = c_world(m, 8025), *b = c_world(m, 8025);
        nf_state *q = (nf_state *)calloc(1, sizeof(nf_state));
        int me, posts = 0, same_tick = 1;
        uint32_t h0, h1;
        if (!q) { printf("kein Speicher\n"); exit(2); }
        nf_reset(q);
        for (i = 0; i < 2; i++) {
            sim_world *x = i ? b : a;
            sim_add(x, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 0, 0);
            sim_add(x, 3, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 150, -50, 0);
            sim_add(x, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 200, 100, 0);
            sim_add(x, 2, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), -200, 100, 0);
            sim_add(x, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 2500, 0);
            sim_add(x, 6, 1, ST_MEDIUM, SIM_CTL_BOT, P(1), 200, 2600, 0);
            x->humans = (1u << 0) | (1u << 3) | (1u << 5);
        }
        for (t = 0; t < 900; t++) {
            int h = t % 150 == 20 ? 0 : t % 150 == 70 ? 5 : t % 150 == 120 ? 3 : -1, ord = 1 + (t / 150) % 4, x;
            for (x = 0; x < 2; x++) {
                sim_world *wx = x ? b : a;
                if (h >= 0) { wx->comm_raste[h] = (t / 150) % 2 ? R_CH4 : R_CH5; wx->comm_hold[h] = 1 << (ord - 1); }
                else memset(wx->comm_hold, 0, sizeof wx->comm_hold);
                sim_step(wx);
            }
            if (a->squad.n_ev) {
                h0 = n_hash(a);
                for (me = 0; me < BOT_MAX_VT; me++) {
                    int k;
                    n = n_plan(a, me, 0, msg, NULL);
                    for (k = 0; k < n; k++) {
                        wchar_t tx[64];
                        swprintf(tx, 64, L"%S %d", msg[k].lang, msg[k].n);
                        nf_post(q, (uint32_t)t * 50u, NF_LEVEL_ALL, nf_hash(msg[k].key), NF_INFO, tx, NULL, LBN_TTL_MS, 0);
                        posts++;
                    }
                    n_plan(a, me, 1, msg, NULL);
                }
                nf_step(q, (uint32_t)t * 50u, NF_LEVEL_ALL);
                h1 = n_hash(a);
                same_tick &= h0 == h1;
            }
        }
        CHECK(posts > 6 && same_tick, "S67E Schnappschuss-Hash vor/nach Anzeige gleich (%d Meldungen)", posts);
        CHECK(n_hash(a) == n_hash(b) && memcmp(a->bot, b->bot, sizeof a->bot) == 0 && a->squad.n_cmd == b->squad.n_cmd && a->squad.n_cmd >= 4,
              "S67E Welt mit Anzeige == Welt ohne (Befehle %u, Hash %08X/%08X)", a->squad.n_cmd, n_hash(a), n_hash(b));
        printf("  S67E %u Befehle, %d Meldungen ueber alle Plaetze, Bot-Zustand bitgleich mit/ohne Anzeige\n", a->squad.n_cmd, posts);
        free(q);
        free(a);
        free(b);
    }
}
