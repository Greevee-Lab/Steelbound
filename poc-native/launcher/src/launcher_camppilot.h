#pragma once
/* launcher_camppilot.h - W839 KAMP-K40b: eigene Kampagnendaten des angemeldeten Piloten im Launcher
 * (steelnet > Campaign > My pilot und Transfer).
 *
 * Quelle ist allein die steelnet-Konto-API (angemeldet: Challenge + HMAC-Nachweis wie "status", vorhandener Konto-Weg
 * des Launchers lach_run, Vertrag net/steelnet/PROTOKOLL.md "W838"):
 *   POST /v1/campaign_pilot     -> Claims, Bezugsscheine, Hangar, Uebertrag, Kaufstand (state ok|no_player|suspended|
 *                                  rules_off|off|unavailable; ausser "ok" ohne Daten)
 *   POST /v1/campaign_carryover -> {"round": n, "vts": [[type, serial], ...]} einmalige Auswahl (status ok|Ablehnung)
 *
 * EINE Stelle fuer das Format: lcp_parse liest die Antwort von campaign_pilot (steelnet campdata.view, feste
 * Feldliste), lcp_carry_body baut den Rumpf der Auswahl. Zeichnen (launcher_gui_campme.c) liest nie JSON.
 * Strenge wie der steelnet-Filter: Kopf kaputt -> ganze Antwort ungueltig; ein kaputter Listeneintrag faellt weg;
 * Listen gedeckelt wie campdata.py (MAX_*). Rein, ohne Netz (Selbsttest launcher_camppilot_test.c). ASCII. */
#include <stddef.h>
#include <stdint.h>

/* Seiten (campdata.SIDES + "none"); 1..3 gleich LCW_HSD/LCW_PRF/LCW_RB */
enum { LCP_NONE = 0, LCP_HSD = 1, LCP_PRF = 2, LCP_RB = 3, LCP_JAR = 4, LCP_SIDES = 5 };
enum { LCP_T_GEN2S = 0, LCP_T_GEN3 = 1 };                       /* Claim-/Schein-Stufe (campdata.TIERS) */
enum { LCP_SRC_CONVOY = 0, LCP_SRC_TOD = 1 };                   /* Herkunft eines Scheins */
enum { LCP_CL_GEN1 = 0, LCP_CL_GEN2W, LCP_CL_GEN2S, LCP_CL_GEN3, LCP_CL_JARN, LCP_CL_JARC, LCP_CL_N };
enum { LCP_PS_OPEN = 0, LCP_PS_LIMIT, LCP_PS_LOCKED, LCP_PS_VOUCHER, LCP_PS_NOVOUCHER };
enum { LCP_DEC_NONE = 0, LCP_DEC_PILOT, LCP_DEC_AUTO };
enum { LCP_SUP_SP = 0, LCP_SUP_WINNER = 1 };                    /* supply[].reason: carryover_sp / winner_side */
enum { LCP_ST_OK = 0, LCP_ST_NO_PLAYER, LCP_ST_SUSPENDED, LCP_ST_RULES_OFF, LCP_ST_OFF, LCP_ST_UNAVAILABLE };

/* Grenzen wie net/steelnet/campdata.py */
#define LCP_MAX_CLAIMS 8
#define LCP_MAX_VOUCHERS 8
#define LCP_MAX_HANGARS 4
#define LCP_MAX_VTS 64
#define LCP_MAX_CAND 64
#define LCP_MAX_SUPPLY 4
#define LCP_MAX_PURCH 32
#define LCP_ITEMS 30     /* W924 (K22): Item 0..29 (Pilot+0x21C + Index), Anzahl 1..99, campdata.ITEMS */
#define LCP_ITEM_MAX 99
#define LCP_MAX_PICKS 4 /* 3 Gen 1 + 1 Gen 2 */
#define LCP_VT_TYPES 32 /* 0..31, Typ 4 nie spielbar */
#define LCP_MAX_SERIAL 2147483647u
#define LCP_MAX_ROUND 32767
#define LCP_MAX_TIME 8589934592LL /* 2^33 */
#define LCP_RESP_MAX (64 * 1024)  /* Antwortpuffer campaign_pilot (Kern-Antwort <= 64 KiB, gefiltert kleiner) */

typedef struct {
    int side, tier;
    int value100; /* Claim-Wert x 100 (2 Nachkommastellen) */
    int place, of; /* "Platz 2 von 7" */
} lcp_claim_t;

typedef struct {
    int side, tier, source;
    long long held_since, expires_at; /* Unix s */
} lcp_voucher_t;

typedef struct {
    int type;
    uint32_t serial;
    int space;
} lcp_vt_t;

typedef struct {
    int side, used, capacity, count;
    int nvt;
    lcp_vt_t vt[LCP_MAX_VTS];
} lcp_hangar_t;

typedef struct {
    int type;
    uint32_t serial;
    int side, gen, space, chosen;
} lcp_cand_t;

typedef struct {
    int have;        /* 0 = kein Uebertrag (carryover null) */
    int round;       /* Round, aus der uebertragen wird */
    int ranked, winner_side;
    long long deadline; /* Ende Turn 1 der neuen Round (Unix s) */
    int decided;     /* LCP_DEC_* */
    int max_gen1, max_gen2;
    int ncand;
    lcp_cand_t cand[LCP_MAX_CAND];
    int has_prize;
    int prize_type, prize_side;
    uint32_t prize_serial;
    int nsupply;
    struct {
        int reason, amount;
    } supply[LCP_MAX_SUPPLY];
} lcp_carry_t;

typedef struct {
    int side, cls, state, from_turn;
    int left; /* -1 = ohne Grenze */
} lcp_purchase_t;

typedef struct {
    int state; /* LCP_ST_* */
    int round, turn;
    long long turn_ends_at;
    int side;
    int nclaim;
    lcp_claim_t claim[LCP_MAX_CLAIMS];
    int nvoucher;
    lcp_voucher_t voucher[LCP_MAX_VOUCHERS];
    int nhangar;
    lcp_hangar_t hangar[LCP_MAX_HANGARS];
    lcp_carry_t carry;
    int npurch;
    lcp_purchase_t purch[LCP_MAX_PURCH];
    int nitem; /* W924: gehaltene Items (gespeicherter Pilotdatensatz), nach Item sortiert, jedes hoechstens einmal */
    struct {
        int item, count;
    } item[LCP_ITEMS];
} lcp_pilot_t;

/* Ergebnis eines Auftrags (camp-pilot bzw. camp-carry), Teil von lach_res_t. Keine Ids, keine Adressen. */
typedef struct {
    int ok;          /* 1 = Antwort ok:true und gueltig gelesen */
    int http;        /* HTTP-Status (0 = keine Antwort) */
    int retry_after; /* s aus rate_limited (0 = keine Angabe) */
    char error[48];  /* bei !ok: API-Code (rate_limited, not_found, server_busy, auth_failed, ...) bzw. net/pin/off/bad */
    char status[24]; /* camp-carry: "ok" oder Ablehnung des Kampagnenservers (decided, too_late, ...) */
    lcp_pilot_t p;   /* camp-pilot */
} lcp_res_t;

/* Antwort von campaign_pilot lesen. 0 = gueltig (out gefuellt), -1 = kaputt (out leer, state LCP_ST_UNAVAILABLE). */
int lcp_parse(const char *js, size_t n, lcp_pilot_t *out);

/* Rumpf-Zusatz fuer campaign_carryover (an den angemeldeten Rumpf angehaengt): ,"round":R,"vts":[[t,s],...].
 * Pruefung wie steelnet parse_choice: round 1..32767, hoechstens 4 Paare, Typ 0..31 ohne 4, Seriennummer 1..2^31-1,
 * kein VT doppelt. n == 0 ("nichts uebertragen", endgueltig) nur mit confirm_none = 1. 1 = gebaut, 0 = abgelehnt. */
int lcp_carry_body(int round, const int *type, const uint32_t *serial, int n, int confirm_none, char *out, size_t cap);
/* Auswahl als Text fuer den Auftrag (lach_run b): "t:s,t:s" bzw. "" (rein). parse: Anzahl bzw. -1. */
void lcp_picks_fmt(const int *type, const uint32_t *serial, int n, char *out, size_t cap);
int lcp_picks_parse(const char *s, int *type, uint32_t *serial, int cap);

/* Auswahl pruefen (Anzeige/Knopf; der Server entscheidet endgueltig). sel = Indizes in c->cand. */
enum { LCP_PICK_OK = 0, LCP_PICK_EMPTY, LCP_PICK_GEN1, LCP_PICK_GEN2, LCP_PICK_MANY, LCP_PICK_BAD };
int lcp_pick_check(const lcp_carry_t *c, const int *sel, int n, int *gen1, int *gen2);

/* Uebertrag jetzt waehlbar: vorhanden, noch nicht entschieden, Frist nicht vorbei. */
int lcp_carry_open(const lcp_carry_t *c, long long now);
/* Neuester offener Schein (held_since, 0 = keiner) - fuer das Hinweis-Symbol "neuer Schein". */
long long lcp_voucher_newest(const lcp_pilot_t *p);

const char *lcp_side_short(int side);  /* "HSD", "PRF", "RB", "JAR", "" */
const char *lcp_vt_name(int type);     /* LoC-VT-Name nach Typ 0..31 (Reihenfolge loc_botload.c k_vt), sonst "" */
const char *lcp_state_code(int state); /* "ok", "no_player", ... */
const char *lcp_item_name(int item);   /* W924: Item-Name des Spiels nach Index 0..29 (docs/loc/LOC_ITEMS.tsv), sonst "" */

void lcp_selftest(int *pass, int *fail); /* nur Test-/Entwickler-Launcher (launcher_camppilot_test.c) */
/* Beispielantworten fuer Bilder/GUI-Selbsttest (erfunden, Form wie steelnet campdata.view), relativ zu now:
 * 0 = laufender Turn mit Claims, Schein, Hangar, Kaufstand, ohne Uebertrag; 1 = dazu offener Uebertrag;
 * 2 = Uebertrag schon gewaehlt (pilot); 3 = Frist vorbei, Automatik. Puffer cap >= 8192. */
void lcp_fixture(int kind, long long now, char *out, size_t cap);
