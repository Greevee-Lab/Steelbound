/* bot_scen735.h - W735 BOT-DODGE-FAIR: Selbsttest-Szenario (in bot_selftest.c eingebunden; synthetisch, erfundene Werte).
 * S62 Ausweichen nur vor dem, was der Bot wahrnimmt (LOC_BOT_AI §28): Geschoss oder Schuetze im Wahrnehmungskegel der Stufe um die Arm-Gier
 *     (Nutzer 8.12.: Rekrut 90, Veteran 180, Ass ~200 Grad, Godlike rundum), Warnung des Spiels (Geschoss unter Lock auf mich, Lenkrakete <= 1000 m;
 *     nicht fuer den Rekruten) oder Treffer-Aufmerksamkeit (Ass/Veteran ab dem 1. Treffer, Rekrut nach 3, verzoegert, BOT_AWARE_TICKS lang rundum).
 *     Je Fall 8 Geschosse (eigene Kennung, frischer Bot), Vergleich mit derselben Stufe ohne die Regel (evade_view = BOT_PI). */

typedef struct { int dodges, cls[3]; } fair_res;

/* Bot steht (Rumpf Gier 0 = +z), Arm-Gier arm, volle Energie; Kanone (210 m/s) aus 330 m genau auf die Mitte aus der Richtung ang (rad, 0 = von
 * vorn, BOT_PI = von hinten; Schuetze 1200 m in derselben Richtung); target = Lock-Ziel des Schuetzen (0 = ich, -1 = ohne Lock). hits > 0: vorher
 * so viele Treffer (je 40 LP, alle 5 Ticks), das Geschoss startet pre Ticks nach dem letzten Treffer */
static fair_res fair_run(bot_map *m, const bot_profile *pf, double ang, int target, int guided, double arm, int hits, int pre)
{
    static bot_state st;
    static bot_world w;
    fair_res r;
    bot_cmd out;
    int n, t, k, t0 = hits > 0 ? 5 * hits + pre : 0;
    double sx = sin(ang), sz = cos(ang);
    memset(&r, 0, sizeof r);
    for (n = 0; n < 8; n++) {
        bot_init(&st, m, 0, 0, pf, ST_MEDIUM, 7350u + (uint32_t)n);
        memset(&w, 0, sizeof w);
        w.valid = BOT_W_OWN_POS | BOT_W_OWN_AIM | BOT_W_OWN_HP | BOT_W_OWN_ENERGY | BOT_W_OWN_WEAPONS | BOT_W_VTS | BOT_W_PROJ;
        w.time_left = 300.0;
        w.own.hp = w.own.hp_max = 3200.0;
        w.own.energy = w.own.energy_max = 100.0;
        w.own.aim_yaw = arm;
        w.own.lock_target = -1;
        w.own.last_attacker = -1;
        for (t = 0; t < BOT_WSLOTS; t++) w.own.slot[t].weapon = BOT_NONE;
        w.vt[0].present = w.vt[0].alive = 1;
        w.vt[0].type = ST_MEDIUM;
        w.vt[5].present = w.vt[5].alive = 1;
        w.vt[5].side = 1;
        w.vt[5].type = ST_HEAVY;
        w.vt[5].pos.x = 1200.0 * sx;
        w.vt[5].pos.z = 1200.0 * sz;
        for (t = 0; t < t0 + 60; t++) {
            double d = 330.0 - 210.0 * (t - t0) * BOT_TICK_S;
            if (hits > 0 && t > 0 && t <= 5 * hits && t % 5 == 0) w.own.hp -= 40.0; /* Treffer (MG, unsichtbar - keine Geschossliste) */
            w.n_proj = t >= t0 && d > 5.0 ? 1 : 0;
            w.proj[0].id = 7350u + (uint32_t)n;
            w.proj[0].pos.x = d * sx;
            w.proj[0].pos.y = 0.5 * m->vm.target_height;
            w.proj[0].pos.z = d * sz;
            w.proj[0].vel.x = -210.0 * sx;
            w.proj[0].vel.z = -210.0 * sz;
            w.proj[0].age = 1.0 + (t - t0) * BOT_TICK_S;
            w.proj[0].owner = 5;
            w.proj[0].target = target;
            w.proj[0].guided = guided;
            w.proj[0].weapon = guided ? SW_MISSILE : SW_CANNON;
            bot_think(&st, &w, m, t, &out);
        }
        r.dodges += st.ctr.pv_dodge[0] + st.ctr.pv_dodge[1] + st.ctr.pv_dodge[2] > 0; /* Seitenschritt, Lenken oder Tempo */
        for (k = 0; k < 3; k++) r.cls[k] += (int)st.ctr.pv_thr[k];
    }
    return r;
}

static fair_res fair_case(bot_map *m, const bot_profile *pf, int dir, int target, int guided, double arm)
{
    return fair_run(m, pf, dir > 0 ? 0.0 : BOT_PI, target, guided, arm, 0, 0);
}

/* Treffer-Aufmerksamkeit im Zustand: nach hits Treffern (alle 5 Ticks) ab wann (Ticks nach dem letzten Treffer) und wie lange rundum; -1 = nie */
static int fair_aware(bot_map *m, const bot_profile *pf, int hits, int *len)
{
    static bot_state st;
    static bot_world w;
    bot_cmd out;
    int t, from = -1, last = 5 * hits;
    bot_init(&st, m, 0, 0, pf, ST_MEDIUM, 7359u);
    memset(&w, 0, sizeof w);
    w.valid = BOT_W_OWN_POS | BOT_W_OWN_AIM | BOT_W_OWN_HP | BOT_W_OWN_ENERGY | BOT_W_OWN_WEAPONS | BOT_W_VTS | BOT_W_PROJ;
    w.time_left = 300.0;
    w.own.hp = w.own.hp_max = 3200.0;
    w.own.energy = w.own.energy_max = 100.0;
    w.own.lock_target = -1;
    w.own.last_attacker = -1;
    for (t = 0; t < BOT_WSLOTS; t++) w.own.slot[t].weapon = BOT_NONE;
    w.vt[0].present = w.vt[0].alive = 1;
    w.vt[0].type = ST_MEDIUM;
    *len = 0;
    for (t = 0; t < last + BOT_AWARE_TICKS + 100; t++) {
        uint32_t a0 = st.ctr.aw_ticks;
        if (t > 0 && t <= last && t % 5 == 0) w.own.hp -= 40.0;
        bot_think(&st, &w, m, t, &out);
        if (st.ctr.aw_ticks > a0) { if (from < 0) from = t - last; (*len)++; }
    }
    return from;
}

static void s62_dodge_fair(void)
{
    static const int PROFS[4] = { BOT_PROFILE_RECRUIT, BOT_PROFILE_VETERAN, BOT_PROFILE_ACE, BOT_PROFILE_GODLIKE };
    static const double ANG[5] = { 60.0, 95.0, 120.0, 170.0, 180.0 };
    bot_map *m = new_map();
    int k, a;
    bot_mission_init(m, 62);
    CHECK(P(BOT_PROFILE_RECRUIT)->evade_view < P(BOT_PROFILE_VETERAN)->evade_view && P(BOT_PROFILE_VETERAN)->evade_view < P(BOT_PROFILE_ACE)->evade_view &&
              P(BOT_PROFILE_ACE)->evade_view < BOT_PI && P(BOT_PROFILE_GODLIKE)->evade_view >= BOT_PI && P(BOT_PROFILE_REF)->evade_view == P(BOT_PROFILE_ACE)->evade_view,
          "S62 Profile: Kegel Rekrut < Veteran < Ass < rundum = Godlike, Referenz wie Ass");
    CHECK(!(P(BOT_PROFILE_RECRUIT)->feat & BOT_F_EVWARN) && (P(BOT_PROFILE_VETERAN)->feat & BOT_F_EVWARN) && (P(BOT_PROFILE_ACE)->feat & BOT_F_EVWARN),
          "S62 Profile: Warnton zaehlt fuer Veteran/Ass, nicht fuer den Rekruten");
    for (k = 0; k < 4; k++) {
        bot_profile pf = *P(PROFS[k]), old = pf;
        fair_res back, back0, front, front0, lock, lock0, arm, arm0, mis, mis0, aw1, aw3, aw1e;
        int warn = (pf.feat & BOT_F_EVWARN) != 0, god = pf.evade_view >= BOT_PI, ok = 1, from1, from3, len1, len3;
        char ln[160];
        old.evade_view = BOT_PI; /* ohne die Regel (Stand vor W735) */
        old.feat |= BOT_F_EVWARN;
        back = fair_case(m, &pf, -1, -1, 0, 0.0);
        back0 = fair_case(m, &old, -1, -1, 0, 0.0);
        front = fair_case(m, &pf, 1, -1, 0, 0.0);
        front0 = fair_case(m, &old, 1, -1, 0, 0.0);
        lock = fair_case(m, &pf, -1, 0, 0, 0.0);         /* Kanone unter Lock von hinten: Warnton */
        lock0 = fair_case(m, &old, -1, 0, 0, 0.0);
        arm = fair_case(m, &pf, -1, -1, 0, BOT_PI);      /* Arm (und damit die Sicht) nach hinten gedreht */
        arm0 = fair_case(m, &old, -1, -1, 0, BOT_PI);
        mis = fair_case(m, &pf, -1, 0, 1, 0.0);          /* Lenkrakete auf mich von hinten (330 m < 1000 m): Raketenalarm */
        mis0 = fair_case(m, &old, -1, 0, 1, 0.0);
        printf("  S62 %s ausgewichen von 8 (ohne Regel): von hinten %d (%d), von vorn %d (%d), unter Lock von hinten %d (%d), Arm nach hinten %d (%d), "
               "Lenkrakete von hinten %d (%d); Klassen hinten/vorn/Lock %d-%d-%d / %d-%d-%d / %d-%d-%d\n", pf.name, back.dodges, back0.dodges, front.dodges,
               front0.dodges, lock.dodges, lock0.dodges, arm.dodges, arm0.dodges, mis.dodges, mis0.dodges, back.cls[0], back.cls[1], back.cls[2],
               front.cls[0], front.cls[1], front.cls[2], lock.cls[0], lock.cls[1], lock.cls[2]);
        if (god)
            CHECK(back.dodges == back0.dodges && back.dodges >= 7, "S62 Godlike weicht von hinten aus: %d (ohne Regel %d)", back.dodges, back0.dodges);
        else
            CHECK(back.dodges == 0 && back0.dodges > 0, "S62 %s weicht ohne Sicht und Warnung von hinten nicht aus: %d (ohne Regel %d)", pf.name,
                  back.dodges, back0.dodges);
        CHECK(front.dodges == front0.dodges && front.dodges > 0, "S62 %s von vorn wie bisher: %d (ohne Regel %d)", pf.name, front.dodges, front0.dodges);
        if (warn) {
            CHECK(lock.dodges == lock0.dodges && lock.dodges > 0, "S62 %s Lock-Warnung von hinten -> Ausweichen erlaubt: %d (ohne Regel %d)", pf.name,
                  lock.dodges, lock0.dodges);
            CHECK(mis.dodges == mis0.dodges && mis.dodges > 0, "S62 %s Raketenalarm von hinten: %d (ohne Regel %d)", pf.name, mis.dodges, mis0.dodges);
        } else
            CHECK(lock.dodges == 0 && mis.dodges == 0 && lock0.dodges > 0, "S62 %s reagiert nicht auf den Warnton: Lock %d, Rakete %d (ohne Regel %d)",
                  pf.name, lock.dodges, mis.dodges, lock0.dodges);
        CHECK(arm.dodges == arm0.dodges && arm.dodges > 0, "S62 %s Sicht folgt dem Arm: %d (ohne Regel %d)", pf.name, arm.dodges, arm0.dodges);
        CHECK(back.cls[BOT_PV_BLIND] == 8 && front.cls[BOT_PV_SEEN] == 8 && lock.cls[BOT_PV_WARN] == 8 && arm.cls[BOT_PV_SEEN] == 8,
              "S62 %s Klassen: hinten unbemerkt %d, vorn Hauptmonitor %d, Lock Warnung %d, Arm hinten Hauptmonitor %d", pf.name, back.cls[BOT_PV_BLIND],
              front.cls[BOT_PV_SEEN], lock.cls[BOT_PV_WARN], arm.cls[BOT_PV_SEEN]);
        /* Kegel je Stufe: Geschoss aus 60/95/120/170/180 Grad ohne Warnung - ausgewichen wie ohne Regel genau dann, wenn im Kegel, sonst nie */
        snprintf(ln, sizeof ln, "  S62 %s Kegel %.0f Grad:", pf.name, 2.0 * pf.evade_view * 180.0 / BOT_PI);
        printf("%s", ln);
        for (a = 0; a < 5; a++) {
            double r = ANG[a] * BOT_PI / 180.0;
            fair_res x = fair_run(m, &pf, r, -1, 0, 0.0, 0, 0), x0 = fair_run(m, &old, r, -1, 0, 0.0, 0, 0);
            int in = r <= pf.evade_view + 1e-6;
            printf(" %.0f=%d(%d)", ANG[a], x.dodges, x0.dodges);
            if (in ? x.dodges != x0.dodges : x.dodges != 0) ok = 0;
            if (x0.dodges == 0) ok = 0;
        }
        printf("\n");
        CHECK(ok, "S62 %s weicht genau im Kegel aus (Halbwinkel %.0f Grad)", pf.name, pf.evade_view * 180.0 / BOT_PI);
        /* Treffer-Aufmerksamkeit: Geschoss von hinten ohne Warnung, kurz nach Treffern */
        from1 = fair_aware(m, &pf, 1, &len1);
        from3 = fair_aware(m, &pf, 3, &len3);
        aw1 = fair_run(m, &pf, BOT_PI, -1, 0, 0.0, 1, from1 >= 0 ? from1 : 0);   /* Geschoss kommt beim Einsetzen der Aufmerksamkeit */
        aw3 = fair_run(m, &pf, BOT_PI, -1, 0, 0.0, 3, from3 >= 0 ? from3 : 0);
        aw1e = fair_run(m, &pf, BOT_PI, -1, 0, 0.0, 1, BOT_AWARE_TICKS + 40);  /* Fenster abgelaufen */
        printf("  S62 %s Treffer-Aufmerksamkeit: nach 1 Treffer ab %d Ticks fuer %d, nach 3 ab %d fuer %d; von hinten ausgewichen nach 1 %d, nach 3 %d, "
               "nach Ablauf %d\n", pf.name, from1, len1, from3, len3, aw1.dodges, aw3.dodges, aw1e.dodges);
        if (!god) {
            CHECK(aw1e.dodges == 0, "S62 %s Aufmerksamkeit endet nach BOT_AWARE_TICKS: %d", pf.name, aw1e.dodges);
            if (pf.aware_hits <= 1)
                CHECK(from1 == (int)(pf.aware_delay_s / BOT_TICK_S + 0.5) && len1 == BOT_AWARE_TICKS && aw1.dodges == back0.dodges,
                      "S62 %s aufmerksam ab dem 1. Treffer nach %d Ticks fuer %d, dann rundum: %d (ohne Regel %d)", pf.name, from1, len1, aw1.dodges, back0.dodges);
            else
                CHECK(from1 < 0 && aw1.dodges == 0 && from3 == (int)(pf.aware_delay_s / BOT_TICK_S + 0.5) && len3 == BOT_AWARE_TICKS && aw3.dodges == back0.dodges,
                      "S62 %s erst nach %d Treffern aufmerksam (nach 1: %d, nach 3 ab %d Ticks fuer %d, ausgewichen %d, ohne Regel %d)", pf.name,
                      pf.aware_hits, from1, from3, len3, aw3.dodges, back0.dodges);
        }
    }
    CHECK(P(BOT_PROFILE_ACE)->aware_delay_s < P(BOT_PROFILE_VETERAN)->aware_delay_s && P(BOT_PROFILE_VETERAN)->aware_delay_s < P(BOT_PROFILE_RECRUIT)->aware_delay_s &&
              P(BOT_PROFILE_RECRUIT)->aware_hits > 1, "S62 Profile: Aufmerksamkeit Ass schneller als Veteran schneller als Rekrut (mehrere Treffer)");
    free(m);
}
