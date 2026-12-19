/* loc_route.c - W395 LOC-ROUTE: Wegwahl je Mitspieler (reine Logik, siehe loc_route.h). */
#include "loc_route.h"
#include <math.h>
#include <string.h>

void locroute_init(locroute *r)
{
    memset(r, 0, sizeof *r);
    r->active = -1;
    r->cand = -1;
    r->dual = -1;
}

void locroute_set_avail(locroute *r, int slot, int avail, double now)
{
    locroute_path *p;
    if (slot < 0 || slot >= LOCROUTE_MAXP) return;
    p = &r->p[slot];
    avail = avail ? 1 : 0;
    if (p->avail == avail) return;
    if (avail) {
        unsigned short seq = p->seq;
        double left = p->left_at;
        memset(p, 0, sizeof *p);
        p->seq = seq; /* Probennummern laufen weiter (spaete Antworten alter Proben treffen nichts) */
        p->left_at = left; /* W855: Hin-und-Her-Erkennung ueberdauert einen kurzen Wegfall */
        p->avail = 1;
        p->avail_at = now;
        p->next_probe = now;
        if (r->start == 0) r->start = now > 0 ? now : 0.001;
    } else {
        p->avail = 0;
        p->n = 0;
    }
}

int locroute_probe_due(locroute *r, int slot, double now, unsigned short *seq)
{
    locroute_path *p;
    double ivl;
    int k;
    if (slot < 0 || slot >= LOCROUTE_MAXP) return 0;
    p = &r->p[slot];
    if (!p->avail || now < p->next_probe) return 0;
    /* W855: der aktive Weg bleibt auch im Ausfall im schnellen Takt (gehaltener Weg: Wiederkehr sofort erkennen, sonst
     * gewinnt nach einem Aussetzer der eigenen Leitung der andere Weg das Rennen um den Lebensbeweis) */
    if (locroute_alive(p, now) == 0 && p->n > 0 && slot != r->active) ivl = LOCROUTE_IVL_DEAD;
    else if (!r->decided || slot == r->active) ivl = slot == r->active ? LOCROUTE_IVL_ACTIVE : LOCROUTE_IVL_FAST;
    else ivl = LOCROUTE_IVL;
    if (ivl != LOCROUTE_IVL_DEAD) p->ivl = ivl;
    /* nicht aufholen (nach einer Pause des Zeitgebers keine Salve) */
    p->next_probe = (now - p->next_probe > ivl) ? now + ivl : p->next_probe + ivl;
    k = p->seq % LOCROUTE_RING;
    p->rs[k] = p->seq;
    p->rt[k] = now > 0 ? now : 0.001;
    p->rg[k] = 0;
    if (seq) *seq = p->seq;
    p->seq++;
    return 1;
}

int locroute_probe_ack(locroute *r, int slot, unsigned short seq, double now)
{
    locroute_path *p;
    double s;
    int k, steady;
    if (slot < 0 || slot >= LOCROUTE_MAXP) return 0;
    p = &r->p[slot];
    k = seq % LOCROUTE_RING;
    if (!p->avail || p->rs[k] != seq || p->rt[k] <= 0 || p->rg[k] || p->rt[k] < p->avail_at) return 0;
    s = now - p->rt[k];
    if (s < 0 || s > 5000.0) return 0;
    steady = p->n > 0 && locroute_alive(p, now) == 2; /* W855: Antwort ohne vorherige Luecke (vor dem Eintragen pruefen) */
    if (!steady) p->ok_since = now;
    p->rg[k] = 1;
    if (p->n == 0) {
        p->srtt = s;
        p->jit = s / 4.0;
    } else {
        p->jit = 0.75 * p->jit + 0.25 * fabs(s - p->srtt);
        p->srtt = 0.875 * p->srtt + 0.125 * s;
    }
    p->n++;
    p->last_ok = now;
    if (p->next_probe > now + LOCROUTE_IVL) p->next_probe = now + LOCROUTE_IVL_FAST; /* Weg wieder da: normaler Takt */
    return 1;
}

double locroute_loss(const locroute_path *p, double now)
{
    int i, ev = 0, lost = 0;
    double to = p->n ? 2.0 * p->srtt + 4.0 * p->jit + 200.0 : 1000.0;
    if (to < 400.0) to = 400.0;
    for (i = 0; i < LOCROUTE_RING; i++) {
        if (p->rt[i] <= 0 || p->rt[i] < p->avail_at) continue;
        if (p->rg[i]) {
            ev++;
        } else if (now - p->rt[i] > to) {
            ev++;
            lost++;
        }
    }
    return ev >= 4 ? (double)lost / (double)ev : 0.0;
}

double locroute_far_extra(double base)
{
    return base > LOCROUTE_FAR_MS ? LOCROUTE_FAR_K * (base - LOCROUTE_FAR_MS) : 0.0;
}

double locroute_hyst(double score)
{
    double h = LOCROUTE_HYST_REL * score;
    return h > LOCROUTE_HYST_MS ? h : LOCROUTE_HYST_MS;
}

int locroute_alive(const locroute_path *p, double now)
{
    double base, ago, ivl;
    if (!p->avail) return 0;
    if (p->n == 0) return (now - p->avail_at < 1500.0) ? 1 : 0;
    base = p->srtt + 4.0 * p->jit;
    ivl = p->ivl > 0 ? p->ivl : LOCROUTE_IVL;
    ago = now - p->last_ok;
    /* W494: auf weiten Wegen (Basis > 150 ms) reissen Burst-Verluste von 4-6 Proben sonst die Ausfallgrenze (Wechsel
     * ohne echten Ausfall, Weg springt). Zuschlag 1,5 x (Basis - 150 ms); darunter unveraendert. */
    if (ago > 3.0 * ivl + base + 100.0 + locroute_far_extra(base)) return 0;
    if (ago > ivl + base + 30.0) return 1;
    return 2;
}

double locroute_score(const locroute_path *p, double now)
{
    if (!p->avail || p->n < LOCROUTE_MIN_SAMPLES || locroute_alive(p, now) == 0) return -1.0;
    return p->srtt + LOCROUTE_JIT_W * p->jit + LOCROUTE_LOSS_W * locroute_loss(p, now);
}

static int best_excl(const locroute *r, double now, int fallback, int excl)
{
    int i, b = -1;
    double bs = 0, d;
    for (i = 0; i < LOCROUTE_MAXP; i++) {
        double s;
        if (i == excl) continue;
        s = locroute_score(&r->p[i], now);
        if (s < 0) continue;
        if (b < 0 || s < bs) {
            b = i;
            bs = s;
        }
    }
    if (b > 0 && excl != 0) { /* direkt bei Gleichstand bevorzugen */
        d = locroute_score(&r->p[0], now);
        if (d >= 0 && d - bs < fmax(LOCROUTE_TIE_MS, LOCROUTE_TIE_REL * d)) b = 0;
    }
    if (b >= 0 || !fallback) return b;
    for (i = 0; i < LOCROUTE_MAXP; i++) {
        if (i != excl && locroute_alive(&r->p[i], now) >= 1) return i;
    }
    return -1;
}

int locroute_best(const locroute *r, double now, int fallback)
{
    return best_excl(r, now, fallback, -1);
}

double locroute_min_gap(const locroute *r, double now)
{
    int f = r->flap - (int)((now - r->last_switch) / LOCROUTE_FLAP_DECAY_MS); /* Ruhe baut die Stufe ab */
    f = f < 0 ? 0 : (f > LOCROUTE_FLAP_MAX ? LOCROUTE_FLAP_MAX : f);
    return LOCROUTE_MIN_GAP_MS * (double)(1 << f);
}

static void sw(locroute *r, int to, double now, int why, int *pwhy)
{
    if (to == r->active) return;
    if ((why == 2 || why == 3) && r->active >= 0) { /* W855: Hin und Her erkennen (nach der ersten Wahl) */
        int dec = (int)((now - r->last_switch) / LOCROUTE_FLAP_DECAY_MS);
        r->flap = r->flap > dec ? r->flap - dec : 0;
        if (r->p[to].left_at > 0 && now - r->p[to].left_at < LOCROUTE_FLAP_WIN_MS && r->flap < LOCROUTE_FLAP_MAX) r->flap++;
        r->p[r->active].left_at = now > 0 ? now : 0.001;
    }
    r->holding = 0;
    r->dual = r->active;
    r->dual_until = now + LOCROUTE_DUAL_MS;
    if (why == 2 || why == 3) r->nswitch++; /* erste Wahl und vorlaeufige Wege zaehlen nicht */
    if (why == 3) {
        r->kick = 1;
        r->nfail++;
        r->switch_ms = now - r->p[r->active].last_ok;
    }
    r->active = to;
    r->last_switch = now;
    r->cand = -1;
    if (pwhy) *pwhy = why;
}

int locroute_step(locroute *r, double now, int ready, int *why)
{
    int act = r->active, alive_a, i, b;
    if (why) *why = 0;
    if (r->start == 0) return act;
    alive_a = act >= 0 ? locroute_alive(&r->p[act], now) : 0;
    if (!r->decided) {
        int all = 1;
        if (act < 0 || alive_a == 0) {
            b = best_excl(r, now, 1, act);
            if (b >= 0) sw(r, b, now, 4, why);
        }
        for (i = 0; i < LOCROUTE_MAXP; i++) {
            const locroute_path *p = &r->p[i];
            if (p->avail && p->n < LOCROUTE_MIN_SAMPLES && locroute_alive(p, now) != 0) all = 0;
        }
        if ((now - r->start >= LOCROUTE_MEASURE_MS && ready && all) || now - r->start >= LOCROUTE_MEASURE_MAX) {
            r->decided = 1;
            b = locroute_best(r, now, 1);
            if (b >= 0 && b != r->active) sw(r, b, now, 1, why);
            r->last_switch = now;
        }
        return r->active;
    }
    if (act < 0) {
        b = locroute_best(r, now, 1);
        if (b >= 0) sw(r, b, now, 4, why);
        return r->active;
    }
    if (alive_a == 0) { /* Ausfall: sofort auf den naechsten lebenden Weg - W855: nur mit Lebensbeweis */
        b = best_excl(r, now, 1, act);
        if (b >= 0) {
            const locroute_path *pa = &r->p[act], *pb = &r->p[b];
            double ivl = pa->ivl > 0 ? pa->ivl : LOCROUTE_IVL;
            double proof = ivl + pa->srtt + 4.0 * pa->jit + LOCROUTE_PROOF_MS;
            if (locroute_alive(pb, now) == 2 && pb->n > 0 &&
                (pb->ok_since <= pa->last_ok || now - pb->ok_since >= proof)) {
                sw(r, b, now, 3, why);
                return r->active;
            }
            /* alle Wege still (eigene Leitung) bzw. der andere antwortet erst seit eben: Weg halten, Offenes doppelt */
            if (!r->holding) {
                r->holding = 1;
                r->nhold++;
            }
            if (locroute_dual(r, now) != b) r->kick = 1;
            r->dual = b;
            r->dual_until = now + 300.0;
        }
        return r->active;
    }
    r->holding = 0;
    if (alive_a == 1) { /* verdaechtig: doppelt senden, bis klar ist, ob der Weg ausfaellt */
        b = best_excl(r, now, 1, act);
        if (b >= 0 && (r->dual != b || r->dual_until < now + 300.0)) {
            if (locroute_dual(r, now) != b) { /* Verdacht beginnt: Offenes sofort auch ueber den zweiten Weg */
                r->kick = 1;
                r->nsuspect++;
            }
            r->dual = b;
            r->dual_until = now + 300.0;
        }
    }
    b = locroute_best(r, now, 0);
    if (b >= 0 && b != act) {
        double sa = locroute_score(&r->p[act], now), sb = locroute_score(&r->p[b], now);
        if (sa >= 0 && sa - sb > locroute_hyst(sa)) { /* W494: ab 250 ms Bewertung 10 % statt fest 25 ms */
            if (r->cand != b) {
                r->cand = b;
                r->cand_since = now;
            } else if (now - r->cand_since >= LOCROUTE_SUSTAIN_MS && now - r->last_switch >= locroute_min_gap(r, now) &&
                       now - r->p[b].ok_since >= locroute_min_gap(r, now)) { /* W855: Ziel antwortet so lange lueckenlos */
                sw(r, b, now, 2, why);
            }
            return r->active;
        }
    }
    r->cand = -1;
    return r->active;
}

int locroute_dual(const locroute *r, double now)
{
    if (r->dual < 0 || r->dual == r->active || now >= r->dual_until || !r->p[r->dual].avail) return -1;
    return r->dual;
}
