#pragma once
/* music_vorbis.h - W601 BOOMBOX-OWN (#159): eigener Ogg-Vorbis-Dekoder (Vorbis I), Teil von Steelbound
 * (GPL-3.0-or-later, eigener Code nach der oeffentlichen Spezifikation, kein Fremdcode).
 * Grund: Windows hat ohne Zusatzpaket keinen Vorbis-Dekoder; Fremdbibliotheken werden nicht nachgeladen.
 * Umfang: erster logischer Strom einer Ogg-Datei, Floor 1 (Floor 0 wird abgelehnt, libvorbis erzeugt ihn seit
 * 2002 nicht mehr), Residue 0/1/2, beliebige Blockgroessen 64..8192, bis 8 Kanaele. Ausgabe PCM 16 Bit verschachtelt. */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mv_dec mv_dec_t;
/* Lese-Rueckruf: liefert bis n Bytes, 0 = Ende, < 0 = Fehler */
typedef int (*mv_read_fn)(void *ctx, uint8_t *buf, uint32_t n);

mv_dec_t *mv_open(mv_read_fn rd, void *ctx, char *err, int cap);
void mv_info(const mv_dec_t *d, int *rate, int *ch);
/* frames Rahmen (ch Kanaele int16) lesen: 0 = ok, 1 = Ende, < 0 = Fehler */
int mv_read(mv_dec_t *d, int16_t *dst, uint32_t frames, uint32_t *got);
void mv_close(mv_dec_t *d);
/* Selbsttest der Bausteine (FFT/IMDCT gegen die Definition, Codewort-Vergabe, float32_unpack). 0 = ok */
int mv_selftest(char *msg, int cap);

#ifdef __cplusplus
}
#endif
