/* loc_solo.h - W555 SOLO-MODE (GitHub #144): System-Link-Spiel allein starten ("Solo practice"), nur LoC, nur
 * System Link, nur offline (kein Treffpunkt), nur mit loc_solo_start=1. W711: Bots zaehlen bei BEGIN und im
 * Lobby-Abbruch als Teilnehmer (jede System-Link-Lobby). Entscheidungskern: loc_solo_rule.h, Befund: LOC_BOOT §105. */
#ifndef LOC_SOLO_H
#define LOC_SOLO_H

/* aus loc_boot.c (LoC-Profil, nach loc_net_install): Eingriffe BEGIN-Pruefung (0xFC54D, 0xFC57E) und Missionsende
 * (FUN_00029C60). Solo nur mit loc_solo_start offline (ohne Treffpunkt/Xbox-Live-HLE). W711: BEGIN-Pruefung und
 * Lobby-Abbruch auch, sobald Bots moeglich sind (Bot-Kern, loc_bot_session) - Bots mit Platz zaehlen als Teilnehmer. */
void loc_solo_install(void);

/* je Bild (loc_render.c): Lobby-Zustand beobachten (Solo-Session endet mit neuer Session bzw. Beitritt) */
void loc_solo_frame(unsigned f);

/* 1 = Solo-Session scharf (Host hat allein BEGIN gedrueckt; bis zur naechsten Session). Fuer Overlays (NET "solo"). */
int loc_solo_active(void);

/* 1 = Host allein in der Lobby SESSION (bzw. Start-Rueckfrage) mit Solo-Modus: NET-Panel zeigt den Solo-Hinweis */
int loc_solo_lobby_hint(void);

/* W851 KAMP-LOBBY: Mindestzahl je Seite fuer BEGIN (lsolo_begin_min), aufgerufen aus dem Eingriff @0xFC538 (loc_boot.c,
 * nur loc_live): campaign = Ergebnis von FUN_000DE2F0 (1 = Kampagne). Spiel-Thread. */
int __cdecl loc_solo_begin_min(int campaign);

#endif
