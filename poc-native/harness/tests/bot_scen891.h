/* bot_scen891.h - W891 BOT-KARTEN: S79 Ausruecken aus den Startaufstellungen des Spiels (Laeufe pre_5v5_M00-M07, DIAG-Fahrspur).
 * Das Spiel stellt eine Seite entweder in einer Reihe auf (Abstaende 16/14/1/17 m entlang x, zwei VTs fast auf einem Punkt) oder vier VTs auf
 * einen Punkt (1 m versetzt) und den fuenften 16 m daneben; die Cockpits starten gestaffelt (Tick 700/720/795). Ziel in verschiedenen
 * Richtungen zur Startausrichtung. Kennzahl je VT: Zeit vom eigenen Loslaufen bis 200 m vom Startpunkt (wie LOCBOT dep). */

typedef struct { double mean, max; int late, stuck, rev; } s79_res;
static int g_s79_verbose; /* Labor: je VT ausgeben (bot_selftest x79) */

/* Startaufstellung je Platz 0-4 (wie B1-B5 im Spiel): Versatz quer zur Blickrichtung bzw. Stapel, Startverzoegerung in Ticks */
static const double S79_ROW[5] = { 0.0, 1.0, 18.0, -14.0, -30.0 };
static const double S79_STACK[5] = { 0.0, 1.0, 2.0, 0.0, -16.0 };
static const int S79_DELAY[5] = { 20, 0, 95, 20, 95 };

/* lay 0 = Reihe (Blick quer zur Reihe), 1 = Kolonne (Blick laengs der Reihe), 2 = Stapel; ang = Zielrichtung relativ zur Startausrichtung */
static s79_res s79_run(int lay, double ang, int prof, uint32_t seed)
{
    bot_map *m = new_map();
    sim_world *w;
    s79_res r;
    double yaw = lay == 1 ? -BOT_PI / 2.0 : lay == 2 ? BOT_PI : 0.0, x0[5], z0[5], sum = 0.0;
    int t, k, t200[5], run[5];
    memset(&r, 0, sizeof r);
    bot_mission_init(m, 79);
    w = new_world(m, seed, 600.0);
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = 1500.0 * bot_sin(yaw + ang);
    w->base[0].pos.z = 1500.0 * bot_cos(yaw + ang);
    w->base[0].pos.y = 0.0;
    w->base[0].radius = 40.0;
    w->base[0].owner = -1;
    for (k = 0; k < 5; k++) {
        double q = lay == 2 ? S79_STACK[k] : S79_ROW[k];
        /* quer zur Blickrichtung (Reihe) bzw. laengs (Kolonne: die Reihe liegt entlang x, Blick nach -x) */
        x0[k] = lay == 1 ? q : q * bot_cos(yaw);
        z0[k] = lay == 1 ? 0.0 : -q * bot_sin(yaw);
        sim_add(w, k, 0, k % 2 ? ST_LIGHT : ST_MEDIUM, SIM_CTL_BOT, P(prof), x0[k], z0[k], yaw);
        if (S79_DELAY[k]) w->vt[k].ctl = SIM_CTL_IDLE; /* wie S61: spaeter loslaufen */
        t200[k] = -1;
        run[k] = 0;
    }
    for (t = 0; t < 20 * 120; t++) {
        int all = 1;
        for (k = 0; k < 5; k++)
            if (t == S79_DELAY[k]) w->vt[k].ctl = SIM_CTL_BOT;
        sim_step(w);
        if (g_s79_verbose > 1 && t % 10 == 0 && t < 20 * 30)
            for (k = 0; k < 2; k++)
                printf("      t%5.1f P%d (%6.1f,%6.1f) gier %+.2f v %5.1f gang %d park %d nw %d\n", t * 0.05, k, w->vt[k].x, w->vt[k].z, w->vt[k].yaw,
                       w->vt[k].speed, bot_cmd_gear(&w->vt[k].cmd), w->bot[k].dbg_park, w->bot[k].dbg_nw);
        for (k = 0; k < 5; k++) {
            double dx = w->vt[k].x - x0[k], dz = w->vt[k].z - z0[k];
            if (w->vt[k].ctl == SIM_CTL_BOT && w->bot[k].start_phase == 8 && !run[k]) run[k] = t;
            if (t200[k] < 0 && dx * dx + dz * dz >= 200.0 * 200.0) t200[k] = t;
            if (t200[k] < 0) all = 0;
            if (t200[k] < 0 && run[k] && bot_cmd_gear(&w->vt[k].cmd) < 0) r.rev++;
        }
        if (all) break;
    }
    for (k = 0; k < 5; k++) {
        double d = ((t200[k] < 0 ? t : t200[k]) - run[k]) * 0.05;
        if (t200[k] < 0) r.late++;
        sum += d;
        if (d > r.max) r.max = d;
        r.stuck += (int)w->bot[k].ctr.stuck;
        if (g_s79_verbose)
            printf("    P%d start (%.0f,%.0f) los %.1f s, 200 m nach %.1f s, haengen %u, Parken warten %u vor/zurueck %u\n", k, x0[k], z0[k], run[k] * 0.05, d,
                   w->bot[k].ctr.stuck, w->bot[k].ctr.park_wait, w->bot[k].ctr.park_out);
    }
    r.mean = sum / 5.0;
    free(w);
    free(m);
    return r;
}

/* B. Basiswahl ohne Front (keine Gegnerbasis/kein Gegner-Startpunkt bekannt): zwei neutrale Basen in entgegengesetzter Richtung, Abstand
 * aehnlich (Unterschied < 2500 m) - Platz 1 (ungerade) nimmt die zweitnaechste. Zaehlt Zielwechsel und Weg in 60 s (Spiel: Mission 9). */
typedef struct { int flips; double moved; } s79b_res;

static s79b_res s79b_run(void)
{
    bot_map *m = new_map();
    sim_world *w;
    s79b_res r;
    bot_vec3 last;
    int t, have = 0;
    memset(&r, 0, sizeof r);
    bot_mission_init(m, 79);
    w = new_world(m, 7950u, 600.0);
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 2;
    w->base[0].pos.x = 1600.0; w->base[0].pos.z = 0.0; w->base[0].pos.y = 0.0;
    w->base[1].pos.x = -1900.0; w->base[1].pos.z = 0.0; w->base[1].pos.y = 0.0;
    w->base[0].radius = w->base[1].radius = 40.0;
    w->base[0].owner = w->base[1].owner = -1;
    sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(BOT_PROFILE_ACE), 0.0, 0.0, 0.0);
    for (t = 0; t < 20 * 60; t++) {
        sim_step(w);
        if (w->bot[1].intent != BOT_INT_BASE) continue;
        if (have && dist2d(last, w->bot[1].goal) > 1.0) r.flips++;
        last = w->bot[1].goal;
        have = 1;
    }
    r.moved = sqrt(w->vt[1].x * w->vt[1].x + w->vt[1].z * w->vt[1].z);
    free(w);
    free(m);
    return r;
}

static void s79_deploy(void)
{
    {
        s79b_res b = s79b_run();
        printf("  S79B Basiswahl ohne Front (Platz 1, Basen 1600 m / 1900 m entgegengesetzt): Zielwechsel %d, Weg in 60 s %.0f m\n", b.flips, b.moved);
        CHECK(b.flips == 0 && b.moved > 500.0, "S79B Basiswahl haelt (%d Wechsel, %.0f m)", b.flips, b.moved);
    }
    static const double ANG[5] = { 0.0, 0.6, -1.15, 1.6, 2.6 };
    static const char *LAY[3] = { "Reihe", "Kolonne", "Stapel" };
    int lay, a;
    double tot = 0.0, worst = 0.0;
    for (lay = 0; lay < 3; lay++) {
        double lm = 0.0, lx = 0.0;
        int late = 0, stuck = 0, rev = 0;
        for (a = 0; a < 5; a++) {
            s79_res r = s79_run(lay, ANG[a], BOT_PROFILE_ACE, 7900u + (uint32_t)(lay * 10 + a));
            printf("  S79 %s Ziel %+.2f rad: 200 m nach Mittel %.1f s, max %.1f s, nicht raus %d, haengen %d, rueckwaerts %.1f s\n", LAY[lay], ANG[a], r.mean,
                   r.max, r.late, r.stuck, r.rev * 0.05);
            lm += r.mean / 5.0;
            if (r.max > lx) lx = r.max;
            late += r.late;
            stuck += r.stuck;
            rev += r.rev;
        }
        printf("  S79 %s gesamt: Mittel %.1f s, max %.1f s, nicht raus %d, haengen %d, rueckwaerts %.1f s\n", LAY[lay], lm, lx, late, stuck, rev * 0.05);
        CHECK(late == 0, "S79 %s: alle VTs 200 m weg (%d nicht)", LAY[lay], late);
        tot += lm / 3.0;
        if (lx > worst) worst = lx;
    }
    printf("  S79 alle Aufstellungen: Mittel %.1f s, laengstes Ausruecken %.1f s\n", tot, worst);
}

static void x79_trace(void) /* Labor: S79 mit Angaben je VT */
{
    g_s79_verbose = 2;
    s79_run(0, 0.0, BOT_PROFILE_ACE, 7900u);
    g_s79_verbose = 1;
    s79_deploy();
    g_s79_verbose = 0;
}
