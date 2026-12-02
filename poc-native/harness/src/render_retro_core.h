#pragma once
/* render_retro_core.h - W666 SB-EXTRAS: reine Teile des Retro-Looks (fx_retro), ohne D3D-Zustand.
 * Genutzt von render_retro.c (Spiel) und render_selftest.c (Faelle RETRO666: Raster, Palette, Mip-Grenze).
 *
 * Ein Vollbild-Pass auf dem gezeigten Missionsbild:
 *  PS2 (fx_retro=1): Pixelraster 640x448 auf der 4:3-Box (wie die PS2-Ausgabe 640x448 auf 4:3: leicht
 *       breite Zellen), breitere Ansicht = mehr Spalten mit gleicher Zellbreite (nie gestreckt). Je Zelle
 *       EIN Texel aus der Zellmitte (Nearest = keine Kantenglaettung, wie Rendern in 640x448), danach
 *       16-Bit-Farbe RGB565 mit 4x4-Ordered-Dithering (Bayer) im Zellraster. Optional Halbbild-Flimmern:
 *       jede zweite Rasterzeile im Wechsel je gezeigtem Bild 10 % dunkler.
 *  Game Boy (fx_retro=2): Raster 320x240 auf der 4:3-Box (quadratische Zellen). Das echte Geraet hat 144
 *       Zeilen; 240 = genau die halbe Spielaufloesung 640x480, jede Zelle deckt 2x2 Original-Pixel - Ziffern,
 *       Balken und Zeiger der Monitore/des HUD bleiben erkennbar (mit 216 Zeilen zerfiel die Schrift, Bildprobe
 *       W666). Zellmittel aus 4 Abtastungen (Striche zerfallen nicht zu Einzelpunkten), dazu die Zellmittel der
 *       4 Nachbarzellen fuer die Kontur. Farbabbildung (W673: 8 Stufen, Kontur, Gruenstich, Restfarbe, 15 Bit
 *       statt 4 DMG-Gruentoenen): sb_retro_gb.h. Nur in der 4:3-Box, ausserhalb schwarze Balken (das Geraet
 *       kennt kein Breitbild; nie gestreckt).
 * Spieltexturen (beide Looks): hoechstens sb_retro_tex_cap(Look) px ueber die Mip-Kette (Ansicht ab einer
 * kleineren Stufe; ohne Mip-Kette unveraendert, Render-Targets nie).
 *  PS2 256 px (W673): 4 MB eDRAM fuer Bild-/Z-Puffer und Texturen, typische Spieltexturen 128x128 bis
 *       256x256 (meist mit 4-/8-Bit-Palette). W666 nahm 128 px: Monitorschrift und Instrumente wurden breiig,
 *       weicher als ein PS2-Spiel aussah. 256 px haelt den "alt"-Eindruck (deutlich unter den Originaltexturen).
 *  Game Boy 128 px: bei 320x240 Zellen nicht von groesseren Stufen zu unterscheiden.
 * ASCII only. */

enum { SB_RETRO_OFF = 0, SB_RETRO_PS2 = 1, SB_RETRO_GB = 2 };

#define SB_RETRO_PS2_W 640     /* Spalten auf einer 4:3-Box */
#define SB_RETRO_PS2_H 448     /* Zeilen */
#define SB_RETRO_GB_W 320
#define SB_RETRO_GB_H 240
#define SB_RETRO_PS2_TEX_MAX 256u /* groesste Texturkante (px) im PS2-Look */
#define SB_RETRO_GB_TEX_MAX 128u  /* groesste Texturkante (px) im Game-Boy-Look */

#include "sb_retro_gb.h" /* W673: Farbabbildung Game Boy */

/* groesste Texturkante (px) des Looks */
static unsigned sb_retro_tex_cap(int mode)
{
    return mode == SB_RETRO_GB ? SB_RETRO_GB_TEX_MAX : SB_RETRO_PS2_TEX_MAX;
}

/* Zellraster in Ziel-Pixeln: Ursprung = Ecke der 4:3-Box, Zellgroesse aus der Boxhoehe (Breite folgt dem
 * 4:3-Verhaeltnis des Rasters, damit breitere Ansichten nicht gestreckt werden). Zellen nie kleiner als 1 px. */
typedef struct {
    float x0, y0, cw, ch;
} sb_retro_grid_t;

static void sb_retro_grid(int mode, float bx, float by, float bh, sb_retro_grid_t *g)
{
    float gw = mode == SB_RETRO_GB ? (float)SB_RETRO_GB_W : (float)SB_RETRO_PS2_W;
    float gh = mode == SB_RETRO_GB ? (float)SB_RETRO_GB_H : (float)SB_RETRO_PS2_H;
    g->x0 = bx;
    g->y0 = by;
    g->ch = bh / gh;
    g->cw = bh * (4.0f / 3.0f) / gw;
    if (g->ch < 1.0f) { g->ch = 1.0f; }
    if (g->cw < 1.0f) { g->cw = 1.0f; }
}

/* Mip-Stufen, die eine Textur (Kanten w x h der obersten Stufe, levels Stufen) uebergeht, damit keine Kante
 * groesser als cap ist; nie mehr als levels - 1 (ohne Mip-Kette: 0 = unveraendert). */
static unsigned sb_retro_mip_skip(unsigned w, unsigned h, unsigned levels, unsigned cap)
{
    unsigned k = 0;
    while (k + 1u < levels && ((w >> k) > cap || (h >> k) > cap)) { k++; }
    return k;
}

/* Konstanten aus sb_retro_gb.h als HLSL-Text (variadisch: Farbwerte enthalten Kommas) */
#define SB_RETRO_S_(...) #__VA_ARGS__
#define SB_RETRO_S(...) SB_RETRO_S_(__VA_ARGS__)

static const char kSbRetroVS[] =
    "struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
    "O main(uint id : SV_VertexID) { O o; float2 t = float2((id << 1) & 2, id & 2);\n"
    "  o.uv = t; o.p = float4(t.x * 2.0 - 1.0, 1.0 - t.y * 2.0, 0.0, 1.0); return o; }\n";

/* b0: g = Raster (x0, y0, Zellbreite, Zellhoehe) in Ziel-Pixeln; m.x = Look (1 PS2, 2 GB),
 * m.y = Halbbild-Paritaet (0/1, < 0 = kein Flimmern), m.zw = Groesse der Quelle (t0, Kopie des Ziels),
 * bx = 4:3-Box (x0, y0, x1, y1) in Ziel-Pixeln (GB: ausserhalb schwarz). */
static const char kSbRetroPS[] =
    "cbuffer P : register(b0) { float4 g; float4 m; float4 bx; };\n"
    "Texture2D t0 : register(t0);\n"
    "static const float kB[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };\n"
    "float3 tap(float2 p) { int2 q = int2(clamp(floor(p), float2(0.0, 0.0), m.zw - 1.0)); return t0.Load(int3(q, 0)).rgb; }\n"
    /* Game Boy (sb_retro_gb.h): Zellmittel aus 4 Abtastungen um die Zellmitte p */
    "float3 cell(float2 p) { float2 q = g.zw * 0.25;\n"
    "  return saturate((tap(p - q) + tap(p + float2(q.x, -q.y)) + tap(p + float2(-q.x, q.y)) + tap(p + q)) * 0.25); }\n"
    "static const float3 kLum = float3(0.299, 0.587, 0.114);\n"
    "static const float kGamma = " SB_RETRO_S(SB_RETRO_GB_GAMMA) ", kEdge = " SB_RETRO_S(SB_RETRO_GB_EDGE) ";\n"
    "static const float kLevels = " SB_RETRO_S(SB_RETRO_GB_LEVELS) ", kDither = " SB_RETRO_S(SB_RETRO_GB_DITHER) ";\n"
    "static const float3 kDark = float3(" SB_RETRO_S(SB_RETRO_GB_DARK) "), kLight = float3(" SB_RETRO_S(SB_RETRO_GB_LIGHT) ");\n"
    "static const float3 kMid = float3(" SB_RETRO_S(SB_RETRO_GB_MID) ");\n"
    "static const float kSat = " SB_RETRO_S(SB_RETRO_GB_SAT) ", kSatDark = " SB_RETRO_S(SB_RETRO_GB_SAT_DARK) ";\n"
    "static const float kQuant = " SB_RETRO_S(SB_RETRO_GB_QUANT) ";\n"
    "float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {\n"
    "  float2 c = floor((pos.xy - g.xy) / g.zw);\n"
    "  float2 ctr = g.xy + (c + 0.5) * g.zw;\n"
    "  float2 d4 = c - 4.0 * floor(c * 0.25);\n"
    "  float b = (kB[(int)d4.y * 4 + (int)d4.x] + 0.5) / 16.0;\n"
    "  float3 o;\n"
    "  if (m.x < 1.5) {\n"
    "    float3 s = saturate(tap(ctr));\n"
    "    o = floor(s * float3(31.0, 63.0, 31.0) + b) / float3(31.0, 63.0, 31.0);\n"
    "    if (m.y >= 0.0 && abs(c.y - 2.0 * floor(c.y * 0.5) - m.y) < 0.5) o *= 0.9;\n"
    "  } else {\n"
    "    if (any(pos.xy < bx.xy) || any(pos.xy >= bx.zw)) return float4(0.0, 0.0, 0.0, 1.0);\n"
    "    float3 s = cell(ctr);\n"
    "    float l0 = dot(s, kLum), l = pow(l0, kGamma);\n"
    "    float ln = max(max(dot(cell(ctr + float2(g.z, 0.0)), kLum), dot(cell(ctr - float2(g.z, 0.0)), kLum)),\n"
    "                   max(dot(cell(ctr + float2(0.0, g.w)), kLum), dot(cell(ctr - float2(0.0, g.w)), kLum)));\n"
    "    if (pow(ln, kGamma) - l > kEdge) l -= 1.0 / (kLevels - 1.0);\n"
    "    float k = clamp(floor(l * (kLevels - 1.0) + 0.5 + (b - 0.5) * kDither), 0.0, kLevels - 1.0);\n"
    "    float t = k / (kLevels - 1.0);\n"
    "    float sat = kSat * (kSatDark + (1.0 - kSatDark) * t);\n"
    "    o = (kDark + (kLight - kDark) * t + kMid * (4.0 * t * (1.0 - t))) / 255.0 + (s - l0) * sat;\n"
    "    o = floor(saturate(o) * kQuant + 0.5) / kQuant;\n"
    "  }\n"
    "  return float4(o, 1.0); }\n";
