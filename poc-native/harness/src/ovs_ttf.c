/* ovs_ttf.c - W564 OVERLAY-SKIN: XFONT-Bitmap lesen, TrueType im Speicher bauen (Beschreibung in ovs_ttf.h). */
#include "ovs_ttf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ .bmf */
static unsigned rd16(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static unsigned rd32(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

void ovs_bmf_free(ovs_bmf_t *f)
{
    int i;
    if (!f) return;
    for (i = 0; i < 95; i++) free(f->g[i].px);
    memset(f, 0, sizeof *f);
}

int ovs_bmf_parse(const unsigned char *d, size_t n, ovs_bmf_t *f)
{
    unsigned cnt, first, i;
    memset(f, 0, sizeof *f);
    if (!d || n < 16 || rd16(d) != 0x4E54u || rd16(d + 2) != 2u) return -1;
    cnt = rd16(d + 4);
    first = rd16(d + 8);
    if (first != 0x20u || cnt < 95u || 16u + 4u * (size_t)cnt > n || d[12] != 0 || d[13] != 4) return -2;
    f->cell = d[10];
    f->base = d[14];
    if (f->cell < 6 || f->cell > 96 || f->base < 1 || f->base > f->cell) return -3;
    for (i = 0; i < 95u; i++) {
        unsigned o = rd32(d + 16 + 4 * i), e = (i + 1 < cnt) ? rd32(d + 16 + 4 * (i + 1)) : (unsigned)n;
        int w, h, k = 0, on = 0, tot;
        const unsigned char *p;
        ovs_bglyph *g = &f->g[i];
        if (o + 5u > n || e > n || e < o + 5u) continue;
        p = d + o;
        h = p[0];
        w = p[1];
        g->adv = p[2];
        g->xo = (signed char)p[3];
        g->yo = (signed char)p[4];
        if (w > 96 || h > 96) continue;
        g->w = w;
        g->h = h;
        tot = w * h;
        g->px = (unsigned char *)calloc((size_t)(tot ? tot : 1), 1);
        if (!g->px) { ovs_bmf_free(f); return -4; }
        for (p = d + o + 5; p < d + e && k < tot; p++) {
            int s;
            for (s = 0; s < 2 && k < tot; s++) {
                int run = s ? (*p >> 4) : (*p & 15), j;
                for (j = 0; j < run && k < tot; j++, k++) g->px[k] = (unsigned char)on;
                if (run != 15) on ^= 1;
            }
        }
    }
    return f->g['A' - 0x20].px ? 0 : -5;
}

/* ------------------------------------------------------------------ Puffer (big endian) */
typedef struct {
    unsigned char *p;
    size_t n, cap;
    int err;
} tb_t;
static void tb_need(tb_t *b, size_t k)
{
    if (b->err || b->n + k <= b->cap) return;
    {
        size_t nc = b->cap ? b->cap * 2 : 4096;
        unsigned char *q;
        while (nc < b->n + k) nc *= 2;
        q = (unsigned char *)realloc(b->p, nc);
        if (!q) { b->err = 1; return; }
        b->p = q;
        b->cap = nc;
    }
}
static void tb_u8(tb_t *b, unsigned v) { tb_need(b, 1); if (!b->err) b->p[b->n++] = (unsigned char)v; }
static void tb_u16(tb_t *b, unsigned v) { tb_u8(b, (v >> 8) & 255u); tb_u8(b, v & 255u); }
static void tb_s16(tb_t *b, int v) { tb_u16(b, (unsigned)v & 0xFFFFu); }
static void tb_u32(tb_t *b, unsigned v) { tb_u16(b, v >> 16); tb_u16(b, v & 0xFFFFu); }
static void tb_pad4(tb_t *b) { while (b->n & 3u) tb_u8(b, 0); }
static void tb_put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
static void tb_put32(unsigned char *p, unsigned v) { tb_put16(p, v >> 16); tb_put16(p + 2, v & 0xFFFFu); }

static unsigned tt_sum(const unsigned char *p, size_t n)
{
    unsigned s = 0;
    size_t i;
    for (i = 0; i < n; i += 4) {
        unsigned v = 0, k;
        for (k = 0; k < 4; k++) v = (v << 8) | (i + k < n ? p[i + k] : 0u);
        s += v;
    }
    return s;
}

/* ------------------------------------------------------------------ Umriss aus Pixeln */
typedef struct {
    int x0, x1, r0, r1, open;
} rect_t;

/* Rechtecke (zeilenweise Laeufe, senkrecht gleiche zusammengelegt). Rueckgabe Anzahl, -1 = Speicher. */
static int glyph_rects(const ovs_bglyph *g, rect_t **out)
{
    rect_t *r = NULL;
    int nr = 0, cap = 0, y, x, i;
    *out = NULL;
    for (y = 0; y < g->h; y++) {
        for (i = 0; i < nr; i++) r[i].open = r[i].open && r[i].r1 == y - 1;
        x = 0;
        while (x < g->w) {
            int x0;
            while (x < g->w && !g->px[y * g->w + x]) x++;
            if (x >= g->w) break;
            x0 = x;
            while (x < g->w && g->px[y * g->w + x]) x++;
            for (i = 0; i < nr; i++)
                if (r[i].open && r[i].r1 == y - 1 && r[i].x0 == x0 && r[i].x1 == x) break;
            if (i < nr) {
                r[i].r1 = y;
                continue;
            }
            if (nr == cap) {
                rect_t *q;
                cap = cap ? cap * 2 : 32;
                q = (rect_t *)realloc(r, (size_t)cap * sizeof *r);
                if (!q) { free(r); return -1; }
                r = q;
            }
            r[nr].x0 = x0;
            r[nr].x1 = x;
            r[nr].r0 = r[nr].r1 = y;
            r[nr].open = 2; /* in dieser Zeile neu: erst ab naechster Zeile verlaengerbar */
            nr++;
        }
        for (i = 0; i < nr; i++)
            if (r[i].open == 2) r[i].open = 1;
    }
    *out = r;
    return nr;
}

/* ------------------------------------------------------------------ TrueType */
typedef struct {
    int xmin, ymin, xmax, ymax, npt, ncont, adv;
    size_t off, len;
} gmet_t;

static void tb_name(tb_t *b, const wchar_t *fam)
{
    static const wchar_t *const kSub = L"Regular";
    wchar_t uniq[96], ps[64];
    const wchar_t *str[5];
    unsigned ids[5] = { 1, 2, 3, 4, 6 }, off = 0, i;
    size_t k, j;
    _snwprintf_s(uniq, 96, _TRUNCATE, L"%s Steelbound W564", fam);
    for (k = 0, j = 0; fam[k] && j + 1 < 64; k++)
        if (fam[k] != L' ') ps[j++] = fam[k];
    ps[j] = 0;
    str[0] = fam; str[1] = kSub; str[2] = uniq; str[3] = fam; str[4] = ps;
    tb_u16(b, 0);
    tb_u16(b, 5);
    tb_u16(b, 6 + 12 * 5);
    for (i = 0; i < 5; i++) {
        unsigned l = (unsigned)wcslen(str[i]) * 2u;
        tb_u16(b, 3); tb_u16(b, 1); tb_u16(b, 0x0409); tb_u16(b, ids[i]); tb_u16(b, l); tb_u16(b, off);
        off += l;
    }
    for (i = 0; i < 5; i++)
        for (k = 0; str[i][k]; k++) tb_u16(b, (unsigned)str[i][k]);
}

static void tb_cmap(tb_t *b, const ovs_bentry *e, int n)
{
    /* Format 4: Abschnitte aus aufeinanderfolgenden cp mit aufeinanderfolgenden Glyphen (Glyphe i+1 = e[i]) */
    unsigned st[1024], en[1024], gd[1024];
    int ns = 0, i, sr = 1, es = 0;
    for (i = 0; i < n && ns < 1023; i++) {
        unsigned cp = e[i].cp, g = (unsigned)i + 1u;
        if (cp > 0xFFFEu) break;
        if (ns && en[ns - 1] + 1u == cp && ((st[ns - 1] + gd[ns - 1]) & 0xFFFFu) + (cp - st[ns - 1]) == g) {
            en[ns - 1] = cp;
            continue;
        }
        st[ns] = en[ns] = cp;
        gd[ns] = (g - cp) & 0xFFFFu;
        ns++;
    }
    st[ns] = en[ns] = 0xFFFFu;
    gd[ns] = 1;
    ns++;
    while (sr * 2 <= ns) { sr *= 2; es++; }
    tb_u16(b, 0); tb_u16(b, 1);
    tb_u16(b, 3); tb_u16(b, 1); tb_u32(b, 12);
    tb_u16(b, 4);
    tb_u16(b, (unsigned)(16 + 8 * ns));
    tb_u16(b, 0);
    tb_u16(b, (unsigned)(2 * ns));
    tb_u16(b, (unsigned)(2 * sr));
    tb_u16(b, (unsigned)es);
    tb_u16(b, (unsigned)(2 * ns - 2 * sr));
    for (i = 0; i < ns; i++) tb_u16(b, en[i]);
    tb_u16(b, 0);
    for (i = 0; i < ns; i++) tb_u16(b, st[i]);
    for (i = 0; i < ns; i++) tb_u16(b, gd[i]);
    for (i = 0; i < ns; i++) tb_u16(b, 0);
}

int ovs_ttf_build(const wchar_t *family, int cell, int base, int weight, const ovs_bentry *e, int n, unsigned char **out,
                  size_t *len)
{
    const int U = OVS_TTF_UPP, ng = n + 1;
    const int asc = base * U, desc = (cell - base) * U, em = cell * U;
    tb_t glyf = { 0 }, t = { 0 }, f = { 0 };
    gmet_t *m;
    int i, maxpt = 0, maxct = 0, gx0 = 0, gy0 = 0, gx1 = 0, gy1 = 0, advmax = 0, minlsb = 0x7FFF, minrsb = 0x7FFF;
    int xmaxe = 0, first = 0xFFFF, last = 0, havg = 0, nav = 0, xh = 0, caph = 0;
    struct { const char *tag; size_t off, len; } tab[10];
    int nt = 0;
    *out = NULL;
    *len = 0;
    if (!family || !e || n < 1 || n > 4000 || cell < 4 || base < 1 || base > cell) return -1;
    m = (gmet_t *)calloc((size_t)ng, sizeof *m);
    if (!m) return -2;
    /* glyf */
    m[0].adv = cell * U / 2;
    for (i = 1; i < ng; i++) {
        const ovs_bglyph *g = &e[i - 1].g;
        rect_t *r = NULL;
        int nr = g->px ? glyph_rects(g, &r) : 0, k;
        gmet_t *q = &m[i];
        q->adv = g->adv * U;
        q->off = glyf.n;
        if (nr < 0) { free(m); free(glyf.p); return -2; }
        if (nr > 0) {
            q->xmin = 0x7FFF; q->ymin = 0x7FFF; q->xmax = -0x7FFF; q->ymax = -0x7FFF;
            for (k = 0; k < nr; k++) {
                int x0 = (g->xo + r[k].x0) * U, x1 = (g->xo + r[k].x1) * U;
                int yt = (g->yo - r[k].r0) * U, yb = (g->yo - r[k].r1 - 1) * U;
                if (x0 < q->xmin) q->xmin = x0;
                if (x1 > q->xmax) q->xmax = x1;
                if (yb < q->ymin) q->ymin = yb;
                if (yt > q->ymax) q->ymax = yt;
            }
            q->ncont = nr;
            q->npt = 4 * nr;
            tb_s16(&glyf, nr);
            tb_s16(&glyf, q->xmin); tb_s16(&glyf, q->ymin); tb_s16(&glyf, q->xmax); tb_s16(&glyf, q->ymax);
            for (k = 0; k < nr; k++) tb_u16(&glyf, (unsigned)(4 * k + 3));
            tb_u16(&glyf, 0); /* keine Anweisungen */
            for (k = 0; k < 4 * nr; k++) tb_u8(&glyf, 0x01); /* auf der Kurve, x/y als 16-Bit-Deltas */
            {
                int px = 0, py = 0;
                for (k = 0; k < nr; k++) { /* im Uhrzeigersinn (y oben): oben links, oben rechts, unten rechts, unten links */
                    int x0 = (g->xo + r[k].x0) * U, x1 = (g->xo + r[k].x1) * U;
                    tb_s16(&glyf, x0 - px); tb_s16(&glyf, x1 - x0); tb_s16(&glyf, 0); tb_s16(&glyf, x0 - x1);
                    px = x0;
                }
                for (k = 0; k < nr; k++) {
                    int yt = (g->yo - r[k].r0) * U, yb = (g->yo - r[k].r1 - 1) * U;
                    tb_s16(&glyf, yt - py); tb_s16(&glyf, 0); tb_s16(&glyf, yb - yt); tb_s16(&glyf, 0);
                    py = yb;
                }
            }
            tb_pad4(&glyf);
            if (q->npt > maxpt) maxpt = q->npt;
            if (q->ncont > maxct) maxct = q->ncont;
            if (q->xmin < gx0) gx0 = q->xmin;
            if (q->ymin < gy0) gy0 = q->ymin;
            if (q->xmax > gx1) gx1 = q->xmax;
            if (q->ymax > gy1) gy1 = q->ymax;
            if (q->xmin < minlsb) minlsb = q->xmin;
            if (q->adv - q->xmax < minrsb) minrsb = q->adv - q->xmax;
            if (q->xmax > xmaxe) xmaxe = q->xmax;
        }
        q->len = glyf.n - q->off;
        free(r);
        if (q->adv > advmax) advmax = q->adv;
        if (e[i - 1].cp < (unsigned)first) first = (int)e[i - 1].cp;
        if (e[i - 1].cp > (unsigned)last && e[i - 1].cp <= 0xFFFFu) last = (int)e[i - 1].cp;
        if (e[i - 1].cp >= 0x20u && e[i - 1].cp < 0x7Fu) { havg += q->adv; nav++; }
        if (e[i - 1].cp == 'x') xh = q->ymax;
        if (e[i - 1].cp == 'H') caph = q->ymax;
    }
    if (glyf.err) { free(m); free(glyf.p); return -2; }
    if (minlsb == 0x7FFF) minlsb = 0;
    if (minrsb == 0x7FFF) minrsb = 0;
    if (nav) havg /= nav;
    /* Kopf + Verzeichnis (10 Tabellen) */
    tb_u32(&f, 0x00010000u);
    tb_u16(&f, 10); tb_u16(&f, 128); tb_u16(&f, 3); tb_u16(&f, 10 * 16 - 128);
    for (i = 0; i < 10 * 16; i++) tb_u8(&f, 0);
#define TAB_BEGIN(tg) do { tab[nt].tag = tg; tab[nt].off = f.n; t.n = 0; } while (0)
#define TAB_END() do { tb_need(&f, t.n); if (!f.err && t.n) { memcpy(f.p + f.n, t.p, t.n); f.n += t.n; } tab[nt].len = t.n; nt++; tb_pad4(&f); } while (0)
    /* OS/2 (Version 3) */
    TAB_BEGIN("OS/2");
    tb_u16(&t, 3); tb_s16(&t, havg); tb_u16(&t, (unsigned)weight); tb_u16(&t, 5); tb_u16(&t, 0);
    tb_s16(&t, em * 65 / 100); tb_s16(&t, em * 60 / 100); tb_s16(&t, 0); tb_s16(&t, em * 7 / 100);
    tb_s16(&t, em * 65 / 100); tb_s16(&t, em * 60 / 100); tb_s16(&t, 0); tb_s16(&t, em * 35 / 100);
    tb_s16(&t, U); tb_s16(&t, (caph ? caph : asc) * 2 / 5); tb_s16(&t, 0);
    { int k; for (k = 0; k < 10; k++) tb_u8(&t, 0); }
    tb_u32(&t, 0x80000003u); tb_u32(&t, (1u << 5) | (1u << 13)); tb_u32(&t, 0); tb_u32(&t, 0);
    tb_u8(&t, 'S'); tb_u8(&t, 'B'); tb_u8(&t, 'L'); tb_u8(&t, 'D');
    tb_u16(&t, weight >= 600 ? 0x20u : 0x40u); tb_u16(&t, (unsigned)first); tb_u16(&t, (unsigned)last);
    tb_s16(&t, asc); tb_s16(&t, -desc); tb_s16(&t, 0); tb_u16(&t, (unsigned)asc); tb_u16(&t, (unsigned)desc);
    tb_u32(&t, 1u); tb_u32(&t, 0);
    tb_s16(&t, xh); tb_s16(&t, caph); tb_u16(&t, 0); tb_u16(&t, 32); tb_u16(&t, 1);
    TAB_END();
    TAB_BEGIN("cmap");
    tb_cmap(&t, e, n);
    TAB_END();
    TAB_BEGIN("glyf");
    tb_need(&t, glyf.n);
    if (!t.err && glyf.n) { memcpy(t.p, glyf.p, glyf.n); t.n = glyf.n; }
    TAB_END();
    TAB_BEGIN("head");
    tb_u32(&t, 0x00010000u); tb_u32(&t, 0x00010000u); tb_u32(&t, 0); tb_u32(&t, 0x5F0F3CF5u);
    tb_u16(&t, 0x000Bu); tb_u16(&t, (unsigned)em);
    tb_u32(&t, 0); tb_u32(&t, 0); tb_u32(&t, 0); tb_u32(&t, 0);
    tb_s16(&t, gx0); tb_s16(&t, gy0); tb_s16(&t, gx1); tb_s16(&t, gy1);
    tb_u16(&t, weight >= 600 ? 1u : 0u); tb_u16(&t, 6); tb_s16(&t, 2); tb_s16(&t, 1); tb_s16(&t, 0);
    TAB_END();
    TAB_BEGIN("hhea");
    tb_u32(&t, 0x00010000u); tb_s16(&t, asc); tb_s16(&t, -desc); tb_s16(&t, 0); tb_u16(&t, (unsigned)advmax);
    tb_s16(&t, minlsb); tb_s16(&t, minrsb); tb_s16(&t, xmaxe); tb_s16(&t, 1); tb_s16(&t, 0); tb_s16(&t, 0);
    tb_s16(&t, 0); tb_s16(&t, 0); tb_s16(&t, 0); tb_s16(&t, 0); tb_s16(&t, 0); tb_u16(&t, (unsigned)ng);
    TAB_END();
    TAB_BEGIN("hmtx");
    for (i = 0; i < ng; i++) { tb_u16(&t, (unsigned)m[i].adv); tb_s16(&t, m[i].npt ? m[i].xmin : 0); }
    TAB_END();
    TAB_BEGIN("loca");
    for (i = 0; i < ng; i++) tb_u32(&t, (unsigned)m[i].off);
    tb_u32(&t, (unsigned)glyf.n);
    TAB_END();
    TAB_BEGIN("maxp");
    tb_u32(&t, 0x00010000u); tb_u16(&t, (unsigned)ng); tb_u16(&t, (unsigned)maxpt); tb_u16(&t, (unsigned)maxct);
    tb_u16(&t, 0); tb_u16(&t, 0); tb_u16(&t, 2);
    { int k; for (k = 0; k < 8; k++) tb_u16(&t, 0); }
    TAB_END();
    TAB_BEGIN("name");
    tb_name(&t, family);
    TAB_END();
    TAB_BEGIN("post");
    tb_u32(&t, 0x00030000u); tb_u32(&t, 0); tb_s16(&t, -2 * U); tb_s16(&t, U); tb_u32(&t, 0);
    tb_u32(&t, 0); tb_u32(&t, 0); tb_u32(&t, 0); tb_u32(&t, 0);
    TAB_END();
#undef TAB_BEGIN
#undef TAB_END
    free(m);
    free(glyf.p);
    free(t.p);
    if (f.err || t.err || nt != 10) { free(f.p); return -2; }
    for (i = 0; i < 10; i++) {
        unsigned char *d = f.p + 12 + 16 * i;
        memcpy(d, tab[i].tag, 4);
        tb_put32(d + 4, tt_sum(f.p + tab[i].off, tab[i].len));
        tb_put32(d + 8, (unsigned)tab[i].off);
        tb_put32(d + 12, (unsigned)tab[i].len);
    }
    tb_put32(f.p + tab[3].off + 8, 0xB1B0AFBAu - tt_sum(f.p, f.n)); /* head.checkSumAdjustment */
    *out = f.p;
    *len = f.n;
    return 0;
}

/* ------------------------------------------------------------------ Selbsttest (synthetisch) */
/* kleine .bmf mit 95 Glyphen: Leerzeichen leer, sonst ein Rahmen w x h (keine Spieldaten) */
static void st_nib(unsigned char *d, size_t *o, int *hi, int v)
{
    if (*hi) { d[*o] = (unsigned char)(d[*o] | (v << 4)); (*o)++; }
    else d[*o] = (unsigned char)v;
    *hi ^= 1;
}
static void st_run(unsigned char *d, size_t *o, int *hi, int len)
{
    while (len >= 15) { st_nib(d, o, hi, 15); len -= 15; } /* 15 = weiter gleiche Art */
    st_nib(d, o, hi, len);                                 /* sonst Lauf + Wechsel */
}
static size_t st_make_bmf(unsigned char *d, size_t cap)
{
    size_t o = 16 + 4 * 95;
    int i;
    memset(d, 0, cap);
    d[0] = 0x54; d[1] = 0x4E; d[2] = 2; d[4] = 95; d[8] = 0x20;
    d[10] = 10; d[12] = 0; d[13] = 4; d[14] = 8;
    for (i = 0; i < 95; i++) {
        int w = i ? 4 + i % 3 : 1, h = i ? 7 : 0, k, cur = 0, len = 0, hi = 0;
        unsigned char *g;
        d[16 + 4 * i] = (unsigned char)o; d[17 + 4 * i] = (unsigned char)(o >> 8);
        g = d + o;
        g[0] = (unsigned char)h; g[1] = (unsigned char)w; g[2] = (unsigned char)(w + 1); g[3] = 0; g[4] = (unsigned char)h;
        o += 5;
        for (k = 0; k < w * h; k++) {
            int y = k / w, x = k % w, px = (y == 0 || y == h - 1 || x == 0 || x == w - 1);
            if (px != cur) { st_run(d, &o, &hi, len); cur = px; len = 0; }
            len++;
        }
        if (w * h) st_run(d, &o, &hi, len);
        if (hi) o++;
        if (o + 64 > cap) return 0;
    }
    return o;
}

int ovs_ttf_selftest(char *msg, size_t cap)
{
    static unsigned char bmf[8192];
    ovs_bmf_t f;
    ovs_bentry e[95];
    unsigned char *ttf = NULL;
    size_t n = st_make_bmf(bmf, sizeof bmf), len = 0;
    int i, ne = 0, rc, px = 0;
    if (!n) { _snprintf_s(msg, cap, _TRUNCATE, "bmf-bau"); return 1; }
    if ((rc = ovs_bmf_parse(bmf, n, &f)) != 0) { _snprintf_s(msg, cap, _TRUNCATE, "bmf-parse %d", rc); return 2; }
    for (i = 1; i < 95 && f.g[i].px; i++) {
        int k;
        for (k = 0; k < f.g[i].w * f.g[i].h; k++) px += f.g[i].px[k];
    }
    if (i != 95 || f.cell != 10 || f.base != 8 || f.g['A' - 0x20].w != 4 + ('A' - 0x20) % 3) {
        _snprintf_s(msg, cap, _TRUNCATE, "bmf-werte i=%d cell=%d", i, f.cell);
        ovs_bmf_free(&f);
        return 3;
    }
    /* Rahmenpixel: 2w + 2h - 4 je Glyphe */
    {
        int want = 0;
        for (i = 1; i < 95; i++) want += 2 * (4 + i % 3) + 2 * 7 - 4;
        if (px != want) { _snprintf_s(msg, cap, _TRUNCATE, "rle px=%d soll=%d", px, want); ovs_bmf_free(&f); return 4; }
    }
    for (i = 0; i < 95; i++) { e[ne].cp = 0x20u + (unsigned)i; e[ne].g = f.g[i]; ne++; }
    rc = ovs_ttf_build(L"SBG Selftest", f.cell, f.base, 400, e, ne, &ttf, &len);
    ovs_bmf_free(&f);
    if (rc || !ttf || len < 1000) { _snprintf_s(msg, cap, _TRUNCATE, "ttf-bau %d", rc); free(ttf); return 5; }
    if (tt_sum(ttf, len) != 0xB1B0AFBAu || ttf[0] != 0 || ttf[1] != 1 || memcmp(ttf + 12, "OS/2", 4) != 0) {
        _snprintf_s(msg, cap, _TRUNCATE, "ttf-pruefsumme");
        free(ttf);
        return 6;
    }
    _snprintf_s(msg, cap, _TRUNCATE, "ok (%u Byte, 96 Glyphen)", (unsigned)len);
    free(ttf);
    return 0;
}
