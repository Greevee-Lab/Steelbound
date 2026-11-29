#pragma once
/* sb_quick.h - W590 SB-QUICKSTART (GitHub #162): schneller ins Cockpit ueber das ESC-Menue.
 *
 *   In der Mission:  "Return to main menu" (mit Rueckfrage) = derselbe Weg wie das Spiel bei
 *                    CONFIG -> BACK TO TITLE (XLaunchNewImage -> Client-Neustart, W186); das Kind
 *                    fuehrt sich selbst vom Titel ins Hauptmenue (sb_mauto, nur bis Szene 1).
 *   Titel/Hauptmenue: "Quick start" (Training oder Mission 01): neuer Pilot im LETZTEN Speicherplatz
 *                    (user07.sav = DATA-007). Vorher wird dieser Platz gesichert
 *                    (<hdd>\_backup\quickstart-<zeit>\user07.sav) und geleert. Den Platz waehlt das Spiel
 *                    selbst (FUN_000CFF80: erster freie Platz 0..7 per FUN_000C6540); waehrend des Quick
 *                    starts meldet ein Aufruf-Patch an genau dieser Stelle die Plaetze 0..6 als belegt.
 *                    Die Menues fuehrt sb_mauto (W272) mit Zustands-Ankern wie der Alpha-Teststart.
 * Andere Spielstaende werden nie geoeffnet, verschoben oder geschrieben. Ohne Nutzung: kein Patch,
 * keine Wirkung (Standardpfad bitgleich). */
#ifdef __cplusplus
extern "C" {
#endif

enum { SBQ_CTX_NONE = 0, SBQ_CTX_RETURN = 1, SBQ_CTX_QUICK = 2 };
enum { SBQ_REQ_NONE = 0, SBQ_REQ_RETURN = 1, SBQ_REQ_TRAINING = 2, SBQ_REQ_MISSION1 = 3 };

#define SBQ_LAST_SLOT 7 /* user07.sav, im Spiel DATA-007 */

/* Kontext fuer den ESC-Menue-Eintrag (aus jedem Thread). */
int sb_quick_ctx(void);
/* 1 = letzter Speicherplatz belegt (user07.sav vorhanden), 0 = leer. */
int sb_quick_last_slot_used(void);
/* Auswahl aus dem ESC-Menue merken; ausgefuehrt im naechsten sb_quick_tick (Spiel-Thread). */
void sb_quick_request(int req);
/* Je Swap (hooks_d3d, Spiel-Thread), vor sb_mauto_tick. */
void sb_quick_tick(void);
/* Nach sb_mauto_init (emu_main): Kind nach "Return to main menu" -> Fuehrung ins Hauptmenue. */
void sb_quick_init(void);

#ifdef __cplusplus
}
#endif
