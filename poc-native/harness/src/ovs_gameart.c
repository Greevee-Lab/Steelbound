/* ovs_gameart.c - W612 SKIN-AUTHENTIC: Container, Texturen, Zeichensatz-Schrift und WAV der Spieldaten (rein, ohne
 * Spiel-/D3D-Abhaengigkeit; Beschreibung der Formate in ovs_gameart.h). */
#include "ovs_gameart.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned rd32(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24); }
static unsigned rd16(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }

int ovs_bin0_entry(const unsigned char *d, size_t n, int idx, unsigned *off, unsigned *size, unsigned *count)
{
    unsigned cnt;
    if (!d || n < 8 || memcmp(d, "BIN0", 4) != 0) return -1;
    cnt = rd32(d + 4);
    if (count) *count = cnt;
    if (idx < 0 || (unsigned)idx >= cnt || 8u + 8u * (size_t)idx + 8u > n) return -2;
    if (off) *off = rd32(d + 8 + 8 * idx);
    if (size) *size = rd32(d + 12 + 8 * idx);
    return 0;
}

int ovs_xpr_tex(const unsigned char *d, size_t n, int *w, int *h, int *fmt, unsigned *data_off)
{
    unsigned hsize, o;
    if (!d || n < 12 || memcmp(d, "XPR0", 4) != 0) return -1;
    hsize = rd32(d + 8);
    for (o = 12; o + 20 <= hsize && o + 20 <= n;) {
        unsigned common = rd32(d + o), data = rd32(d + o + 4), fmtw = rd32(d + o + 12), size = rd32(d + o + 16);
        if (common == 0xFFFFFFFFu) break;
        if (!common && !data && !fmtw && !size) { o += 4; continue; }
        if (((common >> 16) & 7u) == 4u) { /* Textur */
            int f = (int)((fmtw >> 8) & 0xFFu), ww, hh;
            if (size) {
                ww = (int)(size & 0xFFFu) + 1;
                hh = (int)((size >> 12) & 0xFFFu) + 1;
            } else {
                ww = 1 << ((fmtw >> 20) & 15u);
                hh = 1 << ((fmtw >> 24) & 15u);
            }
            if (w) *w = ww;
            if (h) *h = hh;
            if (fmt) *fmt = f;
            if (data_off) *data_off = data ? data : hsize; /* wie sbdump.parse_xpr */
            return 0;
        }
        o += 20;
    }
    return -2;
}

unsigned ovs_dxt_bytes(int w, int h, int fmt)
{
    unsigned bw = (unsigned)(w + 3) / 4u, bh = (unsigned)(h + 3) / 4u;
    if (w <= 0 || h <= 0) return 0;
    if (fmt == 0x0C) return bw * bh * 8u;
    if (fmt == 0x0E || fmt == 0x0F) return bw * bh * 16u;
    return 0;
}

static unsigned c565(unsigned c)
{
    unsigned r = (c >> 11) & 31u, g = (c >> 5) & 63u, b = c & 31u;
    r = (r << 3) | (r >> 2);
    g = (g << 2) | (g >> 4);
    b = (b << 3) | (b >> 2);
    return (r << 16) | (g << 8) | b;
}

static unsigned cmix(unsigned a, unsigned b, int wa, int wb, int div)
{
    unsigned r = 0, k;
    for (k = 0; k < 24; k += 8) r |= ((((a >> k) & 255u) * (unsigned)wa + ((b >> k) & 255u) * (unsigned)wb) / (unsigned)div) << k;
    return r;
}

int ovs_dxt_decode(const unsigned char *src, size_t n, int w, int h, int fmt, unsigned *out)
{
    int bx, by, bw = (w + 3) / 4, bh = (h + 3) / 4, x, y;
    size_t bs = fmt == 0x0C ? 8 : 16;
    if (!src || !out || !ovs_dxt_bytes(w, h, fmt) || n < ovs_dxt_bytes(w, h, fmt)) return -1;
    for (by = 0; by < bh; by++) {
        for (bx = 0; bx < bw; bx++) {
            const unsigned char *b = src + ((size_t)by * (size_t)bw + (size_t)bx) * bs, *cb = fmt == 0x0C ? b : b + 8;
            unsigned c0 = rd16(cb), c1 = rd16(cb + 2), idx = rd32(cb + 4), pal[4], a[16];
            pal[0] = c565(c0);
            pal[1] = c565(c1);
            if (fmt != 0x0C || c0 > c1) {
                pal[2] = cmix(pal[0], pal[1], 2, 1, 3);
                pal[3] = cmix(pal[0], pal[1], 1, 2, 3);
            } else {
                pal[2] = cmix(pal[0], pal[1], 1, 1, 2);
                pal[3] = 0;
            }
            for (x = 0; x < 16; x++) a[x] = 255u;
            if (fmt == 0x0C && c0 <= c1) {
                for (x = 0; x < 16; x++) if (((idx >> (2 * x)) & 3u) == 3u) a[x] = 0;
            } else if (fmt == 0x0E) { /* 4 Bit je Pixel */
                for (x = 0; x < 16; x++) { unsigned v = (b[x / 2] >> ((x & 1) * 4)) & 15u; a[x] = v * 17u; }
            } else if (fmt == 0x0F) { /* interpoliert, 3-Bit-Indizes */
                unsigned a0 = b[0], a1 = b[1], ap[8], k;
                unsigned long long bits = 0;
                for (k = 0; k < 6; k++) bits |= (unsigned long long)b[2 + k] << (8 * k);
                ap[0] = a0;
                ap[1] = a1;
                if (a0 > a1) { for (k = 2; k < 8; k++) ap[k] = ((8 - k) * a0 + (k - 1) * a1) / 7; }
                else { for (k = 2; k < 6; k++) ap[k] = ((6 - k) * a0 + (k - 1) * a1) / 5; ap[6] = 0; ap[7] = 255; }
                for (x = 0; x < 16; x++) a[x] = ap[(bits >> (3 * x)) & 7u];
            }
            for (y = 0; y < 4; y++)
                for (x = 0; x < 4; x++) {
                    int px = bx * 4 + x, py = by * 4 + y, i = y * 4 + x;
                    if (px < w && py < h) out[(size_t)py * (size_t)w + (size_t)px] = (a[i] << 24) | pal[(idx >> (2 * i)) & 3u];
                }
        }
    }
    return 0;
}

/* Deckung bilinear an (x, y) (Bildkoordinaten, Pixelmitte bei +0,5) innerhalb der Zelle */
static float sheet_a(const unsigned *p, int sw, int cx0, int cy0, int cell, float x, float y)
{
    int x0, y0, k;
    float fx, fy, v = 0.0f, wgt[4];
    int xs[4], ys[4];
    x -= 0.5f;
    y -= 0.5f;
    x0 = (int)(x < 0 ? x - 1.0f : x);
    y0 = (int)(y < 0 ? y - 1.0f : y);
    fx = x - (float)x0;
    fy = y - (float)y0;
    xs[0] = x0; ys[0] = y0; wgt[0] = (1 - fx) * (1 - fy);
    xs[1] = x0 + 1; ys[1] = y0; wgt[1] = fx * (1 - fy);
    xs[2] = x0; ys[2] = y0 + 1; wgt[2] = (1 - fx) * fy;
    xs[3] = x0 + 1; ys[3] = y0 + 1; wgt[3] = fx * fy;
    for (k = 0; k < 4; k++)
        if (xs[k] >= 0 && xs[k] < cell && ys[k] >= 0 && ys[k] < cell)
            v += wgt[k] * (float)(p[(size_t)(cy0 + ys[k]) * (size_t)sw + (size_t)(cx0 + xs[k])] >> 24);
    return v;
}

int ovs_sheet_glyph(const unsigned *bgra, int sw, int cell, int col, int row, int base, float sx, int ss, int thr, int gap,
                    int space, ovs_bglyph *g)
{
    int cx0 = col * cell, cy0 = row * cell, x, y, bx0 = cell, bx1 = -1, by0 = cell, by1 = -1, ow, oh;
    memset(g, 0, sizeof *g);
    for (y = 0; y < cell; y++)
        for (x = 0; x < cell; x++)
            if ((int)(bgra[(size_t)(cy0 + y) * (size_t)sw + (size_t)(cx0 + x)] >> 24) >= thr) {
                if (x < bx0) bx0 = x;
                if (x > bx1) bx1 = x;
                if (y < by0) by0 = y;
                if (y > by1) by1 = y;
            }
    if (bx1 < 0) { /* leer (Leerzeichen) */
        g->px = (unsigned char *)calloc(1, 1);
        if (!g->px) return -2;
        g->adv = (int)((float)space * sx * (float)ss + 0.5f);
        return 1;
    }
    ow = (int)((float)(bx1 - bx0 + 1) * sx * (float)ss + 0.5f);
    oh = (by1 - by0 + 1) * ss;
    if (ow < 1) ow = 1;
    g->px = (unsigned char *)calloc((size_t)ow * (size_t)oh, 1);
    if (!g->px) return -2;
    g->w = ow;
    g->h = oh;
    g->xo = 0;
    g->yo = (base - by0) * ss;
    g->adv = ow + (int)((float)gap * sx * (float)ss + 0.5f);
    for (y = 0; y < oh; y++)
        for (x = 0; x < ow; x++) {
            float sxp = (float)bx0 + ((float)x + 0.5f) / (sx * (float)ss), syp = (float)by0 + ((float)y + 0.5f) / (float)ss;
            g->px[y * ow + x] = (unsigned char)(sheet_a(bgra, sw, cx0, cy0, cell, sxp, syp) >= (float)thr);
        }
    return 0;
}

int ovs_sheet_font(const unsigned *bgra, int sw, int sh, int cell, int row0, int base, float sx, int ss, int thr, int gap,
                   int space, ovs_bmf_t *f)
{
    int k;
    if (!bgra || !f || cell <= 0 || ss <= 0 || sx <= 0.1f || (row0 + 6) * cell > sh || 16 * cell > sw) return -1;
    memset(f, 0, sizeof *f);
    f->cell = cell * ss;
    f->base = base * ss;
    for (k = 0; k < 95; k++)
        if (ovs_sheet_glyph(bgra, sw, cell, k % 16, row0 + k / 16, base, sx, ss, thr, gap, space, &f->g[k]) < 0) {
            ovs_bmf_free(f);
            return -2;
        }
    return f->g['A' - 0x20].px && f->g['A' - 0x20].w ? 0 : -3;
}

int ovs_wav_parse(const unsigned char *d, size_t n, const unsigned char **fmt, unsigned *fmt_len,
                  const unsigned char **data, unsigned *data_len)
{
    size_t o = 12;
    int have = 0;
    if (!d || n < 20 || memcmp(d, "RIFF", 4) != 0 || memcmp(d + 8, "WAVE", 4) != 0) return -1;
    while (o + 8 <= n) {
        unsigned len = rd32(d + o + 4);
        if ((size_t)len > n - o - 8) len = (unsigned)(n - o - 8);
        if (!memcmp(d + o, "fmt ", 4) && len >= 16) { if (fmt) *fmt = d + o + 8; if (fmt_len) *fmt_len = len; have |= 1; }
        else if (!memcmp(d + o, "data", 4)) { if (data) *data = d + o + 8; if (data_len) *data_len = len; have |= 2; }
        o += 8 + (size_t)len + (len & 1u);
    }
    return have == 3 ? 0 : -2;
}

int ovs_sfx_kind(int vk, int text, int ok_wup, int ok_wdn, int ok_pstart, int ok_btab)
{
    if (vk == 0x26 || vk == 0x28 || vk == ok_wup || vk == ok_wdn) return OVS_SFX_MOVE; /* Pfeil hoch/runter, Mausrad */
    if (vk == 0x0D) return OVS_SFX_DECIDE;                                          /* Enter (Pad A) */
    if (vk == 0x1B || vk == ok_pstart) return OVS_SFX_BACK;                         /* Esc (Pad B), Pad START */
    if (text) return -1;                                                            /* Texteingabe: Zeichen still */
    if (vk == 0x25 || vk == 0x27) return OVS_SFX_CHANGE;                            /* Wert links/rechts */
    if (vk == 0x09 || vk == ok_btab) return OVS_SFX_MOVE;                           /* Reiter/Gruppe */
    if (vk == 0x20) return OVS_SFX_DECIDE;                                          /* Leertaste */
    return -1;
}

int ovs_sfx_snk(int kind)
{
    static const int k[OVS_SFX_N] = { 1, 2, 8, 3, 4 };
    return (kind >= 0 && kind < OVS_SFX_N) ? k[kind] : -1;
}

int ovs_gameart_selftest(char *msg, size_t cap)
{
    unsigned char blk[16], bin[40], xpr[64], wav[64];
    unsigned px[16], sheet[256 * 112], off = 0, sz = 0, cnt = 0, dl = 0, fl = 0;
    const unsigned char *pf = NULL, *pd = NULL;
    int w = 0, h = 0, fmt = 0, x, y, rc = 0, step = 0;
    ovs_bmf_t f;
    /* 1: DXT1 weiss/schwarz, Indizes Zeile 0 = 0, Zeile 1 = 1, Zeile 2 = 2 (2/3 weiss), Zeile 3 = 3 (1/3) */
    step = 1;
    memset(blk, 0, sizeof blk);
    blk[0] = 0xFF; blk[1] = 0xFF; /* c0 = weiss */
    blk[4] = 0x00; blk[5] = 0x55; blk[6] = 0xAA; blk[7] = 0xFF;
    if (ovs_dxt_decode(blk, 8, 4, 4, 0x0C, px) || px[0] != 0xFFFFFFFFu || px[4] != 0xFF000000u ||
        (px[8] & 0xFFu) != 170u || (px[12] & 0xFFu) != 85u) { rc = -1; goto out; }
    /* 2: DXT3 Deckung 4 Bit (Pixel 0 = 0, Pixel 1 = 15) */
    step = 2;
    memset(blk, 0, sizeof blk);
    blk[0] = 0xF0;
    blk[8] = 0xFF; blk[9] = 0xFF;
    if (ovs_dxt_decode(blk, 16, 4, 4, 0x0E, px) || (px[0] >> 24) != 0u || (px[1] >> 24) != 255u) { rc = -2; goto out; }
    /* 3: BIN0 und XPR0 */
    step = 3;
    memset(bin, 0, sizeof bin);
    memcpy(bin, "BIN0", 4);
    bin[4] = 2;
    bin[16] = 0x34; bin[17] = 0x12; bin[20] = 0x10;
    if (ovs_bin0_entry(bin, sizeof bin, 1, &off, &sz, &cnt) || off != 0x1234u || sz != 0x10u || cnt != 2u ||
        ovs_bin0_entry(bin, sizeof bin, 2, &off, &sz, &cnt) == 0) { rc = -3; goto out; }
    memset(xpr, 0, sizeof xpr);
    memcpy(xpr, "XPR0", 4);
    xpr[8] = 48;                                  /* Kopfgroesse */
    xpr[12 + 2] = 0x04;                           /* Common: Typ Textur */
    xpr[12 + 12 + 1] = 0x0E;                      /* Format DXT3 */
    xpr[12 + 12 + 2] = 0x80;                      /* log2 Breite 8 (Bit 20-23) */
    xpr[12 + 12 + 3] = 0x07;                      /* log2 Hoehe 7 (Bit 24-27) */
    xpr[32] = 0xFF; xpr[33] = 0xFF; xpr[34] = 0xFF; xpr[35] = 0xFF;
    if (ovs_xpr_tex(xpr, sizeof xpr, &w, &h, &fmt, &off) || w != 256 || h != 128 || fmt != 0x0E || off != 48u) { rc = -4; goto out; }
    /* 4: Zeichensatz: 'H' (k = 0x28, Zeile 2, Spalte 8) aus zwei Staemmen und Querbalken, Versalien Zeile 1-11 */
    step = 4;
    memset(sheet, 0, sizeof sheet);
    for (y = 1; y <= 11; y++)
        for (x = 1; x <= 10; x++)
            if (x <= 2 || x >= 9 || y == 6) sheet[(size_t)(32 + y) * 256u + (size_t)(128 + x)] = 0xFFFFFFFFu;
    for (y = 1; y <= 11; y++) /* 'A' (Pflichtglyphe) als Block, k = 0x21 -> Zeile 2, Spalte 1 */
        for (x = 1; x <= 8; x++) sheet[(size_t)(32 + y) * 256u + (size_t)(16 + x)] = 0xFF000000u;
    if (ovs_sheet_font(sheet, 256, 112, 16, 0, 12, 1.0f, 2, 96, 1, 4, &f)) { rc = -5; goto out; }
    {
        const ovs_bglyph *g = &f.g['H' - 0x20];
        int ok = g->w == 20 && g->h == 22 && g->yo == 22 && g->adv == 22 && g->px[0] && !g->px[10] && g->px[10 * 20 + 10] &&
                 f.g[0].adv == 8 && f.cell == 32 && f.base == 24;
        ovs_bmf_free(&f);
        if (!ok) { rc = -6; goto out; }
    }
    /* 5: WAV */
    step = 5;
    memset(wav, 0, sizeof wav);
    memcpy(wav, "RIFF", 4); wav[4] = 48; memcpy(wav + 8, "WAVE", 4);
    memcpy(wav + 12, "fmt ", 4); wav[16] = 20; wav[20] = 0x69; wav[22] = 1;
    memcpy(wav + 40, "data", 4); wav[44] = 8;
    if (ovs_wav_parse(wav, 56, &pf, &fl, &pd, &dl) || fl != 20u || dl != 8u || pf != wav + 20 || pd != wav + 48) { rc = -7; goto out; }
    /* 6: Tastenarten */
    step = 6;
    if (ovs_sfx_kind(0x28, 0, 0x10001, 0x10002, 0x10003, 0x10004) != OVS_SFX_MOVE ||
        ovs_sfx_kind(0x0D, 0, 0x10001, 0x10002, 0x10003, 0x10004) != OVS_SFX_DECIDE ||
        ovs_sfx_kind(0x1B, 1, 0x10001, 0x10002, 0x10003, 0x10004) != OVS_SFX_BACK ||
        ovs_sfx_kind(0x25, 0, 0x10001, 0x10002, 0x10003, 0x10004) != OVS_SFX_CHANGE ||
        ovs_sfx_kind(0x20, 1, 0x10001, 0x10002, 0x10003, 0x10004) != -1 ||
        ovs_sfx_kind(0x10003, 0, 0x10001, 0x10002, 0x10003, 0x10004) != OVS_SFX_BACK || ovs_sfx_snk(OVS_SFX_BACK) != 3 ||
        ovs_sfx_snk(OVS_SFX_MOVE) != 1 || ovs_sfx_snk(OVS_SFX_DECIDE) != 8 || ovs_sfx_snk(OVS_SFX_ROW) != 4 ||
        ovs_sfx_snk(OVS_SFX_N) != -1) { rc = -8; goto out; }
    step = 7;
out:
    if (msg && cap) {
        if (rc) _snprintf_s(msg, cap, _TRUNCATE, "Schritt %d gescheitert (%d)", step, rc);
        else _snprintf_s(msg, cap, _TRUNCATE, "DXT1/DXT3, BIN0/XPR0, Zeichensatz-Schrift, WAV, Tastenarten ok");
    }
    return rc;
}
