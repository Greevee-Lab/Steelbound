/* loc_botlobby_rule.h - W710 BOT-LOBBYLIST: reine Regeln fuer die Bot-Zeilen der System-Link-Lobby (ohne Spielspeicher,
 * Selbsttest tests/bot_selftest.c "W710"). Anbindung: loc_botlobby.c, Doku docs/loc/LOC_BOT.md §15.
 *
 * Die Lobby-Liste des Spiels (LoC 1.0) ordnet jeder Zeile einen Platz zu (FUN_000F83F0): Zeilen 0..4 = eigene Seite,
 * 5..9 = Gegenseite, gesucht wird der belegte Platz mit Seite Pilot+0x24 und Zeilen-Index Pilot+0x25 = Zeile (% 5);
 * Battle Royal (Modus 1): Zeilen 0..9, nur der Zeilen-Index zaehlt. Bots bekommen die kleinsten Zeilen-Indizes, die kein
 * Mensch derselben Seite (Battle Royal: kein Mensch) traegt, in Reihenfolge der Bot-Liste. */
#pragma once
#include <string.h>

#define LBL_ROWS_SIDE 5 /* Zeilen je Seite (Conquest/CTC) */
#define LBL_ROWS_ALL 10 /* Zeilen Battle Royal */
#define LBL_NAME_LEN 16 /* Pilot+0x28, 16 Byte mit NUL */

/* Zeilen-Index je Bot. bside[k] = Seite des Bots k (0/1), hside/hidx = Seite und Pilot+0x25 der nh Menschen.
 * out_idx[k] = Index oder -1 (Seite voll). Rueckgabe: Zahl der Bots mit Index. */
static __inline int lbl_row_slots(int nb, const int *bside, int nh, const int *hside, const int *hidx, int br, int *out_idx)
{
    int used[2][LBL_ROWS_ALL], k, j, n = 0, lim = br ? LBL_ROWS_ALL : LBL_ROWS_SIDE;
    memset(used, 0, sizeof used);
    for (j = 0; j < nh; j++) {
        int s = br ? 0 : (hside[j] & 1);
        if (hidx[j] >= 0 && hidx[j] < lim) used[s][hidx[j]] = 1;
    }
    for (k = 0; k < nb; k++) {
        int s = br ? 0 : (bside[k] & 1), r;
        out_idx[k] = -1;
        for (r = 0; r < lim; r++) {
            if (!used[s][r]) {
                used[s][r] = 1;
                out_idx[k] = r;
                n++;
                break;
            }
        }
    }
    return n;
}

/* Zeile row (0..9) -> Bot k oder -1, gleiche Zuordnung wie FUN_000F83F0 (own = eigene Seite). */
static __inline int lbl_row_bot(int row, int own, int br, int nb, const int *bside, const int *bidx)
{
    int k;
    if (row < 0 || row >= LBL_ROWS_ALL) return -1;
    for (k = 0; k < nb; k++) {
        if (bidx[k] < 0) continue;
        if (br) {
            if (bidx[k] == row) return k;
        } else if (row < LBL_ROWS_SIDE) {
            if ((bside[k] & 1) == (own & 1) && bidx[k] == row) return k;
        } else if ((bside[k] & 1) != (own & 1) && bidx[k] == row % LBL_ROWS_SIDE) {
            return k;
        }
    }
    return -1;
}

/* Pilotname der Bot-Zeile: "BOT <Staerke>" (Schrift des Spiels: nur druckbares ASCII, Rest entfaellt), immer mit NUL. */
static __inline void lbl_name(char out[LBL_NAME_LEN], const char *skill)
{
    int n = 4;
    memset(out, 0, LBL_NAME_LEN);
    memcpy(out, "BOT ", 4);
    for (; skill && *skill && n < LBL_NAME_LEN - 1; skill++) {
        unsigned char c = (unsigned char)*skill;
        if (c >= 0x20 && c < 0x7F) out[n++] = (char)c;
    }
    if (n == 4) out[3] = 0; /* ohne Staerke nur "BOT" */
}
