/* launcher_modlib.h - W894 MODS (Nutzer 14.12.): Library der heruntergeladenen bzw. importierten Pakete (ohne Fenster,
 * ohne Netz). Eine Ablage in den Launcher-Daten (neben packs.json, also auch SB_PACKS_DIR fuer Tests):
 *
 *   <Packs-Ordner>/mods/controls/<id>/entry.json + content.sbcontrols       (Steuerungen)
 *   <Packs-Ordner>/mods/vtconfigs/<id>/entry.json + content.sbloadout.json  (VT-Konfigurationen, nur LoC)
 *
 * Texturpakete bleiben in ihrer Ablage (packs.json je Spiel, Herkunft <pack>.gamebanana.json); die Library bildet sie ab
 * und kopiert nichts. <id> entsteht nur aus festen Mustern und Zahlen: "gb<Mod-ID>-<Datei-ID>" (GameBanana) bzw.
 * "local-<n>" (Datei-Import, Uebernahme) - nie aus Netz- oder Dateitexten. Die Nutzdatei hat einen festen Namen.
 * entry.json wird zuletzt geschrieben (atomar): ein Ordner ohne gueltige entry.json ist kein Eintrag.
 *
 * entry.json (Format v1, nur vom Launcher geschrieben, beim Lesen trotzdem unvertrauenswuerdig):
 *   {"format": "steelbound-mod-entry", "version": 1, "kind": "controls"|"vtconfig", "game": "sb"|"loc",
 *    "name": <= 80 Byte, "author": <= 80 Byte, "mod_version": <= 32 Byte ASCII, "added": Unix-Zeit,
 *    "profile": "user_..." (nur Steuerungen, optional), "profile_md5": 32 hex (MD5 der Profildatei beim Anlegen, optional,
 *    nur mit "profile"; Nachtrag 1: vor Use/Delete verglichen - geaendert = nie still loeschen),
 *    "source": {"type": "gamebanana", "mod": n, "file": n, "md5": 32 hex, "file_name": <= 160 Byte, "file_date": t}
 *            | {"type": "local", "file_name": <= 160 Byte}
 *            | {"type": "migrated", "file_name": <= 160 Byte}   (eigenes Profil aus der einmaligen Uebernahme)
 *            | {"type": "bundled", "bundled": n, "md5": 32 hex, "file_name": <= 160 Byte, "mod": n, "file": n}}
 *   W895: "bundled" = mit Steelbound ausgeliefert (data/bundled_mods.json, Nutzdatei data/mods/<Datei>); id
 *   "bundled-<n>", md5 = MD5 der ausgelieferten Datei, mod/file = GameBanana-Mod/-Datei desselben Mods (0 = unbekannt).
 *   W930: Mitgeliefertes ist nie entfernbar/ausblendbar. "hidden": true|false (nur bundled, W895-Altbestand) wird
 *   noch gelesen, aber nie geschrieben; lml_bundled_sync schreibt solche Eintraege ohne "hidden" neu (wieder sichtbar).
 *   W922: optional "modified": Unix-Zeit des letzten Ueberschreibens (lml_replace); fehlt bei aelteren Eintraegen.
 * Strenge Pruefung ueber lwj_sdoc (launcher_wpjson.c, eine JSON-Regel), hoechstens LML_ENTRY_MAX Byte; ein Fehler
 * verwirft den Eintrag (nichts halb). Unbekannte Schluessel werden gezaehlt und ignoriert. Fuzz-Ziel
 * tests/fuzz/proj_launcher/fuzz_mod_entry.c. Nachtrag 1: Ordner mit Reparse Point (mods/, Art-Ordner, Eintrag) werden
 * weder gelesen noch beschrieben noch geloescht; zu lange Pfade brechen ab (nie abgeschnittene Pfade). ASCII-Quelltext. */
#ifndef LAUNCHER_MODLIB_H
#define LAUNCHER_MODLIB_H

#include <stddef.h>

#define LML_FORMAT "steelbound-mod-entry"
#define LML_VERSION 1
#define LML_ENTRY_MAX 8192
#define LML_MAX 128          /* Eintraege je Art */
#define LML_ID_MAX 32        /* "gb123456789-123456789" */

/* W897 HANGAR: Sammlung = diese Ablage; dazu die Art "colors" (<root>/colors/<id>/content.sbcolors.json, Schemata und
 * Liveries) und die Herkunft "game" (aus dem Spielstand gespeichert) bzw. "made" (im Hangar erstellt), beide ohne
 * GameBanana-Felder. Optional "description" (<= LML_DESC Byte, Zeichenregel lwj_text_ok) fuer game/made/local. */
enum { LML_K_CONTROLS = 1, LML_K_VTCONFIG = 2, LML_K_COLORS = 3, LML_K_INSIG = 4 }; /* = LGB_KIND_CONTROLS / LGB_KIND_LOADOUT;
                                                                          * INSIG: W928 Insignien-Pack (<root>/insignia/<id>/
                                                                          * content.sbinsignia.zip, nur LoC, streng mit ipk_read) */
enum { LML_SRC_LOCAL = 0, LML_SRC_GB = 1, LML_SRC_MIGRATED = 2, LML_SRC_GAME = 3, LML_SRC_MADE = 4,
       LML_SRC_BUNDLED = 5 }; /* MIGRATED: eigenes Profil (Uebernahme), BUNDLED: W895 mitgelieferter Mod */
#define LML_DESC 300
enum { LML_OK = 0, LML_E_IO, LML_E_BIG, LML_E_JSON, LML_E_FORMAT, LML_E_FIELD, LML_E_N };

typedef struct {
    int kind;                 /* LML_K_* */
    int loc;                  /* 1 = Line of Contact, 0 = Steel Battalion */
    char name[96], author[96], mod_version[40];
    long long added;
    char profile[64];         /* Steuerung: lokales Profil (user_*), "" = keins */
    char profile_md5[33];     /* MD5 der Profildatei beim Anlegen, "" = unbekannt */
    int src;                  /* LML_SRC_* */
    int mod_id, file_id;      /* GameBanana */
    char md5[33];
    char file_name[164];
    long long file_date;
    int bundled;              /* W895: Nummer in bundled_mods.json (1..9999), nur LML_SRC_BUNDLED */
    int hidden;               /* W895-Altbestand (nur bundled): gelesen, nie geschrieben, von niemandem ausgewertet (W930) */
    char desc[LML_DESC + 4];  /* W897: Beschreibung ("" = keine) */
    long long modified;       /* W922: zuletzt ueberschrieben (Unix-Zeit, optional "modified"), 0 = nie */
    int unknown;              /* ignorierte Schluessel */
} lml_entry_t;

/* W895: mitgelieferte Mods (<Programmordner>/data/bundled_mods.json, Format v1, nur von uns geschrieben, trotzdem streng
 * gelesen - Fuzz-Ziel fuzz_mod_entry):
 *   {"format": "steelbound-bundled-mods", "version": 1, "mods": [{"id": n, "kind": "vtconfig"|"controls",
 *    "game": "loc"|"sb", "file": "<name>.sbloadout.json" (nur [A-Za-z0-9_.-], Endung passend zur Art, liegt in
 *    data/mods/), "title", "author", "mod_version", "gamebanana_mod_id": n (0 = noch nicht hochgeladen),
 *    optional "gamebanana_file_id": n, "gamebanana_md5": 32 hex (MD5 der hochgeladenen Zip-Datei)}]} */
#define LML_BUNDLED_FORMAT "steelbound-bundled-mods"
#define LML_BUNDLED_MAX 16
typedef struct {
    int no, kind, loc;
    char file[96], title[96], author[96], mod_version[40];
    int gb_mod, gb_file;
    char gb_md5[33];
    char ship_md5[33]; /* MD5 der ausgelieferten Datei (setzt der Aufrufer vor lml_bundled_sync) */
} lml_bundled_t;
int lml_bundled_parse(const char *buf, size_t len, lml_bundled_t *out, int cap); /* Zahl, -1 = ungueltig */
/* Ablage an die ausgelieferten Mods angleichen: fehlender Eintrag -> anlegen (Kopie data_dir/mods/<file>), andere
 * Datei/Kopfdaten oder "hidden" (W930) -> Nutzdatei + entry.json ersetzen ("added" bleibt), bundled-<n> ohne Gegenstueck ->
 * entfernen. Die Kopie in der Ablage gilt nur als aktuell, wenn ihr MD5 (md5) dem der ausgelieferten Datei gleicht
 * (R1: sonst neu kopiert). Nie werden Piloten oder die aktive Konfiguration angefasst. Rueckgabe: Zahl geaenderter Eintraege,
 * -1 = Ablage unbrauchbar. now = Unix-Zeit fuer neue Eintraege. */
typedef int (*lml_md5_fn)(const char *path_u8, char hex[33]); /* 1 = ok (lgb_md5_file) */
int lml_bundled_sync(const char *root, const char *data_dir_u8, const lml_bundled_t *b, int n, long long now,
                     lml_md5_fn md5);

typedef struct {
    char id[LML_ID_MAX];
    lml_entry_t e;
    int has_payload;          /* content.<ext> vorhanden */
} lml_item_t;

/* ---- Lesen/Schreiben (ohne Dateien; Fuzz-Ziel) ---- */
int lml_entry_parse(const char *buf, size_t len, lml_entry_t *e); /* LML_OK; bei Fehler ist e leer */
int lml_entry_build(const lml_entry_t *e, char *out, size_t cap); /* Laenge, -1 = ungueltig/passt nicht */
int lml_entry_valid(const lml_entry_t *e);                        /* Felder nach denselben Regeln wie der Leser */
int lml_id_ok(const char *id);                     /* nur "gb<n>-<n>" / "local-<n>" / "bundled-<n>" (W895) */
int lml_profile_ok(const char *p);                                /* "user_" + [A-Za-z0-9_.-], <= 63 */
const char *lml_kind_dir(int kind);                               /* "controls" | "vtconfigs" | "colors" | "insignia" | NULL */
const char *lml_payload_name(int kind); /* "content.sbcontrols" | "content.sbloadout.json" | "content.sbcolors.json" */
void lml_name_clean(const char *in, char *out, size_t cap, size_t limit); /* fremden Text fuer name/author zuschneiden */
/* Dateiname aus einem Pfad (ohne Ordner, ohne Endung ext, Gross-/Kleinschreibung egal) als Anzeigetext: wie
 * lml_name_clean, <= limit Byte an UTF-8-Zeichengrenzen; beliebig lange Pfade (Nachtrag 1: kein strcpy_s-Absturz) */
void lml_file_title(const char *path, const char *ext, char *out, size_t cap, size_t limit);

/* ---- Ablage (root = <Packs-Ordner>/mods, UTF-8) ---- */
int lml_scan(const char *root, int kind, lml_item_t *out, int cap, int *bad); /* Zahl, sortiert (neueste zuerst) */
int lml_find_gb(const char *root, int kind, int mod_id, int file_id, char *id, size_t cap); /* 1 = vorhanden */
/* Eintrag anlegen: GameBanana -> id "gb<mod>-<file>" (vorhandener wird ersetzt), sonst naechstes freies "local-<n>".
 * payload = Datei, die als content.<ext> kopiert wird (NULL = ohne Nutzdatei). 0 = ok, id = angelegter Eintrag. */
int lml_add(const char *root, const lml_entry_t *e, const char *payload_u8, char *id, size_t cap);
int lml_update(const char *root, int kind, const char *id, const lml_entry_t *e); /* entry.json neu schreiben */
int lml_remove(const char *root, int kind, const char *id);                    /* entry.json, Nutzdatei, Ordner */
/* W922 HANGAR-EDIT: eigenen Eintrag ueberschreiben (nur Herkunft local/game/made; Mods, mitgelieferte und uebernommene
 * Eintraege nie). Herkunft und "added" muessen gleich bleiben (sonst LML_E_FIELD). Die bisherige Fassung bleibt als
 * Sicherung im Eintragsordner (<Nutzdatei>.prev + entry.json.prev, genau eine Stufe; eine neue Sicherung ersetzt die
 * alte erst, wenn der neue Stand geschrieben ist). payload_u8 = neue Nutzdatei (wird kopiert). Reihenfolge: Sicherung
 * unter Zwischennamen, Nutzdatei ersetzen, entry.json atomar; Fehler -> alter Stand bleibt bzw. wird zurueckgelegt. */
int lml_replace(const char *root, int kind, const char *id, const lml_entry_t *e, const char *payload_u8);
int lml_prev_exists(const char *root, int kind, const char *id); /* 1 = Sicherung der vorigen Fassung vorhanden */
/* vorige Fassung zuruecklegen (einmal; die Sicherung ist danach weg). Die gesicherte entry.json wird vorher streng
 * gelesen (gleiche Art, eigene Herkunft). LML_OK oder Fehler (nichts geaendert). */
int lml_restore_prev(const char *root, int kind, const char *id);
void lml_payload_path(const char *root, int kind, const char *id, char *out, size_t cap); /* "" = ungueltig/Reparse */
/* zuletzt angewendete VT-Konfiguration (Status "in use"): <root>/vtconfigs/last_applied.txt = id bzw. leer */
void lml_last_get(const char *root, char *id, size_t cap);
int lml_last_set(const char *root, const char *id);
/* Einmalige Uebernahme je Art (Marke <root>/migrated_v1_<controls|vtconfigs>.txt): 1 = schon erledigt (oder Ablage
 * unbrauchbar), sonst 0. Die Marke setzt der Aufrufer erst nach Erfolg (lml_migrated_mark). */
int lml_migrated(const char *root, int kind);
int lml_migrated_mark(const char *root, int kind);

#endif
