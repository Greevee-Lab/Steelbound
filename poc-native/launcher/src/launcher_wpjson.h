/* launcher_wpjson.h - W892 SHARE: VT-Konfigurationen (Line of Contact) als .sbloadout.json lesen und schreiben
 * (ohne Fenster, ohne Netz; Selbsttest in lwpl_selftest, Fuzz-Ziel tests/fuzz/proj_launcher/fuzz_loadout_json.c).
 *
 * Format v1 (docs/LOADOUT_FORMAT.md): {"format": "steelbound-loadout", "version": 1, "game": "loc", "name", "author",
 * optional "mod_version" (W895, <= 32 Byte druckbares ASCII), "description", "credits", "links": {"gamebanana": "https://gamebanana.com/mods/<id>"}, "sets": [{"vt":
 * Anzeigename, "type": "A"|"B"|"C", "main": [3 x Name|null], "sub": [3 x Name|null], "tank": "subtank1"|"subtank2"|
 * "none"}, ...]} - optional je Satz "vt_id", "main_id", "sub_id" (muessen zu den Namen passen). Namen:
 * loc_wpreset_names.h (gross/klein egal, nur ASCII), doppelte Waffennamen innerhalb der Liste des VT aufgeloest.
 *
 * Die Datei ist unvertrauenswuerdig: hoechstens LWJ_MAX_BYTES, strenges UTF-8 und strenges JSON (zusaetzlich zu
 * launcher_jdoc: Zahlen-Grammatik, Escapes, keine Steuerzeichen, keine doppelten Schluessel, hoechstens 64 Schluessel je
 * Objekt), jeder Satz nach der Regel des Spiels (lwp_build) - ein einziger Fehler verwirft die ganze Datei (nichts halb
 * anwenden). Unbekannte Schluessel werden gezaehlt und ignoriert. Kein Pfad und nichts Ausfuehrbares aus der Datei.
 * Gleiche Annahme/Ablehnung wie das Werkzeug tools/loadouts/loadout_json.py (Tests beider Seiten). ASCII-Quelltext. */
#ifndef LAUNCHER_WPJSON_H
#define LAUNCHER_WPJSON_H

#include <stddef.h>
#include <wchar.h>
#include "loc_wpreset_rule.h"

#define LWJ_FORMAT "steelbound-loadout"
#define LWJ_VERSION 1
#define LWJ_MAX_BYTES (64 * 1024)
#define LWJ_MAXSETS 96
#define LWJ_MODVER_MAX 32 /* W895: "mod_version" (optional, druckbares ASCII) */
#define LWJ_TT_HEAD 160 /* Kommentar-Inhalt in der Tabellenform (Byte), Zeile bleibt < 200 */

/* Kopf der mitgelieferten Community-Tabelle (gleicher Text im Werkzeug, COMMUNITY_META) */
#define LWJ_COMM_NAME "LoC Community Default Loadouts" /* W895: Tabelle v2 (bundled mod) */
#define LWJ_COMM_VERSION "2.0"
#define LWJ_COMM_AUTHOR "Zeerust_"
#define LWJ_COMM_DESC "Community weapon sets TYPE A/B/C for every playable VT of Line of Contact."
#define LWJ_COMM_CREDITS "Community default loadouts by Zeerust_ - used with permission. Converted for Steelbound."

enum {
    LWJ_OK = 0,
    LWJ_E_IO,      /* nicht lesbar */
    LWJ_E_TOOBIG,  /* > LWJ_MAX_BYTES */
    LWJ_E_JSON,    /* kein gueltiges UTF-8/JSON */
    LWJ_E_NOTLO,   /* keine Steelbound-VT-Konfiguration (format) */
    LWJ_E_NEWER,   /* version > LWJ_VERSION */
    LWJ_E_GAME,    /* game != "loc" */
    LWJ_E_HEAD,    /* name/author/description/credits fehlt oder ungueltig */
    LWJ_E_SETS,    /* keine oder zu viele Saetze */
    LWJ_E_SET,     /* ein Satz ungueltig (detail) */
    LWJ_E_N
};

typedef struct lwj_doc_s {
    char name[96], author[96], desc[1024], credits[512], gb[64];
    char mod_version[40]; /* W895: optional "mod_version", "" = keine */
    int n;
    lwp_entry e[LWJ_MAXSETS];
    int unknown; /* ignorierte Schluessel/Eintraege */
    int err_set; /* Index des fehlerhaften Satzes, -1 = keiner */
    char detail[200]; /* Fehlerdetail (englisch, mit Satz/VT/Slot) */
} lwj_doc_t;

/* Pruefen + lesen. Bei Fehler ist alles ausser err_set/detail leer. */
int lwj_parse(const char *buf, size_t len, lwj_doc_t *d);
int lwj_read_file(const wchar_t *path, lwj_doc_t *d);
/* Datei-Text (UTF-8, LF, nur ASCII: Nicht-ASCII als \uXXXX), Byte-gleich mit loadout_json.py dumps.
 * Rueckgabe Laenge, -1 = passt nicht / ungueltig. */
int lwj_build(const lwj_doc_t *d, char *out, size_t cap);
int lwj_write_file(const wchar_t *path, const lwj_doc_t *d); /* 0 = ok (erst .tmp, dann ersetzen) */
/* Beliebige Bytes atomar schreiben (<path>.w892tmp, Flush, MoveFileEx ersetzen). 0 = ok. */
int lwj_write_atomic(const wchar_t *path, const void *buf, size_t n);
/* Kopf der Community-Tabelle setzen (Name, Autor, Beschreibung, Nennung) */
void lwj_set_community(lwj_doc_t *d);
/* Text der Tabelle (Format loc_wpreset_rule.h) mit Kopfkommentar; Rueckgabe Laenge, -1 = passt nicht */
int lwj_table_text(const lwj_doc_t *d, char *out, size_t cap);

/* Vorschau: Vergleich mit der aktiven Tabelle */
typedef struct {
    int sets;    /* Saetze in der Datei */
    int differ;  /* davon anders als die aktive Tabelle (oder dort nicht enthalten) */
    int same;    /* davon gleich */
    int absent;  /* VT/Typ der 31 VTs, die die Datei nicht enthaelt (bleiben beim Anwenden unveraendert) */
} lwj_cmp_t;
void lwj_compare(const lwp_entry *imp, int ni, const lwp_entry *act, int na, lwj_cmp_t *c);

/* Nachtrag 2 (Nutzer 14.12.): Apply mit Auswahl, Pack-Ersteller */
enum { LWJ_ST_NEW = 0, LWJ_ST_CHANGED, LWJ_ST_SAME };
int lwj_set_state(const lwp_entry *e, const lwp_entry *act, int na); /* gegenueber der aktiven Tabelle */
/* base plus add (gleicher VT/Typ wird ersetzt), sortiert nach VT/Typ. Rueckgabe Zahl, -1 = mehr als cap/doppelt */
int lwj_merge(const lwp_entry *base, int nb, const lwp_entry *add, int na, lwp_entry *out, int cap,
              lwp_entry *dup); /* -1 zu viele, -2 doppelter Satz (dup = welcher, darf NULL sein) */
int lwj_pick(const lwj_doc_t *src, const unsigned char *sel, lwj_doc_t *out); /* Kopf + gewaehlte Saetze */
enum { LWJ_F_NAME = 0, LWJ_F_AUTHOR, LWJ_F_DESC, LWJ_F_CREDITS, LWJ_F_N };
/* Feld wie der Leser: Laenge (80/80/1000/500 Byte), UTF-8, keine Steuer-/Bidi-/Trennzeichen; Name nicht leer */
int lwj_head_ok(int field, const char *s);
int lwj_pack_check(const lwj_doc_t *d); /* LWJ_OK = Leser nimmt das Ergebnis an (Kopf, Saetze, Rundweg) */
void lwj_slug(const char *name, char *out, size_t cap); /* Dateiname im Pack (ohne Endung) */
/* README.txt fuer GameBanana (EN, CRLF): Inhalt, Installationsweg mit den Menuepfaden, Steelbound-Version */
int lwj_readme(const lwj_doc_t *d, const char *fname, const char *ver, char *out, size_t cap);
/* W897 2c: Zip im Speicher (ohne Kompression, hoechstens 4 Eintraege) fuer Packs; Laenge oder -1 */
int lwj_zip_store(const char *const *names, const char *const *data, const size_t *len, int n, char *out, size_t cap);
/* as_zip = 1: Zip mit <slug>.sbloadout.json + README.txt (gespeichert), sonst nur die .sbloadout.json. 0 = ok */
int lwj_pack_write(const lwj_doc_t *d, const char *ver, int as_zip, const wchar_t *path);

/* W894 MODS: dieselbe strenge JSON-Pruefung fuer kleine eigene Dateien (Library entry.json), eine Regel fuer alle Leser:
 * strenges UTF-8 (BOM erlaubt), strenges JSON (Zahlen-Grammatik, Escapes, keine Steuerzeichen, keine doppelten
 * Schluessel nach dem Dekodieren, hoechstens 64 Schluessel je Objekt, Tiefe 64), oberster Wert ein Objekt, danach nur
 * Leerraum. Zeichenregel fuer Texte wie lwj_head_ok (keine Steuer-/Bidi-/Nullbreite-/Trennzeichen). */
typedef struct {
    void *j;        /* jdoc_t (launcher_jdoc.h) */
    char *scratch;
    size_t scap;
} lwj_sdoc_t;
int lwj_sdoc_open(lwj_sdoc_t *s, const char *buf, size_t len, size_t max); /* 1 = gueltig (danach close), 0 = nein */
void lwj_sdoc_close(lwj_sdoc_t *s);
int lwj_sdoc_get(lwj_sdoc_t *s, int obj, const char *key);   /* Wert-Token, -1 = fehlt/kein Objekt (0 = oberstes) */
int lwj_sdoc_is_obj(lwj_sdoc_t *s, int tok);
int lwj_sdoc_str(lwj_sdoc_t *s, int tok, char *out, size_t cap); /* 1 = String, passt, ohne NUL */
int lwj_sdoc_ll(lwj_sdoc_t *s, int tok, long long *v);          /* 1 = Ganzzahl (hoechstens 15 Ziffern) */
int lwj_sdoc_unknown(lwj_sdoc_t *s, int obj, const char *const *known, int nknown); /* Zahl fremder Schluessel */
/* W895: true/false (1 = Literal, *v = 0/1) und Element idx (-1 = fehlt); Feldlaenge: lwj_sdoc_arr (W897, unten) */
int lwj_sdoc_bool(lwj_sdoc_t *s, int tok, int *v);
int lwj_sdoc_item(lwj_sdoc_t *s, int arr, int idx);
int lwj_text_ok(const char *s, size_t limit); /* UTF-8, <= limit Byte, Zeichenregel wie lwj_head_ok */
/* W897 HANGAR: Felder und Objekte fuer weitere eigene Formate (.sbcolors.json) ueber dieselbe strenge Regel */
int lwj_sdoc_arr(lwj_sdoc_t *s, int tok);       /* Zahl der Elemente, -1 = kein Feld */
int lwj_sdoc_first(lwj_sdoc_t *s, int tok);     /* erstes Kind (Element bzw. erster Schluessel), -1 = keins */
int lwj_sdoc_next(lwj_sdoc_t *s, int tok);      /* Token nach dem Wert tok (samt Kindern) */
int lwj_sdoc_nmem(lwj_sdoc_t *s, int obj);      /* Zahl der Schluessel eines Objekts, -1 = kein Objekt */
int lwj_sdoc_is_null(lwj_sdoc_t *s, int tok);
/* Schluessel-Token k (aus lwj_sdoc_first/next ueber die Schluessel) als Text; 1 = passt, ohne NUL */
int lwj_sdoc_keystr(lwj_sdoc_t *s, int k, char *out, size_t cap);
/* Kopf-/Textfeld wie lwj_parse: fehlt/null -> 0 (leer), gueltig -> 1, ungueltig/zu lang -> -1 */
int lwj_sdoc_head(lwj_sdoc_t *s, int obj, const char *key, char *out, size_t cap, size_t limit);
/* "links": {"gamebanana": "https://gamebanana.com/mods/<id>"} wie lwj_parse; Rueckgabe Zahl ignorierter Eintraege */
int lwj_sdoc_links(lwj_sdoc_t *s, char *gb, size_t cap);

const char *lwj_vt_name(int vt);                /* "" = keiner */
const char *lwj_weapon_name(int sub, int id);   /* NULL = leer/unbekannt */
const char *lwj_err_key(int rc);                /* Sprachschluessel gui.wpx_err_<..> */

#endif
