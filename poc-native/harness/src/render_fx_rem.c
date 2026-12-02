/* render_fx_rem.c - W133 REM-FX: Effekt-Remaster-Optionen (Explosionen, Rauch,
 * Feuer, Funken, Muendungsfeuer). Alles Standard aus = Original bitgleich.
 *
 * Effekt-Draws des Spiels (W90): Immediate-Mode-Draws mit Transform-Programm
 * (VSH-Emulation P2), in den Welt-RTs als Bildschirm-Pixel (rhw) mit
 * z = z_ndc, geblendet ohne Tiefenschreiben, Textur DXT (Effekt-Atlas 1024²
 * DXT3, Muendungsfeuer 256x128 DXT3). Erkennung je Draw in fxr_pre.
 *
 * Optionen (cfg, ESC-Seite "Effekte"):
 *  fx_soft          weiche Partikel: Effekt-Alpha (bei additiver Quelle ONE auch
 *                   RGB) mit saturate((w_szene - w_partikel) / Reichweite) skalieren.
 *                   w = Blicktiefe, aus z_ndc ueber die Projektion des Draws
 *                   (z = A + B / w, A/B aus Zeile 2/3 der VS-Matrix) rekonstruiert;
 *                   Reichweite = Rohradius des Billboards * 0,2 * Staerke. Die
 *                   Szenentiefe kommt aus einer Kopie des RT-Tiefenpuffers (D3D11
 *                   bindet einen Tiefenpuffer nicht zugleich als DSV und SRV), neu
 *                   kopiert nur nach Fremd-Draws. Im Shading-Pfad laufen
 *                   Effekt-Draws dafuer ueber den alten IM-Pfad (gleiche Rechnung
 *                   (V0 + C0) * T0, fx_ps_c0).
 *  fx_embers        Glut/Funken: neue additive Effekt-Draws (Explosion, Feuer,
 *                   Muendungsfeuer) erzeugen einen Ausbruch aus Glutpunkten
 *                   (Weltraum der Rohpositionen, Schwerkraft entlang "oben" der
 *                   Kamera, Lebensdauer 0,6..1,4 s), gezeichnet je Welt-RT als ein
 *                   Draw fester Laenge (prozeduraler Punkt-Shader, keine Assets).
 *  fx_light         Explosions-Licht Welt: Licht-Quad je Welt-RT (c += c * L * warm,
 *                   Radialabfall um das Energiezentrum der additiven Effekte).
 *  fx_light_cockpit Explosions-Licht Cockpit: Nachbearbeitung des gezeigten Bildes
 *                   (wie W121 Cockpit-Licht), Abklingen in Echtzeit je gezeigtem Bild.
 *  fx_interp        120 FPS: Effekt-Draws mit gleicher Signatur und neuen Positionen
 *                   (Partikel) mit der normalen statt der strengen (0,3x) Sprunggrenze
 *                   zwischenrechnen (render_interp.c ip_match).
 *
 * 120 FPS: Soft-/Glut-/Licht-Draws stehen mit ihren Parametern (has_tex-Bits,
 * ip_op_t.fxp) in der Aufzeichnung; die Wiedergabe kopiert die Tiefe ihres
 * Schatten-Ziels an derselben Stelle -> exakte Wiedergabe bitgleich (verify).
 * Eigene Ressourcen: Satz 0 = Spiel-Thread, Satz 1 = Wiedergabe (Render-Thread). */
#include "render_int.h"
#include "sb_profile.h" /* W229 SBA() */
#include "render_qa.h"
#include "render_fx_rem.h"
#include "render_sbfx.h" /* W580 SB-FX: HLSL-Bausteine */
#include <math.h>
#include "sb_state.h" /* W232: sb_in_mission */

void sb_render_shot_name(const char *name, ID3D11Resource *src); /* d3d11_render.c */
extern unsigned g_rq_wfog_col, g_rq_wfog_f; /* render_shade.c: Nebel des Spiels (W589 Hoehennebel) */
extern float g_rq_wfog_en;
static int fx_sbfx2_any(void);

int g_fxr_bypass;
unsigned g_fxr_reck;
float g_fxr_recp[8];
static unsigned g_fxr_mask = 0xFu; /* A/B: 1 soft, 2 Glut, 4 Licht Welt, 8 Licht Cockpit */

#define FXB_SOFT 1u
#define FXB_EMB 2u
#define FXB_LIGHT 4u
#define FXB_CKP 8u

static int fx_on(int v, unsigned b) { return v > 0 && (g_fxr_mask & b) && !g_fxr_bypass; }

/* Launcher: [remaster] remaster=1 + fx_enhanced=1 (bisher Platzhalter, W103) und
 * keine Einzelwerte gesetzt -> Effekte des Presets Remastered (einmal beim Start; bis W626 "Remastered dezent",
 * die Spalte gibt es nicht mehr - Remastered ist ihr naechster Verwandter). */
static int fx_cfg_done;
static void fx_cfg_once(void)
{
    fx_cfg_done = 1;
    if (g_cfg.remaster && g_cfg.fx_enhanced && !g_cfg.fx_soft && !g_cfg.fx_embers && !g_cfg.fx_light &&
        !g_cfg.fx_light_cockpit && !g_cfg.fx_interp) {
        fxr_preset_apply(2);
        HLOG_I("FXR: remaster=1 fx_enhanced=1 -> Effekte Remastered (soft=%d glut=%d licht=%d cockpit=%d interp=%d)",
               g_cfg.fx_soft, g_cfg.fx_embers, g_cfg.fx_light, g_cfg.fx_light_cockpit, g_cfg.fx_interp);
    }
}

int fxr_active(void)
{
    if (!fx_cfg_done) { fx_cfg_once(); }
    return g_cfg.fx_soft > 0 || g_cfg.fx_embers > 0 || g_cfg.fx_light > 0 || g_cfg.fx_light_cockpit > 0 ||
           g_cfg.fx_interp || g_cfg.fxr_diag || g_cfg.fxr_ab || g_cfg.world_ao > 0 || g_cfg.fx_glow > 0 || /* W580 */
           fx_sbfx2_any(); /* W589 */
}
int fxr_ckp_active(void) { return g_cfg.fx_light_cockpit > 0 || g_cfg.fxr_ab; }

/* ------------------------------------------------------------------ */
/* Shader                                                              */
/* ------------------------------------------------------------------ */
/* IM-kompatibel (gleiche Eingaenge wie g_im_ps, b0 = mvp + has_tex). */
static const char kFXR_PS[] =
    "cbuffer CB : register(b0) { row_major float4x4 mvp; uint has_tex; };\n"
    "cbuffer FX : register(b2) { float4 fxp; float4 fxq; };\n"
    "Texture2D tex : register(t0);\n"
    "Texture2D<float> dep : register(t4);\n"
    "Texture2D ccp : register(t5);\n" /* W589 Farbkopie des Ziels (Hitzeflimmern) */
    "SamplerState samp : register(s0);\n"
    "struct PSIN { float4 pos : SV_Position; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
    SBFX_HLSL_AO /* W580 Kontaktschatten, render_sbfx.h */
    SBFX_HLSL_FX2 /* W589 Bildraum-Paesse, render_sbfx.h */
    "float4 main(PSIN i) : SV_Target {\n"
    "  float4 c = i.col;\n"
    /* W589 SB-FX2: Art (Bits 8..11) 1 Punktlicht, 2 Hoehennebel, 3 Sonnenstrahlen, 4 Hitzeflimmern, 5 Glas, 6 DIAG Hoehe */
    "  if ((has_tex & 0x80000000u) != 0u) { uint md = (has_tex >> 8) & 15u;\n"
    "    if (md == 1u) { if (fxq.z > 1.5) { sbfx_vr = int4(fxq); } return float4(sbfx_plight(dep, i.pos.xy, fxp, fxp.z, i.uv, i.pos.z, c.a, c.rgb), 0.0); }\n"
    "    if (md == 2u || md == 6u) { float3 up = float3(i.uv.x, -sqrt(saturate(1.0 - dot(i.uv, i.uv))), i.uv.y);\n"
    "      if (md == 6u) { uint dw, dh; dep.GetDimensions(dw, dh); int2 mx = int2((int)dw - 1, (int)dh - 1);\n"
    "        float zz = dep.Load(int3(i.pos.xy, 0)); if (zz >= 1.0) { return float4(0.2, 0.3, 0.8, 1.0); }\n"
    "        float3 pp = sbfx_pos(dep, int2(i.pos.xy), mx, fxp, float2((float)dw, (float)dh) * 0.5, max(fxp.z, 1.0)); float hh = dot(pp, up);\n"
    "        return float4(frac(hh), saturate(-hh / 10.0), saturate(hh / 10.0), 1.0); }\n"
    "      float f = sbfx_hfog(dep, i.pos.xy, fxp, fxq, up) * c.a; return float4(c.rgb * f, f); }\n"
    "    if (md == 3u) { if (fxp.z > 1.5) { sbfx_vr = int4(fxp); } float r = sbfx_rays(dep, i.pos.xy, fxq.xy, fxq.z);\n"
    "      float fall = exp(-length(i.pos.xy - fxq.xy) / max(fxq.w, 1.0)); return float4(c.rgb * (r * fall), 1.0); }\n"
    "    if (md == 4u) { float3 h = sbfx_haze(dep, i.pos.xy, i.uv, i.pos.z, fxp, fxq.x, fxq.y);\n"
    "      uint cw, ch; ccp.GetDimensions(cw, ch); int2 q = clamp(int2(i.pos.xy + h.xy), int2(0, 0), int2((int)cw - 1, (int)ch - 1));\n"
    "      float m = h.z * c.a; return float4(ccp.Load(int3(q, 0)).rgb * m, m); }\n"
    "    if (md == 5u) { return sbfx_glass(i.pos.xy, fxq, fxp.x); }\n"
    "    return float4(0.0, 0.0, 0.0, 0.0); }\n"
    "  if ((has_tex & 0x40000000u) != 0u) {\n"
    "    if (fxq.z >= 1.5) { float zd = dep.Load(int3(i.pos.xy, 0)); float wd = fxp.y / (zd - fxp.x);\n" /* DIAG fx_ao_view 2/3 */
    "      if (fxq.z >= 2.5) { return float4(saturate((zd - 0.9) * 10.0), saturate((zd - 0.99) * 100.0), saturate((zd - 0.999) * 1000.0), 1.0); }\n"
    "      return float4(frac(wd / 10.0), saturate(wd / 200.0), zd >= 1.0 ? 1.0 : 0.0, 1.0); }\n"
    "    if (c.z > 1.5) { sbfx_vr = int4(c); }\n" /* W589: Viewport aus der Vertexfarbe */
    "    float ao = sbfx_ao(dep, i.pos.xy, fxp, fxq); return float4(ao, ao, ao, 1.0); }\n"
    /* W580 Leuchten: Halo (weicher Abfall) um additive Effekte, gegen die Szenentiefe weich ausgeblendet */
    "  if ((has_tex & 0x20000000u) != 0u) {\n"
    "    float2 d = i.uv * 2.0 - 1.0; float a = saturate(1.0 - dot(d, d)); a = a * a * a;\n"
    "    float zs = dep.Load(int3(i.pos.xy, 0)); float wp = fxp.y / (i.pos.z - fxp.x); float ws = fxp.y / (zs - fxp.x);\n"
    "    float f = (zs >= 1.0) ? 1.0 : saturate((ws - wp) / max(wp, 1e-4) * fxp.z + 0.35);\n"
    "    return float4(c.rgb, c.a * a * f); }\n"
    "  if ((has_tex & 0x08000000u) != 0u) {\n"   /* Glutpunkt */
    "    float2 d = i.uv * 2.0 - 1.0; float a = saturate(1.0 - dot(d, d)); a = a * a;\n"
    "    return float4(c.rgb, c.a * a); }\n"
    "  if ((has_tex & 0x10000000u) != 0u) {\n"   /* Licht-Quad: c * L * Abfall (Blend DEST_COLOR/ONE) */
    "    float2 d = (i.pos.xy * fxq.w - fxq.xy) / max(fxq.z, 1.0); float f = saturate(1.0 - dot(d, d));\n"
    "    return float4(c.rgb * (f * f), 0.0); }\n"
    "  if ((has_tex & 1u) != 0) { float4 t = tex.Sample(samp, i.uv); c *= t;\n"
    "    if ((has_tex & 0x1000000u) != 0u && t.a < (0.5 / 255.0)) { discard; } }\n"
    "  uint af = (has_tex >> 8) & 15u;\n"
    "  if (af != 0u) { uint a8 = (uint)(saturate(c.a) * 255.0 + 0.5); uint r8 = (has_tex >> 16) & 255u;\n"
    "    bool ok = (af == 2u) ? (a8 < r8) : (af == 3u) ? (a8 == r8) : (af == 4u) ? (a8 <= r8) :\n"
    "              (af == 5u) ? (a8 > r8) : (af == 6u) ? (a8 != r8) : (af == 7u) ? (a8 >= r8) : (af == 8u);\n"
    "    if (!ok) { discard; } }\n"
    "  if ((has_tex & 0x02000000u) != 0u) {\n"   /* weicher Partikel */
    "    float zs = dep.Load(int3(i.pos.xy, 0));\n"
    "    float wp = fxp.y / (i.pos.z - fxp.x); float ws = fxp.y / (zs - fxp.x);\n"
    "    float f = (zs >= 1.0) ? 1.0 : saturate((ws - wp) * fxp.z);\n"
    "    c.a *= f; if ((has_tex & 0x04000000u) != 0u) { c.rgb *= f; } }\n";
/* W302 AMD-ARTIFACTS: Schluss mit shader_nan_mark / post_sanitize (sb_nan_hlsl_c) */
static const char kFXR_PS_END[] = "  return c;\n}\n";

/* Cockpit-Licht (Nachbearbeitung): Vollbild-Dreieck, Blend DEST_COLOR/ONE. */
static const char kFXR_PVS[] =
    "float4 main(uint id : SV_VertexID) : SV_Position {\n"
    "  float2 p = float2((id == 1u) ? 3.0 : -1.0, (id == 2u) ? -3.0 : 1.0); return float4(p, 0.0, 1.0); }\n";
static const char kFXR_PPS[] =
    "cbuffer P : register(b0) { float4 col; float4 geo; };\n" /* col.rgb = warm * L; geo = Zentrum xy, Radius, Grundanteil */
    "float4 main(float4 pos : SV_Position) : SV_Target {\n"
    "  float2 d = (pos.xy - geo.xy) / max(geo.z, 1.0); float f = geo.w + (1.0 - geo.w) * saturate(1.0 - 0.5 * dot(d, d));\n"
    "  return float4(col.rgb * f, 0.0); }\n";

#define FXR_BPTR(b) ((b)->lpVtbl->GetBufferPointer(b))
#define FXR_BSIZE(b) ((b)->lpVtbl->GetBufferSize(b))
#define FXR_BREL(b) ((b)->lpVtbl->Release(b))

static ID3D11PixelShader *fx_ps;
static ID3D11VertexShader *fx_pvs;
static ID3D11PixelShader *fx_pps;
static ID3D11Buffer *fx_cb[2];   /* b2: Satz 0 Spiel, 1 Wiedergabe */
static ID3D11Buffer *fx_pcb;     /* Cockpit-Licht */
static ID3D11Buffer *fx_vb;      /* Glut-/Licht-Vertices (Spiel-Thread) */
static ID3D11BlendState *fx_bs_add, *fx_bs_light, *fx_bs_mul, *fx_bs_opq; /* W580: mul = Kontaktschatten, opq = Ansicht */
static ID3D11BlendState *fx_bs_pre; /* W589: vormultipliert (ONE/INV_SRC_ALPHA): Hoehennebel, Flimmern, Glas */
static ID3D11DepthStencilState *fx_ds_off;
static ID3D11RasterizerState *fx_rs;
static int fx_state; /* 0 = noch nicht, 1 = bereit, -1 = gescheitert */

#define FXR_EMAX 192u                 /* Glutpunkte gesamt */
#define FXR_VBN (FXR_EMAX * 6u)

typedef struct { ID3D11Texture2D *t; ID3D11ShaderResourceView *srv; unsigned w, h; } fx_dc_t;
static fx_dc_t fx_dc[2][4];           /* Tiefen-Kopien je Satz */

static int fx_init(void)
{
    ID3DBlob *b = NULL;
    D3D11_BUFFER_DESC bd;
    D3D11_BLEND_DESC bl;
    D3D11_DEPTH_STENCIL_DESC dsd;
    D3D11_RASTERIZER_DESC rd;
    HRESULT hr = S_OK;
    int k;
    if (fx_state) { return fx_state > 0; }
    fx_state = -1;
    if (!g_dev) { return 0; }
    {   /* W302: Effekt-PS mit NaN-Schluss (shader_nan_mark / post_sanitize) */
        static char src[sizeof kFXR_PS + 512];
        _snprintf_s(src, sizeof src, _TRUNCATE, "%s%s%s", kFXR_PS, sb_nan_hlsl_c(), kFXR_PS_END);
        if (!sb_im_compile(src, "ps_4_0", &b)) { HLOG_E("FXR: Effekt-PS nicht uebersetzt -> Optionen wirkungslos"); return 0; }
    }
    hr = ID3D11Device_CreatePixelShader(g_dev, FXR_BPTR(b), FXR_BSIZE(b), NULL, &fx_ps);
    FXR_BREL(b); b = NULL;
    if (SUCCEEDED(hr) && sb_im_compile(kFXR_PVS, "vs_4_0", &b)) {
        hr = ID3D11Device_CreateVertexShader(g_dev, FXR_BPTR(b), FXR_BSIZE(b), NULL, &fx_pvs);
        FXR_BREL(b); b = NULL;
    } else { hr = E_FAIL; }
    if (SUCCEEDED(hr) && sb_im_compile(kFXR_PPS, "ps_4_0", &b)) {
        hr = ID3D11Device_CreatePixelShader(g_dev, FXR_BPTR(b), FXR_BSIZE(b), NULL, &fx_pps);
        FXR_BREL(b); b = NULL;
    } else { hr = E_FAIL; }
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = 32;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    for (k = 0; k < 2 && SUCCEEDED(hr); k++) { hr = ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &fx_cb[k]); }
    if (SUCCEEDED(hr)) { hr = ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &fx_pcb); }
    if (SUCCEEDED(hr)) {
        bd.ByteWidth = (UINT)(sizeof(im_vertex_t) * FXR_VBN);
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        hr = ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &fx_vb);
    }
    if (SUCCEEDED(hr)) {
        memset(&bl, 0, sizeof bl);
        bl.RenderTarget[0].BlendEnable = TRUE;
        bl.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bl.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
        bl.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
        bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        hr = ID3D11Device_CreateBlendState(g_dev, &bl, &fx_bs_add);
        if (SUCCEEDED(hr)) {
            bl.RenderTarget[0].SrcBlend = D3D11_BLEND_DEST_COLOR; /* c + c * L */
            bl.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
            hr = ID3D11Device_CreateBlendState(g_dev, &bl, &fx_bs_light);
        }
        if (SUCCEEDED(hr)) { /* W580: c * ao */
            bl.RenderTarget[0].SrcBlend = D3D11_BLEND_DEST_COLOR;
            bl.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
            hr = ID3D11Device_CreateBlendState(g_dev, &bl, &fx_bs_mul);
        }
        if (SUCCEEDED(hr)) { /* W589: c = src + c * (1 - src.a) */
            bl.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
            bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            hr = ID3D11Device_CreateBlendState(g_dev, &bl, &fx_bs_pre);
        }
        if (SUCCEEDED(hr)) { /* W580 DIAG fx_ao_view: Verdeckung deckend */
            bl.RenderTarget[0].BlendEnable = FALSE;
            bl.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
            hr = ID3D11Device_CreateBlendState(g_dev, &bl, &fx_bs_opq);
        }
    }
    if (SUCCEEDED(hr)) {
        memset(&dsd, 0, sizeof dsd);
        dsd.DepthEnable = FALSE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dsd.DepthFunc = D3D11_COMPARISON_ALWAYS;
        hr = ID3D11Device_CreateDepthStencilState(g_dev, &dsd, &fx_ds_off);
    }
    if (SUCCEEDED(hr)) {
        memset(&rd, 0, sizeof rd);
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        rd.DepthClipEnable = TRUE;
        hr = ID3D11Device_CreateRasterizerState(g_dev, &rd, &fx_rs);
    }
    if (FAILED(hr) || !fx_ps || !fx_pvs || !fx_pps) {
        HLOG_E("FXR: Ressourcen gescheitert (hr=0x%08lX) -> Effekt-Optionen wirkungslos", (unsigned long)hr);
        return 0;
    }
    fx_state = 1;
    HLOG_I("FXR: bereit (soft=%d glut=%d licht=%d cockpit=%d interp=%d)", g_cfg.fx_soft, g_cfg.fx_embers,
           g_cfg.fx_light, g_cfg.fx_light_cockpit, g_cfg.fx_interp);
    return 1;
}

static void fx_cb_write(ID3D11DeviceContext *c, ID3D11Buffer *cb, const float p[8])
{
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ID3D11DeviceContext_Map(c, (ID3D11Resource *)cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, p, 32);
        ID3D11DeviceContext_Unmap(c, (ID3D11Resource *)cb, 0);
    }
}

/* Tiefe des gebundenen DSV in eine lesbare Kopie (Satz set). Rueckgabe SRV. */
static ID3D11ShaderResourceView *fx_depth_copy(ID3D11DeviceContext *c, ID3D11DepthStencilView *dsv, int set)
{
    ID3D11Resource *res = NULL;
    D3D11_TEXTURE2D_DESC td;
    fx_dc_t *e = NULL;
    int k;
    static unsigned nlog;
    if (!dsv) { return NULL; }
    ID3D11DepthStencilView_GetResource(dsv, &res);
    if (!res) { return NULL; }
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &td);
    if (td.SampleDesc.Count != 1 || (td.Format != DXGI_FORMAT_D24_UNORM_S8_UINT && td.Format != DXGI_FORMAT_R24G8_TYPELESS)) {
        ID3D11Resource_Release(res);
        return NULL;
    }
    for (k = 0; k < 4; k++) { if (fx_dc[set][k].t && fx_dc[set][k].w == td.Width && fx_dc[set][k].h == td.Height) { e = &fx_dc[set][k]; break; } }
    if (!e) {
        for (k = 0; k < 4 && fx_dc[set][k].t; k++) {}
        if (k == 4) { /* voll: ersten Eintrag ersetzen */
            k = 0;
            if (fx_dc[set][0].srv) { ID3D11ShaderResourceView_Release(fx_dc[set][0].srv); }
            if (fx_dc[set][0].t) { ID3D11Texture2D_Release(fx_dc[set][0].t); }
            memset(&fx_dc[set][0], 0, sizeof fx_dc[set][0]);
        }
        e = &fx_dc[set][k];
        {
            D3D11_TEXTURE2D_DESC nd = td;
            D3D11_SHADER_RESOURCE_VIEW_DESC vd;
            nd.Format = DXGI_FORMAT_R24G8_TYPELESS;
            nd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            nd.Usage = D3D11_USAGE_DEFAULT;
            nd.CPUAccessFlags = 0;
            nd.MiscFlags = 0;
            nd.MipLevels = 1;
            nd.ArraySize = 1;
            if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &nd, NULL, &e->t)) || !e->t) {
                e->t = NULL; ID3D11Resource_Release(res); return NULL;
            }
            memset(&vd, 0, sizeof vd);
            vd.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            vd.Texture2D.MipLevels = 1;
            if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)e->t, &vd, &e->srv)) || !e->srv) {
                ID3D11Texture2D_Release(e->t); e->t = NULL; e->srv = NULL; ID3D11Resource_Release(res); return NULL;
            }
            e->w = td.Width; e->h = td.Height;
            if (nlog < 8u) { nlog++; HLOG_I("FXR Tiefen-Kopie #%u: Satz %d %ux%u (Quelle fmt %u)", nlog, set, td.Width, td.Height, (unsigned)td.Format); }
        }
    }
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)e->t, res);
    ID3D11Resource_Release(res);
    return e->srv;
}

/* ------------------------------------------------------------------ */
/* Zustand je Bild / je Draw                                           */
/* ------------------------------------------------------------------ */
static unsigned fx_frame = 0xFFFFFFFFu;       /* Present-Nr. des laufenden Bildes */
static int fx_mission;                         /* laufendes Bild: Mission (Szene 0x2C, mloop 1) */
static unsigned fx_n3d[RTT_MAX], fx_n3d_prev[RTT_MAX];
static unsigned fx_done[RTT_MAX];              /* Bild, in dem Zusatz-Draws fuer das RT liefen (+1) */
static float fx_e[RTT_MAX], fx_ex[RTT_MAX], fx_ey[RTT_MAX];    /* Energie + Schwerpunkt (laufendes Bild) */
static float fx_ep[RTT_MAX], fx_epx[RTT_MAX], fx_epy[RTT_MAX]; /* Vorbild */
static float fx_lw[RTT_MAX];                   /* Licht Welt je RT (Tick-Takt) */
static float fx_lmain;                         /* Energie des groessten Welt-RTs (Vorbild) */
static int fx_main_slot = -1;
static unsigned fx_main_pw;

typedef struct {
    int cls;            /* 1 = Effekt-Draw in Welt-RT */
    unsigned bits;      /* has_tex-Zusatz */
    float p[8];         /* b2 */
    float rc[3], rr;    /* Roh-Schwerpunkt/-Radius (Weltraum) */
    int additive, srcone;
    int slot;
    float m[4][4];      /* VS-Matrix (Clip) */
    float scx, scy, ofx, ofy;
} fx_cur_t;
static fx_cur_t fx_cur;

/* Glut: Glutpunkte im Objektraum ihres Emitters (Billboard des Effekt-Draws;
 * die VS-Matrix der Effekte enthaelt die Modell-Transformation, Rohpositionen
 * liegen um den Ursprung). Der Emitter folgt seinem Billboard (gleiches RT,
 * gleicher Rohradius, Bildschirmnaehe) und uebernimmt je Bild dessen Matrix. */
typedef struct { float p[3], v[3], age, life, size, heat; int em; } fx_ember_t;
static fx_ember_t fx_em[FXR_EMAX];
static unsigned fx_em_alive, fx_em_spawned;
typedef struct {
    int used, slot;
    float m[4][4], scx, scy, ofx, ofy;
    float rr, sx, sy, up[3], age;
    unsigned upd;
    float uv[2];   /* UV von Vertex 0 beim letzten Bild (Animation = Explosion/Feuer, statisch = Lampe) */
    int burst;     /* Ausbruch schon erzeugt */
} fx_emit_t;
#define FXR_NEMIT 24
static fx_emit_t fx_emit[FXR_NEMIT];
static unsigned fx_rng = 0x13572468u;

static float fx_rand(void) /* 0..1, deterministisch */
{
    fx_rng = fx_rng * 1664525u + 1013904223u;
    return (float)(fx_rng >> 8) * (1.0f / 16777216.0f);
}

static void fx_sim_step(void)
{
    const float dt = 1.0f / 30.0f; /* ein Spiel-Tick */
    unsigned i, alive = 0, nem[FXR_NEMIT];
    memset(nem, 0, sizeof nem);
    for (i = 0; i < FXR_EMAX; i++) {
        fx_ember_t *e = &fx_em[i];
        const fx_emit_t *m;
        float g, drag;
        int k;
        if (e->life <= 0.0f) { continue; }
        e->age += dt;
        if (e->age >= e->life || e->em < 0 || e->em >= FXR_NEMIT) { e->life = 0.0f; continue; }
        m = &fx_emit[e->em];
        g = m->rr * 2.6f; /* Schwerkraft relativ zur Billboard-Groesse (Massstab des Objektraums) */
        drag = 1.0f - 1.1f * dt;
        for (k = 0; k < 3; k++) {
            e->v[k] = e->v[k] * drag - m->up[k] * g * dt;
            e->p[k] += e->v[k] * dt;
        }
        nem[e->em]++;
        alive++;
    }
    for (i = 0; i < (unsigned)FXR_NEMIT; i++) {
        if (!fx_emit[i].used) { continue; }
        fx_emit[i].age += dt;
        if (g_present_no - fx_emit[i].upd > 6u && !nem[i]) { fx_emit[i].used = 0; } /* Billboard weg, Glut verloschen */
    }
    fx_em_alive = alive;
}

static void fx_new_frame(void)
{
    int s;
    fx_frame = g_present_no;
    fx_mission = rq_in_mission();
    fx_lmain = 0.0f;
    fx_main_slot = -1; fx_main_pw = 0;
    for (s = 0; s < g_rtt_n && s < RTT_MAX; s++) {
        float ep = fx_e[s];
        fx_ep[s] = ep;
        fx_epx[s] = ep > 0.0f ? fx_ex[s] / ep : 0.0f;
        fx_epy[s] = ep > 0.0f ? fx_ey[s] / ep : 0.0f;
        fx_e[s] = fx_ex[s] = fx_ey[s] = 0.0f;
        fx_n3d_prev[s] = fx_n3d[s];
        fx_n3d[s] = 0;
        /* Licht: sofort hoch, Abklingen ~0,2 s */
        {
            float tgt = ep * 3.0f;
            if (tgt > 1.0f) { tgt = 1.0f; }
            fx_lw[s] = fx_lw[s] * 0.82f;
            if (tgt > fx_lw[s]) { fx_lw[s] = tgt; }
        }
        if ((fx_n3d_prev[s] >= 32u) && g_rtt[s].pw > fx_main_pw) { fx_main_pw = g_rtt[s].pw; fx_main_slot = s; }
    }
    if (fx_main_slot >= 0) { fx_lmain = fx_ep[fx_main_slot]; }
    if (fx_mission) { fx_sim_step(); }
}

static int fx_world_slot(int s)
{
    return s >= 0 && s < RTT_MAX && (fx_n3d[s] >= 32u || fx_n3d_prev[s] >= 32u);
}

/* ------------------------------------------------------------------ */
/* render_im.c-Hooks                                                   */
/* ------------------------------------------------------------------ */
/* W580 SB-FX (Definitionen unten) */
static unsigned fx_fxseen[RTT_MAX];    /* letztes Bild (+1) mit Effekt-Draw im RT (Welt-RT, kein Schattenpass) */
static void fx_cam_note(void);
static int fx_sbfx_slot(int s);
static void fx_ao_draw(int slot, int why);
static void fx_vp_rect(float r[4], unsigned rw, unsigned rh); /* W589 */
static void fx_pre_pass(int slot, int why); /* W589 */
static void fx_up_note(int s);
int fxr_sbfx_on(void);

int fxr_pre(int vsh_em, const float m[4][4], const float zadd[4], const float *pos, size_t pst, unsigned n, int rhw,
            unsigned prim)
{
    unsigned on = 0, bs = 0, bd = 0, tf = 0, i;
    int tl = 0, slot;
    fx_cur.cls = 0; fx_cur.bits = 0;
    g_fxr_reck = 0;
    if (g_present_no != fx_frame) { fx_new_frame(); }
    if (!fx_mission || !rtt_active()) { return 0; }
    slot = g_rtt_bound;
    if (slot < 0 || slot >= RTT_MAX) { return 0; }
    if (!rhw && vsh_em != 2) { fx_n3d[slot]++; return 0; }
    if (vsh_em != 2 || g_submit_vb || n < 3u || prim < 5u || !fx_world_slot(slot)) { return 0; }
    sb_render_blend_state(&on, &bs, &bd);
    if (!on || rs_dmask != 0u) { return 0; }
    if (!sb_tex_xptr()) { return 0; }
    sb_tex_fmt(&tf, &tl);
    tf = (tf >> 8) & 0xFFu;
    if (tl || (tf != 0x0Cu && tf != 0x0Eu && tf != 0x0Fu)) { return 0; }
    fx_cur.cls = 1;
    fx_cur.slot = slot;
    fx_cur.additive = (bd == 2u);
    fx_cur.srcone = (bs == 2u);
    memcpy(fx_cur.m, m, sizeof fx_cur.m);
    fx_cur.m[2][3] += zadd[2];
    {   /* Bildschirm-Abbildung wie render_im.c (RT-Pfad der VSH-Emulation) */
        float vpw = (float)(g_vp_game.w ? g_vp_game.w : 640);
        float vph = (float)(g_vp_game.h ? g_vp_game.h : 480);
        fx_cur.scx = vpw * 0.5f; fx_cur.scy = -vph * 0.5f;
        fx_cur.ofx = vpw * 0.5f + (float)g_vp_game.x;
        fx_cur.ofy = vph * 0.5f + (float)g_vp_game.y;
    }
    {   /* Roh-Schwerpunkt/-Radius */
        float mn[3] = { 1e30f, 1e30f, 1e30f }, mx[3] = { -1e30f, -1e30f, -1e30f };
        int k;
        for (i = 0; i < n; i++) {
            const float *p = pos + (size_t)i * pst;
            for (k = 0; k < 3; k++) { if (p[k] < mn[k]) { mn[k] = p[k]; } if (p[k] > mx[k]) { mx[k] = p[k]; } }
        }
        for (k = 0; k < 3; k++) { fx_cur.rc[k] = 0.5f * (mn[k] + mx[k]); }
        fx_cur.rr = 0.5f * sqrtf((mx[0] - mn[0]) * (mx[0] - mn[0]) + (mx[1] - mn[1]) * (mx[1] - mn[1]) +
                                 (mx[2] - mn[2]) * (mx[2] - mn[2]));
    }
    if (fxr_sbfx_on() && !g_sba_loc) { /* W580 SB-FX, W589 SB-FX2 */
        fx_cam_note();
        fx_fxseen[slot] = g_present_no + 1u;
        /* Kontaktschatten, W589 Punktlicht + Hoehennebel vor dem ersten Effekt des Bildes (Rauch/Feuer bleiben
         * unverdunkelt bzw. unbenebelt) */
        if ((g_cfg.world_ao > 0 || g_cfg.fx_plight > 0 || g_cfg.world_hfog > 0 || g_cfg.fx_ao_view == 4) &&
            fx_sbfx_slot(slot) && fx_n3d[slot] >= 32u && fx_init()) { fx_pre_pass(slot, 0); }
    }
    g_fxr_reck = 1;
    if (fx_on(g_cfg.fx_soft, FXB_SOFT) && (bs == 5u || bs == 2u) && fx_cur.rr > 0.0f) {
        const float *r2 = fx_cur.m[2], *r3 = fx_cur.m[3];
        float d33 = r3[0] * r3[0] + r3[1] * r3[1] + r3[2] * r3[2];
        float d22 = r2[0] * r2[0] + r2[1] * r2[1] + r2[2] * r2[2];
        if (d33 > 1e-12f && d22 > 1e-12f) {
            float A = (r2[0] * r3[0] + r2[1] * r3[1] + r2[2] * r3[2]) / d33;
            float B = r2[3] - A * r3[3];
            float ex = r2[0] - A * r3[0], ey = r2[1] - A * r3[1], ez = r2[2] - A * r3[2];
            float res = sqrtf((ex * ex + ey * ey + ez * ez) / d22);
            float range = fx_cur.rr * 0.2f * (float)g_cfg.fx_soft / 100.0f;
            static unsigned nlog;
            if (res < 0.02f && fabsf(B) > 1e-9f && range > 1e-6f) {
                memset(fx_cur.p, 0, sizeof fx_cur.p);
                fx_cur.p[0] = A; fx_cur.p[1] = B; fx_cur.p[2] = 1.0f / range;
                fx_cur.bits = FXR_BIT_SOFT | (fx_cur.srcone ? FXR_BIT_RGB : 0u);
            }
            if (nlog < 6u || (g_cfg.fxr_diag && nlog < 40u)) {
                nlog++;
                HLOG_I("FXR soft #%u f=%u slot=%d vs=0x%X A=%.6f B=%.6f rest=%.4f rr=%.3f reichweite=%.3f bl=%u/%u -> %s",
                       nlog, g_present_no, slot, g_im_shader, A, B, res, fx_cur.rr, range, bs, bd,
                       fx_cur.bits ? "weich" : "aus (Projektion)");
            }
        }
    }
    if (fx_cur.bits && g_rq_active) { g_rq_active = 0; } /* Shading-Pfad: Effekt ueber den IM-Pfad (gleiche Rechnung) */
    return 1;
}

unsigned fxr_draw_bits(void)
{
    if (fx_cur.bits) { memcpy(g_fxr_recp, fx_cur.p, sizeof g_fxr_recp); }
    return fx_cur.bits;
}

static int fx_ldirty = 1;
static void *fx_ldsv;
void fxr_note_other(void) { fx_ldirty = 1; }

void fxr_bind(void)
{
    ID3D11RenderTargetView *rtv = NULL;
    ID3D11DepthStencilView *dsv = NULL;
    ID3D11ShaderResourceView *srv;
    if (!fx_cur.bits) { fx_ldirty = 1; return; }
    if (!fx_init()) { return; }
    ID3D11DeviceContext_OMGetRenderTargets(g_ctx, 1, &rtv, &dsv);
    if (rtv) { ID3D11RenderTargetView_Release(rtv); }
    if (!dsv) { return; }
    if (fx_ldirty || (void *)dsv != fx_ldsv) {
        srv = fx_depth_copy(g_ctx, dsv, 0);
        fx_ldirty = 0; fx_ldsv = dsv;
    } else {
        srv = NULL;
        { int k; for (k = 0; k < 4; k++) { if (fx_dc[0][k].t) { D3D11_TEXTURE2D_DESC td; ID3D11Resource *r = NULL;
              ID3D11DepthStencilView_GetResource(dsv, &r);
              if (r) { ID3D11Texture2D_GetDesc((ID3D11Texture2D *)r, &td); ID3D11Resource_Release(r);
                       if (td.Width == fx_dc[0][k].w && td.Height == fx_dc[0][k].h) { srv = fx_dc[0][k].srv; break; } } } } }
    }
    ID3D11DepthStencilView_Release(dsv);
    if (!srv) { return; }
    fx_cb_write(g_ctx, fx_cb[0], fx_cur.p);
    ID3D11DeviceContext_PSSetShader(g_ctx, fx_ps, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 2, 1, &fx_cb[0]);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 4, 1, &srv);
}

/* Zusatz-Draw (Glut/Licht) mit dem Zustand des eben gezeichneten Effekts
 * (RT, DSV, Viewport, Tiefentest ohne Schreiben); eigener Blend/PS/VB. */
static void fx_extra_draw(const im_vertex_t *v, unsigned n, unsigned bits, const float p[8], int light)
{
    D3D11_MAPPED_SUBRESOURCE map;
    float mvp[16];
    unsigned rw = 0, rh = 0;
    UINT stride = sizeof(im_vertex_t), off = 0;
    ID3D11BlendState *sbs = NULL; FLOAT sbf[4]; UINT smask = 0;
    ID3D11DepthStencilState *sds = NULL; UINT sref = 0;
    ID3D11RasterizerState *srs = NULL;
    rtt_cur_dims(&rw, &rh);
    if (!rw || !rh || !n) { return; }
    memset(mvp, 0, sizeof mvp);
    mvp[0] = 2.0f / (float)rw; mvp[5] = -2.0f / (float)rh; mvp[10] = 1.0f;
    mvp[12] = -1.0f; mvp[13] = 1.0f; mvp[15] = 1.0f;
    if (FAILED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)fx_vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) { return; }
    memcpy(map.pData, v, n * sizeof *v);
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)fx_vb, 0);
    if (FAILED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_im_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) { return; }
    memcpy(map.pData, mvp, sizeof mvp);
    *(unsigned *)((unsigned char *)map.pData + 64) = bits;
    memset((unsigned char *)map.pData + 68, 0, 12); /* W678: b0-Korn-Felder = 0 (jeder Schreiber setzt alle 80 Byte) */
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_im_cb, 0);
    fx_cb_write(g_ctx, fx_cb[0], p);
    ID3D11DeviceContext_OMGetBlendState(g_ctx, &sbs, sbf, &smask);
    ID3D11DeviceContext_OMGetDepthStencilState(g_ctx, &sds, &sref);
    ID3D11DeviceContext_RSGetState(g_ctx, &srs);
    {
        static const FLOAT one[4] = { 1, 1, 1, 1 };
        /* light: 0 additiv (Tiefentest des Effekts), 1 Licht, W580: 2 Kontaktschatten (c * ao), 3 additiv ohne
         * Tiefentest (Leuchten, weich ueber die Tiefen-Kopie), 4 deckend (DIAG fx_ao_view); 1..4 ohne Tiefentest */
        /* W589: 5 vormultipliert ohne Tiefentest (Hoehennebel, Flimmern, Glas) */
        ID3D11DeviceContext_OMSetBlendState(g_ctx, light == 1 ? fx_bs_light : light == 2 ? fx_bs_mul :
                                                   light == 4 ? fx_bs_opq : light == 5 ? fx_bs_pre : fx_bs_add, one, 0xFFFFFFFFu);
    }
    if (light) { ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, fx_ds_off, 0); }
    ID3D11DeviceContext_RSSetState(g_ctx, fx_rs);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, g_im_layout);
    ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, &fx_vb, &stride, &off);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_im_vs, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 0, 1, &g_im_cb);
    ID3D11DeviceContext_PSSetShader(g_ctx, fx_ps, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 0, 1, &g_im_cb);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 2, 1, &fx_cb[0]);
    if (g_ip_recording) { /* 120 FPS: Zusatz-Draw mit Parametern aufzeichnen (Zustand jetzt gebunden) */
        /* FIX(W589): Vor-Pass (fx_pre_pass) laeuft in fxr_pre mitten im Effekt-Draw, dessen Shading-Eingaenge schon
         * gepackt sind (g_rq_active) -> ohne Aussetzen zeichnete die Wiedergabe das Vollbild-Quad als Shading-Draw
         * (interp_verify: Kontaktschatten/Punktlicht/Hoehennebel wichen ab) */
        const int rqa = g_rq_active;
        g_rq_active = 0;
        g_fxr_reck = 2;
        memcpy(g_fxr_recp, p, sizeof g_fxr_recp);
        g_ip_sigparts[0] = 0xF0E3u; g_ip_sigparts[1] = 0; g_ip_sigparts[2] = bits;
        sb_interp_rec_draw(v, n, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, mvp, bits, 1,
                           0x3B3E0000u ^ bits ^ (light ? 0x55u ^ ((unsigned)(light - 1) << 4) : 0x77u), 0x3B3E0000u ^ n, 0xFFFFFFFFu);
        g_fxr_reck = 0;
        g_rq_active = rqa;
        /* rec_draw kann ein faelliges Zwischenbild zeigen (Zustand gesichert/zurueck) -> VB/CB neu */
        ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, &fx_vb, &stride, &off);
    }
    ID3D11DeviceContext_Draw(g_ctx, n, 0);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, sbs, sbf, smask);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, sds, sref);
    ID3D11DeviceContext_RSSetState(g_ctx, srs);
    if (sbs) { ID3D11BlendState_Release(sbs); }
    if (sds) { ID3D11DepthStencilState_Release(sds); }
    if (srs) { ID3D11RasterizerState_Release(srs); }
}

/* additiver Effekt-Draw (Bildschirm-Schwerpunkt cx/cy, Groesse sz in RT-Pixeln):
 * vorhandenen Emitter nachfuehren oder neuen anlegen + Ausbruch */
static void fx_embers_note(float cx, float cy, float sz, const float uv[2])
{
    unsigned i, want, got = 0;
    int fe = -1, hit = -1;
    float r = fx_cur.rr, lim = sz > 8.0f ? sz : 8.0f;
    for (i = 0; i < (unsigned)FXR_NEMIT; i++) {
        fx_emit_t *e = &fx_emit[i];
        if (!e->used) { if (fe < 0) { fe = (int)i; } continue; }
        if (e->slot == fx_cur.slot && fabsf(e->rr - r) <= 0.02f * r && g_present_no - e->upd <= 4u &&
            fabsf(e->sx - cx) < lim && fabsf(e->sy - cy) < lim) { hit = (int)i; break; }
    }
    if (hit >= 0) { /* Billboard dieses Emitters: Matrix/Lage nachfuehren */
        fx_emit_t *e = &fx_emit[hit];
        memcpy(e->m, fx_cur.m, sizeof e->m);
        e->scx = fx_cur.scx; e->scy = fx_cur.scy; e->ofx = fx_cur.ofx; e->ofy = fx_cur.ofy;
        e->sx = cx; e->sy = cy; e->upd = g_present_no;
        if (e->burst || (fabsf(uv[0] - e->uv[0]) < 1e-4f && fabsf(uv[1] - e->uv[1]) < 1e-4f)) {
            e->uv[0] = uv[0]; e->uv[1] = uv[1];
            return; /* statisch (Lampe/Leuchte) oder Ausbruch schon erzeugt */
        }
        e->uv[0] = uv[0]; e->uv[1] = uv[1];
        e->burst = 1;
        fe = hit; /* animiertes Billboard (Explosion/Feuer): einmal Ausbruch */
    } else {
    if (fe < 0 || r <= 0.0f) { return; }
    {
        fx_emit_t *e = &fx_emit[fe];
        float ux = fx_cur.m[1][0], uy = fx_cur.m[1][1], uz = fx_cur.m[1][2];
        float l = sqrtf(ux * ux + uy * uy + uz * uz);
        memset(e, 0, sizeof *e);
        e->used = 1; e->slot = fx_cur.slot;
        memcpy(e->m, fx_cur.m, sizeof e->m);
        e->scx = fx_cur.scx; e->scy = fx_cur.scy; e->ofx = fx_cur.ofx; e->ofy = fx_cur.ofy;
        e->rr = r; e->sx = cx; e->sy = cy; e->upd = g_present_no;
        /* "oben" = Bildschirm-y-Zeile der Matrix im Objektraum */
        if (l > 1e-12f) { e->up[0] = ux / l; e->up[1] = uy / l; e->up[2] = uz / l; } else { e->up[1] = 1.0f; }
        e->uv[0] = uv[0]; e->uv[1] = uv[1];
    }
    return; /* neu: erst beim naechsten Bild mit geaenderter UV (Animation) ausbrechen */
    }
    want = (unsigned)(18.0f * (float)g_cfg.fx_embers / 100.0f + 0.5f);
    if (want < 2u) { want = 2u; }
    fx_rng ^= (unsigned)(cx * 131.0f) ^ ((unsigned)(cy * 977.0f) << 7) ^ g_present_no;
    for (i = 0; i < FXR_EMAX && got < want; i++) {
        fx_ember_t *e = &fx_em[i];
        const float *up = fx_emit[fe].up;
        float d[3], l, sp;
        int k;
        if (e->life > 0.0f) { continue; }
        for (k = 0; k < 3; k++) { d[k] = fx_rand() * 2.0f - 1.0f; }
        l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l < 1e-3f) { d[0] = 0.0f; d[1] = 0.0f; d[2] = 0.0f; l = 1.0f; }
        sp = r * (1.0f + 1.4f * fx_rand());
        for (k = 0; k < 3; k++) {
            e->p[k] = fx_cur.rc[k] + d[k] / l * r * 0.3f * fx_rand();
            e->v[k] = (d[k] / l * 0.9f + up[k] * 1.0f) * sp;
        }
        e->age = 0.0f;
        e->life = 0.6f + 0.8f * fx_rand();
        e->size = r * (0.02f + 0.015f * fx_rand());
        e->heat = 0.7f + 0.3f * fx_rand();
        e->em = fe;
        got++;
    }
    fx_em_spawned += got;
    if (g_cfg.fxr_diag && fx_em_spawned <= 400u) {
        HLOG_I("FXR glut f=%u neu=%u (gesamt %u) emitter=%d slot=%d bild=(%.1f,%.1f) r=%.3f vs=0x%X", g_present_no, got,
               fx_em_spawned, fe, fx_cur.slot, cx, cy, r, g_im_shader);
    }
}

static void fx_embers_draw(int slot)
{
    static im_vertex_t v[FXR_VBN];
    unsigned i, nv = 0, nvis = 0;
    float k = (float)g_cfg.fx_embers / 100.0f;
    float zp[8];
    if (k > 1.0f) { k = 1.0f; }
    memset(zp, 0, sizeof zp);
    for (i = 0; i < FXR_EMAX; i++) {
        const fx_ember_t *e = &fx_em[i];
        im_vertex_t q;
        unsigned j;
        static const float co[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
        memset(&q, 0, sizeof q);
        q.pos[3] = 1.0f;
        if (e->life > 0.0f && e->em >= 0 && fx_emit[e->em].slot == slot) {
            const fx_emit_t *em = &fx_emit[e->em];
            const float (*m)[4] = (const float (*)[4])em->m;
            float cx = e->p[0] * m[0][0] + e->p[1] * m[0][1] + e->p[2] * m[0][2] + m[0][3];
            float cy = e->p[0] * m[1][0] + e->p[1] * m[1][1] + e->p[2] * m[1][2] + m[1][3];
            float cz = e->p[0] * m[2][0] + e->p[1] * m[2][1] + e->p[2] * m[2][2] + m[2][3];
            float cw = e->p[0] * m[3][0] + e->p[1] * m[3][1] + e->p[2] * m[3][2] + m[3][3];
            if (cw > 1e-6f && cz > 0.0f && cz < cw) {
                float sxm = sqrtf(m[0][0] * m[0][0] + m[0][1] * m[0][1] + m[0][2] * m[0][2]);
                float px = cx / cw * em->scx + em->ofx;
                float py = cy / cw * em->scy + em->ofy;
                float pz = cz / cw;
                float s = e->size * sxm * em->scx / cw;
                float t = e->age / e->life, a;
                if (s < 0.7f) { s = 0.7f; }
                if (s > 8.0f) { s = 8.0f; }
                a = (1.0f - t); a = a * sqrtf(a) * k * e->heat;
                q.col[0] = 1.0f; q.col[1] = 0.8f - 0.45f * t; q.col[2] = 0.4f - 0.32f * t; q.col[3] = a;
                for (j = 0; j < 6u; j++) {
                    v[nv + j] = q;
                    v[nv + j].pos[0] = px + (co[j][0] * 2.0f - 1.0f) * s;
                    v[nv + j].pos[1] = py + (co[j][1] * 2.0f - 1.0f) * s;
                    v[nv + j].pos[2] = pz;
                    v[nv + j].uv[0] = co[j][0]; v[nv + j].uv[1] = co[j][1];
                }
                nv += 6u;
                nvis++;
                continue;
            }
        }
        for (j = 0; j < 6u; j++) { v[nv + j] = q; } /* tot/unsichtbar: entartet (feste Laenge -> Interp-Partner) */
        nv += 6u;
    }
    if (nvis) { fx_extra_draw(v, nv, FXR_BIT_SPARK, zp, 0); }
}

static void fx_light_draw(int slot)
{
    im_vertex_t v[6];
    float p[8], L = fx_lw[slot] * 0.45f * (float)g_cfg.fx_light / 100.0f; /* 100 %: hoechstens +45 % */
    unsigned rw = 0, rh = 0, j;
    static const float co[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    rtt_cur_dims(&rw, &rh);
    if (L < 0.01f || !rw || !rh) { return; }
    memset(v, 0, sizeof v);
    memset(p, 0, sizeof p);
    p[4] = fx_epx[slot]; p[5] = fx_epy[slot];
    p[6] = 0.55f * (float)(rw > rh ? rw : rh);
    p[7] = g_rtt[slot].pw ? (float)g_rtt[slot].w / (float)g_rtt[slot].pw : 1.0f; /* Ziel-Pixel -> Xbox-Pixel */
    for (j = 0; j < 6u; j++) {
        v[j].pos[0] = co[j][0] * (float)rw; v[j].pos[1] = co[j][1] * (float)rh; v[j].pos[2] = 0.0f; v[j].pos[3] = 1.0f;
        v[j].col[0] = L * 1.0f; v[j].col[1] = L * 0.62f; v[j].col[2] = L * 0.30f; v[j].col[3] = 1.0f;
    }
    fx_extra_draw(v, 6u, FXR_BIT_LIGHT, p, 1);
}

/* ------------------------------------------------------------------ */
/* W580 SB-FX: Kontaktschatten (world_ao) und Leuchten (fx_glow)       */
/* ------------------------------------------------------------------ */
/* Kamera aus den Effekt-Draws (gleiche Projektion fuer die ganze Welt-RT): z = A + B/w aus Zeile 2/3 der
 * VS-Matrix (W133), Brennweite in Xbox-Pixeln = |Zeile 1| / |Zeile 3| * Viewport-Hoehe/2. Gilt bis zur naechsten
 * Messung (die Projektion aendert sich in der Mission nicht; Fallback ohne Effekt im Bild). */
static int fx_cam_ok[RTT_MAX];         /* je Welt-RT (Hauptmonitor, FRONT VIEW, Demo haben eigene Projektionen) */
static float fx_cam_A[RTT_MAX], fx_cam_B[RTT_MAX], fx_cam_f[RTT_MAX];
static unsigned fx_ao_done[RTT_MAX];   /* Bild (+1), in dem der Kontaktschatten fuer das RT lief */
static unsigned fx_glow_done[RTT_MAX]; /* Bild (+1), in dem das Leuchten fuer das RT lief */
static unsigned fx_ao_n[3];            /* DIAG: AO vor Effekt / beim Zielwechsel / Bilder ohne Kamera */
#define FXG_N 24                       /* Leuchtquellen je Bild (feste Draw-Laenge -> 120-FPS-Partner) */
typedef struct { float x, y, z, r, c[3], a; } fx_gsrc_t;
static fx_gsrc_t fx_gs[RTT_MAX][FXG_N];
static float fx_sun[RTT_MAX][3];       /* W589: Sonne (Testpunkt des Sichtbarkeitstests) je RT, s. fxr_sun_end */
static unsigned fx_sun_f[RTT_MAX];     /* Bild (+1) der letzten Sonnenposition */
static unsigned fx_gn[RTT_MAX], fx_gframe[RTT_MAX];

static void fx_cam_note(void)
{
    const float *r1 = fx_cur.m[1], *r2 = fx_cur.m[2], *r3 = fx_cur.m[3];
    float d33 = r3[0] * r3[0] + r3[1] * r3[1] + r3[2] * r3[2];
    float d22 = r2[0] * r2[0] + r2[1] * r2[1] + r2[2] * r2[2];
    float d11 = r1[0] * r1[0] + r1[1] * r1[1] + r1[2] * r1[2];
    float A, B, ex, ey, ez;
    if (d33 < 1e-12f || d22 < 1e-12f || d11 < 1e-12f) { return; }
    A = (r2[0] * r3[0] + r2[1] * r3[1] + r2[2] * r3[2]) / d33;
    B = r2[3] - A * r3[3];
    ex = r2[0] - A * r3[0]; ey = r2[1] - A * r3[1]; ez = r2[2] - A * r3[2];
    if (sqrtf((ex * ex + ey * ey + ez * ez) / d22) > 0.02f || fabsf(B) < 1e-9f) { return; }
    {
        int s = fx_cur.slot;
        if (s < 0 || s >= RTT_MAX) { return; }
        fx_cam_A[s] = A; fx_cam_B[s] = B;
        fx_cam_f[s] = sqrtf(d11 / d33) * fabsf(fx_cur.scy);
        if (!fx_cam_ok[s] && g_cfg.fxr_diag) { HLOG_I("SBFX kamera slot=%d: A=%.6f B=%.6f f=%.1f px (Xbox)", s, A, B, fx_cam_f[s]); }
        fx_cam_ok[s] = 1;
        if (g_cfg.world_hfog > 0 || g_cfg.fx_ao_view == 4 || g_cfg.sbfx_ab) { fx_up_note(s); } /* W589 Hoehennebel */
    }
}

/* Zusatz-Draw mit Tiefen-Kopie an t4 (Spiel-Thread) */
static void fx_extra_draw_d(const im_vertex_t *v, unsigned n, unsigned bits, const float p[8], int mode)
{
    ID3D11RenderTargetView *rtv = NULL;
    ID3D11DepthStencilView *dsv = NULL;
    ID3D11ShaderResourceView *srv = NULL, *nul = NULL;
    ID3D11DeviceContext_OMGetRenderTargets(g_ctx, 1, &rtv, &dsv);
    if (rtv) { ID3D11RenderTargetView_Release(rtv); }
    if (!rtv || !dsv) { if (dsv) { ID3D11DepthStencilView_Release(dsv); } return; }
    srv = fx_depth_copy(g_ctx, dsv, 0);
    ID3D11DepthStencilView_Release(dsv);
    if (!srv) { return; }
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 4, 1, &srv);
    fx_extra_draw(v, n, bits | FXR_BIT_SOFT, p, mode);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 4, 1, &nul);
    fx_ldirty = 1;
}

static void fx_ao_draw(int slot, int why)
{
    im_vertex_t v[6];
    float p[8], ps;
    unsigned rw = 0, rh = 0, j;
    static const float co[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    if (fx_ao_done[slot] == g_present_no + 1u) { return; }
    if (!fx_cam_ok[slot]) { fx_ao_n[2]++; return; }
    rtt_cur_dims(&rw, &rh);
    if (!rw || !rh) { return; }
    fx_ao_done[slot] = g_present_no + 1u;
    fx_ao_n[why]++;
    ps = (g_rtt[slot].w && g_rtt[slot].pw) ? (float)g_rtt[slot].pw / (float)g_rtt[slot].w : 1.0f;
    memset(v, 0, sizeof v);
    p[0] = fx_cam_A[slot]; p[1] = fx_cam_B[slot];
    p[2] = 1.6f;                                  /* Radius in Welt-Einheiten (Nah-/Fernebene 0,11/253, W133) */
    p[3] = (float)g_cfg.world_ao / 100.0f;
    p[4] = fx_cam_f[slot] * ps;                         /* Brennweite in Ziel-Pixeln */
    p[5] = ps;
    p[6] = (float)g_cfg.fx_ao_view;
    p[7] = 160.0f;                                /* Ausblenden bis hier (Nebel/Ferne) */
    {   /* W589: Viewport in der Vertexfarbe (Abtastungen bleiben im Bild) */
        float vr[4];
        fx_vp_rect(vr, rw, rh);
        for (j = 0; j < 6u; j++) {
            v[j].pos[0] = co[j][0] * (float)rw; v[j].pos[1] = co[j][1] * (float)rh; v[j].pos[3] = 1.0f;
            v[j].col[0] = vr[0]; v[j].col[1] = vr[1]; v[j].col[2] = vr[2]; v[j].col[3] = vr[3];
        }
    }
    fx_extra_draw_d(v, 6u, FXR_BIT_AO, p, g_cfg.fx_ao_view ? 4 : 2);
}

/* Leuchtquelle aus einem additiven Effekt-Draw (Mitte, halbe Groesse, Tiefe, Farbe, Staerke) */
static void fx_glow_note(int slot, float cx, float cy, float hs, float z, const float col[3], float s)
{
    fx_gsrc_t *g;
    unsigned k, kmin = 0;
    if (fx_gframe[slot] != g_present_no + 1u) { fx_gframe[slot] = g_present_no + 1u; fx_gn[slot] = 0; }
    if (fx_sun_f[slot] && g_present_no + 1u - fx_sun_f[slot] <= 3u && fx_sun[slot][2] >= 0.0f && fx_sun[slot][2] <= 1.0f) {
        /* W589: Sonnen-Flare (additives Sprite an der Sonnenposition) ist keine Licht-/Hitzequelle */
        float dx = cx - fx_sun[slot][0], dy = cy - fx_sun[slot][1], lim = 0.12f * (float)(g_rtt[slot].ph ? g_rtt[slot].ph : 480u);
        if (dx * dx + dy * dy < lim * lim) { return; }
    }
    if (fx_gn[slot] < FXG_N) { k = fx_gn[slot]++; }
    else { /* voll: schwaechste ersetzen */
        for (k = 1; k < FXG_N; k++) { if (fx_gs[slot][k].a * fx_gs[slot][k].r < fx_gs[slot][kmin].a * fx_gs[slot][kmin].r) { kmin = k; } }
        if (fx_gs[slot][kmin].a * fx_gs[slot][kmin].r >= s * hs) { return; }
        k = kmin;
    }
    g = &fx_gs[slot][k];
    g->x = cx; g->y = cy; g->z = z; g->r = hs; g->a = s;
    g->c[0] = col[0]; g->c[1] = col[1]; g->c[2] = col[2];
}

static void fx_glow_draw(int slot)
{
    static im_vertex_t v[FXG_N * 6];
    static const float co[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    float p[8], k = (float)g_cfg.fx_glow / 100.0f;
    unsigned i, j, n = (fx_gframe[slot] == g_present_no + 1u) ? fx_gn[slot] : 0u, rw = 0, rh = 0;
    if (fx_glow_done[slot] == g_present_no + 1u) { return; }
    fx_glow_done[slot] = g_present_no + 1u;
    if (!fx_cam_ok[slot] || !n) { return; }
    rtt_cur_dims(&rw, &rh);
    memset(v, 0, sizeof v);
    memset(p, 0, sizeof p);
    p[0] = fx_cam_A[slot]; p[1] = fx_cam_B[slot]; p[2] = 1.0f / 0.15f; /* weich ueber 15 % der Blicktiefe */
    for (i = 0; i < FXG_N; i++) {
        im_vertex_t q;
        memset(&q, 0, sizeof q);
        q.pos[3] = 1.0f;
        if (i < n) {
            const fx_gsrc_t *g = &fx_gs[slot][i];
            float r = g->r * 3.5f + 6.0f, a = (0.35f + 0.65f * g->a) * 0.55f * k;
            float lim = 0.18f * (float)(rh ? rh : 480u);
            if (r > lim) { r = lim; }
            if (a > 1.0f) { a = 1.0f; }
            q.col[0] = g->c[0]; q.col[1] = g->c[1]; q.col[2] = g->c[2]; q.col[3] = a;
            for (j = 0; j < 6u; j++) {
                v[i * 6u + j] = q;
                v[i * 6u + j].pos[0] = g->x + (co[j][0] * 2.0f - 1.0f) * r;
                v[i * 6u + j].pos[1] = g->y + (co[j][1] * 2.0f - 1.0f) * r;
                v[i * 6u + j].pos[2] = g->z;
                v[i * 6u + j].uv[0] = co[j][0]; v[i * 6u + j].uv[1] = co[j][1];
            }
            continue;
        }
        for (j = 0; j < 6u; j++) { v[i * 6u + j] = q; } /* leer: entartet */
    }
    fx_extra_draw_d(v, FXG_N * 6u, FXR_BIT_GLOW, p, 3);
}

/* ------------------------------------------------------------------ */
/* W589 SB-FX2: Punktlicht, Hoehennebel, Sonnenstrahlen, Hitzeflimmern, */
/* Glas-Look (Bildraum-Paesse in der Welt-RT, FXR_BIT_POST)            */
/* ------------------------------------------------------------------ */
static float fx_up[RTT_MAX][3];        /* Weltachse "oben" im Blickraum je RT (x rechts, y bildschirm-unten, z vorn) */
static int fx_up_ok[RTT_MAX];
static unsigned fx_pre_done[RTT_MAX];  /* Bild (+1) der Vor-Effekt-Paesse (Punktlicht, Hoehennebel) */
static unsigned fx_post_n[6];          /* DIAG: Punktlicht-Draws, Lichter, Nebel, Strahlen, Flimmern, Glas */
#define FXP_N 16                       /* Punktlichter je Bild (feste Draw-Laenge) */
typedef struct { float x, y, z, hs, c[3], s; int age; } fx_pl_t;
static fx_pl_t fx_pl[RTT_MAX][FXP_N];
static unsigned fx_pln[RTT_MAX], fx_plf[RTT_MAX];
/* Sonne: Testpunkt des Sichtbarkeitstests (render_visq.c, Index 0x3FFF/0x3FFE) je RT */
static float fx_sun_px, fx_sun_py, fx_sun_pz;
static int fx_sun_pslot = -1;
static unsigned fx_sun_pf;
typedef struct { ID3D11Texture2D *t; ID3D11ShaderResourceView *srv; unsigned w, h; DXGI_FORMAT f; } fx_cc_t;
static fx_cc_t fx_cc[2];               /* Farbkopie fuer Hitzeflimmern: Satz 0 Spiel, 1 Wiedergabe */

static int fx_sbfx2_any(void)
{
    return g_cfg.fx_plight > 0 || g_cfg.monitor_glass > 0 || g_cfg.world_rays > 0 || g_cfg.world_hfog > 0 ||
           g_cfg.fx_haze > 0 || g_cfg.fx_ao_view == 4 || g_cfg.sbfx_ab;
}
int fxr_sbfx_on(void) { return g_cfg.world_ao > 0 || g_cfg.fx_glow > 0 || fx_sbfx2_any(); }

/* Weltachse "oben" aus der View-Matrix des Spiels (SetTransform VIEW, Zeilenvektor: oben_blick = Zeile 1), in die
 * Blickraum-Konvention der Paesse (y bildschirm-unten) gedreht. Unplausibel -> waagerechte Kamera angenommen. */
static void fx_up_note(int s)
{
    const float *m = g_view.m;
    float x = m[4], y = m[5], z = m[6], l = sqrtf(x * x + y * y + z * z);
    if (s < 0 || s >= RTT_MAX) { return; }
    if (l > 1e-4f && y / l > 0.3f) { fx_up[s][0] = x / l; fx_up[s][1] = -y / l; fx_up[s][2] = z / l; }
    else { fx_up[s][0] = 0.0f; fx_up[s][1] = -1.0f; fx_up[s][2] = 0.0f; }
    if (!fx_up_ok[s] && g_cfg.fxr_diag) {
        HLOG_I("SBFX2 oben slot=%d: view r1=(%.3f %.3f %.3f) |r1|=%.3f -> up=(%.3f %.3f %.3f)%s", s, x, y, z, l,
               fx_up[s][0], fx_up[s][1], fx_up[s][2], (l > 1e-4f && y / l > 0.3f) ? "" : " (Rueckfall waagerecht)");
    }
    fx_up_ok[s] = 1;
}

/* render_im.c: Punkt-Draw im Sichtbarkeitstest (RT-Pixel nach der Umwandlung); render_visq.c: Test beendet */
void fxr_sun_point(const im_vertex_t *v, unsigned n)
{
    if (!v || !n || !rtt_active() || (g_cfg.world_rays <= 0 && !g_cfg.sbfx_ab)) { return; }
    fx_sun_px = v[0].pos[0]; fx_sun_py = v[0].pos[1]; fx_sun_pz = v[0].pos[2];
    fx_sun_pslot = g_rtt_bound; fx_sun_pf = g_present_no;
}
void fxr_sun_end(unsigned index)
{
    int s = fx_sun_pslot;
    static unsigned nlog;
    if ((index & 0x3FFFu) < 0x3FFEu || s < 0 || s >= RTT_MAX || fx_sun_pf != g_present_no) { return; }
    fx_sun[s][0] = fx_sun_px; fx_sun[s][1] = fx_sun_py; fx_sun[s][2] = fx_sun_pz;
    fx_sun_f[s] = g_present_no + 1u;
    fx_sun_pslot = -1;
    if (g_cfg.fxr_diag && (nlog < 6u || (g_present_no % 900u) == 0u)) {
        nlog++;
        HLOG_I("SBFX2 sonne f=%u idx=0x%X slot=%d pos=(%.1f %.1f %.6f) rt=%ux%u", g_present_no, index & 0x3FFFu, s,
               fx_sun_px, fx_sun_py, fx_sun_pz, g_rtt[s].w, g_rtt[s].h);
    }
}

static void fx_quad6(im_vertex_t *v, float x0, float y0, float x1, float y1, float z, const float col[4],
                     float u0, float v0, float u1, float v1)
{
    static const float co[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    unsigned j;
    for (j = 0; j < 6u; j++) {
        memset(&v[j], 0, sizeof v[j]);
        v[j].pos[0] = co[j][0] ? x1 : x0; v[j].pos[1] = co[j][1] ? y1 : y0; v[j].pos[2] = z; v[j].pos[3] = 1.0f;
        v[j].col[0] = col[0]; v[j].col[1] = col[1]; v[j].col[2] = col[2]; v[j].col[3] = col[3];
        v[j].uv[0] = co[j][0] ? u1 : u0; v[j].uv[1] = co[j][1] ? v1 : v0;
    }
}

/* W589: Viewport des gebundenen Ziels in Ziel-Pixeln (min xy, max xy exklusiv); Abtastungen der Paesse bleiben darin
 * (ausserhalb steht Restinhalt, der in Spiel und 120-FPS-Wiedergabe verschieden ist) */
static void fx_vp_rect(float r[4], unsigned rw, unsigned rh)
{
    D3D11_VIEWPORT vp;
    UINT nvp = 1;
    memset(&vp, 0, sizeof vp);
    ID3D11DeviceContext_RSGetViewports(g_ctx, &nvp, &vp);
    if (!nvp || vp.Width < 16.0f || vp.Height < 16.0f) { vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (FLOAT)rw; vp.Height = (FLOAT)rh; }
    r[0] = floorf(vp.TopLeftX + 0.5f); r[1] = floorf(vp.TopLeftY + 0.5f);
    r[2] = floorf(vp.TopLeftX + vp.Width + 0.5f); r[3] = floorf(vp.TopLeftY + vp.Height + 0.5f);
}

static void fx_post_p(int slot, float p[8])
{
    float ps = (g_rtt[slot].w && g_rtt[slot].pw) ? (float)g_rtt[slot].pw / (float)g_rtt[slot].w : 1.0f;
    memset(p, 0, 8 * sizeof(float));
    p[0] = fx_cam_A[slot]; p[1] = fx_cam_B[slot]; p[2] = fx_cam_f[slot] * ps; p[3] = ps;
}

/* Lichter des Bildes aus den Leuchtquellen des Vorbilds (fx_glow_note) + kurzer Nachlauf verschwundener Quellen */
static void fx_plight_update(int slot)
{
    fx_pl_t nw[FXP_N];
    unsigned nn = 0, i, j, ns = (fx_gframe[slot] == g_present_no) ? fx_gn[slot] : 0u;
    if (fx_plf[slot] == g_present_no + 1u) { return; }
    fx_plf[slot] = g_present_no + 1u;
    for (i = 0; i < ns && nn < FXP_N; i++) {
        const fx_gsrc_t *g = &fx_gs[slot][i];
        fx_pl_t *l = &nw[nn++];
        l->x = g->x; l->y = g->y; l->z = g->z; l->hs = g->r; l->s = g->a; l->age = 0;
        l->c[0] = g->c[0]; l->c[1] = g->c[1]; l->c[2] = g->c[2];
    }
    for (i = 0; i < fx_pln[slot] && nn < FXP_N; i++) {
        const fx_pl_t *o = &fx_pl[slot][i];
        int hit = 0;
        if (o->age >= 3 || o->s * 0.55f < 0.03f) { continue; }
        for (j = 0; j < ns; j++) {
            const fx_gsrc_t *g = &fx_gs[slot][j];
            float lim = (o->hs > 12.0f ? o->hs : 12.0f);
            if (fabsf(g->x - o->x) < lim && fabsf(g->y - o->y) < lim) { hit = 1; break; }
        }
        if (!hit) { nw[nn] = *o; nw[nn].s *= 0.55f; nw[nn].age++; nn++; }
    }
    memcpy(fx_pl[slot], nw, nn * sizeof nw[0]);
    fx_pln[slot] = nn;
}

static void fx_plight_draw(int slot)
{
    static im_vertex_t v[FXP_N * 6];
    float p[8], k = (float)g_cfg.fx_plight / 100.0f;
    unsigned i, nvis = 0, rw = 0, rh = 0;
    rtt_cur_dims(&rw, &rh);
    if (!rw || !rh) { return; }
    fx_plight_update(slot);
    fx_post_p(slot, p);
    fx_vp_rect(&p[4], rw, rh); /* fxq: Viewport */
    for (i = 0; i < FXP_N; i++) {
        static const float zc[4] = { 0, 0, 0, 0 };
        if (i < fx_pln[slot]) {
            const fx_pl_t *l = &fx_pl[slot][i];
            float wl = (l->z - p[0]) != 0.0f ? p[1] / (l->z - p[0]) : 0.0f, ws, R, hq, I, col[4];
            if (wl > 0.0f && p[2] > 1.0f) {
                ws = l->hs / p[2] * wl;                    /* halbe Quellgroesse in Welt-Einheiten */
                R = ws * 3.0f; if (R < 1.5f) { R = 1.5f; } if (R > 12.0f) { R = 12.0f; } /* W589: 4,5/20 ueberstrahlte Waende */
                hq = (wl > R * 1.05f) ? R * p[2] / (wl - R) : (float)(rw > rh ? rw : rh);
                if (hq > (float)(rw > rh ? rw : rh)) { hq = (float)(rw > rh ? rw : rh); }
                I = l->s * 1.2f; if (I > 0.8f) { I = 0.8f; } I *= k; /* c + c * L: hoechstens +80 % (Tag ueberstrahlt sonst) */
                col[0] = l->c[0] * I; col[1] = l->c[1] * I; col[2] = l->c[2] * I; col[3] = R;
                fx_quad6(&v[i * 6u], l->x - hq, l->y - hq, l->x + hq, l->y + hq, l->z, col, l->x, l->y, l->x, l->y);
                nvis++;
                continue;
            }
        }
        fx_quad6(&v[i * 6u], 0, 0, 0, 0, 0, zc, 0, 0, 0, 0); /* leer: entartet */
    }
    fx_post_n[1] += nvis;
    if (!nvis) { return; }
    fx_post_n[0]++;
    fx_extra_draw_d(v, FXP_N * 6u, FXR_BIT_POST | (FXR_POST_PLIGHT << 8), p, 1);
}

static void fx_hfog_draw(int slot)
{
    im_vertex_t v[6];
    float p[8], col[4], fe = (g_rq_wfog_f + 30u >= g_present_no && g_rq_wfog_en > 20.0f) ? g_rq_wfog_en : 250.0f;
    unsigned rw = 0, rh = 0, fc = g_rq_wfog_col;
    rtt_cur_dims(&rw, &rh);
    if (!rw || !rh) { return; }
    if (fe > 2000.0f) { fe = 2000.0f; }
    fx_post_p(slot, p);
    p[7] = fe;                      /* fxq.w: Himmel/Ferne als Punkt in dieser Entfernung */
    p[5] = fe * 0.04f;              /* fxq.y: Abfallhoehe H */
    p[6] = -p[5] * 0.5f;            /* fxq.z: Bezugshoehe h0 (unter der Kamera) */
    p[4] = 0.16f / (fe * expf(p[6] / p[5])); /* fxq.x: Dichte, Horizont in Nebel-Ende-Entfernung ~0,15 (dezent) */
    if (!g_rq_wfog_f) { fc = 0xFF8A9098u; }
    col[0] = (float)((fc >> 16) & 0xFFu) / 255.0f; col[1] = (float)((fc >> 8) & 0xFFu) / 255.0f;
    col[2] = (float)(fc & 0xFFu) / 255.0f; col[3] = (float)g_cfg.world_hfog / 100.0f;
    if (!fx_up_ok[slot]) { fx_up[slot][0] = 0.0f; fx_up[slot][1] = -1.0f; fx_up[slot][2] = 0.0f; }
    fx_quad6(v, 0.0f, 0.0f, (float)rw, (float)rh, 0.0f, col, fx_up[slot][0], fx_up[slot][2], fx_up[slot][0], fx_up[slot][2]);
    fx_post_n[2]++;
    fx_extra_draw_d(v, 6u, FXR_BIT_POST | ((g_cfg.fx_ao_view == 4 ? FXR_POST_HVIEW : FXR_POST_HFOG) << 8), p,
                    g_cfg.fx_ao_view == 4 ? 4 : 5);
}

static void fx_rays_draw(int slot)
{
    im_vertex_t v[6];
    float p[8], col[4], sx, sy, out, fade, k = (float)g_cfg.world_rays / 100.0f, ps;
    unsigned rw = 0, rh = 0;
    if (!fx_sun_f[slot] || g_present_no + 1u - fx_sun_f[slot] > 3u) { return; }
    rtt_cur_dims(&rw, &rh);
    if (!rw || !rh) { return; }
    sx = fx_sun[slot][0]; sy = fx_sun[slot][1];
    if (fx_sun[slot][2] < 0.0f || fx_sun[slot][2] > 1.0f) { return; } /* hinter der Kamera / hinter der Fernebene */
    out = 0.0f;
    if (sx < 0.0f) { out = -sx; } else if (sx > (float)rw) { out = sx - (float)rw; }
    if (sy < 0.0f) { out = out > -sy ? out : -sy; } else if (sy > (float)rh) { out = out > sy - (float)rh ? out : sy - (float)rh; }
    fade = 1.0f - out / (0.9f * (float)rh); /* Sonne knapp ausserhalb: Strahlen vom Bildrand */
    if (fade <= 0.02f) { return; }
    ps = (g_rtt[slot].w && g_rtt[slot].pw) ? (float)g_rtt[slot].pw / (float)g_rtt[slot].w : 1.0f;
    memset(p, 0, sizeof p);
    (void)ps; fx_vp_rect(p, rw, rh); /* fxp: Viewport */
    p[4] = sx; p[5] = sy; p[6] = 0.55f * (float)rh; p[7] = 0.42f * (float)rh;
    col[0] = 0.24f * k * fade; col[1] = 0.215f * k * fade; col[2] = 0.17f * k * fade; col[3] = 1.0f;
    fx_quad6(v, 0.0f, 0.0f, (float)rw, (float)rh, 0.0f, col, 0, 0, 1, 1);
    fx_post_n[3]++;
    fx_extra_draw_d(v, 6u, FXR_BIT_POST | (FXR_POST_RAYS << 8), p, 3);
}

/* Farbkopie des gebundenen Ziels (Satz set) an t5; NULL = nicht moeglich */
static ID3D11ShaderResourceView *fx_color_copy(ID3D11DeviceContext *c, ID3D11RenderTargetView *rtv, int set)
{
    ID3D11Resource *res = NULL;
    D3D11_TEXTURE2D_DESC td;
    D3D11_RENDER_TARGET_VIEW_DESC rd;
    fx_cc_t *e = &fx_cc[set];
    if (!rtv) { return NULL; }
    ID3D11RenderTargetView_GetDesc(rtv, &rd);
    ID3D11RenderTargetView_GetResource(rtv, &res);
    if (!res || rd.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D) { if (res) { ID3D11Resource_Release(res); } return NULL; }
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &td);
    if (td.SampleDesc.Count != 1 || td.MipLevels != 1 || td.ArraySize != 1) { ID3D11Resource_Release(res); return NULL; }
    if (!e->t || e->w != td.Width || e->h != td.Height || e->f != td.Format) {
        D3D11_TEXTURE2D_DESC nd = td;
        D3D11_SHADER_RESOURCE_VIEW_DESC vd;
        if (e->srv) { ID3D11ShaderResourceView_Release(e->srv); e->srv = NULL; }
        if (e->t) { ID3D11Texture2D_Release(e->t); e->t = NULL; }
        nd.BindFlags = D3D11_BIND_SHADER_RESOURCE; nd.Usage = D3D11_USAGE_DEFAULT; nd.CPUAccessFlags = 0; nd.MiscFlags = 0;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &nd, NULL, &e->t)) || !e->t) { e->t = NULL; ID3D11Resource_Release(res); return NULL; }
        memset(&vd, 0, sizeof vd);
        vd.Format = rd.Format; vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; vd.Texture2D.MipLevels = 1;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)e->t, &vd, &e->srv)) || !e->srv) {
            ID3D11Texture2D_Release(e->t); e->t = NULL; e->srv = NULL; ID3D11Resource_Release(res); return NULL;
        }
        e->w = td.Width; e->h = td.Height; e->f = td.Format;
        HLOG_I("SBFX2 Farbkopie Satz %d: %ux%u fmt %u (rtv %u)", set, td.Width, td.Height, (unsigned)td.Format, (unsigned)rd.Format);
    }
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)e->t, res);
    ID3D11Resource_Release(res);
    return e->srv;
}

#define FXH_N 8
static void fx_haze_draw(int slot)
{
    static im_vertex_t v[FXH_N * 6];
    float p[8], k = (float)g_cfg.fx_haze / 100.0f;
    unsigned i, n = (fx_gframe[slot] == g_present_no + 1u) ? fx_gn[slot] : 0u, nvis = 0, rw = 0, rh = 0;
    ID3D11RenderTargetView *rtv = NULL;
    ID3D11DepthStencilView *dsv = NULL;
    ID3D11ShaderResourceView *cs, *nul = NULL;
    rtt_cur_dims(&rw, &rh);
    if (!n || !rw || !rh) { return; }
    fx_post_p(slot, p);
    p[4] = (float)(g_present_no % 3000u) / 30.0f;   /* fxq.x Zeit (Spiel-Takt) */
    p[5] = 2.6f * p[3] * k;                          /* fxq.y Verschiebung in Ziel-Pixeln */
    for (i = 0; i < FXH_N; i++) {
        static const float zc[4] = { 0, 0, 0, 0 };
        if (i < n) {
            const fx_gsrc_t *g = &fx_gs[slot][i];
            if (g->r > 3.0f * p[3]) {           /* nur nahe (gross abgebildete) Quellen */
                float r = g->r * 2.4f + 4.0f * p[3], cy = g->y - g->r * 0.9f, one[4] = { 1, 1, 1, 1 };
                float lim = 0.22f * (float)rh;
                if (r > lim) { r = lim; }
                fx_quad6(&v[i * 6u], g->x - r, cy - r, g->x + r, cy + r, g->z, one, 0, 0, 1, 1);
                nvis++;
                continue;
            }
        }
        fx_quad6(&v[i * 6u], 0, 0, 0, 0, 0, zc, 0, 0, 0, 0);
    }
    if (!nvis) { return; }
    ID3D11DeviceContext_OMGetRenderTargets(g_ctx, 1, &rtv, &dsv);
    cs = fx_color_copy(g_ctx, rtv, 0);
    if (rtv) { ID3D11RenderTargetView_Release(rtv); }
    if (dsv) { ID3D11DepthStencilView_Release(dsv); }
    if (!cs) { return; }
    fx_post_n[4]++;
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 5, 1, &cs);
    fx_extra_draw_d(v, FXH_N * 6u, FXR_BIT_POST | (FXR_POST_HAZE << 8), p, 5);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 5, 1, &nul);
}

static void fx_glass_draw(int slot)
{
    im_vertex_t v[6];
    float p[8], one[4] = { 1, 1, 1, 1 };
    unsigned rw = 0, rh = 0;
    D3D11_VIEWPORT vp;
    UINT nvp = 1;
    rtt_cur_dims(&rw, &rh);
    if (!rw || !rh) { return; }
    memset(&vp, 0, sizeof vp);
    ID3D11DeviceContext_RSGetViewports(g_ctx, &nvp, &vp);
    if (!nvp || vp.Width < 16.0f || vp.Height < 16.0f) { vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (FLOAT)rw; vp.Height = (FLOAT)rh; }
    fx_post_p(slot, p);
    p[0] = (float)g_cfg.monitor_glass / 100.0f;
    p[4] = vp.TopLeftX; p[5] = vp.TopLeftY; p[6] = vp.Width; p[7] = vp.Height;
    fx_quad6(v, 0.0f, 0.0f, (float)rw, (float)rh, 0.0f, one, 0, 0, 1, 1);
    fx_post_n[5]++;
    fx_extra_draw_d(v, 6u, FXR_BIT_POST | (FXR_POST_GLASS << 8), p, 5);
}

/* Vor den Effekten (bzw. Rueckfall beim Zielwechsel): Kontaktschatten, Punktlicht, Hoehennebel */
static void fx_pre_pass(int slot, int why)
{
    if (g_cfg.world_ao > 0) { fx_ao_draw(slot, why); }
    if (fx_pre_done[slot] == g_present_no + 1u) { return; }
    if (!fx_cam_ok[slot]) { return; }
    fx_pre_done[slot] = g_present_no + 1u;
    if (g_cfg.fx_plight > 0) { fx_plight_draw(slot); }
    if (g_cfg.world_hfog > 0 || g_cfg.fx_ao_view == 4) { fx_hfog_draw(slot); }
}

/* Welt-RT fuer die SB-FX-Paesse: Effekt-Draws in den letzten 9000 Bildern (Schatten-/Tiefenpass hat nie welche),
 * Mission. W589: Fenster 300 -> 9000 Bilder, damit ruhige Abschnitte ohne Explosion (Landschaft) nicht ausfallen. */
static int fx_sbfx_slot(int s)
{
    return s >= 0 && s < RTT_MAX && fx_mission && !g_fxr_bypass && !g_sba_loc && fx_fxseen[s] &&
           g_present_no + 1u - fx_fxseen[s] < 9000u && fx_world_slot(s);
}

void fxr_rt_leave(void)
{
    int slot = g_rtt_bound;
    if (g_present_no != fx_frame) { return; } /* noch kein Draw in diesem Bild */
    if (!rtt_active() || !fx_sbfx_slot(slot) || fx_n3d[slot] < 32u) { return; }
    if (!fxr_sbfx_on()) { return; }
    if (g_cfg.fxr_diag) {
        static unsigned last;
        if (g_present_no - last >= 600u) {
            last = g_present_no;
            HLOG_I("SBFX stat f=%u: ao vor_effekt=%u zielwechsel=%u ohne_kamera=%u leuchten_quellen=%u kamera=%d f=%.1f",
                   g_present_no, fx_ao_n[0], fx_ao_n[1], fx_ao_n[2], fx_gn[slot], fx_cam_ok[slot], fx_cam_f[slot]);
            HLOG_I("SBFX2 stat f=%u slot=%d: punktlicht draws=%u lichter=%u nebel=%u strahlen=%u flimmern=%u glas=%u sonne_f=%u",
                   g_present_no, slot, fx_post_n[0], fx_post_n[1], fx_post_n[2], fx_post_n[3], fx_post_n[4], fx_post_n[5],
                   fx_sun_f[slot] ? fx_sun_f[slot] - 1u : 0u);
        }
    }
    sb_ctx_enter();
    if (fx_init()) {
        fx_pre_pass(slot, 1); /* Kontaktschatten/Punktlicht/Hoehennebel, falls im Bild noch nicht vor einem Effekt */
        if (g_cfg.fx_glow > 0) { fx_glow_draw(slot); }
        if (g_cfg.fx_haze > 0 && fx_cam_ok[slot]) { fx_haze_draw(slot); }        /* W589 */
        if (g_cfg.world_rays > 0) { fx_rays_draw(slot); }                       /* W589 */
        if (g_cfg.monitor_glass > 0 && g_rtt[slot].w >= 400u) { fx_glass_draw(slot); } /* W589: nur Hauptmonitor (512, FRONT VIEW 256) */
    }
    sb_ctx_leave();
}

void fxr_after(const im_vertex_t *ov, unsigned n)
{
    int slot = fx_cur.slot;
    if (fx_cur.bits) {
        ID3D11ShaderResourceView *nul = NULL;
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 4, 1, &nul);
    }
    if (!fx_cur.cls) { return; }
    /* Energie der additiven Effekte (Licht) */
    if (fx_cur.additive && ov && n) {
        float mnx = 1e30f, mxx = -1e30f, mny = 1e30f, mxy = -1e30f, lum = 0.0f, al = 0.0f, ar;
        unsigned rw = 0, rh = 0, i;
        rtt_cur_dims(&rw, &rh);
        for (i = 0; i < n; i++) {
            float c = ov[i].col[0];
            if (ov[i].col[1] > c) { c = ov[i].col[1]; }
            if (ov[i].col[2] > c) { c = ov[i].col[2]; }
            lum += c; al += ov[i].col[3];
            if (ov[i].pos[0] < mnx) { mnx = ov[i].pos[0]; } if (ov[i].pos[0] > mxx) { mxx = ov[i].pos[0]; }
            if (ov[i].pos[1] < mny) { mny = ov[i].pos[1]; } if (ov[i].pos[1] > mxy) { mxy = ov[i].pos[1]; }
        }
        lum /= (float)n; al /= (float)n;
        if (rw && rh && mxx > mnx && mxy > mny) {
            float cxp = 0.5f * (mnx + mxx), cyp = 0.5f * (mny + mxy), e;
            if (mnx < 0.0f) { mnx = 0.0f; } if (mxx > (float)rw) { mxx = (float)rw; }
            if (mny < 0.0f) { mny = 0.0f; } if (mxy > (float)rh) { mxy = (float)rh; }
            ar = (mxx > mnx && mxy > mny) ? (mxx - mnx) * (mxy - mny) / ((float)rw * (float)rh) : 0.0f;
            e = ar * lum * (fx_cur.srcone ? 1.0f : al);
            if (e > 0.0f) { fx_e[slot] += e; fx_ex[slot] += e * cxp; fx_ey[slot] += e * cyp; }
            /* Glut: auch waehrend A/B-Original (Szene bleibt gleich, nur Zeichnen faellt weg) */
            if (g_cfg.fx_embers > 0) { fx_embers_note(cxp, cyp, 0.5f * ((mxx - mnx) + (mxy - mny)), ov[0].uv); }
            /* W580 Leuchten: kompakte additive Draws (Explosion, Feuer, Muendungsfeuer; keine Partikel-Wolken
             * ueber das halbe Bild), Farbe = Vertexfarbe warm getoent */
            if ((g_cfg.fx_glow > 0 || g_cfg.fx_plight > 0 || g_cfg.fx_haze > 0 || g_cfg.sbfx_ab) && /* W589: auch Punktlicht/Flimmern */
                n <= 64u && ar > 0.0f && ar < 0.06f && !g_sba_loc) {
                float col[3], zs = 0.0f, s = lum * (fx_cur.srcone ? 1.0f : al);
                unsigned q;
                for (q = 0; q < n; q++) { zs += ov[q].pos[2]; }
                col[0] = 0.4f * ov[0].col[0] + 0.6f * 1.0f;
                col[1] = 0.4f * ov[0].col[1] + 0.6f * 0.58f;
                col[2] = 0.4f * ov[0].col[2] + 0.6f * 0.26f;
                if (s > 0.02f) { fx_glow_note(slot, cxp, cyp, 0.25f * ((mxx - mnx) + (mxy - mny)), zs / (float)n, col, s); }
            }
        }
    }
    /* Zusatz-Draws einmal je Bild und Welt-RT, nach dem ersten Effekt-Draw */
    if (fx_done[slot] == g_present_no + 1u) { return; }
    fx_done[slot] = g_present_no + 1u;
    if (!fx_init()) { return; }
    if (fx_on(g_cfg.fx_light, FXB_LIGHT)) { fx_light_draw(slot); }
    if (fx_on(g_cfg.fx_embers, FXB_EMB) && fx_em_alive) { fx_embers_draw(slot); }
    fx_ldirty = 1;
}

/* ------------------------------------------------------------------ */
/* 120 FPS: Wiedergabe                                                 */
/* ------------------------------------------------------------------ */
void fxr_rep_begin(fxr_rep_t *s) { memset(s, 0, sizeof *s); s->dirty = 1; }

int fxr_rep_op(ID3D11DeviceContext *c, fxr_rep_t *s, unsigned has_tex, const float fxp[8],
               ID3D11DepthStencilView *dsv, ID3D11RenderTargetView *rtv, int deferred)
{
    (void)deferred;
    if ((has_tex & FXR_BIT_POST) && ((has_tex >> 8) & 15u) == FXR_POST_HAZE) { /* W589: Farbkopie des Schatten-Ziels */
        ID3D11ShaderResourceView *cs;
        if (fx_state <= 0 && !fx_init()) { return 0; }
        cs = fx_color_copy(c, rtv, 1);
        ID3D11DeviceContext_PSSetShaderResources(c, 5, 1, &cs);
        s->used = 1;
    }
    if (!(has_tex & FXR_MASK)) {
        s->dirty = 1;
        if (s->bound) { ID3D11DeviceContext_PSSetShader(c, g_im_ps, NULL, 0); s->bound = 0; }
        return 0;
    }
    if (fx_state <= 0 && !fx_init()) { return 0; }
    if (has_tex & FXR_BIT_SOFT) {
        ID3D11ShaderResourceView *srv = NULL;
        if (s->dirty || (void *)dsv != s->dsv) {
            srv = fx_depth_copy(c, dsv, 1);
            s->dirty = 0; s->dsv = dsv;
        } else if (dsv) {
            int k; ID3D11Resource *r = NULL; D3D11_TEXTURE2D_DESC td;
            ID3D11DepthStencilView_GetResource(dsv, &r);
            if (r) {
                ID3D11Texture2D_GetDesc((ID3D11Texture2D *)r, &td); ID3D11Resource_Release(r);
                for (k = 0; k < 4; k++) { if (fx_dc[1][k].t && fx_dc[1][k].w == td.Width && fx_dc[1][k].h == td.Height) { srv = fx_dc[1][k].srv; break; } }
            }
        }
        ID3D11DeviceContext_PSSetShaderResources(c, 4, 1, &srv);
        s->used = 1;
    } else {
        s->dirty = 1; /* Glut/Licht schreiben Farbe, keine Tiefe; Kopie bleibt gueltig - konservativ neu */
    }
    fx_cb_write(c, fx_cb[1], fxp);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 2, 1, &fx_cb[1]);
    if (!s->bound) { ID3D11DeviceContext_PSSetShader(c, fx_ps, NULL, 0); s->bound = 1; }
    return 1;
}

void fxr_rep_end(ID3D11DeviceContext *c, fxr_rep_t *s)
{
    if (s->used) { ID3D11ShaderResourceView *nul[2] = { NULL, NULL }; ID3D11DeviceContext_PSSetShaderResources(c, 4, 2, nul); }
    if (s->bound) { ID3D11DeviceContext_PSSetShader(c, g_im_ps, NULL, 0); s->bound = 0; }
}

/* Statistik der Zuordnung (render_interp.c, nur fxr_diag) */
static unsigned fx_ist[3][12];
void fxr_interp_note(unsigned fxk, unsigned why, int lerp)
{
    if (fxk > 2u) { fxk = 0u; }
    if (why > 9u) { why = 9u; }
    fx_ist[fxk][why]++;
    if (lerp) { fx_ist[fxk][10]++; }
    fx_ist[fxk][11]++;
}

/* ------------------------------------------------------------------ */
/* Cockpit-Licht (Nachbearbeitung, je gezeigtem Bild)                  */
/* ------------------------------------------------------------------ */
static float fx_lc;            /* aktuelle Cockpit-Lichtstaerke */
static LONGLONG fx_lc_t;       /* letzte Auswertung (QPC) */

void fxr_post(ID3D11RenderTargetView *rtv, ID3D11Resource *res)
{
    LARGE_INTEGER q, f;
    float tgt, dt, L, p[8];
    D3D11_TEXTURE2D_DESC td;
    unsigned bx, by, bw, bh;
    D3D11_VIEWPORT vp, svp;
    UINT nvp = 1, smask = 0, sref = 0;
    ID3D11RenderTargetView *srtv = NULL; ID3D11DepthStencilView *sdsv = NULL;
    ID3D11BlendState *sbs = NULL; FLOAT sbf[4];
    ID3D11DepthStencilState *sds = NULL; ID3D11RasterizerState *srs = NULL;
    ID3D11VertexShader *svs = NULL; ID3D11PixelShader *sps = NULL;
    ID3D11InputLayout *slay = NULL; D3D11_PRIMITIVE_TOPOLOGY stopo;
    ID3D11Buffer *spcb = NULL;
    static const FLOAT one[4] = { 1, 1, 1, 1 };
    if (!rtv || !res || !fx_on(g_cfg.fx_light_cockpit, FXB_CKP) || !rq_in_mission()) { fx_lc = 0.0f; return; }
    QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f);
    dt = fx_lc_t ? (float)((double)(q.QuadPart - fx_lc_t) / (double)f.QuadPart) : 0.0f;
    if (dt > 0.25f) { dt = 0.25f; }
    fx_lc_t = q.QuadPart;
    tgt = fx_lmain * 3.0f;
    if (tgt > 1.0f) { tgt = 1.0f; }
    fx_lc *= expf(-dt / 0.18f);
    if (tgt > fx_lc) { fx_lc = tgt; }
    L = fx_lc * 0.35f * (float)g_cfg.fx_light_cockpit / 100.0f; /* 100 %: hoechstens +35 % */
    if (L < 0.004f || !fx_init()) { return; }
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &td);
    sb_aspect_box(&bx, &by, &bw, &bh);
    memset(p, 0, sizeof p);
    p[0] = L * 1.0f; p[1] = L * 0.62f; p[2] = L * 0.32f; p[3] = 1.0f;
    p[4] = (float)bx + 0.5f * (float)bw; p[5] = (float)by + 0.38f * (float)bh; /* Hauptmonitor oben in der Box */
    p[6] = 0.7f * (float)bh; p[7] = 0.35f;
    /* Zustand sichern */
    ID3D11DeviceContext_OMGetRenderTargets(g_ctx, 1, &srtv, &sdsv);
    ID3D11DeviceContext_OMGetBlendState(g_ctx, &sbs, sbf, &smask);
    ID3D11DeviceContext_OMGetDepthStencilState(g_ctx, &sds, &sref);
    ID3D11DeviceContext_RSGetState(g_ctx, &srs);
    ID3D11DeviceContext_RSGetViewports(g_ctx, &nvp, &svp);
    ID3D11DeviceContext_VSGetShader(g_ctx, &svs, NULL, NULL);
    ID3D11DeviceContext_PSGetShader(g_ctx, &sps, NULL, NULL);
    ID3D11DeviceContext_IAGetInputLayout(g_ctx, &slay);
    ID3D11DeviceContext_IAGetPrimitiveTopology(g_ctx, &stopo);
    ID3D11DeviceContext_PSGetConstantBuffers(g_ctx, 0, 1, &spcb);
    fx_cb_write(g_ctx, fx_pcb, p);
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = (FLOAT)td.Width; vp.Height = (FLOAT)td.Height;
    vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &rtv, NULL);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, fx_bs_light, one, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, fx_ds_off, 0);
    ID3D11DeviceContext_RSSetState(g_ctx, fx_rs);
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, fx_pvs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, fx_pps, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 0, 1, &fx_pcb);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
    /* zurueck */
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &srtv, sdsv);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, sbs, sbf, smask);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, sds, sref);
    ID3D11DeviceContext_RSSetState(g_ctx, srs);
    if (nvp) { ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &svp); }
    ID3D11DeviceContext_VSSetShader(g_ctx, svs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, sps, NULL, 0);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, slay);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, stopo);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 0, 1, &spcb);
    if (srtv) { ID3D11RenderTargetView_Release(srtv); }
    if (sdsv) { ID3D11DepthStencilView_Release(sdsv); }
    if (sbs) { ID3D11BlendState_Release(sbs); }
    if (sds) { ID3D11DepthStencilState_Release(sds); }
    if (srs) { ID3D11RasterizerState_Release(srs); }
    if (svs) { ID3D11VertexShader_Release(svs); }
    if (sps) { ID3D11PixelShader_Release(sps); }
    if (slay) { ID3D11InputLayout_Release(slay); }
    if (spcb) { ID3D11Buffer_Release(spcb); }
}

/* ------------------------------------------------------------------ */
/* Present: Diagnose, A/B-Bildpaare                                    */
/* ------------------------------------------------------------------ */
static int fx_ab_state;          /* 0 warten, 1 = dieses Bild Original (A), 2 = dieses Bild Optionen (B) */
static unsigned fx_ab_n, fx_ab_last, fx_ab_fa;
static const unsigned kFxAbMask[5] = { FXB_SOFT, FXB_EMB, FXB_LIGHT, FXB_CKP, 0xFu };
static const char *const kFxAbName[5] = { "Soft Particles", "Glut/Funken", "Explosions-Licht Welt",
                                          "Explosions-Licht Cockpit", "alle Effekt-Optionen" };

void fxr_present(unsigned n)
{
    static unsigned lastlog;
    (void)n;
    if (g_cfg.fxr_diag && g_present_no - lastlog >= 600u && rq_in_mission()) {
        unsigned k;
        lastlog = g_present_no;
        HLOG_I("FXR stat f=%u glut=%u (neu gesamt %u) licht_main=%.3f slot=%d lc=%.3f", g_present_no, fx_em_alive,
               fx_em_spawned, fx_lmain, fx_main_slot, fx_lc);
        for (k = 1; k < 3u; k++) {
            unsigned *s = fx_ist[k];
            if (!s[11]) { continue; }
            HLOG_I("FXR interp %s: n=%u lerp=%u | static=%u lerp=%u rawlerp=%u nomatch=%u rawchg=%u reject=%u rt2dlerp=%u rt2dex=%u",
                   k == 1 ? "spiel" : "zusatz", s[11], s[10], s[1], s[2], s[3], s[4], s[5], s[6], s[8], s[9]);
        }
    }
}

void fxr_shot_tick(unsigned n)
{
    char nm[48];
    if (!g_cfg.fxr_ab) { return; }
    if (fx_ab_state == 1) { /* Bild A (Original) fertig */
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "fxab_%02u_a_%06u", fx_ab_n, n);
        sb_render_shot_name(nm, NULL);
        fx_ab_fa = n;
        g_fxr_bypass = 0;
        fx_ab_state = 2;
        return;
    }
    if (fx_ab_state == 2) { /* Bild B (Option) fertig; naechstes Bild wieder Original (Klammer C) */
        unsigned k = fx_ab_n % 5u;
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "fxab_%02u_b_%06u", fx_ab_n, n);
        sb_render_shot_name(nm, NULL);
        HLOG_I("FXR ab #%u f=%u A=fxab_%02u_a_%06u B=fxab_%02u_b_%06u opt=%s glut=%u licht=%.3f", fx_ab_n, n, fx_ab_n,
               fx_ab_fa, fx_ab_n, n, kFxAbName[k], fx_em_alive, fx_lmain);
        g_fxr_bypass = 1;
        fx_ab_state = 3;
        return;
    }
    if (fx_ab_state == 3) { /* Bild C (wieder Original): A/C zeigen die Bewegung eines Bildes ohne Option */
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "fxab_%02u_c_%06u", fx_ab_n, n);
        sb_render_shot_name(nm, NULL);
        fx_ab_n++;
        fx_ab_last = n;
        g_fxr_mask = 0xFu;
        g_fxr_bypass = 0;
        fx_ab_state = 0;
        return;
    }
    /* Ausloeser: Explosion im Vorbild (Energie), Abstand >= 45 Bilder */
    if (!sb_in_mission()) { return; } /* nur Kampagnen-Mission (Titel-Demo zaehlt nicht, wie W106; W232 statt Ladezaehler == 4) */
    if (fx_ab_n < (unsigned)g_cfg.fxr_ab && rq_in_mission() && n - fx_ab_last >= 45u &&
        (fx_lmain > 0.004f || (fx_em_alive >= 6u && (fx_ab_n % 5u) == 1u))) {
        g_fxr_mask = kFxAbMask[fx_ab_n % 5u];
        g_fxr_bypass = 1;
        fx_ab_state = 1;
    }
}

/* ------------------------------------------------------------------ */
/* TEST(W589) sbfx_ab=1: Option-Reihe fuer Vergleichsbilder             */
/* ------------------------------------------------------------------ */
/* Je Screenshot-Zeitpunkt (screenshot_frame/_every, d3d11_render.c nimmt +0..+9 auf) gilt fuer Bild +k die Phase k:
 * 0 Original, 1 Punktlicht, 2 Schatten (shadow_hq; der Schattenpass laeuft im ganzen Lauf, shade_shadow=1 in der cfg,
 * ausserhalb der Schatten-Phasen T1 = 1 wie shade_shadow=0, render_shade.c fxr_ab_noshadow), 3 Strahlen,
 * 4 Hoehennebel, 5 Flimmern, 6 Feindetail, 7 Glas, 8 alle (W580 + W589), 9 Original (Bewegung zwischen +0 und +9),
 * 10 weich = alle ohne Aniso/Feindetail (Modern + Original-Weichheit, Nutzer 29.11.).
 * Werte je Option 100 % (Glas 60 %, Aniso 4 = moderat, Nutzer 29.11. "zu scharf"). Danach Werte der cfg zurueck. Farbregelung bleibt die der cfg. */
static const char *const kSbAbName[11] = { "original", "punktlicht", "schatten", "strahlen", "hoehennebel", "flimmern",
                                           "detail", "glas", "alle", "original2", "weich" };
static int fx_sbab_ph = -1;
int fxr_ab_noshadow(void) { return g_cfg.sbfx_ab && fx_sbab_ph >= 0 && fx_sbab_ph != 2 && fx_sbab_ph != 8 && fx_sbab_ph != 10; }
/* sbfx_ab=2: Reihe startet, sobald Leuchtquellen (Explosion/Feuer/Muendungsfeuer) in einer Welt-RT liegen, ab
 * screenshot_frame, hoechstens screenshot_max Reihen, mindestens screenshot_every Bilder Abstand */
static unsigned fx_sbab_t0, fx_sbab_ns;
int fxr_sbab_phase(unsigned n)
{
    unsigned sf = (unsigned)g_cfg.screenshot_frame, ev = (unsigned)g_cfg.screenshot_every;
    if (!g_cfg.sbfx_ab || !sf || !ev || n < sf) { return -1; }
    if (g_cfg.sbfx_ab == 2) { return (fx_sbab_t0 && n >= fx_sbab_t0 && n - fx_sbab_t0 <= 10u) ? (int)(n - fx_sbab_t0) : -1; }
    if ((n - sf) % ev > 10u || n > sf + 10u + (unsigned)g_cfg.screenshot_max * ev) { return -1; }
    return (int)((n - sf) % ev);
}
static int fx_sbab_lit(void)
{
    int s;
    for (s = 0; s < RTT_MAX; s++) {
        if (g_present_no - fx_gframe[s] <= 1u && fx_gn[s] >= 2u && fx_world_slot(s)) { return 1; }
    }
    return 0;
}
const char *fxr_sbab_name(unsigned n)
{
    int ph = fxr_sbab_phase(n);
    return ph < 0 ? NULL : kSbAbName[ph];
}
void fxr_sbab_present_end(unsigned n)
{
    static int have, sv[11];
    int *const f[11] = { &g_cfg.fx_plight, &g_cfg.shadow_hq, &g_cfg.world_rays, &g_cfg.world_hfog, &g_cfg.fx_haze,
                         &g_cfg.world_detail, &g_cfg.monitor_glass, &g_cfg.tex_aniso, &g_cfg.world_ao, &g_cfg.fx_glow,
                         &g_cfg.shadow_soft };
    unsigned sf = (unsigned)g_cfg.screenshot_frame, ev = (unsigned)g_cfg.screenshot_every, ph;
    int k, all;
    int php;
    if (!g_cfg.sbfx_ab || !sf || !ev || n + 1u < sf) { return; }
    if (g_cfg.sbfx_ab == 2 && fxr_sbab_phase(n + 1u) < 0 && fx_sbab_ns < (unsigned)g_cfg.screenshot_max &&
        (!fx_sbab_t0 || n + 1u - fx_sbab_t0 >= ev) && fx_sbab_lit()) { /* Ausloeser: Leuchtquellen im Bild */
        fx_sbab_t0 = n + 1u; fx_sbab_ns++;
    }
    php = fxr_sbab_phase(n + 1u);
    if (g_cfg.sbfx_ab == 1 && n + 1u > sf + 10u + (unsigned)g_cfg.screenshot_max * ev) { /* Reihe zu Ende (wie die Screenshots) */
        if (fx_sbab_ph >= 0 && have) { for (k = 0; k < 11; k++) { *f[k] = sv[k]; } fx_sbab_ph = -1; }
        return;
    }
    if (!have) { for (k = 0; k < 11; k++) { sv[k] = *f[k]; } have = 1; }
    ph = php < 0 ? 99u : (unsigned)php;
    if (ph > 10u) { /* ausserhalb der Reihe: Werte der cfg */
        if (fx_sbab_ph >= 0) { for (k = 0; k < 11; k++) { *f[k] = sv[k]; } fx_sbab_ph = -1; }
        return;
    }
    for (k = 0; k < 11; k++) { *f[k] = 0; }
    all = (ph == 8u || ph == 10u);
    if (ph == 1u || all) { g_cfg.fx_plight = 100; }
    if (ph == 2u || all) { g_cfg.shadow_hq = 1; }
    if (ph == 3u || all) { g_cfg.world_rays = 100; }
    if (ph == 4u || all) { g_cfg.world_hfog = 100; }
    if (ph == 5u || all) { g_cfg.fx_haze = 100; }
    if (ph == 6u || ph == 8u) { g_cfg.world_detail = 100; }
    if (ph == 7u || all) { g_cfg.monitor_glass = 60; }
    if (all) { g_cfg.tex_aniso = (ph == 8u) ? 4 : 0; g_cfg.world_ao = 100; g_cfg.fx_glow = 100; }
    fx_sbab_ph = (int)ph;
    HLOG_I("SBFXAB f=%u opt=%s shot=shot_%06u", n + 1u, kSbAbName[ph], n + 1u);
}

/* ------------------------------------------------------------------ */
/* Presets (ESC-Seite "Effekte")                                       */
/* ------------------------------------------------------------------ */
/* W173 LAUNCHER-P4: Werte aus sb_gfxpreset.h (Effekt-Teil des einheitlichen
 * Grafik-Presets; Schluessel aktiver Effect Packs zaehlen nicht). */
int fxr_preset_match(void)
{
    int q;
    for (q = 0; q < 3; q++) {
        if (sb_gfx_part_is(q, SB_GFX_FX)) { return q; }
    }
    return -1;
}
void fxr_preset_apply(int q)
{
    if (q < 0 || q > 2) { return; }
    sb_gfx_part_apply(q, SB_GFX_FX);
}
const char *fxr_preset_key(int q)
{
    /* W173: Effekt-Stufe (Teil des Grafik-Presets); W626: Effekte der Presets Original/Enhanced/Remastered */
    static const char *const pn[3] = { "ovl.v_orig", "ovl.v_enhanced", "ovl.v_remastered" };
    return (q >= 0 && q < 3) ? pn[q] : "ovl.v_custom";
}
