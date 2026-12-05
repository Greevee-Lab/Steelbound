#pragma once
/* launcher_diag.h - W279 DIAG-CRASH: Launcher-Seite der Absturzberichte und das
 * Diagnosepaket (Logik ohne Fenster; Oberflaeche launcher_diag.inc).
 *
 *  - Beim Start: neuer Absturz-/Haenger-Bericht seit dem letzten Hinweis?
 *    (<crash>\last_seen.txt = zuletzt gemeldeter Ordner) -> Karte "The last
 *    session crashed" einmal, mit "Open report folder", "Report on GitHub"
 *    (ZIP des Berichts + vorbefuellte Issue-Seite, Anhang zieht der Spieler
 *    selbst hinein) und "Dismiss".
 *  - "Create diagnostic package": ZIP <Datenordner>\diagnostics\steelbound-
 *    diag-<zeit>.zip mit Systeminfo, Versionen, cfg-Abweichungen, Packs, den
 *    letzten 3 Client-Logs, den letzten 3 Absturzberichten und dem
 *    Belegungsprofil; keine Spielstaende, keine Eingaben, alles bereinigt
 *    (<data>/<client>, Benutzer-/Rechnername, Pfade).
 * Nichts wird hochgeladen. Pfade UTF-8. */
#include <stddef.h>
#include "sb_diagcore.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Ordner wie der Client: Profil/portabel = Datenordner\crash bzw. \logs,
 * legacy = <Client>\out\crash bzw. <Client>\out. data = Datenordner
 * (legacy: Client-Ordner). Jeder Ausgang darf NULL sein. */
void ld_dirs(const char *client_dir, char *crash, char *logs, char *data, size_t cap);
/* Test: feste Ordner statt ld_dirs (NULL = aus). */
void ld_test_dirs(const char *crash, const char *logs, const char *data);

/* Neuer Bericht seit dem letzten Hinweis: 1 + *e (neuester zaehlender). */
int ld_crash_new(const char *crash_dir, sb_crash_ent_t *e);
/* W720: zaehlender Bericht neuer als since ("" = jeder) - z. B. eigener Bericht des Clients aus dieser Sitzung,
 * obwohl der Exitcode geordnet aussieht. 1 + name (neuester). */
int ld_crash_since(const char *crash_dir, const char *since, char *name, size_t cap);
/* Hinweis gezeigt: last_seen.txt = name. 1 = ok. */
int ld_crash_mark_seen(const char *crash_dir, const char *name);
/* Kurzzeile aus info.txt ("reason" / "exception"). */
void ld_crash_summary(const char *crash_dir, const char *name, char *out, size_t cap);
/* ZIP des Berichtsordners neben dem Ordner (<crash>\<name>.zip). 1 = ok. */
int ld_crash_zip(const char *crash_dir, const char *name, char *zip, size_t cap);
/* Vorbefuellte "New issue"-Seite (bug_report.yml), keine Anhaenge. 1 = ok. */
int ld_issue_url(const char *crash_dir, const char *name, const char *zipname, char *url, size_t cap);
/* Nur https://github.com/<repo>/issues/new?... mit kodierten Zeichen. */
int ld_url_ok(const char *url);

typedef struct {
    char zip[1100];   /* fertige ZIP (UTF-8) */
    char dir[1100];   /* Ordner der ZIP */
    int files;
    unsigned long long bytes;
    int logs, crashes, profile;
    int repl;         /* Ersetzungen beim Bereinigen */
    int dropped;      /* entfernte Eingabe-Zeilen */
    int clean_hits;   /* Nachpruefung Benutzername/Profilpfad (soll 0) */
} ld_pkg_t;
/* Diagnosepaket bauen (packs_json UTF-8, darf NULL sein). 1 = ok. */
int ld_pkg_build(const char *client_dir, const char *packs_json, ld_pkg_t *r);
/* Systeminfo (OS, CPU, RAM, GPU+Treiber, Monitore) als Text. */
void ld_sysinfo(char *out, size_t cap);
/* W312 JOY-CALIB: Geraetezeilen (Joystick-Metadaten, NIE Eingabewerte) fuer
 * das naechste Paket als devices.txt; NULL = keine Datei. */
void ld_pkg_set_devices(const char *txt);

/* W644 EXIT-WATCH (GitHub #178): Der Launcher beobachtet das gestartete Spiel (1 s) und haelt fest, wie es
 * endete. Endet es ungeordnet, ohne dass der Client selbst einen Bericht geschrieben hat (harter Abbruch:
 * __fastfail/CRT, von aussen beendet, von Windows als "reagiert nicht" geschlossen, ...), legt der Launcher einen
 * Bericht <crash>\<zeit>-crash an (status fatal, info.txt mit Exitcode + Bedeutung + Fensterzustand,
 * log_tail.txt ohne Eingabe-Zeilen, bereinigt). Hat der Client in dieser Sitzung selbst einen Bericht
 * geschrieben, bekommt dieser nur exit.txt. Nichts wird hochgeladen. */
typedef struct {
    unsigned long code; /* Exitcode des Spielprozesses */
    int game;           /* 0 = Steel Battalion, 1 = Line of Contact */
    unsigned run_s;     /* Laufzeit in s */
    int win_seen;       /* Spielfenster gefunden */
    unsigned hung_s;    /* laengste ununterbrochene Zeit "reagiert nicht" (IsHungAppWindow, je s geprueft) */
    int hung_end;       /* letzte Pruefung vor dem Ende: reagiert nicht */
    int iconic_end;     /* letzte Pruefung vor dem Ende: minimiert */
} ld_exit_t;
typedef struct {
    void *proc;               /* Prozess-Handle (gehoert dem Aufrufer) */
    unsigned long pid;
    unsigned long long t0;    /* GetTickCount64 beim Start */
    char since[64];           /* neuester Bericht beim Start ("" = keiner) */
    void *hwnd;               /* Spielfenster (Klasse SB_NATIVE, gleicher Prozess) */
    unsigned long long hung_t0; /* Beginn "reagiert nicht" (0 = reagiert) */
    ld_exit_t x;
} ld_watch_t;
/* Bedeutung eines Exitcodes (EN); NULL = geordnetes Ende bzw. Startfehler mit eigener Meldung (0, 2, 5, 8). */
const char *ld_exit_meaning(unsigned long code);
/* Start beobachten (crash_dir UTF-8, darf leer sein). */
void ld_watch_begin(ld_watch_t *w, void *proc, const char *crash_dir);
/* Jede Sekunde, solange der Prozess laeuft: Fenster suchen, "reagiert nicht"/minimiert festhalten. */
void ld_watch_tick(ld_watch_t *w);
/* Prozess beendet: Bericht schreiben, falls noetig. Rueckgabe 0 = nichts (geordnet), 1 = neuer Bericht
 * (name = Ordnername), 2 = exit.txt im Bericht des Clients (name), -1 = Fehler. */
int ld_exit_report(const char *client_dir, const char *crash_dir, const char *logs_dir, const char *data_dir,
                   const char *since, const ld_exit_t *x, char *name, size_t cap);
/* W713: Ende des Client-Logs als <dir>\log_tail.txt (ohne Eingabe-Zeilen, bereinigt); 1 = geschrieben. */
int ld_write_log_tail(const char *dir, const char *logs_dir, const char *client_dir, const char *data_dir);
/* W713: Text bereinigen wie die Berichte (<data>/<client>, Benutzer-/Rechnername, Pfade); Anzahl Ersetzungen. */
int ld_sanitize(char *txt, size_t cap, const char *client_dir, const char *data_dir);
/* W713: "start_step" aus info.txt eines Berichts ("" = kein Startbericht). */
void ld_crash_start_step(const char *crash_dir, const char *name, char *out, size_t cap);
/* Selbsttests (reine Logik, Temp-Ordner): Erkennung + einmalig, Paket-Inhalt,
 * Bereinigung (Testpfade mit Benutzername), Eingabe-Zeilen, URL. */
void ld_selftest(int *pass, int *fail);

#ifdef __cplusplus
}
#endif
