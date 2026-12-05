/* loc_botpanel_rule.h - W715 BOT-OVERLAY-UX: reine Regeln des Bot-Panels (Shift+F6) - Zeilenaufbau, Gruppen, Tab
 * (ohne Overlay/Spielspeicher, Selbsttest tests/bot_selftest.c "s715"). Zeichnen/Eingabe: sb_overlay.c, Doku
 * docs/loc/LOC_BOT.md §17, docs/EINGABE.md §12b.
 *
 * Aufbau (Nutzer 4.12.: "nicht pro Zeile alle Einstellungen, es soll aufklappen"):
 *   Gruppe Gegner:       Kopf "GEGNER n/5 [+]", je Bot eine Zeile (Staerke · VT, Zahnrad, Entfernen)
 *   Gruppe Verbuendete:  Kopf "VERBUENDETE n/5 [+]", Bots
 *   (Battle Royal: eine Gruppe, alle Bots Gegner)
 *   Aufgeklappter Bot:   darunter die Unterzeilen Seite, Staerke, VT, Einzel-VT, Bewaffnung, Entfernen
 *   Aktionen:            + Bot, Auffuellen <Staerke>, Alle entfernen, Schliessen
 * Wer nur ansieht (Gast, Mission): keine Kopf-Plus, keine Aktionen ausser Schliessen, Unterzeilen ohne "Entfernen".
 * Bots erscheinen in der Gruppe ihrer Seite aus eigener Sicht (vside), in Listenreihenfolge. */
#pragma once

#define LBP_MAXROWS 24 /* 2 Koepfe + 9 Bots + 6 Unterzeilen + 4 Aktionen = 21 */

enum { LBP_R_HEAD = 0, LBP_R_BOT, LBP_R_SUB, LBP_R_ADD, LBP_R_FILL, LBP_R_CLEAR, LBP_R_CLOSE };
/* Unterzeilen eines Bots (Felder LBR_F_* aus loc_botroster.h, dazu Entfernen) */
enum { LBP_S_SIDE = 0, LBP_S_SKILL, LBP_S_VT, LBP_S_ONE, LBP_S_PRESET, LBP_S_REMOVE, LBP_S_N };
/* Gruppen fuer Tab: Gegner, Verbuendete, Aktionen */
enum { LBP_G_ENEMY = 0, LBP_G_ALLY, LBP_G_ACT };

typedef struct {
    unsigned char kind, grp; /* LBP_R_*, LBP_G_* */
    signed char bot;         /* Eintrag der Liste (BOT/SUB), Seite (HEAD: 0 Gegner / 1 Verbuendete aus eigener Sicht), sonst -1 */
    signed char sub;         /* LBP_S_* (SUB), sonst -1 */
} lbp_row;

static __inline void lbp_put(lbp_row *o, int *n, int cap, int kind, int grp, int bot, int sub)
{
    if (*n >= cap) return;
    o[*n].kind = (unsigned char)kind;
    o[*n].grp = (unsigned char)grp;
    o[*n].bot = (signed char)bot;
    o[*n].sub = (signed char)sub;
    (*n)++;
}

/* Zeilen bauen. nb Bots, vside[k] = Seite des Bots k aus eigener Sicht (0 Gegner, 1 Verbuendeter), br = Battle Royal,
 * exp = aufgeklappter Bot (-1 keiner), edit = 1 Host/offline in der Lobby. Rueckgabe: Zahl der Zeilen. */
static __inline int lbp_rows(int nb, const int *vside, int br, int exp, int edit, lbp_row *o, int cap)
{
    int n = 0, g, k, s, ng = br ? 1 : 2;
    if (exp < 0 || exp >= nb) exp = -1;
    for (g = 0; g < ng; g++) {
        int side = br ? 0 : g; /* Gruppe 0 = Gegner, 1 = Verbuendete */
        lbp_put(o, &n, cap, LBP_R_HEAD, g, side, -1);
        for (k = 0; k < nb; k++) {
            if (!br && (vside[k] & 1) != side) continue;
            lbp_put(o, &n, cap, LBP_R_BOT, g, k, -1);
            if (k != exp) continue;
            for (s = 0; s < LBP_S_N; s++) {
                if (s == LBP_S_SIDE && br) continue; /* Battle Royal: alle Gegner, Seite ohne Wirkung */
                if (s == LBP_S_REMOVE && !edit) continue;
                lbp_put(o, &n, cap, LBP_R_SUB, g, k, s);
            }
        }
    }
    if (edit) {
        lbp_put(o, &n, cap, LBP_R_ADD, LBP_G_ACT, -1, -1);
        lbp_put(o, &n, cap, LBP_R_FILL, LBP_G_ACT, -1, -1);
        if (nb > 0) lbp_put(o, &n, cap, LBP_R_CLEAR, LBP_G_ACT, -1, -1);
    }
    lbp_put(o, &n, cap, LBP_R_CLOSE, LBP_G_ACT, -1, -1);
    return n;
}

/* Zeile suchen (kind, bot, sub; -2 = beliebig). -1 = nicht da. */
static __inline int lbp_find(const lbp_row *o, int n, int kind, int bot, int sub)
{
    int i;
    for (i = 0; i < n; i++)
        if (o[i].kind == kind && (bot == -2 || o[i].bot == bot) && (sub == -2 || o[i].sub == sub)) return i;
    return -1;
}

/* Tab (dir +1) / Umschalt+Tab (dir -1): erste Zeile der naechsten bzw. vorigen Gruppe (umlaufend). Innerhalb einer
 * Gruppe springt Umschalt+Tab zuerst auf deren Anfang. */
static __inline int lbp_tab(const lbp_row *o, int n, int sel, int dir)
{
    int st[LBP_MAXROWS], ns = 0, i, cur = 0;
    if (n <= 0) return 0;
    if (sel < 0 || sel >= n) sel = 0;
    for (i = 0; i < n && ns < LBP_MAXROWS; i++)
        if (i == 0 || o[i].grp != o[i - 1].grp) st[ns++] = i; /* Gruppenanfaenge */
    for (i = 0; i < ns; i++)
        if (st[i] <= sel) cur = i;
    if (dir >= 0) return st[(cur + 1) % ns];
    if (st[cur] != sel) return st[cur];
    return st[(cur + ns - 1) % ns];
}

/* Nach einer Aenderung (Bot entfernt/hinzugefuegt, aufgeklappt) die Auswahl auf eine sinnvolle Zeile setzen:
 * gleiche Art/Bot/Unterzeile, sonst gleiche Art, sonst dieselbe Position (begrenzt). */
static __inline int lbp_keep(const lbp_row *o, int n, int kind, int bot, int sub, int old_sel)
{
    int i = lbp_find(o, n, kind, bot, sub);
    if (i >= 0) return i;
    if (kind == LBP_R_SUB) { i = lbp_find(o, n, LBP_R_BOT, bot, -2); if (i >= 0) return i; }
    if (kind != LBP_R_BOT && kind != LBP_R_SUB && kind != LBP_R_HEAD) { i = lbp_find(o, n, kind, -2, -2); if (i >= 0) return i; }
    if (old_sel >= n) old_sel = n - 1;
    return old_sel < 0 ? 0 : old_sel;
}
