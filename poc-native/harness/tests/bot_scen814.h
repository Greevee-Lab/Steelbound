/* bot_scen814.h - W814 BOT-MARCH: S76 Anfahrt - Zugpruefung der Gaenge (BOT_F_GEARPULL, bot_pilot.c stage_gear) und Bogen mit Tempo (BOT_F_MARCHARC,
 * bot_nav.c bot_arc_look/corner_cap, bot_pilot.c Gleichgewicht). Ersatzwelt mit dem LoC-Gangmodell (Spitze je Gang 0,14/0,27/0,45/0,60/1,0 x v_max),
 * gear_lug 3 (wie im Spiel kriecht ein zu hoch gewaehlter Gang auf seinem Tempo, ohne viel zu verlieren), Gang-Rhythmus und Kosten je Gangwechsel (W734),
 * Kippmodell wie S42. A-E Zugpruefung, F/G Bogen, D Dosierung je Stufe. */
#include "bot/bot_internal.h" /* bot_ctx, bot_pull_level (Dosierung S76D) */

/* Marsch geradeaus (Ziel 3000 m voraus, eben bzw. Rampe): Weg in secs, Ticks unter 0,3 x echter Spitze im 4./5. Gang (Kriechen), Zugpruefungen,
 * zurueckgenommen, Satz-Hash. vscale: echte Spitze = Schaetzung x vscale (W734 S61C); snap_at > 0: Rueckspielen ab diesem Tick (Hash gleich). */
typedef struct { double dist; int crawl, g5; uint32_t pull_n, pull_back, hash; } s76_run;

static s76_run s76_march(const bot_profile *prof, double vscale, double ramp, int secs, int snap_at)
{
    bot_map *m = new_map();
    sim_world *w, *snap = NULL;
    s76_run r;
    int t, i, j;
    double z0, vtop;
    memset(&r, 0, sizeof r);
    if (ramp != 0.0)
        for (j = 0; j < m->hh; j++)
            for (i = 0; i < m->hw; i++) m->height[j * m->hw + i] = (float)(ramp * (j * m->h_cell));
    s60_loc_gears(m, BOT_LOC_G5_UP, BOT_LOC_G5_DOWN);
    m->vm.gear_stage = 1;
    bot_mission_init(m, 61);
    w = new_world(m, 7610u, 600.0);
    w->gear_lug = 3;
    w->vtop_scale = vscale;
    w->gait = 1;
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = 0.0; w->base[0].pos.z = 1500.0; w->base[0].pos.y = 0.0;
    w->base[0].radius = 40.0; w->base[0].owner = -1;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 0.0, -1500.0, 0.0);
    z0 = w->vt[0].z;
    vtop = m->vt[ST_MEDIUM].v_max * vscale;
    for (t = 0; t < 20 * secs; t++) {
        int gear;
        if (snap_at > 0 && t == snap_at) { snap = (sim_world *)malloc(sizeof *w); memcpy(snap, w, sizeof *w); }
        sim_step(w);
        if (w->bot[0].start_phase != 8 || w->vt[0].cmd.b[7] == 0) continue;
        gear = bot_cmd_gear(&w->vt[0].cmd);
        if (gear == 5) r.g5++;
        if ((gear == 4 && w->vt[0].speed < 0.45 * vtop) || (gear == 5 && w->vt[0].speed < 0.3 * m->vt[ST_MEDIUM].v_max)) r.crawl++; /* unter der Zugschwelle (gear_lug 3) */
    }
    r.dist = w->vt[0].z - z0;
    r.pull_n = w->bot[0].ctr.ap_pull_n;
    r.pull_back = w->bot[0].ctr.ap_pull_back;
    r.hash = w->hash;
    if (snap) {
        memcpy(w, snap, sizeof *w);
        for (t = snap_at; t < 20 * secs; t++) sim_step(w);
        if (w->hash != r.hash) r.hash ^= 0xDEADu;
        free(snap);
    }
    free(w);
    free(m);
    return r;
}

/* Bogen auf der Anfahrt (BOT_F_MARCHARC): offenes Feld mit Hindernisraster (im Spiel immer), Gleichgewicht und Kippmodell wie S42 (LoC-Werte 12/20/0,22,
 * Kippen ab 14 m/s), LoC-Gangmodell mit Schaltfolge (gear_lug 1: der 5. Gang zieht unter 0,3 x v_max nicht), schneller VT (echte Spitze 46 m/s).
 * Nach 40 s springt das Marschziel (Basis) um ang rad zur Seite, dist m voraus (wie ein springendes Anfahrtziel im Spiel). Ziel erreicht (Tick),
 * Stuerze, kleinstes Tempo in den 15 s nach dem Sprung, Bremsfaelle/Bogen mit Tempo; snap_at > 0: Rueckspielen ab diesem Tick (Hash gleich). */
typedef struct { int arrive, falls; double vmin; uint32_t arc_n, arc_keep, hash; } s76_arc;

static s76_arc s76_arc_run(const bot_profile *prof, double ang, double dist, int snap_at)
{
    bot_map *m = new_map();
    sim_world *w, *snap = NULL;
    s76_arc r;
    int t;
    double gx = 0.0, gz = 0.0;
    memset(&r, 0, sizeof r);
    r.arrive = -1;
    r.vmin = 1e9;
    s60_loc_gears(m, BOT_LOC_G5_UP, BOT_LOC_G5_DOWN);
    m->vm.gear_stage = 1;
    m->vm.bal_v0 = 12.0; m->vm.bal_v1 = 20.0; m->vm.bal_lever_hi = 0.22;
    sim_occ_from_buildings(m); /* leeres Raster: offenes Feld, Hindernisbild bekannt (im Spiel immer) */
    bot_mission_init(m, 61);
    w = new_world(m, 7620u, 600.0);
    w->gear_lug = 1;
    w->vtop_scale = 1.5; /* echte Spitze ueber der Schaetzung wie VT 0/18 im Spiel (W732: 1,15-1,44 x) */
    w->balance = 1;
    w->tip_v0 = 14.0; w->tip_v1 = 21.0; w->tip_hi = 0.25;
    w->mode = BOT_MODE_CONQUEST;
    w->n_bases = 1;
    w->base[0].pos.x = 0.0; w->base[0].pos.z = 1900.0; w->base[0].pos.y = 0.0;
    w->base[0].radius = 30.0; w->base[0].owner = -1;
    sim_add(w, 0, 0, ST_SCOUT, SIM_CTL_BOT, prof, 0.0, -1900.0, 0.0);
    for (t = 0; t < 20 * 150; t++) {
        if (snap_at > 0 && t == snap_at) { snap = (sim_world *)malloc(sizeof *w); memcpy(snap, w, sizeof *w); }
        if (t == 20 * 40) {
            gx = w->vt[0].x + bot_sin(ang) * dist;
            gz = w->vt[0].z + bot_cos(ang) * dist;
            w->base[0].pos.x = gx; w->base[0].pos.z = gz;
        }
        sim_step(w);
        if (t >= 20 * 40 && t < 20 * 55 && w->vt[0].speed < r.vmin) r.vmin = w->vt[0].speed;
        if (t >= 20 * 40 && r.arrive < 0 && sqrt((w->vt[0].x - gx) * (w->vt[0].x - gx) + (w->vt[0].z - gz) * (w->vt[0].z - gz)) < 60.0) r.arrive = t;
    }
    r.falls = w->vt[0].falls;
    r.arc_n = w->bot[0].ctr.ap_arc_n;
    r.arc_keep = w->bot[0].ctr.ap_arc_keep;
    r.hash = w->hash;
    if (snap) {
        memcpy(w, snap, sizeof *w);
        for (t = snap_at; t < 20 * 150; t++) {
            if (t == 20 * 40) { w->base[0].pos.x = gx; w->base[0].pos.z = gz; }
            sim_step(w);
        }
        if (w->hash != r.hash) r.hash ^= 0xDEADu;
        free(snap);
    }
    free(w);
    free(m);
    return r;
}

static void s76_march_pull(void)
{
    static const char *nm[4] = { "Rekrut", "Veteran", "Ass", "Godlike" };
    static const double vs[3] = { 0.55, 0.8, 1.0 };
    int p, k;
    s76_run ref, d1, d2;
    memset(&ref, 0, sizeof ref);
    /* A. Toter Bereich wie VT 5/14/23 im Spiel (der 4. zieht erst ab der Spitze des 3., ein kriechender Gang haelt sein Tempo): Spitze 0,55 x
     *    Schaetzung - der 3. ist ausgefahren -> 4., der 4. kriecht unter der Rueckschalt- und unter der "ausgefahren"-Schwelle des 5.; Spitze 0,8 x
     *    (W734 S61C) - der 5. kommt zu frueh und kriecht. Ohne Merkmal bleibt er dort, mit Merkmal zurueck (der kleinere Gang zieht bis zu seiner
     *    Spitze), Wiederholung erst 2 m/s schneller. B. Gegenprobe: zieht jeder Gang (Spitze wie geschaetzt, W734 S61B), aendert die Pruefung
     *    nichts (Weg gleich, keine Ruecknahme). */
    for (k = 0; k < 3; k++)
        for (p = 1; p < 4; p++) {
            bot_profile on = *P(p), off = *P(p);
            s76_run a, b;
            on.feat |= BOT_F_GEARPULL;
            off.feat &= ~BOT_F_GEARPULL;
            a = s76_march(&on, vs[k], 0.0, 90, 0);
            b = s76_march(&off, vs[k], 0.0, 90, 0);
            if (k == 0 && p == 3) ref = a;
            printf("  S76%c %s Marsch eben (Spitze %.2f x Schaetzung): mit Merkmal %.0f m in 90 s (Kriechen 4./5. Gang %d Ticks, 5. Gang %d, Pruefungen %u, zurueck %u) - ohne %.0f m (Kriechen %d, 5. Gang %d)\n",
                   k == 2 ? 'B' : 'A', nm[p], vs[k], a.dist, a.crawl, a.g5, a.pull_n, a.pull_back, b.dist, b.crawl, b.g5);
            if (k < 2 && p >= 2)
                CHECK(a.dist > 1.1 * b.dist && a.crawl * 4 < b.crawl && a.pull_back >= 1, "S76A %s toter Bereich (Spitze %.2f): mit %.0f m (Kriechen %d) gegen ohne %.0f m (%d)",
                      nm[p], vs[k], a.dist, a.crawl, b.dist, b.crawl);
            else if (k == 0) /* Veteran prueft nur den 5. Gang (grob): der kriechende 4. bleibt wie ohne */
                CHECK(a.hash == b.hash, "S76A Veteran grob (nur 5. Gang): wie ohne (%08X / %08X)", a.hash, b.hash);
            else if (k == 1)
                CHECK(a.dist >= b.dist, "S76A Veteran (Spitze 0,8): nicht langsamer (%.0f / %.0f m)", a.dist, b.dist);
            else
                CHECK(a.pull_back == 0 && fabs(a.dist - b.dist) < 1.0, "S76B %s Gang zieht (Spitze %.2f): keine Ruecknahme (%u), Weg %.0f / %.0f m",
                      nm[p], vs[k], a.pull_back, a.dist, b.dist);
        }
    {
        bot_profile on = *P(0), off = *P(0);
        s76_run a, b;
        on.feat |= BOT_F_GEARPULL;
        off.feat &= ~BOT_F_GEARPULL;
        a = s76_march(&on, 0.55, 0.0, 90, 0);
        b = s76_march(&off, 0.55, 0.0, 90, 0);
        printf("  S76C Rekrut (hoechstens 3. Gang): mit Merkmal %.0f m, ohne %.0f m, Satz-Hash %08X / %08X\n", a.dist, b.dist, a.hash, b.hash);
        CHECK(a.hash == b.hash && a.pull_n == 0, "S76C Rekrut unveraendert (%08X / %08X, %u Pruefungen)", a.hash, b.hash, a.pull_n);
    }
    /* F. Bogen auf der Anfahrt: das Marschziel springt um 0,55 / 0,6 rad (1500 m voraus) bzw. 0,5 rad nah (350 m: der Bogen erreicht den Lenkpunkt nicht ->
     *    wie bisher). Mit Merkmal bleibt Tempo im Bogen, das Ziel ist frueher erreicht, kein Sturz. G. Rekrut unveraendert (bitgleich). */
    {
        static const double an[3] = { 0.55, 0.6, 0.5 }, nr[3] = { 1500.0, 1500.0, 350.0 };
        for (k = 0; k < 3; k++)
            for (p = 0; p < 4; p++) {
                bot_profile on = *P(p), off = *P(p);
                s76_arc a, b;
                on.feat |= BOT_F_MARCHARC;
                off.feat &= ~BOT_F_MARCHARC;
                a = s76_arc_run(&on, an[k], nr[k], 0);
                b = s76_arc_run(&off, an[k], nr[k], 0);
                printf("  S76%c %s Marschziel springt %.2f rad, %.0f m: mit Merkmal Ziel nach %.1f s, kleinstes Tempo %.1f m/s, Stuerze %d, Bogen %u von %u - ohne %.1f s, %.1f m/s, %d\n",
                       p ? 'F' : 'G', nm[p], an[k], nr[k], a.arrive * 0.05, a.vmin, a.falls, a.arc_keep, a.arc_n, b.arrive * 0.05, b.vmin, b.falls);
                if (p == 0)
                    CHECK(a.hash == b.hash && a.arc_n == 0, "S76G Rekrut unveraendert (%08X / %08X)", a.hash, b.hash);
                else if (k < 2)
                    CHECK(a.arrive > 0 && a.falls == 0 && a.arc_keep > 0 && a.arrive <= b.arrive && a.vmin > b.vmin + 3.0, "S76F %s Bogen %.2f rad: %d / %d Ticks, Stuerze %d, Tempo %.1f / %.1f",
                          nm[p], an[k], a.arrive, b.arrive, a.falls, a.vmin, b.vmin);
                else
                    CHECK(a.arrive > 0 && a.falls == 0 && a.arrive <= b.arrive + 20, "S76F %s nah: %d / %d Ticks, Stuerze %d", nm[p], a.arrive, b.arrive, a.falls);
            }
        {
            bot_profile on = *P(3);
            s76_arc d0, d3;
            on.feat |= BOT_F_MARCHARC;
            d0 = s76_arc_run(&on, 0.55, 1500.0, 0);
            d3 = s76_arc_run(&on, 0.55, 1500.0, 20 * 30);
            printf("  S76F Determinismus Bogen: Satz-Hash %08X / %08X (Rueckspielen ab 30 s)\n", d0.hash, d3.hash);
            CHECK(d0.hash == d3.hash, "S76F Determinismus/Schnappschuss Bogen %08X / %08X", d0.hash, d3.hash);
        }
    }
    /* E. Determinismus: zweiter Lauf gleich, Rueckspielen ab Schnappschuss (vor bzw. waehrend des Kriechens/der Pruefung) gleich */
    {
        bot_profile on = *P(3);
        on.feat |= BOT_F_GEARPULL;
        d1 = s76_march(&on, 0.55, 0.0, 90, 20 * 10);
        d2 = s76_march(&on, 0.55, 0.0, 90, 20 * 30);
        printf("  S76E Determinismus: Satz-Hash %08X / %08X / %08X (Lauf, Rueckspielen ab 10 s, ab 30 s)\n", ref.hash, d1.hash, d2.hash);
        CHECK(d1.hash == ref.hash && d2.hash == ref.hash, "S76E Determinismus/Schnappschuss %08X / %08X / %08X", ref.hash, d1.hash, d2.hash);
    }
    {
        bot_map *m = new_map();
        bot_own own;
        memset(&own, 0, sizeof own);
        for (k = 0; k < BOT_WSLOTS; k++) own.slot[k].weapon = BOT_NONE;
        for (p = 0; p < 4; p++) {
            bot_profile on = *P(p);
            bot_ctx c;
            bot_state st;
            int l0, l1, l2, l3;
            on.feat |= BOT_F_GEARPULL;
            memset(&c, 0, sizeof c);
            memset(&st, 0, sizeof st);
            st.prof = on;
            c.s = &st;
            c.m = m;
            c.own = &own;
            l0 = bot_pull_level(&c);                 /* kein Ziel */
            c.has_target = 1;
            c.tdist = 1000.0;
            l1 = bot_pull_level(&c);                 /* Ziel 1000 m, ohne Direktwaffe gilt 400 m Reichweite: Anfahrt */
            c.tdist = 500.0;
            l2 = bot_pull_level(&c);                 /* Ziel in 1,3 x Reichweite: Gefecht */
            st.prof = *P(p);
            st.prof.feat &= ~BOT_F_GEARPULL;
            c.has_target = 0;
            l3 = bot_pull_level(&c);                 /* ohne Merkmal */
            printf("  S76D %s: kleinster gepruefter Gang ohne Ziel %d, Ziel 1000 m %d, Ziel 500 m %d, ohne Merkmal %d\n", nm[p], l0, l1, l2, l3);
            CHECK(l0 == (p == 0 ? 0 : p == 1 ? 5 : 3) && l1 == l0 && l2 == 0 && l3 == 0, "S76D Dosierung %s: %d/%d/%d/%d", nm[p], l0, l1, l2, l3);
        }
        free(m);
    }
}
