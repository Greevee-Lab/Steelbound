/* loc_rule.h - W420 LOC-CLIPDUMP: Match-Regeln des Hosts ("Clip dumping unterbinden") - reiner Kern.
 *
 * Reines Modul ohne Sockets, Spielspeicher, Log oder Konfiguration (Selbsttest tests/loc_net_selftest.c, rule_tests).
 * Die Anbindung (Kanal, Spielzustand, Trennen, Anzeige) macht loc_boot.c (loc_rule_*).
 *
 * Ablauf:
 *  - Jeder Client ab W420 sendet alle 200 ms ein "SBRU" an alle Mitspieler (eigener Kanal, Spielport 1261, im eigenen
 *    Transport als SBT2-Datagramm, also authentisch und verschluesselt): Regelsatz-Version, eigene Host-Einstellung,
 *    in der Mission die angewandte Regel. Aeltere Clients senden nichts und verwerfen das Paket (Port nicht gebunden).
 *  - Regel des Matches = Einstellung des Hosts. Host: eigene Einstellung. Beitretender: Einstellung aus dem SBRU der
 *    Adresse, an die das eigene Spiel die Beitrittsanfrage (UDP 1202 Typ 3) geschickt hat. Kein SBRU von dort = aelterer
 *    Host = Original (0). Offline: eigene Einstellung. In der Mission bleibt die Regel fest.
 *  - Zulassen (Host): Weicht die Regel vom Original ab, muss jeder verbundene Mitspieler innerhalb der Frist ein gueltiges
 *    SBRU geschickt haben (sonst aelterer Client -> getrennt, bevor eine Mission mit abweichender Regel laufen kann).
 *  - Gegenprobe in der Mission: angewandte Regel Host <-> Mitspieler gleich, sonst trennen (kein stilles Weiterspielen).
 * Sicherheit: feste Laenge, alle Felder geprueft, bevor etwas uebernommen wird (fail closed: ungueltig = verworfen und
 * gezaehlt). Keine Eingaben, keine Namen im Paket. */
#pragma once
#include <stdint.h>

#define LRU_PKT_LEN 16
#define LRU_RULESET 1        /* Regelsatz dieser Fassung */
#define LRU_BIT_CLIPDUMP 1u  /* Regel 1: Magazinwechsel setzt die Feuerpause der Hauptwaffe nicht zurueck */
#define LRU_KNOWN 1u         /* alle Regel-Bits, die diese Fassung kennt */
#define LRU_MAXPEER 12
#define LRU_FRESH_MS 3000u   /* SBRU gilt so lange als aktuell */
#define LRU_ADMIT_MS 4000u   /* Frist fuer das erste SBRU eines verbundenen Mitspielers (Host) */
#define LRU_PORT_GP 1261u    /* Spielport-Abbild des Regelkanals (Basis + 261; frueherer R2-Kanal 1260, W887 entfernt) */

/* Rolle fuer die Entscheidung */
enum { LRU_ROLE_OFFLINE = 0, LRU_ROLE_HOST = 1, LRU_ROLE_JOIN = 2 };
/* Quelle der Regel (Log/Overlay) */
enum { LRU_SRC_LOCAL = 0, LRU_SRC_HOST_SELF = 1, LRU_SRC_HOST = 2, LRU_SRC_HOST_OLD = 3, LRU_SRC_HOST_NEWER = 4,
       LRU_SRC_N = 5 };

typedef struct {
    int ver, ruleset, pidx, in_mission;
    uint32_t nonce;
    unsigned pref, applied;
} lru_pkt;

typedef struct {
    int used;
    uint32_t ip;          /* Absender (Adresse wie im Spiel, Netzwerk-Byte-Reihenfolge) */
    uint32_t nonce;
    uint32_t first_ms, last_ms;
    int ruleset, pidx, in_mission;
    unsigned pref, applied;
} lru_peer;

typedef struct {
    uint32_t nonce;
    lru_peer p[LRU_MAXPEER];
    uint32_t rx_ok, rx_bad, rx_self, rx_full, tx;
} lru_t;

void lru_init(lru_t *r, uint32_t nonce);
/* Paket bauen; Rueckgabe Laenge (LRU_PKT_LEN) oder 0. applied nur in der Mission. */
int lru_build(uint8_t *b, int cap, uint32_t nonce, int pidx, unsigned pref, int in_mission, unsigned applied);
/* Strenge Pruefung: 1 = gueltig (out gefuellt), 0 = ungueltig. */
int lru_parse(const uint8_t *b, int len, lru_pkt *out);
/* Empfang: 1 = uebernommen, 0 = eigenes Paket, -1 = ungueltig/Tabelle voll (gezaehlt). */
int lru_rx(lru_t *r, uint32_t now, uint32_t ip, const uint8_t *b, int len);
/* Eintrag zur Adresse (NULL = nie ein gueltiges SBRU gesehen). */
const lru_peer *lru_find(const lru_t *r, uint32_t ip);
int lru_fresh(const lru_peer *P, uint32_t now);
/* Regel des Matches (reine Funktion): role, host_ip (nur LRU_ROLE_JOIN), eigene Einstellung. *src = Quelle.
 * LRU_SRC_HOST_NEWER: Host nutzt einen neueren Regelsatz mit unbekannten Regeln -> Rueckgabe 0, Aufrufer trennt. */
unsigned lru_decide(const lru_t *r, int role, uint32_t host_ip, unsigned local_pref, int *src);
/* Host: Mitspieler an Adresse ip, seit connected_ms verbunden, zulassen? 1 = ja (bzw. Frist laeuft), 0 = aelterer Client
 * bei abweichender Regel (trennen). */
int lru_admit(const lru_t *r, uint32_t ip, unsigned host_rule, uint32_t now, uint32_t connected_ms);
/* Gegenprobe in der Mission: 1 = Mitspieler meldet frisch "in der Mission" mit anderer angewandter Regel. */
int lru_mismatch(const lru_peer *P, unsigned applied, uint32_t now);
const char *lru_src_name(int src); /* "lokal", "host", ... (Log) */

/* Missionsklammer (W420, Bestaetigungslauf): Die Regel wird mit dem ersten Missionshinweis eingefroren und erst wieder
 * frei, wenn eine Lobby-Handlung nach dem Einfrieren erkennbar ist: eigenes Spiel bietet ein Match an (Marke des
 * Host-Lobby-Zustands aendert sich) oder schickt eine neue Beitrittsanfrage (Marke aendert sich). Luecken der
 * Missionshinweise (Rahmen, Nachbesprechung, Spieltick) aendern also nichts; eine neue Runde (Host erstellt
 * neu bzw. Beitritt) gibt die Regel frei, bevor die naechste Mission sie wieder einfriert.
 * W736 (GitHub #233): dritte Marke = Match verlassen. Das Spiel verlaesst die Match-Zustaende (Lobby-Zustand G+0x15
 * 0x4C Missionsstart, 0x4E Match, 0x4F/0x50 Ergebnis/Nachbesprechung) Richtung Menue/Lobby (SIGN OUT, Host weg,
 * Verbindungsabbruch, Abbruch).
 * Damit endet die Klammer auch, wenn danach (noch) keine Lobby-Handlung kommt - z. B. im MAIN MENU nach dem Match; vorher
 * blieb sie dort stehen und mit ihr die Bot-Liste ("Mission laeuft") bis zum naechsten Match-Angebot. */
typedef struct {
    int frozen;
    uint32_t host_mark, join_mark, left_mark; /* Marken beim Einfrieren */
} lru_phase;
/* Lobby-Teil: 1 = gerade freigegeben (Regel neu bestimmen). */
int lru_phase_lobby(lru_phase *p, uint32_t host_mark, uint32_t join_mark, uint32_t left_mark);
/* Missions-Teil: mission_ev = Hinweis "Mission laeuft". 1 = gerade eingefroren. */
int lru_phase_mission(lru_phase *p, int mission_ev, uint32_t host_mark, uint32_t join_mark, uint32_t left_mark);

/* W736: Marke "Match verlassen" aus dem Lobby-Zustand (je Abfrage). ls = G+0x15, -1 = nicht lesbar (aendert nichts).
 * n zaehlt die Uebergaenge Match-Zustand (0x4C..0x50) -> anderer Zustand. Rueckgabe: n. */
typedef struct {
    int in_match;
    uint32_t n;
} lru_leave;
#define LRU_LS_MATCH_FIRST 0x4C /* Missionsstart (Bot-Kern wendet die Liste an, LOC_BOT §1.1), dann 0x4E Match */
#define LRU_LS_MATCH_LAST 0x50  /* Ergebnis/Nachbesprechung (0x4F/0x50), Mission noch nicht verlassen */
int lru_ls_in_match(int ls);
uint32_t lru_leave_step(lru_leave *t, int ls);
/* Missionshinweis frisch? ts = Zeit des Hinweises (ms, 0 = nie), juenger als 3 s und - falls since != 0 (Zeit des
 * letzten Verlassens des Matches) - danach entstanden. Hinweise aus dem alten Match beginnen keine neue Mission. */
int lru_mission_hint(uint32_t ts, uint32_t now, uint32_t since);

/* W736: Missionsklammer je Abfrage des Regelkanal-Threads (rein, Selbsttest loc_net_selftest "W736"). "Match aktiv" =
 * c->ph.frozen: beginnt mit dem ersten frischen Missionshinweis (nie, solange das eigene Spiel ein Match anbietet), endet
 * mit einer Lobby-Handlung (Match-Angebot, Beitrittsanfrage) oder dem Verlassen des Matches. Zwischen den Teilen bestimmt
 * der Thread Rolle, Regel und Bot-Liste (nur ausserhalb der Mission). */
typedef struct {
    lru_phase ph;
    lru_leave lv;
    uint32_t left_at; /* Zeit des letzten Verlassens (0 = nie) */
} lru_clamp;
enum { LRU_FREE_OFFER = 1, LRU_FREE_JOIN, LRU_FREE_LEFT }; /* Grund der Freigabe */
/* Teil 1: ls = Lobby-Zustand (-1 = nicht lesbar). Rueckgabe 0 bzw. LRU_FREE_* = gerade freigegeben. */
int lru_clamp_lobby(lru_clamp *c, int ls, uint32_t now, uint32_t host_mark, uint32_t join_mark);
/* Teil 2: hint[0..nh-1] = Zeiten der Missionshinweise (0 = keiner), offer = eigenes Spiel bietet gerade ein Match an.
 * 1 = gerade eingefroren (Mission beginnt). Der Lobby-Zustand allein beginnt bewusst keine Mission: in 0x49-0x4C prueft
 * das Spiel noch die Mindestzahl (FUN_00052BA0), und dort zaehlen Bots nur ausserhalb der Mission (loc_bot_seats). */
int lru_clamp_mission(lru_clamp *c, const uint32_t *hint, int nh, uint32_t now, int offer, uint32_t host_mark,
                      uint32_t join_mark);
const char *lru_free_name(int why); /* Log */

/* W911 CAMP-LOBBYKEY: Lobby-Schluessel der Mission (Kampagne). Der Kampagnenserver kann zwei Lobbys auf derselben Karte im
 * selben Zeitfenster sonst nicht unterscheiden (das Original-Protokoll meldet keine Lobby). Ablauf:
 *  - Host: zieht beim Missionsstart 16 Byte Zufall (BCryptGenRandom) und sendet sie in der Mission alle 200 ms als "SBMK" im
 *    Regelkanal (Kampagne = eigener Transport: SBT2-Datagramm, authentisch und verschluesselt - nur Lobby-Mitglieder sehen
 *    ihn; im LAN-System-Link ohne Kampagne ist er wertlos, gemeldet wird nur mit Kampagnenkanal).
 *  - Beitretender: uebernimmt in der Mission genau einmal den Schluessel aus dem frischen SBMK der Host-Adresse, nie den
 *    Schluessel seiner vorigen Mission (verspaetetes Paket). Andere Absender zaehlen nicht.
 *  - Jeder meldet den Schluessel ueber seinen eigenen Erweiterungskanal (lobby_key, loc_campbots.c).
 * Paket "SBMK" (Laenge exakt 24): 0 "SBMK"  4 ver = 1  5 u8 0  6 u16 0  8 Schluessel[16] (nie ganz 0).
 * Sicherheit: feste Laenge, Reserve 0, Schluessel != 0, sonst verworfen und gezaehlt. Keine Namen, keine Eingaben. */
#define LMK_PKT_LEN 24
#define LMK_KEY_LEN 16
#define LMK_FRESH_MS LRU_FRESH_MS

typedef struct {
    int used;
    uint32_t ip, last_ms;
    uint8_t key[LMK_KEY_LEN];
} lmk_peer;
typedef struct {
    lmk_peer p[LRU_MAXPEER];
    uint32_t rx_ok, rx_bad, rx_full;
} lmk_t;
/* Mission: key = Schluessel dieser Mission (have), prev = der vorigen Mission (nie erneut uebernehmen) */
typedef struct {
    int have, prev_ok;
    uint8_t key[LMK_KEY_LEN], prev[LMK_KEY_LEN];
} lmk_mission;

int lmk_key_ok(const uint8_t key[LMK_KEY_LEN]); /* 1 = nicht ganz 0 */
/* Paket bauen: LMK_PKT_LEN bzw. 0 (Schluessel 0). */
int lmk_build(uint8_t *b, int cap, const uint8_t key[LMK_KEY_LEN]);
/* Strenge Pruefung: 1 = gueltig (key gefuellt). */
int lmk_parse(const uint8_t *b, int len, uint8_t key[LMK_KEY_LEN]);
/* Empfang: 1 = uebernommen, -1 = ungueltig/Tabelle voll (gezaehlt). Ein Eintrag je Adresse (neuester Schluessel). */
int lmk_rx(lmk_t *t, uint32_t now, uint32_t ip, const uint8_t *b, int len);
/* Host beim Missionsstart: rnd = 16 Byte Zufall. Ganz 0 bzw. gleich dem vorigen (praktisch nie) -> 1 Bit gekippt. */
void lmk_mission_host(lmk_mission *m, const uint8_t rnd[LMK_KEY_LEN]);
/* Beitretender in der Mission: einmal den frischen Schluessel der Host-Adresse uebernehmen (nicht den vorigen).
 * 1 = gerade uebernommen (m->key), 0 = schon da bzw. (noch) keiner. */
int lmk_mission_join(lmk_mission *m, const lmk_t *t, uint32_t now, uint32_t host_ip);
/* Missionsende: Schluessel wird "vorig", have = 0. W920: ohne uebernommenen Schluessel (Beitretender) wird der zuletzt
 * gesehene Schluessel der Host-Adresse aus t "vorig" (verspaetetes SBMK nie in der naechsten Mission). */
void lmk_mission_end(lmk_mission *m, const lmk_t *t, uint32_t host_ip);
