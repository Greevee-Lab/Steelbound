/* loc_wsel_rule.h - W752 LOC-CRASH-67C55: Regeln fuer die Waffenwahl der Ausruestung von Line of Contact (rein, ohne
 * Spielspeicher; Selbsttest loc_net_selftest Teil W752, Spiel-Selbsttest loc_wsel_diag=2).
 *
 * Ausruestung (Szene 17; im Mehrspieler ARMS SELECTION nach VT SELECTION -> CUSTOM; Zustand [0x252270]): sechs Slots
 * +0x14..0x16 (Haupt) / +0x17..0x19 (Neben). Ist ein Slot geoeffnet (Zustand 3), laeuft je Bild FUN_00067B70:
 *
 *   1. local_18[20] auf dem Stapel = VT-Liste 0x285C20/0x285C24[vt*6] ohne die Waffen, die FUN_000CFC10 filtert
 *      (Waffendefinition +0xB Bit 0x10), bis einschliesslich Endezeichen 0xFE (0xFF = "leer" wird nie gefiltert);
 *      Rest 0.
 *   2. Suche der aktuellen Slot-Waffe cur (0x67C43..0x67C5C):   i = 0; while (local_18[i] != cur) i++;
 *      ohne Grenze. Danach Nachfolger local_18[i+1] (0xFF -> local_18[0]), Vorgaenger local_18[i-1] (i = 0 ->
 *      FUN_00066280, letzter Eintrag vor 0xFF). cur = 0xFF (leer) -> direkt Nachfolger local_18[0], Vorgaenger
 *      FUN_00066280 (Pfad 0x67C86).
 *
 * Die Werks-Ausruestung (Pilot-Neuanlage FUN_00127050 aus 0x2810B0[vt]) legt in 11 Slots von 9 VT-Typen eine Waffe
 * mit Bit 0x10 ab, die Schritt 1 herausfiltert: VT 11/12 Neben 1+2 (0x18/0x19), VT 16/17 Neben 2 (0x0F), VT 23 Haupt 2
 * (0x15), VT 24 Neben 2 (0x10), VT 25 Neben 2 (0x1E), VT 28 Neben 2 (0x20), VT 29 Neben 3 (0x1D). Genau diese Slots
 * sind fest (0x281140[vt][slot] = 1, Eingabe wird nicht ausgewertet) - die Suche laeuft trotzdem, findet cur nie und
 * liest ueber den 20-Byte-Puffer hinaus den Stapel aufwaerts, bis zufaellig ein Byte = cur ist (Xbox: Ergebnis
 * unbenutzt, harmlos) oder ueber das Stapelende hinaus nicht belegter Speicher kommt (Client: Zugriffsverletzung bei
 * 0x67C55; im Client liegen ueber der Suche nur ~380 Byte Stapel, Labor W752).
 *
 * Regel (wie W724/W740): Zugriff in der Tabelle (die 20 Byte, die das Spiel selbst gebaut hat) bitgleich; ausserhalb
 * wird nicht gelesen, "nicht gefunden" = definierter Ersatz wie ein leerer Slot (Pfad 0x67C86). */
#ifndef LOC_WSEL_RULE_H
#define LOC_WSEL_RULE_H

#include <stdint.h>

#define LOC_WSEL_BUF 20      /* local_18[20] in FUN_00067B70 ([esp+0x20..0x33]) */
#define LOC_WSEL_END 0xFEu   /* Endezeichen der VT-Listen */
#define LOC_WSEL_EMPTY 0xFFu /* Slot leer */

/* Index von cur im Puffer wie das Original (erster Treffer ab 0), nur innerhalb der 20 Byte; -1 = nicht gefunden.
 * Liegt cur im Puffer, ist das Ergebnis das des Originals. */
static __inline int loc_wsel_find(const uint8_t *buf, uint8_t cur)
{
    int i;
    for (i = 0; i < LOC_WSEL_BUF; i++)
        if (buf[i] == cur) return i;
    return -1;
}

/* Puffer wie Schritt 1 bauen: list bis einschliesslich 0xFE (hoechstens list_max Byte), Eintraege mit filt[w] != 0
 * weglassen (0xFF/0xFE nie), Rest 0. Rueckgabe: belegte Byte einschliesslich 0xFE; -1 = Liste ohne 0xFE in list_max
 * oder laenger als der Puffer (das Original wuerde dann ueber den Puffer schreiben). */
static __inline int loc_wsel_build(const uint8_t *list, int list_max, const uint8_t filt[256], uint8_t buf[LOC_WSEL_BUF])
{
    int i, n = 0;
    for (i = 0; i < LOC_WSEL_BUF; i++) buf[i] = 0;
    for (i = 0; i < list_max; i++) {
        uint8_t w = list[i];
        if (w != LOC_WSEL_END && w != LOC_WSEL_EMPTY && filt[w]) continue;
        if (n >= LOC_WSEL_BUF) return -1;
        buf[n++] = w;
        if (w == LOC_WSEL_END) return n;
    }
    return -1;
}

/* Laenge, die die ungeschuetzte Suche liest: Byte ab buf[1] bis zum ersten Treffer (einschliesslich) in mem[0..len)
 * (mem = Puffer + alles dahinter); -1 = kein Treffer in len Byte (das Original liefe weiter). Nur Labor/Selbsttest. */
static __inline int loc_wsel_orig_scan(const uint8_t *mem, int len, uint8_t cur)
{
    int i;
    if (len > 0 && mem[0] == cur) return 0;
    for (i = 1; i < len; i++)
        if (mem[i] == cur) return i;
    return -1;
}

#endif
