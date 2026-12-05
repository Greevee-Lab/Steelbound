/* bot_scen710.h - W710 BOT-LOBBYLIST: Bot-Zeilen der Lobby-Liste (loc_botlobby_rule.h) zusammen mit der Lobby-Belegung
 * lbr_assign (wie loc_bot_seat_list): Zeilen-Index je Seite, Zeile -> Bot (Spiegel FUN_000F83F0), Name, Nachruecken beim
 * Beitreten/Verlassen ohne Doppelbelegung, gleiche Zeilen auf Host und Gast. */
#include "loc_botlobby_rule.h"

typedef struct {
    int n, slot[LBR_MAX], side[LBR_MAX], ridx[LBR_MAX];
} s710_rows;

/* occ[i] = Seite des Menschen auf Platz i (-1 frei), hidx[i] = sein Zeilen-Index (Pilot+0x25) */
static void s710_compute(const lbr_roster *r, const int occ[10], const int hidx[10], int own, int br, s710_rows *o)
{
    int aslot[LBR_MAX], aside[LBR_MAX], hs[10], hi[10], nh = 0, i, e;
    memset(o, 0, sizeof *o);
    lbr_assign(r, occ, lbr_host_side(occ, own), br, aslot, aside);
    for (e = 0; e < r->n; e++) {
        if (aslot[e] < 0) continue;
        o->slot[o->n] = aslot[e];
        o->side[o->n] = aside[e];
        o->n++;
    }
    for (i = 0; i < 10; i++)
        if (occ[i] >= 0) { hs[nh] = occ[i]; hi[nh] = hidx[i]; nh++; }
    lbl_row_slots(o->n, o->side, nh, hs, hi, br, o->ridx);
}

/* keine Doppelbelegung: Plaetze frei und verschieden, (Seite, Zeilen-Index) ueber Menschen und Bots eindeutig */
static int s710_unique(const s710_rows *o, const int occ[10], const int hidx[10], int br)
{
    int used[2][LBL_ROWS_ALL], pl[10], i, k;
    memset(used, 0, sizeof used);
    memset(pl, 0, sizeof pl);
    for (i = 0; i < 10; i++)
        if (occ[i] >= 0) {
            int s = br ? 0 : occ[i];
            pl[i] = 1;
            if (used[s][hidx[i]]++) return 0;
        }
    for (k = 0; k < o->n; k++) {
        int s = br ? 0 : o->side[k];
        if (o->slot[k] < 0 || o->slot[k] > 9 || pl[o->slot[k]]++) return 0;
        if (o->ridx[k] < 0) continue;
        if (o->ridx[k] >= (br ? LBL_ROWS_ALL : LBL_ROWS_SIDE) || used[s][o->ridx[k]]++) return 0;
    }
    return 1;
}

static void s710_lobbyrows(void)
{
    lbr_roster r;
    s710_rows o, g;
    int occ[10], hidx[10], i, k, step;
    char nm[LBL_NAME_LEN];
    printf("S710 Bot-Zeilen der Lobby-Liste (W710)\n");
    for (i = 0; i < 10; i++) { occ[i] = -1; hidx[i] = 0; }
    occ[0] = 0; /* Host allein, Seite 0, Zeile 0 */
    lbr_clear(&r, 0x710u);
    lbr_add(&r, LBR_SIDE_ENEMY, LBR_VT_RANDOM, LBR_SK_VETERAN);
    lbr_add(&r, LBR_SIDE_ENEMY, LBR_VT_RANDOM, LBR_SK_VETERAN);
    lbr_add(&r, LBR_SIDE_ALLY, LBR_VT_RANDOM, LBR_SK_ACE);
    s710_compute(&r, occ, hidx, 0, 0, &o);
    /* wie Lauf L1: 0:P1/S1/Z0 1:P2/S1/Z1 2:P3/S0/Z1 */
    CHECK(o.n == 3 && o.slot[0] == 1 && o.side[0] == 1 && o.ridx[0] == 0 && o.slot[1] == 2 && o.side[1] == 1 &&
              o.ridx[1] == 1 && o.slot[2] == 3 && o.side[2] == 0 && o.ridx[2] == 1,
          "Host allein: %d Bots, P%d/S%d/Z%d P%d/S%d/Z%d P%d/S%d/Z%d", o.n, o.slot[0], o.side[0], o.ridx[0], o.slot[1],
          o.side[1], o.ridx[1], o.slot[2], o.side[2], o.ridx[2]);
    CHECK(s710_unique(&o, occ, hidx, 0), "Host allein: Doppelbelegung");
    /* Zeilen aus Sicht des Hosts (eigene Seite 0): 0 Mensch, 1 Verbuendeter, 5/6 Gegner */
    CHECK(lbl_row_bot(0, 0, 0, o.n, o.side, o.ridx) == -1 && lbl_row_bot(1, 0, 0, o.n, o.side, o.ridx) == 2 &&
              lbl_row_bot(2, 0, 0, o.n, o.side, o.ridx) == -1 && lbl_row_bot(5, 0, 0, o.n, o.side, o.ridx) == 0 &&
              lbl_row_bot(6, 0, 0, o.n, o.side, o.ridx) == 1 && lbl_row_bot(7, 0, 0, o.n, o.side, o.ridx) == -1,
          "Zeilen Host");
    CHECK(lbl_row_bot(-1, 0, 0, o.n, o.side, o.ridx) == -1 && lbl_row_bot(10, 0, 0, o.n, o.side, o.ridx) == -1,
          "Zeile ausserhalb");
    /* Gast tritt auf Seite 1 bei (Platz 1, Zeile 0): Bots ruecken nach, Gast sieht dieselben Plaetze/Zeilen */
    occ[1] = 1;
    hidx[1] = 0;
    s710_compute(&r, occ, hidx, 0, 0, &o);
    s710_compute(&r, occ, hidx, 1, 0, &g);
    CHECK(o.n == 3 && o.slot[0] == 2 && o.slot[1] == 3 && o.slot[2] == 4 && o.ridx[0] == 1 && o.ridx[1] == 2 &&
              o.ridx[2] == 1, "Beitritt: P%d/Z%d P%d/Z%d P%d/Z%d", o.slot[0], o.ridx[0], o.slot[1], o.ridx[1], o.slot[2],
          o.ridx[2]);
    CHECK(memcmp(&o, &g, sizeof o) == 0, "Host und Gast: gleiche Bot-Zeilen");
    CHECK(s710_unique(&o, occ, hidx, 0), "Beitritt: Doppelbelegung");
    /* Gast (eigene Seite 1): Zeilen 0..4 = Seite 1 -> Zeile 1/2 Gegner des Hosts, Zeile 6 Verbuendeter des Hosts */
    CHECK(lbl_row_bot(0, 1, 0, g.n, g.side, g.ridx) == -1 && lbl_row_bot(1, 1, 0, g.n, g.side, g.ridx) == 0 &&
              lbl_row_bot(2, 1, 0, g.n, g.side, g.ridx) == 1 && lbl_row_bot(6, 1, 0, g.n, g.side, g.ridx) == 2,
          "Zeilen Gast");
    /* Gast verlaesst: wieder wie vorher */
    occ[1] = -1;
    s710_compute(&r, occ, hidx, 0, 0, &o);
    CHECK(o.slot[0] == 1 && o.ridx[0] == 0 && o.slot[2] == 3 && o.ridx[2] == 1, "Verlassen: Bots ruecken zurueck");
    /* Luecke im Zeilen-Index der Menschen (0 und 2 auf Seite 0): Verbuendete bekommen 1 und 3 */
    occ[4] = 0;
    hidx[4] = 2;
    lbr_add(&r, LBR_SIDE_ALLY, LBR_VT_RANDOM, LBR_SK_RECRUIT);
    s710_compute(&r, occ, hidx, 0, 0, &o);
    CHECK(o.n == 4 && o.side[2] == 0 && o.ridx[2] == 1 && o.side[3] == 0 && o.ridx[3] == 3,
          "Luecke: Z%d Z%d", o.ridx[2], o.ridx[3]);
    CHECK(s710_unique(&o, occ, hidx, 0), "Luecke: Doppelbelegung");
    /* Seite voll: kein Zeilen-Index frei -> -1 (keine Zeile, kein Ueberschreiben) */
    {
        int bs[1] = { 0 }, hs[5] = { 0, 0, 0, 0, 0 }, hi[5] = { 0, 1, 2, 3, 4 }, ri[1];
        CHECK(lbl_row_slots(1, bs, 5, hs, hi, 0, ri) == 0 && ri[0] == -1, "Seite voll");
    }
    /* Battle Royal: ein Bereich 0..9, Seiten zaehlen nicht */
    for (i = 0; i < 10; i++) { occ[i] = -1; hidx[i] = 0; }
    occ[0] = 0;
    hidx[0] = 0;
    occ[1] = 1;
    hidx[1] = 1;
    lbr_clear(&r, 0x711u);
    for (k = 0; k < 4; k++) lbr_add(&r, LBR_SIDE_ENEMY, LBR_VT_RANDOM, LBR_SK_VETERAN);
    s710_compute(&r, occ, hidx, 0, 1, &o);
    CHECK(o.n == 4 && o.ridx[0] == 2 && o.ridx[1] == 3 && o.ridx[2] == 4 && o.ridx[3] == 5, "Battle Royal: Z%d..Z%d",
          o.ridx[0], o.ridx[3]);
    CHECK(lbl_row_bot(2, 0, 1, o.n, o.side, o.ridx) == 0 && lbl_row_bot(5, 1, 1, o.n, o.side, o.ridx) == 3 &&
              lbl_row_bot(1, 0, 1, o.n, o.side, o.ridx) == -1, "Battle Royal: Zeilen");
    CHECK(s710_unique(&o, occ, hidx, 1), "Battle Royal: Doppelbelegung");
    /* Zufallsfolgen Beitreten/Verlassen (Host fest auf Platz 0): nie doppelt, Host- und Gastsicht gleich */
    {
        unsigned st = 0x7101u;
        int bad = 0, diff = 0;
        lbr_clear(&r, 0x712u);
        for (k = 0; k < 6; k++) lbr_add(&r, k & 1 ? LBR_SIDE_ALLY : LBR_SIDE_ENEMY, LBR_VT_RANDOM, k % 3);
        for (i = 0; i < 10; i++) { occ[i] = -1; hidx[i] = 0; }
        occ[0] = 0;
        for (step = 0; step < 2000; step++) {
            int p, br = (step / 500) & 1, s, c[2] = { 0, 0 }, j;
            if (step % 500 == 0) /* Moduswechsel: Lobby neu (der Host vergibt die Zeilen-Indizes dann neu) */
                for (j = 1; j < 10; j++) occ[j] = -1;
            st = st * 1103515245u + 12345u;
            p = 1 + (int)((st >> 16) % 9u);
            if (occ[p] >= 0) {
                occ[p] = -1;
            } else {
                s = (int)((st >> 8) & 1u);
                for (j = 0; j < 10; j++) /* Zeilen-Index wie der Host: kleinster freier der Seite */
                    if (occ[j] >= 0 && (br || occ[j] == s)) c[0] |= 1 << hidx[j];
                for (j = 0; j < (br ? 10 : 5) && (c[0] >> j & 1); j++) {}
                if (j < (br ? 10 : 5)) { occ[p] = s; hidx[p] = j; }
            }
            s710_compute(&r, occ, hidx, 0, br, &o);
            s710_compute(&r, occ, hidx, 1, br, &g);
            if (!s710_unique(&o, occ, hidx, br)) bad++;
            if (memcmp(&o, &g, sizeof o) != 0) diff++;
            (void)c[1];
        }
        CHECK(bad == 0 && diff == 0, "Zufallsfolge: %d Doppelbelegungen, %d Abweichungen Host/Gast", bad, diff);
    }
    /* Name: "BOT <Staerke>", nur ASCII, hoechstens 15 Zeichen + NUL */
    lbl_name(nm, "Ace");
    CHECK(strcmp(nm, "BOT Ace") == 0, "Name Ace: %s", nm);
    lbl_name(nm, "Rekrut");
    CHECK(strcmp(nm, "BOT Rekrut") == 0, "Name Rekrut: %s", nm);
    lbl_name(nm, "\xC3\x84s");
    CHECK(strcmp(nm, "BOT s") == 0, "Name ohne ASCII: %s", nm);
    lbl_name(nm, "Godlike-Godlike-Godlike");
    CHECK(strlen(nm) == LBL_NAME_LEN - 1 && nm[LBL_NAME_LEN - 1] == 0 && memcmp(nm, "BOT Godlike-God", 15) == 0,
          "Name gekuerzt: %s", nm);
    lbl_name(nm, NULL);
    CHECK(strcmp(nm, "BOT") == 0, "Name ohne Staerke: %s", nm);
}
