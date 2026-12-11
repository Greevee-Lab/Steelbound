/* bot_scen733.h - W733 BOT-MISSILES (Nutzer 5.12.: "oft auf den Boden geschossen"; W730: Lenkraketen enden zu 33-51 % im Boden, MLR-Salven
 * trafen nicht): S59 Ersatzwelt mit dem Lenk- und Zuendermodell des Spiels (vm.aim_rmax + BOT_WD_GUIDE, bot_sim.c game_step):
 *  - Lenkrakete (FUN_000CBAA0): 11 Ticks geradeaus, dann Verfolgung des Zielknotens mit der Wenderate der Lenkklasse, Suchkegel, Chaff-Wolke des
 *    Ziels naeher als 500 m = getaeuscht (Zielpunkt 50 m daneben/darunter);
 *  - Luftzerleger (Mehrfachraketen, FUN_000D6940): das Spiel zielt unter Lock 100 m ueber den Zielknoten, die Rakete zerlegt sich nach aim_min
 *    Flugweg <= burst_r/2 waagrecht vom Ziel und trifft jeden VT darunter bis burst_r.
 * Faelle: Lenkrakete hinter einer Kuppe (Auge sieht das Ziel, die Linie Muendung -> Zielknoten nicht) -> kein Schuss in die Kuppe, ohne Kuppe
 * Treffer; Lenkrakete gegen eine aktive Chaff-Wolke -> wartet, danach Treffer, keine Taeuschung; langsam drehende Lenkrakete (Klasse 1) gegen ein
 * nahes querfahrendes Ziel -> kein Schuss, gegen ein stehendes Ziel Treffer; Mehrfachraketen unter Lock auf 900 m -> Zerlegung am Ziel, Schaden;
 * auf 300 m (< aim_min - burst_r/2) kein Schuss. Erfundene Werte nach den Spieltabellen (As-mis, DL-GM, 8-MLR). */

typedef struct { int shots, hits, decoyed, ground, lock_ticks, cloud_shots, early, close_shots, mlr_close; double dmg; uint32_t fs[BOT_FS_COUNT]; } s59_res;

enum { S59_GM = 0, S59_SLOW, S59_MLR };
enum { S59_RIDGE = 1, S59_CHAFF = 2, S59_CROSS = 4, S59_NOLOCK = 8, S59_MGEMPTY = 16 };

static void s59_weapons(bot_map *m, int kind)
{
    bot_weapon_data *wd = &m->weapon[kind == S59_MLR ? SW_SALVO : SW_MISSILE];
    if (kind == S59_GM) { /* wie As-mis: Klasse 3 (1,5 Grad je Tick, Kegel 60 Grad), 36 m/s x bis 4 (x 1,05 je Tick), 1500 m */
        wd->v_proj = 36.0; wd->v_max_f = 4.0; wd->accel_f = 1.05; wd->r_max = 1500.0; wd->guide = 3; wd->traj = 3;
    } else if (kind == S59_SLOW) { /* wie DL-GM: Klasse 1 (0,2 Grad je Tick, Kegel 45 Grad), 25 m/s x bis 3 (x 1,02), 350 m */
        wd->v_proj = 25.0; wd->v_max_f = 3.0; wd->accel_f = 1.02; wd->r_max = 350.0; wd->guide = 1; wd->traj = 3;
    } else { /* wie 8-MLR: Flugbahntyp 10, 100 m/s, g 1, 8 Raketen, Zuender 7, Wirkradius 150 m, scharf ab 500 m, 1500 m */
        wd->v_proj = 100.0; wd->gravity = 1.0; wd->proj_per_shot = 8; wd->damage = 300.0; wd->spread_deg = 0.5; wd->traj = 10;
        wd->r_min = 150.0; wd->r_max = 1500.0; wd->aim_min = 500.0; wd->fuse = 7; wd->burst_r = 150.0; wd->mag = 4; wd->mags = 2;
        wd->pause_ticks = 100;
        wd->valid |= BOT_WD_AIMMIN;
    }
    if (kind != S59_MLR) { wd->guided = 1; wd->damage = 800.0; wd->spread_deg = 0.0; }
    wd->valid |= BOT_WD_TRAJ | BOT_WD_GUIDE;
}

/* Bot (Platz 0, Ass) gegen Ziel (Platz 5) auf dist m im Spielmodell; Optionen S59_*; close_shots = Schuesse, waehrend das Ziel naeher als lim war */
static s59_res s59_duel(const bot_profile *prof, int kind, double dist, int opt, double lim)
{
    bot_map *m = new_map();
    sim_world *w;
    s59_res r;
    int t, k, s0, ws = kind == S59_MLR ? SW_SALVO : SW_MISSILE, was[SIM_PROJ], dec[SIM_PROJ];
    double hp0;
    memset(&r, 0, sizeof r);
    for (k = 0; k < ST_COUNT; k++) { /* Auge 20 m, Zielknoten 14 m, Muendung 10 m (Spiel: Auge 16-21, Abschuss 10-15 m) */
        m->vt[k].lock_r = 9.0;
        m->vt[k].eye_h = 20.0;
        m->vt[k].aim_h = 14.0;
        m->vt[k].muzzle_h[0] = m->vt[k].muzzle_h[1] = 10.0;
        m->vt[k].valid |= BOT_VD_LOCKR | BOT_VD_GEO;
    }
    s59_weapons(m, kind);
    /* Kuppe in der Mitte: 15 m hoch, breit - die Linie Auge (20 m) -> Zielknoten (14 m) liegt dort bei ~17 m (frei, Lock geht), Muendung
     * (10 m) -> Zielknoten bei ~12 m (verdeckt) */
    if (opt & S59_RIDGE) sim_map_hill(m, 0.0, 0.5 * dist, 15.0, 80.0);
    m->vm.aim_rmax = 1; m->vm.lock_fire = 1; m->vm.lock_range = 2500.0; m->vm.lock_lead = 0.0;
    bot_mission_init(m, 59);
    w = new_world(m, 5900u + (uint32_t)dist + (uint32_t)(kind * 11 + opt * 3), 600.0);
    w->lock_game = 1;
    w->lock_block = (opt & S59_NOLOCK) != 0;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, dist, BOT_PI);
    if (kind == S59_MLR && (opt & S59_MGEMPTY)) { /* MG aktiv mit leerem Magazin, Mehrfachraketen als zweite Nebenwaffe */
        sim_loadout(w, 0, -1, -1, SW_SUBMG, ws);
        w->vt[0].slot[3].mag = w->vt[0].slot[3].reserve = 0;
    } else if (kind == S59_MLR) sim_loadout(w, 0, -1, -1, ws, -1);
    else sim_loadout(w, 0, ws, -1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].chaff = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    if (opt & S59_CROSS) { /* nach dem Start querfahrend 15 m/s: 20 s von x = -150 bis +150 m quer zur Schusslinie */
        w->vt[5].ctl = SIM_CTL_LINE;
        w->vt[5].x = -150.0;
        w->vt[5].z = w->vt[0].z + dist;
        w->vt[5].yaw = 0.5 * BOT_PI;
        w->vt[5].script_speed = 15.0;
        w->vt[5].speed = 15.0;
    }
    if (opt & S59_CHAFF) w->vt[5].chaff_t = 40; /* eine Chaff-Wolke, gerade aufgeplatzt (40 Ticks) */
    s0 = w->vt[0].shots;
    hp0 = w->vt[5].hp;
    w->ground_hits = 0;
    memset(was, 0, sizeof was);
    memset(dec, 0, sizeof dec);
    for (t = 0; t < ((opt & S59_CROSS) ? 20 * 20 : 20 * 45); t++) {
        int before = w->vt[0].shots;
        for (k = 0; k < SIM_PROJ; k++) {
            if (w->proj[k].alive && w->proj[k].owner == 0) { was[k] = 1; dec[k] |= w->proj[k].decoy; }
        }
        sim_step(w);
        for (k = 0; k < SIM_PROJ; k++) {
            if (was[k] && !w->proj[k].alive) { r.decoyed += dec[k]; was[k] = dec[k] = 0; }
        }
        if (w->vt[0].shots > before && w->vt[5].chaff_t > 0) r.cloud_shots += w->vt[0].shots - before;
        if (w->vt[0].shots > before && t < 15) r.early += w->vt[0].shots - before;
        if (w->vt[0].shots > before && vdist(w, 0, 5) < lim) r.close_shots += w->vt[0].shots - before;
        if (vdist(w, 0, 5) < lim && w->vt[0].active_sub >= 3 && w->vt[0].slot[w->vt[0].active_sub].weapon == SW_SALVO) r.mlr_close++;
        r.lock_ticks += w->vt[0].lock == 5;
    }
    memcpy(r.fs, w->bot[0].ctr.fstate, sizeof r.fs);
    r.shots = w->vt[0].shots - s0;
    r.hits = w->vt[0].hits;
    r.ground = w->ground_hits;
    r.dmg = hp0 - w->vt[5].hp;
    free(w);
    free(m);
    return r;
}

static void s59_why(const s59_res *r)
{
    printf("      Lage feuer %u lock %u reichweite %u treffer %u arm %u sicht %u\n", r->fs[BOT_FS_FIRE], r->fs[BOT_HOLD_NOLOCK], r->fs[BOT_HOLD_RANGE],
           r->fs[BOT_HOLD_PHIT], r->fs[BOT_HOLD_AIM], r->fs[BOT_HOLD_UNSEEN]);
}

static void s59_missiles(void)
{
    const bot_profile *ace = P(BOT_PROFILE_ACE);
    s59_res r, f;
    int ok;
    /* --- Lenkrakete hinter einer Kuppe: das Auge sieht das Ziel (Lock), die Linie Muendung -> Zielknoten nicht -> keine Rakete in die Kuppe
     * (der Bot darf sich eine freie Linie suchen); ohne Kuppe Treffer */
    r = s59_duel(ace, S59_GM, 700.0, S59_RIDGE, 0.0);
    f = s59_duel(ace, S59_GM, 700.0, 0, 0.0);
    ok = r.lock_ticks > 0 && r.ground == 0 && f.shots >= 2 && f.hits * 2 >= f.shots && f.ground == 0;
    printf("  S59 Lenkrakete (Klasse 3) 700 m hinter einer Kuppe: Lock %d Ticks, %d Schuss / %d Treffer, %d im Boden; ohne Kuppe %d Schuss / "
           "%d Treffer, %d im Boden%s\n", r.lock_ticks, r.shots, r.hits, r.ground, f.shots, f.hits, f.ground, ok ? "" : "  <- FEHLT");
    if (!ok) { s59_why(&r); s59_why(&f); }
    CHECK(ok, "S59 Lenkrakete hinter Kuppe: %d im Boden (ohne Kuppe %d/%d)", r.ground, f.shots, f.hits);
    /* --- Lenkrakete gegen eine frische Chaff-Wolke: erst feuern, wenn die Rakete 500 m vor dem Ziel erst nach dem Ende der Wolke erreicht -> keine
     * Taeuschung, Treffer (ohne die Regel: Schuss sofort, Rakete nach ~18 Ticks in 500 m, Wolke noch aktiv) */
    r = s59_duel(ace, S59_GM, 560.0, S59_CHAFF, 0.0);
    ok = r.early == 0 && r.shots >= 1 && r.decoyed == 0 && r.hits >= 1;
    printf("  S59 Lenkrakete 560 m, Ziel in einer frischen Chaff-Wolke (40 Ticks): %d Schuss in den ersten 15 Ticks, %d Schuss / %d Treffer, "
           "getaeuscht %d%s\n",
           r.early, r.shots, r.hits, r.decoyed, ok ? "" : "  <- FEHLT");
    if (!ok) s59_why(&r);
    CHECK(ok, "S59 Lenkrakete nicht in Chaff: %d in der Wolke, %d getaeuscht, %d Treffer", r.early, r.decoyed, r.hits);
    /* --- langsam drehende Lenkrakete (Klasse 1, 0,2 Grad je Tick): nahes querfahrendes Ziel nicht (Sucher verliert es), stehendes trifft */
    r = s59_duel(ace, S59_SLOW, 120.0, S59_CROSS, 1e9);
    f = s59_duel(ace, S59_SLOW, 250.0, 0, 0.0);
    ok = r.shots == 0 && f.shots >= 1 && f.hits * 2 >= f.shots;
    printf("  S59 Lenkrakete Klasse 1: 120 m querfahrend 15 m/s %d Schuss; 250 m stehend %d Schuss / %d Treffer%s\n", r.shots, f.shots, f.hits,
           ok ? "" : "  <- FEHLT");
    if (!ok) { s59_why(&r); s59_why(&f); }
    CHECK(ok, "S59 Lenkklasse 1: quer %d Schuss, stehend %d/%d", r.shots, f.shots, f.hits);
    /* --- Mehrfachraketen (Luftzerleger) unter Lock: 900 m Zerlegung am Ziel mit Schaden; keine Salve naeher als aim_min - burst_r/2 (425 m) */
    r = s59_duel(ace, S59_MLR, 900.0, 0, 425.0);
    f = s59_duel(ace, S59_MLR, 300.0, 0, 425.0);
    ok = r.lock_ticks > 0 && r.shots >= 1 && r.hits >= 4 && r.dmg > 0.0 && r.close_shots == 0 && f.close_shots == 0 && f.ground == 0;
    printf("  S59 Mehrfachraketen unter Lock 900 m: Lock %d Ticks, %d Salven, %d Treffer, Schaden %.0f; Start 300 m: %d Salven, davon naeher "
           "als 425 m %d%s\n", r.lock_ticks, r.shots, r.hits, r.dmg, f.shots, f.close_shots, ok ? "" : "  <- FEHLT");
    if (!ok) { s59_why(&r); s59_why(&f); }
    CHECK(ok, "S59 Mehrfachraketen: 900 m %d Salven / %d Treffer, unter 425 m %d Salven", r.shots, r.hits, r.close_shots + f.close_shots);
    /* --- Waffenwahl: MG-Magazin leer, Ziel 240 m - keine Wahl der Mehrfachraketen (unter der Mindestentfernung; im Spiel schoss der gehaltene
     * Nebenabzug sonst die Salve, waehrend VT+0xFB noch das MG meldete) */
    r = s59_duel(ace, S59_MLR, 240.0, S59_MGEMPTY, 425.0);
    ok = r.mlr_close == 0 && r.close_shots == 0;
    printf("  S59 MG leer, Ziel 240 m: %d Ticks Mehrfachraketen gewaehlt, %d Salven%s\n", r.mlr_close, r.close_shots, ok ? "" : "  <- FEHLT");
    if (!ok) s59_why(&r);
    CHECK(ok, "S59 keine Wahl unter der Mindestentfernung: %d Ticks, %d Salven", r.mlr_close, r.close_shots);
}
