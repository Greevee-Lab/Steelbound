#pragma once
/* render_sbfx.h - W580 SB-FX ("SB modern", Experimental): HLSL-Bausteine, gemeinsam fuer den Effekt-PS
 * (render_fx_rem.c kFXR_PS) und den Selbsttest (render_selftest.c Fall SBFX, WARP).
 *
 * sbfx_ao - Kontaktschatten (Welt-SSAO) aus der Tiefe der Welt-RT (Kopie, R24 als float).
 *   fxp = A, B (Projektion z = A + B/w, aus den Effekt-Draws, W133), Radius R in Welt-Einheiten, Staerke (1 = 100 %);
 *   fxq = Brennweite in Ziel-Pixeln, Ziel-Pixel je Xbox-Pixel, (DIAG-Ansicht), Ausblend-Blicktiefe.
 *   Blickraum-Position je Pixel P = ((p - Mitte) * w / f, w); Normale der Mitte aus den kleineren einseitigen
 *   Differenzen (Kanten bleiben scharf). 12 Abgriffe auf einer Spirale (goldener Winkel, Drehung je Pixel aus
 *   Interleaved-Gradient-Noise), Radius = R perspektivisch (1,5..40 Xbox-Pixel). Verdeckung je Abgriff
 *   v = Ps - Pc: max(0, n.v/|v| - 0,15) * (1 - |v|/(2R)) - flache Flaechen (n.v = 0) verdecken sich nicht selbst,
 *   Abgriffe ausserhalb der Kugel 2R zaehlen nicht (kein dunkler Hof hinter Vordergrund-Kanten). Himmel (z = 1)
 *   verdeckt nicht. Ergebnis 0,25..1 (Multiplikator). Eigene Umsetzung (allgemein bekanntes Bildraum-AO-Verfahren
 *   mit Normalen aus der Tiefe). ASCII only. */

#define SBFX_HLSL_AO \
    "static int4 sbfx_vr = int4(0, 0, 1048576, 1048576);\n" /* W589: Viewport (min xy, max xy exklusiv), Standard = ganze Textur */ \
    "int2 sbfx_lo() { return max(sbfx_vr.xy, int2(0, 0)); }\n" \
    "int2 sbfx_hi(uint dw, uint dh) { return min(int2((int)dw - 1, (int)dh - 1), sbfx_vr.zw - 1); }\n" \
    "float2 sbfx_c0(uint dw, uint dh) { return (sbfx_vr.z < 1048576) ? float2(sbfx_vr.xy + sbfx_vr.zw) * 0.5 : float2((float)dw, (float)dh) * 0.5; }\n" \
    "float3 sbfx_pos(Texture2D<float> dep, int2 q, int2 mx, float4 fxp, float2 c0, float fpx) {\n" \
    "  q = clamp(q, sbfx_lo(), mx); float z = dep.Load(int3(q, 0)); float w = (z >= 1.0) ? 1e6 : fxp.y / (z - fxp.x);\n" \
    "  return float3((float2(q) + 0.5 - c0) * (w / fpx), w); }\n" \
    "float sbfx_ao(Texture2D<float> dep, float2 sp, float4 fxp, float4 fxq) {\n" \
    "  uint dw, dh; dep.GetDimensions(dw, dh); int2 mx = sbfx_hi(dw, dh); int2 p = int2(sp);\n" \
    "  float2 c0 = sbfx_c0(dw, dh); float fpx = max(fxq.x, 1.0);\n" \
    "  float zc = dep.Load(int3(p, 0)); if (zc >= 1.0) { return 1.0; }\n" \
    "  float3 pc = sbfx_pos(dep, p, mx, fxp, c0, fpx);\n" \
    "  float3 pl = sbfx_pos(dep, p - int2(1, 0), mx, fxp, c0, fpx), pr = sbfx_pos(dep, p + int2(1, 0), mx, fxp, c0, fpx);\n" \
    "  float3 pu = sbfx_pos(dep, p - int2(0, 1), mx, fxp, c0, fpx), pd = sbfx_pos(dep, p + int2(0, 1), mx, fxp, c0, fpx);\n" \
    "  float3 dx = (abs(pr.z - pc.z) < abs(pc.z - pl.z)) ? pr - pc : pc - pl;\n" \
    "  float3 dy = (abs(pd.z - pc.z) < abs(pc.z - pu.z)) ? pd - pc : pc - pu;\n" \
    "  float3 n = cross(dx, dy); float nl = length(n); if (nl < 1e-12) { return 1.0; } n /= nl; if (dot(n, pc) > 0.0) { n = -n; }\n" \
    "  float R = fxp.z; float rp = clamp(fpx * R / pc.z, 1.5 * fxq.y, 40.0 * fxq.y);\n" \
    "  float a0 = 6.2831853 * frac(52.9829189 * frac(dot(sp, float2(0.06711056, 0.00583715)))); float occ = 0.0;\n" \
    "  [unroll] for (int k = 0; k < 12; k++) {\n" \
    "    float an = a0 + 2.3999632 * (float)k; float2 o = float2(cos(an), sin(an)) * (rp * sqrt(((float)k + 0.5) / 12.0));\n" \
    "    int2 q = clamp(p + int2(round(o)), sbfx_lo(), mx);\n" \
    "    float3 v = sbfx_pos(dep, q, mx, fxp, c0, fpx) - pc; float l = length(v);\n" \
    "    if (l > 1e-6) { occ += saturate(dot(n, v) / l - 0.15) * saturate(1.0 - l / (2.0 * R)); } }\n" \
    "  float ao = 1.0 - saturate(occ / 12.0 * 2.6) * 0.8 * fxp.w * saturate(1.0 - pc.z / fxq.w);\n" \
    "  return max(ao, 0.25); }\n"

/* W589 SB-FX2 ("SB modern" Runde 2): Bausteine der Bildraum-Paesse (Effekt-PS, has_tex Bit 31 = FXR_BIT_POST,
 * Art in Bits 8..11). Alle Positionen im Blickraum wie sbfx_pos (x rechts, y bildschirm-unten, z = Blicktiefe w).
 *
 * sbfx_nrm      Normale aus der Tiefe (kleinere einseitige Differenz, wie sbfx_ao), zur Kamera gedreht.
 * sbfx_plight   Punktlicht: Licht (Mitte lsp/lz im Ziel, Radius lr in Welt-Einheiten, Farbe lc) auf die Geometrie
 *               der Tiefe: lc * (0,25 + 0,75 * n.l) * (1 - d/r)^2, ohne Verdeckung. Blend DEST_COLOR/ONE (c + c * L).
 * sbfx_hfog     Hoehennebel: Dichte rho(h) = d0 * exp(-(h - h0) / H) (h relativ zur Kamera, up = Weltachse "oben" im
 *               Blickraum), analytisch entlang des Blickstrahls integriert; Himmel als Punkt in Entfernung maxd.
 *               Rueckgabe Anteil 0..0,85 (Blend ONE/INV_SRC_ALPHA mit Nebelfarbe * Anteil).
 * sbfx_rays     Sonnenstrahlen: 20 Abgriffe von der Pixelposition zur Sonne (Bildraum), Himmel (z = 1) zaehlt, Abfall
 *               je Schritt; Abfall mit dem Abstand zur Sonne im Bild. Additiv.
 * sbfx_haze     Hitzeflimmern: Verschiebung aus zwei laufenden Wellenfeldern, Maske radial im Quad, nur Pixel hinter der
 *               Quelle (Tiefe). Rueckgabe xy = Verschiebung in Ziel-Pixeln, z = Maske.
 * sbfx_glass    Glas-Look: Vignette + weiche diagonale Spiegelung + heller Oberrand, Rueckgabe (Glanz rgb, Abdunklung).
 * Eigene Umsetzungen allgemein bekannter Verfahren (Bildraum-Licht, exponentieller Hoehennebel, radiale Lichtstreuung
 * nach Mitchell/GPU Gems 3 als Idee, Verzerrungsfeld). Kein uebernommener Code. ASCII only. */
#define SBFX_HLSL_FX2 \
    "float3 sbfx_nrm(Texture2D<float> dep, int2 p, int2 mx, float4 fxp, float2 c0, float fpx, float3 pc) {\n" \
    "  float3 pl = sbfx_pos(dep, p - int2(1, 0), mx, fxp, c0, fpx), pr = sbfx_pos(dep, p + int2(1, 0), mx, fxp, c0, fpx);\n" \
    "  float3 pu = sbfx_pos(dep, p - int2(0, 1), mx, fxp, c0, fpx), pd = sbfx_pos(dep, p + int2(0, 1), mx, fxp, c0, fpx);\n" \
    "  float3 dx = (abs(pr.z - pc.z) < abs(pc.z - pl.z)) ? pr - pc : pc - pl;\n" \
    "  float3 dy = (abs(pd.z - pc.z) < abs(pc.z - pu.z)) ? pd - pc : pc - pu;\n" \
    "  float3 n = cross(dx, dy); float nl = length(n); if (nl < 1e-12) { return -normalize(pc); } n /= nl;\n" \
    "  return (dot(n, pc) > 0.0) ? -n : n; }\n" \
    "float3 sbfx_plight(Texture2D<float> dep, float2 sp, float4 fxp, float fpx, float2 lsp, float lz, float lr, float3 lc) {\n" \
    "  uint dw, dh; dep.GetDimensions(dw, dh); int2 mx = sbfx_hi(dw, dh); int2 p = int2(sp);\n" \
    "  float2 c0 = sbfx_c0(dw, dh); fpx = max(fpx, 1.0);\n" \
    "  float zc = dep.Load(int3(p, 0)); if (zc >= 1.0) { return float3(0.0, 0.0, 0.0); }\n" \
    "  float3 pc = sbfx_pos(dep, p, mx, fxp, c0, fpx);\n" \
    "  float wl = fxp.y / (lz - fxp.x); float3 lp = float3((lsp - c0) * (wl / fpx), wl);\n" \
    "  float3 v = lp - pc; float d = length(v); if (d >= lr || d < 1e-5) { return float3(0.0, 0.0, 0.0); }\n" \
    "  float3 n = sbfx_nrm(dep, p, mx, fxp, c0, fpx, pc);\n" \
    "  float at = 1.0 - d / lr; at *= at;\n" \
    "  return lc * (0.25 + 0.75 * saturate(dot(n, v / d))) * at; }\n" \
    "float sbfx_hfog(Texture2D<float> dep, float2 sp, float4 fxp, float4 fxq, float3 up) {\n" \
    "  uint dw, dh; dep.GetDimensions(dw, dh); int2 mx = int2((int)dw - 1, (int)dh - 1); int2 p = int2(sp);\n" \
    "  float2 c0 = float2((float)dw, (float)dh) * 0.5; float fpx = max(fxp.z, 1.0);\n" \
    "  float z = dep.Load(int3(p, 0)); float3 pc;\n" \
    "  if (z >= 1.0) { float3 r = float3((float2(p) + 0.5 - c0) / fpx, 1.0); pc = normalize(r) * fxq.w; }\n" \
    "  else { pc = sbfx_pos(dep, p, mx, fxp, c0, fpx); float l = length(pc); if (l > fxq.w) { pc *= fxq.w / l; } }\n" \
    "  float dist = length(pc), H = max(fxq.y, 1e-3), h = dot(pc, up), t = h / H;\n" \
    "  float g = (abs(t) > 1e-3) ? (1.0 - exp(-t)) / t : 1.0 - 0.5 * t;\n" \
    "  float od = fxq.x * exp(clamp(fxq.z / H, -30.0, 30.0)) * dist * g;\n" \
    "  return min(1.0 - exp(-max(od, 0.0)), 0.85); }\n" \
    "float sbfx_rays(Texture2D<float> dep, float2 sp, float2 sun, float len) {\n" \
    "  uint dw, dh; dep.GetDimensions(dw, dh); int2 mx = int2((int)dw - 1, (int)dh - 1);\n" \
    "  float2 d = sun - sp; float l = length(d); if (l < 1e-3) { return 1.0; }\n" \
    "  float2 st = d / l * min(l, len) / 20.0;\n" \
    "  float j = frac(52.9829189 * frac(dot(sp, float2(0.06711056, 0.00583715)))); float acc = 0.0, wsum = 0.0, wt = 1.0;\n" \
    "  [unroll] for (int k = 0; k < 20; k++) {\n" \
    "    int2 q = clamp(int2(sp + st * ((float)k + j)), sbfx_lo(), min(mx, sbfx_vr.zw - 1));\n" \
    "    acc += wt * ((dep.Load(int3(q, 0)) >= 1.0) ? 1.0 : 0.0); wsum += wt; wt *= 0.93; }\n" \
    "  return acc / wsum; }\n" \
    "float3 sbfx_haze(Texture2D<float> dep, float2 sp, float2 uv, float zsrc, float4 fxp, float tm, float amp) {\n" \
    "  float2 d = uv * 2.0 - 1.0; float m = saturate(1.0 - dot(d, d)); m = m * m * saturate((1.0 - uv.y) * 1.6);\n" \
    "  float zs = dep.Load(int3(sp, 0)); float ws = (zs >= 1.0) ? 1e6 : fxp.y / (zs - fxp.x); float wq = fxp.y / (zsrc - fxp.x);\n" \
    "  m *= saturate((ws - wq) / max(wq * 0.08, 1e-3) + 0.5);\n" \
    "  float2 o = float2(sin(sp.y * 0.11 * fxp.w + tm * 7.3) + 0.6 * sin(sp.y * 0.27 * fxp.w - tm * 11.1 + sp.x * 0.05 * fxp.w),\n" \
    "                    0.5 * sin(sp.x * 0.13 * fxp.w + tm * 5.7));\n" \
    "  return float3(o * amp * m, m); }\n" \
    "float4 sbfx_glass(float2 sp, float4 vp, float k) {\n" \
    "  float2 q = (sp - vp.xy) / max(vp.zw, 1.0); float2 c = (q - 0.5) * float2(vp.z / max(vp.w, 1.0), 1.0);\n" \
    "  float r = length(c) / max(0.5 * vp.z / max(vp.w, 1.0), 0.5);\n" \
    "  float vig = smoothstep(0.55, 1.3, r) * 0.42 * k;\n" \
    "  float band = exp(-pow((q.x * 0.8 + q.y - 0.16) / 0.10, 2.0)) * 0.022;\n" \
    "  float top = saturate(1.0 - q.y / 0.04) * 0.012;\n" \
    "  return float4(float3(0.86, 0.92, 1.0) * (band + top) * k, vig); }\n"
