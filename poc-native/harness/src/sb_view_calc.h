/* sb_view_calc.h - W595 VIEW-DIST: reine Rechnung fuer Sichtweite, Nebel-Ende und Sonne (ohne Abhaengigkeiten,
 * auch render_selftest "VIEWCALC"). Quelltext ASCII.
 *
 * Steel Battalion (Werte aus der Retail-XBE, W579 + W595):
 *  - Fernebene Hauptkamera [0x354688] = 230u, Nebenkamera (FRONT VIEW) [0x351584] = 184u, Nahebene 0,1u
 *    (D3DXMatrixPerspectiveFovLH je Bild aus diesen Globals).
 *  - Radius der Sicht-Zellenkarte .rdata 0x260054 = 52 Zellen a 5u (Karte 128x128 um die eigene Position -> hoechstens
 *    63 Zellen).
 *  - Nebel linear START/END (Hauptpfad) und START SUB/END SUB aus der Stage-Datei.
 *  - Sonne: Azimut/Elevation in Radiant (Stage-Feld DIRCTION Y/X), Licht, Schatten, Sonne und Linsenreflex folgen.
 *
 * Sichtweite pct (100 = Original): Fernebenen x pct/100, Zellenkarte so, dass sie die neue Fernebene + 30u Rand
 * (wie im Original: 260u fuer 230u) abdeckt, hoechstens 63. Nebel:
 *  - fog = 0 (Auto): START/END x pct/100 - dieselbe Nebeldichte am Horizont wie im Original (Nutzer: "Weitsicht nur
 *    mit Nebel", Horizont geht weich in Nebel ueber).
 *  - fog = 30..200: END = Fernebene x fog/100 (100 = der Nebel deckt genau an der Sichtgrenze), START im selben
 *    Verhaeltnis wie in der Stage-Datei.
 * Himmelskuppel (Z-Test aus): Tiefe x sbv_zclip_scale -> Schnitt an der Original-Fernebene (s. sb_view.c). */
#ifndef SB_VIEW_CALC_H
#define SB_VIEW_CALC_H

#include <math.h>

#define SBV_NEAR 0.1f
#define SBV_MAX_SB 150   /* Steel Battalion: 345u; ueber 130 % mit Kartenversatz (W614, Grenztest BERICHT_M2) */
#define SBV_MAX_LOC 150  /* Line of Contact: Nebel/Sichtkarte x 1,5, CLIP EX nach Bedarf (W595, BERICHT_M2) */
#define SBV_CELL_MAX 63.0f
#define SBV_CELL_MARGIN 30.0f
#define SBV_CELL_SIZE 5.0f
/* W614: Ueber SBV_EXT_FROM % reicht die Karte (128 x 128 um die Kamera, hoechstens 63 Zellen) nicht mehr. Die Faecher
 * liegen aber fast ganz vor der Kamera: Die Karte wird um ganze Zellen in Blickrichtung verschoben (Kartenmitte =
 * Kamera-Zelle + Versatz, Faecher um den Versatz zurueck, sb_viewmap.c). Damit passen Faecher bis SBV_CELL_MAX_EXT. */
#define SBV_EXT_FROM 130
#define SBV_CELL_MAX_EXT 80.0f
#define SBV_MAP_LO 2.0f   /* Faecher nach dem Versatz innerhalb [LO, HI] Pixel (Original: 12..116) */
#define SBV_MAP_HI 126.0f

typedef struct {
    float far_main, far_sub, cell; /* Fernebenen (u), Zellen-Radius */
    float fs, fe, fss, fes;        /* Nebel START/END, START SUB/END SUB */
} sbv_view_t;

static __inline int sbv_clamp_pct(int pct, int maxp)
{
    return pct < 100 ? 100 : pct > maxp ? maxp : pct;
}

static __inline int sbv_clamp_fog(int fog)
{
    return fog <= 0 ? 0 : fog < 30 ? 30 : fog > 200 ? 200 : fog;
}

/* Nebel eines Pfads: (s, e) Original, fnew neue Fernebene, k Faktor */
static __inline void sbv_fog(float s, float e, float fnew, float k, int fog, float *os, float *oe)
{
    if (fog <= 0) { *os = s * k; *oe = e * k; return; }
    *oe = fnew * (float)fog / 100.0f;
    *os = (e > 0.0f && s < e) ? s * (*oe / e) : s;
}

/* Zielwerte aus den Original-Werten b. pct schon geklemmt, fog schon geklemmt (0 = Auto). */
static __inline void sbv_targets(int pct, int fog, const sbv_view_t *b, sbv_view_t *o)
{
    float k = (float)pct / 100.0f, c;
    *o = *b;
    if (pct == 100 && fog == 0) { return; }
    o->far_main = b->far_main * k;
    o->far_sub = b->far_sub * k;
    if (pct > 100) {
        c = (o->far_main + SBV_CELL_MARGIN) / SBV_CELL_SIZE;
        c = (float)(int)(c + 0.999f);
        if (c < b->cell) { c = b->cell; }
        if (c > SBV_CELL_MAX && pct <= SBV_EXT_FROM) { c = SBV_CELL_MAX; } /* bis 130 %: Original-Karte (W595) */
        if (c > SBV_CELL_MAX_EXT) { c = SBV_CELL_MAX_EXT; }                /* darueber: Kartenversatz (W614) */
        if (b->cell > SBV_CELL_MAX) { c = b->cell; } /* unbekannte Karte: nie verkleinern */
        o->cell = c;
    }
    sbv_fog(b->fs, b->fe, o->far_main, k, fog, &o->fs, &o->fe);
    sbv_fog(b->fss, b->fes, o->far_sub, k, fog, &o->fss, &o->fes);
}

/* W614: Faecher der Sicht-Zellenkarte (FUN_00030190, EU-XBE, B). Ecken in Kartenpixeln: x = sin(a) r + 64,
 * y = cos(a) r + 64 (Spalte <-> [0x35206C], Zeile <-> [0x356D50]). Je Fach: Spitze a -/+ 135 Grad (Radius 4 bzw. 2),
 * Bogen in 5 Ecken (-h, -h/2, 0, h/2, h) um die Gierung; der fuenfte ist ein Kreis (9 Ecken im 45-Grad-Abstand).
 *  1 blau  Hauptkamera  yaw     +-h_main  r_main (.rdata 0x260054, Regler)  - Gelaende/Objekte Hauptbild
 *  2 gruen FRONT VIEW   yaw_sub +-h_sub   r_sub  (.rdata 0x260050 = 40)
 *  3 rot                yaw     +-h_r     r_sub
 *  4 rot                yaw_sub +-30 Grad r_near (.rdata 0x260048 = 30)
 *  5 rot   Kreis um die Kamera            r_circ (.rdata 0x25FD98 = 10) */
typedef struct {
    float yaw, yaw_sub;                   /* [0x356FAC], [0x354F84] (rad) */
    float h_main, h_sub, h_r;             /* [0x346F34], [0x35154C], [0x346F64] (rad, Stage-Datei ETC: CLIP) */
    float r_main, r_sub, r_near, r_circ;  /* Zellen */
} sbv_fans_t;

static __inline void sbv_bb_pt(double a, double r, double bb[4])
{
    double x = sin(a) * r + 64.0, y = cos(a) * r + 64.0;
    if (x < bb[0]) { bb[0] = x; }
    if (x > bb[1]) { bb[1] = x; }
    if (y < bb[2]) { bb[2] = y; }
    if (y > bb[3]) { bb[3] = y; }
}

static __inline void sbv_bb_fan(double yaw, double h, double r, double ra, double bb[4])
{
    int k;
    sbv_bb_pt(yaw - 2.356194496, ra, bb);
    for (k = 0; k < 5; k++) { sbv_bb_pt(yaw - h + (double)k * h * 0.5, r, bb); }
    sbv_bb_pt(yaw + 2.356194496, ra, bb);
}

/* Ganzzahliger Kartenversatz (dx, dy) in Zellen, der alle fuenf Faecher in [SBV_MAP_LO, SBV_MAP_HI] legt: neue
 * Kartenmitte = Kamera-Zelle + (dx, dy), Faecher - (dx, dy). Rueckgabe 1 = passt, 0 = passt nicht ganz (Versatz
 * mittig, Rand wird abgeschnitten). bb (optional) = Huelle vor dem Versatz (minx, maxx, miny, maxy). */
static __inline int sbv_map_shift(const sbv_fans_t *f, int *dx, int *dy, double bbo[4])
{
    double bb[4] = { 1e9, -1e9, 1e9, -1e9 };
    int k, x, y;
    sbv_bb_fan(f->yaw, f->h_main, f->r_main, 4.0, bb);
    sbv_bb_fan(f->yaw_sub, f->h_sub, f->r_sub, 4.0, bb);
    sbv_bb_fan(f->yaw, f->h_r, f->r_sub, 4.0, bb);
    sbv_bb_fan(f->yaw_sub, 0.5235987902, f->r_near, 2.0, bb);
    sbv_bb_pt(f->yaw_sub - 2.356194496, 2.0, bb);
    for (k = 0; k < 9; k++) { sbv_bb_pt((double)k * 0.7853981634, f->r_circ, bb); }
    x = (int)floor((bb[0] + bb[1]) * 0.5 - 64.0 + 0.5);
    y = (int)floor((bb[2] + bb[3]) * 0.5 - 64.0 + 0.5);
    *dx = x; *dy = y;
    if (bbo) { bbo[0] = bb[0]; bbo[1] = bb[1]; bbo[2] = bb[2]; bbo[3] = bb[3]; }
    return bb[0] - x >= SBV_MAP_LO && bb[1] - x <= SBV_MAP_HI && bb[2] - y >= SBV_MAP_LO && bb[3] - y <= SBV_MAP_HI;
}

/* Tiefenfaktor fuer Draws ohne Z-Test (Himmelskuppel): z/w der neuen Projektion (Fernebene f1) x s schneidet genau bei
 * der Original-Fernebene f0: s = (1 - n/f1) / (1 - n/f0). 1 = nichts zu tun. */
static __inline float sbv_zclip_scale(float f0, float f1)
{
    if (!(f0 > SBV_NEAR * 2.0f) || !(f1 > f0)) { return 1.0f; }
    return (1.0f - SBV_NEAR / f1) / (1.0f - SBV_NEAR / f0);
}

/* Sonne: Azimut + Versatz (Grad), Elevation x elev/100, zwischen 0,02 und 1,55 rad (nie unter den Horizont/senkrecht). */
static __inline void sbv_sun(float az, float el, int azd, int elp, float *oaz, float *oel)
{
    const float pi = 3.14159265f;
    float a = az + (float)azd * pi / 180.0f, e = el * (float)elp / 100.0f;
    while (a > pi) { a -= 2.0f * pi; }
    while (a < -pi) { a += 2.0f * pi; }
    if (elp != 100) { /* Vorzeichen der Karte bleibt (SB: positiv = ueber dem Horizont) */
        float m = e < 0.0f ? -e : e;
        if (m < 0.02f) { m = 0.02f; }
        if (m > 1.55f) { m = 1.55f; }
        e = el < 0.0f ? -m : m;
    }
    *oaz = azd ? a : az;
    *oel = elp != 100 ? e : el;
}

#endif
