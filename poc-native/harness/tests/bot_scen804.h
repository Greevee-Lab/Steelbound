/* bot_scen804.h - W804 BOT-AWARENESS: Selbsttest-Szenario (in bot_selftest.c eingebunden; synthetisch, erfundene Werte).
 * S69 Lagebewusstsein (LOC_BOT_AI §35): Bedrohungsbild nur aus Wahrgenommenem (Gegenprobe: unbemerkte Gegner zaehlen nicht, Arm/Lock nur im Blick der
 *     Stufe), Zielwahl in festen Lagen (Lock-Gegner, fast toter Gegner, Kreuzfeuer), Rueckzug bei Uebermacht trotz hoher LP und kein Rueckzug gegen einen
 *     schwaecheren Gegner, Dosierung je Stufe, Determinismus mit Schnappschuss. Weltbild von Hand (Bot steht im Ursprung, Rumpf und Arm nach +z). */

typedef struct {
    double x, z, yaw, aim, hp; /* hp = LP-Anteil */
    int type, firing, lock;    /* firing: 1 = feuert mit Kanone, 2 = mit MG (beobachtet); lock: lockt mich */
} s69_foe;

typedef struct {
    int target, intent, ret, lost, hold, pick;
    double m, hp;
    uint32_t hash;
} s69_res;

/* Bot (Platz 0, Seite 0, Kanone) gegen n Gegner (Plaetze 5..), ticks Ticks; hp0 = eigener LP-Anteil. Wand (Gebaeude) wall = 1: Quader bei z = -250
 * (verdeckt alles hinter mir). Gegner stehen still; Arm-Gier und Feuer wie angegeben (feuernd: Kanone beobachtet). */
static s69_res s69_run(bot_map *m, const bot_profile *pf, const s69_foe *f, int n, double hp0, int ticks)
{
    static bot_state st;
    static bot_world w;
    bot_cmd out;
    s69_res r;
    int t, i;
    memset(&r, 0, sizeof r);
    bot_init(&st, m, 0, 0, pf, ST_MEDIUM, 8040u);
    memset(&w, 0, sizeof w);
    w.valid = BOT_W_OWN_POS | BOT_W_OWN_AIM | BOT_W_OWN_HP | BOT_W_OWN_ENERGY | BOT_W_OWN_WEAPONS | BOT_W_VTS | BOT_W_VT_HP | BOT_W_VT_AIM |
              BOT_W_VT_FIRING | BOT_W_OWN_LOCKED_BY | BOT_W_TIME;
    w.time_left = 300.0;
    w.own.hp_max = m->vt[ST_MEDIUM].hp;
    w.own.hp = hp0 * w.own.hp_max;
    w.own.energy = w.own.energy_max = 100.0;
    w.own.lock_target = w.own.lock_cand = w.own.last_attacker = -1;
    for (t = 0; t < BOT_WSLOTS; t++) w.own.slot[t].weapon = BOT_NONE;
    w.own.slot[0].weapon = SW_CANNON;
    w.own.slot[0].mag = m->weapon[SW_CANNON].mag;
    w.own.slot[0].reserve = 6;
    w.own.active_main = 0;
    w.own.active_sub = 3;
    w.vt[0].present = w.vt[0].alive = 1;
    w.vt[0].type = ST_MEDIUM;
    w.vt[0].hp = w.own.hp;
    w.vt[0].hp_max = w.own.hp_max;
    for (i = 0; i < n; i++) {
        bot_vt *v = &w.vt[5 + i];
        v->present = v->alive = 1;
        v->side = 1;
        v->type = f[i].type;
        v->pos.x = f[i].x;
        v->pos.z = f[i].z;
        v->hull_yaw = f[i].yaw;
        v->aim_yaw = f[i].aim;
        v->hp_max = m->vt[f[i].type].hp;
        v->hp = f[i].hp * v->hp_max;
        v->firing = f[i].firing;
        v->fired_weapon = f[i].firing == 2 ? SW_MG : (f[i].firing ? SW_CANNON : BOT_NONE);
        if (f[i].lock) w.own.locked_by |= (uint16_t)(1u << (5 + i));
    }
    for (t = 0; t < ticks; t++) {
        bot_think(&st, &w, m, t, &out);
        if (st.intent == BOT_INT_RETREAT && !r.ret) { r.ret = 1; r.hp = w.own.hp / w.own.hp_max; }
        r.hash = bot_cmd_hash(r.hash, &out);
    }
    r.target = st.target;
    r.intent = st.intent;
    r.m = st.sit_m;
    r.lost = (int)st.ctr.sit_lost;
    r.hold = (int)st.ctr.sit_hold;
    r.pick = (int)st.ctr.sit_pick;
    return r;
}

static bot_profile s69_nosit(int lvl)
{
    bot_profile p = *P(lvl);
    p.feat &= ~BOT_F_SIT;
    return p;
}

static void s69_awareness(void)
{
    bot_map *m = new_map(), *mw = new_map();
    static const char *nm[4] = { "Rekrut", "Veteran", "Ass", "Godlike" };
    /* Bedrohung vorn: mittlerer VT 500 m vor mir feuert auf mich */
    s69_foe front = { 0.0, 500.0, BOT_PI, BOT_PI, 1.0, ST_MEDIUM, 1, 0 };
    s69_foe set[4];
    s69_res a[4], b[4], c[4], d[4];
    int lvl, ok;
    bot_mission_init(m, 804);
    sim_map_building(mw, 0.0, -250.0, 400.0, 10.0, 0.0, 30.0); /* Wand hinter mir */
    sim_occ_from_buildings(mw);
    bot_mission_init(mw, 804);
    /* --- Gegenprobe Wahrnehmung: zwei schwere VTs 450 m hinter mir zielen auf mich (ohne Lock, ohne Feuer) */
    for (lvl = 0; lvl < 4; lvl++) {
        set[0] = front;
        set[1] = (s69_foe){ -150.0, -450.0, 0.0, bot_atan2(150.0, 450.0), 1.0, ST_HEAVY, 0, 0 };
        set[2] = (s69_foe){ 150.0, -450.0, 0.0, bot_atan2(-150.0, 450.0), 1.0, ST_HEAVY, 0, 0 };
        a[lvl] = s69_run(m, P(lvl), set, 1, 1.0, 40);          /* nur vorn */
        b[lvl] = s69_run(mw, P(lvl), set, 3, 1.0, 40);         /* + hinter der Wand: unbemerkt */
        c[lvl] = s69_run(m, P(lvl), set, 3, 1.0, 40);          /* + sichtbar hinter mir, Arm auf mich */
        set[1].lock = set[2].lock = 1;
        d[lvl] = s69_run(m, P(lvl), set, 3, 1.0, 40);          /* + sie locken mich (Warnton ohne Richtung) */
        printf("  S69 Wahrnehmung %s: Kampfbilanz vorn %.2f, + 2 hinter Wand %.2f, + 2 hinten sichtbar %.2f, + Lock %.2f\n", nm[lvl], a[lvl].m, b[lvl].m,
               c[lvl].m, d[lvl].m);
    }
    ok = 1;
    for (lvl = 1; lvl < 4; lvl++) ok &= fabs(a[lvl].m - b[lvl].m) < 1e-9 && c[lvl].m > a[lvl].m && a[lvl].m > 0.0;
    CHECK(ok, "S69 unbemerkte Gegner zaehlen nicht (Wand), gesehene schon");
    /* Arm hinter mir nur rundum wahrgenommen (Godlike) - Ass/Veteran sehen dort nur die Position (Radar): Anstieg kleiner */
    CHECK(c[3].m - a[3].m > 1.5 * (c[2].m - a[2].m) && c[3].m - a[3].m > 1.5 * (c[1].m - a[1].m),
          "S69 Arm hinter mir nur rundum zugeordnet: Godlike +%.2f, Ass +%.2f, Veteran +%.2f", c[3].m - a[3].m, c[2].m - a[2].m, c[1].m - a[1].m);
    /* Warnton: hebt die Bedrohung der Unsichtbaren (einer davon lockt mich), Rekrut ohne Bild */
    CHECK(d[2].m > c[2].m && d[1].m > c[1].m && a[0].m == 0.0 && c[0].m == 0.0, "S69 Warnton ohne Richtung / Rekrut ohne Bild");

    /* --- Zielwahl Lock-Gegner: zwei gleiche VTs, der weitere lockt mich (Arm auf mich), der naehere schaut quer */
    {
        s69_foe two[2] = { { -200.0, 560.0, 1.5708, 1.5708, 1.0, ST_MEDIUM, 0, 0 }, { 200.0, 720.0, BOT_PI, bot_atan2(-200.0, -720.0), 1.0, ST_MEDIUM, 0, 1 } };
        int pk[4];
        bot_profile ns = s69_nosit(BOT_PROFILE_ACE);
        s69_res x = s69_run(m, &ns, two, 2, 1.0, 40);
        for (lvl = 0; lvl < 4; lvl++) pk[lvl] = s69_run(m, P(lvl), two, 2, 1.0, 40).target;
        printf("  S69 Zielwahl Lock (6 lockt mich, 5 naeher): Rekrut %d Veteran %d Ass %d Godlike %d; Ass ohne Lagebild %d\n", pk[0], pk[1], pk[2], pk[3],
               x.target);
        CHECK(pk[1] == 6 && pk[2] == 6 && pk[3] == 6 && pk[0] == 5, "S69 Zielwahl Lock-Gegner: Rekrut %d Veteran %d Ass %d Godlike %d", pk[0], pk[1],
              pk[2], pk[3]);
    }
    /* --- Zielwahl fast toter Gegner: beide zielen auf mich, der weitere hat 1/4 LP */
    {
        s69_foe two[2] = { { -200.0, 560.0, BOT_PI, bot_atan2(200.0, -560.0), 1.0, ST_MEDIUM, 0, 0 },
                           { 200.0, 700.0, BOT_PI, bot_atan2(-200.0, -700.0), 0.24, ST_MEDIUM, 0, 0 } };
        int pk[4];
        for (lvl = 0; lvl < 4; lvl++) pk[lvl] = s69_run(m, P(lvl), two, 2, 1.0, 40).target;
        printf("  S69 Zielwahl fast tot (6 mit 1/4 LP, weiter): Rekrut %d Veteran %d Ass %d Godlike %d\n", pk[0], pk[1], pk[2], pk[3]);
        CHECK(pk[1] == 6 && pk[2] == 6 && pk[3] == 6 && pk[0] == 5, "S69 Zielwahl fast toter Gegner: Rekrut %d Veteran %d Ass %d Godlike %d", pk[0],
              pk[1], pk[2], pk[3]);
    }
    /* --- Kreuzfeuer: zwei feuern aus 90 Grad auf mich (links 450 m, vorn 450 m) - Lage verloren, Rueckzug weg von beiden (Richtung) */
    {
        s69_foe two[2] = { { -450.0, 0.0, 1.5708, 1.5708, 1.0, ST_MEDIUM, 1, 0 }, { 0.0, 450.0, BOT_PI, BOT_PI, 1.0, ST_MEDIUM, 1, 0 } };
        s69_res x[4];
        for (lvl = 0; lvl < 4; lvl++) x[lvl] = s69_run(m, P(lvl), two, 2, 1.0, 40);
        printf("  S69 Kreuzfeuer (2 aus 90 Grad, volle LP): Kampfbilanz Veteran %.2f Ass %.2f Godlike %.2f; Rueckzug %d/%d/%d (Rekrut %d)\n", x[1].m, x[2].m,
               x[3].m, x[1].ret, x[2].ret, x[3].ret, x[0].ret);
        CHECK(x[1].ret && x[2].ret && x[3].ret && !x[0].ret, "S69 Kreuzfeuer: Rueckzug Veteran/Ass/Godlike, Rekrut nicht");
    }
    /* --- Rueckzug bei Uebermacht trotz hoher LP: zwei Schwere vorn feuern auf mich; mit gleichem Profil ohne Lagebild kein Rueckzug */
    {
        s69_foe two[2] = { { -120.0, 480.0, BOT_PI, bot_atan2(120.0, -480.0), 1.0, ST_HEAVY, 1, 1 }, { 120.0, 480.0, BOT_PI, bot_atan2(-120.0, -480.0), 1.0, ST_HEAVY, 1, 1 } };
        s69_res x[4], y;
        bot_profile ns = s69_nosit(BOT_PROFILE_ACE);
        for (lvl = 0; lvl < 4; lvl++) x[lvl] = s69_run(m, P(lvl), two, 2, 0.9, 40);
        y = s69_run(m, &ns, two, 2, 0.9, 40);
        printf("  S69 Uebermacht (2 Schwere, 90 %% LP): Kampfbilanz Veteran %.2f Ass %.2f Godlike %.2f; Rueckzug %d/%d/%d bei %.0f %% LP, Rekrut %d, Ass ohne "
               "Lagebild %d\n", x[1].m, x[2].m, x[3].m, x[1].ret, x[2].ret, x[3].ret, 100.0 * x[3].hp, x[0].ret, y.ret);
        CHECK(x[1].ret && x[2].ret && x[3].ret && x[3].hp > 0.8 && x[1].lost > 0 && !x[0].ret && !y.ret, "S69 Rueckzug bei Uebermacht trotz hoher LP");
    }
    /* --- dieselben zwei Schweren 1300 m vorn, beide locken und zielen auf mich, noch kein Schuss: ausser Reichweite kein Lage-Rueckzug (vorher loeste die
     * Vorannahme der Hoechstreichweite ihn 1,4 km vor dem Erstkontakt aus - Ersatzwelt S41 Erstkontakt 86 -> 155 s) */
    {
        s69_foe two[2] = { { -120.0, 1300.0, BOT_PI, bot_atan2(120.0, -1300.0), 1.0, ST_HEAVY, 0, 1 }, { 120.0, 1300.0, BOT_PI, bot_atan2(-120.0, -1300.0), 1.0, ST_HEAVY, 0, 1 } };
        s69_res x[4];
        for (lvl = 1; lvl < 4; lvl++) x[lvl] = s69_run(m, P(lvl), two, 2, 0.9, 40);
        printf("  S69 ausser Reichweite (2 Schwere 1300 m, Lock, kein Schuss): Kampfbilanz Veteran %.2f Ass %.2f Godlike %.2f; Lage-Rueckzug %d/%d/%d\n", x[1].m,
               x[2].m, x[3].m, x[1].lost, x[2].lost, x[3].lost);
        CHECK(!x[1].lost && !x[2].lost && !x[3].lost, "S69 kein Lage-Rueckzug ausser Reichweite");
    }
    /* --- kein Rueckzug gegen einen schwaecheren Gegner: ich 18 % LP (unter der LP-Schwelle), Gegner Spaeher (Typ nur mit MG) mit 1/4 LP feuert aus 380 m mit dem MG auf mich */
    {
        s69_foe one[1] = { { 0.0, 380.0, BOT_PI, BOT_PI, 0.24, ST_SCOUT, 2, 0 } };
        s69_res x[4], y;
        bot_profile ns = s69_nosit(BOT_PROFILE_ACE);
        bot_map *ms = new_map();
        ms->vt[ST_SCOUT].allowed = (1ull << SW_MG) | (1ull << SW_SUBMG); /* Spaeher-Typ nur mit MG (Vorannahme seiner Waffen) */
        bot_mission_init(ms, 804);
        for (lvl = 0; lvl < 4; lvl++) x[lvl] = s69_run(ms, P(lvl), one, 1, 0.18, 40);
        y = s69_run(ms, &ns, one, 1, 0.18, 40);
        free(ms);
        printf("  S69 schwaecherer Gegner (ich 18 %% LP, Spaeher mit 1/4, MG): Kampfbilanz Veteran %.2f Ass %.2f Godlike %.2f; Rueckzug %d/%d/%d, gehalten "
               "%d/%d/%d; Ass ohne Lagebild Rueckzug %d\n", x[1].m, x[2].m, x[3].m, x[1].ret, x[2].ret, x[3].ret, x[1].hold, x[2].hold, x[3].hold, y.ret);
        CHECK(!x[2].ret && !x[3].ret && x[2].hold > 0 && x[3].hold > 0 && y.ret, "S69 kein Rueckzug gegen schwaecheren Gegner (Ass/Godlike), ohne Lagebild schon");
    }
    /* --- Dosierung je Stufe: Gewicht, Rueckzugsschwelle, Wert-Faktor */
    {
        double wv = P(BOT_PROFILE_VETERAN)->w_sit, wa = P(BOT_PROFILE_ACE)->w_sit, wg = P(BOT_PROFILE_GODLIKE)->w_sit, wr = P(BOT_PROFILE_RECRUIT)->w_sit;
        printf("  S69 Dosierung w_sit Rekrut %.2f Veteran %.2f Ass %.2f Godlike %.2f; Rueckzug ab Kampfbilanz %.2f / %.2f / %.2f, LP-Rueckzug halten unter "
               "%.2f / %.2f / %.2f\n", wr, wv, wa, wg, BOT_SIT_LOST + BOT_SIT_LOST_W * (1 - wv), BOT_SIT_LOST + BOT_SIT_LOST_W * (1 - wa),
               BOT_SIT_LOST + BOT_SIT_LOST_W * (1 - wg), BOT_SIT_HOLD * wv, BOT_SIT_HOLD * wa, BOT_SIT_HOLD * wg);
        CHECK(wr == 0.0 && wv > 0.0 && wv < wa && wa < wg && wg == 1.0, "S69 Dosierung je Stufe");
    }
    /* --- Staerkeregler (W738): w_sit auf den Stufenpunkten genau, dazwischen linear und monoton (Kampagne: Feinstaerke) */
    {
        static const int pw[] = { 0, 50, 100, 150, 200, 250, 300 };
        double w[7], prev = -1.0;
        int i, ok = 1;
        for (i = 0; i < 7; i++) {
            bot_profile q;
            bot_profile_power(pw[i], &q);
            w[i] = q.w_sit;
            if (w[i] < prev) ok = 0;
            prev = w[i];
        }
        printf("  S69 Staerkeregler w_sit: 0 %.3f, 50 %.3f, 100 %.3f, 150 %.3f, 200 %.3f, 250 %.3f, 300 %.3f\n", w[0], w[1], w[2], w[3], w[4], w[5], w[6]);
        ok = ok && w[0] == P(BOT_PROFILE_RECRUIT)->w_sit && w[2] == P(BOT_PROFILE_VETERAN)->w_sit && w[4] == P(BOT_PROFILE_ACE)->w_sit &&
             w[6] == P(BOT_PROFILE_GODLIKE)->w_sit && fabs(w[3] - 0.5 * (w[2] + w[4])) < 1e-12 && w[1] > w[0] && w[1] < w[2];
        CHECK(ok, "S69 w_sit im Staerkeregler (Stufen exakt, dazwischen linear)");
    }
    free(m);
    free(mw);
}

/* Determinismus: Trupp 3 gegen 3 mit Lagebild (Ass/Godlike/Veteran gemischt) zweimal + Rueckspielen ab Tick 1200 aus dem Schnappschuss */
static void s69_determinism(void)
{
    bot_map *m = new_map();
    sim_world *a, *b, *snap;
    int t, i, k;
    uint32_t h1, h2, h3, lost = 0, picks = 0;
    sim_map_hill(m, 0, 500, 40, 220);
    bot_mission_init(m, 690);
    a = new_world(m, 690, 600);
    b = new_world(m, 690, 600);
    snap = new_world(m, 690, 600);
    for (k = 0; k < 2; k++) {
        sim_world *w = k ? b : a;
        for (i = 0; i < 3; i++) {
            sim_add(w, i, 0, i == 1 ? ST_HEAVY : ST_MEDIUM, SIM_CTL_BOT, P(BOT_PROFILE_VETERAN + i), -900.0 + 40.0 * i, -120.0 + 120.0 * i, 1.5708);
            sim_add(w, 5 + i, 1, i == 2 ? ST_LIGHT : ST_MEDIUM, SIM_CTL_BOT, P(BOT_PROFILE_GODLIKE - i), 900.0 - 40.0 * i, 120.0 - 120.0 * i, -1.5708);
            sim_loadout(w, i, SW_CANNON, SW_MG, SW_MISSILE, -1);
            sim_loadout(w, 5 + i, SW_CANNON, SW_MG, SW_MISSILE, -1);
        }
    }
    for (t = 0; t < 2400; t++) sim_step(a);
    for (t = 0; t < 2400; t++) {
        sim_step(b);
        if (t == 1199) memcpy(snap, b, sizeof(*b));
    }
    h1 = a->hash;
    h2 = b->hash;
    for (i = 0; i < BOT_MAX_VT; i++) { lost += a->bot[i].ctr.sit_lost; picks += a->bot[i].ctr.sit_pick; }
    memcpy(b, snap, sizeof(*b));
    for (t = 1200; t < 2400; t++) sim_step(b);
    h3 = b->hash;
    printf("  S69 Determinismus Lagebild (3 gegen 3, Stufen gemischt): Satz-Hash %08X (2 Laeufe + Rueckspielen ab Tick 1200), Lage-Rueckzuege %u, Wertwahl %u\n",
           h1, lost, picks);
    CHECK(h1 == h2 && h1 == h3, "S69 Determinismus: %08X / %08X / %08X", h1, h2, h3);
    free(a); free(b); free(snap); free(m);
}

/* Teamtaktik mit Lagebild gegen ohne (beide Seiten Ass mit Teamtaktik, nur die eine mit BOT_F_SIT) - Kennzahl, kein Muss (Ersatzwelt) */
static void s69_squad_ab(void)
{
    static const int TY[3][3] = { { ST_MEDIUM, ST_LIGHT, ST_HEAVY }, { ST_LIGHT, ST_MEDIUM, ST_MEDIUM }, { ST_HEAVY, ST_SCOUT, ST_MEDIUM } };
    bot_map *m = new_map();
    int seed, i, won = 0, lost = 0, k_on = 0, k_off = 0, n = 60;
    sim_map_hill(m, 0, 500, 40, 220);
    bot_mission_init(m, 47);
    for (seed = 0; seed < n; seed++) {
        sim_world *w = new_world(m, 6900u + (uint32_t)seed, 600.0);
        int on = seed & 1, a_on = 0, a_off = 0, t;
        for (i = 0; i < 3; i++) {
            sim_add(w, i, 0, TY[seed % 3][i], SIM_CTL_BOT, P(BOT_PROFILE_ACE), -900.0 + 40.0 * i, -120.0 + 120.0 * i, 1.5708);
            sim_add(w, 5 + i, 1, TY[seed % 3][i], SIM_CTL_BOT, P(BOT_PROFILE_ACE), 900.0 - 40.0 * i, 120.0 - 120.0 * i, -1.5708);
            sim_loadout(w, i, SW_CANNON, SW_MG, SW_MISSILE, -1);
            sim_loadout(w, 5 + i, SW_CANNON, SW_MG, SW_MISSILE, -1);
            w->bot[i].prof.feat &= ~BOT_F_PATHCUT;
            w->bot[5 + i].prof.feat &= ~BOT_F_PATHCUT;
            w->bot[on ? i : 5 + i].prof.feat &= ~BOT_F_SIT;
        }
        for (t = 0; t < 20 * 240; t++) {
            int a0 = 0, a1 = 0;
            sim_step(w);
            for (i = 0; i < 3; i++) { a0 += w->vt[i].alive; a1 += w->vt[5 + i].alive; }
            if (!a0 || !a1) break;
        }
        for (i = 0; i < 3; i++) {
            int pon = on ? 5 + i : i, poff = on ? i : 5 + i;
            a_on += w->vt[pon].alive;
            a_off += w->vt[poff].alive;
            k_on += w->vt[pon].kills;
            k_off += w->vt[poff].kills;
        }
        if (a_on > a_off) won++;
        else if (a_on < a_off) lost++;
        free(w);
    }
    printf("  S69 Trupp Ass 3 gegen 3, Lagebild an gegen aus (beide Teamtaktik, %d Gefechte): %d Siege / %d Niederlagen, Abschuesse %d:%d\n", n, won, lost,
           k_on, k_off);
    free(m);
}

static void s69_aware(void)
{
    s69_awareness();
    s69_determinism();
    s69_squad_ab();
}
