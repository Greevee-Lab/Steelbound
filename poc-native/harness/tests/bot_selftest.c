/* bot_selftest.c - W661 BOT-AI: Selbsttest der Bot-KI in einer Ersatzwelt (synthetisch, erfundene Werte).
 * Exit 0 = OK, Schlusszeile "OK: N ok, M fehlgeschlagen". Szenarien nach Brief W661 und LOC_BOTS_VERHALTEN.md §7.
 * Zeitmessung nur hier (QueryPerformanceCounter), nie im Modul. Keine Eingaben im Log: nur Kennzahlen. */
#define _CRT_SECURE_NO_WARNINGS
#include "bot_sim.h"
#include "loc_botroster.h" /* W668: Lobby-Belegung (S24) */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static int g_ok, g_fail, g_open;

#define CHECK(cond, ...) do { if (cond) { g_ok++; } else { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static bot_map *new_map(void)
{
    bot_map *m = (bot_map *)calloc(1, sizeof(bot_map));
    if (!m) { printf("kein Speicher\n"); exit(2); }
    sim_map_tables(m);
    sim_map_flat(m);
    return m;
}

static sim_world *new_world(bot_map *m, uint32_t seed, double time_left)
{
    sim_world *w = (sim_world *)calloc(1, sizeof(sim_world));
    if (!w) { printf("kein Speicher\n"); exit(2); }
    sim_init(w, m, seed, time_left);
    return w;
}

static const bot_profile *P(int lvl) { return bot_profile_builtin(lvl); }
static double vdist(const sim_world *w, int a, int b)
{
    return sqrt((w->vt[a].x - w->vt[b].x) * (w->vt[a].x - w->vt[b].x) + (w->vt[a].z - w->vt[b].z) * (w->vt[a].z - w->vt[b].z));
}
/* Winkel von b aus gesehen zur Nase von a (0 = vor a, pi = hinter a) */
static double off_nose(const sim_world *w, int a, int b)
{
    return fabs(bot_wrap(bot_atan2(w->vt[b].x - w->vt[a].x, w->vt[b].z - w->vt[a].z) - w->vt[a].yaw));
}

/* ------------------------------------------------------------------ Szenario 1: Startsequenz */
static void s1_startup(void)
{
    int variant;
    for (variant = 0; variant < 2; variant++) {
        bot_map *m = new_map();
        sim_world *w;
        int t, run_tick = -1, k;
        bot_mission_init(m, 1);
        w = new_world(m, 11u + variant, 600.0);
        w->cockpit = 1;
        sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, P(1), 0, 0, 0);
        if (variant == 1) { w->vt[0].ck.sw[0] = BOT_SW_NEED_DOWN; w->vt[0].ck.sw[2] = BOT_SW_NEED_DOWN; w->vt[0].ck.sw[4] = BOT_SW_NEED_DOWN; }
        for (t = 0; t < 3000; t++) {
            sim_step(w);
            if (run_tick < 0 && w->vt[0].ck.running) run_tick = t;
        }
        CHECK(run_tick > 0 && run_tick < 1200, "S1 Variante %d: Start nach %d Ticks", variant, run_tick);
        for (k = 0; k < 5; k++) CHECK(w->vt[0].ck.sw[k] == BOT_SW_UP, "S1 Schalter %d = %d", k, w->vt[0].ck.sw[k]);
        CHECK(w->vt[0].alive && w->vt[0].ox_bad == 0, "S1 Sauerstoff (ox_bad %d)", w->vt[0].ox_bad);
        printf("  S1 Startsequenz Variante %d (%s): laeuft nach %d Ticks (%.1f s)\n", variant,
               variant ? "3 Schalter erst runter" : "alle unten", run_tick, run_tick * 0.05);
        free(w);
        free(m);
    }
}

/* ------------------------------------------------------------------ Szenario 7: Determinismus */
static void battle_setup(sim_world *w)
{
    sim_add(w, 0, 0, ST_LIGHT, SIM_CTL_BOT, P(2), -600, -300, 0.3);
    sim_add(w, 1, 0, ST_HEAVY, SIM_CTL_BOT, P(1), -650, -350, 0.3);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_BOT, P(2), 600, 300, -2.8);
    sim_add(w, 6, 1, ST_SCOUT, SIM_CTL_BOT, P(0), 650, 350, -2.8);
    sim_loadout(w, 0, SW_MG, SW_CANNON, SW_MISSILE, -1);
    sim_loadout(w, 1, SW_CANNON, -1, SW_SALVO, -1);
    sim_loadout(w, 5, SW_ASSAULT, SW_CANNON, SW_MISSILE, -1);
    sim_loadout(w, 6, SW_MG, -1, -1, -1);
}

static void s7_determinism(void)
{
    bot_map *m = new_map();
    sim_world *a, *b, *snap;
    int t;
    uint32_t h1, h2, h3;
    sim_map_hill(m, 0, 0, 60, 300);
    sim_map_building(m, -200, 100, 30, 20, 0.4, 25);
    bot_mission_init(m, 7);
    a = new_world(m, 77, 600);
    b = new_world(m, 77, 600);
    snap = new_world(m, 77, 600);
    battle_setup(a);
    battle_setup(b);
    for (t = 0; t < 1600; t++) sim_step(a);
    for (t = 0; t < 1600; t++) {
        sim_step(b);
        if (t == 799) memcpy(snap, b, sizeof(*b)); /* sichern (inkl. bot_state per memcpy) */
    }
    h1 = a->hash;
    h2 = b->hash;
    memcpy(b, snap, sizeof(*b)); /* zurueckspielen */
    for (t = 800; t < 1600; t++) sim_step(b);
    h3 = b->hash;
    CHECK(h1 == h2, "S7 gleiche Laeufe: %08X != %08X", h1, h2);
    CHECK(h1 == h3, "S7 Rueckspielen: %08X != %08X", h1, h3);
    /* wiederholte Entnahme liefert denselben Satz und aendert den Zustand nicht */
    {
        bot_world bw;
        bot_cmd c1, c2;
        bot_state before;
        sim_fill_world(a, 0, &bw);
        bot_think(&a->bot[0], &bw, m, a->tick, &c1);
        memcpy(&before, &a->bot[0], sizeof(before));
        bot_think(&a->bot[0], &bw, m, a->tick, &c2);
        CHECK(memcmp(&c1, &c2, sizeof(c1)) == 0 && memcmp(&before, &a->bot[0], sizeof(before)) == 0, "S7 Stau-Wiederholung");
    }
    printf("  S7 Determinismus: Satz-Hash %08X (2 Laeufe + Rueckspielen ab Tick 800 gleich)\n", h1);
    free(a); free(b); free(snap); free(m);
}

/* ------------------------------------------------------------------ Szenario 8: Mathematik */
typedef struct { int fn; double x, y; uint64_t ref; } math_ref;
static double math_eval(int fn, double x, double y)
{
    switch (fn) {
    case 0: return bot_sin(x);
    case 1: return bot_cos(x);
    case 2: return bot_atan2(y, x);
    case 3: return bot_exp(x);
    case 4: return bot_asin(x);
    case 5: return bot_wrap(x);
    default: return bot_atan(x);
    }
}
static double math_crt(int fn, double x, double y)
{
    switch (fn) {
    case 0: return sin(x);
    case 1: return cos(x);
    case 2: return atan2(y, x);
    case 3: return exp(x);
    case 4: return asin(x);
    case 5: return x;
    default: return atan(x);
    }
}
#include "bot_selftest_mathref.h"

static void s8_math(void)
{
    int i, n = (int)(sizeof(MATH_REF) / sizeof(MATH_REF[0])), bad = 0, bitbad = 0;
    for (i = 0; i < n; i++) {
        const math_ref *r = &MATH_REF[i];
        double v = math_eval(r->fn, r->x, r->y), c = math_crt(r->fn, r->x, r->y);
        uint64_t u;
        memcpy(&u, &v, 8);
        if (r->fn != 5 && fabs(v - c) > 1e-12 * (fabs(c) > 1.0 ? fabs(c) : 1.0)) { bad++; printf("  Mathe %d(%g,%g) = %.17g CRT %.17g\n", r->fn, r->x, r->y, v, c); }
        if (r->ref != 0 && u != r->ref) { bitbad++; printf("  Bits %d(%g,%g): %016llX != %016llX\n", r->fn, r->x, r->y, (unsigned long long)u, (unsigned long long)r->ref); }
        if (r->ref == 0) printf("    { %d, %.17g, %.17g, 0x%016llXull },\n", r->fn, r->x, r->y, (unsigned long long)u);
    }
    CHECK(bad == 0, "S8 Genauigkeit gegen CRT: %d Abweichungen", bad);
    CHECK(bitbad == 0, "S8 Bitgleichheit: %d Abweichungen", bitbad);
    /* Zufall: Verteilung und Reproduzierbarkeit */
    {
        double s = 0.0;
        for (i = 0; i < 10000; i++) s += bot_rand01(1234u, i, 3, 7);
        CHECK(fabs(s / 10000.0 - 0.5) < 0.02, "S8 bot_rand01 Mittel %.4f", s / 10000.0);
        CHECK(bot_rand(1u, 2, 3, 4) == bot_rand(1u, 2, 3, 4) && bot_rand(1u, 2, 3, 4) != bot_rand(1u, 2, 3, 5), "S8 bot_rand");
    }
    printf("  S8 Mathematik: %d Referenzwerte bitgleich, Abweichung zur CRT < 1e-12\n", n);
}

#include "bot_scen.h"
#include "bot_scen690.h" /* W690 */
#include "bot_scen696.h" /* W696 */
#include "bot_scen698.h" /* W698 */
#include "bot_scen699.h" /* W699 */
#include "bot_scen702.h" /* W702 */
#include "bot_scen705.h" /* W705 BOT-VTPICK */
#include "bot_scen710.h" /* W710 BOT-LOBBYLIST */
#include "bot_scen691.h" /* W691 BOT-SQUAD */
#include "bot_scen715.h" /* W715 BOT-OVERLAY-UX */
#include "bot_scen717.h" /* W717 BOT-NOFIRE */
#include "bot_scen719.h" /* W719 BOT-ENGAGE */
#include "bot_scen723.h" /* W723 BOT-TACTICS */
#include "bot_scen727.h" /* W727 BOT-FIX-0.9 */
#include "bot_scen731.h" /* W731 BOT-COMMS */
#include "bot_scen730.h" /* W730 BOT-AIM-GROUND */
#include "bot_scen733.h" /* W733 BOT-MISSILES */
#include "bot_scen732.h" /* W732 BOT-DEPLOY */
#include "bot_scen734.h" /* W734 BOT-STARTUP */
#include "bot_scen814.h" /* W814 BOT-MARCH (S76, nutzt s60_loc_gears) */
#include "bot_scen735.h" /* W735 BOT-DODGE-FAIR */
#include "bot_scen737.h" /* W737 BOT-COMM-ALL (S62 = W735) */
#include "bot_scen800.h" /* W800 BOT-SPLASH */
#include "bot_scen738.h" /* W738 BOT-SKILL-LADDER */
#include "bot_scen806.h" /* W806 BOT-TEMPO (S71) */
#include "bot_scen810.h" /* W810 BOT-RANGE (S75) */
#include "bot_scen801.h" /* W801 BOT-SLOPE */
#include "bot_scen802.h" /* W802 BOT-NOTIFY */
#include "bot_scen803.h" /* W803 BOT-FIXED-MOUNTS (S68) */
#include "bot_scen804.h" /* W804 BOT-AWARENESS */
#include "bot_scen805.h" /* W805 BOT-GAPS (S70) */
#include "bot_scen807.h" /* W807 BOT-POSITION (S72; S71 = W806) */
#include "bot_scen808.h" /* W808 BOT-AIM (S73) */
#include "bot_scen809.h" /* W809 BOT-POSKEEP (S74) */
#include "bot_scen815.h" /* W815 BOT-WEAPON (S77) */
#include "bot_scen890.h" /* W890 BOT-CTC (S78) */
#include "bot_scen918.h" /* W918 BOT-FIGHT (S84; S81-S83 = W901/W909/W912) */
#include "bot_scen891.h" /* W891 BOT-KARTEN (S79) */
#include "bot_scen893.h" /* W893 BOT-CQ-BASES (S80) */
#include "bot_scen921.h" /* W921 BOT-WEAPONS (S85) */
#include "bot_lab.h"

/* ------------------------------------------------------------------ main */
typedef struct { const char *name; void (*fn)(void); } scen_t;
static const scen_t SCEN[] = {
    { "s1", s1_startup }, { "s2", s2_navigation }, { "s3", s3_flank_first }, { "s4", s4_fire_discipline },
    { "s5", s5_evade }, { "s6", s6_artillery }, { "s7", s7_determinism }, { "s8", s8_math }, { "s9", s9_ammo },
    { "s10", s10_budget }, { "s11", s11_kiting }, { "s12", s12_orbit }, { "s13", s13_heavy_turns },
    { "s14", s14_sniper }, { "s16", s16_expensive }, { "s17", s17_fingerprint }, { "s18", s18_league }, { "s19", s19_town }, { "s20", s20_start_row }, { "s21", s21_river }, { "s22", s22_evade_shells }, { "s23", s23_fire_surplus }, { "s24", s24_lobby }, { "s25", s25_start_stack }, { "s26", s26_dodge_threat_only }, { "s27", s27_dodge_wall }, { "s28", s28_weak_target }, { "s29", s29_contact }, { "s30", s30_no_pendulum }, { "s31", s31_combat_move }, { "s32", s32_courtyard }, { "s33", s33_lane_ally }, { "s34", s34_rock_tunnel }, { "s35", s35_levels }, { "s36", s36_corner20 }, { "s37", s37_closed_door }, { "s38", s38_door_sealed }, { "s39", s39_arm_law }, { "s40", s40_fire_cone }, { "s41", s41_front }, { "s42", s42_balance }, { "s43", s43_respawn_base },
    { "s44", s44_godlike_lobby }, { "s45", s45_godlike_league }, { "s46", s46_lean_dodge }, { "s47", s47_squad }, { "s48", s48_fallback }, { "s49", s49_mg_choice }, { "s50", s50_cohesion }, { "s51", s51_eject }, /* W691 */
    { "s705", s705_loadout }, /* W705 */
    { "s710", s710_lobbyrows }, /* W710 */
    { "s715", s715_panel }, /* W715 */
    { "s52", s52_lock_fire }, /* W717 */
    { "s53", s53_engage }, /* W719 */
    { "s54", s54_tactics }, /* W723 */
    { "s55", s53_chaff_guided_only }, { "s56", s54_respawn_memory }, /* W727 (im Zweig W727 als S53/S54 entstanden) */
    { "s57", s57_comm }, /* W731 */
    { "s58", s58_aim_ground }, /* W730 (im Zweig W730 als S57 entstanden) */
    { "s59", s59_missiles }, /* W733 (S58 = W730 nach dem Zusammenfuehren mit W731) */
    { "s60", s60_deploy }, /* W732 (im Zweig W732 als S57 entstanden) */
    { "s61", s61_startup }, /* W734 */
    { "s76", s76_march_pull }, /* W814 Anfahrt (S72-S75 = W807-W810) */
    { "s62", s62_dodge_fair }, /* W735 */
    { "s63", s63_comm_all }, /* W737 (S62 = W735) */
    { "s64", s64_power }, /* W738 */
    { "s71", s71_revstand }, /* W806 (S69/S70 = W804/W805) */
    { "s65", s65_splash }, /* W800 (S63 = W737, S64 = W738) */
    { "s66", s66_slope }, /* W801 */
    { "s67", s67_notify }, /* W802 (S66 = W801) */
    { "s68", s68_fixed_mounts }, /* W803 (S66/S67 = W801/W802) */
    { "s69", s69_aware }, /* W804 (S68 = W803) */
    { "s70", s70_melee }, /* W805 (S69 = W804) */
    { "s72", s72_pos }, /* W807 (S71 = W806) */
    { "s73", s73_aim }, /* W808 */
    { "s74", s74_poskeep }, /* W809 */
    { "s75", s75_range }, /* W810 */
    { "s77", s77_wsel }, /* W815 (S76 = W813) */
    { "s78", s78_ctc }, /* W890 */
    { "s79", s79_deploy }, /* W891 */
    { "s80", s80_cq }, /* W893 */
    { "s84", s84_fight }, /* W918 (S81-S83 = W901/W909/W912) */
    { "s85", s85_w921 }, /* W921 */
    { "duel", sx_duel }, { "orbit", sx_orbit }, { "lab", sx_lab }, { "pos", sx_pos }, /* W723 Labor */ { "x72", x72_scan }, /* W807 Labor */ { "x74", x74_trace }, /* W809 Labor */ { "x74ab", x74_ab }, { "x79", x79_trace }, /* W891 Labor */
};

int main(int argc, char **argv)
{
    LARGE_INTEGER f, t0, t1, a, b;
    int i, k;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("bot_selftest (W661 BOT-AI)\n");
    for (i = 0; i < (int)(sizeof(SCEN) / sizeof(SCEN[0])); i++) {
        int run = argc < 2 && SCEN[i].name[0] == 's'; /* Einzelduell nur auf Zuruf */
        for (k = 1; k < argc; k++) if (strcmp(argv[k], SCEN[i].name) == 0) run = 1;
        if (!run) continue;
        QueryPerformanceCounter(&a);
        SCEN[i].fn();
        QueryPerformanceCounter(&b);
        printf("  [%s %.1f s]\n", SCEN[i].name, (double)(b.QuadPart - a.QuadPart) / f.QuadPart);
    }
    QueryPerformanceCounter(&t1);
    printf("Laufzeit gesamt %.1f s, offen: %d\n", (double)(t1.QuadPart - t0.QuadPart) / f.QuadPart, g_open);
    printf("OK: %d ok, %d fehlgeschlagen\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
