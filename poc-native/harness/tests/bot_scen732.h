/* bot_scen732.h - W732 BOT-DEPLOY (Nutzer 5.12.: schneller ausruecken, schneller in Kontakt): S60 Gangwahl auf dem Marsch und vor der
 * Kurve, Route direkter. Ersatzwelt mit dem LoC-Gangmodell (Endgeschwindigkeit je Gang 0,14/0,27/0,45/0,60/1,0 x v_max, 5. Gang zieht
 * unter 0,3 x v_max nicht - gear_lug) und erfundenen Karten. */

static void s60_loc_gears(bot_map *m, double up, double down)
{
    static const double g[7] = { -0.27, 0.0, 0.14, 0.27, 0.45, 0.60, 1.00 };
    memcpy(m->vm.gear_speed, g, sizeof g);
    m->vm.g5_up = up;
    m->vm.g5_down = down;
}

/* Marsch bergan (Rampe 0,15: im 4. Gang ~0,50 x v_max - ueber der LoC-Schwelle 0,48, unter der alten 0,55): Profil prof, Schwellen up/down; Weg in 100 s,
 * Anteil der Fahr-Ticks im 5. Gang, hoechster Gang, Ticks im 5. Gang unter 0,3 x v_max (Kriechen) */
typedef struct { double dist, g5, vmean; int gmax, lug; } s60_march;

static s60_march s60_march_run(int prof, double up, double down)
{
    bot_map *m = new_map();
    sim_world *w;
    s60_march r;
    int t, i, j, n = 0, n5 = 0;
    double vsum = 0.0, z0;
    memset(&r, 0, sizeof r);
    for (j = 0; j < m->hh; j++)
        for (i = 0; i < m->hw; i++) m->height[j * m->hw + i] = (float)(0.15 * (j * m->h_cell));
    s60_loc_gears(m, up, down);
    bot_mission_init(m, 57);
    w = new_world(m, 5700u + (uint32_t)prof, 600.0);
    w->gear_lug = 1;
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = 0.0; w->base[0].pos.z = 1900.0; w->base[0].pos.y = 0.0;
    w->base[0].radius = 40.0; w->base[0].owner = -1;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof), 0.0, -1700.0, 0.0);
    z0 = w->vt[0].z;
    for (t = 0; t < 20 * 100; t++) {
        int gear;
        sim_step(w);
        gear = bot_cmd_gear(&w->bot[0].last_cmd);
        if (w->bot[0].start_phase != 8 || w->bot[0].last_cmd.b[7] == 0) continue;
        if (gear > r.gmax) r.gmax = gear;
        if (gear == 5 && w->vt[0].speed < 0.3 * m->vt[ST_MEDIUM].v_max) r.lug++;
        if (t >= 20 * 15) { n++; n5 += gear == 5; vsum += w->vt[0].speed; }
    }
    r.dist = w->vt[0].z - z0;
    r.g5 = n ? (double)n5 / n : 0.0;
    r.vmean = n ? vsum / n : 0.0;
    free(w);
    free(m);
    return r;
}

/* Kurve: Gang 40 m breit (Gebaeude als Raster), 800 m nach Norden, 90 Grad nach Osten, 600 m; mittlerer VT (Drehrate 0,22 rad/s). Gang auf
 * der Geraden (100-500 m) gegen Gang und Tempo im Knick (30 m um den Knickpunkt), Haengen, Ankunft. */
typedef struct { int g_straight, g_knick, stuck, arrive; double v_knick, v_straight; } s60_curve;

static s60_curve s60_curve_run(void)
{
    bot_map *m = new_map();
    sim_world *w;
    s60_curve r;
    int t, ns = 0;
    memset(&r, 0, sizeof r);
    r.arrive = -1;
    r.g_knick = 9;
    r.v_knick = 1e9;
    sim_map_building(m, -25.0, 287.5, 5.0, 437.5, 0.0, 20.0);   /* Westwand, Innenseite x -20, z -150 bis 725 */
    sim_map_building(m, 25.0, 265.0, 5.0, 415.0, 0.0, 20.0);    /* Ostwand, Innenseite x 20, bis z 680 */
    sim_map_building(m, 315.0, 725.0, 345.0, 5.0, 0.0, 20.0);   /* Nordwand des Ostgangs, Innenseite z 720 */
    sim_map_building(m, 340.0, 675.0, 320.0, 5.0, 0.0, 20.0);   /* Suedwand des Ostgangs, Innenseite z 680 */
    sim_map_building(m, 0.0, -155.0, 30.0, 5.0, 0.0, 20.0);     /* Gang im Sueden zu */
    sim_occ_from_buildings(m);
    s60_loc_gears(m, BOT_LOC_G5_UP, BOT_LOC_G5_DOWN);
    bot_mission_init(m, 57);
    w = new_world(m, 5710u, 600.0);
    w->gear_lug = 1;
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = 600.0; w->base[0].pos.z = 700.0; w->base[0].pos.y = 0.0;
    w->base[0].radius = 20.0; w->base[0].owner = -1;
    m->vt[ST_MEDIUM].radius = 4.5; /* Rumpf wie im Spiel (W696, lay_map) */
    m->vt[ST_MEDIUM].half_w = 4.0;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), 0.0, -100.0, 0.0);
    for (t = 0; t < 20 * 150; t++) {
        int gear;
        double x, z;
        sim_step(w);
        x = w->vt[0].x;
        z = w->vt[0].z;
        gear = bot_cmd_gear(&w->bot[0].last_cmd);
        if (getenv("S60_TRACE") && t % 40 == 0)
            printf("    K t=%3d pos=(%.0f,%.0f) gier=%.2f v=%.1f gang=%d fein=%d/%d weg=%d/%d\n", t / 20, x, z, w->vt[0].yaw, w->vt[0].speed, gear,
                   w->bot[0].fine_i, w->bot[0].fine_n, w->bot[0].path_i, w->bot[0].path_n);
        if (z > 100.0 && z < 500.0 && fabs(x) < 20.0) {
            if (gear > r.g_straight) r.g_straight = gear;
            r.v_straight += w->vt[0].speed;
            ns++;
        }
        if (sqrt(x * x + (z - 700.0) * (z - 700.0)) < 30.0) {
            if (gear > 0 && gear < r.g_knick) r.g_knick = gear; /* niedrigster Vorwaertsgang und Tempo im Knick */
            if (w->vt[0].speed < r.v_knick) r.v_knick = w->vt[0].speed;
        }
        if (x > 560.0) { r.arrive = t; break; }
    }
    r.v_straight = ns ? r.v_straight / ns : 0.0;
    r.stuck = (int)w->bot[0].ctr.stuck;
    free(w);
    free(m);
    return r;
}

/* Route: freies Feld (Raster bekannt), Ziel 1600 m schraeg (25 Grad, nicht auf einer Rasterachse) bzw. dahinter ein See auf der Linie.
 * Weg/Luftlinie, geschnittene Grob-Wegpunkte, Ticks im Wasser, Ankunft. */
typedef struct { double ratio; unsigned cut; int wet, arrive; } s60_route;

static s60_route s60_route_run(int prof, int lake)
{
    bot_map *m = new_map();
    sim_world *w;
    s60_route r;
    int t;
    double gx = 1600.0 * bot_sin(0.436), gz = -800.0 + 1600.0 * bot_cos(0.436), px, pz, path = 0.0, line;
    memset(&r, 0, sizeof r);
    r.arrive = -1;
    if (lake) sim_map_lake(m, 0.5 * gx, 0.5 * (gz - 800.0), 220.0, 8.0);
    sim_occ_from_buildings(m);
    s60_loc_gears(m, BOT_LOC_G5_UP, BOT_LOC_G5_DOWN);
    bot_mission_init(m, 57);
    w = new_world(m, 5720u + (uint32_t)(prof * 2 + lake), 600.0);
    w->gear_lug = 1;
    w->water_gears = 1;
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = gx; w->base[0].pos.z = gz; w->base[0].pos.y = 0.0;
    w->base[0].radius = 30.0; w->base[0].owner = -1;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof), 0.0, -800.0, 0.436);
    px = w->vt[0].x;
    pz = w->vt[0].z;
    line = sqrt((gx - px) * (gx - px) + (gz - pz) * (gz - pz));
    for (t = 0; t < 20 * 200; t++) {
        sim_step(w);
        path += sqrt((w->vt[0].x - px) * (w->vt[0].x - px) + (w->vt[0].z - pz) * (w->vt[0].z - pz));
        px = w->vt[0].x;
        pz = w->vt[0].z;
        if (m->water_level - sim_ground(w, px, pz) > 0.5) r.wet++;
        if (getenv("S60_TRACE") && t % 100 == 0)
            printf("    t=%3d pos=(%.0f,%.0f) gier=%.2f v=%.1f weg=%d/%d int=%d ziel=(%.0f,%.0f) fein=%d/%d schnitt=%u\n", t / 20, px, pz, w->vt[0].yaw, w->vt[0].speed,
                   w->bot[0].path_i, w->bot[0].path_n, w->bot[0].intent, w->bot[0].goal.x, w->bot[0].goal.z, w->bot[0].fine_i, w->bot[0].fine_n, w->bot[0].ctr.path_cut);
        if (sqrt((gx - px) * (gx - px) + (gz - pz) * (gz - pz)) < 40.0) { r.arrive = t; break; }
    }
    r.ratio = path / (line - 40.0);
    r.cut = w->bot[0].ctr.path_cut;
    free(w);
    free(m);
    return r;
}

static void s60_deploy(void)
{
    s60_march an = s60_march_run(2, BOT_LOC_G5_UP, BOT_LOC_G5_DOWN), ao = s60_march_run(2, 0.55, 0.45), rk = s60_march_run(0, BOT_LOC_G5_UP, BOT_LOC_G5_DOWN);
    s60_curve cu = s60_curve_run();
    s60_route r0 = s60_route_run(2, 0), rr = s60_route_run(0, 0), rl = s60_route_run(2, 1), rkl = s60_route_run(0, 1);
    printf("  S60 Marsch bergan (Ass, 0,15): Schwelle 0,48/0,40 %.0f m in 100 s (5. Gang %.0f %%, Tempo %.1f m/s, Kriechen %d) gegen 0,55/0,45 %.0f m "
           "(5. Gang %.0f %%, %.1f m/s); Rekrut hoechster Gang %d (%.0f m)\n", an.dist, 100.0 * an.g5, an.vmean, an.lug, ao.dist, 100.0 * ao.g5,
           ao.vmean, rk.gmax, rk.dist);
    CHECK(an.g5 >= 0.6 && an.dist >= 1.2 * ao.dist && an.lug == 0, "S60 Marsch: 5. Gang %.2f, Weg %.0f gegen %.0f m, Kriechen %d", an.g5, an.dist,
          ao.dist, an.lug);
    CHECK(rk.gmax <= 3, "S60 Rekrut bleibt bis zum 3. Gang (hoechster %d)", rk.gmax);
    printf("  S60 Kurve (40-m-Gang, 90 Grad, mittlerer VT): Gerade Gang %d / %.1f m/s, Knick Gang %d / %.1f m/s (niedrigster), haengen %d, Ziel nach %.1f s\n",
           cu.g_straight, cu.v_straight, cu.g_knick, cu.v_knick, cu.stuck, cu.arrive * 0.05);
    CHECK(cu.g_straight >= 4 && cu.g_knick < cu.g_straight && cu.v_knick < 0.6 * cu.v_straight && cu.stuck == 0 && cu.arrive >= 0 && cu.arrive <= 20 * 120,
          "S60 Kurve: Gerade %d, Knick %d, haengen %d, Ziel %d", cu.g_straight, cu.g_knick, cu.stuck, cu.arrive);
    printf("  S60 Route 1600 m schraeg: Ass Weg/Luftlinie %.3f (geschnitten %u, Ziel %.1f s), Rekrut %.3f (geschnitten %u, %.1f s); "
           "See auf der Linie: Ass %.3f, %d Ticks im Wasser, Ziel %.1f s (Rekrut ohne Schneiden %d Ticks im Wasser)\n", r0.ratio, r0.cut,
           r0.arrive * 0.05, rr.ratio, rr.cut, rr.arrive * 0.05, rl.ratio, rl.wet, rl.arrive * 0.05, rkl.wet);
    CHECK(r0.arrive >= 0 && r0.cut > 0 && r0.ratio <= 1.03 && rr.cut == 0 && rr.ratio > r0.ratio,
          "S60 Route: Ass %.3f/%u, Rekrut %.3f/%u", r0.ratio, r0.cut, rr.ratio, rr.cut);
    CHECK(rl.arrive >= 0 && rl.wet <= rkl.wet + 20, "S60 Route am See: Ziel %d, Wasser %d Ticks (ohne Schneiden %d)", rl.arrive, rl.wet, rkl.wet);
}
