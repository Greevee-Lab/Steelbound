/* bot_scen890.h - W890 BOT-CTC (GitHub #264): Capture the Container mit Rollen (S78, Ersatzwelt mit CTC-Modell wie FUN_00017E00).
 *  A. Holen und Werten: drei Bots (Veteran) gegen zwei untaetige Gegner weit ab vom Container - ein Holer nimmt den gegnerischen Container auf und
 *     wertet ihn an der eigenen Basis; Verteidiger bleiben am eigenen Container. Gegenprobe: ohne BOT_F_CTC (alte Regel: Ziel nur ohne Gegner im
 *     Bild, Traeger nie bekannt) keine Wertung.
 *  B. Abfangen: ein Gegner traegt unseren Container auf seinem Heimweg - die Bots fangen ihn ab (Container faellt, keine Wertung); Rolle INTERCEPT.
 *  C. Stufen: Rekrut kennt keine Verteidiger (alle holen); Veteran greift in der Gruppe an (3 Bots: Holer + Begleiter, 1 Verteidiger); Ass im
 *     Rueckstand kurz vor Schluss: alle greifen an (Holer + Begleiter), mit Vorsprung nur der Holer, der Rest verteidigt.
 *  D. Determinismus: zwei Laeufe von A mit gleichem Seed - Satz-Hash gleich.
 *  E. Container im Hindernisraster (kleiner Block am Container, wie im Spiel: der Abtaststrahl trifft das Containerobjekt) - genaue Anfahrt,
 *     der Holer nimmt ihn trotzdem auf (vorher Ankunft am Hindernisrand 45 m, Laufspur v3_C4A3L: Holer blieb 40 m davor stehen).
 *  F. Greifen (W890 BOT-CTC-GRAB): Aufnahme nur mit dem Manipulator wie im Spiel (Betrieb Knopf 23, Armwinkel, Anzeige "greifbar", Fire; Handziel
 *     ~24 m vor dem VT, Modellwerte bewusst neben denen des Bots) - der Holer greift, traegt heim und wertet. Gegenprobe ohne BOT_F_GRAB (Stand vor
 *     dem Greifen: Holer faehrt ueber den Container): keine Aufnahme, keine Wertung. */
#pragma once
#include "bot/bot_internal.h"

#define S78_HOME 1500.0 /* Heimat Seite 0 bei (0, -S78_HOME), Seite 1 bei (0, +S78_HOME) */

typedef struct { uint32_t hash; int caps0, caps1, picks_e0, drops0, stock0, t_cap, t_drop; int role_t[BOT_CTC_N]; } s78_res;

static void s78_roles(const sim_world *w, int n, s78_res *r)
{
    int i;
    for (i = 0; i < n; i++)
        if (w->vt[i].alive && w->bot[i].ctc_role >= 0 && w->bot[i].ctc_role < BOT_CTC_N) r->role_t[w->bot[i].ctc_role]++;
}

/* A: drei Bots Seite 0 an der Heimat, zwei untaetige Gegner (unverwundbar) 1500 m seitlich der gegnerischen Heimat */
static s78_res s78_fetch(int lvl, uint32_t feat_off, int ticks, int blk)
{
    bot_map *m = new_map();
    sim_world *w;
    s78_res r;
    bot_profile pr = *P(lvl);
    int i, t;
    memset(&r, 0, sizeof r);
    r.t_cap = -1;
    pr.feat &= ~feat_off;
    if (blk & 1) { /* E: der gegnerische Container steht im Hindernisraster (Spiel: der Abtaststrahl trifft das Containerobjekt) */
        sim_map_building(m, 0.0, S78_HOME, 6.0, 6.0, 0.0, 6.0); /* Block 12 x 12 m: mindestens eine Rasterzelle belegt */
        sim_occ_from_buildings(m);
    }
    bot_mission_init(m, 78);
    w = new_world(m, 7801u, 600.0);
    for (i = 0; i < 3; i++) {
        sim_add(w, i, 0, ST_MEDIUM, SIM_CTL_BOT, &pr, -60.0 + 60.0 * i, -S78_HOME + 40.0, 0.0);
        sim_loadout(w, i, SW_CANNON, SW_MG, -1, -1);
    }
    for (i = 5; i < 7; i++) {
        sim_add(w, i, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), 1500.0 + 80.0 * (i - 5), S78_HOME, BOT_PI);
        w->vt[i].hp = w->vt[i].hp_max = 1e9;
        w->vt[i].slot[0].mag = w->vt[i].slot[0].reserve = 0;
    }
    if (blk & 1) w->ctc_touch = 16.0; /* Beruehren = Kontakt mit dem Block (6 m + VT-Radius 7 m) */
    if (blk & 2) { /* F: Manipulator-Modell (Handziel etwas anders als das Bot-Modell: der Bot muss suchen) */
        w->ctc_grab = 1;
        w->grab_h0 = 16.5; w->grab_hk = 24.0; w->grab_f0 = 16.0; w->grab_fk = 18.0; w->grab_cy = 4.0;
    }
    sim_ctc_setup(w, 0.0, -S78_HOME, 0.0, S78_HOME, 3);
    for (t = 0; t < ticks; t++) {
        sim_step(w);
        s78_roles(w, 3, &r);
        if (r.t_cap < 0 && w->ctc_caps[0] > 0) r.t_cap = t;
    }
    r.hash = w->hash;
    r.caps0 = w->ctc_caps[0];
    r.caps1 = w->ctc_caps[1];
    r.picks_e0 = w->ctc_picks[1][1];
    r.stock0 = w->ctc_stock[0];
    free(w);
    free(m);
    return r;
}

/* B: Gegner (Platz 5) traegt unseren Container von unserer Heimat Richtung seiner Heimat (12 m/s); drei Bots Seite 0 starten 300 m seitlich */
static s78_res s78_intercept(int lvl, uint32_t feat_off, int ticks)
{
    bot_map *m = new_map();
    sim_world *w;
    s78_res r;
    bot_profile pr = *P(lvl);
    int i, t;
    memset(&r, 0, sizeof r);
    r.t_cap = r.t_drop = -1;
    pr.feat &= ~feat_off;
    bot_mission_init(m, 78);
    w = new_world(m, 7802u, 600.0);
    for (i = 0; i < 3; i++) {
        sim_add(w, i, 0, ST_MEDIUM, SIM_CTL_BOT, &pr, 300.0 + 60.0 * i, -S78_HOME + 200.0, 0.0);
        sim_loadout(w, i, SW_CANNON, SW_MG, -1, -1);
    }
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_LINE, P(1), 0.0, -S78_HOME + 20.0, 0.0);
    w->vt[5].script_speed = 12.0;
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    sim_ctc_setup(w, 0.0, -S78_HOME, 0.0, S78_HOME, 3);
    w->ctc_car[0] = 5; /* er hat ihn schon */
    for (t = 0; t < ticks; t++) {
        sim_step(w);
        s78_roles(w, 3, &r);
        if (r.t_drop < 0 && w->ctc_drops[0] > 0) r.t_drop = t;
        if (r.t_cap < 0 && w->ctc_caps[1] > 0) r.t_cap = t;
    }
    r.hash = w->hash;
    r.caps1 = w->ctc_caps[1];
    r.drops0 = w->ctc_drops[0];
    r.stock0 = w->ctc_stock[0];
    free(w);
    free(m);
    return r;
}

/* C: Rollen nach wenigen Ticks (n Bots Stufe lvl an der Heimat; Bestand eigene/gegnerische Seite, Restzeit) */
static void s78_assign(int lvl, int n, int st0, int st1, double tl, int out[BOT_CTC_N])
{
    bot_map *m = new_map();
    sim_world *w;
    int i, t;
    bot_mission_init(m, 78);
    w = new_world(m, 7803u, tl);
    for (i = 0; i < n; i++) {
        sim_add(w, i, 0, ST_MEDIUM, SIM_CTL_BOT, P(lvl), -100.0 + 50.0 * i, -S78_HOME + 60.0, 0.0);
        sim_loadout(w, i, SW_CANNON, -1, -1, -1);
    }
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), 2500.0, S78_HOME, BOT_PI);
    sim_ctc_setup(w, 0.0, -S78_HOME, 0.0, S78_HOME, 3);
    w->ctc_stock[0] = st0;
    w->ctc_stock[1] = st1;
    for (t = 0; t < 40; t++) sim_step(w);
    for (i = 0; i < BOT_CTC_N; i++) out[i] = 0;
    for (i = 0; i < n; i++) out[w->bot[i].ctc_role]++;
    free(w);
    free(m);
}

static void s78_ctc(void)
{
    s78_res a = s78_fetch(BOT_PROFILE_VETERAN, 0, 12000, 0), a2 = s78_fetch(BOT_PROFILE_VETERAN, 0, 12000, 0), a0 = s78_fetch(BOT_PROFILE_VETERAN, BOT_F_CTC, 12000, 0);
    s78_res e = s78_fetch(BOT_PROFILE_VETERAN, 0, 12000, 1);
    s78_res b = s78_intercept(BOT_PROFILE_VETERAN, 0, 6000), bx = s78_intercept(BOT_PROFILE_ACE, 0, 6000);
    int rk[BOT_CTC_N], vt[BOT_CTC_N], ab[BOT_CTC_N], aa[BOT_CTC_N];
    printf("  S78A Holen: Wertungen %d (erste nach %.1f s), Aufnahmen %d, Rollen-Ticks hol/heim/begl/vert/abf %d/%d/%d/%d/%d; ohne BOT_F_CTC Wertungen %d, "
           "Aufnahmen %d\n", a.caps0, a.t_cap * BOT_TICK_S, a.picks_e0, a.role_t[BOT_CTC_FETCH], a.role_t[BOT_CTC_RUN], a.role_t[BOT_CTC_ESCORT],
           a.role_t[BOT_CTC_DEFEND], a.role_t[BOT_CTC_INTERCEPT], a0.caps0, a0.picks_e0);
    CHECK(a.caps0 >= 1 && a.t_cap > 0, "S78A Holer wertet den gegnerischen Container (Wertungen %d)", a.caps0);
    CHECK(a.role_t[BOT_CTC_FETCH] > 0 && a.role_t[BOT_CTC_RUN] > 0 && a.role_t[BOT_CTC_DEFEND] > 0, "S78A Rollen Holer/Traeger/Verteidiger kommen vor");
    CHECK(a0.caps0 == 0, "S78A Gegenprobe ohne BOT_F_CTC: keine Wertung (%d)", a0.caps0);
    printf("  S78B Abfangen: Veteran Container faellt nach %.1f s (Wertungen Gegner %d, Bestand %d), Abfang-Ticks %d; Ass faellt nach %.1f s (Wertungen %d)\n",
           b.t_drop * BOT_TICK_S, b.caps1, b.stock0, b.role_t[BOT_CTC_INTERCEPT], bx.t_drop * BOT_TICK_S, bx.caps1);
    CHECK(b.drops0 >= 1 && b.caps1 == 0 && b.stock0 == 3, "S78B Veteran faengt den Traeger ab (gefallen %d, Wertungen Gegner %d)", b.drops0, b.caps1);
    CHECK(bx.drops0 >= 1 && bx.caps1 == 0, "S78B Ass faengt den Traeger ab (gefallen %d, Wertungen Gegner %d)", bx.drops0, bx.caps1);
    CHECK(b.role_t[BOT_CTC_INTERCEPT] > 0, "S78B Rolle Abfangen vergeben");
    s78_assign(BOT_PROFILE_RECRUIT, 3, 3, 3, 600.0, rk);
    s78_assign(BOT_PROFILE_VETERAN, 3, 3, 3, 600.0, vt);
    s78_assign(BOT_PROFILE_ACE, 5, 1, 3, 100.0, ab);
    s78_assign(BOT_PROFILE_ACE, 5, 3, 1, 100.0, aa);
    printf("  S78C Rollen hol/begl/vert: Rekrut %d/%d/%d, Veteran %d/%d/%d, Ass Rueckstand spaet %d/%d/%d, Ass Vorsprung spaet %d/%d/%d\n",
           rk[BOT_CTC_FETCH], rk[BOT_CTC_ESCORT], rk[BOT_CTC_DEFEND], vt[BOT_CTC_FETCH], vt[BOT_CTC_ESCORT], vt[BOT_CTC_DEFEND], ab[BOT_CTC_FETCH],
           ab[BOT_CTC_ESCORT], ab[BOT_CTC_DEFEND], aa[BOT_CTC_FETCH], aa[BOT_CTC_ESCORT], aa[BOT_CTC_DEFEND]);
    CHECK(rk[BOT_CTC_FETCH] == 3 && rk[BOT_CTC_DEFEND] == 0, "S78C Rekrut: alle holen");
    CHECK(vt[BOT_CTC_FETCH] == 1 && vt[BOT_CTC_ESCORT] == 1 && vt[BOT_CTC_DEFEND] == 1, "S78C Veteran: Holer + Begleiter, 1 Verteidiger");
    CHECK(ab[BOT_CTC_FETCH] == 1 && ab[BOT_CTC_ESCORT] == 4 && ab[BOT_CTC_DEFEND] == 0 && aa[BOT_CTC_FETCH] == 1 && aa[BOT_CTC_DEFEND] == 4,
          "S78C Ass nach Lage (Rueckstand alle greifen an, Vorsprung halten)");
    printf("  S78D Determinismus: Satz-Hash %08X / %08X\n", a.hash, a2.hash);
    CHECK(a.hash == a2.hash && a.caps0 == a2.caps0, "S78D zwei Laeufe gleich");
    printf("  S78E Container im Hindernisraster: Aufnahmen %d, Wertungen %d (erste nach %.1f s)\n", e.picks_e0, e.caps0, e.t_cap * BOT_TICK_S);
    CHECK(e.picks_e0 >= 1, "S78E Holer nimmt den Container im Hindernisraster auf (genaue Anfahrt statt Ankunft am Hindernisrand 45 m)");
    {
        s78_res f = s78_fetch(BOT_PROFILE_VETERAN, 0, 16000, 2), f0 = s78_fetch(BOT_PROFILE_VETERAN, BOT_F_GRAB, 16000, 2);
        s78_res f2 = s78_fetch(BOT_PROFILE_VETERAN, 0, 16000, 2);
        printf("  S78F Greifen (Manipulator): Aufnahmen %d, Wertungen %d (erste nach %.1f s); ohne BOT_F_GRAB Aufnahmen %d, Wertungen %d; Hash %08X/%08X\n",
               f.picks_e0, f.caps0, f.t_cap * BOT_TICK_S, f0.picks_e0, f0.caps0, f.hash, f2.hash);
        CHECK(f.picks_e0 >= 1 && f.caps0 >= 1, "S78F Holer greift den Container mit dem Manipulator und wertet ihn (Aufnahmen %d, Wertungen %d)", f.picks_e0, f.caps0);
        CHECK(f0.picks_e0 == 0 && f0.caps0 == 0, "S78F Gegenprobe ohne BOT_F_GRAB: keine Aufnahme (%d), keine Wertung (%d)", f0.picks_e0, f0.caps0);
        CHECK(f.hash == f2.hash, "S78F Determinismus");
    }
}
