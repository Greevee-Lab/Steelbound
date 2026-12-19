/* loc_botui.h - W668 BOT-NEXT: Bot-Overlay im Spiel (Modell; Zeichnen/Tasten in sb_overlay.c).
 * Bots sind ein Host-Werkzeug in System-Link-Lobbys (offline/LAN und System Link ueber steelnet) und (W836 KAMP-K30) in
 * Xbox-Live-Sitzungen des Hosts; in der Kampagne gehoert die Liste der Kampagne (Auffuellen, Bot-Plan): nur Anzeige. Bearbeiten nur als Host bzw. offline und nur in der Lobby vor dem Missionsstart;
 * Beitretende sehen die Liste des Hosts (SBBT, loc_rulenet.c). Aenderungen gehen sofort an alle (Regelkanal) und als
 * letzte Liste nach user.cfg (loc_bots_roster, Launcher-Schnellstart liest sie). */
#pragma once
#include "loc_botroster.h"

/* LBU_NOCORE (W689): System Link, aber ohne Bot-Kern (loc_bot_install nicht wirksam, z. B. Byte-Mismatch) - Grund sichtbar machen */
/* LBU_CAMP (W836): Lobby mit Mindestgroesse (Kampagne) - die Liste stellt die Kampagne, das Overlay zeigt sie nur */
enum { LBU_EDIT = 0, LBU_NOLOC, LBU_NOSYSLINK, LBU_JOIN, LBU_MISSION, LBU_NOCORE, LBU_CAMP };

/* W864 LOC-ONLINE-BOTS (rein, Selbsttest loc_net_selftest W864): Status aus Bot-Kern (core), Bot-Sitzung (botnet), Rolle
 * (LBR_ROLE_*), Mission, Sitzungsart (LBR_SESS_*) und Auffuellen (fill_min). Bearbeiten nur Host/offline in der Lobby einer
 * System-Link- oder Xbox-Live-Free-Play-Sitzung ohne Auffuellen; Kampagne immer nur Anzeige (LBU_CAMP), auch ohne
 * Auffuellen - kein Weg am Bot-Plan des Servers vorbei. */
static __inline int loc_botui_rule(int core, int botnet, int role, int mission, int kind, int fill_min)
{
    if (!core) return botnet ? LBU_NOCORE : LBU_NOSYSLINK;
    if (kind == LBR_SESS_NONE) return LBU_NOSYSLINK;
    if (role == LBR_ROLE_JOIN) return LBU_JOIN;
    if (mission) return LBU_MISSION;
    if (!lbr_manual_ok(kind, fill_min)) return LBU_CAMP;
    return LBU_EDIT;
}
/* W864: Kennung im Kopf des Bot-Panels nach Sitzungsart ("SYSTEM LINK", "XBOX LIVE", "CAMPAIGN"). */
static __inline const char *loc_botui_tag_key_for(int kind)
{
    return kind == LBR_SESS_LIVEFREE ? "ovl.bt_tag_live" : kind == LBR_SESS_CAMPAIGN ? "ovl.bt_tag_camp" : "ovl.bt_tag";
}
const char *loc_botui_tag_key(void);

/* 1 = Eintrag "Bots" im ESC-Menue zeigen (LoC, System-Link-Lobby oder -Mission; W689: auch ohne Bot-Kern, dann mit
 * Grund LBU_NOCORE). Jeder Thread. */
int loc_botui_avail(void);
/* LBU_*: warum (nicht) bearbeitbar. */
int loc_botui_status(void);
/* Sprachschluessel zum Status (Info-Zeile). */
const char *loc_botui_status_key(int st);
/* Liste des Matches (Lobby: laufend, Mission: fest); *src = LBR_SRC_*. */
void loc_botui_get(lbr_roster *r, int *src);
/* W715: eigene Sicht fuer das Bot-Panel: *flip = 1, wenn man nicht auf der Seite des Hosts steht (Gast), *br = Battle Royal. */
void loc_botui_view(int *flip, int *br);
/* Neue eigene Liste (nur bei LBU_EDIT): 1 = uebernommen (gesendet, user.cfg geschrieben). */
int loc_botui_set(const lbr_roster *r);
