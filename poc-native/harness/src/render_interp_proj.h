/* render_interp_proj.h - W762 PROJ-INTERP: reine Mathematik der Geschoss-Zuordnung (ohne D3D, auch im Selbsttest PROJ762).
 * Weltraum = Spieleinheiten (LoC: cm). Geschoss e: Lage dieses Ticks p (+0xB0) und des Vorticks q (+0x80) aus der Geschossliste.
 *
 * Befund W762 (BERICHT_M2 "W762", KONZEPT_KAMERA_MODELL Abschnitt 36): LoC zeichnet Leuchtspur bzw. Geschoss je Tick als Band mit
 * Vertices im Weltraum, das an der Lage des Geschosses beginnt (Kopf) und seinem Weg folgt (Hauptwaffe: 18 Vertices ueber die
 * letzten Lagen, Nebenwaffe: 12 Vertices von q nach p). Die Vertices sind je Tick neu (neue Eingangsdaten); das Band springt je Tick
 * um den Geschossweg, die Bild-Zuordnung (Bildweg, W623/W744 "derselbe Weltpunkt") haelt es deshalb einen Tick (R2). Mit der
 * Geschossliste ist belegt, welches Band zu welchem Geschoss gehoert und dass es in beiden Ticks dasselbe Geschoss ist. */
#ifndef RENDER_INTERP_PROJ_H
#define RENDER_INTERP_PROJ_H
#include <math.h>
#include "loc_proj.h"
#include "render_interp_cam.h" /* ICM_PAIR_REL */

#define LPM_CONT 0.01  /* Kennung ueber zwei Ticks: +0x80 (N) gegen +0xB0 (N-1) desselben Eintrags - im Spiel eine Kopie, bitgleich */
#define LPM_HEAD_MAX 8 /* Kopf: hoechstens so viele verschiedene Vertices (Band-Querschnitt, Plakat); mehr -> kein Kopf */

static double lpm_d(const double x[3], const float p[3])
{
    const double a = x[0] - p[0], b = x[1] - p[1], c = x[2] - p[2];
    return sqrt(a * a + b * b + c * c);
}
/* Rundung der Spiel-Floats an der Stelle x: 8 Einheiten der letzten Stelle des groessten Betrags (float, 24 Bit) */
static double lpm_ulp8(const double x[3])
{
    const double m = fmax(fabs(x[0]), fmax(fabs(x[1]), fabs(x[2])));
    return m * (8.0 / 8388608.0) + 1e-3;
}
/* Kopf eines Draws am Geschoss p: die Vertices, die p am naechsten liegen (gleicher Abstand rho > 0 bis auf Rundung), sind
 * mindestens zwei verschiedene Punkte und liegen symmetrisch um p (ihr Schwerpunkt ist p, bis auf Rundung) - der Querschnitt eines
 * Bands bzw. ein Plakat, das das Spiel um die Lage des Geschosses baut. Ein beliebiges Netz traegt das nicht zufaellig. mask
 * (n <= 64, sonst NULL): Bit k = Vertex k gehoert zum Kopf. 1 = Kopf vorhanden, *rho = Abstand. */
static int lpm_head(const double (*x)[3], unsigned n, const float p[3], double *rho, unsigned long long *mask)
{
    double dmin = 1e300, tol = 0.0, c[3] = { 0.0, 0.0, 0.0 }, u[LPM_HEAD_MAX][3];
    unsigned k, nu = 0, j;
    int m;
    if (n < 2u) { return 0; }
    for (k = 0; k < n; k++) {
        const double d = lpm_d(x[k], p), t = lpm_ulp8(x[k]);
        if (d < dmin) { dmin = d; }
        if (t > tol) { tol = t; }
    }
    if (!(dmin > tol)) { return 0; }
    if (mask) { *mask = 0ull; }
    for (k = 0; k < n; k++) {
        if (lpm_d(x[k], p) - dmin > tol) { continue; }
        if (mask && k < 64u) { *mask |= 1ull << k; }
        for (j = 0; j < nu; j++) {
            if (fabs(u[j][0] - x[k][0]) <= tol && fabs(u[j][1] - x[k][1]) <= tol && fabs(u[j][2] - x[k][2]) <= tol) { break; }
        }
        if (j < nu) { continue; } /* derselbe Punkt (Dreiecke teilen Ecken) */
        if (nu == LPM_HEAD_MAX) { return 0; }
        for (m = 0; m < 3; m++) { u[nu][m] = x[k][m]; }
        nu++;
    }
    if (nu < 2u) { return 0; }
    for (j = 0; j < nu; j++) { for (m = 0; m < 3; m++) { c[m] += u[j][m] / (double)nu; } }
    if (lpm_d(c, p) > tol) { return 0; }
    *rho = dmin;
    return 1;
}
/* Dasselbe Geschoss in Tick N-1 (a, Spieltick gta) und Tick N (e, gte)? Gleicher Eintrag, aufeinanderfolgende Ticks und die
 * Vortick-Lage von e ist die Lage von a. Ein wiederbelegter Eintrag (Einschlag und neuer Abschuss im selben Tick) und ein
 * Neuaufbau nach einem Rollback bestehen das nicht. */
static int lpm_same(const loc_proj_ent_t *a, unsigned gta, const loc_proj_ent_t *e, unsigned gte)
{
    int k;
    if (a->ent != e->ent || gte != gta + 1u) { return 0; }
    for (k = 0; k < 3; k++) { if (fabs((double)a->p[k] - e->q[k]) > LPM_CONT) { return 0; } }
    return 1;
}
/* Vertex k des Vortick-Draws (xa, Kopf an pa) entspricht Vertex k des Tick-Draws (xb, Kopf an pb)? Gleiche Vertexzahl, jeder
 * Kopf-Vertex von N war auch im Vortick Kopf-Vertex (im Abschuss-Tick liegt das ganze Band am Kopf), und die Kopf-Vertices
 * behalten ihre Lage zum Geschoss: Weg im Bezugsraum des Geschosses hoechstens ICM_PAIR_REL des Kopf-Abstands - dieselbe Strenge
 * wie die Paar-Regel W653 ("dasselbe Objekt, wenn es im ruhenden Bezugsraum hoechstens 0,2 wandert"). 1 = ja. */
static int lpm_corr(const double (*xa)[3], unsigned long long ma, const float pa[3], double rhoa, const double (*xb)[3],
                    unsigned long long mb, const float pb[3], double rhob, unsigned n)
{
    unsigned k;
    if (n > 64u || (mb & ~ma) != 0ull || fabs(rhoa - rhob) > ICM_PAIR_REL * rhob) { return 0; }
    for (k = 0; k < n; k++) {
        double d = 0.0;
        int j;
        if (!(mb & (1ull << k))) { continue; }
        for (j = 0; j < 3; j++) { const double v = (xb[k][j] - pb[j]) - (xa[k][j] - pa[j]); d += v * v; }
        if (sqrt(d) > ICM_PAIR_REL * rhob) { return 0; }
    }
    return 1;
}
#endif
