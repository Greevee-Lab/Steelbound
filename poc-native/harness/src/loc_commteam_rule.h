/* loc_commteam_rule.h - W760 LOC-VTSEL-DROP (GitHub #239): reine Regel fuer die COMM-Teamkanaele (LOC_BOOT §125).
 *
 * Das Spiel baut beim Missionsstart (FUN_000C3100 -> FUN_000708B0) je Platz i eine Zeile von 5 Kanaelen
 * chan[i*5 + k] = Platz (bzw. -1): alle Plaetze j < n mit gleichem Byte in der LOBBY-Seitentabelle *0x37A4E4 (4 B je Platz),
 * in Platzreihenfolge, der eigene Platz eingeschlossen (FUN_000709E0 liefert fuer ihn -1). Weder die Teilnehmermaske der
 * Mission ([0x306830]) noch das Team des VT ([0x5C515C + i*0xAE8], aus dem Pilotdatensatz +0x24) gehen ein. Anruf und
 * Live-Cam (FUN_0007A860/FUN_0007ACF0) folgen nur dieser Tabelle.
 *
 * Regel ab W760: Platz j bleibt in der Zeile von i (j != i) nur, wenn zusaetzlich beide in der Maske stehen und beide VTs
 * dasselbe Team haben; die Zeile wird in derselben Reihenfolge zusammengeschoben (wie FUN_000708B0 sie ohne den
 * Geisteintrag gebaut haette), Rest -1. Der eigene Eintrag bleibt. Die Regel ist symmetrisch (j in i <=> i in j), das braucht
 * FUN_00070A00 (Rueckweg des Anrufs). Bot-Plaetze behalten ihre bisherige Zugehoerigkeit (Seitentabelle unveraendert
 * als Vorbedingung) - es faellt nur weg, was ueber die Teamgrenze ginge oder nicht mehr im Match ist.
 * Kein Spielzugriff; loc_commteam.c liest/schreibt den Spielspeicher, loc_net_selftest "W760" prueft die Regel. */
#ifndef LOC_COMMTEAM_RULE_H
#define LOC_COMMTEAM_RULE_H

#include <stdint.h>

#define LCT_SLOTS 10
#define LCT_CH 5

/* chan: LCT_SLOTS*LCT_CH Eintraege (wird veraendert), n = Spielerzahl [0x3071A0] (hoechster Platz + 1), mask = [0x306830],
 * team[i] = VT-Team je Platz. Rueckgabe: Zahl der entfernten Eintraege (0 = Tabelle unveraendert). */
static int lct_filter(int32_t *chan, int n, uint32_t mask, const uint16_t *team)
{
    int i, k, removed = 0;
    if (n < 0) n = 0;
    if (n > LCT_SLOTS) n = LCT_SLOTS;
    for (i = 0; i < n; i++) {
        int32_t keep[LCT_CH];
        int m = 0;
        int ia = (mask >> i) & 1u;
        for (k = 0; k < LCT_CH; k++) {
            int32_t j = chan[i * LCT_CH + k];
            if (j < 0) continue;
            if (j == i || (j < n && ia && ((mask >> j) & 1u) && team[j] == team[i]))
                keep[m++] = j;
            else
                removed++;
        }
        for (k = 0; k < LCT_CH; k++) chan[i * LCT_CH + k] = k < m ? keep[k] : -1;
    }
    return removed;
}

#endif
