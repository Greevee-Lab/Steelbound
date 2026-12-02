/* render_aa.c - W592 EDGE-AA: MSAA-Zwillinge (Welt-/Monitor-RTs, Backbuffer), Alpha-to-Coverage, Mip-Kette
 * der internen Aufloesung (aa_ss). Ablauf und Grundsatz: render_aa.h. Alles hinter aa_msaa/aa_ss
 * (Standard aus): ohne Schalter gibt es keinen Eintrag, aa_om_set/aa_clear_* reichen nur durch.
 *
 * Zustand je Context (Immediate des Spiel-Threads, Deferred des Render-Threads der Zwischenbilder):
 * welcher Eintrag zuletzt ueber aa_om_set gebunden wurde und wie viele Draws seitdem liefen. Beim Wechsel
 * wird der TATSAECHLICH gebundene Zwilling (OMGetRenderTargets) aufgeloest - fremde Stellen, die Ziele per
 * Sichern/Wiederherstellen roh binden (Nachbearbeitung, Overlay, ip_state_restore), bleiben so korrekt. */
#include "render_int.h"
#include "render_aa.h"

int g_aa_on;
volatile long g_aa_nstale;

#define AA_MAX 48
#define AA_DMAX 32
#define AA_CTX 4
#define AA_BV 64
#define AA_MAX_SAMPLES (96u * 1024u * 1024u) /* Samples je Zwilling (Speicher): 3072^2 x 8 waere 75 M */

typedef struct {
    ID3D11RenderTargetView *rtv;   /* Schluessel (eigene Referenz) */
    ID3D11Texture2D *tex;          /* T (eigene Referenz) */
    ID3D11ShaderResourceView *srv; /* T: Laden und GenerateMips (alle Stufen), bei Bedarf */
    D3D11_TEXTURE2D_DESC td;
    DXGI_FORMAT vfmt;              /* Format der RTV (Aufloesen) */
    int kind;
    int want;                      /* Zwilling gewuenscht (Stufe, Bereich, Format) */
    int mips;                      /* T hat eine Mip-Kette (aa_ss) -> GenerateMips nach dem Zeichnen */
    UINT samples;
    ID3D11Texture2D *mtex;
    ID3D11RenderTargetView *mrtv;
    int stale;                     /* T neuer als M -> vor dem naechsten Draw laden */
    int dirty;                     /* M geloescht/geladen seit dem letzten Aufloesen */
    int hist;                      /* M seit dem letzten Laden beschrieben (Samples tragen Verlauf, aa_bbsync) */
    unsigned nres, nload, nbind;
} aa_ent_t;

typedef struct {
    ID3D11DepthStencilView *dsv;   /* Schluessel (eigene Referenz) */
    ID3D11Texture2D *tex;          /* Original-Tiefe (eigene Referenz) */
    UINT samples;
    ID3D11Texture2D *mtex;
    ID3D11DepthStencilView *mdsv;
    int stale;                     /* Original direkt beschrieben (Schattenkopie) -> nur DIAG */
} aa_dep_t;

typedef struct { ID3D11DeviceContext *c; int bound; unsigned ndraw; } aa_ctx_t;

static aa_ent_t s_e[AA_MAX];
static volatile LONG s_n_at[13]; /* DIAG(W592) aa_diag_at */
static aa_dep_t s_d[AA_DMAX];
static aa_ctx_t s_x[AA_CTX];
static struct { ID3D11BlendState *o, *v; } s_bv[AA_BV];
static unsigned s_nbv;
static SRWLOCK s_lk = SRWLOCK_INIT;
static int s_samples, s_scope, s_a2c, s_ss, s_checked_s;
static int s_ss_start = -1; /* W631: aa_ss beim Start (gilt bis zum Neustart) */
static ID3D11VertexShader *s_vs;
static ID3D11PixelShader *s_ps;
static ID3D11RasterizerState *s_rs;
static int s_sh_state; /* 0 nicht versucht, 1 bereit, -1 gescheitert */
/* DIAG-Zaehler (seit der letzten Zeile) */
static volatile long s_n_bind, s_n_res, s_n_load, s_n_a2c, s_n_dstale, s_n_fallback, s_n_noload;
static volatile long s_n_direct; /* W642: Selbst-Sampling-Draws direkt in T */

static const char kAA_VS[] =
    "float4 main(uint id : SV_VertexID) : SV_Position {\n"
    "  float2 p = float2((float)((id << 1) & 2u), (float)(id & 2u));\n"
    "  return float4(p * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0); }\n";
static const char kAA_PS[] =
    "Texture2D<float4> t0 : register(t0);\n"
    "float4 main(float4 p : SV_Position) : SV_Target { return t0.Load(int3((int2)p.xy, 0)); }\n";

#define AA_BPTR(b) ((b)->lpVtbl->GetBufferPointer(b))
#define AA_BSIZE(b) ((b)->lpVtbl->GetBufferSize(b))
#define AA_BREL(b) ((b)->lpVtbl->Release(b))

/* ---------- Gatter / Stufe ---------- */

static UINT aa_check_samples(UINT want)
{
    UINT s, q1 = 0, q2 = 0;
    if (!g_dev || want < 2u) { return 0; }
    for (s = want; s >= 2u; s >>= 1) {
        q1 = q2 = 0;
        if (SUCCEEDED(ID3D11Device_CheckMultisampleQualityLevels(g_dev, DXGI_FORMAT_B8G8R8A8_UNORM, s, &q1)) &&
            SUCCEEDED(ID3D11Device_CheckMultisampleQualityLevels(g_dev, DXGI_FORMAT_D24_UNORM_S8_UINT, s, &q2)) &&
            q1 > 0 && q2 > 0) {
            return s;
        }
    }
    return 0;
}

void aa_cfg_apply(void)
{
    int want = g_cfg.aa_msaa;
    static int s_last_want = -1, s_last_ss = -1, s_last_scope = -1;
    if (want != s_last_want) {
        s_samples = g_dev ? (int)aa_check_samples((UINT)want) : 0;
        s_checked_s = g_dev != NULL;
        if (want != s_last_want && (want || s_last_want > 0)) {
            HLOG_I("AA: MSAA gewuenscht %dx -> wirksam %dx (Bereich %d, Alpha-to-Coverage %d)", want, s_samples,
                   g_cfg.aa_msaa_scope, g_cfg.aa_a2c);
        }
        s_last_want = want;
    }
    s_scope = g_cfg.aa_msaa_scope & 3;
    s_a2c = g_cfg.aa_a2c ? 1 : 0;
    if (s_ss_start < 0 && g_dev) { s_ss_start = g_cfg.aa_ss; } /* W631: Startwert (Geraet steht) */
    s_ss = aa_ss_active();
    if ((s_ss != s_last_ss || s_scope != s_last_scope) && (s_ss > 100 || s_last_ss > 100)) {
        HLOG_I("AA: interne Aufloesung %d %% (Welt-/Monitor-RTs mit Mip-Kette)", s_ss);
    }
    s_last_ss = s_ss; s_last_scope = s_scope;
    g_aa_on = (s_samples > 0 && s_scope) || s_ss > 100;
}

int aa_samples(void)
{
    if (!s_checked_s && g_dev) { aa_cfg_apply(); }
    return s_samples;
}

unsigned aa_ss_factor(unsigned n)
{
    unsigned m;
    int ss = aa_ss_active();
    if (ss <= 100) { return n; }
    m = (n * (unsigned)ss + 99u) / 100u;
    return m > 8u ? 8u : (m < n ? n : m);
}

int aa_ss_mips(void) { return aa_ss_active() > 100; }

/* W631 ESC-PRESET-FREEZE: wirksame interne Aufloesung = Wert beim Start (erster aa_cfg_apply mit Geraet). Das
 * ESC-Menue (Zeile und Preset Remastered) aendert g_cfg.aa_ss zur Laufzeit; bisher legten danach nur NEUE
 * Renderziele die neue Groesse an (gemischt 100/150 %, Mip-Erzeugung je nach Anlagezeitpunkt). Jetzt gilt wie
 * angezeigt "wirkt nach Neustart" (Marke ov_rs_state), wie monitor_quality (render_monq.c). */
int aa_ss_active(void) { return s_ss_start >= 0 ? s_ss_start : g_cfg.aa_ss; }

/* ---------- Tabelle ---------- */

static int ent_find(ID3D11RenderTargetView *rtv)
{
    int i;
    if (!rtv) { return -1; }
    for (i = 0; i < AA_MAX; i++) { if (s_e[i].rtv == rtv) { return i; } }
    return -1;
}

static int ent_find_twin(ID3D11RenderTargetView *mrtv)
{
    int i;
    if (!mrtv) { return -1; }
    for (i = 0; i < AA_MAX; i++) {
        if (s_e[i].rtv && (s_e[i].mrtv == mrtv || (!s_e[i].mtex && s_e[i].mips && s_e[i].rtv == mrtv))) { return i; }
    }
    return -1;
}

static void ent_free(aa_ent_t *e)
{
    if (e->stale && e->mtex) { InterlockedDecrement(&g_aa_nstale); }
    if (e->mrtv) { ID3D11RenderTargetView_Release(e->mrtv); }
    if (e->mtex) { ID3D11Texture2D_Release(e->mtex); }
    if (e->srv) { ID3D11ShaderResourceView_Release(e->srv); }
    if (e->tex) { ID3D11Texture2D_Release(e->tex); }
    if (e->rtv) { ID3D11RenderTargetView_Release(e->rtv); }
    memset(e, 0, sizeof *e);
}

static void dep_free(aa_dep_t *d)
{
    if (d->mdsv) { ID3D11DepthStencilView_Release(d->mdsv); }
    if (d->mtex) { ID3D11Texture2D_Release(d->mtex); }
    if (d->tex) { ID3D11Texture2D_Release(d->tex); }
    if (d->dsv) { ID3D11DepthStencilView_Release(d->dsv); }
    memset(d, 0, sizeof *d);
}

static int fmt_ms_ok(DXGI_FORMAT f)
{
    return f == DXGI_FORMAT_B8G8R8A8_UNORM || f == DXGI_FORMAT_R8G8B8A8_UNORM || f == DXGI_FORMAT_B8G8R8X8_UNORM ||
           f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || f == DXGI_FORMAT_R10G10B10A2_UNORM ||
           f == DXGI_FORMAT_R16G16B16A16_FLOAT;
}

static int ent_reg(ID3D11RenderTargetView *rtv, int kind)
{
    int i, fr = -1;
    ID3D11Resource *res = NULL;
    D3D11_RENDER_TARGET_VIEW_DESC vd;
    D3D11_RESOURCE_DIMENSION dim;
    aa_ent_t *e;
    for (i = 0; i < AA_MAX; i++) { if (!s_e[i].rtv) { fr = i; break; } }
    if (fr < 0) { return -1; }
    ID3D11RenderTargetView_GetResource(rtv, &res);
    if (!res) { return -1; }
    ID3D11Resource_GetType(res, &dim);
    if (dim != D3D11_RESOURCE_DIMENSION_TEXTURE2D) { ID3D11Resource_Release(res); return -1; }
    e = &s_e[fr];
    memset(e, 0, sizeof *e);
    e->tex = (ID3D11Texture2D *)res; /* Referenz aus GetResource */
    ID3D11Texture2D_GetDesc(e->tex, &e->td);
    ID3D11RenderTargetView_GetDesc(rtv, &vd);
    e->vfmt = vd.Format;
    e->rtv = rtv;
    ID3D11RenderTargetView_AddRef(rtv);
    e->kind = kind;
    e->mips = kind == AA_K_WORLD && e->td.MipLevels > 1u && (e->td.MiscFlags & D3D11_RESOURCE_MISC_GENERATE_MIPS) &&
              (e->td.BindFlags & D3D11_BIND_SHADER_RESOURCE);
    e->samples = (UINT)s_samples;
    while (e->samples > 2u && (unsigned long long)e->td.Width * e->td.Height * e->samples > AA_MAX_SAMPLES) { e->samples >>= 1; }
    e->want = s_samples > 0 && (s_scope & (kind == AA_K_WORLD ? 1 : 2)) && e->td.SampleDesc.Count == 1u &&
              e->td.ArraySize == 1u && vd.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D && vd.Texture2D.MipSlice == 0u &&
              fmt_ms_ok(e->vfmt);
    if ((e->want || e->mips) && (e->td.BindFlags & D3D11_BIND_SHADER_RESOURCE)) {
        D3D11_SHADER_RESOURCE_VIEW_DESC sd;
        memset(&sd, 0, sizeof sd);
        sd.Format = e->vfmt;
        sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        sd.Texture2D.MipLevels = (UINT)-1;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, res, &sd, &e->srv))) { e->srv = NULL; e->mips = 0; }
    }
    {
        static unsigned nlog;
        if (nlog < 24u) {
            nlog++;
            HLOG_I("AA: Ziel #%d angemeldet: %s %ux%u fmt=%u mips=%u%s -> Zwilling %s (%ux) f=%u", fr,
                   kind == AA_K_BB ? "Backbuffer" : "Welt-RT", e->td.Width, e->td.Height, (unsigned)e->vfmt,
                   e->td.MipLevels, e->mips ? " (aa_ss)" : "", e->want ? "ja" : "nein", e->want ? e->samples : 0u,
                   g_present_no);
        }
    }
    return fr;
}

static int aa_mk_twin(aa_ent_t *e)
{
    D3D11_TEXTURE2D_DESC d = e->td;
    D3D11_RENDER_TARGET_VIEW_DESC vd;
    d.MipLevels = 1; d.ArraySize = 1;
    d.SampleDesc.Count = e->samples; d.SampleDesc.Quality = 0;
    d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_RENDER_TARGET; d.CPUAccessFlags = 0; d.MiscFlags = 0;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &d, NULL, &e->mtex)) || !e->mtex) {
        e->mtex = NULL; e->want = 0;
        HLOG_W("AA: Zwilling %ux%u %ux fehlgeschlagen -> ohne MSAA", d.Width, d.Height, e->samples);
        return 0;
    }
    memset(&vd, 0, sizeof vd);
    vd.Format = e->vfmt;
    vd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DMS;
    if (FAILED(ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)e->mtex, &vd, &e->mrtv)) || !e->mrtv) {
        ID3D11Texture2D_Release(e->mtex); e->mtex = NULL; e->mrtv = NULL; e->want = 0;
        return 0;
    }
    e->stale = 1; /* erster Draw laedt T */
    InterlockedIncrement(&g_aa_nstale);
    return 1;
}

static int dep_find(ID3D11DepthStencilView *dsv)
{
    int i;
    for (i = 0; i < AA_DMAX; i++) { if (s_d[i].dsv == dsv) { return i; } }
    return -1;
}

/* MSAA-Tiefe zur Original-DSV (gleiche Groesse/Format, Stufe des Farb-Zwillings) */
static ID3D11DepthStencilView *dep_twin(ID3D11DeviceContext *c, ID3D11DepthStencilView *dsv, UINT samples)
{
    int i = dep_find(dsv), fr = -1;
    aa_dep_t *d;
    ID3D11Resource *res = NULL;
    D3D11_DEPTH_STENCIL_VIEW_DESC vd, mvd;
    D3D11_TEXTURE2D_DESC td;
    if (i >= 0) {
        if (s_d[i].samples == samples && s_d[i].mdsv) { return s_d[i].mdsv; }
        dep_free(&s_d[i]);
        fr = i;
    } else {
        for (i = 0; i < AA_DMAX; i++) { if (!s_d[i].dsv) { fr = i; break; } }
    }
    if (fr < 0) { return NULL; }
    ID3D11DepthStencilView_GetResource(dsv, &res);
    if (!res) { return NULL; }
    ID3D11DepthStencilView_GetDesc(dsv, &vd);
    if (vd.ViewDimension != D3D11_DSV_DIMENSION_TEXTURE2D) { ID3D11Resource_Release(res); return NULL; }
    d = &s_d[fr];
    memset(d, 0, sizeof *d);
    d->tex = (ID3D11Texture2D *)res;
    ID3D11Texture2D_GetDesc(d->tex, &td);
    td.MipLevels = 1; td.ArraySize = 1;
    td.SampleDesc.Count = samples; td.SampleDesc.Quality = 0;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_DEPTH_STENCIL; td.CPUAccessFlags = 0; td.MiscFlags = 0;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &d->mtex)) || !d->mtex) {
        ID3D11Texture2D_Release(d->tex); memset(d, 0, sizeof *d);
        return NULL;
    }
    memset(&mvd, 0, sizeof mvd);
    mvd.Format = vd.Format;
    mvd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DMS;
    mvd.Flags = vd.Flags;
    if (FAILED(ID3D11Device_CreateDepthStencilView(g_dev, (ID3D11Resource *)d->mtex, &mvd, &d->mdsv)) || !d->mdsv) {
        ID3D11Texture2D_Release(d->mtex); ID3D11Texture2D_Release(d->tex); memset(d, 0, sizeof *d);
        return NULL;
    }
    d->dsv = dsv;
    ID3D11DepthStencilView_AddRef(dsv);
    d->samples = samples;
    /* wie FIX(HD-PACK-ART,W262) rt_init_clear: frisch genullt (Tiefe 0, Stencil 0) */
    ID3D11DeviceContext_ClearDepthStencilView(c, d->mdsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.0f, 0);
    return d->mdsv;
}

static aa_ctx_t *ctx_slot(ID3D11DeviceContext *c)
{
    int i;
    for (i = 0; i < AA_CTX; i++) { if (s_x[i].c == c) { return &s_x[i]; } }
    for (i = 0; i < AA_CTX; i++) {
        if (!s_x[i].c) { s_x[i].c = c; s_x[i].bound = -1; s_x[i].ndraw = 0; return &s_x[i]; }
    }
    return NULL;
}

/* ---------- Aufloesen / Laden ---------- */

static void ent_resolve(ID3D11DeviceContext *c, aa_ent_t *e)
{
    if (e->mtex) {
        ID3D11DeviceContext_ResolveSubresource(c, (ID3D11Resource *)e->tex, 0, (ID3D11Resource *)e->mtex, 0, e->vfmt);
    }
    if (e->mips && e->srv) { ID3D11DeviceContext_GenerateMips(c, e->srv); }
    e->dirty = 0;
    e->nres++;
    InterlockedIncrement(&s_n_res);
}

/* Eintrag, dessen Ziel auf c tatsaechlich gebunden ist (Zwilling bzw. Mip-Ziel), sonst -1 */
static int ent_bound(ID3D11DeviceContext *c)
{
    ID3D11RenderTargetView *r = NULL;
    ID3D11DepthStencilView *d = NULL;
    int i;
    ID3D11DeviceContext_OMGetRenderTargets(c, 1, &r, &d);
    i = ent_find_twin(r);
    if (r) { ID3D11RenderTargetView_Release(r); }
    if (d) { ID3D11DepthStencilView_Release(d); }
    return i;
}

static void ctx_settle(ID3D11DeviceContext *c, aa_ctx_t *x, int keep)
{
    int cur = ent_bound(c);
    if (cur >= 0 && cur != keep) {
        aa_ent_t *e = &s_e[cur];
        if (!e->stale && (!x || cur != x->bound || x->ndraw || e->dirty)) { ent_resolve(c, e); } /* veraltet: T ist neuer */
    }
    if (x && cur >= 0 && cur != keep) { x->ndraw = 0; }
}

static int aa_sh_init(void)
{
    ID3DBlob *b = NULL;
    D3D11_RASTERIZER_DESC rd;
    if (s_sh_state) { return s_sh_state > 0; }
    s_sh_state = -1;
    if (!sb_im_compile(kAA_VS, "vs_4_0", &b)) { HLOG_E("AA: Lade-VS gescheitert"); return 0; }
    ID3D11Device_CreateVertexShader(g_dev, AA_BPTR(b), AA_BSIZE(b), NULL, &s_vs);
    AA_BREL(b);
    b = NULL;
    if (!sb_im_compile(kAA_PS, "ps_4_0", &b)) { HLOG_E("AA: Lade-PS gescheitert"); return 0; }
    ID3D11Device_CreatePixelShader(g_dev, AA_BPTR(b), AA_BSIZE(b), NULL, &s_ps);
    AA_BREL(b);
    memset(&rd, 0, sizeof rd);
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    rd.MultisampleEnable = TRUE;
    if (FAILED(ID3D11Device_CreateRasterizerState(g_dev, &rd, &s_rs))) { s_rs = NULL; }
    if (!s_vs || !s_ps || !s_rs) { return 0; }
    s_sh_state = 1;
    return 1;
}

/* T -> alle Samples von M (Vollbild-Dreieck), Pipeline-Zustand gesichert/wiederhergestellt */
static void ent_load(ID3D11DeviceContext *c, aa_ent_t *e)
{
    ID3D11RenderTargetView *sr = NULL;
    ID3D11DepthStencilView *sd = NULL;
    ID3D11VertexShader *vs = NULL;
    ID3D11PixelShader *ps = NULL;
    ID3D11GeometryShader *gs = NULL;
    ID3D11InputLayout *lay = NULL;
    D3D11_PRIMITIVE_TOPOLOGY topo;
    ID3D11BlendState *bs = NULL;
    FLOAT bf[4];
    UINT bm = 0, nvp = 1;
    ID3D11RasterizerState *rs = NULL;
    D3D11_VIEWPORT vp, nv;
    ID3D11ShaderResourceView *srv0 = NULL;
    if (!e->srv || !aa_sh_init()) { InterlockedIncrement(&s_n_noload); return; }
    ID3D11DeviceContext_OMGetRenderTargets(c, 1, &sr, &sd);
    ID3D11DeviceContext_VSGetShader(c, &vs, NULL, NULL);
    ID3D11DeviceContext_PSGetShader(c, &ps, NULL, NULL);
    ID3D11DeviceContext_GSGetShader(c, &gs, NULL, NULL);
    ID3D11DeviceContext_IAGetInputLayout(c, &lay);
    ID3D11DeviceContext_IAGetPrimitiveTopology(c, &topo);
    ID3D11DeviceContext_OMGetBlendState(c, &bs, bf, &bm);
    ID3D11DeviceContext_RSGetState(c, &rs);
    memset(&vp, 0, sizeof vp);
    ID3D11DeviceContext_RSGetViewports(c, &nvp, &vp);
    ID3D11DeviceContext_PSGetShaderResources(c, 0, 1, &srv0);

    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &e->mrtv, NULL);
    ID3D11DeviceContext_VSSetShader(c, s_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(c, s_ps, NULL, 0);
    ID3D11DeviceContext_GSSetShader(c, NULL, NULL, 0);
    ID3D11DeviceContext_IASetInputLayout(c, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_OMSetBlendState(c, NULL, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_RSSetState(c, s_rs);
    nv.TopLeftX = 0.0f; nv.TopLeftY = 0.0f; nv.Width = (float)e->td.Width; nv.Height = (float)e->td.Height;
    nv.MinDepth = 0.0f; nv.MaxDepth = 1.0f;
    ID3D11DeviceContext_RSSetViewports(c, 1, &nv);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &e->srv);
    ID3D11DeviceContext_Draw(c, 3, 0);

    ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &srv0);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &sr, sd);
    ID3D11DeviceContext_VSSetShader(c, vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(c, ps, NULL, 0);
    ID3D11DeviceContext_GSSetShader(c, gs, NULL, 0);
    ID3D11DeviceContext_IASetInputLayout(c, lay);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, topo);
    ID3D11DeviceContext_OMSetBlendState(c, bs, bf, bm);
    ID3D11DeviceContext_RSSetState(c, rs);
    if (nvp) { ID3D11DeviceContext_RSSetViewports(c, 1, &vp); }
    if (srv0) { ID3D11ShaderResourceView_Release(srv0); }
    if (rs) { ID3D11RasterizerState_Release(rs); }
    if (bs) { ID3D11BlendState_Release(bs); }
    if (lay) { ID3D11InputLayout_Release(lay); }
    if (gs) { ID3D11GeometryShader_Release(gs); }
    if (ps) { ID3D11PixelShader_Release(ps); }
    if (vs) { ID3D11VertexShader_Release(vs); }
    if (sd) { ID3D11DepthStencilView_Release(sd); }
    if (sr) { ID3D11RenderTargetView_Release(sr); }
    e->nload++;
    e->dirty = 1;
    e->hist = 0;
    InterlockedIncrement(&s_n_load);
}

static void ent_set_stale(aa_ent_t *e, int st)
{
    if (!e->mtex) { return; }
    if (st && !e->stale) { e->stale = 1; InterlockedIncrement(&g_aa_nstale); }
    else if (!st && e->stale) { e->stale = 0; InterlockedDecrement(&g_aa_nstale); }
}

/* ---------- oeffentliche Aufrufe ---------- */

int aa_kind_of(ID3D11RenderTargetView *rtv)
{
    int i, k = 0;
    if (!g_aa_on || !rtv) { return 0; }
    AcquireSRWLockShared(&s_lk);
    i = ent_find(rtv);
    if (i >= 0) { k = s_e[i].kind; }
    ReleaseSRWLockShared(&s_lk);
    return k;
}

int aa_twin_on(ID3D11RenderTargetView *rtv)
{
    int i, on = 0;
    if (!g_aa_on || !s_samples || !rtv) { return 0; }
    AcquireSRWLockShared(&s_lk);
    i = ent_find(rtv);
    if (i >= 0) { on = s_e[i].want; }
    ReleaseSRWLockShared(&s_lk);
    return on;
}

void aa_om_set(ID3D11DeviceContext *c, ID3D11RenderTargetView *rtv, ID3D11DepthStencilView *dsv, int kind)
{
    aa_ctx_t *x;
    int i;
    if (!g_aa_on || !c) { ID3D11DeviceContext_OMSetRenderTargets(c, 1, &rtv, dsv); return; }
    AcquireSRWLockExclusive(&s_lk);
    x = ctx_slot(c);
    i = ent_find(rtv);
    if (i < 0 && rtv && kind) { i = ent_reg(rtv, kind); }
    ctx_settle(c, x, i);
    if (i >= 0 && s_e[i].want && (s_e[i].mtex || aa_mk_twin(&s_e[i]))) {
        aa_ent_t *e = &s_e[i];
        ID3D11DepthStencilView *md = dsv ? dep_twin(c, dsv, e->samples) : NULL;
        if (dsv && !md) {
            InterlockedIncrement(&s_n_fallback);
            ID3D11DeviceContext_OMSetRenderTargets(c, 1, &rtv, dsv);
            if (x) { x->bound = -1; }
        } else {
            ID3D11DeviceContext_OMSetRenderTargets(c, 1, &e->mrtv, md);
            e->nbind++;
            InterlockedIncrement(&s_n_bind);
            if (x) { if (x->bound != i) { x->ndraw = 0; } x->bound = i; }
        }
    } else {
        ID3D11DeviceContext_OMSetRenderTargets(c, 1, &rtv, dsv);
        if (x) { if (x->bound != i) { x->ndraw = 0; } x->bound = (i >= 0 && s_e[i].mips) ? i : -1; }
    }
    ReleaseSRWLockExclusive(&s_lk);
}

void aa_clear_rtv(ID3D11DeviceContext *c, ID3D11RenderTargetView *rtv, const FLOAT col[4])
{
    ID3D11DeviceContext_ClearRenderTargetView(c, rtv, col);
    if (!g_aa_on || !rtv) { return; }
    AcquireSRWLockExclusive(&s_lk);
    {
        int i = ent_find(rtv);
        if (i >= 0 && s_e[i].mrtv) {
            ID3D11DeviceContext_ClearRenderTargetView(c, s_e[i].mrtv, col);
            ent_set_stale(&s_e[i], 0);
            s_e[i].dirty = 0; /* T und M gleich geloescht */
        } else if (i >= 0 && s_e[i].mips) {
            s_e[i].dirty = 1;
        }
    }
    ReleaseSRWLockExclusive(&s_lk);
}

void aa_clear_dsv(ID3D11DeviceContext *c, ID3D11DepthStencilView *dsv, UINT fl, FLOAT z, UINT8 st)
{
    ID3D11DeviceContext_ClearDepthStencilView(c, dsv, fl, z, st);
    if (!g_aa_on || !dsv) { return; }
    AcquireSRWLockExclusive(&s_lk);
    {
        int i = dep_find(dsv);
        if (i >= 0 && s_d[i].mdsv) {
            ID3D11DeviceContext_ClearDepthStencilView(c, s_d[i].mdsv, fl, z, st);
            if ((fl & (D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL)) == (D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL) ||
                (fl & D3D11_CLEAR_DEPTH)) { s_d[i].stale = 0; }
        }
    }
    ReleaseSRWLockExclusive(&s_lk);
}

void aa_resolve_res(ID3D11DeviceContext *c, ID3D11Resource *res)
{
    int i;
    if (!g_aa_on || !res) { return; }
    AcquireSRWLockExclusive(&s_lk);
    for (i = 0; i < AA_MAX; i++) {
        if (s_e[i].rtv && (ID3D11Resource *)s_e[i].tex == res && (s_e[i].mtex || s_e[i].mips) && !s_e[i].stale) {
            ent_resolve(c, &s_e[i]);
        }
    }
    ReleaseSRWLockExclusive(&s_lk);
}

void aa_flush(ID3D11DeviceContext *c, int fl)
{
    int bb_stale = fl & 1;
    aa_ctx_t *x;
    int cur;
    if (!g_aa_on || !c) { return; }
    AcquireSRWLockExclusive(&s_lk);
    x = ctx_slot(c);
    cur = ent_bound(c);
    if (cur >= 0) {
        aa_ent_t *e = &s_e[cur];
        if (!e->stale && (!x || cur != x->bound || x->ndraw || e->dirty)) { ent_resolve(c, e); }
        if (x) { x->ndraw = 0; x->bound = cur; }
        if (bb_stale && e->kind == AA_K_BB) { ent_set_stale(e, 1); }
    }
    if ((fl & 2) && g_cfg.aa_bbsync && g_cfg.interp_fps > 0) {
        /* W592 aa_bbsync (nur mit Zwischenbildern): am Bildende alle Samples beschriebener Zwillinge auf das aufgeloeste
         * Bild setzen. Teilweise abgedeckte Randpixel (z. B. letzte Zeile unter Vollbild-Quads der Startsequenz in den
         * Welt-RTs) tragen sonst Sample-Verlauf ueber Bilder hinweg; die Wiedergabe startet aber aus dem aufgeloesten
         * Stand (Schattenkopie, aa_predraw laedt T) -> ohne Angleich weicht interp_verify in diesen Pixeln ab. */
        int i;
        for (i = 0; i < AA_MAX; i++) {
            aa_ent_t *e = &s_e[i];
            int k, other = 0;
            if (!e->rtv || !e->mrtv || !e->srv || !e->hist || e->stale) { continue; }
            for (k = 0; k < AA_CTX; k++) { if (s_x[k].c && s_x[k].c != c && s_x[k].bound == i) { other = 1; } }
            if (other) { continue; } /* auf einem anderen Context gebunden: dessen Draws sind evtl. noch nicht aufgeloest */
            if (e->dirty) { ent_resolve(c, e); }
            ent_load(c, e);
            e->dirty = 0;
        }
    }
    ReleaseSRWLockExclusive(&s_lk);
}

/* W657 FIX(ISSUE190): Ziele wurden roh zurueckgebunden (ip_state_restore nach einer Wiedergabe auf dem Immediate-
 * Context): Buchfuehrung des Contexts auf das tatsaechlich gebundene Ziel setzen. Die Wiedergabe hat den Zwilling des
 * Spiels beim ersten Zielwechsel aufgeloest (ctx_settle) -> keine offenen Draws. Sonst zaehlten die folgenden Draws des
 * Spiels (ndraw, hist fuer aa_bbsync) auf den zuletzt gebundenen Schatten-Zwilling. */
void aa_ctx_rebound(ID3D11DeviceContext *c)
{
    aa_ctx_t *x;
    if (!g_aa_on || !c) { return; }
    AcquireSRWLockExclusive(&s_lk);
    x = ctx_slot(c);
    if (x) { x->bound = ent_bound(c); x->ndraw = 0; }
    ReleaseSRWLockExclusive(&s_lk);
}

void aa_note_write(ID3D11Resource *res)
{
    int i;
    if (!g_aa_on || !res) { return; }
    AcquireSRWLockExclusive(&s_lk);
    for (i = 0; i < AA_MAX; i++) {
        if (s_e[i].rtv && (ID3D11Resource *)s_e[i].tex == res) {
            ent_set_stale(&s_e[i], 1);
            if (s_e[i].mips) { s_e[i].dirty = 1; }
        }
    }
    for (i = 0; i < AA_DMAX; i++) {
        if (s_d[i].dsv && (ID3D11Resource *)s_d[i].tex == res) { s_d[i].stale = 1; }
    }
    ReleaseSRWLockExclusive(&s_lk);
}

/* A2C: Blend-Zustand ohne Mischen mit AlphaToCoverageEnable (Variante je Original, eigene Referenzen) */
static ID3D11BlendState *bv_variant(ID3D11BlendState *o)
{
    unsigned i;
    D3D11_BLEND_DESC d;
    ID3D11BlendState *v = NULL;
    for (i = 0; i < s_nbv; i++) { if (s_bv[i].o == o) { return s_bv[i].v; } }
    if (o) { ID3D11BlendState_GetDesc(o, &d); }
    else {
        memset(&d, 0, sizeof d);
        d.RenderTarget[0].SrcBlend = d.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        d.RenderTarget[0].DestBlend = d.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
        d.RenderTarget[0].BlendOp = d.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        d.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    }
    if (d.RenderTarget[0].BlendEnable || d.AlphaToCoverageEnable) { return NULL; }
    d.AlphaToCoverageEnable = TRUE;
    if (FAILED(ID3D11Device_CreateBlendState(g_dev, &d, &v)) || !v) { return NULL; }
    if (s_nbv >= AA_BV) { ID3D11BlendState_Release(v); return NULL; }
    s_bv[s_nbv].o = o; if (o) { ID3D11BlendState_AddRef(o); }
    s_bv[s_nbv].v = v;
    s_nbv++;
    return v;
}

static ID3D11BlendState *bv_orig(ID3D11BlendState *v, int *found)
{
    unsigned i;
    *found = 0;
    for (i = 0; i < s_nbv; i++) { if (s_bv[i].v == v) { *found = 1; return s_bv[i].o; } }
    return NULL;
}

void aa_predraw(ID3D11DeviceContext *c, int a2c)
{
    aa_ctx_t *x;
    if (!g_aa_on || !c) { return; }
    AcquireSRWLockExclusive(&s_lk);
    x = ctx_slot(c);
    if (x) { x->ndraw++; }
    if (x && x->bound >= 0 && s_e[x->bound].mtex) { s_e[x->bound].hist = 1; } /* W592 aa_bbsync */
    if (g_aa_nstale > 0) {
        ID3D11RenderTargetView *r = NULL;
        ID3D11DepthStencilView *d = NULL;
        int i;
        ID3D11DeviceContext_OMGetRenderTargets(c, 1, &r, &d);
        i = ent_find_twin(r);
        if (i >= 0 && s_e[i].stale && s_e[i].mrtv && s_e[i].mrtv == r) {
            ent_load(c, &s_e[i]);
            ent_set_stale(&s_e[i], 0);
        }
        if (d) {
            int k;
            for (k = 0; k < AA_DMAX; k++) {
                if (s_d[k].mdsv == d && s_d[k].stale) { s_d[k].stale = 0; InterlockedIncrement(&s_n_dstale); }
            }
        }
        if (r) { ID3D11RenderTargetView_Release(r); }
        if (d) { ID3D11DepthStencilView_Release(d); }
    }
    if (a2c >= 0 && s_a2c && s_samples) {
        ID3D11BlendState *bs = NULL;
        FLOAT bf[4];
        UINT bm = 0;
        int found = 0;
        ID3D11DeviceContext_OMGetBlendState(c, &bs, bf, &bm);
        if (a2c) {
            ID3D11BlendState *v = NULL;
            (void)bv_orig(bs, &found);
            if (!found) { v = bv_variant(bs); }
            if (v) { ID3D11DeviceContext_OMSetBlendState(c, v, bf, bm); }
            if (v || found) { InterlockedIncrement(&s_n_a2c); }
        } else {
            ID3D11BlendState *o = bv_orig(bs, &found);
            if (found) { ID3D11DeviceContext_OMSetBlendState(c, o, bf, bm); }
        }
        if (bs) { ID3D11BlendState_Release(bs); }
    }
    ReleaseSRWLockExclusive(&s_lk);
}

/* FIX(RAIN-DROPS,W642) rtt_selfcopy_seq: Draw, der sein eigenes RT ueber die Selbstkopie liest, direkt in T statt in
 * den MSAA-Zwilling M zeichnen. Die Kopie wird aus T nachgefuellt (render_rtt.c); mit M muesste vor jeder Nachkopie das
 * ganze RT aufgeloest werden (LoC-Waschanlage: Hunderte Linsen je Bild). T ist zu Beginn aktuell (die volle Kopie
 * davor loest auf), danach gilt T als neuer (aa_note_write): der naechste gewoehnliche Draw laedt T einmal nach M.
 * Die Linsen selbst haben auf der Xbox keine Kantenglaettung. Rueckgabe 1 = umgebunden (aa_direct_end rufen). */
int aa_direct_begin(ID3D11DeviceContext *c, ID3D11RenderTargetView **sr, ID3D11DepthStencilView **sd, ID3D11Resource **tres)
{
    ID3D11RenderTargetView *r = NULL, *t;
    ID3D11DepthStencilView *d = NULL, *td;
    int i;
    *sr = NULL; *sd = NULL; *tres = NULL;
    if (!g_aa_on || !c) { return 0; }
    ID3D11DeviceContext_OMGetRenderTargets(c, 1, &r, &d);
    AcquireSRWLockShared(&s_lk);
    i = ent_find_twin(r);
    if (i >= 0 && !(s_e[i].mtex && s_e[i].mrtv && s_e[i].mrtv == r)) { i = -1; }
    if (i >= 0) { *tres = (ID3D11Resource *)s_e[i].tex; }
    ReleaseSRWLockShared(&s_lk);
    if (i < 0) {
        if (r) { ID3D11RenderTargetView_Release(r); }
        if (d) { ID3D11DepthStencilView_Release(d); }
        return 0;
    }
    t = r; td = d;
    ID3D11RenderTargetView_AddRef(t);
    if (td) { ID3D11DepthStencilView_AddRef(td); }
    aa_unmap_views(&t, &td); /* Zwilling -> Original (T, Original-Tiefe) */
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &t, td);
    ID3D11RenderTargetView_Release(t);
    if (td) { ID3D11DepthStencilView_Release(td); }
    *sr = r; *sd = d; /* Bindung vorher (Referenzen bis aa_direct_end) */
    InterlockedIncrement(&s_n_direct);
    return 1;
}

void aa_direct_end(ID3D11DeviceContext *c, ID3D11RenderTargetView *sr, ID3D11DepthStencilView *sd, ID3D11Resource *tres)
{
    if (tres) { aa_note_write(tres); } /* T neuer als M */
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &sr, sd);
    if (sr) { ID3D11RenderTargetView_Release(sr); }
    if (sd) { ID3D11DepthStencilView_Release(sd); }
}

void aa_unmap_views(ID3D11RenderTargetView **rtv, ID3D11DepthStencilView **dsv)
{
    int i;
    if (!g_aa_on) { return; }
    AcquireSRWLockShared(&s_lk);
    if (rtv && *rtv) {
        for (i = 0; i < AA_MAX; i++) {
            if (s_e[i].mrtv && s_e[i].mrtv == *rtv) {
                ID3D11RenderTargetView_AddRef(s_e[i].rtv);
                ID3D11RenderTargetView_Release(*rtv);
                *rtv = s_e[i].rtv;
                break;
            }
        }
    }
    if (dsv && *dsv) {
        for (i = 0; i < AA_DMAX; i++) {
            if (s_d[i].mdsv && s_d[i].mdsv == *dsv) {
                ID3D11DepthStencilView_AddRef(s_d[i].dsv);
                ID3D11DepthStencilView_Release(*dsv);
                *dsv = s_d[i].dsv;
                break;
            }
        }
    }
    ReleaseSRWLockShared(&s_lk);
}

void aa_forget_res(ID3D11Resource *res)
{
    int i;
    AcquireSRWLockExclusive(&s_lk);
    for (i = 0; i < AA_MAX; i++) {
        if (s_e[i].rtv && (!res || (ID3D11Resource *)s_e[i].tex == res)) {
            int k;
            for (k = 0; k < AA_CTX; k++) { if (s_x[k].bound == i) { s_x[k].bound = -1; } }
            ent_free(&s_e[i]);
        }
    }
    for (i = 0; i < AA_DMAX; i++) {
        if (s_d[i].dsv && (!res || (ID3D11Resource *)s_d[i].tex == res)) { dep_free(&s_d[i]); }
    }
    ReleaseSRWLockExclusive(&s_lk);
}

/* TEST(W592) aa_ab: je Screenshot-Zeitpunkt N Bilder N+0.. mit je einer Option (Vergleichsbilder im selben Lauf).
 * Gesetzt wird im Present von Bild m-1 fuer Bild m; der Screenshot von m (d3d11_render.c) zeigt also Option m-N. */
static const struct { const char *name; int mode, msaa; } kAA_AB[AA_AB_N] = {
    { "original", 0, 0 }, { "fxaa", 1, 0 }, { "smaa", 4, 0 }, { "msaa2", 0, 2 }, { "msaa4", 0, 4 }, { "msaa8", 0, 8 },
    { "alle", 4, 4 },
};
static int s_ab_base_mode = -1, s_ab_base_msaa;

/* Bilder je Option: aa_ab=1 eins, 3 zwei (Differenzbild), 4 vier (LoC zeigt Spielbilder teils doppelt -> letztes nehmen) */
static int aa_ab_hold(void)
{
    return g_cfg.aa_ab == 4 ? 4 : g_cfg.aa_ab == 3 ? 2 : 1;
}

/* Stelle des Bilds n in der Folge (0..len-1; aa_ab=3: je Option zwei Bilder hintereinander -> Differenzbild in Bewegung) */
int aa_ab_slot(unsigned n)
{
    unsigned sf = (unsigned)g_cfg.screenshot_frame, ev = (unsigned)g_cfg.screenshot_every;
    unsigned len = (unsigned)aa_ab_hold() * AA_AB_N;
    if ((g_cfg.aa_ab != 1 && g_cfg.aa_ab != 3 && g_cfg.aa_ab != 4) || !ev || n < sf || n > sf + (unsigned)g_cfg.screenshot_max * ev + len) {
        return -1;
    }
    return (n - sf) % ev < len ? (int)((n - sf) % ev) : -1;
}

/* TEST(W592) aa_ab=2: Kostenmessung - Option wechselt alle 600 Bilder reihum (gleiche Szene/Fremdlast fuer alle) */
static const struct { const char *name; int mode, msaa; } kAA_SEG[] = {
    { "original", 0, 0 }, { "fxaa", 1, 0 }, { "smaa", 4, 0 }, { "msaa2", 0, 2 }, { "msaa4", 0, 4 }, { "msaa8", 0, 8 },
    { "alle", 4, 4 },
};

static void aa_ab_tick(void)
{
    int k;
    if (!g_cfg.aa_ab) { return; }
    if (s_ab_base_mode < 0) { s_ab_base_mode = g_cfg.aa_mode; s_ab_base_msaa = g_cfg.aa_msaa; }
    if (g_cfg.aa_ab == 2) {
        unsigned n = g_present_no + 1u, ns = (unsigned)(sizeof kAA_SEG / sizeof kAA_SEG[0]);
        k = (int)((n / 600u) % ns);
        if (n % 600u == 0u) {
            HLOG_I("AAAB seg f=%u opt=%s (aa_mode=%d aa_msaa=%d aa_ss=%d)", n, kAA_SEG[k].name, kAA_SEG[k].mode,
                   kAA_SEG[k].msaa, g_cfg.aa_ss);
        }
        g_cfg.aa_mode = kAA_SEG[k].mode;
        g_cfg.aa_msaa = kAA_SEG[k].msaa;
        return;
    }
    k = aa_ab_slot(g_present_no + 1u);
    if (k >= 0) { k /= aa_ab_hold(); }
    if (k >= 0) {
        g_cfg.aa_mode = kAA_AB[k].mode;
        g_cfg.aa_msaa = kAA_AB[k].msaa;
        HLOG_I("AAAB f=%u opt=%d %s (aa_mode=%d aa_msaa=%d aa_ss=%d)", g_present_no + 1u, k, kAA_AB[k].name, g_cfg.aa_mode,
               g_cfg.aa_msaa, g_cfg.aa_ss);
    } else {
        g_cfg.aa_mode = s_ab_base_mode;
        g_cfg.aa_msaa = s_ab_base_msaa;
    }
}

/* Schalter zur Laufzeit (ESC-Menue, aa_ab): die gerade gebundene Ausgabe des Spiel-Contexts neu binden, damit Draws
 * ohne erneutes SetRenderTarget (LoC zeichnet die Welt direkt in den BB) sofort im richtigen Ziel landen. */
static void aa_rebind_imm(int was_on)
{
    ID3D11RenderTargetView *r = NULL;
    ID3D11DepthStencilView *d = NULL;
    int kind;
    if (!g_ctx) { return; }
    sb_ctx_enter();
    ID3D11DeviceContext_OMGetRenderTargets(g_ctx, 1, &r, &d);
    if (was_on) {
        int i, k;
        AcquireSRWLockExclusive(&s_lk);
        i = ent_find_twin(r);
        if (i >= 0 && s_e[i].mtex && s_e[i].mrtv == r) {
            if (!s_e[i].stale) { ent_resolve(g_ctx, &s_e[i]); }
            ID3D11RenderTargetView_Release(r);
            r = s_e[i].rtv; ID3D11RenderTargetView_AddRef(r);
        }
        for (k = 0; d && k < AA_DMAX; k++) {
            if (s_d[k].mdsv && s_d[k].mdsv == d) {
                ID3D11DepthStencilView_Release(d);
                d = s_d[k].dsv; ID3D11DepthStencilView_AddRef(d);
                break;
            }
        }
        ReleaseSRWLockExclusive(&s_lk);
        ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &r, d);
    } else if (r) {
        kind = r == g_rtv ? AA_K_BB : aa_kind_of(r);
        if (kind) { aa_om_set(g_ctx, r, d, kind); }
    }
    if (r) { ID3D11RenderTargetView_Release(r); }
    if (d) { ID3D11DepthStencilView_Release(d); }
    sb_ctx_leave();
}

void aa_frame(void)
{
    int i, was = g_aa_on, was_s = s_samples;
    static unsigned nf;
    aa_ab_tick();
    aa_cfg_apply();
    if (s_samples != was_s) {
        /* MSAA-Stufe gewechselt (ESC-Menue, aa_ab): Spiel-Ausgabe auf das Original, Zwillinge verwerfen (neu bei der
         * naechsten Bindung mit der neuen Stufe), danach ggf. sofort wieder ueber den neuen Zwilling binden. */
        if (was && was_s) { aa_rebind_imm(1); }
        aa_forget_res(NULL);
        if (g_aa_on && s_samples) { aa_rebind_imm(0); }
    }
    if (!g_aa_on) {
        /* ausgeschaltet (ESC-Menue): Zwillinge freigeben, sobald niemand sie mehr bindet */
        int any = 0;
        for (i = 0; i < AA_MAX && !any; i++) { any = s_e[i].rtv != NULL; }
        if (!any) { return; }
    }
    nf++;
    if ((nf % 120u) == 0u || !g_aa_on) { /* Aufraeumen: Eintraege, die nur noch wir halten */
        AcquireSRWLockExclusive(&s_lk);
        for (i = 0; i < AA_MAX; i++) {
            if (s_e[i].rtv) {
                ULONG n;
                int k, bnd = 0;
                ID3D11RenderTargetView_AddRef(s_e[i].rtv);
                n = ID3D11RenderTargetView_Release(s_e[i].rtv);
                for (k = 0; k < AA_CTX; k++) { if (s_x[k].bound == i) { bnd = 1; } }
                if (n <= 1u || (!g_aa_on && !bnd)) {
                    for (k = 0; k < AA_CTX; k++) { if (s_x[k].bound == i) { s_x[k].bound = -1; } }
                    ent_free(&s_e[i]);
                }
            }
        }
        for (i = 0; i < AA_DMAX; i++) {
            if (s_d[i].dsv) {
                ULONG n;
                ID3D11DepthStencilView_AddRef(s_d[i].dsv);
                n = ID3D11DepthStencilView_Release(s_d[i].dsv);
                if (n <= 1u || !g_aa_on) { dep_free(&s_d[i]); }
            }
        }
        ReleaseSRWLockExclusive(&s_lk);
    }
    if (g_cfg.aa_diag && (nf % 600u) == 0u) {
        int ne = 0, nt = 0, nd = 0;
        for (i = 0; i < AA_MAX; i++) { if (s_e[i].rtv) { ne++; if (s_e[i].mtex) { nt++; } } }
        for (i = 0; i < AA_DMAX; i++) { if (s_d[i].dsv) { nd++; } }
        HLOG_I("AA stat f=%u: msaa=%dx a2c=%d ss=%d%% ziele=%d zwillinge=%d tiefen=%d | je 600 Bilder: binden=%ld aufloesen=%ld "
               "laden=%ld a2c-draws=%ld tiefe-veraltet=%ld rueckfall=%ld ohne-laden=%ld offen=%ld direkt=%ld",
               g_present_no, s_samples, s_a2c, s_ss, ne, nt, nd, s_n_bind, s_n_res, s_n_load, s_n_a2c, s_n_dstale,
               s_n_fallback, s_n_noload, g_aa_nstale, s_n_direct);
        s_n_bind = s_n_res = s_n_load = s_n_a2c = s_n_dstale = s_n_fallback = s_n_noload = s_n_direct = 0;
        HLOG_I("AA alphatest f=%u: GT/GE gemischt=%ld ohne-zwilling=%ld a2c=%ld | andere Funktion: LT=%ld EQ=%ld LE=%ld NE=%ld "
               "sonst=%ld | ALPHAKILL gemischt=%ld ohne=%ld a2c=%ld", g_present_no, s_n_at[1], s_n_at[2], s_n_at[3], s_n_at[6], s_n_at[7],
               s_n_at[8], s_n_at[10], s_n_at[0] + s_n_at[5], s_n_at[9], s_n_at[11], s_n_at[12]);
        memset((void *)s_n_at, 0, sizeof s_n_at);
    }
}

/* DIAG(W592): Alpha-Test-Draws des Shading-Pfads nach Ausgang (render_shade.c) */
void aa_diag_at(int k)
{
    if (k >= 0 && k < 13) { InterlockedIncrement(&s_n_at[k]); }
}
