#pragma once
/* launcher_campwar.h - W827 KAMP-K40/K42: Datenschicht des Kampagnen-Tabs (steelnet > Campaign) im Launcher.
 *
 * Quelle ist allein der oeffentliche Export des Kampagnenservers (dieselben statischen Dateien wie die Webseite
 * core.steelbound.dev), nur lesen, ohne Konto und ohne Anmeldung (sbcampaign docs/SCHEMA2.md, W822):
 *   https://api.core.steelbound.dev/v1/campaigns/<id>/war/index.json      Liste der Kriege (Schema 2)
 *   https://api.core.steelbound.dev/v1/campaigns/<id>/war/<n>/war.json    laufender Krieg n (Schema 2, offener Krieg
 *                                                                         nach Konzept §11.4/§11.5)
 *   https://api.core.steelbound.dev/v1/campaigns/<id>.json                Hauptdatei (Schema 1): Seiten, Piloten
 *   https://api.core.steelbound.dev/v1/campaigns/<id>/pilots/<slug>.json  Pilotenprofil (Schema 1): VTs
 *
 * EINE Stelle fuer das Format: Was der Tab zeigt, kommt aus lcw_parse_index / lcw_parse_war / lcw_parse_main /
 * lcw_parse_pilot (Ansichtsmodell und Pruefungen wie toIndex()/toView() in steelcore-web assets/war-model.js, W825).
 * Aendert sich das Exportformat, wird nur launcher_campwar.c angepasst; Zeichnen (launcher_gui_camp.c) liest nie JSON.
 *
 * Abruf: nur HTTPS zum festen Host, GET, keine Weiterleitung, keine Cookies/Anmeldung, System-Proxy, Frist
 * LCW_TIMEOUT_MS, hoechstens LCW_MAX_BYTES (wie MAX_BYTES des Exports, 256 KiB; groessere Antworten werden
 * verworfen, ohne sie ganz zu lesen). Pfade nur aus geprueften Ids (Kriegsnummer als Zahl, nie ein Pfad aus der
 * Antwort). Zwischenspeicher je Pfad im Speicher (Erfolg LCW_TTL_OK_MS, Fehler LCW_TTL_ERR_MS). Kein Log von Namen
 * oder Adressen. Tests ersetzen den Transport (lcw_set_transport), nie Netz. W908: Testweg nur Loopback, nur Testbau
 * (lcw_test_api, unten). Quelltext ASCII. */
#include <stddef.h>

#define LCW_HOST "api.core.steelbound.dev"
#define LCW_PATH_BASE "/v1/campaigns/"
#define LCW_WEB_WAR_URL "https://core.steelbound.dev/#war" /* Reiter War, laufender Krieg (W825) */
#define LCW_MAX_BYTES (256 * 1024)
#define LCW_TIMEOUT_MS 8000
#define LCW_TTL_OK_MS 120000
#define LCW_TTL_ERR_MS 60000
#define LCW_MAX_WEEKS 2000 /* wie MAX_WEEKS der Webseite */

/* Ergebnis eines Abrufs bzw. einer Auswertung */
enum {
    LCW_OK = 0,
    LCW_E_NET,   /* keine Verbindung / Zeitablauf / Abbruch */
    LCW_E_NONE,  /* 404: (noch) kein Export dieser Datei - Leerzustand */
    LCW_E_BIG,   /* groesser als LCW_MAX_BYTES */
    LCW_E_BAD,   /* kaputtes JSON bzw. unerwartetes Schema / andere Kampagne */
    LCW_E_EMPTY, /* leere Antwort (0 Bytes bzw. nur Leerraum) */
    LCW_E_HTTP,  /* anderer HTTP-Status */
    LCW_E_N
};
const char *lcw_err_code(int e); /* "ok", "net", "none", "big", "bad", "empty", "http" */

/* Seiten wie in der Kampagne (camp_presence, W790): 0 = neutral/keine, 1 HSD, 2 PRF, 3 RB */
enum { LCW_NEU = 0, LCW_HSD = 1, LCW_PRF = 2, LCW_RB = 3 };
const char *lcw_side_short(int side); /* "HSD", "PRF", "RB", "" */
void lcw_roman(int n, char *out, size_t cap); /* Kriegsnummer wie die Webseite: 1 -> "I", 14 -> "XIV" */

/* Ereignis eines entschiedenen Turns (chronicle[].event). Regionenmodell (vor W880): TAKEN, NEUTRAL, HQ, WON,
 * NOCHANGE. W880 Feldermodell zusaetzlich FIELDS (Felder bewegt, keine Zone wechselt den Besitzer), DECIDED (Regel b:
 * eine Seite haelt jetzt alle Felder) und FROZEN (entschieden, das Brett steht bis zum Ende der Round). */
enum {
    LCW_EV_NONE = 0, LCW_EV_TAKEN, LCW_EV_NEUTRAL, LCW_EV_HQ, LCW_EV_WON, LCW_EV_NOCHANGE,
    LCW_EV_FIELDS, LCW_EV_DECIDED, LCW_EV_FROZEN
};

#define LCW_MAX_REG 40
#define LCW_MAX_NB 12
#define LCW_NAME_CAP 41
#define LCW_ID_CAP 41
#define LCW_OP_CAP 25     /* W881: Codewort der Operation, hoechstens 24 Zeichen */
#define LCW_FPZ_MAX 9     /* W903: Felder je Zone (board.fields_per_zone, heute 3), Obergrenze */
#define LCW_MAX_TAKES 9   /* W903: gemerkte Feldwechsel eines Turns (k ist 1..3; mehr wird verworfen) */
#define LCW_MAX_TAKES_IN 99 /* W903: Feldwechsel je Chronik-Eintrag hoechstens (wie arr(c.takes, 99) der Webseite) */
#define LCW_MAX_ORDERS 6  /* W903: Befehle einer Operation (je Seite Angriff + ggf. Konsolidierung) */

typedef struct {
    char id[LCW_ID_CAP];
    char name[LCW_NAME_CAP]; /* W903: Zonenname des Lagebretts (board.zones[].name), sonst Regionsname (map) */
    int hq;    /* Seite des HQ in dieser Region, 0 = kein HQ */
    int owner; /* Besitz jetzt (owners, nach dem letzten entschiedenen Turn) */
    int fields[4]; /* W903: Felder je Besitzer jetzt (Index = Seite, 0 = neutral), Summe = fpz */
} lcw_region_t;

/* W903: ein Feld, das den Besitzer wechselt (take, verbose bzw. kompakt) */
typedef struct {
    int zone;     /* Index in reg[] */
    int from, to; /* from: Seite oder LCW_NEU, to: Seite */
    int hq;       /* Feld des HQ von from */
    int owner_change; /* die Zone wechselt mit diesem Feld den Besitzer */
} lcw_take_t;

/* Ein Turn: entschieden (Chronik) bzw. laufend ("wenn der Turn jetzt endet") */
typedef struct {
    int week, round, turn;   /* 0 = keiner */
    int nplace;              /* verglichene Seiten (0..3) */
    int placement[3];        /* Platz 1..nplace (Seiten) */
    int won[4], possible[4]; /* je Seite (Index = Seite) */
    int event;               /* LCW_EV_* (laufend: LCW_EV_NONE) */
    int change_reg;          /* Index der wechselnden Region, -1 = keiner */
    int change_from, change_to, change_hq;
    int war_won;             /* laufend: Seite, die dann alles haelt, sonst 0 (W880: live.decides) */
    char op[LCW_OP_CAP];     /* W881: Operationsname der Round (Codewort, optional "operation"), leer = keiner */
    int k;                   /* W903: Felder, die Platz 1 zustehen (0 = keine) */
    int ntake;               /* W903: Feldwechsel (hoechstens LCW_MAX_TAKES gemerkt) */
    lcw_take_t take[LCW_MAX_TAKES];
    int frozen;              /* W903 Regel b: Brett eingefroren (live.frozen bzw. Ereignis FROZEN) */
    int ends_war;            /* W903: laufend - entschieden und dies ist Turn 8 (live.ends_war) */
} lcw_turn_t;

/* W903: Befehl einer Operation (KRIEG_UND_KAMPAGNE §8.2, operation.orders[]) */
enum { LCW_ORD_ATTACK = 1, LCW_ORD_CONSOL };
typedef struct {
    int side, kind;
    int zone;                /* Index in reg[], -1 = keine (Konsolidierung) */
    int from_turn, until_turn;
} lcw_order_t;

/* Ansichtsmodell des laufenden Kriegs (war/<n>/war.json) */
typedef struct {
    char campaign[LCW_ID_CAP];
    int number;      /* Krieg n ("War I" ...) */
    int ended;       /* status "ended" */
    int winner;      /* Seite bzw. 0 */
    int decided;     /* Regel b: Seite, die den laufenden bzw. beendeten Krieg entschieden hat (W880: war.decided.side;
                      * Regionenmodell ohne das Feld: 0), sonst 0 */
    int dec_week, dec_round, dec_turn; /* W903: Woche/Round/Turn der Entscheidung (war.decided) */
    int dec_turns_left;              /* W903: Turns der Round nach dem laufenden (war.decided.turns_left), -1 = fehlt */
    int weeks;       /* entschiedene Turns */
    int fields_model; /* W903: war.model "fields" (W880), sonst Regionenmodell */
    int fpz;         /* W903: Felder je Zone (Regionenmodell: 1, eine Region = ein Platz) */
    int nreg;
    lcw_region_t reg[LCW_MAX_REG];
    int count[4];    /* Regionen bzw. Zonen je Besitzer jetzt (Index = Seite, 0 = neutral) */
    int fcount[4];   /* W903: Felder je Besitzer jetzt (Summe = nreg * fpz) */
    int in_war[4];   /* Seite noch im Krieg (HQ nicht gefallen) */
    int out_week[4]; /* Woche des HQ-Falls, 0 = keine */
    int has_live;
    lcw_turn_t live; /* laufender Turn (has_live) */
    lcw_turn_t last; /* letzter entschiedener Turn (week 0 = noch keiner) */
    int battles, pilots; /* totals, -1 = nicht geliefert */
    char op[LCW_OP_CAP]; /* W903: laufende Operation (operation.name), leer = keine */
    int op_number, op_round; /* W903: Nummer der Operation (Landungen) und ihre Round, 0 = keine */
    int norder;          /* W903: Befehle der laufenden Operation */
    lcw_order_t order[LCW_MAX_ORDERS];
} lcw_war_t;

/* W903: Kriegsliste (war/index.json): laufender Krieg und der zuletzt beendete davor (Kriegsende im neuen Krieg) */
typedef struct {
    int current;
    int prev_war, prev_winner, prev_weeks; /* hoechster beendeter Krieg < current mit Sieger, sonst 0 */
} lcw_index_t;

/* Hauptdatei (Schema 1): aktive Piloten je Seite (#209-Weg der Webseite: in diesem oder dem vorigen Turn
 * gespielt) und der eigene Pilot (Treffer ueber den Anzeigenamen = Gamertag, Gross-/Kleinschreibung egal). */
typedef struct {
    int has_sides;
    int active[4];   /* Index = Seite (1..3), -1 = nicht geliefert */
    int influence[4]; /* W903: Einfluss des laufenden Turns in Prozent (sides[].influence), -1 = nicht geliefert */
    int round, turn; /* period */
    char op[LCW_OP_CAP]; /* W903: period.operation (Codewort), leer = keine */
    int me_found;
    char me_slug[LCW_NAME_CAP];
    int me_side;
    int me_sorties, me_wins, me_kills; /* laufende Round */
} lcw_main_t;

#define LCW_VT_MAX 4
typedef struct {
    int side;
    int sorties, wins, kills; /* laufende Round */
    int nvt;                  /* gefahrene VTs (Liste), meistgefahrene zuerst */
    int vt_total;             /* Zahl aller gefahrenen VT-Typen */
    struct {
        char vt[LCW_NAME_CAP];
        int driven, wins;
    } vt[LCW_VT_MAX];
} lcw_pilot_t;

/* Rein (Selbsttest): campaign = erwartete Kampagnen-Id (Pflicht). Rueckgabe LCW_OK / LCW_E_BAD / LCW_E_EMPTY /
 * LCW_E_BIG. Bei Fehlern ist die Ausgabe leer (keine halben Daten). */
int lcw_parse_index(const char *js, size_t n, const char *campaign, int *current);
int lcw_parse_index_ex(const char *js, size_t n, const char *campaign, lcw_index_t *out); /* W903 */
int lcw_parse_war(const char *js, size_t n, const char *campaign, lcw_war_t *out);
int lcw_parse_main(const char *js, size_t n, const char *campaign, const char *gamertag, lcw_main_t *out);
int lcw_parse_pilot(const char *js, size_t n, const char *campaign, const char *slug, lcw_pilot_t *out);

/* W903 R1: Anzeige-Texte (rein, fuer launcher_gui_camp.c und das Fuzz-Ziel). Texte mit Netzwerten werden nur hiermit
 * zusammengesetzt: nie strcat_s auf einem womoeglich vollen Puffer (CRT-Abbruch), Kuerzen nur an UTF-8-Grenzen.
 * lcw_join: sep (nur wenn dst nicht leer) + part anhaengen, so viel passt; 1 = ganz angehaengt, 0 = Puffer voll (der
 * Teil ist hoechstens angeschnitten an einer Zeichengrenze, Aufrufer beendet die Liste). lcw_utf8_trim: eine am Ende
 * angeschnittene Folge entfernen (nach _snprintf_s mit _TRUNCATE). lcw_takes_text: Feldwechsel eines Turns
 * "Airlift from RB, ..." (je Zone und Herkunft einmal, fmt_from "%s ... %s" Zone/Seite, fmt_neu "%s" Zone), Rueckgabe
 * die nehmende Seite (0 = keine). lcw_orders_text: Befehle der laufenden Operation ab dem laufenden Turn (fmt_cons
 * "%s" Seite, fmt_done/fmt_att "%s %s" Seite/Zone, fmt_from "%s %s %d" Seite/Zone/Turn), Rueckgabe Anzahl. */
int lcw_join(char *dst, size_t cap, const char *sep, const char *part);
void lcw_utf8_trim(char *s);
int lcw_takes_text(const lcw_war_t *w, const lcw_turn_t *t, const char *fmt_from, const char *fmt_neu, char *list,
                   size_t cap);
int lcw_orders_text(const lcw_war_t *w, const char *fmt_cons, const char *fmt_done, const char *fmt_from,
                    const char *fmt_att, const char *sep, char *out, size_t cap);

/* Pfade (0 = Id/Slug/Nummer ungueltig: [a-z0-9-], Id 1..32, Slug 1..40, Krieg 1..9999) */
int lcw_path_index(const char *campaign, char *out, size_t cap);
int lcw_path_war(const char *campaign, int war, char *out, size_t cap);
int lcw_path_main(const char *campaign, char *out, size_t cap);
int lcw_path_pilot(const char *campaign, const char *slug, char *out, size_t cap);

/* Transport: GET https://LCW_HOST<path>. Rueckgabe LCW_OK (200, *body malloc, *n Laenge, mit Null dahinter) bzw.
 * Fehlercode; *http = Status (0 ohne Antwort). max = Groessengrenze. Standard = WinHTTP. */
typedef int (*lcw_transport_fn)(const char *path, size_t max, int timeout_ms, char **body, size_t *n, int *http);
void lcw_set_transport(lcw_transport_fn fn); /* NULL = Standard (WinHTTP) */

/* W908 CAMP-E2E-2: Testweg der Kriegsanzeige gegen einen lokalen steelnet (oeffentliche Route, Klartext-HTTP auf
 * Loopback, ohne Proxy). Nur im Test-/Entwickler-Launcher (SB_LAUNCHER_SELFTEST bzw. SB_TEST_HOOKS; im ausgelieferten
 * Launcher fehlt der Code), nur ueber die Umgebung, nie gespeichert, kein UI-Schalter:
 *   SB_CAMPWAR_API=<host>:<port>   host genau 127.0.0.1, localhost oder [::1]; port 1..65535 (nur Ziffern)
 * Alles andere (fremder Host, Schema, Pfad, Anmeldung, leerer/ungueltiger Port) wird abgelehnt, dann gilt LCW_HOST.
 * Fuer --camp-war-dump und --ui-shot camp_war --state camp_net zusaetzlich SB_CAMPWAR_CAMPAIGN (Id, Standard die
 * Season-Kampagne) und SB_CAMPWAR_GAMERTAG (eigener Pilot, leer = keiner). */
#define LCW_TEST_ENV_API "SB_CAMPWAR_API"
int lcw_parse_test_api(const char *v, char *host, size_t cap, int *port); /* rein: 1 = Loopback angenommen;
                                                                            nur im Test-/Entwickler-Launcher */
int lcw_test_api(char *host, size_t cap, int *port); /* 1 = Testweg aktiv (Testbau + gueltige Umgebung) */
/* nur Test-/Entwickler-Launcher (launcher_campwar_test.c): Kampagne/Gamertag des Testwegs; --camp-war-dump (nur mit
 * Testweg, nie fester Host; Rueckgabe 0 ok, 1 Abruf/Format-Fehler, 2 kein Testweg) */
void lcw_test_params(char *camp, size_t ccap, char *gt, size_t gcap);
int lcw_dump_cli(void);

/* Abruf mit Zwischenspeicher (now_ms = GetTickCount64). Blockierend - nur im Hintergrund-Thread bzw. Selbsttest.
 * Erfolg: *body (malloc, Aufrufer gibt frei). */
int lcw_fetch(const char *path, unsigned long long now_ms, char **body, size_t *n);
void lcw_cache_clear(void);
extern volatile long g_lcw_requests; /* Zaehler echter Transport-Aufrufe (Selbsttest: bleibt mit Attrappe bei 0) */

/* Ein Durchlauf des Tabs: war/index.json, dann war/<current>/war.json, Hauptdatei, bei gefundenem eigenen Piloten
 * dessen Profil. gamertag darf leer sein (dann kein Pilot). Ergebnisse je Datei (LCW_*); st_war gilt fuer Index und
 * Krieg zusammen (Index 404 = noch keine Kriegskarte). */
typedef struct {
    int st_war, st_main, st_pilot; /* st_pilot = -1: nicht abgefragt (kein Gamertag / nicht in der Liste) */
    lcw_index_t idx;               /* W903: Kriegsliste (gilt mit st_war == LCW_OK) */
    lcw_war_t war;
    lcw_main_t main;
    lcw_pilot_t pilot;
} lcw_bundle_t;
void lcw_load_all(const char *campaign, const char *gamertag, unsigned long long now_ms, lcw_bundle_t *b);

/* Oberflaeche (launcher_gui_camp.c): angezeigten Stand setzen (Abruf-Ergebnis bzw. Attrappe fuer Bilder/Selbsttest;
 * hh < 0 = jetzige Uhrzeit als Stand). Netz-/HTTP-Fehler behalten den vorigen guten Stand (Hinweis "zuletzt"). */
void campw_set(const lcw_bundle_t *b, int hh, int mm);

void lcw_selftest(int *pass, int *fail); /* nur Test-/Entwickler-Launcher (launcher_campwar_test.c) */
/* Beispieldaten fuer Bilder/GUI-Selbsttest (launcher_campwar_test.c, erfunden, nach SCHEMA2.md): Krieg 0 = laufend
 * (Woche 3, RB steigt ein), 1 = laufend mit drohendem HQ-Fall (Woche 14, RB ausgeschieden), 2 = beendet;
 * Index zum Krieg; Hauptdatei / Pilot zum Beispiel-Gamertag "Kestrel". Kampagne "steelbound-s1". */
const char *lcw_fixture_war(int kind);
const char *lcw_fixture_index(int kind);
const char *lcw_fixture_main(void);
const char *lcw_fixture_pilot(void);
/* W903: echte Exportdateien des W880-Zeitraffers (launcher_campwar_w880.inc, Kampagne "timelapse"), z. B.
 * "war1_r1t4_mid", "war1_r2t5", "index_r2t8", "main_r1t4"; NULL = unbekannt */
const char *lcw_fixture_w880(const char *name, size_t *n);
/* W903 R1: Belastungsfall fuer den Textaufbau (war1_r1t4_mid mit 40-Byte-Zonennamen, 9 Feldwechseln, 6 Befehlen),
 * malloc (Aufrufer gibt frei), NULL = Fehler */
char *lcw_fixture_w880_long(void);
