#pragma once
/* sb_perfrep_core.h - W768 PERF-REPORT: anonymer Leistungs- und Hardwarebericht (nur mit eigener Zustimmung).
 *
 * Reiner Kern (keine Spiel-/Renderer-Abhaengigkeit; Spiel, Launcher und Selbsttests binden ihn ein):
 *   - Phasen-Sammler (sbpr_acc): Bildzeit-Histogramm, Spitzen, gehaltene Bilder, Tick-Anteile (Spiel/Render/Present),
 *     GPU-Zeit, Kontext (Bots, Einheiten, Spieler, Zwischenbilder) - nur Summen und Zaehler, keine Werte je Bild;
 *   - Auswertung (sbpr_stats_of): Mittel, p50/p95/p99, 1 %/0,1 % Lows, Engpass-Hinweis (sbpr_bneck);
 *   - Problemfenster (sbpr_pwin_*): Sekunden mit p95 > 1,5 x Zielbildzeit, ab 3 in Folge ein Fenster (hoechstens SBPR_PW);
 *   - Berichtszeile ({"t":"perf_report","r":{...}}, steelnet PROTOKOLL.md "W768") und lesbare Vorschau (Launcher);
 *   - Warteschlange perf_report_q.txt (Spiel) / Versand-Ablage perf_report_send.txt (Launcher) - eigene Dateien je
 *     Zustimmung: Abschalten loescht genau diese, der Netzbericht (W496) bleibt unberuehrt und umgekehrt.
 *
 * Nie im Bericht: Eingaben, Bilder, Dateien, Pfade, Namen, Konto/Gamertag, Adressen, Rechnername, Seriennummern/IDs,
 * Chat. Kennung: eine je Bericht neue Zufallszahl (8 hex), keine Geraete-ID. Hardware nur grob (Modellnamen,
 * Kernzahl, RAM in GB, OS-Build, Aufloesung/Hz), Einstellungen als feste Codes. Quelltext ASCII. */
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SBPR_QFILE "perf_report_q.txt"     /* Warteschlange des Spiels */
#define SBPR_SFILE "perf_report_send.txt"  /* Versand-Ablage des Launchers */
#define SBPR_QLINE 2200                    /* hoechste Zeilenlaenge (Dienst: Bericht bis 2048 Byte) */
#define SBPR_Q 3                           /* Zeilen in Warteschlange/Ablage (aelteste fallen weg) */
#define SBPR_PW 4                          /* Problemfenster je Bericht */
#define SBPR_NB 156                        /* Histogramm-Faecher (Bildzeit) */
#define SBPR_PW_MIN_S 3                    /* schlechte Sekunden in Folge fuer ein Problemfenster */

enum { SBPR_PH_MENU = 0, SBPR_PH_MISSION, SBPR_PH_COMBAT, SBPR_PH_N };
enum { SBPR_B_NONE = 0, SBPR_B_OK, SBPR_B_CPU_EMU, SBPR_B_CPU_BOTS, SBPR_B_RENDER, SBPR_B_GPU, SBPR_B_PACING, SBPR_B_N };
enum { SBPR_G_SB = 1, SBPR_G_LOC = 2 };

typedef struct {
    unsigned hist[SBPR_NB];   /* Bildzeiten */
    unsigned frames, held;    /* Bilder, gehaltene/verfallene Zwischenbilder */
    unsigned sp50, sp100, sp250; /* Bildzeiten > 50/100/250 ms */
    double ft_sum, tgt_sum, pres_sum; /* Summe Bildzeit, Zielbildzeit, Present-Aufruf (ms) */
    unsigned ticks;
    double t_period, t_busy, t_game, t_render, t_interp, t_pres; /* Spiel-Tick (ms) */
    unsigned gn;
    double g_sum;             /* GPU-Zeit je gezeigtem Bild (ms) */
    unsigned ctx_n, ip_n;     /* Kontextproben (je s), davon mit Zwischenbildern */
    unsigned bots_max, units_max, players_max;
    double bots_sum, units_sum, bot_us_sum; /* Summen fuer Mittel; Bot-Kosten p95 (us) je Tick */
    double secs;
} sbpr_acc;

typedef struct {
    int on;                   /* genug Daten (>= 1 s, >= 30 Bilder) */
    unsigned secs, frames;
    unsigned mean, p50, p95, p99, low1, low01, tgt; /* Bildzeit in 0,1 ms (low = Mittel der langsamsten 1 % / 0,1 %) */
    unsigned sp50, sp100, sp250, held;
    unsigned cpu, emu, rnd, pres, gpu; /* Anteile in %: Spiel-Thread belegt, davon Emulation/Spiel, Render+Zwischenbilder,
                                        * Present-Aufruf je Bild, GPU-Zeit je Bild (an der Bildzeit; 0 = unbekannt) */
    int gpu_known;
    int bneck;                /* SBPR_B_* */
    unsigned bots, units, players; /* Hoechstwerte */
    unsigned ip;              /* Anteil der Proben mit Zwischenbildern (%) */
} sbpr_stats;

typedef struct {
    int phase;                /* SBPR_PH_* */
    sbpr_stats st;
} sbpr_win;

typedef struct {
    int bad;                  /* schlechte Sekunden in Folge */
    sbpr_acc run;             /* deren Summe */
    int phase;
    int n;
    sbpr_win w[SBPR_PW];
} sbpr_pwin;

typedef struct {
    char id[9];               /* Zufall je Bericht */
    char ver[17];
    int ed;                   /* 1 community, 2 private */
    int game;                 /* SBPR_G_* */
    unsigned dur;             /* Sitzungsdauer (s) */
    /* Hardware (grob) */
    char cpu[49], gpu[49], drv[24], os[16], cmp[21];
    unsigned cores, thr, gven, ram, vram, dw, dh, hz; /* W780: vram = Klasse in GB (sbpr_vram_class), 0 = unbekannt */
    /* Einstellungen (Codes) */
    int pre;                  /* Preset-Code 0..6, -1 eigene Einstellung */
    unsigned bw, bh, rs, aa, ipf, vs, wm, rthr, tick, xb; /* tick = Grundtakt (game_tick, Menue), wie vor W858 */
    /* W858: Spieltakt je Abschnitt (Menue, Mission, Kampf): Soll in Hz (LoC-Mission 20, Menue 30, SB 30/25) und gemessene
     * Spiel-Ticks je Sekunde x10 (0 = keine Daten) - "tick" allein meldete 30 auch fuer die 20-Hz-Mission */
    unsigned tk[SBPR_PH_N], tkm[SBPR_PH_N];
    /* Start und Laden (ms): Launcher-Start bis Fenster, Spiel: Abbild gelesen, Shader-Probe, erstes Bild, Hauptmenue */
    unsigned bt[5];
    unsigned ld[3];           /* Missions-/Matchstarts: Anzahl, Mittel, Hoechstwert (ms) */
    unsigned lw[3];           /* LoC: davon Warten auf andere Spieler (Anzahl, Mittel, Hoechstwert ms) */
    sbpr_stats ph[SBPR_PH_N];
    int npw;
    sbpr_win pw[SBPR_PW];
} sbpr_report;

/* ---- Sammler (rein) */
void sbpr_acc_frame(sbpr_acc *a, double ft_ms, double pres_ms, unsigned held, double tgt_ms);
void sbpr_acc_tick(sbpr_acc *a, double period, double busy, double game, double render, double interp, double pres);
void sbpr_acc_gpu(sbpr_acc *a, double ms);
void sbpr_acc_ctx(sbpr_acc *a, unsigned bots, unsigned units, unsigned players, double bot_us, int ip);
void sbpr_acc_merge(sbpr_acc *d, const sbpr_acc *s);
int sbpr_bin(double ft_ms);           /* Fach einer Bildzeit */
double sbpr_bin_ms(int b);            /* Mitte eines Fachs (ms) */
void sbpr_stats_of(const sbpr_acc *a, int vs, sbpr_stats *o); /* vs = VSync an (Engpass-Hinweis) */
/* Engpass aus den Kennzahlen (Bildzeit 0,1 ms, Anteile %: emu/rnd = Rechenarbeit des Spiel-Threads ohne Present,
 * pres = Present-Aufruf an der Bildzeit, gpu = GPU-Zeit an der Bildzeit, bot_share = Bot-Kosten am Tick). vs = VSync an. */
int sbpr_bneck(unsigned mean, unsigned p95, unsigned tgt, unsigned emu, unsigned rnd, unsigned pres, unsigned gpu,
               int gpu_known, unsigned bot_share, int vs);
const char *sbpr_bneck_name(int b);   /* NULL = ungueltig */
/* W858: Soll-Spieltakt (Hz) eines Abschnitts: LoC-Mission/-Kampf = loc_hz (Original 20 Hz), sonst base_hz (game_tick) */
unsigned sbpr_tick_nominal(int loc, int phase, unsigned base_hz, unsigned loc_hz);
/* W858: gemessene Spiel-Ticks je Sekunde x10 eines Abschnitts (0 = keine Daten) */
unsigned sbpr_tick_measured(const sbpr_acc *a);
const char *sbpr_ph_name(int p);
int sbpr_sec_bad(const sbpr_acc *sec); /* eine Sekunde: mehr als 5 % der Bilder ueber 1,5 x Ziel (= p95 > 1,5 x Ziel) */
/* Problemfenster: je Sekunde (sec = Summe dieser Sekunde, phase = SBPR_PH_*); flush = Sitzungsende */
void sbpr_pwin_sec(sbpr_pwin *p, const sbpr_acc *sec, int phase, int vs);
void sbpr_pwin_flush(sbpr_pwin *p, int vs);

/* ---- Bericht */
void sbpr_clean_model(const char *in, char *out, int cap); /* Modellname: [A-Za-z0-9 ()@._+/-], (R)/(TM) weg, max cap-1 */
/* W780: Grafikspeicher (MB, 0 = unbekannt) -> grobe Klasse = Obergrenze in GB: 2, 4, 6, 8, 12, 16, 24 (24 = ueber 16 GB);
 * 0 = unbekannt. Kleine Toleranz (128 MB) ueber der Nenngroesse. */
unsigned sbpr_vram_class(unsigned mb);
int sbpr_vram_class_ok(unsigned gb); /* 1 = einer der Klassenwerte oben */
int sbpr_line(char *out, int cap, const sbpr_report *r); /* ganze Zeile ohne '\n'; Laenge, -1 = passt nicht */
int sbpr_qline_ok(const char *line, size_t len);         /* eigene Form: Anfang {"t":"perf_report","r":{"v":1, ... }} */
int sbpr_parse(const char *line, sbpr_report *r);         /* strenge Rueckrichtung (1 = gueltig); Vorschau/Selbsttest */
/* Lesbare Vorschau einer Zeile (alle Felder, englisch, CRLF). Laenge, -1 = keine gueltige Zeile. */
int sbpr_preview(const char *line, char *out, size_t cap);
void sbpr_rand_id(char out[9]);       /* 8 hex aus dem System-Zufall */

/* ---- Warteschlange (Windows; dir = Ausgabeordner, utf8 = 1: UTF-8, sonst ACP) */
int sbpr_q_push(const char *dir, int utf8, const char *name, const char *line); /* anhaengen, aelteste ueber SBPR_Q weg */
int sbpr_q_read(const char *dir, int utf8, const char *name, char lines[][SBPR_QLINE], int max); /* gueltige Zeilen */
int sbpr_q_write(const char *dir, int utf8, const char *name, char lines[][SBPR_QLINE], int n);  /* n = 0: Datei weg */
int sbpr_q_count(const char *dir, int utf8, const char *name);
void sbpr_q_forget(const char *dir, int utf8); /* Zustimmung aus: Warteschlange und Ablage loeschen */

#ifdef __cplusplus
}
#endif
