/* render_interp_cam.h - W618 Kamera-Modell: reine Mathematik (ohne D3D, auch im Selbsttest CAMHOLD).
 * Zeilenvektoren wie im Spiel (clip = p * M), Matrizen 4x4 zeilenweise. VP = Weltkamera einer Liste. */
#ifndef RENDER_INTERP_CAM_H
#define RENDER_INTERP_CAM_H
#include <math.h>
#include <stdlib.h> /* W693: qsort (icm_cam_pick) */
#include <string.h>

static int icm_inv(double o[16], const double m[16])
{
    double a[4][8];
    int i, j, k;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) { a[i][j] = m[i * 4 + j]; a[i][j + 4] = (i == j) ? 1.0 : 0.0; }
    }
    for (i = 0; i < 4; i++) {
        int pv = i;
        double d;
        for (k = i + 1; k < 4; k++) { if (fabs(a[k][i]) > fabs(a[pv][i])) { pv = k; } }
        if (fabs(a[pv][i]) < 1e-300) { return 0; }
        if (pv != i) { for (j = 0; j < 8; j++) { double t = a[i][j]; a[i][j] = a[pv][j]; a[pv][j] = t; } }
        d = a[i][i];
        for (j = 0; j < 8; j++) { a[i][j] /= d; }
        for (k = 0; k < 4; k++) {
            if (k != i) { double f = a[k][i]; for (j = 0; j < 8; j++) { a[k][j] -= f * a[i][j]; } }
        }
    }
    for (i = 0; i < 4; i++) { for (j = 0; j < 4; j++) { o[i * 4 + j] = a[i][j + 4]; } }
    return 1;
}
static void icm_mul(double o[16], const double a[16], const double b[16])
{
    double t[16];
    int i, j, k;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            double s = 0.0;
            for (k = 0; k < 4; k++) { s += a[i * 4 + k] * b[k * 4 + j]; }
            t[i * 4 + j] = s;
        }
    }
    memcpy(o, t, sizeof t);
}
/* W656 (#192): Zeichenmatrix eines Draws = mvp * X * Y (X, Y = Kamera-Abbildungen in double, NULL = entfaellt), in double
 * gerechnet und EINMAL auf float gerundet. Vorher rundete jeder Faktor fuer sich (mvp * D in float, dann * C in float): das
 * Tiefenrauschen der Zwischenbilder lag beim 2-4-Fachen der Spielmatrix und wechselte mit jedem Bild - entfernte, nahe
 * beieinander liegende Flaechen (Gebaeude, VTs) kippten gegeneinander (Z-Fighting, je weiter weg, desto schlimmer). Ohne
 * Faktor bleibt die Spielmatrix bitgleich. */
static void icm_draw_mat(float out[16], const float mvp[16], const double *X, const double *Y)
{
    double a[16];
    int k;
    if (!X && !Y) { memcpy(out, mvp, 16 * sizeof(float)); return; }
    for (k = 0; k < 16; k++) { a[k] = (double)mvp[k]; }
    if (X) { icm_mul(a, a, X); }
    if (Y) { icm_mul(a, a, Y); }
    for (k = 0; k < 16; k++) { out[k] = (float)a[k]; }
}
/* W659 (#201) R3 Himmel: Spalten x, y, w der mvp = Weltkamera VP, eigene Tiefe -> mvp = VP * Q mit Q = VP^-1 * mvp (Tiefen-
 * abbildung im Clipraum, Spalten x, y, w = Einheit). LoC: Weltebene in Hoehe sky_h (Welt W = I), SB-Kuppel ebenso erkannt.
 * Zeichenmatrix im Zwischenbild = K * Q * Y (eine Rundung wie icm_draw_mat): x, y, w genau so, wie die angezeigte Kamera K
 * die Weltpunkte sieht - auch beim Fahren -, die Tiefe mit der eigenen Abbildung des Draws. R2 (mvp * D = VP * Q * D) ist nur
 * bei reiner Drehung um das Auge gleich (Zeile z von D = (0, 0, 1, 0)); beim Fahren mischte die Tiefenspalte in x/y.
 * Rueckgabe 0 = VP nicht invertierbar (Aufrufer bleibt bei mvp * D). */
static int icm_sky_mat(float out[16], const float mvp[16], const double VP[16], const double K[16], const double *Y)
{
    double VPi[16], Q[16], a[16];
    int k;
    if (!icm_inv(VPi, VP)) { return 0; }
    for (k = 0; k < 16; k++) { a[k] = (double)mvp[k]; }
    icm_mul(Q, VPi, a);
    icm_mul(a, K, Q);
    if (Y) { icm_mul(a, a, Y); }
    for (k = 0; k < 16; k++) { out[k] = (float)a[k]; }
    return 1;
}
/* W674: Schwellen des Kamera-Modells an EINER Stelle (Herkunft, Begruendung und Testfall: KONZEPT_KAMERA_MODELL.md Abschnitt 22,
 * Selbsttest CAMRULES prueft jede Schwelle beidseitig). */
#define ICM_MAXJUMP 0.5      /* W618/W643: Kamera-Schritt einer Liste (Fernpunkte, NDC) - darueber Schnitt -> Rueckfall Tick-Bild */
#define ICM_PROBE_Z 0.99     /* W643: Tiefe der Probepunkte (NDC z, Ferne); nah (0,9) erklaerte Ausweichschritte zum Schnitt */
#define ICM_KFIX_CAM 0.005   /* W628: am Auge fest - Weg im Kameraraum hoechstens 0,5 % der Punktgroesse ... */
#define ICM_KFIX_RATIO 0.25  /* ... und kleiner als 1/4 des Wegs in der Welt ... */
#define ICM_KFIX_MOVE 0.002  /* ... und die Kamera bewegt die Punkte merklich (Welt-Weg >= 0,2 %), sonst gleichwertig */
#define ICM_PAIR_REL 0.2     /* W653: Partner-Paar = dasselbe Objekt, wenn es im ruhigeren Bezugsraum hoechstens 0,2 wandert */
#define ICM_RAW_NDC 0.02     /* W623: Vertex-Lerp neuer Eingangsdaten nur bei denselben Weltpunkten (Restweg NDC) */
#define ICM_AFFINE_TOL 0.02   /* W618: Draw mit Weltbezug, wenn mvp * VP^-1 affin ist (Spalte w bis auf 0,02 = Einheit) */
#define ICM_VIEW_TOL 1e-4     /* W412/W435: Himmel, wenn die Spalten x, y, w der mvp gleich der Kamera sind (relativ) */
#define ICM_JUMP_NDC 0.01    /* W674 Glitch-Radar (nur Zaehler): gehaltener Draw springt am Tickwechsel um mehr als 0,01 NDC */
#define ICM_CAM_DRAWS 8u     /* W376/W618: Kamera eines Ziels = Matrix, die mindestens 8 Draws teilen (Gelaende-Stuecke mit Welt = I) */

/* Himmel (W412/W435, R3): Spalten x, y, w der mvp gleich der Kamera VP (relativ ICM_VIEW_TOL), eigene Tiefe. */
static int icm_same_view(const float mvp[16], const double VP[16])
{
    static const int cols[3] = {0, 1, 3};
    int r, k;
    for (k = 0; k < 3; k++) {
        for (r = 0; r < 4; r++) {
            double a = (double)mvp[r * 4 + cols[k]], b = VP[r * 4 + cols[k]];
            if (fabs(a - b) > ICM_VIEW_TOL * (1.0 + fabs(b))) { return 0; }
        }
    }
    return 1;
}
/* Bezug eines Draws zur Kamera VP eines Ziels (VPi = VP^-1): 1 = Objekt in deren Welt (mvp * VP^-1 affin, Spalte w bis auf
 * ICM_AFFINE_TOL = (0, 0, 0, 1)), 2 = Himmel (R3, icm_same_view), 0 = ohne Bezug. Eine Regel fuer das Weltziel und jedes
 * weitere 3D-Ziel (W628, #172). */
static int icm_cam_rel(const float mvp[16], const double VP[16], const double VPi[16])
{
    double c3[4];
    int k, j;
    for (k = 0; k < 4; k++) {
        c3[k] = 0.0;
        for (j = 0; j < 4; j++) { c3[k] += (double)mvp[k * 4 + j] * VPi[j * 4 + 3]; }
    }
    if (fabs(c3[0]) + fabs(c3[1]) + fabs(c3[2]) + fabs(c3[3] - 1.0) < ICM_AFFINE_TOL) { return 1; }
    return icm_same_view(mvp, VP) ? 2 : 0;
}
/* W764 FX-WORLD-INTERP: Weltlage eines vorab transformierten Draws (P2 im RT: Muendungsfeuer, Funken, Rauch, Einschlaege). Sein
 * Strom steht schon im Bild (Clip / w), die Zeichenmatrix ist die Bildabbildung (W759) - aber die Projektion des Spiels fuer
 * diesen Draw (p2m: Objekt -> Clip, aufgezeichnet) ist bekannt. Passt sie zur Weltkamera VP wie ein Welt-Draw (icm_cam_rel = 1:
 * p2m * VP^-1 affin), liegt jeder Vertex an einem Weltpunkt, und Strom * mvp ist dessen Clip-Lage bis auf den Faktor 1/w (ein
 * homogener Punkt): R1/R2 bilden ihn mit der Kamera-Abbildung des Zwischenbilds ab wie jeden Welt-Draw. Himmel (2) nicht: R3
 * (icm_sky_mat) rechnet mit der Zeichenmatrix selbst. Bis auf einen gemeinsamen Faktor s > 0 (Spalte w von p2m * VP^-1 =
 * (0, 0, 0, s); gemessen s = 1,02 bei LoC-Effekten mit 6 Vertices, BERICHT_M2 "W764"): der Strom ist schon durch w geteilt, ein
 * Faktor der ganzen Projektion aendert keinen Bildpunkt. 1 = Welt-Draw. */
static int icm_p2_rel(const float p2m[16], const double VP[16], const double VPi[16])
{
    float q[16];
    double s = 0.0;
    int k;
    for (k = 0; k < 4; k++) { s += (double)p2m[12 + k] * VPi[k * 4 + 3]; } /* = Eintrag w der Spalte w von p2m * VP^-1 */
    if (!(s > 1e-6)) { return 0; }
    for (k = 0; k < 16; k++) { q[k] = (float)((double)p2m[k] / s); }
    return icm_cam_rel(q, VP, VPi) == 1;
}
/* W769 SB-FX-WORLD: Lage eines gelerpten Vertex im Zwischenbild-VS mit homogenem Lerp (SB, interp_p2hom/W429; C-Spiegel von kIP_VS
 * und der Lerp-Variante aus render_vshgen.c, IP_HW). c0/c1 = Strom * Zeichenmatrix (N-1 / N, mit Kamera-Abbildung des
 * Zwischenbilds, falls der Draw einen Weltbezug hat), hw0/hw1 = echte Clip-w aus dem Nebenpuffer (Strom 3/4; 1 fuer Draws, die w im
 * Strom tragen). sdiv = Merkmal "Strom geteilt" des Draws (P2 im RT vorzeitig durch w geteilt, ip_op_t.sdiv): dann homogen lerpen
 * und wieder durch w teilen (w = 1, affine Attribute wie im Tick-Bild). Bis W769 erkannte der VS den geteilten Strom an
 * c0.w == c1.w == 1 - das stimmt nur fuer die unveraenderte Bildabbildung; mit einer Kamera-Abbildung (W764-Regel) ist c.w != 1,
 * und der Vertex blieb ungeteilt (perspektivische statt affiner Rasterung, andere Attribute als im Tick-Bild). eyefix = W224. */
static void icm_ip_hlerp(const float c0[4], const float c1[4], float hw0, float hw1, float t, int sdiv, int eyefix, float out[4])
{
    float a[4], b[4];
    const float ew0 = c0[3] * hw0, ew1 = c1[3] * hw1;
    int k;
    for (k = 0; k < 4; k++) { a[k] = c0[k] * hw0; b[k] = c1[k] * hw1; out[k] = a[k] + t * (b[k] - a[k]); }
    if (eyefix && ew0 * ew1 <= 0.0f) { for (k = 0; k < 4; k++) { out[k] = b[k]; } }
    if (sdiv) { out[0] /= out[3]; out[1] /= out[3]; out[2] /= out[3]; out[3] = 1.0f; }
}
/* W693 (#202): Kamera eines Ziels aus seinen 3D-Draws, genau und ohne Tabellengrenze. Eingang v[0..n) = Matrix und
 * Vertexzahl je Draw in Zeichenreihenfolge (aufsteigende Adressen, wie die Ops einer Liste); v wird sortiert, runs (Platz
 * fuer n) nimmt die verschiedenen Matrizen auf. Gleichheit = bitgleich (memcmp).
 *  1. Kamera = die Matrix, die die meisten Draws teilen, wenn es mindestens ICM_CAM_DRAWS sind (W376/W618: Gelaende in vielen
 *     Stuecken mit Welt = I; bei Gleichstand die zuerst gezeichnete) - sofern der Himmel (2.) nicht eine andere Matrix bestaetigt.
 *  2. Sonst bzw. dann die Matrix mit den meisten Vertices, die der Himmel bestaetigt: ein anderer Draw mit weniger Vertices, bitgleichen
 *     Spalten x, y, w und eigener Tiefe (Spalte z; der Himmel ist eine Weltebene der Kamera, W659 - in Mission 06 je Liste genau
 *     ein solches Paar: Himmel 6 Vertices, Gelaende 44 000-53 000). Karten wie Mission 06/08/09 zeichnen das
 *     Gelaende als EIN grosses Netz (Vertexzahl wechselt je Tick) und alle Objekte mit eigener Matrix - keine Matrix kommt 8-mal
 *     vor, das Kamera-Modell war fuer die ganze Liste aus (Gelaende-Stuecke im Zwischenbild verschoben, #202).
 * Bis W693 zaehlte zudem eine Tabelle nur die ersten 64 verschiedenen Matrizen; LoC zeichnet Objekte vor dem Gelaende.
 * Ergebnis: cam (NULL = keine), how (1/2, 0 = keine), rank = verschiedene Matrizen vor dem ersten Draw mit cam; major/mcnt =
 * haeufigste Matrix und ihre Draws (auch unter ICM_CAM_DRAWS, fuer la_cam_of/Audit). */
typedef struct { const float *m; unsigned nv; } icm_mv_t;
typedef struct { const float *m; unsigned cnt, nv; } icm_run_t;
typedef struct { const float *cam, *major; unsigned how, rank, mcnt, dif; } icm_pick_t;
static int icm_same_xyw(const float a[16], const float b[16]) /* Spalten x, y, w bitgleich (Himmel und Gelaende: Messung W693) */
{
    int r;
    for (r = 0; r < 4; r++) {
        if (memcmp(&a[r * 4], &b[r * 4], 2 * sizeof(float)) != 0 || memcmp(&a[r * 4 + 3], &b[r * 4 + 3], sizeof(float)) != 0) { return 0; }
    }
    return 1;
}
static int icm_mv_cmp(const void *a, const void *b)
{
    return memcmp(((const icm_mv_t *)a)->m, ((const icm_mv_t *)b)->m, 16 * sizeof(float));
}
static void icm_cam_pick(icm_mv_t *v, unsigned n, icm_run_t *runs, icm_pick_t *r)
{
    unsigned i = 0, j, nr = 0, k, bvn = 0;
    const icm_run_t *bd = NULL, *bv = NULL;
    memset(r, 0, sizeof *r);
    if (!n) { return; }
    qsort((void *)v, n, sizeof v[0], icm_mv_cmp);
    while (i < n) { /* Laeufe gleicher Matrizen: erster Draw (kleinste Adresse), Draws, Vertices */
        icm_run_t *u = &runs[nr++];
        u->m = v[i].m; u->cnt = 0; u->nv = 0;
        for (j = i; j < n && memcmp(v[j].m, v[i].m, 16 * sizeof(float)) == 0; j++) {
            if (v[j].m < u->m) { u->m = v[j].m; }
            u->cnt++; u->nv += v[j].nv;
        }
        if (!bd || u->cnt > bd->cnt || (u->cnt == bd->cnt && u->m < bd->m)) { bd = u; }
        i = j;
    }
    r->major = bd->m; r->mcnt = bd->cnt;
    for (k = 0; k < nr; k++) { /* Himmel-Regel: meiste Vertices unter den vom Himmel bestaetigten Matrizen */
        unsigned s;
        int sky = 0;
        if (bv && (runs[k].nv < bvn || (runs[k].nv == bvn && runs[k].m > bv->m))) { continue; }
        for (s = 0; s < nr && !sky; s++) { /* Himmel: andere Matrix (eigener Lauf), weniger Vertices als das Gelaende */
            if (s != k && runs[s].nv < runs[k].nv && icm_same_xyw(runs[s].m, runs[k].m)) { sky = 1; }
        }
        if (sky) { bv = &runs[k]; bvn = runs[k].nv; }
    }
    if (bd->cnt >= ICM_CAM_DRAWS && (!bv || bv == bd)) { r->cam = bd->m; r->how = 1; } /* Regel 1 (der Himmel stimmt zu) */
    else if (bv) { r->cam = bv->m; r->how = 2; r->dif = bd->cnt >= ICM_CAM_DRAWS; } /* Regel 2; dif: Regel 1 haette anders gewaehlt */
    if (r->cam) { for (k = 0; k < nr; k++) { if (runs[k].m < r->cam) { r->rank++; } } }
}
/* W759 (#234): Kamera eines Ziels mit Vorrang der Draws mit Weltlage. v[0..n) = alle 3D-Draws des Ziels in Zeichenreihenfolge,
 * pre[k] = 1 fuer vorab transformierte (P2 im RT: Vertices schon im Bild, Matrix = Bildabbildung des Ziels, fuer alle bitgleich).
 * Zuerst waehlt icm_cam_pick nur unter den Draws mit Weltlage; ergeben sie keine Kamera (kein Paar Regel 1/2), unter allen wie
 * bisher. Ohne P2 im Ziel gleich icm_cam_pick. Befund: In SB-Listen mit viel Gelaende als P2 schlug die Bildabbildung die
 * Gelaende-Kamera (40 gegen 25 Draws) - kein 3D-Draw hatte Weltbezug, W623/W744 prueften nicht. Ein Ziel nur aus P2-Draws (LoC-
 * Schattenpass) behaelt die Bildabbildung als Kamera (Lichtkamera R5 im Bildraum, W654). tmp/runs: Platz fuer n. */
static void icm_cam_pick_pre(const icm_mv_t *v, const unsigned char *pre, unsigned n, icm_mv_t *tmp, icm_run_t *runs, icm_pick_t *r)
{
    unsigned k, m = 0;
    for (k = 0; k < n; k++) { if (!pre[k]) { tmp[m++] = v[k]; } }
    if (m < n) {
        icm_cam_pick(tmp, m, runs, r);
        if (r->cam) { return; }
    }
    for (k = 0; k < n; k++) { tmp[k] = v[k]; }
    icm_cam_pick(tmp, n, runs, r);
}
/* Gemeinsame Probe zweier Clip-Abbildungen (W674, frueher doppelt: Plausibilitaet der Listenkamera und Kamera-Stillstand der
 * Baum-Zaehler): 3 x 3 Punkte im Bild (NDC +-0,6) in der Tiefe z, abgebildet mit X und Y (NULL = Einheit). Rueckgabe groesste
 * Abweichung der Bildlagen (NDC x/y); 1e9, wenn ein Punkt hinter einer der Kameras liegt (w <= 1e-9) oder NaN entsteht. */
static double icm_probe_dev(const double *X, const double *Y, double z)
{
    double mx = 0.0;
    int px, py, j;
    for (px = -1; px <= 1; px++) {
        for (py = -1; py <= 1; py++) {
            const double c[4] = { 0.6 * px, 0.6 * py, z, 1.0 };
            double a[4], b[4], dx, dy;
            for (j = 0; j < 4; j++) {
                a[j] = c[0] * X[j] + c[1] * X[4 + j] + c[2] * X[8 + j] + c[3] * X[12 + j];
                b[j] = Y ? c[0] * Y[j] + c[1] * Y[4 + j] + c[2] * Y[8 + j] + c[3] * Y[12 + j] : c[j];
            }
            if (!(a[3] > 1e-9) || !(b[3] > 1e-9)) { return 1e9; }
            dx = fabs(a[0] / a[3] - b[0] / b[3]); dy = fabs(a[1] / a[3] - b[1] / b[3]);
            if (dx != dx || dy != dy) { return 1e9; }
            if (dx > mx) { mx = dx; }
            if (dy > mx) { mx = dy; }
        }
    }
    return mx;
}
/* Plausibilitaet der beiden Listenkameras (unabhaengig von der Weltskala): Probepunkte (icm_probe_dev) in der Ferne
 * (ICM_PROBE_Z) aus Tick N mit E = VP_N^-1 * VP_N-1 nach Tick N-1 gebracht; alle vor der Kamera und hoechstens ICM_MAXJUMP
 * Weg. Sonst Schnitt/Teleport/anderes Weltziel -> Rueckfall Tick-Bild. W643 (#187): vorher zusaetzlich Probepunkte nah
 * (z 0,9, wenige Meter vor dem Auge) - die erklaerten jede schnelle Seitwaerts-/Vorwaertsbewegung der Kamera (Ausweichschritt)
 * fuer einen Schnitt, die Zwischenbilder fielen auf das Tick-Bild zurueck (Kamera sprang im 20-Hz-Takt). Fahrt ist kein
 * Schnitt; K = lerp(VP_N-1, VP_N) ist fuer eine Verschiebung exakt. */
static int icm_plausible_z(const double VPa[16], const double VPb[16], double z)
{
    double Bi[16], E[16];
    if (!icm_inv(Bi, VPb)) { return 0; }
    icm_mul(E, Bi, VPa);
    return icm_probe_dev(E, NULL, z) <= ICM_MAXJUMP;
}
static int icm_plausible(const double VPa[16], const double VPb[16])
{
    return icm_plausible_z(VPa, VPb, ICM_PROBE_Z);
}
/* Angezeigte Kamera K = lerp(VP_N-1, VP_N, t) und die Abbildungen D = VP_N^-1 K (Tick-N-Clip -> angezeigter Clip; R2 und
 * Matrix N bei R1), E = VP_N-1^-1 K (Matrix N-1 bei R1). 1 = ok. */
static int icm_disp(const double VPa[16], const double VPb[16], double t, double K[16], double D[16], double E[16])
{
    double Ai[16], Bi[16];
    int k;
    if (!icm_inv(Ai, VPa) || !icm_inv(Bi, VPb)) { return 0; }
    for (k = 0; k < 16; k++) { K[k] = VPa[k] + t * (VPb[k] - VPa[k]); }
    icm_mul(D, Bi, K);
    icm_mul(E, Ai, K);
    return 1;
}
/* W623 (#170): Schattenmatrix eines Empfaengers mit der Lichtkamera L_N. T_N = W_N * L_N * S (Texgen der Liste N),
 * mvp_N = W_N * VP_N, mvp_N-1 = W_N-1 * VP_N-1, E1 = VP_N-1^-1 * VP_N. P = mvp_N-1 * E1 * mvp_N^-1 bringt T_N auf
 * P * T_N = W_N-1 * L_N * S (Vortick-Lage, Lichtkamera N); lerp(P * T_N, T_N, t) = W_t * L_N * S passt dann zu einem
 * Tiefenpass, der die Werfer als Objekt-Lerp mit L_N zeichnet. 1 = ok. */
static int icm_tg_prev(double P[16], const double mvp_n[16], const double mvp_a[16], const double E1[16])
{
    double inv[16], t1[16];
    if (!icm_inv(inv, mvp_n)) { return 0; }
    icm_mul(t1, mvp_a, E1);
    icm_mul(P, t1, inv);
    return 1;
}
/* W674: EINE Ruhe-Raum-Messung eines Partner-Paars ("gleiches Objekt? wo ruht es?"), auf der alle Paar-Regeln stehen
 * (vorher drei eigene Schleifen: W623 Weltpunkt-Pruefung, W628 am Auge fest, W653 Paar-Plausibilitaet). c0/c1 = die 4 Bezugs-
 * Vertices in Clip-Koordinaten von Tick N-1 und N (homogen, auch hinter dem Auge), D = Kamera-Schritt N-1 -> N der Kamera des
 * Draws (c0 * D = Lage eines in der Welt ruhenden Punkts in Tick N). Homogen, ohne Teilung durch w:
 *   ec = Weg im Kameraraum (c1 - c0), ew = Weg in der Welt (c1 - c0 * D), sc = Groesse der Punkte (Summe |c1|).
 * Dazu im Bild: ndc_w = groesster Restweg in der Welt (NDC x/y) der Punkte vor dem Auge, ndc_wv = derselbe nur ueber die
 * Punkte, die in Tick N im Bild liegen (|NDC| <= 1; Glitch-Radar zaehlt nur sichtbare Spruenge); w_ok = 0, wenn ein Punkt die
 * Augenebene kreuzt oder ndc_w nicht bestimmbar ist (gleiche Regel wie die Bildweg-Pruefung). */
typedef struct { double ec, ew, sc, ndc_w, ndc_wv; int w_ok; } icm_rest_t;
static void icm_rest(const float c0[4][4], const float c1[4][4], const double D[16], icm_rest_t *r)
{
    int q, j;
    r->ec = r->ew = r->sc = r->ndc_w = r->ndc_wv = 0.0;
    r->w_ok = 1;
    for (q = 0; q < 4; q++) {
        double c[4];
        for (j = 0; j < 4; j++) {
            c[j] = c0[q][0] * D[j] + c0[q][1] * D[4 + j] + c0[q][2] * D[8 + j] + c0[q][3] * D[12 + j];
            r->ec += fabs((double)c1[q][j] - c0[q][j]); r->ew += fabs((double)c1[q][j] - c[j]); r->sc += fabs((double)c1[q][j]);
        }
        if (c[3] > 1e-6 && c1[q][3] > 1e-6f) {
            const double dx = fabs(c[0] / c[3] - c1[q][0] / c1[q][3]), dy = fabs(c[1] / c[3] - c1[q][1] / c1[q][3]);
            if (!(dx <= r->ndc_w)) { r->ndc_w = dx; }
            if (!(dy <= r->ndc_w)) { r->ndc_w = dy; }
            if (fabs(c1[q][0] / c1[q][3]) <= 1.0f && fabs(c1[q][1] / c1[q][3]) <= 1.0f) {
                if (!(dx <= r->ndc_wv)) { r->ndc_wv = dx; }
                if (!(dy <= r->ndc_wv)) { r->ndc_wv = dy; }
            }
        } else if (!(c[3] < -1e-6 && c1[q][3] < -1e-6f)) {
            r->w_ok = 0;
        }
    }
}
/* W628 (#172): ruht ein Draw in seiner Kamera ("am Auge fest", z. B. eigener VT beim Fahren)? Am Auge fest: c1 = c0 (bis
 * ICM_KFIX_CAM), deutlich naeher als die Lage eines in der Welt ruhenden Punkts (< ICM_KFIX_RATIO des Welt-Wegs). Bewegt der
 * Kamera-Schritt die Punkte kaum (Welt-Weg < ICM_KFIX_MOVE, Kamera steht), nie - dort sind Welt- und Kameraraum gleichwertig. */
static int icm_rest_kfix(const icm_rest_t *r)
{
    return r->ec <= ICM_KFIX_CAM * r->sc && r->ec < ICM_KFIX_RATIO * r->ew && r->ew >= ICM_KFIX_MOVE * r->sc;
}
/* W653 (#198/#195): Weg des Paars im Bezugsraum, in dem es (fast) ruht, relativ zur Punktgroesse: min(ec, ew) / sc;
 * *frame = 1, wenn der Kameraraum der ruhigere ist (eigener VT, der mit der Kamera faehrt), 0 = Welt. Nahe der Augenebene ist
 * der Bildweg (NDC, icm_ndc_step_ok) kein Mass: w wechselt das Vorzeichen bzw. wird winzig, schon bei einem kleinen Weg. */
static double icm_rest_pair(const icm_rest_t *r, int *frame)
{
    if (frame) { *frame = r->ec < r->ew; }
    return r->sc > 0.0 ? (r->ec < r->ew ? r->ec : r->ew) / r->sc : 1e30;
}
/* W623 (#170 Keile): Vertex-Lerp neuer Eingangsdaten (Vertex i <-> i) nur, wenn Vertex i in beiden Ticks derselbe Weltpunkt
 * ist: Restweg in der Welt hoechstens ICM_RAW_NDC, kein Punkt an der Augenebene. */
static int icm_rest_same_points(const icm_rest_t *r)
{
    return r->w_ok && r->ndc_w <= ICM_RAW_NDC;
}
/* W744 (#219): dieselbe Regel fuer JEDEN Vertex, nicht nur fuer die 4 Bezuege. Der Vertex-Lerp neuer Eingangsdaten zieht Vertex k
 * des Vorticks zu Vertex k des Ticks; liegt auch nur einer davon an einem anderen Weltpunkt, wandert er im Zwischenbild quer durch
 * das Bild (Splitter). Das grosse Gelaende-Netz (Testpartner-Mission 02 an der Bruecke: ~46 000 Vertices) baut das Spiel je Tick neu
 * (Detailstufen); die Vertexzahl bleibt oft gleich, die 4 Bezuege (erster, 1/3, 2/3, letzter) bleiben dieselben Punkte, tausende
 * andere nicht (Messung BERICHT_M2 "W744": bis 7 386 von 40 863 Vertices, bis 973 px). Ein Vertex: c0 * D (Vortick-Lage mit dem
 * Kamera-Schritt N-1 -> N) gegen c1 wie icm_rest: beide vor dem Auge -> Restweg in NDC hoechstens ICM_RAW_NDC; beide dahinter ->
 * gleichwertig; Vorzeichenwechsel von w -> nicht derselbe Punkt. P = m0 * D je Draw einmal (double). P0/P1 = Objekt-Lagen der n
 * Vertices (Index wie im Tick-VB), m0/m1 die Matrizen wie gezeichnet. 1 = alle Vertices sind dieselben Weltpunkte.
 * Ohne Division (|x0/w0 - x1/w1| <= g  <=>  |x0 w1 - x1 w0| <= g w0 w1 fuer w0, w1 > 0): die Pruefung laeuft im Swap-Pfad ueber
 * jeden Vertex des Gelaende-Netzes (Kosten: Zeile INTERP cam8). */
static int icm_raw_point_same(const double c[4], const double c1[4])
{
    if (c[3] > 1e-6 && c1[3] > 1e-6) {
        const double g = ICM_RAW_NDC * c[3] * c1[3];
        return fabs(c[0] * c1[3] - c1[0] * c[3]) <= g && fabs(c[1] * c1[3] - c1[1] * c[3]) <= g;
    }
    return c[3] < -1e-6 && c1[3] < -1e-6;
}
static int icm_raw_all_same(const float (*P0)[4], const float m0[16], const float (*P1)[4], const float m1[16], unsigned n,
                            const double D[16])
{
    double P[16], M1[16];
    unsigned k;
    int i, j;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            P[i * 4 + j] = m0[i * 4] * D[j] + m0[i * 4 + 1] * D[4 + j] + m0[i * 4 + 2] * D[8 + j] + m0[i * 4 + 3] * D[12 + j];
            M1[i * 4 + j] = m1[i * 4 + j];
        }
    }
    for (k = 0; k < n; k++) {
        const float *p0 = P0[k], *p1 = P1[k];
        const double x0 = p0[0], y0 = p0[1], z0 = p0[2], w0 = p0[3], x1 = p1[0], y1 = p1[1], z1 = p1[2], w1 = p1[3];
        double c[4], c1[4];
        for (j = 0; j < 4; j++) {
            c[j] = x0 * P[j] + y0 * P[4 + j] + z0 * P[8 + j] + w0 * P[12 + j];
            c1[j] = x1 * M1[j] + y1 * M1[4 + j] + z1 * M1[8 + j] + w1 * M1[12 + j];
        }
        if (!icm_raw_point_same(c, c1)) { return 0; }
    }
    return 1;
}
/* Kurzformen (Selbsttests KFIX, PAIRREST): Messung + Regel. */
static int icm_cam_rest(const float c0[4][4], const float c1[4][4], const double D[16])
{
    icm_rest_t r;
    icm_rest(c0, c1, D, &r);
    return icm_rest_kfix(&r);
}
static double icm_pair_rel(const float c0[4][4], const float c1[4][4], const double D[16], int *frame)
{
    icm_rest_t r;
    icm_rest(c0, c1, D, &r);
    return icm_rest_pair(&r, frame);
}
/* Bildweg eines Paars (W91, interp_maxjump; W448 "alle hinter dem Auge"): jeder Bezugs-Vertex, der in beiden Ticks vor der
 * Kamera liegt (w > 0), springt hoechstens maxjump (NDC); ein Vorzeichenwechsel von w ist unplausibel; mind. ein Bezug muss
 * vor der Kamera liegen, ausser alle liegen in beiden Ticks dahinter (unsichtbar). 1 = lerpen. (W674: aus
 * render_interp_match.c ip_plausible, damit Selbsttests die echte Regel pruefen statt einer Kopie.) */
static int icm_ndc_step_ok(const float c0[4][4], const float c1[4][4], float maxjump)
{
    int q, front = 0, behind = 0;
    for (q = 0; q < 4; q++) {
        if (c0[q][3] > 1e-6f && c1[q][3] > 1e-6f) {
            float dx = c1[q][0] / c1[q][3] - c0[q][0] / c0[q][3], dy = c1[q][1] / c1[q][3] - c0[q][1] / c0[q][3];
            if (dx < 0) { dx = -dx; }
            if (dy < 0) { dy = -dy; }
            if (dx > maxjump || dy > maxjump) { return 0; }
            front++;
        } else if (c0[q][3] < -1e-6f && c1[q][3] < -1e-6f) {
            behind++;
        } else {
            return 0; /* w-Wechsel oder w ~ 0 */
        }
    }
    return front > 0 || behind == 4;
}
/* Schnitt (W91): viele unplausible Spruenge in einem Tick-Paar -> ganzes Paar exakt (mehr als 4 und mehr als ein Viertel der
 * zuordenbaren Welt-Draws). */
static int icm_cut(unsigned nreject, unsigned nlerp)
{
    return nreject > 4u && nreject * 4u > nlerp + nreject;
}
/* W718 (#213): Schnitt erkennt die Kamera, wo es eine gibt. Ein Draw, dessen Kamera in beiden Listen bekannt ist (Weltkamera
 * bzw. Kamera seines Ziels, ic_op_step), ist durch die Kamera beurteilt: Schnitt/Teleport/Schwenk = Fernpunkt-Probe der
 * Listenkamera (icm_plausible -> Rueckfall Tick-Bild fuer diese Draws, Abschnitt 4.5); ein verworfener Partner ist dort Bewegung des
 * Objekts (R2 im Weltraum halten), kein Beleg fuer einen Schnitt. Nur Draws ohne Kamera (Cockpit im Backbuffer, Ziele ohne
 * Kamera, 3D ohne Weltbezug) zaehlen fuer icm_cut. Vorher zaehlten alle: Dauerfeuer/Treffer (Geschosse, Funken, Truemmer mit
 * Bildweg > interp_maxjump) erklaerten in Szenen mit wenig gelerpter Welt (Wueste: ~300 zuordenbare, ~100 verworfene) ganze
 * Ticks zum Schnitt - jedes Zwischenbild = Tick-Bild, gefuehlte 20 FPS. cam: 1 = Draw mit Kamera, rej: 1 = verworfen. */
typedef struct { unsigned rej, lerp, crej, clerp; } icm_cut_t;
static void icm_cut_note(icm_cut_t *c, int cam, int rej)
{
    if (cam) { if (rej) { c->crej++; } else { c->clerp++; } }
    else if (rej) { c->rej++; }
    else { c->lerp++; }
}
static int icm_cut_list(const icm_cut_t *c)
{
    return icm_cut(c->rej, c->lerp);
}

/* W722 (#212): Instanzen eines Netzes gemeinsam zuordnen. Ein Modell, das mehrfach im Tick gezeichnet wird (LoC-Cockpit der
 * zweiten Generation: die vier Waffenwahl-Module links sind dasselbe Netz, vom Spiel schon an ihren Platz und in den Bildraum
 * gerechnet), bekommt je Draw den Partner mit dem kleinsten Bildsprung, wenn der Zweitbeste mindestens doppelt so weit springt
 * (W91). Beim Ausweichschritt wackelt das ganze Cockpit; der gemeinsame Sprung je Tick kommt in die Naehe des Modulabstands
 * (gemessen 0,034 NDC zum eigenen, 0,062 zum Nachbarmodul) - das Modul blieb ohne Partner, stand im Zwischenbild auf Tick N,
 * waehrend das Cockpit lerpte, und zitterte gegen es. Regel: ist die Einzelwahl nicht eindeutig, entscheidet die Zuordnung ALLER
 * Instanzen des Netzes mit der kleinsten Summe der Bildspruenge (jede Instanz hoechstens einmal, ohne Partner kostet
 * ICM_INST_FREE). Der Draw bekommt seinen Partner aus dieser Zuordnung, wenn jede Zuordnung, die ihm einen anderen (oder keinen)
 * gibt, mindestens seinen eigenen Sprung mehr kostet - dieselbe Strenge wie W91 fuer einen Draw, angewandt auf die Gruppe.
 * Gemeinsames Wackeln verschiebt alle Instanzen gleich; vertauschte Zuordnungen kosten den Modulabstand zusaetzlich. */
#define ICM_INST_MAX 6       /* W722: gemeinsame Zuordnung bis 6 Instanzen je Seite (Waffenwahl: 4), sonst keine Aussage */
#define ICM_INST_FREE 0.5    /* W722: Kosten einer Instanz ohne Partner (= interp_maxjump-Standard, neu im Bild bzw. verschwunden) */
#define ICM_INST_TIE 0.02    /* W722: beide Summen praktisch gleich klein -> eindeutig wie W91 ("beide praktisch gleich nah") */
typedef struct { double best, alt, bsc; int bp; const unsigned char *ord; } icm_ia_t;
/* Tiefensuche: je Zeile die Kandidaten nach steigendem Sprung (ord), "ohne Partner" zuletzt - so steht frueh eine gute Summe und
 * die Schranke (Teilsumme >= best und >= alt) schneidet den Rest ab; das Ergebnis ist dasselbe wie bei voller Aufzaehlung. */
static void icm_ia_rec(const double *c, int nb, int na, int self, int row, unsigned used, int sp, double sc, double sum, icm_ia_t *r)
{
    int q;
    if (sum >= r->best && sum >= r->alt) { return; }
    if (row == nb) {
        if (sum < r->best) {
            if (sp != r->bp && r->best < r->alt) { r->alt = r->best; }
            r->best = sum; r->bp = sp; r->bsc = sc;
        } else if (sp != r->bp && sum < r->alt) { r->alt = sum; }
        return;
    }
    for (q = 0; q < na; q++) {
        const int j = r->ord[row * ICM_INST_MAX + q];
        if (used & (1u << j)) { continue; }
        icm_ia_rec(c, nb, na, self, row + 1, used | (1u << j), row == self ? j : sp, row == self ? c[row * na + j] : sc,
                   sum + c[row * na + j], r);
    }
    icm_ia_rec(c, nb, na, self, row + 1, used, row == self ? -1 : sp, row == self ? ICM_INST_FREE : sc, sum + ICM_INST_FREE, r);
}
/* c[nb * na]: Bildsprung Instanz i (Tick N) -> Kandidat j (Tick N-1). Partner j fuer Instanz self, -1 = keine Aussage.
 * Eindeutig wie W91 (Zweitbester >= 2 x Bester heisst: Mehrkosten >= eigener Sprung), auf die Gruppe angewandt: jede Zuordnung,
 * die self einen anderen oder keinen Partner gibt, kostet mindestens den eigenen Sprung von self mehr; oder beide Summen sind
 * praktisch null (ICM_INST_TIE). */
static int icm_inst_assign(const double *c, int nb, int na, int self)
{
    icm_ia_t r;
    unsigned char ord[ICM_INST_MAX * ICM_INST_MAX];
    int i, j, k;
    if (nb < 1 || na < 1 || nb > ICM_INST_MAX || na > ICM_INST_MAX || self < 0 || self >= nb) { return -1; }
    for (i = 0; i < nb; i++) { /* Einfuegesortierung je Zeile (hoechstens 6 Kandidaten) */
        unsigned char *o = &ord[i * ICM_INST_MAX];
        for (j = 0; j < na; j++) {
            for (k = j; k > 0 && c[i * na + o[k - 1]] > c[i * na + j]; k--) { o[k] = o[k - 1]; }
            o[k] = (unsigned char)j;
        }
    }
    r.best = r.alt = 1e30; r.bsc = 0.0; r.bp = -2; r.ord = ord;
    icm_ia_rec(c, nb, na, self, 0, 0u, -2, 0.0, 0.0, &r);
    if (r.bp < 0) { return -1; }
    return (r.alt - r.best >= r.bsc || r.alt <= ICM_INST_TIE) ? r.bp : -1;
}

/* W654 (R5 vollstaendig): Werfer eines Schattenziels im Zwischenbild. Gleiche Vertexdaten wie der Partner (Hash ueber die
 * Positionen): Bewegung steckt nur in der Matrix -> Objekt-Lerp mit L_N (W623). Neue Vertexdaten: das Spiel hat Lichtkamera
 * (und Lage) schon in die Vertices gerechnet (LoC: vorab projizierter Tiefenpass), der Lichtkamera-Schritt ist nicht
 * abtrennbar -> Tick N, und die Empfaenger dieser Karte lesen T_N. 1 = Objekt-Lerp, 0 = Tick N. */
static int icm_caster_lerp(unsigned outhash_prev, unsigned outhash_n)
{
    return outhash_prev == outhash_n;
}

/* W675 (#180), W721: Sichtgrenze = Nahebene. Ein Vertex ist sichtbar, wenn seine Clip-Lage vor der Nahebene liegt (D3D: 0 <= z <= w,
 * Tiefen-Clipping an, render_shader.c); dahinter - auch zwischen Auge und Nahebene (0 < w, z < 0) - schneidet die GPU ihn weg.
 * W675 pruefte w > 0 (Augenebene): zu frueh - Teile knapp vor dem Auge (w 0,1-0,2) liegen noch hinter der Nahebene und waren
 * unsichtbare Treffer, waehrend ein Teil, das zwischen Auge und Nahebene ruht und im Zwischenbild ueber die Nahebene rueckt
 * (riesiges Dreieck), nicht zaehlte. Seit W721 eine Grenze fuer Radar, R2 (icm_hold_reveals) und R1 (icm_lerp_reveals): Clip-z. */
#define ICM_NEAR_COL 2 /* Spalte der Clip-Lage, deren Vorzeichen die Nahebene bestimmt (z) */
/* Glitch-Radar "auge": zeigt das Zwischenbild einen Bezugs-Vertex VOR der Nahebene (gezeichnete Clip-Lage ct), der im Tick-Bild (cn)
 * und - mit Partner - im Vortick (ca, sonst NULL) dahinter liegt? Dann zeigt das Zwischenbild Inhalt, den kein Tick-Bild zeigt
 * (nahe am Auge: grosse Keile ueber der Sicht). 1 = aufgedeckt. */
static int icm_eye_reveal(const float cn[4][4], const float (*ca)[4], const float ct[4][4])
{
    int q;
    for (q = 0; q < 4; q++) {
        if (ct[q][ICM_NEAR_COL] > 1e-6f && cn[q][ICM_NEAR_COL] <= 1e-6f && (!ca || ca[q][ICM_NEAR_COL] <= 1e-6f)) { return 1; }
    }
    return 0;
}
/* W675 (#180) Regel "R2 nur, was vor dem Auge bleibt": ein gehaltener Draw (R2) wird im Weltraum mit der angezeigten Kamera
 * gezeichnet; die laeuft zwischen den Ticks um bis zu einen Kamera-Schritt hinter Tick N her. Ein Bezugs-Vertex, der im
 * Tick-Bild hinter der Nahebene liegt (und beim Partner im Vortick auch), rueckt damit davor - Inhalt, den kein Tick-Bild
 * zeigt (beim schnellen Fahren grosse Keile: Teile am eigenen VT, Staub/Spuren ohne Partner). Gemessen am weitesten Punkt
 * der Bahn (t -> 0: Kamera des Vorticks, Di = Kamera-Schritt N -> N-1 in Clip-Koordinaten; die Bahn ist linear): deckt die
 * Weltlage dort etwas auf, haelt der Draw im Kameraraum (wie gezeichnet, wie W628). 1 = im Kameraraum halten. */
static int icm_hold_reveals(const float cn[4][4], const float (*ca)[4], const double Di[16])
{
    float c0[4][4];
    int q, j;
    for (q = 0; q < 4; q++) {
        for (j = 0; j < 4; j++) {
            c0[q][j] = (float)(cn[q][0] * Di[j] + cn[q][1] * Di[4 + j] + cn[q][2] * Di[8 + j] + cn[q][3] * Di[12 + j]);
        }
    }
    return icm_eye_reveal(cn, ca, (const float (*)[4])c0);
}
/* W861 (#256/#258) Regel W675 ueber ALLE Vertices: Draws mit neuen Eingangsdaten (eigener VT, CPU-animiert), die W623/W744 seit
 * 0.9.1 nicht mehr vertex-lerpen, sondern halten (R2 im Weltraum), haben Vertices, die im Tick-Bild hinter der Nahebene liegen
 * (Teile um das Auge, w-Wechsel bis 70 je Draw) - die 4 Bezuege liegen davor. icm_hold_reveals sah nur die Bezuege: die Weltlage
 * rueckte die anderen mit der Kamera des Vorticks vor das Auge (Leuchtoptik/Rumpfteile als grosses Viereck fuer ein bis zwei
 * Bilder). Gleiche Bahn wie icm_hold_reveals (linear, weitester Punkt t -> 0, Di = Kamera-Schritt N -> N-1), je Vertex:
 * P = Objekt-Lagen Tick N (n Vertices, mvp), Pa/mvpa = Partner Vertex k <-> k (NULL = ohne Partner bzw. andere Vertexzahl).
 * 1 = ein Vertex deckt auf -> im Kameraraum halten. */
static int icm_hold_reveals_all(const float (*P)[4], const float mvp[16], const float (*Pa)[4], const float *mvpa, unsigned n,
                                const double Di[16])
{
    const int k = ICM_NEAR_COL;
    unsigned v;
    for (v = 0; v < n; v++) {
        double cn[4], z;
        int j;
        for (j = 0; j < 4; j++) { cn[j] = P[v][0] * mvp[j] + P[v][1] * mvp[4 + j] + P[v][2] * mvp[8 + j] + P[v][3] * mvp[12 + j]; }
        if (cn[k] > 1e-6) { continue; }
        if (Pa) {
            const double ca = Pa[v][0] * mvpa[k] + Pa[v][1] * mvpa[4 + k] + Pa[v][2] * mvpa[8 + k] + Pa[v][3] * mvpa[12 + k];
            if (ca > 1e-6) { continue; }
        }
        z = cn[0] * Di[k] + cn[1] * Di[4 + k] + cn[2] * Di[8 + k] + cn[3] * Di[12 + k];
        if (z > 1e-6) { return 1; }
    }
    return 0;
}
/* W721 (#219/#221/#218) Regel "R1 nur, was vor dem Auge bleibt" - Gegenstueck zu icm_hold_reveals fuer gelerpte Draws. R1 zeichnet
 * lerp(W_N-1, W_N, t) * K(t) mit K(t) = lerp(VP_N-1, VP_N, t): Objekt-Lerp mal Kamera-Lerp. In Clip-Koordinaten ist die Bahn eines
 * Bezugs-Vertex damit eine quadratische Bezier-Kurve
 *     c(t) = (1-t)^2 ca + 2 t (1-t) m + t^2 cn,   m = (ca * E1 + cn * Di) / 2,
 * ca/cn = Partner (Vortick) bzw. Tick-Bild wie gezeichnet, E1 = Kamera-Schritt N-1 -> N, Di = N -> N-1 (ca * E1: Vortick-Lage mit
 * der Kamera N, cn * Di: Tick-Lage mit der Kamera N-1). Faehrt ein Teil mit der Kamera und dreht sie dabei (eigener VT, Teile
 * dicht am Auge), liegt der Kontrollpunkt m vor der Nahebene, obwohl beide Ticks den Punkt dahinter zeigen: im Zwischenbild
 * rueckt er davor, mit kleinem w - ein riesiges Dreieck ueber der Sicht fuer ein bis drei Bilder (Keile/Splitter, dunkle
 * Baender ueber dem Himmel). Die Bildweg-Pruefung haelt solche Paare fuer unsichtbar ("alle Bezuege hinter dem Auge", W448) -
 * richtig nur fuer einen Clip-Lerp (Bahn linear), nicht fuer R1. Exakt, ohne Schwelle: z(t) = (1-t)^2 a + 2 t (1-t) b + t^2 c mit
 * a, c <= 0 wird auf (0, 1) genau dann positiv, wenn b > 0 und b^2 > a c (Scheitel (ac - b^2) / (a - 2b + c)). 1 = deckt auf. */
static int icm_bez_front(double a, double b, double c)
{
    return a <= 1e-6 && c <= 1e-6 && b > 1e-6 && b * b > a * c;
}
static int icm_lerp_reveals(const float cn[4][4], const float ca[4][4], const double E1[16], const double Di[16])
{
    const int k = ICM_NEAR_COL;
    int q;
    for (q = 0; q < 4; q++) {
        const double b = 0.5 * (ca[q][0] * E1[k] + ca[q][1] * E1[4 + k] + ca[q][2] * E1[8 + k] + ca[q][3] * E1[12 + k] +
                                cn[q][0] * Di[k] + cn[q][1] * Di[4 + k] + cn[q][2] * Di[8 + k] + cn[q][3] * Di[12 + k]);
        if (icm_bez_front((double)ca[q][k], b, (double)cn[q][k])) { return 1; }
    }
    return 0;
}
#endif
