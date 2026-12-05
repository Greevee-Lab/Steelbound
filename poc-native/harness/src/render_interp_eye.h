#pragma once
/* render_interp_eye.h - W448 LOC-CHAFF-LOOK (GitHub #83): reine Regel ohne D3D/Spielspeicher, genutzt von
 * render_interp.c (ip_pair) und geprueft von render_selftest (Fall EYE448).
 *
 * Befund: Beim Chaff wirft der VT Huelsen (gleiches Netz, n = 66, je Instanz eine Matrix) dicht an der Kamera vorbei.
 * ip_plausible liess den Matrix-Lerp eines solchen Draws zu, wenn alle 4 Bezugs-Vertices in beiden Ticks hinter der
 * Kamera lagen ("unsichtbar"). Die Bezuege sind aber nur 4 von 66 Vertices; die Huelse schneidet die Augenebene bzw.
 * die Instanz-Zuordnung wechselt zwischen zwei Huelsen. Im Zwischenbild entstanden grosse, harte graue/weisse
 * Vierecke ueber der Sicht (nur mit Zwischenbildern, nie im Tick-Bild).
 * Regel: Netz (> 8 Vertices) mit allen Bezuegen in beiden Ticks hinter der Kamera -> exakt aus Tick N. Liegt es
 * wirklich ganz hinter der Kamera, ist exakt genauso unsichtbar wie gelerpt (kein Bildunterschied); sonst ist exakt
 * der sichere Weg (wie bei "reject").
 * W722 (#212, nach dem Merge von W721): die Regel ist die STICHPROBEN-Regel - sie gilt, wenn die 4 Bezuege nur ein Teil der
 * Vertices sind (n > 4, bis W722 n > 8; beide Lerp-Arten: Matrix-Lerp und Vertex-Lerp neuer Eingangsdaten). Bei n <= 4 sind
 * die Bezuege ALLE Vertices; dann entscheidet allein die Bahn-Regel W721 (icm_lerp_reveals, KONZEPT_KAMERA_MODELL Abschnitt 29/30.4):
 * fuehrt die Bahn des Zwischenbilds einen Vertex vor die Nahebene, den beide Ticks dahinter zeigen, lerpt der Draw im
 * Kameraraum - der VS lerpt Clip-Lagen (render_vshgen.c: c0 + t (c1 - c0)), die Bahn ist dann linear und bleibt dahinter.
 * Das deckt die am Auge festen Dreiecke von #212 ab (w -0,03 in beiden Ticks, im Zwischenbild +0,23 bzw. Vertex-Lerp +8 748)
 * - eine Regel, keine zweite Pruefung derselben Sache. */

static __inline void ip_eye_clip(const float p[4], const float m[16], float c[4])
{
    int j;
    for (j = 0; j < 4; j++) {
        c[j] = p[0] * m[0 * 4 + j] + p[1] * m[1 * 4 + j] + p[2] * m[2 * 4 + j] + p[3] * m[3 * 4 + j];
    }
}

/* Regel auf den Clip-w der 4 Bezuege (wa: Tick N-1, wb: Tick N). W722: der Abgleich im Swap-Pfad nimmt die beim Aufzeichnen
 * schon gerechneten w (ip_op_t.rn[q][2], dieselbe float-Rechnung wie ip_eye_clip) - keine Matrixrechnung je Paar. */
static __inline int ip_eye_blind_w(const float wa[4], unsigned na, const float wb[4], unsigned nb)
{
    int q;
    if (na != nb || nb <= 4u) { return 0; } /* n <= 4: Bezuege = alle Vertices -> Bahn-Regel W721 (ip_eye_lerp) */
    for (q = 0; q < 4; q++) {
        if (!(wa[q] < -1e-6f && wb[q] < -1e-6f)) { return 0; }
    }
    return 1;
}
/* 1 = exakt zeichnen (alle 4 Bezuege in beiden Ticks hinter der Kamera, gleiche Vertexzahl > 4 - die Bezuege sind eine Stichprobe). */
static __inline int ip_eye_blind(const float pa[4][4], const float ma[16], unsigned na,
                                 const float pb[4][4], const float mb[16], unsigned nb)
{
    float wa[4], wb[4];
    int q;
    for (q = 0; q < 4; q++) {
        float c0[4], c1[4];
        ip_eye_clip(pa[q], ma, c0);
        ip_eye_clip(pb[q], mb, c1);
        wa[q] = c0[3]; wb[q] = c1[3];
    }
    return ip_eye_blind_w(wa, na, wb, nb);
}
