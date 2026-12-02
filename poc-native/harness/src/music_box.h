#pragma once
/* music_box.h - W601 BOOMBOX-OWN (#159): eigene Musik auf der BOOM BOX (Client), Experimental, Standard aus.
 *
 * So nutzen die Spiele Musik auf der BOOM BOX (XBE gelesen, BERICHT_M2 "W601", LOC_BOOT §43/§W601):
 *   - Steel Battalion: keine XAPI-Soundtrack-Funktionen im XBE. Die BOOM BOX ist ein Ausruestungsteil; im Menue
 *     "Setup the Boom Box" waehlt man eine von 8 Kassetten (Wahl [0x6B9768] EU, 1..8, 0 = keine). Beim Start laedt das
 *     Spiel alle BGM-Dateien als XWaveFile-Medienobjekte (Laufwerk D: Media/bgm/bgm20.wav .. bgm27.wav = Kassetten 1..8,
 *     Xbox-ADPCM 11025 Hz Stereo, RMS ~ -16,5 dBFS); in der Mission spielt der BGM-Player die gewaehlte Kassette.
 *     -> HLE: die 8 Kassetten-Dateien werden beim Oeffnen auf WAV-Dateien (PCM 16 Bit Stereo) aus der eigenen
 *        Bibliothek umgelenkt (Soundtrack "SB tape", Lied k -> Kassette k). Das Spiel bedient alles selbst.
 *   - Line of Contact: echte Xbox-Soundtracks. Das XBE liest \Device\Harddisk0\Partition1\TDATA\FFFE0000\MUSIC\ST.DB
 *     (XFindFirstSoundtrack/XFindNextSoundtrack/XGetSoundtrackSongInfo, statisch gelinkte XAPI) und spielt die
 *     gewaehlten Lieder ueber IXACTWmaPlayList (Eintrag Typ 4 {Soundtrack-ID, Lied-ID}, Pfad %s%04x\%08x.WMA).
 *     -> HLE: ST.DB wird aus der Bibliothek erzeugt (Format wie die Xbox: 512-Byte-Bloecke), das Boom-Box-Menue des
 *        Spiels zeigt die eigenen Soundtracks; der WMA-Player (loc_wma.c) dekodiert Typ-4-Eintraege ueber music_dec.
 * Nur lokal: kein Einfluss auf Simulation/Netz (Musik schreibt keinen Spielzustand, keine Uebertragung). */
#include <stddef.h>
#include <stdint.h>
#include "music_lib.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MB_SB_GAIN (-500) /* dB/100: eigene Musik (RMS ~ -11 dBFS) auf den Pegel der Original-Kassetten (~ -16,5 dBFS) */
#define MB_SB_MAX_SECS (15 * 60) /* SB-Kassette: hoechstens 15 min (Zwischenspeicher-Groesse) */

/* ---- rein (Selbsttest) ---- */
/* ST.DB wie die Xbox-Soundtrack-Datenbank. dur_ms[s][t] / ok[s][t] je Lied (ok = abspielbar, sonst ausgelassen).
 * Lied-ID = (Soundtrack-ID << 16) | Liedindex in der Bibliothek. Rueckgabe 0 = ok (*out per malloc). */
int mb_stdb_build(const ml_lib_t *l, uint32_t *const *dur_ms, uint8_t *const *ok, uint8_t **out, uint32_t *n);
/* Nachbildung der XAPI-Lesefunktionen (LoC-XBE 0x12B5AE..0x12B9CB) auf einem ST.DB-Puffer, fuer den Selbsttest. */
int mb_xapi_find(const uint8_t *db, uint32_t n, int index, uint32_t *st_id, uint32_t *songs, uint32_t *total_ms,
                 wchar_t *name, int ncap); /* 1 = gefunden (XFindFirst/NextSoundtrack) */
int mb_xapi_song(const uint8_t *db, uint32_t n, uint32_t st_id, uint32_t index, uint32_t *song_id, uint32_t *ms,
                 wchar_t *name, int ncap); /* 1 = ok (XGetSoundtrackSongInfo) */
/* SB-Kassette: Datei dekodieren und als WAV (PCM 16 Bit Stereo) schreiben. 0 = ok. */
int mb_sb_convert(const char *src_u8, const wchar_t *dst, int radio, char *err, int cap, uint32_t *ms);

#ifndef MB_SELFTEST
/* ---- Client ---- */
/* krnl_file (open_by_attrs): Pfad umlenken? 1 = out ist der Host-Pfad (nur lesen), 0 = unveraendert. */
int music_box_redirect(const char *host, int is_d, const char *drel, char *out, size_t cap);
/* Je Bild (hooks_d3d): DIAG boombox_test (SB: Kassette vorwaehlen). */
void music_box_tick(void);
/* LoC: Einsatzbeginn (CreateWmaPlayList): DIAG boombox_test=1 belegt den leeren Einsatz-Soundtrack vor. */
void music_box_loc_fill(void);
/* LoC: Lied eines Typ-4-Eintrags oeffnen (Player-Thread). NULL = nicht abspielbar (err). */
struct md_dec *music_box_loc_open(uint32_t st_id, uint32_t song_id, char *err, int cap);
/* LoC: Liedname (UTF-8) fuer GetCurrentSongInfo; 0 = ok. */
int music_box_song_name(uint32_t st_id, uint32_t song_id, char *out, size_t cap);
void music_box_stats(char *buf, int cap);
#endif

#ifdef __cplusplus
}
#endif
