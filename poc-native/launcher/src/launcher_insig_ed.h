#pragma once
/* launcher_insig_ed.h - W928 HANGAR-INSIGNIA: Zeichen-Komponente des Abzeichen-Editors ohne Fenster (aus dem W554-Dialog
 * herausgeloest). Haelt das bearbeitete Abzeichen, Rueckgaengig/Wiederholen, Werkzeuge, Farbwahl und die Import-Vorschau;
 * der Hangar (Seite "Insignia", launcher_gui_hangar_insig.inc) zeichnet sie und reicht Maus/Befehle durch.
 * Koordinaten in Abzeichen-Pixeln (0..63). Grenzen wie im Spiel-Editor (launcher_insig.h). ASCII-Quelltext. */
#include "launcher_insig.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IED_UNDO_N 64

enum { IED_T_PEN, IED_T_ERASE, IED_T_FILL, IED_T_PICK, IED_T_LINE, IED_T_RECT, IED_T_ELLI, IED_T_N };
enum { IED_FLIPH = 1, IED_FLIPV, IED_ROT, IED_SHL, IED_SHU, IED_SHD, IED_SHR };

typedef struct {
    insig_t cur;               /* aktuelles Abzeichen */
    insig_t drag;              /* Stand beim Beginn einer Form (Linie/Rechteck/Ellipse) */
    insig_t *undo, *redo;      /* je IED_UNDO_N Schritte */
    int nu, nr;
    int tool, col, grid, dirty;
    int down, btn, x0, y0, lx, ly;
    /* Import-Vorschau: erst "Uebernehmen" aendert das Abzeichen */
    int imp_on;
    insig_t imp, imp_base;
    uint32_t *imp_px;          /* dekodiertes Bild (BGRA), gehoert der Komponente */
    int imp_w, imp_h;
    wchar_t imp_path[1024];
    int imp_mode;              /* INSIG_MODE_* (0 = Auto) */
    int imp_own, imp_sharp;    /* eigene Farben (Standard 1), scharfe Pixel */
    int imp_con, imp_bri;      /* -50..50 */
    insig_imp_info_t imp_info; /* letzte Analyse */
} insig_ed_t;

int ied_init(insig_ed_t *e);                   /* 0 = ok (Speicher fuer Rueckgaengig) */
void ied_free(insig_ed_t *e);
void ied_reset(insig_ed_t *e, const insig_t *in); /* neues Bild, Verlauf leer, nicht geaendert, Import aus */
const insig_t *ied_shown(const insig_ed_t *e);    /* Import-Vorschau oder aktuelles Bild */

void ied_push_undo(insig_ed_t *e);             /* vor jeder Aenderung; setzt dirty */
void ied_undo(insig_ed_t *e, int redo);
void ied_transform(insig_ed_t *e, int op);     /* IED_FLIPH ... (Verschieben mit Umlauf) */
void ied_clear(insig_ed_t *e);                 /* alles Index 0 */
void ied_set_color(insig_ed_t *e, uint32_t argb); /* Farbe des gewaehlten Feldes (gerastet), Rueckgaengig moeglich */
void ied_set_raw(insig_ed_t *e, const insig_t *in); /* Rohdatei uebernehmen (Farben gerastet), Rueckgaengig moeglich */

/* Maus: Zeichenflaeche (x,y in Abzeichen-Pixeln, ausserhalb geklemmt), right = rechte Taste (Grund) */
void ied_down(insig_ed_t *e, int x, int y, int right);
void ied_move(insig_ed_t *e, int x, int y);
void ied_up(insig_ed_t *e);

/* Import-Vorschau. start uebernimmt px (malloc). recalc rechnet mit imp_* neu. end: apply = uebernehmen. */
void ied_import_start(insig_ed_t *e, uint32_t *px, int w, int h, const wchar_t *path);
void ied_import_recalc(insig_ed_t *e);
void ied_import_end(insig_ed_t *e, int apply);

/* Zeichenwerkzeuge auf einem Abzeichen (auch Beispielmotiv) */
void ied_plot(insig_t *in, int x, int y, int c);
void ied_line(insig_t *in, int x0, int y0, int x1, int y1, int c);
void ied_rect(insig_t *in, int x0, int y0, int x1, int y1, int c);
void ied_ellipse(insig_t *in, int x0, int y0, int x1, int y1, int c);
void ied_fill(insig_t *in, int x, int y, int c);
void ied_demo(insig_t *in); /* Beispielmotiv (Schild mit Stern), keine Spieldaten */

/* R/G/B-Auswahl: die 64 im Spiel einstellbaren Werte 0, 7, 8, 15, ... 248, 255 */
int ied_chan_index(unsigned v);
unsigned ied_chan_value(int sel);

#ifdef __cplusplus
}
#endif
