/* launcher_colors.h - W897 HANGAR: VT-Farben (Line of Contact) als .sbcolors.json lesen und schreiben, Werte umrechnen
 * (ohne Fenster, ohne Netz; Fuzz-Ziel tests/fuzz/proj_launcher/fuzz_colors_json.c, Selbsttest Fall 74ae).
 *
 * Format v1 (docs/VT_COLORS.md §6): {"format": "steelbound-colors", "version": 1, "game": "loc", "name", optional
 * "author", "description", "credits", "links": {"gamebanana": "https://gamebanana.com/mods/<id>"},
 * "schemes": [{"name", optional "description", "vt": Anzeigename|null, "pattern": Mustername, "all": W, "parts":
 *   {Teilname: W, ...}}, ...],
 * "liveries": [{"name", optional "description", "vt": Anzeigename|null, "patterns": {Mustername: {"all": W, "parts":
 *   {...}}, ...}}, ...]}
 * W = [H, L, S] (Ganzzahlen 0..100 wie das Menue EDIT VT COLOR) oder "factory" (Werksfarbe des Ziel-VT/-Musters, bitgleich).
 * Ein Teil ohne Angabe (weder "parts" noch "all") ist Werksfarbe, ein fehlendes Muster einer Livery ebenso - das
 * Anwenden haengt nie vom Zielzustand ab. Optional "vt_id" (0..31) und "pattern_id" (0..3) muessen zu den Namen passen.
 * Teil-/Musternamen wie im Spiel (gross/klein egal, nur ASCII). Ein Schema = 1 Muster (11 Teile), eine Livery = alle
 * 4 Muster eines VT. Mindestens ein Eintrag, hoechstens LCS_MAXS Schemata und LCS_MAXL Liveries.
 *
 * Die Datei ist unvertrauenswuerdig: hoechstens LCS_MAX_BYTES, strenges UTF-8/JSON ueber lwj_sdoc (eine Regel mit
 * .sbloadout.json: Zahlen-Grammatik, Escapes, keine Steuerzeichen, keine doppelten Schluessel, hoechstens 64 Schluessel
 * je Objekt), Texte ohne Steuer-/Richtungs-/Nullbreitezeichen; ein Fehler verwirft die ganze Datei (nichts halb).
 * Unbekannte Schluessel werden gezaehlt und ignoriert. Kein Pfad und nichts Ausfuehrbares aus der Datei. ASCII-Quelltext. */
#ifndef LAUNCHER_COLORS_H
#define LAUNCHER_COLORS_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#define LCS_FORMAT "steelbound-colors"
#define LCS_VERSION 1
#define LCS_MAX_BYTES (64 * 1024)
#define LCS_NPART 11
#define LCS_NPAT 4
#define LCS_MAXS 140
#define LCS_MAXL 35
#define LCS_ANY (-1)
#define LCS_ITEM_DESC 300

enum {
    LCS_OK = 0,
    LCS_E_IO,     /* nicht lesbar */
    LCS_E_TOOBIG, /* > LCS_MAX_BYTES */
    LCS_E_JSON,   /* kein gueltiges UTF-8/JSON */
    LCS_E_NOTCS,  /* keine Steelbound-Farbdatei (format/version) */
    LCS_E_NEWER,  /* version > LCS_VERSION */
    LCS_E_GAME,   /* game != "loc" */
    LCS_E_HEAD,   /* name/author/description/credits ungueltig */
    LCS_E_EMPTY,  /* keine oder zu viele Eintraege */
    LCS_E_ITEM,   /* ein Schema / eine Livery ungueltig (detail) */
    LCS_E_N
};

typedef struct {
    uint8_t h, l, s; /* 0..100 */
    uint8_t fac;     /* 1 = Werksfarbe (h/l/s dann 0) */
} lcs_val;

typedef struct {
    lcs_val p[LCS_NPART];
} lcs_pat;

typedef struct {
    char name[96], desc[LCS_ITEM_DESC + 4];
    int vt;      /* 0..31 oder LCS_ANY */
    int pattern; /* vorgeschlagenes Muster 0..3 */
    lcs_pat c;
} lcs_scheme;

typedef struct {
    char name[96], desc[LCS_ITEM_DESC + 4];
    int vt; /* "made for": 0..31 oder LCS_ANY */
    lcs_pat pat[LCS_NPAT];
} lcs_livery;

typedef struct lcs_doc_s {
    char name[96], author[96], desc[1024], credits[512], gb[64];
    int ns, nl;
    lcs_scheme s[LCS_MAXS];
    lcs_livery l[LCS_MAXL];
    int unknown;      /* ignorierte Schluessel */
    char detail[200]; /* Fehlerdetail (englisch, ASCII) */
} lcs_doc_t;

/* Pruefen + lesen. Bei Fehler ist alles ausser detail leer. */
int lcs_parse(const char *buf, size_t len, lcs_doc_t *d);
int lcs_read_file(const wchar_t *path, lcs_doc_t *d);
/* Datei-Text (UTF-8, LF, nur ASCII: Nicht-ASCII als \uXXXX), alle 11 Teile und alle 4 Muster ausgeschrieben.
 * Rueckgabe Laenge, -1 = ungueltig / passt nicht. lcs_parse(lcs_build(d)) == d fuer jedes gueltige d. */
int lcs_build(const lcs_doc_t *d, char *out, size_t cap);
int lcs_write_file(const wchar_t *path, const lcs_doc_t *d); /* 0 = ok (atomar) */
int lcs_valid(const lcs_doc_t *d);                            /* 1 = der Leser nimmt d an */
int lcs_same(const lcs_doc_t *a, const lcs_doc_t *b);          /* 1 = gleicher Inhalt (fuer Rundweg-Pruefungen) */

const char *lcs_part_name(int part);  /* UPPER BODY ... LEG SHIELD */
const char *lcs_pat_name(int pat);    /* STANDARD, URBAN CAMO, WOODLAND CAMO, DESERT CAMO */
const char *lcs_pat_short(int pat);   /* STD URB WDL DES */
const char *lcs_vt_name(int vt);      /* "" = kein VT mit Farben */
int lcs_vt_ok(int vt);                /* 1 = einer der 31 VTs */
const char *lcs_err_key(int rc);      /* Sprachschluessel gui.hg_err_<..> */

/* Werte wie das Menue (docs/VT_COLORS.md §2): Schreiben float32(n * 0.01f + 0.0001f), Lesen trunc((f + 1e-7) * 100) */
float lcs_n2f(int n);
int lcs_f2n(float f);
/* Farbe aus H/L/S (0..1, wie im Pilotblock): Menue-Farbfeld (model 0, im Spielbild gemessen, W897 2b) bzw. x2
 * (model 1, frueher angenommene Wirkung am Modell; im Menue-Licht nicht bestaetigt, VT_COLORS.md §2). */
void lcs_rgb(float h, float l, float s, int model, uint8_t rgb[3]);

/* W897 2c Share packs: README fuer das Zip (Laenge oder -1) und Pack schreiben (as_zip 1 = Zip mit
 * <name>.sbcolors.json + README.txt fuer GameBanana, 0 = nur die Datei); nur was lcs_parse wieder liest. 0 = ok */
int lcs_readme(const lcs_doc_t *d, const char *fname, const char *ver, char *out, size_t cap);
int lcs_pack_write(const lcs_doc_t *d, const char *ver, int as_zip, const wchar_t *path);

#endif
