/* veh_oob.h - FIX(OOB-READ,W763, Nachfolger von OOB-CMP W321): Lesezugriff aus Spielcode auf eine
 * Seite, die die VEH-Notloesung BULKFIX nicht anlegen kann, wie das Lesen einer frisch angelegten,
 * genullten Seite ausfuehren.
 *
 * Eine Regel: Was BULKFIX im Normalfall liefert (Seite anlegen, Speicherwert 0, Befehl erneut
 * ausfuehren), liefert dieser Dekoder auch dort, wo das Anlegen scheitert (freier Rest einer
 * 64-KB-Granule hinter einer fremden Allokation; VirtualAlloc rundet die Reservierung auf die
 * Granule ab -> GLE 487). Behandelt werden nur reine Lesebefehle mit Speicheroperand, deren
 * Wirkung allein vom gelesenen Wert abhaengt:
 *   cmp m,imm (80/81/83 /7)   cmp m,r / cmp r,m (38/39/3A/3B)   test m,r (84/85)
 *   test m,imm (F6/F7 /0)     mov r,m (8A/8B)                    movzx/movsx r,m (0F B6/B7/BE/BF)
 * optional mit Praefix 66. Ergebnis: Zielregister bzw. Flags wie mit Speicherwert 0, EIP hinter den
 * Befehl. Andere Praefixe (Segment, lock, rep), Registeroperanden und ESP als Ziel: nicht behandelt.
 *
 * Anlaesse: M07/M17-Skript 0x4AD6E (cmp, GitHub #35, W321); Partikel mit NaN-Position in der
 * Zellenkarten-Abfrage FUN_00021EB0 @0x22064 (mov bl,[edx+eax*4+0x8100], GitHub #186, W763). */
#ifndef VEH_OOB_H
#define VEH_OOB_H

#include <windows.h>

/* b: mindestens n gueltige Befehlsbytes ab EIP (n >= 15 empfohlen). Aendert bei Erfolg nur
 * Zielregister bzw. EFlags in cx (EIP nicht). Rueckgabe: Befehlslaenge, 0 = nicht behandelt. */
unsigned veh_oob_read(CONTEXT *cx, const unsigned char *b, unsigned n);

/* Kurzname des behandelten Befehls fuer die Logzeile ("cmp", "mov", ...), "" wenn nicht behandelt. */
const char *veh_oob_read_kind(const unsigned char *b, unsigned n);

#endif
