/* ovs_gameart.h - W612 SKIN-AUTHENTIC: Bausteine des Overlay-Stils "Original game" aus den Spieldaten lesen (rein,
 * ohne Spiel-/D3D-Abhaengigkeit, damit render_selftest es mit synthetischen Daten pruefen kann).
 *
 * Alles nur zur Laufzeit aus den Daten des Nutzers - nichts davon liegt im Repo oder im Paket.
 *
 * Formate (vermessen 29.11., Line of Contact World-Disc bzw. Steel Battalion EU/US):
 *  - BIN0-Container: u32 'BIN0', u32 Anzahl, je Eintrag u32 Offset, u32 Groesse (ab 8).
 *  - XPR0: u32 'XPR0', u32 Gesamtgroesse, u32 Kopfgroesse, ab 12 Ressourcen zu 20 B (Common, Data, Lock, Format, Size);
 *    Format Bit 8-15 = Xbox-Format (0x0C DXT1, 0x0E DXT3, 0x0F DXT5), Bit 20-23/24-27 = log2 Breite/Hoehe.
 *    Daten ab Kopfende (Data 0 = Kopfgroesse).
 *  - LoC-Menue-Zeichensatz (media\bin\TEXTURE.bin, 256x256 DXT3, Zellen 16x16): Zeilen 0-5 grosse Menueschrift
 *    ASCII 0x20..0x7F, Zeile 6 Symbole, Zeile 9 Pad-Tasten (A gruen, B rot, X blau, Y gelb, weiss, schwarz, Dreiecke,
 *    Pfeile), Zeilen 10-15 kleine Schrift (Tastenhilfe "SELECT - (A)"). Glyphen beginnen bei x = 1, Grundlinie unter
 *    Zeile 11 (gross: Versalien Zeile 1-11, klein: 3-11).
 *  - RIFF-WAVE (SB Media\Title\SNK_00n.WAV): fmt- und data-Chunk. */
#ifndef OVS_GAMEART_H
#define OVS_GAMEART_H

#include <stddef.h>
#include "ovs_ttf.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Eintrag idx eines BIN0-Kopfs (d/n = mindestens 8 + 8 * Anzahl Bytes). 0 = ok. */
int ovs_bin0_entry(const unsigned char *d, size_t n, int idx, unsigned *off, unsigned *size, unsigned *count);
/* Erste Textur eines XPR0-Kopfs: Breite, Hoehe, Xbox-Format, Datenoffset (relativ zum XPR-Anfang). 0 = ok. */
int ovs_xpr_tex(const unsigned char *d, size_t n, int *w, int *h, int *fmt, unsigned *data_off);
/* Bytes der Mip-Stufe 0 (DXT1/3/5), 0 = Format unbekannt */
unsigned ovs_dxt_bytes(int w, int h, int fmt);
/* DXT1/DXT3/DXT5 -> BGRA (nicht vormultipliziert, 0xAARRGGBB, zeilenweise von oben). 0 = ok. */
int ovs_dxt_decode(const unsigned char *src, size_t n, int w, int h, int fmt, unsigned *out);
/* Schrift aus einem Zeichensatz-Bild (BGRA sw x sh, Zellen cell x cell, 16 je Zeile) bauen: Zeichen 0x20 + k liegen
 * in Zeile row0 + k / 16, Spalte k % 16. Deckung >= thr zaehlt als Pixel; sx = Breitenfaktor (die LoC-Menues zeichnen
 * die grosse Schrift schmaler), ss = Ueberabtastung (Umriss feiner als ein Bildpunkt), gap = Abstand nach der Glyphe
 * (Pixel des Bildes), space = Vorschub Leerzeichen. Ergebnis wie ovs_bmf_parse (cell/base in Ueberabtastung). 0 = ok. */
int ovs_sheet_font(const unsigned *bgra, int sw, int sh, int cell, int row0, int base, float sx, int ss, int thr, int gap,
                   int space, ovs_bmf_t *f);
/* Eine Zelle (Spalte col, Zeile row) wie oben als Glyphe; 0 = ok, 1 = leer (nur Vorschub), < 0 = Fehler. px per malloc. */
int ovs_sheet_glyph(const unsigned *bgra, int sw, int cell, int col, int row, int base, float sx, int ss, int thr, int gap,
                    int space, ovs_bglyph *g);
/* RIFF-WAVE: Zeiger auf WAVEFORMATEX (fmt-Chunk) und Daten (data-Chunk) im Puffer. 0 = ok. */
int ovs_wav_parse(const unsigned char *d, size_t n, const unsigned char **fmt, unsigned *fmt_len,
                  const unsigned char **data, unsigned *data_len);
/* Menueton-Art einer Overlay-Taste (OVS_SFX_*), -1 = keiner. vk = Windows-VK bzw. Overlay-Code (siehe sb_overlay.c),
 * text = 1 bei Texteingabe (Zeichen ohne Ton). Codes ausserhalb 0..0xFF ausser den uebergebenen gelten als keiner. */
enum { OVS_SFX_MOVE = 0, OVS_SFX_CHANGE = 1, OVS_SFX_DECIDE = 2, OVS_SFX_BACK = 3, OVS_SFX_ROW = 4, OVS_SFX_N };
int ovs_sfx_kind(int vk, int text, int ok_wup, int ok_wdn, int ok_pstart, int ok_btab);
/* Spiel-Tonnummer (SNK_00n) je Art: SB Menue-Handler 0xD53C0 (statisch): Cursor 1, Wert 2, Bestaetigen 8, Zurueck
 * (Lock-On-Taste) 3. LoC (Lauf, loc_audio=2): Cursor 1 und Bestaetigen 8 wie SB, beim Aufbau eines Menues je
 * erscheinender Zeile 4 (OVS_SFX_ROW, Abstand 67-100 ms). */
int ovs_sfx_snk(int kind);
/* Selbsttest ohne Spieldaten. 0 = ok, msg = Befund. */
int ovs_gameart_selftest(char *msg, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
