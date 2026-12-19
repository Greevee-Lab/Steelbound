/* bot_scen691.h - W691 BOT-SQUAD: Selbsttest-Szenarien (in bot_selftest.c eingebunden).
 * S44 Lobby-Stufe Godlike, S45 Liga mit Godlike, S46 knappe Dodges (Godlike), S47 Trupp mit/ohne Teamtaktik (Fokus, Kreuzfeuer, Siege),
 * S48 Rueckzug zur Gruppe und Schutz, S49 MG nach Lage, S50 Zusammenhalt beim Vorruecken, S51 Ausstieg. Ersatzwelt mit erfundenen Werten. */
#include "loc_botroster.h"

/* ------------------------------------------------------------------ S44: Stufe Godlike in Profilen und Bot-Liste */
static void s44_godlike_lobby(void)
{
    lbr_bot b;
    lbr_roster r;
    int k, seq[6], back;
    memset(&b, 0, sizeof b);
    b.skill = LBR_SK_RECRUIT;
    for (k = 0; k < 6; k++) { seq[k] = b.skill; lbr_cycle(&b, LBR_F_SKILL, 1); }
    b.skill = LBR_SK_RECRUIT;
    lbr_cycle(&b, LBR_F_SKILL, -1);
    back = b.skill;
    lbr_from_counts(&r, 2, 1, 3, 5u);
    printf("  S44 Stufen: Umlauf %d %d %d %d %d %d, zurueck von Rekrut %d, Profil 3 %s / 4 %s, Lobby-Stufen %d\n", seq[0], seq[1], seq[2],
           seq[3], seq[4], seq[5], back, P(BOT_PROFILE_GODLIKE)->name, P(BOT_PROFILE_REF)->name, BOT_PROFILE_LOBBY_N);
    CHECK(seq[0] == 0 && seq[1] == 1 && seq[2] == 2 && seq[3] == 3 && seq[4] == 0 && back == 3, "S44 Stufen-Umlauf Rekrut..Godlike");
    CHECK(strcmp(lbr_skill_key(3), "ovl.bt_sk_3") == 0 && strcmp(lbr_skill_key(9), "ovl.bt_sk_1") == 0, "S44 Text-Schluessel Godlike");
    CHECK(r.n == 3 && r.b[0].skill == 3 && r.b[2].skill == 3, "S44 Schnellstart mit Godlike");
    CHECK(strcmp(P(BOT_PROFILE_GODLIKE)->name, "Godlike") == 0 && strcmp(P(BOT_PROFILE_REF)->name, "Reference") == 0 &&
              BOT_PROFILE_LOBBY_N == LBR_SK_N && P(BOT_PROFILE_COUNT) == 0,
          "S44 Profile: 3 = Godlike, 4 = Referenz, Lobby-Stufen = Bot-Liste");
    /* Godlike: keine Faehigkeit unter dem Ass (W738: Seitenschritt-Reserve 2,5 m wie das Ass - 1,5 m kostete im Spiel Treffer, LOC_BOT_AI §30) */
    CHECK(P(3)->reaction_s <= P(2)->reaction_s && P(3)->aim_spread <= P(2)->aim_spread && P(3)->evade_reaction_s <= P(2)->evade_reaction_s &&
              P(3)->lead >= P(2)->lead && P(3)->arm_track >= P(2)->arm_track && P(3)->w_team >= P(2)->w_team &&
              P(3)->dodge_margin <= P(2)->dodge_margin && P(3)->jitter == 0.0 && P(3)->model >= 2,
          "S44 Godlike: Reaktion, Zielen, Vorhalt, Arm, Team, Dodge-Reserve mindestens wie das Ass");
    /* W918 Block 12: Godlike weicht knapper vor dem Einschlag aus (Timing 0,90, Ass 0,73) - im Spiel Godlike-Ass 11:13 -> 16:8 (LOC_BOT_AI §52.16) */
    CHECK(P(3)->evade_timing >= 0.9 && P(3)->evade_timing > P(2)->evade_timing && P(2)->evade_timing == 0.73,
          "S44 Godlike: Ausweich-Timing 0,90 ueber dem Ass (0,73)");
}

/* ------------------------------------------------------------------ S45: Liga 1 gegen 1 mit Godlike */
static void s45_godlike_league(void)
{
    static const int TY[3] = { ST_MEDIUM, ST_LIGHT, ST_HEAVY };
    static const int PA[2] = { 3, 3 }, PB[2] = { 2, 1 };
    /* W918 Block 12: Standardstand (w_armface und W921 wie im Spiel) und 60 statt 12 Gefechte je Paarung (~5 s). Mit 12 schwankte die Liga um
     * mehrere Siege: Block 11 sah Godlike-Veteran 6:6 und schaltete w_armface hier ab; mit 60 Seeds 42:18 (armface aus 42:18, nur Godlike 44:16,
     * nur Veteran 40:20), gegen das Ass 35:25 (aus 31:29) - die Stichprobe war zu klein. Wie im Spiel lag Godlike damit kaum vor dem Ass (300 Duelle
     * 158:142, Spiel 11:13); mit Godlike-Ausweich-Timing 0,90 (Block 12) 40:20 / 46:14 (300 Duelle 177:123), Spiel 16:8 */
    int k, seed, wins[2][2];
    bot_map *m = new_map();
    sim_map_hill(m, -300, 200, 50, 200);
    sim_map_hill(m, 400, -300, 40, 180);
    bot_mission_init(m, 45);
    memset(wins, 0, sizeof wins);
    for (k = 0; k < 2; k++)
        for (seed = 0; seed < 60; seed++) {
            sim_world *w = new_world(m, 4500u + k * 100 + seed, 600.0);
            int ty = TY[seed % 3], swap = seed & 1, A = swap ? 5 : 0, B = swap ? 0 : 5;
            sim_add(w, A, A ? 1 : 0, ty, SIM_CTL_BOT, P(PA[k]), A ? 700.0 : -700.0, A ? 400.0 : -400.0, A ? -2.1 : 1.0);
            sim_add(w, B, B ? 1 : 0, ty, SIM_CTL_BOT, P(PB[k]), B ? 700.0 : -700.0, B ? 400.0 : -400.0, B ? -2.1 : 1.0);
            sim_loadout(w, A, SW_CANNON, SW_MG, SW_MISSILE, -1);
            sim_loadout(w, B, SW_CANNON, SW_MG, SW_MISSILE, -1);
            run_until_dead(w, A, B, 20 * 240);
            if (w->vt[A].alive && !w->vt[B].alive) wins[k][0]++;
            else if (!w->vt[A].alive && w->vt[B].alive) wins[k][1]++;
            else if (w->vt[A].hp / w->vt[A].hp_max > w->vt[B].hp / w->vt[B].hp_max) wins[k][0]++;
            else wins[k][1]++;
            free(w);
        }
    printf("  S45 Liga Godlike: gegen Ass %d:%d, gegen Veteran %d:%d (60 Gefechte je Paarung, 3 VT-Typen, Seiten getauscht)\n", wins[0][0], wins[0][1],
           wins[1][0], wins[1][1]);
    /* W738: Stufenabstaende misst das Spiel-Turnier (LOC_BOT_AI §30). Die Ersatzwelt belohnte die alten Godlike-Ausweichwerte (hier 9:3 gegen das
     * Ass), im Spiel verlor dieses Godlike 3:9; im Einzelduell der Ersatzwelt hier nur: nicht klar schwaecher als das Ass, staerker als der Veteran */
    CHECK(wins[0][0] > wins[0][1] && wins[1][0] > wins[1][1], "S45 Godlike vor dem Ass (%d:%d) und vor dem Veteran (%d:%d)",
          wins[0][0], wins[0][1], wins[1][0], wins[1][1]);
    free(m);
}

/* ------------------------------------------------------------------ S46: knappe Seitenschritte (Godlike) gegen Granaten */
static void s46_lean_dodge(void)
{
    /* Geschuetz (Kanone 210 m/s, ohne Vorhalt) beschiesst den Bot aus 700 m (wie S22). Godlike weicht mit kuerzerer Haltedauer aus als das
     * Ass (0,8 m statt 2,5 m Reserve, ohne Streuung) und wird trotzdem nicht oefter getroffen; Geschosse knapp daneben -> kein Schritt. */
    static const int prof_of[2] = { 2, 3 };
    double hold[2], rate[2], en[2];
    unsigned skip[2] = { 0, 0 }, dg[2] = { 0, 0 };
    int run, seed;
    for (run = 0; run < 2; run++) {
        int shots = 0, hits = 0;
        unsigned hsum = 0, thr_n = 0, thr_en = 0;
        for (seed = 0; seed < 8; seed++) {
            bot_map *m = new_map();
            sim_world *w;
            int t;
            bot_mission_init(m, 46);
            w = new_world(m, 4600u + seed, 600.0);
            sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof_of[run]), 0.0, 0.0, 0.0);
            sim_add(w, 5, 1, ST_HEAVY, SIM_CTL_TURRET, 0, 60.0 * seed - 200.0, 700.0, 3.14);
            sim_loadout(w, 0, SW_CANNON, -1, -1, -1);
            sim_loadout(w, 5, SW_LONG, -1, -1, -1);
            w->vt[5].slot[0].reserve = 99;
            w->vt[5].script_param = 1.0;
            w->vt[0].hp = w->vt[0].hp_max = 1e9;
            w->vt[5].hp = w->vt[5].hp_max = 1e9;
            for (t = 0; t < 20 * 60; t++) { w->vt[0].speed = 0.0; sim_step(w); } /* nur Seitenschritt, keine Fahrt (Geschuetz ohne Vorhalt) */
            shots += w->vt[5].shots;
            hits += w->vt[5].hits;
            dg[run] += w->bot[0].ctr.dodges_proj;
            hsum += w->bot[0].ctr.dodge_hold;
            skip[run] += w->bot[0].ctr.dodge_skip;
            thr_n += w->bot[0].ctr.thr_n;
            thr_en += w->bot[0].ctr.thr_en;
            free(w);
            free(m);
        }
        hold[run] = dg[run] ? (double)hsum / dg[run] : 0.0;
        rate[run] = shots ? (double)hits / shots : 1.0;
        en[run] = thr_n ? thr_en / 10.0 / thr_n : 0.0;
    }
    printf("  S46 Dodge-Oekonomie: Ass %u Schritte, Haltedauer %.1f Ticks, Treffer %.0f %%, vorbei ohne Schritt %u, Energie bei Bedrohung %.0f %%; "
           "Godlike %u / %.1f / %.0f %% / %u / %.0f %%\n", dg[0], hold[0], rate[0] * 100.0, skip[0], en[0], dg[1], hold[1], rate[1] * 100.0,
           skip[1], en[1]);
    CHECK(dg[1] > 5 && hold[1] < hold[0], "S46 Godlike knapper: Haltedauer %.1f gegen Ass %.1f", hold[1], hold[0]);
    CHECK(rate[1] <= rate[0] + 0.05, "S46 Godlike nicht oefter getroffen (%.2f gegen %.2f)", rate[1], rate[0]);
    CHECK(en[1] >= en[0] - 2.0, "S46 Godlike spart Energie (%.0f %% gegen %.0f %% bei Bedrohung)", en[1], en[0]);
}

/* ------------------------------------------------------------------ S47: Trupp 3 gegen 3, Teamtaktik an/aus */
static void squad_run(sim_world *w, int team0, int team1, int prof, const int *ty, int maxt, uint32_t clear_feat)
{
    int i, t;
    for (i = 0; i < 3; i++) {
        sim_add(w, i, 0, ty[i], SIM_CTL_BOT, P(prof), -900.0 + 40.0 * i, -120.0 + 120.0 * i, 1.5708);
        sim_add(w, 5 + i, 1, ty[i], SIM_CTL_BOT, P(prof), 900.0 - 40.0 * i, 120.0 - 120.0 * i, -1.5708);
        sim_loadout(w, i, SW_CANNON, SW_MG, SW_MISSILE, -1);
        sim_loadout(w, 5 + i, SW_CANNON, SW_MG, SW_MISSILE, -1);
        if (!team0) w->bot[i].prof.feat &= ~BOT_F_TEAM;
        if (!team1) w->bot[5 + i].prof.feat &= ~BOT_F_TEAM;
        w->bot[i].prof.feat &= ~clear_feat;
        w->bot[5 + i].prof.feat &= ~clear_feat;
        /* W918 Block 11: Rumpf zum Ziel (w_armface) beidseitig aus - S47 misst die Teamtaktik allein; beide Seiten richten sonst den Rumpf aufs Ziel
         * und die Kreuzfeuer-Verteilung gleicht sich an (58:48 Siege, Kreuzfeuer 18 % / 16 %) */
        w->bot[i].prof.w_armface = 0.0;
        w->bot[5 + i].prof.w_armface = 0.0;
    }
    for (t = 0; t < maxt; t++) {
        int a0 = 0, a1 = 0;
        sim_step(w);
        for (i = 0; i < 3; i++) { a0 += w->vt[i].alive; a1 += w->vt[5 + i].alive; }
        if (!a0 || !a1) break;
    }
}

static void s47_squad(void)
{
    static const int TY[3][3] = { { ST_MEDIUM, ST_LIGHT, ST_HEAVY }, { ST_LIGHT, ST_MEDIUM, ST_MEDIUM }, { ST_HEAVY, ST_SCOUT, ST_MEDIUM } };
    int seed, i, won = 0, lost = 0, kills_on = 0, kills_off = 0;
    unsigned fire[2] = { 0, 0 }, focus[2] = { 0, 0 }, cross[2] = { 0, 0 }, pick = 0, pflank = 0;
    bot_map *m = new_map();
    sim_map_hill(m, 0, 500, 40, 220);
    bot_mission_init(m, 47);
    /* W719: 120 statt 40 Gefechte - 40 streuten zu stark (Basis W717: 40 -> 24:5 Siege, Kreuzfeuer 17/11 %; 120 -> 74:32, 19/15 %) */
    int nseed = getenv("S47_N") ? atoi(getenv("S47_N")) : 120;
    for (seed = 0; seed < nseed; seed++) {
        sim_world *w = new_world(m, 4700u + seed, 600.0);
        int on_side = seed & 1, a_on = 0, a_off = 0;
        /* W732: Wegschneiden (BOT_F_PATHCUT) auf beiden Seiten aus - der Fall misst die Teamtaktik allein. Die gerade Anfahrt verteilt auch ohne
         * Teamtaktik die Gruppe breiter (gemessen mit Schneiden: 66:42 Siege, Kreuzfeuer 18 % / 16 %; ohne: 74:28, 18 % / 13 %) */
        /* W804: Lagebewusstsein (BOT_F_SIT) ebenfalls auf beiden Seiten aus - der Lage-Rueckzug des fokussierten Gegners und die Wertwahl der Seite
         * ohne Teamtaktik vermischen sonst zwei Bausteine (mit beiden Seiten an: 45:66; Teamtaktik mit Lage gegen ohne misst S69) */
        /* W810: Kampfentfernung (BOT_F_RANGE) ebenso auf beiden Seiten aus - mit ihr 56:44 Siege, Kreuzfeuer 20 % / 16 % (Wirkung S75) */
        squad_run(w, on_side == 0, on_side == 1, BOT_PROFILE_ACE, TY[seed % 3], 20 * 240, BOT_F_PATHCUT | BOT_F_SIT | BOT_F_RANGE);
        for (i = 0; i < 3; i++) {
            int pon = on_side ? 5 + i : i, poff = on_side ? i : 5 + i;
            a_on += w->vt[pon].alive;
            a_off += w->vt[poff].alive;
            kills_on += w->vt[pon].kills;
            kills_off += w->vt[poff].kills;
            fire[0] += w->bot[pon].ctr.fire_ticks; focus[0] += w->bot[pon].ctr.focus_ticks; cross[0] += w->bot[pon].ctr.cross_ticks;
            fire[1] += w->bot[poff].ctr.fire_ticks; focus[1] += w->bot[poff].ctr.focus_ticks; cross[1] += w->bot[poff].ctr.cross_ticks;
            pick += w->bot[pon].ctr.team_pick;
            pflank += w->bot[pon].ctr.pair_flank;
        }
        if (a_on > a_off) won++;
        else if (a_on < a_off) lost++;
        free(w);
    }
    printf("  S47 Trupp 3 gegen 3 (Ass, %d Gefechte, Seiten getauscht): Team an %d Siege / %d Niederlagen, Abschuesse %d:%d; Feuer auf Fokusziel "
           "%.0f %% (aus: Fokus waere %.0f %%), Kreuzfeuer %.0f %% / %.0f %%, Fokus-Wahl %u, Flanke mit Partner %u\n", nseed, won, lost, kills_on,
           kills_off, fire[0] ? 100.0 * focus[0] / fire[0] : 0.0, fire[1] ? 100.0 * focus[1] / fire[1] : 0.0,
           fire[0] ? 100.0 * cross[0] / fire[0] : 0.0, fire[1] ? 100.0 * cross[1] / fire[1] : 0.0, pick, pflank);
    CHECK(fire[0] > 0 && focus[0] * 100u > fire[0] * 50u, "S47 Feuer auf das Fokusziel %u von %u Ticks", focus[0], fire[0]);
    CHECK(won > lost && kills_on > kills_off, "S47 Teamtaktik gewinnt (%d:%d Siege, %d:%d Abschuesse)", won, lost, kills_on, kills_off);
    CHECK(fire[0] > 0 && fire[1] > 0 && cross[0] * (double)fire[1] > 1.3 * cross[1] * (double)fire[0], "S47 mehr Kreuzfeuer mit Teamtaktik");
    free(m);
}

/* ------------------------------------------------------------------ S48: Rueckzug zur Gruppe, Schutz */
static void s48_fallback(void)
{
    /* Angeschlagener Bot A (15 % LP) wird von einem Geschuetz beschossen, ein gesunder Verbuendeter B steht 450 m hinter ihm. Mit Teamtaktik
     * zieht A sich hinter B zurueck (Ziel <= 150 m von B), ohne in irgendeine Deckung; B waehlt den Bedraenger von A als Ziel (Schutz). */
    int run, ok_goal[2] = { 0, 0 }, prot[2] = { 0, 0 }, retr[2] = { 0, 0 };
    double gd[2] = { 0.0, 0.0 };
    for (run = 0; run < 2; run++) {
        bot_map *m = new_map();
        sim_world *w;
        int t, i;
        bot_mission_init(m, 48);
        w = new_world(m, 4800u, 600.0);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), 0.0, -300.0, 0.0);
        sim_add(w, 1, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), 0.0, -750.0, 0.0);
        sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_TURRET, 0, 0.0, 300.0, 3.14);
        sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 900.0, 900.0, 3.14);
        for (i = 0; i < 2; i++) {
            sim_loadout(w, i, SW_CANNON, SW_MG, -1, -1);
            if (!run) w->bot[i].prof.feat &= ~BOT_F_TEAM;
            w->bot[i].prof.feat &= ~BOT_F_RANGE; /* W810: Teamrueckzug allein - mit Kampfentfernung lag das Rueckzugsziel auch ohne Team oft beim Verbuendeten */
        }
        sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
        w->vt[5].slot[0].reserve = 99;
        w->vt[5].script_target = 0;
        w->vt[5].hp = w->vt[5].hp_max = 1e9;
        w->vt[0].hp = 0.15 * w->vt[0].hp_max;
        w->vt[1].hp_max = w->vt[1].hp = 1e9;
        for (t = 0; t < 20 * 12; t++) {
            sim_step(w);
            w->vt[0].hp = w->vt[0].hp > 0.0 ? 0.15 * w->vt[0].hp_max : 0.0; /* bleibt angeschlagen (nicht zerstoert) */
            w->vt[0].alive = 1;
            w->vt[0].last_attacker = 5; /* unter Beschuss (Treffermeldung) */
            if (getenv("S48_TRACE") && t % 20 == 0)
                printf("    run%d t=%d A int %d tgt %d goal(%.0f,%.0f) pos(%.0f,%.0f) hp %.2f B int %d tgt %d\n", run, t / 20, w->bot[0].intent,
                       w->bot[0].target, w->bot[0].goal.x, w->bot[0].goal.z, w->vt[0].x, w->vt[0].z, w->vt[0].hp / w->vt[0].hp_max,
                       w->bot[1].intent, w->bot[1].target);
            if (t > 20 * 4 && w->bot[0].intent == BOT_INT_RETREAT) {
                double dx = w->bot[0].goal.x - w->vt[1].x, dz = w->bot[0].goal.z - w->vt[1].z;
                retr[run]++;
                gd[run] = sqrt(dx * dx + dz * dz);
                if (gd[run] < 150.0) ok_goal[run]++;
            }
        }
        prot[run] = (int)w->bot[1].ctr.protect_pick;
        free(w);
        free(m);
    }
    printf("  S48 Rueckzug: ohne Team %d Ticks Rueckzug, Ziel bei B %d (Abstand %.0f m), Schutz %d; mit Team %d / %d (%.0f m), Schutz %d\n",
           retr[0], ok_goal[0], gd[0], prot[0], retr[1], ok_goal[1], gd[1], prot[1]);
    CHECK(retr[1] > 0 && ok_goal[1] * 2 > retr[1] && ok_goal[0] * 2 < retr[0] + 1, "S48 Rueckzug hinter den Verbuendeten (%d von %d Ticks)",
          ok_goal[1], retr[1]);
    CHECK(prot[1] > 0 && prot[0] == 0, "S48 Schutz: Verbuendeter nimmt den Bedraenger (%d)", prot[1]);
}

/* ------------------------------------------------------------------ S49: MG nach Lage */
static void s49_mg_choice(void)
{
    /* Bot mit Kanone (210 m/s, 400 Schaden) und MG (400 m/s, 45 Schaden) gegen ein Ziel, das beim Seitenschritt gesehen wurde, auf 600 / 300 /
     * 120 m: auf 300 m das MG (Granaten weicht ein VT auf 1,4 s Flugzeit aus), auf 600 m die Kanone (MG ausser Reichweite) */
    static const double D[3] = { 600.0, 300.0, 120.0 };
    int k, act[3];
    for (k = 0; k < 3; k++) {
        bot_map *m = new_map();
        sim_world *w;
        int t;
        bot_mission_init(m, 49);
        w = new_world(m, 4900u + k, 600.0);
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), 0.0, 0.0, 0.0);
        sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, D[k], 3.14);
        sim_loadout(w, 0, SW_CANNON, SW_MG, -1, -1);
        w->vt[5].hp = w->vt[5].hp_max = 1e9;
        w->vt[0].hp = w->vt[0].hp_max = 1e9;
        w->bot[0].eng_dist = D[k]; /* Stellung = jetzige Distanz (stehendes Ziel) */
        for (t = 0; t < 20 * 6; t++) {
            w->bot[0].dodge_seen[5] = (int)w->tick; /* Gegner wurde beim Seitenschritt gesehen (weicht Granaten aus) */
            sim_step(w);
            w->vt[0].x = 0.0; w->vt[0].z = 0.0; w->vt[0].speed = 0.0; /* fest an der Distanz */
        }
        act[k] = w->vt[0].active_main;
        free(w);
        free(m);
    }
    printf("  S49 Waffenwahl (0 = Kanone, 1 = MG): 600 m %d, 300 m %d, 120 m %d\n", act[0], act[1], act[2]);
    CHECK(act[0] == 0 && act[1] == 1, "S49 MG nach Lage: 600 m Kanone (%d), 300 m MG (%d)", act[0], act[1]);
}

/* ------------------------------------------------------------------ S50: Zusammenhalt beim Vorruecken */
static void s50_cohesion(void)
{
    /* Conquest ohne Gegner in Sicht: drei Ass ruecken zur Mitte vor; einer startet 600 m vor den anderen. Mit Teamtaktik nimmt er Tempo
     * heraus (Zusammenhalt), die Gruppe kommt geschlossener an (kleinere Spanne der Achsenlage nach 60 s). */
    int run;
    double spread[2];
    unsigned coh[2];
    for (run = 0; run < 2; run++) {
        bot_map *m = new_map();
        sim_world *w;
        int t, i;
        double lo = 1e9, hi = -1e9;
        bot_mission_init(m, 50);
        w = new_world(m, 5000u, 600.0);
        w->mode = BOT_MODE_CONQUEST;
        w->n_bases = 2;
        w->base[0].pos.x = 0.0; w->base[0].pos.z = -1800.0; w->base[0].radius = 30.0; w->base[0].owner = 0;
        w->base[1].pos.x = 0.0; w->base[1].pos.z = 1800.0; w->base[1].radius = 30.0; w->base[1].owner = 1;
        for (i = 0; i < 3; i++) {
            sim_add(w, i, 0, ST_MEDIUM, SIM_CTL_BOT, P(2), -100.0 + 100.0 * i, i == 0 ? -1200.0 : -1800.0, 0.0);
            sim_loadout(w, i, SW_CANNON, SW_MG, -1, -1);
            if (!run) w->bot[i].prof.feat &= ~BOT_F_TEAM;
        }
        for (t = 0; t < 20 * 60; t++) {
            sim_step(w);
            if (getenv("S50_TRACE") && t % 200 == 0)
                printf("    run%d t=%d z %.0f %.0f %.0f v %.1f %.1f %.1f int %d leash %.2f\n", run, t / 20, w->vt[0].z, w->vt[1].z, w->vt[2].z,
                       w->vt[0].speed, w->vt[1].speed, w->vt[2].speed, w->bot[0].intent, w->bot[0].leash);
        }
        coh[run] = 0;
        for (i = 0; i < 3; i++) {
            lo = w->vt[i].z < lo ? w->vt[i].z : lo;
            hi = w->vt[i].z > hi ? w->vt[i].z : hi;
            coh[run] += w->bot[i].ctr.cohes;
        }
        spread[run] = hi - lo;
        free(w);
        free(m);
    }
    printf("  S50 Zusammenhalt: Spanne nach 60 s ohne Team %.0f m, mit Team %.0f m (Ticks Tempo heraus %u)\n", spread[0], spread[1], coh[1]);
    CHECK(coh[1] > 0 && coh[0] == 0 && spread[1] < spread[0] - 100.0, "S50 Gruppe schliesst auf (%.0f gegen %.0f m)", spread[1], spread[0]);
}

/* ------------------------------------------------------------------ S51: Ausstieg (Eject) nur mit Nutzen */
static int s51_eject_tick(int prof, int wreck, int tip, int fire, double hpf, int stuck, int mode, int *first)
{
    /* Bot im Lauf (Ersatzwelt, Startablauf fertig), dann Weltbild gezielt setzen: zerstoert / gekippt unter Beschuss / festgefahren.
     * Rueckgabe: Ticks mit gedruecktem Eject in 6 s; *first = erster Tick (-1 = nie) */
    bot_map *m = new_map();
    sim_world *w;
    bot_world bw;
    bot_cmd cmd;
    int t, n = 0;
    bot_mission_init(m, 51);
    w = new_world(m, 5100u + (uint32_t)prof, 600.0);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(prof), 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 2500.0, 3.14);
    sim_loadout(w, 0, SW_CANNON, SW_MG, -1, -1);
    for (t = 0; t < 40; t++) sim_step(w);
    *first = -1;
    w->bot[0].stuck_life = stuck;
    for (t = 0; t < 120; t++) {
        sim_fill_world(w, 0, &bw);
        bw.valid |= BOT_W_OWN_WRECK | BOT_W_SIDE_PTS | BOT_W_OWN_BALANCE;
        bw.own.wreck = wreck;
        bw.own.hp = wreck ? 0.0 : hpf * bw.own.hp_max;
        bw.own.balance = tip ? BOT_BAL_TIP : 0;
        bw.own.locked_by = fire ? (uint16_t)(1u << 5) : 0;
        bw.own.price = 40.0;
        bw.side_pts[0] = bw.side_pts[1] = 200.0;
        bw.valid |= BOT_W_MODE;
        bw.mode = mode;
        bot_think(&w->bot[0], &bw, m, w->tick + t, &cmd);
        if (bot_cmd_button(&cmd, BOT_BTN_EJECT)) { n++; if (*first < 0) *first = t; }
    }
    free(w);
    free(m);
    return n;
}

static void s51_eject(void)
{
    int f_god, f_ass, f_rek, f, n_god, n_ass, n_rek, n_healthy, n_tip_vet, n_tip_rek, n_tip_full, n_stuck, n_stuck_poor, k, late = 0;
    n_god = s51_eject_tick(3, 1, 0, 0, 0.0, 0, BOT_MODE_CONQUEST, &f_god);
    n_ass = s51_eject_tick(2, 1, 0, 0, 0.0, 0, BOT_MODE_CONQUEST, &f_ass);
    n_rek = s51_eject_tick(0, 1, 0, 0, 0.0, 0, BOT_MODE_CONQUEST, &f_rek);
    n_healthy = s51_eject_tick(2, 0, 0, 1, 0.08, 0, BOT_MODE_CONQUEST, &f);   /* 8 % LP unter Feuer, faehrt: kein Ausstieg (W662 stieg hier aus) */
    n_tip_vet = s51_eject_tick(1, 0, 1, 1, 0.2, 0, BOT_MODE_CONQUEST, &f);    /* gekippt, unter Feuer, 20 % */
    n_tip_rek = s51_eject_tick(0, 0, 1, 1, 0.2, 0, BOT_MODE_CONQUEST, &f);    /* Rekrut nie vorher */
    n_tip_full = s51_eject_tick(3, 0, 1, 1, 0.9, 0, BOT_MODE_CONQUEST, &f);   /* gekippt mit vollen LP: aufstehen statt aussteigen */
    n_stuck = s51_eject_tick(2, 0, 0, 0, 0.6, 1300, BOT_MODE_CTC, &f);   /* 65 s fest, CTC (kein Punkteabzug) */
    n_stuck_poor = s51_eject_tick(2, 0, 0, 0, 0.6, 1300, BOT_MODE_CONQUEST, &f); /* Conquest: Punkte sind das Ergebnis - bleiben */
    for (k = 0; k < 20; k++) { /* Rekrut: Reaktion gestreut, verpasst das Fenster (100 Ticks) manchmal */
        bot_state st;
        bot_map *m = new_map();
        bot_world bw;
        bot_cmd cmd;
        bot_mission_init(m, 51);
        bot_init(&st, m, 1, 0, P(0), ST_MEDIUM, 9000u + (uint32_t)k);
        memset(&bw, 0, sizeof bw);
        bw.valid = BOT_W_OWN_WRECK | BOT_W_OWN_HP;
        bw.own.wreck = 1;
        bot_think(&st, &bw, m, 500, &cmd);
        late += st.ctr.eject_kia;
        free(m);
    }
    printf("  S51 Ausstieg: nach Zerstoerung Godlike Tick %d (%d Ticks gehalten), Ass %d, Rekrut %d (von 20 Rekruten zu spaet %d); 8 %% LP fahrend %d, "
           "gekippt unter Feuer Vet %d / Rekrut %d / volle LP %d; fest 65 s CTC %d / Conquest %d\n", f_god, n_god, f_ass, f_rek, late, n_healthy,
           n_tip_vet, n_tip_rek, n_tip_full, n_stuck, n_stuck_poor);
    CHECK(f_god >= 0 && f_god <= 3 && n_god >= 3 && f_ass > f_god && f_rek > f_ass, "S51 Ausstieg nach der Zerstoerung, Stufen-Reaktion (%d/%d/%d)",
          f_god, f_ass, f_rek);
    CHECK(late >= 1 && late <= 8, "S51 Rekrut verpasst das Fenster manchmal (%d von 20)", late);
    CHECK(n_healthy == 0 && n_tip_vet > 0 && n_tip_rek == 0 && n_tip_full == 0, "S51 vor der Zerstoerung nur gekippt unter Feuer mit wenig LP");
    CHECK(n_stuck > 0 && n_stuck_poor == 0, "S51 festgefahren ohne Aussicht nur ohne Punkteabzug (CTC %d, Conquest %d)", n_stuck, n_stuck_poor);
}
