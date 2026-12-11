/* bot_scen809.h - W809 BOT-POSKEEP: Stellungsziel stabil statt springend (S74, LOC_BOT_AI §40; Ersatzwelt, erfundene Werte).
 *  Bausteine (Profil w_hold): BOT_F_POSKEEP Stellung halten (bisherige Stellung relativ zum Ziel als Kandidat, Wechselschwelle auf dem Weg),
 *  BOT_F_POSHYST Hysterese der Umschalter Anfahrt/Abfangen.
 *  A. Feste Faelle: (1) das Ziel kitet an der Anfahrt-Schwelle (1,3 x Reichweite +- 6 %) - mit Hysterese schaltet die Anfahrt kaum noch um; (2) Kreisfall
 *     aus S72B - mit Stellung halten oefter in Stellung, nicht mehr Spruenge, Wirkung bleibt.
 *  B. Gegenprobe: das Ziel faehrt davon - die gehaltene Stellung faehrt mit, der Bot folgt mit gleichem Abstand wie ohne die Bausteine.
 *  C. Dosierung je Stufe: im Spiel kein belegter Gewinn (LOC_BOT_AI §40) - w_hold 0 in allen Stufen, Staerkeregler ueberall 0; w_hold 0 bitgleich wie ohne
 *     die Merkmale. A, B und D nutzen Kopien mit der gemessenen Dosierung (Veteran 0,25, Ass 0,85, Godlike 1).
 *  D. Determinismus: Trupp 3 gegen 3 mit dieser Dosierung (Bausteine an), zwei Laeufe + Rueckspielen eines Schnappschusses gleich. */
#pragma once
#include "bot/bot_internal.h"

typedef struct { uint32_t hash, shift, n, at, dist; int tog; double dmg; double gx, gz, tx, tz; } s74_res;

#define S74_KITE (-1) /* Ziel haelt Abstand: steht jeden Tick 1040 m (1,3 x Kanone) x (1 +- 6 %, Periode 6 s) noerdlich des Bots (wie ein Gegner, der an der Grenze kitet) */

/* Profil der Stufe mit Stellungstreue w (Merkmale wie die Stufe) bzw. ohne beide Merkmale (w < 0) */
static bot_profile s74_prof(int lvl, double w)
{
    bot_profile p = *P(lvl);
    if (w < 0.0) p.feat &= ~(BOT_F_POSKEEP | BOT_F_POSHYST);
    else p.w_hold = w;
    return p;
}

/* Bot 0 (Seite 0, Kanone [+ Lenkrakete]) gegen Ziel 5 bei (0, tz): ctl Turm (dreht mit turn) / Kreis / Linie (faehrt mit speed davon) / S74_KITE */
static s74_res s74_run(const bot_profile *pr, int ctl, double tz, double turn, double speed, int missile, int ticks)
{
    bot_map *m = new_map();
    sim_world *w;
    s74_res r;
    int t;
    memset(&r, 0, sizeof r);
    bot_mission_init(m, 809);
    w = new_world(m, 8091u, 600.0);
    w->measure = 1; /* W813: Zaehler pq_* */
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, pr, 0.0, 0.0, 0.0);
    sim_loadout(w, 0, SW_CANNON, -1, missile ? SW_MISSILE : -1, -1);
    w->vt[0].hp = w->vt[0].hp_max = 1e6; /* bleibt im Gefecht */
    sim_add(w, 5, 1, ST_MEDIUM, ctl == S74_KITE ? SIM_CTL_IDLE : ctl, P(1), 0.0, tz, ctl == SIM_CTL_LINE ? 0.0 : BOT_PI);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].hp = w->vt[5].hp_max = 1e6;
    w->vt[5].script_target = 0;
    w->vt[5].script_param = turn > 0.0 ? turn : 1.0;
    w->vt[5].script_speed = speed;
    for (t = 0; t < ticks; t++) {
        int far0 = w->bot[0].ep_far;
        if (ctl == S74_KITE) {
            w->vt[5].x = w->vt[0].x;
            w->vt[5].z = w->vt[0].z + 1040.0 * (1.0 + 0.06 * bot_sin(2.0 * BOT_PI * t / 180.0));
        }
        sim_step(w);
        r.tog += w->bot[0].ep_far != far0;
    }
    r.hash = w->hash;
    r.shift = w->bot[0].ctr.pq_shift;
    r.n = w->bot[0].ctr.pq_n;
    r.at = w->bot[0].ctr.pq_at;
    r.dist = w->bot[0].ctr.pq_dist;
    r.dmg = w->vt[0].dmg_dealt;
    r.gx = w->bot[0].goal.x;
    r.gz = w->bot[0].goal.z;
    r.tx = w->vt[5].x;
    r.tz = w->vt[5].z;
    free(w);
    free(m);
    return r;
}

static void s74_poskeep(void)
{
    static const char *nm[4] = { "Rekrut", "Veteran", "Ass", "Godlike" };
    printf("S74 Stellungsziel stabil (W809)\n");

    /* --- A. Feste Faelle: (1) Ziel kitet an der Anfahrt-Schwelle (1,3 x Reichweite +- 6 %) - ohne Hysterese schaltet die Stellungswahl zwischen Anfahrt-Raster
     * und vollem Raster hin und her; (2) Ziel faehrt einen Kreis 650 m vorn (S72B) - die bisherige Stellung faehrt mit dem Ziel mit */
    {
        bot_profile on = s74_prof(BOT_PROFILE_GODLIKE, 1.0), off = s74_prof(BOT_PROFILE_GODLIKE, -1.0);
        s74_res a1 = s74_run(&on, S74_KITE, 1040.0, 0.0, 0.0, 0, 1800), a0 = s74_run(&off, S74_KITE, 1040.0, 0.0, 0.0, 0, 1800);
        s74_res k1 = s74_run(&on, SIM_CTL_CIRCLE, 650.0, 40.0, 6.0, 0, 1800), k0 = s74_run(&off, SIM_CTL_CIRCLE, 650.0, 40.0, 6.0, 0, 1800);
        printf("  S74A Ziel kitet an der Anfahrt-Schwelle: Anfahrt an/aus mit %d, ohne %d; Spruenge > 60 m %u/%u von %u/%u Gefechts-Takten\n", a1.tog, a0.tog, a1.shift,
               a0.shift, a1.n, a0.n);
        printf("  S74A Kreis (S72B): Spruenge mit %u, ohne %u; in Stellung %u/%u; Schaden %.0f/%.0f\n", k1.shift, k0.shift, k1.at, k0.at, k1.dmg, k0.dmg);
        CHECK(a0.tog >= 6 && 3 * a1.tog <= a0.tog && a1.shift <= a0.shift, "S74A Hysterese der Anfahrt (an/aus %d gegen %d, Spruenge %u gegen %u)", a1.tog, a0.tog,
              a1.shift, a0.shift);
        CHECK(k1.shift <= k0.shift && k1.at > k0.at && k1.dmg >= 0.9 * k0.dmg, "S74A Kreisfall: oefter in Stellung, nicht mehr Spruenge, Wirkung bleibt (%u/%u, %u/%u)",
              k1.at, k0.at, k1.shift, k0.shift);
    }

    /* --- B. Gegenprobe: Ziel faehrt mit 8 m/s geradeaus davon (600 m vorn) - der Bot folgt wie ohne den Baustein */
    {
        bot_profile on = s74_prof(BOT_PROFILE_GODLIKE, 1.0), off = s74_prof(BOT_PROFILE_GODLIKE, -1.0);
        s74_res b1 = s74_run(&on, SIM_CTL_LINE, 600.0, 0.0, 8.0, 0, 1800), b0 = s74_run(&off, SIM_CTL_LINE, 600.0, 0.0, 8.0, 0, 1800);
        double d1 = (double)b1.dist / bmax((double)b1.n, 1.0), d0 = (double)b0.dist / bmax((double)b0.n, 1.0);
        double g1 = bot_hypot2(b1.gx - b1.tx, b1.gz - b1.tz), g0 = bot_hypot2(b0.gx - b0.tx, b0.gz - b0.tz);
        printf("  S74B Ziel faehrt davon: mittlerer Abstand im Gefecht mit %.0f m, ohne %.0f m; Stellungsziel am Ende %.0f / %.0f m vom Ziel; Wechsel %u/%u\n", d1,
               d0, g1, g0, b1.shift, b0.shift);
        CHECK(b1.n > 0 && d1 <= 1.15 * d0 && g1 <= 1.3 * bmax(g0, 300.0), "S74B gehaltene Stellung folgt dem davonfahrenden Ziel (Abstand %.0f/%.0f m, Ziel %.0f/%.0f m)",
              d1, d0, g1, g0);
    }

    /* --- C. Dosierung je Stufe, Staerkeregler, ohne Merkmal bitgleich */
    {
        static const double want[4] = { 0.0, 0.0, 0.0, 0.0 }; /* W809: kein belegter Gewinn - keine Stufe nutzt die Bausteine */
        bot_profile pw, q;
        double w[7];
        int lvl, i, ok = 1;
        for (lvl = 0; lvl < 4; lvl++) {
            printf("  S74C %s: w_hold %.2f, Gefechtsmodell %d, Halten %s, Hysterese %s\n", nm[lvl], P(lvl)->w_hold, P(lvl)->model, (P(lvl)->feat & BOT_F_POSKEEP) ? "an" : "aus",
                   (P(lvl)->feat & BOT_F_POSHYST) ? "an" : "aus");
            ok &= fabs(P(lvl)->w_hold - want[lvl]) < 1e-12;
        }
        ok &= P(BOT_PROFILE_RECRUIT)->model == 0; /* Rekrut: eine Stellung, nichts zu halten */
        for (i = 0; i <= 6; i++) {
            bot_profile_power(i * BOT_POWER_STEP / 2, &pw);
            w[i] = pw.w_hold;
        }
        printf("  S74C Staerkeregler w_hold: 0 %.3f, 50 %.3f, 100 %.3f, 150 %.3f, 200 %.3f, 250 %.3f, 300 %.3f\n", w[0], w[1], w[2], w[3], w[4], w[5], w[6]);
        for (i = 0; i <= 6; i++) ok &= w[i] == 0.0;
        CHECK(ok, "S74C keine Stufe nutzt die Bausteine (w_hold 0, Staerkeregler ueberall 0)");
        { /* w_hold 0 = ohne Merkmal (Satz-Hash gleich) */
            s74_res z0, z1;
            q = s74_prof(BOT_PROFILE_ACE, 0.0);
            pw = s74_prof(BOT_PROFILE_ACE, -1.0);
            z0 = s74_run(&q, SIM_CTL_TURRET, 650.0, 3.0, 0.0, 1, 1200);
            z1 = s74_run(&pw, SIM_CTL_TURRET, 650.0, 3.0, 0.0, 1, 1200);
            printf("  S74C w_hold 0 gegen ohne Merkmal: Hash %08X / %08X\n", z0.hash, z1.hash);
            CHECK(z0.hash == z1.hash, "S74C w_hold 0 wirkt wie ohne Merkmal (%08X/%08X)", z0.hash, z1.hash);
        }
    }

    /* --- D. Determinismus: Trupp 3 gegen 3 mit der gemessenen Dosierung (Stellung halten + Hysterese an) */
    {
        bot_map *m = new_map();
        sim_world *a, *b, *snap;
        uint32_t h1, h2, h3;
        int t, i;
        bot_profile dose[3];
        dose[0] = s74_prof(BOT_PROFILE_VETERAN, 0.25);
        dose[1] = s74_prof(BOT_PROFILE_ACE, 0.85);
        dose[2] = s74_prof(BOT_PROFILE_GODLIKE, 1.0);
        sim_map_building(m, 0.0, 300.0, 60.0, 30.0, 0.3, 30.0);
        sim_map_building(m, -400.0, 500.0, 40.0, 40.0, 0.0, 30.0);
        sim_occ_from_buildings(m);
        bot_mission_init(m, 8094);
        a = new_world(m, 8094u, 600.0);
        b = new_world(m, 8094u, 600.0);
        snap = new_world(m, 1u, 600.0);
        a->measure = b->measure = 1; /* W813 */
        for (i = 0; i < 3; i++) {
            int k;
            for (k = 0; k < 2; k++) {
                sim_world *x = k ? b : a;
                sim_add(x, i, 0, ST_MEDIUM, SIM_CTL_BOT, &dose[i], -200.0 + 200.0 * i, -200.0, 0.0);
                sim_loadout(x, i, SW_CANNON, -1, SW_MISSILE, -1);
                sim_add(x, 5 + i, 1, ST_MEDIUM, SIM_CTL_BOT, &dose[2 - i], -200.0 + 200.0 * i, 900.0, BOT_PI);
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
        printf("  S74D Determinismus: Satz-Hash %08X / %08X / %08X (2 Laeufe + Rueckspielen ab Tick 1200), Stellungs-Takte %u, Wechsel %u\n", h1, h2, h3,
               a->bot[2].ctr.pq_n, a->bot[2].ctr.pq_shift);
        CHECK(h1 == h2 && h1 == h3, "S74D Determinismus mit Stellung halten (%08X/%08X/%08X)", h1, h2, h3);
        free(a);
        free(b);
        free(snap);
        free(m);
    }
}

/* Labor (nur auf Zuruf, "x74"): Aufstellungen fuer S74 - Spruenge, in Stellung, Schaden, Umschalten der Anfahrt mit/ohne Stellung halten */
static void x74_trace(void)
{
    static const double L[][5] = { /* ctl, tx, tz, turn, speed */
        { SIM_CTL_LINE, 0, 1000, 0, 10 }, { SIM_CTL_LINE, 0, 1000, 0, 14 }, { SIM_CTL_LINE, 0, 1000, 0, 17 }, { SIM_CTL_LINE, 0, 1060, 0, 20 },
        { SIM_CTL_CIRCLE, 0, 1050, 5, 17 }, { SIM_CTL_CIRCLE, 0, 1050, 10, 20 } };
    int i, k;
    for (i = 0; i < (int)(sizeof L / sizeof L[0]); i++) {
        for (k = 0; k < 2; k++) {
            bot_profile pr = s74_prof(BOT_PROFILE_GODLIKE, k ? 1.0 : -1.0);
            bot_map *m = new_map();
            sim_world *w;
            int t, tog = 0, last = 0;
            bot_mission_init(m, 809);
            w = new_world(m, 8091u, 600.0);
            w->measure = 1; /* W813: Zaehler pq_* */
            sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, &pr, 0.0, 0.0, 0.0);
            sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
            w->vt[0].hp = w->vt[0].hp_max = 1e6;
            sim_add(w, 5, 1, ST_MEDIUM, (int)L[i][0], P(1), L[i][1], L[i][2], (int)L[i][0] == SIM_CTL_LINE ? 0.0 : BOT_PI);
            sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
            w->vt[5].hp = w->vt[5].hp_max = 1e6;
            w->vt[5].script_target = 0;
            w->vt[5].script_param = L[i][3] > 0.0 ? L[i][3] : 1.0;
            w->vt[5].script_speed = L[i][4];
            for (t = 0; t < 2400; t++) {
                sim_step(w);
                if (w->bot[0].ep_far != last) { tog++; last = w->bot[0].ep_far; }
            }
            printf("  x74 %d %s: Spruenge %u in Stellung %u/%u Schaden %.0f Anfahrt-Wechsel %d Abstand %.0f\n", i, k ? "mit " : "ohne", w->bot[0].ctr.pq_shift,
                   w->bot[0].ctr.pq_at, w->bot[0].ctr.pq_n, w->vt[0].dmg_dealt, tog, (double)w->bot[0].ctr.pq_dist / bmax((double)w->bot[0].ctr.pq_n, 1.0));
            free(w);
            free(m);
        }
    }
}

/* Labor (nur auf Zuruf, "x74ab"): Ersatzwelt-A/B auf der S54-Deckungskarte, 3 gegen 3 je Stufe, Seite A ohne Stellung halten (BOT_F_POSKEEP aus),
 * Seiten je Gefecht getauscht; S74_N Gefechte je Stufe (Standard 120), S74_OFF Merkmale der Seite A aus (hex, Standard beide) */
static void x74_ab(void)
{
    static const char *nm[4] = { "Rekrut", "Veteran", "Ass", "Godlike" };
    int n = getenv("S74_N") ? atoi(getenv("S74_N")) : 120, lvl, seed;
    uint32_t off = getenv("S74_OFF") ? (uint32_t)strtoul(getenv("S74_OFF"), 0, 16) : (BOT_F_POSKEEP | BOT_F_POSHYST);
    bot_map *m = s54_map(54);
    for (lvl = 1; lvl <= 3; lvl++) {
        s54_res r;
        memset(&r, 0, sizeof r);
        for (seed = 0; seed < n; seed++) s54_fight(&r, m, 3, lvl, lvl, off, 0u, seed);
        printf("  x74ab %s: ohne:mit Siege %d:%d, Abschuesse %d:%d, Treffer erhalten %d:%d\n", nm[lvl], r.won, r.lost, r.kills[0], r.kills[1], r.hits_in[0],
               r.hits_in[1]);
    }
    free(m);
}
