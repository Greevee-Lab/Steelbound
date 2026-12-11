/* bot_scen810.h - W810 BOT-RANGE: Kampfentfernung nach Waffe (S75, LOC_BOT_AI §41; Ersatzwelt, erfundene Werte).
 *  Bot 0 (Godlike-Kopie mit w_range 1 bzw. 0) gegen ein Ziel (Turm) mit eigener Waffe, Zaehler rg_* und mittlerer Abstand in der zweiten Haelfte.
 *  A. Kurze Waffe (MG 400 m) gegen eine weite (Kanone 1200 m): kein Fall des Bausteins - heran wie bisher, Satz-Hash gleich wie ohne.
 *  B. Weite Waffe (Kanone 800 m) gegen eine kurze (MP 350 m): Abstand ausserhalb seiner Reichweite.
 *  C. Lenkrakete + Kanone gegen ein Ziel, das ich Chaff werfen sah: Wunschentfernung auf Kanonenweite statt Raketenweite.
 *     Gegenprobe: Chaff, den nur ein Verbuendeter sah (Ziel hinter einem Gebaeude), aendert nichts (Satz-Hash gleich wie ohne Chaff).
 *  D. Dosierung je Stufe: w_range 0 in allen Stufen (im Spiel ohne belegten Gewinn, LOC_BOT_AI §41), Staerkeregler an den Stufenpunkten = Profil.
 *  A-C und E pruefen die Mechanik mit einer Godlike-Kopie (w_range 1 bzw. 0).
 *  E. Determinismus mit Wunschentfernung: zwei Laeufe + Rueckspielen eines Schnappschusses gleich. */
#pragma once
#include "bot/bot_internal.h"

static bot_profile s75_prof(double wr)
{
    bot_profile p = *P(BOT_PROFILE_GODLIKE);
    p.w_range = wr;
    return p;
}

typedef struct { uint32_t hash, rg_n, gm; double dmean, want, dmg, taken; int shots; } s75_res;

/* Bot 0 (Waffen w0 / Neben ws) bei (0, 0) gegen Turm 5 (Waffe e0) bei (0, d0); chaff 1 = das Ziel zeigt die ersten 120 Ticks der Messung eine
 * Chaff-Wolke, wall 1 = Gebaeude zwischen beiden und Verbuendeter 1 (Kanone, Turm) mit Sicht aufs Ziel */
static s75_res s75_run(const bot_profile *pr, int w0, int ws, int e0, double d0, int chaff, int wall, int ticks)
{
    bot_map *m = new_map();
    sim_world *w;
    s75_res r;
    int t, n = 0;
    memset(&r, 0, sizeof r);
    if (wall) {
        sim_map_building(m, 0.0, 0.45 * d0, 80.0, 15.0, 0.0, 30.0);
        sim_occ_from_buildings(m);
    }
    bot_mission_init(m, 75);
    w = new_world(m, 7510u, 600.0);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, pr, 0.0, 0.0, 0.0);
    sim_loadout(w, 0, w0, -1, ws, -1);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_TURRET, P(1), 0.0, d0, BOT_PI);
    sim_loadout(w, 5, e0, -1, -1, -1);
    w->vt[5].script_param = 1.0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    if (wall) {
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_TURRET, P(1), 500.0, 0.45 * d0, 0.0);
        sim_loadout(w, 1, SW_CANNON, -1, -1, -1);
        w->vt[1].hp = w->vt[1].hp_max = 1e9;
        w->vt[1].slot[0].mag = w->vt[1].slot[0].reserve = 0;
    }
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    for (t = 0; t < ticks; t++) {
        if (chaff && t < 120) w->vt[5].chaff_t = 40;
        sim_step(w);
        if (t >= ticks / 2) { r.dmean += vdist(w, 0, 5); n++; }
    }
    r.dmean /= bmax(n, 1);
    r.rg_n = w->bot[0].ctr.rg_n;
    r.gm = w->bot[0].ctr.rg_gm;
    r.want = r.rg_n ? (double)w->bot[0].ctr.rg_sum / r.rg_n : 0.0;
    r.dmg = w->vt[0].dmg_dealt;
    r.taken = w->vt[0].dmg_taken;
    r.shots = w->vt[0].shots;
    r.hash = w->hash;
    free(w);
    free(m);
    return r;
}

static void s75_range(void)
{
    static const char *nm[4] = { "Rekrut", "Veteran", "Ass", "Godlike" };
    bot_profile on = s75_prof(1.0), off = s75_prof(0.0);
    printf("S75 Kampfentfernung nach Waffe (W810)\n");
    { /* A. kurze Waffe gegen weite: heran, nicht naeher als noetig */
        s75_res a = s75_run(&on, SW_MG, -1, SW_LONG, 900.0, 0, 0, 20 * 60), b = s75_run(&off, SW_MG, -1, SW_LONG, 900.0, 0, 0, 20 * 60);
        printf("  S75A MG gegen Kanone 1200 m (Start 900 m): Wunsch %.0f m (%u Takte), Abstand zweite Haelfte mit/ohne %.0f / %.0f m, Schuss %d / %d\n",
               a.want, a.rg_n, a.dmean, b.dmean, a.shots, b.shots);
        CHECK(a.rg_n == 0 && a.hash == b.hash && a.dmean < 400.0, "S75A kurze Waffe ohne Chaff-Fall: heran wie bisher, bitgleich (%08X / %08X)", a.hash, b.hash);
    }
    { /* B. weite Waffe gegen kurze: Abstand */
        s75_res a = s75_run(&on, SW_CANNON, -1, SW_SUBMG, 900.0, 0, 0, 20 * 60), b = s75_run(&off, SW_CANNON, -1, SW_SUBMG, 900.0, 0, 0, 20 * 60);
        printf("  S75B Kanone 800 m gegen MP 350 m (Start 900 m): Wunsch %.0f m, Abstand zweite Haelfte mit/ohne %.0f / %.0f m, erlitten %.0f / %.0f\n",
               a.want, a.dmean, b.dmean, a.taken, b.taken);
        CHECK(a.want > 350.0 && a.dmean > b.dmean + 50.0, "S75B weite Waffe haelt Abstand ausserhalb der MP-Reichweite (Wunsch %.0f, Abstand %.0f / %.0f m)", a.want,
              a.dmean, b.dmean);
    }
    { /* C. Lenkrakete + Kanone gegen Chaff */
        s75_res a = s75_run(&on, SW_CANNON, SW_MISSILE, SW_CANNON, 1100.0, 1, 0, 20 * 60);
        s75_res b = s75_run(&on, SW_CANNON, SW_MISSILE, SW_CANNON, 1100.0, 0, 0, 20 * 60);
        s75_res c0 = s75_run(&off, SW_CANNON, SW_MISSILE, SW_CANNON, 1100.0, 1, 0, 20 * 60);
        s75_res g1 = s75_run(&on, SW_CANNON, SW_MISSILE, SW_CANNON, 1100.0, 1, 1, 20 * 60);
        s75_res g0 = s75_run(&on, SW_CANNON, SW_MISSILE, SW_CANNON, 1100.0, 0, 1, 20 * 60);
        printf("  S75C Rakete+Kanone gegen Kanone (1100 m): Wunsch mit/ohne gesehenen Chaff %.0f / %.0f m (Lenkwaffe gegen Chaff %u Takte), Abstand %.0f / %.0f m;"
               " ohne Merkmal mit Chaff %.0f m\n", a.want, b.want, a.gm, a.dmean, b.dmean, c0.dmean);
        printf("  S75C Gegenprobe Chaff nur vom Verbuendeten gesehen: Satz-Hash %08X / ohne Chaff %08X, Lenkwaffe gegen Chaff %u Takte\n", g1.hash, g0.hash, g1.gm);
        CHECK(a.gm > 0 && a.dmean < b.dmean - 200.0 && fabs(c0.dmean - b.dmean) < 50.0, "S75C gegen Chaff auf Kanonenweite (Wunsch %.0f / %.0f, Abstand %.0f / %.0f m)",
              a.want, b.want, a.dmean, b.dmean);
        CHECK(g1.hash == g0.hash && g1.gm == 0, "S75C Gegenprobe: ungesehener Chaff aendert nichts (%08X / %08X)", g1.hash, g0.hash);
    }
    { /* D. Dosierung je Stufe */
        int lvl, ok = 1;
        for (lvl = 0; lvl < 4; lvl++) {
            bot_profile pw;
            printf("  S75D %s: w_range %.2f, wirksam %.2f\n", nm[lvl], P(lvl)->w_range, bot_range_use(P(lvl)));
            bot_profile_power(bot_power_of_level(lvl), &pw);
            ok &= pw.w_range == P(lvl)->w_range;
        }
        CHECK(bot_range_use(P(0)) == 0.0 && bot_range_use(P(1)) == 0.0 && bot_range_use(P(2)) == 0.0 && bot_range_use(P(3)) == 0.0,
              "S75D keine Stufe nutzt die Kampfentfernung (im Spiel ohne belegten Gewinn, LOC_BOT_AI §41)");
        CHECK(ok, "S75D Staerkeregler an den Stufenpunkten = Profil");
    }
    { /* E. Determinismus */
        bot_map *m = new_map();
        sim_world *a, *b, *snap;
        uint32_t h1, h2, h3;
        int t, i, k;
        sim_map_building(m, 0.0, 300.0, 60.0, 30.0, 0.3, 30.0);
        sim_occ_from_buildings(m);
        bot_mission_init(m, 8100);
        a = new_world(m, 8100u, 600.0);
        b = new_world(m, 8100u, 600.0);
        snap = new_world(m, 1u, 600.0);
        for (k = 0; k < 2; k++) {
            sim_world *x = k ? b : a;
            for (i = 0; i < 3; i++) {
                static const int W0[3] = { SW_MG, SW_LONG, SW_CANNON }, WS[3] = { -1, -1, SW_MISSILE };
                sim_add(x, i, 0, ST_MEDIUM, SIM_CTL_BOT, &on, -200.0 + 200.0 * i, -200.0, 0.0);
                sim_loadout(x, i, W0[i], -1, WS[i], -1);
                sim_add(x, 5 + i, 1, ST_MEDIUM, SIM_CTL_BOT, i == 1 ? &off : &on, -200.0 + 200.0 * i, 900.0, BOT_PI);
                sim_loadout(x, 5 + i, W0[2 - i], -1, WS[2 - i], -1);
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
        printf("  S75E Determinismus: Satz-Hash %08X / %08X / %08X (2 Laeufe + Rueckspielen ab Tick 1200), Wunsch-Takte %u\n", h1, h2, h3,
               a->bot[0].ctr.rg_n + a->bot[1].ctr.rg_n + a->bot[2].ctr.rg_n);
        CHECK(h1 == h2 && h1 == h3, "S75E Determinismus mit Wunschentfernung (%08X/%08X/%08X)", h1, h2, h3);
        free(a);
        free(b);
        free(snap);
        free(m);
    }
}
