/* render_interp_proj.c - W762 PROJ-INTERP (GitHub #241): Geschoss-Draws ueber die Geschossliste des Spiels zuordnen (nur LoC).
 *
 * li_proj_attach (Swap, nach li_smooth_apply): Stand der Geschossliste dieses Ticks (loc_proj_peek, Spiel-Thread vor dem Feld-Warten)
 * an die Liste haengen und jeden Welt-Draw (law 1, bis 64 Vertices) kennzeichnen, der genau ein Geschoss an seinem Kopf traegt
 * (lpm_head: die naechsten Vertices liegen gleich weit und symmetrisch um die Lage des Geschosses).
 * ip_proj_reserve (ip_match, vor der Bild-Zuordnung): Partner im Vortick = Draw gleicher Signatur und Vertexzahl am selben Geschoss
 * (lpm_same: gleicher Eintrag, Vortick-Lage +0x80 in Tick N = Lage +0xB0 in Tick N-1, Ticks aufeinanderfolgend), genau einer, und
 * Vertex k entspricht Vertex k (lpm_corr). Der Bildweg (interp_maxjump) und die Weltpunkt-Pruefung (W623/W744) entfallen fuer
 * dieses Paar - der Weg ist die Bewegung des Geschosses laut Spiel; alle anderen Regeln (Augenebene W721, Ablage W264) bleiben.
 * Neue und verschwundene Geschosse (Abschuss, Einschlag) haben keinen Partner und bleiben wie bisher. Nur lesen, Darstellung. */
#include "render_interp_int.h"
#include "render_interp_proj.h"

#define LP_NMAX 64u /* Vertices je Geschoss-Draw (Baender 12/18, Kopf-Maske 64 Bit) */

/* W = mvp * VP^-1 (1 = affin: Welt-Draw) */
static int lp_world(const ip_op_t *o, const double VPi[16], double W[16])
{
    int r, c;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++)
            W[r * 4 + c] = (double)o->mvp[r * 4] * VPi[c] + (double)o->mvp[r * 4 + 1] * VPi[4 + c] + (double)o->mvp[r * 4 + 2] * VPi[8 + c] +
                           (double)o->mvp[r * 4 + 3] * VPi[12 + c];
    return fabs(W[3]) + fabs(W[7]) + fabs(W[11]) + fabs(W[15] - 1.0) < ICM_AFFINE_TOL;
}
/* Vertices des Draws in der Welt (ip_vpos fuer n > 4, sonst die Bezuege = alle Vertices). 0 = nicht verfuegbar. */
static int lp_verts(const ip_list_t *L, const ip_op_t *o, const double VPi[16], double (*x)[3])
{
    const int li = (int)(L - g_ipl);
    double W[16];
    unsigned k;
    int c;
    if (o->nsv < 2u || o->nsv > LP_NMAX || !lp_world(o, VPi, W)) { return 0; }
    if (o->nsv > 4u && (!ip_vpos[li] || o->vstart + o->nsv > ip_vposcap[li])) { return 0; }
    for (k = 0; k < o->nsv; k++) {
        const float *p = o->nsv <= 4u ? o->pref[k] : ip_vpos[li][o->vstart + k];
        for (c = 0; c < 3; c++) { x[k][c] = p[0] * W[c] + p[1] * W[4 + c] + p[2] * W[8 + c] + p[3] * W[12 + c]; }
    }
    return 1;
}

/* Zaehler (Render-Thread): Paare ueber das Geschoss, Zeile INTERP proj762 je 600 Paar-Listen */
static unsigned s_np, s_npairs, s_ntag, s_ncorr, s_namb;

void li_proj_attach(ip_list_t *L)
{
    static loc_proj_pub_t pb;
    static double x[LP_NMAX][3];
    double VPi[16];
    unsigned i, k;
    L->pj_ok = 0;
    L->pj_n = 0;
    for (i = 0; i < L->nops; i++) { L->ops[i].pj = 0; L->ops[i].pjm = -1; }
    if (!g_sba_loc || !L->cam_ok || !loc_proj_peek(&pb) || !pb.seq || !icm_inv(VPi, L->cam_vp)) { return; }
    L->pj_gt = pb.gtick;
    L->pj_n = (unsigned)(pb.n > 0 ? pb.n : 0);
    memcpy(L->pj_e, pb.e, L->pj_n * sizeof L->pj_e[0]);
    L->pj_ok = 1;
    if (!L->pj_n) { return; }
    for (i = 0; i < L->nops; i++) {
        ip_op_t *o = &L->ops[i];
        double lo[3] = { 1e300, 1e300, 1e300 }, hi[3] = { -1e300, -1e300, -1e300 }, rho = 0.0, rb = 0.0;
        unsigned long long m = 0ull, mb = 0ull;
        unsigned kb = 0, nb = 0, v;
        int c;
        if (o->kind != IP_DRAW || !o->cls || o->law != 1u || o->lsk || !lp_verts(L, o, VPi, x)) { continue; }
        for (v = 0; v < o->nsv; v++) {
            const double t = lpm_ulp8(x[v]); /* Huelle bis auf Rundung (ein geschrumpftes Band ist in zwei Achsen flach) */
            for (c = 0; c < 3; c++) { lo[c] = fmin(lo[c], x[v][c] - t); hi[c] = fmax(hi[c], x[v][c] + t); }
        }
        for (k = 0; k < L->pj_n && nb < 2u; k++) {
            const float *p = L->pj_e[k].p; /* der Kopf-Schwerpunkt liegt in der Huelle der Vertices */
            if (p[0] < lo[0] || p[0] > hi[0] || p[1] < lo[1] || p[1] > hi[1] || p[2] < lo[2] || p[2] > hi[2]) { continue; }
            if (lpm_head((const double (*)[3])x, o->nsv, p, &rho, &m)) { nb++; kb = k; rb = rho; mb = m; }
        }
        if (nb == 1u) { o->pj = (unsigned short)(kb + 1u); o->pjk = mb; o->pjr = (float)rb; s_ntag++; }
    }
}

/* ip_match, nach dem Freigeben von A (taken = 0), vor der Bild-Zuordnung: Partner ueber das Geschoss vormerken (o->pjm, A taken). */
void ip_proj_reserve(ip_list_t *A, ip_list_t *B)
{
    static double xa[LP_NMAX][3], xb[LP_NMAX][3];
    double VA[16], VB[16];
    unsigned i, j;
    int inv = 0;
    for (i = 0; i < B->nops; i++) { B->ops[i].pjm = -1; }
    if (!g_sba_loc || !A->pj_ok || !B->pj_ok || B->pj_gt != A->pj_gt + 1u) { return; }
    for (i = 0; i < B->nops; i++) {
        ip_op_t *o = &B->ops[i];
        int ka = -1, found = -1;
        if (o->kind != IP_DRAW || !o->pj || o->pj > B->pj_n) { continue; }
        for (j = 0; j < A->pj_n && ka < 0; j++) {
            if (lpm_same(&A->pj_e[j], A->pj_gt, &B->pj_e[o->pj - 1u], B->pj_gt)) { ka = (int)j; }
        }
        if (ka < 0) { continue; } /* neues Geschoss (bzw. Eintrag neu belegt): kein Partner ueber das Spiel */
        for (j = 0; j < A->nops; j++) {
            const ip_op_t *a = &A->ops[j];
            if (a->kind != IP_DRAW || a->pj != (unsigned short)(ka + 1) || a->sig != o->sig || a->nsv != o->nsv) { continue; }
            if (found >= 0) { found = -2; break; }
            found = (int)j;
        }
        if (found == -2) { s_namb++; continue; }
        if (found < 0 || A->ops[found].taken) { continue; }
        if (!inv) { inv = icm_inv(VA, A->cam_vp) && icm_inv(VB, B->cam_vp) ? 1 : -1; }
        if (inv < 0 || !lp_verts(A, &A->ops[found], VA, xa) || !lp_verts(B, o, VB, xb) ||
            !lpm_corr((const double (*)[3])xa, A->ops[found].pjk, A->pj_e[ka].p, A->ops[found].pjr, (const double (*)[3])xb, o->pjk,
                      B->pj_e[o->pj - 1u].p, o->pjr, o->nsv)) {
            s_ncorr++;
            continue;
        }
        A->ops[found].taken = 1;
        o->pjm = found;
        o->match = found; /* entschieden: ip_inst_closer (W91) zaehlt ihn nicht als offenen Draw */
        s_np++;
    }
    if (++s_npairs >= 600u) {
        HLOG_I("INTERP proj762: listen=%u geschoss_draws=%u paare_ueber_spiel=%u ohne_entsprechung=%u mehrdeutig=%u", s_npairs, s_ntag, s_np,
               s_ncorr, s_namb);
        s_npairs = s_ntag = s_np = s_ncorr = s_namb = 0;
    }
}

/* ---------- DIAG loc_proj_diag (Bit 1: Zeile LOCPROJ je 600 Listen, Bit 2: Detailzeilen LOCPROJ d) ----------
 * Geschoss-Draws nach dem Ergebnis von ip_match: ueber das Spiel gepaart (gelerpt), sonst Grund (neu, gehalten). */
enum { LPC_NEU, LPC_SPIEL, LPC_LERP, LPC_HALT, LPC_N };
static const char *const lpc_name[LPC_N] = { "neu", "paar_spiel", "lerp_bild", "gehalten" };
static unsigned s_c[3][LPC_N], s_ent[3], s_ent_draw[3], s_cont[3], s_lists, s_det;

void ip_proj_note(const ip_list_t *A, const ip_list_t *B)
{
    unsigned i, k, j;
    if (!g_cfg.loc_proj_diag || !g_sba_loc) { return; }
    s_lists++;
    if (B->pj_ok) {
        for (k = 0; k < B->pj_n; k++) {
            const unsigned art = B->pj_e[k].art > 1u ? 2u : B->pj_e[k].art;
            int drawn = 0, cont = 0;
            s_ent[art]++;
            for (i = 0; i < B->nops && !drawn; i++) { drawn = B->ops[i].pj == k + 1u; }
            if (drawn) { s_ent_draw[art]++; }
            for (j = 0; A->pj_ok && j < A->pj_n && !cont; j++) { cont = lpm_same(&A->pj_e[j], A->pj_gt, &B->pj_e[k], B->pj_gt); }
            if (cont) { s_cont[art]++; }
        }
    }
    for (i = 0; i < B->nops; i++) {
        const ip_op_t *o = &B->ops[i];
        unsigned art;
        int cls;
        if (o->kind != IP_DRAW || !o->pj) { continue; }
        art = B->pj_e[o->pj - 1u].art > 1u ? 2u : B->pj_e[o->pj - 1u].art;
        cls = o->pjm >= 0 && o->flag ? LPC_SPIEL : o->flag ? LPC_LERP : o->match < 0 ? LPC_NEU : LPC_HALT;
        s_c[art][cls]++;
        if ((g_cfg.loc_proj_diag & 2) && cls == LPC_HALT && B->pj_gt >= 2600u) { /* DIAG: warum gehalten? Partner im Vortick (Bild-Zuordnung) */
            static unsigned s_hn;
            const ip_op_t *a = (o->match >= 0 && (unsigned)o->match < A->nops) ? &A->ops[o->match] : NULL;
            const loc_proj_ent_t *e = &B->pj_e[o->pj - 1u];
            int cont = 0;
            for (j = 0; A->pj_ok && j < A->pj_n && !cont; j++) { cont = lpm_same(&A->pj_e[j], A->pj_gt, e, B->pj_gt); }
            if (s_hn++ < 60u) {
                HLOG_I("LOCPROJ h gt=%u i=%u art=%u n=%u why=%s weg=%.0f dasselbe=%d | a: i=%d pj=%u n=%u sig=%d", B->pj_gt, i, e->art, o->nv,
                       pr_why(o->why), sqrt(((double)e->p[0] - e->q[0]) * ((double)e->p[0] - e->q[0]) + ((double)e->p[1] - e->q[1]) * ((double)e->p[1] - e->q[1]) +
                                            ((double)e->p[2] - e->q[2]) * ((double)e->p[2] - e->q[2])), cont, o->match, a ? a->pj : 0u, a ? a->nv : 0u,
                       a ? a->sig == o->sig : -1);
            }
        }
        if ((g_cfg.loc_proj_diag & 2) && s_det < 400u) {
            const loc_proj_ent_t *e = &B->pj_e[o->pj - 1u];
            s_det++;
            HLOG_I("LOCPROJ d f=%u gt=%u i=%u ent=%08X art=%u wid=%u n=%u rho=%.1f why=%s flag=%u kfix=%u exr=%u match=%d pjm=%d klasse=%s w=%.0f",
                   B->frame, B->pj_gt, i, e->ent, e->art, e->wid, o->nv, (double)o->pjr, pr_why(o->why), o->flag, o->kfix, o->exr, o->match,
                   o->pjm, lpc_name[cls], (double)o->rn[0][2]);
        }
    }
    if (s_lists >= 600u) {
        HLOG_I("LOCPROJ listen=%u geschosse=%u/%u/%u (haupt/neben/sonst) mit_kopf_draw=%u/%u/%u dieselben_wie_vortick=%u/%u/%u", s_lists,
               s_ent[0], s_ent[1], s_ent[2], s_ent_draw[0], s_ent_draw[1], s_ent_draw[2], s_cont[0], s_cont[1], s_cont[2]);
        for (k = 0; k < 3; k++) {
            HLOG_I("LOCPROJ art=%s %s=%u %s=%u %s=%u %s=%u", k == 0 ? "haupt" : k == 1 ? "neben" : "sonst", lpc_name[0], s_c[k][0], lpc_name[1],
                   s_c[k][1], lpc_name[2], s_c[k][2], lpc_name[3], s_c[k][3]);
        }
        s_lists = 0;
        memset(s_c, 0, sizeof s_c); memset(s_ent, 0, sizeof s_ent); memset(s_ent_draw, 0, sizeof s_ent_draw); memset(s_cont, 0, sizeof s_cont);
    }
}
