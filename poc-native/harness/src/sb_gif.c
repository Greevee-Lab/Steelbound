/* sb_gif.c - W756 GRAIN-GIF: GIF89a-Encoder (Beschreibung s. sb_gif.h). Rein, ohne Windows-Abhaengigkeit. */
#include "sb_gif.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <intrin.h> /* __emulu (MSVC; W871) */

#define GG_NBIN 32768u   /* 5:5:5 */
#define GG_NCOL 255u     /* Farben; Index 255 = transparent */
#define GG_TRANS 255u

static const unsigned char kGgBayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

void sb_gif_free(sb_gif_buf_t *b)
{
    if (!b) { return; }
    free(b->data);
    memset(b, 0, sizeof *b);
}

#define GG_FLUSH (1u << 20) /* W871: Puffergrenze beim Schreiben in eine Datei */

static int gg_flush(sb_gif_buf_t *b)
{
    if (!b->sink || !b->len) { return 1; }
    if (fwrite(b->data, 1, b->len, (FILE *)b->sink) != b->len) { return 0; }
    b->total += b->len;
    b->len = 0;
    return 1;
}

static int gg_put(sb_gif_buf_t *b, const void *p, size_t n)
{
    if (b->sink && b->len + n > GG_FLUSH && !gg_flush(b)) { return 0; }
    if (b->len + n > b->cap) {
        size_t nc = b->cap ? b->cap : 65536u;
        unsigned char *q;
        while (nc < b->len + n) { nc *= 2u; }
        q = (unsigned char *)realloc(b->data, nc);
        if (!q) { return 0; }
        b->data = q;
        b->cap = nc;
    }
    memcpy(b->data + b->len, p, n);
    b->len += n;
    return 1;
}

static int gg_u8(sb_gif_buf_t *b, unsigned v)
{
    unsigned char c = (unsigned char)v;
    return gg_put(b, &c, 1);
}

static int gg_u16(sb_gif_buf_t *b, unsigned v)
{
    unsigned char c[2];
    c[0] = (unsigned char)(v & 0xFFu);
    c[1] = (unsigned char)((v >> 8) & 0xFFu);
    return gg_put(b, c, 2);
}

/* ---- Palette: Median-Cut ueber das 5:5:5-Histogramm ---- */
typedef struct {
    unsigned lo, hi;       /* Bereich in gg_bins[] (sortierte Bin-Liste) */
    unsigned long long n;  /* Pixel */
} gg_box_t;

static unsigned gg_sort_axis;
static const unsigned *gg_sort_cnt;
static int gg_cmp_bin(const void *a, const void *b)
{
    unsigned x = *(const unsigned *)a, y = *(const unsigned *)b;
    unsigned sh = gg_sort_axis * 5u;
    unsigned cx = (x >> sh) & 31u, cy = (y >> sh) & 31u;
    (void)gg_sort_cnt;
    if (cx != cy) { return cx < cy ? -1 : 1; }
    return x < y ? -1 : x > y ? 1 : 0;
}

/* Achse mit der groessten Spanne einer Box; *span = Spanne (0 = nicht teilbar). */
static unsigned gg_box_axis(const unsigned *bins, const gg_box_t *bx, unsigned *span)
{
    unsigned mn[3] = { 31, 31, 31 }, mx[3] = { 0, 0, 0 }, i, a, best = 0;
    for (i = bx->lo; i < bx->hi; i++) {
        for (a = 0; a < 3; a++) {
            unsigned c = (bins[i] >> (a * 5u)) & 31u;
            if (c < mn[a]) { mn[a] = c; }
            if (c > mx[a]) { mx[a] = c; }
        }
    }
    *span = 0;
    for (a = 0; a < 3; a++) {
        unsigned s = mx[a] >= mn[a] ? mx[a] - mn[a] : 0;
        if (a == 1) { s = s * 5u / 4u; } /* Gruen etwas staerker gewichtet (Helligkeit) */
        if (s > *span) { *span = s; best = a; }
    }
    return best;
}

static unsigned gg_palette(const unsigned *cnt, const unsigned long long (*sum)[3], unsigned char pal[256][3])
{
    unsigned *bins = (unsigned *)malloc(GG_NBIN * sizeof(unsigned));
    gg_box_t box[GG_NCOL];
    unsigned nb = 0, nbox = 1, i, k;
    if (!bins) { return 0; }
    for (i = 0; i < GG_NBIN; i++) {
        if (cnt[i]) { bins[nb++] = i; }
    }
    box[0].lo = 0;
    box[0].hi = nb;
    box[0].n = 0;
    for (i = 0; i < nb; i++) { box[0].n += cnt[bins[i]]; }
    while (nbox < GG_NCOL) {
        /* Box mit dem groessten (Pixel x Spanne) teilen */
        unsigned long long bestv = 0;
        int bi = -1;
        unsigned ax = 0, span, cut;
        unsigned long long half, acc;
        for (k = 0; k < nbox; k++) {
            unsigned s;
            if (box[k].hi - box[k].lo < 2u) { continue; }
            (void)gg_box_axis(bins, &box[k], &s);
            if (s && box[k].n * (unsigned long long)s > bestv) { bestv = box[k].n * (unsigned long long)s; bi = (int)k; }
        }
        if (bi < 0) { break; }
        ax = gg_box_axis(bins, &box[bi], &span);
        gg_sort_axis = ax;
        gg_sort_cnt = cnt;
        qsort(bins + box[bi].lo, box[bi].hi - box[bi].lo, sizeof(unsigned), gg_cmp_bin);
        half = box[bi].n / 2u;
        acc = 0;
        cut = box[bi].lo;
        while (cut < box[bi].hi - 1u && acc + cnt[bins[cut]] <= half) { acc += cnt[bins[cut]]; cut++; }
        if (cut == box[bi].lo) { acc += cnt[bins[cut]]; cut++; }
        box[nbox].lo = cut;
        box[nbox].hi = box[bi].hi;
        box[nbox].n = box[bi].n - acc;
        box[bi].hi = cut;
        box[bi].n = acc;
        nbox++;
    }
    memset(pal, 0, 256u * 3u);
    for (k = 0; k < nbox; k++) {
        unsigned long long s[3] = { 0, 0, 0 }, n = 0;
        for (i = box[k].lo; i < box[k].hi; i++) {
            unsigned b = bins[i];
            s[0] += sum[b][0]; s[1] += sum[b][1]; s[2] += sum[b][2];
            n += cnt[b];
        }
        if (n) {
            pal[k][0] = (unsigned char)((s[0] + n / 2u) / n);
            pal[k][1] = (unsigned char)((s[1] + n / 2u) / n);
            pal[k][2] = (unsigned char)((s[2] + n / 2u) / n);
        }
    }
    free(bins);
    return nbox;
}

/* ---- LZW (GIF-Variante, LSB zuerst, Unterbloecke zu 255 Byte) ---- */
typedef struct {
    sb_gif_buf_t *out;
    unsigned char blk[256];
    unsigned nblk;
    unsigned long acc;
    unsigned nacc;
    int ok;
} gg_bits_t;

static void gg_bits_byte(gg_bits_t *b, unsigned v)
{
    b->blk[1u + b->nblk++] = (unsigned char)v;
    if (b->nblk == 255u) {
        b->blk[0] = 255u;
        if (!gg_put(b->out, b->blk, 256u)) { b->ok = 0; }
        b->nblk = 0;
    }
}

static void gg_bits_code(gg_bits_t *b, unsigned code, unsigned size)
{
    b->acc |= (unsigned long)code << b->nacc;
    b->nacc += size;
    while (b->nacc >= 8u) {
        gg_bits_byte(b, (unsigned)(b->acc & 0xFFu));
        b->acc >>= 8;
        b->nacc -= 8u;
    }
}

static void gg_bits_end(gg_bits_t *b)
{
    if (b->nacc) { gg_bits_byte(b, (unsigned)(b->acc & 0xFFu)); }
    b->acc = 0;
    b->nacc = 0;
    if (b->nblk) {
        b->blk[0] = (unsigned char)b->nblk;
        if (!gg_put(b->out, b->blk, b->nblk + 1u)) { b->ok = 0; }
        b->nblk = 0;
    }
    if (!gg_u8(b->out, 0)) { b->ok = 0; } /* Block-Ende */
}

#define GG_HSIZE 8191u /* Primzahl > 4096 */
static int gg_lzw(sb_gif_buf_t *out, const unsigned char *px, size_t n, unsigned *hkey, unsigned short *hval)
{
    const unsigned minsz = 8u, clr = 256u, eoi = 257u;
    unsigned csize = minsz + 1u, next = eoi + 1u, prefix;
    size_t i;
    gg_bits_t b;
    memset(&b, 0, sizeof b);
    b.out = out;
    b.ok = 1;
    if (!gg_u8(out, minsz)) { return 0; }
    memset(hkey, 0xFF, GG_HSIZE * sizeof(unsigned));
    gg_bits_code(&b, clr, csize);
    prefix = px[0];
    for (i = 1; i < n; i++) {
        unsigned c = px[i], key = (prefix << 8) | c, h = (key * 2654435761u) % GG_HSIZE;
        while (hkey[h] != 0xFFFFFFFFu && hkey[h] != key) { h = h + 1u == GG_HSIZE ? 0u : h + 1u; }
        if (hkey[h] == key) { prefix = hval[h]; continue; }
        gg_bits_code(&b, prefix, csize);
        hkey[h] = key;
        hval[h] = (unsigned short)next;
        if (next >= (1u << csize)) { csize++; } /* der eben vergebene Code braucht ab jetzt csize Bit */
        if (next == 4095u) { /* Tabelle voll: Clear, neu beginnen */
            gg_bits_code(&b, clr, csize);
            memset(hkey, 0xFF, GG_HSIZE * sizeof(unsigned));
            csize = minsz + 1u;
            next = eoi + 1u;
        } else {
            next++;
        }
        prefix = c;
    }
    gg_bits_code(&b, prefix, csize);
    gg_bits_code(&b, eoi, csize);
    gg_bits_end(&b);
    return b.ok;
}

static int gg_encode(const unsigned char *const *frames, unsigned n, unsigned w, unsigned h, unsigned delay_cs,
                     sb_gif_buf_t *out)
{
    size_t np = (size_t)w * h, i;
    unsigned *cnt = NULL, *hkey = NULL, k, x, y, ncol;
    unsigned long long (*sum)[3] = NULL;
    unsigned short *hval = NULL;
    unsigned char *lut = NULL, *idx = NULL, *sub = NULL, pal[256][3];
    int ok = 0;
    if (!frames || !n || !w || !h || w > 65535u || h > 65535u) { return 0; }
    cnt = (unsigned *)calloc(GG_NBIN, sizeof(unsigned));
    sum = (unsigned long long (*)[3])calloc(GG_NBIN, sizeof *sum);
    lut = (unsigned char *)malloc(GG_NBIN);
    idx = (unsigned char *)malloc(np * 2u); /* aktuelles + vorheriges Indexbild */
    sub = (unsigned char *)malloc(np);
    hkey = (unsigned *)malloc(GG_HSIZE * sizeof(unsigned));
    hval = (unsigned short *)malloc(GG_HSIZE * sizeof(unsigned short));
    if (!cnt || !sum || !lut || !idx || !sub || !hkey || !hval) { goto done; }
    /* Histogramm aller Bilder (Zaehler je Bin begrenzt: Gewicht genuegt) */
    for (k = 0; k < n; k++) {
        const unsigned char *f = frames[k];
        for (i = 0; i < np; i++) {
            unsigned r = f[i * 3u], g = f[i * 3u + 1u], bl = f[i * 3u + 2u];
            unsigned bin = (r >> 3) | ((g >> 3) << 5) | ((bl >> 3) << 10);
            if (cnt[bin] < 0xFFFFFFF0u) { cnt[bin]++; }
            sum[bin][0] += r; sum[bin][1] += g; sum[bin][2] += bl;
        }
    }
    ncol = gg_palette(cnt, (const unsigned long long (*)[3])sum, pal);
    if (!ncol) { goto done; }
    for (i = 0; i < GG_NBIN; i++) { /* naechste Palettenfarbe je Bin-Mitte */
        int r = (int)((i & 31u) << 3) + 4, g = (int)(((i >> 5) & 31u) << 3) + 4, bl = (int)(((i >> 10) & 31u) << 3) + 4;
        unsigned best = 0, bd = 0xFFFFFFFFu;
        for (k = 0; k < ncol; k++) {
            int dr = r - pal[k][0], dg = g - pal[k][1], db = bl - pal[k][2];
            unsigned d = (unsigned)(2 * dr * dr + 4 * dg * dg + db * db);
            if (d < bd) { bd = d; best = k; }
        }
        lut[i] = (unsigned char)best;
    }
    /* Kopf: GIF89a, logischer Bildschirm mit globaler Palette (256 Eintraege), Endlosschleife */
    ok = gg_put(out, "GIF89a", 6) && gg_u16(out, w) && gg_u16(out, h) && gg_u8(out, 0xF7) && gg_u8(out, 0) && gg_u8(out, 0) &&
         gg_put(out, pal, 768) && gg_u8(out, 0x21) && gg_u8(out, 0xFF) && gg_u8(out, 11) && gg_put(out, "NETSCAPE2.0", 11) &&
         gg_u8(out, 3) && gg_u8(out, 1) && gg_u16(out, 0) && gg_u8(out, 0);
    for (k = 0; k < n && ok; k++) {
        unsigned char *cur = idx + (size_t)(k & 1u) * np, *prev = idx + (size_t)((k + 1u) & 1u) * np;
        const unsigned char *f = frames[k];
        unsigned x0 = 0, y0 = 0, x1 = w, y1 = h; /* Rechteck [x0,x1) x [y0,y1) */
        size_t m = 0;
        for (y = 0; y < h; y++) { /* geordnetes Dithering -> Index */
            for (x = 0; x < w; x++) {
                const unsigned char *p = f + ((size_t)y * w + x) * 3u;
                int d = (int)kGgBayer[y & 3u][x & 3u] * 2 - 15, r = p[0] + d, g = p[1] + d, bl = p[2] + d;
                r = r < 0 ? 0 : r > 255 ? 255 : r;
                g = g < 0 ? 0 : g > 255 ? 255 : g;
                bl = bl < 0 ? 0 : bl > 255 ? 255 : bl;
                cur[(size_t)y * w + x] = lut[(r >> 3) | ((g >> 3) << 5) | ((bl >> 3) << 10)];
            }
        }
        if (k > 0) { /* nur das geaenderte Rechteck; Gleiches darin transparent */
            x0 = w; y0 = h; x1 = 0; y1 = 0;
            for (y = 0; y < h; y++) {
                const unsigned char *a = cur + (size_t)y * w, *b = prev + (size_t)y * w;
                for (x = 0; x < w; x++) {
                    if (a[x] != b[x]) {
                        if (x < x0) { x0 = x; }
                        if (x >= x1) { x1 = x + 1u; }
                        if (y < y0) { y0 = y; }
                        y1 = y + 1u;
                    }
                }
            }
            if (x1 <= x0 || y1 <= y0) { x0 = 0; y0 = 0; x1 = 1; y1 = 1; } /* unveraendert: 1 transparentes Pixel */
        }
        for (y = y0; y < y1; y++) {
            for (x = x0; x < x1; x++) {
                size_t o = (size_t)y * w + x;
                sub[m++] = (k > 0 && cur[o] == prev[o]) ? (unsigned char)GG_TRANS : cur[o];
            }
        }
        /* Grafiksteuerung: Entsorgung 1 (nicht entsorgen), Transparenz ab Bild 1, Dauer */
        ok = gg_u8(out, 0x21) && gg_u8(out, 0xF9) && gg_u8(out, 4) && gg_u8(out, (1u << 2) | (k > 0 ? 1u : 0u)) &&
             gg_u16(out, delay_cs) && gg_u8(out, GG_TRANS) && gg_u8(out, 0);
        ok = ok && gg_u8(out, 0x2C) && gg_u16(out, x0) && gg_u16(out, y0) && gg_u16(out, x1 - x0) && gg_u16(out, y1 - y0) &&
             gg_u8(out, 0);
        ok = ok && gg_lzw(out, sub, m, hkey, hval);
    }
    ok = ok && gg_u8(out, 0x3B) && gg_flush(out);
done:
    free(cnt);
    free(sum);
    free(lut);
    free(idx);
    free(sub);
    free(hkey);
    free(hval);
    if (!ok) { sb_gif_free(out); }
    return ok;
}

int sb_gif_encode(const unsigned char *const *frames, unsigned n, unsigned w, unsigned h, unsigned delay_cs,
                  sb_gif_buf_t *out)
{
    if (!out) { return 0; }
    memset(out, 0, sizeof *out);
    return gg_encode(frames, n, w, h, delay_cs, out);
}

int sb_gif_encode_file(const unsigned char *const *frames, unsigned n, unsigned w, unsigned h, unsigned delay_cs,
                       void *f, size_t *bytes)
{
    sb_gif_buf_t b;
    int ok;
    if (bytes) { *bytes = 0; }
    if (!f) { return 0; }
    memset(&b, 0, sizeof b);
    b.sink = f;
    ok = gg_encode(frames, n, w, h, delay_cs, &b);
    if (bytes) { *bytes = b.total; }
    sb_gif_free(&b);
    return ok;
}

void sb_gif_downscale32_ref(const unsigned char *src, size_t pitch, int bgra, unsigned sx, unsigned sy, unsigned sw,
                        unsigned sh, unsigned char *dst, unsigned dw, unsigned dh)
{
    unsigned x, y, ri = bgra ? 2u : 0u, bi = bgra ? 0u : 2u;
    if (dw == sw && dh == sh) { /* W871 Full: 1:1 */
        for (y = 0; y < dh; y++) {
            const unsigned char *p = src + (size_t)(sy + y) * pitch + (size_t)sx * 4u;
            unsigned char *q = dst + (size_t)y * dw * 3u;
            for (x = 0; x < dw; x++, p += 4, q += 3) { q[0] = p[ri]; q[1] = p[1]; q[2] = p[bi]; }
        }
        return;
    }
    for (y = 0; y < dh; y++) {
        unsigned ya = sy + (unsigned)((unsigned long long)y * sh / dh), yb = sy + (unsigned)((unsigned long long)(y + 1u) * sh / dh);
        if (yb <= ya) { yb = ya + 1u; }
        for (x = 0; x < dw; x++) {
            unsigned xa = sx + (unsigned)((unsigned long long)x * sw / dw), xb = sx + (unsigned)((unsigned long long)(x + 1u) * sw / dw);
            unsigned long s[3] = { 0, 0, 0 }, nn = 0;
            unsigned yy, xx;
            if (xb <= xa) { xb = xa + 1u; }
            for (yy = ya; yy < yb; yy++) {
                const unsigned char *p = src + (size_t)yy * pitch + (size_t)xa * 4u;
                for (xx = xa; xx < xb; xx++, p += 4) { s[0] += p[ri]; s[1] += p[1]; s[2] += p[bi]; nn++; }
            }
            dst[((size_t)y * dw + x) * 3u + 0u] = (unsigned char)((s[0] + nn / 2u) / nn);
            dst[((size_t)y * dw + x) * 3u + 1u] = (unsigned char)((s[1] + nn / 2u) / nn);
            dst[((size_t)y * dw + x) * 3u + 2u] = (unsigned char)((s[2] + nn / 2u) / nn);
        }
    }
}

/* W871: schnelle Fassung - Spaltengrenzen einmal je Aufruf, je Quellzeile Praefixsummen (Kastensumme = S[xb] - S[xa],
 * ohne Schleife je Ausgabepixel), Mittel per Kehrwert (__emulu) statt Division; Ergebnis bitgleich zu
 * sb_gif_downscale32_ref (exakt, solange die Kastenflaeche < 4096 ist; sonst Division). */
void sb_gif_downscale32(const unsigned char *src, size_t pitch, int bgra, unsigned sx, unsigned sy, unsigned sw,
                        unsigned sh, unsigned char *dst, unsigned dw, unsigned dh)
{
    unsigned x, y, ri = bgra ? 2u : 0u, bi = bgra ? 0u : 2u, maxc = 0, maxr = 0;
    unsigned *xa, *xb, *inv = NULL, *pre, *acc;
    if (dw == sw && dh == sh) { sb_gif_downscale32_ref(src, pitch, bgra, sx, sy, sw, sh, dst, dw, dh); return; }
    xa = (unsigned *)malloc(((size_t)dw * 5u + (size_t)(sw + 1u) * 3u) * sizeof(unsigned));
    if (!xa) { sb_gif_downscale32_ref(src, pitch, bgra, sx, sy, sw, sh, dst, dw, dh); return; }
    xb = xa + dw;
    acc = xb + dw;           /* dw * 3 Kastensummen der Ausgabezeile */
    pre = acc + (size_t)dw * 3u; /* (sw + 1) * 3 Praefixsummen einer Quellzeile */
    for (x = 0; x < dw; x++) { /* relativ zu sx */
        xa[x] = (unsigned)((unsigned long long)x * sw / dw);
        xb[x] = (unsigned)((unsigned long long)(x + 1u) * sw / dw);
        if (xb[x] <= xa[x]) { xb[x] = xa[x] + 1u; }
        if (xb[x] > sw) { xb[x] = sw; } /* nur bei dw > sw (nicht genutzt) */
        if (xb[x] - xa[x] > maxc) { maxc = xb[x] - xa[x]; }
    }
    for (y = 0; y < dh; y++) {
        unsigned ya = (unsigned)((unsigned long long)y * sh / dh), yb = (unsigned)((unsigned long long)(y + 1u) * sh / dh);
        if (yb <= ya) { yb = ya + 1u; }
        if (yb - ya > maxr) { maxr = yb - ya; }
    }
    if (maxc * maxr < 4096u) { /* inv[n] = ceil(2^32 / n), n >= 2 */
        inv = (unsigned *)malloc((size_t)(maxc * maxr + 1u) * sizeof(unsigned));
        if (inv) {
            unsigned k;
            inv[0] = inv[1] = 0;
            for (k = 2; k <= maxc * maxr; k++) { inv[k] = (unsigned)(0xFFFFFFFFu / k) + 1u; }
        }
    }
    pre[0] = pre[1] = pre[2] = 0;
    for (y = 0; y < dh; y++) {
        unsigned ya = sy + (unsigned)((unsigned long long)y * sh / dh), yb = sy + (unsigned)((unsigned long long)(y + 1u) * sh / dh);
        unsigned char *q = dst + (size_t)y * dw * 3u;
        unsigned yy, rh;
        if (yb <= ya) { yb = ya + 1u; }
        rh = yb - ya;
        memset(acc, 0, (size_t)dw * 3u * sizeof(unsigned));
        for (yy = ya; yy < yb; yy++) {
            const unsigned *p = (const unsigned *)(src + (size_t)yy * pitch + (size_t)sx * 4u);
            unsigned s0 = 0, s1 = 0, s2 = 0, *ps = pre + 3;
            for (x = 0; x < sw; x++, ps += 3) { /* Kanal 0/1/2 der Quelle (Zuordnung R/B unten) */
                unsigned v = p[x];
                s0 += v & 0xFFu; s1 += (v >> 8) & 0xFFu; s2 += (v >> 16) & 0xFFu;
                ps[0] = s0; ps[1] = s1; ps[2] = s2;
            }
            for (x = 0; x < dw; x++) {
                const unsigned *a = pre + (size_t)xa[x] * 3u, *b = pre + (size_t)xb[x] * 3u;
                acc[x * 3u] += b[0] - a[0];
                acc[x * 3u + 1u] += b[1] - a[1];
                acc[x * 3u + 2u] += b[2] - a[2];
            }
        }
        for (x = 0; x < dw; x++, q += 3) {
            unsigned nn = (xb[x] - xa[x]) * rh, s0 = acc[x * 3u + ri], s1 = acc[x * 3u + 1u], s2 = acc[x * 3u + bi];
            if (nn == 1u) { q[0] = (unsigned char)s0; q[1] = (unsigned char)s1; q[2] = (unsigned char)s2; }
            else if (inv) {
                unsigned h = nn / 2u, iv = inv[nn];
                q[0] = (unsigned char)(__emulu(s0 + h, iv) >> 32);
                q[1] = (unsigned char)(__emulu(s1 + h, iv) >> 32);
                q[2] = (unsigned char)(__emulu(s2 + h, iv) >> 32);
            } else {
                q[0] = (unsigned char)((s0 + nn / 2u) / nn);
                q[1] = (unsigned char)((s1 + nn / 2u) / nn);
                q[2] = (unsigned char)((s2 + nn / 2u) / nn);
            }
        }
    }
    free(inv);
    free(xa);
}

void sb_gif_fit(unsigned sw, unsigned sh, unsigned max_w, unsigned max_h, unsigned *dw, unsigned *dh)
{
    double k = 1.0;
    if (!sw || !sh) { *dw = *dh = 0; return; }
    if (sh > max_h) { k = (double)max_h / (double)sh; }
    if ((double)sw * k > (double)max_w) { k = (double)max_w / (double)sw; }
    if (k >= 1.0) { *dw = sw; *dh = sh; return; } /* W871: passt -> Aufnahmegroesse unveraendert (1:1, kein Nachrechnen) */
    *dw = ((unsigned)((double)sw * k + 0.5)) & ~1u;
    *dh = ((unsigned)((double)sh * k + 0.5)) & ~1u;
    if (*dw < 2u) { *dw = 2u; }
    if (*dh < 2u) { *dh = 2u; }
}

void sb_gif_stage_box(int size, unsigned *max_w, unsigned *max_h)
{
    unsigned h;
    if (size <= 0) { *max_w = *max_h = 65535u; return; }
    h = size < 120 ? 120u : size > 65535 ? 65535u : (unsigned)size;
    *max_h = h;
    *max_w = ((unsigned)((unsigned long long)h * 16u / 9u)) & ~1u;
    if (*max_w > 65535u) { *max_w = 65534u; }
}

int sb_gif_mem_fit(unsigned *w, unsigned *h, unsigned n, size_t budget)
{
    unsigned long long need = (unsigned long long)*w * *h * 3u * (n ? n : 1u);
    unsigned sw = *w, sh = *h, mw, mh;
    double k;
    if (need <= budget || !sw || !sh) { return 0; }
    k = sqrt((double)budget / (double)need);
    mw = (unsigned)((double)sw * k);
    mh = (unsigned)((double)sh * k);
    for (;;) { /* Rundung: sicher unter der Grenze */
        sb_gif_fit(sw, sh, mw ? mw : 2u, mh ? mh : 2u, w, h);
        if ((unsigned long long)*w * *h * 3u * (n ? n : 1u) <= budget || (*w <= 2u && *h <= 2u)) { break; }
        mw = mw > 2u ? mw - 2u : 2u;
        mh = mh > 2u ? mh - 2u : 2u;
    }
    return 1;
}
