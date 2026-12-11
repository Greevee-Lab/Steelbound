/* render_interp_loc.c - FPS-INTERP LoC: lokale Zielvorhersage, Weltverzug-Glaettung, HUD-/Fadenkreuz-Marken (W376..W448).
 * W463 RCORE: aus render_interp.c ausgegliedert (reines Verschieben); gemeinsamer Zustand in
 * render_interp_int.h, Modulkarte docs/RENDER_ARCH.md. */
#include "render_interp_int.h"
#include "render_interp_cam.h" /* W674: gemeinsame Schwellen des Kamera-Modells */

/* Swap N (sb_render_present, vor dem Present). 1 = Present uebernommen. */

/* ---------- DIAG(W376 LOC-LOCAL-AIM) loc_aim_diag ----------
 * Bit 2: je aufgezeichnetem Tick-Bild die Kamera-Matrix der Welt im Backbuffer (haeufigste mvp der Draws vor der
 * ersten BB-Kopie) nach locaim_cam.bin. Bit 8: Draw-Zensus (jedes 200. Bild, hoechstens 8) nach locaim_census.txt
 * mit M = mvp * Kamera^-1 (affin = Welt-Objekt; Verschiebung relativ zum Auge). Nur Spielbild, keine Eingaben. */
/* Weltziel der Liste (Messlaeufe W376_A1/A4): vor dem Absetzen zeichnet LoC die Aussenwelt in den Backbuffer, danach in
 * ein eigenes Render-Ziel (Hauptsicht), das das Cockpit im Backbuffer als Fenster-Textur zeigt; der Lock-On-Monitor
 * folgt als weiteres Ziel. Je Ziel folgt auf die Welt eine Kopie dieses Ziels (W340 IP_COPY: Glow-Kette), danach
 * HUD/2D. Weltziel = erstes Ziel (Reihenfolge der Ops) mit >= 32 3D-Draws vor seiner ersten Kopie; split = diese Kopie.
 * Kein solches Ziel: NULL (keine Welt, keine Korrektur). */
ID3D11RenderTargetView *la_world_rtv(const ip_list_t *L, unsigned *split)
{
    enum { NT = 8 };
    ID3D11RenderTargetView *tg[NT];
    unsigned cnt[NT], nt = 0, i, k;
    for (i = 0; i < L->nops; i++) {
        const ip_op_t *o = &L->ops[i];
        if (o->kind == IP_DRAW && o->cls && o->nv >= 3u && o->rtv) {
            for (k = 0; k < nt && tg[k] != o->rtv; k++) {}
            if (k == nt) { if (nt == NT) { continue; } tg[nt] = o->rtv; cnt[nt] = 0; nt++; }
            cnt[k]++;
        } else if (o->kind == IP_COPY && o->cps) {
            for (k = 0; k < nt && tg[k] != o->cps; k++) {}
            if (k < nt && cnt[k] >= 32u) { *split = i; return tg[k]; }
            if (k < nt) { cnt[k] = 0; } /* kleine Gruppe (z. B. Kartenfenster): weiter suchen */
        }
    }
    *split = 0;
    return NULL;
}
/* Weltkamera der Liste: haeufigste mvp der 3D-Draws im Weltziel vor dessen Kopie (W693: dieselbe Zaehlung wie das
 * Kamera-Modell, ic_major_of, ohne Tabellengrenze). */
static int la_cam_of(const ip_list_t *L, float cam[16], unsigned *cnt, unsigned *split)
{
    unsigned sp = L->nops;
    ID3D11RenderTargetView *wt = la_world_rtv(L, &sp);
    if (!wt || !ic_major_of(L, (const void *)wt, sp, cam, cnt)) { return 0; }
    *split = sp;
    return 1;
}

void li_aim_diag(const ip_list_t *L)
{
    static FILE *fc, *fz;
    static unsigned nl, ncz;
    float cam[16], ci[16], M[16];
    unsigned cnt = 0, sp = 0, i;
    nl++;
    if (!la_cam_of(L, cam, &cnt, &sp)) {
        static unsigned nfail;
        nfail++;
        if ((g_cfg.loc_aim_diag & 8) && (nfail == 1u || nfail == 100u || nfail == 1000u || nfail == 3000u)) { /* Zensus ohne Kamera */
            if (!fz) { fz = (FILE *)loc_aim_diag_file("locaim_census.txt"); }
            if (fz) {
                fprintf(fz, "NOCAM frame=%u serial=%u nops=%u g_rtv=%p\n", L->frame, L->serial, L->nops, (void *)g_rtv);
                for (i = 0; i < L->nops; i++) {
                    const ip_op_t *o = &L->ops[i];
                    fprintf(fz, "%u k=%u rtv=%p cps=%p cls=%u nv=%u\n", i, o->kind, (void *)o->rtv, (void *)o->cps, o->cls, o->nv);
                }
                fflush(fz);
            }
        }
        return;
    }
    if (g_cfg.loc_aim_diag & 2) {
        unsigned hdr[12];
        float pv[4];
        loc_aim_pub_t pb;
        if (!fc) { fc = (FILE *)loc_aim_diag_file("locaim_cam.bin"); }
        if (fc) {
            loc_aim_peek(&pb);
            hdr[0] = 0x3241434Cu; hdr[1] = L->frame; hdr[2] = L->serial; hdr[3] = (unsigned)L->tswap;
            hdr[4] = cnt; hdr[5] = L->nops; hdr[6] = sp; hdr[7] = (unsigned)(L->tswap >> 32);
            hdr[8] = pb.seq; hdr[9] = pb.gframe; hdr[10] = hooks_frame_count(); hdr[11] = (unsigned)pb.n;
            pv[0] = pb.ys; pv[1] = pb.ps; pv[2] = pb.ax; pv[3] = pb.ay;
            fwrite(hdr, sizeof hdr, 1, fc);
            fwrite(cam, 64, 1, fc);
            fwrite(pv, sizeof pv, 1, fc);
            fflush(fc);
        }
    }
    if ((g_cfg.loc_aim_diag & 8) && ip_m4inv(ci, cam) &&
        (g_cfg.loc_aim_diag_n > 0 ? (L->serial >= (unsigned)g_cfg.loc_aim_diag_from &&
                                     L->serial < (unsigned)(g_cfg.loc_aim_diag_from + g_cfg.loc_aim_diag_n) && (L->serial & 3u) == 0u)
                                  : ((nl % 200u) == 0u && ncz < 8u))) { /* Fenster (Serial, jede 4. Liste) bzw. jede 200. */
        if (!fz) { fz = (FILE *)loc_aim_diag_file("locaim_census.txt"); }
        if (!fz) { return; }
        ncz++;
        fprintf(fz, "LIST frame=%u serial=%u nops=%u split=%u camcnt=%u cam=", L->frame, L->serial, L->nops, sp, cnt);
        for (i = 0; i < 16; i++) { fprintf(fz, "%.6g%s", cam[i], i < 15 ? "," : "\n"); }
        for (i = 0; i < L->nops; i++) {
            const ip_op_t *o = &L->ops[i];
            float aff;
            if (o->kind != IP_DRAW) { fprintf(fz, "%u k=%u\n", i, o->kind); continue; }
            ip_m4mul(M, o->mvp, ci);
            aff = fabsf(M[3]) + fabsf(M[7]) + fabsf(M[11]) + fabsf(M[15] - 1.0f);
            fprintf(fz, "%u bb=%d rt=%p cls=%u why=%u fl=%u nv=%u tex=%u eq=%d aff=%.3g T=%.3f,%.3f,%.3f s=%.3f rn0=%.3f,%.3f,%.3f\n",
                    i, o->rtv == g_rtv, (void *)o->sh_rtv, o->cls, o->why, o->flag, o->nv, o->has_tex,
                    memcmp(o->mvp, cam, 64) == 0, aff, M[12], M[13], M[14],
                    sqrtf(M[0] * M[0] + M[1] * M[1] + M[2] * M[2]), o->rn[0][0], o->rn[0][1], o->rn[0][2]);
        }
        fflush(fz);
    }
}

/* W394 LOC-HUD-VIEW: je anderem VT simulierte Bildlage a = proj_VP(p) und angezeigte Lage c = [q, 1] * VP mit
 * q = K * X_j * p (W387-Versatz X_j, W390-Kamera K; jeweils nur wenn aktiv). VP = simulierte Kamera der Liste. */
static void li_hud_data(ip_list_t *L, const double VP[16], const loc_smooth_pub_t *pb, const double *K, double X[][16],
                        unsigned objon)
{
    int j, k;
    L->hm_ok = 0;
    L->hm_gok = pb->own >= 0 && pb->own < LS_MAXV && pb->v[pb->own].ok;
    L->hm_gier = L->hm_gok ? pb->v[pb->own].yaw : 0.0f;
    L->hm_dyaw = (K && L->hm_gok && pb->v[pb->own].on) ? pb->v[pb->own].off[3] : 0.0f;
    for (j = 0; j < LS_MAXV; j++) {
        double p[3], q[3], a[4];
        if (j == pb->own || !pb->v[j].ok) { L->hm_c[j][3] = 0.0; continue; }
        for (k = 0; k < 3; k++) { p[k] = pb->v[j].p[k]; }
        for (k = 0; k < 4; k++) { a[k] = p[0] * VP[k] + p[1] * VP[4 + k] + p[2] * VP[8 + k] + VP[12 + k]; }
        if (a[3] < 1e-3) { L->hm_c[j][3] = 0.0; continue; }
        L->hm_a[j][0] = (float)(a[0] / a[3]);
        L->hm_a[j][1] = (float)(a[1] / a[3]);
        memcpy(q, p, sizeof q);
        if (objon & (1u << j)) { ls_xform_pt(q, q, X[j]); }
        if (K) { ls_xform_pt(q, q, K); }
        for (k = 0; k < 4; k++) { L->hm_c[j][k] = q[0] * VP[k] + q[1] * VP[4 + k] + q[2] * VP[8 + k] + VP[12 + k]; }
        L->hm_ok = 1;
    }
}

/* W394: ohne Versatz (li_smooth_apply ohne Wirkung): Daten aus dem juengsten Stand, simulierte Kamera der Liste. */
void li_hud_plain(ip_list_t *L)
{
    loc_smooth_pub_t pb;
    float cam[16];
    double VP[16];
    unsigned cnt = 0, sp = 0, i;
    if (!loc_smooth_peek(&pb) || !la_cam_of(L, cam, &cnt, &sp) || cnt < 8u) { return; }
    for (i = 0; i < 16; i++) { VP[i] = cam[i]; }
    li_hud_data(L, VP, &pb, NULL, NULL, 0u);
}
static struct {
    unsigned ok[WL_RING], gt[WL_RING];
    double ysim[WL_RING], ydisp[WL_RING];
} wl_r;
static unsigned wl_lists, wl_cam, wl_turn, wl_agree, wl_oppo, wl_errn[WL_SH];
static double wl_lead_sum, wl_lead_abs, wl_rate_sum, wl_err[WL_SH], wl_lead_max;
static unsigned wl_cls_n[7], wl_cls_v[7], wl_cls_ex[7], wl_cls_exv[7]; /* Draws, Vertices, davon exakt */
static unsigned wl_cls_lists;
static unsigned wl_why[4][IP_W_N]; /* Welt mit K: Gruppe 0 Netz >= 1000 Vertices, 1 untexturiert <= 32 (Linien/Pfosten), 2 sonst, 3 Himmel (W435) */
static double wl_cls_lagdeg[7]; /* Summe Versatz der Klasse gegen die gezeigte Kamera (Grad) */
static LONGLONG wl_tlog;
static double wl_yaw_of(const double e[3], const double f[3])
{
    return atan2(f[0] - e[0], f[2] - e[2]);
}
static double wl_wrap(double a)
{
    while (a > 3.14159265358979) { a -= 6.28318530717959; }
    while (a < -3.14159265358979) { a += 6.28318530717959; }
    return a;
}
static double wl_last_lead; /* Gier gezeigt - simuliert der juengsten Liste (rad) */
static void wl_cam_note(const double VPi[16], const double *K, uint32_t gtick)
{
    double e[3], f[3], q4[4], e2[3], f2[3], Ki[16], ys, yd, rate = 0.0;
    unsigned k, s, slot;
    int have_prev;
    wl_lists++;
    if (!ls_eye_of(e, VPi)) { return; }
    for (k = 0; k < 4; k++) { q4[k] = 0.5 * VPi[8 + k] + VPi[12 + k]; }
    if (fabs(q4[3]) < 1e-12) { return; }
    for (k = 0; k < 3; k++) { f[k] = q4[k] / q4[3]; }
    ys = wl_yaw_of(e, f);
    yd = ys;
    if (K && la_m4inv_d(Ki, K)) { /* gezeigt: Weltpunkt q erscheint, wo die simulierte Kamera q * K sieht -> Auge e * K^-1 */
        ls_xform_pt(e2, e, Ki);
        ls_xform_pt(f2, f, Ki);
        yd = wl_yaw_of(e2, f2);
        wl_cam++;
    }
    wl_last_lead = wl_wrap(yd - ys);
    slot = gtick % WL_RING;
    have_prev = wl_r.ok[(gtick - 1u) % WL_RING] && wl_r.gt[(gtick - 1u) % WL_RING] == gtick - 1u;
    if (have_prev) { rate = wl_wrap(ys - wl_r.ysim[(gtick - 1u) % WL_RING]); }
    wl_r.ok[slot] = 1; wl_r.gt[slot] = gtick; wl_r.ysim[slot] = ys; wl_r.ydisp[slot] = yd;
    if (!have_prev || fabs(rate) < 0.1 * 3.14159265358979 / 180.0) { return; } /* nur gleichmaessiges Drehen (>= 0,1 Grad/Tick) */
    wl_turn++;
    wl_rate_sum += fabs(rate);
    wl_lead_sum += wl_last_lead * (rate > 0.0 ? 1.0 : -1.0); /* positiv = in Drehrichtung voraus */
    wl_lead_abs += fabs(wl_last_lead);
    if (fabs(wl_last_lead) > wl_lead_max) { wl_lead_max = fabs(wl_last_lead); }
    if (fabs(wl_last_lead) > 0.02 * 3.14159265358979 / 180.0) {
        if ((wl_last_lead > 0.0) == (rate > 0.0)) { wl_agree++; } else { wl_oppo++; }
    }
    for (s = 0; s < WL_SH; s++) { /* gezeigt bei Tick g gegen simuliert bei g + (s - 3) */
        int sh = (int)s - 3;
        uint32_t gd = sh >= 0 ? gtick - (uint32_t)sh : gtick, gs = sh >= 0 ? gtick : gtick + (uint32_t)(-sh);
        unsigned id = gd % WL_RING, is = gs % WL_RING;
        if (sh < 0) { /* simuliert spaeter als jetzt: gezeigt von frueher (g + sh) gegen simuliert jetzt */
            gd = gtick - (uint32_t)(-sh); gs = gtick; id = gd % WL_RING; is = gs % WL_RING;
            if (!(wl_r.ok[id] && wl_r.gt[id] == gd)) { continue; }
            wl_err[s] += fabs(wl_wrap(wl_r.ysim[id] - wl_r.ydisp[is])); /* simuliert frueher gegen gezeigt jetzt */
            wl_errn[s]++;
            continue;
        }
        if (!(wl_r.ok[id] && wl_r.gt[id] == gd && wl_r.ok[is] && wl_r.gt[is] == gs)) { continue; }
        wl_err[s] += fabs(wl_wrap(wl_r.ydisp[id] - wl_r.ysim[is]));
        wl_errn[s]++;
    }
}

/* Nach der Zuordnung: Klassen im Weltziel, gelerpt oder exakt (nur Listen mit Drehung bzw. Vorhersage) */
void li_wlag_after(const ip_list_t *L)
{
    unsigned i;
    int any = 0;
    LONGLONG now = ip_now();
    for (i = 0; i < L->nops; i++) {
        const ip_op_t *o = &L->ops[i];
        unsigned c = o->wlc;
        if (o->kind != IP_DRAW || !c || c > 6u) { continue; }
        any = 1;
        wl_cls_n[c]++;
        wl_cls_v[c] += o->nv;
        if (!o->flag) { wl_cls_ex[c]++; wl_cls_exv[c] += o->nv; }
        if (c == 2u || c == 3u || c == 5u) { wl_cls_lagdeg[c] += fabs(wl_last_lead) * 180.0 / 3.14159265358979; }
        if (c == 1u || c == 5u) {
            unsigned g = o->nv >= 1000u ? 0u : ((!o->has_tex && o->nv <= 32u) ? 1u : 2u);
            wl_why[g][o->why < IP_W_N ? o->why : 0]++;
        }
        if (c == 6u || o->lsk) { /* W435: Himmel (mit K oder nur erkannt) */
            wl_why[3][o->why < IP_W_N ? o->why : 0]++;
        }
    }
    if (any) { wl_cls_lists++; }
    if (!wl_tlog) { wl_tlog = now; }
    if (ip_ms(wl_tlog, now) >= 10000.0) {
        double dg = 180.0 / 3.14159265358979, tn = wl_turn ? (double)wl_turn : 1.0, cl = wl_cls_lists ? (double)wl_cls_lists : 1.0;
        unsigned s, best = 0;
        char eb[256];
        int n = 0;
        for (s = 0; s < WL_SH; s++) {
            double m = wl_errn[s] ? wl_err[s] / wl_errn[s] * dg : -1.0;
            n += _snprintf_s(eb + n, sizeof eb - (size_t)n, _TRUNCATE, "%s%+d:%.3f", s ? " " : "", (int)s - 3, m);
            if (wl_errn[s] && (!wl_errn[best] || wl_err[s] / wl_errn[s] < wl_err[best] / wl_errn[best])) { best = s; }
        }
        HLOG_I("LOCWLAG: %.1fs Listen=%u mit Kamera K=%u Drehung=%u (Rate %.3f Grad/Tick) | gezeigt-simuliert Mittel %+.3f "
               "(|.| %.3f, max %.3f) Grad, Richtung mit/gegen Drehung=%u/%u | Fehler gezeigt(g) gegen simuliert(g+s) Grad %s -> "
               "bester s=%+d",
               ip_ms(wl_tlog, now) / 1000.0, wl_lists, wl_cam, wl_turn, wl_rate_sum / tn * dg, wl_lead_sum / tn * dg,
               wl_lead_abs / tn * dg, wl_lead_max * dg, wl_agree, wl_oppo, eb, (int)best - 3);
        HLOG_I("LOCWLAG klassen: Listen=%u je Liste Draws/Vertices/exakt | WeltK %.1f/%.0f/%.1f | eigen %.1f/%.0f/%.1f "
               "(Versatz %.3f Grad) | nicht-affin %.1f/%.0f/%.1f (Versatz %.3f Grad) | VT %.1f/%.0f/%.1f | Welt-ohne-K %.1f/%.0f/%.1f "
               "| Himmel-mit-K %.1f/%.0f/%.1f",
               wl_cls_lists, wl_cls_n[1] / cl, wl_cls_v[1] / cl, wl_cls_ex[1] / cl, wl_cls_n[2] / cl,
               wl_cls_v[2] / cl, wl_cls_ex[2] / cl, wl_cls_n[2] ? wl_cls_lagdeg[2] / wl_cls_n[2] : 0.0,
               wl_cls_n[3] / cl, wl_cls_v[3] / cl, wl_cls_ex[3] / cl,
               wl_cls_n[3] ? wl_cls_lagdeg[3] / wl_cls_n[3] : 0.0, wl_cls_n[4] / cl, wl_cls_v[4] / cl, wl_cls_ex[4] / cl,
               wl_cls_n[5] / cl, wl_cls_v[5] / cl, wl_cls_ex[5] / cl,
               wl_cls_n[6] / cl, wl_cls_v[6] / cl, wl_cls_ex[6] / cl);
        for (s = 0; s < 4u; s++) {
            const unsigned *w = wl_why[s];
            HLOG_I("LOCWLAG why: Welt %s je Liste static=%.1f lerp=%.1f rawlerp=%.1f nomatch=%.1f rawchg=%.1f reject=%.1f",
                   s == 0u ? "Netz>=1000" : (s == 1u ? "Linien/Pfosten" : (s == 2u ? "Objekte" : "Himmel")), w[IP_W_STATIC] / cl, w[IP_W_LERP] / cl,
                   w[IP_W_RAWLERP] / cl, w[IP_W_NOMATCH] / cl, w[IP_W_RAWCHG] / cl,
                   w[IP_W_REJECT] / cl);
        }
        memset(wl_why, 0, sizeof wl_why);
        wl_lists = wl_cam = wl_turn = wl_agree = wl_oppo = 0;
        wl_lead_sum = wl_lead_abs = wl_rate_sum = wl_lead_max = 0.0;
        memset(wl_err, 0, sizeof wl_err); memset(wl_errn, 0, sizeof wl_errn);
        memset(wl_cls_n, 0, sizeof wl_cls_n); memset(wl_cls_v, 0, sizeof wl_cls_v); memset(wl_cls_ex, 0, sizeof wl_cls_ex);
        memset(wl_cls_exv, 0, sizeof wl_cls_exv); memset(wl_cls_lagdeg, 0, sizeof wl_cls_lagdeg);
        wl_cls_lists = 0;
        wl_tlog = now;
    }
}
/* W412 LOC-WORLD-LAG: Draw in Weltkoordinaten mit eigener Tiefe (Himmel): Spalten x, y, w der mvp gleich der Kamera VP,
 * nur die Tiefenspalte z weicht ab (Messlauf W412_P6: Himmels-Quad n=6, Tiefe auf die Ferne gelegt). mvp * VP^-1 ist
 * dann nicht affin, die Bildlage aber dieselbe wie bei einem Welt-Draw -> Kamera K davor (K * mvp) ist exakt. */
/* W645: ortsfeste Draws (ls_w_same) der zuletzt verschobenen Liste und Lage/Gier der VTs dazu (nur Render-Thread am Swap). */
#define LS_STN 4096u
typedef struct { unsigned sig, nv; int next, world; float w[12]; } ls_st_t; /* world: als ortsfest belegt */
static ls_st_t ls_st[2][LS_STN];
static int ls_st_head[2][256]; /* gueltig erst nach dem Fuellen (ls_st_cur) */
static unsigned ls_st_n[2];
static int ls_st_cur = -1;
static struct { int ok; float p[3], yaw; } ls_st_vt[2][LS_MAXV];
static unsigned ls_st_lists, ls_st_drop, ls_st_eye, ls_st_geo; /* Zeile LOCSMOOTH ortsfest */
static void ls_st_pack(float w[12], const double W[16])
{
    int r, c;
    for (r = 0; r < 3; r++) { for (c = 0; c < 3; c++) { w[r * 3 + c] = (float)W[r * 4 + c]; } }
    for (c = 0; c < 3; c++) { w[9 + c] = (float)W[12 + c]; }
}
/* 0 = in der Vorliste nicht unveraendert vorhanden, 1 = unveraendert, 2 = unveraendert und schon als ortsfest belegt */
static int ls_st_find(int b, unsigned sig, unsigned nv, const float w[12])
{
    int k;
    for (k = ls_st_head[b][sig & 255u]; k >= 0; k = ls_st[b][k].next) {
        if (ls_st[b][k].sig == sig && ls_st[b][k].nv == nv && ls_w_same(w, ls_st[b][k].w)) { return 1 + ls_st[b][k].world; }
    }
    return 0;
}
/* W709: in der Vorliste vorhanden (beliebige Weltmatrix)? */
static int ls_st_has(int b, unsigned sig, unsigned nv)
{
    int k;
    for (k = ls_st_head[b][sig & 255u]; k >= 0; k = ls_st[b][k].next) {
        if (ls_st[b][k].sig == sig && ls_st[b][k].nv == nv) { return 1; }
    }
    return 0;
}
/* W709 (#156): Teile eines VT, die schon einmal MIT ihm bewegt wurden (Weltmatrix gegen die Vorliste geaendert, waehrend der VT
 * sich bewegt hat). Sie bleiben Teil des VT, auch wenn ihre Matrix einmal ruht (Fuss im Stand, Teil, das das Spiel in diesem Tick
 * nicht neu gesetzt hat) - sonst fielen sie unter "ortsfest" (W645), bekaemen in dieser Liste keinen Versatz und zitterten gegen
 * den Rumpf. Ortsfeste Welt bewegt sich nie mit einem VT und wird so nie aufgenommen. Je VT bis LS_VPN Signaturen. */
#define LS_VPN 256u
static struct { unsigned sig, nv; } ls_vp[LS_MAXV][LS_VPN];
static unsigned ls_vp_n[LS_MAXV], ls_vp_keep;
static uint32_t ls_vp_gt;
static int ls_vp_find(int j, unsigned sig, unsigned nv)
{
    unsigned k;
    for (k = 0; k < ls_vp_n[j]; k++) { if (ls_vp[j][k].sig == sig && ls_vp[j][k].nv == nv) { return 1; } }
    return 0;
}
static void ls_vp_add(int j, unsigned sig, unsigned nv)
{
    if (ls_vp_n[j] >= LS_VPN || ls_vp_find(j, sig, nv)) { return; }
    ls_vp[j][ls_vp_n[j]].sig = sig; ls_vp[j][ls_vp_n[j]].nv = nv; ls_vp_n[j]++;
}
static void ls_st_add(int b, unsigned sig, unsigned nv, const float w[12], int world)
{
    ls_st_t *e;
    if (ls_st_n[b] >= LS_STN) { return; }
    e = &ls_st[b][ls_st_n[b]];
    e->sig = sig; e->nv = nv; e->world = world; memcpy(e->w, w, sizeof e->w);
    e->next = ls_st_head[b][sig & 255u];
    ls_st_head[b][sig & 255u] = (int)ls_st_n[b]++;
}

/* W385 LOC-SMOOTH: Rollback-Korrektur weich zeigen. Am Swap (vor der Zuordnung) die Welt-Draws dieser Liste mit dem
 * abklingenden Versatz des Spiel-Threads verschieben: Draws, deren Weltursprung (mvp * Kamera^-1, affin) einem anderen
 * VT am naechsten liegt (Radius), um dessen Versatz (W' = W * X); mit eigenem Versatz die ganze Welt ausser den Draws am
 * eigenen VT so, dass die Kamera vom vorhergesagten Stand aus sieht (W' = W * K). Danach Bezugs-NDC neu. Ohne Versatz
 * bleibt die Liste unberuehrt (bitgleich). Die Zwischenbilder interpolieren zwischen den so verschobenen Listen.
 * W645: Zuordnung Draw -> VT nur, wenn auch die Geometrie (Bezugs-Vertices) im Radius liegt und der Draw nicht ortsfest ist
 * (Weltmatrix wie in der Vorliste, waehrend der VT sich bewegt/gedreht hat, bzw. schon so belegt) - sonst bekamen Himmels-
 * kuppel, Startgebaeude oder Gelaende am VT dessen Versatz bzw. keine Vorhersage-Kamera und schwammen gegen den Boden. Draws
 * des eigenen VT ohne K sind im Augen-Rahmen gezeichnet (o->eye): das Kamera-Modell haelt/lerpt sie im Kameraraum. */
void li_smooth_apply(ip_list_t *L)
{
    loc_smooth_pub_t pb;
    float cam[16];
    double VP[16], VPi[16], K[16], X[LS_MAXV][16], eye[3], r2;
    unsigned cnt = 0, sp = 0, i, nobj = 0, ncam = 0, nown = 0, nvt = 0, nwd = 0, nsky = 0;
    unsigned hist[LS_MAXV][6], scnt[LS_MAXV];
    double sraw[LS_MAXV][3], sdisp[LS_MAXV][3], sbd[LS_MAXV]; /* Anker-Draw je VT (naechster Weltursprung) */
    int j, camon = 0, objon = 0, diag = (g_cfg.loc_rb_smooth_diag & 2) != 0, apply, haveye = 0;
    int stmov[LS_MAXV], stnb = 0; /* W645: VT bewegt seit der Vorliste; Ablage dieser Liste */
    int meas = (g_cfg.loc_rb_smooth_diag & 8) != 0; /* DIAG(W385): sichtbare Lageaenderung je Liste messen */
    int wlag = (g_cfg.loc_wlag_diag & 1) != 0; /* DIAG(W412) */
    static unsigned s_dn, s_dl, s_pser;
    static double s_pdisp[LS_MAXV][3], s_peye[3], s_pstep[LS_MAXV][3], s_pestep[3];
    static double s_praw[LS_MAXV][3], s_prstep[LS_MAXV][3], s_peyer[3], s_perstep[3]; /* rohe Folge (ohne Versatz) */
    static int s_pok[LS_MAXV], s_peok, s_psok[LS_MAXV], s_pesok;
    ID3D11RenderTargetView *wt;
    LARGE_INTEGER lsq0, lsq1, lsqf; /* W387: Kosten je Liste mit Versatz (F2-Regel) */
    QueryPerformanceCounter(&lsq0);
    apply = loc_smooth_get(&pb);
    if (!apply && wlag) { /* DIAG(W412): auch ohne Versatz Klassen und Kamera messen (Gegenprobe) */
        if (!loc_smooth_peek(&pb)) { memset(&pb, 0, sizeof pb); pb.own = -1; }
    } else if (!apply) {
        const int rbo = (g_cfg.loc_hud_diag & 256) != 0; /* DIAG(W709): Zuordnung auch ohne Versatz (Messbank rbobj) */
        if (!(diag || meas || rbo) || !loc_smooth_peek(&pb)) { return; }
        if (!meas && !rbo && ((++s_dl % 200u) != 0u || s_dn >= 12u)) { return; } /* DIAG-Zensus: jede 200. Liste, hoechstens 12 */
        if (meas && diag && ((++s_dl % 200u) != 0u || s_dn >= 12u)) { diag = 0; }
    }
    memset(scnt, 0, sizeof scnt);
    memset(sraw, 0, sizeof sraw);
    memset(sdisp, 0, sizeof sdisp);
    if (!la_cam_of(L, cam, &cnt, &sp) || cnt < 8u) { return; }
    wt = la_world_rtv(L, &sp);
    if (!wt) { return; }
    for (i = 0; i < 16; i++) { VP[i] = cam[i]; }
    if (!la_m4inv_d(VPi, VP)) { return; }
    haveye = ls_eye_of(eye, VPi);
    if (apply && pb.own >= 0 && pb.own < LS_MAXV && pb.v[pb.own].ok && pb.v[pb.own].on && haveye) {
        double off[4], oc[4], c3[3];
        for (j = 0; j < 4; j++) { off[j] = pb.v[pb.own].off[j]; }
        for (j = 0; j < 3; j++) { c3[j] = pb.v[pb.own].p[j]; }
        ls_cam_off_pivot(off, eye, c3, oc); /* W390: das Auge dreht mit dem VT um dessen Mittelpunkt */
        ls_cam_xform(K, eye, oc);
        camon = 1;
        if (L->cam_ok) { ls_m4_mul(L->cam_vp, K, VP); } /* W618: Welt-Draws unten mit W * K * VP -> Kamera der Liste K * VP */
    }
    if (g_cfg.loc_hifps_diag & 2) { /* DIAG(W583): Listen ohne eigene Kamera K zwischen Listen mit K (Grund, Tick der Daten) */
        static int s_pcam;
        static unsigned s_pgt, s_gap, s_lists, s_why[6], s_same, s_tl;
        int why = camon ? 0 : (!apply ? 1 : (pb.own < 0 || pb.own >= LS_MAXV ? 2 : (!pb.v[pb.own].ok ? 3 : (!pb.v[pb.own].on ? 4 : 5))));
        s_lists++;
        if (!camon && s_pcam) { s_gap++; s_why[why]++; }
        if (pb.gtick && pb.gtick == s_pgt) { s_same++; }
        s_pcam = camon; s_pgt = pb.gtick;
        if (++s_tl >= 200u) {
            HLOG_I("LOCHIFPS kamera: Listen=%u K-Luecken=%u (ohne Versatz-Daten %u, kein eigener VT %u, VT nicht ok %u, Versatz 0 %u, "
                   "kein Auge %u) gleicher Daten-Tick wie Vorliste=%u", s_lists, s_gap, s_why[1], s_why[2], s_why[3], s_why[4], s_why[5], s_same);
            s_tl = s_lists = s_gap = s_same = 0; memset(s_why, 0, sizeof s_why);
        }
    }
    for (j = 0; j < LS_MAXV; j++) {
        double p[3], off[4];
        int k;
        if (!apply || j == pb.own || !pb.v[j].ok || !pb.v[j].on) { continue; }
        for (k = 0; k < 3; k++) { p[k] = pb.v[j].p[k]; }
        for (k = 0; k < 4; k++) { off[k] = pb.v[j].off[k]; }
        ls_obj_xform(X[j], p, off);
        objon |= 1 << j;
        nvt++;
    }
    if (g_cfg.loc_hud_predict && apply) { li_hud_data(L, VP, &pb, camon ? K : NULL, X, (unsigned)objon); } /* W394 */
    if (wlag) { wl_cam_note(VPi, camon ? K : NULL, pb.gtick ? pb.gtick : L->serial); } /* DIAG(W412) */
    if (camon || objon) { /* W390: Abweichung einer Zielmarkierung (simulierter Stand, Bildpixel bei 640x480) vom gezeichneten VT */
        double wmax = 0.0, wown = 0.0;
        for (j = 0; j < LS_MAXV; j++) {
            double p4[3], q[3], a[4], b[4], c4[4];
            int k;
            if (j == pb.own || !pb.v[j].ok) { continue; }
            for (k = 0; k < 3; k++) { p4[k] = pb.v[j].p[k]; }
            for (k = 0; k < 4; k++) { a[k] = p4[0] * VP[k] + p4[1] * VP[4 + k] + p4[2] * VP[8 + k] + VP[12 + k]; }
            if (a[3] < 1e-3 || fabs(a[0] / a[3]) > 1.2 || fabs(a[1] / a[3]) > 1.2) { continue; }
            if (camon) { /* nur eigene Kamera */
                ls_xform_pt(q, p4, K);
                for (k = 0; k < 4; k++) { c4[k] = q[0] * VP[k] + q[1] * VP[4 + k] + q[2] * VP[8 + k] + VP[12 + k]; }
                if (c4[3] > 1e-3) {
                    double dx = (c4[0] / c4[3] - a[0] / a[3]) * 320.0, dy = (c4[1] / c4[3] - a[1] / a[3]) * 240.0;
                    if (sqrt(dx * dx + dy * dy) > wown) { wown = sqrt(dx * dx + dy * dy); }
                }
            }
            if (objon & (1 << j)) { ls_xform_pt(q, p4, X[j]); } else { memcpy(q, p4, sizeof q); }
            if (camon) { ls_xform_pt(q, q, K); }
            for (k = 0; k < 4; k++) { b[k] = q[0] * VP[k] + q[1] * VP[4 + k] + q[2] * VP[8 + k] + VP[12 + k]; }
            if (b[3] > 1e-3) {
                double dx = (b[0] / b[3] - a[0] / a[3]) * 320.0, dy = (b[1] / b[3] - a[1] / a[3]) * 240.0;
                if (sqrt(dx * dx + dy * dy) > wmax) { wmax = sqrt(dx * dx + dy * dy); }
            }
        }
        if (camon) { /* gedachte Ziele geradeaus in 30 m und 100 m (unabhaengig davon, ob ein VT im Bild ist) */
            double q4[4], fw[3], fl, t30 = 0.0, t100 = 0.0;
            int k, rr;
            for (k = 0; k < 4; k++) { q4[k] = 0.5 * VPi[8 + k] + VPi[12 + k]; } /* NDC (0, 0, 0.5) zurueck in die Welt */
            if (fabs(q4[3]) > 1e-9) {
                for (k = 0; k < 3; k++) { fw[k] = q4[k] / q4[3] - eye[k]; }
                fl = sqrt(fw[0] * fw[0] + fw[1] * fw[1] + fw[2] * fw[2]);
                for (rr = 0; rr < 2 && fl > 1e-6; rr++) {
                    double R = rr ? 100000.0 : 30000.0, p4[3], q[3], a[4], b[4], dx, dy;
                    for (k = 0; k < 3; k++) { p4[k] = eye[k] + fw[k] / fl * R; }
                    ls_xform_pt(q, p4, K);
                    for (k = 0; k < 4; k++) {
                        a[k] = p4[0] * VP[k] + p4[1] * VP[4 + k] + p4[2] * VP[8 + k] + VP[12 + k];
                        b[k] = q[0] * VP[k] + q[1] * VP[4 + k] + q[2] * VP[8 + k] + VP[12 + k];
                    }
                    if (a[3] < 1e-3 || b[3] < 1e-3) { continue; }
                    dx = (b[0] / b[3] - a[0] / a[3]) * 320.0;
                    dy = (b[1] / b[3] - a[1] / a[3]) * 240.0;
                    if (rr) { t100 = sqrt(dx * dx + dy * dy); } else { t30 = sqrt(dx * dx + dy * dy); }
                }
            }
            loc_smooth_render_mark_virt(t30, t100);
        }
        loc_smooth_render_mark(wmax, wown);
    }
    L->vt_own = pb.own;
    L->vt_ok = 0; /* W709: simulierte Lage und Anzeige-Versatz je VT dieser Liste (Messbank rbobj, Wiedergabe) */
    for (j = 0; j < LS_MAXV; j++) {
        int k;
        if (!pb.v[j].ok) { continue; }
        L->vt_ok |= 1u << j;
        for (k = 0; k < 3; k++) { L->vt_p[j][k] = pb.v[j].p[k]; }
        for (k = 0; k < 4; k++) { L->vt_off[j][k] = pb.v[j].on ? pb.v[j].off[k] : 0.0f; }
    }
    if (!camon && !objon && !diag && !meas && !wlag && !(g_cfg.loc_hud_diag & 256)) { return; }
    memset(hist, 0, sizeof hist);
    r2 = (double)pb.radius * (double)pb.radius;
    if (pb.gtick + 100u < ls_vp_gt) { memset(ls_vp_n, 0, sizeof ls_vp_n); } /* W709: neue Mission (Tick wieder klein) */
    ls_vp_gt = pb.gtick;
    { /* W645: neue Ablage fuer diese Liste; VT bewegt/gedreht seit der Vorliste? */
        const int nb = ls_st_cur < 0 ? 0 : ls_st_cur ^ 1;
        ls_st_n[nb] = 0;
        memset(ls_st_head[nb], 0xFF, sizeof ls_st_head[nb]);
        for (j = 0; j < LS_MAXV; j++) {
            ls_st_vt[nb][j].ok = pb.v[j].ok;
            memcpy(ls_st_vt[nb][j].p, pb.v[j].p, sizeof ls_st_vt[nb][j].p);
            ls_st_vt[nb][j].yaw = pb.v[j].yaw;
            stmov[j] = ls_st_cur >= 0 && pb.v[j].ok && ls_st_vt[ls_st_cur][j].ok &&
                       ls_vt_moved(ls_st_vt[ls_st_cur][j].p, ls_st_vt[ls_st_cur][j].yaw, pb.v[j].p, pb.v[j].yaw);
        }
        stnb = nb;
    }
    for (i = 0; i < L->nops && i < sp; i++) {
        ip_op_t *o = &L->ops[i];
        double W[16], M[16], bd = -1.0;
        int r, c, best = -1, q;
        if (o->kind != IP_DRAW || o->rtv != wt || !o->cls) { continue; }
        for (r = 0; r < 4; r++)
            for (c = 0; c < 4; c++)
                W[r * 4 + c] = (double)o->mvp[r * 4] * VPi[c] + (double)o->mvp[r * 4 + 1] * VPi[4 + c] +
                               (double)o->mvp[r * 4 + 2] * VPi[8 + c] + (double)o->mvp[r * 4 + 3] * VPi[12 + c];
        if (fabs(W[3]) + fabs(W[7]) + fabs(W[11]) + fabs(W[15] - 1.0) >= ICM_AFFINE_TOL) { /* kein Weltobjekt (Regel wie icm_cam_rel) */
            static unsigned s_wn;
            o->wlc = 3;
            if ((g_cfg.loc_wlag_diag & 2) && s_wn < 24u && (L->serial % 97u) == 0u) { /* DIAG(W412): Matrix nicht-affiner Draws */
                s_wn++;
                HLOG_I("LOCWLAG naff: ser=%u i=%u n=%u tex=%u yawoff=%.5f mvp=%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g "
                       "VP=%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g",
                       L->serial, i, o->nv, o->has_tex, camon ? pb.v[pb.own].off[3] : 0.0f, o->mvp[0], o->mvp[1], o->mvp[2], o->mvp[3],
                       o->mvp[4], o->mvp[5], o->mvp[6], o->mvp[7], o->mvp[8], o->mvp[9], o->mvp[10], o->mvp[11], o->mvp[12],
                       o->mvp[13], o->mvp[14], o->mvp[15], VP[0], VP[1], VP[2], VP[3], VP[4], VP[5], VP[6], VP[7], VP[8], VP[9],
                       VP[10], VP[11], VP[12], VP[13], VP[14], VP[15]);
            }
            if (camon && wl_same_view(o->mvp, VP)) { /* W412: Himmel mit derselben Kamera wie die Welt */
                double Md[16];
                for (q = 0; q < 16; q++) { Md[q] = (double)o->mvp[q]; }
                ls_m4_mul(Md, K, Md);
                for (q = 0; q < 16; q++) { o->mvp[q] = (float)Md[q]; }
                for (q = 0; q < 4; q++) { /* Bezugs-NDC wie bei der Aufzeichnung (Zuordnung/Plausibilitaet) */
                    float cc[4];
                    ip_clip(o->pref[q], o->mvp, cc);
                    o->rn[q][2] = cc[3];
                    o->rn[q][0] = cc[3] > 1e-6f ? cc[0] / cc[3] : 0.0f;
                    o->rn[q][1] = cc[3] > 1e-6f ? cc[1] / cc[3] : 0.0f;
                }
                o->wlc = 6;
                nsky++;
            }
            continue;
        }
        nwd++;
        {
            float w12[12];
            ls_st_pack(w12, W);
            for (j = 0; j < LS_MAXV; j++) {
                double dx, dy, dz, d2;
                if (!pb.v[j].ok) { continue; }
                dx = W[12] - pb.v[j].p[0]; dy = W[13] - pb.v[j].p[1]; dz = W[14] - pb.v[j].p[2];
                d2 = dx * dx + dy * dy + dz * dz;
                if (diag) {
                    double d = sqrt(d2);
                    hist[j][d < 2000.0 ? 0 : (d < 4000.0 ? 1 : (d < 7000.0 ? 2 : (d < 10000.0 ? 3 : (d < 20000.0 ? 4 : 5))))]++;
                }
                if (d2 <= r2 && (best < 0 || d2 < bd)) { best = j; bd = d2; }
            }
            if (best >= 0) { /* W645: auch die Geometrie (Bezugs-Vertices in der Welt) muss im VT-Radius liegen - sonst Himmels-
                              * kuppel um das Auge, Gebaeude/Gelaende mit Ursprung am VT: Welt */
                for (q = 0; q < 4 && best >= 0; q++) {
                    double pw[3], d2 = 0.0;
                    int k;
                    for (k = 0; k < 3; k++) {
                        pw[k] = o->pref[q][0] * W[k] + o->pref[q][1] * W[4 + k] + o->pref[q][2] * W[8 + k] + o->pref[q][3] * W[12 + k];
                        if (fabs(o->pref[q][3]) > 1e-6f) { pw[k] /= o->pref[q][3]; }
                        d2 += (pw[k] - pb.v[best].p[k]) * (pw[k] - pb.v[best].p[k]);
                    }
                    if (d2 > r2) { best = -1; ls_st_geo++; }
                }
            }
            { /* W645: ortsfest (Weltmatrix wie in der Vorliste), waehrend der VT sich bewegt hat bzw. schon frueher so belegt -> Welt */
                const int st = ls_st_cur >= 0 ? ls_st_find(ls_st_cur, o->sig, o->nv, w12) : 0; /* Ablage der Vorliste */
                int world = st == 2, learn = 0;
                if (best >= 0) { /* W709: VT-Teile, die sich schon mit dem VT bewegt haben, bleiben beim VT */
                    const int known = ls_vp_find(best, o->sig, o->nv);
                    const int has = !st && ls_st_cur >= 0 && ls_st_has(ls_st_cur, o->sig, o->nv);
                    world = ls_part_world(st, has, stmov[best], known, &learn);
                    if (learn) { ls_vp_add(best, o->sig, o->nv); }
                    if (known && (st == 2 || (st && stmov[best]))) { ls_vp_keep++; }
                }
                if (world && best >= 0) { best = -1; ls_st_drop++; }
                ls_st_add(stnb, o->sig, o->nv, w12, world);
            }
        }
        o->eye = 0;
        o->vt1 = (unsigned char)(best >= 0 ? best + 1 : 0); /* W709 */
        if (best >= 0 && best == pb.own) { /* bewegt sich mit der Kamera */
            o->wlc = 2; /* W412 */
            if (camon) { o->eye = 1; ls_st_eye++; } /* W645: ohne K im Augen-Rahmen gezeichnet -> Kamera-Modell im Kameraraum */
            static unsigned s_own_ln;
            if ((g_cfg.loc_rb_smooth_diag & 16) && camon && s_own_ln < 600u && (g_cfg.pf_ring <= 0 || sb_pf_active())) { /* DIAG(W410) */
                s_own_ln++;
                HLOG_I("LOCSMOOTH own: ser=%u i=%u n=%u tex=%u topo=%u d=%.0f W=%.0f,%.0f,%.0f ndc0=%.2f,%.2f w=%.1f ndc3=%.2f,%.2f w=%.1f",
                       L->serial, i, o->nv, o->has_tex, o->topo, sqrt(bd), W[12], W[13], W[14], o->rn[0][0], o->rn[0][1],
                       o->rn[0][2], o->rn[3][0], o->rn[3][1], o->rn[3][2]);
            }
            nown++;
            continue;
        }
        memcpy(M, W, sizeof M);
        if (best >= 0 && (objon & (1 << best))) { ls_m4_mul(M, M, X[best]); nobj++; }
        if (camon) { ls_m4_mul(M, M, K); ncam++; }
        if (meas && best >= 0 && (!scnt[best] || bd < sbd[best])) { /* Anker: roh W, angezeigt W * X * K (wie gesehen) */
            for (q = 0; q < 3; q++) { sraw[best][q] = W[12 + q]; sdisp[best][q] = M[12 + q]; }
            sbd[best] = bd;
            scnt[best] = 1;
        }
        o->wlc = camon ? 1 : ((best >= 0 && (objon & (1 << best))) ? 4 : 5); /* W412 */
        if (!(best >= 0 && (objon & (1 << best))) && !camon) { continue; }
        ls_m4_mul(M, M, VP);
        for (q = 0; q < 16; q++) { o->mvp[q] = (float)M[q]; }
        for (q = 0; q < 4; q++) { /* Bezugs-NDC wie bei der Aufzeichnung (Zuordnung/Plausibilitaet) */
            float cc[4];
            ip_clip(o->pref[q], o->mvp, cc);
            o->rn[q][2] = cc[3];
            o->rn[q][0] = cc[3] > 1e-6f ? cc[0] / cc[3] : 0.0f;
            o->rn[q][1] = cc[3] > 1e-6f ? cc[1] / cc[3] : 0.0f;
        }
    }
    ls_st_cur = stnb; /* W645 */
    if (++ls_st_lists >= 1200u) {
        unsigned vpn = 0;
        for (j = 0; j < LS_MAXV; j++) { vpn += ls_vp_n[j]; }
        HLOG_I("LOCSMOOTH ortsfest: listen=%u vt-zuordnung_verworfen/liste ortsfest=%.2f geometrie=%.2f augen-rahmen/liste=%.1f (W645) "
               "vt-teile_ruhend_behalten/liste=%.2f bekannte_vt-teile=%u (W709)",
               ls_st_lists, (double)ls_st_drop / ls_st_lists, (double)ls_st_geo / ls_st_lists, (double)ls_st_eye / ls_st_lists,
               (double)ls_vp_keep / ls_st_lists, vpn);
        ls_st_lists = ls_st_drop = ls_st_eye = ls_st_geo = ls_vp_keep = 0;
    }
    if (apply) {
        loc_smooth_render_note(nobj, ncam, nown, nvt);
        QueryPerformanceCounter(&lsq1); /* W387 */
        QueryPerformanceFrequency(&lsqf);
        loc_smooth_render_cost((double)(lsq1.QuadPart - lsq0.QuadPart) * 1e6 / (double)lsqf.QuadPart);
    }
    if (meas) { /* DIAG(W385): Schritt gegen die zuletzt gezeigte Liste (Mittel der Draws je VT bzw. Auge) */
        int cont = s_pser && L->serial == s_pser + 1u;
        for (j = 0; j < LS_MAXV; j++) { /* Ruck (zweite Differenz) des Anker-Draws: roh gegen die zuletzt gezeigte Lage */
            double sr[3], sd[3], a = 0.0, b = 0.0;
            int q;
            if (j == pb.own || !scnt[j]) { s_pok[j] = 0; s_psok[j] = 0; continue; }
            if (cont && s_pok[j]) {
                for (q = 0; q < 3; q++) { sr[q] = sraw[j][q] - s_praw[j][q]; sd[q] = sdisp[j][q] - s_pdisp[j][q]; }
                if (s_psok[j]) {
                    for (q = 0; q < 3; q++) {
                        a += (sr[q] - s_prstep[j][q]) * (sr[q] - s_prstep[j][q]);
                        b += (sd[q] - s_pstep[j][q]) * (sd[q] - s_pstep[j][q]);
                    }
                    loc_smooth_render_step(0, sqrt(a), sqrt(b), pb.v[j].on);
                }
                memcpy(s_pstep[j], sd, sizeof sd);
                memcpy(s_prstep[j], sr, sizeof sr);
                s_psok[j] = 1;
            } else {
                s_psok[j] = 0;
            }
            memcpy(s_pdisp[j], sdisp[j], sizeof s_pdisp[j]);
            memcpy(s_praw[j], sraw[j], sizeof s_praw[j]);
            s_pok[j] = 1;
        }
        if (haveye && pb.own >= 0 && pb.own < LS_MAXV) {
            double ed[3], a = 0.0, b = 0.0;
            int q;
            for (q = 0; q < 3; q++) ed[q] = eye[q] + (camon ? pb.v[pb.own].off[q] : 0.0); /* Kamera sieht von e + E */
            if (cont && s_peok) {
                double sr[3], sd[3];
                for (q = 0; q < 3; q++) { sr[q] = eye[q] - s_peyer[q]; sd[q] = ed[q] - s_peye[q]; }
                if (s_pesok) {
                    for (q = 0; q < 3; q++) {
                        a += (sr[q] - s_perstep[q]) * (sr[q] - s_perstep[q]);
                        b += (sd[q] - s_pestep[q]) * (sd[q] - s_pestep[q]);
                    }
                    loc_smooth_render_step(1, sqrt(a), sqrt(b), camon);
                }
                memcpy(s_pestep, sd, sizeof sd);
                memcpy(s_perstep, sr, sizeof sr);
                s_pesok = 1;
            } else {
                s_pesok = 0;
            }
            memcpy(s_peye, ed, sizeof ed);
            memcpy(s_peyer, eye, sizeof s_peyer);
            s_peok = 1;
        }
        s_pser = L->serial;
    }
    if (diag && s_dn < 12u) { /* DIAG(W385): Abstand Weltursprung der Draws -> VT (Eichung Radius), keine Eingaben */
        static FILE *fz;
        if (!fz) { fz = (FILE *)loc_aim_diag_file("locsmooth_census.txt"); }
        if (fz) {
            s_dn++;
            fprintf(fz, "LIST serial=%u gtick=%u own=%d radius=%.0f welt=%u apply=%d obj=%u cam=%u eigen=%u\n", L->serial,
                    pb.gtick, pb.own, pb.radius, nwd, apply, nobj, ncam, nown);
            for (j = 0; j < LS_MAXV; j++) {
                if (!pb.v[j].ok) { continue; }
                fprintf(fz, "  VT%d p=%.1f,%.1f,%.1f gier=%.3f off=%.2f,%.2f,%.2f,%.4f  Draws <2000/4000/7000/10000/20000/sonst=%u/%u/%u/%u/%u/%u\n",
                        j, pb.v[j].p[0], pb.v[j].p[1], pb.v[j].p[2], pb.v[j].yaw, pb.v[j].off[0], pb.v[j].off[1],
                        pb.v[j].off[2], pb.v[j].off[3], hist[j][0], hist[j][1], hist[j][2], hist[j][3], hist[j][4], hist[j][5]);
            }
            fflush(fz);
        }
    }
}

/* W376 LOC-LOCAL-AIM: am Swap Vorhersage-Delta und Weltkamera an die Liste haengen, Welt-Draws markieren (Backbuffer,
 * 3D, vor der ersten BB-Kopie, mvp * Kamera^-1 affin = Objekt in der Welt; Cockpit/HUD liegen hinter der Kopie bzw.
 * haben eine eigene Projektion). */
void li_aim_attach(ip_list_t *L)
{
    loc_aim_pub_t pb;
    unsigned nw = L->cam_nw;
    L->la_ok = 0;
    if (g_cfg.loc_local_aim) { if (!loc_aim_get(&pb)) { return; } }
    else if (!loc_aim_peek(&pb) || !pb.ok) { return; } /* DIAG(W376) Bit 32: Vergleichslauf mit Schalter aus */
    if (!L->cam_ok) { return; } /* Weltkamera und Welt-Draws: ic_cam_attach (W618) */
    L->la_d[0] = pb.dys; L->la_d[1] = pb.dps; L->la_d[2] = pb.dax; L->la_d[3] = pb.day;
    L->la_s[0] = pb.ys; L->la_s[1] = pb.ps; /* W394 */
    { /* Fadenkreuz (Messlauf W376_A9): Mitte im Weltziel x = -py tan(Arm_x - Sicht_x), y = -py tan(Arm_y + Sicht_y),
       * py = Projektion der Weltkamera (|Spalte 1| / |Spalte 3|) */
        double c1 = sqrt(L->la_vp[1] * L->la_vp[1] + L->la_vp[5] * L->la_vp[5] + L->la_vp[9] * L->la_vp[9]);
        double c3 = sqrt(L->la_vp[3] * L->la_vp[3] + L->la_vp[7] * L->la_vp[7] + L->la_vp[11] * L->la_vp[11]);
        double py = c3 > 0.0 ? c1 / c3 : 0.0, rx = (double)pb.ax - pb.ys, ry = (double)pb.ay + pb.ps;
        double rx2 = rx + (double)pb.dax - pb.dys, ry2 = ry + (double)pb.day + pb.dps;
        if (py > 0.0) loc_aimassist_note_py(py); /* W442: Rand der Zielhilfe */
        L->la_rc[0] = (float)(-py * tan(la_clamp(rx, -1.4, 1.4)));
        L->la_rc[1] = (float)(-py * tan(la_clamp(ry, -1.4, 1.4)));
        L->la_rd[0] = (float)(-py * tan(la_clamp(rx2, -1.4, 1.4))) - L->la_rc[0];
        L->la_rd[1] = (float)(-py * tan(la_clamp(ry2, -1.4, 1.4))) - L->la_rc[1];
    }
    L->la_seq = pb.seq;
    L->la_ok = nw > 0u;
    InterlockedIncrement(&li_la_lists);
    InterlockedExchangeAdd(&li_la_draws, (LONG)nw);
}

/* W376: Fadenkreuz-Draws markieren (o->law = 2): kleine untexturierte 2D-Draws (<= 64 Vertices) im Weltziel nach dessen
 * Kopie, erster Vertex in der Box +-0,16 / +-0,12 NDC um die erwartete Mitte (A9: 7 Draws, Rahmen + Marken, alle
 * anderen HUD-Elemente >= 0,3 entfernt). Hat sich die Mitte gegen den Vortick bewegt, muss sich ein zugeordneter
 * Draw ebenso bewegen (+-0,01), sonst ist er ein ruhendes Element, das zufaellig in der Box liegt. */
/* DIAG(W444 LOC-RETICLE-MARK) loc_ret_diag Bit 4 (nur Testfolge): je Liste alle kleinen 2D-Draws im Weltziel nach der
 * Kopie im Umkreis 0,6 NDC der Formel-Mitte (Op, Partner, Signatur, Vertexzahl, Bildlage, Markierung) nach
 * locret_cand.txt. Nur Bildlagen/Draw-Merkmale, keine Eingaben. */
static void li_ret_cand_dump(const ip_list_t *L, const ip_list_t *A, unsigned sp, ID3D11RenderTargetView *wt)
{
    static FILE *f;
    static unsigned nl;
    unsigned i;
    if (nl >= 40000u) { return; }
    if (!f) { f = (FILE *)loc_aim_diag_file("locret_cand.txt"); if (!f) { return; } }
    nl++;
    fprintf(f, "L %u %u rc=%.5f,%.5f arc=%.5f,%.5f aok=%d aret=%d n=%u rj=%u sp=%u nops=%u\n", L->serial, A ? A->serial : 0u,
            L->la_rc[0], L->la_rc[1], A ? A->la_rc[0] : 0.0f, A ? A->la_rc[1] : 0.0f, A ? A->la_ok : 0, A ? A->la_ret : 0,
            L->la_nret, L->la_rjmv, sp, L->nops);
    for (i = sp + 1u; i < L->nops; i++) {
        const ip_op_t *o = &L->ops[i];
        const ip_op_t *a = (A && o->match >= 0 && (unsigned)o->match < A->nops) ? &A->ops[o->match] : NULL;
        if (o->kind != IP_DRAW || o->cls || o->nv > 256u || o->rtv != wt) { continue; }
        if (fabs(o->rn[0][0] - L->la_rc[0]) > 0.6f || fabs(o->rn[0][1] - L->la_rc[1]) > 0.6f) { continue; }
        fprintf(f, "D %u m=%d al=%d law=%d fl=%d tex=%u nv=%u tp=%u sig=%08x s0=%08x gk=%08x vs=%08x px=%08x ps=%08x bs=%p "
                "r=%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f a=%.5f,%.5f\n",
                i, o->match, a ? a->law : -1, o->law, o->flag, o->has_tex, o->nv, o->topo, o->sig, o->sig0, o->gkey, o->pvs,
                o->pxp, o->pps, (void *)o->bs, o->rn[0][0], o->rn[0][1], o->rn[1][0], o->rn[1][1], o->rn[2][0], o->rn[2][1],
                o->rn[3][0], o->rn[3][1], a ? a->rn[0][0] : 9.0f, a ? a->rn[0][1] : 9.0f);
    }
}

/* W444 LOC-RETICLE-MARK (loc_ret_mark, loc_ret_mark.h): Fadenkreuz-Teile ueber Form-Identitaet zur Vorliste (ergaenzt
 * um Teile aus dem Gedaechtnis, hoechstens LRM_MEMT Ticks alt), Zuordnungs-Partner mit Formwechsel und die alte Pruefung
 * (Kasten + Formel-Bewegung) als Start. Nur im Swap (ein Aufrufer). Zaehler fuer die Zeile LOCINTERP retmark444. */
static lrm_mem_t lrm_mem[LRM_MAXP];
static int lrm_mem_n;
static void lrm_part_of(const ip_op_t *o, lrm_part_t *p)
{
    int k;
    for (k = 0; k < 4; k++) { p->p[k][0] = o->rn[k][0]; p->p[k][1] = o->rn[k][1]; }
    p->nv = o->nv;
    p->grp = o->sig0;
}
static void li_aim_reticle_w444(ip_list_t *L, const ip_list_t *A, unsigned sp, ID3D11RenderTargetView *wt, int moved)
{
    lrm_part_t prev[LRM_MAXP], mk[LRM_MAXP];
    unsigned prev_op[LRM_MAXP], cop[LRM_MAXC], i, n = 0;
    lrm_cand_t c[LRM_MAXC];
    unsigned char why[LRM_MAXC];
    int np = 0, nc = 0, k, j, na;
    if (A && A->la_ret) {
        for (i = 0; i < A->nops && np < LRM_MAXP; i++) {
            const ip_op_t *a = &A->ops[i];
            if (a->kind != IP_DRAW || !LA_IS_RET(a->law)) { continue; }
            lrm_part_of(a, &prev[np]);
            prev_op[np] = i;
            np++;
        }
    }
    na = np;
    np = lrm_prev_add_mem(prev, NULL, np, lrm_mem, lrm_mem_n, L->serial);
    for (k = na; k < np; k++) { prev_op[k] = 0xFFFFFFFFu; }
    if (np > na) { InterlockedIncrement(&lrm_st_mem); }
    for (i = sp + 1u; i < L->nops && nc < LRM_MAXC; i++) {
        ip_op_t *o = &L->ops[i];
        int seed = 1;
        if (o->kind != IP_DRAW || o->cls || o->has_tex || o->nv > 64u || o->rtv != wt) { continue; }
        if (fabs(o->rn[0][0] - L->la_rc[0]) > LRM_WIN || fabs(o->rn[0][1] - L->la_rc[1]) > LRM_WIN) { continue; }
        /* alte Pruefung (W376/W394/W439) als Start-Regel */
        if (fabs(o->rn[0][0] - L->la_rc[0]) > 0.16f || fabs(o->rn[0][1] - L->la_rc[1]) > 0.12f) {
            if (!g_cfg.loc_view_perframe || !A || !A->la_ret || o->match < 0 || (unsigned)o->match >= A->nops ||
                !LA_IS_RET(A->ops[o->match].law) || fabs(o->rn[0][0] - L->la_rc[0]) > 0.35f || fabs(o->rn[0][1] - L->la_rc[1]) > 0.3f) {
                seed = 0;
            }
        }
        if (seed && moved && o->match >= 0 && (unsigned)o->match < A->nops) {
            const ip_op_t *a = &A->ops[o->match];
            float ex = (o->rn[0][0] - a->rn[0][0]) - (L->la_rc[0] - A->la_rc[0]);
            float ey = (o->rn[0][1] - a->rn[0][1]) - (L->la_rc[1] - A->la_rc[1]);
            if (fabs(ex) > 0.01f || fabs(ey) > 0.01f) { L->la_rjmv++; seed = 0; }
        }
        lrm_part_of(o, &c[nc].d);
        c[nc].seed = (unsigned char)seed;
        c[nc].prev = -1;
        if (A && o->match >= 0) {
            for (j = 0; j < np; j++) { if (prev_op[j] == (unsigned)o->match) { c[nc].prev = j; break; } }
        }
        cop[nc] = i;
        nc++;
    }
    lrm_mark(prev, np, c, nc, L->la_rc, why);
    for (k = 0; k < nc; k++) {
        ip_op_t *o;
        if (!why[k]) { if (c[k].seed) { InterlockedIncrement(&lrm_st_fremd); } continue; }
        o = &L->ops[cop[k]];
        o->law = 2;
        if (g_cfg.loc_ret_fix && !(o->flag && A && o->match >= 0 && (unsigned)o->match < A->nops)) {
            o->law = LA_LAW_RETX; /* W439: im Zwischenbild exakt aus Tick N -> Verschiebung gegen die Mitte von B */
            InterlockedIncrement(&lr_retx);
        }
        if (why[k] == LRM_FORM) { InterlockedIncrement(&lrm_st_form); }
        else if (why[k] == LRM_PAIR) { InterlockedIncrement(&lrm_st_pair); }
        else { InterlockedIncrement(&lrm_st_seed); }
        if (n < LRM_MAXP) { mk[n] = c[k].d; }
        n++;
    }
    if (n) {
        lrm_mem_n = lrm_mem_update(lrm_mem, lrm_mem_n, mk, n < LRM_MAXP ? (int)n : LRM_MAXP, L->serial);
        InterlockedIncrement(&lrm_st_lists);
    }
    L->la_ret = n > 0u;
    L->la_nret = n;
    InterlockedExchangeAdd(&li_la_rets, (LONG)n);
    InterlockedExchangeAdd(&lr_rjmv, (LONG)L->la_rjmv);
    if ((g_cfg.loc_ret_diag & 4) && (g_cfg.loc_replay_tick[0] || g_cfg.loc_steps[0])) { li_ret_cand_dump(L, A, sp, wt); }
}

void li_aim_reticle(ip_list_t *L, const ip_list_t *A)
{
    unsigned sp = 0, i, n = 0;
    ID3D11RenderTargetView *wt = la_world_rtv(L, &sp);
    int moved = A && A->la_ok && (fabs(L->la_rc[0] - A->la_rc[0]) + fabs(L->la_rc[1] - A->la_rc[1]) > 0.01);
    L->la_ret = 0;
    L->la_nret = L->la_rjmv = 0;
    if (!wt || !sp) { return; }
    if (g_cfg.loc_ret_mark) { li_aim_reticle_w444(L, A, sp, wt, moved); return; } /* W444 LOC-RETICLE-MARK */
    for (i = sp + 1u; i < L->nops; i++) {
        ip_op_t *o = &L->ops[i];
        if (o->kind != IP_DRAW || o->cls || o->has_tex || o->nv > 64u || o->rtv != wt) { continue; }
        if (fabs(o->rn[0][0] - L->la_rc[0]) > 0.16f || fabs(o->rn[0][1] - L->la_rc[1]) > 0.12f) {
            /* W394 (nur mit loc_view_perframe): Partner eines Fadenkreuz-Draws der Vorliste bleibt Fadenkreuz (weitere Box),
             * sonst faellt das Fadenkreuz fuer einen Tick auf den simulierten Stand zurueck (Sprung, Lauf C4) */
            if (!g_cfg.loc_view_perframe || !A || !A->la_ret || o->match < 0 || (unsigned)o->match >= A->nops ||
                !LA_IS_RET(A->ops[o->match].law) || fabs(o->rn[0][0] - L->la_rc[0]) > 0.35f || fabs(o->rn[0][1] - L->la_rc[1]) > 0.3f) {
                continue;
            }
        }
        if (moved && o->match >= 0 && (unsigned)o->match < A->nops) {
            /* W439: Beim schnellen Zielen/Drehen weicht die Formel-Mitte vom gezeichneten Fadenkreuz ab; diese Pruefung
             * verwirft dann Teile (Messung V10: 145 Listen mit 1 statt 7 Draws). Mit loc_ret_mark (W444) ist sie nur noch
             * eine von drei Regeln (li_aim_reticle_w444, loc_ret_mark.h). */
            const ip_op_t *a = &A->ops[o->match];
            float ex = (o->rn[0][0] - a->rn[0][0]) - (L->la_rc[0] - A->la_rc[0]);
            float ey = (o->rn[0][1] - a->rn[0][1]) - (L->la_rc[1] - A->la_rc[1]);
            if (fabs(ex) > 0.01f || fabs(ey) > 0.01f) { L->la_rjmv++; continue; }
        }
        o->law = 2;
        if (g_cfg.loc_ret_fix && !(o->flag && A && o->match >= 0 && (unsigned)o->match < A->nops)) {
            o->law = LA_LAW_RETX; /* W439: im Zwischenbild exakt aus Tick N -> Verschiebung gegen die Mitte von B */
            InterlockedIncrement(&lr_retx);
        }
        n++;
    }
    L->la_ret = n > 0u;
    L->la_nret = n;
    InterlockedExchangeAdd(&li_la_rets, (LONG)n);
    InterlockedExchangeAdd(&lr_rjmv, (LONG)L->la_rjmv);
    if ((g_cfg.loc_ret_diag & 4) && (g_cfg.loc_replay_tick[0] || g_cfg.loc_steps[0])) { li_ret_cand_dump(L, A, sp, wt); }
}
long long isw_q[ISW_N], isw_last;
static unsigned isw_nc, isw_ns;
static double isw_sum[ISW_N], isw_mx, isw_mxp[ISW_N];
void isw_end(void)
{
    double t = 0.0, v[ISW_N];
    int k;
    if (!isw_last) { return; }
    for (k = 0; k < ISW_N; k++) { v[k] = (double)isw_q[k] * 1000.0 / (double)ip_qpf.QuadPart; t += v[k]; }
    isw_nc++;
    if (t > 1.0) { isw_ns++; for (k = 0; k < ISW_N; k++) { isw_sum[k] += v[k]; } }
    if (t > isw_mx) { isw_mx = t; memcpy(isw_mxp, v, sizeof v); }
    isw_last = 0;
}
void isw_log(double secs)
{
    HLOG_I("IMLOCK swap: %.1fs swaps=%u >1ms=%u teile_lang gpu_poll=%.1f snap=%.1f gpu_copy=%.1f w_upload=%.1f aim=%.1f smooth=%.1f rest=%.1f "
           "| laengster %.2fms gpu_poll=%.2f snap=%.2f gpu_copy=%.2f w_upload=%.2f aim=%.2f smooth=%.2f rest=%.2f",
           secs, isw_nc, isw_ns, isw_sum[0], isw_sum[1], isw_sum[2], isw_sum[3], isw_sum[4], isw_sum[5], isw_sum[6],
           isw_mx, isw_mxp[0], isw_mxp[1], isw_mxp[2], isw_mxp[3], isw_mxp[4], isw_mxp[5], isw_mxp[6]);
    HLOG_I("IMLOCK snap: %.1fs sh_ref=%u (%.1fms, davon CopyResource %u in %.1fms) unref=%.1fms",
           secs, isw_gr_n, (double)isw_gr_q * 1000.0 / (double)ip_qpf.QuadPart, isw_cp_n, (double)isw_cp_q * 1000.0 / (double)ip_qpf.QuadPart,
           (double)isw_un_q * 1000.0 / (double)ip_qpf.QuadPart);
    isw_cp_q = isw_un_q = isw_gr_q = 0; isw_cp_n = isw_gr_n = 0;
    isw_nc = isw_ns = 0; isw_mx = 0.0; memset(isw_sum, 0, sizeof isw_sum); memset(isw_mxp, 0, sizeof isw_mxp);
}

/* DIAG(W394) loc_hud_diag Bit 1: HUD-Zensus, solange ein anderer VT im Bild ist (vor li_smooth_apply: simulierte Kamera).
 * Je Liste die VT-Lagen in NDC und alle Draws nach der ersten Kopie des Weltziels bzw. in anderen Zielen (2D/HUD) mit
 * ihren 4 Bezugs-Vertices; jede 4. Ausgabe mit Bild beim naechsten Present. Nur Spielzustand, keine Eingaben. */
void li_hud_census(const ip_list_t *L)
{
    static FILE *fz;
    static unsigned nseen, nout;
    loc_smooth_pub_t pb;
    float cam[16];
    double VP[16];
    unsigned cnt = 0, sp = 0, i;
    int j, vis = 0;
    ID3D11RenderTargetView *wt, *rts[16];
    unsigned nrt = 0;
    extern int loc_mouse_mission(void); /* loc_pad.c: eigener VT abgesetzt */
    if (nout >= 80u || !loc_mouse_mission() || !loc_smooth_peek(&pb) || !la_cam_of(L, cam, &cnt, &sp) || cnt < 8u) { return; }
    wt = la_world_rtv(L, &sp);
    for (i = 0; i < 16; i++) { VP[i] = cam[i]; }
    for (j = 0; j < LS_MAXV; j++) {
        double a[4];
        int k;
        if (j == pb.own || !pb.v[j].ok) { continue; }
        for (k = 0; k < 4; k++) { a[k] = pb.v[j].p[0] * VP[k] + pb.v[j].p[1] * VP[4 + k] + pb.v[j].p[2] * VP[8 + k] + VP[12 + k]; }
        if (a[3] > 1e-3 && a[3] < 250000.0 && fabs(a[0] / a[3]) < 1.0 && fabs(a[1] / a[3]) < 1.0) { vis = 1; } /* nah (< ~250 m) */
    }
    if (!vis || (nseen++ % 8u) != 0u) { return; }
    if (!fz) { fz = (FILE *)loc_aim_diag_file("lochud_census.txt"); }
    if (!fz) { return; }
    nout++;
    if ((nout % 4u) == 1u) { extern unsigned g_shot_census; g_shot_census = 1; }
    fprintf(fz, "LIST frame=%u serial=%u nops=%u split=%u shot=%d own=%d gtick=%u cam=", L->frame, L->serial, L->nops, sp,
            (nout % 4u) == 1u, pb.own, pb.gtick);
    for (i = 0; i < 16; i++) { fprintf(fz, "%.6g%s", cam[i], i < 15 ? "," : "\n"); }
    for (j = 0; j < LS_MAXV; j++) {
        double a[4];
        int k;
        if (!pb.v[j].ok) { continue; }
        for (k = 0; k < 4; k++) { a[k] = pb.v[j].p[0] * VP[k] + pb.v[j].p[1] * VP[4 + k] + pb.v[j].p[2] * VP[8 + k] + VP[12 + k]; }
        fprintf(fz, "  VT%d p=%.0f,%.0f,%.0f gier=%.4f ndc=%.4f,%.4f w=%.1f off=%.1f,%.1f,%.1f,%.4f on=%d\n", j, pb.v[j].p[0],
                pb.v[j].p[1], pb.v[j].p[2], pb.v[j].yaw, a[3] > 1e-6 ? a[0] / a[3] : 9.0, a[3] > 1e-6 ? a[1] / a[3] : 9.0, a[3],
                pb.v[j].off[0], pb.v[j].off[1], pb.v[j].off[2], pb.v[j].off[3], pb.v[j].on);
    }
    for (i = 0; i < L->nops; i++) {
        const ip_op_t *o = &L->ops[i];
        unsigned r;
        if (o->kind == IP_COPY) { fprintf(fz, "%u COPY\n", i); continue; }
        if (o->kind != IP_DRAW) { continue; }
        if (o->rtv == wt && i < sp && o->cls) { continue; } /* Welt (3D vor der Kopie) */
        for (r = 0; r < nrt && rts[r] != o->rtv; r++) {}
        if (r == nrt && nrt < 16u) { rts[nrt++] = o->rtv; }
        fprintf(fz, "%u rt=%u%s cls=%u nv=%u tex=%u srv=%p topo=%u vp=%.0f,%.0f,%.0f,%.0f sig=%08X rn=%.4f,%.4f;%.4f,%.4f;%.4f,%.4f;%.4f,%.4f w=%.3g\n",
                i, r, o->rtv == wt ? "W" : "", o->cls, o->nv, o->has_tex, (void *)o->srv, o->topo, o->vp.TopLeftX, o->vp.TopLeftY,
                o->vp.Width, o->vp.Height, o->sig, o->rn[0][0], o->rn[0][1], o->rn[1][0], o->rn[1][1], o->rn[2][0], o->rn[2][1],
                o->rn[3][0], o->rn[3][1], o->rn[0][2]);
    }
    fflush(fz);
}

/* W394 LOC-HUD-VIEW: HUD-Draws mit Weltbezug markieren (Zensus W394 C3, LoC-Hauptsicht 512x512 nach der Weltkopie):
 *  - Zielmarke/Lock-On-Rahmen je VT j: kleine untexturierte Linien-Draws (<= 32 Vertices, ausser dem festen 22er-Kreuz)
 *    mit Mitte in +-0,16 um die simulierte Bildlage a_j (Marke sitzt ~0,04 hoeher), dazu Beschriftungen (texturiert,
 *    6 Vertices) rechts oben daneben. Bewegt sich der Partner-Draw gegen die Vorliste anders als a_j (> 0,012), ist es
 *    ein ruhendes HUD-Element bzw. das Fadenkreuz -> nicht markiert; ohne Bewegung nur Linien mit 4/8/24 Vertices.
 *    W750 (#236): "folgt" nur, wenn a_j sich so weit bewegt hat, dass ein ruhender Zug widerspraeche; ohne Mass gilt die eigene
 *    letzte Messung ueber die Partnerkette, erst ohne jede die Vorgabe (lh_mark_follow/lh_mark_class, KONZEPT Abschnitt 34).
 *  - Kompassband: untexturierter Linien-Draw mit >= 100 Vertices, alle Bezugspunkte bei y -0,65..-0,48, Breite > 1.
 * Fadenkreuz-Draws (law 2) bleiben beim Fadenkreuz. */
/* W653 LOC-OWNVT-HUDNUM: Sicht-Leiste - die kleinen Zahlen/Striche der Sicht-Gier (0/10/20 ...) unten im HUD. Das Spiel
 * zeichnet sie als untexturierten Linienzug (>= 100 Vertices) in einem eigenen Teilfenster des Weltziels nach der Kopie,
 * am simulierten Sicht-Stand der Liste; von Tick zu Tick verschiebt sich der ganze Zug waagerecht um k * Sicht-Schritt
 * (Messung: Testpartner, Sicht drehen, alle 4 Bezuege gleich weit, k ~ 2,8 NDC je rad des Teilfensters). Die Kompass-Leiste
 * (LA_LAW_CMP) folgt dagegen der Gier des VT, nicht der Sicht. Vorher: Vertex-Lerp, solange der Schritt klein war, sonst
 * exakt aus Tick N (20-Hz-Stufen, 24 px je Tick in der Bildfolge), und ohne den Sicht-Vorgriff (W613) - die Zahlen hingen
 * der Welt nach. Jetzt eine Regel wie fuer das Fadenkreuz: Inhalt Tick N (kein Vertex-Lerp ueber wandernde Zahlen), Lage
 * aus der gezeigten Sicht dieses Bilds (ip_la_prep: k * (gezeigt - simuliert B)).
 * Erkennung: k wird aus der Bewegung selbst geeicht (nur Paare mit gleicher Vertexzahl, alle Bezuege gleich weit
 * verschoben, Sicht-Schritt 0,003..0,3 rad, Verhaeltnis innerhalb 25 % der laufenden Eichung); markiert wird erst nach
 * LI_SIG_MIN gleichen Eichungen. W741: markiert wird je Draw nach seiner eigenen Bewegung (heute li_view_scan), nicht mehr jeder
 * Zug mit der Kennung der Eichung; dieselbe Regel fuer das Sicht-Nicken (senkrecht, eigene Eichung). */
#define LI_SIG_MIN 6
/* W743 LOC-HUD-INSTANT: Eichungen je Bewegungsart (0 Gier waagerecht, 1 Nicken senkrecht, 2 Drehung mit der Gier), je bis
 * LH_CAL_N Faktoren mit Kennung (loc_hud_math.h lh_cal_step). Bis W743 EIN Faktor je Achse (li_ax[2]). */
static lh_calset_t li_cal[3];
double li_sig_k, li_sigp_k, li_sigr_k;
int li_sig_n, li_sigp_n, li_sigr_n;
volatile LONG li_sig_lists, li_sig_rep, li_sig_newid; /* W722: li_sig_newid = Sicht-Element unter neuer Kennung erkannt */
volatile LONG li_sigp_lists, li_sigp_rep, li_sig_still; /* W741 */
volatile LONG li_sigr_lists, li_sigr_rep, li_sig_cand; /* W743 */
/* W743: Draw in einem Teilfenster seines Ziels (HUD-Leisten), nicht im ganzen Bild. */
static int li_view_subvp(const ip_op_t *o)
{
    return o->rtl[0] && o->rtl[1] && o->vpg[2] && o->vpg[3] &&
           !(o->vpg[0] == 0 && o->vpg[1] == 0 && o->vpg[2] == o->rtl[0] && o->vpg[3] == o->rtl[1]);
}
/* W743: Kandidat fuer ein Sicht-Element = 2D-Draw (ohne Tiefe) ohne andere Regel, der ueber dem Weltbild liegt: im Weltziel nach
 * der Weltkopie (HUD der Hauptsicht) oder in jedem anderen Ziel ohne Kamera (Karte/Radar, Monitore). Keine Auswahl nach Form,
 * Textur, Vertexzahl oder Teilfenster mehr (bis W743: untexturierter Zug >= 100 Vertices in einem Teilfenster des Weltziels) -
 * ob ein Draw der Sicht folgt, misst allein seine Bewegung. */
static int li_view_cand(const ip_op_t *o, unsigned i, const ID3D11RenderTargetView *wt, unsigned sp)
{
    if (o->kind != IP_DRAW || o->cls || o->law || o->vp.Width <= 0.0f || o->vp.Height <= 0.0f) { return 0; }
    return o->rtv != wt || i > sp;
}
/* W741/W743 R7 Sicht-Elemente (KONZEPT_KAMERA_MODELL Abschnitte 31 und 33): Welche 2D-Draws haengen an der Sicht? Ein Draw folgt
 * der Sicht, wenn ER sich von Tick zu Tick starr so bewegt hat, wie sich die simulierte Sicht gedreht hat - waagerecht um
 * k * Gier-Schritt (Gier-Leiste), senkrecht um k_p * Nick-Schritt (Nick-Leiter) oder gedreht um c * Gier-Schritt um einen
 * festen Punkt (Sicht-Kegel der Karte) -, mit einem bestaetigten Faktor seiner Art (lh_cal_follow). Waagerecht und senkrecht
 * je fuer sich (ein Element darf beiden folgen). Ohne Mass in diesem Tick (Sicht ruht, Ziffern wechseln) gilt die Einstufung
 * seines Partners der Vorliste, ausser die eigene Bewegung widerspricht (lh_view_class). Faktoren und Drehpunkt traegt der Draw
 * (o->hk, o->hky, o->hp), die Matrix bildet ic_view_mat je Wiedergabe. */
static void li_view_scan(ip_list_t *L, const ip_list_t *A)
{
    unsigned sp = 0, i, nx = 0, ny = 0, nr = 0, ncand = 0;
    ID3D11RenderTargetView *wt;
    L->hm_nsig = L->hm_nsigp = L->hm_nsigr = 0;
    if (!L->la_ok) { return; }
    wt = la_world_rtv(L, &sp);
    if (!wt || !sp) { return; }
    for (i = 0; i < L->nops; i++) {
        ip_op_t *o = &L->ops[i];
        const ip_op_t *a = NULL;
        int f[3] = { -1, -1, -1 }, ax, px = 0, py = 0, pr = 0;
        double kk[3] = { 0.0, 0.0, 0.0 }, piv[2] = { 0.0, 0.0 };
        lh_vcls_t c;
        if (!li_view_cand(o, i, wt, sp)) { continue; }
        ncand++;
        if (A && A->la_ok && o->match >= 0 && (unsigned)o->match < A->nops) { a = &A->ops[o->match]; }
        if (a && a->nv == o->nv && a->sig0 == o->sig0) { /* Bezuege vergleichbar: Eichung und Einstufung aus der Bewegung */
            double d[3][4], dc[3], ax4[4], ay4[4], bx4[4], by4[4], th = 0.0, rest = 0.0, xmin = 9.0, xmax = -9.0, ymin = 9.0, ymax = -9.0;
            const double day = la_wrap((double)L->la_s[0] - A->la_s[0]), dap = la_wrap((double)L->la_s[1] - A->la_s[1]);
            const double da[3] = { day, dap, day };
            int q, rot;
            for (q = 0; q < 4; q++) {
                ax4[q] = a->rn[q][0]; ay4[q] = a->rn[q][1]; bx4[q] = o->rn[q][0]; by4[q] = o->rn[q][1];
                d[0][q] = bx4[q] - ax4[q]; d[1][q] = by4[q] - ay4[q];
                xmin = fmin(xmin, d[0][q]); xmax = fmax(xmax, d[0][q]); ymin = fmin(ymin, d[1][q]); ymax = fmax(ymax, d[1][q]);
            }
            /* quer = Ungleichheit der Bezuege in der anderen Achse (starre Verschiebung); eine gleichmaessige Bewegung quer ist die
             * andere Achse (diagonal schauen), kein Gegenbeleg */
            dc[0] = ymax - ymin; dc[1] = xmax - xmin;
            rot = lh_rigid_rot(ax4, ay4, bx4, by4, 0.5 * o->vp.Width, 0.5 * o->vp.Height, &th, piv, &rest);
            for (q = 0; q < 4; q++) { d[2][q] = rot ? th : 0.0; }
            dc[2] = rot ? rest : 1.0; /* nicht starr: kein Mass fuer die Drehung */
            for (ax = 0; ax < 3; ax++) {
                const int rc = lh_cal_step(&li_cal[ax], o->sig0, o->vpg, d[ax], dc[ax], da[ax], LI_SIG_MIN);
                if (rc == 4 && ax == 0) { InterlockedIncrement(&li_sig_newid); }
                f[ax] = lh_cal_follow(&li_cal[ax], o->sig0, o->vpg, d[ax], dc[ax], da[ax], LI_SIG_MIN, &kk[ax]);
                if (rc && (g_cfg.loc_hud_diag & 32) && (g_cfg.loc_replay_tick[0] || g_cfg.loc_steps[0])) { /* DIAG(W743): Messungen der Eichung */
                    static volatile LONG nlog;
                    if (InterlockedIncrement(&nlog) <= 400) {
                        HLOG_I("LOCHUD eichung: art=%d rc=%d ser=%u i=%u nv=%u sig0=%08X vp=%u,%u,%u,%u rt=%s schritt=%.5f winkel=%.5f "
                               "verh=%.4f quer=%.5f folgt=%d k=%.4f", ax, rc, L->serial, i, o->nv, o->sig0, o->vpg[0], o->vpg[1],
                               o->vpg[2], o->vpg[3], o->rtv == wt ? "welt" : "neben", d[ax][0], da[ax],
                               fabs(da[ax]) > 1e-9 ? d[ax][0] / da[ax] : 0.0, dc[ax], f[ax], kk[ax]);
                    }
                }
            }
            if (f[2] == 1 && rot != 1) { f[2] = -1; } /* Drehung ohne bestimmbaren Drehpunkt */
        }
        if (a && a->law == LA_LAW_SIG) { px = a->hk != 0.0f; py = a->hky != 0.0f; }
        if (a && a->law == LA_LAW_SIGR) { pr = 1; }
        c = lh_view_class(f[0], f[1], f[2], px, py, pr);
        if (!c.x && !c.y && !c.r) {
            if (f[0] == 0 || f[1] == 0 || f[2] == 0) { InterlockedIncrement(&li_sig_still); }
            continue;
        }
        if (c.r) { /* Drehung: eigener Faktor/Drehpunkt dieses Ticks, sonst die des Partners */
            o->law = LA_LAW_SIGR;
            o->hk = f[2] == 1 ? (float)kk[2] : a->hk; o->hky = 0.0f;
            o->hp[0] = f[2] == 1 ? (float)piv[0] : a->hp[0]; o->hp[1] = f[2] == 1 ? (float)piv[1] : a->hp[1];
            nr++;
        } else { /* Verschiebung je Achse */
            o->law = LA_LAW_SIG;
            o->hk = !c.x ? 0.0f : f[0] == 1 ? (float)kk[0] : a->hk;
            o->hky = !c.y ? 0.0f : f[1] == 1 ? (float)kk[1] : a->hky;
            o->hp[0] = o->hp[1] = 0.0f;
            nx += c.x; ny += c.y;
        }
        o->flag = 0; /* Inhalt Tick N: kein Vertex-Lerp ueber wandernde Ziffern bzw. einen drehenden Zug */
    }
    L->hm_nsig = nx; L->hm_nsigp = ny; L->hm_nsigr = nr;
    if (nx) { InterlockedIncrement(&li_sig_lists); }
    if (ny) { InterlockedIncrement(&li_sigp_lists); }
    if (nr) { InterlockedIncrement(&li_sigr_lists); }
    InterlockedExchangeAdd(&li_sig_cand, (LONG)ncand);
    li_sig_k = lh_cal_k(&li_cal[0], LI_SIG_MIN, &li_sig_n); /* Zeile LOCHUD sicht (zuletzt genutzte bestaetigte Eichung) */
    li_sigp_k = lh_cal_k(&li_cal[1], LI_SIG_MIN, &li_sigp_n);
    li_sigr_k = lh_cal_k(&li_cal[2], LI_SIG_MIN, &li_sigr_n);
}

/* W743 weltfeste 2D-Elemente der Hauptsicht (R7, KONZEPT_KAMERA_MODELL Abschnitt 33): ein 2D-Draw im Weltziel nach der Weltkopie,
 * im ganzen Bild (kein HUD-Teilfenster), der sich von Tick zu Tick so bewegt wie ein ferner Weltpunkt unter dem Kamera-Schritt
 * der Listen (lh_world_follow), haengt an der Welt - etwa die Querbalken neben dem Fadenkreuz der 2. Generation (folgen Gier
 * und Nicken wie die Welt, nicht dem Fadenkreuz; W743 Messung). Lage im Bild: dieselbe Sicht-Korrektur C wie die Welt, an seiner
 * Mitte (ic_view_mat). Einstufung je Kennung bestaetigt wie eine Eichung (lh_w2d_note): ein Zug ist weltfest, wenn er selbst folgt
 * oder seine Kennung bestaetigt ist und er nicht widerspricht (unabhaengig von der Paarung - die Querbalken der 2. Generation
 * liegen paarweise deckungsgleich). Ein ruhender Zug derselben Kennung widerspricht, sobald die Kamera sich dreht; ruht sie, ist
 * auch die Abbildung D * C die Einheit. Nach den Zielmarken (W394, genauer Weltanker) und vor den Sicht-Skalen. */
volatile LONG li_w2d_lists, li_w2d_rep, li_w2d_held; /* W750: li_w2d_held = Zuege einer bestaetigten Kennung, die ohne Mass im Bild
                                                     * fest bleiben (eigene Messung widersprach bzw. Kennung gemischt) */
static lh_w2d_set_t li_w2d_ids; /* Bestaetigung je Kennung (nur Swap-Thread) */
static void li_w2d_scan(ip_list_t *L, const ip_list_t *A)
{
    unsigned sp = 0, i, n = 0;
    double Ai[16], E[16];
    int have = 0, k, j;
    ID3D11RenderTargetView *wt;
    L->hm_nw2d = 0;
    if (!L->la_ok) { return; }
    wt = la_world_rtv(L, &sp);
    if (!wt || !sp) { return; }
    if (A && A->cam_ok && L->cam_ok && la_m4inv_d(Ai, A->cam_vp)) {
        for (k = 0; k < 4; k++) {
            for (j = 0; j < 4; j++) {
                E[k * 4 + j] = Ai[k * 4] * L->cam_vp[j] + Ai[k * 4 + 1] * L->cam_vp[4 + j] + Ai[k * 4 + 2] * L->cam_vp[8 + j] +
                               Ai[k * 4 + 3] * L->cam_vp[12 + j];
            }
        }
        have = 1;
    }
    for (i = sp + 1u; i < L->nops; i++) {
        ip_op_t *o = &L->ops[i];
        const ip_op_t *a = NULL;
        int f = -1;
        if (o->kind != IP_DRAW || o->cls || o->rtv != wt || li_view_subvp(o)) { continue; }
        if (A && o->match >= 0 && (unsigned)o->match < A->nops) { a = &A->ops[o->match]; }
        if (o->law) { o->w2v = a ? a->w2v : 0; continue; } /* W750: eigene Messung ueber eine andere Regel hinweg tragen (Zielmarke W394) */
        if (have && a && a->nv == o->nv && a->sig0 == o->sig0) {
            double ax[4], ay[4], bx[4], by[4];
            int q;
            for (q = 0; q < 4; q++) { ax[q] = a->rn[q][0]; ay[q] = a->rn[q][1]; bx[q] = o->rn[q][0]; by[q] = o->rn[q][1]; }
            f = lh_world_follow(ax, ay, bx, by, E);
        }
        { /* Bestaetigung je Kennung (lh_w2d_note), Entscheidung je Zug aus eigener Messung, sonst eigener letzter Messung, sonst
           * der Kennung (lh_w2d_class, W750) */
            const int conf = lh_w2d_note(&li_w2d_ids, o->sig, o->vpg, f, LI_SIG_MIN); /* Kennung mit Vertexzahl: feste Form */
            const int own = a ? a->w2v : 0;
            o->w2v = (unsigned char)lh_w2d_own(f, own);
            if (!lh_w2d_class(f, own, conf)) {
                if (f == -1 && conf) { InterlockedIncrement(&li_w2d_held); } /* W750: ohne Mass, eigene Messung bzw. gemischte Kennung haelt ihn fest */
                continue;
            }
        }
        o->law = LA_LAW_W2D;
        o->flag = 0; /* Inhalt Tick N */
        n++;
    }
    L->hm_nw2d = n;
    if (n) { InterlockedIncrement(&li_w2d_lists); }
}

/* W394 Zielmarken je VT und Radar-Karte (Weltbezug bzw. Gier des VT). */
static void li_hud_marks(ip_list_t *L, const ip_list_t *A)
{
    unsigned sp = 0, i, n = 0;
    int j;
    ID3D11RenderTargetView *wt;
    if (!L->hm_ok && !L->hm_gok) { return; }
    wt = la_world_rtv(L, &sp);
    if (!wt || !sp) { return; }
    for (j = 0; j < LS_MAXV; j++) {
        if (L->hm_c[j][3] > 0.0 && L->hm_c[j][3] < 100000.0 && fabs(L->hm_a[j][0]) < 0.9 && fabs(L->hm_a[j][1]) < 0.9) {
            InterlockedIncrement(&li_hm_near);
            break;
        }
    }
    if (L->hm_gok) { /* Radar (Kopf oben, Zensus C3): eigenes quadratisches Ziel <= 512 mit Karte (texturiert, >= 300 Vertices)
                       * und >= 8 kleinen untexturierten Linienzuegen (Ring, Marken) - die Lock-On-Kamera hat keine solchen */
        ID3D11RenderTargetView *rt = NULL, *cand[4];
        unsigned nc = 0, nr = 0, k2, nls;
        for (i = 0; i < L->nops; i++) {
            const ip_op_t *o = &L->ops[i];
            if (o->kind == IP_DRAW && o->cls && o->has_tex && o->nv >= 300u && o->rtv && o->rtv != wt && o->rtv != g_rtv &&
                o->vp.Width == o->vp.Height && o->vp.Width <= 512.0f) {
                for (k2 = 0; k2 < nc && cand[k2] != o->rtv; k2++) {}
                if (k2 == nc && nc < 4u) { cand[nc++] = o->rtv; }
            }
        }
        for (k2 = 0; k2 < nc && !rt; k2++) {
            for (i = 0, nls = 0; i < L->nops; i++) {
                const ip_op_t *o = &L->ops[i];
                if (o->kind == IP_DRAW && o->rtv == cand[k2] && !o->has_tex && o->topo == 3u && o->nv <= 16u) { nls++; }
            }
            if (nls >= 8u) { rt = cand[k2]; }
        }
        for (i = 0; rt && i < L->nops; i++) {
            ip_op_t *o = &L->ops[i];
            if (o->kind != IP_DRAW || !o->cls || o->rtv != rt || o->law) { continue; }
            if (A && A->hm_gok && o->has_tex && o->nv >= 300u && o->match >= 0 && (unsigned)o->match < A->nops) {
                /* Eichung: Drehung der Weltachse x im Clip (Karte) gegen die eigene Gier */
                const ip_op_t *a = &A->ops[o->match];
                double dg = la_wrap((double)L->hm_gier - A->hm_gier);
                double th = la_wrap(atan2(o->mvp[1], o->mvp[0]) - atan2(a->mvp[1], a->mvp[0]));
                if (fabs(dg) > 0.003 && fabs(dg) < 0.2 && fabs(fabs(th / dg) - 1.0) < 0.2) {
                    double sg = th / dg > 0.0 ? 1.0 : -1.0;
                    if (li_rad_n > 0 && sg != li_rad_k) { li_rad_n = 0; }
                    li_rad_k = sg;
                    if (li_rad_n < 1000) { li_rad_n++; }
                }
            }
            o->law = LA_LAW_RAD;
            nr++;
        }
        L->hm_nrad = nr;
        if (nr) { InterlockedIncrement(&li_hm_rad); }
    }
    for (i = sp + 1u; i < L->nops; i++) {
        ip_op_t *o = &L->ops[i];
        double cx, cy;
        int best = -1;
        const ip_op_t *pa;
        if (o->kind != IP_DRAW || o->cls || o->rtv != wt || o->law) { continue; }
        pa = (A && o->match >= 0 && (unsigned)o->match < A->nops) ? &A->ops[o->match] : NULL;
        o->hmo = pa ? pa->hmo : 0u; /* W750: eigene letzte Marken-Messung ueber Pausen tragen, auch ohne Gegner in der Naehe */
        if (!L->hm_ok || o->nv > 32u || o->nv == 22u) { continue; } /* Kompassband (>= 100 Vertices) danach, li_hud_compass */
        cx = (o->rn[0][0] + o->rn[1][0] + o->rn[2][0] + o->rn[3][0]) * 0.25;
        cy = (o->rn[0][1] + o->rn[1][1] + o->rn[2][1] + o->rn[3][1]) * 0.25;
        for (j = 0; j < LS_MAXV && best < 0; j++) {
            double ax = L->hm_a[j][0], ay = L->hm_a[j][1];
            if (L->hm_c[j][3] <= 0.0 || fabs(ax) > 1.3 || fabs(ay) > 1.3) { continue; }
            if (!o->has_tex) {
                if (fabs(cx - ax) < 0.16 && fabs(cy - ay - 0.04) < 0.16) { best = j; }
            } else if (o->nv == 6u && cx - ax > 0.05 && cx - ax < 0.5 && cy - ay > -0.05 && cy - ay < 0.25) {
                best = j;
            }
        }
        if (best < 0) { continue; }
        InterlockedIncrement(&li_hm_cand);
        { /* W750: Marke nur nach eigener Messung (lh_mark_follow), ohne Mass nach der eigenen letzten, erst ohne jede nach der
           * Vorgabe von W394 (in Ruhe nur untexturierte Linien mit 4/8/24 Vertices, Lock-On-Rahmen) - lh_mark_class */
            int m = -1, mk; /* -1 kein Mass, 0 widerspricht, 1 folgt */
            if (pa && A->hm_ok && A->hm_c[best][3] > 0.0) {
                const double ax0 = (pa->rn[0][0] + pa->rn[1][0] + pa->rn[2][0] + pa->rn[3][0]) * 0.25;
                const double ay0 = (pa->rn[0][1] + pa->rn[1][1] + pa->rn[2][1] + pa->rn[3][1]) * 0.25;
                m = lh_mark_follow(cx - ax0, cy - ay0, L->hm_a[best][0] - A->hm_a[best][0], L->hm_a[best][1] - A->hm_a[best][1]);
            }
            mk = lh_mark_class(m, best, o->hmo, !o->has_tex && (o->nv == 4u || o->nv == 8u || o->nv == 24u));
            o->hmo = (unsigned char)lh_mark_own(m, best, o->hmo);
            if (!mk) {
                InterlockedIncrement(m == 0 ? &li_hm_rej_mv : &li_hm_rej_st); /* verworfen: Bewegung widerspricht / ohne Mass */
                continue;
            }
        }
        o->law = (unsigned char)(3 + best);
        L->hm_vt |= 1u << best;
        n++;
    }
    L->hm_n = n;
    if (n) { InterlockedIncrement(&li_hm_lists); InterlockedExchangeAdd(&li_hm_draws, (LONG)n); }
}

/* W394 Kompassband: untexturierter Linien-Draw mit >= 100 Vertices, alle Bezugspunkte bei y -0,65..-0,48, Breite > 1 - folgt
 * der Gier des VT, nicht der Sicht (W653). Nach den Sicht-Elementen: ein Zug, der der Sicht folgt, ist kein Kompassband. */
static void li_hud_compass(ip_list_t *L, const ip_list_t *A)
{
    unsigned sp = 0, i, ncmp = 0;
    ID3D11RenderTargetView *wt;
    L->hm_ncmp = 0;
    if (!L->hm_ok && !L->hm_gok) { return; }
    wt = la_world_rtv(L, &sp);
    if (!wt || !sp) { return; }
    for (i = sp + 1u; i < L->nops; i++) {
        ip_op_t *o = &L->ops[i];
        double ymin = 9.0, ymax = -9.0, xmin = 9.0, xmax = -9.0;
        int q;
        if (o->kind != IP_DRAW || o->cls || o->rtv != wt || o->law || o->has_tex || o->nv < 100u) { continue; }
        for (q = 0; q < 4; q++) {
            if (o->rn[q][0] < xmin) { xmin = o->rn[q][0]; } if (o->rn[q][0] > xmax) { xmax = o->rn[q][0]; }
            if (o->rn[q][1] < ymin) { ymin = o->rn[q][1]; } if (o->rn[q][1] > ymax) { ymax = o->rn[q][1]; }
        }
        if (!(ymin > -0.65 && ymax < -0.48 && xmax - xmin > 1.0)) { continue; }
        o->law = LA_LAW_CMP;
        ncmp++;
        if (A && A->hm_gok && L->hm_gok && o->match >= 0 && (unsigned)o->match < A->nops) { /* Eichung NDC je rad */
            double dg = la_wrap((double)L->hm_gier - A->hm_gier), dx = o->rn[0][0] - A->ops[o->match].rn[0][0];
            if (fabs(dg) > 0.003 && fabs(dg) < 0.2 && fabs(dx / dg - li_cmp_k) < 0.25) { li_cmp_k += 0.05 * (dx / dg - li_cmp_k); }
        }
    }
    L->hm_ncmp = ncmp;
    if (ncmp) { InterlockedIncrement(&li_hm_cmp); }
}

/* Reihenfolge = Vorrang (W743): Marken mit Weltbezug (genau, ueber die Sicht-Korrektur C), dann die Sicht-Elemente aus ihrer
 * eigenen Bewegung, dann das Kompassband (Gier des VT). Fadenkreuz-Draws (law 2) hat li_aim_reticle schon vorher markiert. */
void li_hud_mark(ip_list_t *L, const ip_list_t *A)
{
    li_hud_marks(L, A);
    li_w2d_scan(L, A);
    li_view_scan(L, A);
    li_hud_compass(L, A);
}
