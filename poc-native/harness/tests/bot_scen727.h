/* bot_scen727.h - W727 BOT-FIX-0.9: Selbsttest-Szenarien (in bot_selftest.c eingebunden; synthetisch, erfundene Werte).
 * S53 Chaff nur gegen eine Lenkwaffe auf mich (#224): das Spiel traegt das Lock-Ziel des Schuetzen in jedes unter Lock abgefeuerte
 *     Geschoss ein (bot_proj.target), gelenkt ist es nur mit bot_proj.guided. Der Seitenschritt bleibt unveraendert.
 * S54 Neustart (#223): frueh verlorene Basis meiden, Team-Sicht, nur eine Basis (warten mit Zufall), Battle Royal, Rekrut. */

/* ------------------------------------------------------------------ W727 Szenario 53: Chaff nur gegen Lenkwaffen */
typedef struct { int pressed, lenk, unguided, dodge_tick; } chaff_res;
static chaff_res chaff_case(bot_map *m, int prof, uint16_t weapon, int target, int guided)
{
    /* Bot steht, voller Energie, 5 Chaff; ein Geschoss von vorn (210 m/s, 330 m) genau auf die Mitte - wie dodge_case2 (S26) */
    static bot_state st;
    static bot_world w;
    chaff_res r;
    bot_cmd out;
    int t;
    memset(&r, 0, sizeof r);
    r.dodge_tick = -1;
    bot_init(&st, m, 0, 0, P(prof), ST_MEDIUM, 5300u);
    memset(&w, 0, sizeof w);
    w.valid = BOT_W_OWN_POS | BOT_W_OWN_AIM | BOT_W_OWN_HP | BOT_W_OWN_ENERGY | BOT_W_OWN_WEAPONS | BOT_W_VTS | BOT_W_PROJ | BOT_W_OWN_CHAFF;
    w.time_left = 300.0;
    w.own.hp = w.own.hp_max = 3200.0;
    w.own.energy = w.own.energy_max = 100.0;
    w.own.chaff = 5;
    w.own.lock_target = -1;
    w.own.last_attacker = -1;
    for (t = 0; t < BOT_WSLOTS; t++) w.own.slot[t].weapon = BOT_NONE;
    w.vt[0].present = w.vt[0].alive = 1;
    w.vt[0].type = ST_MEDIUM;
    w.vt[5].present = w.vt[5].alive = 1;
    w.vt[5].side = 1;
    w.vt[5].type = ST_HEAVY;
    w.vt[5].pos.z = 1200.0;
    for (t = 0; t < 90; t++) {
        double z = 330.0 - 210.0 * t * BOT_TICK_S;
        w.n_proj = z > 5.0 ? 1 : 0;
        w.proj[0].id = 5301u;
        w.proj[0].pos.y = 0.5 * m->vm.target_height;
        w.proj[0].pos.z = z;
        w.proj[0].vel.z = -210.0;
        w.proj[0].age = 1.0 + t * BOT_TICK_S;
        w.proj[0].owner = 5;
        w.proj[0].target = target;
        w.proj[0].guided = guided;
        w.proj[0].weapon = weapon;
        bot_think(&st, &w, m, t, &out);
        if (r.dodge_tick < 0 && st.evade_until > t) r.dodge_tick = t;
    }
    r.pressed = (int)st.ctr.chaff;
    r.lenk = (int)st.ctr.chaff_proj;
    r.unguided = (int)st.ctr.chaff_unguided;
    return r;
}

static void s53_chaff_guided_only(void)
{
    static const int PROFS[2] = { BOT_PROFILE_ACE, BOT_PROFILE_GODLIKE };
    bot_map *m = new_map();
    int k;
    bot_mission_init(m, 53);
    for (k = 0; k < 2; k++) {
        int pf = PROFS[k];
        chaff_res can_lock = chaff_case(m, pf, SW_CANNON, 0, 0);   /* Kanone unter Lock auf mich (Spiel: +0x28 = mein Platz) */
        chaff_res roc_lock = chaff_case(m, pf, SW_LONG, 0, 0);     /* ungelenkte Granate/Rakete unter Lock auf mich */
        chaff_res mis_me = chaff_case(m, pf, SW_MISSILE, 0, 1);    /* Lenkrakete auf mich */
        chaff_res mis_other = chaff_case(m, pf, SW_MISSILE, 3, 1); /* Lenkrakete auf einen anderen Platz */
        chaff_res can_free = chaff_case(m, pf, SW_CANNON, -1, 0);  /* Kanone ohne Lock */
        printf("  S53 %s Chaff: Kanone unter Lock %d (unterlassen %d, Schritt Tick %d), Granate unter Lock %d (unterlassen %d), Lenkrakete auf mich %d "
               "(Schritt Tick %d), Lenkrakete auf andere %d, Kanone ohne Lock %d\n", P(pf)->name, can_lock.pressed, can_lock.unguided, can_lock.dodge_tick,
               roc_lock.pressed, roc_lock.unguided, mis_me.pressed, mis_me.dodge_tick, mis_other.pressed, can_free.pressed);
        CHECK(can_lock.pressed == 0 && can_lock.unguided == 1, "S53 %s Kanone unter Lock: Chaff %d, unterlassen %d", P(pf)->name, can_lock.pressed,
              can_lock.unguided);
        CHECK(roc_lock.pressed == 0 && roc_lock.unguided == 1, "S53 %s Granate unter Lock: Chaff %d, unterlassen %d", P(pf)->name, roc_lock.pressed,
              roc_lock.unguided);
        CHECK(mis_me.pressed == 1 && mis_me.lenk == 1, "S53 %s Lenkrakete auf mich: Chaff %d (Lenkwaffe %d)", P(pf)->name, mis_me.pressed, mis_me.lenk);
        CHECK(mis_other.pressed == 0 && can_free.pressed == 0, "S53 %s Lenkrakete auf andere %d / Kanone ohne Lock %d", P(pf)->name, mis_other.pressed,
              can_free.pressed);
        /* Seitenschritt unveraendert: gegen das Geschoss unter Lock wie gegen die Lenkrakete (Regel hm, W690/W691) */
        CHECK(can_lock.dodge_tick >= 0 && mis_me.dodge_tick >= 0, "S53 %s Seitenschritt: Kanone unter Lock Tick %d, Lenkrakete Tick %d", P(pf)->name,
              can_lock.dodge_tick, mis_me.dodge_tick);
    }
    free(m);
}

/* ------------------------------------------------------------------ W727 Szenario 54: Neustart (STANDBY-Plan) */
/* Welt: eigene Basen A (z = 1000, naechste zur Frontmitte) und B (z = 0), Gegnerbasis z = 4000; Bot Platz 0 Seite 0, Verbuendeter Platz 1,
 * Gegner Platz 5. Ein Leben = bot_think von t0 bis t_die an pos (steht), dann 10 Ticks zerstoert (VT+0x94 Bit 13 -> own.wreck). */
static void s54_world(bot_world *w, int n_own)
{
    int t;
    memset(w, 0, sizeof *w);
    w->valid = BOT_W_OWN_POS | BOT_W_OWN_AIM | BOT_W_OWN_HP | BOT_W_OWN_ENERGY | BOT_W_OWN_WEAPONS | BOT_W_VTS | BOT_W_BASES | BOT_W_MODE |
               BOT_W_OWN_WRECK | BOT_W_TIME;
    w->mode = BOT_MODE_CONQUEST;
    w->time_left = 1800.0;
    w->own.hp = w->own.hp_max = 3200.0;
    w->own.energy = w->own.energy_max = 100.0;
    w->own.lock_target = -1;
    w->own.last_attacker = -1;
    for (t = 0; t < BOT_WSLOTS; t++) w->own.slot[t].weapon = BOT_NONE;
    w->n_bases = n_own + 1;
    w->base[0].pos.z = 1000.0; w->base[0].owner = 0; w->base[0].gi = 0; w->base[0].radius = 100.0;
    if (n_own > 1) { w->base[1].pos.z = 0.0; w->base[1].owner = 0; w->base[1].gi = 1; w->base[1].radius = 100.0; }
    w->base[n_own].pos.z = 4000.0; w->base[n_own].owner = 1; w->base[n_own].gi = n_own; w->base[n_own].radius = 100.0;
    w->vt[0].present = 1; w->vt[0].type = ST_MEDIUM;
    w->vt[1].present = w->vt[1].alive = 1; w->vt[1].type = ST_MEDIUM; w->vt[1].pos.x = 2000.0; w->vt[1].pos.z = 2500.0;
    w->vt[5].present = w->vt[5].alive = 1; w->vt[5].side = 1; w->vt[5].type = ST_HEAVY; w->vt[5].pos.x = -2500.0; w->vt[5].pos.z = 3500.0;
}

static void s54_life(bot_state *st, bot_world *w, bot_map *m, int t0, int t_die, double x, double z)
{
    bot_cmd out;
    int t;
    w->own.pos.x = x;
    w->own.pos.z = z;
    w->own.wreck = 0;
    w->vt[0].alive = 1;
    w->vt[0].pos = w->own.pos;
    for (t = t0; t < t_die; t++) bot_think(st, w, m, t, &out);
    w->own.wreck = 1;
    for (t = t_die; t < t_die + 10; t++) bot_think(st, w, m, t, &out);
    w->own.wreck = 0;
    w->vt[0].alive = 0;
}

static void s54_respawn_memory(void)
{
    bot_map *m = new_map();
    static bot_state st, snap;
    static bot_world w;
    int base, hold, b_early, b_late, b_later, b_team, b_team_far, b_rek, h_rek, holds[10], distinct = 0, i, k, ok_hold = 1, ok_br = 1;
    bot_mission_init(m, 54);

    /* 1. Gedaechtnis: 15 s nach dem Ausruecken 35 m neben A zerstoert -> naechster Neustart an B; spaeter Tod (60 s) -> A bleibt */
    s54_world(&w, 2);
    bot_init(&st, m, 0, 0, P(BOT_PROFILE_GODLIKE), ST_MEDIUM, 5400u);
    s54_life(&st, &w, m, 100, 400, 0.0, 1035.0);
    hold = bot_respawn_plan(&st, &w, m, 700, &base);
    b_early = base;
    CHECK(st.ctr.rsp_early == 1 && st.ctr.rsp_avoid == 1 && hold == 0, "S54 frueher Tod: frueh %u gemieden %u warten %d", st.ctr.rsp_early,
          st.ctr.rsp_avoid, hold);
    memcpy(&snap, &st, sizeof st); /* Rollback-Schnappschuss: gleicher Plan aus der Kopie */
    {
        int b2, h2 = bot_respawn_plan(&snap, &w, m, 701, &b2), b3, h3 = bot_respawn_plan(&st, &w, m, 701, &b3);
        CHECK(b2 == b3 && h2 == h3 && memcmp(&snap, &st, sizeof st) == 0, "S54 Schnappschuss: Plan weicht ab");
    }
    s54_life(&st, &w, m, 1000, 1300, 0.0, 35.0); /* zweites Leben an B, wieder frueh: beide heiss -> die bessere (A) und warten */
    hold = bot_respawn_plan(&st, &w, m, 1600, &base);
    b_later = base;
    CHECK(hold == 1, "S54 beide Basen heiss: kein Warten (Basis %d)", base);
    bot_init(&st, m, 0, 0, P(BOT_PROFILE_GODLIKE), ST_MEDIUM, 5400u);
    s54_life(&st, &w, m, 100, 1300, 0.0, 1035.0);
    hold = bot_respawn_plan(&st, &w, m, 1600, &base);
    b_late = base;
    CHECK(st.ctr.rsp_early == 0 && hold == 0, "S54 spaeter Tod: frueh %u warten %d", st.ctr.rsp_early, hold);
    /* nach BOT_RSP_AVOID_S ist A wieder erste Wahl */
    bot_init(&st, m, 0, 0, P(BOT_PROFILE_VETERAN), ST_MEDIUM, 5400u);
    s54_life(&st, &w, m, 100, 400, 0.0, 1035.0);
    s54_life(&st, &w, m, 400 + (int)(BOT_RSP_AVOID_S / BOT_TICK_S), 500 + (int)(BOT_RSP_AVOID_S / BOT_TICK_S) + 1300, 0.0, 35.0);
    bot_respawn_plan(&st, &w, m, 600 + (int)(BOT_RSP_AVOID_S / BOT_TICK_S) + 1600, &base);
    printf("  S54 Gedaechtnis: frueher Tod an A -> Basis %d, beide heiss -> Basis %d (warten), spaeter Tod -> %d, nach %.0f s -> %d\n", b_early,
           b_later, b_late, BOT_RSP_AVOID_S, base);
    CHECK(b_early == 1 && b_late == 0 && base == 0, "S54 Gedaechtnis: %d/%d/%d statt 1/0/0", b_early, b_late, base);

    /* 2. Team-Sicht: Verbuendeter 100 m vor A sieht einen Gegner 250 m von A -> B; Gegner 600 m weg -> A */
    s54_world(&w, 2);
    bot_init(&st, m, 0, 0, P(BOT_PROFILE_ACE), ST_MEDIUM, 5400u);
    s54_life(&st, &w, m, 100, 1300, 0.0, 1035.0);
    w.vt[1].pos.x = 0.0; w.vt[1].pos.z = 1100.0;
    w.vt[5].pos.x = 150.0; w.vt[5].pos.z = 1200.0;
    bot_respawn_plan(&st, &w, m, 1600, &b_team);
    k = (int)st.ctr.rsp_team;
    s54_life(&st, &w, m, 1900, 3100, 0.0, 35.0);
    w.vt[5].pos.x = 600.0; w.vt[5].pos.z = 1300.0;
    bot_respawn_plan(&st, &w, m, 3400, &b_team_far);
    printf("  S54 Team-Sicht: Gegner 250 m an A gesehen -> Basis %d (team %d), 670 m -> %d\n", b_team, k, b_team_far);
    CHECK(b_team == 1 && k == 1 && b_team_far == 0, "S54 Team-Sicht: %d/%d/%d statt 1/1/0", b_team, k, b_team_far);

    /* 3. Nur eine eigene Basis: frueher Tod -> warten 1..3 Zyklen (Zufall aus Seed/Phase), danach bestaetigen; Rekrut nie */
    for (i = 0; i < 10; i++) {
        int t, first_free = -1;
        s54_world(&w, 1);
        bot_init(&st, m, 0, 0, P(BOT_PROFILE_VETERAN), ST_MEDIUM, 5400u + (uint32_t)i * 17u);
        s54_life(&st, &w, m, 100, 400, 0.0, 1035.0);
        for (t = 700; t < 700 + 201 * 4; t++) {
            hold = bot_respawn_plan(&st, &w, m, t, &base);
            if (!hold && first_free < 0) first_free = t;
            if (!hold && base != 0) ok_hold = 0;
        }
        holds[i] = first_free - 700;
        if (holds[i] != 201 && holds[i] != 402 && holds[i] != 603) ok_hold = 0;
        for (k = 0; k < i && holds[k] != holds[i]; k++) {}
        if (k == i) distinct++;
    }
    s54_world(&w, 1);
    bot_init(&st, m, 0, 0, P(BOT_PROFILE_RECRUIT), ST_MEDIUM, 5400u);
    s54_life(&st, &w, m, 100, 400, 0.0, 1035.0);
    h_rek = bot_respawn_plan(&st, &w, m, 700, &b_rek);
    printf("  S54 eine Basis: Warten (Ticks) %d %d %d %d %d %d %d %d %d %d (%d verschieden), Rekrut warten %d Basis %d\n", holds[0], holds[1],
           holds[2], holds[3], holds[4], holds[5], holds[6], holds[7], holds[8], holds[9], distinct, h_rek, b_rek);
    CHECK(ok_hold && distinct >= 2, "S54 eine Basis: Warten 1..3 Zyklen mit Zufall (%d verschieden)", distinct);
    CHECK(h_rek == 0 && b_rek == -1, "S54 Rekrut: warten %d Basis %d (Zeiger, sofort)", h_rek, b_rek);

    /* 4. Battle Royal (keine Basenliste, keine Seiten): frueher Tod am Ausrueckpunkt -> warten 100..559 Ticks */
    for (i = 0; i < 6; i++) {
        int t, first_free = -1;
        s54_world(&w, 1);
        w.valid &= ~(uint32_t)BOT_W_BASES;
        w.n_bases = 0;
        w.mode = BOT_MODE_FFA;
        w.vt[1].side = -1;
        w.vt[5].side = -1;
        bot_init(&st, m, 0, -1, P(BOT_PROFILE_GODLIKE), ST_MEDIUM, 5400u + (uint32_t)i);
        s54_life(&st, &w, m, 100, 400, 500.0, 500.0);
        for (t = 700; t < 1400; t++) {
            hold = bot_respawn_plan(&st, &w, m, t, &base);
            if (!hold && first_free < 0) first_free = t;
        }
        if (first_free - 700 < 100 || first_free - 700 >= 560 || base != -1) ok_br = 0;
    }
    CHECK(ok_br, "S54 Battle Royal: Warten ausserhalb 100..559 Ticks");
    free(m);
}
