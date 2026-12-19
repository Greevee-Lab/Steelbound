/* bot_scen893.h - W893 BOT-CQ-BASES: Conquest um die Basen (S80, Ersatzwelt mit Einnahmemodell wie FUN_0002BB20, sim_cq_setup).
 * Karte: zwei eigene Basen im Sueden, zwei gegnerische im Norden (Radius 100 m, Wert je Fall), Bots starten an der eigenen Hauptbasis.
 *  A. Einnahme: drei Bots (Veteran), Gegner untaetig und unverwundbar in der Nordostecke - ein Einnehmer faehrt in den Radius einer
 *     gegnerischen Basis und bleibt bis zur Einnahme (600 Ticks); der Wert wandert aus der gegnerischen in die eigene Kasse. Gegenprobe ohne
 *     BOT_F_CQ (Stand W891: Basis im Vorbeifahren, "besucht" ab 1,2 x Radius - weiter zur naechsten): keine Einnahme.
 *  B. Halten: ein Gegner (unverwundbar, ohne Waffen) faehrt langsam in eine eigene Basis - ein Verteidiger stellt sich in den Radius (umkaempft:
 *     neutral, Fortschritt des Gegners 0), der Gegner nimmt nicht ein; die Kasse behaelt den Wert. Ohne BOT_F_CQ nur Auskunft: die alten Bots jagen
 *     den sichtbaren Gegner und geraten dabei ebenfalls in den Radius.
 *  C. Zielwahl nach Wert: zwei gegnerische Basen gleich weit, Werte 20 und 80 - die erste Einnahme ist die wertvolle; der Einnehmer wechselt
 *     sein Ziel vor der ersten Einnahme nicht (kein Pendeln, vgl. W891 S79B).
 *  D. Stufen: Rekrut nur ein Einnehmer; Veteran Einnehmer + 2 Begleiter; Ass kurz vor Schluss im Rueckstand alle auf die Zielbasis, mit Vorsprung
 *     nur der Einnehmer (halten).
 *  E. Determinismus: zwei Laeufe von A mit gleichem Seed - Satz-Hash gleich.
 *  F. Zielwahl nach Weg: die nach Luftlinie naehere gegnerische Basis liegt hinter einem Fluss (Wasser 4 m tief, befahrbar, aber teuer; Umweg
 *     ueber das Ostufer) - der Einnehmer nimmt die nach dem Distanzfeld des Navigators naehere (Labor c2 M02: Einnehmer 150 s im Wasser). */
#pragma once
#include "bot/bot_internal.h"

typedef struct {
    uint32_t hash;
    int takes0, takes1, pts0, pts1, first_base, flips, def_t, in_t, eprog;
    int64_t first0;
    int role_t[BOT_CQ_N];
} s80_res;

/* Basen: 0 eigene Hauptbasis (0,-1500), 1 eigene (-1200,-1300), 2 gegnerische (-1000,1200), 3 gegnerische (1000,1200) */
static void s80_bases(sim_world *w, int v2, int v3)
{
    static const double bx[4] = { 0.0, -1200.0, -1000.0, 1000.0 }, bz[4] = { -1500.0, -1300.0, 1200.0, 1200.0 };
    int i;
    w->n_bases = 4;
    for (i = 0; i < 4; i++) {
        memset(&w->base[i], 0, sizeof w->base[i]);
        w->base[i].pos.x = bx[i];
        w->base[i].pos.z = bz[i];
        w->base[i].owner = i < 2 ? 0 : 1;
        w->base[i].value = i == 2 ? v2 : i == 3 ? v3 : 50;
    }
    sim_cq_setup(w, 100.0, 300);
}

static void s80_roles(const sim_world *w, int n, s80_res *r)
{
    int i;
    for (i = 0; i < n; i++)
        if (w->vt[i].alive && w->bot[i].cq_role >= 0 && w->bot[i].cq_role < BOT_CQ_N) r->role_t[w->bot[i].cq_role]++;
}

/* A/C: n Bots Stufe lvl an der Hauptbasis, Gegner untaetig (Nordostecke); Werte der gegnerischen Basen v2/v3 */
static s80_res s80_take(int lvl, uint32_t feat_off, int ticks, int v2, int v3)
{
    bot_map *m = new_map();
    sim_world *w;
    s80_res r;
    bot_profile pr = *P(lvl);
    int i, t, tgt0 = 0;
    memset(&r, 0, sizeof r);
    r.first0 = -1;
    r.first_base = -1;
    pr.feat &= ~feat_off;
    bot_mission_init(m, 80);
    w = new_world(m, 8001u, 900.0);
    s80_bases(w, v2, v3);
    for (i = 0; i < 3; i++) {
        sim_add(w, i, 0, ST_MEDIUM, SIM_CTL_BOT, &pr, -60.0 + 60.0 * i, -1400.0, 0.0);
        sim_loadout(w, i, SW_CANNON, SW_MG, -1, -1);
    }
    for (i = 5; i < 7; i++) {
        sim_add(w, i, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), 1850.0 + 60.0 * (i - 5), 1900.0, BOT_PI);
        w->vt[i].hp = w->vt[i].hp_max = 1e9;
        w->vt[i].slot[0].mag = w->vt[i].slot[0].reserve = 0;
    }
    for (t = 0; t < ticks; t++) {
        sim_step(w);
        s80_roles(w, 3, &r);
        for (i = 0; i < 3 && r.first0 < 0; i++) /* Zielwechsel des Einnehmers vor der ersten Einnahme */
            if (w->bot[i].cq_role == BOT_CQ_TAKE) {
                if (tgt0 && w->bot[i].cq_tgt != tgt0) r.flips++;
                tgt0 = w->bot[i].cq_tgt;
            }
        if (r.first0 < 0 && w->cq_first[0] >= 0) {
            r.first0 = w->cq_first[0];
            for (i = 0; i < 4; i++) if (w->cq_btakes[i][0]) r.first_base = i;
        }
    }
    r.hash = w->hash;
    r.takes0 = w->cq_takes[0];
    r.takes1 = w->cq_takes[1];
    r.pts0 = w->cq_pts[0];
    r.pts1 = w->cq_pts[1];
    free(w);
    free(m);
    return r;
}

/* B: ein Gegner (Platz 5) faehrt mit 4 m/s von Norden durch die eigene Basis 1 (im Radius ~50 s); drei Bots an der Hauptbasis */
static s80_res s80_hold(int lvl, uint32_t feat_off, int ticks)
{
    bot_map *m = new_map();
    sim_world *w;
    s80_res r;
    bot_profile pr = *P(lvl);
    int i, t;
    memset(&r, 0, sizeof r);
    r.first0 = -1;
    pr.feat &= ~feat_off;
    bot_mission_init(m, 80);
    w = new_world(m, 8002u, 900.0);
    s80_bases(w, 50, 50);
    for (i = 0; i < 3; i++) {
        sim_add(w, i, 0, ST_MEDIUM, SIM_CTL_BOT, &pr, -60.0 + 60.0 * i, -1400.0, 0.0);
        sim_loadout(w, i, SW_CANNON, SW_MG, -1, -1);
    }
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_LINE, P(1), -1200.0, -700.0, BOT_PI);
    w->vt[5].script_speed = 4.0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    for (t = 0; t < ticks; t++) {
        sim_step(w);
        s80_roles(w, 3, &r);
        for (i = 0; i < 3; i++)
            if (w->cq_prog[1][i] > 0 && w->bot[i].cq_role == BOT_CQ_DEFEND) { r.def_t++; break; }
        for (i = 0; i < 3; i++)
            if (w->cq_prog[1][i] > 0) { r.in_t++; break; }
        if (w->cq_prog[1][5] > r.eprog) r.eprog = w->cq_prog[1][5];
    }
    r.hash = w->hash;
    r.takes0 = w->cq_takes[0];
    r.takes1 = w->cq_takes[1];
    r.pts0 = w->cq_pts[0];
    r.pts1 = w->cq_pts[1];
    free(w);
    free(m);
    return r;
}

/* D: Rollen nach wenigen Ticks (n Bots Stufe lvl an der Hauptbasis; Kassen, Restzeit) */
static void s80_assign(int lvl, int n, int pts0, int pts1, double tl, int out[BOT_CQ_N])
{
    bot_map *m = new_map();
    sim_world *w;
    int i, t;
    bot_mission_init(m, 80);
    w = new_world(m, 8003u, tl);
    s80_bases(w, 50, 50);
    w->cq_pts[0] = pts0;
    w->cq_pts[1] = pts1;
    for (i = 0; i < n; i++) {
        sim_add(w, i, 0, ST_MEDIUM, SIM_CTL_BOT, P(lvl), -100.0 + 50.0 * i, -1400.0, 0.0);
        sim_loadout(w, i, SW_CANNON, -1, -1, -1);
    }
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), 1900.0, 1900.0, BOT_PI);
    for (t = 0; t < 40; t++) sim_step(w);
    for (i = 0; i < BOT_CQ_N; i++) out[i] = 0;
    for (i = 0; i < n; i++) out[w->bot[i].cq_role]++;
    free(w);
    free(m);
}

/* F: Rolle/Ziel des Einnehmers nach 40 Ticks, Basen als Kartenziele (Distanzfeld); river = Wasserband z 0 von x -2000 bis +300 */
static int s80_path(int river)
{
    static const double bx[4] = { 0.0, -1200.0, -1000.0, 1150.0 }, bz[4] = { -1500.0, -1300.0, 1200.0, 1300.0 };
    bot_map *m = new_map();
    sim_world *w;
    int i, t, tgt = 0;
    double x;
    if (river)
        for (x = -2000.0; x <= 300.0; x += 150.0) sim_map_lake(m, x, 0.0, 260.0, 4.5);
    m->n_goals = 4;
    for (i = 0; i < 4; i++) {
        m->goal[i].x = bx[i]; m->goal[i].z = bz[i]; m->goal[i].y = 0.0;
        m->goal_kind[i] = BOT_GOAL_BASE;
        m->goal_side[i] = -1;
    }
    m->valid |= BOT_M_GOALS;
    bot_mission_init(m, 80);
    w = new_world(m, 8004u, 900.0);
    s80_bases(w, 50, 50);
    for (i = 0; i < 4; i++) { w->base[i].pos.x = bx[i]; w->base[i].pos.z = bz[i]; }
    for (i = 0; i < 3; i++) {
        sim_add(w, i, 0, ST_MEDIUM, SIM_CTL_BOT, P(BOT_PROFILE_VETERAN), -60.0 + 60.0 * i, -1400.0, 0.0);
        sim_loadout(w, i, SW_CANNON, -1, -1, -1);
    }
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), 1900.0, 1900.0, BOT_PI);
    for (t = 0; t < 40; t++) sim_step(w);
    for (i = 0; i < 3; i++)
        if (w->bot[i].cq_role == BOT_CQ_TAKE) tgt = w->bot[i].cq_tgt - 1;
    free(w);
    free(m);
    return tgt;
}

static void s80_cq(void)
{
    s80_res a = s80_take(BOT_PROFILE_VETERAN, 0, 9000, 50, 50), a2 = s80_take(BOT_PROFILE_VETERAN, 0, 9000, 50, 50);
    s80_res a0 = s80_take(BOT_PROFILE_VETERAN, BOT_F_CQ, 9000, 50, 50);
    s80_res b = s80_hold(BOT_PROFILE_VETERAN, 0, 5000), b0 = s80_hold(BOT_PROFILE_VETERAN, BOT_F_CQ, 5000);
    s80_res c = s80_take(BOT_PROFILE_VETERAN, 0, 6000, 20, 80), c2 = s80_take(BOT_PROFILE_VETERAN, 0, 6000, 80, 20);
    int rk[BOT_CQ_N], vt[BOT_CQ_N], ab[BOT_CQ_N], aa[BOT_CQ_N];
    printf("  S80A Einnahme: Einnahmen %d (erste nach %.1f s), Kasse %d/%d, Rollen-Takte ein/begl/vert %d/%d/%d; ohne BOT_F_CQ Einnahmen %d, Kasse %d/%d\n",
           a.takes0, a.first0 * BOT_TICK_S, a.pts0, a.pts1, a.role_t[BOT_CQ_TAKE], a.role_t[BOT_CQ_ESCORT], a.role_t[BOT_CQ_DEFEND], a0.takes0,
           a0.pts0, a0.pts1);
    CHECK(a.takes0 >= 1 && a.pts0 > 300 && a.pts1 < 300, "S80A Einnehmer nimmt eine gegnerische Basis ein, Wert wandert (Einnahmen %d, Kasse %d/%d)",
          a.takes0, a.pts0, a.pts1);
    CHECK(a0.takes0 == 0, "S80A Gegenprobe ohne BOT_F_CQ: keine Einnahme (%d)", a0.takes0);
    printf("  S80B Halten: Gegner-Einnahmen %d, Kasse %d/%d, Verteidiger im Radius %.1f s, Fortschritt Gegner max %d; ohne BOT_F_CQ Gegner-Einnahmen %d, Kasse %d/%d, "
           "eigene im Radius %.1f s, Fortschritt Gegner max %d\n", b.takes1,
           b.pts0, b.pts1, b.def_t * BOT_TICK_S, b.eprog, b0.takes1, b0.pts0, b0.pts1, b0.in_t * BOT_TICK_S, b0.eprog);
    CHECK(b.takes1 == 0 && b.pts0 >= 300 && b.def_t > 0, "S80B Verteidiger haelt die eigene Basis (Gegner-Einnahmen %d, im Radius %d Ticks)", b.takes1,
          b.def_t);
    CHECK(b.eprog < 600, "S80B Fortschritt des Gegners bleibt unter 600 (%d)", b.eprog);
    /* Gegenprobe ohne BOT_F_CQ nur zur Auskunft: die alten Bots jagen den sichtbaren Gegner und geraten dabei selbst in den Radius (haelt auch) */
    printf("  S80C Zielwahl nach Wert: Werte 20/80 -> erste Einnahme Basis %d nach %.1f s, Zielwechsel %d; Werte 80/20 -> Basis %d, Zielwechsel %d\n",
           c.first_base, c.first0 * BOT_TICK_S, c.flips, c2.first_base, c2.flips);
    CHECK(c.first_base == 3 && c2.first_base == 2, "S80C erste Einnahme ist die wertvolle Basis (%d, %d)", c.first_base, c2.first_base);
    CHECK(c.flips == 0 && c2.flips == 0, "S80C Einnehmer haelt sein Ziel (%d/%d Wechsel)", c.flips, c2.flips);
    s80_assign(BOT_PROFILE_RECRUIT, 5, 300, 300, 600.0, rk);
    s80_assign(BOT_PROFILE_VETERAN, 5, 300, 300, 600.0, vt);
    s80_assign(BOT_PROFILE_ACE, 5, 100, 300, 100.0, ab);
    s80_assign(BOT_PROFILE_ACE, 5, 300, 100, 100.0, aa);
    printf("  S80D Rollen ein/begl/vert/frei: Rekrut %d/%d/%d/%d, Veteran %d/%d/%d/%d, Ass Rueckstand spaet %d/%d/%d/%d, Ass Vorsprung spaet %d/%d/%d/%d\n",
           rk[BOT_CQ_TAKE], rk[BOT_CQ_ESCORT], rk[BOT_CQ_DEFEND], rk[BOT_CQ_NONE], vt[BOT_CQ_TAKE], vt[BOT_CQ_ESCORT], vt[BOT_CQ_DEFEND], vt[BOT_CQ_NONE],
           ab[BOT_CQ_TAKE], ab[BOT_CQ_ESCORT], ab[BOT_CQ_DEFEND], ab[BOT_CQ_NONE], aa[BOT_CQ_TAKE], aa[BOT_CQ_ESCORT], aa[BOT_CQ_DEFEND], aa[BOT_CQ_NONE]);
    CHECK(rk[BOT_CQ_TAKE] == 1 && rk[BOT_CQ_ESCORT] == 0 && rk[BOT_CQ_DEFEND] == 0, "S80D Rekrut: nur ein Einnehmer");
    CHECK(vt[BOT_CQ_TAKE] == 1 && vt[BOT_CQ_ESCORT] == 2, "S80D Veteran: Einnehmer + 2 Begleiter");
    CHECK(ab[BOT_CQ_TAKE] == 1 && ab[BOT_CQ_ESCORT] == 4 && aa[BOT_CQ_TAKE] == 1 && aa[BOT_CQ_ESCORT] == 0,
          "S80D Ass nach Kasse und Restzeit (Rueckstand alle auf die Basis, Vorsprung halten)");
    {
        int f0 = s80_path(0), f1 = s80_path(1);
        printf("  S80F Zielwahl nach Weg: ohne Fluss Ziel Basis %d (Luftlinie naeher: 2), mit Fluss vor Basis 2 Ziel Basis %d\n", f0, f1);
        CHECK(f0 == 2 && f1 == 3, "S80F Einnehmer waehlt nach Weg (ohne Fluss %d, mit Fluss %d)", f0, f1);
    }
    printf("  S80E Determinismus: Satz-Hash %08X / %08X\n", a.hash, a2.hash);
    CHECK(a.hash == a2.hash && a.takes0 == a2.takes0, "S80E zwei Laeufe gleich");
}
