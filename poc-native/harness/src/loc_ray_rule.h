/* loc_ray_rule.h - W724 LOC-GUARDPAGE: Regeln fuer den Kollisionsstrahl FUN_00094B90 von Line of Contact (rein,
 * ohne Spielspeicher; Selbsttest loc_net_selftest Teil W724).
 *
 * FUN_00094B90 (cdecl: von, nach (f32 x3, cm), 0, Klasse, ignoriertes Objekt, Flags) blendet das "ignorierte Objekt"
 * waehrend des Strahls aus: Modell-Id (Objekttabelle [0x2F70AC] + Index * 0x60 + 8) merken, 0xFFFF eintragen, am Ende
 * zurueckschreiben - ohne Bereichspruefung. Die Tabelle hat genau [0x30675C] Eintraege (eine Anforderung von
 * Anzahl * 0x60 Byte, FUN_00049DF0/FUN_0004A1A0). Aufrufer reichen auch Indizes ausserhalb der Tabelle durch (u16
 * Objekt+0x30 = 0x7FFF "kein Objekt", Festwert 0x1000 im Einschlag FUN_000D0F40). Auf der Xbox liest und schreibt das
 * ein beliebiges Wort im flachen RAM hinter der Tabelle und stellt es wieder her (keine Wirkung auf den Strahl); im
 * Client liegt die Tabelle im Host-Speicher, dahinter kann eine Schutzseite (0x80000001) oder nichts liegen.
 *
 * loc_ray_ign_in_table: Index liegt in der Tabelle (vorzeichenlos, also auch negative Indizes ausserhalb).
 * loc_ray_coord_ok: Strahl-Koordinate endlich und im Bereich, in dem das Spiel die Rasterzelle (cm * -1e-4, ftol)
 *   ohne Ueberlauf bildet; Grenze grosszuegig (1e8 cm = 1000 km, Karten sind <= 60 km).
 * loc_ray_guard_page_report: 0x80000001 (STATUS_GUARD_PAGE_VIOLATION) bekommt einen Absturzbericht, wenn die Stelle
 *   Gastcode ist (XBE-Bereich oder Code ausserhalb jedes DLL-Abbilds, wie W339) und die Adresse nicht im eigenen Stapel
 *   des Threads liegt (echtes Stapelwachstum). Code in DLL-Abbildern (eigene sb_emu.dll, System wie IsBadWritePtr)
 *   faengt selbst mit __try. */
#ifndef LOC_RAY_RULE_H
#define LOC_RAY_RULE_H

#include <stdint.h>

#define LOC_RAY_COORD_MAX 1.0e8f

static __inline int loc_ray_ign_in_table(uint32_t ign, uint32_t count)
{
    return ign < count;
}

static __inline int loc_ray_coord_ok(float v)
{
    return v == v && v <= LOC_RAY_COORD_MAX && v >= -LOC_RAY_COORD_MAX; /* NaN != NaN, +-Inf ausserhalb */
}

static __inline int loc_ray_point_ok(const float *p)
{
    return p && loc_ray_coord_ok(p[0]) && loc_ray_coord_ok(p[1]) && loc_ray_coord_ok(p[2]);
}

#define LOC_RAY_GUEST_LO 0x10000u   /* Gastabbild (XBE, privat geladen) */
#define LOC_RAY_GUEST_HI 0x2810000u

static __inline int loc_ray_guard_page_report(uint32_t fault_addr, uint32_t stack_lo, uint32_t stack_hi, uint32_t eip,
                                              int eip_in_image)
{
    int guest = (eip >= LOC_RAY_GUEST_LO && eip < LOC_RAY_GUEST_HI) || !eip_in_image;
    if (!guest) return 0;                                       /* DLL-Abbild (eigene, System): deren __try */
    if (fault_addr >= stack_lo && fault_addr < stack_hi) return 0; /* eigener Stapel: Wachstum */
    return 1;
}

#endif
