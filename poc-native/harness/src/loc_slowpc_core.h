#pragma once
/* loc_slowpc_core.h - W859 SLOW-PC (GitHub #259): erkennt, dass der EIGENE Rechner im Netzspiel den Missionstakt nicht
 * haelt (und damit im Lockstep alle Mitspieler bremst). Reiner Kern ohne Spielspeicher, Log, Konfiguration oder
 * Zeichnung; Spiel (loc_slowpc.c), Launcher (launcher_gui_slowpc.c) und Selbsttest (tests/slowpc_selftest.c) binden
 * ihn ein. Quelltext ASCII.
 *
 * Messgroesse: Ticks und Wartezeit, keine Bildrate. Die LoC-Mission rechnet im Original 20 Spielschritte je Sekunde
 * (3 VBlank-Felder je Bild, 50 ms je Tick, LOC_BOOT 19.2). Im Lockstep laeuft jeder Rechner so schnell wie der
 * langsamste: der Bremser selbst wartet nie (die Eingaben der anderen liegen schon vor - sie warten auf ihn), die
 * anderen sammeln Stau-Bilder bzw. Wartezeit. Daher je Sekunde:
 *     eigener Rueckstand = Zeit - 50 ms x Ticks - Wartezeit (Stau auf Mitspieler/Netz) - 50 ms x Zusatzrahmen
 * (Wartezeit = groesserer Wert aus der Lockstep-Zuordnung W726 und 50 ms je Stau-Bild). Liegt die Zeit an Mitspielern
 * oder am Netz, steckt sie in der Wartezeit und zaehlt nicht. Aufholen (2 Schritte je Bild) ergibt einen negativen
 * Rueckstand = 0. Eine Sekunde zaehlt hoechstens LSPC_SEC_CAP ms (ein einzelner Haenger dominiert nie das Fenster).
 *
 * Schwellen (BERICHT_M2 "W859"):
 *  - an: im Fenster der letzten LSPC_WIN gueltigen Sekunden (mindestens LSPC_MIN_VALID) im Mittel >= LSPC_ON_AVG ms
 *    eigener Rueckstand je Sekunde (= hoechstens ~18,5 Ticks/s) UND in >= LSPC_ON_FRAC % der Sekunden >= LSPC_SEC_MS ms
 *    (dauerhaft, nicht eine Spitze). GTX 1060 (12.12.): Kampf 56 ms je Tick = 107 ms/s -> an; Mission 51 ms = 20 ms/s
 *    -> nicht (2 %, ein Tick je 2,5 s). Ein Haenger von 3 s fuellt hoechstens 3 Sekunden zu je 300 ms -> nicht.
 *  - aus: Mittel im Fenster < LSPC_OFF_AVG ms/s, Mission vorbei oder kein Netzspiel mehr.
 *  - Banner beim ersten Mal, danach hoechstens alle LSPC_COOL_MS (neue Episode innerhalb der Sperre: nur Datei/Log).
 *  - erste LSPC_WARM_TICKS Ticks einer Mission zaehlen nicht (Laden, Aufholen nach dem Start); Abtastluecken > LSPC_GAP_MS
 *    machen die Sekunde ungueltig (Laden, Fenster verschoben, Haltepunkt).
 *
 * Ursache: Engpass-Logik des Leistungsberichts (sbpr_bneck, W768) mit dem Tick als Ziel (50 ms) statt der Anzeigerate
 * und der GPU-Auslastung je Sekunde (Summe GPU-Zeit / Wandzeit) - so auch mit Zwischenbildern richtig. Nur Ursache,
 * nie Ausloeser.
 *
 * Datei fuer den Launcher (LSPC_FILE im Ausgabeordner, wie Perf-/Netzbericht-Ablage): eine Zeile mit Zahlen und festen
 * Codes (Zeitpunkt, Dauer, erreichte Ticks/s, Bilder/s, Ursache, Anteile, Einstellungen). Nie: Eingaben, Namen,
 * Adressen, Pfade. Bleibt lokal - nichts davon wird gesendet. */
#include <stddef.h>
#include <stdint.h>
#include "sb_perfrep_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LSPC_FILE "slow_pc.txt"
#define LSPC_TICK_MS 50u
#define LSPC_WIN 20          /* Fenster (gueltige Sekunden) */
#define LSPC_MIN_VALID 15    /* so viele gueltige Sekunden im Fenster mindestens */
#define LSPC_SEC_CAP 300u    /* je Sekunde hoechstens so viel eigener Rueckstand (ms) */
#define LSPC_SEC_MS 40u      /* "schlechte" Sekunde ab diesem Rueckstand (ms) */
#define LSPC_ON_AVG 75u      /* an: Mittel ms/s (~18,5 Ticks/s) */
#define LSPC_ON_FRAC 60u     /* ... und so viel % schlechte Sekunden */
#define LSPC_OFF_AVG 30u     /* aus: Mittel ms/s (~19,4 Ticks/s) */
#define LSPC_COOL_MS 300000u /* Banner hoechstens alle 5 min */
#define LSPC_WARM_TICKS 200u /* erste 10 s einer Mission */
#define LSPC_GAP_MS 1500u    /* Abtastluecke -> Sekunde ungueltig */

enum { LSPC_C_UNKNOWN = 0, LSPC_C_GPU, LSPC_C_CPU, LSPC_C_N };
/* Ereignisse von lspc_step (Bits) */
enum { LSPC_F_SEC = 1, LSPC_F_ON = 2, LSPC_F_OFF = 4, LSPC_F_BANNER = 8 };

typedef struct lspc_in {
    unsigned now_ms;  /* monotone Zeit */
    int active;       /* Netzspiel (>= 1 menschlicher Mitspieler) UND Mission laeuft im Lockstep, kein gehaltener Stillstand */
    uint32_t tick;    /* Lockstep-Tick (monoton je Mission, Ruecksprung = neue Mission) */
    uint32_t stallf;  /* Stau-Bilder gesamt (monoton) */
    uint32_t xtra;    /* Zusatzrahmen gesamt (monoton) */
    unsigned wait_ms; /* zugeordnete Wartezeit gesamt (monoton, W726 lnw_blame) */
} lspc_in;

typedef struct lspc_sec { /* eine abgeschlossene Sekunde */
    int valid;
    unsigned dt_ms, ticks, wait_ms, def_ms; /* def = eigener Rueckstand (gekappt) */
} lspc_sec;

typedef struct lspc_state {
    int have;
    unsigned t_last;
    uint32_t tick, stallf, xtra;
    unsigned wait;
    /* laufende Sekunde */
    unsigned s_t0, s_dt, s_ticks, s_wait, s_stall, s_xtra;
    int s_bad;
    /* Fenster der gueltigen Sekunden */
    unsigned short w_def[LSPC_WIN];
    unsigned short w_dt[LSPC_WIN], w_ticks[LSPC_WIN];
    int w_i, w_n;
    /* Episode */
    int on;
    unsigned on_t, banner_t;
    int banner_have;
    unsigned ep_dt, ep_ticks, ep_secs, ep_n; /* ep_n = Episoden dieser Sitzung */
} lspc_state;

void lspc_reset(lspc_state *s);  /* alles (Sitzung) */
/* Eine Abtastung (typisch 4x/s). Rueckgabe = LSPC_F_* ; sec (optional) = die eben abgeschlossene Sekunde. */
int lspc_step(lspc_state *s, const lspc_in *in, lspc_sec *sec);
/* Kennzahlen: Mittel des eigenen Rueckstands (ms/s) und Anteil schlechter Sekunden (%) im Fenster; Zahl gueltiger */
int lspc_window(const lspc_state *s, unsigned *avg_def, unsigned *bad_pct);
/* erreichte Ticks/s x10 der laufenden bzw. letzten Episode (inkl. der Fenster-Sekunden beim Einschalten) */
unsigned lspc_ep_tps10(const lspc_state *s);

/* Ursache aus der Bild-/Tick-Sammlung der langsamen Sekunden (a, wie Leistungsbericht) und den erreichten Ticks/s x10:
 * sbpr_bneck mit Tick-Ziel 50 ms; GPU-Anteil = GPU-Zeit je Bild an der Bildzeit (= Auslastung, auch mit Zwischenbildern).
 * Rueckgabe LSPC_C_*; *bneck = SBPR_B_* (optional), *cpu/*gpu = Anteile % (optional). vs = VSync an. */
int lspc_cause(const sbpr_acc *a, unsigned tps10, int vs, int *bneck, unsigned *cpu, unsigned *gpu);
const char *lspc_cause_name(int c); /* "gpu"/"cpu"/"unknown", NULL = ungueltig */

/* ---- Datei fuer den Launcher */
typedef struct lspc_rec {
    unsigned long long t;  /* Zeitpunkt (Unix-Sekunden, Beginn der Episode) */
    unsigned dur;          /* Sekunden langsam (Summe der Episoden dieser Sitzung) */
    unsigned n;            /* Episoden dieser Sitzung */
    unsigned tps10;        /* erreichte Spielschritte je Sekunde x10 (Soll 200) */
    unsigned fps10;        /* gezeigte Bilder je Sekunde x10 */
    int cause;             /* LSPC_C_* */
    int bneck;             /* SBPR_B_* */
    unsigned cpu, gpu;     /* Anteile % (Spiel-Thread Rechenarbeit, GPU-Auslastung; 0 = unbekannt) */
    int pre;               /* Grafik-Preset-Code (sb_gfx_preset_match, -1 eigene) */
    unsigned ipf, w, h, rs; /* Zwischenbilder (0 aus), Ausgabegroesse, Renderskalierung (0 auto) */
} lspc_rec;

int lspc_line(char *out, size_t cap, const lspc_rec *r);  /* Laenge, -1 = passt nicht */
int lspc_parse(const char *line, lspc_rec *r);            /* streng: 1 = gueltig */
/* Windows: dir = Ausgabeordner (utf8 = 1 UTF-8, sonst ACP). Schreiben ersetzt atomar (tmp + MoveFileEx). */
int lspc_file_write(const char *dir, int utf8, const lspc_rec *r);
int lspc_file_read(const char *dir, int utf8, lspc_rec *r); /* 1 = gueltige Zeile */
int lspc_file_delete(const char *dir, int utf8);

#ifdef __cplusplus
}
#endif
