/* bot_scen815.h - W815 BOT-WEAPON: Waffenwahl nach gemessener Trefferchance je Entfernung (S77, LOC_BOT_AI §43; Ersatzwelt).
 *  Die Ersatzwelt-Waffen SW_LONG (Kanone 1200 m / 210 m/s / 600) und SW_MISSILE (Lenkrakete 1500 m / 36 m/s / 800) tragen die Kennung der Spielwaffen 9
 *  und 19 - fuer sie gilt die Messtabelle (bot_wsel_tab.h).
 *  A. Tabelle: Werte an den Bandmitten = Messzellen, dazwischen linear; Zelle ohne genug Schuesse und eine Waffe ohne Zeile -> keine Messung (-1).
 *  B. Chaff: Bot mit Lenkrakete + Haubitze (Neben) gegen ein Ziel auf 800 m, dessen Chaff-Wolke er sieht -> mit der Messzeile "gegen Chaff" ist die Haubitze
 *     ueberwiegend Nebenwaffe (Zaehler gm); ohne Chaff ueberwiegend die Rakete, mit w_wsel 0 nur die Rakete. Gegenprobe: Chaff nur, solange ein Gebaeude das Ziel verdeckt (ein Verbuendeter sieht ihn) - aendert nichts (Satz-Hash
 *     gleich wie ohne Chaff).
 *  C. Feuer halten: Kanone (SW_LONG) gegen ein Ziel, das aus einem Band ohne Chance heranfaehrt (Bot faehrt ebenfalls heran) - weniger Schuesse ohne
 *     Chance, Halten begrenzt (Freigaben). Gegenprobe: w_wsel 0,2 (unter 0,25, wie der Rekrut) haelt nie - mit nur einer Waffe bitgleich wie w_wsel 0.
 *  D. Dosierung je Stufe: Godlike 1, Ass 0,85, Veteran 0,4, Rekrut 0,1 (Feuer halten erst ab 0,25), Referenz 0; Staerkeregler an den Stufenpunkten = Profil,
 *     dazwischen linear.
 *  E. Determinismus: zwei Laeufe + Rueckspielen eines Schnappschusses gleich (mit Chaff, Halten, Waffenwahl). */
#pragma once
#include "bot/bot_internal.h"

#ifndef S77_HOLD_D
#define S77_HOLD_D 1150.0 /* Startabstand Teil C (Band ohne Chance der Kanone SW_LONG, Tabelle) */
#define S77_HOLD_V 5.0    /* Ziel faehrt heran (m/s) */
#define S77_GM_D 800.0    /* Teil B: Abstand, an dem die Rakete ohne Chaff vor der Haubitze liegt, gegen Chaff dahinter (Messzeilen 600-1000 m) */
#define S77_HIDDEN 60     /* Teil B Gegenprobe: Chaff nur so lange (Ticks), wie das Gebaeude das Ziel verdeckt */
#endif

static bot_profile s77_prof(double u)
{
    bot_profile p = *P(BOT_PROFILE_GODLIKE);
    p.w_wsel = u;
    return p;
}

typedef struct { uint32_t hash, gm, chaff, hold, hold_free, low, shots_ws; int shots, sub_ticks[3]; double dmg; } s77_res;

/* Bot 0 (Haupt w0, Neben ws0/ws1) bei (0, 0) gegen Ziel 5 bei (0, d0) (Waffe e0; v5 > 0: faehrt mit v5 m/s auf den Bot zu, sonst Turm). chaff > 0: das Ziel
 * zeigt die ersten chaff Ticks der Messung eine Chaff-Wolke; wall 1: Gebaeude zwischen beiden, Verbuendeter 1 sieht das Ziel. */
static s77_res s77_run(const bot_profile *pr, int w0, int ws0, int ws1, int e0, double d0, double v5, int chaff, int wall, int ticks)
{
    bot_map *m = new_map();
    sim_world *w;
    s77_res r;
    int t;
    memset(&r, 0, sizeof r);
    if (wall) {
        sim_map_building(m, 0.0, 0.45 * d0, 80.0, 15.0, 0.0, 30.0);
        sim_occ_from_buildings(m);
    }
    bot_mission_init(m, 77);
    w = new_world(m, 7710u, 600.0);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, pr, 0.0, 0.0, 0.0);
    sim_loadout(w, 0, w0, -1, ws0, ws1);
    sim_add(w, 5, 1, ST_MEDIUM, v5 > 0.0 ? SIM_CTL_LINE : SIM_CTL_TURRET, P(1), 0.0, d0, BOT_PI);
    sim_loadout(w, 5, e0, -1, -1, -1);
    w->vt[5].script_param = 1.0;
    w->vt[5].script_speed = v5;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    if (wall) {
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_TURRET, P(1), 500.0, 0.45 * d0, 0.0);
        sim_loadout(w, 1, SW_CANNON, -1, -1, -1);
        w->vt[1].hp = w->vt[1].hp_max = 1e9;
        w->vt[1].slot[0].mag = w->vt[1].slot[0].reserve = 0;
    }
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    r.shots = w->vt[0].shots;
    for (t = 0; t < ticks; t++) {
        if (t < chaff) w->vt[5].chaff_t = 40;
        sim_step(w);
        if (w->vt[0].active_sub >= 3 && w->vt[0].active_sub < 6) r.sub_ticks[w->vt[0].active_sub - 3]++;
    }
    r.shots = w->vt[0].shots - r.shots;
    r.gm = w->bot[0].ctr.ws_gm_low;
    r.chaff = w->bot[0].ctr.ws_chaff;
    r.hold = w->bot[0].ctr.ws_hold;
    r.hold_free = w->bot[0].ctr.ws_hold_rel;
    r.low = w->bot[0].ctr.ws_low;
    r.shots_ws = w->bot[0].ctr.ws_shots;
    r.dmg = w->vt[0].dmg_dealt;
    r.hash = w->hash;
    free(w);
    free(m);
    return r;
}

static void s77_wsel(void)
{
    static const char *nm[5] = { "Rekrut", "Veteran", "Ass", "Godlike", "Referenz" };
    bot_profile on = s77_prof(1.0), off = s77_prof(0.0);
    printf("S77 Waffenwahl nach gemessener Trefferchance (W815)\n");
    { /* A. Tabelle */
        bot_map *m = new_map();
        bot_weapon_caps wl, wx;
        double p1, p2, p3, pm, pn;
        bot_mission_init(m, 77);
        wl = m->wcaps[SW_LONG];
        wx = wl;
        wx.r_max += 5.0; /* andere Kennung: keine Zeile */
        p1 = bot_wsel_ptab(&wl, 375.0, 1, 0);
        p2 = bot_wsel_ptab(&wl, 525.0, 1, 0);
        pm = bot_wsel_ptab(&wl, 450.0, 1, 0);
        p3 = bot_wsel_ptab(&wl, 75.0, 1, 0);
        pn = bot_wsel_ptab(&wx, 450.0, 1, 0);
        printf("  S77A SW_LONG (Kennung Spielwaffe 9) mit Lock: 375 m %.3f, 525 m %.3f, 450 m %.3f (Mitte), 75 m %.3f (Zelle ohne Messung); andere Kennung %.3f\n",
               p1, p2, pm, p3, pn);
        CHECK(p1 >= 0.0 && p2 >= 0.0 && fabs(pm - 0.5 * (p1 + p2)) < 1e-9, "S77A Tabelle: Bandmitten gemessen, dazwischen linear (%.3f/%.3f/%.3f)", p1, p2, pm);
        CHECK(p3 < 0.0 && pn < 0.0, "S77A ohne Messung (Zelle < 12 Schuss, fremde Kennung) -> Modell (%.3f / %.3f)", p3, pn);
        free(m);
    }
    { /* B. Lenkrakete gegen wahrgenommenen Chaff - W815 allein: W921-Bausteine beidseitig aus (GMCH ist seit W918 Block 11 Standard und wertet die Rakete
       * gegen jedes Ziel mit der Chaff-Zeile ab, nicht erst nach gesehenem Wurf; Gegenprobe mit Standard unten) */
        s77_res a, b, c0, g1, g0, d;
        bot_w921_lab(BOT_W921_DEFAULT, BOT_W921_DEFAULT);
        a = s77_run(&on, SW_LONG, SW_MISSILE, SW_ARTY, SW_CANNON, S77_GM_D, 0.0, 400, 0, 20 * 30);
        b = s77_run(&on, SW_LONG, SW_MISSILE, SW_ARTY, SW_CANNON, S77_GM_D, 0.0, 0, 0, 20 * 30);
        c0 = s77_run(&off, SW_LONG, SW_MISSILE, SW_ARTY, SW_CANNON, S77_GM_D, 0.0, 400, 0, 20 * 30);
        g1 = s77_run(&on, SW_LONG, SW_MISSILE, SW_ARTY, SW_CANNON, S77_GM_D, 0.0, S77_HIDDEN, 1, 20 * 30);
        g0 = s77_run(&on, SW_LONG, SW_MISSILE, SW_ARTY, SW_CANNON, S77_GM_D, 0.0, 0, 1, 20 * 30);
        bot_w921_lab(0u, 0u);
        d = s77_run(&on, SW_LONG, SW_MISSILE, SW_ARTY, SW_CANNON, S77_GM_D, 0.0, 0, 0, 20 * 30);
        printf("  S77B Standard (W921 GMCH an): ohne gesehenen Chaff Rakete/Haubitze %d/%d\n", d.sub_ticks[0], d.sub_ticks[1]);
        CHECK(d.sub_ticks[1] > d.sub_ticks[0], "S77B Standard GMCH: Haubitze vor Rakete auch ohne gesehenen Wurf (%d/%d)", d.sub_ticks[0], d.sub_ticks[1]);
        printf("  S77B Rakete/Haubitze gegen Ziel %.0f m: Ticks Rakete/Haubitze aktiv mit gesehenem Chaff %d/%d (Chaff %u, abgewertet %u), ohne Chaff %d/%d, w_wsel 0 mit Chaff %d/%d\n",
               S77_GM_D, a.sub_ticks[0], a.sub_ticks[1], a.chaff, a.gm, b.sub_ticks[0], b.sub_ticks[1], c0.sub_ticks[0], c0.sub_ticks[1]);
        printf("  S77B Gegenprobe Chaff nur vom Verbuendeten gesehen: Satz-Hash %08X / ohne Chaff %08X, Chaff wahrgenommen %u\n", g1.hash, g0.hash, g1.chaff);
        CHECK(a.chaff > 0 && a.gm > 0 && a.sub_ticks[1] > a.sub_ticks[0] && b.sub_ticks[0] > b.sub_ticks[1] && c0.sub_ticks[1] == 0,
              "S77B gesehener Chaff: Haubitze vor Rakete; ohne Chaff Rakete vor Haubitze, w_wsel 0 nur Rakete (%d/%d, %d/%d, %d/%d)", a.sub_ticks[0],
              a.sub_ticks[1], b.sub_ticks[0], b.sub_ticks[1], c0.sub_ticks[0], c0.sub_ticks[1]);
        CHECK(g1.hash == g0.hash && g1.chaff == 0, "S77B Gegenprobe: ungesehener Chaff aendert nichts (%08X / %08X)", g1.hash, g0.hash);
    }
    { /* C. Feuer halten */
        bot_profile lo = s77_prof(0.2);
        s77_res a = s77_run(&on, SW_LONG, -1, -1, SW_CANNON, S77_HOLD_D, S77_HOLD_V, 0, 0, 20 * 40);
        s77_res b = s77_run(&off, SW_LONG, -1, -1, SW_CANNON, S77_HOLD_D, S77_HOLD_V, 0, 0, 20 * 40);
        s77_res l = s77_run(&lo, SW_LONG, -1, -1, SW_CANNON, S77_HOLD_D, S77_HOLD_V, 0, 0, 20 * 40);
        printf("  S77C Kanone gegen Ziel ab %.0f m, %.0f m/s heran: Schuss ohne Chance mit/ohne %u / %u (Schuss %d / %d, Schaden %.0f / %.0f), gehalten %u Ticks, "
               "Freigaben %u; w_wsel 0,2: gehalten %u, Satz-Hash %08X / ohne %08X\n", S77_HOLD_D, S77_HOLD_V, a.low, b.low, a.shots, b.shots, a.dmg, b.dmg, a.hold,
               a.hold_free, l.hold, l.hash, b.hash);
        CHECK(b.low > 0 && a.low < b.low && a.hold > 0, "S77C heranfahrendes Ziel: Schuesse ohne Chance gehalten (%u -> %u, %u Ticks)", b.low, a.low, a.hold);
        CHECK(l.hold == 0 && l.hash == b.hash, "S77C w_wsel unter 0,25 haelt nie, eine Waffe: bitgleich (%08X / %08X)", l.hash, b.hash);
    }
    { /* D. Dosierung je Stufe */
        int lvl, ok = 1, mono = 1;
        double prev = -1.0;
        for (lvl = 0; lvl < 5; lvl++) printf("  S77D %s: w_wsel %.2f, wirksam %.2f\n", nm[lvl], P(lvl)->w_wsel, bot_wsel_use(P(lvl)));
        for (lvl = 0; lvl < 4; lvl++) {
            bot_profile pw;
            bot_profile_power(bot_power_of_level(lvl), &pw);
            ok &= pw.w_wsel == P(lvl)->w_wsel;
        }
        for (lvl = 0; lvl <= 300; lvl += 25) {
            bot_profile pw;
            bot_profile_power(lvl, &pw);
            mono &= pw.w_wsel >= prev;
            prev = pw.w_wsel;
        }
        CHECK(bot_wsel_use(P(3)) == 1.0 && bot_wsel_use(P(2)) >= 0.8 && bot_wsel_use(P(1)) >= 0.25 && bot_wsel_use(P(1)) <= 0.6 &&
                  bot_wsel_use(P(0)) > 0.0 && bot_wsel_use(P(0)) < 0.25 && bot_wsel_use(P(4)) == 0.0,
              "S77D Dosierung: Godlike voll, Ass fast voll, Veteran grob, Rekrut kaum (ohne Halten), Referenz aus");
        CHECK(ok && mono, "S77D Staerkeregler an den Stufenpunkten = Profil, dazwischen monoton");
    }
    { /* E. Determinismus */
        bot_map *m = new_map();
        sim_world *a, *b, *snap;
        uint32_t h1, h2, h3;
        int t, i, k;
        sim_map_building(m, 0.0, 300.0, 60.0, 30.0, 0.3, 30.0);
        sim_occ_from_buildings(m);
        bot_mission_init(m, 8150);
        a = new_world(m, 8150u, 600.0);
        b = new_world(m, 8150u, 600.0);
        snap = new_world(m, 1u, 600.0);
        for (k = 0; k < 2; k++) {
            sim_world *x = k ? b : a;
            for (i = 0; i < 3; i++) {
                static const int W0[3] = { SW_MG, SW_LONG, SW_CANNON }, WS[3] = { SW_SALVO, -1, SW_MISSILE };
                sim_add(x, i, 0, ST_MEDIUM, SIM_CTL_BOT, &on, -200.0 + 200.0 * i, -200.0, 0.0);
                sim_loadout(x, i, W0[i], -1, WS[i], i == 2 ? SW_SALVO : -1);
                sim_add(x, 5 + i, 1, ST_MEDIUM, SIM_CTL_BOT, i == 1 ? &off : &on, -200.0 + 200.0 * i, 1100.0, BOT_PI);
                sim_loadout(x, 5 + i, W0[2 - i], -1, WS[2 - i], -1);
            }
        }
        for (t = 0; t < 2400; t++) sim_step(a);
        for (t = 0; t < 2400; t++) {
            sim_step(b);
            if (t == 1199) memcpy(snap, b, sizeof(*b));
        }
        h1 = a->hash;
        h2 = b->hash;
        memcpy(b, snap, sizeof(*b));
        for (t = 1200; t < 2400; t++) sim_step(b);
        h3 = b->hash;
        printf("  S77E Determinismus: Satz-Hash %08X / %08X / %08X (2 Laeufe + Rueckspielen ab Tick 1200), Zaehler Kontakt %u, gehalten %u, Chaff %u\n", h1, h2, h3,
               a->bot[0].ctr.ws_n + a->bot[1].ctr.ws_n + a->bot[2].ctr.ws_n, a->bot[0].ctr.ws_hold + a->bot[1].ctr.ws_hold + a->bot[2].ctr.ws_hold,
               a->bot[0].ctr.ws_chaff + a->bot[1].ctr.ws_chaff + a->bot[2].ctr.ws_chaff);
        CHECK(h1 == h2 && h1 == h3, "S77E Determinismus mit Waffenwahl nach Tabelle (%08X/%08X/%08X)", h1, h2, h3);
        free(a);
        free(b);
        free(snap);
        free(m);
    }
}
