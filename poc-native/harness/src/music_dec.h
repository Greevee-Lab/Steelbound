#pragma once
/* music_dec.h - W601 BOOMBOX-OWN (#159): Dekoder fuer eigene Musik (Client).
 *
 * Eingabe: Datei (UTF-8-Pfad), Format am Kopf erkannt (music_lib ml_sniff), gestreamt (keine Groessengrenze).
 *   - WAV (PCM 8/16/24/32 Bit, Float 32/64, WAVE_FORMAT_EXTENSIBLE): eigener Parser (kein Fremdcode).
 *   - OGG Vorbis: eigener Dekoder (music_vorbis.c); andere Ogg-Inhalte (Opus) -> Media Foundation, falls vorhanden.
 *   - MP3, FLAC, WMA: Windows Media Foundation (Systemdekoder, mfplat/mfreadwrite dynamisch geladen wie W367).
 *     Fehlt der Dekoder: Fehlertext, Lied wird uebersprungen, kein Ladeabbruch.
 * Ausgabe: PCM 16 Bit, 1 oder 2 Kanaele (mehr Kanaele -> Stereo-Downmix), Rate <= 48000 Hz (hoehere Raten werden
 * halbiert bzw. linear auf 48000 umgerechnet). Optional Pegel (dB/100) und "VT-Radio"-Klangfilter. */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct md_dec md_dec_t;

md_dec_t *md_open(const char *path_u8, char *err, int cap);
void md_format(const md_dec_t *d, int *rate, int *ch);
double md_secs(const md_dec_t *d);       /* Dauer laut Container (0 = unbekannt) */
int md_fmt(const md_dec_t *d);           /* ML_FMT_* */
void md_set_fx(md_dec_t *d, int gain_db100, int radio);
/* frames Rahmen lesen (dst: frames * ch int16); 0 = ok (got > 0 oder spaeter mehr), 1 = Ende, <0 = Fehler */
int md_read(md_dec_t *d, int16_t *dst, uint32_t frames, uint32_t *got);
void md_close(md_dec_t *d);
/* Dauer + Format pruefen (oeffnet den Dekoder, liest nichts): 0 = abspielbar */
int md_probe(const char *path_u8, uint32_t *ms, int *fmt, char *err, int cap);
/* Media Foundation je Thread wieder abmelden (vor Thread-Ende, optional). */
void md_thread_done(void);

#ifdef __cplusplus
}
#endif
