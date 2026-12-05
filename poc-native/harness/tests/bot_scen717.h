/* bot_scen717.h - W717 BOT-NOFIRE (Nutzer 4.12.: Godlike-Bots standen vor dem Gegner, zielten, schossen nicht):
 * S52 Nick-Konvention LoC (Hebel -> VT+0x278 -> Spiel-Strahl trifft den gewollten Hoehenwinkel), Ziel im Lock und in Reichweite -> Feuer
 * (alle Stufen, Godlike und Godlike-Grenzwerte, Kanone/teure ungelenkte/gelenkte Waffe, Ziel erhoeht), Lock unmoeglich -> ungelenkt frei
 * bzw. Wechsel weg von der Lenkrakete, Fernrohr-Waffe unter gegnerischem Lock -> andere Waffe schiesst. Ersatzwelt mit Lock wie
 * FUN_000B4C90 (lock_game: Strahl in Gier und Nick im Radius max(R, 0,004364 * d * R)). */
#include "loc_bot_arm.h"

/* Hoehenwinkel e ueber Hebel und Spielgesetz anfahren (Lage-Hebel, Arm laeuft mit hoechstens 0,0524 rad/Tick nach) */
static double s52_ray_elev(double e)
{
    double raw = 0.0;
    int t;
    for (t = 0; t < 400; t++) {
        int h = bot_arm_lever(e, loc_arm_elev(raw), LOC_BOT_AIM_Y_PER_UNIT, 0.2387, 0.0524, 127);
        raw = bot_arm_step(raw, h, LOC_ARM_PITCH_PER_LEVER, 0.2387, 0.0524); /* Spielgesetz auf VT+0x278 (Hebel y > 0 -> positiv) */
    }
    return asin(loc_arm_ray_y(raw));
}

typedef struct { int first, shots, lock_ticks, shots_w[SW_COUNT], locks, main_ticks[3]; uint32_t fs[BOT_FS_COUNT]; double ey, ep; } s52_res;

/* Bot (Platz 0, Profil prof) gegen stehendes Ziel (Platz 5, ohne Munition) auf dist m, Ziel um rise m erhoeht; 20 s nach der Startsequenz */
static s52_res s52_duel(const bot_profile *prof, int w0, int w1, double dist, double rise, int block, int locked_by)
{
    bot_map *m = new_map();
    sim_world *w;
    s52_res r;
    int t, k;
    memset(&r, 0, sizeof r);
    r.first = -1;
    for (k = 0; k < ST_COUNT; k++) { m->vt[k].lock_r = 9.0; m->vt[k].valid |= BOT_VD_LOCKR; }
    /* teure ungelenkte Waffe wie HVM-la (1000 Schaden, 15 Schuss: Kosten 0,97) */
    m->weapon[SW_LONG].damage = 1000.0;
    m->weapon[SW_LONG].mag = 15;
    m->weapon[SW_LONG].mags = 1;
    if (rise > 0.0) sim_map_hill(m, 0.0, dist, rise, 120.0);
    bot_mission_init(m, 52);
    w = new_world(m, 5200u + (uint32_t)(dist + rise), 600.0);
    w->lock_game = 1;
    w->lock_block = block;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, dist, BOT_PI);
    sim_loadout(w, 0, w0, w1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    k = w->vt[0].shots;
    memcpy(r.shots_w, w->vt[0].shots_w, sizeof r.shots_w);
    for (t = 0; t < 20 * 20; t++) {
        int before = w->vt[0].shots;
        if (locked_by) w->vt[5].lock = 0;
        sim_step(w);
        if (w->vt[0].shots > before && r.first < 0) r.first = t;
        r.lock_ticks += w->vt[0].lock == 5;
        { /* Arm gegen Zielmitte (Gier/Nick, Mittel der Betraege) */
            double gx = w->vt[5].x - w->vt[0].x, gz = w->vt[5].z - w->vt[0].z, gd = sqrt(gx * gx + gz * gz);
            double gy = (sim_ground(w, w->vt[5].x, w->vt[5].z) + m->vm.target_height) - (sim_ground(w, w->vt[0].x, w->vt[0].z) + m->vm.weapon_height);
            r.ey += fabs(bot_wrap(w->vt[0].yaw + w->vt[0].arm_rel - bot_atan2(gx, gz))) / 400.0;
            r.ep += fabs(w->vt[0].arm_pitch - bot_atan2(gy, gd)) / 400.0;
        }
        if (w->vt[0].active_main >= 0 && w->vt[0].active_main < 3) r.main_ticks[w->vt[0].active_main]++;
    }
    r.locks = (int)w->bot[0].ctr.locks;
    memcpy(r.fs, w->bot[0].ctr.fstate, sizeof r.fs);
    r.shots = w->vt[0].shots - k;
    for (k = 0; k < SW_COUNT; k++) r.shots_w[k] = w->vt[0].shots_w[k] - r.shots_w[k];
    free(w);
    free(m);
    return r;
}

static void s52_why(const s52_res *r)
{
    printf("      Arm-Ablage Gier %.4f Nick %.4f rad\n", r->ey, r->ep);
    printf("      Lock-Druecke %d, Slot-Ticks %d/%d/%d, Lage feuer %u ziel0 %u reakt %u salve %u flanke %u sicht %u lock %u lohnt %u reichweite %u "
           "treffer %u arm %u leer %u\n", r->locks, r->main_ticks[0], r->main_ticks[1], r->main_ticks[2], r->fs[BOT_FS_FIRE], r->fs[BOT_FS_NOTGT],
           r->fs[BOT_FS_REACT], r->fs[BOT_FS_BURST], r->fs[BOT_HOLD_FLANK], r->fs[BOT_HOLD_UNSEEN], r->fs[BOT_HOLD_NOLOCK], r->fs[BOT_HOLD_WORTH],
           r->fs[BOT_HOLD_RANGE], r->fs[BOT_HOLD_PHIT], r->fs[BOT_HOLD_AIM], r->fs[BOT_FS_NOWPN]);
}

static void s52_lock_fire(void)
{
    static const int wpn[3] = { SW_CANNON, SW_LONG, SW_MISSILE };
    static const char *wn[3] = { "Kanone", "teuer ungelenkt", "Lenkrakete" };
    bot_profile edge;
    double e, worst = 0.0;
    int prof, i, bad = 0;
    s52_res r;

    /* --- Nick-Konvention: Spiel-Strahl trifft den gewollten Hoehenwinkel (vor W717 gespiegelt) */
    for (e = -0.5; e <= 0.5001; e += 0.05) {
        double got = s52_ray_elev(e);
        if (fabs(got - e) > worst) worst = fabs(got - e);
    }
    printf("  S52 Nick LoC: Hebel -> VT+0x278 -> Strahl, groesste Abweichung %.4f rad (-0,5..0,5 rad)\n", worst);
    CHECK(worst < 0.01, "S52 Nick-Konvention LoC: Strahl weicht %.4f rad vom Hoehenwinkel ab", worst);

    /* --- Ziel im Lock und in Reichweite -> Feuer: alle Stufen, Godlike-Grenzwerte (Reaktion 0, Streuung 0), Ziel 300 m und 25 m erhoeht */
    edge = *P(BOT_PROFILE_GODLIKE);
    edge.reaction_s = 0.0;
    edge.aim_spread = 0.0;
    edge.evade_reaction_s = 0.0;
    for (prof = 0; prof <= BOT_PROFILE_GODLIKE + 1; prof++) {
        const bot_profile *pp = prof <= BOT_PROFILE_GODLIKE ? P(prof) : &edge;
        for (i = 0; i < 3; i++) {
            int ok;
            r = s52_duel(pp, wpn[i], -1, 300.0, 25.0, 0, 0);
            ok = r.lock_ticks > 0 && r.first >= 0 && r.first * 0.05 <= pp->reaction_s + 3.0 && r.shots >= 3;
            printf("  S52 %s %s: Lock %d Ticks, erster Schuss %.1f s, %d Schuss in 20 s%s\n", prof <= BOT_PROFILE_GODLIKE ? pp->name : "Godlike-Grenzwerte",
                   wn[i], r.lock_ticks, r.first * 0.05, r.shots, ok ? "" : "  <- FEHLT");
            if (!ok) s52_why(&r);
            bad += !ok;
        }
    }
    CHECK(bad == 0, "S52 Ziel im Lock und in Reichweite -> Feuer: %d Faelle ohne Feuer", bad);

    /* --- Lock unmoeglich: teure ungelenkte Waffe schiesst nach der Lock-Wartezeit frei; Lenkrakete + Kanone -> Kanone */
    bad = 0;
    for (prof = 1; prof <= BOT_PROFILE_GODLIKE; prof++) {
        int ok;
        r = s52_duel(P(prof), SW_LONG, -1, 300.0, 0.0, 1, 0);
        ok = r.first >= 0 && r.first * 0.05 <= P(prof)->reaction_s + 20 * 0.05 + 3.0 /* BOT_LOCK_WAIT */ && r.shots >= 3;
        printf("  S52 %s ohne Lock, teuer ungelenkt: erster Schuss %.1f s, %d Schuss%s\n", P(prof)->name, r.first * 0.05, r.shots, ok ? "" : "  <- FEHLT");
        bad += !ok;
        r = s52_duel(P(prof), SW_MISSILE, SW_CANNON, 300.0, 0.0, 1, 0);
        ok = r.shots_w[SW_CANNON] >= 3;
        printf("  S52 %s ohne Lock, Lenkrakete + Kanone: Kanone %d Schuss, Rakete %d%s\n", P(prof)->name, r.shots_w[SW_CANNON], r.shots_w[SW_MISSILE],
               ok ? "" : "  <- FEHLT");
        if (!ok) s52_why(&r);
        bad += !ok;
    }
    CHECK(bad == 0, "S52 Lock unmoeglich: %d Faelle ohne Feuer", bad);

    /* --- Fernrohr-Waffe, Gegner hat mich aufgeschaltet (kein Fernrohr, in Bewegung bleiben): die Kanone schiesst */
    bad = 0;
    for (prof = 1; prof <= BOT_PROFILE_GODLIKE; prof++) {
        int ok;
        r = s52_duel(P(prof), SW_SNIPER, SW_CANNON, 400.0, 0.0, 0, 1);
        ok = r.shots >= 3;
        printf("  S52 %s gelockt, Fernrohr + Kanone auf 400 m: %d Schuss (Kanone %d)%s\n", P(prof)->name, r.shots, r.shots_w[SW_CANNON], ok ? "" : "  <- FEHLT");
        bad += !ok;
    }
    CHECK(bad == 0, "S52 Fernrohr unter Lock: %d Faelle ohne Feuer", bad);

    /* --- nur Fernrohr-Waffe, Ziel 600 m, niemand lockt mich: kein eigener Lock, Fernrohr, Schuss (Ersatzwelt wie das Spiel: kein Fernrohr
     * unter eigenem Lock - vorher lockte der Bot zuerst und das Fernrohr kam nie, Lauf M_A2N) */
    bad = 0;
    for (prof = 1; prof <= BOT_PROFILE_GODLIKE; prof++) {
        int ok;
        r = s52_duel(P(prof), SW_SNIPER, -1, 600.0, 0.0, 0, 0);
        ok = r.shots >= 2;
        printf("  S52 %s nur Fernrohr-Waffe auf 600 m: %d Schuss, erster nach %.1f s, eigener Lock %d Ticks%s\n", P(prof)->name, r.shots,
               r.first * 0.05, r.lock_ticks, ok ? "" : "  <- FEHLT");
        if (!ok) s52_why(&r);
        bad += !ok;
    }
    CHECK(bad == 0, "S52 Fernrohr-Waffe allein: %d Faelle ohne Feuer", bad);
}
