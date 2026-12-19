/* loc_netmenu.h - W860 ISSUE-260: CONNECTION TYPE zeigt nur den passenden Netzweg (Nutzerwunsch 12.12., GitHub #260).
 *
 * Spielcode (LoC-XBE, W860): Bildschirm CONNECTION TYPE = FUN_000EDA90 (Szene 5, Titel 0x15F). Zustand 0 baut das Menue
 * mit FUN_000E2870(0, 0x278B4C, 3) aus der Tabelle 0x278B4C = { Text-Id, Hilfe-Id } je Zeile:
 *   0x160 "Xbox Live" / 0x165, 0x161 "System Link Play" / 0x166, 0x162 "LOAD REPLAY" / 0x169.
 * FUN_000E2870 kopiert die Ids sofort in das Menueobjekt ([0x6DD3D4], Zeile = 0x18 Byte ab +0x10, Id +4, Zahl +0xC14,
 * Cursor +0xC1C). Danach waehlt das Spiel den Cursor per Id (FUN_000E2240: Id nicht gefunden -> Cursor bleibt 0,
 * FUN_000E13B0 rueckt auf die erste waehlbare Zeile) und wertet die Auswahl per Id aus (Zustand 3: [S+0x14] =
 * FUN_000E1B40(2) -> 0x160 -> Szene 2 / Verbindungsart 0, 0x161 -> 2, 0x162 -> 6). Jedes Bild setzt bzw. loescht
 * Zustand 2 das Sperr-Bit 1 der Zeile 0x161 (FUN_000E1350, Netzkabel FUN_00119610) - fehlt die Zeile, tut das nichts.
 * Die Lage einer Zeile haengt am Index (FUN_000E1FA0: y = (i - Scroll) * 0x1C + oben); Flag 8 (nicht zeichnen) bzw.
 * 1 (gesperrt, Navigation ueberspringt) liessen eine Luecke.
 *
 * Darum baut der Patch das Menue aus einer eigenen Tabelle ohne die ausgeblendete Zeile (2 statt 3 Zeilen, keine
 * Luecke): @0xEDACA "push 3; push 0x278B4C" (7 Byte) -> "push 2; push <Tabelle>". Nur diese Stelle, nur dieses Menue;
 * kein anderer Index verschiebt sich, weil das Spiel hier nur Ids auswertet. Lockstep und Spielzustand unberuehrt.
 *
 * Modus (Launcher-Verbindung, Schalter loc_menu_net_filter, Standard 1; 0 = Original mit allen drei Zeilen):
 *   - online ueber steelnet mit Xbox Live (loc_live=1): System Link Play ausblenden (auch im Menue-Widget),
 *   - LAN-Modus (loc_lan=1): Xbox Live ausblenden,
 *   - Solo (LAN + loc_solo_start) und alles andere (offline, online ohne Gamertag = nur System Link): unveraendert.
 * Rein (ohne Spiel), auch fuer den Selbsttest. */
#ifndef LOC_NETMENU_H
#define LOC_NETMENU_H

#include <stdint.h>
#include <string.h>

#define LNM_PATCH_VA 0xEDACAu  /* FUN_000EDA90 Zustand 0: push 3; push 0x278B4C; push 0; call FUN_000E2870 */
#define LNM_TAB_VA 0x278B4Cu   /* Originaltabelle { Text-Id, Hilfe-Id } x 3 */
#define LNM_ROWS 3
#define LNM_TID_LIVE 0x160
#define LNM_TID_SL 0x161
#define LNM_TID_REPLAY 0x162

#define LNM_ALL 0    /* Original: Xbox Live, System Link Play, LOAD REPLAY */
#define LNM_ONLINE 1 /* steelnet mit Xbox Live: ohne System Link Play */
#define LNM_LAN 2    /* LAN: ohne Xbox Live */

static const uint8_t k_lnm_orig[7] = { 0x6A, 0x03, 0x68, 0x4C, 0x8B, 0x27, 0x00 }; /* push 3; push 0x278B4C */
static const uint16_t k_lnm_tab_orig[2 * LNM_ROWS] = { 0x160, 0x165, 0x161, 0x166, 0x162, 0x169 };

/* Modus aus den Schaltern (filter = loc_menu_net_filter, boot = loc_boot). LAN gewinnt (der Launcher setzt nie beides). */
static __inline int lnm_mode(int filter, int boot, int live, int lan, int solo)
{
    if (!filter || !boot) return LNM_ALL;
    if (lan) return solo ? LNM_ALL : LNM_LAN;
    return live ? LNM_ONLINE : LNM_ALL;
}

/* ausgeblendete Text-Id des Modus, -1 = keine */
static __inline int lnm_hidden_tid(int mode)
{
    return mode == LNM_ONLINE ? LNM_TID_SL : mode == LNM_LAN ? LNM_TID_LIVE : -1;
}

/* Zeilenzahl von CONNECTION TYPE im Modus (fuer die Seitenerkennung des Widgets) */
static __inline int lnm_rows(int mode)
{
    return lnm_hidden_tid(mode) < 0 ? LNM_ROWS : LNM_ROWS - 1;
}

/* Tabelle des Modus aus der Originaltabelle (Reihenfolge bleibt, nur die ausgeblendete Zeile faellt weg) -> Zeilen */
static __inline int lnm_build(int mode, const uint16_t orig[2 * LNM_ROWS], uint16_t out[2 * LNM_ROWS])
{
    int i, n = 0, hide = lnm_hidden_tid(mode);
    memset(out, 0, 2 * LNM_ROWS * sizeof(uint16_t));
    for (i = 0; i < LNM_ROWS; i++) {
        if ((int)orig[2 * i] == hide) continue;
        out[2 * n] = orig[2 * i];
        out[2 * n + 1] = orig[2 * i + 1];
        n++;
    }
    return n;
}

/* Patch-Bytes "push n; push tab" (gleich lang wie das Original) */
static __inline void lnm_patch_bytes(int n, uint32_t tab_va, uint8_t out[7])
{
    out[0] = 0x6A;
    out[1] = (uint8_t)n;
    out[2] = 0x68;
    memcpy(out + 3, &tab_va, 4);
}

/* Laufzeit (loc_boot.c): Modus nach loc_netmenu_install, LNM_ALL ohne Patch */
int loc_netmenu_mode(void);

#endif
