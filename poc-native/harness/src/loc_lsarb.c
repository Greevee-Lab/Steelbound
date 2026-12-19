/* loc_lsarb.c - LOC-LOCKSTEP-ARBITER: Pufferregler des Original-Lockstep (reines Modul, siehe loc_lsarb.h). */
#include "loc_lsarb.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

void lsarb_cfg_default(lsarb_cfg *c)
{
    c->lmin = 2;
    c->lmax = 60;
    c->add_win = 40;
    c->add_stalls = 3;
    c->add_cd = 10;
    c->add_max = 4;
    c->drop_win = 100;
    c->drop_rmin = 2;
    c->drop_cd = 20;
    c->fast_win = 20;
    c->fast_rmin = 5;
    c->fast_cd = 10;
    c->hold0 = 100;
    c->hold_max = 1200;
    c->need_add_ms = 50;
    c->add_eps = 1;
    c->eps_win = 600;
    c->low_hold = 0;
    c->bf_all = 0;
    c->ep_gap = 1;
    c->ep_span = 0;
    c->lsolo = 1;
    c->trace = 0;
    c->pb_win = 0; /* W707: aus (alt); loc_ls_calm setzt 600/1200/9600 */
    c->pb_base = 1200;
    c->pb_max = 9600;
    c->fast_ovh = 0; /* W868: aus (alt); loc_ls_calm setzt 4 */
}

static int cl(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

int lsarb_cfg_parse(lsarb_cfg *c, const char *s)
{
    static const struct { const char *k; size_t off; int lo, hi; } K[] = {
        {"lmin", offsetof(lsarb_cfg, lmin), 1, 20},           {"lmax", offsetof(lsarb_cfg, lmax), 2, 100},
        {"add_win", offsetof(lsarb_cfg, add_win), 4, 200},    {"add_stalls", offsetof(lsarb_cfg, add_stalls), 1, 100},
        {"add_cd", offsetof(lsarb_cfg, add_cd), 0, 200},      {"add_max", offsetof(lsarb_cfg, add_max), 0, 60},      {"drop_win", offsetof(lsarb_cfg, drop_win), 4, 250},
        {"drop_rmin", offsetof(lsarb_cfg, drop_rmin), 1, 50}, {"drop_cd", offsetof(lsarb_cfg, drop_cd), 1, 1000},
        {"fast_win", offsetof(lsarb_cfg, fast_win), 4, 250},  {"fast_rmin", offsetof(lsarb_cfg, fast_rmin), 2, 100},
        {"fast_cd", offsetof(lsarb_cfg, fast_cd), 1, 1000},   {"hold0", offsetof(lsarb_cfg, hold0), 0, 10000},
        {"hold_max", offsetof(lsarb_cfg, hold_max), 0, 100000}, {"need_add_ms", offsetof(lsarb_cfg, need_add_ms), 0, 1000},
        {"add_eps", offsetof(lsarb_cfg, add_eps), 1, 10},     {"eps_win", offsetof(lsarb_cfg, eps_win), 20, 2400},
        {"low_hold", offsetof(lsarb_cfg, low_hold), 0, 200},  {"bf_all", offsetof(lsarb_cfg, bf_all), 0, 1},
        {"ep_gap", offsetof(lsarb_cfg, ep_gap), 1, 200},      {"ep_span", offsetof(lsarb_cfg, ep_span), 0, 600},
        {"lsolo", offsetof(lsarb_cfg, lsolo), 0, 20},         {"trace", offsetof(lsarb_cfg, trace), 0, 1},
        {"pb_win", offsetof(lsarb_cfg, pb_win), 0, 2400},     {"pb_base", offsetof(lsarb_cfg, pb_base), 20, 24000},
        {"pb_max", offsetof(lsarb_cfg, pb_max), 20, 72000},  {"fast_ovh", offsetof(lsarb_cfg, fast_ovh), 0, 60},
    };
    int bad = 0;
    if (!s) return 0;
    while (*s) {
        char key[24];
        size_t n = 0, i;
        long v;
        char *e;
        while (*s == ',' || *s == ';' || *s == ' ') s++;
        if (!*s) break;
        while (s[n] && s[n] != '=' && s[n] != ',' && s[n] != ';' && n < sizeof key - 1) n++;
        memcpy(key, s, n);
        key[n] = 0;
        s += n;
        if (*s != '=') { bad++; while (*s && *s != ',' && *s != ';') s++; continue; }
        s++;
        v = strtol(s, &e, 10);
        if (e == s) { bad++; while (*s && *s != ',' && *s != ';') s++; continue; }
        s = e;
        for (i = 0; i < sizeof K / sizeof K[0]; i++) {
            if (strcmp(K[i].k, key) == 0) {
                *(int *)((char *)c + K[i].off) = cl((int)v, K[i].lo, K[i].hi);
                break;
            }
        }
        if (i == sizeof K / sizeof K[0]) bad++;
        while (*s && *s != ',' && *s != ';') s++;
    }
    if (c->lmax < c->lmin + 1) c->lmax = c->lmin + 1;
    if (c->pb_max < c->pb_base) c->pb_max = c->pb_base;
    return bad;
}

void lsarb_reset(lsarb_st *st, const lsarb_cfg *c)
{
    memset(st, 0, sizeof *st);
    st->hold = c->hold0;
    st->need = c->lmin;
}

int lsarb_need_update(lsarb_st *st, const lsarb_cfg *c, int rtt)
{
    int cand, cand_hi;
    if (c->need_add_ms <= 0 || rtt <= 0) {
        st->need = c->lmin;
        return st->need;
    }
    if (rtt > 10000) rtt = 10000;
    cand = (rtt + c->need_add_ms + 99) / 100;
    cand_hi = (rtt + c->need_add_ms + 40 + 99) / 100; /* Hysterese: runter erst 40 ms unter der Schwelle */
    if (cand < c->lmin) cand = c->lmin;
    if (cand > c->lmax - 1) cand = c->lmax - 1;
    if (cand > st->need) st->need = cand;
    else if (cand < st->need && cand_hi < st->need) st->need = cand; /* W707: Sperre bleibt (RTT schwankt, Lauf B300n) */
    if (st->need < c->lmin) st->need = c->lmin;
    return st->need;
}

int lsarb_timekeeper(int npl, uint32_t mask)
{
    int i;
    for (i = 0; i < npl && i < 32; i++) {
        if (mask & (1u << i)) return i;
    }
    return -1;
}

void lsarb_measure(const lsarb_in *in, lsarb_out *o)
{
    int i, qmax = 0, qmin = 0x7F, r = 0x7FFF, npl = in->npl > LSARB_MAXP ? LSARB_MAXP : in->npl;
    memset(o, 0, sizeof *o);
    for (i = 0; i < npl; i++) {
        if (!(in->mask & (1u << i))) continue;
        if (in->q[i] > qmax) qmax = in->q[i];
        if (in->q[i] < qmin) qmin = in->q[i];
        if (i != in->self && in->q[i] < r) r = in->q[i];
    }
    if (qmax < 1) qmax = 1; /* wie 0x1D111..0x1D12B */
    if (qmax > 10000) qmax = 10000;
    o->qmax = qmax;
    o->qmin = qmin;
    o->r = r == 0x7FFF ? -1 : r;
    o->lead = (in->self >= 0 && in->self < LSARB_MAXP) ? in->q[in->self] : 0;
    o->steps = 1;
    /* 0x1D202: Nachholen (zwei Schritte je Bild), wenn der eigene Ring der knappste ist (wir liegen zurueck) */
    if (qmax - qmin > 1 && in->local >= 0 && in->local < LSARB_MAXP && (in->mask & (1u << in->local)) &&
        in->q[in->local] == qmin)
        o->steps = 2;
}

/* Taktgeber-Durchgang einmal je Tick wie 0x1D23C..0x1D25A ([0x2C9B40] = zuletzt bearbeiteter Tick) */
static int tk_pass(lsarb_ovars *ov, const lsarb_in *in)
{
    if (lsarb_timekeeper(in->npl, in->mask) != in->self) {
        ov->lasttick = in->tick;
        ov->have_last = 1;
        return 0;
    }
    if (ov->have_last && ov->lasttick == in->tick) return 0;
    ov->lasttick = in->tick;
    ov->have_last = 1;
    return 1;
}

void lsarb_orig_step(lsarb_ovars *ov, const lsarb_in *in, lsarb_out *o)
{
    int i, npl = in->npl > LSARB_MAXP ? LSARB_MAXP : in->npl, f, dmax, D = ov->D, all;
    lsarb_measure(in, o);
    /* 0x1D156..0x1D1FC: D-Regelung (jeder Client, jeder Aufruf) */
    f = cl(6 - D, 1, 3);
    if (ov->cool == 0 && (in->tick % 20u) == 0 && o->qmax - o->qmin > 2) D++;
    if ((in->tick % (uint32_t)(f * 300)) == 0 && o->qmax - o->qmin < 2) D--;
    dmax = cl(3 * ov->delay0, 6, 10);
    if (D < 2) D = 2;
    else if (D > dmax) D = dmax;
    ov->D = D;
    if (!tk_pass(ov, in)) return;
    o->tk_pass = 1;
    if (ov->cool != 0) { /* 0x1D37A */
        ov->cool--;
        return;
    }
    if (o->qmin >= D) {
        ov->xcnt = 0;
    } else if (ov->xcnt <= 0) {
        ov->xcnt++;
    } else {
        o->flags_or |= LSARB_F_EXTRA; /* 0x1D2CE */
        ov->cool = o->qmax;
        goto kick;
    }
    for (all = 1, i = 0; i < npl; i++) { /* 0x1D2E5: alle >= D+1 -> Rahmen weg */
        if ((in->mask & (1u << i)) && in->q[i] < D + 1) { all = 0; break; }
    }
    if (all) {
        o->flags_or |= LSARB_F_DROP;
        ov->cool = o->qmax;
    }
kick: /* 0x1D31D */
    if (o->qmax > LSARB_KICK_Q) {
        for (i = 0; i < npl; i++) {
            if ((in->mask & (1u << i)) && in->q[i] == o->qmax) o->mask_clear |= 1u << i;
        }
    }
}

static void win(const lsarb_st *st, int w, int *rmin, int *stalls)
{
    int k, n = (int)(st->hn < (uint32_t)w ? st->hn : (uint32_t)w), rm = 255, s = 0;
    for (k = 0; k < n; k++) {
        uint32_t j = (st->hn - 1u - (uint32_t)k) % LSARB_HIST;
        if (st->hr[j] < rm) rm = st->hr[j];
        s += st->hs[j];
    }
    *rmin = rm;
    *stalls = s;
}

/* W577: getrennte Stau-Phasen (Beginn einer Folge von Ticks mit Stau-Bildern) in den letzten w Ticks */
static int win_eps(const lsarb_st *st, uint32_t now, int w)
{
    uint32_t k, n = st->ep_n < 8u ? st->ep_n : 8u;
    int eps = 0;
    for (k = 0; k < n; k++)
        if (now - st->ep_t[(st->ep_n - 1u - k) % 8u] <= (uint32_t)w) eps++;
    return eps;
}

void lsarb_cu_reset(lsarb_cu *cu)
{
    memset(cu, 0, sizeof *cu);
    cu->steps = 1;
}

int lsarb_cu_step(lsarb_cu *cu, int pace, uint32_t frame, int want)
{
    if (pace < 101) pace = 101;
    if (pace > 200) pace = 200;
    if (!cu->have || frame != cu->frame) { /* erster Aufruf in einem neuen Bild */
        cu->have = 1;
        cu->frame = frame;
        if (want) {
            cu->want_frames++;
            cu->off = 0;
            if (!cu->on) {
                cu->on = 1;
                cu->ph_n++;
                cu->ph_cur = 0;
                /* erster Zusatzschritt einer Phase sofort (wie das Original): ein Tick Rueckstand wird sofort aufgeholt,
                 * sonst warten die anderen auf uns (Labor Z_NS58: 3x so viele Stau-Bilder); erst laengeres Aufholen
                 * verteilt das Tempo */
                if (cu->acc < 200 - pace) cu->acc = 200 - pace;
            }
            cu->ph_cur++;
            cu->ph_frames++;
            if (cu->ph_cur > cu->ph_max) cu->ph_max = cu->ph_cur;
            {
                int pe = pace; /* W577: lange Phase -> Tempo steigt bis 200 */
                if (cu->ph_cur > LSARB_CU_ESC) pe += 25 * (int)((cu->ph_cur - LSARB_CU_ESC) / LSARB_CU_ESC_STEP + 1u);
                if (pe > 200) pe = 200;
                cu->pace_eff = pe;
                cu->acc += pe - 100;
            }
            if (cu->acc >= 100) {
                cu->acc -= 100;
                cu->steps = 2;
                cu->xsteps++;
            } else {
                cu->steps = 1;
            }
        } else {
            if (cu->on && ++cu->off >= LSARB_CU_GAP) cu->on = 0;
            cu->steps = 1;
        }
    }
    if (pace >= 200) return want ? 2 : 1; /* Original: je Aufruf (0x1D0D4 setzt 1, 0x1D232 setzt 2) */
    return cu->steps;
}

void lsarb_bu_step(lsarb_bu *b, int L)
{
    if (!b->have) {
        b->have = 1;
        b->stable = L;
        b->cnt = 0;
        return;
    }
    if (L == b->stable) {
        b->cnt = 0;
        return;
    }
    if (b->cnt == 0 || L != b->cand) {
        b->cand = L;
        b->cnt = 1;
    } else {
        b->cnt++;
    }
    if (b->cnt >= LSARB_BU_HOLD) {
        if (L > b->stable) {
            b->up++;
            b->up_t += (uint32_t)(L - b->stable);
        } else {
            b->dn++;
            b->dn_t += (uint32_t)(b->stable - L);
        }
        b->stable = L;
        b->cnt = 0;
    }
}

void lsarb_tk_step(const lsarb_cfg *c, lsarb_st *st, lsarb_ovars *ov, const lsarb_in *in, lsarb_out *o)
{
    uint32_t sd;
    int L, r, rmin, stalls, floor;
    lsarb_measure(in, o);
    if (!tk_pass(ov, in)) return;
    o->tk_pass = 1;
    if (st->have && in->tick < st->last_tick) lsarb_reset(st, c); /* neue Mission im selben Prozess */
    sd = st->have && in->stall_total >= st->last_stall ? in->stall_total - st->last_stall : 0u;
    st->last_stall = in->stall_total;
    st->last_dec = LSARB_DEC_NONE; /* W707: Diagnose */
    st->last_sd = sd;
    st->last_tick = in->tick;
    st->have = 1;
    L = o->lead;
    r = o->r;
    if (o->qmax > LSARB_KICK_Q) st->n_spike++;
    if (r < 0) { /* allein: kein Mitspieler-Ring zu regeln */
        /* W643: Solo (ein Spielerplatz) - Start-Vorlauf auf lsolo abbauen (je fast_cd Ticks ein Rahmen, wie der Abbau
         * eines Ueberhangs); mit Mitspielern (Platz frei geworden) bleibt es beim alten Verhalten */
        if (c->lsolo > 0 && in->npl == 1 && L > c->lsolo) {
            if (st->cd > 0) { st->cd--; return; }
            o->flags_or |= LSARB_F_DROP;
            st->cd = c->fast_cd;
            st->n_solo++;
            st->last_dec = LSARB_DEC_SOLO;
            st->last_drop = in->tick;
        }
        return;
    }
    st->hr[st->hn % LSARB_HIST] = (uint8_t)cl(r, 0, 255);
    st->hs[st->hn % LSARB_HIST] = (uint8_t)cl((int)(sd > 255u ? 255u : sd), 0, 255);
    if (sd) { /* W577: neue Stau-Phase, wenn der letzte Stau-Tick mehr als ep_gap Ticks zurueckliegt */
        if (!st->in_ep || in->tick - st->ep_last > (uint32_t)c->ep_gap) {
            st->ep_t[st->ep_n++ % 8u] = in->tick;
            st->ep_first = in->tick;
        }
        st->ep_last = in->tick;
        st->in_ep = 1;
    }
    st->hn++;
    if (c->pb_win > 0) { /* W707: Probe gehalten (kein Zusatzrahmen binnen pb_win) -> Sperre halbieren; Sperre abgelaufen */
        if (st->pb_lvl > 0 && in->tick - st->pb_t > (uint32_t)c->pb_win) {
            st->pb_lvl = 0;
            st->pb_back /= 2;
            if (st->pb_back < c->pb_base) st->pb_back = 0;
        }
        if (st->pb_block > 0 && (int32_t)(in->tick - st->pb_until) >= 0) {
            st->pb_block = 0;
            st->pb_held_on = 0;
        }
    }
    if (st->cd > 0) st->cd--;
    if (st->hold > c->hold0 && in->tick - st->last_add > (uint32_t)(4 * st->hold)) { /* Sperrzeit klingt ab */
        st->hold /= 2;
        if (st->hold < c->hold0) st->hold = c->hold0;
        st->last_add = in->tick;
    }
    if (st->cd > 0) return;
    floor = st->need > c->lmin ? st->need : c->lmin;
    win(st, c->add_win, &rmin, &stalls);
    /* W577 (loc_ls_calm): einzelne kurze Stau-Phase - nicht anheben. Waehrend bzw. direkt nach dieser Phase (bis ep_gap
     * Ticks nach dem letzten Stau-Tick) gilt auch ein Absacken unter die Untergrenze als Teil der Spitze (Lauf X_NSP: der
     * Vorlauf las nach dem Aussetzer 2 statt 3 und umging die Regel); bleibt er danach darunter, hebt der Regler an */
    if (c->add_eps > 1 && st->in_ep && in->tick - st->ep_last <= (uint32_t)c->ep_gap &&
        (stalls >= c->add_stalls || L < floor) && L < floor + c->add_max && L < c->lmax &&
        win_eps(st, in->tick, c->eps_win) < c->add_eps &&
        (c->ep_span <= 0 || in->tick - st->ep_first <= (uint32_t)c->ep_span)) {
        int k;
        st->n_calm++;
        st->last_dec = LSARB_DEC_CALM;
        for (k = 0; k < LSARB_HIST; k++) st->hs[k] = 0; /* diese Phase zaehlt nicht mehr (Phasen merkt ep_t) */
        stalls = 0;
        if (L < floor) return;
    }
    if (L < floor) { /* W577: Unterschreitung muss low_hold Ticks anhalten (kurzes Absacken nach einem Stau) */
        st->low_n++;
    } else {
        st->low_n = 0;
    }
    if (L < floor && st->low_n <= c->low_hold && !(stalls >= c->add_stalls && L < floor + c->add_max)) {
        if (st->low_n == 1) st->n_low_held++;
        st->last_dec = LSARB_DEC_LOWHELD;
        return;
    }
    if (L < c->lmax && ((stalls >= c->add_stalls && L < floor + c->add_max) || L < floor)) {
        uint32_t k;
        o->flags_or |= LSARB_F_EXTRA;
        st->cd = L + c->add_cd;
        if (stalls >= c->add_stalls) st->n_add++;
        else st->n_add_rtt++;
        st->last_dec = stalls >= c->add_stalls ? LSARB_DEC_ADD_STALL : LSARB_DEC_ADD_FLOOR;
        if (c->pb_win > 0 && st->pb_lvl > 0 && in->tick - st->pb_t <= (uint32_t)c->pb_win) {
            /* W707: die letzte Absenkung hielt nicht - diese Stufe sperren, Sperre waechst je Fehlschlag */
            st->pb_back = st->pb_back ? (2 * st->pb_back > c->pb_max ? c->pb_max : 2 * st->pb_back) : c->pb_base;
            st->pb_block = st->pb_lvl;
            st->pb_until = in->tick + (uint32_t)st->pb_back;
            st->pb_held_on = 0;
            st->n_pb_fail++;
            st->pb_lvl = 0;
        }
        /* Hin und Her: Rahmen-weg laenger sperren. Alt nur nach Stau-Zusatzrahmen; W577 bf_all: auch nach einem
         * Zusatzrahmen wegen der Untergrenze (sonst pendelte L nach jedem Stau 4 -> 5 -> 4, Lauf V200) */
        if ((stalls >= c->add_stalls || c->bf_all) && st->last_drop &&
            in->tick - st->last_drop < (uint32_t)(c->bf_all && 2 * st->hold < LSARB_BF_WIN ? LSARB_BF_WIN : 2 * st->hold)) {
            st->hold *= 2;
            if (st->hold > c->hold_max) st->hold = c->hold_max;
            st->n_bf++;
            if (c->bf_all) st->last_drop = 0; /* ein Hin und Her = eine Verdopplung (bis zum naechsten Runter) */
        }
        st->last_add = in->tick;
        for (k = 0; k < LSARB_HIST; k++) st->hs[k] = 0; /* derselbe Stau zaehlt nicht zweimal */
        return;
    }
    if (L <= floor) return;
    if (st->hn >= (uint32_t)c->fast_win) {
        win(st, c->fast_win, &rmin, &stalls);
        if (stalls == 0 && rmin >= c->fast_rmin && c->fast_ovh > 0 && L - floor <= c->fast_ovh) {
            /* W868: kleiner Ueberhang (z. B. Stau-Zusatzrahmen nach Verlust/Aussetzer) - nicht schnell abbauen, sondern
             * ueber die normale Regel unten (Sperrzeit, Hin und Her, W707-Probe) */
            if (st->fh_add != st->last_add || !st->n_fast_held) {
                st->n_fast_held++;
                st->fh_add = st->last_add;
            }
            st->last_dec = LSARB_DEC_FASTHELD;
        } else if (stalls == 0 && rmin >= c->fast_rmin) { /* grosser Ueberhang: begrenzt abbauen statt rauswerfen */
            o->flags_or |= LSARB_F_DROP;
            st->cd = c->fast_cd;
            st->n_fast++;
            st->last_drop = in->tick;
            st->last_dec = LSARB_DEC_FAST;
            return;
        }
    }
    if (st->hn >= (uint32_t)c->drop_win && in->tick - st->last_add >= (uint32_t)st->hold) {
        win(st, c->drop_win, &rmin, &stalls);
        if (stalls == 0 && rmin >= c->drop_rmin && c->pb_win > 0 && st->pb_block > 0 && L - 1 <= st->pb_block) {
            if (!st->pb_held_on) st->n_pb_held++; /* W707: Stufe nach gescheiterter Probe noch gesperrt */
            st->pb_held_on = 1;
            st->last_dec = LSARB_DEC_PBHELD;
            return;
        }
        if (stalls == 0 && rmin >= c->drop_rmin) {
            if (c->pb_win > 0) { /* W707: Probe auf L-1 beginnt */
                st->pb_lvl = L - 1;
                st->pb_t = in->tick;
            }
            o->flags_or |= LSARB_F_DROP;
            st->cd = c->drop_cd;
            st->n_drop++;
            st->last_drop = in->tick;
            st->last_dec = LSARB_DEC_DROP;
        }
    }
}
