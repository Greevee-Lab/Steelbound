/* loc_wpreset_rule.h - W873 LOADOUT-DEFAULTS (#263): Standard-Bewaffnungen TYPE A/B/C je VT fuer neue LoC-Piloten -
 * Regeln (rein, ohne Spielspeicher; Selbsttest loc_net_selftest Teil W873).
 *
 * Ablage im Spiel (B, Dekompilat; BERICHT_M2 "W873"): Pilotblock 0x131F0 B @0x727AE0 (Datei CAMPUSER/LIVEUSER/LINKUSER,
 * je Modus), +0x4854: 35 VT-Typen x 0x60 B = 4 Saetze x 12 u16. Satz 0..2 = TYPE A/B/C (WEAPON SETTING, Menuepunkte
 * 0x564..0x566 -> FUN_00065220), Satz 3 = CUSTOM (ARMS SELECTION im Mehrspieler, [0x7279DC] = 1). Felder je Satz:
 *   [0..2] Hauptwaffe = INDEX in der Liste 0x285C20[vt*6] (Rohliste bis 0xFE, 0xFF "leer" ist ein Eintrag)
 *   [3..5] Nebenwaffe = INDEX in der Liste 0x285C24[vt*6]
 *   [7]    Index in der vierten Liste 0x285C2C (bei allen VTs nur 0xFF)   [8],[9] Optionsteile (Item-ID, 0xFF leer)
 *   [10]   Zusatztank = INDEX in der Liste 0x285C28[vt*6] (Werte 0/1, FUN_00064CE0: Wert+1 = Zahl der Tanks)
 * Neuanlage (FUN_0010E290, alle Modi; Kampagne erst nach Server-OK): FUN_00127050 fuellt alle 4 Saetze mit der
 * Werks-Ausruestung 0x2810B0[vt] (FUN_00126F20 = Index der Waffe in der Liste), danach speichert das Spiel.
 *
 * Regel fuer einen Eintrag (Waffen-IDs wie loc_botload: Haupt 0..22, Neben 0..32, 0xFF leer; Tank 0 = 1 Tank,
 * 1 = 2 Tanks, 0xFF = keiner): fester Slot (0x281140[vt][slot]) = genau die Werkswaffe; freier Slot = leer oder eine
 * Waffe der Rohliste, die FUN_000CFC10 nicht filtert; Haupt- und Nebenslot 1 belegt (die Ausruestung kann sie nicht
 * leeren); Tank in der Tankliste. Doppelte Waffen sind erlaubt (die Ausruestung prueft das nicht; Tabelle aus echtem
 * Spiel). Gewicht sperrt das Spiel nicht (FUN_00065080 zeigt Summe freier Slots + 2 x Tanks nur an). Ungueltig ->
 * der Satz bleibt Werks-Ausruestung (nichts still korrigieren). */
#ifndef LOC_WPRESET_RULE_H
#define LOC_WPRESET_RULE_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LWP_NVT 35       /* VT-Typen im Pilotblock */
#define LWP_NSET 4       /* TYPE A, B, C, CUSTOM */
#define LWP_VT_BYTES 0x60
#define LWP_SET_U16 12
#define LWP_OFF 0x4854u  /* im Pilotblock */
#define LWP_TANK_FIELD 10
#define LWP_LIST_MAX 64
#define LWP_NONE 0xFFu

typedef struct {
    uint8_t vt;    /* 0..31 */
    uint8_t type;  /* 0..2 = TYPE A/B/C */
    uint8_t w[6];  /* Waffen-IDs H1 H2 H3 N1 N2 N3, 0xFF leer */
    uint8_t tank;  /* 0 = 1 Tank, 1 = 2 Tanks, 0xFF keiner */
} lwp_entry;

/* Spieltabellen eines VT (vom Aufrufer gefuellt: Spielspeicher oder loc.xbe). */
typedef struct {
    uint8_t list[3][LWP_LIST_MAX]; /* Rohlisten Haupt, Neben, Tank bis einschliesslich 0xFE */
    int n[3];
    uint8_t fixed[6];   /* 1 = Slot fest (0x281140) */
    uint8_t factory[6]; /* Werks-Ausruestung (0x2810B0) */
    uint8_t filt[2][LWP_LIST_MAX]; /* 1 = FUN_000CFC10 filtert Waffen-ID (Haupt/Neben) */
} lwp_vt;

/* Zeile "VT Typ H1 H2 H3 N1 N2 N3 Tank" (Typ A/B/C, Rest hex). 1 = Eintrag, 0 = leer/Kommentar (#), -1 = Fehler. */
static int lwp_parse_line(const char *s, lwp_entry *e)
{
    unsigned vt, v[7];
    char t;
    int i;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == 0 || *s == '#' || *s == '\r' || *s == '\n') return 0;
    if (sscanf_s(s, "%u %c %x %x %x %x %x %x %x", &vt, &t, 1, &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]) != 9) return -1;
    if (vt >= 32 || t < 'A' || t > 'C') return -1;
    for (i = 0; i < 7; i++)
        if (v[i] > 0xFF) return -1;
    e->vt = (uint8_t)vt;
    e->type = (uint8_t)(t - 'A');
    for (i = 0; i < 6; i++) e->w[i] = (uint8_t)v[i];
    e->tank = (uint8_t)v[6];
    return 1;
}

/* W892: eine Tabellenzeile lesen (Client und Launcher, ein Leser). Zeilen bis cap-1 Byte ohne '\n'.
 * 1 = Zeile in line, -1 = Zeile zu lang oder mit NUL (Rest bis '\n' verworfen, als ungueltig zaehlen; nie als
 * zweite Zeile weiterlesen - sonst wuerde das Ende eines langen Kommentars zum Waffensatz), 0 = Dateiende. */
static int lwp_read_line(FILE *f, char *line, int cap)
{
    int c = EOF, n = 0, bad = 0, any = 0;
    while ((c = fgetc(f)) != EOF) {
        any = 1;
        if (c == '\n') break;
        if (c == 0 || n >= cap - 1) bad = 1;
        else line[n++] = (char)c;
    }
    line[n] = 0;
    if (!any) return 0;
    return bad ? -1 : 1;
}

/* Index von id in der Rohliste (bis 0xFE), -1 = nicht enthalten (wie FUN_00126F20, aber mit Grenze). */
static int lwp_index(const uint8_t *list, int n, uint8_t id)
{
    int i;
    for (i = 0; i < n && list[i] != 0xFE; i++)
        if (list[i] == id) return i;
    return -1;
}

/* Satz nach der Regel bilden. idx[0..5] = Waffen-Indizes, *tidx = Tank-Index. 1 = gueltig; 0 = Grund in why. */
static int lwp_build(const lwp_entry *e, const lwp_vt *v, uint16_t idx[6], uint16_t *tidx, char *why, int cap)
{
    int s, k;
    if (why && cap > 0) why[0] = 0;
    for (s = 0; s < 6; s++) {
        const int b = s < 3 ? 0 : 1;
        const uint8_t w = e->w[s];
        if (v->fixed[s]) {
            if (w != v->factory[s]) {
                if (why) _snprintf_s(why, (size_t)cap, _TRUNCATE, "Slot %c%d fest %02X, Eintrag %02X", b ? 'N' : 'H', s % 3 + 1, v->factory[s], w);
                return 0;
            }
        } else if (w != LWP_NONE && (w >= LWP_LIST_MAX || v->filt[b][w])) {
            if (why) _snprintf_s(why, (size_t)cap, _TRUNCATE, "Slot %c%d Waffe %02X nicht waehlbar", b ? 'N' : 'H', s % 3 + 1, w);
            return 0;
        }
        if ((s == 0 || s == 3) && w == LWP_NONE) {
            if (why) _snprintf_s(why, (size_t)cap, _TRUNCATE, "Slot %c1 leer", b ? 'N' : 'H');
            return 0;
        }
        k = lwp_index(v->list[b], v->n[b], w);
        if (k < 0) {
            if (why) _snprintf_s(why, (size_t)cap, _TRUNCATE, "Slot %c%d Waffe %02X nicht in der Liste des VT", b ? 'N' : 'H', s % 3 + 1, w);
            return 0;
        }
        idx[s] = (uint16_t)k;
    }
    k = lwp_index(v->list[2], v->n[2], e->tank);
    if (k < 0) {
        if (why) _snprintf_s(why, (size_t)cap, _TRUNCATE, "Tank %02X nicht in der Tankliste", e->tank);
        return 0;
    }
    *tidx = (uint16_t)k;
    return 1;
}

/* Satz in den VT-Bereich des Pilotblocks schreiben (nur Felder 0..5 und 10; Optionen/Rest bleiben). */
static void lwp_store(uint8_t *vtblock, int type, const uint16_t idx[6], uint16_t tidx)
{
    uint8_t *p = vtblock + type * LWP_SET_U16 * 2;
    int s;
    for (s = 0; s < 6; s++) memcpy(p + s * 2, &idx[s], 2);
    memcpy(p + LWP_TANK_FIELD * 2, &tidx, 2);
}

#endif
