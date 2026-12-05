/* bot_lab.h - W661 BOT-AI: Trainingslabor (Nutzerziel 30.11.: Bots, die durch Tuning messbar stark werden).
 *
 * Unsichtbar, synthetisch, deterministisch: Selbstspiel Bot gegen Bot in der Ersatzwelt, Parameter-Suche ueber
 * Profilwerte ((1+1)-Evolution mit festem Zufall aus bot_rand), Bewertung ueber feste Gefechtssaetze. Kein Netz,
 * keine Daten echter Spieler. Aufruf: bot_selftest.exe lab [Runden]  (nicht im Standardlauf).
 * Ausgabe: Kennzahlen (Siegquote, Trefferquote, Restlebenspunkte, Zeit bis Abschuss) und das beste Profil als
 * Zahlenzeile fuer bot_core.c. Die Ersatzwelt hat erfundene Werte - im Spiel (W662/BOT-SMART) neu abstimmen. */

#include <stddef.h>

typedef struct { int games, shots, hits; double wins, hp_left, ttk; } lab_stats;

static const int LAB_TYPES[4] = { ST_MEDIUM, ST_LIGHT, ST_HEAVY, ST_SCOUT };
static const int LAB_LOAD[3][3] = { { SW_CANNON, SW_MG, SW_MISSILE }, { SW_ASSAULT, SW_CANNON, SW_MISSILE },
                                    { SW_LONG, SW_MG, SW_SALVO } };

/* ein Gefecht A (Profil pa) gegen B (Profil pb); Rueckgabe 1 = A gewinnt */
static int lab_match(bot_map *m, const bot_profile *pa, const bot_profile *pb, int k, int base, lab_stats *sa)
{
    sim_world *w = new_world(m, 7000u + (uint32_t)(k + base) * 37u, 600.0);
    int ty = LAB_TYPES[k % 4], ld = (k / 4) % 3, swap = (k / 12) & 1, A = swap ? 5 : 0, B = swap ? 0 : 5, t, win;
    double ax = A ? 700.0 : -700.0, az = A ? 400.0 : -400.0;
    sim_add(w, A, A ? 1 : 0, ty, SIM_CTL_BOT, pa, ax, az, A ? -2.1 : 1.0);
    sim_add(w, B, B ? 1 : 0, ty, SIM_CTL_BOT, pb, -ax, -az, B ? -2.1 : 1.0);
    sim_loadout(w, A, LAB_LOAD[ld][0], LAB_LOAD[ld][1], LAB_LOAD[ld][2], -1);
    sim_loadout(w, B, LAB_LOAD[ld][0], LAB_LOAD[ld][1], LAB_LOAD[ld][2], -1);
    t = run_until_dead(w, A, B, 20 * 180);
    {   /* Sieg 1, Unentschieden 0,5 (beide leben, LP-Anteil gleich auf 5 %) */
        double fa = w->vt[A].hp / w->vt[A].hp_max, fb = w->vt[B].hp / w->vt[B].hp_max, ws;
        if (w->vt[A].alive != w->vt[B].alive) ws = w->vt[A].alive ? 1.0 : 0.0;
        else ws = fabs(fa - fb) < 0.05 ? 0.5 : (fa > fb ? 1.0 : 0.0);
        win = ws > 0.75;
        sa->wins += ws;
    }
    sa->games++;
    sa->shots += w->vt[A].shots;
    sa->hits += w->vt[A].hits;
    sa->hp_left += w->vt[A].hp > 0.0 ? w->vt[A].hp / w->vt[A].hp_max : 0.0;
    sa->ttk += t * 0.05;
    free(w);
    return win;
}

static double lab_eval(bot_map *m, const bot_profile *cand, const bot_profile *ref, int n, int base, lab_stats *st)
{
    int k;
    memset(st, 0, sizeof(*st));
    for (k = 0; k < n; k++) lab_match(m, cand, ref, k, base, st);
    return (st->wins + 0.25 * st->hp_left) / (double)n;
}

/* veraenderbare Profilwerte mit Grenzen */
typedef struct { size_t off; double lo, hi, step; const char *name; } lab_param;
#define LP(f, lo, hi, st) { offsetof(bot_profile, f), lo, hi, st, #f }
static const lab_param LAB_P[] = {
    LP(fire_threshold, 0.05, 0.6, 0.06), LP(ammo_discipline, 0.0, 1.0, 0.15), LP(evade_prob, 0.3, 1.0, 0.1),
    LP(evade_timing, 0.2, 1.0, 0.1), LP(energy_discipline, 0.0, 0.8, 0.1), LP(retreat_hp, 0.0, 0.5, 0.06),
    LP(w_flank, 0.0, 1.0, 0.15), LP(w_cover, 0.0, 1.0, 0.15), LP(w_aggression, 0.5, 2.0, 0.2), LP(lead, 0.0, 1.0, 0.1),
};

static void lab_print_profile(const char *tag, const bot_profile *p)
{
    printf("    %s: { \"%s\", %.2f, %.3f, %.2f, %.2f, %.2f, %.2f, %.2f, %.2f, %.2f, %.2f, %.2f, %.2f, %.2f, %.2f, %.1f, %d, %d }\n",
           tag, p->name, p->reaction_s, p->aim_spread, p->turn_frac, p->fire_threshold, p->ammo_discipline, p->evade_reaction_s,
           p->evade_prob, p->evade_timing, p->energy_discipline, p->retreat_hp, p->w_flank, p->w_cover, p->w_target,
           p->w_aggression, p->lead, p->max_gear, p->model);
}

static void lab_report(bot_map *m, const char *tag, const bot_profile *p)
{
    int lvl;
    printf("    %-8s", tag);
    for (lvl = 0; lvl < BOT_PROFILE_COUNT; lvl++) {
        lab_stats st;
        lab_eval(m, p, P(lvl), 24, 1000, &st); /* Pruefsatz: andere Seeds als die Suche */
        printf(" | gegen %-7s Sieg %3.0f %% Treffer %3.0f %% Rest-LP %3.0f %% Dauer %3.0f s", P(lvl)->name, 100.0 * st.wins / st.games,
               st.shots ? 100.0 * st.hits / st.shots : 0.0, 100.0 * st.hp_left / st.games, st.ttk / st.games);
    }
    printf("\n");
}

static void sx_lab(void)
{
    const char *e = getenv("BOT_LAB_ROUNDS");
    int rounds = e ? atoi(e) : 40, r, np = (int)(sizeof(LAB_P) / sizeof(LAB_P[0]));
    bot_map *m = new_map();
    bot_profile best = *P(BOT_PROFILE_ACE), cand;
    lab_stats st;
    double bs;
    sim_map_hill(m, -300, 200, 50, 200);
    sim_map_hill(m, 400, -300, 40, 180);
    bot_mission_init(m, 18);
    printf("  Labor: Ausgangsstaerke (24 Gefechte je Paar, 1 gegen 1, 4 VT-Typen x 3 Bewaffnungen, Seiten getauscht)\n");
    lab_report(m, "Recruit", P(0));
    lab_report(m, "Veteran", P(1));
    lab_report(m, "Ace", P(2));
    /* (1+1)-Evolution gegen das eingebaute Ass: Bewertung auf 24 festen Gefechten */
    bs = lab_eval(m, &best, P(BOT_PROFILE_ACE), 24, 0, &st);
    for (r = 0; r < rounds; r++) {
        int j, n = 1 + (int)(bot_rand(4242u, r, 0, 1) % 3u);
        double sc;
        cand = best;
        for (j = 0; j < n; j++) {
            const lab_param *lp = &LAB_P[bot_rand(4242u, r, j, 2) % (uint32_t)np];
            double *v = (double *)((char *)&cand + lp->off);
            double d = (bot_rand01(4242u, r, j, 3) * 2.0 - 1.0) * lp->step * 1.5;
            *v = *v + d < lp->lo ? lp->lo : (*v + d > lp->hi ? lp->hi : *v + d);
        }
        sc = lab_eval(m, &cand, P(BOT_PROFILE_ACE), 24, 0, &st);
        if (sc > bs) {
            bs = sc;
            best = cand;
            printf("    Runde %2d: besser, Wertung %.3f (Sieg %.1f/%d gegen Ass)\n", r, sc, st.wins, st.games);
        }
    }
    memcpy(best.name, "Lab", 4);
    printf("  Labor: nach %d Runden\n", rounds);
    lab_report(m, "Lab", &best);
    lab_print_profile("bestes Profil", &best);
    free(m);
}
