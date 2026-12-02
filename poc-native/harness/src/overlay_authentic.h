/* overlay_authentic.h - W612 SKIN-AUTHENTIC: Overlay-Stil "Original game" (Skin-Wert 1, vorher "Steel Battalion").
 *
 * Die eigenen Einblendungen (ESC-Menue, Einstellungen, Fotomodus, Meldungen, Lobby-Panels) sehen aus wie die Menues des
 * jeweiligen Spiels: in Steel Battalion schwarzer Grund, Titelkasten mit grauem Quadrat, Eintraege rechtsbuendig in
 * Versalien (ARI26) in einem diagonal verlaufenden Feld, Auswahl Lavendel; in Line of Contact hellgelber Rahmen, gelber
 * Titelbalken (Reporter), dunkelblaue Zeilenfelder mit orange blinkendem Auswahlrahmen, Tastenhilfe mit Pad-Symbolen,
 * schwarze Fusszeile, Streifenrauschen als Hintergrund. Bausteine (Zeichensatz, Pad-Symbole, Hintergrund, Menuetoene)
 * kommen zur Laufzeit von der Disc des Nutzers; nichts davon liegt im Repo oder im Paket. Fehlt ein Baustein, zeichnet
 * der Stil ihn nach (Vermessung in BERICHT_M2 "W612").
 *
 * Masse in Einheiten des 640x480-Menueraums der Spiele (u480); Umrechnung mit dem SB-UI-Faktor f (Boxhoehe / 540). */
#ifndef OVERLAY_AUTHENTIC_H
#define OVERLAY_AUTHENTIC_H

#include <windows.h>
#include "overlay_style.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 1 = SB-Menues, 2 = LoC-Menues, 0 = aktiver Skin zeichnet selbst */
int ovs_au_mode(void);
/* Bausteine und Menuetoene im Hintergrund vorladen (Skin-Wechsel) */
void ovs_au_preload(void);
/* LoC-Zeichensatz (BGRA 256x256, Deckung im Alphakanal) oder NULL (nicht lesbar, SB) */
const unsigned *ovs_au_sheet(int *w, int *h);

/* Hintergrundfarbe (0xRRGGBB) an Pixel x/y einer Flaeche W x H: SB diagonaler Verlauf c_bg -> c_line, LoC
 * Streifenrauschen der Disc (abgedunkelt) bzw. dunkle Flaeche mit Zeilen; s = Pixel je u480. */
unsigned ovs_au_bg_rgb(int x, int y, int W, int H, float s);
/* Panel (ersetzt ovs_panel im Stil): Flaeche, Rahmen. f = SB-UI-Faktor. */
void ovs_au_panel(HDC dc, float f, int W, int H);
/* Kopfzeile (ersetzt ovs_head): LoC gelber Balken mit dunkler Reporter-Schrift, SB Titelkasten. Rueckgabe Unterkante. */
int ovs_au_head(HDC dc, float f, int W, int font_px, const ovs_frame_t *fr, const wchar_t *title, const wchar_t *tag);
/* Markierung der gewaehlten Zeile (ersetzt Auswahlbalken + Marke): LoC Zeilenfeld + blinkender Rahmen, SB nichts. */
void ovs_au_sel(HDC dc, float f, int x0, int y0, int x1, int y1);
/* Aktuelle Farbe des LoC-Auswahlrahmens (blinkt zwischen den gemessenen Spielwerten) */
COLORREF ovs_au_pulse(void);
/* 1 = Blinkphase hat gewechselt (LoC: Overlay neu zeichnen), sonst 0 */
int ovs_au_pulse_due(void);

/* ESC-Menue-Bildschirme (Spielmenue, Beenden?, Pause, Feedback, Hinweise) im Aufbau der Spielmenues */
typedef struct {
    const wchar_t *title, *tag;         /* Titel (fuehrendes U+25A0 + Leerzeichen entfaellt in LoC), Marke rechts */
    int nl;                             /* Infozeilen ueber den Eintraegen */
    const wchar_t *const *ln;
    const COLORREF *lc;
    int input_line;                     /* Index der Eingabezeile (Feedback-Text) oder -1 */
    int nr;                             /* Eintraege */
    const wchar_t *const *row, *const *val;
    const int *dis;
    int sel;
    const wchar_t *help1, *help2;       /* LoC: "BACK", "SELECT" (vor den Pad-Symbolen B/A); SB: zwei Hilfezeilen */
    const wchar_t *foot;                /* Fusszeile (LoC) bzw. Beschreibung (SB): Status oder Tastenhinweis */
    int wide;
} ovs_au_menu_t;
void ovs_au_menu_size(float f, int nl, int nr, int wide, unsigned *w, unsigned *h);
/* zeichnet in dc (DIB-Abschnitt W x H); rows_y/rowh = Lage der Eintraege (Pixel) fuer die Maus */
void ovs_au_menu_paint(HDC dc, float f, int W, int H, const ovs_au_menu_t *m, int *rows_y, int *rowh);

/* Menueton (OVS_SFX_* aus ovs_gameart.h) - nur im Stil "Original game" und mit overlay_sfx=1 */
void ovs_au_sfx(int kind);
/* W680: gespielte Overlay-Menuetoene seit Start (info.txt "menu sounds:"). */
unsigned ovs_au_sfx_count(void);
/* LoC: ein Menue-Bildschirm mit nrows Eintraegen geht auf -> Zeilen erscheinen nacheinander (wie im Spiel) */
void ovs_au_menu_open(int nrows);
/* je Bild aufrufen: 1 = weitere Zeile sichtbar (neu zeichnen; Ton SNK_004 gespielt) */
int ovs_au_reveal_tick(void);

#ifdef __cplusplus
}
#endif
#endif
