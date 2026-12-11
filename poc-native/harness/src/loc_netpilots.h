/* loc_netpilots.h - W788 NET-PANEL-PILOTS (GitHub #222): Netz-Uebersicht je Pilot fuer das F3-Panel und das
 * Lobby-Infopanel - Weg direkt/Relay mit Grund, Ping/Schwankung/Verlust, Einstufung gut/instabil/schlecht, Aussetzer im
 * Match, welche Verbindung die Eingabeverzoegerung bestimmt bzw. das Match gerade bremst; dazu die Paare der anderen
 * Piloten untereinander (Vollvermaschung), soweit sie es ueber den eigenen Transport mitteilen (T_LINKS).
 *
 * Reines Modul ohne Spielspeicher, Log, Konfiguration, Sprache oder Zeichnung (Selbsttest tests/loc_net_selftest.c, Fall
 * W788). Nur Anzeige: nichts hier wirkt auf Spielzustand, Lockstep oder Rollback.
 *
 * Einstufung (lnp_grade): Leitung wie W707 (locnet_line_grade: schlecht ab 5 % Verlust, 60 ms Schwankung oder einem
 * Aussetzer in den letzten 15 s; instabil ab 1 % bzw. 25 ms), dazu der Ping wie W726: ab 300 ms mindestens instabil
 * (darunter weltweit gut spielbar), ab 500 ms schlecht (Auto-Schwelle W570, Spiel reagiert deutlich traeger).
 * "Bestimmt die Eingabeverzoegerung" (LNP_M_DRIVE): die Verbindung mit der hoechsten Kostenzahl RTT + 2 x Schwankung
 * (dieselbe Formel, mit der der Lockstep-Regler den Vorlauf waehlt, loc_lsarb_game.c la_rtt) unter allen bekannten
 * Verbindungen der Lobby (eigene und gemeldete Paare), aber nur, wenn sie den Vorlauf ueber das Minimum hebt
 * (> LNP_DRIVE_MIN_MS: lsarb lmin 2, need_add_ms 50) - darunter bestimmt niemand etwas. "Bremst" (LNP_M_SLOW): im Match
 * genau dann, wenn die W726-Regel (loc_netwarn_rule, "slowing the match") diese Verbindung meldet - dieselbe Zuordnung
 * wie das Banner (stille Leitung vor knappstem Ring), keine zweite Logik: das Banner (W787) ist das Ereignis, das Panel
 * die Uebersicht. Meldet die Regel die eigene Seite, steht eine eigene Zeile darunter (self_slow).
 *
 * Paar-Info (T_LINKS, SECURITY.md §75): Rumpf Version (1), eigene NAT-Klasse (0..3), Zahl n (0..LNP_MAXQ), dann n
 * Eintraege zu je LNP_WIRE_ENT Byte (Little Endian wie SBT2): Kennung des anderen Piloten (virtuelle 127/8-Spielkennung aus
 * HELLO, keine Netzadresse), Weg (0..2), Grund (0..LNP_W_N-1), Aussetzer im Match (0..255), Sekunden seit dem letzten
 * Aussetzer (0..254, 255 = keiner bzw. lange her), RTT ms (u16, 0xFFFF unbekannt), Schwankung ms (u16), Verlust Promille
 * (u16, <= 1000). Keine Namen, keine Adressen, keine Ports. Jede Abweichung verwirft die ganze Nachricht. */
#pragma once
#include <stdint.h>

#define LNP_MAXP 11            /* Mitspieler (TUN_MAX_LINKS - 1) */
#define LNP_MAXQ 11            /* Eintraege je Paar-Info */
#define LNP_MAXREP (LNP_MAXP * LNP_MAXQ)
#define LNP_PAIRS_SHOW 6       /* Paare der anderen: hoechstens so viele Zeilen (Rest zusammengefasst) */

#define LNP_PING_UNST 300      /* ms: ab hier mindestens instabil (W726) */
#define LNP_PING_POOR 500      /* ms: ab hier schlecht (W570 Auto-Schwelle) */
#define LNP_DRIVE_MIN_MS 150   /* RTT + 2 x Schwankung: darueber hebt die Verbindung den Lockstep-Vorlauf ueber das Minimum */

/* Grund des Wegs (Transport, loc_tun.c tl_route_why) */
enum {
    LNP_W_NONE = 0,         /* noch kein Weg */
    LNP_W_DIRECT = 1,       /* direkt (Durchstich gelang) */
    LNP_W_DIRECT_LATE = 2,  /* direkt, aber erst nach einem Relay-Start (spaeter Durchstich) */
    LNP_W_LAN = 3,          /* System Link / LAN */
    LNP_W_RELAY_FASTER = 4, /* direkter Weg offen, die Wegwahl fand ein Relay schneller */
    LNP_W_RELAY_OFF = 5,    /* eigene Einstellung "direkt aus" */
    LNP_W_RELAY_NOCAND = 6, /* Partner meldete keine direkte Adresse */
    LNP_W_RELAY_ONEWAY = 7, /* Durchstich nur in eine Richtung (Proben des Partners kamen an, unsere nie bestaetigt) */
    LNP_W_RELAY_SILENT = 8, /* Durchstich ohne jede Antwort (strikte NAT/Firewall) */
    LNP_W_RELAY_TRYING = 9, /* Relay, der direkte Versuch laeuft noch */
    LNP_W_N
};
enum { LNP_G_NONE = -1, LNP_G_GOOD = 0, LNP_G_UNST = 1, LNP_G_POOR = 2 };
enum { LNP_M_NONE = 0, LNP_M_DRIVE = 1, LNP_M_SLOW = 2 };
enum { LNP_NAT_UNK = 0, LNP_NAT_OPEN = 1, LNP_NAT_CONE = 2, LNP_NAT_SYM = 3 }; /* = LOCNAT_* (loc_tun.h) */

/* Messwerte einer Verbindung */
typedef struct lnp_link {
    int path;          /* 0 keiner, 1 direkt, 2 Relay */
    int why;           /* LNP_W_* */
    int rtt, jit;      /* ms, -1 unbekannt */
    int loss_pm;       /* Promille (schlechtere Richtung) */
    int outs;          /* Aussetzer >= 1 s in diesem Match */
    int since_out_ms;  /* seit dem letzten Aussetzer, -1 = keiner */
} lnp_link;

int lnp_grade(const lnp_link *l); /* LNP_G_*; LNP_G_NONE ohne Weg bzw. ohne RTT */
/* Einstufung mit Schwellen-Hysterese (wie W726): wer schon instabil/schlecht ist, bleibt es, bis die Werte unter die
 * Aus-Schwellen fallen - Ping 270/450 ms, Verlust 0,5/2 %, Schwankung 15/40 ms (Ein: 300/500 ms, 1/5 %, 25/60 ms bzw.
 * Aussetzer < 15 s). Sonst zeigte eine Verbindung, deren Werte um eine Schwelle pendeln, je Abtastung eine andere Farbe.
 * lnp_grade = lnp_grade_from(l, LNP_G_GOOD). */
#define LNP_PING_UNST_OFF 270
#define LNP_PING_POOR_OFF 450
#define LNP_LOSS_UNST_OFF 5   /* Promille */
#define LNP_LOSS_POOR_OFF 20
#define LNP_JIT_UNST_OFF 15
#define LNP_JIT_POOR_OFF 40
int lnp_grade_from(const lnp_link *l, int prev);
int lnp_cost(const lnp_link *l);  /* RTT + 2 x Schwankung (ms), -1 unbekannt */
int lnp_id_ok(uint32_t id);       /* Spielkennung: 127/8 ausser 127.0.0.1, .0 und .255 (Netzbyte-Reihenfolge wie vip) */

/* ---- Paar-Info (Draht) ---- */
#define LNP_WIRE_VER 1
#define LNP_WIRE_HDR 3
#define LNP_WIRE_ENT 14
#define LNP_WIRE_MAX (LNP_WIRE_HDR + LNP_MAXQ * LNP_WIRE_ENT)
#define LNP_PARSE_BAD (-1)   /* verworfen (Laenge, Bereich, Kennung, doppelt) */
#define LNP_PARSE_NEWER (-2) /* neuere Version: still ignorieren */
typedef struct lnp_wire_ent {
    uint32_t id;
    lnp_link l;
} lnp_wire_ent;
/* Rumpf bauen (ohne inneren Typ). Rueckgabe Laenge (LNP_WIRE_HDR + n * LNP_WIRE_ENT), 0 = zu klein/ungueltig. */
int lnp_wire_pack(uint8_t *o, int cap, int nat, const lnp_wire_ent *e, int n);
/* Rumpf pruefen und zerlegen. Rueckgabe n (>= 0), LNP_PARSE_BAD oder LNP_PARSE_NEWER. */
int lnp_wire_parse(const uint8_t *b, int len, int *nat, lnp_wire_ent *e, int cap);

/* ---- Uebersicht ---- */
typedef struct lnp_peer {
    uint32_t id;        /* Spielkennung (vip) */
    int up;
    lnp_link l;         /* eigene Verbindung zu diesem Piloten */
    int nat;            /* seine NAT-Klasse aus seiner Paar-Info (LNP_NAT_UNK = unbekannt) */
    int slow;           /* 1 = die W726-Regel meldet gerade: diese Verbindung bremst das Match */
} lnp_peer;
typedef struct lnp_rep {  /* gemeldete Verbindung from -> to (from = Melder) */
    uint32_t from, to;
    lnp_link l;
} lnp_rep;
typedef struct lnp_in {
    int self_nat, in_match;
    int self_slow;      /* 1 = die W726-Regel meldet die eigene Verbindung ("Your connection is slowing the match") */
    int npeer;
    lnp_peer p[LNP_MAXP];
    int nrep;
    lnp_rep r[LNP_MAXREP];
} lnp_in;
typedef struct lnp_row {
    int peer;           /* Index in lnp_in.p */
    int grade, mark;
} lnp_row;
typedef struct lnp_pair {
    int a, b;           /* Indizes in lnp_in.p (a < b) */
    lnp_link l;         /* zusammengefasst aus beiden Meldungen (schlechterer Wert, Relay vor direkt) */
    int grade, mark;
    int relay_by;       /* Index des Piloten, dessen Meldung den Relay-Grund liefert (-1) */
} lnp_pair;
typedef struct lnp_out {
    int nrow;
    lnp_row row[LNP_MAXP];
    int npair;                     /* gezeigte Paare */
    lnp_pair pair[LNP_PAIRS_SHOW];
    int pairs_ok;                  /* weitere Paare, alle direkt und gut (eine Sammelzeile) */
    int pairs_more;                /* weitere auffaellige Paare (passen nicht mehr) */
    int drive_kind;                /* 0 keine, 1 eigene Verbindung (row), 2 Paar der anderen (pair) */
    int worst;                     /* Index der auffaelligsten eigenen Verbindung (Relay oder nicht gut), -1 */
    int self_slow;                 /* im Match: die eigene Verbindung bremst (eine eigene Zeile, keine Pilotenmarke) */
} lnp_out;
void lnp_build(const lnp_in *in, lnp_out *o);

/* ---- Beruhigung der Anzeige (Labor W788: Ping um 300 ms bzw. zwei fast gleich langsame Verbindungen liessen Farbe und
 * Dreieck je Abtastung springen) ----
 * Einstufung: Schwellen-Hysterese (lnp_grade_from mit der gezeigten Einstufung), schlechter sofort, besser erst, wenn es
 * LNP_GRADE_SETTLE_MS am Stueck besser war (dann der schlechteste Wert dieser Zeit). Dreieck: der bisherige Traeger
 * behaelt es, solange keine andere Verbindung mindestens LNP_DRIVE_MARGIN_MS bzw. 10 % langsamer ist und er selbst ueber
 * LNP_DRIVE_MIN_MS - LNP_DRIVE_HYST_MS liegt. Schluessel = Kennungen (eigene Verbindung: id/0, Paar: kleinere/groessere),
 * nicht Zeilennummern. */
#define LNP_GRADE_SETTLE_MS 3000
#define LNP_DRIVE_MARGIN_MS 10
#define LNP_DRIVE_HYST_MS 20
#define LNP_HOLD_N 72
typedef struct lnp_hold_ent {
    uint32_t a, b;
    int grade, cand;
    unsigned cand_since, seen;
    int used;
} lnp_hold_ent;
typedef struct lnp_hold {
    lnp_hold_ent e[LNP_HOLD_N];
    uint32_t drv_a, drv_b;
    int drv_on;
} lnp_hold;
void lnp_hold_reset(lnp_hold *h);
/* wie lnp_build, mit Beruhigung (h = NULL: ohne, wie lnp_build); now_ms = Zeit der Abtastung */
void lnp_build_ex(const lnp_in *in, lnp_hold *h, unsigned now_ms, lnp_out *o);
