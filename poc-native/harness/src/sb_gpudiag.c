/* sb_gpudiag.c - W707 NET-POLISH (gpu_lost): letzte GPU-Arbeit fuer den Bericht beim Geraeteverlust (sb_gpudiag.h). */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "sb_gpudiag.h"

static const char *const k_ph[SB_GPH_N] = {"-", "frame", "post-processing", "present"};
static const char *const k_pat[SB_GPP_N] = {"-", "hang", "shader", "upload", "sudden"};

void sb_gpd_reset(sb_gpd *g)
{
    memset(g, 0, sizeof *g);
}

void sb_gpd_present_at(sb_gpd *g, double t_before, double t_after)
{
    unsigned k = g->n % SB_GPD_RING;
    double d = t_after - t_before;
    g->t_ms[k] = t_after;
    g->pres_ms[k] = (float)(d < 0.0 ? 0.0 : d);
    g->n++;
    g->ph = SB_GPH_FRAME;
    g->ph_at = t_after;
}

void sb_gpd_phase_at(sb_gpd *g, int ph, double t)
{
    if (ph <= SB_GPH_NONE || ph >= SB_GPH_N) return;
    g->ph = ph;
    g->ph_at = t;
}

void sb_gpd_shader_at(sb_gpd *g, double t)
{
    g->shader_at = t > 0.0 ? t : 1.0;
    g->shader_n++;
}

void sb_gpd_upload_at(sb_gpd *g, unsigned bytes, double t)
{
    if (bytes < SB_GPD_BIG_UPLOAD) return;
    g->upload_at = t > 0.0 ? t : 1.0;
    g->upload_bytes = bytes;
    g->upload_n++;
}

int sb_gpd_pattern(const sb_gpd *g, double t, double *since_ms, double *max_ms)
{
    double since = -1.0, mx = 0.0;
    unsigned i, n = g->n < SB_GPD_RING ? g->n : SB_GPD_RING;
    if (g->n) {
        since = t - g->t_ms[(g->n - 1u) % SB_GPD_RING];
        if (since < 0.0) since = 0.0;
        mx = since;
        for (i = 1; i < n; i++) { /* Abstaende innerhalb der letzten 10 s */
            double a = g->t_ms[(g->n - i) % SB_GPD_RING], b = g->t_ms[(g->n - i - 1u) % SB_GPD_RING];
            if (t - a > 10000.0) break;
            if (a - b > mx) mx = a - b;
        }
    }
    if (since_ms) *since_ms = since;
    if (max_ms) *max_ms = mx;
    if (!g->n) return SB_GPP_NONE;
    { /* langes letztes Bild: Luecke bis jetzt, letzter Abstand oder der (scheiternde) Present-Aufruf selbst */
        unsigned l = (g->n - 1u) % SB_GPD_RING;
        double last_gap = g->n > 1 ? g->t_ms[l] - g->t_ms[(g->n - 2u) % SB_GPD_RING] : 0.0;
        if (since >= SB_GPD_HANG_MS || last_gap >= SB_GPD_HANG_MS || g->pres_ms[l] >= (float)SB_GPD_HANG_MS)
            return SB_GPP_HANG;
    }
    if (g->shader_at > 0.0 && t - g->shader_at <= SB_GPD_RECENT_MS) return SB_GPP_SHADER;
    if (g->upload_at > 0.0 && t - g->upload_at <= SB_GPD_RECENT_MS) return SB_GPP_UPLOAD;
    return SB_GPP_SUDDEN;
}

const char *sb_gpd_pattern_name(int p) { return p > 0 && p < SB_GPP_N ? k_pat[p] : NULL; }
const char *sb_gpd_phase_name(int ph) { return ph > 0 && ph < SB_GPH_N ? k_ph[ph] : "-"; }

int sb_gpd_format(const sb_gpd *g, double t, int lost, char *o, int cap)
{
    double since, mx;
    int p = sb_gpd_pattern(g, t, &since, &mx), w, k;
    unsigned i, n = g->n < SB_GPD_RING ? g->n : SB_GPD_RING;
    float pmax = 0.0f;
    if (!o || cap <= 0) return 0;
    for (i = 0; i < n && i < 60u; i++) { /* laengster Present-Aufruf der letzten 60 Bilder */
        float d = g->pres_ms[(g->n - 1u - i) % SB_GPD_RING];
        if (d > pmax) pmax = d;
    }
    w = _snprintf_s(o, (size_t)cap, _TRUNCATE,
                    "%s%s%sphase %s for %.0f ms; frames %u, last frame %.0f ms ago, longest frame gap (10 s) %.0f ms, "
                    "longest present call (60 frames) %.1f ms; last frame gaps (ms):",
                    lost ? "pattern " : "", lost ? (sb_gpd_pattern_name(p) ? sb_gpd_pattern_name(p) : "-") : "", lost ? "; " : "",
                    sb_gpd_phase_name(g->ph),
                    g->ph_at > 0.0 ? t - g->ph_at : -1.0, g->n, since, mx, (double)pmax);
    if (w < 0) return (int)strlen(o);
    for (k = 1; k <= 8 && (unsigned)k < n; k++) {
        double a = g->t_ms[(g->n - (unsigned)k) % SB_GPD_RING], b = g->t_ms[(g->n - (unsigned)k - 1u) % SB_GPD_RING];
        int r = _snprintf_s(o + w, (size_t)(cap - w), _TRUNCATE, " %.0f", a - b);
        if (r < 0) return (int)strlen(o);
        w += r;
    }
    {
        int r = _snprintf_s(o + w, (size_t)(cap - w), _TRUNCATE,
                            "; shader compiles %u (last %.0f ms ago), big texture uploads %u (last %.0f ms ago, %u KB)",
                            g->shader_n, g->shader_at > 0.0 ? t - g->shader_at : -1.0, g->upload_n,
                            g->upload_at > 0.0 ? t - g->upload_at : -1.0, g->upload_bytes / 1024u);
        if (r < 0) return (int)strlen(o);
        w += r;
    }
    return w;
}

/* ------------------------------------------------------------------ Spiel (global) */
static sb_gpd s_g;
static double s_inv; /* ms je QPC-Takt */

static double gpd_ms(long long q)
{
    if (s_inv <= 0.0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        s_inv = f.QuadPart > 0 ? 1000.0 / (double)f.QuadPart : 0.001;
    }
    return (double)q * s_inv;
}

static double gpd_now(void)
{
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return gpd_ms(q.QuadPart);
}

void sb_gpudiag_present(long long q_before, long long q_after) { sb_gpd_present_at(&s_g, gpd_ms(q_before), gpd_ms(q_after)); }
void sb_gpudiag_phase(int ph) { sb_gpd_phase_at(&s_g, ph, gpd_now()); }
void sb_gpudiag_shader(void) { sb_gpd_shader_at(&s_g, gpd_now()); }
void sb_gpudiag_upload(unsigned bytes)
{
    if (bytes >= SB_GPD_BIG_UPLOAD) sb_gpd_upload_at(&s_g, bytes, gpd_now());
}
int sb_gpudiag_pattern(double *since_ms, double *max_ms) { return sb_gpd_pattern(&s_g, gpd_now(), since_ms, max_ms); }
int sb_gpudiag_format(int lost, char *o, int cap) { return sb_gpd_format(&s_g, gpd_now(), lost, o, cap); }
