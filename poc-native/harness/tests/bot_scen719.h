/* bot_scen719.h - W719 BOT-ENGAGE (Nutzer 4.12.: Bots sollen auf Kampfdistanz kommen und mit echter Zielgeometrie treffen):
 * S53 Anfahrt auf der eigenen Seite (weit vom Ziel keine Stellung im Ruecken, keine Flanke allein ausserhalb der Reichweite) je Waffe;
 * Zielgeometrie je VT-Typ (Augenknoten -> Zielknoten fuer den Lock, Abschusspunkt -> Zielknoten fuer freies Feuer); Ausrichtung im
 * Kontakt (Stellungswechsel nach hinten rueckwaerts, Ziel bleibt im Armbereich). Ersatzwelt mit erfundenen Werten. */

/* Anfahrt: Bot (Profil prof, Waffe wpn) auf dist m vor einem stehenden Ziel, das ihn ansieht (Ruecken-Stellungen waeren im Modell guenstig);
 * Zaehler bis das Ziel in Reichweite ist. */
typedef struct { int ticks_far, goal_behind, flank_far, reached; double t_reach, rmax; } s53_appr;

static s53_appr s53_approach(const bot_profile *prof, int wpn, double dist)
{
    bot_map *m = new_map();
    sim_world *w;
    s53_appr r;
    int t;
    memset(&r, 0, sizeof r);
    sim_map_hill(m, 260.0, dist * 0.5, 30.0, 160.0);
    bot_mission_init(m, 53);
    w = new_world(m, 5300u + (uint32_t)wpn * 7u + (uint32_t)dist, 600.0);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, dist, BOT_PI);
    sim_loadout(w, 0, wpn, -1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    r.rmax = m->wcaps[wpn].r_max;
    for (t = 0; t < 20 * 150; t++) {
        const bot_state *s = &w->bot[0];
        double d = vdist(w, 0, 5);
        sim_step(w);
        if (s->start_phase != 8 || s->target != 5) continue;
        if (d <= r.rmax) { r.reached = 1; r.t_reach = t * 0.05; break; }
        if (d > 1.3 * r.rmax) {
            double ga = bot_atan2(s->goal.x - w->vt[5].x, s->goal.z - w->vt[5].z), ma = bot_atan2(w->vt[0].x - w->vt[5].x, w->vt[0].z - w->vt[5].z);
            r.ticks_far++;
            r.goal_behind += fabs(bot_wrap(ga - ma)) > 0.6;
        }
        if (d > 1.25 * r.rmax) r.flank_far += s->intent == BOT_INT_FLANK;
    }
    free(w);
    free(m);
    return r;
}

/* Zielgeometrie: Bot und Ziel mit Typhoehen (Auge 18 m, Zielknoten 10 m, Abschuss 12,5 m) auf flachem Feld; Arm-Nick gegen den Strahl
 * Auge -> Zielknoten (Lock gesucht) bzw. Abschusspunkt -> Zielknoten (Lock unmoeglich). */
typedef struct { int lock_ticks, shots, hits, n_seek, n_free; double ep_seek, ep_free; } s53_geo;

static s53_geo s53_geometry(const bot_profile *prof, double dist, int block)
{
    bot_map *m = new_map();
    sim_world *w;
    s53_geo r;
    int t, k, hits0;
    memset(&r, 0, sizeof r);
    for (k = 0; k < ST_COUNT; k++) {
        m->vt[k].lock_r = 9.0;
        m->vt[k].eye_h = 18.0;
        m->vt[k].aim_h = 10.0;
        m->vt[k].muzzle_h[0] = m->vt[k].muzzle_h[1] = 12.5;
        m->vt[k].valid |= BOT_VD_LOCKR | BOT_VD_GEO;
    }
    bot_mission_init(m, 53);
    w = new_world(m, 5310u + (uint32_t)dist + (uint32_t)block, 600.0);
    w->lock_game = 1;
    w->lock_block = block;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, dist, BOT_PI);
    sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    k = w->vt[0].shots;
    hits0 = w->vt[0].hits;
    for (t = 0; t < 20 * 20; t++) {
        double gx = w->vt[5].x - w->vt[0].x, gz = w->vt[5].z - w->vt[0].z, gd = sqrt(gx * gx + gz * gz);
        double g0 = sim_ground(w, w->vt[0].x, w->vt[0].z), g5 = sim_ground(w, w->vt[5].x, w->vt[5].z);
        double e_eye = bot_atan2(g5 + 10.0 - (g0 + 18.0), gd), e_muz = bot_atan2(g5 + 10.0 - (g0 + 12.5), gd);
        sim_step(w);
        r.lock_ticks += w->vt[0].lock == 5;
        if (w->vt[0].lock != 5 && w->bot[0].nolock_since >= 0 && t > 40) { /* ohne Lock, Arm eingeschwungen */
            if (!block && (int)w->tick - w->bot[0].nolock_since < 20) { r.ep_seek += fabs(w->vt[0].arm_pitch - e_eye); r.n_seek++; }
            if (block && (int)w->tick - w->bot[0].nolock_since >= 40) { r.ep_free += fabs(w->vt[0].arm_pitch - e_muz); r.n_free++; }
        }
    }
    r.shots = w->vt[0].shots - k;
    r.hits = w->vt[0].hits - hits0;
    if (r.n_seek) r.ep_seek /= r.n_seek;
    if (r.n_free) r.ep_free /= r.n_free;
    free(w);
    free(m);
    return r;
}

/* Ausrichtung: Scharfschuetze (nur Fernrohr-Waffe) 700 m vor dem Ziel, Rumpf zum Ziel - die Stellung liegt dahinter (0,55-0,85 x r_eff) */
typedef struct { int rev, off_arm, moving, scope_ticks, shots; } s53_face;

static s53_face s53_facing(const bot_profile *prof, double dist)
{
    bot_map *m = new_map();
    sim_world *w;
    s53_face r;
    int t;
    memset(&r, 0, sizeof r);
    bot_mission_init(m, 53);
    w = new_world(m, 5320u + (uint32_t)dist, 600.0);
    sim_add(w, 0, 0, ST_SNIPER, SIM_CTL_BOT, prof, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, dist, BOT_PI);
    sim_loadout(w, 0, SW_SNIPER, -1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    for (t = 0; t < 20 * 40; t++) {
        double tb = bot_atan2(w->vt[5].x - w->vt[0].x, w->vt[5].z - w->vt[0].z);
        int before = w->vt[0].shots;
        sim_step(w);
        if (fabs(w->vt[0].speed) > 1.0) {
            r.moving++;
            r.off_arm += fabs(bot_wrap(tb - w->vt[0].yaw)) > m->vcaps[ST_SNIPER].arm_range;
        }
        r.scope_ticks += w->vt[0].scope;
        r.shots += w->vt[0].shots > before;
    }
    r.rev = (int)w->bot[0].ctr.face_rev;
    free(w);
    free(m);
    return r;
}

static void s53_engage(void)
{
    static const int wpn[3] = { SW_MG, SW_CANNON, SW_LONG };
    static const char *wn[3] = { "MG 400 m", "Kanone 800 m", "Langrohr 1200 m" };
    int prof, i, bad = 0;
    /* --- Anfahrt je Waffe und Stufe: weit vom Ziel nur Stellungen auf meiner Seite, keine Flanke allein ausserhalb der Reichweite */
    for (prof = BOT_PROFILE_VETERAN; prof <= BOT_PROFILE_GODLIKE; prof++)
        for (i = 0; i < 3; i++) {
            s53_appr r = s53_approach(P(prof), wpn[i], 1900.0);
            int ok = r.reached && r.goal_behind == 0 && r.flank_far == 0;
            printf("  S53 Anfahrt %s %s: in Reichweite nach %.1f s, %d Ticks weit (> 1,3 x r_max %.0f m), Stellung im Ruecken %d, Flanke weit %d%s\n",
                   P(prof)->name, wn[i], r.t_reach, r.ticks_far, r.rmax, r.goal_behind, r.flank_far, ok ? "" : "  <- FEHLT");
            bad += !ok;
        }
    CHECK(bad == 0, "S53 Anfahrt auf Kampfdistanz auf der eigenen Seite: %d Faelle mit Stellung im Ruecken/Flanke weit/nicht erreicht", bad);

    /* --- Zielgeometrie: Lock-Suche zielt vom Augenknoten auf den Zielknoten, freies Feuer vom Abschusspunkt; 80 m (hier waeren 14/9 m
     * schon 0,05 rad daneben) und 250 m */
    bad = 0;
    for (prof = BOT_PROFILE_VETERAN; prof <= BOT_PROFILE_GODLIKE; prof++) {
        double d;
        for (d = 80.0; d <= 250.0; d += 170.0) {
            s53_geo g = s53_geometry(P(prof), d, 0), f = s53_geometry(P(prof), d, 1);
            int ok = g.lock_ticks > 0 && g.shots >= 3 && f.shots >= 3 && (g.n_seek == 0 || g.ep_seek < 0.012) && f.n_free > 0 && f.ep_free < 0.012;
            printf("  S53 Geometrie %s %.0f m: Lock %d Ticks, %d Schuss/%d Treffer; Lock-Suche Nick-Ablage %.4f rad (%d); ohne Lock %d Schuss/%d Treffer, "
                   "Nick-Ablage zum Abschuss-Strahl %.4f rad (%d)%s\n", P(prof)->name, d, g.lock_ticks, g.shots, g.hits, g.ep_seek, g.n_seek, f.shots, f.hits,
                   f.ep_free, f.n_free, ok ? "" : "  <- FEHLT");
            bad += !ok;
        }
    }
    CHECK(bad == 0, "S53 Zielgeometrie je VT-Typ: %d Faelle", bad);

    /* --- Ausrichtung: Stellungswechsel nach hinten rueckwaerts, das Ziel bleibt im Armbereich */
    bad = 0;
    for (prof = BOT_PROFILE_VETERAN; prof <= BOT_PROFILE_GODLIKE; prof++) {
        s53_face r = s53_facing(P(prof), 700.0);
        int ok = r.rev > 20 && r.off_arm * 10 <= r.moving && r.shots >= 1;
        printf("  S53 Ausrichtung %s: rueckwaerts %d Ticks, in Fahrt %d Ticks davon Ziel ausserhalb des Armbereichs %d, Fernrohr %d Ticks, %d Schuss%s\n",
               P(prof)->name, r.rev, r.moving, r.off_arm, r.scope_ticks, r.shots, ok ? "" : "  <- FEHLT");
        bad += !ok;
    }
    CHECK(bad == 0, "S53 Ausrichtung im Kontakt: %d Faelle", bad);
}
