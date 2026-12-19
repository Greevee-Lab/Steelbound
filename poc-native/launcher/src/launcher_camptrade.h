#pragma once
/* launcher_camptrade.h - W850 KAMP-HANDEL: Handel der eigenen Seite (steelnet > Campaign > Trade). Rein, ohne Netz.
 *
 * Einzige Stelle, die die Antwort von campaign_trade und die Ruempfe von campaign_trade_offer / _withdraw / _accept
 * kennt (steelnet net/steelnet/tradedata.py view/parse_*, PROTOKOLL.md "W850"). Regeln des Kampagnenservers (Konzept
 * 3.3): nur VT gegen VT, Werte hoechstens 30 % auseinander, Hangar 600, nur die eigene Seite, nur im laufenden Turn,
 * hoechstens 5 offene Angebote, eines je VT, 7 Tage. Der Launcher prueft vorab nur, was er sicher weiss (Form, Werte
 * der Typen, eigene freie VTs); entscheiden tut der Server. Ein Angebot heisst nach seinem zufaelligen Kennzeichen
 * (32 Hex-Zeichen), sein Pilot nach dem Anzeigenamen bzw. "Pilot" - keine Konto- oder Spieler-Ids. ASCII. */
#include <stddef.h>
#include <stdint.h>
#include "launcher_camppilot.h" /* LCP_* Seiten/Zustaende, VT-Namen */

enum { LTR_OS_OPEN = 0, LTR_OS_ACCEPTED, LTR_OS_CANCELLED, LTR_OS_EXPIRED, LTR_OS_FAILED };
enum { LTR_FR_NONE = 0, LTR_FR_NOT_OWNED, LTR_FR_VALUES, LTR_FR_HANGAR };

#define LTR_MAX_OFFERS 120 /* 100 fremde + 20 eigene (Kampagnenserver) */
#define LTR_MAX_VTS 64
#define LTR_HANDLE_LEN 32
#define LTR_NAME_MAX 16 /* Gamertag 1..15 + NUL */
#define LTR_MAX_OPEN 20 /* Obergrenze der Anzeige (Server: 5) */
#define LTR_RESP_MAX (64 * 1024)

typedef struct {
    char handle[LTR_HANDLE_LEN + 1];
    int side;
    int give_type, give_space, want_type, want_space;
    char from[LTR_NAME_MAX]; /* "" = eigenes Angebot */
    int own;
    long long created_at, expires_at;
    int state;  /* LTR_OS_* */
    int reason; /* LTR_FR_* */
} ltr_offer_t;

typedef struct {
    int type;
    uint32_t serial;
    int space, sortied, offered;
} ltr_vt_t;

typedef struct {
    int state; /* LCP_ST_* */
    int round, turn;
    long long turn_ends_at;
    int open; /* Handel jetzt moeglich (laufender Turn) */
    int side; /* LCP_NONE.. */
    int used, capacity, max_open;
    int nvt;
    ltr_vt_t vt[LTR_MAX_VTS];
    int noffer;
    ltr_offer_t offer[LTR_MAX_OFFERS];
    int value[LCP_VT_TYPES]; /* Hangarwert je Typ, 0 = unbekannt */
} ltr_board_t;

typedef struct {
    int ok;          /* 1 = Antwort ok:true und gueltig gelesen */
    int http;        /* HTTP-Status (0 = keine Antwort) */
    int retry_after; /* s aus rate_limited */
    char error[48];  /* bei !ok: API-Code bzw. net/pin/off/bad/no_account */
    char status[24]; /* Schreiben: "ok" oder Ablehnung (no_offer, values_apart, ...) */
    char handle[LTR_HANDLE_LEN + 1]; /* Angebot erstellt: Kennzeichen */
    ltr_board_t b;   /* camp-trade */
} ltr_res_t;

/* Antwort von campaign_trade lesen (mit "ok":true). 0 = gueltig (state off/unavailable/... ohne Daten sind gueltig),
 * -1 = kaputt (out ist dann leer, state unavailable). Kaputte Listeneintraege fallen weg (wie tradedata.view). */
int ltr_parse(const char *js, size_t n, ltr_board_t *out);

/* Ruempfe (Fragment ab ",", an den angemeldeten Rumpf gehaengt). 0 = ungueltig, nichts senden. */
int ltr_offer_body(int give_type, uint32_t give_serial, int want_type, char *out, size_t cap);
int ltr_withdraw_body(const char *handle, char *out, size_t cap);
int ltr_accept_body(const char *handle, uint32_t serial, char *out, size_t cap);

int ltr_handle_ok(const char *h);  /* genau 32 Zeichen 0-9 a-f */
int ltr_status_known(const char *s); /* Statuswort der Schreibaktionen (tradedata.TRADE_STATUS + "failed") */
int ltr_values_close(int a, int b); /* 30-%-Regel wie der Server (beide > 0) */

/* Wunsch-Typen fuer ein Angebot mit dem VT give_type: bekannte Werte, hoechstens 30 % auseinander, nicht derselbe
 * Typ, spielbar. Rueckgabe Anzahl (aufsteigend nach Typ). */
int ltr_wants(const ltr_board_t *b, int give_type, int *out, int cap);
/* Eigenes freies VT (nicht im Einsatz, nicht angeboten) des Typs: 1 + Seriennummer, 0 = keins */
int ltr_give_for(const ltr_board_t *b, int want_type, uint32_t *serial);
int ltr_own_open(const ltr_board_t *b); /* eigene offene Angebote */
/* Kann ein fremdes Angebot jetzt angenommen werden? (offen, Handel offen, eigenes passendes VT, Hangar passt) */
int ltr_can_accept(const ltr_board_t *b, const ltr_offer_t *o);

void ltr_selftest(int *pass, int *fail); /* nur Test-/Entwickler-Launcher (launcher_camptrade_test.c) */
void ltr_fixture(int kind, long long now, char *out, size_t cap);
