/* loc_slowpc_core.c - W859 SLOW-PC (#259): reiner Kern der Langsamer-PC-Erkennung (Beschreibung loc_slowpc_core.h). */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "loc_slowpc_core.h"
#include "sb_crashtel.h" /* sbct_path */

static void sec_clear(lspc_state *s, unsigned now)
{
    s->s_t0 = now;
    s->s_dt = s->s_ticks = s->s_wait = s->s_stall = s->s_xtra = 0;
    s->s_bad = 0;
}

static void win_clear(lspc_state *s)
{
    s->w_i = s->w_n = 0;
}

void lspc_reset(lspc_state *s)
{
    if (s) memset(s, 0, sizeof *s);
}

int lspc_window(const lspc_state *s, unsigned *avg_def, unsigned *bad_pct)
{
    unsigned sum = 0, bad = 0;
    int i;
    if (avg_def) *avg_def = 0;
    if (bad_pct) *bad_pct = 0;
    if (!s || s->w_n <= 0) return 0;
    for (i = 0; i < s->w_n; i++) {
        sum += s->w_def[i];
        if (s->w_def[i] >= LSPC_SEC_MS) bad++;
    }
    if (avg_def) *avg_def = sum / (unsigned)s->w_n;
    if (bad_pct) *bad_pct = bad * 100u / (unsigned)s->w_n;
    return s->w_n;
}

unsigned lspc_ep_tps10(const lspc_state *s)
{
    if (!s || !s->ep_dt) return 0;
    return (unsigned)(((unsigned long long)s->ep_ticks * 10000ull + s->ep_dt / 2u) / s->ep_dt);
}

static void ep_end(lspc_state *s, int *ev)
{
    if (!s->on) return;
    s->on = 0;
    *ev |= LSPC_F_OFF;
}

int lspc_step(lspc_state *s, const lspc_in *in, lspc_sec *sec)
{
    int ev = 0;
    unsigned dt, dT, dS, dX, dW, wait, nominal, def;
    lspc_sec c;
    if (sec) memset(sec, 0, sizeof *sec);
    if (!s || !in) return 0;
    if (!in->active) { /* kein Netzspiel / keine Mission / Stillstand gehalten: nichts werten, Episode vorbei */
        ep_end(s, &ev);
        s->have = 0;
        win_clear(s);
        return ev;
    }
    if (!s->have || in->tick < s->tick) { /* Beginn bzw. neue Mission */
        if (s->have) ep_end(s, &ev);
        s->have = 1;
        s->tick = in->tick;
        s->stallf = in->stallf;
        s->xtra = in->xtra;
        s->wait = in->wait_ms;
        s->t_last = in->now_ms;
        sec_clear(s, in->now_ms);
        win_clear(s);
        return ev;
    }
    dt = in->now_ms - s->t_last;
    dT = in->tick - s->tick;
    dS = in->stallf >= s->stallf ? in->stallf - s->stallf : 0u;
    dX = in->xtra >= s->xtra ? in->xtra - s->xtra : 0u;
    dW = in->wait_ms >= s->wait ? in->wait_ms - s->wait : 0u;
    s->tick = in->tick;
    s->stallf = in->stallf;
    s->xtra = in->xtra;
    s->wait = in->wait_ms;
    s->t_last = in->now_ms;
    if (dt > LSPC_GAP_MS || dT > 1000u) s->s_bad = 1;   /* Laden, Haltepunkt, Fenster verschoben */
    if (in->tick < LSPC_WARM_TICKS) s->s_bad = 1;        /* Missionsbeginn */
    s->s_dt += dt;
    s->s_ticks += dT;
    s->s_wait += dW;
    s->s_stall += dS;
    s->s_xtra += dX;
    if (in->now_ms - s->s_t0 < 1000u) return ev;
    /* Sekunde abschliessen */
    memset(&c, 0, sizeof c);
    wait = s->s_wait;
    if (s->s_stall * LSPC_TICK_MS > wait) wait = s->s_stall * LSPC_TICK_MS;
    nominal = s->s_ticks * LSPC_TICK_MS + wait + s->s_xtra * LSPC_TICK_MS;
    def = s->s_dt > nominal ? s->s_dt - nominal : 0u;
    if (s->s_dt) def = (unsigned)((unsigned long long)def * 1000ull / s->s_dt); /* je Sekunde */
    if (def > LSPC_SEC_CAP) def = LSPC_SEC_CAP;
    c.dt_ms = s->s_dt;
    c.ticks = s->s_ticks;
    c.wait_ms = wait;
    c.def_ms = def;
    c.valid = !s->s_bad && s->s_dt >= 500u;
    ev |= LSPC_F_SEC;
    if (sec) *sec = c;
    sec_clear(s, in->now_ms);
    if (c.valid) {
        s->w_def[s->w_i] = (unsigned short)def;
        s->w_dt[s->w_i] = (unsigned short)(c.dt_ms > 60000u ? 60000u : c.dt_ms);
        s->w_ticks[s->w_i] = (unsigned short)(c.ticks > 60000u ? 60000u : c.ticks);
        s->w_i = (s->w_i + 1) % LSPC_WIN;
        if (s->w_n < LSPC_WIN) s->w_n++;
    }
    {
        unsigned avg, bad;
        int n = lspc_window(s, &avg, &bad), i;
        if (!s->on) {
            if (c.valid && n >= LSPC_MIN_VALID && avg >= LSPC_ON_AVG && bad >= LSPC_ON_FRAC) {
                s->on = 1;
                s->on_t = in->now_ms;
                s->ep_n++;
                s->ep_dt = s->ep_ticks = 0;
                for (i = 0; i < n; i++) { /* Episode beginnt mit den Sekunden, die sie ausgeloest haben */
                    s->ep_dt += s->w_dt[i];
                    s->ep_ticks += s->w_ticks[i];
                }
                s->ep_secs = (unsigned)n;
                ev |= LSPC_F_ON;
                if (!s->banner_have || in->now_ms - s->banner_t >= LSPC_COOL_MS) {
                    s->banner_have = 1;
                    s->banner_t = in->now_ms;
                    ev |= LSPC_F_BANNER;
                }
            }
        } else if (c.valid) {
            s->ep_dt += c.dt_ms;
            s->ep_ticks += c.ticks;
            s->ep_secs++;
            if (n >= 5 && avg < LSPC_OFF_AVG) ep_end(s, &ev);
        }
    }
    return ev;
}

/* ---- Ursache */
static unsigned pct(double part, double whole)
{
    double v;
    if (!(whole > 0.0) || !(part > 0.0)) return 0u;
    v = part * 100.0 / whole + 0.5;
    return v > 1000.0 ? 1000u : (unsigned)v;
}

int lspc_cause(const sbpr_acc *a, unsigned tps10, int vs, int *bneck, unsigned *cpu, unsigned *gpu)
{
    sbpr_stats st;
    unsigned per, bot_share = 0;
    int b = SBPR_B_NONE;
    if (bneck) *bneck = SBPR_B_NONE;
    if (cpu) *cpu = 0;
    if (gpu) *gpu = 0;
    if (!a || !a->frames || !tps10) return LSPC_C_UNKNOWN;
    sbpr_stats_of(a, vs, &st);
    if (a->ticks && a->ctx_n) bot_share = pct(a->bot_us_sum / a->ctx_n / 1000.0, a->t_period / a->ticks);
    /* Tickdauer in 0,1 ms aus den erreichten Ticks/s; mindestens knapp ueber der "ok"-Grenze (5 %), denn der Rueckstand
     * ist bereits belegt - hier zaehlt nur noch, wo die Zeit hingeht */
    per = 100000u / tps10;
    if (per < 526u) per = 526u;
    b = sbpr_bneck(per, per, 500u, st.emu, st.rnd, st.pres, st.gpu, st.gpu_known, bot_share, vs);
    if (bneck) *bneck = b;
    if (cpu) *cpu = st.emu + st.rnd > 100u ? 100u : st.emu + st.rnd;
    if (gpu) *gpu = st.gpu_known ? (st.gpu > 100u ? 100u : st.gpu) : 0u;
    if (b == SBPR_B_GPU) return LSPC_C_GPU;
    if (b == SBPR_B_CPU_EMU || b == SBPR_B_CPU_BOTS || b == SBPR_B_RENDER) return LSPC_C_CPU;
    return LSPC_C_UNKNOWN;
}

static const char *const k_cause[LSPC_C_N] = {"unknown", "gpu", "cpu"};
const char *lspc_cause_name(int c) { return c >= 0 && c < LSPC_C_N ? k_cause[c] : NULL; }

/* ---- Datei */
int lspc_line(char *out, size_t cap, const lspc_rec *r)
{
    int n;
    const char *cn, *bn;
    if (!out || !cap || !r) return -1;
    out[0] = 0;
    cn = lspc_cause_name(r->cause);
    bn = r->bneck == SBPR_B_NONE ? "none" : sbpr_bneck_name(r->bneck);
    if (!cn || !bn) return -1;
    n = _snprintf_s(out, cap, _TRUNCATE,
                    "v=1;t=%llu;dur=%u;n=%u;tps=%u;fps=%u;cause=%s;bn=%s;cpu=%u;gpu=%u;pre=%d;ipf=%u;w=%u;h=%u;rs=%u", r->t,
                    r->dur, r->n, r->tps10, r->fps10, cn, bn, r->cpu, r->gpu, r->pre, r->ipf, r->w, r->h, r->rs);
    return n < 0 ? -1 : n;
}

static int p_uint(const char *v, unsigned long long max, unsigned long long *o)
{
    unsigned long long x = 0;
    int k = 0;
    if (!*v) return 0;
    for (; *v; v++, k++) {
        if (*v < '0' || *v > '9' || k >= 20) return 0;
        x = x * 10u + (unsigned)(*v - '0');
        if (x > max) return 0;
    }
    *o = x;
    return 1;
}

int lspc_parse(const char *line, lspc_rec *r)
{
    static const char *const keys[] = {"v", "t", "dur", "n", "tps", "fps", "cause", "bn", "cpu", "gpu", "pre", "ipf",
                                       "w", "h", "rs"};
    char buf[400], *tok, *ctx = NULL;
    int k = 0, i;
    lspc_rec o;
    if (!line || !r) return 0;
    if (strlen(line) >= sizeof buf) return 0;
    strcpy_s(buf, sizeof buf, line);
    { /* Zeilenende weg */
        size_t l = strlen(buf);
        while (l && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = 0;
    }
    memset(&o, 0, sizeof o);
    for (tok = strtok_s(buf, ";", &ctx); tok; tok = strtok_s(NULL, ";", &ctx), k++) {
        char *eq = strchr(tok, '=');
        unsigned long long u = 0;
        const char *v;
        if (!eq || k >= (int)(sizeof keys / sizeof keys[0])) return 0;
        *eq = 0;
        v = eq + 1;
        if (strcmp(tok, keys[k]) != 0) return 0; /* feste Reihenfolge, jeder Schluessel einmal */
        switch (k) {
        case 0: if (strcmp(v, "1") != 0) return 0; break;
        case 1: if (!p_uint(v, 0xFFFFFFFFFFull, &u)) return 0; o.t = u; break;
        case 2: if (!p_uint(v, 864000u, &u)) return 0; o.dur = (unsigned)u; break;
        case 3: if (!p_uint(v, 100000u, &u)) return 0; o.n = (unsigned)u; break;
        case 4: if (!p_uint(v, 2000u, &u)) return 0; o.tps10 = (unsigned)u; break;
        case 5: if (!p_uint(v, 100000u, &u)) return 0; o.fps10 = (unsigned)u; break;
        case 6:
            for (i = 0; i < LSPC_C_N && strcmp(v, k_cause[i]) != 0; i++) {}
            if (i >= LSPC_C_N) return 0;
            o.cause = i;
            break;
        case 7:
            if (strcmp(v, "none") == 0) {
                o.bneck = SBPR_B_NONE;
            } else {
                for (i = 1; i < SBPR_B_N && strcmp(v, sbpr_bneck_name(i)) != 0; i++) {}
                if (i >= SBPR_B_N) return 0;
                o.bneck = i;
            }
            break;
        case 8: if (!p_uint(v, 100u, &u)) return 0; o.cpu = (unsigned)u; break;
        case 9: if (!p_uint(v, 100u, &u)) return 0; o.gpu = (unsigned)u; break;
        case 10:
            if (strcmp(v, "-1") == 0) o.pre = -1;
            else if (p_uint(v, 15u, &u)) o.pre = (int)u;
            else return 0;
            break;
        case 11: if (!p_uint(v, 1000u, &u)) return 0; o.ipf = (unsigned)u; break;
        case 12: if (!p_uint(v, 16384u, &u)) return 0; o.w = (unsigned)u; break;
        case 13: if (!p_uint(v, 16384u, &u)) return 0; o.h = (unsigned)u; break;
        case 14: if (!p_uint(v, 16u, &u)) return 0; o.rs = (unsigned)u; break;
        }
    }
    if (k != (int)(sizeof keys / sizeof keys[0])) return 0;
    *r = o;
    return 1;
}

int lspc_file_write(const char *dir, int utf8, const lspc_rec *r)
{
    wchar_t p[700], t[720];
    char line[400];
    HANDLE f;
    DWORD w = 0;
    int n = lspc_line(line, sizeof line, r), ok;
    if (n <= 0 || n + 1 >= (int)sizeof line || !sbct_path(p, 700, dir, utf8, LSPC_FILE)) return 0;
    line[n++] = '\n';
    _snwprintf_s(t, 720, _TRUNCATE, L"%s.tmp", p);
    f = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(f, line, (DWORD)n, &w, NULL) && w == (DWORD)n;
    CloseHandle(f);
    if (!ok || !MoveFileExW(t, p, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(t);
        return 0;
    }
    return 1;
}

int lspc_file_read(const char *dir, int utf8, lspc_rec *r)
{
    wchar_t p[700];
    char buf[400];
    HANDLE f;
    DWORD got = 0;
    if (!r || !sbct_path(p, 700, dir, utf8, LSPC_FILE)) return 0;
    f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (!ReadFile(f, buf, (DWORD)sizeof buf - 1u, &got, NULL)) got = 0;
    CloseHandle(f);
    buf[got] = 0;
    return lspc_parse(buf, r);
}

int lspc_file_delete(const char *dir, int utf8)
{
    wchar_t p[700];
    if (!sbct_path(p, 700, dir, utf8, LSPC_FILE)) return 0;
    return DeleteFileW(p) || GetLastError() == ERROR_FILE_NOT_FOUND;
}
