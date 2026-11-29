/* loc_postscene.h - W509 DEBRIEF-BLOOM: Szene der LoC-Endbild-Nachbearbeitung (render_shfx.c) - reine Regel (ohne
 * D3D, ohne Speicherzugriff), Selbsttest render_selftest Fall POSTSCENE.
 *
 * Befund (Capstone, LoC-VAs, nur gelesen; Laeufe W509 E0/O0): Die Lockstep-Aktiv-Maske [0x306830] und damit
 * loc_mouse_mission() bleiben nach TIME UP bis ins DEBRIEFING (und darueber hinaus, W375) gesetzt. Bis W509 galt das
 * Debriefing deshalb als Cockpit-Mission (Szene 1): Mit Enhanced/Enhanced Vivid liefen Cockpit-Leuchten/-Abstrahlung,
 * Abdunklung und das bildbasierte Blitzlicht (fx_light_cockpit, W465) auf den 2D-Seiten. Das Blitzlicht sucht warme,
 * helle, lokale Anstiege im Fensterbereich - ein Seitenwechsel mit gelben Tabellenlinien und Texten loest es aus:
 * das Bild blitzt hell auf.
 *
 * Missionsende im Spiel: FUN_00029C60(Art, Bilder) setzt [0x3068E0] = 1, [0x306C10] = Bilder (Abblende),
 * [0x306FC8] = Art. Die Missionsschleife FUN_0002F100 zaehlt [0x3068E0] je Bild hoch und endet, sobald der Wert
 * [0x306C10] erreicht (danach Auftrag 2 an den Render-Thread, kein Missionsbild mehr). Der Missionsstart
 * (0x4ADCE) setzt [0x3068E0] wieder auf 0. Also: [0x3068E0] != 0 und >= [0x306C10] = Missionsschleife beendet
 * (Ergebnis, DEBRIEFING, folgende Menues) -> keine Cockpit-Nachbearbeitung. Waehrend der Abblende (Zaehler laeuft)
 * bleibt das Missionsbild mit Nachbearbeitung wie bisher.
 *
 * W581 LOC-MENU-BLOOM (Nutzerbefund 28.11.): Ein Missionsende OHNE Abblende - FUN_00029C60(Art, 0), z. B. Abmelden/
 * Herausnehmen ueber FUN_0001C400 (Art 7..10), Verbindungsfehler 0x2CFA0 (Art 9), TEST tend - setzt Zaehler 1 und
 * Laenge 0; die Missionsschleife klemmt den Zaehler auf die Laenge (0x2F320: min(Zaehler + 1, Laenge)) und endet mit
 * Zaehler 0 / Laenge 0 - derselbe Stand wie waehrend der laufenden Mission. Bis W581 galt danach jede Seite (Ergebnis,
 * DEBRIEFING, neue SESSION-Lobby, bis zur naechsten Mission) als Cockpit-Mission: mit Enhanced lagen Leuchten,
 * Abstrahlung, Abdunklung, Farbabstimmung und Blitzlicht auf den Menues ("ueberstrahlt nach der ersten Mission").
 * Unterscheidung ueber die Art des Endes [0x306FC8]: der Missionsstart (FUN_0004A220 @0x4A717) setzt sie auf 0,
 * FUN_00029C60 auf die Art (immer != 0), die Nachbereitung (0x2C50D..0x2C53F) auf 7/9/11. Weitere Schreiber gibt es
 * nicht (Capstone auf loc.xbe, nur gelesen). */
#ifndef LOC_POSTSCENE_H
#define LOC_POSTSCENE_H

#define LPS_END_CTR 0x3068E0u  /* Missionsende-Zaehler (0 = Mission laeuft) */
#define LPS_END_LEN 0x306C10u  /* Laenge der Abblende in Missionsbildern */
#define LPS_END_KIND 0x306FC8u /* W581: Art des Missionsendes (0 = Mission laeuft) */

/* 1 = Missionsschleife beendet: Zaehler bzw. Art gesetzt (W581: Ende ohne Abblende laesst den Zaehler auf 0) und der
 * Zaehler hat die Laenge erreicht. Waehrend der Abblende (Zaehler < Laenge) bleibt das Missionsbild. */
static __inline int lps_mission_over(unsigned end_ctr, unsigned end_len, unsigned end_kind)
{
    return (end_ctr != 0u || end_kind != 0u) && end_ctr >= end_len;
}

/* Szene: 1 = Cockpit-Mission, 2 = Replay/Aussenkamera/Demo, 0 = sonst (Menues, Lobby, Karte, Debriefing).
 * mission = loc_mouse_mission() (Lockstep aktiv, eigener VT, nicht Karte), replay = [0x306BA8]. Ohne Lockstep-
 * Mission bleibt die bisherige Regel (Replay-Viewer/Demo unveraendert). */
static __inline int lps_scene(int mission, unsigned end_ctr, unsigned end_len, unsigned end_kind, unsigned replay)
{
    if (mission) { return lps_mission_over(end_ctr, end_len, end_kind) ? 0 : 1; }
    return replay ? 2 : 0;
}

#endif
