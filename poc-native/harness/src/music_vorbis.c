/* music_vorbis.c - W601 BOOMBOX-OWN (#159): eigener Ogg-Vorbis-Dekoder (s. music_vorbis.h).
 * Nach der Vorbis-I-Spezifikation (Xiph.Org) geschrieben. Jeder Zugriff ist begrenzt (kaputte Dateien fuehren zu
 * Fehler/Ende, nie zu Zugriffen ausserhalb der Puffer). */
#include "music_vorbis.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MV_MAXCH 8
#define MV_PI 3.14159265358979323846

/* ---------------- Bitleser (LSB zuerst, je Paket) ---------------- */
typedef struct {
    const uint8_t *p;
    uint32_t n;   /* Bytes */
    uint32_t pos; /* Bits */
    int eop;
} mv_br;

static uint32_t br_get(mv_br *b, int bits)
{
    uint32_t v = 0;
    int i;
    for (i = 0; i < bits; i++) {
        uint32_t bit;
        if (b->pos >= b->n * 8u) {
            b->eop = 1;
            return 0;
        }
        bit = (b->p[b->pos >> 3] >> (b->pos & 7)) & 1u;
        v |= bit << i;
        b->pos++;
    }
    return v;
}

static int mv_ilog(uint32_t x)
{
    int r = 0;
    while (x) {
        r++;
        x >>= 1;
    }
    return r;
}

static float mv_f32_unpack(uint32_t x)
{
    double m = (double)(x & 0x1FFFFFu);
    int e = (int)((x & 0x7FE00000u) >> 21);
    if (x & 0x80000000u) {
        m = -m;
    }
    return (float)ldexp(m, e - 788);
}

static int mv_lookup1(int entries, int dims)
{
    int r = (int)floor(exp(log((double)entries) / dims));
    if (r < 0) r = 0;
    while (pow((double)(r + 1), dims) <= entries) r++;
    while (r > 0 && pow((double)r, dims) > entries) r--;
    return r;
}

/* ---------------- Codebuecher ---------------- */
typedef struct {
    int dims, entries;
    int *tree;      /* Knoten: 2 Kinder; >0 Knotenindex, <0 Eintrag -(e+1), 0 leer */
    int nodes;
    int single;     /* genau ein benutzter Eintrag */
    int single_e, single_len;
    float *vq;      /* entries * dims (NULL ohne Lookup) */
} mv_cb;

static int cb_insert(mv_cb *c, uint32_t code, int len, int entry)
{
    int node = 0, i;
    for (i = 0; i < len; i++) {
        int bit = (int)((code >> (31 - i)) & 1u);
        int *slot = &c->tree[node * 2 + bit];
        if (i == len - 1) {
            if (*slot != 0) {
                return -1;
            }
            *slot = -(entry + 1);
        } else {
            if (*slot < 0) {
                return -1;
            }
            if (*slot == 0) {
                if (c->nodes >= c->entries * 2 + 2) {
                    return -1;
                }
                *slot = c->nodes++;
            }
            node = *slot;
        }
    }
    return 0;
}

/* Codewort-Vergabe nach Spezifikation (3.2.1): Eintraege der Reihe nach, kleinstes freies Codewort der Laenge */
static int cb_build(mv_cb *c, const uint8_t *len)
{
    uint32_t avail[33];
    int k, i, used = 0;
    memset(avail, 0, sizeof avail);
    c->tree = (int *)calloc((size_t)(c->entries * 2 + 2) * 2, sizeof(int));
    if (!c->tree) {
        return -1;
    }
    c->nodes = 1;
    for (i = 0; i < c->entries; i++) {
        used += len[i] ? 1 : 0;
    }
    if (used == 0) {
        return 0;
    }
    for (k = 0; k < c->entries && !len[k]; k++) {
    }
    if (used == 1) { /* Einzel-Eintrag: Laenge lesen, immer dieser Eintrag */
        c->single = 1;
        c->single_e = k;
        c->single_len = len[k];
        return 0;
    }
    if (cb_insert(c, 0, len[k], k) != 0) {
        return -1;
    }
    for (i = 1; i <= len[k]; i++) {
        avail[i] = 1u << (32 - i);
    }
    for (i = k + 1; i < c->entries; i++) {
        int z = len[i], y;
        uint32_t res;
        if (!z) {
            continue;
        }
        while (z > 0 && !avail[z]) {
            z--;
        }
        if (z == 0) {
            return -1; /* ueberbestimmt */
        }
        res = avail[z];
        avail[z] = 0;
        if (cb_insert(c, res, len[i], i) != 0) {
            return -1;
        }
        for (y = len[i]; y > z; y--) {
            avail[y] = res + (1u << (32 - y));
        }
    }
    return 0;
}

static int cb_decode(const mv_cb *c, mv_br *b)
{
    int node = 0, guard;
    if (c->single) {
        br_get(b, c->single_len);
        return b->eop ? -1 : c->single_e;
    }
    for (guard = 0; guard < 33; guard++) {
        int bit = (int)br_get(b, 1), v;
        if (b->eop) {
            return -1;
        }
        v = c->tree[node * 2 + bit];
        if (v < 0) {
            return -v - 1;
        }
        if (v == 0) {
            return -1;
        }
        node = v;
    }
    return -1;
}

/* ---------------- Setup-Strukturen ---------------- */
typedef struct {
    int partitions, mult, values;
    uint8_t pclass[32];
    uint8_t cdim[16], csub[16], cmaster[16];
    int16_t subbook[16][8];
    uint16_t X[65];
    uint8_t sorted[65], lo[65], hi[65];
} mv_floor1;

typedef struct {
    int type, classes, classbook;
    uint32_t begin, end, psize;
    int16_t books[64][8];
} mv_res;

typedef struct {
    int submaps, coupling;
    uint8_t mag[256], ang[256], mux[MV_MAXCH];
    uint8_t sfloor[16], sres[16];
} mv_map;

typedef struct {
    int blockflag, mapping;
} mv_mode;

struct mv_dec {
    mv_read_fn rd;
    void *ctx;
    /* Ogg */
    uint8_t page[65307];
    int seg_n, seg_i;
    uint8_t lace[255];
    uint32_t page_off, page_len;
    uint32_t serial;
    int have_serial, last_page, eof;
    uint8_t *pkt;
    uint32_t pkt_n, pkt_cap;
    int64_t eos_granule;
    /* Kopf */
    int ch, rate, bs[2];
    int ncb, nfloor, nres, nmap, nmode;
    mv_cb *cb;
    mv_floor1 *floor;
    mv_res *res;
    mv_map *map;
    mv_mode mode[64];
    /* Dekodieren */
    float *win[2];         /* halbe Fensterflanken der Laenge bs/2 */
    float *buf[MV_MAXCH];  /* Spektrum/Zeitsignal je Kanal (bs1) */
    float *prev[MV_MAXCH]; /* gefenstertes letztes Blocksignal (bs1) */
    float *tmp;            /* bs1 */
    float *fftbuf;         /* bs1 (komplex bs1/4 -> 2 * bs1/4) */
    int prev_n, have_prev;
    int *cls;              /* Klassen der Residue-Partitionen */
    int cls_cap;
    int16_t *out;          /* fertige Rahmen (verschachtelt) */
    uint32_t out_n, out_off, out_cap;
    int64_t total;
};

/* ---------------- Ogg-Seiten und Pakete ---------------- */
static int og_fill(mv_dec_t *d, uint8_t *dst, uint32_t n)
{
    uint32_t got = 0;
    while (got < n) {
        int r = d->rd(d->ctx, dst + got, n - got);
        if (r <= 0) {
            return -1;
        }
        got += (uint32_t)r;
    }
    return 0;
}

static int og_page(mv_dec_t *d)
{
    for (;;) {
        uint8_t h[27];
        uint32_t serial, body = 0;
        int i;
        int64_t gran;
        if (og_fill(d, h, 27) != 0) {
            return -1;
        }
        if (memcmp(h, "OggS", 4) != 0 || h[4] != 0) {
            return -1; /* keine Neusynchronisation: kaputte Datei endet hier */
        }
        memcpy(&gran, h + 6, 8);
        memcpy(&serial, h + 14, 4);
        d->seg_n = h[26];
        if (d->seg_n && og_fill(d, d->lace, (uint32_t)d->seg_n) != 0) {
            return -1;
        }
        for (i = 0; i < d->seg_n; i++) {
            body += d->lace[i];
        }
        if (body && og_fill(d, d->page, body) != 0) {
            return -1;
        }
        if (!d->have_serial) {
            d->serial = serial;
            d->have_serial = 1;
        }
        if (serial != d->serial) {
            continue; /* andere logische Stroeme ueberspringen */
        }
        d->seg_i = 0;
        d->page_off = 0;
        d->page_len = body;
        if (h[5] & 4) {
            d->last_page = 1;
            if (gran >= 0) {
                d->eos_granule = gran;
            }
        }
        return 0;
    }
}

static int og_packet(mv_dec_t *d)
{
    d->pkt_n = 0;
    for (;;) {
        while (d->seg_i < d->seg_n) {
            uint32_t L = d->lace[d->seg_i++];
            if (d->pkt_n + L > d->pkt_cap) {
                uint32_t nc = (d->pkt_n + L) * 2 + 4096;
                uint8_t *q;
                if (nc > 16u * 1024u * 1024u) {
                    return -1;
                }
                q = (uint8_t *)realloc(d->pkt, nc);
                if (!q) {
                    return -1;
                }
                d->pkt = q;
                d->pkt_cap = nc;
            }
            if (d->page_off + L > d->page_len) {
                return -1;
            }
            memcpy(d->pkt + d->pkt_n, d->page + d->page_off, L);
            d->pkt_n += L;
            d->page_off += L;
            if (L < 255) {
                return 0; /* Paket fertig */
            }
        }
        if (d->last_page) {
            d->eof = 1;
            return d->pkt_n ? 0 : -1;
        }
        if (og_page(d) != 0) {
            d->eof = 1;
            return d->pkt_n ? 0 : -1;
        }
    }
}

/* ---------------- Kopfpakete ---------------- */
static int hdr_ident(mv_dec_t *d, mv_br *b)
{
    uint32_t ver = br_get(b, 32);
    int b0, b1;
    d->ch = (int)br_get(b, 8);
    d->rate = (int)br_get(b, 32);
    br_get(b, 32);
    br_get(b, 32);
    br_get(b, 32);
    b0 = (int)br_get(b, 4);
    b1 = (int)br_get(b, 4);
    if (ver != 0 || d->ch < 1 || d->ch > MV_MAXCH || d->rate < 1000 || d->rate > 384000 || b0 < 6 || b1 > 13 || b0 > b1 ||
        !br_get(b, 1) || b->eop) {
        return -1;
    }
    d->bs[0] = 1 << b0;
    d->bs[1] = 1 << b1;
    return 0;
}

static int hdr_codebooks(mv_dec_t *d, mv_br *b)
{
    int i;
    d->ncb = (int)br_get(b, 8) + 1;
    d->cb = (mv_cb *)calloc((size_t)d->ncb, sizeof(mv_cb));
    if (!d->cb) {
        return -1;
    }
    for (i = 0; i < d->ncb; i++) {
        mv_cb *c = &d->cb[i];
        uint8_t *len;
        int e, lookup, rc;
        if (br_get(b, 24) != 0x564342u) {
            return -1;
        }
        c->dims = (int)br_get(b, 16);
        c->entries = (int)br_get(b, 24);
        if (c->dims < 1 || c->entries < 1 || c->entries > (1 << 20) || b->eop) {
            return -1;
        }
        len = (uint8_t *)calloc((size_t)c->entries, 1);
        if (!len) {
            return -1;
        }
        if (br_get(b, 1)) { /* geordnet */
            int cur = 0, L = (int)br_get(b, 5) + 1;
            while (cur < c->entries && !b->eop) {
                int num = (int)br_get(b, mv_ilog((uint32_t)(c->entries - cur)));
                if (L > 32 || cur + num > c->entries) {
                    free(len);
                    return -1;
                }
                memset(len + cur, L, (size_t)num);
                cur += num;
                L++;
            }
        } else {
            int sparse = (int)br_get(b, 1);
            for (e = 0; e < c->entries && !b->eop; e++) {
                if (!sparse || br_get(b, 1)) {
                    len[e] = (uint8_t)(br_get(b, 5) + 1);
                }
            }
        }
        rc = b->eop ? -1 : cb_build(c, len);
        free(len);
        if (rc != 0) {
            return -1;
        }
        lookup = (int)br_get(b, 4);
        if (lookup == 1 || lookup == 2) {
            float mn = mv_f32_unpack(br_get(b, 32)), dl = mv_f32_unpack(br_get(b, 32));
            int vbits = (int)br_get(b, 4) + 1, seq = (int)br_get(b, 1), nv, k;
            uint32_t *mul;
            nv = lookup == 1 ? mv_lookup1(c->entries, c->dims) : c->entries * c->dims;
            if (nv <= 0 || (double)c->entries * c->dims > 8e6 || b->eop) {
                return -1;
            }
            mul = (uint32_t *)malloc((size_t)nv * sizeof(uint32_t));
            c->vq = (float *)malloc((size_t)c->entries * (size_t)c->dims * sizeof(float));
            if (!mul || !c->vq) {
                free(mul);
                return -1;
            }
            for (k = 0; k < nv; k++) {
                mul[k] = br_get(b, vbits);
            }
            for (e = 0; e < c->entries; e++) {
                float last = 0.0f;
                uint32_t div = 1;
                for (k = 0; k < c->dims; k++) {
                    uint32_t off = lookup == 1 ? (uint32_t)((e / div) % (uint32_t)nv) : (uint32_t)(e * c->dims + k);
                    float v = (float)mul[off] * dl + mn + last;
                    c->vq[(size_t)e * c->dims + k] = v;
                    if (seq) {
                        last = v;
                    }
                    if (lookup == 1) {
                        div *= (uint32_t)nv;
                    }
                }
            }
            free(mul);
        } else if (lookup != 0) {
            return -1;
        }
        if (b->eop) {
            return -1;
        }
    }
    return 0;
}

static int hdr_floors(mv_dec_t *d, mv_br *b, char *err, int cap)
{
    int i, j, k, n = (int)br_get(b, 6) + 1;
    for (i = 0; i < n; i++) { /* Zeitbereichs-Platzhalter (immer 0) */
        if (br_get(b, 16) != 0) {
            return -1;
        }
    }
    d->nfloor = (int)br_get(b, 6) + 1;
    d->floor = (mv_floor1 *)calloc((size_t)d->nfloor, sizeof(mv_floor1));
    if (!d->floor) {
        return -1;
    }
    for (i = 0; i < d->nfloor; i++) {
        mv_floor1 *f = &d->floor[i];
        int maxc = -1, rb, type = (int)br_get(b, 16);
        if (type != 1) {
            _snprintf_s(err, (size_t)cap, _TRUNCATE, "Vorbis Floor %d nicht unterstuetzt", type);
            return -1;
        }
        f->partitions = (int)br_get(b, 5);
        for (j = 0; j < f->partitions; j++) {
            f->pclass[j] = (uint8_t)br_get(b, 4);
            if (f->pclass[j] > maxc) {
                maxc = f->pclass[j];
            }
        }
        for (j = 0; j <= maxc; j++) {
            f->cdim[j] = (uint8_t)(br_get(b, 3) + 1);
            f->csub[j] = (uint8_t)br_get(b, 2);
            if (f->csub[j]) {
                f->cmaster[j] = (uint8_t)br_get(b, 8);
                if (f->cmaster[j] >= d->ncb) {
                    return -1;
                }
            }
            for (k = 0; k < (1 << f->csub[j]); k++) {
                f->subbook[j][k] = (int16_t)((int)br_get(b, 8) - 1);
                if (f->subbook[j][k] >= d->ncb) {
                    return -1;
                }
            }
        }
        f->mult = (int)br_get(b, 2) + 1;
        rb = (int)br_get(b, 4);
        f->X[0] = 0;
        f->X[1] = (uint16_t)(1 << rb);
        f->values = 2;
        for (j = 0; j < f->partitions; j++) {
            int c = f->pclass[j];
            for (k = 0; k < f->cdim[c]; k++) {
                if (f->values >= 65) {
                    return -1;
                }
                f->X[f->values++] = (uint16_t)br_get(b, rb);
            }
        }
        if (b->eop) {
            return -1;
        }
        for (j = 0; j < f->values; j++) { /* sortiert (Einfuegen) */
            f->sorted[j] = (uint8_t)j;
        }
        for (j = 1; j < f->values; j++) {
            int t = f->sorted[j], m = j;
            while (m > 0 && f->X[f->sorted[m - 1]] > f->X[t]) {
                f->sorted[m] = f->sorted[m - 1];
                m--;
            }
            f->sorted[m] = (uint8_t)t;
        }
        for (j = 2; j < f->values; j++) {
            int lo = 0, hi = 1, m;
            for (m = 0; m < j; m++) {
                if (f->X[m] < f->X[j] && f->X[m] > f->X[lo]) lo = m;
                if (f->X[m] > f->X[j] && f->X[m] < f->X[hi]) hi = m;
            }
            f->lo[j] = (uint8_t)lo;
            f->hi[j] = (uint8_t)hi;
        }
    }
    return 0;
}

static int hdr_residues(mv_dec_t *d, mv_br *b)
{
    int i, j, k;
    d->nres = (int)br_get(b, 6) + 1;
    d->res = (mv_res *)calloc((size_t)d->nres, sizeof(mv_res));
    if (!d->res) {
        return -1;
    }
    for (i = 0; i < d->nres; i++) {
        mv_res *r = &d->res[i];
        uint8_t casc[64];
        r->type = (int)br_get(b, 16);
        if (r->type > 2) {
            return -1;
        }
        r->begin = br_get(b, 24);
        r->end = br_get(b, 24);
        r->psize = br_get(b, 24) + 1;
        r->classes = (int)br_get(b, 6) + 1;
        r->classbook = (int)br_get(b, 8);
        if (r->classbook >= d->ncb || r->begin > r->end) {
            return -1;
        }
        for (j = 0; j < r->classes; j++) {
            int lowb = (int)br_get(b, 3), high = br_get(b, 1) ? (int)br_get(b, 5) : 0;
            casc[j] = (uint8_t)(high * 8 + lowb);
        }
        for (j = 0; j < r->classes; j++) {
            for (k = 0; k < 8; k++) {
                if (casc[j] & (1 << k)) {
                    r->books[j][k] = (int16_t)br_get(b, 8);
                    if (r->books[j][k] >= d->ncb || !d->cb[r->books[j][k]].vq) {
                        return -1;
                    }
                } else {
                    r->books[j][k] = -1;
                }
            }
        }
        if (b->eop) {
            return -1;
        }
    }
    return 0;
}

static int hdr_maps_modes(mv_dec_t *d, mv_br *b)
{
    int i, j;
    d->nmap = (int)br_get(b, 6) + 1;
    d->map = (mv_map *)calloc((size_t)d->nmap, sizeof(mv_map));
    if (!d->map) {
        return -1;
    }
    for (i = 0; i < d->nmap; i++) {
        mv_map *m = &d->map[i];
        if (br_get(b, 16) != 0) {
            return -1;
        }
        m->submaps = br_get(b, 1) ? (int)br_get(b, 4) + 1 : 1;
        if (br_get(b, 1)) {
            int bits = mv_ilog((uint32_t)(d->ch - 1));
            m->coupling = (int)br_get(b, 8) + 1;
            for (j = 0; j < m->coupling; j++) {
                m->mag[j] = (uint8_t)br_get(b, bits);
                m->ang[j] = (uint8_t)br_get(b, bits);
                if (m->mag[j] >= d->ch || m->ang[j] >= d->ch || m->mag[j] == m->ang[j]) {
                    return -1;
                }
            }
        }
        if (br_get(b, 2) != 0) {
            return -1;
        }
        for (j = 0; j < d->ch; j++) {
            m->mux[j] = m->submaps > 1 ? (uint8_t)br_get(b, 4) : 0;
            if (m->mux[j] >= m->submaps) {
                return -1;
            }
        }
        for (j = 0; j < m->submaps; j++) {
            br_get(b, 8);
            m->sfloor[j] = (uint8_t)br_get(b, 8);
            m->sres[j] = (uint8_t)br_get(b, 8);
            if (m->sfloor[j] >= d->nfloor || m->sres[j] >= d->nres) {
                return -1;
            }
        }
    }
    d->nmode = (int)br_get(b, 6) + 1;
    for (i = 0; i < d->nmode; i++) {
        d->mode[i].blockflag = (int)br_get(b, 1);
        if (br_get(b, 16) != 0 || br_get(b, 16) != 0) {
            return -1;
        }
        d->mode[i].mapping = (int)br_get(b, 8);
        if (d->mode[i].mapping >= d->nmap) {
            return -1;
        }
    }
    return (br_get(b, 1) && !b->eop) ? 0 : -1;
}

/* ---------------- FFT / IMDCT ---------------- */
static void mv_fft(float *re, float *im, int n)
{
    int i, j, len;
    for (i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (len = 2; len <= n; len <<= 1) {
        double ang = -2.0 * MV_PI / len;
        float wr = (float)cos(ang), wi = (float)sin(ang);
        for (i = 0; i < n; i += len) {
            float cr = 1.0f, ci = 0.0f;
            for (j = 0; j < len / 2; j++) {
                float ur = re[i + j], ui = im[i + j];
                float vr = re[i + j + len / 2] * cr - im[i + j + len / 2] * ci;
                float vi = re[i + j + len / 2] * ci + im[i + j + len / 2] * cr;
                float t;
                re[i + j] = ur + vr; im[i + j] = ui + vi;
                re[i + j + len / 2] = ur - vr; im[i + j + len / 2] = ui - vi;
                t = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = t;
            }
        }
    }
}

/* y[0..N-1] = sum_k X[k] cos(2pi/N (n + 1/2 + N/4)(k + 1/2)), ueber DCT-IV (Laenge M = N/2) mit M/2-Punkt-FFT.
 * X (M Werte) und y (N Werte) duerfen nicht ueberlappen; work = 2 * M floats. */
static void mv_imdct(const float *X, float *y, int N, float *work)
{
    int M = N / 2, h = M / 2, j;
    float *re = work, *im = work + h;
    for (j = 0; j < h; j++) {
        double a = -MV_PI * (4 * j + 1) / (4.0 * M);
        float cr = X[2 * j], ci = X[M - 1 - 2 * j], c = (float)cos(a), s = (float)sin(a);
        re[j] = cr * c - ci * s;
        im[j] = cr * s + ci * c;
    }
    mv_fft(re, im, h);
    for (j = 0; j < h; j++) { /* u[2j] = Re(T e^{-i pi j/M}), u[M-1-2j] = -Im(...) - u zuerst in y[M..2M) ablegen */
        double a = -MV_PI * j / M;
        float c = (float)cos(a), s = (float)sin(a);
        float sr = re[j] * c - im[j] * s, si = re[j] * s + im[j] * c;
        y[M + 2 * j] = sr;
        y[M + M - 1 - 2 * j] = -si;
    }
    { /* Auffalten: n + M/2 = m; m < M: u[m]; m < 2M: -u[2M-1-m]; sonst -u[m-2M] */
        float *u = work; /* u nach work kopieren (y wird ueberschrieben) */
        int n;
        memcpy(u, y + M, (size_t)M * sizeof(float));
        for (n = 0; n < N; n++) {
            int m = n + M / 2;
            y[n] = m < M ? u[m] : (m < 2 * M ? -u[2 * M - 1 - m] : -u[m - 2 * M]);
        }
    }
}

/* ---------------- Floor 1 ---------------- */
static const float *mv_db_table(void)
{
    static float t[256];
    static int init;
    if (!init) {
        int i;
        for (i = 0; i < 256; i++) { /* Spezifikation: geometrisch, 1.0649863e-07 .. 1.0 */
            t[i] = (float)(1.0649863e-07 * pow(1.0649863e-07, -(double)i / 255.0));
        }
        t[255] = 1.0f;
        init = 1;
    }
    return t;
}

static int fl_render_point(int x0, int y0, int x1, int y1, int x)
{
    int dy = y1 - y0, adx = x1 - x0, ady = dy < 0 ? -dy : dy, off;
    if (adx <= 0) {
        return y0;
    }
    off = ady * (x - x0) / adx;
    return dy < 0 ? y0 - off : y0 + off;
}

static void fl_line(int x0, int y0, int x1, int y1, float *v, int n, const float *tab)
{
    int dy = y1 - y0, adx = x1 - x0, ady = dy < 0 ? -dy : dy, base, sy, err = 0, x, y = y0;
    if (adx <= 0) {
        return;
    }
    base = dy / adx;
    sy = dy < 0 ? base - 1 : base + 1;
    ady -= (base < 0 ? -base : base) * adx;
    if (x0 < n) {
        v[x0] *= tab[y < 0 ? 0 : (y > 255 ? 255 : y)];
    }
    for (x = x0 + 1; x < x1 && x < n; x++) {
        err += ady;
        if (err >= adx) {
            err -= adx;
            y += sy;
        } else {
            y += base;
        }
        v[x] *= tab[y < 0 ? 0 : (y > 255 ? 255 : y)];
    }
}

/* Floor-Werte lesen (Y), 0 = Kanal benutzt, 1 = Kanal leer */
static int fl_decode(mv_dec_t *d, const mv_floor1 *f, mv_br *b, int *Y)
{
    static const int range_tab[4] = { 256, 128, 86, 64 };
    int range = range_tab[f->mult - 1], j, k, off = 2;
    if (!br_get(b, 1) || b->eop) {
        return 1;
    }
    Y[0] = (int)br_get(b, mv_ilog((uint32_t)(range - 1)));
    Y[1] = (int)br_get(b, mv_ilog((uint32_t)(range - 1)));
    for (j = 0; j < f->partitions; j++) {
        int c = f->pclass[j], cdim = f->cdim[c], cbits = f->csub[c], csub = (1 << cbits) - 1, cval = 0;
        if (cbits) {
            cval = cb_decode(&d->cb[f->cmaster[c]], b);
            if (cval < 0) {
                return 1;
            }
        }
        for (k = 0; k < cdim; k++) {
            int book = f->subbook[c][cval & csub];
            cval >>= cbits;
            if (book >= 0) {
                int v = cb_decode(&d->cb[book], b);
                if (v < 0) {
                    return 1;
                }
                Y[off + k] = v;
            } else {
                Y[off + k] = 0;
            }
        }
        off += cdim;
    }
    return b->eop ? 1 : 0;
}

static void fl_apply(const mv_floor1 *f, const int *Y, float *v, int n2)
{
    static const int range_tab[4] = { 256, 128, 86, 64 };
    int range = range_tab[f->mult - 1], fy[65], step2[65], i, lx = 0, ly, hx = 0, hy = 0;
    const float *tab = mv_db_table();
    fy[0] = Y[0];
    fy[1] = Y[1];
    step2[0] = step2[1] = 1;
    for (i = 2; i < f->values; i++) {
        int lo = f->lo[i], hi = f->hi[i];
        int pred = fl_render_point(f->X[lo], fy[lo], f->X[hi], fy[hi], f->X[i]);
        int val = Y[i], highroom = range - pred, lowroom = pred;
        int room = (highroom < lowroom ? highroom : lowroom) * 2;
        if (val) {
            step2[lo] = step2[hi] = 1;
            step2[i] = 1;
            if (val >= room) {
                fy[i] = highroom > lowroom ? val - lowroom + pred : pred - val + highroom - 1;
            } else {
                fy[i] = (val & 1) ? pred - (val + 1) / 2 : pred + val / 2;
            }
        } else {
            step2[i] = 0;
            fy[i] = pred;
        }
    }
    ly = fy[f->sorted[0]] * f->mult;
    for (i = 1; i < f->values; i++) {
        int s = f->sorted[i];
        if (step2[s]) {
            hy = fy[s] * f->mult;
            hx = f->X[s];
            fl_line(lx, ly, hx, hy, v, n2, tab);
            lx = hx;
            ly = hy;
        }
    }
    if (hx < n2) {
        fl_line(hx, hy, n2, hy, v, n2, tab);
    }
}

/* ---------------- Residue ---------------- */
static void res_decode(mv_dec_t *d, mv_br *b, const mv_res *r, float **v, int nch, const int *skip, int n2)
{
    int pass, ch = nch, cpc, ptr, i, j;
    uint32_t vlen = (uint32_t)n2, lb, le, nread;
    float *vec[MV_MAXCH];
    const mv_cb *cbk = &d->cb[r->classbook];
    if (r->type == 2) {
        int any = 0;
        for (j = 0; j < nch; j++) any |= !skip[j];
        if (!any) return;
        vlen = (uint32_t)n2 * (uint32_t)nch;
        ch = 1;
        memset(d->tmp, 0, vlen * sizeof(float));
        vec[0] = d->tmp;
    } else {
        for (j = 0; j < nch; j++) vec[j] = v[j];
    }
    lb = r->begin < vlen ? r->begin : vlen;
    le = r->end < vlen ? r->end : vlen;
    nread = le - lb;
    ptr = (int)(nread / r->psize);
    cpc = cbk->dims;
    if (ptr > 0 && (d->cls_cap < ch * (ptr + cpc))) {
        free(d->cls);
        d->cls_cap = ch * (ptr + cpc);
        d->cls = (int *)malloc((size_t)d->cls_cap * sizeof(int));
        if (!d->cls) {
            d->cls_cap = 0;
            return;
        }
    }
    for (pass = 0; pass < 8 && ptr > 0; pass++) {
        int pc = 0;
        while (pc < ptr) {
            if (pass == 0) {
                for (j = 0; j < ch; j++) {
                    int temp;
                    if (r->type != 2 && skip[j]) continue;
                    temp = cb_decode(cbk, b);
                    if (temp < 0) return;
                    for (i = cpc - 1; i >= 0; i--) {
                        if (pc + i < ptr + cpc) d->cls[j * (ptr + cpc) + pc + i] = temp % r->classes;
                        temp /= r->classes;
                    }
                }
            }
            for (i = 0; i < cpc && pc < ptr; i++, pc++) {
                for (j = 0; j < ch; j++) {
                    int vqc, book;
                    uint32_t off;
                    const mv_cb *c;
                    if (r->type != 2 && skip[j]) continue;
                    vqc = d->cls[j * (ptr + cpc) + pc];
                    if (vqc < 0 || vqc >= r->classes) return;
                    book = r->books[vqc][pass];
                    if (book < 0) continue;
                    c = &d->cb[book];
                    off = lb + (uint32_t)pc * r->psize;
                    if (r->type == 0) {
                        uint32_t step = r->psize / (uint32_t)c->dims, s;
                        for (s = 0; s < step; s++) {
                            int e = cb_decode(c, b), k;
                            if (e < 0) return;
                            for (k = 0; k < c->dims; k++) {
                                uint32_t at = off + s + (uint32_t)k * step;
                                if (at < vlen) vec[j][at] += c->vq[(size_t)e * c->dims + k];
                            }
                        }
                    } else {
                        uint32_t s = 0;
                        while (s < r->psize) {
                            int e = cb_decode(c, b), k;
                            if (e < 0) return;
                            for (k = 0; k < c->dims && s < r->psize; k++, s++) {
                                uint32_t at = off + s;
                                if (at < vlen) vec[j][at] += c->vq[(size_t)e * c->dims + k];
                            }
                        }
                    }
                }
            }
        }
    }
    if (r->type == 2) { /* entschachteln */
        uint32_t s;
        for (s = 0; s < vlen; s++) {
            v[s % (uint32_t)nch][s / (uint32_t)nch] += d->tmp[s];
        }
    }
}

/* ---------------- Audiopaket ---------------- */
static float mv_slope(int i, int n) /* Vorbis-Fenster: sin(pi/2 * sin^2((i + 0.5) / n * pi/2)) */
{
    double s = sin((i + 0.5) / n * MV_PI / 2.0);
    return (float)sin(MV_PI / 2.0 * s * s);
}

/* ein Audiopaket dekodieren; gibt die Zahl neuer Ausgaberahmen zurueck (in d->out angehaengt), < 0 = Paket ungueltig */
static int mv_packet(mv_dec_t *d)
{
    mv_br br, *b = &br;
    const mv_mode *mo;
    const mv_map *mp;
    int mode, n, n2, prevf = 0, nextf = 0, ch, i, j, s;
    int Y[MV_MAXCH][65], unused[MV_MAXCH], nz[MV_MAXCH];
    int lws, lwe, lwn, rws, rwe, rwn;
    memset(b, 0, sizeof *b);
    b->p = d->pkt;
    b->n = d->pkt_n;
    if (br_get(b, 1) != 0 || b->eop) {
        return -1; /* kein Audiopaket */
    }
    mode = (int)br_get(b, mv_ilog((uint32_t)(d->nmode - 1)));
    if (b->eop || mode >= d->nmode) {
        return -1;
    }
    mo = &d->mode[mode];
    mp = &d->map[mo->mapping];
    n = d->bs[mo->blockflag];
    n2 = n / 2;
    if (mo->blockflag) {
        prevf = (int)br_get(b, 1);
        nextf = (int)br_get(b, 1);
    }
    /* Fensterlage */
    if (mo->blockflag && !prevf) {
        lws = n / 4 - d->bs[0] / 4;
        lwe = n / 4 + d->bs[0] / 4;
        lwn = d->bs[0] / 2;
    } else {
        lws = 0;
        lwe = n2;
        lwn = n2;
    }
    if (mo->blockflag && !nextf) {
        rws = n * 3 / 4 - d->bs[0] / 4;
        rwe = n * 3 / 4 + d->bs[0] / 4;
        rwn = d->bs[0] / 2;
    } else {
        rws = n2;
        rwe = n;
        rwn = n2;
    }
    /* Floors */
    for (ch = 0; ch < d->ch; ch++) {
        const mv_floor1 *f = &d->floor[mp->sfloor[mp->mux[ch]]];
        unused[ch] = fl_decode(d, f, b, Y[ch]);
        memset(d->buf[ch], 0, (size_t)n2 * sizeof(float));
    }
    for (ch = 0; ch < d->ch; ch++) {
        nz[ch] = !unused[ch];
    }
    for (i = 0; i < mp->coupling; i++) {
        if (nz[mp->mag[i]] || nz[mp->ang[i]]) {
            nz[mp->mag[i]] = nz[mp->ang[i]] = 1;
        }
    }
    /* Residues je Untertabelle */
    for (s = 0; s < mp->submaps; s++) {
        float *vv[MV_MAXCH];
        int skip[MV_MAXCH], k = 0;
        for (ch = 0; ch < d->ch; ch++) {
            if (mp->mux[ch] == s) {
                vv[k] = d->buf[ch];
                skip[k] = !nz[ch];
                k++;
            }
        }
        if (k) {
            res_decode(d, b, &d->res[mp->sres[s]], vv, k, skip, n2);
        }
    }
    /* Kopplung rueckwaerts aufloesen */
    for (i = mp->coupling - 1; i >= 0; i--) {
        float *M = d->buf[mp->mag[i]], *A = d->buf[mp->ang[i]];
        for (j = 0; j < n2; j++) {
            float m = M[j], a = A[j], nm, na;
            if (m > 0) {
                if (a > 0) { nm = m; na = m - a; } else { na = m; nm = m + a; }
            } else {
                if (a > 0) { nm = m; na = m + a; } else { na = m; nm = m - a; }
            }
            M[j] = nm;
            A[j] = na;
        }
    }
    /* Floor-Kurve * Residue, IMDCT, Fenster */
    for (ch = 0; ch < d->ch; ch++) {
        float *v = d->buf[ch];
        if (unused[ch]) {
            memset(v, 0, (size_t)n * sizeof(float));
        } else {
            fl_apply(&d->floor[mp->sfloor[mp->mux[ch]]], Y[ch], v, n2);
            memcpy(d->tmp, v, (size_t)n2 * sizeof(float));
            mv_imdct(d->tmp, v, n, d->fftbuf);
        }
        for (j = 0; j < n; j++) {
            float w;
            if (j < lws || j >= rwe) w = 0.0f;
            else if (j < lwe) w = d->win[lwn == d->bs[0] / 2 ? 0 : 1][j - lws];
            else if (j < rws) w = 1.0f;
            else w = d->win[rwn == d->bs[0] / 2 ? 0 : 1][rwn - 1 - (j - rws)];
            v[j] *= w;
        }
    }
    /* Ueberlappen: Ausgabe von der Mitte des letzten bis zur Mitte dieses Blocks */
    if (d->have_prev) {
        int pn = d->prev_n, start = pn * 3 / 4 - n / 4, from = pn / 2, cnt = pn / 4 + n / 4, t;
        if (d->out_n + (uint32_t)cnt > d->out_cap) {
            uint32_t nc = (d->out_n + (uint32_t)cnt) * 2;
            int16_t *q = (int16_t *)realloc(d->out, (size_t)nc * (size_t)d->ch * sizeof(int16_t));
            if (!q) {
                return -1;
            }
            d->out = q;
            d->out_cap = nc;
        }
        for (t = 0; t < cnt; t++) {
            int at = from + t;
            for (ch = 0; ch < d->ch; ch++) {
                float x = 0.0f;
                if (at < pn) x += d->prev[ch][at];
                if (at >= start && at - start < n) x += d->buf[ch][at - start];
                x *= 32767.0f;
                d->out[(size_t)(d->out_n + (uint32_t)t) * d->ch + ch] =
                    (int16_t)(x > 32767.0f ? 32767 : (x < -32768.0f ? -32768 : (int)lrintf(x)));
            }
        }
        d->out_n += (uint32_t)cnt;
    }
    for (ch = 0; ch < d->ch; ch++) {
        memcpy(d->prev[ch], d->buf[ch], (size_t)n * sizeof(float));
    }
    d->prev_n = n;
    d->have_prev = 1;
    return 0;
}

/* ---------------- oeffnen / lesen ---------------- */
mv_dec_t *mv_open(mv_read_fn rd, void *ctx, char *err, int cap)
{
    mv_dec_t *d = (mv_dec_t *)calloc(1, sizeof *d);
    mv_br br;
    int k, ch;
    if (!d) {
        return NULL;
    }
    d->rd = rd;
    d->ctx = ctx;
    d->eos_granule = -1;
    if (og_page(d) != 0) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "keine Ogg-Seite");
        goto fail;
    }
    for (k = 0; k < 3; k++) {
        static const int want[3] = { 1, 3, 5 };
        if (og_packet(d) != 0 || d->pkt_n < 7 || d->pkt[0] != want[k] || memcmp(d->pkt + 1, "vorbis", 6) != 0) {
            _snprintf_s(err, (size_t)cap, _TRUNCATE, k == 0 ? "kein Vorbis-Strom (z. B. Opus)" : "Vorbis-Kopf %d fehlt", k + 1);
            goto fail;
        }
        memset(&br, 0, sizeof br);
        br.p = d->pkt + 7;
        br.n = d->pkt_n - 7;
        if (k == 0 && hdr_ident(d, &br) != 0) {
            _snprintf_s(err, (size_t)cap, _TRUNCATE, "Vorbis-Kennung ungueltig");
            goto fail;
        }
        if (k == 2) {
            err[0] = 0;
            if (hdr_codebooks(d, &br) != 0 || hdr_floors(d, &br, err, cap) != 0 || hdr_residues(d, &br) != 0 ||
                hdr_maps_modes(d, &br) != 0) {
                if (!err[0]) {
                    _snprintf_s(err, (size_t)cap, _TRUNCATE, "Vorbis-Setup ungueltig");
                }
                goto fail;
            }
        }
    }
    for (k = 0; k < 2; k++) {
        int i, h = d->bs[k] / 2;
        d->win[k] = (float *)malloc((size_t)h * sizeof(float));
        if (!d->win[k]) goto fail;
        for (i = 0; i < h; i++) {
            d->win[k][i] = mv_slope(i, h);
        }
    }
    for (ch = 0; ch < d->ch; ch++) {
        d->buf[ch] = (float *)calloc((size_t)d->bs[1], sizeof(float));
        d->prev[ch] = (float *)calloc((size_t)d->bs[1], sizeof(float));
        if (!d->buf[ch] || !d->prev[ch]) goto fail;
    }
    d->tmp = (float *)calloc((size_t)d->bs[1] * (size_t)d->ch, sizeof(float));
    d->fftbuf = (float *)calloc((size_t)d->bs[1], sizeof(float));
    if (!d->tmp || !d->fftbuf) goto fail;
    return d;
fail:
    mv_close(d);
    return NULL;
}

void mv_info(const mv_dec_t *d, int *rate, int *ch)
{
    *rate = d ? d->rate : 0;
    *ch = d ? d->ch : 0;
}

int mv_read(mv_dec_t *d, int16_t *dst, uint32_t frames, uint32_t *got)
{
    int bad = 0;
    *got = 0;
    if (!d) {
        return -1;
    }
    while (*got < frames) {
        if (d->out_off < d->out_n) {
            uint32_t k = d->out_n - d->out_off;
            if (k > frames - *got) {
                k = frames - *got;
            }
            if (d->eos_granule >= 0 && d->total + (int64_t)k > d->eos_granule) { /* Ende laut letzter Seite */
                k = d->total >= d->eos_granule ? 0 : (uint32_t)(d->eos_granule - d->total);
                if (k == 0) {
                    d->out_off = d->out_n;
                    d->eof = 1;
                    break;
                }
            }
            memcpy(dst + (size_t)*got * d->ch, d->out + (size_t)d->out_off * d->ch, (size_t)k * d->ch * sizeof(int16_t));
            d->out_off += k;
            d->total += k;
            *got += k;
            continue;
        }
        d->out_n = d->out_off = 0;
        if (d->eof || og_packet(d) != 0) {
            d->eof = 1;
            break;
        }
        if (mv_packet(d) != 0 && ++bad > 64) {
            return *got ? 0 : -1;
        }
    }
    return (*got == 0 && d->eof) ? 1 : 0;
}

void mv_close(mv_dec_t *d)
{
    int i;
    if (!d) {
        return;
    }
    for (i = 0; d->cb && i < d->ncb; i++) {
        free(d->cb[i].tree);
        free(d->cb[i].vq);
    }
    free(d->cb);
    free(d->floor);
    free(d->res);
    free(d->map);
    free(d->win[0]);
    free(d->win[1]);
    for (i = 0; i < MV_MAXCH; i++) {
        free(d->buf[i]);
        free(d->prev[i]);
    }
    free(d->tmp);
    free(d->fftbuf);
    free(d->cls);
    free(d->out);
    free(d->pkt);
    free(d);
}

/* ---------------- Selbsttest der Bausteine ---------------- */
int mv_selftest(char *msg, int cap)
{
    const char *bad = NULL;
    int N;
    for (N = 64; N <= 8192 && !bad; N *= 4) { /* IMDCT gegen die Definition */
        int M = N / 2, k, n;
        float *X = (float *)malloc((size_t)M * sizeof(float)), *y = (float *)malloc((size_t)N * sizeof(float));
        float *w = (float *)malloc((size_t)N * sizeof(float));
        double maxe = 0, maxv = 0;
        unsigned seed = 12345u;
        if (!X || !y || !w) {
            bad = "Speicher";
        } else {
            for (k = 0; k < M; k++) {
                seed = seed * 1103515245u + 12345u;
                X[k] = (float)((int)(seed >> 16 & 0x7FFF) - 16384) / 16384.0f;
            }
            mv_imdct(X, y, N, w);
            for (n = 0; n < N; n += (N > 256 ? 7 : 1)) {
                double ref = 0;
                for (k = 0; k < M; k++) {
                    ref += X[k] * cos(2.0 * MV_PI / N * (n + 0.5 + N / 4.0) * (k + 0.5));
                }
                if (fabs(ref - y[n]) > maxe) maxe = fabs(ref - y[n]);
                if (fabs(ref) > maxv) maxv = fabs(ref);
            }
            if (maxe > 1e-3 * (maxv + 1.0)) {
                bad = "IMDCT weicht von der Definition ab";
            }
        }
        free(X);
        free(y);
        free(w);
    }
    if (!bad) { /* Codewort-Vergabe: Laengen 2,4,4,4,4,2,3,3 (Beispiel der Spezifikation) */
        static const uint8_t len[8] = { 2, 4, 4, 4, 4, 2, 3, 3 };
        static const char *const want[8] = { "00", "0100", "0101", "0110", "0111", "10", "110", "111" };
        mv_cb c;
        int e;
        memset(&c, 0, sizeof c);
        c.entries = 8;
        c.dims = 1;
        if (cb_build(&c, len) != 0) {
            bad = "Codebuch";
        }
        for (e = 0; e < 8 && !bad; e++) { /* Codewort als Bitfolge (zuerst gelesenes Bit = erstes Zeichen) */
            uint8_t pk[4] = { 0, 0, 0, 0 };
            mv_br b;
            int i;
            for (i = 0; want[e][i]; i++) {
                if (want[e][i] == '1') pk[i >> 3] |= (uint8_t)(1u << (i & 7));
            }
            memset(&b, 0, sizeof b);
            b.p = pk;
            b.n = 4;
            if (cb_decode(&c, &b) != e) {
                bad = "Codewort-Zuordnung";
            }
        }
        free(c.tree);
    }
    if (!bad && (fabs(mv_f32_unpack(0x60100000u) - 1.0) > 1e-9 || fabs(mv_f32_unpack(0xE0100000u) + 1.0) > 1e-9 || mv_lookup1(81, 4) != 3 || mv_lookup1(80, 4) != 2 ||
                 mv_ilog(0) != 0 || mv_ilog(1) != 1 || mv_ilog(7) != 3 || mv_ilog(8) != 4)) {
        bad = "Hilfsfunktionen";
    }
    _snprintf_s(msg, (size_t)cap, _TRUNCATE, bad ? "music_vorbis FAIL: %s" : "music_vorbis ok", bad);
    return bad ? 1 : 0;
}
