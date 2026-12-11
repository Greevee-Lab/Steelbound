/* loc_aim.c - W376 LOC-LOCAL-AIM (siehe loc_aim.h). */
#include "loc_aim.h"
#include "hcfg.h"
#include "hlog.h"
#include "sb_profile.h"
#include "xdk_hooks.h"
#include "loc_rbi.h"
#include "loc_aim_law.h"
#include "loc_vpf.h"
#include "loc_hud_math.h"
#include "loc_ls_il.h" /* W613 */

#include <stdio.h>
#include <share.h>
#include <string.h>
#include <windows.h>
#include <math.h>

typedef uint32_t u32;

#define LA_PLAYER 0x306A84u  /* eigener Spieler-Index (W341) */
#define LA_PBLOCK 0x5C5168u  /* Spielerblock 0 (Flags, W341) */
#define LA_PSTRIDE 0xAE8u
#define LA_VT0 0x5C50D0u     /* VT-Objekt 0 (Spielerblock - 0x98, W376) */
#define LA_DATA0 0x21F340u   /* .data der LoC-XBE */
#define LA_DATA1 0x743278u
/* W613 LS-INSTANT-LOOK: eigener Ring und Entnahme im Lockstep (loc_ls_il.h) */
#define LA_LS_RING 0x371888u
#define LA_LS_RSTRIDE 0xE08u
#define LA_LS_SELF 0x3071B0u
#define LA_LS_TAKEN 0x306804u
#define LA_LS_CUR 0x3067D0u
#define LA_LS_TAKEBUF 0x2C9A00u

static FILE *s_fp, *s_fd;
static unsigned s_ndump;

void *loc_aim_diag_file(const char *name)
{
    char path[600];
    FILE *f = NULL;
    if (!g_cfg.loc_replay_tick[0] && !g_cfg.loc_steps[0]) {
        return NULL; /* DIAG nur in Testlaeufen mit Testfolge (keine Aufzeichnung echter Spielerlaeufe) */
    }
    sprintf_s(path, sizeof path, "%s/%s", hcfg_out_dir(), name);
    f = _fsopen(path, "ab", _SH_DENYNO); /* waehrend des Laufs lesbar */
    return f;
}

/* DIAG loc_aim_diag Bit 1: eigener Spielerblock je Live-Tick (nur Spielzustand, keine Eingaben);
 * Bit 4: ganzes .data in den Ticks loc_aim_diag_from .. +loc_aim_diag_n (Slot). */
static void la_diag_tick(int slot)
{
    u32 hdr[4];
    u32 pl = 0xFFFFFFFFu;
    __try {
        pl = *(volatile const u32 *)(uintptr_t)LA_PLAYER;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }
    if (pl >= 10u) {
        return;
    }
    hdr[0] = 0x4D49414Cu; /* "LAIM" */
    hdr[1] = hooks_frame_count();
    hdr[2] = (u32)slot;
    hdr[3] = pl;
    if ((g_cfg.loc_aim_diag & 1) && s_ndump < 20000u) {
        if (!s_fp) {
            s_fp = (FILE *)loc_aim_diag_file("locaim_player.bin");
        }
        if (s_fp) {
            __try {
                fwrite(hdr, sizeof hdr, 1, s_fp);
                fwrite((const void *)(uintptr_t)(LA_PBLOCK + pl * LA_PSTRIDE), LA_PSTRIDE, 1, s_fp);
                s_ndump++;
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
    }
    if ((g_cfg.loc_aim_diag & 4) && g_cfg.loc_aim_diag_n > 0 && slot >= g_cfg.loc_aim_diag_from && slot < g_cfg.loc_aim_diag_from + g_cfg.loc_aim_diag_n) {
        if (!s_fd) {
            s_fd = (FILE *)loc_aim_diag_file("locaim_data.bin");
        }
        if (s_fd) {
            __try {
                fwrite(hdr, sizeof hdr, 1, s_fd);
                fwrite((const void *)(uintptr_t)LA_DATA0, LA_DATA1 - LA_DATA0, 1, s_fd);
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
            fflush(s_fd);
        }
    }
}

/* ---- Vorhersage (loc_local_aim) ---- */
static loc_aim_pub_t s_pub[2];
static volatile LONG s_pub_seq;
static unsigned s_st_n, s_st_ok, s_st_nmax, s_st_hist[5];
static double s_st_sum, s_st_max, s_st_asum, s_st_amax;
static unsigned s_st_t0;

static int la_read(la_state_t *s, u32 *pl_out)
{
    u32 pl, b;
    __try {
        pl = *(volatile const u32 *)(uintptr_t)LA_PLAYER;
        if (pl >= 10u) {
            return 0;
        }
        b = LA_VT0 + pl * LA_PSTRIDE;
        s->yt = *(volatile const float *)(uintptr_t)(b + 0x40Cu);
        s->pt = *(volatile const float *)(uintptr_t)(b + 0x410u);
        s->ys = *(volatile const float *)(uintptr_t)(b + 0x404u);
        s->ps = *(volatile const float *)(uintptr_t)(b + 0x408u);
        s->zoom = *(volatile const float *)(uintptr_t)(b + 0x414u);
        s->ax = *(volatile const float *)(uintptr_t)(b + 0x27Cu);
        s->ay = *(volatile const float *)(uintptr_t)(b + 0x278u);
        s->arate = *(volatile const float *)(uintptr_t)(b + 0x270u);
        s->f94 = *(volatile const u32 *)(uintptr_t)(b + 0x94u);
        s->f98 = *(volatile const u32 *)(uintptr_t)(b + 0x98u);
        s->fa0 = *(volatile const u32 *)(uintptr_t)(b + 0xA0u);
        s->inv_sy = *(volatile const short *)(uintptr_t)(b + 0x53Cu) == 1;
        s->inv_ay = *(volatile const short *)(uintptr_t)(b + 0x53Au) == 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    *pl_out = pl;
    return 1;
}

static void la_publish(const loc_aim_pub_t *v)
{
    LONG q = s_pub_seq + 1;
    s_pub[q & 1] = *v;
    s_pub[q & 1].seq = (uint32_t)q;
    InterlockedExchange(&s_pub_seq, q);
}

static int la_copy(loc_aim_pub_t *out);
int loc_aim_get(loc_aim_pub_t *out)
{
    if (!g_cfg.loc_local_aim || !g_sba_loc) {
        return 0;
    }
    return la_copy(out);
}
int loc_aim_peek(loc_aim_pub_t *out)
{
    memset(out, 0, sizeof *out);
    la_copy(out);
    return out->seq != 0u;
}
static int la_copy(loc_aim_pub_t *out)
{
    LONG q, q2;
    int k;
    for (k = 0; k < 3; k++) {
        q = s_pub_seq;
        if (!q) {
            return 0;
        }
        *out = s_pub[q & 1];
        q2 = s_pub_seq;
        if (q2 == q || q2 == q + 1) { /* q + 1 schreibt den anderen Platz */
            return out->ok;
        }
    }
    return 0;
}

static void la_stat(const loc_aim_pub_t *v)
{
    unsigned now = GetTickCount();
    s_st_n++;
    if (v->ok) {
        double a = fabs((double)v->dys) + fabs((double)v->dps), b = fabs((double)v->dax) + fabs((double)v->day);
        s_st_ok++;
        s_st_sum += a; if (a > s_st_max) s_st_max = a;
        s_st_asum += b; if (b > s_st_amax) s_st_amax = b;
        s_st_hist[v->n < 4 ? v->n : 4]++;
        if ((unsigned)v->n > s_st_nmax) s_st_nmax = (unsigned)v->n;
    }
    if (!s_st_t0) s_st_t0 = now;
    if (now - s_st_t0 >= 10000u) {
        if (g_cfg.loc_aim_diag & 16)
            HLOG_I("LOCAIM: Ticks=%u gueltig=%u Saetze 0/1/2/3/4+=%u/%u/%u/%u/%u | Sicht-Delta mittel %.4f max %.4f rad | "
                   "Arm-Delta mittel %.4f max %.4f rad",
                   s_st_n, s_st_ok, s_st_hist[0], s_st_hist[1], s_st_hist[2], s_st_hist[3], s_st_hist[4],
                   s_st_ok ? s_st_sum / s_st_ok : 0.0, s_st_max, s_st_ok ? s_st_asum / s_st_ok : 0.0, s_st_amax);
        s_st_n = s_st_ok = s_st_nmax = 0;
        memset(s_st_hist, 0, sizeof s_st_hist);
        s_st_sum = s_st_max = s_st_asum = s_st_amax = 0.0;
        s_st_t0 = now;
    }
}

/* W394: Poll des juengsten Satzes, Zeit, Spanne bis zum naechsten Poll (Mittel des Tickabstands minus Abstand Poll ->
 * Veroeffentlichung); DIAG Bit 2: Umrechnung Block -> Satz pruefen (nur Zaehler). */
static void la_vpf_meta(loc_aim_pub_t *v)
{
    static long long s_last, s_f;
    static double s_tp = 50.0, s_dl = 5.0;
    LARGE_INTEGER q;
    long long tp;
    double dt;
    QueryPerformanceCounter(&q);
    if (!s_f) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); s_f = f.QuadPart; }
    v->poll = loc_vpf_poll_seq();
    v->tq = q.QuadPart;
    if (s_last) {
        dt = (double)(q.QuadPart - s_last) * 1000.0 / (double)s_f;
        if (dt > 20.0 && dt < 150.0) s_tp += 0.05 * (dt - s_tp);
    }
    s_last = q.QuadPart;
    tp = loc_vpf_poll_time();
    if (tp) {
        dt = (double)(q.QuadPart - tp) * 1000.0 / (double)s_f;
        if (dt >= 0.0 && dt < 40.0) s_dl += 0.05 * (dt - s_dl);
    }
    v->wspan_ms = (float)(s_tp - s_dl < 10.0 ? 10.0 : s_tp - s_dl);
    v->tick_ms = (float)s_tp; /* W505 */
    if ((g_cfg.loc_hud_diag & 2) && v->have_pst && (g_cfg.loc_replay_tick[0] || g_cfg.loc_steps[0])) {
        /* DIAG(W394, nur Testfolge): Umrechnung Block -> Satz je Achse pruefen (Zaehler; erste Abweichungen als Paar) */
        static unsigned n, ok[4], bad[4], nlog, seen[4][8];
        static int smn[3] = {127, 127, 127}, smx[3] = {-128, -128, -128};
        static float ysmn = 99.0f, ysmx = -99.0f;
        static long long t0;
        uint8_t fin[4];
        int k;
        if (loc_vpf_fin(v->poll, fin)) {
            n++;
            if ((int8_t)fin[2] < smn[0]) smn[0] = (int8_t)fin[2]; /* W396 DIAG: Spanne Sicht im Block / Satz / Kopf */
            if ((int8_t)fin[2] > smx[0]) smx[0] = (int8_t)fin[2];
            if ((int8_t)fin[3] < smn[1]) smn[1] = (int8_t)fin[3];
            if ((int8_t)fin[3] > smx[1]) smx[1] = (int8_t)fin[3];
            if ((int8_t)v->last_in[12] < smn[2]) smn[2] = (int8_t)v->last_in[12];
            if ((int8_t)v->last_in[12] > smx[2]) smx[2] = (int8_t)v->last_in[12];
            if (v->ys < ysmn) ysmn = v->ys;
            if (v->ys > ysmx) ysmx = v->ys;
            for (k = 0; k < 4; k++) {
                uint8_t ex4[4];
                int want, got = (int8_t)v->last_in[10 + k];
                lh_axes_to_frame(fin[0], fin[1], (int8_t)fin[2], (int8_t)fin[3], ex4);
                want = (int8_t)ex4[k];
                if (want == got) ok[k]++;
                else {
                    bad[k]++;
                    if (nlog < 96u && !(seen[k][fin[k] >> 5] & (1u << (fin[k] & 31u)))) { /* je Achse und Wert einmal */
                        seen[k][fin[k] >> 5] |= 1u << (fin[k] & 31u);
                        nlog++;
                        HLOG_I("LOCVPF conv: Achse %d Block %u -> Satz %d (erwartet %d)", k, fin[k], got, want);
                    }
                }
            }
        }
        if (!t0) t0 = q.QuadPart;
        if (q.QuadPart - t0 > 10 * s_f) {
            HLOG_I("LOCVPF: Polls=%u Umrechnung ok/falsch Ziel x %u/%u y %u/%u Sicht x %u/%u y %u/%u | Spanne %.1f ms (Tick %.1f, Poll->Ruhepunkt %.1f)",
                   n, ok[0], bad[0], ok[1], bad[1], ok[2], bad[2], ok[3], bad[3], v->wspan_ms, s_tp, s_dl);
            HLOG_I("LOCVPF Sicht: Block x %d..%d y %d..%d | Satz x %d..%d | Kopf-Gier sim %.3f..%.3f rad", smn[0], smx[0],
                   smn[1], smx[1], smn[2], smx[2], ysmn, ysmx);
            smn[0] = smn[1] = smn[2] = 127;
            smx[0] = smx[1] = smx[2] = -128;
            ysmn = 99.0f;
            ysmx = -99.0f;
            t0 = q.QuadPart;
            n = 0;
            memset(ok, 0, sizeof ok);
            memset(bad, 0, sizeof bad);
        }
    }
}

/* ---- W613 LS-INSTANT-LOOK: Vorgriff im Lockstep ---- */
static lsil_t s_lsil;
static int s_ls_wprev = -1;
static volatile LONG s_ls_hud_on, s_ls_hud_ms; /* F3: Vorgriff aktiv, Vorsprung (ms) */
/* Messung je 10 s (nur Werte, keine Eingaben) */
static unsigned s_ls_n, s_ls_ok, s_ls_nsum, s_ls_nmax, s_ls_corr, s_ls_chk, s_ls_off[8];
/* W613: Pruefung des verrechneten Ticks (lsil_validate) - geprueft, Abweichung Sicht/Arm, Ticks eingefroren Sicht/Arm */
static unsigned s_ls_val, s_ls_mis_v, s_ls_mis_a, s_ls_frz_v, s_ls_frz_a;
static la_state_t s_lv_prev;
static uint8_t s_lv_first[14];
static int s_lv_have, s_lv_r, s_lv_pre, s_lv_blk_v, s_lv_blk_a;
static int s_ls_same;           /* W613: Ruhepunkt ohne neuen Tick (Stau-Bild) - nichts neu veroeffentlichen */
static unsigned s_ls_same_n;    /* Stau-Bilder je 10 s */
static unsigned s_play_n;       /* W761: Ruhepunkte in der Wiedergabe (Spielmodus 2) ohne Vorgriff je 10 s */
static unsigned s_ls_multi;     /* Ticks mit mehreren neuen Saetzen, geglaettet */
static u32 s_lv_tick;
static double s_ls_vsum, s_ls_vmax, s_ls_asum, s_ls_amax, s_ls_cmax, s_ls_emax;
static unsigned s_ls_t0;

static int la_ls_on(void)
{
    return g_cfg.loc_ls_instant_look && g_cfg.loc_local_aim;
}

/* Eigene ausstehende Saetze: entnommener, noch nicht verrechneter Satz (Stau) + Ring [Lese, Schreib). Rueckgabe Zahl,
 * -1 = nicht lesbar (*why: 2 Platz/Spieler, 4 Ring unplausibel, 5 zu viele, 6 Schlitz leer, 7 Zugriff). */
static int la_ls_pending(u32 pl, uint8_t out[][14], int max, int *w_out, int *r_out, int *pre_out, int *why)
{
    int k = 0, i, r, w, flag, cnt;
    __try {
        u32 self = *(volatile const u32 *)(uintptr_t)LA_LS_SELF, b;
        if (self >= 10u || self != pl) { *why = 2; return -1; }
        b = LA_LS_RING + self * LA_LS_RSTRIDE;
        r = *(volatile const short *)(uintptr_t)b;
        w = *(volatile const short *)(uintptr_t)(b + 2u);
        flag = *(volatile const uint8_t *)(uintptr_t)(b + 4u);
        cnt = lsil_ring_count(r, w, flag);
        if (cnt < 0) { *why = 4; return -1; }
        if (*(volatile const u32 *)(uintptr_t)LA_LS_TAKEN & (1u << self)) { /* Stau: schon entnommen, noch nicht verrechnet */
            u32 cur = *(volatile const u32 *)(uintptr_t)LA_LS_CUR & 1u;
            memcpy(out[k++], (const void *)(uintptr_t)(LA_LS_TAKEBUF + ((cur ^ 1u) * 10u + self) * 14u), 14);
        }
        if (k + cnt > max) { *why = 5; return -1; }
        for (i = 0; i < cnt; i++) {
            u32 sl = b + 8u + (u32)((r + i) & 127) * 0x1Cu;
            if (!(*(volatile const u32 *)(uintptr_t)sl & 1u)) { *why = 6; return -1; }
            memcpy(out[k++], (const void *)(uintptr_t)(sl + 0xCu), 14);
        }
        *w_out = w;
        *r_out = r;
        *pre_out = k - cnt; /* 1 = entnommener Satz davor */
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *why = 7;
        return -1;
    }
    return k;
}

static void la_ls_stat(void)
{
    unsigned now = GetTickCount();
    if (!s_ls_t0) s_ls_t0 = now;
    if (now - s_ls_t0 < 10000u) return;
    if (s_ls_n || s_play_n) {
        const double dg = 180.0 / LA_PI;
        HLOG_I("LOCLSIL: Ruhepunkte=%u Vorgriff=%u Saetze mittel %.2f max %u | Anzeige-Simulation Sicht mittel %.3f max %.3f Grad, "
               "Arm mittel %.3f max %.3f Grad | Nachfuehren: geprueft=%u Abweichungen=%u (max %.3f Grad), Versatz max %.3f Grad | "
               "aus: Sonderpfad=%u Platz=%u Ring=%u Schritt=%u Rest=%u | Tick-Pruefung=%u Abweichung Sicht/Arm=%u/%u "
               "eingefroren Sicht/Arm=%u/%u Stau-Bilder=%u Mehrschritt geglaettet=%u | Wiedergabe ohne Vorgriff=%u",
               s_ls_n, s_ls_ok, s_ls_ok ? (double)s_ls_nsum / s_ls_ok : 0.0, s_ls_nmax,
               s_ls_ok ? s_ls_vsum / s_ls_ok * dg : 0.0, s_ls_vmax * dg, s_ls_ok ? s_ls_asum / s_ls_ok * dg : 0.0,
               s_ls_amax * dg, s_ls_chk, s_ls_corr, s_ls_cmax * dg, s_ls_emax * dg, s_ls_off[1], s_ls_off[2],
               s_ls_off[4] + s_ls_off[5] + s_ls_off[6], s_ls_off[3], s_ls_off[7], s_ls_val, s_ls_mis_v, s_ls_mis_a,
               s_ls_frz_v, s_ls_frz_a, s_ls_same_n, s_ls_multi, s_play_n);
    }
    s_play_n = 0;
    s_ls_val = s_ls_mis_v = s_ls_mis_a = s_ls_frz_v = s_ls_frz_a = s_ls_same_n = s_ls_multi = 0;
    s_ls_n = s_ls_ok = s_ls_nsum = s_ls_nmax = s_ls_corr = s_ls_chk = 0;
    memset(s_ls_off, 0, sizeof s_ls_off);
    s_ls_vsum = s_ls_vmax = s_ls_asum = s_ls_amax = s_ls_cmax = s_ls_emax = 0.0;
    s_ls_t0 = now;
}

/* Spiel-Thread am Ruhepunkt (vor dem Feld-Warten): Vorhersage aus dem eigenen Ring, Versatz nachfuehren. */
static void la_ls_predict(loc_aim_pub_t *v)
{
    static uint8_t pend[LSIL_MAX + 1][14];
    la_state_t s0, s, o;
    u32 pl = 0;
    int n, w = 0, rr = 0, pre = 0, knew = -1, i, why = 1, frz = 0;
    double corr, a, b;
    s_ls_n++;
    s_ls_same = 0;
    if (!la_read(&s0, &pl) || !la_can(&s0)) goto off;
    n = la_ls_pending(pl, pend, LSIL_MAX, &w, &rr, &pre, &why);
    if (n < 0) goto off;
    { /* W613: verrechneten Tick pruefen - genau ein eigener Satz verrechnet und der Takt um eins weiter */
        u32 tk = 0;
        int applied;
        __try { tk = *(volatile const u32 *)(uintptr_t)0x3070F4u; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        applied = s_lv_have ? s_lv_pre + ((rr - s_lv_r) & 127) - pre : -1;
        /* Stau-Bild: Takt steht, Ring unveraendert - die Vorschau je Bild laeuft mit der alten Veroeffentlichung weiter
         * (neu veroeffentlicht begann ihre Rampe jedes Bild von vorn: Ruecksprung bis zu einem Tick-Schritt) */
        /* (auch wenn der eigene Satz in diesem Stau schon entnommen wurde: er steht dann davor, die Liste ist dieselbe) */
        s_ls_same = s_lv_have && s_lsil.have_prev && tk == s_lv_tick && w == s_ls_wprev;
        if (s_lv_have && applied == 1 && tk == s_lv_tick + 1u) {
            int m = lsil_validate(&s_lv_prev, s_lv_first, &s0);
            s_ls_val++;
            if (m & LSIL_FRZ_VIEW) { s_ls_mis_v++; s_lv_blk_v = LSIL_HOLD; }
            else if (s_lv_blk_v > 0) s_lv_blk_v--;
            if (m & LSIL_FRZ_ARM) { s_ls_mis_a++; s_lv_blk_a = LSIL_HOLD; }
            else if (s_lv_blk_a > 0) s_lv_blk_a--;
        }
        s_lv_prev = s0;
        s_lv_r = rr;
        s_lv_pre = pre;
        s_lv_tick = tk;
        s_lv_have = n > 0;
        if (n > 0) memcpy(s_lv_first, pend[0], 14);
        frz = (s_lv_blk_v > 0 ? LSIL_FRZ_VIEW : 0) | (s_lv_blk_a > 0 ? LSIL_FRZ_ARM : 0);
        if (s_ls_same) { s_ls_same_n++; la_ls_stat(); return; }
        if (frz & LSIL_FRZ_VIEW) s_ls_frz_v++;
        if (frz & LSIL_FRZ_ARM) s_ls_frz_a++;
    }
    s = s0;
    for (i = 0; i < n; i++) {
        if (!la_step(&s, pend[i])) { why = 3; goto off; } /* Stick-Klick: Spiel setzt die Sicht zurueck */
    }
    if (s_ls_wprev >= 0) knew = (w - s_ls_wprev) & 127;
    s_ls_wprev = w;
    lsil_freeze_apply(&s, &s0, frz); /* Gruppen, deren Gesetz den letzten Tick nicht erklaerte: simulierter Stand */
    i = lsil_tick(&s_lsil, &s, (const uint8_t(*)[14])pend, n, knew, g_cfg.loc_ls_il_settle, frz, &o, &corr);
    if (i & 1) s_ls_chk++;
    if (i & 2) s_ls_multi++; /* mehrere neue Saetze geglaettet */
    if (g_cfg.loc_aim_diag & 64) { /* DIAG(W613, nur Testfolge): je Ruhepunkt Ring/Takt/Zustand/Vorhersage - keine Saetze */
        static FILE *fd;
        struct {
            u32 magic, gframe, tick, steps;
            int n, knew, r, w, flag, taken, cur, pad;
            float corr, e[4], s0[8], P[4];
            u32 f94, f98, fa0, frz;
            long long q; /* QPC (Zuordnung zu locvpf_rep.bin) */
        } rec;
        memset(&rec, 0, sizeof rec);
        if (!fd) fd = (FILE *)loc_aim_diag_file("locls_diag.bin");
        if (fd) {
            __try {
                u32 self = *(volatile const u32 *)(uintptr_t)LA_LS_SELF, b = LA_LS_RING + self * LA_LS_RSTRIDE;
                rec.r = *(volatile const short *)(uintptr_t)b;
                rec.flag = *(volatile const uint8_t *)(uintptr_t)(b + 4u);
                rec.taken = (int)*(volatile const u32 *)(uintptr_t)LA_LS_TAKEN;
                rec.cur = (int)*(volatile const u32 *)(uintptr_t)LA_LS_CUR;
                rec.tick = *(volatile const u32 *)(uintptr_t)0x3070F4u;
                rec.steps = *(volatile const u32 *)(uintptr_t)0x306944u;
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
            rec.magic = 0x4C534C44u; /* "DLSL" */
            rec.gframe = hooks_frame_count();
            rec.n = n; rec.knew = knew; rec.w = w; rec.frz = (u32)frz;
            { LARGE_INTEGER qq; QueryPerformanceCounter(&qq); rec.q = qq.QuadPart; }
            rec.corr = (float)corr;
            for (i = 0; i < 4; i++) rec.e[i] = (float)s_lsil.e[i];
            rec.s0[0] = (float)s0.ys; rec.s0[1] = (float)s0.ps; rec.s0[2] = (float)s0.ax; rec.s0[3] = (float)s0.ay;
            rec.s0[4] = (float)s0.yt; rec.s0[5] = (float)s0.pt; rec.s0[6] = (float)s0.arate; rec.s0[7] = (float)s0.zoom;
            rec.P[0] = (float)s.ys; rec.P[1] = (float)s.ps; rec.P[2] = (float)s.ax; rec.P[3] = (float)s.ay;
            rec.f94 = s0.f94; rec.f98 = s0.f98; rec.fa0 = s0.fa0;
            fwrite(&rec, sizeof rec, 1, fd);
        }
    }
    v->ok = 1;
    v->n = n;
    if (n > 0) { /* W394: Basis fuer den Zusatz-Schritt je Bild (Vorschau-Satz wie im Rollback) */
        v->pst = o;
        v->have_pst = 1;
        memcpy(v->last_in, pend[n - 1], 14);
    }
    v->lsfrz = frz; /* Vorschau je Bild: eingefrorene Gruppen nicht weiterdrehen */
    for (i = 0; i < 4; i++) v->lsde[i] = (float)s_lsil.de[i]; /* Abbau ueber den Tick ausblenden */
    /* keine Zielhilfe-Basis (have_bst = 0): Verhalten im Lockstep unveraendert */
    v->dys = (float)la_wrap(o.ys - s0.ys);
    v->dps = (float)la_wrap(o.ps - s0.ps);
    v->dax = (float)la_wrap(o.ax - s0.ax);
    v->day = (float)la_wrap(o.ay - s0.ay);
    v->ys = (float)s0.ys; v->ps = (float)s0.ps; v->ax = (float)s0.ax; v->ay = (float)s0.ay;
    v->yt = (float)s0.yt; v->pt = (float)s0.pt;
    s_ls_ok++;
    s_ls_nsum += (unsigned)n;
    if ((unsigned)n > s_ls_nmax) s_ls_nmax = (unsigned)n;
    a = sqrt((double)v->dys * v->dys + (double)v->dps * v->dps);
    b = sqrt((double)v->dax * v->dax + (double)v->day * v->day);
    s_ls_vsum += a; if (a > s_ls_vmax) s_ls_vmax = a;
    s_ls_asum += b; if (b > s_ls_amax) s_ls_amax = b;
    if (corr > 0.0) { s_ls_corr++; if (corr > s_ls_cmax) s_ls_cmax = corr; }
    a = lsil_absmax4(s_lsil.e);
    if (a > s_ls_emax) s_ls_emax = a;
    InterlockedExchange(&s_ls_hud_on, 1);
    InterlockedExchange(&s_ls_hud_ms, n * 50);
    la_ls_stat();
    return;
off:
    if (why < 0 || why > 7) why = 7;
    s_ls_off[why]++;
    lsil_reset(&s_lsil);
    s_ls_wprev = -1;
    s_lv_have = 0;
    InterlockedExchange(&s_ls_hud_on, 0);
    la_ls_stat();
}

int loc_aim_ls_hud(int *ms)
{
    if (!la_ls_on() || !g_sba_loc) return 0;
    *ms = (int)s_ls_hud_ms;
    return s_ls_hud_on ? 1 : 2;
}

static void la_predict(const void *rbc, int ls)
{
    loc_aim_pub_t v;
    la_state_t s0, s;
    uint8_t pend[16][RBI_IN];
    u32 pl = 0, mode = 0;
    int n = 0, i, own;
    memset(&v, 0, sizeof v);
    v.gframe = hooks_frame_count();
    __try { mode = *(volatile const u32 *)(uintptr_t)LA_GAME_MODE; } __except (EXCEPTION_EXECUTE_HANDLER) { mode = 0; }
    own = la_mode_predicts(mode); /* W761 (#240): Wiedergabe -> kein Vorgriff, leere Veroeffentlichung (v.ok = 0) */
    if (own && rbc && la_read(&s0, &pl) && la_can(&s0)) {
        n = rbi_own_pending((const rbi_t *)rbc, pend, 16);
        s = s0;
        v.ok = 1;
        for (i = 0; i < n; i++) {
            if (!la_step(&s, pend[i])) {
                v.ok = 0;
                break;
            }
        }
        if (v.ok) {
            v.n = n;
            v.bst = s; /* W442: Basis der Zielhilfe (auch n = 0) */
            v.have_bst = 1;
            if (n > 0) { /* W394: Basis fuer den Zusatz-Schritt je Bild */
                v.pst = s;
                v.have_pst = 1;
                memcpy(v.last_in, pend[n - 1], 14);
            }
            v.dys = (float)la_wrap(s.ys - s0.ys);
            v.dps = (float)la_wrap(s.ps - s0.ps);
            v.dax = (float)la_wrap(s.ax - s0.ax);
            v.day = (float)la_wrap(s.ay - s0.ay);
        }
        v.ys = (float)s0.ys; v.ps = (float)s0.ps; v.ax = (float)s0.ax; v.ay = (float)s0.ay;
        v.yt = (float)s0.yt; v.pt = (float)s0.pt;
    } else if (own && !rbc && ls && la_ls_on()) { /* W613: Lockstep-Mission - Vorgriff aus dem eigenen Ring */
        la_ls_predict(&v);
        if (s_ls_same) return; /* W613: Stau-Bild - alte Veroeffentlichung gilt weiter */
    }
    if (rbc || !ls || !own) { /* W613: Rollback bzw. Aushandlung, W761: Wiedergabe - kein Vorgriff aus dem Ring */
        if (!own) { s_play_n++; la_ls_stat(); }
        s_ls_same = 0;
        if (s_lsil.have_prev) { lsil_reset(&s_lsil); s_ls_wprev = -1; s_lv_have = 0; }
        InterlockedExchange(&s_ls_hud_on, 0);
    }
    la_vpf_meta(&v);
    la_publish(&v);
    la_stat(&v);
    if (g_cfg.loc_aim_diag & 32) { /* DIAG(W376): Zeit + Delta je Ruhepunkt (Messung Latenz/Nachziehen) */
        static FILE *fp;
        LARGE_INTEGER q;
        if (!fp) {
            fp = (FILE *)loc_aim_diag_file("locaim_pub.bin");
        }
        if (fp) {
            QueryPerformanceCounter(&q);
            fwrite(&q, 8, 1, fp);
            fwrite(&s_pub[s_pub_seq & 1], sizeof(loc_aim_pub_t), 1, fp);
            fflush(fp);
        }
    }
}

void loc_aim_game_tick(int replay, int slot, const void *rbc, int ls)
{
    if (!g_sba_loc || replay) {
        return;
    }
    if (g_cfg.loc_aim_diag & 5) {
        la_diag_tick(slot);
    }
    if (g_cfg.loc_local_aim || (g_cfg.loc_aim_diag & 16) || g_cfg.aim_assist) { /* W442: Basis der Zielhilfe */
        la_predict(rbc, ls);
    }
}
