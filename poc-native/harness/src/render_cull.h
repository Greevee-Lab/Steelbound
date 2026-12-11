/* render_cull.h - FIX(W747 #230) loc_cull: Rueckseiten-Culling wie das Spiel (LoC).
 *
 * Befund (BERICHT_M2 W747): Das Spiel zeichnet die Welt mit D3DCULL_CW (0x900). Unser Renderer zeichnete bisher alle
 * Dreiecke beidseitig (CULL_NONE, "kein Winding-Raten bei aufgeklappten Strips"). Zaeune, Gittermasten und andere
 * duenne Teile sind als zwei deckungsgleiche Flaechen mit entgegengesetzter Umlaufrichtung (und Normale) gebaut; die
 * NV2A verwirft die abgewandte, wir zeichneten beide mit gleicher Tiefe -> je nach Rundung gewinnt mal die beleuchtete,
 * mal die abgewandte Seite: Licht "blinkt" bei kleinster Kamerabewegung, auch in reinen Spielbildern (20 FPS).
 *
 * Regel: 3D-Dreiecke (Liste, Strip, Faecher, Viereck-Liste, Polygon) mit der CullMode des Spiels; Strips behalten beim
 * Aufklappen die Umlaufrichtung (ungerade Dreiecke 1-0-2, wie die Hardware). Xbox D3DCULL_CW = GL_CW (0x900) verwirft
 * im Bild im Uhrzeigersinn umlaufende Dreiecke = D3D11 CULL_FRONT (FrontCounterClockwise = FALSE), D3DCULL_CCW
 * (0x901) = CULL_BACK. Vorvertransformierte 2D-Draws (RHW), Linien, Punkte und Viereck-Strips (Aufklappen weicht vom
 * Viereck ab) bleiben ohne Culling. Reine Funktionen (render_selftest CULL747). */
#ifndef RENDER_CULL_H
#define RENDER_CULL_H

#define SB_XCULL_CW  0x900u
#define SB_XCULL_CCW 0x901u

/* D3D11_CULL_MODE fuer die Xbox-CullMode: 1 = NONE, 2 = FRONT, 3 = BACK (Werte wie D3D11). */
static __inline int sb_cull_mode_d3d11(unsigned xcull)
{
    if (xcull == SB_XCULL_CW) { return 2; }
    if (xcull == SB_XCULL_CCW) { return 3; }
    return 1;
}

/* Gilt die Regel fuer diesen Draw? loc/on = LoC-Profil und Schalter, prim = Xbox-Primitiv, threed = 3D-Draw. */
static __inline int sb_cull_applies(int loc, int on, unsigned prim, int threed)
{
    if (!loc || !on || !threed) { return 0; }
    return prim == 5u || prim == 6u || prim == 7u || prim == 8u || prim == 10u;
}

/* Quell-Vertex der Ecke j (0..2) von Dreieck t eines aufgeklappten Strips; wind = Umlaufrichtung behalten. */
static __inline unsigned sb_strip_src(unsigned t, unsigned j, int wind)
{
    return t + ((wind && (t & 1u) && j < 2u) ? 1u - j : j);
}

#endif
