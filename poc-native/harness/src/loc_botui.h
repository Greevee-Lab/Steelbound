/* loc_botui.h - W668 BOT-NEXT: Bot-Overlay im Spiel (Modell; Zeichnen/Tasten in sb_overlay.c).
 * Bots sind ein Host-Werkzeug in System-Link-Lobbys (offline/LAN und System Link ueber steelnet), in Xbox-Live-Sitzungen
 * (Kampagne, Free Mission) gesperrt. Bearbeiten nur als Host bzw. offline und nur in der Lobby vor dem Missionsstart;
 * Beitretende sehen die Liste des Hosts (SBBT, loc_rulenet.c). Aenderungen gehen sofort an alle (Regelkanal) und als
 * letzte Liste nach user.cfg (loc_bots_roster, Launcher-Schnellstart liest sie). */
#pragma once
#include "loc_botroster.h"

/* LBU_NOCORE (W689): System Link, aber ohne Bot-Kern (Netzmodus Lockstep = loc_rb_input 0) - Grund sichtbar machen */
enum { LBU_EDIT = 0, LBU_NOLOC, LBU_NOSYSLINK, LBU_JOIN, LBU_MISSION, LBU_NOCORE };

/* 1 = Eintrag "Bots" im ESC-Menue zeigen (LoC, System-Link-Lobby oder -Mission; W689: auch ohne Bot-Kern, dann mit
 * Grund LBU_NOCORE). Jeder Thread. */
int loc_botui_avail(void);
/* LBU_*: warum (nicht) bearbeitbar. */
int loc_botui_status(void);
/* Sprachschluessel zum Status (Info-Zeile). */
const char *loc_botui_status_key(int st);
/* Liste des Matches (Lobby: laufend, Mission: fest); *src = LBR_SRC_*. */
void loc_botui_get(lbr_roster *r, int *src);
/* W689: Seite eines Eintrags (LBR_SIDE_*) aus eigener Sicht (Gast auf der anderen Seite: getauscht; Battle Royal: Gegner). */
int loc_botui_view_side(int side);
/* W715: eigene Sicht fuer das Bot-Panel: *flip = 1, wenn man nicht auf der Seite des Hosts steht (Gast), *br = Battle Royal. */
void loc_botui_view(int *flip, int *br);
/* Neue eigene Liste (nur bei LBU_EDIT): 1 = uebernommen (gesendet, user.cfg geschrieben). */
int loc_botui_set(const lbr_roster *r);
