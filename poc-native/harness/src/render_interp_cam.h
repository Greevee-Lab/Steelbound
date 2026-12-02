/* render_interp_cam.h - W618 Kamera-Modell: reine Mathematik (ohne D3D, auch im Selbsttest CAMHOLD).
 * Zeilenvektoren wie im Spiel (clip = p * M), Matrizen 4x4 zeilenweise. VP = Weltkamera einer Liste. */
#ifndef RENDER_INTERP_CAM_H
#define RENDER_INTERP_CAM_H
#include <math.h>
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

/* W654 (R5 vollstaendig): Werfer eines Schattenziels im Zwischenbild. Gleiche Vertexdaten wie der Partner (Hash ueber die
 * Positionen): Bewegung steckt nur in der Matrix -> Objekt-Lerp mit L_N (W623). Neue Vertexdaten: das Spiel hat Lichtkamera
 * (und Lage) schon in die Vertices gerechnet (LoC: vorab projizierter Tiefenpass), der Lichtkamera-Schritt ist nicht
 * abtrennbar -> Tick N, und die Empfaenger dieser Karte lesen T_N. 1 = Objekt-Lerp, 0 = Tick N. */
static int icm_caster_lerp(unsigned outhash_prev, unsigned outhash_n)
{
    return outhash_prev == outhash_n;
}

/* W675 (#180) Glitch-Radar "auge": zeigt das Zwischenbild einen Bezugs-Vertex VOR dem Auge (gezeichnete Clip-Lage ct, w > 0),
 * der im Tick-Bild (cn) und - mit Partner - im Vortick (ca, sonst NULL) hinter dem Auge liegt? Dann zeigt das Zwischenbild
 * Inhalt, den kein Tick-Bild zeigt (nahe der Augenebene: grosse Keile ueber der Sicht). 1 = aufgedeckt. */
static int icm_eye_reveal(const float cn[4][4], const float (*ca)[4], const float ct[4][4])
{
    int q;
    for (q = 0; q < 4; q++) {
        if (ct[q][3] > 1e-6f && cn[q][3] <= 1e-6f && (!ca || ca[q][3] <= 1e-6f)) { return 1; }
    }
    return 0;
}
/* W675 (#180) Regel "R2 nur, was vor dem Auge bleibt": ein gehaltener Draw (R2) wird im Weltraum mit der angezeigten Kamera
 * gezeichnet; die laeuft zwischen den Ticks um bis zu einen Kamera-Schritt hinter Tick N her. Ein Bezugs-Vertex, der im
 * Tick-Bild hinter dem Auge liegt (und beim Partner im Vortick auch), rueckt damit vor das Auge - Inhalt, den kein Tick-Bild
 * zeigt (beim schnellen Fahren grosse Keile: Teile am eigenen VT, Staub/Spuren ohne Partner). Gemessen am weitesten Punkt
 * der Bahn (t -> 0: Kamera des Vorticks, Di = Kamera-Schritt N -> N-1 in Clip-Koordinaten): deckt die Weltlage dort etwas
 * auf, haelt der Draw im Kameraraum (wie gezeichnet, wie W628). 1 = im Kameraraum halten. */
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
#endif
