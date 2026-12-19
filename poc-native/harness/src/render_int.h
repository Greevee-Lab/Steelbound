/* render_int.h - interner Header des D3D11-Renderers (W68 SPLIT).
 * Gemeinsame Includes/Konstanten, Typen und die zwischen d3d11_render.c
 * (Fenster/Device/Context-Lock/Present/Aspect/Screenshot), render_im.c
 * (IM-/VB-Draw-Aufzeichnung + Submit), render_shader.c (IM-Pipeline,
 * VSH-Analyse), render_state.c (RenderState-Spiegel, Blend/ColorMask/
 * Stencil), render_rtt.c (Render-to-Texture) und render_diag.c (M3D-
 * Zensus, Drawdrop) geteilten Globals/Funktionen. Nur von diesen
 * Modulen einzubinden. */
#ifndef RENDER_INT_H
#define RENDER_INT_H
#define COBJMACROS /* ID3D11Device_* etc. als C-Makros */
#include "d3d11_render.h"
#include "sb_profile.h" /* W229 SBA() */
#include "sb_tex.h"
#include "hlog.h"
#include "hcfg.h"
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <mmsystem.h>
#include <wincodec.h>
#include <string.h>
#include <stdio.h>
#include <d3d11_1.h>
#include "render_dsc.h" /* W253 DRAW-OPT: Zustands-Cache/Zaehler des Immediate-Contexts */
#include "render_scopy_rule.h" /* W642 RAIN-DROPS: Regel der Selbst-Sampling-Kopie */

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "winmm.lib")

/* Interne Clear-Bits der D3D11-Operationen (Werte wie PC-D3D8: TARGET=1,
 * ZBUFFER=2, STENCIL=4). Achtung: das sind NICHT die Xbox-Werte, die das
 * Spiel an D3DDevice_Clear uebergibt (s. XBX_CLEAR_*); clear_xbflags=0
 * (alt) wertet die Spiel-Flags trotzdem direkt mit diesen Bits aus. */
#define XB_CLEAR_TARGET 0x1u
#define XB_CLEAR_ZBUFFER 0x2u
#define XB_CLEAR_STENCIL 0x4u
/* W177 CLEAR-FLAGS: Xbox-D3DDevice_Clear-Flags, belegt aus der eigenen
 * Disassembly der XBE (D3DDevice_Clear 0x20DF80): Bits 0xF0 = Farbkanaele
 * R/G/B/A (0x10/0x20/0x40/0x80; nur dann wird die Farbe ins RT-Format
 * gewandelt), Bit 0x1 = Tiefe (Z-Wert je Tiefenformat), Bit 0x2 = Stencil;
 * ohne Tiefenpuffer werden 0x1|0x2 gestrichen; die Flags gehen unveraendert
 * in NV2A-Methode 0x1D94 (CLEAR_SURFACE). */
#define XBX_CLEAR_TARGET 0xF0u
#define XBX_CLEAR_ZBUFFER 0x1u
#define XBX_CLEAR_STENCIL 0x2u
/* Spiel-Flags -> interne Bits (clear_xbflags=1: Xbox-Werte, 0: alt/direkt). */
unsigned sb_clear_eff(unsigned xflags);

/* RTT (W23): Offscreen-Render-Targets des Spiels (SetRenderTarget 0x20E370).
 * Notiz (surf/data/Dims) immer, D3D11-Objekte + Umleitung nur bei rtt=1. */
#define RTT_MAX 64
typedef struct {
    unsigned surf;
    unsigned data;
    unsigned w, h;      /* Xbox-Groesse (logisch: NDC-/Texel-Abbildung, Spiel-Viewport) */
    unsigned pw, ph;    /* W88 RENDER-RES: D3D11-Groesse (w*rt_scale bzw. w) */
    ID3D11Texture2D *tex;
    ID3D11RenderTargetView *rtv;
    ID3D11ShaderResourceView *srv;
    ID3D11DepthStencilView *dsv;
    unsigned draws, clears;
    unsigned nlog;
    unsigned vpw, vph, vpseen;
    unsigned clr, clrflags;
    unsigned dumpf;
    unsigned fprim, fn, frhw, fxptr;
    /* RENDER-QA3 (W100, shade_shadow): Eintrag ist eine Xbox-Tiefenflaeche
     * (Schattenpuffer, Format 0x2A..0x31), Tiefe zusaetzlich als SRV. */
    int isdepth;
    ID3D11ShaderResourceView *dsrv;
    float zscale;       /* Viewport-z-Skala des Tiefenpasses (VS c[-38].z) */
    /* FIX(FX-HOLE,W106, rtt_selfcopy): Selbst-Sampling liest eine Kopie
     * (Ring aus RTT_SCOPY Texturen, Kopie nur nach fremden Schreibzugriffen). */
    unsigned wgen;      /* Schreib-Generation (Draws/Clears ausser Kopie-Lesern) */
    unsigned cgen;      /* wgen zum Zeitpunkt der letzten Kopie (+1, 0 = keine) */
    unsigned cring;     /* aktueller Ring-Index */
    /* FIX(RAIN-DROPS,W642, rtt_selfcopy_seq): Rechteck (physische Pixel), in das Kopie-Leser seit der letzten Kopie
     * geschrieben haben; der naechste Leser, der es abtastet, bekommt es vorher nachkopiert (render_scopy_rule.h). */
    scopy_box_t dbox;
    ID3D11Texture2D *ctex[3];
    ID3D11ShaderResourceView *csrv[3];
    /* FIX(MAP-RETRY,W124): letzter SetRenderTarget-Frame (+1, 0 =
     * nie) und Veraltet-Markierung (Datenadresse freigegeben/neu vergeben). */
    unsigned lastset;
    int stale;
    int aak;            /* W592 EDGE-AA: AA-Art (AA_K_WORLD = Welt-/Monitor-RT, MSAA-/aa_ss-faehig; 0 = nie) */
} rtt_entry_t;
#define RTT_SCOPY 3u

typedef struct {
    float pos[4], col[4], uv[2];
} im_vertex_t;
/* W290: REPLAY-Schriftzug/Spiel-Logo auslassen (render_mfx.c; 1 = Draw auslassen) */
int sb_rpf_skip(unsigned xptr, const im_vertex_t *v, unsigned n);

#define IM_VB_MAX 65536

/* VSH2D (W38): analysiertes Vertex-Shader-Programm (render_shader.c). */
typedef struct {
    unsigned handle;    /* VS-Handle (Heap-Adresse, lauf-spezifisch) */
    unsigned hash;      /* FNV-1a ueber Slot-Worte (lauf-uebergreifend) */
    unsigned nslots;
    unsigned chk0, chk1; /* Rekreations-Wache: Progsize + Slot0-Wort1 */
    int kind;           /* 0 = alter Pfad, 1 = P1 (oPos=v0), 2 = P2 (DP4+Tail) */
    unsigned rowe;      /* P2: DP4-Zeilen Encoding E..E+3 (= Spiegel-Index) */
    int zadd;           /* P2: oPos.z zusaetzlich + cK.z */
    unsigned zadde;     /* P2: dessen Encoding */
    int zaddc;          /* W563 LOC-LIGHTS: Komponente von cK, die auf oPos.z kommt (2 = z wie bisher; LoC-Effekte: 0 = x) */
    int p2x;            /* W563 LOC-LIGHTS: P2-Rechnung nur mit LoC-Erweiterung erkannt (kind bleibt 0); render_im.c nutzt sie
                         * nur fuer IM-Draws, die der alte Pfad als Bildschirmpixel (rhw) nahm: LoC-Effekt-Sprites */
    int od0;            /* W50 WASH: oD0-Quellregister (v-N, -1 = unbekannt/kein MOV) */
    int ot0;            /* W90 FX-ORIG: oT0-Quellregister (MOV vN -> oT0, -1 = unbekannt) */
    int ot0i;           /* W84 TERRAIN-UV: oT0-Quellregister ueber ILU-MOV (gepaarter Slot 'MOV Rn.w, c1 : MOV oT0, vN', Licht-Programme), -1 = keins */
    int ui2d;           /* W518 ISSUE111: 1 = einziger oPos-Schrieb 'MAD oPos, v0, cS, Rt' mit 'MOV Rt, cO' davor (nur Skala/Versatz,
                         * keine Matrix = Bildschirm-Programm, LoC-UI); kind bleibt 0 */
    unsigned ui2d_cs, ui2d_co; /* W546 (#137): Spiegel-Indizes von cS/cO (nur mit ui2d) */
} vsh_prog_t;
/* W546 (#137): Skala cS und Versatz cO eines ui2d-Programms aus dem Konstanten-Spiegel (SEH). 1 = ok. */
int vsh_read_ui2d(const vsh_prog_t *vp, float cs[4], float co[4]);

/* MISSION3D-Zensus (W25, render_diag.c). */
#define M3D_SCENE_ADDR SBA(0x6B96DCu)
#define M3D_MLOOP_ADDR SBA(0x356F58u)
#define M3D_MAXFRAMES 6u
#define M3D_MAXDRAWS 1600u
#define M3D_MAXQ 1664u
#define M3D_VTONLINE_ADDR SBA(0x53831Cu) /* u32, 1 = Mech online (nach START, Master-Messung V_MOMs1) */

/* DIAG(TEX3D,W31): Pixelshader-/Combiner-Stand (hooks_d3d.c). */
extern unsigned g_im_pshader, g_npshader;
extern unsigned g_tss_n, g_tss_a, g_tss_b, g_tss_c;

/* Oeffentliche Globals aus d3d11_render.c (dort definiert). */
extern unsigned g_present_no; /* DIAG: letztes Present (global f. TEX-Throttle) */
extern int g_fix_blend; /* W2B-FIX: scoped Blend-Off aktiv (Save/Restore) */

/* ---- Geteilte Globals (vorher static) ---- */
extern ID3D11Device *g_dev;
extern ID3D11DeviceContext *g_ctx;
extern unsigned g_im_vb_pos;
extern unsigned g_im_frame_draws;
extern ID3D11RenderTargetView *g_rtv;
extern ID3D11DepthStencilView *g_dsv;
extern ID3D11ShaderResourceView *g_bb_dsrv; /* W131 SHADER-OPT2 */
extern ID3D11RasterizerState *g_rs_norm;
extern ID3D11RasterizerState *g_rs_scis;
extern unsigned g_bb_w, g_bb_h;
extern sb_mat4 g_view, g_proj_game, g_world[4];
extern sb_viewport g_vp_game;
extern sb_eye g_rig[2];
extern unsigned g_last_clear, g_last_clear_flags;
extern int g_submit_vb;
extern unsigned g_im_draws, g_im_vdata, g_im_prim_hist[16];
extern unsigned g_im_tris, g_im_rhw, g_im_3d;
extern unsigned g_im_texd, g_im_notex;
extern unsigned g_im_shader;
extern ID3D11VertexShader *g_im_vs;
extern ID3D11PixelShader *g_im_ps;
extern ID3D11InputLayout *g_im_layout;
extern ID3D11Buffer *g_im_vb, *g_im_cb;
extern ID3D11DepthStencilState *g_im_ds_off, *g_im_ds_on;
extern unsigned g_im_submits;
extern int g_im_ready;
extern unsigned rs_cmask;
extern unsigned rs_dmask;
extern unsigned rs_st_enable;
extern unsigned rs_st_func;
extern int rs_bars;
extern rtt_entry_t g_rtt[RTT_MAX];
extern int g_rtt_n;
extern int g_rtt_bound;
extern int g_rtt_dummy;
extern unsigned g_rtt_zsurf; /* W313 P2-ZTEST */
extern unsigned m3d_nframes;
extern int m3d_on;
extern unsigned m3d_ndraw;
extern unsigned m3d_nskip;
void sbar_probe_after(int rhw, unsigned nout); /* DIAG(W98) */ /* DIAG(W98): uebersprungene Zensus-Draws */
extern unsigned g_sub_xptr, g_sub_tex;
extern unsigned g_shot_census;
extern unsigned m3d_zenable;
extern volatile int g_fx_census_req; /* DIAG(FX-HOLE,W106) */
extern ID3D11Query *m3d_q[M3D_MAXQ];
extern unsigned m3d_qdraw[M3D_MAXQ];
extern unsigned m3d_nq;

/* ---- Modulgrenzen-Funktionen (vorher static) ---- */
void sb_ctx_enter(void);
void sb_ctx_leave(void);
/* PERF(PERF-FIX,W138) present_decouple: Present-Takt-Thread (render_interp.c) */
int sb_ctx_release_all(void);    /* W138: ctx_lock fuer reine Device-Arbeit ganz abgeben (nur mit Takt-Thread), Rueckgabe fuer sb_ctx_reacquire */
void sb_ctx_reacquire(int r);
void sb_ctx_yield(void);          /* lange Warteschleifen unter ctx_lock: Sperre an den Takt-Thread abgeben */
extern volatile LONG g_pd_want;   /* Takt-Thread will ctx_lock */
extern volatile DWORD g_pd_tid;   /* Tid des Takt-Threads (0 = keiner) */
extern LONGLONG g_pd_last_q;      /* letztes echtes Present (QPC, unter ctx_lock) */
/* DIAG(PERF-WARM,W139) warm_diag=1: CPU-Zeit je D3D-Context-Aufruf (render_warm.c) */
LONGLONG sb_wd_q(void);
void sb_wd_end(LONGLONG q0, const char *site, ID3D11DeviceContext *c);
/* PERF(PERF-WARM,W139) warm_shaders: Shader-Cache vorab laden/anlegen (render_warm.c) */
void sb_warm_start(void);
int sb_warm_blob(const char *path, HRESULT(WINAPI *cb)(SIZE_T, ID3DBlob **), ID3DBlob **out);
HRESULT sb_warm_create_vs(const void *d, SIZE_T n, ID3D11VertexShader **out);
HRESULT sb_warm_create_ps(const void *d, SIZE_T n, ID3D11PixelShader **out);
void sb_warm_stat_log(void);
void sb_warm_gpu_start(void);                 /* W139 warm_gpu */
void sb_interp_prealloc(void);                /* W139 warm_vbpre (render_interp.c) */
void sb_warm_note_game_present(LONGLONG q);
void sb_warm_gpu_step(LONGLONG now);
#define WD_CALL(site, c, ...) do { LONGLONG wd_q_ = g_cfg.warm_diag ? sb_wd_q() : 0; __VA_ARGS__;                                    if (wd_q_) { sb_wd_end(wd_q_, (site), (c)); } } while (0)
extern int g_phud_src;            /* perf_trace: Quelle des laufenden Presents (0 Spiel, 1 Takt, 2 Wiederholung) */
int sb_render_present_hold(void); /* letztes Bild erneut zeigen (unter ctx_lock) */
void sb_pd_start(void);           /* Takt-Thread einmalig starten (Spiel-Thread) */
int sb_render_offscreen(void);     /* 1 = FPS-INTERP-Offscreen-BB (d3d11_render.c) */
int sb_pd_on(void);               /* 1 = Takt-Thread fuehrt den Bildtakt (Echtzeit, Offscreen-BB) */
void sb_aspect_box(unsigned *bx, unsigned *by, unsigned *bw, unsigned *bh);
int sb_aspect_side_bars(void); /* W508 CHATBAR: 1 = schwarze Seitenbalken in diesem Bild (Pillarbox, 2D oder Randmaske) */
/* W277 LOC-DISC: Framebuffer-Groesse des Spiels fuer die 2D-Abbildung (RHW) in die
 * 4:3-Box. SB: fest 640x480; LoC: 720x480 aus CreateDevice (Xbox gibt 720x480 auf
 * 4:3 aus -> nicht-quadratische Pixel, Breite 720 fuellt die 4:3-Box). */
extern unsigned g_game_fb_w, g_game_fb_h;
/* W326 LOC-WIDE: Anzeige-Seitenverhaeltnis des Spielbilds (Aspect-Box, Hor+-Basis). SB fest
 * 640/480; LoC 16/9, wenn das Spiel D3DPRESENTFLAG_WIDESCREEN setzt (loc_widescreen). */
extern float g_game_disp_aspect;
/* W326: 1 = LoC im nativen 16:9-Modus (Raender hart schwarz, kein Hor+ zusaetzlich); SB immer 0. */
extern int g_loc_wide;
/* W326: horizontaler Supersampling-Faktor des LoC-Xbox-Backbuffers (2 bei MultiSampleType 0x41121,
 * 1 bei 1280x720); SB ungenutzt. */
extern unsigned g_loc_ss;
void sb_im_submit(void);
void sb_im_init(void);
const vsh_prog_t *vsh_program(unsigned handle);
int vsh_read_mat(const vsh_prog_t *vp, float m[4][4], float zadd[4]);
float vsh_rcc(float x);
void rs_apply_states(int rhw);
int rtt_active(void);
/* FX-ORIG (W90, render_fx.c): NV-RenderState-Spiegel + Effekt-Zensus */
void fx_nv_note(unsigned method, unsigned value);
int fx_nv_has(unsigned m);
unsigned fx_nv(unsigned m, unsigned def);
int fx_draw_pre(const im_vertex_t *out, unsigned nout, int rhw, unsigned prim, const float *mvp);
void fx_draw_post(int q);
int p2z_ztest(void); /* W313 P2-ZTEST */
int p2z_scene_mission(void); /* DIAG(W313) */
void p2z_note(const im_vertex_t *out, unsigned nout, int rhw, int em, unsigned prim, int zt, const float *mvp); /* DIAG(P2-ZTEST,W313) */
void p2z_post(void);
void p2z_present(void);
extern int g_projd_hit; /* DIAG(ISSUE49): aktueller Draw gehoert zu einem Lenkflugkoerper-Modell (proj_diag>=3) */
void projd_note(const im_vertex_t *out, unsigned nout, int rhw, int em, unsigned prim, const float *mvp, int rq);
void zft_note(const im_vertex_t *v, unsigned n, const float *raw, unsigned stride, int rhw, int em, const float *mvp); /* W569 DIAG */
void zft_prec_note(const float mvp[16], const double *X, const double *Y, const float drawn[16], const float pref[4][4]); /* W656 DIAG */
void projd_post(void);
void lined_note(const im_vertex_t *out, unsigned nout, int rhw, int em, unsigned prim, int zt,
                const float *c2, const float *c3, int colslot, int shaded); /* DIAG(ISSUE-EMP,W352) */
void lined_post(void);
ID3D11GeometryShader *sb_line_gs_for_draw(unsigned topo, int shade); /* FIX(ISSUE-EMP,W352) line_scale */
extern ID3D11GeometryShader *g_line_gs_rec; /* W352: GS des gerade aufgezeichneten Draws (FPS-INTERP) */
extern unsigned g_ls_draws;
void lined_present(void);
/* DIAG(SHADE-BLOOM,W112, render_bloom.c): Bloom-Kette Draw fuer Draw */
void bloom_diag_pre(const im_vertex_t *out, unsigned nout, unsigned nsrc, int rhw, unsigned prim, ID3D11ShaderResourceView *srv0);
void bloom_diag_post(void);
void bloom_diag_clear(unsigned flags, unsigned color);
void bloom_diag_present(unsigned p);
/* W302 AMD-ARTIFACTS (render_d3ddbg.c): Debug-Layer/WARP, nur Diagnose */
UINT sb_d3ddbg_create_flags(void);
D3D_DRIVER_TYPE sb_d3ddbg_driver(void);
void sb_d3ddbg_init(ID3D11Device *dev, HRESULT create_hr_debug);
void sb_d3ddbg_drain(unsigned present, const char *where);
void sb_d3ddbg_stat(unsigned present, int force);
void sb_d3ddbg_present(unsigned present);
const char *sb_nan_hlsl_c(void); /* W302: NaN-Markierung/-Bereinigung vor "return c;" */
void sb_nanmark_verts(const void *verts, unsigned n, unsigned prim, int rt);
void fx_present(void);
int fx_ps_add_c0(float c0[4]); /* FIX(FX-ORIG,W90): PS-Muster (V0+C0)*T0 -> C0 */
int fx_ps_mul_c0(float c0[4]); /* FIX(LOAD-VT-COLOR,W257): PS-Muster V0*C0 -> C0 (nur explizit gesetzt) */
/* MONITOR-FX (W105, render_mfx.c): Korn/Scanlines + Signalstoerung der Monitore */
#define MFX_NONE 0
#define MFX_WASH 1
#define MFX_LINES 2
extern int g_mfx_kind, g_mfx_nonorm;
int mfx_classify(unsigned prim, unsigned n, int is_vb);
unsigned sb_grain_stages(void); /* W678 MONFX-GRAIN: Korn-Stufen des aktuellen Draws (Bit k = Stufe k), render_mfx.c */
/* SHADE-FX (W121, render_shfx.c): Shader-Optionen (Standard = Original) */
int shfx_world_on(void);
int shfx_cockpit_on(void);
int shfx_post_on(void); /* W131 SHADER-OPT2: Cockpit-Licht, Farbe, FXAA Endbild, SSAO */
void shfx_note_3d(int slot);
/* W507: lbc = Klasse fuer LoC-Bloom-Ziele (render_bloomlag.h, shfx_loc_bloom_class), 0 = keine */
void shfx_rq_consts(float *sx, const int srvk[4], int tgt, int is3d, int fog_ps, int st0rt, unsigned nstages, unsigned lbc);
/* W193 PAUSE-LIVE: dasselbe mit den Stufen-Texturen der Aufzeichnung (xp[k] = 0: keine SRV) */
void shfx_rq_consts_rep(float *sx, const unsigned xp[4], int tgt, int is3d, int fog_ps, int st0rt, unsigned nstages,
                        unsigned lbc);
unsigned shfx_loc_bloom_class(int tgt); /* W507 LOC-BLOOM-LAG: Spielpfad (aktueller Blend-Zustand) */
unsigned shfx_loc_bloom_last(float *a, float *k); /* W620: letzter Bloom-Draw mit Historie (Klasse, a, k), 0 = keiner */
/* W620 CAM-W4 R6: Bloom-Historie je gezeigtem Bild (Zwischenbilder, render_shfx.c): vor/nach einem aufgezeichneten
 * Bloom-Draw; pre = 1 -> Draw geht in die Historie, danach shfx_bh_post */
int shfx_bh_pre(ID3D11DeviceContext *c, ID3D11DeviceContext1 *c1, ID3D11Buffer *cbl, ID3D11RenderTargetView *sh_rtv,
                unsigned cls, float a, float k, const float *pc, unsigned op, unsigned ser, float t,
                const double *V); /* W781: V = Weltkamera dieses Bilds (Umprojektion der Historie), NULL = keine */
void shfx_bh_post(ID3D11DeviceContext *c, unsigned n, unsigned ib1);
/* W904 PRE-REL-KLEIN: eigene Referenzen der R6-Eintraege auf die Schatten-View v (fuer die W361-Zaehlerwache) und
 * Aenderungszaehler der Eintraege (ungerade = Eintrag wird gerade angelegt/verdraengt, anderer Thread) */
unsigned shfx_bh_view_refs(const void *v);
LONG shfx_bh_seq(void);
/* W783 LOC-HALO-LAG-20: dieselbe Umprojektion im Spielpfad ohne Zwischenbilder (render_shfx.c): Kamera aus den 3D-Draws je Ziel
 * (note, render_im.c) bis zur ersten Kopie eines Ziels mit >= 32 Draws (copy: loc_render.c bbc_copy, render_rtt.c Selbstkopie;
 * Regel la_world_rtv), dort der Schritt; decay merkt das Hauptbild-Bloom-Ziel (Abkling-Quad, render_shade.c) */
void shfx_bl_cam_note(const float mvp[16], unsigned nv, int pre, const void *key);
void shfx_bl_cam_copy(const void *key);
void shfx_bl_game_decay(int tgt);
void shfx_bh_diag(unsigned n_present); /* DIAG(W625 #169) bh_diag: Bloom-Ziele und R6-Historie zuruecklesen (Zeile BHDIAG) */
ID3D11Resource *ip_bl_game_res(ID3D11Resource *sh); /* DIAG(W625): Spiel-Ressource zum Zwischenbild-Schatten */
extern LONG g_bh_draws, g_bh_frames, g_bh_restart, g_bh_fail;
void sb_interp_bl_note(const float *pblk, unsigned cls, float a, float k); /* W583: PS-Konstanten des Bloom-Draws */
void sb_monq_apply(void);       /* W539 MONITOR-Q: Presets einmal beim Geraet anlegen (render_monq.c) */
unsigned sb_monq_loc_aniso(void); /* W539: LoC-Welt anisotrop (0 = Original) */
int sb_monq_active(void);         /* W596 MONQ-ESC: wirksame Stufe (Startwert; ESC-Wahl gilt nach Neustart) */
int sb_monq_focus(void); /* W676 MONQ-SHARP: wirksame Fokus-Unschaerfe (monitor_sharp -> 0, sonst world_focus) */
int sb_monq_cfg_save(const char *key, int cur); /* W596: world_focus/world_sharpen/monitor_grain ohne Stufen-Vorgabe speichern */
unsigned sb_monq_crt_flags(float *sx, const int srvk[4], const unsigned xp[4], int tgt, unsigned flags); /* W646: klare Bildroehre (sfx-Bit) */
unsigned sb_monq_loc_comp(float *sx, int kind, unsigned flags); /* W664: LoC-Monitor-Komposition, Korn der Stufe (sfx-Bit) */
void sb_shfx_post(ID3D11RenderTargetView *rtv, ID3D11Resource *res);
int sb_shfx_post_photo(ID3D11RenderTargetView *rtv, ID3D11Resource *res, unsigned bw, unsigned bh); /* W559 SHOT-POSTFX: hochaufgeloestes Foto */
void sb_shfx_ab_shot(const char *base);
void sb_shfx_present(unsigned n);
void sb_shfx_present_end(unsigned n); /* W131 SHADER-OPT2: DIAG shfx_ab=4/5 (Ende des Presents) */
void rq_ps_prewarm_tick(void);       /* W631 ESC-PRESET-FREEZE (render_shade.c): Render-Thread, Schatten-Variante gewechselt -> Programme vorab uebersetzen */
int rq_ps_prewarm_busy(void);        /* W631: 1 = Vorab-Uebersetzung laeuft (Overlay haelt die Pause) */
void rq_ps_prewarm_progress(int *done, int *total); /* W631: Fortschritt fuer den Hinweis */
int shfx_preset_match(void);          /* W131: 0..2, -1 = Benutzerdefiniert */
const char *shfx_preset_name(int which);
/* W173 LAUNCHER-P4: einheitliches Grafik-Preset (Werte sb_gfxpreset.h,
 * gleiche Semantik wie der Launcher). Teil: Shader / Effekte / alles (+HD). */
enum { SB_GFX_SHADER = 0, SB_GFX_FX = 1, SB_GFX_ALL = 2 };
int sb_gfx_part_is(int q, int part);  /* 1 = Teil entspricht Preset q (Effect-Pack-Schluessel zaehlen nicht) */
void sb_gfx_part_apply(int q, int part); /* Shader/Effekte; HD, Rate/Skala ueber ESC-Lebenszyklus */
int sb_gfx_preset_match(void);        /* W626: Preset-Code (0, 1, 2, 1|SB_GP_V, 2|SB_GP_V), -1 = Custom */
int sb_gfx_preset_base(void);         /* W626: Basis von Custom (Code mit den wenigsten Abweichungen) */
int sb_gfx_preset_diff(int c);        /* W626: Abweichungen vom Preset-Code c (wie Launcher lcfg_gfx_diff) */
void sb_gfx_preset_apply(int c);      /* W626: Preset-Code c setzen (Tabelle, MSAA, Zusatzwerte, LoC Menue-Leuchten) */
int sb_gfx_vivid_set(int on);         /* W626: Vivid-Schalter (nur Vivid-Zeilen; nicht bei Original), 1 = geaendert */
void sb_shfx_shading_watch(void);
int mfx_apply(float (*buf)[16][4], unsigned *n, unsigned *prim, unsigned nmax);
void mfx_end(void);
void mfx_present(void);
extern float g_fx_raw[4][4], g_fx_mat[4][4];
extern unsigned g_fx_raw_n, g_fx_slotmask; extern int g_fx_vb;
extern float g_fx_s2[4], g_fx_s3[4], g_fx_s9[4];
extern int g_fx_vsh_em, g_fx_vsh_kind;
ID3D11RenderTargetView *rtt_cur_rtv(void);
ID3D11DepthStencilView *rtt_cur_dsv(void);
void rtt_cur_dims(unsigned *w, unsigned *h);
int rtt_unscale(int idx); /* W88: RT auf Xbox-Groesse zuruecksetzen (CPU-Upload) */
unsigned sb_rtt_base_factor(void); /* W146 rt_scale_dyn: auto-/rt_scale-Faktor */
unsigned sb_rtt_dyn_factor(void);  /* W146: aktueller Faktor (dynamisch oder Grundfaktor) */
int sb_rtt_rescale(unsigned n);    /* W146: skalierte RTs neu anlegen (-1 = jetzt nicht moeglich, W165 keep: -2 = Saetze noch im Bau) */
void sb_rtt_keep_prefetch(unsigned n); /* W165 rt_scale_dyn_keep: Saetze fuer Faktor n vorab (Hilfs-Thread) */
void sb_rtt_keep_stat(unsigned *made, unsigned *jobs, unsigned *swaps, double *job_ms); /* W165 */
void sb_rt_dyn_apply(void);        /* W146: Swap-Anfang (Spiel-Thread): gewuenschten Faktor umsetzen */
int rtt_dims(unsigned fmt, unsigned size, unsigned *w, unsigned *h);
struct ID3D11ShaderResourceView *sb_rtt_depth_srv(unsigned xptr, unsigned *w, unsigned *h, float *zscale); /* W100 */
void sb_rtt_shadow_stat(unsigned f); /* DIAG(W542 ISSUE-133): Zeile LOCSHADOW stat je 200 Spielbilder mit Schattenstufe */
void rtt_present_restore(void);
int m3d_vs_mvp_read(float out[16]);
void mon_dump_slot(int slot, unsigned f, unsigned di, int comp);
void m3d_present_tick(unsigned f);
void dd_sum(unsigned f);
/* FPS-INTERP (W69, render_interp.c) */
int sb_im_compile(const char *src, const char *target, ID3DBlob **out);
int sb_im_compile_flags(const char *src, const char *target, unsigned flags, ID3DBlob **out); /* W371 */
extern int g_ip_recording;
extern unsigned g_ip_sigparts[3]; /* DIAG(FPS-INTERP-2): VS/Textur/PS des naechsten rec_draw */
/* DIAG(W237 LINE-FLICKER2): echte Clip-w der Quell-Vertices des naechsten rec_draw (P2 im RT: Strom hat w=1);
 * render_im.c setzt sie nur bei interp_eyediag > 0, render_interp.c verbraucht (NULL danach). */
int sb_ip_hlerp(void); /* FIX(W429 M3-ROAD-FIX): wirksamer interp_hlerp-Modus (W429: 3 in SB) */
extern const float *g_ip_tw;
extern unsigned g_ip_tw_n, g_ip_tw_prim;
/* W764 FX-WORLD-INTERP: Projektion des Spiels (Objekt -> Strom, Zeilenvektoren) des naechsten P2-Draws im RT; render_im.c setzt,
 * ip_rec_draw_core verbraucht (g_ip_p2m_ok = 0 danach) */
extern float g_ip_p2m[16];
extern int g_ip_p2m_ok;
/* W769 SB-FX-WORLD: der naechste P2-Draw im RT hat einen vorzeitig durch w geteilten Strom (kein Augenebenen-Fall W742);
 * render_im.c setzt, ip_rec_draw_core verbraucht (-> ip_op_t.sdiv, g_ip_p2div = 0 danach) */
extern int g_ip_p2div;
unsigned sb_interp_hash(const void *base, unsigned stride, unsigned n);
/* cls der rec_draw-Aufrufe: 0 = 2D, 1 = 3D, IP_CLS_PRE = 3D, dessen Vertices schon im Bild stehen (P2 im RT, W759: die Matrix
 * ist die Bildabbildung des Ziels und keine Kamera, render_interp_cam.c ic_cam_of) */
#define IP_CLS_PRE 2
void sb_interp_rec_draw(const im_vertex_t *v, unsigned n, unsigned topo,
                        const float mvp[16], unsigned has_tex, int cls,
                        unsigned sig, unsigned rawhash, unsigned vstart);
int sb_interp_vb_write(const im_vertex_t *v, unsigned n, ID3D11Buffer **vb, unsigned *start);
/* PERF(IM-PERF,W99): direkte Expansion in den Tick-VB (render_interp.c) */
im_vertex_t *sb_interp_vb_begin(unsigned n, ID3D11Buffer **vb, unsigned *start);
void sb_interp_vb_end(unsigned n);
unsigned sb_im_exp_src(unsigned prim, unsigned n, unsigned k);
int sb_strip_wind(void); /* W747: Strips mit Umlaufrichtung aufklappen (render_interp_rec.c) */
/* W264 DRAW-OPT2 (im_strip_ib, render_im.c): fester Indexpuffer mit dem Strip/Fan/Quad->Liste-Muster.
 * sb_im_ib_first: erster Index des Abschnitts fuer prim (0xFFFFFFFF = kein Muster); sb_im_ib_bind: an c
 * binden (R16_UINT). g_ip_ib1: Abschnitt+1 des naechsten rec_draw_src (0 = Liste im Tick-VB), dort verbraucht. */
unsigned sb_im_ib_first(unsigned prim);
void sb_im_ib_bind(ID3D11DeviceContext *c);
extern unsigned g_ip_ib1;
extern int g_ip_aadir; /* W642 */
void im_fast_check_present(unsigned f); /* DIAG(IM-PERF,W99): Zeile IMCHK (im_fast=2) */
void sb_interp_rec_draw_src(const im_vertex_t *src, unsigned prim, unsigned nsrc, unsigned n,
                            unsigned topo, const float mvp[16], unsigned has_tex, int cls,
                            unsigned sig, unsigned rawhash, unsigned vstart);
void sb_interp_rec_clear(ID3D11RenderTargetView *rtv, const float c[4],
                         ID3D11DepthStencilView *dsv, unsigned dsflags,
                         float z, unsigned stencil);
/* W340 LOC-FRAMES: Kopie BB-Ausschnitt -> Textur (LoC "Backbuffer als Textur") als Op aufzeichnen */
void sb_interp_rec_copy(ID3D11RenderTargetView *src, ID3D11ShaderResourceView *dst, const D3D11_BOX *box);
void sb_interp_rec_copy_at(ID3D11RenderTargetView *src, ID3D11ShaderResourceView *dst, const D3D11_BOX *box,
                           unsigned dx, unsigned dy); /* W642 */
int sb_interp_swap(void);
unsigned sb_interp_pairs(void); /* W81 Test: Interp-Paare seit Start (Missionsbeleg) */
void sb_interp_reset(const char *why); /* W81: alle Listen/Schatten/Staging frei (vor ResizeBuffers) */
/* W361: Objekt, das Zwischenbild-Listen roh tragen koennen (RENDER-QA-Shader/Layouts), erst freigeben, wenn keine
 * Liste es mehr enthaelt (sonst sofort). Auch ohne ctx_lock. */
void sb_interp_release_later(IUnknown *u);
/* ISSUE-PHOTO: ohne FPS-INTERP (interp_fps=0) fuer ein Foto zwei Ticks aufzeichnen (render_interp.c): A liefert den
 * Anfangsstand der Ziele, B ist das Foto. request: Wunsch; arm: sb_render_present nach sb_pause_point (naechster Tick
 * zeichnet auf); end: am Swap vor der Endbild-Nachbearbeitung (direkter BB) sichern -> Historie A, B (Foto-Wiedergabe
 * wie mit FPS-INTERP); RUN meldet erst der Tick B (Pause danach = Standbild B);
 * free: Listen, Schatten, Tick-Puffer frei. Ohne Wunsch: keine Aufzeichnung, keine Puffer. Spiel-Thread. */
#define SB_REC1_FAIL (-1)
#define SB_REC1_NONE 0
#define SB_REC1_WAIT 1  /* angefordert, Tick beginnt nach dem naechsten Present */
#define SB_REC1_RUN 2   /* dieser Tick wird aufgezeichnet (am naechsten Swap fertig) */
#define SB_REC1_READY 3 /* Liste bereit (sb_interp_photo_census/_render) */
/* W756 GRAIN-GIF: Korn-Versatz der Pausen-/Foto-Wiedergabe fuer GIF-Bild k (0 = aus, render_interp_grain.h
 * ip_grain_d_gif); hits = Korn-Draws mit Versatz seit dem letzten Setzen (0 = Bild ohne Monitor-Korn). Spiel-Thread. */
void sb_interp_grain_gif(unsigned k);
unsigned sb_interp_grain_gif_hits(void);
void sb_interp_grain_census(unsigned *ngrs, unsigned *nmfx); /* W756: Korn-/Monitor-Effekt-Draws des juengsten Ticks */
void sb_interp_rec1_request(void);
int sb_interp_rec1_state(void);
void sb_interp_rec1_arm(void);
void sb_interp_rec1_end(void);
void sb_interp_rec1_free(void);
/* W193 PAUSE-LIVE: juengsten Tick (t = 1) mit den aktuellen Einstellungen neu zeichnen
 * (Spiel-Thread in der Pause, unter ctx_lock). Rueckgabe Schatten-BB bzw. NULL. */
typedef struct {
    unsigned ser, frame, nops, nrq;  /* Liste: Serie, Spiel-Bild, Ops, Shading-Draws */
    unsigned ncb, nsfx, nshadow;     /* Konstanten: Fenster neu, davon sfx geaendert, Schattenstufen aus */
    unsigned nhook, nmfx, noshade;   /* MVP-Haken angewandt, MFX-Draws ausgelassen, Shading-Draws mit IM-PS */
    int cb_state;                    /* 0 kein Shading, 1 Kopie ok, -1 Kopie fehlgeschlagen (Aufzeichnungswerte) */
} sb_pl_info_t;
ID3D11Resource *sb_interp_pause_render(sb_pl_info_t *inf);
ID3D11Resource *sb_interp_pause_render_ser(unsigned ser, sb_pl_info_t *inf); /* W871: Liste mit Serie ser (in der Historie) */
int sb_interp_hist_has(unsigned ser, unsigned *left);                         /* W871: 1 = Liste ser in der Historie, *left Swaps sicher */
/* Ergebnisbild gegen das Spiel-Bild des juengsten Ticks (Sicherung am Swap): 1 = verglichen */
int sb_interp_pause_cmp(ID3D11Resource *img, unsigned *ndiff, unsigned *maxd);
/* W209: pause hook receives original P2 vertices and the recorded matrix.
 * cls 0 = RHW, 1 = mesh/P2. Transform both in a private replay copy only.
 * After slider changes call sb_render_pause_dirty(). NULL = disabled. */
typedef int (*sb_interp_mvp_hook_t)(float mvp[16], int cls, float *pos, size_t st, unsigned n);
void sb_interp_set_pause_mvp_hook(sb_interp_mvp_hook_t fn);
void sb_render_pause_dirty(void); /* d3d11_render.c: Standbild beim naechsten Pausenbild neu zeichnen */
/* W195 PHOTO-MODE (render_interp.c / render_photo.c): Foto-Wiedergabe des juengsten Ticks.
 * Umlenkung: Draws/Clears in den Schatten-Eintrag tgt (Farbe) / tgtd (Tiefe) gehen in rtv/dsv,
 * Viewport/Scissor affin (x*kx + ox, y*ky + oy, Scissor auf cl gekappt, Clears per ClearView auf cl). Freie Kamera:
 * Welt-Draws (Eintrag wld, Clip-w echt) bekommen MVP * (rv^-1 P^-1 cam_d P rv). */
typedef struct {
    int on;
    int tgt, tgtd;
    ID3D11RenderTargetView *rtv;
    ID3D11DepthStencilView *dsv;
    float kx, ky, ox, oy;
    LONG cl[4];        /* Scissor-Kappe (links, oben, rechts, unten) in der Kachel */
    int wld, cam;
    float wcx;         /* Clip-x-Faktor der Welt-Draws (Weitwinkel: < 1, sonst 1; 0 = 1) */
    float cam_d[16];   /* Sicht-Delta (Zeilenvektor, homogen: v' = v * cam_d) */
    float def_prj[4];  /* Ersatz-Projektion a, b, A, B (falls der Draw keine plausible traegt) */
    void (*init)(void *ctx, ID3D11Texture2D *start); /* nach den Startkopien: Kachel vorbelegen (Zustand sichern!) */
    void *ctx;
    /* skalierte Zwischenziele (Welt-/Monitor-RTs bei Cockpit-Aufnahme x N): Ziel/Tiefe/Textur des
     * Eintrags sc_e/sc_d gehen in sc_rtv/sc_dsv/sc_srv, Viewport/Scissor x sc_k (gekappt auf sc_w x sc_h) */
    int nsc;
    int sc_e[8], sc_d[8];
    ID3D11RenderTargetView *sc_rtv[8];
    ID3D11DepthStencilView *sc_dsv[8];
    ID3D11ShaderResourceView *sc_srv[8];
    float sc_k[8];
    LONG sc_w[8], sc_h[8];
    /* W290 QUICK-SHOT: HUD aus bei Monitor-Effekt an: 2D-Draws in das Monitor-RT des Hauptmonitors (Eintrag mon),
     * die weder das Welt-RT kopieren noch Korn/Stoerzeilen sind (o->nolerp), werden ausgelassen */
    int hud_off, mon;
    /* W428 PHOTO-CINEMATIC: Draws des eigenen VT im Welt-RT (fahren mit der Kamera mit) auslassen */
    int cine;
} sb_ph_rep_t;
typedef struct {
    int ok;
    unsigned ser, frame, nops;
    int bb, bbd, wld, wldd;          /* Schatten-Eintraege BB / BB-Tiefe / Welt-RT / dessen Tiefe */
    unsigned bb_w, bb_h, w_tw, w_th; /* Texturgroessen (D3D11) */
    unsigned w_lw, w_lh;             /* Welt-RT logisch (Spiel) */
    unsigned g_x, g_y, g_w, g_h;     /* Spiel-Viewport der Welt (logisch) */
    float prj[4];                    /* Projektion (a, b, A, B) des ersten Welt-3D-Draws */
    float disp_asp;                  /* Seitenverhaeltnis, in dem das Spiel das Kamerabild auf dem Hauptmonitor zeigt (0 = unbekannt) */
    unsigned n_w, n_w3d, n_w2d, n_w2dw, n_wrq, n_bb, n_bb3d, n_bb2d, n_rts;
    ID3D11Texture2D *bb_tex, *w_tex;
    unsigned n_rt;                   /* RT-Ziele des Ticks (ohne BB), hoechstens 16 */
    struct { int e, d; unsigned w, h, nd; ID3D11Texture2D *tex; } rt[16];
    int mon;                         /* W290: Monitor-RT des Hauptmonitors (groesstes Ziel, das das Welt-RT liest; -1 = keins) */
} sb_ph_census_t;
int sb_interp_photo_census(sb_ph_census_t *c, int log);
ID3D11Resource *sb_interp_photo_render(const sb_ph_rep_t *ph, sb_pl_info_t *inf, unsigned *ncam, unsigned *nred);
/* W81 WINMODE (render_winmode.c, d3d11_render.c) */
#include <dxgi.h>
extern unsigned g_swap_flags;
int sb_render_resize(unsigned w, unsigned h, const char *why);
void sb_winmode_ui_dpi(void);
void sb_winmode_init(HWND hwnd, IDXGISwapChain *swap);
int sb_winmode_wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp, LRESULT *res);
void sb_winmode_on_close(void);
void sb_winmode_tick(unsigned n);
int sb_winmode_current(void);
void sb_render_present_raw(void);
/* W516 ISSUE-114: Grafikgeraet verloren -> Grund loggen, fataler Bericht (sb_crash_gpu_lost), Ende mit
 * SB_EXIT_GPU_LOST (Launcher: eigene Meldung + "The last session crashed"). Kehrt nicht zurueck. */
#define SB_EXIT_GPU_LOST 16
void sb_render_device_lost(const char *where, long hr);
const char *sb_render_hr_name(long hr);
long sb_render_device_reason(void);
/* W393 LOC-PACING pace_vsync: auf den naechsten VBlank des Monitors der Swapchain warten (eigener Thread, ohne
 * ctx_lock). 1 = gewartet, 0 = kein Ausgang (Fenster/Swapchain fehlt). */
int sb_render_vblank_wait(void);
/* W393: 1 = exklusives Vollbild (zuletzt im VBlank-Thread festgestellt) */
int sb_render_exclusive(void);
void sb_pf_note(float t, unsigned src_frame); /* DIAG(POPIN,W91): Art des naechsten present_raw */
int sb_pf_active(void); /* DIAG(POPIN,W91): 1 = Bildfolge (pf_ring) laeuft */
unsigned sb_pf_m0(void); /* DIAG(W251): Present-Nr des Missionsbeginns (pf_ring, 0 = noch nicht) */
void sb_render_blit(ID3D11Resource *src);
void sb_edge_apply(ID3D11RenderTargetView *rtv); /* W107 EDGE-MODE (render_edge.c), unter ctx_lock */
/* W191 UW-PERSP (render_cpersp.c): Cockpit-Perspektive (Desktop, Standard aus) */
int sb_mv_frame(void);   /* W319 MONITOR-VIEW: 1 = dieses Bild Monitoransicht wirksam (0 ohne Speicherzugriff, wenn aus) */
int sb_mv_draw(float mvp[16], int cls, const float *pos, size_t st, unsigned n, unsigned xp); /* 1 = Draw auslassen */
int sb_mv_on(void);      /* W319: Monitoransicht sichtbar (Bildraender/Panini aus) */
int sb_mv_kind(unsigned xp); /* W646: Monitor-RT-Objekt des Spiels (0 Haupt, 1 FRONT VIEW bzw. LoC Lock-On-Kamera, 2 Radar, -1 keins; W664 auch LoC) */
int sb_cp_frame(void);   /* 1 = dieses Bild Cockpit-Ansicht mit aktiver Option (0 ohne Speicherzugriff, wenn aus) */
void sb_cp_draw(float mvp[16], int cls, float *pos, size_t st, unsigned n, unsigned prim); /* cls 0 = mesh, 1 = P2, 2 = RHW */
void sb_interp_rec_cpersp(const float camera[3], const float *pos, size_t st, unsigned prim, unsigned nsrc);
int sb_cp_pause_begin(const float camera[3]); /* prepare current camera; 1 = vertices/matrices need rebuilding */
float sb_cp_panini_d(void); /* Panini-d dieses Bildes (0 = aus) */
float sb_cp_panini_offset(void); /* senkrechte Verschiebung (NDC) nach sb_cp_panini_d */
float sb_cp_width(void); /* W235 COCKPIT-WIDTH: Breitenfaktor dieses Bildes (1 = aus) */
void sb_cp_panini_apply(ID3D11RenderTargetView *rtv, ID3D11Resource *res, float d); /* render_cpanini.c, unter ctx_lock */
/* W240 FX-EXPERIMENTAL (render_xfx.c): Drahtgitter / Vaporwave, Standard aus */
int sb_xfx_wire_begin(int rhw, ID3D11RasterizerState **saved); /* vor dem Draw: 1 = Gitter-RS gebunden */
void sb_xfx_wire_end(ID3D11RasterizerState *saved);            /* nach dem Draw: vorherigen RS zurueck */
int sb_xfx_vapor_on(void);                                      /* 1 = Vaporwave-Pass dieses Bild */
void sb_xfx_vapor_apply(ID3D11RenderTargetView *rtv, ID3D11Resource *res); /* unter ctx_lock */
int sb_cp_status(double *ms); /* F2-Overlay: Stufe (-1 Auto, 0 aus) + CPU ms/Bild */
void sb_cp_present(unsigned n); /* DIAG cockpit_persp_shots (Present, unter ctx_lock) */
void sb_cp_edge_box(unsigned *bx, unsigned *by, unsigned *bw, unsigned *bh); /* Bildraender-Box um die Kanten-Verschiebung erweitern */
void sb_edge_ab_shots(const char *base, ID3D11Resource *src); /* DIAG(EDGE-MODE,W107): edge_ab=1, unter ctx_lock */
void sb_render_shot_name(const char *name, ID3D11Resource *src);
void sb_shfx_var_pre(ID3D11Resource *res); /* TEST(W465) shfx_var */
void sb_shfx_var_shots(ID3D11RenderTargetView *rtv, ID3D11Resource *res, const char *base);
/* RTT-Notizen (render_rtt.c) */
void rtt_note_draw(unsigned prim, unsigned n, int rhw, unsigned xptr);
void rtt_self_hint(const float *uv, const float *px); /* W642: UV-Huelle Stufe 0 / Pixel-Rechteck des Draws (NULL = unbekannt) */
void rtt_self_hint_uv_off(void);                      /* W642: nach dem Abruf der Stufe 0 */
extern int g_rtt_selfread; /* W106 rtt_selfcopy */
void rtt_note_clear(unsigned flags, unsigned color);

#endif /* RENDER_INT_H */
