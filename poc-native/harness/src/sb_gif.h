#pragma once
/* sb_gif.h - W756 GRAIN-GIF (GitHub #228): schlanker GIF89a-Encoder (rein, ohne Windows-/D3D-Abhaengigkeit; genutzt von
 * sb_grain_gif.c, geprueft von render_selftest Fall GGIF756).
 *
 * Eingabe: n Bilder gleicher Groesse w x h, RGB24 (oben zuerst, dicht), gleiche Anzeigedauer delay_cs (1/100 s).
 * Ausgabe: animiertes GIF mit Endlosschleife (NETSCAPE2.0, Schleifen 0):
 *   - eine globale Palette (Median-Cut ueber alle Bilder, 5:5:5-Histogramm), 255 Farben + Index 255 = transparent;
 *   - geordnetes Dithering (Bayer 4x4): ortsfest -> was in allen Bildern gleich ist, bekommt in allen Bildern denselben
 *     Index (stehendes Bild bleibt ruhig, nur das Korn bewegt sich);
 *   - Bild 0 vollstaendig, jedes weitere nur das Rechteck der geaenderten Pixel, unveraenderte darin transparent,
 *     Entsorgung "nicht entsorgen" -> das Ergebnis jedes Bilds ist exakt dessen Indexbild; LZW (min. Codegroesse 8). */
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned char *data; /* malloc; sb_gif_free */
    size_t len, cap;
} sb_gif_buf_t;

/* 1 = ok (out->data/len gesetzt), 0 = Fehler (Speicher, Groesse 0 / > 65535, n == 0). */
int sb_gif_encode(const unsigned char *const *frames, unsigned n, unsigned w, unsigned h, unsigned delay_cs,
                  sb_gif_buf_t *out);
void sb_gif_free(sb_gif_buf_t *b);

/* Flaechentreue Verkleinerung (Mittel ueber das Quellrechteck) einer 32-bit-Zeile-fuer-Zeile-Quelle (BGRA bzw. RGBA,
 * Zeilenabstand pitch) auf dw x dh RGB24. Ausschnitt (sx, sy, sw, sh) der Quelle. dw <= sw, dh <= sh. */
void sb_gif_downscale32(const unsigned char *src, size_t pitch, int bgra, unsigned sx, unsigned sy, unsigned sw,
                        unsigned sh, unsigned char *dst, unsigned dw, unsigned dh);

/* Ausgabegroesse: Seitenverhaeltnis des Ausschnitts sw x sh bleibt (nie gestreckt), Hoehe hoechstens max_h, Breite
 * hoechstens max_w, nie groesser als die Quelle; gerade Werte. */
void sb_gif_fit(unsigned sw, unsigned sh, unsigned max_w, unsigned max_h, unsigned *dw, unsigned *dh);

#ifdef __cplusplus
}
#endif
