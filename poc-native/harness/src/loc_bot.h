/* loc_bot.h - W662 BOT-SOLO: Anbindung der eigenen Bot-KI (harness/src/bot/) an Line of Contact.
 * Schalter loc_bots (Standard 0, Experimental). Nur LoC, nur System Link (Solo bzw. LAN), Lockstep; setzt den
 * Entnahme-Haken @0x4E920 voraus (loc_lshook.c). Ersetzt den Platzhalter loc_bot_spike.c (W660).
 * Doku: docs/loc/LOC_BOT.md (Spielstellen), docs/loc/LOC_BOT_AI.md (KI), BERICHT_M2 "W662". */
#pragma once
#include <stdint.h>

void loc_bot_install(void);         /* loc_boot.c, nach loc_solo_install */
int loc_bot_session(void);          /* W668/W836: Bots installiert und Bot-Sitzung (System Link oder Xbox Live; Lobby oder Mission) */
int loc_bot_slot_is(uint32_t i);    /* i ist ein aktiver Bot-Platz der laufenden Mission */
/* Entnahme fuer einen Bot-Platz im Lockstep (aus loc_lshook.c, Spiel-Thread): wie FUN_0004E920 - Rueckgabe Zeiger auf den
 * 14-Byte-Satz, *pout = Zeiger auf den 8-Byte-Kopf, 0 = Stau (dann *pout = 0). */
uint32_t __cdecl loc_bot_take(uint32_t i, uint32_t pout);
void __cdecl loc_bot_reg(void);     /* vor der Lockstep-Regelung @0x1D0BF: Ringfuellstaende der Bot-Plaetze */
/* F3-Overlay (anderer Thread, nur lesen): 1 = Bots aktiv; n Bots, Kosten p95 (us), festgefahren (Anzahl Bots) */
int loc_bot_hud(int *n, double *p95_us, int *stuck);
/* W711 BOT-UX: Lobby (vor der Mission, Spiel-Thread): Bots der Liste, die beim Missionsstart einen Platz bekaemen
 * (Belegung wie beim Missionsstart). *mine/*other = davon auf der eigenen Seite / der Gegenseite (aus eigener Sicht;
 * Battle Royal: Seiten nur zur Verteilung). Rueckgabe: Zahl der Bots mit Platz, 0 = keine Bots, kein System Link bzw.
 * Bots nicht installiert. Fuer die Teilnehmerpruefung (loc_solo.c). */
int loc_bot_seats(int *mine, int *other);
/* W710 BOT-LOBBYLIST: dieselbe Belegung je Bot - Eintrag der Liste, Platz (0..9), Seite (absolut 0/1), Staerke.
 * *own_side = eigene Seite (Pilot+0x24). Rueckgabe: Zahl der Eintraege in out (hoechstens cap), 0 wie loc_bot_seats. */
typedef struct {
    int idx, slot, side, skill;
    int fac; /* W863: Fraktion fuer den Pilotblock (lbr_game_faction, intern 0..2) bzw. -1 = Pilotblock des Hosts lassen */
} loc_bot_seat;
int loc_bot_seat_list(loc_bot_seat *out, int cap, int *own_side);
/* W863: Fraktion eines Bot-Pilotblocks setzen (Kopie des Host-Piloten): Pilot+7 = angezeigte Fraktion (Lobby-Liste,
 * FUN_000F4E70), Pilot+0x3B = eigene Fraktion; intern 0 HSD, 1 PRF, 2 RB. fac < 0 oder > 2: nichts aendern. */
void loc_bot_pilot_faction(uint8_t *pilot, int fac);
/* W715 BOT-OVERLAY-UX: Menschen der Lobby je Seite fuer das Bot-Panel. loc_bot_lobby_note legt den Stand ab (Spiel-Thread,
 * beim Zeichnen der Lobby-Liste, loc_botlobby.c); loc_bot_lobby_humans liest ihn (jeder Thread): *ally = Menschen auf der
 * Seite des Hosts, *enemy = Gegenseite, *br = Battle Royal. Rueckgabe 1 = frisch (< 1,5 s), sonst 0 mit 1/0/0. */
void loc_bot_lobby_note(void);
int loc_bot_lobby_humans(int *ally, int *enemy, int *br);
/* W824 KAMP-K31: Menschen je Platz aus demselben Stand: rel[i] = LBR_SIDE_ALLY (Seite des Hosts) / LBR_SIDE_ENEMY / -1 frei,
 * vt[i] = gewaehlter VT-Typ (-1 frei), *me = eigener Platz. Rueckgabe 1 = frisch (< 1,5 s). */
int loc_bot_lobby_vts(int rel[10], int vt[10], int *me);
/* W824 K31: Missionsnummer der Lobby aus demselben Stand (Quelle der Karte in AddUserPoint, lce_map_of_mission); -1 =
 * unbekannt bzw. nicht frisch. */
int loc_bot_lobby_mission(void);
/* W824 KAMP-K32: Schnappschuss am Missionsende (Spiel-Thread, einmal je Mission mit Bots), abholen aus jedem Thread
 * (einmal). code = Missionsende-Code [0x306FC8], host_side = Spielseite des Hosts (0/1), mode = Spielmodus [0x306B1C];
 * W849: pts[0]/pts[1] = Punkte der Spielseiten 0/1 [0x306A30]/[0x306A34] (int, Quelle des Siegers bei Zeitende, FUN_000F3200);
 * je Bot: rel 0 = Seite des Hosts / 1 = Gegenseite, vt = gefahrener VT-Typ, kills/deaths aus den Bot-Kennzahlen. */
#define LOC_BOT_END_MAX 9
typedef struct {
    int rel, vt, kills, deaths;
} loc_bot_end_bot;
typedef struct {
    int code, host_side, mode, n;
    int pts[2];
    loc_bot_end_bot b[LOC_BOT_END_MAX];
} loc_bot_end;
int loc_bot_end_take(loc_bot_end *out);
/* DIAG loc_bots_player (nur Solo-Labor): eigener Platz von der KI gefahren. is: i ist der eigene Platz und der Schalter
 * wirkt; take: nach der Original-Entnahme (Rahmen verbraucht) - Rueckgabe Zeiger auf den ersetzten 14-Byte-Satz. */
int loc_bot_player_is(uint32_t i);
uint32_t loc_bot_player_take(uint32_t i, uint32_t in);
/* W731 BOT-COMMS: Funk-Schnittstelle fuer F2 (Ereignis -> Funkspruch). Je Befehls-Ereignis (BOT_EV_*, bot_api.h) genau einmal, nur lokal,
 * Spiel-Thread; local = 1, wenn der eigene Platz der Fuehrer ist. NULL = keine (Standard: nur die Text-Einblendung). */
typedef void (*loc_bot_radio_fn)(int kind, int leader, int bot, int ord, int local);
