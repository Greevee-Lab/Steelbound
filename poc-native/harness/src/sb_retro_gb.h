#pragma once
/* sb_retro_gb.h - W673 SB-EXTRAS-TUNE: Farbabbildung des Game-Boy-Looks (fx_retro=2), eine Quelle fuer
 *  - den GPU-Pass (render_retro_core.h baut die HLSL-Zeilen aus denselben Konstanten),
 *  - die CPU-Referenz im render_selftest (Fall RETRO666) und
 *  - die Launcher-Vorschau (Testbild, launcher_gui_iface.c).
 *
 * W666 bildete auf 4 reine DMG-Gruentoene ab: im Einsatz verschwammen Cockpit-Instrumente und Aussenwelt zu
 * gruenen Flaechen (Nutzer 1.12.). Jetzt "alter Handheld mit begrenzter Palette":
 *  1. Zellhelligkeit l0 (BT.601) -> Kurve l = l0^0,6 (hebt die dunkle Halle auf mehrere Stufen, laesst
 *     helle Aussenwelt/Himmel gestuft statt ausgebrannt; die W666-Kurve l*1,25/(l+0,25) drueckte alles ueber
 *     0,4 in die oberste Stufe).
 *  2. Kontur: ist eine Nachbarzelle (4er-Nachbarschaft) um mehr als SB_RETRO_GB_EDGE heller, wird die Zelle
 *     eine Stufe dunkler -> klare, eine Zelle breite Umrisse an der dunklen Seite (Ziffern, Zeiger, Rahmen).
 *  3. 8 Helligkeitsstufen, Ordered Dithering 4x4 mit 35 % Amplitude (Verlaeufe gestuft, Flaechen ruhig).
 *  4. Stufenfarbe: Verlauf dunkel -> hell (beide nur leicht gruen) plus Gruenstich in den Mitten
 *     (4t(1-t), am staerksten bei halber Helligkeit) - erkennbar "Game Boy", aber nicht nur Gruen.
 *  5. Restfarbe: Chroma der Quelle (s - l0) zu 60 %, in den Tiefen nur 35 % davon (dunkle Flaechen rauschen
 *     nicht bunt) - Warnlampen, Karte, Gegner behalten ihren Farbton.
 *  6. Ausgabe auf 15-Bit-Farbe (5 Bit je Kanal, wie der Game Boy Color) gerundet.
 * Werte als HLSL-taugliche Literale (auch fuer die Stringbildung in render_retro_core.h). ASCII only. */
#include <math.h>

#define SB_RETRO_GB_GAMMA 0.6         /* Helligkeitskurve l = l0^GAMMA */
#define SB_RETRO_GB_EDGE 0.1          /* Kontur: Nachbar heller um mehr als dies (nach der Kurve) */
#define SB_RETRO_GB_LEVELS 8.0        /* Helligkeitsstufen */
#define SB_RETRO_GB_DITHER 0.35       /* Dither-Amplitude in Stufen */
#define SB_RETRO_GB_DARK 12.0, 20.0, 14.0     /* Stufe 0 (8 Bit) */
#define SB_RETRO_GB_LIGHT 232.0, 238.0, 204.0 /* oberste Stufe (8 Bit) */
#define SB_RETRO_GB_MID -6.0, 12.0, -14.0     /* Gruenstich bei halber Helligkeit (8 Bit, x 4t(1-t)) */
#define SB_RETRO_GB_SAT 0.6           /* Anteil Restfarbe (hellste Stufe) */
#define SB_RETRO_GB_SAT_DARK 0.35     /* Restfarbe in Stufe 0 relativ zu SAT (linear bis 1 in der hellsten) */
#define SB_RETRO_GB_QUANT 31.0        /* Ausgabestufen je Kanal (15-Bit-Farbe) */

static const float kSbRetroGbLum[3] = { 0.299f, 0.587f, 0.114f };

/* Helligkeit nach der Kurve (s = Zellmittel 0..1) */
static __inline float sb_retro_gb_lum(const float s[3])
{
    float l0 = kSbRetroGbLum[0] * s[0] + kSbRetroGbLum[1] * s[1] + kSbRetroGbLum[2] * s[2];
    return powf(l0 < 0.0f ? 0.0f : l0, (float)SB_RETRO_GB_GAMMA);
}

/* Zellfarbe: s = Zellmittel (0..1), lnb = hellste Nachbarzelle nach der Kurve (sb_retro_gb_lum, < 0 = keine
 * Kontur), b = Bayer-Schwelle (0..1, (kB + 0,5) / 16). o = Ausgabe 0..1 auf dem 15-Bit-Raster. */
static __inline void sb_retro_gb_map(const float s[3], float lnb, float b, float o[3])
{
    static const float dark[3] = { SB_RETRO_GB_DARK }, light[3] = { SB_RETRO_GB_LIGHT }, mid[3] = { SB_RETRO_GB_MID };
    const float n1 = (float)SB_RETRO_GB_LEVELS - 1.0f;
    float l0 = kSbRetroGbLum[0] * s[0] + kSbRetroGbLum[1] * s[1] + kSbRetroGbLum[2] * s[2];
    float l = sb_retro_gb_lum(s), k, t, sat;
    int c;
    if (lnb - l > (float)SB_RETRO_GB_EDGE) { l -= 1.0f / n1; }
    k = floorf(l * n1 + 0.5f + (b - 0.5f) * (float)SB_RETRO_GB_DITHER);
    k = k < 0.0f ? 0.0f : k > n1 ? n1 : k;
    t = k / n1;
    sat = (float)SB_RETRO_GB_SAT * ((float)SB_RETRO_GB_SAT_DARK + (1.0f - (float)SB_RETRO_GB_SAT_DARK) * t);
    for (c = 0; c < 3; c++) {
        float v = (dark[c] + (light[c] - dark[c]) * t + mid[c] * 4.0f * t * (1.0f - t)) / 255.0f + (s[c] - l0) * sat;
        v = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
        o[c] = floorf(v * (float)SB_RETRO_GB_QUANT + 0.5f) / (float)SB_RETRO_GB_QUANT;
    }
}
