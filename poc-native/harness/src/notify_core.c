/* notify_core.c - W787 NOTIFY: reiner Kern (Warteschlange, Zeitsteuerung, Platzwahl). Beschreibung in notify_core.h. */
#include "notify_core.h"
#include <string.h>

/* ------------------------------------------------------------------ Kennungen */
uint32_t nf_hash(const char *s)
{
    uint32_t h = 2166136261u;
    if (s)
        for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h ? h : 1u;
}

uint32_t nf_hash_w(const wchar_t *a, const wchar_t *b)
{
    uint32_t h = 2166136261u;
    const wchar_t *p;
    for (p = a ? a : L""; *p; p++) h = (h ^ (uint32_t)*p) * 16777619u;
    h = (h ^ 0x1Fu) * 16777619u; /* Trenner: ("ab","") != ("a","b") */
    for (p = b ? b : L""; *p; p++) h = (h ^ (uint32_t)*p) * 16777619u;
    return h ? h : 1u;
}

void nf_reset(nf_state *s)
{
    memset(s, 0, sizeof *s);
}

int nf_level_ok(int level, int prio, unsigned flags)
{
    if (flags & NF_F_ESSENTIAL) return 1;
    if (level <= NF_LEVEL_OFF) return 0;
    if (level == NF_LEVEL_WARN) return prio >= NF_WARN;
    return 1;
}

static unsigned nf_ttl(int prio, unsigned ttl)
{
    if (!ttl) ttl = prio >= NF_PROBLEM ? NF_TTL_PROBLEM : prio == NF_WARN ? NF_TTL_WARN : NF_TTL_INFO;
    if (ttl < NF_TTL_MIN) ttl = NF_TTL_MIN;
    if (ttl > NF_TTL_MAX) ttl = NF_TTL_MAX;
    return ttl;
}

static int nf_find(const nf_state *s, uint32_t key)
{
    int i;
    for (i = 0; i < s->n; i++)
        if (s->it[i].key == key) return i;
    return -1;
}

static void nf_remove(nf_state *s, int i, uint32_t now, int remember)
{
    if (remember) {
        nf_recent *r = &s->rc[s->rc_i];
        r->key = s->it[i].key;
        r->thash = s->it[i].thash;
        r->t_end = now;
        s->rc_i = (s->rc_i + 1) % (int)(sizeof s->rc / sizeof s->rc[0]);
    }
    if (i < s->n - 1) memmove(&s->it[i], &s->it[i + 1], (size_t)(s->n - 1 - i) * sizeof s->it[0]);
    s->n--;
    s->gen++;
}

static void nf_hide(nf_item *it, uint32_t now)
{
    if (it->hiding) return;
    it->hiding = 1;
    it->t_hide = now;
}

/* Deckung beim Einblenden bzw. Ausblenden */
static float nf_alpha_of(const nf_item *it, uint32_t now)
{
    float a;
    if (!it->shown) return 0.0f;
    if (it->hiding) {
        a = 1.0f - (float)(uint32_t)(now - it->t_hide) / (float)NF_FADE_OUT_MS;
        if (a > 1.0f) a = 1.0f; /* falls beim Einblenden ausgeblendet: hoechstens 1 */
        {
            float ain = (float)(uint32_t)(it->t_hide - it->t_show) / (float)NF_FADE_IN_MS;
            if (ain < 1.0f && ain >= 0.0f) a *= ain;
        }
    } else {
        a = (float)(uint32_t)(now - it->t_show) / (float)NF_FADE_IN_MS;
    }
    return a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
}

int nf_post(nf_state *s, uint32_t now, int level, uint32_t key, int prio, const wchar_t *t1, const wchar_t *t2,
            unsigned ttl, unsigned flags)
{
    uint32_t th = nf_hash_w(t1, t2);
    int i, k;
    nf_item *it;
    if (prio < NF_INFO) prio = NF_INFO;
    if (prio > NF_PROBLEM) prio = NF_PROBLEM;
    if (!key) key = th;
    i = nf_find(s, key);
    if (!nf_level_ok(level, prio, flags)) {
        if (i >= 0) {
            if (s->it[i].shown) nf_hide(&s->it[i], now);
            else nf_remove(s, i, now, 0);
        }
        return NF_R_DROP;
    }
    if (i >= 0) {
        int r = NF_R_UPDATE;
        it = &s->it[i];
        if (it->hiding) { /* wiederbeleben: Deckung laeuft stetig vom aktuellen Wert weiter */
            float a = nf_alpha_of(it, now);
            it->hiding = 0;
            it->t_show = now - (uint32_t)(a * (float)NF_FADE_IN_MS);
        } else if (it->shown) {
            uint32_t vis = (uint32_t)(now - it->t_show);
            if (vis >= NF_FADE_IN_MS) it->t_show = now - NF_FADE_IN_MS; /* Anzeigedauer beginnt neu, ohne neues Einblenden */
        }
        if (it->thash == th && it->prio == prio && it->flags == flags) {
            if ((flags & NF_F_COUNT) && (uint32_t)(now - it->t_post) >= NF_COUNT_MS) {
                it->count++;
                s->gen++;
                r = NF_R_MERGE;
            }
        } else {
            wcsncpy_s(it->t1, NF_T1, t1 ? t1 : L"", _TRUNCATE);
            wcsncpy_s(it->t2, NF_T2, t2 ? t2 : L"", _TRUNCATE);
            it->thash = th;
            it->prio = prio;
            it->flags = flags;
            s->gen++;
        }
        it->ttl = nf_ttl(prio, ttl);
        it->t_post = now;
        return r;
    }
    if (!(flags & (NF_F_STICKY | NF_F_COUNT))) { /* gleiche Meldung kurz nach ihrem Ende: nicht erneut */
        for (k = 0; k < (int)(sizeof s->rc / sizeof s->rc[0]); k++) {
            const nf_recent *r = &s->rc[k];
            if (r->key == key && r->thash == th && r->t_end && (uint32_t)(now - r->t_end) < NF_REPEAT_MS) return NF_R_REPEAT;
        }
    }
    if (s->n >= NF_MAX) { /* voll: unwichtigsten nicht festen Eintrag verdraengen */
        int v = -1, vs = 0;
        for (k = 0; k < s->n; k++) {
            const nf_item *c = &s->it[k];
            int sc;
            if (c->flags & (NF_F_STICKY | NF_F_ESSENTIAL)) continue;
            sc = c->prio * 4 + (c->shown && !c->hiding ? 2 : 0);
            if (v < 0 || sc < vs || (sc == vs && c->seq < s->it[v].seq)) {
                v = k;
                vs = sc;
            }
        }
        if (v < 0 || s->it[v].prio > prio) return NF_R_DROP;
        nf_remove(s, v, now, 0);
    }
    it = &s->it[s->n++];
    memset(it, 0, sizeof *it);
    it->key = key;
    it->thash = th;
    it->seq = ++s->seq;
    it->prio = prio;
    it->flags = flags;
    it->ttl = nf_ttl(prio, ttl);
    it->t_post = now;
    it->count = 1;
    wcsncpy_s(it->t1, NF_T1, t1 ? t1 : L"", _TRUNCATE);
    wcsncpy_s(it->t2, NF_T2, t2 ? t2 : L"", _TRUNCATE);
    s->gen++;
    return NF_R_NEW;
}

int nf_clear(nf_state *s, uint32_t now, uint32_t key)
{
    int i = nf_find(s, key);
    nf_item *it;
    uint32_t vis;
    if (i < 0) return 0;
    it = &s->it[i];
    if (!it->shown) {
        nf_remove(s, i, now, 0);
        return 1;
    }
    if (it->hiding) return 1;
    vis = (uint32_t)(now - it->t_show);
    it->flags &= ~NF_F_STICKY;
    it->ttl = vis < NF_MIN_SHOW_MS ? NF_MIN_SHOW_MS : vis; /* Ablauf jetzt, aber nie kuerzer als die Mindestanzeige */
    return 1;
}

/* Rangfolge fuer die Sichtbarkeit: Problem > Warnung > Info, dann schon sichtbar, dann aelter */
static int nf_rank_before(const nf_item *a, const nf_item *b)
{
    if (a->prio != b->prio) return a->prio > b->prio;
    if ((a->shown != 0) != (b->shown != 0)) return a->shown != 0;
    return a->seq < b->seq;
}

void nf_step(nf_state *s, uint32_t now, int level)
{
    int idx[NF_MAX], nc = 0, i, j;
    unsigned char sel[NF_MAX];
    memset(sel, 0, sizeof sel);
    for (i = 0; i < s->n; i++) { /* Stufe geaendert: nicht mehr erlaubte gehen */
        nf_item *it = &s->it[i];
        if (!it->hiding && !nf_level_ok(level, it->prio, it->flags)) {
            if (it->shown) nf_hide(it, now);
            else {
                nf_remove(s, i, now, 0);
                i--;
            }
        }
    }
    for (i = 0; i < s->n; i++) {
        if (s->it[i].hiding) continue;
        for (j = nc; j > 0 && nf_rank_before(&s->it[i], &s->it[idx[j - 1]]); j--) idx[j] = idx[j - 1];
        idx[j] = i;
        nc++;
    }
    for (i = 0; i < nc && i < NF_SHOW; i++) sel[idx[i]] = 1;
    for (i = 0; i < s->n; i++) {
        nf_item *it = &s->it[i];
        if (it->hiding) continue;
        if (sel[i] && !it->shown) {
            it->shown = 1;
            it->t_show = now;
            s->gen++;
        } else if (!sel[i] && it->shown) { /* verdraengt: feste warten wieder, uebrige gehen */
            if (it->flags & NF_F_STICKY) {
                it->shown = 0;
                s->gen++;
            } else {
                nf_hide(it, now);
            }
        }
        if (it->shown && !it->hiding && !(it->flags & NF_F_STICKY) && (uint32_t)(now - it->t_show) >= it->ttl)
            nf_hide(it, now);
    }
    for (i = 0; i < s->n; i++) {
        if (s->it[i].hiding && (uint32_t)(now - s->it[i].t_hide) >= NF_FADE_OUT_MS) {
            nf_remove(s, i, now, 1);
            i--;
        }
    }
}

int nf_view_list(const nf_state *s, uint32_t now, nf_view *out, int max)
{
    int idx[NF_MAX], n = 0, i, j;
    for (i = 0; i < s->n; i++) {
        const nf_item *it = &s->it[i];
        if (!it->shown) continue;
        for (j = n; j > 0; j--) { /* Stapel: Vorrang, dann aelter zuerst (feste Reihenfolge, kein Springen) */
            const nf_item *b = &s->it[idx[j - 1]];
            if (!(it->prio > b->prio || (it->prio == b->prio && it->seq < b->seq))) break;
            idx[j] = idx[j - 1];
        }
        idx[j] = i;
        n++;
    }
    if (n > max) n = max;
    for (i = 0; i < n; i++) {
        const nf_item *it = &s->it[idx[i]];
        float a = nf_alpha_of(it, now), e = 1.0f - (1.0f - a) * (1.0f - a); /* sanft auslaufend */
        out[i].key = it->key;
        out[i].seq = it->seq;
        out[i].gen = s->gen;
        out[i].prio = it->prio;
        out[i].count = it->count;
        out[i].flags = it->flags;
        out[i].t1 = it->t1;
        out[i].t2 = it->t2;
        out[i].alpha = a;
        out[i].slide = 1.0f - e;
    }
    return n;
}

/* ------------------------------------------------------------------ Platzwahl */
static const char *const kCand[NF_C_N] = { "Seitenbalken links", "Seitenbalken rechts", "oben links", "oben rechts",
                                           "Spielbild oben mittig", "unten rechts" };
static const char *const kCtx[NF_CTX_N] = { "Menue/Lobby", "Cockpit", "Spielbild ohne Cockpit" };

const char *nf_cand_name(int cand)
{
    return cand >= 0 && cand < NF_C_N ? kCand[cand] : "-";
}

const char *nf_ctx_name(int ctx)
{
    return ctx >= 0 && ctx < NF_CTX_N ? kCtx[ctx] : "-";
}

static void nf_zone(nf_rect *z, int *wt, int *n, int max, const nf_rect *b, float dx, float y0, float y1, int w)
{
    int cx = b->x + b->w / 2;
    nf_rect r;
    if (*n >= max) return;
    if (dx <= 0.0f) { /* ganze Breite des Spielbilds */
        r.x = b->x;
        r.w = b->w;
    } else {
        int hw = (int)(dx * (float)b->h + 0.5f);
        r.x = cx - hw;
        r.w = 2 * hw;
        if (r.x < b->x) {
            r.w -= b->x - r.x;
            r.x = b->x;
        }
        if (r.x + r.w > b->x + b->w) r.w = b->x + b->w - r.x;
    }
    r.y = b->y + (int)(y0 * (float)b->h + 0.5f);
    r.h = b->y + (int)(y1 * (float)b->h + 0.5f) - r.y;
    if (r.w <= 0 || r.h <= 0) return;
    z[*n] = r;
    wt[*n] = w;
    (*n)++;
}

/* Bereich dx0..dx1 (Spielbild-Hoehen links/rechts der Bildmitte), y0..y1 (Hoehen ab Oberkante) */
static void nf_zone_xy(nf_rect *z, int *wt, int *n, int max, const nf_rect *b, float dx0, float dx1, float y0, float y1, int w)
{
    int cx = b->x + b->w / 2;
    nf_rect r;
    if (*n >= max) return;
    r.x = cx + (int)(dx0 * (float)b->h + (dx0 < 0.0f ? -0.5f : 0.5f));
    r.w = cx + (int)(dx1 * (float)b->h + (dx1 < 0.0f ? -0.5f : 0.5f)) - r.x;
    r.y = b->y + (int)(y0 * (float)b->h + 0.5f);
    r.h = b->y + (int)(y1 * (float)b->h + 0.5f) - r.y;
    if (r.w <= 0 || r.h <= 0) return;
    z[*n] = r;
    wt[*n] = w;
    (*n)++;
}

/* Kernbereiche in Einheiten der Spielbild-Hoehe um die Bildmitte (Hor+: Cockpit-Monitore liegen bei 4:3 und 16:9 gleich
 * weit von der Mitte, 16:9 zeigt seitlich mehr Rahmen). Werte aus Spielbildern (golden/mission.jpg, W726-Belege):
 *  Hauptmonitor/Frontscheibe +-0,40 H bis 0,62 H, Untermonitor +-0,22 H darunter, Instrumente ab 0,64 H. */
int nf_zones(const nf_place_in *in, nf_rect *z, int *weight, int max)
{
    int n = 0;
    const nf_rect *b = &in->box;
    if (in->ctx == NF_CTX_COCKPIT || in->ctx == NF_CTX_VIEW)
        nf_zone(z, weight, &n, max, b, 0.24f, 0.30f, 0.72f, 4); /* Zielkreuz/Bildmitte */
    if (in->ctx == NF_CTX_COCKPIT) {
        nf_zone(z, weight, &n, max, b, 0.40f, 0.0f, 0.62f, 3); /* Hauptmonitor */
        nf_zone(z, weight, &n, max, b, 0.22f, 0.62f, 1.0f, 3); /* Untermonitor */
        nf_zone(z, weight, &n, max, b, 0.0f, 0.64f, 1.0f, 1);  /* Instrumente */
        if (in->game == NF_GAME_SB) { /* Digitalanzeigen links/rechts neben dem Monitor (leuchten mit laufendem VT, W787_sbG) */
            nf_zone_xy(z, weight, &n, max, b, -0.56f, -0.34f, 0.08f, 0.26f, 2);
            nf_zone_xy(z, weight, &n, max, b, 0.34f, 0.56f, 0.08f, 0.26f, 2);
        }
    } else if (in->ctx == NF_CTX_VIEW) { /* Hauptmonitor bildfuellend (SB ohne Cockpit/Monitoransicht, Beleg W787_sbE) */
        nf_zone_xy(z, weight, &n, max, b, -0.47f, -0.22f, 0.17f, 0.29f, 2); /* Missionszeit */
        nf_zone_xy(z, weight, &n, max, b, 0.33f, 0.68f, 0.03f, 0.35f, 3);   /* Radar/Karte */
        nf_zone_xy(z, weight, &n, max, b, 0.33f, 0.68f, 0.35f, 0.73f, 2);   /* Nebenbild MAIN */
        nf_zone_xy(z, weight, &n, max, b, -0.60f, -0.22f, 0.65f, 0.95f, 2); /* FRONT VIEW */
        nf_zone(z, weight, &n, max, b, 0.0f, 0.78f, 1.0f, 1);              /* Kompass/Waffen unten */
    }
    if (in->replay && in->game == NF_GAME_SB && in->ctx != NF_CTX_MENU)
        nf_zone_xy(z, weight, &n, max, b, -0.56f, -0.38f, 0.08f, 0.15f, 2); /* Schriftzug REPLAY der Wiedergabe */
    return n;
}

static long nf_ov(const nf_rect *a, int x, int y, int w, int h)
{
    int x0 = a->x > x ? a->x : x, y0 = a->y > y ? a->y : y;
    int x1 = a->x + a->w < x + w ? a->x + a->w : x + w, y1 = a->y + a->h < y + h ? a->y + a->h : y + h;
    return x1 > x0 && y1 > y0 ? (long)(x1 - x0) * (long)(y1 - y0) : 0L;
}

#define NF_W_BUSY 6 /* Anmeldungen anderer Overlays: nie ueberdecken, wenn es anders geht */

static long nf_cost(const nf_place_in *in, const nf_rect *z, const int *wt, int nz, int x, int y)
{
    long c = 0;
    int i;
    for (i = 0; i < in->nbusy; i++) c += NF_W_BUSY * nf_ov(&in->busy[i], x, y, in->w, in->h);
    for (i = 0; i < nz; i++) c += (long)wt[i] * nf_ov(&z[i], x, y, in->w, in->h);
    return c;
}

/* Kandidat: Startlage, Richtung (+1 nach unten, -1 nach oben), Grenze der Oberkante bzw. Unterkante. 0 = nicht moeglich. */
static int nf_cand_geo(const nf_place_in *in, int c, int *x, int *y, int *dir, int *lim, int *align)
{
    const nf_rect *b = &in->box;
    int m = in->margin, bar_l = b->x, bar_r = in->sw - (b->x + b->w);
    int ylim_box = b->y + (in->ctx == NF_CTX_COCKPIT ? (b->h * 62) / 100 : b->h / 2);
    *dir = 1;
    switch (c) {
    case NF_C_BAR_L:
    case NF_C_BAR_R: {
        int bw = c == NF_C_BAR_L ? bar_l : bar_r;
        if (bw < in->w + 2 * m) return 0;
        *x = c == NF_C_BAR_L ? (bar_l - in->w) / 2 : b->x + b->w + (bar_r - in->w) / 2;
        *y = m;
        *lim = in->sh - m;
        *align = NF_AL_CENTER;
        return 1;
    }
    case NF_C_BOX_TL:
    case NF_C_BOX_TR:
        if (in->w + 2 * m > b->w) return 0;
        if (in->ctx == NF_CTX_MENU) *x = c == NF_C_BOX_TL ? b->x + m : b->x + b->w - in->w - m;
        else *x = c == NF_C_BOX_TL ? m : in->sw - in->w - m; /* im Spiel: vom Bildschirmrand (Rahmen/Balken, Hor+) */
        *y = b->y + m;
        *lim = ylim_box;
        *align = c == NF_C_BOX_TL ? NF_AL_LEFT : NF_AL_RIGHT;
        return 1;
    case NF_C_TOP:
        if (in->w + 2 * m > b->w) return 0;
        *x = b->x + (b->w - in->w) / 2;
        *y = b->y + m;
        *lim = b->y + b->h / 3; /* nie bis zur Bildmitte */
        *align = NF_AL_CENTER;
        return 1;
    case NF_C_SCR_BR:
        if (in->w + 2 * m > in->sw) return 0;
        *x = in->sw - in->w - m;
        *y = in->sh - in->h - m;
        *dir = -1;
        *lim = m;
        *align = NF_AL_RIGHT;
        return 1;
    default:
        return 0;
    }
}

/* Lage im Kandidaten suchen: von der Startlage entlang der Richtung hinter jedes Hindernis ruecken. Rueckgabe = kleinste
 * Kosten (0 = frei), *bx/*by = Lage dazu; -1 = Kandidat nicht moeglich. */
static long nf_scan(const nf_place_in *in, const nf_rect *z, const int *wt, int nz, int c, int *bx, int *by, int *align)
{
    int x, y, dir, lim, step;
    long best = -1;
    if (!nf_cand_geo(in, c, &x, &y, &dir, &lim, align)) return -1;
    if (x < 0 || x + in->w > in->sw) return -1;
    for (step = 0; step < NF_MAXBUSY + NF_MAXZONE + 2; step++) {
        long cost;
        int i, ny = y, hit = 0;
        if (y < 0 || y + in->h > in->sh) break;
        if (dir > 0 ? y + in->h > lim : y < lim) break;
        cost = nf_cost(in, z, wt, nz, x, y);
        if (best < 0 || cost < best) {
            best = cost;
            *bx = x;
            *by = y;
        }
        if (cost == 0) break;
        for (i = 0; i < in->nbusy + nz; i++) { /* hinter alle Hindernisse an dieser Lage */
            const nf_rect *r = i < in->nbusy ? &in->busy[i] : &z[i - in->nbusy];
            if (!nf_ov(r, x, y, in->w, in->h)) continue;
            if (dir > 0 && r->y + r->h + in->gap > ny) ny = r->y + r->h + in->gap;
            if (dir < 0 && (!hit || r->y - in->h - in->gap < ny)) ny = r->y - in->h - in->gap;
            hit = 1;
        }
        if (!hit || ny == y) break;
        y = ny;
    }
    return best;
}

int nf_place(const nf_place_in *in, nf_place_out *o)
{
    static const signed char kOrder[2][NF_CTX_N][NF_C_N + 1] = {
        { /* Steel Battalion */
          { NF_C_TOP, NF_C_BOX_TR, NF_C_BOX_TL, NF_C_SCR_BR, -1 },               /* Menue: oben mittig wie bisher */
          { NF_C_BAR_L, NF_C_BAR_R, NF_C_BOX_TL, NF_C_BOX_TR, NF_C_TOP, -1 },    /* Cockpit: Rand bzw. Rahmen */
          { NF_C_BAR_L, NF_C_BAR_R, NF_C_BOX_TL, NF_C_BOX_TR, NF_C_TOP, -1 } },
        { /* Line of Contact */
          { NF_C_SCR_BR, NF_C_BOX_TR, NF_C_BOX_TL, NF_C_TOP, -1 },               /* Lobby/Menue: unten rechts (W726) */
          { NF_C_BAR_L, NF_C_BAR_R, NF_C_BOX_TL, NF_C_BOX_TR, NF_C_TOP, -1 },
          { NF_C_BAR_L, NF_C_BAR_R, NF_C_BOX_TL, NF_C_BOX_TR, NF_C_TOP, -1 } }
    };
    nf_rect z[NF_MAXZONE];
    int wt[NF_MAXZONE], nz, k, g = in->game == NF_GAME_LOC ? 1 : 0, ctx = in->ctx >= 0 && in->ctx < NF_CTX_N ? in->ctx : 0;
    long best = -1;
    if (in->w <= 0 || in->h <= 0 || in->w > in->sw || in->h > in->sh) return 0;
    nz = nf_zones(in, z, wt, NF_MAXZONE);
    if (in->prev_cand >= 0) { /* bisheriger Kandidat bleibt, solange er frei ist */
        for (k = 0; kOrder[g][ctx][k] >= 0; k++) {
            int x, y, al;
            if (kOrder[g][ctx][k] != in->prev_cand) continue;
            if (nf_scan(in, z, wt, nz, in->prev_cand, &x, &y, &al) == 0) {
                o->x = x;
                o->y = y;
                o->cand = in->prev_cand;
                o->align = al;
                o->cost = 0;
                return 1;
            }
        }
    }
    for (k = 0; kOrder[g][ctx][k] >= 0; k++) {
        int x, y, al, c = kOrder[g][ctx][k];
        long cost = nf_scan(in, z, wt, nz, c, &x, &y, &al);
        if (cost < 0) continue;
        if (best < 0 || cost < best) {
            best = cost;
            o->x = x;
            o->y = y;
            o->cand = c;
            o->align = al;
            o->cost = cost;
        }
        if (cost == 0) break;
    }
    return best >= 0;
}
