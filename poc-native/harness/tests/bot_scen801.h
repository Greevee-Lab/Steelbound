/* bot_scen801.h - W801 BOT-SLOPE (#237 "bots shooting in the ground, i am uphill"):
 * S66 Ersatzwelt mit dem Rohrmodell des Spiels (vm.aim_rmax, Lock wie FUN_000B4C90) und der Rohr-Nachfuehrung von FUN_0008E2B0
 * (sim_world.barrel_rate: je Tick hoechstens 0,0349 rad = Waffe+0x14 der meisten Waffen, Waffenwechsel faehrt das Rohr in die
 * Wechselstellung 0), Zielgeometrie wie im Spiel (Auge 18 m, Zielknoten 14 m, Muendung 13 m). Bot im Tal bzw. am Hang, Ziel steht:
 *  - Rampe bergauf/bergab (freie Bahn): Treffer, kaum Bodenschuesse - ohne Merkmal BOT_F_SLOPE schiesst der Bot nach jedem Waffenwechsel mit
 *    dem Rohr in der Wechselstellung in den Hang (Nachstellung des Befunds);
 *  - Kante: das Auge sieht den Zielknoten knapp, die Linie von der Muendung schneidet die Kante - kein Feuer (Godlike/Ass/Veteran), der
 *    Rekrut haelt gelegentlich hinein (weniger als ohne Merkmal);
 *  - Determinismus: dasselbe Gefecht zweimal und Rueckspielen eines Schnappschusses gleich.
 * Erfundene Werte (Ersatzwelt). */

double bot_ground(const bot_map *m, double x, double z); /* bot_sense.c */

typedef struct { int shots, hits, gshort, switches; uint32_t brl, los, rk; } s66_res;

static int s66_alive[SIM_PROJ];
static double s66_sx[SIM_PROJ], s66_sz[SIM_PROJ], s66_ex[SIM_PROJ], s66_ey[SIM_PROJ], s66_ez[SIM_PROJ];

static double s66_clamp(double x, double a, double b) { return x < a ? a : (x > b ? b : x); }

/* Gelaende nur in z: 0 = Rampe (linear von z = 0 bis z = D um dh, danach eben), 1 = Kante (Tal bis zk - 48, Anstieg auf dh bis zk + 16, Plateau) */
static void s66_terrain(bot_map *m, int kind, double D, double dh, double zk)
{
    int i, j;
    for (j = 0; j < m->hh; j++)
        for (i = 0; i < m->hw; i++) {
            double z = m->h_z0 + j * m->h_cell, h;
            if (kind == 0) h = dh * s66_clamp(z / D, 0.0, 1.0);
            else h = dh * s66_clamp((z - (zk - 48.0)) / 64.0, 0.0, 1.0);
            m->height[j * m->hw + i] = (float)h;
        }
}

static void s66_geo(bot_map *m)
{
    int k;
    for (k = 0; k < ST_COUNT; k++) {
        m->vt[k].lock_r = 9.0;
        m->vt[k].eye_h = 18.0;
        m->vt[k].aim_h = 14.0;
        m->vt[k].muzzle_h[0] = m->vt[k].muzzle_h[1] = 13.0;
        m->vt[k].valid |= BOT_VD_LOCKR | BOT_VD_GEO;
    }
    /* Direktfeuer flach-ballistisch (Flugbahntyp 2 bzw. 1 wie im Spiel); schwere Kanone 150 m/s, g 16 */
    m->weapon[SW_CANNON].traj = 2; m->weapon[SW_CANNON].valid |= BOT_WD_TRAJ;
    m->weapon[SW_MG].traj = 1; m->weapon[SW_MG].valid |= BOT_WD_TRAJ;
    m->weapon[SW_LONG].v_proj = 150.0; m->weapon[SW_LONG].gravity = 16.0; m->weapon[SW_LONG].traj = 2; m->weapon[SW_LONG].valid |= BOT_WD_TRAJ;
    m->vm.aim_rmax = 1; m->vm.lock_fire = 1; m->vm.lock_range = 2500.0; m->vm.lock_lead = 0.0;
}

/* Kante so legen, dass das Auge (18 m) den Zielknoten mit >= 1 m Luft sieht und die Muendung (13 m) ihn mit >= 1 m nicht sieht
 * (Plateauhoehe *dh und Lage der Kante gesucht; Rueckgabe z der Kante oder -1) */
static double s66_edge(double D, double *dh_out)
{
    double zk, dh;
    for (dh = 60.0; dh >= 10.0; dh -= 2.0)
    for (zk = 0.1 * D; zk <= 0.6 * D; zk += 8.0) {
        bot_map *m = new_map();
        bot_vec3 a, b;
        int ok;
        s66_geo(m);
        s66_terrain(m, 1, D, dh, zk);
        bot_mission_init(m, 66);
        a.x = 0.0; a.z = 0.0; a.y = bot_ground(m, 0.0, 0.0);
        b.x = 0.0; b.z = D; b.y = bot_ground(m, 0.0, D);
        ok = bot_los(m, a, 18.0, b, 13.0) && !bot_los(m, a, 14.0, b, 14.0) && bot_ground(m, 0.0, D) > dh - 0.5;
        free(m);
        if (ok) { *dh_out = dh; return zk; }
    }
    return -1.0;
}

/* Bot (Platz 0) gegen stehendes Ziel (Platz 5) auf D m in z; feat_off = Merkmale, die abgeschaltet werden; block = kein Lock moeglich */
static s66_res s66_duel(int prof, int kind, double D, double dh, double zk, int w0, int w1, int block, uint32_t feat_off, int secs)
{
    bot_map *m = new_map();
    sim_world *w;
    bot_profile pr = *P(prof);
    s66_res r;
    int t, k, s0, h0, prev_act;
    memset(&r, 0, sizeof r);
    pr.feat &= ~feat_off;
    s66_geo(m);
    s66_terrain(m, kind, D, dh, zk);
    bot_mission_init(m, 66);
    w = new_world(m, 6600u + (uint32_t)D + (uint32_t)(prof * 7 + kind * 3 + block + w0 * 11), 900.0);
    w->lock_game = 1;
    w->lock_block = block;
    w->barrel_rate = 0.0349;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, &pr, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, D, BOT_PI);
    sim_loadout(w, 0, w0, w1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    s0 = w->vt[0].shots;
    h0 = w->vt[0].hits;
    prev_act = w->vt[0].active_main;
    memset(s66_alive, 0, sizeof s66_alive);
    for (t = 0; t < 20 * secs; t++) {
        /* Wechselstellung alle 3 s: im Spiel wechseln die Bots im Gefecht laufend zwischen Haupt- und Nebenwaffen (Labor K_m12: MG/Kanone
         * alle 2-5 s) - die Ersatzwelt waehlt seltener, der Test stoesst das Rohr deshalb selbst in die Wechselstellung */
        if (t % 60 == 0) w->vt[0].brl[0] = w->vt[0].brl[1] = 0.0;
        sim_step(w);
        if (w->vt[0].active_main != prev_act) { r.switches++; prev_act = w->vt[0].active_main; }
        for (k = 0; k < SIM_PROJ; k++) {
            const sim_proj *q = &w->proj[k];
            if (q->alive && q->owner == 0) {
                if (!s66_alive[k]) { s66_alive[k] = 1; s66_sx[k] = w->vt[0].x; s66_sz[k] = w->vt[0].z; }
                s66_ex[k] = q->x; s66_ey[k] = q->y; s66_ez[k] = q->z;
            } else if (s66_alive[k]) { /* Flugende: Einschlag laengs der Linie Abschuss -> Ziel, mehr als 30 m vor dem Ziel und am Boden */
                double lx = w->vt[5].x - s66_sx[k], lz = w->vt[5].z - s66_sz[k], ll = sqrt(lx * lx + lz * lz);
                double al = ll > 1.0 ? ((s66_ex[k] - s66_sx[k]) * lx + (s66_ez[k] - s66_sz[k]) * lz) / ll : 0.0;
                if (al < ll - 30.0 && s66_ey[k] - sim_ground(w, s66_ex[k], s66_ez[k]) < 4.0) r.gshort++;
                s66_alive[k] = 0;
            }
        }
    }
    r.shots = w->vt[0].shots - s0;
    r.hits = w->vt[0].hits - h0;
    r.brl = w->bot[0].ctr.sl_brl;
    r.los = w->bot[0].ctr.sl_los;
    r.rk = w->bot[0].ctr.sl_rk;
    free(w);
    free(m);
    return r;
}

static const char *s66_pn(int prof)
{
    static const char *n[5] = { "Rekrut", "Veteran", "Ass", "Godlike", "Referenz" };
    return prof >= 0 && prof < 5 ? n[prof] : "?";
}

static void s66_print(const char *what, int prof, const s66_res *r, const char *mark)
{
    printf("  S66 %-34s %-8s %3d Schuss / %3d Treffer / %3d Boden (> 30 m vor dem Ziel), Waffenwechsel %d, gehalten Rohr %u / Muendung %u, "
           "Rekrut-Kante %u%s\n", what, s66_pn(prof), r->shots, r->hits, r->gshort, r->switches, r->brl, r->los, r->rk, mark);
}

static void s66_determinism(void)
{
    bot_map *m = new_map();
    sim_world *a, *b, *snap;
    int t, i;
    uint32_t h1, h2, h3;
    s66_geo(m);
    s66_terrain(m, 0, 900.0, 80.0, 0.0);
    bot_mission_init(m, 661);
    a = new_world(m, 661, 600);
    b = new_world(m, 661, 600);
    snap = new_world(m, 661, 600);
    for (i = 0; i < 2; i++) {
        sim_world *w = i ? b : a;
        w->lock_game = 1;
        w->barrel_rate = 0.0349;
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(BOT_PROFILE_ACE), -60, 0, 0.0);
        sim_add(w, 1, 0, ST_HEAVY, SIM_CTL_BOT, P(BOT_PROFILE_RECRUIT), 60, 0, 0.0);
        sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_BOT, P(BOT_PROFILE_GODLIKE), -60, 700, BOT_PI);
        sim_add(w, 6, 1, ST_LIGHT, SIM_CTL_BOT, P(BOT_PROFILE_VETERAN), 60, 700, BOT_PI);
        sim_loadout(w, 0, SW_LONG, SW_MG, -1, -1);
        sim_loadout(w, 1, SW_CANNON, SW_MG, -1, -1);
        sim_loadout(w, 5, SW_MG, SW_CANNON, -1, -1);
        sim_loadout(w, 6, SW_CANNON, -1, -1, -1);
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
    CHECK(h1 == h2 && h1 == h3, "S66 Determinismus: %08X / %08X / %08X", h1, h2, h3);
    printf("  S66 Determinismus Hang (Spielmodell mit Rohr-Nachfuehrung, 2 gegen 2): Satz-Hash %08X (2 Laeufe + Rueckspielen ab Tick 1200 gleich), "
           "Schuesse %d/%d/%d/%d, gehalten Rohr %u/%u Muendung %u/%u\n", h1, a->vt[0].shots, a->vt[1].shots, a->vt[5].shots, a->vt[6].shots,
           a->bot[0].ctr.sl_brl, a->bot[1].ctr.sl_brl, a->bot[0].ctr.sl_los, a->bot[1].ctr.sl_los);
    free(a); free(b); free(snap); free(m);
}

static void s66_slope(void)
{
    static const int W0[2] = { SW_LONG, SW_MG }, W1[2] = { SW_MG, SW_LONG };
    static const char *WN[2] = { "schwere Kanone + MG", "MG + schwere Kanone" };
    int prof, wi, dir, bad = 0, ok;
    double zk, dh = 0.0;
    s66_res r, o;
    /* --- freie Bahn bergauf / bergab (Rampe 500 m, +-70 m), mit Lock und ohne Lock: Treffer, Bodenschuesse hoechstens 10 % (Godlike/Ass/
     *     Veteran), ohne Merkmal (Befund) deutlich mehr */
    for (dir = 0; dir < 2; dir++)
        for (wi = 0; wi < 2; wi++)
            for (prof = BOT_PROFILE_VETERAN; prof <= BOT_PROFILE_GODLIKE; prof++) {
                char nm[64];
                int blk;
                for (blk = 0; blk < 2; blk++) {
                    r = s66_duel(prof, 0, 500.0, dir ? -70.0 : 70.0, 0.0, W0[wi], W1[wi], blk, 0u, 40);
                    ok = r.shots >= 4 && r.hits * 2 >= r.shots && r.gshort * 10 <= r.shots;
                    _snprintf_s(nm, sizeof nm, _TRUNCATE, "Rampe %s %s, %s", dir ? "bergab" : "bergauf", blk ? "frei" : "Lock", WN[wi]);
                    s66_print(nm, prof, &r, ok ? "" : "  <- FEHLT");
                    bad += !ok;
                }
            }
    CHECK(bad == 0, "S66 freie Bahn am Hang: %d Faelle ohne Treffer bzw. mit Bodenschuessen", bad);
    /* Befund nachgestellt: Ass ohne Merkmal schiesst nach dem Waffenwechsel mit dem Rohr in der Wechselstellung in den Hang */
    o = s66_duel(BOT_PROFILE_ACE, 0, 500.0, 70.0, 0.0, SW_LONG, SW_MG, 0, BOT_F_SLOPE, 40);
    r = s66_duel(BOT_PROFILE_ACE, 0, 500.0, 70.0, 0.0, SW_LONG, SW_MG, 0, 0u, 40);
    s66_print("Rampe bergauf Lock ohne BOT_F_SLOPE", BOT_PROFILE_ACE, &o, "");
    CHECK(o.gshort > 2 * r.gshort && o.gshort >= 3, "S66 Befund ohne Merkmal: %d Bodenschuesse (mit Merkmal %d)", o.gshort, r.gshort);
    /* --- Kante (Bot im Tal, Ziel 700 m auf dem Plateau, Auge sieht knapp, Muendung nicht): kein Feuer in die Kante */
    zk = s66_edge(700.0, &dh);
    printf("  S66 Kante bei z = %.0f m (Ziel 700 m, Plateau +%.0f m): Auge sieht den Zielknoten, Muendung nicht\n", zk, dh);
    CHECK(zk > 0.0, "S66 Kante: keine Lage gefunden");
    /* Befund an der Kante: Ass ohne Merkmal schiesst in die Kante */
    o = s66_duel(BOT_PROFILE_ACE, 1, 700.0, dh, zk, SW_LONG, SW_MG, 0, BOT_F_SLOPE, 40);
    s66_print("Kante, Lock, ohne BOT_F_SLOPE", BOT_PROFILE_ACE, &o, "");
    bad = 0;
    for (prof = BOT_PROFILE_VETERAN; prof <= BOT_PROFILE_GODLIKE; prof++) {
        r = s66_duel(prof, 1, 700.0, dh, zk, SW_LONG, SW_MG, 0, 0u, 40);
        ok = r.gshort * 10 <= r.shots + 1 && r.los > 0;
        s66_print("Kante, Lock", prof, &r, ok ? "" : "  <- FEHLT");
        bad += !ok;
    }
    CHECK(bad == 0, "S66 Kante: %d Stufen schiessen in die Kante", bad);
    /* Rekrut: haelt gelegentlich hinein - weniger Bodenschuesse als ohne Merkmal, aber nicht null */
    r = s66_duel(BOT_PROFILE_RECRUIT, 1, 700.0, dh, zk, SW_LONG, SW_MG, 0, 0u, 60);
    o = s66_duel(BOT_PROFILE_RECRUIT, 1, 700.0, dh, zk, SW_LONG, SW_MG, 0, BOT_F_SLOPE, 60);
    s66_print("Kante, Lock", BOT_PROFILE_RECRUIT, &r, "");
    s66_print("Kante, Lock, ohne BOT_F_SLOPE", BOT_PROFILE_RECRUIT, &o, "");
    o.shots = o.shots > 0 ? o.shots : 1;
    CHECK(r.rk > 0 && r.gshort * 2 <= o.gshort + 1, "S66 Rekrut an der Kante: %d Bodenschuesse (ohne Merkmal %d), Kante %u", r.gshort, o.gshort, r.rk);
    /* Rekrut auf freier Bahn: trifft wie bisher (Stufe streut, aber nicht systematisch in den Hang) */
    r = s66_duel(BOT_PROFILE_RECRUIT, 0, 500.0, 70.0, 0.0, SW_LONG, SW_MG, 0, 0u, 40);
    s66_print("Rampe bergauf Lock", BOT_PROFILE_RECRUIT, &r, "");
    CHECK(r.shots >= 4 && r.gshort * 5 <= r.shots, "S66 Rekrut freie Bahn: %d Schuss, %d Boden", r.shots, r.gshort);
    s66_determinism();
}
