/* bot_scen805.h - W805 BOT-GAPS: Nahkampfmodell (S70, LOC_BOT_AI §36).
 *
 * Ersatzwelt mit Nahkampf nach Spielregel (bot_sim.c: Abzug nur mit voller Energie, Schlag 20 Ticks, je Tick Strahlen der Laenge melee_len in
 * Rumpfrichtung, seitlich +-3 m; mit Cut-B aktiv folgt der Arm dem Rumpf). Nahkampfwaffe = SW_SUBMG umgebaut (wie Cut-B: Magazin 0, 40 Schaden,
 * Strahl 20 m vom Arm).
 *  A. Schlag nur in Schlagweite, mit voller Energie, Rumpf auf dem Ziel (jeder Abzug geprueft); Schlaege treffen.
 *  B. Gegenprobe: Anfahrt nur auf wahrgenommenen Gegner (Ziel hinter einem Gebaeude: keine Anfahrt ohne eigene Sicht).
 *  C. Abbruch, wenn sich das Ziel waehrend der Anfahrt aus der Flanke zum Bot dreht (kein Schlag).
 *  D. Dosierung je Stufe: Anfahrt aus 180 m nur Ass/Godlike, Rekrut nur aus Gelegenheit (Ziel schon in Schlagweite).
 *  E. Determinismus: zwei Laeufe + Rueckspielen eines Schnappschusses gleich.
 *  F. Abstand halten vor einem anfahrenden Nahkaempfer (Godlike mit/ohne Merkmal).
 *  G. Lueckenliste #8: Waffenwahl rechnet die Flaeche auf weitere bekannte Gegner um das Ziel (Mehrfachraketen gegen eine Gruppe oefter als gegen
 *     ein Einzelziel; Spielmodell wie S65).
 */
#pragma once
#include "bot/bot_internal.h"

static void s805_melee_map(bot_map *m)
{
    bot_weapon_data *wd = &m->weapon[SW_SUBMG];
    wd->melee = 1;
    wd->v_proj = 0.0;
    wd->mag = 0;
    wd->mags = 1;
    wd->r_min = 20.0;
    wd->r_max = 200.0;
    wd->damage = 40.0;
    wd->melee_len = 20.0;
    wd->melee_body = 0;
    wd->valid |= BOT_WD_MELEE | BOT_WD_MELEE_LEN;
}

/* Bot 0 (Seite 0, Stufe lvl bzw. Profil pr) mit Kanone, Rakete (N1) und Nahkampfwaffe (N2); Ziel 1 steht (Skript) bei (tx, tz) mit Gier tyaw */
static sim_world *s805_world(bot_map *m, uint32_t seed, const bot_profile *pr, double tx, double tz, double tyaw)
{
    sim_world *w = new_world(m, seed, 600.0);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, pr, 0.0, 0.0, 0.0);
    sim_loadout(w, 0, SW_CANNON, -1, SW_MISSILE, SW_SUBMG);
    sim_add(w, 1, 1, ST_MEDIUM, SIM_CTL_IDLE, P(1), tx, tz, tyaw);
    sim_loadout(w, 1, SW_CANNON, -1, SW_MISSILE, -1);
    w->vt[1].hp = w->vt[1].hp_max = 1e6; /* das Ziel bleibt stehen */
    return w;
}

typedef struct { int press, bad_range, bad_energy, bad_aim, swings, hits, go, strikes, abort_turn; double dmin; } s805_res;

/* n Ticks laufen; jeden Abzug der Nahkampfwaffe (steigende Flanke) gegen die Lage vor dem Tick pruefen. turn_at > 0: ab diesem Abstand dreht das
 * Ziel jeden Tick zum Bot (Rumpf und Arm) */
static void s805_run(sim_world *w, int n, double turn_at, s805_res *r)
{
    const bot_map *m = w->map;
    double reach = bot_melee_reach(&m->wcaps[SW_SUBMG], &m->vcaps[ST_MEDIUM]);
    double rr = m->vcaps[ST_MEDIUM].radius > 0.5 ? m->vcaps[ST_MEDIUM].radius : BOT_HIT_R;
    int t;
    memset(r, 0, sizeof *r);
    r->dmin = 1e9;
    for (t = 0; t < n; t++) {
        sim_vt *v = &w->vt[0];
        double dx = w->vt[1].x - v->x, dz = w->vt[1].z - v->z, d = sqrt(dx * dx + dz * dz), br = bot_atan2(dx, dz);
        double en = v->energy, emax = v->energy_max, herr = fabs(bot_wrap(v->yaw - br));
        int act = v->active_sub == 4 && w->tick >= v->switch_until;
        if (turn_at > 0.0 && d < turn_at) w->vt[1].yaw = bot_atan2(-dx, -dz);
        if (d < r->dmin) r->dmin = d;
        sim_step(w);
        if (act && bot_cmd_button(&w->vt[0].cmd, BOT_BTN_FIRE_SUB) && !bot_cmd_button(&w->vt[0].prev, BOT_BTN_FIRE_SUB)) {
            r->press++;
            if (d > reach + 1e-6) r->bad_range++;
            if (en < emax - 1e-6) r->bad_energy++;
            if (herr > bot_atan2(3.0 + 0.6 * rr, d > 1.0 ? d : 1.0) + 1e-6) r->bad_aim++;
        }
    }
    r->swings = w->vt[0].mel_swings;
    r->hits = w->vt[0].mel_hits;
    r->go = (int)w->bot[0].ctr.mel_go;
    r->strikes = (int)w->bot[0].ctr.mel_strike;
    r->abort_turn = (int)w->bot[0].ctr.mel_abort[BOT_MEL_AB_TURN];
}

static void s70_melee(void)
{
    bot_map *m = new_map();
    sim_world *w, *a, *b, *snap;
    s805_res r, rl[4];
    double reach;
    int lvl, t;
    uint32_t h1, h2, h3;
    s805_melee_map(m);
    bot_mission_init(m, 805u);
    reach = bot_melee_reach(&m->wcaps[SW_SUBMG], &m->vcaps[ST_MEDIUM]);
    CHECK(m->wcaps[SW_SUBMG].melee && m->wcaps[SW_SUBMG].melee_len == 20.0 && reach > 20.0 && reach < 30.0 && !bot_wcaps_firable(&m->wcaps[SW_SUBMG]),
          "S70 Nahkampfwaffe: Strahl 20 m, Schlagweite %.1f m, ohne Magazin", reach);

    /* A. Godlike hinter einem abgewandten Ziel (150 m): Anfahrt, Schlag nur in Schlagweite, mit voller Energie, Rumpf auf dem Ziel */
    w = s805_world(m, 8051u, P(BOT_PROFILE_GODLIKE), 0.0, 150.0, 0.0);
    s805_run(w, 900, 0.0, &r);
    printf("  S70A Godlike hinter abgewandtem Ziel 150 m: Anfahrten %d, Abzuege %d (ausser Weite %d, Energie nicht voll %d, Rumpf daneben %d), "
           "Schlaege %d, Treffer-Ticks %d, naechster Abstand %.1f m (Schlagweite %.1f)\n", r.go, r.press, r.bad_range, r.bad_energy, r.bad_aim,
           r.swings, r.hits, r.dmin, reach);
    CHECK(r.go >= 1 && r.press >= 1 && r.swings >= 1 && r.hits >= 1, "S70A Anfahrt und Schlag mit Treffer (go %d, Abzug %d, Schlag %d, Treffer %d)",
          r.go, r.press, r.swings, r.hits);
    CHECK(r.bad_range == 0 && r.bad_energy == 0 && r.bad_aim == 0, "S70A Abzug nur in Schlagweite/volle Energie/Rumpf auf dem Ziel (%d/%d/%d)",
          r.bad_range, r.bad_energy, r.bad_aim);
    free(w);

    /* B. Gegenprobe: Ziel hinter einem Gebaeude - eine Anfahrt beginnt nie ohne eigene Sicht (je Tick geprueft) */
    {
        bot_map *mb = new_map();
        int go0 = 0, bad = 0, unseen_ticks = 0, last_seen = -1000;
        s805_melee_map(mb);
        sim_map_building(mb, 0.0, 70.0, 60.0, 8.0, 0.0, 60.0);
        bot_mission_init(mb, 806u);
        w = s805_world(mb, 8052u, P(BOT_PROFILE_GODLIKE), 0.0, 140.0, 0.0);
        for (t = 0; t < 900; t++) {
            int los = sim_los(w, 0, 1), go;
            if (los) last_seen = t;
            else unseen_ticks++;
            sim_step(w);
            go = (int)w->bot[0].ctr.mel_go;
            if (go > go0 && t - last_seen > 10) bad++;
            go0 = go;
        }
        printf("  S70B Ziel hinter Gebaeude: Ticks ohne Sicht %d, Anfahrten %d, davon ohne eigene Sicht %d\n", unseen_ticks, go0, bad);
        CHECK(unseen_ticks > 50 && bad == 0, "S70B Anfahrt nur auf wahrgenommenen Gegner (ohne Sicht %d Ticks, Anfahrten ohne Sicht %d)", unseen_ticks, bad);
        free(w);
        free(mb);
    }

    /* C. Abbruch: Ziel dreht sich unter 110 m zum Bot (Anfahrt aus der Flanke) -> Abbruch nach der Reaktionszeit, kein Schlag */
    w = s805_world(m, 8053u, P(BOT_PROFILE_GODLIKE), 0.0, 220.0, 0.0);
    s805_run(w, 900, 110.0, &r);
    printf("  S70C Ziel dreht sich zum Bot: Anfahrten %d, Abbruch gedreht %d, Schlaege %d, naechster Abstand %.1f m\n", r.go, r.abort_turn, r.swings, r.dmin);
    CHECK(r.go >= 1 && r.abort_turn >= 1 && r.swings == 0, "S70C Abbruch beim Drehen (go %d, Abbruch %d, Schlaege %d)", r.go, r.abort_turn, r.swings);
    free(w);

    /* D. Dosierung je Stufe: abgewandtes Ziel in 180 m - Anfahrt nur Ass/Godlike; Ziel 18 m vor dem Bot - jede Stufe schlaegt (Gelegenheit) */
    for (lvl = 0; lvl < 4; lvl++) {
        w = s805_world(m, 8054u, P(lvl), 0.0, 180.0, 0.0);
        s805_run(w, 900, 0.0, &rl[lvl]);
        free(w);
    }
    printf("  S70D Anfahrt aus 180 m je Stufe (Rek/Vet/Ass/God): Anfahrten %d/%d/%d/%d, Schlaege %d/%d/%d/%d\n", rl[0].go, rl[1].go, rl[2].go, rl[3].go,
           rl[0].swings, rl[1].swings, rl[2].swings, rl[3].swings);
    CHECK(rl[0].go == 0 && rl[1].go == 0 && rl[2].go >= 1 && rl[3].go >= 1 && rl[2].swings >= 1 && rl[3].swings >= 1,
          "S70D Weite der Anfahrt je Stufe (go %d/%d/%d/%d, Schlaege Ass %d God %d)", rl[0].go, rl[1].go, rl[2].go, rl[3].go, rl[2].swings, rl[3].swings);
    for (lvl = 0; lvl < 4; lvl++) {
        w = s805_world(m, 8055u, P(lvl), 0.0, 18.0, 0.0);
        s805_run(w, 300, 0.0, &rl[lvl]);
        free(w);
    }
    printf("  S70D Ziel in Schlagweite (18 m) je Stufe: Schlaege %d/%d/%d/%d, Abzuege ausser Weite %d/%d/%d/%d\n", rl[0].swings, rl[1].swings, rl[2].swings,
           rl[3].swings, rl[0].bad_range, rl[1].bad_range, rl[2].bad_range, rl[3].bad_range);
    CHECK(rl[0].swings >= 1 && rl[1].swings >= 1 && rl[2].swings >= 1 && rl[3].swings >= 1, "S70D Gelegenheit nutzt jede Stufe (%d/%d/%d/%d)",
          rl[0].swings, rl[1].swings, rl[2].swings, rl[3].swings);
    CHECK(rl[1].bad_range == 0 && rl[2].bad_range == 0 && rl[3].bad_range == 0, "S70D Veteran+ schlaegt nie ausser Weite");

    /* E. Determinismus: zwei Laeufe + Rueckspielen eines Schnappschusses (Welt inkl. bot_state) gleich */
    a = s805_world(m, 8056u, P(BOT_PROFILE_ACE), 30.0, 160.0, 0.3);
    b = s805_world(m, 8056u, P(BOT_PROFILE_ACE), 30.0, 160.0, 0.3);
    snap = new_world(m, 1u, 600.0);
    for (t = 0; t < 800; t++) sim_step(a);
    for (t = 0; t < 800; t++) {
        sim_step(b);
        if (t == 299) memcpy(snap, b, sizeof(*b));
    }
    h1 = a->hash;
    h2 = b->hash;
    memcpy(b, snap, sizeof(*b));
    for (t = 300; t < 800; t++) sim_step(b);
    h3 = b->hash;
    printf("  S70E Determinismus: Satz-Hash %08X (2 Laeufe + Rueckspielen ab Tick 300 gleich), Schlaege %d, Treffer-Ticks %d\n", h1, a->vt[0].mel_swings,
           a->vt[0].mel_hits);
    CHECK(h1 == h2 && h1 == h3 && a->vt[0].mel_swings >= 1, "S70E Determinismus: %08X / %08X / %08X (Schlaege %d)", h1, h2, h3, a->vt[0].mel_swings);
    free(a);
    free(b);
    free(snap);

    /* F. Abstand halten: Nahkaempfer (VT-Typ mit fester Nahkampfwaffe) faehrt aus 200 m mit 20 m/s auf den Bot zu; Godlike mit/ohne Merkmal */
    {
        bot_map *mf = new_map();
        double dmin[3];
        int away[3], f, k2;
        s805_melee_map(mf);
        mf->vt[ST_LIGHT].valid |= BOT_VD_FIXED;
        for (k2 = 0; k2 < BOT_WSLOTS; k2++) mf->vt[ST_LIGHT].fixed[k2] = BOT_NONE;
        mf->vt[ST_LIGHT].fixed[4] = SW_SUBMG;
        bot_mission_init(mf, 807u);
        for (f = 0; f < 3; f++) { /* 0 ohne Merkmal, 1 mit, 2 Gegenprobe: Nahkaempfer 20 m vor mir, Rumpf abgewandt, steht */
            bot_profile pr = *P(BOT_PROFILE_GODLIKE);
            if (!f) pr.feat &= ~BOT_F_MELEE;
            w = new_world(mf, 8057u, 600.0);
            sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, &pr, 0.0, 0.0, 0.0);
            sim_loadout(w, 0, SW_CANNON, -1, SW_MISSILE, -1);
            sim_add(w, 1, 1, ST_LIGHT, f == 2 ? SIM_CTL_IDLE : SIM_CTL_LINE, P(1), 0.0, f == 2 ? 20.0 : 200.0, f == 2 ? 0.0 : BOT_PI);
            sim_loadout(w, 1, SW_CANNON, -1, SW_MISSILE, SW_SUBMG);
            w->vt[1].script_speed = f == 2 ? 0.0 : 20.0;
            w->vt[1].hp = w->vt[1].hp_max = 1e6;
            dmin[f] = 1e9;
            for (t = 0; t < 400; t++) {
                double d = vdist(w, 0, 1);
                if (t > 20 && d < dmin[f]) dmin[f] = d;
                sim_step(w);
            }
            away[f] = (int)w->bot[0].ctr.mel_away;
            free(w);
        }
        printf("  S70F Nahkaempfer faehrt an: naechster Abstand ohne/mit Merkmal %.1f / %.1f m, Ticks Abstand halten %d / %d; abgewandt in 20 m: %d Ticks\n",
               dmin[0], dmin[1], away[0], away[1], away[2]);
        CHECK(away[0] == 0 && away[1] > 0 && dmin[1] > dmin[0], "S70F Abstand vor Nahkaempfer (%.1f -> %.1f m, Ticks %d)", dmin[0], dmin[1], away[1]);
        CHECK(away[2] == 0, "S70F Gegenprobe: abgewandter Nahkaempfer loest kein Abstandhalten aus (%d Ticks)", away[2]);
        free(mf);
    }

    /* G. Lueckenliste #8 (Regel bot_area_group): Ziel (Platz 5, 700 m) mit zwei bekannten Nachbarn 40 m daneben und einem weiteren 300 m entfernt;
     * Mehrfachraketen (Zuender 7, Wirkradius 150 m -> Reichweite der Flaeche 75 m, Anteil 150/300) und Haubitze (Zuender 4, 140 m, 150/400) */
    {
        bot_map *mg = new_map();
        bot_state st;
        bot_world bw;
        bot_ctx cx;
        double g_one, g_grp, g_unk, g_vet, g_rek, g_hw, g_cn;
        int j;
        s65_geo(mg);
        s65_weapons(mg);
        bot_mission_init(mg, 808u);
        memset(&bw, 0, sizeof bw);
        memset(&cx, 0, sizeof cx);
        bot_init(&st, mg, 0, 0, P(BOT_PROFILE_ACE), ST_MEDIUM, 1u);
        for (j = 5; j <= 8; j++) {
            bw.vt[j].present = bw.vt[j].alive = 1;
            bw.vt[j].side = 1;
            bw.vt[j].type = ST_MEDIUM;
            bw.vt[j].pos.x = j == 5 ? 0.0 : (j == 6 ? 40.0 : (j == 7 ? -40.0 : 300.0));
            bw.vt[j].pos.z = 700.0;
        }
        bw.valid |= BOT_W_VTS;
        st.target = 5;
        st.known = (uint16_t)((1u << 5) | (1u << 6) | (1u << 7) | (1u << 8));
        cx.s = &st;
        cx.w = &bw;
        cx.m = mg;
        cx.has_target = 1;
        cx.tpos = bw.vt[5].pos;
        g_grp = bot_area_group(&cx, &mg->wcaps[SW_SALVO], bot_area_use(&st.prof));
        g_hw = bot_area_group(&cx, &mg->wcaps[SW_ARTY], bot_area_use(&st.prof));
        g_cn = bot_area_group(&cx, &mg->wcaps[SW_CANNON], bot_area_use(&st.prof));
        g_vet = bot_area_group(&cx, &mg->wcaps[SW_SALVO], bot_area_use(P(BOT_PROFILE_VETERAN)));
        g_rek = bot_area_group(&cx, &mg->wcaps[SW_SALVO], bot_area_use(P(BOT_PROFILE_RECRUIT)));
        st.known = (uint16_t)((1u << 5) | (1u << 8)); /* Nachbarn unbekannt (nicht wahrgenommen) */
        g_unk = bot_area_group(&cx, &mg->wcaps[SW_SALVO], bot_area_use(&st.prof));
        st.known = (uint16_t)((1u << 5) | (1u << 6) | (1u << 7) | (1u << 8));
        bw.vt[6].present = bw.vt[7].present = 0;
        g_one = bot_area_group(&cx, &mg->wcaps[SW_SALVO], bot_area_use(&st.prof));
        printf("  S70G Flaeche auf Nachbarn (Faktor): MLR Gruppe %.3f, allein %.3f, Nachbarn unbekannt %.3f, Veteran %.3f, Rekrut %.3f; Haubitze %.3f, Kanone %.3f\n",
               g_grp, g_one, g_unk, g_vet, g_rek, g_hw, g_cn);
        CHECK(fabs(g_grp - 1.5) < 1e-9 && g_one == 1.0 && g_unk == 1.0 && fabs(g_vet - 1.3) < 1e-9 && g_rek == 1.0 && fabs(g_hw - 1.375) < 1e-9 &&
                  g_cn == 1.0,
              "S70G Flaeche auf weitere bekannte Gegner (MLR %.3f/%.3f/%.3f, Vet %.3f, Rek %.3f, Hw %.3f, Kanone %.3f)", g_grp, g_one, g_unk, g_vet,
              g_rek, g_hw, g_cn);
        free(mg);
    }
    free(m);
}
