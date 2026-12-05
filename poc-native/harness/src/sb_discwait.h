/* sb_discwait.h - W714 DISC-WAIT: fehlende Disc-Datei erkennen, auf die das Spiel endlos wartet.
 *
 * Xbox-Spiele (SB wie LoC, vgl. W275) wiederholen ein fehlgeschlagenes Oeffnen einer Datei auf D: ohne Pause, bis
 * es gelingt - auf der Konsole kaeme irgendwann die Meldung "Disc verschmutzt". Fehlt die Datei im Spielabbild (oder
 * im entpackten Ordner), haengt das Spiel deshalb ohne neues Bild und schreibt pro Sekunde Zehntausende gleiche
 * Logzeilen. Diese Zaehlung haelt die Folge gleicher Fehlversuche fest: Log nur beim 1., 10., 100., ... Versuch,
 * und der Haenger-Bericht kann den wahren Grund nennen. Eine Regel fuer SB und LoC, Windows und Wine gleich.
 * Reiner Zustand ohne Abhaengigkeiten (Selbsttest in iso_vfs_check --discwait-selftest). */
#ifndef SB_DISCWAIT_H
#define SB_DISCWAIT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Ab so vielen gleichen Fehlversuchen in Folge gilt: das Spiel wartet auf die Datei. */
#define SB_DW_MIN 100u
/* Der letzte Fehlversuch darf hoechstens so lange her sein (ms), sonst wartet das Spiel nicht mehr darauf. */
#define SB_DW_RECENT_MS 5000u

/* Fehlversuch auf D: (Pfad relativ zu D:, beliebige Schreibweise). Rueckgabe: Zahl der gleichen Fehlversuche in Folge
 * (1 = erster). now_ms = Zeitstempel (GetTickCount64), damit der Selbsttest ohne Warten auskommt. */
unsigned sb_dw_fail(const char *drel, unsigned long long now_ms);
/* Erfolgreiches Oeffnen auf D: beendet die Folge. */
void sb_dw_ok(void);
/* Logzeile fuer den n-ten Fehlversuch schreiben? (1, 10, 100, 1000, ... - nur Zehnerpotenzen.) */
int sb_dw_log_this(unsigned n);
/* Wartet das Spiel gerade auf eine fehlende Datei? 1 = ja (drel = Pfad relativ zu D:, *n = Versuche). */
int sb_dw_waiting(unsigned long long now_ms, char *drel, size_t cap, unsigned *n);

/* Selbsttest ohne Spiel: 0 = ok, sonst Fehlernummer (msg = Text). */
int sb_dw_selftest(char *msg, size_t cap);

#ifdef __cplusplus
}
#endif

#endif
