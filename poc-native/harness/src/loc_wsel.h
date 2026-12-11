/* loc_wsel.h - W752 LOC-CRASH-67C55: Waffenwahl der Ausruestung von Line of Contact (Schutz, Diagnose, Selbsttest).
 * Regeln: loc_wsel_rule.h. Installation: loc_boot.c (loc_xdk_internals, Bytevergleich). */
#ifndef LOC_WSEL_H
#define LOC_WSEL_H

#include <stdint.h>

/* Suche der Slot-Waffe in FUN_00067B70 (27 Byte 0x67C43..0x67C5D, Bytevergleich in loc_boot.c), Sprungziel naked. */
#define LOC_WSEL_SITE 0x67C43u
void loc_wsel_guard(void);

/* DIAG (loc_wsel_diag >= 1): Aufruf der Ausruestungs-Vorbereitung FUN_00067860 in
 * FUN_00068D80 (0x68D8F, call rel32, Spiel-Thread, einmal je Oeffnen der Ausruestung). */
#define LOC_WSEL_INIT_SITE 0x68D8Fu
void loc_wsel_init_hook(void);

/* Schalter uebernehmen (vor dem Setzen der Patches, loc_boot.c). */
void loc_wsel_init(void);

/* Zaehler: Suchen ohne Treffer im Puffer (nicht hinter den Puffer gelesen). */
uint32_t loc_wsel_miss_count(void);

#endif
