/* loc_gnd_rule.h - W854 ISSUE-252: Regeln fuer die Bodenpolygon-Abfrage der Einsink-Wirkung von Line of Contact (rein,
 * ohne Spielspeicher; Selbsttest loc_net_selftest Teil W854).
 *
 * FUN_00014640 ist die Wirkungsroutine Typ 15 (Tabelle 0x22D5C8, 32 Wirkungsplaetze ab 0x28AC28 zu 0x54 Byte, je Tick
 * aus FUN_00018CB0). Sie startet, wenn ein Kartenobjekt mit Modell 0x458 (Tabelle 0x22B3F8, Eintrag 40) zerstoert wird
 * (Schaden FUN_000CF2A0 -> Warteschlange 0x12280 -> 0x161B0), und laesst es schaukelnd einsinken; steht ein aktiver
 * Spieler (Maske [0x306830], Anzahl [0x3071A0]) auf einem Polygon eines Objekts mit Modell 0x458, sinkt es schneller
 * (0x146E6). Der Index des Bodenpolygons unter dem VT ist das Wort VT+0x740 (VT 0x5C50D0 + i * 0xAE8); 0x7FFF heisst
 * "kein Objekt-Polygon" (VT auf Gelaende - der Normalfall, im Labor alle 10 Spieler). Die Routine liest Objekttabelle
 * [0x2F70AC] + Index * 0x60 + 2 ohne Pruefung (0x146D0): auf der Xbox ein beliebiges Wort ~3 MB hinter der Tabelle im
 * flachen RAM, im Client liegt die Tabelle im Host-Speicher, dahinter kann nichts lesbar sein (Zugriffsverletzung beim
 * Lesen, Absturz game+000146d0, alle Clients im selben Tick). Das Fahrzeug-Update prueft dasselbe Feld an 0xB75CC selbst
 * auf 0x7FFF; 0xB6919 (W277) und 0x146D0 nicht.
 *
 * loc_gnd_in_table: Index (vorzeichenbehaftetes Wort, wie movsx) liegt in der Tabelle mit count Eintraegen.
 * loc_gnd_is_458: Ergebnis der Pruefung "Bodenpolygon gehoert zu Modell 0x458" mit Schutz: in der Tabelle wie das
 *   Spiel, ausserhalb (0x7FFF, negativ, >= Anzahl) "nein" - wie die eigene Pruefung des Spiels an 0xB75CC. */
#ifndef LOC_GND_RULE_H
#define LOC_GND_RULE_H

#include <stdint.h>

#define LOC_GND_NONE 0x7FFF      /* VT+0x740: kein Bodenpolygon */
#define LOC_GND_MODEL 0x458      /* Modell des schaukelnden Objekts (Wirkung Typ 15) */
#define LOC_GND_STRIDE 0x60u     /* Eintrag der Objekttabelle */

static __inline int loc_gnd_in_table(int16_t idx, uint32_t count)
{
    return (uint32_t)(int32_t)idx < count; /* negativ -> sehr gross */
}

/* table = Eintraege (count * 0x60 Byte), Modell-Wort bei +2. Ausserhalb wird nicht gelesen. */
static __inline int loc_gnd_is_458(const uint8_t *table, uint32_t count, int16_t idx)
{
    const uint8_t *e;
    if (!loc_gnd_in_table(idx, count)) return 0;
    e = table + (uint32_t)(int32_t)idx * LOC_GND_STRIDE + 2u;
    return (uint16_t)(e[0] | (e[1] << 8)) == LOC_GND_MODEL;
}

#endif
