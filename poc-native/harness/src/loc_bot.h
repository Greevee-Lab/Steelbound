/* loc_bot.h - W662 BOT-SOLO: Anbindung der eigenen Bot-KI (harness/src/bot/) an Line of Contact.
 * Schalter loc_bots (Standard 0, Experimental). Nur LoC, nur System Link (Solo bzw. LAN), nur Lockstep; setzt die
 * Eingabeschicht voraus (loc_rb_input > 0, Entnahme-Hook @0x4E920). Ersetzt den Platzhalter loc_bot_spike.c (W660).
 * Doku: docs/loc/LOC_BOT.md (Spielstellen), docs/loc/LOC_BOT_AI.md (KI), BERICHT_M2 "W662". */
#pragma once
#include <stdint.h>

void loc_bot_install(void);         /* loc_boot.c, nach loc_solo_install */
int loc_bot_cfg(void);              /* Schalter gesetzt -> Eingabeschicht meldet Lockstep (want = 0) */
int loc_bot_syslink(void);          /* W668: Bots installiert und System Link (Lobby oder Mission) - Bot-Overlay */
int loc_bot_slot_is(uint32_t i);    /* i ist ein aktiver Bot-Platz der laufenden Mission */
/* Entnahme fuer einen Bot-Platz im Lockstep (aus rbi_e920, Spiel-Thread): wie FUN_0004E920 - Rueckgabe Zeiger auf den
 * 14-Byte-Satz, *pout = Zeiger auf den 8-Byte-Kopf, 0 = Stau (dann *pout = 0). */
uint32_t __cdecl loc_bot_take(uint32_t i, uint32_t pout);
void loc_bot_off(const char *why);  /* alle Bots fuer die laufende Mission aus (Plaetze aus der Maske) */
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
} loc_bot_seat;
int loc_bot_seat_list(loc_bot_seat *out, int cap, int *own_side);
/* W715 BOT-OVERLAY-UX: Menschen der Lobby je Seite fuer das Bot-Panel. loc_bot_lobby_note legt den Stand ab (Spiel-Thread,
 * beim Zeichnen der Lobby-Liste, loc_botlobby.c); loc_bot_lobby_humans liest ihn (jeder Thread): *ally = Menschen auf der
 * Seite des Hosts, *enemy = Gegenseite, *br = Battle Royal. Rueckgabe 1 = frisch (< 1,5 s), sonst 0 mit 1/0/0. */
void loc_bot_lobby_note(void);
int loc_bot_lobby_humans(int *ally, int *enemy, int *br);
/* DIAG loc_bots_player (nur Solo-Labor): eigener Platz von der KI gefahren. is: i ist der eigene Platz und der Schalter
 * wirkt; take: nach der Original-Entnahme (Rahmen verbraucht) - Rueckgabe Zeiger auf den ersetzten 14-Byte-Satz. */
int loc_bot_player_is(uint32_t i);
uint32_t loc_bot_player_take(uint32_t i, uint32_t in);
/* W731 BOT-COMMS: Funk-Schnittstelle fuer F2 (Ereignis -> Funkspruch). Je Befehls-Ereignis (BOT_EV_*, bot_api.h) genau einmal, nur lokal,
 * Spiel-Thread; local = 1, wenn der eigene Platz der Fuehrer ist. NULL = keine (Standard: nur die Text-Einblendung). */
typedef void (*loc_bot_radio_fn)(int kind, int leader, int bot, int ord, int local);
void loc_bot_set_radio(loc_bot_radio_fn fn);
