/* bot_scen690.h - W690 BOT-ACE: Szenarien 25-28 des Selbsttests (in bot_selftest.c eingebunden; synthetisch).
 * S25 Startpunkt doppelt belegt (Ausparken), S26 Ausweichen nur bei echter Bedrohung (Geschossliste von Hand),
 * S27 Seitenschritt nicht in die Wand, S28 Schwaechen-Zielwahl. */

/* ------------------------------------------------------------------ W690 Szenario 25: Startpunkt doppelt belegt */
static void s25_start_stack(void)
{
    /* Spiel (Laeufe B0av/B0va): Seite 1 startet mit allen fuenf VTs fast auf einem Punkt (0-4 m auseinander). Alle muessen in
     * kurzer Zeit 120 m weit weg sein, ohne Festfahren. Variante 0: Ziel voraus, 1: Ziel hinten. */
    int variant;
    for (variant = 0; variant < 2; variant++) {
        static const double OFF[5] = { 0.0, 2.0, 0.0, 4.0, 3.0 };
        bot_map *m = new_map();
        sim_world *w;
        int t, k, out_t = -1, stuck = 0, park = 0;
        bot_mission_init(m, 25);
        w = new_world(m, 2500u + variant, 600.0);
        w->mode = BOT_MODE_CONQUEST;
        w->n_bases = 1;
        w->base[0].pos.x = 200.0; w->base[0].pos.z = variant ? -900.0 : 900.0; w->base[0].pos.y = 0.0;
        w->base[0].radius = 40.0; w->base[0].owner = -1;
        for (k = 0; k < 5; k++) sim_add(w, k, 0, k % 2 ? ST_LIGHT : ST_MEDIUM, SIM_CTL_BOT, P(k % 3), OFF[k], (double)(k & 1), 0.0);
        for (t = 0; t < 20 * 120; t++) {
            int all = 1;
            sim_step(w);
            for (k = 0; k < 5; k++)
                if (sqrt(w->vt[k].x * w->vt[k].x + w->vt[k].z * w->vt[k].z) < 120.0) all = 0;
            if (all) { out_t = t; break; }
        }
        for (k = 0; k < 5; k++) { stuck += (int)w->bot[k].ctr.stuck; park += (int)w->bot[k].ctr.park_wait; }
        printf("  S25 Startpunkt doppelt Variante %d (Ziel %s): alle 120 m weg nach %.1f s, haengen gesamt %d, Warten %.1f s\n", variant,
               variant ? "hinten" : "voraus", out_t * 0.05, stuck, park * 0.05);
        CHECK(out_t > 0 && out_t < 20 * 45 && stuck <= 2, "S25 Startpunkt doppelt %d: %d Ticks, %d haengen", variant, out_t, stuck);
        free(w);
        free(m);
    }
}

/* ------------------------------------------------------------------ W690 Szenario 26/27: Ausweichen nur bei Bedrohung */
/* Ein Bot (Ass, voller Energie, steht) und ein Geschoss von vorn; die Welt wird von Hand gefuellt (kein Gegner, kein Ziel). */
typedef struct { int dodge_tick, dodge_dir, threats, blind, swap, blocked, steer, hold; } dodge_res;
static dodge_res dodge_case2(bot_map *m, uint16_t weapon, double lat_off, int homing, double v0, double z0)
{
    static bot_state st;
    static bot_world w;
    dodge_res r;
    bot_cmd out;
    int t;
    memset(&r, 0, sizeof r);
    r.dodge_tick = -1;
    bot_init(&st, m, 0, 0, P(BOT_PROFILE_ACE), ST_MEDIUM, 2600u);
    memset(&w, 0, sizeof w);
    w.valid = BOT_W_OWN_POS | BOT_W_OWN_AIM | BOT_W_OWN_HP | BOT_W_OWN_ENERGY | BOT_W_OWN_WEAPONS | BOT_W_VTS | BOT_W_PROJ;
    w.time_left = 300.0;
    w.own.hp = w.own.hp_max = 3200.0;
    w.own.energy = w.own.energy_max = 100.0;
    w.own.active_main = 0;
    w.own.active_sub = 3;
    w.own.lock_target = -1;
    w.own.last_attacker = -1;
    for (t = 0; t < BOT_WSLOTS; t++) w.own.slot[t].weapon = BOT_NONE;
    w.vt[0].present = w.vt[0].alive = 1;
    w.vt[0].type = ST_MEDIUM;
    w.vt[5].present = w.vt[5].alive = 1; /* Schuetze 1200 m voraus (Seite 1), ausserhalb der Sicht ohne Bedeutung */
    w.vt[5].side = 1;
    w.vt[5].type = ST_HEAVY;
    w.vt[5].pos.z = 1200.0;
    w.own.vel.z = v0;
    for (t = 0; t < 90; t++) {
        double z = z0 - 210.0 * t * BOT_TICK_S;
        if (v0 > 0.0 && t > 0) { /* einfache Fahrphysik: Gier aus dem Drehhebel (Drehrate des Typs), Fahrt geradeaus */
            w.own.hull_yaw = bot_wrap(w.own.hull_yaw + (int8_t)out.b[9] / 127.0 * m->vt[ST_MEDIUM].turn_rate * BOT_TICK_S * m->vm.turn_sign);
            w.own.aim_yaw = w.own.hull_yaw;
            w.own.vel.x = v0 * bot_sin(w.own.hull_yaw);
            w.own.vel.z = v0 * bot_cos(w.own.hull_yaw);
            w.own.pos.x += w.own.vel.x * BOT_TICK_S;
            w.own.pos.z += w.own.vel.z * BOT_TICK_S;
            w.vt[0].pos = w.own.pos;
        }
        w.n_proj = z > w.own.pos.z + 5.0 ? 1 : 0;
        w.proj[0].id = 777u;
        w.proj[0].pos.x = lat_off;
        w.proj[0].pos.y = 0.5 * m->vm.target_height;
        w.proj[0].pos.z = z;
        w.proj[0].vel.z = -210.0;
        w.proj[0].age = 1.0 + t * BOT_TICK_S;
        w.proj[0].owner = 5;
        w.proj[0].target = homing ? 0 : -1;
        w.proj[0].guided = homing; /* W727: Lenkrakete */
        w.proj[0].weapon = weapon;
        bot_think(&st, &w, m, t, &out);
        if (r.dodge_tick < 0 && st.evade_until > t) { r.dodge_tick = t; r.dodge_dir = st.evade_dir; }
        if (out.b[5] > 128) r.hold++; /* W690: Pedal-Ticks (Teil-Seitenschritt) */
    }
    r.threats = (int)st.ctr.threats;
    r.blind = (int)st.ctr.dodges_blind;
    r.swap = (int)st.ctr.dodge_swap;
    r.blocked = (int)st.ctr.dodge_blocked;
    r.steer = (int)st.ctr.dodge_steer;
    return r;
}
static dodge_res dodge_case(bot_map *m, uint16_t weapon, double lat_off, int homing, double wall_right)
{
    (void)wall_right;
    return dodge_case2(m, weapon, lat_off, homing, 0.0, 330.0);
}

static void s26_dodge_threat_only(void)
{
    bot_map *m = new_map();
    dodge_res a, b, c, d, e;
    bot_mission_init(m, 26);
    a = dodge_case(m, SW_LONG, -2.0, 0, 0.0);  /* Granate (600 Schaden) knapp links an der Mitte -> ausweichen (rechts) */
    b = dodge_case(m, SW_MG, -2.0, 0, 0.0);    /* MG-Kugel (45 Schaden) gleicher Kurs -> nicht */
    c = dodge_case(m, SW_LONG, -45.0, 0, 0.0); /* Granate 45 m daneben -> keine Bedrohung */
    d = dodge_case(m, SW_MISSILE, 0.0, 1, 0.0);/* Lenkrakete auf mich -> ausweichen */
    e = dodge_case2(m, SW_LONG, -2.0, 0, 20.0, 850.0); /* in Fahrt (20 m/s), Granate von weit vorn -> lenken statt springen */
    printf("  S26 Ausweichen: Granate Tick %d Seite %+d, MG Tick %d, Granate daneben Tick %d (Bedrohungen %d), Rakete Tick %d, blind %d\n",
           a.dodge_tick, a.dodge_dir, b.dodge_tick, c.dodge_tick, c.threats, d.dodge_tick, a.blind + b.blind + c.blind + d.blind);
    CHECK(a.dodge_tick >= 0 && a.dodge_dir == 1, "S26 Granate auf Kurs: kein Ausweichen nach rechts (Tick %d Seite %d)", a.dodge_tick, a.dodge_dir);
    CHECK(b.dodge_tick < 0 && b.threats == 0, "S26 MG-Kugel: Ausweichen %d / Bedrohungen %d", b.dodge_tick, b.threats);
    CHECK(c.dodge_tick < 0 && c.threats == 0, "S26 Granate daneben: Ausweichen %d / Bedrohungen %d", c.dodge_tick, c.threats);
    CHECK(d.dodge_tick >= 0, "S26 Lenkrakete: kein Ausweichen");
    printf("  S26 in Fahrt, Granate aus 850 m: gelenkt %d, Seitenschritt Tick %d\n", e.steer, e.dodge_tick);
    CHECK(e.steer >= 1 && e.dodge_tick < 0, "S26 Fahrt: nicht gelenkt (%d) bzw. gesprungen (Tick %d)", e.steer, e.dodge_tick);
    printf("  S26 Teil-Seitenschritt: Granate %d Ticks Pedal (Querweg %.1f m, noetig %.1f m), Rakete %d Ticks (voll %d)\n", a.hold,
           m->vm.dodge_lat[a.hold < BOT_DODGE_HMAX ? a.hold : BOT_DODGE_HMAX], m->vt[ST_MEDIUM].radius + 1.5 - 2.0, d.hold,
           m->vm.dodge_prep_ticks + m->vm.dodge_ticks);
    CHECK(a.hold > 0 && a.hold < m->vm.dodge_prep_ticks + m->vm.dodge_ticks &&
          m->vm.dodge_lat[a.hold < BOT_DODGE_HMAX ? a.hold : BOT_DODGE_HMAX] >= m->vt[ST_MEDIUM].radius + 1.5 - 2.0,
          "S26 Granate: kein kurzer Schritt (%d Ticks)", a.hold);
    CHECK(d.hold >= m->vm.dodge_prep_ticks + m->vm.dodge_ticks, "S26 Lenkrakete: kein voller Schritt (%d Ticks)", d.hold);
    CHECK(a.blind + b.blind + c.blind + d.blind == 0, "S26 Ausweichen ohne Bedrohung: %d", a.blind + b.blind + c.blind + d.blind);
    free(m);
}

static void s27_dodge_wall(void)
{
    /* Wand (Raster) 12 m rechts neben dem Bot: Granate links an der Mitte vorbei (Wunschseite rechts = Wand). Knapp an der Mitte
     * (2 m) -> links ausweichen geht auch (Seite gewechselt); 5 m links -> rechts waere noetig, Wand -> kein Schritt in die Wand. */
    int variant;
    for (variant = 0; variant < 2; variant++) {
        bot_map *m = new_map();
        dodge_res r;
        sim_map_building(m, 12.0 + 10.0, 0.0, 10.0, 60.0, 0.0, 20.0);
        sim_occ_from_buildings(m);
        bot_mission_init(m, 27);
        r = dodge_case(m, SW_LONG, variant ? -5.0 : -2.0, 0, 12.0);
        printf("  S27 Wand rechts, Granate %s: Ausweichen Tick %d Seite %+d, Seite gewechselt %d, unterlassen %d\n",
               variant ? "5 m links" : "2 m links", r.dodge_tick, r.dodge_dir, r.swap, r.blocked);
        CHECK(r.dodge_dir != 1, "S27 Variante %d: Seitenschritt in die Wand", variant);
        if (variant == 0) CHECK(r.dodge_tick >= 0 && r.dodge_dir == -1 && r.swap >= 1, "S27 knapp: nicht zur freien Seite ausgewichen");
        else CHECK(r.blocked >= 1, "S27 5 m: Sperre nicht erkannt");
        free(m);
    }
}

/* ------------------------------------------------------------------ W690 Szenario 28: Schwaechen-Zielwahl */
static void s28_weak_target(void)
{
    /* Zwei Gegner gleich weit (600 m): einer mit 1/4 LP bzw. mit dem Ruecken zu mir. Ass/Veteran waehlen den schwachen, der Rekrut
     * (ohne Schwaechen-Merkmal) bleibt beim Platz-naechsten Kriterium (Distanz). */
    int lvl, variant, pick[3][2];
    for (variant = 0; variant < 2; variant++)
        for (lvl = 0; lvl < 3; lvl++) {
            bot_map *m = new_map();
            sim_world *w;
            int t;
            bot_mission_init(m, 28);
            w = new_world(m, 2800u + variant * 7u + lvl, 600.0);
            sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(lvl), 0.0, 0.0, 0.0);
            sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, -300.0, 520.0, 3.14);
            sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 300.0, 520.0, variant ? 0.0 : 3.14); /* Variante 1: Ruecken zu mir */
            sim_loadout(w, 0, SW_LONG, -1, -1, -1);
            if (variant == 0) w->vt[6].hp = 0.24 * w->vt[6].hp_max;  /* 1/4 LP */
            for (t = 0; t < 30; t++) sim_step(w);
            pick[lvl][variant] = w->bot[0].target;
            free(w);
            free(m);
        }
    printf("  S28 Schwaeche (Ziel 6 = schwach): 1/4 LP Rekrut %d Veteran %d Ass %d; Ruecken Rekrut %d Veteran %d Ass %d\n", pick[0][0],
           pick[1][0], pick[2][0], pick[0][1], pick[1][1], pick[2][1]);
    CHECK(pick[2][0] == 6 && pick[1][0] == 6, "S28 1/4 LP: Ass %d Veteran %d", pick[2][0], pick[1][0]);
    /* W804 (LOC_BOT_AI §35): Gegner 5 schaut mich an (Arm auf mich) - mit Lagebild nimmt das Ass den, der auf mich zielt, vor dem abgewandten; der Ruecken
     * zaehlt weiter, wenn keiner auf mich zielt (S69). Ohne Lagebild bleibt die W690-Wahl (Ruecken) */
    {
        bot_profile ns = *P(BOT_PROFILE_ACE);
        bot_map *m = new_map();
        sim_world *w;
        int t;
        ns.feat &= ~BOT_F_SIT;
        bot_mission_init(m, 28);
        w = new_world(m, 2800u + 7u + 2, 600.0);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, &ns, 0.0, 0.0, 0.0);
        sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, -300.0, 520.0, 3.14);
        sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 300.0, 520.0, 0.0);
        sim_loadout(w, 0, SW_LONG, -1, -1, -1);
        for (t = 0; t < 30; t++) sim_step(w);
        printf("  S28 Ruecken Ass ohne Lagebild %d\n", w->bot[0].target);
        CHECK(pick[2][1] == 5 && w->bot[0].target == 6, "S28 Ruecken: Ass %d (zielt auf mich), ohne Lagebild %d", pick[2][1], w->bot[0].target);
        free(w);
        free(m);
    }
}
