#pragma once
/* sb_gpudiag.h - W707 NET-POLISH (gpu_lost): was die GPU zuletzt zu tun bekam, fuer den Bericht beim Geraeteverlust
 * (gpu_lost.txt, Log) und den F11-Bericht. Nur Zeiten, Zaehler und feste Codes; immer an, ohne GPU-Abfragen (nur QPC
 * auf der CPU-Seite, keine Wirkung aufs Bild).
 *
 * Erfasst: Bildabstaende und Dauer des Present-Aufrufs (Ring der letzten SB_GPD_RING Bilder), die laufende Phase des
 * Render-Pfads (Bild, Nachbearbeitung, Present) mit Beginn, die letzte Shader-Uebersetzung und den letzten grossen
 * Textur-Upload (Zeit, Groesse). Daraus beim Verlust ein Muster: "hang" = das letzte Bild brauchte >= 1,5 s (GPU
 * antwortete nicht mehr - typisch fuer einen Treiber-Timeout/TDR), "shader"/"upload" = binnen 2 s vorher eine neue
 * Shader-Uebersetzung bzw. ein grosser Upload, sonst "sudden" (ohne Vorzeichen - Treiberfehler oder von aussen).
 * Der Kern ist rein (Zeit von aussen, sb_gpd_* mit Zustand), testbar im render_selftest. */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SB_GPD_RING 128
enum { SB_GPH_NONE = 0, SB_GPH_FRAME, SB_GPH_POST, SB_GPH_PRESENT, SB_GPH_N };
enum { SB_GPP_NONE = 0, SB_GPP_HANG, SB_GPP_SHADER, SB_GPP_UPLOAD, SB_GPP_SUDDEN, SB_GPP_N };
#define SB_GPD_HANG_MS 1500.0
#define SB_GPD_RECENT_MS 2000.0
#define SB_GPD_BIG_UPLOAD (8u * 1024u * 1024u) /* ab 2048x1024 RGBA; 1024x1024 laedt das Spiel laufend (Lauf W707_gpulost) */

typedef struct sb_gpd {
    double t_ms[SB_GPD_RING];   /* Zeitpunkt nach dem Present (ms) */
    float pres_ms[SB_GPD_RING]; /* Dauer des Present-Aufrufs */
    unsigned n;                 /* Bilder gesamt */
    int ph;                     /* SB_GPH_* */
    double ph_at;               /* Beginn der Phase (ms) */
    double shader_at, upload_at;/* letzte Shader-Uebersetzung / letzter grosser Upload (ms, 0 = nie) */
    unsigned shader_n, upload_n, upload_bytes;
} sb_gpd;

/* Kern (rein) */
void sb_gpd_reset(sb_gpd *g);
void sb_gpd_present_at(sb_gpd *g, double t_before, double t_after);
void sb_gpd_phase_at(sb_gpd *g, int ph, double t);
void sb_gpd_shader_at(sb_gpd *g, double t);
void sb_gpd_upload_at(sb_gpd *g, unsigned bytes, double t);
/* Muster beim Verlust (SB_GPP_*); *since_ms = Zeit seit dem letzten Present, *max_ms = laengster Bildabstand der letzten
 * 10 s (inkl. der laufenden Luecke bis t) */
int sb_gpd_pattern(const sb_gpd *g, double t, double *since_ms, double *max_ms);
const char *sb_gpd_pattern_name(int p);
const char *sb_gpd_phase_name(int ph);
/* Text: Muster, Phase (seit wann), letzte Bildabstaende, Present-Dauer, Shader/Upload (vor wie vielen ms) */
int sb_gpd_format(const sb_gpd *g, double t, int lost, char *o, int cap); /* lost = 0: ohne Muster (F11) */

/* Spiel: globaler Zustand (Render-Thread schreibt, Bericht liest; kleine Wettlaeufe sind fuer die Diagnose egal) */
void sb_gpudiag_present(long long q_before, long long q_after);
void sb_gpudiag_phase(int ph);
void sb_gpudiag_shader(void);
void sb_gpudiag_upload(unsigned bytes);
int sb_gpudiag_pattern(double *since_ms, double *max_ms);
int sb_gpudiag_format(int lost, char *o, int cap);

#ifdef __cplusplus
}
#endif
