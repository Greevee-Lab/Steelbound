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
    void *sink;          /* W871: FILE* (sb_gif_encode_file) - Puffer wird ab 1 MB in die Datei geleert; sonst NULL */
    size_t total;        /* W871: bereits in sink geschrieben */
} sb_gif_buf_t;

/* 1 = ok (out->data/len gesetzt), 0 = Fehler (Speicher, Groesse 0 / > 65535, n == 0). */
int sb_gif_encode(const unsigned char *const *frames, unsigned n, unsigned w, unsigned h, unsigned delay_cs,
                  sb_gif_buf_t *out);
void sb_gif_free(sb_gif_buf_t *b);
/* W871 GRAIN-GIF-OPTS: wie sb_gif_encode, schreibt aber laufend in die offene Datei f (Binaermodus) statt das ganze GIF
 * im Speicher zu halten (Full/3 s: zig MB). *bytes = geschriebene Bytes. 1 = ok, 0 = Fehler (Speicher, Schreibfehler,
 * Groesse 0 / > 65535, n == 0); die Datei ist dann unvollstaendig (Aufrufer loescht sie). */
int sb_gif_encode_file(const unsigned char *const *frames, unsigned n, unsigned w, unsigned h, unsigned delay_cs,
                       void *f, size_t *bytes);

/* Flaechentreue Verkleinerung (Mittel ueber das Quellrechteck) einer 32-bit-Zeile-fuer-Zeile-Quelle (BGRA bzw. RGBA,
 * Zeilenabstand pitch) auf dw x dh RGB24. Ausschnitt (sx, sy, sw, sh) der Quelle. dw <= sw, dh <= sh. */
void sb_gif_downscale32(const unsigned char *src, size_t pitch, int bgra, unsigned sx, unsigned sy, unsigned sw,
                        unsigned sh, unsigned char *dst, unsigned dw, unsigned dh);
/* W871: Bezugsfassung (einfache Schleife) - Selbsttest vergleicht sb_gif_downscale32 bitgenau dagegen. */
void sb_gif_downscale32_ref(const unsigned char *src, size_t pitch, int bgra, unsigned sx, unsigned sy, unsigned sw,
                            unsigned sh, unsigned char *dst, unsigned dw, unsigned dh);

/* Ausgabegroesse: Seitenverhaeltnis des Ausschnitts sw x sh bleibt (nie gestreckt), Hoehe hoechstens max_h, Breite
 * hoechstens max_w, nie groesser als die Quelle; verkleinert gerade Werte, passt die Quelle: genau deren Groesse (W871). */
void sb_gif_fit(unsigned sw, unsigned sh, unsigned max_w, unsigned max_h, unsigned *dw, unsigned *dh);

/* W871 GRAIN-GIF-OPTS: Grenzbox der Groessenstufe size (cfg grain_gif_size): size = Hoehe h der 16:9-Box
 * (h*16/9, gerade) x h - 360 -> 640x360, 540 -> 960x540 (W756), 720 -> 1280x720, 1080 -> 1920x1080; Werte < 120 -> 120;
 * size <= 0 = "Full" (65535 x 65535: Ausschnitt ohne Verkleinerung, GIF-Grenze). */
void sb_gif_stage_box(int size, unsigned *max_w, unsigned *max_h);
/* W871: Speichergrenze der Rohbilder (n Bilder RGB24): passt n*w*h*3 nicht in budget, werden w/h flaechentreu (gleiches
 * Seitenverhaeltnis, gerade, >= 2) so verkleinert, dass es passt. 1 = verkleinert, 0 = unveraendert. */
int sb_gif_mem_fit(unsigned *w, unsigned *h, unsigned n, size_t budget);

#ifdef __cplusplus
}
#endif
