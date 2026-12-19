/* sb_perfrep_core.c - W768 PERF-REPORT: reiner Kern des Leistungsberichts (Beschreibung s. sb_perfrep_core.h). */
#define _CRT_RAND_S
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "sb_perfrep_core.h"
#include "sb_crashtel.h" /* sbct_path, sbct_clean_ver */

/* ------------------------------------------------------------------ Histogramm */
/* Faecher: 0-50 ms je 0,5 ms (100), 50-250 ms je 5 ms (40), 250-1000 ms je 50 ms (15), >= 1000 ms (1) */
int sbpr_bin(double ft)
{
    if (!(ft >= 0.0)) return 0;
    if (ft < 50.0) return (int)(ft * 2.0);
    if (ft < 250.0) return 100 + (int)((ft - 50.0) / 5.0);
    if (ft < 1000.0) return 140 + (int)((ft - 250.0) / 50.0);
    return SBPR_NB - 1;
}

double sbpr_bin_ms(int b)
{
    if (b < 0) b = 0;
    if (b < 100) return 0.5 * b + 0.25;
    if (b < 140) return 50.0 + 5.0 * (b - 100) + 2.5;
    if (b < SBPR_NB - 1) return 250.0 + 50.0 * (b - 140) + 25.0;
    return 1500.0;
}

void sbpr_acc_frame(sbpr_acc *a, double ft, double pres, unsigned held, double tgt)
{
    if (!(ft > 0.0) || ft > 600000.0) return;
    a->hist[sbpr_bin(ft)]++;
    a->frames++;
    a->held += held;
    a->ft_sum += ft;
    a->tgt_sum += tgt > 0.0 ? tgt : ft;
    a->pres_sum += pres > 0.0 ? pres : 0.0;
    if (ft > 50.0) a->sp50++;
    if (ft > 100.0) a->sp100++;
    if (ft > 250.0) a->sp250++;
}

void sbpr_acc_tick(sbpr_acc *a, double period, double busy, double game, double render, double interp, double pres)
{
    if (!(period > 0.0) || period > 10000.0) return;
    a->ticks++;
    a->t_period += period;
    a->t_busy += busy > 0.0 ? busy : 0.0;
    a->t_game += game > 0.0 ? game : 0.0;
    a->t_render += render > 0.0 ? render : 0.0;
    a->t_interp += interp > 0.0 ? interp : 0.0;
    a->t_pres += pres > 0.0 ? pres : 0.0;
}

void sbpr_acc_gpu(sbpr_acc *a, double ms)
{
    if (!(ms >= 0.0) || ms > 10000.0) return;
    a->gn++;
    a->g_sum += ms;
}

void sbpr_acc_ctx(sbpr_acc *a, unsigned bots, unsigned units, unsigned players, double bot_us, int ip)
{
    a->ctx_n++;
    if (ip) a->ip_n++;
    if (bots > a->bots_max) a->bots_max = bots;
    if (units > a->units_max) a->units_max = units;
    if (players > a->players_max) a->players_max = players;
    a->bots_sum += bots;
    a->units_sum += units;
    a->bot_us_sum += bot_us > 0.0 ? bot_us : 0.0;
}

void sbpr_acc_merge(sbpr_acc *d, const sbpr_acc *s)
{
    int i;
    for (i = 0; i < SBPR_NB; i++) d->hist[i] += s->hist[i];
    d->frames += s->frames;
    d->held += s->held;
    d->sp50 += s->sp50;
    d->sp100 += s->sp100;
    d->sp250 += s->sp250;
    d->ft_sum += s->ft_sum;
    d->tgt_sum += s->tgt_sum;
    d->pres_sum += s->pres_sum;
    d->ticks += s->ticks;
    d->t_period += s->t_period;
    d->t_busy += s->t_busy;
    d->t_game += s->t_game;
    d->t_render += s->t_render;
    d->t_interp += s->t_interp;
    d->t_pres += s->t_pres;
    d->gn += s->gn;
    d->g_sum += s->g_sum;
    d->ctx_n += s->ctx_n;
    d->ip_n += s->ip_n;
    if (s->bots_max > d->bots_max) d->bots_max = s->bots_max;
    if (s->units_max > d->units_max) d->units_max = s->units_max;
    if (s->players_max > d->players_max) d->players_max = s->players_max;
    d->bots_sum += s->bots_sum;
    d->units_sum += s->units_sum;
    d->bot_us_sum += s->bot_us_sum;
    d->secs += s->secs;
}

static unsigned pr_q(const sbpr_acc *a, double pct)
{
    unsigned need, run = 0;
    int b;
    if (!a->frames) return 0;
    need = (unsigned)((double)a->frames * pct / 100.0 + 0.999999);
    if (need < 1) need = 1;
    for (b = 0; b < SBPR_NB; b++) {
        run += a->hist[b];
        if (run >= need) return (unsigned)(sbpr_bin_ms(b) * 10.0 + 0.5);
    }
    return (unsigned)(sbpr_bin_ms(SBPR_NB - 1) * 10.0 + 0.5);
}

/* Mittel der langsamsten Bilder (Anteil per_mille) in 0,1 ms */
static unsigned pr_low(const sbpr_acc *a, unsigned per_mille)
{
    unsigned k, left;
    double sum = 0.0;
    int b;
    if (!a->frames) return 0;
    k = a->frames * per_mille / 1000u;
    if (k < 1) k = 1;
    left = k;
    for (b = SBPR_NB - 1; b >= 0 && left; b--) {
        unsigned t = a->hist[b] < left ? a->hist[b] : left;
        sum += sbpr_bin_ms(b) * t;
        left -= t;
    }
    return (unsigned)(sum / (double)k * 10.0 + 0.5);
}

static unsigned pr_pct(double part, double whole)
{
    double p;
    if (!(whole > 0.0)) return 0;
    p = part * 100.0 / whole + 0.5;
    if (p < 0.0) p = 0.0;
    if (p > 999.0) p = 999.0;
    return (unsigned)p;
}

int sbpr_bneck(unsigned mean, unsigned p95, unsigned tgt, unsigned emu, unsigned rnd, unsigned pres, unsigned gpu,
               int gpu_known, unsigned bot_share, int vs)
{
    if (!mean || !tgt) return SBPR_B_NONE;
    if (mean * 100u <= tgt * 105u && p95 * 100u <= tgt * 125u) return SBPR_B_OK;
    /* CPU zuerst: Rechenarbeit des Spiel-Threads ohne Present-Wartezeit (ein blockierender Present = GPU/VSync). Die
     * GPU-Zeit von Tick-Bildern enthaelt Wartezeit auf die CPU (Obergrenze) und entscheidet erst danach. */
    if (emu + rnd >= 80u) {
        if (bot_share >= 25u) return SBPR_B_CPU_BOTS;
        return rnd > emu ? SBPR_B_RENDER : SBPR_B_CPU_EMU;
    }
    if (gpu_known && gpu >= 85u) return SBPR_B_GPU;
    if (!gpu_known && !vs && pres >= 40u) return SBPR_B_GPU;
    return SBPR_B_PACING;
}

static const char *const k_bneck[SBPR_B_N] = {NULL, "ok", "cpu_emu", "cpu_bots", "render", "gpu", "pacing"};
static const char *const k_ph[SBPR_PH_N] = {"menu", "mission", "combat"};

unsigned sbpr_tick_nominal(int loc, int phase, unsigned base_hz, unsigned loc_hz)
{
    if (loc && (phase == SBPR_PH_MISSION || phase == SBPR_PH_COMBAT)) return loc_hz ? loc_hz : 20u;
    return base_hz ? base_hz : 30u;
}

unsigned sbpr_tick_measured(const sbpr_acc *a)
{
    double v;
    if (!a || !a->ticks || !(a->secs >= 1.0)) return 0;
    v = (double)a->ticks / a->secs * 10.0 + 0.5;
    return v > 1000.0 ? 1000u : (unsigned)v;
}

const char *sbpr_bneck_name(int b) { return b > 0 && b < SBPR_B_N ? k_bneck[b] : NULL; }
const char *sbpr_ph_name(int p) { return p >= 0 && p < SBPR_PH_N ? k_ph[p] : NULL; }

void sbpr_stats_of(const sbpr_acc *a, int vs, sbpr_stats *o)
{
    double mean_ms, tick_ms;
    unsigned bot_share = 0;
    memset(o, 0, sizeof *o);
    o->secs = (unsigned)(a->secs + 0.5);
    o->frames = a->frames;
    if (!a->frames) return;
    mean_ms = a->ft_sum / a->frames;
    o->mean = (unsigned)(mean_ms * 10.0 + 0.5);
    o->tgt = (unsigned)(a->tgt_sum / a->frames * 10.0 + 0.5);
    o->p50 = pr_q(a, 50.0);
    o->p95 = pr_q(a, 95.0);
    o->p99 = pr_q(a, 99.0);
    o->low1 = pr_low(a, 10u);
    o->low01 = pr_low(a, 1u);
    o->sp50 = a->sp50;
    o->sp100 = a->sp100;
    o->sp250 = a->sp250;
    o->held = a->held;
    if (a->ticks) {
        o->cpu = pr_pct(a->t_busy, a->t_period);
        o->emu = pr_pct(a->t_game, a->t_period);
        o->rnd = pr_pct(a->t_render + a->t_interp, a->t_period);
        if (o->cpu > 100u) o->cpu = 100u;
        tick_ms = a->t_period / a->ticks;
        if (a->ctx_n) bot_share = pr_pct(a->bot_us_sum / a->ctx_n / 1000.0, tick_ms);
    }
    o->pres = pr_pct(a->pres_sum, a->ft_sum);
    if (o->pres > 100u) o->pres = 100u;
    if (a->gn) {
        o->gpu_known = 1;
        o->gpu = pr_pct(a->g_sum / a->gn, mean_ms);
    }
    o->bots = a->bots_max;
    o->units = a->units_max;
    o->players = a->players_max;
    o->ip = a->ctx_n ? pr_pct(a->ip_n, a->ctx_n) : 0;
    o->bneck = sbpr_bneck(o->mean, o->p95, o->tgt, o->emu, o->rnd, o->pres, o->gpu, o->gpu_known, bot_share, vs);
    o->on = a->frames >= 30u && a->secs >= 1.0;
}

/* ------------------------------------------------------------------ Problemfenster */
int sbpr_sec_bad(const sbpr_acc *s)
{
    double tgt;
    unsigned over = 0;
    int b;
    if (s->frames < 3u) return s->frames > 0 && s->ft_sum > 1500.0; /* Standbild: kaum Bilder in einer Sekunde */
    tgt = s->tgt_sum / s->frames;
    for (b = sbpr_bin(tgt * 1.5) + 1; b < SBPR_NB; b++) over += s->hist[b];
    return over * 20u > s->frames;
}

static void pw_close(sbpr_pwin *p, int vs)
{
    sbpr_win w;
    int i, lo = -1;
    if (p->bad >= SBPR_PW_MIN_S) {
        w.phase = p->phase;
        sbpr_stats_of(&p->run, vs, &w.st);
        if (p->n < SBPR_PW) {
            p->w[p->n++] = w;
        } else { /* voll: kuerzestes ersetzen, wenn das neue laenger ist */
            for (i = 0; i < SBPR_PW; i++)
                if (lo < 0 || p->w[i].st.secs < p->w[lo].st.secs) lo = i;
            if (lo >= 0 && w.st.secs > p->w[lo].st.secs) p->w[lo] = w;
        }
    }
    p->bad = 0;
    memset(&p->run, 0, sizeof p->run);
}

void sbpr_pwin_sec(sbpr_pwin *p, const sbpr_acc *sec, int phase, int vs)
{
    int bad = sbpr_sec_bad(sec);
    if (p->bad && (!bad || phase != p->phase)) pw_close(p, vs);
    if (bad) {
        p->phase = phase;
        p->bad++;
        sbpr_acc_merge(&p->run, sec);
    }
}

void sbpr_pwin_flush(sbpr_pwin *p, int vs)
{
    if (p->bad) pw_close(p, vs);
}

/* ------------------------------------------------------------------ Zeile */
/* W780: Klassen des Grafikspeichers (Obergrenze in GB). Karten melden die Nenngroesse oder etwas weniger; die Toleranz
 * von 128 MB faengt Rundungen ab. Ueber 16 GB eine Klasse (24), damit seltene Groessen nicht herausstechen. */
static const unsigned k_vram_gb[] = {2u, 4u, 6u, 8u, 12u, 16u};
unsigned sbpr_vram_class(unsigned mb)
{
    unsigned i;
    if (!mb) return 0u;
    for (i = 0; i < sizeof k_vram_gb / sizeof k_vram_gb[0]; i++)
        if (mb <= k_vram_gb[i] * 1024u + 128u) return k_vram_gb[i];
    return 24u;
}
int sbpr_vram_class_ok(unsigned gb)
{
    unsigned i;
    for (i = 0; i < sizeof k_vram_gb / sizeof k_vram_gb[0]; i++)
        if (gb == k_vram_gb[i]) return 1;
    return gb == 24u;
}

void sbpr_clean_model(const char *in, char *out, int cap)
{
    int n = 0, sp = 1;
    const char *s = in;
    if (cap <= 0) return;
    out[0] = 0;
    if (!in) return;
    while (*s && n < cap - 1) {
        char ch = *s;
        if (strncmp(s, "(R)", 3) == 0 || strncmp(s, "(r)", 3) == 0) { s += 3; continue; }
        if (strncmp(s, "(TM)", 4) == 0 || strncmp(s, "(tm)", 4) == 0) { s += 4; continue; }
        s++;
        if (ch == ' ' || ch == '\t') {
            if (!sp) { out[n++] = ' '; sp = 1; }
            continue;
        }
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '(' || ch == ')' ||
            ch == '@' || ch == '.' || ch == '_' || ch == '+' || ch == '/' || ch == '-') {
            out[n++] = ch;
            sp = 0;
        }
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
}

typedef struct { char *p; int cap, n, err; } pr_buf;

static void pb(pr_buf *b, const char *fmt, ...)
{
    va_list ap;
    int k;
    if (b->err) return;
    va_start(ap, fmt);
    k = _vsnprintf_s(b->p + b->n, (size_t)(b->cap - b->n), _TRUNCATE, fmt, ap);
    va_end(ap);
    if (k < 0) { b->err = 1; return; }
    b->n += k;
}

static void pr_stats_row(pr_buf *b, const char *ph, const sbpr_stats *s)
{
    pb(b, "[\"%s\",%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%d,\"%s\",%u,%u,%u,%u]", ph, s->secs, s->frames,
       s->mean, s->p50, s->p95, s->p99, s->low1, s->low01, s->sp50, s->sp100, s->sp250, s->held, s->tgt, s->cpu, s->emu,
       s->rnd, s->pres, s->gpu_known ? (int)s->gpu : -1, sbpr_bneck_name(s->bneck) ? sbpr_bneck_name(s->bneck) : "ok",
       s->bots, s->units, s->players, s->ip);
}

static void pr_win_row(pr_buf *b, const sbpr_win *w)
{
    const sbpr_stats *s = &w->st;
    pb(b, "[\"%s\",%u,%u,%u,%u,%u,%u,%u,%u,%u,%d,\"%s\",%u,%u,%u]", sbpr_ph_name(w->phase), s->secs, s->mean, s->p95, s->p99,
       s->tgt, s->cpu, s->emu, s->rnd, s->pres, s->gpu_known ? (int)s->gpu : -1,
       sbpr_bneck_name(s->bneck) ? sbpr_bneck_name(s->bneck) : "ok", s->bots, s->units, s->players);
}

int sbpr_line(char *out, int cap, const sbpr_report *r)
{
    pr_buf b;
    char ver[17], cpu[49], gpu[49];
    int i, first;
    b.p = out;
    b.cap = cap;
    b.n = 0;
    b.err = 0;
    if (cap <= 0) return -1;
    out[0] = 0;
    sbct_clean_ver(r->ver, ver, (int)sizeof ver);
    sbpr_clean_model(r->cpu, cpu, (int)sizeof cpu);
    sbpr_clean_model(r->gpu, gpu, (int)sizeof gpu);
    pb(&b, "{\"t\":\"perf_report\",\"r\":{\"v\":1,\"id\":\"%.8s\"", r->id);
    if (ver[0]) pb(&b, ",\"ver\":\"%s\"", ver);
    if (r->ed == 1 || r->ed == 2) pb(&b, ",\"ed\":\"%s\"", r->ed == 1 ? "community" : "private");
    pb(&b, ",\"game\":\"%s\",\"dur\":%u", r->game == SBPR_G_LOC ? "loc" : "sb", r->dur);
    if (cpu[0]) pb(&b, ",\"cpu\":\"%s\"", cpu);
    pb(&b, ",\"cores\":%u,\"thr\":%u", r->cores, r->thr);
    if (gpu[0]) pb(&b, ",\"gpu\":\"%s\"", gpu);
    pb(&b, ",\"gven\":%u", r->gven);
    if (sbct_drv_ok(r->drv)) pb(&b, ",\"drv\":\"%s\"", r->drv);
    pb(&b, ",\"ram\":%u", r->ram);
    if (sbpr_vram_class_ok(r->vram)) pb(&b, ",\"vram\":%u", r->vram); /* W780: nur Klassenwerte, 0 = unbekannt */
    if (r->os[0]) pb(&b, ",\"os\":\"%s\"", r->os);
    if (sbct_cmp_ok(r->cmp)) pb(&b, ",\"cmp\":\"%s\"", r->cmp);
    pb(&b, ",\"dw\":%u,\"dh\":%u,\"hz\":%u", r->dw, r->dh, r->hz);
    pb(&b, ",\"pre\":%d,\"bw\":%u,\"bh\":%u,\"rs\":%u,\"aa\":%u,\"ipf\":%u,\"vs\":%u,\"wm\":%u,\"rthr\":%u,\"tick\":%u,\"xb\":%u",
       r->pre, r->bw, r->bh, r->rs, r->aa, r->ipf, r->vs, r->wm, r->rthr, r->tick, r->xb);
    if (r->tk[0] || r->tk[1] || r->tk[2]) /* W858 (Zeilen ohne Takt je Abschnitt bleiben bitgleich wie vorher) */
        pb(&b, ",\"tk\":[%u,%u,%u],\"tkm\":[%u,%u,%u]", r->tk[0], r->tk[1], r->tk[2], r->tkm[0], r->tkm[1], r->tkm[2]);
    pb(&b, ",\"bt\":[%u,%u,%u,%u,%u]", r->bt[0], r->bt[1], r->bt[2], r->bt[3], r->bt[4]);
    pb(&b, ",\"ld\":[%u,%u,%u]", r->ld[0], r->ld[1], r->ld[2]);
    if (r->game == SBPR_G_LOC) pb(&b, ",\"lw\":[%u,%u,%u]", r->lw[0], r->lw[1], r->lw[2]);
    pb(&b, ",\"ph\":[");
    first = 1;
    for (i = 0; i < SBPR_PH_N; i++) {
        if (!r->ph[i].on) continue;
        if (!first) pb(&b, ",");
        pr_stats_row(&b, k_ph[i], &r->ph[i]);
        first = 0;
    }
    pb(&b, "],\"pw\":[");
    for (i = 0; i < r->npw && i < SBPR_PW; i++) {
        if (i) pb(&b, ",");
        pr_win_row(&b, &r->pw[i]);
    }
    pb(&b, "]}}");
    if (b.err || b.n >= SBPR_QLINE) {
        out[0] = 0;
        return -1;
    }
    return b.n;
}

int sbpr_qline_ok(const char *line, size_t len)
{
    static const char pre[] = "{\"t\":\"perf_report\",\"r\":{\"v\":1,";
    size_t i;
    if (!line || len < sizeof pre + 2 || len >= SBPR_QLINE) return 0;
    if (memcmp(line, pre, sizeof pre - 1) != 0) return 0;
    if (line[len - 1] != '}' || line[len - 2] != '}') return 0;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)line[i];
        if (c < 0x20 || c > 0x7E || c == '\\') return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ Rueckrichtung (streng, nur die eigene Form) */
typedef struct { const char *s; int bad; } pr_rd;

static void rd_ws(pr_rd *r) { while (*r->s == ' ') r->s++; }
static int rd_ch(pr_rd *r, char c)
{
    rd_ws(r);
    if (*r->s != c) return 0;
    r->s++;
    return 1;
}
static int rd_str(pr_rd *r, char *out, int cap)
{
    int n = 0;
    if (!rd_ch(r, '"')) { r->bad = 1; return 0; }
    while (*r->s && *r->s != '"') {
        if (n >= cap - 1) { r->bad = 1; return 0; }
        out[n++] = *r->s++;
    }
    out[n] = 0;
    if (*r->s != '"') { r->bad = 1; return 0; }
    r->s++;
    return 1;
}
static long rd_int(pr_rd *r)
{
    char *e;
    long v;
    rd_ws(r);
    if (!((*r->s >= '0' && *r->s <= '9') || *r->s == '-')) { r->bad = 1; return 0; }
    v = strtol(r->s, &e, 10);
    if (e == r->s || v < -1 || v > 100000000L) { r->bad = 1; return 0; }
    r->s = e;
    return v;
}
static unsigned rd_u(pr_rd *r)
{
    long v = rd_int(r);
    if (v < 0) r->bad = 1;
    return (unsigned)(v < 0 ? 0 : v);
}
static void rd_arr_u(pr_rd *r, unsigned *v, int n)
{
    int i;
    if (!rd_ch(r, '[')) { r->bad = 1; return; }
    for (i = 0; i < n && !r->bad; i++) {
        if (i && !rd_ch(r, ',')) { r->bad = 1; return; }
        v[i] = rd_u(r);
    }
    if (!rd_ch(r, ']')) r->bad = 1;
}
static int rd_code(const char *s, const char *const *tab, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (tab[i] && strcmp(s, tab[i]) == 0) return i;
    return -1;
}
static void rd_stats(pr_rd *r, sbpr_stats *s, int win, int *phase)
{
    char nm[16];
    long g;
    memset(s, 0, sizeof *s);
    if (!rd_ch(r, '[')) { r->bad = 1; return; }
    rd_str(r, nm, sizeof nm);
    *phase = rd_code(nm, k_ph, SBPR_PH_N);
    if (*phase < 0) r->bad = 1;
#define RU(f) do { if (!rd_ch(r, ',')) r->bad = 1; s->f = rd_u(r); } while (0)
    RU(secs);
    if (!win) RU(frames);
    RU(mean);
    if (!win) RU(p50);
    RU(p95);
    RU(p99);
    if (!win) { RU(low1); RU(low01); RU(sp50); RU(sp100); RU(sp250); RU(held); }
    RU(tgt);
    RU(cpu);
    RU(emu);
    RU(rnd);
    RU(pres);
    if (!rd_ch(r, ',')) r->bad = 1;
    g = rd_int(r);
    s->gpu_known = g >= 0;
    s->gpu = g >= 0 ? (unsigned)g : 0;
    if (!rd_ch(r, ',')) r->bad = 1;
    rd_str(r, nm, sizeof nm);
    s->bneck = rd_code(nm, k_bneck, SBPR_B_N);
    if (s->bneck <= 0) r->bad = 1;
    RU(bots);
    RU(units);
    RU(players);
    if (!win) RU(ip);
#undef RU
    if (!rd_ch(r, ']')) r->bad = 1;
    s->on = 1;
}

int sbpr_parse(const char *line, sbpr_report *o)
{
    pr_rd r;
    char key[16], sv[64];
    if (!line || !sbpr_qline_ok(line, strlen(line))) return 0;
    memset(o, 0, sizeof *o);
    r.s = line + strlen("{\"t\":\"perf_report\",\"r\":{\"v\":1");
    r.bad = 0;
    while (!r.bad && rd_ch(&r, ',')) {
        rd_str(&r, key, sizeof key);
        if (!rd_ch(&r, ':')) r.bad = 1;
        if (r.bad) break;
        if (!strcmp(key, "id")) { rd_str(&r, sv, sizeof sv); if (strlen(sv) != 8) r.bad = 1; strcpy_s(o->id, sizeof o->id, sv); }
        else if (!strcmp(key, "ver")) { rd_str(&r, o->ver, sizeof o->ver); }
        else if (!strcmp(key, "ed")) { rd_str(&r, sv, sizeof sv); o->ed = !strcmp(sv, "community") ? 1 : !strcmp(sv, "private") ? 2 : (r.bad = 1, 0); }
        else if (!strcmp(key, "game")) { rd_str(&r, sv, sizeof sv); o->game = !strcmp(sv, "loc") ? SBPR_G_LOC : !strcmp(sv, "sb") ? SBPR_G_SB : (r.bad = 1, 0); }
        else if (!strcmp(key, "dur")) o->dur = rd_u(&r);
        else if (!strcmp(key, "cpu")) rd_str(&r, o->cpu, sizeof o->cpu);
        else if (!strcmp(key, "cores")) o->cores = rd_u(&r);
        else if (!strcmp(key, "thr")) o->thr = rd_u(&r);
        else if (!strcmp(key, "gpu")) rd_str(&r, o->gpu, sizeof o->gpu);
        else if (!strcmp(key, "gven")) o->gven = rd_u(&r);
        else if (!strcmp(key, "drv")) rd_str(&r, o->drv, sizeof o->drv);
        else if (!strcmp(key, "ram")) o->ram = rd_u(&r);
        else if (!strcmp(key, "vram")) { o->vram = rd_u(&r); if (!sbpr_vram_class_ok(o->vram)) r.bad = 1; } /* W780 */
        else if (!strcmp(key, "os")) rd_str(&r, o->os, sizeof o->os);
        else if (!strcmp(key, "cmp")) rd_str(&r, o->cmp, sizeof o->cmp);
        else if (!strcmp(key, "dw")) o->dw = rd_u(&r);
        else if (!strcmp(key, "dh")) o->dh = rd_u(&r);
        else if (!strcmp(key, "hz")) o->hz = rd_u(&r);
        else if (!strcmp(key, "pre")) o->pre = (int)rd_int(&r);
        else if (!strcmp(key, "bw")) o->bw = rd_u(&r);
        else if (!strcmp(key, "bh")) o->bh = rd_u(&r);
        else if (!strcmp(key, "rs")) o->rs = rd_u(&r);
        else if (!strcmp(key, "aa")) o->aa = rd_u(&r);
        else if (!strcmp(key, "ipf")) o->ipf = rd_u(&r);
        else if (!strcmp(key, "vs")) o->vs = rd_u(&r);
        else if (!strcmp(key, "wm")) o->wm = rd_u(&r);
        else if (!strcmp(key, "rthr")) o->rthr = rd_u(&r);
        else if (!strcmp(key, "tick")) o->tick = rd_u(&r);
        else if (!strcmp(key, "xb")) o->xb = rd_u(&r);
        else if (!strcmp(key, "bt")) rd_arr_u(&r, o->bt, 5);
        else if (!strcmp(key, "ld")) rd_arr_u(&r, o->ld, 3);
        else if (!strcmp(key, "lw")) rd_arr_u(&r, o->lw, 3);
        else if (!strcmp(key, "tk")) rd_arr_u(&r, o->tk, 3);   /* W858 */
        else if (!strcmp(key, "tkm")) rd_arr_u(&r, o->tkm, 3);
        else if (!strcmp(key, "ph")) {
            int k = 0;
            if (!rd_ch(&r, '[')) { r.bad = 1; break; }
            rd_ws(&r);
            while (!r.bad && *r.s != ']') {
                sbpr_stats s;
                int ph = -1;
                if (k++ && !rd_ch(&r, ',')) { r.bad = 1; break; }
                rd_stats(&r, &s, 0, &ph);
                if (r.bad || ph < 0 || o->ph[ph].on) { r.bad = 1; break; }
                o->ph[ph] = s;
                rd_ws(&r);
            }
            if (!rd_ch(&r, ']')) r.bad = 1;
        } else if (!strcmp(key, "pw")) {
            if (!rd_ch(&r, '[')) { r.bad = 1; break; }
            rd_ws(&r);
            while (!r.bad && *r.s != ']') {
                int ph = -1;
                if (o->npw && !rd_ch(&r, ',')) { r.bad = 1; break; }
                if (o->npw >= SBPR_PW) { r.bad = 1; break; }
                rd_stats(&r, &o->pw[o->npw].st, 1, &ph);
                o->pw[o->npw].phase = ph;
                o->npw++;
                rd_ws(&r);
            }
            if (!rd_ch(&r, ']')) r.bad = 1;
        } else {
            r.bad = 1; /* unbekannter Schluessel: nicht die eigene Form */
        }
    }
    if (r.bad || !rd_ch(&r, '}') || !rd_ch(&r, '}') || *r.s) return 0;
    return o->id[0] && o->game ? 1 : 0;
}

/* ------------------------------------------------------------------ Vorschau */
static const char *pv_bneck(int b)
{
    switch (b) {
    case SBPR_B_OK: return "ok (target frame rate reached)";
    case SBPR_B_CPU_EMU: return "cpu_emu (game thread / emulation busy)";
    case SBPR_B_CPU_BOTS: return "cpu_bots (game thread busy, large share from bots)";
    case SBPR_B_RENDER: return "render (CPU side of rendering busy)";
    case SBPR_B_GPU: return "gpu (graphics card busy)";
    case SBPR_B_PACING: return "pacing (waiting: vsync / frame pacing)";
    default: return "?";
    }
}

static void pv_ms(pr_buf *b, const char *lbl, unsigned v)
{
    pb(b, "%s %u.%u ms", lbl, v / 10u, v % 10u);
}

static void pv_stats(pr_buf *b, const sbpr_stats *s, int win)
{
    pb(b, "    %u s", s->secs);
    if (!win) pb(b, ", %u frames", s->frames);
    pb(b, "\r\n    frame time:");
    pv_ms(b, " mean", s->mean);
    if (!win) pv_ms(b, ", median", s->p50);
    pv_ms(b, ", p95", s->p95);
    pv_ms(b, ", p99", s->p99);
    pv_ms(b, ", target", s->tgt);
    if (!win) {
        pb(b, "\r\n    slowest frames:");
        pv_ms(b, " 1 % low", s->low1);
        pv_ms(b, ", 0.1 % low", s->low01);
        pb(b, "; spikes > 50/100/250 ms: %u/%u/%u; held frames: %u", s->sp50, s->sp100, s->sp250, s->held);
    }
    pb(b, "\r\n    load: game thread %u %% (emulation %u %%, rendering %u %%), present %u %%, GPU ", s->cpu, s->emu, s->rnd,
       s->pres);
    if (s->gpu_known) pb(b, "%u %%", s->gpu);
    else pb(b, "unknown");
    pb(b, "\r\n    likely bottleneck: %s", pv_bneck(s->bneck));
    pb(b, "\r\n    context: bots %u, units %u, players %u", s->bots, s->units, s->players);
    if (!win) pb(b, ", interpolation %u %% of the time", s->ip);
    pb(b, "\r\n");
}

int sbpr_preview(const char *line, char *out, size_t cap)
{
    sbpr_report r;
    pr_buf b;
    char chk[SBPR_QLINE];
    int i;
    if (!cap) return -1;
    out[0] = 0;
    if (!sbpr_parse(line, &r)) return -1;
    /* nur, wenn die Rueckrichtung genau dieselbe Zeile ergibt: die Vorschau zeigt alles, was gesendet wird */
    if (sbpr_line(chk, (int)sizeof chk, &r) <= 0 || strcmp(chk, line) != 0) return -1;
    b.p = out;
    b.cap = (int)cap;
    b.n = 0;
    b.err = 0;
    pb(&b, "Anonymous performance report (%s)\r\n", r.game == SBPR_G_LOC ? "Line of Contact" : "Steel Battalion");
    pb(&b, "Report number: %s (random, new for every report - not linked to you or your PC)\r\n", r.id);
    pb(&b, "Version: %s %s, session length %u s\r\n", r.ver[0] ? r.ver : "?", r.ed == 2 ? "(private)" : r.ed == 1 ? "(community)" : "",
       r.dur);
    pb(&b, "\r\nHardware\r\n  CPU: %s, %u cores / %u threads\r\n", r.cpu[0] ? r.cpu : "?", r.cores, r.thr);
    pb(&b, "  GPU: %s (vendor id %04X), driver %s", r.gpu[0] ? r.gpu : "?", r.gven, r.drv[0] ? r.drv : "?");
    if (r.vram == 24u) pb(&b, ", graphics memory more than 16 GB (size class)"); /* W780: nur die Klasse */
    else if (r.vram) pb(&b, ", graphics memory up to %u GB (size class)", r.vram);
    pb(&b, "\r\n");
    pb(&b, "  RAM: %u GB; OS: Windows %s%s%s\r\n", r.ram, r.os[0] ? r.os : "?", r.cmp[0] ? ", runtime " : "", r.cmp);
    pb(&b, "  Display: %u x %u at %u Hz\r\n", r.dw, r.dh, r.hz);
    pb(&b, "\r\nSettings\r\n  preset %d%s, output %u x %u, render scale %u%s, anti-aliasing %u, interpolation %u fps, vsync %s,"
           "\r\n  window mode %u, render thread %s, game tick %u Hz, feature bits %u\r\n",
       r.pre, r.pre < 0 ? " (custom)" : "", r.bw, r.bh, r.rs, r.rs ? "" : " (auto)", r.aa, r.ipf, r.vs ? "on" : "off", r.wm,
       r.rthr ? "on" : "off", r.tick, r.xb);
    pb(&b, "\r\nStart-up (ms, 0 = unknown)\r\n  launcher window %u; game: image read %u, shader check %u, first frame %u,"
           " main menu %u\r\n", r.bt[0], r.bt[1], r.bt[2], r.bt[3], r.bt[4]);
    pb(&b, "Mission/match starts: %u, loading mean %u ms, longest %u ms\r\n", r.ld[0], r.ld[1], r.ld[2]);
    if (r.game == SBPR_G_LOC)
        pb(&b, "  of that waiting for other players: %u times, mean %u ms, longest %u ms\r\n", r.lw[0], r.lw[1], r.lw[2]);
    pb(&b, "\r\nPhases\r\n");
    for (i = 0; i < SBPR_PH_N; i++) {
        if (!r.ph[i].on) continue;
        pb(&b, "  %s:\r\n", k_ph[i]);
        pv_stats(&b, &r.ph[i], 0);
        if (r.tk[i]) /* W858: Spieltakt dieses Abschnitts (Soll / gemessen) */
            pb(&b, "    game tick: %u Hz expected, %u.%u ticks/s measured\r\n", r.tk[i], r.tkm[i] / 10u, r.tkm[i] % 10u);
    }
    pb(&b, "\r\nSlow periods (frame time p95 above 1.5 x target for %d s or more): %d\r\n", SBPR_PW_MIN_S, r.npw);
    for (i = 0; i < r.npw; i++) {
        pb(&b, "  %d. during %s:\r\n", i + 1, k_ph[r.pw[i].phase]);
        pv_stats(&b, &r.pw[i].st, 1);
    }
    pb(&b, "\r\nNever included: inputs, screenshots, files, paths, names, account or gamertag, IP address, PC name,"
           " serial numbers, chat.\r\n");
    if (b.err) {
        out[0] = 0;
        return -1;
    }
    return b.n;
}

void sbpr_rand_id(char out[9])
{
    unsigned v = 0;
    if (rand_s(&v) != 0) v = (unsigned)GetTickCount() * 2654435761u ^ GetCurrentProcessId();
    _snprintf_s(out, 9, _TRUNCATE, "%08x", v);
}

/* ------------------------------------------------------------------ Warteschlange */
static int q_path(wchar_t *p, int cap, const char *dir, int utf8, const char *name)
{
    return sbct_path(p, cap, dir, utf8, name);
}

int sbpr_q_read(const char *dir, int utf8, const char *name, char lines[][SBPR_QLINE], int max)
{
    wchar_t p[700];
    HANDLE f;
    const DWORD cap = (DWORD)((SBPR_Q + 2) * SBPR_QLINE);
    char *buf;
    DWORD got = 0;
    int n = 0;
    char *s, *e;
    if (!q_path(p, 700, dir, utf8, name)) return 0;
    f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    buf = (char *)malloc(cap);
    if (!buf) {
        CloseHandle(f);
        return 0;
    }
    if (!ReadFile(f, buf, cap - 1, &got, NULL)) got = 0;
    CloseHandle(f);
    buf[got] = 0;
    for (s = buf; *s && n < max; s = e) {
        size_t l;
        e = strchr(s, '\n');
        if (!e) e = s + strlen(s);
        l = (size_t)(e - s);
        while (l && (s[l - 1] == '\r')) l--;
        if (l && l < SBPR_QLINE && sbpr_qline_ok(s, l)) { /* nur eigene Zeilen, nie Fremdes weitergeben */
            sbpr_report chk;
            memcpy(lines[n], s, l);
            lines[n][l] = 0;
            if (sbpr_parse(lines[n], &chk) == 1) n++; /* streng: nur bekannte Schluessel/Werte (Vorschau = Versand) */
        }
        if (*e) e++;
    }
    SecureZeroMemory(buf, cap);
    free(buf);
    return n;
}

int sbpr_q_write(const char *dir, int utf8, const char *name, char lines[][SBPR_QLINE], int n)
{
    wchar_t p[700];
    HANDLE f;
    int i, ok = 1;
    if (!q_path(p, 700, dir, utf8, name)) return 0;
    if (n <= 0) {
        DeleteFileW(p);
        return 1;
    }
    f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    for (i = 0; i < n; i++) {
        DWORD w = 0, l = (DWORD)strlen(lines[i]);
        if (!WriteFile(f, lines[i], l, &w, NULL) || w != l || !WriteFile(f, "\n", 1, &w, NULL)) ok = 0;
    }
    CloseHandle(f);
    return ok;
}

int sbpr_q_push(const char *dir, int utf8, const char *name, const char *line)
{
    char (*q)[SBPR_QLINE];
    int n;
    if (!line || !sbpr_qline_ok(line, strlen(line))) return 0;
    q = (char (*)[SBPR_QLINE])calloc(SBPR_Q + 1, SBPR_QLINE);
    if (!q) return 0;
    n = sbpr_q_read(dir, utf8, name, q, SBPR_Q);
    if (n >= SBPR_Q) { /* aelteste verwerfen */
        memmove(q[0], q[1], sizeof q[0] * (SBPR_Q - 1));
        n = SBPR_Q - 1;
    }
    strcpy_s(q[n++], SBPR_QLINE, line);
    n = sbpr_q_write(dir, utf8, name, q, n);
    SecureZeroMemory(q, (SBPR_Q + 1) * SBPR_QLINE);
    free(q);
    return n;
}

int sbpr_q_count(const char *dir, int utf8, const char *name)
{
    char (*q)[SBPR_QLINE] = (char (*)[SBPR_QLINE])calloc(SBPR_Q, SBPR_QLINE);
    int n;
    if (!q) return 0;
    n = sbpr_q_read(dir, utf8, name, q, SBPR_Q);
    SecureZeroMemory(q, SBPR_Q * SBPR_QLINE);
    free(q);
    return n;
}

void sbpr_q_forget(const char *dir, int utf8)
{
    wchar_t p[700];
    if (q_path(p, 700, dir, utf8, SBPR_QFILE)) DeleteFileW(p);
    if (q_path(p, 700, dir, utf8, SBPR_SFILE)) DeleteFileW(p);
}
