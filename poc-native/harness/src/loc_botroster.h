/* loc_botroster.h - W668 BOT-NEXT: Bot-Liste des Hosts ("SBBT") - reiner Kern.
 *
 * Reines Modul ohne Sockets, Spielspeicher, Log oder Konfiguration (Selbsttest tests/loc_net_selftest.c, w668_roster_tests).
 * Die Anbindung (Kanal = Regelkanal SBRU, Spielport 1261, Rolle, Einfrieren, Trennen) macht loc_rulenet.c; die Bots
 * selbst baut loc_bot.c beim Missionsstart aus der hier entschiedenen Liste.
 *
 * Grundsatz (Nutzer 1.12.): kein eigener Bot-Spielmodus - Bots sind ein Werkzeug des Hosts in jeder System-Link-Lobby
 * (offline/LAN und System Link ueber steelnet), in Xbox-Live-Sessions gesperrt. Die Liste gehoert dem Host:
 *  - Jeder Client sendet alle 200 ms (und sofort nach einer Aenderung) ein "SBBT" mit seiner wirksamen Liste:
 *    Host = eigene Liste, Beitretender = die uebernommene Liste des Hosts (Gegenprobe), in der Mission die angewandte.
 *  - Liste des Matches: Host = eigene; Beitretender = Liste aus dem SBBT der Host-Adresse (wie SBRU); kein SBBT von dort
 *    = keine Bots; offline = eigene.
 *  - Zulassen (Host): Hat der Host Bots, muss jeder verbundene Mitspieler innerhalb der Frist ein SBBT geschickt haben
 *    (sonst aelterer Client ohne Bot-Kern -> getrennt, bevor eine Mission mit Bots laufen kann).
 *  - Gegenprobe in der Mission: angewandte Liste (Pruefsumme) Host <-> Mitspieler gleich, sonst trennen.
 * Sicherheit: feste Laenge, alle Felder geprueft, bevor etwas uebernommen wird (fail closed). Keine Namen, keine Eingaben:
 * Rufnamen, VT und Waffen leitet jeder Client gleich aus Seed + Liste + Spieltabellen ab. Nur der Host bestimmt die Liste;
 * SBBT eines Beitretenden aendert nie die Liste eines anderen. */
#pragma once
#include <stdint.h>

#define LBR_MAX 9            /* hoechstens 9 Bots (10 Plaetze, mindestens ein Mensch) */
#define LBR_PKT_LEN 28       /* SBBT v1 (ohne Einzel-VT) */
#define LBR_PKT_LEN2 37      /* W705: SBBT v2 = v1 + je Bot ein Byte VT-Typ/Preset (nur wenn ein Eintrag einen Einzel-VT hat) */
#define LBR_PKT_LEN3 46      /* W738: SBBT v3 = v2 + je Bot ein Byte Feinstaerke (nur wenn ein Eintrag eine Feinstaerke != 0 hat) */
#define LBR_PKT_MAXLEN 46
#define LBR_MAXPEER 12
#define LBR_FRESH_MS 3000u   /* SBBT gilt so lange als aktuell */
#define LBR_ADMIT_MS 4000u   /* Frist fuer das erste SBBT eines verbundenen Mitspielers (Host mit Bots) */
#define LBR_MISSION_MS 8000u /* W689: Frist nach dem eigenen Missionsstart mit Bots, bis jeder Mitspieler "in der Mission" meldet */
/* W689: Flags im SBBT (Byte 6): in der Mission (angewandte Liste) / Bot-Kern einsatzbereit (Modul installiert, Eingabeschicht
 * an, System Link) - ohne ihn kann ein Client keine Bots rechnen (z. B. Netzmodus Lockstep = loc_rb_input 0). */
#define LBR_FL_MISSION 1u
#define LBR_FL_READY 2u
#define LBR_TEXT_MAX 96      /* Textform "e1r,a23,e2v152,e1r+50,..." (9 x hoechstens 9 Zeichen + Kommas + NUL; W738 "+NN" Feinstaerke) */
#define LBR_FINE_MAX 99      /* W738: Feinstaerke 0..99 ueber der Stufe (Staerkeregler bot_profile_power: Stufe x 100 + fein; Godlike nur 0) */

/* Seite relativ zum Host (Conquest/CTC); Battle Royal: alle Bots sind Gegner */
enum { LBR_SIDE_ENEMY = 0, LBR_SIDE_ALLY = 1 };
/* VT-Wahl je Bot: zufaellig (nach Archetyp-Folge), nur aus einer Generation (beide mit passendem Preset aus
 * loc_botload) oder W705 ein einzelner VT-Typ (vtype 0..31, spielbar) mit gewaehltem Preset (preset < lbl_npresets). */
enum { LBR_VT_RANDOM = 0, LBR_VT_GEN1 = 1, LBR_VT_GEN2 = 2, LBR_VT_GEN3 = 3, LBR_VT_SINGLE = 4, LBR_VT_N = 5 };
/* Staerke = Profil der Bot-KI */
enum { LBR_SK_RECRUIT = 0, LBR_SK_VETERAN = 1, LBR_SK_ACE = 2, LBR_SK_GODLIKE = 3, LBR_SK_N = 4 }; /* W691: Godlike = Profil BOT_PROFILE_GODLIKE */
/* Quelle der Liste (Log/Overlay) */
/* LBR_SRC_NOSL (W689): kein System Link (Xbox-Live-Sitzung, Kampagne) - Liste immer leer, auch wenn ein Host eine schickt */
enum { LBR_SRC_LOCAL = 0, LBR_SRC_HOST_SELF = 1, LBR_SRC_HOST = 2, LBR_SRC_HOST_NONE = 3, LBR_SRC_NOSL = 4, LBR_SRC_N = 5 };
enum { LBR_ROLE_OFFLINE = 0, LBR_ROLE_HOST = 1, LBR_ROLE_JOIN = 2 }; /* gleich LRU_ROLE_* */

typedef struct {
    uint8_t side, vt, skill;
    uint8_t vtype, preset;   /* W705: nur bei vt == LBR_VT_SINGLE, sonst 0 */
    uint8_t fine;            /* W738: Feinstaerke 0..LBR_FINE_MAX ueber skill (Staerke = skill x 100 + fine), Godlike 0; Menue setzt 0 */
} lbr_bot;

typedef struct {
    int n;
    uint32_t seed;           /* Seed der Bots (Rufnamen, VT, Waffen, KI-Zufall), vom Host */
    lbr_bot b[LBR_MAX];
} lbr_roster;

typedef struct {
    int in_mission, ready;
    uint32_t nonce;
    lbr_roster r;
} lbr_pkt;

typedef struct {
    int used, in_mission, ready;
    int mis_seen;            /* W689: seit lbr_mission_reset mindestens einmal "in der Mission" gemeldet */
    uint32_t ip, nonce, first_ms, last_ms;
    lbr_roster r;
} lbr_peer;

typedef struct {
    uint32_t nonce;
    lbr_peer p[LBR_MAXPEER];
    uint32_t rx_ok, rx_bad, rx_self, rx_full, tx;
} lbr_t;

/* Liste: leeren, Eintrag anfuegen/entfernen (1 = ok), Pruefsumme (FNV-1a ueber die kanonische Form, 0 = leer). */
void lbr_clear(lbr_roster *r, uint32_t seed);
int lbr_add(lbr_roster *r, int side, int vt, int skill);
int lbr_remove(lbr_roster *r, int i);
int lbr_valid(const lbr_roster *r);
uint32_t lbr_hash(const lbr_roster *r);
int lbr_equal(const lbr_roster *a, const lbr_roster *b);
int lbr_count_side(const lbr_roster *r, int side);
/* Schnellstart-Werte (W662 loc_bots_enemies/_allies/_skill): erst Gegner, dann Verbuendete, alle "zufaellig". */
void lbr_from_counts(lbr_roster *r, int enemies, int allies, int skill, uint32_t seed);
/* Lobby-Belegung (reine Funktion, auf allen Clients gleich): occ[i] = Seite (0/1) des Menschen auf Platz i, -1 = frei.
 * Bots der Reihe nach auf die freien Plaetze 0..9; Seite: Gegner = 1 - pside, Verbuendete = pside (pside = Seite des HOSTS,
 * Platz 0 - auf allen Clients dieselbe, nie die eigene); Battle Royal (br) im
 * Wechsel ohne Grenze, sonst hoechstens LBR_SIDE_CAP VTs je Seite (Menschen zaehlen mit). out_slot/out_side je Eintrag,
 * -1 = ohne Platz. Rueckgabe: Zahl der gesetzten Bots. */
#define LBR_SIDE_CAP 5
int lbr_assign(const lbr_roster *r, const int occ[10], int pside, int br, int out_slot[LBR_MAX], int out_side[LBR_MAX]);
/* Bezugsseite fuer lbr_assign: Seite des Hosts (Platz 0), ohne Eintrag dort die eigene. */
int lbr_host_side(const int occ[10], int own);
/* Textform fuer cfg/Launcher: Eintraege "<e|a><0-2><r|1|2|3>" mit Komma, z. B. "e1r,e2r,a12"; W705 Einzel-VT
 * "<e|a><0-2>v<VT 2-stellig><Preset 0-2>", z. B. "e2v151" = Gegner, Ass, Quasar, Preset 1. Streng: 1 = ok. */
int lbr_add_single(lbr_roster *r, int side, int vtype, int preset, int skill);
int lbr_parse_text(const char *s, lbr_roster *r, uint32_t seed);
int lbr_build_text(const lbr_roster *r, char *out, int cap);

void lbr_init(lbr_t *t, uint32_t nonce);
/* Paket bauen (Laenge LBR_PKT_LEN oder 0; flags = LBR_FL_*) / streng pruefen (1 = gueltig). */
int lbr_build(uint8_t *b, int cap, uint32_t nonce, unsigned flags, const lbr_roster *r);
int lbr_parse(const uint8_t *b, int len, lbr_pkt *out);
/* Empfang: 1 = uebernommen, 0 = eigenes Paket, -1 = ungueltig/voll (gezaehlt). */
int lbr_rx(lbr_t *t, uint32_t now, uint32_t ip, const uint8_t *b, int len);
const lbr_peer *lbr_find(const lbr_t *t, uint32_t ip);
int lbr_fresh(const lbr_peer *P, uint32_t now);
/* Liste des Matches (reine Funktion): Host/offline = local, Beitretender = SBBT der Host-Adresse (sonst leer). */
void lbr_decide(const lbr_t *t, int role, uint32_t host_ip, const lbr_roster *local, lbr_roster *out, int *src);
/* W689: wie lbr_decide, aber nur im System Link (syslink != 0); sonst immer leer, *src = LBR_SRC_NOSL - auch wenn ein
 * (manipulierter) Host ein gueltiges SBBT schickt (Xbox-Live-Sitzungen, Kampagne). */
void lbr_decide_mode(const lbr_t *t, int role, uint32_t host_ip, const lbr_roster *local, int syslink, lbr_roster *out,
                     int *src);
/* Host mit Bots: Mitspieler an Adresse ip, seit connected_ms verbunden, zulassen? LBR_ADM_OK = ja bzw. Frist laeuft,
 * LBR_ADM_OLD = kein SBBT binnen LBR_ADMIT_MS (aelterer Client), LBR_ADM_NOCORE = SBBT ohne LBR_FL_READY (W689: Bot-Kern
 * fehlt, z. B. Netzmodus Lockstep). */
enum { LBR_ADM_OK = 1, LBR_ADM_OLD = 0, LBR_ADM_NOCORE = -1 };
int lbr_admit(const lbr_t *t, uint32_t ip, const lbr_roster *host_roster, uint32_t now, uint32_t connected_ms);
/* Gegenprobe in der Mission: 1 = Mitspieler meldet frisch "in der Mission" mit anderer angewandter Liste. */
int lbr_mismatch(const lbr_peer *P, const lbr_roster *applied, uint32_t now);
/* W689: Rueckfallpruefung beim Missionsstart. lbr_mission_reset beim eigenen Anwenden der Liste; lbr_mission_absent = 1,
 * wenn eigene Liste Bots hat, seit applied_ms LBR_MISSION_MS vergangen sind und der (frische) Mitspieler seitdem nie
 * "in der Mission" gemeldet hat (er rechnet keine Bots -> Desync). Einmal gemeldet gilt bis zum naechsten Reset (das
 * Missionsende erkennt jeder Client zu einer anderen Zeit). */
void lbr_mission_reset(lbr_t *t);
int lbr_mission_absent(const lbr_peer *P, const lbr_roster *applied, uint32_t now, uint32_t applied_ms);
const char *lbr_src_name(int src);
/* W668 Bot-Overlay: Bearbeitung (rein, Selbsttest) */
/* LBR_F_VT: schnelle Wahl Zufall/Gen 1-3 (ein Einzel-VT steht hinter Gen 3); W705 erweitert: LBR_F_ONE = Einzel-VT
 * (aus, dann alle spielbaren VTs nach lbl_order_vt; Einstieg bei der gewaehlten Generation), LBR_F_PRESET = Preset des
 * Einzel-VT (ohne Einzel-VT ohne Wirkung). */
enum { LBR_F_SIDE = 0, LBR_F_VT, LBR_F_SKILL, LBR_F_ONE, LBR_F_PRESET, LBR_F_N };
/* Feld f (LBR_F_*) eines Eintrags um dir (+1/-1) weiterschalten (umlaufend). */
void lbr_cycle(lbr_bot *b, int f, int dir);
/* Neuer Eintrag nach der Lage der Liste: Gegner, solange Gegner <= Verbuendete + 1 (Mensch zaehlt mit), sonst Verbuendeter;
 * Staerke wie der letzte Eintrag (leer: Veteran); VT immer zufaellig mit passendem Preset (W705, Nutzer). 1 = angehaengt. */
int lbr_add_default(lbr_roster *r);
/* W715 BOT-OVERLAY-UX (rein, Selbsttest bot_selftest s715). hum_ally/hum_enemy = Menschen in der Lobby auf der Seite des
 * Hosts / der Gegenseite, br = Battle Royal. Regeln wie lbr_assign (je Seite LBR_SIDE_CAP inkl. Menschen; Battle Royal
 * 10 Plaetze; insgesamt LBR_MAX Bots).
 * lbr_free: freie Bot-Plaetze der Seite (Battle Royal: insgesamt).
 * lbr_add_smart: neuer Bot (VT zufaellig, Staerke skill) auf der Seite mit weniger VTs (Gleichstand Gegner), volle Seite
 *   -> andere Seite; Rueckgabe Index oder -1 (alles voll).
 * lbr_fill: beide Seiten mit Staerke skill bis zur Platzgrenze auffuellen, Rueckgabe Zahl der neuen Bots. */
int lbr_free(const lbr_roster *r, int hum_ally, int hum_enemy, int br, int side);
int lbr_add_smart(lbr_roster *r, int hum_ally, int hum_enemy, int br, int skill);
int lbr_fill(lbr_roster *r, int hum_ally, int hum_enemy, int br, int skill);
/* Sprachschluessel der Werte */
const char *lbr_side_key(int side);
const char *lbr_vt_key(int vt);
const char *lbr_skill_key(int skill);
/* W738 Staerkeregler: Staerke eines Eintrags (skill x 100 + fine, 0..300) bzw. setzen (Stufe = power / 100, Rest = fine; 1 = ok) */
int lbr_power(const lbr_bot *b);
int lbr_set_power(lbr_bot *b, int power);
/* W705: Anzeige der VT-Wahl bzw. Bewaffnung eines Eintrags; lt = Uebersetzer (Sprachschluessel -> Text).
 * VT: "Zufaelliger VT" / "Gen 2" / "Quasar (Gen 3)"; Bewaffnung: "Automatisch" bzw. "<Art>: 430-sb, As-mis / 80-CG". */
void lbr_vt_label(const lbr_bot *b, const char *(*lt)(const char *), char *out, int cap);
void lbr_preset_label(const lbr_bot *b, const char *(*lt)(const char *), int with_weapons, char *out, int cap);
