/* sb_atlas.h - W556 LOC-TEXPACK-2: Atlas-Kacheln der LoC-Texturen (Hash je Kachel, DDS-Zusammensetzung).
 *
 * LoC setzt seine grossen DXT-Atlanten (2048x2048) je Karte aus 1024x1024-Quadranten zusammen: die VT-Quadranten
 * (Panzerplatten in vier Tarnfarben, Waffen) sind in allen Karten gleich, die beiden anderen wechseln je Karte. Ein
 * Ersatz ueber den Hash des ganzen Atlas trifft nur genau die gedumpte Kombination. Kachel-Hash = sbt1 ueber die
 * DXT-Bloecke der Kachel, als waere sie eine eigene T x T-Textur (sb_texhash.h, Zeiger + Pitch des Atlas).
 *
 * atl_compose baut aus den Kachel-Ersatzen (je eine DDS-Datei, BCn mit Mips) eine DDS des ganzen Atlas im Speicher:
 * Kopf der ersten Kachel (Groesse/Mips angepasst), je Mip-Stufe die Blockzeilen der Kacheln nebeneinander. Nur
 * Stufen, deren Kachelkante noch >= 4 Texel ist (blockgenau). Alle Kacheln: gleiches Format, gleiche Kante.
 *
 * Nur statische Funktionen ohne Spielzustand: von sb_remaster.c und render_selftest.c benutzt. */
#ifndef SB_ATLAS_H
#define SB_ATLAS_H
#include <stdlib.h>
#include <string.h>

#define ATL_T 1024u   /* Kachelkante der LoC-Atlanten (remaster_loc_prep.py ATL_T) */
#define ATL_MAXT 16u  /* hoechstens 4 x 4 Kacheln */

/* Form eines zerlegbaren Atlas (ohne Spielpruefung): DXT, Kanten Vielfache von t, mind. 2 t, hoechstens 4 x 4. */
static int atl_shape(int kind, unsigned w, unsigned h, unsigned t)
{
    return kind == 1 && w >= 2u * t && h >= 2u * t && (w % t) == 0u && (h % t) == 0u && w / t <= 4u && h / t <= 4u;
}
/* Beginn der Kachel (tx, ty) in den DXT-Daten des Atlas (Pitch = Bytes je Blockzeile des Atlas). */
static const unsigned char *atl_tile_ptr(unsigned code, const void *pix, unsigned pitch, unsigned t, unsigned tx,
                                         unsigned ty)
{
    unsigned blk = (code == 0x0Cu) ? 8u : 16u;
    return (const unsigned char *)pix + (size_t)ty * (t / 4u) * pitch + (size_t)tx * (t / 4u) * blk;
}

typedef struct { unsigned char *d; size_t n, off; unsigned w, h, mips, bc, f10; } atl_dds_t;

static unsigned atl_u32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24); }

/* Kopf pruefen: nur BCn (Block 8/16 B), quadratisch, Kante Vielfaches von t (mind. t). */
static int atl_parse(atl_dds_t *a, unsigned t)
{
    unsigned pf, cc;
    a->off = 128;
    a->bc = 0;
    a->f10 = 0;
    if (!a->d || a->n < 128u || atl_u32(a->d) != 0x20534444u || atl_u32(a->d + 4) != 124u) { return 0; }
    a->h = atl_u32(a->d + 12);
    a->w = atl_u32(a->d + 16);
    a->mips = (atl_u32(a->d + 8) & 0x20000u) ? atl_u32(a->d + 28) : 1u;
    if (!a->mips) { a->mips = 1; }
    if (a->mips > 16u) { a->mips = 16u; }
    pf = atl_u32(a->d + 80);
    cc = atl_u32(a->d + 84);
    if (!(pf & 4u)) { return 0; }
    if (cc == 0x31545844u) { a->bc = 8; }
    else if (cc == 0x33545844u || cc == 0x32545844u || cc == 0x35545844u || cc == 0x34545844u) { a->bc = 16; }
    else if (cc == 0x30315844u) {
        if (a->n < 148u) { return 0; }
        a->f10 = atl_u32(a->d + 128);
        a->off = 148;
        if (a->f10 == 71u || a->f10 == 72u) { a->bc = 8; }
        else if (a->f10 == 74u || a->f10 == 75u || a->f10 == 77u || a->f10 == 78u || a->f10 == 98u || a->f10 == 99u) {
            a->bc = 16;
        }
    }
    return a->bc && a->w == a->h && a->w >= t && a->w <= 8192u && (a->w % t) == 0u;
}

static size_t atl_lvl(unsigned bc, unsigned e, unsigned *pitch)
{
    unsigned b = (e + 3u) / 4u;
    *pitch = b * bc;
    return (size_t)b * b * bc;
}

/* Kacheln (zeilenweise, nx * ny, je atl_parse ok) -> DDS des Atlas. 1 = ok (*out mit malloc, *outn Bytes). */
static int atl_compose(const atl_dds_t *t, unsigned nx, unsigned ny, unsigned char **out, size_t *outn,
                       unsigned *outmips)
{
    unsigned nt = nx * ny, k, lv, mips, tw, bc, cw, ch, v, pt;
    size_t total, off, toff[ATL_MAXT];
    unsigned char *buf;
    *out = NULL;
    *outn = 0;
    if (!nt || nt > ATL_MAXT) { return 0; }
    tw = t[0].w;
    bc = t[0].bc;
    mips = t[0].mips;
    for (k = 0; k < nt; k++) {
        if (!t[k].d || t[k].w != tw || t[k].bc != bc || t[k].off != t[0].off || t[k].f10 != t[0].f10 ||
            memcmp(t[k].d + 84, t[0].d + 84, 4) != 0) {
            return 0;
        }
        if (t[k].mips < mips) { mips = t[k].mips; }
    }
    for (lv = 0; lv < mips && (tw >> lv) >= 4u; lv++) {}
    mips = lv;
    if (!mips) { return 0; }
    for (k = 0; k < nt; k++) {
        size_t need = t[k].off;
        for (lv = 0; lv < mips; lv++) { need += atl_lvl(bc, tw >> lv, &pt); }
        if (need > t[k].n) { return 0; }
    }
    cw = tw * nx;
    ch = tw * ny;
    total = t[0].off;
    for (lv = 0; lv < mips; lv++) {
        unsigned bw = ((cw >> lv) + 3u) / 4u, bh = ((ch >> lv) + 3u) / 4u;
        total += (size_t)bw * bh * bc;
    }
    buf = (unsigned char *)malloc(total);
    if (!buf) { return 0; }
    memcpy(buf, t[0].d, t[0].off);
    v = ch; memcpy(buf + 12, &v, 4);
    v = cw; memcpy(buf + 16, &v, 4);
    v = mips; memcpy(buf + 28, &v, 4);
    v = atl_u32(buf + 8) | 0x20000u | 0x80000u; memcpy(buf + 8, &v, 4); /* MIPMAPCOUNT, LINEARSIZE */
    v = ((cw + 3u) / 4u) * ((ch + 3u) / 4u) * bc; memcpy(buf + 20, &v, 4);
    for (k = 0; k < nt; k++) { toff[k] = t[k].off; }
    off = t[0].off;
    for (lv = 0; lv < mips; lv++) {
        unsigned ltw = tw >> lv, brows = ltw / 4u, r, ty, tx;
        size_t tlb = atl_lvl(bc, ltw, &pt);
        for (ty = 0; ty < ny; ty++) {
            for (r = 0; r < brows; r++) {
                for (tx = 0; tx < nx; tx++) {
                    k = ty * nx + tx;
                    memcpy(buf + off, t[k].d + toff[k] + (size_t)r * pt, pt);
                    off += pt;
                }
            }
        }
        for (k = 0; k < nt; k++) { toff[k] += tlb; }
    }
    *out = buf;
    *outn = total;
    *outmips = mips;
    return 1;
}
#endif
