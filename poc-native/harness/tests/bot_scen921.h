/* bot_scen921.h - W921 BOT-WEAPONS: Waffeneinsatz gegen bewegte Ziele (S85, LOC_BOT_AI §53; Ersatzwelt).
 *  Baustein BOT_W921_EVNG (im Standard an): der Ausweich-Abschlag der Waffenwahl (bot_fire.c evadable) gilt nur noch fuer den Modellanteil der Trefferchance,
 *  wenn die W815-Messtabelle fuer die Waffe gilt und in derselben Waffengruppe eine Lenkwaffe die Alternative ist - die Tabelle ist gegen Bots gemessen, die
 *  Granaten ausweichen. Vorher doppelt: gegen ein Ziel, das man ausweichen sah, lag die Kanone x 0,4 hinter einer Lenkrakete. Bis W938 pruefte A-E die
 *  verworfene Fassung EVTAB (jede Waffe); in Fall A (Kanone + Lenkrakete) wirken beide gleich (S85G belegte das bitgleich).
 *  Ersatzwelt-Waffen mit Kennung der Spielwaffen: SW_LONG = Kanone 9 (1200 m), SW_MISSILE = Lenkrakete 19 (1500 m).
 *  A. Hauptwaffen Kanone + Lenkrakete gegen ein Ziel auf S85_D m, das der Bot ausweichen sah, mit Chaff: Labor aus (vor W921) traegt das Ass ueberwiegend die Rakete,
 *     mit dem Baustein (Ass) ueberwiegend die Kanone; Godlike (Tabelle voll) und Veteran (halbe Staerke) nicht seltener die Kanone; Rekrut bitgleich.
 *  B. Gegenprobe: dasselbe Ziel ohne gesehenes Ausweichen - Waffenwahl mit und ohne Baustein gleich (Kanone).
 *  C. Dosierung bot_w921_use: Rekrut 0, Veteran 0,5, Ass 1, Godlike 1; Labor-Schalter je Seite (bot_w921_lab, schaltet gegenueber BOT_W921_DEFAULT um) wirkt nur auf die eigene Seite.
 *  D. Determinismus: zwei Laeufe mit Baustein gleich (Satz-Hash).
 *  (H/I QUIET/QMILD, J RNG, K HZA: Bausteine verworfen, in W938 mit ihren Faellen entfernt - LOC_BOT_AI §54) */
#pragma once
#include "bot/bot_internal.h"

#ifndef S85_D
#define S85_D 520.0 /* Abstand: Kanone gegen ein ausweichendes Ziel mit doppeltem Abschlag hinter der Rakete, mit dem Baustein davor */
#endif

typedef struct { uint32_t hash; int main_ticks[3], shots; } s85_res;

/* Bot 0 (Haupt SW_LONG + SW_MISSILE) bei (0, 0) gegen Ziel 5 (Turm, Kanone) bei (0, d); chaff > 0: das Ziel zeigt die ersten chaff Ticks eine Chaff-Wolke;
 * dodger 1: der Bot hat das Ziel beim Seitenschritt gesehen (dodge_seen, wie bot_sense bei Seitentempo > 9 m/s) */
static s85_res s85_run_w(const bot_profile *pr, double d, int chaff, int ticks, int dodger, int w2)
{
    bot_map *m = new_map();
    sim_world *w;
    s85_res r;
    int t;
    memset(&r, 0, sizeof r);
    bot_mission_init(m, 85);
    w = new_world(m, 8510u, 600.0);
    sim_add(w, 0, 0, ST_MEDIUM, SIM_CTL_BOT, pr, 0.0, 0.0, 0.0);
    sim_loadout(w, 0, SW_LONG, w2, -1, -1);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_TURRET, P(1), 0.0, d, BOT_PI);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    for (t = 0; t < 20 * 90 && w->bot[0].start_phase != 8; t++) sim_step(w);
    r.shots = w->vt[0].shots;
    for (t = 0; t < ticks; t++) {
        if (t < chaff) w->vt[5].chaff_t = 40;
        if (dodger) w->bot[0].dodge_seen[5] = (int)w->tick;
        sim_step(w);
        if (w->vt[0].active_main >= 0 && w->vt[0].active_main < 3) r.main_ticks[w->vt[0].active_main]++;
    }
    r.shots = w->vt[0].shots - r.shots;
    r.hash = w->hash;
    free(w);
    free(m);
    return r;
}

static s85_res s85_run(const bot_profile *pr, double d, int chaff, int ticks, int dodger)
{
    return s85_run_w(pr, d, chaff, ticks, dodger, SW_MISSILE);
}

/* W921 Block 3: Bausteine je Seite ausdruecklich gesetzt (Bitmaske BOT_W921_*, unabhaengig vom Standard) */
static void s85_bits(unsigned b0, unsigned b1)
{
    bot_w921_lab(BOT_W921_DEFAULT ^ b0, BOT_W921_DEFAULT ^ b1);
}

/* Baustein EVNG je Seite ausdruecklich an (1) / aus (0), unabhaengig vom Standard BOT_W921_DEFAULT (Labor-Schalter schaltet um); GMCH aus wie gemessen */
static void s85_lab(int on0, int on1)
{
    s85_bits(on0 ? BOT_W921_EVNG : 0u, on1 ? BOT_W921_EVNG : 0u);
}

static void s85_w921(void)
{
    static const char *nm[4] = { "Rekrut", "Veteran", "Ass", "Godlike" };
    const int T = 20 * 40;
    s85_res on[4], off[4], n_on, n_off, again;
    int lvl;
    printf("S85 Waffeneinsatz W921: Ausweich-Abschlag der Waffenwahl nicht doppelt (Messtabelle enthaelt das Ausweichen)\n");
    /* A. Ziel weicht aus (gesehen), mit Chaff */
    for (lvl = 0; lvl <= BOT_PROFILE_GODLIKE; lvl++) {
        s85_lab(1, 1);
        on[lvl] = s85_run(P(lvl), S85_D, T, T, 1);
        s85_lab(0, 1);
        off[lvl] = s85_run(P(lvl), S85_D, T, T, 1);
        printf("  S85A %-8s Ziel %.0f m, weicht aus, Chaff: Ticks Kanone/Rakete aktiv mit Baustein %d/%d (Schuss %d), Labor aus %d/%d (Schuss %d)\n", nm[lvl],
               S85_D, on[lvl].main_ticks[0], on[lvl].main_ticks[1], on[lvl].shots, off[lvl].main_ticks[0], off[lvl].main_ticks[1], off[lvl].shots);
    }
    s85_lab(1, 1);
    CHECK(off[BOT_PROFILE_ACE].main_ticks[1] > off[BOT_PROFILE_ACE].main_ticks[0] && on[BOT_PROFILE_ACE].main_ticks[0] > on[BOT_PROFILE_ACE].main_ticks[1],
          "S85A Ass: Labor aus (vor W921) ueberwiegend die Rakete (%d/%d), mit Baustein ueberwiegend die Kanone (%d/%d)", off[2].main_ticks[0], off[2].main_ticks[1],
          on[2].main_ticks[0], on[2].main_ticks[1]);
    CHECK(on[BOT_PROFILE_GODLIKE].main_ticks[0] >= off[BOT_PROFILE_GODLIKE].main_ticks[0] && on[BOT_PROFILE_GODLIKE].main_ticks[0] > on[BOT_PROFILE_GODLIKE].main_ticks[1] &&
          on[BOT_PROFILE_VETERAN].main_ticks[0] >= off[BOT_PROFILE_VETERAN].main_ticks[0],
          "S85A Godlike (Tabelle voll, schon ohne Baustein Kanone) und Veteran (halbe Staerke): Kanone nicht seltener als ohne Baustein (%d / %d, %d / %d)",
          on[3].main_ticks[0], off[3].main_ticks[0], on[1].main_ticks[0], off[1].main_ticks[0]);
    CHECK(on[BOT_PROFILE_RECRUIT].hash == off[BOT_PROFILE_RECRUIT].hash, "S85A Rekrut (Staerke 0) bitgleich mit und ohne Baustein (%08X / %08X)",
          on[0].hash, off[0].hash);
    /* B. Gegenprobe: Ausweichen nicht gesehen */
    n_on = s85_run(P(BOT_PROFILE_GODLIKE), S85_D, T, T, 0);
    s85_lab(0, 1);
    n_off = s85_run(P(BOT_PROFILE_GODLIKE), S85_D, T, T, 0);
    s85_lab(1, 1);
    printf("  S85B Ziel weicht nicht aus: Kanone/Rakete mit Baustein %d/%d, Labor aus %d/%d\n", n_on.main_ticks[0], n_on.main_ticks[1], n_off.main_ticks[0],
           n_off.main_ticks[1]);
    CHECK(n_on.main_ticks[0] == n_off.main_ticks[0] && n_on.main_ticks[0] > n_on.main_ticks[1],
          "S85B ohne gesehenes Ausweichen: Wahl gleich (Kanone) mit und ohne Baustein (%d / %d)", n_on.main_ticks[0], n_off.main_ticks[0]);
    /* C. Dosierung und Labor-Schalter je Seite */
    {
        bot_state s;
        double u[4], u0, u1;
        memset(&s, 0, sizeof s);
        s.side = 1;
        for (lvl = 0; lvl <= BOT_PROFILE_GODLIKE; lvl++) {
            s.prof = *P(lvl);
            u[lvl] = bot_w921_use(&s, BOT_W921_EVNG);
        }
        s85_lab(0, 1);
        s.prof = *P(BOT_PROFILE_ACE);
        u1 = bot_w921_use(&s, BOT_W921_EVNG);
        s.side = 0;
        u0 = bot_w921_use(&s, BOT_W921_EVNG);
        s85_lab(1, 1);
        printf("  S85C Staerke Rekrut/Veteran/Ass/Godlike %.2f/%.2f/%.2f/%.2f; Labor Seite 0 aus: Ass Seite 1 %.2f, Seite 0 %.2f\n", u[0], u[1], u[2], u[3], u1, u0);
        CHECK(u[0] == 0.0 && u[1] == 0.5 && u[2] == 1.0 && u[3] == 1.0 && u1 == 1.0 && u0 == 0.0, "S85C Dosierung je Stufe und Labor-Schalter je Seite");
    }
    /* E. (Block 2) Seitenbeleg-Zaehler bot_w921_used: zaehlt nur Abfragen mit wirksamem Baustein, je Platz - Labor Seite 1 an, Seite 0 aus */
    {
        bot_state s;
        uint32_t a0, a1, b0, b1;
        memset(&s, 0, sizeof s);
        s.prof = *P(BOT_PROFILE_ACE);
        a0 = bot_w921_used(3);
        a1 = bot_w921_used(7);
        s85_lab(0, 1);
        s.platz = 3; s.side = 0; (void)bot_w921_use(&s, BOT_W921_EVNG);
        s.platz = 7; s.side = 1; (void)bot_w921_use(&s, BOT_W921_EVNG); (void)bot_w921_use(&s, BOT_W921_EVNG);
        s.prof = *P(BOT_PROFILE_RECRUIT); (void)bot_w921_use(&s, BOT_W921_EVNG); /* Rekrut: Staerke 0, zaehlt nicht */
        s85_lab(1, 1);
        b0 = bot_w921_used(3) - a0;
        b1 = bot_w921_used(7) - a1;
        printf("  S85E Seitenzaehler: Platz 3 (Seite 0, aus) +%u, Platz 7 (Seite 1, an) +%u\n", (unsigned)b0, (unsigned)b1);
        CHECK(b0 == 0 && b1 == 2 && bot_w921_used(-1) == 0 && bot_w921_used(BOT_MAX_VT) == 0, "S85E Seitenzaehler nur fuer die eingeschaltete Seite");
    }
    /* F. (Block 3, GMCH) Lenkwaffe gegen jedes Ziel mit der Chaff-Zeile: Kanone 9 + Lenkrakete 19, Ziel ohne gesehenen Wurf und ohne Ausweichen.
     * Ohne Baustein gilt die Zeile ohne Taeuschung (Waffe 19 <1000 m 0,60), mit Baustein die gegen Chaff-Werfer (0,23) - die Rakete traegt seltener. */
    {
        static const double dd[] = { 650.0, 750.0, 850.0, 950.0, 1050.0, 1150.0 };
        int i, gm_on = 0, gm_off = 0, flip = 0, more = 0, same_rec = 1, same_seen = 1;
        for (i = 0; i < (int)(sizeof dd / sizeof dd[0]); i++) {
            s85_res a, b;
            s85_bits(BOT_W921_GMCH, BOT_W921_GMCH);
            a = s85_run(P(BOT_PROFILE_ACE), dd[i], 0, T / 2, 0);
            s85_bits(0, 0);
            b = s85_run(P(BOT_PROFILE_ACE), dd[i], 0, T / 2, 0);
            gm_on += a.main_ticks[1];
            gm_off += b.main_ticks[1];
            flip += a.main_ticks[1] < b.main_ticks[1];
            more += a.main_ticks[1] > b.main_ticks[1];
            printf("  S85F Ass %.0f m ohne gesehenen Wurf: Ticks Kanone/Rakete mit GMCH %d/%d, ohne %d/%d\n", dd[i], a.main_ticks[0], a.main_ticks[1],
                   b.main_ticks[0], b.main_ticks[1]);
        }
        {   /* Rekrut (Staerke 0) bitgleich; Ziel mit gesehenem Wurf: Chaff-Zeile schon auf main, mit Baustein bitgleich */
            s85_res a, b;
            s85_bits(BOT_W921_GMCH, BOT_W921_GMCH);
            a = s85_run(P(BOT_PROFILE_RECRUIT), 950.0, 0, T / 2, 0);
            s85_bits(0, 0);
            b = s85_run(P(BOT_PROFILE_RECRUIT), 950.0, 0, T / 2, 0);
            same_rec = a.hash == b.hash;
            s85_bits(BOT_W921_GMCH, BOT_W921_GMCH);
            a = s85_run(P(BOT_PROFILE_ACE), 950.0, T / 2, T / 2, 0);
            s85_bits(0, 0);
            b = s85_run(P(BOT_PROFILE_ACE), 950.0, T / 2, T / 2, 0);
            same_seen = a.main_ticks[0] == b.main_ticks[0] && a.main_ticks[1] == b.main_ticks[1];
        }
        CHECK(flip >= 1 && more == 0 && gm_on < gm_off, "S85F GMCH: Rakete ohne gesehenen Wurf seltener (Ticks %d / %d, Abstaende weniger %d, mehr %d)", gm_on, gm_off,
              flip, more);
        CHECK(same_rec && same_seen, "S85F GMCH: Rekrut bitgleich (%d), Ziel mit gesehenem Wurf gleiche Wahl (%d)", same_rec, same_seen);
    }
    /* G. (Block 3, EVNG) wirkt nur, wenn eine Lenkwaffe in der Gruppe die Alternative ist (Fall A, Ass), sonst bitgleich zu aus */
    {
        s85_res a, c2, d2;
        s85_bits(BOT_W921_EVNG, BOT_W921_EVNG);
        a = s85_run(P(BOT_PROFILE_ACE), S85_D, T, T, 1);
        s85_bits(BOT_W921_EVNG, BOT_W921_EVNG);
        c2 = s85_run_w(P(BOT_PROFILE_ACE), S85_D, T, T, 1, SW_MG);
        s85_bits(0, 0);
        d2 = s85_run_w(P(BOT_PROFILE_ACE), S85_D, T, T, 1, SW_MG);
        printf("  S85G EVNG Ass Kanone+Rakete: Kanone/Rakete %d/%d (aus %d/%d); Kanone+MG mit EVNG %08X, aus %08X\n", a.main_ticks[0], a.main_ticks[1],
               off[2].main_ticks[0], off[2].main_ticks[1], c2.hash, d2.hash);
        CHECK(a.hash != off[2].hash, "S85G EVNG mit Lenkwaffe in der Gruppe wirkt (%08X / aus %08X)", a.hash, off[2].hash);
        CHECK(c2.hash == d2.hash, "S85G EVNG ohne Lenkwaffe in der Gruppe bitgleich zu aus (%08X / %08X)", c2.hash, d2.hash);
    }
    /* D. Determinismus; danach Labor-Schalter zurueck auf den Standard */
    s85_lab(1, 1);
    again = s85_run(P(BOT_PROFILE_GODLIKE), S85_D, T, T, 1);
    bot_w921_lab(0, 0);
    CHECK(again.hash == on[BOT_PROFILE_GODLIKE].hash, "S85D Determinismus: zwei Laeufe gleich (%08X / %08X)", again.hash, on[BOT_PROFILE_GODLIKE].hash);
}
