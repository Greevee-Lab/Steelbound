/* launcher_hangar.h - W897 HANGAR (Phase 2, Teil 2a): Kern ohne Fenster - Pilotdateien (Farben + Waffensaetze),
 * Werkstabelle (lokal aus dem Spiel des Nutzers erzeugt), Herkunft je Pilot/VT/Pattern (Seitendatei), Schreiben mit
 * Sicherung + Undo-Verlauf, Sammlung (= W894-Library um Waffensaetze/Farben/Liveries erweitert).
 *
 *  Pilotdateien (VT_COLORS.md, LOC_RE1 §3.1): aktueller Gamertag (1 PC = 1 Gamertag): <hdd>\TDATA\43430009\
 *  SYSTEMLINK\LINKUSER, <Tag>CAMP\CAMPUSER, <Tag>FREE\LIVEUSER (Tag aus <hdd>\steelbound_live.txt zum Konto). Farben im
 *  Pilotblock +0x18: 35 VT x 4 Patterns x 11 Teile x (H, L, S) float; Waffensaetze +0x4854 (loc_wpreset_file.h).
 *  Geschrieben werden nur diese Bytes; Kopf/Signatur bleiben (keine Pruefsumme).
 *  Werkstabelle: Werksfarbe je VT/Pattern und Teile je VT stehen nur im Spiel. Der Launcher liest sie aus der
 *  default.xbe des eingestellten LoC-Abbilds des Nutzers (nur die zwei bekannten 1.0-Fassungen) und legt eine Kopie in
 *  <LoC-Daten>\hangar\vt_factory.bin ab - nie Spieldaten im Quelltext oder Repo.
 *  Herkunft: <hdd>\_hangar\origins.txt (Launcher-Seitendatei, Spielstand bleibt unveraendert): je Pilot/VT/Slot die
 *  Herkunft, der Sammlungs-Eintrag und ein FNV-1a der geschriebenen Bytes. Stimmen die Bytes nicht mehr, gilt der Slot
 *  als "Own - in game" (oder Werk, wenn er der Werksfarbe gleicht).
 *  Sicherung: <hdd>\_backup\hangar-JJJJMMTT-hhmmss[-n]\ (fNN.bin, manifest.txt mit Text und FNV des geschriebenen
 *  Stands, origins_prev.txt, ggf. active_prev.* der W892-Konfiguration fuer neue Piloten). Undo nimmt die juengste
 *  nicht rueckgaengig gemachte Sicherung (hangar-* und die aelteren loadouts-* von W873/W892), beliebig oft hintereinander.
 * ASCII-Quelltext. */
#ifndef LAUNCHER_HANGAR_H
#define LAUNCHER_HANGAR_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>
#include "launcher_colors.h"
#include "launcher_modlib.h"
#include "launcher_wpjson.h"
#include "loc_colors_rule.h"

#define HG_NVT 35
#define HG_NPAT 4
#define HG_NPART 11
#define HG_ENT 0x84
#define HG_COL_OFF 0x18u /* im Pilotblock */
#define HG_MAXP 6
#define HG_SLOT_WS 4     /* Slot "Waffensaetze" neben den Patterns 0..3 */
#define HG_MAXO 1024     /* Herkunfts-Eintraege */
#define HG_MAXI 400      /* Sammlungs-Eintraege */
#define HG_REF 48

/* ---- Werkstabelle ---- */
typedef struct {
    int ok;
    uint8_t fac[HG_NVT][HG_NPAT][HG_ENT];
    uint8_t parts[HG_NVT][HG_NPART];
} hg_rom_t;

/* aus einer default.xbe (Bytes): Abschnittstabelle, beide Tabellen in initialisierten Daten, Werte plausibel
 * (0..1, Teile-Flags 0/1, 31 VTs mit Teilen). 0 = ok. */
int hg_rom_from_xbe(const uint8_t *xbe, size_t n, hg_rom_t *r);
int hg_rom_save(const wchar_t *path, const hg_rom_t *r); /* 0 = ok */
int hg_rom_load(const wchar_t *path, hg_rom_t *r);       /* 0 = ok */

/* ---- Pilotdateien ---- */
enum { HG_MODE_CAMP = 0, HG_MODE_FREE, HG_MODE_LINK };
typedef struct {
    wchar_t rel[160];
    int mode;
    char name[20];
    uint8_t *d;   /* Dateiinhalt (LWPF_SIZE), NULL = nicht lesbar/fremd */
    int foreign;  /* vorhanden, aber unbekannter Kopf/Signatur: nur anzeigen, nie schreiben */
    uint64_t fnv; /* beim Lesen */
} hg_pilot_t;

/* Gamertag des Kontos aus <hdd>\steelbound_live.txt ("a<ID> <Tag>"); 1 = gefunden */
int hg_live_tag(const wchar_t *hdd, uint32_t account, char tag[16]);
/* Piloten des Gamertags (tag "" = nur System Link). Rueckgabe Zahl. */
int hg_pilots_load(const wchar_t *hdd, const char *tag, hg_pilot_t *p, int cap);
void hg_pilots_free(hg_pilot_t *p, int n);

uint8_t *hg_pat(uint8_t *d, int vt, int pat);        /* 0x84 B eines Patterns im Dateipuffer */
const uint8_t *hg_patc(const uint8_t *d, int vt, int pat);
int hg_vt_has_sets(int vt);                         /* VT mit Waffenlisten (loc_wpreset_vt.h) */
/* TYPE A/B/C (lwp_entry) eines VT aus dem Puffer; ok[t] = 0, wenn der Satz nicht der Regel entspricht */
void hg_sets_read(const uint8_t *d, int vt, lwp_entry e[3], int ok[3]);
int hg_sets_factory(const uint8_t *d, int vt);       /* 1 = alle drei Saetze = Werks-Ausruestung */
int hg_set_factory(const uint8_t *d, int vt, int type); /* W927: 1 = TYPE type (0..2) = Werks-Ausruestung */
uint64_t hg_sets_hash(const uint8_t *d, int vt);
int hg_pat_factory(const hg_rom_t *r, const uint8_t *d, int vt, int pat); /* 1 = Werksfarbe (Muster 0 oder eigenes) */
/* H/L/S (0..1) eines Teils */
void hg_part_hls(const uint8_t *pat, int part, float hls[3]);
/* Pattern -> Schema-Werte (Werksteile als "factory", sonst Menue-Ganzzahlen) */
void hg_pat_to_lcs(const hg_rom_t *r, const uint8_t *pat, int vt, int p, lcs_pat *out);
/* Schema-Werte -> Bytes fuer (vt, p): Zahl n wie das Menue, "factory" = Werkswert dieses Patterns */
void hg_lcs_to_pat(const hg_rom_t *r, const lcs_pat *in, int vt, int p, uint8_t out[HG_ENT]);

/* ---- Herkunft ---- */
enum { HG_O_FACTORY = 0, HG_O_OWN, HG_O_GAME, HG_O_MADE, HG_O_FILE, HG_O_MOD, HG_O_INCL, HG_O_N };
typedef struct {
    wchar_t rel[160];
    int vt, slot, origin;
    char ref[HG_REF];  /* Sammlungs-Eintrag: "ws:<id>", "col:<id>", "incl:community" */
    char label[96];
    uint64_t h;
} hg_orig_t;

int hg_orig_load(const wchar_t *hdd, hg_orig_t *o, int cap);
int hg_orig_save(const wchar_t *hdd, const hg_orig_t *o, int n); /* 0 = ok (atomar) */
const char *hg_origin_tag(int origin);                            /* "game", "made", ... */
int hg_origin_from_tag(const char *t);

/* ---- Kontext ---- */
typedef struct {
    wchar_t hdd[600];
    hg_rom_t *rom; /* vom Aufrufer, ok = 0 erlaubt (dann keine Werkserkennung der Farben) */
    hg_pilot_t p[HG_MAXP];
    int np;
    hg_orig_t *o;
    int no;
} hg_ctx_t;

int hg_ctx_load(hg_ctx_t *c, const wchar_t *hdd, const char *tag, hg_rom_t *rom); /* 0 = ok */
void hg_ctx_free(hg_ctx_t *c);
/* Herkunft eines Slots (Pattern 0..3 oder HG_SLOT_WS) mit gueltigem Eintrag (Hash passt). rec darf NULL sein. */
int hg_cell_origin(const hg_ctx_t *c, int pi, int vt, int slot, const hg_orig_t **rec);

/* ---- Schreiben (Transaktion auf Arbeitskopien) ---- */
typedef struct {
    uint8_t *w[HG_MAXP]; /* Arbeitskopien */
    int dirty[HG_MAXP];
    hg_orig_t *o;        /* neue Herkunftstabelle */
    int no;
    int changes, skipped;
    int newp;            /* 1 = Waffensaetze fuer neue Piloten aendern (newp_doc / newp_off) */
    int newp_off;        /* 1 = neue Piloten wieder Werks-Ausruestung */
    int newp_own;        /* 0 = Community-Standard (mitgeliefert), 1 = newp_doc */
    lwj_doc_t *newp_doc;
    int newp_col;        /* W897 2b: Farben fuer neue Piloten - 0 unveraendert, 1 setzen (ncol), 2 Werksfarben */
    lcr_entry *ncol;
    int nncol;
    char ncol_name[96];
} hg_tx_t;

int hg_tx_begin(hg_ctx_t *c, hg_tx_t *t); /* 0 = ok */
void hg_tx_end(hg_tx_t *t);
/* Pattern schreiben; ovw = 0: nur, wenn das Pattern Werksfarbe hat (sonst skipped++). Rueckgabe 1 = geaendert. */
int hg_tx_pattern(hg_ctx_t *c, hg_tx_t *t, int pi, int vt, int pat, const lcs_pat *src, int ovw, int origin,
                  const char *ref, const char *label);
/* W925: wie hg_tx_pattern, aber nur die Teile in mask (Bit k = Teil k) - die uebrigen bleiben Byte fuer Byte */
int hg_tx_pattern_parts(hg_ctx_t *c, hg_tx_t *t, int pi, int vt, int pat, const lcs_pat *src, int ovw, unsigned mask,
                        int origin, const char *ref, const char *label);
int hg_tx_pattern_reset(hg_ctx_t *c, hg_tx_t *t, int pi, int vt, int pat);
/* Waffensatz e (vt, type) schreiben; Rueckgabe 1 = geaendert, 0 = gleich, -1 = Satz ungueltig */
int hg_tx_set(hg_ctx_t *c, hg_tx_t *t, int pi, const lwp_entry *e);
void hg_tx_ws_origin(hg_ctx_t *c, hg_tx_t *t, int pi, int vt, int origin, const char *ref, const char *label);
int hg_tx_ws_reset(hg_ctx_t *c, hg_tx_t *t, int pi, int vt);
/* Herkunft eines Slots ohne Byte-Aenderung setzen (z. B. nach "Save to collection") */
void hg_tx_mark(hg_ctx_t *c, hg_tx_t *t, int pi, int vt, int slot, int origin, const char *ref, const char *label);

/* Hook fuer neue Piloten (W892-Konfiguration): Sichern bzw. Setzen uebernimmt die Oberflaeche (launcher_gui_wpshare.c) */
typedef struct {
    void (*keep_prev)(const wchar_t *bk, const hg_tx_t *t); /* vor dem Aendern: vorherigen Zustand in die Sicherung */
    int (*apply)(const hg_tx_t *t);       /* 0 = ok */
    void (*undo_after)(const wchar_t *bk);
} hg_newp_fn;
void hg_set_newp_fn(const hg_newp_fn *f);

/* Schreiben: Dateien seit dem Lesen unveraendert?, Sicherung, atomar schreiben + zuruecklesen, Herkunft. label = Text
 * des Schritts (Undo-Verlauf). 0 = geschrieben, 1 = nichts zu tun, 2 = nur Herkunft gemerkt (kein Undo-Schritt),
 * -1 = Fehler (err, nichts geschrieben bzw. Sicherung bleibt). */
int hg_commit(hg_ctx_t *c, hg_tx_t *t, const char *label, char *err, size_t ecap);

/* ---- W897 2b: Farben fuer neue Piloten (Tabelle loc_colors_rule.h, liest der Client beim Anlegen eines Piloten) ---- */
void hg_lcr_from_lcs(const lcs_pat *p, int vt, int pat, lcr_entry *e);
/* Eintraege add in tab (n, cap) uebernehmen: gleicher VT/Pattern wird ersetzt. Rueckgabe neue Zahl. */
int hg_lcr_merge(lcr_entry *tab, int n, int cap, const lcr_entry *add, int na);
/* Datei lesen: Zahl der Eintraege (name = Kommentar "# name: ..." oder ""), -1 = nicht lesbar */
int hg_lcr_load(const wchar_t *path, lcr_entry *e, int cap, char *name, size_t ncap);
int hg_lcr_save(const wchar_t *path, const lcr_entry *e, int n, const char *name); /* 0 = ok (atomar) */

/* ---- Farbwahl (Paint shop): naechste Farbe, die das Spielmenue zeigen kann ----
 * Bezug ist das Farbfeld in EDIT VT COLOR = Spielformel ohne Faktor (lcs_rgb model 0); im Spielbild gemessen (W897 2b,
 * docs/VT_COLORS.md §2): Farbfeld = Formel x 0.84..0.87 gleichmaessig (Bildschirmfilter), Modell im Menue-Licht nicht heller.
 * Abstand: CIELAB Delta E (CIE76) - der Bereich des Spiels ist dunkel, RGB-Abstaende taeuschen dort. */
#define HG_DE_OFF 50 /* Delta E x 10: ab 5.0 deutlich sichtbar -> "closest possible" */
typedef struct {
    int h, l, s;     /* Menue-Werte 0..100 */
    uint8_t rgb[3];  /* so zeigt es das Menue-Farbfeld */
    int de10;        /* Abstand zum Wunsch, Delta E x 10 */
    int step10;      /* groesste Aenderung (Delta E x 10) bei einem Menue-Schritt (+-1 in H, L oder S) an dieser Stelle */
    int off;         /* 1 = "closest possible": deutlich sichtbar weiter weg als ein Menue-Schritt */
} hg_near_t;
void hg_menu_rgb(int h, int l, int s, uint8_t rgb[3]); /* Menue-Farbfeld aus Ganzzahlen 0..100 */

/* Anzeige "Model look" (W897 2c, nur Darstellung - Werte, Suche und "closest possible" bleiben auf der Menue-Formel):
 * Menue-Farbe so skaliert, dass ihre Helligkeit der gemessenen Modellflaeche entspricht. Messung (VT_COLORS.md §2, 23
 * Flaechen in 3 Spielbildern, 75. Perzentil, Bildschirmfilter herausgerechnet): Summe R+G+B am Modell ~ 187 + 0.43*L
 * (L 0..100), fast unabhaengig von der Menue-Helligkeit 3*(30+35*L/100). Faktor damit L 0: x2.08, L 50: x1.46,
 * L 100: x1.18; Farbton/Saettigung bleiben. */
#define HG_LOOK_MENU 1
#define HG_LOOK_MODEL 0
#define HG_LOOK_T0 187.0 /* Summe am Modell bei L 0 */
#define HG_LOOK_TL 0.43  /* Zuwachs je L-Punkt */
double hg_model_gain(float l);                     /* l wie im Pilotblock (0..1) */
void hg_look_rgb(int look, float l, uint8_t rgb[3]); /* Menue-Farbe -> Anzeige (HG_LOOK_*) */
double hg_delta_e(const uint8_t a[3], const uint8_t b[3]);
void hg_nearest(const uint8_t want[3], hg_near_t *r);

/* ---- Weapon shop (2d): dieselbe Regel wie der Client (lwp_build, eingebaute VT-Tabellen loc_wpreset_vt.h) ----
 * Auswahl je Platz und Begruendungen werden aus der Regel abgeleitet (keine zweite Regelkopie); hg_ws_check entscheidet
 * gueltig/ungueltig allein ueber lwp_build und nennt nur den Grund. */
enum { HG_WS_OK = 0, HG_WS_FIXED, HG_WS_NOTALLOWED, HG_WS_EMPTY1, HG_WS_TANK, HG_WS_NOVT };
#define HG_WS_SLOTS 7 /* Haupt 1-3, Neben 1-3, Zusatztank */
int hg_ws_vt(int vt, lwp_vt *v);                                /* 1 = VT hat Waffensaetze */
int hg_ws_options(int vt, int slot, uint8_t *ids, int cap);     /* waehlbare Werte (Waffen-ID, 0xFF leer; Tank-Wert) */
void hg_ws_factory(int vt, int type, lwp_entry *e);             /* Werks-Ausruestung wie die Neuanlage */
int hg_ws_check(const lwp_entry *e, int *slot);                 /* HG_WS_*, *slot = betroffener Platz 0..6 oder -1 */
int hg_ws_same(const lwp_entry *a, const lwp_entry *b);         /* gleiche Waffen und Tank */

typedef struct {
    char name[96];
    int vt, type;                 /* gezeigter VT, TYPE 0..2 */
    lwp_entry e[32][3];
    uint8_t has[32][3];           /* im Pack (geaendert bzw. aus der Quelle uebernommen) */
    uint8_t bad[32][3];           /* aus der Quelle ungueltig: nicht uebernommen, markiert */
    char start[100];
    int cmp;                      /* Vergleich: 0 keiner, 1 Werk, 2+i Pilot, 100+i Sammlungseintrag */
    char cmp_name[100];
    lwp_entry ce[32][3];
    uint8_t cok[32][3], chas[32][3];
    /* W922: "Only my changes" (Standard) vergleicht mit der Quelle "Start from" (base); "Whole configuration" (whole = 1)
     * nimmt wie bisher alles, was vom Werk abweicht (has). Ein geaenderter VT kommt mit TYPE A/B/C. bsrc = Typ gehoert
     * zur Quelle (Werk/Pilot: alle, Eintrag: seine Saetze); bin = Satz des eigenen Eintrags (bleibt drin, auch ungeaendert);
     * drop = Typ bewusst zurueckgesetzt (Reset type / Reset VT: nicht im Pack bzw. aus dem eigenen Eintrag entfernt). */
    lwp_entry base[32][3];
    uint8_t bsrc[32][3], bin[32][3], drop[32][3];
    int whole;
    char sref[HG_REF];            /* Quelle = eigener Sammlungs-Eintrag ("ws:<id>"): Save ueberschreibt ihn, "" = keiner */
    uint8_t hbase[32][3];         /* W922 N2: has beim Start/Speichern (Verwerfen ungespeicherter Aenderungen) */
    char bname[96];               /* Name beim Start/Speichern (eigener Eintrag: anderer Name = Umbenennen) */
    /* W925 "Edit pilot": Quelle ist der Spielstand des Piloten prel (base = dessen Saetze); "Save to pilot" schreibt die
     * geaenderten Saetze (e != base) direkt hinein. pfnv/phash = Datei bzw. Saetze je VT beim Laden (Konflikt: der
     * Spielstand hat sich inzwischen geaendert), pundo = Sicherung des letzten eigenen Speicherns ("Undo last save") */
    int pmode;
    wchar_t prel[160];
    uint64_t pfnv, phash[32];
    wchar_t pundo[600];
} hg_wshop_t;

/* ---- Zustand des Paint shops (Fenster launcher_gui_hangar.c, Selbsttest) ---- */
/* W897 2b: Paint shop - eine Livery in Bearbeitung (4 Patterns x 11 Teile, Werksteile als "factory") */
typedef struct {
    char name[96];
    int vt, pi, part;     /* Vorschau-VT, Pattern, gewaehltes Teil */
    lcs_pat pat[HG_NPAT];
    lcs_val clip;
    int has_clip;
    char start[100];      /* Anzeige "Start from" */
    int copy_to;          /* Ziel fuer "Copy <P> to" */
    /* W922: Quelle = eigener Farb-Eintrag ("col:<id>", "" = Werk/Pilot/fremd): Save ersetzt darin das geoeffnete Element
     * sel (0..ns-1 Schema, ns.. Livery); skind = dessen Art (HG_K_COL / HG_K_LIV, 0 = keine Quelle aus der Sammlung) */
    char sref[HG_REF];
    int sel, skind;
    int spat;             /* W922 N2: Schema - Pattern-Reiter mit den Farben des Schemas (Save nimmt diesen) */
    lcs_pat bpat[HG_NPAT]; /* Stand beim Start/Speichern (ungespeicherte Aenderungen, Zaehler) */
    char bname[96];
    /* W925 "Edit pilot": alle VTs des Piloten prel - ppat Arbeitsstand, pbase Spielstand beim Laden (pat/bpat = der
     * gezeigte VT); pfnv/phash wie im Weapon shop, pundo = Sicherung des letzten eigenen Speicherns */
    int pmode;
    wchar_t prel[160];
    lcs_pat ppat[32][HG_NPAT], pbase[32][HG_NPAT];
    uint64_t pfnv, phash[32][HG_NPAT];
    wchar_t pundo[600];
} hg_paint_t;

/* Farbwahl */
typedef struct {
    int part, all;
    uint8_t want[3];
    uint8_t recent[8][3];
    int nrecent;
    hg_near_t res;
    int want_menu;            /* 2c: 1 = want ist eine Menue-Farbe (Palette, Teil, zuletzt benutzt) -> Anzeige wie s_look */
    uint8_t recent_l[8];      /* L 0..100 und Menue-Kennung je zuletzt benutzter Farbe (Anzeige) */
    uint8_t recent_menu[8];
} hg_pick_t;

/* ---- Undo-Verlauf ---- */
typedef struct {
    wchar_t dir[600];
    char label[160];
    char when[24]; /* JJJJ-MM-TT hh:mm */
    int lwpl;      /* 1 = Sicherung von lwpl_apply (loadouts-*: VT-Konfiguration aus Library/Austausch, W873/W892) */
} hg_step_t;
void hg_u8_cut(char *s, size_t lim); /* R1: hoechstens lim Byte, nur an UTF-8-Zeichengrenzen */
int hg_hist(const wchar_t *hdd, hg_step_t *s, int cap); /* nicht rueckgaengig gemachte Schritte, juengster zuerst */
typedef struct {
    int files, written, changed;
    int meta; /* 1 = Herkunft/Neu-Piloten-Vorgaben zurueckgespielt (nur wenn alle Manifestzeilen passten) */
} hg_undo_res;
/* juengsten Schritt zuruecknehmen. 0 = ausgefuehrt, 1 = keiner, -1 = Fehler (err) */
int hg_undo(const wchar_t *hdd, hg_step_t *step, hg_undo_res *r, char *err, size_t ecap);

/* ---- Sammlung ---- */
enum { HG_K_WS = 1, HG_K_COL, HG_K_LIV };
enum { HG_SRC_GAME = 0, HG_SRC_MADE, HG_SRC_FILE, HG_SRC_MOD, HG_SRC_INCL, HG_SRC_N };
typedef struct {
    int kind, src;
    int lkind;               /* LML_K_VTCONFIG / LML_K_COLORS, 0 = mitgeliefert */
    char id[LML_ID_MAX];
    char ref[HG_REF];
    lml_entry_t e;           /* Name, Autor, Beschreibung, Zeit, GameBanana */
    int nsets, nvts, ns, nl; /* Inhalt (Zusammenfassung) */
    uint32_t vtmask;         /* VTs mit Saetzen bzw. VT-Bindungen */
    lcs_pat prev;            /* Vorschau: erstes Schema bzw. Pattern 0 der ersten Livery */
    lcs_pat prevl[HG_NPAT];  /* Vorschau Livery */
    int prev_vt;
} hg_item_t;

/* root = <Packs>/mods; incl_table = mitgelieferte Community-Tabelle (NULL/"" = keine; W895: nur ohne Library-Eintrag
 * "bundled", der sonst selbst als "Included" erscheint). Rueckgabe Zahl (neueste zuerst,
 * Mitgeliefertes am Ende). W930: nichts ist ausgeblendet (Mitgeliefertes immer da, Rest wird wirklich entfernt). */
int hg_coll_scan(const char *root, const wchar_t *incl_table, hg_item_t *out, int cap);
int hg_coll_load_ws(const char *root, const wchar_t *incl_table, const hg_item_t *it, lwj_doc_t *d);  /* 0 = ok */
int hg_coll_load_cs(const char *root, const hg_item_t *it, lcs_doc_t *d);                             /* 0 = ok */

/* ---- Share packs (2c): gewaehlte Eintraege der Sammlung zu einem Pack je Familie ---- */
#define HG_GB_CAT_LOADOUTS 52685 /* GameBanana-Kategorien (Brief W897): Waffensaetze */
#define HG_GB_CAT_COLORS 52693   /* Farben (Color Pattern) */
typedef struct {
    int nws, ncs;                /* gewaehlte Eintraege je Familie */
    int nforeign;                /* davon fremde Inhalte (Mod, mitgeliefert, importiert) */
    char credits[512];           /* "Eintrag by Autor; ..." fuer fremde Inhalte */
    int conflict_vt, conflict_type; /* Waffensaetze: gleicher VT/Typ aus zwei Eintraegen, sonst -1 */
    int too_many;                /* mehr Saetze/Schemata/Liveries, als eine Datei fasst */
    int unreadable;              /* Eintrag nicht lesbar */
} hg_pack_info_t;
/* sel = Indizes in it. Baut ws (Waffensaetze) und cs (Farben) mit Name/Autor/Beschreibung und Credits.
 * Rueckgabe: 0 = eine Familie, 2 = gemischt (zwei Packs), 1 = nichts gewaehlt, -1 = Konflikt/zu viel/nicht lesbar */
int hg_pack_build(const char *root, const wchar_t *incl, const hg_item_t *it, const int *sel, int nsel, const char *name,
                  const char *author, const char *desc, lwj_doc_t *ws, lcs_doc_t *cs, hg_pack_info_t *inf);
/* Upload-Seite der Kategorie (nur oeffnen, der Launcher laedt nie hoch) */
void hg_gb_upload_url(int cat, char *out, size_t cap);

/* Neu anlegen (Herkunft game/made/file); id = neuer Eintrag. 0 = ok */
int hg_coll_add_ws(const char *root, const lwj_doc_t *d, int src, const char *desc, const char *file_name, char *id,
                   size_t cap);
int hg_coll_add_cs(const char *root, const lcs_doc_t *d, int src, const char *desc, const char *file_name, char *id,
                   size_t cap);
/* Datei importieren (.sbloadout.json oder .sbcolors.json, Art am Inhalt): Herkunft "Imported", nichts angewendet.
 * 0 = ok (*kind = HG_K_*), sonst LCS_E_* / LWJ-Fehler in msg (englisch) */
int hg_coll_import(const char *root, const wchar_t *path, char *id, size_t cap, int *kind, char *msg, size_t mcap);
/* Umbenennen/Details (nur game/made/file): Name Pflicht; pattern/vt (-2 = unveraendert) fuer Ein-Schema-/Livery-Dateien */
int hg_coll_rename(const char *root, const hg_item_t *it, const char *name, const char *desc, int pattern, int vt);
/* Entfernen (aendert nie Piloten). W930 (#272): Mitgeliefertes ("Included with Steelbound", Tabelle oder Library-
 * Eintrag bundled) ist nie entfernbar und nicht ausblendbar - hg_coll_remove lehnt es ab (-1), hg_coll_removable = 0. */
int hg_coll_removable(const hg_item_t *it); /* 1 = entfernbar */
int hg_coll_remove(const char *root, const hg_item_t *it);
int hg_src_from_entry(const lml_entry_t *e);
/* W922 HANGAR-EDIT: eigene Eintraege (Saved from game, Made in Hangar, Imported) weiterbearbeiten und ueberschreiben;
 * Mods, Mitgeliefertes, Spielstaende und Werk sind nur Startpunkt ("Save as new..."). Ueberschreiben: Name neu,
 * Herkunft/Erstelldatum bleiben, "modified" = jetzt, vorige Fassung als Sicherung (eine Stufe, lml_replace). */
int hg_coll_own(const hg_item_t *it); /* 1 = ueberschreibbar */
/* Waffensaetze ersetzen (Kopf der Datei - Autor, Beschreibung, Nennung - bleibt). 0 = ok */
int hg_coll_save_ws(const char *root, const hg_item_t *it, const lwp_entry *e, int n, const char *name);
/* Farben ersetzen: d = ganzer neuer Inhalt (Kopf, Schemata, Liveries); Name wird gesetzt. 0 = ok */
int hg_coll_save_cs(const char *root, const hg_item_t *it, lcs_doc_t *d, const char *name);
int hg_coll_has_prev(const char *root, const hg_item_t *it);  /* 1 = "Undo last save" moeglich */
int hg_coll_undo_save(const char *root, const hg_item_t *it); /* vorige Fassung zurueck. 0 = ok */

#endif
