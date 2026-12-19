/* launcher_wpreset.h - W873 LOADOUT-DEFAULTS (#263): Community-Standardbewaffnungen TYPE A/B/C fuer Line of Contact.
 *
 * Zwei Wege, eine Tabelle (<Programmordner>\data\loc_loadouts_community.txt, Format wie loc_wpreset_rule.h):
 *  - Option "Community default loadouts" (LoC > Tools): loc_wpreset=1 in user_loc.cfg, der Client setzt die Tabelle bei
 *    der Neuanlage eines Piloten (loc_wpreset.c). Standard aus (LWPL_DEFAULT_ON).
 *  - "Jetzt uebernehmen": schreibt die Tabelle ohne Spiel in die vorhandenen Pilotdateien (TDATA\43430009\*\CAMPUSER,
 *    LIVEUSER, LINKUSER) - nur TYPE A/B/C (loc_wpreset_file.h), vorher Sicherung jeder geaenderten Datei unter
 *    <hdd_LOC>\_backup\loadouts-<Zeit>\ (manifest.txt), "Rueckgaengig" stellt sie wieder her, solange die Datei seitdem
 *    unveraendert ist (sonst bleibt sie, Sicherung bleibt liegen).
 * Kern ohne Fenster (Selbsttest lwpl_selftest); Oberflaeche launcher_gui_wpreset.c. */
#ifndef LAUNCHER_WPRESET_H
#define LAUNCHER_WPRESET_H

#include <stddef.h>
#include <wchar.h>
#include "loc_wpreset_rule.h"

/* Nutzerentscheid offen (13.12.): Standard der Option fuer neue Piloten. Die einzige Stelle. */
#ifndef LWPL_DEFAULT_ON
#define LWPL_DEFAULT_ON 0
#endif
#define LWPL_KEY "loc_wpreset"
#define LWPL_MAXE 96

typedef struct {
    int files;      /* gefundene Pilotdateien */
    int written;    /* geschriebene (bzw. wiederhergestellte) Dateien */
    int unchanged;  /* Datei hatte die Tabelle schon (kein Schreiben, keine Sicherung) */
    int foreign;    /* Kopf/Signatur/Groesse unbekannt - nicht angefasst */
    int changed;    /* Rueckgaengig: Datei seit dem Uebernehmen veraendert - bleibt */
    int set, bad;   /* Saetze gesetzt / ungueltig (bleiben) - Summe ueber die Dateien */
} lwpl_res;

/* Tabelle lesen. Rueckgabe Zahl der Eintraege (0..LWPL_MAXE), -1 = nicht lesbar; *badlines = ungueltige Zeilen. */
int lwpl_table_load(const wchar_t *path, lwp_entry *e, int cap, int *badlines);
/* Pilotdateien unter hdd (TDATA\43430009\<Ordner>\{CAMPUSER,LIVEUSER,LINKUSER}), Pfade relativ zu hdd. */
int lwpl_find(const wchar_t *hdd, wchar_t rel[][160], int cap);
/* Uebernehmen. 0 = geschrieben (bk = Sicherungsordner), 1 = nichts zu tun (keine/fremde Dateien oder schon gleich),
 * -1 = Fehler (err; nichts geschrieben, falls die Sicherung scheiterte). */
int lwpl_apply(const wchar_t *hdd, const lwp_entry *e, int ne, wchar_t *bk, size_t bkcap, lwpl_res *r, char *err,
               size_t ecap);
/* W892: Sicherung ohne Pilotdateien (nur Manifest), wenn eine VT-Konfiguration aktiv wird, aber keine Pilotdatei
 * geaendert wurde - Rueckgaengig holt dann die vorher aktive Konfiguration. 0 = ok (bk), -1 = Fehler (err). */
int lwpl_bk_mark(const wchar_t *hdd, wchar_t *bk, size_t bkcap, char *err, size_t ecap);
/* Sicherungsordner <HDD>\_backup\loadouts-JJJJMMTT-hhmmss[-n] (auch der Hangar-Verlauf zeigt sie, hg_hist) */
#define LWPL_BKPFX L"loadouts-"
/* Juengste nicht rueckgaengig gemachte Sicherung. 1 = gefunden (bk), 0 = keine. */
int lwpl_undo_find(const wchar_t *hdd, wchar_t *bk, size_t bkcap);
/* Rueckgaengig (juengste Sicherung). 0 = ausgefuehrt (r->written/r->changed), 1 = keine Sicherung, -1 = Fehler. */
int lwpl_undo(const wchar_t *hdd, wchar_t *bk, size_t bkcap, lwpl_res *r, char *err, size_t ecap);
/* Aktiver LoC-Spielstandordner wie der Client (W434): Ersatzordner %LOCALAPPDATA%\Steelbound\loc_save, wenn dessen
 * Merkdatei auf orig zeigt, sonst orig. */
void lwpl_active_hdd(const wchar_t *orig, wchar_t *out, size_t cap);
/* Kern-Selbsttest in tmp (synthetische Tabelle + Pilotdatei). 0 = ok, sonst msg. */
int lwpl_selftest(const wchar_t *tmp, char *msg, size_t cap);

#endif
