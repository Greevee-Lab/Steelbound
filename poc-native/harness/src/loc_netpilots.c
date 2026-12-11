/* loc_netpilots.c - W788 NET-PANEL-PILOTS: reines Modell der Netz-Uebersicht je Pilot (Beschreibung in loc_netpilots.h). */
#include "loc_netpilots.h"
#include "loc_net_core.h" /* locnet_line_grade (W707) */
#include <string.h>

int lnp_cost(const lnp_link *l)
{
    if (!l || l->path <= 0 || l->rtt < 0) return -1;
    return l->rtt + 2 * (l->jit > 0 ? l->jit : 0);
}

int lnp_grade_from(const lnp_link *l, int prev)
{
    int jit, line, poor, unst;
    if (!l || l->path <= 0 || l->rtt < 0) return LNP_G_NONE;
    jit = l->jit > 0 ? l->jit : 0;
    line = locnet_line_grade(l->loss_pm, jit, l->since_out_ms);
    poor = line == LNQ_POOR || l->rtt >= LNP_PING_POOR;
    if (!poor && prev == LNP_G_POOR) /* bleibt schlecht bis unter die Aus-Schwellen */
        poor = l->loss_pm >= LNP_LOSS_POOR_OFF || jit >= LNP_JIT_POOR_OFF || l->rtt >= LNP_PING_POOR_OFF;
    if (poor) return LNP_G_POOR;
    unst = line == LNQ_UNSTABLE || l->rtt >= LNP_PING_UNST;
    if (!unst && prev >= LNP_G_UNST)
        unst = l->loss_pm >= LNP_LOSS_UNST_OFF || jit >= LNP_JIT_UNST_OFF || l->rtt >= LNP_PING_UNST_OFF;
    return unst ? LNP_G_UNST : LNP_G_GOOD;
}

int lnp_grade(const lnp_link *l)
{
    return lnp_grade_from(l, LNP_G_GOOD);
}

int lnp_id_ok(uint32_t id)
{
    uint8_t b[4];
    memcpy(b, &id, 4); /* Netzbyte-Reihenfolge: b[0] = erstes Oktett */
    if (b[0] != 127u) return 0;
    if (b[1] == 0 && b[2] == 0 && b[3] == 1) return 0;
    if (b[3] == 0 || b[3] == 255) return 0;
    return 1;
}

/* ------------------------------------------------------------------ Draht */
static void w16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static unsigned r16(const uint8_t *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static void w32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); } /* wie put32 des Transports (Speicherbild der vip) */
static uint32_t r32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

int lnp_wire_pack(uint8_t *o, int cap, int nat, const lnp_wire_ent *e, int n)
{
    int i, len;
    if (!o || n < 0 || n > LNP_MAXQ || (n && !e)) return 0;
    len = LNP_WIRE_HDR + n * LNP_WIRE_ENT;
    if (cap < len) return 0;
    o[0] = LNP_WIRE_VER;
    o[1] = (uint8_t)clampi(nat, 0, 3);
    o[2] = (uint8_t)n;
    for (i = 0; i < n; i++) {
        uint8_t *p = o + LNP_WIRE_HDR + i * LNP_WIRE_ENT;
        const lnp_link *l = &e[i].l;
        int so = l->since_out_ms < 0 ? 255 : clampi(l->since_out_ms / 1000, 0, 254);
        w32(p, e[i].id);
        p[4] = (uint8_t)clampi(l->path, 0, 2);
        p[5] = (uint8_t)clampi(l->why, 0, LNP_W_N - 1);
        p[6] = (uint8_t)clampi(l->outs, 0, 255);
        p[7] = (uint8_t)so;
        w16(p + 8, l->rtt < 0 ? 0xFFFFu : (unsigned)clampi(l->rtt, 0, 60000));
        w16(p + 10, l->jit < 0 ? 0xFFFFu : (unsigned)clampi(l->jit, 0, 60000));
        w16(p + 12, (unsigned)clampi(l->loss_pm, 0, 1000));
    }
    return len;
}

int lnp_wire_parse(const uint8_t *b, int len, int *nat, lnp_wire_ent *e, int cap)
{
    int n, i, j;
    if (!b || len < LNP_WIRE_HDR) return LNP_PARSE_BAD;
    if (b[0] > LNP_WIRE_VER) return LNP_PARSE_NEWER; /* spaetere Fassung: still ignorieren (kein Fehler) */
    if (b[0] != LNP_WIRE_VER) return LNP_PARSE_BAD;
    n = b[2];
    if (b[1] > 3 || n > LNP_MAXQ || n > cap || len != LNP_WIRE_HDR + n * LNP_WIRE_ENT) return LNP_PARSE_BAD;
    for (i = 0; i < n; i++) {
        const uint8_t *p = b + LNP_WIRE_HDR + i * LNP_WIRE_ENT;
        unsigned rtt = r16(p + 8), jit = r16(p + 10), loss = r16(p + 12);
        uint32_t id = r32(p);
        if (!lnp_id_ok(id) || p[4] > 2 || p[5] >= LNP_W_N || loss > 1000u) return LNP_PARSE_BAD;
        if ((rtt != 0xFFFFu && rtt > 60000u) || (jit != 0xFFFFu && jit > 60000u)) return LNP_PARSE_BAD;
        for (j = 0; j < i; j++)
            if (e[j].id == id) return LNP_PARSE_BAD; /* doppelt */
        e[i].id = id;
        e[i].l.path = p[4];
        e[i].l.why = p[5];
        e[i].l.outs = p[6];
        e[i].l.since_out_ms = p[7] == 255 ? -1 : (int)p[7] * 1000;
        e[i].l.rtt = rtt == 0xFFFFu ? -1 : (int)rtt;
        e[i].l.jit = jit == 0xFFFFu ? -1 : (int)jit;
        e[i].l.loss_pm = (int)loss;
    }
    if (nat) *nat = b[1];
    return n;
}

/* ------------------------------------------------------------------ Uebersicht */
static int peer_of(const lnp_in *in, uint32_t id)
{
    for (int i = 0; i < in->npeer; i++)
        if (in->p[i].id == id) return i;
    return -1;
}

/* Zwei Meldungen eines Paares zusammenfassen: Relay vor direkt, schlechtere Werte; Grund von der Relay-Seite */
static void merge_link(lnp_link *d, const lnp_link *s, int *relay_by, int s_by, int first)
{
    if (first) {
        *d = *s;
        *relay_by = s->path == 2 ? s_by : -1;
        return;
    }
    if (s->path == 2 && d->path != 2) {
        d->path = 2;
        d->why = s->why;
        *relay_by = s_by;
    } else if (d->path == 0 && s->path > 0) {
        d->path = s->path;
        d->why = s->why;
    }
    if (s->rtt > d->rtt) d->rtt = s->rtt;
    if (s->jit > d->jit) d->jit = s->jit;
    if (s->loss_pm > d->loss_pm) d->loss_pm = s->loss_pm;
    if (s->outs > d->outs) d->outs = s->outs;
    if (s->since_out_ms >= 0 && (d->since_out_ms < 0 || s->since_out_ms < d->since_out_ms)) d->since_out_ms = s->since_out_ms;
}

/* Rang der Auffaelligkeit fuer die Reihenfolge der Paarzeilen (hoeher = wichtiger) */
static int pair_rank(const lnp_pair *p)
{
    return (p->mark ? 1000 : 0) + (p->grade > 0 ? p->grade * 100 : 0) + (p->l.path == 2 ? 50 : 0);
}

/* Rang einer eigenen Verbindung fuer "auffaelligste" (Infopanel): weg > Marke > schlecht > instabil > Relay */
static int row_rank(const lnp_peer *p, const lnp_row *r)
{
    if (!p->up) return 300;
    return (r->mark == LNP_M_SLOW ? 1000 : 0) + (r->grade > 0 ? r->grade * 100 : 0) + (p->l.path == 2 ? 50 : 0);
}

/* ------------------------------------------------------------------ Beruhigung */
void lnp_hold_reset(lnp_hold *h)
{
    if (h) memset(h, 0, sizeof *h);
}

static lnp_hold_ent *hold_find(lnp_hold *h, uint32_t a, uint32_t b, unsigned now, int *fresh)
{
    int i, fr = -1, old = 0;
    for (i = 0; i < LNP_HOLD_N; i++) {
        lnp_hold_ent *e = &h->e[i];
        if (e->used && e->a == a && e->b == b) {
            *fresh = 0;
            return e;
        }
        if (!e->used && fr < 0) fr = i;
        if (e->used && now - e->seen > now - h->e[old].seen) old = i;
    }
    if (fr < 0) fr = old; /* voll: den am laengsten nicht gesehenen ersetzen */
    memset(&h->e[fr], 0, sizeof h->e[fr]);
    h->e[fr].used = 1;
    h->e[fr].a = a;
    h->e[fr].b = b;
    *fresh = 1;
    return &h->e[fr];
}

/* gezeigte Einstufung: Schwellen-Hysterese gegen die gezeigte, schlechter sofort, besser erst nach LNP_GRADE_SETTLE_MS am
 * Stueck (schlechtester Wert der Zeit); l = NULL: keine Verbindung */
static int hold_grade(lnp_hold *h, uint32_t a, uint32_t b, const lnp_link *l, unsigned now)
{
    int fresh, raw;
    lnp_hold_ent *e;
    if (!h) return l ? lnp_grade(l) : LNP_G_NONE;
    e = hold_find(h, a, b, now, &fresh);
    raw = l ? lnp_grade_from(l, fresh ? LNP_G_GOOD : e->grade) : LNP_G_NONE;
    e->seen = now;
    if (fresh || raw == LNP_G_NONE || e->grade == LNP_G_NONE || raw >= e->grade) {
        e->grade = e->cand = raw;
        e->cand_since = now;
        return raw;
    }
    if (e->cand == e->grade) { /* erste bessere Abtastung: Fenster beginnt */
        e->cand = raw;
        e->cand_since = now;
    } else if (raw > e->cand) {
        e->cand = raw;
    }
    if (now - e->cand_since >= LNP_GRADE_SETTLE_MS) e->grade = e->cand;
    return e->grade;
}

void lnp_build(const lnp_in *in, lnp_out *o)
{
    lnp_build_ex(in, NULL, 0, o);
}

void lnp_build_ex(const lnp_in *in, lnp_hold *h, unsigned now_ms, lnp_out *o)
{
    lnp_pair all[LNP_MAXP * (LNP_MAXP - 1) / 2];
    int nall = 0, i, k, best = -1, nconn = 0, worst_rank = 0, drive_row = -1, drive_pair = -1, n, prev_cost = -1, keep = 0;
    if (!o) return;
    memset(o, 0, sizeof *o);
    o->worst = -1;
    if (!in) return;
    o->self_slow = in->in_match && in->self_slow;
    n = in->npeer < LNP_MAXP ? in->npeer : LNP_MAXP;
    /* eigene Verbindungen: Einstufung, "bremst" (W726-Regel, nur im Match), Kosten */
    for (i = 0; i < n; i++) {
        lnp_row *r = &o->row[o->nrow++];
        const lnp_peer *p = &in->p[i];
        int c = p->up ? lnp_cost(&p->l) : -1, rk;
        r->peer = i;
        r->grade = hold_grade(h, p->id, 0, p->up ? &p->l : NULL, now_ms);
        r->mark = (in->in_match && p->up && p->slow) ? LNP_M_SLOW : LNP_M_NONE;
        if (c >= 0) {
            nconn++;
            if (c > best) {
                best = c;
                drive_row = i;
            }
        }
        rk = row_rank(p, r);
        if (rk > worst_rank) {
            worst_rank = rk;
            o->worst = i;
        }
    }
    /* Paare der anderen: beide Piloten bekannt, nicht man selbst; beide Meldungen eines Paares zusammen */
    for (i = 0; i < in->nrep && i < LNP_MAXREP; i++) {
        const lnp_rep *rp = &in->r[i];
        int a = peer_of(in, rp->from), b = peer_of(in, rp->to), lo, hi, found = -1;
        if (a < 0 || b < 0 || a == b || a >= n || b >= n) continue;
        lo = a < b ? a : b;
        hi = a < b ? b : a;
        for (k = 0; k < nall; k++)
            if (all[k].a == lo && all[k].b == hi) found = k;
        if (found < 0) {
            if (nall >= (int)(sizeof all / sizeof all[0])) continue;
            found = nall++;
            memset(&all[found], 0, sizeof all[found]);
            all[found].a = lo;
            all[found].b = hi;
            merge_link(&all[found].l, &rp->l, &all[found].relay_by, a, 1);
        } else {
            merge_link(&all[found].l, &rp->l, &all[found].relay_by, a, 0);
        }
    }
    for (k = 0; k < nall; k++) {
        int c = lnp_cost(&all[k].l);
        uint32_t ia = in->p[all[k].a].id, ib = in->p[all[k].b].id;
        all[k].grade = hold_grade(h, ia < ib ? ia : ib, ia < ib ? ib : ia, &all[k].l, now_ms);
        all[k].mark = LNP_M_NONE;
        if (c >= 0) {
            nconn++;
            if (c > best) { /* Gleichstand: die eigene Verbindung bleibt (sie zeigt der Spieler zuerst) */
                best = c;
                drive_pair = k;
                drive_row = -1;
            }
        }
    }
    /* Beruhigung: der bisherige Traeger des Dreiecks behaelt es, solange niemand deutlich langsamer ist */
    if (h && h->drv_on) {
        int pr = -1, pp = -1;
        for (i = 0; i < n; i++)
            if (h->drv_b == 0 && in->p[i].id == h->drv_a && in->p[i].up) pr = i;
        for (k = 0; k < nall && pr < 0; k++) {
            uint32_t ia = in->p[all[k].a].id, ib = in->p[all[k].b].id;
            if ((ia < ib ? ia : ib) == h->drv_a && (ia < ib ? ib : ia) == h->drv_b) pp = k;
        }
        prev_cost = pr >= 0 ? lnp_cost(&in->p[pr].l) : pp >= 0 ? lnp_cost(&all[pp].l) : -1;
        if (prev_cost > LNP_DRIVE_MIN_MS - LNP_DRIVE_HYST_MS) {
            int margin = prev_cost / 10 > LNP_DRIVE_MARGIN_MS ? prev_cost / 10 : LNP_DRIVE_MARGIN_MS;
            if (best < prev_cost + margin) {
                keep = 1;
                drive_row = pr;
                drive_pair = pr >= 0 ? -1 : pp;
            }
        }
    }
    /* "bestimmt die Eingabeverzoegerung": mindestens zwei bekannte Verbindungen, Vorlauf ueber dem Minimum; "bremst" hat
     * auf derselben Zeile Vorrang (gemessen) */
    if (nconn >= 2 && (keep || best > LNP_DRIVE_MIN_MS)) {
        if (drive_row >= 0) {
            if (o->row[drive_row].mark == LNP_M_NONE) o->row[drive_row].mark = LNP_M_DRIVE;
            o->drive_kind = 1;
        } else if (drive_pair >= 0) {
            all[drive_pair].mark = LNP_M_DRIVE;
            o->drive_kind = 2;
        }
    }
    if (h) { /* Traeger merken (Kennungen) */
        h->drv_on = o->drive_kind != 0;
        if (o->drive_kind == 1) {
            h->drv_a = in->p[drive_row].id;
            h->drv_b = 0;
        } else if (o->drive_kind == 2) {
            uint32_t ia = in->p[all[drive_pair].a].id, ib = in->p[all[drive_pair].b].id;
            h->drv_a = ia < ib ? ia : ib;
            h->drv_b = ia < ib ? ib : ia;
        }
    }
    /* Paarzeilen: auffaellige zuerst (Marke, schlecht, instabil, Relay), bei Gleichstand nach Kosten; direkte und gute
     * nur zaehlen (eine Sammelzeile), was nicht mehr passt ebenso */
    for (i = 0; i < nall; i++) {
        int bi = -1, br = -1, bc = -2;
        for (k = 0; k < nall; k++) {
            int r, c;
            if (all[k].a < 0) continue;
            r = pair_rank(&all[k]);
            c = lnp_cost(&all[k].l);
            if (r > br || (r == br && c > bc)) {
                bi = k;
                br = r;
                bc = c;
            }
        }
        if (bi < 0) break;
        if (br == 0 && all[bi].l.path == 1 && all[bi].grade == LNP_G_GOOD) o->pairs_ok++;
        else if (o->npair < LNP_PAIRS_SHOW) o->pair[o->npair++] = all[bi];
        else o->pairs_more++;
        all[bi].a = -1;
    }
}
