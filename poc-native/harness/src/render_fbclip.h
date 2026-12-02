/* render_fbclip.h - W657 FIX(ISSUE191) rhw_fbclip: Clip-Rechteck fuer 2D-Draws (RHW) am Xbox-Framebuffer.
 *
 * Die Xbox zeichnet 2D (Pixel des 640x480-Framebuffers, LoC 720x480) nur innerhalb ihres Framebuffers; was das
 * Spiel ausserhalb ablegt (Waffenmenue 0x25: die naechste Waffe der Laufliste bei x < 0), ist im Original nie
 * sichtbar. Der Client bildet den Framebuffer per 2D-MVP in die 4:3-Box ab (ASPECT W18); ohne Clip landen solche
 * Teile im Hor+-Rand bzw. in den Balken. Reine Rechnung (render_im.c + render_selftest.c):
 *   mnx..mxy = Ausdehnung der Draw-Vertices in Framebuffer-Pixeln, vw x vh = Framebuffer,
 *   mvp = fertige 2D-Matrix (row-vector, affin: ndc = x*m0 + y*m4 + m12 | x*m1 + y*m5 + m13).
 * Rueckgabe 1 = Clip noetig, rc = Scissor (links, oben, rechts, unten) in BB-Pixeln = Bild des Framebuffers,
 * auf den BB gekappt. 0 = kein Clip: Draw liegt ganz im Framebuffer, oder dessen Bild fuellt den BB (4:3-Ausgabe,
 * LoC-Vollbreite W465) - dann bleibt jeder Zustand unberuehrt (bitgleich). */
#ifndef RENDER_FBCLIP_H
#define RENDER_FBCLIP_H

static int sb_fbclip_calc(const float *mvp, float mnx, float mxx, float mny, float mxy, float vw, float vh,
                          unsigned bb_w, unsigned bb_h, long rc[4])
{
    float x0, x1, y0, y1, t;
    if (vw <= 0.0f || vh <= 0.0f || !bb_w || !bb_h) { return 0; }
    if (mnx >= 0.0f && mxx <= vw && mny >= 0.0f && mxy <= vh) { return 0; }
    x0 = mvp[12];
    x1 = vw * mvp[0] + vh * mvp[4] + mvp[12];
    y0 = mvp[13];
    y1 = vw * mvp[1] + vh * mvp[5] + mvp[13];
    x0 = (x0 + 1.0f) * 0.5f * (float)bb_w;
    x1 = (x1 + 1.0f) * 0.5f * (float)bb_w;
    y0 = (1.0f - y0) * 0.5f * (float)bb_h;
    y1 = (1.0f - y1) * 0.5f * (float)bb_h;
    if (x1 < x0) { t = x0; x0 = x1; x1 = t; }
    if (y1 < y0) { t = y0; y0 = y1; y1 = t; }
    if (x0 < 0.0f) { x0 = 0.0f; }
    if (y0 < 0.0f) { y0 = 0.0f; }
    if (x1 > (float)bb_w) { x1 = (float)bb_w; }
    if (y1 > (float)bb_h) { y1 = (float)bb_h; }
    rc[0] = (long)(x0 + 0.5f);
    rc[1] = (long)(y0 + 0.5f);
    rc[2] = (long)(x1 + 0.5f);
    rc[3] = (long)(y1 + 0.5f);
    if (rc[0] <= 0 && rc[1] <= 0 && rc[2] >= (long)bb_w && rc[3] >= (long)bb_h) { return 0; }
    return 1;
}

#endif
