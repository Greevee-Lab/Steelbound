/* render_psgen.h - RENDER-QA (W77): NV2A-Register-Combiner -> HLSL-PS (rein). */
#ifndef RENDER_PSGEN_H
#define RENDER_PSGEN_H
#include <stddef.h>

typedef struct {
    unsigned nstages;
    unsigned texmode[4];
    unsigned sample_mask;   /* Stufen, die eine Textur sampeln */
    int unsupported;        /* 1 + Stufe mit nicht unterstuetztem Texturmodus */
    int final_default;      /* ABCD = EFG = 0 -> Ausgabe R0 */
    int uses_fog;
    unsigned cmul[8];       /* Bit 0/1: C0/C1 der Stufe multiplikativ benutzt (Partner != 1) */
} rqp_info_t;

/* d = 60 DWORDs D3DPIXELSHADERDEF. PS-Konstantenpuffer b4:
 * pc0[8], pc1[8], fc0, fc1, fogc, tsc[4] (xy = Koordinatenskala, z = Textur
 * vorhanden), pflags. Rueckgabe 1 = ok, 0 = nicht unterstuetzt/zu lang. */
extern int g_rqp_nan_mark; /* W302: nicht endliche Ausgabe magenta (DIAG) */
/* FIX(W779) aa_centroid: alle interpolierten PS-Eingaenge (Farben, uv, t0..t3, Nebel; gleiche Interpolation, damit die
 * Register-Packung zur VS-Ausgabe passt) am Schwerpunkt der bedeckten Samples interpolieren.
 * Mit MSAA laeuft der Pixelshader einmal je Pixel; ohne centroid an der Pixelmitte, die bei Randpixeln ausserhalb
 * des Polygons liegen kann -> UV ueber den Rand hinaus extrapoliert, Abtastung im Atlas-Nachbarn (Linie am
 * Polygonrand, #215). Ohne MSAA ist die Mitte immer bedeckt: centroid = Mitte, bitgleich. Standard 1. */
extern int g_rqp_centroid;
#define RQP_TEX_INTERP(on) ((on) ? "centroid " : "")
int rqp_hlsl(const unsigned *d, unsigned stage_tex, char *buf, size_t bufn, rqp_info_t *info);

#endif /* RENDER_PSGEN_H */
