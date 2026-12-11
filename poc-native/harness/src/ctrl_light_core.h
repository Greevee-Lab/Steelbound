/* ctrl_light_core.h - W789 CTRL-LIGHT-OVERLAY (GitHub #244): reiner Kern der Anzeige "welche Controller-Taste leuchtet".
 *
 * Quelle ist der LED-Stand, den das Spiel selbst fuehrt (SB und LoC teilen den LED-Manager, CONTROLLER.md §9):
 *  - Modus je Lampe (Tabelle SB 0x4AF218 / LoC 0x28EDC8, Schritt 16 Byte, Index = LED-Nibble 0..37), gesetzt ueber
 *    den Setter SB 0x49A30 / LoC FUN_0001B820(Taste, Modus, Rate): 0 = ausblenden, 1 = einblenden/stetig (Status),
 *    2 = ausblenden mit Rate, 3 = Pulsieren 0<->F. Das Spiel setzt Modus 3 genau dann, wenn es den Spieler zu einer
 *    Taste auffordert (Hinweis-Block SB 0x3F39E je Tick bei VT online, LoC FUN_000B2200 fuer den eigenen VT, dazu die
 *    Startsequenz Luke -> Zuendung -> Start).
 *  - Helligkeit je Lampe (Feedback-Puffer des Mapper-Ports, 20 Bytes ab +66, Nibble k = LED k): blinkt die Lampe
 *    wirklich (Manager laeuft), aendert sie sich laufend; daraus Lebendigkeit und das Blinken der Anzeige.
 * Gefiltert wird ueber den Modus: Hintergrund-/Statuslampen (Modus 1, Gang-LEDs, Tasten-Rueckmeldung +4 beim Druecken)
 * erscheinen nie. Gezeigt werden nur Lampen der Tabelle (cl_lamp_*), die einem neuen Spieler eine Handlung abverlangen.
 *
 * Nur Anzeige: liest Spielspeicher, schreibt nichts, keine Eingaben, kein Netz, kein Spielzustand (Replays, Lockstep
 * unberuehrt). Keine Eingaben werden aufgezeichnet; bekannt ist nur die Geraeteklasse der zuletzt benutzten Eingabe.
 * Zeichnung/Anbindung: ctrl_light.c. Selbsttest: tests/ctrl_light_selftest.c. */
#pragma once
#include <stdint.h>
#include <wchar.h>
#include "input_map.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CL_SLOTS 38     /* LED-Nibbles 0..37 (30 reserviert) */
#define CL_MODE_PULSE 3 /* Modus "Pulsieren" = Aufforderung */

/* Entprellen (ms, Wanduhr): Lampe muss so lange pulsieren, bevor die Meldung erscheint; nach dem Ende bleibt sie
 * noch so lange; eine gezeigte Meldung steht mindestens CL_MIN_SHOW_MS, bevor eine gleich- oder niedrigrangige sie
 * abloest; Helligkeit muss sich binnen CL_LIVE_MS geaendert haben (sonst laeuft der LED-Manager nicht). */
#define CL_ON_MS 200u
#define CL_OFF_MS 800u
#define CL_MIN_SHOW_MS 1500u
#define CL_LIVE_MS 700u

enum { CL_GAME_SB = 1u, CL_GAME_LOC = 2u };
enum { CL_TONE_START = 0, CL_TONE_WARN = 1, CL_TONE_ALERT = 2 }; /* gruen / bernstein / rot */
enum { CL_DEV_KBM = 0, CL_DEV_PAD, CL_DEV_SBC, CL_DEV_JOY, CL_DEV_N };

typedef struct cl_lamp {
    int slot;           /* LED-Nibble (CONTROLLER.md §4) */
    int bi;             /* Controller-Taste bi0..38 im Eingabeprofil */
    unsigned games;     /* CL_GAME_* */
    int prio;           /* hoeher = wichtiger */
    int tone;           /* CL_TONE_* */
    const char *ev_key; /* Sprachschluessel Ereignis (Grossbuchstaben, kurz) */
    const char *bt_key; /* Sprachschluessel Name der Controller-Taste (Anzeige bei Original-Controller) */
} cl_lamp_t;

int cl_lamp_count(void);
const cl_lamp_t *cl_lamp_at(int i);
/* Tabelleneintrag fuer Lampe slot im Spiel game, sonst NULL (= ausgefiltert). */
const cl_lamp_t *cl_lamp_find(int slot, unsigned game);

/* Ein Messpunkt (Render-Thread, je gezeigtes Bild). */
typedef struct cl_sample {
    uint32_t mode[CL_SLOTS];
    uint8_t lvl[CL_SLOTS]; /* 0..15 */
    int lvl_ok;            /* Helligkeit lesbar (Port gueltig) */
    int ctx_ok;            /* Spieler steuert gerade (SB Live-Mission, LoC eigener VT abgesetzt), Menue zu */
} cl_sample_t;

typedef struct cl_state {
    uint32_t since[CL_SLOTS];   /* erster Zeitpunkt pulsierend (0 = nicht) */
    uint32_t last_on[CL_SLOTS]; /* zuletzt pulsierend und lebendig */
    uint32_t lvl_chg[CL_SLOTS]; /* letzte Helligkeitsaenderung */
    uint8_t lvl_prev[CL_SLOTS];
    int have_prev;
    int cur;                    /* gezeigte Lampe (slot), -1 = keine */
    uint32_t cur_since;
} cl_state_t;

void cl_reset(cl_state_t *s);
/* Schritt: Rueckgabe = anzuzeigende Lampe (slot) oder -1. now in ms (nie 0 verwenden: 0 = "nie"). */
int cl_step(cl_state_t *s, const cl_sample_t *in, uint32_t now, unsigned game);
/* Helligkeit 0..15 der Lampe slot fuer das Blinken der Anzeige (aus dem letzten Messpunkt). */
int cl_level(const cl_state_t *s, int slot);

/* ------------------------------------------------------------------ Tastentext */
/* Tastenname (VK) -> Text; NULL = eingebaute Kurznamen (Selbsttest). Rueckgabe Laenge. */
typedef int (*cl_vkname_fn)(int vk, wchar_t *o, int cap);
/* Belegung b als kurzer Text fuer die Geraeteklasse dev: bevorzugt die erste Alternative dieses Geraets, sonst die
 * erste lesbare. Original-Controller (dev = CL_DEV_SBC) -> 0 und leer (die Taste leuchtet selbst; Anzeige nimmt ihren
 * Namen). Rueckgabe: 1 = Text, 0 = keine passende Belegung ("unbelegt"). */
int cl_bind_text(const imap_bind_t *b, int dev, wchar_t *o, int cap, cl_vkname_fn vkname);
/* Geraeteklasse einer Belegungs-Alternative (CL_DEV_*), -1 = unbekannt. */
int cl_atom_dev(const imap_atom_t *a);

/* ------------------------------------------------------------------ Platz */
enum { CL_CTX_COCKPIT = 0, CL_CTX_VIEW = 1 }; /* VIEW = Hauptmonitor bildfuellend (SB ohne Cockpit/Monitoransicht) */
typedef struct cl_rect {
    int x, y, w, h;
} cl_rect;

/* Hoehe/Rand in Spielbild-Hoehen: Unterkante bei 0,994 H, hoechstens CL_H_MAX hoch (bleibt unter der Unterkante des
 * Untermonitor-Bildes 0,93 H), Breite hoechstens CL_W_MAX (zwischen den Instrumenten links/rechts). */
#define CL_BOTTOM 0.994f
#define CL_H_MAX 0.052f
#define CL_W_MAX 0.38f
/* Groesste erlaubte Breite in Pixeln fuer das Spielbild box. */
int cl_max_w(const cl_rect *box);
/* Lage unten mittig im Spielbild (box) fuer ein Element w x h. 1 = ok, 0 = passt nicht (Fenster zu klein). */
int cl_place(const cl_rect *box, int sw, int sh, int w, int h, cl_rect *o);
/* Kernbereiche, die das Element nie ueberdecken darf (Pixel): Untermonitor-Bild, Zielkreuz, Hauptmonitor bzw. im
 * VIEW die HUD-Leisten (Kompass). Rueckgabe Anzahl. */
int cl_zones(const cl_rect *box, int ctx, unsigned game, cl_rect *z, int max);
/* Ueberdeckung zweier Rechtecke in Pixeln. */
long cl_overlap(const cl_rect *a, const cl_rect *b);

#ifdef __cplusplus
}
#endif
