/* ovs_ttf.h - W564 OVERLAY-SKIN: Bitmap-Schrift des Spiels (XFONT .bmf) lesen und als TrueType im Speicher bauen.
 *
 * Damit laufen alle GDI-Wege der Overlays (TextOut, DrawText mit Auslassung, Textmasse) unveraendert mit der
 * Spielschrift: jedes Pixel der Glyphe wird ein Rechteck im Umriss (Einheiten je Pixel OVS_TTF_UPP), GDI rastert sie
 * skaliert und geglaettet. Nur Laufzeit, nur aus den Daten des Nutzers - nichts davon liegt im Repo oder im Paket.
 *
 * XFONT-Bitmap (.bmf, Steel Battalion Media/fonts/ARI*.BMF, gemessen 28.11.):
 *   u16 'TN' (0x4E54), u16 Version 2, u16 Glyphenzahl, u16 ?, u16 erstes Zeichen (0x20), u8 Zellhoehe, u8 ?,
 *   u8 Kantenglaettung (0 = 1 Bit), u8 Bits je Lauf (4), u8 Grundlinie, u8 ?; ab 16 u32 Offsets je Glyphe.
 *   Glyphe: u8 Hoehe, u8 Breite, u8 Vorschub, s8 Versatz x, s8 Oberkante ueber der Grundlinie, dann 4-Bit-Laeufe (unteres
 *   Halbbyte zuerst), abwechselnd Luecke/Pixel ab Luecke, zeilenweise ueber w*h; Lauf 15 = 15 und gleiche Art weiter.
 *   ASCII 0x20..0x7E liegen an Index c - 0x20. Nur 1-Bit-Fassungen (Byte 12 = 0) werden gelesen. */
#ifndef OVS_TTF_H
#define OVS_TTF_H

#include <stddef.h>
#include <wchar.h>

#define OVS_TTF_UPP 64 /* Einheiten je Bitmap-Pixel */

typedef struct {
    int w, h, xo, yo, adv; /* yo = Oberkante ueber der Grundlinie (Pixel) */
    unsigned char *px;     /* w*h Bytes 0/1, zeilenweise von oben (malloc) */
} ovs_bglyph;
typedef struct {
    unsigned cp; /* Unicode */
    ovs_bglyph g;
} ovs_bentry;
typedef struct {
    int cell, base;
    ovs_bglyph g[95]; /* ASCII 0x20..0x7E; px == NULL = fehlt */
} ovs_bmf_t;

/* .bmf lesen (nur ASCII). 0 = ok. Freigabe mit ovs_bmf_free. */
int ovs_bmf_parse(const unsigned char *d, size_t n, ovs_bmf_t *f);
void ovs_bmf_free(ovs_bmf_t *f);
/* TrueType bauen: Familie family (Regular, Gewicht weight), Zellhoehe cell = Em, Grundlinie base Pixel unter der
 * Oberkante. e nach cp aufsteigend, ohne Doppel. *out per malloc. 0 = ok. */
int ovs_ttf_build(const wchar_t *family, int cell, int base, int weight, const ovs_bentry *e, int n, unsigned char **out,
                  size_t *len);
/* Selbsttest ohne Spieldaten (synthetische .bmf -> TTF -> Pruefung der Tabellen). 0 = ok, msg = Befund. */
int ovs_ttf_selftest(char *msg, size_t cap);

#endif
