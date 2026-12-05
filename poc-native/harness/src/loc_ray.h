/* loc_ray.h - W724 LOC-GUARDPAGE: Kollisionsstrahl FUN_00094B90 von Line of Contact (Schutz, Aufruf, Selbsttest).
 * Regeln: loc_ray_rule.h. Installation: loc_boot.c (loc_xdk_internals, Bytevergleich). */
#ifndef LOC_RAY_H
#define LOC_RAY_H

#include <stdint.h>

#define LOC_RAY_FN 0x94B90u          /* FUN_00094B90 */
#define LOC_RAY_IGN_SITE 0x94C9Fu    /* Ausblenden des ignorierten Objekts (24 Byte bis 0x94CB7) */
#define LOC_RAY_IGN_RESUME 0x94CB7u
#define LOC_RAY_OBJT 0x2F70ACu       /* *: Objekttabelle, 0x60 je Eintrag */
#define LOC_RAY_OBJN 0x30675Cu       /* Eintraege der Objekttabelle */

/* Sprungziel fuer LOC_RAY_IGN_SITE (naked, nur ueber loc_boot.c installieren). */
void loc_ray_ign_guard(void);

/* Strahl des Spiels fuer eigenen Code (Bots): Koordinaten muessen endlich und im Bereich sein (loc_ray_point_ok),
 * sonst kein Aufruf, Rueckgabe 0 (kein Treffer). Sonst wie FUN_00094B90. */
int loc_ray_cast(const float *from, const float *to, int a3, uint32_t mask, int ignore, int flags);

/* Zaehler: Indizes ausserhalb der Tabelle (ohne Ausblenden) bzw. abgewiesene eigene Strahlen. */
uint32_t loc_ray_ign_outside_count(void);
uint32_t loc_ray_rejected_count(void);

/* DIAG (loc_ray_selftest=1): Strahl mit Grenz-/Ungueltig-Werten im laufenden Spiel (Missionsstart, Spiel-Thread).
 * Log "LOCRAY-SELFTEST: ok (n/n)" bzw. "FEHLER". Ohne Wirkung auf den Spielzustand. */
void loc_ray_selftest_run(void);

#endif
