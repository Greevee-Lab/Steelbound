/* bot_scen731.h - W731 BOT-COMMS: Befehle an verbuendete Bots (COMM1-4, Kanal 4/5), Fuehrungsregel, Ende der Zuordnung,
 * gleicher Tick, Schnappschuss/Wiederherstellung (Ersatzwelt; LOC_BOT_AI §23). W737: Kanal 5 = alle verfuegbaren (S57C angepasst, §29). */

/* Tuner-Rasten fuer Kanal 4 und 5 (LoC-Tabelle) */
#define R_CH4 3
#define R_CH5 4

/* COMM-Taste ord (1..4) einen Tick druecken: der Befehls-Tick des naechsten Schritts sieht die Flanke */
static void c_press(sim_world *w, int h, int ord, int raste)
{
    w->comm_raste[h] = raste;
    w->comm_hold[h] = 1 << (ord - 1);
    sim_step(w);
    w->comm_hold[h] = 0;
    sim_step(w);
}

static int c_ev(const sim_world *w, int kind, int leader, int bot)
{
    int k;
    for (k = 0; k < w->squad.n_ev; k++)
        if (w->squad.ev[k].kind == kind && (leader < 0 || w->squad.ev[k].leader == leader) && (bot < 0 || w->squad.ev[k].bot == bot)) return 1;
    return 0;
}

static int c_led(const sim_world *w, int leader)
{
    int i, n = 0;
    for (i = 0; i < BOT_MAX_VT; i++) if (w->vt[i].present && w->vt[i].ctl == SIM_CTL_BOT && w->bot[i].ord_leader == leader) n++;
    return n;
}

static sim_world *c_world(bot_map *m, uint32_t seed)
{
    sim_world *w = new_world(m, seed, 900);
    w->squad_on = 1;
    return w;
}

/* Sollpunkt BACKUP wie bot_comm.c (ohne Ausweichpunkte, erste Reihe): 60 m hinter, 70 m neben dem Fuehrer */
static double c_form_err(const sim_world *w, int bot, int leader)
{
    const sim_vt *L = &w->vt[leader];
    double h = fabs(L->speed) > 2.0 ? L->yaw : L->yaw, fx = bot_sin(h), fz = bot_cos(h), side = w->bot[bot].ord_wing ? 1.0 : -1.0;
    double px = L->x - fx * BOT_ORD_BEHIND_M + fz * side * BOT_ORD_SIDE_M, pz = L->z - fz * BOT_ORD_BEHIND_M - fx * side * BOT_ORD_SIDE_M;
    return sqrt((w->vt[bot].x - px) * (w->vt[bot].x - px) + (w->vt[bot].z - pz) * (w->vt[bot].z - pz));
}

static void s57_comm(void)
{
    bot_map *m = new_map();
    sim_world *w;
    int t, i;
    bot_mission_init(m, 731);

    /* A. Kanalbelegung wie LoC (FUN_00070840) */
    {
        static const int want[16] = { 1, 2, 3, 4, 5, 4, 3, 2, 1, 2, 3, 4, 5, 4, 3, 2 };
        int ok = 1;
        for (i = 0; i < 16; i++) ok &= bot_comm_channel(i) == want[i];
        CHECK(ok, "S57 Kanal-Tabelle");
    }

    /* B. Kanal 4 + COMM1 BACKUP: nur der naechste Bot; Formation im Stand und hinter dem fahrenden Fuehrer */
    {
        double err_sum = 0.0, dl_min = 1e9, dl_max = 0.0;
        int n = 0, t_eff = -1;
        w = c_world(m, 5701);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 0, 0);
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 300, -100, 0);
        sim_add(w, 2, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), -500, 200, 0);
        sim_add(w, 3, 0, ST_LIGHT, SIM_CTL_BOT, P(1), 600, 500, 0);
        w->humans = 1u << 0;
        for (t = 0; t < 100; t++) sim_step(w);
        c_press(w, 0, BOT_ORD_BACKUP, R_CH4);
        CHECK(w->bot[1].ord_leader == 0 && w->bot[1].ord == BOT_ORD_BACKUP, "S57B naechster Bot fuehrt Befehl (leader %d ord %d)", w->bot[1].ord_leader, w->bot[1].ord);
        CHECK(w->bot[2].ord_leader < 0 && w->bot[3].ord_leader < 0, "S57B Kanal 4 = nur einer (%d %d)", w->bot[2].ord_leader, w->bot[3].ord_leader);
        CHECK(w->squad.n_ev_kind[BOT_EV_COPY] == 1, "S57B Bestaetigung %u", w->squad.n_ev_kind[BOT_EV_COPY]);
        for (t = 0; t < 1200; t++) {
            sim_step(w);
            if (t_eff < 0 && c_form_err(w, 1, 0) < 40.0) t_eff = t;
        }
        CHECK(c_form_err(w, 1, 0) < 30.0, "S57B Formation im Stand: %.0f m vom Sollpunkt", c_form_err(w, 1, 0));
        w->vt[0].ctl = SIM_CTL_LINE; /* Fuehrer faehrt los (wartet nicht) */
        w->vt[0].script_speed = 9.0;
        for (t = 0; t < 1600; t++) {
            sim_step(w);
            if (t >= 400) {
                double dl = vdist(w, 0, 1);
                err_sum += c_form_err(w, 1, 0);
                n++;
                if (dl < dl_min) dl_min = dl;
                if (dl > dl_max) dl_max = dl;
            }
        }
        CHECK(n > 0 && err_sum / n < 45.0, "S57B Formation in Fahrt: mittlerer Abstand zum Sollpunkt %.0f m", n ? err_sum / n : -1.0);
        CHECK(dl_min > 25.0 && dl_max < 220.0, "S57B Abstand zum Fuehrer %.0f..%.0f m", dl_min, dl_max);
        CHECK(w->bot[1].ord_leader == 0, "S57B Zuordnung haelt");
        printf("  S57B BACKUP Kanal 4: Sollpunkt erreicht nach %.1f s, in Fahrt (9 m/s) mittl. Abstand zum Sollpunkt %.0f m, zum Fuehrer %.0f..%.0f m\n",
               t_eff * 0.05, n ? err_sum / n : -1.0, dl_min, dl_max);
        free(w);
    }

    /* C. Kanal 5: alle verfuegbaren (W737; vorher die zwei naechsten, Hoechstzahl 2), die zwei naechsten auf verschiedenen Fluegeln, der
     *    dritte in der zweiten Reihe; Kanal 4 trifft den naechsten eigenen; COMM3 DISPERSE faechert auf */
    {
        double d1, d2, d3;
        w = c_world(m, 5702);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 0, 0);
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 200, 0, 0);
        sim_add(w, 2, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), -250, 0, 0);
        sim_add(w, 3, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 0, 400, 0);
        w->humans = 1u << 0;
        for (t = 0; t < 40; t++) sim_step(w);
        c_press(w, 0, BOT_ORD_DISPERSE, R_CH5);
        CHECK(w->bot[1].ord_leader == 0 && w->bot[2].ord_leader == 0 && w->bot[3].ord_leader == 0, "S57C Kanal 5 = alle verfuegbaren (%d %d %d)",
              w->bot[1].ord_leader, w->bot[2].ord_leader, w->bot[3].ord_leader);
        CHECK(w->bot[1].ord_wing != w->bot[2].ord_wing && w->bot[1].ord_row == 0 && w->bot[2].ord_row == 0 && w->bot[3].ord_row == 1,
              "S57C verschiedene Fluegel, dritter in Reihe 2 (Reihen %d %d %d)", w->bot[1].ord_row, w->bot[2].ord_row, w->bot[3].ord_row);
        c_press(w, 0, BOT_ORD_BACKUP, R_CH4); /* Kanal 4: der naechste eigene, die anderen behalten ihren Befehl */
        CHECK(c_led(w, 0) == 3, "S57C alle drei gefuehrt (%d)", c_led(w, 0));
        CHECK(w->bot[1].ord == BOT_ORD_BACKUP && w->bot[2].ord == BOT_ORD_DISPERSE && w->bot[3].ord == BOT_ORD_DISPERSE,
              "S57C Kanal 4 trifft den naechsten eigenen (%d %d %d)", w->bot[1].ord, w->bot[2].ord, w->bot[3].ord);
        c_press(w, 0, BOT_ORD_DISPERSE, R_CH5);
        for (t = 0; t < 1400; t++) sim_step(w);
        d1 = vdist(w, 0, 1);
        d2 = vdist(w, 0, 2);
        d3 = vdist(w, 0, 3);
        CHECK(d1 > 90.0 && d1 < 320.0 && d2 > 90.0 && d2 < 320.0 && d3 > 90.0 && d3 < 400.0 && vdist(w, 1, 2) > 150.0 && vdist(w, 1, 3) > 60.0 &&
              vdist(w, 2, 3) > 60.0, "S57C DISPERSE: Abstand %.0f / %.0f / %.0f m, untereinander %.0f / %.0f / %.0f m",
              d1, d2, d3, vdist(w, 1, 2), vdist(w, 1, 3), vdist(w, 2, 3));
        printf("  S57C Kanal 5 + DISPERSE: Fuehrer-Abstand %.0f / %.0f / %.0f m, Bots untereinander %.0f / %.0f / %.0f m; alle drei gefuehrt\n", d1, d2, d3,
               vdist(w, 1, 2), vdist(w, 1, 3), vdist(w, 2, 3));
        free(w);
    }

    /* D. Widerspruch: zweiter Mensch nimmt den naechsten freien Bot; keiner frei -> "all units assigned"; gleicher Tick -> Platznummer */
    {
        w = c_world(m, 5703);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 0, 0);
        sim_add(w, 4, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 100, 0, 0);
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 60, 150, 0);  /* naechster fuer beide */
        sim_add(w, 2, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 60, -400, 0);
        w->humans = (1u << 0) | (1u << 4);
        for (t = 0; t < 20; t++) sim_step(w);
        /* gleicher Tick: beide druecken Kanal 4 - Platz 0 zuerst bekommt Bot 1, Platz 4 den naechsten freien (Bot 2) */
        w->comm_raste[0] = w->comm_raste[4] = R_CH4;
        w->comm_hold[0] = w->comm_hold[4] = 1;
        sim_step(w);
        w->comm_hold[0] = w->comm_hold[4] = 0;
        sim_step(w);
        CHECK(w->bot[1].ord_leader == 0 && w->bot[2].ord_leader == 4, "S57D gleicher Tick: Platz 0 zuerst (%d %d)", w->bot[1].ord_leader, w->bot[2].ord_leader);
        /* Mensch 4 spricht wieder an: Bot 1 gehoert Mensch 0 (nicht wegnehmen), Bot 2 ist seiner */
        c_press(w, 4, BOT_ORD_ATTACK, R_CH5);
        CHECK(w->bot[1].ord_leader == 0 && w->bot[1].ord == BOT_ORD_BACKUP, "S57D niemand nimmt Bots weg (%d %d)", w->bot[1].ord_leader, w->bot[1].ord);
        CHECK(w->bot[2].ord_leader == 4 && w->bot[2].ord == BOT_ORD_ATTACK, "S57D eigener Bot bekommt den Befehl");
        /* Mensch 0 hat nur Bot 1, Bot 2 gehoert 4: Kanal 5 von Mensch 0 -> nur Bot 1 */
        c_press(w, 0, BOT_ORD_DISPERSE, R_CH5);
        CHECK(w->bot[1].ord == BOT_ORD_DISPERSE && w->bot[2].ord_leader == 4, "S57D Kanal 5 ohne freien zweiten");
        /* dritter Mensch ohne freien Bot */
        sim_add(w, 5, 0, ST_LIGHT, SIM_CTL_IDLE, P(1), -100, 0, 0);
        w->humans |= 1u << 5;
        c_press(w, 5, BOT_ORD_BACKUP, R_CH4);
        CHECK(c_ev(w, BOT_EV_ALL_ASSIGNED, 5, -1) && w->bot[1].ord_leader == 0 && w->bot[2].ord_leader == 4, "S57D all units assigned");
        /* anderer Kanal (1) ist kein Bot-Kanal: nichts */
        c_press(w, 5, BOT_ORD_BACKUP, 0);
        CHECK(w->squad.n_ev == 0, "S57D Kanal 1 ohne Wirkung (%d Ereignisse)", w->squad.n_ev);
        printf("  S57D Fuehrungsregel: gleicher Tick nach Platz, kein Wegnehmen, all units assigned (%u)\n", w->squad.n_ev_kind[BOT_EV_ALL_ASSIGNED]);
        free(w);
    }

    /* E. Ende der Zuordnung: Fuehrer zerstoert, Ausstieg, Distanz > 800 m laenger als 30 s, Bot zerstoert; danach wieder frei */
    {
        int t_rel = -1, still = 0;
        w = c_world(m, 5704);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 0, 0);
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 150, 0, 0);
        sim_add(w, 2, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), -150, 0, 0);
        w->humans = 1u << 0;
        for (t = 0; t < 20; t++) sim_step(w);
        c_press(w, 0, BOT_ORD_BACKUP, R_CH5);
        CHECK(c_led(w, 0) == 2, "S57E Start 2 gefuehrt");
        w->vt[0].alive = 0; /* Fuehrer zerstoert */
        sim_step(w);
        CHECK(c_led(w, 0) == 0 && c_ev(w, BOT_EV_RELEASED, 0, -1), "S57E Tod des Fuehrers beendet (%d)", c_led(w, 0));
        for (t = 0; t < 20; t++) sim_step(w);
        w->vt[0].alive = 1;
        c_press(w, 0, BOT_ORD_BACKUP, R_CH5);
        w->vt[0].present = 0; /* Ausstieg / verlaesst die Mission */
        sim_step(w);
        CHECK(c_led(w, 0) == 0, "S57E Ausstieg beendet");
        w->vt[0].present = 1;
        c_press(w, 0, BOT_ORD_BACKUP, R_CH4);
        CHECK(w->bot[1].ord_leader == 0 || w->bot[2].ord_leader == 0, "S57E wieder ansprechbar");
        i = w->bot[1].ord_leader == 0 ? 1 : 2;
        for (t = 0; t < 700; t++) { /* Fuehrer bleibt 1000 m vor dem Bot */
            w->vt[0].x = w->vt[i].x + 1000.0;
            w->vt[0].z = w->vt[i].z;
            sim_step(w);
            if (t == 590) still = w->bot[i].ord_leader == 0;
            if (t_rel < 0 && w->bot[i].ord_leader < 0) t_rel = t;
        }
        CHECK(still && t_rel >= 595 && t_rel <= 610 && w->squad.n_ev_kind[BOT_EV_LOST] == 1,
              "S57E Distanz: nach 29,5 s noch gefuehrt (%d), Ende nach %d Ticks", still, t_rel);
        w->vt[0].x = 0; w->vt[0].z = 0;
        w->vt[i].x = 100; w->vt[i].z = 0;
        c_press(w, 0, BOT_ORD_BACKUP, R_CH5);
        CHECK(w->bot[i].ord_leader == 0, "S57E erneut gefuehrt");
        w->vt[i].alive = 0; /* Bot zerstoert */
        sim_step(w);
        CHECK(w->bot[i].ord_leader < 0, "S57E Tod des Bots beendet");
        /* Anfahrt: Bot 1600 m entfernt - die 30-s-Regel gilt erst nach dem Aufschliessen; ohne Aufschliessen endet die Zuordnung nach 90 s */
        {
            int still40 = 0, t_near = -1, t_route = -1;
            w->vt[i].alive = 1;
            w->vt[i].hp = w->vt[i].hp_max;
            w->vt[i].x = 1600; w->vt[i].z = 0;
            w->vt[3 - i].alive = 0; /* der andere Bot ist aus dem Spiel: Kanal 4 trifft den fernen */
            for (t = 0; t < 40; t++) sim_step(w);
            c_press(w, 0, BOT_ORD_BACKUP, R_CH4);
            CHECK(w->bot[i].ord_leader == 0, "S57E Anfahrt: gefuehrt");
            for (t = 0; t < 1400; t++) {
                sim_step(w);
                if (t == 800) still40 = w->bot[i].ord_leader == 0;
                if (t_near < 0 && vdist(w, 0, i) <= BOT_ORD_FAR_M) t_near = t;
            }
            CHECK(still40 && t_near > 0 && w->bot[i].ord_leader == 0, "S57E Anfahrt aus 1600 m: nach 40 s noch gefuehrt (%d), aufgeschlossen nach %.1f s",
                  still40, t_near * 0.05);
            /* Fuehrer bleibt 3 km vor dem Bot, neuer Befehl: der Bot schliesst nie auf - Ende nach 90 s */
            w->vt[0].x = w->vt[i].x + 3000.0;
            w->vt[0].z = w->vt[i].z;
            c_press(w, 0, BOT_ORD_BACKUP, R_CH4);
            for (t = 0; t < 2000 && t_route < 0; t++) {
                w->vt[0].x = w->vt[i].x + 3000.0;
                w->vt[0].z = w->vt[i].z;
                sim_step(w);
                if (w->bot[i].ord_leader < 0) t_route = t;
            }
            CHECK(t_route >= 1790 && t_route <= 1802 && w->squad.n_ev_kind[BOT_EV_LOST] == 2, "S57E Anfahrt ohne Aufschliessen endet nach %.1f s (lost %u)",
                  t_route * 0.05, w->squad.n_ev_kind[BOT_EV_LOST]);
            printf("  S57E Anfahrt aus 1600 m: aufgeschlossen nach %.1f s (30-s-Regel greift erst danach); ohne Aufschliessen Ende nach %.1f s\n",
                   t_near * 0.05, t_route * 0.05);
        }
        printf("  S57E Ende: Tod/Ausstieg sofort, Distanz > 800 m nach %.1f s, Bot zerstoert sofort\n", t_rel * 0.05);
        free(w);
    }

    /* F. ATTACK: Ziel des Fuehrers (Lock) statt des naechsten Gegners; ohne Lock das Ziel auf seiner Armlinie */
    {
        int fired = 0;
        w = c_world(m, 5705);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 0, 0);
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 80, -60, 0);
        sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), 250, 500, BOT_PI); /* naeher am Bot */
        sim_add(w, 7, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), -350, 700, BOT_PI); /* Ziel des Fuehrers */
        sim_loadout(w, 1, SW_CANNON, -1, -1, -1);
        w->vt[6].hp = w->vt[6].hp_max = 1e6; /* lange Gefechte */
        w->vt[7].hp = w->vt[7].hp_max = 1e6;
        w->humans = 1u << 0;
        for (t = 0; t < 200; t++) sim_step(w);
        w->vt[0].lock = 7;
        c_press(w, 0, BOT_ORD_ATTACK, R_CH4);
        CHECK(w->bot[1].ord == BOT_ORD_ATTACK && w->bot[1].ord_tgt == 7, "S57F ATTACK-Ziel = Lock des Fuehrers (%d)", w->bot[1].ord_tgt);
        for (t = 0; t < 1200; t++) {
            sim_step(w);
            if (w->bot[1].target == 7 && bot_cmd_button(&w->vt[1].cmd, BOT_BTN_FIRE_MAIN)) fired++;
        }
        CHECK(w->bot[1].target == 7 && w->bot[1].ctr.ord_tgt_fire > 0 && w->vt[1].hits > 0, "S57F greift das Fuehrerziel an (Ziel %d, Abzug %u, Treffer %d)",
              w->bot[1].target, w->bot[1].ctr.ord_tgt_fire, w->vt[1].hits);
        /* ohne Lock: Armlinie des Fuehrers auf Gegner 6 */
        w->vt[0].lock = -1;
        w->vt[0].arm_rel = bot_wrap(bot_atan2(w->vt[6].x - w->vt[0].x, w->vt[6].z - w->vt[0].z) - w->vt[0].yaw);
        c_press(w, 0, BOT_ORD_ATTACK, R_CH4);
        CHECK(w->bot[1].ord_tgt == 6, "S57F ohne Lock: Ziel auf der Armlinie (%d)", w->bot[1].ord_tgt);
        printf("  S57F ATTACK: Fuehrerziel per Lock (Abzug-Ticks %u, Treffer %d, Wirkung nach %.1f s), Armlinie -> Platz %d\n",
               w->bot[1].ctr.ord_tgt_fire, w->vt[1].hits,
               w->bot[1].ctr.ord_eff_n[2] ? w->bot[1].ctr.ord_eff_sum[2] * 0.05 / w->bot[1].ctr.ord_eff_n[2] : -1.0, w->bot[1].ord_tgt);
        (void)fired;
        free(w);
    }

    /* G. DISENGAGE: zur naechsten eigenen Basis (auch > 800 m ohne Ende), danach zurueck zum Fuehrer; Hilferuf < 50 % LP einmal */
    {
        int t_arr = -1, t_back = -1;
        w = c_world(m, 5706);
        w->mode = BOT_MODE_CONQUEST;
        w->n_bases = 2;
        w->base[0].pos.x = -1300; w->base[0].pos.z = 0; w->base[0].radius = 100; w->base[0].owner = 0;
        w->base[1].pos.x = 1500; w->base[1].pos.z = 900; w->base[1].radius = 100; w->base[1].owner = 1;
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 0, 0);
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 100, 50, 0);
        w->humans = 1u << 0;
        for (t = 0; t < 40; t++) sim_step(w);
        c_press(w, 0, BOT_ORD_BACKUP, R_CH4);
        w->vt[1].hp = 0.4 * w->vt[1].hp_max;
        sim_step(w);
        CHECK(c_ev(w, BOT_EV_HELP, 0, 1), "S57G Hilferuf bei < 50 %% LP");
        for (t = 0; t < 40; t++) sim_step(w);
        CHECK(w->squad.n_ev_kind[BOT_EV_HELP] == 1 && w->bot[1].ord == BOT_ORD_BACKUP, "S57G Hilferuf einmal, kein eigener Rueckzug zur Basis (%u)",
              w->squad.n_ev_kind[BOT_EV_HELP]);
        c_press(w, 0, BOT_ORD_DISENGAGE, R_CH4);
        for (t = 0; t < 4000 && t_back < 0; t++) {
            sim_step(w);
            if (t_arr < 0 && w->bot[1].ord_phase == 1) t_arr = t;
            if (t_arr >= 0 && vdist(w, 0, 1) < 150.0) t_back = t;
        }
        CHECK(t_arr > 0 && c_led(w, 0) == 1, "S57G Basis erreicht nach %.1f s, Zuordnung haelt", t_arr * 0.05);
        CHECK(t_back > t_arr, "S57G zurueck beim Fuehrer nach %.1f s", t_back * 0.05);
        CHECK(w->squad.n_ev_kind[BOT_EV_ARRIVED] == 1, "S57G Meldung Basis erreicht");
        printf("  S57G DISENGAGE: Basis (1,3 km) nach %.1f s, zurueck beim Fuehrer nach %.1f s; Hilferuf einmal\n", t_arr * 0.05, t_back * 0.05);
        free(w);
    }

    /* H. Determinismus: zwei Laeufe mit Befehlen gleich, Schnappschuss (Welt inkl. bot_state und bot_squad) zurueckspielen gleich;
     *    ohne Befehle aendert der Befehls-Tick nichts (Satz-Hash mit squad_on = 0 / 1 gleich) */
    {
        sim_world *a, *b, *snap;
        uint32_t h1, h2, h3, h0, h0b;
        int run;
        a = c_world(m, 5707);
        b = c_world(m, 5707);
        snap = c_world(m, 5707);
        for (run = 0; run < 2; run++) {
            sim_world *x = run ? b : a;
            sim_add(x, 0, 0, ST_MEDIUM, SIM_CTL_LINE, P(1), 0, 0, 0.4);
            x->vt[0].script_speed = 7.0;
            sim_add(x, 4, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), -200, 100, 0);
            sim_add(x, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), 120, -80, 0);
            sim_add(x, 2, 0, ST_LIGHT, SIM_CTL_BOT, P(1), -150, -60, 0);
            sim_add(x, 3, 0, ST_HEAVY, SIM_CTL_BOT, P(1), -300, 200, 0);
            sim_add(x, 6, 1, ST_MEDIUM, SIM_CTL_BOT, P(1), 900, 900, BOT_PI);
            sim_add(x, 7, 1, ST_LIGHT, SIM_CTL_BOT, P(2), 1100, 600, BOT_PI);
            x->humans = (1u << 0) | (1u << 4);
        }
        for (t = 0; t < 1600; t++) {
            int r;
            for (r = 0; r < 2; r++) {
                sim_world *x = r ? b : a;
                x->comm_raste[0] = R_CH5;
                x->comm_raste[4] = R_CH4;
                x->comm_hold[0] = (t == 100) ? 1 : (t == 500) ? 2 : (t == 1000) ? 4 : (t == 1300) ? 8 : 0;
                x->comm_hold[4] = (t == 100 || t == 700) ? 1 : (t == 1100) ? 4 : 0;
                x->vt[0].lock = 6;
                if (r) { if (t == 800) memcpy(snap, x, sizeof(*x)); }
                sim_step(x);
            }
        }
        h1 = a->hash;
        h2 = b->hash;
        memcpy(b, snap, sizeof(*b));
        for (t = 800; t < 1600; t++) {
            b->comm_raste[0] = R_CH5;
            b->comm_raste[4] = R_CH4;
            b->comm_hold[0] = (t == 1000) ? 4 : (t == 1300) ? 8 : 0;
            b->comm_hold[4] = (t == 1100) ? 4 : 0;
            b->vt[0].lock = 6;
            sim_step(b);
        }
        h3 = b->hash;
        CHECK(h1 == h2 && h1 == h3, "S57H Determinismus mit Befehlen: %08X %08X %08X", h1, h2, h3);
        CHECK(a->squad.n_ev_kind[BOT_EV_COPY] >= 5, "S57H Befehle angenommen (%u)", a->squad.n_ev_kind[BOT_EV_COPY]);
        free(a); free(b); free(snap);
        /* ohne Befehle: Befehls-Tick neutral */
        a = new_world(m, 77, 600);
        b = new_world(m, 77, 600);
        battle_setup(a);
        battle_setup(b);
        b->squad_on = 1;
        b->humans = 1u << 5;
        for (t = 0; t < 1200; t++) { sim_step(a); sim_step(b); }
        h0 = a->hash;
        h0b = b->hash;
        CHECK(h0 == h0b, "S57H ohne Befehle neutral: %08X != %08X", h0, h0b);
        printf("  S57H Determinismus: mit Befehlen %08X (2 Laeufe + Rueckspielen ab Tick 800 gleich), ohne Befehle neutral %08X\n", h1, h0);
        free(a); free(b);
    }
    free(m);
}
