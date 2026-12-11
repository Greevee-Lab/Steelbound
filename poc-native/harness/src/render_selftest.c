/* render_selftest.c - RENDER-QA (W77): Einzeltests fuer VSH-Interpreter,
 * VSH->HLSL-Uebersetzung und Combiner->HLSL-Uebersetzung.
 *  1. CPU-Interpreter (rqv_selftest): konstruierte Slots je Befehl/Sonderfall.
 *  2. GPU-VS: alle 27 Spiel-Programme (Mikrocode aus W77_cen1) uebersetzen,
 *     auf einem WARP-Device fuer Zufallseingaben ausfuehren und oD0/oD1/oFog/
 *     oT0..3 gegen den CPU-Interpreter pruefen.
 *  3. Combiner: alle 18 Spiel-PS kompilieren; konstruierte Faelle (Modulate,
 *     Licht-PS mit Nebel/Spekular, Dot/Mux/Ausgabeabbildung/Final-Summe)
 *     gegen von Hand nach NV2A-Formeln gerechnete Werte.
 * Aufruf: render_selftest.exe [default.xbe]  (Exit 0 = alle Tests ok,
 * 1 = FAIL, 2 = Umgebung: d3dcompiler/WARP/XBE fehlt).
 * W152 COMM-SELFTEST: privat kommen die Vektoren aus render_selftest_data.h
 * (privat, nicht im Export); community laedt sie zur Laufzeit aus der eigenen
 * default.xbe (Datei-Offsets + FNV-1a32 aus render_selftest_xbe.h, erzeugt von
 * scripts/selftest_vectors.py). Ohne XBE: SKIP (Exit 2) mit Hinweis. */
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "render_vsh.h"
#include "render_psgen.h"
#include "render_cpersp_math.h"
#include "sb_edition.h"
#include "sb_texhash.h" /* W288 PACK-ZERO-TEX */
#include "sb_atlas.h" /* W556 LOC-TEXPACK-2 */
#include "render_interp_tree.h" /* W506 ISSUE-105 */
#include "render_interp_cam.h" /* W618 Kamera-Modell */
#include "render_interp_proj.h" /* W762 PROJ-INTERP */
#include "loc_aim_law.h" /* W376 LOC-LOCAL-AIM */
#include "loc_smooth_math.h" /* W385 LOC-SMOOTH */
#include "render_pace.h" /* W393 LOC-PACING */
#include "loc_hud_math.h" /* W394 LOC-HUD-VIEW */
#include "loc_ls_il.h" /* W613 LS-INSTANT-LOOK */
#include "loc_ret_mark.h" /* W444 LOC-RETICLE-MARK */
#include "loc_aimassist.h" /* W442 LOC-AIMASSIST */
#include "render_loclook.h" /* W358 LOC-LOOK */
#include "sb_packtag.h" /* W593 PACK-HUD-CRISP */
#include "render_monq_crt.h" /* W646 MONQ-CLEAR */
#include "render_retro_core.h" /* W666 SB-EXTRAS */
#include "sb_cfgline.h" /* W664 MONQ-CLEAR2 */
#include "sb_monq_sharp.h" /* W676 MONQ-SHARP */
#include "render_line_src.h" /* W352 ISSUE-EMP line_scale */
#include "render_fbclip.h" /* W657 ISSUE191 rhw_fbclip */
#include "render_vabudget.h" /* W746 INTEL-VA */
#include "render_interp_shref.h" /* W361 LOC-INTERP-CRASH */
#include "render_interp_eye.h" /* W448 LOC-CHAFF-LOOK */
#include "render_p2eye.h" /* W708 SB-M23-LONG */
#include "render_interp_grain.h" /* W678 MONFX-GRAIN */
#include "sb_gif.h" /* W756 GRAIN-GIF */
#include "sb_grain_gif.h" /* W756: SB_GG_* */
#include <wincodec.h> /* W756: GIF mit WIC gegenpruefen */
#include "render_sblook.h" /* W459 LOC-FX-LIGHT */
#include "render_sbfx.h" /* W580 SB-FX */
#include "render_bloomlag.h" /* W507 LOC-BLOOM-LAG */
#include "render_interp_audit.h" /* W594 INTERP-ALL */
#include "loc_postscene.h" /* W509 DEBRIEF-BLOOM */
#include "render_vsh_zadd.h" /* W563 LOC-LIGHTS */
#include "render_visqz.h" /* W477 SB-SUN-WHITEOUT */
#include "render_locmenu.h" /* W377 LOC-MENU-FPS */
#include "render_rq_exp.h" /* W383 LOC-GH-DATA (#62) */
#include "render_cull.h" /* W747 loc_cull */
#include "sb_tex_budget.h" /* W383 LOC-GH-DATA (#60) */
#include "sb_ovl_loclock.h" /* W416 LOC-ESC-MENU */
#include "ovs_ttf.h" /* W564 OVERLAY-SKIN */
#include "ovs_gameart.h" /* W612 SKIN-AUTHENTIC */
#include "sb_gfxpreset.h" /* W615 PRESET-MODERN, W626 GFX-SIMPLE */
#include "sb_origflag.h"  /* W615 */
#include "sb_stage_name.h" /* W579 SB-ATMOS */
#include "sb_view_calc.h" /* W595 VIEW-DIST */
#include "render_scopy_rule.h" /* W642 RAIN-DROPS */
#include "sb_gpudiag.h" /* W707 */
#include "render_visq_seg.h" /* W722 GFX-TICKETS-B (#211/#216) */
#if SB_EDITION_COMMUNITY
#include "render_selftest_xbe.h"
/* Gleiche Formen wie in render_selftest_data.h, aber mit Lade-Puffern
 * statt eingebetteter Spielbytes (st_load_xbe fuellt sie aus der XBE). */
typedef struct { unsigned handle, n; unsigned *w; } st_vs_t;
typedef struct { unsigned handle; unsigned d[60]; } st_ps_t;
static st_vs_t st_vs[ST_XBE_NVS];
static unsigned st_vs_buf[ST_XBE_VS_WORDS];
static st_ps_t st_ps[ST_XBE_NPS];

static unsigned st_fnv1a(const unsigned char *p, size_t n)
{
    unsigned h = 0x811C9DC5u, i;
    for (i = 0; i < n; i++) { h ^= p[i]; h *= 0x01000193u; }
    return h;
}

/* XBE-Pfad: argv[1] > SB_SELFTEST_XBE > default.xbe neben der Exe.
 * Liefert 1 + Pfad in buf, sonst 0 (tried nennt den Kandidaten). */
static int st_find_xbe(int argc, char **argv, char *buf, size_t cap,
                       char *tried, size_t tcap)
{
    char exe[MAX_PATH], *bs;
    const char *env;
    FILE *f;
    tried[0] = '\0';
    if (argc > 1 && argv[1][0]) {
        _snprintf_s(tried, tcap, _TRUNCATE, "%s", argv[1]);
        f = NULL; fopen_s(&f, argv[1], "rb");
        if (f) { fclose(f); strcpy_s(buf, cap, argv[1]); return 1; }
        return 0;
    }
    env = NULL; _dupenv_s((char **)&env, NULL, "SB_SELFTEST_XBE");
    if (env && env[0]) {
        _snprintf_s(tried, tcap, _TRUNCATE, "%s", env);
        f = NULL; fopen_s(&f, env, "rb");
        if (f) { fclose(f); strcpy_s(buf, cap, env); free((void *)env); return 1; }
        free((void *)env);
        return 0;
    }
    free((void *)env);
    exe[0] = '\0';
    GetModuleFileNameA(NULL, exe, sizeof exe);
    bs = strrchr(exe, '\\');
    if (bs) {
        size_t nd = (size_t)(bs - exe) + 1;
        if (nd + 12 < cap) { memcpy(buf, exe, nd); strcpy_s(buf + nd, cap - nd, "default.xbe"); }
        else { strcpy_s(buf, cap, "default.xbe"); }
    } else {
        strcpy_s(buf, cap, "default.xbe");
    }
    _snprintf_s(tried, tcap, _TRUNCATE, "%s", buf);
    f = NULL; fopen_s(&f, buf, "rb");
    if (f) { fclose(f); return 1; }
    return 0;
}

/* Vektoren aus der XBE-Datei lesen + je Vektor per FNV-1a32 pruefen.
 * 1 = ok (dieselben Pruefungen wie privat laufen danach), 0 = FAIL. */
static int st_load_xbe(const char *path)
{
    unsigned char *img = NULL;
    long size;
    size_t i, used = 0;
    FILE *f = NULL;
    if (fopen_s(&f, path, "rb") || !f) { printf("XBE nicht lesbar: %s\n", path); return 0; }
    fseek(f, 0, SEEK_END); size = ftell(f); fseek(f, 0, SEEK_SET);
    if (size < 4) { fclose(f); printf("XBE zu klein: %s\n", path); return 0; }
    img = (unsigned char *)malloc((size_t)size);
    if (!img || fread(img, 1, (size_t)size, f) != (size_t)size) {
        fclose(f); free(img);
        printf("XBE nicht lesbar: %s\n", path); return 0;
    }
    fclose(f);
    if (memcmp(img, "XBEH", 4) != 0) {
        printf("FAIL: keine XBE (Magie fehlt): %s\n", path);
        free(img); return 0;
    }
    for (i = 0; i < ST_XBE_NVS; i++) {
        unsigned off = st_xbe_vs[i].off, nw = st_xbe_vs[i].nwords;
        if ((double)off + (double)nw * 4.0 > (double)size ||
            st_fnv1a(img + off, (size_t)nw * 4u) != st_xbe_vs[i].fnv) {
            printf("FAIL: VSH-Vektor 0x%X (off 0x%X, %u Woerter) ungueltig - "
                   "falsche XBE-Version? (%s)\n", st_xbe_vs[i].handle, off, nw, path);
            free(img); return 0;
        }
        st_vs[i].handle = st_xbe_vs[i].handle;
        st_vs[i].n = nw / 4u;
        st_vs[i].w = st_vs_buf + used;
        memcpy(st_vs_buf + used, img + off, (size_t)nw * 4u);
        used += nw;
    }
    for (i = 0; i < ST_XBE_NPS; i++) {
        unsigned off = st_xbe_ps[i].off, nw = st_xbe_ps[i].nwords;
        if (nw != 60 || (double)off + (double)nw * 4.0 > (double)size ||
            st_fnv1a(img + off, (size_t)nw * 4u) != st_xbe_ps[i].fnv) {
            printf("FAIL: PS-Vektor 0x%X (off 0x%X) ungueltig - "
                   "falsche XBE-Version? (%s)\n", st_xbe_ps[i].handle, off, path);
            free(img); return 0;
        }
        st_ps[i].handle = st_xbe_ps[i].handle;
        memcpy(st_ps[i].d, img + off, sizeof st_ps[i].d);
    }
    free(img);
    printf("Vektoren aus XBE: %s (%u VS + %u PS, Pruefsummen ok)\n",
           path, (unsigned)ST_XBE_NVS, (unsigned)ST_XBE_NPS);
    return 1;
}
#else
#include "render_selftest_data.h"
#endif

#pragma comment(lib, "d3d11.lib")

static ID3D11Device *g_d;
static ID3D11DeviceContext *g_c;
static int g_fail;

static void st_log(const char *s) { printf("%s\n", s); }

typedef HRESULT(WINAPI *fn_comp)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *,
                                 LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);
static fn_comp g_comp;

static ID3DBlob *compile(const char *src, const char *target)
{
    ID3DBlob *code = NULL, *err = NULL;
    HRESULT hr = g_comp(src, strlen(src), NULL, NULL, NULL, "main", target,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
    if (FAILED(hr)) {
        printf("COMPILE-FEHLER %s: %s\n", target, err ? (const char *)err->lpVtbl->GetBufferPointer(err) : "?");
        if (err) { err->lpVtbl->Release(err); }
        return NULL;
    }
    if (err) { err->lpVtbl->Release(err); }
    return code;
}

static unsigned g_rng = 12345u;
static float frand(float lo, float hi)
{
    g_rng = g_rng * 1664525u + 1013904223u;
    return lo + (hi - lo) * (float)((g_rng >> 8) & 0xFFFFu) / 65535.0f;
}

static ID3D11Buffer *mkbuf(UINT bind, const void *data, UINT size)
{
    D3D11_BUFFER_DESC bd;
    D3D11_SUBRESOURCE_DATA sd;
    ID3D11Buffer *b = NULL;
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = (size + 15u) & ~15u;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = bind;
    sd.pSysMem = data; sd.SysMemPitch = 0; sd.SysMemSlicePitch = 0;
    if (FAILED(ID3D11Device_CreateBuffer(g_d, &bd, data ? &sd : NULL, &b))) { return NULL; }
    return b;
}

/* 1x1-Ziele (float4) + Staging */
#define NRT 7
static ID3D11Texture2D *g_rt[NRT], *g_stg;
static ID3D11RenderTargetView *g_rtv[NRT];

static int mk_targets(void)
{
    D3D11_TEXTURE2D_DESC td;
    int i;
    memset(&td, 0, sizeof td);
    td.Width = 1; td.Height = 1; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET;
    for (i = 0; i < NRT; i++) {
        if (FAILED(ID3D11Device_CreateTexture2D(g_d, &td, NULL, &g_rt[i]))) { return 0; }
        if (FAILED(ID3D11Device_CreateRenderTargetView(g_d, (ID3D11Resource *)g_rt[i], NULL, &g_rtv[i]))) { return 0; }
    }
    td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(ID3D11Device_CreateTexture2D(g_d, &td, NULL, &g_stg))) { return 0; }
    return 1;
}

static void readrt(int i, float out[4])
{
    D3D11_MAPPED_SUBRESOURCE m;
    ID3D11DeviceContext_CopyResource(g_c, (ID3D11Resource *)g_stg, (ID3D11Resource *)g_rt[i]);
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_c, (ID3D11Resource *)g_stg, 0, D3D11_MAP_READ, 0, &m))) {
        memcpy(out, m.pData, 16);
        ID3D11DeviceContext_Unmap(g_c, (ID3D11Resource *)g_stg, 0);
    }
}

static void setvp(void)
{
    D3D11_VIEWPORT vp;
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = 1; vp.Height = 1; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_RSSetViewports(g_c, 1, &vp);
}

static float clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

static int near4(const float *a, const float *b, float tol)
{
    int k;
    for (k = 0; k < 4; k++) {
        float d = fabsf(a[k] - b[k]), s = fabsf(b[k]) > 1.0f ? fabsf(b[k]) : 1.0f;
        if (!(d <= tol * s)) { return 0; }
    }
    return 1;
}

/* ---------- 2: GPU-VS gegen CPU-Interpreter ---------- */
static const char *kVsOutPS =
    "struct PSIN { float4 pos : SV_Position; float4 col : COLOR0; float2 uv : TEXCOORD0;\n"
    "  float4 spec : COLOR1; float4 t0 : TEXCOORD1; float4 t1 : TEXCOORD2;\n"
    "  float4 t2 : TEXCOORD3; float4 t3 : TEXCOORD4; float fog : TEXCOORD5; };\n"
    "struct PO { float4 a : SV_Target0; float4 b : SV_Target1; float4 c : SV_Target2; float4 d : SV_Target3;\n"
    "  float4 e : SV_Target4; float4 f : SV_Target5; float4 g : SV_Target6; };\n"
    "PO main(PSIN i) { PO o; o.a = i.col; o.b = i.spec; o.c = i.t0; o.d = i.t1;\n"
    "  o.e = float4(i.fog, 0, 0, 0); o.f = i.t2; o.g = i.t3; return o; }\n";

static void test_vs_gpu(void)
{
    ID3DBlob *psb = compile(kVsOutPS, "ps_4_0");
    ID3D11PixelShader *ps = NULL;
    unsigned t, ok = 0, bad = 0;
    char line[256];
    if (!psb) { g_fail++; return; }
    ID3D11Device_CreatePixelShader(g_d, psb->lpVtbl->GetBufferPointer(psb), psb->lpVtbl->GetBufferSize(psb), NULL, &ps);
    psb->lpVtbl->Release(psb);
    for (t = 0; t < sizeof st_vs / sizeof st_vs[0]; t++) {
        rqv_prog_t p;
        static char src[65536];
        unsigned char cof[RQV_NCONST];
        unsigned nc = 0, k, nv = 0, rep;
        ID3DBlob *vsb;
        ID3D11VertexShader *vs = NULL;
        ID3D11InputLayout *lay = NULL;
        D3D11_INPUT_ELEMENT_DESC el[3 + 16];
        int prog_ok = 1;
        if (!rqv_decode(st_vs[t].w, st_vs[t].n, &p)) {
            snprintf(line, sizeof line, "VSGPU vs=0x%X dekodieren FAIL", st_vs[t].handle); st_log(line);
            g_fail++; continue;
        }
        if (!rqv_hlsl(&p, 0, src, sizeof src, cof, &nc)) { st_log("VSGPU HLSL zu lang"); g_fail++; continue; }
        vsb = compile(src, "vs_4_0");
        if (!vsb) { g_fail++; continue; }
        ID3D11Device_CreateVertexShader(g_d, vsb->lpVtbl->GetBufferPointer(vsb), vsb->lpVtbl->GetBufferSize(vsb), NULL, &vs);
        memset(el, 0, sizeof el);
        el[0].SemanticName = "POSITION"; el[0].Format = DXGI_FORMAT_R32G32B32A32_FLOAT; el[0].AlignedByteOffset = 0;
        el[1].SemanticName = "COLOR"; el[1].Format = DXGI_FORMAT_R32G32B32A32_FLOAT; el[1].AlignedByteOffset = 16;
        el[2].SemanticName = "TEXCOORD"; el[2].Format = DXGI_FORMAT_R32G32_FLOAT; el[2].AlignedByteOffset = 32;
        for (k = 0; k < 16u; k++) {
            if (p.vinmask & (1u << k)) {
                D3D11_INPUT_ELEMENT_DESC *e = &el[3 + nv];
                e->SemanticName = "ATTR"; e->SemanticIndex = nv; e->Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
                e->InputSlot = 2; e->AlignedByteOffset = nv * 16u; nv++;
            }
        }
        if (FAILED(ID3D11Device_CreateInputLayout(g_d, el, 3 + nv, vsb->lpVtbl->GetBufferPointer(vsb),
                                                  vsb->lpVtbl->GetBufferSize(vsb), &lay))) {
            st_log("VSGPU Layout FAIL"); g_fail++; vsb->lpVtbl->Release(vsb); continue;
        }
        vsb->lpVtbl->Release(vsb);
        for (rep = 0; rep < 8u; rep++) {
            float vin[16][4], c[192][4], cc[192][4], s0[10] = { 0, 0, 0.5f, 1, 0.3f, 0.6f, 0.9f, 1, 0.25f, 0.75f };
            float vcb[(192 + 2) * 4], mvp[20];
            float xs[16 * 4], got[NRT][4];
            rqv_out_t o;
            ID3D11Buffer *b0, *b3, *vb0, *vb2;
            UINT st0 = 40, st2 = nv ? nv * 16u : 16u, off = 0;
            unsigned q;
            for (k = 0; k < 16u; k++) {
                vin[k][0] = frand(-1, 1); vin[k][1] = frand(-1, 1); vin[k][2] = frand(-1, 1); vin[k][3] = frand(-1, 1);
            }
            vin[0][3] = 1.0f;
            for (k = 0; k < 192u; k++) {
                c[k][0] = frand(-1, 1); c[k][1] = frand(-1, 1); c[k][2] = frand(0.1f, 2); c[k][3] = frand(0, 1);
            }
            memcpy(cc, c, sizeof c);
            rqv_run(&p, (const float (*)[4])vin, cc, &o);
            memset(vcb, 0, sizeof vcb);
            for (k = 0; k < nc; k++) { memcpy(&vcb[k * 4], c[cof[k]], 16); }
            vcb[nc * 4 + 0] = 1.0f; vcb[nc * 4 + 1] = 1.0f; vcb[nc * 4 + 2] = 1.0f; /* Nebel: Tabelle NONE */
            vcb[nc * 4 + 4] = 1.0f; vcb[nc * 4 + 5] = 1.0f; vcb[nc * 4 + 6] = 1.0f; /* oD0/oT0/oD1 */
            memset(mvp, 0, sizeof mvp);
            mvp[0] = mvp[5] = mvp[10] = mvp[15] = 1.0f;
            nv = 0;
            for (k = 0; k < 16u; k++) { if (p.vinmask & (1u << k)) { memcpy(&xs[nv * 4], vin[k], 16); nv++; } }
            if (!nv) { memset(xs, 0, 16); }
            b0 = mkbuf(D3D11_BIND_CONSTANT_BUFFER, mvp, sizeof mvp);
            b3 = mkbuf(D3D11_BIND_CONSTANT_BUFFER, vcb, (nc + 2u) * 16u);
            vb0 = mkbuf(D3D11_BIND_VERTEX_BUFFER, s0, sizeof s0);
            vb2 = mkbuf(D3D11_BIND_VERTEX_BUFFER, xs, nv ? nv * 16u : 16u);
            ID3D11DeviceContext_IASetInputLayout(g_c, lay);
            ID3D11DeviceContext_IASetVertexBuffers(g_c, 0, 1, &vb0, &st0, &off);
            ID3D11DeviceContext_IASetVertexBuffers(g_c, 2, 1, &vb2, &st2, &off);
            ID3D11DeviceContext_IASetPrimitiveTopology(g_c, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
            ID3D11DeviceContext_VSSetShader(g_c, vs, NULL, 0);
            ID3D11DeviceContext_VSSetConstantBuffers(g_c, 0, 1, &b0);
            ID3D11DeviceContext_VSSetConstantBuffers(g_c, 3, 1, &b3);
            ID3D11DeviceContext_PSSetShader(g_c, ps, NULL, 0);
            ID3D11DeviceContext_OMSetRenderTargets(g_c, NRT, g_rtv, NULL);
            setvp();
            {
                float z[4] = { -9, -9, -9, -9 };
                for (q = 0; q < NRT; q++) { ID3D11DeviceContext_ClearRenderTargetView(g_c, g_rtv[q], z); }
            }
            ID3D11DeviceContext_Draw(g_c, 1, 0);
            for (q = 0; q < NRT; q++) { readrt((int)q, got[q]); }
            {
                float wcol[4], wspec[4], wfog[4];
                for (q = 0; q < 4; q++) {
                    wcol[q] = clamp01(o.o[RQV_OD0][q]);
                    wspec[q] = clamp01(o.o[RQV_OD1][q]);
                }
                wfog[0] = clamp01(o.o[RQV_OFOG][0]); wfog[1] = wfog[2] = wfog[3] = 0;
                if (!near4(got[0], wcol, 2e-4f) || !near4(got[1], wspec, 2e-4f) ||
                    !near4(got[2], o.o[RQV_OT0], 2e-4f) || !near4(got[3], o.o[RQV_OT1], 2e-4f) ||
                    !near4(got[4], wfog, 2e-4f) || !near4(got[5], o.o[RQV_OT2], 2e-4f) ||
                    !near4(got[6], o.o[RQV_OT3], 2e-4f)) {
                    prog_ok = 0;
                    snprintf(line, sizeof line, "VSGPU vs=0x%X rep=%u FAIL oD0 gpu=(%g,%g,%g,%g) cpu=(%g,%g,%g,%g) oT1 gpu=(%g,%g,%g,%g) cpu=(%g,%g,%g,%g) fog %g/%g",
                             st_vs[t].handle, rep, got[0][0], got[0][1], got[0][2], got[0][3],
                             wcol[0], wcol[1], wcol[2], wcol[3], got[3][0], got[3][1], got[3][2], got[3][3],
                             o.o[RQV_OT1][0], o.o[RQV_OT1][1], o.o[RQV_OT1][2], o.o[RQV_OT1][3], got[4][0], wfog[0]);
                    st_log(line);
                }
            }
            ID3D11Buffer_Release(b0); ID3D11Buffer_Release(b3); ID3D11Buffer_Release(vb0); ID3D11Buffer_Release(vb2);
        }
        snprintf(line, sizeof line, "VSGPU vs=0x%X slots=%u vin=0x%X out=0x%X konst=%u %s",
                 st_vs[t].handle, st_vs[t].n, p.vinmask, p.outmask, nc, prog_ok ? "ok" : "FAIL");
        st_log(line);
        if (prog_ok) { ok++; } else { bad++; g_fail++; }
        ID3D11InputLayout_Release(lay);
        ID3D11VertexShader_Release(vs);
    }
    snprintf(line, sizeof line, "VSGPU: %u ok, %u FAIL", ok, bad);
    st_log(line);
    ID3D11PixelShader_Release(ps);
}


/* ---------- 2b: SHADE-PERF (W80) Roh-Variante: Decl-Formate + Expansion auf der GPU ---------- */
static const unsigned kRawFmts[] = { 0x42, 0x32, 0x22, 0x12, 0x72, 0x40, 0x41, 0x31, 0x21, 0x11,
                                     0x45, 0x35, 0x25, 0x15, 0x44, 0x34, 0x24, 0x14, 0x16, 0x02 };
/* CPU-Spiegel der Expansion (sb_im_submit): Ausgabe-Vertex id -> Quell-Index */
static unsigned raw_src(unsigned prim, unsigned id, unsigned n)
{
    unsigned t = id / 3u, k = id % 3u, q = id / 6u, j = id % 6u;
    static const unsigned m6[6] = { 0, 1, 2, 0, 2, 3 };
    switch (prim) {
    case 6: return t + k;
    case 7: case 10: return k == 0 ? 0 : t + k;
    case 8: return 4u * q + m6[j];
    case 9: return 2u * q + m6[j];
    case 3: return id >= n ? 0 : id;
    default: return id;
    }
}

static void test_vs_raw(void)
{
    ID3DBlob *psb = compile(kVsOutPS, "ps_4_0");
    ID3D11PixelShader *ps = NULL;
    unsigned t, ok = 0, bad = 0, ncase = 0;
    char line[320];
    if (!psb) { g_fail++; return; }
    ID3D11Device_CreatePixelShader(g_d, psb->lpVtbl->GetBufferPointer(psb), psb->lpVtbl->GetBufferSize(psb), NULL, &ps);
    psb->lpVtbl->Release(psb);
    for (t = 0; t < sizeof st_vs / sizeof st_vs[0]; t++) {
        rqv_prog_t p;
        rqv_raw_t raw;
        static char src[65536];
        unsigned char cof[RQV_NCONST];
        unsigned nc = 0, k, st[16], of[16], fm[16], o = 0, stride, nf = 0, rep;
        ID3DBlob *vsb;
        ID3D11VertexShader *vs = NULL;
        ID3D11InputLayout *lay = NULL;
        D3D11_INPUT_ELEMENT_DESC el[3];
        int prog_ok = 1;
        static unsigned char vdata[4096];
        float cur[16][4];
        if (!rqv_decode(st_vs[t].w, st_vs[t].n, &p) || !p.vinmask) { continue; }
        for (k = 0; k < 16u; k++) {
            st[k] = 0; of[k] = 0; fm[k] = 0x02;
            cur[k][0] = frand(-1, 1); cur[k][1] = frand(-1, 1); cur[k][2] = frand(-1, 1); cur[k][3] = frand(-1, 1);
            if (p.vinmask & (1u << k)) {
                fm[k] = kRawFmts[(t + nf++) % (sizeof kRawFmts / sizeof kRawFmts[0])];
                of[k] = o;
                o += rqv_fmt_size(fm[k]) + (k & 1u); /* auch unausgerichtete Versaetze */
            }
        }
        stride = o + 3u;
        if (!rqv_raw_build(st, of, fm, p.vinmask, &raw) || raw.need > stride) { st_log("VSRAW build FAIL"); g_fail++; continue; }
        if (!rqv_hlsl_ex(&p, 0, &raw, src, sizeof src, cof, &nc)) { st_log("VSRAW HLSL zu lang"); g_fail++; continue; }
        vsb = compile(src, "vs_4_0");
        if (!vsb) { g_fail++; continue; }
        ID3D11Device_CreateVertexShader(g_d, vsb->lpVtbl->GetBufferPointer(vsb), vsb->lpVtbl->GetBufferSize(vsb), NULL, &vs);
        memset(el, 0, sizeof el);
        el[0].SemanticName = "POSITION"; el[0].Format = DXGI_FORMAT_R32G32B32A32_FLOAT; el[0].AlignedByteOffset = 0;
        el[1].SemanticName = "COLOR"; el[1].Format = DXGI_FORMAT_R32G32B32A32_FLOAT; el[1].AlignedByteOffset = 16;
        el[2].SemanticName = "TEXCOORD"; el[2].Format = DXGI_FORMAT_R32G32_FLOAT; el[2].AlignedByteOffset = 32;
        if (FAILED(ID3D11Device_CreateInputLayout(g_d, el, 3, vsb->lpVtbl->GetBufferPointer(vsb),
                                                  vsb->lpVtbl->GetBufferSize(vsb), &lay))) {
            st_log("VSRAW Layout FAIL"); g_fail++; vsb->lpVtbl->Release(vsb); continue;
        }
        vsb->lpVtbl->Release(vsb);
        /* 8 Quell-Vertices: Float-Formate mit Zufallszahlen, sonst Zufallsbytes */
        for (k = 0; k < sizeof vdata; k++) { vdata[k] = (unsigned char)(frand(0, 255.99f)); }
        for (rep = 0; rep < 8u; rep++) {
            unsigned r2;
            for (r2 = 0; r2 < 16u; r2++) {
                unsigned f = fm[r2], q, nn = 0;
                if (!(p.vinmask & (1u << r2))) { continue; }
                if (f == 0x12 || f == 0x22 || f == 0x32 || f == 0x42) { nn = f >> 4; }
                if (f == 0x72) { nn = 3; }
                for (q = 0; q < nn; q++) { float v = frand(-1, 1); memcpy(vdata + 8 + rep * stride + of[r2] + 4 * q, &v, 4); }
            }
        }
        for (rep = 0; rep < 20u; rep++) {
            static const unsigned prims[6] = { 5, 6, 7, 8, 9, 3 };
            static const unsigned ibprims[4] = { 6, 7, 8, 9 };
            /* W264 DRAW-OPT2: rep 12..19 = DrawIndexed ueber das Strip/Fan/Quad-Muster (Index k = Quell-Vertex
             * des expandierten Vertex k), rq_raw.z = 5 -> SV_VertexID = Index; ab rep 16 mit Indexliste */
            unsigned ibm = (rep >= 12u);
            unsigned prim = ibm ? ibprims[rep % 4u] : prims[rep % 6u], n = 8, indexed = ibm ? (rep >= 16u) : (rep >= 6u), id, si, vi, q;
            unsigned idx[16];
            float vin[16][4], c[192][4], cc[192][4], vcb[(192 + 4 + 16) * 4], mvp[20], got[NRT][4];
            float s0[64 * 10];
            unsigned *vu;
            rqv_out_t out;
            ID3D11Buffer *b0, *b3, *vb0, *rb;
            ID3D11ShaderResourceView *srv = NULL;
            D3D11_SHADER_RESOURCE_VIEW_DESC vd;
            UINT st0 = 40, off = 0;
            static unsigned char rbuf[8192];
            if (prim == 8u) { n = 8; } /* 2 Quads */
            id = (rep * 7u + 5u) % (prim == 5u ? n : (prim == 3u ? n + 1u : 6u));
            for (q = 0; q < 16u; q++) { idx[q] = (q * 5u + 3u) % 8u; }
            si = raw_src(prim, id, n);
            vi = indexed ? idx[si] : si;
            memset(vin, 0, sizeof vin);
            for (q = 0; q < 16u; q++) {
                if (p.vinmask & (1u << q)) { rqv_vfetch(fm[q], vdata + 8 + vi * stride + of[q], cur[q], vin[q]); }
            }
            for (q = 0; q < 192u; q++) {
                c[q][0] = frand(-1, 1); c[q][1] = frand(-1, 1); c[q][2] = frand(0.1f, 2); c[q][3] = frand(0, 1);
            }
            memcpy(cc, c, sizeof c);
            rqv_run(&p, (const float (*)[4])vin, cc, &out);
            memset(vcb, 0, sizeof vcb);
            for (q = 0; q < nc; q++) { memcpy(&vcb[q * 4], c[cof[q]], 16); }
            vcb[nc * 4 + 0] = 1.0f; vcb[nc * 4 + 1] = 1.0f; vcb[nc * 4 + 2] = 1.0f;
            vcb[nc * 4 + 4] = 1.0f; vcb[nc * 4 + 5] = 1.0f; vcb[nc * 4 + 6] = 1.0f;
            vu = (unsigned *)&vcb[(nc + 2) * 4];
            vu[0] = 8; vu[1] = stride; vu[2] = ibm ? 5u : prim; vu[3] = n;
            vu[4] = indexed ? 1024u : 0xFFFFFFFFu;
            for (q = 0; q < 16u; q++) {
                if ((p.vinmask & (1u << q)) && raw.fmt[q] == 0) { memcpy(&vcb[(nc + 4 + raw.inl[q]) * 4], cur[q], 16); }
            }
            memset(mvp, 0, sizeof mvp);
            mvp[0] = mvp[5] = mvp[10] = mvp[15] = 1.0f;
            for (q = 0; q < 64u; q++) {
                float z[10] = { 0, 0, 0.5f, 1, 0.3f, 0.6f, 0.9f, 1, 0.25f, 0.75f };
                memcpy(&s0[q * 10], z, sizeof z);
            }
            memcpy(rbuf, vdata, sizeof vdata);
            memcpy(rbuf + 4096, idx, sizeof idx);
            b0 = mkbuf(D3D11_BIND_CONSTANT_BUFFER, mvp, sizeof mvp);
            b3 = mkbuf(D3D11_BIND_CONSTANT_BUFFER, vcb, (nc + 4u + (raw.ninl ? raw.ninl : 1u)) * 16u);
            vb0 = mkbuf(D3D11_BIND_VERTEX_BUFFER, s0, sizeof s0);
            rb = mkbuf(D3D11_BIND_SHADER_RESOURCE, rbuf, sizeof rbuf);
            memset(&vd, 0, sizeof vd);
            vd.Format = DXGI_FORMAT_R32_UINT; vd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
            vd.Buffer.FirstElement = 0; vd.Buffer.NumElements = sizeof rbuf / 4u;
            ID3D11Device_CreateShaderResourceView(g_d, (ID3D11Resource *)rb, &vd, &srv);
            ID3D11DeviceContext_IASetInputLayout(g_c, lay);
            ID3D11DeviceContext_IASetVertexBuffers(g_c, 0, 1, &vb0, &st0, &off);
            ID3D11DeviceContext_IASetPrimitiveTopology(g_c, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
            ID3D11DeviceContext_VSSetShader(g_c, vs, NULL, 0);
            ID3D11DeviceContext_VSSetConstantBuffers(g_c, 0, 1, &b0);
            ID3D11DeviceContext_VSSetConstantBuffers(g_c, 3, 1, &b3);
            ID3D11DeviceContext_VSSetShaderResources(g_c, 0, 1, &srv);
            ID3D11DeviceContext_PSSetShader(g_c, ps, NULL, 0);
            ID3D11DeviceContext_OMSetRenderTargets(g_c, NRT, g_rtv, NULL);
            setvp();
            {
                float z[4] = { -9, -9, -9, -9 };
                for (q = 0; q < NRT; q++) { ID3D11DeviceContext_ClearRenderTargetView(g_c, g_rtv[q], z); }
            }
            if (ibm) { /* W264: letzter Punkt = Index id = Quell-Vertex si */
                unsigned ibd[16];
                ID3D11Buffer *ib;
                for (q = 0; q < 16u; q++) { ibd[q] = raw_src(prim, q, n); }
                ib = mkbuf(D3D11_BIND_INDEX_BUFFER, ibd, sizeof ibd);
                ID3D11DeviceContext_IASetIndexBuffer(g_c, ib, DXGI_FORMAT_R32_UINT, 0);
                ID3D11DeviceContext_DrawIndexed(g_c, id + 1u, 0, 0);
                ID3D11DeviceContext_IASetIndexBuffer(g_c, NULL, DXGI_FORMAT_R32_UINT, 0);
                ID3D11Buffer_Release(ib);
            } else
            ID3D11DeviceContext_Draw(g_c, id + 1u, 0); /* letzter Punkt (vid = id) gewinnt */
            for (q = 0; q < NRT; q++) { readrt((int)q, got[q]); }
            {
                float wcol[4], wspec[4], wfog[4];
                for (q = 0; q < 4; q++) { wcol[q] = clamp01(out.o[RQV_OD0][q]); wspec[q] = clamp01(out.o[RQV_OD1][q]); }
                wfog[0] = clamp01(out.o[RQV_OFOG][0]); wfog[1] = wfog[2] = wfog[3] = 0;
                if (!near4(got[0], wcol, 2e-4f) || !near4(got[1], wspec, 2e-4f) ||
                    !near4(got[2], out.o[RQV_OT0], 2e-4f) || !near4(got[3], out.o[RQV_OT1], 2e-4f) ||
                    !near4(got[4], wfog, 2e-4f) || !near4(got[5], out.o[RQV_OT2], 2e-4f) ||
                    !near4(got[6], out.o[RQV_OT3], 2e-4f)) {
                    prog_ok = 0;
                    snprintf(line, sizeof line, "VSRAW%s vs=0x%X prim=%u id=%u idx=%u FAIL oD0 gpu=(%g,%g,%g,%g) cpu=(%g,%g,%g,%g) oT0 gpu=(%g,%g,%g,%g) cpu=(%g,%g,%g,%g)",
                             ibm ? "-IB" : "", st_vs[t].handle, prim, id, indexed, got[0][0], got[0][1], got[0][2], got[0][3],
                             wcol[0], wcol[1], wcol[2], wcol[3], got[2][0], got[2][1], got[2][2], got[2][3],
                             out.o[RQV_OT0][0], out.o[RQV_OT0][1], out.o[RQV_OT0][2], out.o[RQV_OT0][3]);
                    st_log(line);
                }
            }
            ncase++;
            ID3D11ShaderResourceView_Release(srv);
            ID3D11Buffer_Release(b0); ID3D11Buffer_Release(b3); ID3D11Buffer_Release(vb0); ID3D11Buffer_Release(rb);
        }
        {
            char fb[200];
            int fo = 0;
            for (k = 0; k < 16u && fo >= 0 && fo < 180; k++) {
                if (p.vinmask & (1u << k)) { fo += snprintf(fb + fo, sizeof fb - (size_t)fo, "v%u=%02X@%u ", k, raw.fmt[k], raw.off[k]); }
            }
            snprintf(line, sizeof line, "VSRAW vs=0x%X stride=%u %s%s", st_vs[t].handle, stride, fb, prog_ok ? "ok" : "FAIL");
        }
        st_log(line);
        if (prog_ok) { ok++; } else { bad++; g_fail++; }
        ID3D11InputLayout_Release(lay);
        ID3D11VertexShader_Release(vs);
    }
    snprintf(line, sizeof line, "VSRAW: %u ok, %u FAIL (%u Faelle: Formate, Expansion LIST/STRIP/FAN/QUADS/QUADSTRIP/LINELOOP, mit/ohne Index, W264 DrawIndexed-Muster)", ok, bad, ncase);
    st_log(line);
    ID3D11PixelShader_Release(ps);
}

/* ---------- 3: Combiner ---------- */
static const char *kPsVS =
    "cbuffer K : register(b5) { float4 kcol, kspec, kt0, kt1, kt2, kt3, kfog; };\n"
    "struct VSOUT { float4 pos : SV_Position; float4 col : COLOR0; float2 uv : TEXCOORD0;\n"
    "  float4 spec : COLOR1; float4 t0 : TEXCOORD1; float4 t1 : TEXCOORD2;\n"
    "  float4 t2 : TEXCOORD3; float4 t3 : TEXCOORD4; float fog : TEXCOORD5; };\n"
    "VSOUT main(float4 p : POSITION0) { VSOUT o; o.pos = p; o.col = kcol; o.uv = kt0.xy; o.spec = kspec;\n"
    "  o.t0 = kt0; o.t1 = kt1; o.t2 = kt2; o.t3 = kt3; o.fog = kfog.x; return o; }\n";

static ID3D11ShaderResourceView *mktex(const float c[4])
{
    D3D11_TEXTURE2D_DESC td;
    D3D11_SUBRESOURCE_DATA sd;
    ID3D11Texture2D *t = NULL;
    ID3D11ShaderResourceView *v = NULL;
    memset(&td, 0, sizeof td);
    td.Width = 1; td.Height = 1; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    sd.pSysMem = c; sd.SysMemPitch = 16; sd.SysMemSlicePitch = 0;
    ID3D11Device_CreateTexture2D(g_d, &td, &sd, &t);
    if (t) { ID3D11Device_CreateShaderResourceView(g_d, (ID3D11Resource *)t, NULL, &v); ID3D11Texture2D_Release(t); }
    return v;
}

typedef struct {
    const char *name;
    unsigned d[60];
    float col[4], spec[4], tex[4][4], fog;
    float pc0[8][4], pc1[8][4], fc0[4], fc1[4], fogc[4];
    float want[4];
} pstest_t;

static void run_ps(const pstest_t *t)
{
    static char src[65536];
    rqp_info_t info;
    ID3DBlob *vsb, *psb;
    ID3D11VertexShader *vs = NULL;
    ID3D11PixelShader *ps = NULL;
    ID3D11InputLayout *lay = NULL;
    D3D11_INPUT_ELEMENT_DESC el;
    float kb[7 * 4], pcb[(8 + 8 + 3 + 4 + 1 + 4) * 4] /* W121: + sfx0..sfx3 (0 = Original) */, got[4];
    float pos[4] = { 0, 0, 0.5f, 1 };
    ID3D11Buffer *bk, *bp, *vb;
    ID3D11ShaderResourceView *srv[4];
    ID3D11SamplerState *smp = NULL;
    D3D11_SAMPLER_DESC sd;
    UINT st = 16, off = 0;
    unsigned k;
    char line[300];
    if (!rqp_hlsl(t->d, 0xF, src, sizeof src, &info)) {
        snprintf(line, sizeof line, "PS  %-30s FAIL (Uebersetzung, unsupported=%d)", t->name, info.unsupported);
        st_log(line); g_fail++; return;
    }
    vsb = compile(kPsVS, "vs_4_0");
    psb = compile(src, "ps_4_0");
    if (!vsb || !psb) { g_fail++; printf("%s\n", src); return; }
    ID3D11Device_CreateVertexShader(g_d, vsb->lpVtbl->GetBufferPointer(vsb), vsb->lpVtbl->GetBufferSize(vsb), NULL, &vs);
    ID3D11Device_CreatePixelShader(g_d, psb->lpVtbl->GetBufferPointer(psb), psb->lpVtbl->GetBufferSize(psb), NULL, &ps);
    memset(&el, 0, sizeof el);
    el.SemanticName = "POSITION"; el.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    ID3D11Device_CreateInputLayout(g_d, &el, 1, vsb->lpVtbl->GetBufferPointer(vsb), vsb->lpVtbl->GetBufferSize(vsb), &lay);
    vsb->lpVtbl->Release(vsb); psb->lpVtbl->Release(psb);
    memcpy(&kb[0], t->col, 16); memcpy(&kb[4], t->spec, 16);
    for (k = 0; k < 4; k++) { kb[8 + k * 4 + 0] = 0.5f; kb[8 + k * 4 + 1] = 0.5f; kb[8 + k * 4 + 2] = 0; kb[8 + k * 4 + 3] = 1; }
    kb[24] = t->fog; kb[25] = kb[26] = kb[27] = 0;
    memset(pcb, 0, sizeof pcb);
    memcpy(&pcb[0], t->pc0, sizeof t->pc0); memcpy(&pcb[32], t->pc1, sizeof t->pc1);
    memcpy(&pcb[64], t->fc0, 16); memcpy(&pcb[68], t->fc1, 16); memcpy(&pcb[72], t->fogc, 16);
    for (k = 0; k < 4; k++) { pcb[76 + k * 4] = 1; pcb[76 + k * 4 + 1] = 1; pcb[76 + k * 4 + 2] = 1; }
    bk = mkbuf(D3D11_BIND_CONSTANT_BUFFER, kb, sizeof kb);
    bp = mkbuf(D3D11_BIND_CONSTANT_BUFFER, pcb, sizeof pcb);
    vb = mkbuf(D3D11_BIND_VERTEX_BUFFER, pos, sizeof pos);
    for (k = 0; k < 4; k++) { srv[k] = mktex(t->tex[k]); }
    memset(&sd, 0, sizeof sd);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    ID3D11Device_CreateSamplerState(g_d, &sd, &smp);
    {
        ID3D11SamplerState *sm4[4] = { smp, smp, smp, smp };
        ID3D11DeviceContext_PSSetSamplers(g_c, 0, 4, sm4);
    }
    ID3D11DeviceContext_IASetInputLayout(g_c, lay);
    ID3D11DeviceContext_IASetVertexBuffers(g_c, 0, 1, &vb, &st, &off);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_c, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    ID3D11DeviceContext_VSSetShader(g_c, vs, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(g_c, 5, 1, &bk);
    ID3D11DeviceContext_PSSetShader(g_c, ps, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g_c, 4, 1, &bp);
    ID3D11DeviceContext_PSSetShaderResources(g_c, 0, 4, srv);
    ID3D11DeviceContext_OMSetRenderTargets(g_c, 1, &g_rtv[0], NULL);
    setvp();
    {
        float z[4] = { -9, -9, -9, -9 };
        ID3D11DeviceContext_ClearRenderTargetView(g_c, g_rtv[0], z);
    }
    ID3D11DeviceContext_Draw(g_c, 1, 0);
    readrt(0, got);
    {
        int ok = near4(got, t->want, 1e-4f);
        snprintf(line, sizeof line, "PS  %-30s %s got=(%.4f,%.4f,%.4f,%.4f) want=(%.4f,%.4f,%.4f,%.4f)",
                 t->name, ok ? "ok  " : "FAIL", got[0], got[1], got[2], got[3],
                 t->want[0], t->want[1], t->want[2], t->want[3]);
        st_log(line);
        if (!ok) { g_fail++; }
    }
    for (k = 0; k < 4; k++) { if (srv[k]) { ID3D11ShaderResourceView_Release(srv[k]); } }
    ID3D11SamplerState_Release(smp);
    ID3D11Buffer_Release(bk); ID3D11Buffer_Release(bp); ID3D11Buffer_Release(vb);
    ID3D11InputLayout_Release(lay); ID3D11VertexShader_Release(vs); ID3D11PixelShader_Release(ps);
}

static const unsigned *find_ps(unsigned h)
{
    unsigned i;
    for (i = 0; i < sizeof st_ps / sizeof st_ps[0]; i++) { if (st_ps[i].handle == h) { return st_ps[i].d; } }
    return NULL;
}

static void test_ps(void)
{
    static pstest_t t;
    unsigned i, nok = 0;
    char line[200];
    static char src[65536];
    /* alle Spiel-PS: Uebersetzung + Kompilieren */
    for (i = 0; i < sizeof st_ps / sizeof st_ps[0]; i++) {
        rqp_info_t info;
        ID3DBlob *b;
        int ok = rqp_hlsl(st_ps[i].d, 0xF, src, sizeof src, &info);
        b = ok ? compile(src, "ps_4_0") : NULL;
        snprintf(line, sizeof line, "PSC ps=0x%X stufen=%u texmodes=%u/%u/%u/%u final=%s nebel=%d %s",
                 st_ps[i].handle, info.nstages, info.texmode[0], info.texmode[1], info.texmode[2],
                 info.texmode[3], info.final_default ? "R0" : "ABCD", info.uses_fog, b ? "ok" : "FAIL");
        st_log(line);
        if (b) { b->lpVtbl->Release(b); nok++; } else { g_fail++; }
    }
    /* 3a: Modulate (PS 0xAB80510): V0*T0 */
    memset(&t, 0, sizeof t);
    t.name = "Modulate AB80510";
    memcpy(t.d, find_ps(0xAB80510), sizeof t.d);
    t.col[0] = 0.5f; t.col[1] = 0.25f; t.col[2] = 1.0f; t.col[3] = 0.8f;
    t.tex[0][0] = 0.5f; t.tex[0][1] = 1.0f; t.tex[0][2] = 0.2f; t.tex[0][3] = 0.5f;
    t.want[0] = 0.25f; t.want[1] = 0.25f; t.want[2] = 0.2f; t.want[3] = 0.4f;
    run_ps(&t);
    /* 3b: Licht-PS AB7F850: R1 = V0*T1 + C0; R0 = 2*(R1*T0); out = FOG.a*R0 +
     * (1-FOG.a)*FOG.rgb + V1, a = FOG.a */
    memset(&t, 0, sizeof t);
    t.name = "Licht AB7F850 (Nebel+V1)";
    memcpy(t.d, find_ps(0xAB7F850), sizeof t.d);
    t.col[0] = 0.6f; t.col[1] = 0.4f; t.col[2] = 0.2f; t.col[3] = 1.0f;
    t.tex[0][0] = 0.5f; t.tex[0][1] = 0.5f; t.tex[0][2] = 1.0f; t.tex[0][3] = 1.0f;
    t.tex[1][0] = 0.5f; t.tex[1][1] = 1.0f; t.tex[1][2] = 0.25f; t.tex[1][3] = 0.5f;
    t.pc0[0][0] = t.pc0[0][1] = t.pc0[0][2] = 0.1f; t.pc0[0][3] = 0.0f;
    t.fog = 0.75f; t.fogc[0] = 0.2f; t.fogc[1] = 0.3f; t.fogc[2] = 0.4f;
    t.spec[0] = 0.05f; t.spec[1] = 0.1f;
    t.want[0] = 0.4f; t.want[1] = 0.55f; t.want[2] = 0.325f; t.want[3] = 0.75f;
    run_ps(&t);
    /* 3c: Cockpit-PS AB81B60: R1 = V0 + C0; R0 = R1*T0; Nebel + V1 */
    memset(&t, 0, sizeof t);
    t.name = "Cockpit AB81B60";
    memcpy(t.d, find_ps(0xAB81B60), sizeof t.d);
    t.col[0] = 0.3f; t.col[1] = 0.5f; t.col[2] = 0.7f; t.col[3] = 0.9f;
    t.pc0[0][0] = 0.1f; t.pc0[0][1] = 0.2f; t.pc0[0][2] = 0.3f; t.pc0[0][3] = 0.1f;
    t.tex[0][0] = 1.0f; t.tex[0][1] = 0.5f; t.tex[0][2] = 0.5f; t.tex[0][3] = 0.5f;
    t.fog = 1.0f; t.spec[2] = 0.2f;
    t.want[0] = 0.4f; t.want[1] = 0.35f; t.want[2] = 0.7f; t.want[3] = 0.5f;
    run_ps(&t);
    /* 3d: konstruiert: Stufe 0 Dot (expand) + SHR1 -> R1, Alpha-Summe -> R0.a;
     * Stufe 1 MUX (R0.a >= 0.5 -> CD = C1); Final 1*R0 + R1, a = R0.a */
    memset(&t, 0, sizeof t);
    t.name = "Dot/Mux/SHR1/Final-Summe";
    t.d[0] = 0xD830D430u; t.d[26] = 0x00000C00u;
    t.d[34] = 0x48410000u; t.d[45] = 0x000320D0u;
    t.d[35] = 0xC420C220u; t.d[46] = 0x00004C00u;
    t.d[8] = 0x200C000Du; t.d[9] = 0x00001C00u;
    t.d[53] = 0x00011102u; t.d[54] = 1u;
    t.pc0[0][0] = 1.0f; t.pc0[0][1] = 0.5f; t.pc0[0][2] = 1.0f;
    t.pc1[1][0] = 0.1f; t.pc1[1][1] = 0.2f; t.pc1[1][2] = 0.3f;
    t.tex[0][0] = 1.0f; t.tex[0][1] = 0.5f; t.tex[0][2] = 0.75f; t.tex[0][3] = 0.6f;
    t.col[0] = 0.9f; t.col[1] = 0.8f; t.col[2] = 0.7f; t.col[3] = 0.3f;
    t.want[0] = 0.85f; t.want[1] = 0.95f; t.want[2] = 1.0f; t.want[3] = 0.9f;
    run_ps(&t);
    /* 3e: wie 3d, aber R0.a = 0.1 + 0.3 < 0.5 -> MUX nimmt AB = V0 */
    t.name = "Mux AB-Zweig";
    t.tex[0][3] = 0.1f;
    t.want[0] = 1.0f; t.want[1] = 1.0f; t.want[2] = 1.0f; t.want[3] = 0.4f;
    t.d[8] = 0x200C0000u; /* Final ohne R1: out = R0 = V0 */
    t.want[0] = 0.9f; t.want[1] = 0.8f; t.want[2] = 0.7f;
    run_ps(&t);
    /* 3f: Final mit EF_PROD/V1R0_SUM + Komplement: A=1, B=PROD(E=V0,F=T0),
     * C=0, D=SUM(1-V1 + R0, geklemmt) ; R0 = (0,0,0,T0.a) (keine Stufe schreibt)
     * -> out = V0*T0 + sat(1-V1 + 0) */
    memset(&t, 0, sizeof t);
    t.name = "Final PROD/SUM/Komplement";
    t.d[53] = 0x00010101u; t.d[54] = 1u;
    t.d[8] = 0x200F000Eu; t.d[9] = 0x0408DCC0u; /* E=V0 F=T0 G=R0.a, CLAMP+COMPL_V1 */
    t.col[0] = 0.5f; t.col[1] = 0.5f; t.col[2] = 0.5f; t.col[3] = 1.0f;
    t.tex[0][0] = 0.2f; t.tex[0][1] = 0.4f; t.tex[0][2] = 0.6f; t.tex[0][3] = 0.7f;
    t.spec[0] = 0.9f; t.spec[1] = 0.5f; t.spec[2] = 0.0f;
    t.want[0] = 0.1f + 0.1f; t.want[1] = 0.2f + 0.5f; t.want[2] = 1.0f; t.want[3] = 0.7f;
    run_ps(&t);
    snprintf(line, sizeof line, "PSC: %u von %u Spiel-PS kompiliert", nok, (unsigned)(sizeof st_ps / sizeof st_ps[0]));
    st_log(line);
}

/* W209: independent geometry oracle: a decal at the same metric depth
 * must remain aligned with its mesh, and pass LESS_EQUAL with the live bias.
 * Reprojecting a previously recorded mesh must match direct projection. */
static void test_cpersp(void)
{
    const float al = 100.0f / 99.9f, be = -0.1f * al;
    const float distances[] = { 0.0f, -1.5f, -3.0f };
    unsigned old, now, j;
    int fail = 0;
    for (old = 0; old < 3; old++) {
        for (now = 0; now < 3; now++) {
            float base[16] = {0}, direct[16], replay[16];
            float d0 = distances[old], d1 = distances[now];
            float k0 = (0.75f - d0) / 0.75f, k1 = (0.75f - d1) / 0.75f;
            float p[4] = {0.3f, -0.2f, al * 0.7f + be, 0.7f};
            float flat[4] = {0.3f, 0.2f, 0.034f, 1.0f}, copy[4];
            float w = 0.7f - d1, x, y, z;
            base[0] = base[5] = 1.0f; base[10] = al;
            base[11] = 1.0f; base[14] = be;
            memcpy(direct, base, sizeof base); memcpy(replay, base, sizeof base);
            cp_mvp_redo(direct, 0.0f, 1.0f, d1, k1, NULL, NULL);
            cp_mvp_redo(replay, 0.0f, 1.0f, d0, k0, NULL, NULL);
            cp_mvp_redo(replay, d0, k0, d1, k1, NULL, NULL);
            for (j = 0; j < 16; j++) { if (fabsf(direct[j] - replay[j]) > 2e-5f) { fail++; } }
            cp_p2_apply(p, 4, 1, d1, k1, al, be, 0.1f);
            x = 0.3f * direct[0] / w;
            y = -0.2f * direct[5] / w;
            z = (0.7f * direct[10] + direct[14]) / w;
            if (fabsf(p[0] / p[3] - x) > 1e-6f || fabsf(p[1] / p[3] - y) > 1e-6f ||
                fabsf(z - p[2] / p[3] - (d1 ? 2e-5f : 0.0f)) > 1e-6f) { fail++; }
            memcpy(copy, flat, sizeof flat);
            cp_p2_apply(flat, 4, 1, d1, k1, al, be, 0.1f);
            if (memcmp(copy, flat, sizeof flat)) { fail++; }
            /* The old near plane remains at z=0 even after moving back. */
            if (fabsf(0.1f * direct[10] + direct[14]) > 2e-6f) { fail++; }
        }
    }
    printf("CPERSP: 9 camera pairs, alignment/depth/near/flat: %d Fehler\n", fail);
    g_fail += fail;
}

/* W288 PACK-ZERO-TEX: Null-Texturen bekommen keinen HD-Ersatz.
 * Prueft den Client-Code aus sb_texhash.h (Hash, Null-Pruefung, Tor):
 * (a) die beiden W262-Pack-Hashes sind genau genullte LIN_A8R8G8B8 256x256/64x64,
 * (b) Nachbildung von sb_rem_upload mit einem Schein-Pack, das den Null-Hash und
 *     den Hash derselben Textur mit Daten enthaelt: Null -> kein Ersatz, mit
 *     Daten -> Ersatz, hd_zero_skip=0 -> alter Weg (Null wird ersetzt),
 * (c) Pitch-Polster zaehlt nicht, ein einzelnes Byte am Ende zaehlt,
 *     DXT1/ent-swizzelt ebenso. */
static int tz_replaced(int zero_skip, int kind, unsigned code, unsigned w, unsigned h,
                       const unsigned char *pix, unsigned pitch,
                       const unsigned long long *pack, int npack)
{
    int ok = 0, i;
    unsigned long long hv = tex_content_hash(kind, code, w, h, pix, pitch, &ok);
    int zero = zero_skip ? tex_mip0_zero(kind, code, w, h, pix, pitch) : 0;
    if (!ok || !tex_hd_gate(zero_skip, 0, zero)) { return 0; }
    for (i = 0; i < npack; i++) { if (pack[i] == hv) { return 1; } }
    return 0;
}

static void test_texzero(void)
{
    static unsigned char buf[256 * 4 * 256 + 64 * 256];
    unsigned long long pack[4];
    int ok = 0, fail = 0, n = 0;
    unsigned pitch;
    /* (a) W262-Fund: Hash genullten Speichers */
    memset(buf, 0, sizeof buf);
    n++; if (tex_content_hash(2, 0x12u, 256, 256, buf, 1024, &ok) != 0x3c2dbd7a7c6c2a55ull || !ok) { fail++; }
    n++; if (tex_content_hash(2, 0x12u, 64, 64, buf, 256, &ok) != 0x338471d56d184e05ull || !ok) { fail++; }
    n++; if (!tex_mip0_zero(2, 0x12u, 256, 256, buf, 1024)) { fail++; }
    /* (b) Schein-Pack: W262-Null-Eintraege + dieselbe 256x256 mit Daten */
    pack[0] = 0x3c2dbd7a7c6c2a55ull;
    pack[1] = 0x338471d56d184e05ull;
    buf[1024 * 100 + 37] = 0x80;
    pack[2] = tex_content_hash(2, 0x12u, 256, 256, buf, 1024, &ok);
    pack[3] = 0;
    memset(buf, 0, sizeof buf);
    n++; if (tz_replaced(1, 2, 0x12u, 256, 256, buf, 1024, pack, 3)) { fail++; }      /* Null: kein Ersatz */
    n++; if (tz_replaced(1, 2, 0x12u, 64, 64, buf, 256, pack, 3)) { fail++; }
    n++; if (!tz_replaced(0, 2, 0x12u, 256, 256, buf, 1024, pack, 3)) { fail++; }     /* alt: Null ersetzt */
    buf[1024 * 100 + 37] = 0x80;                                                       /* Daten kommen an */
    n++; if (!tz_replaced(1, 2, 0x12u, 256, 256, buf, 1024, pack, 3)) { fail++; }     /* neuer Hash: Ersatz */
    n++; if (tex_mip0_zero(2, 0x12u, 256, 256, buf, 1024)) { fail++; }
    /* (c) Pitch-Polster ausserhalb des gehashten Bereichs */
    memset(buf, 0, sizeof buf);
    pitch = 64 * 4 + 64;
    {
        unsigned y;
        for (y = 0; y < 64; y++) { memset(buf + (size_t)y * pitch + 64 * 4, 0xAB, 64); }
    }
    n++; if (!tex_mip0_zero(2, 0x12u, 64, 64, buf, pitch)) { fail++; }
    n++; if (tex_content_hash(2, 0x12u, 64, 64, buf, pitch, &ok) != 0x338471d56d184e05ull) { fail++; }
    buf[63 * pitch + 64 * 4 - 1] = 1; /* letztes gehashtes Byte */
    n++; if (tex_mip0_zero(2, 0x12u, 64, 64, buf, pitch)) { fail++; }
    /* DXT1 64x64 (16 Zeilen a 128 B) und ent-swizzelt 32 Bit 16x16 */
    memset(buf, 0, sizeof buf);
    n++; if (!tex_mip0_zero(1, 0x0Cu, 64, 64, buf, 128)) { fail++; }
    n++; if (tex_content_hash(1, 0x0Cu, 64, 64, buf, 128, &ok) != 0x8268e1d073b9b31bull) { fail++; }
    n++; if (!tex_mip0_zero(3, 0x06u, 16, 16, buf, 64)) { fail++; }
    buf[15 * 128 + 127] = 0x10;
    n++; if (tex_mip0_zero(1, 0x0Cu, 64, 64, buf, 128)) { fail++; }
    /* Tor: per CPU beschrieben nie, leerer Bereich nie "null" */
    n++; if (tex_hd_gate(1, 1, 0) || tex_hd_gate(0, 1, 0) || !tex_hd_gate(1, 0, 0) || !tex_hd_gate(0, 0, 1)) { fail++; }
    n++; if (tex_mip0_zero(2, 0x12u, 0, 0, buf, 0) || tex_mip0_zero(2, 0x12u, 4, 4, NULL, 16)) { fail++; }
    printf("TEXZERO (W288): %d Faelle (Null-Hash W262, Schein-Pack, Polster, DXT1/swz, Tor): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W556 LOC-TEXPACK-2: Atlas-Kacheln (sb_atlas.h, Client-Code). Kachel-Hash gleich dem Hash einer eigenstaendigen
 * Textur mit denselben Bloecken; Zusammensetzen der Kachel-DDS (Kennbytes je Kachel/Stufe/Block) an die richtige
 * Stelle je Mip-Stufe; uneinheitliche bzw. abgeschnittene Kacheln -> kein Atlas. Klein: Kachelkante 8, Ersatz 2x. */
static unsigned char *atl_mk_dds(unsigned e, unsigned mips, unsigned fourcc, unsigned bc, unsigned tile, size_t *n)
{
    size_t total = 128, off = 128;
    unsigned lv, r, c, v;
    unsigned char *d;
    for (lv = 0; lv < mips; lv++) { unsigned b = ((e >> lv) + 3u) / 4u; total += (size_t)b * b * bc; }
    d = (unsigned char *)calloc(1, total);
    if (!d) { *n = 0; return NULL; }
    v = 0x20534444u; memcpy(d, &v, 4);
    v = 124u; memcpy(d + 4, &v, 4);
    v = 0x1007u | 0x20000u; memcpy(d + 8, &v, 4);
    memcpy(d + 12, &e, 4);
    memcpy(d + 16, &e, 4);
    memcpy(d + 28, &mips, 4);
    v = 32u; memcpy(d + 76, &v, 4);
    v = 4u; memcpy(d + 80, &v, 4);
    memcpy(d + 84, &fourcc, 4);
    for (lv = 0; lv < mips; lv++) {
        unsigned b = ((e >> lv) + 3u) / 4u;
        for (r = 0; r < b; r++) {
            for (c = 0; c < b; c++) {
                unsigned char *p = d + off + ((size_t)r * b + c) * bc;
                p[0] = (unsigned char)tile; p[1] = (unsigned char)lv; p[2] = (unsigned char)r; p[3] = (unsigned char)c;
                p[4] = 0x5A;
            }
        }
        off += (size_t)b * b * bc;
    }
    *n = total;
    return d;
}
static void test_atlas(void)
{
    static unsigned char at[16 * 8 / 4 * 8 * 2], tile[8 * 8 / 2];
    atl_dds_t t[4];
    unsigned char *out = NULL;
    size_t on = 0;
    unsigned k, mips = 0, lv, r, c, bad = 0;
    int ok = 0, ok2 = 0, fail = 0, n = 0;
    const unsigned DXT1 = 0x31545844u, DXT5 = 0x35545844u;
    /* Form */
    n++; if (!atl_shape(1, 2048, 2048, ATL_T) || !atl_shape(1, 4096, 2048, ATL_T)) { fail++; }
    n++; if (atl_shape(1, 1024, 1024, ATL_T) || atl_shape(2, 2048, 2048, ATL_T) || atl_shape(1, 2048, 1536, ATL_T) ||
             atl_shape(1, 8192, 8192, ATL_T)) { fail++; }
    /* Kachel-Hash: Atlas 16x16 DXT1 (4x4 Bloecke, Pitch 32), Kachel (1,1) 8x8 gegen eigenstaendige Kopie (Pitch 16) */
    for (k = 0; k < sizeof at; k++) { at[k] = (unsigned char)(k * 7u + 3u); }
    for (r = 0; r < 2; r++) { memcpy(tile + r * 16, at + (2 + r) * 32 + 2 * 8, 16); }
    n++; if (tex_content_hash(1, 0x0Cu, 8, 8, atl_tile_ptr(0x0Cu, at, 32, 8, 1, 1), 32, &ok) !=
             tex_content_hash(1, 0x0Cu, 8, 8, tile, 16, &ok2) || !ok || !ok2) { fail++; }
    n++; if (atl_tile_ptr(0x0Eu, at, 64, 8, 1, 0) != at + 2 * 16) { fail++; } /* DXT3: 16 B je Block */
    /* Zusammensetzen 2x2 Kacheln, Ersatz 16x16 BC1 mit 5 Stufen (16, 8, 4 blockgenau; 2, 1 entfallen) */
    memset(t, 0, sizeof t);
    for (k = 0; k < 4; k++) { t[k].d = atl_mk_dds(16, 5, DXT1, 8, k, &t[k].n); n++; if (!atl_parse(&t[k], 8)) { fail++; } }
    n++;
    if (!atl_compose(t, 2, 2, &out, &on, &mips) || mips != 3u || atl_u32(out + 12) != 32u || atl_u32(out + 16) != 32u ||
        atl_u32(out + 28) != 3u || on != 128u + 8u * (64u + 16u + 4u)) {
        fail++;
    } else {
        size_t off = 128;
        for (lv = 0; lv < 3; lv++) {
            unsigned cb = (32u >> lv) / 4u, tb = cb / 2u;
            for (r = 0; r < cb; r++) {
                for (c = 0; c < cb; c++) {
                    const unsigned char *p = out + off + ((size_t)r * cb + c) * 8u;
                    unsigned want = (r / tb) * 2u + c / tb;
                    if (p[0] != want || p[1] != lv || p[2] != r % tb || p[3] != c % tb || p[4] != 0x5A) { bad++; }
                }
            }
            off += (size_t)cb * cb * 8u;
        }
        n++; if (bad) { fail++; }
    }
    free(out);
    out = NULL;
    /* uneinheitlich: anderes Format, andere Kante, abgeschnitten -> kein Atlas */
    free(t[3].d); t[3].d = atl_mk_dds(16, 5, DXT5, 16, 3, &t[3].n); atl_parse(&t[3], 8);
    n++; if (atl_compose(t, 2, 2, &out, &on, &mips)) { fail++; free(out); out = NULL; }
    free(t[3].d); t[3].d = atl_mk_dds(32, 6, DXT1, 8, 3, &t[3].n); atl_parse(&t[3], 8);
    n++; if (atl_compose(t, 2, 2, &out, &on, &mips)) { fail++; free(out); out = NULL; }
    free(t[3].d); t[3].d = atl_mk_dds(16, 5, DXT1, 8, 3, &t[3].n); atl_parse(&t[3], 8); t[3].n -= 40;
    n++; if (atl_compose(t, 2, 2, &out, &on, &mips)) { fail++; free(out); out = NULL; }
    n++; { atl_dds_t q; memset(&q, 0, sizeof q); q.d = t[0].d; q.n = 100; if (atl_parse(&q, 8)) { fail++; } }
    for (k = 0; k < 4; k++) { free(t[k].d); }
    printf("ATLAS (W556): %d Faelle (Form, Kachel-Hash, Zusammensetzen 3 Stufen, uneinheitlich/abgeschnitten): %d Fehler\n",
           n, fail);
    g_fail += fail;
}

/* ---- Billboard-Hilfen (Selbsttests TREE506, CAMHOLD): Baeume als je Tick zur Kamera ausgerichtete Quads (Sichtraum-
 * Vertices, Matrix = Projektion, wie im Spiel: Matrix gleich, Eingangsdaten neu). */
static void bb_mul(double r[16], const double a[16], const double b[16])
{
    int i, j, k;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            double s = 0.0;
            for (k = 0; k < 4; k++) { s += a[i * 4 + k] * b[k * 4 + j]; }
            r[i * 4 + j] = s;
        }
    }
}
static int bb_inv(double out[16], const double m[16])
{
    double a[4][8];
    int i, j, k;
    for (i = 0; i < 4; i++) { for (j = 0; j < 4; j++) { a[i][j] = m[i * 4 + j]; a[i][j + 4] = (i == j); } }
    for (i = 0; i < 4; i++) {
        int pv = i;
        double d;
        for (k = i + 1; k < 4; k++) { if (fabs(a[k][i]) > fabs(a[pv][i])) { pv = k; } }
        if (fabs(a[pv][i]) < 1e-12) { return 0; }
        for (j = 0; j < 8; j++) { double t = a[i][j]; a[i][j] = a[pv][j]; a[pv][j] = t; }
        d = a[i][i];
        for (j = 0; j < 8; j++) { a[i][j] /= d; }
        for (k = 0; k < 4; k++) { if (k != i) { double f = a[k][i]; for (j = 0; j < 8; j++) { a[k][j] -= f * a[i][j]; } } }
    }
    for (i = 0; i < 4; i++) { for (j = 0; j < 4; j++) { out[i * 4 + j] = a[i][j + 4]; } }
    return 1;
}
/* Sicht-Matrix (Zeilenvektoren): Welt -> Sicht fuer Kamera an (cx,0,cz) mit Gierwinkel deg */
static void bb_view(double v[16], double cx, double cz, double deg)
{
    double t = deg * 3.14159265358979 / 180.0, c = cos(t), s = sin(t);
    double T[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }, R[16] = { 0 };
    T[12] = -cx; T[14] = -cz;
    /* Drehung um y um -t: x' = c*x - s*z, z' = s*x + c*z (Zeilenvektor p*R) */
    R[0] = c; R[2] = s; R[5] = 1.0; R[8] = -s; R[10] = c; R[15] = 1.0;
    bb_mul(v, T, R);
}
/* Baum-Quad im Sichtraum: 4 Bezugs-Vertices (Liste n=6: Index 0, 2, 4, 5) */
static void bb_tree(float pr[4][4], const double V[16], double x, double z)
{
    static const double ex[4][2] = { { -3, -4 }, { 3, 4 }, { 3, 4 }, { 3, -4 } };
    double w[4] = { x, 4.0, z, 1.0 }, c[4];
    int q, j;
    for (j = 0; j < 4; j++) { c[j] = w[0] * V[j] + w[1] * V[4 + j] + w[2] * V[8 + j] + w[3] * V[12 + j]; }
    for (q = 0; q < 4; q++) {
        pr[q][0] = (float)(c[0] + ex[q][0]); pr[q][1] = (float)(c[1] + ex[q][1]); pr[q][2] = (float)c[2]; pr[q][3] = 1.0f;
    }
}
/* W618 Kamera-Modell (render_interp_cam.h): Zwischenbild aus EINER angezeigten Kamera. Kamera dreht 3 Grad je Tick und
 * faehrt 0,5 m vor (Billboard-Kamera wie TREE506). Soll:
 *  (a) R2 = R1 fuer ruhende Objekte: mvp_N * D und lerp(mvp_N-1 * E, mvp_N * D, t) zeigen jeden Punkt dort, wo K ihn sieht;
 *  (b) R1 fuer ein bewegtes Objekt = Objektweg in der Welt, mit K projiziert (kein Kamera-Anteil im Objektweg);
 *  (c) R2 fuer ein bewegtes Objekt ohne Partner = Tick-N-Pose mit K (keine Tick-N-Kamera);
 *  (d) t = 1: D = Einheit (Tick-Bild bitgleich), t = 0: E = Einheit;
 *  (e) R3 Himmel (Spalten x, y, w = Kamera, eigene Tiefe) bei reiner Drehung: Bildlage mit K;
 *  (f) Plausibilitaet: normaler Schritt ok, Schnitt (180 Grad) und kaputte Kamera -> Rueckfall. */
static void ch_cam(double VP[16], double x, double z, double deg)
{
    static const double P[16] = { 1.2, 0, 0, 0,  0, 1.6, 0, 0,  0, 0, 1.0005, 1,  0, 0, -0.5, 0 };
    double V[16];
    bb_view(V, x, z, deg);
    icm_mul(VP, V, P);
}
static void ch_clip(const double p[4], const double M[16], double c[4])
{
    int j;
    for (j = 0; j < 4; j++) { c[j] = p[0] * M[j] + p[1] * M[4 + j] + p[2] * M[8 + j] + p[3] * M[12 + j]; }
}
static double ch_ndc_err(const double a[4], const double b[4])
{
    if (a[3] <= 1e-9 || b[3] <= 1e-9) { return 1e9; }
    return fmax(fabs(a[0] / a[3] - b[0] / b[3]), fabs(a[1] / a[3] - b[1] / b[3]));
}
static void ch_trans(double W[16], double x, double y, double z)
{
    memset(W, 0, 16 * sizeof W[0]);
    W[0] = W[5] = W[10] = W[15] = 1.0;
    W[12] = x; W[13] = y; W[14] = z;
}
static void test_camhold(void)
{
    double VPa[16], VPb[16], K[16], D[16], E[16], Wa[16], Wb[16], Ma[16], Mb[16], M0[16], M1[16], X[16], Y[16];
    static const double pts[3][4] = { { 0.5, 0.2, 0.1, 1 }, { -1.0, 0.0, 0.7, 1 }, { 0.3, -0.4, -0.6, 1 } };
    const double ts[3] = { 1.0 / 6.0, 0.5, 5.0 / 6.0 };
    int n = 0, fail = 0, q, k, j;
    double emax = 0.0;
    ch_cam(VPa, 0.0, 0.0, 0.0);
    ch_cam(VPb, 0.0, 0.5, 3.0);
    ch_trans(Wa, 1.0, 0.0, 12.0);
    for (k = 0; k < 3; k++) {
        double t = ts[k];
        n++; if (!icm_disp(VPa, VPb, t, K, D, E)) { fail++; continue; }
        /* (a) ruhendes Objekt W */
        icm_mul(Ma, Wa, VPa); icm_mul(Mb, Wa, VPb);
        icm_mul(M0, Mb, D); icm_mul(M1, Ma, E);
        for (q = 0; q < 3; q++) {
            double w[4], c0[4], c1[4], cr[4], cl[4];
            ch_clip(pts[q], Wa, w);
            ch_clip(w, K, cr);
            ch_clip(pts[q], M0, c0);
            ch_clip(pts[q], M1, c1);
            for (j = 0; j < 4; j++) { cl[j] = c1[j] + t * (c0[j] - c1[j]); }
            emax = fmax(emax, fmax(ch_ndc_err(c0, cr), ch_ndc_err(cl, cr)));
        }
        n++; if (emax > 1e-6) { fail++; printf("CAMHOLD ruhend t=%.2f: %.2e\n", t, emax); }
        /* (b) bewegtes Objekt mit Partner: Wa -> Wb (2 m seitlich) */
        ch_trans(Wb, 3.0, 0.0, 12.0);
        icm_mul(Mb, Wb, VPb);
        icm_mul(M0, Mb, D); icm_mul(M1, Ma, E);
        emax = 0.0;
        for (q = 0; q < 3; q++) {
            double wa[4], wb[4], wt[4], cr[4], c0[4], c1[4], cl[4];
            ch_clip(pts[q], Wa, wa); ch_clip(pts[q], Wb, wb);
            for (j = 0; j < 4; j++) { wt[j] = wa[j] + t * (wb[j] - wa[j]); }
            ch_clip(wt, K, cr);
            ch_clip(pts[q], M0, c0); ch_clip(pts[q], M1, c1);
            for (j = 0; j < 4; j++) { cl[j] = c1[j] + t * (c0[j] - c1[j]); }
            emax = fmax(emax, ch_ndc_err(cl, cr));
        }
        n++; if (emax > 1e-6) { fail++; printf("CAMHOLD bewegt t=%.2f: %.2e\n", t, emax); }
        /* (c) bewegtes Objekt ohne Partner: Tick-N-Pose mit K */
        emax = 0.0;
        for (q = 0; q < 3; q++) {
            double wb[4], cr[4], c0[4];
            ch_clip(pts[q], Wb, wb); ch_clip(wb, K, cr);
            ch_clip(pts[q], M0, c0);
            emax = fmax(emax, ch_ndc_err(c0, cr));
        }
        n++; if (emax > 1e-6) { fail++; printf("CAMHOLD gehalten t=%.2f: %.2e\n", t, emax); }
    }
    /* (d) Raender */
    icm_disp(VPa, VPb, 1.0, K, D, E);
    for (k = 0, emax = 0.0; k < 16; k++) { emax = fmax(emax, fabs(D[k] - ((k % 5) == 0 ? 1.0 : 0.0))); }
    n++; if (emax > 1e-9) { fail++; printf("CAMHOLD t=1: D != I (%.2e)\n", emax); }
    icm_disp(VPa, VPb, 0.0, K, D, E);
    for (k = 0, emax = 0.0; k < 16; k++) { emax = fmax(emax, fabs(E[k] - ((k % 5) == 0 ? 1.0 : 0.0))); }
    n++; if (emax > 1e-9) { fail++; printf("CAMHOLD t=0: E != I (%.2e)\n", emax); }
    /* (e) Himmel bei reiner Drehung: mvp_sky = VP mit eigener Tiefenspalte, R2 = mvp_sky * D zeigt x, y, w wie K */
    ch_cam(VPa, 0.0, 0.0, 0.0);
    ch_cam(VPb, 0.0, 0.0, 4.0);
    icm_disp(VPa, VPb, 0.5, K, D, E);
    memcpy(X, VPb, sizeof X);
    for (k = 0; k < 4; k++) { X[k * 4 + 2] = 0.999 * X[k * 4 + 3]; } /* Tiefe ans Ende gelegt */
    icm_mul(Y, X, D);
    for (k = 0, emax = 0.0; k < 4; k++) {
        emax = fmax(emax, fabs(Y[k * 4 + 0] - K[k * 4 + 0]) + fabs(Y[k * 4 + 1] - K[k * 4 + 1]) + fabs(Y[k * 4 + 3] - K[k * 4 + 3]));
    }
    n++; if (emax > 1e-6) { fail++; printf("CAMHOLD Himmel: %.2e\n", emax); }
    /* (g) W659 (#201): LoC-Himmel = Weltebene in endlicher Hoehe (Spiel: Quad (-2e6, sky_h, -2e6)..(Karte + 2e6), mvp =
     * Weltkamera mit eigener Tiefenspalte, Wolken-UV fest an den Ecken). Drehen UND Fahren: R3 = K * Q (icm_sky_mat) zeigt
     * jeden Ebenenpunkt (weit voraus und seitlich) dort, wo K ihn sieht, Tiefe bleibt am Ende; R2 = mvp_N * D liegt beim
     * Fahren daneben (Tiefenspalte mischt in x/y) - die Testszene muss das zeigen, sonst prueft (g) nichts. */
    ch_cam(VPa, 0.0, 0.0, 0.0);
    ch_cam(VPb, 0.3, 0.5, 3.0);
    for (k = 0; k < 3; k++) {
        static const double sp[4][4] = { { 0.0, 40.0, 300.0, 1 }, { -250.0, 40.0, 400.0, 1 }, { 180.0, 40.0, 90.0, 1 }, { 5.0, 40.0, 2000.0, 1 } };
        float mf[16], sm[16];
        double Ms[16], e2 = 0.0, ez = 0.0;
        icm_disp(VPa, VPb, ts[k], K, D, E);
        memcpy(X, VPb, sizeof X);
        for (j = 0; j < 4; j++) { X[j * 4 + 2] = 0.999 * X[j * 4 + 3]; }
        for (j = 0; j < 16; j++) { mf[j] = (float)X[j]; }
        n++; if (!icm_sky_mat(sm, mf, VPb, K, NULL)) { fail++; printf("CAMHOLD Himmelsebene: VP nicht invertierbar\n"); continue; }
        for (j = 0; j < 16; j++) { Ms[j] = (double)sm[j]; }
        icm_mul(Y, X, D);
        for (q = 0, emax = 0.0; q < 4; q++) {
            double cr[4], c0[4], c2[4];
            ch_clip(sp[q], K, cr); ch_clip(sp[q], Ms, c0); ch_clip(sp[q], Y, c2);
            emax = fmax(emax, ch_ndc_err(c0, cr));
            e2 = fmax(e2, ch_ndc_err(c2, cr));
            ez = fmax(ez, fabs(c0[2] / c0[3] - 0.999));
        }
        n++; if (emax > 1e-5 || ez > 1e-5) { fail++; printf("CAMHOLD Himmelsebene t=%.2f: Lage %.2e Tiefe %.2e\n", ts[k], emax, ez); }
        n++; if (e2 < 1e-4) { fail++; printf("CAMHOLD Himmelsebene t=%.2f: R2-Gegenprobe ohne Abweichung (%.2e)\n", ts[k], e2); }
    }
    /* (f) Plausibilitaet */
    ch_cam(VPa, 0.0, 0.0, 0.0);
    ch_cam(VPb, 0.0, 0.5, 3.0);
    n++; if (!icm_plausible(VPa, VPb)) { fail++; printf("CAMHOLD normaler Schritt unplausibel\n"); }
    ch_cam(VPb, 0.0, 0.0, 180.0);
    n++; if (icm_plausible(VPa, VPb)) { fail++; printf("CAMHOLD Schnitt plausibel\n"); }
    /* W643 (#187): Ausweichschritt (3 Einheiten seitwaerts = 6 Nahebenen, Nahprobe z 0,9 liegt 5 vor dem Auge) und schnelle
     * Fahrt (2,5 vor) sind kein Schnitt; Teleport (200 seitwaerts) und Schwenk 40 Grad bleiben unplausibel */
    ch_cam(VPb, 3.0, 0.0, 0.0);
    n++; if (!icm_plausible(VPa, VPb) || icm_plausible_z(VPa, VPb, 0.9)) { fail++; printf("CAMHOLD Ausweichschritt unplausibel\n"); }
    ch_cam(VPb, 0.0, 2.5, 0.0);
    n++; if (!icm_plausible(VPa, VPb)) { fail++; printf("CAMHOLD schnelle Fahrt unplausibel\n"); }
    ch_cam(VPb, 200.0, 0.0, 0.0);
    n++; if (icm_plausible(VPa, VPb)) { fail++; printf("CAMHOLD Teleport plausibel\n"); }
    ch_cam(VPb, 0.0, 0.0, 40.0);
    n++; if (icm_plausible(VPa, VPb)) { fail++; printf("CAMHOLD Schwenk 40 Grad plausibel\n"); }
    memset(Y, 0, sizeof Y);
    n++; if (icm_plausible(VPa, Y) || icm_disp(VPa, Y, 0.5, K, D, E)) { fail++; printf("CAMHOLD Nullkamera angenommen\n"); }
    printf("CAMHOLD (W618): %d Faelle (ruhend R1=R2, bewegt R1, gehalten R2, t=0/1, Himmel R3, Plausibilitaet): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W628 (#172): am Auge feste Draws (icm_cam_rest). Kamera faehrt 0,9 m je Tick (63 km/h bei 20 Hz) und dreht 2 Grad. Soll:
 * am Auge fest (mvp unveraendert, Bezugspunkte auch hinter dem Auge) -> 1; in der Welt ruhend, in der Welt bewegt und bei
 * stehender Kamera -> 0. Gegenprobe: im Weltraum gehalten (mvp_N * D zur Phase t = 1/2) laege ein solcher Punkt weit daneben. */
static void test_kfix(void)
{
    double VPa[16], VPb[16], Ai[16], D[16], K[16], Dk[16], E[16], W[16], Ma[16], Mb[16];
    static const double pts[4][4] = { { 0.4, -0.6, 1.5, 1 }, { -0.5, -0.8, 0.9, 1 }, { 0.2, -0.7, -0.3, 1 }, { -0.3, -0.5, 2.5, 1 } };
    float c0[4][4], c1[4][4];
    double cc[4], ck[4], emax = 0.0;
    int n = 0, fail = 0, q, k, cs;
    ch_cam(VPa, 0.0, 0.0, 0.0);
    ch_cam(VPb, 0.0, 0.9, 2.0);
    icm_inv(Ai, VPa); icm_mul(D, Ai, VPb);
    for (cs = 0; cs < 4; cs++) { /* 0 am Auge fest, 1 Welt ruhend, 2 Welt bewegt, 3 Kamera steht */
        ch_trans(W, 0.0, 0.0, cs == 0 ? 0.9 : 5.0);
        if (cs == 0) { icm_mul(Mb, W, VPb); memcpy(Ma, Mb, sizeof Ma); }
        else { icm_mul(Ma, W, VPa); ch_trans(W, cs == 2 ? 0.4 : 0.0, 0.0, 5.0 + (cs == 2 ? 0.3 : 0.0)); icm_mul(Mb, W, cs == 3 ? VPa : VPb); }
        for (q = 0; q < 4; q++) {
            ch_clip(pts[q], Ma, cc); for (k = 0; k < 4; k++) { c0[q][k] = (float)cc[k]; }
            ch_clip(pts[q], Mb, cc); for (k = 0; k < 4; k++) { c1[q][k] = (float)cc[k]; }
        }
        n++;
        for (k = 0; k < 16; k++) { Dk[k] = cs == 3 ? ((k % 5) == 0 ? 1.0 : 0.0) : D[k]; } /* Kamera steht: Schritt = Einheit */
        if (icm_cam_rest((const float (*)[4])c0, (const float (*)[4])c1, Dk) != (cs == 0)) { fail++; printf("KFIX Fall %d falsch erkannt\n", cs); }
    }
    /* Gegenprobe: am Auge fester Punkt vor dem Auge, R2 im Weltraum (mvp_N * D_t) gegen R2 im Kameraraum (mvp_N) */
    n++; if (!icm_disp(VPa, VPb, 0.5, K, Dk, E)) { fail++; }
    ch_trans(W, 0.0, 0.0, 0.9); icm_mul(Mb, W, VPb);
    icm_mul(Ma, Mb, Dk);
    ch_clip(pts[0], Mb, cc); ch_clip(pts[0], Ma, ck);
    emax = ch_ndc_err(cc, ck);
    n++; if (emax < 0.05) { fail++; printf("KFIX Gegenprobe zu klein (%.3f NDC)\n", emax); }
    printf("KFIX (W628): %d Faelle (am Auge fest / Welt ruhend / bewegt / Kamera steht; Gegenprobe Weltraum-Halten %.2f NDC): %d Fehler\n",
           n, emax, fail);
    g_fail += fail;
}

/* W656 (#192): Tiefengenauigkeit der Zeichenmatrix im Zwischenbild (icm_draw_mat). LoC-nahe Kamera (Near 50, Far 360 000,
 * Auge bei Weltkoordinaten ~3e4), Kamera dreht 1 Grad und faehrt 20 je Tick, Sicht-Korrektur C 3 Grad (Instant look). Spiel-
 * matrix mvp = W * VP_N in float wie vom Spiel. Soll: (a) ohne Abbildung bzw. mit X = Einheit bitgleich mvp; (b) Tiefe z/w
 * der Zeichenmatrix weicht von der exakten Kette mvp * D * C (double) im Mittel <= 0,6 und p99 <= 1,6 D24-Schritte ab, in
 * 1 000 bis 120 000 Einheiten Entfernung gleich; (c) Gegenprobe: die alte float-Kette (mvp * D in float, dann * C in float) rauscht mindestens
 * 1,8-mal so stark. */
static unsigned zp_rng = 12345u;
static double zp_rand(double a, double b) { zp_rng = zp_rng * 1664525u + 1013904223u; return a + (b - a) * (double)(zp_rng >> 8) / 16777216.0; }
static void zp_f32(float r[16], const float a[16], const double b[16])
{
    float bf[16];
    int i, j;
    for (i = 0; i < 16; i++) { bf[i] = (float)b[i]; }
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            r[i * 4 + j] = a[i * 4 + 0] * bf[j] + a[i * 4 + 1] * bf[4 + j] + a[i * 4 + 2] * bf[8 + j] + a[i * 4 + 3] * bf[12 + j];
        }
    }
}
static double zp_zw(const double v[4], const double *M, const float *Mf)
{
    double z = 0.0, w = 0.0;
    int k;
    for (k = 0; k < 4; k++) { z += v[k] * (M ? M[k * 4 + 2] : Mf[k * 4 + 2]); w += v[k] * (M ? M[k * 4 + 3] : Mf[k * 4 + 3]); }
    return z / w;
}
static void test_zprec656(void)
{
    static const double up[3] = { 0.0, 1.0, 0.0 };
    static const double dist[4] = { 1000.0, 10000.0, 60000.0, 120000.0 };
    const double n0 = 50.0, f0 = 360000.0;
    double P[16] = { 0 }, Va[16], Vb[16], VPa[16], VPb[16], K[16], D[16], E[16], C[16], W[16], Wy[16], T[16], X[16], ex[16];
    float mvp[16], out[16], old[16], t1[16];
    double s_new = 0.0, s_old = 0.0, h_new[64], h_old[64];
    int n = 0, fail = 0, k, d, r, q, cnt = 0;
    memset(h_new, 0, sizeof h_new); memset(h_old, 0, sizeof h_old);
    P[0] = 1.0 / 1.7778; P[5] = 1.0; P[10] = f0 / (f0 - n0); P[11] = 1.0; P[14] = -n0 * f0 / (f0 - n0);
    /* (a) bitgleich ohne Abbildung bzw. mit X = Einheit */
    for (k = 0; k < 16; k++) { mvp[k] = (float)zp_rand(-3e4, 3e4); X[k] = (k % 5 == 0) ? 1.0 : 0.0; }
    icm_draw_mat(out, mvp, NULL, NULL);
    n++; if (memcmp(out, mvp, sizeof out) != 0) { fail++; printf("ZPREC ohne Abbildung nicht bitgleich\n"); }
    icm_draw_mat(out, mvp, X, NULL);
    n++; if (memcmp(out, mvp, sizeof out) != 0) { fail++; printf("ZPREC X = Einheit nicht bitgleich\n"); }
    /* (b)/(c) Rauschen je Entfernung */
    for (d = 0; d < 4; d++) {
        double dn = 0.0, dsum = 0.0;
        for (r = 0; r < 40; r++) {
            const double yaw = zp_rand(-3.0, 3.0), ex0 = 31234.5 + zp_rand(-50, 50), ez0 = 40321.75 + zp_rand(-50, 50);
            const double t = zp_rand(0.1, 0.9);
            bb_view(Va, ex0, ez0, yaw * 57.29578);
            bb_view(Vb, ex0 + 20.0 * sin(yaw), ez0 + 20.0 * cos(yaw), yaw * 57.29578 + 1.0);
            icm_mul(VPa, Va, P); icm_mul(VPb, Vb, P);
            if (!icm_disp(VPa, VPb, t, K, D, E) || !la_cam_corr(C, K, up, 0.05, 0.02)) { fail++; continue; }
            /* Objekt in Entfernung dist[d] vor der Kamera N, gedreht */
            memset(Wy, 0, sizeof Wy);
            Wy[0] = cos(yaw + 0.3); Wy[2] = -sin(yaw + 0.3); Wy[5] = 1.0; Wy[8] = sin(yaw + 0.3); Wy[10] = cos(yaw + 0.3); Wy[15] = 1.0;
            { /* Blickrichtung der Kamera N = Spalte z der Sicht-Matrix (Zeilenvektoren), dazu 5 % seitlich */
                const double ux = ex0 + 20.0 * sin(yaw), uz = ez0 + 20.0 * cos(yaw);
                ch_trans(T, ux + dist[d] * (Vb[2] + 0.05 * Vb[0]), zp_rand(-20, 60), uz + dist[d] * (Vb[10] + 0.05 * Vb[8]));
            }
            icm_mul(W, Wy, T);
            icm_mul(ex, W, VPb);
            for (k = 0; k < 16; k++) { mvp[k] = (float)ex[k]; }
            for (k = 0; k < 16; k++) { ex[k] = (double)mvp[k]; }
            icm_mul(ex, ex, D); icm_mul(ex, ex, C);  /* exakte Kette aus der Spielmatrix */
            icm_draw_mat(out, mvp, D, C);
            zp_f32(t1, mvp, D); zp_f32(old, t1, C);
            for (q = 0; q < 32; q++) {
                const double v[4] = { zp_rand(-300, 300), zp_rand(-50, 300), zp_rand(-300, 300), 1.0 };
                const double ze = zp_zw(v, ex, NULL);
                double a, b;
                if (!(ze > 0.0 && ze < 1.0)) { continue; }
                a = fabs(zp_zw(v, NULL, out) - ze) * 16777215.0;
                b = fabs(zp_zw(v, NULL, old) - ze) * 16777215.0;
                s_new += a; s_old += b; dsum += a; dn += 1.0; cnt++;
                h_new[a * 8.0 < 63.0 ? (int)(a * 8.0) : 63] += 1.0;
                h_old[b * 8.0 < 63.0 ? (int)(b * 8.0) : 63] += 1.0;
            }
        }
        n++; if (dn < 100.0 || dsum / dn > 0.6) { fail++; printf("ZPREC d=%.0f: Mittel %.2f D24 (n=%.0f)\n", dist[d], dn > 0 ? dsum / dn : -1.0, dn); }
    }
    {
        double c = 0.0, p99n = 0.0, p99o = 0.0;
        for (k = 0; k < 64; k++) { c += h_new[k]; if (c > 0.99 * cnt) { p99n = (k + 1) / 8.0; break; } }
        for (k = 0, c = 0.0; k < 64; k++) { c += h_old[k]; if (c > 0.99 * cnt) { p99o = (k + 1) / 8.0; break; } }
        n++; if (p99n > 1.6) { fail++; printf("ZPREC p99 eine Rundung %.2f D24 > 1,6\n", p99n); }
        n++; if (cnt == 0 || s_old < 1.8 * s_new) { fail++; printf("ZPREC Gegenprobe: float-Kette nicht deutlich schlechter (%.3f / %.3f)\n", s_old, s_new); }
        printf("ZPREC656 (W656): %d Faelle (bitgleich ohne Abbildung; Tiefe eine Rundung Mittel %.2f p99 %.2f D24, float-Kette Mittel %.2f p99 %.2f): %d Fehler\n",
               n, cnt ? s_new / cnt : 0.0, p99n, cnt ? s_old / cnt : 0.0, p99o, fail);
    }
    g_fail += fail;
}

/* W653: Sicht-Leiste (lh_scale_step): Eichung nur aus reiner Waagerecht-Verschiebung proportional zum Sicht-Schritt,
 * bestaetigt nach 6 gleichen Messungen; ruhende Zuege, Mischbewegung, Ausreisser und fremde Teilfenster aendern eine
 * bestaetigte Eichung nicht. Lage im Zwischenbild = Tick-N-Inhalt + k * (gezeigt - simuliert N) = Leiste beim gezeigten
 * Winkel; vorher (exakt aus Tick N) lag sie um k * (gezeigt - N) daneben. */
static void test_sigscale(void)
{
    const double k = 2.9;
    lh_scale_t s;
    double d[4], err_new = 0.0, err_old = 0.0;
    int n = 0, fail = 0, i, q, r;
    memset(&s, 0, sizeof s);
    for (q = 0; q < 4; q++) { d[q] = 0.0; }
    n++; if (lh_scale_step(&s, d, 0.0, 0.05, 0, 6) != 0 || s.n != 0) { fail++; printf("SIGSCALE: ruhender Zug geeicht\n"); }
    for (q = 0; q < 4; q++) { d[q] = k * 0.05 + (q == 2 ? 0.01 : 0.0); }
    n++; if (lh_scale_step(&s, d, 0.0, 0.05, 0, 6) != 0) { fail++; printf("SIGSCALE: Mischbewegung geeicht\n"); }
    for (i = 0; i < 6; i++) {
        const double da = 0.02 + 0.01 * i;
        for (q = 0; q < 4; q++) { d[q] = k * da; }
        r = lh_scale_step(&s, d, 0.0, da, i > 0, 6);
        n++; if (r != (i == 0 ? 2 : 1)) { fail++; printf("SIGSCALE: Schritt %d Rueckgabe %d\n", i, r); }
    }
    n++; if (s.n < 6 || fabs(s.k - k) > 1e-6) { fail++; printf("SIGSCALE: Eichung %.4f (n=%d)\n", s.k, s.n); }
    for (q = 0; q < 4; q++) { d[q] = 0.5 * k * 0.05; }
    n++; if (lh_scale_step(&s, d, 0.0, 0.05, 1, 6) != 3 || fabs(s.k - k) > 1e-6) { fail++; printf("SIGSCALE: Ausreisser uebernommen\n"); }
    for (q = 0; q < 4; q++) { d[q] = -1.3 * 0.05; }
    n++; if (lh_scale_step(&s, d, 0.0, 0.05, 0, 6) != 3 || fabs(s.k - k) > 1e-6) { fail++; printf("SIGSCALE: fremdes Teilfenster uebernommen\n"); }
    /* W722 (#220): naechste Mission/anderer VT - die Leiste hat eine neue Kennung (Zielobjekt, Teilfenster) und bewegt sich mit k:
     * wiedererkannt (4), Eichung bleibt bestaetigt; bis W722 Rueckgabe 3 fuer immer (Leiste nie mehr markiert, hing nach). */
    for (q = 0; q < 4; q++) { d[q] = k * 1.1 * 0.05; }
    n++; if (lh_scale_step(&s, d, 0.0, 0.05, 0, 6) != 4 || s.n < 6 || fabs(s.k - k) > 0.2 * 0.1 * k + 1e-9) { fail++; printf("SIGSCALE: Leiste unter neuer Kennung nicht wiedererkannt\n"); }
    for (q = 0; q < 4; q++) { d[q] = k * 1.3 * 0.05; } /* ausserhalb 25 %: anderer Zug */
    n++; if (lh_scale_step(&s, d, 0.0, 0.05, 0, 6) != 3) { fail++; printf("SIGSCALE: Zug mit anderem k als Leiste wiedererkannt\n"); }
    s.k = k;
    for (i = 1; i < 6; i++) { /* Leiste x(a) = x0 + k a; Tick N bei aN = 0,1, gezeigt aN + Vorgriff - (1 - t) Schritt */
        const double aN = 0.1, step = 0.07, t = i / 6.0, shown = aN + 0.12 - (1.0 - t) * step;
        const double want = 0.3 + k * shown, drawn_new = (0.3 + k * aN) + k * (shown - aN), drawn_old = 0.3 + k * aN;
        err_new = fmax(err_new, fabs(drawn_new - want)); err_old = fmax(err_old, fabs(drawn_old - want));
    }
    n++; if (err_new > 1e-9) { fail++; printf("SIGSCALE: Lage neu %.4f daneben\n", err_new); }
    n++; if (err_old < 0.1) { fail++; printf("SIGSCALE: Gegenprobe alt zu klein %.4f\n", err_old); }
    printf("SIGSCALE (W653): %d Faelle (Eichung, ruhend/Misch/Ausreisser/fremd, Lage gezeigt; Gegenprobe exakt Tick N %.3f NDC): %d Fehler\n",
           n, err_old, fail);
    g_fail += fail;
}

/* W741 (#193): Leisten der Sicht je Draw und Achse. Cockpit der dritten Generation: im selben Teilfenster mit derselben
 * Signatur die Gier-Leiste (wandert waagerecht mit k * Gier) und die Nick-Leiter (steht waagerecht, wandert senkrecht mit
 * kp * Nicken). Folge von Ticks mit Schwenken (Gier), Nicken und Ziffernwechsel (Bezuege nicht vergleichbar): die Gier-Leiste
 * ist nach der Eichung immer Gier-Leiste, die Nick-Leiter nie; nach der Nick-Eichung ist sie Nick-Leiste und bleibt es beim
 * Schwenken. Lage der Nick-Leiter im Zwischenbild beim Schwenken: neu unverschoben (= Soll), Gegenprobe alte Regel (Kennung)
 * um k * (gezeigt - simuliert) daneben. */
/* W743: Einstufung als Zahl (0 keine, 1 nur waagerecht, 2 nur senkrecht, 3 Drehung, 4 beide Achsen) */
static int vcls_code(lh_vcls_t c) { return c.r ? 3 : c.x && c.y ? 4 : c.x ? 1 : c.y ? 2 : 0; }
static lh_vcls_t vcls_next(int fx, int fy, int fr, lh_vcls_t p) { return lh_view_class(fx, fy, fr, p.x, p.y, p.r); }

static void test_sigaxis741(void)
{
    const double k = 2.86, kp = -2.2;
    lh_scale_t sy, sp;
    int n = 0, fail = 0, i, q, bad_t = 0, bad_l = 0, bad_lp = 0;
    lh_vcls_t ct = { 0, 0, 0 }, cl = { 0, 0, 0 };
    double d[4], z[4] = { 0.0, 0.0, 0.0, 0.0 }, err_old = 0.0, err_new = 0.0;
    memset(&sy, 0, sizeof sy); memset(&sp, 0, sizeof sp);
    /* lh_follow: Einzelfaelle */
    for (q = 0; q < 4; q++) { d[q] = k * 0.05; }
    n++; if (lh_follow(d, 0.0, 0.05, k) != 1) { fail++; printf("SIGAXIS741: Leiste folgt nicht\n"); }
    n++; if (lh_follow(z, 0.03, 0.05, k) != 0) { fail++; printf("SIGAXIS741: stehender Zug (quer bewegt) folgt\n"); }
    n++; if (lh_follow(d, 0.0, 0.002, k) != -1) { fail++; printf("SIGAXIS741: Sicht ruht, trotzdem Mass\n"); }
    d[2] += 0.05;
    n++; if (lh_follow(d, 0.0, 0.05, k) != -1) { fail++; printf("SIGAXIS741: Ziffernwechsel als Mass\n"); }
    for (q = 0; q < 4; q++) { d[q] = 0.5 * k * 0.05; }
    n++; if (lh_follow(d, 0.0, 0.05, k) != -1) { fail++; printf("SIGAXIS741: halbe Bewegung eingestuft\n"); }
    /* Folge: 0..19 schwenken (Gier +-0,069), 20..39 nicken (+-0,05), 40..59 schwenken; jeder 5. Tick Ziffernwechsel */
    for (i = 0; i < 60; i++) {
        const double day = (i < 20 || i >= 40) ? ((i / 6) % 2 ? -0.069 : 0.069) : 0.0;
        const double dap = (i >= 20 && i < 40) ? ((i / 4) % 2 ? -0.05 : 0.05) : 0.0;
        const int cmp = (i % 5) != 4;
        double tx[4], ty[4], lx[4], ly[4];
        int fy, fp;
        for (q = 0; q < 4; q++) { tx[q] = k * day; ty[q] = 0.0; lx[q] = 0.0; ly[q] = kp * dap; }
        fy = fp = -1;
        if (cmp) { /* Gier-Leiste */
            (void)lh_scale_step(&sy, tx, 0.0, day, 1, 6); (void)lh_scale_step(&sp, ty, 0.0, dap, 1, 6);
            if (sy.n >= 6) { fy = lh_follow(tx, 0.0, day, sy.k); }
            if (sp.n >= 6) { fp = lh_follow(ty, 0.0, dap, sp.k); }
        }
        ct = vcls_next(fy, fp, -1, ct);
        fy = fp = -1;
        if (cmp) { /* Nick-Leiter */
            (void)lh_scale_step(&sy, lx, fabs(ly[0]), day, 1, 6); (void)lh_scale_step(&sp, ly, 0.0, dap, 1, 6);
            if (sy.n >= 6) { fy = lh_follow(lx, fabs(ly[0]), day, sy.k); }
            if (sp.n >= 6) { fp = lh_follow(ly, 0.0, dap, sp.k); }
        }
        cl = vcls_next(fy, fp, -1, cl);
        if (i >= 8 && vcls_code(ct) != 1) { bad_t++; }
        if (cl.x) { bad_l++; }
        if (i >= 30 && vcls_code(cl) != 2) { bad_lp++; }
        if (i >= 40 && day != 0.0) { /* Lage der Nick-Leiter beim Schwenken (Vorgriff 2 Ticks, Phase 0,5) */
            const double lead = 2.5 * day, x0 = -0.68;
            const double drawn_new = x0 + (cl.x ? k * lead : 0.0), drawn_old = x0 + k * lead;
            err_new = fmax(err_new, fabs(drawn_new - x0)); err_old = fmax(err_old, fabs(drawn_old - x0));
        }
    }
    n++; if (sy.n < 6 || fabs(sy.k - k) > 1e-6) { fail++; printf("SIGAXIS741: Gier-Eichung %.4f (n=%d)\n", sy.k, sy.n); }
    n++; if (sp.n < 6 || fabs(sp.k - kp) > 1e-6) { fail++; printf("SIGAXIS741: Nick-Eichung %.4f (n=%d)\n", sp.k, sp.n); }
    n++; if (bad_t) { fail++; printf("SIGAXIS741: Gier-Leiste %d Ticks nicht eingestuft\n", bad_t); }
    n++; if (bad_l) { fail++; printf("SIGAXIS741: Nick-Leiter %d Ticks als Gier-Leiste\n", bad_l); }
    n++; if (bad_lp) { fail++; printf("SIGAXIS741: Nick-Leiter %d Ticks ohne Nick-Einstufung\n", bad_lp); }
    n++; if (err_new > 1e-9) { fail++; printf("SIGAXIS741: Nick-Leiter beim Schwenken %.4f daneben\n", err_new); }
    n++; if (err_old < 0.3) { fail++; printf("SIGAXIS741: Gegenprobe alte Regel zu klein %.4f\n", err_old); }
    printf("SIGAXIS741 (W741): %d Faelle (lh_follow, Folge Schwenken/Nicken/Ziffernwechsel, Nick-Leiter beim Schwenken; "
           "Gegenprobe Kennungs-Regel %.3f NDC): %d Fehler\n", n, err_old, fail);
    g_fail += fail;
}

/* W743 (#220/#193, Instant look & aim): Sicht-Elemente je Draw und Bewegungsart (KONZEPT_KAMERA_MODELL Abschnitt 33).
 * (a) lh_rigid_rot: Drehung um einen Punkt im quadratischen und im breiten Teilfenster (Winkel/Drehpunkt), Verschiebung = starr
 *     ohne Drehung, Streckung = nicht starr; lh_rot_mat dreht zurueck auf das Soll.
 * (b) Folge wie im Messlauf (Testpartner, Cockpit der 3. Generation, Instant look, Vorgriff 5 Ticks): Gier-Leiste (Kennung A,
 *     waagerecht k = 2,86 je rad Gier), Kegel der Karte (Kennung B, gedreht um 1 rad je rad Gier um die Kartenmitte), Nick-Leiter
 *     (Kennung A, senkrecht), dazu ab dem ersten Tick eine weltfeste Marke (Kennung C, waagerecht 1,75 je rad). Alle drei Arten
 *     werden geeicht, die Leiste ist immer Gier-Element, der Kegel Dreh-Element, die Nick-Leiter nie Gier-Element.
 * (c) Lage des Kegels im Zwischenbild: Inhalt Tick N, gedreht um c * (gezeigt - simuliert) = Soll (Kegel bei der gezeigten
 *     Sicht); Gegenprobe ohne Regel (bis W743: Tick N bzw. Lerp) um den Vorgriff daneben.
 * (d) Gegenprobe Eichung: EIN Faktor je Achse (bis W743) mit der weltfesten Marke dazwischen wird nie bestaetigt. */
static void test_viewel743(void)
{
    const double k = 2.86, kc = 1.0, km = 1.75, kp = -2.2;
    lh_calset_t cs[3];
    lh_scale_t one;
    int n = 0, fail = 0, i, q, rc, bad_tape = 0, bad_cone = 0, bad_lad = 0, one_conf = 0;
    lh_vcls_t ctape = { 0, 0, 0 }, ccone = { 0, 0, 0 }, clad = { 0, 0, 0 };
    double th, c[2], rest, cone_a = 0.4, yaw = 0.0, pit = 0.0, err_new = 0.0, err_old = 0.0;
    memset(cs, 0, sizeof cs); memset(&one, 0, sizeof one);
    { /* (a) */
        double ax[4] = { 0.0, 0.0, 0.0, -0.54 }, ay[4] = { 0.0, 0.0, 0.0, 1.47 }, bx[4], by[4], Y[16];
        const double t0 = 0.07, cx = 0.3, cy = -0.2, sx = 256.0, sy = 128.0;
        for (q = 0; q < 4; q++) { /* breit (512 x 256), Drehpunkt (0,3, -0,2): Drehung im Bild */
            const double px = (ax[q] - cx) * sx, py = (ay[q] - cy) * sy;
            bx[q] = cx + (cos(t0) * px - sin(t0) * py) / sx; by[q] = cy + (sin(t0) * px + cos(t0) * py) / sy;
        }
        rc = lh_rigid_rot(ax, ay, bx, by, sx, sy, &th, c, &rest);
        n++; if (rc != 1 || fabs(th - t0) > 1e-9 || fabs(c[0] - cx) > 1e-6 || fabs(c[1] - cy) > 1e-6 || rest > 1e-9) {
            fail++; printf("VIEWEL743: Drehung breit rc=%d th=%.5f c=%.4f,%.4f rest=%.2e\n", rc, th, c[0], c[1], rest); }
        lh_rot_mat(-t0, sy / sx, c[0], c[1], Y); /* zurueckdrehen = Vorlage */
        for (q = 0; q < 4; q++) {
            const double x = bx[q] * Y[0] + by[q] * Y[4] + Y[12], y = bx[q] * Y[1] + by[q] * Y[5] + Y[13];
            n++; if (fabs(x - ax[q]) > 1e-9 || fabs(y - ay[q]) > 1e-9) { fail++; printf("VIEWEL743: lh_rot_mat Bezug %d daneben\n", q); }
        }
        for (q = 0; q < 4; q++) { bx[q] = ax[q] + 0.1; by[q] = ay[q]; }
        n++; if (lh_rigid_rot(ax, ay, bx, by, 64.0, 64.0, &th, c, &rest) != 2 || fabs(th) > 1e-9) { fail++; printf("VIEWEL743: Verschiebung als Drehung\n"); }
        for (q = 0; q < 4; q++) { bx[q] = ax[q] * 1.2; by[q] = ay[q] * 1.2; }
        n++; if (lh_rigid_rot(ax, ay, bx, by, 64.0, 64.0, &th, c, &rest) == 0 || rest < 0.05) { fail++; printf("VIEWEL743: Streckung starr (rest %.4f)\n", rest); }
    }
    /* (b) 0..29 schwenken (Gier +-0,069 je 6 Ticks), 30..49 nicken, 50..69 schwenken; jeder 5. Tick Ziffernwechsel der Leiste */
    for (i = 0; i < 70; i++) {
        const double day = (i < 30 || i >= 50) ? ((i / 6) % 2 ? -0.069 : 0.069) : 0.0;
        const double dap = (i >= 30 && i < 50) ? ((i / 4) % 2 ? -0.05 : 0.05) : 0.0;
        const unsigned short vpa[4] = { 0, 128, 512, 256 }, vpb[4] = { 0, 0, 128, 128 }, vpc[4] = { 0, 0, 512, 512 };
        double d[4], z[4] = { 0.0, 0.0, 0.0, 0.0 }, kk = 0.0, ax[4], ay[4], bx[4], by[4];
        int f[3], cmp = (i % 5) != 4;
        yaw += day; pit += dap;
        /* weltfeste Marke (Kennung C): waagerecht 1,75 je rad, nur beim Schwenken - stoert die Eichung der Leiste nicht */
        for (q = 0; q < 4; q++) { d[q] = km * day; }
        (void)lh_cal_step(&cs[0], 0xC, vpc, d, 0.0, day, 6);
        { /* Gegenprobe (d): ein Faktor je Achse, Marke und Leiste abwechselnd */
            const int r1 = lh_scale_step(&one, d, 0.0, day, one.n > 0, 6);
            double dt[4];
            for (q = 0; q < 4; q++) { dt[q] = k * day; }
            (void)r1; (void)lh_scale_step(&one, dt, 0.0, day, 1, 6);
            if (one.n >= 6) { one_conf++; }
        }
        /* Gier-Leiste (Kennung A) */
        f[0] = f[1] = f[2] = -1;
        if (cmp) {
            for (q = 0; q < 4; q++) { d[q] = k * day; }
            (void)lh_cal_step(&cs[0], 0xA, vpa, d, 0.0, day, 6); (void)lh_cal_step(&cs[1], 0xA, vpa, z, 0.0, dap, 6);
            f[0] = lh_cal_follow(&cs[0], 0xA, vpa, d, 0.0, day, 6, &kk); f[1] = lh_cal_follow(&cs[1], 0xA, vpa, z, 0.0, dap, 6, &kk);
            f[2] = lh_cal_follow(&cs[2], 0xA, vpa, z, 0.0, day, 6, &kk); /* starr ohne Drehung */
        }
        ctape = vcls_next(f[0], f[1], f[2], ctape);
        /* Nick-Leiter (Kennung A) */
        f[0] = f[1] = f[2] = -1;
        if (cmp) {
            for (q = 0; q < 4; q++) { d[q] = kp * dap; }
            (void)lh_cal_step(&cs[0], 0xA, vpa, z, fabs(d[0]), day, 6); (void)lh_cal_step(&cs[1], 0xA, vpa, d, 0.0, dap, 6);
            f[0] = lh_cal_follow(&cs[0], 0xA, vpa, z, fabs(d[0]), day, 6, &kk); f[1] = lh_cal_follow(&cs[1], 0xA, vpa, d, 0.0, dap, 6, &kk);
            f[2] = lh_cal_follow(&cs[2], 0xA, vpa, z, 0.0, day, 6, &kk);
        }
        clad = vcls_next(f[0], f[1], f[2], clad);
        /* Kegel der Karte (Kennung B): Linie von der Mitte, Winkel cone_a + kc * Gier */
        for (q = 0; q < 4; q++) {
            ax[q] = q < 3 ? 0.0 : 1.56 * cos(cone_a + kc * (yaw - day)); ay[q] = q < 3 ? 0.0 : 1.56 * sin(cone_a + kc * (yaw - day));
            bx[q] = q < 3 ? 0.0 : 1.56 * cos(cone_a + kc * yaw); by[q] = q < 3 ? 0.0 : 1.56 * sin(cone_a + kc * yaw);
        }
        f[0] = f[1] = f[2] = -1;
        rc = lh_rigid_rot(ax, ay, bx, by, 64.0, 64.0, &th, c, &rest);
        if (rc) {
            for (q = 0; q < 4; q++) { d[q] = th; }
            (void)lh_cal_step(&cs[2], 0xB, vpb, d, rest, day, 6);
            f[2] = lh_cal_follow(&cs[2], 0xB, vpb, d, rest, day, 6, &kk);
            if (f[2] == 1 && rc != 1) { f[2] = -1; }
        }
        ccone = vcls_next(f[0], f[1], f[2], ccone);
        if (i >= 10 && i < 30 && vcls_code(ctape) != 1) { bad_tape++; }
        if (ctape.r || ctape.y || clad.x) { bad_lad += clad.x; bad_tape += ctape.r || ctape.y; }
        if (i >= 10 && i < 30 && vcls_code(ccone) != 3) { bad_cone++; }
        if (i >= 50 && day != 0.0 && ccone.r) { /* (c) Zwischenbild: Vorgriff 5 Ticks, Phase 0,5 */
            const double lead = 5.0 * day, Y0 = 0.0;
            double Y[16], x, y, sx_ = 1.56 * cos(cone_a + kc * (yaw + lead)), sy_ = 1.56 * sin(cone_a + kc * (yaw + lead));
            lh_rot_mat(kk * lead, 1.0, c[0], c[1], Y);
            x = bx[3] * Y[0] + by[3] * Y[4] + Y[12]; y = bx[3] * Y[1] + by[3] * Y[5] + Y[13];
            err_new = fmax(err_new, hypot(x - sx_, y - sy_));
            err_old = fmax(err_old, hypot(bx[3] - sx_, by[3] - sy_) + Y0);
        }
    }
    n++; if (lh_cal_k(&cs[0], 6, &rc) == 0.0) { fail++; printf("VIEWEL743: keine Gier-Eichung\n"); }
    {
        int nk = 0, j, has_t = 0, has_m = 0;
        for (j = 0; j < LH_CAL_N; j++) {
            if (cs[0].c[j].s.n >= 6) { nk++; has_t |= fabs(cs[0].c[j].s.k - k) < 1e-6; has_m |= fabs(cs[0].c[j].s.k - km) < 1e-6; }
        }
        n++; if (nk != 2 || !has_t || !has_m) { fail++; printf("VIEWEL743: Gier-Eichungen %d (Leiste %d, Marke %d)\n", nk, has_t, has_m); }
    }
    n++; if (fabs(lh_cal_k(&cs[1], 6, &rc) - kp) > 1e-6) { fail++; printf("VIEWEL743: Nick-Eichung %.4f\n", lh_cal_k(&cs[1], 6, &rc)); }
    n++; if (fabs(lh_cal_k(&cs[2], 6, &rc) - kc) > 1e-6) { fail++; printf("VIEWEL743: Dreh-Eichung %.4f\n", lh_cal_k(&cs[2], 6, &rc)); }
    n++; if (bad_tape) { fail++; printf("VIEWEL743: Gier-Leiste %d Ticks falsch eingestuft\n", bad_tape); }
    n++; if (bad_lad) { fail++; printf("VIEWEL743: Nick-Leiter %d Ticks als Gier-Element\n", bad_lad); }
    n++; if (bad_cone) { fail++; printf("VIEWEL743: Kegel %d Ticks nicht als Dreh-Element\n", bad_cone); }
    n++; if (vcls_code(clad) != 2) { fail++; printf("VIEWEL743: Nick-Leiter am Ende %d statt Nick-Element\n", vcls_code(clad)); }
    n++; if (err_new > 1e-6) { fail++; printf("VIEWEL743: Kegel im Zwischenbild %.5f neben dem Soll\n", err_new); }
    n++; if (err_old < 0.3) { fail++; printf("VIEWEL743: Gegenprobe ohne Regel zu klein %.4f\n", err_old); }
    n++; if (one_conf) { fail++; printf("VIEWEL743: Gegenprobe ein Faktor je Achse trotzdem bestaetigt (%d)\n", one_conf); }
    { /* (f) weltfestes 2D-Element (Querbalken am Fadenkreuz der 2. Generation, W743): Bildpunkt eines fernen Weltpunkts unter
       * reiner Kameradrehung (Gier 0,05, Nicken 0,08 je Tick, Brennweite 1,75 wie LoC): lh_world_follow erkennt ihn (1), ein
       * ruhender HUD-Zug folgt nicht (0); die Abbildung E (= Sicht-Korrektur C der Welt fuer diesen Schritt) trifft den Punkt
       * abseits der Mitte genau, die lineare Naeherung k * Winkel (Sicht-Skala) nicht. */
        double VA[16], VB[16], Ai[16], E[16], ax[4], ay[4], bx[4], by[4], sx[4], sy[4], p[2], errE = 0.0, errL = 0.0;
        const double dir[4][3] = { { 0.20, 0.23, 1.0 }, { 0.22, 0.23, 1.0 }, { 0.24, 0.231, 1.0 }, { 0.26, 0.232, 1.0 } };
        int r, k2, j2;
        for (k2 = 0; k2 < 2; k2++) { /* VP = Ry(gier) Rx(nick) P, Zeilenvektor; Auge im Ursprung */
            const double yw = k2 ? 0.05 : 0.0, pt = k2 ? 0.08 : 0.0, f = 1.75, zn = 1.0, zf = 50000.0;
            double R[16], P[16], *V = k2 ? VB : VA, cy = cos(yw), sy_ = sin(yw), cp = cos(pt), sp_ = sin(pt);
            memset(R, 0, sizeof R); memset(P, 0, sizeof P);
            /* Spalten = Kameraachsen in der Welt: rechts, oben, vorn (vorn nach Gier um y, dann Nicken) */
            R[0] = cy; R[4] = 0.0; R[8] = -sy_;
            R[1] = sy_ * sp_; R[5] = cp; R[9] = cy * sp_;
            R[2] = sy_ * cp; R[6] = -sp_; R[10] = cy * cp; R[15] = 1.0;
            P[0] = f; P[5] = f; P[10] = zf / (zf - zn); P[11] = 1.0; P[14] = -zn * zf / (zf - zn);
            icm_mul(V, R, P);
        }
        n++; if (!icm_inv(Ai, VA)) { fail++; printf("VIEWEL743: Kamera nicht invertierbar\n"); }
        icm_mul(E, Ai, VB);
        for (q = 0; q < 4; q++) {
            double cA[4], cB[4];
            for (j2 = 0; j2 < 4; j2++) {
                cA[j2] = dir[q][0] * 1000.0 * VA[j2] + dir[q][1] * 1000.0 * VA[4 + j2] + dir[q][2] * 1000.0 * VA[8 + j2] + VA[12 + j2];
                cB[j2] = dir[q][0] * 1000.0 * VB[j2] + dir[q][1] * 1000.0 * VB[4 + j2] + dir[q][2] * 1000.0 * VB[8 + j2] + VB[12 + j2];
            }
            ax[q] = cA[0] / cA[3]; ay[q] = cA[1] / cA[3]; bx[q] = cB[0] / cB[3]; by[q] = cB[1] / cB[3];
            sx[q] = ax[q]; sy[q] = ay[q];
            if (lh_clip_map(E, ax[q], ay[q], 0.999, p)) { errE = fmax(errE, hypot(p[0] - bx[q], p[1] - by[q])); }
        }
        r = lh_world_follow(ax, ay, bx, by, E);
        n++; if (r != 1) { fail++; printf("VIEWEL743: weltfester Zug nicht erkannt (%d)\n", r); }
        n++; if (lh_world_follow(ax, ay, sx, sy, E) != 0) { fail++; printf("VIEWEL743: ruhender Zug als weltfest\n"); }
        n++; if (errE > 1e-6) { fail++; printf("VIEWEL743: Abbildung E %.6f neben dem Weltpunkt\n", errE); }
        {
            double best = 9.0, sgx, sgy; /* lineare Naeherung mit dem besten Vorzeichen je Achse */
            for (sgx = -1.0; sgx <= 1.0; sgx += 2.0) {
                for (sgy = -1.0; sgy <= 1.0; sgy += 2.0) {
                    double e = 0.0;
                    for (q = 0; q < 4; q++) { e = fmax(e, hypot(ax[q] + sgx * 1.75 * 0.05 - bx[q], ay[q] + sgy * 1.75 * 0.08 - by[q])); }
                    best = fmin(best, e);
                }
            }
            errL = best;
        }
        n++; if (errL < 0.005) { fail++; printf("VIEWEL743: Gegenprobe lineare Naeherung zu klein %.4f\n", errL); }
        printf("VIEWEL743 (f): weltfester Zug, Abbildung E Rest %.2e, lineare Naeherung %.4f NDC\n", errE, errL);
    }
    { /* (g) Bestaetigung je Kennung (lh_w2d_note): Querbalken 6-mal "folgt" -> bestaetigt, danach Zielarm und Sicht gegeneinander
       * (kein Mass): der Zug bleibt weltfest; ein ruhender Zug derselben Kennung widerspricht (folgt nicht) und wird nie weltfest;
       * vor der Bestaetigung setzt "folgt nicht" zurueck. W750: Entscheidung je Zug mit eigener Messung ueber die Partnerkette
       * (lh_w2d_class/lh_w2d_own) - dieselbe Regel wie im Bildweg. */
        lh_w2d_set_t ws;
        const unsigned short vpw[4] = { 0, 0, 512, 512 };
        int bar = 0, stat = 0, flips = 0, conf = 0, stat_bad = 0, own_b = 0, own_s = 0, cs2;
        memset(&ws, 0, sizeof ws);
        n++; if (lh_w2d_note(&ws, 0xE, vpw, 1, 6) || lh_w2d_note(&ws, 0xE, vpw, 0, 6)) { fail++; printf("VIEWEL743: Bestaetigung zu frueh\n"); }
        for (i = 0; i < 40; i++) {
            const int fb = i < 6 ? 1 : (i % 2 ? -1 : 1), fs = i < 6 ? -1 : 0; /* Balken: folgt / kein Mass; ruhender Zug: widerspricht, sobald die Kamera dreht */
            int nb;
            conf = lh_w2d_note(&ws, 0xE, vpw, fb, 6);
            nb = lh_w2d_class(fb, own_b, conf);
            own_b = lh_w2d_own(fb, own_b);
            if (i >= 6 && nb != bar) { flips++; }
            bar = nb;
            cs2 = lh_w2d_note(&ws, 0xE, vpw, fs, 6);
            stat = lh_w2d_class(fs, own_s, cs2);
            own_s = lh_w2d_own(fs, own_s);
            if (i < 6) { stat = 0; } /* noch keine Drehung gesehen: ohne eigene Messung gilt die (reine) Kennung - Grenze, s. (h) */
            if (stat) { stat_bad++; }
        }
        n++; if (!conf || !bar || flips) { fail++; printf("VIEWEL743: Querbalken nicht stabil weltfest (bestaetigt %d, Wechsel %d)\n", conf, flips); }
        n++; if (stat_bad) { fail++; printf("VIEWEL743: ruhender Zug derselben Kennung weltfest (%d)\n", stat_bad); }
        { /* (h) W750 Drehbeginn aus Ruhe mit Instant look (#236): die Kamera der Listen ruht (kein Mass, f = -1), die gezeigte Sicht
           * dreht schon. Die Kennung ist nach (g) gemischt (der feste Zug widersprach nach der Bestaetigung). Soll: der Balken bleibt
           * weltfest (eigene Messung folgte), der feste Zug bleibt im Bild fest (eigene Messung widersprach) - auch mit
           * abgerissener Partnerkette (keine eigene Messung, gemischte Kennung). Gegenprobe alte Regel (conf && f != 0): fest
           * gehaltener Zug wird weltfest = wandert mit der gezeigten Sicht und springt zurueck, sobald die simulierte folgt. */
            int bad_h = 0, old_h = 0, k2, cf;
            const int fm = -1; /* kein Mass */
            for (k2 = 0; k2 < 12; k2++) {
                cf = lh_w2d_note(&ws, 0xE, vpw, fm, 6);
                if (cf != 2) { bad_h++; }
                if (!lh_w2d_class(fm, own_b, cf)) { bad_h++; }  /* Balken mit eigener Messung "folgt" */
                if (lh_w2d_class(fm, own_s, cf)) { bad_h++; }   /* fester Zug mit eigener Messung "widerspricht" */
                if (lh_w2d_class(fm, 0, cf)) { bad_h++; }       /* fester Zug, Partnerkette abgerissen, Kennung gemischt */
                own_b = lh_w2d_own(fm, own_b); own_s = lh_w2d_own(fm, own_s);
                if (cf && fm != 0) { old_h++; }                  /* alte Regel: jeder Zug der Kennung weltfest */
            }
            n++; if (bad_h) { fail++; printf("VIEWEL750: Drehbeginn aus Ruhe falsch eingestuft (%d)\n", bad_h); }
            n++; if (old_h != 12) { fail++; printf("VIEWEL750: Gegenprobe alte Regel nimmt den festen Zug nicht (%d)\n", old_h); }
            n++; if (own_b != 1 || own_s != 2) { fail++; printf("VIEWEL750: eigene Messung ueber Ruhe verloren (%d/%d)\n", own_b, own_s); }
        }
        { /* (h2) reine Kennung (nie widersprochen): ein neuer Zug ohne eigene Messung gilt wie seine Kennung; unbestaetigt nie */
            lh_w2d_set_t w2;
            const unsigned short vpq[4] = { 0, 0, 640, 480 };
            int k2;
            memset(&w2, 0, sizeof w2);
            for (k2 = 0; k2 < 5; k2++) { (void)lh_w2d_note(&w2, 0xF, vpq, 1, 6); }
            n++; if (lh_w2d_class(-1, 1, lh_w2d_note(&w2, 0xF, vpq, -1, 6))) { fail++; printf("VIEWEL750: unbestaetigte Kennung weltfest\n"); }
            (void)lh_w2d_note(&w2, 0xF, vpq, 1, 6);
            n++; if (lh_w2d_note(&w2, 0xF, vpq, -1, 6) != 1 || !lh_w2d_class(-1, 0, 1)) { fail++; printf("VIEWEL750: reine Kennung traegt neuen Zug nicht\n"); }
            n++; if (lh_w2d_class(0, 1, 1) || !lh_w2d_class(1, 2, 0)) { fail++; printf("VIEWEL750: eigene Messung dieses Ticks hat keinen Vorrang\n"); }
        }
    }
    { /* (i) W750 Zielmarken-Regel W394 beim An- und Auslaufen einer Drehung (#236, gemessen: MAIN-Beschriftung der 1. Generation,
       * texturiert, 6 Vertices, im Bild fest bei x +0,512, als Marke des Partners genommen und um gezeigt - simuliert verschoben).
       * Schritte der Bildlage a_j je Tick: Auslaufen 0,030 0,022 0,013 0,0076 0,0044 0,002 0, Ruhe, Anlaufen 0,003 0,008 0,02 0,03.
       * Soll: feste Beschriftung nie Marke (mit eigener Messung "widersprach" und ohne jede Messung); echte Beschriftung (folgt a_j)
       * bleibt ueber die kleinen Schritte Marke; Lock-On-Rahmen (untexturiert, 8 Vertices) ohne Messung wie W394 Marke, ein fester
       * 8er-Strich nach einem Widerspruch nicht mehr. Gegenprobe alte Regel (|d - e| < 0,012, texturiert erst ab |e| >= 0,004): nimmt
       * die feste Beschriftung bei 0,0076 und 0,0044 (Auslaufen) und 0,008 (Anlaufen). */
        static const double es[] = { 0.030, 0.022, 0.013, 0.0076, 0.0044, 0.002, 0.0, 0.0, 0.0, 0.003, 0.008, 0.02, 0.03 };
        const int ns = (int)(sizeof es / sizeof es[0]), jv = 1;
        unsigned own_fix = 0, own_tag = 0, own_bar = 0;
        int k2, bad_i = 0, old_i = 0, m;
        for (k2 = 0; k2 < ns; k2++) {
            /* feste Beschriftung (d = 0), mit eigener Messung ueber die Partnerkette */
            m = lh_mark_follow(0.0, 0.0, es[k2], 0.0);
            if (lh_mark_class(m, jv, own_fix, 0)) { bad_i++; }
            own_fix = lh_mark_own(m, jv, own_fix);
            /* dieselbe ohne jede eigene Messung (Partnerkette abgerissen) */
            if (lh_mark_class(m, jv, 0u, 0)) { bad_i++; }
            /* echte Beschriftung (folgt a_j) */
            m = lh_mark_follow(es[k2], 0.0, es[k2], 0.0);
            if (k2 > 0 && !lh_mark_class(m, jv, own_tag, 0)) { bad_i++; }
            own_tag = lh_mark_own(m, jv, own_tag);
            /* fester 8er-Strich neben der Beschriftung (Vorgabe Lock-On-Rahmen) */
            m = lh_mark_follow(0.0, 0.0, es[k2], 0.0);
            if (k2 > 0 && lh_mark_class(m, jv, own_bar, 1)) { bad_i++; }
            own_bar = lh_mark_own(m, jv, own_bar);
            /* alte Regel fuer die feste Beschriftung */
            if (fabs(0.0 - es[k2]) < 0.012 && es[k2] >= 0.004) { old_i++; }
        }
        n++; if (bad_i) { fail++; printf("VIEWEL750: Zielmarken-Regel beim An-/Auslaufen falsch (%d)\n", bad_i); }
        n++; if (old_i != 3) { fail++; printf("VIEWEL750: Gegenprobe alte Marken-Regel nimmt die feste Beschriftung %d-mal (Soll 3)\n", old_i); }
        n++; if (!lh_mark_class(-1, jv, 0u, 1) || lh_mark_class(-1, jv, 1u + 3u, 1) || own_fix != LH_MK_FIX || own_tag != 1u + jv) {
            fail++; printf("VIEWEL750: Vorgabe/eigene Messung der Marken falsch (%u/%u)\n", own_fix, own_tag); }
    }
    { /* (e) Querbalken am Fadenkreuz (2. Generation): folgt Gier (waagerecht 1,76) UND Nicken (senkrecht -1,75); 0..19 schwenken,
       * 20..39 nicken, 40..59 diagonal. Quer = Ungleichheit der Bezuege (starr), nicht die Bewegung quer: beide Achsen eingestuft,
       * Lage im diagonalen Zwischenbild = Soll. Gegenprobe W741-Quermass (groesster Schritt quer): diagonal kein Mass. */
        lh_calset_t cq[2];
        lh_vcls_t cb = { 0, 0, 0 };
        const unsigned short vpd[4] = { 0, 0, 512, 512 };
        const double kq = 1.76, kqp = -1.75;
        int bad_b = 0, old_meas = 0, diag_n = 0;
        double err_b = 0.0;
        memset(cq, 0, sizeof cq);
        for (i = 0; i < 60; i++) {
            const double day = (i < 20 || i >= 40) ? ((i / 5) % 2 ? -0.05 : 0.05) : 0.0;
            const double dap = (i >= 20) ? ((i / 4) % 2 ? -0.04 : 0.04) : 0.0;
            double dx[4], dy[4], kx = 0.0, ky = 0.0;
            int fx, fy;
            for (q = 0; q < 4; q++) { dx[q] = kq * day; dy[q] = kqp * dap; }
            (void)lh_cal_step(&cq[0], 0xD, vpd, dx, 0.0, day, 6); (void)lh_cal_step(&cq[1], 0xD, vpd, dy, 0.0, dap, 6);
            fx = lh_cal_follow(&cq[0], 0xD, vpd, dx, 0.0, day, 6, &kx); fy = lh_cal_follow(&cq[1], 0xD, vpd, dy, 0.0, dap, 6, &ky);
            cb = vcls_next(fx, fy, -1, cb);
            if (i >= 40) {
                diag_n++;
                if (vcls_code(cb) != 4) { bad_b++; }
                if (lh_follow(dx, fabs(dy[0]), day, kq) == 1) { old_meas++; } /* W741: quer = groesster Schritt quer */
                if (fx == 1 && fy == 1) { err_b = fmax(err_b, hypot(kx * 5.0 * day - kq * 5.0 * day, ky * 5.0 * dap - kqp * 5.0 * dap)); }
            }
        }
        n++; if (bad_b) { fail++; printf("VIEWEL743: Querbalken diagonal %d von %d Ticks nicht auf beiden Achsen\n", bad_b, diag_n); }
        n++; if (err_b > 1e-6) { fail++; printf("VIEWEL743: Querbalken im diagonalen Zwischenbild %.5f neben dem Soll\n", err_b); }
        n++; if (old_meas) { fail++; printf("VIEWEL743: Gegenprobe W741-Quermass misst diagonal trotzdem (%d)\n", old_meas); }
    }
    printf("VIEWEL743 (W743): %d Faelle (starre Drehung, Eichungen je Art und Kennung, Kegel im Zwischenbild; Gegenprobe ohne Regel "
           "%.3f NDC, ein Faktor je Achse nie bestaetigt): %d Fehler\n", n, err_old, fail);
    g_fail += fail;
}

/* W653 (#198/#195): Partner-Paar im ruhenden Bezugsraum (icm_pair_rel, ip_pair_rest). Eigener Waffenarm, der mit der Kamera
 * faehrt (Kamera 0,9 vor, 2 Grad gedreht) und sich zugleich gegen sie dreht (Zielen 4 Grad): Bezuege an der Augenebene -
 * der Bildweg (NDC wie ip_plausible) verwirft das Paar, der Weg im Kameraraum ist klein -> R1. R1 trifft die Mitte, R2 im
 * Weltraum (vorher) liegt um den Kamera-Schritt daneben (Saegezahn). Welt ruhend/bewegt -> Weltraum klein. Fremde Instanz
 * (gleiches Netz 3 Einheiten daneben) und Teleport -> in beiden Raeumen gross, verworfen. */
static void ch_roty(double R[16], double deg, double px, double pz)
{
    double t = deg * 3.14159265358979 / 180.0, c = cos(t), s = sin(t), A[16], B[16], C[16];
    ch_trans(A, -px, 0.0, -pz);
    memset(B, 0, sizeof B); B[0] = c; B[2] = s; B[5] = 1.0; B[8] = -s; B[10] = c; B[15] = 1.0;
    icm_mul(C, A, B);
    ch_trans(A, px, 0.0, pz);
    icm_mul(R, C, A);
}
static void test_pairrest(void)
{
    static const double P[16] = { 1.2, 0, 0, 0,  0, 1.6, 0, 0,  0, 0, 1.0005, 1,  0, 0, -0.5, 0 };
    /* Arm: Schulter neben/hinter dem Auge bis Rohrende vorn (Kameraraum, Einheiten ~ m) */
    static const double pts[4][4] = { { 0.6, -0.5, -0.3, 1 }, { 0.55, -0.45, 0.02, 1 }, { 0.45, -0.42, 1.2, 1 }, { 0.3, -0.4, 2.5, 1 } };
    double VPa[16], VPb[16], Ai[16], D[16], K[16], Dt[16], E[16], Va[16], Vai[16], Vb[16], Vbi[16], W[16], Wa[16], Wb[16];
    double Ma[16], Mb[16], X[16], Y[16], M1[16], M2[16], cc[4], ck[4], ct[4];
    float c0[4][4], c1[4][4];
    double rel, e_r1 = 0.0, e_r2 = 0.0;
    int n = 0, fail = 0, q, k, cs, fr;
    ch_cam(VPa, 0.0, 0.0, 0.0);
    ch_cam(VPb, 0.0, 0.9, 2.0);
    icm_inv(Ai, VPa); icm_mul(D, Ai, VPb);
    bb_view(Va, 0.0, 0.0, 0.0); icm_inv(Vai, Va);
    bb_view(Vb, 0.0, 0.9, 2.0); icm_inv(Vbi, Vb);
    for (cs = 0; cs < 5; cs++) { /* 0 Arm am Auge + Zielen, 1 Welt ruhend, 2 Welt bewegt, 3 fremde Instanz, 4 Teleport */
        if (cs == 0) { /* Kameraraum: Arm um die Schulter gedreht; Welt = Kameraraum * V^-1 */
            ch_roty(X, 0.0, 0.6, 0.0); icm_mul(Wa, X, Vai);
            ch_roty(X, 4.0, 0.6, 0.0); icm_mul(Wb, X, Vbi);
        } else {
            ch_trans(Wa, 0.5, 0.0, 4.0);
            ch_trans(Wb, cs == 2 ? 0.8 : cs == 3 ? 3.5 : cs == 4 ? 40.0 : 0.5, 0.0, cs == 2 ? 4.3 : cs == 4 ? -30.0 : 4.0);
        }
        icm_mul(Ma, Wa, VPa); icm_mul(Mb, Wb, VPb);
        for (q = 0; q < 4; q++) {
            ch_clip(pts[q], Ma, cc); for (k = 0; k < 4; k++) { c0[q][k] = (float)cc[k]; }
            ch_clip(pts[q], Mb, cc); for (k = 0; k < 4; k++) { c1[q][k] = (float)cc[k]; }
        }
        rel = icm_pair_rel((const float (*)[4])c0, (const float (*)[4])c1, D, &fr);
        n++;
        if ((rel <= 0.2) != (cs <= 2)) { fail++; printf("PAIRREST Fall %d: Weg %.3f falsch eingestuft\n", cs, rel); }
        n++;
        if (cs <= 2 && fr != (cs == 0)) { fail++; printf("PAIRREST Fall %d: Bezugsraum %d falsch\n", cs, fr); }
        if (cs == 0) { n++; if (icm_ndc_step_ok((const float (*)[4])c0, (const float (*)[4])c1, 0.5f)) { fail++; printf("PAIRREST: Bildweg verwirft den Arm nicht\n"); } }
    }
    /* Arm zur Phase t = 0,5: wahre Lage (Kameraraum halb gedreht, Kamera K) gegen R1 und R2 im Weltraum (mvp_N * D_t) */
    n++; if (!icm_disp(VPa, VPb, 0.5, K, Dt, E)) { fail++; }
    ch_roty(X, 0.0, 0.6, 0.0); icm_mul(Wa, X, Vai); icm_mul(Ma, Wa, VPa);
    ch_roty(X, 4.0, 0.6, 0.0); icm_mul(Wb, X, Vbi); icm_mul(Mb, Wb, VPb);
    icm_mul(M1, Mb, Dt); icm_mul(M2, Ma, E); /* R1: lerp(mvp_N-1 * E, mvp_N * D) */
    for (k = 0; k < 16; k++) { Y[k] = 0.5 * (M1[k] + M2[k]); }
    for (k = 0; k < 16; k++) { W[k] = 0.5 * (Wa[k] + Wb[k]); }
    icm_mul(X, W, K); /* Soll: Objekt-Lerp in der Welt, Kamera K */
    ch_clip(pts[2], X, ct); ch_clip(pts[2], Y, cc); ch_clip(pts[2], M1, ck); /* Rohrmitte 1,2 vor dem Auge */
    e_r1 = ch_ndc_err(ct, cc); e_r2 = ch_ndc_err(ct, ck);
    n++; if (e_r1 > 1e-4) { fail++; printf("PAIRREST: R1 neben dem Soll (%.4f NDC)\n", e_r1); }
    n++; if (e_r2 < 0.05) { fail++; printf("PAIRREST: Gegenprobe R2 zu klein (%.4f NDC)\n", e_r2); }
    printf("PAIRREST (W653): %d Faelle (Arm am Auge + Zielen / Welt ruhend / bewegt / fremde Instanz / Teleport; Rohrmitte t=0,5: R1 %.4f, "
           "R2 im Weltraum %.3f NDC): %d Fehler\n", n, e_r1, e_r2, fail);
    g_fail += fail;
}

/* W721: Testkamera fuer AUGE (W675) und EYE721: Sichtraum (x, y, d) mit Clip = (x, y, d - 0,1, d) - Nahebene bei d = 0,1
 * (Clip-z = 0), w = Sichttiefe; Kamera-Schritt N-1 -> N = Fahrt s entlang der Sicht und Gierung th. */
static void e721_cam(double M[16], double th, double s) /* Clip N-1 -> Clip N fuer in der Welt ruhende Punkte */
{
    double P[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, -0.1, 0 }, Pi[16], T[16], X[16];
    const double c = cos(th), sn = sin(th);
    double R[16] = { c, 0, -sn, 0, 0, 1, 0, 0, sn, 0, c, 0, 0, 0, 0, 1 };
    int k;
    memcpy(T, R, sizeof T);
    for (k = 0; k < 3; k++) { T[12 + k] = -s * R[8 + k]; } /* (q - (0, 0, s)) * R */
    icm_inv(Pi, P); icm_mul(X, Pi, T); icm_mul(M, X, P);
}
static void e721_pt(float c[4][4], double x, double z) /* 4 Bezuege (x + 0,1 k, 0, z) im Sichtraum als Clip */
{
    int k;
    for (k = 0; k < 4; k++) { c[k][0] = (float)(x + 0.1 * k); c[k][1] = 0.0f; c[k][2] = (float)(z - 0.1); c[k][3] = (float)z; }
}
static void e721_mul(float o[4][4], const float c[4][4], const double M[16])
{
    int q, j;
    for (q = 0; q < 4; q++) { for (j = 0; j < 4; j++) { o[q][j] = (float)(c[q][0] * M[j] + c[q][1] * M[4 + j] + c[q][2] * M[8 + j] + c[q][3] * M[12 + j]); } }
}
static int e721_path_front(const float ca[4][4], const float cn[4][4], const double E1[16]) /* Bahn wie die Wiedergabe (icm_disp) */
{
    double I[16], K[16], D[16], E[16];
    float a[4][4], b[4][4];
    int k, q, it;
    for (k = 0; k < 16; k++) { I[k] = (k % 5 == 0) ? 1.0 : 0.0; }
    for (it = 1; it < 1000; it++) {
        const double t = it / 1000.0;
        if (!icm_disp(I, E1, t, K, D, E)) { return -1; } /* VP_N-1 = I (Clip N-1 als Bezug), VP_N = E1 */
        e721_mul(a, ca, E); e721_mul(b, cn, D);
        for (q = 0; q < 4; q++) {
            if (a[q][ICM_NEAR_COL] + t * (b[q][ICM_NEAR_COL] - a[q][ICM_NEAR_COL]) > 1e-6f && ca[q][ICM_NEAR_COL] <= 1e-6f &&
                cn[q][ICM_NEAR_COL] <= 1e-6f) { return 1; }
        }
    }
    return 0;
}
/* W674 CAM-CONSOLIDATE: jede Schwelle des Kamera-Modells (render_interp_cam.h, KONZEPT_KAMERA_MODELL Abschnitt 22) beidseitig an
 * ihrer Grenze - knapp innen gilt die Regel, knapp aussen nicht. Konstruktion: 4 Bezugspunkte c1 = (0, 0, 0, 1) in Tick N, der
 * Vortick c0 um ex in Clip-x verschoben (Weg im Kameraraum ex je Punkt), Kamera-Schritt D = Clip-Verschiebung x += a * w (ein in
 * der Welt ruhender Punkt laege bei c0 * D): ec = 4 |ex|, ew = 4 |ex + a|, sc = 4, Restweg im Bild |ex + a| NDC. */
static void cr_pts(float c0[4][4], float c1[4][4], double ex, double w0)
{
    int q;
    for (q = 0; q < 4; q++) {
        c1[q][0] = 0.0f; c1[q][1] = 0.0f; c1[q][2] = 0.0f; c1[q][3] = 1.0f;
        c0[q][0] = (float)(ex * w0); c0[q][1] = 0.0f; c0[q][2] = 0.0f; c0[q][3] = (float)w0;
    }
}
static void cr_shift(double D[16], double ax, double ay)
{
    int k;
    for (k = 0; k < 16; k++) { D[k] = (k % 5 == 0) ? 1.0 : 0.0; }
    D[12] = ax; D[13] = ay; /* Zeilenvektor: x' = x + ax * w */
}
static void test_camrules(void)
{
    float c0[4][4], c1[4][4], mvp[16];
    double D[16], Di[16], VPa[16], VPb[16], VPi[16], d;
    icm_rest_t r;
    int n = 0, fail = 0, fr, k;
#define CR(cond, msg) do { n++; if (!(cond)) { fail++; printf("CAMRULES %s\n", msg); } } while (0)
    /* ICM_MAXJUMP: Kamera-Schritt der Listen (Fernpunkte) knapp unter / ueber 0,5 NDC; Punkte hinter der Kamera; NaN */
    cr_shift(VPa, 0.0, 0.0);
    cr_shift(D, 0.49, 0.0); icm_inv(VPb, D);
    CR(icm_plausible(VPa, VPb), "MAXJUMP 0,49 NDC verworfen");
    cr_shift(D, 0.51, 0.0); icm_inv(VPb, D);
    CR(!icm_plausible(VPa, VPb), "MAXJUMP 0,51 NDC angenommen");
    cr_shift(D, 0.0, -0.51); icm_inv(VPb, D);
    CR(!icm_plausible(VPa, VPb), "MAXJUMP 0,51 NDC senkrecht angenommen");
    cr_shift(D, 0.0, 0.0); D[15] = -1.0; icm_inv(VPb, D);
    CR(!icm_plausible(VPa, VPb), "MAXJUMP Probepunkte hinter der Kamera angenommen");
    cr_shift(D, 0.3, 0.0);
    CR(fabs(icm_probe_dev(D, NULL, ICM_PROBE_Z) - 0.3) < 1e-12, "probe_dev Verschiebung");
    D[12] = (double)NAN;
    CR(icm_probe_dev(D, NULL, ICM_PROBE_Z) >= 1e9, "probe_dev NaN nicht verworfen");
    /* ICM_KFIX_CAM / ICM_KFIX_RATIO / ICM_KFIX_MOVE (am Auge fest) */
    cr_shift(D, 0.1, 0.0);
    cr_pts(c0, c1, 0.0049, 1.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(icm_rest_kfix(&r), "KFIX_CAM 0,49 % nicht am Auge fest");
    cr_pts(c0, c1, 0.0051, 1.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(!icm_rest_kfix(&r), "KFIX_CAM 0,51 % am Auge fest");
    cr_shift(D, 0.0125, 0.0); /* ec 0,016, ew 0,066: ec < 1/4 ew */
    cr_pts(c0, c1, 0.004, 1.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(icm_rest_kfix(&r), "KFIX_RATIO knapp innen verworfen");
    cr_shift(D, 0.0115, 0.0); /* ew 0,062: ec >= 1/4 ew */
    icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(!icm_rest_kfix(&r), "KFIX_RATIO knapp aussen angenommen");
    cr_pts(c0, c1, 0.0, 1.0);
    cr_shift(D, 0.0021, 0.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(icm_rest_kfix(&r), "KFIX_MOVE Kamera bewegt 0,21 % nicht erkannt");
    cr_shift(D, 0.0019, 0.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(!icm_rest_kfix(&r), "KFIX_MOVE Kamera steht (0,19 %) als am Auge fest");
    CR(icm_cam_rest((const float (*)[4])c0, (const float (*)[4])c1, D) == icm_rest_kfix(&r), "icm_cam_rest != Regel");
    /* ICM_PAIR_REL: Weg im ruhigeren Bezugsraum 0,199 / 0,201; Bezugsraum Kamera bzw. Welt */
    cr_shift(D, 1.0, 0.0);
    cr_pts(c0, c1, 0.199, 1.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(icm_rest_pair(&r, &fr) <= ICM_PAIR_REL && fr == 1, "PAIR_REL 0,199 (Kameraraum) verworfen");
    cr_pts(c0, c1, 0.201, 1.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(icm_rest_pair(&r, &fr) > ICM_PAIR_REL, "PAIR_REL 0,201 angenommen");
    cr_shift(D, -0.5, 0.0); /* Welt ruhiger: ew = 4 |0,6 - 0,5| */
    cr_pts(c0, c1, 0.6, 1.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    d = icm_rest_pair(&r, &fr);
    CR(fabs(d - 0.1) < 1e-6 && fr == 0, "PAIR_REL Bezugsraum Welt");
    CR(fabs(icm_pair_rel((const float (*)[4])c0, (const float (*)[4])c1, D, NULL) - d) < 1e-12, "icm_pair_rel != Regel");
    /* ICM_RAW_NDC (gleiche Weltpunkte) und ICM_JUMP_NDC (Sprung-Zaehler); Augenebene */
    cr_shift(D, 0.0, 0.0);
    cr_pts(c0, c1, 0.019, 1.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(icm_rest_same_points(&r), "RAW_NDC 0,019 nicht dieselben Weltpunkte");
    cr_pts(c0, c1, 0.021, 1.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(!icm_rest_same_points(&r), "RAW_NDC 0,021 als dieselben Weltpunkte");
    cr_pts(c0, c1, 0.0, -1.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(!r.w_ok && !icm_rest_same_points(&r), "RAW_NDC w-Wechsel nicht verworfen");
    cr_pts(c0, c1, 0.009, 1.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(!(r.ndc_wv > ICM_JUMP_NDC), "JUMP_NDC 0,009 als Sprung");
    cr_pts(c0, c1, 0.011, 1.0); icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(r.ndc_wv > ICM_JUMP_NDC, "JUMP_NDC 0,011 kein Sprung");
    for (k = 0; k < 4; k++) { c1[k][0] = 1.5f; c0[k][0] = 1.511f; } /* ausserhalb des Bilds: kein sichtbarer Sprung */
    icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    CR(r.ndc_w > ICM_JUMP_NDC && !(r.ndc_wv > ICM_JUMP_NDC), "JUMP_NDC ausserhalb des Bilds gezaehlt");
    /* Bildweg (interp_maxjump, Standard 0,5; Vertex-Lerp/2D 0,3 * maxjump) */
    cr_pts(c0, c1, 0.49, 1.0);
    CR(icm_ndc_step_ok((const float (*)[4])c0, (const float (*)[4])c1, 0.5f), "Bildweg 0,49 verworfen");
    cr_pts(c0, c1, 0.51, 1.0);
    CR(!icm_ndc_step_ok((const float (*)[4])c0, (const float (*)[4])c1, 0.5f), "Bildweg 0,51 angenommen");
    cr_pts(c0, c1, 0.149, 1.0);
    CR(icm_ndc_step_ok((const float (*)[4])c0, (const float (*)[4])c1, 0.5f * 0.3f), "Bildweg 0,149 (0,3 x) verworfen");
    cr_pts(c0, c1, 0.151, 1.0);
    CR(!icm_ndc_step_ok((const float (*)[4])c0, (const float (*)[4])c1, 0.5f * 0.3f), "Bildweg 0,151 (0,3 x) angenommen");
    cr_pts(c0, c1, 0.0, 1.0); c0[2][3] = -1.0f;
    CR(!icm_ndc_step_ok((const float (*)[4])c0, (const float (*)[4])c1, 0.5f), "Bildweg w-Wechsel angenommen");
    cr_pts(c0, c1, 0.0, -1.0); for (k = 0; k < 4; k++) { c1[k][3] = -1.0f; }
    CR(icm_ndc_step_ok((const float (*)[4])c0, (const float (*)[4])c1, 0.5f), "Bildweg alle hinter dem Auge verworfen");
    /* W675 (#180) R2 nur, was vor dem Auge bleibt (icm_hold_reveals/icm_eye_reveal), seit W721 an der Nahebene (Clip-z, d = 0,1):
     * Kamera des Vorticks steht s = 1,3 hinter Tick N (Fahrt), Di = Schritt N -> N-1 (Sichttiefe + 1,3). */
    {
        double E1h[16];
        e721_cam(E1h, 0.0, 1.3); icm_inv(Di, E1h);
        e721_pt(c1, 0.0, -0.5);
        CR(icm_hold_reveals((const float (*)[4])c1, NULL, Di), "AUGE hinter dem Auge (0,5), Fahrt 1,3: nicht aufgedeckt");
        e721_pt(c1, 0.0, -2.0);
        CR(!icm_hold_reveals((const float (*)[4])c1, NULL, Di), "AUGE weit hinter dem Auge (2,0) als aufgedeckt");
        c1[2][2] = -1.19f - 0.1f; c1[2][3] = -1.19f;
        CR(icm_hold_reveals((const float (*)[4])c1, NULL, Di), "AUGE ein Bezug 1,19 hinter dem Auge (Nahebene 0,1) nicht aufgedeckt");
        c1[2][2] = -1.21f - 0.1f; c1[2][3] = -1.21f;
        CR(!icm_hold_reveals((const float (*)[4])c1, NULL, Di), "AUGE ein Bezug 1,21 hinter dem Auge aufgedeckt");
        e721_pt(c1, 0.0, 0.05);
        CR(icm_hold_reveals((const float (*)[4])c1, NULL, Di), "AUGE zwischen Auge und Nahebene (0,05): nicht aufgedeckt (W721)");
        e721_pt(c1, 0.0, -0.5); e721_pt(c0, 0.0, 0.8);
        CR(!icm_hold_reveals((const float (*)[4])c1, (const float (*)[4])c0, Di), "AUGE Partner im Vortick vor dem Auge: aufgedeckt");
        e721_pt(c1, 0.0, 5.0);
        CR(!icm_hold_reveals((const float (*)[4])c1, NULL, Di), "AUGE vor dem Auge als aufgedeckt");
        e721_pt(c1, 0.0, -0.5);
        for (k = 0; k < 16; k++) { Di[k] = (k % 5 == 0) ? 1.0 : 0.0; }
        CR(!icm_hold_reveals((const float (*)[4])c1, NULL, Di), "AUGE Kamera steht: aufgedeckt");
    }
    /* Schnitt-Erkennung (W91): > 4 unplausible Spruenge und > 1/4 der zuordenbaren */
    CR(!icm_cut(4u, 0u) && icm_cut(5u, 0u), "Schnitt: Mindestzahl 5");
    CR(icm_cut(5u, 14u) && !icm_cut(5u, 15u), "Schnitt: Anteil 1/4");
    /* ICM_AFFINE_TOL (Weltbezug) und ICM_VIEW_TOL (Himmel R3) */
    ch_cam(VPb, 0.0, 0.5, 3.0); icm_inv(VPi, VPb);
    for (k = 0; k < 16; k++) { Di[k] = (k % 5 == 0) ? 1.0 : 0.0; }
    Di[3] = 0.0199; icm_mul(D, Di, VPb); for (k = 0; k < 16; k++) { mvp[k] = (float)D[k]; }
    CR(icm_cam_rel(mvp, VPb, VPi) == 1, "AFFINE 0,0199 ohne Weltbezug");
    Di[3] = 0.0201; icm_mul(D, Di, VPb); for (k = 0; k < 16; k++) { mvp[k] = (float)D[k]; }
    CR(icm_cam_rel(mvp, VPb, VPi) != 1, "AFFINE 0,0201 mit Weltbezug");
    for (k = 0; k < 16; k++) { mvp[k] = (float)VPb[k]; }
    for (k = 0; k < 4; k++) { mvp[k * 4 + 2] = (float)(0.999 * VPb[k * 4 + 3]); }
    mvp[12] = (float)(VPb[12] + 0.5e-4 * (1.0 + fabs(VPb[12])));
    CR(icm_cam_rel(mvp, VPb, VPi) == 2, "VIEW_TOL 0,5e-4 kein Himmel");
    mvp[12] = (float)(VPb[12] + 2e-4 * (1.0 + fabs(VPb[12])));
    CR(!icm_same_view(mvp, VPb), "VIEW_TOL 2e-4 als Himmel");
#undef CR
    printf("CAMRULES (W674): %d Faelle (Schwellen beidseitig: MAXJUMP, KFIX x3, PAIR_REL, RAW_NDC, JUMP_NDC, Bildweg, Schnitt, AFFINE, "
           "VIEW_TOL; W675/W721 AUGE: R2 bleibt hinter der Nahebene): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W762 (#241): Geschoss-Baender ueber die Geschossliste des Spiels zuordnen (render_interp_proj.h). Band wie gemessen (BERICHT_M2
 * "W762"): Hauptwaffe 18 Vertices, Band ueber die letzten 4 Lagen, halbe Breite 54 (cm), Kopf = Vertices 0, 1, 3 an der Lage p.
 * Faelle: Kopf erkannt (auch bei Weltkoordinaten ~5e5), Lage neben dem Kopf (30 cm laengs) kein Kopf, auf einen Punkt geschrumpfter
 * Draw und schiefes Netz kein Kopf, Plakat (2 Punkte) Kopf; dasselbe Geschoss nur bei gleichem Eintrag, Folgetick und Vortick-Lage =
 * Lage (wiederbelegter Eintrag, Tick-Luecke, anderer Eintrag nicht); Vertex k = Vertex k ueber einen Tick (auch aus dem Abschuss-Tick,
 * Band am Kopf geschrumpft), nicht bei vertauschter Reihenfolge und nicht bei 30 Grad gedrehtem Kopf (5 Grad ja). */
static void lp_t_band(double (*x)[3], const double p[3], const double v[3], const double o[3], int collapsed)
{
    double P[4][3];
    int i, j, n = 0;
    for (i = 0; i < 4; i++) { for (j = 0; j < 3; j++) { P[i][j] = collapsed ? p[j] : p[j] - v[j] * i; } }
    for (i = 0; i < 3; i++) { /* Quad i zwischen P[i] und P[i+1]: (Pi+o, Pi-o, Pi1+o), (Pi-o, Pi1-o, Pi1+o) */
        for (j = 0; j < 3; j++) {
            x[n][j] = P[i][j] + o[j]; x[n + 1][j] = P[i][j] - o[j]; x[n + 2][j] = P[i + 1][j] + o[j];
            x[n + 3][j] = P[i][j] - o[j]; x[n + 4][j] = P[i + 1][j] - o[j]; x[n + 5][j] = P[i + 1][j] + o[j];
        }
        n += 6;
    }
}
static void test_proj762(void)
{
    int n = 0, fail = 0, j;
    double xa[18][3], xb[18][3], rho = 0.0, ra = 0.0, rb = 0.0, p0[3] = { 584206.0, 9200.0, 495900.0 }, p1[3], v[3] = { 0.0, 0.0, 900.0 },
           o[3] = { 54.0, 0.0, 0.0 }, o5[3], o30[3], x2[2][3], xs[4][3];
    float fp0[3], fp1[3], fq1[3], fpo[3];
    unsigned long long ma = 0ull, mb = 0ull;
    loc_proj_ent_t ea, eb;
#define PJ(cond, msg) do { n++; if (!(cond)) { fail++; printf("PROJ762 %s\n", msg); } } while (0)
    for (j = 0; j < 3; j++) { p1[j] = p0[j] + v[j]; fp0[j] = (float)p0[j]; fp1[j] = (float)p1[j]; fq1[j] = fp0[j]; }
    lp_t_band(xb, p1, v, o, 0);
    PJ(lpm_head((const double (*)[3])xb, 18u, fp1, &rb, &mb) && fabs(rb - 54.0) < 0.01 && mb == 0xBull, "Kopf des Bands (Vertices 0,1,3, rho 54)");
    for (j = 0; j < 3; j++) { fpo[j] = (float)(p1[j] - (j == 2 ? 30.0 : 0.0)); }
    PJ(!lpm_head((const double (*)[3])xb, 18u, fpo, &rho, NULL), "Lage 30 cm neben dem Kopf ist kein Kopf");
    for (j = 0; j < 18; j++) { xa[j][0] = p1[0] + 54.0; xa[j][1] = p1[1]; xa[j][2] = p1[2]; }
    PJ(!lpm_head((const double (*)[3])xa, 18u, fp1, &rho, NULL), "auf einen Punkt geschrumpfter Draw ist kein Kopf");
    for (j = 0; j < 3; j++) { xs[0][j] = p1[j] + (j == 0 ? 40.0 : 0.0); xs[1][j] = p1[j] - (j == 0 ? 39.0 : 0.0); xs[2][j] = p1[j] + (j == 1 ? 300.0 : 0.0); xs[3][j] = xs[2][j]; }
    PJ(!lpm_head((const double (*)[3])xs, 4u, fp1, &rho, NULL), "schiefes Netz (naechste Vertices nicht symmetrisch) ist kein Kopf");
    for (j = 0; j < 3; j++) { x2[0][j] = p1[j] + (j == 1 ? 25.0 : 0.0); x2[1][j] = p1[j] - (j == 1 ? 25.0 : 0.0); }
    PJ(lpm_head((const double (*)[3])x2, 2u, fp1, &rho, NULL) && fabs(rho - 25.0) < 0.01, "Plakat (2 Punkte symmetrisch) ist ein Kopf");
    memset(&ea, 0, sizeof ea); memset(&eb, 0, sizeof eb);
    ea.ent = eb.ent = 0x463F9640u;
    for (j = 0; j < 3; j++) { ea.p[j] = fp0[j]; ea.q[j] = (float)(p0[j] - v[j]); eb.p[j] = fp1[j]; eb.q[j] = fq1[j]; }
    PJ(lpm_same(&ea, 2600u, &eb, 2601u), "dasselbe Geschoss (Eintrag, Folgetick, Vortick-Lage = Lage)");
    PJ(!lpm_same(&ea, 2600u, &eb, 2602u), "Tick-Luecke: nicht dasselbe");
    eb.q[2] += 1.0f;
    PJ(!lpm_same(&ea, 2600u, &eb, 2601u), "Eintrag neu belegt (Vortick-Lage anders): nicht dasselbe");
    eb.q[2] -= 1.0f; eb.ent = 0x463F6A80u;
    PJ(!lpm_same(&ea, 2600u, &eb, 2601u), "anderer Eintrag: nicht dasselbe");
    lp_t_band(xa, p0, v, o, 0);
    PJ(lpm_head((const double (*)[3])xa, 18u, fp0, &ra, &ma), "Kopf im Vortick");
    PJ(lpm_corr((const double (*)[3])xa, ma, fp0, ra, (const double (*)[3])xb, mb, fp1, rb, 18u), "Vertex k = Vertex k ueber einen Tick");
    lp_t_band(xa, p0, v, o, 1);
    PJ(lpm_head((const double (*)[3])xa, 18u, fp0, &ra, &ma) && ma == 0x3FFFFull, "Abschuss-Tick: ganzes Band am Kopf");
    PJ(lpm_corr((const double (*)[3])xa, ma, fp0, ra, (const double (*)[3])xb, mb, fp1, rb, 18u), "aus dem Abschuss-Tick: Vertex k = Vertex k");
    lp_t_band(xa, p0, v, o, 0);
    for (j = 0; j < 3; j++) { const double t = xa[0][j]; xa[0][j] = xa[2][j]; xa[2][j] = t; }
    PJ(lpm_head((const double (*)[3])xa, 18u, fp0, &ra, &ma) &&
       !lpm_corr((const double (*)[3])xa, ma, fp0, ra, (const double (*)[3])xb, mb, fp1, rb, 18u), "vertauschte Reihenfolge: keine Entsprechung");
    o5[0] = 54.0 * cos(5.0 / 57.29578); o5[1] = 54.0 * sin(5.0 / 57.29578); o5[2] = 0.0;
    o30[0] = 54.0 * cos(30.0 / 57.29578); o30[1] = 54.0 * sin(30.0 / 57.29578); o30[2] = 0.0;
    lp_t_band(xa, p0, v, o5, 0);
    PJ(lpm_head((const double (*)[3])xa, 18u, fp0, &ra, &ma) &&
       lpm_corr((const double (*)[3])xa, ma, fp0, ra, (const double (*)[3])xb, mb, fp1, rb, 18u), "Kopf 5 Grad gedreht: Entsprechung");
    lp_t_band(xa, p0, v, o30, 0);
    PJ(lpm_head((const double (*)[3])xa, 18u, fp0, &ra, &ma) &&
       !lpm_corr((const double (*)[3])xa, ma, fp0, ra, (const double (*)[3])xb, mb, fp1, rb, 18u), "Kopf 30 Grad gedreht: keine Entsprechung");
#undef PJ
    printf("PROJ762 (W762): %d Faelle (Geschoss-Band: Kopf, dasselbe Geschoss, Vertex k = Vertex k): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W764 FX-WORLD-INTERP: P2-Effekte (Strom schon im Bild, Clip / w) mit der Projektion des Spiels (p2m) als Welt-Draws.
 * Aufbau wie render_im.c: Spiel-Clip c = p * W * VP_N, Viewport-Schwanz s = (c.x*scx + c.w*ofx, c.y*scy + c.w*ofy, c.z, c.w),
 * Strom = s / w, Bildabbildung mvp (Pixel -> NDC), p2m = W * VP_N * T * mvp. Faelle: Effekt in der Welt -> Welt-Draw (icm_p2_rel);
 * R2 (Strom * mvp * D, D = VP_N^-1 * K) trifft den Weltpunkt unter der Kamera K des Zwischenbilds (auch mit Fahrt und Drehung),
 * das alte Halten am Bild (Strom * mvp) nicht; Bildschirm-Sprite (orthografisch), Himmel (gleiche Spalten x/y/w, eigene Tiefe)
 * und eine Kamera mit anderer Tiefenabbildung -> kein Welt-Draw. */
static void test_p2w764(void)
{
    int n = 0, fail = 0, k, q;
    double VPn[16], VPa[16], VPi[16], W[16], G[16], T[16], M[16], Kt[16], Ni[16], D[16], Pr[16], o2[16];
    float mvp[16], p2m[16];
    const double vw = 720.0, vh = 480.0, t = 0.5;
    static const double P2[16] = { 1.2, 0, 0, 0,  0, 1.6, 0, 0,  0, 0, 1.1, 1,  0, 0, -0.5, 0 }; /* andere Tiefenabbildung */
    static const double pts[4][4] = { { -0.4, -0.4, 0, 1 }, { 0.4, -0.4, 0, 1 }, { 0.4, 0.4, 0, 1 }, { -0.4, 0.4, 0, 1 } };
    double err_new = 0.0, err_old = 0.0;
#define PW(cond, msg) do { n++; if (!(cond)) { fail++; printf("P2W764 %s\n", msg); } } while (0)
    ch_cam(VPn, 0.0, 0.0, 3.0);  /* Tick N */
    ch_cam(VPa, 0.5, -3.0, -2.0); /* Tick N-1: 3 zurueck, 0,5 seitlich, 5 Grad gedreht */
    icm_inv(VPi, VPn);
    ch_trans(W, 2.0, 1.0, 20.0);  /* Funken/Rauch 20 vor dem Auge */
    memset(T, 0, sizeof T); /* Zeilenvektoren: s = c * T */
    T[0] = vw * 0.5; T[5] = -vh * 0.5; T[10] = 1.0; T[12] = vw * 0.5; T[13] = vh * 0.5; T[15] = 1.0;
    memset(mvp, 0, sizeof mvp); /* Bildabbildung wie render_im.c: Pixel -> NDC */
    mvp[0] = (float)(2.0 / vw); mvp[5] = (float)(-2.0 / vh); mvp[10] = 1.0f; mvp[12] = -1.0f; mvp[13] = 1.0f; mvp[15] = 1.0f;
    icm_mul(G, W, VPn);
    icm_mul(M, G, T);
    for (k = 0; k < 16; k++) { o2[k] = (double)mvp[k]; }
    icm_mul(Pr, M, o2);
    for (k = 0; k < 16; k++) { p2m[k] = (float)Pr[k]; }
    PW(icm_p2_rel(p2m, VPn, VPi), "Effekt in der Welt (W * VP_N) nicht als Welt-Draw erkannt");
    { /* gemeinsamer Faktor der Projektion (gemessen 1,02): derselbe Bildpunkt -> Welt-Draw; negativer Faktor (hinter dem Auge) nicht */
        float sc[16];
        for (k = 0; k < 16; k++) { sc[k] = p2m[k] * 1.05f; }
        PW(icm_cam_rel(sc, VPn, VPi) != 1 && icm_p2_rel(sc, VPn, VPi), "Faktor 1,05 (Spalte w = 0,0,0,1,05) nicht als Welt-Draw");
        for (k = 0; k < 16; k++) { sc[k] = p2m[k] * 0.5f; }
        PW(icm_p2_rel(sc, VPn, VPi), "Faktor 0,5 nicht als Welt-Draw");
        for (k = 0; k < 16; k++) { sc[k] = -p2m[k]; }
        PW(!icm_p2_rel(sc, VPn, VPi), "Faktor -1 als Welt-Draw");
    }
    /* R2: Strom (vorzeitig geteilt) * mvp * D gegen den Weltpunkt unter K = lerp(VP_N-1, VP_N, t) */
    for (k = 0; k < 16; k++) { Kt[k] = VPa[k] + t * (VPn[k] - VPa[k]); }
    icm_inv(Ni, VPn);
    icm_mul(D, Ni, Kt);
    for (q = 0; q < 4; q++) {
        double c[4], s[4], sm[4], cd[4], pw4[4], cw[4], e;
        ch_clip(pts[q], G, c);
        ch_clip(c, T, s);
        for (k = 0; k < 4; k++) { s[k] /= c[3]; } /* p2eye_tail vorzeitig geteilt: w = 1 */
        ch_clip(s, o2, sm);
        ch_clip(sm, D, cd);
        ch_clip(pts[q], W, pw4);
        ch_clip(pw4, Kt, cw);
        e = ch_ndc_err(cd, cw);
        if (e > err_new) { err_new = e; }
        e = ch_ndc_err(sm, cw);
        if (e > err_old) { err_old = e; }
    }
    PW(err_new < 1e-5, "R2 mit der Projektion: Vertex nicht am Weltpunkt unter K");
    PW(err_old > 0.02, "Halten am Bild (Tick-Bild) liegt nicht neben dem Weltpunkt (Szene ohne Kamerabewegung?)");
    { /* Bildschirm-Sprite: orthografische Abbildung Pixel -> Clip (z. B. Linsenreflex/Anzeige im Weltziel) */
        double O[16];
        memset(O, 0, sizeof O);
        O[0] = 2.0 / vw; O[5] = -2.0 / vh; O[10] = 1.0; O[12] = -1.0; O[13] = 1.0; O[15] = 1.0;
        icm_mul(M, O, T); icm_mul(Pr, M, o2);
        for (k = 0; k < 16; k++) { p2m[k] = (float)Pr[k]; }
        PW(!icm_p2_rel(p2m, VPn, VPi), "Bildschirm-Sprite (orthografisch) als Welt-Draw");
    }
    { /* Himmel: Spalten x, y, w = Kamera, eigene Tiefe -> icm_cam_rel 2, kein Welt-Draw (R3 rechnet mit der Zeichenmatrix) */
        for (k = 0; k < 16; k++) { p2m[k] = (float)VPn[k]; }
        for (k = 0; k < 4; k++) { p2m[k * 4 + 2] = (float)(0.999 * VPn[k * 4 + 3]); }
        PW(icm_cam_rel(p2m, VPn, VPi) == 2 && !icm_p2_rel(p2m, VPn, VPi), "Himmel als Welt-Draw");
    }
    { /* Paar-Regeln wie fuer 3D-Draws: ein P2-Paar an denselben Bildpunkten (mit der Kamera fahrend) ist mit dem Kamera-Schritt nicht
       * derselbe Weltpunkt (W623/W744 -> kein Vertex-Lerp), ein in der Welt ruhendes (Strom aus dem Vortick mit dessen Kamera) schon */
        float st[4][4], sa[4][4];
        double E1[16], Ga[16];
        icm_mul(Ga, W, VPa);
        for (q = 0; q < 4; q++) {
            double c[4], s[4];
            ch_clip(pts[q], G, c); ch_clip(c, T, s);
            for (k = 0; k < 4; k++) { st[q][k] = (float)(s[k] / c[3]); }
            ch_clip(pts[q], Ga, c); ch_clip(c, T, s);
            for (k = 0; k < 4; k++) { sa[q][k] = (float)(s[k] / c[3]); }
        }
        icm_mul(E1, VPi, VPa); /* Kamera-Schritt N -> N-1 */
        icm_inv(Ni, E1);       /* N-1 -> N (Vortick-Lage mit der Kamera von Tick N) */
        PW(!icm_raw_all_same((const float (*)[4])st, mvp, (const float (*)[4])st, mvp, 4u, Ni) &&
           icm_raw_all_same((const float (*)[4])sa, mvp, (const float (*)[4])st, mvp, 4u, Ni),
           "Weltpunkt-Pruefung W623/W744 mit P2-Strom: in der Welt ruhend nicht erkannt bzw. mitfahrend als ruhend");
    }
    { /* andere Kamera mit anderer Tiefenabbildung (Sichtfeld und Lage gleich gelten als affin, wie bei 3D-Draws, icm_cam_rel) */
        double V[16], VP2[16];
        bb_view(V, 0.0, 0.0, 3.0); icm_mul(VP2, V, P2);
        icm_mul(G, W, VP2);
        for (k = 0; k < 16; k++) { p2m[k] = (float)G[k]; }
        PW(!icm_p2_rel(p2m, VPn, VPi), "Projektion einer anderen Kamera als Welt-Draw");
    }
#undef PW
    printf("P2W764 (W764): %d Faelle (P2-Effekte mit der Projektion des Spiels: Welt-Draw, R2 am Weltpunkt, Sprite/Himmel/andere Kamera "
           "nicht; Halten am Bild vorher %.3f NDC daneben): %d Fehler\n", n, err_old, fail);
    g_fail += fail;
}

/* W769 SB-FX-WORLD: Zwischenbild-VS mit homogenem Lerp (SB, W429) und Merkmal "Strom geteilt" (icm_ip_hlerp = C-Spiegel von kIP_VS
 * und der Lerp-Variante aus render_vshgen.c). Aufbau wie P2W764: Strom = (Clip * Schwanz) / w, echte w im Nebenpuffer, Zeichenmatrix
 * = Bildabbildung, mit Weltbezug (W764-Regel) mal Kamera-Abbildung D = VP^-1 * K des Zwischenbilds. Faelle: ohne Kamera-Abbildung
 * bitgleich zum bisherigen VS (c.w = 1 erkannt); mit Kamera-Abbildung (Paar N-1/N, in der Welt ruhend) trifft der neue VS den
 * Weltpunkt unter K mit w = 1 (affine Rasterung wie im Tick-Bild), die alte Erkennung teilt nicht (w = echte w * w'); Tick ohne
 * w-Puffer (w = 1) ebenso; 3D-Draw und Augenebenen-P2 (sdiv 0) bitgleich zum bisherigen VS. */
static void test_sbfx769(void)
{
    int n = 0, fail = 0, k, q;
    double VPn[16], VPa[16], VPin[16], VPia[16], W[16], Gn[16], Ga[16], T[16], Kt[16], Dn[16], Da[16], o2[16], Mn[16], Ma[16];
    float mvp[16], m1[16], m0[16];
    const double vw = 720.0, vh = 480.0;
    static const double pts[4][4] = { { -0.4, -0.4, 0, 1 }, { 0.4, -0.4, 0, 1 }, { 0.4, 0.4, 0, 1 }, { -0.4, 0.4, 0, 1 } };
    static const float ts[3] = { 0.25f, 0.5f, 0.75f };
    double err_new = 0.0, wdev_new = 0.0, wdev_old = 0.0, err_one = 0.0;
    int same_noD = 1, same_3d = 1, same_eye = 1;
#define PS(cond, msg) do { n++; if (!(cond)) { fail++; printf("SBFX769 %s\n", msg); } } while (0)
    ch_cam(VPn, 0.0, 0.0, 3.0);   /* Tick N */
    ch_cam(VPa, 0.5, -3.0, -2.0); /* Tick N-1: Kamera faehrt und dreht */
    icm_inv(VPin, VPn); icm_inv(VPia, VPa);
    ch_trans(W, 2.0, 1.0, 20.0);  /* Rauch/Treffer 20 vor dem Auge, ruht in der Welt */
    memset(T, 0, sizeof T);
    T[0] = vw * 0.5; T[5] = -vh * 0.5; T[10] = 1.0; T[12] = vw * 0.5; T[13] = vh * 0.5; T[15] = 1.0;
    memset(mvp, 0, sizeof mvp); /* Bildabbildung wie render_im.c */
    mvp[0] = (float)(2.0 / vw); mvp[5] = (float)(-2.0 / vh); mvp[10] = 1.0f; mvp[12] = -1.0f; mvp[13] = 1.0f; mvp[15] = 1.0f;
    for (k = 0; k < 16; k++) { o2[k] = (double)mvp[k]; }
    icm_mul(Gn, W, VPn); icm_mul(Ga, W, VPa);
    for (q = 0; q < 3; q++) {
        int v;
        for (k = 0; k < 16; k++) { Kt[k] = VPa[k] + ts[q] * (VPn[k] - VPa[k]); }
        icm_mul(Dn, VPin, Kt); icm_mul(Da, VPia, Kt); /* Clip N bzw. N-1 -> Clip unter K */
        icm_mul(Mn, o2, Dn); icm_mul(Ma, o2, Da);
        for (k = 0; k < 16; k++) { m1[k] = (float)Mn[k]; m0[k] = (float)Ma[k]; }
        for (v = 0; v < 4; v++) {
            double c[4], s1[4], s0[4], pw4[4], cw[4], r[4];
            float f1[4], f0[4], c1[4], c0[4], b1[4], b0[4], out[4], old[4], ref[4];
            float hw1, hw0;
            ch_clip(pts[v], Gn, c); ch_clip(c, T, s1); hw1 = (float)c[3];
            for (k = 0; k < 4; k++) { f1[k] = (float)(s1[k] / c[3]); } /* p2eye_tail vorzeitig geteilt */
            ch_clip(pts[v], Ga, c); ch_clip(c, T, s0); hw0 = (float)c[3];
            for (k = 0; k < 4; k++) { f0[k] = (float)(s0[k] / c[3]); }
            for (k = 0; k < 4; k++) { /* VS: c = Strom * Zeichenmatrix (mit Kamera-Abbildung) bzw. Bildabbildung allein */
                int j;
                c1[k] = c0[k] = b1[k] = b0[k] = 0.0f;
                for (j = 0; j < 4; j++) { c1[k] += f1[j] * m1[j * 4 + k]; c0[k] += f0[j] * m0[j * 4 + k]; b1[k] += f1[j] * mvp[j * 4 + k]; b0[k] += f0[j] * mvp[j * 4 + k]; }
            }
            ch_clip(pts[v], W, pw4); ch_clip(pw4, Kt, cw);
            icm_ip_hlerp(c0, c1, hw0, hw1, ts[q], 1, 1, out);
            for (k = 0; k < 4; k++) { r[k] = out[k]; }
            if (ch_ndc_err(r, cw) > err_new) { err_new = ch_ndc_err(r, cw); }
            if (fabs(out[3] - 1.0f) > wdev_new) { wdev_new = fabs(out[3] - 1.0f); }
            icm_ip_hlerp(c0, c1, hw0, hw1, ts[q], c0[3] == 1.0f && c1[3] == 1.0f, 1, old); /* bis W769: Erkennung an c.w = 1 */
            if (fabs(old[3] - 1.0f) > wdev_old) { wdev_old = fabs(old[3] - 1.0f); }
            icm_ip_hlerp(c0, c1, 1.0f, 1.0f, ts[q], 1, 1, out); /* Tick ohne w-Puffer (Ersatz-Strom w = 1) */
            for (k = 0; k < 4; k++) { r[k] = out[k]; }
            if (out[3] != 1.0f) { err_one = 1e9; }
            else if (ch_ndc_err(r, cw) > err_one) { err_one = ch_ndc_err(r, cw); }
            /* ohne Kamera-Abbildung (kein Weltbezug): neues Merkmal = alte Erkennung, bitgleich */
            icm_ip_hlerp(b0, b1, hw0, hw1, ts[q], 1, 1, out);
            icm_ip_hlerp(b0, b1, hw0, hw1, ts[q], b0[3] == 1.0f && b1[3] == 1.0f, 1, ref);
            if (memcmp(out, ref, sizeof out) != 0) { same_noD = 0; }
            /* 3D-Draw (w im Strom, Nebenpuffer 1): kein Teilen, = c0 + t * (c1 - c0) */
            {
                float a3[4], b3[4];
                for (k = 0; k < 4; k++) { a3[k] = (float)s0[k] * 0.01f; b3[k] = (float)s1[k] * 0.01f; }
                a3[3] = hw0; b3[3] = hw1;
                icm_ip_hlerp(a3, b3, 1.0f, 1.0f, ts[q], 0, 1, out);
                for (k = 0; k < 4; k++) { ref[k] = a3[k] + ts[q] * (b3[k] - a3[k]); }
                if (memcmp(out, ref, sizeof out) != 0) { same_3d = 0; }
                a3[3] = -0.5f; /* Augenebenen-P2 (W742, homogener Strom, sdiv 0): w-Wechsel -> Tick N (W224) */
                icm_ip_hlerp(a3, b3, 1.0f, 1.0f, ts[q], 0, 1, out);
                if (memcmp(out, b3, sizeof out) != 0) { same_eye = 0; }
            }
        }
    }
    PS(err_new < 1e-4, "Strom geteilt mit Kamera-Abbildung: Vertex nicht am Weltpunkt unter K");
    PS(wdev_new < 1e-6, "Strom geteilt mit Kamera-Abbildung: nicht wieder durch w geteilt (w != 1)");
    PS(wdev_old > 1.0, "alte Erkennung (c.w = 1) teilte auch mit Kamera-Abbildung (Szene ohne Kamera-Schritt?)");
    PS(err_one < 1e-4, "Tick ohne w-Puffer: nicht am Weltpunkt bzw. w != 1");
    PS(same_noD, "ohne Kamera-Abbildung nicht bitgleich zum bisherigen VS");
    PS(same_3d, "3D-Draw (sdiv 0) nicht bitgleich zum Lerp");
    PS(same_eye, "Augenebenen-P2 (sdiv 0): W224 nicht Tick N");
#undef PS
    printf("SBFX769 (W769): %d Faelle (Merkmal Strom geteilt im SB-Zwischenbild-VS: Weltpunkt unter K mit w = 1, alte Erkennung w-Abweichung "
           "%.2f, ohne Kamera-Abbildung/3D/Augenebene bitgleich): %d Fehler\n", n, wdev_old, fail);
    g_fail += fail;
}

/* W718 (#213): Schnitt erkennt die Kamera, wo es eine gibt (icm_cut_note/icm_cut_list). Verworfene Partner von Draws mit
 * Kamera (Geschosse, Funken, Truemmer beim Dauerfeuer) sind Objektbewegung (R2), kein Schnitt-Beleg; die Schnitt-Regel W91
 * gilt unveraendert fuer Draws ohne Kamera. Faelle: gemessenes Wuesten-Paar (Lauf v_fire_w0, f=5865: verworfen 94, zuordenbar
 * 232) ist kein Schnitt mehr (Gegenprobe: alle Draws gezaehlt = Schnitt); Szenenwechsel ohne Kamera (Cockpit/Monitore) bleibt
 * Schnitt; Grenzen 5 und 1/4 nur aus Draws ohne Kamera, auch neben 1000 verworfenen mit Kamera; Zaehler getrennt. */
static void test_cut718(void)
{
    int n = 0, fail = 0;
    unsigned k;
    icm_cut_t c;
#define CU(cond, msg) do { n++; if (!(cond)) { fail++; printf("CUT718 %s\n", msg); } } while (0)
    memset(&c, 0, sizeof c);
    for (k = 0; k < 94u; k++) { icm_cut_note(&c, 1, 1); }
    for (k = 0; k < 200u; k++) { icm_cut_note(&c, 1, 0); }
    for (k = 0; k < 32u; k++) { icm_cut_note(&c, 0, 0); }
    CU(!icm_cut_list(&c), "Dauerfeuer Wueste (94 verworfen mit Kamera) als Schnitt");
    CU(icm_cut(c.rej + c.crej, c.lerp + c.clerp), "Gegenprobe: alle Draws gezaehlt kein Schnitt");
    CU(c.crej == 94u && c.clerp == 200u && c.rej == 0u && c.lerp == 32u, "Zaehler mit/ohne Kamera vermischt");
    memset(&c, 0, sizeof c);
    for (k = 0; k < 10u; k++) { icm_cut_note(&c, 0, 1); }
    for (k = 0; k < 20u; k++) { icm_cut_note(&c, 0, 0); }
    for (k = 0; k < 300u; k++) { icm_cut_note(&c, 1, 0); }
    CU(icm_cut_list(&c), "Szenenwechsel ohne Kamera nicht als Schnitt");
    memset(&c, 0, sizeof c);
    for (k = 0; k < 1000u; k++) { icm_cut_note(&c, 1, 1); }
    for (k = 0; k < 4u; k++) { icm_cut_note(&c, 0, 1); }
    CU(!icm_cut_list(&c), "Mindestzahl: 4 ohne Kamera + 1000 mit Kamera als Schnitt");
    icm_cut_note(&c, 0, 1);
    CU(icm_cut_list(&c), "Mindestzahl: 5 ohne Kamera kein Schnitt");
    for (k = 0; k < 14u; k++) { icm_cut_note(&c, 0, 0); }
    CU(icm_cut_list(&c), "Anteil: 5 von 19 ohne Kamera kein Schnitt");
    icm_cut_note(&c, 0, 0);
    CU(!icm_cut_list(&c), "Anteil: 5 von 20 ohne Kamera als Schnitt");
#undef CU
    printf("CUT718 (W718): %d Faelle (Schnitt nur aus Draws ohne Kamera; Dauerfeuer Wueste kein Schnitt, Szenenwechsel ohne Kamera "
           "Schnitt, Grenzen 5 und 1/4): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W722 (#211/#216): ein Sichtbarkeitstest zaehlt nur die Draws seines Threads (render_visq_seg.h). Echte D3D11-Occlusion-Query,
 * zwei Threads an einem Immediate-Context mit einer Sperre wie sb_ctx_enter/leave: der "Spiel-Thread" misst einen Punkt
 * (Sonnentest), der "Present-Takt" zeichnet ein ganzes Bild (64x64), sobald der Test offen ist - fest geordnet ueber Ereignisse.
 * Alt (keine Regel): die Query zaehlt das fremde Bild mit (4097 statt 1 - genau das Muster der Feedback-Pakete). Neu: der Takt
 * unterbricht den Test (Abschnitt endet bei seinem Eintritt, neuer beginnt bei seiner Abgabe), zeichnet OHNE zu warten, das
 * Ergebnis (Summe der Abschnitte) ist 1. Dazu die Zustandsregeln: nur ein fremder Thread unterbricht, nur er setzt fort. */
#define VQ_N 64
static CRITICAL_SECTION vq_cs;
static vqs_t vq_s;
static ID3D11Query *vq_cur, *vq_seg[8];
static unsigned vq_nseg;
static HANDLE vq_ev_begun, vq_ev_drawn;
static ID3D11RenderTargetView *vq_rtv;
static ID3D11VertexShader *vq_vs, *vq_vsp;
static ID3D11PixelShader *vq_ps;
static volatile LONG vq_foreign_done;
static void vq_draw(int full) /* full: Dreieck ueber das ganze Ziel, sonst ein Punkt in der Mitte */
{
    D3D11_VIEWPORT vp = { 0.0f, 0.0f, (float)VQ_N, (float)VQ_N, 0.0f, 1.0f };
    ID3D11DeviceContext_OMSetRenderTargets(g_c, 1, &vq_rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(g_c, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(g_c, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_c, full ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST : D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    ID3D11DeviceContext_VSSetShader(g_c, full ? vq_vs : vq_vsp, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_c, vq_ps, NULL, 0);
    ID3D11DeviceContext_Draw(g_c, full ? 3u : 1u, 0u);
}
static ID3D11Query *vq_newq(void)
{
    ID3D11Query *q = NULL;
    D3D11_QUERY_DESC qd = { D3D11_QUERY_OCCLUSION, 0 };
    return SUCCEEDED(ID3D11Device_CreateQuery(g_d, &qd, &q)) ? q : NULL;
}
static void vq_enter(void) /* sb_ctx_enter: aeusserste Ebene, dann sb_visq_ctx_cut */
{
    EnterCriticalSection(&vq_cs);
    if (vqs_enter(&vq_s, GetCurrentThreadId()) && vq_cur) {
        ID3D11DeviceContext_End(g_c, (ID3D11Asynchronous *)vq_cur);
        vq_seg[vq_nseg++] = vq_cur; vq_cur = NULL;
    }
}
static void vq_leave(void) /* sb_ctx_leave: sb_visq_ctx_resume, dann abgeben */
{
    if (vqs_leave(&vq_s, GetCurrentThreadId())) {
        vq_cur = vq_newq();
        if (vq_cur) { ID3D11DeviceContext_Begin(g_c, (ID3D11Asynchronous *)vq_cur); }
    }
    LeaveCriticalSection(&vq_cs);
}
static DWORD WINAPI vq_present_thread(LPVOID p)
{
    (void)p;
    WaitForSingleObject(vq_ev_begun, 5000);
    vq_enter(); /* Present-Takt nimmt den Context, waehrend der Test offen ist */
    vq_draw(1);
    InterlockedExchange(&vq_foreign_done, 1);
    vq_leave();
    SetEvent(vq_ev_drawn);
    return 0;
}
static unsigned vq_measure(int rule, int *foreign_inside, unsigned *nseg)
{
    UINT64 sum = 0, m;
    HANDLE th;
    unsigned i;
    DWORD t0;
    ResetEvent(vq_ev_begun); ResetEvent(vq_ev_drawn);
    InterlockedExchange(&vq_foreign_done, 0);
    vq_nseg = 0;
    vq_cur = vq_newq();
    if (!vq_cur) { return 0xFFFFFFFFu; }
    th = CreateThread(NULL, 0, vq_present_thread, NULL, 0, NULL);
    vq_enter(); /* sb_visq_begin */
    ID3D11DeviceContext_Begin(g_c, (ID3D11Asynchronous *)vq_cur);
    if (rule) { vqs_open(&vq_s, GetCurrentThreadId()); }
    vq_leave();
    SetEvent(vq_ev_begun);
    WaitForSingleObject(vq_ev_drawn, 5000); /* der Takt kommt zwischen Begin und End dran - in beiden Faellen ohne Warten */
    vq_enter(); /* Draw des Spiels (render_im: sb_ctx_enter/leave) */
    vq_draw(0);
    *foreign_inside = (int)vq_foreign_done;
    vq_leave();
    vq_enter(); /* sb_visq_end */
    if (vq_cur) { ID3D11DeviceContext_End(g_c, (ID3D11Asynchronous *)vq_cur); vq_seg[vq_nseg++] = vq_cur; vq_cur = NULL; }
    vqs_close(&vq_s);
    vq_leave();
    WaitForSingleObject(th, 5000);
    CloseHandle(th);
    t0 = GetTickCount();
    EnterCriticalSection(&vq_cs);
    for (i = 0; i < vq_nseg; i++) { /* Ergebnis = Summe der Abschnitte (render_visq.c visq_get) */
        m = 0;
        while (ID3D11DeviceContext_GetData(g_c, (ID3D11Asynchronous *)vq_seg[i], &m, sizeof m, 0) == S_FALSE && GetTickCount() - t0 < 2000u) {}
        sum += m;
        ID3D11Query_Release(vq_seg[i]);
    }
    LeaveCriticalSection(&vq_cs);
    *nseg = vq_nseg;
    return (unsigned)sum;
}
static void test_visq722(void)
{
    int n = 0, fail = 0, inside = 0;
    unsigned r;
    ID3D11Texture2D *tx = NULL;
    D3D11_TEXTURE2D_DESC td;
    ID3DBlob *vb, *pb, *vpb;
    vqs_t h = { 0, 0 };
    unsigned ns = 0;
#define VQ(cond, msg) do { n++; if (!(cond)) { fail++; printf("VISQ722 %s\n", msg); } } while (0)
    VQ(!vqs_enter(&h, 8u) && !vqs_leave(&h, 8u), "ohne offenen Test unterbrochen");
    vqs_open(&h, 7u);
    VQ(!vqs_enter(&h, 7u), "Thread des Tests unterbricht sich selbst");
    VQ(!vqs_leave(&h, 8u), "Fortsetzen ohne Unterbrechung");
    VQ(vqs_enter(&h, 8u), "fremder Thread unterbricht nicht");
    VQ(!vqs_enter(&h, 9u), "zweite Unterbrechung ohne Fortsetzen");
    VQ(!vqs_leave(&h, 9u), "anderer Thread setzt fort");
    VQ(vqs_leave(&h, 8u) && !vqs_leave(&h, 8u), "Fortsetzen nicht genau einmal");
    vqs_enter(&h, 8u); vqs_close(&h);
    VQ(!vqs_leave(&h, 8u), "nach End neuer Abschnitt");
    memset(&td, 0, sizeof td);
    td.Width = VQ_N; td.Height = VQ_N; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET;
    vb = compile("float4 main(uint i : SV_VertexID) : SV_Position { float2 p = float2((i << 1) & 2, i & 2);"
                 " return float4(p * float2(2, -2) + float2(-1, 1), 0.5, 1); }", "vs_4_0");
    vpb = compile("float4 main() : SV_Position { return float4(0.015625, -0.015625, 0.5, 1); }", "vs_4_0"); /* Pixelmitte 32,32 */
    pb = compile("float4 main() : SV_Target { return float4(1, 1, 1, 1); }", "ps_4_0");
    if (!vb || !pb || FAILED(ID3D11Device_CreateTexture2D(g_d, &td, NULL, &tx)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(g_d, (ID3D11Resource *)tx, NULL, &vq_rtv)) ||
        FAILED(ID3D11Device_CreateVertexShader(g_d, vb->lpVtbl->GetBufferPointer(vb), vb->lpVtbl->GetBufferSize(vb), NULL, &vq_vs)) ||
        !vpb || FAILED(ID3D11Device_CreateVertexShader(g_d, vpb->lpVtbl->GetBufferPointer(vpb), vpb->lpVtbl->GetBufferSize(vpb), NULL, &vq_vsp)) ||
        FAILED(ID3D11Device_CreatePixelShader(g_d, pb->lpVtbl->GetBufferPointer(pb), pb->lpVtbl->GetBufferSize(pb), NULL, &vq_ps))) {
        VQ(0, "D3D-Aufbau");
    } else {
        InitializeCriticalSection(&vq_cs);
        vq_ev_begun = CreateEventA(NULL, TRUE, FALSE, NULL);
        vq_ev_drawn = CreateEventA(NULL, TRUE, FALSE, NULL);
        r = vq_measure(0, &inside, &ns);
        VQ(inside && r == VQ_N * VQ_N + 1u, "alt (keine Regel): fremdes Bild nicht mitgezaehlt - Testaufbau zeigt den Fehler nicht");
        printf("VISQ722 alt: Ergebnis %u (Punkt + fremdes Bild %u), fremd im Test=%d\n", r, VQ_N * VQ_N, inside);
        r = vq_measure(1, &inside, &ns);
        VQ(inside && r == 1u && ns == 2u, "neu (fremde Arbeit unterbricht): Ergebnis nicht 1, Takt hat gewartet oder nicht 2 Abschnitte");
        printf("VISQ722 neu: Ergebnis %u, Takt zeichnete im offenen Test ohne Warten=%d, Abschnitte=%u\n", r, inside, ns);
        CloseHandle(vq_ev_begun); CloseHandle(vq_ev_drawn);
        DeleteCriticalSection(&vq_cs);
    }
    if (vq_vs) { ID3D11VertexShader_Release(vq_vs); vq_vs = NULL; }
    if (vq_vsp) { ID3D11VertexShader_Release(vq_vsp); vq_vsp = NULL; }
    if (vpb) { vpb->lpVtbl->Release(vpb); }
    if (vq_ps) { ID3D11PixelShader_Release(vq_ps); vq_ps = NULL; }
    if (vq_rtv) { ID3D11RenderTargetView_Release(vq_rtv); vq_rtv = NULL; }
    if (tx) { ID3D11Texture2D_Release(tx); }
    if (vb) { vb->lpVtbl->Release(vb); }
    if (pb) { pb->lpVtbl->Release(pb); }
#undef VQ
    printf("VISQ722 (W722): %d Faelle (fremde Arbeit unterbricht den Sichtbarkeitstest, Ergebnis = Summe der Abschnitte; "
           "fremdes Zwischenbild nicht mitgezaehlt, kein Warten): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W758 LOC-SUN-OCCLUSION (#232): Tiefentest im Sichtbarkeitstest fuer jede Primitive (render_visqz.h sb_visqz_game_depth).
 * Echte D3D11-Occlusion-Query auf 64x64 mit Tiefenpuffer: "Gebaeude" (linke Haelfte, z 0,5, schreibt Tiefe), dann die
 * LoC-Sonnenscheibe als vortransformiertes Dreieckspaar (16x16 Pixel, z 0,996 wie im Lauf V7: 0,9952..0,9975) im Test.
 * Tiefenzustand je Regel: alt (W304) nur fuer Punkte -> Scheibe (Faecher) ohne Tiefentest; neu fuer jede Primitive.
 * Erwartung: hinter dem Gebaeude alt 256 (der Fehler: Sonne "sichtbar"), neu 0; im freien Himmel alt = neu = 256 (Blendung
 * im freien Feld unveraendert); halb verdeckt neu 128; ZEnable des Spiels aus -> 256 (NV2A ohne Z zaehlt alles). */
static unsigned vq758_measure(ID3D11RenderTargetView *rtv, ID3D11DepthStencilView *dsv, ID3D11VertexShader *vs_bld,
                              ID3D11VertexShader *vs_disc, ID3D11PixelShader *ps, ID3D11DepthStencilState *ds_bld,
                              ID3D11DepthStencilState *ds_disc)
{
    static const float clr[4] = { 0, 0, 0, 0 };
    D3D11_VIEWPORT vp = { 0.0f, 0.0f, (float)VQ_N, (float)VQ_N, 0.0f, 1.0f };
    D3D11_QUERY_DESC qd = { D3D11_QUERY_OCCLUSION, 0 };
    ID3D11Query *q = NULL;
    UINT64 m = 0xFFFFFFFFull;
    DWORD t0;
    if (FAILED(ID3D11Device_CreateQuery(g_d, &qd, &q))) { return 0xFFFFFFFFu; }
    ID3D11DeviceContext_ClearRenderTargetView(g_c, rtv, clr);
    ID3D11DeviceContext_ClearDepthStencilView(g_c, dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
    ID3D11DeviceContext_OMSetRenderTargets(g_c, 1, &rtv, dsv);
    ID3D11DeviceContext_RSSetViewports(g_c, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(g_c, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_PSSetShader(g_c, ps, NULL, 0);
    ID3D11DeviceContext_OMSetDepthStencilState(g_c, ds_bld, 0);
    ID3D11DeviceContext_VSSetShader(g_c, vs_bld, NULL, 0);
    ID3D11DeviceContext_Draw(g_c, 6u, 0u); /* Gebaeude vor dem Test (Spiel: Welt, dann FUN_00036AB0) */
    ID3D11DeviceContext_Begin(g_c, (ID3D11Asynchronous *)q);
    ID3D11DeviceContext_OMSetDepthStencilState(g_c, ds_disc, 0);
    ID3D11DeviceContext_VSSetShader(g_c, vs_disc, NULL, 0);
    ID3D11DeviceContext_Draw(g_c, 6u, 0u);
    ID3D11DeviceContext_End(g_c, (ID3D11Asynchronous *)q);
    t0 = GetTickCount();
    while (ID3D11DeviceContext_GetData(g_c, (ID3D11Asynchronous *)q, &m, sizeof m, 0) == S_FALSE && GetTickCount() - t0 < 2000u) {}
    ID3D11Query_Release(q);
    ID3D11DeviceContext_OMSetRenderTargets(g_c, 0, NULL, NULL);
    ID3D11DeviceContext_OMSetDepthStencilState(g_c, NULL, 0);
    return (unsigned)m;
}
static void test_visq758(void)
{
    /* Scheibe: Mitte cx (NDC), halbe Kante 0,25 = 8 Pixel; linke Bildhaelfte (Pixel 0..31) ist das Gebaeude */
    static const char *const vs_fmt = "float4 main(uint i : SV_VertexID) : SV_Position {"
        " const float2 c[6] = { float2(-1,-1), float2(-1,1), float2(1,1), float2(-1,-1), float2(1,1), float2(1,-1) };"
        " return float4(c[i] * float2(%s, %s) + float2(%s, 0), %s, 1); }";
    static const struct { const char *cx; int zen; unsigned old_n, new_n; const char *what; } cs[] = {
        { "-0.5", 1, 256u, 0u, "Sonne hinter dem Gebaeude" },
        { "0.5", 1, 256u, 256u, "Sonne im freien Himmel" },
        { "0.0", 1, 256u, 128u, "Sonne halb verdeckt" },
        { "-0.5", 0, 256u, 256u, "ZEnable des Spiels aus (wie NV2A: kein Tiefentest)" },
    };
    char src[512];
    int n = 0, fail = 0;
    unsigned k, r;
    ID3D11Texture2D *tx = NULL, *tz = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    ID3D11DepthStencilView *dsv = NULL;
    ID3D11VertexShader *vs_bld = NULL, *vs_disc[3] = { NULL, NULL, NULL };
    ID3D11PixelShader *ps = NULL;
    ID3D11DepthStencilState *ds_bld = NULL, *ds_test = NULL, *ds_off = NULL;
    D3D11_TEXTURE2D_DESC td;
    D3D11_DEPTH_STENCIL_DESC dd;
    ID3DBlob *b;
    int ok = 1;
#define V7(cond, msg) do { n++; if (!(cond)) { fail++; printf("VISQ758 %s\n", msg); } } while (0)
    /* reine Regel: nur vortransformierte P2-Draws ins Spiel-RT mit offenem Test + ZEnable */
    V7(sb_visqz_game_depth(1, 1, 1) == 1, "P2-Test-Draw mit ZEnable ohne Tiefenzustand des Spiels");
    V7(sb_visqz_game_depth(0, 1, 1) == 0, "3D-Draw (eigener Tiefenzustand) umgestellt");
    V7(sb_visqz_game_depth(1, 0, 1) == 0, "Draw ausserhalb des Spiel-RT umgestellt");
    V7(sb_visqz_game_depth(1, 1, 0) == 0, "ohne offenen Test/ZEnable umgestellt");
    memset(&td, 0, sizeof td);
    td.Width = VQ_N; td.Height = VQ_N; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(g_d, &td, NULL, &tx)) &&
         SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_d, (ID3D11Resource *)tx, NULL, &rtv));
    td.Format = DXGI_FORMAT_D32_FLOAT; td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ok = ok && SUCCEEDED(ID3D11Device_CreateTexture2D(g_d, &td, NULL, &tz)) &&
         SUCCEEDED(ID3D11Device_CreateDepthStencilView(g_d, (ID3D11Resource *)tz, NULL, &dsv));
    memset(&dd, 0, sizeof dd);
    dd.DepthEnable = TRUE; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dd.DepthFunc = D3D11_COMPARISON_LESS;
    ok = ok && SUCCEEDED(ID3D11Device_CreateDepthStencilState(g_d, &dd, &ds_bld));
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO; /* Spielzustand im LoC-Lauf: ZFUNC 0x201 LESS */
    ok = ok && SUCCEEDED(ID3D11Device_CreateDepthStencilState(g_d, &dd, &ds_test));
    dd.DepthEnable = FALSE; /* rhw-Pfad ohne Tiefentest */
    ok = ok && SUCCEEDED(ID3D11Device_CreateDepthStencilState(g_d, &dd, &ds_off));
    _snprintf_s(src, sizeof src, _TRUNCATE, vs_fmt, "0.5", "1", "-0.5", "0.5"); /* Gebaeude: x -1..0, z 0,5 */
    b = ok ? compile(src, "vs_4_0") : NULL;
    ok = ok && b && SUCCEEDED(ID3D11Device_CreateVertexShader(g_d, b->lpVtbl->GetBufferPointer(b), b->lpVtbl->GetBufferSize(b), NULL, &vs_bld));
    if (b) { b->lpVtbl->Release(b); }
    for (k = 0; k < 3u && ok; k++) {
        _snprintf_s(src, sizeof src, _TRUNCATE, vs_fmt, "0.25", "0.25", cs[k].cx, "0.996");
        b = compile(src, "vs_4_0");
        ok = b && SUCCEEDED(ID3D11Device_CreateVertexShader(g_d, b->lpVtbl->GetBufferPointer(b), b->lpVtbl->GetBufferSize(b), NULL, &vs_disc[k]));
        if (b) { b->lpVtbl->Release(b); }
    }
    b = ok ? compile("float4 main() : SV_Target { return float4(1, 1, 1, 1); }", "ps_4_0") : NULL;
    ok = ok && b && SUCCEEDED(ID3D11Device_CreatePixelShader(g_d, b->lpVtbl->GetBufferPointer(b), b->lpVtbl->GetBufferSize(b), NULL, &ps));
    if (b) { b->lpVtbl->Release(b); }
    if (!ok) {
        V7(0, "D3D-Aufbau");
    } else {
        for (k = 0; k < sizeof cs / sizeof cs[0]; k++) {
            ID3D11VertexShader *vd = vs_disc[k < 3u ? k : 0u];
            volatile unsigned prim = 7u; /* D3DPT_TRIANGLEFAN wie FUN_00036AB0 (Begin(7)) */
            const int old_zt = prim == 1u && cs[k].zen; /* W304: nur Punkte */
            const int new_zt = sb_visqz_game_depth(1, 1, cs[k].zen);
            unsigned ro = vq758_measure(rtv, dsv, vs_bld, vd, ps, ds_bld, old_zt ? ds_test : ds_off);
            r = vq758_measure(rtv, dsv, vs_bld, vd, ps, ds_bld, new_zt ? ds_test : ds_off);
            printf("VISQ758 %-52s alt %3u neu %3u (erwartet %u/%u)\n", cs[k].what, ro, r, cs[k].old_n, cs[k].new_n);
            V7(ro == cs[k].old_n, "alte Regel: Testaufbau zeigt den Fehler nicht");
            V7(r == cs[k].new_n, "neue Regel: Pixelzahl falsch");
        }
    }
    if (ds_bld) { ID3D11DepthStencilState_Release(ds_bld); }
    if (ds_test) { ID3D11DepthStencilState_Release(ds_test); }
    if (ds_off) { ID3D11DepthStencilState_Release(ds_off); }
    if (ps) { ID3D11PixelShader_Release(ps); }
    for (k = 0; k < 3u; k++) { if (vs_disc[k]) { ID3D11VertexShader_Release(vs_disc[k]); } }
    if (vs_bld) { ID3D11VertexShader_Release(vs_bld); }
    if (dsv) { ID3D11DepthStencilView_Release(dsv); }
    if (tz) { ID3D11Texture2D_Release(tz); }
    if (rtv) { ID3D11RenderTargetView_Release(rtv); }
    if (tx) { ID3D11Texture2D_Release(tx); }
#undef V7
    printf("VISQ758 (W758): %d Faelle (Tiefentest im Sichtbarkeitstest fuer jede Primitive: LoC-Sonnenscheibe hinter Gebaeude 0, "
           "freier Himmel unveraendert): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W722 (#212): Instanzen eines Netzes gemeinsam zuordnen (icm_inst_assign). Waffenwahl-Module des LoC-Cockpits der zweiten
 * Generation (Lauf n_dodge2g): vier gleiche Netze untereinander, beim Ausweichschritt Sprung 0,034 NDC zum eigenen und 0,062 zum
 * Nachbarmodul - die Einzelwahl (W91: 0,062 < 2 x 0,034) ist mehrdeutig, die gemeinsame Zuordnung trifft jedes Modul. Gegenproben:
 * echte Mehrdeutigkeit (zwei Kandidaten gleich weit, Gruppe hilft nicht), Instanz neu im Bild (ohne Partner), Grenze der
 * Eindeutigkeit beidseitig, ICM_INST_TIE, mehr als ICM_INST_MAX Instanzen keine Aussage. */
static double g_inst722_us;
static void test_inst722(void)
{
    int n = 0, fail = 0, i, j;
    double c[ICM_INST_MAX * ICM_INST_MAX];
    static const double step[4] = { 0.034, 0.062, 0.2, 0.35 };
#define IA(cond, msg) do { n++; if (!(cond)) { fail++; printf("INST722 %s\n", msg); } } while (0)
    for (i = 0; i < 4; i++) { for (j = 0; j < 4; j++) { c[i * 4 + j] = step[abs(i - j)]; } }
    IA(step[1] < 2.0 * step[0], "Testaufbau: Einzelwahl nicht mehrdeutig");
    for (i = 0; i < 4; i++) { IA(icm_inst_assign(c, 4, 4, i) == i, "Waffenwahl-Modul: gemeinsame Zuordnung trifft nicht das eigene Modul"); }
    /* echte Mehrdeutigkeit: Instanz 0 genau zwischen zwei Kandidaten, kein anderer Draw bindet einen davon */
    c[0] = 0.05; c[1] = 0.05;
    IA(icm_inst_assign(c, 1, 2, 0) == -1, "zwei gleich weite Kandidaten ohne Gruppe: trotzdem gewaehlt");
    /* neu im Bild: Instanz ohne nahen Kandidaten (alle Spruenge > ICM_INST_FREE) */
    c[0] = 0.9; c[1] = 0.8;
    IA(icm_inst_assign(c, 1, 2, 0) == -1, "Instanz neu im Bild bekam einen Partner");
    /* Grenze: Mehrkosten = eigener Sprung (knapp darueber eindeutig, knapp darunter nicht); zwei Instanzen, zwei Kandidaten */
    c[0] = 0.1; c[1] = 0.2 * 1.01; c[2] = 0.3; c[3] = 0.1; /* Tausch kostet 0,202 + 0,3 - 0,2 = 0,302 mehr >= 0,1 */
    IA(icm_inst_assign(c, 2, 2, 0) == 0, "Grenze knapp eindeutig: keine Wahl");
    c[0] = 0.1; c[1] = 0.15; c[2] = 0.13; c[3] = 0.1; /* Tausch 0,28 gegen 0,2: Mehrkosten 0,08 < 0,1 */
    IA(icm_inst_assign(c, 2, 2, 0) == -1, "Grenze knapp mehrdeutig: gewaehlt");
    c[0] = 0.005; c[1] = 0.009; c[2] = 0.009; c[3] = 0.005; /* beide Summen praktisch null */
    IA(icm_inst_assign(c, 2, 2, 0) == 0, "ICM_INST_TIE: praktisch gleich nah nicht gewaehlt");
    c[0] = 0.02; c[1] = 0.025; c[2] = 0.025; c[3] = 0.02; /* Summen ueber ICM_INST_TIE, Mehrkosten 0,01 < 0,02 */
    IA(icm_inst_assign(c, 2, 2, 0) == -1, "ICM_INST_TIE knapp aussen gewaehlt");
    IA(icm_inst_assign(c, ICM_INST_MAX + 1, 2, 0) == -1, "mehr als ICM_INST_MAX Instanzen mit Aussage");
    { /* Kosten im Swap-Pfad (KONZEPT Abschnitt 28): schlechtester Fall 6 x 6, Module mit Wackeln (Zufall), je Aufruf */
        LARGE_INTEGER q0, q1, qf;
        int it, hit = 0;
        QueryPerformanceFrequency(&qf);
        QueryPerformanceCounter(&q0);
        for (it = 0; it < 2000; it++) {
            for (i = 0; i < 6; i++) { for (j = 0; j < 6; j++) { c[i * 6 + j] = 0.06 * (double)abs(i - j) + (double)frand(0.0f, 0.04f); } }
            hit += icm_inst_assign(c, 6, 6, it % 6) == it % 6;
        }
        QueryPerformanceCounter(&q1);
        g_inst722_us = (double)(q1.QuadPart - q0.QuadPart) * 1e6 / (double)qf.QuadPart / 2000.0;
        IA(g_inst722_us < 50.0, "Kosten je Aufruf (6 x 6) ueber 50 us");
        IA(hit > 1500, "Zufalls-Wackeln: zu wenige richtige Zuordnungen");
    }
#undef IA
    printf("INST722 (W722): %d Faelle (Instanzen eines Netzes gemeinsam zuordnen: Waffenwahl-Module beim Ausweichen, echte "
           "Mehrdeutigkeit, neu im Bild, Grenzen; 6 x 6 je Aufruf %.1f us): %d Fehler\n", n, g_inst722_us, fail);
    g_fail += fail;
}

/* W721 (#219/#221/#218) R1 nur, was vor dem Auge bleibt (icm_lerp_reveals/icm_bez_front), Testkamera e721_cam (Nahebene d = 0,1).
 * Faelle: Teil faehrt mit der Kamera zwischen Auge und Nahebene (eigener VT) - beim Drehen in voller Fahrt rueckt die R1-Bahn vor
 * die Nahebene, bei reiner Fahrt bzw. reiner Drehung nicht; knapp hinter dem Auge (w im Zwischenbild > 0, z < 0) unsichtbar;
 * in der Welt ruhende Punkte nie (Bahn linear); Partner vor der Nahebene ist nicht die Regel (sichtbar wie im Vortick);
 * Scheitel-Grenze b^2 = ac beidseitig; Abgleich mit der Bahn, die die Wiedergabe zeichnet (lerp(ca * E(t), cn * D(t), t),
 * K(t) = lerp der Kameras) an 999 Phasen. */
static void test_eye721(void)
{
    int n = 0, fail = 0;
    double E1[16], Di[16];
    float ca[4][4], cn[4][4];
#define EY(cond, msg) do { n++; if (!(cond)) { fail++; printf("EYE721 %s\n", msg); } } while (0)
    /* eigener VT: in der Kamera ruhend, zwischen Auge und Nahebene (Sichttiefe 0,05), 2 seitlich; Gierung 0,3 rad, Fahrt 6 je Tick */
    e721_cam(E1, 0.3, 6.0); icm_inv(Di, E1);
    e721_pt(ca, 2.0, 0.05); e721_pt(cn, 2.0, 0.05);
    EY(icm_lerp_reveals((const float (*)[4])cn, (const float (*)[4])ca, E1, Di), "am Auge fest, Drehen in Fahrt: Nahebene nicht erkannt");
    EY(e721_path_front((const float (*)[4])ca, (const float (*)[4])cn, E1) == 1, "Gegenprobe: Wiedergabe-Bahn bleibt hinter der Nahebene");
    e721_cam(E1, 0.0, 6.0); icm_inv(Di, E1);
    EY(!icm_lerp_reveals((const float (*)[4])cn, (const float (*)[4])ca, E1, Di), "am Auge fest, reine Fahrt als aufgedeckt");
    EY(e721_path_front((const float (*)[4])ca, (const float (*)[4])cn, E1) == 0, "Gegenprobe reine Fahrt: Bahn vor der Nahebene");
    e721_cam(E1, 0.3, 0.0); icm_inv(Di, E1);
    EY(!icm_lerp_reveals((const float (*)[4])cn, (const float (*)[4])ca, E1, Di), "am Auge fest, reine Drehung als aufgedeckt");
    EY(e721_path_front((const float (*)[4])ca, (const float (*)[4])cn, E1) == 0, "Gegenprobe reine Drehung: Bahn vor der Nahebene");
    /* knapp hinter dem Auge (-0,05): Kontrollpunkt vor dem Auge (w > 0), aber hinter der Nahebene - unsichtbar, keine Regel */
    e721_cam(E1, 0.3, 6.0); icm_inv(Di, E1);
    e721_pt(ca, 2.0, -0.05); e721_pt(cn, 2.0, -0.05);
    EY(!icm_lerp_reveals((const float (*)[4])cn, (const float (*)[4])ca, E1, Di), "vor dem Auge, hinter der Nahebene als aufgedeckt");
    EY(e721_path_front((const float (*)[4])ca, (const float (*)[4])cn, E1) == 0, "Gegenprobe: Bahn vor der Nahebene");
    /* in der Welt ruhend hinter der Nahebene: cn = ca * E1 -> Bahn linear, nie davor */
    e721_pt(ca, 2.0, 0.05); e721_mul(cn, (const float (*)[4])ca, E1);
    EY(cn[0][2] < 0.0f, "Testaufbau: Weltpunkt im Tick N vor der Nahebene");
    EY(!icm_lerp_reveals((const float (*)[4])cn, (const float (*)[4])ca, E1, Di), "in der Welt ruhend als aufgedeckt");
    /* Partner vor der Nahebene: sichtbar wie im Vortick, nicht die Regel */
    e721_pt(ca, 2.0, 0.5); e721_pt(cn, 2.0, 0.05);
    EY(!icm_lerp_reveals((const float (*)[4])cn, (const float (*)[4])ca, E1, Di), "Partner vor der Nahebene als aufgedeckt");
    /* weit hinter dem Auge (5): Kontrollpunkt bleibt dahinter */
    e721_pt(ca, 2.0, -5.0); e721_pt(cn, 2.0, -5.0);
    EY(!icm_lerp_reveals((const float (*)[4])cn, (const float (*)[4])ca, E1, Di), "am Auge fest 5 hinter dem Auge als aufgedeckt");
    EY(e721_path_front((const float (*)[4])ca, (const float (*)[4])cn, E1) == 0, "Gegenprobe 5 hinter dem Auge: Bahn davor");
    /* Scheitel: z(t) = (1-t)^2 a + 2t(1-t) b + t^2 c, a, c < 0 -> positiv genau bei b > 0 und b^2 > ac */
    EY(!icm_bez_front(-1.0, 0.99, -1.0) && icm_bez_front(-1.0, 1.01, -1.0), "Scheitel a = c = -1: Grenze b = 1");
    EY(!icm_bez_front(-4.0, 1.99, -1.0) && icm_bez_front(-4.0, 2.01, -1.0), "Scheitel a = -4, c = -1: Grenze b = 2");
    EY(!icm_bez_front(-1.0, -0.5, -1.0) && !icm_bez_front(-1.0, 0.0, -1.0), "Kontrollpunkt hinter dem Auge als aufgedeckt");
    EY(!icm_bez_front(0.5, 3.0, -1.0) && !icm_bez_front(-1.0, 3.0, 0.5), "Tick oder Vortick vor dem Auge als Regel");
    EY(icm_bez_front(0.0, 0.01, -1.0), "Bezug auf der Augenebene im Vortick, Kontrollpunkt davor: nicht erkannt");
#undef EY
    printf("EYE721 (W721): %d Faelle (R1-Bahn rueckt vor die Nahebene: am Auge fest beim Drehen in Fahrt ja, reine Fahrt/Drehung/"
           "hinter der Nahebene/Welt ruhend/Partner sichtbar nein, Scheitelgrenze, Abgleich Wiedergabe-Bahn): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W744 (#219): Vertex-Lerp neuer Eingangsdaten nur, wenn JEDER Vertex derselbe Weltpunkt ist (icm_raw_all_same). Testkamera wie
 * e721 (Sichtraum (x, y, d), Clip = (x, y, d - 0,1, d)), faehrt je Tick 1,5 nach vorn (+z). Netz aus 9 Vertices, Bezuege wie die
 * Aufzeichnung (erster, 1/3, 2/3, letzter: Index 0, 2, 5, 8). Faelle: gleiche Weltpunkte (gleiche Daten) und kamera-relativ neu
 * gebackenes Netz (andere Objekt-Lagen, Matrix gleicht aus) lerpen; ein Nicht-Bezug an anderer Stelle (Gelaende-Netz mit neuer
 * Detailstufe, gleiche Vertexzahl) besteht die 4-Bezuege-Pruefung W623 und faellt in der vollen Pruefung durch; Vertex in beiden
 * Ticks hinter dem Auge gleichwertig, Vorzeichenwechsel von w nicht; Restweg-Grenze ICM_RAW_NDC beidseitig. */
static void r744_cam(float m[16], double cz)
{
    memset(m, 0, 16 * sizeof m[0]);
    m[0] = 1.0f; m[5] = 1.0f; m[10] = 1.0f; m[11] = 1.0f;
    m[14] = (float)(-cz - 0.1); m[15] = (float)-cz;
}
static void r744_step(double D[16], const float ma[16], const float mb[16])
{
    double a[16], ai[16], b[16];
    int k;
    for (k = 0; k < 16; k++) { a[k] = ma[k]; b[k] = mb[k]; }
    icm_inv(ai, a);
    icm_mul(D, ai, b);
}
static int r744_refs_same(const float (*P0)[4], const float m0[16], const float (*P1)[4], const float m1[16], unsigned n, const double D[16])
{
    float c0[4][4], c1[4][4];
    icm_rest_t r;
    int q, j;
    for (q = 0; q < 4; q++) {
        const unsigned k = (n - 1u) * (unsigned)q / 3u;
        for (j = 0; j < 4; j++) {
            c0[q][j] = P0[k][0] * m0[j] + P0[k][1] * m0[4 + j] + P0[k][2] * m0[8 + j] + P0[k][3] * m0[12 + j];
            c1[q][j] = P1[k][0] * m1[j] + P1[k][1] * m1[4 + j] + P1[k][2] * m1[8 + j] + P1[k][3] * m1[12 + j];
        }
    }
    icm_rest((const float (*)[4])c0, (const float (*)[4])c1, D, &r);
    return icm_rest_same_points(&r);
}
static void test_raw744(void)
{
    int n = 0, fail = 0, k;
    float ma[16], mb[16], P0[9][4], P1[9][4];
    double D[16];
#define RW(cond, msg) do { n++; if (!(cond)) { fail++; printf("RAW744 %s\n", msg); } } while (0)
    r744_cam(ma, 0.0); r744_cam(mb, 1.5); r744_step(D, ma, mb);
    for (k = 0; k < 9; k++) { /* Gelaende vor der Kamera: x -40..40, Boden y = -3, z 20..100 */
        P0[k][0] = -40.0f + 10.0f * (float)k; P0[k][1] = -3.0f; P0[k][2] = 20.0f + 10.0f * (float)k; P0[k][3] = 1.0f;
    }
    memcpy(P1, P0, sizeof P1);
    RW(icm_raw_all_same((const float (*)[4])P0, ma, (const float (*)[4])P1, mb, 9u, D), "gleiche Weltpunkte als verschieden");
    for (k = 0; k < 9; k++) { P1[k][2] = P0[k][2] - 1.5f; } /* kamera-relativ gebacken: Objekt-Lage folgt der Kamera, Matrix ohne Fahrt */
    RW(icm_raw_all_same((const float (*)[4])P0, ma, (const float (*)[4])P1, ma, 9u, D), "kamera-relativ gebackenes Netz als verschieden");
    memcpy(P1, P0, sizeof P1);
    P1[4][0] = 300.0f; P1[4][2] = 400.0f; /* Nicht-Bezug (Index 4) an anderer Stelle: neue Detailstufe, gleiche Vertexzahl */
    RW(r744_refs_same((const float (*)[4])P0, ma, (const float (*)[4])P1, mb, 9u, D), "Testaufbau: 4 Bezuege sollen bestehen (W623)");
    RW(!icm_raw_all_same((const float (*)[4])P0, ma, (const float (*)[4])P1, mb, 9u, D), "Nicht-Bezug an anderem Weltpunkt nicht erkannt");
    memcpy(P1, P0, sizeof P1);
    P1[3][0] = P0[3][0] + (float)(0.019 * 48.5); /* Vertex 3 bei z 50 (Sichttiefe im Tick 48,5): Restweg 0,019 NDC (Grenze 0,02) */
    RW(icm_raw_all_same((const float (*)[4])P0, ma, (const float (*)[4])P1, mb, 9u, D), "Restweg 0,019 NDC als verschieden");
    P1[3][0] = P0[3][0] + (float)(0.021 * 48.5);
    RW(!icm_raw_all_same((const float (*)[4])P0, ma, (const float (*)[4])P1, mb, 9u, D), "Restweg 0,021 NDC als gleich");
    memcpy(P1, P0, sizeof P1);
    P0[6][2] = -5.0f; P1[6][2] = -5.0f; /* in beiden Ticks hinter dem Auge: unsichtbar, gleichwertig (wie icm_rest) */
    RW(icm_raw_all_same((const float (*)[4])P0, ma, (const float (*)[4])P1, mb, 9u, D), "hinter dem Auge in beiden Ticks als verschieden");
    P1[6][2] = 10.0f; /* Vorzeichenwechsel von w: nicht derselbe Punkt */
    RW(!icm_raw_all_same((const float (*)[4])P0, ma, (const float (*)[4])P1, mb, 9u, D), "Vorzeichenwechsel von w als gleich");
#undef RW
    printf("RAW744 (W744): %d Faelle (Vertex-Lerp neuer Eingangsdaten: alle Vertices derselbe Weltpunkt; Nicht-Bezug an anderer "
           "Stelle besteht 4 Bezuege, faellt voll durch; Grenze, hinter dem Auge, w-Wechsel): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W693 (#202): Kamera eines Ziels aus seinen 3D-Draws (icm_cam_pick). Regel 1: Matrix, die >= ICM_CAM_DRAWS Draws teilen -
 * LoC zeichnet Objekte mit eigener Matrix VOR dem Gelaende, gemessen bis 55 verschiedene Matrizen vor der ersten Kamera-
 * Matrix, vollere Szenen mehr als 64 (Gegenprobe: die fruehere 64er-Tabelle verfehlt sie). Regel 2: Karten mit dem Gelaende
 * als EIN Netz (Mission 06/08/09) - Matrix mit den meisten Vertices, die der Himmel bestaetigt (Spalten x, y, w gleich,
 * eigene Tiefe, weniger Vertices). Faelle: Kamera hinter 70 Objekten (+ Rang), Kamera zuerst (alt = neu), 2000 Draws mit 8 verstreuten Kamera-
 * Draws, Gleichstand, leer, -0/+0; Regel 2: Gelaende hinter 150 Objekten, ohne Himmel keine Kamera, groesseres Objekt ohne
 * Himmel verliert, Himmel allein ist keine Kamera, 7 gleiche Matrizen ohne Himmel = keine Kamera. */
static float cm_mats[2048][16];
static unsigned cm_nv[2048];
static int cm_old_table(const float (*mt)[16], unsigned n, unsigned *cnt) /* fruehere Zaehlung (W376..W674), nur Gegenprobe */
{
    enum { NC = 64 };
    unsigned cidx[NC], cn[NC], nc = 0, i, k, best = 0;
    for (i = 0; i < n; i++) {
        for (k = 0; k < nc; k++) { if (memcmp(mt[cidx[k]], mt[i], 64) == 0) { cn[k]++; break; } }
        if (k == nc && nc < NC) { cidx[nc] = i; cn[nc] = 1; nc++; }
    }
    *cnt = 0;
    if (!nc) { return -1; }
    for (k = 1; k < nc; k++) { if (cn[k] > cn[best]) { best = k; } }
    *cnt = cn[best];
    return (int)cidx[best];
}
static void cm_obj(float m[16], unsigned id)
{
    int k;
    for (k = 0; k < 16; k++) { m[k] = (k % 5 == 0) ? 1.0f : 0.0f; }
    m[12] = 430000.0f + (float)id; m[13] = 33000.0f; m[14] = 484000.0f + 0.5f * (float)id; /* eigene Lage je Objekt */
}
static void cm_cam(float m[16])
{
    int k;
    for (k = 0; k < 16; k++) { m[k] = (k % 5 == 0) ? 1.0f : 0.0f; }
    m[0] = 1.29904f; m[5] = 1.73205f; m[10] = 1.0001f; m[11] = 1.0f; m[14] = -0.5f; m[15] = 0.0f; /* Projektion */
}
static void cm_sky(float m[16], const float cam[16]) /* Himmel: Spalten x, y, w der Kamera, eigene Tiefe (Spalte z) */
{
    memcpy(m, cam, 64);
    m[2] = 0.0f; m[6] = 0.0f; m[10] = 0.0f; m[14] = 0.9999f;
}
static icm_pick_t cm_res;
static const float *cm_run(unsigned n)
{
    static icm_mv_t v[2048];
    static icm_run_t runs[2048];
    unsigned i;
    for (i = 0; i < n; i++) { v[i].m = cm_mats[i]; v[i].nv = cm_nv[i] ? cm_nv[i] : 3u; }
    icm_cam_pick(v, n, runs, &cm_res);
    return cm_res.cam;
}
static void test_cammajor(void)
{
    int n = 0, fail = 0, old;
    unsigned i, oc;
    const float *r;
    float cam[16];
#define CM(cond, msg) do { n++; if (!(cond)) { fail++; printf("CAMMAJOR %s\n", msg); } } while (0)
    cm_cam(cam);
    memset(cm_nv, 0, sizeof cm_nv);
    for (i = 0; i < 70u; i++) { cm_obj(cm_mats[i], i); }
    for (i = 70u; i < 90u; i++) { memcpy(cm_mats[i], cam, sizeof cam); }
    old = cm_old_table((const float (*)[16])cm_mats, 90u, &oc);
    CM(old >= 0 && memcmp(cm_mats[old], cam, sizeof cam) != 0 && oc == 1u, "Gegenprobe: 64er-Tabelle verfehlt die Kamera nicht");
    r = cm_run(90u);
    CM(r == cm_mats[70] && cm_res.how == 1u && cm_res.mcnt == 20u, "70 Objekte vor dem Gelaende: Kamera (20 Draws) nicht gefunden");
    CM(cm_res.rank == 70u, "Rang der Kamera hinter 70 Objekten");
    for (i = 0; i < 90u; i++) { if (i % 3u) { cm_obj(cm_mats[i], i); } else { memcpy(cm_mats[i], cam, sizeof cam); } }
    old = cm_old_table((const float (*)[16])cm_mats, 90u, &oc);
    r = cm_run(90u);
    CM(r == cm_mats[0] && cm_res.mcnt == 30u && cm_res.rank == 0u && old == 0 && oc == 30u, "Kamera zuerst: alt und neu gleich (Rang 0)");
    for (i = 0; i < 2000u; i++) { cm_obj(cm_mats[i], i); }
    for (i = 0; i < 8u; i++) { memcpy(cm_mats[100u + i * 237u], cam, sizeof cam); }
    r = cm_run(2000u);
    CM(r == cm_mats[100] && cm_res.mcnt == 8u && cm_res.how == 1u, "2000 Draws, 8 Kamera-Draws verstreut");
    for (i = 0; i < 6u; i++) { cm_obj(cm_mats[i], i < 3u ? 7u : 9u); } /* 3x Objekt 7, 3x Objekt 9 */
    cm_obj(cm_mats[0], 9u); cm_obj(cm_mats[3], 7u);                     /* Reihenfolge 9 7 7 7 9 9 */
    r = cm_run(6u);
    CM(r == NULL && cm_res.major == cm_mats[0] && cm_res.mcnt == 3u, "Gleichstand unter 8: haeufigste = zuerst gezeichnete, keine Kamera");
    r = cm_run(1u);
    CM(r == NULL && cm_res.major == cm_mats[0] && cm_res.mcnt == 1u, "ein Draw: keine Kamera");
    r = cm_run(0u);
    CM(r == NULL && cm_res.major == NULL && cm_res.how == 0u, "leer");
    for (i = 0; i < 16u; i++) { memcpy(cm_mats[i], cam, sizeof cam); }
    for (i = 8u; i < 16u; i++) { cm_mats[i][1] = -0.0f; }
    r = cm_run(16u);
    CM(r == cm_mats[0] && cm_res.mcnt == 8u, "-0 und +0 verschieden (bitgleich), Gleichstand -> zuerst gezeichnete");
    /* Regel 2 (Mission 06): 150 Objekte (eigene Matrix, 100..900 Vertices), Gelaende als ein Netz mit der Kamera, Himmel */
    for (i = 0; i < 150u; i++) { cm_obj(cm_mats[i], i); cm_nv[i] = 100u + (i * 37u) % 800u; }
    memcpy(cm_mats[150], cam, sizeof cam); cm_nv[150] = 50487u;
    cm_sky(cm_mats[151], cam); cm_nv[151] = 6u;
    r = cm_run(152u);
    CM(r == cm_mats[150] && cm_res.how == 2u && cm_res.rank == 150u, "Regel 2: Gelaende-Netz mit Himmel nicht als Kamera erkannt");
    r = cm_run(151u);
    CM(r == NULL && cm_res.how == 0u, "Regel 2: ohne Himmel keine Kamera");
    cm_obj(cm_mats[10], 999u); cm_nv[10] = 90000u; /* groesstes Netz ohne Himmel */
    r = cm_run(152u);
    CM(r == cm_mats[150] && cm_res.how == 2u, "Regel 2: groesseres Objekt ohne Himmel verdraengt das Gelaende");
    cm_obj(cm_mats[150], 1500u); /* Gelaende fehlt: der Himmel hat keinen Partner */
    r = cm_run(152u);
    CM(r == NULL, "Regel 2: Himmel allein ist keine Kamera");
    for (i = 0; i < 7u; i++) { memcpy(cm_mats[i], cam, sizeof cam); cm_nv[i] = 600u; }
    for (i = 7u; i < 20u; i++) { cm_obj(cm_mats[i], i); cm_nv[i] = 600u; }
    r = cm_run(20u);
    CM(r == NULL && cm_res.mcnt == 7u, "7 gleiche Matrizen ohne Himmel: keine Kamera (ICM_CAM_DRAWS)");
    memcpy(cm_mats[7], cam, sizeof cam);
    r = cm_run(20u);
    CM(r == cm_mats[0] && cm_res.how == 1u && cm_res.mcnt == 8u, "8 gleiche Matrizen: Kamera nach Regel 1");
    cm_sky(cm_mats[20], cam); cm_nv[20] = 6u; /* Himmel bestaetigt dieselbe Matrix: Regel 1, keine Abweichung */
    r = cm_run(21u);
    CM(r == cm_mats[0] && cm_res.how == 1u && cm_res.dif == 0u, "Regel 1 mit Himmel: gleiche Wahl");
    for (i = 0; i < 9u; i++) { cm_obj(cm_mats[i], 4242u); cm_nv[i] = 100u; } /* 9 gleiche Objekt-Matrizen (z. B. Bauteile) */
    memcpy(cm_mats[9], cam, sizeof cam); cm_nv[9] = 40000u;                   /* Gelaende-Netz + Himmel (Index 20) */
    r = cm_run(21u);
    CM(r == cm_mats[9] && cm_res.how == 2u && cm_res.dif == 1u, "Himmel schlaegt 9 gleiche Objekt-Matrizen (Mission 06)");
#undef CM
    printf("CAMMAJOR (W693): %d Faelle (Regel 1: Kamera hinter 70 Objekt-Matrizen + Rang, Gegenprobe 64er-Tabelle, Kamera zuerst = "
           "alt, verstreut, Gleichstand, leer, -0, 7/8 Draws; Regel 2: Gelaende-Netz + Himmel, ohne Himmel, groesseres Objekt, "
           "Himmel allein): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W759 (#234): SB-Replay-Himmelskamera. Das Weltziel enthaelt viele vorab transformierte Draws (P2 im RT): ihre Matrix ist die
 * Bildabbildung des Ziels (Pixel -> Clip, 512 x 512), fuer alle bitgleich, und hatte mehr Draws als die Gelaendestreifen mit der
 * Kamera (Befund: 40 gegen 25 in der Liste). Faelle: Gegenprobe icm_cam_pick (alle gleichrangig) waehlt die Bildabbildung,
 * icm_cam_pick_pre die Gelaende-Kamera; Weltbezug eines Gelaendestreifens mit falscher Kamera 0, mit richtiger 1; Ziel ohne
 * Kamera unter den Draws mit Weltlage (SB-Hangar) und Ziel nur aus P2 (LoC-Schattenpass) behalten die Bildabbildung wie bisher;
 * ohne P2 gleich icm_cam_pick; Partner aus der Nachbarzeile (gleiche Vertexzahl, 5 Einheiten weiter) faellt mit der Kamera durch
 * W744 (icm_raw_all_same). */
static void c759_px(float m[16], float w, float h)
{
    memset(m, 0, 16 * sizeof m[0]);
    m[0] = 2.0f / w; m[5] = -2.0f / h; m[10] = 1.0f; m[12] = -1.0f; m[13] = 1.0f; m[15] = 1.0f;
}
static icm_mv_t c759_v[128], c759_t[128];
static icm_run_t c759_r[128];
static unsigned char c759_pre[128];
static const float *c759_pick(const int *art, unsigned n, icm_pick_t *r) /* art: 0 = P2, 1 = Gelaende (Kamera), 2 = Objekt */
{
    unsigned i;
    for (i = 0; i < n; i++) { c759_v[i].m = cm_mats[i]; c759_v[i].nv = 54u; c759_pre[i] = (unsigned char)(art[i] == 0); }
    icm_cam_pick_pre(c759_v, c759_pre, n, c759_t, c759_r, r);
    return r->cam;
}
static void test_cam759(void)
{
    int n = 0, fail = 0, k, art[128];
    unsigned i;
    float px[16], cam[16], ma[16], P0[12][4], P1[12][4];
    double VPi[16], PXi[16], D[16], c[16];
    icm_pick_t r;
    const float *pc;
#define CQ(cond, msg) do { n++; if (!(cond)) { fail++; printf("CAM759 %s\n", msg); } } while (0)
    c759_px(px, 512.0f, 512.0f);
    cm_cam(cam);
    for (i = 0; i < 80u; i++) { /* Reihenfolge wie im Befund: Gelaende-Zeilen, dazwischen P2-Stuecke und Objekte */
        art[i] = (i % 16u < 8u) ? 0 : (i % 16u < 13u) ? 1 : 2;
        if (art[i] == 0) { memcpy(cm_mats[i], px, sizeof px); }
        else if (art[i] == 1) { memcpy(cm_mats[i], cam, sizeof cam); }
        else { cm_obj(cm_mats[i], i); }
    }
    for (i = 0; i < 80u; i++) { c759_t[i].m = cm_mats[i]; c759_t[i].nv = 54u; }
    icm_cam_pick(c759_t, 80u, c759_r, &r);
    CQ(r.cam != NULL && memcmp(r.cam, px, sizeof px) == 0 && r.mcnt == 40u, "Gegenprobe: gleichrangig gewinnt die Bildabbildung nicht");
    pc = c759_pick(art, 80u, &r);
    CQ(pc != NULL && memcmp(pc, cam, sizeof cam) == 0 && r.how == 1u && r.mcnt == 25u, "Vorrang: Kamera der Gelaendestreifen nicht gefunden");
    for (k = 0; k < 16; k++) { c[k] = cam[k]; }
    CQ(icm_inv(VPi, c), "Testaufbau: Kamera invertierbar");
    for (k = 0; k < 16; k++) { c[k] = px[k]; }
    CQ(icm_inv(PXi, c), "Testaufbau: Bildabbildung invertierbar");
    CQ(icm_cam_rel(cam, c, PXi) != 1, "Gelaendestreifen mit der Bildabbildung als Kamera hat Weltbezug");
    for (k = 0; k < 16; k++) { c[k] = cam[k]; }
    CQ(icm_cam_rel(cam, c, VPi) == 1, "Gelaendestreifen ohne Weltbezug zur richtigen Kamera");
    for (i = 0; i < 80u; i++) { if (art[i] == 1) { art[i] = 2; cm_obj(cm_mats[i], 500u + i); } } /* Hangar: nur Objekte und P2 */
    pc = c759_pick(art, 80u, &r);
    CQ(pc != NULL && memcmp(pc, px, sizeof px) == 0 && r.mcnt == 40u, "ohne Kamera unter den Draws mit Weltlage: Bildabbildung wie bisher");
    for (i = 0; i < 40u; i++) { art[i] = 0; memcpy(cm_mats[i], px, sizeof px); } /* Schattenpass: nur P2 */
    pc = c759_pick(art, 40u, &r);
    CQ(pc != NULL && memcmp(pc, px, sizeof px) == 0 && r.how == 1u, "Ziel nur aus P2: Bildabbildung als Kamera wie bisher");
    for (i = 0; i < 30u; i++) { art[i] = (i < 12u) ? 1 : 2; if (i < 12u) { memcpy(cm_mats[i], cam, sizeof cam); } else { cm_obj(cm_mats[i], i); } }
    pc = c759_pick(art, 30u, &r);
    for (i = 0; i < 30u; i++) { c759_t[i].m = cm_mats[i]; c759_t[i].nv = 54u; }
    {
        icm_pick_t r0;
        icm_cam_pick(c759_t, 30u, c759_r, &r0);
        CQ(pc == r0.cam && r.how == r0.how && r.rank == r0.rank && r.mcnt == r0.mcnt, "ohne P2: Ergebnis wie icm_cam_pick");
    }
    r744_cam(ma, 0.0); r744_step(D, ma, ma); /* Kamera steht (Himmelskamera ueber dem VT) */
    for (k = 0; k < 12; k++) { /* Gelaendestreifen: zwei Reihen x -30..30, Boden y = -20, Zeile z 60 bzw. 65 */
        P0[k][0] = -30.0f + 10.0f * (float)(k % 6); P0[k][1] = -20.0f; P0[k][2] = 60.0f + 5.0f * (float)(k / 6); P0[k][3] = 1.0f;
        memcpy(P1[k], P0[k], sizeof P1[k]);
        P1[k][2] += 5.0f; /* Nachbarzeile: gleiche Vertexzahl, gleiches Muster, 5 Einheiten weiter */
    }
    CQ(icm_raw_all_same((const float (*)[4])P0, ma, (const float (*)[4])P0, ma, 12u, D), "derselbe Streifen als verschieden");
    CQ(!icm_raw_all_same((const float (*)[4])P0, ma, (const float (*)[4])P1, ma, 12u, D), "Partner aus der Nachbarzeile als gleich");
#undef CQ
    printf("CAM759 (W759): %d Faelle (Kamera eines Ziels mit Vorrang der Draws mit Weltlage: Gegenprobe Bildabbildung, Gelaende-"
           "Kamera, Weltbezug, Hangar und Schattenpass wie bisher, ohne P2 gleich, Nachbarzeile durch W744): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W623 (#170): eine Schattenzeit je Zwischenbild. Kamera und Lichtkamera bewegen sich je Tick (Licht folgt dem Spieler),
 * S = Clip -> Schatten-Texel. Tiefenpass mit L_N (Werfer: Objekt-Lerp, icm_disp(L_N-1, L_N, 1)), Empfaenger-Texgen
 * lerp(P * T_N, T_N, t) mit P = icm_tg_prev. Soll: fuer jeden Punkt eines Objekts trifft die Texgen genau die Stelle, an
 * die der Tiefenpass denselben Punkt zeichnet (ruhend und bewegt, alle t); ruhend ist die Texgen genau T_N. Gegenprobe:
 * die bisherige registerweise Texgen lerp(T_N-1, T_N) gegen einen Tiefenpass mit L_N weicht ab (der Test misst etwas). */
static void test_shtg(void)
{
    static const double S[16] = { 900, 0, 0, 0,  0, -900, 0, 0,  0, 0, 511.9375, 0,  900, 900, 0, 1 };
    static const double pts[3][4] = { { 0.5, 0.2, 0.1, 1 }, { -1.0, 0.0, 0.7, 1 }, { 0.3, -0.4, -0.6, 1 } };
    const double ts[3] = { 0.25, 0.5, 0.75 };
    double VPa[16], VPb[16], La[16], Lb[16], E1[16], Ai[16], K[16], xD[16], xE[16], Wa[16], Wb[16];
    double ma[16], mb[16], la[16], lb[16], Tn[16], Ta[16], P[16], Tp[16], LS[16];
    int n = 0, fail = 0, mv, k, q, j;
    double emax, eold = 0.0;
    ch_cam(VPa, 0.0, 0.0, 0.0);
    ch_cam(VPb, 0.0, 0.5, 3.0);
    /* Lichtkamera: orthografisch von oben, Mitte folgt dem Spieler (0,5 m je Tick, auf Texel gerastet ist hier egal) */
    memset(La, 0, sizeof La);
    La[0] = 0.01; La[6] = 0.01; La[9] = 0.001; La[15] = 1.0; La[14] = 0.5;
    memcpy(Lb, La, sizeof Lb);
    Lb[13] = -0.005; /* verschoben */
    icm_inv(Ai, VPa); icm_mul(E1, Ai, VPb);
    n++; if (!icm_disp(La, Lb, 1.0, K, xD, xE)) { fail++; }
    for (mv = 0; mv < 2; mv++) {
        ch_trans(Wa, 1.0, 0.0, 12.0);
        ch_trans(Wb, mv ? 3.0 : 1.0, 0.0, 12.0);
        icm_mul(ma, Wa, VPa); icm_mul(mb, Wb, VPb);   /* Kamera-mvp der Listen */
        icm_mul(la, Wa, La); icm_mul(lb, Wb, Lb);     /* Tiefenpass-mvp der Listen */
        icm_mul(LS, Lb, S); icm_mul(Tn, Wb, LS);      /* T_N */
        icm_mul(LS, La, S); icm_mul(Ta, Wa, LS);      /* T_N-1 (bisher registerweise) */
        n++; if (!icm_tg_prev(P, mb, ma, E1)) { fail++; continue; }
        icm_mul(Tp, P, Tn);
        emax = 0.0;
        for (k = 0; k < 16; k++) { emax = fmax(emax, fabs(Tp[k] - Tn[k]) / (1.0 + fabs(Tn[k]))); }
        if (!mv) { n++; if (emax > 1e-9) { fail++; printf("SHTG ruhend: P*T_N != T_N (%.2e)\n", emax); } }
        for (k = 0; k < 3; k++) {
            const double t = ts[k];
            double m0[16], m1[16];
            icm_mul(m0, lb, xD); icm_mul(m1, la, xE); /* Werfer im Tiefenpass (R1 mit L_N) */
            emax = 0.0;
            for (q = 0; q < 3; q++) {
                double c0[4], c1[4], cl[4], s[4], g0[4], g1[4], g[4], go[4], ga[4];
                ch_clip(pts[q], m0, c0); ch_clip(pts[q], m1, c1);
                for (j = 0; j < 4; j++) { cl[j] = c1[j] + t * (c0[j] - c1[j]); }
                ch_clip(cl, S, s);                         /* Texel, an den der Tiefenpass den Punkt zeichnet */
                ch_clip(pts[q], Tp, g1); ch_clip(pts[q], Tn, g0);
                for (j = 0; j < 4; j++) { g[j] = g1[j] + t * (g0[j] - g1[j]); } /* neue Texgen */
                emax = fmax(emax, fmax(fabs(g[0] / g[3] - s[0] / s[3]), fabs(g[1] / g[3] - s[1] / s[3])));
                ch_clip(pts[q], Ta, ga);
                for (j = 0; j < 4; j++) { go[j] = ga[j] + t * (g0[j] - ga[j]); } /* bisherige Texgen */
                eold = fmax(eold, fmax(fabs(go[0] / go[3] - s[0] / s[3]), fabs(go[1] / go[3] - s[1] / s[3])));
            }
            n++; if (emax > 1e-4) { fail++; printf("SHTG %s t=%.2f: Texgen != Tiefenpass (%.2e Texel)\n", mv ? "bewegt" : "ruhend", t, emax); }
        }
    }
    n++; if (eold < 0.5) { fail++; printf("SHTG Gegenprobe: alte Texgen weicht nur %.2e Texel ab\n", eold); }
    printf("SHTG (W623): %d Faelle (Texgen = Tiefenpass mit L_N, ruhend und bewegt, t=1/4..3/4; Gegenprobe alt %.1f Texel): %d Fehler\n",
           n, eold, fail);
    g_fail += fail;
}

/* W654 SHADOW-FLIP: vorab projizierter Tiefenpass (LoC). Die Werfer kommen als Vertices im Lichtraum v = p * L (eine
 * gemeinsame Bildraum-Matrix, Paarung ueber gleiche Rohdaten), die Lichtkamera folgt dem Spieler und dreht mit der Sicht.
 * Empfaenger lesen mit T_N = p * L_N * S. Soll: Werfer aus Tick N treffen fuer alle t genau die Texgen (Tiefe eingeschlossen);
 * die Regel icm_caster_lerp erkennt neue Vertexdaten (Tick N) bzw. gleiche (Objekt-Lerp ueber die Matrix, W623).
 * Gegenprobe: der bisherige Vertex-Lerp lerp(v_N-1, v_N, t) weicht in Lage und Tiefe ab (Fassade kippt). */
static void test_shp2(void)
{
    static const double S[16] = { 900, 0, 0, 0,  0, -900, 0, 0,  0, 0, 1, 0,  900, 900, 0, 1 };
    static const double pts[3][4] = { { 40.0, 12.0, 3.0, 1 }, { -25.0, 30.0, 8.0, 1 }, { 10.0, -18.0, 1.0, 1 } };
    const double ts[3] = { 0.25, 0.5, 0.75 };
    double La[16], Lb[16], R[16], T[16], Tn[16];
    unsigned ha = 2166136261u, hb = 2166136261u, hs = 2166136261u;
    int n = 0, fail = 0, k, q, j;
    double enew = 0.0, eold = 0.0, zold = 0.0;
    /* Lichtkamera orthografisch, schraeg; Tick N: 0,5 m weiter und 0,5 Grad mit der Sicht gedreht */
    memset(La, 0, sizeof La);
    La[0] = 0.01; La[5] = 0.006; La[6] = 0.008; La[9] = -0.008; La[10] = 0.006; La[15] = 1.0; La[14] = 0.5;
    memset(R, 0, sizeof R);
    R[0] = R[10] = cos(0.5 * 3.14159265358979 / 180.0); R[8] = sin(0.5 * 3.14159265358979 / 180.0); R[2] = -R[8];
    R[5] = R[15] = 1.0;
    ch_trans(T, 0.5, 0.0, 0.0);
    { double tmp[16]; icm_mul(tmp, T, R); icm_mul(Lb, tmp, La); }
    icm_mul(Tn, Lb, S);
    for (q = 0; q < 3; q++) {
        double va[4], vb[4], g[4];
        unsigned w;
        ch_clip(pts[q], La, va); ch_clip(pts[q], Lb, vb); ch_clip(pts[q], Tn, g);
        for (j = 0; j < 3; j++) {
            float fa = (float)va[j], fb = (float)vb[j], fs = (float)pts[q][j];
            memcpy(&w, &fa, 4); ha = (ha ^ w) * 16777619u;
            memcpy(&w, &fb, 4); hb = (hb ^ w) * 16777619u;
            memcpy(&w, &fs, 4); hs = (hs ^ w) * 16777619u;
        }
        for (k = 0; k < 3; k++) {
            const double t = ts[k];
            double vl[4], sn[4], so[4];
            for (j = 0; j < 4; j++) { vl[j] = va[j] + t * (vb[j] - va[j]); }
            ch_clip(vb, S, sn); ch_clip(vl, S, so); /* Texel, an den der Tiefenpass zeichnet: Tick N bzw. Vertex-Lerp */
            enew = fmax(enew, fmax(fmax(fabs(sn[0] - g[0]), fabs(sn[1] - g[1])), 1800.0 * fabs(sn[2] - g[2])));
            eold = fmax(eold, fmax(fabs(so[0] - g[0]), fabs(so[1] - g[1])));
            zold = fmax(zold, fabs(so[2] - g[2]));
        }
    }
    n++; if (icm_caster_lerp(ha, hb)) { fail++; printf("SHP2: neue Vertexdaten (Lichtkamera in den Daten) nicht erkannt\n"); }
    n++; if (!icm_caster_lerp(hs, hs)) { fail++; printf("SHP2: gleiche Vertexdaten (Matrix-Werfer) nicht als Objekt-Lerp erkannt\n"); }
    n++; if (enew > 1e-6) { fail++; printf("SHP2: Werfer aus Tick N != Texgen T_N (%.2e Texel)\n", enew); }
    n++; if (eold < 1.0 || zold < 1e-3) { fail++; printf("SHP2 Gegenprobe Vertex-Lerp zu klein: %.2f Texel, Tiefe %.2e\n", eold, zold); }
    printf("SHP2 (W654): %d Faelle (Werfer Tick N = Texgen T_N %.1e Texel; Gegenprobe Vertex-Lerp %.1f Texel, Tiefe %.4f): %d Fehler\n",
           n, enew, eold, zold, fail);
    g_fail += fail;
}

/* W506 ISSUE-105: Baeume in LoC-Zwischenbildern (render_interp_tree.h). Billboards wie W347 (je Tick zur Kamera gedreht,
 * Vertices im Sichtraum, Matrix = P); Dw = Kamera der Welt Tick N -> Vortick. */
static void test_tree506(void)
{
    static const double trees[4][2] = { { -20, 60 }, { -18, 61 }, { 0, 80 }, { 4, 15 } };
    float P[16] = { 0 }, pa[4][4][4], pb[4][4];
    double VA[16], VB[16], PA[16], PB[16], Pd[16] = { 0 }, IB[16], Dw[16], cw[4][4], ext, dev, best;
    int n = 0, fail = 0, k, j;
    double n0 = 1.0, f0 = 1000.0, ys = 1.0 / tan(30.0 * 3.14159265358979 / 180.0);
    Pd[0] = ys; Pd[5] = ys; Pd[10] = f0 / (f0 - n0); Pd[11] = 1.0; Pd[14] = -n0 * f0 / (f0 - n0);
    for (k = 0; k < 16; k++) { P[k] = (float)Pd[k]; }
    bb_view(VA, 0.0, 0.0, 0.0);
    bb_view(VB, 0.0, 0.3, 3.0); /* Schwenk 3 Grad + 0,3 m Fahrt je Tick */
    bb_mul(PA, VA, Pd); bb_mul(PB, VB, Pd);
    if (!bb_inv(IB, PB)) { fail++; }
    bb_mul(Dw, IB, PA); /* Dw = M_B^-1 * M_A der Welt-Geometrie (wie w415_world_cam) */
    for (k = 0; k < 4; k++) { bb_tree(pa[k], VA, trees[k][0], trees[k][1]); }
    for (k = 0; k < 4; k++) {
        /* (a) richtiger Partner (derselbe Baum, Eigendrehung 3 Grad): passt */
        bb_tree(pb, VB, trees[k][0], trees[k][1]);
        n++;
        if (!ipt_world((const float (*)[4])pb, P, Dw, cw, &ext)) { fail++; printf("TREE506 Baum %d unsichtbar\n", k); continue; }
        dev = ipt_dev((const float (*)[4])pa[k], P, (const double (*)[4])cw);
        if (dev > ipt_tol(ext)) { fail++; printf("TREE506 richtig: Baum %d dev=%.5f tol=%.5f\n", k, dev, ipt_tol(ext)); }
    }
    /* (b) falscher Partner (Nachbarbaum 2 m daneben) wird erkannt, der richtige passt als ruhendes Objekt */
    bb_tree(pb, VB, trees[0][0], trees[0][1]);
    ipt_world((const float (*)[4])pb, P, Dw, cw, &ext);
    dev = ipt_dev((const float (*)[4])pa[1], P, (const double (*)[4])cw);
    best = ipt_dev((const float (*)[4])pa[0], P, (const double (*)[4])cw);
    n++; if (!ipt_wrong_partner(dev, ipt_tol(ext), best)) { fail++; printf("TREE506 falsch: dev=%.5f best=%.5f\n", dev, best); }
    /* (c) bewegtes Objekt (5 m versetzt) mit richtigem Partner: kein ruhender Kandidat -> Partner bleibt */
    bb_tree(pb, VB, trees[0][0] - 5.0, trees[0][1]);
    ipt_world((const float (*)[4])pb, P, Dw, cw, &ext);
    dev = ipt_dev((const float (*)[4])pa[0], P, (const double (*)[4])cw);
    best = 1e9;
    for (j = 1; j < 4; j++) { double e = ipt_dev((const float (*)[4])pa[j], P, (const double (*)[4])cw); if (e < best) { best = e; } }
    n++; if (ipt_wrong_partner(dev, ipt_tol(ext), best)) { fail++; printf("TREE506 bewegt: dev=%.5f best=%.5f\n", dev, best); }
    /* (d) stehende Kamera (Dw = I): Abweichung 0 */
    for (k = 0; k < 16; k++) { Dw[k] = (k % 5) == 0 ? 1.0 : 0.0; }
    ipt_world((const float (*)[4])pa[2], P, Dw, cw, &ext);
    dev = ipt_dev((const float (*)[4])pa[2], P, (const double (*)[4])cw);
    n++; if (dev > 1e-6) { fail++; printf("TREE506 still: dev=%.7f\n", dev); }
    /* (e) Vertex hinter der Kamera wird nicht bewertet, ganz dahinter = unbrauchbar */
    {
        float bh[4][4];
        for (k = 0; k < 4; k++) { bh[k][0] = 0.0f; bh[k][1] = 0.0f; bh[k][2] = -5.0f; bh[k][3] = 1.0f; }
        n++; if (ipt_world((const float (*)[4])bh, P, Dw, cw, &ext) != 0 || ipt_dev((const float (*)[4])bh, P, (const double (*)[4])cw) < 1e8) {
            fail++; printf("TREE506 hinten: bewertet\n");
        }
    }
    printf("TREE506 (W506): %d Faelle (richtig, falsch, bewegt, still, hinten): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W376 LOC-LOCAL-AIM: Gesetz Eingabe -> Sicht/Arm und Kamera-Korrektur (loc_aim_law.h) ----------
 * (a) Sicht Tick fuer Tick gegen den Messlauf W376_A0 (Spielerblock, Sichthebel voll rechts = +127): Soll/Glaettung,
 * Anschlag -pi/2, Totzone. (b) Arm: Hoechstschritt, Annaeherung, Ruhe bei Hebel 0. (c) Kamera-Korrektur: VP * C ==
 * Kamera mit gedrehter Sicht (Gier, Nick, beides; Punkte im Bild), Null-Drehung = Einheit. */
static void la_camera(double VP[16], const double e[3], double yaw, double pitch)
{
    double f[3], r[3], u[3], V[16], P[16], fov = 0.8, zn = 0.5, zf = 4000.0, py, a, b;
    int i;
    f[0] = sin(yaw) * cos(pitch); f[1] = sin(pitch); f[2] = cos(yaw) * cos(pitch);
    r[0] = cos(yaw); r[1] = 0.0; r[2] = -sin(yaw);
    u[0] = f[1] * r[2] - f[2] * r[1]; u[1] = f[2] * r[0] - f[0] * r[2]; u[2] = f[0] * r[1] - f[1] * r[0];
    memset(V, 0, sizeof V);
    for (i = 0; i < 3; i++) { V[i * 4 + 0] = r[i]; V[i * 4 + 1] = u[i]; V[i * 4 + 2] = f[i]; }
    V[12] = -(e[0] * r[0] + e[1] * r[1] + e[2] * r[2]);
    V[13] = -(e[0] * u[0] + e[1] * u[1] + e[2] * u[2]);
    V[14] = -(e[0] * f[0] + e[1] * f[1] + e[2] * f[2]);
    V[15] = 1.0;
    py = 1.0 / tan(fov * 0.5); a = zf / (zf - zn); b = -zn * a;
    memset(P, 0, sizeof P);
    P[0] = py * 0.75; P[5] = py; P[10] = a; P[11] = 1.0; P[14] = b;
    la_m4mul_d(VP, V, P);
}
/* W782: Kamera eines geneigten VT-Rumpfs (Drehung um Einheitsachse ax, Winkel tilt) mit Sicht-Gier/-Nick im Rumpf wie das Spiel:
 * Kamera = Rumpf * Gier * Nick, Achsen aus la_camera, dann mit der Rumpfdrehung in die Welt. */
static void la_camera_tilt(double VP[16], const double e[3], const double ax[3], double tilt, double yaw, double pitch)
{
    double V0[16], R[9], Ri[16], e0[3] = {0.0, 0.0, 0.0};
    int i, j;
    la_camera(V0, e0, yaw, pitch); /* V0 = R0 * P (Auge im Ursprung); Rumpf: p_kamera = R0^T Rb^T (p - e) */
    la_rot3(R, ax, tilt);
    memset(Ri, 0, sizeof Ri);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) Ri[i * 4 + j] = R[i * 3 + j]; /* Zeilenvektor: p * Rb = (Rb^T p)^T */
    Ri[15] = 1.0;
    for (j = 0; j < 3; j++) Ri[12 + j] = -(e[0] * R[j] + e[1] * R[3 + j] + e[2] * R[6 + j]);
    la_m4mul_d(VP, Ri, V0);
}
static double la_img_err(const double VPa[16], const double C[16], const double VPb[16])
{
    static const double pts[5][3] = {{10, 2, 300}, {-80, -5, 200}, {40, 30, 900}, {0, -2, 25}, {300, 0, 200}};
    double M[16], err = 0.0;
    int k, c;
    la_m4mul_d(M, VPa, C);
    for (k = 0; k < 5; k++) {
        double ca[4] = {0, 0, 0, 0}, cb[4] = {0, 0, 0, 0}, p[4] = {pts[k][0], pts[k][1], pts[k][2], 1.0};
        for (c = 0; c < 4; c++) {
            int q;
            for (q = 0; q < 4; q++) { ca[c] += p[q] * M[q * 4 + c]; cb[c] += p[q] * VPb[q * 4 + c]; }
        }
        if (cb[3] <= 1e-6) { continue; }
        for (c = 0; c < 3; c++) { double d = fabs(ca[c] / ca[3] - cb[c] / cb[3]); if (d > err) { err = d; } }
    }
    return err;
}
static void test_locaim(void)
{
    int fail = 0, n = 0, k;
    la_state_t s;
    uint8_t in[14];
    double VPa[16], VPb[16], C[16], e[3] = {120.0, 14.0, -350.0}, up[3] = {0.0, 1.0, 0.0};
    /* (a) Sicht gegen W376_A0: Slot 1849 -> 1850 -> 1851 (Sichthebel +127), 1870 -> 1871 (Anschlag), 1878 -> 1879 */
    memset(&s, 0, sizeof s);
    memset(in, 0, sizeof in);
    s.fa0 = 0x4400u; s.f98 = 0x80u; s.arate = 0.0523598790;
    s.yt = -0.0692727268; s.ys = -0.0277090911;
    in[12] = 127;
    n++; if (!la_can(&s) || !la_step(&s, in) || fabs(s.yt - -0.138545454) > 2e-6 || fabs(s.ys - -0.072043635) > 2e-6) { fail++; }
    n++; if (!la_step(&s, in) || fabs(s.yt - -0.20781818) > 2e-6 || fabs(s.ys - -0.126353458) > 2e-6) { fail++; }
    s.yt = -1.52400041; s.ys = -1.42009258;
    n++; if (!la_step(&s, in) || fabs(s.yt - -1.57079637) > 2e-6 || fabs(s.ys - -1.4803741) > 2e-6) { fail++; }
    s.ys = -1.5682652;
    n++; if (!la_step(&s, in) || fabs(s.ys - -1.56927764) > 2e-6) { fail++; }
    n++; if (!la_step(&s, in) || fabs(s.ys - -1.56927764) > 2e-6) { fail++; } /* Totzone: bleibt stehen */
    /* Totzone 25,6 (FUN_0001B0A0): Ruhewert -1 und 25 bewegen nicht, 26 schon */
    {
        la_state_t t0 = s;
        memset(in, 0, sizeof in);
        t0.pt = 0.5411475; t0.ps = 0.5393885; /* W376_A6: Rest-Delta 0,0009 rad ohne Totzone */
        in[13] = 0xFF;
        la_step(&t0, in); la_step(&t0, in);
        n++; if (fabs(t0.ps - 0.5393885) > 1e-9 || fabs(t0.pt - 0.5411475) > 1e-9) { fail++; }
        in[13] = 25; la_step(&t0, in);
        n++; if (fabs(t0.pt - 0.5411475) > 1e-9) { fail++; }
        in[13] = 26; la_step(&t0, in);
        n++; if (!(t0.pt < 0.5411475 - 1e-3)) { fail++; }
        memset(in, 0, sizeof in);
        in[12] = 127;
    }
    in[2] = 1; /* Stick-Klick: keine Vorhersage */
    n++; if (la_step(&s, in) != 0) { fail++; }
    in[2] = 0;
    s.f94 = 0x20u;
    n++; if (la_can(&s)) { fail++; }
    s.f94 = 0u;
    /* (b) Arm: Hebel -128 (voll) -> Soll +2,094; je Tick hoechstens arate; Hebel 0 -> zurueck; Nick-Hoechstschritt */
    memset(in, 0, sizeof in);
    in[10] = 0x80;
    s.ax = 0.0;
    for (k = 0; k < 3; k++) { la_step(&s, in); }
    n++; if (fabs(s.ax - 3.0 * 0.0523598790) > 1e-6) { fail++; }
    for (k = 0; k < 60; k++) { la_step(&s, in); }
    /* Glaettung k = |d| * 0,2387: nahe am Soll quadratisch langsamer (nie darueber) */
    n++; if (!(s.ax > 2.0944 - 0.1 && s.ax <= 2.0944)) { fail++; }
    {
        double ax0 = s.ax;
        in[10] = 0; in[11] = 100;
        la_step(&s, in);
        n++; if (fabs(s.ay - 0.05235987901687622) > 1e-6 || !(s.ax < ax0 && s.ax >= ax0 - 0.0523598790 - 1e-9)) { fail++; }
    }
    /* (c) Kamera-Korrektur */
    la_camera(VPa, e, 0.4, 0.0); la_camera(VPb, e, 0.4 + 0.12, 0.0);
    n++; if (!la_cam_corr(C, VPa, up, 0.12, 0.0) || la_img_err(VPa, C, VPb) > 1e-6) { fail++; }
    la_camera(VPa, e, -1.1, 0.2); la_camera(VPb, e, -1.1, 0.2 - 0.07);
    n++; if (!la_cam_corr(C, VPa, up, 0.0, -0.07) || la_img_err(VPa, C, VPb) > 1e-6) { fail++; }
    la_camera(VPa, e, 2.5, 0.0); la_camera(VPb, e, 2.5 - 0.2, 0.05);
    n++; if (!la_cam_corr(C, VPa, up, -0.2, 0.05) || la_img_err(VPa, C, VPb) > 1e-6) { fail++; }
    la_camera(VPa, e, 0.7, 0.1);
    n++; if (!la_cam_corr(C, VPa, up, 0.0, 0.0) || la_img_err(VPa, C, VPa) > 1e-9) { fail++; }
    /* rechtshaendige Welt wie LoC (x gespiegelt): "rechts"/"hoch" bleiben Bild-rechts/-oben */
    {
        double S[16], A2[16], B2[16];
        memset(S, 0, sizeof S); S[0] = -1.0; S[5] = 1.0; S[10] = 1.0; S[15] = 1.0;
        la_camera(VPa, e, 0.3, 0.0); la_camera(VPb, e, 0.3 + 0.15, 0.0);
        la_m4mul_d(A2, S, VPa); la_m4mul_d(B2, S, VPb);
        n++; if (!la_cam_corr(C, A2, up, 0.15, 0.0) || la_img_err(A2, C, B2) > 1e-6) { fail++; }
        la_camera(VPa, e, 0.3, 0.1); la_camera(VPb, e, 0.3, 0.1 + 0.06);
        la_m4mul_d(A2, S, VPa); la_m4mul_d(B2, S, VPb);
        n++; if (!la_cam_corr(C, A2, up, 0.0, 0.06) || la_img_err(A2, C, B2) > 1e-6) { fail++; }
    }
    /* (d) W782 (#243): VT auf der Schraege (Rumpf 20 Grad geneigt). Das Spiel giert die Sicht um die Rumpf-Hochachse; die
     * Korrektur mit la_cam_body_up trifft die naechste Kamera exakt (Gier, Gier + Nick, rechtshaendig), die Welt-Hochachse nicht
     * (vorher: Bild schief um Vorgriff * Neigung, beim Drehen Pendeln). Ebener Boden: Rumpf-Hochachse = Welt-Hochachse. */
    {
        double ax[3] = {0.8, 0.0, 0.6}, ub[3], R[9], S[16], A2[16], B2[16];
        la_camera_tilt(VPa, e, ax, 0.35, 0.4, 0.1); la_camera_tilt(VPb, e, ax, 0.35, 0.4 + 0.12, 0.1);
        la_rot3(R, ax, 0.35);
        n++; if (!la_cam_body_up(VPa, 0.1, ub) || fabs(ub[0] - R[1]) + fabs(ub[1] - R[4]) + fabs(ub[2] - R[7]) > 1e-9) { fail++; }
        n++; if (!la_cam_corr(C, VPa, ub, 0.12, 0.0) || la_img_err(VPa, C, VPb) > 1e-6) { fail++; }
        n++; if (!la_cam_corr(C, VPa, up, 0.12, 0.0) || !(la_img_err(VPa, C, VPb) > 1e-3)) { fail++; } /* alter Fehler */
        la_camera_tilt(VPa, e, ax, 0.35, -2.0, 0.15); la_camera_tilt(VPb, e, ax, 0.35, -2.0 - 0.2, 0.15 + 0.05);
        n++; if (!la_cam_body_up(VPa, 0.15, ub) || !la_cam_corr(C, VPa, ub, -0.2, 0.05) || la_img_err(VPa, C, VPb) > 1e-6) { fail++; }
        memset(S, 0, sizeof S); S[0] = -1.0; S[5] = 1.0; S[10] = 1.0; S[15] = 1.0;
        la_camera_tilt(VPa, e, ax, -0.3, 1.2, -0.2); la_camera_tilt(VPb, e, ax, -0.3, 1.2 + 0.1, -0.2);
        la_m4mul_d(A2, S, VPa); la_m4mul_d(B2, S, VPb);
        n++; if (!la_cam_body_up(A2, -0.2, ub) || !la_cam_corr(C, A2, ub, 0.1, 0.0) || la_img_err(A2, C, B2) > 1e-6) { fail++; }
        la_camera(VPa, e, 0.7, 0.25);
        n++; if (!la_cam_body_up(VPa, 0.25, ub) || fabs(ub[0]) + fabs(ub[1] - 1.0) + fabs(ub[2]) > 1e-12) { fail++; }
    }
    printf("LOCAIM (W376): %d Faelle (Sicht gegen Messlauf, Anschlag, Totzone, Sonderfaelle, Arm, Kamera Gier/Nick/beides/null/rechtshaendig, "
           "W782 Schraege): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W442 LOC-AIMASSIST: Zielhilfe im LoC-Modell (loc_aimassist.h) ----------
 * Quantisierung/Totzone, Rand, Wirkung nur auf neutrale Sicht-Achsen, Sonderpfade, geschlossene Schleife mit dem
 * LoC-Gesetz (la_step) ohne und mit Eingabeverzoegerung D (Basis = Simulation + ausstehende eigene Saetze wie loc_aim.c),
 * Nick mit/ohne Umkehr, Stufe 2, Determinismus. */
static void laa_init(la_state_t *s)
{
    memset(s, 0, sizeof *s);
    s->arate = 0.03;
    s->fa0 = 0x4000u;
}
static void laa_mkin(uint8_t in[14], int hx, int hy)
{
    memset(in, 0, 14);
    in[10] = (uint8_t)(int8_t)hx;
    in[11] = (uint8_t)(int8_t)hy;
    in[12] = 0;
    in[13] = 0xFF; /* Sicht-Nick Ruhewert -1 (~0) */
}
/* Schleife: D Ticks Verzoegerung; base = Simulation + ausstehende eigene Saetze (wie loc_aim.c im Rollback).
 * Rueckgabe: Endzustand; *flips = Richtungswechsel der sichtbaren Sicht (Pendeln im Bild), *over = groesster Stand
 * des Fadenkreuzes auf der Gegenseite (Sicht laeuft am Arm vorbei), s_laa_exc = Ueberschreitung des Rands, out_in =
 * letzter Satz. */
static double s_laa_exc; /* groesste Ueberschreitung des Rands (sichtbar) ab Tick 20 */
static la_state_t laa_loop(const laa_cfg_t *c, int D, int ticks, int hx, int hy, int inv_sy, int *flips, double *over,
                           uint8_t out_in[14])
{
    la_state_t sim, b;
    uint8_t q[16][14], in[14];
    int t, i, n = 0, last = 0;
    laa_init(&sim);
    sim.inv_sy = inv_sy;
    *flips = 0;
    *over = 0.0;
    s_laa_exc = -1.0;
    for (t = 0; t < ticks; t++) {
        b = sim;
        for (i = 0; i < n; i++) la_step(&b, q[i]);
        laa_mkin(in, hx, hy);
        laa_apply(&b, c, in);
        memcpy(q[n++], in, 14);
        if (n > D) {
            double ys0 = sim.ys, dys;
            la_step(&sim, q[0]);
            memmove(q[0], q[1], (size_t)(n - 1) * 14);
            n--;
            dys = sim.ys - ys0; /* sichtbare Sicht: Richtungswechsel = Pendeln im Bild */
            if (fabs(dys) > 1e-5) {
                int sg = dys > 0.0 ? 1 : -1;
                if (last && sg != last) (*flips)++;
                last = sg;
            }
        }
        {
            double rel = sim.ax - sim.ys; /* sichtbar; hx > 0: Arm links (negativ), Rand rel = -edge; Gegenseite = rel > 0 */
            double o = hx > 0 ? rel : -rel;
            if (o > *over) *over = o;
            if (t >= 20 && fabs(rel) - c->edge_x > s_laa_exc) s_laa_exc = fabs(rel) - c->edge_x;
        }
    }
    memcpy(out_in, in, 14);
    return sim;
}
static void test_locaa(void)
{
    int n = 0, fail = 0, flips, m;
    double over, k0 = 60.0 * 0.0181818176060915 * 0.0005000000237487257, e, tq;
    la_state_t s, r;
    laa_cfg_t c;
    uint8_t in[14], in2[14];
    /* (a) Quantisierung, Totzone */
    n++; if (laa_q(0.4) != 0 || laa_q(12.0) != 0 || laa_q(13.0) != 26 || laa_q(-13.0) != -26 || laa_q(30.2) != 30 ||
             laa_q(-30.6) != -31 || laa_q(500.0) != 127 || laa_q(-500.0) != -127 || laa_q(25.0) != 26) { fail++; }
    n++; if (!laa_neutral(0) || !laa_neutral(-1) || !laa_neutral(25) || !laa_neutral(-25) || laa_neutral(26) ||
             laa_neutral(-26) || laa_neutral(127)) { fail++; }
    /* (b) Rand */
    e = laa_edge(80, 1.7320508075688772);
    tq = 13.5 * k0 + 0.0025; /* Quantum des Spiels: halber kleinster Soll-Schritt + Totzone der Sicht-Glaettung (0,05 Grad / 0,4) */
    n++; if (fabs(e - atan(0.8 / 1.7320508075688772)) > 1e-12 || fabs(laa_edge(100, 0.0) - atan(1.0 / 1.7320508075688772)) > 1e-12) { fail++; }
    memset(&c, 0, sizeof c);
    c.mode = 1; c.edge_x = c.edge_y = e;
    /* (c) innerhalb des Rands keine Wirkung; Stufe 0/3 keine Wirkung; eigene Sicht gewinnt */
    laa_init(&s);
    laa_mkin(in, 10, -5);
    memcpy(in2, in, 14);
    n++; if (laa_apply(&s, &c, in) != 0 || memcmp(in, in2, 14) != 0) { fail++; }
    s.ax = -1.0; /* Arm weit links: x muss nachfuehren */
    laa_mkin(in, 61, 0);
    n++; m = laa_apply(&s, &c, in); if (!(m & 1) || (int8_t)in[12] <= 0) { fail++; } /* yt' = yt - k*Hebel -> Hebel > 0 dreht nach links (negativ) */
    laa_mkin(in, 61, 0); in[12] = (uint8_t)(int8_t)-90;
    n++; if ((laa_apply(&s, &c, in) & 1) || (int8_t)in[12] != -90) { fail++; }
    { laa_cfg_t c0 = c; c0.mode = 0; laa_mkin(in, 61, 0); memcpy(in2, in, 14);
      n++; if (laa_apply(&s, &c0, in) != 0 || memcmp(in, in2, 14) != 0) { fail++; }
      c0.mode = 3; n++; if (laa_apply(&s, &c0, in) != 0 || memcmp(in, in2, 14) != 0) { fail++; } }
    /* (d) Sonderpfade: Stick-Klick, Arm folgt der Sicht (+0x98 Bit 4), keine Vorhersage moeglich */
    laa_mkin(in, 61, 0); in[2] = 1; memcpy(in2, in, 14);
    n++; if (laa_apply(&s, &c, in) != 0 || memcmp(in, in2, 14) != 0) { fail++; }
    r = s; r.f98 |= 4u; laa_mkin(in, 61, 0);
    n++; if (laa_apply(&r, &c, in) != 0) { fail++; }
    r = s; r.fa0 = 0; laa_mkin(in, 61, 0);
    n++; if (laa_apply(&r, &c, in) != 0) { fail++; }
    r = s; r.f94 |= 0x20u; laa_mkin(in, 61, 0);
    n++; if (laa_apply(&r, &c, in) != 0) { fail++; }
    /* (e) Schleife Stufe 1, Hebel 40 (Arm-Soll -0,65 rad), D = 0/1/2/3 mit Vorhersage: sichtbares Fadenkreuz am Rand
     * gehalten (ab Tick 20 hoechstens 0,004 rad darueber), kein Pendeln, nie am Arm vorbei; in Ruhe am bzw. knapp
     * innerhalb des Rands (Nachlauf der Spiel-Glaettung) */
    {
        int D;
        for (D = 0; D <= 3; D++) {
            r = laa_loop(&c, D, 200, 40, 0, 0, &flips, &over, in);
            n++; if (flips != 0 || over > 1e-9 || s_laa_exc > tq) { fail++; printf("  LOCAA e D=%d flips=%d over=%.4f exc=%.4f\n", D, flips, over, s_laa_exc); }
            n++; if (-(r.ax - r.ys) > e + tq || -(r.ax - r.ys) < e - 0.06) { fail++; printf("  LOCAA e D=%d rel=%.4f rand=%.4f\n", D, r.ax - r.ys, -e); }
        }
        /* Hebel voll (Arm-Soll -2,08 rad): Sicht bis zum Anschlag -pi/2 */
        r = laa_loop(&c, 2, 400, 127, 0, 0, &flips, &over, in);
        n++; if (fabs(r.yt + LAA_YAW_MAX) > 13.5 * k0 + 1e-6 || flips != 0) { fail++; printf("  LOCAA Anschlag yt=%.4f flips=%d\n", r.yt, flips); }
        /* andere Richtung */
        r = laa_loop(&c, 2, 200, -40, 0, 0, &flips, &over, in);
        n++; if (flips != 0 || over > 1e-9 || s_laa_exc > tq || (r.ax - r.ys) > e + tq || (r.ax - r.ys) < e - 0.06) { fail++; printf("  LOCAA e- rel=%.4f exc=%.4f\n", r.ax - r.ys, s_laa_exc); }
    }
    /* (f) Stufe 2 (Maus-Achse x): sichtbare Sicht folgt dem Arm ganz (Fadenkreuz in der Mitte); Achse ohne Bit wie Stufe 1 */
    {
        laa_cfg_t c2 = c;
        c2.mode = 2; c2.lock_axes = 1u;
        r = laa_loop(&c2, 2, 200, 40, 0, 0, &flips, &over, in);
        n++; if (fabs(r.ax - r.ys) > tq || flips != 0) { fail++; printf("  LOCAA f rel=%.4f flips=%d\n", r.ax - r.ys, flips); }
        c2.lock_axes = 2u;
        r = laa_loop(&c2, 2, 200, 40, 0, 0, &flips, &over, in);
        n++; if (-(r.ax - r.ys) > e + tq || -(r.ax - r.ys) < e - 0.06) { fail++; }
    }
    /* (g) Nick: Fadenkreuz-Nick = Arm_y + Sicht-Nick; mit und ohne Umkehr (+0x53C) gleiches Ergebnis */
    {
        laa_cfg_t cy = c;
        la_state_t r1, r2;
        cy.edge_y = 0.1;
        r1 = laa_loop(&cy, 2, 200, 0, 100, 0, &flips, &over, in);
        r2 = laa_loop(&cy, 2, 200, 0, 100, 1, &flips, &over, in2);
        n++; if ((r1.ay + r1.ps) > 0.1 + tq || (r1.ay + r1.ps) < 0.1 - 0.06) { fail++; printf("  LOCAA g ay=%.4f ps=%.4f\n", r1.ay, r1.ps); }
        n++; if (fabs(r1.pt - r2.pt) > 1e-9 || fabs(r1.ps - r2.ps) > 1e-9) { fail++; printf("  LOCAA g inv pt=%.4f/%.4f\n", r1.pt, r2.pt); }
        laa_init(&r1); r1.ay = 0.6; r2 = r1; r2.inv_sy = 1;
        laa_mkin(in, 0, 100); laa_mkin(in2, 0, 100);
        n++; if (laa_apply(&r1, &cy, in) != 2 || laa_apply(&r2, &cy, in2) != 2 || (int8_t)in[13] != 127 || (int8_t)in2[13] != -127) { fail++; }
    }
    /* (i) Determinismus: gleiche Folge zweimal -> gleiche Saetze und gleicher Endzustand */
    {
        la_state_t a1 = laa_loop(&c, 2, 150, 70, -60, 0, &flips, &over, in);
        la_state_t a2 = laa_loop(&c, 2, 150, 70, -60, 0, &flips, &over, in2);
        n++; if (memcmp(in, in2, 14) != 0 || a1.yt != a2.yt || a1.pt != a2.pt || a1.ax != a2.ax) { fail++; }
    }
    printf("LOCAA (W442): %d Faelle (Totzone, Rand, neutral/eigene Sicht, Sonderpfade, Schleife D 0..3, Anschlag, Stufe 2, Nick/Umkehr, Determinismus): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W435 LOC-SKY-LAG-REG: Sicht-Korrektur C (la_cam_corr) auf den Himmel ----------
 * Himmel = Draw in Weltkoordinaten mit eigener Tiefe: Spalten x, y, w der mvp = Kamera VP, Spalte z anders (W412).
 * Fuer Aspect 4:3, 16:9 und 2,39 (Hor+, Spalte x skaliert), links- und rechtshaendige Welt und mehrere Gier/Nick-
 * Korrekturen: Zeile z von C ist (0, 0, 1, 0); mvp_Himmel * C zeigt jeden Himmelspunkt (x, y) genau dort, wo die
 * gedrehte Kamera ihn zeigt (wie die Welt, VP * C), und w ist gleich. Gegenprobe: ohne C weicht er ab. */
static void test_sky435(void)
{
    static const double asp[3] = {4.0 / 3.0, 16.0 / 9.0, 3440.0 / 1440.0};
    static const double rot[4][2] = {{0.12, 0.0}, {0.0, -0.07}, {-0.2, 0.05}, {0.031, 0.012}};
    static const double pts[5][3] = {{10, 2, 300}, {-80, -5, 200}, {40, 30, 900}, {0, 40, 25}, {300, 0, 200}};
    const double e[3] = {12.0, 3.0, -40.0}, up[3] = {0.0, 1.0, 0.0};
    double VP[16], VPb[16], Sk[16], C[16], M[16], Mw[16], S[16], T[16];
    int n = 0, fail = 0, a, r, h, k, c, q, neg = 0;
    memset(S, 0, sizeof S); S[0] = -1.0; S[5] = 1.0; S[10] = 1.0; S[15] = 1.0;
    for (a = 0; a < 3; a++) {
        for (h = 0; h < 2; h++) {
            for (r = 0; r < 4; r++) {
                double err = 0.0, err0 = 0.0, kx = (4.0 / 3.0) / asp[a];
                la_camera(VP, e, 0.4 + 0.3 * r, 0.05 * r);
                la_camera(VPb, e, 0.4 + 0.3 * r + rot[r][0], 0.05 * r + rot[r][1]);
                for (q = 0; q < 4; q++) { VP[q * 4] *= kx; VPb[q * 4] *= kx; } /* Hor+: Spalte x */
                if (h) { la_m4mul_d(T, S, VP); memcpy(VP, T, sizeof T); la_m4mul_d(T, S, VPb); memcpy(VPb, T, sizeof T); }
                memcpy(Sk, VP, sizeof Sk);
                for (q = 0; q < 4; q++) { Sk[q * 4 + 2] = 0.99999 * VP[q * 4 + 3]; } /* Tiefe auf die Ferne */
                n++;
                if (!la_cam_corr(C, VP, up, rot[r][0], rot[r][1])) { fail++; continue; }
                n++; if (fabs(C[8]) + fabs(C[9]) + fabs(C[11]) > 1e-9 || fabs(C[10] - 1.0) > 1e-9) { fail++; }
                la_m4mul_d(M, Sk, C);
                la_m4mul_d(Mw, VP, C);
                for (k = 0; k < 5; k++) {
                    double cs[4] = {0, 0, 0, 0}, cw[4] = {0, 0, 0, 0}, cb[4] = {0, 0, 0, 0}, c0[4] = {0, 0, 0, 0};
                    double p[4] = {pts[k][0] * 20.0, pts[k][1] * 20.0, pts[k][2] * 20.0, 1.0};
                    for (c = 0; c < 4; c++) {
                        for (q = 0; q < 4; q++) {
                            cs[c] += p[q] * M[q * 4 + c]; cw[c] += p[q] * Mw[q * 4 + c];
                            cb[c] += p[q] * VPb[q * 4 + c]; c0[c] += p[q] * Sk[q * 4 + c];
                        }
                    }
                    if (cb[3] <= 1e-6 || cs[3] <= 1e-6) { continue; }
                    for (c = 0; c < 2; c++) {
                        double d = fabs(cs[c] / cs[3] - cb[c] / cb[3]), dw = fabs(cs[c] / cs[3] - cw[c] / cw[3]);
                        double d0 = fabs(c0[c] / c0[3] - cb[c] / cb[3]);
                        if (d > err) { err = d; } if (dw > err) { err = dw; } if (d0 > err0) { err0 = d0; }
                    }
                    if (fabs(cs[3] - cw[3]) > 1e-6 * (1.0 + fabs(cw[3]))) { err = 1.0; }
                }
                n++; if (err > 1e-6) { fail++; }
                n++; if (err0 < 1e-3) { fail++; neg++; } /* Gegenprobe: ohne Korrektur sichtbar daneben */
            }
        }
    }
    printf("SKY435 (W435): %d Faelle (Himmel mit Sicht-Korrektur, Aspect 4:3/16:9/2,39, links/rechtshaendig, Gier/Nick, Gegenprobe): %d Fehler%s\n",
           n, fail, neg ? " (Gegenprobe zu klein)" : "");
    g_fail += fail;
}

/* ---------- W385 LOC-SMOOTH: weiche Rollback-Korrektur (loc_smooth_math.h) ----------
 * (a) Abklingen: Gewichte 1, 2/3, 1/3, 0 (150 ms = 3 Listen), danach zurueckgesetzt; zweite Korrektur waehrend des
 * Abklingens = Rest + neue (Anzeige stetig); Gier-Wrap. (b) Objekt: korrigierte Lage -> vorhergesagte, Vorwaertsrichtung
 * dreht um dGier, Null-Versatz = Einheit. (c) Kamera: K * VP(korrigiert) zeigt jeden Punkt wie VP(vorhergesagt), Auge
 * aus VP^-1. (d) beides zusammen (anderer VT gesehen von der vorhergesagten eigenen Kamera). */
static void ls_img(double out[3], const double p[3], const double M[16])
{
    double c[4];
    int k;
    for (k = 0; k < 4; k++) c[k] = p[0] * M[k] + p[1] * M[4 + k] + p[2] * M[8 + k] + M[12 + k];
    out[0] = c[0] / c[3];
    out[1] = c[1] / c[3];
    out[2] = c[3];
}
static double ls_d3(const double a[3], const double b[3])
{
    return fabs(a[0] - b[0]) + fabs(a[1] - b[1]) + fabs(a[2] - b[2]);
}
/* W645 RB-GFX: (a) Sicht-Korrektur C um die Kamera des Bilds K(t) = lerp(VP_N-1, VP_N, t): angezeigt = gedrehte K(t) - vorher um
 * die Kamera der Liste N gebildet (Fehler ~ Vorgriff x Kameraschritt, Sprung am Tickwechsel); (b) ortsfest-Regel der VT-Zuordnung
 * (ls_vt_moved, ls_w_same). */
/* Rest von C um K(t) = Matrix-Lerp K gegen exakte Zwischenkamera (Gier/Nick gelerpt), ~0,004 NDC bei 4 Grad je Tick. */
static void test_rbgfx(void)
{
    static const double up[3] = {0.0, 1.0, 0.0}, e[3] = {3.0, 1.8, -7.0};
    double VPa[16], VPb[16], K[16], C[16], Want[16], enew = 0.0, eold = 0.0;
    const double ya = 0.40, yb = 0.40 + 0.07, pa = 0.05, pb = 0.05 + 0.06, dy = 0.17, dp = 0.15; /* ~4 Grad je Tick, ~10 Grad Vorgriff */
    int n = 0, fail = 0, k, q;
    la_camera(VPa, e, ya, pa); la_camera(VPb, e, yb, pb);
    for (q = 1; q < 6; q++) {
        const double t = q / 6.0;
        for (k = 0; k < 16; k++) { K[k] = VPa[k] + t * (VPb[k] - VPa[k]); }
        la_camera(Want, e, ya + t * (yb - ya) + dy, pa + t * (pb - pa) + dp);
        n++; if (!la_cam_corr(C, K, up, dy, dp)) { fail++; continue; }
        { const double er = la_img_err(K, C, Want); if (er > enew) { enew = er; } }
        if (la_cam_corr(C, VPb, up, dy, dp)) { const double er = la_img_err(K, C, Want); if (er > eold) { eold = er; } }
    }
    n++; if (enew > 6e-3) { fail++; printf("RBGFX C um K(t): Fehler %.4f NDC\n", enew); }
    n++; if (eold < 4.0 * enew || eold < 2e-3) { fail++; printf("RBGFX Gegenprobe (C um Liste N) zu klein: %.4f NDC\n", eold); }
    {
        const float p0[3] = {1000.0f, 50.0f, -2000.0f}, p1[3] = {1000.5f, 50.0f, -2000.0f}, p2[3] = {1003.0f, 50.0f, -2000.0f};
        float w0[12], w1[12];
        for (k = 0; k < 12; k++) { w0[k] = (k < 9) ? ((k % 4 == 0) ? 1.0f : 0.0f) : 1000.0f * (float)k; w1[k] = w0[k]; }
        n++; if (ls_vt_moved(p0, 0.3f, p0, 0.3f)) { fail++; }
        n++; if (ls_vt_moved(p0, 0.3f, p1, 0.3f)) { fail++; }          /* 0,5 Einheiten: Rauschen */
        n++; if (!ls_vt_moved(p0, 0.3f, p2, 0.3f)) { fail++; }         /* 3 Einheiten gefahren */
        n++; if (!ls_vt_moved(p0, 0.3f, p0, 0.3015f)) { fail++; }      /* gedreht */
        n++; if (!ls_w_same(w0, w1)) { fail++; }
        w1[10] += 1.5f; n++; if (!ls_w_same(w0, w1)) { fail++; }      /* Lage im Rauschen */
        w1[10] += 2.0f; n++; if (ls_w_same(w0, w1)) { fail++; }       /* bewegt */
        w1[10] = w0[10]; w1[2] += 0.01f; n++; if (ls_w_same(w0, w1)) { fail++; } /* gedreht */
    }
    printf("RBGFX (W645): %d Faelle (C um K(t) %.5f NDC, Gegenprobe um Liste N %.4f NDC; ortsfest-Regel): %d Fehler\n", n, enew, eold, fail);
    g_fail += fail;
}

/* W709 RB-STABLE: Korrektur-Versatz fremder VTs - je Korrektur eine Dreiecks-Rampe, ueberlagert (loc_smooth_math.h ls_ramps_t).
 * Mass: zweite Differenz je Liste der Abweichung "angezeigt - vorhergesagte Bahn" (davor 0) = Geschwindigkeitssprung gegen den
 * Boden an der Listengrenze, als Anteil der Korrektur. */
static double rbs_jmax(const double *d, int n)
{
    double m = 0.0;
    int k;
    for (k = 0; k < n; k++) {
        double a1 = k >= 1 ? d[k - 1] : 0.0, a2 = k >= 2 ? d[k - 2] : 0.0, j = fabs(d[k] - 2.0 * a1 + a2);
        if (j > m) { m = j; }
    }
    return m;
}
/* Folge mit Korrekturen ev[k] (nur x) durch W709-Rampen (ramp = 1) bzw. W385 linear (ramp = 0), Dauer n Listen */
static double rbs_run(int ramp, const double *ev, int nl, int n, double *dev)
{
    ls_ramps_t r;
    ls_track_t t;
    double o[4], cum = 0.0;
    int k;
    ls_ramps_reset(&r);
    memset(&t, 0, sizeof t);
    for (k = 0; k < nl; k++) {
        if (ev[k] != 0.0) {
            double e[4] = {ev[k], 0.0, 0.0, 0.0};
            if (ramp) { ls_ramps_add(&r, e, n, LS_YAW_ARM); } else { ls_track_add(&t, e, n); }
            cum += ev[k];
        }
        if (ramp) { (void)ls_ramps_step(&r, o); } else { (void)ls_track_step(&t, o); }
        dev[k] = o[0] - cum;
    }
    return rbs_jmax(dev, nl);
}
static void test_rbramp(void)
{
    int n = 0, fail = 0, k, i;
    ls_ramps_t r;
    double o[4], e[4] = {400.0, 0.0, -300.0, 0.0}, prev = 1e30, dev[24], j1r, j1l, j2r, j2l;
    static const double w3[4] = {1.0, 0.75, 0.25, 0.0};
    static const double w6[7] = {1.0, 11.0 / 12.0, 9.0 / 12.0, 6.0 / 12.0, 3.0 / 12.0, 1.0 / 12.0, 0.0};
    double ev1[24], ev2[24];
    /* (a) Profil: N = 3 -> 1, 3/4, 1/4, 0; N = 6 -> 1, 11/12, 9/12, 1/2, 1/4, 1/12, 0 */
    for (k = 0; k < 4; k++) { n++; if (fabs(ls_ramp_w(k, 3) - w3[k]) > 1e-12) { fail++; } }
    for (k = 0; k < 7; k++) { n++; if (fabs(ls_ramp_w(k, 6) - w6[k]) > 1e-12) { fail++; } }
    /* (b) Dauer nach Groesse (cm): klein 2 x Grunddauer, gross Grunddauer, dazwischen fallend */
    n++; if (ls_ramp_len(10.0, 3) != 6 || ls_ramp_len(LS_SP_SMALL, 3) != 6 || ls_ramp_len(5000.0, 3) != 3 || ls_ramp_len(100.0, 3) != 4) { fail++; }
    /* (c) erste Liste genau E, dann monoton ohne Ueberschwingen, danach aus (Rueckgabe 0, Versatz 0) */
    ls_ramps_reset(&r);
    n++; if (ls_ramps_step(&r, o) != 0 || o[0] != 0.0) { fail++; }
    ls_ramps_add(&r, e, 3, LS_YAW_ARM); /* |E| = 500 cm -> 3 Listen */
    for (k = 0; k < 5; k++) {
        int nz = ls_ramps_step(&r, o);
        if (k == 0) { n++; if (!nz || fabs(o[0] - e[0]) > 1e-12 || fabs(o[2] - e[2]) > 1e-12) { fail++; } }
        else { n++; if (o[0] > prev + 1e-9 || o[0] < -1e-9 || fabs(o[0] * e[2] / e[0] - o[2]) > 1e-9) { fail++; } }
        prev = o[0];
    }
    n++; if (o[0] != 0.0 || ls_ramps_step(&r, o) != 0) { fail++; }
    for (i = 0; i < LS_RAMP_MAX; i++) { n++; if (r.n[i] != 0) { fail++; } }
    /* (d) zweite Korrektur waehrend des Abklingens: laufende Rampe unberuehrt (Summe = Rampe 1 + Rampe 2) */
    {
        double e2[4] = {-80.0, 0.0, 0.0, 0.0};
        ls_ramps_reset(&r);
        ls_ramps_add(&r, e, 3, LS_YAW_ARM);
        (void)ls_ramps_step(&r, o);
        ls_ramps_add(&r, e2, 3, LS_YAW_ARM); /* 80 cm -> 5 Listen */
        (void)ls_ramps_step(&r, o);
        n++; if (fabs(o[0] - (e[0] * 0.75 + e2[0])) > 1e-9) { fail++; }
        (void)ls_ramps_step(&r, o);
        n++; if (fabs(o[0] - (e[0] * 0.25 + e2[0] * ls_ramp_w(1, ls_ramp_len(80.0, 3)))) > 1e-9) { fail++; }
    }
    /* (e) Geschwindigkeitssprung je Liste: einzeln und zwei Korrekturen im Abstand 2 Listen, Rampe < linear W385 */
    memset(ev1, 0, sizeof ev1); memset(ev2, 0, sizeof ev2);
    ev1[3] = 500.0; ev2[3] = 500.0; ev2[5] = 500.0;
    j1r = rbs_run(1, ev1, 24, 3, dev) / 500.0; j1l = rbs_run(0, ev1, 24, 3, dev) / 500.0;
    j2r = rbs_run(1, ev2, 24, 3, dev) / 500.0; j2l = rbs_run(0, ev2, 24, 3, dev) / 500.0;
    n++; if (!(fabs(j1r - 0.25) < 1e-9 && fabs(j1l - 1.0 / 3.0) < 1e-9)) { fail++; }
    n++; if (!(j2r < 0.26 && j2l > 0.5)) { fail++; }
    /* (f) Gier gewickelt, voller Speicher faltet die aelteste ein (Summe bleibt) */
    {
        double ey[4] = {0.0, 0.0, 0.0, 3.0}, ex[4] = {10.0, 0.0, 0.0, 0.0}, sum = 0.0;
        ls_ramps_reset(&r);
        ls_ramps_add(&r, ey, 3, LS_YAW_ARM); ls_ramps_add(&r, ey, 3, LS_YAW_ARM);
        (void)ls_ramps_step(&r, o);
        n++; if (!(o[3] > -LS_PI && o[3] <= LS_PI) || fabs(o[3] - (6.0 - 2.0 * LS_PI)) > 1e-12) { fail++; }
        ls_ramps_reset(&r);
        for (k = 0; k < LS_RAMP_MAX + 3; k++) { ls_ramps_add(&r, ex, 3, LS_YAW_ARM); sum += ex[0]; }
        (void)ls_ramps_step(&r, o);
        n++; if (fabs(o[0] - sum) > 1e-9) { fail++; }
    }
    /* (g) #156 Zuordnung mit Gedaechtnis der VT-Teile (ls_part_world) */
    {
        int learn, w;
        w = ls_part_world(1, 0, 1, 0, &learn); n++; if (!w || learn) { fail++; }       /* Gebaeude: unveraendert, VT bewegt -> Welt */
        w = ls_part_world(2, 0, 0, 0, &learn); n++; if (!w || learn) { fail++; }       /* einmal ortsfest belegt -> bleibt Welt */
        w = ls_part_world(0, 1, 1, 0, &learn); n++; if (w || !learn) { fail++; }       /* Teil bewegt sich mit dem VT -> lernen */
        w = ls_part_world(0, 0, 1, 0, &learn); n++; if (w || learn) { fail++; }        /* neu in dieser Liste: nicht lernen */
        w = ls_part_world(0, 1, 0, 0, &learn); n++; if (w || learn) { fail++; }        /* VT steht: nicht lernen */
        w = ls_part_world(1, 0, 1, 1, &learn); n++; if (w || learn) { fail++; }        /* Fuss im Stand (bekannter Teil) -> beim VT */
        w = ls_part_world(2, 0, 1, 1, &learn); n++; if (w || learn) { fail++; }        /* auch nach W645-Belegung als ortsfest */
    }
    printf("RBRAMP (W709): %d Faelle (Dreiecks-Profil N=3/6, Dauer nach Groesse, erste Liste E, monoton, aus, Ueberlagerung, "
           "Geschwindigkeitssprung je Liste einzeln %.3f (linear %.3f), doppelt %.3f (linear %.3f), Gier-Wrap, voller Speicher, #156 VT-Teile-Gedaechtnis): %d Fehler\n",
           n, j1r, j1l, j2r, j2l, fail);
    g_fail += fail;
}

static void test_locsmooth(void)
{
    int n = 0, fail = 0, k, i;
    ls_track_t t;
    double o[4], e1[4] = {30.0, 2.0, -12.0, 0.05}, e2[4] = {-6.0, 0.0, 4.0, -0.02};
    static const double w3[4] = {1.0, 2.0 / 3.0, 1.0 / 3.0, 0.0};
    /* (a) */
    memset(&t, 0, sizeof t);
    n++; if (ls_track_step(&t, o) != 0 || o[0] != 0.0) { fail++; }
    ls_track_add(&t, e1, 3);
    for (k = 0; k < 4; k++) {
        int nz = ls_track_step(&t, o);
        n++; if (nz != (k < 3) || fabs(o[0] - e1[0] * w3[k]) > 1e-12 || fabs(o[3] - e1[3] * w3[k]) > 1e-12) { fail++; }
    }
    n++; if (t.n != 0 || t.k != 0 || t.off0[0] != 0.0) { fail++; } /* zurueckgesetzt */
    ls_track_add(&t, e1, 3);
    (void)ls_track_step(&t, o);                 /* Liste 1: e1 */
    (void)ls_track_step(&t, o);                 /* Liste 2: 2/3 e1 */
    ls_track_add(&t, e2, 3);                    /* neue Korrektur vor Liste 3 */
    (void)ls_track_step(&t, o);
    for (i = 0; i < 4; i++) { n++; if (fabs(o[i] - (e1[i] * 2.0 / 3.0 + e2[i])) > 1e-12) { fail++; } }
    (void)ls_track_step(&t, o);
    n++; if (fabs(o[2] - (e1[2] * 2.0 / 3.0 + e2[2]) * 2.0 / 3.0) > 1e-12) { fail++; }
    ls_track_add(&t, e1, 3); /* mitten im Abklingen: Rest der zuletzt gezeigten Liste + e1 */
    (void)ls_track_step(&t, o);
    n++; if (fabs(o[0] - ((e1[0] * 2.0 / 3.0 + e2[0]) * 2.0 / 3.0 + e1[0])) > 1e-12) { fail++; }
    ls_track_reset(&t);
    {
        double ey[4] = {0.0, 0.0, 0.0, 3.0};
        ls_track_add(&t, ey, 2);
        (void)ls_track_step(&t, o); /* Rest 3.0 */
        ls_track_add(&t, ey, 2);    /* 6.0 -> gewickelt */
        n++; if (!(t.off0[3] > -LS_PI && t.off0[3] <= LS_PI) || fabs(t.off0[3] - (6.0 - 2.0 * LS_PI)) > 1e-12) { fail++; }
    }
    n++; if (ls_weight(0, 2) != 1.0 || ls_weight(1, 2) != 0.5 || ls_weight(2, 2) != 0.0 || ls_weight(0, 0) != 0.0) { fail++; }
    /* (b) Objekt */
    {
        double p[3] = {1200.0, 40.0, -800.0}, X[16], q[3], r[3], f[3], a = 0.7, L = 50.0;
        double off[4] = {35.0, -3.0, 18.0, 0.12}, z[4] = {0, 0, 0, 0};
        ls_obj_xform(X, p, off);
        ls_xform_pt(q, p, X);
        r[0] = p[0] + off[0]; r[1] = p[1] + off[1]; r[2] = p[2] + off[2];
        n++; if (ls_d3(q, r) > 1e-9) { fail++; }
        f[0] = p[0] + sin(a) * L; f[1] = p[1]; f[2] = p[2] + cos(a) * L; /* Vorwaerts bei Gier a */
        ls_xform_pt(q, f, X);
        r[0] = p[0] + off[0] + sin(a + off[3]) * L; r[1] = p[1] + off[1]; r[2] = p[2] + off[2] + cos(a + off[3]) * L;
        n++; if (ls_d3(q, r) > 1e-9) { fail++; }
        ls_obj_xform(X, p, z);
        for (k = 0; k < 16; k++) { n++; if (fabs(X[k] - ((k % 5) == 0 ? 1.0 : 0.0)) > 1e-12) { fail++; } }
    }
    /* (c) Kamera, (d) zusammen */
    {
        double e[3] = {500.0, 120.0, 300.0}, offc[4] = {-22.0, 1.5, 14.0, -0.09}, ep[3], VPc[16], VPp[16], VPi[16], K[16],
               M[16], eye[3], ia[3], ib[3], z[4] = {0, 0, 0, 0}, X[16], MX[16];
        static const double pts[6][3] = {{520, 120, 900}, {300, 60, 700}, {900, 300, 1500}, {480, 100, 340},
                                         {1500, 0, 600}, {-200, 50, 1200}};
        double po[3] = {700.0, 110.0, 820.0}, offo[4] = {40.0, 0.0, -25.0, 0.2};
        double a = 0.25;
        ep[0] = e[0] + offc[0]; ep[1] = e[1] + offc[1]; ep[2] = e[2] + offc[2];
        la_camera(VPc, e, a, 0.05);
        la_camera(VPp, ep, a + offc[3], 0.05);
        n++; if (!la_m4inv_d(VPi, VPc) || !ls_eye_of(eye, VPi) || ls_d3(eye, e) > 1e-6) { fail++; }
        ls_cam_xform(K, eye, offc);
        ls_m4_mul(M, K, VPc);
        for (k = 0; k < 6; k++) {
            ls_img(ia, pts[k], M);
            ls_img(ib, pts[k], VPp);
            n++; if (ls_d3(ia, ib) > 1e-6 * (1.0 + fabs(ib[2]))) { fail++; }
        }
        ls_obj_xform(X, po, offo); /* anderer VT: seine Draws (Weltursprung po) erst X, dann K */
        ls_m4_mul(MX, X, K);
        ls_m4_mul(MX, MX, VPc);
        for (k = 0; k < 6; k++) {
            double q[3];
            ls_xform_pt(q, pts[k], X);
            ls_img(ia, pts[k], MX);
            ls_img(ib, q, VPp);
            n++; if (ls_d3(ia, ib) > 1e-6 * (1.0 + fabs(ib[2]))) { fail++; }
        }
        ls_cam_xform(K, eye, z);
        for (k = 0; k < 16; k++) { n++; if (fabs(K[k] - ((k % 5) == 0 ? 1.0 : 0.0)) > 1e-9) { fail++; } }
    }
    printf("LOCSMOOTH (W385): %d Faelle (Abklingen 1/2/3-Listen, Rest + neue Korrektur, Gier-Wrap, Objekt Lage/Drehung/null, "
           "Kamera Auge/Bild/null, Objekt von vorhergesagter Kamera): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W387 LOC-SMOOTH-OPP: andere VTs verzoegert zeigen (loc_smooth_math.h) ----------
 * (a) Historie: T - d mit Bruchteil linear, Gier-Wrap, fehlender/fremder Tick -> verkuerzt bzw. 0. (b) Versatz
 * Lage(T - d) - Lage(T), Objekt-Matrix bringt den Mittelpunkt dorthin. (c) Bedarf einer Korrektur (0..3) aus Ringen
 * vorher/nachher, Gier zaehlt mit Hebel. (d) Auto-Regelung: aus = 0, fest = 1 (Rampe), auto ohne Korrekturen 0, nach
 * 2 sichtbaren 1, nach 3 mit Bedarf 2 -> 2 (bzw. Obergrenze 1), Absenken erst nach Fenster + Ruhezeit, nie schneller als
 * 1/20 Tick je Tick, Zufallsfolge beschraenkt. */
static void lso_put(ls_hist_t *h, unsigned t, unsigned obj, double x, double yaw)
{
    double p[4];
    p[0] = x; p[1] = 5.0; p[2] = -2.0 * x; p[3] = yaw;
    ls_hist_put(h, t, obj, p);
}
/* W390 LOC-OWN-PREDICT: Korrektur zwischen zwei Vorlaeufen, Anzeige-Versatz, stetige Anzeige bei Korrektur. */
static void test_locownpred(void)
{
    int n = 0, fail = 0, k, i, ok[4] = {1, 1, 1, 1};
    unsigned gt[4] = {102, 103, 104, 105};
    float p[4][4], pp[4] = {1000.f, 5.f, 2000.f, 3.10f}, pred[4];
    double c[4], sim[4], res[4] = {0, 0, 0, 0}, o[4];
    for (k = 0; k < 4; k++) {
        p[k][0] = 900.f + (float)k * 30.f; p[k][1] = 5.f; p[k][2] = 2000.f; p[k][3] = -3.10f;
    }
    /* (a) Korrektur am gemeinsamen Tick, Gier ueber +-pi */
    n++; if (!ls_own_corr(105, pp, 4, gt, (const float(*)[4])p, ok, c) || fabs(c[0] - (1000.0 - 990.0)) > 1e-4 ||
             fabs(c[3] - ls_wrap(3.10 - (-3.10))) > 1e-5 || fabs(c[3]) > 0.1) { fail++; }
    n++; if (ls_own_corr(106, pp, 4, gt, (const float(*)[4])p, ok, c)) { fail++; } /* nicht enthalten */
    ok[3] = 0;
    n++; if (ls_own_corr(105, pp, 4, gt, (const float(*)[4])p, ok, c)) { fail++; } /* Lage ungueltig */
    ok[3] = 1;
    /* (b) Versatz und Grenzen */
    pred[0] = 1500.f; pred[1] = 0.f; pred[2] = -200.f; pred[3] = 0.3f;
    sim[0] = 1000.0; sim[1] = 0.0; sim[2] = 0.0; sim[3] = 0.1;
    n++; if (!ls_own_offset(pred, sim, res, 20000.0, o) || fabs(o[0] - 500.0) > 1e-4 || fabs(o[2] + 200.0) > 1e-4 || fabs(o[3] - 0.2) > 1e-6) { fail++; }
    res[0] = -100.0; res[3] = 0.05;
    n++; if (!ls_own_offset(pred, sim, res, 20000.0, o) || fabs(o[0] - 400.0) > 1e-4 || fabs(o[3] - 0.25) > 1e-6) { fail++; }
    res[0] = 0.0; res[3] = 0.0;
    pred[0] = 30000.f;
    n++; if (ls_own_offset(pred, sim, res, 20000.0, o) || o[0] != 0.0 || o[3] != 0.0) { fail++; } /* Teleport */
    pred[0] = 1500.f; pred[3] = 2.0f;
    n++; if (ls_own_offset(pred, sim, res, 20000.0, o)) { fail++; } /* Gier-Sprung */
    /* (c) gleichfoermige Fahrt (v je Tick), Vorlauf 2 Ticks; bei Tick 10 korrigiert ein neuer Vorlauf die Vorhersage um
     * delta. Angezeigt = Vorhersage + abklingende Korrektur: Schritt je Tick weicht hoechstens delta/3 von v ab. */
    {
        ls_track_t t;
        double v = 120.0, delta = -90.0, prevd = 0.0, worst = 0.0, shift = 0.0, last_final = 0.0;
        unsigned lastgt = 0;
        memset(&t, 0, sizeof t);
        for (k = 0; k < 30; k++) {
            unsigned g[3];
            float q[3][4];
            int qo[3] = {1, 1, 1};
            double r4[4], s4[4], d;
            if (k == 10) shift = delta; /* ab hier sagt jeder Vorlauf delta weniger voraus */
            for (i = 0; i < 3; i++) {
                g[i] = (unsigned)(k + i + 1);
                q[i][0] = (float)(v * (double)(k + i + 1) + shift); q[i][1] = 0.f; q[i][2] = 0.f; q[i][3] = 0.f;
            }
            if (lastgt) {
                float lp[4];
                lp[0] = (float)last_final; lp[1] = lp[2] = lp[3] = 0.f;
                if (ls_own_corr(lastgt, lp, 3, g, (const float(*)[4])q, qo, c) && (fabs(c[0]) > 1e-6)) ls_track_add(&t, c, 3);
            }
            (void)ls_track_step(&t, r4);
            s4[0] = v * (double)(k + 1); s4[1] = s4[2] = s4[3] = 0.0; /* simuliert (Tick k + 1) */
            if (!ls_own_offset(q[2], s4, r4, 20000.0, o)) { fail++; break; }
            d = s4[0] + o[0];
            if (k > 0 && fabs((d - prevd) - v) > worst) worst = fabs((d - prevd) - v);
            prevd = d;
            lastgt = g[2];
            last_final = q[2][0];
        }
        n++; if (worst > fabs(delta) / 3.0 + 1e-3 || worst < fabs(delta) / 3.0 - 1e-3) { fail++; }
    }
    { /* (d) Drehung um den VT-Mittelpunkt: das vorhergesagte Auge erscheint nach K am echten Auge, Blickrichtung um dG */
        double e[3] = {100.0, 2500.0, 1800.0}, cc[3] = {100.0, 0.0, 0.0}, off4[4] = {300.0, 0.0, 900.0, 0.2}, oc[4], K[16];
        double ep[3], m[16], r[16], d[3], t[3], u[3];
        ls_cam_off_pivot(off4, e, cc, oc);
        ls_m4_yaw(r, off4[3]);
        for (i = 0; i < 3; i++) d[i] = e[i] - cc[i];
        ls_xform_pt(u, d, r);
        for (i = 0; i < 3; i++) ep[i] = cc[i] + off4[i] + u[i]; /* vorhergesagtes Auge */
        ls_cam_xform(K, e, oc);
        ls_xform_pt(t, ep, K);
        n++; if (fabs(t[0] - e[0]) + fabs(t[1] - e[1]) + fabs(t[2] - e[2]) > 1e-6) { fail++; }
        oc[3] = 0.0; off4[3] = 0.0;
        ls_cam_off_pivot(off4, e, cc, oc);
        n++; if (fabs(oc[0] - 300.0) + fabs(oc[2] - 900.0) > 1e-9) { fail++; } /* ohne Drehung = reiner Versatz */
        (void)m;
    }
    { /* (e) Vorsprung 3 -> 2 Ticks bei gleichfoermiger Fahrt: mit Ausgleich laeuft die Anzeige ohne Stillstand weiter */
        float a[4] = {1000.f, 0.f, 500.f, 0.3f}, b[4] = {880.f, 0.f, 500.f, 0.28f};
        double c[4];
        ls_own_leadchg(a, b, -1, c);
        n++; if (fabs(c[0] - 120.0) > 1e-4 || fabs(c[2]) > 1e-9 || fabs(c[3] - 0.02) > 1e-6) { fail++; }
        ls_own_leadchg(a, b, 1, c);
        n++; if (fabs(c[0] + 120.0) > 1e-4) { fail++; }
    }
    printf("LOCOWNPRED (W390): %d Faelle (Korrektur am gemeinsamen Tick, Gier-Wrap, Versatz, Teleport/Gier-Grenze, stetige Anzeige): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W393 LOC-PACING: Bildtakt (render_pace.h) ---------- */
typedef struct { LONG a, b[2000], c; } pace_tst_t; /* alle Felder = Folgenummer: zerrissen, wenn nicht gleich */
static volatile LONG pace_tst_seq, pace_tst_stop;
static pace_tst_t pace_tst_slots[PACE_PUB_SLOTS];
static DWORD WINAPI pace_tst_writer(LPVOID p)
{
    LONG i, k;
    static pace_tst_t v;
    (void)p;
    for (i = 1; !pace_tst_stop; i++) {
        v.a = v.c = i;
        for (k = 0; k < 2000; k++) { v.b[k] = i; }
        pace_pub_write(&pace_tst_seq, pace_tst_slots, sizeof v, &v);
        if ((i & 1) == 0) { /* Paare dicht hintereinander (Live-Tick + Vorlauf), dann kurz Ruhe */
            for (k = 0; k < 2000; k++) { YieldProcessor(); }
        }
    }
    return 0;
}

static void test_pacing(void)
{
    int n = 0, fail = 0, i;
    LONGLONG f = 10000000; /* 10 MHz wie QPC */
    { /* (a) Bilduhr: L springt +30 ms und nach 1,6 s -30 ms. Alt (L direkt): gezeigte Zeit laeuft zurueck bzw. springt.
       *     Neu (pace_lat_step 200/20 Promille): gezeigte Zeit steigt immer, Schritt je Bild 80..102 % des Bildabstands. */
        LONGLONG dt = f / 120, due = 0, lat = 0, want, v, vlast = 0;
        int back_old = 0, bad_new = 0, conv = 0;
        LONGLONG lold = 0;
        for (i = 0; i < 1200; i++) {
            want = (i >= 100 && i < 292) ? f * 82 / 1000 : f * 52 / 1000;
            due += dt;
            if (i > 0 && (due - want) < (due - dt - lold)) { back_old++; } /* alt: v = due - want */
            lold = want;
            lat = pace_lat_step(lat, want, i ? dt : 0, 200, 20, f / 10);
            v = due - lat;
            if (i > 0) {
                LONGLONG st = v - vlast;
                if (st <= 0 || st < dt * 79 / 100 || st > dt * 103 / 100) { bad_new++; }
            }
            vlast = v;
            if (i == 1199 && lat == f * 52 / 1000) { conv = 1; }
        }
        n++; if (back_old < 1) { fail++; printf("  PACING (a) alt ohne Ruecklauf?\n"); }
        n++; if (bad_new) { fail++; printf("  PACING (a) neu %d unstetige Schritte\n", bad_new); }
        n++; if (!conv) { fail++; printf("  PACING (a) L nicht eingeschwungen\n"); }
    }
    { /* (b) Snap, Start, Grenzen */
        n++; if (pace_lat_step(0, 500, 10, 200, 20, 0) != 500) { fail++; }
        n++; if (pace_lat_step(1000, 3000, 1000, 200, 20, 1500) != 3000) { fail++; } /* > snap: sofort */
        n++; if (pace_lat_step(1000, 2000, 1000, 200, 20, 1500) != 1200) { fail++; } /* +20 % */
        n++; if (pace_lat_step(1000, 500, 1000, 200, 20, 0) != 980) { fail++; }       /* -2 % */
        n++; if (pace_lat_step(1000, 1010, 1000, 200, 20, 0) != 1010) { fail++; }     /* innerhalb: Ziel */
    }
    { /* (c) Kennzahlen Bildabstand */
        float v[100];
        pace_ft_t r;
        for (i = 0; i < 100; i++) { v[i] = 8.33f; }
        v[10] = 9.5f; v[20] = 16.7f; v[30] = 7.0f;
        r = pace_ft_sum(v, 100, 8.333);
        n++; if (r.out1 != 3 || fabs(r.p50 - 8.33) > 1e-3 || fabs(r.mx - 16.7) > 1e-3 || fabs(r.p99 - 9.5) > 1e-3) { fail++; printf("  PACING (c) out1=%d p50=%.3f p99=%.3f max=%.3f\n", r.out1, r.p50, r.p99, r.mx); }
    }
    { /* (d) gezeigte Spielzeit: doppelt (0), Sprung, Median */
        float g[60];
        pace_g_t r;
        for (i = 0; i < 60; i++) { g[i] = 1.0f / 6.0f; }
        g[5] = 0.0f; g[6] = 2.0f / 6.0f; g[40] = 0.5f;
        r = pace_g_sum(g, 60);
        n++; if (r.same != 1 || r.jump != 2 || fabs(r.med - 1.0 / 6.0) > 1e-6 || r.dev99 < 0.99) { fail++; printf("  PACING (d) same=%d jump=%d med=%.4f dev99=%.3f\n", r.same, r.jump, r.med, r.dev99); }
    }
    { /* (e) VBlank-Raster: Mitte zwischen zwei VBlanks (k VBlanks je Bild) bzw. gleichmaessig (m Bilder je VBlank) */
        LONGLONG st = 0, of = 0;
        n++; if (pace_vb_next(1020, 1000, 100, 50) != 1050 || pace_vb_next(1050, 1000, 100, 50) != 1150) { fail++; }
        n++; if (pace_vb_next(700, 1000, 100, 50) != 750 || pace_vb_next(650, 1000, 100, 50) != 750) { fail++; } /* vor vb */
        n++; if (!pace_vb_grid(60.0, f / 60, f, &st, &of) || st != f / 60 || of != f / 120) { fail++; }       /* 60 auf 60 Hz */
        n++; if (!pace_vb_grid(60.0, f / 120, f, &st, &of) || st != f / 60 || of != f / 240) { fail++; }      /* k = 2 */
        n++; if (!pace_vb_grid(120.0, f / 60, f, &st, &of) || st != f / 120 || of != f / 240) { fail++; }     /* m = 2 */
        n++; if (pace_vb_grid(144.0, f / 120, f, &st, &of) || pace_vb_grid(100.0, f / 60, f, &st, &of)) { fail++; } /* krumm */
        { /* Rasterpunkte nie naeher als ein Viertel Periode am VBlank, auch bei 119,9 Hz und 120 Bildern */
            LONGLONG per = f * 1000 / 119900, vb = 12345, t = 20000, last = 0;
            int bad = 0;
            if (!pace_vb_grid(120.0, per, f, &st, &of)) { bad++; }
            for (i = 0; i < 500 && !bad; i++) {
                LONGLONG s2 = pace_vb_next(t + f / 120 - st / 2, vb, st, of), ph = (s2 - vb) % per;
                if (last && s2 - last != st) { bad++; }
                if (ph < per / 4 || ph > per * 3 / 4) { bad++; }
                last = t = s2;
            }
            n++; if (bad) { fail++; printf("  PACING (e) %d Fehler im Raster\n", bad); }
        }
    }
    { /* (i) Tick-Zeitbasis: ein Tick ein Feld (16,7 ms) spaet, der naechste holt auf -> Abstaende 50 ms +-4 %, kein
       *     Neuansatz. Spiel verliert dauerhaft 70 ms bzw. ein Feld (Phase verschoben) -> Neuansatz sofort bzw. beim
       *     zweiten Tick, danach wieder Erwartung. Takt 1 % langsamer -> folgt ohne Neuansatz (Abstand beschraenkt). */
        LONGLONG P = f / 20, fld = f / 60, prev = 0, raw, r, worst = 0, le = 0, sh;
        int sn, snaps = 0, k2, at = -1;
        for (k2 = 1; k2 <= 40; k2++) {
            raw = (LONGLONG)k2 * P + (k2 == 10 ? fld : 0);
            r = pace_ts_step(prev, raw, P, &sn, &le);
            snaps += sn;
            if (k2 > 1) { LONGLONG d = r - prev - P; if (d < 0) { d = -d; } if (d > worst) { worst = d; } }
            prev = r;
        }
        n++; if (snaps || worst > P / 25) { fail++; printf("  PACING (i) Feld spaet: snaps=%d worst=%lld\n", snaps, worst); }
        for (sh = 0; sh < 2; sh++) { /* 0: 70 ms verloren, 1: ein Feld verloren (ab Tick 10 dauerhaft) */
            LONGLONG lost = sh ? fld : f * 70 / 1000;
            prev = 0; le = 0; snaps = 0; at = -1;
            for (k2 = 1; k2 <= 40; k2++) {
                raw = (LONGLONG)k2 * P + (k2 >= 10 ? lost : 0);
                prev = pace_ts_step(prev, raw, P, &sn, &le);
                if (sn) { snaps++; if (at < 0) { at = k2; } }
            }
            n++; if (snaps != 1 || at != (sh ? 11 : 10) || prev != 40 * P + lost) { fail++; printf("  PACING (i) verloren %lld: snaps=%d bei %d\n", lost, snaps, at); }
        }
        r = pace_ts_step(prev, prev + P + f / 5, P, &sn, &le);
        n++; if (!sn || r != prev + P + f / 5) { fail++; }
        prev = 0; worst = 0; le = 0; snaps = 0;
        for (k2 = 1; k2 <= 400; k2++) { /* Takt 1 % langsamer */
            raw = (LONGLONG)k2 * (P + P / 100);
            prev = pace_ts_step(prev, raw, P, &sn, &le);
            snaps += sn;
            if (k2 > 100) { LONGLONG d = prev - raw; if (d < 0) { d = -d; } if (d > worst) { worst = d; } }
        }
        n++; if (snaps || worst > P / 10) { fail++; printf("  PACING (i) Drift: snaps=%d Abstand %lld\n", snaps, worst); }
    }
    { /* (j) Elastisches Halten: Ticks alle 50 ms (Ankunft = Zustandszeit + 40 ms), Tick 20 kommt 30 ms spaet. Bild
       *     120 Hz, Latenz-Ziel 45 ms. Alt (L fest): nach dem Halten springt die gezeigte Zeit um ~30 ms nach vorn.
       *     Neu: gezeigte Zeit bleibt beim Halten stehen und laeuft danach mit <= 102 % weiter (kein Sprung). */
        LONGLONG P = f / 20, dt = f / 120, tgt = f * 45 / 1000, due, v, vlo = -1, vln = -1, Ln = 0, Lnd = 0;
        double jo = 0.0, jn = 0.0;
        int frames;
        for (frames = 1; frames < 600; frames++) {
            LONGLONG newest, arr;
            int k3;
            due = (LONGLONG)frames * dt + f;
            newest = -1;
            for (k3 = 0; k3 < 100; k3++) { /* juengster angekommener Tick zur Zeit due */
                arr = (LONGLONG)k3 * P + f * 40 / 1000 + (k3 == 20 ? f * 30 / 1000 : 0);
                if (arr <= due) { newest = (LONGLONG)k3 * P; }
            }
            if (newest < 0) { continue; }
            v = due - tgt; if (v > newest) { v = newest; }                       /* alt: Halten, danach Sprung */
            if (vlo >= 0) { double st = (double)(v - vlo) / (double)dt; if (st > jo) { jo = st; } }
            vlo = v;
            Ln = Ln > 0 ? pace_lat_step(Ln, tgt, Lnd ? due - Lnd : 0, 50, 20, f / 10) : tgt; /* neu */
            if (due - Ln > newest) { Ln = pace_lat_hold(Ln, due - newest, tgt, f / 10); }
            Lnd = due;
            v = due - Ln;
            if (vln >= 0) { double st = (double)(v - vln) / (double)dt; if (st > jn) { jn = st; } }
            vln = v;
        }
        n++; if (jo < 2.0) { fail++; printf("  PACING (j) alt ohne Sprung? %.2f\n", jo); }
        n++; if (jn > 1.021) { fail++; printf("  PACING (j) neu Schritt %.3f Bildabstaende\n", jn); }
    }
    { /* (f) Phase im Tick */
        n++; if (pace_phase_bin(125, 100, 50, 10) != 5 || pace_phase_bin(95, 100, 50, 10) != 9) { fail++; }
    }
    { /* (g) Doppelpuffer: Schreiber veroeffentlicht ohne Pause (auch zwei Freigaben dicht hintereinander), Leser liest
       *     200 000 Mal - nie ein zerrissener Stand, Folgenummer nie rueckwaerts, nie gesperrt. */
        HANDLE th;
        int torn = 0, back = 0, okn = 0;
        /* 8 KB je Stand: Lesen dauert lange genug, dass zwei Freigaben hineinfallen (mit 2 Plaetzen zerrissen) */
        LONG last = 0;
        static pace_tst_t o;
        pace_tst_seq = 0; pace_tst_stop = 0;
        memset(pace_tst_slots, 0, sizeof pace_tst_slots);
        th = CreateThread(NULL, 0, pace_tst_writer, NULL, 0, NULL);
        { DWORD w0 = GetTickCount(); while (!pace_tst_seq && GetTickCount() - w0 < 2000u) { Sleep(0); } } /* Schreiber laeuft */
        for (i = 0; i < 100000; i++) {
            int k, bad = 0;
            if (!pace_pub_read(&pace_tst_seq, pace_tst_slots, sizeof o, &o)) { continue; }
            okn++;
            for (k = 0; k < 2000; k++) { if (o.b[k] != o.a) { bad = 1; } }
            if (o.c != o.a) { bad = 1; }
            if (bad) { torn++; }
            if (o.a < last) { back++; }
            last = o.a;
        }
        InterlockedExchange(&pace_tst_stop, 1);
        if (th) { WaitForSingleObject(th, 5000); CloseHandle(th); }
        n++; if (torn || back || okn < 1000) { fail++; printf("  PACING (g) zerrissen=%d rueckwaerts=%d gelesen=%d\n", torn, back, okn); }
    }
    { /* (h) Ablauf fest nachgestellt: Leser hat q gesehen, der Schreiber gibt q+1 frei und schreibt gerade q+2 (halb).
       *     Der Leser kopiert jetzt und prueft: Freigabe q+1 erlaubt, sein Platz q darf nicht der halb geschriebene sein
       *     (mit zwei Plaetzen waere er es: zerrissener Stand). */
        static pace_tst_t sl[PACE_PUB_SLOTS], w, o2;
        volatile LONG sq = 0;
        LONG q, k2;
        int bad = 0;
        memset(sl, 0, sizeof sl);
        for (k2 = 1; k2 <= 5; k2++) { w.a = w.c = k2; for (i = 0; i < 2000; i++) { w.b[i] = k2; } pace_pub_write(&sq, sl, sizeof w, &w); }
        q = sq;                                                              /* Leser: Folgenummer gelesen */
        w.a = w.c = q + 1; for (i = 0; i < 2000; i++) { w.b[i] = q + 1; }
        pace_pub_write(&sq, sl, sizeof w, &w);                               /* Schreiber: q+1 frei */
        { pace_tst_t *half = &sl[(q + 2) % PACE_PUB_SLOTS];                  /* Schreiber: q+2 halb geschrieben */
          half->a = q + 2; for (i = 0; i < 1000; i++) { half->b[i] = q + 2; } }
        memcpy(&o2, &sl[q % PACE_PUB_SLOTS], sizeof o2);                     /* Leser kopiert seinen Platz */
        if ((LONG)(sq - q) <= 1) {                                           /* Pruefung wuerde bestehen */
            for (i = 0; i < 2000; i++) { if (o2.b[i] != o2.a) { bad = 1; } }
            if (o2.c != o2.a || o2.a != q) { bad = 1; }
        }
        n++; if (bad) { fail++; printf("  PACING (h) zerrissener Stand trotz bestandener Pruefung\n"); }
    }
    printf("PACING (W393): %d Faelle (stetige Bilduhr, Kennzahlen, VBlank-Raster, Phase, Doppelpuffer 3 Plaetze): %d Fehler\n", n, fail);
    g_fail += fail;
}

static void test_locsmoothopp(void)
{
    int n = 0, fail = 0, i, r;
    unsigned t;
    ls_hist_t h, pre, post;
    ls_auto_t a;
    double o[4], off[4], X[16], c[3], q[3];
    /* (a) */
    ls_hist_reset(&h);
    for (t = 100; t <= 105; t++) lso_put(&h, t, 7u, 10.0 * t, 0.1 * (t - 100));
    r = ls_hist_at(&h, 105, 7u, 0.0, o); n++; if (r != 2 || o[0] != 1050.0) { fail++; }
    r = ls_hist_at(&h, 105, 7u, 1.0, o); n++; if (r != 2 || o[0] != 1040.0 || fabs(o[2] + 2080.0) > 1e-9) { fail++; }
    r = ls_hist_at(&h, 105, 7u, 0.5, o); n++; if (r != 2 || fabs(o[0] - 1045.0) > 1e-9 || fabs(o[3] - 0.45) > 1e-9) { fail++; }
    r = ls_hist_at(&h, 105, 7u, 1.25, o); n++; if (r != 2 || fabs(o[0] - 1037.5) > 1e-9) { fail++; }
    r = ls_hist_at(&h, 105, 8u, 0.0, o); n++; if (r != 0) { fail++; } /* anderes Objekt (Neustart) */
    r = ls_hist_at(&h, 106, 7u, 0.0, o); n++; if (r != 0) { fail++; } /* Tick fehlt */
    lso_put(&h, 104, 7u, 1040.0, 3.1);
    lso_put(&h, 105, 7u, 1050.0, -3.1);
    r = ls_hist_at(&h, 105, 7u, 0.5, o); n++; if (r != 2 || fabs(fabs(o[3]) - LS_PI) > 1e-9) { fail++; } /* Wrap */
    ls_hist_reset(&h);
    lso_put(&h, 105, 7u, 1050.0, 0.0);
    lso_put(&h, 104, 7u, 1040.0, 0.0);
    lso_put(&h, 102, 7u, 1020.0, 0.0); /* 103 fehlt */
    r = ls_hist_at(&h, 105, 7u, 1.5, o); n++; if (r != 1 || o[0] != 1040.0) { fail++; }
    r = ls_hist_at(&h, 105, 7u, 2.5, o); n++; if (r != 1 || o[0] != 1040.0) { fail++; }
    lso_put(&h, 97, 7u, 970.0, 0.0); /* ueberschreibt Platz 105 & 7 = 1 -> Tick 105 fehlt */
    r = ls_hist_at(&h, 105, 7u, 0.0, o); n++; if (r != 0) { fail++; }
    /* (b) */
    ls_hist_reset(&h);
    for (t = 200; t <= 204; t++) lso_put(&h, t, 3u, 100.0 * t, 0.01 * t);
    r = ls_delay_off(&h, 204, 3u, 0.0, off); n++; if (r != 2 || off[0] != 0.0 || off[3] != 0.0) { fail++; }
    r = ls_delay_off(&h, 204, 3u, 0.6, off);
    n++; if (r != 2 || fabs(off[0] + 60.0) > 1e-9 || fabs(off[2] - 120.0) > 1e-9 || fabs(off[3] + 0.006) > 1e-9) { fail++; }
    {
        double p[3] = {20400.0, 5.0, -40800.0}, want[3] = {20340.0, 5.0, -40680.0};
        ls_obj_xform(X, p, off);
        ls_xform_pt(q, p, X);
        n++; if (ls_d3(q, want) > 1e-6) { fail++; }
        c[0] = p[0] + 1000.0; c[1] = p[1]; c[2] = p[2]; /* Punkt 1 m daneben dreht um dGier mit */
        ls_xform_pt(q, c, X);
        n++; if (fabs(sqrt((q[0] - want[0]) * (q[0] - want[0]) + (q[2] - want[2]) * (q[2] - want[2])) - 1000.0) > 1e-6) { fail++; }
    }
    r = ls_delay_off(&h, 204, 9u, 1.0, off); n++; if (r != 0 || off[0] != 0.0) { fail++; }
    /* (c) */
    ls_hist_reset(&pre);
    for (t = 300; t <= 305; t++) lso_put(&pre, t, 1u, 10.0 * t, 0.0);
    post = pre;
    n++; if (ls_need(&pre, &post, 305, 1u, 20.0, 2) != 0) { fail++; }
    lso_put(&post, 305, 1u, 3050.0 + 50.0, 0.0);
    n++; if (ls_need(&pre, &post, 305, 1u, 20.0, 2) != 1) { fail++; }
    n++; if (ls_need(&pre, &post, 305, 1u, 200.0, 2) != 0) { fail++; } /* weiter weg: Schwelle hoeher */
    lso_put(&post, 304, 1u, 3040.0 + 30.0, 0.0);
    n++; if (ls_need(&pre, &post, 305, 1u, 20.0, 2) != 2) { fail++; }
    lso_put(&post, 303, 1u, 3030.0, 0.02); /* Gier 0,02 rad * 2000 = 40 */
    n++; if (ls_need(&pre, &post, 305, 1u, 20.0, 2) != 3) { fail++; }
    lso_put(&post, 303, 1u, 3030.0 + 5.0, 0.0);
    n++; if (ls_need(&pre, &post, 305, 1u, 20.0, 2) != 2) { fail++; }
    /* (d) aus / fest */
    ls_auto_reset(&a);
    ls_auto_event(&a, 2); ls_auto_event(&a, 2); ls_auto_event(&a, 2);
    for (i = 0; i < 50; i++) { n++; if (ls_auto_step(&a, 0, 2) != 0.0) { fail++; break; } }
    ls_auto_reset(&a);
    for (i = 1; i <= 40; i++) {
        double d = ls_auto_step(&a, 2, 2);
        if (i == 10) { n++; if (fabs(d - 0.5) > 1e-9) { fail++; } }
        if (i >= 20) { n++; if (fabs(d - 1.0) > 1e-9) { fail++; break; } }
    }
    /* auto: ohne Korrekturen 0; eine sichtbare reicht nicht; zwei -> 1 */
    ls_auto_reset(&a);
    for (i = 0; i < 1000; i++) ls_auto_step(&a, 1, 2);
    n++; if (a.d != 0.0 || a.target != 0) { fail++; }
    ls_auto_event(&a, 0); ls_auto_event(&a, 1);
    for (i = 0; i < 100; i++) ls_auto_step(&a, 1, 2);
    n++; if (a.d != 0.0 || a.target != 0) { fail++; }
    ls_auto_event(&a, 1);
    ls_auto_step(&a, 1, 2);
    n++; if (a.target != 1 || fabs(a.d - LS_AUP) > 1e-12) { fail++; }
    for (i = 0; i < 19; i++) ls_auto_step(&a, 1, 2);
    n++; if (fabs(a.d - 1.0) > 1e-9) { fail++; }
    /* Absenken: Ziel 1 bis Fenster + Ruhezeit nach der letzten Korrektur, dann Rampe ab */
    {
        unsigned last = a.ev_t[(a.ev_n - 1u) % LS_AEV];
        int ok480 = 0, ok520 = 0, ok570 = 0;
        double prev = a.d, dmax = 0.0;
        while (a.now < last + 600u) {
            double d = ls_auto_step(&a, 1, 2);
            if (fabs(d - prev) > dmax) dmax = fabs(d - prev);
            prev = d;
            if (a.now == last + 480u) ok480 = a.target == 1 && fabs(a.d - 1.0) < 1e-9;
            if (a.now == last + 520u) ok520 = a.target == 0 && a.d < 1.0;
            if (a.now == last + 570u) ok570 = a.d == 0.0;
        }
        n++; if (!ok480) { fail++; }
        n++; if (!ok520) { fail++; }
        n++; if (!ok570) { fail++; }
        n++; if (dmax > LS_ADN + 1e-12) { fail++; }
    }
    /* starker Jitter: 3 x Bedarf 2 -> 2 (Obergrenze 1 -> 1) */
    ls_auto_reset(&a);
    ls_auto_event(&a, 2); ls_auto_event(&a, 3); ls_auto_event(&a, 2);
    for (i = 0; i < 60; i++) ls_auto_step(&a, 1, 2);
    n++; if (a.target != 2 || fabs(a.d - 2.0) > 1e-9) { fail++; }
    ls_auto_reset(&a);
    ls_auto_event(&a, 2); ls_auto_event(&a, 3); ls_auto_event(&a, 2);
    for (i = 0; i < 60; i++) ls_auto_step(&a, 1, 1);
    n++; if (a.target != 1 || fabs(a.d - 1.0) > 1e-9) { fail++; }
    /* 2 -> 1 nach Fenster + Ruhe, 1 -> 0 nach weiterer Ruhe */
    ls_auto_reset(&a);
    ls_auto_event(&a, 2); ls_auto_event(&a, 2); ls_auto_event(&a, 2);
    for (i = 0; i < 520; i++) ls_auto_step(&a, 1, 2);
    n++; if (a.target != 1) { fail++; }
    for (i = 0; i < 260; i++) ls_auto_step(&a, 1, 2);
    n++; if (a.target != 0 || a.d != 0.0) { fail++; }
    /* Zufallsfolge: beschraenkt, nie sprunghaft */
    {
        unsigned s = 12345u;
        double prev = 0.0, worst = 0.0, lo = 0.0, hi = 0.0;
        ls_auto_reset(&a);
        for (i = 0; i < 20000; i++) {
            double d;
            s = s * 1103515245u + 12345u;
            if (((s >> 16) & 63u) == 0u) ls_auto_event(&a, (int)((s >> 8) & 3u));
            d = ls_auto_step(&a, 1, 2);
            if (fabs(d - prev) > worst) worst = fabs(d - prev);
            if (d < lo) lo = d;
            if (d > hi) hi = d;
            prev = d;
        }
        n++; if (worst > LS_AUP + 1e-12 || lo < 0.0 || hi > 2.0 || hi <= 0.0) { fail++; }
    }
    printf("LOCSMOOTHOPP (W387): %d Faelle (Historie T-d, Wrap, Luecken, Versatz/Objekt, Bedarf, Auto aus/fest/auto, Hysterese, Jitter, Zufallsfolge): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W361 LOC-INTERP-CRASH: Liste haelt Schatten-Views ueber die Lebensdauer des Eintrags hinaus ----------
 * Nachbau des Absturzpfads: Eintrag gibt Textur/Views frei, die Liste bindet die SRV danach per Deferred-Context
 * (dort lag der Absturz: AllocateDependentCLS<CResource> mit Ressource NULL). */
static void test_shref(void)
{
    int fail = 0, n = 0;
    D3D11_TEXTURE2D_DESC td;
    ID3D11Texture2D *tex = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    ID3D11ShaderResourceView *srv = NULL;
    ID3D11DeviceContext *dc = NULL;
    ip_shref_t r;
    memset(&td, 0, sizeof td);
    td.Width = td.Height = 16;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(ID3D11Device_CreateTexture2D(g_d, &td, NULL, &tex)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(g_d, (ID3D11Resource *)tex, NULL, &rtv)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(g_d, (ID3D11Resource *)tex, NULL, &srv)) ||
        FAILED(ID3D11Device_CreateDeferredContext(g_d, 0, &dc))) {
        printf("SHREF (W361): Anlegen fehlgeschlagen\n");
        g_fail++;
        return;
    }
    memset(&r, 0, sizeof r);
    ip_shref_take(&r, (ID3D11View *)rtv, NULL, (ID3D11View *)srv, 5u);
    n++; if (!ip_shref_same(&r, 5u) || ip_shref_same(&r, 6u) || ip_shref_same(&r, 0u)) { fail++; } /* Generation */
    n++; if (r.v[0] != (ID3D11View *)rtv || r.v[1] || r.v[2] != (ID3D11View *)srv) { fail++; }
    /* Eintrag wird verdraengt: seine Referenzen gehen weg, die der Liste bleiben */
    ID3D11Texture2D_Release(tex);
    ID3D11RenderTargetView_Release(rtv);
    ID3D11ShaderResourceView_Release(srv);
    n++; { ULONG c1 = ID3D11ShaderResourceView_AddRef(srv), c0 = ID3D11ShaderResourceView_Release(srv);
           if (c1 != 2u || c0 != 1u) { fail++; } } /* nur noch die Liste */
    n++; { ID3D11Resource *res = NULL; /* View haelt die Textur am Leben */
           ID3D11View_GetResource(r.v[2], &res);
           if (!res) { fail++; } else { ID3D11Resource_Release(res); } }
    n++; { ID3D11ShaderResourceView *sv = srv; /* Absturzpfad: Deferred-Context bindet die SRV, Liste ausfuehren */
           ID3D11CommandList *cl = NULL;
           ID3D11DeviceContext_PSSetShaderResources(dc, 0, 1, &sv);
           if (FAILED(ID3D11DeviceContext_FinishCommandList(dc, FALSE, &cl)) || !cl) { fail++; }
           else { ID3D11DeviceContext_ExecuteCommandList(g_c, cl, FALSE); ID3D11CommandList_Release(cl); } }
    ip_shref_drop(&r);
    n++; if (r.v[0] || r.v[1] || r.v[2] || r.gen || ip_shref_same(&r, 5u)) { fail++; }
    ip_shref_drop(&r); /* zweimal unschaedlich */
    n++; if (r.v[0] || r.v[2]) { fail++; }
    ID3D11DeviceContext_ClearState(g_c);
    ID3D11DeviceContext_Release(dc);
    printf("SHREF (W361): %d Faelle (Listen-Referenzen auf Schatten-Views, Generation, Deferred-Bindung nach Freigabe): %d Fehler\n",
           n, fail);
    g_fail += fail;
}

/* ---------- W383 LOC-GH-DATA (#62): Strom-2-Expansion bleibt im reservierten Platz ----------
 * Nachbau des Absturzes: Dreiecksstreifen mit 30000 Vertices, Platz fuer 65536 Eintraege (IM_VB_MAX) zu je 64 Bytes.
 * Die alte Schleife (Grenze IM_VB_MAX*3) haette 89994 Eintraege geschrieben (Tester: Eintrag 70828 lag hinter dem
 * Mapping). Prueft Kappung, Waechterbereich, Reihenfolge je Primitiv und die unveraenderte Expansion ohne Kappung. */
#define W383_VBMAX 65536u
#define W383_ST 64u
static unsigned w383_src(const unsigned char *X, unsigned k) { unsigned v; memcpy(&v, X + (size_t)k * W383_ST, 4); return v; }
static int w383_guard(const unsigned char *X, unsigned cap)
{
    unsigned i;
    for (i = 0; i < 4096u; i++) { if (X[(size_t)cap * W383_ST + i] != 0xCDu) { return 0; } }
    return 1;
}
/* ---------- W747 (#230) loc_cull: CullMode des Spiels, Strips mit Umlaufrichtung ---------- */
static float cull747_area(const float (*p)[2], unsigned a, unsigned b, unsigned c)
{
    return (p[b][0] - p[a][0]) * (p[c][1] - p[a][1]) - (p[b][1] - p[a][1]) * (p[c][0] - p[a][0]);
}
static void test_cull747(void)
{
    int fail = 0, n = 0, w;
    unsigned t, j, e, cap = 3000u;
    float pts[12][2];
    unsigned char *X = (unsigned char *)malloc((size_t)cap * W383_ST), *P = (unsigned char *)malloc((size_t)1200u * W383_ST);
    if (!X || !P) { printf("CULL747: kein Speicher\n"); g_fail++; free(X); free(P); return; }
    /* 1. Abbildung der Xbox-CullMode (GL_CW/GL_CCW) */
    n++; if (sb_cull_mode_d3d11(0x900u) != 2 || sb_cull_mode_d3d11(0x901u) != 3) { fail++; printf("  CULL747 CW/CCW falsch\n"); }
    n++; if (sb_cull_mode_d3d11(0u) != 1 || sb_cull_mode_d3d11(0x404u) != 1) { fail++; printf("  CULL747 NONE/fremd falsch\n"); }
    /* 2. Geltung: nur LoC, Schalter an, 3D, Dreiecksarten ausser Viereck-Strip */
    n++; if (!sb_cull_applies(1, 1, 5u, 1) || !sb_cull_applies(1, 1, 6u, 1) || !sb_cull_applies(1, 1, 7u, 1) ||
             !sb_cull_applies(1, 1, 8u, 1) || !sb_cull_applies(1, 1, 10u, 1)) { fail++; printf("  CULL747 Dreiecksarten\n"); }
    n++; if (sb_cull_applies(1, 1, 9u, 1) || sb_cull_applies(1, 1, 2u, 1) || sb_cull_applies(1, 1, 4u, 1) ||
             sb_cull_applies(1, 1, 6u, 0) || sb_cull_applies(0, 1, 6u, 1) || sb_cull_applies(1, 0, 6u, 1)) { fail++; printf("  CULL747 Ausnahmen\n"); }
    /* 3. Strip im Zickzack (eben): mit Umlaufrichtung haben alle Dreiecke dasselbe Vorzeichen, ohne wechselt es */
    for (j = 0; j < 12u; j++) { pts[j][0] = (float)(j / 2u); pts[j][1] = (float)(j & 1u); }
    for (w = 0; w < 2; w++) {
        int pos = 0, neg = 0;
        for (t = 0; t < 10u; t++) {
            const float ar = cull747_area((const float (*)[2])pts, sb_strip_src(t, 0, w), sb_strip_src(t, 1, w), sb_strip_src(t, 2, w));
            if (ar > 0.0f) { pos++; } else if (ar < 0.0f) { neg++; }
        }
        n++; if (w ? (pos && neg) : !(pos && neg)) { fail++; printf("  CULL747 Umlauf wind=%d pos=%d neg=%d\n", w, pos, neg); }
    }
    n++; if (sb_strip_src(1, 0, 1) != 2u || sb_strip_src(1, 1, 1) != 1u || sb_strip_src(1, 2, 1) != 3u ||
             sb_strip_src(2, 0, 1) != 2u || sb_strip_src(1, 0, 0) != 1u) { fail++; printf("  CULL747 Ecken ungerade/gerade\n"); }
    /* 4. CPU-Aufklappen (rq_exp_fill 16) = dieselbe Abbildung; 6 bleibt wie bisher; gleiche Zahl, gleiche Kappung */
    for (j = 0; j < 1200u; j++) { memset(P + (size_t)j * W383_ST, 0x22, W383_ST); memcpy(P + (size_t)j * W383_ST, &j, 4); }
    e = rq_exp_fill(X, P, W383_ST, 16u, 1200u, cap, W383_VBMAX);
    n++; if (e != rq_exp_fill(X, P, W383_ST, 6u, 1200u, cap, W383_VBMAX)) { fail++; printf("  CULL747 Zahl 16/6\n"); }
    e = rq_exp_fill(X, P, W383_ST, 16u, 1200u, cap, W383_VBMAX);
    for (t = 0; t < e / 3u; t++) {
        for (j = 0; j < 3u; j++) { if (w383_src(X, 3u * t + j) != sb_strip_src(t, j, 1)) { break; } }
        if (j < 3u) { break; }
    }
    n++; if (t != e / 3u) { fail++; printf("  CULL747 rq_exp_fill 16 weicht ab bei Dreieck %u\n", t); }
    e = rq_exp_fill(X, P, W383_ST, 6u, 1200u, cap, W383_VBMAX);
    n++; if (w383_src(X, 3u) != 1u || w383_src(X, 4u) != 2u || w383_src(X, 5u) != 3u) { fail++; printf("  CULL747 Strip 6 veraendert\n"); }
    e = rq_exp_fill(X, P, W383_ST, 16u, 1200u, 30u, W383_VBMAX);
    n++; if (e != 30u) { fail++; printf("  CULL747 Kappung e=%u\n", e); }
    printf("CULL747 (W747 loc_cull): %d/%d ok\n", n - fail, n);
    g_fail += fail;
    free(X); free(P);
}

/* W779 (#215) aa_centroid: Dreieck mit senkrechter Kante bei x = 4,3 in einem 8x8-Ziel (Pixel 4 teilbedeckt, seine
 * Mitte 4,5 liegt ausserhalb). u = x / 8,6: innerhalb des Polygons < 0,5 (Texel 0 gruen = eigene Karte), jenseits der
 * Kante >= 0,5 (Texel 1 rot = Atlas-Nachbar). Ergebnis: aufgeloestes RGBA8-Bild in out. */
static int c779_draw(unsigned samples, int centroid, unsigned char *out)
{
    static const char *kVS =
        "struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
        "O main(float4 p : POSITION0, float2 uv : TEXCOORD0) { O o; o.p = p; o.uv = uv; return o; }\n";
    char ps_src[512];
    const float px[3][2] = { { 4.3f, -8.0f }, { 4.3f, 24.0f }, { -24.0f, 8.0f } };
    float vb[3][6];
    const unsigned char tex[8] = { 0, 255, 0, 255, 255, 0, 0, 255 };
    const FLOAT clr[4] = { 0, 0, 0, 0 };
    ID3DBlob *vsb = NULL, *psb = NULL;
    ID3D11VertexShader *vs = NULL;
    ID3D11PixelShader *ps = NULL;
    ID3D11InputLayout *lay = NULL;
    ID3D11Buffer *b = NULL;
    ID3D11Texture2D *t = NULL, *rt = NULL, *res = NULL, *stg = NULL;
    ID3D11ShaderResourceView *srv = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    ID3D11SamplerState *smp = NULL;
    ID3D11RasterizerState *rs = NULL;
    D3D11_INPUT_ELEMENT_DESC el[2];
    D3D11_TEXTURE2D_DESC td;
    D3D11_SUBRESOURCE_DATA sd;
    D3D11_SAMPLER_DESC smd;
    D3D11_RASTERIZER_DESC rd;
    D3D11_VIEWPORT vp;
    D3D11_MAPPED_SUBRESOURCE m;
    UINT st = 24, off = 0, k, y;
    int ok = 0;
    for (k = 0; k < 3; k++) {
        vb[k][0] = px[k][0] / 4.0f - 1.0f; vb[k][1] = 1.0f - px[k][1] / 4.0f; vb[k][2] = 0.5f; vb[k][3] = 1.0f;
        vb[k][4] = px[k][0] / 8.6f; vb[k][5] = 0.5f;
    }
    snprintf(ps_src, sizeof ps_src,
             "Texture2D t : register(t0); SamplerState s : register(s0);\n"
             "float4 main(float4 p : SV_Position, %sfloat2 uv : TEXCOORD0) : SV_Target { return t.Sample(s, uv); }\n",
             RQP_TEX_INTERP(centroid));
    vsb = compile(kVS, "vs_4_0");
    psb = compile(ps_src, "ps_4_0");
    if (!vsb || !psb) { goto done; }
    ID3D11Device_CreateVertexShader(g_d, vsb->lpVtbl->GetBufferPointer(vsb), vsb->lpVtbl->GetBufferSize(vsb), NULL, &vs);
    ID3D11Device_CreatePixelShader(g_d, psb->lpVtbl->GetBufferPointer(psb), psb->lpVtbl->GetBufferSize(psb), NULL, &ps);
    memset(el, 0, sizeof el);
    el[0].SemanticName = "POSITION"; el[0].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    el[1].SemanticName = "TEXCOORD"; el[1].Format = DXGI_FORMAT_R32G32_FLOAT; el[1].AlignedByteOffset = 16;
    ID3D11Device_CreateInputLayout(g_d, el, 2, vsb->lpVtbl->GetBufferPointer(vsb), vsb->lpVtbl->GetBufferSize(vsb), &lay);
    b = mkbuf(D3D11_BIND_VERTEX_BUFFER, vb, sizeof vb);
    memset(&td, 0, sizeof td);
    td.Width = 2; td.Height = 1; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    sd.pSysMem = tex; sd.SysMemPitch = 8; sd.SysMemSlicePitch = 0;
    ID3D11Device_CreateTexture2D(g_d, &td, &sd, &t);
    if (t) { ID3D11Device_CreateShaderResourceView(g_d, (ID3D11Resource *)t, NULL, &srv); }
    td.Width = 8; td.Height = 8; td.SampleDesc.Count = samples; td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Device_CreateTexture2D(g_d, &td, NULL, &rt);
    if (rt) { ID3D11Device_CreateRenderTargetView(g_d, (ID3D11Resource *)rt, NULL, &rtv); }
    td.SampleDesc.Count = 1; td.BindFlags = 0;
    if (samples > 1u) { ID3D11Device_CreateTexture2D(g_d, &td, NULL, &res); }
    td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Device_CreateTexture2D(g_d, &td, NULL, &stg);
    memset(&smd, 0, sizeof smd);
    smd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    smd.AddressU = smd.AddressV = smd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smd.MaxLOD = D3D11_FLOAT32_MAX;
    ID3D11Device_CreateSamplerState(g_d, &smd, &smp);
    memset(&rd, 0, sizeof rd);
    rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
    rd.MultisampleEnable = samples > 1u;
    ID3D11Device_CreateRasterizerState(g_d, &rd, &rs);
    if (!vs || !ps || !lay || !b || !srv || !rtv || !stg || !smp || !rs || (samples > 1u && !res)) { goto done; }
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = 8; vp.Height = 8; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_ClearState(g_c);
    ID3D11DeviceContext_RSSetViewports(g_c, 1, &vp);
    ID3D11DeviceContext_RSSetState(g_c, rs);
    ID3D11DeviceContext_OMSetRenderTargets(g_c, 1, &rtv, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(g_c, rtv, clr);
    ID3D11DeviceContext_IASetInputLayout(g_c, lay);
    ID3D11DeviceContext_IASetVertexBuffers(g_c, 0, 1, &b, &st, &off);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_c, vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_c, ps, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_c, 0, 1, &srv);
    ID3D11DeviceContext_PSSetSamplers(g_c, 0, 1, &smp);
    ID3D11DeviceContext_Draw(g_c, 3, 0);
    if (samples > 1u) {
        ID3D11DeviceContext_ResolveSubresource(g_c, (ID3D11Resource *)res, 0, (ID3D11Resource *)rt, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
        ID3D11DeviceContext_CopyResource(g_c, (ID3D11Resource *)stg, (ID3D11Resource *)res);
    } else {
        ID3D11DeviceContext_CopyResource(g_c, (ID3D11Resource *)stg, (ID3D11Resource *)rt);
    }
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_c, (ID3D11Resource *)stg, 0, D3D11_MAP_READ, 0, &m))) {
        for (y = 0; y < 8u; y++) { memcpy(out + y * 32u, (const unsigned char *)m.pData + y * m.RowPitch, 32); }
        ID3D11DeviceContext_Unmap(g_c, (ID3D11Resource *)stg, 0);
        ok = 1;
    }
    ID3D11DeviceContext_ClearState(g_c);
done:
    if (vsb) { vsb->lpVtbl->Release(vsb); }
    if (psb) { psb->lpVtbl->Release(psb); }
    if (vs) { ID3D11VertexShader_Release(vs); }
    if (ps) { ID3D11PixelShader_Release(ps); }
    if (lay) { ID3D11InputLayout_Release(lay); }
    if (b) { ID3D11Buffer_Release(b); }
    if (srv) { ID3D11ShaderResourceView_Release(srv); }
    if (t) { ID3D11Texture2D_Release(t); }
    if (rtv) { ID3D11RenderTargetView_Release(rtv); }
    if (rt) { ID3D11Texture2D_Release(rt); }
    if (res) { ID3D11Texture2D_Release(res); }
    if (stg) { ID3D11Texture2D_Release(stg); }
    if (smp) { ID3D11SamplerState_Release(smp); }
    if (rs) { ID3D11RasterizerState_Release(rs); }
    return ok;
}

/* W779 (#215): MSAA darf die Textur-Adressierung am Polygonrand nicht aendern. 4x ohne centroid: der Randpixel tastet
 * an seiner (unbedeckten) Mitte ab -> rot im aufgeloesten Bild (Gegenprobe, zeigt den Fehler); mit centroid nie rot,
 * Randpixel trotzdem gezeichnet. 1x: centroid und Mitte bitgleich (Original-Look ohne MSAA unveraendert). Dazu der
 * Generator: rqp_hlsl setzt centroid an uv/t0..t3 genau mit g_rqp_centroid. */
static void test_centroid779(void)
{
    static unsigned char a[256], c[256];
    static char src[65536];
    int fail = 0, n = 0, red_a = 0, red_c = 0, edge_c = 0, g0 = g_rqp_centroid;
    UINT q = 0, y, i;
    if (FAILED(ID3D11Device_CheckMultisampleQualityLevels(g_d, DXGI_FORMAT_R8G8B8A8_UNORM, 4, &q)) || !q) {
        printf("CENTROID779: 4x MSAA auf WARP nicht verfuegbar (uebersprungen)\n");
        return;
    }
    n++; if (!c779_draw(4, 0, a) || !c779_draw(4, 1, c)) { fail++; printf("  CENTROID779 4x Zeichnen fehlgeschlagen\n"); }
    for (y = 0; y < 8u; y++) {
        for (i = 0; i < 8u; i++) {
            if (a[y * 32u + i * 4u] > 8u) { red_a++; }
            if (c[y * 32u + i * 4u] > 8u) { red_c++; }
        }
        if (c[y * 32u + 4u * 4u + 1u] > 8u) { edge_c++; }
    }
    n++; if (red_a == 0) { fail++; printf("  CENTROID779 Gegenprobe ohne centroid zeigt keinen Atlas-Nachbarn\n"); }
    n++; if (red_c != 0) { fail++; printf("  CENTROID779 mit centroid %d Pixel aus dem Atlas-Nachbarn\n", red_c); }
    n++; if (edge_c != 8) { fail++; printf("  CENTROID779 Randpixel mit centroid nicht gezeichnet (%d/8)\n", edge_c); }
    n++; if (!c779_draw(1, 0, a) || !c779_draw(1, 1, c) || memcmp(a, c, sizeof a) != 0) {
        fail++; printf("  CENTROID779 1x: centroid nicht bitgleich zur Pixelmitte\n");
    }
    n++; if (strcmp(RQP_TEX_INTERP(0), "") != 0 || strcmp(RQP_TEX_INTERP(1), "centroid ") != 0) { fail++; }
    if (sizeof st_ps / sizeof st_ps[0] > 0 && st_ps[0].handle) {
        rqp_info_t info;
        g_rqp_centroid = 1;
        /* alle interpolierten Eingaenge gleich (Register-Packung wie die VS-Ausgabe; die PS-Faelle oben pruefen die Verbindung) */
        n++; if (!rqp_hlsl(st_ps[0].d, 0xF, src, sizeof src, &info) || !strstr(src, "centroid float2 uv : TEXCOORD0") ||
                 !strstr(src, "centroid float4 t0 : TEXCOORD1") || !strstr(src, "centroid float4 t3 : TEXCOORD4") ||
                 !strstr(src, "centroid float4 col : COLOR0") || !strstr(src, "centroid float4 spec : COLOR1") ||
                 !strstr(src, "centroid float fog : TEXCOORD5") || strstr(src, "centroid float4 pos")) { fail++; printf("  CENTROID779 Generator an\n"); }
        g_rqp_centroid = 0;
        n++; if (!rqp_hlsl(st_ps[0].d, 0xF, src, sizeof src, &info) || strstr(src, "centroid")) { fail++; printf("  CENTROID779 Generator aus\n"); }
        g_rqp_centroid = g0;
    }
    printf("CENTROID779 (W779 aa_centroid, #215): %d Faelle (4x Gegenprobe rot=%d, centroid rot=%d Rand=%d/8, 1x bitgleich, Generator): %d Fehler\n",
           n, red_a, red_c, edge_c, fail);
    g_fail += fail;
}

static void test_rqexp(void)
{
    int fail = 0, n = 0;
    unsigned i, e, t, cap = W383_VBMAX;
    size_t xb = (size_t)cap * W383_ST + 4096u;
    unsigned char *X = (unsigned char *)malloc(xb), *P = (unsigned char *)malloc((size_t)80000u * W383_ST);
    if (!X || !P) { printf("RQEXP (W383): kein Speicher\n"); g_fail++; free(X); free(P); return; }
    for (i = 0; i < 80000u; i++) { memset(P + (size_t)i * W383_ST, 0x11, W383_ST); memcpy(P + (size_t)i * W383_ST, &i, 4); }
    /* 1. Streifen 30000 (Absturzfall) */
    memset(X, 0xCD, xb);
    e = rq_exp_fill(X, P, W383_ST, 6u, 30000u, cap, W383_VBMAX);
    n++; if (e != 65535u || !w383_guard(X, cap)) { fail++; printf("  RQEXP Streifen: e=%u Waechter=%d\n", e, w383_guard(X, cap)); }
    n++; for (t = 0; t < e / 3u; t += 997u) { if (w383_src(X, 3u * t) != t || w383_src(X, 3u * t + 1u) != t + 1u || w383_src(X, 3u * t + 2u) != t + 2u) { fail++; break; } }
    /* 2. Facher 30000 */
    memset(X, 0xCD, xb);
    e = rq_exp_fill(X, P, W383_ST, 7u, 30000u, cap, W383_VBMAX);
    n++; if (e != 65535u || !w383_guard(X, cap) || w383_src(X, 3u * 20000u) != 0u || w383_src(X, 3u * 20000u + 2u) != 20002u) { fail++; }
    /* 3. Viereckliste 60000 und 4. Viereckstreifen 30000 (je 90000 ungekappt) */
    memset(X, 0xCD, xb);
    e = rq_exp_fill(X, P, W383_ST, 8u, 60000u, cap, W383_VBMAX);
    n++; if (e != 65532u || !w383_guard(X, cap) || w383_src(X, 6u * 10921u + 5u) != 4u * 10921u + 3u) { fail++; }
    memset(X, 0xCD, xb);
    e = rq_exp_fill(X, P, W383_ST, 9u, 30000u, cap, W383_VBMAX);
    n++; if (e != 65532u || !w383_guard(X, cap) || w383_src(X, 6u * 10921u + 5u) != 2u * 10921u + 3u) { fail++; }
    /* 5. Liste 70000 > Platz */
    memset(X, 0xCD, xb);
    e = rq_exp_fill(X, P, W383_ST, 5u, 70000u, cap, W383_VBMAX);
    n++; if (e != cap || !w383_guard(X, cap) || w383_src(X, cap - 1u) != cap - 1u) { fail++; }
    /* 6. Linienschleife: voll ohne Schluss, klein mit Schluss */
    memset(X, 0xCD, xb);
    e = rq_exp_fill(X, P, W383_ST, 3u, W383_VBMAX, cap, W383_VBMAX);
    n++; if (e != cap || !w383_guard(X, cap)) { fail++; }
    e = rq_exp_fill(X, P, W383_ST, 3u, 10u, cap, W383_VBMAX);
    n++; if (e != 11u || w383_src(X, 10u) != 0u || w383_src(X, 9u) != 9u) { fail++; }
    /* 7. ohne Kappung wie bisher (Platz = exakte Zahl): Streifen 10 -> 24, Waechter direkt dahinter */
    memset(X, 0xCD, xb);
    e = rq_exp_fill(X, P, W383_ST, 6u, 10u, 24u, W383_VBMAX);
    n++; if (e != 24u || !w383_guard(X, 24u) || w383_src(X, 23u) != 9u || w383_src(X, 21u) != 7u) { fail++; }
    /* 8. stride 0 (Programm ohne v-Register): nichts geschrieben */
    memset(X, 0xCD, xb);
    e = rq_exp_fill(X, P, 0u, 6u, 30000u, cap, W383_VBMAX);
    n++; if (e != 65535u || X[0] != 0xCDu) { fail++; }
    printf("RQEXP (W383): %d Faelle (Strom-2-Expansion gekappt auf reservierten Platz, Waechter, Reihenfolge): %d Fehler\n", n, fail);
    g_fail += fail;
    free(X);
    free(P);
}

/* ---------- W383 LOC-GH-DATA (#60): nie ladbare Texturen fressen nicht das Upload-Budget ----------
 * Modell von sb_tex_get/tex_upload mit der echten Zulassung (tex_budget_admit): 17 Bump-Eintraege (Format nicht
 * ladbar, je 180 Draws im Bild, Gelaende vor dem Cockpit; Tester: n=180 je Eintrag und Bild) und 15 Cockpit-
 * Eintraege, deren Inhalt zu Beginn von Runde 2 neu ist (Refresh je 16 Gets, je 4 Draws im Bild). Start mit
 * gedrosseltem Missionsbeginn (alle Bump-Eintraege "an der Drossel gescheitert", W307 thr). */
typedef struct { int fmt_ok, thr, fresh; unsigned gets; } w383_te_t;
static void w383_tex_get(w383_te_t *e, int fmt_first, unsigned *count, unsigned *attempts)
{
    unsigned pf = 0;
    int attempt;
    if (!e->fmt_ok) { attempt = e->thr || ((++e->gets & 15u) == 0u); } /* ohne SRV: W307-Retry bzw. 16. Get */
    else { attempt = !e->fresh && ((++e->gets & 15u) == 0u); }       /* Refresh-Takt (Hash neu) */
    if (!attempt) { return; }
    (*attempts)++;
    if (tex_budget_admit(e->fmt_ok, fmt_first, count, 12u, 0, &pf)) { e->fresh = 1; }
    if (!e->fmt_ok || !e->fresh) { e->thr = (pf == 2u); }
}
static unsigned w383_sim(int fmt_first, unsigned frames, unsigned *bump_slots)
{
    w383_te_t t[32];
    unsigned f, k, d, count, att, done_at = 0, used = 0;
    for (k = 0; k < 32u; k++) { t[k].fmt_ok = k >= 17u; t[k].thr = k < 17u; t[k].fresh = 0; t[k].gets = k * 5u; }
    for (f = 1; f <= frames; f++) {
        unsigned c0;
        count = 0; att = 0;
        for (d = 0; d < 180u; d++) { for (k = 0; k < 17u; k++) { w383_tex_get(&t[k], fmt_first, &count, &att); } }
        c0 = count; used += c0;
        for (d = 0; d < 4u; d++) { for (k = 17u; k < 32u; k++) { w383_tex_get(&t[k], fmt_first, &count, &att); } }
        if (!done_at) {
            unsigned ok = 0;
            for (k = 17u; k < 32u; k++) { ok += (unsigned)t[k].fresh; }
            if (ok == 15u) { done_at = f; }
        }
    }
    *bump_slots = used;
    return done_at;
}
static void test_texbudget(void)
{
    int fail = 0, n = 0;
    unsigned pf = 0, c = 0, slots_new = 0, slots_old = 0, fnew, fold;
    /* Zulassung einzeln */
    n++; if (tex_budget_admit(0, 1, &c, 12u, 0, &pf) || pf != 4u || c != 0u) { fail++; }   /* neu: kein Platz */
    n++; if (tex_budget_admit(0, 0, &c, 12u, 0, &pf) || pf != 4u || c != 1u) { fail++; }   /* alt: Platz belegt */
    c = 12u;
    n++; if (tex_budget_admit(1, 1, &c, 12u, 0, &pf) || pf != 2u || c != 12u) { fail++; }  /* voll: Drossel */
    n++; if (!tex_budget_admit(1, 1, &c, 12u, 1, &pf) || pf != 0u || c != 13u) { fail++; } /* Pause: frei */
    c = 0;
    n++; if (!tex_budget_admit(1, 0, &c, 12u, 0, &pf) || pf != 0u || c != 1u) { fail++; }  /* ladbar: wie alt */
    /* Modell Runde 2 */
    fnew = w383_sim(1, 600u, &slots_new);
    fold = w383_sim(0, 600u, &slots_old);
    n++; if (!fnew || fnew > 10u) { fail++; }        /* neu: Cockpit nach wenigen Bildern frisch */
    n++; if (slots_new != 0u) { fail++; }            /* neu: Bump-Eintraege belegen keinen Platz */
    n++; if (fold != 0u || slots_old < 600u * 12u) { fail++; } /* Gegenprobe alt: Budget jedes Bild weg, Cockpit nie */
    printf("TEXBUDGET (W383): %d Faelle (Drossel-Zulassung, Modell Runde 2: Cockpit frisch nach %u Bildern, alt %s, "
           "Bump-Plaetze neu %u / alt %u in 600 Bildern): %d Fehler\n", n, fnew, fold ? "frisch" : "nie", slots_new,
           slots_old, fail);
    g_fail += fail;
}

/* ---------- W377 LOC-MENU-FPS: Wiederholbild-Takt der LoC-Menues, Textebenen-Ring ---------- */
/* Simuliert 2 s Menue mit 30-Hz-Spiel-Presents (Zeit in us) und dem Takt-Thread; zaehlt Presents je Spielbild,
 * den kleinsten Abstand eines Wiederholbilds vor dem naechsten Spiel-Present und den groessten Abstand. */
static void lm_sim(int rate, int fps_limit, long long game_per, long long late_every, long long late_us, int gpu_busy_us,
                   int *rep, double *min_gap_before_game, double *max_gap)
{
    long long dt = 1000000 / lm_rate(rate, fps_limit), t, next_game = 0, last = 0, dl = 0, prev_pres = 0;
    long long ev[2] = { 0, 0 }; /* Fertigzeit der letzten beiden Presents (Ring wie render_locmenu.c) */
    int evk = 0, ng = 0;
    lm_clock_t c;
    memset(&c, 0, sizeof c);
    *rep = 0; *min_gap_before_game = 1e9; *max_gap = 0;
    for (t = 1000; t < 2001000; t += 50) { /* 50-us-Raster */
        if (t >= next_game) { /* Spiel-Present (nie verzoegert) */
            if (ng >= 3 && prev_pres && (double)(t - prev_pres) > *max_gap) { *max_gap = (double)(t - prev_pres); } /* ab Spielbild 3 (Periode bekannt) */
            if (ng >= 3 && last && last != c.game && (double)(t - last) < *min_gap_before_game) { *min_gap_before_game = (double)(t - last); }
            lm_clock_game(&c, t, dt, 10000, 125000);
            last = prev_pres = t; ev[evk] = t + gpu_busy_us; evk ^= 1; ng++;
            next_game = t + game_per + ((late_every && ng % late_every == 0) ? late_us : 0);
            dl = 0;
            continue;
        }
        if (t >= dl) {
            int a = lm_clock_decide(&c, t, dt, t >= ev[evk], &dl); /* vorletztes Present fertig? */
            if (a == LM_REPEAT) {
                if (ng >= 3 && prev_pres && (double)(t - prev_pres) > *max_gap) { *max_gap = (double)(t - prev_pres); }
                last = prev_pres = t; ev[evk] = t + gpu_busy_us; evk ^= 1; (*rep)++;
                lm_clock_done(&c, t);
            }
        }
    }
}

static void test_locmenu(void)
{
    int fail = 0, n = 0, rep;
    double mg, mx;
    /* Bildrate / Menue-Limit */
    n++; if (lm_rate(120, 120) != 120 || lm_rate(144, 120) != 120 || lm_rate(144, 0) != 144 || lm_rate(0, 0) != 60 ||
             lm_rate(120, 60) != 60) { fail++; }
    /* 30-Hz-Menue bei 120: 3 Wiederholbilder je Spielbild (~90/s), keins in der halben Periode vor dem Spiel-Present */
    lm_sim(120, 0, 33333, 0, 0, 500, &rep, &mg, &mx);
    n++; if (rep < 170 || rep + 60 > 242 || mg < 4100 || mx > 9000) { fail++; printf("LOCMENU 120: rep=%d gap_vor_spiel=%.0f max=%.0f\n", rep, mg, mx); }
    /* 144 Hz: im Mittel 3,8 je Spielbild, zusammen hoechstens 144/s */
    lm_sim(144, 0, 33333, 0, 0, 500, &rep, &mg, &mx);
    n++; if (rep < 215 || rep + 60 > 290 || mg < 3400 || mx > 9000) { fail++; printf("LOCMENU 144: rep=%d gap_vor_spiel=%.0f max=%.0f\n", rep, mg, mx); }
    /* Menue-Limit 60: 1 je Spielbild */
    lm_sim(144, 60, 33333, 0, 0, 500, &rep, &mg, &mx);
    n++; if (rep < 55 || rep + 60 > 122 || mx > 17500) { fail++; printf("LOCMENU Limit 60: rep=%d max=%.0f\n", rep, mx); }
    /* Bildrate <= Spieltakt: keine Wiederholbilder */
    lm_sim(30, 0, 33333, 0, 0, 500, &rep, &mg, &mx);
    n++; if (rep != 0) { fail++; printf("LOCMENU 30: rep=%d\n", rep); }
    /* jedes 5. Spielbild 40 ms zu spaet: Wiederholbilder laufen weiter (kein Loch > 2 Bildperioden) */
    lm_sim(120, 0, 33333, 5, 40000, 500, &rep, &mg, &mx);
    n++; if (mx > 16700 || rep < 180) { fail++; printf("LOCMENU spaet: rep=%d max=%.0f\n", rep, mx); }
    /* GPU langsam (je Present 20 ms): hoechstens ein Present in Arbeit -> deutlich weniger Wiederholbilder */
    lm_sim(120, 0, 33333, 0, 0, 20000, &rep, &mg, &mx);
    n++; if (rep > 130) { fail++; printf("LOCMENU GPU langsam: rep=%d\n", rep); }
    /* Hash: ganzer Inhalt, jedes Bit an jeder Stelle zaehlt, Vertauschen zaehlt, nie 0 */
    {
        static unsigned long long buf[640 * 480 / 2];
        unsigned long long h0, h1, h2, h3;
        unsigned pos, bad = 0;
        memset(buf, 0, sizeof buf);
        h0 = lm_hash64(buf, 640 * 480 / 4);
        for (pos = 0; pos < 640u * 480u / 2u; pos += 997u) {
            unsigned bit = (pos * 7u) & 63u;
            buf[pos] ^= 1ull << bit;
            if (lm_hash64(buf, 640 * 480 / 4) == h0) { bad++; }
            buf[pos] ^= 1ull << bit;
        }
        buf[10] = 0x1111111111111111ull; buf[11] = 0x2222222222222222ull;
        h1 = lm_hash64(buf, 640 * 480 / 4);
        buf[10] = 0x2222222222222222ull; buf[11] = 0x1111111111111111ull;
        h2 = lm_hash64(buf, 640 * 480 / 4);
        h3 = lm_hash64(buf, 640 * 480 / 4);
        /* verschobener Text: dasselbe Muster an anderer Stelle (Vielfache von 16/64 Byte, eine Bildzeile = 2560 Byte)
         * und zwei vertauschte Muster muessen andere Hashes ergeben (W377: Summe ohne Positionsschluessel war
         * vertauschungsinvariant -> falscher Textebenen-Zustand in der Lobby) */
        {
            static const unsigned offs[] = { 0u, 16u, 64u, 256u, 2560u, 2576u, 25600u, 640u * 4u * 100u, 1228800u - 128u };
            unsigned long long hs[9];
            unsigned a, c, w;
            unsigned char *bb = (unsigned char *)buf;
            for (a = 0; a < 9; a++) {
                memset(buf, 0, sizeof buf);
                for (w = 0; w < 64u; w++) { bb[offs[a] + w] = (unsigned char)(w * 37u + 11u); }
                hs[a] = lm_hash64(buf, 640 * 480 / 4);
                for (c = 0; c < a; c++) { if (hs[c] == hs[a]) { bad++; } }
            }
            memset(buf, 0, sizeof buf);
            for (w = 0; w < 64u; w++) { bb[2560u + w] = (unsigned char)(w + 1u); bb[25600u + w] = (unsigned char)(200u - w); }
            h0 = lm_hash64(buf, 640 * 480 / 4);
            memset(buf, 0, sizeof buf);
            for (w = 0; w < 64u; w++) { bb[25600u + w] = (unsigned char)(w + 1u); bb[2560u + w] = (unsigned char)(200u - w); }
            if (lm_hash64(buf, 640 * 480 / 4) == h0) { bad++; }
            memset(buf, 0, sizeof buf);
            h0 = lm_hash64(buf, 640 * 480 / 4);
        }
        n++; if (!h0 || !h1 || h1 == h2 || h2 != h3 || bad) { fail++; printf("LOCMENU Hash: bad=%u\n", bad); }
    }
    /* Ring: Treffer nach Kopf + Groesse + Hash + Device, Referenzen, Verdraengen */
    {
        lm_txr_t r[2];
        unsigned tick = 0;
        D3D11_TEXTURE2D_DESC td;
        ID3D11Texture2D *tx[3] = { NULL, NULL, NULL };
        ID3D11ShaderResourceView *sv[3] = { NULL, NULL, NULL };
        int k, ok = 1;
        memset(r, 0, sizeof r);
        memset(&td, 0, sizeof td);
        td.Width = td.Height = 4; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        for (k = 0; k < 3 && ok; k++) {
            ok = SUCCEEDED(ID3D11Device_CreateTexture2D(g_d, &td, NULL, &tx[k])) &&
                 SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_d, (ID3D11Resource *)tx[k], NULL, &sv[k]));
        }
        if (!ok) { printf("LOCMENU: Anlegen fehlgeschlagen\n"); g_fail++; return; }
        lm_txr_put(r, 2, &tick, 0x7264E4u, 640, 480, 11ull, 0u, g_d, sv[0]);
        lm_txr_put(r, 2, &tick, 0x7264E4u, 640, 480, 22ull, 0u, g_d, sv[1]);
        lm_txr_put(r, 2, &tick, 0x7264E4u, 640, 480, 22ull, 0u, g_d, sv[1]); /* doppelt: keine zweite Referenz */
        n++; if (lm_txr_find(r, 2, &tick, 0x7264E4u, 640, 480, 11ull, g_d) < 0 ||
                 lm_txr_find(r, 2, &tick, 0x7264E4u, 640, 480, 33ull, g_d) >= 0 ||
                 lm_txr_find(r, 2, &tick, 0x667D00Cu, 640, 480, 11ull, g_d) >= 0 ||
                 lm_txr_find(r, 2, &tick, 0x7264E4u, 512, 480, 11ull, g_d) >= 0 ||
                 lm_txr_find(r, 2, &tick, 0x7264E4u, 640, 480, 11ull, NULL) >= 0) { fail++; }
        /* 11 zuletzt benutzt -> 22 wird verdraengt */
        lm_txr_put(r, 2, &tick, 0x7264E4u, 640, 480, 33ull, 0u, g_d, sv[2]);
        n++; if (lm_txr_find(r, 2, &tick, 0x7264E4u, 640, 480, 22ull, g_d) >= 0 ||
                 lm_txr_find(r, 2, &tick, 0x7264E4u, 640, 480, 11ull, g_d) < 0 ||
                 lm_txr_find(r, 2, &tick, 0x7264E4u, 640, 480, 33ull, g_d) < 0) { fail++; }
        /* Referenzen: sv[1] nur noch eigene (1), sv[0]/sv[2] eigene + Ring (2) */
        {
            ULONG c0, c1, c2;
            ID3D11ShaderResourceView_AddRef(sv[0]); c0 = ID3D11ShaderResourceView_Release(sv[0]);
            ID3D11ShaderResourceView_AddRef(sv[1]); c1 = ID3D11ShaderResourceView_Release(sv[1]);
            ID3D11ShaderResourceView_AddRef(sv[2]); c2 = ID3D11ShaderResourceView_Release(sv[2]);
            n++; if (c0 != 2u || c1 != 1u || c2 != 2u) { fail++; printf("LOCMENU Ring-Referenzen %lu/%lu/%lu\n", c0, c1, c2); }
        }
        for (k = 0; k < 2; k++) { if (r[k].srv) { ID3D11ShaderResourceView_Release(r[k].srv); } }
        for (k = 0; k < 3; k++) { ID3D11ShaderResourceView_Release(sv[k]); ID3D11Texture2D_Release(tx[k]); }
    }
    printf("LOCMENU (W377): %d Faelle (Bildrate/Menue-Limit, Wiederholbild-Takt 120/144/60/30 Hz, spaete Spielbilder, "
           "langsame GPU, Inhalts-Hash, Textebenen-Ring): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W579 SB-ATMOS: Stage-Dateien fuer stage_dir erkennen (sb_stage_name.h) ---------- */
static void test_stagename(void)
{
    static const struct { const char *drel; int kind; const char *fn; } t[] = {
        { "media\\stgdata\\stgdat05.stg", 1, "stgdat05.stg" },
        { "Media\\StgData\\STGDAT23.STG", 1, "STGDAT23.STG" },
        { "media/StgData/std2_05.stg", 2, "std2_05.stg" },
        { "media\\StgData\\std05.stg", 2, "std05.stg" },
        { "StgData\\STGDAT00.STG", 1, "STGDAT00.STG" },
        { "media\\bin\\stgdat05.stg", 0, "" },          /* falscher Ordner */
        { "media\\stgdatax\\stgdat05.stg", 0, "" },     /* Ordnername nur Praefix */
        { "media\\stgdata\\tex05.bin", 0, "" },
        { "media\\stgdata\\stgdat05.stg.bak", 0, "" },
        { "media\\stgdata\\", 0, "" },
        { "stgdat05.stg", 0, "" },                     /* ohne Ordner */
        { "media\\stgdata\\st-dat05.stg", 0, "" },      /* Zeichen ausserhalb [A-Za-z0-9_.] */
        { "media\\stgdata\\stgdat05..stg\\x", 0, "" },
    };
    int fail = 0, k;
    for (k = 0; k < (int)(sizeof t / sizeof t[0]); k++) {
        char fn[40];
        int kind = -1, r = sb_stage_name_ok(t[k].drel, fn, sizeof fn, &kind);
        if (r != (t[k].kind != 0) || kind != t[k].kind || (r && strcmp(fn, t[k].fn) != 0)) {
            printf("STAGENAME FAIL '%s': r=%d kind=%d fn='%s'\n", t[k].drel, r, kind, r ? fn : "");
            fail++;
        }
    }
    {
        char sm[8];
        int kind = 0;
        if (sb_stage_name_ok("media\\stgdata\\stgdat05.stg", sm, sizeof sm, &kind)) { fail++; } /* Puffer zu klein */
        if (sb_stage_name_ok(NULL, sm, sizeof sm, &kind)) { fail++; }
    }
    printf("STAGENAME (W579, stage_dir-Erkennung): %d Faelle, %d Fehler\n", (int)(sizeof t / sizeof t[0]) + 2, fail);
    g_fail += fail;
}

/* ---------- W642 RAIN-DROPS: Selbst-Sampling-Kopie mit Nachkopie der Rechtecke (render_scopy_rule.h) ----------
 * Nachbau eines LoC-Bildes (BERICHT_M2 "W642") auf einem 64x64-RT mit Inhalts-Version je Pixel: Welt ins RT,
 * Wasserflecken der Waschanlage (FUN_000282E0: 9 Lagen x 4 Flecken, Lage fuer Lage, jede Lage liest das RT unter
 * sich), 6 Regentropfen (FUN_00027570), Monitor-Pass (Vollbild, liest alles), danach HUD (fremder Draw).
 * Pruefung: jeder Leser sieht in seinem Abtastbereich genau den aktuellen RT-Inhalt (wie die Xbox), und die Zahl der
 * Kopien bleibt klein (Nachkopie je Lage statt je Draw). Mit der alten Regel (seq = 0) sieht der Monitor-Pass den
 * Stand von vor allen Linsen - das Fehlerbild aus #181. */
#define SCQ_N 64
typedef struct { unsigned rt[SCQ_N][SCQ_N], cp[SCQ_N][SCQ_N], wgen, cgen, ver, nfull, npart; int have; scopy_box_t dbox; } scq_rt_t;
static void scq_copy(scq_rt_t *r, const scopy_box_t *b)
{
    int x, y;
    for (y = b->y0; y < b->y1; y++) { for (x = b->x0; x < b->x1; x++) { r->cp[y][x] = r->rt[y][x]; } }
}
/* Leser mit Abtastbereich reg: 1 = sieht im Bereich den aktuellen RT-Inhalt */
static int scq_read(scq_rt_t *r, const scopy_box_t *reg)
{
    int x, y, act = scopy_read_action(r->wgen, r->cgen, r->have, &r->dbox, reg);
    if (act == SCOPY_FULL) {
        scopy_box_t all = { 0, 0, SCQ_N, SCQ_N };
        scq_copy(r, &all); r->have = 1; scopy_did_copy(r->wgen, &r->cgen, &r->dbox); r->nfull++;
    } else if (act == SCOPY_PART) {
        scq_copy(r, &r->dbox); scopy_box_clear(&r->dbox); r->npart++;
    }
    for (y = reg->y0; y < reg->y1; y++) { for (x = reg->x0; x < reg->x1; x++) { if (r->cp[y][x] != r->rt[y][x]) { return 0; } } }
    return 1;
}
static void scq_write(scq_rt_t *r, const scopy_box_t *b, int selfread, int seq)
{
    int x, y;
    r->ver++;
    for (y = b->y0; y < b->y1; y++) { for (x = b->x0; x < b->x1; x++) { r->rt[y][x] = r->ver; } }
    scopy_on_write(&r->wgen, &r->dbox, selfread, b, SCQ_N, SCQ_N, seq);
}
/* ein Bild; Rueckgabe: Zahl der Leser, die einen veralteten Stand sahen; *pass_ok = Monitor-Pass sah alles */
static int scq_frame(scq_rt_t *r, int seq, int *pass_ok)
{
    static const int fx[4] = { 6, 40, 10, 42 }, fy[4] = { 6, 8, 38, 40 }; /* Flecken bis 20 Pixel, im RT */
    scopy_box_t all = { 0, 0, SCQ_N, SCQ_N };
    int bad = 0, l, k;
    scq_write(r, &all, 0, seq); /* Welt */
    for (l = 0; l < 9; l++) {
        for (k = 0; k < 4; k++) { /* Fleck k, Lage l: Radius 10 - l, liest seine Umgebung */
            scopy_box_t f = { fx[k], fy[k], fx[k] + 20 - 2 * l, fy[k] + 20 - 2 * l };
            bad += !scq_read(r, &f);
            scq_write(r, &f, 1, seq);
        }
    }
    for (k = 0; k < 6; k++) { /* Regentropfen */
        scopy_box_t d = { 4 + 9 * k, 30, 9 + 9 * k, 35 };
        bad += !scq_read(r, &d);
        scq_write(r, &d, 1, seq);
    }
    *pass_ok = scq_read(r, &all); /* Monitor-Pass */
    scq_write(r, &all, 1, seq);
    scq_write(r, &all, 0, seq); /* HUD */
    return bad;
}
static void test_selfcopyseq(void)
{
    static scq_rt_t r;
    int fail = 0, pass = 0, bad;
    memset(&r, 0, sizeof r);
    bad = scq_frame(&r, 1, &pass);
    if (bad) { printf("SELFCOPYSEQ FAIL %d Linsen-Leser sahen einen veralteten Stand\n", bad); fail++; }
    if (!pass) { printf("SELFCOPYSEQ FAIL Monitor-Pass sieht die Linsen nicht\n"); fail++; }
    if (r.nfull != 1u) { printf("SELFCOPYSEQ FAIL %u volle Kopien je Bild statt 1\n", r.nfull); fail++; }
    if (r.npart < 9u || r.npart > 24u) { printf("SELFCOPYSEQ FAIL %u Nachkopien je Bild (erwartet 1..2 je Lage, 9..24)\n", r.npart); fail++; }
    bad = scq_frame(&r, 1, &pass); /* zweites Bild: Welt veraltet die Kopie */
    if (bad || !pass || r.nfull != 2u) { printf("SELFCOPYSEQ FAIL zweites Bild (veraltet %d, Pass %d, voll %u)\n", bad, pass, r.nfull); fail++; }
    memset(&r, 0, sizeof r); /* alte Regel: Fehlerbild #181 nachgebildet */
    bad = scq_frame(&r, 0, &pass);
    if (pass || !bad || r.npart) { printf("SELFCOPYSEQ FAIL alte Regel nicht nachgebildet (Pass %d, veraltet %d)\n", pass, bad); fail++; }
    { /* Leser ohne Ueberschneidung mit dem gesammelten Rechteck: keine Nachkopie */
        scopy_box_t d = { 0, 0, 8, 8 }, q = { 20, 20, 30, 30 };
        scopy_box_t dirty = { 0, 0, 0, 0 };
        unsigned w = 0;
        scopy_on_write(&w, &dirty, 1, &d, SCQ_N, SCQ_N, 1);
        if (scopy_read_action(w, 1u, 1, &dirty, &q) != SCOPY_REUSE || scopy_read_action(w, 1u, 1, &dirty, NULL) != SCOPY_PART) {
            printf("SELFCOPYSEQ FAIL Bereichspruefung\n"); fail++;
        }
    }
    printf("SELFCOPYSEQ (W642, Regentropfen/Waschanlage: Kopie-Leser sehen vorige Linsen): 7 Pruefungen, %d Fehler\n", fail);
    g_fail += fail;
}

/* ---------- W595 VIEW-DIST: Sichtweite, Nebel-Ende, Himmelskuppel-Schnitt, Sonne (sb_view_calc.h) ---------- */
static int vc_near(float a, float b, float eps) { float d = a - b; return d < eps && d > -eps; }
static void test_viewcalc(void)
{
    sbv_view_t b = { 230.0f, 184.0f, 52.0f, 40.0f, 460.0f, 40.0f, 460.0f }, o;
    float az = 0.0f, el = 0.0f, s;
    int fail = 0, n = 0;
    /* Original: unveraendert (bitgleich) */
    sbv_targets(100, 0, &b, &o);
    n++; if (memcmp(&o, &b, sizeof o) != 0) { printf("VIEWCALC FAIL 100 %% nicht unveraendert\n"); fail++; }
    /* 113 %: Fernebene 259,9, FRONT VIEW 207,9, Zellen ceil((259,9+30)/5) = 58, Nebel x1,13 */
    sbv_targets(113, 0, &b, &o);
    n++; if (!vc_near(o.far_main, 259.9f, 0.01f) || !vc_near(o.far_sub, 207.92f, 0.01f) || o.cell != 58.0f) { printf("VIEWCALC FAIL 113 far %.2f/%.2f cell %.0f\n", o.far_main, o.far_sub, o.cell); fail++; }
    n++; if (!vc_near(o.fs, 45.2f, 0.01f) || !vc_near(o.fe, 519.8f, 0.01f) || !vc_near(o.fes, 519.8f, 0.01f)) { printf("VIEWCALC FAIL 113 Nebel %.1f/%.1f\n", o.fs, o.fe); fail++; }
    /* 130 %: Zellen auf 63 gekappt (Karte 128x128) */
    sbv_targets(130, 0, &b, &o);
    n++; if (!vc_near(o.far_main, 299.0f, 0.01f) || o.cell != 63.0f) { printf("VIEWCALC FAIL 130 far %.2f cell %.0f\n", o.far_main, o.cell); fail++; }
    /* Nebel fest 100 %: Ende = Fernebene, Start im Verhaeltnis der Datei (40/460) */
    sbv_targets(130, 100, &b, &o);
    n++; if (!vc_near(o.fe, 299.0f, 0.01f) || !vc_near(o.fs, 40.0f * 299.0f / 460.0f, 0.01f) || !vc_near(o.fes, 239.2f, 0.01f)) { printf("VIEWCALC FAIL Nebel fest %.1f/%.1f sub %.1f\n", o.fs, o.fe, o.fes); fail++; }
    /* Nebel fest bei 100 % Sichtweite: Fernebene bleibt, nur Nebel */
    sbv_targets(100, 60, &b, &o);
    n++; if (o.far_main != 230.0f || o.cell != 52.0f || !vc_near(o.fe, 138.0f, 0.01f)) { printf("VIEWCALC FAIL Nebel 60 %% far %.1f fe %.1f\n", o.far_main, o.fe); fail++; }
    /* negativer Nebel-Start (LoC-artig) bleibt im Verhaeltnis */
    { sbv_view_t c = b; c.fs = -70.0f; c.fe = 401.0f; sbv_targets(113, 0, &c, &o);
      n++; if (!vc_near(o.fs, -79.1f, 0.01f)) { printf("VIEWCALC FAIL neg. Start %.2f\n", o.fs); fail++; } }
    /* Klemmen */
    n++; if (sbv_clamp_pct(90, SBV_MAX_SB) != 100 || sbv_clamp_pct(500, SBV_MAX_SB) != SBV_MAX_SB || sbv_clamp_pct(140, SBV_MAX_LOC) != 140) { fail++; }
    n++; if (sbv_clamp_fog(-5) != 0 || sbv_clamp_fog(10) != 30 || sbv_clamp_fog(250) != 200 || sbv_clamp_fog(80) != 80) { printf("VIEWCALC FAIL Nebel-Klemme\n"); fail++; }
    /* Himmelskuppel: z/w der neuen Projektion x s = 1 genau an der Original-Fernebene */
    s = sbv_zclip_scale(230.0f, 299.0f);
    { float A1 = 299.0f / (299.0f - SBV_NEAR), zw = A1 * (1.0f - SBV_NEAR / 230.0f) * s;
      n++; if (!vc_near(zw, 1.0f, 2e-6f) || !(s > 1.0f)) { printf("VIEWCALC FAIL zclip s=%.7f z/w=%.7f\n", s, zw); fail++; } }
    n++; if (sbv_zclip_scale(230.0f, 230.0f) != 1.0f || sbv_zclip_scale(0.0f, 300.0f) != 1.0f) { fail++; }
    /* Sonne: Versatz in Grad, Elevation mit Vorzeichen geklemmt, 0/100 unveraendert */
    sbv_sun(-2.44159f, 0.43f, 0, 100, &az, &el);
    n++; if (az != -2.44159f || el != 0.43f) { printf("VIEWCALC FAIL Sonne Original\n"); fail++; }
    sbv_sun(-2.44159f, 0.43f, 90, 50, &az, &el);
    n++; if (!vc_near(az, -2.44159f + 1.5707963f, 1e-5f) || !vc_near(el, 0.215f, 1e-5f)) { printf("VIEWCALC FAIL Sonne +90/50 %.4f/%.4f\n", az, el); fail++; }
    sbv_sun(3.0f, 1.2f, 90, 150, &az, &el);
    n++; if (!(az < 0.0f) || !vc_near(el, 1.55f, 1e-6f)) { printf("VIEWCALC FAIL Sonne Wrap/Klemme %.4f/%.4f\n", az, el); fail++; }
    sbv_sun(0.5f, -0.4f, 0, 50, &az, &el);
    n++; if (!vc_near(el, -0.2f, 1e-6f)) { printf("VIEWCALC FAIL Sonne Vorzeichen %.4f\n", el); fail++; }
    /* W614: ueber 130 % Zellen ueber 63 (Kartenversatz), 150 % = 345u -> ceil(375/5) = 75; 135 % -> 69 */
    sbv_targets(150, 0, &b, &o);
    n++; if (!vc_near(o.far_main, 345.0f, 0.01f) || !vc_near(o.far_sub, 276.0f, 0.01f) || o.cell != 75.0f) { printf("VIEWCALC FAIL 150 far %.2f cell %.0f\n", o.far_main, o.cell); fail++; }
    sbv_targets(135, 0, &b, &o);
    n++; if (o.cell != 69.0f) { printf("VIEWCALC FAIL 135 cell %.0f\n", o.cell); fail++; }
    n++; if (sbv_clamp_pct(160, SBV_MAX_SB) != 150) { printf("VIEWCALC FAIL Maximum SB\n"); fail++; }
    /* W614 Kartenversatz: Original-Faecher (52 Zellen) brauchen keinen Versatz; 75 Zellen passen in jeder Richtung,
     * auch mit FRONT VIEW entgegen der Hauptkamera; ohne Versatz ragt der Fach ueber die Karte. */
    {
        sbv_fans_t f = { 0.0f, 0.0f, 0.5235988f, 0.5235988f, 0.5235988f, 52.0f, 40.0f, 30.0f, 10.0f };
        int dx = 9, dy = 9, k, okall = 1, worst = 0;
        double bb[4];
        n++; if (!sbv_map_shift(&f, &dx, &dy, bb) || bb[3] > 116.01 || bb[1] - bb[0] > 104.01) { printf("VIEWCALC FAIL Faecher Original bb %.1f..%.1f/%.1f..%.1f\n", bb[0], bb[1], bb[2], bb[3]); fail++; }
        f.r_main = 75.0f;
        for (k = 0; k < 72; k++) {
            int j;
            for (j = 0; j < 4; j++) {
                f.yaw = (float)k * 0.0872665f;
                f.yaw_sub = f.yaw + (float)j * 1.5707963f;
                if (!sbv_map_shift(&f, &dx, &dy, bb)) { okall = 0; }
                if (abs(dx) + abs(dy) > worst) { worst = abs(dx) + abs(dy); }
            }
        }
        n++; if (!okall || worst < 20) { printf("VIEWCALC FAIL Versatz 75 Zellen passt=%d groesster=%d\n", okall, worst); fail++; }
        /* Blick nach +y (yaw 0): Bogen bis 64 + 75 = 139 > 126 -> Versatz in +y, x bleibt mittig */
        f.yaw = 0.0f; f.yaw_sub = 0.0f;
        sbv_map_shift(&f, &dx, &dy, bb);
        n++; if (!(dy > 10) || dx != 0 || bb[3] - dy > SBV_MAP_HI || bb[2] - dy < SBV_MAP_LO) { printf("VIEWCALC FAIL Versatz yaw0 %d/%d\n", dx, dy); fail++; }
    }
    printf("VIEWCALC (W595/W614, Sichtweite/Nebel/Himmel/Sonne/Kartenversatz): %d Faelle, %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W416 LOC-ESC-MENU: ESC-Zeilen ohne Wirkung in LoC (sb_ovl_loclock.h) ----------
 * LoC-Profil -> gesperrt mit Grund (gleiche Gruende wie Launcher kLocLock), SB-Profil -> nichts gesperrt. */
/* W626 GFX-SIMPLE: Tabellen sb_gfxpreset.h - drei Presets + Vivid-Bit in beiden Spielen. Migration auf Tabellenebene:
 * die Werte der alten Presets (bis W625) muessen genau einem neuen Code entsprechen (Enhanced Vivid -> Enhanced + Vivid,
 * SB-Modern -> Remastered, LoC-Modern -> Remastered + Vivid). Zusatzwerte: Original = Original-Wert aus sb_origflag.h,
 * MSAA je Spalte, alle Codes paarweise verschieden (eindeutige Erkennung). */
static int gp_full_val(int r, int c, int g)
{
    return r < SB_GP_NKEY ? sb_gp_val(r, c, g) : r < SB_GP_NKEY + SB_GP_NEXT ? sb_gp_ext_val(r - SB_GP_NKEY, c, g)
                                                                           : sb_gp_msaa(c, g);
}

/* W631 ESC-PRESET-FREEZE (shade_prewarm): der Vorab-Weg erzeugt die Quelle jedes bekannten Programms in der neuen
 * Schatten-Variante selbst und legt sie unter dem Cache-Namen (Hash der Quelle) ab - das traegt nur, wenn rqp_hlsl
 * je (Programm, shadow_hq) dieselbe Quelle liefert, beide Varianten sich unterscheiden (sonst kein Neuerzeugen
 * noetig) und die PCSS-Variante fuer jedes Spiel-PS kompiliert. */
static void test_prewarm(void)
{
    extern int g_rqp_shadow_hq;
    static char a[65536], b[65536];
    unsigned i, n = 0, nf = 0;
    int hq0 = g_rqp_shadow_hq;
    for (i = 0; i < sizeof st_ps / sizeof st_ps[0]; i++) {
        rqp_info_t info;
        ID3DBlob *bl;
        int ok1, ok2;
        g_rqp_shadow_hq = 1;
        ok1 = rqp_hlsl(st_ps[i].d, 0xF, a, sizeof a, &info);
        ok2 = rqp_hlsl(st_ps[i].d, 0xF, b, sizeof b, &info);
        n++; if (!ok1 || !ok2 || strcmp(a, b) != 0) { printf("PREWARM FAIL ps=0x%X hq=1 nicht gleich\n", st_ps[i].handle); nf++; }
        bl = ok1 ? compile(a, "ps_4_0") : NULL;
        n++; if (!bl) { printf("PREWARM FAIL ps=0x%X hq=1 kompiliert nicht\n", st_ps[i].handle); nf++; }
        else { bl->lpVtbl->Release(bl); }
        g_rqp_shadow_hq = 0;
        ok2 = rqp_hlsl(st_ps[i].d, 0xF, b, sizeof b, &info);
        n++; if (!ok2 || ((info.texmode[0] | info.texmode[1] | info.texmode[2] | info.texmode[3]) && strcmp(a, b) == 0)) {
            printf("PREWARM FAIL ps=0x%X hq=0/1 gleich\n", st_ps[i].handle); nf++;
        }
    }
    g_rqp_shadow_hq = hq0;
    printf("PREWARM (W631, Quelle je Schatten-Variante): %u Faelle, %u Fehler\n", n, nf);
    g_fail += (int)nf;
}

/* W646 MONQ-CLEAR: klare Bildroehre - (1) Regeln (render_monq_crt.h: nur Monitor-RT Haupt/FRONT VIEW -> Backbuffer,
 * Stufe 4, SB und LoC (W664), ohne VR, sfx2.x/y frei), (2) erzeugte Quelle: Spiel-PS mit 2D-Stufe 0 enthaelt rq_crt4/rq_crtm,
 * (3) GPU: Modulate AB80510 (V0*T0) mit Bit in ein 6x4-Ziel - jedes Pixel = Textur * Muster (monq_crt_gain), Mittel
 * je Kanal ueber 6x2 Pixel unveraendert, ohne Bit unveraendert; (4) Verkleinerung 4:1 (24 Texel auf 6 Pixel, Muster
 * 1,0,0,0): mit Bit Mittel des Fussabdrucks 0,25 * Muster, ohne Bit der bilineare Punkt zwischen zwei 0-Texeln = 0. */
static const char *kCrtVS = /* wie kPsVS, aber t0.x laeuft ueber die Zielbreite 0..1 (Ableitungen fuer den Fussabdruck) */
    "struct VSOUT { float4 pos : SV_Position; float4 col : COLOR0; float2 uv : TEXCOORD0;\n"
    "  float4 spec : COLOR1; float4 t0 : TEXCOORD1; float4 t1 : TEXCOORD2;\n"
    "  float4 t2 : TEXCOORD3; float4 t3 : TEXCOORD4; float fog : TEXCOORD5; };\n"
    "VSOUT main(float4 p : POSITION0) { VSOUT o; o.pos = p; o.col = float4(1, 1, 1, 1); o.spec = float4(0, 0, 0, 0);\n"
    "  o.t0 = float4(p.x * 0.5 + 0.5, 0.5, 0, 1); o.uv = o.t0.xy; o.t1 = o.t0; o.t2 = o.t0; o.t3 = o.t0; o.fog = 1.0; return o; }\n";

/* W676 MONQ-SHARP: Schalter "Sharp monitor image" (sb_monq_sharp.h). (1) Wirksame Fokus-Unschaerfe = 0 bei Schalter an
 * in jeder Stufe 0..4 und fuer jeden Reglerwert; Schalter aus = genau der bisherige Wert (Stufen 0/1 der Regler, 2..4
 * die Vorgabe 0 von sb_monq_apply) - bitgleich zum Stand vor W676. (2) Grau-Regel: nur 2..4 nehmen die Unschaerfe selbst
 * heraus. (3) Tabellen: Experimental (Gruppe Monitor, Original 0, wirkt sofort), nicht Teil der Presets (SB/LoC). */
static void test_monq_sharp(void)
{
    static const int kf[] = { 0, 10, 50, 100, 150, 200 };
    int q, f, sh, n = 0, fail = 0, i, of = 0;
    for (q = 0; q <= 4; q++) {
        for (f = 0; f < (int)(sizeof kf / sizeof kf[0]); f++) {
            for (sh = 0; sh < 2; sh++) {
                int st = sb_monq_stage_focus(q, kf[f]), eff = sb_monq_focus_eff(st, sh);
                int want = sh ? 0 : (q >= 2 ? 0 : kf[f]);
                n++;
                if (eff != want) { printf("MONQSHARP FAIL Stufe %d Regler %d Schalter %d: %d (soll %d)\n", q, kf[f], sh, eff, want); fail++; }
            }
        }
        n++;
        if (sb_monq_focus_fixed(q) != (q >= 2)) { printf("MONQSHARP FAIL Grau-Regel Stufe %d\n", q); fail++; }
    }
    for (i = 0; i < SB_OF_NKEY; i++) {
        if (strcmp(kSbOrigFlag[i].key, "monitor_sharp") != 0) { continue; }
        of++;
        n++;
        if (kSbOrigFlag[i].orig != 0 || kSbOrigFlag[i].grp != SB_OFG_MONITOR || !kSbOrigFlag[i].det || !kSbOrigFlag[i].live) {
            printf("MONQSHARP FAIL Original-Tabelle\n"); fail++;
        }
    }
    n++; if (of != 1) { printf("MONQSHARP FAIL monitor_sharp %d mal in kSbOrigFlag\n", of); fail++; }
    for (i = 0; i < SB_GP_NKEY; i++) { n++; if (strcmp(kSbGfxPreset[i].key, "monitor_sharp") == 0) { printf("MONQSHARP FAIL im Preset\n"); fail++; } }
    for (i = 0; i < (int)(sizeof kSbGpExt / sizeof kSbGpExt[0]); i++) {
        n++; if (strcmp(kSbGpExt[i].key, "monitor_sharp") == 0) { printf("MONQSHARP FAIL in Preset-Zusatzzeilen\n"); fail++; }
    }
    printf("MONQSHARP (W676, Sharp monitor image: Fokus 0 bei Schalter an in Stufen 0..4, aus = unveraendert, Grau-Regel, "
           "Experimental, kein Preset): %d Pruefungen, %d Fehler\n", n, fail);
    g_fail += fail;
}

/* W664 MONQ-CLEAR2: Zeilenregel der cfg-Schreiber (sb_cfgline.h) - erste Zeile eines Schluessels ersetzen, jede
 * weitere verwerfen, fremde/aehnliche Zeilen unveraendert. Vorher blieb die zweite monitor_quality-Zeile stehen und
 * gewann beim Lesen (letzte Zeile gilt). */
static void test_cfgline(void)
{
    static const char *const keys[] = { "monitor_quality", "world_focus" };
    static const struct { const char *line; int idx, act; } kl[] = {
        { "[render]", -1, 0 }, { "monitor_quality=4", 0, 1 }, { "monitor_glass=0", -1, 0 },
        { "  monitor_quality = 1", 0, 2 }, { "monitor_quality_x=3", -1, 0 }, { "world_focus=100", 1, 1 },
        { "# monitor_quality=2", -1, 0 }, { "monitor_quality=1", 0, 2 }, { "world_focus", -1, 0 }, { "", -1, 0 },
    };
    int done[2] = { 0, 0 }, fail = 0, n = 0, k, act;
    for (k = 0; k < (int)(sizeof kl / sizeof kl[0]); k++) {
        int i = sb_cfg_line_act(kl[k].line, keys, 2, done, &act);
        n++; if (i != kl[k].idx || act != kl[k].act) { printf("CFGLINE FAIL Zeile %d '%s': %d/%d\n", k, kl[k].line, i, act); fail++; }
    }
    n++; if (sb_cfg_line_is_key(NULL, "a") || sb_cfg_line_is_key("a=1", "") || !sb_cfg_line_is_key("\ta\t=1", "a")) {
        printf("CFGLINE FAIL Randfaelle\n"); fail++;
    }
    printf("CFGLINE (W664, cfg-Schreiber: erste Zeile ersetzen, Dubletten verwerfen): %d Pruefungen, %d Fehler\n", n, fail);
    g_fail += fail;
}

static void test_monq_crt(void)
{
    static const struct { int tgt, act, vr, srv, kind; unsigned fl; int want; } kc[] = { /* W664: beide Spiele gleich */
        { -1, 4, 0, 1, 0, 0u, 1 }, { -1, 4, 0, 1, 1, 1u, 1 }, { -1, 4, 0, 1, 0, 0x801u, 1 }, { -1, 4, 0, 1, 0, 0x2u, 1 },
        { 0, 4, 0, 1, 0, 0u, 0 }, { -1, 3, 0, 1, 0, 0u, 0 }, { -1, 1, 0, 1, 0, 0u, 0 },
        { -1, 4, 1, 1, 0, 0u, 0 }, { -1, 4, 0, 0, 0, 0u, 0 }, { -1, 4, 0, 1, 2, 0u, 0 }, { -1, 4, 0, 1, -1, 0u, 0 },
        { -1, 4, 0, 1, 0, 0x200u, 0 }, { -1, 4, 0, 1, 0, 0x10000u, 0 }, { -1, 4, 0, 1, 0, 0x20000u, 0 },
    };
    /* W664 LoC-Monitor-Komposition: loc, tgt, Slot Stufe 0, kind, Stufe 1, Stufe 3 */
    static const struct { int loc, tgt, s0, kind, srv1, srv3, want; } kl[] = {
        { 1, 3, 3, 0, 1, 1, 1 }, { 1, 5, 5, 1, 1, 1, 1 }, { 0, 3, 3, 0, 1, 1, 0 }, { 1, -1, 3, 0, 1, 1, 0 },
        { 1, 3, 4, 0, 1, 1, 0 }, { 1, 3, 3, 2, 1, 1, 0 }, { 1, 3, 3, -1, 1, 1, 0 }, { 1, 3, 3, 0, 0, 1, 0 }, { 1, 3, 3, 0, 1, 0, 0 },
        { 1, 3, -1, 0, 1, 1, 0 },
    };
    static char src[65536];
    const unsigned *d = find_ps(0xAB80510);
    rqp_info_t gpi;
    int fail = 0, n = 0, k, i, ncall = 0;
    for (k = 0; k < (int)(sizeof kc / sizeof kc[0]); k++) {
        n++;
        if (monq_crt_want(kc[k].tgt, kc[k].act, 4, kc[k].vr, kc[k].srv, kc[k].kind, kc[k].fl) != kc[k].want) {
            printf("MONQCLEAR FAIL Regel %d\n", k); fail++;
        }
    }
    for (k = 0; k < (int)(sizeof kl / sizeof kl[0]); k++) {
        n++;
        if (monq_loc_comp(kl[k].loc, kl[k].tgt, kl[k].s0, kl[k].kind, kl[k].srv1, kl[k].srv3) != kl[k].want) {
            printf("MONQCLEAR FAIL LoC-Komposition %d\n", k); fail++;
        }
    }
    n++; if (monq_grain_cap(1, 4) != 100 || monq_grain_cap(2, 4) != 50 || monq_grain_cap(3, 4) != 100 || monq_grain_cap(4, 4) != 30) {
        printf("MONQCLEAR FAIL Korn-Obergrenzen\n"); fail++;
    }
    for (i = 0; i < (int)(sizeof st_ps / sizeof st_ps[0]); i++) { /* Quelle: rq_crt4/rq_crtm nur an 2D-Stufe 0, Muster nach rq_sfx */
        rqp_info_t info;
        const char *c4, *cs, *cm;
        int t0, t3;
        if (!rqp_hlsl(st_ps[i].d, 0xF, src, sizeof src, &info)) { continue; }
        t0 = info.texmode[0] == 1u || info.texmode[0] == 2u;
        t3 = info.texmode[3] == 1u || info.texmode[3] == 2u;
        c4 = strstr(src, "T0.rgb = rq_crt4(tx0, sm0, uv0);");
        cs = strstr(src, "T0.rgb = rq_sfx(tx0");
        cm = strstr(src, "T0.rgb = rq_crtm(T0.rgb, i.pos.xy);");
        if (t0 != (c4 != NULL) || t0 != (cm != NULL) || (t0 && (!cs || !(c4 < cs && cs < cm)))) {
            printf("MONQCLEAR FAIL Quelle ps=0x%X texmode0=%u (Reihenfolge Verkleinern/Schaerfen/Muster)\n", st_ps[i].handle,
                   info.texmode[0]);
            fail++;
        }
        if (t3 != (strstr(src, "T3.rgb = rq_grain(tx3, sm3, T3.rgb);") != NULL)) { /* W664: LoC-Korn nur an 2D-Stufe 3 */
            printf("MONQCLEAR FAIL Quelle ps=0x%X texmode3=%u (Korn)\n", st_ps[i].handle, info.texmode[3]); fail++;
        }
        if (c4) { ncall++; }
    }
    n++; if (!ncall) { printf("MONQCLEAR FAIL kein Spiel-PS mit rq_crt4\n"); fail++; }
    if (d && rqp_hlsl(d, 0xF, src, sizeof src, &gpi)) { /* GPU */
        enum { W = 6, H = 4 };
        ID3DBlob *vsb = compile(kCrtVS, "vs_4_0"), *psb = compile(src, "ps_4_0");
        ID3D11VertexShader *vs = NULL;
        ID3D11PixelShader *ps = NULL;
        ID3D11InputLayout *lay = NULL;
        ID3D11Texture2D *rt = NULL, *stg = NULL, *tt = NULL;
        ID3D11RenderTargetView *rtv = NULL;
        ID3D11ShaderResourceView *srv = NULL, *nul4[4] = { NULL, NULL, NULL, NULL };
        ID3D11SamplerState *smp = NULL;
        ID3D11Buffer *bp = NULL, *vb = NULL;
        D3D11_INPUT_ELEMENT_DESC el;
        D3D11_TEXTURE2D_DESC td;
        D3D11_SAMPLER_DESC sd;
        D3D11_VIEWPORT vp;
        D3D11_SUBRESOURCE_DATA sr;
        float pcb[(8 + 8 + 3 + 4 + 1 + 4) * 4], tex[4 * W * 4];
        /* grosses Dreieck ueber das ganze Ziel (im Uhrzeigersinn auf dem Bildschirm = Vorderseite im Standard-Zustand) */
        float pos[3][4] = { { -1, -1, 0.5f, 1 }, { -1, 3, 0.5f, 1 }, { 3, -1, 0.5f, 1 } };
        UINT st = 16, off = 0;
        int pass, x, y;
        if (!vsb || !psb) {
            printf("MONQCLEAR FAIL kompiliert nicht\n"); fail++; n++;
        } else {
            ID3D11Device_CreateVertexShader(g_d, vsb->lpVtbl->GetBufferPointer(vsb), vsb->lpVtbl->GetBufferSize(vsb), NULL, &vs);
            ID3D11Device_CreatePixelShader(g_d, psb->lpVtbl->GetBufferPointer(psb), psb->lpVtbl->GetBufferSize(psb), NULL, &ps);
            memset(&el, 0, sizeof el);
            el.SemanticName = "POSITION"; el.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            ID3D11Device_CreateInputLayout(g_d, &el, 1, vsb->lpVtbl->GetBufferPointer(vsb), vsb->lpVtbl->GetBufferSize(vsb), &lay);
            memset(&td, 0, sizeof td);
            td.Width = W; td.Height = H; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET;
            ID3D11Device_CreateTexture2D(g_d, &td, NULL, &rt);
            if (rt) { ID3D11Device_CreateRenderTargetView(g_d, (ID3D11Resource *)rt, NULL, &rtv); }
            td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ID3D11Device_CreateTexture2D(g_d, &td, NULL, &stg);
            memset(&sd, 0, sizeof sd);
            sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            sd.MaxLOD = D3D11_FLOAT32_MAX;
            ID3D11Device_CreateSamplerState(g_d, &sd, &smp);
            vb = mkbuf(D3D11_BIND_VERTEX_BUFFER, pos, sizeof pos);
        }
        for (pass = 0; pass < 5 && rtv && stg && ps && vs && lay && smp && vb; pass++) {
            /* pass 0: Bit an, Textur konstant 0,5; 1: Bit aus; 2: Bit an, 4*W Texel Muster 1,0,0,0 (4:1 verkleinert);
             * 3: wie 2 ohne Bit; 4 (W664): wie 0 + Schaerfen des Welt-RTs (Bit 2, Staerke 1) - das Muster kommt nach dem
             * Schaerfen, eine flache Textur bleibt also 0,5 * Muster (sonst haette das Schaerfen das Muster verstaerkt) */
            D3D11_MAPPED_SUBRESOURCE m;
            float sum[3] = { 0, 0, 0 };
            int tw = (pass == 2 || pass == 3) ? 4 * W : 1, crt = pass == 0 || pass == 2 || pass == 4;
            union { unsigned u; float f; } fl;
            for (i = 0; i < tw * 4; i++) {
                float v = (pass == 2 || pass == 3) ? ((i / 4) % 4 == 0 ? 1.0f : 0.0f) : 0.5f;
                tex[i] = (i & 3) == 3 ? 1.0f : v;
            }
            memset(&td, 0, sizeof td);
            td.Width = (UINT)tw; td.Height = 1; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            sr.pSysMem = tex; sr.SysMemPitch = (UINT)tw * 16u; sr.SysMemSlicePitch = 0;
            tt = NULL; srv = NULL;
            ID3D11Device_CreateTexture2D(g_d, &td, &sr, &tt);
            if (tt) { ID3D11Device_CreateShaderResourceView(g_d, (ID3D11Resource *)tt, NULL, &srv); ID3D11Texture2D_Release(tt); }
            /* PS-Konstanten wie run_ps: tsc[k] = (1, 1, 1, 0) (Textur da, normierte UVs), sfx0.x Bit, sfx2.x/y Staerken */
            memset(pcb, 0, sizeof pcb);
            for (i = 0; i < 4; i++) { pcb[76 + i * 4] = 1; pcb[76 + i * 4 + 1] = 1; pcb[76 + i * 4 + 2] = 1; }
            fl.u = (crt ? MONQ_CRT_BIT : 0u) | (pass == 4 ? 2u : 0u);
            pcb[96] = fl.f;                    /* sfx0.x */
            pcb[98] = pass == 4 ? 1.0f : 0.0f; /* sfx0.z Schaerfe (W664) */
            pcb[100] = 1.0f; pcb[101] = 1.0f;  /* sfx1.x/y Kontrast/Gamma neutral */
            pcb[104] = MONQ_CRT_SCAN;          /* sfx2.x */
            pcb[105] = MONQ_CRT_MASK;          /* sfx2.y */
            pcb[108] = 1.0f;                   /* sfx3.x (Fokus 1 = neutral) */
            bp = mkbuf(D3D11_BIND_CONSTANT_BUFFER, pcb, sizeof pcb);
            {
                ID3D11SamplerState *sm4[4] = { smp, smp, smp, smp };
                ID3D11ShaderResourceView *s4[4] = { srv, srv, srv, srv };
                ID3D11DeviceContext_PSSetSamplers(g_c, 0, 4, sm4);
                ID3D11DeviceContext_PSSetShaderResources(g_c, 0, 4, s4);
            }
            ID3D11DeviceContext_IASetInputLayout(g_c, lay);
            ID3D11DeviceContext_IASetVertexBuffers(g_c, 0, 1, &vb, &st, &off);
            ID3D11DeviceContext_IASetPrimitiveTopology(g_c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ID3D11DeviceContext_VSSetShader(g_c, vs, NULL, 0);
            ID3D11DeviceContext_PSSetShader(g_c, ps, NULL, 0);
            ID3D11DeviceContext_PSSetConstantBuffers(g_c, 4, 1, &bp);
            ID3D11DeviceContext_OMSetRenderTargets(g_c, 1, &rtv, NULL);
            vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = W; vp.Height = H; vp.MinDepth = 0; vp.MaxDepth = 1;
            ID3D11DeviceContext_RSSetViewports(g_c, 1, &vp);
            ID3D11DeviceContext_RSSetState(g_c, NULL);
            ID3D11DeviceContext_OMSetBlendState(g_c, NULL, NULL, 0xFFFFFFFFu);
            ID3D11DeviceContext_OMSetDepthStencilState(g_c, NULL, 0);
            {
                float z[4] = { -9, -9, -9, -9 }; /* nicht gezeichnet = -9 */
                ID3D11DeviceContext_ClearRenderTargetView(g_c, rtv, z);
            }
            ID3D11DeviceContext_Draw(g_c, 3, 0);
            ID3D11DeviceContext_CopyResource(g_c, (ID3D11Resource *)stg, (ID3D11Resource *)rt);
            if (SUCCEEDED(ID3D11DeviceContext_Map(g_c, (ID3D11Resource *)stg, 0, D3D11_MAP_READ, 0, &m))) {
                for (y = 0; y < H; y++) {
                    const float *row = (const float *)((const char *)m.pData + (size_t)y * m.RowPitch);
                    for (x = 0; x < W; x++) {
                        int c;
                        for (c = 0; c < 3; c++) {
                            float got = row[x * 4 + c], base = (pass < 2 || pass == 4) ? 0.5f : pass == 2 ? 0.25f : 0.0f;
                            float want = crt ? base * monq_crt_gain(x, y, c, MONQ_CRT_SCAN, MONQ_CRT_MASK) : base;
                            if (y < 2) { sum[c] += got; }
                            {
                                n++;
                                if (fabsf(got - want) > ((pass < 2 || pass == 4) ? 1e-4f : 0.01f)) {
                                    printf("MONQCLEAR FAIL GPU pass %d px (%d,%d) k%d got %.4f want %.4f\n", pass, x, y, c, got, want);
                                    fail++;
                                }
                            }
                        }
                    }
                }
                ID3D11DeviceContext_Unmap(g_c, (ID3D11Resource *)stg, 0);
                for (i = 0; i < 3 && pass == 0; i++) {
                    n++;
                    if (fabsf(sum[i] / (float)(W * 2) - 0.5f) > 1e-4f) {
                        printf("MONQCLEAR FAIL Helligkeit k%d Mittel %.4f\n", i, sum[i] / (float)(W * 2)); fail++;
                    }
                }
            }
            ID3D11DeviceContext_PSSetShaderResources(g_c, 0, 4, nul4);
            if (srv) { ID3D11ShaderResourceView_Release(srv); }
            if (bp) { ID3D11Buffer_Release(bp); }
        }
        if (vsb) { vsb->lpVtbl->Release(vsb); }
        if (psb) { psb->lpVtbl->Release(psb); }
        if (vb) { ID3D11Buffer_Release(vb); }
        if (smp) { ID3D11SamplerState_Release(smp); }
        if (rtv) { ID3D11RenderTargetView_Release(rtv); }
        if (rt) { ID3D11Texture2D_Release(rt); }
        if (stg) { ID3D11Texture2D_Release(stg); }
        if (lay) { ID3D11InputLayout_Release(lay); }
        if (vs) { ID3D11VertexShader_Release(vs); }
        if (ps) { ID3D11PixelShader_Release(ps); }
    } else {
        printf("MONQCLEAR FAIL PS AB80510 fehlt\n"); fail++; n++;
    }
    printf("MONQCLEAR (W646/W664, klare Bildroehre SB+LoC: Regeln, LoC-Komposition, Quelle, GPU-Muster/Helligkeit/Schaerfen): %d Pruefungen, %d Fehler\n", n, fail);
    g_fail += fail;
}

static void test_gpsimple(void)
{
    int fail = 0, n = 0, r, q, g, i, j;
    /* alte Spalte "Enhanced Vivid" (W478/W599, bis W625; Reihenfolge = kSbGfxPreset) */
    static const int kOldVivid[SB_GP_NKEY] = { 1, 100, 110, 100, 40, 150, 100, 70, 80, 100, 0, 20, 100, 100, 100, 1, 0, 110,
                                               6, 0, 100, 105, 1, 1, 140, 0, 0, 0, 150, 0, 1, 1, 8, 100 };
    /* alte Spalte "Enhanced" (W471, bis W625) */
    static const int kOldEnh[SB_GP_NKEY] = { 1, 100, 100, 100, 40, 130, 100, 70, 80, 100, 0, 20, 100, 100, 100, 1, 0, 95,
                                             0, 0, 100, 100, 1, 1, 115, 0, 0, 0, 150, 0, 1, 1, 8, 100 };
    static const struct { const char *k; int v; } sbw[] = { /* SB-Modern (W615, Bewertung 29.11.) */
        { "world_sharpen", 0 }, { "world_focus", 100 }, { "bloom_strength", 100 }, { "ssao", 60 }, { "color_sat", 100 },
        { "color_gain", 100 }, { "world_contrast", 100 }, { "shade_shadow", 1 }, { "shadow_soft", 1 }, { "aa_mode", 0 },
        { "fx_embers", 80 }, { "fx_light", 60 }, { "fx_light_cockpit", 60 }, { "fx_interp", 1 }, { "edge_mode", 1 },
    };
    static const struct { const char *k; int v; } sbx[] = {
        { "aa_ss", 150 }, { "tex_aniso", 4 }, { "world_ao", 100 }, { "fx_glow", 100 }, { "fx_plight", 100 }, { "shadow_hq", 1 },
        { "world_detail", 0 }, { "monitor_glass", 0 }, { "fx_haze", 0 }, { "view_dist", 150 }, { "view_fog", 0 },
        { "monitor_quality", 1 },
    };
    n++; if (SB_GP_NCODE != 5 || !sb_gp_code_ok(0) || !sb_gp_code_ok(1) || !sb_gp_code_ok(2) || !sb_gp_code_ok(1 | SB_GP_V) ||
            !sb_gp_code_ok(2 | SB_GP_V) || sb_gp_code_ok(SB_GP_V) || sb_gp_code_ok(3) || sb_gp_code_ok(7) || sb_gp_code_ok(-1)) {
        printf("GPSIMPLE FAIL Codes\n"); fail++;
    }
    for (q = 0; q < SB_GP_NCODE; q++) { n++; if (!sb_gp_code_ok(kSbGpCode[q])) { printf("GPSIMPLE FAIL kSbGpCode[%d]\n", q); fail++; } }
    for (g = 0; g < 2; g++) {
        n++; if (sb_gp_msaa(0, g) != 0 || sb_gp_msaa(1, g) != 4 || sb_gp_msaa(2, g) != 4 || sb_gp_msaa(2 | SB_GP_V, g) != 4 ||
                sb_gp_msaa(SB_GP_V, g) != 0) { printf("GPSIMPLE FAIL msaa %d\n", g); fail++; }
        n++; if (sb_gp_mglow(0) != -1 || sb_gp_mglow(1) != 1 || sb_gp_mglow(2 | SB_GP_V) != 1) { printf("GPSIMPLE FAIL mglow\n"); fail++; }
    }
    for (r = 0; r < SB_GP_NKEY; r++) {
        int vv = sb_gp_vivid_val(r);
        /* Migration Enhanced Vivid -> Enhanced + Vivid, Enhanced bleibt (LoC; beide Werte bitgleich) */
        n++; if (sb_gp_val(r, 1 | SB_GP_V, 1) != kOldVivid[r]) { printf("GPSIMPLE FAIL alt Vivid %s\n", kSbGfxPreset[r].key); fail++; }
        n++; if (sb_gp_val(r, 1, 1) != kOldEnh[r]) { printf("GPSIMPLE FAIL alt Enhanced %s\n", kSbGfxPreset[r].key); fail++; }
        n++; if (sb_gp_enh_old(r, 2) != kOldVivid[r]) { printf("GPSIMPLE FAIL Rev2 %s\n", kSbGfxPreset[r].key); fail++; }
        /* LoC-Remastered = Enhanced-Basis (+ Vivid = altes LoC-Modern) */
        n++; if (sb_gp_val(r, 2, 1) != sb_gp_val(r, 1, 1) || sb_gp_val(r, 2 | SB_GP_V, 1) != kOldVivid[r]) {
            printf("GPSIMPLE FAIL LoC Remastered %s\n", kSbGfxPreset[r].key); fail++;
        }
        /* Vivid aendert nur seine sechs Zeilen und nie Original */
        for (g = 0; g < 2; g++) {
            for (q = 1; q <= 2; q++) {
                int want = vv != SB_GP_FREE ? vv : sb_gp_val(r, q, g);
                n++; if (sb_gp_val(r, q | SB_GP_V, g) != want) { printf("GPSIMPLE FAIL Vivid %s Spalte %d\n", kSbGfxPreset[r].key, q); fail++; }
            }
        }
    }
    for (q = 0; q < (int)(sizeof sbw / sizeof sbw[0]); q++) { /* Migration SB-Modern -> Remastered */
        r = sb_gp_find(sbw[q].k);
        n++; if (r < 0 || sb_gp_val(r, SB_GP_REMASTERED, 0) != sbw[q].v) { printf("GPSIMPLE FAIL SB-Remastered %s\n", sbw[q].k); fail++; }
    }
    for (q = 0; q < (int)(sizeof sbx / sizeof sbx[0]); q++) {
        r = sb_gp_ext_find(sbx[q].k);
        n++; if (r < 0 || sb_gp_ext_val(r, SB_GP_REMASTERED, 0) != sbx[q].v) { printf("GPSIMPLE FAIL SB-Zusatz %s\n", sbx[q].k); fail++; }
    }
    for (r = 0; r < SB_GP_NEXT; r++) {
        int of = sb_of_find(kSbGpExt[r].key);
        n++; if (of < 0) { printf("GPSIMPLE FAIL %s nicht in sb_origflag.h\n", kSbGpExt[r].key); fail++; continue; }
        for (g = 0; g < 2; g++) {
            for (q = 0; q < SB_GP_REMASTERED; q++) {
                int v = sb_gp_ext_val(r, q, g);
                if (v == SB_GP_FREE) { continue; }
                n++; if (v != sb_of_orig(of, g)) { printf("GPSIMPLE FAIL %s Spalte %d (%s) != Original %d\n", kSbGpExt[r].key, q, g ? "LoC" : "SB", sb_of_orig(of, g)); fail++; }
            }
        }
    }
    n++; if (sb_gp_ext_val(SB_GP_EXT_VIEW, 2 | SB_GP_V, 1) != 150 || sb_gp_ext_val(SB_GP_EXT_VIEW, 1 | SB_GP_V, 1) != 100 ||
            sb_gp_ext_val(SB_GP_EXT_AASS, 2, 1) != 100 || sb_gp_ext_val(-1, 0, 0) != SB_GP_FREE ||
            sb_gp_ext_val(0, SB_GP_V, 0) != SB_GP_FREE || sb_gp_ext_find("no_such_key") != -1 || sb_gp_find("interp_fps") != -1 ||
            sb_gp_find("hd_textures") != -1 || sb_gp_find("rt_scale") != -1 || sb_gp_find("fs_interp_match") != -1) {
        printf("GPSIMPLE FAIL Zusatz/Freie\n"); fail++;
    }
    for (g = 0; g < 2; g++) { /* eindeutige Erkennung: alle Codes paarweise verschieden */
        for (i = 0; i < SB_GP_NCODE; i++) {
            for (j = i + 1; j < SB_GP_NCODE; j++) {
                int d = 0;
                for (r = 0; r <= SB_GP_NKEY + SB_GP_NEXT; r++) {
                    int a = gp_full_val(r, kSbGpCode[i], g), b = gp_full_val(r, kSbGpCode[j], g);
                    d += a != SB_GP_FREE && b != SB_GP_FREE && a != b;
                }
                n++; if (!d) { printf("GPSIMPLE FAIL Codes %d/%d gleich (%s)\n", kSbGpCode[i], kSbGpCode[j], g ? "LoC" : "SB"); fail++; }
            }
        }
    }
    printf("GPSIMPLE (W626): %d Faelle: %d Fehler\n", n, fail);
    g_fail += fail;
}

static void test_ovlloclock(void)
{
    static const char *const lock[][2] = {
        { "monitor_fx", "ovl.ll_monfx" }, { "monitor_grain", "ovl.ll_monfx" }, { "cockpit_hide", "ovl.ll_cockpit" },
        { "monitor_view", "ovl.ll_cockpit" }, { "cockpit_persp", "ovl.ll_cockpit" }, { "hud_label_avoid", "ovl.ll_cockpit" },
        { "aim_turn", "ovl.ll_assist" }, { "replay_label", "ovl.ll_replay" },
        { "sb_allied_squads", "ovl.ll_assist" }, /* W424; W440: aim_assist/auto_gear frei mit Hinweis (unten) */
        { "watermark_media", "ovl.ll_replay" }, { "replay_fx_live", "ovl.ll_replay" },
        { "vr_enable", "ovl.ll_vr" }, { "vr_preset", "ovl.ll_vr" },
        { "save_lock", "ovl.ll_savelock" }, { "ssao", "ovl.ll_post" }, /* W465: Leuchten/Licht/Farbe frei */
    };
    static const char *const freek[] = { "cockpit_glow", "cockpit_spill", "cockpit_light", "color_sat", "color_gain", /* W465 */
                                         "interp_fps", "window_mode", "rt_scale", "shading", "world_fog", "light_world",
                                         "light_cockpit", "bloom_strength", "shade_shadow", "aa_mode", "world_sharpen",
                                         "fx_soft", "fx_light_cockpit", "mouse_mode", "mouse_sens", "stick_aim",
                                         "sbc_mouse_off", "menu_pause", "volume_master", "volume_voice",
                                         "auto_gear" /* W441 */, "remaster", "hd_textures", "hd_scale" /* W539 */,
                                         "monitor_quality" /* W539 */, "", NULL };
    static const char *const edge[] = { "edge_mode", "edge_fade_width", "edge_fade_strength" };
    int fail = 0, n = 0, k, w;
    const char *r;
    for (k = 0; k < (int)(sizeof lock / sizeof lock[0]); k++) {
        for (w = 0; w < 2; w++) {
            r = sb_ovl_loc_lock(lock[k][0], 1, w);
            n++; if (!r || strcmp(r, lock[k][1]) != 0) { printf("OVLLOCK FAIL LoC %s (16:9=%d): %s\n", lock[k][0], w, r ? r : "frei"); fail++; }
            n++; if (sb_ovl_loc_lock(lock[k][0], 0, w)) { printf("OVLLOCK FAIL SB %s gesperrt\n", lock[k][0]); fail++; }
        }
        n++; if (strcmp(sb_ovl_loc_lock_tag(sb_ovl_loc_lock(lock[k][0], 1, 0)), "ovl.ll_tag") != 0) { fail++; }
    }
    for (k = 0; k < (int)(sizeof freek / sizeof freek[0]); k++) {
        for (w = 0; w < 2; w++) {
            n++; if (sb_ovl_loc_lock(freek[k], 1, w) || sb_ovl_loc_lock(freek[k], 0, w)) { printf("OVLLOCK FAIL frei %s\n", freek[k] ? freek[k] : "(null)"); fail++; }
        }
    }
    for (k = 0; k < 3; k++) { /* W629: Raender auch bei LoC 16:9 bedienbar (wie Launcher W627); Presets/Zuruecksetzen
                               * lassen sie dort stehen (sb_ovl_loc_keep169), sonst nicht */
        for (w = 0; w < 2; w++) {
            n++; if (sb_ovl_loc_lock(edge[k], 1, w) || sb_ovl_loc_lock(edge[k], 0, w)) { printf("OVLLOCK FAIL W629 %s gesperrt (16:9=%d)\n", edge[k], w); fail++; }
        }
        n++; if (!sb_ovl_loc_keep169(edge[k], 1, 1) || sb_ovl_loc_keep169(edge[k], 1, 0) || sb_ovl_loc_keep169(edge[k], 0, 1)) {
            printf("OVLLOCK FAIL W629 keep169 %s\n", edge[k]); fail++;
        }
    }
    n++; if (sb_ovl_loc_keep169("aa_mode", 1, 1) || sb_ovl_loc_keep169(NULL, 1, 1)) { printf("OVLLOCK FAIL W629 keep169 fremd\n"); fail++; }
    n++; if (strcmp(sb_ovl_loc_lock_tag("ovl.ll_edge"), "ovl.ll_tag169") != 0) { fail++; } /* Tag-Weg bleibt (unbenutzt) */
    n++; if (sb_ovl_loc_lock_tag(NULL) != NULL) { fail++; }
    { /* W440 LOC-LOBBY-MODES: Zielhilfe/Automatik in LoC bedienbar, mit Hinweis "nur Arcade"; SB ohne Hinweis */
        static const char *const ak[] = { "aim_assist", "auto_gear" };
        for (k = 0; k < 2; k++) {
            for (w = 0; w < 2; w++) {
                n++; if (sb_ovl_loc_lock(ak[k], 1, w) || sb_ovl_loc_lock(ak[k], 0, w)) { printf("OVLLOCK FAIL W440 %s gesperrt\n", ak[k]); fail++; }
            }
            r = sb_ovl_loc_hint(ak[k], 1);
            n++; if (!r || strcmp(r, "ovl.ll_arcade") != 0) { printf("OVLLOCK FAIL W440 %s ohne Hinweis\n", ak[k]); fail++; }
            n++; if (sb_ovl_loc_hint(ak[k], 0)) { printf("OVLLOCK FAIL W440 %s Hinweis in SB\n", ak[k]); fail++; }
        }
        n++; if (sb_ovl_loc_hint("slide_assist", 1) || sb_ovl_loc_hint("toggle_assist", 1) || sb_ovl_loc_hint(NULL, 1)) { fail++; }
        /* W595: Sichtweite in LoC frei mit Arcade-Hinweis, Nebel-Ende/Sonne nur SB */
        n++; if (sb_ovl_loc_lock("view_dist", 1, 0) || sb_ovl_loc_lock("view_dist", 1, 1)) { printf("OVLLOCK FAIL W595 view_dist gesperrt\n"); fail++; }
        n++; { const char *h = sb_ovl_loc_hint("view_dist", 1); if (!h || strcmp(h, "ovl.ll_viewarcade") != 0 || sb_ovl_loc_hint("view_dist", 0)) { printf("OVLLOCK FAIL W595 view_dist Hinweis\n"); fail++; } }
        { static const char *const sk[] = { "view_fog", "sun_azim", "sun_elev" }; int q;
          for (q = 0; q < 3; q++) { const char *r = sb_ovl_loc_lock(sk[q], 1, 0);
            n++; if (!r || strcmp(r, "ovl.ll_modern") != 0 || sb_ovl_loc_lock(sk[q], 0, 0)) { printf("OVLLOCK FAIL W595 %s\n", sk[q]); fail++; } } }
    }
    printf("OVLLOCK (W416): %d Faelle (LoC gesperrt mit Grund, SB frei, wirksame Zeilen frei, W629 Raender auch bei 16:9 frei, Preset laesst sie): %d Fehler\n",
           n, fail);
    g_fail += fail;
}

/* ---------- W358 LOC-LOOK: Vertex-Licht der P2-Programme, LOD-Bias-Kompensation, Mip-Filter ---------- */
static void test_loclook(void)
{
    int fail = 0, n = 0;
    /* oD0-Quelle: kind 0 immer, kind 2 nur LoC + Schalter, kind 1 nie, shade_mask Bit 1 Pflicht */
    n++; if (!rq_loc_od0_from_prog(0, 0, 0, 31u)) { fail++; }
    n++; if (rq_loc_od0_from_prog(2, 0, 1, 31u)) { fail++; }     /* SB: unveraendert (Eingangsfarbe) */
    n++; if (rq_loc_od0_from_prog(2, 1, 0, 31u)) { fail++; }     /* LoC, Schalter aus */
    n++; if (!rq_loc_od0_from_prog(2, 1, 1, 31u)) { fail++; }    /* LoC, Schalter an */
    n++; if (rq_loc_od0_from_prog(1, 1, 1, 31u)) { fail++; }     /* P1 (2D) nie */
    n++; if (rq_loc_od0_from_prog(0, 1, 1, 0u)) { fail++; }      /* shade_mask ohne Bit 1 */
    /* Bias: Spiel -2,0 bei 480 Zeilen (s = 1) bleibt -2,0; bei 1440 Zeilen (s = 3) -2 + log2(3) = -0,415 */
    n++; if (rq_loc_bias16(-2.0f, 1.0f, 1) != -32) { fail++; }
    n++; if (rq_loc_bias16(-2.0f, 3.0f, 1) != -7) { fail++; }    /* -0,415 * 16 = -6,64 -> -7 */
    n++; if (rq_loc_bias16(-2.0f, 3.0f, 2) != -32) { fail++; }   /* roh */
    n++; if (rq_loc_bias16(-0.1f, 1.5f, 1) != 0) { fail++; }     /* nie unschaerfer als ohne Bias */
    n++; if (rq_loc_bias16(0.5f, 2.0f, 1) != 24) { fail++; }     /* positiver Spiel-Bias + 1 */
    { union { unsigned u; float f; } nan; nan.u = 0x7FC00000u;
      n++; if (rq_loc_bias16(nan.f, 1.0f, 1) != 0) { fail++; } } /* ungueltig -> 0 */
    n++; if (rq_loc_bias16(-1.0f, 0.5f, 1) != -16) { fail++; }   /* Skala < 1: keine Kompensation */
    /* Mip-Filter: Stufe 1 immer linear, volle Emulation = Spielwert */
    n++; if (rq_loc_mipfilter(1u, 1) != 2u || rq_loc_mipfilter(0u, 1) != 2u) { fail++; }
    n++; if (rq_loc_mipfilter(0u, 3) != 0u || rq_loc_mipfilter(1u, 3) != 1u || rq_loc_mipfilter(7u, 3) != 2u) { fail++; }
    /* W363 loc_swznorm: swizzled normiert (LoC), linear/RT unveraendert, SB unveraendert */
    n++; if (rq_loc_texel_scale(1, 1, 0, 0, 1, 0, 0, 11.25f)) { fail++; }   /* LoC: Korn-Textur 128^2, UV 11 -> normiert */
    n++; if (!rq_loc_texel_scale(0, 1, 0, 0, 1, 0, 0, 11.25f)) { fail++; }  /* SB: alte Regel (Golden) */
    n++; if (!rq_loc_texel_scale(1, 0, 0, 0, 1, 0, 0, 11.25f)) { fail++; }  /* LoC, Schalter aus: alt */
    n++; if (!rq_loc_texel_scale(1, 1, 0, 1, 0, 0, 0, 640.0f)) { fail++; }  /* LoC linear (LIN_*): Texel */
    n++; if (!rq_loc_texel_scale(1, 1, 1, 0, 1, 1, 0, 512.0f)) { fail++; }  /* RT mit Texel-UV (loc_rtuv) */
    n++; if (rq_loc_texel_scale(1, 1, 1, 0, 1, 0, 0, 1.0f)) { fail++; }     /* RT normiert */
    n++; if (rq_loc_texel_scale(0, 0, 0, 0, 0, 0, 0, 11.25f)) { fail++; }   /* 3D-Draw swizzled: nie */
    n++; if (rq_loc_texel_scale(0, 0, 0, 0, 1, 0, 1, 11.25f)) { fail++; }   /* SB-Monitor-Wash (W121) */
    /* W368 LOC-COCKPIT: Linear-Atlas der Cockpit-Anzeigen, oT0 vom Programm gerechnet -> Texel (NV2A) */
    n++; if (!rq_loc_lin_progscale(1, 1, 0, 1, 0, 0, 1)) { fail++; }  /* LoC, linear, VS-Programm rechnet oT0 */
    n++; if (rq_loc_lin_progscale(0, 1, 0, 1, 0, 0, 1)) { fail++; }   /* SB: nie (Golden) */
    n++; if (rq_loc_lin_progscale(1, 0, 0, 1, 0, 0, 1)) { fail++; }   /* Schalter aus: alt */
    n++; if (rq_loc_lin_progscale(1, 1, 0, 0, 0, 0, 1)) { fail++; }   /* swizzled: immer normiert */
    n++; if (rq_loc_lin_progscale(1, 1, 1, 1, 0, 0, 1)) { fail++; }   /* RT: eigene Regel (loc_rtuv) */
    n++; if (rq_loc_lin_progscale(1, 1, 0, 1, 1, 0, 1)) { fail++; }   /* vortransformiert: tmax-Regel */
    n++; if (rq_loc_lin_progscale(1, 1, 0, 1, 0, 1, 1)) { fail++; }   /* kind 1 (P1): CPU normiert schon */
    n++; if (rq_loc_lin_progscale(1, 1, 0, 1, 0, 0, 0)) { fail++; }   /* mov oT0, vN: tmax-Regel */
    /* Kette wie render_shade.c: Atlas 512x256, tmax 0 (Programm-UV) -> alte Regel nein, neue ja */
    n++; if (rq_loc_texel_scale(1, 1, 0, 1, 0, 0, 0, 0.0f) || !rq_loc_lin_progscale(1, 1, 0, 1, 0, 0, 1)) { fail++; }
    printf("LOCLOOK (W358/W363/W368): %d Faelle (oD0-Quelle, LOD-Bias-Kompensation, Mip-Filter, swizzled normiert, Linear mit Programm-UV): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W593 PACK-HUD-CRISP: Pack-Ersatz linear + Mips (render_loclook.h), SRV-Marke (sb_packtag.h) ---------- */
static void test_packcrisp(void)
{
    int fail = 0, n = 0;
    unsigned mag, mnf, mip, mx;
    int b;
    /* Schalter aus / Original-Textur: alles wie das Spiel (POINT, MIP NONE, MAXMIPLEVEL 2, Bias -2) */
    mag = 1u; mnf = 1u; mip = 0u; mx = 2u; b = -32;
    rq_pack_texfilt(0, &mag, &mnf, &mip, &mx, &b);
    n++; if (mag != 1u || mnf != 1u || mip != 0u || mx != 2u || b != -32) { fail++; }
    /* Pack: POINT/NONE -> LINEAR, Mips linear, alle Stufen, Bias auf -0,5 begrenzt */
    rq_pack_texfilt(1, &mag, &mnf, &mip, &mx, &b);
    n++; if (mag != 2u || mnf != 2u || mip != 2u || mx != 0u || b != -8) { fail++; }
    mag = 0u; mnf = 0u; mip = 1u; mx = 0u; b = 0;          /* NONE -> LINEAR, MIP POINT -> LINEAR, Bias 0 bleibt */
    rq_pack_texfilt(1, &mag, &mnf, &mip, &mx, &b);
    n++; if (mag != 2u || mnf != 2u || mip != 2u || b != 0) { fail++; }
    mag = 3u; mnf = 3u; mip = 2u; mx = 0u; b = 16;          /* ANISO bleibt, positiver Spiel-Bias (weicher) bleibt */
    rq_pack_texfilt(1, &mag, &mnf, &mip, &mx, &b);
    n++; if (mag != 3u || mnf != 3u || mip != 2u || b != 16) { fail++; }
    mag = 2u; mnf = 2u; mip = 2u; mx = 0u; b = -5;          /* leicht negativer Bias (-0,31) bleibt */
    rq_pack_texfilt(1, &mag, &mnf, &mip, &mx, &b);
    n++; if (b != -5) { fail++; }
    /* SRV-Marke: BC3-Textur (8-Bit-Alpha, HUD-Empfehlung) mit Mips; markierte View erkannt, zweite View derselben
     * Textur und NULL nicht; Marke ueberlebt AddRef/Release. */
    n++; if (sb_packtag_get(NULL) || sb_packtag_set(NULL)) { fail++; }
    if (g_d) {
        static unsigned char blk[16 * 4 * 4 + 16 * 2 * 2 + 16]; /* 16x16, 8x8, 4x4 ... (BC3: 16 B je 4x4-Block) */
        D3D11_TEXTURE2D_DESC td;
        D3D11_SUBRESOURCE_DATA sr[3];
        ID3D11Texture2D *t = NULL;
        ID3D11ShaderResourceView *a = NULL, *c = NULL;
        unsigned i;
        for (i = 0; i < sizeof blk; i += 16u) { /* Alpha-Rampe 0..255 (8-Bit-Endpunkte), Farbe weiss */
            blk[i + 0] = 255; blk[i + 1] = 0; memset(blk + i + 2, 0x49, 6);
            blk[i + 8] = 0xFF; blk[i + 9] = 0xFF; blk[i + 10] = 0xFF; blk[i + 11] = 0xFF; memset(blk + i + 12, 0, 4);
        }
        memset(&td, 0, sizeof td);
        td.Width = 16; td.Height = 16; td.MipLevels = 3; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_BC3_UNORM; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        sr[0].pSysMem = blk;           sr[0].SysMemPitch = 4u * 16u; sr[0].SysMemSlicePitch = 256u;
        sr[1].pSysMem = blk + 256;     sr[1].SysMemPitch = 2u * 16u; sr[1].SysMemSlicePitch = 64u;
        sr[2].pSysMem = blk + 320;     sr[2].SysMemPitch = 16u;      sr[2].SysMemSlicePitch = 16u;
        n++;
        if (FAILED(ID3D11Device_CreateTexture2D(g_d, &td, sr, &t)) || !t ||
            FAILED(ID3D11Device_CreateShaderResourceView(g_d, (ID3D11Resource *)t, NULL, &a)) || !a ||
            FAILED(ID3D11Device_CreateShaderResourceView(g_d, (ID3D11Resource *)t, NULL, &c)) || !c) {
            fail++;
        } else {
            n++; if (sb_packtag_get(a) || sb_packtag_get(c)) { fail++; }   /* frisch: keine Marke (Original) */
            n++; if (!sb_packtag_set(a) || !sb_packtag_get(a)) { fail++; }
            n++; if (sb_packtag_get(c)) { fail++; }                         /* Marke gilt je View */
            ID3D11ShaderResourceView_AddRef(a);
            ID3D11ShaderResourceView_Release(a);
            n++; if (!sb_packtag_get(a)) { fail++; }
        }
        if (a) { ID3D11ShaderResourceView_Release(a); }
        if (c) { ID3D11ShaderResourceView_Release(c); }
        if (t) { ID3D11Texture2D_Release(t); }
    }
    printf("PACKCRISP (W593): %d Faelle (Pack-Ersatz linear+Mips, Bias-Grenze, Original unveraendert, SRV-Marke, BC3 mit Mips): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W448 LOC-CHAFF-LOOK: Netze hinter der Kamera im Zwischenbild exakt (render_interp_eye.h) ---------- */
static void eye448_refs(float p[4][4], float z0, float z1, float z2, float z3)
{
    float z[4];
    int q;
    z[0] = z0; z[1] = z1; z[2] = z2; z[3] = z3;
    for (q = 0; q < 4; q++) { p[q][0] = 10.0f * (float)q; p[q][1] = 5.0f; p[q][2] = z[q]; p[q][3] = 1.0f; }
}
/* W564 OVERLAY-SKIN: XFONT-Bitmap -> TrueType (synthetische Schrift), GDI muss die Familie annehmen und Text zeichnen */
static void test_ovsttf(void)
{
    char msg[160];
    int rc = ovs_ttf_selftest(msg, sizeof msg);
    printf("  ovs_ttf: %s\n", msg);
    if (rc) { printf("FAIL ovs_ttf (%d)\n", rc); g_fail++; }
}
/* W612 SKIN-AUTHENTIC: Bausteine der Disc (DXT, BIN0/XPR0, Zeichensatz-Schrift, WAV, Menueton-Arten) synthetisch */
static void test_ovsgameart(void)
{
    char msg[160];
    int rc = ovs_gameart_selftest(msg, sizeof msg);
    printf("  ovs_gameart: %s\n", msg);
    if (rc) { printf("FAIL ovs_gameart (%d)\n", rc); g_fail++; }
}

static void test_eye448(void)
{
    /* Kamera blickt entlang +z: Clip-w = z (Spalte 3 = (0,0,1,0)), dazu ein Versatz je Tick (Huelse fliegt). */
    static const float M[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 1,  0, 0, 0, 0 };
    float pa[4][4], pb[4][4];
    int fail = 0, n = 0;
    /* (1) alle Bezuege in beiden Ticks hinter der Kamera, Netz n = 66 -> exakt */
    eye448_refs(pa, -556.0f, -540.0f, -530.0f, -521.0f); eye448_refs(pb, -314.0f, -290.0f, -260.0f, -246.0f);
    n++; if (!ip_eye_blind((const float (*)[4])pa, M, 66u, (const float (*)[4])pb, M, 66u)) { fail++; }
    /* (2) ein Bezug im Tick N vor der Kamera (Huelse schneidet die Augenebene) -> ip_plausible entscheidet wie bisher */
    eye448_refs(pb, -50.0f, -20.0f, 5.0f, 15.0f);
    n++; if (ip_eye_blind((const float (*)[4])pa, M, 66u, (const float (*)[4])pb, M, 66u)) { fail++; }
    /* (3) beide Ticks vor der Kamera -> unberuehrt */
    eye448_refs(pa, 517.0f, 520.0f, 523.0f, 537.0f); eye448_refs(pb, 817.0f, 790.0f, 770.0f, 757.0f);
    n++; if (ip_eye_blind((const float (*)[4])pa, M, 66u, (const float (*)[4])pb, M, 66u)) { fail++; }
    /* (4) W722 (#212): Stichprobe ab n = 5 (Partikel-Quad mit 6 Vertices, 9 Vertices) hinter der Kamera in beiden Ticks -> exakt;
     * n <= 4 (einzelnes Dreieck, Quad: Bezuege = alle Vertices) regelt allein die Bahn-Regel W721 (EYE721) -> hier unberuehrt */
    eye448_refs(pa, -542.0f, -542.0f, -542.0f, -542.0f); eye448_refs(pb, -509.0f, -509.0f, -509.0f, -509.0f);
    n++; if (ip_eye_blind((const float (*)[4])pa, M, 3u, (const float (*)[4])pb, M, 3u)) { fail++; }
    n++; if (ip_eye_blind((const float (*)[4])pa, M, 4u, (const float (*)[4])pb, M, 4u)) { fail++; }
    n++; if (!ip_eye_blind((const float (*)[4])pa, M, 5u, (const float (*)[4])pb, M, 5u)) { fail++; }
    n++; if (!ip_eye_blind((const float (*)[4])pa, M, 6u, (const float (*)[4])pb, M, 6u)) { fail++; }
    n++; if (!ip_eye_blind((const float (*)[4])pa, M, 9u, (const float (*)[4])pb, M, 9u)) { fail++; }
    /* (5) andere Vertexzahl je Tick -> unberuehrt */
    n++; if (ip_eye_blind((const float (*)[4])pa, M, 66u, (const float (*)[4])pb, M, 60u)) { fail++; }
    /* (6) w genau 0 (Augenebene) zaehlt nicht als "hinter" */
    eye448_refs(pb, -10.0f, 0.0f, -10.0f, -10.0f);
    n++; if (ip_eye_blind((const float (*)[4])pa, M, 66u, (const float (*)[4])pb, M, 66u)) { fail++; }
    /* (7) Matrix-Wirkung: dieselben Punkte, Kamera gedreht (w = -z) -> vor der Kamera -> unberuehrt */
    { static const float Mr[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, -1, -1,  0, 0, 0, 0 };
      eye448_refs(pa, -556.0f, -540.0f, -530.0f, -521.0f); eye448_refs(pb, -314.0f, -290.0f, -260.0f, -246.0f);
      n++; if (ip_eye_blind((const float (*)[4])pa, Mr, 66u, (const float (*)[4])pb, Mr, 66u)) { fail++; } }
    printf("EYE448 (W448): %d Faelle (Netz hinter der Kamera exakt, Augenebene, vorn, W722 Stichprobe n > 4, n <= 4 Bahn-Regel W721, Vertexzahl, Matrix): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W708 SB-M23-LONG: P2-Draws an der Augenebene homogen (render_p2eye.h) ----------
 * Perspektive n = 1, f = 1000 (cz = A*z + B, cw = z), RT-Viewport 640x480. Eine Kante von A (vor der Kamera) nach B
 * (hinter der Kamera): vorzeitig geteilt landet B gespiegelt auf der Gegenseite (Keil), homogen schneidet der
 * Rasterizer an der Nahebene genau am geometrisch richtigen Punkt. Die Regel kennt keinen Blendmodus. */
static void p2eye_clip_x(const float a[4], const float b[4], float *px)
{
    /* D3D11-Schnitt an z = 0 (0 <= z <= w), linear in homogenen Koordinaten */
    float s = a[2] / (a[2] - b[2]);
    float x = a[0] + s * (b[0] - a[0]), w = a[3] + s * (b[3] - a[3]);
    *px = x / w;
}
static void test_p2eye(void)
{
    const float A = 1000.0f / 999.0f, B = -1000.0f / 999.0f;
    const float M[4][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, A, B }, { 0, 0, 1, 0 } };
    const float scx = 320.0f, scy = -240.0f, ofx = 320.0f, ofy = 240.0f;
    float front[3][4] = { { 2, 1, 10, 1 }, { -2, 1, 20, 1 }, { 0, -1, 30, 1 } };
    float cross[3][4] = { { 2, 1, 10, 1 }, { 3, 1, -5, 1 }, { 0, -1, 30, 1 } };
    float behind[2][4] = { { 1, 1, -5, 1 }, { 2, 1, -0.2f, 1 } };
    float eye0[2][4] = { { 1, 1, 10, 1 }, { 1, 1, 0, 1 } };
    float c[3][4], o[3][4], px;
    int fail = 0, n = 0, i, k;
    /* (1) ganz vor der Kamera -> nicht homogen, vorzeitig geteilt (w = 1, bitgleich zum alten Pfad) */
    n++; if (p2eye_cross(&front[0][0], 4u, 3u, M)) { fail++; }
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 4; k++) { c[i][k] = front[i][0] * M[k][0] + front[i][1] * M[k][1] + front[i][2] * M[k][2] + front[i][3] * M[k][3]; }
        p2eye_tail(c[i], 0, 1.0f / c[i][3], scx, scy, ofx, ofy, 1, o[i]);
        n++; if (o[i][3] != 1.0f || o[i][0] != c[i][0] * scx * (1.0f / c[i][3]) + ofx) { fail++; }
    }
    /* (2) eine Ecke hinter der Kamera -> homogen */
    n++; if (!p2eye_cross(&cross[0][0], 4u, 3u, M)) { fail++; }
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 4; k++) { c[i][k] = cross[i][0] * M[k][0] + cross[i][1] * M[k][1] + cross[i][2] * M[k][2] + cross[i][3] * M[k][3]; }
        p2eye_tail(c[i], 1, 0.0f, scx, scy, ofx, ofy, 1, o[i]);
    }
    n++; if (!(o[1][3] < 0.0f)) { fail++; }                                   /* w bleibt negativ -> Rasterizer schneidet */
    n++; if (fabsf(o[0][0] / o[0][3] - (c[0][0] / c[0][3] * scx + ofx)) > 1e-3f) { fail++; } /* vordere Ecke = alter Ort */
    /* (3) Schnittpunkt A-B an der Nahebene (z = 1): x = 2,6 -> 2,6*320 + 320 = 1152 Pixel (Sichtseite) */
    p2eye_clip_x(o[0], o[1], &px);
    n++; if (fabsf(px - 1152.0f) > 0.05f) { fail++; }
    /* (4) alter Pfad (Beleg der Faltung): B vorzeitig geteilt liegt links der Mitte, obwohl x > 0 */
    { float ob[4]; p2eye_tail(c[1], 0, 1.0f / c[1][3], scx, scy, ofx, ofy, 1, ob);
      n++; if (!(ob[0] < ofx)) { fail++; } }
    /* (5) ganz hinter der Kamera -> homogen, alle w < 0 (komplett verworfen statt gespiegelt) */
    n++; if (!p2eye_cross(&behind[0][0], 4u, 2u, M)) { fail++; }
    /* (6) w genau 0 zaehlt als Augenebene */
    n++; if (!p2eye_cross(&eye0[0][0], 4u, 2u, M)) { fail++; }
    /* (7) Schrittweite: nur jede zweite Ecke ansehen (stride 8) -> nur vordere Ecken -> nicht homogen */
    n++; if (p2eye_cross(&cross[0][0], 8u, 1u, M)) { fail++; }
    /* (8) zon = 0: z = 0 in beiden Pfaden */
    p2eye_tail(c[0], 1, 0.0f, scx, scy, ofx, ofy, 0, o[0]);
    n++; if (o[0][2] != 0.0f) { fail++; }
    /* (9) W742 (#166/#180): halbtransparentes Rauch-Quad rechts dicht am Auge, obere Ecken vor der Nahebene (z 1,5), untere
     * hinter dem Auge (z -1). Echte Projektion (homogen, Schnitt an z = 0): sichtbar nur rechts der vorderen Ecken
     * (x >= 427 px). Alt (vorzeitig geteilt, Blend-Draws bis W742): die hinteren Ecken landen gespiegelt links der Mitte
     * (160 / -160 px) - das Quad wird zu einem Band quer ueber das Bild. Die Regel entscheidet ohne Blendmodus. */
    {
        float quad[4][4] = { { 0.5f, 0.6f, 1.5f, 1 }, { 1.5f, 0.6f, 1.5f, 1 }, { 1.5f, -0.6f, -1.0f, 1 }, { 0.5f, -0.6f, -1.0f, 1 } };
        float q[4][4], poly[8][4], xo_min = 1e30f, xo_max = -1e30f, xn_min = 1e30f, xn_max = -1e30f;
        int np = 0, j;
        n++; if (!p2eye_cross(&quad[0][0], 4u, 4u, M)) { fail++; }
        for (i = 0; i < 4; i++) {
            float ob[4];
            for (k = 0; k < 4; k++) { q[i][k] = quad[i][0] * M[k][0] + quad[i][1] * M[k][1] + quad[i][2] * M[k][2] + quad[i][3] * M[k][3]; }
            p2eye_tail(q[i], 0, 1.0f / q[i][3], scx, scy, ofx, ofy, 1, ob); /* alt: gefaltet */
            if (ob[0] < xo_min) { xo_min = ob[0]; }
            if (ob[0] > xo_max) { xo_max = ob[0]; }
        }
        for (i = 0; i < 4; i++) { /* homogen: Schnitt des Vierecks an der Nahebene z = 0 (wie der Rasterizer), dann teilen */
            const float *a = q[i], *b = q[(i + 1) % 4];
            if (a[2] >= 0.0f) { memcpy(poly[np++], a, sizeof poly[0]); }
            if ((a[2] >= 0.0f) != (b[2] >= 0.0f)) {
                const float s = a[2] / (a[2] - b[2]);
                for (j = 0; j < 4; j++) { poly[np][j] = a[j] + s * (b[j] - a[j]); }
                np++;
            }
        }
        for (i = 0; i < np; i++) {
            float x = poly[i][0] / poly[i][3] * scx + ofx;
            if (x > 640.0f) { x = 640.0f; } /* Viewport */
            if (x < xn_min) { xn_min = x; }
            if (x > xn_max) { xn_max = x; }
        }
        n++; if (np != 4) { fail++; }                                   /* zwei vordere Ecken + zwei Schnittpunkte */
        n++; if (!(xn_min > 426.0f && xn_min < 427.5f && xn_max == 640.0f)) { fail++; } /* sichtbar nur rechts */
        n++; if (!(xo_min < 0.0f && xo_max > 600.0f)) { fail++; }       /* alt: Band ueber die ganze Breite */
    }
    printf("P2EYE (W708, W742): %d Faelle (vorn bitgleich, Augenebene homogen, Nahebenen-Schnitt, Faltung alt, hinten, w=0, Schrittweite, z aus, Rauch-Quad am Auge): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W477 SB-SUN-WHITEOUT: Flare-Testpunkt hinter der hinteren Ebene (render_visqz.h) ----------
 * Werte aus M10 (Gen-2-VT, Sonne hinter der Kamera): z = 1,001365 bzw. 1,001297 -> auf der NV2A nie
 * sichtbar (LEQUAL gegen Tiefe <= 1), egal ob ein D3D11-Treiber clippt oder auf 1,0 klemmt.
 * Sonne im Bild vor dem Himmel (z = 0,999525) und NaN bleiben wie bisher (nicht ausgelassen). */
static void test_visqz(void)
{
    /* je Vertex x, y, z, w; Schrittweite 4 Floats (im Client: Groesse von im_vertex_t) */
    static const float behind[2][4] = { { -79.014f, 254.476f, 1.001365f, 1.0f }, { 272.689f, 243.627f, 1.001297f, 1.0f } };
    static const float front[4] = { 643.258f, -193.541f, 0.999525f, 1.0f };
    static const float edge[4] = { 100.0f, 100.0f, 1.0f, 1.0f };
    static const float mixed[2][4] = { { 10.0f, 10.0f, 1.0013f, 1.0f }, { 11.0f, 10.0f, 0.9990f, 1.0f } };
    float nanv[4] = { 10.0f, 10.0f, 0.0f, 1.0f };
    volatile float zero = 0.0f;
    int fail = 0, n = 0;
    nanv[2] = zero / zero;
    n++; if (!sb_visqz_behind_far(&behind[0][2], 4u, 1u, 0x203u)) { fail++; }      /* LEQUAL, z > 1 -> auslassen */
    n++; if (!sb_visqz_behind_far(&behind[0][2], 4u, 2u, 0x203u)) { fail++; }      /* beide Punkte dahinter */
    n++; if (!sb_visqz_behind_far(&behind[1][2], 4u, 1u, 0x201u)) { fail++; }      /* LESS */
    n++; if (!sb_visqz_behind_far(&behind[1][2], 4u, 1u, 0x202u)) { fail++; }      /* EQUAL */
    n++; if (!sb_visqz_behind_far(&behind[1][2], 4u, 1u, 0x00010203u)) { fail++; } /* nur untere 16 Bit zaehlen */
    n++; if (sb_visqz_behind_far(front + 2, 4u, 1u, 0x203u)) { fail++; }           /* Sonne vor dem Himmel bleibt */
    n++; if (sb_visqz_behind_far(edge + 2, 4u, 1u, 0x203u)) { fail++; }            /* z = 1 genau: besteht LEQUAL */
    n++; if (sb_visqz_behind_far(&mixed[0][2], 4u, 2u, 0x203u)) { fail++; }        /* ein Punkt davor -> bleibt */
    n++; if (sb_visqz_behind_far(nanv + 2, 4u, 1u, 0x203u)) { fail++; }            /* NaN -> wie bisher */
    n++; if (sb_visqz_behind_far(&behind[0][2], 4u, 1u, 0x204u)) { fail++; }       /* GREATER: NV2A bestuende */
    n++; if (sb_visqz_behind_far(&behind[0][2], 4u, 1u, 0x206u)) { fail++; }       /* GEQUAL */
    n++; if (sb_visqz_behind_far(&behind[0][2], 4u, 1u, 0x207u)) { fail++; }       /* ALWAYS */
    n++; if (sb_visqz_behind_far(&behind[0][2], 4u, 0u, 0x203u)) { fail++; }       /* keine Vertices */
    n++; if (sb_visqz_behind_far(NULL, 4u, 1u, 0x203u)) { fail++; }
    printf("VISQZ (W477): %d Faelle (Flare-Testpunkt z > 1 bei LESS/LEQUAL/EQUAL auslassen, sonst wie bisher): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W459 LOC-FX-LIGHT: SB look (Experimental) - Bloom-Pfad des Spiels (render_sblook.h) ---------- */
/* W580 SB-FX: Kontaktschatten (render_sbfx.h sbfx_ao) auf WARP gegen eine synthetische Tiefe 128x128:
 * Boden (1/w linear im Bild, w 40 oben .. 5 unten), davor eine frontale Wand (Spalten 40..87, oberhalb Zeile 64,
 * Tiefe = Boden an der Kontaktlinie), Himmel (z = 1) links oben. Erwartung: flacher Boden und Wandmitte ohne
 * Selbstverdeckung (>= 0,97), Boden direkt unter der Wand verdunkelt (<= 0,9), Himmel 1, Staerke 0 = 1. */
static void test_sbfx(void)
{
    static const char kCS[] =
        SBFX_HLSL_AO
        "Texture2D<float> dep : register(t0);\n"
        "cbuffer C : register(b0) { float4 fxp; float4 fxq; int4 pts[8]; };\n"
        "RWStructuredBuffer<float> ob : register(u0);\n"
        "[numthreads(1, 1, 1)] void main(uint3 id : SV_DispatchThreadID) {\n"
        "  ob[id.x] = sbfx_ao(dep, float2(pts[id.x].xy) + 0.5, id.x == 7u ? float4(fxp.xyz, 0.0) : fxp, fxq); }\n";
    const float A = 1.000435f, B = -0.109993f; /* Projektion aus W133 (FXR soft A/B) */
    static float z[128 * 128];
    struct { float fxp[4], fxq[4]; int pts[8][4]; } cb;
    static const int pt[8][2] = { { 64, 110 }, { 10, 100 }, { 64, 66 }, { 50, 66 }, { 64, 30 }, { 4, 4 }, { 100, 90 }, { 64, 66 } };
    float res[8];
    int x, y, k, fail = 0;
    ID3DBlob *b = compile(kCS, "cs_5_0");
    ID3D11ComputeShader *cs = NULL;
    ID3D11Texture2D *t = NULL, *ob = NULL, *st = NULL;
    ID3D11ShaderResourceView *srv = NULL;
    ID3D11UnorderedAccessView *uav = NULL;
    ID3D11Buffer *cbb = NULL;
    D3D11_TEXTURE2D_DESC td;
    D3D11_SUBRESOURCE_DATA sd;
    D3D11_BUFFER_DESC bd;
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud;
    D3D11_MAPPED_SUBRESOURCE m;
    printf("== SBFX (W580 Kontaktschatten, WARP)\n");
    if (!b) { g_fail++; return; }
    ID3D11Device_CreateComputeShader(g_d, b->lpVtbl->GetBufferPointer(b), b->lpVtbl->GetBufferSize(b), NULL, &cs);
    b->lpVtbl->Release(b);
    for (y = 0; y < 128; y++) {
        float iw = 1.0f / 40.0f + (1.0f / 5.0f - 1.0f / 40.0f) * (float)y / 127.0f; /* Boden */
        float iwc = 1.0f / 40.0f + (1.0f / 5.0f - 1.0f / 40.0f) * 64.0f / 127.0f;   /* Kontaktlinie */
        for (x = 0; x < 128; x++) {
            float w = 1.0f / iw, zz;
            if (y < 64 && x >= 40 && x < 88) { w = 1.0f / iwc; } /* Wand */
            zz = A + B / w;
            if (y < 16 && x < 16) { zz = 1.0f; } /* Himmel */
            z[y * 128 + x] = zz;
        }
    }
    memset(&td, 0, sizeof td);
    td.Width = 128; td.Height = 128; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R32_FLOAT;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    sd.pSysMem = z; sd.SysMemPitch = 128 * 4; sd.SysMemSlicePitch = 0;
    ID3D11Device_CreateTexture2D(g_d, &td, &sd, &t);
    if (t) { ID3D11Device_CreateShaderResourceView(g_d, (ID3D11Resource *)t, NULL, &srv); }
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = 8 * 4; bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED; bd.StructureByteStride = 4;
    ID3D11Device_CreateBuffer(g_d, &bd, NULL, (ID3D11Buffer **)&ob);
    bd.Usage = D3D11_USAGE_STAGING; bd.BindFlags = 0; bd.MiscFlags = 0; bd.StructureByteStride = 0;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Device_CreateBuffer(g_d, &bd, NULL, (ID3D11Buffer **)&st);
    memset(&ud, 0, sizeof ud);
    ud.Format = DXGI_FORMAT_UNKNOWN; ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; ud.Buffer.NumElements = 8;
    if (ob) { ID3D11Device_CreateUnorderedAccessView(g_d, (ID3D11Resource *)ob, &ud, &uav); }
    memset(&cb, 0, sizeof cb);
    cb.fxp[0] = A; cb.fxp[1] = B; cb.fxp[2] = 1.6f; cb.fxp[3] = 1.0f;
    cb.fxq[0] = 110.0f; cb.fxq[1] = 1.0f; cb.fxq[2] = 0.0f; cb.fxq[3] = 160.0f;
    for (k = 0; k < 8; k++) { cb.pts[k][0] = pt[k][0]; cb.pts[k][1] = pt[k][1]; }
    cbb = mkbuf(D3D11_BIND_CONSTANT_BUFFER, &cb, sizeof cb);
    if (!cs || !srv || !uav || !st || !cbb) { printf("FAIL: SBFX Ressourcen\n"); g_fail++; return; }
    ID3D11DeviceContext_CSSetShader(g_c, cs, NULL, 0);
    ID3D11DeviceContext_CSSetShaderResources(g_c, 0, 1, &srv);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(g_c, 0, 1, &uav, NULL);
    ID3D11DeviceContext_CSSetConstantBuffers(g_c, 0, 1, &cbb);
    ID3D11DeviceContext_Dispatch(g_c, 8, 1, 1);
    ID3D11DeviceContext_CopyResource(g_c, (ID3D11Resource *)st, (ID3D11Resource *)ob);
    memset(res, 0, sizeof res);
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_c, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &m))) {
        memcpy(res, m.pData, sizeof res);
        ID3D11DeviceContext_Unmap(g_c, (ID3D11Resource *)st, 0);
    }
    if (!(res[0] >= 0.97f)) { fail++; }  /* Boden nah, flach */
    if (!(res[1] >= 0.97f)) { fail++; }  /* Boden fern der Wand */
    if (!(res[2] <= 0.90f)) { fail++; }  /* Boden direkt unter der Wand (Kontaktschatten) */
    if (!(res[3] <= 0.95f)) { fail++; }  /* dito, naeher an der Wandecke */
    if (!(res[4] >= 0.97f)) { fail++; }  /* Wandmitte (frontale Ebene) */
    if (!(res[5] == 1.0f)) { fail++; }   /* Himmel */
    if (!(res[6] >= 0.97f)) { fail++; }  /* Boden rechts unten */
    if (!(res[7] == 1.0f)) { fail++; }   /* Staerke 0 */
    printf("%s SBFX: ao boden=%.3f/%.3f/%.3f kontakt=%.3f/%.3f wand=%.3f himmel=%.3f staerke0=%.3f\n",
           fail ? "FAIL" : "OK  ", res[0], res[1], res[6], res[2], res[3], res[4], res[5], res[7]);
    g_fail += fail;
    ID3D11DeviceContext_CSSetShader(g_c, NULL, NULL, 0);
    { ID3D11UnorderedAccessView *nu = NULL; ID3D11ShaderResourceView *ns = NULL;
      ID3D11DeviceContext_CSSetUnorderedAccessViews(g_c, 0, 1, &nu, NULL);
      ID3D11DeviceContext_CSSetShaderResources(g_c, 0, 1, &ns); }
    ID3D11Buffer_Release(cbb); ID3D11UnorderedAccessView_Release(uav); ID3D11ShaderResourceView_Release(srv);
    ID3D11Texture2D_Release(t); ID3D11Buffer_Release((ID3D11Buffer *)ob); ID3D11Buffer_Release((ID3D11Buffer *)st);
    ID3D11ComputeShader_Release(cs);
}

/* W589 SB-FX2: Bildraum-Paesse (render_sbfx.h SBFX_HLSL_FX2) auf WARP gegen dieselbe synthetische Tiefe wie test_sbfx
 * (Boden 1/w linear, Wand Spalten 40..87 oberhalb Zeile 64, Himmel links oben). Erwartung: Punktlicht hellt den Boden
 * nahe der Lichtquelle auf (> 0,4), nicht die Wand ausserhalb des Radius und nicht den Himmel (0); Hoehennebel zwischen
 * 0 und 0,85, Wandoberkante (ueber der Kamera) weniger als naher Boden (unter der Kamera); Strahlen am Himmel (> 0,3),
 * weit weg ohne Himmel auf dem Weg 0; Glas: Mitte ohne, Ecke mit Abdunklung; Flimmern nur vor der Szene (Maske). */
static void test_sbfx2(void)
{
    static const char kCS[] =
        SBFX_HLSL_AO SBFX_HLSL_FX2
        "Texture2D<float> dep : register(t0);\n"
        "cbuffer C : register(b0) { float4 fxp; float4 fxq; float4 lt; float4 hz; };\n"
        "RWStructuredBuffer<float> ob : register(u0);\n"
        "[numthreads(1, 1, 1)] void main(uint3 id : SV_DispatchThreadID) {\n"
        "  float4 fp = float4(fxp.xy, 110.0, 1.0); float r = -1.0; float3 up = float3(0.0, -1.0, 0.0);\n"
        "  if (id.x == 0u) { r = sbfx_plight(dep, float2(64.5, 100.5), fp, 110.0, lt.xy, lt.z, lt.w, float3(1.0, 1.0, 1.0)).r; }\n"
        "  if (id.x == 1u) { r = sbfx_plight(dep, float2(64.5, 30.5), fp, 110.0, lt.xy, lt.z, lt.w, float3(1.0, 1.0, 1.0)).r; }\n"
        "  if (id.x == 2u) { r = sbfx_plight(dep, float2(4.5, 4.5), fp, 110.0, lt.xy, lt.z, lt.w, float3(1.0, 1.0, 1.0)).r; }\n"
        "  if (id.x == 3u) { r = sbfx_hfog(dep, float2(64.5, 120.5), fp, fxq, up); }\n"
        "  if (id.x == 4u) { r = sbfx_hfog(dep, float2(64.5, 20.5), fp, fxq, up); }\n"
        "  if (id.x == 5u) { r = sbfx_hfog(dep, float2(4.5, 4.5), fp, fxq, up); }\n"
        "  if (id.x == 6u) { r = sbfx_rays(dep, float2(20.5, 20.5), float2(8.0, 8.0), 100.0); }\n"
        "  if (id.x == 7u) { r = sbfx_rays(dep, float2(100.5, 110.5), float2(8.0, 8.0), 100.0); }\n"
        "  if (id.x == 8u) { r = sbfx_glass(float2(64.0, 64.0), float4(0.0, 0.0, 128.0, 128.0), 1.0).a; }\n"
        "  if (id.x == 9u) { r = sbfx_glass(float2(1.0, 1.0), float4(0.0, 0.0, 128.0, 128.0), 1.0).a; }\n"
        "  if (id.x == 10u) { r = sbfx_haze(dep, float2(64.5, 100.5), float2(0.5, 0.6), hz.x, fp, 0.3, 2.0).z; }\n"
        "  if (id.x == 11u) { r = sbfx_haze(dep, float2(64.5, 100.5), float2(0.5, 0.6), hz.y, fp, 0.3, 2.0).z; }\n"
        "  ob[id.x] = r; }\n";
    const float A = 1.000435f, B = -0.109993f;
    static float z[128 * 128];
    struct { float fxp[4], fxq[4], lt[4], hz[4]; } cb;
    float res[12], fe = 40.0f;
    int x, y, fail = 0;
    ID3DBlob *b = compile(kCS, "cs_5_0");
    ID3D11ComputeShader *cs = NULL;
    ID3D11Texture2D *t = NULL, *ob = NULL, *st = NULL;
    ID3D11ShaderResourceView *srv = NULL;
    ID3D11UnorderedAccessView *uav = NULL;
    ID3D11Buffer *cbb = NULL;
    D3D11_TEXTURE2D_DESC td;
    D3D11_SUBRESOURCE_DATA sd;
    D3D11_BUFFER_DESC bd;
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud;
    D3D11_MAPPED_SUBRESOURCE m;
    printf("== SBFX2 (W589 Punktlicht, Hoehennebel, Strahlen, Glas, Flimmern, WARP)\n");
    if (!b) { g_fail++; return; }
    ID3D11Device_CreateComputeShader(g_d, b->lpVtbl->GetBufferPointer(b), b->lpVtbl->GetBufferSize(b), NULL, &cs);
    b->lpVtbl->Release(b);
    for (y = 0; y < 128; y++) {
        float iw = 1.0f / 40.0f + (1.0f / 5.0f - 1.0f / 40.0f) * (float)y / 127.0f;
        float iwc = 1.0f / 40.0f + (1.0f / 5.0f - 1.0f / 40.0f) * 64.0f / 127.0f;
        for (x = 0; x < 128; x++) {
            float w = 1.0f / iw, zz;
            if (y < 64 && x >= 40 && x < 88) { w = 1.0f / iwc; }
            zz = A + B / w;
            if (y < 16 && x < 16) { zz = 1.0f; }
            z[y * 128 + x] = zz;
        }
    }
    memset(&td, 0, sizeof td);
    td.Width = 128; td.Height = 128; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R32_FLOAT;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    sd.pSysMem = z; sd.SysMemPitch = 128 * 4; sd.SysMemSlicePitch = 0;
    ID3D11Device_CreateTexture2D(g_d, &td, &sd, &t);
    if (t) { ID3D11Device_CreateShaderResourceView(g_d, (ID3D11Resource *)t, NULL, &srv); }
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = 12 * 4; bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED; bd.StructureByteStride = 4;
    ID3D11Device_CreateBuffer(g_d, &bd, NULL, (ID3D11Buffer **)&ob);
    bd.Usage = D3D11_USAGE_STAGING; bd.BindFlags = 0; bd.MiscFlags = 0; bd.StructureByteStride = 0;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Device_CreateBuffer(g_d, &bd, NULL, (ID3D11Buffer **)&st);
    memset(&ud, 0, sizeof ud);
    ud.Format = DXGI_FORMAT_UNKNOWN; ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; ud.Buffer.NumElements = 12;
    if (ob) { ID3D11Device_CreateUnorderedAccessView(g_d, (ID3D11Resource *)ob, &ud, &uav); }
    memset(&cb, 0, sizeof cb);
    cb.fxp[0] = A; cb.fxp[1] = B;
    /* Hoehennebel wie fx_hfog_draw: H = 3 % der Nebel-Ende-Entfernung, h0 = -H/2, Horizont-Dichte */
    cb.fxq[1] = fe * 0.03f; cb.fxq[2] = -cb.fxq[1] * 0.5f; cb.fxq[3] = fe;
    cb.fxq[0] = 0.6f / (fe * expf(cb.fxq[2] / cb.fxq[1]));
    { /* Licht knapp vor dem Boden bei Zeile 96, Radius 4 */
        float iwl = 1.0f / 40.0f + (1.0f / 5.0f - 1.0f / 40.0f) * 96.0f / 127.0f;
        cb.lt[0] = 64.5f; cb.lt[1] = 96.5f; cb.lt[2] = A + B / (0.97f / iwl); cb.lt[3] = 4.0f;
    }
    cb.hz[0] = A + B / 5.0f; cb.hz[1] = A + B / 20.0f; /* Flimmerquelle vor (w 5) bzw. hinter (w 20) dem Boden (w ~6,1) */
    cbb = mkbuf(D3D11_BIND_CONSTANT_BUFFER, &cb, sizeof cb);
    if (!cs || !srv || !uav || !st || !cbb) { printf("FAIL: SBFX2 Ressourcen\n"); g_fail++; return; }
    ID3D11DeviceContext_CSSetShader(g_c, cs, NULL, 0);
    ID3D11DeviceContext_CSSetShaderResources(g_c, 0, 1, &srv);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(g_c, 0, 1, &uav, NULL);
    ID3D11DeviceContext_CSSetConstantBuffers(g_c, 0, 1, &cbb);
    ID3D11DeviceContext_Dispatch(g_c, 12, 1, 1);
    ID3D11DeviceContext_CopyResource(g_c, (ID3D11Resource *)st, (ID3D11Resource *)ob);
    memset(res, 0, sizeof res);
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_c, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &m))) {
        memcpy(res, m.pData, sizeof res);
        ID3D11DeviceContext_Unmap(g_c, (ID3D11Resource *)st, 0);
    }
    if (!(res[0] > 0.4f)) { fail++; }                       /* Boden nahe am Licht */
    if (!(res[1] == 0.0f)) { fail++; }                      /* Wand ausserhalb des Radius */
    if (!(res[2] == 0.0f)) { fail++; }                      /* Himmel */
    if (!(res[3] > 0.0f && res[3] <= 0.85f)) { fail++; }    /* Nebel naher Boden */
    if (!(res[4] >= 0.0f && res[4] < res[3])) { fail++; }   /* Wandoberkante weniger als naher Boden */
    if (!(res[5] >= 0.0f && res[5] <= 0.85f)) { fail++; }   /* Himmel begrenzt */
    if (!(res[6] > 0.3f)) { fail++; }                       /* Strahlen nahe am Himmel */
    if (!(res[7] == 0.0f)) { fail++; }                      /* ohne Himmel auf dem Weg */
    if (!(res[8] < 0.01f)) { fail++; }                      /* Glas Mitte */
    if (!(res[9] > 0.3f)) { fail++; }                       /* Glas Ecke */
    if (!(res[10] > 0.4f)) { fail++; }                      /* Flimmern vor der Szene */
    if (!(res[11] == 0.0f)) { fail++; }                     /* Quelle hinter der Szene */
    printf("%s SBFX2: licht boden=%.3f wand=%.3f himmel=%.3f nebel nah=%.3f wand=%.3f himmel=%.3f strahlen=%.3f/%.3f "
           "glas=%.3f/%.3f flimmern=%.3f/%.3f\n", fail ? "FAIL" : "OK  ", res[0], res[1], res[2], res[3], res[4], res[5],
           res[6], res[7], res[8], res[9], res[10], res[11]);
    g_fail += fail;
    ID3D11DeviceContext_CSSetShader(g_c, NULL, NULL, 0);
    { ID3D11UnorderedAccessView *nu = NULL; ID3D11ShaderResourceView *ns = NULL;
      ID3D11DeviceContext_CSSetUnorderedAccessViews(g_c, 0, 1, &nu, NULL);
      ID3D11DeviceContext_CSSetShaderResources(g_c, 0, 1, &ns); }
    ID3D11Buffer_Release(cbb); ID3D11UnorderedAccessView_Release(uav); ID3D11ShaderResourceView_Release(srv);
    ID3D11Texture2D_Release(t); ID3D11Buffer_Release((ID3D11Buffer *)ob); ID3D11Buffer_Release((ID3D11Buffer *)st);
    ID3D11ComputeShader_Release(cs);
}

static void test_sblook(void)
{
    unsigned char m[8], c[8];
    const sblook_site_t *a = &kSBLOOK_SITES[0], *b = &kSBLOOK_SITES[1];
    int fail = 0, n = 0;
    /* Schalter: aus -> keine Bits; an -> Maske (nur Bits 1/2) */
    n++; if (sblook_bits(0, 3) != 0u) { fail++; }
    n++; if (sblook_bits(1, 3) != 3u) { fail++; }
    n++; if (sblook_bits(1, 1) != SBLOOK_BLOOM_MAIN) { fail++; }
    n++; if (sblook_bits(1, 0xFF) != 7u) { fail++; }
    n++; if (sblook_bits(1, 7) & ~SBLOOK_ALL) { fail++; }
    n++; if (!(sblook_bits(1, 7) & SBLOOK_BLOOM_BOOST) || (sblook_bits(1, 3) & SBLOOK_BLOOM_BOOST)) { fail++; } /* Bit 4 = Bloom-Verstaerkung */
    n++; if (sblook_bits(0, 7) != 0u) { fail++; }
    /* Originalbytes: an -> patchen, aus -> nichts */
    memcpy(m, a->expect, 8);
    n++; if (sblook_site_action(a, m, 3u) != 1) { fail++; }
    n++; if (sblook_site_action(a, m, 0u) != 0) { fail++; }
    n++; if (sblook_site_action(a, m, SBLOOK_BLOOM_CAM) != 0) { fail++; } /* fremdes Bit */
    /* gepatcht (JZ -> JMP, Rest gleich): an -> nichts, aus -> zurueck */
    memcpy(m, a->patch, a->plen);
    n++; if (sblook_site_state(a, m) != 1) { fail++; }
    n++; if (sblook_site_action(a, m, 3u) != 0) { fail++; }
    n++; if (sblook_site_action(a, m, 0u) != 2) { fail++; }
    n++; if (m[0] != 0xEB || a->patch[0] != 0xEB || a->expect[0] != 0x74) { fail++; }
    /* fremde Bytes (anderes Abbild) -> verweigert, auch wenn nur der Rest abweicht */
    memcpy(c, a->expect, 8); c[3] = 0x36;
    n++; if (sblook_site_action(a, c, 3u) != -1) { fail++; }
    c[0] = 0xEB;
    n++; if (sblook_site_action(a, c, 0u) != -1) { fail++; }
    /* Lock-On-Kamera: JNZ 75 07 + CALL -> 2x NOP */
    memset(c, 0, 8); c[0] = 0x75; c[1] = 0x07; c[2] = 0xE8;
    n++; if (sblook_site_action(b, c, SBLOOK_BLOOM_CAM) != 1) { fail++; }
    n++; if (sblook_site_action(b, c, SBLOOK_BLOOM_MAIN) != 0) { fail++; }
    c[0] = 0x90; c[1] = 0x90;
    n++; if (sblook_site_action(b, c, 0u) != 2) { fail++; }
    n++; if (a->va != 0x29712u || b->va != 0x298BBu) { fail++; }
    printf("SBLOOK (W459): %d Faelle (Schalter/Maske, patchen, zuruecksetzen, fremde Bytes verweigert, Lock-On-Kamera): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W507 LOC-BLOOM-LAG (#107): Nachlauf des spieleigenen Bloom (render_bloomlag.h) ----------
 * Modell des Spiels je Bild: B = B * (1 - a) + G (Abkling-Quad SRCALPHA/INVSRCALPHA, dann additiv ONE/ONE).
 * Fix: a' = 1 - (1 - a)^k, G * c mit c = a'/a. Geprueft: Klassen/Schalter, gleiches Gleichgewicht, schnellerer
 * Uebergang (Boden -> Himmel), auch mit 8-Bit-Ziel (Rundung wie UNORM-Blend). */
static float bl_step8(float b, float g, float a)
{
    float v = b * (1.0f - a) + g; /* Blend in float, Ablage gerundet in 8 Bit (UNORM) */
    if (v > 1.0f) { v = 1.0f; }
    return floorf(v * 255.0f + 0.5f) / 255.0f;
}

/* Bilder bis 90 % des Wegs von b0 zum Gleichgewicht G/a (8 Bit: mindestens 2,5/255 Toleranz), 999 = nie;
 * *end = Wert nach 200 Bildern. */
static int bl_settle(float b0, float g, float a, int k, int q8, float *end)
{
    float ak = bloomlag_alpha(a, k), c = bloomlag_comp(a, k), b = b0, bt = g / a;
    float tol = 0.1f * fabsf(b0 - bt);
    int n, n90 = 999;
    if (bt > 1.0f) { bt = 1.0f; }
    if (q8 && tol < 2.5f / 255.0f) { tol = 2.5f / 255.0f; }
    for (n = 1; n <= 200; n++) {
        b = q8 ? bl_step8(b, g * c, ak) : b * (1.0f - ak) + g * c;
        if (n90 == 999 && fabsf(b - bt) <= tol) { n90 = n; }
    }
    *end = b;
    return n90;
}

static void test_bloomlag(void)
{
    int fail = 0, n = 0, q, ia;
    static const unsigned kA8[2] = { 20u, 45u }; /* Mission 0x14, Zustand 0x2D (FUN_00020FA0) */
    /* Klassen: nur LoC, Ziel <= 32^2, Blend an, SRCALPHA/INVSRCALPHA bzw. ONE/ONE */
    n++; if (bloomlag_class(1, 14, 14, 1, 5, 6) != BLOOMLAG_DECAY) { fail++; }
    n++; if (bloomlag_class(1, 14, 14, 1, 2, 2) != BLOOMLAG_ADD) { fail++; }
    n++; if (bloomlag_class(1, 9, 9, 1, 5, 6) != BLOOMLAG_DECAY) { fail++; }   /* Lock-On-Kamera */
    n++; if (bloomlag_class(0, 14, 14, 1, 5, 6) != 0u) { fail++; }             /* SB */
    n++; if (bloomlag_class(1, 512, 512, 1, 2, 2) != 0u) { fail++; }           /* Welt-RT */
    n++; if (bloomlag_class(1, 256, 256, 1, 5, 6) != 0u) { fail++; }           /* Glow-Ziel */
    n++; if (bloomlag_class(1, 14, 14, 0, 5, 6) != 0u) { fail++; }             /* Blend aus */
    n++; if (bloomlag_class(1, 14, 14, 1, 2, 1) != 0u) { fail++; }             /* ONE/ZERO */
    n++; if (bloomlag_class(1, 0, 0, 1, 2, 2) != 0u) { fail++; }
    /* Schalter: nur mit Enhanced-Bloom; Original (100/0) bleibt 1 */
    n++; if (bloomlag_k(1, 4, 100, 0) != 1) { fail++; }
    n++; if (bloomlag_k(1, 4, 130, 20) != 4) { fail++; }                      /* Enhanced */
    n++; if (bloomlag_k(1, 4, 150, 20) != 4) { fail++; }                      /* Vivid */
    n++; if (bloomlag_k(1, 4, 100, 20) != 4) { fail++; }                      /* nur Schwelle */
    n++; if (bloomlag_k(1, 0, 130, 20) != 1 || bloomlag_k(1, 1, 130, 20) != 1) { fail++; }
    n++; if (bloomlag_k(1, 99, 130, 20) != BLOOMLAG_KMAX) { fail++; }
    n++; if (bloomlag_k(0, 4, 130, 20) != 1) { fail++; }                      /* SB */
    n++; if (bloomlag_a(0) != 0.0f || bloomlag_a(300) != 0.0f || fabsf(bloomlag_a(20) - 20.0f / 255.0f) > 1e-6f) { fail++; } /* 0 = Original lassen */
    n++; if (fabsf(bloomlag_comp(0.1f, 1) - 1.0f) > 1e-6f || fabsf(bloomlag_alpha(0.1f, 1) - 0.1f) > 1e-6f) { fail++; }
    /* Uebergang Boden -> Himmel (Kanal B: Boden 0,06, Himmel 0,28 im Bloom, Messwerte W507 E2) und zurueck,
     * float und 8 Bit: Gleichgewicht gleich, 90 %-Zeit Original >= 25 Bilder, k = 4 <= 8 Bilder */
    for (ia = 0; ia < 2; ia++) {
        float a = bloomlag_a(kA8[ia]);
        for (q = 0; q < 2; q++) {
            int dir;
            for (dir = 0; dir < 2; dir++) {
                float b0 = dir ? 0.28f : 0.06f, s1 = dir ? 0.06f : 0.28f, g = s1 * a, e1, e4;
                int n1 = bl_settle(b0, g, a, 1, q, &e1), n4 = bl_settle(b0, g, a, 4, q, &e4);
                /* float: gleiches Gleichgewicht; 8 Bit: Rest beim Gleichgewicht G/a hoechstens 2,5/255 und nie
                 * groesser als im Original (das 8-Bit-Abklingen bleibt mit a = 20/255 bis zu ~6/255 haengen) */
                n++; if (!q && fabsf(e1 - e4) > 1e-3f) { fail++; printf("  BLOOMLAG Gleichgewicht a=%u: %.4f vs %.4f\n", kA8[ia], e1, e4); }
                n++; if (q && (fabsf(e4 - s1) > 2.5f / 255.0f || fabsf(e4 - s1) > fabsf(e1 - s1) + 0.5f / 255.0f)) {
                    fail++; printf("  BLOOMLAG 8 Bit a=%u dir=%d: Original %.4f, k=4 %.4f, Soll %.4f\n", kA8[ia], dir, e1, e4, s1); }
                n++; if (ia == 0 && (n1 < 25 || n4 < 1 || n4 > 8)) { fail++; printf("  BLOOMLAG 90%%-Zeit a=%u q=%d dir=%d: k1=%d k4=%d\n", kA8[ia], q, dir, n1, n4); }
                n++; if (ia == 1 && (n4 < 1 || n4 * 3 > n1 + 2)) { fail++; printf("  BLOOMLAG 90%%-Zeit a=%u q=%d dir=%d: k1=%d k4=%d\n", kA8[ia], q, dir, n1, n4); }
            }
        }
    }
    /* Saettigung: wo c*G klemmt, war das Original ebenfalls gesaettigt (8 Bit) */
    {
        float a = bloomlag_a(20u), e1, e4;
        (void)bl_settle(0.0f, 0.5f, a, 1, 1, &e1);
        (void)bl_settle(0.0f, 0.5f, a, 4, 1, &e4);
        n++; if (e1 < 0.999f || e4 < 0.999f) { fail++; }
    }
    printf("BLOOMLAG (W507): %d Faelle (Klassen, Schalter nur Enhanced-Bloom, Gleichgewicht, 90 %%-Zeit Original/k=4, 8 Bit, Saettigung): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W620 CAM-W4 R6: Bloom-Historie je gezeigtem Bild (render_bloomlag.h) ----------
 * Schritt ueber die Zeit seit dem letzten Bild, je Bild = Tick-Schritt nach einem Tick, Gleichgewicht, Zeitkonstante; F4-Modell
 * (Saegezahn des alten Bruchteil-Wegs W583 gegen gleichmaessige Schritte R6). Ersetzt BLOOMFRAC. */
/* Laufendes Mittel je gezeigtem Bild: Schritt s (Ticks), Glow g, a/k wie im Spiel; float (Historie R16F). */
static float bh_step(float b, float g, float a, float k, float s)
{
    float c, al = bloomlag_step(a, k * s, &c);
    return b * (1.0f - al) + g * c;
}

/* W625 (#169) Langzeitmodell der R6-Kette wie auf der GPU: H (16 Bit UNORM) je Bild mit dem Glow des Bilds, G (8 Bit,
 * Spielziel) und E (16 Bit) je Tick mit dem Spiel-Schritt, gezeigt S = H + (G - E) (8 Bit); Referenz B = Spiel (8 Bit je
 * Tick). Je Blend-Draw Ablage gerundet und auf 0..1 geklemmt. LoC: Abkling-Quad, dann additiv. */
static float bhl_q(float v, float m)
{
    if (v < 0.0f) { v = 0.0f; }
    if (v > 1.0f) { v = 1.0f; }
    return floorf(v * m + 0.5f) / m;
}
static float bhl_tick(float b, float g, float a, float k, float m) /* ein Spiel-Schritt (W507 k) */
{
    float c, al = bloomlag_step(a, k, &c);
    b = bhl_q(b * (1.0f - al), m);
    return bhl_q(b + g * c, m);
}
/* Glow zur Zeit x (Ticks): Art 0 konstant, 1 langsam wandernd (Drehen), 2 Sprung Boden <-> Himmel alle 150 Ticks,
 * 3 hell (Saettigung), 4 dunkel (8-Bit-Hysterese). */
static float bhl_glow(int art, float a, double x)
{
    switch (art) {
    case 0: return 0.20f * a;
    case 1: return (0.18f + 0.12f * (float)sin(x * 0.05) + 0.04f * (float)sin(x * 0.71)) * a;
    case 2: return (((int)(x / 150.0)) & 1 ? 0.28f : 0.06f) * a;
    case 3: return 1.6f * a;
    default: return 0.012f * a;
    }
}
static int bhl_nodecay; /* Gegenprobe: H ohne Abkling-Schritt (Aufschaukeln muss auffallen) */
/* Lauf ueber nt Ticks mit K Bildern je Tick (jit: Bildzeiten ungleich, drop: jedes drop-te Bild geht verloren - die
 * Aufzeichnung war verworfen, die CPU-Seite rechnet weiter); Rueckgabe: Mittel S und B je Haelfte (8-Bit-Stufen). */
static void bhl_run(int art, float a, float k, int K, int nt, int jit, int drop, double ms[2], double mb[2])
{
    float H, G, E, B, ts[8];
    int N, j, fr = 0, ns[2] = { 0, 0 }, nb[2] = { 0, 0 };
    ms[0] = ms[1] = mb[0] = mb[1] = 0.0;
    H = E = B = G = bhl_q(bhl_glow(art, a, 0.0) / a, 255.0f);
    for (N = 1; N <= nt; N++) {
        int half = N > nt / 2, ticked = 0;
        B = bhl_tick(B, bhl_glow(art, a, (double)N), a, k, 255.0f);
        mb[half] += B; nb[half]++;
        ts[0] = 0.0f; /* letztes Bild des Vorticks bei t = 1 */
        for (j = 1; j <= K; j++) {
            ts[j] = (float)j / (float)K;
            if (jit && j < K) { ts[j] += (float)(((N * 7 + j * 13) % 5) - 2) * 0.02f; } /* +-0,04 Tick Bildtakt */
        }
        for (j = 1; j <= K; j++) {
            float t = ts[j], s = ts[j] - ts[j - 1], c, al, g;
            fr++;
            if (drop && fr % drop == 0) { ticked = 1; continue; } /* Aufzeichnung verworfen: kein GPU-Schritt (H verliert die
                                                                 * Zeit, im ersten Bild des Ticks auch G/E den Tick) */
            g = bhl_glow(art, a, (double)(N - 1) + t);
            al = bloomlag_step(a, k * s, &c);
            if (!bhl_nodecay) { H = bhl_q(H * (1.0f - al), 65535.0f); }
            H = bhl_q(H + g * c, 65535.0f);
            if (!ticked) { G = bhl_tick(G, g, a, k, 255.0f); E = bhl_tick(E, g, a, k, 65535.0f); ticked = 1; }
            ms[half] += bhl_q(H + G - E, 255.0f); ns[half]++;
        }
    }
    for (j = 0; j < 2; j++) { ms[j] = ms[j] * 255.0 / (ns[j] ? ns[j] : 1); mb[j] = mb[j] * 255.0 / (nb[j] ? nb[j] : 1); }
}
static void bh_long(int *pn, int *pf)
{
    static const int kK[3] = { 6, 3, 2 }; /* 120 / 60 / 40 FPS */
    const float a = bloomlag_a(20u);
    int art, ik, iK, v, n = 0, fail = 0;
    for (art = 0; art < 5; art++) {
        for (ik = 0; ik < 2; ik++) {
            for (iK = 0; iK < 3; iK++) {
                for (v = 0; v < 3; v++) { /* 0 gleichmaessig, 1 Bildtakt-Jitter, 2 verworfene Aufzeichnungen */
                    double ms[2], mb[2], d0, d1, tol;
                    const int K = kK[iK], nt = 10000 / K + 300;
                    bhl_run(art, a, ik ? 4.0f : 1.0f, K, nt, v == 1, v == 2 ? 7 : 0, ms, mb);
                    d0 = ms[0] - mb[0]; d1 = ms[1] - mb[1];
                    tol = 0.02 * mb[1] + 1.0; /* 2 % + 1 Stufe (8-Bit-Hysterese des Spiels und der Nachbildung) */
                    n++;
                    if (fabs(d1) > tol || fabs(d1 - d0) > 0.5 + 0.01 * mb[1]) {
                        fail++;
                        printf("  BLOOMHIST lang art=%d k=%d K=%d v=%d: gezeigt %.2f/%.2f, Spiel %.2f/%.2f\n", art, ik ? 4 : 1,
                               K, v, ms[0], ms[1], mb[0], mb[1]);
                    }
                }
            }
        }
    }
    { /* Gegenprobe: ohne Abklingen in H laeuft das gezeigte Bloom weg (Pruefung erkennt Aufschaukeln) */
        double ms[2], mb[2];
        bhl_nodecay = 1;
        bhl_run(1, a, 1.0f, 6, 2000, 0, 0, ms, mb);
        bhl_nodecay = 0;
        n++; if (!(ms[1] - mb[1] > 0.02 * mb[1] + 1.0)) { fail++; printf("  BLOOMHIST Gegenprobe ohne Abklingen nicht erkannt: %.2f vs %.2f\n", ms[1], mb[1]); }
    }
    *pn += n; *pf += fail;
}

static void test_bloomhist(void)
{
    int fail = 0, n = 0, f, K;
    const float a = bloomlag_a(20u);
    float c;
    /* Regeln */
    n++; if (bloomlag_step(a, 0.0f, &c) != 0.0f || c != 0.0f) { fail++; }                 /* kein Schritt */
    n++; if (fabsf(bloomlag_step(a, 1.0f, &c) - a) > 1e-6f || fabsf(c - 1.0f) > 1e-5f) { fail++; } /* ein Tick = Spiel */
    n++; if (fabsf(bloomlag_step(a, 4.0f, &c) - bloomlag_alpha(a, 4)) > 1e-6f) { fail++; } /* W507 k = 4 */
    n++; if (bloomlag_step(0.0f, 1.0f, &c) != 0.0f || bloomlag_step(1.0f, 1.0f, &c) != 0.0f) { fail++; }
    n++; if (fabsf(bloomlag_span(10u, 0.5f, 10u, 0.75f) - 0.25f) > 1e-6f) { fail++; }     /* gleiche Liste */
    n++; if (fabsf(bloomlag_span(10u, 0.84f, 11u, 0.01f) - 0.17f) > 1e-5f) { fail++; }    /* Tickwechsel */
    n++; if (bloomlag_span(10u, 0.5f, 10u, 0.5f) != 0.0f) { fail++; }                     /* dasselbe Bild */
    n++; if (bloomlag_span(10u, 0.5f, 10u, 0.3f) != 0.0f) { fail++; }                     /* rueckwaerts: halten */
    n++; if (bloomlag_span(10u, 0.5f, 12u, 0.5f) >= 0.0f || bloomlag_span(10u, 0.5f, 9u, 0.5f) >= 0.0f) { fail++; } /* Luecke */
    n++; if (bloomlag_class_sb(20, 20, 1, 5, 6) != BLOOMLAG_DECAY || bloomlag_class_sb(6, 6, 1, 5, 6) != BLOOMLAG_DECAY) { fail++; }
    n++; if (bloomlag_class_sb(64, 64, 1, 5, 6) || bloomlag_class_sb(20, 20, 0, 5, 6) || bloomlag_class_sb(20, 20, 1, 2, 2)) { fail++; }
    /* Je Bild K Schritte (120 FPS: LoC K = 6, SB K = 4; 60 FPS: 3/2): nach einem Tick genau der Tick-Schritt, gleiches
     * Gleichgewicht, gleiche Zeitkonstante (90 %-Zeit in Ticks gleich +- 1 Bild), fuer k = 1 und 4. */
    for (K = 2; K <= 6; K++) {
        int ik;
        for (ik = 0; ik < 2; ik++) {
            const float k = ik ? 4.0f : 1.0f, g = 0.02f;
            float bt = 0.0f, bf = 0.0f, tick = 0.0f, fr = 0.0f, eq = g / a;
            int t90 = -1, f90 = -1;
            for (f = 1; f <= 200 * K; f++) {
                bf = bh_step(bf, g, a, k, 1.0f / (float)K);
                if (f % K == 0) {
                    bt = bh_step(bt, g, a, k, 1.0f);
                    if (t90 < 0 && bt >= 0.9f * eq) { t90 = f; }
                    if (f == K) { tick = bt; fr = bf; }
                }
                if (f90 < 0 && bf >= 0.9f * eq) { f90 = f; }
            }
            n++; if (fabsf(fr - tick) > 0.03f * tick) { fail++; printf("  BLOOMHIST K=%d k=%.0f ein Tick: %.5f vs %.5f\n", K, k, fr, tick); }
            n++; if (fabsf(bf - eq) > 1e-3f * eq || fabsf(bt - eq) > 1e-3f * eq) { fail++; printf("  BLOOMHIST K=%d Gleichgewicht\n", K); }
            n++; if (t90 < 0 || f90 < 0 || f90 > t90 || f90 < t90 - K) { fail++; printf("  BLOOMHIST K=%d k=%.0f 90%%: Bild %d, Tick %d\n", K, k, f90, t90); }
        }
    }
    /* F4-Modell: Glow folgt der angezeigten Kamera (je Bild), der Spielstand B(N) der Spielkamera (einen Bruchteil
     * zurueck). Tick-Weg (W583: ab B(N-1) mit dem Bruchteil, am Tickwechsel Spielstand) -> Saegezahn; je Bild (R6)
     * -> gleichmaessige Schritte. Mass wie cam_check sky: |dB| Tickwechsel / Zwischenschritt. */
    {
        const int KK = 6;
        const float k = 4.0f;
        float g[1300], game = 0.0f, hist = 0.0f, prev583 = 0.0f, prevR6 = 0.0f;
        double st583[2] = { 0, 0 }, stR6[2] = { 0, 0 };
        int nn[2] = { 0, 0 }, N;
        for (f = 0; f < 1300; f++) { g[f] = 0.02f + 0.015f * sinf((float)f * 0.08f); } /* Drehen: Glow wandert */
        for (N = 1; N < 200; N++) {
            int j;
            float bN1 = game;
            game = bh_step(game, g[N * KK - 13 > 0 ? N * KK - 13 : 0], a, k, 1.0f); /* Spielkamera 2 Ticks hinter der angezeigten */
            for (j = 0; j < KK; j++) {
                float t = (float)j / (float)KK + 0.01f, kt, cf, b583, bR6;
                int fi = (N - 1) * KK + j, tw = (j == 0);
                kt = k * t; (void)bloomlag_step(a, kt, &cf); /* W583: Bruchteil ab B(N-1) */
                b583 = bN1 * powf(1.0f - a, kt) + g[fi] * cf;
                hist = bh_step(hist, g[fi], a, k, 1.0f / (float)KK);
                bR6 = hist;
                if (N > 20) {
                    st583[tw] += fabs(b583 - prev583); stR6[tw] += fabs(bR6 - prevR6); nn[tw]++;
                }
                prev583 = b583; prevR6 = bR6;
            }
        }
        {
            double r583 = (st583[1] / nn[1]) / (st583[0] / nn[0]), rR6 = (stR6[1] / nn[1]) / (stR6[0] / nn[0]);
            printf("  BLOOMHIST Modell F4 (k=4, 6 Bilder/Tick): Tick/Zw W583 %.2f, R6 %.2f\n", r583, rR6);
            n++; if (!(r583 > 1.3)) { fail++; }
            n++; if (!(rR6 < 1.1)) { fail++; }
        }
    }
    bh_long(&n, &fail); /* W625 (#169): Langzeit/Drift mit 8-Bit-Nachbildung */
    printf("BLOOMHIST (W620 R6): %d Faelle (Schritt/Spanne/SB-Klasse, je Bild = Tick-Schritt, Gleichgewicht, Zeitkonstante, F4-Modell, Langzeit 8 Bit): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W781 LOC-HALO-LAG: Umprojektion der Bloom-Historie mit der Kameradrehung (render_bloomlag.h) ----------
 * Kamera VP = View * Proj (Zeilenvektor, D3D-Projektion), Gier psi / Nicken th, Auge e. Pruefung: gleiche Kamera = Einheit;
 * Drehung: Fernpunkte landen im Vorbild genau dort, wo die vorige Kamera sie zeigte; reine Verschiebung des Auges = Einheit;
 * Schnitt (90 Grad) und singulaere Matrix = nicht umprojizieren. Modell 1D: Schein eines Objekts bei gleichmaessigem Schwenk,
 * Versatz Schwerpunkt Historie gegen Objekt (Texel) ohne/mit Umprojektion (Catmull-Rom wie der PS). */
static void st_rp_vp(double M[16], double psi, double th, const double e[3])
{
    double f[3] = { sin(psi) * cos(th), sin(th), cos(psi) * cos(th) }, r[3] = { cos(psi), 0.0, -sin(psi) }, u[3], V[16], P[16];
    const double sx = 1.0 / tan(0.6), sy = sx * 4.0 / 3.0, zn = 1.0, zf = 5000.0;
    int i, j, k;
    u[0] = f[1] * r[2] - f[2] * r[1]; u[1] = f[2] * r[0] - f[0] * r[2]; u[2] = f[0] * r[1] - f[1] * r[0];
    memset(V, 0, sizeof V); memset(P, 0, sizeof P);
    for (i = 0; i < 3; i++) { V[4 * i + 0] = r[i]; V[4 * i + 1] = u[i]; V[4 * i + 2] = f[i]; }
    V[12] = -(e[0] * r[0] + e[1] * r[1] + e[2] * r[2]); V[13] = -(e[0] * u[0] + e[1] * u[1] + e[2] * u[2]);
    V[14] = -(e[0] * f[0] + e[1] * f[1] + e[2] * f[2]); V[15] = 1.0;
    P[0] = sx; P[5] = sy; P[10] = zf / (zf - zn); P[11] = 1.0; P[14] = -zn * zf / (zf - zn);
    for (i = 0; i < 4; i++) { for (j = 0; j < 4; j++) { double s = 0; for (k = 0; k < 4; k++) { s += V[4 * i + k] * P[4 * k + j]; } M[4 * i + j] = s; } }
}
static int st_rp_ndc(const double M[16], const double p[3], float *x, float *y)
{
    double c[4];
    int j;
    for (j = 0; j < 4; j++) { c[j] = p[0] * M[j] + p[1] * M[4 + j] + p[2] * M[8 + j] + M[12 + j]; }
    if (!(c[3] > 1e-9)) { return 0; }
    *x = (float)(c[0] / c[3]); *y = (float)(c[1] / c[3]);
    return 1;
}
static float st_rp_cr(const float *h, int n, float s) /* Catmull-Rom wie PS 2, Rand geklemmt */
{
    int b = (int)floorf(s), j;
    float f = s - (float)b, w[4], r = 0.0f;
    w[0] = f * (-0.5f + f * (1.0f - 0.5f * f)); w[1] = 1.0f + f * f * (-2.5f + 1.5f * f);
    w[2] = f * (0.5f + f * (2.0f - 1.5f * f)); w[3] = f * f * (-0.5f + 0.5f * f);
    for (j = 0; j < 4; j++) { int q = b - 1 + j; q = q < 0 ? 0 : (q >= n ? n - 1 : q); r += w[j] * h[q]; }
    return r < 0.0f ? 0.0f : r;
}
static void test_bloomreproj(void)
{
    int fail = 0, n = 0, i, rp;
    double Vp[16], Vc[16], e0[3] = { 10.0, 2.0, -30.0 }, e1[3] = { 14.0, 2.5, -21.0 }, Z[16];
    float h[9], x, y, xp, yp, xq, yq, emax;
    static const double kD[5][3] = { { 0, 0, 1 }, { 0.3, 0.1, 1 }, { -0.4, -0.2, 1 }, { 0.2, -0.3, 1 }, { -0.1, 0.35, 1 } };
    /* gleiche Kamera */
    st_rp_vp(Vc, 0.4, 0.05, e0);
    n++; if (!bloomlag_reproj(Vc, Vc, h)) { fail++; }
    n++; if (!bloomlag_rp_map(h, 0.3f, -0.7f, &x, &y) || fabsf(x - 0.3f) > 1e-5f || fabsf(y + 0.7f) > 1e-5f) { fail++; }
    /* Drehung (Gier 3 Grad, Nicken 1 Grad) mit Augenweg: Fernpunkte */
    for (rp = 0; rp < 2; rp++) {
        st_rp_vp(Vp, 0.4, 0.05, e0);
        st_rp_vp(Vc, 0.4 + (rp ? -0.0524 : 0.0524), 0.05 + 0.0175, rp ? e1 : e0);
        n++; if (!bloomlag_reproj(Vp, Vc, h)) { fail++; continue; }
        emax = 0.0f;
        for (i = 0; i < 5; i++) {
            double p[3];
            p[0] = e0[0] + 1e6 * (kD[i][0] * cos(0.4) + kD[i][2] * sin(0.4)); p[1] = e0[1] + 1e6 * kD[i][1];
            p[2] = e0[2] + 1e6 * (-kD[i][0] * sin(0.4) + kD[i][2] * cos(0.4));
            if (!st_rp_ndc(Vc, p, &x, &y) || !st_rp_ndc(Vp, p, &xp, &yp)) { continue; }
            if (!bloomlag_rp_map(h, x, y, &xq, &yq)) { emax = 9.0f; continue; }
            emax = fmaxf(emax, fmaxf(fabsf(xq - xp), fabsf(yq - yp)));
        }
        n++; if (emax > 1e-3f) { fail++; printf("  BLOOMRP Drehung%s: Fehler %.5f NDC\n", rp ? " + Augenweg" : "", emax); }
    }
    /* reine Verschiebung des Auges = Einheit (Fernpunkte bleiben stehen) */
    st_rp_vp(Vp, 0.4, 0.05, e0); st_rp_vp(Vc, 0.4, 0.05, e1);
    n++; if (!bloomlag_reproj(Vp, Vc, h) || !bloomlag_rp_map(h, -0.5f, 0.25f, &x, &y) || fabsf(x + 0.5f) > 1e-5f || fabsf(y - 0.25f) > 1e-5f) { fail++; }
    /* Schnitt (90 Grad) und singulaer */
    st_rp_vp(Vc, 0.4 + 1.5708, 0.05, e0);
    n++; if (bloomlag_reproj(Vp, Vc, h)) { fail++; }
    memset(Z, 0, sizeof Z);
    n++; if (bloomlag_reproj(Z, Vc, h) || bloomlag_reproj(Vp, Z, h)) { fail++; }
    /* Modell 1D (14 Texel): Objekt-Schein wandert mit v Texel je Bild, Historie B = B (1 - a') + G (Gleichgewicht G / a'),
     * Enhanced a' = 1 - (1 - 20/255)^4 je Tick, 6 Bilder je Tick. Versatz = Schwerpunkt(B) - Schwerpunkt(G). */
    {
        const int N = 14, KK = 6;
        const float a1 = bloomlag_alpha(bloomlag_a(20u), 4), af = 1.0f - powf(1.0f - a1, 1.0f / (float)KK), v = 0.06f;
        float off[2];
        for (rp = 0; rp < 2; rp++) {
            float B[14], T[14], G[14], pos = 3.0f, sb = 0, sg = 0, wb = 0, wg = 0;
            int f, q;
            memset(B, 0, sizeof B);
            for (f = 0; f < 120; f++) {
                pos += v;
                for (q = 0; q < N; q++) { float d = ((float)q + 0.5f - pos) / 1.2f; G[q] = expf(-d * d); }
                if (rp) { for (q = 0; q < N; q++) { T[q] = st_rp_cr(B, N, (float)q - v); } memcpy(B, T, sizeof B); }
                for (q = 0; q < N; q++) { B[q] = B[q] * (1.0f - af) + G[q] * af; }
            }
            for (q = 0; q < N; q++) { sb += B[q] * ((float)q + 0.5f); wb += B[q]; sg += G[q] * ((float)q + 0.5f); wg += G[q]; }
            off[rp] = sb / wb - sg / wg;
        }
        printf("  BLOOMRP Modell 1D (Enhanced, 120 FPS, %.2f Texel/Bild): Versatz Schein-Objekt ohne %.2f, mit Umprojektion %.2f Texel\n",
               v, off[0], off[1]);
        n++; if (!(off[0] < -0.8f)) { fail++; }        /* ohne: deutlich hinterher (~v (1 - af) / af) */
        n++; if (!(fabsf(off[1]) < 0.15f)) { fail++; } /* mit: am Objekt (Rest: Phasenfehler Catmull-Rom am scharfen Schein) */
    }
    printf("BLOOMRP (W781): %d Faelle (Einheit, Drehung, Augenweg, Schnitt, singulaer, Modell 1D Versatz): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W783 LOC-HALO-LAG-20: gemeinsame Regel bloomlag_cam_step (Zwischenbilder und Spielpfad 20 FPS) ----------
 * Zustand: erster Schritt ohne vorige Kamera, gleiche Kamera, Schritt ohne Kamera (danach kein Umprojizieren), on = 0 merkt
 * die Kamera trotzdem, Schnitt abgelehnt. Modell 20 FPS (Spielpfad): 14 Texel, 8-Bit-Ziel, je Spielbild ein Abklingschritt
 * a' (Enhanced k = 4), Kamera dreht 0,0352 rad je Tick (~40 Grad/s), Fernpunkt-Schein; Umprojektion ueber die echte Kamera-
 * Homographie (bloomlag_cam_step + Catmull-Rom wie PS 2). Versatz Schwerpunkt Historie gegen Glow ohne/mit. */
static void test_bloomreproj20(void)
{
    int fail = 0, n = 0, rp, f, q;
    double V0[16], V1[16], V2[16], e0[3] = { 10.0, 2.0, -30.0 };
    float h[9], h2[9];
    bloomlag_cam_t st;
    st_rp_vp(V0, 0.40, 0.05, e0);
    st_rp_vp(V1, 0.43, 0.06, e0);
    st_rp_vp(V2, 0.43 + 1.5708, 0.06, e0);
    memset(&st, 0, sizeof st);
    n++; if (bloomlag_cam_step(&st, V0, 1, h) || !st.ok) { fail++; }             /* erster Schritt: keine vorige Kamera */
    n++; if (bloomlag_cam_step(&st, V0, 1, h)) { fail++; }                       /* gleiche Kamera: nichts zu tun */
    n++; if (!bloomlag_cam_step(&st, V1, 1, h) || !bloomlag_reproj(V0, V1, h2) || memcmp(h, h2, sizeof h)) { fail++; } /* Drehung */
    n++; if (bloomlag_cam_step(&st, NULL, 1, h) || st.ok) { fail++; }            /* Schritt ohne Kamera */
    n++; if (bloomlag_cam_step(&st, V0, 1, h) || !st.ok) { fail++; }             /* danach: Historie ohne Kamera */
    n++; if (bloomlag_cam_step(&st, V1, 0, h) || memcmp(st.V, V1, sizeof st.V)) { fail++; } /* on = 0: Kamera gemerkt */
    n++; if (bloomlag_cam_step(&st, V2, 1, h) || memcmp(st.V, V2, sizeof st.V)) { fail++; } /* Schnitt: abgelehnt, gemerkt */
    {
        const int N = 14;
        const float a1 = bloomlag_alpha(bloomlag_a(20u), 4);
        const double dpsi = 0.0352, pobj = 0.35;
        float off[2], vt = 0.0f;
        for (rp = 0; rp < 2; rp++) {
            float B[14], T[14], G[14], sb = 0, sg = 0, wb = 0, wg = 0, pos = 0.0f, pos0 = 0.0f;
            double p[3];
            memset(B, 0, sizeof B);
            memset(&st, 0, sizeof st);
            p[0] = e0[0] + 1e6 * sin(pobj); p[1] = e0[1] + 1e6 * sin(0.05); p[2] = e0[2] + 1e6 * cos(pobj);
            for (f = 0; f < 22; f++) {
                double V[16];
                float x = 0.0f, y = 0.0f;
                st_rp_vp(V, 0.0 + dpsi * f, 0.05, e0);
                if (!st_rp_ndc(V, p, &x, &y)) { fail++; break; }
                pos0 = pos; pos = (x + 1.0f) * 0.5f * (float)N;
                for (q = 0; q < N; q++) { float d = ((float)q + 0.5f - pos) / 1.2f; G[q] = 0.6f * expf(-d * d); }
                if (bloomlag_cam_step(&st, V, rp, h)) {
                    for (q = 0; q < N; q++) {
                        float xp = 0.0f, yp = 0.0f, nx = ((float)q + 0.5f) / (float)N * 2.0f - 1.0f;
                        T[q] = bloomlag_rp_map(h, nx, 0.0f, &xp, &yp) ? st_rp_cr(B, N, (xp + 1.0f) * 0.5f * (float)N - 0.5f) : B[q];
                    }
                    for (q = 0; q < N; q++) { B[q] = floorf(fminf(T[q], 1.0f) * 255.0f + 0.5f) / 255.0f; } /* 8-Bit-Ziel */
                }
                for (q = 0; q < N; q++) { B[q] = floorf((B[q] * (1.0f - a1) + G[q] * a1) * 255.0f + 0.5f) / 255.0f; }
            }
            vt = pos - pos0;
            for (q = 0; q < N; q++) { sb += B[q] * ((float)q + 0.5f); wb += B[q]; sg += G[q] * ((float)q + 0.5f); wg += G[q]; }
            off[rp] = wb > 0.0f ? sb / wb - sg / wg : 99.0f;
        }
        printf("  BLOOMRP20 Modell 1D (Spielpfad 20 FPS, 8 Bit, %.2f Texel/Tick): Versatz Schein-Objekt ohne %.2f, mit Umprojektion %.2f Texel\n",
               vt, off[0], off[1]);
        n++; if (!(fabsf(off[0]) > 0.6f)) { fail++; } /* ohne: ~ v (1 - a') / a' hinterher */
        n++; if (!(fabsf(off[1]) < 0.15f)) { fail++; } /* mit: am Objekt */
    }
    printf("BLOOMRP20 (W783): %d Faelle (Zustand erster Schritt/gleich/ohne Kamera/on=0/Schnitt, Modell 20 FPS Versatz): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W594 INTERP-ALL: Konstanten-Phase t und Positivliste (render_interp_audit.h) ----------
 * Registerregeln: gleich / interpolierbar / Ganzzahl-Bits / Sprung (Wrap, Vorzeichen). Phase t: t=0 -> N-1, t=1 -> N,
 * gehaltene Register exakt N, Flag-Register (PS 23) immer N. Kamera-Matrix, die sich je Tick um 2 Grad dreht: alle
 * Register interpolierbar, Zwischenbild-Matrix liegt zwischen den Ticks (Fehler gegen echte Drehung < 1e-3).
 * Positivliste: 'T' (springt im Spieltakt) ist fuer keine Kategorie/Eingabe erlaubt, alle anderen Status schon. */
static void test_interpaudit(void)
{
    int n = 0, fail = 0, k, in, st;
    float a[4] = { 0.5f, -1.0f, 2.0f, 1.0f }, b[4] = { 0.52f, -0.98f, 2.05f, 1.0f }, o[4];
    float w1[4] = { 0.95f, 0.0f, 0.0f, 0.0f }, w2[4] = { 0.05f, 0.0f, 0.0f, 0.0f };
    float s1[4] = { 1.0f, 0.0f, 0.0f, 0.0f }, s2[4] = { -1.0f, 0.0f, 0.0f, 0.0f };
    float i1[4], i2[4], nan4[4];
    unsigned u1[4] = { 3u, 0u, 0u, 0u }, u2[4] = { 5u, 0u, 0u, 0u }, un[4] = { 0x7FC00000u, 0u, 0u, 0u };
    memcpy(i1, u1, 16); memcpy(i2, u2, 16); memcpy(nan4, un, 16);
    n++; if (ia_reg_kind(a, a) != IA_R_SAME) { fail++; printf("  INTERPAUDIT gleich\n"); }
    n++; if (ia_reg_kind(a, b) != IA_R_LERP) { fail++; printf("  INTERPAUDIT klein\n"); }
    n++; if (ia_reg_kind(w1, w2) != IA_R_JUMP) { fail++; printf("  INTERPAUDIT Wrap\n"); }
    n++; if (ia_reg_kind(s1, s2) != IA_R_JUMP) { fail++; printf("  INTERPAUDIT Vorzeichen\n"); }
    n++; if (ia_reg_kind(i1, i2) != IA_R_INT) { fail++; printf("  INTERPAUDIT Ganzzahl\n"); }
    n++; if (ia_reg_kind(nan4, a) != IA_R_INT) { fail++; printf("  INTERPAUDIT NaN\n"); }
    n++; if (ia_reg_kind(i1, i1) != IA_R_SAME) { fail++; printf("  INTERPAUDIT Ganzzahl gleich\n"); }
    ia_reg_phase(o, a, b, 0.0f);
    n++; if (memcmp(o, a, 16) != 0) { fail++; printf("  INTERPAUDIT t=0\n"); }
    ia_reg_phase(o, a, b, 1.0f);
    for (k = 0; k < 4; k++) { n++; if (fabsf(o[k] - b[k]) > 1e-6f) { fail++; printf("  INTERPAUDIT t=1 k=%d\n", k); } }
    ia_reg_phase(o, a, b, 0.25f);
    for (k = 0; k < 4; k++) { n++; if (fabsf(o[k] - (a[k] + 0.25f * (b[k] - a[k]))) > 1e-6f) { fail++; } }
    ia_reg_phase(o, w1, w2, 0.5f);
    n++; if (memcmp(o, w2, 16) != 0) { fail++; printf("  INTERPAUDIT Wrap gehalten\n"); }
    { /* Fenster 32 Register: 0..3 Kamera (Drehung 2 Grad je Tick + Verschiebung), 23 Flags (immer N), 24 Wrap, Rest gleich */
        float wa[32 * 4], wb[32 * 4], wo[32 * 4];
        unsigned nl = 0, nh = 0, r;
        const double d2r = 3.14159265358979 / 180.0, y0 = 10.0 * d2r, y1 = 12.0 * d2r;
        int ret;
        for (r = 0; r < 32u * 4u; r++) { wa[r] = wb[r] = (float)(r % 7u) * 0.25f; }
        for (r = 0; r < 16u; r++) { wa[r] = wb[r] = (r == 5u || r == 15u) ? 1.0f : 0.0f; }
        wa[0] = (float)cos(y0); wa[2] = (float)-sin(y0); wa[8] = (float)sin(y0); wa[10] = (float)cos(y0);
        wb[0] = (float)cos(y1); wb[2] = (float)-sin(y1); wb[8] = (float)sin(y1); wb[10] = (float)cos(y1);
        wa[12] = 5.0f; wb[12] = 5.4f; /* Verschiebung */
        memcpy(&wa[23 * 4], u1, 16); memcpy(&wb[23 * 4], u2, 16);
        ret = ia_win_phase(wo, wa, wb, 32u, 0.5f, 23, &nl, &nh);
        n++; if (ret != 3 || nl != 3u || nh != 1u) { fail++; printf("  INTERPAUDIT Fenster ret=%d nl=%u nh=%u\n", ret, nl, nh); }
        n++; if (memcmp(&wo[23 * 4], &wb[23 * 4], 16) != 0) { fail++; printf("  INTERPAUDIT Flags\n"); }
        { /* Zwischenmatrix gegen echte Drehung um 11 Grad (Lerp der Eintraege: Fehler ~ 1 - cos 1 Grad) */
            const double ym = 11.0 * d2r;
            n++; if (fabs(wo[0] - cos(ym)) > 1e-3 || fabs(wo[8] - sin(ym)) > 1e-3 || fabs(wo[12] - 5.2) > 1e-5) {
                fail++; printf("  INTERPAUDIT Drehung %.5f %.5f\n", (double)wo[0], (double)wo[8]);
            }
        }
        for (r = 4u; r < 32u; r++) {
            if (r == 23u) { continue; }
            n++; if (memcmp(&wo[r * 4], &wb[r * 4], 16) != 0) { fail++; printf("  INTERPAUDIT unveraendert r=%u\n", r); break; }
        }
        /* W772: springt ein Register (hier Wrap in 24), ist die gleiche Belegung nicht belegt -> ganzes Fenster aus Tick N */
        memcpy(&wa[24 * 4], w1, 16); memcpy(&wb[24 * 4], w2, 16);
        ret = ia_win_phase(wo, wa, wb, 32u, 0.5f, 23, &nl, &nh);
        n++; if (ret != 2 || nl != 0u || memcmp(wo, wb, sizeof wo) != 0) { fail++; printf("  INTERPAUDIT W772 Wrap ret=%d nl=%u\n", ret, nl); }
        n++; if (!ia_win_jumps(wa, wb, 32u, 23, NULL)) { fail++; printf("  INTERPAUDIT W772 Sprung erkannt\n"); }
        { unsigned long long ex[4] = { 1ull << 24, 0, 0, 0 }; /* Register mit eigener Bildung (R4/W623) zaehlen nicht */
          n++; if (ia_win_jumps(wa, wb, 32u, 23, ex)) { fail++; printf("  INTERPAUDIT W772 Ausnahme\n"); } }
    }
    { /* W772 SB-SLIVER-FLASH: SB-Lichtliste (VS c7..c12, Lage/Farbe je Licht) um ein Licht verschoben, Werte aus dem Belegtick
       * (Test-Replay, Himmelskamera). Registerweise gepaart: Lage c7 zwischen zwei verschiedenen Lichtern, Farbe c8 aus N (Sprung)
       * -> Licht, das es in keinem Tick gab (Bodenblitz bei einem t). Regel: ganzes Fenster aus Tick N. */
        static const float la[6][4] = { { 621.05f, 12.5f, 374.9f, 1.0f }, { 4.4703e-08f, 2.2352e-08f, 6.5193e-09f, -2.0862e-07f },
                                        { 533.97f, 20.457f, 476.42f, 1.0f }, { 0.5f, 0.4f, 0.15f, 0.5f },
                                        { 69454.0f, 66708.0f, -27852.0f, 1.0f }, { 1.7575e+05f, -683.21f, 4.2957e+05f, -1.9686e+08f } };
        static const float lb[6][4] = { { 534.22f, 20.519f, 476.24f, 1.0f }, { 1.0f, 0.8f, 0.3f, 0.8f },
                                        { 789.3f, 81.0f, 660.0f, 1.0f }, { 1.0f, 0.8f, 0.3f, 0.8f },
                                        { 789.3f, 74.0f, 560.0f, 1.0f }, { 1.0f, 0.8f, 0.3f, 0.8f } };
        float lo[6 * 4];
        unsigned nl = 0, nh = 0;
        int ret;
        n++; if (ia_reg_kind(la[0], lb[0]) != IA_R_LERP || ia_reg_kind(la[1], lb[1]) != IA_R_JUMP) { fail++; printf("  INTERPAUDIT W772 Registerarten\n"); }
        ret = ia_win_phase(lo, &la[0][0], &lb[0][0], 6u, 0.6f, -1, &nl, &nh);
        n++; if (ret != 2 || nl != 0u || memcmp(lo, lb, sizeof lo) != 0) { fail++; printf("  INTERPAUDIT W772 Lichtliste ret=%d nl=%u nh=%u\n", ret, nl, nh); }
    }
    for (k = 0; k < IA_K_N; k++) {
        for (in = 0; in < IA_IN_N; in++) {
            for (st = 0; st < IA_S_N; st++) {
                n++; if (ia_allowed(k, in, st) != (st != IA_S_TAKT)) { fail++; printf("  INTERPAUDIT Positivliste %s/%s/%c\n", k_ia_kat[k], k_ia_in[in], k_ia_s[st]); }
            }
        }
    }
    printf("INTERPAUDIT (W594/W772): %d Faelle (Registerregeln, Phase t, Fenster mit Flags/Kamera, Sprung -> Fenster aus Tick N, Lichtliste, Positivliste): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W563 LOC-LIGHTS (#147): z-Versatz der P2-Erkennung (render_vsh_zadd.h) ----------
 * LoC-Effekt-Sprites (Cockpit-Lampen) addieren cK.xxxx auf oPos.z. Ohne Erweiterung (SB) nur zzzz wie bisher;
 * mit Erweiterung x/y/w als Komponente; Mischswizzles bleiben alter Pfad. Rechnung: Clip-z = DP4(z-Zeile) + c[comp]. */
static void test_vsh_zadd(void)
{
    int n = 0, fail = 0;
    const float c[4] = { 3.5f, -2.0f, 7.25f, 9.0f };
    const float row[4] = { 0.0f, -0.1822f, -0.9833f, 8.3594f }, v[4] = { 4.0f, -2.0f, 0.0f, 1.0f };
    float dz = row[0] * v[0] + row[1] * v[1] + row[2] * v[2] + row[3] * v[3];
    n++; if (vsh_zadd_comp(0xAAu, 0) != 2 || vsh_zadd_comp(0xAAu, 1) != 2) { fail++; }   /* zzzz immer */
    n++; if (vsh_zadd_comp(0x00u, 0) != -1 || vsh_zadd_comp(0x55u, 0) != -1 || vsh_zadd_comp(0xFFu, 0) != -1) { fail++; } /* SB: wie bisher */
    n++; if (vsh_zadd_comp(0x00u, 1) != 0 || vsh_zadd_comp(0x55u, 1) != 1 || vsh_zadd_comp(0xFFu, 1) != 3) { fail++; } /* LoC */
    n++; if (vsh_zadd_comp(0x1Bu, 1) != -1 || vsh_zadd_comp(0x0Au, 1) != -1) { fail++; } /* Identitaet/gemischt: alter Pfad */
    n++; if (vsh_zadd_value(c, 2) != 7.25f || vsh_zadd_value(c, 0) != 3.5f || vsh_zadd_value(c, 3) != 9.0f) { fail++; }
    n++; if (vsh_zadd_value(c, -1) != 7.25f) { fail++; } /* unbekannt: z wie bisher */
    n++; if (fabsf((dz + vsh_zadd_value(c, vsh_zadd_comp(0x00u, 1))) - (dz + 3.5f)) > 1e-6f) { fail++; }
    printf("VSHZADD (W563): %d Faelle (zzzz immer, xxxx/yyyy/wwww nur LoC, Mischswizzle alter Pfad, Wert je Komponente): %d Fehler\n",
           n, fail);
    g_fail += fail;
}

/* ---------- W509 DEBRIEF-BLOOM / W581 LOC-MENU-BLOOM: Szene der LoC-Nachbearbeitung nach dem Missionsende ----------
 * Lockstep-Maske steht im Debriefing noch; Cockpit-Szene nur, solange die Missionsschleife laeuft (Zaehler 0 oder
 * Abblende laeuft). Replay/Demo ohne Lockstep-Mission unveraendert. */
static void test_postscene(void)
{
    int n = 0, fail = 0;
    n++; if (lps_scene(1, 0u, 0u, 0u, 0u) != 1) { fail++; }       /* Mission laeuft */
    n++; if (lps_scene(1, 0u, 60u, 0u, 0u) != 1) { fail++; }      /* Laenge von der letzten Mission, Zaehler zurueckgesetzt */
    n++; if (lps_scene(1, 1u, 60u, 6u, 0u) != 1) { fail++; }      /* TIME UP: Abblende beginnt, Missionsbild */
    n++; if (lps_scene(1, 59u, 60u, 6u, 0u) != 1) { fail++; }     /* letztes Bild der Abblende */
    n++; if (lps_scene(1, 60u, 60u, 6u, 0u) != 0) { fail++; }     /* Schleife beendet -> Debriefing ohne Cockpit-Effekte */
    n++; if (lps_scene(1, 60u, 60u, 6u, 1u) != 0) { fail++; }     /* auch mit stehendem Replay-Wort */
    n++; if (lps_scene(1, 1u, 1u, 6u, 0u) != 0) { fail++; }       /* Abblende 1 Bild */
    n++; if (lps_scene(0, 60u, 60u, 6u, 1u) != 2) { fail++; }     /* Replay-Viewer/Demo ohne Lockstep: wie bisher */
    n++; if (lps_scene(0, 0u, 0u, 0u, 1u) != 2) { fail++; }
    n++; if (lps_scene(0, 0u, 0u, 0u, 0u) != 0) { fail++; }       /* Menue/Lobby */
    n++; if (lps_scene(0, 60u, 60u, 6u, 0u) != 0) { fail++; }
    n++; if (lps_mission_over(0u, 0u, 0u) || !lps_mission_over(2u, 1u, 6u)) { fail++; }
    /* W581 LOC-MENU-BLOOM: Ende ohne Abblende (FUN_00029C60(Art, 0)) -> Zaehler 0 / Laenge 0 wie in der Mission, nur die
     * Art [0x306FC8] unterscheidet: danach Menues (Ergebnis, DEBRIEFING, neue Lobby) ohne Cockpit-Nachbearbeitung. */
    n++; if (lps_scene(1, 0u, 0u, 9u, 0u) != 0) { fail++; }   /* Herausnehmen/Verbindungsfehler/TEST tend (Art 9) */
    n++; if (lps_scene(1, 0u, 0u, 7u, 0u) != 0) { fail++; }   /* Abmelden (FUN_0001C400, Art 7) */
    n++; if (lps_scene(1, 0u, 0u, 11u, 0u) != 0) { fail++; }  /* Nachbereitung setzt Art 11 */
    n++; if (lps_scene(1, 1u, 0u, 9u, 0u) != 0) { fail++; }   /* gesetzt, Schleife klemmt im selben Takt auf 0 */
    n++; if (lps_scene(1, 1u, 60u, 0u, 0u) != 1) { fail++; }  /* Zaehler vor der Art geschrieben: Abblende */
    n++; if (lps_scene(0, 0u, 0u, 9u, 1u) != 2) { fail++; }   /* Replay/Demo unveraendert */
    n++; if (!lps_mission_over(0u, 0u, 9u) || lps_mission_over(0u, 60u, 0u)) { fail++; }
    printf("POSTSCENE (W509/W581): %d Faelle (Mission, Abblende, Debriefing, Ende ohne Abblende, Replay, Menue): %d Fehler\n",
           n, fail);
    g_fail += fail;
}

/* ---------- W352 ISSUE-EMP: Linien-Band-GS (line_scale) ----------
 * Spiel-Viewport 16x16 (logisch) auf 64x64 (Faktor 4): Linie mit und ohne
 * GS rastern, gezaehlte Pixel gegen Laenge x Breite (1 Xbox-Pixel = 4 px). */
static const char *kLsVsIm =
    "struct VI { float4 pos : POSITION; float4 col : COLOR0; };\n"
    "struct VO { float4 pos : SV_Position; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
    "VO main(VI i) { VO o; o.pos = i.pos; o.col = i.col; o.uv = float2(0, 0); return o; }\n";
static const char *kLsPsIm =
    "float4 main(float4 p : SV_Position, float4 c : COLOR0, float2 uv : TEXCOORD0) : SV_Target { return c; }\n";
static const char *kLsVsSh =
    "struct VI { float4 pos : POSITION; float4 col : COLOR0; };\n"
    "struct VO { float4 pos : SV_Position; float4 col : COLOR0; float2 uv : TEXCOORD0;\n"
    "  float4 spec : COLOR1; float4 t0 : TEXCOORD1; float4 t1 : TEXCOORD2;\n"
    "  float4 t2 : TEXCOORD3; float4 t3 : TEXCOORD4; float fog : TEXCOORD5; };\n"
    "VO main(VI i) { VO o = (VO)0; o.pos = i.pos; o.col = i.col; o.fog = 1.0; return o; }\n";
static const char *kLsPsSh =
    "struct PSIN { float4 pos : SV_Position; float4 col : COLOR0; float2 uv : TEXCOORD0;\n"
    "  float4 spec : COLOR1; float4 t0 : TEXCOORD1; float4 t1 : TEXCOORD2;\n"
    "  float4 t2 : TEXCOORD3; float4 t3 : TEXCOORD4; float fog : TEXCOORD5; };\n"
    "float4 main(PSIN i) : SV_Target { return i.col * i.fog; }\n";
/* Linie (logische Pixel x0,y0 -> x1,y1, Clip-w = w) zeichnen, leuchtende Pixel zaehlen */
static int ls_count(ID3D11VertexShader *vs, ID3D11PixelShader *ps, ID3D11GeometryShader *gs, ID3D11InputLayout *lay,
                    ID3D11RenderTargetView *rtv, ID3D11Texture2D *rt, ID3D11Texture2D *stg,
                    float x0, float y0, float x1, float y1, float w)
{
    float v[2][8];
    ID3D11Buffer *vb;
    UINT st = 32, of = 0;
    float clr[4] = { 0, 0, 0, 0 };
    D3D11_VIEWPORT vp;
    D3D11_MAPPED_SUBRESOURCE m;
    int n = 0, i;
    float px[2][2] = { { x0, y0 }, { x1, y1 } };
    for (i = 0; i < 2; i++) {
        v[i][0] = (px[i][0] / 16.0f * 2.0f - 1.0f) * w; v[i][1] = (1.0f - px[i][1] / 16.0f * 2.0f) * w;
        v[i][2] = 0.5f * w; v[i][3] = w;
        v[i][4] = 1; v[i][5] = 1; v[i][6] = 1; v[i][7] = 1;
    }
    vb = mkbuf(D3D11_BIND_VERTEX_BUFFER, v, sizeof v);
    if (!vb) { return -1; }
    vp.TopLeftX = 0; vp.TopLeftY = 0; vp.Width = 64; vp.Height = 64; vp.MinDepth = 0; vp.MaxDepth = 1;
    ID3D11DeviceContext_ClearRenderTargetView(g_c, rtv, clr);
    ID3D11DeviceContext_OMSetRenderTargets(g_c, 1, &rtv, NULL);
    ID3D11DeviceContext_RSSetViewports(g_c, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(g_c, lay);
    ID3D11DeviceContext_IASetVertexBuffers(g_c, 0, 1, &vb, &st, &of);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_c, D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
    ID3D11DeviceContext_VSSetShader(g_c, vs, NULL, 0);
    ID3D11DeviceContext_GSSetShader(g_c, gs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_c, ps, NULL, 0);
    ID3D11DeviceContext_Draw(g_c, 2, 0);
    ID3D11DeviceContext_GSSetShader(g_c, NULL, NULL, 0);
    ID3D11DeviceContext_CopyResource(g_c, (ID3D11Resource *)stg, (ID3D11Resource *)rt);
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_c, (ID3D11Resource *)stg, 0, D3D11_MAP_READ, 0, &m))) {
        int y, x;
        for (y = 0; y < 64; y++) {
            const unsigned *row = (const unsigned *)((const unsigned char *)m.pData + (size_t)y * m.RowPitch);
            for (x = 0; x < 64; x++) { if (row[x] & 0xFFu) { n++; } }
        }
        ID3D11DeviceContext_Unmap(g_c, (ID3D11Resource *)stg, 0);
    }
    vb->lpVtbl->Release(vb);
    return n;
}

static void test_linescale(void)
{
    D3D11_TEXTURE2D_DESC td;
    D3D11_INPUT_ELEMENT_DESC ie[2] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
    ID3D11Texture2D *rt = NULL, *stg = NULL;
    ID3D11RenderTargetView *rtv = NULL;
    int sh;
    printf("== 7. Linien-Band-GS (W352 line_scale, Faktor 4)\n");
    memset(&td, 0, sizeof td);
    td.Width = 64; td.Height = 64; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (FAILED(ID3D11Device_CreateTexture2D(g_d, &td, NULL, &rt)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(g_d, (ID3D11Resource *)rt, NULL, &rtv))) { printf("LS FAIL Ziel\n"); g_fail++; return; }
    td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(ID3D11Device_CreateTexture2D(g_d, &td, NULL, &stg))) { printf("LS FAIL Staging\n"); g_fail++; return; }
    for (sh = 0; sh < 2; sh++) {
        char src[2048];
        ID3DBlob *bv = compile(sh ? kLsVsSh : kLsVsIm, "vs_4_0"), *bp = compile(sh ? kLsPsSh : kLsPsIm, "ps_4_0"), *bg;
        ID3D11VertexShader *vs = NULL; ID3D11PixelShader *ps = NULL; ID3D11GeometryShader *gs = NULL; ID3D11InputLayout *lay = NULL;
        int nl, nh, nh2, nd, nz, ok;
        sb_line_gs_source(src, sizeof src, 16, 16, sh);
        bg = compile(src, "gs_4_0");
        if (!bv || !bp || !bg) { printf("LS FAIL %s: Uebersetzung\n", sh ? "Shading" : "IM"); g_fail++; continue; }
        ID3D11Device_CreateVertexShader(g_d, bv->lpVtbl->GetBufferPointer(bv), bv->lpVtbl->GetBufferSize(bv), NULL, &vs);
        ID3D11Device_CreatePixelShader(g_d, bp->lpVtbl->GetBufferPointer(bp), bp->lpVtbl->GetBufferSize(bp), NULL, &ps);
        ID3D11Device_CreateGeometryShader(g_d, bg->lpVtbl->GetBufferPointer(bg), bg->lpVtbl->GetBufferSize(bg), NULL, &gs);
        ID3D11Device_CreateInputLayout(g_d, ie, 2, bv->lpVtbl->GetBufferPointer(bv), bv->lpVtbl->GetBufferSize(bv), &lay);
        if (!vs || !ps || !gs || !lay) { printf("LS FAIL %s: Objekte\n", sh ? "Shading" : "IM"); g_fail++; continue; }
        nl = ls_count(vs, ps, NULL, lay, rtv, rt, stg, 2.0f, 8.5f, 14.0f, 8.5f, 1.0f);  /* alt: 1 px */
        nh = ls_count(vs, ps, gs, lay, rtv, rt, stg, 2.0f, 8.5f, 14.0f, 8.5f, 1.0f);    /* 12 x 1 Xbox-Pixel */
        nh2 = ls_count(vs, ps, gs, lay, rtv, rt, stg, 2.0f, 8.5f, 14.0f, 8.5f, 2.5f);   /* gleiche Linie, w = 2,5 */
        nd = ls_count(vs, ps, gs, lay, rtv, rt, stg, 2.0f, 2.0f, 13.0f, 13.0f, 1.0f);   /* Diagonale 15,56 */
        nz = ls_count(vs, ps, gs, lay, rtv, rt, stg, 5.0f, 5.0f, 5.0f, 5.0f, 1.0f);     /* Laenge 0 */
        /* Soll: 12*4 x 4 = 192; Diagonale (8,8)-(52,52) x 4 px: 220 Pixelmitten (Flaeche 249); ohne GS ~48; Laenge 0 -> 0 */
        ok = nl >= 44 && nl <= 50 && nh >= 184 && nh <= 200 && nh2 == nh && nd >= 210 && nd <= 230 && nz == 0;
        printf("LS %s %s: ohne=%d band=%d band_w2.5=%d diag=%d null=%d (Soll ~48/192/=band/~220/0)\n",
               sh ? "Shading" : "IM", ok ? "ok" : "FAIL", nl, nh, nh2, nd, nz);
        if (!ok) { g_fail++; }
        vs->lpVtbl->Release(vs); ps->lpVtbl->Release(ps); gs->lpVtbl->Release(gs); lay->lpVtbl->Release(lay);
        bv->lpVtbl->Release(bv); bp->lpVtbl->Release(bp); bg->lpVtbl->Release(bg);
    }
    { /* FIX(SB-HUD-SMEAR): Bezug ganzes RT statt Spiel-Viewport. Rechnung + Band einer senkrechten HUD-Strich-Linie
       * in einem Teil-Viewport (Kompassstreifen): RT 16x16 logisch / 64x64 D3D11, Spiel-Viewport 4x2. */
        static const struct { unsigned rw, rh, pw, ph; int on; const char *n; } k[] = {
            {512, 512, 1024, 1024, 1, "Hauptmonitor rt_scale 2"},
            {256, 256, 1024, 1024, 1, "Sub-Monitor rt_scale 4"},
            {512, 512, 512, 512, 0, "rt_scale 1 bitgleich"},
            {256, 256, 320, 320, 0, "Faktor 1,25"},
            {512, 512, 1024, 512, 0, "nur eine Achse skaliert"},
            {0, 512, 1024, 1024, 0, "RT 0"},
        };
        unsigned i, w, h;
        int on, nf = 0, nv = -1, nvold = -1;
        for (i = 0; i < sizeof k / sizeof k[0]; i++) {
            w = h = 0;
            on = sb_line_rt_dims(k[i].rw, k[i].rh, k[i].pw, k[i].ph, &w, &h);
            if (on != k[i].on || (on && (w != k[i].rw || h != k[i].rh))) {
                printf("LSRT FAIL %s: an=%d %ux%u\n", k[i].n, on, w, h);
                nf++;
            }
        }
        w = h = 0;
        if (sb_line_rt_dims(16, 16, 64, 64, &w, &h)) {
            char src[2048];
            ID3DBlob *bv = compile(kLsVsIm, "vs_4_0"), *bp = compile(kLsPsIm, "ps_4_0"), *bg, *bo;
            ID3D11VertexShader *vs = NULL; ID3D11PixelShader *ps = NULL; ID3D11GeometryShader *gs = NULL, *go = NULL;
            ID3D11InputLayout *lay = NULL;
            sb_line_gs_source(src, sizeof src, w, h, 0);
            bg = compile(src, "gs_4_0");
            sb_line_gs_source(src, sizeof src, 4, 2, 0); /* alt (W352): Spiel-Viewport 4x2 */
            bo = compile(src, "gs_4_0");
            if (bv && bp && bg && bo) {
                ID3D11Device_CreateVertexShader(g_d, bv->lpVtbl->GetBufferPointer(bv), bv->lpVtbl->GetBufferSize(bv), NULL, &vs);
                ID3D11Device_CreatePixelShader(g_d, bp->lpVtbl->GetBufferPointer(bp), bp->lpVtbl->GetBufferSize(bp), NULL, &ps);
                ID3D11Device_CreateGeometryShader(g_d, bg->lpVtbl->GetBufferPointer(bg), bg->lpVtbl->GetBufferSize(bg), NULL, &gs);
                ID3D11Device_CreateGeometryShader(g_d, bo->lpVtbl->GetBufferPointer(bo), bo->lpVtbl->GetBufferSize(bo), NULL, &go);
                {
                    D3D11_INPUT_ELEMENT_DESC ie2[2] = {
                        { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
                        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
                    ID3D11Device_CreateInputLayout(g_d, ie2, 2, bv->lpVtbl->GetBufferPointer(bv), bv->lpVtbl->GetBufferSize(bv), &lay);
                }
                if (vs && ps && gs && go && lay) {
                    nv = ls_count(vs, ps, gs, lay, rtv, rt, stg, 8.5f, 2.0f, 8.5f, 14.0f, 1.0f);    /* 1 x 12 Xbox-Pixel */
                    nvold = ls_count(vs, ps, go, lay, rtv, rt, stg, 8.5f, 2.0f, 8.5f, 14.0f, 1.0f); /* alt: 16/4 = 4 Xbox-Pixel breit */
                }
            }
            if (vs) { vs->lpVtbl->Release(vs); } if (ps) { ps->lpVtbl->Release(ps); }
            if (gs) { gs->lpVtbl->Release(gs); } if (go) { go->lpVtbl->Release(go); } if (lay) { lay->lpVtbl->Release(lay); }
            if (bv) { bv->lpVtbl->Release(bv); } if (bp) { bp->lpVtbl->Release(bp); }
            if (bg) { bg->lpVtbl->Release(bg); } if (bo) { bo->lpVtbl->Release(bo); }
        }
        /* Soll: 4 x 48 = 192 (1 Xbox-Pixel breit); alter Bezug 4x2 -> 16 px breit (~ 768) */
        if (!(nv >= 184 && nv <= 200 && nvold > 400)) { nf++; }
        printf("LSRT %s: %u Faelle, senkrechte Linie im Teil-Viewport band=%d (Soll ~192) alt=%d (~768, zu breit)\n",
               nf ? "FAIL" : "ok", (unsigned)(sizeof k / sizeof k[0]), nv, nvold);
        g_fail += nf;
    }
    rtv->lpVtbl->Release(rtv); rt->lpVtbl->Release(rt); stg->lpVtbl->Release(stg);
    { /* W381 (#59) loc_line_bb: logische Groesse fuer Backbuffer-Linien (reine Rechnung; GS wie oben) */
        static const struct { float vw, vh; unsigned bw, bh, fh; float asp; int on; unsigned w, h; const char *n; } k[] = {
            {3440, 1440, 3440, 1440, 480, 4.0f / 3.0f, 1, 1147, 480, "3440x1440 Hor+"},
            {1920, 1440, 3440, 1440, 480, 4.0f / 3.0f, 1, 640, 480, "4:3-Box in 3440x1440"},
            {3840, 2160, 3840, 2160, 480, 4.0f / 3.0f, 1, 853, 480, "3840x2160 Hor+"},
            {640, 480, 640, 480, 480, 4.0f / 3.0f, 0, 0, 0, "640x480 (Testlaeufe) bitgleich"},
            {800, 600, 800, 600, 480, 4.0f / 3.0f, 0, 0, 0, "800x600 Faktor 1,25"},
            {960, 720, 960, 720, 480, 4.0f / 3.0f, 1, 640, 480, "960x720 Faktor 1,5"},
            {1000, 1500, 1000, 1500, 480, 4.0f / 3.0f, 1, 640, 960, "hohes Fenster (Breite begrenzt)"},
            {64, 64, 64, 64, 16, 1.0f, 1, 16, 16, "64x64/16 = GS-Pruefung oben"},
            {640, 480, 640, 480, 0, 4.0f / 3.0f, 0, 0, 0, "Framebuffer 0"},
        };
        unsigned i, w, h;
        int on, nf = 0;
        printf("== 7b. LoC-Backbuffer-Linien (W381 loc_line_bb)\n");
        for (i = 0; i < sizeof k / sizeof k[0]; i++) {
            w = h = 0;
            on = sb_line_bb_dims(k[i].vw, k[i].vh, k[i].bw, k[i].bh, k[i].fh, k[i].asp, &w, &h);
            if (on != k[i].on || (on && (w != k[i].w || h != k[i].h))) {
                printf("LSBB FAIL %s: an=%d %ux%u (Soll %d %ux%u)\n", k[i].n, on, w, h, k[i].on, k[i].w, k[i].h);
                nf++;
            }
        }
        printf("LSBB %s: %u Faelle\n", nf ? "FAIL" : "ok", (unsigned)(sizeof k / sizeof k[0]));
        g_fail += nf;
    }
}

/* ---------- W657 ISSUE191 rhw_fbclip: 2D-Clip am Xbox-Framebuffer (render_fbclip.h sb_fbclip_calc) ----------
 * 2D-MVP wie sb_im_submit (ASPECT W18): Framebuffer vw x vh -> Box (bx,by,bw,bh) im BB. Faelle: Waffenmenue 0x25 in
 * 2560x1440 (naechste Waffe bei x<0 -> Scissor = 4:3-Box 320..2240), Draw ganz im Framebuffer (kein Clip), halbe
 * Pixel am Rand (Clip, Rechteck = Box), 4:3-Ausgabe/Testlaeufe 640x480 (kein Clip = bitgleich), Letterbox, LoC 720er
 * Framebuffer, LoC-Vollbreite W465 (nL=-1 -> Bild fuellt den BB, kein Clip), Cockpit-Zoom 125 % (Bild groesser als die
 * Box, auf den BB gekappt). */
static void fbc_mvp(float *m, float vw, float vh, unsigned bbw, unsigned bbh, float bx, float by, float bw, float bh, float z)
{
    float nL = bx / (float)bbw * 2.0f - 1.0f, nR = (bx + bw) / (float)bbw * 2.0f - 1.0f;
    float nT = 1.0f - by / (float)bbh * 2.0f, nB = 1.0f - (by + bh) / (float)bbh * 2.0f;
    int i;
    memset(m, 0, 16 * sizeof(float));
    m[0] = (nR - nL) / vw; m[5] = (nB - nT) / vh; m[10] = 1.0f; m[12] = nL; m[13] = nT; m[15] = 1.0f;
    for (i = 0; i < 4; i++) { m[i * 4] *= z; m[i * 4 + 1] *= z; } /* Cockpit-Zoom wie cp_pause_hook */
}
/* W707 NET-POLISH (gpu_lost): Muster der letzten GPU-Arbeit beim Geraeteverlust (reiner Kern, Zeit von aussen) */
static void test_gpudiag707(void)
{
    sb_gpd g;
    double t = 1000.0, since = 0.0, mx = 0.0;
    char txt[700];
    int i, f0 = g_fail;
    sb_gpd_reset(&g);
    if (sb_gpd_pattern(&g, t, &since, &mx) != SB_GPP_NONE || since != -1.0) { printf("W707 FAIL leer\n"); g_fail++; }
    for (i = 0; i < 300; i++) { sb_gpd_present_at(&g, t, t + 1.0); t += 8.3; } /* 120 FPS */
    if (sb_gpd_pattern(&g, t, &since, &mx) != SB_GPP_SUDDEN || mx > 10.0) { printf("W707 FAIL ruhig (%.1f)\n", mx); g_fail++; }
    sb_gpd_shader_at(&g, t - 500.0);
    if (sb_gpd_pattern(&g, t, NULL, NULL) != SB_GPP_SHADER) { printf("W707 FAIL Shader vor 0,5 s\n"); g_fail++; }
    if (sb_gpd_pattern(&g, t + 2500.0, NULL, NULL) != SB_GPP_HANG) { printf("W707 FAIL 2,5 s ohne Bild\n"); g_fail++; }
    sb_gpd_reset(&g);
    t = 1000.0;
    for (i = 0; i < 50; i++) { sb_gpd_present_at(&g, t, t + 1.0); t += 16.7; }
    sb_gpd_upload_at(&g, 1024u * 1024u, t - 100.0); /* klein: nicht gemerkt */
    if (sb_gpd_pattern(&g, t, NULL, NULL) != SB_GPP_SUDDEN || g.upload_n != 0) { printf("W707 FAIL kleiner Upload\n"); g_fail++; }
    sb_gpd_upload_at(&g, 16u * 1024u * 1024u, t - 100.0);
    if (sb_gpd_pattern(&g, t, NULL, NULL) != SB_GPP_UPLOAD) { printf("W707 FAIL grosser Upload\n"); g_fail++; }
    sb_gpd_phase_at(&g, SB_GPH_PRESENT, t);
    sb_gpd_present_at(&g, t, t + 2100.0); /* der scheiternde Present-Aufruf blockiert 2,1 s */
    t += 2101.0;
    if (sb_gpd_pattern(&g, t, &since, &mx) != SB_GPP_HANG || mx < 2000.0) { printf("W707 FAIL Present 2,1 s (%.0f)\n", mx); g_fail++; }
    sb_gpd_format(&g, t, 1, txt, (int)sizeof txt);
    if (!strstr(txt, "pattern hang") || !strstr(txt, "big texture uploads 1") || !strstr(txt, "longest present call")) {
        printf("W707 FAIL Text: %s\n", txt);
        g_fail++;
    }
    sb_gpd_format(&g, t, 0, txt, (int)sizeof txt);
    if (strstr(txt, "pattern")) { printf("W707 FAIL F11-Text mit Muster\n"); g_fail++; }
    printf("W707 GPU-Diagnose: %s\n", g_fail == f0 ? "OK" : "FEHLER");
}

static void test_fbclip657(void)
{
    static const struct {
        float vw, vh; unsigned bbw, bbh; float bx, by, bw, bh, z; float mnx, mxx, mny, mxy; int on; long r[4]; const char *n;
    } k[] = {
        {640, 480, 2560, 1440, 320, 0, 1920, 1440, 1, -120, 60, 80, 110, 1, {320, 0, 2240, 1440}, "0x25 naechste Waffe x<0 (2560x1440)"},
        {640, 480, 2560, 1440, 320, 0, 1920, 1440, 1, 120, 300, 80, 110, 0, {0, 0, 0, 0}, "Draw im Framebuffer"},
        {640, 480, 2560, 1440, 320, 0, 1920, 1440, 1, -0.5f, 639.5f, -0.5f, 479.5f, 1, {320, 0, 2240, 1440}, "Vollbild-Quad halber Pixel"},
        {640, 480, 2560, 1440, 320, 0, 1920, 1440, 1, 600, 700, 10, 20, 1, {320, 0, 2240, 1440}, "rechts ueber 640"},
        {640, 480, 640, 480, 0, 0, 640, 480, 1, -120, 60, 80, 110, 0, {0, 0, 0, 0}, "640x480 Testlauf bitgleich"},
        {640, 480, 1920, 1440, 0, 0, 1920, 1440, 1, -120, 60, 80, 110, 0, {0, 0, 0, 0}, "4:3-Fenster bitgleich"},
        {640, 480, 1440, 1440, 0, 180, 1440, 1080, 1, 10, 60, -40, 110, 1, {0, 180, 1440, 1260}, "Letterbox y<0"},
        {720, 480, 2560, 1440, 320, 0, 1920, 1440, 1, -50, 60, 10, 20, 1, {320, 0, 2240, 1440}, "LoC 720er Framebuffer"},
        {1440, 480, 2560, 1440, 0, 0, 2560, 1440, 1, -2, 1442, 0, 480, 0, {0, 0, 0, 0}, "LoC-Vollbreite W465"},
        {640, 480, 2560, 1440, 320, 0, 1920, 1440, 1.25f, -120, 60, 80, 110, 1, {80, 0, 2480, 1440}, "Cockpit-Zoom 125% (y gekappt)"},
    };
    unsigned i;
    int nf = 0;
    printf("== W657 rhw_fbclip (ISSUE191)\n");
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        float m[16];
        long r[4] = {0, 0, 0, 0};
        int on;
        fbc_mvp(m, k[i].vw, k[i].vh, k[i].bbw, k[i].bbh, k[i].bx, k[i].by, k[i].bw, k[i].bh, k[i].z);
        on = sb_fbclip_calc(m, k[i].mnx, k[i].mxx, k[i].mny, k[i].mxy, k[i].vw, k[i].vh, k[i].bbw, k[i].bbh, r);
        if (on != k[i].on || (on && (r[0] != k[i].r[0] || r[1] != k[i].r[1] || r[2] != k[i].r[2] || r[3] != k[i].r[3]))) {
            printf("FBCLIP FAIL %s: an=%d %ld,%ld-%ld,%ld (Soll %d %ld,%ld-%ld,%ld)\n", k[i].n, on, r[0], r[1], r[2], r[3],
                   k[i].on, k[i].r[0], k[i].r[1], k[i].r[2], k[i].r[3]);
            nf++;
        }
    }
    printf("FBCLIP %s: %u Faelle\n", nf ? "FAIL" : "ok", (unsigned)(sizeof k / sizeof k[0]));
    g_fail += nf;
}

/* ---------- W505 ISSUE-106: Sicht je Bild mit Eingabeprofil gleichmaessig (loc_hud_math.h lh_frame_repeat, lh_smooth) ----------
 * Messgroesse lh_smooth_t (Zeile LOCVPF-GLATT): stehende Bilder / Spruenge der gezeigten Sicht-Gier in Drehphasen.
 * (a) Messgroesse selbst: gleichmaessige Drehung -> 0 stehend/0 Sprung; Tick-Stufen (5 von 6 Bildern gleich) -> ~5/6
 *     stehend, ~1/6 Sprung; doppelte Wiedergabe (< 2 ms) zaehlt nicht; Umbruch bei +-pi stetig.
 * (b) Kette wie li_vpf_view: Sichthebel gehalten (Eingabeprofil, keine Legacy-Vorschau). Alt (Basis je Tick) stehen
 *     5 von 6 Bildern; neu (Zusatz-Schritt mit dem letzten Satz, Gewicht nach Phase) kein stehendes Bild, kein Sprung,
 *     Schritt/Soll im Mittel ~1, und am Tick-Wechsel stetig (gehalten = neue Basis). */
static void test_w505(void)
{
    int n = 0, fail = 0, k, f;
    {   /* (a) */
        lh_smooth_t a, b, c;
        double ms;
        memset(&a, 0, sizeof a); memset(&b, 0, sizeof b); memset(&c, 0, sizeof c);
        for (k = 0; k < 600; k++) {
            ms = 1000.0 + k * (50.0 / 6.0);
            lh_smooth_add(&a, ms, la_wrap(0.002 * k + 3.0));            /* gleichmaessig, ueber +-pi */
            lh_smooth_add(&b, ms, 0.012 * (double)(k / 6));             /* Tick-Stufen */
            lh_smooth_add(&c, ms, 0.002 * k); lh_smooth_add(&c, ms + 0.5, 0.002 * k); /* doppelt */
        }
        n++; if (a.turn < 590 || a.stall || a.jump || fabs(a.rel_sum / a.turn - 1.0) > 1e-6) { fail++; printf("W505 FAIL (a1) turn=%u stall=%u jump=%u\n", a.turn, a.stall, a.jump); }
        n++; if (b.turn < 590 || b.stall < b.turn * 4 / 5 || b.jump < b.turn / 7 || b.stall + b.jump != b.turn) { fail++; printf("W505 FAIL (a2) turn=%u stall=%u jump=%u\n", b.turn, b.stall, b.jump); }
        n++; if (c.turn != a.turn || c.stall || c.jump) { fail++; printf("W505 FAIL (a3) turn=%u stall=%u jump=%u\n", c.turn, c.stall, c.jump); }
    }
    {   /* (b) */
        static const int sxs[3] = {60, 127, -90};
        int si;
        for (si = 0; si < 3; si++) {
            la_state_t p, s1, hold;
            uint8_t in[14], F[14];
            lh_smooth_t olds, news;
            double v[4], vprev = 0.0, cont = 0.0;
            memset(&p, 0, sizeof p); memset(&olds, 0, sizeof olds); memset(&news, 0, sizeof news);
            p.fa0 = 0x4000u; p.zoom = 20.0; p.arate = 0.05;
            memset(in, 0, sizeof in);
            in[12] = (uint8_t)(int8_t)sxs[si]; in[13] = (uint8_t)(int8_t)-1; /* Sicht x gehalten, y Ruhe */
            for (k = 0; k < 40; k++) {
                if (!la_step(&p, in)) { break; } /* neue Basis (Vorhersage nach dem Poll) */
                if (k) { lh_blend(&p, &p, 0.0, v); cont = fmax(cont, fabs(la_wrap(v[0] - vprev))); } /* Tick-Wechsel: gehalten -> Basis */
                lh_frame_repeat(in, F);
                s1 = p;
                if (!la_step(&s1, F)) { s1 = p; }
                for (f = 0; f < 6; f++) {
                    double ms = 1000.0 + k * 50.0 + f * (50.0 / 6.0);
                    lh_smooth_add(&olds, ms, p.ys);                       /* alt: Basis je Tick */
                    lh_blend(&p, &s1, lh_rep_weight(f * (50.0 / 6.0), 50.0), v); /* neu: Zusatz-Schritt mit letztem Satz */
                    lh_smooth_add(&news, ms, v[0]);
                }
                hold = s1; lh_blend(&hold, &hold, 1.0, v); vprev = v[0]; /* bis zur naechsten Vorhersage gehalten (Modus 3) */
            }
            n++; if (olds.turn < 100 || olds.stall < olds.turn * 3 / 4) { fail++; printf("W505 FAIL (b-alt %d) turn=%u stall=%u\n", sxs[si], olds.turn, olds.stall); }
            n++; if (news.turn < 100 || news.stall || news.jump || fabs(news.rel_sum / news.turn - 1.0) > 0.25) {
                fail++; printf("W505 FAIL (b-neu %d) turn=%u stall=%u jump=%u rel=%.3f\n", sxs[si], news.turn, news.stall, news.jump, news.turn ? news.rel_sum / news.turn : 0.0);
            }
            n++; if (cont > 1e-12) { fail++; printf("W505 FAIL (b-stetig %d) %.3g\n", sxs[si], cont); }
        }
    }
    {   /* (d) Bild kurz nach bzw. vor der naechsten Vorhersage (Bildzeit statt Wiedergabe-Zeit): alte Basis mit w > 1 bzw.
         * neue Basis mit w < 0 zeigt fast dasselbe (Abweichung << ein Bildschritt); begrenzt auf [-0,5, 1,5] */
        la_state_t p0, p1, p2;
        uint8_t in[14];
        double a[4], b[4], step, dmax = 0.0, ms;
        memset(&p0, 0, sizeof p0); p0.fa0 = 0x4000u; p0.zoom = 20.0; p0.arate = 0.05;
        memset(in, 0, sizeof in); in[12] = (uint8_t)(int8_t)100; in[13] = (uint8_t)(int8_t)-1;
        for (k = 0; k < 8; k++) { (void)la_step(&p0, in); } /* eingeschwungen */
        p1 = p0; (void)la_step(&p1, in); p2 = p1; (void)la_step(&p2, in);
        step = fabs(la_wrap(p1.ys - p0.ys)) / 6.0; /* ein Bild bei 120 FPS */
        for (ms = -6.0; ms <= 6.0; ms += 1.0) {
            lh_blend(&p0, &p1, lh_rep_weight(50.0 + ms, 50.0), a); /* alte Vorhersage, Bild bei 50 + ms */
            lh_blend(&p1, &p2, lh_rep_weight(ms, 50.0), b);        /* neue Vorhersage (veroeffentlicht bei 50) */
            dmax = fmax(dmax, fabs(la_wrap(a[0] - b[0])));
        }
        n++; if (!(step > 0.0) || dmax > 0.1 * step) { fail++; printf("W505 FAIL (d) dmax=%.3g step=%.3g\n", dmax, step); }
        n++; if (lh_rep_weight(-100.0, 50.0) != -0.5 || lh_rep_weight(500.0, 50.0) != 1.5 || lh_rep_weight(25.0, 0.0) != 0.5) { fail++; }
    }
    {   /* (c) lh_frame_repeat = Kopie */
        uint8_t a[14], b[14];
        for (k = 0; k < 14; k++) { a[k] = (uint8_t)(k * 37 + 5); }
        memset(b, 0, sizeof b); lh_frame_repeat(a, b);
        n++; if (memcmp(a, b, 14)) { fail++; }
    }
    {   /* (e) W621 F10 lh_cont_apply: Bahn mit Rate r springt bei Bild 30 um -0,08 rad (Umkehr: neue Rate -r/4). Gezeigt: stetig
         * (Schritt je Bild <= Rate + 1,5 * Sprung / 6), ohne Knick am Abklingbeginn, nach einem Tick = Bahn; ohne Sprung = Bahn;
         * Sprung >= LH_CONT_SNAP sofort; aelteres Bild aendert den Zustand nicht. */
        lh_cont_t c;
        double raw[4], rawp[4], v[4], pv = 0.0, pst = 0.0, maxstep = 0.0, maxd2 = 0.0, endd = 0.0, same = 0.0;
        const double fr = 50.0 / 6.0, r = 0.01, J = -0.08;
        int f;
        memset(&c, 0, sizeof c);
        for (f = 0; f < 60; f++) {
            const double t = f * fr;
            int j;
            for (j = 0; j < 4; j++) {
                raw[j] = f < 30 ? r * f : r * 30 + J - (r / 4.0) * (f - 30);
                rawp[j] = f - 1 < 30 || f < 30 ? r * (f - 1) : r * 30 + J - (r / 4.0) * (f - 31);
                if (f == 30) rawp[j] = r * 30 + J + (r / 4.0); /* neue Bahn zur Zeit des letzten Bildes */
            }
            lh_cont_apply(&c, t, raw, rawp, 50.0, v);
            if (f < 30) same = fmax(same, fabs(v[0] - raw[0]));
            if (f > 0) {
                const double st = v[0] - pv;
                maxstep = fmax(maxstep, fabs(st));
                if (f > 1) maxd2 = fmax(maxd2, fabs(st - pst));
                pst = st;
            }
            if (f >= 36) endd = fmax(endd, fabs(v[0] - raw[0]));
            pv = v[0];
        }
        n++; if (same > 1e-12) { fail++; printf("W621 FAIL (e) ohne Sprung %.3g\n", same); }
        n++; if (maxstep > r + 1.5 * fabs(J) / 6.0 + 1e-9) { fail++; printf("W621 FAIL (e) Schritt %.4f\n", maxstep); }
        n++; if (maxd2 > 0.5 * fabs(J) + 1.25 * r) { fail++; printf("W621 FAIL (e) Knick %.4f\n", maxd2); }
        n++; if (endd > 1e-12) { fail++; printf("W621 FAIL (e) nach einem Tick %.3g\n", endd); }
        {   /* Sprung >= LH_CONT_SNAP: sofort */
            double a[4] = { 0.0, 0.0, 0.0, 0.0 }, b[4] = { 0.5, 0.5, 0.5, 0.5 }, w[4];
            memset(&c, 0, sizeof c);
            lh_cont_apply(&c, 0.0, a, a, 50.0, w);
            lh_cont_apply(&c, fr, b, b, 50.0, w);
            n++; if (fabs(w[0] - 0.5) > 1e-12) { fail++; printf("W621 FAIL (e) Neustart %.3g\n", w[0]); }
            /* kleiner Sprung, dann aelteres Bild: Versatz gelesen, Zustand unveraendert */
            b[0] = 0.55; lh_cont_apply(&c, 2.0 * fr, b, b, 50.0, w);
            { lh_cont_t c2 = c; double o[4];
              lh_cont_apply(&c, 1.5 * fr, b, b, 50.0, o);
              n++; if (memcmp(&c, &c2, sizeof c) || fabs(o[0] - (0.55 - 0.05 * lh_cont_fade(1.5 * fr, fr, 50.0))) > 1e-12) { fail++; printf("W621 FAIL (e) aelteres Bild\n"); } }
        }
    }
    {   /* (f) W634 lh_cont_frame: neue Eingabe in derselben Vorhersage (same = 1). Zugabe in Bewegungsrichtung bzw. aus der
         * Ruhe gilt im selben Bild (gezeigt = Bahn); Ruecknahme gegen die gezeigte Bewegung klingt weich ab (stetig, Versatz
         * nach W621-Abklingen); Vorhersage-Wechsel (same = 0) wie W621. */
        lh_cont_t c;
        double raw[4], rawp[4], v[4], pv = 0.0, e_dir = 0.0, e_back = 0.0, jump = 0.0, e_rest = 0.0, e_w = 0.0;
        const double fr = 50.0 / 6.0;
        int f, j;
        memset(&c, 0, sizeof c);
        for (f = 0; f < 30; f++) {
            const double t = f * fr;
            double r = 0.001 * f + (f >= 10 ? 0.05 : 0.0) - (f >= 16 ? 0.03 : 0.0); /* Bild 10 Zugabe, Bild 16 Ruecknahme */
            for (j = 0; j < 4; j++) { raw[j] = r; rawp[j] = 0.001 * (f - 1) + (f >= 10 ? 0.05 : 0.0) - (f >= 16 ? 0.03 : 0.0); }
            lh_cont_frame(&c, 1, t, raw, rawp, 50.0, v);
            if (f < 16) e_dir = fmax(e_dir, fabs(v[0] - raw[0]));
            if (f == 16) jump = fabs(v[0] - pv);
            if (f >= 16) e_back = fmax(e_back, fabs(v[0] - (raw[0] + 0.03 * lh_cont_fade(t, 15 * fr, 50.0))));
            pv = v[0];
        }
        n++; if (e_dir > 1e-12) { fail++; printf("W634 FAIL (f) Zugabe nicht direkt %.3g\n", e_dir); }
        n++; if (jump > 0.003 || e_back > 1e-12) { fail++; printf("W634 FAIL (f) Ruecknahme springt %.4f / %.3g\n", jump, e_back); }
        memset(&c, 0, sizeof c); /* aus der Ruhe: Beginn gilt sofort */
        for (f = 0; f < 12; f++) {
            for (j = 0; j < 4; j++) { raw[j] = f >= 6 ? 0.02 : 0.0; rawp[j] = f >= 6 ? 0.02 : 0.0; }
            lh_cont_frame(&c, 1, f * fr, raw, rawp, 50.0, v);
            e_rest = fmax(e_rest, fabs(v[0] - raw[0]));
        }
        n++; if (e_rest > 1e-12) { fail++; printf("W634 FAIL (f) Beginn aus der Ruhe nicht direkt %.3g\n", e_rest); }
        memset(&c, 0, sizeof c); /* Vorhersage-Wechsel: Sprung in den Versatz wie W621 (auch in Bewegungsrichtung) */
        for (f = 0; f < 12; f++) {
            for (j = 0; j < 4; j++) { raw[j] = 0.001 * f + (f >= 6 ? 0.04 : 0.0); rawp[j] = 0.001 * (f - 1) + (f >= 6 ? 0.04 : 0.0); }
            lh_cont_frame(&c, f != 6, f * fr, raw, rawp, 50.0, v);
            if (f >= 6) e_w = fmax(e_w, fabs(v[0] - (raw[0] - 0.04 * lh_cont_fade(f * fr, 5 * fr, 50.0))));
        }
        n++; if (e_w > 1e-12) { fail++; printf("W634 FAIL (f) Vorhersage-Wechsel %.3g\n", e_w); }
    }
    printf("W505 (ISSUE-106): %d Faelle (Messgroesse Sicht je Bild, Zusatz-Schritt mit letztem Satz bei Eingabeprofil, Stetigkeit am Tick-Wechsel): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W613 LS-INSTANT-LOOK: Vorgriff im Lockstep (loc_ls_il.h) ----------
 * (a) Fuellstand des Rings aus Lese-/Schreibindex und Merker (leer/voll), unplausible Indizes.
 * (b) Lockstep nachgestellt (Vorlauf L, je Tick ein Satz entnommen und einer gesendet, Sicht- und Zielhebel wechselnd):
 *     die Vorhersage setzt sich exakt fort (keine Abweichung, kein Versatz) und landet L Ticks spaeter genau auf der
 *     Simulation.
 * (c) Puffer-Absenkung verwirft einen Satz: das gezeigte Bild bleibt stetig (= erwartete Fortsetzung), der Versatz baut
 *     sich mit settle % je Tick ab; settle 0 = Sprung ohne Versatz; Versatz geklemmt; knew unbekannt = keine Pruefung. */
static void lsil_mkset(uint8_t s[14], int t)
{
    memset(s, 0, 14);
    s[12] = (uint8_t)(int8_t)((t / 7) % 2 ? 100 : -90);  /* Sicht x */
    s[13] = (uint8_t)(int8_t)((t / 11) % 2 ? 60 : -1);   /* Sicht y */
    s[10] = (uint8_t)(int8_t)((t / 5) % 3 * 40 - 40);    /* Zielhebel x */
    s[11] = (uint8_t)(int8_t)((t / 9) % 2 ? 30 : -20);   /* Zielhebel y */
    if (t % 23 == 3) s[0] |= 8u;                          /* Zoom */
}
static void test_lsil(void)
{
    int n = 0, fail = 0;
    n++; if (lsil_ring_count(0, 0, 1) != 0) fail++;
    n++; if (lsil_ring_count(0, 0, 2) != 128) fail++;
    n++; if (lsil_ring_count(5, 9, 0) != 4) fail++;
    n++; if (lsil_ring_count(120, 3, 0) != 11) fail++;
    n++; if (lsil_ring_count(-1, 3, 0) != -1 || lsil_ring_count(0, 128, 0) != -1) fail++;
    {   /* (b)/(c) */
        static uint8_t sets[400][14];
        int variant;
        for (variant = 0; variant < 3; variant++) {
            la_state_t sim, P, o, prevshown;
            lsil_t z;
            int t, L = 4, head = 0, tail, i, drop_at = variant ? 120 : -1, settle = variant == 2 ? 0 : 60;
            double corr, maxcorr = 0.0, emax = 0.0, contmax = 0.0, simerr = 0.0, after = 0.0;
            int ncorr = 0, have_shown = 0;
            la_state_t hist[400];
            memset(&sim, 0, sizeof sim);
            sim.arate = 0.06; sim.fa0 = 0x4000u; sim.zoom = 10.0;
            memset(&prevshown, 0, sizeof prevshown);
            lsil_reset(&z);
            for (t = 0; t < 400; t++) lsil_mkset(sets[t], t);
            tail = L; /* ausstehend: sets[head .. tail) */
            for (t = 0; t < 300; t++) {
                la_state_t expect;
                /* Tick: ein Satz entnommen und verrechnet, bei drop_at einer zusaetzlich verworfen; einer gesendet */
                la_step(&sim, sets[head++]);
                if (t == drop_at) head++;
                tail++;
                hist[t] = sim;
                P = sim;
                for (i = head; i < tail; i++) la_step(&P, sets[i]);
                expect = prevshown;
                if (have_shown) la_step(&expect, sets[tail - 1]); /* erwartete Fortsetzung des gezeigten Bilds */
                lsil_tick(&z, &P, (const uint8_t(*)[14])&sets[head], tail - head, t ? 1 : -1, settle, 0, &o, &corr);
                if (corr > 0.0) { ncorr++; if (corr > maxcorr) maxcorr = corr; }
                if (lsil_absmax4(z.e) > emax) emax = lsil_absmax4(z.e);
                if (have_shown && t != drop_at) { /* stetig: gezeigt = erwartet bis auf den Abbau des Versatzes */
                    double d = fabs(la_wrap(o.ys - expect.ys));
                    if (variant == 0 && d > contmax) contmax = d;
                }
                if (variant == 1 && t == drop_at) contmax = fabs(la_wrap(o.ys - expect.ys)) + fabs(la_wrap(o.ax - expect.ax));
                if (variant == 1 && t == drop_at + 15) after = lsil_absmax4(z.e);
                prevshown = o;
                have_shown = 1;
            }
            if (variant == 0) { /* exakte Fortsetzung: nie korrigiert, Versatz 0, gezeigt = Vorhersage */
                la_state_t sim2 = hist[200], P2;
                P2 = sim2;
                for (i = 201 + 0; i < 205; i++) la_step(&P2, sets[i]); /* Vorhersage bei Tick 200: Saetze 201..204 */
                simerr = fabs(la_wrap(P2.ys - hist[204].ys)) + fabs(la_wrap(P2.ax - hist[204].ax));
                n++; if (ncorr || emax > 0.0) { fail++; printf("LSIL FAIL (b) Abweichungen %d Versatz %.3g\n", ncorr, emax); }
                n++; if (simerr > 1e-12) { fail++; printf("LSIL FAIL (b) Simulation trifft Vorhersage nicht: %.3g\n", simerr); }
            } else if (variant == 1) { /* Verwerfen: eine Abweichung, Bild stetig, Abbau 0,6 je Tick */
                n++; if (ncorr != 1 || !(maxcorr > LSIL_EPS)) { fail++; printf("LSIL FAIL (c) Abweichungen %d max %.3g\n", ncorr, maxcorr); }
                n++; if (contmax > 1e-12) { fail++; printf("LSIL FAIL (c) Sprung am Verwerfen %.3g\n", contmax); }
                n++; if (after > maxcorr * 0.0005 + 1e-9) { fail++; printf("LSIL FAIL (c) Versatz nach 15 Ticks %.3g (Start %.3g)\n", after, maxcorr); }
            } else { /* settle 0: kein Versatz (Sprung) */
                n++; if (emax != 0.0) { fail++; printf("LSIL FAIL (d) settle 0 mit Versatz %.3g\n", emax); }
            }
        }
    }
    {   /* Klemmung und unbekannte Fortsetzung */
        lsil_t z;
        la_state_t a, b, o;
        uint8_t s[1][14];
        double corr;
        memset(&a, 0, sizeof a); a.arate = 0.06; a.fa0 = 0x4000u;
        memset(s, 0, sizeof s);
        lsil_reset(&z);
        lsil_tick(&z, &a, (const uint8_t(*)[14])s, 1, -1, 60, 0, &o, &corr);
        b = a; b.ys = 2.0; b.yt = 2.0;
        n++; if (lsil_tick(&z, &b, (const uint8_t(*)[14])s, 1, -1, 60, 0, &o, &corr) || corr != 0.0) { fail++; printf("LSIL FAIL (e) unbekannt geprueft\n"); }
        lsil_reset(&z);
        lsil_tick(&z, &a, (const uint8_t(*)[14])s, 1, -1, 60, 0, &o, &corr);
        lsil_tick(&z, &b, (const uint8_t(*)[14])s, 1, 1, 60, 0, &o, &corr);
        n++; if (fabs(z.e[0]) > LSIL_EMAX + 1e-12 || fabs(z.e[0]) < LSIL_EMAX - 1e-12) { fail++; printf("LSIL FAIL (e) Klemmung %.3g\n", z.e[0]); }
    }
    {   /* (f) Tick-Pruefung und Einfrieren (Lauf M250D: Zielarm im Spiel fest, Saetze haetten ihn bewegt) */
        lsil_t z;
        la_state_t sim, P, o, prevshown, x;
        uint8_t st[8][14];
        double corr, jump = 0.0;
        int t, k, frz = 0, ncorr = 0, mis = 0;
        memset(&sim, 0, sizeof sim); sim.arate = 0.0524; sim.fa0 = 0x4000u; sim.zoom = 10.0;
        memset(st, 0, sizeof st);
        for (k = 0; k < 8; k++) st[k][10] = (uint8_t)(int8_t)-100; /* Zielhebel voll: Arm wuerde je Tick 3 Grad drehen */
        lsil_reset(&z);
        memset(&prevshown, 0, sizeof prevshown);
        memset(&o, 0, sizeof o);
        for (t = 0; t < 60; t++) {
            la_state_t s0 = sim;           /* Spiel: Arm bleibt stehen (gesperrt), Sicht unveraendert */
            x = sim;
            mis = lsil_validate(&x, st[0], &s0);
            if (t == 0 && mis != LSIL_FRZ_ARM) { fail++; printf("LSIL FAIL (f) Pruefung %d statt Arm\n", mis); }
            frz = t >= 1 ? LSIL_FRZ_ARM : 0; /* ab Tick 1 eingefroren (wie loc_aim nach der ersten Abweichung) */
            P = s0;
            for (k = 0; k < 5; k++) la_step(&P, st[k]);
            lsil_freeze_apply(&P, &s0, frz);
            lsil_tick(&z, &P, (const uint8_t(*)[14])st, 5, t ? 1 : -1, 60, frz, &o, &corr);
            if (corr > 0.0) ncorr++;
            if (t >= 1) { /* Beginn des Ticks (Wiedergabe mit w = 0: + de) gegen das Ende des Vorticks (eingefroren: ohne Schritt) */
                double j = fabs(la_wrap(o.ax + z.de[2] - prevshown.ax));
                if (j > jump) jump = j;
            }
            prevshown = o;
        }
        n++; if (ncorr != 1) { fail++; printf("LSIL FAIL (f) Abweichungen %d (erwartet 1 beim Einfrieren)\n", ncorr); }
        n++; if (fabs(o.ax - sim.ax) > 1e-6) { fail++; printf("LSIL FAIL (f) eingefroren nicht am simulierten Stand %.4f\n", o.ax); }
        n++; if (jump > 0.0524 * 1.05) { fail++; /* hoechstens ein natuerlicher Arm-Schritt, der Abbau laeuft je Bild */ printf("LSIL FAIL (f) Sprung beim Einfrieren %.4f\n", jump); }
        {   /* (h) Puffer rauf: zwei neue Saetze in einem Tick - Bild setzt um einen Schritt fort, Rest als Versatz */
            lsil_t z2;
            la_state_t s2, P2, o2, oprev, x1;
            uint8_t hs[12][14];
            int t2, k2, nn = 4, rc = 0;
            double c2, gap = 0.0;
            memset(&s2, 0, sizeof s2); s2.arate = 0.0524; s2.fa0 = 0x4000u; s2.zoom = 10.0;
            memset(hs, 0, sizeof hs);
            for (k2 = 0; k2 < 12; k2++) hs[k2][12] = 100; /* Sichthebel gehalten */
            lsil_reset(&z2);
            memset(&oprev, 0, sizeof oprev);
            for (t2 = 0; t2 < 8; t2++) {
                int kn = t2 == 0 ? -1 : (t2 == 5 ? 2 : 1);
                if (t2 == 5) nn = 5;      /* Zusatzrahmen: Vorlauf 4 -> 5 */
                la_step(&s2, hs[0]);      /* ein Satz verrechnet */
                P2 = s2;
                for (k2 = 0; k2 < nn; k2++) la_step(&P2, hs[k2]);
                rc = lsil_tick(&z2, &P2, (const uint8_t(*)[14])hs, nn, kn, 60, 0, &o2, &c2);
                if (t2 == 5) {
                    x1 = oprev;
                    la_step(&x1, hs[0]);
                    gap = fabs(la_wrap(o2.ys + z2.de[0] - x1.ys));
                    n++; if (!(rc & 2) || c2 != 0.0 || gap > 1e-9) { fail++; printf("LSIL FAIL (h) rc=%d corr=%.3g Luecke %.3g\n", rc, c2, gap); }
                }
                oprev = o2;
            }
        }
        x = sim; /* (g) gleicher Zustand, Gesetz erklaert den Tick: keine Gruppe */
        la_step(&x, st[0]);
        n++; if (lsil_validate(&sim, st[0], &x) != 0) { fail++; printf("LSIL FAIL (g) Pruefung schlug an\n"); }
    }
    {   /* (i) W761 (#240) Wiedergabe: keine eigenen Saetze (n = 0, Ring steht: knew = 0), der aufgezeichnete VT dreht seine
         * Sicht 10 Ticks um je 0,02 rad. Das Nachfuehren nimmt jede Aenderung als Versatz (Anzeige - Simulation) und baut ihn
         * ab - als Sicht-Korrektur C drehte das die Replay-Kamera kurz weg und zurueck (Ursache). Regel: Spielmodus 2
         * (Wiedergabe) sagt nichts vorher (la_mode_predicts), die Anzeige ist dann die Simulation. */
        la_state_t P, o;
        lsil_t z;
        double corr, emax = 0.0, rest = 0.0;
        int t;
        memset(&P, 0, sizeof P);
        P.arate = 0.06; P.fa0 = 0x4000u; P.zoom = 10.0;
        lsil_reset(&z);
        for (t = 0; t < 60; t++) {
            if (t >= 5 && t < 15) { P.ys = la_wrap(P.ys + 0.02); P.yt = P.ys; }
            lsil_tick(&z, &P, NULL, 0, t ? 0 : -1, 60, 0, &o, &corr);
            if (fabs(la_wrap(o.ys - P.ys)) > emax) emax = fabs(la_wrap(o.ys - P.ys));
            if (t == 59) rest = fabs(la_wrap(o.ys - P.ys));
        }
        n++; if (emax < 0.03 || rest > 1e-3) { fail++; printf("LSIL FAIL (i) Wiedergabe-Versatz max %.4f rest %.5f\n", emax, rest); }
        n++; if (la_mode_predicts(LA_GAME_MODE_PLAYBACK) || la_mode_predicts(2u)) { fail++; printf("LSIL FAIL (i) Wiedergabe sagt vorher\n"); }
        n++; if (!la_mode_predicts(0u) || !la_mode_predicts(1u) || !la_mode_predicts(3u)) { fail++; printf("LSIL FAIL (i) Einsatz ohne Vorgriff\n"); }
        printf("LSIL (W761): Wiedergabe ohne eigene Saetze - Nachfuehr-Versatz bis %.2f Grad (vorher als Kameradrehung), Regel Spielmodus 2 = kein Vorgriff\n",
               emax * 180.0 / LA_PI);
    }
    printf("LSIL (W613): %d Faelle (Ringfuellstand, exakte Fortsetzung, Verwerfen stetig mit Abbau, settle 0, Klemmung, Tick-Pruefung, Einfrieren stetig): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W394 LOC-HUD-VIEW / LOC-VIEW-PERFRAME (loc_hud_math.h) ---------- */
static void test_lochud(void)
{
    int n = 0, fail = 0, v, k, a, b;
    /* (a) Umrechnung Zielhebel Block -> Satz (belegt C2/C3): Totzone 0x7F/0x80, sonst Stufen */
    n++; if (lh_conv_aim(0x7F) != 0 || lh_conv_aim(0x80) != 0) { fail++; }
    n++; if (lh_conv_aim(0xFF) != 127 || lh_conv_aim(0x00) != -127 || lh_conv_aim(0x81) != 1 || lh_conv_aim(0x7E) != -1) { fail++; }
    { uint8_t f4[4]; lh_axes_to_frame(123, 123, 0, 0, f4); n++; if ((int8_t)f4[0] != -4 || (int8_t)f4[1] != 4 || (int8_t)f4[3] != -1) { fail++; } }
    /* (b) Vorschau-Satz = Satz, den der Poll mit den neuen Achsen liefern wuerde (alle Achsen, Grenzen eingeschlossen) */
    for (a = 0; a < 256; a += 3)
        for (b = 0; b < 256; b += 5) {
            uint8_t base[14], out[14], exp4[4], fin[4];
            int have[4] = {1, 1, 1, 1};
            int sx0 = (a % 255) - 127, sx1 = (b % 255) - 127;
            memset(base, 0x5A, sizeof base);
            fin[0] = (uint8_t)a; fin[1] = (uint8_t)b; fin[2] = (uint8_t)(int8_t)sx0; fin[3] = (uint8_t)(int8_t)sx1;
            lh_axes_to_frame(a, b, sx0, sx1, base + 10);
            lh_frame(base, fin, b, a, sx1, sx0, have, out);
            lh_axes_to_frame(b, a, sx1, sx0, exp4);
            n++; if (memcmp(out + 10, exp4, 4) != 0 || memcmp(out, base, 10) != 0) { fail++; }
        }
    { /* ohne have: Satz unveraendert */
        uint8_t base[14], out[14], fin[4] = {0x90, 0x70, 5, 250};
        int have[4] = {0, 0, 0, 0};
        for (k = 0; k < 14; k++) base[k] = (uint8_t)(k * 17);
        lh_frame(base, fin, 0xFF, 0x00, 127, -127, have, out);
        n++; if (memcmp(base, out, 14) != 0) { fail++; }
    }
    /* (c) Mischung: w 0 -> Basis, 1 -> voller Schritt, Umbruch bei +-pi (Gewicht aus der Bildzeit: lh_rep_weight, W505/W618) */
    {
        la_state_t p, s1;
        double o[4];
        memset(&p, 0, sizeof p); memset(&s1, 0, sizeof s1);
        p.ys = 3.10; s1.ys = -3.10; p.ax = 0.2; s1.ax = 0.3; p.ps = -0.1; s1.ps = 0.1; p.ay = 0.0; s1.ay = -0.04;
        lh_blend(&p, &s1, 0.0, o); n++; if (fabs(o[0] - 3.10) > 1e-12 || fabs(o[2] - 0.2) > 1e-12) { fail++; }
        lh_blend(&p, &s1, 1.0, o); n++; if (fabs(o[0] + 3.10) > 1e-9 || fabs(o[2] - 0.3) > 1e-12 || fabs(o[3] + 0.04) > 1e-12) { fail++; }
        lh_blend(&p, &s1, 0.5, o); n++; if (fabs(fabs(o[0]) - LA_PI) > 1e-9 || fabs(o[1]) > 1e-12) { fail++; } /* ueber +-pi, nicht durch 0 */
    }
    /* (d) Stetigkeit am Uebergang: naechste Vorhersage = voller Schritt (gleicher Satz) -> Anzeige springt nicht */
    {
        uint32_t r = 7u;
        for (v = 0; v < 2000; v++) {
            la_state_t p, s1, p2;
            uint8_t in[14];
            double o1[4], o2[4];
            memset(&p, 0, sizeof p);
            r = r * 1664525u + 1013904223u;
            p.fa0 = 0x4000u; p.zoom = (double)(r % 56u); p.arate = 0.05;
            p.ys = ((int)(r >> 8) % 1000) * 0.001; p.yt = p.ys + 0.1; p.ax = 0.1; p.ay = -0.05;
            memset(in, 0, sizeof in);
            r = r * 1664525u + 1013904223u;
            in[10] = (uint8_t)(r >> 8); in[11] = (uint8_t)(r >> 16); in[12] = (uint8_t)(r >> 20); in[13] = (uint8_t)(r >> 24);
            s1 = p;
            if (!la_step(&s1, in)) { continue; }
            p2 = s1; /* Simulation hat den Satz uebernommen */
            lh_blend(&p, &s1, 1.0, o1);   /* gehalten bis zur Vorhersage */
            lh_blend(&p2, &p2, 0.0, o2);  /* neue Basis, w = 0 */
            n++; if (fabs(la_wrap(o1[0] - o2[0])) + fabs(la_wrap(o1[1] - o2[1])) + fabs(o1[2] - o2[2]) + fabs(o1[3] - o2[3]) > 1e-12) { fail++; }
        }
    }
    /* (e) Marken-Verschiebung: ohne Korrektur c/w - a, hinter der Kamera keine, Grenze +-0,5 */
    {
        double c[4] = {0.3, -0.2, 0.5, 2.0}, dx, dy;
        float C[16];
        n++; if (!lh_mark_shift(c, NULL, 0.1, -0.05, &dx, &dy) || fabs(dx - 0.05) > 1e-12 || fabs(dy + 0.05) > 1e-12) { fail++; }
        c[3] = -1.0; n++; if (lh_mark_shift(c, NULL, 0.0, 0.0, &dx, &dy)) { fail++; }
        c[3] = 0.5; c[0] = 2.0; n++; if (!lh_mark_shift(c, NULL, 0.0, 0.0, &dx, &dy) || dx != 0.5) { fail++; }
        /* mit Kamera-Korrektur (W376 la_cam_corr): Marke folgt einem Weltpunkt unter der korrigierten Kamera */
        {
            static const double up[3] = {0.0, 1.0, 0.0};
            double VP[16], Cd[16], q[3] = {200.0, 50.0, 3000.0}, cq[4], bq[4];
            memset(VP, 0, sizeof VP);
            VP[0] = 1.3; VP[5] = 1.73; VP[10] = 1.0; VP[11] = 1.0; VP[14] = -10.0; /* Blick +z, w = z */
            if (la_cam_corr(Cd, VP, up, 0.05, -0.02)) {
                for (k = 0; k < 16; k++) { C[k] = (float)Cd[k]; }
                for (k = 0; k < 4; k++) { cq[k] = q[0] * VP[k] + q[1] * VP[4 + k] + q[2] * VP[8 + k] + VP[12 + k]; }
                for (k = 0; k < 4; k++) { bq[k] = cq[0] * Cd[k] + cq[1] * Cd[4 + k] + cq[2] * Cd[8 + k] + cq[3] * Cd[12 + k]; }
                n++; if (!lh_mark_shift(cq, C, cq[0] / cq[3], cq[1] / cq[3], &dx, &dy) ||
                         fabs(dx - (bq[0] / bq[3] - cq[0] / cq[3])) > 1e-5 || fabs(dy - (bq[1] / bq[3] - cq[1] / cq[3])) > 1e-5 ||
                         fabs(dx) < 1e-3) { fail++; }
            } else { n++; fail++; }
        }
    }
    printf("LOCHUD (W394): %d Faelle (Umrechnung Block/Satz, Vorschau-Satz, Gewicht/Mischung, Stetigkeit am Uebergang, Marken-Verschiebung): %d Fehler\n", n, fail);
    g_fail += fail;
}

/* ---------- W439 LOC-RETICLE-JUMP: Fadenkreuz im Zwischenbild stetig (gelerpte und exakte Draws am Soll) ----------
 * Simulierte Mitte springt je Tick um bis zu 0,3 NDC (schnelles Zielen), Soll = Sicht je Bild. Gezeichnet: gelerpter Draw
 * lerp(a, b, t) + r, exakter Draw b + Verschiebung. Mit lh_ret_exact_shift liegen beide am Soll (Fehler < 1e-6), mit der
 * alten Verschiebung r lag der exakte Draw um (1 - t) * (b - a) daneben (Gegenprobe). */
static void test_ret439(void)
{
    int n = 0, fail = 0, i, k, old_bad = 0;
    uint32_t rnd = 439u;
    for (i = 0; i < 400; i++) {
        float a[2], b[2];
        double e[2], s[2], r[2], t, gl[2], gx[2], go[2];
        rnd = rnd * 1664525u + 1013904223u; a[0] = (float)(((rnd >> 8) % 2000u) / 1000.0 - 1.0);
        rnd = rnd * 1664525u + 1013904223u; a[1] = (float)(((rnd >> 8) % 2000u) / 1000.0 - 1.0);
        rnd = rnd * 1664525u + 1013904223u; b[0] = a[0] + (float)(((rnd >> 8) % 600u) / 1000.0 - 0.3);
        rnd = rnd * 1664525u + 1013904223u; b[1] = a[1] + (float)(((rnd >> 8) % 600u) / 1000.0 - 0.3);
        for (k = 1; k < 8; k++) {
            t = k / 8.0;
            rnd = rnd * 1664525u + 1013904223u;
            s[0] = b[0] + ((rnd >> 8) % 200u) / 1000.0 - 0.1;
            s[1] = b[1] - ((rnd >> 16) % 200u) / 1000.0 + 0.1;
            r[0] = s[0] - (a[0] + (b[0] - a[0]) * t);
            r[1] = s[1] - (a[1] + (b[1] - a[1]) * t);
            lh_ret_exact_shift(r[0], r[1], a, b, t, 1, e);
            gl[0] = a[0] + (b[0] - a[0]) * t + r[0]; gl[1] = a[1] + (b[1] - a[1]) * t + r[1]; /* gelerpt */
            gx[0] = b[0] + e[0]; gx[1] = b[1] + e[1];                                     /* exakt, neu */
            go[0] = b[0] + r[0]; go[1] = b[1] + r[1];                                     /* exakt, alt */
            n++;
            if (fabs(gl[0] - s[0]) > 1e-6 || fabs(gl[1] - s[1]) > 1e-6 || fabs(gx[0] - s[0]) > 1e-6 ||
                fabs(gx[1] - s[1]) > 1e-6) { fail++; }
            if (fabs(go[0] - s[0]) > 0.02 || fabs(go[1] - s[1]) > 0.02) { old_bad++; }
        }
        lh_ret_exact_shift(0.1, -0.2, a, b, 0.5, 0, e); /* ohne Zwischenbild: unveraendert r */
        n++; if (e[0] != 0.1 || e[1] != -0.2) { fail++; }
    }
    n++; if (old_bad < 1000) { fail++; } /* Gegenprobe: alte Verschiebung lag fuer exakte Draws daneben */
    printf("RET439 (W439): %d Faelle (Fadenkreuz gelerpt/exakt am Soll, ohne Zwischenbild unveraendert, Gegenprobe alt %d daneben): %d Fehler\n",
           n, old_bad, fail);
    g_fail += fail;
}

/* ---------- W444 LOC-RETICLE-MARK: Fadenkreuz-Teile robust erkennen (loc_ret_mark.h) ----------
 * Synthetische Listen wie im Lauf A0 gemessen: Ring (40 Vertices) folgt der Formel-Mitte, Kreuz (8, 4 x 4, 24) bewegt sich
 * eigenstaendig (bis 0,34 NDC daneben); dazu fremde Draws: gleiche Gruppe 8 Vertices andere Form (mal im Kasten, mal mit
 * falschem Zuordnungs-Partner), gleiche Gruppe 4 Vertices gleicher Form ruhend daneben, andere Gruppe gleicher Ring.
 * Soll: ab der zweiten Liste immer 7 von 7, nie ein fremder; Einblend-Animation (Formwechsel) und Gedaechtnis-Fall;
 * Gegenprobe alte Pruefung (nur Start-Regel) verliert Teile. */
typedef struct { unsigned nv; float ox, oy; float s[3][2]; int cross; } rm_tpl_t;
static const rm_tpl_t rm_tpl[7] = {
    {40, -0.123f, 0.064f, {{0.123f, -0.158f}, {0.246f, -0.045f}, {0.029f, 0.059f}}, 0},
    {8, 0.0f, 0.078f, {{-0.039f, -0.078f}, {0.0f, -0.117f}, {0.078f, -0.078f}}, 1},
    {4, 0.086f, 0.0f, {{0.035f, 0.020f}, {0.035f, -0.020f}, {0.0f, 0.0f}}, 1},
    {4, -0.086f, 0.0f, {{-0.035f, -0.020f}, {-0.035f, 0.020f}, {0.0f, 0.0f}}, 1},
    {24, -0.059f, 0.039f, {{0.117f, 0.020f}, {0.117f, -0.098f}, {0.059f, -0.042f}}, 1},
    {4, -0.086f, 0.0f, {{-0.035f, -0.020f}, {-0.035f, 0.020f}, {0.0f, 0.0f}}, 1},
    {4, 0.086f, 0.0f, {{0.035f, 0.020f}, {0.035f, -0.020f}, {0.0f, 0.0f}}, 1},
};
static void rm_part(lrm_part_t *p, unsigned nv, unsigned grp, float x, float y, const float s[3][2])
{
    int k;
    p->nv = nv; p->grp = grp; p->p[0][0] = x; p->p[0][1] = y;
    for (k = 0; k < 3; k++) { p->p[k + 1][0] = x + s[k][0]; p->p[k + 1][1] = y + s[k][1]; }
}
static void test_retmark444(void)
{
    enum { G = 0xdb10b36fu, T = 1200 };
    static const float fs[3][2] = {{-0.028f, -0.083f}, {-0.017f, -0.024f}, {-0.017f, -0.024f}}; /* fremd 8 (gemessen) */
    int n = 0, fail = 0, old_lost = 0, fremd_marked = 0, lost_new = 0, tick, mode, nform = 0, npair = 0, nseed = 0;
    uint32_t rnd = 444u;
    for (mode = 0; mode < 3; mode++) { /* 0 normal, 1 Einblend-Animation der 4er-Teile, 2 Vorliste ohne Fadenkreuz (Gedaechtnis) */
        lrm_part_t prev[LRM_MAXP];
        lrm_mem_t mem[LRM_MAXP];
        int np = 0, nmem = 0, prev_src[LRM_MAXP];
        float rc[2] = {0.0f, 0.0f}, rca[2] = {0.0f, 0.0f}, cx = 0.0f, cy = 0.0f, vx = 0.0f, vy = 0.0f, fx = 0.3f, fy = 0.02f;
        float last[11][2];
        int have_last = 0, q0;
        for (q0 = 0; q0 < 11; q0++) { last[q0][0] = last[q0][1] = 9.0f; }
        for (tick = 0; tick < T; tick++) {
            lrm_cand_t c[LRM_MAXC];
            lrm_part_t mk[LRM_MAXP];
            unsigned char why[LRM_MAXC];
            int src[LRM_MAXC], nc = 0, ord[11], i, j, moved, nmk = 0, nfr = 0, nmk_old = 0, nm = 0, gap;
            float anim = (mode == 1 && tick >= 300 && tick < 306) ? (float)(306 - tick) / 6.0f : 0.0f;
            gap = mode == 2 && tick % 25 == 0; /* Vorliste ohne Fadenkreuz: nur Gedaechtnis */
            rca[0] = rc[0]; rca[1] = rc[1];
            rnd = rnd * 1664525u + 1013904223u;
            if (tick > 2) { /* Formel-Mitte: Zielen bis 0,3 NDC je Tick (Phasen), Kreuz eigenstaendig bis 0,34 daneben */
                int ph = (tick / 40) % 4;
                float st = ph == 0 ? 0.0f : (ph == 1 ? 0.05f : (ph == 2 ? 0.3f : 0.02f));
                rc[0] += st * ((float)((rnd >> 8) % 2001u) / 1000.0f - 1.0f);
                rc[1] += 0.5f * st * ((float)((rnd >> 18) % 2001u) / 1000.0f - 1.0f);
                if (rc[0] > 0.6f) { rc[0] = 0.6f; } if (rc[0] < -0.6f) { rc[0] = -0.6f; }
                if (rc[1] > 0.5f) { rc[1] = 0.5f; } if (rc[1] < -0.5f) { rc[1] = -0.5f; }
                vx += 0.01f * ((float)((rnd >> 4) % 201u) / 100.0f - 1.0f) - 0.05f * cx;
                vy += 0.004f * ((float)((rnd >> 12) % 201u) / 100.0f - 1.0f) - 0.05f * cy;
                if (vx > 0.06f) { vx = 0.06f; } if (vx < -0.06f) { vx = -0.06f; }
                cx += vx; cy += vy;
                if (cx > 0.34f) { cx = 0.34f; } if (cx < -0.34f) { cx = -0.34f; }
                if (cy > 0.15f) { cy = 0.15f; } if (cy < -0.15f) { cy = -0.15f; }
                if (ph == 0) { cx *= 0.5f; cy *= 0.5f; vx = vy = 0.0f; } /* Ruhe: Kreuz kehrt zur Mitte zurueck */
            }
            moved = fabs(rc[0] - rca[0]) + fabs(rc[1] - rca[1]) > 0.01;
            for (i = 0; i < 11; i++) { ord[i] = i; }
            for (i = 10; i > 0; i--) { /* Draw-Reihenfolge mischen (fremde auch zwischen Ring und Kreuz) */
                int t2;
                rnd = rnd * 1664525u + 1013904223u;
                j = (int)((rnd >> 8) % (unsigned)(i + 1)); t2 = ord[i]; ord[i] = ord[j]; ord[j] = t2;
            }
            if (gap) { np = 0; }
            np = lrm_prev_add_mem(prev, prev_src, np, mem, nmem, (unsigned)tick);
            for (i = 0; i < 11; i++) {
                int q = ord[i];
                lrm_cand_t *e = &c[nc];
                if (q >= 7 && tick < 5) { continue; } /* fremde erst nach dem Start (Start = alte Regel, wie bisher) */
                float x, y, s[3][2], ex, ey;
                e->prev = -1;
                if (q < 7) {
                    const rm_tpl_t *t = &rm_tpl[q];
                    memcpy(s, t->s, sizeof s);
                    if (anim > 0.0f && t->nv == 4u) { s[0][0] *= 1.0f - anim; s[1][1] += 0.03f * anim; } /* Formwechsel */
                    x = rc[0] + t->ox + (t->cross ? cx : 0.0f);
                    y = rc[1] + t->oy + (t->cross ? cy : 0.01f * (float)(tick % 7));
                    if (anim > 0.0f && t->nv == 4u) { x -= 0.05f * anim * (t->ox > 0 ? 1.0f : -1.0f); }
                    rm_part(&e->d, t->nv, G, x, y, s);
                } else if (q == 7) { /* fremd: gleiche Gruppe, 8 Vertices, andere Form, ruhend; mal im Kasten */
                    if (tick % 50 < 10) { fx = rc[0] + 0.05f; fy = rc[1] + 0.03f; }
                    rm_part(&e->d, 8u, G, fx, fy, fs);
                } else if (q == 8) { /* fremd: gleiche Gruppe, Form wie ein 4er-Teil, ruhend im Fenster */
                    rm_part(&e->d, 4u, G, 0.35f, -0.3f, rm_tpl[2].s);
                } else if (q == 9) { /* fremd: andere Gruppe, Ring-Form, in der Mitte */
                    rm_part(&e->d, 40u, G ^ 1u, rc[0] - 0.1f, rc[1] + 0.06f, rm_tpl[0].s);
                } else { /* fremd: gleiche Gruppe 24 Vertices, andere Form, ausserhalb des Fensters */
                    rm_part(&e->d, 24u, G, rc[0] + 0.9f, rc[1], fs);
                }
                src[nc] = q;
                /* Start-Regel wie render_interp: Kasten +-0,16/0,12; bewegt: wie die Formel +-0,01 (Partner = gleicher Draw) */
                ex = e->d.p[0][0] - rc[0]; ey = e->d.p[0][1] - rc[1];
                e->seed = (unsigned char)(fabs(ex) <= 0.16f && fabs(ey) <= 0.12f);
                if (e->seed && moved && have_last) {
                    float mx = (e->d.p[0][0] - last[q][0]) - (rc[0] - rca[0]);
                    float my = (e->d.p[0][1] - last[q][1]) - (rc[1] - rca[1]);
                    if (fabs(mx) > 0.01f || fabs(my) > 0.01f) { e->seed = 0; }
                }
                for (j = 0; j < np; j++) { /* simulierte Zuordnung: gleiches Teil; fremde 8 alle 3 Ticks mit dem Kreuz-8er gepaart */
                    if (prev_src[j] >= 0 && (prev_src[j] == q || (q == 7 && tick % 3 == 0 && prev_src[j] == 1))) { e->prev = j; break; }
                }
                last[q][0] = e->d.p[0][0]; last[q][1] = e->d.p[0][1];
                nc++;
            }
            have_last = 1;
            lrm_mark(prev, np, c, nc, rc, why);
            np = 0;
            for (i = 0; i < nc; i++) {
                if (src[i] < 7 && c[i].seed) { nmk_old++; }
                if (!why[i]) { continue; }
                if (src[i] < 7) { nmk++; } else { nfr++; }
                if (why[i] == LRM_FORM) { nform++; } else if (why[i] == LRM_PAIR) { npair++; } else { nseed++; }
                if (np < LRM_MAXP) { prev[np] = c[i].d; prev_src[np] = src[i]; np++; }
                if (nm < LRM_MAXP) { mk[nm++] = c[i].d; }
            }
            nmem = lrm_mem_update(mem, nmem, mk, nm, (unsigned)tick);
            if (tick >= 1) {
                n++;
                if (nmk != 7) { lost_new++; fail++; }
                if (nfr) { fremd_marked += nfr; fail++; }
                if (nmk_old < 7) { old_lost++; }
            }
        }
    }
    { /* Einzelfaelle: Form-Gleichheit, Gruppen-/Vertexzahl-Schutz; ohne Vorlage nur Start-Regel */
        lrm_part_t a, b;
        lrm_cand_t c2[3];
        unsigned char w2[3];
        float rc0[2] = {0.0f, 0.0f};
        rm_part(&a, 8u, G, 0.1f, 0.2f, rm_tpl[1].s);
        rm_part(&b, 8u, G, -0.3f, 0.4f, rm_tpl[1].s);
        n++; if (!lrm_same_shape(&a, &b)) { fail++; }
        b.grp ^= 2u; n++; if (lrm_same_shape(&a, &b)) { fail++; }
        b.grp = G; b.nv = 4u; n++; if (lrm_same_shape(&a, &b)) { fail++; }
        rm_part(&b, 8u, G, 0.1f, 0.2f, fs); n++; if (lrm_same_shape(&a, &b)) { fail++; }
        rm_part(&c2[0].d, 8u, G, 0.0f, 0.08f, rm_tpl[1].s); c2[0].seed = 1; c2[0].prev = -1;
        rm_part(&c2[1].d, 4u, G, 0.3f, 0.0f, rm_tpl[2].s); c2[1].seed = 0; c2[1].prev = -1;
        rm_part(&c2[2].d, 40u, G, -0.12f, 0.06f, rm_tpl[0].s); c2[2].seed = 1; c2[2].prev = -1;
        n++; if (lrm_mark(NULL, 0, c2, 3, rc0, w2) != 2 || w2[0] != LRM_SEED || w2[1] || w2[2] != LRM_SEED) { fail++; }
        c2[2].d.grp = G ^ 4u; /* mit Vorlage: Start-Kandidat anderer Gruppe = fremd */
        n++; if (lrm_mark(&a, 1, c2, 3, rc0, w2) != 1 || w2[0] != LRM_FORM || w2[2]) { fail++; }
    }
    n++; if (old_lost < 100) { fail++; } /* Gegenprobe: alte Pruefung verliert beim Drehen Teile */
    n++; if (!npair || !nseed || !nform) { fail++; } /* alle drei Regeln kamen vor */
    printf("RETMARK444 (W444): %d Faelle (7 von 7 ab der 2. Liste, Einblend-Animation, Gedaechtnis-Fall, fremde Draws nie markiert; "
           "Teile Form %d Partner %d Start %d; neu fehlend %d, fremd markiert %d; Gegenprobe alt: %d Listen mit fehlenden Teilen): %d Fehler\n",
           n, nform, npair, nseed, lost_new, fremd_marked, old_lost, fail);
    g_fail += fail;
}

/* W652 LOC-HUD-DRIFT (#197): Ein fremdes HUD-Element derselben Zeichengruppe mit eigenem Teil-Typ (Nutzerfall: Sechseck
 * mit Linien, wandert eigenstaendig) liegt im Kasten um die Formel-Mitte, waehrend das Fadenkreuz ruht oder darueber
 * streicht. Soll: nie markiert (nie um den Vorsprung des Fadenkreuzes verschoben), das Fadenkreuz bleibt 7 von 7.
 * Gegenprobe: Listen, in denen es die Start-Regel erfuellte, obwohl das Fadenkreuz bekannt war (vorher markiert).
 * Waffenwechsel (neuer Teilesatz, alle Typen neu): spaetestens nach Ablauf des Gedaechtnisses wieder 7 von 7. */
static int rm652_list(lrm_part_t *prev, int *np, lrm_mem_t *mem, int *nmem, unsigned tick, const float rc[2],
                      const float rca[2], int set, const float hx[2], int with_hex, int *hex_marked, int *hex_seed_known)
{
    static const float hs[3][2] = {{0.022f, 0.0f}, {0.033f, -0.019f}, {0.011f, -0.019f}}; /* Sechseck (Form frei gewaehlt) */
    lrm_cand_t c[LRM_MAXC];
    unsigned char why[LRM_MAXC];
    lrm_part_t mk[LRM_MAXP];
    int nc = 0, i, nm = 0, nmk = 0, moved = fabs(rc[0] - rca[0]) + fabs(rc[1] - rca[1]) > 0.01;
    int prev_src[LRM_MAXP];
    *np = lrm_prev_add_mem(prev, prev_src, *np, mem, *nmem, tick);
    for (i = 0; i < 7; i++) {
        const rm_tpl_t *t = &rm_tpl[i];
        lrm_cand_t *e = &c[nc++];
        rm_part(&e->d, t->nv + (set ? 2u : 0u), 0x652u, rc[0] + t->ox, rc[1] + t->oy, t->s);
        e->prev = -1;
        e->seed = (unsigned char)(fabs(t->ox) <= 0.16f && fabs(t->oy) <= 0.12f); /* Teile bewegen sich mit der Formel */
    }
    if (with_hex) {
        lrm_cand_t *e = &c[nc++];
        float ex = hx[0] - rc[0], ey = hx[1] - rc[1];
        rm_part(&e->d, 14u, 0x652u, hx[0], hx[1], hs);
        e->prev = -1;
        e->seed = (unsigned char)(fabs(ex) <= 0.16f && fabs(ey) <= 0.12f && !moved); /* ruhendes Fadenkreuz: keine Bewegungspruefung */
        if (e->seed && *np > 0) { (*hex_seed_known)++; }
    }
    lrm_mark(prev, *np, c, nc, rc, why);
    *np = 0;
    for (i = 0; i < nc; i++) {
        if (!why[i]) { continue; }
        if (i == 7) { (*hex_marked)++; } else { nmk++; }
        if (*np < LRM_MAXP) { prev[(*np)++] = c[i].d; }
        if (nm < LRM_MAXP) { mk[nm++] = c[i].d; }
    }
    *nmem = lrm_mem_update(mem, *nmem, mk, nm, tick);
    return nmk;
}
static void test_retmark652(void)
{
    enum { T = 1600, SWITCH = 1000 };
    int n = 0, fail = 0, hex_marked = 0, hex_seed_known = 0, lost = 0, recovered_at = -1, tick;
    lrm_part_t prev[LRM_MAXP];
    lrm_mem_t mem[LRM_MAXP];
    int np = 0, nmem = 0;
    float rc[2] = {0.0f, 0.0f}, rca[2], hx[2] = {-0.6f, -0.02f};
    for (tick = 0; tick < T; tick++) {
        int ph = (tick / 30) % 4, set = tick >= SWITCH, nmk;
        rca[0] = rc[0]; rca[1] = rc[1];
        /* Fadenkreuz: ruht (Phase 0/2), streicht ueber das Sechseck (1), springt bis 0,3 NDC je Tick zurueck (3) */
        if (ph == 1) { rc[0] += 0.02f; } else if (ph == 3) { rc[0] -= rc[0] > 0.3f ? 0.3f : rc[0] * 0.5f; }
        if (rc[0] > 0.6f) { rc[0] = 0.6f; }
        hx[0] += 0.004f; if (hx[0] > 0.6f) { hx[0] = -0.6f; } /* Sechseck wandert eigenstaendig durch das Fenster */
        hx[1] = -0.02f + 0.01f * (float)(tick % 5);
        nmk = rm652_list(prev, &np, mem, &nmem, (unsigned)tick, rc, rca, set, hx, 1, &hex_marked, &hex_seed_known);
        if (tick >= 1 && tick < SWITCH) { n++; if (nmk != 7) { lost++; fail++; } }
        if (set && nmk == 7 && recovered_at < 0) { recovered_at = tick - SWITCH; }
    }
    n++; if (hex_marked) { fail++; }                                  /* fremdes Element nie markiert */
    n++; if (hex_seed_known < 20) { fail++; }                          /* Gegenprobe: Lage trat auf (vorher markiert) */
    n++; if (recovered_at < 0 || recovered_at > (int)LRM_MEMT + 2) { fail++; } /* Waffenwechsel: neuer Satz wieder erkannt */
    { /* Einzelfall: Vorlage vollstaendig, neuer Typ im Kasten (Start-Regel) = fremd; fehlendes bekanntes Teil per Start-Regel */
        lrm_part_t tp[2];
        lrm_cand_t c2[2];
        unsigned char w2[2];
        float r0[2] = {0.0f, 0.0f};
        rm_part(&tp[0], 8u, 0x652u, 0.0f, 0.078f, rm_tpl[1].s);
        rm_part(&tp[1], 24u, 0x652u, -0.059f, 0.039f, rm_tpl[4].s);
        rm_part(&c2[0].d, 8u, 0x652u, 0.0f, 0.078f, rm_tpl[1].s); c2[0].seed = 1; c2[0].prev = -1;
        rm_part(&c2[1].d, 14u, 0x652u, 0.05f, 0.0f, rm_tpl[1].s); c2[1].seed = 1; c2[1].prev = -1;
        n++; if (lrm_mark(tp, 2, c2, 2, r0, w2) != 1 || w2[0] != LRM_FORM || w2[1]) { fail++; }
        rm_part(&c2[1].d, 24u, 0x652u, 0.4f, 0.0f, rm_tpl[0].s); /* bekannter Typ 24, Form gewechselt, Vorlagen-24 frei */
        n++; if (lrm_mark(tp, 2, c2, 2, r0, w2) != 2 || w2[1] != LRM_SEED) { fail++; }
    }
    printf("RETMARK652 (W652): %d Faelle (fremdes HUD-Element eigenen Typs im Kasten nie markiert, Fadenkreuz 7 von 7, "
           "Waffenwechsel neu erkannt nach %d Ticks; Gegenprobe Start-Regel bei bekanntem Fadenkreuz %d Listen, markiert %d, "
           "fehlend %d): %d Fehler\n", n, recovered_at, hex_seed_known, hex_marked, lost, fail);
    g_fail += fail;
}

/* W678 MONFX-GRAIN (GitHub #201): Monitor-Korn je angezeigtem Bild (render_interp_grain.h).
 * (a) Versatz-Regel: 0 im Tick-Bild (t = 0/1), ohne Korn-Stufen und im Korn-Takt Spieltakt (W683); sonst in [0, 1),
 *     deterministisch, je Zwischenbild neu, in u und v ueber eine Texturbreite gleichverteilt (alle 128 Texelspalten
 *     und -zeilen getroffen), u und v unabhaengig.
 * (b) RQ-VS auf der GPU (Spiel-Programme): Korn-Felder 0 -> alle Ausgaben bitgleich zum VS ohne Korn-Block (Tick-Bild
 *     bitgleich); gr_st/gr_d gesetzt -> nur tK.xy der gewaehlten Stufen um gr_d * w verschoben, alles andere bitgleich.
 * (c) IM-VS-Block nur Stufe 0.
 * W683 GRAIN-CLOCK: Korn-Takt als Einstellung (monitor_grain_clock): (d) Spieltakt gibt in keinem Bild einen Versatz
 *     (Korn-Felder ueber ip_grain_fields alle 0, auch fuer ungueltige Stufen ausser 0), Je Bild ist Standard
 *     (kSbOrigFlag: orig 0, Experimental, live, Gruppe Monitor); auf der GPU ist ein Zwischenbild im Spieltakt
 *     bitgleich zum VS ohne Korn-Block (= Stand vor W678), das Tick-Bild in beiden Stufen bitgleich. */
static void g678_draw(ID3D11VertexShader *vs, ID3D11InputLayout *lay, ID3D11Buffer *b3, ID3D11Buffer *vb0,
                      ID3D11Buffer *vb2, UINT st2, ID3D11PixelShader *ps, unsigned gst, const float gdu[2], float got[NRT][4])
{
    float b0d[20];
    ID3D11Buffer *b0;
    UINT st0 = 40, off = 0;
    unsigned q;
    memset(b0d, 0, sizeof b0d);
    b0d[0] = b0d[5] = b0d[10] = b0d[15] = 1.0f;
    memcpy((char *)b0d + IP_GRAIN_B0_ST, &gst, 4);
    memcpy((char *)b0d + IP_GRAIN_B0_DU, gdu, 8);
    b0 = mkbuf(D3D11_BIND_CONSTANT_BUFFER, b0d, sizeof b0d);
    ID3D11DeviceContext_IASetInputLayout(g_c, lay);
    ID3D11DeviceContext_IASetVertexBuffers(g_c, 0, 1, &vb0, &st0, &off);
    ID3D11DeviceContext_IASetVertexBuffers(g_c, 2, 1, &vb2, &st2, &off);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_c, D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    ID3D11DeviceContext_VSSetShader(g_c, vs, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(g_c, 0, 1, &b0);
    ID3D11DeviceContext_VSSetConstantBuffers(g_c, 3, 1, &b3);
    ID3D11DeviceContext_PSSetShader(g_c, ps, NULL, 0);
    ID3D11DeviceContext_OMSetRenderTargets(g_c, NRT, g_rtv, NULL);
    setvp();
    {
        float z[4] = { -9, -9, -9, -9 };
        for (q = 0; q < NRT; q++) { ID3D11DeviceContext_ClearRenderTargetView(g_c, g_rtv[q], z); }
    }
    ID3D11DeviceContext_Draw(g_c, 1, 0);
    for (q = 0; q < NRT; q++) { readrt((int)q, got[q]); }
    ID3D11Buffer_Release(b0);
}

static void test_grain678(void)
{
    static const int trt[4] = { 2, 3, 5, 6 }; /* Ziele von t0, t1, t2, t3 (kVsOutPS) */
    static char src[65536], ref[65536];
    int fail = 0, n = 0, progs = 0;
    unsigned t, k, i, bins[2][128];
    float mean[2] = { 0.0f, 0.0f }, cuv = 0.0f, d0[2], d1[2];
    char line[256];
    ID3DBlob *psb = compile(kVsOutPS, "ps_4_0");
    ID3D11PixelShader *ps = NULL;
    /* (a) Versatz-Regel */
    for (k = 0; k < (unsigned)IP_GRAIN_CLOCK_N; k++) { /* W683: Tick-Bild in beiden Stufen ohne Versatz */
        n++; if (ip_grain_d(8u, 100u, 0.0f, 3u, (int)k, d0) || d0[0] != 0.0f || d0[1] != 0.0f ||
                 ip_grain_d(8u, 100u, 1.0f, 3u, (int)k, d1) || d1[0] != 0.0f || d1[1] != 0.0f) {
            printf("GRAIN678 FAIL Tick-Bild t=0/1 mit Versatz (Korn-Takt %u)\n", k); fail++; }
    }
    n++; if (ip_grain_d(0u, 100u, 0.5f, 3u, IP_GRAIN_CLOCK_FRAME, d0) || d0[0] != 0.0f) { printf("GRAIN678 FAIL Versatz ohne Korn-Stufe\n"); fail++; }
    { /* (d) W683 Spieltakt: kein Bild mit Versatz, Korn-Felder alle 0 (auch ungueltige Stufen 2, -1); Standard Je Bild */
        unsigned char f[80], z[12];
        int bad = 0, of = 0, cl;
        static const int kCl[3] = { IP_GRAIN_CLOCK_TICK, 2, -1 };
        memset(z, 0, sizeof z);
        for (cl = 0; cl < 3; cl++) {
            for (t = 0; t < 200u; t++) {
                for (k = 0; k <= 6u; k++) {
                    memset(f, 0xCD, sizeof f);
                    ip_grain_fields(f, 15u, 900u + t, (float)k / 6.0f, t & 7u, kCl[cl]);
                    if (ip_grain_d(15u, 900u + t, (float)k / 6.0f, t & 7u, kCl[cl], d0) || d0[0] != 0.0f || d0[1] != 0.0f ||
                        memcmp(f + IP_GRAIN_B0_ST, z, 12) != 0 || f[67] != 0xCD) { bad++; }
                }
            }
        }
        n++; if (bad) { printf("GRAIN678 FAIL Spieltakt: %d Bilder mit Korn-Versatz/-Feldern\n", bad); fail++; }
        memset(f, 0, sizeof f);
        ip_grain_fields(f, 8u, 77u, 0.5f, 5u, IP_GRAIN_CLOCK_FRAME);
        (void)ip_grain_d(8u, 77u, 0.5f, 5u, IP_GRAIN_CLOCK_FRAME, d0);
        n++; if (*(unsigned *)(f + IP_GRAIN_B0_ST) != 8u || memcmp(f + IP_GRAIN_B0_DU, d0, 8) != 0) {
            printf("GRAIN678 FAIL Je Bild: Korn-Felder (ip_grain_fields) passen nicht zu ip_grain_d\n"); fail++; }
        for (i = 0; i < (unsigned)(sizeof kSbOrigFlag / sizeof kSbOrigFlag[0]); i++) {
            if (strcmp(kSbOrigFlag[i].key, "monitor_grain_clock") != 0) { continue; }
            of++;
            n++; if (kSbOrigFlag[i].orig != IP_GRAIN_CLOCK_FRAME || !kSbOrigFlag[i].det || !kSbOrigFlag[i].live ||
                     kSbOrigFlag[i].grp != SB_OFG_MONITOR) {
                printf("GRAIN678 FAIL kSbOrigFlag monitor_grain_clock (orig %d det %d live %d)\n", kSbOrigFlag[i].orig,
                       kSbOrigFlag[i].det, kSbOrigFlag[i].live); fail++; }
        }
        n++; if (of != 1) { printf("GRAIN678 FAIL monitor_grain_clock %d mal in kSbOrigFlag\n", of); fail++; }
    }
    (void)ip_grain_d(8u, 77u, 1.0f / 3.0f, 5u, IP_GRAIN_CLOCK_FRAME, d0); (void)ip_grain_d(8u, 77u, 1.0f / 3.0f, 5u, IP_GRAIN_CLOCK_FRAME, d1);
    n++; if (memcmp(d0, d1, sizeof d0) != 0) { printf("GRAIN678 FAIL nicht deterministisch\n"); fail++; }
    memset(bins, 0, sizeof bins);
    {
        unsigned same = 0, bad = 0, nb = 0, c;
        for (t = 0; t < 2000u; t++) { /* 2000 Ticks x 5 Zwischenbilder (120 FPS bei 20 Hz) */
            float prev[2] = { -1.0f, -1.0f };
            for (k = 1; k < 6u; k++) {
                float d[2];
                if (!ip_grain_d(8u, 5000u + t, (float)k / 6.0f, 7u, IP_GRAIN_CLOCK_FRAME, d)) { bad++; continue; }
                for (c = 0; c < 2u; c++) {
                    if (!(d[c] >= 0.0f && d[c] < 1.0f)) { bad++; continue; }
                    bins[c][(unsigned)(d[c] * 128.0f) & 127u]++;
                    mean[c] += d[c];
                }
                if (d[0] == prev[0] || d[1] == prev[1]) { same++; }
                prev[0] = d[0]; prev[1] = d[1];
                cuv += (d[0] - 0.5f) * (d[1] - 0.5f);
            }
        }
        mean[0] /= 10000.0f; mean[1] /= 10000.0f; cuv /= 10000.0f / 12.0f; /* Korrelation u/v (Varianz 1/12) */
        for (c = 0; c < 2u; c++) { for (i = 0; i < 128u; i++) { if (bins[c][i] < 30u || bins[c][i] > 130u) { nb++; } } } /* erwartet je 78 */
        n++; if (bad) { printf("GRAIN678 FAIL %u Versaetze ausserhalb [0,1)\n", bad); fail++; }
        n++; if (same) { printf("GRAIN678 FAIL %u Zwischenbilder mit gleichem Korn wie das vorige\n", same); fail++; }
        n++; if (nb || fabsf(mean[0] - 0.5f) > 0.02f || fabsf(mean[1] - 0.5f) > 0.02f || fabsf(cuv) > 0.05f) {
            printf("GRAIN678 FAIL Verteilung: %u Texelspalten/-zeilen auffaellig, Mittel %.3f/%.3f, Korrelation u/v %.3f\n", nb,
                   mean[0], mean[1], cuv); fail++; }
        (void)ip_grain_d(8u, 5000u, 0.5f, 7u, IP_GRAIN_CLOCK_FRAME, d0); (void)ip_grain_d(8u, 5000u, 0.5f, 8u, IP_GRAIN_CLOCK_FRAME, d1);
        n++; if (d0[0] == d1[0]) { printf("GRAIN678 FAIL zwei Korn-Draws gleich\n"); fail++; }
    }
    /* (c) IM-Block */
    n++; if (!strstr(IP_GRAIN_IM_HLSL, "o.uv += gr_d") || strstr(IP_GRAIN_IM_HLSL, "t3")) { printf("GRAIN678 FAIL IM-Block\n"); fail++; }
    /* (b) RQ-VS auf der GPU */
    if (!psb) { g_fail++; return; }
    ID3D11Device_CreatePixelShader(g_d, psb->lpVtbl->GetBufferPointer(psb), psb->lpVtbl->GetBufferSize(psb), NULL, &ps);
    psb->lpVtbl->Release(psb);
    for (t = 0; t < sizeof st_vs / sizeof st_vs[0] && progs < 4; t++) {
        rqv_prog_t p;
        unsigned char cof[RQV_NCONST];
        unsigned nc = 0, nv = 0, rep;
        ID3DBlob *vb_s = NULL, *vb_r = NULL;
        ID3D11VertexShader *vs_s = NULL, *vs_r = NULL;
        ID3D11InputLayout *lay = NULL;
        D3D11_INPUT_ELEMENT_DESC el[3 + 16];
        char *cut;
        if (!rqv_decode(st_vs[t].w, st_vs[t].n, &p)) { continue; }
        if (!rqv_hlsl(&p, 0, src, sizeof src, cof, &nc)) { continue; }
        progs++;
        n++;
        cut = strstr(src, IP_GRAIN_RQ_HLSL);
        if (!cut || !strstr(src, IP_GRAIN_CB_HLSL)) { printf("GRAIN678 FAIL vs=0x%X ohne Korn-Block/b0-Felder\n", st_vs[t].handle); fail++; continue; }
        memcpy(ref, src, (size_t)(cut - src));
        memcpy(ref + (cut - src), cut + strlen(IP_GRAIN_RQ_HLSL), strlen(cut + strlen(IP_GRAIN_RQ_HLSL)) + 1u); /* derselbe VS ohne Korn-Block (Stand vor W678) */
        vb_s = compile(src, "vs_4_0");
        vb_r = compile(ref, "vs_4_0");
        if (!vb_s || !vb_r) { fail++; if (vb_s) { vb_s->lpVtbl->Release(vb_s); } if (vb_r) { vb_r->lpVtbl->Release(vb_r); } continue; }
        ID3D11Device_CreateVertexShader(g_d, vb_s->lpVtbl->GetBufferPointer(vb_s), vb_s->lpVtbl->GetBufferSize(vb_s), NULL, &vs_s);
        ID3D11Device_CreateVertexShader(g_d, vb_r->lpVtbl->GetBufferPointer(vb_r), vb_r->lpVtbl->GetBufferSize(vb_r), NULL, &vs_r);
        memset(el, 0, sizeof el);
        el[0].SemanticName = "POSITION"; el[0].Format = DXGI_FORMAT_R32G32B32A32_FLOAT; el[0].AlignedByteOffset = 0;
        el[1].SemanticName = "COLOR"; el[1].Format = DXGI_FORMAT_R32G32B32A32_FLOAT; el[1].AlignedByteOffset = 16;
        el[2].SemanticName = "TEXCOORD"; el[2].Format = DXGI_FORMAT_R32G32_FLOAT; el[2].AlignedByteOffset = 32;
        for (k = 0; k < 16u; k++) {
            if (p.vinmask & (1u << k)) {
                D3D11_INPUT_ELEMENT_DESC *e = &el[3 + nv];
                e->SemanticName = "ATTR"; e->SemanticIndex = nv; e->Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
                e->InputSlot = 2; e->AlignedByteOffset = nv * 16u; nv++;
            }
        }
        if (FAILED(ID3D11Device_CreateInputLayout(g_d, el, 3 + nv, vb_s->lpVtbl->GetBufferPointer(vb_s),
                                                  vb_s->lpVtbl->GetBufferSize(vb_s), &lay))) {
            printf("GRAIN678 FAIL vs=0x%X Layout\n", st_vs[t].handle); fail++;
        }
        vb_s->lpVtbl->Release(vb_s); vb_r->lpVtbl->Release(vb_r);
        for (rep = 0; lay && vs_s && vs_r && rep < 4u; rep++) {
            float vcb[(192 + 2) * 4], xs[16 * 4], s0[10] = { 0, 0, 0.5f, 1, 0.3f, 0.6f, 0.9f, 1, 0.25f, 0.75f };
            float gr[NRT][4], gs[NRT][4], g8[NRT][4], gf[NRT][4], gt[NRT][4];
            unsigned char ft[80]; /* W683: Korn-Felder eines Zwischenbilds (t = 0,5) im Spieltakt ueber den Schreibweg */
            unsigned gtst;
            float gtdu[2];
            const float du[2] = { 0.375f + 0.0625f * (float)rep, 0.8125f - 0.125f * (float)rep }, dz[2] = { 0.0f, 0.0f };
            ID3D11Buffer *b3, *vb0, *vb2;
            unsigned q, ok = 1;
            memset(vcb, 0, sizeof vcb);
            for (k = 0; k < nc; k++) { vcb[k * 4] = frand(-1, 1); vcb[k * 4 + 1] = frand(-1, 1); vcb[k * 4 + 2] = frand(0.1f, 2); vcb[k * 4 + 3] = frand(0, 1); }
            vcb[nc * 4 + 0] = 1.0f; vcb[nc * 4 + 1] = 1.0f; vcb[nc * 4 + 2] = 1.0f;
            vcb[nc * 4 + 4] = 1.0f; vcb[nc * 4 + 5] = 1.0f; vcb[nc * 4 + 6] = 1.0f;
            for (k = 0; k < 16u * 4u; k++) { xs[k] = frand(-1, 1); }
            xs[3] = 1.0f;
            b3 = mkbuf(D3D11_BIND_CONSTANT_BUFFER, vcb, (nc + 2u) * 16u);
            vb0 = mkbuf(D3D11_BIND_VERTEX_BUFFER, s0, sizeof s0);
            vb2 = mkbuf(D3D11_BIND_VERTEX_BUFFER, xs, nv ? nv * 16u : 16u);
            g678_draw(vs_r, lay, b3, vb0, vb2, nv ? nv * 16u : 16u, ps, 0u, dz, gr);    /* VS ohne Korn-Block */
            g678_draw(vs_s, lay, b3, vb0, vb2, nv ? nv * 16u : 16u, ps, 0u, dz, gs);    /* Tick-Bild: Felder 0 */
            g678_draw(vs_s, lay, b3, vb0, vb2, nv ? nv * 16u : 16u, ps, 8u, du, g8);    /* LoC: nur Stufe 3 */
            g678_draw(vs_s, lay, b3, vb0, vb2, nv ? nv * 16u : 16u, ps, 15u, du, gf);   /* alle Stufen */
            ip_grain_fields(ft, 15u, 4321u + rep, 0.5f, rep, IP_GRAIN_CLOCK_TICK);
            memcpy(&gtst, ft + IP_GRAIN_B0_ST, 4); memcpy(gtdu, ft + IP_GRAIN_B0_DU, 8);
            g678_draw(vs_s, lay, b3, vb0, vb2, nv ? nv * 16u : 16u, ps, gtst, gtdu, gt); /* W683: Zwischenbild im Spieltakt */
            if (memcmp(gr, gs, sizeof gr) != 0) { ok = 0; printf("GRAIN678 FAIL vs=0x%X rep=%u Tick-Bild nicht bitgleich\n", st_vs[t].handle, rep); }
            if (memcmp(gr, gt, sizeof gr) != 0) {
                ok = 0; printf("GRAIN678 FAIL vs=0x%X rep=%u Spieltakt-Zwischenbild nicht bitgleich zum VS ohne Korn\n", st_vs[t].handle, rep); }
            for (q = 0; q < NRT; q++) {
                for (k = 0; k < 4u; k++) {
                    int st = -1, j;
                    for (j = 0; j < 4; j++) { if (trt[j] == (int)q) { st = j; } }
                    if (st >= 0 && k < 2u) {
                        const float w8 = gr[q][k] + (st == 3 ? du[k] * gr[q][3] : 0.0f), wf = gr[q][k] + du[k] * gr[q][3];
                        if ((st == 3 ? fabsf(g8[q][k] - w8) > 1e-5f * (1.0f + fabsf(w8)) : memcmp(&g8[q][k], &gr[q][k], 4) != 0) ||
                            fabsf(gf[q][k] - wf) > 1e-5f * (1.0f + fabsf(wf))) {
                            ok = 0;
                            printf("GRAIN678 FAIL vs=0x%X rep=%u t%d.%c %g/%g erwartet %g/%g (w %g)\n", st_vs[t].handle, rep, st,
                                   "xy"[k], g8[q][k], gf[q][k], w8, wf, gr[q][3]);
                        }
                    } else if (memcmp(&g8[q][k], &gr[q][k], 4) != 0 || memcmp(&gf[q][k], &gr[q][k], 4) != 0) {
                        ok = 0;
                        printf("GRAIN678 FAIL vs=0x%X rep=%u Ziel %u.%u veraendert\n", st_vs[t].handle, rep, q, k);
                    }
                }
            }
            if (!ok) { fail++; }
            ID3D11Buffer_Release(b3); ID3D11Buffer_Release(vb0); ID3D11Buffer_Release(vb2);
        }
        if (lay) { ID3D11InputLayout_Release(lay); }
        if (vs_s) { ID3D11VertexShader_Release(vs_s); }
        if (vs_r) { ID3D11VertexShader_Release(vs_r); }
    }
    ID3D11PixelShader_Release(ps);
    n++; if (progs < 2) { printf("GRAIN678 FAIL nur %d Spiel-Programme geprueft\n", progs); fail++; }
    snprintf(line, sizeof line, "GRAIN678: %d/%d ok (Regel Je Bild + Spieltakt W683, %d Spiel-VS: Tick-Bild und "
             "Spieltakt-Zwischenbild bitgleich, Versatz nur tK.xy)%s",
             n - fail, n, progs, fail ? " FAIL" : "");
    st_log(line);
    g_fail += fail;
}

/* W666 SB-EXTRAS: Retro-Look (render_retro_core.h): Mip-Grenze, Raster, GPU-Pass PS2 (RGB565-Gitter, Zellen
 * einheitlich, Naehe zur Zellmitte, Halbbild nur jede zweite Zellzeile) und Game Boy (Zellen einheitlich,
 * ausserhalb der Box schwarz). W673: Texturgrenze je Look (PS2 256, GB 128); Game Boy gegen die CPU-Referenz
 * sb_retro_gb_map (sb_retro_gb.h: 8 Stufen, Kontur, Gruenstich, Restfarbe, 15 Bit) statt 4 DMG-Farben. */
static const float kBayer4[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } }; /* = kB im Pass */

/* W673: Zellmittel wie cell() im GB-Pass bei Zellgroesse 4 (Abtastungen Mitte +-1, am Rand geklemmt) */
static void retro_gb_cell(const unsigned char *src, int w, int h, int cx, int cy, float s[3])
{
    int k, ch;
    s[0] = s[1] = s[2] = 0.0f;
    for (k = 0; k < 4; k++) {
        int x = cx + ((k & 1) ? 1 : -1), y = cy + ((k >> 1) ? 1 : -1);
        x = x < 0 ? 0 : x > w - 1 ? w - 1 : x;
        y = y < 0 ? 0 : y > h - 1 ? h - 1 : y;
        for (ch = 0; ch < 3; ch++) { s[ch] += (float)src[(y * w + x) * 4 + ch] / 255.0f * 0.25f; }
    }
}

static void test_retro666(void)
{
    static const struct { unsigned w, h, lv, want; } km[] = { /* GB-Grenze 128 */
        { 1024, 512, 11, 3 }, { 128, 128, 8, 0 }, { 256, 256, 1, 0 }, { 512, 512, 2, 1 }, { 64, 1024, 11, 3 },
        { 129, 64, 8, 1 }, { 1, 1, 1, 0 }, { 4096, 4096, 13, 5 },
    };
    static const struct { unsigned w, h, lv, want; } kp[] = { /* W673 PS2-Grenze 256 */
        { 1024, 512, 11, 2 }, { 256, 256, 9, 0 }, { 512, 256, 10, 1 }, { 257, 64, 9, 1 }, { 2048, 2048, 2, 1 },
    };
    enum { W = 96, H = 72 };
    int fail = 0, n = 0, k, x, y, pass;
    sb_retro_grid_t g;
    unsigned char src[W * H * 4];
    for (k = 0; k < (int)(sizeof km / sizeof km[0]); k++) {
        unsigned r = sb_retro_mip_skip(km[k].w, km[k].h, km[k].lv, sb_retro_tex_cap(SB_RETRO_GB));
        n++;
        if (r != km[k].want) { printf("RETRO666 FAIL Mip %ux%u/%u -> %u (erwartet %u)\n", km[k].w, km[k].h, km[k].lv, r, km[k].want); fail++; }
    }
    for (k = 0; k < (int)(sizeof kp / sizeof kp[0]); k++) {
        unsigned r = sb_retro_mip_skip(kp[k].w, kp[k].h, kp[k].lv, sb_retro_tex_cap(SB_RETRO_PS2));
        n++;
        if (r != kp[k].want) { printf("RETRO666 FAIL Mip PS2 %ux%u/%u -> %u (erwartet %u)\n", kp[k].w, kp[k].h, kp[k].lv, r, kp[k].want); fail++; }
    }
    { /* W673 GB-Abbildung (CPU): Grauverlauf -> 7..8 Stufen, aufsteigend, Gruenstich; Restfarbe; Kontur */
        static const float red[3] = { 0.8f, 0.15f, 0.1f }, blue[3] = { 0.1f, 0.2f, 0.85f }, dk[3] = { 0.2f, 0.2f, 0.2f };
        float o[3], orr[3], ob[3], od[3], oe[3], prev = -1.0f, last[3] = { -1.0f, -1.0f, -1.0f };
        int v, nlev = 0, nmono = 0, ntint = 0;
        for (v = 0; v < 256; v++) {
            float sg[3];
            sg[0] = sg[1] = sg[2] = (float)v / 255.0f;
            sb_retro_gb_map(sg, -1.0f, 0.5f, o);
            if (o[0] != last[0] || o[1] != last[1] || o[2] != last[2]) { nlev++; memcpy(last, o, sizeof last); }
            if (o[1] < prev) { nmono++; }
            prev = o[1];
            if (o[1] > 0.1f && o[1] < 0.9f && (o[1] <= o[0] || o[1] <= o[2])) { ntint++; } /* Mitten: Gruen vorn */
        }
        sb_retro_gb_map(red, -1.0f, 0.5f, orr);
        sb_retro_gb_map(blue, -1.0f, 0.5f, ob);
        sb_retro_gb_map(dk, -1.0f, 0.5f, od);
        sb_retro_gb_map(dk, sb_retro_gb_lum(red) + 0.5f, 0.5f, oe); /* deutlich hellerer Nachbar -> Kontur */
        n += 6;
        if (sb_retro_tex_cap(SB_RETRO_PS2) != 256u || sb_retro_tex_cap(SB_RETRO_GB) != 128u) {
            printf("RETRO666 FAIL Texturgrenze PS2 %u GB %u\n", sb_retro_tex_cap(SB_RETRO_PS2), sb_retro_tex_cap(SB_RETRO_GB)); fail++;
        }
        if (nlev < 7 || nlev > (int)SB_RETRO_GB_LEVELS) { printf("RETRO666 FAIL GB %d Grau-Stufen\n", nlev); fail++; }
        if (nmono) { printf("RETRO666 FAIL GB Grauverlauf nicht aufsteigend (%d)\n", nmono); fail++; }
        if (ntint) { printf("RETRO666 FAIL GB %d Grauwerte ohne Gruenstich\n", ntint); fail++; }
        if (orr[0] <= orr[1] || ob[2] <= ob[0]) {
            printf("RETRO666 FAIL GB Restfarbe rot %.2f/%.2f blau %.2f/%.2f\n", orr[0], orr[1], ob[2], ob[0]); fail++;
        }
        if (oe[1] >= od[1]) { printf("RETRO666 FAIL GB Kontur %.3f !< %.3f\n", oe[1], od[1]); fail++; }
    }
    sb_retro_grid(SB_RETRO_PS2, 560.0f, 0.0f, 1080.0f, &g); /* 2560x1080, 4:3-Box 1440x1080 */
    n++;
    if (fabsf(g.x0 - 560.0f) > 1e-4f || fabsf(g.cw - 2.25f) > 1e-4f || fabsf(g.ch - 1080.0f / 448.0f) > 1e-4f) {
        printf("RETRO666 FAIL Raster PS2 %.3f %.3f %.3f\n", g.x0, g.cw, g.ch); fail++;
    }
    sb_retro_grid(SB_RETRO_GB, 0.0f, 0.0f, 1080.0f, &g);
    n++;
    if (fabsf(g.cw - 4.5f) > 1e-4f || fabsf(g.ch - 4.5f) > 1e-4f) { printf("RETRO666 FAIL Raster GB %.3f %.3f\n", g.cw, g.ch); fail++; }
    sb_retro_grid(SB_RETRO_PS2, 0.0f, 0.0f, 240.0f, &g); /* kleines Fenster: Zellen nie unter 1 px */
    n++;
    if (g.cw != 1.0f || g.ch != 1.0f) { printf("RETRO666 FAIL Raster Mindestzelle %.3f %.3f\n", g.cw, g.ch); fail++; }
    for (y = 0; y < H; y++) { /* Testbild: Verlaeufe + Muster, keine Spieldaten */
        for (x = 0; x < W; x++) {
            unsigned char *p = &src[(y * W + x) * 4];
            p[0] = (unsigned char)(x * 255 / (W - 1));
            p[1] = (unsigned char)(y * 255 / (H - 1));
            p[2] = (unsigned char)(((x / 5 + y / 7) & 1) ? 230 : 20);
            p[3] = 255;
        }
    }
    {
        ID3DBlob *vsb = compile(kSbRetroVS, "vs_4_0"), *psb = compile(kSbRetroPS, "ps_4_0");
        ID3D11VertexShader *vs = NULL;
        ID3D11PixelShader *ps = NULL;
        ID3D11Texture2D *rt = NULL, *stg = NULL, *tt = NULL;
        ID3D11RenderTargetView *rtv = NULL;
        ID3D11ShaderResourceView *srv = NULL, *nul = NULL;
        ID3D11Buffer *cb = NULL;
        D3D11_TEXTURE2D_DESC td;
        D3D11_SUBRESOURCE_DATA sr;
        D3D11_VIEWPORT vp;
        static unsigned char out[3][W * H * 4];
        n++;
        if (!vsb || !psb) { printf("RETRO666 FAIL kompiliert nicht\n"); fail++; }
        else {
            ID3D11Device_CreateVertexShader(g_d, vsb->lpVtbl->GetBufferPointer(vsb), vsb->lpVtbl->GetBufferSize(vsb), NULL, &vs);
            ID3D11Device_CreatePixelShader(g_d, psb->lpVtbl->GetBufferPointer(psb), psb->lpVtbl->GetBufferSize(psb), NULL, &ps);
        }
        memset(&td, 0, sizeof td);
        td.Width = W; td.Height = H; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        sr.pSysMem = src; sr.SysMemPitch = W * 4; sr.SysMemSlicePitch = 0;
        ID3D11Device_CreateTexture2D(g_d, &td, &sr, &tt);
        if (tt) { ID3D11Device_CreateShaderResourceView(g_d, (ID3D11Resource *)tt, NULL, &srv); }
        td.BindFlags = D3D11_BIND_RENDER_TARGET;
        ID3D11Device_CreateTexture2D(g_d, &td, NULL, &rt);
        if (rt) { ID3D11Device_CreateRenderTargetView(g_d, (ID3D11Resource *)rt, NULL, &rtv); }
        td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ID3D11Device_CreateTexture2D(g_d, &td, NULL, &stg);
        for (pass = 0; pass < 3 && vs && ps && srv && rtv && stg; pass++) {
            /* 0: PS2 Zelle 3x3 ohne Flimmern, 1: PS2 mit Halbbild 0, 2: GB Zelle 4x4, Box x 0..84 */
            float c[12] = { 0.0f, 0.0f, 3.0f, 3.0f, 1.0f, -1.0f, (float)W, (float)H, 0.0f, 0.0f, (float)W, (float)H };
            D3D11_MAPPED_SUBRESOURCE m;
            if (pass == 1) { c[5] = 0.0f; }
            if (pass == 2) { c[2] = c[3] = 4.0f; c[4] = 2.0f; c[10] = 84.0f; }
            cb = mkbuf(D3D11_BIND_CONSTANT_BUFFER, c, sizeof c);
            vp.TopLeftX = vp.TopLeftY = 0.0f; vp.Width = (float)W; vp.Height = (float)H; vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
            ID3D11DeviceContext_OMSetRenderTargets(g_c, 1, &rtv, NULL);
            ID3D11DeviceContext_RSSetViewports(g_c, 1, &vp);
            ID3D11DeviceContext_IASetInputLayout(g_c, NULL);
            ID3D11DeviceContext_IASetPrimitiveTopology(g_c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ID3D11DeviceContext_VSSetShader(g_c, vs, NULL, 0);
            ID3D11DeviceContext_PSSetShader(g_c, ps, NULL, 0);
            ID3D11DeviceContext_PSSetShaderResources(g_c, 0, 1, &srv);
            ID3D11DeviceContext_PSSetConstantBuffers(g_c, 0, 1, &cb);
            ID3D11DeviceContext_Draw(g_c, 3, 0);
            ID3D11DeviceContext_PSSetShaderResources(g_c, 0, 1, &nul);
            ID3D11DeviceContext_CopyResource(g_c, (ID3D11Resource *)stg, (ID3D11Resource *)rt);
            if (SUCCEEDED(ID3D11DeviceContext_Map(g_c, (ID3D11Resource *)stg, 0, D3D11_MAP_READ, 0, &m))) {
                for (y = 0; y < H; y++) { memcpy(&out[pass][y * W * 4], (const unsigned char *)m.pData + y * m.RowPitch, W * 4); }
                ID3D11DeviceContext_Unmap(g_c, (ID3D11Resource *)stg, 0);
            }
            if (cb) { ID3D11Buffer_Release(cb); cb = NULL; }
        }
        if (vs && ps && srv && rtv && stg) {
            int nlat = 0, ncell = 0, nnear = 0, nfl = 0, npal = 0, nbar = 0, ngbc = 0, nref = 0, ncellgb = 0, ncol = 0;
            unsigned char cols[64][3];
            for (y = 0; y < H; y++) {
                for (x = 0; x < W; x++) {
                    const unsigned char *o = &out[0][(y * W + x) * 4], *o1 = &out[1][(y * W + x) * 4];
                    const unsigned char *oc = &out[0][(((y / 3) * 3) * W + (x / 3) * 3) * 4];
                    const unsigned char *s = &src[(((y / 3) * 3 + 1) * W + (x / 3) * 3 + 1) * 4];
                    const unsigned char *gq = &out[2][(y * W + x) * 4], *gc = &out[2][(((y / 4) * 4) * W + (x / 4) * 4) * 4];
                    int ch, q, hit;
                    for (ch = 0; ch < 3; ch++) { /* RGB565-Gitter: 8-Bit-Wert = round(k * 255 / L) */
                        int L = ch == 1 ? 63 : 31, kk = (o[ch] * L + 127) / 255;
                        if (o[ch] != (unsigned char)((kk * 255 + L / 2) / L)) { nlat++; }
                        if (o[ch] != oc[ch]) { ncell++; }
                        if (abs((int)o[ch] - (int)s[ch]) > (ch == 1 ? 5 : 9)) { nnear++; }
                        /* Halbbild: gerade Zellzeilen 0,9-fach, ungerade unveraendert */
                        if ((y / 3) % 2 == 0 ? abs((int)o1[ch] - (int)(o[ch] * 0.9f + 0.5f)) > 1 : o1[ch] != o[ch]) { nfl++; }
                        if (gq[ch] != gc[ch]) { ngbc++; }
                    }
                    if (x >= 84) { nbar += gq[0] || gq[1] || gq[2]; continue; }
                    if (x % 4 || y % 4) { continue; }
                    { /* W673: Zelle gegen die CPU-Referenz (Zellmitte c*4+2, Abtastungen +-1, Nachbarn +-4) */
                        static const int kN[4][2] = { { 4, 0 }, { -4, 0 }, { 0, 4 }, { 0, -4 } };
                        float sc[3], sn[3], e[3], lnb = 0.0f, lq;
                        int cx = x + 2, cy = y + 2, bad = 0;
                        retro_gb_cell(src, W, H, cx, cy, sc);
                        for (q = 0; q < 4; q++) {
                            retro_gb_cell(src, W, H, cx + kN[q][0], cy + kN[q][1], sn);
                            lq = sb_retro_gb_lum(sn);
                            if (lq > lnb) { lnb = lq; }
                        }
                        sb_retro_gb_map(sc, lnb, (kBayer4[(y / 4) % 4][(x / 4) % 4] + 0.5f) / 16.0f, e);
                        for (ch = 0; ch < 3; ch++) {
                            int ev = (int)(e[ch] * 255.0f + 0.5f), kk = (gq[ch] * 31 + 127) / 255;
                            bad |= abs((int)gq[ch] - ev) > 1;
                            if (gq[ch] != (unsigned char)((kk * 255 + 15) / 31)) { npal++; } /* 15-Bit-Raster */
                        }
                        nref += bad;
                        ncellgb++;
                        for (hit = 0; hit < ncol && memcmp(cols[hit], gq, 3); hit++) {}
                        if (hit == ncol && ncol < 64) { memcpy(cols[ncol++], gq, 3); }
                    }
                }
            }
            n += 7;
            if (nlat) { printf("RETRO666 FAIL PS2 %d Werte ausserhalb RGB565\n", nlat); fail++; }
            if (ncell) { printf("RETRO666 FAIL PS2 %d Werte nicht zelleinheitlich\n", ncell); fail++; }
            if (nnear) { printf("RETRO666 FAIL PS2 %d Werte weit von der Zellmitte\n", nnear); fail++; }
            if (nfl) { printf("RETRO666 FAIL PS2-Halbbild %d Werte falsch\n", nfl); fail++; }
            if (npal) { printf("RETRO666 FAIL GB %d Werte ausserhalb 15 Bit\n", npal); fail++; }
            /* Rundungsgrenzen (floor) GPU/CPU: hoechstens 2 % der Zellen abweichend; Testbild zeigt >= 8 Farben */
            if (nref * 50 > ncellgb || ncol < 8) { printf("RETRO666 FAIL GB %d/%d Zellen != Referenz, %d Farben\n", nref, ncellgb, ncol); fail++; }
            if (nbar || ngbc) { printf("RETRO666 FAIL GB Balken %d / Zellen %d\n", nbar, ngbc); fail++; }
            printf("RETRO666 GB: %d/%d Zellen abweichend von der CPU-Referenz, %d Farben\n", nref, ncellgb, ncol);
        } else {
            printf("RETRO666 FAIL GPU-Ressourcen\n"); fail++; n++;
        }
        if (vsb) { vsb->lpVtbl->Release(vsb); }
        if (psb) { psb->lpVtbl->Release(psb); }
        if (vs) { ID3D11VertexShader_Release(vs); }
        if (ps) { ID3D11PixelShader_Release(ps); }
        if (srv) { ID3D11ShaderResourceView_Release(srv); }
        if (tt) { ID3D11Texture2D_Release(tt); }
        if (rtv) { ID3D11RenderTargetView_Release(rtv); }
        if (rt) { ID3D11Texture2D_Release(rt); }
        if (stg) { ID3D11Texture2D_Release(stg); }
    }
    printf("RETRO666 (W666, Retro-Look: Mip-Grenze, Raster, PS2 RGB565/Zellen/Halbbild, GB-Referenz/15 Bit/Balken): %d Pruefungen, %d Fehler\n",
           n, fail);
    g_fail += fail;
}

/* W746 INTEL-VA: Adressraum-Regel der Zwischenbild-Tick-Puffer. (a) Wachstum nach Bedarf, (b) Untergrenze an der
 * Grenze, (c) feste Startbelegung alt/neu (ohne treibereigene Command Lists: 4 Listen + 4 Reserve-Saetze DYNAMIC +
 * 4 GPU-Kopien), (d) WARP bildet DYNAMIC-Puffer im Prozess ab (wie Intel-Berichte: mem > 3 GB) und die Regel haelt
 * beim Anlegen grosser Puffer die Untergrenze ein, bevor CreateBuffer scheitert. */
static void test_vabudget746(void)
{
    const unsigned K = 1024u, MB = 1024u * 1024u, vsz = 40u; /* sizeof(im_vertex_t) */
    unsigned long long a0, a1;
    MEMORYSTATUSEX ms;
    ID3D11Buffer *b[64];
    D3D11_BUFFER_DESC bd;
    int i, n = 0, f0 = g_fail, made = 0, stop_guard = 0;
    if (sb_vab_grow(512u * K, 364554u, 4096u * K) != 512u * K) { printf("W746 FAIL LoC-Menue passt (512 K)\n"); g_fail++; }
    if (sb_vab_grow(512u * K, 1200000u, 4096u * K) != 1507328u) { /* 1,5 Mio auf 64 K */
        printf("W746 FAIL Wachstum 1,2 Mio -> %u\n", sb_vab_grow(512u * K, 1200000u, 4096u * K));
        g_fail++;
    }
    if (sb_vab_grow(512u * K, 4000000u, 4096u * K) != 4096u * K) { printf("W746 FAIL Deckel\n"); g_fail++; }
    if (sb_vab_grow(16u * MB, 10471u * K, 256u * MB) != 16u * MB) { printf("W746 FAIL Stream 2 LoC-Menue\n"); g_fail++; }
    if (!sb_vab_room(1000ull * MB, 232ull * MB, 768u) || sb_vab_room(1000ull * MB - 1u, 232ull * MB, 768u) ||
        !sb_vab_room(0, 1, 0)) {
        printf("W746 FAIL Untergrenze an der Grenze\n");
        g_fail++;
    }
    { /* Startbelegung (MB): alt 60 + 64 je Satz, neu 20 + 16 */
        unsigned sets = 4u + 4u + 4u, old_mb = sets * (60u + 64u), new_mb = sets * (512u * K * vsz / MB + 16u);
        if (old_mb != 1488u || new_mb > 448u) { printf("W746 FAIL Startbelegung alt %u neu %u MB\n", old_mb, new_mb); g_fail++; }
        printf("W746 Startbelegung Tick-Puffer (ohne Command Lists): alt %u MB, neu %u MB\n", old_mb, new_mb);
    }
    ms.dwLength = sizeof ms;
    GlobalMemoryStatusEx(&ms);
    a0 = ms.ullAvailVirtual;
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = 60u * MB;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    for (i = 0; i < 64; i++) {
        GlobalMemoryStatusEx(&ms);
        if (!sb_vab_room(ms.ullAvailVirtual, bd.ByteWidth, SB_VAB_FLOOR_MB)) { stop_guard = 1; break; }
        if (FAILED(ID3D11Device_CreateBuffer(g_d, &bd, NULL, &b[n]))) { break; }
        n++;
        made = 1;
    }
    GlobalMemoryStatusEx(&ms);
    a1 = ms.ullAvailVirtual;
    if (!made || (a0 - a1) < (unsigned long long)n * bd.ByteWidth * 9u / 10u) {
        printf("W746 FAIL WARP: %d DYNAMIC-Puffer belegen nur %llu MB Adressraum\n", n, (a0 - a1) >> 20);
        g_fail++;
    }
    if (!stop_guard || a1 < ((unsigned long long)SB_VAB_FLOOR_MB << 20)) {
        printf("W746 FAIL WARP: Regel griff nicht (Halt=%d, frei %llu MB)\n", stop_guard, a1 >> 20);
        g_fail++;
    }
    printf("W746 WARP: %d x 60 MB DYNAMIC -> frei %llu -> %llu MB, Halt durch Regel=%d\n", n, a0 >> 20, a1 >> 20, stop_guard);
    for (i = 0; i < n; i++) { ID3D11Buffer_Release(b[i]); }
    printf("W746 Adressraum-Regel Tick-Puffer: %s\n", g_fail == f0 ? "OK" : "FEHLER");
}

/* W756 GRAIN-GIF (#228): GIF-Encoder (sb_gif.c) und GIF-Korn-Regel (render_interp_grain.h ip_grain_d_gif).
 * (a) Regel: Bild 0 und Draws ohne Korn-Stufe ohne Versatz; Bilder 1..19 mit Versatz in [0, 1)^2, deterministisch, je Bild
 *     verschieden, gleichverteilt (Mittel ~0,5 ueber viele Ticks/Ops).
 * (b) Groesse: Seitenverhaeltnis bleibt (nie gestreckt), hoechstens 960 x 540, nie groesser als die Quelle.
 * (c) GIF gueltig: synthetisches Bild (stehender Verlauf + "Monitor" mit Korn je Bild), 20 Bilder x 5/100 s = 1 s;
 *     eigener Decoder: GIF89a, NETSCAPE2.0 mit Endlosschleife, Gesamtdauer 100/100 s, LZW fehlerfrei; zusammengesetzte
 *     Bilder: Stehendes in allen Bildern pixelgleich und nahe der Quelle, Korn wechselt von Bild zu Bild; grosses
 *     Rauschbild (LZW-Tabelle laeuft voll -> Clear) nahe der Quelle; WIC liest dieselbe Datei mit 20 Bildern. */
typedef struct {
    unsigned w, h, nfr, delay_sum, loop_ok, loop_cnt, gce_bad;
    unsigned char pal[256][3];
    unsigned char *comp[24]; /* zusammengesetzte Indexbilder je Bild */
} gg_dec_t;

static int gg_dec_lzw(const unsigned char *d, size_t n, size_t *pos, unsigned char *out, size_t npx)
{
    static unsigned short pre[4096];
    static unsigned char suf[4096], first[4096], stk[4097];
    unsigned char *buf = (unsigned char *)malloc(n);
    size_t bl = 0, bi = 0, o = 0;
    unsigned mcs, clr, eoi, csize, next, i, nacc = 0;
    unsigned long acc = 0;
    int prev = -1, ok = 0;
    if (!buf || *pos >= n) { free(buf); return 0; }
    mcs = d[(*pos)++];
    if (mcs < 2 || mcs > 8) { free(buf); return 0; }
    for (;;) {
        unsigned s;
        if (*pos >= n) { free(buf); return 0; }
        s = d[(*pos)++];
        if (!s) { break; }
        if (*pos + s > n) { free(buf); return 0; }
        memcpy(buf + bl, d + *pos, s);
        bl += s;
        *pos += s;
    }
    clr = 1u << mcs; eoi = clr + 1u; csize = mcs + 1u; next = eoi + 1u;
    for (i = 0; i < clr; i++) { pre[i] = 0xFFFFu; suf[i] = (unsigned char)i; first[i] = (unsigned char)i; }
    for (;;) {
        unsigned code, c, sp = 0, added = 0;
        while (nacc < csize) {
            if (bi >= bl) { goto end; }
            acc |= (unsigned long)buf[bi++] << nacc;
            nacc += 8u;
        }
        code = (unsigned)(acc & ((1ul << csize) - 1ul));
        acc >>= csize;
        nacc -= csize;
        if (code == clr) { csize = mcs + 1u; next = eoi + 1u; prev = -1; continue; }
        if (code == eoi) { ok = (o == npx); break; }
        if (prev < 0) {
            if (code >= clr || o >= npx) { goto end; }
            out[o++] = (unsigned char)code;
            prev = (int)code;
            continue;
        }
        if (code > next || (code == next && next >= 4096u)) { goto end; }
        if (next < 4096u) {
            pre[next] = (unsigned short)prev;
            suf[next] = code == next ? first[prev] : first[code];
            first[next] = first[prev];
            added = 1;
        }
        for (c = code; c != 0xFFFFu && sp < 4097u; c = pre[c]) { stk[sp++] = suf[c]; }
        while (sp) {
            if (o >= npx) { goto end; }
            out[o++] = stk[--sp];
        }
        if (added) {
            next++;
            if (next == (1u << csize) && csize < 12u) { csize++; }
        }
        prev = (int)code;
    }
end:
    free(buf);
    return ok;
}

static void gg_dec_free(gg_dec_t *g)
{
    unsigned k;
    for (k = 0; k < 24u; k++) { free(g->comp[k]); g->comp[k] = NULL; }
}

static int gg_dec(const unsigned char *d, size_t n, gg_dec_t *g)
{
    size_t pos = 13;
    unsigned char *canvas, *sub;
    unsigned transp = 0, has_t = 0, disp = 0;
    memset(g, 0, sizeof *g);
    if (n < 13 + 768 || memcmp(d, "GIF89a", 6) != 0) { return 0; }
    g->w = d[6] | (d[7] << 8);
    g->h = d[8] | (d[9] << 8);
    if ((d[10] & 0x87) != 0x87) { return 0; } /* globale Palette mit 256 Eintraegen */
    memcpy(g->pal, d + 13, 768);
    pos = 13 + 768;
    canvas = (unsigned char *)calloc((size_t)g->w * g->h, 1);
    sub = (unsigned char *)malloc((size_t)g->w * g->h);
    if (!canvas || !sub) { free(canvas); free(sub); return 0; }
    while (pos < n) {
        unsigned b = d[pos++];
        if (b == 0x3B) { break; }
        if (b == 0x21 && pos < n) {
            unsigned lab = d[pos++];
            if (lab == 0xFF && pos + 12 <= n && d[pos] == 11 && memcmp(d + pos + 1, "NETSCAPE2.0", 11) == 0) {
                pos += 12;
                if (pos + 5 <= n && d[pos] == 3 && d[pos + 1] == 1) {
                    g->loop_ok = 1;
                    g->loop_cnt = d[pos + 2] | (d[pos + 3] << 8);
                }
            } else if (lab == 0xF9 && pos + 6 <= n && d[pos] == 4) {
                disp = (d[pos + 1] >> 2) & 7u;
                has_t = d[pos + 1] & 1u;
                g->delay_sum += d[pos + 2] | (d[pos + 3] << 8);
                transp = d[pos + 4];
                if (disp != 1u) { g->gce_bad++; }
                pos += 5; /* Groesse + 4 Byte; Block-Ende folgt unten */
                if (d[pos] != 0) { g->gce_bad++; }
                pos++;
                continue;
            }
            while (pos < n && d[pos]) { pos += 1u + d[pos]; } /* uebrige Unterbloecke */
            pos++;
            continue;
        }
        if (b == 0x2C && pos + 9 <= n) {
            unsigned x0 = d[pos] | (d[pos + 1] << 8), y0 = d[pos + 2] | (d[pos + 3] << 8);
            unsigned iw = d[pos + 4] | (d[pos + 5] << 8), ih = d[pos + 6] | (d[pos + 7] << 8), x, y;
            if (d[pos + 8] & 0x80) { break; } /* keine lokale Palette erwartet */
            pos += 9;
            if (x0 + iw > g->w || y0 + ih > g->h || g->nfr >= 24u) { break; }
            if (!gg_dec_lzw(d, n, &pos, sub, (size_t)iw * ih)) { break; }
            for (y = 0; y < ih; y++) {
                for (x = 0; x < iw; x++) {
                    unsigned v = sub[(size_t)y * iw + x];
                    if (has_t && v == transp) { continue; }
                    canvas[(size_t)(y0 + y) * g->w + x0 + x] = (unsigned char)v;
                }
            }
            g->comp[g->nfr] = (unsigned char *)malloc((size_t)g->w * g->h);
            if (!g->comp[g->nfr]) { break; }
            memcpy(g->comp[g->nfr], canvas, (size_t)g->w * g->h);
            g->nfr++;
            has_t = 0;
            continue;
        }
        break;
    }
    free(canvas);
    free(sub);
    return pos <= n && d[pos - 1] == 0x3B;
}

static unsigned gg_rnd(unsigned *s)
{
    *s = *s * 1664525u + 1013904223u;
    return *s >> 8;
}

/* WIC: Bilder einer GIF-Datei im Speicher (0 = nicht lesbar) */
static unsigned gg_wic_frames(const unsigned char *d, size_t n)
{
    IWICImagingFactory *fac = NULL;
    IWICStream *st = NULL;
    IWICBitmapDecoder *dec = NULL;
    UINT nf = 0;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int uninit = SUCCEEDED(hr);
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&fac)) &&
        SUCCEEDED(IWICImagingFactory_CreateStream(fac, &st)) &&
        SUCCEEDED(IWICStream_InitializeFromMemory(st, (BYTE *)d, (DWORD)n)) &&
        SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(fac, (IStream *)st, NULL, WICDecodeMetadataCacheOnLoad, &dec))) {
        GUID cf;
        if (FAILED(IWICBitmapDecoder_GetContainerFormat(dec, &cf)) || !IsEqualGUID(&cf, &GUID_ContainerFormatGif) ||
            FAILED(IWICBitmapDecoder_GetFrameCount(dec, &nf))) { nf = 0; }
    }
    if (dec) { IWICBitmapDecoder_Release(dec); }
    if (st) { IWICStream_Release(st); }
    if (fac) { IWICImagingFactory_Release(fac); }
    if (uninit) { CoUninitialize(); }
    return nf;
}

static void test_ggif756(void)
{
    enum { W = 160, H = 120, N = SB_GG_FRAMES, BW = 256, BH = 256 };
    unsigned char *fr[N], *big[2];
    sb_gif_buf_t b;
    gg_dec_t g;
    unsigned k, i, x, y, s = 12345u, dw, dh, nwic = 0;
    int fail = 0, n = 0;
    float d0[2], d1[2];
    double mean[2] = { 0.0, 0.0 }, err_static = 0.0, err_mon = 0.0;
    unsigned long long nst = 0, nmon = 0, changed = 0, montot = 0, static_diff = 0;
    /* (a) Regel */
    n++; if (ip_grain_d_gif(8u, 77u, 0u, 3u, d0) || d0[0] != 0.0f || d0[1] != 0.0f) { printf("GGIF756 FAIL Bild 0 mit Versatz\n"); fail++; }
    n++; if (ip_grain_d_gif(0u, 77u, 5u, 3u, d0) || d0[0] != 0.0f) { printf("GGIF756 FAIL Versatz ohne Korn-Stufe\n"); fail++; }
    for (k = 1; k < N; k++) {
        unsigned j;
        n++;
        if (!ip_grain_d_gif(8u, 77u, k, 3u, d0) || !(d0[0] >= 0.0f && d0[0] < 1.0f && d0[1] >= 0.0f && d0[1] < 1.0f) ||
            !ip_grain_d_gif(8u, 77u, k, 3u, d1) || d0[0] != d1[0] || d0[1] != d1[1]) {
            printf("GGIF756 FAIL Bild %u: Versatz ausserhalb [0,1) bzw. nicht deterministisch\n", k); fail++;
        }
        for (j = 1; j < k; j++) {
            (void)ip_grain_d_gif(8u, 77u, j, 3u, d1);
            if (fabsf(d0[0] - d1[0]) < 1e-4f && fabsf(d0[1] - d1[1]) < 1e-4f) { printf("GGIF756 FAIL Bild %u = Bild %u\n", k, j); fail++; }
        }
    }
    for (i = 0; i < 4000u; i++) {
        (void)ip_grain_d_gif(1u, 1000u + i / 20u, 1u + i % 19u, i % 7u, d0);
        mean[0] += d0[0]; mean[1] += d0[1];
    }
    n++; if (fabs(mean[0] / 4000.0 - 0.5) > 0.03 || fabs(mean[1] / 4000.0 - 0.5) > 0.03) {
        printf("GGIF756 FAIL Versatz nicht gleichverteilt (Mittel %.3f/%.3f)\n", mean[0] / 4000.0, mean[1] / 4000.0); fail++; }
    /* (b) Groesse */
    n++; sb_gif_fit(1440, 1080, SB_GG_MAXW, SB_GG_MAXH, &dw, &dh); if (dw != 720 || dh != 540) { printf("GGIF756 FAIL fit 1440x1080 -> %ux%u\n", dw, dh); fail++; }
    n++; sb_gif_fit(1920, 1080, SB_GG_MAXW, SB_GG_MAXH, &dw, &dh); if (dw != 960 || dh != 540) { printf("GGIF756 FAIL fit 1920x1080 -> %ux%u\n", dw, dh); fail++; }
    n++; sb_gif_fit(640, 480, SB_GG_MAXW, SB_GG_MAXH, &dw, &dh); if (dw != 640 || dh != 480) { printf("GGIF756 FAIL fit 640x480 -> %ux%u\n", dw, dh); fail++; }
    n++; sb_gif_fit(3440, 1440, SB_GG_MAXW, SB_GG_MAXH, &dw, &dh);
    if (dw > 960 || dh > 540 || fabs((double)dw / dh - 3440.0 / 1440.0) > 0.01) { printf("GGIF756 FAIL fit 3440x1440 -> %ux%u (gestreckt)\n", dw, dh); fail++; }
    {   /* Verkleinerung: 4x4-Mittel exakt (BGRA -> RGB) */
        unsigned char src[8 * 8 * 4], dst[2 * 2 * 3];
        for (i = 0; i < 64; i++) { src[i * 4] = (unsigned char)(i * 3); src[i * 4 + 1] = 100; src[i * 4 + 2] = 200; src[i * 4 + 3] = 255; }
        sb_gif_downscale32(src, 32, 1, 0, 0, 8, 8, dst, 2, 2);
        n++; if (dst[0] != 200 || dst[1] != 100 || dst[2] != (unsigned char)((3 * (0 + 1 + 2 + 3 + 8 + 9 + 10 + 11 + 16 + 17 + 18 + 19 + 24 + 25 + 26 + 27) + 8) / 16)) {
            printf("GGIF756 FAIL Verkleinerung %u/%u/%u\n", dst[0], dst[1], dst[2]); fail++; }
    }
    /* (c) synthetisches Korn-Bild: Verlauf + "Monitor" (x 40..119, y 30..89) mit Korn je Bild */
    for (k = 0; k < N; k++) {
        fr[k] = (unsigned char *)malloc(W * H * 3);
        if (!fr[k]) { printf("GGIF756 FAIL Speicher\n"); g_fail++; return; }
        for (y = 0; y < H; y++) {
            for (x = 0; x < W; x++) {
                unsigned char *p = fr[k] + (y * W + x) * 3;
                int mon = x >= 40 && x < 120 && y >= 30 && y < 90;
                p[0] = (unsigned char)(x * 255 / W); p[1] = (unsigned char)(y * 255 / H); p[2] = 90;
                if (mon) {
                    int gr = (int)(gg_rnd(&s) % 81u) - 40;
                    int v = 60 + (int)(x - 40) + gr;
                    p[0] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
                    p[1] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
                    p[2] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
                }
            }
        }
    }
    n++;
    if (!sb_gif_encode((const unsigned char *const *)fr, N, W, H, SB_GG_DELAY_CS, &b)) { printf("GGIF756 FAIL Kodierung\n"); fail++; }
    else {
        nwic = gg_wic_frames(b.data, b.len);
        n++; if (!gg_dec(b.data, b.len, &g)) { printf("GGIF756 FAIL Decoder: Struktur/LZW (%u Bilder gelesen)\n", g.nfr); fail++; }
        n++; if (g.w != W || g.h != H || g.nfr != N) { printf("GGIF756 FAIL %ux%u, %u Bilder\n", g.w, g.h, g.nfr); fail++; }
        n++; if (!g.loop_ok || g.loop_cnt != 0) { printf("GGIF756 FAIL keine Endlosschleife (NETSCAPE2.0 %u/%u)\n", g.loop_ok, g.loop_cnt); fail++; }
        n++; if (g.delay_sum != 100u || g.gce_bad) { printf("GGIF756 FAIL Dauer %u/100 s, GCE-Fehler %u\n", g.delay_sum, g.gce_bad); fail++; }
        n++; if (nwic != N) { printf("GGIF756 FAIL WIC liest %u Bilder (erwartet %u)\n", nwic, (unsigned)N); fail++; }
        for (k = 0; k < g.nfr && g.nfr == N; k++) {
            for (y = 0; y < H; y++) {
                for (x = 0; x < W; x++) {
                    int mon = x >= 40 && x < 120 && y >= 30 && y < 90;
                    unsigned v = g.comp[k][y * W + x];
                    const unsigned char *p = fr[k] + (y * W + x) * 3;
                    double e = (fabs((double)g.pal[v][0] - p[0]) + fabs((double)g.pal[v][1] - p[1]) + fabs((double)g.pal[v][2] - p[2])) / 3.0;
                    if (mon) {
                        err_mon += e; nmon++;
                        if (k > 0) { montot++; if (v != g.comp[k - 1][y * W + x]) { changed++; } }
                    } else {
                        err_static += e; nst++;
                        if (k > 0 && v != g.comp[0][y * W + x]) { static_diff++; }
                    }
                }
            }
        }
        n++; if (static_diff) { printf("GGIF756 FAIL Stehendes Bild aendert sich (%llu Pixel)\n", static_diff); fail++; }
        n++; if (!nst || err_static / nst > 6.0) { printf("GGIF756 FAIL Stehendes zu ungenau (%.2f)\n", nst ? err_static / nst : -1.0); fail++; }
        n++; if (!nmon || err_mon / nmon > 12.0) { printf("GGIF756 FAIL Korn zu ungenau (%.2f)\n", nmon ? err_mon / nmon : -1.0); fail++; }
        n++; if (!montot || changed * 10ull < montot * 6ull) { printf("GGIF756 FAIL Korn wechselt kaum (%llu/%llu)\n", changed, montot); fail++; }
        printf("GGIF756 Korn-Bild: %u Byte, %u Bilder, %u/100 s, Schleife %u, Fehler stehend %.2f / Korn %.2f, Korn-Wechsel %.0f %%, WIC %u Bilder\n",
               (unsigned)b.len, g.nfr, g.delay_sum, g.loop_cnt, nst ? err_static / nst : 0.0, nmon ? err_mon / nmon : 0.0,
               montot ? 100.0 * (double)changed / (double)montot : 0.0, nwic);
        gg_dec_free(&g);
        sb_gif_free(&b);
    }
    for (k = 0; k < N; k++) { free(fr[k]); }
    /* grosses Rauschbild: LZW-Tabelle laeuft voll (Clear-Codes) */
    big[0] = (unsigned char *)malloc(BW * BH * 3);
    big[1] = (unsigned char *)malloc(BW * BH * 3);
    if (big[0] && big[1]) {
        for (i = 0; i < (unsigned)(BW * BH * 3); i++) { big[0][i] = (unsigned char)gg_rnd(&s); big[1][i] = (unsigned char)gg_rnd(&s); }
        n++;
        if (!sb_gif_encode((const unsigned char *const *)big, 2, BW, BH, 50, &b) || !gg_dec(b.data, b.len, &g) || g.nfr != 2) {
            printf("GGIF756 FAIL Rauschbild (LZW mit Clear)\n"); fail++;
        } else {
            double e = 0.0;
            for (i = 0; i < (unsigned)(BW * BH); i++) {
                unsigned v = g.comp[1][i];
                e += (fabs((double)g.pal[v][0] - big[1][i * 3]) + fabs((double)g.pal[v][1] - big[1][i * 3 + 1]) +
                      fabs((double)g.pal[v][2] - big[1][i * 3 + 2])) / 3.0;
            }
            e /= (double)(BW * BH);
            n++; if (e > 40.0 || gg_wic_frames(b.data, b.len) != 2u) { printf("GGIF756 FAIL Rauschbild Fehler %.1f bzw. WIC\n", e); fail++; }
            printf("GGIF756 Rauschbild %ux%u: %u Byte, mittlerer Fehler %.1f (Zufallsfarben, 255er-Palette)\n", BW, BH, (unsigned)b.len, e);
        }
        gg_dec_free(&g);
        sb_gif_free(&b);
    }
    free(big[0]);
    free(big[1]);
    printf("GGIF756: %d/%d ok (Korn-Regel GIF, Groesse, GIF gueltig: Schleife/1 s/LZW/WIC, stehend gleich, Korn wechselt)\n", n - fail, n);
    g_fail += fail;
}

int main(int argc, char **argv)
{
    HMODULE dc;
    D3D_FEATURE_LEVEL fl;
    int f1;
#if SB_EDITION_COMMUNITY
    {
        char xpath[MAX_PATH], tried[MAX_PATH];
        if (!st_find_xbe(argc, argv, xpath, sizeof xpath, tried, sizeof tried)) {
            printf("SKIP: keine default.xbe gefunden (versucht: %s).\n"
                   "Der Community-Selbsttest liest seine Vektoren aus der eigenen XBE:\n"
                   "Pfad als Argument uebergeben oder SB_SELFTEST_XBE setzen.\n",
                   tried[0] ? tried : "-");
            return 2;
        }
        if (!st_load_xbe(xpath)) { return 1; }
    }
#else
    (void)argc; (void)argv;
#endif
    printf("== 1. VSH-CPU-Interpreter\n");
    f1 = rqv_selftest(st_log);
    g_fail += f1;
    dc = LoadLibraryA("d3dcompiler_47.dll");
    if (!dc) { printf("d3dcompiler_47 fehlt\n"); return 2; }
    g_comp = (fn_comp)GetProcAddress(dc, "D3DCompile");
    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION,
                                 &g_d, &fl, &g_c))) {
        printf("WARP-Device fehlt\n");
        return 2;
    }
    if (!mk_targets()) { printf("Ziele fehlen\n"); return 2; }
    printf("== 2. VSH -> HLSL (GPU) gegen CPU-Interpreter\n");
    test_vs_gpu();
    printf("== 2b. VSH -> HLSL Roh-Eingaenge (SHADE-PERF, W80)\n");
    test_vs_raw();
    printf("== 3. Register-Combiner -> HLSL\n");
    test_ps();
    test_cpersp();
    test_texzero();
    test_atlas();
    test_camhold(); /* W618 Kamera-Modell */
    test_shtg(); /* W623 eine Schattenzeit je Zwischenbild */
    test_shp2(); /* W654 vorab projizierter Tiefenpass: Werfer Tick N */
    test_kfix(); /* W628 am Auge feste Draws */
    test_zprec656(); /* W656 Tiefengenauigkeit der Zeichenmatrix */
    test_pairrest(); /* W653 Partner-Paar im ruhenden Bezugsraum (eigener Waffenarm) */
    test_camrules(); /* W674 jede Schwelle des Kamera-Modells beidseitig */
    test_cammajor(); /* W693 Kamera eines Ziels ohne Tabellengrenze */
    test_cam759(); /* W759 Kamera eines Ziels ohne vorab transformierte Draws (#234) */
    test_cut718(); /* W718 Schnitt nur aus Draws ohne Kamera (Dauerfeuer) */
    test_proj762(); /* W762 Geschoss-Baender ueber die Geschossliste (#241) */
    test_p2w764(); /* W764 P2-Effekte mit der Projektion des Spiels in der Welt */
    test_sbfx769(); /* W769 Merkmal Strom geteilt im SB-Zwischenbild-VS */
    test_eye721(); /* W721 R1-Bahn nur, was vor dem Auge bleibt */
    test_raw744(); /* W744 Vertex-Lerp neuer Eingangsdaten: alle Vertices derselbe Weltpunkt (#219) */
    test_inst722(); /* W722 Instanz im Ruhe-Raum ihrer Matrix (#212) */
    test_visq722(); /* W722 fremde Arbeit unterbricht den Sichtbarkeitstest (#211/#216) */
    test_visq758(); /* W758 Tiefentest im Sichtbarkeitstest fuer jede Primitive (#232) */
    test_sigscale(); /* W653 Sicht-Leiste: Eichung und Lage aus der gezeigten Sicht */
    test_sigaxis741(); /* W741 (#193): Leisten der Sicht je Draw und Achse (Nick-Leiter nicht mit der Gier verschoben) */
    test_viewel743(); /* W743 (#220/#193): Sicht-Elemente je Draw und Bewegungsart (Kegel der Karte, Eichungen je Kennung) */
    test_rbgfx(); /* W645 Rollback-Darstellung: C um K(t), ortsfest-Regel */
    test_rbramp(); /* W709 Rampen fuer fremde VTs */
    test_tree506(); /* W506 ISSUE-105 */
    test_locaim();
    test_locaa(); /* W442 */
    test_sky435(); /* W435 */
    test_locsmooth(); /* W385 */
    test_locsmoothopp(); /* W387 */
    test_locownpred(); /* W390 */
    test_pacing(); /* W393 */
    test_lochud(); /* W394 */
    test_w505(); /* W505 ISSUE-106 */
    test_fbclip657(); /* W657 ISSUE191 */
    test_gpudiag707(); /* W707 gpu_lost */
    test_lsil(); /* W613 LS-INSTANT-LOOK */
    test_ret439(); /* W439 */
    test_retmark444(); /* W444 */
    test_retmark652(); /* W652 */
    test_loclook();
    test_packcrisp(); /* W593 */
    test_eye448(); /* W448 */
    test_p2eye(); /* W708 */
    test_sblook(); /* W459 */
    test_sbfx(); /* W580 */
    test_sbfx2(); /* W589 */
    test_bloomlag(); /* W507 */
    test_bloomhist(); /* W620 R6 */
    test_bloomreproj(); /* W781 */
    test_bloomreproj20(); /* W783 */
    test_interpaudit(); /* W594 */
    test_vsh_zadd(); /* W563 */
    test_postscene(); /* W509 */
    test_visqz(); /* W477 */
    test_linescale();
    test_shref();
    test_rqexp();
    test_cull747(); /* W747 */
    test_centroid779(); /* W779 #215 */
    test_texbudget();
    test_locmenu();
    test_ovlloclock(); /* W416 */
    test_ovsttf(); /* W564 */
    test_ovsgameart(); /* W612 */
    test_stagename(); /* W579 */
    test_viewcalc(); /* W595 */
    test_selfcopyseq(); /* W642 */
    test_gpsimple(); /* W626 (vorher W615 GPMODERN) */
    test_prewarm(); /* W631 */
    test_monq_crt(); /* W646 */
    test_retro666(); /* W666 */
    test_grain678(); /* W678 MONFX-GRAIN */
    test_ggif756(); /* W756 GRAIN-GIF */
    test_vabudget746(); /* W746 INTEL-VA */
    test_cfgline(); /* W664 */
    test_monq_sharp(); /* W676 */
    printf("== ERGEBNIS: %d Fehler\n", g_fail);
    return g_fail ? 1 : 0;
}
