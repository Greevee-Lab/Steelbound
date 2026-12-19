/* loc_gnd.h - W854 ISSUE-252: Einsink-Wirkung FUN_00014640 von Line of Contact, Bodenpolygon-Index ausserhalb der
 * Objekttabelle (Absturz game+000146d0). Regeln: loc_gnd_rule.h. Installation: loc_boot.c (Bytevergleich). */
#ifndef LOC_GND_H
#define LOC_GND_H

#include <stdint.h>

/* Pruefung "Spieler steht auf Modell 0x458" (24 Byte 0x146C1..0x146D8), Sprungziel naked. */
#define LOC_GND_SITE 0x146C1u
/* W885 LOC-XBE-CLEAN: SHA-256 der 24 Originalbytes (Patch-Pruefung loc_boot.c, Selbsttest gegen loc.xbe) */
#define LOC_GND_SITE_SHA "774a10e8ba776ebffb65926718cb4d38ca1dc8dd60fc5d13e0142d8f5ae288b0"
void loc_gnd_guard(void);

/* Schalter uebernehmen (vor dem Setzen des Patches). Rueckgabe 1 = Patch setzen (Schutz oder DIAG). */
int loc_gnd_init(void);

/* DIAG/TEST (loc_gnd_diag, loc_gnd_test; sonst sofort zurueck): je Lockstep-Tick aus der Bot-Entnahme (loc_bot.c,
 * Spiel-Thread). Je Karte Objekte mit Modell 0x458 und VT+0x740 je Platz; TEST: loc_gnd_test Ticks danach alle Objekte
 * mit Modell 0x458 ueber die Schadensfunktion des Spiels zerstoeren (startet die Wirkung Typ 15, nur Labor). */
void loc_gnd_tick(uint32_t tick);

#endif
