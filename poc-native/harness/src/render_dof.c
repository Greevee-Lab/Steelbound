/* render_dof.c - W882 REPLAY-KAMERA: Tiefenschaerfe (Fokus) der freien Replay-Kamera aus dem Tiefenpuffer der Welt.
 *
 * Laeuft nur bei aktiver freier Kamera mit Tiefenschaerfe (sb_rcam_dof), sonst kein Pass -> bitgleich.
 * Ort: in der Zwischenbild-Wiedergabe direkt auf dem Weltziel (render_interp_replay.c, ic_world_rtv): SB vor dem ersten
 * Draw, der das Welt-RT liest (Komposition in den Monitor), LoC (Welt im Backbuffer) nach dem letzten 3D-Draw - Farbe und
 * Tiefe gehoeren so zum selben Ziel, HUD/Leisten/Einblendungen bleiben scharf. Quelle: Kopie der Zielfarbe (t0) und Kopie
 * seines Tiefenpuffers (t1). Blicktiefe w = zn*zf / (zf - z*(zf - zn)) mit der Projektion der freien
 * Kamera; Unschaerfekreis CoC = |w - Fokus| / w * k (Pixel, begrenzt), wie rcam_coc_px (sb_rcam_core.h, Selbsttest).
 * Sammeln auf einer Spirale (goldener Winkel, 24 Abgriffe, je Pixel gedreht): Abgriffe vor der Mitte zaehlen mit
 * ihrem eigenen CoC (unscharfer Vordergrund deckt), Abgriffe dahinter hoechstens mit dem CoC der Mitte (kein
 * Hintergrund-Saum um scharfe Kanten). Auto-Fokus: Tiefe der Bildmitte per asynchroner Rueckleseung (3 Puffer,
 * kein Warten), weich nachgefuehrt in sb_rcam_dof_autofocus. ASCII only. */
#include "render_int.h"
#include "render_post.h"
#include "sb_rcam.h"
#include "sb_rcam_core.h"
#include "render_aa.h" /* MSAA-Zwilling: aa_twin_on, aa_resolve_res, aa_note_write */

static const char kDOF_VS[] =
    "struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
    "O main(uint id : SV_VertexID) { O o; float2 t = float2((id << 1) & 2, id & 2);\n"
    "  o.uv = t; o.p = float4(t.x * 2.0 - 1.0, 1.0 - t.y * 2.0, 0.0, 1.0); return o; }\n";

/* p0 = Fokus, k (CoC-Pixel bei |w-F|/w = 1), CoC-Grenze (Pixel), zn; p1 = zf, 1/Breite, 1/Hoehe, -;
 * p2 = Tiefe/Farbe-Massstab x, y, -, - */
#define DOF_PS_HEAD \
    "cbuffer P : register(b0) { float4 p0; float4 p1; float4 p2; };\n" \
    "Texture2D t0 : register(t0); SamplerState s0 : register(s0);\n" \
    "float lin(float z) { return (z >= 1.0) ? p1.x : p0.w * p1.x / (p1.x - z * (p1.x - p0.w)); }\n" \
    "float coc(float d) { return min(abs(d - p0.x) / max(d, 1e-3) * p0.y, p0.z); }\n"
#define DOF_PS_MAIN \
    "float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {\n" \
    "  float dc = dep(pos.xy); float cc = coc(dc);\n" \
    "  if (p2.z > 0.5) { float v = saturate(log2(max(dc, p0.w) / p0.w) / log2(p1.x / p0.w)); return float4(v, v, v, 1.0); }\n" \
    "  float4 col = t0.SampleLevel(s0, uv, 0);\n" \
    "  if (cc < 0.5) return col;\n" \
    "  float3 acc = col.rgb; float ws = 1.0;\n" \
    "  float rot = 6.2831853 * frac(52.9829189 * frac(dot(pos.xy, float2(0.06711056, 0.00583715))));\n" \
    "  [unroll] for (int i = 0; i < 24; i++) {\n" \
    "    float r = sqrt((i + 0.5) / 24.0) * cc; float a = i * 2.39996323 + rot;\n" \
    "    float2 o = float2(cos(a), sin(a)) * r;\n" \
    "    float ds = dep(pos.xy + o); float cs = coc(ds);\n" \
    "    float w = saturate(((ds < dc) ? cs : min(cs, cc)) - r + 1.0);\n" \
    "    acc += t0.SampleLevel(s0, uv + o * p1.yz, 0).rgb * w; ws += w; }\n" \
    "  return float4(acc / ws, col.a); }\n"

static const char kDOF_PS[] =
    DOF_PS_HEAD
    "Texture2D<float> t1 : register(t1);\n"
    "float dep(float2 sp) { uint w, h; t1.GetDimensions(w, h); int2 q = clamp(int2(sp * p2.xy), int2(0, 0), int2(w, h) - 1);\n"
    "  return lin(t1.Load(int3(q, 0))); }\n"
    DOF_PS_MAIN;
static const char kDOF_PS_MS[] =
    DOF_PS_HEAD
    "Texture2DMS<float> t1 : register(t1);\n"
    "float dep(float2 sp) { uint w, h, n; t1.GetDimensions(w, h, n); int2 q = clamp(int2(sp * p2.xy), int2(0, 0), int2(w, h) - 1);\n"
    "  return lin(t1.Load(q, 0)); }\n"
    DOF_PS_MAIN;

static sb_post_fs_t s_fs = { kDOF_VS, kDOF_PS, 48, "DOF: Ressourcen gescheitert -> Tiefenschaerfe wirkungslos" };
static sb_post_fs_t s_fsm = { kDOF_VS, kDOF_PS_MS, 48, "DOF: Ressourcen (MSAA) gescheitert -> Tiefenschaerfe wirkungslos" };

static ID3D11Texture2D *s_dt;          /* Tiefen-Kopie */
static ID3D11ShaderResourceView *s_dsrv;
static D3D11_TEXTURE2D_DESC s_dd;
static ID3D11Texture2D *s_rb[3];       /* Auto-Fokus: Rueckleseung 1x1 */
static volatile LONG s_rbk, s_rbn[3], s_napply;
static float s_af_zn = 1.0f, s_af_zf = 1000.0f;
static unsigned s_nlog;

static DXGI_FORMAT dof_typeless(DXGI_FORMAT f, DXGI_FORMAT *srv)
{
    switch (f) {
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24G8_TYPELESS: *srv = DXGI_FORMAT_R24_UNORM_X8_TYPELESS; return DXGI_FORMAT_R24G8_TYPELESS;
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_R32_TYPELESS: *srv = DXGI_FORMAT_R32_FLOAT; return DXGI_FORMAT_R32_TYPELESS;
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32G8X24_TYPELESS: *srv = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; return DXGI_FORMAT_R32G8X24_TYPELESS;
    case DXGI_FORMAT_D16_UNORM:
    case DXGI_FORMAT_R16_TYPELESS: *srv = DXGI_FORMAT_R16_UNORM; return DXGI_FORMAT_R16_TYPELESS;
    default: *srv = DXGI_FORMAT_UNKNOWN; return DXGI_FORMAT_UNKNOWN;
    }
}

static void dof_free(void)
{
    int k;
    if (s_dsrv) { ID3D11ShaderResourceView_Release(s_dsrv); s_dsrv = NULL; }
    if (s_dt) { ID3D11Texture2D_Release(s_dt); s_dt = NULL; }
    for (k = 0; k < 3; k++) { if (s_rb[k]) { ID3D11Texture2D_Release(s_rb[k]); s_rb[k] = NULL; } s_rbn[k] = 0; }
    memset(&s_dd, 0, sizeof s_dd);
}

/* Kopie des Tiefenpuffers res (Format/Groesse/Abtastung wie die Quelle), Kontext c (Wiedergabe: Deferred Context). */
static ID3D11ShaderResourceView *dof_depth(ID3D11DeviceContext *c, ID3D11Resource *res)
{
    D3D11_TEXTURE2D_DESC td;
    DXGI_FORMAT tl, sf;
    if (!res) return NULL;
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &td);
    tl = dof_typeless(td.Format, &sf);
    if (tl == DXGI_FORMAT_UNKNOWN) {
        if (s_nlog++ < 2u) HLOG_W("DOF: Tiefenformat %u nicht lesbar - Tiefenschaerfe aus", (unsigned)td.Format);
        return NULL;
    }
    if (!s_dt || s_dd.Width != td.Width || s_dd.Height != td.Height || s_dd.Format != tl ||
        s_dd.SampleDesc.Count != td.SampleDesc.Count || s_dd.SampleDesc.Quality != td.SampleDesc.Quality) {
        D3D11_TEXTURE2D_DESC nd = td;
        D3D11_SHADER_RESOURCE_VIEW_DESC vd;
        dof_free();
        nd.Format = tl;
        nd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        nd.Usage = D3D11_USAGE_DEFAULT;
        nd.CPUAccessFlags = 0;
        nd.MiscFlags = 0;
        nd.MipLevels = 1;
        nd.ArraySize = 1;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &nd, NULL, &s_dt)) || !s_dt) {
            s_dt = NULL;
            return NULL;
        }
        memset(&vd, 0, sizeof vd);
        vd.Format = sf;
        if (td.SampleDesc.Count > 1) {
            vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
        } else {
            vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            vd.Texture2D.MipLevels = 1;
        }
        if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)s_dt, &vd, &s_dsrv)) || !s_dsrv) {
            dof_free();
            return NULL;
        }
        s_dd = nd;
        if (td.SampleDesc.Count == 1 && tl == DXGI_FORMAT_R24G8_TYPELESS) { /* Auto-Fokus: Rueckleseung 1x1 */
            D3D11_TEXTURE2D_DESC rd = nd;
            int k;
            rd.Width = rd.Height = 1;
            rd.BindFlags = 0;
            rd.Usage = D3D11_USAGE_STAGING;
            rd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            for (k = 0; k < 3; k++) {
                if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &rd, NULL, &s_rb[k]))) s_rb[k] = NULL;
            }
        }
        HLOG_I("DOF: Tiefen-Kopie %ux%u fmt %u, %u Abtastungen", td.Width, td.Height, (unsigned)td.Format, td.SampleDesc.Count);
    }
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)s_dt, res);
    return s_dsrv;
}

/* Vollbild-Dreieck mit Kontext c; aller beruehrte Zustand gesichert und zurueckgesetzt (die Wiedergabe setzt ihn nicht je
 * Op neu). Wie sb_post_fs_draw, zusaetzlich Tiefe an t1. */
static void dof_draw(ID3D11DeviceContext *c, sb_post_fs_t *p, ID3D11RenderTargetView *rtv, ID3D11ShaderResourceView *dsrv,
                     float vpw, float vph)
{
    D3D11_VIEWPORT vp, s_vp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT s_nvp = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE, s_mask = 0, s_sref = 0;
    ID3D11RenderTargetView *s_rtv = NULL;
    ID3D11DepthStencilView *s_dsv = NULL;
    ID3D11BlendState *s_bs = NULL;
    FLOAT s_bf[4];
    ID3D11DepthStencilState *s_ds = NULL;
    ID3D11RasterizerState *s_rs = NULL;
    ID3D11InputLayout *s_lay = NULL;
    D3D11_PRIMITIVE_TOPOLOGY s_topo;
    ID3D11VertexShader *s_vs = NULL;
    ID3D11PixelShader *s_ps = NULL;
    ID3D11ShaderResourceView *s_srv[2] = { NULL, NULL }, *nul[2] = { NULL, NULL }, *use[2];
    ID3D11SamplerState *s_smp = NULL;
    ID3D11Buffer *s_cb = NULL;
    int k;
    ID3D11DeviceContext_OMGetRenderTargets(c, 1, &s_rtv, &s_dsv);
    ID3D11DeviceContext_OMGetBlendState(c, &s_bs, s_bf, &s_mask);
    ID3D11DeviceContext_OMGetDepthStencilState(c, &s_ds, &s_sref);
    ID3D11DeviceContext_RSGetState(c, &s_rs);
    ID3D11DeviceContext_RSGetViewports(c, &s_nvp, s_vp);
    ID3D11DeviceContext_IAGetInputLayout(c, &s_lay);
    ID3D11DeviceContext_IAGetPrimitiveTopology(c, &s_topo);
    ID3D11DeviceContext_VSGetShader(c, &s_vs, NULL, NULL);
    ID3D11DeviceContext_PSGetShader(c, &s_ps, NULL, NULL);
    ID3D11DeviceContext_PSGetShaderResources(c, 0, 2, s_srv);
    ID3D11DeviceContext_PSGetSamplers(c, 0, 1, &s_smp);
    ID3D11DeviceContext_PSGetConstantBuffers(c, 0, 1, &s_cb);
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = vpw;
    vp.Height = vph;
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 2, nul); /* Ziel/Quellen nicht zugleich gebunden */
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &rtv, NULL);
    ID3D11DeviceContext_OMSetBlendState(c, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(c, p->ds, 0);
    ID3D11DeviceContext_RSSetState(c, p->rs);
    ID3D11DeviceContext_RSSetViewports(c, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(c, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(c, p->vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(c, p->ps, NULL, 0);
    use[0] = p->srv;
    use[1] = dsrv;
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 2, use);
    ID3D11DeviceContext_PSSetSamplers(c, 0, 1, &p->smp);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 1, &p->cb);
    ID3D11DeviceContext_Draw(c, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 2, nul);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &s_rtv, s_dsv);
    ID3D11DeviceContext_OMSetBlendState(c, s_bs, s_bf, s_mask);
    ID3D11DeviceContext_OMSetDepthStencilState(c, s_ds, s_sref);
    ID3D11DeviceContext_RSSetState(c, s_rs);
    if (s_nvp) ID3D11DeviceContext_RSSetViewports(c, s_nvp, s_vp);
    ID3D11DeviceContext_IASetInputLayout(c, s_lay);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, s_topo);
    ID3D11DeviceContext_VSSetShader(c, s_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(c, s_ps, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 2, s_srv);
    ID3D11DeviceContext_PSSetSamplers(c, 0, 1, &s_smp);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 1, &s_cb);
    if (s_rtv) ID3D11RenderTargetView_Release(s_rtv);
    if (s_dsv) ID3D11DepthStencilView_Release(s_dsv);
    if (s_bs) ID3D11BlendState_Release(s_bs);
    if (s_ds) ID3D11DepthStencilState_Release(s_ds);
    if (s_rs) ID3D11RasterizerState_Release(s_rs);
    if (s_lay) ID3D11InputLayout_Release(s_lay);
    if (s_vs) ID3D11VertexShader_Release(s_vs);
    if (s_ps) ID3D11PixelShader_Release(s_ps);
    for (k = 0; k < 2; k++) { if (s_srv[k]) ID3D11ShaderResourceView_Release(s_srv[k]); }
    if (s_smp) ID3D11SamplerState_Release(s_smp);
    if (s_cb) ID3D11Buffer_Release(s_cb);
}

int sb_dof_on(void)
{
    sb_rcam_dof_t d;
    return sb_rcam_dof(&d);
}

void sb_dof_world(ID3D11DeviceContext *c, ID3D11RenderTargetView *rtv, ID3D11Resource *color, ID3D11Resource *depth)
{
    sb_rcam_dof_t d;
    sb_post_fs_t *p;
    ID3D11ShaderResourceView *dsrv;
    D3D11_TEXTURE2D_DESC td;
    D3D11_MAPPED_SUBRESOURCE m;
    float cb[12];
    static unsigned nskip;
    if (!c || !rtv || !color || !depth || !sb_rcam_dof(&d)) return;
    if (aa_twin_on(rtv)) { /* MSAA-Zwilling: dessen Tiefe liegt nicht im Original-Tiefenpuffer */
        if (nskip++ == 0u) HLOG_W("DOF: Weltziel mit MSAA-Zwilling (aa_msaa) - Tiefenschaerfe aus");
        return;
    }
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)color, &td);
    if (td.SampleDesc.Count > 1) return;
    dsrv = dof_depth(c, depth);
    if (!dsrv) return;
    p = s_dd.SampleDesc.Count > 1 ? &s_fsm : &s_fs;
    if (!sb_post_fs_init(p) || !sb_post_fs_ensure_copy(p, color)) return;
    aa_resolve_res(c, color);
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)p->tex, color);
    if (d.mode == 2 && s_rb[0]) { /* Auto-Fokus: Mitte kopieren; gelesen wird im Present (sb_dof_poll) */
        D3D11_BOX bx;
        unsigned k = (unsigned)InterlockedIncrement(&s_rbk) % 3u;
        bx.left = s_dd.Width / 2u;
        bx.top = s_dd.Height * 211u / 512u; /* Mitte des Spiel-Viewports (SB 422 von 512 Zeilen; LoC: nahe Mitte) */
        if (g_sba_loc) bx.top = s_dd.Height / 2u;
        bx.right = bx.left + 1u;
        bx.bottom = bx.top + 1u;
        bx.front = 0;
        bx.back = 1;
        if (s_rb[k] && !s_rbn[k]) {
            ID3D11DeviceContext_CopySubresourceRegion(c, (ID3D11Resource *)s_rb[k], 0, 0, 0, 0, (ID3D11Resource *)s_dt, 0, &bx);
            InterlockedExchange(&s_rbn[k], 1);
        }
        s_af_zn = d.zn;
        s_af_zf = d.zf;
    }
    cb[0] = d.focus;
    cb[1] = d.strength * (float)td.Height * 0.04f;
    cb[2] = d.strength * (float)td.Height * 0.02f + 0.5f;
    cb[3] = d.zn;
    cb[4] = d.zf;
    cb[5] = 1.0f / (float)td.Width;
    cb[6] = 1.0f / (float)td.Height;
    cb[7] = 0.0f;
    cb[8] = (float)s_dd.Width / (float)td.Width;
    cb[9] = (float)s_dd.Height / (float)td.Height;
    cb[10] = (g_cfg.replay_freecam_test == 2) ? 1.0f : 0.0f; /* DIAG: Tiefe als Graustufen (log, zn..zf) */
    cb[11] = 0.0f;
    if (FAILED(ID3D11DeviceContext_Map(c, (ID3D11Resource *)p->cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    memcpy(m.pData, cb, sizeof cb);
    ID3D11DeviceContext_Unmap(c, (ID3D11Resource *)p->cb, 0);
    dof_draw(c, p, rtv, dsrv, (float)td.Width, (float)td.Height);
    aa_note_write(color);
    InterlockedIncrement(&s_napply);
}

/* Present (Immediate Context, unter ctx_lock): fertige Auto-Fokus-Kopien lesen, ohne zu warten. */
int sb_dof_af_pending(void)
{
    return s_rbn[0] || s_rbn[1] || s_rbn[2];
}

void sb_dof_poll(void)
{
    D3D11_MAPPED_SUBRESOURCE m;
    int k;
    for (k = 0; k < 3; k++) {
        if (!s_rb[k] || !s_rbn[k]) continue;
        if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)s_rb[k], 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m))) {
            unsigned v = *(const unsigned *)m.pData;
            ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)s_rb[k], 0);
            InterlockedExchange(&s_rbn[k], 0);
            if ((v & 0xFFFFFFu) != 0u) sb_rcam_dof_autofocus((float)rcam_depth_lin((double)(v & 0xFFFFFFu) / 16777215.0, s_af_zn, s_af_zf));
        }
    }
}
