/* render_bloomlag.h - W507 LOC-BLOOM-LAG (GitHub #107): Zeitverhalten des spieleigenen LoC-Bloom - reine
 * Regeln (ohne D3D, ohne Speicherzugriff), Selbsttest render_selftest Fall BLOOMLAG.
 *
 * Befund (Ghidra/Capstone, LoC-VAs, nur gelesen): FUN_00034270 (Hauptbild, Ziel 14x14) und FUN_00034680
 * (Lock-On-Kamera, 9x9) zeichnen je Spielbild (20 Hz) zuerst ein schwarzes Quad mit Alpha-Blend
 * SRCALPHA/INVSRCALPHA, Alpha = [0x307044] bzw. [0x3071A8] (Mission 0x14 = 20/255), danach additiv
 * (ONE/ONE) das Mittel von 4 gedrehten Abtastungen der 256^2-Glow-Textur:
 *     B(n) = B(n-1) * (1 - a) + G(n)
 * Ein laufender Mittelwert mit Zeitkonstante 1/a = 12,8 Bilder = 0,64 s; nach einem Blickwechsel vom Boden
 * zum Himmel steht der braune Bodenschein noch ~1 s im Bloom (nach 1 s 20 %, nach 2 s 4 %). Die
 * Komposition FUN_00034B00 addiert B auf das Hauptbild. Das ist Original-Verhalten (Xbox: gleicher Code,
 * gleicher 20-Hz-Takt, 8-Bit-Ziel); Enhanced/Vivid verstaerken B (bloom_strength 130/150 ueber der Schwelle
 * 20 % -> 1,6- bzw. 1,9-fach) und machen den Nachlauf deutlich sichtbar.
 *
 * Fix (nur Enhanced-Bloom, d. h. bloom_strength != 100 oder bloom_threshold > 0, Original unberuehrt):
 * k Abklingschritte je Bild in einem Draw:
 *     a' = 1 - (1 - a)^k          (Abkling-Quad: Ausgabe-Alpha im PS)
 *     c  = a' / a                 (additiver Draw: Ausgabe-RGB * c im PS)
 * Gleichgewicht G / a' * c = G / a bleibt exakt (gleiche Helligkeit des Bloom, gleiche Saettigung: wo
 * c*G > 1 klemmt, war G/a schon > 1/a' >= 1 und das Original ebenfalls gesaettigt), die Zeitkonstante
 * sinkt auf 1/(k*a) Bilder. Reine Darstellung: nur Bloom-Ziele, kein Spielzustand, kein Sync. */
#ifndef RENDER_BLOOMLAG_H
#define RENDER_BLOOMLAG_H

#include <math.h>
#include <string.h> /* W783: memcmp/memcpy (bloomlag_cam_step) */

#define BLOOMLAG_DECAY 1u  /* Abkling-Quad (SRCALPHA/INVSRCALPHA) in ein LoC-Bloom-Ziel */
#define BLOOMLAG_ADD 2u    /* additiver Draw (ONE/ONE) in ein LoC-Bloom-Ziel */
#define BLOOMLAG_KMAX 16

/* Klasse eines Draws: LoC, Ziel <= 32^2 (Bloom 14^2 / Kamera 9^2), Blend an; on/src/dst = PC-D3DBLEND
 * (2 ONE, 5 SRCALPHA, 6 INVSRCALPHA) wie sb_render_blend_state. */
static unsigned bloomlag_class(int loc, unsigned w, unsigned h, unsigned on, unsigned src, unsigned dst)
{
    if (!loc || !w || !h || w > 32u || h > 32u || !on) { return 0u; }
    if (src == 5u && dst == 6u) { return BLOOMLAG_DECAY; }
    if (src == 2u && dst == 2u) { return BLOOMLAG_ADD; }
    return 0u;
}

/* W620 R6: SB-Bloom (W112): Hauptmonitor 20^2 / FRONT VIEW 6^2, ein Draw SRCALPHA/INVSRCALPHA mit dem Alpha aus dem PS
 * (B = a X + (1 - a) B) - die Historie laeuft ueber den Alpha-Exponenten wie das LoC-Abkling-Quad. */
static unsigned bloomlag_class_sb(unsigned w, unsigned h, unsigned on, unsigned src, unsigned dst)
{
    return (w && h && w <= 32u && h <= 32u && on && src == 5u && dst == 6u) ? BLOOMLAG_DECAY : 0u;
}

/* Wirksamer Faktor k: 0/1 = aus; nur mit Enhanced-Bloom (Original-Bloom bleibt bitgleich). */
static int bloomlag_k(int loc, int fast, int bloom_pct, int bloom_thr)
{
    if (!loc || fast <= 1 || (bloom_pct == 100 && bloom_thr <= 0)) { return 1; }
    return fast > BLOOMLAG_KMAX ? BLOOMLAG_KMAX : fast;
}

/* a8 = Abklingwert des Spiels (Alpha 1..255). 0 (kein Abklingen) bzw. ungueltig -> 0.0 = Original lassen. */
static float bloomlag_a(unsigned a8)
{
    return (a8 >= 1u && a8 <= 255u) ? (float)a8 / 255.0f : 0.0f;
}

static float bloomlag_alpha(float a, int k)
{
    return 1.0f - powf(1.0f - a, (float)k);
}

static float bloomlag_comp(float a, int k)
{
    return a > 0.0f ? bloomlag_alpha(a, k) / a : 1.0f;
}

/* W620 CAM-W4 R6 (#157, KONZEPT_KAMERA_MODELL §4.2): Bildraum-Historie je gezeigtem Bild statt je Spieltakt.
 * Ein laufendes Mittel B = B (1 - a) + G (LoC: Abkling-Quad + additiv; SB: ein Lerp-Draw B = a X + (1 - a) B mit a aus
 * dem PS) macht im Spiel einen Schritt je Tick. Zwischenbilder fuehren es selbst weiter: je Bild ein Schritt ueber die
 * seit dem letzten gezeigten Bild vergangene Zeit s (in Ticks), mit dem Glow dieses Bilds:
 *     a'(s) = 1 - (1 - a)^(k s)   (Alpha-Exponent im PS: sfx2.x = k s)
 *     c(s)  = a'(s) / a            (additiver Draw: RGB * c, sfx2.y)
 * Gleichgewicht G / a fuer jedes s (gleiche Helligkeit), Zeitkonstante in Sekunden wie im Spiel (k = W507-Faktor).
 * Ohne Zwischenbilder (20/30 FPS) laeuft nur der Spielpfad: bitgleich. Die Historie liegt in 16 Bit (8-Bit-Ziele
 * blieben bei kleinen Schritten haengen: Abklingen < 0,5/255 je Bild; UNORM klemmt wie das Spielziel auf 0..1), das
 * Bild bekommt je Bild eine Kopie. */
#define BLOOMLAG_SPAN_MAX 2.0f /* mehr als 2 Ticks seit dem letzten Bild (Pause, Schnitt, Ruckler): neu aus dem Tick */

/* a'(ks) fuer ks >= 0 Abklingschritte, *c_out = a'/a; a ausserhalb (0, 1): 0 (nichts abklingen). */
static float bloomlag_step(float a, float ks, float *c_out)
{
    float al;
    if (!(a > 0.0f && a < 1.0f) || !(ks > 0.0f)) { *c_out = 0.0f; return 0.0f; }
    al = 1.0f - powf(1.0f - a, ks);
    *c_out = al / a;
    return al;
}

/* Zeit seit dem letzten gezeigten Bild in Ticks: Liste ser0 zur Phase t0 -> Liste ser zur Phase t (Liste N zur Phase t
 * = Zeit N - 1 + t, Serien zaehlen je Tick um 1). < 0 = neu beginnen (andere Folge, Luecke, zu lang); 0 = gleiches Bild
 * noch einmal (Historie bleibt). */
static float bloomlag_span(unsigned ser0, float t0, unsigned ser, float t)
{
    float d;
    if (ser == ser0) { d = t - t0; }
    else if (ser == ser0 + 1u) { d = 1.0f - t0 + t; }
    else { return -1.0f; }
    if (d < 0.0f) { d = 0.0f; }
    return d > BLOOMLAG_SPAN_MAX ? -1.0f : d;
}

/* W781 LOC-HALO-LAG (Nutzer 8.12.): Die Historie H liegt im Bildraum. Dreht die Kamera, bleibt ihr Inhalt (mittleres Alter
 * mit Enhanced ~2,6 Ticks) an der alten Bildstelle stehen: der farbige Schein zieht hinter Boden, Masten und VTs her. Vor dem
 * Abklingschritt eines Bilds wird H deshalb mit der Kameradrehung seit dem letzten gezeigten Bild umprojiziert (der Schein
 * haftet an der Welt, die zeitliche Glaettung bleibt). Bloom ist grob (14^2) und weit: Abbildung ueber Richtungen (Punkte im
 * Unendlichen, wie der Himmel R3) - nur die Drehung/Projektion der Kamera, ohne Verschiebung des Auges (Zeile 3 der Matrix).
 * V = Welt -> Clip (Zeilenvektor: clip_j = sum_i p_i V[4i + j]) des vorigen (Vp) und dieses Bilds (Vc). Mit A = 3x3 aus den
 * Zeilen 0..2 und den Spalten x, y, w gilt fuer eine Richtung d: (X w, Y w, w) = d A. Bildpunkt (X, Y) dieses Bilds -> (X, Y, 1)
 * Hm mit Hm = Ac^-1 Ap, Vorbild-Punkt = (q0 / q2, q1 / q2), gueltig fuer q2 > 0 (Richtung vor beiden Kameras).
 * h[9] zeilenweise: q_j = X h[j] + Y h[3 + j] + h[6 + j]. Rueckgabe 0 = nicht umprojizieren (Matrix singulaer, Richtung hinter
 * der Kamera an einer Bildecke oder Sprung > BLOOMLAG_RP_MAX in NDC: Schnitt/Neubeginn, Historie bleibt wie sie ist). */
#define BLOOMLAG_RP_MAX 1.0f /* groesster Weg einer Bildecke je Bild (NDC, 1 = halbe Bildbreite) */

static int bloomlag_inv3(double o[9], const double m[9])
{
    double c0 = m[4] * m[8] - m[5] * m[7], c1 = m[5] * m[6] - m[3] * m[8], c2 = m[3] * m[7] - m[4] * m[6];
    double det = m[0] * c0 + m[1] * c1 + m[2] * c2;
    if (!(fabs(det) > 1e-12)) { return 0; }
    det = 1.0 / det;
    o[0] = c0 * det; o[1] = (m[2] * m[7] - m[1] * m[8]) * det; o[2] = (m[1] * m[5] - m[2] * m[4]) * det;
    o[3] = c1 * det; o[4] = (m[0] * m[8] - m[2] * m[6]) * det; o[5] = (m[2] * m[3] - m[0] * m[5]) * det;
    o[6] = c2 * det; o[7] = (m[1] * m[6] - m[0] * m[7]) * det; o[8] = (m[0] * m[4] - m[1] * m[3]) * det;
    return 1;
}

/* Bildpunkt (X, Y) in NDC dieses Bilds -> Vorbild (*xp, *yp); 0 = Richtung hinter der vorigen Kamera. */
static int bloomlag_rp_map(const float h[9], float X, float Y, float *xp, float *yp)
{
    float q0 = X * h[0] + Y * h[3] + h[6], q1 = X * h[1] + Y * h[4] + h[7], q2 = X * h[2] + Y * h[5] + h[8];
    if (!(q2 > 1e-6f)) { return 0; }
    *xp = q0 / q2; *yp = q1 / q2;
    return 1;
}

static int bloomlag_reproj(const double Vp[16], const double Vc[16], float h[9])
{
    static const int kc[3] = { 0, 1, 3 };
    static const float kx[4] = { -1.0f, 1.0f, -1.0f, 1.0f }, ky[4] = { -1.0f, -1.0f, 1.0f, 1.0f };
    double Ap[9], Ac[9], Ai[9];
    int i, j, k;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) { Ap[3 * i + j] = Vp[4 * i + kc[j]]; Ac[3 * i + j] = Vc[4 * i + kc[j]]; }
    }
    if (!bloomlag_inv3(Ai, Ac)) { return 0; }
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            double s = 0.0;
            for (k = 0; k < 3; k++) { s += Ai[3 * i + k] * Ap[3 * k + j]; }
            h[3 * i + j] = (float)s;
        }
    }
    if (!(h[8] > 0.0f)) { return 0; } /* Bildmitte hinter der vorigen Kamera */
    for (k = 0; k < 4; k++) { /* jede Bildecke vor der vorigen Kamera, Weg begrenzt */
        float xp, yp;
        if (!bloomlag_rp_map(h, kx[k], ky[k], &xp, &yp) || fabsf(xp - kx[k]) > BLOOMLAG_RP_MAX ||
            fabsf(yp - ky[k]) > BLOOMLAG_RP_MAX) { return 0; }
    }
    return 1;
}

/* W783 LOC-HALO-LAG-20: EINE Regel fuer beide Wege - die Bloom-Historie wird vor jedem Abklingschritt mit der Kameradrehung
 * seit dem vorigen Schritt umprojiziert. Zwischenbilder (W781): Historie H je gezeigtem Bild, Kamera aus dem Kamera-Modell
 * (ic_frame_view). Spielpfad ohne Zwischenbilder (20 FPS): das 14^2-Spielziel je Spielbild, Kamera aus den Welt-Draws dieses
 * Spielbilds (render_shfx.c shfx_bl_cam_*, dieselbe Wahl icm_cam_pick_pre wie das Kamera-Modell). Nur die Quelle der Kamera
 * unterscheidet sich; Zustand, Entscheidung (hier) und Pass (render_shfx.c bl_reproj_rt, Catmull-Rom) sind gemeinsam.
 * Zustand je Historie: Kamera V des letzten Schritts (ok = bekannt). Schritt mit Kamera V (NULL = in diesem Bild keine sichere
 * Kamera) und on (Bedingungen des Wegs: LoC-Hauptbild-Bloom mit Enhanced-Bloom, kein Neubeginn/keine Luecke): Rueckgabe 1 und h,
 * wenn umzuprojizieren ist - beide Kameras bekannt, nicht bitgleich (keine Drehung: nichts zu tun) und bloomlag_reproj
 * plausibel (sonst Schnitt: Historie bleibt). Danach gilt V als Kamera der Historie (auch ohne Umprojektion: der Schritt
 * schreibt den Glow von V hinein); ohne V ist die Historie fuer den naechsten Schritt ohne Kamera (kein Umprojizieren). */
typedef struct { int ok; double V[16]; } bloomlag_cam_t;

static int bloomlag_cam_step(bloomlag_cam_t *s, const double *V, int on, float h[9])
{
    int r = 0;
    if (on && V && s->ok && memcmp(s->V, V, sizeof s->V) != 0) { r = bloomlag_reproj(s->V, V, h); }
    s->ok = V != NULL;
    if (V) { memcpy(s->V, V, sizeof s->V); }
    return r;
}

#endif
