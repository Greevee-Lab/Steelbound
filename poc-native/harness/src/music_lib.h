#pragma once
/* music_lib.h - W601 BOOMBOX-OWN (#159): Musikbibliothek der BOOM BOX (eigene Musik, SB und LoC).
 *
 * Gemeinsam fuer Client (sb_emu) und Launcher (Seite "Music"): reines C, nur CRT und Win32-Dateizugriff,
 * keine Dekoder, keine neuen Importe. Die Bibliothek ist eine Textdatei (UTF-8) im Datenordner
 * (<Datenordner>\music\boombox.txt), nie im Spielabbild:
 *
 *   # Steelbound BOOM BOX (own music)
 *   version=1
 *   sb_tape=1            ; Soundtrack (1-basiert) fuer die 8 Kassetten der SB-BOOM-BOX
 *   next_id=3            ; naechste Soundtrack-ID (stabil, Xbox-Soundtrack-ID im HLE)
 *   [soundtrack]
 *   id=1
 *   name=My tape
 *   track=<Ordner>\a.mp3
 *
 * Grenzen wie die Xbox-Soundtrack-Datenbank (XAPI ST.DB, LoC-XBE gelesen): 100 Soundtracks, je 84 Gruppen zu
 * 6 Liedern (504), Namen 31 Zeichen (WCHAR[32]). Steelbound liefert keine Musik mit. */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ML_MAX_ST 100      /* Soundtracks (ST.DB-Kopf: 100 IDs) */
#define ML_MAX_TRACKS 504  /* Lieder je Soundtrack (84 Gruppen x 6) */
#define ML_SB_SLOTS 8      /* SB: BGM20..BGM27 = 8 Kassetten der BOOM BOX */
#define ML_NAME 96         /* UTF-8-Bytes (Anzeige; ST.DB kuerzt auf 31 Zeichen) */
#define ML_PATH 1040       /* UTF-8-Bytes */

/* Formate (Kopf-Erkennung, nicht die Dateiendung) */
enum { ML_FMT_UNKNOWN = 0, ML_FMT_WAV, ML_FMT_MP3, ML_FMT_OGG, ML_FMT_FLAC, ML_FMT_WMA, ML_FMT_MISSING, ML_FMT_N };

typedef struct {
    uint32_t id;           /* Xbox-Soundtrack-ID (1..0xFFFF, stabil) */
    char name[ML_NAME];
    int n, cap;
    char (*t)[ML_PATH];    /* Lieder (Pfade, UTF-8) */
} ml_st_t;

typedef struct {
    int version;
    int sb_tape;           /* 1-basiert; 0/ungueltig = erster Soundtrack */
    uint32_t next_id;
    int n;
    ml_st_t st[ML_MAX_ST];
} ml_lib_t;

void ml_init(ml_lib_t *l);
void ml_free(ml_lib_t *l);
/* Laden: 0 = ok, 1 = Datei fehlt (leere Bibliothek), -1 = Fehler. Aus Text (selbsttestbar) bzw. Datei (UTF-8-Pfad). */
int ml_parse(ml_lib_t *l, const char *text, size_t n);
int ml_load(ml_lib_t *l, const char *path_u8);
/* Speichern (Ordner wird angelegt, ueber Zwischendatei): 0 = ok. ml_format liefert den Text (malloc). */
char *ml_format(const ml_lib_t *l);
int ml_save(const ml_lib_t *l, const char *path_u8);

int ml_add_st(ml_lib_t *l, const char *name);            /* Index oder -1 */
int ml_del_st(ml_lib_t *l, int si);
int ml_move_st(ml_lib_t *l, int si, int dir);            /* dir -1/+1, Rueckgabe neuer Index */
int ml_add_track(ml_lib_t *l, int si, const char *path); /* Index oder -1 (voll/ungueltig/doppelt) */
int ml_del_track(ml_lib_t *l, int si, int ti);
int ml_move_track(ml_lib_t *l, int si, int ti, int dir);
int ml_sb_tape_index(const ml_lib_t *l);                 /* 0-basiert, -1 = keine Soundtracks */
int ml_total_tracks(const ml_lib_t *l);

/* Format aus den ersten Bytes (mind. 12, besser 64). */
int ml_sniff(const uint8_t *b, size_t n);
/* Datei pruefen (liest 64 Bytes): ML_FMT_*, ML_FMT_MISSING wenn nicht lesbar. */
int ml_probe(const char *path_u8);
const char *ml_fmt_name(int fmt);          /* "MP3", "OGG", ... ("?" bzw. "missing") */
int ml_ext_ok(const char *path_u8);        /* 1 = .mp3 .ogg .oga .flac .wav .wma */
/* Anzeigename: Dateiname ohne Ordner und Endung (UTF-8). */
void ml_display_name(const char *path_u8, char *out, size_t cap);
/* Standardpfad der Bibliothek unter einem Datenordner (UTF-8 oder ANSI, wie uebergeben). */
void ml_default_path(const char *data_root, char *out, size_t cap);

int ml_selftest(char *msg, size_t cap);   /* 0 = ok */

#ifdef __cplusplus
}
#endif
