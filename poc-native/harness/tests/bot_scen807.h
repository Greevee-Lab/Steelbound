/* bot_scen807.h - W807 BOT-POSITION: Stellung im Gefecht (S72, LOC_BOT_AI §38; Ersatzwelt, erfundene Werte).
 *  Kein Baustein ist eingeschaltet (im Spiel ohne belegten Gewinn, LOC_BOT_AI §38): B und C pruefen die Mechanik mit einer Godlike-Kopie (w_pos 1, genau ein
 *  Baustein), D, dass keine Stufe sie nutzt. B1 (Flanke nur gegen ein gebundenes Ziel) hat keinen Fall.
 *  B. B3 Stellung halten: gegen ein langsam drehendes Ziel springt das Stellungsziel seltener (Zaehler pq_shift), Wirkung bleibt.
 *  C. B2 Sichtlinie zum zweiten Bedroher: zweiter Gegner neben einem Gebaeude - die Stellung liegt oefter vor ihm verdeckt; Gegenprobe: ein Gegner,
 *     den der Bot nicht kennt (hinter einer Wand, nie gesehen), aendert nichts (Satz-Hash gleich wie ohne ihn).
 *  D. Dosierung je Stufe: w_pos 0 in allen Stufen (W723-Bausteine und B1-B3 aus), Staerkeregler an den Stufenpunkten genau das Profil.
 *  E. Determinismus mit eingeschalteten Bausteinen: zwei Laeufe + Rueckspielen eines Schnappschusses gleich. */
#pragma once
#include "bot/bot_internal.h"

#define S72_W723 (BOT_F_POSLOS | BOT_F_FLANKWV | BOT_F_FOCUS | BOT_F_RETREAT)
#define S72_W807 (BOT_F_FLANKBIND | BOT_F_LOS2 | BOT_F_POSKEEP | BOT_F_POSGRID)

/* Profil der Stufe mit Stellungsguete wpos und genau den W807-Bausteinen only (W723-Bausteine aus) */
static bot_profile s72_prof(int lvl, double wpos, uint32_t only)
{
    bot_profile p = *P(lvl);
    p.w_pos = wpos;
    p.feat &= ~(S72_W723 | S72_W807);
    p.feat |= only;
    return p;
}

typedef struct { uint32_t hash, flank, shift, n, hid, seen2; double dmg, taken; } s72_res;

/* Bot 0 (Seite 0, Kanone) gegen Ziel 5 (Turm, Kanone) bei (tx, tz); Ziel zielt auf tgt_of5 (0 = mich, 1 = Verbuendeter 1); Verbuendeter 1 (Turm, zielt auf 5)
 * bei (ax, az) wenn ally; zweiter Gegner 6 bei (sx, sz) wenn second (Turm, zielt auf mich); Gebaeude b (Mitte/Halbachsen) wenn bw > 0 */
typedef struct { double tx, tz, ax, az, sx, sz, bx, bz, bw, bh, turn, speed; int ally, second, tgt_of5, circle, ticks, ttype, mtype; } s72_set;

static s72_res s72_run(const bot_profile *pr, const s72_set *q)
{
    bot_map *m = new_map();
    sim_world *w;
    s72_res r;
    int t;
    memset(&r, 0, sizeof r);
    if (q->bw > 0.0) {
        sim_map_building(m, q->bx, q->bz, q->bw, q->bh, 0.0, 30.0);
        sim_occ_from_buildings(m);
    }
    bot_mission_init(m, 807);
    w = new_world(m, 8072u, 600.0);
    w->measure = 1; /* W813: Zaehler pq_* */
    sim_add(w, 0, 0, q->mtype ? q->mtype : ST_MEDIUM, SIM_CTL_BOT, pr, 0.0, 0.0, 0.0);
    sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
    w->vt[0].hp = w->vt[0].hp_max = 1e6; /* bleibt im Gefecht (kein Rueckzug nach LP) */
    sim_add(w, 5, 1, q->ttype ? q->ttype : ST_MEDIUM, q->circle ? SIM_CTL_CIRCLE : SIM_CTL_TURRET, P(1), q->tx, q->tz, BOT_PI);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].hp = w->vt[5].hp_max = 1e6;
    w->vt[5].script_target = q->tgt_of5 ? 1 : 0;
    w->vt[5].script_param = q->turn > 0.0 ? q->turn : 1.0;
    w->vt[5].script_speed = q->speed;
    if (q->ally) {
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_TURRET, P(1), q->ax, q->az, 0.0);
        sim_loadout(w, 1, SW_CANNON, -1, -1, -1);
        w->vt[1].hp = w->vt[1].hp_max = 1e6;
        w->vt[1].script_target = 5;
    }
    if (q->second) {
        sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_TURRET, P(1), q->sx, q->sz, BOT_PI);
        sim_loadout(w, 6, SW_CANNON, -1, -1, -1);
        w->vt[6].hp = w->vt[6].hp_max = 1e6;
        w->vt[6].script_target = 0;
    }
    for (t = 0; t < q->ticks; t++) sim_step(w);
    r.hash = w->hash;
    r.flank = w->bot[0].ctr.pq_flank;
    r.shift = w->bot[0].ctr.pq_shift;
    r.n = w->bot[0].ctr.pq_n;
    r.hid = w->bot[0].ctr.pos_hid;
    r.seen2 = w->bot[0].ctr.pq_open2;
    r.dmg = w->vt[0].dmg_dealt;
    r.taken = w->vt[0].dmg_taken;
    free(w);
    free(m);
    return r;
}

static void s72_position(void)
{
    static const char *nm[4] = { "Rekrut", "Veteran", "Ass", "Godlike" };
    int lvl;

    /* --- B. B3: Ziel faehrt einen weiten Kreis (dreht stetig) 650 m vorn */
    {
        s72_set circ = { .tz = 650.0, .turn = 40.0, .speed = 6.0, .circle = 1, .ticks = 1800 };
        bot_profile on = s72_prof(BOT_PROFILE_GODLIKE, 1.0, BOT_F_POSKEEP), off = s72_prof(BOT_PROFILE_GODLIKE, 1.0, 0);
        s72_res k1, k0;
        on.w_hold = 1.0; /* W809: B3 haengt jetzt an w_hold (in keiner Stufe an) */
        k1 = s72_run(&on, &circ);
        k0 = s72_run(&off, &circ);
        printf("  S72B Stellung halten gegen drehendes Ziel: Spruenge > 60 m mit B3 %u, ohne %u (Gefechts-Takte %u/%u), Schaden %.0f/%.0f\n", k1.shift,
               k0.shift, k1.n, k0.n, k1.dmg, k0.dmg);
        /* W809: B3 ist jetzt "Stellung halten" mit w_hold (relativ zum Ziel, Schwelle nur auf dem Weg) - Fall und Gegenprobe in S74; hier nur: seltener, Wirkung bleibt */
        CHECK(k0.shift > 0 && k1.shift < k0.shift && k1.dmg >= 0.9 * k0.dmg, "S72B Stellungsziel springt seltener (%u gegen %u)", k1.shift, k0.shift);
    }

    /* --- C. B2: zweiter Gegner rechts vorn (400/200), schmales langes Gebaeude zwischen ihm und dem Ziel (250/350, 40 x 200 m); Gegenprobe: zweiter Gegner
     * hinter einer Wand, nie gesehen */
    {
        s72_set two = { .tz = 600.0, .sx = 400.0, .sz = 200.0, .bx = 250.0, .bz = 350.0, .bw = 20.0, .bh = 100.0, .second = 1, .ticks = 1800 }, wall, nowall;
        bot_profile on = s72_prof(BOT_PROFILE_GODLIKE, 1.0, BOT_F_LOS2), off = s72_prof(BOT_PROFILE_GODLIKE, 1.0, 0);
        s72_res c1 = s72_run(&on, &two), c0 = s72_run(&off, &two), g1, g0;
        printf("  S72C Sichtlinie zum zweiten: offen vor beiden mit B2 %u, ohne %u von %u/%u Gefechts-Takten (verdeckt gewaehlt %u/%u), Schaden %.0f/%.0f\n",
               c1.seen2, c0.seen2, c1.n, c0.n, c1.hid, c0.hid, c1.dmg, c0.dmg);
        CHECK(2 * c1.seen2 < c0.seen2 && c1.hid > 0 && c1.dmg >= c0.dmg, "S72C Stellung bricht die Sichtlinie zum zweiten Bedroher (%u gegen %u)", c1.seen2, c0.seen2);
        /* Gegenprobe: Wand quer hinter mir (z = -300), zweiter Gegner dahinter (z = -700) - nie gesehen, nie gemeldet */
        wall = two;
        wall.sx = 0.0;
        wall.sz = -700.0;
        wall.bx = 0.0;
        wall.bz = -300.0;
        wall.bw = 600.0;
        wall.bh = 10.0;
        nowall = wall;
        nowall.second = 0;
        g1 = s72_run(&on, &wall);
        g0 = s72_run(&on, &nowall);
        printf("  S72C Gegenprobe unbemerkter Gegner: Hash %08X mit, %08X ohne ihn\n", g1.hash, g0.hash);
        CHECK(g1.hash == g0.hash, "S72C unbemerkter Gegner zaehlt nicht (%08X/%08X)", g1.hash, g0.hash);
    }

    /* --- D. Dosierung je Stufe: kein Stellungsbaustein eingeschaltet (w_pos 0) */
    {
        bot_profile pw;
        int ok = 1;
        for (lvl = 0; lvl < 4; lvl++) {
            printf("  S72D %s: w_pos %.2f\n", nm[lvl], P(lvl)->w_pos);
            ok &= P(lvl)->w_pos == 0.0;
            bot_profile_power(bot_power_of_level(lvl), &pw);
            ok &= pw.w_pos == P(lvl)->w_pos;
        }
        CHECK(ok, "S72D keine Stufe nutzt die Stellungsbausteine (w_pos 0, Staerkeregler gleich)");
    }

    /* --- E. Determinismus: Trupp 3 gegen 3, alle W807-Bausteine mit w_pos 1 (Godlike-Kopie) bzw. den Stufen */
    {
        bot_map *m = new_map();
        sim_world *a, *b, *snap;
        bot_profile g = s72_prof(BOT_PROFILE_GODLIKE, 1.0, S72_W807), v = s72_prof(BOT_PROFILE_VETERAN, 0.5, S72_W807);
        uint32_t h1, h2, h3;
        int t, i;
        sim_map_building(m, 0.0, 300.0, 60.0, 30.0, 0.3, 30.0);
        sim_map_building(m, -400.0, 500.0, 40.0, 40.0, 0.0, 30.0);
        sim_occ_from_buildings(m);
        bot_mission_init(m, 8075);
        a = new_world(m, 8075u, 600.0);
        b = new_world(m, 8075u, 600.0);
        snap = new_world(m, 1u, 600.0);
        a->measure = b->measure = 1; /* W813 */
        for (i = 0; i < 3; i++) {
            sim_world *x;
            int k;
            for (k = 0; k < 2; k++) {
                x = k ? b : a;
                sim_add(x, i, 0, ST_MEDIUM, SIM_CTL_BOT, i == 1 ? &v : &g, -200.0 + 200.0 * i, -200.0, 0.0);
                sim_loadout(x, i, SW_CANNON, -1, SW_MISSILE, -1);
                sim_add(x, 5 + i, 1, ST_MEDIUM, SIM_CTL_BOT, i == 2 ? P(BOT_PROFILE_ACE) : &g, -200.0 + 200.0 * i, 900.0, BOT_PI);
                sim_loadout(x, 5 + i, SW_CANNON, -1, SW_MISSILE, -1);
            }
        }
        for (t = 0; t < 2400; t++) sim_step(a);
        for (t = 0; t < 2400; t++) {
            sim_step(b);
            if (t == 1199) memcpy(snap, b, sizeof(*b));
        }
        h1 = a->hash;
        h2 = b->hash;
        memcpy(b, snap, sizeof(*b));
        for (t = 1200; t < 2400; t++) sim_step(b);
        h3 = b->hash;
        printf("  S72E Determinismus: Satz-Hash %08X / %08X / %08X (2 Laeufe + Rueckspielen ab Tick 1200), Stellungs-Takte %u\n", h1, h2, h3,
               a->bot[0].ctr.pq_n);
        CHECK(h1 == h2 && h1 == h3, "S72E Determinismus mit Stellungsbausteinen (%08X/%08X/%08X)", h1, h2, h3);
        free(a);
        free(b);
        free(snap);
        free(m);
    }
}

static void s72_pos(void)
{
    printf("S72 Stellung im Gefecht (W807)\n");
    s72_position();
}

/* Labor (nur auf Zuruf, "x72"): Aufstellungen fuer S72C durchprobieren */
static void x72_scan(void)
{
    static const double L[][6] = { /* sx, sz, bx, bz, bw, bh */
        { -500, 300, -250, 250, 40, 60 }, { -400, 500, -200, 450, 20, 120 }, { -300, 200, -150, 300, 60, 20 }, { 400, 200, 250, 350, 20, 100 },
        { -350, 0, -180, 150, 25, 90 }, { -250, 450, -120, 520, 15, 150 }, { 300, 450, 150, 520, 15, 150 }, { -450, 150, -200, 380, 20, 200 } };
    bot_profile on = s72_prof(BOT_PROFILE_GODLIKE, 1.0, BOT_F_LOS2), off = s72_prof(BOT_PROFILE_GODLIKE, 1.0, 0);
    int i;
    for (i = 0; i < (int)(sizeof L / sizeof L[0]); i++) {
        s72_set q = { .tz = 600.0, .sx = L[i][0], .sz = L[i][1], .bx = L[i][2], .bz = L[i][3], .bw = L[i][4], .bh = L[i][5], .second = 1, .ticks = 1800 };
        s72_res a = s72_run(&on, &q), b = s72_run(&off, &q);
        printf("  x72 %d: mit B2 offen2 %u sicht %u verdeckt %u schaden %.0f/%.0f | ohne offen2 %u verdeckt %u schaden %.0f/%.0f\n", i, a.seen2, a.n, a.hid, a.dmg,
               a.taken, b.seen2, b.hid, b.dmg, b.taken);
    }
}
