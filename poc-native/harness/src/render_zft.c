/* render_zft.c - W569 LOC-ZFIGHT (#150), nur Diagnose (loc_zft_diag Bit 2, Standard aus).
 * Mehrlagen-Draws derselben Geometrie (gleiche Objektraum-Positionen der ersten vier Vertices,
 * gleiche Vertexzahl, gleiches Ziel) im selben Spielbild: Die NV2A rechnet dieselbe Geometrie in
 * jedem Durchgang bitgleich (gleiche DP4-Folge), der LEQUAL-Test des zweiten Durchgangs trifft
 * exakt. Hier wird je Paar die Tiefe der ersten vier Vertices so berechnet, wie sie die GPU sieht
 * (Ausgabe-Vertex x mvp, z/w), und in D24-Schritten verglichen. Abweichung 0 = bitgleich,
 * 1..63 = Mehrlagen-Paar mit Rundungsunterschied (Z-Fighting-Kandidat), groesser = andere Lage.
 * Zeilen LOCZFT pair (erste Kandidaten) und LOCZFT sum (alle 300 Spielbilder). */
#include "render_int.h"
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
