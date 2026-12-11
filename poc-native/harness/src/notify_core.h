/* notify_core.h - W787 NOTIFY (GitHub #226): reiner Kern des Benachrichtigungssystems (ohne Fenster, ohne D3D, ohne
 * Spielzugriff; Selbsttest tests/notify_selftest.c). Anbindung, Zeichnung und API fuer Aufrufer: notify.h.
 *
 * Warteschlange (nf_state):
 *  - Eintrag = Prioritaet (Info / Warnung / Problem), Schluessel, Titel, Text, Anzeigedauer, Flags.
 *  - Gleicher Schluessel ersetzt den Eintrag an Ort und Stelle (Text/Prioritaet neu, Anzeigedauer beginnt neu, kein
 *    erneutes Einblenden) - z. B. Verbindungszustand je Pilot: "weg - warte (12 s)" -> "ist zurueck".
 *  - Gleicher Schluessel und gleicher Text: nur Anzeigedauer verlaengern (Entprellung), mit NF_F_COUNT Zaehler "x2".
 *  - Gleiche Meldung kurz nach ihrem Ende (NF_REPEAT_MS) wird nicht erneut gezeigt (keine Wiederholung jede Sekunde).
 *  - Hoechstens NF_SHOW gleichzeitig sichtbar (Vorrang Problem > Warnung > Info, gleiche Stufe: schon sichtbar vor
 *    neu, dann aelter vor neuer); weitere warten. NF_F_STICKY bleibt bis nf_clear (Aufloesung), mindestens
 *    NF_MIN_SHOW_MS.
 *  - Stufe der Einstellung notify_level: 0 aus (nur NF_F_ESSENTIAL: Spiel steht sonst ohne Erklaerung), 1 nur Warnungen
 *    und Probleme, 2 alle.
 *  Zeit = Wanduhr in ms (nur Anzeige, nie im Spielzustand; Lockstep unberuehrt).
 *
 * Platzwahl (nf_place): Sperrflaechen = Anmeldungen dieses Bildes (Belegungsplan ovs_layout: F2/F3, Chat,
 * Lobby-Infopanel, Widget, Wasserzeichen, ...) + Kernbereiche je Spiel/Ansicht (nf_zones: Zielkreuz/Bildmitte,
 * Hauptmonitor, Untermonitor, Instrumente, HUD-Leisten) in Einheiten der Spielbild-Hoehe um die Bildmitte (Hor+:
 * 4:3 und 16:9 gleich). Kandidaten je Ansicht nach Vorrang (Seitenbalken, obere Ecken - im Spiel am Bildschirmrand,
 * also im Rahmen bzw. Balken, im Menue am Spielbild -, oben mittig, unten rechts); je Kandidat wird entlang seiner Stapelrichtung bis zur ersten freien Lage gerueckt. Ist nichts frei,
 * gewinnt die Lage mit der kleinsten gewichteten Ueberdeckung. Der zuletzt genutzte Kandidat bleibt, solange er frei
 * ist (kein Springen). */
#pragma once
#include <stdint.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NF_MAX 12        /* Eintraege in der Warteschlange */
#define NF_SHOW 3        /* hoechstens gleichzeitig sichtbar (dazu ausblendende) */
#define NF_VIEW_MAX (NF_SHOW + 3)
#define NF_T1 160 /* wie der bisherige Hinweis W278 (Titel 160, Text 200 Zeichen) */
#define NF_T2 200

enum { NF_INFO = 0, NF_WARN = 1, NF_PROBLEM = 2 };
enum {
    NF_F_STICKY = 1u,    /* bleibt bis nf_clear (Aufloesung) */
    NF_F_ESSENTIAL = 2u, /* auch bei notify_level 0 (nur fuer "Spiel wartet/laeuft weiter") */
    NF_F_GOOD = 4u,      /* gute Nachricht (gruen), z. B. "ist zurueck" */
    NF_F_COUNT = 8u      /* gleiche Meldung erneut: Zaehler statt nur Verlaengerung (Nutzer-Aktionen) */
};
enum { NF_LEVEL_OFF = 0, NF_LEVEL_WARN = 1, NF_LEVEL_ALL = 2, NF_LEVEL_N };

#define NF_FADE_IN_MS 220u
#define NF_FADE_OUT_MS 450u
#define NF_MIN_SHOW_MS 1500u
#define NF_TTL_INFO 4000u
#define NF_TTL_WARN 6000u
#define NF_TTL_PROBLEM 8000u
#define NF_TTL_MIN 1200u
#define NF_TTL_MAX 180000u
#define NF_REPEAT_MS 2000u
#define NF_COUNT_MS 300u /* NF_F_COUNT: schneller als das zaehlt nicht (Tastenprellen) */

typedef struct nf_item {
    uint32_t key, thash, seq;
    int prio, count, shown, hiding;
    unsigned flags, ttl;
    uint32_t t_post, t_show, t_hide;
    wchar_t t1[NF_T1], t2[NF_T2];
} nf_item;

typedef struct nf_recent {
    uint32_t key, thash, t_end;
} nf_recent;

typedef struct nf_state {
    nf_item it[NF_MAX];
    int n;
    nf_recent rc[8];
    int rc_i;
    uint32_t seq, gen; /* gen zaehlt jede sichtbare Aenderung (Text, Zaehler, Prioritaet) */
} nf_state;

/* Rueckgaben von nf_post */
enum { NF_R_DROP = 0, NF_R_NEW = 1, NF_R_UPDATE = 2, NF_R_MERGE = 3, NF_R_REPEAT = 4 };

typedef struct nf_view {
    uint32_t key, seq, gen;
    int prio, count;
    unsigned flags;
    const wchar_t *t1, *t2;
    float alpha; /* 0..1 */
    float slide; /* 0 = an seinem Platz, 1 = ganz ausgefahren (Ein-/Ausgleiten) */
} nf_view;

uint32_t nf_hash(const char *s);                     /* FNV-1a, nie 0 */
uint32_t nf_hash_w(const wchar_t *a, const wchar_t *b); /* Text-Kennung (Titel + Text), nie 0 */
void nf_reset(nf_state *s);
int nf_level_ok(int level, int prio, unsigned flags);
/* key 0 = aus dem Text abgeleitet. ttl 0 = Standard je Prioritaet. */
int nf_post(nf_state *s, uint32_t now, int level, uint32_t key, int prio, const wchar_t *t1, const wchar_t *t2,
            unsigned ttl, unsigned flags);
/* Aufloesung: Eintrag blendet aus (fruehestens nach NF_MIN_SHOW_MS Anzeige). 1 = gefunden. */
int nf_clear(nf_state *s, uint32_t now, uint32_t key);
/* Zeitsteuerung (je Bild): Auswahl der sichtbaren, Ablauf, Entfernen. */
void nf_step(nf_state *s, uint32_t now, int level);
/* Sichtbare (inkl. ausblendende) in Stapelreihenfolge (Vorrang, dann aelter zuerst). Rueckgabe = Anzahl. */
int nf_view_list(const nf_state *s, uint32_t now, nf_view *out, int max);

/* ------------------------------------------------------------------ Platzwahl */
enum { NF_GAME_SB = 0, NF_GAME_LOC = 1 };
enum { NF_CTX_MENU = 0, NF_CTX_COCKPIT = 1, NF_CTX_VIEW = 2, NF_CTX_N }; /* VIEW = Vollbild-Spielbild ohne Cockpit */
enum { NF_C_BAR_L = 0, NF_C_BAR_R, NF_C_BOX_TL, NF_C_BOX_TR, NF_C_TOP, NF_C_SCR_BR, NF_C_N };
enum { NF_AL_LEFT = 0, NF_AL_CENTER = 1, NF_AL_RIGHT = 2 };
#define NF_MAXBUSY 24
#define NF_MAXZONE 8

typedef struct nf_rect {
    int x, y, w, h;
} nf_rect;

typedef struct nf_place_in {
    int sw, sh;     /* Backbuffer */
    nf_rect box;    /* Spielbild (4:3 bzw. 16:9, ohne Balken) */
    int game, ctx;
    int replay;     /* SB-Wiedergabe/Titel-Demo: Schriftzug REPLAY oben links im Spielbild (Kernbereich) */
    nf_rect busy[NF_MAXBUSY]; /* Anmeldungen dieses Bildes (ohne den Stapel selbst) */
    int nbusy;
    int w, h;       /* Stapel */
    int margin, gap;
    int prev_cand;  /* zuletzt genutzt, -1 = keiner */
} nf_place_in;

typedef struct nf_place_out {
    int x, y, cand, align;
    long cost; /* 0 = frei */
} nf_place_out;

/* Kernbereiche der Ansicht (Pixel) mit Gewicht. Rueckgabe = Anzahl. */
int nf_zones(const nf_place_in *in, nf_rect *z, int *weight, int max);
/* 1 = Lage gefunden (auch mit kleinster Stoerung), 0 = Stapel passt gar nicht auf den Bildschirm. */
int nf_place(const nf_place_in *in, nf_place_out *o);
const char *nf_cand_name(int cand);
const char *nf_ctx_name(int ctx);

#ifdef __cplusplus
}
#endif
