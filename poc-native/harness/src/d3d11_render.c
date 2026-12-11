/* d3d11_render.c - Echter Present-Pfad (M2a).
 * Fenster + D3D11-Device + Swapchain in cfg-Groesse, Clear mit Spiel-Farbe,
 * Kamera/Projektion getrennt erfasst, Hor+-Aspectkorrektur, IM-Statistik.
 * W68 SPLIT: hier Fenster/UI-Thread, Device, Context-Lock, Clear/Viewport/
 * Kamera, Present, Aspect-Balken, Screenshot; Draw-Aufzeichnung/Submit in
 * render_im.c, Pipeline/VSH in render_shader.c, States in render_state.c,
 * RTT in render_rtt.c, Zensus in render_diag.c (gemeinsam: render_int.h).
 */
#include "render_int.h"
#include "render_aa.h" /* W592 EDGE-AA */
#include "sb_texhealth.h" /* W315 */
#include "sb_profile.h" /* W229 SBA() */
#include "sb_stage.h" /* W579 SB-ATMOS: stage_ab */
#include "sb_view.h" /* W595 VIEW-DIST */
#include "kernel_hle.h" /* W391: krnl_main_thread (test_render_slow_ms) */
#include "render_fx_rem.h" /* W133 REM-FX */
#include "render_post.h" /* W463 RCORE: Nachbearbeitungskette */
#include "sb_remaster.h" /* W103 REM-FRAME */
#include "render_qa.h"
#include "render_clip.h"
#include "render_vexp.h" /* W255 VIDEO-EXPORT */
#include "sb_overlay.h" /* W118 REM-OVERLAY */
#include "sb_perfhud.h" /* W122 PERF-HUD */
#include "hlock.h" /* W119 LOADLOCK */
#include "loc_render.h" /* W285 LOC-RENDER */
#include "sb_crash.h" /* W516 ISSUE-114: Geraeteverlust-Bericht */
#include "sb_gpumem.h" /* W780 GPU-VRAM-32BIT: Grafikspeicher als 64-Bit-Wert */
static int devlost_test_hit(void); /* W516 TEST gpu_lost_test (unten) */
unsigned hooks_frame_count(void); /* W516: Bildzaehler fuer den Geraeteverlust-Bericht (xdk_hooks.h) */
#include <intrin.h> /* W138 DIAG pd_diag: _ReturnAddress */

int imouse_subclassed(void); /* input_mouse.c (W118) */

static HWND g_hwnd;
ID3D11Device *g_dev;
ID3D11DeviceContext *g_ctx;
unsigned g_im_vb_pos;      /* IMRING: naechster freier Vertex */
unsigned g_im_frame_draws; /* DRAWSTORM: Draws seit Present */
static IDXGISwapChain *g_swap;
static ID3D11Resource *g_swap_res; /* FPS-INTERP (W69): Swapchain-BB, wenn das Spiel offscreen zeichnet */
#include <dxgi1_6.h> /* W468: IDXGIFactory5 (Tearing-Pruefung); unten fuer W370 ebenfalls */
/* W468 PERF-PACING swap_flip: Flip-Modell (FLIP_DISCARD, 2 Puffer). Alles zeichnet weiter in ein dauerhaftes Ziel
 * g_flip_fb (Rolle des bisherigen SEQUENTIAL-BB: Inhalt bleibt nach Present, Wiederhol-Present/Pause/Screenshots
 * unveraendert), vor jedem Present eine Kopie in den echten Swapchain-Puffer g_flip_real. g_tearing: Swapchain mit
 * ALLOW_TEARING (frame_pacing=2, VRR) - Present mit Intervall 0 im Fenster/randlos dann mit DXGI_PRESENT_ALLOW_TEARING. */
static ID3D11Texture2D *g_flip_real, *g_flip_fb;
static int g_tearing;
static void sb_flip_release(void)
{
    if (g_flip_real) { ID3D11Texture2D_Release(g_flip_real); g_flip_real = NULL; }
    if (g_flip_fb) { ID3D11Texture2D_Release(g_flip_fb); g_flip_fb = NULL; }
}
/* vor Present (unter ctx_lock bzw. im Spiel-Thread ohne Takt-Thread): Present-Flags */
static UINT sb_flip_pre_present(UINT interval)
{
    if (!g_flip_real) { return 0; }
    sb_ctx_enter();
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)g_flip_real, (ID3D11Resource *)g_flip_fb);
    sb_ctx_leave();
    if (g_tearing && interval == 0) {
        BOOL fs = FALSE;
        if (SUCCEEDED(IDXGISwapChain_GetFullscreenState(g_swap, &fs, NULL)) && !fs) { return DXGI_PRESENT_ALLOW_TEARING; }
    }
    return 0;
}
static int sb_tearing_supported(void)
{
    IDXGIFactory1 *f1 = NULL;
    IDXGIFactory5 *f5 = NULL;
    BOOL ok = FALSE;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&f1)) || !f1) { return 0; }
    if (SUCCEEDED(IDXGIFactory1_QueryInterface(f1, &IID_IDXGIFactory5, (void **)&f5)) && f5) {
        if (FAILED(IDXGIFactory5_CheckFeatureSupport(f5, DXGI_FEATURE_PRESENT_ALLOW_TEARING, &ok, sizeof ok))) { ok = FALSE; }
        IDXGIFactory5_Release(f5);
    }
    IDXGIFactory1_Release(f1);
    return ok ? 1 : 0;
}
static ID3D11RenderTargetView *g_swap_rtv; /* W107 EDGE-MODE: RTV auf g_swap_res (Maske nach der Kopie), bei Bedarf */
ID3D11RenderTargetView *g_rtv;
ID3D11DepthStencilView *g_dsv;
ID3D11ShaderResourceView *g_bb_dsrv; /* W131 SHADER-OPT2: BB-Tiefe als SRV (nur ssao/bb_depth_srv) */
ID3D11RasterizerState *g_rs_norm; /* SIDESMEAR: Standard-RS (Restore) */
ID3D11RasterizerState *g_rs_scis; /* SIDESMEAR: RS + Scissor (Box-Clip) */
unsigned g_bb_w, g_bb_h;
static int g_open;

/* Kamera-Zustand: Spiel liefert View + Projektion getrennt (SetTransform),
 * Viewport in Spiel-Pixeln (SetViewport). Renderer leitet daraus pro Auge
 * aspect-korrigierte Projektion + echten Pixel-Viewport ab. */
sb_mat4 g_view, g_proj_game, g_world[4];
sb_viewport g_vp_game = { 0, 0, 640, 480, 0.0f, 1.0f };
sb_eye g_rig[2];
static float g_last_game_aspect, g_last_out_aspect;

#include "vr.h" /* W134 VR-PROTO */
#include "sb_relaunch.h" /* W186 RESET-TITLE */
#include "sb_screen.h" /* W546 (#138) SCREEN-SELECT */
#include "sb_pause.h" /* W188 GAME-MENU */
#include "sb_photo.h" /* W195 PHOTO-MODE */
#include "sb_grain_gif.h" /* W756 GRAIN-GIF */
#include "sb_watermark.h" /* W219 WATERMARK */
#include "sb_origview.h" /* W278 ORIG-FLAG: Einblendung */
#include "sb_state.h" /* W232: sb_in_mission */
#include <dxgi1_6.h> /* W370: Adapterwahl (EnumAdapterByGpuPreference) */
#include "sbc_wire.h" /* W305 */
#include "loc_net.h" /* W366: loc_net_bye */
#include "loc_chatnet.h" /* W437 LOC-CHAT */
#include "loc_lobbylist_ovl.h" /* W443 LOC-LOBBY-LIST */
#include "loc_netpanel.h" /* W447 LOC-NET-AUTO */
#include "notify.h" /* W787 NOTIFY */
#include "ctrl_light.h" /* W789 CTRL-LIGHT-OVERLAY */
#include "sb_nethud.h" /* W788: Testbilder des F3-Panels (sb_nhud_shot_due) */
#include "loc_replayctl.h" /* W457 */
#include "loc_lobbywidget.h" /* W460 LOC-LOBBY-WIDGET */
#include "sb_gpudiag.h" /* W707: letzte GPU-Arbeit fuer den Geraeteverlust-Bericht */
#include "sb_compat.h" /* W713 PROTON-DIAG: DXVK/wined3d, Treiber-Familie, Shader-Compiler */
#include "sb_perfrep.h" /* W768 PERF-REPORT */
#include "sb_mstone.h" /* W713 PROTON-DIAG: Meilensteine d3d11/shader/frame/menu */
int g_vr_blit; /* W134 VR-PROTO: sb_render_blit zeigt ein Augenbild (ohne Nachbearbeitung des Monobilds) */

static LRESULT CALLBACK sb_wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT wmres = 0;
    if (sb_winmode_wndproc(w, msg, wp, lp, &wmres)) { /* W81 WINMODE: Alt+Enter */
        return wmres;
    }
    /* W118 REM-OVERLAY: ESC/Overlay-Tasten (ohne W79-Subclass; mit Subclass
     * fragt input_mouse.c zuerst) */
    if (!imouse_subclassed() && sb_phud_wndproc(w, msg, wp, lp)) { /* W122 PERF-HUD: F2 */
        return 0;
    }
    if (g_cfg.vr_enable && !imouse_subclassed() && sb_vr_wndproc(msg, (unsigned)wp, (long)lp)) { /* W134 VR-PROTO */
        return 0;
    }
    if (g_cfg.overlay && !imouse_subclassed() && sb_ovl_wndproc(w, msg, wp, lp)) {
        return 0;
    }
    switch (msg) {
    case WM_CLOSE:
        sb_winmode_on_close(); /* W81: Exklusiv-Vollbild verlassen */
        HLOG_I("render: Fenster geschlossen -> Exit(0)");
        loc_net_bye(); /* W366: Mitspieler sehen den Abgang sofort */
        sb_perfrep_exit(w); /* W768: Leistungsbericht einreihen (nur mit Zustimmung, nie warten) */
        sbc_wire_log_summary("Ende"); /* W305: nur sbc_usb=1 */
        hlog_close();
        ExitProcess(0);
        return 0;
    case WM_DESTROY:
        g_open = 0;
        return 0;
    default:
        return DefWindowProcW(w, msg, wp, lp);
    }
}

static void sb_create_views(void)
{
    ID3D11Texture2D *bb = NULL, *ds = NULL;
    D3D11_TEXTURE2D_DESC dd;
    HRESULT hr = IDXGISwapChain_GetBuffer(g_swap, 0, &IID_ID3D11Texture2D,
                                          (void **)&bb);
    if (FAILED(hr) || !bb) {
        HLOG_E("render: GetBuffer fehlgeschlagen (hr=0x%lX)", (long)hr);
        ExitProcess(7);
    }
    sb_flip_release();
    if (g_cfg.swap_flip) { /* W468: dauerhaftes Ziel statt des rotierenden Flip-Puffers */
        ID3D11Texture2D *fb = NULL;
        D3D11_TEXTURE2D_DESC fd;
        ID3D11Texture2D_GetDesc(bb, &fd);
        fd.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        fd.Usage = D3D11_USAGE_DEFAULT;
        fd.CPUAccessFlags = 0;
        fd.MiscFlags = 0;
        if (SUCCEEDED(ID3D11Device_CreateTexture2D(g_dev, &fd, NULL, &fb)) && fb) {
            g_flip_real = bb; /* behaelt die GetBuffer-Referenz */
            g_flip_fb = fb;
            ID3D11Texture2D_AddRef(fb);
            bb = fb;
        } else {
            HLOG_E("render: Flip-Zwischenziel %ux%u fehlgeschlagen", fd.Width, fd.Height);
            ExitProcess(7);
        }
    }
    if (g_cfg.interp_fps > 0) {
        /* FPS-INTERP (W69): Spiel zeichnet in eine Offscreen-Textur gleicher
         * Art; gezeigt wird per Kopie (Spiel-Bild oder Zwischenbild). So kann
         * der Interp-Takt praesentieren, waehrend das Spiel den naechsten
         * Tick zeichnet. Ohne interp_fps: exakt der bisherige Pfad. */
        ID3D11Texture2D *gbb = NULL;
        D3D11_TEXTURE2D_DESC bd;
        ID3D11Texture2D_GetDesc(bb, &bd);
        bd.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.CPUAccessFlags = 0;
        bd.MiscFlags = 0;
        hr = ID3D11Device_CreateTexture2D(g_dev, &bd, NULL, &gbb);
        if (SUCCEEDED(hr) && gbb) {
            g_swap_res = (ID3D11Resource *)bb; /* behaelt die GetBuffer-Referenz */
            bb = gbb;
            HLOG_I("render: FPS-INTERP Offscreen-Backbuffer %ux%u", bd.Width, bd.Height);
        }
    }
    hr = ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)bb,
                                             NULL, &g_rtv);
    ID3D11Texture2D_Release(bb);
    if (FAILED(hr)) {
        HLOG_E("render: RTV fehlgeschlagen (hr=0x%lX)", (long)hr);
        ExitProcess(7);
    }
    memset(&dd, 0, sizeof dd);
    dd.Width = g_bb_w;
    dd.Height = g_bb_h;
    dd.MipLevels = 1;
    dd.ArraySize = 1;
    dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dd.SampleDesc.Count = 1;
    dd.Usage = D3D11_USAGE_DEFAULT;
    dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    /* W131 SHADER-OPT2 (ssao): Tiefe typlos mit SRV (DSV-Format unveraendert
     * D24S8 -> Tiefentest/-werte bitgleich); nur mit ssao>0 bzw. bb_depth_srv=1. */
    if (g_cfg.ssao > 0 || g_cfg.bb_depth_srv) {
        dd.Format = DXGI_FORMAT_R24G8_TYPELESS;
        dd.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    }
    hr = ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &ds);
    if (FAILED(hr)) {
        HLOG_E("render: DS-Textur fehlgeschlagen (hr=0x%lX)", (long)hr);
        ExitProcess(7);
    }
    if (g_bb_dsrv) { ID3D11ShaderResourceView_Release(g_bb_dsrv); g_bb_dsrv = NULL; }
    if (dd.Format == DXGI_FORMAT_R24G8_TYPELESS) {
        D3D11_DEPTH_STENCIL_VIEW_DESC dvd;
        D3D11_SHADER_RESOURCE_VIEW_DESC svd;
        memset(&dvd, 0, sizeof dvd);
        dvd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        dvd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        hr = ID3D11Device_CreateDepthStencilView(g_dev, (ID3D11Resource *)ds, &dvd, &g_dsv);
        memset(&svd, 0, sizeof svd);
        svd.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        svd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        svd.Texture2D.MipLevels = 1;
        if (SUCCEEDED(hr) &&
            FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)ds, &svd, &g_bb_dsrv))) {
            g_bb_dsrv = NULL;
        }
        HLOG_I("render: BB-Tiefe typlos mit SRV (W131 ssao) %ux%u srv=%d", g_bb_w, g_bb_h, g_bb_dsrv != NULL);
    } else {
        hr = ID3D11Device_CreateDepthStencilView(g_dev, (ID3D11Resource *)ds,
                                                 NULL, &g_dsv);
    }
    ID3D11Texture2D_Release(ds);
    if (FAILED(hr)) {
        HLOG_E("render: DSV fehlgeschlagen (hr=0x%lX)", (long)hr);
        ExitProcess(7);
    }
    aa_cfg_apply(); /* W592 EDGE-AA: Stufe pruefen (Geraet steht) */
    aa_om_set(g_ctx, g_rtv, g_dsv, AA_K_BB); /* W592 (ohne Schalter: OMSetRenderTargets) */
}

/* A6 CTXTHREAD/ctx_lock: Der D3D11-Immediate-Context (g_ctx) ist NICHT
 * threadsicher (nur ID3D11Device_* ist es). Alle Context-Aufrufe laufen
 * ueber die sb_render_*-Eintritte (clear/blend/im_end/vb_draw/Present-
 * Screenshot); jeder nimmt sb_ctx_enter/leave. DIAG(CTXTHREAD):
 * g_ctx_foreign_n zaehlt Eintritte von anderen Threads als dem
 * Render-Thread (Tid des ersten Presents); pro fremder Tid eine Zeile,
 * sonst still. ctx_lock=1 serialisiert per Critical-Section (reentrant). */
static DWORD g_render_tid;
static hlock_t g_ctx_cs; /* W119 LOADLOCK: hlock (atomarer Owner, reentrant) */
static int g_ctx_cs_init;
static volatile LONG g_ctx_foreign_n;
static DWORD g_ctx_foreign_tids[8];
static int g_ctx_foreign_ntids;

static void sb_ctx_note_foreign(DWORD tid)
{
    int i;
    for (i = 0; i < g_ctx_foreign_ntids && i < 8; i++) {
        if (g_ctx_foreign_tids[i] == tid) {
            return;
        }
    }
    if (g_ctx_foreign_ntids < 8) {
        g_ctx_foreign_tids[g_ctx_foreign_ntids++] = tid;
        HLOG_W("DIAG(CTXTHREAD): Context-Eintritt von Fremd-Thread T%04x "
               "(Render-T%04x, n=%ld)", tid, g_render_tid,
               (long)g_ctx_foreign_n);
    }
}

/* PERF(PERF-FIX,W138) present_decouple: Der Present-Takt-Thread meldet vor
 * seinem Erwerb g_pd_want. Andere Threads lassen ihm an ihrer naechsten
 * aeussersten Erwerbsstelle den Vortritt (hlock ist nicht fair: der
 * Spiel-Thread nimmt die Sperre je Draw neu und wuerde den Takt sonst
 * zufaellig verzoegern). Der Takt-Thread haelt ausser ctx keine Sperre und
 * wartet auf niemanden -> kein Zyklus; das Warten hier haelt keine ctx. */
volatile LONG g_pd_want;
volatile DWORD g_pd_tid;
LONGLONG g_pd_last_q; /* letztes echtes Present (QPC, unter ctx_lock geschrieben) */
int g_phud_src;       /* Quelle des laufenden Presents fuer perf_trace: 0 Spiel-Thread, 1 Takt-Thread, 2 Wiederholung */

static void sb_ctx_pd_yield_wait(void)
{
    int k = 0;
    while (g_pd_want) {
        if (++k < 64) { YieldProcessor(); }
        else { SwitchToThread(); }
    }
}

/* DIAG(PERF-FIX,W138) pd_diag=1: aeussere ctx_lock-Regionen anderer Threads
 * > pd_diag_ms (Standard 4) mit Eintritts-/Austritts-Ruecksprungadresse
 * (sb_emu.map) -> wer den Present-Takt sperrt. */
extern unsigned g_present_no; /* weiter unten definiert */
static LONGLONG g_ctxd_q0;
static void *g_ctxd_ret;

/* DIAG(LOC-IM-LOCK) imlock_diag=1: aeussere ctx_lock-Regionen anderer Threads als des Present-Takts
 * (Halter) je Aufrufstelle (Ruecksprungadresse von sb_ctx_enter, sb_emu.dll fest ab 0x30000000) mit
 * Wanduhr- und Thread-CPU-Zeit (QueryThreadCycleTime) und die Wartezeit des Present-Takts (pd_lock) je
 * Halterstelle -> Zeile IMLOCK (sb_iml_log). Nur Zaehler und Zeiten. */
#define IML_SITES 64
typedef struct { void *site; unsigned n, n1, n3; double sum1, max, cpu1; unsigned w1, w3; double wmax; } iml_site_t;
static iml_site_t g_iml_s[IML_SITES];
static unsigned g_iml_nsite_over;
static volatile void *g_iml_hsite;      /* Stelle der laufenden aeusseren Halter-Region (0 = keine) */
static LONGLONG g_iml_hq0;
static ULONG64 g_iml_hc0;
static unsigned g_iml_hold_n, g_iml_hold_b[5]; /* > 0,5/1/2/3/5 ms */
static double g_iml_hold_max;
static unsigned g_iml_w_n, g_iml_w_b[5];      /* Present-Takt: Wartezeiten > 0,5/1/2/3/5 ms */
static double g_iml_w_max, g_iml_w_sum;
static LONGLONG g_iml_qf;
static double g_iml_cyc_per_ms;               /* Thread-Zyklen je ms (aus rdtsc/QPC geeicht) */
static LONGLONG g_iml_cal_q; static ULONG64 g_iml_cal_t;
static iml_site_t *iml_site(void *site)
{
    int i;
    for (i = 0; i < IML_SITES; i++) {
        if (g_iml_s[i].site == site) { return &g_iml_s[i]; }
        if (!g_iml_s[i].site) { g_iml_s[i].site = site; return &g_iml_s[i]; }
    }
    g_iml_nsite_over++;
    return NULL;
}
static void iml_bucket(unsigned b[5], double ms)
{
    if (ms > 0.5) { b[0]++; }
    if (ms > 1.0) { b[1]++; }
    if (ms > 2.0) { b[2]++; }
    if (ms > 3.0) { b[3]++; }
    if (ms > 5.0) { b[4]++; }
}
static void iml_hold_begin(void *site)
{
    LARGE_INTEGER q;
    if (!g_iml_qf) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); g_iml_qf = f.QuadPart; }
    QueryPerformanceCounter(&q);
    QueryThreadCycleTime(GetCurrentThread(), &g_iml_hc0);
    g_iml_hq0 = q.QuadPart;
    g_iml_hsite = site;
}
static void iml_hold_end(void)
{
    LARGE_INTEGER q;
    ULONG64 c;
    double ms, cpu;
    iml_site_t *e;
    if (!g_iml_hsite || !g_iml_qf) { return; }
    QueryPerformanceCounter(&q);
    QueryThreadCycleTime(GetCurrentThread(), &c);
    ms = (double)(q.QuadPart - g_iml_hq0) * 1000.0 / (double)g_iml_qf;
    if (!g_iml_cal_q) { g_iml_cal_q = q.QuadPart; g_iml_cal_t = __rdtsc(); }
    cpu = g_iml_cyc_per_ms > 0.0 ? (double)(c - g_iml_hc0) / g_iml_cyc_per_ms : ms;
    g_iml_hold_n++;
    iml_bucket(g_iml_hold_b, ms);
    if (ms > g_iml_hold_max) { g_iml_hold_max = ms; }
    e = iml_site((void *)g_iml_hsite);
    if (e) {
        e->n++;
        if (ms > 1.0) { e->n1++; e->sum1 += ms; e->cpu1 += cpu; }
        if (ms > 3.0) { e->n3++; }
        if (ms > e->max) { e->max = ms; }
    }
    g_iml_hsite = NULL;
}
void *sb_iml_holder_site(void) { return (void *)g_iml_hsite; }
/* Present-Takt: Wartezeit dq (QPC) in pd_lock, Halterstelle vor dem Warten. */
void sb_iml_pd_wait(LONGLONG dq, void *site)
{
    double ms;
    iml_site_t *e;
    if (!g_iml_qf) { return; }
    ms = (double)dq * 1000.0 / (double)g_iml_qf;
    g_iml_w_n++;
    g_iml_w_sum += ms;
    iml_bucket(g_iml_w_b, ms);
    if (ms > g_iml_w_max) { g_iml_w_max = ms; }
    if (ms > 1.0 && site && (e = iml_site(site)) != NULL) {
        e->w1++;
        if (ms > 3.0) { e->w3++; }
        if (ms > e->wmax) { e->wmax = ms; }
    }
}
/* Zeile IMLOCK (Present-Takt-Thread, alle 10 s; Momentaufnahme unter ctx_lock). */
void sb_iml_im_log(double secs); /* render_im.c: Teilzeiten langer sb_render_im_end */
void sb_iml_log(double secs)
{
    char sb[1400];
    size_t o = 0;
    int i;
    LARGE_INTEGER q;
    if (!g_iml_qf || secs <= 0.0) { return; }
    sb_ctx_enter();
    QueryPerformanceCounter(&q);
    if (g_iml_cal_q && q.QuadPart > g_iml_cal_q) { /* Eichung Zyklen/ms ueber die ganze Laufzeit */
        g_iml_cyc_per_ms = (double)(__rdtsc() - g_iml_cal_t) / ((double)(q.QuadPart - g_iml_cal_q) * 1000.0 / (double)g_iml_qf);
    }
    sb[0] = 0;
    for (i = 0; i < IML_SITES && g_iml_s[i].site; i++) {
        iml_site_t *e = &g_iml_s[i];
        if (!e->n1 && !e->w1) { continue; }
        o += (size_t)_snprintf_s(sb + o, sizeof sb - o, _TRUNCATE, " [%p n=%u >1ms=%u >3ms=%u max=%.2f cpu=%.0f%% takt_wartet>1ms=%u >3ms=%u max=%.2f]",
                                 e->site, e->n, e->n1, e->n3, e->max, e->sum1 > 0.0 ? 100.0 * e->cpu1 / e->sum1 : 0.0, e->w1, e->w3, e->wmax);
        if (o >= sizeof sb - 1) { break; }
    }
    HLOG_I("IMLOCK: %.1fs split=%d takt_wartet n=%u >0.5/1/2/3/5ms=%u/%u/%u/%u/%u (%.1f/min >1ms) max=%.2fms mittel=%.3fms "
           "halter n=%u >0.5/1/2/3/5ms=%u/%u/%u/%u/%u max=%.2fms stellen_voll=%u%s",
           secs, g_cfg.im_lock_split, g_iml_w_n, g_iml_w_b[0], g_iml_w_b[1], g_iml_w_b[2], g_iml_w_b[3], g_iml_w_b[4],
           g_iml_w_b[1] * 60.0 / secs, g_iml_w_max, g_iml_w_n ? g_iml_w_sum / g_iml_w_n : 0.0,
           g_iml_hold_n, g_iml_hold_b[0], g_iml_hold_b[1], g_iml_hold_b[2], g_iml_hold_b[3], g_iml_hold_b[4], g_iml_hold_max,
           g_iml_nsite_over, sb);
    sb_iml_im_log(secs);
    memset(g_iml_s, 0, sizeof g_iml_s);
    g_iml_nsite_over = 0;
    g_iml_hold_n = g_iml_w_n = 0;
    memset(g_iml_hold_b, 0, sizeof g_iml_hold_b);
    memset(g_iml_w_b, 0, sizeof g_iml_w_b);
    g_iml_hold_max = g_iml_w_max = g_iml_w_sum = 0.0;
    sb_ctx_leave();
}

/* DIAG(PERF-TICK,W168) ctx_wait_diag=1: Wartezeit des Spiel-Threads auf ctx_lock (Vortritt +
 * Erwerb, QPC-Ticks) - Zeile CTXWAIT im Present-Takt-Thread alle 10 s. */
volatile LONGLONG g_ctxw_q, g_ctxw_tick_q, g_ctxw_tick_max;
volatile LONG g_ctxw_n;
#include "render_visq_seg.h" /* W722: Sichtbarkeitstest zaehlt nur die Draws seines Threads */
extern vqs_t g_vqs;
void sb_visq_ctx_cut(unsigned long tid);
void sb_visq_ctx_resume(unsigned long tid);
__declspec(noinline) void sb_ctx_enter(void)
{
    DWORD tid;
    if (!g_ctx_cs_init) {
        return; /* vor sb_render_init: kein Device, keine Context-Aufrufe */
    }
    tid = GetCurrentThreadId();
    if (g_render_tid != 0 && tid != g_render_tid) {
        InterlockedIncrement(&g_ctx_foreign_n);
        sb_ctx_note_foreign(tid);
    }
    if (g_cfg.ctx_lock) {
        int outer = hlock_owner(&g_ctx_cs) != tid;
        LARGE_INTEGER wq0 = {0};
        int wd = g_cfg.ctx_wait_diag && outer && tid == g_render_tid &&
                 (g_pd_want || hlock_owner(&g_ctx_cs) != 0); /* DIAG(PERF-TICK,W168): nur wenn belegt/gewuenscht */
        if (wd) { QueryPerformanceCounter(&wq0); }
        if (g_pd_want && tid != g_pd_tid && outer) {
            sb_ctx_pd_yield_wait(); /* W138: Present-Takt zuerst */
        }
        hlock_enter(&g_ctx_cs);
        if (outer && g_vqs.owner && g_vqs.owner != tid) { sb_visq_ctx_cut(tid); } /* W722: fremde Arbeit unterbricht den Sichtbarkeitstest */
        if (wd) {
            LARGE_INTEGER wq1;
            QueryPerformanceCounter(&wq1);
            g_ctxw_q += wq1.QuadPart - wq0.QuadPart;
            g_ctxw_tick_q += wq1.QuadPart - wq0.QuadPart;
            g_ctxw_n++;
        }
        if (outer && g_cfg.imlock_diag && tid != g_pd_tid) { iml_hold_begin(_ReturnAddress()); } /* DIAG(LOC-IM-LOCK) */
        if (outer && g_cfg.pd_diag && tid != g_pd_tid) { /* DIAG(PERF-FIX,W138) */
            LARGE_INTEGER q;
            QueryPerformanceCounter(&q);
            g_ctxd_q0 = q.QuadPart;
            g_ctxd_ret = _ReturnAddress();
        }
    }
}

/* W138 present_decouple: ctx_lock fuer reine Device-Arbeit (frei-threaded:
 * Textur-/Shader-/Puffer-Erstellung, Datei-Lesen) ganz abgeben, damit der
 * Present-Takt nicht auf das Anlegen beim Missionsstart wartet (pd_diag:
 * Regionen 5-25 ms in sb_render_im_end/vb_draw/sb_interp_swap). Der
 * Takt-Thread aendert keinen Spielzustand am Context: Wiedergaben sichern
 * und setzen den Pipeline-Zustand zurueck (ip_state_save/-restore bzw.
 * ExecuteCommandList(..., TRUE)), wie bei den Zwischenbildern aus rec_draw.
 * Rueckgabe = gesicherte Rekursionstiefe (0 = nichts abgegeben). Ohne
 * Takt-Thread wirkungslos (alter Pfad unveraendert). */
int sb_ctx_release_all(void)
{
    DWORD tid;
    LONG r;
    if (!g_ctx_cs_init || !g_cfg.ctx_lock || !g_pd_tid || !sb_pd_on()) { return 0; }
    tid = GetCurrentThreadId();
    if (tid == g_pd_tid || hlock_owner(&g_ctx_cs) != tid) { return 0; }
    r = g_ctx_cs.recursion;
    g_ctx_cs.recursion = 1;
    sb_ctx_leave();
    return (int)r;
}

void sb_ctx_reacquire(int r)
{
    if (r <= 0) { return; }
    sb_ctx_enter();
    g_ctx_cs.recursion = r;
}

/* W138 present_decouple: in langen Warteschleifen unter ctx_lock (Sonnentest
 * blockierend) die Sperre kurz abgeben, wenn der Present-Takt sie will.
 * Nur auf aeusserster Ebene (recursion 1), sonst wirkungslos. */
void sb_ctx_yield(void)
{
    DWORD tid;
    if (!g_pd_want || !g_ctx_cs_init || !g_cfg.ctx_lock) { return; }
    tid = GetCurrentThreadId();
    if (hlock_owner(&g_ctx_cs) != tid || tid == g_pd_tid || g_ctx_cs.recursion != 1) { return; }
    {
        void *site = g_cfg.imlock_diag ? (void *)g_iml_hsite : NULL; /* DIAG(LOC-IM-LOCK): Halter-Region endet mit der Abgabe */
        if (site) { iml_hold_end(); }
        hlock_leave(&g_ctx_cs);
        sb_ctx_pd_yield_wait();
        hlock_enter(&g_ctx_cs);
        if (site) { iml_hold_begin(site); }
    }
}

/* SUSPSAFE (W10): Owner-Tid von g_ctx_cs (0 = frei/uninit). Regionen sind
 * kurz (einzelne Context-Aufrufe); NtSuspendThread suspendiert kein Ziel,
 * das eine Host-Sperre haelt. */
unsigned long sb_ctx_owner_tid(void)
{
    if (!g_ctx_cs_init || !g_cfg.ctx_lock) {
        return 0;
    }
    return (unsigned long)hlock_owner(&g_ctx_cs);
}

/* W119 DIAG(LOADLOCK): voller Sperr-Zustand fuer krnl_lock_diag. */
const hlock_t *sb_ctx_hlock(void)
{
    return &g_ctx_cs;
}

__declspec(noinline) void sb_ctx_leave(void)
{
    if (g_ctx_cs_init && g_cfg.ctx_lock) {
        if (g_cfg.imlock_diag && g_iml_hsite && g_ctx_cs.recursion == 1 &&
            hlock_owner(&g_ctx_cs) == GetCurrentThreadId()) { iml_hold_end(); } /* DIAG(LOC-IM-LOCK) */
        if (g_cfg.pd_diag && g_ctxd_q0 && g_ctx_cs.recursion == 1 &&
            hlock_owner(&g_ctx_cs) == GetCurrentThreadId()) { /* DIAG(PERF-FIX,W138): aeussere Region endet */
            static LARGE_INTEGER f;
            static unsigned n;
            LARGE_INTEGER q;
            double ms;
            if (!f.QuadPart) { QueryPerformanceFrequency(&f); }
            QueryPerformanceCounter(&q);
            ms = (double)(q.QuadPart - g_ctxd_q0) * 1000.0 / (double)f.QuadPart;
            if (ms > (g_cfg.pd_diag_ms > 0 ? (double)g_cfg.pd_diag_ms : 4.0) && n < 300u) {
                n++;
                HLOG_I("PRESENT-TAKT sperre lang: %.2fms T%04lx ein=%p aus=%p f=%u", ms, GetCurrentThreadId(),
                       g_ctxd_ret, _ReturnAddress(), g_present_no);
            }
            g_ctxd_q0 = 0;
        }
        if (g_vqs.cutter && g_ctx_cs.recursion == 1 && g_vqs.cutter == GetCurrentThreadId()) {
            sb_visq_ctx_resume(g_vqs.cutter); /* W722: Test laeuft mit neuem Abschnitt weiter (render_visq_seg.h) */
        }
        hlock_leave(&g_ctx_cs);
    }
}

/* ASPECT (W18): Vorab-Deklaration (Definition unten bei sb_im_submit). */
static void sb_aspect_bars(void);
static void side_bars_track(int had3d); /* W508 CHATBAR */

/* A6 ui_thread: eigener Fenster-Thread. Er erzeugt das Fenster (Besitz)
 * und pumpt es per GetMessage-Loop (D3D-Device/Swapchain bleiben auf
 * Loader-/Spiel-Threads nutzbar: nur CreateWindow braucht den Besitzer).
 * NICHT auf Xbox-Spiel-Threads verlegen (dort hing CreateWindowExA). */
static HANDLE g_ui_ready; /* gesetzt, wenn das Fenster steht (oder scheiterte) */
static DWORD g_ui_tid;

/* W546 (#138) SCREEN-SELECT: Startlage des Fensters fuer [display] screen (nach sb_winmode_ui_dpi, gleiche
 * DPI-Art wie CreateWindow). Leer = Standard (CW_USEDEFAULT, unveraendert); fehlt der Monitor, bleibt es beim
 * Hauptbildschirm. Neustart-Kind (W186) und versteckte Testfenster haben Vorrang (Aufrufer). */
static void sb_screen_startpos(int *x, int *y, int ww, int wh, int dry)
{
    int px = *x, py = *y, r = sb_screen_window_pos(g_cfg.screen, ww, wh, &px, &py);
    if (r > 0) { /* dry = verstecktes Testfenster: nur melden, Lage bleibt neben allen Monitoren */
        HLOG_I("render: Bildschirm %s -> Fenster %dx%d bei %d,%d%s (W546)", g_cfg.screen, ww, wh, px, py,
               dry ? " (versteckt: nur Probe)" : "");
        if (!dry) {
            *x = px;
            *y = py;
        }
    } else if (r < 0) {
        HLOG_W("render: Bildschirm %s nicht angeschlossen -> Hauptbildschirm (W546)", g_cfg.screen);
    }
}

static DWORD WINAPI sb_ui_thread(LPVOID unused)
{
    HINSTANCE hinst;
    MSG msg;
    (void)unused;
    /* Klasse registriert sb_render_init (Loader) vor dem Spawn. */
    hinst = GetModuleHandleA("sb_emu.dll");
    { /* Zwilling des Erzeugungsblocks in sb_render_init (alter Pfad). */
        RECT rc;
        DWORD ex = 0;
        int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
        rc.left = 0;
        rc.top = 0;
        rc.right = (LONG)g_bb_w;
        rc.bottom = (LONG)g_bb_h;
        sb_winmode_ui_dpi(); /* W81: DPI-Art des Fensters (nur Vollbild-Start, sonst wie bisher) */
        AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
        if (g_cfg.window_hidden) {
            ex = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
            x = GetSystemMetrics(SM_XVIRTUALSCREEN) - (rc.right - rc.left) - 200;
            y = GetSystemMetrics(SM_YVIRTUALSCREEN);
            sb_screen_startpos(&x, &y, rc.right - rc.left, rc.bottom - rc.top, 1); /* W546: nur Probe */
        } else if (!sb_relaunch_winpos(&x, &y)) { /* W186: Neustart-Kind an der Stelle des alten Fensters */
            sb_screen_startpos(&x, &y, rc.right - rc.left, rc.bottom - rc.top, 0); /* W546 (#138) */
        }
        g_hwnd = CreateWindowExW(ex, L"SB_NATIVE", L"Steel Battalion - Game Preservation Project",
                                 WS_OVERLAPPEDWINDOW, x, y,
                                 rc.right - rc.left, rc.bottom - rc.top,
                                 NULL, NULL, hinst, NULL);
        if (g_hwnd) {
            ShowWindow(g_hwnd, g_cfg.window_hidden ? SW_SHOWNOACTIVATE : SW_SHOW);
            UpdateWindow(g_hwnd);
            HLOG_I("render: UI-Thread T%04x erzeugt Fenster=0x%p (hidden=%d)",
                   GetCurrentThreadId(), g_hwnd, g_cfg.window_hidden);
        }
    }
    SetEvent(g_ui_ready); /* NACH dem Log (hlog-Reopen des Loaders folgt). */
    if (!g_hwnd) {
        return 1;
    }
    for (;;) {
        BOOL r = GetMessageW(&msg, NULL, 0, 0);
        if (r <= 0) { /* WM_QUIT (0) oder Fehler (-1) */
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    loc_net_bye(); /* W366 */
    sb_perfrep_exit(g_hwnd); /* W768 */
    hlog_close();
    ExitProcess(0);
    return 0;
}

/* W370 LOC-RB-FALLBACK-US: Grafikadapter im Log (Hybrid-Laptops: der Standardadapter kann der integrierte sein). Beim
 * ersten Menschentest kamen die 4-6 Bilder/s des Mitspielers vom Lockstep, nicht von der Grafik (Test 2: Adapter 0 =
 * GTX 1660 Ti, 20 Spielbilder/s mit Rollback). gpu_pref=1 waehlt per DXGI 1.6 den leistungsstaerksten Adapter; Standard 0 = wie
 * bisher (Standardadapter). Keine Exporte NvOptimusEnablement im Loader: dessen Abbild ueberschreibt das XBE. */
static unsigned g_ad_n, g_ad_best_mb, g_ad_best_vendor;
volatile unsigned g_sb_gpu_vendor; /* W496 NET-TELEMETRY: PCI-Hersteller-ID der benutzten GPU (Netzbericht, nur die ID) */
volatile unsigned g_sb_gpu_vram_mb; /* W746: eigener Grafikspeicher der benutzten GPU in MB (Absturzbericht: Klasse);
                                     * W780: aus sb_gpumem (64 Bit), 0 = unbekannt */
char g_sb_gpu_drv[24];              /* W746: Treiberversion (UMD) "a.b.c.d" der benutzten GPU (Absturzbericht), leer = unbekannt */
static char g_ad_best[128];

static IDXGIAdapter *sb_adapter_pick(int hw)
{
    IDXGIFactory1 *f1 = NULL;
    IDXGIFactory6 *f6 = NULL;
    IDXGIAdapter1 *a = NULL;
    IDXGIAdapter *pick = NULL;
    UINT i;
    if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void **)&f1)) || !f1) { return NULL; }
    for (i = 0; i < 8 && SUCCEEDED(IDXGIFactory1_EnumAdapters1(f1, i, &a)); i++) {
        DXGI_ADAPTER_DESC1 d;
        if (SUCCEEDED(IDXGIAdapter1_GetDesc1(a, &d)) && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            char nm[128];
            sb_gpumem_t gm; /* W780: DedicatedVideoMemory ist hier 32 Bit breit (ab 4 GB falsch) */
            unsigned mb;
            sb_gpumem_query(&d.AdapterLuid, d.DedicatedVideoMemory, &gm);
            mb = sb_gpumem_mb(gm.ded);
            WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, nm, (int)sizeof nm, NULL, NULL);
            HLOG_I("render: Adapter %u '%s' (Hersteller 0x%04X, eigener Speicher %u MB [%s, DXGI-Beschreibung %u MB], "
                   "geteilt %u MB)", i, nm, (unsigned)d.VendorId, mb, sb_gpumem_src_name(gm.src),
                   (unsigned)(d.DedicatedVideoMemory >> 20), (unsigned)(d.SharedSystemMemory >> 20));
            g_ad_n++;
            if (mb > g_ad_best_mb) {
                g_ad_best_mb = mb;
                g_ad_best_vendor = d.VendorId;
                memcpy(g_ad_best, nm, sizeof g_ad_best);
            }
        }
        IDXGIAdapter1_Release(a);
        a = NULL;
    }
    /* W551: Rueckfall ohne DXGI 1.6 (vor Windows 10 1803) = Standardadapter wie gpu_pref=0, jetzt mit Logzeile;
     * SB_TEST_NO_DXGI16 (nur Test) simuliert die fehlende Schnittstelle */
    if (hw && g_cfg.gpu_pref == 1 && (GetEnvironmentVariableA("SB_TEST_NO_DXGI16", NULL, 0) > 0 ||
                                      FAILED(IDXGIFactory1_QueryInterface(f1, &IID_IDXGIFactory6, (void **)&f6)) || !f6)) {
        f6 = NULL;
        HLOG_I("render: gpu_pref=1 -> DXGI 1.6 fehlt (EnumAdapterByGpuPreference), Standardadapter wie gpu_pref=0");
    }
    if (f6) {
        if (FAILED(IDXGIFactory6_EnumAdapterByGpuPreference(f6, 0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, &IID_IDXGIAdapter,
                                                            (void **)&pick))) {
            pick = NULL;
        }
        IDXGIFactory6_Release(f6);
        HLOG_I("render: gpu_pref=1 -> leistungsstaerkster Adapter %s", pick ? "gewaehlt" : "nicht verfuegbar (Standardadapter)");
    }
    IDXGIFactory1_Release(f1);
    return pick;
}

static unsigned g_cx_vendor; /* W713: benutzter Adapter (sb_adapter_used) */
static char g_cx_desc[128];
const char *sb_render_gpu_desc(void) { return g_cx_desc; } /* W768 PERF-REPORT: Modellname der benutzten GPU (UTF-8) */

/* W713 PROTON-DIAG: nach dem D3D11-Geraet - DXVK? (nur DXVK kennt IDXGIVkInteropDevice bzw. ID3D11VkExtDevice),
 * wined3d (d3d11.dll ist eine Wine-eigene DLL), Treiber-Familie, Shader-Compiler-Probe (Meilenstein "shader":
 * d3dcompiler_47 laden + kleinen vs_4_0/ps_4_0 uebersetzen - unter Wine oft unvollstaendig), Sleep(1)-Aufloesung.
 * Eine Logzeile COMPAT-GFX; auf Windows nur Logzeilen, sonst unveraendert. */
static const GUID kIID_DXGIVkInteropDevice = {0x3a6d8f2c, 0xb0e8, 0x4ab4, {0xb4, 0xdc, 0x4f, 0xd2, 0x48, 0x91, 0xbf, 0xa5}};
static const GUID kIID_D3D11VkExtDevice = {0x8a6e3c42, 0xf74c, 0x45b7, {0x82, 0x65, 0xa2, 0x31, 0xb6, 0x77, 0xca, 0x17}};
static void sb_compat_gfx_after_device(void)
{
    sb_compat_t *c = sb_compat_global();
    IUnknown *u = NULL;
    int dx = 0, st;
    char ln[600];
    if (!g_dev) { return; }
    if (SUCCEEDED(ID3D11Device_QueryInterface(g_dev, &kIID_DXGIVkInteropDevice, (void **)&u)) && u) {
        dx = 1;
        IUnknown_Release(u);
        u = NULL;
    } else if (SUCCEEDED(ID3D11Device_QueryInterface(g_dev, &kIID_D3D11VkExtDevice, (void **)&u)) && u) {
        dx = 1;
        IUnknown_Release(u);
    }
    sb_compat_set_gpu(c, g_cx_vendor, g_cx_desc, (unsigned)ID3D11Device_GetFeatureLevel(g_dev), dx);
    sb_compat_token(c, ln, 24);
    sb_ms_compat(ln, c->dxvk == 1 ? 2 : c->dxvk == 0 ? 1 : 0);
    sb_ms_begin(SB_MS_SHADER);
    st = sb_compat_dcomp_probe(c);
    sb_ms_mark(SB_MS_SHADER, st == SB_CS_OK ? SB_MSS_OK : SB_MSS_FAIL, st == SB_CS_OK ? 0u : c->dcomp_hr);
    c->timer_us = sb_compat_timer_us();
    sb_compat_vaprobe(c); /* nach dem Geraet: Treiber-/DXVK-Abbildungen belegen jetzt ihren Platz */
    sb_compat_gfx_line(c, ln, sizeof ln);
    HLOG_I("COMPAT-GFX: %s", ln);
    if (st != SB_CS_OK) {
        HLOG_E("COMPAT: Shader-Compiler d3dcompiler_47.dll %s (%s, hr=0x%08X) - ohne ihn startet das Spiel nicht%s",
               sb_compat_dcomp_name(st), sb_compat_mod_name(c->dcomp_mod), c->dcomp_hr,
               c->wine ? " (Wine/Proton: eingebaute d3dcompiler_47 zu alt bzw. per WINEDLLOVERRIDES ersetzt? "
                         "tools/linux/PROTON.md)" : "");
    }
}

/* Benutzter Adapter; Warnung, wenn es mehrere Grafikchips gibt und der benutzte deutlich weniger eigenen Speicher hat. */
static void sb_adapter_used(void)
{
    IDXGIDevice *dx = NULL;
    IDXGIAdapter *ad = NULL;
    DXGI_ADAPTER_DESC d;
    char nm[128];
    unsigned mb;
    if (!g_dev || FAILED(ID3D11Device_QueryInterface(g_dev, &IID_IDXGIDevice, (void **)&dx)) || !dx) { return; }
    if (SUCCEEDED(IDXGIDevice_GetAdapter(dx, &ad)) && ad) {
        if (SUCCEEDED(IDXGIAdapter_GetDesc(ad, &d))) {
            WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, nm, (int)sizeof nm, NULL, NULL);
            {   /* W780: echter Wert (64 Bit) statt DedicatedVideoMemory (32 Bit, ab 4 GB falsch); 0 = unbekannt */
                sb_gpumem_t gm;
                sb_gpumem_query(&d.AdapterLuid, d.DedicatedVideoMemory, &gm);
                mb = sb_gpumem_mb(gm.ded);
                HLOG_I("render: Grafikspeicher der benutzten GPU %u MB (Quelle %s; DXGI-Beschreibung im 32-Bit-Prozess %u MB)",
                       mb, sb_gpumem_src_name(gm.src), (unsigned)(d.DedicatedVideoMemory >> 20));
            }
            g_sb_gpu_vendor = (unsigned)d.VendorId; /* W496 */
            g_sb_gpu_vram_mb = mb; /* W746 */
            {   /* W746: Treiberversion (UMD) ueber CheckInterfaceSupport - nur die vier Zahlen */
                LARGE_INTEGER uv;
                if (SUCCEEDED(IDXGIAdapter_CheckInterfaceSupport(ad, &IID_IDXGIDevice, &uv))) {
                    _snprintf_s(g_sb_gpu_drv, sizeof g_sb_gpu_drv, _TRUNCATE, "%u.%u.%u.%u", (unsigned)HIWORD(uv.HighPart),
                                (unsigned)LOWORD(uv.HighPart), (unsigned)HIWORD(uv.LowPart), (unsigned)LOWORD(uv.LowPart));
                }
            }
            HLOG_I("render: Grafik laeuft auf '%s' (Hersteller 0x%04X, eigener Speicher %u MB, Treiber %s, %u Adapter, gpu_pref=%d)",
                   nm, (unsigned)d.VendorId, mb, g_sb_gpu_drv[0] ? g_sb_gpu_drv : "?", g_ad_n, g_cfg.gpu_pref);
            g_cx_vendor = (unsigned)d.VendorId; /* W713: fuer sb_compat_gfx_after_device */
            memcpy(g_cx_desc, nm, sizeof g_cx_desc);
            if (g_ad_n > 1 && mb && g_ad_best_mb >= 2u * (mb + 256u)) { /* W780: nur mit bekanntem Wert */
                HLOG_W("render: Spiel laeuft nicht auf dem staerksten Grafikchip ('%s', %u MB, Hersteller 0x%04X) - "
                       "Launcher > Grafik > Grafikchip 'Hohe Leistung' (gpu_pref=1) oder Windows-Grafikeinstellungen: "
                       "sb_ldr.exe auf 'Hohe Leistung'", g_ad_best, g_ad_best_mb, /* W551: Launcher-Option */
                       g_ad_best_vendor);
            }
        }
        IDXGIAdapter_Release(ad);
    }
    IDXGIDevice_Release(dx);
}

void sb_render_init(void)
{
    WNDCLASSW wc;
    DXGI_SWAP_CHAIN_DESC sd;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0,
                                   D3D_FEATURE_LEVEL_10_1,
                                   D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL got = 0;
    RECT rc;
    HRESULT hr;
    if (g_dev) {
        return;
    }
    sb_ms_begin(SB_MS_D3D11); /* W713: Fenster + D3D11-Geraet */
    g_bb_w = g_cfg.width ? g_cfg.width : 640;
    g_bb_h = g_cfg.height ? g_cfg.height : 480;
    /* 1-ms-Timergranularitaet, sonst taktet Sleep() nur 64 FPS (15,6 ms). */
    timeBeginPeriod(1);
    /* A6 ctx_lock: Context-Schloss VOR allen Spiel-Threads anlegen. */
    if (!g_ctx_cs_init) {
        g_ctx_cs_init = 1; /* W119: hlock braucht keine Init */
    }

    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = sb_wndproc;
    /* NICHT GetModuleHandleA(NULL): sb_ldr liegt auf 0x10000 im Header-Swap
     * mit dem XBE — user32 wuerde dort Muell lesen. DLL-Handle ist sauber. */
    wc.hInstance = GetModuleHandleA("sb_emu.dll");
    wc.lpszClassName = L"SB_NATIVE";
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    /* W585 ICONS: Spiel-Icon fuer Titelleiste/Taskleiste/Alt+Tab aus sb_emu.dll (sb_game_win.ico,
     * Ressource 1) - die Ressourcen von sb_ldr.exe sind zur Laufzeit nicht lesbar (Header-Swap,
     * s. o.). Kleine Groesse je DPI waehlt Windows selbst aus derselben Ressource (hIconSm leer). */
    wc.hIcon = LoadIconA(wc.hInstance, MAKEINTRESOURCEA(1));
    RegisterClassW(&wc);
    /* A6 ui_thread: Fenster gehoert dem UI-Thread (erzeugt+pumpt dort).
     * Alter Pfad (0): Loader erzeugt, Present + Pump-Thread pumpen. */
    if (g_cfg.ui_thread) {
        HANDLE hui;
        DWORD owner;
        DWORD_PTR smres = 0;
        LRESULT smok;
        g_ui_ready = CreateEventA(NULL, TRUE, FALSE, NULL);
        if (!g_ui_ready) {
            HLOG_E("render: UI-Event fehlgeschlagen (GLE=%lu)", GetLastError());
            sb_ms_mark(SB_MS_D3D11, SB_MSS_FAIL, (unsigned)HRESULT_FROM_WIN32(GetLastError())); /* W713 */
            ExitProcess(7);
        }
        hui = CreateThread(NULL, 0, sb_ui_thread, NULL, 0, &g_ui_tid);
        if (!hui) {
            HLOG_E("render: UI-Thread fehlgeschlagen (GLE=%lu)", GetLastError());
            sb_ms_mark(SB_MS_D3D11, SB_MSS_FAIL, (unsigned)HRESULT_FROM_WIN32(GetLastError())); /* W713 */
            ExitProcess(7);
        }
        CloseHandle(hui);
        WaitForSingleObject(g_ui_ready, INFINITE);
        if (!g_hwnd) {
            HLOG_E("render: CreateWindow (UI-Thread) fehlgeschlagen");
            sb_ms_mark(SB_MS_D3D11, SB_MSS_FAIL, (unsigned)E_HANDLE); /* W713: kein Fenster */
            ExitProcess(7);
        }
        /* Pump-Beweis: WM_NULL wird erst zugestellt, wenn die UI-Loop laeuft. */
        owner = GetWindowThreadProcessId(g_hwnd, NULL);
        smok = SendMessageTimeoutA(g_hwnd, WM_NULL, 0, 0, SMTO_BLOCK, 5000,
                                   &smres);
        HLOG_I("render: UI-Fenster=0x%p owner-tid=0x%x ui-tid=0x%x pump=%s",
               g_hwnd, owner, g_ui_tid, smok ? "ok" : "TIMEOUT");
    } else {
    rc.left = 0;
    rc.top = 0;
    rc.right = (LONG)g_bb_w;
    rc.bottom = (LONG)g_bb_h;
    sb_winmode_ui_dpi(); /* W81 (alter Pfad: Loader-Thread besitzt das Fenster) */
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    {
        /* HIDDENWIN (31.10.): Testlaeufe stoeren nicht - Fenster links
         * neben allen Monitoren, ohne Taskleisten-Eintrag, ohne Fokus.
         * Fuer Windows bleibt es sichtbar -> Rendern/Present/Screenshots
         * (aus dem Render-Target) laufen unveraendert. */
        DWORD ex = 0;
        int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
        if (g_cfg.window_hidden) {
            ex = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
            x = GetSystemMetrics(SM_XVIRTUALSCREEN) - (rc.right - rc.left) - 200;
            y = GetSystemMetrics(SM_YVIRTUALSCREEN);
            sb_screen_startpos(&x, &y, rc.right - rc.left, rc.bottom - rc.top, 1); /* W546: nur Probe */
        } else if (!sb_relaunch_winpos(&x, &y)) { /* W186: Neustart-Kind an der Stelle des alten Fensters */
            sb_screen_startpos(&x, &y, rc.right - rc.left, rc.bottom - rc.top, 0); /* W546 (#138) */
        }
        g_hwnd = CreateWindowExW(ex, L"SB_NATIVE", L"Steel Battalion - Game Preservation Project",
                                 WS_OVERLAPPEDWINDOW, x, y,
                                 rc.right - rc.left, rc.bottom - rc.top,
                                 NULL, NULL, wc.hInstance, NULL);
    }
    } /* else ui_thread: Fenster steht (alter Block oben unveraendert) */
    if (!g_hwnd) {
        HLOG_E("render: CreateWindow fehlgeschlagen (GLE=%lu)", GetLastError());
        sb_ms_mark(SB_MS_D3D11, SB_MSS_FAIL, (unsigned)HRESULT_FROM_WIN32(GetLastError())); /* W713 */
        ExitProcess(7);
    }
    memset(&sd, 0, sizeof sd);
    sd.BufferCount = 1; /* M2b: SEQUENTIAL (RTV bleibt gueltig) */
    sd.BufferDesc.Width = g_bb_w;
    sd.BufferDesc.Height = g_bb_h;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 120;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = g_hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_SEQUENTIAL;
    /* W81: Moduswechsel nur erlauben, wenn exklusiv erreichbar ist (sonst 0 = bisher). */
    g_swap_flags = (g_cfg.alt_enter && (g_cfg.window_mode == 2 ||
                    (g_cfg.window_mode == 0 && g_cfg.alt_enter_mode == 2)))
                       ? DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH : 0u;
    /* W468 PERF-PACING: frame_pacing=2 (VRR) = Flip-Modell + Tearing erlaubt (wenn das System es kann); VR und
     * Fenster ohne Offscreen-Weg bleiben unberuehrt, swap_flip=1 allein = Flip ohne Tearing. */
    if (g_cfg.frame_pacing == 2 && !g_cfg.vr_enable) { g_cfg.swap_flip = 1; }
    if (g_cfg.vr_enable) { g_cfg.swap_flip = 0; }
    if (g_cfg.swap_flip) {
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if (g_cfg.frame_pacing == 2 && sb_tearing_supported()) {
            g_tearing = 1;
            g_swap_flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
        }
        HLOG_I("render: Flip-Modell (W468 frame_pacing=%d), Tearing %s", g_cfg.frame_pacing,
               g_tearing ? "erlaubt (VRR/G-Sync/FreeSync im Fenster/randlos)" : "aus");
    }
    sd.Flags = g_swap_flags;
    {   /* W302 AMD-ARTIFACTS: d3d_debug/d3d_warp (Standard 0 = Hardware ohne Flags wie bisher) */
        HRESULT hdbg = S_OK;
        IDXGIAdapter *pick = sb_adapter_pick(sb_d3ddbg_driver() == D3D_DRIVER_TYPE_HARDWARE); /* W370 */
        hr = pick ? D3D11CreateDeviceAndSwapChain(pick, D3D_DRIVER_TYPE_UNKNOWN, NULL, sb_d3ddbg_create_flags(), levels, 3,
                                                  D3D11_SDK_VERSION, &sd, &g_swap, &g_dev, &got, &g_ctx)
                  : E_FAIL;
        if (pick && FAILED(hr)) { HLOG_W("render: gewaehlter Adapter scheitert (hr=0x%lX) - Standardadapter", (long)hr); }
        if (pick) { IDXGIAdapter_Release(pick); }
        if (FAILED(hr))
        hr = D3D11CreateDeviceAndSwapChain(NULL, sb_d3ddbg_driver(), NULL, sb_d3ddbg_create_flags(),
                                           levels, 3, D3D11_SDK_VERSION, &sd,
                                           &g_swap, &g_dev, &got, &g_ctx);
        if (FAILED(hr) && sb_d3ddbg_create_flags()) { /* SDK-Schicht fehlt -> ohne Debug */
            hdbg = hr;
            hr = D3D11CreateDeviceAndSwapChain(NULL, sb_d3ddbg_driver(), NULL, 0,
                                               levels, 3, D3D11_SDK_VERSION, &sd,
                                               &g_swap, &g_dev, &got, &g_ctx);
        }
        if (FAILED(hr) && g_cfg.swap_flip) { /* W468: Flip nicht moeglich -> Blit wie bisher */
            HLOG_W("render: Flip-Swapchain scheitert (hr=0x%lX) - Blit (SEQUENTIAL) wie bisher", (long)hr);
            g_cfg.swap_flip = 0;
            g_tearing = 0;
            g_swap_flags &= ~(unsigned)DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
            sd.BufferCount = 1;
            sd.SwapEffect = DXGI_SWAP_EFFECT_SEQUENTIAL;
            sd.Flags = g_swap_flags;
            hr = D3D11CreateDeviceAndSwapChain(NULL, sb_d3ddbg_driver(), NULL, 0, levels, 3, D3D11_SDK_VERSION, &sd,
                                               &g_swap, &g_dev, &got, &g_ctx);
        }
        if (SUCCEEDED(hr)) { sb_d3ddbg_init(g_dev, hdbg); }
    }
    if (FAILED(hr)) {
        HLOG_E("render: D3D11CreateDeviceAndSwapChain (hr=0x%lX)", (long)hr);
        sb_ms_mark(SB_MS_D3D11, SB_MSS_FAIL, (unsigned)hr); /* W713 */
        ExitProcess(7);
    }
    sb_adapter_used(); /* W370 */
    sb_create_views();
    sb_winmode_init(g_hwnd, g_swap); /* W81 WINMODE (Wechsel erst am ersten Present) */
    if (g_cfg.vr_enable) { sb_vr_init(); } /* W134 VR-PROTO (Standard aus) */
    /* A6: UI-Thread zeigt sein Fenster selbst (nur alter Pfad hier). */
    if (!g_cfg.ui_thread) { ShowWindow(g_hwnd, g_cfg.window_hidden ? SW_SHOWNOACTIVATE : SW_SHOW); }
    if (!g_cfg.ui_thread) { UpdateWindow(g_hwnd); }
    /* M2c: Eigener Pump-Thread (Fenster bleibt bedienbar, auch wenn das */
    /* Spiel nicht presentet; interaktiver NUDE-MAKER-Hang). */
    {
        extern DWORD WINAPI sb_pump_thread(LPVOID);
        /* A6: Pump-Thread nur im alten Pfad (ui_thread=0). */
        HANDLE hp = g_cfg.ui_thread ? NULL : CreateThread(NULL, 0, sb_pump_thread, NULL, 0, NULL);
        if (hp) { CloseHandle(hp); }
    }
    g_open = 1;
    HLOG_I("render: D3D11 bereit (%ux%u, FL=0x%X, Fenster=0x%p)", g_bb_w, g_bb_h,
           (unsigned)got, g_hwnd);
    sb_ms_mark(SB_MS_D3D11, SB_MSS_OK, (unsigned)got); /* W713: Code = Feature-Level */
    sb_compat_gfx_after_device(); /* W713: DXVK/wined3d, Treiber-Familie, Shader-Compiler (Meilenstein shader) */
    sb_warm_start(); /* W139 PERF-WARM: warm_shaders (Standard 0) */
    sb_warm_gpu_start(); /* W139 PERF-WARM: warm_gpu */
}

DWORD WINAPI sb_pump_thread(LPVOID unused)
{
    MSG msg;
    (void)unused;
    for (;;) {
        while (!g_cfg.ui_thread && PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { hlog_close(); ExitProcess(0); }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(33);
    }
}

void sb_render_shutdown(void)
{
    if (g_rtv) {
        ID3D11RenderTargetView_Release(g_rtv);
        g_rtv = NULL;
    }
    if (g_dsv) {
        ID3D11DepthStencilView_Release(g_dsv);
        g_dsv = NULL;
    }
    if (g_swap_rtv) { /* W107 */
        ID3D11RenderTargetView_Release(g_swap_rtv);
        g_swap_rtv = NULL;
    }
    if (g_swap_res) {
        ID3D11Resource_Release(g_swap_res);
        g_swap_res = NULL;
    }
    if (g_swap) {
        IDXGISwapChain_Release(g_swap);
        g_swap = NULL;
    }
    if (g_ctx) {
        ID3D11DeviceContext_Release(g_ctx);
        g_ctx = NULL;
    }
    if (g_dev) {
        ID3D11Device_Release(g_dev);
        g_dev = NULL;
    }
    if (g_hwnd) {
        /* A6: UI-Fenster gehoert dem UI-Thread -> per Message schliessen. */
        if (g_cfg.ui_thread) { PostMessageA(g_hwnd, WM_CLOSE, 0, 0); }
        else { DestroyWindow(g_hwnd); }
        g_hwnd = NULL;
    }
    g_open = 0;
}

int sb_render_is_open(void)
{
    return g_open && g_dev != NULL;
}

/* Hor+-Aspectkorrektur: vertikales Sichtfeld bleibt (kein Stretch, kein
 * Crop), horizontal oeffnet sich das Bild bei 21:9/32:9. Dazu wird nur
 * proj[0] (X-Skalierung) mit SpielAspect/ZielAspect skaliert — die
 * Spiel-Projektion selbst bleibt unangetastet gespeichert (VR-Mods und
 * Debug koennen jederzeit beide einsehen). */
static void sb_update_rig(void)
{
    float game_aspect = g_game_disp_aspect, out_aspect, k; /* W326: SB 640/480 wie bisher */
    unsigned i;
    if (g_vp_game.w && g_vp_game.h) {
        game_aspect = (float)g_vp_game.w / (float)g_vp_game.h;
        if (g_game_fb_w != 640u || g_game_fb_h != 480u) { /* W277 LoC: Pixelseitenverhaeltnis (720x480 = 4:3; W326: 16:9 anamorph) */
            game_aspect *= g_game_disp_aspect / ((float)g_game_fb_w / (float)g_game_fb_h);
        }
    }
    out_aspect = (float)g_bb_w / (float)(g_bb_h ? g_bb_h : 1);
    k = game_aspect / out_aspect;
    /* Auge 0 = Vollbild (Mono). Auge 1 reserviert (Stereo/VR-Mod). */
    for (i = 0; i < 2; i++) {
        memcpy(g_rig[i].view.m, g_view.m, sizeof g_view.m);
        memcpy(g_rig[i].proj.m, g_proj_game.m, sizeof g_proj_game.m);
        g_rig[i].proj.m[0] *= k;
        g_rig[i].vp.x = 0;
        g_rig[i].vp.y = 0;
        g_rig[i].vp.w = g_bb_w;
        g_rig[i].vp.h = g_bb_h;
        g_rig[i].vp.minz = g_vp_game.minz;
        g_rig[i].vp.maxz = g_vp_game.maxz;
    }
    if (game_aspect != g_last_game_aspect || out_aspect != g_last_out_aspect) {
        static unsigned nchg;
        g_last_game_aspect = game_aspect;
        g_last_out_aspect = out_aspect;
        nchg++;
        /* DIAGNOSE: Mission wechselt Viewport pro Objekt (1.0/1.33) ->
         * nur jedes 512. loggen (Spam), Rest still uebernehmen. */
        if (nchg <= 4 || (nchg % 512) == 0) {
            HLOG_I("render: aspect Spiel=%.3f Ziel=%.3f k=%.3f (Hor+, #%u)",
                   game_aspect, out_aspect, k, nchg);
        }
    }
}

unsigned g_game_fb_w = 640u, g_game_fb_h = 480u; /* W277: SB fest 640x480 */
float g_game_disp_aspect = 640.0f / 480.0f; /* W326 LOC-WIDE: SB fest 4:3, LoC 16:9 bei WIDESCREEN */
int g_loc_wide; /* W326: LoC nativ 16:9 (nur LoC-Profil) */

void sb_render_on_create_device(unsigned want_w, unsigned want_h)
{
    sb_render_init();
    if (g_sba_loc && want_w >= 320u && want_w <= 1920u && want_h >= 240u && want_h <= 1080u) {
        g_game_fb_w = want_w; /* W277 LOC-DISC: LoC 720x480 (nur LoC-Profil) */
        g_game_fb_h = want_h;
        HLOG_I("render: LoC-Framebuffer %ux%u -> 2D in die 4:3-Box (Xbox-Ausgabe 4:3, Pixel %.3f:1)", want_w, want_h,
               (4.0f / 3.0f) / ((float)want_w / (float)want_h));
    }
    /* Spiel wuenscht 640x480 — Backbuffer bleibt cfg-Groesse (Hor+ statt
     * Stretch). Echte Resize-Anforderung (Menue-Option o.ae.) spaeter (M2b). */
    (void)want_w;
    (void)want_h;
    sb_update_rig();
}

/* W177 CLEAR-FLAGS: Spiel-Flags (Xbox D3DDevice_Clear) -> interne D3D11-Bits.
 * clear_xbflags=1: Xbox-Semantik (XBX_CLEAR_*, render_int.h), 0 = alt
 * (Spiel-Flags direkt als PC-Bits: 0xF0 loescht nichts, 0x3 Farbe+Z). */
unsigned sb_clear_eff(unsigned xflags)
{
    if (!g_cfg.clear_xbflags) { return xflags; }
    return ((xflags & XBX_CLEAR_TARGET) ? XB_CLEAR_TARGET : 0u)
         | ((xflags & XBX_CLEAR_ZBUFFER) ? XB_CLEAR_ZBUFFER : 0u)
         | ((xflags & XBX_CLEAR_STENCIL) ? XB_CLEAR_STENCIL : 0u);
}

unsigned g_last_clear, g_last_clear_flags; /* DIAG(MOVIE): letztes Clear */
int g_submit_vb; /* DIAG(MOVIE): 1 = Submit via sb_render_vb_draw */

void sb_render_clear(unsigned flags, unsigned color, float z, unsigned stencil)
{
    float c[4];
    unsigned long ds = 0;
    if (!g_dev) {
        return;
    }
    /* Xbox-Farbe ist ARGB (A@24 R@16 G@8 B@0). */
    c[0] = (float)((color >> 16) & 0xFF) / 255.0f;
    c[1] = (float)((color >> 8) & 0xFF) / 255.0f;
    c[2] = (float)(color & 0xFF) / 255.0f;
    c[3] = (float)((color >> 24) & 0xFF) / 255.0f;
    g_last_clear = color; g_last_clear_flags = flags; /* DIAG(MOVIE) */
    if (g_cfg.fx_diag) { /* DIAG(FRONT-HANGAR,W101): Clear-Flags je Ziel (je Kombination einmal) */
        static unsigned ck[64], cn;
        unsigned key = (flags & 0xFFu) | ((unsigned)(rtt_active() ? g_rtt_bound + 1 : 0) << 8), q;
        for (q = 0; q < cn; q++) { if (ck[q] == key) { break; } }
        if (q == cn && cn < 64u) {
            ck[cn++] = key;
            HLOG_W("CLRDIAG f=%u flags=0x%X color=0x%08X z=%.3f st=%u tgt=%s%d",
                   g_present_no, flags, color, z, stencil, rtt_active() ? "RT" : "BB",
                   rtt_active() ? g_rtt_bound : 0);
        }
    }
    rtt_note_clear(flags, color); /* RTT-Session (beide Modi) */
    if (g_cfg.bloom_diag) { bloom_diag_clear(flags, color); } /* DIAG(SHADE-BLOOM,W112) */
    if (rtt_active()) { rq_text_on_clear(g_rtt[g_rtt_bound].surf, flags, color); } /* FIX(DLGTEXT2,W97) */
    if (g_sba_loc && rtt_active()) { loc_render_on_clear(g_rtt[g_rtt_bound].surf, flags, color); } /* W297: LoC-Textebene */
    /* FIX(CLEAR-XB,W101/W177): Xbox-Clear-Flags (TARGET = 0xF0 je Kanal
     * R/G/B/A 0x10..0x80, ZBUFFER = 0x1, STENCIL = 0x2; Beleg W177: eigene
     * Disassembly D3DDevice_Clear 0x20DF80, s. render_int.h) statt PC-Werten
     * (1/2/4) fuer die D3D11-Operationen. Das Spiel nutzt 0xF3 (alles), 0xF0
     * (nur Farbe: alt = nichts) und 0x3 (Z+Stencil: alt = Farbe+Z) - W101_c1
     * CLRDIAG. Die Textebene (rq_text_on_clear) erfaehrt ueber sb_clear_eff,
     * ob ihr D3D11-Inhalt geloescht wird (W177: sonst fehlte der Hilfetext). */
    if (g_cfg.clear_xbflags) {
        unsigned ch = flags & XBX_CLEAR_TARGET;
        if (ch && ch != XBX_CLEAR_TARGET) { /* Teilmaske (einzelne Farbkanaele): D3D11-Clear kann das nicht */
            static unsigned npart;
            if (npart++ < 4u) { HLOG_W("CLEAR Teilmaske flags=0x%X (nur einige Farbkanaele) -> ganzes Ziel", flags); }
        }
        flags = sb_clear_eff(flags);
    }
    if (flags & XB_CLEAR_TARGET) {
        sb_ctx_enter(); /* A6 ctx_lock */
        if (g_ip_recording) { WD_CALL("rec_clear", NULL, sb_interp_rec_clear(rtt_cur_rtv(), c, NULL, 0, 0.0f, 0)); } /* FPS-INTERP */
        { ID3D11RenderTargetView *wrtv; WD_CALL("rtt_cur_rtv", NULL, wrtv = rtt_cur_rtv()); /* DIAG(PERF-WARM,W139) */
          WD_CALL("clear_rtv", NULL, aa_clear_rtv(g_ctx, wrtv, c)); } /* W592: auch der MSAA-Zwilling */
        /* ASPECT (W18): Balken sofort nach Spiel-Clear (2D); 3D-Draws der
         * Mission uebermalen sie danach korrekt (Hor+). */
        if (g_cfg.aspect_mode && !rtt_active()) {
            sb_aspect_bars();
        }
        if (g_cfg.sbar_probe[0] && m3d_on) { sbar_probe_after(-1, 0); } /* DIAG(W98): Clear */
        sb_ctx_leave();
    }
    if (flags & XB_CLEAR_ZBUFFER) {
        ds |= D3D11_CLEAR_DEPTH;
    }
    if (flags & XB_CLEAR_STENCIL) {
        ds |= D3D11_CLEAR_STENCIL;
    }
    if (ds) {
        sb_ctx_enter(); /* A6 ctx_lock */
        if (g_ip_recording) { WD_CALL("rec_clear_ds", NULL, sb_interp_rec_clear(NULL, NULL, rtt_cur_dsv(), ds, z, stencil)); } /* FPS-INTERP */
        WD_CALL("clear_dsv", NULL, aa_clear_dsv(g_ctx, rtt_cur_dsv(), ds, z, /* W592: auch die MSAA-Tiefe */
                                                  (unsigned char)stencil)); /* DIAG(PERF-WARM,W139) */
        sb_ctx_leave();
    }
}

void sb_render_set_viewport(const sb_viewport *vp)
{
    if (!vp) {
        return;
    }
    /* M2c: Absurde Viewports (INT_MAX: Laden/Deaktiviert) ignorieren. */
    if (vp->w == 0 || vp->h == 0 || vp->w > 8192 || vp->h > 8192) {
        static unsigned nig;
        if (nig < 4) {
            nig++;
            HLOG_I("render: Viewport %ux%u ignoriert (letzter gueltig)",
                   vp->w, vp->h);
        }
        return;
    }
    if (memcmp(vp, &g_vp_game, sizeof g_vp_game) != 0) {
        g_vp_game = *vp;
        sb_update_rig();
    }
}

void sb_render_set_view(const float *m16)
{
    if (m16) {
        if (memcmp(m16, g_view.m, sizeof g_view.m) != 0) {
            memcpy(g_view.m, m16, sizeof g_view.m);
            sb_update_rig(); /* CAMFIX (retry1): View pro Frame neu! */
        }
    }
}

void sb_render_set_proj(const float *m16)
{
    if (!m16) {
        return;
    }
    if (memcmp(m16, g_proj_game.m, sizeof g_proj_game.m) != 0) {
        memcpy(g_proj_game.m, m16, sizeof g_proj_game.m);
        sb_update_rig();
    }
}

void sb_render_set_world(int idx, const float *m16)
{
    if (m16 && idx >= 0 && idx < 4) {
        memcpy(g_world[idx].m, m16, sizeof g_world[idx].m);
    }
}

static void sb_render_screenshot(unsigned frame);
extern unsigned g_present_no; /* weiter unten definiert */

unsigned g_present_no; /* DIAG: letztes Present (global f. TEX-Throttle) */
int g_fix_blend; /* W2B-FIX: scoped Blend-Off aktiv (Save/Restore) */

/* DIAG(POPIN,W91): pf_ring=N - jedes praesentierte Bild (Spiel-Present und
 * Interp-Takt) per CopyResource in einen GPU-Ring (kein CPU-Stall, der
 * Echtzeit-Takt bleibt ungestoert); nach N Bildern alle auf einmal als
 * shots/pf<s>_<iiii>_<art>.(jpg|bmp) schreiben + Zeile PF je Bild (Zeit,
 * Art g = Spiel-Present, x = Interp exakt, i = Interp-Zwischenbild t,
 * Spiel-Frame der Quelle). Start pf_from Spiel-Frames nach Missionsbeginn. */
#define PFR_MAX 4000 /* W553 DIAG: lange Folgen bei kleiner Aufloesung */
static ID3D11Texture2D *pf_tex[PFR_MAX];
static struct { unsigned f, src; float t; char kind; double ms; } pf_meta[PFR_MAX];
static unsigned pf_n, pf_seq, pf_next, pf_m0;
static int pf_on;
static LONGLONG pf_q0;
static float pf_note_t = -1.0f; /* vom Interp-Takt vor present_raw gesetzt */
static unsigned pf_note_src;
static void sb_render_screenshot_ex(unsigned frame, const char *name, ID3D11Resource *src);

int sb_pf_active(void)
{
    return pf_on;
}

unsigned sb_pf_m0(void) /* DIAG(W251 INTERP-GROUND) */
{
    return pf_m0;
}

void sb_pf_note(float t, unsigned src_frame)
{
    pf_note_t = t;
    pf_note_src = src_frame;
}

/* Spiel-Present (Render-Thread): Missionsbeginn merken, Folge scharf schalten. */
static void pf_present_tick(unsigned n)
{
    if (g_cfg.pf_ring <= 0 || pf_on) { return; }
    if (!pf_m0) {
        if (g_cfg.pf_mode < 0) { /* DIAG(W553 GROUND-FLICKER): pf_mode=-1 = ab Spiel-Present pf_from, jede Szene (LoC-Titel-Demo) */
            pf_m0 = 1u;
            pf_next = (unsigned)(g_cfg.pf_from > 0 ? g_cfg.pf_from : 0);
            HLOG_I("PF: Anker absolut (pf_mode=-1), Bildfolge ab f=%u (%d Bilder)", pf_next, g_cfg.pf_ring);
        } else if (g_cfg.pf_mode > 0) { /* W215: pf_mode=2 = Titel-Demo/Replay (Ladezaehler-Wert gezielt) */
            unsigned sc = 0, ml = 0, md = 0;
            __try {
                sc = *(volatile unsigned *)(uintptr_t)M3D_SCENE_ADDR;
                ml = *(volatile unsigned *)(uintptr_t)M3D_MLOOP_ADDR;
                md = *(volatile unsigned *)(uintptr_t)SBA(0x2EEA34u); /* Ladezaehler (W225/W232) */
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
            if (sc != 0x2Cu || ml != 1u || md != (unsigned)g_cfg.pf_mode) { return; }
        } else if (g_sba_loc) { /* W340 LOC-FRAMES: LoC-Missionsbild (Lockstep aktiv + Render-Auftrag, W323) */
            if (!loc_render_interp_mission()) { return; }
        } else if (!sb_in_mission()) { return; } /* W232: Spielermission ohne Titel-Demo (statt Ladezaehler == 4) */
        if (g_cfg.pf_mode >= 0) {
            pf_m0 = n;
            pf_next = n + (unsigned)(g_cfg.pf_from > 0 ? g_cfg.pf_from : 0);
            HLOG_I("PF: Missionsbeginn f=%u, Bildfolge ab f=%u (%d Bilder)", n, pf_next, g_cfg.pf_ring);
        }
    }
    if (pf_seq >= (unsigned)(g_cfg.pf_max > 0 ? g_cfg.pf_max : 1) || n < pf_next) { return; }
    pf_on = 1;
    pf_n = 0;
    pf_seq++;
    pf_q0 = 0;
}

/* Vor jedem Present: Swapchain-BB (bzw. Spiel-BB) in den Ring kopieren. */
static void pf_capture(char kind)
{
    ID3D11Resource *res = NULL;
    unsigned cap = (unsigned)g_cfg.pf_ring;
    LARGE_INTEGER q;
    if (!pf_on) { return; }
    if (cap > PFR_MAX) { cap = PFR_MAX; }
    if (g_swap_res) { res = g_swap_res; ID3D11Resource_AddRef(res); }
    else { ID3D11RenderTargetView_GetResource(g_rtv, &res); }
    if (!res) { return; }
    if (!pf_tex[pf_n]) {
        D3D11_TEXTURE2D_DESC dd;
        ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &dd);
        dd.BindFlags = 0;
        dd.CPUAccessFlags = 0;
        dd.MiscFlags = 0;
        dd.Usage = D3D11_USAGE_DEFAULT;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &pf_tex[pf_n]))) {
            HLOG_W("PF: Ring-Textur %u fehlgeschlagen -> Folge endet", pf_n);
            pf_tex[pf_n] = NULL;
            ID3D11Resource_Release(res);
            cap = pf_n;
            goto dump;
        }
    }
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)pf_tex[pf_n], res);
    ID3D11Resource_Release(res);
    QueryPerformanceCounter(&q);
    if (!pf_q0) { pf_q0 = q.QuadPart; }
    {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        pf_meta[pf_n].ms = (double)(q.QuadPart - pf_q0) * 1000.0 / (double)f.QuadPart;
    }
    pf_meta[pf_n].kind = kind;
    pf_meta[pf_n].f = g_present_no;
    pf_meta[pf_n].t = (kind == 'g') ? 1.0f : pf_note_t;
    pf_meta[pf_n].src = (kind == 'g') ? g_present_no : pf_note_src;
    pf_n++;
    pf_note_t = -1.0f;
    if (pf_n < cap) { return; }
dump:
    {
        unsigned i;
        HLOG_I("PF: Folge %u fertig (%u Bilder), schreibe", pf_seq, pf_n);
        for (i = 0; i < pf_n; i++) {
            char nm[64];
            char k = pf_meta[i].kind;
            if (k == 'i') {
                _snprintf_s(nm, sizeof nm, _TRUNCATE, "pf%u_%04u_i%03u", pf_seq, i,
                            (unsigned)(pf_meta[i].t * 1000.0f + 0.5f));
            } else {
                _snprintf_s(nm, sizeof nm, _TRUNCATE, "pf%u_%04u_%c", pf_seq, i, k);
            }
            sb_render_screenshot_ex(pf_meta[i].f, nm, (ID3D11Resource *)pf_tex[i]);
            if (g_cfg.edge_ab && k == 'g') { sb_edge_ab_shots(nm, (ID3D11Resource *)pf_tex[i]); } /* DIAG(EDGE-MODE,W107) */
            HLOG_I("PF s=%u i=%u ms=%.2f art=%c t=%.3f f=%u src=%u", pf_seq, i, pf_meta[i].ms, k,
                   (double)pf_meta[i].t, pf_meta[i].f, pf_meta[i].src);
        }
        for (i = 0; i < PFR_MAX; i++) {
            if (pf_tex[i]) { ID3D11Texture2D_Release(pf_tex[i]); pf_tex[i] = NULL; }
        }
        pf_on = 0;
        pf_n = 0;
        pf_next = g_present_no + (unsigned)(g_cfg.pf_every > 0 ? g_cfg.pf_every : 0x7FFFFFFF);
    }
}

void sb_render_snap_tick(void); /* W357 */
static void sb_render_present_body(unsigned flags);
/* W463 RCORE: Ziele der Nachbearbeitungskette (render_post.c) je Present-Weg, unter ctx_lock. */
static int post_game_get(sb_post_tgt_t *t)
{
    t->rtv = g_rtv;
    ID3D11RenderTargetView_GetResource(g_rtv, &t->res);
    return t->res != NULL;
}
static void post_game_put(sb_post_tgt_t *t)
{
    if (t->res) { ID3D11Resource_Release(t->res); t->res = NULL; }
}
static int post_swap_get(sb_post_tgt_t *t)
{
    if (!g_swap_rtv &&
        FAILED(ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv))) {
        g_swap_rtv = NULL;
    }
    t->rtv = g_swap_rtv;
    t->res = g_swap_res;
    return 1;
}

/* W559 SHOT-POSTFX: Bild src (Backbuffer-Groesse) mit derselben Nachbearbeitungskette wie das gezeigte Bild
 * (Leuchten, Licht, Farbe, FXAA, Panini, Raender ...; ohne Wasserzeichen, Einblendungen, Menues) in eine eigene
 * Textur. Das gezeigte Bild bleibt unberuehrt; Passes mit Zeitzustand lesen ihn nur (g_post_capture). Unter
 * ctx_lock, nur fuer Aufnahmen. NULL = kein Pass aktiv bzw. nicht anlegbar (Aufrufer nimmt src). */
static ID3D11Texture2D *g_pc_tex;
static ID3D11RenderTargetView *g_pc_rtv;
static int post_cap_get(sb_post_tgt_t *t)
{
    t->rtv = g_pc_rtv;
    t->res = (ID3D11Resource *)g_pc_tex;
    return g_pc_rtv != NULL;
}
ID3D11Resource *sb_render_post_copy(ID3D11Resource *src)
{
    D3D11_TEXTURE2D_DESC sd, cd;
    if (!src || !g_dev || !g_ctx || !sb_post_any_on()) { return NULL; }
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)src, &sd);
    if (g_pc_tex) {
        ID3D11Texture2D_GetDesc(g_pc_tex, &cd);
        if (cd.Width != sd.Width || cd.Height != sd.Height || cd.Format != sd.Format) {
            if (g_pc_rtv) { ID3D11RenderTargetView_Release(g_pc_rtv); g_pc_rtv = NULL; }
            ID3D11Texture2D_Release(g_pc_tex);
            g_pc_tex = NULL;
        }
    }
    if (!g_pc_tex) {
        cd = sd;
        cd.MipLevels = 1;
        cd.ArraySize = 1;
        cd.SampleDesc.Count = 1;
        cd.SampleDesc.Quality = 0;
        cd.Usage = D3D11_USAGE_DEFAULT;
        cd.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        cd.CPUAccessFlags = 0;
        cd.MiscFlags = 0;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &cd, NULL, &g_pc_tex))) { g_pc_tex = NULL; }
        if (g_pc_tex && FAILED(ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)g_pc_tex, NULL, &g_pc_rtv))) {
            ID3D11Texture2D_Release(g_pc_tex);
            g_pc_tex = NULL;
            g_pc_rtv = NULL;
        }
        if (!g_pc_tex) {
            HLOG_W("SHOT: Kopie fuer die Nachbearbeitung %ux%u fmt=%d nicht anlegbar - Aufnahme ohne Effekte", sd.Width,
                   sd.Height, (int)sd.Format);
            return NULL;
        }
    }
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)g_pc_tex, src);
    g_post_capture = 1;
    sb_post_chain(SB_POST_SITE_SWAP, 1, 0, post_cap_get, NULL);
    g_post_capture = 0;
    return (ID3D11Resource *)g_pc_tex;
}

void sb_render_present(unsigned flags)
{
    int z0 = g_ph_zone; /* DIAG(PERF-TICK,W168) */
    g_ph_zone = 2;
    sb_render_present_body(flags);
    g_ph_zone = z0;
    sb_pause_point(); /* W188 GAME-MENU: bei Pause-Wunsch steht der Spiel-Thread hier (sonst sofort zurueck) */
    sb_interp_rec1_arm(); /* ISSUE-PHOTO: Foto-Wunsch ohne FPS-INTERP -> naechster Tick zeichnet auf (sonst sofort zurueck) */
}
static void sb_render_present_body(unsigned flags)
{
    MSG msg;
    HRESULT hr;
    int interval;
    static unsigned n_present;
    (void)flags;
    if (!g_dev) {
        return;
    }
    n_present++;
    g_present_no = n_present;
    if (n_present <= SB_MS_MENU_FRAMES + 1u) { sb_ms_frame(); } /* W713: Meilensteine frame / menu */
    { extern void loc_lampdiag_frame(unsigned); loc_lampdiag_frame(n_present); } /* DIAG(W405) loc_lampdiag */
    { extern void loc_raindiag_frame(unsigned); loc_raindiag_frame(n_present); } /* DIAG(W642) loc_raindiag */
    if (g_cfg.test_render_slow_ms > 0 && g_sba_loc && krnl_main_thread() &&
        GetCurrentThreadId() != GetThreadId((HANDLE)krnl_main_thread())) {
        /* TEST(W391) test_render_slow_ms: kuenstlich langsamer Renderer - Render-Thread des Spiels (LoC-Mission) rechnet je
         * Spielbild N ms (Messung Tick-Jitter/Senden bei langsamem Rendern). Standard 0. */
        LARGE_INTEGER f, a, b;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&a);
        do { YieldProcessor(); QueryPerformanceCounter(&b); } while ((b.QuadPart - a.QuadPart) * 1000 < (LONGLONG)g_cfg.test_render_slow_ms * f.QuadPart);
    }
    if (g_aa_on) { sb_ctx_enter(); aa_flush(g_ctx, 2); sb_ctx_leave(); } /* W592 EDGE-AA: MSAA-Zwilling vor allem Lesen (Aufzeichnung, Nachbearbeitung, Present) aufloesen; mit Zwischenbildern Samples angleichen (aa_bbsync) */
    aa_frame(); /* W592: Aufraeumen, DIAG */
    rq_ps_prewarm_tick(); /* W631 ESC-PRESET-FREEZE (Menue ohne Pause, Original-Taste) */
    sb_phud_tick_begin(g_im_frame_draws); /* W122 PERF-HUD: Taste/Tick (aus: nur Tests) */
    sb_rt_dyn_apply(); /* W146 rt_scale_dyn: gewuenschten RT-Faktor am Swap-Anfang umsetzen */
    if (g_cfg.present_decouple > 0 && g_swap_res) { sb_pd_start(); } /* W138 PERF-FIX: Present-Takt-Thread (startet einmal, prueft selbst Echtzeit) */
    if (g_swap_res) { sb_interp_prealloc(); } /* W139 PERF-WARM warm_vbpre: Tick-Puffer beim Start anlegen (einmal) */
    if (g_cfg.overlay) { /* W118 REM-OVERLAY: Tasten/Werte; W138: Takt-Thread zeichnet das Overlay mit -> unter ctx_lock */
        int pdl = sb_pd_on();
        if (pdl) { sb_ctx_enter(); }
        sb_ovl_present_begin(n_present);
        if (pdl) { sb_ctx_leave(); }
        sb_render_snap_tick(); /* W357 LOC-PAUSE-NET: Bild ohne Pause (nur bei Wunsch, sonst sofort zurueck) */
        sb_ggif_tick(0); /* W756 GRAIN-GIF: Korn-GIF (nur bei Wunsch, sonst sofort zurueck) */
    }
    if (g_cfg.shading) { extern void xdk_visq_live(void); xdk_visq_live(); } /* FIX(SHADE-FX,W121): Shading per ESC-Menue */
    if (g_cfg.sb_allied_squads && !g_sba_loc) { extern void sb_ally_live(void); sb_ally_live(); } /* W424: im ESC-Menue eingeschaltet */
    sb_shfx_shading_watch(); /* FIX(SHADE-FX,W121): Bloom-Akkumulatoren beim Pfadwechsel leeren */
    if (g_cfg.pf_ring > 0) { pf_present_tick(n_present); } /* DIAG(POPIN,W91) */
    if (g_cfg.bh_diag > 0) { shfx_bh_diag(n_present); } /* DIAG(W625 #169) */
    if (g_cfg.tex_dump || g_cfg.remaster) { sb_rem_present(n_present); } /* W103 REM-FRAME */
    if (g_sba_loc) { loc_render_frame(n_present); } /* W285 LOC-RENDER (vor dem Zensus-Tick) */
    if (g_cfg.m3d_census > 0) { m3d_present_tick(n_present); }
    if (g_cfg.rq_diag) { rq_census_present(n_present); } /* DIAG(RENDER-QA,W77) */
    if (g_cfg.rq_perf) { rq_perf_present(n_present); } /* DIAG(SHADE-PERF,W80) */
    if (g_sba_loc) { sb_rtt_shadow_stat(n_present); } /* DIAG(W542 ISSUE-133): Zeile LOCSHADOW stat (nur Zaehler) */
    if (g_cfg.im_fast == 2) { im_fast_check_present(n_present); } /* DIAG(IM-PERF,W99) */
    if (g_cfg.fx_diag) { sb_ctx_enter(); fx_present(); sb_ctx_leave(); } /* DIAG(FX-ORIG,W90) */
    if (g_cfg.p2z_diag) { sb_ctx_enter(); p2z_present(); sb_ctx_leave(); } /* DIAG(P2-ZTEST,W313) */
    if (g_cfg.line_diag) { sb_ctx_enter(); lined_present(); sb_ctx_leave(); } /* DIAG(ISSUE-EMP,W352) */
    if (g_cfg.mfx_diag || g_cfg.mfx_shots) { mfx_present(); } /* DIAG(MONITOR-FX,W105) */
    if (g_cfg.shot_mission || g_cfg.shfx_diag || g_cfg.shfx_ab) { sb_shfx_present(n_present); } /* DIAG(SHADE-FX,W121) */
    if (g_cfg.fxr_diag) { fxr_present(n_present); } /* DIAG(REM-FX,W133) */
    rq_text_flush(); /* FIX(DLGTEXT,W77) */
    if (g_cfg.drawdrop_diag && ((n_present % 1000u) == 0 || m3d_on)) { dd_sum(n_present); } /* DIAG(COCKPIT,W60) */
    rtt_present_restore(); /* RTT: nie mit Offscreen-RT presenten/screenshottieren */
    /* A6 CTXTHREAD: Render-Thread = Thread des ersten Presents. */
    InterlockedCompareExchange((LONG *)&g_render_tid,
                               (LONG)GetCurrentThreadId(), 0);
    g_im_frame_draws = 0; /* DRAWSTORM */
    /* ASPECT (W18): Frames ohne 3D-Draws bekommen schwarze Balken (der
     * Film loescht das Target nie!); Missions-Frames mit 3D (Hor+)
     * bleiben Vollbild. */
    if (g_cfg.aspect_mode) {
        static unsigned last_3d;
        unsigned cur3d = g_im_3d;
        int had3d = (cur3d != last_3d);
        last_3d = cur3d;
        side_bars_track(had3d); /* W508 CHATBAR */
        if (!had3d) {
            sb_ctx_enter();
            sb_aspect_bars();
            sb_ctx_leave();
        }
    }
    if (!g_swap_res) { sb_interp_rec1_end(); } /* ISSUE-PHOTO: Bedarfs-Aufzeichnung sichern (vor Nachbearbeitung/Overlay; sonst sofort zurueck) */
    /* W107 EDGE-MODE: Bildraender ausserhalb der 4:3-Box (vor dem
     * Screenshot). Mit FPS-INTERP (g_swap_res) erst nach der Kopie in den
     * Swapchain-BB (sb_render_blit) - Aufzeichnung/Verify bleiben unmaskiert. */
    /* W121 SHADE-FX: Cockpit-Licht-Optionen (Standard aus) vor der Randmaske;
     * mit FPS-INTERP in sb_render_blit (nach Aufzeichnung/Verify). */
    /* W463 RCORE: Kette shfx -> fxr -> panini -> vapor -> edge aus der Pass-Tabelle (render_post.c). */
    if (g_cfg.shfx_var[0] && !g_swap_res) { /* TEST(W465): Bild vor der Nachbearbeitung fuer Varianten-Testbilder */
        sb_post_tgt_t vt = { NULL, NULL };
        sb_ctx_enter();
        if (post_game_get(&vt)) { sb_shfx_var_pre(vt.res); }
        post_game_put(&vt);
        sb_ctx_leave();
    }
    sb_post_chain(SB_POST_SITE_GAME, !g_swap_res, 0, post_game_get, post_game_put);
    if (sb_phud_visible()) { sb_phud_layout_pre(); } /* W467: F2/F3 zuerst im Belegungsplan (zeichnen als letzte) */
    if (sb_wm_on() && !g_swap_res) { /* W219 WATERMARK: vor dem Clip-Abgriff (im Clip sichtbar), Bereich gesichert */
        sb_ctx_enter(); sb_wm_draw(g_rtv, 1); sb_ctx_leave();
    }
    if (sb_clip_active() && !g_swap_res) {
        sb_ctx_enter(); sb_clip_frame(g_rtv); sb_ctx_leave();
    }
    if (sb_vexp_rec() && !g_swap_res) { /* W255 VIDEO-EXPORT: gezeigtes Bild (wie Clip, vor ESC/F2) */
        sb_ctx_enter(); sb_vexp_frame(g_rtv); sb_ctx_leave();
    }
    if (ctl_visible() && !g_swap_res) { /* W789 CTRL-LIGHT: Controller-Lampe unten mittig, nach Clip/Video/F11-Bild (nie darin), vor Chat/Benachrichtigungen (weichen ihr aus), gesichert */
        sb_ctx_enter(); ctl_draw(g_rtv, 1); sb_ctx_leave();
    }
    if (loc_chat_visible() && !g_swap_res) { /* W437 LOC-CHAT: nach Clip/Video/F11-Bild (nie darin), Bereich gesichert */
        sb_ctx_enter(); loc_chat_draw(g_rtv, 1); sb_ctx_leave();
    }
    if (loc_lobbylist_visible() && !g_swap_res) { /* W443 LOC-LOBBY-LIST: wie der Chat, Bereich gesichert */
        sb_ctx_enter(); loc_lobbylist_draw(g_rtv, 1); sb_ctx_leave();
    }
    if (loc_netpanel_visible() && !g_swap_res) { /* W447 LOC-NET-AUTO: Netz-Panel der Lobby, wie der Chat */
        sb_ctx_enter(); loc_netpanel_draw(g_rtv, 1); sb_ctx_leave();
    }
    if (loc_rpc_visible() && !g_swap_res) { /* W457 LOC-REPLAY-CTRL: Bedienhilfe im Replay, wie das Netz-Panel */
        sb_ctx_enter(); loc_rpc_draw(g_rtv, 1); sb_ctx_leave();
    }
    if (loc_lobbywidget_visible() && !g_swap_res) { /* W460 LOC-LOBBY-WIDGET: wie das Lobby-Infopanel */
        sb_ctx_enter(); loc_lobbywidget_draw(g_rtv, 1); sb_ctx_leave();
    }
    if (notify_visible() && !g_swap_res) { /* W787 NOTIFY: Benachrichtigungen beider Spiele als letztes vor ESC/F2 (weichen allen Anmeldungen aus), gesichert; ersetzt W278-Hinweis und W726-Netz-Hinweis */
        sb_ctx_enter(); notify_draw(g_rtv, 1); sb_ctx_leave();
    }
    /* W118 REM-OVERLAY: offenes Overlay auf den Spiel-BB (Bereich gesichert,
     * nach dem Present zurueck); mit FPS-INTERP in sb_render_blit. */
    if (g_cfg.overlay && (sb_ovl_open() || sb_clip_active()) && !g_swap_res) {
        sb_ctx_enter();
        sb_ovl_draw(g_rtv, 1);
        sb_ctx_leave();
    }
    if (sb_phud_visible() && !g_swap_res) { /* W122 PERF-HUD: wie das Overlay (Bereich gesichert) */
        sb_ctx_enter();
        sb_phud_draw(g_rtv, 1);
        sb_ctx_leave();
    }
    /* Screenshot VOR Present (Backbuffer enthaelt das fertige Bild). */
    sb_ctx_enter(); /* A6 ctx_lock (Screenshot liest per Context zurueck) */
    if (g_cfg.fxr_ab) { fxr_shot_tick(n_present); } /* DIAG(REM-FX,W133): Bildpaare an Explosionen */
    if (g_cfg.cockpit_persp_shots[0]) { sb_cp_present(n_present); } /* DIAG(UW-PERSP,W191) */
    if (g_cfg.overlay_test[0] && !g_swap_res) { /* TEST(W118): Overlay-Bild */
        char onm[48];
        if (sb_ovl_shot_due(onm, sizeof onm)) { sb_render_shot_name(onm, NULL); }
    }
    if (g_cfg.loc_chat_test[0] && !g_swap_res) { /* TEST(W437): Chat-Bild */
        char cnm[48];
        if (loc_chat_shot_due(cnm, sizeof cnm)) { sb_render_shot_name(cnm, NULL); }
    }
    if (g_cfg.loc_lobby_list_test && !g_swap_res) { /* TEST(W443): Suchliste mit Anzeige */
        char lnm[48];
        if (loc_lobbylist_shot_due(lnm, sizeof lnm)) { sb_render_shot_name(lnm, NULL); }
    }
    if (g_cfg.loc_net_panel_test && !g_swap_res) { /* TEST(W447): Netz-Panel */
        char pnm[48];
        if (loc_netpanel_shot_due(pnm, sizeof pnm)) { sb_render_shot_name(pnm, NULL); }
    }
    if ((g_cfg.notify_test || g_cfg.loc_net_warn_test) && !g_swap_res) { /* TEST(W787, W726): Benachrichtigungen */
        char wnm2[48];
        if (notify_shot_due(wnm2, sizeof wnm2)) { sb_render_shot_name(wnm2, NULL); }
    }
    if (g_cfg.ctrl_light_test && !g_swap_res) { /* TEST(W789): Controller-Lampe */
        char cln[48];
        if (ctl_shot_due(cln, sizeof cln)) { sb_render_shot_name(cln, NULL); }
    }
    if (g_cfg.loc_net_pilots_test && !g_swap_res) { /* TEST(W788): F3-Panel mit Pilotentabelle */
        char pnm2[48];
        if (sb_nhud_shot_due(pnm2, sizeof pnm2)) { sb_render_shot_name(pnm2, NULL); }
    }
    if (g_cfg.loc_replay_ctrl_test && !g_swap_res) { /* TEST(W457): Replay-Viewer */
        char rnm[48];
        if (loc_rpc_shot_due(rnm, sizeof rnm)) { sb_render_shot_name(rnm, NULL); }
    }
    if ((g_cfg.loc_lobby_widget_test || g_cfg.loc_menu_overview_test) && !g_swap_res) { /* TEST(W460, W541): Lobby-Widget/Uebersicht */
        char wnm[48];
        if (loc_lobbywidget_shot_due(wnm, sizeof wnm)) { sb_render_shot_name(wnm, NULL); }
    }
    if (g_cfg.demo_shot_step > 0 && !g_sba_loc && !g_swap_res) { /* DIAG(SB-SUN-WHITEOUT,W511): Bilder relativ zum Demo-/Replay-Beginn */
        extern int sb_state_mission_or_demo(void);
        static unsigned ds_k, ds_start;
        static int ds_in;
        int in = sb_state_mission_or_demo();
        if (in && !ds_in) { ds_k++; ds_start = n_present; }
        ds_in = in;
        if (in) {
            unsigned off = n_present - ds_start;
            if (off >= (unsigned)g_cfg.demo_shot_from && off <= (unsigned)g_cfg.demo_shot_to &&
                (off - (unsigned)g_cfg.demo_shot_from) % (unsigned)g_cfg.demo_shot_step == 0u) {
                char dnm[40];
                float gl = 0.0f, g2 = 0.0f, c0 = 0.0f;
                __try {
                    gl = *(volatile float *)(uintptr_t)SBA(0x356D58u); g2 = *(volatile float *)(uintptr_t)SBA(0x351684u);
                    c0 = *(volatile float *)(uintptr_t)SBA(0x358250u);
                } __except (EXCEPTION_EXECUTE_HANDLER) {}
                _snprintf_s(dnm, sizeof dnm, _TRUNCATE, "demo%u_%05u", ds_k, off);
                HLOG_I("DEMOSHOT %s f=%u glare=%.4f glare2=%.4f c0=%.4f", dnm, n_present, gl, g2, c0);
                sb_render_shot_name(dnm, NULL);
            }
        }
    }
    if (g_cfg.screenshot_frame > 0 &&
        n_present >= (unsigned)g_cfg.screenshot_frame) {
        if (g_cfg.screenshot_every > 0) {
            if ((n_present - (unsigned)g_cfg.screenshot_frame) %
                    (unsigned)g_cfg.screenshot_every == 0 &&
                n_present <= (unsigned)g_cfg.screenshot_frame +
                    (unsigned)g_cfg.screenshot_max * (unsigned)g_cfg.screenshot_every) {
                sb_render_screenshot(n_present);
                if (g_cfg.shfx_var[0] && !g_swap_res) { /* TEST(W465) shfx_var: Varianten (Demo/Replay) */
                    sb_post_tgt_t vt = { NULL, NULL };
                    char vnm[40];
                    _snprintf_s(vnm, sizeof vnm, _TRUNCATE, "shot_%06u", n_present);
                    if (post_game_get(&vt)) { sb_shfx_var_shots(vt.rtv, vt.res, vnm); }
                    post_game_put(&vt);
                }
            } else if (g_cfg.sbfx_ab && fxr_sbab_phase(n_present) >= 0) { /* TEST(W589) Option-Reihe +0..+10 */
                sb_render_screenshot(n_present);
            } else if (g_cfg.aa_ab && aa_ab_slot(n_present) > 0) { /* TEST(W592) aa_ab: Vergleichsbilder N+1.. */
                sb_render_screenshot(n_present);
            } else if (((g_cfg.shade_ab && g_cfg.shading) || g_cfg.mfx_ab || g_cfg.shfx_ab || g_cfg.shadow_ab || g_cfg.psconst_ab) && /* W127 shadow_ab, ISSUE-LIGHT psconst_ab */ /* DIAG(RENDER-QA3,W100 / MONITOR-FX,W105 / SHADE-FX,W121): Partnerbild */
                       ((n_present - (unsigned)g_cfg.screenshot_frame) % (unsigned)g_cfg.screenshot_every == 1u ||
                        ((g_cfg.shfx_ab == 5 || g_cfg.shfx_ab == 8) && (n_present - (unsigned)g_cfg.screenshot_frame) % (unsigned)g_cfg.screenshot_every == 2u) || /* W580 SB-Tripel +2 */
                        (g_cfg.shfx_ab == 9 && (n_present - (unsigned)g_cfg.screenshot_frame) % (unsigned)g_cfg.screenshot_every == 4u) || /* TEST(W615) Modern +4 */
                        (g_cfg.shfx_ab == 7 && (n_present - (unsigned)g_cfg.screenshot_frame) % (unsigned)g_cfg.screenshot_every - 2u < 2u)) && /* W131 Preset-Tripel: +2; TEST(W471) Quartett +2/+3 */
                       n_present <= (unsigned)g_cfg.screenshot_frame + 1u +
                           (unsigned)g_cfg.screenshot_max * (unsigned)g_cfg.screenshot_every) {
                sb_render_screenshot(n_present);
            }
        } else if ((n_present - (unsigned)g_cfg.screenshot_frame) %
                       500 == 0 &&
                   n_present <=
                       (unsigned)g_cfg.screenshot_frame + 1000) {
            sb_render_screenshot(n_present);
        }
    }
    if (g_shot_census) { g_shot_census = 0; sb_render_screenshot(n_present); }
    sb_view_present(n_present); /* W595 VIEW-DIST: Sichtweite/Nebel/Sonne (Standard: keine Zugriffe) */
    if (g_cfg.stage_ab[0]) { sb_stage_ab_present(n_present); } /* TEST(W579) SB-ATMOS: Stage-Varianten im selben Lauf */
    if (g_cfg.loc_shot_tick_every > 0 && g_sba_loc && *(volatile unsigned *)(uintptr_t)0x306830u != 0u) {
        /* TEST(W391) loc_shot_tick_every=N: Bild der LoC-Mission je N Spielticks ([0x3070F4], Lockstep aktiv) ->
         * shots/loct_<Tick>.jpg (Vergleich vorher/nachher bei gleichem Spielstand). */
        static unsigned last_t = 0xFFFFFFFFu, nsh;
        unsigned t = *(volatile unsigned *)(uintptr_t)0x3070F4u;
        if (t != last_t && t > 0u && t >= (unsigned)g_cfg.loc_shot_tick_from && /* W448 TEST: ab Tick */
            t % (unsigned)g_cfg.loc_shot_tick_every == 0u && nsh < 64u) {
            char nm[40];
            _snprintf_s(nm, sizeof nm, _TRUNCATE, "loct_%06u", t);
            sb_render_shot_name(nm, NULL);
            if (g_cfg.shfx_var[0] && !g_swap_res) { /* TEST(W465) shfx_var: Varianten desselben Bilds */
                sb_post_tgt_t vt = { NULL, NULL };
                if (post_game_get(&vt)) { sb_shfx_var_shots(vt.rtv, vt.res, nm); }
                post_game_put(&vt);
            }
            nsh++;
        }
        last_t = t;
    }
    if (g_cfg.bloom_diag) { bloom_diag_present(n_present); } /* DIAG(SHADE-BLOOM,W112) */
    if (g_cfg.d3d_debug || g_cfg.interp_shots_mrel > 0 || g_cfg.interp_shots_scene[0]) { sb_d3ddbg_present(n_present); } /* DIAG(AMD-ARTIFACTS,W302; W315 Szene) */
    sb_th_present(n_present); /* W315 Textur-Gesundheit: VRAM alle 1800 Presents */
    { extern void sb_lm_diag(unsigned); sb_lm_diag(n_present); } /* DIAG(W377) loc_menu_diag: Zeile LOCMENU */
    sb_tex_hud_tick(); /* FIX(HUDFREEZE,W345): Anzeige-Texturen beobachtet halten */
    sb_ctx_leave();
    /* M2c: alle 100 Presents (fps120_probe nutzt "IM draws="). */
    if ((n_present % 100) == 0) {
        HLOG_I("render: IM draws=%u vdata=%u prims=[1]%u [2]%u [3]%u [4]%u "
               "[5]%u [6]%u [7]%u [8]%u tris=%u rhw=%u 3d=%u sub=%u texd=%u notex=%u",
               g_im_draws, g_im_vdata, g_im_prim_hist[1], g_im_prim_hist[2],
               g_im_prim_hist[3], g_im_prim_hist[4], g_im_prim_hist[5],
               g_im_prim_hist[6], g_im_prim_hist[7], g_im_prim_hist[8],
               g_im_tris, g_im_rhw, g_im_3d, g_im_submits,
               g_im_texd, g_im_notex);
    }
    /* A6 CTXTHREAD: Stand des Fremd-Thread-Zaehlers (alle 1000 Presents). */
    if ((n_present % 1000) == 0) {
        HLOG_I("render: DIAG(CTXTHREAD) fremde Context-Eintritte=%ld (Render-T%04x)",
               (long)g_ctx_foreign_n, g_render_tid);
    }
    /* A6 ui_thread: nur der alte Pfad pumpt hier (sonst der UI-Thread). */
    while (!g_cfg.ui_thread && PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) {
            loc_net_bye(); /* W366 */
            hlog_close();
            ExitProcess(0);
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    interval = g_cfg.present_interval < 0 ? 0 : g_cfg.present_interval;
    if (interval > 4) {
        interval = 4;
    }
    /* A5: THREADPRIO-Block entfernt (W3_phA/B gleich; ersatzlos, da
     * thread_priorities=1 die Xbox-Prioritaeten sauber abbildet). */
    { /* OUTWRITE-MAP-AN: Mission-HUD braucht Out-Bytes (altes OUTWRITE
         * war aktiv bei 58061/67699!). Threshold 60k (Load-Schutz). */
        /* OUTWRITE-MAP: Buttons -> Out via Capstone-Mapping. */
        static const struct { unsigned short off; unsigned char is_or, bit; }
        outmap[39] = {
            {3,0,0}, {2,0,0}, {0,1,0x02}, {0,1,0x80},       /* bi0-3 */
            {0x2AD,0,0}, {0x2AB,0,0}, {0x2AA,0,0}, {0x158,0,0}, /* bi4-7 */
            {0x159,0,0}, {0x156,0,0}, {0x157,0,0}, {0,1,0x08}, /* bi8-11 */
            {0,1,0x04}, {0xFFFF,0,0}, {0x15B,0,0}, {0x2AC,0,0}, /* bi12-15 */
            {0x15D,0,0}, {0x15A,0,0}, {7,0,0}, {0x2B1,0,0}, /* bi16-19 */
            {0x154,1,0x20}, {0x2A8,1,0x40}, {0x2AF,0,0}, {0x2AE,0,0}, /* bi20-23 */
            {0x2A8,1,0x80}, {5,0,0}, {4,0,0}, {0,1,0x01}, /* bi24-27 */
            {0x154,1,0x01}, {0x154,1,0x02}, {0x154,1,0x04}, {0x154,1,0x08}, /* bi28-31 */
            {0x154,1,0x40}, {0x154,1,0x40}, {0x2A8,1,0x01}, {0x2A8,1,0x02}, /* bi32-35 */
            {0x2A8,1,0x04}, {0x2A8,1,0x08}, {0x2B0,0,0},   /* bi36-38 */
        };
        extern uint8_t g_last_sbc[24];
        __try {
            unsigned short b0 = *(unsigned short *)g_last_sbc;
            unsigned short b1 = *(unsigned short *)(g_last_sbc + 2);
            unsigned short b2 = *(unsigned short *)(g_last_sbc + 4);
            /* A8: per Schalter abschaltbar (outwrite=0: nur Mapper), Schwelle
             * per outwrite_frame (Default 80000 = bisher). */
            if (!g_cfg.outwrite ||
                g_present_no < (unsigned)g_cfg.outwrite_frame) { b0 = 0; b1 = 0; b2 = 0; }
            /* EJECT (bi3) raus: haengt Animation. */
            b0 &= (unsigned short)~(1u << 3);
            if (b0 | b1 | b2) {
                unsigned bw[3] = { b0, b1, b2 };
                int bi;
                /* Nur aktiver Port ([0x352274]): Out-Struct (0x2B0+) ist
                 * groesser als Stride (0x154), Ports ueberlappen! */
                unsigned po = *(volatile unsigned *)(uintptr_t)SBA(0x352274u) & 3u;
                {
                    unsigned outp = SBA(0x4AF480u) + po * 0x154u;
                    for (bi = 0; bi < 39; bi++) {
                        if ((bw[bi / 16] >> (bi % 16)) & 1u) {
                            unsigned off = outmap[bi].off;
                            if (off == 0xFFFFu) { continue; }
                            if (outmap[bi].is_or) {
                                *(unsigned char *)(uintptr_t)(outp + off)
                                    |= outmap[bi].bit;
                            } else {
                                *(unsigned char *)(uintptr_t)(outp + off) = 0xFF;
                            }
                        }
                    }
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    if (sb_interp_swap()) { /* FPS-INTERP (W69): Bilder zeigt der Interp-Takt */
        if (g_cfg.overlay) { sb_ovl_present_end(); } /* W118: Bildraten-Wechsel zwischen den Bildern */
        if (g_cfg.shfx_ab >= 4) { sb_shfx_present_end(n_present); } /* DIAG(SHADER-OPT2,W131) */
        if (g_cfg.sbfx_ab) { fxr_sbab_present_end(n_present); } /* TEST(W589) */
        sb_winmode_tick(n_present); /* W81: Moduswechsel/Resize zwischen den Bildern */
        if (g_phud_meas) { sb_phud_tick_end(); } /* W122 PERF-HUD */
        return;
    }
    /* W134 VR-PROTO: der VR-Thread (OpenXR) nutzt den Immediate-Context unter
     * ctx_lock -> Blit + Present des Spiel-Threads dann ebenfalls darunter
     * (sonst Treiber-Haenger in Present, Lauf W134_x1). vr_enable=0: unveraendert. */
    { int pdl = sb_pd_on(); /* W138 PERF-FIX: Takt-Thread wiederholt den Swapchain-BB -> Blit + Effekte + Present am Stueck */
    if (g_cfg.vr_enable || pdl) { sb_ctx_enter(); }
    if (g_swap_res) { sb_render_blit(NULL); } /* FPS-INTERP: Spiel-Bild zeigen */
    if (pf_on) { sb_ctx_enter(); pf_capture('g'); sb_ctx_leave(); } /* DIAG(POPIN,W91) */
    { long long q0 = (g_cfg.rq_perf || g_phud_meas) ? rq_qpc() : 0;
    if (g_phud_meas) { sb_ctx_enter(); sb_phud_present_pre(); sb_ctx_leave(); } /* W122 PERF-HUD: GPU-Zeit */
    if (g_cfg.gpu_burn > 0 && g_cfg.gpu_burn_menu > 0) { extern void sb_gpu_burn(void); sb_ctx_enter(); sb_gpu_burn(); sb_ctx_leave(); } /* DIAG(W377): langsame GPU auch in Menues */
    { UINT pfl = sb_flip_pre_present((UINT)interval); /* W468 swap_flip */
    long long gq0;
    sb_gpudiag_phase(SB_GPH_PRESENT); /* W707 */
    gq0 = rq_qpc();
    hr = IDXGISwapChain_Present(g_swap, (unsigned)interval, pfl);
    sb_gpudiag_present(gq0, rq_qpc()); }
    g_pd_last_q = rq_qpc(); /* W138 */
    sb_warm_note_game_present(g_pd_last_q); /* W139 warm_gpu: Ladephase erkennen */
    { extern void sb_lm_note_game_present(LONGLONG q, int locked); sb_lm_note_game_present(g_pd_last_q, g_cfg.vr_enable || pdl); } /* W377 LOC-MENU-FPS */
    if (g_cfg.vr_enable || pdl) { sb_ctx_leave(); }
    if (g_phud_meas) { sb_ctx_enter(); sb_phud_present_post(q0, 1); sb_ctx_leave(); } /* W122 PERF-HUD */
    if (g_cfg.rq_perf) { g_rqp_q[RQP_PRESENT] += rq_qpc() - q0; } } } /* DIAG(SHADE-PERF,W80); W138: Ende pdl-Block */
    if (devlost_test_hit()) { hr = DXGI_ERROR_DEVICE_REMOVED; } /* TEST(W516) gpu_lost_test */
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        sb_render_device_lost("present", (long)hr); /* W516 ISSUE-114: Grund + Bericht statt stummem Ende */
    }
    if (sb_phud_visible()) { /* W122 PERF-HUD: Spiel-BB-Bereich zurueck (vor dem Overlay: umgekehrte Reihenfolge) */
        sb_ctx_enter();
        sb_phud_restore();
        sb_ctx_leave();
    }
    if (g_cfg.overlay) { /* W118 REM-OVERLAY: Spiel-BB-Bereich zurueck, Bildraten-Wechsel */
        sb_ctx_enter();
        sb_ovl_restore();
        sb_ctx_leave();
        sb_ovl_present_end();
    }
    notify_restore(); /* W787: nach dem Lobby-Widget gesichert -> davor zurueck */
    loc_lobbywidget_restore(); /* W460: nach dem Replay-Viewer gesichert -> davor zurueck */
    loc_rpc_restore(); /* W457: nach dem Netz-Panel gesichert -> davor zurueck */
    loc_netpanel_restore(); /* W447: nach der Suchliste gesichert -> davor zurueck */
    loc_lobbylist_restore(); /* W443: nach dem Chat gesichert -> davor zurueck */
    loc_chat_restore(); /* W437: nach dem Overlay gesichert -> davor zurueck (vor Einblendung/Wasserzeichen) */
    ctl_restore(); /* W789: vor dem Chat gesichert -> danach zurueck */
    if (g_cfg.watermark) { /* W219 WATERMARK: zuletzt zurueck (zuerst gesichert) */
        sb_ctx_enter();
        sb_wm_restore();
        sb_ctx_leave();
    }
    if (g_cfg.shfx_ab >= 4) { sb_shfx_present_end(n_present); } /* DIAG(SHADER-OPT2,W131) */
    if (g_cfg.sbfx_ab) { fxr_sbab_present_end(n_present); } /* TEST(W589) */
    sb_winmode_tick(n_present); /* W81: Moduswechsel/Resize zwischen den Bildern */
    if (g_phud_meas) { sb_phud_tick_end(); } /* W122 PERF-HUD */
}

/* W118 REM-OVERLAY: Laufzeit-Bildratenwechsel 30 -> 60/120 ohne Offscreen-BB:
 * Views neu (sb_create_views legt mit interp_fps>0 den Offscreen-BB an),
 * gleiche Schritte wie sb_render_resize ohne ResizeBuffers. Render-Thread,
 * zwischen den Bildern. 1 = ok. */
int sb_render_views_rebuild(const char *why)
{
    D3D11_VIEWPORT dvp;
    if (!g_swap || !g_dev) { return 0; }
    sb_ctx_enter();
    sb_interp_reset(why);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
    aa_forget_res(NULL); /* W592: Zwillinge/Referenzen vor Freigabe bzw. ResizeBuffers abgeben */
    if (g_rtv) { ID3D11RenderTargetView_Release(g_rtv); g_rtv = NULL; }
    if (g_dsv) { ID3D11DepthStencilView_Release(g_dsv); g_dsv = NULL; }
    if (g_bb_dsrv) { ID3D11ShaderResourceView_Release(g_bb_dsrv); g_bb_dsrv = NULL; }
    if (g_swap_rtv) { ID3D11RenderTargetView_Release(g_swap_rtv); g_swap_rtv = NULL; }
    if (g_swap_res) { ID3D11Resource_Release(g_swap_res); g_swap_res = NULL; }
    ID3D11DeviceContext_Flush(g_ctx);
    sb_create_views();
    dvp.TopLeftX = 0.0f;
    dvp.TopLeftY = 0.0f;
    dvp.Width = (float)g_bb_w;
    dvp.Height = (float)g_bb_h;
    dvp.MinDepth = 0.0f;
    dvp.MaxDepth = 1.0f;
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &dvp);
    sb_update_rig();
    sb_ctx_leave();
    HLOG_I("render: Views neu (%s): interp_fps=%d offscreen=%d f=%u", why ? why : "", g_cfg.interp_fps,
           g_swap_res != NULL, g_present_no);
    return 1;
}

/* W131 SHADER-OPT2: SSAO braucht die BB-Tiefe als SRV (typlos, sb_create_views).
 * Sie wird nur beim Anlegen der Views typlos (ssao>0 bzw. bb_depth_srv=1 beim
 * Start). Ein Neubau der Views zur Laufzeit (erster Ansatz) stoerte in W131_t1
 * die Hangar-Komposition (Fenster grau/weiss bis Laufende, W131_t3 ohne Neubau
 * korrekt) - daher kein Neubau: live eingeschaltet wirkt SSAO erst nach Neustart. */
int sb_render_offscreen(void)
{
    return g_swap_res != NULL;
}

HWND sb_render_hwnd(void)
{
    return g_hwnd;
}

/* W81 WINMODE: Backbuffer auf w x h (Render-Thread, Ende des Presents).
 * Gibt vorher alle Backbuffer-Referenzen frei: Interp-Listen/Schatten/
 * Staging (sb_interp_reset), gebundenes RT, RTV, DSV, Swapchain-BB
 * (g_swap_res) - sonst scheitert ResizeBuffers. Danach Views, Viewport und
 * Hor+-Rig neu; Aspect-Box/Balken rechnen ohnehin je Aufruf aus g_bb_w/h.
 * 1 = neue Groesse gilt, 0 = unveraendert/abgelehnt. */
int sb_render_resize(unsigned w, unsigned h, const char *why)
{
    unsigned ow = g_bb_w, oh = g_bb_h;
    HRESULT hr;
    D3D11_VIEWPORT dvp;
    if (!g_swap || !g_dev) { return 0; }
    if (w < 64 || h < 64 || w > 8192 || h > 8192) {
        HLOG_W("WINMODE resize %ux%u abgelehnt (%s)", w, h, why ? why : "");
        return 0;
    }
    if (w == g_bb_w && h == g_bb_h) { return 0; }
    sb_ctx_enter();
    sb_interp_reset(why);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
    aa_forget_res(NULL); /* W592: Zwillinge/Referenzen vor Freigabe bzw. ResizeBuffers abgeben */
    if (g_rtv) { ID3D11RenderTargetView_Release(g_rtv); g_rtv = NULL; }
    if (g_dsv) { ID3D11DepthStencilView_Release(g_dsv); g_dsv = NULL; }
    if (g_bb_dsrv) { ID3D11ShaderResourceView_Release(g_bb_dsrv); g_bb_dsrv = NULL; }
    if (g_swap_rtv) { ID3D11RenderTargetView_Release(g_swap_rtv); g_swap_rtv = NULL; } /* W107 */
    if (g_swap_res) { ID3D11Resource_Release(g_swap_res); g_swap_res = NULL; }
    sb_flip_release(); /* W468: auch die Flip-Referenzen, sonst scheitert ResizeBuffers */
    ID3D11DeviceContext_Flush(g_ctx);
    hr = IDXGISwapChain_ResizeBuffers(g_swap, 0, w, h, DXGI_FORMAT_UNKNOWN, g_swap_flags);
    if (FAILED(hr)) {
        HLOG_E("WINMODE ResizeBuffers %ux%u hr=0x%08lX -> zurueck auf %ux%u", w, h,
               (unsigned long)hr, ow, oh);
        w = ow;
        h = oh;
        hr = IDXGISwapChain_ResizeBuffers(g_swap, 0, w, h, DXGI_FORMAT_UNKNOWN, g_swap_flags);
        if (FAILED(hr)) {
            HLOG_E("WINMODE ResizeBuffers (alt) hr=0x%08lX", (unsigned long)hr);
            ExitProcess(7);
        }
    }
    g_bb_w = w;
    g_bb_h = h;
    sb_create_views(); /* bindet RTV+DSV, legt den Interp-Offscreen-BB neu an */
    dvp.TopLeftX = 0.0f;
    dvp.TopLeftY = 0.0f;
    dvp.Width = (float)g_bb_w;
    dvp.Height = (float)g_bb_h;
    dvp.MinDepth = 0.0f;
    dvp.MaxDepth = 1.0f;
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &dvp);
    sb_update_rig();
    sb_ctx_leave();
    HLOG_I("WINMODE resize %ux%u -> %ux%u (%s, f=%u, Seitenverhaeltnis %.3f)", ow, oh, g_bb_w,
           g_bb_h, why ? why : "", g_present_no, (double)g_bb_w / (double)g_bb_h);
    return (w != ow || h != oh) ? 1 : 0;
}

/* FPS-INTERP (W69): Bild (src, NULL = Spiel-Backbuffer) in den Swapchain-BB
 * kopieren. Nur mit Offscreen-Backbuffer (interp_fps>0) wirksam. */
void sb_render_blit(ID3D11Resource *src)
{
    ID3D11Resource *res = NULL;
    if (!g_swap_res) {
        return;
    }
    if (g_cfg.vr_enable && !g_vr_blit && sb_vr_window_mirrors()) {
        /* W183 VR-FIX3: Fenster zeigt in der Mission nur den VR-Spiegel (bzw. schwarz) - keine Kopie und
         * keine Nachbearbeitung des Monobilds; ESC-Menue (und F2 ohne vr_preview_clean) darueber. */
        sb_ctx_enter();
        if (!g_swap_rtv &&
            FAILED(ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv))) {
            g_swap_rtv = NULL;
        }
        if (sb_vr_after_blit(g_swap_res, g_swap_rtv)) {
            if (sb_clip_active()) { sb_clip_frame(g_swap_rtv); } /* W210: before flat client overlays */
            if (g_cfg.overlay && (sb_ovl_open() || sb_clip_active())) { sb_ovl_draw(g_swap_rtv, 0); }
            if (!g_cfg.vr_preview_clean && sb_phud_visible()) { sb_phud_draw(g_swap_rtv, 0); }
        }
        if (g_cfg.overlay_test[0]) { /* TEST(W118): Overlay-Bild (gezeigtes Bild) */
            char onm[48];
            if (sb_ovl_shot_due(onm, sizeof onm)) { sb_render_shot_name(onm, g_swap_res); }
        }
        sb_ctx_leave();
        return;
    }
    if (!src) {
        ID3D11RenderTargetView_GetResource(g_rtv, &res);
        src = res;
    }
    sb_gp_mark(GP_BLIT); /* DIAG(GPU-COST,W146) */
    if (src) {
        ID3D11DeviceContext_CopyResource(g_ctx, g_swap_res, src);
    }
    if (res) {
        ID3D11Resource_Release(res);
    }
    sb_gp_mark(GP_POST); /* DIAG(GPU-COST,W146) */
    /* W463 RCORE: Kette shfx -> fxr -> panini -> vapor -> edge aus der Pass-Tabelle (render_post.c),
     * mit den GPU-COST-Marken GP_FXPOST (nach shfx) und GP_HUD (nach fxr) wie bisher. */
    sb_post_chain(SB_POST_SITE_SWAP, !g_vr_blit, 1, post_swap_get, NULL);
    if (g_cfg.vr_enable && !g_vr_blit && sb_vr_panels_on()) { /* W197 VR-MENU: Leinwand-Quelle ohne ESC-Menue/F2 */
        sb_ctx_enter();
        sb_vr_canvas_source(g_swap_res);
        sb_ctx_leave();
    }
    if (sb_phud_visible()) { sb_phud_layout_pre(); } /* W467: F2/F3 zuerst im Belegungsplan (zeichnen als letzte) */
    if (sb_wm_on()) { /* W219 WATERMARK: auf jedes gezeigte Bild, vor dem Clip-Abgriff */
        sb_ctx_enter();
        if (!g_swap_rtv) { ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv); }
        sb_wm_draw(g_swap_rtv, 0);
        sb_ctx_leave();
    }
    if (sb_clip_active()) {
        sb_ctx_enter();
        if (!g_swap_rtv) { ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv); }
        sb_clip_frame(g_swap_rtv);
        sb_ctx_leave();
    }
    if (sb_vexp_rec()) { /* W255 VIDEO-EXPORT: jedes gezeigte Bild (Tick- und Zwischenbild) */
        sb_ctx_enter();
        if (!g_swap_rtv) { ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv); }
        sb_vexp_frame(g_swap_rtv);
        sb_ctx_leave();
    }
    if (ctl_visible()) { /* W789 CTRL-LIGHT: auf jedes gezeigte Bild, nach Clip/Video (nie darin), vor dem Chat */
        sb_ctx_enter();
        if (!g_swap_rtv) { ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv); }
        ctl_draw(g_swap_rtv, 0);
        sb_ctx_leave();
    }
    if (loc_chat_visible()) { /* W437 LOC-CHAT: auf jedes gezeigte Bild, nach Clip/Video (nie darin) */
        sb_ctx_enter();
        if (!g_swap_rtv) { ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv); }
        loc_chat_draw(g_swap_rtv, 0);
        sb_ctx_leave();
    }
    if (loc_lobbylist_visible()) { /* W443 LOC-LOBBY-LIST: auf jedes gezeigte Bild */
        sb_ctx_enter();
        if (!g_swap_rtv) { ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv); }
        loc_lobbylist_draw(g_swap_rtv, 0);
        sb_ctx_leave();
    }
    if (loc_netpanel_visible()) { /* W447 LOC-NET-AUTO: auf jedes gezeigte Bild */
        sb_ctx_enter();
        if (!g_swap_rtv) { ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv); }
        loc_netpanel_draw(g_swap_rtv, 0);
        sb_ctx_leave();
    }
    if (loc_rpc_visible()) { /* W457 LOC-REPLAY-CTRL: auf jedes gezeigte Bild */
        sb_ctx_enter();
        if (!g_swap_rtv) { ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv); }
        loc_rpc_draw(g_swap_rtv, 0);
        sb_ctx_leave();
    }
    if (loc_lobbywidget_visible()) { /* W460 LOC-LOBBY-WIDGET: auf jedes gezeigte Bild */
        sb_ctx_enter();
        if (!g_swap_rtv) { ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv); }
        loc_lobbywidget_draw(g_swap_rtv, 0);
        sb_ctx_leave();
    }
    if (notify_visible()) { /* W787 NOTIFY: auf jedes gezeigte Bild, als letztes vor ESC/F2 */
        sb_ctx_enter();
        if (!g_swap_rtv) { ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv); }
        notify_draw(g_swap_rtv, 0);
        sb_ctx_leave();
    }
    if (g_cfg.overlay && (sb_ovl_open() || sb_clip_active())) { /* W118 REM-OVERLAY: auf jedes gezeigte Bild (Kopie ueberschreibt ganz) */
        sb_ctx_enter();
        if (!g_swap_rtv &&
            FAILED(ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv))) {
            g_swap_rtv = NULL;
        }
        sb_ovl_draw(g_swap_rtv, 0);
        sb_ctx_leave();
    }
    if (sb_phud_visible()) { /* W122 PERF-HUD: auf jedes gezeigte Bild */
        sb_ctx_enter();
        if (!g_swap_rtv &&
            FAILED(ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv))) {
            g_swap_rtv = NULL;
        }
        sb_phud_draw(g_swap_rtv, 0);
        sb_ctx_leave();
    }
    if (g_cfg.vr_enable && !g_vr_blit) { /* W164 VR-FIX2: Leinwand-Quelle; OpenXR-Vorschau = eingereichtes Augenbild */
        sb_ctx_enter();
        if (!g_swap_rtv &&
            FAILED(ID3D11Device_CreateRenderTargetView(g_dev, g_swap_res, NULL, &g_swap_rtv))) {
            g_swap_rtv = NULL;
        }
        if (sb_vr_after_blit(g_swap_res, g_swap_rtv)) {
            if (g_cfg.overlay && (sb_ovl_open() || sb_clip_active())) { sb_ovl_draw(g_swap_rtv, 0); } /* ESC-Menue bleibt bedienbar */
            if (!g_cfg.vr_preview_clean && sb_phud_visible()) { sb_phud_draw(g_swap_rtv, 0); }
        }
        sb_ctx_leave();
    }
    if (g_cfg.overlay_test[0]) { /* TEST(W118): Overlay-Bild (gezeigtes Bild) */
        char onm[48];
        sb_ctx_enter();
        if (sb_ovl_shot_due(onm, sizeof onm)) { sb_render_shot_name(onm, g_swap_res); }
        sb_ctx_leave();
    }
    if (g_cfg.loc_chat_test[0]) { /* TEST(W437): Chat-Bild (gezeigtes Bild) */
        char cnm[48];
        sb_ctx_enter();
        if (loc_chat_shot_due(cnm, sizeof cnm)) { sb_render_shot_name(cnm, g_swap_res); }
        sb_ctx_leave();
    }
    if (g_cfg.loc_lobby_list_test) { /* TEST(W443): Suchliste mit Anzeige (gezeigtes Bild) */
        char lnm[48];
        sb_ctx_enter();
        if (loc_lobbylist_shot_due(lnm, sizeof lnm)) { sb_render_shot_name(lnm, g_swap_res); }
        sb_ctx_leave();
    }
    if (g_cfg.loc_net_panel_test) { /* TEST(W447): Netz-Panel (gezeigtes Bild) */
        char pnm[48];
        sb_ctx_enter();
        if (loc_netpanel_shot_due(pnm, sizeof pnm)) { sb_render_shot_name(pnm, g_swap_res); }
        sb_ctx_leave();
    }
    if (g_cfg.notify_test || g_cfg.loc_net_warn_test) { /* TEST(W787, W726): Benachrichtigungen (gezeigtes Bild) */
        char wnm2[48];
        sb_ctx_enter();
        if (notify_shot_due(wnm2, sizeof wnm2)) { sb_render_shot_name(wnm2, g_swap_res); }
        sb_ctx_leave();
    }
    if (g_cfg.ctrl_light_test) { /* TEST(W789): Controller-Lampe (gezeigtes Bild) */
        char cln[48];
        sb_ctx_enter();
        if (ctl_shot_due(cln, sizeof cln)) { sb_render_shot_name(cln, g_swap_res); }
        sb_ctx_leave();
    }
    if (g_cfg.loc_net_pilots_test) { /* TEST(W788): F3-Panel mit Pilotentabelle (gezeigtes Bild) */
        char pnm2[48];
        sb_ctx_enter();
        if (sb_nhud_shot_due(pnm2, sizeof pnm2)) { sb_render_shot_name(pnm2, g_swap_res); }
        sb_ctx_leave();
    }
    if (g_cfg.loc_replay_ctrl_test) { /* TEST(W457): Replay-Viewer (gezeigtes Bild) */
        char rnm[48];
        sb_ctx_enter();
        if (loc_rpc_shot_due(rnm, sizeof rnm)) { sb_render_shot_name(rnm, g_swap_res); }
        sb_ctx_leave();
    }
    if (g_cfg.loc_lobby_widget_test || g_cfg.loc_menu_overview_test) { /* TEST(W460, W541): Lobby-Widget/Uebersicht (gezeigtes Bild) */
        char wnm[48];
        sb_ctx_enter();
        if (loc_lobbywidget_shot_due(wnm, sizeof wnm)) { sb_render_shot_name(wnm, g_swap_res); }
        sb_ctx_leave();
    }
}

/* FPS-INTERP (W69): nacktes Present eines Zwischen-/Tick-Bildes (ohne
 * Zaehler/Pump/Screenshot). Intervall 0: der Interp-Takt praesentiert auch
 * mitten im Spiel-Tick, ein VSync-Block wuerde das Spiel bremsen. */
/* W393 LOC-PACING pace_vsync: VBlank-Thread (render_interp.c). Ausgang je ~4 s neu holen (Fenster kann den Monitor
 * wechseln); GetContainingOutput unter ctx_lock, WaitForVBlank ohne (DXGI-Ausgaenge sind frei-threaded). */
static volatile LONG s_vb_excl;
int sb_render_exclusive(void) { return (int)s_vb_excl; }
int sb_render_vblank_wait(void)
{
    static IDXGIOutput *out;
    static DWORD t_out;
    HRESULT hr;
    DWORD now = GetTickCount();
    if (!out || now - t_out > 4000u) {
        IDXGIOutput *o = NULL;
        sb_ctx_enter();
        if (g_swap) {
            BOOL fs = FALSE;
            hr = IDXGISwapChain_GetContainingOutput(g_swap, &o);
            if (FAILED(hr)) { o = NULL; }
            if (SUCCEEDED(IDXGISwapChain_GetFullscreenState(g_swap, &fs, NULL))) { InterlockedExchange(&s_vb_excl, fs ? 1 : 0); }
        }
        sb_ctx_leave();
        if (out) { IDXGIOutput_Release(out); }
        out = o;
        t_out = now;
    }
    if (!out) { return 0; }
    hr = IDXGIOutput_WaitForVBlank(out);
    return SUCCEEDED(hr) ? 1 : 0;
}

void sb_render_present_raw(void)
{
    HRESULT hr;
    long long q0 = g_phud_meas ? rq_qpc() : 0;
    if (pf_on) { pf_capture(pf_note_t >= 1.0f ? 'x' : 'i'); } /* DIAG(POPIN,W91), unter ctx_lock */
    if (g_cfg.gpu_burn > 0) { extern void sb_gpu_burn(void); sb_gpu_burn(); } /* DIAG(PERF-SPIKE,W318) */
    if (g_phud_meas) { sb_phud_present_pre(); } /* W122 PERF-HUD */
    { UINT pfl = sb_flip_pre_present(0); /* W468 swap_flip */
    long long gq0;
    sb_gpudiag_phase(SB_GPH_PRESENT); /* W707 */
    gq0 = rq_qpc();
    hr = IDXGISwapChain_Present(g_swap, 0, pfl);
    sb_gpudiag_present(gq0, rq_qpc()); }
    g_pd_last_q = rq_qpc(); /* W138 */
    if (g_phud_meas) { sb_phud_present_post(q0, 0); } /* W122 PERF-HUD */
    if (devlost_test_hit()) { hr = DXGI_ERROR_DEVICE_REMOVED; } /* TEST(W516) gpu_lost_test */
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        sb_render_device_lost("present_raw", (long)hr); /* W516 ISSUE-114 */
    }
}

/* PERF(PERF-FIX,W138) present_decouple: letztes gezeigtes Bild erneut
 * praesentieren (Takt-Thread, unter ctx_lock). Der Swapchain-BB
 * (Offscreen-Pfad, SEQUENTIAL) haelt das zuletzt gezeigte Bild samt
 * Effekten/Overlays unveraendert: Blit + Nachbearbeitung + Present des
 * Spiel-Threads laufen mit present_decouple am Stueck unter ctx_lock.
 * 1 = praesentiert. */
int sb_render_present_hold(void)
{
    if (!g_swap || !g_swap_res || !g_pd_last_q) { return 0; }
    g_phud_src = 2;
    sb_render_present_raw();
    g_phud_src = 0;
    return 1;
}

/* ---- W188 GAME-MENU: Pause-Bilder (sb_pause.c, Spiel-Thread) ----
 * Beginn: aktuelles Spielbild (g_rtv-Resource: mit FPS-INTERP der Offscreen-
 * BB = letztes Tick-Bild ohne Nachbearbeitung, sonst der Swapchain-BB mit
 * fertiger Nachbearbeitung) kopieren. Je Pausenbild: Kopie zeigen, Menue
 * darueber, Present. Ende: Swapchain-BB wieder sauber (ohne FPS-INTERP),
 * Zwischenbild-Aufzeichnung neu (keine Paare ueber die Pause hinweg). */
static ID3D11Texture2D *g_pause_snap;
static unsigned g_pause_sw, g_pause_sh;
/* W193 PAUSE-LIVE: Standbild aus der FPS-INTERP-Aufzeichnung mit den aktuellen Einstellungen.
 * Bei Pausenbeginn einmal neu zeichnen und gegen das Spiel-Bild abgleichen (Korrektheitsanker),
 * danach bei jeder Einstellungsaenderung (Fingerabdruck ueber g_cfg + Vergleichsschalter bzw.
 * sb_render_pause_dirty) hoechstens alle 50 ms neu. Gezeigt wird die Neuzeichnung nur, solange
 * die Einstellungen vom Pausenbeginn abweichen (sonst die Kopie = bitgleich zu W188). Ohne
 * Aufzeichnung (ausserhalb der Mission, interp_fps=0) bzw. mit VR: Kopie wie bisher. */
extern int g_shfx_bypass; /* render_shfx.c */
static ID3D11Texture2D *g_pause_live;
static int g_pl_state;            /* 1 = Neuzeichnen moeglich */
static int g_pl_use;              /* 1 = g_pause_live zeigen */
static unsigned g_pl_h0, g_pl_h;  /* Fingerabdruck bei Pausenbeginn / der letzten Neuzeichnung */
static volatile LONG g_pl_dirty;  /* sb_render_pause_dirty */
static long long g_pl_last;       /* QPC der letzten Neuzeichnung */
static unsigned g_pl_n, g_pl_nlog;

static unsigned pl_hash(void)
{
    const unsigned char *b = (const unsigned char *)&g_cfg;
    unsigned h = 2166136261u;
    size_t i;
    for (i = 0; i < sizeof g_cfg; i++) { h = (h ^ b[i]) * 16777619u; }
    h = (h ^ (unsigned)g_shfx_bypass) * 16777619u;
    h = (h ^ (unsigned)g_fxr_bypass) * 16777619u;
    return h;
}

void sb_render_pause_dirty(void)
{
    InterlockedExchange(&g_pl_dirty, 1);
}

/* Neu zeichnen und nach g_pause_live kopieren (unter ctx_lock). first = Pausenbeginn (Abgleich). */
static int pl_render(int first)
{
    sb_pl_info_t inf;
    ID3D11Resource *img;
    long long q0 = rq_qpc(), q1;
    unsigned nd = 0, mx = 0, tup = 0, tfail = 0;
    int cmp = 0, tleft;
    tleft = sb_tex_pause_relive(24, &tup, &tfail); /* HD live an/aus: Texturen selbst nachladen (24 je Pausenbild: Menue bleibt bedienbar) */
    if (tleft > 0) { InterlockedExchange(&g_pl_dirty, 1); } /* Rest beim naechsten Pausenbild */
    img = sb_interp_pause_render(&inf);
    if (!img) { return 0; }
    if (!g_pause_live && g_pause_snap) {
        D3D11_TEXTURE2D_DESC dd;
        ID3D11Texture2D_GetDesc(g_pause_snap, &dd);
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &g_pause_live))) { g_pause_live = NULL; }
    }
    if (!g_pause_live) { return 0; }
    {
        D3D11_TEXTURE2D_DESC a, b;
        ID3D11Texture2D_GetDesc((ID3D11Texture2D *)img, &a);
        ID3D11Texture2D_GetDesc(g_pause_live, &b);
        if (a.Width != b.Width || a.Height != b.Height || a.Format != b.Format) {
            HLOG_W("PAUSE live: Bildgroesse %ux%u statt %ux%u - Kopie bleibt", a.Width, a.Height, b.Width, b.Height);
            return 0;
        }
    }
    if (first) { cmp = sb_interp_pause_cmp(img, &nd, &mx); }
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)g_pause_live, img);
    q1 = rq_qpc();
    g_pl_n++;
    if (first || g_pl_nlog < 40u) {
        LARGE_INTEGER qf;
        QueryPerformanceFrequency(&qf);
        if (!first) { g_pl_nlog++; }
        HLOG_I("PAUSE live: %s #%u (Tick f=%u ser=%u ops=%u shading-draws=%u konst=%d fenster=%u sfx-neu=%u schatten-aus=%u "
               "ohne-shading=%u mfx-aus=%u mvp-haken=%u texturen=%u/%u offen=%d, shading=%d monitor_fx=%d edge=%d hd=%d, %.2f ms)",
               first ? "Neuzeichnung bei Pausenbeginn" : "Neuzeichnung", g_pl_n, inf.frame, inf.ser, inf.nops, inf.nrq,
               inf.cb_state, inf.ncb, inf.nsfx, inf.nshadow, inf.noshade, inf.nmfx, inf.nhook, tup, tup + tfail, tleft,
               g_cfg.shading, g_cfg.monitor_fx, g_cfg.edge_mode, g_cfg.remaster && g_cfg.hd_textures,
               (double)(q1 - q0) * 1000.0 / (double)qf.QuadPart);
        if (first) {
            if (cmp) {
                HLOG_I("PAUSE live: Abgleich Neuzeichnung vs. Spiel-Bild diff=%u px max=%u (%s)", nd, mx,
                       nd ? "ABWEICHUNG" : "bitgleich");
            } else {
                HLOG_W("PAUSE live: Abgleich nicht moeglich (keine Sicherung des Ticks)");
            }
        }
    }
    return 1;
}

int sb_render_pause_begin(void)
{
    ID3D11Resource *res = NULL;
    D3D11_TEXTURE2D_DESC dd;
    int ok = 0;
    if (!g_dev || !g_ctx || !g_rtv) { return 0; }
    sb_ctx_enter();
    ID3D11RenderTargetView_GetResource(g_rtv, &res);
    if (res) {
        ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &dd);
        if (g_pause_snap && (g_pause_sw != dd.Width || g_pause_sh != dd.Height)) {
            ID3D11Texture2D_Release(g_pause_snap);
            g_pause_snap = NULL;
        }
        if (!g_pause_snap) {
            dd.MipLevels = 1;
            dd.ArraySize = 1;
            dd.SampleDesc.Count = 1;
            dd.SampleDesc.Quality = 0;
            dd.Usage = D3D11_USAGE_DEFAULT;
            dd.BindFlags = 0;
            dd.CPUAccessFlags = 0;
            dd.MiscFlags = 0;
            if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &g_pause_snap))) { g_pause_snap = NULL; }
            g_pause_sw = dd.Width;
            g_pause_sh = dd.Height;
        }
        if (g_pause_snap) {
            ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)g_pause_snap, res);
            ok = 1;
        }
        ID3D11Resource_Release(res);
    }
    /* W193 PAUSE-LIVE */
    g_pl_state = 0;
    g_pl_use = 0;
    InterlockedExchange(&g_pl_dirty, 0);
    if (g_pause_live) {
        D3D11_TEXTURE2D_DESC a;
        ID3D11Texture2D_GetDesc(g_pause_live, &a);
        if (!g_pause_snap || a.Width != g_pause_sw || a.Height != g_pause_sh) {
            ID3D11Texture2D_Release(g_pause_live);
            g_pause_live = NULL;
        }
    }
    if (ok && g_swap_res && g_cfg.pause_live) {
        if (g_cfg.vr_enable) {
            HLOG_I("PAUSE live: aus im VR-Betrieb (VR-Thread zeigt seine Wiedergabe, Session unberuehrt)");
        } else if (pl_render(1)) {
            g_pl_state = 1;
            g_pl_h0 = g_pl_h = pl_hash();
            g_pl_last = rq_qpc();
        } else {
            HLOG_I("PAUSE live: keine Aufzeichnung des Ticks (ausserhalb der Mission) - Standbild als Kopie, "
                   "Nachbearbeitung/Bildraender wirken live");
        }
    } else if (ok && g_cfg.pause_live && !g_swap_res) {
        HLOG_I("PAUSE live: ohne FPS-INTERP (interp_fps=0) keine Aufzeichnung - Standbild als Kopie");
    }
    sb_ctx_leave();
    return ok;
}

void sb_render_pause_frame(void)
{
    if (!g_dev || !g_swap || !g_pause_snap) { return; }
    rq_ps_prewarm_tick(); /* W631 ESC-PRESET-FREEZE: Schatten-Variante im ESC-Menue gewechselt -> vorab uebersetzen */
    if (g_cfg.overlay) { sb_ggif_tick(1); } /* W756 GRAIN-GIF: auch in der Pause (mit FPS-INTERP) */
    sb_ctx_enter();
    if (g_swap_res) { /* FPS-INTERP: wie ein gezeigtes Bild (Nachbearbeitung, Menue, VR-Leinwand, Test-Bild) */
        if (g_pl_state) { /* W193 PAUSE-LIVE: Einstellungen geaendert -> neu zeichnen (gedrosselt) */
            unsigned h = pl_hash();
            long long now = rq_qpc();
            LARGE_INTEGER qf;
            QueryPerformanceFrequency(&qf);
            if ((h != g_pl_h || g_pl_dirty) && now - g_pl_last >= qf.QuadPart / 20) {
                int dirty = InterlockedExchange(&g_pl_dirty, 0) != 0;
                g_pl_last = now;
                g_pl_h = h;
                if (h == g_pl_h0 && !dirty) {
                    g_pl_use = 0; /* zurueck auf die Einstellungen vom Pausenbeginn: Kopie (bitgleich) */
                } else if (pl_render(0)) {
                    g_pl_use = 1;
                }
            }
        }
        {
            ID3D11Resource *show = (ID3D11Resource *)(g_pl_use && g_pause_live ? g_pause_live : g_pause_snap);
            int raw = 0, vb0 = g_vr_blit, qs = sb_photo_quick_pending();
            if (qs) { sb_photo_quick_run(show); } /* W290 QUICK-SHOT: Aufnahme ohne Panel */
            if (sb_photo_active()) { show = sb_photo_pause_image(show, &raw); } /* W195 PHOTO-MODE: Vorschau/Aufnahme */
            if (raw) { g_vr_blit = 1; } /* Aussenwelt ohne Endbild-Nachbearbeitung (Cockpit-Licht, Bildraender ...) */
            sb_render_blit(show);
            g_vr_blit = vb0;
            if (qs && g_cfg.photo_test_ref) { /* TEST(W559): gezeigtes Bild desselben Pausenbilds ("wie PrtScn") */
                static unsigned nref;
                char rnm[32];
                _snprintf_s(rnm, sizeof rnm, _TRUNCATE, "w559ref_%02u", ++nref);
                sb_render_shot_name(rnm, g_swap_res);
            }
        }
        sb_render_present_raw();
        sb_ctx_leave();
        return;
    }
    {
        ID3D11Resource *bb = NULL, *show = (ID3D11Resource *)g_pause_snap;
        if (sb_photo_quick_pending()) { sb_photo_quick_run((ID3D11Resource *)g_pause_snap); } /* W290 QUICK-SHOT */
        /* W195: x1 aus der Kopie; ISSUE-PHOTO: mit Bedarfs-Aufzeichnung die Vorschau (freie Kamera, nur Aussenwelt,
         * HUD aus) wie mit FPS-INTERP - sonst liefert sb_photo_pause_image die Kopie zurueck (unveraendert) */
        if (sb_photo_active()) { show = sb_photo_pause_image(show, NULL); }
        ID3D11RenderTargetView_GetResource(g_rtv, &bb);
        if (bb) {
            ID3D11DeviceContext_CopyResource(g_ctx, bb, show);
            ID3D11Resource_Release(bb);
        }
    }
    sb_wm_draw(g_rtv, 0); /* W219 WATERMARK (Pause; nicht im Fotomodus) */
    if (notify_visible()) { notify_draw(g_rtv, 0); } /* W787 NOTIFY: auch im Pausenbild (z. B. Shader-Vorbereitung), nicht bei offenem Menue/Fotomodus */
    if (g_cfg.overlay && (sb_ovl_open() || sb_clip_active())) { sb_ovl_draw(g_rtv, 0); }
    if (sb_phud_visible()) { sb_phud_draw(g_rtv, 0); }
    if (g_cfg.overlay_test[0]) { /* TEST(W118): Overlay-Bild */
        char onm[48];
        if (sb_ovl_shot_due(onm, sizeof onm)) { sb_render_shot_name(onm, NULL); }
    }
    /* W200: measure pause presents also without an offscreen buffer. */
    sb_render_present_raw();
    sb_ctx_leave();
}

void sb_render_pause_end(void)
{
    if (!g_dev || !g_ctx) { return; }
    sb_ctx_enter();
    if (!g_swap_res && g_pause_snap && g_rtv) { /* BB ohne Menue zurueck (Spiel zeichnet darauf weiter) */
        ID3D11Resource *bb = NULL;
        ID3D11RenderTargetView_GetResource(g_rtv, &bb);
        if (bb) {
            ID3D11DeviceContext_CopyResource(g_ctx, bb, (ID3D11Resource *)g_pause_snap);
            ID3D11Resource_Release(bb);
        }
    }
    if (g_swap_res) { sb_interp_reset("Pause"); }
    sb_tex_pause_clear(); /* W193: Tausch-Tabelle (Cache haelt die neuen Texturen) */
    if (g_pl_n) {
        HLOG_I("PAUSE live: Ende (%u Neuzeichnungen, zuletzt %s)", g_pl_n, g_pl_use ? "Neuzeichnung" : "Kopie");
    }
    g_pl_state = 0;
    g_pl_use = 0;
    g_pl_n = 0;
    g_pl_nlog = 0;
    sb_ctx_leave();
}

static int sb_write_jpg(const char *path, const unsigned char *bgr, unsigned w, unsigned h);
static int sb_write_jpg_w(const WCHAR *wpath, const unsigned char *bgr, unsigned w, unsigned h); /* W357 */
/* W188 GAME-MENU (Feedback): Spielbild der Pause (nie der Desktop) als JPG
 * nach path. Unter ctx_lock aufrufen. 1 = geschrieben. */
int sb_render_pause_jpg(const char *path, unsigned *ow, unsigned *oh)
{
    ID3D11Texture2D *stg = NULL;
    D3D11_TEXTURE2D_DESC dd;
    D3D11_MAPPED_SUBRESOURCE map;
    unsigned char *px;
    unsigned x, y;
    int ok;
    if (!g_pause_snap || !path) { return 0; }
    ID3D11Texture2D_GetDesc(g_pause_snap, &dd);
    if (dd.Format != DXGI_FORMAT_R8G8B8A8_UNORM && dd.Format != DXGI_FORMAT_B8G8R8A8_UNORM) {
        HLOG_W("FEEDBACK: Bildformat %d nicht unterstuetzt", (int)dd.Format);
        return 0;
    }
    dd.Usage = D3D11_USAGE_STAGING;
    dd.BindFlags = 0;
    dd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    dd.MiscFlags = 0;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &stg))) { return 0; }
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)stg, (ID3D11Resource *)g_pause_snap);
    if (FAILED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)stg, 0, D3D11_MAP_READ, 0, &map))) {
        ID3D11Texture2D_Release(stg);
        return 0;
    }
    px = (unsigned char *)malloc((size_t)dd.Width * dd.Height * 3u);
    if (!px) {
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)stg, 0);
        ID3D11Texture2D_Release(stg);
        return 0;
    }
    for (y = 0; y < dd.Height; y++) {
        const unsigned char *s = (const unsigned char *)map.pData + (size_t)y * map.RowPitch;
        unsigned char *d = px + (size_t)y * dd.Width * 3u;
        int bgra = dd.Format == DXGI_FORMAT_B8G8R8A8_UNORM;
        for (x = 0; x < dd.Width; x++) {
            d[x * 3 + 0] = s[x * 4 + (bgra ? 0 : 2)];
            d[x * 3 + 1] = s[x * 4 + 1];
            d[x * 3 + 2] = s[x * 4 + (bgra ? 2 : 0)];
        }
    }
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)stg, 0);
    ID3D11Texture2D_Release(stg);
    (void)sb_wm_blend_bgr(px, dd.Width, dd.Height); /* W219 WATERMARK: Version im Feedback-Screenshot */
    ok = sb_write_jpg(path, px, dd.Width, dd.Height);
    free(px);
    if (ow) { *ow = dd.Width; }
    if (oh) { *oh = dd.Height; }
    return ok;
}

/* W357 LOC-PAUSE-NET: Spielbild ohne Pause als JPG (Netzspiel: F11-Bild, Schnell-Screenshot).
 * sb_render_snap_async (Spiel-Thread, Overlay) merkt den Wunsch; sb_render_snap_tick (Spiel-Thread, je Present
 * vor dem Overlay-Zeichnen) kopiert das Spielbild (g_rtv, ohne Menue) auf der GPU in eine Staging-Textur, liest es
 * in einem spaeteren Bild ohne Warten (DO_NOT_WAIT, hoechstens 8 Bilder, danach blockierend) und uebergibt die
 * Pixel einem eigenen Thread (Wasserzeichen, JPEG via WIC). Kosten im Spiel-Thread: eine Kopie + memcpy der Zeilen.
 * Nur das Client-Bild, nie der Desktop. */
static ID3D11Texture2D *g_snap_stg;
static int g_snap_st, g_snap_wait;       /* 0 frei, 1 gewuenscht, 2 Kopie unterwegs */
static int g_snap_fx;                    /* W559 SHOT-POSTFX: 1 = mit der Nachbearbeitungskette (wie gezeigt) */
static WCHAR g_snap_path[800];
static volatile LONG g_snap_busy;        /* 1 = Wunsch bis Datei fertig */
static volatile LONG g_snap_res;         /* 0 offen, 1 ok, -1 Fehler (einmal geliefert) */
static unsigned g_snap_w, g_snap_h;
static double g_snap_ms;                 /* Spiel-Thread-Kosten des Lesens (ms) */
typedef struct {
    unsigned char *px; /* RGBA/BGRA, dicht */
    unsigned w, h;
    int bgra;
} sb_snap_job_t;

static DWORD WINAPI sb_snap_thread(LPVOID arg)
{
    sb_snap_job_t *j = (sb_snap_job_t *)arg;
    unsigned char *bgr = (unsigned char *)malloc((size_t)j->w * j->h * 3u);
    int ok = 0;
    if (bgr) {
        size_t i, n = (size_t)j->w * j->h;
        for (i = 0; i < n; i++) {
            const unsigned char *s = j->px + i * 4u;
            bgr[i * 3 + 0] = s[j->bgra ? 0 : 2];
            bgr[i * 3 + 1] = s[1];
            bgr[i * 3 + 2] = s[j->bgra ? 2 : 0];
        }
        (void)sb_wm_blend_bgr(bgr, j->w, j->h); /* W219 WATERMARK wie im Feedback-Bild */
        ok = sb_write_jpg_w(g_snap_path, bgr, j->w, j->h);
        free(bgr);
    }
    g_snap_w = j->w;
    g_snap_h = j->h;
    free(j->px);
    free(j);
    InterlockedExchange(&g_snap_res, ok ? 1 : -1);
    InterlockedExchange(&g_snap_busy, 0);
    return 0;
}

static void sb_snap_fail(const char *why)
{
    HLOG_W("SNAP: %s", why);
    g_snap_st = 0;
    InterlockedExchange(&g_snap_res, -1);
    InterlockedExchange(&g_snap_busy, 0);
}

/* path: utf8 = 1 UTF-8 (Fotoordner), 0 = ANSI wie sb_render_pause_jpg (Feedback-Ordner). 0 = belegt/ungueltig. */
int sb_render_snap_async(const char *path, int utf8, int fx)
{
    if (!path || !g_dev) { return 0; }
    if (InterlockedCompareExchange(&g_snap_busy, 1, 0) != 0) { return 0; }
    if (!MultiByteToWideChar(utf8 ? CP_UTF8 : CP_ACP, 0, path, -1, g_snap_path, 800)) {
        InterlockedExchange(&g_snap_busy, 0);
        return 0;
    }
    InterlockedExchange(&g_snap_res, 0);
    g_snap_fx = fx ? 1 : 0; /* W559 */
    g_snap_st = 1;
    return 1;
}

/* 0 = offen/nichts, 1 = gespeichert, -1 = Fehler (einmal geliefert). */
int sb_render_snap_poll(unsigned *w, unsigned *h, double *ms)
{
    LONG r;
    if (g_snap_busy) { return 0; }
    r = InterlockedExchange(&g_snap_res, 0);
    if (r && w) { *w = g_snap_w; }
    if (r && h) { *h = g_snap_h; }
    if (r && ms) { *ms = g_snap_ms; }
    return (int)r;
}

void sb_render_snap_tick(void)
{
    if (!g_snap_st || !g_dev || !g_ctx) { return; }
    sb_ctx_enter();
    if (g_snap_st == 1) {
        ID3D11Resource *res = NULL;
        D3D11_TEXTURE2D_DESC dd;
        if (g_rtv) { ID3D11RenderTargetView_GetResource(g_rtv, &res); }
        if (!res) {
            sb_ctx_leave();
            sb_snap_fail("kein Spielbild");
            return;
        }
        ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &dd);
        if (dd.Format != DXGI_FORMAT_R8G8B8A8_UNORM && dd.Format != DXGI_FORMAT_B8G8R8A8_UNORM &&
            dd.Format != DXGI_FORMAT_B8G8R8X8_UNORM) {
            ID3D11Resource_Release(res);
            sb_ctx_leave();
            sb_snap_fail("Bildformat nicht unterstuetzt");
            return;
        }
        if (g_snap_stg) {
            D3D11_TEXTURE2D_DESC od;
            ID3D11Texture2D_GetDesc(g_snap_stg, &od);
            if (od.Width != dd.Width || od.Height != dd.Height || od.Format != dd.Format) {
                ID3D11Texture2D_Release(g_snap_stg);
                g_snap_stg = NULL;
            }
        }
        if (!g_snap_stg) {
            dd.MipLevels = 1;
            dd.ArraySize = 1;
            dd.SampleDesc.Count = 1;
            dd.SampleDesc.Quality = 0;
            dd.Usage = D3D11_USAGE_STAGING;
            dd.BindFlags = 0;
            dd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            dd.MiscFlags = 0;
            if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &g_snap_stg))) { g_snap_stg = NULL; }
        }
        if (!g_snap_stg) {
            ID3D11Resource_Release(res);
            sb_ctx_leave();
            sb_snap_fail("keine Staging-Textur");
            return;
        }
        {
            /* W559: g_rtv ist hier (Anfang des Spiel-Presents) in beiden Wegen das Bild VOR der Nachbearbeitung */
            ID3D11Resource *pc = g_snap_fx ? sb_render_post_copy(res) : NULL;
            ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)g_snap_stg, pc ? pc : res);
            if (g_snap_fx) { HLOG_I("SHOT: Netzspiel-Bild %s", pc ? "wie gezeigt (Nachbearbeitungskette)" : "ohne Nachbearbeitung (keine aktiv)"); }
        }
        ID3D11Resource_Release(res);
        g_snap_st = 2;
        g_snap_wait = 0;
        sb_ctx_leave();
        return;
    }
    {
        D3D11_MAPPED_SUBRESOURCE map;
        D3D11_TEXTURE2D_DESC dd;
        LARGE_INTEGER q0, q1, qf;
        HRESULT hr;
        sb_snap_job_t *j;
        unsigned y;
        QueryPerformanceCounter(&q0);
        hr = ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_snap_stg, 0, D3D11_MAP_READ,
                                     ++g_snap_wait <= 8 ? D3D11_MAP_FLAG_DO_NOT_WAIT : 0, &map);
        if (hr == DXGI_ERROR_WAS_STILL_DRAWING) {
            sb_ctx_leave();
            return;
        }
        if (FAILED(hr)) {
            sb_ctx_leave();
            sb_snap_fail("Lesen fehlgeschlagen");
            return;
        }
        ID3D11Texture2D_GetDesc(g_snap_stg, &dd);
        j = (sb_snap_job_t *)calloc(1, sizeof *j);
        if (j) { j->px = (unsigned char *)malloc((size_t)dd.Width * dd.Height * 4u); }
        if (!j || !j->px) {
            ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_snap_stg, 0);
            sb_ctx_leave();
            if (j) { free(j); }
            sb_snap_fail("kein Speicher");
            return;
        }
        for (y = 0; y < dd.Height; y++) {
            memcpy(j->px + (size_t)y * dd.Width * 4u, (const unsigned char *)map.pData + (size_t)y * map.RowPitch,
                   (size_t)dd.Width * 4u);
        }
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_snap_stg, 0);
        sb_ctx_leave();
        j->w = dd.Width;
        j->h = dd.Height;
        j->bgra = dd.Format != DXGI_FORMAT_R8G8B8A8_UNORM;
        g_snap_st = 0;
        QueryPerformanceCounter(&q1);
        QueryPerformanceFrequency(&qf);
        g_snap_ms = (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)qf.QuadPart;
        {
            HANDLE th = CreateThread(NULL, 0, sb_snap_thread, j, 0, NULL);
            if (th) {
                CloseHandle(th);
            } else {
                free(j->px);
                free(j);
                sb_snap_fail("kein Thread");
            }
        }
    }
}

/* M2c: Device-Health (GPU-Fault? S_OK=gesund). */
long sb_render_device_reason(void)
{
    if (!g_dev) { return -1; }
    return (long)ID3D11Device_GetDeviceRemovedReason(g_dev);
}

/* W516 ISSUE-114: Name eines DXGI-Geraetecodes (GetDeviceRemovedReason / Present-Rueckgabe). */
const char *sb_render_hr_name(long hr)
{
    switch ((unsigned long)hr) {
    case 0x00000000ul: return "S_OK";
    case 0x887A0005ul: return "DXGI_ERROR_DEVICE_REMOVED";
    case 0x887A0006ul: return "DXGI_ERROR_DEVICE_HUNG";
    case 0x887A0007ul: return "DXGI_ERROR_DEVICE_RESET";
    case 0x887A0020ul: return "DXGI_ERROR_DRIVER_INTERNAL_ERROR";
    case 0x887A0001ul: return "DXGI_ERROR_INVALID_CALL";
    case 0x8007000Eul: return "E_OUTOFMEMORY";
    case 0xFFFFFFFFul: return "no device";
    default: return "?";
    }
}

/* W516 ISSUE-114: TEST [diag] gpu_lost_test=N - N s nach dem ersten Present meldet der Present-Pfad
 * DXGI_ERROR_DEVICE_REMOVED (kuenstlicher Geraeteverlust, das Geraet selbst bleibt gesund). 0 = aus. */
static volatile LONG s_devlost_sim; /* 1 = der gemeldete Verlust ist der kuenstliche */
static int devlost_test_hit(void)
{
    static ULONGLONG t0;
    int s = sb_crash_gpu_lost_test();
    if (s <= 0) { return 0; }
    if (!t0) { t0 = GetTickCount64(); }
    if (GetTickCount64() - t0 < (ULONGLONG)s * 1000u) { return 0; }
    InterlockedExchange(&s_devlost_sim, 1);
    return 1;
}

/* W516 ISSUE-114: Grafikgeraet verloren (Present meldet DXGI_ERROR_DEVICE_REMOVED/RESET). Bisher nur eine Logzeile
 * und ExitProcess(7) - fuer den Spieler "Spiel schliesst sich", ohne Bericht. Jetzt: Grund loggen
 * (GetDeviceRemovedReason), fataler Bericht im Crash-Ordner (Launcher: "The last session crashed" + Meldung zu
 * Exitcode 16), dann Ende. Ein neues Geraet samt aller Ressourcen anzulegen ist in diesem Renderer nicht
 * machbar (Texturen/RTs/Shader/Zustands-Caches in ~40 Modulen, Spiel-Zustand haengt an den Objekten, BERICHT_M2
 * W516). Nur der erste Aufrufer schreibt; weitere Threads warten auf dessen Ende. */
void sb_render_device_lost(const char *where, long hr)
{
    static volatile LONG once;
    char reason[320], detail[2400], gd[700];
    long why;
    int sim = s_devlost_sim != 0;
    if (InterlockedExchange(&once, 1)) {
        Sleep(30000);
        ExitProcess(SB_EXIT_GPU_LOST);
    }
    if (sim) { OutputDebugStringA("W516 gpu_lost_test: simulated device removal\n"); } /* TEST: VEH-Debug-Text (wie #114) */
    why = sb_render_device_reason();
    sb_gpudiag_format(1, gd, (int)sizeof gd); /* W707: letzte GPU-Arbeit (Muster, Phase, Bildabstaende, Shader/Upload) */
    HLOG_E("render: Device verloren (hr=0x%lX %s, Grund=0x%lX %s, Ort=%s, Bild=%u%s)", hr, sb_render_hr_name(hr),
           why, sb_render_hr_name(why), where ? where : "?", hooks_frame_count(), sim ? ", TEST gpu_lost_test" : "");
    HLOG_E("render: GPU zuletzt - %s", gd);
    hlog_flush();
    _snprintf_s(reason, sizeof reason, _TRUNCATE, "GPU device lost at %s: %s (0x%08lX), removed reason %s (0x%08lX)%s",
                where ? where : "?", sb_render_hr_name(hr), hr, sb_render_hr_name(why), why,
                sim ? " [TEST gpu_lost_test]" : "");
    _snprintf_s(detail, sizeof detail, _TRUNCATE,
                "SB-GPU-LOST: %s\r\n"
                "frame: %u, backbuffer %ux%u, interp: %s, feedback clip active: %d\r\n"
                "last GPU work: %s\r\n"
                "(pattern: hang = the last frame took >= 1.5 s before the loss - the GPU stopped responding, typical for a\r\n"
                " driver timeout (TDR); shader/upload = a new shader compile or a big texture upload within 2 s before;\r\n"
                " sudden = no warning sign - driver error or an outside cause)\r\n"
                "\r\nThe graphics driver removed or reset the GPU device while the game was running. The game cannot\r\n"
                "continue on a lost device and closed itself (exit code %d).\r\n"
                "Typical causes: a driver timeout after the GPU stopped responding (TDR), a driver crash or update,\r\n"
                "an unstable GPU overclock or undervolt, or the GPU running out of video memory.\r\n",
                reason, hooks_frame_count(), g_bb_w, g_bb_h, g_swap_res ? "offscreen" : "off", sb_clip_active(), gd,
                SB_EXIT_GPU_LOST);
    sb_crash_tel_gpu(hr, why); /* W522: Datensatz fuer den Netzbericht (nur mit Zustimmung) */
    sb_crash_gpu_lost(reason, detail);
    hlog_flush();
    ExitProcess(SB_EXIT_GPU_LOST);
}

/* W508 CHATBAR: Sind in diesem Bild schwarze Seitenbalken zu sehen? Balken entstehen (a) im 2D-Bild ohne 3D-Draws
 * (aspect_mode, sb_aspect_bars: Menues, Lobby, Filme) und (b) dauerhaft, wenn die Randmaske ausserhalb der Box
 * schwaerzt (LoC 16:9 immer, sonst edge_mode > 0, render_edge.c). Bei 4:3 mit edge_mode 0 fuellt das 3D-Bild im
 * Match die Breite (Hor+) - dann keine Balken. Damit der Chat nicht springt, wechselt der 2D-Zustand erst nach
 * SIDE_BARS_HYST Bildern in Folge. Render-Thread (Present). */
#define SIDE_BARS_HYST 20
static int s_side2d = 1, s_side_run;
static void side_bars_track(int had3d)
{
    int want = had3d ? 0 : 1;
    if (want == s_side2d) { s_side_run = 0; return; }
    if (++s_side_run >= SIDE_BARS_HYST) { s_side2d = want; s_side_run = 0; }
}
int sb_aspect_side_bars(void)
{
    unsigned bx, by, bw, bh;
    sb_aspect_box(&bx, &by, &bw, &bh);
    if (bx == 0u || bw >= g_bb_w) { return 0; } /* Letterbox oder Vollbild */
    if (g_loc_wide || g_cfg.edge_mode > 0) { return 1; }
    return g_cfg.aspect_mode && s_side2d;
}

/* ASPECT (W18, Regel S3.10 "nie strecken"): zentriertes Rechteck im
 * Backbuffer, das das Spiel-Seitenverhaeltnis (fest 640x480 = 4:3, z.B.
 * 1440x1080 auf 2560x1080) unverzerrt traegt. 2D (RHW) wird dorthin
 * abgebildet (s. sb_im_submit), die Raender bleiben schwarz
 * (sb_aspect_bars). 3D bleibt Hor+ (Vollbild). Fest 4:3 (kein
 * Viewport-Folgen): das Spiel schaltet den Viewport pro Draw um
 * (1.0/1.213/1.333, s. aspect-Log) - Balken daraus wuerden flackern
 * und Inhalt fressen; 2D lebt immer im 640x480-Framebuffer. */
void sb_aspect_box(unsigned *bx, unsigned *by, unsigned *bw, unsigned *bh)
{
    float ga = g_game_disp_aspect, ba; /* W326: SB 640/480, LoC 16:9 nativ */
    ba = (float)g_bb_w / (float)(g_bb_h ? g_bb_h : 1);
    if (ga >= ba) { /* Letterbox (oder Vollbild bei Gleichheit) */
        *bw = g_bb_w;
        *bh = (unsigned)((float)g_bb_w / ga + 0.5f);
        if (*bh < 1) { *bh = 1; }
        if (*bh > g_bb_h) { *bh = g_bb_h; }
        *bx = 0;
        *by = (g_bb_h - *bh) / 2;
    } else { /* Pillarbox */
        *bh = g_bb_h;
        *bw = (unsigned)((float)g_bb_h * ga + 0.5f);
        if (*bw < 1) { *bw = 1; }
        if (*bw > g_bb_w) { *bw = g_bb_w; }
        *bx = (g_bb_w - *bw) / 2;
        *by = 0;
    }
    { /* Box-Wechsel einmal loggen (Phase/Seitenverhaeltnis im Blick). */
        static unsigned lbx, lby, lbw, lbh;
        static int have;
        if (!have || lbx != *bx || lby != *by || lbw != *bw || lbh != *bh) {
            have = 1; lbx = *bx; lby = *by; lbw = *bw; lbh = *bh;
            HLOG_I("render: aspect2d box %ux%u@%u,%u (Spiel=%.3f, %s)",
                   *bw, *bh, *bx, *by, ga,
                   (ga < ba) ? "Pillarbox" : ((ga > ba) ? "Letterbox" : "Vollbild"));
        }
    }
}

/* ASPECT (W18): schwarze Balken ausserhalb der Spiel-Aspect-Box, direkt
 * per IM-Pipeline (Identity-MVP, Schwarz, Blend aus, kein Tiefentest).
 * Hinterlaesst keinen Zustand: Blend wird restauriert, der VB-Ring
 * fortgesetzt. Zwei Malstellen: nach TARGET-Clear (danach uebermalen
 * 3D-Draws der Mission die Balken korrekt) und vor Present/Screenshot
 * bei Frames ohne 3D-Draws (der Film hat kein Target-Clear). */
static void sb_aspect_bars(void)
{
    unsigned bx, by, bw, bh;
    im_vertex_t v[24];
    unsigned nv = 0, i;
    D3D11_MAPPED_SUBRESOURCE map;
    unsigned start = 0, stride = sizeof(im_vertex_t), offset = 0;
    ID3D11ShaderResourceView *nullsrv = NULL;
    unsigned sbon = 0, sbs = 5, sbd = 6;
    float *m;
    unsigned k;
    HRESULT hr;
    if (!g_im_ready || !g_dev) {
        return;
    }
    sb_aspect_box(&bx, &by, &bw, &bh);
    if (bw >= g_bb_w && bh >= g_bb_h) {
        return; /* Vollbild: keine Balken */
    }
    for (i = 0; i < 4; i++) {
        unsigned x0, y0, x1, y1; /* Balken-Rechteck in BB-Pixeln */
        float nx0, ny0, nx1, ny1; /* dasselbe in NDC */
        unsigned r;
        static const float cx[6] = { 0, 1, 1, 0, 1, 0 };
        static const float cy[6] = { 0, 0, 1, 0, 1, 1 };
        if (i == 0) { x0 = 0; x1 = bx; y0 = 0; y1 = g_bb_h; }
        else if (i == 1) { x0 = bx + bw; x1 = g_bb_w; y0 = 0; y1 = g_bb_h; }
        else if (i == 2) { x0 = bx; x1 = bx + bw; y0 = 0; y1 = by; }
        else { x0 = bx; x1 = bx + bw; y0 = by + bh; y1 = g_bb_h; }
        if (x1 <= x0 || y1 <= y0) {
            continue;
        }
        nx0 = (float)x0 / (float)g_bb_w * 2.0f - 1.0f;
        nx1 = (float)x1 / (float)g_bb_w * 2.0f - 1.0f;
        ny0 = 1.0f - (float)y0 / (float)g_bb_h * 2.0f;
        ny1 = 1.0f - (float)y1 / (float)g_bb_h * 2.0f;
        for (r = 0; r < 6; r++) {
            im_vertex_t *p = &v[nv++];
            p->pos[0] = cx[r] ? nx1 : nx0;
            p->pos[1] = cy[r] ? ny1 : ny0;
            p->pos[2] = 0.0f;
            p->pos[3] = 1.0f;
            p->col[0] = p->col[1] = p->col[2] = 0.0f;
            p->col[3] = 1.0f;
            p->uv[0] = p->uv[1] = 0.0f;
        }
    }
    if (nv == 0) {
        return;
    }
    if (g_cfg.im_ring && g_im_vb_pos + nv <= IM_VB_MAX) {
        hr = ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_im_vb, 0,
                                     g_im_vb_pos ? D3D11_MAP_WRITE_NO_OVERWRITE
                                                 : D3D11_MAP_WRITE_DISCARD,
                                     0, &map);
    } else {
        g_im_vb_pos = 0;
        hr = ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_im_vb, 0,
                                     D3D11_MAP_WRITE_DISCARD, 0, &map);
    }
    if (FAILED(hr)) {
        return;
    }
    start = g_im_vb_pos;
    memcpy((im_vertex_t *)map.pData + start, v, nv * sizeof v[0]);
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_im_vb, 0);
    g_im_vb_pos = g_cfg.im_ring ? start + nv : 0;
    hr = ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_im_cb, 0,
                                 D3D11_MAP_WRITE_DISCARD, 0, &map);
    if (FAILED(hr)) {
        return;
    }
    /* Identity-MVP (Positionen sind bereits NDC), keine Textur. */
    m = (float *)map.pData;
    for (k = 0; k < 16; k++) { m[k] = (k % 5 == 0) ? 1.0f : 0.0f; }
    *(unsigned *)((unsigned char *)map.pData + 64) = 0;
    memset((unsigned char *)map.pData + 68, 0, 12); /* W678: Korn-Felder des IM-VS (render_interp_grain.h) = 0 */
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_im_cb, 0);
    sb_render_blend_state(&sbon, &sbs, &sbd);
    rs_bars = 1; /* W33: Balken immer deckend (Spiel-Maske gilt nicht) */
    sb_render_blend(27, 0);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, g_im_ds_off, 0);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, g_im_layout);
    ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, &g_im_vb, &stride,
                                           &offset);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx,
        D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_im_vs, NULL, 0);
    ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 0, 1, &g_im_cb);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_im_ps, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 0, 1, &g_im_cb);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &nullsrv);
    if (g_ip_recording) { /* FPS-INTERP (W69): Balken-Draw aufzeichnen */
        float idm[16];
        for (k = 0; k < 16; k++) { idm[k] = (k % 5 == 0) ? 1.0f : 0.0f; }
        sb_interp_rec_draw(v, nv, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, idm, 0, 0, 0xBA125u, 0, 0xFFFFFFFFu);
    }
    WD_CALL("draw_bars", g_ctx, ID3D11DeviceContext_Draw(g_ctx, nv, start));
    rs_bars = 0; /* W33 */
    sb_render_blend(27, (int)sbon);
    sb_render_blend(19, (int)sbs);
    sb_render_blend(20, (int)sbd);
}

const sb_eye *sb_render_eye(int idx)
{
    if (idx < 0 || idx > 1) {
        return NULL;
    }
    return &g_rig[idx];
}

unsigned sb_render_backbuffer_w(void)
{
    return g_bb_w;
}

unsigned sb_render_backbuffer_h(void)
{
    return g_bb_h;
}

/* Screenshot: Backbuffer -> Staging -> 32-bit-BMP (BGRA, R<->B-Tausch).
 * Pfad: shot_<frame>.bmp im Arbeitsverzeichnis. */
/* JPG via WIC (in Windows enthalten, keine Fremd-Lib): ~0,4 MB statt
 * ~11 MB BMP bei 2560x1080. bgr = 24-bit BGR, top-down. */
static int sb_write_jpg_w(const WCHAR *wpath, const unsigned char *bgr, unsigned w, unsigned h);
static int sb_write_jpg(const char *path, const unsigned char *bgr,
                        unsigned w, unsigned h)
{
    WCHAR wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
    return sb_write_jpg_w(wpath, bgr, w, h);
}
/* W357: Pfad als UTF-16 (Fotoordner ist UTF-8); sonst wie bisher. Auch aus einem eigenen Thread (COM MTA). */
static int sb_write_jpg_w(const WCHAR *wpath, const unsigned char *bgr, unsigned w, unsigned h)
{
    IWICImagingFactory *fac = NULL;
    IWICStream *st = NULL;
    IWICBitmapEncoder *enc = NULL;
    IWICBitmapFrameEncode *fr = NULL;
    IPropertyBag2 *props = NULL;
    WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR;
    HRESULT hr;
    int ok = 0;
    CoInitializeEx(NULL, COINIT_MULTITHREADED); /* S_FALSE/CHANGED_MODE ok */
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL,
                          CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                          (void **)&fac);
    if (FAILED(hr)) goto done;
    hr = IWICImagingFactory_CreateStream(fac, &st);
    if (FAILED(hr)) goto done;
    hr = IWICStream_InitializeFromFilename(st, wpath, GENERIC_WRITE);
    if (FAILED(hr)) goto done;
    hr = IWICImagingFactory_CreateEncoder(fac, &GUID_ContainerFormatJpeg,
                                          NULL, &enc);
    if (FAILED(hr)) goto done;
    hr = IWICBitmapEncoder_Initialize(enc, (IStream *)st,
                                      WICBitmapEncoderNoCache);
    if (FAILED(hr)) goto done;
    hr = IWICBitmapEncoder_CreateNewFrame(enc, &fr, &props);
    if (FAILED(hr)) goto done;
    if (props) {
        PROPBAG2 opt;
        VARIANT v;
        memset(&opt, 0, sizeof opt);
        opt.pstrName = L"ImageQuality";
        VariantInit(&v);
        v.vt = VT_R4;
        v.fltVal = 0.85f;
        IPropertyBag2_Write(props, 1, &opt, &v);
    }
    hr = IWICBitmapFrameEncode_Initialize(fr, props);
    if (FAILED(hr)) goto done;
    hr = IWICBitmapFrameEncode_SetSize(fr, w, h);
    if (FAILED(hr)) goto done;
    hr = IWICBitmapFrameEncode_SetPixelFormat(fr, &pf);
    if (FAILED(hr)) goto done;
    hr = IWICBitmapFrameEncode_WritePixels(fr, h, w * 3, w * 3 * h,
                                           (BYTE *)bgr);
    if (FAILED(hr)) goto done;
    hr = IWICBitmapFrameEncode_Commit(fr);
    if (FAILED(hr)) goto done;
    hr = IWICBitmapEncoder_Commit(enc);
    ok = SUCCEEDED(hr);
done:
    if (!ok) {
        HLOG_W("shot: JPG-Encode fehlgeschlagen (hr=0x%lX)", (long)hr);
    }
    if (props) IPropertyBag2_Release(props);
    if (fr) IWICBitmapFrameEncode_Release(fr);
    if (enc) IWICBitmapEncoder_Release(enc);
    if (st) IWICStream_Release(st);
    if (fac) IWICImagingFactory_Release(fac);
    return ok;
}

int sb_render_write_jpg(const char *path, const unsigned char *bgr,
                        unsigned w, unsigned h)
{
    return sb_write_jpg(path, bgr, w, h);
}

static void sb_render_screenshot_ex(unsigned frame, const char *name, ID3D11Resource *src);
static void sb_render_screenshot(unsigned frame)
{
    sb_render_screenshot_ex(frame, NULL, NULL);
    if (g_cfg.shfx_ab && g_cfg.shfx_ab != 8 && g_cfg.shfx_ab != 9) { /* DIAG(SHADE-FX,W121): dasselbe Bild + Cockpit-Nachbearbeitung (W580: nicht im SB-Tripel; W615: nicht im Modern-Paar) */
        char nm[32];
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "shot_%06u", frame);
        sb_shfx_ab_shot(nm);
    }
    if (g_cfg.edge_ab) { /* DIAG(EDGE-MODE,W107) */
        char nm[32];
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "shot_%06u", frame);
        sb_edge_ab_shots(nm, NULL);
    }
}

/* FPS-INTERP (W69): Bild (src, NULL = Spiel-Backbuffer) als
 * shots/<name>.<jpg|bmp> (Zwischenbilder, Bildfolgen). */
void sb_render_shot_name(const char *name, ID3D11Resource *src)
{
    sb_render_screenshot_ex(g_present_no, name, src);
}

static void sb_render_screenshot_ex(unsigned frame, const char *name, ID3D11Resource *src)
{
    ID3D11Resource *res = NULL;
    ID3D11Texture2D *stg = NULL;
    D3D11_TEXTURE2D_DESC dd;
    D3D11_MAPPED_SUBRESOURCE map;
    HRESULT hr;
    int jpg = g_cfg.screenshot_jpg;
    /* RTV-Resource (GetBuffer(0) rotiert nach Present und zeigt evtl.
     * den falschen Buffer). */
    if (src) {
        res = src;
        ID3D11Resource_AddRef(res);
    } else {
        ID3D11RenderTargetView_GetResource(g_rtv, &res);
    }
    if (!res) {
        HLOG_W("shot: RTV-Resource fehlt");
        return;
    }
    memset(&dd, 0, sizeof dd);
    dd.Width = g_bb_w;
    dd.Height = g_bb_h;
    dd.MipLevels = 1;
    dd.ArraySize = 1;
    dd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    dd.SampleDesc.Count = 1;
    dd.Usage = D3D11_USAGE_STAGING;
    dd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &stg);
    if (FAILED(hr)) {
        HLOG_W("shot: Staging fehlgeschlagen");
        ID3D11Resource_Release(res);
        return;
    }
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)stg, res);
    ID3D11Resource_Release(res);
    hr = ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)stg, 0,
                                 D3D11_MAP_READ, 0, &map);
    if (FAILED(hr)) {
        HLOG_W("shot: Map fehlgeschlagen");
        ID3D11Texture2D_Release(stg);
        return;
    }
    {
        unsigned bpp = jpg ? 3u : 4u;
        unsigned row_bytes = dd.Width * bpp;
        unsigned img_bytes = row_bytes * dd.Height;
        unsigned char *px;
        unsigned y;
        char path[600];
        int ok = 0;
        if (name) {
            sprintf_s(path, sizeof path, "%s/shots/%s.%s", hcfg_out_dir(),
                      name, jpg ? "jpg" : "bmp");
        } else {
            sprintf_s(path, sizeof path, "%s/shots/shot_%06u.%s", hcfg_out_dir(),
                      frame, jpg ? "jpg" : "bmp");
        }
        px = (unsigned char *)malloc(img_bytes);
        if (!px) {
            ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)stg, 0);
            ID3D11Texture2D_Release(stg);
            return;
        }
        /* RGBA -> BGR(A); JPG top-down, BMP bottom-up. */
        for (y = 0; y < dd.Height; y++) {
            unsigned sy = jpg ? y : (dd.Height - 1 - y);
            unsigned char *src = (unsigned char *)map.pData + sy * map.RowPitch;
            unsigned char *dst = px + y * row_bytes;
            unsigned x;
            for (x = 0; x < dd.Width; x++) {
                dst[x * bpp + 0] = src[x * 4 + 2];
                dst[x * bpp + 1] = src[x * 4 + 1];
                dst[x * bpp + 2] = src[x * 4 + 0];
                if (!jpg) {
                    dst[x * 4 + 3] = 0xFF;
                }
            }
        }
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)stg, 0);
        ID3D11Texture2D_Release(stg);
        if (jpg) {
            ok = sb_write_jpg(path, px, dd.Width, dd.Height);
        } else {
            unsigned char hdr[54];
            FILE *f;
            memset(hdr, 0, sizeof hdr);
            hdr[0] = 'B';
            hdr[1] = 'M';
            *(unsigned *)(hdr + 2) = 54 + img_bytes;
            *(unsigned *)(hdr + 10) = 54;
            *(unsigned *)(hdr + 14) = 40;
            *(unsigned *)(hdr + 18) = dd.Width;
            *(unsigned *)(hdr + 22) = dd.Height;
            *(unsigned short *)(hdr + 26) = 1;
            *(unsigned short *)(hdr + 28) = 32;
            if (fopen_s(&f, path, "wb") == 0 && f) {
                fwrite(hdr, 1, sizeof hdr, f);
                fwrite(px, 1, img_bytes, f);
                fclose(f);
                ok = 1;
            }
        }
        if (ok) {
            HLOG_I("shot: %s (%ux%u) texd=%u notex=%u stage0=0x%X", path,
                   dd.Width, dd.Height, g_im_texd, g_im_notex, sb_tex_xptr());
        } else {
            HLOG_W("shot: Schreiben fehlgeschlagen (%s)", path);
        }
        free(px);
    }
}
