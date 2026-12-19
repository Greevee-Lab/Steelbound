/* loc_campbots.h - W824 KAMP-K31: Bot-Plan vom Kampagnenserver auf die Bot-Liste des Hosts anwenden (Lobby).
 * Paarung: W958 in Kampagnen-Sitzungen aus dem Spiel (Sitzungsattribute, loc_campbots_pairing); Labor-Override [game]
 * loc_camp_bots ("" = aus, sonst "<Seite des Hosts><Gegenseite>", 1 HSD / 2 PRF / 3 RB, z. B. "12"; gesetzt = gewinnt).
 * Aufruf aus dem Regelkanal-Thread (loc_rulenet.c), nur ausserhalb der Mission. Doku docs/loc/LOC_CAMPAIGN.md "W824". */
#pragma once
#include <stdint.h>
#include "loc_campext.h"

/* host = eigene Rolle Host, lobby = Lobby einer Bot-Sitzung (System Link oder, seit W836, Xbox Live; nicht in der Mission),
 * camp = Kampagnen-Sitzung (LBR_SESS_CAMPAIGN), account = eigenes steelnet-Konto (0 = keins).
 * W958: Plan-Anfrage in jeder Kampagnen-Sitzung mit der Paarung aus dem Spiel (loc_campbots_pairing); Free Play/System
 * Link nur mit dem Labor-Schalter loc_camp_bots. */
void loc_campbots_tick(int host, int lobby, int camp, uint32_t account, uint32_t now);
/* W958: Paarung je Seite fuer Plan und Auffuellen (Regelkanal-Thread): 1 = bekannt, *ally/*enemy 1 HSD, 2 PRF, 3 RB
 * (Seite des Hosts / Gegenseite). Quelle: loc_camp_bots gesetzt = Labor-Override (gewinnt), sonst bei camp die
 * Sitzungsattribute des Spiels (lce_pair_from_game), sonst keine. Grund ohne Paarung einmal je Wechsel im Log. */
int loc_campbots_pairing(int camp, int *ally, int *enemy);
/* Missionsende bzw. Lobby verlassen: Plan vergessen (jedes Gefecht bekommt einen eigenen Plan). */
void loc_campbots_reset(void);
/* K32: Missionsstart (Regelkanal-Thread): angewandten Plan fuer diese Mission merken. */
void loc_campbots_mission_start(void);
/* W911 CAMP-LOBBYKEY (Regelkanal-Thread): Lobby-Schluessel der laufenden Mission (Host: gezogen, Beitretender: vom Host)
 * ueber den eigenen Erweiterungskanal melden (lobby_key, eigener Platz LOCCAMP_EXT_KEY). W920: bis zu LCE_KEY_TRIES
 * Versuche mit Backoff bei voruebergehenden Fehlern, Aufgeben nur bei endgueltigen; eine noch nicht bereite
 * Kampagnenbruecke wird bis LCE_KEY_BRIDGE_MS abgewartet. camp = 0 (Spielmodus System Link/Free Play) bzw. Bruecke aus:
 * ohne Kampagnenkanal, ohne Wirkung. Ein neuer Schluessel ersetzt einen noch nicht gemeldeten. */
void loc_campbots_lobby_key(const uint8_t key[LCE_KEY_LEN], int camp);
/* W924 (K22): Serverentscheid zum Item-Drop der laufenden Mission (item_roll am Missionsende, nur Kampagne).
 * -1 = keiner (kein Kampagnenkanal, Server ohne Item-Drops, Ablehnung, keine Antwort), 0 = kein Treffer, 1 = Treffer,
 * *item 0..29, *tier Stufe. Spiel-Thread (Abrechnung, loc_items.c). */
int loc_campbots_item(int *item, int *tier);
/* W924 Nachtrag 5: wie loc_campbots_item, wartet aber hoechstens max_ms auf eine noch laufende bzw. noch nicht gestellte
 * Anfrage dieser Mission (stoesst sie an, falls das Missionsende noch nicht erkannt war). Ohne erwartete Anfrage sofort.
 * *waited = gewartete ms (darf NULL sein). Spiel-Thread. */
int loc_campbots_item_wait(uint32_t max_ms, int *item, int *tier, uint32_t *waited);
/* Jede Runde des Regelkanal-Threads (jede Rolle, jeder Zustand): side_counts-Cache pflegen, K32-Ergebnis vom
 * Missionsende melden (nur host = 1 und Mission mit Plan/Rueckfall), Bestaetigung abholen, W911 Lobby-Schluessel melden. */
void loc_campbots_bg_tick(int host, uint32_t now);
/* W836 KAMP-K32: Host-Wechsel (host_changed, beliebiger Thread) bzw. Transport + Abrisszaehler der Treffpunkt-Verbindung
 * (Regelkanal-Thread, vor loc_campbots_mission_start/bg_tick). Ein Wechsel nach dem Missionsstart verwirft das
 * Bot-Ergebnis, ein Host-Wechsel in der Lobby den Plan. */
void loc_campbots_host_changed(void);
void loc_campbots_session(const void *tun, uint32_t breaks);
/* W923 CAMP-ADMIN: 1 = der Kampagnenserver hat fuer diese Lobby "keine Bots" gesagt (Fehler 6, Admin-Seite): der Host fuellt
 * nicht auf (loc_rulenet.c lrn_fill), die Liste bleibt leer, kein Bot-Ergebnis. Zurueck mit loc_campbots_reset. */
int loc_campbots_nobots(void);
