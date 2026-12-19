/* loc_rulenet.h - W420 LOC-CLIPDUMP: Match-Regel "Clip dumping unterbinden" im LoC-Profil (Eingriff + Abgleich).
 * Kern (Paket, Entscheidung) in loc_rule.c; hier Spielstelle, Regelkanal, Trennen, Anzeige. LOC_BOOT §83. */
#pragma once

/* Eingriff 0xCF4BE (Bytevergleich, sonst exit 7) und Regelkanal (Thread, 5 Hz). Nur LoC. */
void loc_rule_install(void);
/* Anzeige (F3): *on = Regel aktiv, *src = LRU_SRC_*, *mission = in der Mission (Regel fest). 0 = nicht installiert. */
int loc_rule_hud(int *on, int *src, int *mission);

/* W668 BOT-NEXT: Bot-Liste des Hosts im Regelkanal (SBBT, Kern loc_botroster.c). Bots nur in System-Link-Lobbys. */
#include "loc_botroster.h"
/* Liste des Matches (Lobby: laufend neu bestimmt, Mission: fest). *src = LBR_SRC_*, *role = LBR_ROLE_*. Rueckgabe 1 = in
 * der Mission. Ohne Regelkanal: eigene Liste aus der Konfiguration. Jeder Thread. */
int loc_rule_bots_get(lbr_roster *out, int *src, int *role);
/* Eigene Liste (Host/offline, Bot-Overlay). */
int loc_rule_bots_local(lbr_roster *out);
/* Eigene Liste setzen (Bot-Overlay): nur Host/offline und nur in der Lobby. 1 = uebernommen (sofort gesendet). */
int loc_rule_bots_set_local(const lbr_roster *r);
/* W824 N5: wie loc_rule_bots_set_local fuer einen Kampagnenplan (loc_campbots.c), aber auch abgelehnt, sobald das Spiel
 * die Liste fuer den Missionsstart genommen hat (vor dem Erkennen der Mission durch den Regelkanal). */
int loc_rule_bots_set_plan(const lbr_roster *r);
/* W824 N5: in der Mission angewandte Liste (loc_rule_bots_applied). 1 = vorhanden (Mission laeuft mit dieser Liste). */
int loc_rule_bots_applied_get(lbr_roster *out);
/* loc_bot.c beim Missionsstart: angewandte Liste (fuer die Gegenprobe in der Mission). */
void loc_rule_bots_applied(const lbr_roster *r);
/* W689 BOT-MP: Host-Wechsel einer System-Link-Lobby (loc_hostmig.c, Ereignis des Dienstes). Der neue Host uebernimmt die
 * zuletzt vom bisherigen Host empfangene Liste (auch eine leere) als eigene - nur im Speicher, user.cfg bleibt; die
 * Lobby behaelt so ihre Bots (gleicher Seed, gleiche Rufnamen), und der neue Host kann sie im Bot-Overlay bearbeiten. */
/* W864: auch Xbox Live (live = 1): nur in Free Play (lbr_hostmig_take) - die Session endet, der neue Host erstellt das
 * naechste Match mit derselben Liste; Kampagne nie (Liste der Kampagne). */
void loc_rule_bots_hostmig(int me_new, int live);
/* W689: Anzeige aus eigener Sicht. Die Seiten der Liste gelten relativ zum Host (Platz 0); ein Beitretender auf der anderen
 * Seite sieht "Gegner" des Hosts als eigene Verbuendete. *flip = 1, wenn die eigene Seite nicht die des Hosts ist (nur
 * Beitretende, Seite des Hosts aus der Spielertabelle), *br = Battle Royal (alle Bots Gegner). 1 = Werte gelesen. */
int loc_rule_bots_view(int *flip, int *br);
/* W689 -> W836 KAMP-K30: 1 = Bot-Sitzung (System Link oder Xbox-Live-Sitzung: Kampagne, Live Free Mission; lbr_session_ok),
 * unabhaengig davon, ob der Bot-Kern installiert ist. */
int loc_rule_botnet(void);
/* W863: Sitzungsart fuer die Fraktion je Seite (lbr_fac_session, LBR_FS_*) aus Modus-Byte und Live-Fluss - fuer alle
 * Clients gleich, kein lokaler Schalter; zusammen mit der Liste des Hosts an lbr_game_faction. */
int loc_rule_fac_session(void);
/* W836: Mindestzahl VTs je Seite, auf die der Host die Liste dieser Lobby auffuellt (Kampagne 3; 0 = keine). Die Liste
 * gehoert dann der Kampagne: das Bot-Overlay bearbeitet sie nicht (loc_botui.c LBU_CAMP). */
int loc_rule_bots_fill(void);
/* W864 LOC-ONLINE-BOTS: Art der Bot-Sitzung (LBR_SESS_*: keine, System Link, Xbox Live Free Play, Kampagne). */
int loc_rule_bots_kind(void);
/* Seite eines Listeneintrags (LBR_SIDE_*) aus eigener Sicht. */
int loc_rule_bots_view_side(int side, int flip, int br);
