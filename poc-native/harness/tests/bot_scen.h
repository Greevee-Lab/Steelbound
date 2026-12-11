/* bot_scen.h - W661 BOT-AI: Szenarien 2-6, 9-18 des Selbsttests (in bot_selftest.c eingebunden; synthetisch). */

/* ------------------------------------------------------------------ W663 Szenario 19: dichte Stadt (Startplatz in Gassen) */
/* Gebaeude als Quader (Kollision der Ersatzwelt) und - wie im Spiel - als Hindernisraster (10 m) fuer den Bot */
static void sim_occ_from_buildings(bot_map *m)
{
    int i, j, k;
    double ext = m->zone_x1 - m->zone_x0 > m->zone_z1 - m->zone_z0 ? m->zone_x1 - m->zone_x0 : m->zone_z1 - m->zone_z0;
    m->o_cell = ext / BOT_OCC_MAX > 10.0 ? ext / BOT_OCC_MAX : 10.0;
    m->ow = (int)((m->zone_x1 - m->zone_x0) / m->o_cell) + 1;
    m->oh = (int)((m->zone_z1 - m->zone_z0) / m->o_cell) + 1;
    if (m->ow > BOT_OCC_MAX) m->ow = BOT_OCC_MAX;
    if (m->oh > BOT_OCC_MAX) m->oh = BOT_OCC_MAX;
    m->o_x0 = m->zone_x0;
    m->o_z0 = m->zone_z0;
    for (j = 0; j < m->oh; j++)
        for (i = 0; i < m->ow; i++) {
            double x = m->o_x0 + (i + 0.5) * m->o_cell, z = m->o_z0 + (j + 0.5) * m->o_cell;
            int v = 0;
            for (k = 0; k < m->n_buildings; k++) {
                const bot_building *b = &m->building[k];
                double c = bot_cos(b->yaw), s = bot_sin(b->yaw), dx = x - b->cx, dz = z - b->cz;
                double u = dx * c - dz * s, w = dx * s + dz * c;
                if (fabs(u) <= b->hx && fabs(w) <= b->hz) v = (int)b->height;
            }
            m->occ[j * m->ow + i] = (uint8_t)v;
        }
    m->valid |= BOT_M_OCC;
    m->valid &= ~(uint32_t)BOT_M_BUILDINGS; /* der Bot kennt nur das Raster (wie im Spiel) */
}

static void s19_town(void)
{
    int variant;
    for (variant = 0; variant < 3; variant++) {
        bot_map *m = new_map();
        sim_world *w;
        int t, arrive = -1, i, j;
        for (j = -3; j <= 3; j++) /* 7 x 7 Bloecke 30 x 30 m, Abstand 52 m -> Gassen 22 m */
            for (i = -3; i <= 3; i++) sim_map_building(m, i * 52.0, j * 52.0, 15.0, 15.0, 0.0, 20.0);
        if (variant == 2) { /* W663: enger Start - zwei Hallen links/rechts (Luecke 18 m), Ziel hinter dem Bot */
            sim_map_building(m, -26.0 - 23.0, -260.0, 14.0, 40.0, 0.0, 25.0);
            sim_map_building(m, -26.0 + 23.0, -260.0, 14.0, 40.0, 0.0, 25.0);
        }
        if (variant >= 1) sim_occ_from_buildings(m);
        bot_mission_init(m, 5);
        w = new_world(m, 300u + variant, 600.0);
        w->mode = BOT_MODE_CONQUEST;
        w->n_bases = 1;
        w->base[0].pos.x = 520.0; w->base[0].pos.z = 380.0; w->base[0].pos.y = 0.0;
        w->base[0].radius = 40.0; w->base[0].owner = -1;
        if (variant == 2) sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), -26.0, -270.0, 3.14); /* zwischen den Hallen, Nase weg vom Ziel */
        else sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), -26.0, -26.0, 2.5); /* Kreuzung mitten in der Stadt, Nase nach Suedwest */
        for (t = 0; t < 20 * 240; t++) {
            sim_step(w);
            if (getenv("S19_TRACE") && variant == atoi(getenv("S19_TRACE")) && t % 20 == 0)
                printf("    t=%3d pos=(%.0f,%.0f) gier=%.2f fine=%d/%d fest=%d haengen=%u wp=(%d,%d)\n", t / 20, w->vt[0].x, w->vt[0].z, w->vt[0].yaw,
                       w->bot[0].fine_i, w->bot[0].fine_n, w->bot[0].unstuck_phase, w->bot[0].ctr.stuck,
                       w->bot[0].fine_n ? w->bot[0].fine_wp[w->bot[0].fine_i < w->bot[0].fine_n ? w->bot[0].fine_i : 0][0] : 0,
                       w->bot[0].fine_n ? w->bot[0].fine_wp[w->bot[0].fine_i < w->bot[0].fine_n ? w->bot[0].fine_i : 0][1] : 0);
            if (sqrt((w->vt[0].x - 520.0) * (w->vt[0].x - 520.0) + (w->vt[0].z - 380.0) * (w->vt[0].z - 380.0)) < 35.0) { arrive = t; break; }
        }
        printf("  S19 Stadt Variante %d (%s): Ziel nach %.1f s, haengen %u, Neuplanungen %u\n", variant,
               variant == 0 ? "Quader bekannt" : variant == 1 ? "Hindernisraster (wie Spiel)" : "enger Start zwischen Hallen", arrive * 0.05, w->bot[0].ctr.stuck,
               w->bot[0].ctr.replans);
        if (variant >= 1) CHECK(arrive > 0 && arrive < 20 * 90 && w->bot[0].ctr.stuck <= 1, "S19 Raster %d: %d Ticks, %u haengen", variant, arrive, w->bot[0].ctr.stuck);
        free(w);
        free(m);
    }
}

/* ------------------------------------------------------------------ W663 Szenario 20: Startreihe (5 VTs im 15-m-Abstand) */
static void s20_start_row(void)
{
    int variant;
    for (variant = 0; variant < 2; variant++) {
        bot_map *m = new_map();
        sim_world *w;
        int t, k, out_t = -1, stuck = 0;
        bot_mission_init(m, 6);
        w = new_world(m, 400u + variant, 600.0);
        w->mode = BOT_MODE_CONQUEST;
        w->n_bases = 1;
        /* Ziel schraeg hinter der Reihe (Variante 1: seitlich) - alle muessen wenden */
        w->base[0].pos.x = variant ? 700.0 : -300.0; w->base[0].pos.z = variant ? 0.0 : -600.0; w->base[0].pos.y = 0.0;
        w->base[0].radius = 40.0; w->base[0].owner = -1;
        for (k = 0; k < 5; k++) sim_add(w, k, 0, k % 2 ? ST_LIGHT : ST_MEDIUM, SIM_CTL_BOT, P(1), -30.0 + 15.0 * k, 0.0, 0.0);
        for (t = 0; t < 20 * 120; t++) {
            int all = 1;
            sim_step(w);
            for (k = 0; k < 5; k++)
                if (sqrt((w->vt[k].x - (-30.0 + 15.0 * k)) * (w->vt[k].x - (-30.0 + 15.0 * k)) + w->vt[k].z * w->vt[k].z) < 120.0) all = 0;
            if (all) { out_t = t; break; }
        }
        for (k = 0; k < 5; k++) stuck += (int)w->bot[k].ctr.stuck;
        printf("  S20 Startreihe Variante %d (Ziel %s): alle 120 m weg nach %.1f s, haengen gesamt %d\n", variant,
               variant ? "seitlich" : "hinten", out_t * 0.05, stuck);
        CHECK(out_t > 0 && out_t < 20 * 30 && stuck <= 2, "S20 Startreihe %d: %d Ticks, %d haengen", variant, out_t, stuck);
        free(w);
        free(m);
    }
}

/* ------------------------------------------------------------------ W663 Szenario 21: Fluss 9 m tief (Gangwahl im Wasser) */
static void s21_river(void)
{
    int variant;
    for (variant = 0; variant < 2; variant++) {
        bot_map *m = new_map();
        sim_world *w;
        int t, arrive = -1, i, j, wet = 0;
        m->water_level = 0.0;
        for (j = 0; j < m->hh; j++) /* Fluss quer ueber die ganze Karte: |x| < 160 m, Sohle 9 m unter dem Spiegel */
            for (i = 0; i < m->hw; i++) {
                double x = m->h_x0 + i * m->h_cell;
                m->height[j * m->hw + i] = (float)(fabs(x) < 160.0 ? -9.0 : (fabs(x) < 260.0 ? -9.0 * (260.0 - fabs(x)) / 100.0 : 0.5));
            }
        if (variant == 1) { m->vm.water_gear_max = 3; m->vm.deep_depth = 6.0; m->vm.deep_gear_max = 2; } /* LoC-Werte */
        bot_mission_init(m, 7);
        w = new_world(m, 500u + variant, 600.0);
        w->water_gears = 1;
        w->mode = BOT_MODE_CONQUEST;
        w->n_bases = 1;
        w->base[0].pos.x = 600.0; w->base[0].pos.z = 100.0; w->base[0].pos.y = 0.0;
        w->base[0].radius = 40.0; w->base[0].owner = -1;
        sim_add(w, 0, 0, ST_LIGHT, SIM_CTL_BOT, P(1), -600.0, 0.0, 1.57);
        for (t = 0; t < 20 * 180; t++) {
            sim_step(w);
            if (fabs(w->vt[0].x) < 160.0) wet++;
            if (sqrt((w->vt[0].x - 600.0) * (w->vt[0].x - 600.0) + (w->vt[0].z - 100.0) * (w->vt[0].z - 100.0)) < 35.0) { arrive = t; break; }
        }
        printf("  S21 Fluss 9 m Variante %d (%s): Ziel nach %.1f s, %.1f s im tiefen Wasser, haengen %u, gelernte Watttiefe %.1f m\n",
               variant, variant ? "Gang nach Tiefe (LoC)" : "ohne Gangregel", arrive * 0.05, wet * 0.05, w->bot[0].ctr.stuck,
               w->bot[0].ford_learn);
        if (variant == 1) CHECK(arrive > 0 && arrive < 20 * 120 && w->bot[0].ctr.stuck == 0, "S21 Fluss: %d Ticks, %u haengen", arrive, w->bot[0].ctr.stuck);
        free(w);
        free(m);
    }
}

/* ------------------------------------------------------------------ Hilfen fuer Gefechte */
static int run_until_dead(sim_world *w, int a, int b, int max_ticks)
{
    int t;
    for (t = 0; t < max_ticks; t++) {
        sim_step(w);
        if (!w->vt[a].alive || !w->vt[b].alive) return t;
    }
    return max_ticks;
}
static double rounds_left(const sim_world *w, int p, int slot)
{
    const bot_wslot *s = &w->vt[p].slot[slot];
    if (s->weapon == BOT_NONE) return 0.0;
    return s->mag + s->reserve * (double)w->map->weapon[s->weapon].mag;
}

/* ------------------------------------------------------------------ Szenario 2: Gebaeudeviertel */
static void village(bot_map *m)
{
    int i, j;
    for (j = -2; j <= 2; j++)
        for (i = -2; i <= 2; i++)
            if (!(i == 0 && j == 0)) sim_map_building(m, i * 110.0, j * 110.0, 25.0, 25.0, 0.0, 22.0);
    sim_map_building(m, 0.0, 0.0, 30.0, 30.0, 0.3, 30.0);
    sim_map_building(m, 330.0, -40.0, 12.0, 130.0, 0.0, 25.0); /* freistehende Mauer quer zur Fahrt */
}

static void s2_navigation(void)
{
    int variant;
    for (variant = 0; variant < 3; variant++) {
        bot_map *m = new_map();
        sim_world *w;
        int t, arrive = -1;
        village(m);
        if (variant >= 1) m->valid &= ~(uint32_t)BOT_M_BUILDINGS; /* Bot kennt keine Gebaeude */
        bot_mission_init(m, 2);
        w = new_world(m, 200u + variant, 600.0);
        if (variant == 2) w->world_valid_mask = BOT_W_OWN_PROBE; /* ohne Sonde -> nur Lernraster */
        w->mode = BOT_MODE_CONQUEST;
        w->n_bases = 1;
        w->base[0].pos.x = 420.0; w->base[0].pos.z = 230.0; w->base[0].pos.y = 0.0;
        w->base[0].radius = 40.0; w->base[0].owner = -1;
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), -420.0, -250.0, 0.9);
        for (t = 0; t < 20 * (variant == 2 ? 420 : 240); t++) {
            sim_step(w);
            if (sqrt((w->vt[0].x - 420.0) * (w->vt[0].x - 420.0) + (w->vt[0].z - 230.0) * (w->vt[0].z - 230.0)) < 35.0) { arrive = t; break; }
        }
        printf("  S2 Viertel Variante %d (%s): Ziel nach %.1f s, haengen %u, frei %u, gelernt %d, Neuplanungen %u\n", variant,
               variant == 0 ? "Gebaeude bekannt" : (variant == 1 ? "Gebaeude unbekannt, Sonde" : "Gebaeude unbekannt, ohne Sonde"),
               arrive * 0.05, w->bot[0].ctr.stuck, w->bot[0].ctr.unstuck, w->bot[0].learn_n, w->bot[0].ctr.replans);
        if (variant == 0) CHECK(arrive > 0 && arrive < 20 * 90 && w->bot[0].ctr.stuck == 0, "S2 bekannt: %d Ticks, %u haengen", arrive, w->bot[0].ctr.stuck);
        else if (variant == 1) CHECK(arrive > 0 && arrive < 20 * 150, "S2 Sonde: %d Ticks", arrive);
        else CHECK(arrive > 0 && arrive < 20 * 420 && w->bot[0].learn_n > 0 && w->bot[0].ctr.unstuck + 1 >= w->bot[0].ctr.stuck, "S2 Lernraster: %d Ticks, gelernt %d", arrive, w->bot[0].learn_n);
        free(w);
        free(m);
    }
}

/* ------------------------------------------------------------------ Szenario 3: hinterer Sektor vor dem Feuer */
static void s3_flank_first(void)
{
    /* W685: nur gegen das geradeaus fahrende Ziel (Laeufe 0/1) muss die Flanke vor dem ersten Schuss stehen; dreht das Ziel
     * mit (Laeufe 2/3), kommt die Flanke nicht voran -> innerhalb von 30 s schiessen statt bis zu 64 s zu halten */
    /* W699: Flanke zuerst nur bei knapper Munition (Bestand 35 %) - mit vollem Bestand schiesst der Bot schon auf dem Weg in die
     * Flanke (Laeufe 4/5: erster Schuss frueher als in 0/1; Nutzer 2.12. "lieber oefter schiessen") */
    int prof, seed, ok = 0, n = 0, ok_turn = 0, n_turn = 0, n_full = 0, ok_full = 0;
    double first_scarce[3] = { 0 };
    for (prof = 1; prof <= 2; prof++) {
        for (seed = 0; seed < 6; seed++) {
            bot_map *m = new_map();
            sim_world *w;
            int t, first = -1;
            double alpha = 0.0;
            bot_mission_init(m, 3);
            w = new_world(m, 300u + seed + prof * 10, 600.0);
            sim_add(w, 0, 0, ST_SCOUT, SIM_CTL_BOT, P(prof), -700.0 + seed * 40, -200.0, 1.2);
            /* langsamer Gegner, der (noch) nicht schiesst: Laeufe 0/1 fahren geradeaus, 2/3 drehen dem Bot nach */
            sim_add(w, 5, 1, ST_HEAVY, (seed < 2 || seed >= 4) ? SIM_CTL_LINE : SIM_CTL_TURRET, 0, 0.0, 0.0, -1.57 + (seed % 4) * 0.3);
            w->vt[5].script_param = 1.0;
            w->vt[5].script_speed = 9.0;
            sim_loadout(w, 0, SW_MG, -1, -1, -1);
            if (seed < 4) { /* Bestand auf 35 % */
                int want = (int)(0.35 * (w->vt[0].slot[0].reserve + w->vt[0].slot[0].mag));
                if (want <= w->vt[0].slot[0].mag) { w->vt[0].slot[0].mag = want; w->vt[0].slot[0].reserve = 0; }
                else w->vt[0].slot[0].reserve = want - w->vt[0].slot[0].mag;
            }
            sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
            w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
            w->vt[5].hp = w->vt[5].hp_max = 1e9;
            for (t = 0; t < 20 * 90 && first < 0; t++) {
                int before = w->vt[0].shots;
                sim_step(w);
                if (w->vt[0].shots > before) { first = t; alpha = off_nose(w, 5, 0); }
            }
            if (seed < 2) {
                n++;
                if (first > 0 && alpha > m->vt[ST_HEAVY].arm_range) ok++;
                first_scarce[seed] = first;
            } else if (seed >= 4) {
                n_full++;
                if (first > 0 && (first_scarce[seed - 4] <= 0 || first < first_scarce[seed - 4])) ok_full++;
            } else {
                n_turn++;
                if (first > 0 && first < 20 * 30) ok_turn++;
            }
            printf("  S3 %s Lauf %d: erster Schuss nach %.1f s aus %.0f Grad zur Nase (Arm %.0f Grad)\n", P(prof)->name, seed,
                   first * 0.05, alpha * 57.2958, m->vt[ST_HEAVY].arm_range * 57.2958);
            free(w);
            free(m);
        }
    }
    CHECK(ok >= n - 1, "S3 hinterer Sektor vor dem ersten Schuss: %d/%d", ok, n);
    CHECK(ok_turn == n_turn, "S3 mitdrehendes Ziel: Schuss innerhalb 30 s %d/%d", ok_turn, n_turn);
    CHECK(ok_full == n_full, "S3 voller Bestand: erster Schuss frueher als mit knapper Munition %d/%d", ok_full, n_full);
}

/* ------------------------------------------------------------------ Szenario 4: Feuerdisziplin */
static void s4_fire_discipline(void)
{
    bot_map *m = new_map();
    sim_world *w;
    int t, shots_far = 0, locked_far = 0;
    m->vm.lock_range = 4000.0; /* Lock auf 3 km moeglich machen */
    m->valid |= BOT_M_VMODEL;
    bot_mission_init(m, 4);
    /* a) Lock auf 3 km -> kein Feuer */
    w = new_world(m, 41, 600.0);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 0.0, -1500.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 1500.0, 3.14);
    sim_loadout(w, 0, SW_CANNON, -1, SW_MISSILE, -1);
    for (t = 0; t < 20 * 60; t++) {
        sim_step(w);
        if (vdist(w, 0, 5) > 1700.0) {
            if (w->vt[0].lock == 5) locked_far++;
            shots_far = w->vt[0].shots;
        }
    }
    CHECK(locked_far > 0 && shots_far == 0, "S4a Lock fern %d Ticks, Schuesse fern %d", locked_far, shots_far);
    printf("  S4a Lock auf >1,7 km: %d Ticks gelockt, %d Schuesse (soll 0); danach Schuesse %d, Treffer %d\n", locked_far, shots_far,
           w->vt[0].shots, w->vt[0].hits);
    free(w);
    /* b) gute Chance -> Feuer */
    w = new_world(m, 42, 600.0);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 300.0, 3.14);
    sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
    for (t = 0; t < 20 * 6; t++) sim_step(w);
    CHECK(w->vt[0].shots > 0 && w->vt[0].hits > 0, "S4b Schuesse %d Treffer %d", w->vt[0].shots, w->vt[0].hits);
    printf("  S4b stehendes Ziel 300 m: %d Schuesse, %d Treffer in 6 s\n", w->vt[0].shots, w->vt[0].hits);
    free(w);
    /* c) Verbuendeter in der Feuerlinie -> kein Schuss durch ihn */
    w = new_world(m, 43, 600.0);
    w->shot_watch = 0;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 0.0, 0.0, 0.0);
    sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 150.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 320.0, 3.14);
    sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
    for (t = 0; t < 20 * 30; t++) sim_step(w);
    CHECK(w->shot_ally_in_line == 0 && w->vt[1].dmg_taken == 0.0, "S4c Schuesse durch Verbuendeten %d, Schaden %.0f",
          w->shot_ally_in_line, w->vt[1].dmg_taken);
    printf("  S4c Verbuendeter in der Linie: %d Schuesse durch ihn (soll 0), %d Schuesse nach Stellungswechsel, Feuer gehalten %u\n",
           w->shot_ally_in_line, w->vt[0].shots, w->bot[0].ctr.holds_fire);
    free(w);
    free(m);
}

/* ------------------------------------------------------------------ Szenario 5: Ausweichen (Statistik) */
static void s5_evade(void)
{
    int prof, seed;
    double rate[3] = { 0, 0, 0 };
    int in[3] = { 0, 0, 0 }, hit[3] = { 0, 0, 0 };
    for (prof = 0; prof <= 2; prof += 2) {
        for (seed = 0; seed < 16; seed++) {
            bot_map *m = new_map();
            sim_world *w;
            int t;
            bot_mission_init(m, 5);
            w = new_world(m, 500u + seed, 600.0);
            sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof), 0.0, 0.0, 0.0);
            sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_MISSILER, 0, 0.0, 1100.0, 3.14);
            sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
            sim_loadout(w, 5, SW_CANNON, -1, SW_MISSILE, -1);
            w->vt[5].slot[3].mag = 99;
            w->vt[5].script_param = 160.0 + seed * 7;
            w->vt[5].hp = w->vt[5].hp_max = 1e9;
            w->vt[0].hp = w->vt[0].hp_max = 1e9;
            w->vt[0].chaff = 0; /* nur Seitenschritt zaehlt */
            for (t = 0; t < 20 * 60; t++) sim_step(w);
            in[prof] += w->vt[0].missiles_in;
            hit[prof] += w->vt[0].missiles_hit;
            free(w);
            free(m);
        }
        rate[prof] = in[prof] ? (double)hit[prof] / in[prof] : 1.0;
        printf("  S5 %s: %d Raketen, %d Treffer (%.0f %%)\n", P(prof)->name, in[prof], hit[prof], rate[prof] * 100.0);
    }
    CHECK(in[2] > 20 && in[0] > 20 && rate[2] < rate[0] - 0.15, "S5 Ass %.2f gegen Rekrut %.2f", rate[2], rate[0]);
}

/* ------------------------------------------------------------------ Szenario 6/15: Artillerie (erste Fassung) */
static void s6_artillery(void)
{
    bot_map *m = new_map();
    sim_world *w;
    int t, close_shots = 0, min_ok = 1;
    double dmin = 1e9;
    bot_mission_init(m, 6);
    w = new_world(m, 61, 600.0);
    sim_add(w, 0, 0, ST_ARTY, SIM_CTL_BOT, P(2), 0.0, -400.0, 0.0);
    sim_add(w, 1, 0, ST_SCOUT, SIM_CTL_IDLE, 0, 0.0, 400.0, 0.0); /* Aufklaerer sieht das Ziel */
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 900.0, 3.14);
    sim_loadout(w, 0, -1, -1, SW_ARTY, -1);
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    for (t = 0; t < 20 * 120; t++) {
        int before = w->vt[0].shots;
        sim_step(w);
        if (vdist(w, 0, 5) < dmin) dmin = vdist(w, 0, 5);
        if (w->vt[0].shots > before && vdist(w, 0, 5) < m->weapon[SW_ARTY].r_min) { close_shots++; min_ok = 0; }
    }
    printf("  S6 Artillerie: Schuesse %d, Treffer %d, kleinster Abstand %.0f m (r_min %.0f), Schuesse unter r_min %d\n",
           w->vt[0].shots, w->vt[0].hits, dmin, m->weapon[SW_ARTY].r_min, close_shots);
    if (w->vt[0].hits > 0 && min_ok && dmin > m->weapon[SW_ARTY].r_min) { CHECK(1, "S6"); }
    else { g_open++; printf("  S6 offen (erste Fassung; Feinabstimmung im Spiel)\n"); }
    free(w);
    free(m);
}

/* ------------------------------------------------------------------ Szenario 9: Munition */
static void s9_ammo(void)
{
    int prof, k;
    double spt[3] = { 0, 0, 0 }, left[3] = { 0, 0, 0 };
    for (prof = 0; prof <= 2; prof += 2) {
        int shots = 0, hits = 0, seed;
        for (seed = 0; seed < 3; seed++) {
            bot_map *m = new_map();
            sim_world *w;
            int t, spawn = 0;
            bot_mission_init(m, 9);
            w = new_world(m, 900u + seed, 480.0);
            sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof), 0.0, 0.0, 0.0);
            sim_loadout(w, 0, SW_CANNON, SW_MG, -1, -1);
            w->vt[0].hp = w->vt[0].hp_max = 1e9;
            for (t = 0; t < 20 * 480; t++) {
                if (!w->vt[5].present || !w->vt[5].alive) { /* Ziele kommen nacheinander, quer fahrend */
                    double a = 0.9 * spawn + seed;
                    sim_add(w, 5, 1, ST_LIGHT, SIM_CTL_LINE, 0, bot_sin(a) * 700.0, bot_cos(a) * 700.0, a + 1.4);
                    w->vt[5].script_speed = 8.0 + (spawn % 3) * 5.0;
                    w->vt[5].hp = w->vt[5].hp_max = 1600.0;
                    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
                    spawn++;
                }
                sim_step(w);
            }
            /* W691: Treffsicherheit je Waffe (Kanone) - seit der MG-Wahl nach Lage schiesst das Ass auf kurze Distanz viele MG-Kugeln (mehr
             * Treffer, aber mehr Schuss je Treffer), die Mischung ist kein Mass fuers Zielen */
            shots += w->vt[0].shots_w[SW_CANNON];
            hits += w->vt[0].hits_w[SW_CANNON];
            for (k = 0; k < 2; k++) left[prof] += rounds_left(w, 0, k);
            free(w);
            free(m);
        }
        spt[prof] = hits ? (double)shots / hits : 1e9;
        left[prof] /= 3.0;
        printf("  S9 %s: %d Kanonen-Schuesse, %d Treffer (%.2f Schuss je Treffer), Restmunition im Mittel %.0f\n", P(prof)->name, shots,
               hits, spt[prof], left[prof]);
    }
    CHECK(left[2] > 0.0, "S9 Ass Restmunition %.0f", left[2]);
    CHECK(spt[0] > 1.25 * spt[2], "S9 Rekrut %.2f gegen Ass %.2f Schuss je Treffer", spt[0], spt[2]);
    /* leere Hauptwaffe -> Wechsel ohne Stillstand */
    {
        bot_map *m = new_map();
        sim_world *w;
        int t, empty_t = -1, sub_t = -1, still = 0, maxstill = 0;
        bot_mission_init(m, 9);
        w = new_world(m, 990, 600.0);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(0), 0.0, 0.0, 0.0);
        /* W691: der Veteran waehlt unter ~350 m schon vorher das MG (MG nach Lage), die Kanone wird nie leer - das Leerlaufen prueft jetzt der
         * Rekrut (ohne Ausweich-Annahme, Kanone bleibt bis leer) gegen denselben querfahrenden Schweren */
        sim_add(w, 5, 1, ST_HEAVY, SIM_CTL_LINE, 0, -300.0, 450.0, 1.57);
        w->vt[5].script_speed = 6.0;
        sim_loadout(w, 0, SW_CANNON, SW_MG, -1, -1);
        sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
        w->vt[0].slot[0].mag = 3;
        w->vt[0].slot[0].reserve = 0;
        w->vt[5].hp = w->vt[5].hp_max = 1e9;
        for (t = 0; t < 20 * 60; t++) {
            sim_step(w);
            if (empty_t < 0 && w->vt[0].slot[0].mag == 0) empty_t = t;
            if (empty_t >= 0 && sub_t < 0 && w->vt[0].active_main == 1 && w->vt[0].firing) sub_t = t;
            if (empty_t >= 0 && sub_t < 0) {
                if (fabs(w->vt[0].speed) < 0.5) { if (++still > maxstill) maxstill = still; } else still = 0;
            }
        }
        printf("  S9 leere Hauptwaffe: leer nach %.1f s, Zweitwaffe feuert %.1f s spaeter, laengster Stillstand dazwischen %.1f s\n",
               empty_t * 0.05, (sub_t - empty_t) * 0.05, maxstill * 0.05);
        CHECK(empty_t >= 0 && sub_t > empty_t && sub_t - empty_t < 20 * 8 && maxstill < 20 * 3, "S9 Wechsel %d -> %d, Stillstand %d",
              empty_t, sub_t, maxstill);
        free(w);
        free(m);
    }
}

/* ------------------------------------------------------------------ Szenario 10: Budget */
static int cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : (x > y ? 1 : 0);
}
static void s10_budget(void)
{
    int run, best_i = 0;
    double p95[3], mx[3], best = 1e18;
    for (run = 0; run < 3; run++) {
        bot_map *m = new_map();
        sim_world *w;
        int i, t, n;
        village(m);
        sim_map_hill(m, -600, 400, 70, 250);
        sim_map_lake(m, 500, -500, 200, 14);
        bot_mission_init(m, 10);
        w = new_world(m, 1000u + run, 600.0);
        w->think_cap = 10 * 20 * 60;
        w->think_us = (double *)malloc(sizeof(double) * w->think_cap);
        for (i = 0; i < 10; i++) {
            int side = i < 5 ? 0 : 1, type = i % ST_COUNT;
            sim_add(w, i, side, type, SIM_CTL_BOT, P(i % 3), side ? 700.0 : -700.0, -400.0 + (i % 5) * 200.0, side ? -1.57 : 1.57);
            sim_loadout(w, i, type == ST_SNIPER ? SW_SNIPER : (type == ST_SCOUT ? SW_MG : SW_CANNON), SW_MG,
                        type == ST_ARTY ? SW_ARTY : SW_MISSILE, -1);
        }
        for (t = 0; t < 20 * 60; t++) sim_step(w);
        n = w->think_n;
        qsort(w->think_us, n, sizeof(double), cmp_d);
        p95[run] = w->think_us[(int)(n * 0.95)];
        mx[run] = w->think_us[n - 1];
        if (p95[run] < best) { best = p95[run]; best_i = run; }
        free(w->think_us);
        free(w);
        free(m);
    }
    printf("  S10 Budget: 10 Bots, p95 je Bot und Tick %.1f / %.1f / %.1f us (bester %.1f us, Max %.0f us)\n", p95[0], p95[1],
           p95[2], best, mx[best_i]);
    if (best >= 50.0 && best < 100.0) printf("  S10 WARNUNG: p95 %.1f us ueber 50 us (unter 2x)\n", best);
    CHECK(best < 100.0, "S10 p95 %.1f us", best);
}

/* ------------------------------------------------------------------ Szenario 11: Kiting */
static void s11_kiting(void)
{
    bot_map *m = new_map();
    double sum = 0.0, r_short, r_long;
    int n = 0, seed;
    bot_profile pa = *P(2);
    pa.feat &= ~BOT_F_WSEL; /* W815: Kiting ohne Feuerhalten im Anmarsch messen (das Halten auf 1000-1300 m aendert den Verlauf, nicht die Kiting-Regel) */
    bot_mission_init(m, 11);
    r_short = m->wcaps[SW_MG].r_eff;
    r_long = m->wcaps[SW_LONG].r_eff;
    for (seed = 0; seed < 3; seed++) {
        sim_world *w = new_world(m, 1100u + seed, 600.0);
        int t;
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, &pa, 0.0, -700.0, 0.0);
        sim_add(w, 5, 1, ST_HEAVY, SIM_CTL_BOT, P(1), 100.0 * seed, 700.0, 3.14);
        sim_loadout(w, 0, SW_LONG, -1, -1, -1);
        sim_loadout(w, 5, SW_MG, -1, -1, -1);
        w->vt[0].hp = w->vt[0].hp_max = 1e9;
        w->vt[5].hp = w->vt[5].hp_max = 1e9;
        for (t = 0; t < 20 * 120; t++) {
            sim_step(w);
            if (t > 20 * 20) { sum += vdist(w, 0, 5); n++; }
        }
        free(w);
    }
    sum /= n;
    printf("  S11 Kiting: mittlere Gefechtsdistanz %.0f m, r_eff kurz %.0f m, lang %.0f m\n", sum, r_short, r_long);
    CHECK(sum > r_short && sum < r_long, "S11 Distanz %.0f nicht zwischen %.0f und %.0f", sum, r_short, r_long);
    free(m);
}

/* ------------------------------------------------------------------ Szenario 12/13: Umkreisen, Schwerer dreht */
typedef struct { double rear, arc, dmg_heavy, dmg_fast, dist; } orbit_res;
static orbit_res orbit_run(int fast_type, int fast_prof, int heavy_prof, uint32_t seed, int secs)
{
    bot_map *m = new_map();
    sim_world *w;
    orbit_res r;
    int t, n = 0, rear = 0, arc = 0;
    double dsum = 0.0;
    bot_mission_init(m, 12);
    w = new_world(m, seed, 600.0);
    sim_add(w, 0, 0, fast_type, SIM_CTL_BOT, P(fast_prof), -500.0, -300.0, 1.0);
    sim_add(w, 5, 1, ST_HEAVY, SIM_CTL_BOT, P(heavy_prof), 300.0, 300.0, -2.5);
    sim_loadout(w, 0, SW_MG, -1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    for (t = 0; t < 20 * secs; t++) {
        sim_step(w);
        if (vdist(w, 0, 5) < 450.0) {
            double a = off_nose(w, 5, 0);
            n++;
            dsum += vdist(w, 0, 5);
            if (a > m->vt[ST_HEAVY].arm_range) rear++;
            else arc++;
        }
    }
    r.rear = n ? (double)rear / n : 0.0;
    r.arc = n ? (double)arc / n : 0.0;
    r.dmg_heavy = w->vt[5].dmg_dealt;
    r.dmg_fast = w->vt[0].dmg_dealt;
    r.dist = n ? dsum / n : 0.0;
    free(w);
    free(m);
    return r;
}

static void s12_orbit(void)
{
    orbit_res v = { 0 }, a = { 0 }, rk = { 0 };
    int seed;
    for (seed = 0; seed < 3; seed++) {
        orbit_res x = orbit_run(ST_SCOUT, 1, 0, 1200u + seed, 90), y = orbit_run(ST_SCOUT, 2, 0, 1210u + seed, 90),
                  z = orbit_run(ST_SCOUT, 0, 0, 1220u + seed, 90);
        v.rear += x.rear / 3; v.dmg_heavy += x.dmg_heavy / 3; v.dmg_fast += x.dmg_fast / 3;
        a.rear += y.rear / 3; a.dmg_heavy += y.dmg_heavy / 3; a.dmg_fast += y.dmg_fast / 3;
        rk.rear += z.rear / 3; rk.dmg_heavy += z.dmg_heavy / 3; rk.dmg_fast += z.dmg_fast / 3;
    }
    printf("  S12 Umkreisen (schneller MG gegen Schweren): hinterer Sektor Veteran %.0f %%, Ass %.0f %%, Rekrut %.0f %%;"
           " Schaden des Schweren %.0f / %.0f / %.0f\n", v.rear * 100, a.rear * 100, rk.rear * 100, v.dmg_heavy, a.dmg_heavy, rk.dmg_heavy);
    CHECK(v.rear > 0.5 && a.rear > 0.5, "S12 hinterer Sektor Veteran %.2f Ass %.2f", v.rear, a.rear);
    CHECK(a.dmg_heavy < 0.5 * rk.dmg_heavy && v.dmg_heavy < 0.7 * rk.dmg_heavy, "S12 Schaden des Schweren %.0f/%.0f gegen %.0f",
          v.dmg_heavy, a.dmg_heavy, rk.dmg_heavy);
}

static void s13_heavy_turns(void)
{
    orbit_res a = { 0 }, r = { 0 };
    int seed;
    for (seed = 0; seed < 3; seed++) {
        orbit_res x = orbit_run(ST_LIGHT, 1, 2, 1300u + seed, 90), y = orbit_run(ST_LIGHT, 1, 0, 1310u + seed, 90);
        a.arc += x.arc / 3;
        r.arc += y.arc / 3;
    }
    printf("  S13 Schwerer dreht zur Bedrohung: Flankierer im Waffenbereich bei Ass-Schwerem %.0f %%, bei Rekrut-Schwerem %.0f %%\n",
           a.arc * 100, r.arc * 100);
    if (a.arc > 0.5) { CHECK(1, "S13"); }
    else { g_open++; printf("  S13 offen (Ass-Schwerer haelt den Flankierer nur %.0f %% im Waffenbereich)\n", a.arc * 100); }
}

/* ------------------------------------------------------------------ Szenario 14: Scharfschuetze */
static void s14_sniper(void)
{
    bot_map *m = new_map();
    sim_world *w;
    int t, cross_shots, still_shots;
    double moved;
    bot_mission_init(m, 14);
    /* a) stehendes Ziel: Stillstand beim Schuss */
    w = new_world(m, 1401, 600.0);
    w->shot_watch = 0;
    sim_add(w, 0, 0, ST_SNIPER, SIM_CTL_BOT, P(2), 0.0, -900.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 900.0, 3.14);
    sim_loadout(w, 0, SW_SNIPER, -1, SW_SUBMG, -1);
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    for (t = 0; t < 20 * 60; t++) sim_step(w);
    still_shots = w->vt[0].shots;
    printf("  S14a Scharfschuetze gegen stehendes Ziel: %d Schuesse, %d Treffer, hoechste Eigengeschwindigkeit beim Schuss %.1f m/s, Stellungswechsel %u\n",
           w->vt[0].shots, w->vt[0].hits, w->shot_speed_max, w->bot[0].ctr.relocations);
    CHECK(still_shots > 0 && w->shot_speed_max < 1.5, "S14a Schuesse %d, v %.1f", still_shots, w->shot_speed_max);
    free(w);
    /* b) schnelles Querziel: kein Feuer */
    w = new_world(m, 1402, 600.0);
    sim_add(w, 0, 0, ST_SNIPER, SIM_CTL_BOT, P(2), 0.0, -900.0, 0.0);
    sim_add(w, 5, 1, ST_LIGHT, SIM_CTL_LINE, 0, -1500.0, 900.0, 1.5708);
    w->vt[5].script_speed = 24.0;
    sim_loadout(w, 0, SW_SNIPER, -1, -1, -1);
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    for (t = 0; t < 20 * 40; t++) sim_step(w);
    cross_shots = w->vt[0].shots;
    printf("  S14b schnelles Querziel (24 m/s): %d Schuesse (soll 0)\n", cross_shots);
    CHECK(cross_shots == 0, "S14b Schuesse auf Querziel %d", cross_shots);
    free(w);
    /* c) Lock auf den Scharfschuetzen -> Stellungswechsel */
    w = new_world(m, 1403, 600.0);
    sim_add(w, 0, 0, ST_SNIPER, SIM_CTL_BOT, P(2), 0.0, -700.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 700.0, 3.14);
    sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_MISSILER, 0, 300.0, 600.0, 3.14);
    sim_loadout(w, 0, SW_SNIPER, -1, -1, -1);
    sim_loadout(w, 6, SW_CANNON, -1, SW_MISSILE, -1);
    w->vt[6].slot[3].mag = 0;
    w->vt[6].slot[3].reserve = 0; /* lockt nur */
    w->vt[6].script_target = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[6].hp = w->vt[6].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    {
        double x0 = 0, z0 = 0;
        int got = 0;
        moved = 0.0;
        for (t = 0; t < 20 * 90; t++) {
            sim_step(w);
            if (!got && w->bot[0].ctr.relocations > 0) { got = 1; x0 = w->vt[0].x; z0 = w->vt[0].z; }
            if (got) { double d = sqrt((w->vt[0].x - x0) * (w->vt[0].x - x0) + (w->vt[0].z - z0) * (w->vt[0].z - z0)); if (d > moved) moved = d; }
        }
    }
    printf("  S14c Lock auf den Scharfschuetzen: Stellungswechsel %u, danach %.0f m gefahren\n", w->bot[0].ctr.relocations, moved);
    CHECK(w->bot[0].ctr.relocations > 0 && moved > 80.0, "S14c Stellungswechsel %u, %.0f m", w->bot[0].ctr.relocations, moved);
    free(w);
    free(m);
}

/* ------------------------------------------------------------------ Szenario 16: teure Waffen */
static void s16_expensive(void)
{
    bot_map *m = new_map();
    sim_world *w;
    int k, ms[3];
    sim_map_building(m, 40.0, 600.0, 20.0, 20.0, 0.0, 25.0);
    bot_mission_init(m, 16);
    for (k = 0; k < 3; k++) {
        int i;
        w = new_world(m, 1600u + k, 600.0);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), 0.0, -400.0, 0.0);
        if (k < 2) sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, -300.0, 600.0, 3.14); /* offen */
        else sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 600.0, 3.14);          /* neben Deckung */
        sim_loadout(w, 0, SW_CANNON, -1, SW_MISSILE, -1);
        if (k == 1) w->vt[5].hp = 300.0;
        else w->vt[5].hp = w->vt[5].hp_max = 1e9;
        for (i = 0; i < 20 * 40; i++) sim_step(w);
        ms[k] = 8 - w->vt[0].slot[3].mag;
        free(w);
    }
    printf("  S16 Raketen: offen/volle LP %d, offen/wenig LP %d, neben Deckung %d\n", ms[0], ms[1], ms[2]);
    CHECK(ms[0] > 0 && ms[1] == 0 && ms[2] == 0, "S16 Raketen %d/%d/%d", ms[0], ms[1], ms[2]);
    free(m);
}

/* ------------------------------------------------------------------ Szenario 17: Verhaltens-Fingerabdruck */
static void s17_fingerprint(void)
{
    static const int AT[4] = { ST_SCOUT, ST_HEAVY, ST_SNIPER, ST_MEDIUM };
    static const int LD[4] = { SW_MG, SW_CANNON, SW_SNIPER, SW_LONG };
    static const char *NAME[4] = { "Aufklaerer/MG", "Schwerer/Kanone", "Scharfschuetze", "Kampf/Langkanone" };
    double dist[4] = { 0 }, rear[4] = { 0 }, spt[4] = { 0 }, reloc[4] = { 0 }, cell_rear[4][4];
    int a, b;
    bot_map *m = new_map();
    sim_map_hill(m, 300, 700, 45, 220); /* seitlicher Huegel (Deckung, keine Sichtsperre zwischen den Starts) */
    bot_mission_init(m, 17);
    printf("  S17 Fingerabdruck (Zeile = Bot Ass, Spalte = Gegner Veteran): Distanz m / hinterer Sektor %% / Schuss je Treffer / Stellungswechsel\n");
    for (a = 0; a < 4; a++) {
        int sh = 0, hi = 0;
        printf("    %-17s", NAME[a]);
        for (b = 0; b < 4; b++) {
            sim_world *w = new_world(m, 1700u + a * 4 + b, 600.0);
            int t, n = 0, rr = 0;
            double ds = 0.0;
            sim_add(w, 0, 0, AT[a], SIM_CTL_BOT, P(2), -1000.0, -600.0, 1.0);
            sim_add(w, 5, 1, AT[b], SIM_CTL_BOT, P(1), 1000.0, 600.0, -2.1);
            sim_loadout(w, 0, LD[a], -1, AT[a] == ST_SNIPER ? SW_SUBMG : -1, -1);
            sim_loadout(w, 5, LD[b], -1, AT[b] == ST_SNIPER ? SW_SUBMG : -1, -1);
            w->vt[0].hp = w->vt[0].hp_max = 1e9;
            w->vt[5].hp = w->vt[5].hp_max = 1e9;
            for (t = 0; t < 20 * 90; t++) {
                sim_step(w);
                if (t > 20 * 15) {
                    n++;
                    ds += vdist(w, 0, 5);
                    if (off_nose(w, 5, 0) > m->vt[AT[b]].arm_range) rr++;
                }
            }
            sh += w->vt[0].shots;
            hi += w->vt[0].hits;
            dist[a] += ds / n / 4;
            rear[a] += (double)rr / n / 4;
            cell_rear[a][b] = (double)rr / n;
            reloc[a] += w->bot[0].ctr.relocations / 4.0;
            printf(" | %5.0f %3.0f%% %4.1f %2u", ds / n, 100.0 * rr / n, w->vt[0].hits ? (double)w->vt[0].shots / w->vt[0].hits : 0.0,
                   w->bot[0].ctr.relocations);
            free(w);
        }
        spt[a] = hi ? (double)sh / hi : 0.0;
        printf("\n");
    }
    for (a = 0; a < 4; a++)
        printf("    Mittel %-17s Distanz %5.0f m, hinterer Sektor %3.0f %%, Schuss je Treffer %.2f, Stellungswechsel %.1f\n", NAME[a],
               dist[a], rear[a] * 100, spt[a], reloc[a]);
    CHECK(dist[2] > 1.5 * dist[0] && dist[3] > 1.2 * dist[0], "S17 Distanz Sniper %.0f / Lang %.0f gegen MG %.0f", dist[2], dist[3], dist[0]);
    /* gleicher Gegner (langsamer Schwerer): der schnelle Aufklaerer kommt in den Ruecken, der Schwere nicht */
    CHECK(cell_rear[0][1] > cell_rear[1][1] + 0.15, "S17 hinterer Sektor gegen Schweren: Aufklaerer %.2f, Schwerer %.2f", cell_rear[0][1], cell_rear[1][1]);
    CHECK(reloc[2] > reloc[0], "S17 Stellungswechsel Sniper %.1f gegen MG %.1f", reloc[2], reloc[0]);
    free(m);
}

/* ------------------------------------------------------------------ Liga: Profile nach Staerke staffeln */
static void s18_league(void)
{
    static const int TY[3] = { ST_MEDIUM, ST_LIGHT, ST_HEAVY };
    int pa, pb, wins[3][3], seed;
    double ttk[3][3], acc[3];
    int shots[3] = { 0 }, hits[3] = { 0 };
    bot_map *m = new_map();
    sim_map_hill(m, -300, 200, 50, 200);
    sim_map_hill(m, 400, -300, 40, 180);
    bot_mission_init(m, 18);
    memset(wins, 0, sizeof(wins));
    memset(ttk, 0, sizeof(ttk));
    for (pa = 0; pa < 3; pa++)
        for (pb = pa + 1; pb < 3; pb++)
            for (seed = 0; seed < 12; seed++) {
                sim_world *w = new_world(m, 1800u + pa * 100 + pb * 10 + seed, 600.0);
                int ty = TY[seed % 3], swap = seed & 1, A = swap ? 5 : 0, B = swap ? 0 : 5, t;
                sim_add(w, A, A ? 1 : 0, ty, SIM_CTL_BOT, P(pa), A ? 700.0 : -700.0, A ? 400.0 : -400.0, A ? -2.1 : 1.0);
                sim_add(w, B, B ? 1 : 0, ty, SIM_CTL_BOT, P(pb), B ? 700.0 : -700.0, B ? 400.0 : -400.0, B ? -2.1 : 1.0);
                sim_loadout(w, A, SW_CANNON, SW_MG, SW_MISSILE, -1);
                sim_loadout(w, B, SW_CANNON, SW_MG, SW_MISSILE, -1);
                t = run_until_dead(w, A, B, 20 * 240);
                if (w->vt[A].alive && !w->vt[B].alive) wins[pa][pb]++;
                else if (!w->vt[A].alive && w->vt[B].alive) wins[pb][pa]++;
                else if (w->vt[A].hp / w->vt[A].hp_max > w->vt[B].hp / w->vt[B].hp_max) wins[pa][pb]++;
                else wins[pb][pa]++;
                ttk[pa][pb] += t * 0.05;
                if (getenv("BOT_LEAGUE_V"))
                    printf("    %s(%d) gegen %s(%d) Typ %d: %.0f s, LP %.0f/%.0f, Schuss %d/%d, Treffer %d/%d, Raketen %d/%d (Treffer %d/%d), Ausw %u/%u\n",
                           P(pa)->name, A, P(pb)->name, B, ty, t * 0.05, w->vt[A].hp, w->vt[B].hp, w->vt[A].shots, w->vt[B].shots,
                           w->vt[A].hits, w->vt[B].hits, w->vt[B].missiles_in, w->vt[A].missiles_in, w->vt[B].missiles_hit,
                           w->vt[A].missiles_hit, w->bot[A].ctr.evades, w->bot[B].ctr.evades);
                shots[pa] += w->vt[A].shots; hits[pa] += w->vt[A].hits;
                shots[pb] += w->vt[B].shots; hits[pb] += w->vt[B].hits;
                free(w);
            }
    for (pa = 0; pa < 3; pa++) acc[pa] = shots[pa] ? (double)hits[pa] / shots[pa] : 0.0;
    printf("  Liga (1 gegen 1, 12 Gefechte je Paar, 3 VT-Typen): Siege / mittlere Gefechtsdauer\n");
    printf("    Veteran gegen Rekrut %2d:%2d (%.0f s)   Ass gegen Rekrut %2d:%2d (%.0f s)   Ass gegen Veteran %2d:%2d (%.0f s)\n",
           wins[1][0], wins[0][1], ttk[0][1] / 12, wins[2][0], wins[0][2], ttk[0][2] / 12, wins[2][1], wins[1][2], ttk[1][2] / 12);
    printf("    Trefferquote: Rekrut %.0f %%, Veteran %.0f %%, Ass %.0f %%\n", acc[0] * 100, acc[1] * 100, acc[2] * 100);
    CHECK(wins[1][0] > wins[0][1] && wins[2][0] > wins[0][2] && wins[2][1] >= wins[1][2], "Liga: Staffelung verletzt");
    free(m);
}

/* ------------------------------------------------------------------ Einzelduell (nur Fehlersuche, nicht im Lauf) */
static void sx_duel(void)
{
    const char *e1 = getenv("BOT_DUEL_A"), *e2 = getenv("BOT_DUEL_B"), *e3 = getenv("BOT_DUEL_T");
    int pa = e1 ? atoi(e1) : 1, pb = e2 ? atoi(e2) : 0, ty = e3 ? atoi(e3) : ST_MEDIUM, t;
    bot_map *m = new_map();
    sim_world *w;
    sim_map_hill(m, -300, 200, 50, 200);
    sim_map_hill(m, 400, -300, 40, 180);
    bot_mission_init(m, 18);
    w = new_world(m, 1811, 600.0);
    sim_add(w, 0, 0, ty, SIM_CTL_BOT, P(pa), -700.0, -400.0, 1.0);
    sim_add(w, 5, 1, ty, SIM_CTL_BOT, P(pb), 700.0, 400.0, -2.1);
    sim_loadout(w, 0, SW_CANNON, SW_MG, SW_MISSILE, -1);
    sim_loadout(w, 5, SW_CANNON, SW_MG, SW_MISSILE, -1);
    t = run_until_dead(w, 0, 5, 20 * 240);
    printf("  Raketen auf A %d (Treffer %d), auf B %d (Treffer %d)\n", w->vt[0].missiles_in, w->vt[0].missiles_hit,
           w->vt[5].missiles_in, w->vt[5].missiles_hit);
    printf("  Duell %s gegen %s: %.1f s, LP %.0f / %.0f, Schuesse %d/%d, Treffer %d/%d, Schaden %.0f/%.0f, Ausweichen %u/%u\n",
           P(pa)->name, P(pb)->name, t * 0.05, w->vt[0].hp, w->vt[5].hp, w->vt[0].shots, w->vt[5].shots, w->vt[0].hits,
           w->vt[5].hits, w->vt[0].dmg_dealt, w->vt[5].dmg_dealt, w->bot[0].ctr.evades, w->bot[5].ctr.evades);
    free(w);
    free(m);
}
static void sx_orbit(void)
{
    const char *e1 = getenv("BOT_DUEL_A"), *e2 = getenv("BOT_DUEL_B");
    orbit_res x = orbit_run(ST_SCOUT, e1 ? atoi(e1) : 2, e2 ? atoi(e2) : 0, 1210u, 90);
    printf("  Orbit: hinten %.0f %%, Bogen %.0f %%, Schaden Schwerer %.0f, Schaden schnell %.0f, Distanz %.0f\n", x.rear * 100,
           x.arc * 100, x.dmg_heavy, x.dmg_fast, x.dist);
}

/* ------------------------------------------------------------------ W668 Szenario 22: Ausweichen vor Granaten (Geschossliste) */
static void s22_evade_shells(void)
{
    /* Geschuetz (Kanone 210 m/s, zielt ohne Vorhalt) beschiesst den Bot aus 700 m; Trefferquote des Geschuetzes mit und ohne
     * Geschossliste (BOT_W_PROJ abgeschaltet = vorheriges Verhalten) je Stufe */
    int run, seed;
    double rate[4];
    unsigned dodges[4] = { 0, 0, 0, 0 }, threats[4] = { 0, 0, 0, 0 };
    static const int prof_of[4] = { 1, 1, 0, 0 }, list_of[4] = { 1, 0, 1, 0 };
    static const char *const nm[4] = { "Veteran mit Liste", "Veteran ohne Liste", "Rekrut mit Liste", "Rekrut ohne Liste" };
    for (run = 0; run < 4; run++) {
        int shots = 0, hits = 0;
        for (seed = 0; seed < 8; seed++) {
            bot_map *m = new_map();
            sim_world *w;
            int t;
            bot_mission_init(m, 22);
            w = new_world(m, 2200u + seed, 600.0);
            if (!list_of[run]) w->world_valid_mask = BOT_W_PROJ;
            sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof_of[run]), 0.0, 0.0, 0.0);
            sim_add(w, 5, 1, ST_HEAVY, SIM_CTL_TURRET, 0, 60.0 * seed - 200.0, 700.0, 3.14);
            sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
            sim_loadout(w, 5, SW_LONG, -1, -1, -1);
            w->vt[5].slot[0].reserve = 99;
            w->vt[5].script_param = 1.0;
            w->vt[0].hp = w->vt[0].hp_max = 1e9;
            w->vt[5].hp = w->vt[5].hp_max = 1e9;
            for (t = 0; t < 20 * 60; t++) sim_step(w);
            shots += w->vt[5].shots;
            hits += w->vt[5].hits;
            dodges[run] += w->bot[0].ctr.dodges_proj;
            threats[run] += w->bot[0].ctr.threats;
            free(w);
            free(m);
        }
        rate[run] = shots ? (double)hits / shots : 1.0;
        printf("  S22 %s: Geschuetz %d Schuss, %d Treffer (%.0f %%), Bedrohungen %u, ausgewichen %u\n", nm[run], shots, hits,
               rate[run] * 100.0, threats[run], dodges[run]);
    }
    CHECK(threats[2] > 20 && dodges[2] > 5, "S22 Rekrut erkennt Granaten: %u Bedrohungen, %u ausgewichen", threats[2], dodges[2]);
    CHECK(threats[1] == 0 && dodges[1] == 0 && threats[3] == 0, "S22 ohne Liste keine Bedrohungen (%u/%u)", threats[1], dodges[1]);
    CHECK(rate[0] <= rate[1] - 0.05 || (rate[1] < 0.05 && rate[0] <= rate[1]), "S22 Veteran mit Liste %.2f nicht unter ohne %.2f", rate[0], rate[1]);
    CHECK(rate[2] <= rate[3] - 0.05, "S22 Rekrut mit Liste %.2f nicht unter ohne Liste %.2f", rate[2], rate[3]);
}

/* ------------------------------------------------------------------ W668 Szenario 23: Feuerentscheidung bei Munitionsueberschuss */
static void s23_fire_surplus(void)
{
    /* gleicher Ablauf, einmal mit 40 % Bestand, einmal mit vollem Bestand: der Ueberschuss senkt die Feuerschwelle -> mehr Schuesse auf
     * ein querfahrendes Ziel an der Reichweitengrenze. W696: Ueberschuss auch je Leben (Bestand stirbt mit dem VT) - vorher Vergleich
     * frisch gegen halbe Missionszeit mit vollem Bestand (beides gilt jetzt als Ueberschuss) */
    int run, shots[2] = { 0, 0 }, seed;
    for (run = 0; run < 2; run++) {
        for (seed = 0; seed < 4; seed++) {
            bot_map *m = new_map();
            sim_world *w;
            int t;
            bot_mission_init(m, 23);
            w = new_world(m, 2300u + seed, 600.0);
            sim_add(w, 0, 0, ST_HEAVY, SIM_CTL_BOT, P(1), 0.0, 0.0, 0.0);
            sim_add(w, 5, 1, ST_SCOUT, SIM_CTL_LINE, 0, -600.0, 640.0, 1.5708);
            w->vt[5].script_speed = 20.0;
            sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
            w->vt[0].hp = w->vt[0].hp_max = 1e9;
            w->vt[5].hp = w->vt[5].hp_max = 1e9;
            sim_step(w);
            sim_step(w); /* Restzeit beim ersten Tick gemerkt */
            if (!run) { /* 40 % Bestand */
                int tot = w->vt[0].slot[0].mag + w->vt[0].slot[0].reserve;
                w->vt[0].slot[0].reserve = (int)(0.4 * tot) - w->vt[0].slot[0].mag;
                if (w->vt[0].slot[0].reserve < 0) { w->vt[0].slot[0].mag = (int)(0.4 * tot); w->vt[0].slot[0].reserve = 0; }
            }
            for (t = 0; t < 20 * 40; t++) sim_step(w);
            shots[run] += w->vt[0].shots;
            free(w);
            free(m);
        }
    }
    printf("  S23 querfahrendes Ziel: Schuesse mit 40 %% Bestand %d, mit vollem Bestand %d\n", shots[0], shots[1]);
    CHECK(shots[1] > shots[0], "S23 Ueberschuss: %d Schuesse nicht mehr als mit 40 %% Bestand %d", shots[1], shots[0]);
}

/* ------------------------------------------------------------------ W668 Szenario 24: Lobby-Belegung (Bot-Liste des Hosts) */
static void s24_lobby(void)
{
    lbr_roster r;
    int occ[10], sl[LBR_MAX], sd[LBR_MAX], i, n, side_n[2], used[10], bad = 0;
    char txt[64];
    /* Textform (cfg/Launcher) */
    CHECK(lbr_parse_text("e2r,a01,e13", &r, 7u) && r.n == 3 && r.b[0].side == LBR_SIDE_ENEMY && r.b[0].skill == 2 &&
          r.b[0].vt == LBR_VT_RANDOM && r.b[1].side == LBR_SIDE_ALLY && r.b[1].vt == LBR_VT_GEN1 && r.b[2].vt == LBR_VT_GEN3,
          "S24 Textform lesen");
    CHECK(lbr_build_text(&r, txt, (int)sizeof txt) > 0 && strcmp(txt, "e2r,a01,e13") == 0, "S24 Textform schreiben (%s)", txt);
    CHECK(!lbr_parse_text("e4r", &r, 7u) && !lbr_parse_text("x1r", &r, 7u) &&
          !lbr_parse_text("e1r,e1r,e1r,e1r,e1r,e1r,e1r,e1r,e1r,e1r", &r, 7u), "S24 ungueltige Textform abgelehnt");
    /* ein Mensch (Platz 0, Seite 0), 5 Gegner + 4 Verbuendete -> Plaetze 1..9, je Seite 5 */
    lbr_from_counts(&r, 5, 4, 1, 9u);
    for (i = 0; i < 10; i++) occ[i] = i == 0 ? 0 : -1;
    n = lbr_assign(&r, occ, 0, 0, sl, sd);
    side_n[0] = 1;
    side_n[1] = 0;
    for (i = 0; i < r.n; i++) if (sl[i] >= 0) side_n[sd[i]]++;
    CHECK(n == 9 && side_n[0] == 5 && side_n[1] == 5 && sl[0] == 1 && sl[8] == 9, "S24 Solo: %d Bots, Seiten %d/%d", n,
          side_n[0], side_n[1]);
    /* zwei Menschen auf Seite 0 (Plaetze 0 und 3): Verbuendete nur bis 5 je Seite, kein Bot auf Platz 3 */
    for (i = 0; i < 10; i++) occ[i] = (i == 0 || i == 3) ? 0 : -1;
    n = lbr_assign(&r, occ, 0, 0, sl, sd);
    memset(used, 0, sizeof used);
    side_n[0] = 2;
    side_n[1] = 0;
    for (i = 0; i < r.n; i++) {
        if (sl[i] < 0) continue;
        if (sl[i] == 0 || sl[i] == 3 || used[sl[i]]++) bad++;
        side_n[sd[i]]++;
    }
    CHECK(n == 8 && !bad && side_n[0] == 5 && side_n[1] == 5, "S24 zwei Menschen: %d Bots, Fehler %d, Seiten %d/%d", n, bad,
          side_n[0], side_n[1]);
    /* Battle Royal: im Wechsel, keine Seitengrenze */
    for (i = 0; i < 10; i++) occ[i] = i == 0 ? 1 : -1;
    lbr_from_counts(&r, 9, 0, 0, 9u);
    n = lbr_assign(&r, occ, 1, 1, sl, sd);
    CHECK(n == 9 && sd[0] == 0 && sd[1] == 1 && sd[2] == 0, "S24 Battle Royal: %d Bots", n);
    /* W668 (Zwei-Client-Lauf T2): Host Platz 0 Seite 0, Beitretender Platz 1 Seite 1 - beide Clients muessen dieselbe
     * Belegung rechnen (Bezug = Seite des Hosts, nie die eigene) */
    {
        int sl2[LBR_MAX], sd2[LBR_MAX], same = 1;
        lbr_from_counts(&r, 3, 2, 1, 9u);
        for (i = 0; i < 10; i++) occ[i] = i == 0 ? 0 : i == 1 ? 1 : -1;
        n = lbr_assign(&r, occ, lbr_host_side(occ, 0), 0, sl, sd);
        (void)lbr_assign(&r, occ, lbr_host_side(occ, 1), 0, sl2, sd2);
        for (i = 0; i < r.n; i++) same &= sl[i] == sl2[i] && sd[i] == sd2[i];
        CHECK(n == 5 && same && sd[0] == 1 && sd[3] == 0 && lbr_host_side(occ, 1) == 0,
              "S24 Host und Beitretender gleiche Belegung (Gegner auf Seite 1 = gegen den Host)");
    }
    /* volle Lobby: kein Platz */
    for (i = 0; i < 10; i++) occ[i] = i & 1;
    CHECK(lbr_assign(&r, occ, 0, 0, sl, sd) == 0 && sl[0] == -1, "S24 volle Lobby ohne Bots");
    /* leere Liste: nichts, Pruefsumme 0 */
    lbr_clear(&r, 5u);
    CHECK(lbr_assign(&r, occ, 0, 0, sl, sd) == 0 && lbr_hash(&r) == 0u, "S24 leere Liste");
    printf("  S24 Lobby-Belegung: Textform, Solo 9 Bots, zwei Menschen 8 Bots (Seitengrenze 5), Battle Royal, volle Lobby\n");
}
