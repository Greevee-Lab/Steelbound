/* bot_scen699.h - W699 BOT-FIGHT: Szenarien 35-37 des Selbsttests (in bot_selftest.c eingebunden).
 * S39 Armgesetz und Hebel-Vorsteuerung (gegen loc_aim_law.h als Spielreferenz), S40 Feuerfreigabe im Toleranzkegel,
 * S41 Mittelfeld-Vorruecken (Erstkontakt auf dem Weg der Gegner statt an der naechsten Basis). */
#include "loc_aim_law.h"

/* ------------------------------------------------------------------ W699 Szenario 35: Armgesetz + Vorsteuerung */
static void s39_arm_law(void)
{
    /* Spiel (W376, loc_aim_law.h): Arm naehert sich quadratisch (Schritt d * |d| * 0,2387, hoechstens 0,0349 rad/Tick). Der alte Bot
     * stellte den Hebel aufs Soll: Ablage 0,1 rad baut sich erst in ~19 s ab, ein drehender Rumpf zieht den Arm weit hinterher. */
    const double PU = -0.0163625, PY = 0.0061359, GX = 0.23873241245746613, GY = 0.6366197466850281, RX = 0.0349, RY = 0.05235987901687622;
    int i, bad = 0, t, tv = -1, tn = -1, lev_ok = 1;
    double lag_v = 0.0, lag_n = 0.0;
    /* a) bot_arm_step = Spielgesetz (la_step) fuer zufaellige Arm-/Hebelwerte */
    for (i = 0; i < 2000; i++) {
        la_state_t g;
        uint8_t in[14];
        int hx = (int)(bot_rand(35u, i, 0, 1) % 255u) - 127, hy = (int)(bot_rand(35u, i, 0, 2) % 255u) - 127;
        double ax = (bot_rand01(35u, i, 0, 3) - 0.5) * 3.6, ay = (bot_rand01(35u, i, 0, 4) - 0.5) * 1.4;
        memset(&g, 0, sizeof(g));
        memset(in, 0, sizeof(in));
        g.ax = ax;
        g.ay = ay;
        g.arate = RX;
        in[10] = (uint8_t)(int8_t)hx;
        in[11] = (uint8_t)(int8_t)hy;
        la_step(&g, in);
        if (fabs(bot_arm_step(ax, hx, PU, GX, RX) - g.ax) > 2e-6 || fabs(bot_arm_step(ay, hy, PY, GY, RY) - g.ay) > 2e-6) bad++;
    }
    /* b) stehender Rumpf, Sprung 0,6 rad: Ticks bis |Ablage| < 0,005 (Vorsteuerung Ass gegen Hebel direkt aufs Soll) */
    {
        double av = 0.0, an = 0.0, want = 0.6;
        for (t = 0; t < 2000 && (tv < 0 || tn < 0); t++) {
            int h = bot_arm_lever(av + 0.85 * (want - av), av, PU, GX, RX, 127), hn = (int)(want / PU + (want / PU < 0 ? -0.5 : 0.5));
            if (h < -127 || h > 127) lev_ok = 0;
            av = bot_arm_step(av, h, PU, GX, RX);
            an = bot_arm_step(an, hn, PU, GX, RX);
            if (tv < 0 && fabs(av - want) < 0.005) tv = t + 1;
            if (tn < 0 && fabs(an - want) < 0.005) tn = t + 1;
        }
    }
    /* c) Rumpf dreht 0,02 rad/Tick, Ziel fest in der Welt: Ablage nach 60 Ticks (Arm relativ zum Rumpf, Rumpfdrehung vorhergesagt) */
    {
        double hull = 0.0, av = 0.0, an = 0.0, tgt = 0.3, w = 0.02;
        for (t = 0; t < 60; t++) {
            double hn = hull + w, want = tgt - hn;
            int h = bot_arm_lever(av + 0.85 * (want - av), av, PU, GX, RX, 127);
            int hd = (int)((tgt - hull) / PU + ((tgt - hull) / PU < 0 ? -0.5 : 0.5));
            av = bot_arm_step(av, h, PU, GX, RX);
            an = bot_arm_step(an, hd, PU, GX, RX);
            hull = hn;
        }
        lag_v = fabs(hull + av - tgt);
        lag_n = fabs(hull + an - tgt);
    }
    printf("  S39 Armgesetz: %d Abweichungen gegen loc_aim_law; Sprung 0,6 rad auf 0,005: Vorsteuerung %d Ticks, Hebel direkt %d Ticks; "
           "Rumpf dreht 0,02 rad/Tick: Ablage %.4f gegen %.4f rad\n", bad, tv, tn, lag_v, lag_n);
    CHECK(bad == 0, "S39 Armgesetz weicht vom Spielgesetz ab (%d)", bad);
    CHECK(lev_ok && tv > 0 && tv <= 30 && (tn < 0 || tn > 4 * tv), "S39 Vorsteuerung Sprung: %d Ticks (direkt %d)", tv, tn);
    CHECK(lag_v < 0.006 && lag_n > 0.1, "S39 Vorsteuerung bei drehendem Rumpf: Ablage %.4f (direkt %.4f)", lag_v, lag_n);
}

/* ------------------------------------------------------------------ W699 Szenario 36: Feuerfreigabe im Toleranzkegel */
static void s40_fire_cone(void)
{
    /* Querfahrendes Ziel (10 m/s) auf 350 m, Kanone, voller Bestand: der Arm steht nach der Reaktionszeit in wenigen Ticks im Kegel,
     * der Bot schiesst bald und oft (W696 L20: Haltegrund "arm" 15-19 Tsd. Ticks, Muni-Rest 95-97 %). Gemessen: erster Schuss nach
     * der Reaktionszeit, Schuesse in 20 s, mittlere Arm-Ablage beim Abzug. */
    bot_map *m = new_map();
    int prof, ok = 1;
    bot_mission_init(m, 36);
    for (prof = 1; prof <= 2; prof++) {
        sim_world *w = new_world(m, 3600u + prof, 600.0);
        int t, first = -1, shots0, nfire = 0;
        double esum = 0.0, react = P(prof)->reaction_s;
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof), 0.0, -350.0, 0.0);
        sim_add(w, 5, 1, ST_HEAVY, SIM_CTL_LINE, 0, -150.0, 0.0, 1.57);
        w->vt[5].script_param = 1.0;
        w->vt[5].script_speed = 10.0;
        sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
        sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
        w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
        w->vt[5].hp = w->vt[5].hp_max = 1e9;
        w->vt[0].hp = w->vt[0].hp_max = 1e9;
        for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w); /* Startsequenz abwarten (SP_RUN) */
        shots0 = w->vt[0].shots;
        for (t = 0; t < 20 * 20; t++) {
            int before = w->vt[0].shots;
            sim_step(w);
            if (w->vt[0].shots > before) {
                double ay = w->vt[0].yaw + w->vt[0].arm_rel, b = bot_atan2(w->vt[5].x - w->vt[0].x, w->vt[5].z - w->vt[0].z);
                if (first < 0) first = t;
                esum += fabs(bot_wrap(ay - b));
                nfire++;
            }
        }
        printf("  S40 %s: erster Schuss %.1f s nach dem Start (Reaktion %.2f s), %d Schuss in 20 s, Arm-Ablage beim Abzug %.4f rad\n",
               P(prof)->name, first * 0.05, react, w->vt[0].shots - shots0, nfire ? esum / nfire : -1.0);
        if (first < 0 || first * 0.05 > react + 3.0 || w->vt[0].shots - shots0 < 5 || esum / (nfire > 0 ? nfire : 1) > 0.03) ok = 0;
        free(w);
    }
    CHECK(ok, "S40 Feuerfreigabe im Kegel");
    free(m);
}

/* ------------------------------------------------------------------ W699 Szenario 37: Mittelfeld-Vorruecken */
static void s41_front(void)
{
    /* Conquest wie Mission 0: Heimatbasen diagonal (4,5 km), zwei neutrale Seitenbasen nahe den Heimatbasen. Vorher fuhr die Haelfte der
     * Bots zur naechsten Seitenbasis (Basenkette), Erstkontakt im Spiel nach ~130 s. Erwartet: alle Bots ruecken ins Mittelfeld vor,
     * der Erstkontakt liegt nahe der Mitte der Achse und vor dem Erreichen einer Seitenbasis. */
    bot_map *m = new_map();
    int seed, ok = 1;
    double fsum = 0.0, tsum = 0.0;
    bot_mission_init(m, 37);
    for (seed = 0; seed < 2; seed++) {
        sim_world *w = new_world(m, 3700u + seed, 600.0);
        int t, i, first = -1, side_base = 0;
        double tmid = -1.0;
        w->mode = BOT_MODE_CONQUEST;
        w->n_bases = 4;
        for (i = 0; i < 4; i++) { w->base[i].pos.y = 0.0; w->base[i].radius = 40.0; }
        w->base[0].pos.x = -1600.0; w->base[0].pos.z = -1500.0; w->base[0].owner = 0;
        w->base[1].pos.x = 1600.0; w->base[1].pos.z = 1500.0; w->base[1].owner = 1;
        w->base[2].pos.x = 1100.0; w->base[2].pos.z = -1700.0; w->base[2].owner = -1;
        w->base[3].pos.x = -1100.0; w->base[3].pos.z = 1700.0; w->base[3].owner = -1;
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), -1600.0, -1450.0 + 30.0 * seed, 0.0);
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), -1550.0, -1500.0, 0.0);
        sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_BOT, P(1), 1600.0, 1450.0, 3.14);
        sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_BOT, P(2), 1550.0, 1500.0 - 30.0 * seed, 3.14);
        for (i = 0; i < 4; i++) {
            static const int who[4] = { 0, 1, 5, 6 };
            sim_loadout(w, who[i], SW_CANNON, -1, -1, -1);
            w->vt[who[i]].hp = w->vt[who[i]].hp_max = 1e9;
        }
        for (t = 0; t < 20 * 200 && first < 0; t++) {
            int a, b;
            sim_step(w);
            for (a = 0; a < 2; a++) {
                for (i = 2; i < 4; i++)
                    if (sqrt((w->vt[a].x - w->base[i].pos.x) * (w->vt[a].x - w->base[i].pos.x) + (w->vt[a].z - w->base[i].pos.z) * (w->vt[a].z - w->base[i].pos.z)) < 120.0)
                        side_base = 1;
                for (b = 5; b < 7; b++)
                    if (first < 0 && vdist(w, a, b) <= m->weapon[SW_CANNON].r_max && sim_los(w, a, b)) {
                        double mx = 0.5 * (w->vt[a].x + w->vt[b].x), mz = 0.5 * (w->vt[a].z + w->vt[b].z);
                        first = t;
                        tmid = ((mx + 1600.0) * 3200.0 + (mz + 1500.0) * 3000.0) / (3200.0 * 3200.0 + 3000.0 * 3000.0);
                    }
            }
        }
        printf("  S41 Mittelfeld Lauf %d: Erstkontakt nach %.1f s bei %.0f %% der Achse, Seitenbasis vorher %s, front %u/%u Ticks\n", seed,
               first * 0.05, 100.0 * tmid, side_base ? "ja" : "nein", w->bot[0].ctr.front_ticks, w->bot[5].ctr.front_ticks);
        fsum += first >= 0 ? first * 0.05 : 999.0;
        tsum += tmid;
        if (first < 0 || side_base || fabs(tmid - 0.5) > 0.2 || !w->bot[0].ctr.front_ticks || !w->bot[5].ctr.front_ticks) ok = 0;
        free(w);
    }
    CHECK(ok, "S41 Mittelfeld-Vorruecken: Erstkontakt %.1f s bei %.0f %% der Achse", fsum / 2.0, 50.0 * tsum);
    free(m);
}
