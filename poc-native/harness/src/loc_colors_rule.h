/* loc_colors_rule.h - W897 HANGAR 2b: VT-Farben fuer neue LoC-Piloten - Tabelle und Schreibregel (rein, ohne
 * Spielspeicher; Client loc_wpreset.c liest, Launcher launcher_hangar.c schreibt, Selbsttest Fall 74af).
 *
 * Ablage im Spiel (docs/VT_COLORS.md §1, B): Pilotblock +0x18, je VT 4 Patterns x 0x84 B = 11 Teile x (H, L, S) float.
 * Neuanlage (FUN_0010E290 -> FUN_00127890): alle 35 x 4 = Werksfarbe (Pattern-0-Wert des VT), danach speichert das Spiel.
 * Der Haken (loc_wpreset.c, 0x10E2CC) schreibt direkt danach die Eintraege dieser Tabelle - auch nach einem KIA in der
 * Kampagne (dort entsteht ein neuer Pilot auf demselben Weg).
 *
 * Tabelle (Text, eine Zeile je VT/Pattern, '#' = Kommentar): "VT Pattern v0 .. v32" - VT 0..31, Pattern 0..3, je Teil
 * H L S als Ganzzahl 0..100 wie das Menue EDIT VT COLOR, oder -1 = Werkswert dieses Patterns (aus dem Spiel). Ein Teil ist
 * entweder ganz Werk (alle drei -1) oder ganz Zahl. Schreibweise wie der Regler des Spiels (bitgleich):
 * float32(n * 0.01f + 0.0001f). Ungueltige Zeilen werden gezaehlt und uebersprungen (nichts halb). */
#ifndef LOC_COLORS_RULE_H
#define LOC_COLORS_RULE_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LCR_OFF 0x18u   /* im Pilotblock */
#define LCR_ENT 0x84u   /* je VT/Pattern */
#define LCR_NVT 35
#define LCR_NPAT 4
#define LCR_NV 33       /* 11 Teile x H/L/S */
#define LCR_MAXE 128    /* 31 VTs x 4 Patterns = 124 */
#define LCR_LINE 400

typedef struct {
    uint8_t vt, pat;
    int8_t v[LCR_NV]; /* 0..100, -1 = Werk */
} lcr_entry;

static float lcr_n2f(int n)
{
    return (float)((double)n * (double)0.01f + (double)0.0001f);
}

/* 1 = Eintrag, 0 = leer/Kommentar, -1 = Fehler */
static int lcr_parse_line(const char *s, lcr_entry *e)
{
    int vt, pat, i, k, n;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == 0 || *s == '#' || *s == '\r' || *s == '\n') return 0;
    memset(e, 0, sizeof *e);
    if (sscanf_s(s, "%d %d%n", &vt, &pat, &n) != 2 || vt < 0 || vt >= 32 || pat < 0 || pat >= LCR_NPAT) return -1;
    s += n;
    for (i = 0; i < LCR_NV; i++) {
        int v;
        if (sscanf_s(s, "%d%n", &v, &n) != 1 || v < -1 || v > 100) return -1;
        e->v[i] = (int8_t)v;
        s += n;
    }
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    if (*s) return -1;
    for (k = 0; k < 11; k++) { /* Teil ganz Werk oder ganz Zahl */
        const int f = (e->v[k * 3] < 0) + (e->v[k * 3 + 1] < 0) + (e->v[k * 3 + 2] < 0);
        if (f != 0 && f != 3) return -1;
    }
    e->vt = (uint8_t)vt;
    e->pat = (uint8_t)pat;
    return 1;
}

/* Zeile schreiben (ohne Zeilenende). Rueckgabe Laenge, -1 = passt nicht */
static int lcr_format_line(const lcr_entry *e, char *out, size_t cap)
{
    size_t o;
    int i, w = _snprintf_s(out, cap, _TRUNCATE, "%u %u", e->vt, e->pat);
    if (w < 0) return -1;
    o = (size_t)w;
    for (i = 0; i < LCR_NV; i++) {
        w = _snprintf_s(out + o, cap - o, _TRUNCATE, " %d", e->v[i]);
        if (w < 0) return -1;
        o += (size_t)w;
    }
    return (int)o;
}

/* Eintrag in den Pilotblock schreiben. fac = Werksfarben des Spiels (35 x 4 x 0x84 B) fuer -1, NULL = Werksteile
 * unveraendert lassen (die Neuanlage hat dort schon den Werkswert von Pattern 0). Rueckgabe 1 = Bytes geaendert. */
static int lcr_apply(uint8_t *blk, const lcr_entry *e, const uint8_t *fac)
{
    uint8_t *p = blk + LCR_OFF + ((uint32_t)e->vt * LCR_NPAT + e->pat) * LCR_ENT, before[LCR_ENT];
    int k, i;
    memcpy(before, p, LCR_ENT);
    for (k = 0; k < 11; k++) {
        if (e->v[k * 3] < 0) {
            if (fac) memcpy(p + k * 12, fac + ((uint32_t)e->vt * LCR_NPAT + e->pat) * LCR_ENT + (uint32_t)k * 12, 12);
            continue;
        }
        for (i = 0; i < 3; i++) {
            const float f = lcr_n2f(e->v[k * 3 + i]);
            memcpy(p + k * 12 + i * 4, &f, 4);
        }
    }
    return memcmp(before, p, LCR_ENT) != 0;
}

#endif
