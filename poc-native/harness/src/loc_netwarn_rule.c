/* loc_netwarn_rule.c - W726 NET-INDICATOR: Regeln des Netz-Hinweises (Beschreibung und Schwellen in loc_netwarn_rule.h).
 * Rein: keine Spielspeicher-, Log- oder Konfigurationszugriffe, Zeit von aussen. */
#include "loc_netwarn_rule.h"
#include <string.h>

static int lnw_since(unsigned now, unsigned t)
{
    return (int)(now - t);
}

void lnw_reset(lnw_state *st)
{
    if (st) memset(st, 0, sizeof *st);
}

static lnw_pst *lnw_pst_get(lnw_state *st, uint32_t id, unsigned now)
{
    int i, fr = -1, old = -1;
    for (i = 0; i < LNW_MAXP; i++) {
        if (st->p[i].used && st->p[i].id == id) return &st->p[i];
        if (!st->p[i].used && fr < 0) fr = i;
        if (st->p[i].used && (old < 0 || lnw_since(st->p[old].seen_ms, st->p[i].seen_ms) > 0)) old = i;
    }
    if (fr < 0) fr = old; /* mehr als LNW_MAXP Mitspieler gesehen: den am laengsten nicht gesehenen ersetzen */
    if (fr < 0) return NULL;
    memset(&st->p[fr], 0, sizeof st->p[fr]);
    st->p[fr].used = 1;
    st->p[fr].id = id;
    st->p[fr].seen_ms = now;
    return &st->p[fr];
}

/* Bedingung mit Mindestdauer (an) und Halte-Bedingung mit Nachlauf (aus). Rueckgabe 1 = gerade aktiv geworden. */
static int lnw_kind(lnw_pst *s, int k, int on, int hold, unsigned now, int on_ms, int off_ms, int val)
{
    int rise = 0;
    if (on) {
        if (!s->on_t[k]) s->on_t[k] = now | 1u;
    } else {
        s->on_t[k] = 0;
    }
    if (!s->act[k]) {
        if (on && lnw_since(now, s->on_t[k]) >= on_ms) {
            s->act[k] = 1;
            s->off_t[k] = 0;
            rise = 1;
        }
    } else if (on || hold) {
        s->off_t[k] = 0;
    } else {
        if (!s->off_t[k]) s->off_t[k] = now | 1u;
        if (lnw_since(now, s->off_t[k]) >= off_ms) s->act[k] = 0;
    }
    if (s->act[k] && (on || hold)) s->val[k] = val;
    return rise;
}

/* Wartezeit und Empfangsluecken je Sekunde (Eimer, gemeinsamer Sekundentakt lnw_tick) aus den monotonen Summen;
 * Ruecksprung = neue Mission bzw. neue Verbindung (neu beginnen), ausserhalb des Matches leer */
static void lnw_feed(lnw_pst *s, unsigned slow_ms, unsigned gaps, int in_match)
{
    if (!s->slow_have || slow_ms < s->slow_last || gaps < s->gap_last || !in_match) {
        s->slow_have = 1;
        s->slow_last = slow_ms;
        s->gap_last = gaps;
        if (!in_match) {
            s->bk_acc = s->gap_acc = 0;
            memset(s->bk, 0, sizeof s->bk);
            memset(s->bkg, 0, sizeof s->bkg);
        }
        return;
    }
    s->bk_acc += slow_ms - s->slow_last;
    s->slow_last = slow_ms;
    s->gap_acc += gaps - s->gap_last;
    s->gap_last = gaps;
}

static void lnw_shift(unsigned short *bk, unsigned char *bkg, unsigned *acc, unsigned *gacc, int n)
{
    int k;
    if (n > LNW_SLOW_NB) n = LNW_SLOW_NB;
    memmove(bk + n, bk, sizeof bk[0] * (size_t)(LNW_SLOW_NB - n));
    for (k = 1; k < n; k++) bk[k] = 0;
    bk[0] = (unsigned short)(*acc > 65535u ? 65535u : *acc);
    *acc = 0;
    if (bkg) {
        memmove(bkg + n, bkg, sizeof bkg[0] * (size_t)(LNW_SLOW_NB - n));
        for (k = 1; k < n; k++) bkg[k] = 0;
        bkg[0] = (unsigned char)(*gacc > 255u ? 255u : *gacc);
        *gacc = 0;
    }
}

/* gemeinsamer Sekundentakt: alle Eimer (Mitspieler, eigene Seite, Gesamt-Wartezeit) zugleich weiterschieben */
static void lnw_tick(lnw_state *st, unsigned now, int in_match)
{
    int n, i;
    if (!st->bk_have || !in_match) {
        st->bk_have = 1;
        st->bk_t0 = now;
        return;
    }
    n = lnw_since(now, st->bk_t0) / 1000;
    if (n <= 0) return;
    for (i = 0; i <= LNW_MAXP; i++)
        if (st->p[i].used) lnw_shift(st->p[i].bk, st->p[i].bkg, &st->p[i].bk_acc, &st->p[i].gap_acc, n);
    lnw_shift(st->tbk, NULL, &st->tacc, NULL, n);
    st->bk_t0 = n > LNW_SLOW_NB ? now : st->bk_t0 + 1000u * (unsigned)n;
}

/* Leitung in den Wartesekunden still (Empfangsluecke >= 250 ms in einer Sekunde mit Wartezeit)? */
static int lnw_slow_line(const lnw_pst *s)
{
    int i;
    for (i = 0; i < LNW_SLOW_NB; i++)
        if (s->eff[i] >= LNW_SLOW_OFF_MS && s->bkg[i]) return 1;
    return 0;
}

static void lnw_slow_eval(lnw_pst *s, unsigned now, int in_match)
{
    int i, n_on = 0, n_hold = 0;
    for (i = 0; i < LNW_SLOW_NB; i++) {
        n_on += s->eff[i] >= LNW_SLOW_ON_MS;
        n_hold += s->eff[i] >= LNW_SLOW_OFF_MS;
    }
    lnw_kind(s, LNW_K_SLOW, in_match && n_on >= LNW_SLOW_ON_NB, in_match && n_hold > 0, now, 0, 0, 0);
    if (!s->act[LNW_K_SLOW]) s->slow_line = 0;
    else if (lnw_slow_line(s)) s->slow_line = 1; /* eine Episode mit stiller Leitung bleibt so */
}

/* Wartezeit je Sekunde zuordnen: war in dieser Sekunde bei einem Mitspieler die Leitung still (Empfangsluecke, belegt
 * durch den Transport), gehoert die ganze Wartezeit den Mitspielern mit stiller Leitung - der Transport liefert ihre
 * Rahmen danach gebuendelt nach, ihr Ring ist dann nicht mehr der knappste. Sonst entscheidet der knappste Ring (seine
 * Eingaben kamen spaet, die Leitung lief); fehlten alle zugleich, die eigene Seite. */
static void lnw_slow_assign(lnw_state *st, lnw_pst *const *ps, const lnw_in *in, int np, lnw_pst *me)
{
    int b, i;
    for (b = 0; b < LNW_SLOW_NB; b++) {
        int gap = 0;
        for (i = 0; i < np; i++) gap |= ps[i] && in->p[i].up && ps[i]->bkg[b];
        for (i = 0; i < np; i++) {
            unsigned short e;
            if (!ps[i]) continue;
            e = ps[i]->bk[b];
            if (gap) e = ps[i]->bkg[b] ? (st->tbk[b] > e ? st->tbk[b] : e) : 0;
            ps[i]->eff[b] = e;
        }
        me->eff[b] = gap ? 0 : me->bk[b];
    }
}

/* Aussetzer (kein Paket >= LNW_DROP_MS) und Schwankung -> "unruhig" */
static void lnw_unstable(lnw_pst *s, const lnw_peer_in *p, unsigned now)
{
    int ev = 0, i, recent = 0, hold;
    int jit_on = p->up && p->jit_ms >= LNW_JIT_ON, jit_hold = p->up && p->jit_ms >= LNW_JIT_OFF;
    if (p->up && p->rx_age_ms >= LNW_DROP_MS) {
        if (!s->in_drop) {
            s->in_drop = 1;
            s->drop_t0 = now - (unsigned)p->rx_age_ms;
        }
    } else if (s->in_drop) {
        int lost = s->drop_lost;
        s->in_drop = 0;
        s->drop_lost = 0;
        s->out_end = now | 1u;
        if (p->up && !lost) { /* Ende mit Paket; schon als "Verbindung weg" gemeldet bzw. Verbindung weg = kein Aussetzer */
            unsigned len = (unsigned)lnw_since(now, s->drop_t0);
            memmove(s->drop_end + 1, s->drop_end, sizeof s->drop_end - sizeof s->drop_end[0]);
            memmove(s->drop_len + 1, s->drop_len, sizeof s->drop_len - sizeof s->drop_len[0]);
            s->drop_end[0] = now | 1u;
            s->drop_len[0] = len;
            if (s->drop_n < 4) s->drop_n++;
            for (i = 0; i < s->drop_n; i++) recent += lnw_since(now, s->drop_end[i]) <= LNW_DROP_WIN_MS;
            ev = len >= LNW_DROP_LONG_MS || recent >= 2;
        }
    }
    /* Schwankung mit Mindestdauer ueber on_t; Aussetzer als Ereignis (schon eine Dauer) */
    if (jit_on) {
        if (!s->on_t[LNW_K_UNSTABLE]) s->on_t[LNW_K_UNSTABLE] = now | 1u;
    } else {
        s->on_t[LNW_K_UNSTABLE] = 0;
    }
    hold = jit_hold || s->in_drop || (s->drop_n > 0 && lnw_since(now, s->drop_end[0]) < LNW_UNST_OFF_MS);
    if (!s->act[LNW_K_UNSTABLE]) {
        if (ev || (jit_on && lnw_since(now, s->on_t[LNW_K_UNSTABLE]) >= LNW_JIT_ON_MS)) s->act[LNW_K_UNSTABLE] = 1;
    } else if (!hold) {
        s->act[LNW_K_UNSTABLE] = 0;
    }
}

/* Einmal-Einblendung (Ping, Verlust - das Spiel laeuft dabei meist weiter): beim Aktivwerden einmal show_ms, nach dem Ende
 * erst wieder nach cool_ms Pause (kein erneutes Einblenden im Sekundentakt) */
static void lnw_once(lnw_pst *s, int k, int rise, unsigned now)
{
    int show = k == LNW_K_PING ? LNW_PING_SHOW_MS : LNW_LOSS_SHOW_MS, cool = k == LNW_K_PING ? LNW_PING_COOL_MS : LNW_LOSS_COOL_MS;
    if (rise && (!s->cool_t[k] || lnw_since(now, s->cool_t[k]) >= 0)) s->show_t[k] = (now + (unsigned)show) | 1u;
    if (!s->act[k] && s->show_t[k]) { /* vorbei: naechste Einblendung erst nach der Pause */
        s->show_t[k] = 0;
        s->cool_t[k] = (now + (unsigned)cool) | 1u;
    }
}

static int lnw_once_vis(const lnw_pst *s, int k, unsigned now)
{
    return s->act[k] && s->show_t[k] && lnw_since(now, s->show_t[k]) < 0;
}

static void lnw_peer_upd(lnw_pst *s, const lnw_peer_in *p, unsigned now, int in_match)
{
    int rtt = p->rtt_ms, loss = p->loss_pm;
    s->seen_ms = now;
    if (!s->gap_init) { /* Empfangsluecken seit Verbindungsbeginn: nur neue zaehlen */
        s->gap_init = 1;
        s->gap_seen = p->rx_gaps;
    } else if (p->rx_gaps != s->gap_seen) {
        s->gap_seen = p->rx_gaps;
        s->gap_t = now | 1u;
    }
    lnw_once(s, LNW_K_PING,
             lnw_kind(s, LNW_K_PING, p->up && rtt >= LNW_PING_ON, p->up && rtt >= LNW_PING_OFF, now, LNW_PING_ON_MS, 2000, rtt),
             now);
    lnw_once(s, LNW_K_LOSS,
             lnw_kind(s, LNW_K_LOSS,
                      p->up && loss >= LNW_LOSS_ON && !s->in_drop &&
                          (!s->out_end || lnw_since(now, s->out_end) >= LNW_SETTLE_MS) && /* Aussetzer: derselbe Vorfall */
                          (!s->gap_t || lnw_since(now, s->gap_t) >= LNW_SETTLE_MS),
                      p->up && loss >= LNW_LOSS_OFF, now, LNW_LOSS_ON_MS, LNW_LOSS_OFF_MS, (loss + 5) / 10),
             now);
    lnw_unstable(s, p, now);
    lnw_feed(s, p->slow_ms, p->rx_gaps, in_match);
}

typedef struct {
    int kind, who;
    uint32_t id;
    int value;
} lnw_cand;

static int lnw_prio(int kind, int who)
{
    return kind * 10 + (who == LNW_WHO_SELF ? 5 : 0);
}

/* je Gegenstand (wer + id) nur die wichtigste Meldung */
static void lnw_cand_add(lnw_cand *c, int *n, int kind, int who, uint32_t id, int value)
{
    int i;
    for (i = 0; i < *n; i++) {
        if (c[i].who == who && c[i].id == id) {
            if (lnw_prio(kind, who) > lnw_prio(c[i].kind, c[i].who)) {
                c[i].kind = kind;
                c[i].value = value;
            }
            return;
        }
    }
    if (*n >= LNW_MAXP + 2) return;
    c[*n].kind = kind;
    c[*n].who = who;
    c[*n].id = id;
    c[*n].value = value;
    (*n)++;
}

static lnw_track *lnw_track_subject(lnw_state *st, int who, uint32_t id)
{
    int i;
    for (i = 0; i < LNW_TRACK; i++)
        if (st->t[i].used && st->t[i].who == who && st->t[i].id == id) return &st->t[i];
    return NULL;
}

static void lnw_want(lnw_state *st, const lnw_cand *c, unsigned now)
{
    lnw_track *t = lnw_track_subject(st, c->who, c->id);
    int i;
    if (t && t->kind == LNW_K_BACK && c->kind != LNW_K_LOST && c->kind != LNW_K_BACK &&
        lnw_since(now, t->t_show) < LNW_BACK_MS)
        return; /* "ist zurueck" behaelt seine Standzeit (nur ein neues "weg" ersetzt es) */
    if (!t) {
        for (i = 0; i < LNW_TRACK && !t; i++)
            if (!st->t[i].used) t = &st->t[i];
        if (!t) { /* voll: die unwichtigste auslaufende ersetzen */
            for (i = 0; i < LNW_TRACK; i++)
                if (!t || st->t[i].prio < t->prio) t = &st->t[i];
        }
        memset(t, 0, sizeof *t);
        t->used = 1;
        t->who = c->who;
        t->id = c->id;
        t->t_show = now | 1u;
    } else if (t->t_fade) { /* kommt beim Ausblenden zurueck: sanft wieder einblenden (ab der aktuellen Deckung) */
        int fo = lnw_since(now, t->t_fade);
        int back = LNW_FADE_IN_MS - (fo * LNW_FADE_IN_MS) / LNW_FADE_OUT_MS; /* gleiche Deckung beim Einblenden */
        t->t_show = (now - (unsigned)(LNW_FADE_IN_MS - (back < 0 ? 0 : back))) | 1u;
        t->t_fade = 0;
    }
    if (t->kind != c->kind && c->kind == LNW_K_BACK) t->t_show = now | 1u; /* "ist zurueck" zaehlt eigene Standzeit */
    t->kind = c->kind;
    t->value = c->value;
    t->prio = lnw_prio(c->kind, c->who);
    t->t_last = now;
}

int lnw_step(lnw_state *st, const lnw_in *in, lnw_msg *out, int max)
{
    lnw_cand c[LNW_MAXP + 2];
    lnw_pst *ps[LNW_MAXP];
    lnw_pst *me;
    int nc = 0, i, k, n_up = 0, n = 0, self_lost = 0, np;
    unsigned now;
    static const int coll[4] = { LNW_K_SLOW, LNW_K_LOSS, LNW_K_UNSTABLE, LNW_K_PING };
    int collapsed[LNW_K_N];
    if (!st || !in) return 0;
    now = in->now_ms;
    np = in->npeer < 0 ? 0 : in->npeer > LNW_MAXP ? LNW_MAXP : in->npeer;
    st->have = 1;
    st->last_ms = now;
    memset(collapsed, 0, sizeof collapsed);
    /* 1. Zustand je Mitspieler */
    for (i = 0; i < np; i++) {
        ps[i] = in->p[i].id ? lnw_pst_get(st, in->p[i].id, now) : NULL;
        if (!ps[i]) continue;
        lnw_peer_upd(ps[i], &in->p[i], now, in->in_match);
        n_up += in->p[i].up != 0;
    }
    for (i = 0; i < LNW_MAXP; i++) /* lange nicht gesehen: vergessen */
        if (st->p[i].used && lnw_since(now, st->p[i].seen_ms) > 30000) st->p[i].used = 0;
    me = &st->p[LNW_MAXP];
    me->used = 1;
    lnw_feed(me, in->self_slow_ms, 0, in->in_match);
    if (!st->t_have || in->stall_ms < st->t_last || !in->in_match) { /* Gesamt-Wartezeit (Lockstep/Rollback) */
        st->t_have = 1;
        st->t_last = in->stall_ms;
        if (!in->in_match) {
            st->tacc = 0;
            memset(st->tbk, 0, sizeof st->tbk);
        }
    } else {
        st->tacc += in->stall_ms - st->t_last;
        st->t_last = in->stall_ms;
    }
    lnw_tick(st, now, in->in_match);
    lnw_slow_assign(st, ps, in, np, me);
    for (i = 0; i < np; i++)
        if (ps[i]) lnw_slow_eval(ps[i], now, in->in_match);
    lnw_slow_eval(me, now, in->in_match);
    /* 2. Verbindung weg (gehaltener Stillstand, W519) */
    if (in->hold_active > 0 && in->hold_silent_ms >= LNW_LOST_MS) {
        int sec = (in->hold_left_ms + 999) / 1000;
        for (i = 0; i < LNW_MAXP; i++) /* dieser Aussetzer ist gemeldet - zaehlt danach nicht noch als "unruhig" */
            if (st->p[i].used && st->p[i].in_drop &&
                ((in->hold_active >= 2 && in->hold_active >= in->hold_tracked) || st->p[i].id == in->hold_id))
                st->p[i].drop_lost = 1;
        if (in->hold_active >= 2 && in->hold_active >= in->hold_tracked) {
            self_lost = 1;
            lnw_cand_add(c, &nc, LNW_K_LOST, LNW_WHO_SELF, 0, sec);
            st->lost_who = LNW_WHO_SELF;
            st->lost_id = 0;
        } else {
            lnw_cand_add(c, &nc, LNW_K_LOST, LNW_WHO_PEER, in->hold_id, sec);
            st->lost_who = LNW_WHO_PEER;
            st->lost_id = in->hold_id;
        }
        st->lost_seen = now | 1u;
    }
    if (in->back_id && st->lost_seen) { /* Fortsetzung nach angezeigtem Stillstand */
        lnw_cand bc;
        bc.kind = LNW_K_BACK;
        bc.who = st->lost_who == LNW_WHO_SELF ? LNW_WHO_SELF : LNW_WHO_PEER;
        bc.id = bc.who == LNW_WHO_SELF ? 0 : in->back_id;
        bc.value = 0;
        lnw_want(st, &bc, now);
        st->lost_seen = 0;
    }
    if (!self_lost) {
        /* 3. alle (>= 2) verbundenen Mitspieler mit derselben Streckenart = eigene Seite */
        for (k = 0; k < 4 && n_up >= 2; k++) {
            int kind = coll[k], all = 1, val = 0;
            for (i = 0; i < np; i++) {
                if (!ps[i] || !in->p[i].up) continue;
                if (!ps[i]->act[kind]) all = 0;
                else if (ps[i]->val[kind] > val) val = ps[i]->val[kind];
            }
            if (!all) continue;
            collapsed[kind] = 1;
            for (i = 0; i < np; i++) /* beim Abklingen nicht auf einen einzelnen Mitspieler uebertragen */
                if (ps[i] && in->p[i].up) ps[i]->coll[kind] = 1;
            if (kind == LNW_K_PING || kind == LNW_K_LOSS) { /* eigene Einblendung einmalig wie je Mitspieler */
                if (!me->act[kind]) {
                    me->act[kind] = 1;
                    lnw_once(me, kind, 1, now);
                }
                if (!lnw_once_vis(me, kind, now)) continue;
            }
            lnw_cand_add(c, &nc, kind, LNW_WHO_SELF, 0, kind == LNW_K_SLOW ? 0 : val);
        }
        for (k = 0; k < 2; k++) { /* eigene Ping-/Verlust-Lage vorbei: Pause wie je Mitspieler */
            int kd = k ? LNW_K_LOSS : LNW_K_PING;
            if (!collapsed[kd] && me->act[kd]) {
                me->act[kd] = 0;
                lnw_once(me, kd, 0, now);
            }
        }
        if (me->act[LNW_K_SLOW]) lnw_cand_add(c, &nc, LNW_K_SLOW, LNW_WHO_SELF, 0, 0);
        /* 4. je Mitspieler die wichtigste eigene Art */
        for (i = 0; i < np; i++) {
            lnw_pst *s = ps[i];
            int kind = LNW_K_NONE, val = 0, who;
            if (!s) continue;
            for (k = 0; k < LNW_K_N; k++) /* Lage vorbei: Zusammenfassung vergessen */
                if (!s->act[k]) s->coll[k] = 0;
            if (s->act[LNW_K_SLOW] && !collapsed[LNW_K_SLOW] && !s->coll[LNW_K_SLOW]) kind = LNW_K_SLOW;
            else if (lnw_once_vis(s, LNW_K_LOSS, now) && !collapsed[LNW_K_LOSS] && !s->coll[LNW_K_LOSS])
                kind = LNW_K_LOSS, val = s->val[LNW_K_LOSS];
            else if (s->act[LNW_K_UNSTABLE] && !collapsed[LNW_K_UNSTABLE] && !s->coll[LNW_K_UNSTABLE]) kind = LNW_K_UNSTABLE;
            else if (lnw_once_vis(s, LNW_K_PING, now) && !collapsed[LNW_K_PING] && !s->coll[LNW_K_PING])
                kind = LNW_K_PING, val = s->val[LNW_K_PING];
            if (kind == LNW_K_NONE) continue;
            /* Streckenwerte mit nur einem Mitspieler: Seite nicht belegbar -> neutral. Fehlende Eingaben gehoeren ihm,
             * wenn die Leitung dabei lief (sonst bei nur einem Mitspieler ebenso nicht belegbar) */
            who = n_up >= 2 ? LNW_WHO_PEER : (kind == LNW_K_SLOW && !s->slow_line) ? LNW_WHO_PEER : LNW_WHO_ANON;
            lnw_cand_add(c, &nc, kind, who, who == LNW_WHO_PEER ? s->id : 0, val);
        }
    }
    /* 5. angezeigte Meldungen nachfuehren */
    for (i = 0; i < nc; i++) lnw_want(st, &c[i], now);
    for (i = 0; i < LNW_TRACK; i++) {
        lnw_track *t = &st->t[i];
        int wanted;
        if (!t->used) continue;
        wanted = t->t_last == now && !(self_lost && t->who != LNW_WHO_SELF && t->kind != LNW_K_BACK);
        if (t->kind == LNW_K_BACK) wanted = lnw_since(now, t->t_show) < LNW_BACK_MS;
        if (wanted) continue;
        if (!t->t_fade) {
            if (lnw_since(now, t->t_show) >= LNW_MIN_SHOW_MS || (self_lost && t->who != LNW_WHO_SELF))
                t->t_fade = now | 1u;
        } else if (lnw_since(now, t->t_fade) >= LNW_FADE_OUT_MS) {
            t->used = 0;
        }
    }
    /* 6. Ausgabe nach Vorrang (bei Gleichstand die aeltere zuerst - Zeilen springen nicht) */
    for (;;) {
        int best = -1;
        if (n >= max || n >= LNW_LINES) break;
        for (i = 0; i < LNW_TRACK; i++) {
            const lnw_track *t = &st->t[i];
            int taken = 0, j;
            if (!t->used) continue;
            for (j = 0; j < n; j++) taken |= out[j].who == t->who && out[j].id == t->id;
            if (taken) continue;
            if (best < 0 || t->prio > st->t[best].prio ||
                (t->prio == st->t[best].prio && lnw_since(st->t[best].t_show, t->t_show) > 0))
                best = i;
        }
        if (best < 0) break;
        {
            const lnw_track *t = &st->t[best];
            float a = 1.0f;
            int age = lnw_since(now, t->t_show);
            if (age < LNW_FADE_IN_MS) a = age <= 0 ? 0.0f : (float)age / (float)LNW_FADE_IN_MS;
            if (t->t_fade) {
                float f = 1.0f - (float)lnw_since(now, t->t_fade) / (float)LNW_FADE_OUT_MS;
                if (f < a) a = f < 0.0f ? 0.0f : f;
            }
            out[n].kind = t->kind;
            out[n].who = t->who;
            out[n].id = t->id;
            out[n].value = t->value;
            out[n].prio = t->prio;
            out[n].alpha = a;
            out[n].age_ms = age < 0 ? 0u : (unsigned)age;
            n++;
        }
    }
    return n;
}

unsigned lnw_blame_step(lnw_blame *b, unsigned now_ms, uint32_t tick, uint32_t stall_total, const int *q, int npl,
                        uint32_t mask, int self, unsigned tick_ms, uint32_t *blamed, int *all)
{
    unsigned ticks, dt, nominal, ms;
    uint32_t ds, m = 0;
    int i, n = 0, nb = 0, qmin = 0x7FFFFFFF;
    if (blamed) *blamed = 0;
    if (all) *all = 0;
    if (!b) return 0;
    if (!b->have || tick < b->tick) { /* erste Abtastung bzw. neue Mission */
        b->have = 1;
        b->tick = tick;
        b->stall = stall_total;
        b->t_ms = now_ms;
        return 0;
    }
    if (tick == b->tick) return 0;
    ticks = tick - b->tick;
    dt = now_ms - b->t_ms;
    ds = stall_total - b->stall;
    b->tick = tick;
    b->stall = stall_total;
    b->t_ms = now_ms;
    if (ds == 0 || ds > 0x7FFFFFFFu || !q || npl <= 0) return 0;
    nominal = ticks * tick_ms;
    if (dt <= nominal) return 0;
    ms = dt - nominal;
    if (ms > 5000u) ms = 5000u; /* Laden/Pause: nicht als Wartezeit zaehlen */
    if (npl > 32) npl = 32;
    for (i = 0; i < npl; i++) {
        if (i == self || !(mask & (1u << i))) continue;
        n++;
        if (q[i] < qmin) qmin = q[i];
    }
    if (!n) return 0;
    for (i = 0; i < npl; i++) {
        if (i == self || !(mask & (1u << i)) || q[i] != qmin) continue;
        m |= 1u << i;
        nb++;
    }
    if (n >= 2 && nb == n) {
        if (all) *all = 1;
        return ms;
    }
    if (blamed) *blamed = m;
    return ms;
}
