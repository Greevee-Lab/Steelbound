/* loc_lsarb_game.h - LOC-LOCKSTEP-ARBITER: Anbindung an das Spiel (loc_lsarb_game.c), nur LoC-Profil. */
#pragma once

/* Nach loc_ls_install (loc_boot.c): Thunk @0x1D0BF bei loc_ls_arbiter=1 oder loc_sync=1; 1 = aktiv */
int loc_lsarb_install(void);
/* Ziel des Thunks; der Regelungs-Thunk der Lockstep-Haken (loc_lshook.c) springt ebenfalls hierher */
void loc_lsarb_reg_entry(void);
/* F3-Overlay: 1 = Lockstep-Mission laeuft (letzter Tick < 2 s), mode 1 = neuer Regler, lead = Vorlauf in Ticks,
 * tk = 1 wenn wir Taktgeber sind */
int loc_lsarb_hud(int *mode, int *lead, int *tk);
/* W577 F3: 1 = gerade Aufholen (Phase aktiv), *pace = Tempo in Prozent (200 = Original x2) */
int loc_lsarb_hud_catchup(int *pace);
/* W577 Netzbericht: Zaehler seit Prozessstart (Aufhol-Phasen, Bilder im Aufholen, Pufferwechsel rauf/runter,
 * Beinahe-Rauswuerfe); nur Zahlen, keine Eingaben. Ohne Lockstep-Mission alle 0. */
void loc_lsarb_counters(unsigned out[5]);
/* W726 NET-INDICATOR: Wartezeit je Spielerplatz (ms, monoton seit Prozessstart), in der nach einem Stau der Ring dieses
 * Platzes der knappste war (seine Rahmen kamen zuletzt), und Wartezeit auf alle Mitspieler zugleich (eigene Seite); self =
 * eigener Platz. Rueckgabe 1 = Lockstep-Mission laeuft (letzter Tick < 2 s). Nur Anzeige, keine Eingaben. */
int loc_lsarb_blame(unsigned ms[10], unsigned *all_ms, unsigned *tot_ms, int *self); /* tot_ms = Wartezeit insgesamt */
/* W859 SLOW-PC (#259), nur lesend: Lockstep-Tick, Stau-Bilder gesamt, Zusatzrahmen gesamt (alle Plaetze). 1 = Lockstep
 * aktiv (wie loc_lsarb_blame: Beobachtung an, Stand juenger als 2 s), sonst 0. */
int loc_lsarb_pace(unsigned *tick, unsigned *stallf, unsigned *xtra);
/* W726: Plaetze mit Netz-Mitspieler (Bitmaske, 0 = unbekannt) - nur diese zaehlen fuer die Zuordnung (Bots spiegeln den
 * eigenen Ring und haben keine Verbindung). */
void loc_lsarb_blame_peers(unsigned slot_mask);
