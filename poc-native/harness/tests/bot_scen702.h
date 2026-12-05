/* bot_scen702.h - W702 BOT-INT: Selbsttest-Szenario (in bot_selftest.c eingebunden, nutzt lay_map/lay_rect aus bot_scen698.h).
 * S42 Gleichgewicht: voller Drehhebel bei hohem Tempo kippt den VT (Spiel: Lampe BLNC, dann Sturz, 15-18 s bewegungsunfaehig). */

/* ------------------------------------------------------------------ W702 Szenario 42: Kurven bei voller Fahrt ohne Sturz */
static int s42_run(int rule, int *falls, int *warn_ticks)
{
    /* Spur R1/R2 (Mission 0, B9): 29 m/s im 5. Gang, Drehhebel 108 -> BLNC, 7 Ticks spaeter Bit 6, ~60 Ticks spaeter Sturz, 18 s Stillstand
     * im Gefecht. Nachbau: breiter Weg (200 m) nach Norden, Osten, Norden (zwei 90-Grad-Kurven mit viel Platz - der Bogen passt auch bei
     * voller Fahrt), schneller VT (31 m/s). Kippmodell der Ersatzwelt wie im Spiel gemessen: Hebel ueber 1 bis 14 m/s, linear 0,25 bei
     * 21 m/s laedt auf. rule = 1: Gleichgewichtsregel des Piloten an (LoC-Werte 12/20/0,22). Rueckgabe: Ankunft (Tick) oder -1. */
    bot_map *m = new_map();
    sim_world *w;
    int t, arrive = -1;
    lay_map(m);
    lay_rect(m, -100.0, -50.0, 100.0, 1000.0, 0.0, -1.0);
    lay_rect(m, -100.0, 800.0, 1000.0, 1000.0, 0.0, -1.0);
    lay_rect(m, 800.0, 800.0, 1000.0, 1900.0, 0.0, -1.0);
    bot_mission_init(m, 42);
    if (rule) { m->vm.bal_v0 = 12.0; m->vm.bal_v1 = 20.0; m->vm.bal_lever_hi = 0.22; }
    w = new_world(m, 4200u, 600.0);
    w->balance = 1;
    w->tip_v0 = 14.0; w->tip_v1 = 21.0; w->tip_hi = 0.25;
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = 900.0; w->base[0].pos.z = 1850.0; w->base[0].pos.y = 0.0;
    w->base[0].radius = 20.0; w->base[0].owner = -1;
    sim_add(w, 0, 0, ST_SCOUT, SIM_CTL_BOT, P(1), 0.0, 0.0, 0.0);
    *warn_ticks = 0;
    for (t = 0; t < 20 * 200; t++) {
        sim_step(w);
        if (w->vt[0].bal_load >= 10) (*warn_ticks)++;
        if (getenv("S42_TRACE") && t % 20 == 0)
            printf("    R%d t=%3d pos=(%.0f,%.0f) gier=%.2f v=%.1f last=%d sturz=%d\n", rule, t / 20, w->vt[0].x, w->vt[0].z, w->vt[0].yaw,
                   w->vt[0].speed, w->vt[0].bal_load, w->vt[0].falls);
        if (w->vt[0].z > 1800.0 && w->vt[0].x > 850.0) { arrive = t; break; }
    }
    *falls = w->vt[0].falls;
    free(w);
    free(m);
    return arrive;
}

static void s42_balance(void)
{
    int f0, f1, w0, w1, a0 = s42_run(0, &f0, &w0), a1 = s42_run(1, &f1, &w1);
    printf("  S42 Gleichgewicht (2 x 90 Grad, 200 m breit, 31 m/s): ohne Regel Ziel %.1f s, Stuerze %d, Lampe %.1f s; mit Regel Ziel %.1f s, "
           "Stuerze %d, Lampe %.1f s\n", a0 * 0.05, f0, w0 * 0.05, a1 * 0.05, f1, w1 * 0.05);
    CHECK(f0 >= 1, "S42 Kippmodell wirkt nicht (ohne Regel %d Stuerze)", f0);
    CHECK(f1 == 0 && a1 >= 0 && (a0 < 0 || a1 < a0), "S42 Gleichgewichtsregel: %d Stuerze, Ziel %.1f s (ohne %.1f s)", f1, a1 * 0.05, a0 * 0.05);
}

/* ------------------------------------------------------------------ W702 Szenario 43: Neustart-Basis (STANDBY) */
static void s43_respawn_base(void)
{
    /* LOC_RESPAWN §4.3: eigene Basis nahe der Mitte der Front-Achse, nicht die gerade eroberte; Rekrut nimmt den Zeiger (-1).
     * Eigene Basen z = 0 / 1000 / 2000 (die vorderste wird gerade erobert) / 1500 seitlich x = 1500, Gegner z = 4000:
     * Achse eigene Mitte (375, 1125) -> (0, 4000), Mitte (188, 2563) -> erwartet z = 2000 waere am naechsten, ist aber umkaempft,
     * danach (1500, 1500) gegen (0, 1000): (0, 1000) liegt naeher. */
    bot_map *m = new_map();
    bot_world w;
    bot_state s;
    int a, b2, r;
    bot_mission_init(m, 43);
    memset(&w, 0, sizeof w);
    memset(&s, 0, sizeof s);
    w.valid = BOT_W_BASES;
    w.n_bases = 5;
    w.base[0].pos.z = 0.0;    w.base[0].owner = 0;
    w.base[1].pos.z = 1000.0; w.base[1].owner = 0;
    w.base[2].pos.z = 2000.0; w.base[2].owner = 0; w.base[2].cap_enemy = 120;
    w.base[3].pos.x = 1500.0; w.base[3].pos.z = 1500.0; w.base[3].owner = 0;
    w.base[4].pos.z = 4000.0; w.base[4].owner = 1;
    s.side = 0;
    s.prof = *P(1);
    a = bot_respawn_base(&s, &w, m);
    w.base[2].cap_enemy = 0;
    b2 = bot_respawn_base(&s, &w, m);
    s.prof = *P(0);
    r = bot_respawn_base(&s, &w, m);
    printf("  S43 Neustart-Basis: Wahl %d (vorderste umkaempft), %d (frei), Rekrut %d\n", a, b2, r);
    CHECK(a == 1 && b2 == 2 && r == -1, "S43 Neustart-Basis: %d/%d/%d statt 1/2/-1", a, b2, r);
    free(m);
}
