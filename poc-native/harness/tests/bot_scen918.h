/* bot_scen918.h - W918 BOT-FIGHT: S84 Gefechts- und Conquest-Bausteine (LOC_BOT_AI §52): F Begleiter schirmt ab (w_escort), G Standardwerte,
 * I Rumpf zum Ziel (w_armface), J Gefechtslabor. W938 Block 2: S84 A-C (Querversatz w_strafe), S84D (Basisfahrt) und S84E (Querversatz-Seite nach
 * Deckung, w_strafe_cov) mit den Bausteinen entfernt (§54). */

/* F (Block 3): Begleiter schirmt den Einnehmer ab (w_escort). Drei Ass-Bots fahren von (0,-1350..-1450) zur gegnerischen Basis (0,1200), ein
 * untaetiger, unverwundbarer Gegner ohne Munition steht seitlich der Strecke (260,-200). Gemessen, solange der Einnehmer unterwegs ist (z -1100..600):
 * Abstand Begleiter-Einnehmer, Ticks, in denen der Begleiter hoechstens 250 m vom Einnehmer und naeher am Gegner ist als dieser (zwischen beiden), Abschirm-Takte, Einnahme. */
typedef struct { int scr, plan, ticks, between, takes, first; double dsum; uint32_t hash; } s84f_run_t;

static s84f_run_t s84_esc_run(const bot_profile *prof, int snap_at)
{
    bot_map *m = new_map();
    sim_world *w, *snap = NULL;
    s84f_run_t r;
    int t, i;
    memset(&r, 0, sizeof r);
    sim_occ_from_buildings(m);
    bot_mission_init(m, 80); /* Conquest wie S80 */
    w = new_world(m, 8400u + 4000u, 900.0);
    w->n_bases = 2;
    memset(&w->base[0], 0, 2 * sizeof w->base[0]);
    w->base[0].pos.x = 0.0; w->base[0].pos.z = -1500.0; w->base[0].owner = 0; w->base[0].value = 50;
    w->base[1].pos.x = 0.0; w->base[1].pos.z = 1200.0; w->base[1].owner = 1; w->base[1].value = 50;
    sim_cq_setup(w, 100.0, 300);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 0.0, -1350.0, 0.0);
    sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, prof, -60.0, -1450.0, 0.0);
    sim_add(w, 2, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 60.0, -1450.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 260.0, -200.0, -BOT_PI / 2.0);
    for (i = 0; i < 3; i++) sim_loadout(w, i, SW_CANNON, -1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    r.first = -1;
    for (t = 0; t < 20 * 300; t++) {
        int tk = -1, es = -1;
        if (snap_at > 0 && t == snap_at) { snap = (sim_world *)malloc(sizeof *w); memcpy(snap, w, sizeof *w); }
        sim_step(w);
        if (r.first < 0 && w->cq_first[0] >= 0) r.first = t;
        for (i = 0; i < 3; i++) {
            if (w->bot[i].cq_role == BOT_CQ_TAKE) tk = i;
            if (w->bot[i].cq_role == BOT_CQ_ESCORT) es = i;
        }
        if (tk >= 0 && es >= 0 && w->vt[tk].z > -1100.0 && w->vt[tk].z < 600.0) {
            double dx = w->vt[es].x - w->vt[tk].x, dz = w->vt[es].z - w->vt[tk].z;
            double de = hypot(w->vt[es].x - w->vt[5].x, w->vt[es].z - w->vt[5].z), dt = hypot(w->vt[tk].x - w->vt[5].x, w->vt[tk].z - w->vt[5].z);
            r.ticks++;
            r.dsum += sqrt(dx * dx + dz * dz);
            r.between += de < dt && sqrt(dx * dx + dz * dz) < 250.0; /* nah beim Einnehmer und auf der Gegnerseite */
        }
    }
    for (i = 0; i < 3; i++) { r.scr += (int)w->bot[i].ctr.es_screen; r.plan += (int)w->bot[i].ctr.es_plan; }
    r.takes = w->cq_takes[0];
    r.hash = w->hash;
    if (snap) {
        memcpy(w, snap, sizeof *w);
        for (t = snap_at; t < 20 * 300; t++) sim_step(w);
        if (w->hash != r.hash) r.hash ^= 0xDEADu;
        free(snap);
    }
    free(w);
    free(m);
    return r;
}

static void s84_esc(void)
{
    bot_profile q0 = *P(2), q1 = *P(2);
    s84f_run_t a, b, d;
    q0.w_escort = 0.0;
    q1.w_escort = 1.0;
    a = s84_esc_run(&q1, 0);
    b = s84_esc_run(&q0, 0);
    d = s84_esc_run(&q1, 20 * 60);
    printf("  S84F Ass Begleiter schirmt ab (w_escort 1): %d von %d Takten Abschirmpunkt, unterwegs %d Ticks Abstand zum Einnehmer %.0f m, zwischen Einnehmer und Gegner "
           "%d %%, Einnahmen %d (erste %.1f s) - ohne: %d Takte, %.0f m, %d %%, %d (%.1f s)\n", a.scr, a.plan, a.ticks, a.dsum / bmax(a.ticks, 1),
           (int)(100 * a.between / bmax(a.ticks, 1)), a.takes, a.first / 20.0, b.scr, b.dsum / bmax(b.ticks, 1), (int)(100 * b.between / bmax(b.ticks, 1)), b.takes,
           b.first / 20.0);
    CHECK(b.scr == 0 && a.scr > 5, "S84F Abschirmpunkt nur mit w_escort (%d/%d Takte)", a.scr, b.scr);
    /* Block 4: mit dem Profil-Standard ohne w_strafe_base faehrt der Einnehmer gerade (schneller) - der Begleiter steht 120 m vor ihm Richtung Gegner und ist
     * im Mittel nicht mehr naeher als ohne Abschirmen (154/145 m); verlangt wird: im Abschirmband (<= 250 m wie "zwischen") und oefter zwischen beiden */
    CHECK(a.ticks > 100 && a.dsum / bmax(a.ticks, 1) <= 250.0 && a.between > b.between && a.takes >= 1,
          "S84F Begleiter beim Einnehmer (%.0f/%.0f m, <= 250) und oefter zwischen Einnehmer und Gegner (%d/%d Ticks), Einnahme %d", a.dsum / bmax(a.ticks, 1),
          b.dsum / bmax(b.ticks, 1), a.between, b.between, a.takes);
    CHECK(d.hash == a.hash, "S84F Determinismus/Schnappschuss %08X / %08X", a.hash, d.hash);
}

/* I (Block 7): Rumpf zum Ziel im Kontakt (w_armface). Ein Ass-Einnehmer faehrt von (0,-600) zur gegnerischen Basis (0,1200, eigene Basis abseits); ein untaetiger,
 * unverwundbarer Gegner ohne Munition steht hinten rechts (250,-1000) - von der Fahrtrichtung aus ausserhalb des Armbereichs, in Kanonenreichweite.
 * Gemessen: Ticks mit abgelenktem Kurs, Ticks mit Ziel ausserhalb des Arms (zum Rumpf) in Reichweite, Schuesse, Einnahme. */
typedef struct { int af, out, shots, takes, first; uint32_t hash; } s84i_run_t;

static s84i_run_t s84_arm_run(const bot_profile *prof, int snap_at)
{
    bot_map *m = new_map();
    sim_world *w, *snap = NULL;
    s84i_run_t r;
    int t, n = 20 * 300;
    memset(&r, 0, sizeof r);
    sim_occ_from_buildings(m);
    bot_mission_init(m, 80); /* Conquest wie S80 */
    w = new_world(m, 8400u + 3000u, 900.0);
    w->n_bases = 2;
    memset(&w->base[0], 0, 2 * sizeof w->base[0]);
    w->base[0].pos.x = -1800.0; w->base[0].pos.z = 0.0; w->base[0].owner = 0; w->base[0].value = 50;
    w->base[1].pos.x = 0.0; w->base[1].pos.z = 1200.0; w->base[1].owner = 1; w->base[1].value = 50;
    sim_cq_setup(w, 100.0, 300);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 0.0, -600.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 250.0, -1000.0, 0.0);
    sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    r.first = -1;
    for (t = 0; t < n; t++) {
        double dx = w->vt[5].x - w->vt[0].x, dz = w->vt[5].z - w->vt[0].z;
        int before = w->vt[0].shots;
        if (snap_at > 0 && t == snap_at) { snap = (sim_world *)malloc(sizeof *w); memcpy(snap, w, sizeof *w); }
        sim_step(w);
        if (sqrt(dx * dx + dz * dz) < 900.0 && fabs(bot_wrap(atan2(dx, dz) - w->vt[0].yaw)) > 2.0) r.out++;
        r.shots += w->vt[0].shots > before;
        if (r.first < 0 && w->cq_first[0] >= 0) r.first = t;
    }
    r.af = (int)w->bot[0].ctr.af_ticks;
    r.takes = w->cq_takes[0];
    r.hash = w->hash;
    if (snap) {
        memcpy(w, snap, sizeof *w);
        for (t = snap_at; t < n; t++) sim_step(w);
        if (w->hash != r.hash) r.hash ^= 0xDEADu;
        free(snap);
    }
    free(w);
    free(m);
    return r;
}

static void s84_arm(void)
{
    bot_profile q0 = *P(2), q1 = *P(2), r0 = *P(0);
    s84i_run_t a, b, d, e;
    q0.w_armface = 0.0;
    q1.w_armface = 1.0;
    r0.w_armface = 1.0;
    a = s84_arm_run(&q1, 0);
    b = s84_arm_run(&q0, 0);
    d = s84_arm_run(&q1, 20 * 40);
    e = s84_arm_run(&r0, 0);
    printf("  S84I Ass Rumpf zum Ziel (w_armface 1): %d Ticks Kurs abgelenkt, Ziel ausserhalb des Arms %d Ticks, %d Schuss, Einnahmen %d (erste %.1f s) - "
           "ohne: %d, %d, %d Schuss, %d (%.1f s); Rekrut mit Feld: %d Ticks\n", a.af, a.out, a.shots, a.takes, a.first / 20.0, b.af, b.out, b.shots,
           b.takes, b.first / 20.0, e.af);
    CHECK(a.af > 20 && b.af == 0 && a.out < b.out && a.shots > b.shots, "S84I Kurs zum Ziel nur mit w_armface (%d/%d Ticks), Ziel ausserhalb %d < %d, "
          "Schuesse %d > %d", a.af, b.af, a.out, b.out, a.shots, b.shots);
    CHECK(a.takes >= 1, "S84I Einnehmer nimmt trotzdem ein (%d)", a.takes);
    CHECK(e.af == 0, "S84I Rekrut (Gefechtsmodell 0) ohne Kursablenkung (%d)", e.af);
    CHECK(d.hash == a.hash, "S84I Determinismus/Schnappschuss %08X / %08X", a.hash, d.hash);
}

/* J (Block 9): Gefechtslabor (loc_bots_duel, nur Labor) - mit bot_lab_duel_hold faehrt der Bot ohne Feuer auf den Gegner zu; ohne den Wert feuert er
 * wie bisher. Gegner untaetig, unverwundbar, ohne Munition bei (0,1500), Ass-Bot bei (0,0). Gemessen: Schuesse und Abstand nach 20 s Anfahrt, dann
 * Schuesse in 20 s nach der Freigabe; Standard (Wert 0) feuert und ist deterministisch. */
static void s84_duel_run(int hold_t, int n, int *shots_hold, int *shots_after, double *d_end, uint32_t *hash)
{
    bot_map *m = new_map();
    sim_world *w;
    int t;
    sim_occ_from_buildings(m);
    bot_mission_init(m, 81);
    w = new_world(m, 8400u + 3100u, 900.0);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 1500.0, 0.0);
    sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    *shots_hold = *shots_after = 0;
    for (t = 0; t < n; t++) {
        int before = w->vt[0].shots;
        bot_lab_duel_hold = t < hold_t;
        sim_step(w);
        if (t < hold_t) *shots_hold += w->vt[0].shots > before;
        else *shots_after += w->vt[0].shots > before;
        if (t == hold_t - 1 || (hold_t == 0 && t == 0)) *d_end = sqrt((w->vt[5].x - w->vt[0].x) * (w->vt[5].x - w->vt[0].x) + (w->vt[5].z - w->vt[0].z) * (w->vt[5].z - w->vt[0].z));
    }
    bot_lab_duel_hold = 0;
    *hash = w->hash;
    free(w);
    free(m);
}

static void s84_duel(void)
{
    int sh, sa, sh0, sa0, sh1, sa1;
    double d, d0, d1;
    uint32_t h, h0, h1;
    s84_duel_run(20 * 20, 20 * 40, &sh, &sa, &d, &h);
    s84_duel_run(0, 20 * 40, &sh0, &sa0, &d0, &h0);
    s84_duel_run(0, 20 * 40, &sh1, &sa1, &d1, &h1);
    printf("  S84J Gefechtslabor: Anfahrt 20 s ohne Feuer %d Schuss, Abstand 1500 -> %.0f m, danach %d Schuss; ohne Halten %d Schuss\n", sh, d, sa, sa0);
    CHECK(sh == 0 && d < 1200.0 && sa > 0, "S84J Anfahrt ohne Feuer (%d Schuss), naeher (%.0f m), nach der Freigabe Feuer (%d)", sh, d, sa);
    CHECK(sa0 > 0 && h0 == h1, "S84J Standard ohne Halten feuert (%d) und ist gleich (%08X/%08X)", sa0, h0, h1);
}

/* G (Block 4, Block 11): ausgelieferte Standardwerte nach dem gemeinsamen A/B (LOC_BOT_AI §52.8); seit Block 11 w_armface wie w_escort (Rekrut 0,
 * Veteran 0,5, Ass/Godlike 1) und W921 GMCH+EVNG im Standard (§52.15). w_escort besteht allein (Veteran 0,5, Ass/Godlike 1, Rekrut
 * ohne Begleiter 0); w_strafe_base fiel mit w_escort zusammen durch (Einnahmen, Ankunft); w_strafe/w_lowret/w_escfight/w_strafe_cov waren in allen
 * Stufen 0 (alle verworfen, in W938 entfernt). Schuetzt gegen versehentliches Wiedereinschalten ohne neue Messung. */
static void s84_defaults(void)
{
    static const char *nm[4] = { "Rekrut", "Veteran", "Ass", "Godlike" };
    static const double esc[4] = { 0.0, 0.5, 1.0, 1.0 };
    int p;
    for (p = 0; p < 4; p++) {
        const bot_profile *q = P(p);
        CHECK(q->w_escort == esc[p], "S84G %s w_escort %.2f (erwartet %.2f)", nm[p], q->w_escort, esc[p]);
        CHECK(q->w_armface == esc[p], "S84G %s w_armface %.2f (erwartet %.2f, Block 11)", nm[p], q->w_armface, esc[p]);
    }
    /* Block 11: W921-Paketteil GMCH+EVNG im Standard, Staerke nach Stufe wie w_armface */
    CHECK(BOT_W921_DEFAULT == (BOT_W921_GMCH | BOT_W921_EVNG), "S84G BOT_W921_DEFAULT %X (erwartet GMCH|EVNG %X)", BOT_W921_DEFAULT,
          BOT_W921_GMCH | BOT_W921_EVNG);
    bot_w921_lab(0u, 0u);
    for (p = 0; p < 4; p++) {
        static bot_state st;
        double g, e, t;
        memset(&st, 0, sizeof st);
        st.prof = *P(p);
        st.side = p & 1;
        st.platz = -1;
        g = bot_w921_use(&st, BOT_W921_GMCH);
        e = bot_w921_use(&st, BOT_W921_EVNG);
        t = bot_w921_use(&st, 1u << 0); /* frei (EVTAB in W938 entfernt): nie an */
        CHECK(g == esc[p] && e == esc[p] && t == 0.0, "S84G %s W921-Standard GMCH %.2f EVNG %.2f freies Bit 0 %.2f (erwartet %.2f/%.2f/0)", nm[p], g, e, t,
              esc[p], esc[p]);
    }
    printf("  S84G Standardwerte: w_escort und w_armface Rekrut/Veteran/Ass/Godlike %.1f/%.1f/%.1f/%.1f bzw. %.1f/%.1f/%.1f/%.1f, W921 GMCH+EVNG "
           "nach Stufe\n", P(0)->w_escort, P(1)->w_escort, P(2)->w_escort, P(3)->w_escort, P(0)->w_armface, P(1)->w_armface,
           P(2)->w_armface, P(3)->w_armface);
}

static void s84_fight(void)
{
    /* A-C (w_strafe), D (Basisfahrt), E (w_strafe_cov) in W938 Block 2 mit den Bausteinen entfernt */
    s84_esc();  /* F: Block 3 */
    s84_defaults(); /* G: Block 4 */
    /* H (Block 6, w_esc_eng) in W938 mit dem Baustein entfernt */
    s84_arm();      /* I: Block 7 */
    s84_duel();     /* J: Block 9 (Gefechtslabor) */
}
