/* loc_solo_rule.h - W555 SOLO-MODE (GitHub #144): reiner Entscheidungskern des Solo-Modus (keine Spielzugriffe,
 * kein Log). Genutzt von loc_solo.c (Spiel) und tests/loc_net_selftest.c. Befund und Adressen: LOC_BOOT §105.
 *
 * BEGIN (Menue FUN_000FC4B0, Punkt 0x43C): Das Original verlangt im System Link je Seite >= 1 Spieler (Kampagne 3),
 * im Modus [0x306B1C] == 1 insgesamt >= 2. Solo erlaubt BEGIN allein, wenn
 *   Schalter loc_solo_start an, System Link (Byte [0x72799C] == 2), kein Treffpunkt (offline: LAN-Modus oder ohne
 *   steelnet), keine Xbox-Live-HLE, und genau 1 Teilnehmer (nur der Host selbst).
 *
 * Missionsende (FUN_00029C60(Code, Verz.), erster Aufruf gewinnt): Die Pruefungen je Spieltakt in FUN_0002E3D0
 * (Aufrufe 0x2C09D .. 0x2C44x) beenden die Mission sofort, wenn kein anderer Spieler da ist (9 bzw. 1/2), eine Seite
 * leer ist ([0x306770]/[0x306774] == 0), eine Seite ausgeloescht ist (3/4), keine Punkte hat (1/2/5) oder 61 s
 * niemand auf ihr lebt (1/2/5). Codes: 1 = Seite 0 gewinnt, 2 = Seite 1 gewinnt, 3 = Seite 1 aus (Seite 0 gewinnt),
 * 4 = Seite 0 aus (Seite 1 gewinnt), 5 = unentschieden, 6 = Zeitende, 9 = alle Gegner weg.
 * Solo: Enden, die ein Sieg der eigenen Seite gegen die leere Gegenseite waeren (und 9), werden unterdrueckt; Zeitende,
 * eigene Niederlage und Unentschieden bleiben. Im Modus 1 bleibt nur das Zeitende. Andere Aufrufer (Abmelden,
 * Verbindungsende, ...) bleiben unberuehrt. */
#ifndef LOC_SOLO_RULE_H
#define LOC_SOLO_RULE_H

#include <stdint.h>

#define LSOLO_MODE_SYSLINK 2u          /* [0x72799C]: 0 Kampagne, 1 Live Free Mission, 2 System Link */
#define LSOLO_END_TIMEUP 6u
#define LSOLO_END_ALONE 9u
#define LSOLO_RET_LO 0x2C0A2u          /* Ruecksprung des ersten Aufrufs (Zeitende) in FUN_0002E3D0 */
#define LSOLO_RET_HI 0x2C460u          /* hinter dem letzten Aufruf (0x2C44x) */

/* W834: Solo-Session moeglich (Schalter an, kein Treffpunkt, keine Xbox-Live-HLE) - eine Regel fuer die Spiel-Eingriffe
 * (loc_solo.c) und die Netzbindung (loc_net.c -> loctun_cfg.lan_solo: nur Loopback, llan_loopback_only). */
static __inline int lsolo_session(int sw_on, int has_lobby, int is_live)
{
    return sw_on && !has_lobby && !is_live;
}

/* 1 = BEGIN im Solo-Fall freigeben (Eingaben siehe oben) */
static __inline int lsolo_begin_ok(int sw_on, unsigned mode_byte, int has_lobby, int is_live, int participants)
{
    return lsolo_session(sw_on, has_lobby, is_live) && mode_byte == LSOLO_MODE_SYSLINK && participants == 1;
}

/* W711 BOT-UX: Bots zaehlen als Teilnehmer ihrer Seite (eine Regel fuer BEGIN und Lobby-Abbruch, offline/LAN und System
 * Link ueber steelnet, allein oder mit Menschen). Gezaehlt werden nur Bots, die beim Missionsstart einen Platz bekaemen
 * (loc_bot_seats). BEGIN: Gegenseite = Originalwert + Bots der Gegenseite (Modus != 1), alle = Originalwert + alle Bots
 * (Modus 1). Nur in einer Bot-Sitzung (bot_session = loc_bot_session: System Link, W836 auch Xbox-Live-Sitzung -
 * Kampagne/Live Free Mission). */
static __inline int lsolo_count_bots(int bot_session, int orig, int bots)
{
    if (!bot_session || bots <= 0) return orig;
    return orig + bots;
}

/* W851 KAMP-LOBBY: Mindestzahl VTs je Seite fuer BEGIN (FUN_000FC4B0 @0xFC538, Register esi; Modus != 1 verlangt
 * eigene Seite >= esi und Gegenseite >= esi). Original: Kampagne (FUN_000DE2F0: [[0x278850]+0x14] == 0) 3, sonst 1.
 * W492 Beta: loc_camp_min_side 1..3 ersetzt das (ohne Schluessel 1, -1 = Original). W851 (Nutzer 12.12.): Fuellt der
 * Host die Lobby mit Bots auf (fill_min > 0, loc_rule_bots_fill bei vorhandenem Bot-Kern; Standard nur Kampagne), gilt
 * fill_min je Seite - Bots mit Platz zaehlen auf BEIDEN Seiten mit (BEGIN-Zaehler 0xFC544/0xFC54D), die Regel ist also
 * erfuellt, sobald aufgefuellt ist, und verhindert leere Seiten. System Link bleibt immer bei der bisherigen Regel. */
#define LSOLO_SIDE_CAP 5
static __inline int lsolo_begin_min(int campaign, unsigned mode_byte, int cfg_min, int fill_min)
{
    if (mode_byte != LSOLO_MODE_SYSLINK && fill_min >= 1 && fill_min <= LSOLO_SIDE_CAP) return fill_min;
    if (cfg_min >= 1 && cfg_min <= 3) return cfg_min;
    return campaign ? 3 : 1;
}

/* Nachbildung der BEGIN-Pruefung des Spiels (Modus != 1, 0xFC555..0xFC55C): 1 = BEGIN frei. own/other = Werte der
 * Zaehler (Menschen + Bots mit Platz je Seite, lsolo_count_bots). */
static __inline int lsolo_begin_pass(int min_side, int own, int other)
{
    return own >= min_side && other >= min_side;
}

/* W711: Lobby-Abbruch (0x51, Gegenseite leer bzw. Modus 1 < 2) entfaellt, solange Bots die Mindestzahl halten: Modus != 1
 * mindestens ein Bot auf der Gegenseite, Modus 1 mindestens ein Bot (der eigene Platz zaehlt immer). */
static __inline int lsolo_cancel_bots_hold(int bot_session, unsigned rule_mode, int bots_other, int bots_all)
{
    if (!bot_session) return 0;
    return rule_mode == 1u ? bots_all >= 1 : bots_other >= 1;
}

/* Genau ein Teilnehmer in der Mission, und das bin ich (Maske [0x306830], eigener Platz [0x3071B0]) */
static __inline int lsolo_alone(uint32_t mask, unsigned me)
{
    return me < 10u && mask == (1u << me);
}

/* 1 = Missionsende unterdruecken. armed = Solo-BEGIN dieser Session; ret = Ruecksprungadresse des Aufrufs von
 * FUN_00029C60; rule_mode = [0x306B1C]; team = eigene Seite (u16 [0x5C515C + me * 0xAE8]). */
static __inline int lsolo_end_suppress(int armed, unsigned mode_byte, uint32_t ret, unsigned code, unsigned rule_mode,
                              uint32_t mask, unsigned me, unsigned team)
{
    if (!armed || mode_byte != LSOLO_MODE_SYSLINK || !lsolo_alone(mask, me)) return 0;
    if (ret < LSOLO_RET_LO || ret >= LSOLO_RET_HI) return 0; /* nur die Pruefungen je Spieltakt */
    if (code == LSOLO_END_TIMEUP) return 0;
    if (rule_mode == 1u) return 1; /* Modus 1: "nur noch einer uebrig" ist allein immer wahr */
    if (code == LSOLO_END_ALONE) return 1;
    if (team == 0u) return code == 1u || code == 3u; /* Sieg Seite 0 */
    if (team == 1u) return code == 2u || code == 4u; /* Sieg Seite 1 */
    return 0;
}

#endif
