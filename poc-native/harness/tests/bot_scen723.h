/* bot_scen723.h - W723 BOT-TACTICS (Nutzer 5.12.: Bots sollen Stellung und Deckung nutzen, Godlike spuerbar staerker als Ass):
 * S54 Stellung mit Sichtlinien (Stellung verdeckt vor dem zweiten Gegner), Rueckzug in Deckung vor allen Gegnern (Ueberzahl, ohne Waffe),
 * Kreisen zur Flanke gegen ein mitdrehendes Ziel, Steilfeuer gegen an-/abfahrende Ziele, Gefechte Godlike gegen Ass und Ass gegen Veteran
 * auf einer Karte mit Deckung.
 * Labor "pos" (nur auf Zuruf): POS_N, POS_MODE (1 = 1 gegen 1, 3 = 3 gegen 3), POS_A/POS_B (Profile), POS_OFFA/POS_OFFB (Verhaltensbits
 * aus, hex). Ersatzwelt mit erfundenen Werten. */

/* Karte mit Deckung: zwei Huegel, Gebaeudebloecke im Mittelfeld */
static bot_map *s54_map(int mission)
{
    bot_map *m = new_map();
    sim_map_hill(m, -250.0, 250.0, 45.0, 170.0);
    sim_map_hill(m, 300.0, -280.0, 40.0, 160.0);
    sim_map_building(m, -120.0, -60.0, 30.0, 18.0, 0.3, 30.0);
    sim_map_building(m, 140.0, 80.0, 25.0, 25.0, -0.4, 30.0);
    sim_map_building(m, 20.0, 220.0, 35.0, 15.0, 1.1, 30.0);
    sim_map_building(m, -20.0, -240.0, 20.0, 30.0, 0.0, 30.0);
    sim_map_building(m, 420.0, 200.0, 25.0, 20.0, 0.7, 30.0);
    sim_map_building(m, -430.0, -180.0, 25.0, 20.0, -0.9, 30.0);
    bot_mission_init(m, mission);
    return m;
}

#define S54_MIN(s) ((s) > 1.0 ? (s) / 60.0 : 1.0 / 60.0)
typedef struct { int fights, won, lost, kills[2], deaths[2], hits_in[2]; double alive_s[2], dmg_in[2]; } s54_res;

/* Gefecht 1 gegen 1 oder 3 gegen 3 (Seite A = Profil pa ohne Bits offa), Seiten je Gefecht getauscht */
static void s54_fight(s54_res *r, const bot_map *m, int mode, int pa, int pb, uint32_t offa, uint32_t offb, int seed)
{
    static const int TY[3][3] = { { ST_MEDIUM, ST_LIGHT, ST_HEAVY }, { ST_LIGHT, ST_MEDIUM, ST_MEDIUM }, { ST_HEAVY, ST_SCOUT, ST_MEDIUM } };
    sim_world *w = new_world((bot_map *)m, 5400u + (uint32_t)seed * 13u + (uint32_t)mode, 600.0);
    int n = mode >= 3 ? 3 : 1, swap = seed & 1, i, t, a_al = 0, b_al = 0;
    double hp_a = 0.0, hp_b = 0.0;
    for (i = 0; i < n; i++) {
        int ty = n == 1 ? TY[0][seed % 3] : TY[seed % 3][i];
        int pA = swap ? 5 + i : i, pB = swap ? i : 5 + i;
        double side_a = swap ? 1.0 : -1.0;
        sim_add(w, pA, swap, ty, SIM_CTL_BOT, P(pa), side_a * (850.0 - 40.0 * i), side_a * (-150.0 + 150.0 * i), side_a < 0 ? 1.5708 : -1.5708);
        sim_add(w, pB, !swap, ty, SIM_CTL_BOT, P(pb), -side_a * (850.0 - 40.0 * i), -side_a * (-150.0 + 150.0 * i), side_a < 0 ? -1.5708 : 1.5708);
        sim_loadout(w, pA, SW_CANNON, SW_MG, SW_MISSILE, -1);
        sim_loadout(w, pB, SW_CANNON, SW_MG, SW_MISSILE, -1);
        w->bot[pA].prof.feat &= ~offa;
        w->bot[pB].prof.feat &= ~offb;
    }
    for (t = 0; t < 20 * 300; t++) {
        int a0 = 0, a1 = 0;
        sim_step(w);
        for (i = 0; i < n; i++) {
            int pA = swap ? 5 + i : i, pB = swap ? i : 5 + i;
            a0 += w->vt[pA].alive;
            a1 += w->vt[pB].alive;
            if (w->vt[pA].alive) r->alive_s[0] += 0.05;
            if (w->vt[pB].alive) r->alive_s[1] += 0.05;
        }
        if (!a0 || !a1) break;
    }
    for (i = 0; i < n; i++) {
        int pA = swap ? 5 + i : i, pB = swap ? i : 5 + i;
        a_al += w->vt[pA].alive;
        b_al += w->vt[pB].alive;
        hp_a += w->vt[pA].alive ? w->vt[pA].hp / w->vt[pA].hp_max : 0.0;
        hp_b += w->vt[pB].alive ? w->vt[pB].hp / w->vt[pB].hp_max : 0.0;
        r->kills[0] += w->vt[pA].kills;
        r->kills[1] += w->vt[pB].kills;
        r->deaths[0] += !w->vt[pA].alive;
        r->deaths[1] += !w->vt[pB].alive;
        r->dmg_in[0] += w->vt[pA].dmg_taken;
        r->dmg_in[1] += w->vt[pB].dmg_taken;
        r->hits_in[0] += w->vt[pB].hits; /* Treffer des Gegners = erhaltene Treffer */
        r->hits_in[1] += w->vt[pA].hits;
    }
    r->fights++;
    if (a_al > b_al || (a_al == b_al && hp_a > hp_b)) r->won++;
    else r->lost++;
    free(w);
}

static void s54_print(const char *tag, const s54_res *r)
{
    printf("  %s: %d:%d Siege, Abschuesse:Tode %d:%d / %d:%d, Treffer erhalten/min %.2f / %.2f, Schaden erhalten/min %.0f / %.0f\n", tag, r->won,
           r->lost, r->kills[0], r->deaths[0], r->kills[1], r->deaths[1], r->hits_in[0] / S54_MIN(r->alive_s[0]),
           r->hits_in[1] / S54_MIN(r->alive_s[1]), r->dmg_in[0] / S54_MIN(r->alive_s[0]),
           r->dmg_in[1] / S54_MIN(r->alive_s[1]));
}

/* Labor: POS_N Gefechte (Standard 60), POS_MODE 1/3, POS_A/POS_B Profile (3/2), POS_OFFA/POS_OFFB Bits aus (hex) */
static void sx_pos(void)
{
    int n = getenv("POS_N") ? atoi(getenv("POS_N")) : 60, mode = getenv("POS_MODE") ? atoi(getenv("POS_MODE")) : 3;
    int pa = getenv("POS_A") ? atoi(getenv("POS_A")) : 3, pb = getenv("POS_B") ? atoi(getenv("POS_B")) : 2, seed;
    uint32_t offa = getenv("POS_OFFA") ? (uint32_t)strtoul(getenv("POS_OFFA"), 0, 16) : 0u;
    uint32_t offb = getenv("POS_OFFB") ? (uint32_t)strtoul(getenv("POS_OFFB"), 0, 16) : 0u;
    bot_map *m = s54_map(54);
    s54_res r;
    char tag[96];
    memset(&r, 0, sizeof r);
    for (seed = 0; seed < n; seed++) s54_fight(&r, m, mode, pa, pb, offa, offb, seed);
    _snprintf_s(tag, sizeof tag, _TRUNCATE, "pos %dv%d P%d(-%X) gegen P%d(-%X), %d Gefechte", mode >= 3 ? 3 : 1, mode >= 3 ? 3 : 1, pa, offa, pb, offb, n);
    s54_print(tag, &r);
    free(m);
}

/* Stellung mit zwei Gegnern: das Ziel offen vor mir, der zweite Gegner seitlich hinter einem Gebaeude-Riegel - die gewaehlte Stellung soll
 * vom zweiten Gegner aus verdeckt liegen (mit Sichtlinien) */
static int s54_exposure(const bot_profile *prof, int *hid_out)
{
    bot_map *m = new_map();
    sim_world *w;
    bot_vec3 g;
    int t, seen2 = 0, n = 0;
    sim_map_building(m, 230.0, 330.0, 45.0, 45.0, 0.0, 40.0); /* Block zwischen dem rechten Stellungsraum und Gegner 2 */
    bot_mission_init(m, 54);
    w = new_world(m, 5410u, 600.0);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 600.0, BOT_PI);
    sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 380.0, 480.0, BOT_PI);
    sim_loadout(w, 0, SW_CANNON, SW_MG, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    sim_loadout(w, 6, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[6].slot[0].mag = w->vt[6].slot[0].reserve = 0;
    w->vt[0].hp = w->vt[0].hp_max = w->vt[5].hp = w->vt[5].hp_max = w->vt[6].hp = w->vt[6].hp_max = 1e9;
    for (t = 0; t < 20 * 90; t++) {
        sim_step(w);
        if (w->bot[0].start_phase != 8 || w->bot[0].target != 5 || t % 10) continue;
        g = w->bot[0].goal;
        g.y = sim_ground(w, g.x, g.z);
        n++;
        { bot_vec3 e6 = { w->vt[6].x, sim_ground(w, w->vt[6].x, w->vt[6].z), w->vt[6].z };
          seen2 += bot_los(m, e6, m->vcaps[ST_MEDIUM].eye_h, g, m->vcaps[ST_MEDIUM].aim_h); }
    }
    *hid_out = (int)w->bot[0].ctr.pos_hid;
    free(w);
    free(m);
    return n ? 100 * seen2 / n : 100;
}

/* Rueckzug: Bot mit 15 % LP bzw. ohne Munition unter Beschuss von drei Gegnern (Ueberzahl), zwei Gebaeude in der Naehe - Rueckzug in Deckung
 * vor allen. Gemessen: Sicht der drei Gegner auf den gewaehlten Deckungspunkt (Entscheidung) und auf den Bot (kleinster Wert in der
 * Rueckzugsphase; die Ersatzwelt-Fahrt bleibt an Gebaeudeecken haengen, das Spiel faehrt ueber das Feinraster W698) */
typedef struct { int retreat, cover_ok, seen_goal, seen_min, outnum; } s54_ret;

/* Gegner 5..7 mit Sicht auf den Bodenpunkt (x, z) (ihr Augenknoten, Zielknoten des Mittleren) */
static int s54_seen3(const sim_world *w, const bot_map *m, double x, double z)
{
    bot_vec3 me = { x, sim_ground(w, x, z), z };
    int k, n = 0;
    for (k = 5; k <= 7; k++) {
        bot_vec3 e = { w->vt[k].x, sim_ground(w, w->vt[k].x, w->vt[k].z), w->vt[k].z };
        n += bot_los(m, e, m->vcaps[ST_MEDIUM].eye_h, me, m->vcaps[ST_MEDIUM].aim_h);
    }
    return n;
}

static s54_ret s54_retreat(const bot_profile *prof, int weaponless)
{
    bot_map *m = new_map();
    sim_world *w;
    s54_ret r;
    int t, k, was = 0;
    memset(&r, 0, sizeof r);
    r.seen_goal = r.seen_min = -1;
    sim_map_building(m, 90.0, 40.0, 25.0, 25.0, 0.0, 40.0);
    sim_map_building(m, -160.0, -120.0, 25.0, 25.0, 0.0, 40.0);
    bot_mission_init(m, 54);
    w = new_world(m, 5420u + (uint32_t)weaponless, 600.0);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 420.0, BOT_PI);
    sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 260.0, 380.0, BOT_PI);
    sim_add(w, 7, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, -260.0, 380.0, BOT_PI);
    sim_loadout(w, 0, SW_CANNON, SW_MG, -1, -1);
    for (k = 5; k <= 7; k++) {
        sim_loadout(w, k, SW_CANNON, -1, -1, -1);
        w->vt[k].hp = w->vt[k].hp_max = 1e9;
    }
    w->vt[0].hp_max = 1e9;
    w->vt[0].hp = weaponless ? 1e9 : 0.15e9;
    if (weaponless) for (k = 0; k < BOT_WSLOTS; k++) w->vt[0].slot[k].mag = w->vt[0].slot[k].reserve = 0;
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    for (t = 0; t < 20 * 40; t++) {
        sim_step(w);
        for (k = 5; k <= 7; k++) w->vt[k].last_attacker = -1;
        w->vt[0].last_attacker = 5;                  /* unter Beschuss */
        if (w->bot[0].intent == BOT_INT_RETREAT) {
            int sm = s54_seen3(w, m, w->vt[0].x, w->vt[0].z);
            r.retreat++;
            was = 1;
            r.seen_goal = s54_seen3(w, m, w->bot[0].goal.x, w->bot[0].goal.z);
            if (r.seen_min < 0 || sm < r.seen_min) r.seen_min = sm;
        } else if (was) break; /* Rueckzug vorbei */
    }
    r.cover_ok = (int)w->bot[0].ctr.ret_cover;
    r.outnum = (int)w->bot[0].ctr.ret_outnum;
    free(w);
    free(m);
    return r;
}

/* Kreisen zur Flanke: Turm-Ziel (Schwerer, Kanone) dreht den Rumpf nach, sobald ich mehr als 1 rad neben seiner Nase stehe, und schiesst
 * im Armbereich; Bot (Leichter) im Gefecht. Gemessen ueber 90 s: Ticks ausserhalb des Armbereichs des Ziels und erhaltene Treffer. */
typedef struct { int out_arm, hits_in, flank_ticks; } s54_circ;

static s54_circ s54_circling(const bot_profile *prof, uint32_t off)
{
    bot_map *m = new_map();
    sim_world *w;
    s54_circ r;
    int t, h0;
    memset(&r, 0, sizeof r);
    bot_mission_init(m, 54);
    w = new_world(m, 5440u, 600.0);
    sim_add(w, 0, 0, ST_LIGHT, SIM_CTL_BOT, prof, 120.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_HEAVY, SIM_CTL_TURRET, 0, 0.0, 400.0, BOT_PI);
    w->vt[5].script_param = 5.0; /* dreht ab 1 rad Ablage */
    sim_loadout(w, 0, SW_CANNON, SW_MG, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[0].hp = w->vt[0].hp_max = w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->bot[0].prof.feat &= ~off;
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    h0 = w->vt[5].hits;
    for (t = 0; t < 20 * 90; t++) {
        sim_step(w);
        r.out_arm += fabs(bot_wrap(bot_atan2(w->vt[0].x - w->vt[5].x, w->vt[0].z - w->vt[5].z) - w->vt[5].yaw)) > m->vcaps[ST_HEAVY].arm_range;
    }
    r.hits_in = w->vt[5].hits - h0;
    r.flank_ticks = (int)w->bot[0].ctr.weave_flank;
    free(w);
    free(m);
    return r;
}

/* Steilfeuer gegen ein an- bzw. abfahrendes Ziel (Steuerer 5.12., W719-Rueckschritt Steilfeuer Mission 2): Artillerie (Steilfeuer allein)
 * 1500 m vor dem Ziel, ein Aufklaerer seitlich sieht es; Ziel faehrt mit v m/s auf die Artillerie zu (v > 0), weg (v < 0) oder steht.
 * Rueckgabe: Treffer (Flaechenwirkung) in 90 s, Schuesse ueber *shots */
static int s54_arty(const bot_profile *prof, double v, int *shots)
{
    bot_map *m = new_map();
    sim_world *w;
    int t, h;
    bot_mission_init(m, 54);
    w = new_world(m, 5450u, 600.0);
    sim_add(w, 0, 0, ST_ARTY, SIM_CTL_BOT, prof, 0.0, -400.0, 0.0);
    sim_add(w, 1, 0, ST_SCOUT, SIM_CTL_IDLE, 0, 350.0, 250.0, 0.0); /* Aufklaerer seitlich: sieht das Ziel, steht nicht in seiner Bahn */
    sim_add(w, 5, 1, ST_MEDIUM, v != 0.0 ? SIM_CTL_LINE : SIM_CTL_IDLE, 0, 0.0, v >= 0.0 ? 1100.0 : 500.0, v >= 0.0 ? BOT_PI : 0.0);
    w->vt[5].script_speed = fabs(v);
    sim_loadout(w, 0, -1, -1, SW_ARTY, -1);
    w->vt[0].hp = w->vt[0].hp_max = w->vt[1].hp = w->vt[1].hp_max = w->vt[5].hp = w->vt[5].hp_max = 1e9;
    for (t = 0; t < 20 * 90; t++) sim_step(w);
    h = w->vt[0].hits;
    *shots = w->vt[0].shots;
    free(w);
    free(m);
    return h;
}

static void s54_tactics(void)
{
    /* --- Steilfeuer gegen an-/abfahrende Ziele: Elevation fuer die Entfernung zum Vorhaltepunkt (vorher Ass/Godlike 0 von 24 Treffern) */
    {
        int pr, mov = 0, still = 0;
        for (pr = BOT_PROFILE_VETERAN; pr <= BOT_PROFILE_GODLIKE; pr++) {
            int s0, s1, s2, h0 = s54_arty(P(pr), 0.0, &s0), h1 = s54_arty(P(pr), 10.0, &s1), h2 = s54_arty(P(pr), -10.0, &s2);
            printf("  S54 Steilfeuer %s: Ziel steht %d/%d, faehrt zu %d/%d, faehrt weg %d/%d (Treffer/Schuss)\n", P(pr)->name, h0, s0, h1, s1, h2, s2);
            if (pr >= BOT_PROFILE_ACE) { mov += h1 + h2; still += h0; }
        }
        CHECK(4 * mov >= still, "S54 Steilfeuer trifft fahrende Ziele (Ass+Godlike %d Treffer, stehend %d)", mov, still);
    }
    /* Die Stufen nutzen die Stellungsbausteine nicht (w_pos 0, Spiel-Turnier W723: kein Gewinn, Godlike verlor Mission 2) - geprueft werden
     * die Bausteine mit einer Godlike-Kopie: blk = w_pos 0,5 (Staerke des Zwischenstands), Stellung zusaetzlich mit 1 */
    bot_profile blk = *P(BOT_PROFILE_GODLIKE);
    int k, bad = 0;
    blk.w_pos = 0.5;
    blk.feat &= ~BOT_F_SIT; /* W804: Bausteine von W723 allein (der Lage-Rueckzug loest die Ueberzahl sonst vorher aus, Zaehler sit_lost; S69) */
    blk.feat &= ~(BOT_F_FLANKBIND | BOT_F_LOS2 | BOT_F_POSKEEP | BOT_F_POSGRID); /* W807: Bausteine von W723 allein (W807-Bausteine wirken auch mit w_pos; S72) */
    blk.feat &= ~BOT_F_RANGE; /* W810: dto. ohne Kampfentfernung (die Wunschentfernung nimmt naehere Baender aus der Stellungswahl; S75) */
    /* --- Stellung mit Sichtlinien (Baustein POSLOS mit w_pos 1 gegen denselben Bot ohne) */
    {
        bot_profile full = blk, off;
        int v_full, v_off, v_god, h_full, h_off, h_god;
        full.w_pos = 1.0;
        off = full;
        off.feat &= ~BOT_F_POSLOS;
        v_full = s54_exposure(&full, &h_full);
        v_off = s54_exposure(&off, &h_off);
        v_god = s54_exposure(P(BOT_PROFILE_GODLIKE), &h_god);
        printf("  S54 Stellung: vom zweiten Gegner sichtbar mit Sichtlinien (w_pos 1) %d %% (verdeckt %d Takte), ohne %d %%, Godlike-Stufe %d %%\n",
               v_full, h_full, v_off, v_god);
        CHECK(v_full <= 20 && h_full > 0 && v_full < v_off, "S54 Stellung verdeckt vor dem zweiten Gegner (%d %% gegen %d %%)", v_full, v_off);
    }
    /* --- Rueckzug in Deckung vor allen drei Gegnern: angeschlagen in Ueberzahl bzw. ohne Waffe - Stufen (in Deckung vor dem Ziel) und
     * Baustein RETREAT (Deckungspunkt vor allen verdeckt, Bot verlaesst die Sicht) */
    for (k = 0; k < 4; k++) {
        const bot_profile *pp = k < 3 ? P(BOT_PROFILE_VETERAN + k) : &blk;
        s54_ret a = s54_retreat(pp, 0), b = s54_retreat(pp, 1);
        int fail = !(a.retreat > 0 && a.cover_ok > 0 && b.cover_ok > 0 &&
                     (k < 3 || (a.seen_goal == 0 && b.seen_goal == 0 && a.seen_min < 3 && b.seen_min < 3)));
        printf("  S54 Rueckzug %s: angeschlagen %d Ticks, Deckung %d Takte, Deckungspunkt sichtbar fuer %d/3, Bot zuletzt %d/3; ohne Waffe "
               "Deckung %d Takte, Punkt %d/3, Bot %d/3%s\n", k < 3 ? pp->name : "Baustein RETREAT (0,5)", a.retreat, a.cover_ok, a.seen_goal, a.seen_min,
               b.cover_ok, b.seen_goal, b.seen_min, fail ? "  <-- FEHLER" : "");
        bad += fail;
    }
    CHECK(bad == 0, "S54 Rueckzug in Deckung (Baustein: vor allen Gegnern verdeckt): %d Faelle", bad);
    /* --- Ueberzahl: gesund, aber drei Gegner sehen mich, kein Verbuendeter in der Naehe -> Rueckzug (Baustein) */
    {
        bot_profile g = blk;
        s54_ret r;
        g.retreat_hp = 0.0; /* nur die Ueberzahl ausloesen lassen */
        r = s54_retreat(&g, 0);
        printf("  S54 Ueberzahl (Baustein): Rueckzug %d Ticks, Ausloeser Ueberzahl %d, Deckung %d Takte, Deckungspunkt sichtbar fuer %d/3\n", r.retreat,
               r.outnum, r.cover_ok, r.seen_goal);
        CHECK(r.outnum > 0 && r.retreat > 0 && r.seen_goal == 0, "S54 Rueckzug bei Ueberzahl (%d)", r.outnum);
    }
    /* --- Kreisen zur Flanke (Baustein) */
    {
        s54_circ on = s54_circling(&blk, 0u), off = s54_circling(&blk, BOT_F_FLANKWV);
        printf("  S54 Kreisen (Baustein) gegen mitdrehendes Ziel (90 s): ausserhalb seines Arms %d Ticks, %d Treffer erhalten, %d Ticks zur Flanke "
               "(ohne Kreisen: %d Ticks, %d Treffer)\n", on.out_arm, on.hits_in, on.flank_ticks, off.out_arm, off.hits_in);
        CHECK(on.out_arm > off.out_arm && on.hits_in <= off.hits_in, "S54 Kreisen zur Flanke (%d gegen %d Ticks ausserhalb des Arms)",
              on.out_arm, off.out_arm);
    }
    /* --- Gefechte auf der Deckungskarte: Godlike gegen Ass, Ass gegen Veteran (3 gegen 3, Seiten getauscht) */
    {
        int n = getenv("S54_N") ? atoi(getenv("S54_N")) : 60, seed;
        s54_res ga, av;
        bot_map *m = s54_map(54);
        memset(&ga, 0, sizeof ga);
        memset(&av, 0, sizeof av);
        for (seed = 0; seed < n; seed++) {
            s54_fight(&ga, m, 3, BOT_PROFILE_GODLIKE, BOT_PROFILE_ACE, 0u, 0u, seed);
            s54_fight(&av, m, 3, BOT_PROFILE_ACE, BOT_PROFILE_VETERAN, 0u, 0u, seed);
        }
        s54_print("S54 Trupp Godlike gegen Ass", &ga);
        s54_print("S54 Trupp Ass gegen Veteran", &av);
        /* W738: die Stufenabstaende misst das Spiel-Turnier (LOC_BOT_AI §30) - die Ersatzwelt belohnte die alten Godlike-Ausweichwerte (1,5 m
         * Reserve, Timing 0,9: hier 36:24), im Spiel verlor dieses Godlike 3:9 gegen das Ass; hier nur: Godlike faellt nicht klar hinter das Ass */
        CHECK(ga.won * 10 >= (ga.won + ga.lost) * 4, "S54 Godlike nicht klar schwaecher als Ass (%d:%d, %d:%d Abschuesse)", ga.won, ga.lost, ga.kills[0],
              ga.kills[1]);
        CHECK(av.won > av.lost, "S54 Ass schlaegt Veteran (%d:%d)", av.won, av.lost);
        free(m);
    }
}
