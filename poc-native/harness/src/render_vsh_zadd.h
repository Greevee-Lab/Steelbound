/* render_vsh_zadd.h - W563 LOC-LIGHTS (GitHub #147): z-Versatz der P2-Erkennung (rein, ohne Windows/D3D).
 *
 * VSH2D (W38) erkennt P2-Programme (oPos = DP4(v0, cE..cE+3) + Viewport-Tail) auch mit z ueber ein Temp:
 * 'DP4 R#.z, v0, cE+2' und danach 'ADD oPos.z, R#.zzzz, cK.zzzz' (zadd). Line of Contact zeichnet seine
 * Effekt-Sprites (Cockpit-Lampen Kollision vorne/links/rechts und BLNC, FUN_0006F410 -> FUN_000827F0) mit
 * 'ADD oPos.z, R0.zzzz, c[38].xxxx' - dieselbe Rechnung, nur mit der x-Komponente der Konstanten. Die alte
 * Pruefung kannte nur zzzz: Programm unbekannt (kind 0), die Quad-Ecken (+-8/+-4) galten als Bildschirmpixel,
 * alle Effekt-Sprites landeten in der Bildecke oben links (W340-Zensus "kleine Lampe oben links").
 *
 * vsh_zadd_comp(swz, ext): Komponente (0..3) der Konstanten, die auf oPos.z addiert wird, oder -1 (nicht
 * unterstuetzt -> alter Pfad). zzzz (0xAA) wie bisher immer; xxxx/yyyy/wwww (0x00/0x55/0xFF) nur mit ext
 * (LoC-Profil und loc_fx_zadd), damit SB bitgleich bleibt. */
#ifndef RENDER_VSH_ZADD_H
#define RENDER_VSH_ZADD_H

static __inline int vsh_zadd_comp(unsigned swz, int ext)
{
    if (swz == 0xAAu) { return 2; }
    if (!ext) { return -1; }
    if (swz == 0x00u) { return 0; }
    if (swz == 0x55u) { return 1; }
    if (swz == 0xFFu) { return 3; }
    return -1;
}

/* Wert, der auf oPos.z addiert wird: Komponente comp der Konstanten c (comp 0..3, sonst c.z wie bisher). */
static __inline float vsh_zadd_value(const float c[4], int comp)
{
    return (comp >= 0 && comp <= 3) ? c[comp] : c[2];
}

#endif
