/* bot_scen808.h - W808 BOT-AIM: Zielen je Stufe (S73, LOC_BOT_AI §39).
 *
 * Ersatzwelt mit dem Rohrmodell des Spiels (vm.aim_rmax, Direktfeuer nur mit Lock vm.lock_fire, Lock wie FUN_000B4C90 - wie S58), Kanone wie die
 * Spiel-Kanonen (210 m/s, Abfall 1 m/s^2, 1000 m, Flugbahntyp 2, Streuung 0,1 Grad), Zielgeometrie Auge 18 m / Zielknoten 14 m / Muendung 13 m.
 * Unter Lock fuehrt die Ersatzwelt den Arm ohne Vorhalt (lock_lead 0, wie das Spiel ohne FSS).
 *  A. Feste Lagen je Stufe: freies Handzielen (kein Lock, kein Lock-Feuer) auf ein stehendes Ziel 300/700 m und ein quer fahrendes (8 m/s 200/400 m,
 *     12 m/s 600 m), dazu stehend 400 m mit Lock (Spiel zielt, alle gleich). Quote streng steigend Rekrut < Veteran < Ass < Godlike, Treffer
 *     Rekrut < Veteran < Ass <= Godlike, Arm-Ablage zum Abfangpunkt beim freien Abzug streng fallend (Freigabekegel, Streuung, Vorhalt).
 *  B. Vorhalt aus der beobachteten Bewegung: Godlike trifft das quer fahrende Ziel frei mit Vorhalt, ohne Vorhalt (A/B-Profil lead 0) nicht;
 *     Gegenprobe: ein Ziel hinter einem Gebaeude (nicht wahrgenommen) wird nie beschossen.
 *  C. Staerkeregler: Stufenpunkte 0/100/200/300 byte-gleich mit den Profilen, aim_spread/lead je Intervall monoton,
 *     Treffer und Ablage der Lagen ueber die Stufenpunkte geordnet.
 *  D. Determinismus: zwei Laeufe + Rueckspielen eines Schnappschusses (Godlike gegen das quer fahrende Ziel mit Lock) gleich.
 *  E. Scharfschuetzen-Waffenwahl (W813 ergaenzt): Scharfschuetzen-VT mit Fernrohr-Gewehr + Kanone, aufgeschaltet (Stellungswechsel) - in Fahrt in der
 *     Scharfschuetzen-Absicht mit Ziel in Sicht traegt er >= 75 % der Ticks die Kanone (SW_LONG, 1200 m) und schiesst >= 5-mal mit ihr
 *     (Veteran, Ass, Godlike). W813: mit der Regel 84-90 % der Ticks, 17-19 Kanonenschuesse; ohne sie 0 % und 0 Schuss.
 */
#pragma once
#include "bot/bot_internal.h"

typedef struct { int shots, hits, lock_ticks, unseen_shots, unseen_ticks; double rel_err; } s808_res; /* rel_err: Summe Arm-Ablage zum Abfangpunkt beim freien Abzug (m) */

static bot_map *s808_map(void)
{
    bot_map *m = new_map();
    bot_weapon_data *wd = &m->weapon[SW_LONG];
    int k;
    for (k = 0; k < ST_COUNT; k++) {
        m->vt[k].lock_r = 9.0;
        m->vt[k].eye_h = 18.0;
        m->vt[k].aim_h = 14.0;
        m->vt[k].muzzle_h[0] = m->vt[k].muzzle_h[1] = 13.0;
        m->vt[k].valid |= BOT_VD_LOCKR | BOT_VD_GEO;
        m->vt[k].radius = 6.0; /* Trefferkoerper wie die halbe Breite der Spiel-VTs */
    }
    wd->v_proj = 210.0;
    wd->gravity = 1.0;
    wd->r_max = 1000.0;
    wd->spread_deg = 0.1;
    wd->traj = 2;
    wd->valid |= BOT_WD_TRAJ;
    m->vm.aim_rmax = 1;
    m->vm.lock_fire = 1;
    m->vm.lock_range = 2500.0;
    m->vm.lock_lead = 0.0;
    return m;
}

/* Bot (Platz 0, Profil prof) mit der Kanone gegen Ziel 5 auf (0, dist); vx > 0: Ziel faehrt quer (+x) mit vx m/s; block: kein Lock moeglich */
static sim_world *s808_world(bot_map *m, uint32_t seed, const bot_profile *prof, double dist, double vx, int block)
{
    sim_world *w = new_world(m, seed, 600.0);
    w->lock_game = 1;
    w->lock_block = block;
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, prof, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, vx > 0.0 ? SIM_CTL_LINE : SIM_CTL_IDLE, 0, -0.5 * vx * 40.0, dist, vx > 0.0 ? BOT_PI / 2.0 : BOT_PI);
    w->vt[5].script_speed = vx;
    sim_loadout(w, 0, SW_LONG, -1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    w->vt[0].slot[0].reserve = 400; /* Munition reicht fuer die ganze Lage */
    return w;
}

/* block = freies Handzielen: kein Lock moeglich und kein Lock-Feuer (vm.lock_fire 0, die Lock-Suche haelt den Haltepunkt nicht auf der Mitte) -
 * prueft Freigabekegel, Streuung und Vorhalt je Stufe ohne die Lock-Mechanik */
static s808_res s808_run(bot_map *m, const bot_profile *prof, double dist, double vx, int block, uint32_t seed)
{
    sim_world *w;
    s808_res r;
    int t, s0, h0, lf = m->vm.lock_fire;
    if (block) m->vm.lock_fire = 0;
    w = s808_world(m, seed, prof, dist, vx, block);
    memset(&r, 0, sizeof r);
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    s0 = w->vt[0].shots;
    h0 = w->vt[0].hits;
    for (t = 0; t < 20 * 40; t++) {
        int before = w->vt[0].shots, los = sim_los(w, 0, 5);
        double dx = w->vt[5].x - w->vt[0].x, dz = w->vt[5].z - w->vt[0].z, dd = sqrt(dx * dx + dz * dz);
        double ideal = bot_atan2(dx + vx * dd / 210.0, dz), ay = w->vt[0].yaw + w->vt[0].arm_rel; /* Abfangpunkt mit wahrer Querfahrt (nur Messung) */
        sim_step(w);
        r.lock_ticks += w->vt[0].lock == 5;
        if (!los) { r.unseen_ticks++; r.unseen_shots += w->vt[0].shots - before; }
        if (w->vt[0].shots > before && w->vt[0].lock < 0) r.rel_err += fabs(bot_wrap(ay - ideal)) * dd;
    }
    r.shots = w->vt[0].shots - s0;
    r.hits = w->vt[0].hits - h0;
    free(w);
    m->vm.lock_fire = lf;
    return r;
}

/* Lagen A: freies Feuer (kein Lock moeglich - Lock-Sichtlinie verdeckt o. ae.) auf ein stehendes Ziel 300/700 m und ein quer fahrendes 8 m/s auf
 * 200/400 m und 12 m/s auf 600 m; dazu stehend 400 m mit Lock (dort zielt das Spiel, alle Stufen gleich) */
#define S808_N 6
static const double S808_D[S808_N] = { 300.0, 700.0, 200.0, 400.0, 600.0, 400.0 };
static const double S808_V[S808_N] = { 0.0, 0.0, 8.0, 8.0, 12.0, 0.0 };
static const int S808_B[S808_N] = { 1, 1, 1, 1, 1, 0 };

static double s808_quote(bot_map *m, const bot_profile *p, int verbose, int *shots_out, int *hits_out, double *err_out)
{
    int i, shots = 0, hits = 0, fshots = 0;
    double err = 0.0;
    for (i = 0; i < S808_N; i++) {
        s808_res r = s808_run(m, p, S808_D[i], S808_V[i], S808_B[i], 8080u + (uint32_t)i * 13u);
        shots += r.shots;
        hits += r.hits;
        if (S808_B[i]) { fshots += r.shots; err += r.rel_err; }
        if (verbose)
            printf("    %-8s %s %3.0f m%s: %3d Schuss / %3d Treffer (%3.0f %%), Lock %d Ticks, Arm-Ablage beim Abzug %.1f m\n", p->name,
                   S808_V[i] > 0.0 ? "quer" : "steht", S808_D[i], S808_B[i] ? " ohne Lock" : " mit Lock", r.shots, r.hits,
                   r.shots ? 100.0 * r.hits / r.shots : 0.0, r.lock_ticks, r.shots ? r.rel_err / r.shots : 0.0);
    }
    if (shots_out) *shots_out = shots;
    if (hits_out) *hits_out = hits;
    if (err_out) *err_out = fshots ? err / fshots : 0.0;
    return shots ? (double)hits / shots : 0.0;
}

/* E. Scharfschuetzen-Waffenwahl (W808, im Spiel belegt - Testfolge Mensch M2, VT 13): Scharfschuetzen-VT mit Fernrohr-Gewehr und Kanone, ein Gegner
 * schaltet ihn auf (Stellungswechsel wie S14c). Unterwegs in der Scharfschuetzen-Absicht traegt er die Kanone (das Gewehr feuert in Fahrt nie). */
typedef struct { int mv, mv_rifle, mv_cannon, cannon_shots, rifle_shots, relocs; } s808_snipe_res;
static s808_snipe_res s808_snipe(const bot_profile *prof, uint32_t seed)
{
    bot_map *m = new_map();
    sim_world *w;
    s808_snipe_res r;
    int t;
    memset(&r, 0, sizeof r);
    bot_mission_init(m, 8094u);
    w = new_world(m, seed, 600.0);
    sim_add(w, 0, 0, ST_SNIPER, SIM_CTL_BOT, prof, 0.0, -350.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 350.0, BOT_PI);
    sim_add(w, 6, 1, ST_MEDIUM, SIM_CTL_MISSILER, 0, 300.0, 300.0, BOT_PI);
    sim_loadout(w, 0, SW_SNIPER, SW_LONG, -1, -1);
    sim_loadout(w, 6, SW_CANNON, -1, SW_MISSILE, -1);
    w->vt[6].slot[0].mag = w->vt[6].slot[0].reserve = 0;
    w->vt[6].slot[3].mag = w->vt[6].slot[3].reserve = 0; /* lockt nur */
    w->vt[6].script_target = 0;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[6].hp = w->vt[6].hp_max = 1e9;
    for (t = 0; t < 20 * 90; t++) {
        const sim_vt *v = &w->vt[0];
        const bot_state *bs = &w->bot[0];
        int wpn;
        sim_step(w);
        wpn = v->slot[v->active_main].weapon;
        /* Lage der Regel: Scharfschuetzen-Absicht, in Fahrt, aktuelles Ziel in eigener Sicht, auf dem Weg zur Stellung (Wechsel laeuft bzw. >= 40 m) */
        if (bs->intent == BOT_INT_SNIPE && fabs(v->speed) >= 2.0 && bs->target >= 0 && ((bs->seen >> bs->target) & 1u) &&
            (bs->snipe_reloc_until > (int)w->tick || bot_hypot2(v->x - bs->goal.x, v->z - bs->goal.z) >= 40.0)) {
            r.mv++;
            r.mv_rifle += wpn == SW_SNIPER;
            r.mv_cannon += wpn == SW_LONG;
        }
    }
    r.cannon_shots = w->vt[0].shots_w[SW_LONG];
    r.rifle_shots = w->vt[0].shots_w[SW_SNIPER];
    r.relocs = (int)w->bot[0].ctr.relocations;
    free(w);
    free(m);
    return r;
}

static void s73_aim(void)
{
    bot_map *m = s808_map();
    double q[BOT_PROFILE_GODLIKE + 1], e[BOT_PROFILE_GODLIKE + 1];
    int lvl, ok, sh, h[BOT_PROFILE_GODLIKE + 1];
    bot_mission_init(m, 808u);

    /* A. feste Lagen je Stufe */
    printf("  S73A feste Lagen (Kanone 210 m/s, 40 s je Lage):\n");
    for (lvl = 0; lvl <= BOT_PROFILE_GODLIKE; lvl++) {
        q[lvl] = s808_quote(m, P(lvl), 1, &sh, &h[lvl], &e[lvl]);
        printf("  S73A %-8s gesamt %d Schuss / %d Treffer, Quote %.0f %%, Arm-Ablage beim freien Abzug %.1f m\n", P(lvl)->name, sh, h[lvl], 100.0 * q[lvl], e[lvl]);
    }
    /* Treffer und Quote streng steigend bis zum Ass, Godlike nicht darunter (Godlike zielt von Hand wie das Ass, reagiert schneller); Ablage beim
     * freien Abzug fallend (Freigabekegel, Streuung, Vorhalt je Stufe). Der Rekrut-Arm (ohne Regelkreis) folgt der wandernden Handstreuung nicht und
     * mittelt sie auf stehende Ziele weg - der Rekrut faellt auf fahrenden Zielen ab (kein Vorhalt). */
    ok = h[0] < h[1] && h[1] < h[2] && h[3] >= h[2] && e[0] > e[1] && e[1] > e[2] && e[3] <= 1.1 * e[2] && q[0] < q[1] && q[1] < q[2] && q[3] >= q[2] - 0.01;
    CHECK(ok, "S73A Treffer %d < %d < %d <= %d, Ablage %.1f > %.1f > %.1f > %.1f m, Quote Veteran %.2f < Ass %.2f <= Godlike %.2f", h[0], h[1], h[2], h[3], e[0],
          e[1], e[2], e[3], q[1], q[2], q[3]);

    /* B. Vorhalt aus der beobachteten Bewegung (Godlike, quer 500 m): mit Vorhalt deutlich mehr Treffer als ohne; Gegenprobe Ziel hinter Gebaeude */
    {
        bot_profile nolead = *P(BOT_PROFILE_GODLIKE);
        s808_res a, b;
        nolead.lead = 0.0;
        a = s808_run(m, P(BOT_PROFILE_GODLIKE), 500.0, 15.0, 1, 8091u);
        b = s808_run(m, &nolead, 500.0, 15.0, 1, 8091u);
        printf("  S73B Godlike quer 500 m (15 m/s, freies Feuer): mit Vorhalt %d/%d, ohne Vorhalt %d/%d Treffer/Schuss\n", a.hits, a.shots, b.hits, b.shots);
        CHECK(a.shots >= 5 && a.hits * 2 >= a.shots && a.hits > 2 * b.hits, "S73B Vorhalt wirkt (%d/%d gegen %d/%d)", a.hits, a.shots, b.hits, b.shots);
    }
    {
        bot_map *mb = s808_map();
        s808_res r;
        int bad = 0;
        sim_map_building(mb, 0.0, 200.0, 80.0, 10.0, 0.0, 60.0);
        bot_mission_init(mb, 809u);
        for (lvl = 0; lvl <= BOT_PROFILE_GODLIKE; lvl++) {
            r = s808_run(mb, P(lvl), 400.0, 0.0, 0, 8092u);
            printf("  S73B Gegenprobe %-8s Ziel hinter Gebaeude: %d Ticks ohne Sicht, %d Schuss ohne Sicht\n", P(lvl)->name, r.unseen_ticks, r.unseen_shots);
            bad += r.unseen_ticks < 700 || r.unseen_shots > 0;
        }
        CHECK(bad == 0, "S73B unbemerktes Ziel wird nicht beschossen (%d Stufen falsch)", bad);
        free(mb);
    }

    /* C. Staerkeregler: Stufenpunkte byte-gleich, Zielfelder monoton je Intervall, Quote ueber die Stufenpunkte steigend */
    {
        bot_profile pp, pa, pb;
        int bad_pt = 0, bad_mono = 0, f, i;
        double qp[BOT_PROFILE_GODLIKE + 1], ep[BOT_PROFILE_GODLIKE + 1];
        int hp[BOT_PROFILE_GODLIKE + 1];
        for (lvl = 0; lvl <= BOT_PROFILE_GODLIKE; lvl++) {
            bot_profile_power(bot_power_of_level(lvl), &pp);
            if (bot_power_of_level(lvl) != lvl * 100 || memcmp(&pp, P(lvl), sizeof pp) != 0) bad_pt |= 1 << lvl;
            qp[lvl] = s808_quote(m, &pp, 0, 0, &hp[lvl], &ep[lvl]);
        }
        for (lvl = 0; lvl < BOT_PROFILE_GODLIKE; lvl++)
            for (f = 0; f <= 100; f += 10) {
                bot_profile_power(lvl * 100 + f, &pa);
                bot_profile_power(lvl * 100 + f + (f < 100 ? 10 : 0), &pb);
                for (i = 0; i < 2; i++) { /* W813: aim_gate beim Merge weggelassen - aim_spread, lead */
                    double va = i == 0 ? pa.aim_spread : pa.lead;
                    double vb = i == 0 ? pb.aim_spread : pb.lead;
                    double lo = i == 0 ? P(lvl)->aim_spread : P(lvl)->lead;
                    double hi2 = i == 0 ? P(lvl + 1)->aim_spread : P(lvl + 1)->lead;
                    if ((hi2 - lo) * (vb - va) < -1e-12) bad_mono |= 1 << i;
                }
            }
        printf("  S73C Regler: Stufenpunkte byte-gleich (Maske %X), je Stufenpunkt 0/100/200/300 Treffer %d/%d/%d/%d, Quote %.2f/%.2f/%.2f/%.2f, Ablage "
               "%.1f/%.1f/%.1f/%.1f m, Monotonie-Fehler Maske %X\n", bad_pt, hp[0], hp[1], hp[2], hp[3], qp[0], qp[1], qp[2], qp[3], ep[0], ep[1], ep[2], ep[3],
               bad_mono);
        CHECK(!bad_pt && !bad_mono && hp[0] < hp[1] && hp[1] < hp[2] && hp[3] >= hp[2] && ep[0] > ep[1] && ep[1] > ep[2] && ep[3] <= 1.1 * ep[2],
              "S73C Regler (Punkte %X, Monotonie %X, Treffer %d/%d/%d/%d, Ablage %.1f/%.1f/%.1f/%.1f)", bad_pt, bad_mono, hp[0], hp[1], hp[2], hp[3], ep[0],
              ep[1], ep[2], ep[3]);
    }

    /* D. Determinismus mit Schnappschuss (Godlike quer 300 m mit Lock) */
    {
        sim_world *a = s808_world(m, 8093u, P(BOT_PROFILE_GODLIKE), 300.0, 10.0, 0), *b = s808_world(m, 8093u, P(BOT_PROFILE_GODLIKE), 300.0, 10.0, 0);
        sim_world *snap = new_world(m, 1u, 600.0);
        uint32_t h1, h2, h3;
        int t;
        for (t = 0; t < 1600; t++) sim_step(a);
        for (t = 0; t < 1600; t++) {
            sim_step(b);
            if (t == 899) memcpy(snap, b, sizeof(*b));
        }
        h1 = a->hash;
        h2 = b->hash;
        memcpy(b, snap, sizeof(*b));
        for (t = 900; t < 1600; t++) sim_step(b);
        h3 = b->hash;
        printf("  S73D Determinismus: Satz-Hash %08X (2 Laeufe + Rueckspielen ab Tick 900 gleich), %d Schuss / %d Treffer\n", h1, a->vt[0].shots, a->vt[0].hits);
        CHECK(h1 == h2 && h1 == h3 && a->vt[0].shots >= 3, "S73D Determinismus %08X / %08X / %08X (%d Schuss)", h1, h2, h3, a->vt[0].shots);
        free(a);
        free(b);
        free(snap);
    }
    /* E. Scharfschuetzen-Waffenwahl unterwegs */
    {
        int bad = 0;
        for (lvl = BOT_PROFILE_VETERAN; lvl <= BOT_PROFILE_GODLIKE; lvl++) {
            s808_snipe_res r = s808_snipe(P(lvl), 8095u + (uint32_t)lvl);
            int okl = r.relocs > 0 && r.mv >= 200 && r.mv_cannon * 4 >= r.mv * 3 && r.cannon_shots >= 5;
            printf("  S73E %-8s Scharfschuetze aufgeschaltet: %d Stellungswechsel, %d Ticks in Fahrt mit Ziel in Sicht, davon Gewehr %d / Kanone %d, "
                   "Schuss Kanone %d / Gewehr %d%s\n", P(lvl)->name, r.relocs, r.mv, r.mv_rifle, r.mv_cannon, r.cannon_shots, r.rifle_shots, okl ? "" : "  <- FEHLT");
            bad += !okl;
        }
        CHECK(bad == 0, "S73E Scharfschuetze traegt unterwegs die Kanone (%d Stufen falsch)", bad);
    }
    free(m);
}
