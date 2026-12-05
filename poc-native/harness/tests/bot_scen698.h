/* bot_scen698.h - W698 BOT-NAV3D: Szenarien 35-37 des Selbsttests (Ebenen, Knick im 20-m-Gang, enger Start mit geschlossener Tuer).
 * Karten wie die Tunnelkarten des Spiels (Missionen 11/15/17, lb_layers): Fels ueberall, Boeden je 10-m-Zelle (bis zwei Lagen),
 * Waende als Hindernis in der Lage; die Ersatzwelt faehrt mit denselben Boeden (blocked: stetiger Anschluss <= BOT_LAY_STEP). */

static void lay_map(bot_map *m) /* Raster wie sim_occ_from_buildings, alles Fels; VT-Rumpf wie im Spiel (halbe Breite ~4 m, W696) */
{
    int k;
    for (k = 0; k < ST_COUNT; k++) { m->vt[k].radius = 4.5; m->vt[k].half_w = 4.0; }
    sim_occ_from_buildings(m);
    m->ofh_y0 = 0.0;
    for (k = 0; k < m->ow * m->oh; k++) { m->onl[k] = 0; m->occ[k] = 40; m->occ1[k] = 40; }
    m->valid |= BOT_M_LAYERS;
}

/* Boden der Hoehe y (m) in die Zellen des Rechtecks [x0,x1) x [z0,z1); yz1 >= 0: Rampe in z von y (bei z0) bis yz1 (bei z1) */
static void lay_rect(bot_map *m, double x0, double z0, double x1, double z1, double y, double yz1)
{
    int i, j;
    for (j = 0; j < m->oh; j++)
        for (i = 0; i < m->ow; i++) {
            double x = m->o_x0 + (i + 0.5) * m->o_cell, z = m->o_z0 + (j + 0.5) * m->o_cell, h = y;
            int k = j * m->ow + i;
            uint8_t v;
            if (x < x0 || x >= x1 || z < z0 || z >= z1) continue;
            if (yz1 >= 0.0) h = y + (yz1 - y) * (z - z0) / (z1 - z0);
            v = (uint8_t)floor(h + 0.5);
            if (!m->onl[k]) { m->onl[k] = 1; m->ofh[0][k] = v; m->occ[k] = 0; m->occ1[k] = 0; }
            else if (m->onl[k] == 1 && abs((int)v - (int)m->ofh[0][k]) > 3) {
                m->onl[k] = 2;
                if (v > m->ofh[0][k]) m->ofh[1][k] = v;
                else { m->ofh[1][k] = m->ofh[0][k]; m->ofh[0][k] = v; }
            }
        }
}

static void lay_wall(bot_map *m, double x0, double z0, double x1, double z1) /* Wand/geschlossene Tuer in der unteren Lage */
{
    int i, j;
    for (j = 0; j < m->oh; j++)
        for (i = 0; i < m->ow; i++) {
            double x = m->o_x0 + (i + 0.5) * m->o_cell, z = m->o_z0 + (j + 0.5) * m->o_cell;
            if (x >= x0 && x < x1 && z >= z0 && z < z1) m->occ[j * m->ow + i] = 20;
        }
}

static double lay_y(const sim_world *w, int p) /* Bodenhoehe unter VT p in seiner Lage */
{
    const bot_map *m = w->map;
    int i = (int)floor((w->vt[p].x - m->o_x0) / m->o_cell), j = (int)floor((w->vt[p].z - m->o_z0) / m->o_cell), k;
    if (i < 0 || j < 0 || i >= m->ow || j >= m->oh) return 0.0;
    k = j * m->ow + i;
    return m->ofh_y0 + m->ofh[w->vt[p].lay < m->onl[k] ? w->vt[p].lay : 0][k];
}

/* ------------------------------------------------------------------ W698 Szenario 35: Ebenen (Halle, Galerie darueber, Rampe) */
static void s35_levels(void)
{
    /* Beleg Saeulen-Abzug Mission 11: Boeden 50 m und 100 m, Rampen, Galerien/Bruecken ueber Hallen. Nachbau: Halle x 0..200, z 0..400
     * auf 0 m; Galerie z 180..220 von x -100 bis 300 auf 40 m (ueber der Halle zwei Boeden); Rampe x 200..240 von z 20 (0 m) bis z 180
     * (40 m), unten zur Halle offen (Anschluss nur, wo die Rampe noch flach ist). Variante 0: Halle -> Westende der Galerie (Luftlinie
     * nach Norden unter der Galerie durch fuehrt nicht hinauf); Variante 1: Westende der Galerie -> Nordteil der Halle (ueber die Halle,
     * die Rampe hinab, unter der Galerie durch). */
    int variant, ok = 1;
    for (variant = 0; variant < 2; variant++) {
        bot_map *m = new_map();
        sim_world *w;
        int t, arrive = -1, wrong = 0;
        double gx = variant ? 100.0 : -80.0, gz = variant ? 360.0 : 200.0, gy = variant ? 0.0 : 40.0;
        lay_map(m);
        lay_rect(m, 0.0, 0.0, 200.0, 400.0, 0.0, -1.0);
        lay_rect(m, -100.0, 180.0, 300.0, 220.0, 40.0, -1.0);
        lay_rect(m, 200.0, 20.0, 240.0, 180.0, 0.0, 40.0);
        bot_mission_init(m, 35);
        if (!variant) { /* Sicht je Ebene: Halle unter der Galerie frei, Galerie -> Halle frei, durch Fels und unter der Rampe nicht */
            bot_vec3 h1 = { 100.0, 0.0, 100.0 }, h2 = { 100.0, 0.0, 300.0 }, gw = { -80.0, 40.0, 200.0 }, gh = { 100.0, 40.0, 200.0 };
            bot_vec3 h3 = { 150.0, 0.0, 100.0 }, rt = { 230.0, 38.0, 175.0 };
            int l1 = bot_los(m, h1, 2.0, h2, 2.0), l2 = bot_los(m, gh, 2.0, h1, 2.0), l3 = bot_los(m, h1, 2.0, gw, 2.0);
            int l4 = bot_los(m, h3, 2.0, rt, 2.0);
            printf("  S35 Sicht: Halle-Halle %d, Galerie-Halle %d, durch Fels %d, unter Rampe %d\n", l1, l2, l3, l4);
            CHECK(l1 && l2 && !l3 && !l4, "S35 Sicht je Ebene");
        }
        w = new_world(m, 3500u + variant, 600.0);
        w->mode = BOT_MODE_CONQUEST;
        w->n_bases = 1;
        w->base[0].pos.x = gx; w->base[0].pos.z = gz; w->base[0].pos.y = gy;
        w->base[0].radius = 30.0; w->base[0].owner = -1;
        if (variant) sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), -60.0, 200.0, 1.57);
        else sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), 100.0, 60.0, 0.0);
        for (t = 0; t < 20 * 180; t++) {
            sim_step(w);
            if (getenv("S35_TRACE") && variant == atoi(getenv("S35_TRACE")) && t % 20 == 0)
                printf("    t=%3d pos=(%.0f,%.0f) lage=%d/%d gier=%.2f v=%.1f weg=%d/%d fine=%d/%d fest=%d ftgt=(%.0f,%.0f) haengen=%u\n", t / 20,
                       w->vt[0].x, w->vt[0].z, w->vt[0].lay, w->bot[0].lay, w->vt[0].yaw, w->vt[0].speed, w->bot[0].path_i, w->bot[0].path_n,
                       w->bot[0].fine_i, w->bot[0].fine_n, w->bot[0].unstuck_phase, w->bot[0].fine_tgt.x, w->bot[0].fine_tgt.z,
                       w->bot[0].ctr.stuck);
            if (w->bot[0].lay != w->vt[0].lay) wrong++;
            if ((w->vt[0].x - gx) * (w->vt[0].x - gx) + (w->vt[0].z - gz) * (w->vt[0].z - gz) < 40.0 * 40.0 &&
                fabs(lay_y(w, 0) - gy) < 3.0) { arrive = t; break; }
        }
        printf("  S35 Ebenen Variante %d (%s): Ziel nach %.1f s, haengen %u, Drehen im Stand %.1f s, Lage falsch %d Ticks\n", variant,
               variant ? "Galerie -> Halle" : "Halle -> Galerie", arrive * 0.05, w->bot[0].ctr.stuck, w->bot[0].ctr.spin * 0.05, wrong);
        if (arrive < 0 || arrive > 20 * 100 || w->bot[0].ctr.stuck > 2 || wrong > 20) ok = 0;
        free(w);
        free(m);
    }
    CHECK(ok, "S35 Ebenen");
}

/* ------------------------------------------------------------------ W698 Szenario 36: Knick im 20-m-Gang */
static void s36_corner20(void)
{
    /* W697 e17 (Tunnelkarten): Gaenge 20-25 m, VT 41-59 m/s, Drehrate 0,15-0,3 rad/s - die Bots fuhren mit voller Fahrt in die Knicke,
     * prallten, setzten zurueck und wendeten (Wand 899, Wenden 1511 Ereignisse). Nachbau: Gang 20 m breit, 300 m Nord, 300 m Ost,
     * 300 m Nord (zwei 90-Grad-Knicke); VT mit halber Breite 4 m (Rumpfkreis 4,5 m) wie im Spiel. Erwartet: Bremsen vor dem Knick,
     * Bogen durch die Innenseite, kein Haengen, kaum Drehen im Stand. */
    bot_map *m = new_map();
    sim_world *w;
    int t, arrive = -1, ok;
    lay_map(m);
    lay_rect(m, -10.0, -30.0, 10.0, 310.0, 0.0, -1.0);
    lay_rect(m, -10.0, 290.0, 310.0, 310.0, 0.0, -1.0);
    lay_rect(m, 290.0, 290.0, 310.0, 620.0, 0.0, -1.0);
    bot_mission_init(m, 36);
    w = new_world(m, 3600u, 600.0);
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = 300.0; w->base[0].pos.z = 590.0; w->base[0].pos.y = 0.0;
    w->base[0].radius = 20.0; w->base[0].owner = -1;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), 0.0, 0.0, 0.0);
    for (t = 0; t < 20 * 150; t++) {
        sim_step(w);
        if (getenv("S36_TRACE") && t % 20 == 0)
            printf("    t=%3d pos=(%.0f,%.0f) gier=%.2f v=%.1f weg=%d/%d fine=%d/%d fest=%d soll=%.2f/%.1f haengen=%u\n", t / 20, w->vt[0].x,
                   w->vt[0].z, w->vt[0].yaw, w->vt[0].speed, w->bot[0].path_i, w->bot[0].path_n, w->bot[0].fine_i, w->bot[0].fine_n,
                   w->bot[0].unstuck_phase, w->bot[0].dbg_head, w->bot[0].dbg_speed, w->bot[0].ctr.stuck);
        if (getenv("S36_TRACE") && atoi(getenv("S36_TRACE")) == 2 && t % 5 == 0 && t >= 480 && t <= 540) {
            int q;
            printf("      t=%d ftgt=(%.0f,%.0f) fine:", t, w->bot[0].fine_tgt.x, w->bot[0].fine_tgt.z);
            for (q = 0; q < w->bot[0].fine_n; q++) printf(" (%d,%d)", w->bot[0].fine_wp[q][0], w->bot[0].fine_wp[q][1]);
            printf(" weg:");
            for (q = 0; q < w->bot[0].path_n; q++) printf(" (%d,%d)", w->bot[0].path[q][0], w->bot[0].path[q][1]);
            printf("\n");
        }
        if (w->vt[0].z > 560.0 && w->vt[0].x > 280.0) { arrive = t; break; }
    }
    printf("  S36 Knick im 20-m-Gang (2 x 90 Grad, 900 m): Ziel nach %.1f s, haengen %u, Drehen im Stand %.1f s\n", arrive * 0.05,
           w->bot[0].ctr.stuck, w->bot[0].ctr.spin * 0.05);
    ok = arrive >= 0 && arrive <= 20 * 110 && w->bot[0].ctr.stuck <= 1 && w->bot[0].ctr.spin <= 20 * 8;
    CHECK(ok, "S36 Knick im 20-m-Gang");
    free(w);
    free(m);
}

/* ------------------------------------------------------------------ W698 Szenario 37: enger Start, Tuer zum Ziel geschlossen */
static void s37_closed_door(void)
{
    /* Mission 11 (Lauf X11d): Seite 0 startet in einem ummauerten Raum (~260 x 270 m), Seite 1 stand 600 s an einer geschlossenen Tuer;
     * das Grobraster verband Felder ueber die Tuer hinweg. Nachbau: Raum 60 x 60 m, drei VTs mit Blick nach Norden; die Nordtuer zum
     * Ziel ist zu (Wand), der Ausgang liegt im Sueden: Gang 30 m breit nach Sueden, Osten, Norden und zurueck nach Westen zum Ziel.
     * Erwartet: alle drei finden den Umweg, ohne sich an der Tuer festzufahren. */
    bot_map *m = new_map();
    sim_world *w;
    int t, k, arrive = -1, stuck = 0, ok;
    lay_map(m);
    lay_rect(m, -30.0, -30.0, 30.0, 30.0, 0.0, -1.0);    /* Raum */
    lay_rect(m, -10.0, 30.0, 10.0, 40.0, 0.0, -1.0);     /* Tuer Nord (zu) */
    lay_wall(m, -10.0, 30.0, 10.0, 40.0);
    lay_rect(m, -15.0, 40.0, 15.0, 260.0, 0.0, -1.0);    /* Gang hinter der Tuer zum Ziel */
    lay_rect(m, -15.0, -130.0, 15.0, -30.0, 0.0, -1.0);  /* Ausgang Sued */
    lay_rect(m, -15.0, -130.0, 175.0, -100.0, 0.0, -1.0);
    lay_rect(m, 145.0, -130.0, 175.0, 260.0, 0.0, -1.0);
    lay_rect(m, -15.0, 230.0, 175.0, 260.0, 0.0, -1.0);
    bot_mission_init(m, 37);
    w = new_world(m, 3700u, 600.0);
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = 0.0; w->base[0].pos.z = 200.0; w->base[0].pos.y = 0.0;
    w->base[0].radius = 30.0; w->base[0].owner = -1;
    for (k = 0; k < 3; k++) sim_add(w, k, 0, k == 1 ? ST_HEAVY : ST_MEDIUM, SIM_CTL_BOT, P(2), -15.0 + 15.0 * k, 10.0, 0.0);
    for (t = 0; t < 20 * 180; t++) {
        int all = 1;
        sim_step(w);
        if (getenv("S37_TRACE") && t % 20 == 0)
            for (k = 0; k < 3; k++)
                printf("    t=%3d B%d pos=(%.0f,%.0f) gier=%.2f v=%.1f weg=%d/%d fine=%d/%d fest=%d haengen=%u int=%d park=%d vorf=%d soll=%.2f/%.1f\n",
                       t / 20, k, w->vt[k].x, w->vt[k].z, w->vt[k].yaw, w->vt[k].speed, w->bot[k].path_i, w->bot[k].path_n, w->bot[k].fine_i,
                       w->bot[k].fine_n, w->bot[k].unstuck_phase, w->bot[k].ctr.stuck, w->bot[k].intent, w->bot[k].park_since,
                       w->bot[k].yield_since, w->bot[k].dbg_head, w->bot[k].dbg_speed);
        for (k = 0; k < 3; k++)
            if (w->vt[k].z < 160.0 || w->vt[k].x > 60.0) all = 0;
        if (all) { arrive = t; break; }
    }
    for (k = 0; k < 3; k++) stuck += (int)w->bot[k].ctr.stuck;
    printf("  S37 enger Start, Tuer zum Ziel zu (Umweg 600 m): alle 3 am Ziel nach %.1f s, haengen gesamt %d\n", arrive * 0.05, stuck);
    ok = arrive >= 0 && arrive <= 20 * 120 && stuck <= 3;
    CHECK(ok, "S37 enger Start mit geschlossener Tuer");
    free(w);
    free(m);
}

/* ------------------------------------------------------------------ W698 Szenario 38: Ziel hinter geschlossener Tuer, kein Umweg */
static void s38_door_sealed(void)
{
    /* Mission 11 (Lauf Y11a, Tuer-Sonde: Objekt 48 bleibt 360 s zu): beide Seiten in Abschnitten ohne Weg zum Ziel, die Bots drueckten
     * gegen Tuer/Wand (fest 190 s/Bot). Nachbau wie S37 ohne Suedausgang. Erwartet: der Bereichsgraph meldet "unerreichbar"
     * (path_part), die Bots fahren zum Wegpunkt des zielnaechsten Bereichs und warten dort - kein Haengen, kein Zuruecksetzen. */
    bot_map *m = new_map();
    sim_world *w;
    int t, k, stuck = 0, part = 0, moving = 0, nord = 0, ok;
    lay_map(m);
    lay_rect(m, -30.0, -30.0, 30.0, 30.0, 0.0, -1.0);
    lay_rect(m, -10.0, 30.0, 10.0, 40.0, 0.0, -1.0);
    lay_wall(m, -10.0, 30.0, 10.0, 40.0);
    lay_rect(m, -15.0, 40.0, 15.0, 260.0, 0.0, -1.0);
    bot_mission_init(m, 38);
    w = new_world(m, 3800u, 600.0);
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = 0.0; w->base[0].pos.z = 200.0; w->base[0].pos.y = 0.0;
    w->base[0].radius = 30.0; w->base[0].owner = -1;
    for (k = 0; k < 3; k++) sim_add(w, k, 0, k == 1 ? ST_HEAVY : ST_MEDIUM, SIM_CTL_BOT, P(2), -15.0 + 15.0 * k, -10.0, 3.14);
    for (t = 0; t < 20 * 90; t++) {
        sim_step(w);
        if (t >= 20 * 60)
            for (k = 0; k < 3; k++) moving += fabs(w->vt[k].speed) > 1.0;
    }
    for (k = 0; k < 3; k++) {
        stuck += (int)w->bot[k].ctr.stuck;
        part += w->bot[k].path_part;
        nord += fabs(w->vt[k].x) < 30.0 && w->vt[k].z > -30.0 && w->vt[k].z < 30.0;
    }
    printf("  S38 Tuer zu, kein Umweg: unerreichbar erkannt %d/3, im Raum %d/3, haengen gesamt %d, Fahrticks letzte 30 s %d\n", part, nord,
           stuck, moving);
    ok = part == 3 && nord == 3 && stuck <= 1 && moving < 3 * 20 * 3;
    CHECK(ok, "S38 Ziel hinter geschlossener Tuer: warten statt druecken");
    free(w);
    free(m);
}
