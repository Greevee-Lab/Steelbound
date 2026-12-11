/* bot_scen800.h - W800 BOT-SPLASH: Selbsttest-Szenario (in bot_selftest.c eingebunden; synthetisch, Werte nach den Spieltabellen).
 * S65 Flaechenwirkung von Haubitzen (Zuender 4) und Mehrfachraketen (Zuender 7) aus dem Waffensatz (LOC_BOT_AI §31):
 *  - Spielregel (FUN_000CF8F0/FUN_000D52A0): jeder Gegner-VT waagrecht < Waffe+0x18 unter dem Sprengpunkt nimmt den Mindestschaden Waffe+0x36,
 *    das direkt getroffene Objekt den vollen; Zuender 4 sprengt, sobald der 100-m-Strahl nach unten Boden oder Gegner trifft (Ersatzwelt
 *    game_step), Zuender 7 zerlegt sich unter Lock <= Waffe+0x18 / 2 vom Ziel; Mehrfachraketen-Faecher (i - (n-1)/2) x Waffe+0x3E Grad.
 *  - Trefferchance (bot_p_hit_u): Reichweite der Flaeche aus Wirkradius, Mindestschaden-Anteil und Faecher - keine Zahl je Waffe.
 *  - Stufen: Godlike/Ass voll, Veteran 0,6, Rekrut alte Annahme (zielt direkt); Merkmal BOT_F_AREA aus = alte Annahme.
 *  - Zielwahl: weitere wahrgenommene Gegner in der Flaeche um ein Ziel (Gruppe vor Einzelziel), nicht beim Rekruten.
 *  - Determinismus: Gefecht mit Flaechenwaffen im Spielmodell, zwei Laeufe + Rueckspielen eines Schnappschusses gleich. */

static void s65_geo(bot_map *m)
{
    int k;
    for (k = 0; k < ST_COUNT; k++) { /* Auge 18 m, Zielknoten 14 m, Muendung 13 m (wie S58) */
        m->vt[k].lock_r = 9.0;
        m->vt[k].eye_h = 18.0;
        m->vt[k].aim_h = 14.0;
        m->vt[k].muzzle_h[0] = m->vt[k].muzzle_h[1] = 13.0;
        m->vt[k].valid |= BOT_VD_LOCKR | BOT_VD_GEO;
    }
}

/* Haubitze wie 305-Hw (W733 WRAW): Flugbahntyp 0, 500 m/s, g 125, 140-2000 m, Auto-Elevation ab 900 m, Zuender 4, Wirkradius 140 m,
 * Schaden 400 / Mindestschaden 150; 8-MLR: Flugbahntyp 10, 100 m/s, 8 Raketen, Faecher 2 Grad, Zuender 7, 150 m, 300 / 150, scharf ab 500 m */
static void s65_weapons(bot_map *m)
{
    bot_weapon_data *a = &m->weapon[SW_ARTY], *s = &m->weapon[SW_SALVO];
    a->v_proj = 500.0; a->gravity = 125.0; a->r_min = 140.0; a->r_max = 2000.0; a->aim_min = 900.0; a->spread_deg = 0.3; a->traj = 0;
    a->damage = 400.0; a->dmg_min = 150; a->fuse = 4; a->burst_r = 140.0; a->mag = 10; a->mags = 2; a->indirect = 1; a->area = 1;
    a->valid |= BOT_WD_TRAJ | BOT_WD_AIMMIN | BOT_WD_GUIDE;
    s->v_proj = 100.0; s->gravity = 1.0; s->proj_per_shot = 8; s->damage = 300.0; s->dmg_min = 150; s->spread_deg = 0.5; s->traj = 10;
    s->r_min = 150.0; s->r_max = 1500.0; s->aim_min = 500.0; s->fuse = 7; s->burst_r = 150.0; s->fan_deg = 2.0; s->mag = 4; s->mags = 2;
    s->pause_ticks = 100; s->area = 1;
    s->valid |= BOT_WD_TRAJ | BOT_WD_AIMMIN | BOT_WD_GUIDE;
    m->vm.aim_rmax = 1; m->vm.lock_fire = 1; m->vm.lock_range = 2500.0; m->vm.lock_lead = 0.0;
}

double bot_p_hit_u(const bot_weapon_caps *wc, double d, double v_cross, double lead, double aim_err, double v_self, double hit_r, double u,
                   double *dmg_frac); /* bot_internal.h */
double bot_p_hit(const bot_weapon_caps *wc, double d, double v_cross, double lead, double aim_err, double v_self, double hit_r);
double bot_area_use(const bot_profile *p);

static bot_profile s65_prof[4];

/* Bot (Platz 0, Profil pf, nur die Haubitze als Nebenwaffe) gegen ein Einzelziel (Platz 5, 28 Grad links, 1170 m) und eine Gruppe (Platz 6/7,
 * 28 Grad rechts, ~1260 m, 40 m auseinander); alle stehen, unverwundbar. Ergebnis: Ziel nach dem Start, Treffer in der Flaeche, Schaden je Ziel */
typedef struct { int tgt, first, at_shot, shots, area; double dmg[3]; uint32_t pick; } s65_res;

static s65_res s65_group(const bot_profile *pf, uint32_t seed)
{
    bot_map *m = new_map();
    sim_world *w;
    s65_res r;
    int t, k, tgt_n[BOT_MAX_VT];
    memset(&r, 0, sizeof r);
    memset(tgt_n, 0, sizeof tgt_n);
    s65_geo(m);
    s65_weapons(m);
    bot_mission_init(m, 65);
    w = new_world(m, seed, 600.0);
    w->lock_game = 1;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, pf, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, -550.0, 1030.0, BOT_PI);
    sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 590.0, 1110.0, BOT_PI);
    sim_add(w, 7, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 630.0, 1110.0, BOT_PI);
    sim_loadout(w, 0, -1, -1, SW_ARTY, -1);
    for (k = 5; k <= 7; k++) {
        sim_loadout(w, k, SW_CANNON, -1, -1, -1);
        w->vt[k].slot[0].mag = w->vt[k].slot[0].reserve = 0;
        w->vt[k].hp = w->vt[k].hp_max = 1e9;
    }
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    w->area_hits = 0;
    r.first = r.at_shot = -1;
    for (t = 0; t < 20 * 60; t++) {
        int s0 = w->vt[0].shots;
        sim_step(w);
        if (w->bot[0].target >= 0 && w->bot[0].target < BOT_MAX_VT) tgt_n[w->bot[0].target]++;
        if (r.first < 0 && w->bot[0].target >= 0) r.first = w->bot[0].target;
        if (r.at_shot < 0 && w->vt[0].shots > s0) r.at_shot = w->bot[0].target;
    }
    r.tgt = 5;
    for (k = 6; k <= 7; k++) if (tgt_n[k] > tgt_n[r.tgt]) r.tgt = k;
    r.shots = w->vt[0].shots;
    r.area = w->area_hits;
    for (k = 0; k < 3; k++) r.dmg[k] = w->vt[5 + k].dmg_taken;
    r.pick = w->bot[0].ctr.ar_pick;
    free(w);
    free(m);
    return r;
}

static void s65_determinism(void)
{
    bot_map *m = new_map();
    sim_world *a, *b, *snap;
    int t, i;
    uint32_t h1, h2, h3;
    sim_map_hill(m, 0, 0, 60, 300);
    s65_geo(m);
    s65_weapons(m);
    bot_mission_init(m, 650);
    a = new_world(m, 650, 600);
    b = new_world(m, 650, 600);
    snap = new_world(m, 650, 600);
    for (i = 0; i < 2; i++) {
        sim_world *w = i ? b : a;
        w->lock_game = 1;
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(BOT_PROFILE_ACE), -900, -700, 0.6);
        sim_add(w, 1, 0, ST_HEAVY, SIM_CTL_BOT, P(BOT_PROFILE_VETERAN), -950, -650, 0.6);
        sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_BOT, P(BOT_PROFILE_GODLIKE), 900, 700, -2.5);
        sim_add(w, 6, 1, ST_LIGHT, SIM_CTL_BOT, P(BOT_PROFILE_RECRUIT), 950, 650, -2.5);
        sim_loadout(w, 0, SW_CANNON, -1, SW_ARTY, -1);
        sim_loadout(w, 1, SW_CANNON, -1, SW_SALVO, SW_ARTY);
        sim_loadout(w, 5, SW_MG, -1, SW_SALVO, -1);
        sim_loadout(w, 6, SW_CANNON, -1, SW_ARTY, -1);
    }
    for (t = 0; t < 2400; t++) sim_step(a);
    for (t = 0; t < 2400; t++) {
        sim_step(b);
        if (t == 1199) memcpy(snap, b, sizeof(*b));
    }
    h1 = a->hash;
    h2 = b->hash;
    i = a->area_hits;
    memcpy(b, snap, sizeof(*b));
    for (t = 1200; t < 2400; t++) sim_step(b);
    h3 = b->hash;
    CHECK(h1 == h2 && h1 == h3, "S65 Determinismus: %08X / %08X / %08X", h1, h2, h3);
    printf("  S65 Determinismus Flaechenwaffen (Spielmodell, 2 gegen 2): Satz-Hash %08X (2 Laeufe + Rueckspielen ab Tick 1200 gleich), "
           "Treffer in der Flaeche %d, Schuesse %d/%d/%d/%d\n", h1, i, a->vt[0].shots, a->vt[1].shots, a->vt[5].shots, a->vt[6].shots);
    free(a); free(b); free(snap); free(m);
}

/* KI-Zeit je bot_think (nur Ausgabe, kein Pruefpunkt): dasselbe Gefecht wie s65_determinism mit und ohne BOT_F_AREA, abwechselnd 3 x */
static int s65_cmp_d(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

static void s65_cost_run(int area, double *p95, double *mean)
{
    static double buf[4 * 2400];
    static bot_profile pr[4];
    bot_map *m = new_map();
    sim_world *w;
    int t, i;
    double sum = 0.0;
    pr[0] = *P(BOT_PROFILE_ACE); pr[1] = *P(BOT_PROFILE_VETERAN); pr[2] = *P(BOT_PROFILE_GODLIKE); pr[3] = *P(BOT_PROFILE_ACE);
    for (i = 0; i < 4; i++) if (!area) pr[i].feat &= ~BOT_F_AREA;
    sim_map_hill(m, 0, 0, 60, 300);
    s65_geo(m);
    s65_weapons(m);
    bot_mission_init(m, 650);
    w = new_world(m, 650, 600);
    w->lock_game = 1;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, &pr[0], -900, -700, 0.6);
    sim_add(w, 1, 0, ST_HEAVY, SIM_CTL_BOT, &pr[1], -950, -650, 0.6);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_BOT, &pr[2], 900, 700, -2.5);
    sim_add(w, 6, 1, ST_LIGHT, SIM_CTL_BOT, &pr[3], 950, 650, -2.5);
    sim_loadout(w, 0, SW_CANNON, -1, SW_ARTY, -1);
    sim_loadout(w, 1, SW_CANNON, -1, SW_SALVO, SW_ARTY);
    sim_loadout(w, 5, SW_MG, -1, SW_SALVO, -1);
    sim_loadout(w, 6, SW_CANNON, -1, SW_ARTY, -1);
    w->think_us = buf;
    w->think_cap = 4 * 2400;
    for (t = 0; t < 2400; t++) sim_step(w);
    for (i = 0; i < w->think_n; i++) sum += buf[i];
    qsort(buf, (size_t)w->think_n, sizeof buf[0], s65_cmp_d);
    *p95 = w->think_n ? buf[(int)(0.95 * (w->think_n - 1))] : 0.0;
    *mean = w->think_n ? sum / w->think_n : 0.0;
    free(w);
    free(m);
}

static void s65_cost(void)
{
    double p[2][3], mn[2][3], q;
    int k, a;
    for (k = 0; k < 3; k++)
        for (a = 0; a < 2; a++) s65_cost_run(a, &p[a][k], &mn[a][k]);
    for (a = 0; a < 2; a++) { /* Median der 3 Wiederholungen */
        if (p[a][0] > p[a][1]) { q = p[a][0]; p[a][0] = p[a][1]; p[a][1] = q; }
        if (p[a][1] > p[a][2]) { q = p[a][1]; p[a][1] = p[a][2]; p[a][2] = q; }
        if (p[a][0] > p[a][1]) { q = p[a][0]; p[a][0] = p[a][1]; p[a][1] = q; }
    }
    printf("  S65 KI-Zeit je bot_think (Gefecht 2 gegen 2 mit Flaechenwaffen, Median aus 3): p95 ohne BOT_F_AREA %.1f us, mit %.1f us; "
           "Mittel %.1f / %.1f us\n", p[0][1], p[1][1], mn[0][0], mn[1][0]);
}

static void s65_splash(void)
{
    bot_map *m = new_map();
    const bot_weapon_caps *ha, *ml;
    double p0, p6, p1, f0, f6, f1, pm, fm, pd;
    int ok, k;
    s65_res r[5];
    static const char *nm[5] = { "Ass", "Godlike", "Veteran", "Rekrut", "Ass ohne BOT_F_AREA" };
    /* --- Modell aus dem Waffensatz */
    s65_geo(m);
    s65_weapons(m);
    bot_mission_init(m, 65);
    ha = &m->wcaps[SW_ARTY];
    ml = &m->wcaps[SW_SALVO];
    ok = fabs(ha->burst_r - 140.0) < 1e-9 && fabs(ha->area_reach - 140.0) < 1e-9 && fabs(ha->area_share - 0.375) < 1e-9 && !ha->airburst &&
         fabs(ml->burst_r - 150.0) < 1e-9 && fabs(ml->area_reach - 75.0) < 1e-9 && fabs(ml->area_share - 0.5) < 1e-9 && ml->airburst &&
         ml->n_proj == 8 && fabs(ml->fan - 2.0 * BOT_PI / 180.0) < 1e-12;
    printf("  S65 Waffensatz: Haubitze Radius %.0f / Reichweite der Flaeche %.0f m / Anteil %.3f; MLR %.0f / %.0f m / %.3f, %d x %.1f Grad Faecher\n",
           ha->burst_r, ha->area_reach, ha->area_share, ml->burst_r, ml->area_reach, ml->area_share, ml->n_proj, ml->fan * 180.0 / BOT_PI);
    CHECK(ok, "S65 Flaechenwerte aus dem Waffensatz");
    /* Haubitze unter Lock ohne FSS (Vorhalt 0), Ziel quer 12 m/s, 1300 m: die alte Annahme (15 m x 0,7) laesst die Bahn das Ziel verfehlen, die
     * Flaeche (140 m) haelt es; Schadensanteil = direkt + (Flaeche - direkt) x 150/400 */
    p0 = bot_p_hit_u(ha, 1300.0, 12.0, 0.0, 0.004, 0.0, 9.0, 0.0, &f0);
    p6 = bot_p_hit_u(ha, 1300.0, 12.0, 0.0, 0.004, 0.0, 9.0, 0.6, &f6);
    p1 = bot_p_hit_u(ha, 1300.0, 12.0, 0.0, 0.004, 0.0, 9.0, 1.0, &f1);
    pd = bot_p_hit_u(ha, 1300.0, 12.0, 0.0, 0.004, 0.0, 9.0, 0.0, NULL); /* = alte Annahme */
    ok = p0 < p6 && p6 <= p1 && p1 > 2.0 * p0 && f1 < p1 && f1 >= 0.375 * p1 && fabs(f0 - p0) < 1e-12 && fabs(pd - p0) < 1e-12 &&
         fabs(bot_p_hit(ha, 1300.0, 12.0, 0.0, 0.004, 0.0, 9.0) - p1) < 1e-12;
    printf("  S65 Haubitze 1300 m, Ziel quer 12 m/s, Lock ohne FSS: Wirkung alt %.3f / Veteran %.3f / Ass %.3f, Schadensanteil %.3f / %.3f / %.3f\n",
           p0, p6, p1, f0, f6, f1);
    CHECK(ok, "S65 Trefferchance Haubitze je Stufe: %.3f %.3f %.3f", p0, p6, p1);
    /* MLR 900 m, stehendes Ziel: Raketen 1-4 des Faechers liegen 16 und 47 m seitlich (in 75 m), 79 und 110 m daneben -> Wirkung 4/8, Schaden 0,5 */
    pm = bot_p_hit_u(ml, 900.0, 0.0, 1.0, 0.004, 0.0, 9.0, 1.0, &fm);
    ok = fabs(pm - 0.5) < 1e-9 && fabs(fm - 0.25) < 1e-9;
    printf("  S65 Mehrfachraketen 900 m stehend: Wirkung %.3f (4 von 8 Raketen im Faecher), Schadensanteil %.3f\n", pm, fm);
    CHECK(ok, "S65 MLR-Faecher: %.3f / %.3f", pm, fm);
    ok = bot_area_use(P(BOT_PROFILE_RECRUIT)) == 0.0 && bot_area_use(P(BOT_PROFILE_VETERAN)) == 0.6 && bot_area_use(P(BOT_PROFILE_ACE)) == 1.0 &&
         bot_area_use(P(BOT_PROFILE_GODLIKE)) == 1.0;
    CHECK(ok, "S65 Stufendosierung bot_area_use");
    free(m);
    /* --- Zielwahl: Gruppe in der Flaeche vor dem naeheren Einzelziel (Ass, Godlike, Veteran); Rekrut und Ass ohne Merkmal nehmen das Einzelziel */
    s65_prof[0] = *P(BOT_PROFILE_ACE);
    s65_prof[0].feat &= ~BOT_F_AREA;
    r[0] = s65_group(P(BOT_PROFILE_ACE), 6501u);
    r[1] = s65_group(P(BOT_PROFILE_GODLIKE), 6502u);
    r[2] = s65_group(P(BOT_PROFILE_VETERAN), 6503u);
    r[3] = s65_group(P(BOT_PROFILE_RECRUIT), 6504u);
    r[4] = s65_group(&s65_prof[0], 6505u);
    for (k = 0; k < 5; k++)
        printf("  S65 Zielwahl %s: erstes Ziel %d, beim 1. Schuss %d, meist %d, %d Schuss, Treffer in der Flaeche %d, Schaden Einzel/Gruppe %.0f/%.0f+%.0f, Flaechenwahl %u\n", nm[k],
               r[k].first, r[k].at_shot, r[k].tgt, r[k].shots, r[k].area, r[k].dmg[0], r[k].dmg[1], r[k].dmg[2], r[k].pick);
    /* Entscheidung bei der ersten Zielwahl (danach mischen Stellungswechsel und Lock-Kandidat mit); Ass/Godlike bleiben auf der Gruppe (beide
     * nehmen Schaden aus der Flaeche, das Einzelziel keinen) */
    ok = 1;
    for (k = 0; k < 3; k++) ok &= r[k].first >= 6 && r[k].pick >= 1;
    for (k = 0; k < 2; k++) ok &= r[k].at_shot >= 6 && r[k].dmg[1] > 0.0 && r[k].dmg[2] > 0.0 && r[k].dmg[0] == 0.0;
    ok &= r[3].first == 5 && r[4].first == 5 && r[3].pick == 0 && r[4].pick == 0;
    CHECK(ok, "S65 Zielwahl Gruppe (erstes Ziel): Ass %d Godlike %d Veteran %d Rekrut %d ohne Merkmal %d", r[0].first, r[1].first, r[2].first,
          r[3].first, r[4].first);
    s65_determinism();
    s65_cost();
}
