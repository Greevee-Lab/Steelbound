#pragma once
/* launcher_insig.h - W554 INSIGNIA-EDITOR: Abzeichen (Insignien) von Line of Contact lesen, schreiben,
 * importieren und exportieren (Launcher, ohne Spiel und ohne Spieldaten).
 *
 * Format (B: Dekompilat FUN_000A4950/000A4B80/0009C230/0009D0xx, Lauf W554, LOC_BOOT §84):
 *   Spielstand  U:\  ->  <hdd_LOC>\UDATA\43430009\<12 Hex = Hash des Namens>\  (XCreateSaveGame, Name L"INSIGNIAnn(EMBLEM)",
 *               SaveMeta.xbx = UTF-16LE "Name=INSIGNIAnn(EMBLEM)\r\n", dazu SaveImage.xbx = Vorschau des Spiels)
 *   Datei       INSIGNIAnn(EMBLEM), nn = Platz 00..99, genau 0x5058 = 20 568 Byte:
 *     +0x0000  u32   Dateigroesse (0x5058), vom Spiel mit GetFileSize verglichen
 *     +0x0004  20 B  Signatur XCalculateSignature(Daten) - im Client immer 20 Nullbytes (XcSHA/XcHMAC-Stub)
 *     +0x0018  Daten 0x5040 = 20 544 Byte:
 *       +0x0000  64x64 ARGB (B,G,R,A je Pixel) = Anzeige, aus Palette + Index (Regel FUN_0009C230, Modus 0)
 *       +0x4000  Palette 16 x ARGB (Index 0 = Grund, Alpha 0xFF)
 *       +0x4040  64x64 Index-Bytes 0..15 (Zeile fuer Zeile)
 *   Diese 0x5040 Datenbytes schickt das Spiel in der Lobby an die Mitspieler (Rahmen 0x20/0x2E in 0x1000-
 *   Bloecken, Client-Grenze W339) - feste Groesse, keine neuen Felder.
 * Grenzen wie im Editor des Spiels: Index 0..15, Palette nur R/G/B in 8er-Schritten (Werte v%8 = 0 oder 7, also
 * 0, 7, 8, 15, ... 248, 255), Alpha 0xFF; ARGB immer aus Palette + Index berechnet. */
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

#define INSIG_W 64
#define INSIG_H 64
#define INSIG_PX (INSIG_W * INSIG_H)
#define INSIG_NCOL 16
#define INSIG_SLOTS 100
#define INSIG_DATA 0x5040u              /* Nutzdaten (auch Netz-Block) */
#define INSIG_HDR 0x18u                 /* u32 Groesse + 20 B Signatur */
#define INSIG_FILE (INSIG_HDR + INSIG_DATA) /* 0x5058 = 20 568 Byte */
#define INSIG_TITLE_W L"43430009"
#define INSIG_IMPORT_MAX_BYTES (32u * 1024u * 1024u) /* Bild-Import: Datei hoechstens 32 MB */
#define INSIG_IMPORT_MAX_DIM 8192                     /* Bild-Import: Breite/Hoehe hoechstens 8192 */

typedef struct {
    uint32_t pal[INSIG_NCOL]; /* ARGB, Alpha 0xFF */
    uint8_t idx[INSIG_PX];    /* 0..15 */
} insig_t;

typedef enum {
    INSIG_OK = 0,
    INSIG_E_SIZE,   /* falsche Dateigroesse / Groessenfeld */
    INSIG_E_SIG,    /* fremde Signatur (z. B. echte Xbox): Spiel im Client lehnt ab, Launcher kann neu signieren */
    INSIG_E_INDEX,  /* Index > 15 */
    INSIG_E_ARGB,   /* ARGB passt nicht zu Palette + Index (nicht vom Spiel erzeugt) */
    INSIG_E_IO
} insig_err_t;

/* Grenzen des Spiel-Editors */
int insig_chan_legal(unsigned v);         /* 1 = Kanalwert im Spiel einstellbar (v%8 == 0 oder 7) */
unsigned insig_chan_snap(unsigned v);     /* naechster einstellbarer Wert */
uint32_t insig_color_snap(uint32_t argb); /* Alpha 0xFF, Kanaele gerastet */
int insig_valid(const insig_t *in);       /* 1 = Index 0..15 und Palette legal */
void insig_default(insig_t *in);          /* leeres Abzeichen mit Launcher-Grundpalette (16 legale Farben) */

/* ARGB-Anzeige wie das Spiel (FUN_0009C230 Modus 0): Index 0 = Palette[0] unveraendert, sonst Alpha 0xFF. */
void insig_argb(const insig_t *in, uint32_t out[INSIG_PX]);

/* Datei bauen (immer INSIG_FILE Byte, Signatur 0) / lesen. parse: strict=1 verlangt ARGB passend zu
 * Palette + Index (Pruefung nach dem Schreiben), sonst wird die Anzeige ignoriert (aus Palette + Index neu).
 * Fremde Signatur -> INSIG_E_SIG, in trotzdem gefuellt. */
void insig_build(const insig_t *in, uint8_t file[INSIG_FILE]);
insig_err_t insig_parse(const uint8_t *buf, size_t n, insig_t *out, int strict);

/* Dateiname "INSIGNIAnn(EMBLEM)" */
void insig_name_w(int slot, wchar_t *out, size_t cap);

/* Ordnername (12 Hex) des Platzes wie XAPI XCreateSaveGame: Hash des UTF-16-Namens mod 2^48-59 */
void insig_dir_name_w(int slot, wchar_t out[13]);
/* Ordner der Spielstaende: <hdd_loc>\UDATA\43430009 */
void insig_udata_w(const wchar_t *hdd_loc, wchar_t *out, size_t cap);
/* Spielstand-Ordner des Platzes (<udata>\<Hash>\ mit SaveMeta.xbx, wie das Spiel sucht). 1 = gefunden (dir). */
int insig_find_dir(const wchar_t *hdd_loc, int slot, wchar_t *dir, size_t cap);
/* Belegte Plaetze (Datei vorhanden) -> present[100]. Rueckgabe = Anzahl. */
int insig_scan(const wchar_t *hdd_loc, unsigned char present[INSIG_SLOTS]);
/* Platz lesen. INSIG_OK, INSIG_E_IO (fehlt), sonst Formatfehler. */
insig_err_t insig_load(const wchar_t *hdd_loc, int slot, insig_t *out);

/* Platz schreiben: Ordner (vorhanden oder neu mit SaveMeta.xbx), vorher Sicherung der alten Datei nach
 * <hdd_loc>\_backup\insignia-<JJJJMMTT-hhmmss>\<Ordner>\, dann temp + MoveFileEx (atomar), danach erneut lesen
 * und bitgleich + Signatur pruefen. backup_out = Sicherungsordner ("" = keine alte Datei). 0 = ok. */
int insig_save(const wchar_t *hdd_loc, int slot, const insig_t *in, wchar_t *backup_out, size_t bcap,
               char *err, size_t errcap);

/* W928: Rohbytes eines Platzes (auch beschaedigte Dateien, fuer Rueckgaengig von Platz-Aktionen): lesen (Laenge, -1 =
 * leer/fehlt, -2 = groesser als cap) und genau so zurueckschreiben (Sicherung, temp + MoveFileEx, bytegleich geprueft;
 * hoechstens INSIG_RAW_MAX Byte). 0 = ok. */
#define INSIG_RAW_MAX (64u * 1024u)
long insig_slot_bytes(const wchar_t *hdd_loc, int slot, uint8_t *buf, size_t cap);
int insig_save_bytes(const wchar_t *hdd_loc, int slot, const uint8_t *buf, size_t n, wchar_t *backup_out, size_t bcap,
                     char *err, size_t errcap);

/* W928: Platz leeren - Sicherung wie bei insig_save, dann Datei + SaveMeta.xbx/SaveImage.xbx + leeren Ordner entfernen.
 * Leerer Platz: 0 ohne Aenderung. backup_out = Sicherungsordner ("" = nichts gesichert). 0 = ok. */
int insig_remove(const wchar_t *hdd_loc, int slot, wchar_t *backup_out, size_t bcap, char *err, size_t errcap);

/* Rohdatei (Sicherung) schreiben/lesen - immer im Format oben. resign: fremde Signatur -> 0. */
int insig_write_raw(const wchar_t *path, const insig_t *in);
insig_err_t insig_read_raw(const wchar_t *path, insig_t *out);

/* Import: RGBA-Bild (B,G,R,A je Pixel) -> 64x64 mit erhaltenem Seitenverhaeltnis (Rand = Index 0), Flaechen-
 * mittelung. own_pal=1: 15 Farben aus dem Bild (Median-Schnitt, gerastet), Palette[0] = Grund bleibt;
 * own_pal=0: aktuelle Palette. dither=1: Floyd-Steinberg. Pixel mit Alpha < 50 % -> Index 0. 0 = ok. */
int insig_import_bgra(const uint32_t *bgra, int w, int h, int own_pal, int dither, insig_t *io);

/* W560 SMALL-2: schlauerer Import. Ablauf: Hintergrund erkennen (Rand ueberwiegend transparent bzw. eine Randfarbe
 * mit > 60 % der Randpixel), auf den Bildinhalt zuschneiden, einpassen (Seitenverhaeltnis bleibt, auch Hochskalieren
 * kleiner Bilder ohne Luecken), Hintergrund (transparent bzw. vom Rand aus zusammenhaengend in Randfarbe) -> Index 0,
 * Kontrast/Helligkeit, dann Logo-Modus (kraeftige Farben direkt, leicht geschaerft, ohne Dithering) oder Foto-Modus
 * (Median-Schnitt, Floyd-Steinberg). Auto waehlt nach Anzahl kraeftiger Farben. Mit eigenen Farben und Randfarbe als
 * Grund wird Palette[0] die Randfarbe (gerastet). Immer in den Grenzen des Spiel-Editors. */
#define INSIG_IMPORT_WORK 512 /* Dialog: Arbeitsgroesse beim Dekodieren (laengere Seite), Rest macht der Import */
enum { INSIG_MODE_AUTO = 0, INSIG_MODE_LOGO = 1, INSIG_MODE_PHOTO = 2 };
enum { INSIG_BG_NONE = 0, INSIG_BG_ALPHA = 1, INSIG_BG_EDGE = 2 };
typedef struct {
    int own_pal;  /* 1 = Farben aus dem Bild (Palette[1..15]) */
    int mode;     /* INSIG_MODE_* */
    int sharp;    /* 1 = naechstes Quellpixel statt Flaechenmittel */
    int crop;     /* 1 = auf den Bildinhalt zuschneiden */
    int bg;       /* 1 = Hintergrund erkennen */
    int contrast; /* -100..100 (%) */
    int bright;   /* -100..100 (% von 255) */
} insig_imp_opt_t;
typedef struct {
    int mode;              /* gewaehlter Modus (LOGO/PHOTO) */
    int bg;                /* INSIG_BG_* */
    uint32_t bg_rgb;       /* Randfarbe (bg == EDGE) */
    int cx, cy, cw, ch;    /* Ausschnitt im Quellbild */
    int colors;            /* kraeftige Farben (Auto-Kriterium) */
} insig_imp_info_t;
int insig_import_ex(const uint32_t *bgra, int w, int h, const insig_imp_opt_t *opt, insig_t *io,
                    insig_imp_info_t *info);
/* W560: erzeugte Testbilder (Selbsttest, --insig-shot): Logo 200x120 (Schild 80x60 bei 60,30; Grund transparent bzw.
 * weiss), Foto-Ersatz 160x120 (Verlaeufe). Import-Selbsttest: which 0 = Logo (transparent + weiss), 1 = Foto/klein/
 * Regler. 0 = ok, sonst msg. */
void insig_test_logo(uint32_t *px, int white_bg);
void insig_test_photo(uint32_t *px);
int insig_import_selftest(int which, char *msg, size_t cap);

/* Selbsttest ohne Spieldaten (Temp-Ordner unter tmp_dir). 0 = ok, msg = erster Fehler. */
int insig_selftest(const wchar_t *tmp_dir, char *msg, size_t cap);

#ifdef __cplusplus
}
#endif
