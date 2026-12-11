/* bot_scen734.h - W734 BOT-STARTUP (Spielerfeedback 6.12.: "the bots seem to move slow"): S61 Kolonnenstart und Schaltfolge nach Tempo.
 * Ersatzwelt mit dem LoC-Gangmodell (Spitze je Gang 0,14/0,27/0,45/0,60/1,0 x v_max) und gear_lug 2: der 5. Gang zieht unter 0,3 x v_max
 * nicht, der 3./4. erst ab der halben Spitze des kleineren Gangs (Anfahrprobe W734). */

/* A. Kolonne: fuenf VTs in einer Reihe (16 m Abstand, Blick nach -x, wie Mission 2 Seite 1), Ziel schraeg voraus (wie M2: ~18 Grad neben der
 * Kolonne). Variante 1: der vordere VT startet 4 s spaeter (Spiel: Cockpit-Start gestaffelt, TA2 Tick 700-795). Alle 120 m weg; laengster
 * Stand je VT nach dem Loslaufen; Rueckwaertsfahrt der hinteren VTs (Spur TA2: zurueck in die Kolonne, dann vorn und hinten versperrt). */
typedef struct { int out_t, stand_max, rev, stuck; } s61_col;

static s61_col s61_column_run(int variant)
{
    bot_map *m = new_map();
    sim_world *w;
    s61_col r;
    int t, k, stand[5] = { 0 }, out[5] = { 0 };
    memset(&r, 0, sizeof r);
    r.out_t = -1;
    bot_mission_init(m, 61);
    w = new_world(m, 6100u + (uint32_t)variant, 600.0);
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = -1500.0; w->base[0].pos.z = -500.0; w->base[0].pos.y = 0.0;
    w->base[0].radius = 40.0; w->base[0].owner = -1;
    for (k = 0; k < 5; k++) sim_add(w, k, 0, k % 2 ? ST_LIGHT : ST_MEDIUM, SIM_CTL_BOT, P(2 + (k & 1)), 16.0 * k, 0.0, -BOT_PI / 2.0);
    if (variant) w->vt[0].ctl = SIM_CTL_IDLE;
    for (t = 0; t < 20 * 90; t++) {
        int all = 1;
        if (variant && t == 80) w->vt[0].ctl = SIM_CTL_BOT;
        sim_step(w);
        for (k = 0; k < 5; k++) {
            double d = sqrt((w->vt[k].x - 16.0 * k) * (w->vt[k].x - 16.0 * k) + w->vt[k].z * w->vt[k].z);
            if (d >= 120.0) out[k] = 1;
            if (!out[k]) all = 0;
            if (out[k] || w->vt[k].ctl != SIM_CTL_BOT || w->bot[k].start_phase != 8) continue;
            if (fabs(w->vt[k].speed) < 0.5) { if (++stand[k] > r.stand_max) r.stand_max = stand[k]; }
            else stand[k] = 0;
            if (k > 0 && bot_cmd_gear(&w->vt[k].cmd) < 0) r.rev++;
        }
        if (all) { r.out_t = t; break; }
    }
    for (k = 0; k < 5; k++) r.stuck += (int)w->bot[k].ctr.stuck;
    free(w);
    free(m);
    return r;
}

/* B. Anfahren und Marsch auf flachem Feld (Ziel 3000 m voraus): Schaltfolge nach Tempo (stage 1) gegen Gang nach Fahrwunsch (0, W732).
 * vscale < 1: die echte Spitze liegt unter der Schaetzung v_max (VT 14/23: 4. Gang 23-27 m/s, 0,48 x v_max = 28 m/s). Weg in 60 s, Zeit bis
 * 0,5 x echte Spitze des 5. Gangs, hoechster Gang, Ticks im 5. Gang, Gangwechsel und Rueckschaltungen in den ersten 30 s. */
typedef struct { double dist; int t_half, gmax, g5, shifts, down; } s61_gear;

static s61_gear s61_gear_run(int prof, int stage, double vscale, int gait)
{
    bot_map *m = new_map();
    sim_world *w;
    s61_gear r;
    int t, last = 0;
    double z0, vtop;
    memset(&r, 0, sizeof r);
    r.t_half = -1;
    s60_loc_gears(m, BOT_LOC_G5_UP, BOT_LOC_G5_DOWN);
    m->vm.gear_stage = stage;
    bot_mission_init(m, 61);
    w = new_world(m, 6110u + (uint32_t)prof, 600.0);
    w->gear_lug = 2;
    w->vtop_scale = vscale;
    w->gait = gait;
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = 0.0; w->base[0].pos.z = 1500.0; w->base[0].pos.y = 0.0;
    w->base[0].radius = 40.0; w->base[0].owner = -1;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof), 0.0, -1500.0, 0.0);
    z0 = w->vt[0].z;
    vtop = m->vt[ST_MEDIUM].v_max * vscale;
    for (t = 0; t < 20 * 60; t++) {
        int gear;
        sim_step(w);
        if (w->bot[0].start_phase != 8 || w->vt[0].cmd.b[7] == 0) continue;
        gear = bot_cmd_gear(&w->vt[0].cmd);
        if (gear > r.gmax) r.gmax = gear;
        if (gear == 5) r.g5++;
        if (t < 20 * 30 && last > 0 && gear > 0 && gear != last) { r.shifts++; if (gear < last) r.down++; }
        if (gear > 0) last = gear;
        if (r.t_half < 0 && w->vt[0].speed >= 0.5 * vtop) r.t_half = t;
    }
    r.dist = w->vt[0].z - z0;
    free(w);
    free(m);
    return r;
}

static void s61_startup(void)
{
    int v;
    s61_gear a, b, c, d, e;
    for (v = 0; v < 2; v++) {
        s61_col r = s61_column_run(v);
        printf("  S61A Kolonne %s: alle 120 m weg nach %.1f s, laengster Stand %.1f s, Rueckwaerts hinten %d Ticks, haengen %d\n",
               v ? "(Vordermann 4 s spaeter)" : "(gleichzeitig)", r.out_t * 0.05, r.stand_max * 0.05, r.rev, r.stuck);
        CHECK(r.out_t > 0 && r.out_t < 20 * 30, "S61A Kolonne %d: alle weg nach %d Ticks", v, r.out_t);
        CHECK(r.stand_max <= 20 * 11, "S61A Kolonne %d: Stand hoechstens 11 s (%d Ticks)", v, r.stand_max);
        CHECK(r.rev <= 20, "S61A Kolonne %d: hintere VTs setzen nicht zurueck (%d Ticks)", v, r.rev);
    }
    a = s61_gear_run(2, 1, 1.0, 1);
    b = s61_gear_run(2, 0, 1.0, 1);
    printf("  S61B Ass flach (Gang-Rhythmus 1. Gang +-80 %%, Gangwechsel -20 %% Tempo): Schaltfolge %.0f m in 60 s (halbe Spitze nach %.1f s, Gang bis %d, 5. Gang %d Ticks, Wechsel %d, davon zurueck %d) - "
           "Gang nach Wunsch %.0f m (halbe Spitze %.1f s, Gang bis %d)\n", a.dist, a.t_half * 0.05, a.gmax, a.g5, a.shifts, a.down, b.dist, b.t_half * 0.05, b.gmax);
    CHECK(a.gmax == 5 && a.dist > 1.3 * b.dist, "S61B Schaltfolge schneller (%.0f gegen %.0f m)", a.dist, b.dist);
    CHECK(a.t_half > 0 && a.t_half < 20 * 20, "S61B halbe Spitze nach %d Ticks", a.t_half);
    CHECK(a.down == 0 && a.shifts <= 5, "S61B Schaltfolge ohne Pendeln (%d Wechsel, %d zurueck)", a.shifts, a.down);
    c = s61_gear_run(2, 1, 0.8, 1);
    d = s61_gear_run(2, 0, 0.8, 1);
    printf("  S61C v_max ueberschaetzt (Spitze 0,8 x): Schaltfolge %.0f m, 5. Gang %d Ticks - Gang nach Wunsch %.0f m, 5. Gang %d Ticks\n", c.dist, c.g5,
           d.dist, d.g5);
    CHECK(c.g5 > 20 * 20 && c.dist > 1.2 * d.dist, "S61C ausgefahrener 4. Gang -> 5. (%d Ticks, %.0f gegen %.0f m)", c.g5, c.dist, d.dist);
    e = s61_gear_run(0, 1, 1.0, 1);
    printf("  S61D Rekrut: Schaltfolge bis Gang %d, %.0f m in 60 s\n", e.gmax, e.dist);
    CHECK(e.gmax <= 3 && e.gmax >= 2, "S61D Rekrut hoechstens 3. Gang (%d)", e.gmax);
}
