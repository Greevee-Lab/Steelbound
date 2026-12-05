/* bot_scen715.h - W715 BOT-OVERLAY-UX: Bot-Panel (loc_botpanel_rule.h) und die Listen-Aktionen lbr_free/lbr_add_smart/
 * lbr_fill (loc_botroster.c): Zeilenaufbau je Gruppe, Aufklappen, Gast/Mission ohne Aktionen, Tab, Auswahl nach
 * Aenderungen, kluges Hinzufuegen (Seite mit weniger VTs, volle Seite), Auffuellen bis zur Platzgrenze inkl. Battle Royal,
 * und dass jede aufgefuellte Liste beim Missionsstart (lbr_assign) jeden Bot auf einen Platz bringt. */
#include "loc_botpanel_rule.h"

static int s715_count(const lbp_row *o, int n, int kind)
{
    int i, c = 0;
    for (i = 0; i < n; i++) c += o[i].kind == kind;
    return c;
}

/* Lobby mit ha Menschen auf der Seite des Hosts (Seite 0) und he auf der Gegenseite, Plaetze von vorn */
static void s715_occ(int ha, int he, int occ[10])
{
    int i, k = 0;
    for (i = 0; i < 10; i++) occ[i] = -1;
    for (i = 0; i < ha && k < 10; i++) occ[k++] = 0;
    for (i = 0; i < he && k < 10; i++) occ[k++] = 1;
}

static void s715_panel(void)
{
    lbr_roster r;
    lbp_row o[LBP_MAXROWS];
    int vs[LBR_MAX], n, i, k, ha, he, br, bad, s715_shown = 0;

    /* --- Zeilen: leere Liste (Host) */
    n = lbp_rows(0, vs, 0, -1, 1, o, LBP_MAXROWS);
    CHECK(n == 5 && o[0].kind == LBP_R_HEAD && o[0].bot == 0 && o[1].kind == LBP_R_HEAD && o[1].bot == 1 && o[2].kind == LBP_R_ADD &&
              o[3].kind == LBP_R_FILL && o[4].kind == LBP_R_CLOSE, "S715 leer: Kopf Gegner/Verbuendete, + Bot, Auffuellen, Schliessen");

    /* --- drei Bots: 0 Gegner, 1 Verbuendet, 2 Gegner -> Gruppen in Listenreihenfolge */
    vs[0] = 0; vs[1] = 1; vs[2] = 0;
    n = lbp_rows(3, vs, 0, -1, 1, o, LBP_MAXROWS);
    CHECK(n == 9 && o[1].kind == LBP_R_BOT && o[1].bot == 0 && o[2].bot == 2 && o[3].kind == LBP_R_HEAD && o[4].bot == 1 &&
              o[5].kind == LBP_R_ADD && o[7].kind == LBP_R_CLEAR && o[8].kind == LBP_R_CLOSE,
          "S715 Gruppen: Gegner (0,2), Verbuendete (1), Aktionen");
    /* aufgeklappt: 6 Unterzeilen direkt unter dem Bot */
    n = lbp_rows(3, vs, 0, 2, 1, o, LBP_MAXROWS);
    CHECK(n == 15 && o[2].bot == 2 && o[3].kind == LBP_R_SUB && o[3].sub == LBP_S_SIDE && o[8].sub == LBP_S_REMOVE &&
              o[9].kind == LBP_R_HEAD, "S715 Bot 2 aufgeklappt: Seite..Entfernen unter der Zeile");
    /* Gast/Mission: Unterzeilen ohne Entfernen, Aktionen nur Schliessen */
    n = lbp_rows(3, vs, 0, 1, 0, o, LBP_MAXROWS);
    CHECK(n == 11 && s715_count(o, n, LBP_R_SUB) == 5 && s715_count(o, n, LBP_R_ADD) == 0 && s715_count(o, n, LBP_R_FILL) == 0 &&
              o[n - 1].kind == LBP_R_CLOSE, "S715 nur Ansicht: keine Aktionen, kein Entfernen");
    /* Battle Royal: eine Gruppe, keine Seiten-Zeile */
    n = lbp_rows(3, vs, 1, 0, 1, o, LBP_MAXROWS);
    CHECK(s715_count(o, n, LBP_R_HEAD) == 1 && s715_count(o, n, LBP_R_SUB) == 5 && lbp_find(o, n, LBP_R_SUB, 0, LBP_S_SIDE) < 0,
          "S715 Battle Royal: eine Gruppe, Seite entfaellt");
    /* groesster Fall passt */
    for (k = 0; k < LBR_MAX; k++) vs[k] = k & 1;
    n = lbp_rows(LBR_MAX, vs, 0, 4, 1, o, LBP_MAXROWS);
    CHECK(n == 2 + LBR_MAX + LBP_S_N + 4 && n <= LBP_MAXROWS, "S715 9 Bots + aufgeklappt: 21 Zeilen");
    /* ungueltiges Aufklappen = keines */
    n = lbp_rows(2, vs, 0, 7, 1, o, LBP_MAXROWS);
    CHECK(s715_count(o, n, LBP_R_SUB) == 0, "S715 Aufklappen ausserhalb der Liste ohne Wirkung");

    /* --- Tab / Umschalt+Tab ueber die Gruppen */
    vs[0] = 0; vs[1] = 1; vs[2] = 0;
    n = lbp_rows(3, vs, 0, -1, 1, o, LBP_MAXROWS); /* 0 K,1 B0,2 B2 | 3 K,4 B1 | 5 Add,6 Fill,7 Clear,8 Close */
    CHECK(lbp_tab(o, n, 1, 1) == 3 && lbp_tab(o, n, 4, 1) == 5 && lbp_tab(o, n, 7, 1) == 0, "S715 Tab vorwaerts umlaufend");
    CHECK(lbp_tab(o, n, 2, -1) == 0 && lbp_tab(o, n, 0, -1) == 5 && lbp_tab(o, n, 3, -1) == 0, "S715 Umschalt+Tab: Gruppenanfang, dann vorige");

    /* --- Auswahl nach Aenderungen */
    k = lbp_keep(o, n, LBP_R_SUB, 2, LBP_S_SKILL, 4);
    CHECK(k == 2, "S715 zugeklappt: Auswahl faellt auf die Bot-Zeile");
    k = lbp_keep(o, n, LBP_R_BOT, 5, -1, 20);
    CHECK(k == n - 1, "S715 entfernter Bot: Auswahl begrenzt");

    /* --- kluges Hinzufuegen */
    lbr_clear(&r, 1234u);
    CHECK(lbr_add_smart(&r, 1, 0, 0, LBR_SK_ACE) == 0 && r.b[0].side == LBR_SIDE_ENEMY && r.b[0].skill == LBR_SK_ACE &&
              r.b[0].vt == LBR_VT_RANDOM, "S715 + Bot allein: Gegner, Staerke uebernommen, VT zufaellig");
    CHECK(lbr_add_smart(&r, 1, 0, 0, LBR_SK_ACE) == 1 && r.b[1].side == LBR_SIDE_ENEMY, "S715 + Bot: 1:1 Gleichstand -> Gegner");
    CHECK(lbr_add_smart(&r, 1, 0, 0, LBR_SK_ACE) == 2 && r.b[2].side == LBR_SIDE_ALLY, "S715 + Bot: 1:2 -> Verbuendeter");
    lbr_clear(&r, 1u);
    CHECK(lbr_add_smart(&r, 1, 3, 0, LBR_SK_VETERAN) == 0 && r.b[0].side == LBR_SIDE_ALLY, "S715 + Bot: Gegenseite mit 3 Menschen -> Verbuendeter");
    lbr_clear(&r, 1u);
    CHECK(lbr_add_smart(&r, 1, 5, 0, 1) == 0 && r.b[0].side == LBR_SIDE_ALLY && lbr_free(&r, 1, 5, 0, LBR_SIDE_ENEMY) == 0,
          "S715 + Bot: Gegenseite voll -> Verbuendeter");
    lbr_clear(&r, 1u);
    for (i = 0; i < 4; i++) lbr_add(&r, LBR_SIDE_ALLY, LBR_VT_RANDOM, 1);
    CHECK(lbr_free(&r, 1, 5, 0, LBR_SIDE_ALLY) == 0 && lbr_add_smart(&r, 1, 5, 0, 1) < 0 && r.n == 4, "S715 + Bot: alles voll -> -1");
    CHECK(lbr_add_smart(&r, 1, 0, 0, 7) < 0, "S715 + Bot: ungueltige Staerke");

    /* --- Auffuellen: jede Lage, Grenzen, Missionsstart setzt jeden Bot */
    bad = 0;
    for (br = 0; br <= 1; br++)
        for (ha = 1; ha <= 5; ha++)
            for (he = 0; he <= 5; he++) {
                int occ[10], sl[LBR_MAX], sd[LBR_MAX], got, ne, na, want;
                if (ha + he > 10) continue;
                lbr_clear(&r, 99u);
                if (ha == 2 && he < 5) lbr_add(&r, LBR_SIDE_ENEMY, LBR_VT_GEN2, LBR_SK_RECRUIT); /* vorhandener Bot bleibt */
                k = lbr_fill(&r, ha, he, br, LBR_SK_GODLIKE);
                ne = lbr_count_side(&r, LBR_SIDE_ENEMY);
                na = lbr_count_side(&r, LBR_SIDE_ALLY);
                want = br ? 10 - ha - he : (LBR_SIDE_CAP - ha) + (LBR_SIDE_CAP - he);
                if (want > LBR_MAX) want = LBR_MAX;
                if (r.n != want) bad |= 1;
                if (!br && (na + ha > LBR_SIDE_CAP || ne + he > LBR_SIDE_CAP)) bad |= 2;
                if (br && na) bad |= 4;
                if (ha == 2 && he < 5 && (r.b[0].skill != LBR_SK_RECRUIT || r.b[0].vt != LBR_VT_GEN2)) bad |= 8;
                for (i = (ha == 2 && he < 5); i < r.n; i++)
                    if (r.b[i].skill != LBR_SK_GODLIKE || r.b[i].vt != LBR_VT_RANDOM) bad |= 16;
                if (!lbr_valid(&r) || lbr_fill(&r, ha, he, br, 1) != 0) bad |= 32;
                s715_occ(ha, he, occ);
                got = lbr_assign(&r, occ, 0, br, sl, sd);
                if (got != r.n) bad |= 64;
                (void)k;
                if (bad && !s715_shown) { s715_shown = 1; printf("  S715 Auffuellen: br %d Menschen %d/%d -> %d Bots (E%d A%d), Fehler 0x%X\n", br, ha, he, r.n, ne, na, bad); }
            }
    CHECK(bad == 0, "S715 Auffuellen: Platzgrenzen je Seite/Battle Royal, alte Bots bleiben, alle bekommen einen Platz");
    lbr_clear(&r, 5u);
    CHECK(lbr_fill(&r, 1, 0, 0, LBR_SK_VETERAN) == 9 && lbr_count_side(&r, LBR_SIDE_ENEMY) == 5 &&
              lbr_count_side(&r, LBR_SIDE_ALLY) == 4, "S715 Auffuellen allein: 5 Gegner + 4 Verbuendete");
    {
        char txt[LBR_TEXT_MAX + 8];
        lbr_roster p;
        CHECK(lbr_build_text(&r, txt, (int)sizeof txt) > 0 && lbr_parse_text(txt, &p, r.seed) && lbr_equal(&p, &r),
              "S715 aufgefuellte Liste ueber loc_bots_roster unveraendert");
    }
}
