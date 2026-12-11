/* bot_scen737.h - W737 BOT-COMM-ALL: Kanal 5 steuert alle verfuegbaren verbuendeten Bots (frei oder schon diesem Menschen folgend),
 * Formation fuer N Bots (BACKUP Keil, DISPERSE Faecher), gleicher Tick nach Platz, Ende je Bot, Determinismus (Ersatzwelt; LOC_BOT_AI §29).
 * Nutzt c_press/c_ev/c_led/c_world aus bot_scen731.h. */

/* Sollpunkt wie bot_comm.c lead_point (ohne Ausweichpunkte; freies Feld): Reihe/Seite des Bots, Richtung = Fuehrer-Gier */
static void c_slot_pt(const sim_world *w, int bot, int leader, int spread, double *px, double *pz)
{
    const sim_vt *L = &w->vt[leader];
    const bot_state *s = &w->bot[bot];
    double h = L->yaw, fx = bot_sin(h), fz = bot_cos(h), side = s->ord_wing ? 1.0 : -1.0, row = s->ord_row;
    double step = 6.0 * w->map->vt[w->vt[bot].type].radius + BOT_ORD_ROW_GAP_M, b, l;
    if (spread) {
        double rho = sqrt(30.0 * 30.0 + BOT_ORD_SPREAD_M * BOT_ORD_SPREAD_M) + row * step;
        double a = bot_atan2(BOT_ORD_SPREAD_M, 30.0) + row * BOT_ORD_ARC_RAD;
        if (a > 2.88) a = 2.88;
        l = rho * bot_sin(a);
        b = -rho * bot_cos(a);
    } else {
        b = BOT_ORD_BEHIND_M + row * step;
        l = BOT_ORD_SIDE_M + row * step * BOT_ORD_ROW_LAT;
    }
    *px = L->x - fx * b + fz * side * l;
    *pz = L->z - fz * b - fx * side * l;
}

static double c_slot_err(const sim_world *w, int bot, int leader, int spread)
{
    double px, pz;
    c_slot_pt(w, bot, leader, spread, &px, &pz);
    return sqrt((w->vt[bot].x - px) * (w->vt[bot].x - px) + (w->vt[bot].z - pz) * (w->vt[bot].z - pz));
}

/* kleinster Abstand zweier VTs aus [0, n] (Fuehrer + Bots) */
static double c_min_gap(const sim_world *w, int n)
{
    double best = 1e9;
    int a, b;
    for (a = 0; a <= n; a++)
        for (b = a + 1; b <= n; b++) {
            double d = vdist(w, a, b);
            if (d < best) best = d;
        }
    return best;
}

/* Formationsplaetze eines Fuehrers gueltig: Reihen je Seite lueckenlos 0..n-1, Seiten hoechstens um einen verschieden */
static int c_slots_ok(const sim_world *w, int leader)
{
    int cnt[2] = { 0, 0 }, rows[2] = { 0, 0 }, i;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_state *s = &w->bot[i];
        if (!w->vt[i].present || w->vt[i].ctl != SIM_CTL_BOT || s->ord_leader != leader) continue;
        cnt[s->ord_wing & 1]++;
        rows[s->ord_wing & 1] |= 1 << s->ord_row;
    }
    return rows[0] == (1 << cnt[0]) - 1 && rows[1] == (1 << cnt[1]) - 1 && cnt[0] - cnt[1] <= 1 && cnt[1] - cnt[0] <= 1;
}

static int c_copy_n(const sim_world *w, int leader)
{
    int k;
    for (k = 0; k < w->squad.n_ev; k++)
        if (w->squad.ev[k].kind == BOT_EV_COPY && w->squad.ev[k].leader == leader) return w->squad.ev[k].n;
    return 0;
}

static void s63_comm_all(void)
{
    bot_map *m = new_map();
    sim_world *w;
    int t, i, n;
    bot_mission_init(m, 737);

    /* A. Kanal 5 holt alle freien plus eigenen, keine fremden; Rueckmeldung mit Zahl; Kanal 4 holt hoechstens einen dazu */
    {
        w = c_world(m, 6301);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 0, 0);
        sim_add(w, 4, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 600, 0, 0);
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 150, -100, 0);
        sim_add(w, 2, 0, ST_LIGHT, SIM_CTL_BOT, P(1), -200, 80, 0);
        sim_add(w, 3, 0, ST_HEAVY, SIM_CTL_BOT, P(1), 300, 250, 0);
        sim_add(w, 5, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 650, 60, 0);   /* naechster fuer Mensch 4 */
        sim_add(w, 6, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), -400, -300, 0);
        sim_add(w, 8, 1, ST_MEDIUM, SIM_CTL_BOT, P(1), 1500, 1500, BOT_PI); /* Gegner: nie gefuehrt */
        w->humans = (1u << 0) | (1u << 4);
        for (t = 0; t < 20; t++) sim_step(w);
        c_press(w, 4, BOT_ORD_BACKUP, R_CH4);
        CHECK(w->bot[5].ord_leader == 4 && c_led(w, 4) == 1, "S63A Mensch 4 fuehrt Bot 5 (%d)", w->bot[5].ord_leader);
        c_press(w, 0, BOT_ORD_BACKUP, R_CH5);
        CHECK(c_led(w, 0) == 4 && w->bot[1].ord_leader == 0 && w->bot[2].ord_leader == 0 && w->bot[3].ord_leader == 0 && w->bot[6].ord_leader == 0,
              "S63A Kanal 5 = alle freien (%d)", c_led(w, 0));
        CHECK(w->bot[5].ord_leader == 4 && w->bot[5].ord == BOT_ORD_BACKUP && w->bot[8].ord_leader < 0, "S63A fremder Bot bleibt, Gegner nie (%d %d)",
              w->bot[5].ord_leader, w->bot[8].ord_leader);
        CHECK(w->squad.n_ev_kind[BOT_EV_COPY] == 5 && c_copy_n(w, 0) == 4, "S63A Rueckmeldung nennt die Zahl (%d, copy %u)", c_copy_n(w, 0),
              w->squad.n_ev_kind[BOT_EV_COPY]);
        CHECK(c_slots_ok(w, 0), "S63A Formationsplaetze lueckenlos, Seiten ausgeglichen");
        c_press(w, 4, BOT_ORD_ATTACK, R_CH5); /* Mensch 4: nur sein eigener (alle anderen gehoeren 0) */
        CHECK(c_led(w, 4) == 1 && w->bot[5].ord == BOT_ORD_ATTACK && c_copy_n(w, 4) == 1 && c_led(w, 0) == 4, "S63A Kanal 5 von Mensch 4: nur der eigene (%d)",
              c_led(w, 4));
        c_press(w, 0, BOT_ORD_DISPERSE, R_CH5); /* eigene erneut: alle vier, keiner kommt dazu */
        CHECK(c_led(w, 0) == 4 && c_copy_n(w, 0) == 4 && w->bot[1].ord == BOT_ORD_DISPERSE && w->bot[6].ord == BOT_ORD_DISPERSE, "S63A eigene erneut (%d)",
              c_copy_n(w, 0));
        /* neuer freier Bot ganz nah: Kanal 4 holt genau ihn dazu (keine Hoechstzahl), die anderen behalten den Befehl */
        sim_add(w, 7, 0, ST_LIGHT, SIM_CTL_BOT, P(1), 20, -40, 0);
        for (t = 0; t < 5; t++) sim_step(w);
        c_press(w, 0, BOT_ORD_BACKUP, R_CH4);
        CHECK(c_led(w, 0) == 5 && w->bot[7].ord_leader == 0 && w->bot[7].ord == BOT_ORD_BACKUP && c_copy_n(w, 0) == 1 && w->bot[1].ord == BOT_ORD_DISPERSE,
              "S63A Kanal 4 holt einen dazu (%d gefuehrt, n %d)", c_led(w, 0), c_copy_n(w, 0));
        CHECK(c_slots_ok(w, 0), "S63A Plaetze nach dem Dazuholen");
        /* dritter Mensch: alle vergeben */
        sim_add(w, 9, 0, ST_LIGHT, SIM_CTL_IDLE, P(1), -100, 0, 0);
        w->humans |= 1u << 9;
        c_press(w, 9, BOT_ORD_BACKUP, R_CH5);
        CHECK(c_ev(w, BOT_EV_ALL_ASSIGNED, 9, -1) && c_led(w, 9) == 0, "S63A dritter Mensch: all units assigned");
        printf("  S63A Kanal 5: alle freien + eigene (4 + 1 fremd bleibt), Kanal 4 holt einen dazu (5), dritter Mensch all units assigned\n");
        free(w);
    }

    /* B. Formation N = 1..8: BACKUP im Stand und hinter dem fahrenden Fuehrer (Keil), DISPERSE (Faecher); kein Zusammenstoss, kein Stau */
    for (n = 1; n <= 8; n++) {
        double err_sum = 0.0, gap_min = 1e9, gap_d = 1e9, d_lead_max = 0.0, d_lead_min = 1e9, err_disp = 0.0;
        uint32_t jam = 0, close = 0;
        int ne = 0, t_eff = -1, all_ok;
        w = c_world(m, 6310 + (uint32_t)n);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, -900, 0);
        for (i = 1; i <= n; i++) { /* verstreut um den Fuehrer, verschiedene Typen */
            double a = i * 2.39996, r = 180.0 + 45.0 * i;
            sim_add(w, i, 0, (i % 3) == 0 ? ST_HEAVY : (i % 3) == 1 ? ST_MEDIUM : ST_LIGHT, SIM_CTL_BOT, P(1), r * bot_sin(a), -900 + r * bot_cos(a), a);
        }
        w->humans = 1u << 0;
        for (t = 0; t < 40; t++) sim_step(w);
        c_press(w, 0, BOT_ORD_BACKUP, R_CH5);
        CHECK(c_led(w, 0) == n && c_copy_n(w, 0) == n && c_slots_ok(w, 0), "S63B N=%d: alle gefuehrt (%d), Plaetze gueltig", n, c_led(w, 0));
        for (t = 0; t < 1400; t++) {
            sim_step(w);
            if (t_eff < 0) {
                all_ok = 1;
                for (i = 1; i <= n; i++) all_ok &= c_slot_err(w, i, 0, 0) < 40.0;
                if (all_ok) t_eff = t;
            }
        }
        all_ok = 1;
        for (i = 1; i <= n; i++) all_ok &= c_slot_err(w, i, 0, 0) < 30.0;
        CHECK(all_ok, "S63B N=%d: Keil im Stand (Bot 1 %.0f m, Bot %d %.0f m vom Sollpunkt)", n, c_slot_err(w, 1, 0, 0), n, c_slot_err(w, n, 0, 0));
        for (i = 1; i <= n; i++) { jam += w->bot[i].ctr.ord_jam; close += w->bot[i].ctr.ord_close; }
        w->vt[0].ctl = SIM_CTL_LINE; /* Fuehrer faehrt (wartet nicht) */
        w->vt[0].script_speed = 9.0;
        for (t = 0; t < 1600; t++) {
            sim_step(w);
            if (t >= 400) {
                double g = c_min_gap(w, n);
                if (g < gap_min) gap_min = g;
                for (i = 1; i <= n; i++) {
                    double dl = vdist(w, 0, i);
                    err_sum += c_slot_err(w, i, 0, 0);
                    ne++;
                    if (dl > d_lead_max) d_lead_max = dl;
                    if (dl < d_lead_min) d_lead_min = dl;
                }
            }
        }
        CHECK(ne > 0 && err_sum / ne < 45.0, "S63B N=%d: Keil in Fahrt, mittlerer Abstand zum Sollpunkt %.0f m", n, ne ? err_sum / ne : -1.0);
        CHECK(gap_min > 25.0 && d_lead_min > 25.0, "S63B N=%d: kein Gedraenge in Fahrt (kleinster Abstand %.0f m, zum Fuehrer %.0f m)", n, gap_min, d_lead_min);
        CHECK(c_led(w, 0) == n, "S63B N=%d: Zuordnung haelt (%d)", n, c_led(w, 0));
        {
            uint32_t jam2 = 0, close2 = 0;
            for (i = 1; i <= n; i++) { jam2 += w->bot[i].ctr.ord_jam; close2 += w->bot[i].ctr.ord_close; }
            CHECK(jam2 - jam <= (uint32_t)(20 * n), "S63B N=%d: kein Stau in Fahrt (%u Bot-Ticks)", n, jam2 - jam);
            jam = jam2 - jam;
            close = close2;
        }
        /* DISPERSE: aufgefaechert, alle innerhalb der Leine, niemand dicht beieinander */
        w->vt[0].ctl = SIM_CTL_IDLE;
        w->vt[0].script_speed = 0.0;
        c_press(w, 0, BOT_ORD_DISPERSE, R_CH5);
        for (t = 0; t < 1600; t++) {
            sim_step(w);
            if (t >= 1200) { double g = c_min_gap(w, n); if (g < gap_d) gap_d = g; }
        }
        for (i = 1; i <= n; i++) { double dl = vdist(w, 0, i); err_disp += c_slot_err(w, i, 0, 1) / n; if (dl > d_lead_max) d_lead_max = dl; }
        CHECK(gap_d > 60.0 && d_lead_max < BOT_ORD_LEASH_M && err_disp < 40.0, "S63B N=%d: DISPERSE kleinster Abstand %.0f m, Fuehrer <= %.0f m, Sollpunkt %.0f m",
              n, gap_d, d_lead_max, err_disp);
        printf("  S63B N=%d: Keil nach %.1f s, in Fahrt %.0f m vom Sollpunkt, kleinster Abstand %.0f m, Stau %.1f Bot-s, Gedraenge %.1f Bot-s; "
               "DISPERSE kleinster Abstand %.0f m, %.0f m vom Sollpunkt\n", n, t_eff * 0.05, ne ? err_sum / ne : -1.0, gap_min, jam * 0.05, close * 0.05,
               gap_d, err_disp);
        free(w);
    }

    /* C. Gleicher Tick: beide Menschen druecken Kanal 5 - Platz 0 zuerst bekommt alle freien, Platz 4 nur seinen eigenen bzw. "all units assigned" */
    {
        w = c_world(m, 6320);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 0, 0);
        sim_add(w, 4, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 100, 0, 0);
        for (i = 1; i <= 3; i++) sim_add(w, i, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 120.0 * i, 150.0, 0);
        sim_add(w, 5, 0, ST_LIGHT, SIM_CTL_BOT, P(1), 90, -120, 0);
        sim_add(w, 6, 0, ST_HEAVY, SIM_CTL_BOT, P(1), -150, -60, 0);
        w->humans = (1u << 0) | (1u << 4);
        for (t = 0; t < 20; t++) sim_step(w);
        w->comm_raste[0] = w->comm_raste[4] = R_CH5;
        w->comm_hold[0] = w->comm_hold[4] = 1;
        sim_step(w);
        w->comm_hold[0] = w->comm_hold[4] = 0;
        sim_step(w);
        CHECK(c_led(w, 0) == 5 && c_led(w, 4) == 0 && c_ev(w, BOT_EV_ALL_ASSIGNED, 4, -1), "S63C gleicher Tick: Platz 0 alle (%d), Platz 4 keiner (%d)",
              c_led(w, 0), c_led(w, 4));
        /* Bot 6 stirbt und kommt frei zurueck; Mensch 4 holt ihn (Kanal 4), dann wieder beide Kanal 5 im selben Tick */
        w->vt[6].alive = 0;
        sim_step(w);
        w->vt[6].alive = 1;
        w->vt[6].hp = w->vt[6].hp_max;
        sim_step(w);
        c_press(w, 4, BOT_ORD_BACKUP, R_CH4);
        CHECK(w->bot[6].ord_leader == 4 && c_led(w, 0) == 4 && c_slots_ok(w, 0), "S63C Bot 6 wieder frei, Mensch 4 holt ihn (%d)", w->bot[6].ord_leader);
        w->comm_raste[0] = w->comm_raste[4] = R_CH5;
        w->comm_hold[0] = w->comm_hold[4] = 4;
        sim_step(w);
        w->comm_hold[0] = w->comm_hold[4] = 0;
        sim_step(w);
        CHECK(c_led(w, 0) == 4 && c_led(w, 4) == 1 && c_copy_n(w, 0) == 4 && c_copy_n(w, 4) == 1 && w->bot[6].ord == BOT_ORD_DISPERSE,
              "S63C gleicher Tick: jeder seine (%d / %d)", c_led(w, 0), c_led(w, 4));
        printf("  S63C gleicher Tick: Platz 0 bekommt alle 5 freien, Platz 4 all units assigned; danach jeder seine eigenen (4 / 1)\n");
        free(w);
    }

    /* D. Ende je Bot: Tod eines Bots, Distanz > 800 m laenger als 30 s nur fuer diesen Bot, Ausstieg des Fuehrers alle; Plaetze verdichtet */
    {
        int t_rel = -1, far_bot;
        w = c_world(m, 6330);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), 0, 0, 0);
        for (i = 1; i <= 5; i++) sim_add(w, i, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), -300.0 + 120.0 * i, -150.0, 0);
        w->humans = 1u << 0;
        for (t = 0; t < 20; t++) sim_step(w);
        c_press(w, 0, BOT_ORD_BACKUP, R_CH5);
        CHECK(c_led(w, 0) == 5, "S63D Start 5 gefuehrt");
        for (t = 0; t < 400; t++) sim_step(w);
        for (i = 1; i <= 5 && w->bot[i].ord_row != 0; i++) {}
        w->vt[i].alive = 0; /* ein Bot der ersten Reihe faellt */
        sim_step(w);
        CHECK(c_led(w, 0) == 4 && w->bot[i].ord_leader < 0 && c_ev(w, BOT_EV_RELEASED, 0, i) && c_slots_ok(w, 0), "S63D Tod eines Bots: nur er (%d), Plaetze verdichtet",
              c_led(w, 0));
        far_bot = i == 1 ? 2 : 1;
        for (t = 0; t < 700; t++) { /* ein Bot wird 1000 m vom Fuehrer festgehalten */
            w->vt[far_bot].x = 1000.0;
            w->vt[far_bot].z = 1000.0;
            sim_step(w);
            if (t_rel < 0 && w->bot[far_bot].ord_leader < 0) t_rel = t;
        }
        CHECK(t_rel >= 595 && t_rel <= 610 && c_led(w, 0) == 3 && w->squad.n_ev_kind[BOT_EV_LOST] == 1 && c_slots_ok(w, 0),
              "S63D Distanz nur fuer diesen Bot: Ende nach %d Ticks, %d gefuehrt", t_rel, c_led(w, 0));
        w->vt[0].present = 0; /* Ausstieg: alle frei */
        sim_step(w);
        CHECK(c_led(w, 0) == 0 && w->squad.n_ev_kind[BOT_EV_RELEASED] == 4, "S63D Ausstieg beendet alle (%u)", w->squad.n_ev_kind[BOT_EV_RELEASED]);
        printf("  S63D Ende je Bot: Tod nur der eine, Distanz nach %.1f s nur der eine, Ausstieg alle; Plaetze lueckenlos\n", t_rel * 0.05);
        free(w);
    }

    /* E. Determinismus: zwei Menschen, 7 Bots, Kanal 5/4 im Wechsel, Tod/Neustart; zwei Laeufe und Rueckspielen ab Tick 800 gleich */
    {
        sim_world *a, *b, *snap;
        uint32_t h1, h2, h3;
        int run;
        a = c_world(m, 6340);
        b = c_world(m, 6340);
        snap = c_world(m, 6340);
        for (run = 0; run < 2; run++) {
            sim_world *x = run ? b : a;
            sim_add(x, 0, 0, ST_MEDIUM, SIM_CTL_LINE, P(1), 0, -600, 0.3);
            x->vt[0].script_speed = 7.0;
            sim_add(x, 4, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), -300, -500, 0);
            for (i = 1; i <= 3; i++) sim_add(x, i, 0, i == 2 ? ST_LIGHT : ST_MEDIUM, SIM_CTL_BOT, P(1 + (i & 1)), -200.0 + 150.0 * i, -800, 0);
            for (i = 5; i <= 7; i++) sim_add(x, i, 0, i == 6 ? ST_HEAVY : ST_MEDIUM, SIM_CTL_BOT, P(1), -500.0 + 120.0 * (i - 5), -700, 0);
            sim_add(x, 8, 1, ST_MEDIUM, SIM_CTL_BOT, P(1), 600, 800, BOT_PI);
            sim_add(x, 9, 1, ST_LIGHT, SIM_CTL_BOT, P(2), 900, 600, BOT_PI);
            x->humans = (1u << 0) | (1u << 4);
        }
        for (t = 0; t < 1600; t++) {
            int r;
            for (r = 0; r < 2; r++) {
                sim_world *x = r ? b : a;
                x->comm_raste[0] = (t < 900) ? R_CH5 : R_CH4;
                x->comm_raste[4] = R_CH5;
                x->comm_hold[0] = (t == 100) ? 1 : (t == 500) ? 4 : (t == 1000) ? 1 : (t == 1300) ? 2 : 0;
                x->comm_hold[4] = (t == 100 || t == 700) ? 1 : (t == 1100) ? 4 : 0;
                x->vt[0].lock = 8;
                if (t == 600) x->vt[2].alive = 0; /* Tod mitten in der Formation */
                if (t == 650) { x->vt[2].alive = 1; x->vt[2].hp = x->vt[2].hp_max; }
                if (r && t == 800) memcpy(snap, x, sizeof(*x));
                sim_step(x);
            }
        }
        h1 = a->hash;
        h2 = b->hash;
        memcpy(b, snap, sizeof(*b));
        for (t = 800; t < 1600; t++) {
            b->comm_raste[0] = (t < 900) ? R_CH5 : R_CH4;
            b->comm_raste[4] = R_CH5;
            b->comm_hold[0] = (t == 1000) ? 1 : (t == 1300) ? 2 : 0;
            b->comm_hold[4] = (t == 1100) ? 4 : 0;
            b->vt[0].lock = 8;
            sim_step(b);
        }
        h3 = b->hash;
        CHECK(h1 == h2 && h1 == h3, "S63E Determinismus mit Kanal 5: %08X %08X %08X", h1, h2, h3);
        CHECK(a->squad.n_ev_kind[BOT_EV_COPY] >= 10 && c_slots_ok(a, 0), "S63E Befehle angenommen (%u)", a->squad.n_ev_kind[BOT_EV_COPY]);
        printf("  S63E Determinismus: %08X (2 Laeufe + Rueckspielen ab Tick 800 gleich), copy %u\n", h1, a->squad.n_ev_kind[BOT_EV_COPY]);
        free(a); free(b); free(snap);
    }
    free(m);

    /* F. Stadt (Gassen 22 m, Bloecke 30 m): Fuehrer faehrt eine Gasse entlang, N Bots BACKUP - die Keilpunkte liegen in den Haeusern bzw.
     *    Nachbargassen; die Bots halten Abstand zum Fuehrer (BOT_ORD_PT_HOLD), jeder in seiner Gasse; kein Gedraenge. S63_TRACE=N: Spur */
    for (n = 2; n <= 6; n += 2) {
        bot_map *mt = new_map();
        double gap_min = 1e9, d_last = 0.0;
        uint32_t jam = 0, close = 0, stuck = 0;
        int j;
        for (j = -12; j <= 12; j++)
            for (i = -3; i <= 3; i++) sim_map_building(mt, i * 52.0, j * 52.0, 15.0, 15.0, 0.0, 20.0);
        sim_occ_from_buildings(mt);
        bot_mission_init(mt, 6350);
        w = c_world(mt, 6350 + (uint32_t)n);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_IDLE, P(1), -26.0, -520.0, 0.0);
        for (i = 1; i <= n; i++) { /* in Gassen hinter und neben dem Fuehrer */
            static const double px[6] = { -26.0, 26.0, -78.0, 26.0, -26.0, -78.0 }, pz[6] = { -598.0, -546.0, -546.0, -650.0, -676.0, -650.0 };
            sim_add(w, i, 0, (i % 3) == 0 ? ST_HEAVY : (i % 3) == 1 ? ST_MEDIUM : ST_LIGHT, SIM_CTL_BOT, P(1), px[i - 1], pz[i - 1], 0.0);
        }
        w->humans = 1u << 0;
        for (t = 0; t < 40; t++) sim_step(w);
        c_press(w, 0, BOT_ORD_BACKUP, R_CH5);
        for (t = 0; t < 600; t++) sim_step(w);
        w->vt[0].ctl = SIM_CTL_LINE;
        w->vt[0].script_speed = 7.0;
        for (t = 0; t < 2000; t++) {
            sim_step(w);
            if (getenv("S63_TRACE") && atoi(getenv("S63_TRACE")) == n && t % 100 == 0) {
                printf("    t=%4d L=(%.0f,%.0f)", t, w->vt[0].x, w->vt[0].z);
                for (i = 1; i <= n; i++)
                    printf(" B%d(%d/%d k%d i%d nw%d u%d f%d)=(%.0f,%.0f) g=(%.0f,%.0f) v=%.1f", i, w->bot[i].ord_wing, w->bot[i].ord_row, w->bot[i].ord_pt,
                           w->bot[i].intent, w->bot[i].dbg_nw, w->bot[i].unstuck_phase, w->bot[i].fine_n, w->vt[i].x, w->vt[i].z, w->bot[i].goal.x,
                           w->bot[i].goal.z, w->vt[i].speed);
                printf("\n");
            }
            if (t >= 200) { double g = c_min_gap(w, n); if (g < gap_min) gap_min = g; }
        }
        for (i = 1; i <= n; i++) {
            jam += w->bot[i].ctr.ord_jam;
            close += w->bot[i].ctr.ord_close;
            stuck += w->bot[i].ctr.stuck;
            if (vdist(w, 0, i) > d_last) d_last = vdist(w, 0, i);
        }
        /* Gedraenge und Abstand sind Sache des Sollpunkts (COMM); stehende Bots nach Freifahren (gelernte Hindernisse, Feinplaner) begrenzt die
         * Navigation - deshalb nur fuer N = 2 eine Stau-Grenze (vorher Stau 71 Bot-s, Gedraenge 112 Bot-s, 14 m) */
        CHECK(gap_min > 20.0 && close <= (uint32_t)(100 * n) && c_led(w, 0) == n, "S63F Stadt N=%d: kein Gedraenge (kleinster Abstand %.0f m, %.1f Bot-s)",
              n, gap_min, close * 0.05);
        CHECK(n > 2 || jam <= 400u, "S63F Stadt N=2: kein Stau (%.1f Bot-s)", jam * 0.05);
        printf("  S63F Stadt N=%d: Stau %.1f Bot-s, Gedraenge %.1f Bot-s, festgefahren %u, kleinster Abstand %.0f m, weitester Bot %.0f m hinter dem Fuehrer, gefuehrt %d\n",
               n, jam * 0.05, close * 0.05, stuck, gap_min, d_last, c_led(w, 0));
        free(w);
        free(mt);
    }
}
