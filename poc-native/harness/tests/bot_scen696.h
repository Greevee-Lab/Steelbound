/* bot_scen696.h - W696 BOT-CORE: Szenarien 29-31 des Selbsttests (in bot_selftest.c eingebunden; Ersatzwelt).
 * S29 Kontakt halten (gleich starke Gegner kaempfen statt ausser Reichweite zu warten), S30 kein Pendeln/Drehen zwischen zwei
 * gleich weiten Zielen, S31 Gefechtsbewegung (Veteran faehrt in Reichweite, Rekrut steht), S32 ummauerter Hof und S33 Gasse mit
 * stehendem Verbuendeten (W697-Fahrtest Fall 1/2). */

/* ------------------------------------------------------------------ W696 Szenario 29: Kontakt halten */
static void s29_contact(void)
{
    /* Spiel (Lauf B0av): Gefechtsmodell 0,95 x out - 1 x in -> bei gleich starken Gegnern war jede Stellung in Reichweite negativ, die
     * Bots hielten sich bei 1,5-3 x Reichweite auf (Kontakt 10-18 %). Erwartet: Erstkontakt bald, danach ueberwiegend in Reichweite. */
    bot_map *m = new_map();
    int seed, ok = 1;
    double fsum = 0.0, tsum = 0.0;
    bot_mission_init(m, 29);
    for (seed = 0; seed < 3; seed++) {
        sim_world *w = new_world(m, 2900u + seed, 600.0);
        double rmax = m->weapon[SW_CANNON].r_max;
        int t, first = -1, in = 0, after = 0;
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 0.0, -800.0, 0.0);
        sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_BOT, P(1), 60.0 * seed, 800.0, 3.14);
        sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
        sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
        w->vt[0].hp = w->vt[0].hp_max = 1e9;
        w->vt[5].hp = w->vt[5].hp_max = 1e9;
        for (t = 0; t < 20 * 120; t++) {
            int c;
            sim_step(w);
            c = vdist(w, 0, 5) <= rmax && sim_los(w, 0, 5);
            if (c && first < 0) first = t;
            if (first >= 0) { after++; in += c; }
        }
        fsum += first >= 0 ? first * 0.05 : 999.0;
        tsum += after ? (double)in / after : 0.0;
        if (first < 0 || first > 20 * 60 || !after || (double)in / after < 0.5) ok = 0;
        free(w);
    }
    printf("  S29 Kontakt halten (Veteran gegen Veteran, gleiche Waffe): Erstkontakt im Mittel nach %.1f s, danach in Reichweite %.0f %%\n",
           fsum / 3.0, 100.0 * tsum / 3.0);
    CHECK(ok, "S29 Kontakt halten: Erstkontakt %.1f s, Anteil %.2f", fsum / 3.0, tsum / 3.0);
    free(m);
}

/* ------------------------------------------------------------------ W696 Szenario 30: kein Pendeln zwischen zwei Zielen */
static void s30_no_pendulum(void)
{
    /* Zwei gleich weite, stehende Gegner links und rechts (ausser Reichweite): der Bot entscheidet sich und faehrt hin - kein Hin und
     * Her des Bewegungsziels, kaum Drehen auf der Stelle (Zaehler goal_osc, spin). */
    bot_map *m = new_map();
    sim_world *w;
    int t, prof, ok = 1;
    bot_mission_init(m, 30);
    for (prof = 1; prof <= 2; prof++) {
        w = new_world(m, 3000u + prof, 600.0);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof), 0.0, 0.0, 0.0);
        sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), -900.0, 0.0, 0.0);
        sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), 900.0, 0.0, 0.0);
        sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
        w->vt[5].hp = w->vt[5].hp_max = 1e9;
        w->vt[6].hp = w->vt[6].hp_max = 1e9;
        w->vt[0].hp = w->vt[0].hp_max = 1e9;
        for (t = 0; t < 20 * 60; t++) sim_step(w);
        printf("  S30 kein Pendeln (Profil %d): Zielspruenge zurueck %u, Drehen auf der Stelle %.1f s, Abstand zum naeheren Ziel %.0f m\n", prof,
               w->bot[0].ctr.goal_osc, w->bot[0].ctr.spin * 0.05, vdist(w, 0, 5) < vdist(w, 0, 6) ? vdist(w, 0, 5) : vdist(w, 0, 6));
        if (w->bot[0].ctr.goal_osc > 2 || w->bot[0].ctr.spin > 20 * 6 ||
            (vdist(w, 0, 5) < vdist(w, 0, 6) ? vdist(w, 0, 5) : vdist(w, 0, 6)) > 600.0)
            ok = 0;
        free(w);
    }
    CHECK(ok, "S30 Pendeln/Drehen");
    free(m);
}

/* ------------------------------------------------------------------ W696 Szenario 31: Gefechtsbewegung */
static void s31_combat_move(void)
{
    /* Ziel steht in Reichweite (300 m) und schiesst nicht: Veteran und Ass bleiben in Bewegung (vor/zurueck im Winkel), der Rekrut steht
     * (Stufenmerkmal). Gemessen: Anteil der Ticks mit Fahrt > 1,5 m/s nach 10 s und Zaehler weave. */
    bot_map *m = new_map();
    int prof, ok = 1;
    bot_mission_init(m, 31);
    for (prof = 0; prof <= 2; prof++) {
        sim_world *w = new_world(m, 3100u + prof, 600.0);
        int t, mv = 0, n = 0;
        double dsum = 0.0;
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof), 0.0, 0.0, 0.0);
        sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0.0, 300.0, 3.14);
        sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
        w->vt[0].hp = w->vt[0].hp_max = 1e9;
        w->vt[5].hp = w->vt[5].hp_max = 1e9;
        for (t = 0; t < 20 * 50; t++) {
            sim_step(w);
            if (t >= 20 * 10) { n++; mv += fabs(w->vt[0].speed) > 1.5; dsum += vdist(w, 0, 5); }
        }
        printf("  S31 Gefechtsbewegung (Profil %d): in Fahrt %.0f %% der Zeit, weave %u Ticks, mittlerer Abstand %.0f m\n", prof,
               100.0 * mv / n, w->bot[0].ctr.weave, dsum / n);
        if (prof == 0 && w->bot[0].ctr.weave != 0) ok = 0;
        if (prof >= 1 && (mv < n / 2 || w->bot[0].ctr.weave < 200u)) ok = 0;
        if (dsum / n > m->weapon[SW_CANNON].r_max) ok = 0; /* in Reichweite bleiben */
        free(w);
    }
    CHECK(ok, "S31 Gefechtsbewegung");
    free(m);
}

/* ------------------------------------------------------------------ W696 Szenario 32: ummauerter Hof (W697 Fall 1) */
static void s32_courtyard(void)
{
    /* W697-Fahrtest Karte 20 (Mission 5, ummauertes Labyrinth, Start Seite 0 bei 6867/3340): drei Bots hingen Rumpf an Rumpf bis
     * Tick ~5300 (Ausruecken 250-446 s). Nachbau: Hof 120 x 100 m (Waende 10 m stark), offen nach Sueden, drei VTs im 15-m-Abstand mit der Nase zur
     * Rueckwand, Ziel 800 m hinter ihnen - alle muessen wenden und durch die Oeffnung. */
    int variant, ok = 1;
    for (variant = 0; variant < 2; variant++) {
        bot_map *m = new_map();
        sim_world *w;
        int t, k, out_t = -1, stuck = 0;
        double spin = 0.0;
        sim_map_building(m, -65.0, 15.0, 5.0, 55.0, 0.0, 20.0);  /* Westwand (10 m stark: Zellmitten des 10-m-Rasters) */
        sim_map_building(m, 65.0, 15.0, 5.0, 55.0, 0.0, 20.0);   /* Ostwand */
        sim_map_building(m, 0.0, 65.0, 70.0, 5.0, 0.0, 20.0);    /* Rueckwand (Norden) */
        if (variant) { /* enges Tor: Suedwand mit 40-m-Oeffnung */
            sim_map_building(m, -45.0, -35.0, 20.0, 5.0, 0.0, 20.0);
            sim_map_building(m, 45.0, -35.0, 20.0, 5.0, 0.0, 20.0);
        }
        sim_occ_from_buildings(m);
        bot_mission_init(m, 32);
        w = new_world(m, 3200u + variant, 600.0);
        w->mode = BOT_MODE_CONQUEST;
        w->n_bases = 1;
        w->base[0].pos.x = 0.0; w->base[0].pos.z = -800.0; w->base[0].pos.y = 0.0;
        w->base[0].radius = 40.0; w->base[0].owner = -1;
        for (k = 0; k < 3; k++) sim_add(w, k, 0, k == 1 ? ST_HEAVY : ST_MEDIUM, SIM_CTL_BOT, P(2), -15.0 + 15.0 * k, 20.0, 0.0);
        for (t = 0; t < 20 * 120; t++) {
            int all = 1;
            sim_step(w);
            if (getenv("S32_TRACE") && variant == atoi(getenv("S32_TRACE")) && t % 10 == 0)
                for (k = 0; k < 3; k++)
                    printf("    t=%3d B%d pos=(%.0f,%.0f) gier=%.2f v=%.1f fine=%d/%d fest=%d haengen=%u ausw=%d park=%d\n", t / 20, k, w->vt[k].x, w->vt[k].z,
                           w->vt[k].yaw, w->vt[k].speed, w->bot[k].fine_i, w->bot[k].fine_n, w->bot[k].unstuck_phase, w->bot[k].ctr.stuck,
                           w->bot[k].avoid_side, w->bot[k].park_since);
            for (k = 0; k < 3; k++)
                if (w->vt[k].z > -120.0) all = 0;
            if (all) { out_t = t; break; }
        }
        for (k = 0; k < 3; k++) { stuck += (int)w->bot[k].ctr.stuck; spin += w->bot[k].ctr.spin * 0.05 / 3.0; }
        printf("  S32 ummauerter Hof Variante %d (%s): alle 3 draussen (120 m) nach %.1f s, haengen gesamt %d, Drehen im Stand %.1f s je Bot\n",
               variant, variant ? "Tor 40 m" : "offen", out_t * 0.05, stuck, spin);
        if (out_t < 0 || out_t > 20 * 60 || stuck > 3) ok = 0;
        free(w);
        free(m);
    }
    CHECK(ok, "S32 ummauerter Hof");
}

/* ------------------------------------------------------------------ W696 Szenario 33: Gasse mit stehendem Verbuendeten (W697 Fall 2) */
static void s33_lane_ally(void)
{
    /* W697 "Wenden" (Drehhebel voll, < 1,5 m je 40 Ticks; Lauf M5a: Ausweichseite wechselte, der VT drehte je 5-7 s im Stand zur
     * anderen Seite). Nachbau: Gasse 44 m breit, ein Verbuendeter steht seitlich versetzt darin; der Bot faehrt vorbei, ohne lange im
     * Stand zu drehen und ohne Hin und Her der Ausweichseite. */
    int prof, ok = 1;
    for (prof = 1; prof <= 2; prof++) {
        bot_map *m = new_map();
        sim_world *w;
        int t, arrive = -1;
        sim_map_building(m, -24.0, 250.0, 2.0, 300.0, 0.0, 20.0);
        sim_map_building(m, 24.0, 250.0, 2.0, 300.0, 0.0, 20.0);
        sim_occ_from_buildings(m);
        bot_mission_init(m, 33);
        w = new_world(m, 3300u + prof, 600.0);
        w->mode = BOT_MODE_CONQUEST;
        w->n_bases = 1;
        w->base[0].pos.x = 0.0; w->base[0].pos.z = 520.0; w->base[0].pos.y = 0.0;
        w->base[0].radius = 30.0; w->base[0].owner = -1;
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof), -4.0, 0.0, 0.0);
        sim_add(w, 1, 0, ST_HEAVY, SIM_CTL_IDLE, P(1), 8.0, 120.0, 0.3);
        for (t = 0; t < 20 * 120; t++) {
            sim_step(w);
            if (getenv("S33_TRACE") && prof == atoi(getenv("S33_TRACE")) && t % 20 == 0)
                printf("    t=%3d pos=(%.0f,%.0f) gier=%.2f v=%.1f fine=%d/%d fest=%d haengen=%u wp=(%d,%d) ausw=%d ziel=(%.0f,%.0f) ftgt=(%.0f,%.0f) int=%d\n", t / 20, w->vt[0].x, w->vt[0].z, w->vt[0].yaw,
                       w->vt[0].speed, w->bot[0].fine_i, w->bot[0].fine_n, w->bot[0].unstuck_phase, w->bot[0].ctr.stuck,
                       w->bot[0].fine_n ? w->bot[0].fine_wp[w->bot[0].fine_i < w->bot[0].fine_n ? w->bot[0].fine_i : 0][0] : 0,
                       w->bot[0].fine_n ? w->bot[0].fine_wp[w->bot[0].fine_i < w->bot[0].fine_n ? w->bot[0].fine_i : 0][1] : 0, w->bot[0].avoid_side, w->bot[0].goal.x, w->bot[0].goal.z, w->bot[0].fine_tgt.x, w->bot[0].fine_tgt.z, w->bot[0].intent);
            if (w->vt[0].z > 490.0) { arrive = t; break; }
        }
        printf("  S33 Gasse mit stehendem Verbuendeten (Profil %d): Ziel nach %.1f s, Drehen im Stand %.1f s, haengen %u, Zielspruenge %u\n", prof,
               arrive * 0.05, w->bot[0].ctr.spin * 0.05, w->bot[0].ctr.stuck, w->bot[0].ctr.goal_osc);
        if (arrive < 0 || arrive > 20 * 60 || w->bot[0].ctr.spin > 20 * 5 || w->bot[0].ctr.stuck > 1) ok = 0;
        free(w);
        free(m);
    }
    CHECK(ok, "S33 Gasse mit Verbuendetem");
}

/* ------------------------------------------------------------------ W696 Szenario 34: Tunnel im Fels (Karten ohne Gelaende) */
static void s34_rock_tunnel(void)
{
    /* W697-Fahrtest Missionen 11/15/17 (Tunnelkarten): ein 20-m-Tunnel belegt ~60-67 % eines Grobfelds; das Grobraster sperrte
     * Felder ab 60 % Belegung -> das ganze Tunnelnetz war dicht (weg=0/0), die Bots fanden sich nie. Nachbau: Fels ringsum, Tunnel
     * 40 m breit nach Norden und dann nach Osten, Ziel am Ende (Weg ~2,2 km). Grob gesperrt nur, wenn kein VT hindurchpasst.
     * 40 m statt 20-25 m: der Ersatz-VT hat 7 m Radius (Spiel: halbe Breite ~4 m) und braucht den Platz fuer den 90-Grad-Knick. */
    bot_map *m = new_map();
    sim_world *w;
    int t, arrive = -1, ok;
    /* Tunnel x -20..20 (z -50..1020), dann z 980..1020 (x -20..1300); Mittellinien auf Grobfeld-Grenzen (Zone -2000, 50 m): je Feld nur
     * 20 m Tunnel, 60 % belegt (wie 20-25 m im 62,5-m-Feld des Spiels); Ziel 1,6 km entfernt, ausserhalb des 640-m-Feinfensters */
    sim_map_building(m, -170.0, 425.0, 150.0, 775.0, 0.0, 30.0);   /* Fels West */
    sim_map_building(m, 660.0, 315.0, 640.0, 665.0, 0.0, 30.0);    /* Fels zwischen den Tunnelarmen */
    sim_map_building(m, 542.5, 1110.0, 857.5, 90.0, 0.0, 30.0);    /* Fels Nord */
    sim_map_building(m, 542.5, -200.0, 857.5, 150.0, 0.0, 30.0);   /* Fels Sued: Tunnel endet hinter dem Start */
    sim_map_building(m, 1350.0, 425.0, 50.0, 775.0, 0.0, 30.0);    /* Fels Ost: Tunnelende */
    sim_occ_from_buildings(m);
    bot_mission_init(m, 34);
    w = new_world(m, 3400u, 600.0);
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = 1250.0; w->base[0].pos.z = 1000.0; w->base[0].pos.y = 0.0;
    w->base[0].radius = 30.0; w->base[0].owner = -1;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), 0.0, 0.0, 0.0);
    for (t = 0; t < 20 * 300; t++) {
        sim_step(w);
        if (getenv("S34_TRACE") && t % 20 == 0)
            printf("    t=%3d pos=(%.0f,%.0f) gier=%.2f v=%.1f weg=%d/%d fine=%d/%d fest=%d ftgt=(%.0f,%.0f) wp=(%d,%d) soll=%.2f/%.1f ausw=%d\n",
                   t / 20, w->vt[0].x, w->vt[0].z, w->vt[0].yaw, w->vt[0].speed, w->bot[0].path_i, w->bot[0].path_n, w->bot[0].fine_i,
                   w->bot[0].fine_n, w->bot[0].unstuck_phase, w->bot[0].fine_tgt.x, w->bot[0].fine_tgt.z,
                   w->bot[0].fine_n ? w->bot[0].fine_wp[0][0] : 0, w->bot[0].fine_n ? w->bot[0].fine_wp[0][1] : 0, w->bot[0].dbg_head,
                   w->bot[0].dbg_speed, w->bot[0].avoid_side);
        if (w->vt[0].x > 1200.0) { arrive = t; break; }
    }
    printf("  S34 Tunnel im Fels (40 m, Knick, 2,2 km): Ziel nach %.1f s, haengen %u, Drehen im Stand %.1f s\n", arrive * 0.05, w->bot[0].ctr.stuck,
           w->bot[0].ctr.spin * 0.05);
    /* vorher (Feldmitten als Wegpunkte, Sperre ab 60 % Belegung): nie angekommen, haengen 17; der 90-Grad-Knick kostet weiter ~80 s
     * (haengen 5, Ersatz-VT 7 m Radius bei voller Fahrt) - Feinarbeit in Kurven offen */
    ok = arrive >= 0 && w->bot[0].ctr.stuck <= 6;
    CHECK(ok, "S34 Tunnel im Fels");
    free(w);
    free(m);
}
