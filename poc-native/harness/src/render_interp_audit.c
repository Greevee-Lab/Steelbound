/* render_interp_audit.c - W594 INTERP-ALL: Zwischenbild-Audit (interp_audit), Konstanten-Phase t (interp_clerp) und
 * Farb-/UV-Phase t des IM-Pfads (interp_alerp); W619 Kamera-Register aus der angezeigten Kamera (Regel R4).
 * Regeln und Status: render_interp_audit.h. */
#include "render_interp_int.h"
#include "loc_aim_law.h" /* W619: la_m4inv_d (Delta-Form R4) */

/* ---------- Audit ---------- */
static unsigned ia_cnt[IA_K_N][IA_IN_N][IA_S_N];
static unsigned ia_why[IA_K_N][IP_W_N];
static unsigned ia_exr[IA_K_N][3]; /* exakt trotz Zuordnung: W429 exr 1 interp_pass, 2 Ablage, sonst */
static unsigned ia_vreg[256], ia_vregh[256], ia_preg[32], ia_pregh[32];
static unsigned ia_ticks, ia_nomirror, ia_ncopy, ia_nfxt, ia_ex;
static unsigned long long ia_cbytes;
static unsigned ia_ncp_diff, ia_ncp_alt, ia_nreg_int, ia_nreg_jump; /* Konstanten-Partner; gehaltene Register nach Grund */
static unsigned ia_nkam, ia_nkam_ex, ia_nreg_kam; /* W619: Draws mit Kamera-Registern aus K (gelerpt / exakt), Register aus K */
static unsigned ia_cm_kslots(const ip_list_t *B, const ip_op_t *o); /* W619 R4 (unten) */
static int ia_cms_has(unsigned cms, unsigned r);
static void ia_cm_log(unsigned ticks);

/* Konstanten-Partner (W594): Index der Op in A, deren Konstanten-Fenster zur Phase t gegen Op i von B laeuft. Normal der
 * Geometrie-Partner o->match. Hat dieser einen anderen Shader (VS/PS) oder andere Fenstergroessen (Mehrpass: dieselbe
 * Geometrie mehrfach mit verschiedenen Shadern, Durchgaenge ueber Kreuz gepaart), gilt in der Naehe die Op mit gleicher
 * Geometrie (gkey), gleichem Ziel und gleichem Shader; sonst bleibt der Geometrie-Partner (Fenster passen nicht ->
 * Register aus Tick N wie im Spiel). *diff = 1, wenn der Geometrie-Partner nicht passte. Kamera-Register brauchen keinen
 * Partner mehr (R4, W619 - die Matrix-Spender-Gruppen von W594 sind damit entfallen). */
#define IA_CP_RANGE 24
static int ia_cp_same(const ip_op_t *c, const ip_op_t *o)
{
    return c->kind == IP_DRAW && c->rq && c->rqr.vs == o->rqr.vs && c->rqr.ps == o->rqr.ps &&
           c->rqr.vnum == o->rqr.vnum && c->rqr.pnum == o->rqr.pnum;
}
static int ia_kpart(const ip_list_t *A, const ip_list_t *B, unsigned i, int *diff)
{
    const ip_op_t *o = &B->ops[i];
    const int m = o->match;
    int d;
    if (diff) { *diff = 0; }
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
    return m;
}
static volatile LONG ia_ser = -1, ia_busy, ia_frames, ia_frames_cl, ia_frames_al;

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

/* Haeufigste Matrix je Farbziel (Kamera des Ziels), bis 16 Ziele. W693: dieselbe Zaehlung wie das Kamera-Modell
 * (ic_major_of, ohne Kandidaten-Grenze; vorher nur die ersten 64 verschiedenen Matrizen je Ziel). */
#define IA_NT 16
typedef struct { const void *rtv; unsigned best; } ia_tg_t;

static void ia_dom(const ip_list_t *B, ia_tg_t *tg, unsigned *ntg)
{
    unsigned i, k;
    *ntg = 0;
    for (i = 0; i < B->nops; i++) {
        const ip_op_t *o = &B->ops[i];
        if (o->kind != IP_DRAW || !o->cls || !o->rtv) { continue; }
        for (k = 0; k < *ntg && tg[k].rtv != o->rtv; k++) {}
        if (k == *ntg && *ntg < IA_NT) { tg[*ntg].rtv = o->rtv; tg[*ntg].best = 0; (*ntg)++; }
    }
    for (k = 0; k < *ntg; k++) {
        float cam[16];
        unsigned cnt;
        if (ic_major_of(B, tg[k].rtv, B->nops, cam, &cnt)) { tg[k].best = ia_mh(cam); }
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

/* Konstanten-Fenster eines gelerpten Shading-Draws vergleichen. Rueckgabe Status (vsc bzw. psc). cms: Slots der
 * Kamera-Register, die R4 aus der angezeigten Kamera bildet (W619, IA_CMS_NONE = keine) -> Status 'K'. */
#define IA_CMS_NONE 0xFFFFFFFFu
static int ia_cmp_win(const float *a, const float *b, unsigned n, int skip, int ps, int clerp, unsigned *nl_out, unsigned cms)
{
    unsigned r, l = 0, h = 0, kc = 0;
    for (r = 0; r < n; r++) {
        int k;
        if ((int)r == skip) { continue; }
        k = ia_reg_kind(a + r * 4u, b + r * 4u);
        if (k == IA_R_SAME) { continue; }
        if (ia_cms_has(cms, r)) { kc++; ia_nreg_kam++; continue; } /* W619 R4 */
        if (k == IA_R_INT) { ia_nreg_int++; } else if (k == IA_R_JUMP) { ia_nreg_jump++; }
        if (ps) { if (r < 32u) { ia_preg[r]++; if (k != IA_R_LERP) { ia_pregh[r]++; } } }
        else if (r < 256u) { ia_vreg[r]++; if (k != IA_R_LERP) { ia_vregh[r]++; } }
        if (k == IA_R_LERP) { l++; } else { h++; }
    }
    if (nl_out) { *nl_out = l; } /* Fenster-Kopie noetig (Kamera-Register laufen ueber R4) */
    if (!l && !h && !kc) { return IA_S_SAME; }
    if (!l && !kc) { return IA_S_HOLD; }
    if (!clerp) { return IA_S_TAKT; }
    return h ? IA_S_HOLD : (kc ? IA_S_KAM : IA_S_LERP);
}

/* IM-Draw: Farbe/UV im Zwischenbild interpolieren? (gleiche Vertexzahl, beide Hashes erfasst und verschieden) */
float ia_alerp_a(const ip_list_t *B, const ip_op_t *o, const ip_op_t *a)
{
    (void)B;
    if (!g_cfg.interp_alerp || o->rq || o->nolerp || !o->ah || !a->ah || o->ah == a->ah || a->nv != o->nv) { return 0.0f; }
    return 1.0f;
}

static void ia_example(const ip_list_t *B, unsigned i, const ip_op_t *o, int kat, int in, const float *wa, const float *wb, unsigned n)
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
            const int kk = ia_reg_kind(wa + r * 4u, wb + r * 4u);
            if ((kk == IA_R_LERP) != (pass == 1)) { continue; }
            p += _snprintf_s(buf + p, sizeof buf - (size_t)p, _TRUNCATE, " c%u(", r);
            p += _snprintf_s(buf + p, sizeof buf - (size_t)p, _TRUNCATE, "%.4g,%.4g,%.4g,%.4g->%.4g,%.4g,%.4g,%.4g)%s",
                             (double)wa[r * 4u], (double)wa[r * 4u + 1u], (double)wa[r * 4u + 2u], (double)wa[r * 4u + 3u],
                             (double)wb[r * 4u], (double)wb[r * 4u + 1u], (double)wb[r * 4u + 2u], (double)wb[r * 4u + 3u],
                             (kk == IA_R_LERP) ? "" : "!");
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
    if (g_cfg.interp_clerp) { InterlockedIncrement(&ia_frames_cl); }
    if (g_cfg.interp_alerp) { InterlockedIncrement(&ia_frames_al); }
    if ((LONG)B->serial == InterlockedExchange(&ia_ser, (LONG)B->serial)) { return; } /* je Tick einmal */
    if (InterlockedExchange(&ia_busy, 1)) { return; }
    clerp = g_cfg.interp_clerp;
    alerp = g_cfg.interp_alerp;
    ia_dom(B, tg, &ntg);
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
            const int ci = ia_kpart(A, B, i, &cdiff); /* Konstanten-Partner (Mehrpass) */
            if (cdiff) { ia_ncp_diff++; if (ci != o->match) { ia_ncp_alt++; } }
            a = &A->ops[ci];
            if (!a->rq || a->rqr.vnum != o->rqr.vnum || a->rqr.pnum != o->rqr.pnum) {
                st[IA_IN_VSC] = st[IA_IN_PSC] = IA_S_HOLD;
            } else if (!A->rqcm_ok || !B->rqcm_ok || a->rqr.cbuf != A->rqc || o->rqr.cbuf != B->rqc) {
                ia_nomirror++;
            } else {
                const float *va = A->rqcm + (size_t)a->rqr.vfirst * 4u, *vb = B->rqcm + (size_t)o->rqr.vfirst * 4u;
                const float *pa = A->rqcm + (size_t)a->rqr.pfirst * 4u, *pb = B->rqcm + (size_t)o->rqr.pfirst * 4u;
                unsigned nlv = 0, nlp = 0;
                const unsigned cms = ia_cm_kslots(B, o);
                st[IA_IN_VSC] = ia_cmp_win(va, vb, o->rqr.vnum, -1, 0, clerp, &nlv, cms);
                st[IA_IN_PSC] = ia_cmp_win(pa, pb, o->rqr.pnum, 23, 1, clerp, &nlp, IA_CMS_NONE);
                if (st[IA_IN_VSC] == IA_S_KAM) { ia_nkam++; }
                if (nlv) { ia_cbytes += (unsigned long long)o->rqr.vnum * 16u; }
                if (nlp) { ia_cbytes += (unsigned long long)o->rqr.pnum * 16u; }
                if (g_cfg.interp_audit >= 2 && (st[IA_IN_VSC] == IA_S_TAKT || st[IA_IN_VSC] == IA_S_HOLD)) { ia_example(B, i, o, kat, IA_IN_VSC, va, vb, o->rqr.vnum); }
                if (g_cfg.interp_audit >= 2 && (st[IA_IN_PSC] == IA_S_TAKT || st[IA_IN_PSC] == IA_S_HOLD)) { ia_example(B, i, o, kat, IA_IN_PSC, pa, pb, o->rqr.pnum); }
            }
        }
        if (!lerp && o->rq && o->law && clerp && ia_cm_kslots(B, o) != IA_CMS_NONE) { /* W619 R4: exakt mit Sicht-Korrektur/Halt */
            st[IA_IN_VSC] = IA_S_KAM;
            ia_nkam_ex++;
        }
        if (lerp) { a = &A->ops[o->match]; } /* Geometrie-Partner (Farbe/UV, REM-FX) */
        if (lerp && !o->rq && o->ah && a->ah && !o->nolerp) {
            if (o->ah == a->ah) { st[IA_IN_ATTR] = IA_S_SAME; }
            else {
                st[IA_IN_ATTR] = (alerp && a->nv == o->nv) ? IA_S_LERP : IA_S_TAKT;
                if (g_cfg.interp_audit >= 2 && st[IA_IN_ATTR] == IA_S_TAKT) { ia_example(B, i, o, kat, IA_IN_ATTR, NULL, NULL, 0); }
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
    ia_cm_log(ia_ticks);
    ia_top(top, sizeof top, ia_vreg, ia_vregh, 256u, 'c');
    HLOG_I("INTERPAUDIT reg vs:%s", top);
    ia_top(top, sizeof top, ia_preg, ia_pregh, 32u, 'c');
    HLOG_I("INTERPAUDIT reg ps:%s", top);
    HLOG_I("INTERPAUDIT bilanz ticks=%u zwischenbilder=%ld (clerp %ld, alerp %ld) kopien=%u ohne_spiegel=%u fx_gehalten=%u konst_kb_je_tick=%.1f "
           "konst_partner[anderer_shader=%u umgehaengt=%u] gehalten[ganzzahl=%u sprung=%u] "
           "aus_kamera[draws=%u exakt=%u reg=%u] takt=%u (geo=%u vsc=%u psc=%u attr=%u fx=%u) pruefung=%s",
           ia_ticks, (long)fr, (long)fcl, (long)fal, ia_ncopy, ia_nomirror, ia_nfxt,
           ia_ticks ? (double)ia_cbytes / 1024.0 / (double)ia_ticks : 0.0, ia_ncp_diff, ia_ncp_alt, ia_nreg_int, ia_nreg_jump, ia_nkam, ia_nkam_ex, ia_nreg_kam, takt, takt_in[IA_IN_GEO], takt_in[IA_IN_VSC],
           takt_in[IA_IN_PSC], takt_in[IA_IN_ATTR], takt_in[IA_IN_FX], takt ? "FEHLER" : "OK");
    memset(ia_cnt, 0, sizeof ia_cnt);
    memset(ia_why, 0, sizeof ia_why);
    memset(ia_exr, 0, sizeof ia_exr);
    memset(ia_vreg, 0, sizeof ia_vreg); memset(ia_vregh, 0, sizeof ia_vregh);
    memset(ia_preg, 0, sizeof ia_preg); memset(ia_pregh, 0, sizeof ia_pregh);
    ia_ticks = ia_nomirror = ia_ncopy = ia_nfxt = 0;
    ia_ncp_diff = ia_ncp_alt = ia_nreg_int = ia_nreg_jump = 0;
    ia_nkam = ia_nkam_ex = ia_nreg_kam = 0;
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
 * Tick-N-Fensters. Fenstergroessen sind Vielfache von 16 float4 (D3D11.1-Versatz).
 *
 * ---------- W619 CAM-W2: Kamera-Register (Kamera-Modell Regel R4, KONZEPT_KAMERA_MODELL Abschnitt 4.2) ----------
 * Die Spiel-Register c98..c101 sind die WorldViewProj R des Programms (m3d_vs_mvp_read). Das Programm rechnet daraus
 * sein eigenes oPos und damit oFog (Nebel aus Clip-z) und bildraumbezogene Texgen; die Lage zeichnet unser Renderer
 * aber mit einer eigenen Matrix (gelerpt, im Weltraum gehalten, Sicht-Korrektur C). Regel: c98..c101 := die Matrix,
 * mit der die Lage dieses Zwischenbilds gezeichnet wird. Wo unsere Tick-Matrix mvp_N von R_N abweicht (Hor+ im
 * Backbuffer, RT-Viewport), gilt die Delta-Form je Spalte: R_t = M_t * (mvp_N^-1 * R_N) (Zeilenvektor, clip = p * M).
 * Ersatz je Draw als Eintrag (R_N, R_t; 8 float4) in einem kleinen Puffer b6, 2 Eintraege je D3D11.1-Fenster, gleiche
 * Eintraege aufeinanderfolgender Draws geteilt. Der Shader ersetzt nur bei bitgleichem R_N (render_vshgen.c), daher
 * schadet eine liegengebliebene Bindung nie. Ersetzt die Matrix-Spender-Gruppen (W594), das Halten draw-eigener
 * Kamera-Register aus Tick N und den Verlauf N-2 (der fast nur Kamera-Register durch 0 trug). Kopplung an die
 * Geometrie nur ueber ic_draw_matrix (render_interp_cam.c). */
#define IA_NONE 0xFFFFFFFFu
typedef struct { unsigned af, bf, n, r0, nr, pos, cms, ov0, nov; } ia_win_t; /* Fenster A/B (float4-Index), Groesse, Registerliste, Versatz; cms: ausgelassene c98..c101-Slots (gepackt, IA_NONE = keine) */
typedef struct { unsigned op, cms; unsigned char id; float Y[16]; } ia_cmop_t; /* R4-Draw: Slots (gepackt, 0xFF = nicht benutzt), id Bit c: Spalte c von R_N = mvp_N, sonst Y[.c] = mvp_N^-1 * R_N[.c] */
typedef struct { unsigned short slot; float v[4]; } ia_tgov_t; /* W623: Register-Slot im VS-Fenster, Wert zur Phase 0 */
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
    int on;
    ia_cmop_t *cmo;          /* W619 R4: Draws mit Kamera-Registern (Plan) */
    unsigned ncmo, cmocap;
    unsigned nohn;           /* DIAG: Draws, deren c98..c101 keine Kamera-Matrix sind (bleiben bei der Phase t) */
    unsigned *cmb, cmbcap;   /* je Op: Block dieses Bilds (IA_NONE = keiner) */
    unsigned nass, nbind;    /* DIAG: Draws mit Block in diesem Bild / davon gebunden */
    ID3D11Buffer *cbuf;      /* Eintraege je 8 float4 */
    unsigned ccap;
    int cm_on;
    ia_tgov_t *ov;           /* W623: Schattenmatrix der Empfaenger, Startwert der Phase (Fenster ov0..ov0+nov-1) */
    unsigned nov, ovcap;
    unsigned ntgr, ntgm;     /* DIAG: Empfaenger mit Schattenmatrix im Plan / davon bewegt (Startwert != Tick N) */
} ia_cl_t;
static ia_cl_t ia_cl[2];
volatile LONG g_ia_cl_draws, g_ia_cl_miss;
static volatile LONG ia_cm_draws, ia_cm_abw, ia_cm_ohne; /* DIAG CAMMODEL (interp_audit): Draws mit Ersatz, ohne Ersatz trotz anderer Zeichenmatrix */
static volatile LONG64 ia_cm_bytes, ia_cm_wbytes;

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

/* Slots von c98..c101 im VS-Fenster (gepackt je Byte, 0xFF = nicht benutzt), IA_NONE = Draw ohne Kamera-Register */
static unsigned ia_cm_slots(const ip_list_t *B, const ip_op_t *o)
{
    unsigned c, s = 0, any = 0;
    if (o->kind != IP_DRAW || !o->rq || !B->rqcm_ok || o->rqr.cbuf != B->rqc || o->rqr.vfirst + o->rqr.vnum > B->rqcmcap) {
        return IA_NONE;
    }
    for (c = 0; c < 4u; c++) {
        unsigned k = o->rqr.cm_slot[c];
        if (k >= o->rqr.vnum) { k = 0xFFu; } else { any = 1; }
        s |= k << (8u * c);
    }
    return any ? s : IA_NONE;
}
#define IA_CMS(s, c) (((s) >> (8u * (c))) & 0xFFu)
static int ia_cm_delta(const ip_list_t *B, const ip_op_t *o, unsigned cms, ia_cmop_t *m);
/* Slots eines R4-faehigen Draws (Kamera-Register und Delta bestimmbar), sonst IA_NONE (Audit und Plan) */
static unsigned ia_cm_kslots(const ip_list_t *B, const ip_op_t *o)
{
    ia_cmop_t m;
    const unsigned s = ia_cm_slots(B, o);
    return (s != IA_NONE && ia_cm_delta(B, o, s, &m)) ? s : IA_NONE;
}

/* Delta: id Bit c = Spalte c von R_N gleich mvp_N (relativ 1e-6), sonst Y = mvp_N^-1 * R_N (Clip-Abbildung). 0 = keine
 * Kamera-Matrix (Register bleiben dann bei der Phase t). */
static int ia_cm_delta(const ip_list_t *B, const ip_op_t *o, unsigned cms, ia_cmop_t *m)
{
    const float *w = B->rqcm + (size_t)o->rqr.vfirst * 4u;
    double inv[16], mv[16], X[16];
    unsigned c, r, k;
    m->id = 0; m->cms = cms;
    memset(m->Y, 0, sizeof m->Y);
    for (c = 0; c < 4u; c++) {
        const unsigned s = IA_CMS(cms, c);
        double mx = 0.0, dmax = 0.0;
        if (s == 0xFFu) { continue; }
        for (r = 0; r < 4u; r++) {
            const double v = w[s * 4u + r], q = o->mvp[r * 4u + c];
            if (fabs(q) > mx) { mx = fabs(q); }
            if (fabs(v - q) > dmax) { dmax = fabs(v - q); }
        }
        if (dmax <= 1e-6 * (mx + 1e-30)) { m->id |= (unsigned char)(1u << c); }
    }
    if (m->id == ((IA_CMS(cms, 0) != 0xFFu ? 1u : 0u) | (IA_CMS(cms, 1) != 0xFFu ? 2u : 0u) | (IA_CMS(cms, 2) != 0xFFu ? 4u : 0u) |
                  (IA_CMS(cms, 3) != 0xFFu ? 8u : 0u))) {
        return 1; /* Register = unsere Matrix (Regelfall) */
    }
    /* Delta nur fuer eine echte WorldViewProj mit Clip-Abbildung X (R_N = mvp_N * X): alle vier Register, X laesst z und w
     * unberuehrt und x/y haengen nicht von z ab (Hor+-Faktor, RT-Viewport). Sonst ist c98..c101 hier keine Kamera-Matrix. */
    for (c = 0; c < 4u; c++) { if (IA_CMS(cms, c) == 0xFFu) { return 0; } }
    for (k = 0; k < 16u; k++) { mv[k] = o->mvp[k]; }
    if (!la_m4inv_d(inv, mv)) { return 0; }
    for (r = 0; r < 4u; r++) {
        for (c = 0; c < 4u; c++) {
            double y = 0.0;
            for (k = 0; k < 4u; k++) { y += inv[r * 4u + k] * (double)w[IA_CMS(cms, c) * 4u + k]; }
            X[r * 4u + c] = y;
        }
    }
    for (r = 0; r < 4u; r++) {
        if (fabs(X[r * 4u + 2u] - (r == 2u ? 1.0 : 0.0)) > 1e-3 || fabs(X[r * 4u + 3u] - (r == 3u ? 1.0 : 0.0)) > 1e-3) { return 0; }
    }
    if (fabs(X[8]) > 1e-3 || fabs(X[9]) > 1e-3) { return 0; }
    for (k = 0; k < 16u; k++) { m->Y[k] = (float)X[k]; }
    return 1;
}

/* Eintrag eines R4-Draws (8 float4): [0..3] = R_N, [4..7] = R_t je Register c98..c101. Rueckgabe 0 = R_t == R_N
 * (nichts zu ersetzen) oder R_N = 0 (leerer Eintrag, gilt im Shader nicht). */
#define IA_CME 32u /* floats je Eintrag; 2 Eintraege je D3D11.1-Fenster (16 float4) */
static int ia_cm_fill(float *blk, const ip_list_t *B, const ip_op_t *o, const ia_cmop_t *m, const float M[16])
{
    static const float z[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    const float *w = B->rqcm + (size_t)o->rqr.vfirst * 4u;
    unsigned c, r, k, chg = 0, nz = 0;
    memset(blk, 0, IA_CME * sizeof(float));
    for (c = 0; c < 4u; c++) {
        const unsigned s = IA_CMS(m->cms, c);
        float *n = blk + c * 4u, *rt = blk + (4u + c) * 4u;
        if (s == 0xFFu) { continue; }
        memcpy(n, w + s * 4u, 16);
        if (memcmp(n, z, 16)) { nz = 1; }
        for (r = 0; r < 4u; r++) {
            if (m->id & (1u << c)) { rt[r] = M[r * 4u + c]; }
            else {
                double v = 0.0;
                for (k = 0; k < 4u; k++) { v += (double)M[r * 4u + k] * (double)m->Y[k * 4u + c]; }
                rt[r] = (float)v;
            }
        }
        if (memcmp(n, rt, 16)) { chg = 1; }
    }
    return (int)(chg && nz);
}

static int ia_cms_has(unsigned cms, unsigned r)
{
    unsigned c;
    if (cms == IA_NONE) { return 0; }
    for (c = 0; c < 4u; c++) { if (IA_CMS(cms, c) == r) { return 1; } }
    return 0;
}

/* Fenster in den Plan (oder vorhandenes gleiches Paar); Rueckgabe Index oder 0xFFFFFFFF (nichts zu interpolieren).
 * cms: Slots von c98..c101, die R4 ersetzt (bleiben Tick N im Fenster, damit der Shader R_N wiedererkennt). */
volatile LONG ia_st_whold; /* W772 */
static unsigned ia_plan_win(ia_cl_t *C, const ip_list_t *A, const ip_list_t *B, unsigned af, unsigned bf, unsigned n, int skip,
                            unsigned cms, unsigned ov0, unsigned nov)
{
    unsigned r, k, r0 = C->nreg;
    int hold;
    const float *a = A->rqcm + (size_t)af * 4u, *b = B->rqcm + (size_t)bf * 4u;
    for (k = C->nwin; !nov && k > 0u && k + 8u > C->nwin; k--) { /* Nachbarn teilen oft dasselbe Fenster (nicht mit W623-Startwerten) */
        const ia_win_t *w = &C->win[k - 1u];
        if (w->af == af && w->bf == bf && w->n == n && w->cms == cms && !w->nov) { return k - 1u; }
    }
    {   /* FIX(W772): Belegung gleich? Springt ein Register (ausser R4-Kamera und W623-Startwerten), kommt das Fenster aus Tick N */
        unsigned long long ex[4] = { 0, 0, 0, 0 };
        unsigned c, q;
        for (c = 0; cms != IA_NONE && c < 4u; c++) { if (IA_CMS(cms, c) < 256u) { ex[IA_CMS(cms, c) >> 6] |= 1ull << (IA_CMS(cms, c) & 63u); } }
        for (q = 0; q < nov; q++) { if (C->ov[ov0 + q].slot < 256u) { ex[C->ov[ov0 + q].slot >> 6] |= 1ull << (C->ov[ov0 + q].slot & 63u); } }
        hold = ia_win_jumps(a, b, n, skip, ex);
        if (hold) { InterlockedIncrement(&ia_st_whold); }
    }
    for (r = 0; r < n && !hold; r++) {
        unsigned q;
        if ((int)r == skip || ia_cms_has(cms, r) || (ia_reg_kind(a + r * 4u, b + r * 4u) != IA_R_LERP)) { continue; }
        for (q = 0; q < nov && C->ov[ov0 + q].slot != r; q++) {}
        if (q < nov) { continue; } /* W623: Schattenmatrix laeuft ueber ihren eigenen Startwert */
        if (!ia_grow((void **)&C->reg, &C->regcap, C->nreg + 1u, sizeof *C->reg)) { C->nreg = r0; return 0xFFFFFFFFu; }
        C->reg[C->nreg++] = (unsigned short)r;
    }
    if (C->nreg == r0 && !nov) { return 0xFFFFFFFFu; }
    if (!ia_grow((void **)&C->win, &C->wincap, C->nwin + 1u, sizeof *C->win)) { C->nreg = r0; return 0xFFFFFFFFu; }
    C->win[C->nwin].af = af; C->win[C->nwin].bf = bf; C->win[C->nwin].n = n; C->win[C->nwin].cms = cms;
    C->win[C->nwin].ov0 = ov0; C->win[C->nwin].nov = nov;
    C->win[C->nwin].r0 = r0; C->win[C->nwin].nr = C->nreg - r0; C->win[C->nwin].pos = C->tot;
    C->tot += n;
    return C->nwin++;
}

/* W623 (GitHub #170): Schattenmatrix eines Empfaengers (Texgen oTk = DP4(v0, T), Stufe k liest ein Schattenziel) mit der
 * Lichtzeit des Bilds (ic_light_prev): Startwert P * T_N statt T_N-1, ruhend genau T_N. Gehaltene Empfaenger binden kein
 * Fenster (Tick N). Rueckgabe Anzahl Startwerte (C->ov ab *ov0). */
static unsigned ia_tg_plan(ia_cl_t *C, const ip_list_t *B, const ip_list_t *A, unsigned i, unsigned *ov0)
{
    const ip_op_t *o = &B->ops[i];
    const float *w = B->rqcm + (size_t)o->rqr.vfirst * 4u;
    double P[16];
    unsigned s, c, r, k, nov = 0;
    int have = -1, mov = 0;
    *ov0 = C->nov;
    if (!B->cam_nshsrv) { return 0; }
    for (s = 1; s < 4u; s++) {
        if (!ic_shadow_srv(B, (const void *)o->rqr.srv[s])) { continue; }
        for (c = 0; c < 4u && o->rqr.tg_slot[s][c] < o->rqr.vnum; c++) {}
        if (c < 4u) { continue; }
        if (have < 0) { /* W654: Karte mit Werfern aus Tick N -> Empfaenger T_N (gleiche Licht- und Objektzeit wie die Karte) */
            if (ic_shadow_srv_held(B, (const void *)o->rqr.srv[s])) { have = 0; InterlockedIncrement(&ic_st_tgh); }
            else { have = ic_light_prev(B, A, i, P); }
        }
        for (c = 0; c < 4u; c++) {
            const unsigned sl = o->rqr.tg_slot[s][c];
            const float *tn = w + sl * 4u; /* Spalte c von T_N */
            ia_tgov_t *q;
            if (!ia_grow((void **)&C->ov, &C->ovcap, C->nov + 1u, sizeof *C->ov)) { C->nov = *ov0; return 0; }
            q = &C->ov[C->nov++];
            q->slot = (unsigned short)sl;
            for (r = 0; r < 4u; r++) {
                double v = tn[r];
                if (have) {
                    v = 0.0;
                    for (k = 0; k < 4u; k++) { v += P[r * 4u + k] * (double)tn[k]; }
                    if (fabs(v - (double)tn[r]) > 1e-5 * (1.0 + fabs((double)tn[r]))) { mov = 1; }
                }
                q->v[r] = (float)v;
            }
            nov++;
        }
    }
    if (nov) { C->ntgr++; if (mov) { C->ntgm++; } }
    return nov;
}

static int ia_plan(ia_cl_t *C, const ip_list_t *B, const ip_list_t *A)
{
    unsigned i;
    C->nwin = C->nreg = C->tot = 0;
    C->ncmo = C->nohn = 0;
    C->nov = C->ntgr = C->ntgm = 0;
    if (!ia_grow((void **)&C->wi, &C->wicap, 2u * B->nops, sizeof *C->wi) || !ia_grow((void **)&C->cmb, &C->cmbcap, B->nops, sizeof *C->cmb)) {
        return 0;
    }
    for (i = 0; i < B->nops; i++) {
        const ip_op_t *o = &B->ops[i], *a;
        unsigned cms = ia_cm_slots(B, o);
        C->wi[2u * i] = C->wi[2u * i + 1u] = 0xFFFFFFFFu;
        C->cmb[i] = IA_NONE;
        if (cms != IA_NONE) { /* R4: Kamera-Register aus der angezeigten Matrix */
            ia_cmop_t m;
            if (ia_cm_delta(B, o, cms, &m) && ia_grow((void **)&C->cmo, &C->cmocap, C->ncmo + 1u, sizeof *C->cmo)) {
                m.op = i;
                C->cmo[C->ncmo++] = m;
            } else {
                cms = IA_NONE;
                C->nohn++;
            }
        }
        if (o->kind != IP_DRAW || !o->rq || !o->flag || o->match < 0 || (unsigned)o->match >= A->nops) { continue; }
        a = &A->ops[ia_kpart(A, B, i, NULL)]; /* Konstanten-Partner (Mehrpass) */
        if (!a->rq || a->rqr.vnum != o->rqr.vnum || a->rqr.pnum != o->rqr.pnum || a->rqr.cbuf != A->rqc || o->rqr.cbuf != B->rqc) { continue; }
        {
            unsigned ov0, nov = ia_tg_plan(C, B, A, i, &ov0); /* W623: Schattenmatrix mit der Lichtkamera L_N */
            C->wi[2u * i] = ia_plan_win(C, A, B, a->rqr.vfirst, o->rqr.vfirst, o->rqr.vnum, -1, cms, ov0, nov);
        }
        C->wi[2u * i + 1u] = ia_plan_win(C, A, B, a->rqr.pfirst, o->rqr.pfirst, o->rqr.pnum, 23, IA_NONE, 0, 0);
    }
    InterlockedExchangeAdd(&ic_st_tgr, (LONG)C->ntgr);
    InterlockedExchangeAdd(&ic_st_tgm, (LONG)C->ntgm);
    return 1;
}

/* R4 je Bild: Bloecke der Kamera-Register (b6). Rueckgabe 1 = mindestens ein Block. */
static int ia_cm_prep(const ip_cx_t *x, ia_cl_t *C, const ip_list_t *B, const ip_list_t *A, float t, int la_on, float (*la_M)[16])
{
    D3D11_MAPPED_SUBRESOURCE m;
    float *d, M[16], blk[IA_CME], last[IA_CME];
    unsigned k, nb = 0, ndr = 0, abw = 0;
    if (g_cfg.interp_audit && C->nass > C->nbind) { abw += C->nass - C->nbind; } /* Block ohne Bindung (voriges Bild) */
    C->nass = C->nbind = 0;
    C->cm_on = 0;
    if (C->ncmo && (!C->cbuf || C->ccap < C->ncmo + 1u)) {
        D3D11_BUFFER_DESC bd;
        unsigned nc = (C->ncmo + C->ncmo / 4u + 2u) & ~1u; /* Eintraege, gerade */
        if (nc < 512u) { nc = 512u; }
        if (C->cbuf) { ID3D11Buffer_Release(C->cbuf); C->cbuf = NULL; C->ccap = 0; }
        memset(&bd, 0, sizeof bd);
        bd.ByteWidth = nc * IA_CME * 4u;
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &C->cbuf))) { C->cbuf = NULL; C->ccap = 0; InterlockedIncrement(&g_ia_cl_miss); }
        else {
            C->ccap = nc;
            HLOG_I("INTERP R4: Kamera-Register-Puffer %s %u Eintraege (%u KB)", x->deferred ? "Render-Thread" : "Spiel-Thread", nc, nc / 8u);
        }
    }
    if (C->ncmo && C->cbuf && C->ccap >= C->ncmo + 1u) {
        if (FAILED(ID3D11DeviceContext_Map(x->c, (ID3D11Resource *)C->cbuf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            InterlockedIncrement(&g_ia_cl_miss);
        } else {
            d = (float *)m.pData;
            for (k = 0; k < C->ncmo; k++) {
                const ia_cmop_t *q = &C->cmo[k];
                C->cmb[q->op] = IA_NONE;
                if (!ic_draw_matrix(x->deferred, B, A, q->op, t, la_on, la_M, M) || !ia_cm_fill(blk, B, &B->ops[q->op], q, M)) { continue; }
                ndr++;
                if (nb && !memcmp(blk, last, sizeof blk)) { C->cmb[q->op] = nb - 1u; continue; } /* wie der vorige Draw */
                memcpy(d + (size_t)nb * IA_CME, blk, sizeof blk); /* nur schreiben (Map-Speicher nie lesen) */
                memcpy(last, blk, sizeof last);
                C->cmb[q->op] = nb++;
            }
            if (nb & 1u) { memset(d + (size_t)nb * IA_CME, 0, IA_CME * sizeof(float)); } /* zweiter Eintrag des letzten Fensters leer */
            ID3D11DeviceContext_Unmap(x->c, (ID3D11Resource *)C->cbuf, 0);
        }
    }
    for (k = 0; nb == 0u && k < C->ncmo; k++) { C->cmb[C->cmo[k].op] = IA_NONE; }
    C->nass = ndr;
    if (g_cfg.interp_audit) {
        InterlockedExchangeAdd(&ia_cm_draws, (LONG)ndr);
        InterlockedExchangeAdd(&ia_cm_abw, (LONG)abw);
        InterlockedExchangeAdd64(&ia_cm_bytes, (LONG64)((nb + 1u) / 2u) * 256);
        InterlockedExchangeAdd(&ia_cm_ohne, (LONG)C->nohn);
    }
    C->cm_on = nb != 0u;
    return C->cm_on;
}

int ia_clerp_prep(const ip_cx_t *x, const ip_list_t *B, const ip_list_t *A, int lerp_ok, float t, int la_on, float (*la_M)[16])
{
    ia_cl_t *C = &ia_cl[x->deferred ? 1 : 0];
    unsigned w;
    D3D11_MAPPED_SUBRESOURCE m;
    float *d;
    C->on = 0;
    C->cm_on = 0;
    if (!lerp_ok || !A || !x->c1 || !g_cfg.interp_clerp || !A->rqcm_ok || !B->rqcm_ok) { return 0; }
    if (C->ser != B->serial || C->aser != A->serial) {
        C->ser = C->aser = 0;
        if (!ia_plan(C, B, A)) { return 0; }
        C->ser = B->serial; C->aser = A->serial;
    }
    (void)ia_cm_prep(x, C, B, A, t, la_on, la_M);
    if (!C->tot) { return C->cm_on; }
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
        if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &C->buf))) { C->buf = NULL; InterlockedIncrement(&g_ia_cl_miss); return C->cm_on; }
        C->cap = nc;
        HLOG_I("INTERP clerp: Konstanten-Puffer %s %u float4 (%u KB)", x->deferred ? "Render-Thread" : "Spiel-Thread", nc, nc / 64u);
    }
    if (FAILED(ID3D11DeviceContext_Map(x->c, (ID3D11Resource *)C->buf, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        InterlockedIncrement(&g_ia_cl_miss);
        return C->cm_on;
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
        for (k = 0; k < W->nov; k++) { /* W623: Schattenmatrix von T'_N-1 nach T_N (ruhend: genau T_N) */
            const ia_tgov_t *q = &C->ov[W->ov0 + k];
            const unsigned r = q->slot * 4u;
            unsigned c;
            for (c = 0; c < 4u; c++) { o[r + c] = (q->v[c] == b[r + c]) ? b[r + c] : q->v[c] + t * (b[r + c] - q->v[c]); }
        }
    }
    ID3D11DeviceContext_Unmap(x->c, (ID3D11Resource *)C->buf, 0);
    if (g_cfg.interp_audit) { InterlockedExchangeAdd64(&ia_cm_wbytes, (LONG64)C->tot * 16); }
    C->on = 1;
    return 1;
}

/* Im Shading-Zweig nach dem Binden der Tick-N-Fenster (vor W583-Bloom). */
int ia_clerp_bind(const ip_cx_t *x, const ip_list_t *B, unsigned i, int lerp)
{
    ia_cl_t *C = &ia_cl[x->deferred ? 1 : 0];
    unsigned wv, wp;
    int r = 0;
    if (i >= B->nops) { return 0; }
    if (lerp && C->on && 2u * i + 1u < C->wicap) { /* Phase-t-Fenster nur fuer gelerpte Draws (Rueckfall: Tick N) */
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
    }
    if (C->cm_on && i < C->cmbcap && C->cmb[i] != IA_NONE) { /* W619 R4: Kamera-Register dieses Draws */
        UINT f = (C->cmb[i] / 2u) * 16u, n = 16u; /* Fenster mit 2 Eintraegen, der Shader waehlt per R_N */
        ID3D11DeviceContext1_VSSetConstantBuffers1(x->c1, 6, 1, &C->cbuf, &f, &n);
        C->nbind++;
        r = 1;
    }
    if (r) { InterlockedIncrement(&g_ia_cl_draws); }
    return r;
}

/* DIAG (interp_audit, mit der Audit-Bilanz): Zeile CAMMODEL. Draws = Draws mit ersetzten Kamera-Registern, abweichend =
 * Draws mit Eintrag, der nicht gebunden wurde (Ziel 0), ohne = Draws, deren c98..c101 keine Kamera-Matrix sind
 * (Register bleiben bei der Phase t), kb_je_tick = Map-Volumen R4 bzw. Konstanten-Fenster. */
static void ia_cm_log(unsigned ticks)
{
    const long dr = InterlockedExchange(&ia_cm_draws, 0), ab = InterlockedExchange(&ia_cm_abw, 0), oh = InterlockedExchange(&ia_cm_ohne, 0);
    const LONG64 by = InterlockedExchange64(&ia_cm_bytes, 0), wb = InterlockedExchange64(&ia_cm_wbytes, 0);
    const double tk = ticks ? (double)ticks : 1.0;
    HLOG_I("CAMMODEL: %u Ticks | Kamera-Register: Draws=%ld abweichend=%ld Bloecke=%lld kb_je_tick=%.1f ohne=%ld | "
           "Konstanten-Fenster (Phase t) kb_je_tick=%.1f", ticks, dr, ab, (long long)(by / 256), (double)by / 1024.0 / tk, oh,
           (double)wb / 1024.0 / tk);
}

/* DIAG(W772 SB-SLIVER-FLASH) interp_ddreg=N: Konstanten-Fenster (VS b3 / PS b4) des Draws N im gewaehlten Tick (interp_ddfile) gegen
 * seinen Konstanten-Partner im Vortick - je abweichendem Register Art (L = gelerpt, J = Sprung/gehalten, I = Ganzzahl) und Werte
 * A -> B. Einmal je Tick (aus ip_id_dump). */
void ia_dd_regs(const ip_list_t *B, const ip_list_t *A, unsigned i)
{
    static const char kK[4] = { '=', 'L', 'I', 'J' };
    const ip_op_t *o, *a;
    int ci, s;
    static unsigned s_ser;
    if (!A || !B || i >= B->nops || !B->rqcm_ok || !A->rqcm_ok || s_ser == B->serial) { return; }
    s_ser = B->serial;
    o = &B->ops[i];
    ci = o->rq ? ia_kpart(A, B, i, NULL) : -1;
    HLOG_I("INTERP ddreg f=%u op=%u rq=%d flag=%d why=%u match=%d kpart=%d vnum=%u pnum=%u", B->frame, i, o->rq, o->flag, o->why,
           o->match, ci, o->rq ? o->rqr.vnum : 0u, o->rq ? o->rqr.pnum : 0u);
    if (ci < 0) { return; }
    a = &A->ops[ci];
    for (s = 0; s < 2; s++) {
        const unsigned n = s ? o->rqr.pnum : o->rqr.vnum;
        const float *fa = A->rqcm + (size_t)(s ? a->rqr.pfirst : a->rqr.vfirst) * 4u;
        const float *fb = B->rqcm + (size_t)(s ? o->rqr.pfirst : o->rqr.vfirst) * 4u;
        unsigned r;
        for (r = 0; r < n; r++) {
            const int k = ia_reg_kind(fa + r * 4u, fb + r * 4u);
            if (k == IA_R_SAME) { continue; }
            HLOG_I("INTERP ddreg %s c%u %c A=(%.5g %.5g %.5g %.5g) B=(%.5g %.5g %.5g %.5g)", s ? "ps" : "vs", r, kK[k & 3],
                   (double)fa[r * 4u], (double)fa[r * 4u + 1u], (double)fa[r * 4u + 2u], (double)fa[r * 4u + 3u],
                   (double)fb[r * 4u], (double)fb[r * 4u + 1u], (double)fb[r * 4u + 2u], (double)fb[r * 4u + 3u]);
        }
    }
}
