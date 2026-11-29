/* render_interp_audit.c - W594 INTERP-ALL: Zwischenbild-Audit (interp_audit), Konstanten-Phase t (interp_clerp) und
 * Farb-/UV-Phase t des IM-Pfads (interp_alerp). Regeln und Status: render_interp_audit.h. */
#include "render_interp_int.h"

/* ---------- Audit ---------- */
static unsigned ia_cnt[IA_K_N][IA_IN_N][IA_S_N];
static unsigned ia_why[IA_K_N][IP_W_N];
static unsigned ia_exr[IA_K_N][3]; /* exakt trotz Zuordnung: W429 exr 1 interp_pass, 2 Ablage, sonst */
static unsigned ia_vreg[256], ia_vregh[256], ia_preg[32], ia_pregh[32];
static unsigned ia_ticks, ia_nomirror, ia_ncopy, ia_nfxt, ia_ex;
static unsigned long long ia_cbytes;
static unsigned ia_nhlerp, ia_nhist, ia_nnohist; /* Register per Verlauf N-2 interpolierbar; Draws mit/ohne Verlauf */
static unsigned ia_ncp_diff, ia_ncp_alt, ia_ncp_ref, ia_nreg_int, ia_nreg_jump, ia_nreg_own; /* Konstanten-Partner; gehaltene Register nach Grund */

/* Konstanten-Partner (W594): Index der Op in A, deren Konstanten-Fenster zur Phase t gegen Op i von B laeuft. Normal der
 * Geometrie-Partner o->match. Hat dieser einen anderen Shader (VS/PS) oder andere Fenstergroessen, gilt:
 *  1. Mehrpass (dieselbe Geometrie mehrfach mit verschiedenen Shadern, Durchgaenge ueber Kreuz gepaart): in der Naehe die
 *     Op mit gleicher Geometrie (gkey), gleichem Ziel und gleichem Shader.
 *  2. Matrix-Spender (LoC-Gelaende: Tick N in 600-Vertex-Stuecke zerlegt, Partner ist ein grosser Draw anderen Shaders,
 *     der nur die Kamera-Matrix liefert - Kamera-Fit rzb/rzm): Shader-Gruppe. Je Tick und Gruppe (gleicher VS, PS,
 *     Fenstergroessen, Tick-Puffer) gilt ein Register als global, wenn es in allen Draws der Gruppe bitgleich ist (Kamera,
 *     Licht, Nebel, Sonne). Partner = erster Draw der Gruppe in A; interpoliert werden nur Register, die in A UND B global
 *     sind (*pga/*pgb gesetzt). Draw-eigene Register (Lage des Stuecks, Material) bleiben Tick N.
 *  3. sonst Geometrie-Partner (Fenster passen nicht -> Register gehalten).
 * *diff = 1, wenn der Geometrie-Partner nicht passte. */
#define IA_CP_RANGE 24
#define IA_GMIN 3
static int ia_cp_same(const ip_op_t *c, const ip_op_t *o)
{
    return c->kind == IP_DRAW && c->rq && c->rqr.vs == o->rqr.vs && c->rqr.ps == o->rqr.ps &&
           c->rqr.vnum == o->rqr.vnum && c->rqr.pnum == o->rqr.pnum;
}

/* Shader-Gruppen eines Ticks (fuer 2.). glob[r]: VS-Register r (r < vn) bzw. PS-Register r - vn global. */
static int ia_grow(void **p, unsigned *cap, unsigned need, size_t el);
static ia_grp_t *ia_grp_find0(const ia_gtab_t *T, const ip_op_t *o)
{
    unsigned k;
    for (k = 0; k < T->ng; k++) {
        ia_grp_t *g = (ia_grp_t *)&T->g[k];
        if (g->vs == (const void *)o->rqr.vs && g->ps == (const void *)o->rqr.ps && g->vn == o->rqr.vnum && g->pn == o->rqr.pnum) { return g; }
    }
    return NULL;
}
static const ia_grp_t *ia_grp_find(const ia_gtab_t *T, const ip_op_t *o)
{
    return T && T->ok ? ia_grp_find0(T, o) : NULL;
}
void ia_gtab_build(ia_gtab_t *T, const ip_list_t *L)
{
    unsigned i;
    if (T->ok && T->ser == L->serial) { return; }
    T->ok = 0; T->ng = 0; T->use = 0;
    if (!L->rqcm_ok) { return; }
    for (i = 0; i < L->nops; i++) {
        const ip_op_t *o = &L->ops[i];
        ia_grp_t *g;
        const float *w, *v0, *p0, *pw;
        if (o->kind != IP_DRAW || !o->rq || o->rqr.cbuf != L->rqc || o->rqr.vfirst + o->rqr.vnum > L->rqcmcap ||
            o->rqr.pfirst + o->rqr.pnum > L->rqcmcap) { continue; }
        g = ia_grp_find0(T, o);
        if (!g) {
            if (T->ng >= IA_NGRP) { continue; }
            if (!ia_grow((void **)&T->mem, &T->memcap, T->use + o->rqr.vnum + o->rqr.pnum, 1u)) { return; }
            g = &T->g[T->ng++];
            g->vs = (const void *)o->rqr.vs; g->ps = (const void *)o->rqr.ps; g->vn = o->rqr.vnum; g->pn = o->rqr.pnum;
            g->first = i; g->n = 1; g->gofs = T->use;
            memset(T->mem + T->use, 1, o->rqr.vnum + o->rqr.pnum);
            T->use += o->rqr.vnum + o->rqr.pnum;
            continue;
        }
        g->n++;
        w = L->rqcm + (size_t)o->rqr.vfirst * 4u; v0 = L->rqcm + (size_t)L->ops[g->first].rqr.vfirst * 4u;
        pw = L->rqcm + (size_t)o->rqr.pfirst * 4u; p0 = L->rqcm + (size_t)L->ops[g->first].rqr.pfirst * 4u;
        ia_glob_upd(T->mem + g->gofs, w, v0, g->vn);
        ia_glob_upd(T->mem + g->gofs + g->vn, pw, p0, g->pn);
    }
    T->ser = L->serial;
    T->ok = 1;
}

int ia_cpart(const ip_list_t *A, const ip_list_t *B, unsigned i, const ia_gtab_t *ta, const ia_gtab_t *tb, int *diff,
             const ia_grp_t **pga, const ia_grp_t **pgb)
{
    const ip_op_t *o = &B->ops[i];
    const int m = o->match;
    int d;
    if (diff) { *diff = 0; }
    if (pga) { *pga = NULL; }
    if (pgb) { *pgb = NULL; }
    if (m < 0 || (unsigned)m >= A->nops) { return -1; }
    if (ia_cp_same(&A->ops[m], o)) { return m; }
    if (diff) { *diff = 1; }
    for (d = 1; d <= IA_CP_RANGE; d++) {
        int s;
        for (s = -1; s <= 1; s += 2) {
            const int j = m + s * d;
            const ip_op_t *c;
            if (j < 0 || (unsigned)j >= A->nops) { continue; }
            c = &A->ops[j];
            if (c->gkey == o->gkey && c->rtv == o->rtv && ia_cp_same(c, o)) { return j; }
        }
    }
    if (ta && tb && pga && pgb && o->rqr.cbuf == B->rqc) {
        const ia_grp_t *ga = ia_grp_find(ta, o), *gb = ia_grp_find(tb, o);
        if (ga && gb && ga->n >= IA_GMIN && gb->n >= IA_GMIN) { *pga = ga; *pgb = gb; return (int)ga->first; } /* global erst ab 3 Draws belastbar */
    }
    return m;
}
static volatile LONG ia_ser = -1, ia_busy, ia_frames, ia_frames_cl, ia_frames_al;
static ia_gtab_t ia_gta, ia_gtb; /* Audit: Shader-Gruppen A/B */

static int ia_bloom_op(const ip_list_t *B, unsigned i)
{
    unsigned j;
    for (j = 0; j < B->nbl; j++) { if (B->bl[j].op == i) { return 1; } }
    return 0;
}

static int ia_additive(ID3D11BlendState *bs)
{
    D3D11_BLEND_DESC d;
    if (!bs) { return 0; }
    ID3D11BlendState_GetDesc(bs, &d);
    return d.RenderTarget[0].BlendEnable && d.RenderTarget[0].DestBlend == D3D11_BLEND_ONE &&
           d.RenderTarget[0].BlendOp == D3D11_BLEND_OP_ADD;
}

static unsigned ia_mh(const float m[16])
{
    const unsigned *w = (const unsigned *)m;
    unsigned h = 2166136261u, k;
    for (k = 0; k < 16u; k++) { h = (h ^ w[k]) * 16777619u; }
    return h ? h : 1u;
}

/* Haeufigste Matrix je Farbziel (Kamera des Ziels): bis 16 Ziele, je 64 Kandidaten (Rest zaehlt nicht). */
#define IA_NT 16
#define IA_NC 64
typedef struct { const void *rtv; unsigned h[IA_NC], n[IA_NC], nc, best; } ia_tg_t;

static void ia_dom(const ip_list_t *B, ia_tg_t *tg, unsigned *ntg)
{
    unsigned i, k;
    *ntg = 0;
    for (i = 0; i < B->nops; i++) {
        const ip_op_t *o = &B->ops[i];
        ia_tg_t *g = NULL;
        unsigned h;
        if (o->kind != IP_DRAW || !o->cls || !o->rtv) { continue; }
        for (k = 0; k < *ntg; k++) { if (tg[k].rtv == o->rtv) { g = &tg[k]; break; } }
        if (!g) {
            if (*ntg >= IA_NT) { continue; }
            g = &tg[(*ntg)++];
            memset(g, 0, sizeof *g);
            g->rtv = o->rtv;
        }
        h = ia_mh(o->mvp);
        for (k = 0; k < g->nc && g->h[k] != h; k++) {}
        if (k == g->nc) { if (g->nc >= IA_NC) { continue; } g->h[k] = h; g->n[k] = 0; g->nc++; }
        g->n[k]++;
    }
    for (k = 0; k < *ntg; k++) {
        unsigned j, bn = 0;
        tg[k].best = 0;
        for (j = 0; j < tg[k].nc; j++) { if (tg[k].n[j] > bn) { bn = tg[k].n[j]; tg[k].best = tg[k].h[j]; } }
    }
}

static int ia_kat(const ip_list_t *B, unsigned i, const ip_op_t *o, const ia_tg_t *tg, unsigned ntg)
{
    unsigned k;
    if (o->nolerp) { return IA_K_MFX; }
    if (ia_bloom_op(B, i)) { return IA_K_GLOW; }
    if (o->fxk || (o->has_tex & FXR_MASK)) { return IA_K_FX; }
    if (!o->cls) { return o->rtv == g_rtv ? IA_K_HUD : IA_K_MON2D; }
    if (!o->rtv && o->dsv) { return IA_K_SHADOW; }
    if (o->lsk || o->wlc == 6) { return IA_K_SKY; }
    if (ia_additive(o->bs)) { return IA_K_FX; }
    if (o->rtv == g_rtv) { return IA_K_BB3D; }
    for (k = 0; k < ntg; k++) {
        if (tg[k].rtv == o->rtv) { return ia_mh(o->mvp) == tg[k].best ? IA_K_WSTAT : IA_K_OBJ; }
    }
    return IA_K_OBJ;
}

/* Konstanten-Fenster eines gelerpten Shading-Draws vergleichen. Rueckgabe Status (vsc bzw. psc). */
static int ia_cmp_win(const float *p, const float *a, const float *b, const unsigned char *ma, const unsigned char *mb, unsigned n, int skip, int ps, int clerp, unsigned *nl_out)
{
    unsigned r, l = 0, h = 0;
    for (r = 0; r < n; r++) {
        int k;
        if ((int)r == skip) { continue; }
        k = ia_reg_kind3(p ? p + r * 4u : NULL, a + r * 4u, b + r * 4u);
        if (k == IA_R_SAME) { continue; }
        if (ma && !(ma[r] && mb[r])) { k = IA_R_OWN; } /* Shader-Gruppe: draw-eigenes Register -> halten */
        if (k == IA_R_HLERP) { ia_nhlerp++; }
        if (k == IA_R_INT) { ia_nreg_int++; } else if (k == IA_R_JUMP) { ia_nreg_jump++; } else if (k == IA_R_OWN) { ia_nreg_own++; }
        if (ps) { if (r < 32u) { ia_preg[r]++; if (!IA_LERPK(k)) { ia_pregh[r]++; } } }
        else if (r < 256u) { ia_vreg[r]++; if (!IA_LERPK(k)) { ia_vregh[r]++; } }
        if (IA_LERPK(k)) { l++; } else { h++; }
    }
    if (nl_out) { *nl_out = l; }
    if (!l && !h) { return IA_S_SAME; }
    if (!l) { return IA_S_HOLD; }
    if (!clerp) { return IA_S_TAKT; }
    return h ? IA_S_HOLD : IA_S_LERP;
}

int ia_clerp_tick(const ip_list_t *B)
{
    return g_cfg.interp_clerp && (g_cfg.interp_clerp != 2 || (B->frame & 1u));
}

int ia_alerp_tick(const ip_list_t *B)
{
    return g_cfg.interp_alerp && (g_cfg.interp_alerp != 2 || (B->frame & 1u));
}

/* IM-Draw: Farbe/UV im Zwischenbild interpolieren? (gleiche Vertexzahl, beide Hashes erfasst und verschieden) */
float ia_alerp_a(const ip_list_t *B, const ip_op_t *o, const ip_op_t *a)
{
    if (!ia_alerp_tick(B) || o->rq || o->nolerp || !o->ah || !a->ah || o->ah == a->ah) { return 0.0f; }
    if (!o->rzb && a->nv != o->nv) { return 0.0f; }
    return 1.0f;
}

static void ia_example(const ip_list_t *B, unsigned i, const ip_op_t *o, int kat, int in, const float *wp, const float *wa, const float *wb, unsigned n)
{
    char buf[1400];
    int p = 0, pass;
    unsigned r;
    static unsigned ex_in[IA_K_N][IA_IN_N];
    if (ex_in[kat][in] >= 4u) { return; }
    ex_in[kat][in]++;
    ia_ex++;
    if (wa && wb) for (pass = 0; pass < 2; pass++) { /* erst gehaltene Register (!), dann interpolierbare */
        for (r = 0; r < n && p < 1250; r++) {
            if (memcmp(wa + r * 4u, wb + r * 4u, 16) == 0) { continue; }
            const int kk = ia_reg_kind3(wp ? wp + r * 4u : NULL, wa + r * 4u, wb + r * 4u);
            if (IA_LERPK(kk) != (pass == 1)) { continue; }
            p += _snprintf_s(buf + p, sizeof buf - (size_t)p, _TRUNCATE, " c%u(", r);
            if (wp) {
                p += _snprintf_s(buf + p, sizeof buf - (size_t)p, _TRUNCATE, "%.4g,%.4g,%.4g,%.4g->",
                                 (double)wp[r * 4u], (double)wp[r * 4u + 1u], (double)wp[r * 4u + 2u], (double)wp[r * 4u + 3u]);
            }
            p += _snprintf_s(buf + p, sizeof buf - (size_t)p, _TRUNCATE, "%.4g,%.4g,%.4g,%.4g->%.4g,%.4g,%.4g,%.4g)%s",
                             (double)wa[r * 4u], (double)wa[r * 4u + 1u], (double)wa[r * 4u + 2u], (double)wa[r * 4u + 3u],
                             (double)wb[r * 4u], (double)wb[r * 4u + 1u], (double)wb[r * 4u + 2u], (double)wb[r * 4u + 3u],
                             IA_LERPK(kk) ? (kk == IA_R_HLERP ? "~" : "") : "!");
        }
    }
    buf[p < (int)sizeof buf ? p : (int)sizeof buf - 1] = 0;
    HLOG_I("INTERPAUDIT bsp f=%u op=%u kat=%s in=%s n=%u why=%u tex=0x%X fxk=%u%s", B->frame, i, k_ia_kat[kat], k_ia_in[in],
           o->nv, (unsigned)o->why, o->has_tex, o->fxk, buf);
}

void ia_audit_replay(const ip_list_t *B, const ip_list_t *A, int lerp_ok, float t)
{
    ia_tg_t tg[IA_NT];
    unsigned ntg, i;
    int clerp, alerp;
    (void)t;
    if (!lerp_ok || !A) { return; }
    InterlockedIncrement(&ia_frames);
    if (ia_clerp_tick(B)) { InterlockedIncrement(&ia_frames_cl); }
    if (ia_alerp_tick(B)) { InterlockedIncrement(&ia_frames_al); }
    if ((LONG)B->serial == InterlockedExchange(&ia_ser, (LONG)B->serial)) { return; } /* je Tick einmal */
    if (InterlockedExchange(&ia_busy, 1)) { return; }
    clerp = ia_clerp_tick(B);
    alerp = ia_alerp_tick(B);
    ia_dom(B, tg, &ntg);
    ia_gtab_build(&ia_gta, A);
    ia_gtab_build(&ia_gtb, B);
    ia_ticks++;
    for (i = 0; i < B->nops; i++) {
        const ip_op_t *o = &B->ops[i], *a = NULL;
        int kat, lerp, st[IA_IN_N], k;
        if (o->kind == IP_COPY) { ia_ncopy++; continue; }
        if (o->kind != IP_DRAW) { continue; }
        kat = ia_kat(B, i, o, tg, ntg);
        lerp = o->flag && o->match >= 0 && (unsigned)o->match < A->nops;
        if (lerp) { a = &A->ops[o->match]; }
        for (k = 0; k < IA_IN_N; k++) { st[k] = IA_S_NA; }
        if (o->nolerp) { st[IA_IN_GEO] = IA_S_HOLD; }
        else if (lerp) { st[IA_IN_GEO] = IA_S_LERP; }
        else if (o->why == IP_W_STATIC) { st[IA_IN_GEO] = IA_S_SAME; }
        else if (o->why == IP_W_NOMATCH || o->why == IP_W_NONE) { st[IA_IN_GEO] = IA_S_NEW; }
        else { st[IA_IN_GEO] = IA_S_HOLD; } /* RAWCHG, REJECT, BB2D, RT2DEX: Inhalt aus Tick N (definiert) */
        if (!lerp && !o->nolerp && (o->why == IP_W_LERP || o->why == IP_W_RAWLERP || o->why == IP_W_RT2DLERP)) {
            ia_exr[kat][o->exr == 1u ? 0 : o->exr == 2u ? 1 : 2]++;
        }
        if (o->why < IP_W_N) { ia_why[kat][o->why]++; }
        if (lerp && o->rq) {
            int cdiff = 0;
            const ia_grp_t *cga = NULL, *cgb = NULL;
            const int ci = ia_cpart(A, B, i, &ia_gta, &ia_gtb, &cdiff, &cga, &cgb); /* Konstanten-Partner (Mehrpass, Matrix-Spender) */
            if (cdiff) { ia_ncp_diff++; if (ci != o->match) { ia_ncp_alt++; } if (cga) { ia_ncp_ref++; } }
            if (cdiff && ci == o->match && g_cfg.interp_audit >= 3 && ia_ncp_diff - ia_ncp_alt <= 12u) { /* DIAG: warum kein Partner? */
                const ip_op_t *g = &A->ops[o->match];
                unsigned j, dsh = 0xFFFFFFFFu, dgk = 0xFFFFFFFFu, nsh = 0;
                for (j = 0; j < A->nops; j++) {
                    const ip_op_t *c = &A->ops[j];
                    const unsigned dd = j > (unsigned)o->match ? j - (unsigned)o->match : (unsigned)o->match - j;
                    if (!ia_cp_same(c, o)) { continue; }
                    nsh++;
                    if (dd < dsh) { dsh = dd; }
                    if (c->gkey == o->gkey && dd < dgk) { dgk = dd; }
                }
                HLOG_I("INTERPAUDIT cp f=%u op=%u match=%d kat=%s nv=%u/%u vs=%p/%p ps=%p/%p vn=%u/%u pn=%u/%u gkey=%d rtv=%d sig=%d same_sh_in_A=%u naechst=%u naechst_gkey=%u",
                       B->frame, i, o->match, k_ia_kat[kat], o->nv, g->nv, (void *)o->rqr.vs, (void *)g->rqr.vs, (void *)o->rqr.ps,
                       (void *)g->rqr.ps, o->rqr.vnum, g->rqr.vnum, o->rqr.pnum, g->rqr.pnum, g->gkey == o->gkey, g->rtv == o->rtv,
                       g->sig == o->sig, nsh, dsh, dgk);
            }
            a = &A->ops[ci];
            if (!a->rq || a->rqr.vnum != o->rqr.vnum || a->rqr.pnum != o->rqr.pnum) {
                st[IA_IN_VSC] = st[IA_IN_PSC] = IA_S_HOLD;
            } else if (!A->rqcm_ok || !B->rqcm_ok || a->rqr.cbuf != A->rqc || o->rqr.cbuf != B->rqc) {
                ia_nomirror++;
            } else {
                const float *va = A->rqcm + (size_t)a->rqr.vfirst * 4u, *vb = B->rqcm + (size_t)o->rqr.vfirst * 4u;
                const float *pa = A->rqcm + (size_t)a->rqr.pfirst * 4u, *pb = B->rqcm + (size_t)o->rqr.pfirst * 4u;
                unsigned nlv = 0, nlp = 0;
                const int hp = B->rqcp_ok && B->rqhp[i];
                const float *vp = hp ? B->rqcp + (size_t)o->rqr.vfirst * 4u : NULL, *pp = hp ? B->rqcp + (size_t)o->rqr.pfirst * 4u : NULL;
                const unsigned char *mav = cga ? ia_gta.mem + cga->gofs : NULL, *mbv = cgb ? ia_gtb.mem + cgb->gofs : NULL;
                const unsigned char *map = cga ? mav + cga->vn : NULL, *mbp = cgb ? mbv + cgb->vn : NULL;
                if (hp) { ia_nhist++; } else { ia_nnohist++; }
                st[IA_IN_VSC] = ia_cmp_win(vp, va, vb, mav, mbv, o->rqr.vnum, -1, 0, clerp, &nlv);
                st[IA_IN_PSC] = ia_cmp_win(pp, pa, pb, map, mbp, o->rqr.pnum, 23, 1, clerp, &nlp);
                if (nlv) { ia_cbytes += (unsigned long long)o->rqr.vnum * 16u; }
                if (nlp) { ia_cbytes += (unsigned long long)o->rqr.pnum * 16u; }
                if (g_cfg.interp_audit >= 2 && (st[IA_IN_VSC] == IA_S_TAKT || st[IA_IN_VSC] == IA_S_HOLD)) { ia_example(B, i, o, kat, IA_IN_VSC, vp, va, vb, o->rqr.vnum); }
                if (g_cfg.interp_audit >= 2 && (st[IA_IN_PSC] == IA_S_TAKT || st[IA_IN_PSC] == IA_S_HOLD)) { ia_example(B, i, o, kat, IA_IN_PSC, pp, pa, pb, o->rqr.pnum); }
            }
        }
        if (lerp) { a = &A->ops[o->match]; } /* Geometrie-Partner (Farbe/UV, REM-FX) */
        if (lerp && !o->rq && o->ah && a->ah && !o->nolerp) {
            if (o->ah == a->ah) { st[IA_IN_ATTR] = IA_S_SAME; }
            else {
                st[IA_IN_ATTR] = (alerp && (o->rzb || a->nv == o->nv)) ? IA_S_LERP : IA_S_TAKT;
                if (g_cfg.interp_audit >= 2 && st[IA_IN_ATTR] == IA_S_TAKT) { ia_example(B, i, o, kat, IA_IN_ATTR, NULL, NULL, NULL, 0); }
            }
        }
        if (lerp && (o->has_tex & FXR_MASK)) {
            if (memcmp(o->fxp, a->fxp, sizeof o->fxp) == 0) { st[IA_IN_FX] = IA_S_SAME; }
            else {
                st[IA_IN_FX] = IA_S_HOLD; /* REM-FX: Flackern/Zufall je Tick bewusst halten (siehe Bericht W594) */
                ia_nfxt++;
                if (g_cfg.interp_audit >= 2 && ia_nfxt <= 8u) {
                    HLOG_I("INTERPAUDIT fx f=%u op=%u fxk=%u p=%.4g,%.4g,%.4g,%.4g,%.4g,%.4g,%.4g,%.4g <- %.4g,%.4g,%.4g,%.4g,%.4g,%.4g,%.4g,%.4g",
                           B->frame, i, o->fxk, (double)o->fxp[0], (double)o->fxp[1], (double)o->fxp[2], (double)o->fxp[3],
                           (double)o->fxp[4], (double)o->fxp[5], (double)o->fxp[6], (double)o->fxp[7], (double)a->fxp[0],
                           (double)a->fxp[1], (double)a->fxp[2], (double)a->fxp[3], (double)a->fxp[4], (double)a->fxp[5],
                           (double)a->fxp[6], (double)a->fxp[7]);
                }
            }
        }
        for (k = 0; k < IA_IN_N; k++) { ia_cnt[kat][k][st[k]]++; }
    }
    InterlockedExchange(&ia_busy, 0);
}

static void ia_top(char *buf, size_t cap, const unsigned *n, const unsigned *nh, unsigned cnt, char pfx)
{
    unsigned used[256], k, p = 0;
    memset(used, 0, sizeof used);
    buf[0] = 0;
    for (k = 0; k < 10u; k++) {
        unsigned r, best = 0xFFFFFFFFu, bn = 0;
        for (r = 0; r < cnt; r++) { if (!used[r] && n[r] > bn) { bn = n[r]; best = r; } }
        if (best == 0xFFFFFFFFu) { break; }
        used[best] = 1;
        p += (unsigned)_snprintf_s(buf + p, cap - p, _TRUNCATE, " %c%u=%u", pfx, best, bn);
        if (nh[best]) { p += (unsigned)_snprintf_s(buf + p, cap - p, _TRUNCATE, "(H%u)", nh[best]); }
        if (p + 24u >= cap) { break; }
    }
}

static void ia_log(void)
{
    int kat, in, s;
    unsigned takt = 0, takt_in[IA_IN_N];
    char line[640], top[400];
    LONG fr = InterlockedExchange(&ia_frames, 0), fcl = InterlockedExchange(&ia_frames_cl, 0), fal = InterlockedExchange(&ia_frames_al, 0);
    memset(takt_in, 0, sizeof takt_in);
    for (kat = 0; kat < IA_K_N; kat++) {
        unsigned nd = 0;
        int p;
        for (s = 0; s < IA_S_N; s++) { nd += ia_cnt[kat][IA_IN_GEO][s]; }
        if (!nd) { continue; }
        p = _snprintf_s(line, sizeof line, _TRUNCATE, "INTERPAUDIT kat=%s draws=%u", k_ia_kat[kat], nd);
        for (in = 0; in < IA_IN_N; in++) {
            p += _snprintf_s(line + p, sizeof line - (size_t)p, _TRUNCATE, " %s[", k_ia_in[in]);
            for (s = 1; s < IA_S_N; s++) {
                unsigned v = ia_cnt[kat][in][s];
                if (!v) { continue; }
                p += _snprintf_s(line + p, sizeof line - (size_t)p, _TRUNCATE, "%c%u ", k_ia_s[s], v);
                if (!ia_allowed(kat, in, s)) { takt += v; takt_in[in] += v; }
            }
            if (line[p - 1] == ' ') { p--; }
            p += _snprintf_s(line + p, sizeof line - (size_t)p, _TRUNCATE, "]");
        }
        p += _snprintf_s(line + p, sizeof line - (size_t)p, _TRUNCATE, " why[static=%u lerp=%u rawlerp=%u nomatch=%u rawchg=%u reject=%u bb2d=%u rt2d=%u/%u] exakt_trotz_partner[pass=%u ablage=%u sonst=%u]",
                         ia_why[kat][IP_W_STATIC], ia_why[kat][IP_W_LERP], ia_why[kat][IP_W_RAWLERP], ia_why[kat][IP_W_NOMATCH],
                         ia_why[kat][IP_W_RAWCHG], ia_why[kat][IP_W_REJECT], ia_why[kat][IP_W_BB2D], ia_why[kat][IP_W_RT2DLERP],
                         ia_why[kat][IP_W_RT2DEX], ia_exr[kat][0], ia_exr[kat][1], ia_exr[kat][2]);
        HLOG_I("%s", line);
    }
    ia_top(top, sizeof top, ia_vreg, ia_vregh, 256u, 'c');
    HLOG_I("INTERPAUDIT reg vs:%s", top);
    ia_top(top, sizeof top, ia_preg, ia_pregh, 32u, 'c');
    HLOG_I("INTERPAUDIT reg ps:%s", top);
    HLOG_I("INTERPAUDIT bilanz ticks=%u zwischenbilder=%ld (clerp %ld, alerp %ld) kopien=%u ohne_spiegel=%u fx_gehalten=%u konst_kb_je_tick=%.1f "
           "verlauf[draws=%u ohne=%u reg_durch_verlauf=%u] konst_partner[anderer_shader=%u umgehaengt=%u davon_referenz=%u] gehalten[ganzzahl=%u sprung=%u eigen=%u] takt=%u (geo=%u vsc=%u psc=%u attr=%u fx=%u) pruefung=%s",
           ia_ticks, (long)fr, (long)fcl, (long)fal, ia_ncopy, ia_nomirror, ia_nfxt,
           ia_ticks ? (double)ia_cbytes / 1024.0 / (double)ia_ticks : 0.0, ia_nhist, ia_nnohist, ia_nhlerp, ia_ncp_diff, ia_ncp_alt, ia_ncp_ref, ia_nreg_int, ia_nreg_jump, ia_nreg_own, takt, takt_in[IA_IN_GEO], takt_in[IA_IN_VSC],
           takt_in[IA_IN_PSC], takt_in[IA_IN_ATTR], takt_in[IA_IN_FX], takt ? "FEHLER" : "OK");
    memset(ia_cnt, 0, sizeof ia_cnt);
    memset(ia_why, 0, sizeof ia_why);
    memset(ia_exr, 0, sizeof ia_exr);
    memset(ia_vreg, 0, sizeof ia_vreg); memset(ia_vregh, 0, sizeof ia_vregh);
    memset(ia_preg, 0, sizeof ia_preg); memset(ia_pregh, 0, sizeof ia_pregh);
    ia_ticks = ia_nomirror = ia_ncopy = ia_nfxt = 0;
    ia_nhist = ia_nnohist = ia_nhlerp = 0;
    ia_ncp_diff = ia_ncp_alt = ia_ncp_ref = ia_nreg_int = ia_nreg_jump = ia_nreg_own = 0;
    ia_cbytes = 0;
}

void ia_audit_swap(void)
{
    if (!g_cfg.interp_audit || ia_ticks < 600u) { return; }
    if (InterlockedExchange(&ia_busy, 1)) { return; }
    ia_log();
    InterlockedExchange(&ia_busy, 0);
}

/* ---------- Konstanten-Phase t (interp_clerp) ----------
 * Je Tick einmal (erstes Zwischenbild) ein Plan: fuer jeden gelerpten Shading-Draw, dessen VS- bzw. PS-Fenster zwischen
 * N-1 und N wechselt, die Liste der interpolierbaren Register (ia_reg_kind; Ganzzahl/Sprung und PS-Register 23 bleiben
 * Tick N). Fenster, die mehrere Draws teilen (gleiches Fensterpaar N-1/N), stehen nur einmal im Plan. Je Zwischenbild ein
 * Map eines DYNAMIC-Puffers je Context: Fenster N kopieren, Plan-Register zur Phase t ueberschreiben; Bindung statt des
 * Tick-N-Fensters. Fenstergroessen sind Vielfache von 16 float4 (D3D11.1-Versatz). */
typedef struct { unsigned af, bf, n, r0, nr, pos; const unsigned char *gm; } ia_win_t; /* gm: Gruppen-Maske A (NULL = keine) */ /* Fenster A/B (float4-Index), Groesse, Registerliste, Versatz */
typedef struct {
    ID3D11Buffer *buf;
    unsigned cap;        /* float4 */
    unsigned *wi;        /* je Op: Fenster-Index VS, PS (0xFFFFFFFF = Tick-N-Fenster) */
    unsigned wicap;
    ia_win_t *win;
    unsigned nwin, wincap;
    unsigned short *reg;
    unsigned nreg, regcap;
    unsigned ser, aser, tot; /* Plan gilt fuer Tick B (ser) gegen A (aser); tot = float4 im Puffer */
    ia_gtab_t gta, gtb;      /* Shader-Gruppen A/B (Konstanten-Partner 2.) */
    int on;
} ia_cl_t;
static ia_cl_t ia_cl[2];
volatile LONG g_ia_cl_draws, g_ia_cl_miss;

static int ia_grow(void **p, unsigned *cap, unsigned need, size_t el)
{
    void *n;
    unsigned nc;
    if (*cap >= need) { return 1; }
    nc = need + need / 2u + 256u;
    n = realloc(*p, (size_t)nc * el);
    if (!n) { return 0; }
    *p = n; *cap = nc;
    return 1;
}

/* Verlauf N-2 (am Swap, Haupt-Thread, P = Vorgaenger von A liegt noch in der Historie): fuer jeden zugeordneten
 * Shading-Draw von B, dessen Partner in A selbst einen Partner in P hat (gleiche Fenstergroessen, Tick-Puffer), die
 * P-Fenster an die Positionen von B kopieren. ia_reg_kind3 erkennt damit gleichmaessigen Verlauf durch 0. */
void ia_hist_fill(const ip_list_t *P, const ip_list_t *A, ip_list_t *B)
{
    unsigned i, lv = 0xFFFFFFFFu, lp = 0xFFFFFFFFu;
    B->rqcp_ok = 0;
    if (!P || !A || !B->pair_ok || !A->pair_ok || A->prevser != P->serial || !P->rqcm_ok || !A->rqcm_ok || !B->rqcm_ok) { return; }
    if (!ia_grow((void **)&B->rqcp, &B->rqcpcap, B->rqcmcap, 16u) || !ia_grow((void **)&B->rqhp, &B->rqhpcap, B->nops, 1u)) { return; }
    for (i = 0; i < B->nops; i++) {
        const ip_op_t *o = &B->ops[i], *a, *p;
        B->rqhp[i] = 0;
        if (o->kind != IP_DRAW || !o->rq || o->match < 0 || (unsigned)o->match >= A->nops || o->rqr.cbuf != B->rqc) { continue; }
        {
            int dB = 0, dA = 0;
            const int ai = ia_cpart(A, B, i, NULL, NULL, &dB, NULL, NULL);
            const int pi = ai >= 0 ? ia_cpart(P, A, (unsigned)ai, NULL, NULL, &dA, NULL, NULL) : -1; /* Konstanten-Partner (ohne Gruppen) */
            if (ai < 0 || (dB && ai == o->match) || (dA && pi == A->ops[ai].match)) { continue; } /* kein passender Shader -> ohne Verlauf */
            a = &A->ops[ai];
            if (!a->rq || pi < 0) { continue; }
            p = &P->ops[pi];
        }
        if (!p->rq || p->rqr.cbuf != P->rqc || p->rqr.vnum != o->rqr.vnum || p->rqr.pnum != o->rqr.pnum) { continue; }
        if (o->rqr.vfirst + o->rqr.vnum > B->rqcmcap || o->rqr.pfirst + o->rqr.pnum > B->rqcmcap ||
            p->rqr.vfirst + p->rqr.vnum > P->rqcmcap || p->rqr.pfirst + p->rqr.pnum > P->rqcmcap) { continue; }
        if (o->rqr.vfirst != lv) {
            memcpy(B->rqcp + (size_t)o->rqr.vfirst * 4u, P->rqcm + (size_t)p->rqr.vfirst * 4u, (size_t)o->rqr.vnum * 16u);
            lv = o->rqr.vfirst;
        }
        if (o->rqr.pfirst != lp) {
            memcpy(B->rqcp + (size_t)o->rqr.pfirst * 4u, P->rqcm + (size_t)p->rqr.pfirst * 4u, (size_t)o->rqr.pnum * 16u);
            lp = o->rqr.pfirst;
        }
        B->rqhp[i] = 1;
    }
    B->rqcp_ok = 1;
}

/* Fenster in den Plan (oder vorhandenes gleiches Paar); Rueckgabe Index oder 0xFFFFFFFF (nichts zu interpolieren) */
static unsigned ia_plan_win(ia_cl_t *C, const ip_list_t *A, const ip_list_t *B, unsigned af, unsigned bf, const unsigned char *ma,
                            const unsigned char *mb, unsigned n, int skip, int hp)
{
    unsigned r, k, r0 = C->nreg;
    const float *a = A->rqcm + (size_t)af * 4u, *b = B->rqcm + (size_t)bf * 4u; /* ma/mb: Gruppen-Masken (nur globale Register) */
    const float *p = hp ? B->rqcp + (size_t)bf * 4u : NULL; /* Verlauf N-2 (gleiche Positionen wie B) */
    for (k = C->nwin; k > 0u && k + 8u > C->nwin; k--) { /* Nachbarn teilen oft dasselbe Fenster */
        const ia_win_t *w = &C->win[k - 1u];
        if (w->af == af && w->bf == bf && w->gm == ma && w->n == n) { return k - 1u; }
    }
    for (r = 0; r < n; r++) {
        if ((int)r == skip || !IA_LERPK(ia_reg_kind3(p ? p + r * 4u : NULL, a + r * 4u, b + r * 4u))) { continue; }
        if (ma && !(ma[r] && mb[r])) { continue; }
        if (!ia_grow((void **)&C->reg, &C->regcap, C->nreg + 1u, sizeof *C->reg)) { C->nreg = r0; return 0xFFFFFFFFu; }
        C->reg[C->nreg++] = (unsigned short)r;
    }
    if (C->nreg == r0) { return 0xFFFFFFFFu; }
    if (!ia_grow((void **)&C->win, &C->wincap, C->nwin + 1u, sizeof *C->win)) { C->nreg = r0; return 0xFFFFFFFFu; }
    C->win[C->nwin].af = af; C->win[C->nwin].bf = bf; C->win[C->nwin].gm = ma; C->win[C->nwin].n = n;
    C->win[C->nwin].r0 = r0; C->win[C->nwin].nr = C->nreg - r0; C->win[C->nwin].pos = C->tot;
    C->tot += n;
    return C->nwin++;
}

static int ia_plan(ia_cl_t *C, const ip_list_t *B, const ip_list_t *A)
{
    unsigned i;
    C->nwin = C->nreg = C->tot = 0;
    ia_gtab_build(&C->gta, A);
    ia_gtab_build(&C->gtb, B);
    if (!ia_grow((void **)&C->wi, &C->wicap, 2u * B->nops, sizeof *C->wi)) { return 0; }
    for (i = 0; i < B->nops; i++) {
        const ip_op_t *o = &B->ops[i], *a;
        const ia_grp_t *ga = NULL, *gb = NULL;
        C->wi[2u * i] = C->wi[2u * i + 1u] = 0xFFFFFFFFu;
        if (o->kind != IP_DRAW || !o->rq || !o->flag || o->match < 0 || (unsigned)o->match >= A->nops) { continue; }
        a = &A->ops[ia_cpart(A, B, i, &C->gta, &C->gtb, NULL, &ga, &gb)]; /* Konstanten-Partner (Mehrpass, Matrix-Spender) */
        if (!a->rq || a->rqr.vnum != o->rqr.vnum || a->rqr.pnum != o->rqr.pnum || a->rqr.cbuf != A->rqc || o->rqr.cbuf != B->rqc) { continue; }
        {
            const int hp = B->rqcp_ok && B->rqhp[i];
            const unsigned char *mav = ga ? C->gta.mem + ga->gofs : NULL, *mbv = gb ? C->gtb.mem + gb->gofs : NULL;
            C->wi[2u * i] = ia_plan_win(C, A, B, a->rqr.vfirst, o->rqr.vfirst, mav, mbv, o->rqr.vnum, -1, hp);
            C->wi[2u * i + 1u] = ia_plan_win(C, A, B, a->rqr.pfirst, o->rqr.pfirst, mav ? mav + ga->vn : NULL, mbv ? mbv + gb->vn : NULL,
                                             o->rqr.pnum, 23, hp);
        }
    }
    return 1;
}

int ia_clerp_prep(const ip_cx_t *x, const ip_list_t *B, const ip_list_t *A, int lerp_ok, float t)
{
    ia_cl_t *C = &ia_cl[x->deferred ? 1 : 0];
    unsigned w;
    D3D11_MAPPED_SUBRESOURCE m;
    float *d;
    C->on = 0;
    if (!lerp_ok || !A || !x->c1 || !ia_clerp_tick(B) || !A->rqcm_ok || !B->rqcm_ok) { return 0; }
    if (C->ser != B->serial || C->aser != A->serial) {
        C->ser = C->aser = 0;
        if (!ia_plan(C, B, A)) { return 0; }
        C->ser = B->serial; C->aser = A->serial;
    }
    if (!C->tot) { return 0; }
    if (!C->buf || C->cap < C->tot) {
        D3D11_BUFFER_DESC bd;
        unsigned nc = C->tot + C->tot / 4u;
        if (nc < 4096u) { nc = 4096u; }
        if (C->buf) { ID3D11Buffer_Release(C->buf); C->buf = NULL; C->cap = 0; }
        memset(&bd, 0, sizeof bd);
        bd.ByteWidth = nc * 16u;
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &C->buf))) { C->buf = NULL; InterlockedIncrement(&g_ia_cl_miss); return 0; }
        C->cap = nc;
        HLOG_I("INTERP clerp: Konstanten-Puffer %s %u float4 (%u KB)", x->deferred ? "Render-Thread" : "Spiel-Thread", nc, nc / 64u);
    }
    if (FAILED(ID3D11DeviceContext_Map(x->c, (ID3D11Resource *)C->buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        InterlockedIncrement(&g_ia_cl_miss);
        return 0;
    }
    d = (float *)m.pData;
    for (w = 0; w < C->nwin; w++) {
        const ia_win_t *W = &C->win[w];
        const float *a = A->rqcm + (size_t)W->af * 4u, *b = B->rqcm + (size_t)W->bf * 4u;
        float *o = d + (size_t)W->pos * 4u;
        unsigned k;
        memcpy(o, b, (size_t)W->n * 16u);
        for (k = 0; k < W->nr; k++) {
            const unsigned r = C->reg[W->r0 + k] * 4u;
            o[r] = a[r] + t * (b[r] - a[r]);
            o[r + 1u] = a[r + 1u] + t * (b[r + 1u] - a[r + 1u]);
            o[r + 2u] = a[r + 2u] + t * (b[r + 2u] - a[r + 2u]);
            o[r + 3u] = a[r + 3u] + t * (b[r + 3u] - a[r + 3u]);
        }
    }
    ID3D11DeviceContext_Unmap(x->c, (ID3D11Resource *)C->buf, 0);
    C->on = 1;
    return 1;
}

/* Im Shading-Zweig nach dem Binden der Tick-N-Fenster (vor W583-Bloom). */
int ia_clerp_bind(const ip_cx_t *x, const ip_list_t *B, unsigned i)
{
    ia_cl_t *C = &ia_cl[x->deferred ? 1 : 0];
    unsigned wv, wp;
    int r = 0;
    if (!C->on || i >= B->nops || 2u * i + 1u >= C->wicap) { return 0; }
    wv = C->wi[2u * i]; wp = C->wi[2u * i + 1u];
    if (wv != 0xFFFFFFFFu) {
        UINT f = C->win[wv].pos, n = C->win[wv].n;
        ID3D11DeviceContext1_VSSetConstantBuffers1(x->c1, 3, 1, &C->buf, &f, &n);
        r = 1;
    }
    if (wp != 0xFFFFFFFFu) {
        UINT f = C->win[wp].pos, n = C->win[wp].n;
        ID3D11DeviceContext1_PSSetConstantBuffers1(x->c1, 4, 1, &C->buf, &f, &n);
        r = 1;
    }
    if (r) { InterlockedIncrement(&g_ia_cl_draws); }
    return r;
}
