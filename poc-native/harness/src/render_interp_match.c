/* render_interp_match.c - FPS-INTERP Zuordnung: Draws Tick N <-> Tick N-1 (Signatur, Instanzen, Mehrpass, ip_match).
 * W618: entscheidet nur noch "bewegt (R1, Partner)" oder "halten (R2)"; die Kamera liefert das Kamera-Modell (render_interp_cam.c).
 * W463 RCORE: aus render_interp.c ausgegliedert (reines Verschieben); gemeinsamer Zustand in
 * render_interp_int.h, Modulkarte docs/RENDER_ARCH.md. */
#include "render_interp_int.h"
#include "render_interp_cam.h" /* W628 icm_cam_rest */
#include "render_interp_tree.h" /* W506 ISSUE-105 */

/* ---------- Zuordnung Tick N-1 -> N ---------- */

void ip_clip(const float p[4], const float m[16], float c[4])
{
    int j;
    for (j = 0; j < 4; j++) {
        c[j] = p[0] * m[0 * 4 + j] + p[1] * m[1 * 4 + j] + p[2] * m[2 * 4 + j] + p[3] * m[3 * 4 + j];
    }
}

/* Bezugs-Vertices eines Paars a (Tick N-1) -> o (Tick N) in Clip-Koordinaten (W674: eine Stelle fuer alle Paar-Regeln). */
static void ip_ref_clip(const ip_op_t *a, const ip_op_t *o, float c0[4][4], float c1[4][4])
{
    int q;
    for (q = 0; q < 4; q++) { ip_clip(a->pref[q], a->mvp, c0[q]); ip_clip(o->pref[q], o->mvp, c1[q]); }
}
/* Plausibilitaet einer Zuordnung im Bild (Regel icm_ndc_step_ok, render_interp_cam.h). 1 = lerpen. */
static int ip_plausible(const ip_op_t *a, const ip_op_t *o, float maxjump)
{
    float c0[4][4], c1[4][4];
    ip_ref_clip(a, o, c0, c1);
    return icm_ndc_step_ok((const float (*)[4])c0, (const float (*)[4])c1, maxjump);
}

/* FIX(W448 LOC-CHAFF-LOOK, GitHub #83) loc_interp_eyeblind: Lerp eines Netzes (bis W722 > 8 Vertices und nur Matrix-Lerp;
 * seit W722 jede Stichprobe n > 4, auch der Vertex-Lerp neuer Eingangsdaten - n <= 4 regelt die Bahn-Regel W721), dessen 4 Bezugs-Vertices in beiden Ticks hinter der Kamera liegen, nicht zulassen -> exakt aus Tick N
 * (Regel und Begruendung in render_interp_eye.h; Chaff-Huelsen an der Augenebene). Nur LoC. 1 = exakt. */
unsigned st_w448_eye;
static int w448_eye_blind(const ip_op_t *a, const ip_op_t *o)
{
    float wa[4], wb[4];
    int q;
    if (!g_sba_loc || !g_cfg.loc_interp_eyeblind || g_cfg.vr_enable) { return 0; }
    for (q = 0; q < 4; q++) { wa[q] = a->rn[q][2]; wb[q] = o->rn[q][2]; } /* W722: Clip-w aus der Aufzeichnung (ip_rec_draw_core) */
    return ip_eye_blind_w(wa, a->nv, wb, o->nv);
}

/* FIX(W429 M3-ROAD-FIX) interp_p2hom: Welt-Draw mit GLEICHEN Eingangsdaten (gleicher Eingangs-Hash und Vertexzahl:
 * Vertex i <-> i ist derselbe Punkt), der an ip_plausible scheitert. Das Bodenstueck vor dem VT zeichnet das Spiel
 * zweimal (P2 vorab transformiert und 3D mit Matrix, W406); ein einziger Bezugs-Vertex an der Augenebene bzw.
 * hinter der Kamera (riesige bzw. gefaltete Bildlage) liess bisher einen Pass exakt stehen, waehrend der andere
 * gelerpt wurde -> Schichten senkrecht versetzt, Spalt. Mit dem homogenen Lerp (hlerp-Modus 3) behandelt der VS
 * jeden Vertex wie im 3D-Pass (Clip-Lerp, w-Wechsel -> Tick N); hier zaehlen darum nur Bezugs-Vertices, die in
 * beiden Ticks vor der Kamera (echte w > 0) und im erweiterten Bild (|ndc| <= 2) liegen: mindestens einer, und alle
 * diese springen hoechstens maxjump (Schnitt bzw. falsche Instanz -> weiter exakt). Fuer P2 und 3D dieselbe Regel.
 * P2 nur mit echter w beider Ticks (sonst Bildraum-Lerp, bleibt exakt). 1 = lerpen. */
unsigned st_rr[4]; /* W429 Ablehnungsgruende: Daten neu, ohne echte w, kein Bezug im Bild, Sprung */
static int ip_rej_relax(const ip_list_t *A, const ip_list_t *B, const ip_op_t *a, const ip_op_t *o, float maxjump)
{
    int q, nin = 0;
    const int p2 = ip_mvp_affine(o->mvp);
    if (a->rawhash != o->rawhash || a->nv != o->nv || p2 != ip_mvp_affine(a->mvp)) { st_rr[0]++; return 0; }
    if (p2 && (!a->p2w || !o->p2w || !A->wb_ok || !B->wb_ok || !sb_ip_hlerp())) { st_rr[1]++; return 0; }
    for (q = 0; q < 4; q++) {
        float c0[4], c1[4], w0, w1, x0, y0, x1, y1;
        ip_clip(a->pref[q], a->mvp, c0);
        ip_clip(o->pref[q], o->mvp, c1);
        w0 = p2 ? a->prefw[q] * c0[3] : c0[3];
        w1 = p2 ? o->prefw[q] * c1[3] : c1[3];
        if (w0 <= 1e-6f || w1 <= 1e-6f || c0[3] == 0.0f || c1[3] == 0.0f) { continue; } /* hinter der Kamera: W224 je Vertex */
        x0 = c0[0] / c0[3]; y0 = c0[1] / c0[3]; x1 = c1[0] / c1[3]; y1 = c1[1] / c1[3];
        if (fabsf(x0) > 2.0f || fabsf(y0) > 2.0f || fabsf(x1) > 2.0f || fabsf(y1) > 2.0f) { continue; }
        if (fabsf(x1 - x0) > maxjump || fabsf(y1 - y0) > maxjump) { st_rr[3]++; return 0; }
        nin++;
    }
    if (!nin) { st_rr[2]++; }
    return nin > 0;
}
static int ip_hhead[1u << IP_HBITS], ip_ghead[1u << IP_HBITS];
static int *ip_hnext, *ip_gnext;
static unsigned ip_hcap;
static ip_ck_t *ip_ck;
static unsigned ip_ckcap;
static int ip_hash_build(ip_list_t *A)
{
    unsigned j;
    if (ip_hcap < A->nops) {
        int *nn = (int *)realloc(ip_hnext, A->nops * sizeof *nn);
        if (!nn) { return 0; }
        ip_hnext = nn;
        nn = (int *)realloc(ip_gnext, A->nops * sizeof *nn);
        if (!nn) { return 0; }
        ip_gnext = nn;
        ip_hcap = A->nops;
    }
    if (g_cfg.ip_match_compact && ip_ckcap < A->nops) {
        ip_ck_t *nc = (ip_ck_t *)realloc(ip_ck, A->nops * sizeof *nc);
        if (!nc) { return 0; }
        ip_ck = nc;
        ip_ckcap = A->nops;
    }
    memset(ip_hhead, 0xFF, sizeof ip_hhead);
    memset(ip_ghead, 0xFF, sizeof ip_ghead);
    for (j = A->nops; j-- > 0;) {
        const ip_op_t *a = &A->ops[j];
        unsigned h;
        if (a->kind != IP_DRAW) { continue; }
        if (g_cfg.ip_match_compact) { ip_ck[j].sig = a->sig; ip_ck[j].rawhash = a->rawhash; memcpy(ip_ck[j].rn, a->rn, sizeof a->rn); }
        h = IP_HB(a->sig);
        ip_hnext[j] = ip_hhead[h];
        ip_hhead[h] = (int)j;
        h = IP_HB(a->gkey);
        ip_gnext[j] = ip_ghead[h];
        ip_ghead[h] = (int)j;
    }
    return 1;
}

/* Freier Partner gleicher Signatur, raw: 1 = gleicher Eingangs-Hash, 0 =
 * anderer, -1 = egal. Bevorzugt der naechste ab jp (Reihenfolge), sonst der
 * naechstliegende davor. -1 = keiner. */
static int ip_pick(ip_list_t *A, const ip_op_t *o, unsigned jp, int raw)
{
    unsigned h = IP_HB(o->sig);
    int j, before = -1;
    for (j = ip_hhead[h]; j >= 0; j = ip_hnext[j]) {
        const ip_op_t *a = &A->ops[j];
        if (a->taken || a->sig != o->sig) { continue; }
        if (raw == 1 && a->rawhash != o->rawhash) { continue; }
        if (raw == 0 && a->rawhash == o->rawhash) { continue; }
        if ((unsigned)j >= jp) {
            if (before < 0 || (unsigned)j - jp <= jp - (unsigned)before) { return j; }
            return before;
        }
        before = j;
    }
    return before;
}
static float ip_cost(const ip_op_t *a, const ip_op_t *o); /* POPIN (W91) */
static int ip_pick_geo(ip_list_t *A, const ip_op_t *o, unsigned jp)
{
    int j, best = -1, besttk = -1;
    unsigned bd = 0xFFFFFFFFu, bdt = 0xFFFFFFFFu;
    for (j = ip_ghead[IP_HB(o->gkey)]; j >= 0; j = ip_gnext[j]) {
        const ip_op_t *a = &A->ops[j];
        unsigned d;
        if (a->gkey != o->gkey || a->rtv != o->rtv || a->nv != o->nv || a->rawhash != o->rawhash) {
            continue;
        }
        d = (unsigned)j >= jp ? (unsigned)j - jp : jp - (unsigned)j;
        if (g_cfg.interp_inst) { /* POPIN (W91): naechste Instanz statt Reihenfolge */
            float c = ip_cost(a, o);
            d = c >= IP_COST_INF ? 0xFFFFFFFEu : (unsigned)(c * 1.0e6f);
        }
        if (!a->taken) { if (d < bd) { bd = d; best = j; } }
        else if (d < bdt) { bdt = d; besttk = j; }
    }
    return best >= 0 ? best : besttk;
}

/* Praktisch unbewegt (W73): alle 4 Bezugs-Vertices springen < 1e-4 NDC
 * (~0,13 px bei 2560). Solche Draws (Cockpit-Teile mit bitweise leicht
 * anderer Matrix) exakt aus Tick N zeichnen - sonst weichen Zwischenbilder
 * durch Rundung um 1 Farbstufe vom stehenden Bild ab (W73_d7 A4). */
static int ip_still(const ip_op_t *a, const ip_op_t *o)
{
    int q;
    for (q = 0; q < 4; q++) {
        float c0[4], c1[4];
        ip_clip(a->pref[q], a->mvp, c0);
        ip_clip(o->pref[q], o->mvp, c1);
        if (c0[3] <= 1e-6f || c1[3] <= 1e-6f) { return 0; }
        if (fabsf(c1[0] / c1[3] - c0[0] / c0[3]) > 1e-4f || fabsf(c1[1] / c1[3] - c0[1] / c0[3]) > 1e-4f ||
            fabsf(c1[2] / c1[3] - c0[2] / c0[3]) > 1e-6f) {
            return 0;
        }
    }
    return 1;
}

/* ---------- POPIN (W91): Instanz-Zuordnung ----------
 * Befund W91: ein Modell, das mehrfach im Tick gezeichnet wird (Haeuser,
 * Cockpit-Teile: gleiche VS/Textur/PS/Vertexzahl UND gleiche Objektraum-
 * Vertices, nur andere Matrix), hat mehrere gleichwertige Partner. ip_pick
 * waehlt den naechsten freien in Draw-Reihenfolge - kommt eine Instanz ins
 * Bild (Culling) oder faellt eine heraus, verschiebt sich die Reihenfolge und
 * der Draw wird mit einer ANDEREN Instanz des Vorticks interpoliert: das Haus
 * fliegt in den Zwischenbildern von der Stelle des Nachbarn heran (Aufpoppen
 * fuer 1-3 Bilder je Tick), die richtige Instanz bleibt ohne Partner.
 * interp_inst=1: Partner = kleinster Bildsprung der 4 Bezugs-Vertices, nur
 * wenn auch umgekehrt kein anderer offener Draw des Ticks naeher an diesem
 * Partner liegt (gegenseitig naechster) und die Wahl eindeutig ist; sonst
 * exakt aus Tick N (30 Hz, aber nie falsch). */
static int ip_bhead[1u << IP_HBITS];
static int *ip_bnext;
static unsigned ip_bcap;

/* Bildsprung a -> o: groesster NDC-Sprung der 4 Bezugs-Vertices (wie
 * ip_plausible, aus den beim Aufzeichnen berechneten NDC). */
static float ip_cost_rn(const float arn[4][3], const ip_op_t *o)
{
    int q, front = 0;
    float m = 0.0f;
    for (q = 0; q < 4; q++) {
        float w0 = arn[q][2], w1 = o->rn[q][2];
        if (w0 > 1e-6f && w1 > 1e-6f) {
            float dx = fabsf(o->rn[q][0] - arn[q][0]), dy = fabsf(o->rn[q][1] - arn[q][1]);
            if (dx > m) { m = dx; }
            if (dy > m) { m = dy; }
            front++;
        } else if (!(w0 < -1e-6f && w1 < -1e-6f)) {
            return IP_COST_INF; /* w-Wechsel */
        }
    }
    return front ? m : 0.0f;
}
static float ip_cost(const ip_op_t *a, const ip_op_t *o) { return ip_cost_rn(a->rn, o); }

static int ip_bhash_build(ip_list_t *B)
{
    unsigned j;
    if (ip_bcap < B->nops) {
        int *nn = (int *)realloc(ip_bnext, B->nops * sizeof *nn);
        if (!nn) { return 0; }
        ip_bnext = nn;
        ip_bcap = B->nops;
    }
    memset(ip_bhead, 0xFF, sizeof ip_bhead);
    for (j = B->nops; j-- > 0;) {
        unsigned h;
        if (B->ops[j].kind != IP_DRAW) { continue; }
        h = IP_HB(B->ops[j].sig);
        ip_bnext[j] = ip_bhead[h];
        ip_bhead[h] = (int)j;
    }
    return 1;
}

/* Kleinster-Sprung-Kandidat in A (frei, gleiche Signatur + Eingangs-Hash).
 * *n = Zahl der Kandidaten, *c1/*c2 = bester/zweitbester Sprung. */
static unsigned st_ck_chk, st_ck_bad; /* DIAG(PERF-M2,W174) ip_match_compact=2: Selbstpruefung */
static int ip_inst_best_x(ip_list_t *A, const ip_op_t *o, int *n, float *c1, float *c2, int *second, int compact);
static int ip_inst_best(ip_list_t *A, const ip_op_t *o, int *n, float *c1, float *c2, int *second)
{
    int b = ip_inst_best_x(A, o, n, c1, c2, second, g_cfg.ip_match_compact > 0);
    if (g_cfg.ip_match_compact == 2) {
        int n2, s2, b2;
        float d1, d2;
        b2 = ip_inst_best_x(A, o, &n2, &d1, &d2, &s2, 0);
        st_ck_chk++;
        if (b2 != b || n2 != *n || s2 != *second || memcmp(&d1, c1, sizeof d1) != 0 || memcmp(&d2, c2, sizeof d2) != 0) {
            if (st_ck_bad++ < 8u) { HLOG_W("INTERP match_compact: Abweichung best %d/%d n %d/%d", b, b2, *n, n2); }
        }
        if ((st_ck_chk % 200000u) == 0u) { HLOG_I("INTERP match_compact Pruefung: %u Vergleiche, abweichend=%u", st_ck_chk, st_ck_bad); }
    }
    return b;
}
static int ip_inst_best_x(ip_list_t *A, const ip_op_t *o, int *n, float *c1, float *c2, int *second, int compact)
{
    int j, best = -1;
    *n = 0;
    *c1 = *c2 = IP_COST_INF;
    *second = -1;
    if (compact && ip_ck && ip_ckcap >= A->nops) { /* PERF(PERF-M2,W174): gleiche Pruefungen, dicht gepackt */
        for (j = ip_hhead[IP_HB(o->sig)]; j >= 0; j = ip_hnext[j]) {
            const ip_ck_t *k = &ip_ck[j];
            float c;
            if (k->sig != o->sig || k->rawhash != o->rawhash || A->ops[j].taken) { continue; }
            (*n)++;
            c = ip_cost_rn(k->rn, o);
            if (c < *c1) { *c2 = *c1; *second = best; *c1 = c; best = j; }
            else if (c < *c2) { *c2 = c; *second = j; }
        }
        return best;
    }
    for (j = ip_hhead[IP_HB(o->sig)]; j >= 0; j = ip_hnext[j]) {
        const ip_op_t *a = &A->ops[j];
        float c;
        if (a->taken || a->sig != o->sig || a->rawhash != o->rawhash) { continue; }
        (*n)++;
        c = ip_cost(a, o);
        if (c < *c1) { *c2 = *c1; *second = best; *c1 = c; best = j; }
        else if (c < *c2) { *c2 = c; *second = j; }
    }
    return best;
}

/* Gibt es in B einen anderen offenen Draw gleicher Art, der naeher an a liegt? */
static int ip_inst_closer(ip_list_t *B, unsigned oi, const ip_op_t *a, float c)
{
    int k;
    const ip_op_t *o = &B->ops[oi];
    for (k = ip_bhead[IP_HB(o->sig)]; k >= 0; k = ip_bnext[k]) {
        const ip_op_t *o2 = &B->ops[k];
        if ((unsigned)k == oi || o2->sig != o->sig || o2->rawhash != o->rawhash || o2->match >= 0) { continue; }
        if (o2->kind != IP_DRAW || o2->why != IP_W_NONE) { continue; } /* schon entschieden */
        if (ip_cost(a, o2) < c) { return 1; }
    }
    return 0;
}

/* FIX(W429 M3-ROAD-FIX) interp_p2hom: zwei Vortick-Kandidaten, die Durchgaenge DERSELBEN Lage sind (gleiche
 * Eingangsdaten, Vertexzahl, Matrix, Ziel und bitgleiche Bezugs-Vertices samt echter w), liefern im Zwischenbild
 * dieselbe Lage (aus A kommt nur die Position, Farbe/UV aus Tick N) - die Wahl ist dann gleichgueltig und nicht
 * mehrdeutig. Bisher wurden mehrfach gezeichnete Bodenstuecke (P2, ein Bezugs-Vertex an der Augenebene -> grosser
 * Sprung c1 = c2 > 0,02) "nicht eindeutig" exakt, und per Mehrpass-Konsistenz alle Durchgaenge der Instanz mit ihnen
 * (M3: ~8000 von ~8800 Spalt-Ecken exakt/gelerpt). Nur SB. */
static int ip_same_pass(const ip_op_t *x, const ip_op_t *y)
{
    if (!g_cfg.interp_p2hom || g_sba_loc) { return 0; }
    return x->nv == y->nv && x->rawhash == y->rawhash && x->rtv == y->rtv && x->p2w == y->p2w &&
           memcmp(x->mvp, y->mvp, sizeof x->mvp) == 0 && memcmp(x->pref, y->pref, sizeof x->pref) == 0 &&
           (!x->p2w || memcmp(x->prefw, y->prefw, sizeof x->prefw) == 0);
}

/* interp_inst=1: Partner fuer o (Index oi). -1 = keiner (neu im Bild bzw. nicht
 * eindeutig -> exakt). *amb = 1, wenn es Kandidaten gab, aber keiner eindeutig. */
/* W722 (#212): Instanzen eines Netzes gemeinsam zuordnen (render_interp_cam.h icm_inst_assign) - nur, wenn die Einzelwahl nicht
 * eindeutig ist (Kosten im Swap-Pfad, KONZEPT Abschnitt 28). Gruppe = alle Draws gleicher Signatur und Eingangsdaten in B bzw. A
 * (auch schon vergebene: die Zuordnung gilt fuer das ganze Netz); der Partner muss noch frei sein. -1 = keine Aussage. */
static int ip_inst_group(const ip_list_t *A, const ip_list_t *B, unsigned oi)
{
    const ip_op_t *o = &B->ops[oi];
    int ib[ICM_INST_MAX], ia[ICM_INST_MAX], nb = 0, na = 0, self = -1, j, k, p;
    double c[ICM_INST_MAX * ICM_INST_MAX];
    for (j = ip_hhead[IP_HB(o->sig)]; j >= 0; j = ip_hnext[j]) {
        const ip_op_t *a = &A->ops[j];
        if (a->kind != IP_DRAW || a->sig != o->sig || a->rawhash != o->rawhash) { continue; }
        if (na == ICM_INST_MAX) { return -1; }
        ia[na++] = j;
    }
    for (k = ip_bhead[IP_HB(o->sig)]; k >= 0; k = ip_bnext[k]) {
        const ip_op_t *o2 = &B->ops[k];
        if (o2->kind != IP_DRAW || o2->sig != o->sig || o2->rawhash != o->rawhash) { continue; }
        if (nb == ICM_INST_MAX) { return -1; }
        if ((unsigned)k == oi) { self = nb; }
        ib[nb++] = k;
    }
    if (self < 0 || !na) { return -1; }
    for (k = 0; k < nb; k++) {
        for (j = 0; j < na; j++) {
            float cc = ip_cost(&A->ops[ia[j]], &B->ops[ib[k]]);
            c[k * na + j] = cc >= IP_COST_INF ? 1e6 : (double)cc;
        }
    }
    p = icm_inst_assign(c, nb, na, self);
    if (p < 0 || A->ops[ia[p]].taken) { return -1; }
    return ia[p];
}

static int ip_pick_inst(ip_list_t *A, ip_list_t *B, unsigned oi, int *amb)
{
    const ip_op_t *o = &B->ops[oi];
    int n, best, second;
    float c1, c2;
    *amb = 0;
    best = ip_inst_best(A, o, &n, &c1, &c2, &second);
    if (best < 0) { return -1; }
    if (n > 1) { st_imulti++; }
    /* eindeutig: Zweitbester deutlich weiter weg (oder beide praktisch gleich nah) und gegenseitig naechster */
    if (c1 >= IP_COST_INF ||
        (second >= 0 && c2 < 2.0f * c1 && c2 > 0.02f && !ip_same_pass(&A->ops[best], &A->ops[second])) ||
        ip_inst_closer(B, oi, &A->ops[best], c1)) {
        int r = ip_inst_group(A, B, oi); /* W722: die Zuordnung aller Instanzen des Netzes entscheidet, wo die Einzelwahl es nicht kann */
        if (r >= 0) { st_irest++; return r; }
        *amb = 1;
        return -1;
    }
    return best;
}

/* DIAG(POPIN,W91): Pixel-Huellrechteck der 4 Bezugs-Vertices im Ziel-Viewport
 * (grob, nur Lagevergleich). 0 = nicht vor der Kamera. */
static int ip_refbox(const ip_op_t *o, int bb[4])
{
    int q, n = 0;
    bb[0] = bb[1] = 1 << 30;
    bb[2] = bb[3] = -(1 << 30);
    for (q = 0; q < 4; q++) {
        float c[4];
        int x, y;
        ip_clip(o->pref[q], o->mvp, c);
        if (c[3] <= 1e-6f) { continue; }
        x = (int)(o->vp.TopLeftX + (c[0] / c[3] + 1.0f) * 0.5f * o->vp.Width);
        y = (int)(o->vp.TopLeftY + (1.0f - c[1] / c[3]) * 0.5f * o->vp.Height);
        if (x < bb[0]) { bb[0] = x; }
        if (y < bb[1]) { bb[1] = y; }
        if (x > bb[2]) { bb[2] = x; }
        if (y > bb[3]) { bb[3] = y; }
        n++;
    }
    return n;
}

static void ip_iwrong_log(const ip_list_t *A, const ip_list_t *B, unsigned i, int found, int best)
{
    static unsigned nlog;
    int b0[4], b1[4], b2[4];
    const ip_op_t *o = &B->ops[i];
    if (!sb_in_mission() || nlog >= 4000u) { return; } /* nur Spielermission (W232 statt Ladezaehler == 4), gedeckelt */
    if (g_cfg.pf_ring > 0 && !sb_pf_active()) { return; } /* mit pf_ring nur waehrend der Bildfolgen */
    nlog++;
    ip_refbox(o, b0);
    ip_refbox(&A->ops[found], b1);
    ip_refbox(&A->ops[best], b2);
    HLOG_I("INTERP iwrong f=%u i=%u n=%u %s sig=%08X raw=%08X partner=%d sprung=%.3f naechste=%d sprung=%.3f "
           "box=%d,%d,%d,%d partnerbox=%d,%d,%d,%d naechstebox=%d,%d,%d,%d",
           B->frame, i, o->nv, o->rtv == g_rtv ? "BB" : "RT", o->sig, o->rawhash, found,
           (double)ip_cost(&A->ops[found], o), best, (double)ip_cost(&A->ops[best], o),
           b0[0], b0[1], b0[2], b0[3], b1[0], b1[1], b1[2], b1[3], b2[0], b2[1], b2[2], b2[3]);
}

/* POPIN (W91): 16-Bit-Schluessel Instanz-Durchgang = gkey + Matrix (FNV). */
static unsigned ip_mvpkey(const ip_op_t *o)
{
    const unsigned char *b = (const unsigned char *)o->mvp;
    unsigned h = 2166136261u ^ o->gkey, k;
    for (k = 0; k < sizeof o->mvp; k++) { h = (h ^ b[k]) * 16777619u; }
    return (h ^ (h >> 16)) & 0xFFFFu;
}
/* P2-Draws (vorab transformiert) haben eine affine Bildraum-Matrix: die Kamera steckt schon in den Vertices. */
int ip_mvp_affine(const float m[16]) { return m[3] == 0.0f && m[7] == 0.0f && m[11] == 0.0f; }
/* FIX(W506 ISSUE-105) loc_tree_fix: Baeume in LoC-Zwischenbildern (Befund W506_D1/D2, Mission 01, Drehen): kleine texturierte
 * Welt-Draws mit eigener Matrix (n = 3 je Dreieck) haben oft einen Partner, der nicht zur Kamera der Welt passt (Nachbar-
 * Dreieck bzw. anderer Baum) und glitten von dort (2-9 px, "Baeume wackeln" #105). Fuer kleine texturierte perspektivische
 * Welt-Draws (<= 64 Vertices, mit Tiefe, nicht eigener/anderer VT, kein Effekt-Draw) im Weltziel: weicht der Partner von der
 * Kamera der Welt ab (> 0,003 NDC + 5 % der Ausdehnung) und passt ein anderer Vortick-Draw gleicher Signatur/Vertexzahl als
 * ruhendes Objekt (<= 0,01 NDC, hoechstens halber Fehler), ist der Partner falsch -> ohne Partner (W618 R2: im Weltraum
 * gehalten, mit der angezeigten Kamera). Exakte Baeume brauchen seit dem Kamera-Modell nichts mehr. Nur LoC. */
unsigned st_w506_part, st_w506_keep, st_w506_mov, st_w506_n; /* Zaehler (LOCINTERP baum506) */
/* DIAG(W561) loc_trs_diag Bit 4: je Tick-Paar eine Zeile LOCTRS baum (hoechstens 600; mit Bit 2 nur waehrend pf_ring):
 * Baum-Kandidaten wie W506 (klein, texturiert, perspektivisch, mit Tiefe) nach Zuordnung; fuer gelerpte der Weg der Bezugs-
 * Vertices zwischen Vortick-Lage und Tick N (Pixel der Bildhoehe). Zeile LOCINTERP baum561 (immer mit loc_tree_fix, nur
 * Zaehler): Ticks, davon mit stehender Kamera (Tickweg < 0,5 px), Baum-Kandidaten je Kategorie, bei stehender Kamera sichtbare
 * gelerpte Kandidaten mit > 2 px Weg zwischen Vortick und Tick N (= Bewegung in den Spieldaten bzw. falscher Partner). */
unsigned st_w561_sl, st_w561_bl, st_w561_tmany, st_w561_ticks, st_w561_still, st_w561_n, st_w561_st, st_w561_lp, st_w561_ex, st_w561_mv;
double st_w561_max;
static int ipt_cand(const ip_op_t *o)
{
    return o->kind == IP_DRAW && o->cls && o->dsv && o->has_tex && o->nv <= 64u && !o->nolerp && o->fxk != 1u &&
           o->wlc != 2u && o->wlc != 4u && o->law <= 1u && !ip_mvp_affine(o->mvp);
}
static void w561_tree_note(const ip_list_t *A, const ip_list_t *B)
{
    static unsigned nl;
    unsigned i, n = 0, nst = 0, nlp = 0, nex = 0, nfar = 0, nmv = 0;
    double Di[16], mx = 0.0, mxs = 0.0, px = 0.5 * (double)g_cfg.height;
    int cam = ic_tick_cam(B, A, NULL, Di), still = !cam || icm_probe_dev(Di, NULL, ICM_PROBE_Z) * px < 0.5;
    for (i = 0; i < B->nops; i++) {
        const ip_op_t *o = &B->ops[i];
        const ip_op_t *a;
        double d = 0.0;
        int q, vis = 0;
        if (!ipt_cand(o)) { continue; }
        n++;
        if (o->why == IP_W_STATIC) { nst++; continue; }
        if (!o->flag || o->match < 0 || (unsigned)o->match >= A->nops) { nex++; continue; }
        a = &A->ops[o->match];
        for (q = 0; q < 4; q++) {
            double ca[4], cb[4];
            ipt_clip(a->pref[q], a->mvp, ca);
            ipt_clip(o->pref[q], o->mvp, cb);
            if (ca[3] > 1e-6 && cb[3] > 1e-6) {
                d = fmax(d, fmax(fabs(ca[0] / ca[3] - cb[0] / cb[3]), fabs(ca[1] / ca[3] - cb[1] / cb[3])));
                if (fabs(cb[0] / cb[3]) <= 1.1 && fabs(cb[1] / cb[3]) <= 1.1) { vis = 1; }
            }
        }
        d *= px;
        nlp++;
        if (d > 2.0) { nfar++; }
        if (d > mx) { mx = d; }
        if (still && vis && d > 2.0) {
            nmv++;
            mxs = fmax(mxs, d);
            if ((g_cfg.loc_trs_diag & 8) && st_w561_bl < 40u && (!(g_cfg.loc_trs_diag & 2) || sb_pf_active())) { /* DIAG(W561) Bit 8 */
                st_w561_bl++;
                HLOG_I("LOCTRS bew f=%u i=%u/%d why=%u n=%u tex=%X vs=%X weg=%.1fpx B: %.3f,%.3f w=%.3g", B->frame, i, o->match, o->why,
                       o->nv, o->pxp, o->pvs, d, (double)o->rn[0][0], (double)o->rn[0][1], (double)o->rn[0][2]);
            }
        }
    }
    st_w561_ticks++;
    if (still) { st_w561_still++; }
    st_w561_n += n; st_w561_st += nst; st_w561_lp += nlp; st_w561_ex += nex; st_w561_mv += nmv;
    if (nmv >= 8u) { st_w561_tmany++; } /* viele Baum-Dreiecke zugleich bewegt (ganzer Baum), nicht ein Einzelteil */
    if (mxs > st_w561_max) { st_w561_max = mxs; }
    if (!(g_cfg.loc_trs_diag & 4) || !n || nl >= 600u || ((g_cfg.loc_trs_diag & 2) && !sb_pf_active())) { return; }
    nl++;
    HLOG_I("LOCTRS baum f=%u ser=%u kamera=%d n=%u ruhend=%u exakt=%u gelerpt=%u (>2px %u, max %.1fpx)", B->frame, B->serial, cam,
           n, nst, nex, nlp, nfar, mx);
}
static void w506_tree_fix(ip_list_t *A, ip_list_t *B, unsigned *nlerp)
{
    unsigned i;
    double Dw[16];
    if (!ic_tick_cam(B, A, NULL, Dw)) { return; } /* Kamera der Welt fehlt: alt */
    for (i = 0; i < B->nops; i++) {
        ip_op_t *o = &B->ops[i];
        const ip_op_t *a;
        double cw[4][4], ext, dev, best = 1e9;
        int j, nc = 0;
        if (!ipt_cand(o) || !o->flag || o->rtv != B->cam_wt || o->match < 0 || (unsigned)o->match >= A->nops) { continue; }
        if (!ipt_world((const float (*)[4])o->pref, o->mvp, Dw, cw, &ext)) { continue; }
        st_w506_n++;
        a = &A->ops[o->match];
        dev = ipt_dev((const float (*)[4])a->pref, a->mvp, (const double (*)[4])cw);
        if (dev <= ipt_tol(ext)) { st_w506_keep++; continue; } /* Partner passt zur Kamera der Welt */
        /* passt ein anderer Vortick-Draw gleicher Signatur/Vertexzahl als ruhendes Objekt? (Vorpruefung: Bezugs-Vertex 0) */
        for (j = ip_hhead[IP_HB(o->sig)]; j >= 0 && nc < 256; j = ip_hnext[j]) {
            const ip_op_t *c = &A->ops[j];
            double e;
            if (j == o->match || c->sig != o->sig || c->nv != o->nv || c->kind != IP_DRAW || c->rtv != o->rtv) { continue; }
            if (cw[0][3] > 1e-6 && c->rn[0][2] > 1e-6f &&
                (fabs((double)c->rn[0][0] - cw[0][0] / cw[0][3]) > 2.0 * IPT_REST || fabs((double)c->rn[0][1] - cw[0][1] / cw[0][3]) > 2.0 * IPT_REST)) { continue; }
            nc++;
            e = ipt_dev((const float (*)[4])c->pref, c->mvp, (const double (*)[4])cw);
            if (e < best) { best = e; }
        }
        if (!ipt_wrong_partner(dev, ipt_tol(ext), best)) { st_w506_mov++; continue; } /* bewegt mit richtigem Partner */
        o->flag = 0; o->why = IP_W_NOMATCH; /* falscher Partner -> R2 (im Weltraum gehalten) */
        if (*nlerp) { (*nlerp)--; }
        st_w506_part++;
    }
}

const char *pr_why(unsigned w)
{
    return w == IP_W_LERP ? "lerp" : w == IP_W_RAWLERP ? "rawlerp" : w == IP_W_NOMATCH ? "nomatch" :
           w == IP_W_RAWCHG ? "rawchg" : w == IP_W_REJECT ? "reject" : w == IP_W_STATIC ? "static" : "?";
}

/* DIAG(W340 LOC-FRAMES, interp_diag>=1, nur LoC): Gruende der unplausiblen Zuordnungen (reject) */
unsigned li_rj_w, li_rj_j[4], li_rj_big, li_rj_n;
static void li_rej_note(const ip_op_t *a, const ip_op_t *o)
{
    int q, wx = 0;
    float mj = 0.0f;
    for (q = 0; q < 4; q++) {
        float c0[4], c1[4];
        ip_clip(a->pref[q], a->mvp, c0);
        ip_clip(o->pref[q], o->mvp, c1);
        if (c0[3] > 1e-6f && c1[3] > 1e-6f) {
            float dx = fabsf(c1[0] / c1[3] - c0[0] / c0[3]), dy = fabsf(c1[1] / c1[3] - c0[1] / c0[3]);
            if (dx > mj) { mj = dx; }
            if (dy > mj) { mj = dy; }
        } else if (!(c0[3] < -1e-6f && c1[3] < -1e-6f)) {
            wx = 1;
        }
    }
    li_rj_n++;
    if (o->nv >= 1000u) { li_rj_big++; }
    if (wx) { li_rj_w++; }
    else { li_rj_j[mj < 0.75f ? 0 : mj < 1.0f ? 1 : mj < 2.0f ? 2 : 3]++; }
}
unsigned st_p2c[5]; /* gelerpt reject 3D, reject P2, nomatch 3D, nomatch P2, Kamera passt nicht */
unsigned st_p2e[6]; /* abgelehnt nach Fehler: <0,1 / <0,2 / <0,5 / <1 / >=1 / keine Kamera; DIAG-Verteilung */
unsigned st_p2ok[4]; /* angenommen nach Fehler: <1e-3 / <5e-3 / <2e-2 / <=0,05 */
static float ip_p2hom_err(const ip_op_t *a, const ip_op_t *o, int p2, const double D[8][16], int nD)
{
    int x, q, j;
    float best = 1e30f;
    for (x = 0; x < nD; x++) {
        float emax = 0.0f;
        for (q = 0; q < 4 && emax <= best; q++) {
            float c0[4], c1[4];
            double p[4], dx, dy, dw, nb, e;
            ip_clip(a->pref[q], a->mvp, c0);
            ip_clip(o->pref[q], o->mvp, c1);
            if (p2) { /* Strom schon durch w geteilt (w = 1): Clip-Lage = Bildlage * echte w */
                for (j = 0; j < 3; j++) { c0[j] *= a->prefw[q]; c1[j] *= o->prefw[q]; }
                c0[3] = a->prefw[q]; c1[3] = o->prefw[q];
            }
            for (j = 0; j < 4; j++) {
                p[j] = c0[0] * D[x][0 * 4 + j] + c0[1] * D[x][1 * 4 + j] + c0[2] * D[x][2 * 4 + j] + c0[3] * D[x][3 * 4 + j];
            }
            dx = p[0] - c1[0]; dy = p[1] - c1[1]; dw = p[3] - c1[3];
            nb = fabs(c1[0]) + fabs(c1[1]) + fabs(c1[3]) + fabs(p[0]) + fabs(p[1]) + fabs(p[3]);
            e = nb > 1e-9 ? 2.0 * (fabs(dx) + fabs(dy) + fabs(dw)) / nb : 1.0;
            if ((float)e > emax) { emax = (float)e; }
        }
        if (emax < best) { best = emax; }
    }
    return best;
}
static void ip_p2hom_cam(ip_list_t *A, ip_list_t *B)
{
    unsigned i;
    double D[1][16];
    const int haveD = ic_tick_cam(A, B, NULL, D[0]); /* W618: Kamera-Schritt der Welt (Clip N-1 -> N) aus den Listenkameras */
    for (i = 0; i < B->nops; i++) {
        ip_op_t *o = &B->ops[i];
        ip_op_t *a;
        int nD, p2, g = -1, nm;
        float best;
        if (o->kind != IP_DRAW || !o->cls || o->flag) { continue; }
        nm = o->why == IP_W_NOMATCH;
        if (nm) {
            if (o->match >= 0) { continue; }
            g = ip_pick_geo(A, o, 0);
            if (g < 0 || A->ops[g].taken) { continue; }
            a = &A->ops[g];
        } else {
            if (o->why != IP_W_REJECT || o->match < 0 || (unsigned)o->match >= A->nops) { continue; }
            a = &A->ops[o->match];
        }
        p2 = ip_mvp_affine(o->mvp);
        if (a->kind != IP_DRAW || !a->cls || a->rawhash != o->rawhash || a->nv != o->nv || p2 != ip_mvp_affine(a->mvp) ||
            a->rtv != o->rtv || a->ib1 != o->ib1) { continue; }
        if (p2 && (!a->p2w || !o->p2w || !A->wb_ok || !B->wb_ok || !sb_ip_hlerp())) { continue; }
        nD = haveD && o->rtv == B->cam_wt;
        best = nD ? ip_p2hom_err(a, o, p2, D, nD) : 1e30f;
        if (best <= (nm ? P2HC_TOL_NM : P2HC_TOL)) {
            if (nm) { o->match = g; a->taken = 1; }
            o->flag = 1; o->why = IP_W_LERP; /* reject-Zaehler bleibt (Schnitt-Erkennung) */
            st_p2c[(nm ? 2 : 0) + (p2 ? 1 : 0)]++;
            st_p2ok[best < 1e-3f ? 0 : best < 5e-3f ? 1 : best < 2e-2f ? 2 : 3]++;
        } else {
            static unsigned nl;
            st_p2c[4]++;
            st_p2e[!nD ? 5 : best < 0.1f ? 0 : best < 0.2f ? 1 : best < 0.5f ? 2 : best < 1.0f ? 3 : 4]++;
            if (g_cfg.seam_diag > 0 && nl < (unsigned)g_cfg.seam_diag && (g_cfg.pf_ring <= 0 || sb_pf_active())) { /* W429 DIAG */
                nl++;
                HLOG_I("P2HC f=%u i=%u n=%u p2=%d %s kameras=%d fehler=%.3g", B->frame, i, o->nv, p2, nm ? "nomatch" : "reject", nD, (double)best);
            }
        }
    }
}

/* W674: Ruhe-Raum-Messung eines Paars (icm_rest, render_interp_cam.h) mit dem Kamera-Schritt D der Kamera des Draws
 * (ic_op_step: Weltkamera bzw. Kamera seines Ziels, W628). Alle drei Paar-Regeln stehen darauf:
 *  - W623 (#170 Keile) Vertex-Lerp neuer Eingangsdaten nur bei denselben Weltpunkten (icm_rest_same_points): neu tesselierte
 *    Gelaendestuecke (anderes Gitter, LoC beim Fahren) morphten im Zwischenbild und rissen gegen ihre Nachbarn auf; sonst R2.
 *  - W628 (#172) am Auge fest (icm_rest_kfix): gehaltene Draws, die in ihrer Kamera ruhen, haelt R2 im Kameraraum (Tick N wie
 *    gezeichnet) - im Weltraum gehalten sprang ein am Auge fester Draw um den Kamera-Schritt (eigener VT: dunkle Keile).
 *  - W653 (#198/#195) Paar-Plausibilitaet (icm_rest_pair): Der Bildweg (ip_plausible) taugt nahe der Augenebene nicht: Teile
 *    des eigenen VT (Waffenarm, Rumpf), die mit der Kamera fahren und sich zugleich gegen sie bewegen, fielen durch und wurden
 *    in der Welt gehalten (Saegezahn). Im Kamera-Modell ist R1 fuer ein echtes Paar immer richtig (lerp(W_N-1, W_N) * K, ohne
 *    Teilung durch w); zu pruefen ist nur, ob es dasselbe Objekt ist: Weg im ruhenden Bezugsraum hoechstens ICM_PAIR_REL der
 *    Punktgroesse - dieselbe Strenge wie interp_maxjump fuer Punkte im Bild (0,5 NDC Seitweg bei |c| ~ 2,5 w). Fremde Instanz,
 *    Teleport, Wurfteile (Weg in beiden Raeumen gross) bleiben verworfen.
 *    Nur LoC (wie W448): In LoC trennt der Weg sauber (Fahrt/Ausweichen: 99 % der Kandidaten < 0,05, verworfen > 0,2); in SB
 *    siehe KONZEPT_KAMERA_MODELL Abschnitt 22 (W674-Pruefung).
 * 1 = gemessen (Kamera des Draws in beiden Listen bekannt). */
static int ip_rest(const ip_list_t *A, const ip_list_t *B, const ip_op_t *a, const ip_op_t *o, icm_rest_t *r)
{
    float c0[4][4], c1[4][4];
    double D[16];
    if (!ic_op_step(A, B, o, D)) { return 0; }
    ip_ref_clip(a, o, c0, c1);
    icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, r);
    return 1;
}
/* W744 (#219): Vertex-Lerp neuer Eingangsdaten (a -> o, Vertex k <-> k) nur, wenn JEDER Vertex in beiden Ticks derselbe Weltpunkt
 * ist (icm_raw_all_same, Regel W623 fuer alle Vertices statt der 4 Bezuege). Ohne Kamera-Schritt prueft W623 nicht (Ergebnis 1,
 * wie bisher); fehlen die Objekt-Lagen eines der beiden Draws (ip_vpos nicht gewachsen) oder passt die Vertexzahl nicht, ist die
 * Zuordnung nicht belegt (0 = halten). Zaehler und Kosten: Zeile INTERP cam8. */
volatile LONG ic_st_rawfull[3]; /* geprueft, gehalten, Vertices */
volatile LONG ic_st_p2rest[4]; /* W764 (Zeile INTERP p2welt764) */
volatile LONG64 ic_st_rawfull_q;
static int ip_raw_same(const ip_list_t *A, const ip_list_t *B, const ip_op_t *a, const ip_op_t *o)
{
    const int ai = (int)(A - g_ipl), bi = (int)(B - g_ipl);
    double D[16];
    LONGLONG q0;
    int ok;
    if (!ic_op_step(A, B, o, D)) { return 1; }
    InterlockedIncrement(&ic_st_rawfull[0]);
    if (a->nsv != o->nsv || !ip_vpos[ai] || !ip_vpos[bi] || a->vstart + a->nsv > ip_vposcap[ai] ||
        o->vstart + o->nsv > ip_vposcap[bi]) {
        InterlockedIncrement(&ic_st_rawfull[1]);
        return 0;
    }
    q0 = ip_now();
    ok = icm_raw_all_same((const float (*)[4])ip_vpos[ai] + a->vstart, a->mvp, (const float (*)[4])ip_vpos[bi] + o->vstart, o->mvp,
                          o->nsv, D);
    InterlockedExchangeAdd64(&ic_st_rawfull_q, ip_now() - q0);
    InterlockedExchangeAdd(&ic_st_rawfull[2], (LONG)o->nsv);
    if (!ok) {
        static LONG nlog, nblk;
        InterlockedIncrement(&ic_st_rawfull[1]);
        if (B->serial / 600u != (unsigned)nblk) { nblk = (LONG)(B->serial / 600u); nlog = 0; }
        if (InterlockedIncrement(&nlog) <= (g_cfg.interp_diag >= 1 ? 2000 : 6)) { /* wie INTERP auge: Draw im F11-Log benennen */
            const float (*P0)[4] = (const float (*)[4])ip_vpos[ai] + a->vstart, (*P1)[4] = (const float (*)[4])ip_vpos[bi] + o->vstart;
            unsigned k, nd = 0, nw = 0, kw = 0;
            double ew = -1.0, xw = 0.0, yw = 0.0;
            for (k = 0; k < o->nsv; k++) { /* nur fuer die Zeile: Vertices an anderem Weltpunkt (davon w-Wechsel), groesster Restweg */
                double c[4], c1[4], d[4], e;
                int j;
                for (j = 0; j < 4; j++) {
                    c[j] = P0[k][0] * a->mvp[j] + P0[k][1] * a->mvp[4 + j] + P0[k][2] * a->mvp[8 + j] + P0[k][3] * a->mvp[12 + j];
                    c1[j] = P1[k][0] * o->mvp[j] + P1[k][1] * o->mvp[4 + j] + P1[k][2] * o->mvp[8 + j] + P1[k][3] * o->mvp[12 + j];
                }
                for (j = 0; j < 4; j++) { d[j] = c[0] * D[j] + c[1] * D[4 + j] + c[2] * D[8 + j] + c[3] * D[12 + j]; }
                if (icm_raw_point_same(d, c1)) { continue; }
                nd++;
                if (!(d[3] > 1e-6 && c1[3] > 1e-6)) { nw++; continue; }
                e = fabs(d[0] / d[3] - c1[0] / c1[3]) + fabs(d[1] / d[3] - c1[1] / c1[3]);
                if (e > ew) { ew = e; kw = k; xw = c1[0] / c1[3]; yw = c1[1] / c1[3]; }
            }
            HLOG_I("INTERP raw744: f=%u i=%u n=%u/%u law=%u tex=%X anders=%u (w-Wechsel %u) Vertex %u Restweg %.3g NDC bei ndc_tick=%.2f,%.2f "
                   "(Vertex-Lerp neuer Eingangsdaten -> gehalten)", B->frame, (unsigned)(o - B->ops), o->nv, o->nsv, o->law, o->has_tex,
                   nd, nw, kw, ew, xw, yw);
        }
    }
    return ok;
}
/* W675 (#180): gehaltener Draw o (mit oder ohne Partner), dessen Weltlage mit der Kamera des Vorticks Bezugs-Vertices vor das
 * Auge ruecken wuerde, die Tick-Bild und Partner hinter dem Auge zeigen (Regel icm_hold_reveals). 1 = im Kameraraum halten. */
static int ip_eye_hold(const ip_list_t *A, const ip_list_t *B, const ip_op_t *o)
{
    const ip_op_t *a = (o->match >= 0 && (unsigned)o->match < A->nops) ? &A->ops[o->match] : NULL;
    float cn[4][4], ca[4][4];
    double D[16], Di[16];
    int q;
    if (!ic_op_step(A, B, o, D) || !icm_inv(Di, D)) { return 0; }
    for (q = 0; q < 4; q++) {
        ip_clip(o->pref[q], o->mvp, cn[q]);
        if (a) { ip_clip(a->pref[q], a->mvp, ca[q]); }
    }
    return icm_hold_reveals((const float (*)[4])cn, a ? (const float (*)[4])ca : NULL, Di);
}
/* W721 (#219/#221/#218): gelerpter Draw o mit Partner a, dessen R1-Bahn (Objekt-Lerp mal Kamera-Lerp, icm_lerp_reveals) einen
 * Bezugs-Vertex vor die Nahebene fuehrt, den Tick-Bild und Vortick dahinter zeigen. Nur Draws, die das Kamera-Modell mit K(t)
 * abbildet (ic_mats0): Weltkamera bzw. Nebenkamera, nicht Augen-Rahmen (dort schon Kameraraum) und nicht Schattenziele (Lichtzeit
 * L_N, Bahn linear). 1 = im Kameraraum lerpen (lerp(mvp_N-1, mvp_N): die Bahn ist linear, z bleibt zwischen den Ticks). */
static int ip_eye_lerp(const ic_pair_cam_t *pc, const ip_list_t *B, const ip_op_t *a, const ip_op_t *o)
{
    float cn[4][4], ca[4][4];
    const double *E1, *Di;
    int q, behind = 0;
    for (q = 0; q < 4 && !behind; q++) { /* nur Clip-z der Bezuege (Nahebene, ICM_NEAR_COL) - billig im Swap-Pfad (W718) */
        const int k = ICM_NEAR_COL;
        const float za = a->pref[q][0] * a->mvp[k] + a->pref[q][1] * a->mvp[4 + k] + a->pref[q][2] * a->mvp[8 + k] + a->pref[q][3] * a->mvp[12 + k];
        const float zn = o->pref[q][0] * o->mvp[k] + o->pref[q][1] * o->mvp[4 + k] + o->pref[q][2] * o->mvp[8 + k] + o->pref[q][3] * o->mvp[12 + k];
        behind = za <= 1e-6f && zn <= 1e-6f;
    }
    if (!behind) { return 0; } /* Normalfall: kein Bezug in beiden Ticks hinter der Nahebene */
    if (o->eye || o->lsk || (o->law != 1u && o->xc && o->xc - 1u < B->cam_nx && B->cam_xsh[o->xc - 1u])) { return 0; }
    if (!ic_op_steps(pc, B, o, &E1, &Di)) { return 0; } /* Schritte einmal je Paar (W718: keine Inversion je Draw im Swap-Pfad) */
    ip_ref_clip(a, o, ca, cn);
    return icm_lerp_reveals((const float (*)[4])cn, (const float (*)[4])ca, E1, Di);
}
static int ip_pair_rest(const ip_list_t *A, const ip_list_t *B, const ip_op_t *a, const ip_op_t *o)
{
    icm_rest_t rs;
    double r;
    int fr = 0, b;
    if (!g_sba_loc || a->rawhash != o->rawhash || a->nv != o->nv || !ip_rest(A, B, a, o, &rs)) { return 0; }
    r = icm_rest_pair(&rs, &fr);
    b = r < 0.05 ? 0 : r < 0.1 ? 1 : r < 0.2 ? 2 : r < 0.4 ? 3 : r < 0.8 ? 4 : 5;
    InterlockedIncrement(&ic_st_prh[b]);
    if (r > ICM_PAIR_REL) { InterlockedIncrement(&ic_st_prej); return 0; }
    InterlockedIncrement(&ic_st_prest[fr ? 1 : 0]);
    return 1;
}

/* DIAG(W742 #180/#166) loc_interp_dbg Bit 32: volle Nahebenen-Pruefung ueber ALLE Vertices (ip_vpos) - dieselben Bahnen wie
 * icm_hold_reveals (R2 im Weltraum, Bahnende t -> 0) und icm_lerp_reveals (R1, quadratische Bezier-Kurve), aber je Vertex statt an
 * den 4 Bezuegen. Je Draw: deckt die Bahn einen Vertex auf, den Tick-Bild (und Partner, gleiche Vertexzahl: Vertex k <-> k wie der
 * Lerp-VS) hinter der Nahebene zeigen? "regel" = kfix 2 schon gesetzt (4 Bezuege), "luecke" = nur ein Nicht-Bezug deckt auf.
 * Zeile INTERP auge_voll je 600 Paare, Detailzeilen der ersten 40 Luecken je Block. Nur Diagnose, aendert nichts. */
static LONG s_ef_pairs, s_ef_draws, s_ef_full, s_ef_rule, s_ef_gap, s_ef_gaph, s_ef_gaps, s_ef_ln, s_ef_lns, s_ef_lnr, s_ef_rulenofull;
static void ip_eye_full_diag(const ip_list_t *A, const ip_list_t *B, const ic_pair_cam_t *pc)
{
    const int ai = (int)(A - g_ipl), bi = (int)(B - g_ipl), k = ICM_NEAR_COL;
    const float (*PA)[4] = (const float (*)[4])ip_vpos[ai], (*PB)[4] = (const float (*)[4])ip_vpos[bi];
    unsigned i, v;
    if (PA && PB) {
        for (i = 0; i < B->nops; i++) {
            const ip_op_t *o = &B->ops[i];
            const ip_op_t *a = (o->match >= 0 && (unsigned)o->match < A->nops) ? &A->ops[o->match] : NULL;
            const double *E1, *Di;
            int lerp, pa, q;
            unsigned nrev = 0, nbeh = 0, vbest = 0;
            double zbest = 0.0;
            float cb[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            if (o->kind != IP_DRAW || !o->cls || o->why == IP_W_STATIC || o->eye || o->lsk || o->kfix == 1u) { continue; }
            if (!ic_op_steps(pc, B, o, &E1, &Di) || o->vstart + o->nsv > ip_vposcap[bi]) { continue; }
            lerp = o->flag != 0;
            pa = a && a->nsv == o->nsv && a->vstart + a->nsv <= ip_vposcap[ai];
            if (lerp && (!pa || (o->law != 1u && o->xc && o->xc - 1u < B->cam_nx && B->cam_xsh[o->xc - 1u]))) { continue; }
            s_ef_draws++;
            for (v = 0; v < o->nsv; v++) {
                float cn[4], ca[4];
                double z;
                ip_clip(PB[o->vstart + v], o->mvp, cn);
                if (cn[k] > 1e-6f) { continue; }
                if (pa) { ip_clip(PA[a->vstart + v], a->mvp, ca); if (ca[k] > 1e-6f) { continue; } }
                nbeh++;
                if (lerp) {
                    const double b = 0.5 * (ca[0] * E1[k] + ca[1] * E1[4 + k] + ca[2] * E1[8 + k] + ca[3] * E1[12 + k] +
                                            cn[0] * Di[k] + cn[1] * Di[4 + k] + cn[2] * Di[8 + k] + cn[3] * Di[12 + k]);
                    if (!icm_bez_front((double)ca[k], b, (double)cn[k])) { continue; }
                    z = ((double)ca[k] * cn[k] - b * b) / ((double)ca[k] - 2.0 * b + cn[k]); /* Scheitel der Bahn */
                } else {
                    z = cn[0] * Di[k] + cn[1] * Di[4 + k] + cn[2] * Di[8 + k] + cn[3] * Di[12 + k]; /* Bahnende t -> 0 */
                    if (z <= 1e-6) { continue; }
                }
                if (!nrev || z > zbest) { zbest = z; vbest = v; memcpy(cb, cn, sizeof cb); }
                nrev++;
            }
            if (o->kfix == 2u) { s_ef_rule++; if (!nrev) { s_ef_rulenofull++; } }
            if (nrev) { s_ef_full++; }
            if (nrev && o->kfix != 2u) { s_ef_gap++; if (!lerp) { s_ef_gaph++; } if (o->nsv <= 64u) { s_ef_gaps++; } }
            if ((nrev && o->kfix != 2u) ? (o->nsv <= 64u ? s_ef_lns++ < 40 : s_ef_ln++ < 15) : (o->kfix == 2u && s_ef_lnr++ < 20)) {
                float zr[4];
                for (q = 0; q < 4; q++) { float c[4]; ip_clip(o->pref[q], o->mvp, c); zr[q] = c[k]; }
                HLOG_I("INTERP auge_voll: %s f=%u i=%u bahn=%s why=%s n=%u nsv=%u/%d topo=%u law=%u xc=%u wlc=%u fx=%u tex=%X vt1=%u "
                       "p=%d auf=%u/%u hinter v=%u z_bild=%.3f c_tick=%.2f,%.2f,%.2f,%.2f z_bezug=%.2f,%.2f,%.2f,%.2f",
                       o->kfix == 2u ? "regel" : "luecke", B->frame, i, lerp ? "r1" : "r2", pr_why(o->why), o->nv, o->nsv,
                       a ? (int)a->nsv : -1, o->topo, o->law, o->xc, o->wlc, o->fxk, o->has_tex, o->vt1, pa, nrev, nbeh, vbest, zbest,
                       cb[0], cb[1], cb[2], cb[3], zr[0], zr[1], zr[2], zr[3]);
            }
        }
    }
    if (++s_ef_pairs % 600 == 0) {
        HLOG_I("INTERP auge_voll: paare=600 draws=%ld voll=%ld regel=%ld (davon voll 0: %ld) luecke=%ld (r2 %ld, r1 %ld, n<=64 %ld)",
               (long)s_ef_draws, (long)s_ef_full, (long)s_ef_rule, (long)s_ef_rulenofull, (long)s_ef_gap, (long)s_ef_gaph,
               (long)(s_ef_gap - s_ef_gaph), (long)s_ef_gaps);
        s_ef_draws = s_ef_full = s_ef_rule = s_ef_rulenofull = s_ef_gap = s_ef_gaph = s_ef_ln = s_ef_lnr = s_ef_lns = s_ef_gaps = 0;
    }
}

int ip_match(ip_list_t *A, ip_list_t *B, int log)
{
    unsigned i, jp = 0, ndraw = 0, nclr = 0, nworld = 0, nmatch = 0, nlerp = 0,
             nstatic = 0, nnomatch = 0, nrawchg = 0, nreject = 0, n2d = 0, inorder = 0,
             nrawlerp = 0, nrt2d = 0, ngeo = 0;
    unsigned bbdraws = 0;
    icm_cut_t cut = { 0u, 0u, 0u, 0u }; /* W718 */
    ic_pair_cam_t pcam;
    for (i = 0; i < A->nops; i++) { A->ops[i].taken = 0; }
    if (!ip_hash_build(A)) { return 0; }
    if (g_cfg.interp_inst) { /* POPIN (W91): ip_inst_closer prueft noch offene Draws von B */
        for (i = 0; i < B->nops; i++) { B->ops[i].match = -1; B->ops[i].why = IP_W_NONE; }
        if (!ip_bhash_build(B)) { return 0; }
    }
    ip_proj_reserve(A, B); /* W762 (#241): Geschoss-Draws ueber die Geschossliste des Spiels, vor der Bild-Zuordnung */
    for (i = 0; i < B->nops; i++) {
        ip_op_t *o = &B->ops[i];
        int found = -1, sigonly = -1, iwbest = -1;
        o->match = -1;
        o->flag = 0;
        o->why = IP_W_NONE;
        o->kfix = 0;
        o->rej = 0;
        if (o->kind != IP_DRAW) { nclr++; continue; }
        ndraw++;
        if (o->rtv == g_rtv) { bbdraws++; }
        if (o->nolerp) { n2d++; o->why = IP_W_RT2DEX; continue; } /* MONITOR-FX (W105): Korn/Stoerung wechselt im Spieltakt, exakt aus Tick N */
        if (!o->cls && o->rtv == g_rtv) { n2d++; o->why = IP_W_BB2D; continue; } /* HUD/2D im BB: immer exakt */
        if (!o->cls) {
            /* 2D/RHW-Draw in ein RT (vom Spiel vorprojizierte Welt- oder
             * Monitor-Inhalte): nur Vertex-Zuordnung mit strenger Grenze;
             * unveraendert -> exakt. */
            int s2;
            n2d++;
            o->why = IP_W_RT2DEX;
            s2 = ip_pick(A, o, jp, 1);
            if (s2 < 0) { s2 = ip_pick(A, o, jp, -1); }
            if (s2 >= 0) {
                ip_op_t *a = &A->ops[s2];
                a->taken = 1;
                jp = (unsigned)s2 + 1u;
                o->match = s2;
                if (!(a->outhash == o->outhash && memcmp(a->mvp, o->mvp, sizeof o->mvp) == 0) &&
                    ip_plausible(a, o, g_cfg.interp_maxjump * 0.3f)) {
                    o->flag = 1;
                    o->why = IP_W_RT2DLERP;
                    nrt2d++;
                }
            }
            continue;
        }
        nworld++;
        if (o->pjm >= 0) { /* W762 (#241): Partner ueber das Geschoss des Spiels (ip_proj_reserve) - der Weg ist die Bewegung des Geschosses */
            const ip_op_t *a = &A->ops[o->pjm];
            o->match = o->pjm;
            jp = (unsigned)o->pjm + 1u;
            o->flag = 1;
            nmatch++;
            nlerp++;
            if (a->rawhash == o->rawhash) { o->why = IP_W_LERP; }
            else { o->why = IP_W_RAWLERP; nrawlerp++; }
            continue;
        }
        if (g_cfg.interp_inst) {
            int amb = 0;
            found = ip_pick_inst(A, B, i, &amb);
            if (amb) { /* mehrere gleichwertige Instanzen, keine eindeutig -> exakt */
                st_iamb++;
                nnomatch++;
                o->why = IP_W_NOMATCH;
                continue;
            }
        } else {
            found = ip_pick(A, o, jp, 1);
            if (found >= 0 && g_cfg.interp_diag >= 1) { /* DIAG(POPIN,W91): Reihenfolge-Wahl vs. naechste Instanz */
                int n, second, best;
                float c1, c2, cf = ip_cost(&A->ops[found], o);
                best = ip_inst_best(A, o, &n, &c1, &c2, &second);
                if (n > 1) { st_imulti++; }
                if (best >= 0 && best != found && cf > 2.0f * c1 + 0.02f) { st_iwrong++; iwbest = best; }
            }
        }
        if (found < 0) { sigonly = ip_pick(A, o, jp, 0); }
        if (found < 0 && sigonly >= 0) {
            /* Gleiche Signatur, neue Eingangs-Positionen (z. B. kamera-relativ
             * neu gebackenes Gelaende, CPU-animiert): Vertex i <-> Vertex i,
             * nur bei kleinem Sprung aller 4 Bezugs-Vertices (strenger als
             * bei Matrix-Draws, schuetzt vor vertauschten Partikeln). */
            ip_op_t *a = &A->ops[sigonly];
            const int fx = o->fxk && g_cfg.fx_interp; /* W133: Partikel i bleibt Partikel i */
            int pl = ip_plausible(a, o, g_cfg.interp_maxjump * (fx ? 1.0f : 0.3f));
            icm_rest_t rs; /* W623/W628: Weltpunkt-Pruefung mit der Kamera dieses Draws (Welt oder Ziel, ic_op_step) */
            if (pl && !fx && ip_rest(A, B, a, o, &rs) && !icm_rest_same_points(&rs)) { pl = 0; InterlockedIncrement(&ic_st_rawhold); }
            else if (pl && !fx && o->nsv > 4u && !ip_raw_same(A, B, a, o)) { pl = 0; } /* W744: dieselbe Regel fuer alle Vertices */
            if (pl && w448_eye_blind(a, o)) { pl = 0; st_w448_eye++; } /* W722: Stichprobe hinter dem Auge in beiden Ticks -> exakt (render_interp_eye.h) */
            if (pl) {
                a->taken = 1;
                jp = (unsigned)sigonly + 1u;
                o->match = sigonly;
                o->flag = 1;
                o->why = IP_W_RAWLERP;
                nmatch++;
                nlerp++;
                nrawlerp++;
                continue;
            }
        }
        if (found < 0) {
            int g = ip_pick_geo(A, o, jp);
            if (g >= 0 && ip_plausible(&A->ops[g], o, g_cfg.interp_maxjump * ((o->fxk && g_cfg.fx_interp) ? 1.0f : 0.3f))) { /* W133 fx_interp */
                A->ops[g].taken = 1;
                o->match = g;
                nmatch++;
                if (memcmp(A->ops[g].mvp, o->mvp, sizeof o->mvp) == 0) {
                    nstatic++;
                    o->why = IP_W_STATIC;
                } else {
                    o->flag = 1;
                    o->why = IP_W_LERP;
                    nlerp++;
                    ngeo++;
                }
                continue;
            }
            if (sigonly >= 0) { nrawchg++; o->why = IP_W_RAWCHG; o->match = sigonly; }
            else { nnomatch++; o->why = IP_W_NOMATCH; }
            continue;
        }
        {
            ip_op_t *a = &A->ops[found];
            if ((unsigned)found == jp) { inorder++; }
            a->taken = 1;
            jp = (unsigned)found + 1u;
            o->match = found;
            nmatch++;
            if (a->outhash == o->outhash && memcmp(a->mvp, o->mvp, sizeof o->mvp) == 0) {
                nstatic++;
                o->why = IP_W_STATIC;
                continue;
            }
            if (ip_still(a, o)) { nstatic++; o->why = IP_W_STATIC; }
            else if (w448_eye_blind(a, o)) { /* FIX(W448): exakt - ausser das Paar ruht in Welt oder Kamera (W653, R1) */
                if (ip_pair_rest(A, B, a, o)) { o->flag = 1; nlerp++; o->why = IP_W_LERP; }
                else { nnomatch++; o->why = IP_W_NOMATCH; st_w448_eye++; }
            }
            else if (ip_plausible(a, o, g_cfg.interp_maxjump)) { o->flag = 1; nlerp++; o->why = IP_W_LERP; }
            else if (g_cfg.interp_p2hom && !g_sba_loc && !g_cfg.vr_enable && ip_rej_relax(A, B, a, o, g_cfg.interp_maxjump)) {
                /* FIX(W429): reject-Zaehler bleibt (Schnitt-Erkennung "viele unplausible Spruenge" unveraendert) */
                nreject++; o->flag = 1; o->why = IP_W_LERP; st_p2hom[ip_mvp_affine(o->mvp) ? 1 : 0]++; o->rej = 1;
            }
            else if (ip_pair_rest(A, B, a, o)) { /* W653: Bildweg verworfen, ruhender Bezugsraum passt -> R1 (reject-Zaehler bleibt) */
                nreject++; o->flag = 1; o->why = IP_W_LERP; o->rej = 1;
            }
            else {
                nreject++; o->why = IP_W_REJECT; o->rej = 1;
                if (g_sba_loc && g_cfg.interp_diag >= 1) { li_rej_note(a, o); }
            }
            if (iwbest >= 0 && o->why == IP_W_LERP) { ip_iwrong_log(A, B, i, found, iwbest); } /* DIAG(POPIN,W91) */
        }
    }
    if (g_cfg.interp_p2hom && !g_sba_loc && !g_cfg.vr_enable) { ip_p2hom_cam(A, B); } /* FIX(W429) vor der Mehrpass-Konsistenz */
    {
        /* POPIN (W91): Mehrpass-Konsistenz. Durchgaenge derselben Instanz (gleiches Ziel, Geometrie, Vertexzahl, Matrix) werden
         * gleich behandelt: ist einer ohne verlaesslichen Partner (nomatch/rawchg/reject), werden alle gehalten (W618 R2: im
         * Weltraum, mit der angezeigten Kamera) - sonst laege ein gelerpter Durchgang bei bewegten Objekten gegen den
         * gehaltenen verschoben (Z-Fighting). Eimer per Schluessel, Mitglied nur bei voller Gleichheit (W273: zeigerunabhaengig). */
        static int ph[1u << 16];
        static int *pn;
        static unsigned pcap;
        unsigned npass = 0;
        if (pcap < B->nops) {
            int *nn = (int *)realloc(pn, B->nops * sizeof *nn);
            if (nn) { pn = nn; pcap = B->nops; }
        }
        if (pcap >= B->nops) {
            memset(ph, 0xFF, sizeof ph);
            for (i = 0; i < B->nops; i++) {
                const ip_op_t *o = &B->ops[i];
                unsigned k;
                if (o->kind != IP_DRAW || !o->cls) { continue; }
                if (o->why != IP_W_NOMATCH && o->why != IP_W_RAWCHG && o->why != IP_W_REJECT) { continue; }
                k = ip_mvpkey(o);
                pn[i] = ph[k]; ph[k] = (int)i;
            }
            for (i = 0; i < B->nops; i++) {
                ip_op_t *o = &B->ops[i];
                int j;
                if (o->kind != IP_DRAW || !o->cls || !o->flag) { continue; }
                for (j = ph[ip_mvpkey(o)]; j >= 0; j = pn[j]) {
                    const ip_op_t *e = &B->ops[j];
                    if (e->gkey == o->gkey && e->rtv == o->rtv && e->rawhash == o->rawhash && e->nv == o->nv &&
                        memcmp(e->mvp, o->mvp, sizeof o->mvp) == 0 &&
                        /* FIX(W429): P2 (vorab transformiert) traegt nur die Bildraum-Matrix - gleiche Matrix heisst dort
                         * NICHT gleiche Instanz (dasselbe Gelaende-Netz an anderer Stelle). Instanz = gleiche Bildlage.
                         * W722 (#212): gilt fuer jeden Draw - auch das LoC-Cockpit rechnet gleiche Netze an verschiedene
                         * Plaetze und zeichnet sie mit derselben Matrix (Waffenwahl-Module); ein Modul ohne Partner hielt
                         * sonst alle anderen mit auf Tick N. Durchgaenge derselben Instanz haben bitgleiche Bezugs-Vertices. */
                        memcmp(e->pref, o->pref, sizeof o->pref) == 0) {
                        o->exj = j; o->flag = 0; o->exr = 1; npass++;
                        break;
                    }
                }
            }
        }
        st_ipass += npass;
        if (npass <= nlerp) { nlerp -= npass; }
    }
    if (g_sba_loc && g_cfg.loc_tree_fix && !g_cfg.vr_enable) { w506_tree_fix(A, B, &nlerp); } /* FIX(W506 ISSUE-105): vor W264 */
    if (g_sba_loc && !g_cfg.vr_enable && (g_cfg.loc_tree_fix || (g_cfg.loc_trs_diag & 4))) { w561_tree_note(A, B); } /* W561: Zaehler LOCINTERP baum561, DIAG Bit 4 */
    for (i = 0; i < B->nops; i++) { /* W264 DRAW-OPT2: Lerp nur zwischen gleich abgelegten Draws (beide Liste oder beide indiziert) */
        ip_op_t *o = &B->ops[i];
        if (o->kind == IP_DRAW && o->flag && o->match >= 0 && (unsigned)o->match < A->nops &&
            A->ops[o->match].ib1 != o->ib1) { o->flag = 0; o->exr = 2; if (nlerp) { nlerp--; } }
    }
    for (i = 0; i < B->nops; i++) { /* W654 R5: Werfer eines Schattenziels mit neuen Vertexdaten (Lichtkamera in den Daten) -> Tick N */
        ip_op_t *o = &B->ops[i];
        if (o->kind == IP_DRAW && o->flag && o->match >= 0 && (unsigned)o->match < A->nops &&
            !icm_caster_lerp(A->ops[o->match].outhash, o->outhash) && ic_shadow_hold(B, o)) { o->flag = 0; o->exr = 3; if (nlerp) { nlerp--; } }
    }
    ic_pair_cam(A, B, &pcam); /* Kameras und Schritte einmal je Paar (ic_op_step-Bedingungen), je Draw nur Abfrage (W718/W721) */
    for (i = 0; i < B->nops; i++) { /* R2 im Kameraraum (ic_mats): W628 (#172) am Auge fest (kfix 1); W675 (#180) die Weltlage
                                     * deckte Inhalt hinter dem Auge auf (kfix 2); W721 dasselbe fuer die R1-Bahn gelerpter Draws */
        ip_op_t *o = &B->ops[i];
        icm_rest_t rs;
        if (o->kind != IP_DRAW || !o->cls || o->why == IP_W_STATIC) { continue; }
        if (o->flag) {
            if (o->match >= 0 && (unsigned)o->match < A->nops && ip_eye_lerp(&pcam, B, &A->ops[o->match], o)) {
                o->kfix = 2; InterlockedIncrement(&ic_st_eyel);
            }
            continue;
        }
        if (o->match >= 0 && (unsigned)o->match < A->nops && ip_rest(A, B, &A->ops[o->match], o, &rs)) {
            o->kfix = (unsigned char)icm_rest_kfix(&rs);
            if (o->p2mv == 2u && (rs.ec >= 4.0 * rs.ew || rs.ew >= 4.0 * rs.ec) && rs.ec + rs.ew > 0.0) { /* W764: deutlich ruhiger */
                InterlockedIncrement(&ic_st_p2rest[rs.ec < rs.ew ? 1 : 0]);
            }
        }
        if (!o->kfix && ip_eye_hold(A, B, o)) { o->kfix = 2; }
        if (o->p2mv == 2u && o->kfix) { InterlockedIncrement(&ic_st_p2rest[o->kfix == 1u ? 2 : 3]); } /* W764 */
    }
    for (i = 0; i < B->nops; i++) { /* W674 Glitch-Radar: gehaltener Draw mit Partner, der sich in der Welt bewegt -> Sprung am Tickwechsel */
        ip_op_t *o = &B->ops[i];
        icm_rest_t rs;
        o->jmp = 0;
        if (o->kind == IP_DRAW && o->cls && !o->flag && !o->kfix && o->why != IP_W_STATIC && (o->law == 1u || o->xc) &&
            o->match >= 0 && (unsigned)o->match < A->nops && ip_rest(A, B, &A->ops[o->match], o, &rs)) {
            o->jmp = (unsigned char)(rs.w_ok && rs.ndc_wv > ICM_JUMP_NDC); /* nur im Bild sichtbare Bezugspunkte */
        }
    }
    ip_proj_note(A, B); /* DIAG(W762) loc_proj_diag */
    if (g_cfg.interp_eyediag > 0) { /* DIAG(W237): Zuordnungs-Ergebnis der Welt-Draws (cls=1) */
        for (i = 0; i < B->nops; i++) {
            const ip_op_t *o = &B->ops[i];
            if (o->kind == IP_DRAW && o->cls) { st_wwhy[o->why < IP_W_N ? o->why : 0]++; }
        }
    }
    if (g_cfg.interp_eyediag > 0) {
        /* DIAG(W224 LINE-FLICKER): zwischengerechnete Draws, in denen einzelne
         * Vertices zwischen Tick N-1 und N die Augenebene kreuzen (w-Wechsel).
         * Clip-Lerp laeuft dort durch w=0 -> Projektion ins Unendliche. */
        const float *WA = ip_cw[(int)(A - g_ipl)], *WB = ip_cw[(int)(B - g_ipl)];
        for (i = 0; WA && WB && i < B->nops; i++) {
            const ip_op_t *o = &B->ops[i];
            const ip_op_t *a;
            unsigned k, nx = 0, ref = 0;
            float wn = 0.0f, wa = 0.0f;
            if (o->kind != IP_DRAW || !o->flag || o->match < 0) { continue; }
            a = &A->ops[o->match];
            if (a->nv != o->nv) { continue; }
            if (a->vstart + a->nv > ip_cwcap[(int)(A - g_ipl)] ||
                o->vstart + o->nv > ip_cwcap[(int)(B - g_ipl)]) { continue; }
            {   /* W237: P2-Vertices mit echtem w-Wechsel (Strom w = 1) und Sprung-Kriterium je Vertex */
                const float (*JA)[2] = ip_cj[(int)(A - g_ipl)], (*JB)[2] = ip_cj[(int)(B - g_ipl)];
                const unsigned char *PB2 = ip_cp2[(int)(B - g_ipl)];
                unsigned np2 = 0, nhit = 0, njmp = 0, kref = 0, nfront = 0;
                float jw0 = 0, jw1 = 0, jx0 = 0, jx1 = 0;
                for (k = 0; k < o->nv; k++) {
                    float w0 = WA[a->vstart + k], w1 = WB[o->vstart + k];
                    const float *n0 = JA[a->vstart + k], *n1 = JB[o->vstart + k];
                    float dx = fabsf(n1[0] - n0[0]), dy = fabsf(n1[1] - n0[1]);
                    float mx = 1.0f + fmaxf(fabsf(n0[0]), fabsf(n1[0])), my = 1.0f + fmaxf(fabsf(n0[1]), fabsf(n1[1]));
                    int jmp = (dx > 0.5f * mx || dy > 0.5f * my);
                    int p2 = PB2[o->vstart + k] && w0 * w1 <= 0.0f;
                    if (jmp) {
                        njmp++;
                        if (w0 > 0.0f && w1 > 0.0f) { st_jf[o->why < IP_W_N ? o->why : 0]++; nfront++; }
                        else if (w0 < 0.0f && w1 < 0.0f) { st_jb[o->why < IP_W_N ? o->why : 0]++; }
                    }
                    if (p2) {
                        if (!np2) { kref = k; jw0 = w0; jw1 = w1; jx0 = n0[0]; jx1 = n1[0]; }
                        np2++;
                        if (jmp) { nhit++; }
                    }
                }
                st_jmp_verts += njmp;
                if (nfront) { st_jfd[o->why < IP_W_N ? o->why : 0]++; }
                st_jmp_fp += njmp - nhit;
                if (np2) {
                    st_p2x_draws++;
                    st_p2x_verts += np2;
                    st_p2x_hit += nhit;
                    if (st_p2x_ln < (unsigned)g_cfg.interp_eyediag && (g_cfg.pf_ring <= 0 || sb_pf_active())) { /* mit pf_ring nur in den Bildfolgen */
                        st_p2x_ln++;
                        HLOG_I("INTERP p2x f=%u i=%u why=%u n=%u nx=%u hit=%u jmp=%u k=%u w=%.3f->%.3f x=%.2f->%.2f vs=%X",
                               B->frame, i, o->why, o->nv, np2, nhit, njmp, kref, jw0, jw1, jx0, jx1, o->pvs);
                    }
                }
            }
            for (k = 0; k < o->nv; k++) {
                float w0 = WA[a->vstart + k], w1 = WB[o->vstart + k];
                if (w0 * w1 <= 0.0f) {
                    if (!nx) { wa = w0; wn = w1; ref = k; }
                    nx++;
                }
            }
            if (!nx) { continue; }
            st_eyex_draws++;
            st_eyex_verts += nx;
            if (st_eyex_ln < (unsigned)g_cfg.interp_eyediag) {
                st_eyex_ln++;
                HLOG_I("INTERP eyex f=%u i=%u why=%s cls=%u rt=%d n=%u nx=%u k=%u w=%.3f->%.3f topo=%u vs=%X",
                       B->frame, i, o->why == IP_W_LERP ? "lerp" : o->why == IP_W_RAWLERP ? "rawlerp" :
                       o->why == IP_W_RT2DLERP ? "rt2dlerp" : "?", o->cls, o->rtv != g_rtv, o->nv, nx,
                       ref, wa, wn, o->topo, o->pvs);
            }
        }
    }
    if ((g_cfg.loc_interp_dbg & 18) && g_sba_loc && (g_cfg.pf_ring <= 0 || sb_pf_active())) { /* DIAG(W349): exakte Welt-Draws */
        static unsigned nln;
        for (i = 0; i < B->nops && nln < 1500u; i++) {
            const ip_op_t *o = &B->ops[i];
            const ip_op_t *a = (o->match >= 0 && (unsigned)o->match < A->nops) ? &A->ops[o->match] : NULL;
            if (o->kind != IP_DRAW || !o->cls || o->flag || o->why == IP_W_STATIC) { continue; }
            if (!(g_cfg.loc_interp_dbg & 2) && o->rtv != g_rtv) { continue; } /* DIAG(W722) Bit 16: nur Cockpit (3D im Backbuffer) */
            nln++;
            HLOG_I("LOCINTERP ex f=%u i=%u why=%s exr=%u exj=%d bb=%d n=%u/%d topo=%u vs=%X xp=%X ps=%X raw=%08X m=%d "
                   "ndc=%.2f,%.2f w=%.1f / %.2f,%.2f w=%.1f a=%.2f,%.2f w=%.1f / %.2f,%.2f w=%.1f",
                   B->frame, i, pr_why(o->why), (unsigned)o->exr, (int)o->exj, o->rtv == g_rtv, o->nv, a ? (int)a->nv : -1, o->topo, o->pvs, o->pxp,
                   o->pps, o->rawhash, o->match, o->rn[0][0], o->rn[0][1], o->rn[0][2], o->rn[3][0], o->rn[3][1], o->rn[3][2],
                   a ? a->rn[0][0] : 0.f, a ? a->rn[0][1] : 0.f, a ? a->rn[0][2] : 0.f, a ? a->rn[3][0] : 0.f,
                   a ? a->rn[3][1] : 0.f, a ? a->rn[3][2] : 0.f);
        }
    }
    st_lerp += nlerp; st_static += nstatic; st_nomatch += nnomatch;
    st_rawchg += nrawchg; st_reject += nreject; st_2d += n2d; st_rawlerp += nrawlerp;
    st_rt2d += nrt2d;
    st_geo += ngeo;
    if (log) {
        HLOG_I("INTERP pair f=%u ops=%u draws=%u clears=%u bb=%u 2d=%u world=%u matched=%u inorder=%u lerp=%u (rawlerp=%u rt2d=%u) static=%u nomatch=%u rawchg=%u reject=%u verts=%u/%u",
               B->frame, B->nops, ndraw, nclr, bbdraws, n2d, nworld, nmatch, inorder,
               nlerp, nrawlerp, nrt2d, nstatic, nnomatch, nrawchg, nreject, A->nverts, B->nverts);
    }
    /* Schnitt (Kamerasprung): viele unplausible Spruenge der Draws ohne Kamera -> Paar exakt (W718: Draws mit Kamera beurteilt
     * die Kamera, ic_prep). Gezaehlt nach allen Entscheidungen: verworfen (rej, auch gerettet) bzw. am Ende gelerpt (wie bis W718
     * nreject/nlerp nach Mehrpass, Baeumen, Ablage, Werfern). st_cut_cam: Paare, die bis W718 als Schnitt galten (alle Draws
     * gezaehlt), die Kamera aber nicht. */
    for (i = 0; i < B->nops; i++) {
        const ip_op_t *o = &B->ops[i];
        if (o->kind != IP_DRAW || !o->cls || !(o->rej || o->flag)) { continue; }
        icm_cut_note(&cut, ic_op_cam(&pcam, B, o), o->rej);
    }
    if (icm_cut_list(&cut)) {
        st_cut++;
        for (i = 0; i < B->nops; i++) { B->ops[i].flag = 0; }
        if (log || st_cut <= 8u) {
            HLOG_I("INTERP cut f=%u reject=%u lerp=%u (Paar exakt) | mit Kamera reject=%u lerp=%u", B->frame, cut.rej, cut.lerp,
                   cut.crej, cut.clerp);
        }
        return 0;
    }
    if ((g_cfg.loc_interp_dbg & 32) && !g_cfg.vr_enable) { ip_eye_full_diag(A, B, &pcam); } /* DIAG(W742) */
    if (icm_cut(cut.rej + cut.crej, cut.lerp + cut.clerp)) {
        st_cut_cam++;
        if (log || st_cut_cam <= 4u) {
            HLOG_I("INTERP cut_kamera f=%u kein Schnitt: ohne Kamera reject=%u lerp=%u, mit Kamera reject=%u lerp=%u (R2)", B->frame,
                   cut.rej, cut.lerp, cut.crej, cut.clerp);
        }
    }
    return 1;
}

/* Diagnose: Draw-Liste eines Ticks (interp_diag=2, erste volle Ticks). */
void ip_dump(ip_list_t *B)
{
    unsigned i;
    for (i = 0; i < B->nops; i++) {
        const ip_op_t *o = &B->ops[i];
        if (o->kind != IP_DRAW) {
            HLOG_I("INTERP op f=%u i=%u %s rtv=%p dsv=%p", B->frame, i,
                   o->kind == IP_CLR_RTV ? "clr-rt" : o->kind == IP_COPY ? "copy" : "clr-ds", (void *)o->rtv, (void *)o->dsv);
            continue;
        }
        HLOG_I("INTERP op f=%u i=%u draw rtv=%p%s cls=%u n=%u topo=%u tex=%u sig=%08X raw=%08X out=%08X m=%d fl=%u mvp0=%.4f,%.4f,%.4f,%.4f",
               B->frame, i, (void *)o->rtv, o->rtv == g_rtv ? "(BB)" : "", o->cls, o->nv, o->topo,
               o->has_tex, o->sig, o->rawhash, o->outhash, o->match, o->flag,
               o->mvp[0], o->mvp[5], o->mvp[12], o->mvp[13]);
    }
}

/* ---------- Schatten-Ziele + Sicherung je Liste ---------- */

long long isw_cp_q, isw_un_q, isw_gr_q; unsigned isw_cp_n, isw_gr_n; /* DIAG(LOC-IM-LOCK): CopyResource / unref / ip_sh_ref je Swap */
volatile LONG st_sh_stale, st_sh_stale_tot; /* W361: Wiedergaben mit ersetztem Eintrag (je Fenster / gesamt) */
