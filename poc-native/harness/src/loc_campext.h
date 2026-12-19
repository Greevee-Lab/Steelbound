/* loc_campext.h - W824 KAMP-K04/K31/K32/K33: Erweiterungskanal zum Kampagnenserver - reiner Kern.
 *
 * Reines Modul ohne Sockets, Spielspeicher, Log oder Konfiguration (Selbsttest tests/loc_net_selftest.c, w824_*).
 * Die Verbindung (TLS mit Pin, Vorspann mit Ticket) macht loc_camp_bridge.c (loccamp_ext_*), die Anwendung in der
 * Lobby loc_rulenet.c (K31/K32), die Anzeige loc_menuwidget.c (K33).
 *
 * Protokoll (Server: sbcampaign src/gateway_steelbound/ext.rs, FORK.md "Extension channel (W824, K04)"):
 *  - eigene Verbindung: TLS (Pin) -> Vorspann "SBGW", 1, Flags 0x01 (Erweiterungskanal), u16 Ticketlaenge, Ticket ->
 *    Antwort 6 B; Status 3 = Server ohne Kanal (alter Server, Kanal aus) -> Rueckfall.
 *  - danach nur Rahmen (beide Richtungen, Big-Endian): "SBXF", Version 1 oder 2, u8 Typ, u32 Anfrage-Id, u16 Laenge
 *    (<= 256), Nutzlast. W863: Version 2 (Server W852) unterscheidet sich nur in bot_plan_resp (je Seite zuerst u8
 *    Fraktion 1..3); der Server antwortet in der Version der Anfrage. Der Client fragt den Plan in Version 2 an, alle
 *    anderen Rahmen weiter in Version 1. Gelesen als Original-Rahmen waere "SBXF" eine Laenge 0x4253 > 0x1400 (loccamp_frame lehnt ab) - beide
 *    Protokolle sind nicht verwechselbar.
 * Sicherheit: feste Formate, jede Zahl begrenzt, Nutzlast ganz gelesen (Restbytes = Fehler), Laenge aus dem Kopf
 * geprueft, bevor etwas gelesen wird; unbekannte Typen abgelehnt. Keine Namen, nur Konto-Ids, VT-Typen und Zahlen. */
#pragma once
#include <stdint.h>
#include <wchar.h>
#include "loc_botroster.h"

#define LCE_HEAD 12
#define LCE_MAX_PAYLOAD 256
#define LCE_FRAME_MAX (LCE_HEAD + LCE_MAX_PAYLOAD)
#define LCE_PRE_FLAG_EXT 0x01u
#define LCE_SIDE_CAP 5    /* Menschen + Bots je Seite */
#define LCE_MAX_BOTS 9
#define LCE_MAX_POWER 300 /* Godlike */
#define LCE_VT_TYPES 32   /* VT-Typen 0..31; Typ 4 ("Dammy") ist nie spielbar und wird abgelehnt */
#define LCE_MAX_KILLS 200
#define LCE_MAX_LOSSES 200
#define LCE_MAX_BASES 16
#define LCE_FALLBACK_POWER 100 /* Veteran */
#define LCE_PLAN_WAIT_MS 3000u /* K31: so lange auf den Plan warten, dann Rueckfall */
#define LCE_VER1 1             /* Rahmen-Version 1 (W824) */
#define LCE_VER2 2             /* W863: Rahmen-Version 2 (Server W852): bot_plan_resp mit Fraktion je Seite */
#define LCE_VER_MAX LCE_VER2   /* hoechste Version, die der Client liest */

enum { LCE_T_PLAN_REQ = 0x01, LCE_T_RESULT = 0x02, LCE_T_COUNTS_REQ = 0x03, LCE_T_KEY = 0x04, LCE_T_ITEM = 0x05,
       LCE_T_PLAN_RESP = 0x81, LCE_T_RESULT_ACK = 0x82, LCE_T_COUNTS_RESP = 0x83, LCE_T_KEY_ACK = 0x84,
       LCE_T_ITEM_RESP = 0x85, LCE_T_ERROR = 0xFF };
#define LCE_KEY_LEN 16 /* W911: Lobby-Schluessel (lobby_key, Server W911) */
/* W923: 6 = Antwort auf bot_plan_req, wenn die Kampagne nicht mit Bots auffuellt (Admin-Seite des Kampagnenservers):
 * das Gefecht laeuft ohne Bots (kein Rueckfall Veteran/Gen 1). */
enum { LCE_E_MALFORMED = 1, LCE_E_UNKNOWN = 2, LCE_E_RATE = 3, LCE_E_UNAVAIL = 4, LCE_E_REFUSED = 5, LCE_E_NOBOTS = 6 };
/* Seiten der Kampagne (Lagerbyte wie im Original-Protokoll) */
enum { LCE_F_NONE = 0, LCE_F_HSD = 1, LCE_F_PRF = 2, LCE_F_RB = 3 };
enum { LCE_WIN_DRAW = 0, LCE_WIN_SIDE0 = 1, LCE_WIN_SIDE1 = 2 };

typedef struct { uint32_t account; uint16_t vt; } lce_human; /* account 0 = Mensch ohne bekannte Identitaet */
typedef struct { uint8_t faction, bot_slots, nh; lce_human h[LCE_SIDE_CAP]; } lce_side_req;
/* bot_plan_req: Lobby beim Missionsstart; Seite 0 = Seite des Hosts (der Host steht dort mit seinem Konto). */
typedef struct { uint16_t turn; uint8_t map; lce_side_req s[2]; } lce_plan_req;
/* faction (W863): Fraktion der Seite aus einer Antwort in Version 2 (LCE_F_HSD..LCE_F_RB, gleich der angefragten);
 * LCE_F_NONE = Antwort in Version 1 (Bots behalten den Pilotblock des Hosts, Verhalten vor W863); der Rueckfall traegt
 * seit W958 die Fraktion der Anfrage. */
typedef struct { uint8_t faction; uint16_t power; uint8_t n; uint16_t vt[LCE_SIDE_CAP]; } lce_side_plan;
/* bot_plan_resp; plan_id 0 = Rueckfall (kein Plan vom Server) */
typedef struct { uint64_t plan_id; uint16_t table_version; lce_side_plan s[2]; } lce_plan;
typedef struct { uint8_t side; uint16_t vt, kills, losses; uint8_t bases; } lce_bot_out;
typedef struct {
    uint64_t plan_id;
    int fallback;
    uint8_t winner, map, faction[2], n;
    uint16_t turn;
    lce_bot_out b[LCE_MAX_BOTS];
} lce_result;
typedef struct { uint16_t recent, today, turn; } lce_activity;
typedef struct { uint16_t season, round, turn; lce_activity side[3]; } lce_counts; /* side[0..2] = HSD, PRF, RB */

/* Vorspann des Erweiterungskanals (wie loccamp_preamble, Flags 0x01). Rueckgabe Laenge bzw. -1. */
int lce_prelude(const uint8_t *ticket, int tlen, uint8_t *out, int cap);
/* Rahmen bauen: Laenge bzw. -1 (Nutzlast zu gross, Puffer zu klein). lce_frame_build = Version 1; _v mit Version
 * LCE_VER1/LCE_VER2 (andere -1). */
int lce_frame_build(int type, uint32_t id, const uint8_t *p, int n, uint8_t *out, int cap);
int lce_frame_build_v(int ver, int type, uint32_t id, const uint8_t *p, int n, uint8_t *out, int cap);
/* Rahmen pruefen: > 0 = Laenge des ersten ganzen Rahmens, 0 = unvollstaendig, -1 = kaputt (Magie, Version ausserhalb
 * 1..LCE_VER_MAX, unbekannter Typ, Laenge > 256 - schon am Kopf erkannt). ver/type/id/p/plen nur bei > 0. */
int lce_frame_parse(const uint8_t *b, int n, int *type, uint32_t *id, const uint8_t **p, int *plen);
int lce_frame_parse_v(const uint8_t *b, int n, int *ver, int *type, uint32_t *id, const uint8_t **p, int *plen);

/* Lobby pruefen (gleiche Regeln wie der Server): 1 = gueltig. */
int lce_plan_req_valid(const lce_plan_req *r);
int lce_plan_req_build(const lce_plan_req *r, uint8_t *out, int cap);
/* Plan-Antwort streng lesen UND gegen die Anfrage pruefen (je Seite genau bot_slots VTs, Staerke <= 300, VT < 32,
 * plan_id != 0). 1 = ok. lce_plan_parse = Version 1 (keine Fraktion). W863 lce_plan_parse_v: ver = Version des Rahmens;
 * Version 2 liest je Seite zuerst die Fraktion und verlangt genau die angefragte (wie plan_matches des Servers), sonst 0;
 * Version 1 wie bisher mit faction = LCE_F_NONE; andere Versionen 0. */
int lce_plan_parse(const uint8_t *p, int n, const lce_plan_req *req, lce_plan *out);
int lce_plan_parse_v(const uint8_t *p, int n, int ver, const lce_plan_req *req, lce_plan *out);
/* Gegenstueck (Selbsttest, Fuzz); _v Version 2 verlangt je Seite eine Fraktion 1..3. */
int lce_plan_build(const lce_plan *pl, uint8_t *out, int cap);
int lce_plan_build_v(const lce_plan *pl, int ver, uint8_t *out, int cap);
/* Rueckfall "Veteran, Gen 1 der Seite": Staerke 100, je Bot der Gen-1-VT der Seite, plan_id 0. W958: mit der Fraktion
 * je Seite aus der Anfrage (Bots zeigen sie auch ohne Server, lce_apply -> lbr_set_factions). */
void lce_fallback(const lce_plan_req *r, lce_plan *out);
/* W958 HOTFIX-CAMPBOTS: Paarung (Fraktion je Seite) aus dem Spiel, rein (Selbsttest). Quelle beim Host einer
 * Kampagnen-Sitzung: Xbox-Live-Sitzungsattribute 1/2 = Fraktion der Spielseite 0/1 (u64 an N+0x6850/N+0x6858,
 * N = [0x361708]; intern 0 HSD, 1 PRF, 2 RB; "beliebig" = 0x7FFFFFFF_FFFFFFFF bzw. -1), eigene Fraktion own = Pilot+0x3B,
 * angezeigte shown = Pilot+7, eigene Spielseite host_side = Pilot+0x24 (FUN_000514D0 Fall 9 setzt beim Anlegen Seite 0 =
 * shown, Seite 1 = Gegner, Pilot+0x24 = 0; FUN_000F4E70 leitet Seite/Anzeige daraus ab).
 * Ergebnis im Kampagnenprotokoll (1 HSD, 2 PRF, 3 RB): ally = Fraktion der Seite des Hosts (Anfrage Seite 0,
 * LBR_SIDE_ALLY), enemy = Gegenseite. Gueltig nur: host_side 0/1, beide Attribute 0..2 und verschieden, Attribut der
 * Host-Seite == shown, und own == shown (oder own 3 = JAR, der fuer die angezeigte Seite kaempft, Fall 9).
 * Rueckgabe LCE_PAIR_OK bzw. der Grund (ally/enemy dann 0). */
enum { LCE_PAIR_OK = 0, LCE_PAIR_SIDE = 1, LCE_PAIR_ANY0 = 2, LCE_PAIR_ANY1 = 3, LCE_PAIR_SAME = 4, LCE_PAIR_OWN = 5,
       LCE_PAIR_READ = 6 };
int lce_pair_from_game(uint64_t attr0, uint64_t attr1, int own, int shown, int host_side, int *ally, int *enemy);
/* W958: Quelle der Paarung fuer Plan-Anfrage und Auffuellen des Hosts (rein; loc_campbots_tick/_pairing fuehren sie):
 * camp = Kampagnen-Sitzung -> immer das Spiel (Nachtrag 3: der Labor-Schalter wird dort ignoriert); sonst lab_set = Labor-
 * Schalter loc_camp_bots gesetzt -> Labor (Free Play/System Link);
 * sonst keine (Free Play/System Link ohne Schalter: keine Plan-Anfrage, Verhalten vor W958). */
enum { LCE_PSRC_NONE = 0, LCE_PSRC_LAB = 1, LCE_PSRC_GAME = 2 };
int lce_plan_source(int lab_set, int camp);
const char *lce_pair_name(int why);
/* W958 (Nutzer): Kampagne - jeder Bot fliegt einen VT der Fraktion seiner Seite, schon vor dem Plan. Bringt die Liste
 * des Auffuellens (lbr_camp_fill: "Gen 1" ohne Fraktion) auf die Paarung: Fraktion je Seite setzen, jeder Eintrag ohne
 * Einzel-VT der Seitenfraktion wird "Veteran, Einzel-VT Gen 1 der Seite" (wie lce_fallback, Preset aus Seed + Platz);
 * Einzel-VTs der Seitenfraktion (Plan) bleiben. Wechselt die Paarung, werden alle Eintraege neu gesetzt. Deterministisch
 * (nur Liste + Paarung). Ohne Bots bleibt die Liste ohne Fraktion (SBBT traegt sie nur mit Bots). Rueckgabe Zahl der
 * geaenderten Eintraege (Fraktion zaehlt 1), -1 = ungueltige Paarung/Liste. */
int lce_fill_factions(lbr_roster *r, int ally, int enemy);
/* W958: 1 = jeder Bot der Liste fliegt einen Einzel-VT der Fraktion seiner Seite (Liste mit Fraktion je Seite; leere
 * Liste = 1). */
int lce_roster_faction_pure(const lbr_roster *r);
/* W958 Nachtrag 2 (Nutzer): von Bots wird in der Kampagne nichts erbeutet. Beuteliste des Spiels am Missionsende
 * (FUN_000F3010, nur Kampagne: [[0x278BB0]+0x620], LCE_CAP_N Eintraege zu 8 Byte: +0 Flags Bit 0 belegt / Bit 1 behalten,
 * +1 Platz des bisherigen Besitzers, +2 u16 VT-Typ, +4 u32 Serie; Zaehler [[0x278BB0]+0xF80]). Anzeige (FUN_00101960,
 * FUN_00101020) und VtCapture (FUN_001014A0 -> FUN_001010F0 je Platz) lesen nur Eintraege mit Bit 0. Entfernt (8 Byte 0)
 * jeden belegten Eintrag eines Bot-Platzes (bot_mask Bit i = Platz i war in dieser Mission ein Bot), Zaehler -= entfernte
 * (nicht unter 0). Menschliche Beute bleibt unveraendert. Rueckgabe Zahl der entfernten Eintraege. */
#define LCE_CAP_N 300
int lce_capture_filter(uint8_t *tab, int n, uint32_t bot_mask, int32_t *count);
/* W958 Nachtrag 3: Maske der Bot-Plaetze (Bit i = Platz i, nur 0..9) aus n Plaetzen der Mission (lb_capture_call). */
uint32_t lce_bot_slot_mask(const int *slots, int n);
/* W958 Nachtrag 3: VT-Auswahlmaske einer Kampagnen-Seite (lb_choose): aus allow (Bit t = VT-Typ t, t < ntypes <= 64) nur
 * die VTs der Fraktion fac (1 HSD, 2 PRF, 3 RB; lbr_vt_faction). fac ausserhalb 1..3 -> allow unveraendert. */
uint64_t lce_vt_mask_faction(uint64_t allow, int ntypes, int fac);
/* W958 Nachtrag 3: Plan auf die Liste anwenden, sonst Rueckfall (rein; loc_campbots.c lcb_set fuehrt es aus).
 * LCE_AP_PLAN = Plan angewandt; LCE_AP_FALLBACK = Plan nicht anwendbar (fremde/JAR-VTs, ungueltig), *fb = Rueckfall der
 * Anfrage req (lce_fallback, mit Fraktion) und *out dessen Liste - nur mit fb != NULL und einem Server-Plan (plan_id != 0);
 * LCE_AP_NONE = weder noch (*out unveraendert). */
enum { LCE_AP_NONE = 0, LCE_AP_PLAN = 1, LCE_AP_FALLBACK = 2 };
int lce_apply_plan(const lce_plan *pl, const lce_plan_req *req, uint32_t seed, lbr_roster *out, lce_plan *fb);
/* Gen-1-VT einer Seite: HSD 0 Vitzh, PRF 7 Decider, RB 27 Colt; sonst -1. */
int lce_gen1_vt(int faction);
/* Plan -> Bot-Liste des Hosts (SBBT v3): Seite 0 -> LBR_SIDE_ALLY, Seite 1 -> LBR_SIDE_ENEMY; je Bot Einzel-VT
 * (LBR_VT_SINGLE), Preset aus dem Plan (lbl_pick_auto mit Plan-Id/Seed), Stufe + Feinstaerke aus der Staerke. Seed
 * bleibt. W863: Fraktion je Seite (Plan v2) -> lbr_roster.fac[LBR_SIDE_ALLY/ENEMY]; ohne (v1/Rueckfall) bleibt fac 0.
 * Eine Seite mit, die andere ohne Fraktion bzw. zweimal dieselbe ist ungueltig (0). W958: mit Fraktion muss jeder VT
 * der Seite zu ihr gehoeren (lbr_vt_faction), sonst 0 (Rueckfall). 1 = ok (Liste gueltig). */
int lce_apply(const lce_plan *pl, uint32_t seed, lbr_roster *out);

int lce_result_valid(const lce_result *r);
int lce_result_build(const lce_result *r, uint8_t *out, int cap);
int lce_result_parse(const uint8_t *p, int n, lce_result *out); /* Gegenstueck (Selbsttest, Fuzz) */
/* Bestaetigung: 0 gespeichert, 1 nicht gewertet, -1 kaputt. Gilt auch fuer lobby_key_ack (0 gespeichert; 1 "nicht genutzt" sendet der Server seit W911 nicht mehr, wird toleriert). */
int lce_ack_parse(const uint8_t *p, int n);
/* W911 lobby_key (Typ 0x04, Nutzlast genau der 16-Byte-Schluessel, nie ganz 0): der Lobby-Schluessel der laufenden Mission,
 * den jeder Pilot ueber seinen eigenen Kanal meldet. Der Server legt die Ergebnismeldungen dieses Piloten nur mit Meldungen
 * desselben Schluessels in ein Gefecht (zwei Lobbys auf derselben Karte bleiben zwei Gefechte). Rueckgabe Laenge bzw. -1. */
int lce_key_build(const uint8_t key[LCE_KEY_LEN], uint8_t *out, int cap);
int lce_counts_parse(const uint8_t *p, int n, lce_counts *out);
int lce_counts_build(const lce_counts *c, uint8_t *out, int cap);
/* Fehlerrahmen: Code 1..6 bzw. -1. */
int lce_error_parse(const uint8_t *p, int n);
/* W923 CAMP-ADMIN (rein, Selbsttest): was der Host nach einer Plan-Anfrage in die Liste setzt.
 *   pr = LCE_PR_* der Antwort bzw. -1 (keine Antwort: Zeit, Kanal, alter Server), err = Fehlercode bzw. -1,
 *   nobots_seen = die letzte Plan-Antwort des Kampagnenservers war "keine Bots" (seitdem kein Plan).
 *   LCE_OUT_PLAN     Plan anwenden
 *   LCE_OUT_NOBOTS   Fehler 6 - oder ein Rueckfallgrund, nachdem der Server "keine Bots" gesagt hat: leere Liste, kein
 *                    Auffuellen, kein Bot-Ergebnis (ein Fehler auf dem Weg setzt nie Bots in eine Kampagne ohne Bots)
 *   LCE_OUT_FALLBACK sonst: Rueckfall Veteran/Gen 1 */
enum { LCE_OUT_PLAN = 0, LCE_OUT_FALLBACK = 1, LCE_OUT_NOBOTS = 2 };
int lce_plan_outcome(int pr, int err, int nobots_seen);
const char *lce_error_name(int code);
/* W920 LOBBYKEY-HARDEN (Review SOLL 1/2): Meldung des Lobby-Schluessels (rein, Selbsttest; loc_campbots.c lcb_key_tick
 * fuehrt sie). Jeder verlorene Schluessel kostet einen ehrlichen Piloten die Wertung (Pflicht, kein Rueckfallweg). */
#define LCE_KEY_TRIES 6                /* Versuche, die abgeschickt wurden (Antwort, Fehler, Zeit) */
#define LCE_KEY_RETRY_MS 2000u         /* erster Abstand, verdoppelt je Versuch */
#define LCE_KEY_BACKOFF_MAX_MS 60000u  /* groesster Abstand */
#define LCE_KEY_RATE_MS 60000u         /* nach "rate_limited" mindestens (Server: 1/min je Identitaet, Vorrat 4) */
#define LCE_KEY_BRIDGE_MS 900000u      /* so lange auf eine bereite Kampagnenbruecke warten (Neupruefung 60 s, Ticket) */
/* Antwort auf einen Versuch: DONE gemeldet (ack 0/1), RETRY nochmal (UNAVAIL, kaputte/fremde Antwort), RATE nochmal nach
 * fruehestens LCE_KEY_RATE_MS, GIVEUP endgueltig (MALFORMED, UNKNOWN, REFUSED: Wiederholen aendert nichts). */
enum { LCE_KV_DONE = 0, LCE_KV_RETRY, LCE_KV_RATE, LCE_KV_GIVEUP };
int lce_key_verdict(int type, const uint8_t *p, int n);
/* Abstand vor dem naechsten Versuch, tries = bisher abgeschickte Versuche (>= 1), rate = letzte Antwort war RATE. */
uint32_t lce_key_delay(int tries, int rate);
/* Kampagnenbruecke fuer den naechsten Versuch: 1 = jetzt schicken (READY), 0 = warten (PENDING/DOWN, Frist laeuft),
 * -1 = aufgeben: eindeutig kein Kampagnenkanal (Bruecke OFF = nie Xbox Live bzw. loc_camp=0; camp = 0: System Link oder
 * Free Play laut Spielmodus) oder Frist waited_ms >= LCE_KEY_BRIDGE_MS abgelaufen. */
int lce_key_bridge(int bridge_state, int camp, uint32_t waited_ms);
/* W920 Nachtrag 1: der Schluessel gehoert zur Mission, in der er gezogen bzw. uebernommen wurde (key_mission = Zaehler der
 * Missionsstarts in loc_campbots.c). 1 = verwerfen: eine spaetere Mission hat begonnen (cur_mission != key_mission), sonst
 * landeten deren Ergebnisse unter dem alten Schluessel. Nach dem Missionsende (Nachbesprechung, Lobby) darf er noch gemeldet
 * werden: die Ergebnismeldung des Spiels faellt in dieselbe Zeit (Gefechtsende), eine erst dann bereite Bruecke kann sie
 * noch retten. Verwerfen schon am Missionsende verschlechterte genau diesen Fall. */
int lce_key_stale(uint32_t key_mission, uint32_t cur_mission);
/* W924 CAMP-ITEM-DROPS (K22): item_roll (Typ 0x05, Nutzlast = der Lobby-Schluessel wie lobby_key) am Missionsende
 * (W924 Nachtrag 5, Sicherheits-Review W932 M1): der Kampagnenserver wuerfelt den Item-Drop dieses Piloten im Gefecht
 * (einmal je Pilot und Schluessel, 9/256 wie das Spiel) und zieht auf Treffer sein Item aus dem Pool des Zuges; das Spiel
 * bucht genau dieses Item, und nur nach eigenem Sieg (loc_items.c). Antwort item_roll_resp (0x85): u8 Treffer 0/1, u16 Item (0xFFFF ohne), u8 Stufe.
 * Rueckgabe 1 = gelesen (*item -1 ohne Treffer, sonst 0..29; *tier), 0 = kaputt. */
#define LCE_ITEMS 30
int lce_item_resp_parse(const uint8_t *p, int n, int *item, int *tier);
/* Wie lce_key_verdict fuer item_roll: DONE nur mit lesbarer item_roll_resp; UNAVAIL (Server ohne Item-Drops) und REFUSED
 * (nicht der neueste Schluessel, zu frueh, Schluessel abgerechnet/veraltet, offener Wurf) endgueltig, RATE/kaputt nochmal. */
int lce_item_verdict(int type, const uint8_t *p, int n);
/* W924 Nachtrag 5 (W932 M1): wann der Item-Wurf erfragt wird. armed = Schluessel dieser Kampagnen-Mission angenommen,
 * *seen0 = Missionsende-Flag [0x3068E0] (FUN_00029C60) in dieser Mission schon 0 gesehen (wird hier gepflegt), end_flag =
 * aktueller Wert, kick = die Abrechnung des Spiels wartet schon (loc_items.c). 1 = jetzt anfragen. Ein noch von der
 * vorigen Mission gesetztes Flag zaehlt erst, nachdem es 0 war; die Abrechnung selbst ist immer Missionsende. */
int lce_item_end_go(int armed, int *seen0, uint32_t end_flag, int kick);
/* So lange wartet die Abrechnung des Spiels hoechstens auf die Antwort (die Anfrage geht ~4 s vorher am Missionsende
 * raus, im Normalfall wartet sie nicht). */
#define LCE_ITEM_WAIT_MS 2500u
/* Item, das das Spiel dem eigenen Piloten bucht: dec = Serverentscheid (-1 keiner, 0 kein Treffer, 1 Treffer mit item),
 * code = Ergebniscode der Abrechnung (0/1 Sieg). -1 = nichts buchen. Ohne Serverentscheid nie ein Drop (der Server erkennte
 * ihn ohnehin nicht an). */
int lce_item_own(int dec, int item, int code);
/* W924 I8: Item-Name des Spiels nach Index 0..29 (docs/loc/LOC_ITEMS.tsv, wie der Launcher lcp_item_name), sonst "".
 * Eigennamen wie die VT-Namen, nicht uebersetzt. Fuer die Drop-Meldung (loc_items.c, notify). */
const char *lce_item_name(int item);
/* W924 I8: Zeilen der Drop-Meldung aus den Sprachformaten ft ("...%s..." = Item-Name) und fd ("...%d..." = Bestand,
 * darf leer/NULL sein). 1 = gebaut, 0 = Item unbekannt oder ft fehlt. Kuerzt auf c1/c2 (Wide-Zeichen, mit 0). */
int lce_item_note(int item, int held, const wchar_t *ft, const wchar_t *fd, wchar_t *t1, int c1, wchar_t *t2, int c2);
/* W863 (Nachtrag Sicherheitspruefung): Auswertung der Plan-Anfrage (rein, Selbsttest; loc_campbots_tick fuehrt sie).
 * Die Anfrage geht immer in Rahmen-Version LCE_PLAN_VER (W938: der v1-Rueckfall fuer Server vor W852 ist entfernt,
 * online gilt Mindestversion 0.10.0); req_id = laufende Anfrage. lce_psm_resp wertet einen Antwortrahmen aus
 * (die 3-s-Grenze prueft der Aufrufer):
 *   LCE_PR_PLAN  Plan angenommen (*out): Plan-Antwort, Version == LCE_PLAN_VER, Id == req_id, Nutzlast streng
 *   LCE_PR_ERROR Fehlerrahmen (*err = Code bzw. -1) -> Rueckfall Veteran; W923: Code 6 "keine Bots" (lce_plan_outcome)
 *                nur mit Version == LCE_PLAN_VER und Id == req_id, sonst LCE_PR_BAD
 *   LCE_PR_BAD   sonst (kaputt, andere Version/Id/Art) -> Rueckfall Veteran */
#define LCE_PLAN_VER LCE_VER2
typedef struct {
    uint32_t req_id;
} lce_psm;
enum { LCE_PR_BAD = 0, LCE_PR_PLAN = 1, LCE_PR_ERROR = 3 };
int lce_psm_resp(const lce_psm *m, const uint8_t *fr, int len, const lce_plan_req *q, lce_plan *out, int *err);

/* K32: Missionsende-Code [0x306FC8] (FUN_00029C60, LOC_BOOT §105) -> Sieger relativ zum Host (LCE_WIN_*); host_side =
 * Spielseite des Hosts (0/1). 1/3 Seite 0, 2/4 Seite 1, 5 unentschieden; 6 Zeitende (W849, RE W848 §1.1, FUN_000F3200):
 * nach den Seitenpunkten pts0/pts1 ([0x306A30]/[0x306A34], int) - mehr Punkte gewinnt, gleich = unentschieden.
 * -1 = keine Meldung (7-10 eigener Abgang/Abbruch, 9 Rauswurf/Verbindung, 0/unbekannt). */
int lce_winner_of_code(int code, int host_side, int pts0, int pts1);

/* W836 KAMP-K32: Sitzung des Hosts fuer das Bot-Ergebnis. Nur der Start-Host mit durchgehender Sitzung meldet: seit dem
 * Missionsstart kein Host-Wechsel (mig: Zaehler der host_changed-Ereignisse), kein Abriss der Treffpunkt-Verbindung
 * (brk: loctun_ctl_breaks, auch mit gelungener Fortsetzung) und kein neuer Transport (tun: Kennung des Transports). */
typedef struct {
    uint32_t mig, brk;
    uintptr_t tun;
} lce_sess;
enum { LCE_SESS_KEPT = 0, LCE_SESS_HOSTMIG = 1, LCE_SESS_BREAK = 2, LCE_SESS_TRANSPORT = 3 };
/* LCE_SESS_KEPT, sonst der erste Grund (Host-Wechsel vor Abriss vor Transport). NULL = LCE_SESS_TRANSPORT. */
int lce_sess_broken(const lce_sess *start, const lce_sess *now);
const char *lce_sess_name(int why);

/* K33 Kopfzeile des Menue-Widgets: "SEASON s · ROUND r · TURN t" (ohne Season: ab ROUND). Rueckgabe Laenge. */
int lce_clock_text(const lce_counts *c, char *out, int cap);

/* Karte eines Gefechts wie das Spiel selbst sie in AddUserPoint (0x5026) meldet (FUN_000F3140): Missionsnummer m (Tabelle
 * 0x278858, Missionen 1..24) -> ((m - 1) % 3) + 1, also 1..3; Mission 0 (Training) bzw. Werte ausserhalb -> 0 ("jede"
 * Karte fuer den Server, nie > 3). */
int lce_map_of_mission(int mission);

/* Antwort eines Erweiterungsauftrags (Bruecke, N3): ganze Rahmen im Puffer b[0..n) bei jedem Aufruf neu zaehlen (kein
 * Zustand zwischen zwei Lesevorgaengen). 1 = fertig: want ganze Rahmen oder ein Fehlerrahmen (*used = Bytes bis
 * einschliesslich dieses Rahmens); 0 = weiter lesen; -1 = kaputt (Kopf ungueltig bzw. want ausserhalb 1..2). */
int lce_ext_frames(const uint8_t *b, int n, int want, int *used);

/* Auftragsplatz der Bruecke (N4), rein; der Aufrufer haelt seine Sperre. Ablauf: submit (IDLE -> QUEUED) -> start im
 * Netz-Thread (QUEUED -> BUSY, Verbindung mit gen) -> finish (BUSY -> DONE/OLD/FAIL, nur mit passender gen) -> poll
 * (Ergebnis einmal abholen, -> IDLE). cancel macht jeden Zustand sofort IDLE und erhoeht gen: die laufende Verbindung
 * gehoert damit nicht mehr zum Platz (lce_job_live 0), der Netz-Thread schliesst sie im naechsten Durchlauf, und ein neuer
 * Auftrag ist sofort moeglich. */
enum { LCX_IDLE = 0, LCX_QUEUED, LCX_BUSY, LCX_DONE, LCX_OLD, LCX_FAIL };
#define LCE_JOB_BUF (2 * LCE_FRAME_MAX)
typedef struct {
    int st, want, len, rlen;
    unsigned gen;
    uint8_t req[LCE_JOB_BUF];
    uint8_t resp[LCE_JOB_BUF];
} lce_job;
int lce_job_submit(lce_job *j, const uint8_t *frames, int n, int want); /* 1 = angenommen (nur aus IDLE) */
int lce_job_poll(lce_job *j, uint8_t *out, int cap, int *len);         /* LCX_IDLE/LCX_BUSY oder einmalig DONE/OLD/FAIL */
void lce_job_cancel(lce_job *j);
int lce_job_start(lce_job *j, unsigned *gen);                           /* 1 = Verbindung fuer gen starten */
int lce_job_live(const lce_job *j, unsigned gen);                       /* 1 = Verbindung gen gehoert noch zum Platz */
void lce_job_finish(lce_job *j, unsigned gen, int st, const uint8_t *resp, int n);
