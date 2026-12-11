/* bot_scen730.h - W730 BOT-AIM-GROUND (Nutzer 5.12.: "oft auf den Boden geschossen, mit einer dicken Kanone, ich hoffe sie nutzen Lock-on"):
 * S58 Ersatzwelt mit dem Rohrmodell des Spiels (vm.aim_rmax: Zielpunkt mit Lock = Zielknoten, ohne Lock Augenknoten + Strahl x r_max,
 * Elevation ballistisch darauf, Steilfeuer hoher Ast nur zwischen aim_min und r_max) und Direktfeuer nur mit Lock (vm.lock_fire), Lock wie
 * FUN_000B4C90 (lock_game), Zielgeometrie wie im Spiel (Auge 18 m, Zielknoten 14 m, Muendung 13 m):
 *  - schwere Direktfeuer-Kanone mit Abfall (Flugbahntyp 2, g 16): kein Steilfeuer, Lock gesucht (Arm auf dem Lock-Strahl) und genutzt, trifft;
 *  - dieselbe Kanone ohne moeglichen Lock: freies Feuer nach der Wartezeit mit der Strahl-Elevation des Spielmodells trifft das stehende Ziel;
 *  - Haubitze (Flugbahntyp 0, wie 370-Hw): Lock gesucht, Feuer nur unter Lock, Granaten am Ziel; ohne Lock kein Schuss; naeher als aim_min
 *    kein Schuss; Ersatzwelt ohne Spielmodell unveraendert (Rohr folgt dem Arm, eigene Elevation). Erfundene Werte. */

int bot_ballistic_pitch(double v, double g, double d, double h, int high, double *pitch);                    /* bot_caps.c */
int bot_aim_ray_pitch(double v, double g, double L, double e, double d, double h, double lim, double *th); /* bot_caps.c (W730) */

typedef struct { int shots, hits, lock_ticks, locks, first, cls, indirect, close_shots; double near_sum, imp_sum, imp_max; int near_n, imp_n; uint32_t fs[BOT_FS_COUNT]; double pe; int pe_n; } s58_res;

static int s58_was[SIM_PROJ];
static double s58_lx[SIM_PROJ], s58_lz[SIM_PROJ];

/* Bot (Platz 0, Profil prof, Waffe w0 in Slot 0 bzw. Nebenwaffe) gegen stehendes Ziel (Platz 5) auf dist m; game = Spielmodell an; block = kein Lock */
static s58_res s58_duel(const bot_profile *prof, int kind, double dist, int game, int block)
{
    bot_map *m = new_map();
    sim_world *w;
    s58_res r;
    int t, k, s0, wi = kind == 0 ? SW_LONG : SW_ARTY;
    memset(&r, 0, sizeof r);
    r.first = -1;
    for (k = 0; k < ST_COUNT; k++) {
        m->vt[k].lock_r = 9.0;
        m->vt[k].eye_h = 18.0;
        m->vt[k].aim_h = 14.0;
        m->vt[k].muzzle_h[0] = m->vt[k].muzzle_h[1] = 13.0;
        m->vt[k].valid |= BOT_VD_LOCKR | BOT_VD_GEO;
    }
    if (kind == 0) { /* schwere Kanone mit Abfall: Flugbahntyp 2 (flach), 150 m/s, g 16 m/s^2, 1000 m - kein Steilfeuer */
        bot_weapon_data *wd = &m->weapon[SW_LONG];
        wd->v_proj = 150.0;
        wd->gravity = 16.0;
        wd->r_max = 1000.0;
        wd->spread_deg = 0.3;
        wd->traj = 2;
        wd->valid |= BOT_WD_TRAJ;
    } else { /* Haubitze wie 370-Hw: Flugbahntyp 0, 500 m/s, g 125, 210-2000 m, Auto-Elevation ab 900 m (Streuung 0,3 Grad) */
        bot_weapon_data *wd = &m->weapon[SW_ARTY];
        wd->v_proj = 500.0;
        wd->gravity = 125.0;
        wd->r_min = 210.0;
        wd->r_max = 2000.0;
        wd->aim_min = 900.0;
        wd->spread_deg = 0.3;
        wd->traj = 0;
        wd->valid |= BOT_WD_TRAJ | BOT_WD_AIMMIN;
    }
    if (game) { m->vm.aim_rmax = 1; m->vm.lock_fire = 1; m->vm.lock_range = 2500.0; m->vm.lock_lead = 0.0; }
    bot_mission_init(m, 57);
    r.cls = m->wcaps[wi].cls;
    r.indirect = m->wcaps[wi].indirect;
    w = new_world(m, 5700u + (uint32_t)dist + (uint32_t)(kind * 7 + game * 3 + block), 600.0);
    w->lock_game = 1;
    w->lock_block = block;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, dist, BOT_PI);
    if (kind == 0) sim_loadout(w, 0, SW_LONG, -1, -1, -1);
    else sim_loadout(w, 0, -1, -1, SW_ARTY, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    s0 = w->vt[0].shots;
    r.hits = -w->vt[0].hits; /* Flaechenwirkung zaehlt nur hier */
    memset(s58_was, 0, sizeof s58_was);
    for (t = 0; t < 20 * 40; t++) {
        int before = w->vt[0].shots;
        for (k = 0; k < SIM_PROJ; k++) { /* Einschlag = letzte Lage vor dem Flugende, waagrechter Abstand zum Ziel */
            if (w->proj[k].alive && w->proj[k].owner == 0) { s58_was[k] = 1; s58_lx[k] = w->proj[k].x; s58_lz[k] = w->proj[k].z; }
        }
        sim_step(w);
        for (k = 0; k < SIM_PROJ; k++) {
            if (s58_was[k] && !w->proj[k].alive) {
                double dd = sqrt((s58_lx[k] - w->vt[5].x) * (s58_lx[k] - w->vt[5].x) + (s58_lz[k] - w->vt[5].z) * (s58_lz[k] - w->vt[5].z));
                r.imp_sum += dd;
                r.imp_n++;                if (dd > r.imp_max) r.imp_max = dd;
                s58_was[k] = 0;
            }
        }
        if (w->vt[0].shots > before && r.first < 0) r.first = t;
        if (w->vt[0].shots > before && vdist(w, 0, 5) < 900.0) r.close_shots++; /* W810: Abzug naeher als aim_min (Haubitze im Spielmodell) */
        r.lock_ticks += w->vt[0].lock == 5;
        if (w->vt[0].lock != 5 && !block) { /* Lock-Suche: Arm-Nick gegen den Lock-Strahl Augenknoten -> Zielknoten */
            double gd = vdist(w, 0, 5), gy = 14.0 - 18.0;
            r.pe += fabs(w->vt[0].arm_pitch - bot_atan2(gy, gd));
            r.pe_n++;
        }
        for (k = 0; k < SIM_PROJ; k++) { /* Geschosse der Waffe: kleinster Abstand zum Zielknoten (nur fliegende) */
            const sim_proj *pr = &w->proj[k];
            if (pr->alive && pr->owner == 0) {
                double dx = pr->x - w->vt[5].x, dz = pr->z - w->vt[5].z, dy = pr->y - 14.0, d = sqrt(dx * dx + dy * dy + dz * dz);
                if (d < 40.0) { r.near_sum += d; r.near_n++; }
            }
        }
    }
    r.locks = (int)w->bot[0].ctr.locks;
    memcpy(r.fs, w->bot[0].ctr.fstate, sizeof r.fs);
    r.shots = w->vt[0].shots - s0;
    r.hits += w->vt[0].hits;
    free(w);
    free(m);
    return r;
}

static void s58_why(const s58_res *r)
{
    printf("      Lock-Druecke %d, Lock %d Ticks, Nick-Ablage zur Lock-Suche %.4f rad, Lage feuer %u lock %u reichweite %u treffer %u arm %u\n", r->locks,
           r->lock_ticks, r->pe_n ? r->pe / r->pe_n : 0.0, r->fs[BOT_FS_FIRE], r->fs[BOT_HOLD_NOLOCK], r->fs[BOT_HOLD_RANGE], r->fs[BOT_HOLD_PHIT],
           r->fs[BOT_HOLD_AIM]);
}

static void s58_aim_ground(void)
{
    int prof, bad = 0, ok;
    s58_res r;
    /* --- Rohrmodell des Spiels, rein: Strahl-Elevation fuer freies Feuer (Auge 5 m ueber der Muendung, flache Bahn auf Auge + Strahl x r_max) */
    {
        static const double V[3] = { 150.0, 210.0, 180.0 }, G[3] = { 16.0, 1.0, 1.0 }, L[3] = { 1000.0, 1200.0, 500.0 };
        double worst = 0.0, d;
        int i, nok = 0, n = 0;
        for (i = 0; i < 3; i++)
            for (d = 100.0; d <= L[i]; d += 100.0) {
                double th, h = (i == 1 ? -20.0 : 1.0), X, Y, ph, c, yd;
                n++;
                if (!bot_aim_ray_pitch(V[i], G[i], L[i], 5.0, d, h, 0.78, &th)) continue;
                X = L[i] * bot_cos(th);
                Y = 5.0 + L[i] * bot_sin(th);
                if (!bot_ballistic_pitch(V[i], G[i], X, Y, 0, &ph)) continue;
                c = bot_cos(ph);
                yd = d * bot_sin(ph) / c - G[i] * d * d / (2.0 * V[i] * V[i] * c * c);
                if (fabs(yd - h) > worst) worst = fabs(yd - h);
                nok++;
            }
        printf("  S58 Strahl-Elevation (Spielmodell): %d/%d Faelle loesbar, groesste Bahnablage am Ziel %.3f m\n", nok, n, worst);
        CHECK(nok == n && worst < 0.5, "S58 Strahl-Elevation: %d/%d loesbar, Ablage %.3f m", nok, n, worst);
    }
    /* --- schwere Direktfeuer-Kanone mit Abfall: kein Steilfeuer, Lock gesucht und genutzt, Treffer (alle Stufen ab Veteran) */
    for (prof = 1; prof <= BOT_PROFILE_GODLIKE; prof++) {
        r = s58_duel(P(prof), 0, 500.0, 1, 0);
        ok = !r.indirect && r.lock_ticks > 0 && r.shots >= 3 && r.hits * 2 >= r.shots && (r.pe_n == 0 || r.pe / r.pe_n < 0.03);
        printf("  S58 %s schwere Kanone (150 m/s, g 16, flach) 500 m, Spielmodell: Klasse %d steil %d, Lock %d Ticks, %d Schuss / %d Treffer, Nick zur Lock-Suche %.4f rad%s\n",
               P(prof)->name, r.cls, r.indirect, r.lock_ticks, r.shots, r.hits, r.pe_n ? r.pe / r.pe_n : 0.0, ok ? "" : "  <- FEHLT");
        if (!ok) s58_why(&r);
        bad += !ok;
    }
    CHECK(bad == 0, "S58 schwere Kanone mit Abfall: %d Faelle ohne Lock-Feuer/Treffer", bad);
    /* --- dieselbe Kanone, Lock unmoeglich: freies Feuer nach der Wartezeit mit der Strahl-Elevation trifft das stehende Ziel */
    bad = 0;
    for (prof = 2; prof <= BOT_PROFILE_GODLIKE; prof++) {
        r = s58_duel(P(prof), 0, 400.0, 1, 1);
        ok = r.shots >= 3 && r.hits * 2 >= r.shots;
        printf("  S58 %s schwere Kanone ohne Lock 400 m, Spielmodell: %d Schuss / %d Treffer%s\n", P(prof)->name, r.shots, r.hits, ok ? "" : "  <- FEHLT");
        if (!ok) s58_why(&r);
        bad += !ok;
    }
    CHECK(bad == 0, "S58 freies Feuer mit Strahl-Elevation: %d Faelle ohne Treffer", bad);
    /* --- Haubitze im Spielmodell: Lock gesucht, Feuer nur unter Lock, Granaten am Ziel; ohne Lock kein Schuss; naeher als aim_min kein Schuss */
    bad = 0;
    for (prof = 1; prof <= BOT_PROFILE_GODLIKE; prof++) {
        s58_res nl, cl;
        r = s58_duel(P(prof), 1, 1300.0, 1, 0);
        nl = s58_duel(P(prof), 1, 1300.0, 1, 1);
        cl = s58_duel(P(prof), 1, 600.0, 1, 0);
        /* W810: Start 600 m - mit Kampfentfernung faehrt die Haubitze ueber aim_min hinaus zurueck und schiesst dort; geprueft wird der Abzug unter aim_min */
        ok = r.indirect && r.lock_ticks > 0 && r.shots >= 3 && r.hits * 2 >= r.shots && nl.shots == 0 && cl.close_shots == 0;
        printf("  S58 %s Haubitze 1300 m, Spielmodell: Lock %d Ticks, %d Schuss / %d Treffer, Einschlag im Mittel %.0f m (max %.0f) vom Ziel; "
               "ohne Lock %d Schuss; Start 600 m: %d Schuss, davon unter aim_min %d%s\n", P(prof)->name, r.lock_ticks, r.shots, r.hits,
               r.imp_n ? r.imp_sum / r.imp_n : -1.0, r.imp_max, nl.shots, cl.shots, cl.close_shots, ok ? "" : "  <- FEHLT");
        if (!ok) { s58_why(&r); s58_why(&nl); }
        bad += !ok;
    }
    CHECK(bad == 0, "S58 Haubitze nur unter Lock: %d Faelle falsch", bad);
    /* --- Ersatzwelt ohne Spielmodell: Haubitze wie bisher (eigene Elevation, Feuer ohne Lock; Treffsicherheit dort pruefen S6/S54) */
    r = s58_duel(P(BOT_PROFILE_ACE), 1, 1300.0, 0, 1);
    printf("  S58 Ass Haubitze 1300 m ohne Spielmodell, ohne Lock: %d Schuss / %d Treffer, Einschlag im Mittel %.0f m vom Ziel\n", r.shots, r.hits,
           r.imp_n ? r.imp_sum / r.imp_n : -1.0);
    CHECK(r.shots >= 3, "S58 Haubitze ohne Spielmodell schiesst ohne Lock: %d Schuss", r.shots);
}
