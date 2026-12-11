/* render_psgen.c - RENDER-QA (W77): NV2A-Register-Combiner -> HLSL-Pixelshader.
 * Rein (keine D3D-Abhaengigkeit). Eingang: D3DPIXELSHADERDEF (60 DWORDs, Xbox-
 * D3D8: PSAlphaInputs[8] 0x00, PSFinalCombinerInputsABCD 0x20, ...EFG 0x24,
 * PSConstant0[8] 0x28, PSConstant1[8] 0x48, PSAlphaOutputs[8] 0x68,
 * PSRGBInputs[8] 0x88, PSCompareMode 0xA8, PSFinalCombinerConstant0/1 0xAC/
 * 0xB0, PSRGBOutputs[8] 0xB4, PSCombinerCount 0xD4, PSTextureModes 0xD8,
 * PSDotMapping 0xDC, PSInputTexture 0xE0, PSC0Mapping 0xE4, PSC1Mapping
 * 0xE8, PSFinalCombinerConstants 0xEC).
 * Semantik (NV2A-Register-Combiner, wie NV_register_combiners + Xbox-
 * Erweiterungen; Wissen aus Khronos-Spezifikation NV_register_combiners):
 *  Register: 0 ZERO, 1 C0, 2 C1, 3 FOG (rgb = FogColor, a = Nebelfaktor),
 *   4 V0 (oD0), 5 V1 (oD1), 8-11 T0-T3, 12 R0, 13 R1, 14 V1R0_SUM, 15 EF_PROD
 *   (14/15 nur Final-Combiner). R0 = R1 = (0,0,0,1), R0.a = T0.a bzw.
 *   R1.a = T1.a bei aktiver Stufe.
 *  Eingang (8 Bit): Register 0-3, Kanal 0x10 (RGB-Teil: .aaa statt .rgb;
 *   Alpha-Teil: .a statt .b), Abbildung 0xE0: 00 max(0,x), 20 1-sat(x),
 *   40 2*max(0,x)-1, 60 1-2*max(0,x), 80 max(0,x)-0.5, A0 0.5-max(0,x),
 *   C0 x, E0 -x.
 *  Stufe i: AB = A*B (oder A.B, Bit 13), CD = C*D (oder C.D, Bit 12), SUM =
 *   AB+CD bzw. MUX (Bit 14: R0.a >= 0.5 bzw. LSB -> CD sonst AB); Ausgabe-
 *   abbildung (Bits 15-17): x, x-0.5, 2x, 2(x-0.5), 4x, 4(x-0.5), x/2,
 *   (x-0.5)/2; Ergebnisse auf [-1,1] geklemmt; Register-Nummern CD 0-3,
 *   AB 4-7, SUM 8-11; RGB-Bits 18/19 = CD/AB blau -> Alpha. Alle Eingaenge
 *   lesen den Stand vor der Stufe.
 *  Final: rgb = A*B + (1-A)*C + D, a = G; EF_PROD = E*F, V1R0_SUM = V1 + R0
 *   (Flags 0x20/0x40 Komplement, 0x80 Klemmen); Final-Eingaenge nur
 *   vorzeichenlos (sat bzw. 1-sat). ABCD = EFG = 0 -> Ausgabe R0.
 *  Konstanten: C0/C1 je Stufe (PSCombinerCount Bit 8/12 = je Stufe eigene,
 *   sonst Stufe 0), im Final-Combiner FC0/FC1.
 *  Texturmodi (5 Bit je Stufe): 0 NONE, 1 PROJECT2D, 2 PROJECT3D (als 2D),
 *   4 PASSTHRU, 5 CLIPPLANE; andere -> nicht unterstuetzt (alter Pfad). */
#include "render_psgen.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct { char *p; size_t n, o; int ovf; } rps_t;

int g_rqp_nan_mark; /* W302 AMD-ARTIFACTS: = [render] shader_nan_mark (vom Client gesetzt; Selbsttest 0) */

static void rps(rps_t *s, const char *fmt, ...)
{
    va_list ap;
    int k;
    if (s->ovf || s->o >= s->n) { s->ovf = 1; return; }
    va_start(ap, fmt);
    k = vsnprintf(s->p + s->o, s->n - s->o, fmt, ap);
    va_end(ap);
    if (k < 0 || (size_t)k >= s->n - s->o) { s->ovf = 1; return; }
    s->o += (size_t)k;
}

static const char *kReg[16] = { "ZR", "C0", "C1", "FOG", "V0", "V1", "ZR", "ZR",
                                "T0", "T1", "T2", "T3", "R0", "R1", "SUM", "PROD" };

/* Eingangsausdruck. rgb = 1: float3, sonst float. fin = Final-Combiner. */
static void rp_in(rps_t *s, unsigned code, int rgb, int fin)
{
    unsigned reg = code & 0xFu, alpha = code & 0x10u, map = code & 0xE0u;
    char b[24];
    if (rgb) { _snprintf_s(b, sizeof b, _TRUNCATE, "%s.%s", kReg[reg], alpha ? "aaa" : "rgb"); }
    else { _snprintf_s(b, sizeof b, _TRUNCATE, "%s.%s", kReg[reg], alpha ? "a" : "b"); }
    if (fin) {
        if (map == 0x20u) { rps(s, "(1.0 - saturate(%s))", b); }
        else { rps(s, "saturate(%s)", b); }
        return;
    }
    switch (map) {
    case 0x00u: rps(s, "max(%s, 0.0)", b); break;
    case 0x20u: rps(s, "(1.0 - saturate(%s))", b); break;
    case 0x40u: rps(s, "(2.0 * max(%s, 0.0) - 1.0)", b); break;
    case 0x60u: rps(s, "(1.0 - 2.0 * max(%s, 0.0))", b); break;
    case 0x80u: rps(s, "(max(%s, 0.0) - 0.5)", b); break;
    case 0xA0u: rps(s, "(0.5 - max(%s, 0.0))", b); break;
    case 0xC0u: rps(s, "(%s)", b); break;
    default: rps(s, "(-%s)", b); break;
    }
}

static const char *kOutMap[8] = { "(%s)", "(%s - 0.5)", "(%s * 2.0)", "((%s - 0.5) * 2.0)",
                                  "(%s * 4.0)", "((%s - 0.5) * 4.0)", "(%s * 0.5)",
                                  "((%s - 0.5) * 0.5)" };

static void rp_outmap(rps_t *s, unsigned map, const char *v)
{
    char b[64];
    _snprintf_s(b, sizeof b, _TRUNCATE, kOutMap[map & 7u], v);
    rps(s, "clamp(%s, -1.0, 1.0)", b);
}

/* W285 LOC-RENDER: 1 = Texturmodus 6 (BUMPENVMAP) wie PROJECT2D abtasten (ohne
 * du/dv-Verschiebung). Nur im LoC-Profil gesetzt (loc_render.c, loc_bumpenv). */
int g_rqp_bump_as_2d;
int g_rqp_shadow_hq; /* W589 SB-FX2: 1 = PCSS-Zweig in rq_shadow erzeugen (render_shade.c setzt ihn je Erzeugung) */
int g_rqp_centroid = 1; /* FIX(W779) aa_centroid, s. render_psgen.h (render_shade.c setzt ihn je Erzeugung) */

/* W589 SB-FX2 shadow_hq (sfx3.z = 2): weiche Schatten mit Kontakthaertung (PCSS-artig, eigene Umsetzung):
 * Blockersuche 16 Abgriffe (Vogel-Scheibe, Radius 3,5 Texel), mittlerer Abstand Empfaenger - Blocker in
 * gespeicherten Tiefeneinheiten (r / izs) -> Halbschatten 0,75..5 Texel, dann 16 bilineare Vergleiche auf
 * derselben Scheibe (feste Lage, kein Rauschen -> kein Flimmern). */
static const char kRQ_PCSS[] =
    "  if (sfx3.z > 1.5) { float bs = 0.0, bn = 0.0;\n"
    "    [unroll] for (int kb = 0; kb < 16; kb++) { float an = 2.3999632 * (float)kb, rr = sqrt(((float)kb + 0.5) / 16.0) * 3.5;\n"
    "      float dq = rq_sdep(t, (int2)floor(p + 0.5 + float2(cos(an), sin(an)) * rr), mx, bz);\n"
    "      if (rq_cmp(r, dq) < 0.5) { bs += abs(r - dq); bn += 1.0; } }\n"
    "    if (bn < 0.5) { return float4(1, 1, 1, 1); }\n"
    "    float pen = clamp(bs / bn / max(izs, 1e-9) * 0.5, 0.75, 5.0), acc2 = 0.0;\n"
    "    [unroll] for (int kp = 0; kp < 16; kp++) { float an = 2.3999632 * (float)kp + 0.7, rr = sqrt(((float)kp + 0.5) / 16.0) * pen;\n"
    "      float2 q = p + float2(cos(an), sin(an)) * rr; float2 fq = frac(q); int2 bq = (int2)floor(q);\n"
    "      acc2 += lerp(lerp(rq_cmp(r, rq_sdep(t, bq, mx, bz)), rq_cmp(r, rq_sdep(t, bq + int2(1, 0), mx, bz)), fq.x),\n"
    "                   lerp(rq_cmp(r, rq_sdep(t, bq + int2(0, 1), mx, bz)), rq_cmp(r, rq_sdep(t, bq + int2(1, 1), mx, bz)), fq.x), fq.y); }\n"
    "    return (acc2 / 16.0).xxxx; }\n";

int rqp_hlsl(const unsigned *d, unsigned stage_tex, char *buf, size_t bufn, rqp_info_t *info)
{
    rps_t s;
    unsigned nst, i, tm[4], cnt;
    int uniq0, uniq1, mux_msb;
    s.p = buf; s.n = bufn; s.o = 0; s.ovf = 0;
    memset(info, 0, sizeof *info);
    cnt = d[53];
    nst = cnt & 0xFFu;
    if (nst > 8u) { return 0; }
    uniq0 = (cnt & 0x100u) != 0;
    uniq1 = (cnt & 0x1000u) != 0;
    mux_msb = (cnt & 0x10000u) != 0;
    for (i = 0; i < 4u; i++) {
        tm[i] = (d[54] >> (i * 5u)) & 0x1Fu;
        if (tm[i] == 6u && g_rqp_bump_as_2d == 1) { tm[i] = 1u; } /* W285: LoC-Gelaende (Naeherung) */
        info->texmode[i] = tm[i];
        if (tm[i] != 0u && tm[i] != 1u && tm[i] != 2u && tm[i] != 4u && tm[i] != 5u &&
            !(tm[i] == 6u && i > 0u && g_rqp_bump_as_2d == 2)) { /* W297: Modus 6 echt (LoC, loc_bumpenv=2) */
            info->unsupported = 1 + (int)i;
            return 0;
        }
    }
    info->nstages = nst;
    rps(&s, "cbuffer PC : register(b4) { float4 pc0[8]; float4 pc1[8]; float4 fc0; float4 fc1;\n"
            "  float4 fogc; float4 tsc[4]; float4 pflags; float4 sfx0; float4 sfx1; float4 sfx2; float4 sfx3;%s };\n"
            "Texture2D tx0 : register(t0); Texture2D tx1 : register(t1);\n"
            "Texture2D tx2 : register(t2); Texture2D tx3 : register(t3);\n"
            "SamplerState sm0 : register(s0); SamplerState sm1 : register(s1);\n"
            "SamplerState sm2 : register(s2); SamplerState sm3 : register(s3);\n"
            /* W779: %s = centroid an allen interpolierten Eingaengen. Nicht nur an den Textur-Koordinaten: fxc packt
             * Eingaenge mit verschiedener Interpolation nie in dasselbe Register, der VS packt fog zu uv -> sonst
             * passt die PS-Signatur nicht mehr zur VS-Ausgabe (render_selftest PS Nebel/Cockpit). */
            "struct PSIN { float4 pos : SV_Position; %sfloat4 col : COLOR0; %sfloat2 uv : TEXCOORD0;\n"
            "  %sfloat4 spec : COLOR1; %sfloat4 t0 : TEXCOORD1; %sfloat4 t1 : TEXCOORD2;\n"
            "  %sfloat4 t2 : TEXCOORD3; %sfloat4 t3 : TEXCOORD4; %sfloat fog : TEXCOORD5; };\n"
            /* RENDER-QA3 (W100): Schattenpuffer-Vergleich (NV2A-Tiefentextur):
             * r FUNC Tiefe (D3D-Reihenfolge, Funktion pflags.z Bits 8-10 wie
             * D3D11_COMPARISON - 1), 2x2-PCF wie der lineare Filter. */
            "float rq_cmp(float r, float d) { uint f = (asuint(pflags.z) >> 8) & 7u;\n"
            "  return f == 1u ? (float)(r < d) : f == 2u ? (float)(r == d) : f == 3u ? (float)(r <= d) :\n"
            "         f == 4u ? (float)(r > d) : f == 5u ? (float)(r != d) : f == 6u ? (float)(r >= d) : f == 7u ? 1.0 : 0.0; }\n"
            /* W512 ISSUE-109: bz = tsc.z; >= 2 = ADDRESS BORDER, Texel ausserhalb der Karte = Randtiefe bz - 2
             * (LoC: 1 = groesste Tiefe, beleuchtet) statt Randtexel. bz = 1: Randtexel (bisher). */
            "float rq_sdep(Texture2D t, int2 c, int2 mx, float bz) {\n"
            "  if (bz >= 2.0 && (any(c < int2(0, 0)) || any(c > mx))) { return bz - 2.0; }\n"
            "  return t.Load(int3(clamp(c, int2(0, 0), mx), 0)).r; }\n"
            "float4 rq_shadow(Texture2D t, float2 uv, float r, float2 idim, float bz, float izs) {\n" /* W589 izs = tsc.w */
            "  float2 dim = 1.0 / idim; float2 p = uv * dim - 0.5; float2 f = frac(p); int2 b = (int2)floor(p);\n"
            "  int2 mx = (int2)dim - 1;\n"
            "  float s00 = rq_cmp(r, rq_sdep(t, b, mx, bz));\n"
            "  float s10 = rq_cmp(r, rq_sdep(t, b + int2(1, 0), mx, bz));\n"
            "  float s01 = rq_cmp(r, rq_sdep(t, b + int2(0, 1), mx, bz));\n"
            "  float s11 = rq_cmp(r, rq_sdep(t, b + int2(1, 1), mx, bz));\n"
            /* SHADER-OPT2 (W131) shadow_soft (sfx3.z > 0): 3x3-Gauss (1-2-1) gefaltet mit dem
             * bilinearen 2x2-PCF = 4x4 Vergleiche mit separablen Gewichten (Hypothese NV2A
             * MAG GAUSSIANCUBIC, weichere Kante). Sonst 2x2 wie bisher. */
            "  if (sfx3.z > 0.0) { float4 wx = float4((1.0 - f.x) * 0.25, (1.0 - f.x) * 0.5 + f.x * 0.25, (1.0 - f.x) * 0.25 + f.x * 0.5, f.x * 0.25);\n"
            "    float4 wy = float4((1.0 - f.y) * 0.25, (1.0 - f.y) * 0.5 + f.y * 0.25, (1.0 - f.y) * 0.25 + f.y * 0.5, f.y * 0.25);\n"
            "    float acc = 0.0; [unroll] for (int yy = 0; yy < 4; yy++) { [unroll] for (int xx = 0; xx < 4; xx++) {\n"
            "      acc += wx[xx] * wy[yy] * rq_cmp(r, rq_sdep(t, b + int2(xx - 1, yy - 1), mx, bz)); } }\n"
            "    return acc.xxxx; }\n"
            "%s" /* W589 shadow_hq: kRQ_PCSS nur, wenn beim Erzeugen eingeschaltet (rq_shade: Neuerzeugung beim Umschalten) */
            "  return lerp(lerp(s00, s10, f.x), lerp(s01, s11, f.x), f.y).xxxx; }\n"
            /* W589 SB-FX2 world_detail (sfx0.x Bit 0x40000, Staerke Bits 20..27 in %): Feindetail auf nahen Flaechen -
             * Wertrauschen (2 Oktaven 1,7/3,9 Zellen je Texel, Ganzzahl-Hash) in Texelkoordinaten der Stufe 0, nur wo die
             * Textur nicht verkleinert ist (Texel >= 0,5..1 Pixel, aus den Ableitungen) -> wirkt nur nah, ohne Texturpakete. */
            "uint rq_h2(int2 q) { uint h = ((uint)q.x * 1597334677u) ^ ((uint)q.y * 3812015801u); h = (h ^ (h >> 16)) * 2246822519u; return h ^ (h >> 13); }\n"
            "float rq_vn(float2 x) { float2 i = floor(x), f = frac(x); f = f * f * (3.0 - 2.0 * f); int2 b = (int2)i;\n"
            "  float a = (float)rq_h2(b) * 2.3283064e-10, c = (float)rq_h2(b + int2(1, 0)) * 2.3283064e-10;\n"
            "  float d = (float)rq_h2(b + int2(0, 1)) * 2.3283064e-10, e = (float)rq_h2(b + int2(1, 1)) * 2.3283064e-10;\n"
            "  return lerp(lerp(a, c, f.x), lerp(d, e, f.x), f.y); }\n"
            "float3 rq_detail(Texture2D t, float2 uv, float3 c) { uint w, h; t.GetDimensions(w, h);\n"
            "  float k = (float)((asuint(sfx0.x) >> 20) & 255u) / 100.0;\n"
            "  float2 tp = uv * float2((float)w, (float)h); float2 g = max(abs(ddx(tp)), abs(ddy(tp)));\n"
            "  float fd = saturate(2.0 - max(g.x, g.y));\n"
            "  float n = rq_vn(tp * 1.7) * 0.6 + rq_vn(tp * 3.9 + 19.7) * 0.4;\n"
            "  if ((asuint(sfx0.x) & 0x80000u) != 0u) { return float3(fd, n * fd, saturate(max(g.x, g.y) / 8.0)); }\n" /* DIAG fx_ao_view=5 */
            "  if (fd <= 0.0) { return c; }\n"
            "  return saturate(c * (1.0 + (n - 0.5) * 0.40 * k * fd)); }\n"
            /* W646 MONQ-CLEAR (sfx0.x Bit 0x10000000, nur Stufe 0 = Monitor-RT beim Zeichnen in den Backbuffer, render_monq.c):
             * Verkleinerung mit 4 Abtastungen im Pixel-Fussabdruck (gedrehtes Raster, je halber Gradient -> passende Mip-Stufe,
             * falls vorhanden) statt eines bilinearen Punkts; vergroessert faellt es auf bilinear zurueck. Dann sehr feines
             * Roehrenmuster in Bildschirmpixeln: jede 2. Zeile um sfx2.x dunkler, Lochmaske je 3 Spalten (ein Kanal + sfx2.y,
             * die anderen - sfx2.y/2), Mittelwert der Helligkeit unveraendert.
             * W664: zwei Schritte - rq_crt4 (Verkleinerung) direkt nach dem Abtasten, rq_crtm (Muster) nach dem Schaerfen des
             * Welt-RTs (rq_sfx, Bit 2): in LoC ist der Hauptmonitor zugleich Welt-RT und bekommt beim Zeichnen world_sharpen;
             * das Muster darf nicht mitgeschaerft werden. SB (ohne Bit 2 auf diesem Draw) rechnet wie bisher. */
            "float3 rq_crt4(Texture2D t, SamplerState s, float2 uv) {\n"
            "  float2 dx = ddx(uv), dy = ddy(uv), hx = dx * 0.5, hy = dy * 0.5;\n"
            "  float3 c = t.SampleGrad(s, uv + dx * 0.125 + dy * 0.375, hx, hy).rgb + t.SampleGrad(s, uv + dx * 0.375 - dy * 0.125, hx, hy).rgb\n"
            "           + t.SampleGrad(s, uv - dx * 0.125 - dy * 0.375, hx, hy).rgb + t.SampleGrad(s, uv - dx * 0.375 + dy * 0.125, hx, hy).rgb;\n"
            "  return c * 0.25; }\n"
            "float3 rq_crtm(float3 c, float2 sp) {\n"
            "  float row = fmod(floor(sp.y), 2.0), col = fmod(floor(sp.x), 3.0);\n"
            "  float sl = (row > 0.5 ? 1.0 - sfx2.x : 1.0) / (1.0 - 0.5 * sfx2.x);\n"
            "  float3 m = (1.0 - 0.5 * sfx2.y) + 1.5 * sfx2.y * float3(col < 0.5 ? 1.0 : 0.0, (col > 0.5 && col < 1.5) ? 1.0 : 0.0, col > 1.5 ? 1.0 : 0.0);\n"
            "  return saturate(c * sl * m); }\n"
            /* W664 MONQ-CLEAR2 (sfx0.x Bit 0x20000000, nur Stufe 3 der LoC-Monitor-Komposition T0*T1.a + T1*(1-T1.a) + T2 +
             * C0*T3): das Korn ist dort additiv - nur seine Schwankung um den Mittelwert wird auf sfx2.x gedaempft, der
             * Mittelwert (Helligkeitsanteil) bleibt: T3' = m + k * (T3 - m). Gemessen W664: einfaches Skalieren machte den
             * Hauptmonitor 15 % dunkler. m = Mittel von 4 x 4 Abtastungen der kleinsten Mip-Stufe (ohne Mips der ganzen Textur,
             * genaehert); alle Pixel lesen dieselben Texel einer kleinen Stufe (Cache), gemessen helligkeitsgleich. Eine einzelne
             * Abtastung der kleinsten Stufe reicht NICHT (Versuch W664: Hauptmonitor 67,7 -> 64,1 - die Kette endet nicht in einem
             * repraesentativen 1x1-Texel). */
            "float3 rq_grain(Texture2D t, SamplerState s, float3 c) {\n"
            "  uint w, h, nl; t.GetDimensions(0, w, h, nl); float lod = (float)(nl - 1u); float3 m = 0;\n"
            "  [unroll] for (int j = 0; j < 16; j++) { m += t.SampleLevel(s, (float2(j & 3, j >> 2) + 0.5) * 0.25, lod).rgb; }\n"
            "  m *= 1.0 / 16.0;\n"
            "  return m + (c - m) * sfx2.x; }\n"
            /* SHADE-FX (W121): Optionen beim Lesen der Welt-RTs (sfx0.x Bit 1+k):
             * kontrastadaptives Schaerfen (sfx0.z), Kontrast (sfx1.x um sfx1.z),
             * Gamma (sfx1.y). Alle Bits 0 = Original (Zweig wird nie betreten). */
            /* SHADER-OPT2 (W131) aa_mode Bit 2 (sfx3.y > 0): FXAA beim Lesen der Welt-RT -
             * eigene Umsetzung des veroeffentlichten Verfahrens (Lottes 2009: Luma-Kontrast,
             * Kantenrichtung, Kantensuche, Subpixel-Anteil), kein uebernommener Code. */
            "float rq_lu(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }\n"
            "float3 rq_fxaa(Texture2D t, SamplerState s, float2 uv, float3 cm, float2 d) {\n"
            "  float lm = rq_lu(cm);\n"
            "  float ln = rq_lu(t.SampleLevel(s, uv + float2(0.0, -d.y), 0).rgb), ls = rq_lu(t.SampleLevel(s, uv + float2(0.0, d.y), 0).rgb);\n"
            "  float le = rq_lu(t.SampleLevel(s, uv + float2(d.x, 0.0), 0).rgb), lw = rq_lu(t.SampleLevel(s, uv + float2(-d.x, 0.0), 0).rgb);\n"
            "  float lmin = min(lm, min(min(ln, ls), min(le, lw))), lmax = max(lm, max(max(ln, ls), max(le, lw)));\n"
            "  float rng = lmax - lmin; if (rng < max(0.0312, lmax * 0.125)) { return cm; }\n"
            "  float lnw = rq_lu(t.SampleLevel(s, uv - d, 0).rgb), lse = rq_lu(t.SampleLevel(s, uv + d, 0).rgb);\n"
            "  float lne = rq_lu(t.SampleLevel(s, uv + float2(d.x, -d.y), 0).rgb), lsw = rq_lu(t.SampleLevel(s, uv + float2(-d.x, d.y), 0).rgb);\n"
            "  float eh = abs(0.25 * lnw - 0.5 * ln + 0.25 * lne) + abs(0.5 * lw - lm + 0.5 * le) + abs(0.25 * lsw - 0.5 * ls + 0.25 * lse);\n"
            "  float ev = abs(0.25 * lnw - 0.5 * lw + 0.25 * lsw) + abs(0.5 * ln - lm + 0.5 * ls) + abs(0.25 * lne - 0.5 * le + 0.25 * lse);\n"
            "  bool hz = eh >= ev;\n"
            "  float sub = saturate(abs((2.0 * (ln + ls + le + lw) + lnw + lne + lsw + lse) / 12.0 - lm) / rng);\n"
            "  sub = smoothstep(0.0, 1.0, sub); sub = sub * sub * 0.75;\n"
            "  float l1 = hz ? ln : lw, l2 = hz ? ls : le, g1 = abs(l1 - lm), g2 = abs(l2 - lm);\n"
            "  float st = hz ? d.y : d.x, ll, gr; if (g1 >= g2) { st = -st; ll = 0.5 * (l1 + lm); gr = g1; } else { ll = 0.5 * (l2 + lm); gr = g2; }\n"
            "  float2 e = uv; if (hz) { e.y += st * 0.5; } else { e.x += st * 0.5; }\n"
            "  float2 of = hz ? float2(d.x, 0.0) : float2(0.0, d.y); float2 p1 = e - of, p2 = e + of;\n"
            "  float e1 = rq_lu(t.SampleLevel(s, p1, 0).rgb) - ll, e2 = rq_lu(t.SampleLevel(s, p2, 0).rgb) - ll;\n"
            "  bool r1 = abs(e1) >= gr * 0.25, r2 = abs(e2) >= gr * 0.25;\n"
            "  static const float qs[8] = { 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 4.0, 8.0 };\n"
            "  [unroll] for (int k = 1; k < 8; k++) {\n"
            "    if (!r1) { p1 -= of * qs[k]; e1 = rq_lu(t.SampleLevel(s, p1, 0).rgb) - ll; r1 = abs(e1) >= gr * 0.25; }\n"
            "    if (!r2) { p2 += of * qs[k]; e2 = rq_lu(t.SampleLevel(s, p2, 0).rgb) - ll; r2 = abs(e2) >= gr * 0.25; } }\n"
            "  float d1 = hz ? uv.x - p1.x : uv.y - p1.y, d2 = hz ? p2.x - uv.x : p2.y - uv.y;\n"
            "  bool dir1 = d1 < d2; float po = 0.5 - min(d1, d2) / max(d1 + d2, 1e-6);\n"
            "  bool ok = ((dir1 ? e1 : e2) < 0.0) != (lm < ll);\n"
            "  float fo = max(ok ? po : 0.0, sub); float2 fu = uv; if (hz) { fu.y += fo * st; } else { fu.x += fo * st; }\n"
            "  return t.SampleLevel(s, fu, 0).rgb; }\n"
            "float3 rq_sfx(Texture2D t, SamplerState s, float2 uv, float3 c) {\n"
            "  if (sfx3.y > 0.0) { uint fw, fh; t.GetDimensions(fw, fh); c = rq_fxaa(t, s, uv, c, float2(1.0 / (float)fw, 1.0 / (float)fh)); }\n"
            "  if (sfx0.z > 0.0) { uint w, h; t.GetDimensions(w, h); float2 d = float2(1.0 / (float)w, 1.0 / (float)h);\n"
            "    float3 n = t.Sample(s, uv - float2(0.0, d.y)).rgb, so = t.Sample(s, uv + float2(0.0, d.y)).rgb;\n"
            "    float3 e = t.Sample(s, uv + float2(d.x, 0.0)).rgb, wv = t.Sample(s, uv - float2(d.x, 0.0)).rgb;\n"
            "    float3 mn = min(c, min(min(n, so), min(e, wv))), mx = max(c, max(max(n, so), max(e, wv)));\n"
            "    float3 amp = sqrt(saturate(min(mn, 1.0 - mx) / max(mx, 1.0 / 1024.0)));\n"
            "    float3 wt = -amp * (sfx0.z * 0.2);\n"
            "    c = saturate((c + (n + so + e + wv) * wt) / (1.0 + 4.0 * wt)); }\n"
            "  if (sfx1.x != 1.0) { c = saturate((c - sfx1.z) * sfx1.x + sfx1.z); }\n"
            "  if (sfx1.y != 1.0) { c = pow(max(c, 0.0), sfx1.y); }\n"
            "  return c; }\n"
            "float4 main(PSIN i) : SV_Target {\n"
            "  float4 ZR = 0, C0 = 0, C1 = 0, SUM = 0, PROD = 0;\n"
            "  float4 V0 = saturate(i.col), V1 = saturate(i.spec);\n"
            "  float4 FOG = float4(fogc.rgb, saturate(i.fog));\n"
            "  if ((asuint(sfx0.x) & 1u) != 0u) { FOG.a = 1.0 - (1.0 - FOG.a) * sfx0.y; }\n" /* W121 Nebelstaerke */
            /* W121 Teil 2: Licht-Intensitaet = Lichteingaenge skalieren (Vertex-Licht V0,
             * Spekular V1, Umgebungslicht C0 je Stufe) VOR den Combiner-Klemmungen -
             * so kommen ueberstrahlte Details zurueck. Nebelfarbe bleibt. */
            "  if ((asuint(sfx0.x) & 0xA00u) != 0u) { V0.rgb = saturate(i.col.rgb * sfx2.z); V1.rgb = saturate(i.spec.rgb * sfx2.z); }\n"
            "  float4 T0 = 0, T1 = 0, T2 = 0, T3 = 0;\n"
            "  float SHV = 1.0, SHN = 0.0, AKC = 1.0;\n", /* W466: Schattenwert (1 = Sonne) fuer shadow_sun */
            g_rqp_bump_as_2d == 2 ? " float4 bm[4];" : "", RQP_TEX_INTERP(g_rqp_centroid), RQP_TEX_INTERP(g_rqp_centroid),
            RQP_TEX_INTERP(g_rqp_centroid), RQP_TEX_INTERP(g_rqp_centroid), RQP_TEX_INTERP(g_rqp_centroid),
            RQP_TEX_INTERP(g_rqp_centroid), RQP_TEX_INTERP(g_rqp_centroid), RQP_TEX_INTERP(g_rqp_centroid),
            g_rqp_shadow_hq ? kRQ_PCSS : "");
    for (i = 0; i < 4u; i++) {
        static const char *tn[4] = { "tx0", "tx1", "tx2", "tx3" };
        static const char *sn[4] = { "sm0", "sm1", "sm2", "sm3" };
        static const char *cn[4] = { "i.t0", "i.t1", "i.t2", "i.t3" };
        switch (tm[i]) {
        case 1u: case 2u:
            /* tsc[i].xy = Texel->UV-Skala (Linear-Textur) bzw. 1, z = Textur da */
            /* RENDER-QA3 (W100): Xbox D3DTSS_ALPHAKILL je Stufe (pflags.z Bit i,
             * NV2A TEXTURE_CONTROL0.ALPHAKILLEN): Texel-Alpha 0 -> verwerfen. */
            /* RENDER-QA3 (W100): tsc[i].w != 0 = Schattenpuffer (Tiefe als SRV,
             * Vergleich mit r = z/w * tsc[i].w, s. rq_shadow). */
            rps(&s, "  if (tsc[%u].z != 0.0) { float iw%u = %s.w != 0.0 ? 1.0 / %s.w : 1.0; float2 uv%u = %s.xy * iw%u * tsc[%u].xy;\n"
                    "    if (tsc[%u].w != 0.0) { T%u = rq_shadow(%s, uv%u, %s.z * iw%u * tsc[%u].w, tsc[%u].xy, tsc[%u].z, tsc[%u].w); SHV = min(SHV, T%u.r); SHN = 1.0; } else {\n"
                    "    T%u = %s.Sample(%s, uv%u);%s\n"
                    "    if ((asuint(sfx0.x) & %uu) != 0u) { T%u.rgb = rq_sfx(%s, %s, uv%u, T%u.rgb); }%s\n"
                    "    if ((asuint(sfx0.x) & %uu) != 0u) { T%u.rgb = max(T%u.rgb - sfx1.w, 0.0) / (1.0 - sfx1.w) * sfx0.w; }\n"
                    "    if ((asuint(sfx0.x) & %uu) != 0u) { T%u.a = saturate(1.0 - (1.0 - T%u.a) * sfx3.x); }\n" /* W595: sfx3.x > 1 = weicher als Original */
                    "    if ((asuint(pflags.z) & %uu) != 0u) { if ((asuint(pflags.x) & 512u) != 0u) {\n" /* W592: A2C fuer ALPHAKILL */
                    "      AKC = min(AKC, saturate((T%u.a - 0.5 / 255.0) / max(fwidth(T%u.a), 1.0 / 255.0) + 0.5)); }\n"
                    "      else if (T%u.a < (0.5 / 255.0)) { discard; } } }\n"
                    "  } else { T%u = float4(1, 1, 1, 1); }\n",
                i, i, cn[i], cn[i], i, cn[i], i, i,
                i, i, tn[i], i, cn[i], i, i, i, i, i, i,
                i, tn[i], sn[i], i,
                i == 0u ? " if ((asuint(sfx0.x) & 0x40000u) != 0u) { T0.rgb = rq_detail(tx0, uv0, T0.rgb); }" /* W589 */
                          " if ((asuint(sfx0.x) & 0x10000000u) != 0u) { T0.rgb = rq_crt4(tx0, sm0, uv0); }" : /* W646 */
                i == 3u ? " if ((asuint(sfx0.x) & 0x20000000u) != 0u) { T3.rgb = rq_grain(tx3, sm3, T3.rgb); }" : "", /* W664: LoC-Korn (C0*T3), Mittel bleibt */
                2u << i, i, tn[i], sn[i], i, i,
                i == 0u ? " if ((asuint(sfx0.x) & 0x10000000u) != 0u) { T0.rgb = rq_crtm(T0.rgb, i.pos.xy); }" : "", /* W664 */
                0x20u << i, i, i,
                0x1000u << i, i, i,
                1u << i, i, i, i, i);
            info->sample_mask |= 1u << i;
            break;
        case 6u: { /* W297 LOC-MISSION: BUMPENVMAP - uv += M * T(src).rg (V8U8 als SNORM),
                    * M = bm[i] (M00, M01, M10, M11), Quelle nach PSInputTexture (d[56]). */
            unsigned src = i == 1u ? 0u : i == 2u ? ((d[56] >> 16) & 1u) : ((d[56] >> 20) & 3u);
            if (src >= i) { src = 0u; }
            rps(&s, "  if (tsc[%u].z != 0.0) { float iw%u = %s.w != 0.0 ? 1.0 / %s.w : 1.0;\n"
                    "    float2 uv%u = %s.xy * iw%u * tsc[%u].xy + float2(dot(bm[%u].xz, T%u.rg), dot(bm[%u].yw, T%u.rg));\n"
                    "    T%u = %s.Sample(%s, uv%u); } else { T%u = float4(1, 1, 1, 1); }\n",
                i, i, cn[i], cn[i], i, cn[i], i, i, i, src, i, src, i, tn[i], sn[i], i, i);
            info->sample_mask |= 1u << i;
            break;
        }
        case 4u:
            rps(&s, "  T%u = saturate(%s);\n", i, cn[i]);
            break;
        case 5u: {
            unsigned cm = (d[42] >> (i * 4u)) & 0xFu, k;
            static const char cc[4] = { 'x', 'y', 'z', 'w' };
            for (k = 0; k < 4u; k++) {
                if (cm & (1u << k)) { rps(&s, "  if (%s.%c >= 0.0) discard;\n", cn[i], cc[k]); }
                else { rps(&s, "  if (%s.%c < 0.0) discard;\n", cn[i], cc[k]); }
            }
            break;
        }
        default:
            break;
        }
    }
    (void)stage_tex;
    rps(&s, "  float4 R0 = float4(0, 0, 0, 1), R1 = float4(0, 0, 0, 1);\n");
    if (tm[0]) { rps(&s, "  R0.a = T0.a;\n"); }
    if (tm[1]) { rps(&s, "  R1.a = T1.a;\n"); }
    for (i = 0; i < nst; i++) {
        unsigned rin = d[34 + i], ain = d[0 + i], rout = d[45 + i], aout = d[26 + i];
        unsigned rcd = rout & 0xFu, rab = (rout >> 4) & 0xFu, rsum = (rout >> 8) & 0xFu;
        unsigned acd = aout & 0xFu, aab = (aout >> 4) & 0xFu, asum = (aout >> 8) & 0xFu;
        int rcdd = (rout >> 12) & 1u, rabd = (rout >> 13) & 1u, rmux = (rout >> 14) & 1u;
        unsigned rmap = (rout >> 15) & 7u, amap = (aout >> 15) & 7u;
        int amux = (aout >> 14) & 1u;
        int cdb2a = (rout >> 18) & 1u, abb2a = (rout >> 19) & 1u;
        unsigned c0i = uniq0 ? i : 0u, c1i = uniq1 ? i : 0u;
        { /* Konstanten als Faktor (Partner im Produkt != 1 = 0x20/0x30)? */
            unsigned pr[4][2], q;
            pr[0][0] = (rin >> 24) & 0xFFu; pr[0][1] = (rin >> 16) & 0xFFu;
            pr[1][0] = (rin >> 8) & 0xFFu;  pr[1][1] = rin & 0xFFu;
            pr[2][0] = (ain >> 24) & 0xFFu; pr[2][1] = (ain >> 16) & 0xFFu;
            pr[3][0] = (ain >> 8) & 0xFFu;  pr[3][1] = ain & 0xFFu;
            for (q = 0; q < 4u; q++) {
                unsigned x, y;
                for (x = 0; x < 2u; x++) {
                    unsigned r = pr[q][x] & 0xFu, o = pr[q][1u - x];
                    int one = ((o & 0xEFu) == 0x20u); /* 1 - sat(ZERO) */
                    y = r == 1u ? 1u : (r == 2u ? 2u : 0u);
                    if (y && !one && (o & 0xFu) != 0u) { info->cmul[i] |= y; }
                }
            }
        }
        rps(&s, "  { C0 = pc0[%u]; C1 = pc1[%u];\n", c0i, c1i);
        rps(&s, "    if ((asuint(sfx0.x) & 0xA00u) != 0u) { C0.rgb *= sfx2.z; }\n"); /* W121/2 Umgebungslicht */
        /* RGB */
        rps(&s, "    float3 a = "); rp_in(&s, (rin >> 24) & 0xFFu, 1, 0);
        rps(&s, ";\n    float3 b = "); rp_in(&s, (rin >> 16) & 0xFFu, 1, 0);
        rps(&s, ";\n    float3 c = "); rp_in(&s, (rin >> 8) & 0xFFu, 1, 0);
        rps(&s, ";\n    float3 d = "); rp_in(&s, rin & 0xFFu, 1, 0);
        rps(&s, ";\n    float3 ab = %s;\n    float3 cd = %s;\n",
            rabd ? "dot(a, b).xxx" : "a * b", rcdd ? "dot(c, d).xxx" : "c * d");
        if (rmux) {
            rps(&s, "    float3 sm = %s ? cd : ab;\n",
                mux_msb ? "(R0.a >= 0.5)" : "((uint)(saturate(R0.a) * 255.0 + 0.5) & 1u) != 0u");
        } else {
            rps(&s, "    float3 sm = ab + cd;\n");
        }
        rps(&s, "    float3 oab = "); rp_outmap(&s, rmap, "ab");
        rps(&s, ";\n    float3 ocd = "); rp_outmap(&s, rmap, "cd");
        rps(&s, ";\n    float3 osm = "); rp_outmap(&s, rmap, "sm");
        rps(&s, ";\n");
        /* Alpha */
        rps(&s, "    float aa = "); rp_in(&s, (ain >> 24) & 0xFFu, 0, 0);
        rps(&s, ";\n    float ab_ = "); rp_in(&s, (ain >> 16) & 0xFFu, 0, 0);
        rps(&s, ";\n    float ac = "); rp_in(&s, (ain >> 8) & 0xFFu, 0, 0);
        rps(&s, ";\n    float ad = "); rp_in(&s, ain & 0xFFu, 0, 0);
        rps(&s, ";\n    float aab = aa * ab_;\n    float acd = ac * ad;\n");
        if (amux) {
            rps(&s, "    float asm_ = %s ? acd : aab;\n",
                mux_msb ? "(R0.a >= 0.5)" : "((uint)(saturate(R0.a) * 255.0 + 0.5) & 1u) != 0u");
        } else {
            rps(&s, "    float asm_ = aab + acd;\n");
        }
        rps(&s, "    float oaab = "); rp_outmap(&s, amap, "aab");
        rps(&s, ";\n    float oacd = "); rp_outmap(&s, amap, "acd");
        rps(&s, ";\n    float oasm = "); rp_outmap(&s, amap, "asm_");
        rps(&s, ";\n");
        /* Schreiben (Register 0 = verwerfen; 14/15 in Stufen ungueltig) */
        if (rab && rab < 14u) { rps(&s, "    %s.rgb = oab;\n", kReg[rab]); }
        if (rcd && rcd < 14u) { rps(&s, "    %s.rgb = ocd;\n", kReg[rcd]); }
        if (rsum && rsum < 14u) { rps(&s, "    %s.rgb = osm;\n", kReg[rsum]); }
        if (aab && aab < 14u) { rps(&s, "    %s.a = oaab;\n", kReg[aab]); }
        if (acd && acd < 14u) { rps(&s, "    %s.a = oacd;\n", kReg[acd]); }
        if (asum && asum < 14u) { rps(&s, "    %s.a = oasm;\n", kReg[asum]); }
        if (abb2a && rab && rab < 14u) { rps(&s, "    %s.a = oab.b;\n", kReg[rab]); }
        if (cdb2a && rcd && rcd < 14u) { rps(&s, "    %s.a = ocd.b;\n", kReg[rcd]); }
        rps(&s, "  }\n");
    }
    rps(&s, "  float4 R0c = R0, R1c = R1;\n"); /* DIAG(W100): Stand vor dem Final-Combiner */
    /* Final-Combiner */
    if (d[8] == 0u && d[9] == 0u) {
        rps(&s, "  float4 o = R0;\n");
        info->final_default = 1;
    } else {
        unsigned abcd = d[8], efg = d[9], fl = efg & 0xFFu;
        rps(&s, "  C0 = fc0; C1 = fc1;\n");
        rps(&s, "  { float3 sv1 = %s; float3 sr0 = %s;\n",
            (fl & 0x40u) ? "1.0 - saturate(V1.rgb)" : "saturate(V1.rgb)",
            (fl & 0x20u) ? "1.0 - saturate(R0.rgb)" : "saturate(R0.rgb)");
        rps(&s, "    SUM = float4(%s, 0.0); }\n", (fl & 0x80u) ? "saturate(sv1 + sr0)" : "(sv1 + sr0)");
        rps(&s, "  PROD = float4("); rp_in(&s, (efg >> 24) & 0xFFu, 1, 1);
        rps(&s, " * "); rp_in(&s, (efg >> 16) & 0xFFu, 1, 1);
        rps(&s, ", 0.0);\n");
        rps(&s, "  float3 fa = "); rp_in(&s, (abcd >> 24) & 0xFFu, 1, 1);
        rps(&s, ";\n  float3 fb = "); rp_in(&s, (abcd >> 16) & 0xFFu, 1, 1);
        rps(&s, ";\n  float3 fcc = "); rp_in(&s, (abcd >> 8) & 0xFFu, 1, 1);
        rps(&s, ";\n  float3 fd = "); rp_in(&s, abcd & 0xFFu, 1, 1);
        rps(&s, ";\n  float fg = "); rp_in(&s, (efg >> 8) & 0xFFu, 0, 1);
        rps(&s, ";\n  float4 o = float4(fa * fb + (1.0 - fa) * fcc + fd, fg);\n");
        info->uses_fog = ((abcd >> 24) & 0xF) == 3u || ((abcd >> 16) & 0xF) == 3u ||
                         ((abcd >> 8) & 0xF) == 3u || (abcd & 0xF) == 3u;
    }
    /* RENDER-QA3 (W100): NV2A-Alpha-Test auf die Final-Ausgabe (pflags.x =
     * GL-Funktion - 0x1FF, 0 = aus; pflags.y = Ref 8 Bit; Vergleich in 8 Bit
     * wie der alte Pfad W90) und DIAG-Ausgabe einzelner Terme (pflags.w). */
    /* W121 Teil 2: Aussenwelt-Ausgang VOR der Klemmung: Belichtung, Tonemapping
     * (1 Reinhard mit Weisspunkt 2, 2 ACES-aehnliche Kurvenanpassung nach
     * Narkowicz 2015 - eigene Formel-Umsetzung), Gamma (nur Welt im BB).
     * Alpha (= Nebelfaktor) bleibt. Alle Bits 0 = Original. */
    rps(&s, "  if ((asuint(sfx0.x) & 0x200u) != 0u) { float3 x = max(o.rgb, 0.0) * sfx2.x;\n"
            "    if (sfx2.y == 1.0) { x = x * (1.0 + x * 0.25) / (1.0 + x); }\n"
            "    else if (sfx2.y == 2.0) { x *= 0.6; x = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14); }\n"
            "    if ((asuint(sfx0.x) & 0x400u) != 0u) { x = pow(saturate(x), sfx2.w); }\n"
            "    o.rgb = x; }\n");
    /* W466 LOC-ENHANCED-2 shadow_sun (sfx3.w > 0, nur LoC mit Schattenpuffer): Sonnen-/Schattenkontrast auf
     * Flaechen mit Schattenstufe - beleuchtet (SHV = 1) warm heller, im Schatten (SHV = 0) kuehler dunkler,
     * dazwischen weich (PCF). W471: Sonne weniger warm (hell 0,12/0,10/0,06 statt 0,14/0,10/0,03, Schatten
     * 0,30/0,25/0,16 statt 0,30/0,24/0,12 = weniger blau; Nutzer 24.11. "SB-Original-Optik, nur besser").
     * Mit Nebel-Final-Combiner (out = F*Farbe + (1-F)*Nebel) wirkt die Abstufung nur
     * auf den Farbanteil, die Nebelfarbe bleibt. sfx3.w = 0 (Standard, SB, LoC Original): unveraendert. */
    if (info->uses_fog) {
        rps(&s, "  if (sfx3.w > 0.0 && SHN > 0.0) { float3 m = lerp(1.0 - float3(0.30, 0.25, 0.16) * sfx3.w, 1.0 + float3(0.12, 0.10, 0.06) * sfx3.w, SHV);\n"
                "    float3 fp = fogc.rgb * (1.0 - FOG.a); o.rgb = fp + (o.rgb - fp) * m; }\n");
    } else {
        rps(&s, "  if (sfx3.w > 0.0 && SHN > 0.0) { o.rgb *= lerp(1.0 - float3(0.30, 0.25, 0.16) * sfx3.w, 1.0 + float3(0.12, 0.10, 0.06) * sfx3.w, SHV); }\n");
    }
    /* W507 LOC-BLOOM-LAG (#107): Draws in das Bloom-Ziel des Spiels (nur LoC mit Enhanced-Bloom, render_bloomlag.h):
     * 0x10000 Abkling-Quad a' = 1 - (1 - a)^k (k = sfx2.x), 0x20000 additiver Draw RGB * c (c = sfx2.y). */
    rps(&s, "  if ((asuint(sfx0.x) & 0x30000u) != 0u) {\n"
            "    if ((asuint(sfx0.x) & 0x10000u) != 0u) { o.a = 1.0 - pow(saturate(1.0 - o.a), sfx2.x); } else { o.rgb *= sfx2.y; } }\n");
    rps(&s, "  float4 res = saturate(o);\n");
    if (g_rqp_nan_mark) { /* DIAG(AMD-ARTIFACTS,W302): nicht endliche Combiner-Ausgabe magenta (saturate machte 0 daraus) */
        rps(&s, "  if (any((asuint(o) & 0x7F800000u) == 0x7F800000u)) { res = float4(1.0, 0.0, 1.0, 1.0); }\n");
    }
    if (g_rqp_nan_mark == 2) { /* DIAG(SB-SUN-WHITEOUT,W477): nicht endliche Texturkoordinaten gesampelter Stufen cyan */
        static const char *cn2[4] = { "i.t0", "i.t1", "i.t2", "i.t3" };
        for (i = 0; i < 4u; i++) {
            if (info->sample_mask & (1u << i)) {
                rps(&s, "  if (tsc[%u].z != 0.0 && any((asuint(%s) & 0x7F800000u) == 0x7F800000u)) { res = float4(0.0, 1.0, 1.0, 1.0); }\n",
                    i, cn2[i]);
            }
        }
    }
    rps(&s, ""
            "  { uint af = asuint(pflags.x); float aaw = fwidth(res.a);\n" /* W592 EDGE-AA: Bit 8 = Alpha-to-Coverage */
            "    if ((af & 256u) != 0u) { float ar = ((float)asuint(pflags.y) + (((af & 255u) == 5u) ? 0.5 : -0.5)) / 255.0;\n"
            "      res.a = saturate((res.a - ar) / max(aaw, 1.0 / 255.0) + 0.5); }\n"
            /* W592: Bit 9 = Alpha-to-Coverage fuer ALPHAKILL (Abdeckung aus der Kante des Textur-Alphas, AKC) */
            "    if ((af & 512u) != 0u) { res.a = min((af & 256u) != 0u ? res.a : 1.0, AKC); }\n"
            "    if ((af & 768u) != 0u) { if (res.a <= 0.0) { discard; } }\n"
            "    else if (af != 0u) { uint a8 = (uint)(res.a * 255.0 + 0.5); uint r8 = asuint(pflags.y);\n"
            "    bool ok = (af == 2u) ? (a8 < r8) : (af == 3u) ? (a8 == r8) : (af == 4u) ? (a8 <= r8) :\n"
            "              (af == 5u) ? (a8 > r8) : (af == 6u) ? (a8 != r8) : (af == 7u) ? (a8 >= r8) : (af == 8u);\n"
            "    if (!ok) { discard; } } }\n"
            "  { uint dm = asuint(pflags.w); if (dm != 0u) { float4 dv = res;\n"
            "    if (dm == 1u) dv = T0; else if (dm == 2u) dv = T1; else if (dm == 3u) dv = V0; else if (dm == 4u) dv = V1;\n"
            "    else if (dm == 5u) dv = pc0[0]; else if (dm == 6u) dv = R0c; else if (dm == 7u) dv = FOG.aaaa;\n"
            "    else if (dm == 8u) dv = float4(frac((i.t0.w != 0.0 ? i.t0.xy / i.t0.w : i.t0.xy) * tsc[0].xy), 0.0, 1.0);\n"
            "    else if (dm == 9u) dv = R1c;\n"
            /* DIAG(LOC-ORIGINAL,W363) 10: LOD der Stufe 0 aus den Ableitungen (ohne Bias), Grau = (LOD + 4) / 16;
             * 11: Vorzeichen/Betrag von t0.w (rot = negativ) fuer die Kanten-Suche. */
            "    else if (dm == 10u) { float2 u0 = (i.t0.w != 0.0 ? i.t0.xy / i.t0.w : i.t0.xy) * tsc[0].xy; uint tw0, th0; tx0.GetDimensions(tw0, th0);\n"
            "      float2 dx0 = ddx(u0 * float2(tw0, th0)), dy0 = ddy(u0 * float2(tw0, th0));\n"
            "      float l0 = 0.5 * log2(max(max(dot(dx0, dx0), dot(dy0, dy0)), 1e-12)); dv = float4(saturate((l0 + 4.0) / 16.0).xxx, 1.0); }\n"
            "    else if (dm == 11u) dv = float4(saturate(-i.t0.w * 1e-3), saturate(abs(i.t0.w) * 1e-5), 0.0, 1.0);\n"
            "    res = float4(saturate(dv.rgb), 1.0); } }\n"
            "  return res;\n}\n");
    return s.ovf ? 0 : 1;
}
