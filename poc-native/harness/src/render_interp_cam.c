/* render_interp_cam.c - W617/W618 Kamera-Modell fuer Zwischenbilder (SB + LoC), docs/KONZEPT_KAMERA_MODELL.md §4.
 *
 * Je Liste (Tick) EINE Weltkamera VP (am Swap, ic_cam_attach): haeufigste mvp der 3D-Draws im Weltziel (LoC W376: vor der
 * ersten Kopie des Weltziels; SB: Ziel mit den meisten 3D-Draws ausser dem Backbuffer). Welt-Draws (o->law 1) sind
 * Draws mit Weltbezug: mvp * VP^-1 affin (Objekt in der Welt) oder Himmel (Spalten x, y, w = Kamera, eigene Tiefe; R3).
 * Je Wiedergabe EINE angezeigte Kamera K = lerp(VP_N-1, VP_N, t) (bei kleinen Winkeln gleichwertig zu Auge-lerp/
 * Orientierung-slerp), dazu in LoC die Sicht-Korrektur C = VP^-1 G VP aus derselben Bildzeit (ip_la_prep). Damit:
 *  R1 Objekt-Lerp (plausibler Partner): Lage = lerp(W_N-1, W_N, t) * K, W = mvp * VP^-1 der eigenen Liste. Der Clip-Lerp
 *     des Interp-VS ist linear -> Matrix N = mvp_N * D, Matrix N-1 = mvp_N-1 * E mit D = VP_N^-1 K, E = VP_N-1^-1 K.
 *     Ruhende Welt: genau die bisherige Lage; bewegte Objekte ohne Kamera-Anteil im Objektweg.
 *  R2 im Weltraum halten (kein bzw. verworfener Partner, neue Vertices, exakter Durchgang): mvp_N * D = W_N * K.
 *     Bewegte Objekte ohne Partner stehen einen Tick in der Tick-N-Pose (Nutzerentscheid 29.11.), springen aber nie mit
 *     der Kamera. Unveraenderte Draws (STATIC: mvp und Vertices gleich, am Auge fest) bleiben wie sie sind; ebenso
 *     gehaltene Draws, die in ihrer Kamera ruhen (W628 kfix, icm_cam_rest: eigener VT beim Fahren) - R2 haelt, wo ein Draw ruht.
 *     Ebenso Draws, die die Liste im Augen-Rahmen zeichnet (W645 eye: eigener VT, von der Vorhersage-Kamera W390 ausgenommen):
 *     gelerpt und gehalten im Kameraraum - im Weltraum der Liste waeren sie um den Vorhersage-Versatz verschoben.
 *  R3 Himmel (Spalten x, y, w = Kamera, eigene Tiefe; LoC: Weltebene in Hoehe sky_h): mvp = VP_N * Q -> K * Q (W659,
 *     icm_sky_mat): Lage genau mit K auch beim Fahren, Tiefe mit der eigenen Abbildung.
 * Rueckfall (§4.5): Kamera einer der beiden Listen fehlt, anderes Weltziel oder unplausibel (|VP_N^-1 VP_N-1 - I| >= 1,
 * Schnitt) -> Welt-Draws wie im Tick-Bild (exakt, kein Lerp). Foto, Pause, VR und Diagnosebild: Modell aus.
 * Draws ohne Weltbezug (Cockpit, HUD, 2D, P2 ohne Kamera in der Matrix) laufen unveraendert ueber ihre Paarung. */
#include "render_interp_int.h"
#include "render_interp_cam.h"

LONGLONG ip_lat_frame; /* Latenz der letzten Paar-Wahl (ip_pair_at): Bildzeit = Zustandszeit(t) + diese Latenz */
LONGLONG ip_due_frame; /* Faelligkeit der letzten Paar-Wahl (Bildzeit gehaltener Bilder) */

/* Himmel (W412/W435): Spalten x, y, w gleich der Kamera, eigene Tiefe (Regel icm_same_view) */
int wl_same_view(const float mvp[16], const double VP[16])
{
    return icm_same_view(mvp, VP);
}

/* Weltziel und Ende der Welt-Ops (split). LoC: la_world_rtv. SB: kein Kopier-Op -> Ziel mit den meisten 3D-Draws
 * (>= 32), nie der Backbuffer (Cockpit mit eigener Projektion). */
static ID3D11RenderTargetView *ic_world_rtv(const ip_list_t *L, unsigned *split)
{
    enum { NT = 8 };
    ID3D11RenderTargetView *tg[NT];
    unsigned cnt[NT], nt = 0, i, k, best = 0;
    if (g_sba_loc) { return la_world_rtv(L, split); }
    for (i = 0; i < L->nops; i++) {
        const ip_op_t *o = &L->ops[i];
        if (o->kind != IP_DRAW || !o->cls || o->nv < 3u || !o->rtv || o->rtv == g_rtv) { continue; }
        for (k = 0; k < nt && tg[k] != o->rtv; k++) {}
        if (k == nt) { if (nt == NT) { continue; } tg[nt] = o->rtv; cnt[nt] = 0; nt++; }
        cnt[k]++;
    }
    for (k = 1; k < nt; k++) { if (cnt[k] > cnt[best]) { best = k; } }
    *split = L->nops;
    return (nt && cnt[best] >= 32u) ? tg[best] : NULL;
}

/* ---------- W674 Glitch-Radar: Draw-Arten je Zwischenbild und das Ergebnis der greifenden Regel ----------
 * Art (ic_kind, Reihenfolge = Vorrang): Monitor-Korn/Stoerung (nolerp, R9), Bloom (R6), HUD/2D (R7), Himmel (R3), Effekt
 * (Partikel/Muendungsfeuer/Explosionen im Weltziel, fxk), eigener VT (Augen-Rahmen/am Auge fest/Klasse 2), anderer VT (Klasse 4),
 * Welt (uebrige Welt-Draws: statisch und bewegt), Schattenpass (R5), Neben-Kamera (R8, z. B. Lock-On-Monitor), 3D im Weltziel
 * ohne Weltbezug ("ohne passende Regel"), Cockpit (3D im Backbuffer, R9), sonst (3D in Zielen ohne Kamera).
 * Ergebnis (ic_radar_note): Objekt-Lerp, in der Welt gehalten (R2), im Kameraraum gehalten (kfix/Augen-Rahmen), unveraendert
 * (STATIC), wie im Tick-Bild (keine Abbildung: fuer Welt-Arten = "auf Tick gehalten"), Rueckfall (Schnitt/Kamera fehlt), dazu
 * Sprung (gehalten, Partner bewegt sich in der Welt, o->jmp). Zeile INTERP radar je 600 Listen, Grenzen in cam_check.py. */
enum { IK_WELT, IK_VT, IK_EIGEN, IK_HIMMEL, IK_FX, IK_SCHATTEN, IK_NEBEN, IK_OHNE, IK_COCKPIT, IK_HUD, IK_MONFX, IK_BLOOM, IK_SONST,
       IK_N };
enum { IO_LERP, IO_HALT_W, IO_HALT_K, IO_STATIC, IO_TICK, IO_RUECK, IO_SPRUNG, IO_AUGE, IO_N }; /* SPRUNG/AUGE: Zusatzmerkmale */
static volatile LONG ic_eye_ln; /* W675: Detailzeilen INTERP auge im laufenden Block */
static const char *const ic_kind_name[IK_N] = { "welt", "vt", "eigen", "himmel", "effekt", "schatten", "neben", "ohne_regel",
                                                "cockpit", "hud2d", "monfx", "bloom", "sonst" };
static volatile LONG ic_rd[IK_N][IO_N], ic_rd_frames, ic_rd_nopair; /* Summen je Block (InterlockedExchangeAdd) */
/* W764 (nur Zaehler): P2-Draws mit Bezug ueber p2m in Zwischenbildern nach Abstand zum Auge (Klasse 0..3: < 3 m, < 10 m, < 30 m,
 * sonst; 4 = Nebenziel), je Klasse Anzahl, Summe des Wegs gegen das Tick-Bild (0,01 px, je Draw hoechstens 1000 px) und Draws mit
 * einem Bezug hinter dem Auge der Zwischenbild-Kamera - nur Draws mit einem im Tick-Bild sichtbaren Bezug (Weg nur ueber diese) */
#define IC_P2B 5
static volatile LONG ic_p2r_n[IC_P2B], ic_p2r_eye[IC_P2B];
static volatile LONG64 ic_p2r_sum[IC_P2B];

/* ---------- je Wiedergabe: Zustand und Zaehler ---------- */
typedef struct {
    int real;                    /* W674: echtes Zwischenbild (0 < t < 1, nicht Foto/Pause/VR/Diagnose) mit gueltigem Paar */
    unsigned rd[IK_N][IO_N];     /* W674: Glitch-Radar dieser Wiedergabe (eigener Thread), am naechsten ic_prep abgegeben */
    unsigned rd_kf, rd_eye, rd_xr2, rd_r1, rd_r2; /* W674: Zaehler der Zeilen INTERP cam/cam2, eine Zaehlstelle */
    int on, fb, con;             /* echtes Zwischenbild; Welt: Rueckfall; Sicht-Korrektur C gesetzt */
    int kon;                     /* W645: K gueltig (Modell an, kein Rueckfall) */
    double K[16];                /* W645: angezeigte Weltkamera K = lerp(VP_N-1, VP_N, t) */
    double D[16], E[16];         /* Weltkamera (law 1); W656: double, gerundet wird erst die Zeichenmatrix (icm_draw_mat) */
    double C[16];                /* W656: Sicht-Korrektur C (W376/W613, ip_la_prep) in double, gueltig mit con */
    double vd[2];                /* W743: gezeigte - simulierte Sicht (Gier, Nicken; rad) dieser Wiedergabe fuer die Sicht-Elemente */
    int xon[IC_NX], xfb[IC_NX];  /* W621 R5/R8 Nebenkamera k: Modell an / Rueckfall (Schnitt) */
    double xD[IC_NX][16], xE[IC_NX][16];
    unsigned p2n[IC_P2B], p2eye[IC_P2B]; /* W764: P2-Draws mit Bezug ueber p2m dieser Wiedergabe (Klassen wie ic_p2r_n) */
    double p2sum[IC_P2B];
} ic_rep_t;
static ic_rep_t ic_rep[2]; /* 0 = Spiel-Thread, 1 = Render-Thread (Deferred) */
volatile LONG ic_st_rep, ic_st_fb; /* Wiedergaben, davon Rueckfall */
static volatile LONG ic_st_r1, ic_st_r2; /* Draws R1, R2/R3 (Zaehlstelle ic_radar_note) */
volatile LONG ic_st_fbw[4]; /* W643: Rueckfall-Grund 0 Kamera der Vorliste fehlt, 1 anderes Weltziel, 2 unplausibel, 3 Abbildung */
static volatile LONG ic_st_x, ic_st_xr2; /* W621: Wiedergaben mit Nebenkamera, darin gehaltene Draws (R2 im Lichtraum) */
volatile LONG ic_st_tgr, ic_st_tgm; /* W623: Schatten-Empfaenger mit Schattenmatrix aus L_N (je Tick-Paar) / davon bewegt */
volatile LONG ic_st_shhold, ic_st_tgh; /* W654: Werfer der Schattenziele aus Tick N (Vertexdaten neu) / Empfaenger dieser Karten (T_N) */
volatile LONG ic_st_rawhold; /* W623: Welt-Draws mit neuen Vertices an anderen Weltpunkten -> gehalten statt Vertex-Lerp */
static volatile LONG ic_st_kfix; /* W628: gehaltene Draws am Auge fest -> im Kameraraum gehalten */
static volatile LONG ic_st_eye; /* W645: Draws im Augen-Rahmen (eigener VT ohne Vorhersage-Kamera) -> im Kameraraum */
volatile LONG ic_st_prest[2], ic_st_prej, ic_st_prh[6]; /* W653: Paare ueber den ruhenden Bezugsraum (ip_match) */
volatile LONG ic_st_eyel; /* W721: gelerpte Draws, deren R1-Bahn die Augenebene kreuzte -> im Kameraraum gelerpt (ip_match) */

/* W674: Zaehler einer Wiedergabe abgeben (im Thread der Wiedergabe, vor der naechsten). */
static void ic_radar_flush(ic_rep_t *R)
{
    unsigned k, j;
    for (k = 0; k < IK_N; k++) {
        for (j = 0; j < IO_N; j++) {
            if (R->rd[k][j]) { InterlockedExchangeAdd(&ic_rd[k][j], (LONG)R->rd[k][j]); R->rd[k][j] = 0; }
        }
    }
    if (R->rd_kf) { InterlockedExchangeAdd(&ic_st_kfix, (LONG)R->rd_kf); }
    if (R->rd_eye) { InterlockedExchangeAdd(&ic_st_eye, (LONG)R->rd_eye); }
    if (R->rd_xr2) { InterlockedExchangeAdd(&ic_st_xr2, (LONG)R->rd_xr2); }
    if (R->rd_r1) { InterlockedExchangeAdd(&ic_st_r1, (LONG)R->rd_r1); }
    if (R->rd_r2) { InterlockedExchangeAdd(&ic_st_r2, (LONG)R->rd_r2); }
    R->rd_kf = R->rd_eye = R->rd_xr2 = R->rd_r1 = R->rd_r2 = 0;
    for (k = 0; k < IC_P2B; k++) { /* W764 */
        if (!R->p2n[k]) { continue; }
        InterlockedExchangeAdd(&ic_p2r_n[k], (LONG)R->p2n[k]);
        InterlockedExchangeAdd(&ic_p2r_eye[k], (LONG)R->p2eye[k]);
        InterlockedExchangeAdd64(&ic_p2r_sum[k], (LONG64)(R->p2sum[k] * 100.0));
        R->p2n[k] = R->p2eye[k] = 0; R->p2sum[k] = 0.0;
    }
}

/* Zeile INTERP cam je 600 Listen (nur Zaehler): Listen mit Weltkamera, Welt-Draws und Himmel je Liste, Wiedergaben mit
 * Kamera-Modell, davon Rueckfall, Draws je Wiedergabe nach Regel R1 bzw. R2/R3. */
static void ic_radar_log(void);
/* W693: Rang der Weltkamera je Liste (verschiedene Objekt-Matrizen vor dem ersten Kamera-Draw; Zeile INTERP cam5). Bis W693
 * zaehlte nur eine Tabelle der ersten 64 - ab Rang 64 fehlte die Kamera (gemessen bis 55). Nur Zaehler, Spiel-Thread am Swap. */
static unsigned ic_rank_max, ic_rank_n64, ic_cam_sky, ic_cam_dif; /* W693: dazu Listen mit Kamera nach der Himmel-Regel, davon mit anderer Wahl als Regel 1 */
/* W764: P2-Draws im Weltziel (Spiel-Thread am Swap): gesamt, mit Projektion, davon Welt-Draws (icm_p2_rel), dazu die ersten
 * abgelehnten mit ihrer Spalte w von p2m * VP^-1 (Zeile INTERP p2welt764 je 600 Listen, Detailzeilen hoechstens 8 je Lauf). */
static unsigned ic_p2_n, ic_p2_m, ic_p2_w, ic_p2_ln;
/* W769 SB-FX-WORLD: Bezug ueber p2m gilt auch mit W429 (SB interp_p2hom). Bis W769 war er dort aus, weil der Zwischenbild-VS den
 * geteilten Strom an c.w = 1 erkannte und eine Kamera-Abbildung in der Zeichenmatrix dazu nicht passte; jetzt traegt jeder Draw das
 * Merkmal "Strom geteilt" selbst (ip_op_t.sdiv, b1 ip_sdiv), der homogene Lerp mit echter w bleibt (icm_ip_hlerp). */
static void ic_p2_note(const ip_op_t *o, const double VPi[16], int welt)
{
    ic_p2_n++;
    if (!o->p2mv) { return; }
    ic_p2_m++;
    if (welt) {
        static unsigned s_wl;
        ic_p2_w++;
        if (g_cfg.interp_diag >= 1 && s_wl < 60u && o->nv <= 24u && sb_pf_active()) { /* DIAG(W764) interp_diag: Bezuege in Bildfolgen */
            s_wl++;
            HLOG_I("INTERP p2welt764 welt: n=%u fxk=%u pref0=%.1f,%.1f,%.4f,%.4f ndc=%.2f,%.2f|%.2f,%.2f|%.2f,%.2f|%.2f,%.2f w=%.3f,%.3f,%.3f,%.3f",
                   o->nv, o->fxk, o->pref[0][0], o->pref[0][1], o->pref[0][2], o->pref[0][3], o->rn[0][0], o->rn[0][1], o->rn[1][0],
                   o->rn[1][1], o->rn[2][0], o->rn[2][1], o->rn[3][0], o->rn[3][1], o->rn[0][2], o->rn[1][2], o->rn[2][2], o->rn[3][2]);
        }
        return;
    }
    if (ic_p2_ln < 8u) {
        double c3[4];
        int k, j;
        for (k = 0; k < 4; k++) {
            c3[k] = 0.0;
            for (j = 0; j < 4; j++) { c3[k] += (double)o->p2m[k * 4 + j] * VPi[j * 4 + 3]; }
        }
        ic_p2_ln++;
        HLOG_I("INTERP p2welt764 abgelehnt: n=%u tex=%u spalte_w=%.4g,%.4g,%.4g,%.4g", o->nv, o->has_tex, c3[0], c3[1], c3[2], c3[3]);
    }
}
static void ic_cam_log(const ip_list_t *L)
{
    static unsigned n, nok, nw, nsk, nx, nsh, nwt;
    unsigned x;
    n++;
    if (L->cam_wt) { nwt++; } /* W693: Listen mit Weltziel (davon ohne Kamera: cam5) */
    if (L->cam_ok) { nok++; nw += L->cam_nw; nsk += L->la_nsk; }
    nx += L->cam_nx;
    for (x = 0; x < L->cam_nx; x++) { nsh += L->cam_xsh[x]; }
    if (n < 600u) { return; }
    {
        LONG rep = InterlockedExchange(&ic_st_rep, 0), fb = InterlockedExchange(&ic_st_fb, 0);
        LONG r1 = InterlockedExchange(&ic_st_r1, 0), r2 = InterlockedExchange(&ic_st_r2, 0);
        LONG rk = rep - fb > 0 ? rep - fb : 1, xw = InterlockedExchange(&ic_st_x, 0), xr2 = InterlockedExchange(&ic_st_xr2, 0);
        LONG rh = InterlockedExchange(&ic_st_rawhold, 0), tgr = InterlockedExchange(&ic_st_tgr, 0), tgm = InterlockedExchange(&ic_st_tgm, 0);
        LONG kf = InterlockedExchange(&ic_st_kfix, 0), ey = InterlockedExchange(&ic_st_eye, 0);
        LONG shh = InterlockedExchange(&ic_st_shhold, 0), tgh = InterlockedExchange(&ic_st_tgh, 0);
        HLOG_I("INTERP cam: listen=%u kamera=%u welt/liste=%.1f himmel/liste=%.2f wiedergaben=%ld rueckfall=%ld r1/bild=%.1f r2/bild=%.1f "
               "neue_vertices_gehalten=%ld am_auge_fest/bild=%.2f augen_rahmen/bild=%.2f", n, nok, nok ? (double)nw / nok : 0.0,
               nok ? (double)nsk / nok : 0.0, (long)rep, (long)fb, (double)r1 / rk, (double)r2 / rk, (long)rh, (double)kf / rk,
               (double)ey / rk);
        HLOG_I("INTERP cam2: nebenkameras/liste=%.2f schattenziele/liste=%.2f wiedergaben=%ld gehalten/bild=%.1f schatten-empfaenger=%ld "
               "bewegt=%ld (W621 R5/R8, W623 Lichtkamera L_N) werfer_tick_n=%ld empfaenger_t_n=%ld (W654)", n ? (double)nx / n : 0.0,
               n ? (double)nsh / n : 0.0, (long)xw, xw ? (double)xr2 / xw : 0.0, (long)tgr, (long)tgm, (long)shh, (long)tgh);
        HLOG_I("INTERP clerp: fenster_tick_n=%ld (W772: Register sprang, Belegung nicht gleich -> ganzes Konstanten-Fenster aus Tick N)",
               (long)InterlockedExchange(&ia_st_whold, 0));
        { /* W653: Partner-Paare, die der Bildweg (NDC) verwarf, nach dem Weg im ruhenden Bezugsraum (eigene Zeile) */
            LONG pw = InterlockedExchange(&ic_st_prest[0], 0), pk = InterlockedExchange(&ic_st_prest[1], 0);
            LONG pj = InterlockedExchange(&ic_st_prej, 0), h[6];
            int b;
            for (b = 0; b < 6; b++) { h[b] = InterlockedExchange(&ic_st_prh[b], 0); }
            if (pw + pk + pj) {
                HLOG_I("INTERP cam4: paar_ruhend=%ld (welt=%ld kamera=%ld) abgelehnt=%ld | weg <0.05/0.1/0.2/0.4/0.8/sonst=%ld/%ld/%ld/%ld/%ld/%ld",
                       (long)(pw + pk), (long)pw, (long)pk, (long)pj, (long)h[0], (long)h[1], (long)h[2], (long)h[3], (long)h[4],
                       (long)h[5]);
            }
        }
        if (fb) { /* W643: Gruende (eigene Zeile, INTERP cam bleibt unveraendert) */
            LONG w0 = InterlockedExchange(&ic_st_fbw[0], 0), w1 = InterlockedExchange(&ic_st_fbw[1], 0);
            LONG w2 = InterlockedExchange(&ic_st_fbw[2], 0), w3 = InterlockedExchange(&ic_st_fbw[3], 0);
            HLOG_I("INTERP cam3: rueckfall=%ld ohne_vorkamera=%ld weltziel=%ld unplausibel=%ld abbildung=%ld", (long)fb, (long)w0,
                   (long)w1, (long)w2, (long)w3);
        }
        /* W693 (#202): Rang der Weltkamera (verschiedene Objekt-Matrizen vor dem ersten Kamera-Draw), Listen ab Rang 64
         * (bis W693 ohne Kamera), Listen mit Kamera nach der Himmel-Regel (Gelaende als ein Netz; davon mit anderer Wahl als
         * Regel 1) und Listen mit Weltziel ohne Kamera */
        HLOG_I("INTERP cam5: kamera_rang max=%u listen_rang>=64=%u kamera_gelaende_himmel=%u (anders_als_regel1=%u) "
               "weltziel_ohne_kamera=%u", ic_rank_max, ic_rank_n64, ic_cam_sky, ic_cam_dif, nwt - nok);
        ic_rank_max = ic_rank_n64 = ic_cam_sky = ic_cam_dif = 0;
        if (ic_p2_n) { /* W764: P2 im Weltziel mit belegter Weltlage (eigene Zeile, nur wenn es welche gibt) */
            LONG pr[4];
            int b;
            for (b = 0; b < 4; b++) { pr[b] = InterlockedExchange(&ic_st_p2rest[b], 0); }
            HLOG_I("INTERP p2welt764: p2_im_weltziel=%u mit_projektion=%u welt=%u regel=%s (je %u Listen) | gehalten_mit_partner "
                   "deutlich_ruhig_welt=%ld deutlich_ruhig_kamera=%ld kameraraum_w628=%ld kameraraum_w675=%ld", ic_p2_n, ic_p2_m, ic_p2_w,
                   sb_ip_hlerp() ? "w764_sb" : "w764", n, (long)pr[0], (long)pr[1], (long)pr[2], (long)pr[3]);
            ic_p2_n = ic_p2_m = ic_p2_w = 0;
        }
        { /* W721: R1-Bahn kreuzte die Augenebene (icm_lerp_reveals) -> im Kameraraum gelerpt, Draws je 600 Listen (eigene Zeile) */
            LONG el = InterlockedExchange(&ic_st_eyel, 0);
            if (el) { HLOG_I("INTERP cam7: r1_augenebene_kameraraum=%ld (W721, Draws je %u Listen)", (long)el, n); }
        }
        { /* W744: Vertex-Lerp neuer Eingangsdaten - alle Vertices auf denselben Weltpunkt geprueft (eigene Zeile) */
            LONG rc = InterlockedExchange(&ic_st_rawfull[0], 0), rg = InterlockedExchange(&ic_st_rawfull[1], 0);
            LONG rv = InterlockedExchange(&ic_st_rawfull[2], 0);
            LONG64 rq = InterlockedExchange64(&ic_st_rawfull_q, 0);
            if (rc) {
                HLOG_I("INTERP cam8: neue_vertices_alle_geprueft=%ld gehalten=%ld vertices=%ld zeit=%.3f ms (je Liste %.4f ms, W744, je %u Listen)",
                       (long)rc, (long)rg, (long)rv, (double)rq * 1000.0 / (double)ip_qpf.QuadPart,
                       (double)rq * 1000.0 / (double)ip_qpf.QuadPart / n, n);
            }
        }
        ic_radar_log(); /* W674 Glitch-Radar */
    }
    n = nok = nw = nsk = nx = nsh = nwt = 0;
}


static const void *ic_tk(const ip_op_t *o) { return o->rtv ? (const void *)o->rtv : (const void *)o->dsv; }
/* Kamera der 3D-Draws (mind. 3 Vertices) mit Ziel key unter den Ops [0, end) - eine Auswertung fuer Kamera-Modell, LoC-
 * Sichtkorrektur (la_cam_of) und Audit (W693, icm_cam_pick: ohne Tabellengrenze, Gelaende als ein Netz). Zeiger in *r zeigen
 * auf Matrizen der Ops von L. 1 = mindestens ein Draw.
 * W759 (#234): Vorrang der Draws mit Weltlage vor den vorab transformierten (P2 im RT, o->pre), icm_cam_pick_pre. Deren Matrix
 * ist die Bildabbildung des Ziels und gewann in SB-Listen mit viel Gelaende als P2 (Replay, jede Ansicht, am sichtbarsten in der
 * Himmelskamera) die Mehrheit: Weltkamera = Bildabbildung, alle echten 3D-Draws ohne Weltbezug (law 0), W623/W744 ohne Kamera-
 * Schritt wirkungslos -> Gelaendestreifen mit dem Partner der Nachbarzeile gelerpt, Spalt mit Himmel dahinter. */
static int ic_cam_of(const ip_list_t *L, const void *key, unsigned end, icm_pick_t *r)
{
    enum { NSTK = 512 };
    icm_mv_t vstk[NSTK], tstk[NSTK], *v = vstk, *tmp = tstk;
    icm_run_t rstk[NSTK], *runs = rstk;
    unsigned char pstk[NSTK], *pre = pstk;
    unsigned i, n = 0;
    memset(r, 0, sizeof *r);
    if (end > L->nops) { end = L->nops; }
    if (end > NSTK) { /* volle Listen: Platz fuer alle Draws (Spiel-Thread am Swap, je Liste) */
        v = (icm_mv_t *)malloc(end * sizeof *v);
        tmp = (icm_mv_t *)malloc(end * sizeof *tmp);
        runs = (icm_run_t *)malloc(end * sizeof *runs);
        pre = (unsigned char *)malloc(end);
        if (!v || !tmp || !runs || !pre) { free(v); free(tmp); free(runs); free(pre); return 0; }
    }
    for (i = 0; i < end; i++) {
        const ip_op_t *o = &L->ops[i];
        if (o->kind != IP_DRAW || !o->cls || o->nv < 3u || ic_tk(o) != key) { continue; }
        v[n].m = o->mvp; v[n].nv = o->nv; pre[n] = o->pre; n++;
    }
    icm_cam_pick_pre(v, pre, n, tmp, runs, r);
    if (v != vstk) { free(v); free(tmp); free(runs); free(pre); }
    return n > 0u;
}
/* Haeufigste mvp eines Ziels und ihre Draws (auch unter ICM_CAM_DRAWS): LoC-Sichtkorrektur la_cam_of (Aufrufer pruefen >= 8)
 * und Audit-Kategorien. 1 = mindestens ein Draw. */
int ic_major_of(const ip_list_t *L, const void *key, unsigned end, float cam[16], unsigned *cnt)
{
    icm_pick_t r;
    *cnt = 0;
    if (!ic_cam_of(L, key, end, &r) || !r.major) { return 0; }
    memcpy(cam, r.major, 64);
    *cnt = r.mcnt;
    return 1;
}
/* Kamera eines 3D-Ziels (W376/W618 Weltziel, W621 Nebenziele - eine Regel, W674/W693): icm_cam_pick. 1 = gefunden (vp);
 * *how/*rank wie icm_pick_t (NULL = egal). */
static int ic_major_mvp(const ip_list_t *L, const void *key, unsigned end, double vp[16], unsigned *how, unsigned *rank, unsigned *dif)
{
    icm_pick_t r;
    unsigned k;
    if (!ic_cam_of(L, key, end, &r) || !r.cam) { return 0; }
    for (k = 0; k < 16; k++) { vp[k] = r.cam[k]; }
    if (how) { *how = r.how; }
    if (rank) { *rank = r.rank; }
    if (dif) { *dif = r.dif; }
    return 1;
}
/* am Swap (vor der Zuordnung): Weltkamera der Liste und Welt-Draws (law 1). law/lsk anderer Draws = 0 (Fadenkreuz und
 * HUD-Marken setzt li_aim_reticle/li_hud_mark danach). */
static void ic_cam_attach0(ip_list_t *L)
{
    unsigned i, k, sp = L->nops, nw = 0, rank = 0, how = 0, dif = 0;
    ID3D11RenderTargetView *wt;
    double VPi[16];
    for (i = 0; i < L->nops; i++) {
        L->ops[i].law = 0; L->ops[i].lsk = 0; L->ops[i].xc = 0;
        if (L->ops[i].p2mv) { L->ops[i].p2mv = 1; } /* W764: Bezug ueber p2m wird neu bestimmt */
    }
    L->cam_ok = 0; L->cam_nw = 0; L->la_nsk = 0;
    wt = ic_world_rtv(L, &sp);
    L->cam_wt = wt;
    if (!wt || !ic_major_mvp(L, (const void *)wt, sp, L->cam_vp, &how, &rank, &dif)) { return; }
    if (rank > ic_rank_max) { ic_rank_max = rank; }
    if (rank >= 64u) { ic_rank_n64++; }
    if (how == 2u) { ic_cam_sky++; }
    if (dif) { ic_cam_dif++; }
    for (k = 0; k < 16; k++) { L->la_vp[k] = L->cam_vp[k]; }
    if (!icm_inv(VPi, L->cam_vp)) { return; }
    for (i = 0; i < sp; i++) {
        ip_op_t *o = &L->ops[i];
        int r;
        if (o->kind != IP_DRAW || o->rtv != wt || !o->cls) { continue; }
        r = icm_cam_rel(o->mvp, L->cam_vp, VPi);
        if (o->pre) { /* W764: P2 im RT ohne Bezug ueber die Bildabbildung (Kamera aus Draws mit Weltlage, W759) - Weltlage ueber die
                       * Projektion des Spiels (icm_p2_rel). Ist die Kamera selbst die Bildabbildung (Ziel nur aus P2), bleibt r. */
            const int p2 = r == 0 && o->p2mv && icm_p2_rel(o->p2m, L->cam_vp, VPi);
            ic_p2_note(o, VPi, p2);
            if (p2) { o->law = 1; o->p2mv = 2; continue; } /* Welt-Draw (2 = Bezug ueber p2m); cam_nw wie bisher */
        }
        if (r == 1) { o->law = 1; nw++; }
        else if (r == 2) { o->lsk = 1; o->law = 1; L->la_nsk++; nw++; } /* R3 Himmel */
    }
    L->cam_nw = nw;
    L->cam_ok = nw > 0u;
}
/* W621 R5/R8: Nebenkameras. Jedes weitere Ziel (nicht Backbuffer, nicht Weltziel) mit >= 32 3D-Draws bekommt seine eigene
 * Kamera = haeufigste mvp seiner Draws (>= 8 gleich); Schattenziele (reine Tiefenpaesse, Schluessel DSV) liefern so die
 * Lichtkamera L. Draws mit mvp * L^-1 affin gehoeren dazu (xc = 1 + k) und laufen im Zwischenbild wie Welt-Draws: R1 Objekt-
 * Lerp, R2 gehalten; Kamera des Bilds L_t = lerp(L_N-1, L_N, t), fuer Schattenziele L_N (W623: eine Lichtzeit fuer Tiefenpass
 * und Empfaenger, ic_light_prev). */
static ID3D11Resource *ic_view_res(const void *v)
{
    ID3D11Resource *r = NULL;
    if (!v) { return NULL; }
    ID3D11View_GetResource((ID3D11View *)v, &r);
    if (r) { ID3D11Resource_Release(r); } /* nur als Schluessel (die Liste haelt ihre Views) */
    return r;
}
/* W623 (#170): Schattenkarte = Tiefentextur, die ein Draw der Liste als Textur (Stufe 1..3) liest; Empfaenger = diese
 * Textur-Views, Schattenziele = Ziele, die in eine solche Tiefe zeichnen (auch in Ticks ohne Tiefenpass erkannt). */
static void ic_mark_shadow(ip_list_t *L)
{
    enum { NS = 16 };
    const void *sv[NS];
    ID3D11Resource *sr[NS], *dr;
    ID3D11DepthStencilView *dl = NULL;
    const void *tl = NULL;
    unsigned ns = 0, i, k, j, x;
    memset(L->cam_xsh, 0, sizeof L->cam_xsh);
    memset(L->cam_shhold, 0, sizeof L->cam_shhold);
    L->cam_nshsrv = L->cam_nshk = 0;
    for (i = 0; i < L->nops; i++) {
        const ip_op_t *o = &L->ops[i];
        if (o->kind != IP_DRAW || !o->rq) { continue; }
        for (k = 1; k < 4u; k++) {
            const void *v = (const void *)o->rqr.srv[k];
            ID3D11Resource *r;
            D3D11_RESOURCE_DIMENSION dim;
            D3D11_TEXTURE2D_DESC dd;
            if (!v) { continue; }
            for (j = 0; j < ns && sv[j] != v; j++) {}
            if (j < ns || ns == NS) { continue; }
            sv[ns++] = v;
            if (!(r = ic_view_res(v))) { continue; }
            ID3D11Resource_GetType(r, &dim);
            if (dim != D3D11_RESOURCE_DIMENSION_TEXTURE2D) { continue; }
            ID3D11Texture2D_GetDesc((ID3D11Texture2D *)r, &dd);
            if (!(dd.BindFlags & D3D11_BIND_DEPTH_STENCIL) || L->cam_nshsrv >= 4u) { continue; }
            sr[L->cam_nshsrv] = r;
            L->cam_shsrv[L->cam_nshsrv++] = v;
        }
    }
    for (j = 0; j < 2u && L->cam_nshsrv; j++) { /* 0: Tiefe von Backbuffer/Weltziel ist keine Schattenkarte; 1: Schattenziele */
        dl = NULL; tl = NULL;
        for (i = 0; i < L->nops; i++) {
            const ip_op_t *o = &L->ops[i];
            const void *t = ic_tk(o);
            const int mn = o->rtv && (o->rtv == g_rtv || o->rtv == L->cam_wt);
            if (o->kind != IP_DRAW || !o->dsv || mn != (j == 0u) || (o->dsv == dl && t == tl)) { continue; }
            dl = o->dsv; tl = t; /* Folgen gleicher Tiefe nur einmal */
            for (k = 0; k < L->cam_nshk && L->cam_shk[k] != t; k++) {}
            if (k < L->cam_nshk || L->cam_nshk == 4u || !(dr = ic_view_res(o->dsv))) { continue; }
            for (k = 0; k < L->cam_nshsrv && sr[k] != dr; k++) {}
            if (k == L->cam_nshsrv) { continue; }
            if (j == 0u) { sr[k] = sr[L->cam_nshsrv - 1u]; L->cam_shsrv[k] = L->cam_shsrv[--L->cam_nshsrv]; }
            else { L->cam_shk_srv[L->cam_nshk] = (unsigned char)k; L->cam_shk[L->cam_nshk++] = t; }
        }
    }
    for (x = 0; x < L->cam_nx; x++) {
        for (k = 0; k < L->cam_nshk; k++) { if (L->cam_shk[k] == L->cam_xtk[x]) { L->cam_xsh[x] = 1; } }
    }
}
/* W623: liest diese Textur-View ein Schattenziel der Liste? */
int ic_shadow_srv(const ip_list_t *L, const void *srv)
{
    unsigned k;
    for (k = 0; srv && k < L->cam_nshsrv; k++) { if (L->cam_shsrv[k] == srv) { return 1; } }
    return 0;
}
/* W623: zeichnet Op o in ein Schattenziel der Liste? */
static int ic_shadow_op(const ip_list_t *L, const ip_op_t *o)
{
    const void *t = ic_tk(o);
    unsigned k;
    for (k = 0; t && k < L->cam_nshk; k++) { if (L->cam_shk[k] == t) { return 1; } }
    return 0;
}
/* W654 (R5 vollstaendig): Werfer eines Schattenziels, dessen Vertexdaten sich gegenueber dem Partner geaendert haben, traegt
 * Lichtkamera (und Lage) schon in den Vertices - LoC liefert den Tiefenpass vorab projiziert (P2, eine gemeinsame Bildraum-
 * Matrix fuer alle Werfer, Paarung ueber gleiche Rohdaten). Ein Vertex-Lerp zeichnete die Schattenkarte dann zur Lichtzeit t,
 * die Empfaenger-Texgen aber mit L_N: Versatz (1 - t) * Lichtkamera-Schritt, nahe Fassaden kippen zwischen Sonne und Schatten.
 * Der Lichtkamera-Schritt ist aus den Daten nicht abtrennbar -> der Werfer kommt aus Tick N (Vertexdaten und Matrix N), seine
 * Schattenkarte wird als "aus Tick N" markiert (Empfaenger T_N, ic_shadow_srv_held). Nur ueber die Matrix bewegte Werfer
 * (gleiche Vertexdaten) behalten den Objekt-Lerp mit L_N (W623). 1 = o zeichnet in ein Schattenziel (Ziel markiert). */
int ic_shadow_hold(ip_list_t *B, const ip_op_t *o)
{
    const void *t = ic_tk(o);
    unsigned k;
    for (k = 0; t && k < B->cam_nshk; k++) {
        if (B->cam_shk[k] == t) { B->cam_shhold[B->cam_shk_srv[k]] = 1; InterlockedIncrement(&ic_st_shhold); return 1; }
    }
    return 0;
}
/* W654: liest diese Textur-View eine Schattenkarte, deren Werfer aus Tick N kommen? */
int ic_shadow_srv_held(const ip_list_t *L, const void *srv)
{
    unsigned k;
    for (k = 0; srv && k < L->cam_nshsrv; k++) { if (L->cam_shsrv[k] == srv) { return L->cam_shhold[k]; } }
    return 0;
}
static void ic_cam_attach_x(ip_list_t *L)
{
    enum { NT = 8 };
    const void *tg[NT];
    unsigned cnt[NT], nt = 0, i, k, x;
    L->cam_nx = 0;
    for (i = 0; i < L->nops; i++) {
        const ip_op_t *o = &L->ops[i];
        const void *t = ic_tk(o);
        if (o->kind != IP_DRAW || !o->cls || o->nv < 3u || !t || o->rtv == g_rtv || (o->rtv && o->rtv == L->cam_wt)) { continue; }
        for (k = 0; k < nt && tg[k] != t; k++) {}
        if (k == nt) { if (nt == NT) { continue; } tg[nt] = t; cnt[nt] = 0; nt++; }
        cnt[k]++;
    }
    for (x = 0; x < nt && L->cam_nx < IC_NX; x++) {
        unsigned nk = 0;
        double inv[16];
        if (cnt[x] < 32u || !ic_major_mvp(L, tg[x], L->nops, L->cam_xvp[L->cam_nx], NULL, NULL, NULL)) { continue; }
        if (!icm_inv(inv, L->cam_xvp[L->cam_nx])) { continue; }
        for (i = 0; i < L->nops; i++) {
            ip_op_t *o = &L->ops[i];
            if (o->kind != IP_DRAW || !o->cls || ic_tk(o) != tg[x]) { continue; }
            if (icm_cam_rel(o->mvp, L->cam_xvp[L->cam_nx], inv)) { o->xc = (unsigned char)(1u + L->cam_nx); nk++; } /* wie Welt (W628) */
            else if (o->pre && o->p2mv && icm_p2_rel(o->p2m, L->cam_xvp[L->cam_nx], inv)) { /* W764: P2 ueber p2m */
                o->xc = (unsigned char)(1u + L->cam_nx); o->p2mv = 2; nk++;
            }
        }
        if (nk) { L->cam_xtk[L->cam_nx++] = tg[x]; }
    }
}
void ic_cam_attach(ip_list_t *L)
{
    ic_cam_attach0(L);
    ic_cam_attach_x(L);
    ic_mark_shadow(L);
    ic_cam_log(L);
}

/* Kamera-Schritt zwischen zwei Listen: D = VP_X^-1 * VP_Y (Clip X -> Clip Y; X = N, Y = N-1 liefert den Schritt zurueck),
 * 1 = beide Kameras gueltig, gleiches Weltziel (und gleich rtv, wenn angegeben). */
int ic_tick_cam(const ip_list_t *X, const ip_list_t *Y, ID3D11RenderTargetView *rtv, double D[16])
{
    double Xi[16];
    if (!X || !Y || !X->cam_ok || !Y->cam_ok || X->cam_wt != Y->cam_wt || (rtv && rtv != X->cam_wt) || !icm_inv(Xi, X->cam_vp)) { return 0; }
    icm_mul(D, Xi, Y->cam_vp);
    return 1;
}

/* W628 (#172): Kamera-Schritt X -> Y der Kamera, mit der Draw o (Liste Y) gezeichnet ist: Weltkamera (law 1) oder Kamera
 * seines Ziels (xc, R5/R8: Lock-On-Kamera, Lichtkamera). 0 = Draw ohne Kamera bzw. Kamera in X nicht vorhanden. */
static int ic_x_step(const ip_list_t *X, const ip_list_t *Y, unsigned x, double D[16]) /* Nebenkamera x von Y, Schritt X -> Y */
{
    double Xi[16];
    unsigned y;
    for (y = 0; y < X->cam_nx && X->cam_xtk[y] != Y->cam_xtk[x]; y++) {}
    if (y == X->cam_nx || !icm_inv(Xi, X->cam_xvp[y])) { return 0; }
    icm_mul(D, Xi, Y->cam_xvp[x]);
    return 1;
}
int ic_op_step(const ip_list_t *X, const ip_list_t *Y, const ip_op_t *o, double D[16])
{
    if (o->law == 1u) { return ic_tick_cam(X, Y, NULL, D); }
    if (!o->xc || o->xc - 1u >= Y->cam_nx) { return 0; }
    return ic_x_step(X, Y, o->xc - 1u, D);
}

/* W718: Welche Kameras des Paars X -> Y gelten (gleiche Bedingungen wie ic_op_step), einmal je Paar statt je Draw: die
 * Schnitt-Zaehlung (ip_match, icm_cut_note) fragt fuer jeden zuordenbaren Draw nur noch ab, ob seine Kamera in beiden Listen da
 * ist (ic_op_cam) - keine Matrix-Inversion je Draw im Swap-Pfad. */
void ic_pair_cam(const ip_list_t *X, const ip_list_t *Y, ic_pair_cam_t *pc)
{
    unsigned x;
    memset(pc, 0, sizeof *pc);
    pc->w = (unsigned char)(ic_tick_cam(X, Y, NULL, pc->wE) && icm_inv(pc->wDi, pc->wE));
    for (x = 0; x < Y->cam_nx && x < IC_NX; x++) {
        pc->x[x] = (unsigned char)(ic_x_step(X, Y, x, pc->xE[x]) && icm_inv(pc->xDi[x], pc->xE[x]));
    }
}
int ic_op_cam(const ic_pair_cam_t *pc, const ip_list_t *Y, const ip_op_t *o)
{
    if (o->law == 1u) { return pc->w; }
    return o->xc && o->xc - 1u < Y->cam_nx && o->xc - 1u < IC_NX ? pc->x[o->xc - 1u] : 0;
}
/* W721: Kamera-Schritte der Kamera von Draw o (wie ic_op_step, aus ic_pair_cam): E1 = N-1 -> N, Di = N -> N-1. 0 = keine. */
int ic_op_steps(const ic_pair_cam_t *pc, const ip_list_t *Y, const ip_op_t *o, const double **E1, const double **Di)
{
    if (!ic_op_cam(pc, Y, o)) { return 0; }
    if (o->law == 1u) { *E1 = pc->wE; *Di = pc->wDi; }
    else { *E1 = pc->xE[o->xc - 1u]; *Di = pc->xDi[o->xc - 1u]; }
    return 1;
}

/* vor Ring/Draw-Schleife einer Wiedergabe. real = echtes Zwischenbild (nicht Foto/Pause/VR/Diagnose). */
void ic_prep(int ctx, const ip_list_t *B, const ip_list_t *A, int lerp_ok, float t, int real)
{
    ic_rep_t *R = &ic_rep[ctx ? 1 : 0];
    double K[16], D[16], E[16];
    unsigned x, y;
    int k;
    ic_radar_flush(R);
    R->on = R->fb = R->con = R->kon = 0;
    memset(R->xon, 0, sizeof R->xon); memset(R->xfb, 0, sizeof R->xfb);
    R->real = real && lerp_ok && A && t > 0.0f && t < 1.0f;
    if (real && A && t > 0.0f && t < 1.0f) { InterlockedIncrement(R->real ? &ic_rd_frames : &ic_rd_nopair); }
    if (!R->real) { return; }
    for (x = 0; x < B->cam_nx; x++) { /* W621 R5/R8: Nebenkamera k des gleichen Ziels in beiden Listen */
        for (y = 0; y < A->cam_nx && A->cam_xtk[y] != B->cam_xtk[x]; y++) {}
        if (y == A->cam_nx) { continue; }
        R->xon[x] = 1; R->on = 1;
        /* W623 (#170): Schattenziel -> Lichtkamera des ganzen Zwischenbilds = L_N (eine Schattenzeit fuer Tiefenpass UND
         * Empfaenger-Texgen, die Spiel-Lichtkamera ist auf Texel gerastet); bewegte Werfer laufen weiter als Objekt-Lerp. */
        if (!icm_plausible(A->cam_xvp[y], B->cam_xvp[x]) ||
            !icm_disp(A->cam_xvp[y], B->cam_xvp[x], B->cam_xsh[x] ? 1.0 : (double)t, K, D, E)) { R->xfb[x] = 1; continue; }
        if (B->cam_xsh[x]) { for (k = 0; k < 16; k++) { D[k] = (k % 5 == 0) ? 1.0 : 0.0; } } /* gehaltene Werfer genau Tick N */
        memcpy(R->xD[x], D, sizeof R->xD[x]); memcpy(R->xE[x], E, sizeof R->xE[x]);
    }
    if (R->on) { InterlockedIncrement(&ic_st_x); }
    if (!B->cam_ok) { return; }
    R->on = 1;
    InterlockedIncrement(&ic_st_rep);
    {
        int why = !A->cam_ok ? 0 : A->cam_wt != B->cam_wt ? 1 : !icm_plausible(A->cam_vp, B->cam_vp) ? 2
                : !icm_disp(A->cam_vp, B->cam_vp, (double)t, K, D, E) ? 3 : -1;
        if (why >= 0) { R->fb = 1; InterlockedIncrement(&ic_st_fb); InterlockedIncrement(&ic_st_fbw[why]); return; }
    }
    memcpy(R->D, D, sizeof R->D); memcpy(R->E, E, sizeof R->E);
    memcpy(R->K, K, sizeof R->K);
    R->kon = 1;
}

/* W645: Weltkamera, mit der dieses Bild die Welt-Draws projiziert: K(t) (R1/R2/R3), im Rueckfall bzw. ohne Modell die
 * Kamera der Liste B (Welt wie im Tick-Bild). Die Sicht-Korrektur C (W376/W394/W613) dreht um Auge und Achsen genau
 * dieser Kamera - vorher um die der Liste B, auch wenn das Bild K(t) zeigte: zwei Kameras in einem Bild, Sprung am
 * Tickwechsel ~ Vorgriff x Kameraschritt je Tick (Rollback: ~10 Grad Vorgriff, 10-14 px). */
void ic_frame_cam(int ctx, const ip_list_t *B, double K[16])
{
    const ic_rep_t *R = &ic_rep[ctx ? 1 : 0];
    if (R->kon) { memcpy(K, R->K, sizeof R->K); }
    else { memcpy(K, B->cam_ok ? B->cam_vp : B->la_vp, 16 * sizeof(double)); }
}

void ic_frame_view(int ctx, const ip_list_t *B, double V[16])
{
    const ic_rep_t *R = &ic_rep[ctx ? 1 : 0];
    double K[16];
    ic_frame_cam(ctx, B, K);
    if (R->con) { icm_mul(V, K, R->C); }
    else { memcpy(V, K, sizeof K); }
}

/* W656: Sicht-Korrektur C dieser Wiedergabe in double (ip_la_prep, nach ic_prep); NULL = keine. ic_mats multipliziert sie in
 * derselben double-Kette wie D/E an die Spielmatrix (eine Rundung je Zeichenmatrix). */
void ic_set_corr(int ctx, const double C[16])
{
    ic_rep_t *R = &ic_rep[ctx ? 1 : 0];
    R->con = C != NULL;
    if (C) { memcpy(R->C, C, sizeof R->C); }
}

/* W743: Sicht-Abweichung dieser Wiedergabe (ip_la_prep): gezeigte - simulierte Sicht von Tick N (Gier, Nicken; rad). */
void ic_set_view(int ctx, double dyaw, double dpitch)
{
    ic_rep_t *R = &ic_rep[ctx ? 1 : 0];
    R->vd[0] = dyaw; R->vd[1] = dpitch;
}

/* W743 R7 Sicht-Elemente (KONZEPT_KAMERA_MODELL Abschnitt 33): Inhalt Tick N, Lage aus der gezeigten Sicht - dieselbe starre
 * Bewegung, mit der das Element von Tick zu Tick der Sicht folgt (li_view_class), fuer die Abweichung gezeigt - simuliert dieser
 * Wiedergabe: Verschiebung waagerecht hk * dGier und senkrecht hky * dNick (Gier-Leiste, Nick-Leiter, Querbalken), Dreh-Element um hk * dGier um seinen
 * Drehpunkt hp (gedreht im Bild: Teilfenster-Seitenverhaeltnis, wie gemessen). Zeilenvektor, Clip-Koordinaten (x' = x Y0 +
 * y Y4 + w Y12). Rueckgabe 0 = kein Sicht-Element bzw. keine Abweichung. */
int ic_view_mat(int ctx, const ip_op_t *o, double Y[16])
{
    const ic_rep_t *R = &ic_rep[ctx ? 1 : 0];
    memset(Y, 0, 16 * sizeof Y[0]);
    Y[0] = Y[5] = Y[10] = Y[15] = 1.0;
    if (o->law == LA_LAW_SIG) {
        Y[12] = la_clamp((double)o->hk * R->vd[0], -2.0, 2.0);
        Y[13] = la_clamp((double)o->hky * R->vd[1], -2.0, 2.0);
        return Y[12] != 0.0 || Y[13] != 0.0;
    }
    if (o->law == LA_LAW_W2D && ((R->on && !R->fb) || R->con)) {
        /* weltfest: wie ein im Weltraum gehaltener ferner Punkt (R2: Kamera N -> K(t), Abbildung D) samt Sicht-Korrektur C der Welt,
         * an der Mitte der Bezuege (Homographie, Tiefe egal); Inhalt Tick N */
        double cx = 0.25 * ((double)o->rn[0][0] + o->rn[1][0] + o->rn[2][0] + o->rn[3][0]);
        double cy = 0.25 * ((double)o->rn[0][1] + o->rn[1][1] + o->rn[2][1] + o->rn[3][1]), p[2], M[16];
        int k;
        if (R->on && !R->fb && R->con) { icm_mul(M, R->D, R->C); }
        else if (R->on && !R->fb) { for (k = 0; k < 16; k++) { M[k] = R->D[k]; } }
        else { for (k = 0; k < 16; k++) { M[k] = R->C[k]; } }
        if (!lh_clip_map(M, cx, cy, 0.999, p)) { return 0; }
        Y[12] = la_clamp(p[0] - cx, -0.5, 0.5); Y[13] = la_clamp(p[1] - cy, -0.5, 0.5);
        return Y[12] != 0.0 || Y[13] != 0.0;
    }
    if (o->law == LA_LAW_SIGR && o->vp.Width > 0.0f && o->vp.Height > 0.0f) {
        const double th = la_clamp((double)o->hk * R->vd[0], -1.5, 1.5);
        lh_rot_mat(th, (double)o->vp.Height / (double)o->vp.Width, o->hp[0], o->hp[1], Y);
        return th != 0.0;
    }
    return 0;
}

/* Lerp-Entscheid je Draw: Paarung, ausser Rueckfall fuer Welt-Draws (dann wie im Tick-Bild). */
int ic_lerp(int ctx, const ip_list_t *B, const ip_list_t *A, unsigned i, int lerp_ok)
{
    const ip_op_t *o = &B->ops[i];
    const ic_rep_t *R = &ic_rep[ctx ? 1 : 0];
    if (!(lerp_ok && o->flag && o->match >= 0 && A && (unsigned)o->match < A->nops)) { return 0; }
    if (o->law == 1u) { return !R->fb; }
    if (o->xc && R->xon[o->xc - 1u]) { return !R->xfb[o->xc - 1u]; }
    /* W623: Tiefenpass ohne Lichtkamera dieses Bilds -> Tick N (wie die Schattenmatrix der Empfaenger, L_N) statt Matrix-Lerp */
    return !ic_shadow_op(B, o);
}

/* Kamera-Abbildungen eines Draws dieser Wiedergabe (vor der Sicht-/HUD-Verschiebung la_M): Matrix N = mvp_N * X0, Matrix
 * N-1 = mvp_N-1 * X1 (nur bei lerp; NULL = unveraendert). Rueckgabe 0 = ohne Kamera-Modell (Paarung wie bisher), 1 = R1,
 * 2 = R2/R3, 3 = Rueckfall (exakt). */
static int ic_mats0(int ctx, const ip_list_t *B, unsigned i, int lerp, const double **X0, const double **X1)
{
    const ic_rep_t *R = &ic_rep[ctx ? 1 : 0];
    const ip_op_t *o = &B->ops[i];
    const double *D, *E;
    *X0 = *X1 = NULL;
    if (!R->on) { return 0; }
    if (o->law == 1u) { /* Weltkamera */
        if (R->fb) { return 3; }
        if (o->eye) { return 0; } /* W645: Augen-Rahmen -> Paarung/Halten im Kameraraum */
        D = R->D; E = R->E;
    } else if (o->xc && R->xon[o->xc - 1u]) { /* W621 R5/R8: Nebenkamera (Lichtkamera L_t) */
        if (R->xfb[o->xc - 1u]) { return 3; }
        D = R->xD[o->xc - 1u]; E = R->xE[o->xc - 1u];
    } else {
        return 0;
    }
    if (lerp) {
        if (o->kfix) { return 0; } /* W721: R1-Bahn kreuzte die Augenebene -> Paarung im Kameraraum (lerp der Matrizen wie gezeichnet) */
        *X0 = D; *X1 = E; return 1;
    }
    if (o->why == IP_W_STATIC) { return 0; }
    if (o->kfix) { return 0; } /* W628 am Auge fest, W675 Weltlage deckte Inhalt hinter dem Auge auf -> R2 im Kameraraum */
    *X0 = D;
    return 2;
}

/* Matrizen eines Draws dieser Wiedergabe: m0 = Matrix N, m1 = Matrix N-1 (nur bei lerp) - Kamera-Abbildung (ic_mats0) und
 * Verschiebung je Bild (W376 Sicht-Korrektur C, W394/W439 Fadenkreuz und HUD-Marken) in EINER double-Kette, eine Rundung
 * (W656, icm_draw_mat). */
int ic_mats(int ctx, const ip_list_t *B, const ip_list_t *A, unsigned i, int lerp, int la_on, float (*la_M)[16], float m0[16],
            float m1[16])
{
    const ic_rep_t *R = &ic_rep[ctx ? 1 : 0];
    const ip_op_t *o = &B->ops[i];
    const double *X0, *X1, *Y = NULL;
    double Yl[16];
    int k = ic_mats0(ctx, B, i, lerp, &X0, &X1), j;
    if (LA_ON(la_on, o->law)) {
        if (o->law == 1u && R->con) { Y = R->C; }
        else if (LA_IS_VIEW(o->law)) { if (ic_view_mat(ctx, o, Yl)) { Y = Yl; } } /* W743: je Draw (Faktor, Drehpunkt) */
        else { for (j = 0; j < 16; j++) { Yl[j] = (double)la_M[o->law - 1][j]; } Y = Yl; }
    }
    if (o->lsk && (k == 1 || k == 2) && icm_sky_mat(m0, o->mvp, B->cam_vp, R->K, Y)) { /* W659 R3: Himmel mit K, eigene Tiefe */
        if (lerp && !(A->ops[o->match].lsk && icm_sky_mat(m1, A->ops[o->match].mvp, A->cam_vp, R->K, Y))) { memcpy(m1, m0, 64); }
        return k;
    }
    icm_draw_mat(m0, o->mvp, X0, Y);
    if (lerp) { icm_draw_mat(m1, A->ops[o->match].mvp, X1, Y); }
    if ((g_cfg.loc_zft_diag & 8) && o->law == 1u) { zft_prec_note(o->mvp, X0, Y, m0, o->pref); } /* DIAG(W656) */
    return k;
}

/* W623 (#170) Lichtgegenstueck zu ic_draw_matrix: Schattenmatrix (Texgen T = W * L * S) des Empfaengers i mit der
 * Lichtzeit des Zwischenbilds (L_N, ic_prep). T(t) = lerp(P * T_N, T_N, t) mit P = mvp_N-1 * E1 * mvp_N^-1 (Objektweg wie
 * R1, Kamera-Schritt E1 = VP_N-1^-1 VP_N der Listen). 0 = kein Objektweg bestimmbar (ohne Partner, ohne Weltbezug): T = T_N. */
int ic_light_prev(const ip_list_t *B, const ip_list_t *A, unsigned i, double P[16])
{
    const ip_op_t *o = &B->ops[i];
    double E1[16], mn[16], ma[16];
    int k;
    if (!A || o->law != 1u || o->match < 0 || (unsigned)o->match >= A->nops || !ic_tick_cam(A, B, NULL, E1)) { return 0; }
    for (k = 0; k < 16; k++) { mn[k] = o->mvp[k]; ma[k] = A->ops[o->match].mvp[k]; }
    return icm_tg_prev(P, mn, ma, E1);
}

/* Matrix, mit der Draw i dieses Zwischenbilds gezeichnet wird (wie die Wiedergabe: Paarung, R1/R2/R3, Sicht-/HUD-
 * Verschiebung la_M; gelerpte Draws zur Phase t). Einzige Kopplung der Kamera-Register (R4, render_interp_audit.c) an die
 * Geometrie. Rueckgabe 0 = Lage wie Tick N (out = mvp_N). */
int ic_draw_matrix(int ctx, const ip_list_t *B, const ip_list_t *A, unsigned i, float t, int la_on, float (*la_M)[16], float out[16])
{
    float m0[16], m1[16];
    int j;
    const int lerp = ic_lerp(ctx, B, A, i, 1);
    (void)ic_mats(ctx, B, A, i, lerp, la_on, la_M, m0, m1);
    if (lerp) { for (j = 0; j < 16; j++) { out[j] = m1[j] + t * (m0[j] - m1[j]); } }
    else { memcpy(out, m0, 64); }
    return memcmp(out, B->ops[i].mvp, 64) != 0;
}

/* W674 Glitch-Radar: Art eines Draws der Liste B (Reihenfolge = Vorrang, siehe Kopf der Zaehler). */
static int ic_kind(const ip_list_t *B, const ip_op_t *o, unsigned i)
{
    unsigned j;
    if (o->nolerp) { return IK_MONFX; }
    for (j = 0; j < B->nbl; j++) { if (B->bl[j].op == i) { return IK_BLOOM; } }
    if (!o->cls) { return IK_HUD; }
    if (o->lsk) { return IK_HIMMEL; }
    if (o->law == 1u) {
        if (o->fxk) { return IK_FX; }
        if (o->eye || o->kfix == 1u || o->wlc == 2u) { return IK_EIGEN; } /* W675: kfix 2 (Augenebene) behaelt seine Art */
        return o->wlc == 4u ? IK_VT : IK_WELT;
    }
    if (o->xc) { return B->cam_xsh[o->xc - 1u] ? IK_SCHATTEN : IK_NEBEN; }
    if (ic_shadow_op(B, o)) { return IK_SCHATTEN; }
    if (o->rtv && o->rtv == g_rtv) { return IK_COCKPIT; }
    if (o->rtv && o->rtv == B->cam_wt) { return IK_OHNE; }
    return IK_SONST;
}

/* W675: Clip-Lage eines Bezugs-Vertex mit der Kamera-Abbildung X (NULL = wie gezeichnet im Tick), in double. */
static void ic_clip_x(const float p[4], const float mvp[16], const double *X, float c[4])
{
    double v[4];
    int j;
    for (j = 0; j < 4; j++) { v[j] = (double)p[0] * mvp[j] + (double)p[1] * mvp[4 + j] + (double)p[2] * mvp[8 + j] + (double)p[3] * mvp[12 + j]; }
    for (j = 0; j < 4; j++) {
        c[j] = (float)(X ? v[0] * X[j] + v[1] * X[4 + j] + v[2] * X[8 + j] + v[3] * X[12 + j] : v[j]);
    }
}

/* W675 (#180): Merkmal "auge" eines 3D-Draws dieses Zwischenbilds (icm_eye_reveal): Bezugs-Vertices mit der Abbildung des
 * Kamera-Modells zur Phase t (R1/R2 mit K(t), ohne die Sicht-Korrektur C: die dreht alles gleich und zeigt am Rand zu Recht neue
 * Welt) gegen Tick-Bild und Partner im Vortick. Gemessen wird also nur, was die Regel eines Draws gegenueber seiner Kamera
 * verschiebt. Die ersten Treffer je Block als Zeile INTERP auge (Art, Ergebnis, Zuordnung, Lage), damit ein Feedback-Log den
 * Draw benennt. */
static void ic_radar_eye(int ctx, const ip_list_t *B, const ip_list_t *A, unsigned i, int lerp, int kind, int res, float t,
                         unsigned *hit)
{
    static const char *const rn[IO_N] = { "lerp", "halt_welt", "halt_kamera", "statisch", "tick", "rueckfall", "sprung", "auge" };
    const ip_op_t *o = &B->ops[i];
    const ip_op_t *a = (A && o->match >= 0 && (unsigned)o->match < A->nops) ? &A->ops[o->match] : NULL;
    const double *X0, *X1;
    float cn[4][4], ca[4][4], ct[4][4], c1[4];
    int q, j;
    unsigned cwm = 15u;
    if (!o->cls || o->kind != IP_DRAW) { return; }
    (void)ic_mats0(ctx, B, i, lerp, &X0, &X1);
    for (q = 0; q < 4; q++) {
        ip_clip(o->pref[q], o->mvp, cn[q]);
        ic_clip_x(o->pref[q], o->mvp, X0, ct[q]);
        if (a) { ip_clip(a->pref[q], a->mvp, ca[q]); }
        if (lerp && a) { ic_clip_x(a->pref[q], a->mvp, X1, c1); for (j = 0; j < 4; j++) { ct[q][j] = c1[j] + t * (ct[q][j] - c1[j]); } }
    }
    if (!icm_eye_reveal((const float (*)[4])cn, a ? (const float (*)[4])ca : NULL, (const float (*)[4])ct)) { return; }
    (*hit)++;
    if (InterlockedIncrement(&ic_eye_ln) <= (g_cfg.interp_diag >= 1 ? 2000 : 6)) { /* DIAG interp_diag: alle Treffer */
        /* W721: Kriterium ist Clip-z (Nahebene): z der 4 Bezuege in Tick-Bild/Vortick/Zwischenbild, dazu w und Bildlage (NDC) des
         * ersten Bezugs im Zwischenbild und die Farbmaske (0 = schreibt keine Farbe, z. B. Sichtprobe) - sichtbar/gross? */
        const float w0 = ct[0][3];
        if (o->bs) { D3D11_BLEND_DESC bd; ID3D11BlendState_GetDesc(o->bs, &bd); cwm = bd.RenderTarget[0].RenderTargetWriteMask; }
        HLOG_I("INTERP auge: f=%u i=%u art=%s erg=%s why=%s n=%u/%d topo=%u law=%u wlc=%u kfix=%u eye=%u cwm=%u t=%.2f "
               "z_tick=%.2f,%.2f,%.2f,%.2f z_vor=%.2f,%.2f,%.2f,%.2f z_bild=%.2f,%.2f,%.2f,%.2f w_bild=%.2f ndc=%.1f,%.1f",
               B->frame, i, ic_kind_name[kind], rn[res], pr_why(o->why), o->nv, a ? (int)a->nv : -1, o->topo, o->law, o->wlc,
               o->kfix, o->eye, cwm, t, cn[0][2], cn[1][2], cn[2][2], cn[3][2],
               a ? ca[0][2] : 0.0f, a ? ca[1][2] : 0.0f, a ? ca[2][2] : 0.0f, a ? ca[3][2] : 0.0f,
               ct[0][2], ct[1][2], ct[2][2], ct[3][2], w0, w0 > 1e-6f ? ct[0][0] / w0 : 0.0f, w0 > 1e-6f ? ct[0][1] / w0 : 0.0f);
    }
}

/* W674: einzige Zaehlstelle je Draw und Zwischenbild (Wiedergabe-Schleife, nach ic_lerp/ic_mats). k = Rueckgabe ic_mats:
 * 0 ohne Abbildung, 1 R1, 2 R2/R3, 3 Rueckfall. W675: A/t fuer das Merkmal "auge". */
void ic_radar_note(int ctx, const ip_list_t *B, const ip_list_t *A, unsigned i, int lerp, int k, float t)
{
    ic_rep_t *R = &ic_rep[ctx ? 1 : 0];
    const ip_op_t *o = &B->ops[i];
    int kind, res;
    unsigned eye = 0;
    if (!R->real) { return; }
    kind = ic_kind(B, o, i);
    if (k == 1) { R->rd_r1++; }
    else if (k == 2) { R->rd_r2++; if (o->law != 1u) { R->rd_xr2++; } }
    if (o->law == 1u && o->eye && R->on && !R->fb) { R->rd_eye++; }
    if (lerp) { res = IO_LERP; }
    else if (k == 2) { res = IO_HALT_W; }
    else if (k == 3) { res = IO_RUECK; }
    else if (o->why == IP_W_STATIC) { res = IO_STATIC; }
    else if (o->kfix || (o->law == 1u && o->eye)) { res = IO_HALT_K; if (o->kfix == 1u && R->on) { R->rd_kf++; } }
    else { res = IO_TICK; }
    R->rd[kind][res]++;
    if (o->p2mv == 2u && o->vp.Width > 0.0f && (res == IO_LERP || res == IO_HALT_W)) {
        /* W764 (nur Zaehler): Weg eines P2-Welt-Draws im Zwischenbild gegen seine Lage im Tick-Bild (groesster der 4 Bezuege, px
         * des Ziels) = so weit lag er bis W764 neben seinem Weltpunkt (dort wie im Tick-Bild gezeichnet) */
        const ip_op_t *a = (A && o->match >= 0 && (unsigned)o->match < A->nops) ? &A->ops[o->match] : NULL;
        const double *X0, *X1;
        double mx = 0.0, wmin = 1e30, Vi[16];
        int q, j, behind = 0, cls = 4, vis = 0;
        const int vok = o->law == 1u && icm_inv(Vi, B->cam_vp); /* Abstand nur im Weltziel (Kamera der Liste) */
        (void)ic_mats0(ctx, B, i, lerp, &X0, &X1);
        for (q = 0; q < 4; q++) {
            float cn[4], ct[4], c1[4];
            ip_clip(o->pref[q], o->mvp, cn);
            ic_clip_x(o->pref[q], o->mvp, X0, ct);
            if (lerp && a) { ic_clip_x(a->pref[q], a->mvp, X1, c1); for (j = 0; j < 4; j++) { ct[j] = c1[j] + t * (ct[j] - c1[j]); } }
            if (vok) { /* echte Clip-w (Abstand zum Auge) = w / (w von (Strom * mvp) * VP^-1): Strom geteilt (w = 1) oder homogen */
                double hw = 0.0;
                for (j = 0; j < 4; j++) { hw += (double)cn[j] * Vi[j * 4 + 3]; }
                if (fabs(hw) > 1e-12 && fabs((double)cn[3] / hw) < wmin) { wmin = fabs((double)cn[3] / hw); }
            }
            if (ct[3] <= 0.0f) { behind = 1; }
            if (cn[3] > 1e-6f && ct[3] > 1e-6f && fabsf(cn[0]) <= cn[3] && fabsf(cn[1]) <= cn[3]) { /* nur im Tick-Bild sichtbare Bezuege */
                const double dx = ((double)ct[0] / ct[3] - (double)cn[0] / cn[3]) * 0.5 * o->vp.Width;
                const double dy = ((double)ct[1] / ct[3] - (double)cn[1] / cn[3]) * 0.5 * o->vp.Height;
                const double d = sqrt(dx * dx + dy * dy);
                vis = 1;
                if (d > mx) { mx = d; }
            }
        }
        if (vok && wmin < 1e29) { cls = wmin < 300.0 ? 0 : wmin < 1000.0 ? 1 : wmin < 3000.0 ? 2 : 3; } /* LoC: Einheit cm */
        if (vis) { R->p2n[cls]++; R->p2sum[cls] += mx < 1000.0 ? mx : 1000.0; R->p2eye[cls] += (unsigned)behind; } /* nur sichtbare */
        if (vis && vok && mx > 4.0 && g_cfg.pf_ring > 0 && sb_pf_active()) { /* W764: Belegstellen in Bildfolgen (Bild = PF src/t), hoechstens 80 je Lauf */
            static volatile LONG s_ln;
            if (InterlockedIncrement(&s_ln) <= 80) {
                float c0[4];
                ip_clip(o->pref[0], o->mvp, c0);
                HLOG_I("INTERP p2welt764 stelle: src=%u t=%.3f i=%u n=%u abstand_m=%.1f ndc=%.3f,%.3f weg_px=%.1f erg=%s hinter_auge=%d",
                       B->frame, t, i, o->nv, vok ? wmin / 100.0 : -1.0, c0[3] > 1e-6f ? c0[0] / c0[3] : 0.0f,
                       c0[3] > 1e-6f ? c0[1] / c0[3] : 0.0f, mx, res == IO_LERP ? "lerp" : "halt_welt", behind);
            }
        }
    }
    if (o->jmp && (res == IO_HALT_W || res == IO_TICK)) { R->rd[kind][IO_SPRUNG]++; }
    ic_radar_eye(ctx, B, A, i, lerp, kind, res, t, &eye);
    if (eye) { R->rd[kind][IO_AUGE]++; }
}

/* W674: Zeile INTERP radar (je 600 Listen, aus ic_cam_log): je Art Summen n/lerp/halt_w/halt_k/static/tick/rueck/sprung ueber
 * alle Zwischenbilder des Blocks; bilder = echte Zwischenbilder, ohne_paar = Zwischenbild-Zeitpunkte ohne gueltiges Paar
 * (Schnitt, Paar fehlt -> Tick-Bild). Format fest (cam_check.py radar). */
static void ic_radar_log(void)
{
    char buf[1400];
    int len, kd, j;
    LONG fr = InterlockedExchange(&ic_rd_frames, 0), np = InterlockedExchange(&ic_rd_nopair, 0);
    len = _snprintf_s(buf, sizeof buf, _TRUNCATE, "INTERP radar: bilder=%ld ohne_paar=%ld |", (long)fr, (long)np);
    for (kd = 0; kd < IK_N && len > 0; kd++) {
        LONG v[IO_N], n = 0;
        int m;
        for (j = 0; j < IO_N; j++) { v[j] = InterlockedExchange(&ic_rd[kd][j], 0); if (j < IO_SPRUNG) { n += v[j]; } }
        m = _snprintf_s(buf + len, sizeof buf - (size_t)len, _TRUNCATE, " %s=%ld/%ld/%ld/%ld/%ld/%ld/%ld/%ld/%ld", ic_kind_name[kd],
                        (long)n, (long)v[IO_LERP], (long)v[IO_HALT_W], (long)v[IO_HALT_K], (long)v[IO_STATIC], (long)v[IO_TICK],
                        (long)v[IO_RUECK], (long)v[IO_SPRUNG], (long)v[IO_AUGE]);
        len = m > 0 ? len + m : -1;
    }
    HLOG_I("%s (n/lerp/halt_welt/halt_kamera/statisch/tick/rueckfall/sprung/auge)", buf);
    { /* W764: P2-Welt-Draws (Muendungsfeuer, Funken, Rauch, Einschlaege) - Weg gegen das Tick-Bild je Zwischenbild */
        LONG pn[IC_P2B], pe[IC_P2B], nt = 0;
        double pm[IC_P2B];
        int b;
        for (b = 0; b < IC_P2B; b++) {
            const LONG64 ps = InterlockedExchange64(&ic_p2r_sum[b], 0);
            pn[b] = InterlockedExchange(&ic_p2r_n[b], 0); pe[b] = InterlockedExchange(&ic_p2r_eye[b], 0);
            pm[b] = pn[b] ? (double)ps / 100.0 / pn[b] : 0.0;
            nt += pn[b];
        }
        if (nt) {
            HLOG_I("INTERP p2welt764 bild: je_bild=%.2f | abstand <3m/<10m/<30m/weiter/nebenziel: draws=%ld/%ld/%ld/%ld/%ld "
                   "weg_zum_tickbild_px=%.1f/%.1f/%.1f/%.1f/%.1f hinter_auge=%ld/%ld/%ld/%ld/%ld", fr ? (double)nt / fr : 0.0,
                   (long)pn[0], (long)pn[1], (long)pn[2], (long)pn[3], (long)pn[4], pm[0], pm[1], pm[2], pm[3], pm[4],
                   (long)pe[0], (long)pe[1], (long)pe[2], (long)pe[3], (long)pe[4]);
        }
    }
    InterlockedExchange(&ic_eye_ln, 0); /* W675: naechster Block darf wieder Detailzeilen schreiben */
}
