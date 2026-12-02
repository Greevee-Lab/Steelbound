/* render_zft.c - W569 LOC-ZFIGHT (#150), nur Diagnose (loc_zft_diag Bit 2, Standard aus).
 * Mehrlagen-Draws derselben Geometrie (gleiche Objektraum-Positionen der ersten vier Vertices,
 * gleiche Vertexzahl, gleiches Ziel) im selben Spielbild: Die NV2A rechnet dieselbe Geometrie in
 * jedem Durchgang bitgleich (gleiche DP4-Folge), der LEQUAL-Test des zweiten Durchgangs trifft
 * exakt. Hier wird je Paar die Tiefe der ersten vier Vertices so berechnet, wie sie die GPU sieht
 * (Ausgabe-Vertex x mvp, z/w), und in D24-Schritten verglichen. Abweichung 0 = bitgleich,
 * 1..63 = Mehrlagen-Paar mit Rundungsunterschied (Z-Fighting-Kandidat), groesser = andere Lage.
 * Zeilen LOCZFT pair (erste Kandidaten) und LOCZFT sum (alle 300 Spielbilder). */
#include "render_int.h"
#include "render_interp_cam.h" /* W656: icm_mul */
#include "sb_profile.h" /* g_sba_loc */
#include <math.h>

unsigned fx_nv(unsigned m, unsigned def); /* render_fx.c */
extern unsigned m3d_zenable, rs_dmask, rs_cmask;

#define ZFT_N 2048u
typedef struct {
    unsigned key, f, idx, vs, ps, xp, em, rhw, zf, dm, tgt, n, mh;
    double z[4];
} zft_ent_t;
static zft_ent_t g_zft[ZFT_N];
static unsigned g_zft_n, g_zft_f = 0xFFFFFFFFu, g_zft_idx;
static unsigned g_zft_pairs, g_zft_eq, g_zft_le1, g_zft_le8, g_zft_le63, g_zft_far, g_zft_nlog, g_zft_lastsum;
static unsigned g_zft_mix; /* Kandidaten mit unterschiedlichem Pfad (em/rhw) */

static unsigned zft_hash(const float *p, unsigned nb, unsigned h)
{
    const unsigned char *b = (const unsigned char *)p;
    unsigned i;
    for (i = 0; i < nb; i++) { h = (h ^ b[i]) * 16777619u; }
    return h;
}

static void zft_depth(const im_vertex_t *v, unsigned n, const float *m, double *z)
{
    unsigned q;
    for (q = 0; q < 4u; q++) {
        const float *p = v[q < n ? q : n - 1u].pos;
        double Z = (double)p[0] * m[2] + (double)p[1] * m[6] + (double)p[2] * m[10] + (double)p[3] * m[14];
        double W = (double)p[0] * m[3] + (double)p[1] * m[7] + (double)p[2] * m[11] + (double)p[3] * m[15];
        z[q] = (W > 1e-9) ? Z / W * 16777215.0 : -1.0;
    }
}

/* raw: Objektraum-Positionen (g_im_buf[q][0], je 4 float im Abstand stride Floats). */
void zft_note(const im_vertex_t *v, unsigned n, const float *raw, unsigned stride, int rhw, int em, const float *mvp)
{
    zft_ent_t *e = NULL, *o = NULL;
    unsigned key, i, tgt;
    double z[4], dmax = 0.0;
    if (!g_sba_loc || !(g_cfg.loc_zft_diag & 2) || !v || n < 3u || !raw || !mvp) { return; }
    if (g_present_no != g_zft_f) { g_zft_f = g_present_no; g_zft_n = 0; g_zft_idx = 0; }
    g_zft_idx++;
    if (!m3d_zenable || rs_cmask == 0u) { return; } /* ohne Tiefentest bzw. Tiefen-Vorpass ohne Farbe: kein Mehrlagen-Fall */
    tgt = (unsigned)(g_rtt_bound + 1);
    key = 2166136261u;
    for (i = 0; i < 4u; i++) { key = zft_hash(raw + (size_t)(i < n ? i : n - 1u) * stride, 12u, key); }
    key = (key ^ n) * 16777619u ^ (tgt * 2654435761u);
    zft_depth(v, n, mvp, z);
    for (i = 0; i < g_zft_n; i++) { if (g_zft[i].key == key) { o = &g_zft[i]; break; } }
    if (!o) {
        if (g_zft_n >= ZFT_N) { return; }
        e = &g_zft[g_zft_n++];
        e->key = key; e->f = g_present_no; e->idx = g_zft_idx; e->vs = g_im_shader; e->ps = g_im_pshader;
        e->xp = sb_tex_xptr(); e->em = (unsigned)em; e->rhw = (unsigned)rhw; e->zf = fx_nv(0x354u, 0x203u) & 0xFFFFu;
        e->dm = rs_dmask; e->tgt = tgt; e->n = n; e->mh = zft_hash(mvp, 64u, 2166136261u); memcpy(e->z, z, sizeof z);
        return;
    }
    for (i = 0; i < 4u; i++) {
        double d = fabs(z[i] - o->z[i]);
        if (z[i] < 0.0 || o->z[i] < 0.0) { d = 1e9; }
        if (d > dmax) { dmax = d; }
    }
    g_zft_pairs++;
    if (dmax == 0.0) { g_zft_eq++; }
    else if (dmax <= 1.0) { g_zft_le1++; }
    else if (dmax <= 8.0) { g_zft_le8++; }
    else if (dmax < 64.0) { g_zft_le63++; }
    else { g_zft_far++; }
    if (dmax > 0.0 && dmax < 64.0) {
        unsigned mh = zft_hash(mvp, 64u, 2166136261u);
        if (o->em != (unsigned)em || o->rhw != (unsigned)rhw) { g_zft_mix++; }
        if (g_zft_nlog < 80u && dmax <= 2.0) {
            double P22 = 0.0, P32 = 0.0, nr = 0.0, fr = 0.0;
            g_zft_nlog++;
            if (fabs(mvp[3]) + fabs(mvp[7]) + fabs(mvp[11]) > 1e-12) { /* Perspektive: col2 = P22*col3 + P32*e4 */
                int k = (fabs(mvp[11]) >= fabs(mvp[7]) && fabs(mvp[11]) >= fabs(mvp[3])) ? 11 : (fabs(mvp[7]) >= fabs(mvp[3]) ? 7 : 3);
                P22 = (double)mvp[k - 1] / (double)mvp[k];
                P32 = (double)mvp[14] - P22 * (double)mvp[15];
                if (P22 != 0.0) { nr = -P32 / P22; }
                if (P22 != 1.0) { fr = nr * P22 / (P22 - 1.0); }
            }
            HLOG_I("LOCZFT pair f=%u i=%u/%u n=%u tgt=%u dz24=%.2f z24=[%.1f,%.1f,%.1f,%.1f] A:vs=0x%X ps=0x%X xp=0x%X em=%u rhw=%u zf=0x%X dm=%u B:vs=0x%X ps=0x%X xp=0x%X em=%d rhw=%d zf=0x%X dm=%u mvp_gleich=%d near=%.4g far=%.4g",
                   g_present_no, o->idx, g_zft_idx, n, tgt, dmax, z[0], z[1], z[2], z[3], o->vs, o->ps, o->xp, o->em, o->rhw,
                   o->zf, o->dm, g_im_shader, g_im_pshader, sb_tex_xptr(), em, rhw, fx_nv(0x354u, 0x203u) & 0xFFFFu, rs_dmask,
                   mh == o->mh, nr, fr);
        }
    }
    if (g_present_no - g_zft_lastsum >= 300u) {
        g_zft_lastsum = g_present_no;
        HLOG_I("LOCZFT sum f=%u Paare=%u gleich=%u d<=1:%u d<=8:%u d<64:%u weit=%u Pfadwechsel=%u",
               g_present_no, g_zft_pairs, g_zft_eq, g_zft_le1, g_zft_le8, g_zft_le63, g_zft_far, g_zft_mix);
    }
}

/* ---------- W656 LOC-ZFIGHT (#192), loc_zft_diag Bit 8: Tiefenrauschen der Zeichenmatrizen im Zwischenbild ----------
 * Je Welt-Draw mit Kamera-Abbildung (ic_mats: mvp * X * Y, X = D/E des Kamera-Modells, Y = Sicht-Korrektur C) die Tiefe der
 * vier Bezugs-Vertices (pref, Objektraum) unter
 *   exakt : mvp * X * Y in double (Bezug),
 *   neu   : der gezeichneten Matrix (eine Rundung, icm_draw_mat),
 *   alt   : der float-Kette bis W655 (mvp * X in float, dann * Y in float).
 * Mass fuer Z-Fighting: Tiefenfehler als relativer Abstandsfehler dw/w = dz / (A - z) (z = A - B/w entlang des Sehstrahls,
 * A = Grenzwert der Tiefe in der Ferne aus der Matrix). Zwei Flaechen im Abstand s kippen ab s/d < dw/w. Getrennt nach
 * Entfernung in Nahebenen-Einheiten k = 1/(A - z): nah < 100, mittel 100..1000, fern >= 1000 (LoC Near 50: 5 000 / 50 000 Einheiten).
 * Zeile LOCZFT zprec je 4000 Draws: je Klasse Punkte, Mittel und p99 in ppm (1e-6), alt gegen neu. */
#define ZP_NB 96 /* Klassen 2^(b/4 - 10) ppm, b = 0..95: 0,001 .. ~16 000 ppm */
static struct { unsigned n[3], h[3][2][ZP_NB]; double s[3][2]; } g_zp;
static unsigned g_zp_draws;
static SRWLOCK g_zp_lk = SRWLOCK_INIT;

static void zp_f32mul(float r[16], const float a[16], const double *b)
{
    float bf[16];
    int i, j;
    for (i = 0; i < 16; i++) { bf[i] = (float)b[i]; }
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            r[i * 4 + j] = a[i * 4 + 0] * bf[0 * 4 + j] + a[i * 4 + 1] * bf[1 * 4 + j] + a[i * 4 + 2] * bf[2 * 4 + j] +
                           a[i * 4 + 3] * bf[3 * 4 + j];
        }
    }
}
static double zp_zw(const double v[4], const double *M, const float *Mf)
{
    double z = 0.0, w = 0.0;
    int k;
    for (k = 0; k < 4; k++) {
        const double mz = M ? M[k * 4 + 2] : (double)Mf[k * 4 + 2], mw = M ? M[k * 4 + 3] : (double)Mf[k * 4 + 3];
        z += v[k] * mz; w += v[k] * mw;
    }
    return w > 1e-9 ? z / w : -1.0;
}
static int zp_bin(double ppm)
{
    int b = ppm > 0.0 ? (int)floor(4.0 * (log(ppm) / log(2.0) + 10.0)) : 0;
    return b < 0 ? 0 : (b >= ZP_NB ? ZP_NB - 1 : b);
}
static double zp_p99(const unsigned *h, unsigned n)
{
    unsigned k, c = 0, lim = (unsigned)(0.99 * (double)n);
    for (k = 0; k < (unsigned)ZP_NB; k++) { c += h[k]; if (c > lim) { return pow(2.0, (double)(k + 1) / 4.0 - 10.0); } }
    return pow(2.0, (double)ZP_NB / 4.0 - 10.0);
}

void zft_prec_note(const float mvp[16], const double *X, const double *Y, const float drawn[16], const float pref[4][4])
{
    double ex[16], v[4], A;
    float old[16], t1[16];
    unsigned q, k;
    int r, rb = 0;
    if (!g_sba_loc || !(g_cfg.loc_zft_diag & 8) || (!X && !Y)) { return; }
    for (k = 0; k < 16; k++) { ex[k] = (double)mvp[k]; }
    if (X) { icm_mul(ex, ex, X); }
    if (Y) { icm_mul(ex, ex, Y); }
    for (r = 1; r < 3; r++) { if (fabs(ex[r * 4 + 3]) > fabs(ex[rb * 4 + 3])) { rb = r; } }
    if (fabs(ex[rb * 4 + 3]) < 1e-12) { return; } /* ohne Perspektive kein Abstandsmass */
    A = ex[rb * 4 + 2] / ex[rb * 4 + 3];
    if (X) { zp_f32mul(t1, mvp, X); } else { memcpy(t1, mvp, sizeof t1); }
    if (Y) { zp_f32mul(old, t1, Y); } else { memcpy(old, t1, sizeof old); }
    AcquireSRWLockExclusive(&g_zp_lk);
    for (q = 0; q < 4u; q++) {
        double ze, g, d[2];
        int j, c;
        for (j = 0; j < 4; j++) { v[j] = (double)pref[q][j]; }
        ze = zp_zw(v, ex, NULL);
        g = A - ze;
        if (!(ze > 0.0 && ze < 1.0) || !(g > 1e-9)) { continue; } /* nur sichtbare Tiefe vor der Fernebene */
        c = (1.0 / g < 100.0) ? 0 : (1.0 / g < 1000.0 ? 1 : 2);
        d[0] = fabs(zp_zw(v, NULL, old) - ze) / g * 1e6;
        d[1] = fabs(zp_zw(v, NULL, drawn) - ze) / g * 1e6;
        for (j = 0; j < 2; j++) { g_zp.h[c][j][zp_bin(d[j])]++; g_zp.s[c][j] += d[j]; }
        g_zp.n[c]++;
    }
    if (++g_zp_draws >= 4000u) {
        double mo[3], mn[3], po[3], pn[3];
        int c;
        for (c = 0; c < 3; c++) {
            const double n = g_zp.n[c] ? (double)g_zp.n[c] : 1.0;
            mo[c] = g_zp.s[c][0] / n; mn[c] = g_zp.s[c][1] / n;
            po[c] = g_zp.n[c] ? zp_p99(g_zp.h[c][0], g_zp.n[c]) : 0.0; pn[c] = g_zp.n[c] ? zp_p99(g_zp.h[c][1], g_zp.n[c]) : 0.0;
        }
        HLOG_I("LOCZFT zprec Draws=%u | relativer Abstandsfehler ppm alt (float-Kette) -> neu (eine Rundung), Mittel/p99: "
               "nah n=%u %.2f/%.2f -> %.2f/%.2f | mittel n=%u %.2f/%.2f -> %.2f/%.2f | fern n=%u %.2f/%.2f -> %.2f/%.2f",
               g_zp_draws, g_zp.n[0], mo[0], po[0], mn[0], pn[0], g_zp.n[1], mo[1], po[1], mn[1], pn[1], g_zp.n[2], mo[2], po[2],
               mn[2], pn[2]);
        memset(&g_zp, 0, sizeof g_zp);
        g_zp_draws = 0;
    }
    ReleaseSRWLockExclusive(&g_zp_lk);
}

