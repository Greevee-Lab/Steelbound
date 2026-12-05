#pragma once
/* render_p2eye.h - W708 SB-M23-LONG: Augenebene fuer vorab transformierte Stroeme (P2) im Renderziel.
 * Reine Regel ohne D3D/Spielspeicher, genutzt von render_im.c (P2-RT-Schwanz) und geprueft von render_selftest
 * (Fall P2EYE).
 *
 * Befund (W194/W224/W553/W708): Der CPU-Schwanz rechnet die Clip-Koordinaten des Spiel-Programms in RT-Pixel um und
 * teilte bisher sofort durch w (Strom w = 1). Liegt eine Ecke eines Dreiecks hinter der Augenebene (w <= 0), spiegelt
 * die Division sie auf die sichtbare Seite: das Dreieck wird zu einem langen, duennen Keil ueber das Bild gefaltet
 * (W194 additive Blitze, W553 LoC-Schattenpass, W708 helle Keile am Boden - Grundebene/Partikel um die Kamera).
 * Die NV2A (und D3D11) schneiden dagegen an w = 0, wenn die Koordinaten homogen beim Rasterizer ankommen.
 *
 * Regel (eine fuer alle Blendmodi und Ziele): hat ein Draw mindestens eine Ecke mit w <= 0, bleibt der ganze Draw
 * homogen (x' = x*sx + ox*w, y' = y*sy + oy*w, z, w) und der Rasterizer schneidet. Draws ganz vor der Kamera bleiben
 * bitgleich (vorzeitige Division mit vsh_rcc, w = 1). Vorher nur ONE+ONE (W194) und der LoC-Schattenpass (W553).
 * W742 (GitHub #166/#180): gilt seit W742 immer (render_im.c, Schalter eye_clip_all/loc_shadow_eyeclip stillgelegt).
 * Beleg LoC: halbtransparente Rauch-/Staub-/Muendungsfeuer-Sprites dicht am Auge (Hauptmonitor, Lock-On-Monitor) wurden
 * gefaltet - senkrechte Baender und schraege Keile ueber das halbe Bild, in jedem Spielbild, auch bei 20 FPS; Weglassen
 * genau dieser Draws (DIAG p2rt_skip=1) und die Regel beseitigen dieselben Bilder. */

/* Clip-w einer Ecke (Spaltenform wie render_im.c: m[3][k] = w-Zeile des Spiel-Programms). */
static __inline float p2eye_w(const float p[4], const float m[4][4])
{
    return p[0] * m[3][0] + p[1] * m[3][1] + p[2] * m[3][2] + p[3] * m[3][3];
}

/* 1 = mindestens eine Ecke an oder hinter der Augenebene (w <= 0) -> homogen weiterreichen.
 * pos: n Ecken im Abstand stride (Floats), je x, y, z, w. */
static __inline int p2eye_cross(const float *pos, unsigned stride, unsigned n, const float m[4][4])
{
    unsigned i;
    for (i = 0; i < n; i++) {
        if (p2eye_w(pos + (size_t)i * stride, m) <= 0.0f) { return 1; }
    }
    return 0;
}

/* Clip-Koordinate c (x, y, z, w) -> RT-Pixel. homog = 1: homogen (Rasterizer teilt und schneidet an w = 0);
 * homog = 0: vorzeitig geteilt mit rw = rcc(w) (Aufrufer, NV2A-Klemmung), w = 1. zon = 0: z = 0 (Viewport ohne
 * Tiefenbereich). */
static __inline void p2eye_tail(const float c[4], int homog, float rw, float scx, float scy, float ofx, float ofy,
                                int zon, float out[4])
{
    if (homog) {
        out[0] = c[0] * scx + ofx * c[3];
        out[1] = c[1] * scy + ofy * c[3];
        out[2] = zon ? c[2] : 0.0f;
        out[3] = c[3];
    } else {
        out[0] = c[0] * scx * rw + ofx;
        out[1] = c[1] * scy * rw + ofy;
        out[2] = zon ? (c[2] * rw) : 0.0f;
        out[3] = 1.0f;
    }
}
