#pragma once
/* launcher_start.h - W713 PROTON-DIAG: Start-Diagnose im Launcher (Steelbound.exe = Elternprozess von sb_ldr.exe).
 *
 *  - Je Spielstart schreibt der Launcher start_launcher.txt (Meilensteine launcher/settings/gamedata/spawn, PID und
 *    Erzeugungszeit des Spielprozesses) in den Log-Ordner; der Client schreibt start_game.txt (sb_mstone.h).
 *  - Waehrend das Spiel laeuft (1 s): kein neuer Meilenstein vor "menu" laenger als die Frist des Schritts
 *    (sb_ms_hang_limit_s) -> Haenger beim Start: eigener Bericht <crash>\<zeit>-hang (letzter Meilenstein, Dauer,
 *    compat, Kette, Log-Ende, Minidump des Kindprozesses, soweit MiniDumpWriteDump es kann - unter Wine teils nicht).
 *    Das Spiel wird NIE beendet; geht es danach weiter, bekommt der Bericht recovered.txt (zaehlt dann nicht).
 *  - Ende vor "menu" ohne geordnetes Ende/eigene Meldung -> Bericht start_fail (<zeit>-crash, info.txt "start_step:").
 *  - Naechster Launcher-Start: Lauf ohne beobachtetes Ende (Launcher war zu oder wurde mit beendet) und Spielprozess
 *    weg -> Auswertung aus beiden Dateien (Exitcode unbekannt).
 * Nichts wird hochgeladen; der opt-in-Datensatz (sb_crashtel) wird nur mit bestehender Zustimmung ergaenzt. */
#include <stddef.h>
#include "launcher_diag.h"
#include "sb_mstone.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char client[1100], logs[1100], crash[1100], data[1100];
    void *proc;                    /* Handle des Spielprozesses (gehoert dem Aufrufer) */
    unsigned long pid;
    unsigned long long cctime;     /* Erzeugungszeit des Spielprozesses */
    int game;                      /* 0 SB, 1 LoC */
    unsigned long long t0, prog_t; /* GetTickCount64: Start, letzter Fortschritt */
    char sig[96];                  /* Fortschritts-Kennung der Spiel-Datei */
    int done;                      /* menu erreicht: Beobachtung fertig */
    int hang_done;                 /* Haenger-Bericht geschrieben */
    char hang_name[64];
    unsigned ms_per_s;             /* Test: Laenge einer Frist-Sekunde in ms (0 = 1000) */
    sb_ms_state l, g;              /* Launcher-Teil / letzter gueltiger Stand des Spiels */
} lst_watch_t;

/* gamedata-Code (SB_MSG_*) fuer einen Abbild-/Ordnerpfad (UTF-8). */
unsigned lst_gamedata_code(const char *path_u8);
/* Start-Versuch: start_launcher.txt neu (launcher, settings, gamedata). logs = Log-Ordner (UTF-8). 1 = ok. */
int lst_launch_begin(const char *logs, int game, const char *image_u8);
/* Ergebnis des CreateProcess: spawn ok/fail (+ Kindprozess). */
void lst_launch_spawned(int ok, unsigned gle, void *proc);

void lst_watch_begin(lst_watch_t *w, const char *client, const char *logs, const char *crash, const char *data,
                     void *proc, int game);
/* Jede Sekunde: 1 = Haenger-Bericht gerade geschrieben (w->hang_name), 2 = Start vollstaendig, 0 = nichts. */
int lst_watch_tick(lst_watch_t *w, const ld_exit_t *x);
/* Prozess beendet: 1 = Startbericht geschrieben (name), 0 = keiner (Aufrufer macht ld_exit_report wie bisher),
 * -1 = Fehler. *ms = Schritt fuer den Datensatz (SB_MS_MENU = Start vollstaendig). */
int lst_watch_end(lst_watch_t *w, unsigned long code, const ld_exit_t *x, char *name, size_t cap, int *ms);
/* Naechster Launcher-Start: 1 = Startbericht aus dem vorigen Lauf geschrieben (name, *ms, *game). */
int lst_fallback(const char *client, const char *logs, const char *crash, const char *data, char *name, size_t cap,
                 int *ms, int *game);
/* Kurzkennung + DXVK fuer den Datensatz: aus der Spiel-Datei, sonst Erkennung des Launchers. */
void lst_compat_token(const sb_ms_state *g, char *out, size_t cap, int *dxvk);
/* Laeuft der Launcher unter Wine/Proton? (Hinweistexte nur dort) */
int lst_under_wine(void);
/* W857 (#253): Shader-Compiler-Probe des Prefix (nur unter Wine/Proton, sonst SB_CS_OK; einmal je Lauf). hr = HRESULT
 * der Probe, wine_ver = "7.0" usw. Rueckgabe SB_CS_*. */
int lst_shader_check(unsigned *hr, char *wine_ver, size_t cap);
/* 1 = mit diesem Zustand endet das Spiel beim Schritt shader (fehlend, ohne Export, zu alt). */
int lst_shader_blocks(int st);
/* Selbsttest: Zustand vorgeben (st < 0 = echte Probe). */
void lst_shader_sim(int st, unsigned hr, const char *wine_ver);
/* W866 (#262): Wie laeuft der Launcher? Windows, Proton (Steam/umu/Steam-Laufzeit-Container), reines Wine oder Wine in
 * einer Flatpak-Sandbox (Bottles, Wine von Flathub: FLATPAK_ID, /.flatpak-info oder die Exe liegt im
 * Dokument-Portal /run/user/<uid>/doc/... bzw. /run/flatpak/doc/...). Steam Deck: ein Doppelklick im Desktop-Modus
 * oeffnet die Exe mit so einer App; sie sieht nur diese eine Datei, nicht den Ordner daneben. */
enum { LST_RT_WINDOWS = 0, LST_RT_PROTON, LST_RT_WINE, LST_RT_FLATPAK };
int lst_runtime_kind(void);
/* 1 = reines Wine oder Flatpak (Hinweis "als Nicht-Steam-Spiel in Steam starten" sinnvoll). */
int lst_plain_wine(void);
/* Rein: Pfad (UTF-8, '/' oder '\\') liegt im Flatpak-Dokument-Portal. */
int lst_portal_path(const char *path);
/* Rein: eingebauter englischer Text, wenn neben Steelbound.exe weder lang\en.lang noch sb_ldr.exe zu finden ist
 * (Sprachdatei fehlt -> keine Uebersetzung moeglich). kind = LST_RT_*. Rueckgabe Laenge. */
int lst_alone_text(int kind, char *out, size_t cap);
/* Selbsttest (Laufzeit-Art, Portal-Pfade, Texte). */
void lst_alone_selftest(int *pass, int *fail);

/* Selbsttests: simulierte Abbrueche je Meilenstein, Abschuss, Haenger (Testprozess), Rueckfall beim naechsten Start. */
void lst_selftest(int *pass, int *fail);
#if defined(SB_LAUNCHER_SELFTEST) && SB_LAUNCHER_SELFTEST
/* Testprozess fuer lst_selftest (--w713-child <logs> hang|exit|recover <schritt>); nur im Selbsttest-Build. */
int lst_child_main(int argc, char **argv);
#endif

#ifdef __cplusplus
}
#endif
