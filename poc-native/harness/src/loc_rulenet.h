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
/* loc_bot.c beim Missionsstart: angewandte Liste (fuer die Gegenprobe in der Mission). */
void loc_rule_bots_applied(const lbr_roster *r);
/* Zaehler: steigt bei jeder Aenderung der Liste des Matches (Anzeige). */
unsigned loc_rule_bots_gen(void);
/* W689 BOT-MP: Host-Wechsel einer System-Link-Lobby (loc_hostmig.c, Ereignis des Dienstes). Der neue Host uebernimmt die
 * zuletzt vom bisherigen Host empfangene Liste (auch eine leere) als eigene - nur im Speicher, user.cfg bleibt; die
 * Lobby behaelt so ihre Bots (gleicher Seed, gleiche Rufnamen), und der neue Host kann sie im Bot-Overlay bearbeiten. */
void loc_rule_bots_hostmig(int me_new);
/* W689: Anzeige aus eigener Sicht. Die Seiten der Liste gelten relativ zum Host (Platz 0); ein Beitretender auf der anderen
 * Seite sieht "Gegner" des Hosts als eigene Verbuendete. *flip = 1, wenn die eigene Seite nicht die des Hosts ist (nur
 * Beitretende, Seite des Hosts aus der Spielertabelle), *br = Battle Royal (alle Bots Gegner). 1 = Werte gelesen. */
int loc_rule_bots_view(int *flip, int *br);
/* W689: 1 = Spielmodus System Link (Byte [0x72799C] == 2), unabhaengig davon, ob der Bot-Kern installiert ist. */
int loc_rule_syslink(void);
/* Seite eines Listeneintrags (LBR_SIDE_*) aus eigener Sicht. */
int loc_rule_bots_view_side(int side, int flip, int br);
