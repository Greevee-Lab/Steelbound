/* render_im.c - D3D11-Renderer: Draw-Aufzeichnung und Submit. Immediate-Mode
 * (Begin/VertexData/End), VB-Pfad (Stream -> IM-Submit, VB-Decls), Mathe-
 * Helfer, PS-Stufe-0/RT-Viewport/Selbst-Sampling und sb_im_submit (IM ->
 * D3D11-Draw). Schnitt fuer FPS-INTERP: hier entsteht jeder Draw, Present/
 * Backbuffer bleiben in d3d11_render.c. W68 SPLIT: 1:1 aus d3d11_render.c. */
#include "render_int.h"
#include "render_aa.h" /* W592 EDGE-AA */
#include "render_cull.h" /* W747 loc_cull */
#include "sb_profile.h" /* W229 SBA() */
#include "loc_render.h" /* W285 LOC-RENDER */
#include "render_fx_rem.h" /* W133 REM-FX */
#include "sb_perfhud.h" /* W125 TICK-PERF */
#include "sb_remaster.h" /* W103 REM-FRAME */
#include "render_qa.h"
#include <math.h> /* W561 DIAG fmaxf/fabsf */
#include "sb_texhealth.h" /* W315 */
#include "render_fbclip.h" /* W657 rhw_fbclip */
#include "render_vsh.h" /* W518b rqv_ui2d_fullbleed_x */
#include "sb_view.h" /* W595 VIEW-DIST */
#include "render_p2eye.h" /* W708 SB-M23-LONG */
#include "render_visqz.h" /* W758 LOC-SUN-OCCLUSION: Tiefentest im Sichtbarkeitstest fuer jede Primitive */

/* W708 SB-M23-LONG: Zaehler der P2-Renderziel-Draws an der Augenebene fuer das F11-Paket (seit Start, nur Zahlen).
 * Blendklasse 0 = ohne Blend, 1 = additiv ONE+ONE, 2 = anderer Blend; clip = homogen (Rasterizer schneidet),
 * seit W742 werden alle an der Augenebene geschnitten (keine Faltung mehr). huge = Ecken mit |Pixel| > 32768 nach der
 * vorzeitigen Division (nur Draws ganz vor der Kamera, w knapp > 0). */
static unsigned s_p2e_draws, s_p2e_clip[3], s_p2e_huge_v;
static float s_p2e_huge_max;
int sb_render_p2eye_diag_line(char *o, int cap)
{
    if (!o || cap < 64) { return 0; }
    _snprintf_s(o, (size_t)cap, _TRUNCATE,
                "draws=%u crossing (w<=0) clipped=%u/%u/%u (opaque/additive/blend); pre-divided corners beyond 32768 px=%u "
                "max=%.3g", s_p2e_draws, s_p2e_clip[0], s_p2e_clip[1], s_p2e_clip[2], s_p2e_huge_v, (double)s_p2e_huge_max);
    return 1;
}

/* ---------- Immediate-Mode (Xbox Begin/End, M2b-Geometrie) ----------
 * Semantik (Cxbx XbVertexBuffer.cpp): Register -1 (VERTEX) -> Slot 0
 * (POSITION); jeder Write setzt Slot[index]; POSITION-Write committet
 * den Vertex (Attribute persistieren). End zeichnet alle Vertices. */
#define IM_SLOTS 16
#define IM_MAX_VERTS 65536
unsigned g_im_draws, g_im_vdata, g_im_prim_hist[16];
ID3D11GeometryShader *g_line_gs_rec; /* FIX(ISSUE-EMP,W352) line_scale: GS des aufgezeichneten Draws */
unsigned g_im_tris, g_im_rhw, g_im_3d;
static int g_im_p2zt; /* W313 P2-ZTEST: aktueller Draw mit Tiefentest (Diag) */
/* DIAG(CAMD,W269): Zaehler fuer diag_cam_tick (nur mit cam_diag > 0) */
unsigned g_camd_fold_draws, g_camd_fold_verts;
float g_camd_best_m[4][4];
unsigned g_camd_best_n, g_camd_best_vp;

static int g_im_col_slot;
static int g_im_col_written; /* FIX(MONITORVIEW,W36): 1 = Draw rief SetVertexDataColor (sonst stale Slot-Inhalt) */
unsigned g_im_texd, g_im_notex;
static float g_im_cur[IM_SLOTS][4];
static float g_im_buf[IM_MAX_VERTS][IM_SLOTS][4];
static unsigned g_im_nverts, g_im_prim;
static int g_rq_vb_ok; /* RENDER-QA (W77): VB-Eingaenge fuer den Shading-Pfad dekodiert */
static unsigned g_rq_vb_mask;
/* PERF(IM-PERF,W99, im_fast=1): VB-Draw kompakt dekodiert (pos/col/uv wie die
 * Slots 0/3/9 von g_im_buf, die der alte Weg je Vertex mit 256 B memset +
 * Dekodierung fuellte und in sb_im_submit wieder umkopierte). */
static im_vertex_t g_imf[IM_MAX_VERTS];
static int g_im_fast;
long long g_imp_q[IMP_N]; /* DIAG(IM-PERF,W99): Teilabschnitte (rq_perf) */
unsigned g_imp_fastd, g_imp_vbv, g_imp_imv;

void sb_render_im_begin(unsigned prim)
{
    g_im_draws++;
    if (prim < 16) {
        g_im_prim_hist[prim]++;
    }
    g_im_prim = prim;
    g_im_nverts = 0;
    g_im_col_slot = -1;
    g_im_col_written = 0;
}

void sb_render_im_vdata(unsigned reg, float a, float b, float c, float d)
{
    unsigned idx = (reg == 0xFFFFFFFFu) ? 0 : reg;
    g_im_vdata++;
    if (idx >= IM_SLOTS) {
        return;
    }
    g_im_cur[idx][0] = a;
    g_im_cur[idx][1] = b;
    g_im_cur[idx][2] = c;
    g_im_cur[idx][3] = d;
    if (idx == 0) {
        /* POSITION-Write committet den Vertex. */
        if (g_im_nverts < IM_MAX_VERTS) {
            memcpy(g_im_buf[g_im_nverts], g_im_cur, sizeof g_im_cur);
            g_im_nverts++;
        }
    }
}

static int g_im_col_last = -1; /* W215 rbc: zuletzt per SetVertexDataColor gesetztes Register */

void sb_render_im_color(unsigned reg, unsigned color)
{
    unsigned idx = (reg == 0xFFFFFFFFu) ? 0 : reg;
    if (idx < IM_SLOTS) {
        /* Xbox-Farbe ARGB -> float4 RGBA. */
        g_im_cur[idx][0] = (float)((color >> 16) & 0xFF) / 255.0f;
        g_im_cur[idx][1] = (float)((color >> 8) & 0xFF) / 255.0f;
        g_im_cur[idx][2] = (float)(color & 0xFF) / 255.0f;
        g_im_cur[idx][3] = (float)((color >> 24) & 0xFF) / 255.0f;
        g_im_col_slot = (int)idx;
        g_im_col_written = 1;
        g_im_col_last = (int)idx; /* W215: Farbregister bleibt ueber Begin hinaus */
    }
    g_im_vdata++;
}


void sb_render_im_end_nolock(void)
{
    g_submit_vb = 0; /* DIAG(MOVIE): IM-Pfad */
    if (g_cfg.rtt_rb_sync == 2) { /* W215: Zellenkarte zusaetzlich auf der CPU rastern (W614: Versatz dort in Festkomma) */
        sb_rtt_rbc_im(g_im_prim, &g_im_buf[0][0][0], (unsigned)g_im_nverts, IM_SLOTS, g_im_col_last);
    }
    sb_viewmap_im(&g_im_buf[0][0][0], (unsigned)g_im_nverts, IM_SLOTS); /* W614: Kartenversatz fuer die GPU (sonst ohne Wirkung) */
    sb_im_submit();
    /* FIX(EDGE,W64): End() schliesst den Batch (Xbox/cxbx: nach End ist kein
     * Vertex mehr offen). Ohne Reset blieb g_im_nverts stehen; der naechste
     * VB-Draw hielt das fuer eine offene IM-Batch und zeichnete sie mit SEINEM
     * State erneut ("Interleave-Flush", sb_render_vb_draw). Mission: Wash-Quad
     * FUN_000174d0 (0..256 px, fuer RT41) wurde mit Face-VS AB7D8B1 + S40 auf
     * den Backbuffer wiederholt -> Riesen-Quad oben rechts (Hor+-Rand hell). */
    g_im_nverts = 0;
}

/* A6 ctx_lock: IM-Submit unter Context-Lock (Rumpf in _nolock). */
void sb_render_im_end(void)
{
    sb_ctx_enter();
    sb_render_im_end_nolock();
    sb_ctx_leave();
}

/* Aktiver Vertex-Shader/FVF (Pfad-Wahl beim Submit). */
unsigned g_im_shader;
static int g_im_force3d; /* VB: FLOAT3/4-pos -> 3D erzwingen */

void sb_render_im_shader(unsigned handle)
{
    g_im_shader = handle;
}

/* ---------- M2c-VB-Pfad (Stream -> IM-Submit) ---------- */
/* VB-Decl aus aktivem VS (Slots an (h&~1)+0x14, je 16 B: stream/off/fmt;
 * Xbox X_VERTEXSHADERINPUT). Rollen: pos = Slot0 (FLOAT2/3/4); col =
 * erstes D3DCOLOR; uv = erstes 2-komponentiges Feld ausser pos. Nur
 * Stream 0 (Spiel nutzt nur diesen). Konvertiert nach g_im_buf
 * (Slot0=pos, Slot3=col, Slot9=uv) und ruft den erprobten IM-Submit. */
static unsigned char g_ta_raw[3][32]; static unsigned g_ta_stride, g_ta_nraw; /* DIAG(TEXADDR,W84) */
typedef struct { unsigned off, fmt; int ok; } vb_field_t;
typedef struct {
    unsigned handle;
    vb_field_t pos, col, uv;
    int is_rhw;
} vb_decl_t;
/* FIX(COCKPIT,W60): 16 -> 64. Mission 1 belegt bereits 16 Decls; der 17. VS
 * (z. B. 0xAB700F1, W60_c1) bekam NULL -> 2070 VB-Draws still verworfen. */
#define VB_MAX_DECLS 64u
static vb_decl_t g_vb_decls[VB_MAX_DECLS];
static unsigned g_vb_ndecl;

static const vb_decl_t *sb_vb_decl(unsigned handle)
{
    unsigned i;
    for (i = 0; i < g_vb_ndecl; i++) {
        if (g_vb_decls[i].handle == handle) {
            return &g_vb_decls[i];
        }
    }
    if (g_vb_ndecl >= VB_MAX_DECLS || !handle) {
        return NULL;
    }
    /* M2c: FVF-Handles (klein, Bit0=0): kein Struct, direkt dekodieren.
     * D3D-Feldreihenfolge: RHW/XYZ, Normal, PSize, Diffuse, Specular, TexN.
     * 0x144 = XYZRHW|DIFFUSE|TEX1 -> pos=FLOAT4@0, col@16, uv=F2@20 (28 B). */
    if ((handle & 1u) == 0 && handle < 0x10000u && handle != 0) {
        vb_decl_t *d = &g_vb_decls[g_vb_ndecl];
        unsigned off = 0, texn, k;
        memset(d, 0, sizeof *d);
        d->handle = handle;
        if (handle & 0x004u) {
            d->pos.off = 0; d->pos.fmt = 0x42u; d->pos.ok = 1;
            d->is_rhw = 1;
            off = 16;
        } else if (handle & 0x002u) {
            d->pos.off = 0; d->pos.fmt = 0x32u; d->pos.ok = 1;
            off = 12;
            if ((handle & 0x00Eu) == 0x006u) { off += 4; }
            else if ((handle & 0x00Eu) == 0x008u) { off += 8; }
            else if ((handle & 0x00Eu) == 0x00Au) { off += 12; }
            else if ((handle & 0x00Eu) == 0x00Cu) { off += 16; }
        }
        if (handle & 0x010u) { off += 12; } /* Normal */
        if (handle & 0x020u) { off += 4; } /* PSize */
        if (handle & 0x040u) {
            d->col.off = off; d->col.fmt = 0x40u; d->col.ok = 1;
            off += 4;
        }
        if (handle & 0x080u) { off += 4; } /* Specular */
        texn = (handle & 0xF00u) >> 8;
        for (k = 0; k < texn && k < 4; k++) {
            unsigned sz = (handle >> (16 + k * 2)) & 3u;
            if (k == 0 && !d->uv.ok) {
                d->uv.off = off;
                d->uv.fmt = (sz == 3u) ? 0x22u : (sz == 1u) ? 0x32u : (sz == 2u) ? 0x42u : 0x22u;
                d->uv.ok = 1;
            }
            off += (sz == 3u) ? 4u : (sz == 1u) ? 12u : (sz == 2u) ? 16u : 8u;
        }
        HLOG_I("VB decl #%u: FVF=0x%X pos=%d@%u/%02X col=%d@%u uv=%d@%u/%02X rhw=%d",
               g_vb_ndecl + 1, handle, d->pos.ok, d->pos.off, d->pos.fmt,
               d->col.ok, d->col.off, d->uv.ok, d->uv.off, d->uv.fmt,
               d->is_rhw);
        g_vb_ndecl++;
        return d;
    }
    {
        vb_decl_t *d = &g_vb_decls[g_vb_ndecl];
        unsigned base = handle & ~1u;
        memset(d, 0, sizeof *d);
        d->handle = handle;
        __try {
            for (i = 0; i < 16; i++) {
                unsigned *sl = (unsigned *)(uintptr_t)(base + 0x14u + i * 16u);
                unsigned stream = sl[0], off = sl[1], fmt = sl[2] & 0xFFu;
                if (stream != 0 || fmt == 0x02u) {
                    continue; /* nur Stream 0; 0x02 = NONE */
                }
                if (i == 0 && (fmt == 0x22u || fmt == 0x32u || fmt == 0x42u || (g_sba_loc && g_cfg.loc_short3 && fmt == 0x35u))) { /* W311: LoC-Modelle SHORT3 */
                    d->pos.off = off; d->pos.fmt = fmt; d->pos.ok = 1;
                } else if (fmt == 0x40u && !d->col.ok) {
                    d->col.off = off; d->col.fmt = fmt; d->col.ok = 1;
                } else if (!d->uv.ok && (fmt == 0x22u || fmt == 0x21u ||
                                         fmt == 0x25u || fmt == 0x24u ||
                                         fmt == 0x72u) &&
                           !(i == 0 && d->pos.ok)) {
                    d->uv.off = off; d->uv.fmt = fmt; d->uv.ok = 1;
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            memset(d, 0, sizeof *d);
            d->handle = handle;
        }
        HLOG_I("VB decl #%u: vs=0x%X pos=%d@%u/%02X col=%d@%u uv=%d@%u/%02X",
               g_vb_ndecl + 1, handle, d->pos.ok, d->pos.off, d->pos.fmt,
               d->col.ok, d->col.off, d->uv.ok, d->uv.off, d->uv.fmt);
        g_vb_ndecl++;
        return d;
    }
}

static int s_im_vb_short3; /* W311: laufender VB-Draw mit SHORT3-Position (nur LoC) */
static void sb_vb_pos(float out[4], const unsigned char *v,
                      const vb_field_t *f)
{
    const float *fl = (const float *)(v + f->off);
    switch (f->fmt) {
    case 0x22u:
        out[0] = fl[0]; out[1] = fl[1]; out[2] = 0.0f; out[3] = 1.0f;
        break;
    case 0x32u:
        out[0] = fl[0]; out[1] = fl[1]; out[2] = fl[2]; out[3] = 1.0f;
        break;
    case 0x35u: { /* W311: SHORT3 roh (NV2A, w = 1; nur LoC-Profil, loc_short3) */
        const short *sh = (const short *)(v + f->off);
        out[0] = (float)sh[0]; out[1] = (float)sh[1]; out[2] = (float)sh[2]; out[3] = 1.0f;
        break;
    }
    default: /* 0x42u */
        out[0] = fl[0]; out[1] = fl[1]; out[2] = fl[2]; out[3] = fl[3];
        break;
    }
}

static void sb_vb_col(float out[4], const unsigned char *v,
                      const vb_field_t *f)
{
    unsigned argb = *(const unsigned *)(v + f->off);
    out[3] = (float)(argb >> 24) / 255.0f;
    out[0] = (float)((argb >> 16) & 0xFFu) / 255.0f;
    out[1] = (float)((argb >> 8) & 0xFFu) / 255.0f;
    out[2] = (float)(argb & 0xFFu) / 255.0f;
}

static void sb_vb_uv(float out[2], const unsigned char *v,
                     const vb_field_t *f)
{
    switch (f->fmt) {
    case 0x25u: /* SHORT2 */
        /* FIX(COCKPIT,W60): SHORT2 ist roh (NV2A/cxbx; nur NORMSHORT2 wird
         * normiert). Einziger Nutzer ist die Monitor-Face-Decl (VS AB7D8B1,
         * oT0 = v3 unveraendert): Texel-Koords in LINEAR-Texturen (RT S40/
         * RT32/RT39, Cockpit-Anzeigen 0x28FC000C/0x2901000C, Format 0x12
         * LIN_A8R8G8B8), z. B. Hauptmonitor 0..512 x 0..422. Die Normierung
         * /(w,h) macht der lin_tex_rect-Pfad in sb_im_submit. Alt (/32767)
         * ergab UV 0..0.016 -> jede Face sampelte eine Ecke (Einfarbflaeche,
         * "Mitte leer", W38-R1/W58). */
    {
        const short *s = (const short *)(v + f->off);
        out[0] = (float)s[0];
        out[1] = (float)s[1];
        break;
    }
    case 0x21u: { /* NORMSHORT2 */
        const short *s = (const short *)(v + f->off);
        out[0] = (float)s[0] / 32767.0f;
        out[1] = (float)s[1] / 32767.0f;
        break;
    }
    case 0x24u: /* PBYTE2 */
        out[0] = (float)v[f->off] / 255.0f;
        out[1] = (float)v[f->off + 1] / 255.0f;
        break;
    default: /* FLOAT2 / FLOAT2H: erste 2 Floats */
        out[0] = ((const float *)(v + f->off))[0];
        out[1] = ((const float *)(v + f->off))[1];
        break;
    }
}

static void sb_render_vb_draw_body(unsigned prim, const unsigned char *vdata,
                                   unsigned stride, const unsigned short *idx,
                                   unsigned idxcount, unsigned base_vtx, unsigned start,
                                   unsigned count);
void sb_render_vb_draw(unsigned prim, const unsigned char *vdata,
                       unsigned stride, const unsigned short *idx,
                       unsigned idxcount, unsigned base_vtx, unsigned start,
                       unsigned count)
{
    int z0 = g_ph_zone; /* DIAG(PERF-TICK,W168) */
    g_ph_zone = 1;
    sb_render_vb_draw_body(prim, vdata, stride, idx, idxcount, base_vtx, start, count);
    g_ph_zone = z0;
}
static void sb_render_vb_draw_body(unsigned prim, const unsigned char *vdata,
                                   unsigned stride, const unsigned short *idx,
                                   unsigned idxcount, unsigned base_vtx, unsigned start,
                                   unsigned count)
{
    const vb_decl_t *d;
    unsigned n, i;
    static unsigned nwarn;
    long long rqp_q0 = 0; /* DIAG(SHADE-PERF,W80) */
    if (!vdata || stride == 0 || stride > 256) {
        sb_render_drawdrop(0, g_im_shader, idx != NULL ? idxcount : count, 0);
        return;
    }
    d = sb_vb_decl(g_im_shader);
    if (!d || !d->pos.ok) {
        sb_render_drawdrop(1, g_im_shader, idx != NULL ? idxcount : count, 0);
        if (nwarn < 3) {
            nwarn++;
            HLOG_W("VB draw skipped: vs=0x%X (kein pos)", g_im_shader);
        }
        return;
    }
    n = (idx != NULL) ? idxcount : count;
    if (n == 0) {
        sb_render_drawdrop(2, g_im_shader, 0, 0);
        return;
    }
    if (n > IM_MAX_VERTS) {
        if (nwarn < 6) {
            nwarn++;
            HLOG_W("VB draw gekappt: n=%u stride=%u", n, stride);
        }
        n = IM_MAX_VERTS;
    }
    /* Interleave-Schutz: offene IM-Batch zuerst flushen. */
    if (g_im_nverts > 0) {
        static unsigned nflush;
        if (nflush < 3) {
            nflush++;
            HLOG_I("VB draw: IM-Batch (%u) vorgeflusht", g_im_nverts);
        }
        g_submit_vb = 0; /* DIAG(MOVIE): IM-Rest */
        sb_ctx_enter(); /* A6 ctx_lock (Interleave-Flush) */
        sb_im_submit();
        sb_ctx_leave();
    }
    g_rq_vb_ok = 0;
    if (g_cfg.shading) { /* RENDER-QA (W77): nur benoetigte v-Register, nur geeignete Draws */
        long long q0 = RQP_ON ? rq_qpc() : 0;
        g_rq_vb_mask = rq_vb_prepare();
        /* SHADE-PERF (W80): Roh-Eingaenge -> GPU dekodiert, keine CPU-Dekodierung */
        if (g_rq_vb_mask && rq_vb_raw_set(vdata, stride, idx, base_vtx, start, n, (const float (*)[4])g_im_cur)) {
            g_rq_vb_mask = 0;
        }
        g_rq_vb_ok = (g_rq_vb_mask && rq_vb_vin() != NULL) ? 1 : 0;
        if (RQP_ON) { g_rqp_q[RQP_PREP] += rq_qpc() - q0; }
    }
    if (RQP_ON) { rqp_q0 = rq_qpc(); g_imp_vbv += n; } /* DIAG(SHADE-PERF,W80) */
    /* PERF(IM-PERF,W99): Diagnosen, die g_im_buf/out lesen, nehmen den alten Weg */
    g_im_fast = (g_cfg.im_fast && !g_cfg.rq_diag && !g_cfg.fx_diag && !m3d_on && !g_cfg.sbar_diag &&
                 g_cfg.interp_diag < 3) ? 1 : 0;
    if (g_im_fast) {
        __try {
            for (i = 0; i < n; i++) {
                unsigned vi = (idx != NULL) ? (unsigned)idx[i] + base_vtx : start + i;
                const unsigned char *v = vdata + (size_t)vi * stride;
                im_vertex_t *o = &g_imf[i];
                if (g_rq_vb_ok && !rq_vb_decode(g_im_shader, v, (const float (*)[4])g_im_cur, rq_vb_vin()[i], g_rq_vb_mask)) {
                    g_rq_vb_ok = 0;
                }
                sb_vb_pos(o->pos, v, &d->pos);
                if (d->col.ok) { sb_vb_col(o->col, v, &d->col); }
                else { o->col[0] = o->col[1] = o->col[2] = o->col[3] = 1.0f; }
                if (d->uv.ok) { sb_vb_uv(o->uv, v, &d->uv); }
                else { o->uv[0] = o->uv[1] = 0.0f; }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_im_fast = 0;
            sb_render_drawdrop(3, g_im_shader, n, 0);
            if (g_cfg.shading) { rq_vb_raw_clear(); } /* SHADE-PERF (W80) */
            if (nwarn < 9) {
                nwarn++;
                HLOG_W("VB draw fault: n=%u stride=%u", n, stride);
            }
            return;
        }
        if (RQP_ON) { g_imp_fastd++; }
    }
    if (!g_im_fast || g_cfg.im_fast == 2) { /* DIAG(IM-PERF,W99): im_fast=2 -> zusaetzlich alter Weg (Selbstpruefung) */
    __try {
        for (i = 0; i < n; i++) {
            unsigned vi = (idx != NULL) ? (unsigned)idx[i] + base_vtx
                                        : start + i;
            const unsigned char *v = vdata + (size_t)vi * stride;
            if (g_rq_vb_ok && !rq_vb_decode(g_im_shader, v, (const float (*)[4])g_im_cur, rq_vb_vin()[i], g_rq_vb_mask)) {
                g_rq_vb_ok = 0; /* RENDER-QA: alle v-Register fuer den Shading-Pfad */
            }
            memset(g_im_buf[i], 0, sizeof g_im_buf[i]);
            sb_vb_pos(g_im_buf[i][0], v, &d->pos);
            if (d->col.ok) {
                sb_vb_col(g_im_buf[i][3], v, &d->col);
            } else {
                g_im_buf[i][3][0] = g_im_buf[i][3][1] =
                    g_im_buf[i][3][2] = g_im_buf[i][3][3] = 1.0f;
            }
            if (d->uv.ok) {
                sb_vb_uv(g_im_buf[i][9], v, &d->uv);
                g_im_buf[i][9][2] = 0.0f;
                g_im_buf[i][9][3] = 1.0f;
            } else {
                g_im_buf[i][9][3] = 1.0f;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_im_fast = 0; /* PERF(IM-PERF,W99) */
        sb_render_drawdrop(3, g_im_shader, n, 0);
        if (g_cfg.shading) { rq_vb_raw_clear(); } /* SHADE-PERF (W80) */
        if (nwarn < 9) {
            nwarn++;
            HLOG_W("VB draw fault: n=%u stride=%u", n, stride);
        }
        return;
    }
    }
    if (RQP_ON) { g_rqp_q[RQP_VBLOOP] += rq_qpc() - rqp_q0; } /* DIAG(SHADE-PERF,W80) */
    if (g_im_fast) { /* PERF(IM-PERF,W99): Log-Stichprobe wie unten, aus g_imf */
        static unsigned nvdraw2;
        if (nvdraw2 < 12 && n > 0) {
            struct ID3D11ShaderResourceView *s = sb_tex_get();
            nvdraw2++;
            HLOG_I("VB draw #%u: prim=%u n=%u vs=0x%X stride=? tex=%d xptr=0x%X",
                   nvdraw2, prim, n, g_im_shader, s ? 1 : 0, sb_tex_xptr());
            HLOG_I("  pos0=(%.1f,%.1f,%.1f,%.1f) posN=(%.1f,%.1f,%.1f,%.1f)",
                   g_imf[0].pos[0], g_imf[0].pos[1], g_imf[0].pos[2], g_imf[0].pos[3],
                   g_imf[n - 1].pos[0], g_imf[n - 1].pos[1], g_imf[n - 1].pos[2], g_imf[n - 1].pos[3]);
            HLOG_I("  uv0=(%.3f,%.3f) uvN=(%.3f,%.3f) col0=(%.2f,%.2f,%.2f,%.2f)",
                   g_imf[0].uv[0], g_imf[0].uv[1], g_imf[n - 1].uv[0], g_imf[n - 1].uv[1],
                   g_imf[0].col[0], g_imf[0].col[1], g_imf[0].col[2], g_imf[0].col[3]);
        }
    } else
    {
        static unsigned nvdraw;
        if (nvdraw < 12 && n > 0) {
            struct ID3D11ShaderResourceView *s = sb_tex_get();
            nvdraw++;
            HLOG_I("VB draw #%u: prim=%u n=%u vs=0x%X stride=? tex=%d xptr=0x%X",
                   nvdraw, prim, n, g_im_shader, s ? 1 : 0, sb_tex_xptr());
            HLOG_I("  pos0=(%.1f,%.1f,%.1f,%.1f) posN=(%.1f,%.1f,%.1f,%.1f)",
                   g_im_buf[0][0][0], g_im_buf[0][0][1],
                   g_im_buf[0][0][2], g_im_buf[0][0][3],
                   g_im_buf[n - 1][0][0], g_im_buf[n - 1][0][1],
                   g_im_buf[n - 1][0][2], g_im_buf[n - 1][0][3]);
            HLOG_I("  uv0=(%.3f,%.3f) uvN=(%.3f,%.3f) col0=(%.2f,%.2f,%.2f,%.2f)",
                   g_im_buf[0][9][0], g_im_buf[0][9][1],
                   g_im_buf[n - 1][9][0], g_im_buf[n - 1][9][1],
                   g_im_buf[0][3][0], g_im_buf[0][3][1],
                   g_im_buf[0][3][2], g_im_buf[0][3][3]);
        }
    }
    if (g_cfg.rq_diag >= 4) { /* DIAG(TEXADDR,W84): Rohbytes der ersten 3 Vertices + Stride */
        unsigned q3;
        g_ta_stride = stride; g_ta_nraw = 0;
        __try {
            for (q3 = 0; q3 < 3u && q3 < n; q3++) {
                unsigned vi3 = (idx != NULL) ? (unsigned)idx[q3] + base_vtx : start + q3;
                memcpy(g_ta_raw[q3], vdata + (size_t)vi3 * stride, stride < 32u ? stride : 32u);
                g_ta_nraw++;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) { g_ta_nraw = 0; }
    }
    g_im_draws++;
    if (prim < 16) {
        g_im_prim_hist[prim]++;
    }
    g_im_nverts = n;
    g_im_prim = prim;
    sb_ctx_enter(); /* A6 ctx_lock (VB-Submit; keine Returns bis leave) */
    g_im_col_slot = 3;
    g_im_col_written = 1; /* VB-Farben sind explizit (Decl/Weiss), nie stale */
    g_im_force3d = (!d->is_rhw && (d->pos.fmt == 0x32u || d->pos.fmt == 0x42u || d->pos.fmt == 0x35u)) ? 1 : 0; /* W311: SHORT3 (nur LoC, loc_short3) = Modellkoordinaten */
    s_im_vb_short3 = (d->pos.fmt == 0x35u); /* W311: nie UI-/Film-Quad (lin_rhw_range) */
    g_submit_vb = 1; /* DIAG(MOVIE): VB-Pfad */
    sb_im_submit();
    g_im_nverts = 0;
    g_im_force3d = 0;
    s_im_vb_short3 = 0;
    g_im_fast = 0; /* PERF(IM-PERF,W99) */
    if (g_cfg.shading) { rq_vb_raw_clear(); } /* SHADE-PERF (W80) */
    sb_ctx_leave();
}

/* Row-major 4x4-Multiplikation (D3DMATRIX-Konvention): C = A*B. */
static void sb_mat4_mul(float out[16], const float a[16], const float b[16])
{
    int i, j, k;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            float s = 0.0f;
            for (k = 0; k < 4; k++) {
                s += a[i * 4 + k] * b[k * 4 + j];
            }
            out[i * 4 + j] = s;
        }
    }
}

/* FIX(WORLDVIEW,W65): 1 = aktueller Pixel-Shader liest Textur-Stufe 0 nicht
 * (D3DPIXELSHADERDEF.PSTextureModes, Bits 0-4 = Stufe 0, 0 = NONE). PS-Handle
 * = Struct mit Zeiger auf die Definition an +8 (TEX3D-Dump: raw[2]),
 * PSTextureModes an Def+0xD8. Ohne PS (Fixed Function) oder unlesbar
 * -> 0 (Stage-0-Textur wird gesampelt). */
static int ps_stage0_none(void)
{
    int none = 0;
    if (!g_im_pshader) { return 0; }
    __try {
        unsigned base = g_im_pshader & ~1u;
        unsigned pdef = *(unsigned *)(uintptr_t)(base + 8u);
        if (pdef >= 0x10000u && pdef < SB_HOST_LIM()) { /* W315 */
            unsigned tm = *(unsigned *)(uintptr_t)(pdef + 0xD8u);
            none = ((tm & 0x1Fu) == 0u) ? 1 : 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { none = 0; }
    return none;
}

/* FIX(WORLDVIEW,W65): Nachmatrix Clip -> RT-NDC fuer Clip-Raum-Draws in ein
 * RT mit Teil-Viewport (row-major, out = pos x M). Xbox-Tail: px = x/w *
 * vw/2 + vw/2 + vx, py = -y/w * vh/2 + vh/2 + vy; D3D11 bildet NDC aufs ganze
 * RT (rw x rh) ab -> x' = x*vw/rw + w*((vw+2vx)/rw - 1),
 * y' = y*vh/rh + w*(1 - (vh+2vy)/rh), z/w unveraendert (wie bisher: z/w in
 * [0,1], P2-Pfad identisch). 0 = kein RT / voller Viewport (Identitaet). */
static int rt_vp_matrix(float m[16])
{
    unsigned rw = 0, rh = 0;
    float vx, vy, vw, vh;
    if (!rtt_active()) { return 0; }
    rtt_cur_dims(&rw, &rh);
    if (!rw || !rh || !g_vp_game.w || !g_vp_game.h) { return 0; }
    if (g_vp_game.x == 0 && g_vp_game.y == 0 && g_vp_game.w == rw && g_vp_game.h == rh) { return 0; }
    vx = (float)g_vp_game.x; vy = (float)g_vp_game.y;
    vw = (float)g_vp_game.w; vh = (float)g_vp_game.h;
    memset(m, 0, 16 * sizeof(float));
    m[0] = vw / (float)rw;
    m[12] = (vw + 2.0f * vx) / (float)rw - 1.0f;
    m[5] = vh / (float)rh;
    m[13] = 1.0f - (vh + 2.0f * vy) / (float)rh;
    m[10] = 1.0f;
    m[15] = 1.0f;
    return 1;
}

/* SIDESMEAR (W45): Selbst-Sampling-Test: bildet die Unbind-Entscheidung aus
 * sb_rtt_lookup exakt ab (erster Data-Match + Dims + rtt/srv + bound==i).
 * Trifft zu, bindet der erste Textur-Zugriff im Draw auf BB um, waehrend das
 * MVP schon fuers RT gerechnet ist -> RT-gemappter Draw landet Vollbild auf
 * BB (Seiten-Schmier statt Pillarbox, s. BERICHT W45). Aktion
 * (rtt_selfclip=1): Draw per Scissor auf die Aspect-Box einclippen -> Seiten
 * schwarz, Mitte/S40/Draw-Folge exakt wie bisher (der folgende Wash-Draw
 * entweicht weiter wie bisher, sonst deckt er die Welt in S40 zu). */
static unsigned g_rtt_self_n;
static int rtt_self_sample(void)
{
    unsigned xp, data = 0, c0 = 0, tfmt = 0, tsize = 0, tw = 0, th = 0;
    int i;
    xp = sb_tex_xptr();
    if (!xp) { return 0; }
    __try {
        data = *(unsigned *)(uintptr_t)(xp + 4u);
        c0 = *(unsigned *)(uintptr_t)xp;
        tfmt = *(unsigned *)(uintptr_t)(xp + 12u);
        tsize = *(unsigned *)(uintptr_t)(xp + 16u);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (!data) { return 0; }
    for (i = 0; i < g_rtt_n; i++) {
        if (g_rtt[i].surf && g_rtt[i].data == data && !g_rtt[i].isdepth) { break; }
    }
    if (i >= g_rtt_n) { return 0; }
    if (c0 == 0xC0002u) { tw = 640; th = 480; }
    else if (!rtt_dims(tfmt, tsize, &tw, &th)) { return 0; }
    if (!tw || tw != g_rtt[i].w || th != g_rtt[i].h) { return 0; }
    if (!g_cfg.rtt || !g_rtt[i].srv) { return 0; }
    return (g_rtt_bound == i) ? 1 : 0;
}

/* SIDESMEAR: Clip an/aus (nur um den Draw, stellt exakt wieder her).
 * rc = NULL: Aspect-Box (Selbst-Sampling), sonst das uebergebene Rechteck (W657 rhw_fbclip). */
static void sb_selfclip_begin(const D3D11_RECT *rcin)
{
    unsigned bx, by, bw, bh;
    D3D11_RECT rc;
    if (!g_rs_scis) { return; }
    if (rcin) {
        rc = *rcin;
    } else {
        sb_aspect_box(&bx, &by, &bw, &bh);
        rc.left = (LONG)bx; rc.top = (LONG)by;
        rc.right = (LONG)(bx + bw); rc.bottom = (LONG)(by + bh);
    }
    sb_ctx_enter();
    ID3D11DeviceContext_RSSetState(g_ctx, g_rs_scis);
    ID3D11DeviceContext_RSSetScissorRects(g_ctx, 1, &rc);
    sb_ctx_leave();
}

/* W657 FIX(ISSUE191) rhw_fbclip: 2D-Draw (RHW) mit Vertices ausserhalb des Xbox-Framebuffers auf dessen Bild unter
 * der fertigen 2D-MVP clippen (inkl. Cockpit-Zoom W191, LoC-Komposition); Rechnung + Begruendung render_fbclip.h.
 * Draws ganz im Framebuffer bleiben unberuehrt (kein Zustandswechsel). 1 = Clip noetig, rc gesetzt. */
static unsigned g_fbclip_n;
static int rhw_fbclip_rect(const float *mvp, const float *pb, size_t pst, unsigned n, float vw, float vh,
                           D3D11_RECT *rc)
{
    float mnx = 1e30f, mxx = -1e30f, mny = 1e30f, mxy = -1e30f;
    long r[4];
    unsigned q;
    if (!pb || !n) { return 0; }
    for (q = 0; q < n; q++) {
        const float *p = pb + (size_t)q * pst; /* pst in floats (wie IMPOS) */
        if (p[0] < mnx) { mnx = p[0]; }
        if (p[0] > mxx) { mxx = p[0]; }
        if (p[1] < mny) { mny = p[1]; }
        if (p[1] > mxy) { mxy = p[1]; }
    }
    if (!sb_fbclip_calc(mvp, mnx, mxx, mny, mxy, vw, vh, g_bb_w, g_bb_h, r)) { return 0; }
    rc->left = (LONG)r[0]; rc->top = (LONG)r[1]; rc->right = (LONG)r[2]; rc->bottom = (LONG)r[3];
    g_fbclip_n++;
    if (g_fbclip_n <= 4u || (g_fbclip_n % 5000u) == 0u) {
        HLOG_I("RHW fbclip #%u (W657): f=%u x=%.1f..%.1f y=%.1f..%.1f (Xbox %gx%g) -> Scissor %ld,%ld-%ld,%ld", g_fbclip_n,
               g_present_no, mnx, mxx, mny, mxy, vw, vh, r[0], r[1], r[2], r[3]);
    }
    return 1;
}
/* FIX(W747 #230) loc_cull: 3D-Dreiecke mit der CullMode des Spiels (Regel und Begruendung render_cull.h). Der gerade
 * gebundene Rasterizer-Zustand (Standard, Scissor, Schattenpass mit Polygon-Offset ...) bleibt in allem gleich, nur
 * CullMode wechselt: Variante je vollstaendiger Beschreibung (Tabelle), nach dem Draw wieder der alte Zustand. Die
 * Aufzeichnung der Zwischenbilder uebernimmt den Zustand je Draw (ip_snap), Wiedergaben cullen also gleich. */
#define IM_CULL_N 16
static struct { D3D11_RASTERIZER_DESC d; ID3D11RasterizerState *s; } g_im_cull[IM_CULL_N];
static unsigned g_im_cull_n;
static int im_cull_begin(ID3D11RasterizerState **prev)
{
    extern unsigned sb_render_cullmode(void);
    const int want = sb_cull_mode_d3d11(sb_render_cullmode());
    ID3D11RasterizerState *cur = NULL;
    D3D11_RASTERIZER_DESC d;
    unsigned q;
    if (want == (int)D3D11_CULL_NONE) { return 0; }
    ID3D11DeviceContext_RSGetState(g_ctx, &cur);
    if (cur) { ID3D11RasterizerState_GetDesc(cur, &d); }
    else { memset(&d, 0, sizeof d); d.FillMode = D3D11_FILL_SOLID; d.CullMode = D3D11_CULL_BACK; d.DepthClipEnable = TRUE; }
    if ((int)d.CullMode == want) { if (cur) { ID3D11RasterizerState_Release(cur); } return 0; }
    d.CullMode = (D3D11_CULL_MODE)want;
    for (q = 0; q < g_im_cull_n && memcmp(&g_im_cull[q].d, &d, sizeof d) != 0; q++) { }
    if (q == g_im_cull_n) {
        if (q >= IM_CULL_N || FAILED(ID3D11Device_CreateRasterizerState(g_dev, &d, &g_im_cull[q].s)) || !g_im_cull[q].s) {
            if (cur) { ID3D11RasterizerState_Release(cur); }
            return 0;
        }
        g_im_cull[q].d = d;
        g_im_cull_n++;
        HLOG_I("LOCCULL: Rasterizer-Variante #%u cull=%d scissor=%d bias=%d f=%u (W747)", g_im_cull_n, (int)d.CullMode,
               (int)d.ScissorEnable, (int)d.DepthBias, g_present_no);
    }
    ID3D11DeviceContext_RSSetState(g_ctx, g_im_cull[q].s);
    *prev = cur;
    return 1;
}
static void im_cull_end(ID3D11RasterizerState *prev)
{
    ID3D11DeviceContext_RSSetState(g_ctx, prev);
    if (prev) { ID3D11RasterizerState_Release(prev); }
}

static void sb_selfclip_end(void)
{
    if (!g_rs_scis || !g_rs_norm) { return; }
    sb_ctx_enter();
    ID3D11DeviceContext_RSSetState(g_ctx, g_rs_norm);
    sb_ctx_leave();
}

/* FIX(TEXADDR,W84): Adressmodus der Stufe 0 im alten Pfad. Bisher war der
 * Sampler s0 immer CLAMP (Init in render_shader.c). Der Missionsboden nutzt
 * NORMSHORT2-UVs in [-1,1] (oT0 = v3, kein Texgen) mit Adressmodus WRAP/
 * MIRROR (D3DTSS_ADDRESSU/V, Deferred-TextureStates 0x21A8B0) - CLAMP zog
 * die Randtexel ueber alle Flaechen mit UV < 0 bzw. > 1 ("Marmor"-Muster,
 * Nutzer-Playtest 3.11.). tex_addr=1: Werte des Spiels (0 = nie gesetzt ->
 * CLAMP), tex_addr=2: 0 -> WRAP (D3D-Grundzustand). Nur in der Mission. */
ID3D11SamplerState *g_ta_smp;           /* Sampler des laufenden alten Draws (NULL = Init-CLAMP) */
static ID3D11SamplerState *g_ta_cache[6][6], *g_ta_def;
static ID3D11SamplerState *g_ta_bound = (ID3D11SamplerState *)1; /* 1 = unbekannt */
unsigned g_ta_hist[6][6];               /* DIAG: Draws je (au, av) */
static int g_ta_oob;                    /* DIAG: UV ausserhalb [0,1] (erste 64 Vertices) */
static int g_ta_uvslot;                 /* DIAG: UV-Slot des Draws */
ID3D11SamplerState *sb_ta_sampler(unsigned au, unsigned av)
{
    static const D3D11_TEXTURE_ADDRESS_MODE am[6] = {
        D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_MIRROR,
        D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_BORDER, D3D11_TEXTURE_ADDRESS_CLAMP };
    D3D11_SAMPLER_DESC sd;
    if (au > 5u) { au = 0; }
    if (av > 5u) { av = 0; }
    if (au == 0 && av == 0) {
        if (!g_ta_def) { au = 0; } else { return g_ta_def; }
    } else if (g_ta_cache[au][av]) {
        return g_ta_cache[au][av];
    }
    memset(&sd, 0, sizeof sd); /* = Init-Sampler des IM-Pfads (render_shader.c) */
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = am[au]; sd.AddressV = am[av]; sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxAnisotropy = 1;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (au == 0 && av == 0) {
        if (FAILED(ID3D11Device_CreateSamplerState(g_dev, &sd, &g_ta_def))) { g_ta_def = NULL; }
        return g_ta_def;
    }
    if (FAILED(ID3D11Device_CreateSamplerState(g_dev, &sd, &g_ta_cache[au][av]))) {
        g_ta_cache[au][av] = NULL;
    }
    return g_ta_cache[au][av];
}
static unsigned sb_ta_u32(unsigned a)
{
    unsigned v = 0;
    __try { v = *(volatile unsigned *)(uintptr_t)a; }
    __except (EXCEPTION_EXECUTE_HANDLER) { v = 0; }
    return v;
}
/* Waehlt/bindet s0 fuer den alten Draw. Shading-Draws binden selbst
 * (rq_bind/rq_draw) -> danach ist der gebundene Sampler unbekannt. */
static int g_ta_mfx; /* MONITOR-FX (W105): Sampler fuer Wash umgestellt -> naechster Draw stellt zurueck */
static void sb_ta_apply(int has_tex)
{
    ID3D11SamplerState *want = NULL;
    g_ta_smp = NULL;
    if (g_rq_active) { g_ta_bound = (ID3D11SamplerState *)1; return; }
    if (g_mfx_kind == MFX_WASH && has_tex) {
        /* MONITOR-FX (W105): Wash-UVs 0..330 brauchen den Adressmodus des
         * Spiels (FUN_00016d70/174d0/17710 setzen ADDRESSU/V = 1 WRAP vor
         * dem Draw, danach 3 CLAMP) - auch bei tex_addr=0. */
        unsigned au = sb_ta_u32(SBA(0x21A8B0u)), av = sb_ta_u32(SBA(0x21A8B4u));
        if (au > 5u) { au = 0; }
        if (av > 5u) { av = 0; }
        if (au || av) { want = sb_ta_sampler(au, av); }
        g_ta_mfx = 1;
    } else if (g_cfg.tex_addr && has_tex && rq_in_mission()) {
        unsigned au = sb_ta_u32(SBA(0x21A8B0u)), av = sb_ta_u32(SBA(0x21A8B4u));
        if (au > 5u) { au = 0; }
        if (av > 5u) { av = 0; }
        g_ta_hist[au][av]++;
        if (g_cfg.tex_addr >= 2) { if (!au) { au = 1; } if (!av) { av = 1; } }
        if (au || av) { want = sb_ta_sampler(au, av); }
    }
    g_ta_smp = want;
    if (!want) { want = sb_ta_sampler(0, 0); }
    if (want && want != g_ta_bound) {
        ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 1, &want);
        g_ta_bound = want;
    }
}

/* DIAG(TEXADDR,W84, rq_diag>=1): je (VS, Textur, ADDRESSU/V) einmal UV-Bereich
 * des alten Draws + Textur-Dimensionen (max. 80 Zeilen), dazu alle 3000
 * Bilder die Verteilung der Adressmodi (TEXADDRH). */
void rq_dump_srv(ID3D11ShaderResourceView *srv, unsigned xptr); /* render_combiner.c */
static void sb_ta_diag(const im_vertex_t *out, unsigned nout, int rhw)
{
    static unsigned keys[80], nk, lastf, epoch, ndump;
    unsigned au = sb_ta_u32(SBA(0x21A8B0u)), av = sb_ta_u32(SBA(0x21A8B4u));
    unsigned key = (g_im_shader * 16777619u) ^ (sb_tex_xptr() * 2654435761u) ^ (au << 4) ^ av ^ ((unsigned)rhw << 9);
    unsigned i, w = 0, h = 0;
    float mnu = 1e30f, mxu = -1e30f, mnv = 1e30f, mxv = -1e30f;
    if (g_present_no / 3000u != lastf) {
        unsigned a, b;
        char buf[256]; int p = 0;
        lastf = g_present_no / 3000u;
        for (a = 0; a < 6; a++) { for (b = 0; b < 6; b++) {
            if (g_ta_hist[a][b] && p < 220) { p += sprintf_s(buf + p, sizeof buf - p, " %u/%u=%u", a, b, g_ta_hist[a][b]); }
        } }
        if (p) { HLOG_W("TEXADDRH f=%u tex_addr=%d:%s", g_present_no, g_cfg.tex_addr, buf); }
    }
    if (g_present_no / 20000u != epoch) { epoch = g_present_no / 20000u; nk = 0; ndump = 0; } /* je 20000 Bilder neu */
    { unsigned q2; for (q2 = 0; q2 < nout && q2 < 64u; q2++) { if (out[q2].uv[0] < -0.01f || out[q2].uv[0] > 1.01f || out[q2].uv[1] < -0.01f || out[q2].uv[1] > 1.01f) { break; } }
      g_ta_oob = (q2 < nout && q2 < 64u) ? 1 : 0; }
    if (g_cfg.rq_diag >= 3 && !rhw && rtt_active() && (g_cfg.rq_diag >= 4 || nout >= 300u || g_ta_oob || au == 1u || au == 2u || av == 1u || av == 2u)) { /* Welt im RT: grosse Draws / WRAP / UV ausserhalb (rq_diag>=4: alle), je Textur einmal */
        static unsigned wx[160], nwx, wep;
        unsigned xp = sb_tex_xptr(), q;
        if (g_present_no / 20000u != wep) { wep = g_present_no / 20000u; nwx = 0; }
        for (q = 0; q < nwx; q++) { if (wx[q] == xp) { break; } }
        if (q == nwx && nwx < 160u) {
            ID3D11ShaderResourceView *sv = sb_tex_get();
            float a0 = 1e30f, a1 = -1e30f, b0 = 1e30f, b1 = -1e30f;
            wx[nwx++] = xp;
            for (q = 0; q < nout; q++) {
                if (out[q].uv[0] < a0) { a0 = out[q].uv[0]; } if (out[q].uv[0] > a1) { a1 = out[q].uv[0]; }
                if (out[q].uv[1] < b0) { b0 = out[q].uv[1]; } if (out[q].uv[1] > b1) { b1 = out[q].uv[1]; }
            }
            sb_tex_dims(&w, &h);
            HLOG_W("TEXADDRW f=%u vs=0x%X ps=0x%X xp=0x%X %ux%u fmt=0x%08X n=%u uv=[%.3f,%.3f]x[%.3f,%.3f] addr=%u/%u col0=(%.2f,%.2f,%.2f,%.2f)",
                   g_present_no, g_im_shader, g_im_pshader, xp, w, h, sb_ta_u32(xp + 0xCu), nout, a0, a1, b0, b1, au, av, out[0].col[0], out[0].col[1], out[0].col[2], out[0].col[3]);
            if (sv) { rq_dump_srv(sv, xp); }
        }
        if (g_cfg.rq_diag >= 4 && w >= 1024u && h >= 1024u) { /* Boden-Kandidat: Vertices */
            static unsigned nv4, ep4;
            if (g_present_no / 20000u != ep4) { ep4 = g_present_no / 20000u; nv4 = 0; }
            if (nv4 < 12u) {
                char rb[200]; int ro = 0; unsigned k4, j4;
                nv4++;
                sb_tex_dims(&w, &h);
                for (k4 = 0; k4 < g_ta_nraw && k4 < 2u; k4++) {
                    for (j4 = 0; j4 < g_ta_stride && j4 < 32u && ro < 180; j4++) { ro += sprintf_s(rb + ro, sizeof rb - ro, "%02X", g_ta_raw[k4][j4]); }
                    if (ro < 190) { rb[ro++] = '|'; rb[ro] = 0; }
                }
                HLOG_W("TEXADDRG f=%u xp=0x%X n=%u vb=%d uvslot=%d stride=%u raw=%s", g_present_no, xp, nout, g_submit_vb, g_ta_uvslot, g_ta_stride, ro ? rb : "-");
                for (k4 = 1; k4 < (unsigned)IM_SLOTS && k4 < 16u; k4++) {
                    const float *r4 = g_im_buf[0][k4];
                    if (r4[0] != 0.0f || r4[1] != 0.0f || r4[2] != 0.0f || r4[3] != 0.0f) {
                        HLOG_W("TEXADDRG   slot%u v0=(%.5f,%.5f,%.5f,%.5f) v1=(%.5f,%.5f,%.5f,%.5f)", k4, r4[0], r4[1], r4[2], r4[3],
                               g_im_buf[1][k4][0], g_im_buf[1][k4][1], g_im_buf[1][k4][2], g_im_buf[1][k4][3]);
                    }
                }
                for (k4 = 0; k4 < nout && k4 < 6u; k4++) {
                    HLOG_W("TEXADDRG   v%u pos=(%.2f,%.2f,%.2f) uv=(%.5f,%.5f)", k4, out[k4].pos[0], out[k4].pos[1], out[k4].pos[2], out[k4].uv[0], out[k4].uv[1]);
                }
            }
        }
    }
    for (i = 0; i < nk; i++) { if (keys[i] == key) { return; } }
    if (nk >= 80u) { return; }
    keys[nk++] = key;
    if (g_cfg.rq_diag >= 3 && !rhw && nout >= 6u && ndump < 12u) { /* Welt-Draw: Textur + erste Vertices */
        ID3D11ShaderResourceView *sv = sb_tex_get();
        ndump++;
        HLOG_W("TEXADDRV f=%u xp=0x%X v0..5 uv=(%.4f,%.4f)(%.4f,%.4f)(%.4f,%.4f)(%.4f,%.4f)(%.4f,%.4f)(%.4f,%.4f) pos0=(%.1f,%.1f,%.1f) pos1=(%.1f,%.1f,%.1f) pos2=(%.1f,%.1f,%.1f)",
               g_present_no, sb_tex_xptr(), out[0].uv[0], out[0].uv[1], out[1].uv[0], out[1].uv[1], out[2].uv[0], out[2].uv[1],
               out[3].uv[0], out[3].uv[1], out[4].uv[0], out[4].uv[1], out[5].uv[0], out[5].uv[1],
               out[0].pos[0], out[0].pos[1], out[0].pos[2], out[1].pos[0], out[1].pos[1], out[1].pos[2],
               out[2].pos[0], out[2].pos[1], out[2].pos[2]);
        if (sv) { rq_dump_srv(sv, sb_tex_xptr()); }
    }
    for (i = 0; i < nout; i++) {
        if (out[i].uv[0] < mnu) { mnu = out[i].uv[0]; } if (out[i].uv[0] > mxu) { mxu = out[i].uv[0]; }
        if (out[i].uv[1] < mnv) { mnv = out[i].uv[1]; } if (out[i].uv[1] > mxv) { mxv = out[i].uv[1]; }
    }
    sb_tex_dims(&w, &h);
    HLOG_W("TEXADDR f=%u vs=0x%X xp=0x%X %ux%u ps=0x%X rhw=%d addr=%u/%u filt=%u/%u n=%u uv=[%.3f,%.3f]x[%.3f,%.3f] tgt=%s",
           g_present_no, g_im_shader, sb_tex_xptr(), w, h, g_im_pshader, rhw, au, av,
           sb_ta_u32(SBA(0x21A8B0u) + 3u * 4u), sb_ta_u32(SBA(0x21A8B0u) + 4u * 4u), nout, mnu, mxu, mnv, mxv,
           rtt_active() ? "RT" : "BB");
}

/* W253 DRAW-OPT im_cb_ring: Draw-Konstanten der Uebergabe (MVP 64 B + has_tex
 * 4 B, Rest des 80-B-Puffers) in einen Ring aus 256-B-Plaetzen statt Map(DISCARD)
 * des 80-B-Puffers g_im_cb je Draw. Map NO_OVERWRITE (DISCARD nur beim Umlauf),
 * Bindung b0 (VS+PS) per Versatz (D3D11.1 VSSetConstantBuffers1, Fenster 16
 * Konstanten). Folgesatz gleich dem letzten geschriebenen -> kein Map, gleicher
 * Platz. Platzrest (Byte 68..255) = 0: Lesezugriffe ausserhalb der 68 Byte
 * liefern wie beim 80-B-Puffer 0 bzw. die nie geschriebenen Fuellbytes.
 * Fehlt D3D11.1 (Versatz oder NO_OVERWRITE auf Konstantenpuffern), bleibt der
 * alte Pfad. Nur Spiel-Thread unter ctx_lock (wie g_im_cb). */
#define IMCB_SLOTS 4096u /* 1 MB */
static ID3D11Buffer *g_imcb;
static ID3D11DeviceContext1 *g_imcb_c1;
static int g_imcb_st; /* 0 = offen, 1 = bereit, -1 = nicht verfuegbar */
static unsigned g_imcb_pos, g_imcb_slot = 0xFFFFFFFFu;
static unsigned g_imcb_data[17];
static int imcb_init(void)
{
    D3D11_FEATURE_DATA_D3D11_OPTIONS fo;
    D3D11_BUFFER_DESC bd;
    g_imcb_st = -1;
    if (!g_dev || !g_ctx) { return 0; }
    memset(&fo, 0, sizeof fo);
    if (FAILED(ID3D11Device_CheckFeatureSupport(g_dev, D3D11_FEATURE_D3D11_OPTIONS, &fo, sizeof fo)) ||
        !fo.ConstantBufferOffsetting || !fo.MapNoOverwriteOnDynamicConstantBuffer) {
        HLOG_W("DRAWOPT im_cb_ring: D3D11.1-Konstantenfenster fehlen -> alter Pfad");
        return 0;
    }
    if (FAILED(ID3D11DeviceContext_QueryInterface(g_ctx, &IID_ID3D11DeviceContext1, (void **)&g_imcb_c1)) || !g_imcb_c1) {
        g_imcb_c1 = NULL;
        HLOG_W("DRAWOPT im_cb_ring: ID3D11DeviceContext1 fehlt -> alter Pfad");
        return 0;
    }
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = IMCB_SLOTS * 256u;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &g_imcb)) || !g_imcb) {
        g_imcb = NULL;
        HLOG_W("DRAWOPT im_cb_ring: Ringpuffer nicht anlegbar -> alter Pfad");
        return 0;
    }
    g_imcb_st = 1;
    g_dsc.c1 = g_imcb_c1; g_dsc.ring = g_imcb; /* W253: Nachbindung gesicherter Ring-Fenster (render_dsc.h) */
    HLOG_I("DRAWOPT im_cb_ring: %u Plaetze a 256 B, ctx1%sgleich ctx", IMCB_SLOTS,
           ((void *)g_imcb_c1 == (void *)g_ctx) ? " " : " un");
    return 1;
}
/* 68 Byte (MVP + has_tex) in den Ring; Rueckgabe Platz oder -1 (alter Pfad). */
static int imcb_put(const unsigned *d)
{
    D3D11_MAPPED_SUBRESOURCE m;
    unsigned char *p;
    if (g_imcb_st == 0) { imcb_init(); }
    if (g_imcb_st < 0) { return -1; }
    if (g_imcb_slot != 0xFFFFFFFFu && memcmp(d, g_imcb_data, sizeof g_imcb_data) == 0) {
        g_dsc.cnt[DSC_N_CBREUSE]++;
        return (int)g_imcb_slot;
    }
    if (g_imcb_pos >= IMCB_SLOTS) { g_imcb_pos = 0; }
    if (FAILED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_imcb, 0,
                                       g_imcb_pos ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        g_imcb_slot = 0xFFFFFFFFu;
        return -1;
    }
    p = (unsigned char *)m.pData + (size_t)g_imcb_pos * 256u;
    memcpy(p, d, sizeof g_imcb_data);
    memset(p + sizeof g_imcb_data, 0, 256u - sizeof g_imcb_data);
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_imcb, 0);
    memcpy(g_imcb_data, d, sizeof g_imcb_data);
    g_imcb_slot = g_imcb_pos++;
    g_dsc.cnt[DSC_N_CBMAP]++;
    return (int)g_imcb_slot;
}
static void imcb_bind(int slot)
{
    UINT first = (UINT)slot * 16u, num = 16u;
    g_dsc.ringf[0] = g_dsc.ringf[1] = first;
    ID3D11DeviceContext1_VSSetConstantBuffers1(g_imcb_c1, 0, 1, &g_imcb, &first, &num);
    ID3D11DeviceContext1_PSSetConstantBuffers1(g_imcb_c1, 0, 1, &g_imcb, &first, &num);
}

static void sb_im_submit_body(void);
/* DIAG(ISSUE-GEO, Steelbound#40): Draw-Daten fuer heli_draw_diag (hooks_d3d.c) sammeln:
 * Modellraum-Huelle der Rohpositionen, Textur/PS, Farbe/UV der ersten 4 Vertices
 * (fast: umgewandelt; sonst Slots v2/v3). Nur mit [log] heli_call > 0 gerufen. */
extern void heli_draw_diag(const float *mvp, unsigned n, unsigned vs);
extern float g_heli_bb[6], g_heli_cu[4][6], g_heli_pq[4][3];
extern unsigned g_heli_prim;
extern unsigned g_heli_xp, g_heli_ps;
extern int g_heli_fast;
static void heli_diag_submit(const float *mvp, const float *pb, size_t pst, unsigned n, int fast, unsigned vs)
{
    unsigned q;
    int c;
    g_heli_bb[0] = g_heli_bb[1] = g_heli_bb[2] = 1e30f;
    g_heli_bb[3] = g_heli_bb[4] = g_heli_bb[5] = -1e30f;
    for (q = 0; q < n; q++) {
        const float *pq = pb + (size_t)q * pst;
        for (c = 0; c < 3; c++) {
            if (pq[c] < g_heli_bb[c]) { g_heli_bb[c] = pq[c]; }
            if (pq[c] > g_heli_bb[3 + c]) { g_heli_bb[3 + c] = pq[c]; }
        }
    }
    g_heli_xp = sb_tex_xptr();
    g_heli_ps = g_im_pshader;
    g_heli_fast = fast;
    g_heli_prim = g_im_prim;
    for (q = 0; q < 4u && q < n; q++) {
        const float *col = fast ? g_imf[q].col : g_im_buf[q][2];
        g_heli_cu[q][0] = col[0]; g_heli_cu[q][1] = col[1]; g_heli_cu[q][2] = col[2]; g_heli_cu[q][3] = col[3];
        g_heli_cu[q][4] = fast ? g_imf[q].uv[0] : g_im_buf[q][3][0];
        g_heli_cu[q][5] = fast ? g_imf[q].uv[1] : g_im_buf[q][3][1];
        g_heli_pq[q][0] = pb[(size_t)q * pst]; g_heli_pq[q][1] = pb[(size_t)q * pst + 1]; g_heli_pq[q][2] = pb[(size_t)q * pst + 2];
    }
    heli_draw_diag(mvp, n, vs);
}


/* DIAG(IM-PERF,W99, im_fast=2): Selbstpruefung des schnellen Wegs gegen den
 * alten im selben Lauf. a) Dekodierung + Umwandlung: g_imf[i] gegen die
 * Umwandlung der g_im_buf-Slots (Farb-Slot 3, Weiss-Fallback, UV-Slot nach
 * der alten allzero/Slot-2-Regel); b) Expansion: alte exp-Schleifen (mit
 * Kappung) gegen im_fast_expand; c) Interp-Stichproben (Hash ueber die
 * expandierten Vertices gegen die Quell-Abbildung). Zeile IMCHK. */
static unsigned g_ichk_draws, g_ichk_dec, g_ichk_exp, g_ichk_cnt, g_ichk_hash, g_ichk_slot;
static unsigned g_ichk_ibd, g_ichk_ib; /* W264: Draws mit Indexpuffer-Muster / davon abweichend */
static im_vertex_t g_ichk_a[IM_VB_MAX * 3], g_ichk_b[IM_VB_MAX];
static void im_fast_check_decode(unsigned n)
{
    unsigned i, uvs = 9, bad = 0;
    int allzero = 1, any2 = 0;
    for (i = 0; i < n; i++) { if (g_im_buf[i][9][0] != 0.0f || g_im_buf[i][9][1] != 0.0f) { allzero = 0; break; } }
    if (allzero) {
        for (i = 0; i < n; i++) { if (g_im_buf[i][2][0] != 0.0f || g_im_buf[i][2][1] != 0.0f) { any2 = 1; break; } }
        if (any2) { uvs = 2; g_ichk_slot++; }
    }
    for (i = 0; i < n && i < IM_VB_MAX; i++) {
        im_vertex_t r;
        const float *c = g_im_buf[i][g_im_col_slot >= 0 ? g_im_col_slot : 3];
        int zero_fb = (c[3] == 0.0f && c[0] == 0.0f && c[1] == 0.0f && c[2] == 0.0f);
        float cc[4];
        memcpy(r.pos, g_im_buf[i][0], 16);
        if (g_im_col_written) { zero_fb = 0; }
        memcpy(cc, g_imf[i].col, 16);
        if (zero_fb) { r.col[0] = r.col[1] = r.col[2] = r.col[3] = 1.0f; } else { memcpy(r.col, c, 16); }
        r.uv[0] = g_im_buf[i][uvs][0]; r.uv[1] = g_im_buf[i][uvs][1];
        if (memcmp(r.pos, g_imf[i].pos, 16) || memcmp(r.col, cc, 16) || memcmp(r.uv, g_imf[i].uv, 8)) { bad++; }
    }
    if (bad) {
        static unsigned nlog;
        g_ichk_dec++;
        if (nlog < 8) { nlog++; HLOG_W("IMCHK dec f=%u vs=0x%X n=%u bad=%u uvslot=%u", g_present_no, g_im_shader, n, bad, uvs); }
    }
}
static unsigned im_ref_expand(im_vertex_t *ex, im_vertex_t *src, unsigned prim, unsigned n)
{
    unsigned e = 0, i;
    switch (prim) { /* Kopie der alten Schleifen in sb_im_submit_body */
    case 3: if (n > 0 && n + 1 <= IM_VB_MAX) { memcpy(ex, src, n * sizeof *ex); ex[n] = src[0]; e = n + 1; } else { memcpy(ex, src, n * sizeof *ex); e = n; } break;
    case 6: case 7: case 10:
        for (i = 2; i < n && e + 3 <= IM_VB_MAX * 3u; i++) {
            if (prim == 6) { ex[e++] = src[i - 2]; ex[e++] = src[i - 1]; ex[e++] = src[i]; }
            else { ex[e++] = src[0]; ex[e++] = src[i - 1]; ex[e++] = src[i]; }
        }
        break;
    case 8: for (i = 0; i + 3 < n && e + 6 <= IM_VB_MAX * 3u; i += 4) { ex[e++] = src[i]; ex[e++] = src[i + 1]; ex[e++] = src[i + 2]; ex[e++] = src[i]; ex[e++] = src[i + 2]; ex[e++] = src[i + 3]; } break;
    case 9: for (i = 0; i + 3 < n && e + 6 <= IM_VB_MAX * 3u; i += 2) { ex[e++] = src[i]; ex[e++] = src[i + 1]; ex[e++] = src[i + 2]; ex[e++] = src[i]; ex[e++] = src[i + 2]; ex[e++] = src[i + 3]; } break;
    default: memcpy(ex, src, n * sizeof *ex); e = n; break;
    }
    return e > IM_VB_MAX ? IM_VB_MAX : e;
}
static void im_fast_expand(im_vertex_t *dst, const im_vertex_t *src, unsigned prim,
                           unsigned n, unsigned nout);
static void im_fast_check_expand(const im_vertex_t *src, unsigned prim, unsigned n, unsigned nout)
{
    unsigned e = im_ref_expand(g_ichk_a, (im_vertex_t *)src, prim, n), q, h = 2166136261u, i, step;
    g_ichk_draws++;
    if (e != nout) { g_ichk_cnt++; return; }
    im_fast_expand(g_ichk_b, src, prim, n, nout);
    if (memcmp(g_ichk_a, g_ichk_b, (size_t)nout * sizeof *g_ichk_b)) {
        static unsigned nlog;
        g_ichk_exp++;
        if (nlog < 8) { nlog++; HLOG_W("IMCHK exp f=%u prim=%u n=%u nout=%u", g_present_no, prim, n, nout); }
    }
    if (sb_im_ib_first(prim) != 0xFFFFFFFFu) { /* W264: Indexpuffer-Muster (Index k = sb_im_exp_src(prim, IM_VB_MAX, k)) gegen die alte Liste */
        unsigned k, bad = 0;
        g_ichk_ibd++;
        for (k = 0; k < nout; k++) {
            unsigned s = sb_im_exp_src(prim, IM_VB_MAX, k);
            if (s >= n || memcmp(&g_ichk_a[k], &src[s], sizeof src[s])) { bad++; }
        }
        if (bad) {
            static unsigned nlog2;
            g_ichk_ib++;
            if (nlog2 < 8) { nlog2++; HLOG_W("IMCHK2 ib f=%u prim=%u n=%u nout=%u bad=%u", g_present_no, prim, n, nout, bad); }
        }
    }
    step = nout > 64u ? nout / 64u : 1u;
    for (i = 0; i < nout; i += step) {
        const unsigned *w = (const unsigned *)src[sb_im_exp_src(prim, n, i)].pos;
        h = (h ^ w[0]) * 16777619u; h = (h ^ w[1]) * 16777619u; h = (h ^ w[2]) * 16777619u; h = (h ^ w[3]) * 16777619u;
    }
    for (q = 0; q < 4u; q++) {
        if (memcmp(g_ichk_a[(nout - 1u) * q / 3u].pos, src[sb_im_exp_src(prim, n, (nout - 1u) * q / 3u)].pos, 16)) { h ^= 1u; }
    }
    if ((h ^ nout) != sb_interp_hash(g_ichk_a, sizeof g_ichk_a[0], nout)) { g_ichk_hash++; }
}
void im_fast_check_present(unsigned f)
{
    if (g_cfg.im_fast != 2 || (f % 300u) != 0u || !g_ichk_draws) { return; }
    HLOG_I("IMCHK f=%u draws=%u dec_diff=%u exp_diff=%u count_diff=%u hash_diff=%u uvslot2=%u",
           f, g_ichk_draws, g_ichk_dec, g_ichk_exp, g_ichk_cnt, g_ichk_hash, g_ichk_slot);
    HLOG_I("IMCHK2 f=%u ib_draws=%u ib_diff=%u (W264 Indexpuffer-Muster gegen Liste)", f, g_ichk_ibd, g_ichk_ib);
}

/* PERF(IM-PERF,W99): die ersten nout Vertices der Primitiv-Expansion von src
 * (n Quell-Vertices) direkt nach dst (gemappter Puffer, nur schreiben) -
 * dieselbe Reihenfolge wie die exp-Schleifen in sb_im_submit_body. */
static void im_fast_expand(im_vertex_t *dst, const im_vertex_t *src, unsigned prim,
                           unsigned n, unsigned nout)
{
    unsigned e = 0, i;
    switch (prim) {
    case 6:
        for (i = 2; i < n && e + 3u <= nout; i++) {
            dst[e++] = src[i - 2]; dst[e++] = src[i - 1]; dst[e++] = src[i];
        }
        break;
    case 7: case 10:
        for (i = 2; i < n && e + 3u <= nout; i++) {
            dst[e++] = src[0]; dst[e++] = src[i - 1]; dst[e++] = src[i];
        }
        break;
    case 8:
        for (i = 0; i + 3 < n && e + 6u <= nout; i += 4) {
            dst[e++] = src[i]; dst[e++] = src[i + 1]; dst[e++] = src[i + 2];
            dst[e++] = src[i]; dst[e++] = src[i + 2]; dst[e++] = src[i + 3];
        }
        break;
    case 9:
        for (i = 0; i + 3 < n && e + 6u <= nout; i += 2) {
            dst[e++] = src[i]; dst[e++] = src[i + 1]; dst[e++] = src[i + 2];
            dst[e++] = src[i]; dst[e++] = src[i + 2]; dst[e++] = src[i + 3];
        }
        break;
    case 3:
        memcpy(dst, src, (size_t)(nout < n ? nout : n) * sizeof *dst);
        if (nout > n) { dst[n] = src[0]; }
        return;
    default:
        memcpy(dst, src, (size_t)nout * sizeof *dst);
        return;
    }
    for (; e < nout; e++) { dst[e] = src[sb_im_exp_src(prim, n, e)]; } /* Rest bei Kappung */
}

/* W264 DRAW-OPT2 (im_strip_ib=1): fester Indexpuffer mit dem Strip/Fan/Quad->
 * Liste-Muster, vier Abschnitte zu IM_VB_MAX Indizes (16 Bit): Index k =
 * sb_im_exp_src(prim, *, k) - fuer STRIP/FAN/POLYGON/QUADS/QUADSTRIP unabhaengig
 * von n, groesster Wert 43 691. Ein Draw ohne Shading-Pfad laedt nur seine n
 * Quell-Vertices (statt nout = ~3n expandierter) und zeichnet
 * DrawIndexed(nout, Abschnitt, Basis): gleiche Dreiecke in gleicher Vertex-
 * Reihenfolge wie die Liste, auch bei Kappung (Rest-Indizes wie im_fast_expand). */
static ID3D11Buffer *g_im_ib;
static int g_im_ib_st; /* 0 = noch nicht angelegt, 1 = da, -1 = nicht anlegbar (alter Pfad) */
unsigned sb_im_ib_first(unsigned prim)
{
    switch (prim) {
    case 6: return 0u;
    case 7: case 10: return IM_VB_MAX;
    case 8: return 2u * IM_VB_MAX;
    case 9: return 3u * IM_VB_MAX;
    default: return 0xFFFFFFFFu;
    }
}
static int im_ib_ensure(void)
{
    static const unsigned char pr[4] = { 6, 7, 8, 9 };
    D3D11_BUFFER_DESC bd;
    D3D11_SUBRESOURCE_DATA sd;
    unsigned short *d;
    unsigned s, k, mx = 0;
    if (g_im_ib_st) { return g_im_ib_st > 0; }
    if (!g_dev) { return 0; }
    g_im_ib_st = -1;
    d = (unsigned short *)malloc((size_t)4u * IM_VB_MAX * sizeof *d);
    if (!d) { HLOG_W("DRAWOPT2 im_strip_ib: kein Speicher -> alter Pfad"); return 0; }
    for (s = 0; s < 4u; s++) {
        for (k = 0; k < IM_VB_MAX; k++) {
            unsigned v = sb_im_exp_src(pr[s], IM_VB_MAX, k);
            if (v > 0xFFFFu) { free(d); HLOG_W("DRAWOPT2 im_strip_ib: Index %u > 16 Bit -> alter Pfad", v); return 0; }
            if (v > mx) { mx = v; }
            d[s * IM_VB_MAX + k] = (unsigned short)v;
        }
    }
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = 4u * IM_VB_MAX * (UINT)sizeof *d;
    bd.Usage = D3D11_USAGE_IMMUTABLE;
    bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    memset(&sd, 0, sizeof sd);
    sd.pSysMem = d;
    if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, &sd, &g_im_ib))) {
        g_im_ib = NULL;
        free(d);
        HLOG_W("DRAWOPT2 im_strip_ib: Indexpuffer nicht anlegbar -> alter Pfad");
        return 0;
    }
    free(d);
    g_im_ib_st = 1;
    HLOG_I("DRAWOPT2 im_strip_ib: Indexpuffer %u Indizes (R16, max %u) fuer STRIP/FAN/QUADS/QUADSTRIP", 4u * IM_VB_MAX, mx);
    return 1;
}
void sb_im_ib_bind(ID3D11DeviceContext *c)
{
    ID3D11DeviceContext_IASetIndexBuffer(c, g_im_ib, DXGI_FORMAT_R16_UINT, 0);
}

/* DIAG(STARTSEQ-BARS,W98): sbar_probe=x1:y1:x2:y2 -> im Zensus-Frame nach
 * jedem Draw ins BB zwei Pixel lesen (1x1-Staging, synchron, nur Diagnose)
 * und bei Aenderung loggen: welcher Draw faerbt die Status-Check-Balken? */
void sbar_probe_after(int rhw, unsigned nout)
{
    static ID3D11Texture2D *stg;
    static unsigned last[2], lastf;
    ID3D11Resource *res = NULL;
    D3D11_MAPPED_SUBRESOURCE m;
    int k;
    if (rtt_active() || !g_rtv) { return; }
    ID3D11RenderTargetView_GetResource(g_rtv, &res);
    if (!res) { return; }
    if (!stg) {
        D3D11_TEXTURE2D_DESC dd;
        ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &dd);
        dd.Width = 1; dd.Height = 1; dd.MipLevels = 1; dd.ArraySize = 1; dd.Usage = D3D11_USAGE_STAGING;
        dd.BindFlags = 0; dd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; dd.MiscFlags = 0;
        dd.SampleDesc.Count = 1; dd.SampleDesc.Quality = 0;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &stg))) { stg = NULL; }
    }
    if (lastf != g_present_no) { lastf = g_present_no; last[0] = last[1] = 0xDEADBEEFu; }
    for (k = 0; k < 2 && stg; k++) {
        D3D11_BOX b;
        b.left = (UINT)g_cfg.sbar_probe[k * 2]; b.top = (UINT)g_cfg.sbar_probe[k * 2 + 1];
        b.right = b.left + 1u; b.bottom = b.top + 1u; b.front = 0; b.back = 1;
        ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)stg, 0, 0, 0, 0, res, 0, &b);
        if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)stg, 0, D3D11_MAP_READ, 0, &m))) {
            unsigned px = *(const unsigned *)m.pData;
            ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)stg, 0);
            if (px != last[k]) {
                unsigned cbon = 0, cbs = 0, cbd = 0;
                sb_render_blend_state(&cbon, &cbs, &cbd);
                HLOG_W("SBAR px f=%u i=%u k=%d (%d,%d) 0x%08X -> 0x%08X xp=0x%X vs=0x%X ps=0x%X rhw=%d n=%u bl=%u/%u/%u lastclear=0x%08X",
                       g_present_no, m3d_ndraw ? m3d_ndraw - 1u : 0u, k, g_cfg.sbar_probe[k * 2], g_cfg.sbar_probe[k * 2 + 1],
                       last[k], px, sb_tex_xptr(), g_im_shader, g_im_pshader, rhw, nout, cbon, cbs, cbd,
                       g_last_clear);
                last[k] = px;
            }
        }
    }
    ID3D11Resource_Release(res);
}
/* DIAG(LOC-IM-LOCK) imlock_diag=1: Teilzeiten je Uebergabe (Phasen wie IM-PERF + Texturabruf), getrennt
 * nach IM (Begin/End) und VB; lange Uebergaben (> 1 ms) summiert, die laengste mit Zerlegung. Unter ctx_lock. */
static int g_iml_on;
static long long g_iml_ph[IMP_N + 1];
static unsigned g_iml_nc[2], g_iml_ns[2], g_iml_mx_n[2];
static double g_iml_st[2], g_iml_sph[2][IMP_N + 1], g_iml_mx[2], g_iml_mxph[2][IMP_N + 1];
static double iml_ms(long long d)
{
    static LARGE_INTEGER f;
    if (!f.QuadPart) { QueryPerformanceFrequency(&f); }
    return (double)d * 1000.0 / (double)f.QuadPart;
}
static void iml_submit_end(long long q0, unsigned nv)
{
    int p = g_submit_vb ? 1 : 0, k;
    double t = iml_ms(rq_qpc() - q0);
    g_iml_nc[p]++;
    if (t > 1.0) {
        g_iml_ns[p]++;
        g_iml_st[p] += t;
        for (k = 0; k <= IMP_N; k++) { g_iml_sph[p][k] += iml_ms(g_iml_ph[k]); }
    }
    if (t > g_iml_mx[p]) {
        g_iml_mx[p] = t;
        g_iml_mx_n[p] = nv;
        for (k = 0; k <= IMP_N; k++) { g_iml_mxph[p][k] = iml_ms(g_iml_ph[k]); }
    }
}
void sb_tex_iml_log(double secs); /* sb_tex.c */
void sb_iml_im_log(double secs)
{
    int p;
    sb_tex_iml_log(secs);
    for (p = 0; p < 2; p++) {
        const double *a = g_iml_sph[p], *m = g_iml_mxph[p];
        HLOG_I("IMLOCK %s: %.1fs uebergaben=%u >1ms=%u (summe %.1fms) teile_lang p0=%.1f p1=%.1f p2=%.1f pre=%.1f up=%.1f cb=%.1f (tex %.1f) st=%.1f "
               "| laengste %.2fms n=%u p0=%.2f p1=%.2f p2=%.2f pre=%.2f up=%.2f cb=%.2f (tex %.2f) st=%.2f",
               p ? "vb" : "im", secs, g_iml_nc[p], g_iml_ns[p], g_iml_st[p], a[IMP_P0], a[IMP_P1], a[IMP_P2], a[IMP_PRE], a[IMP_UP],
               a[IMP_CB], a[IMP_N], a[IMP_ST], g_iml_mx[p], g_iml_mx_n[p], m[IMP_P0], m[IMP_P1], m[IMP_P2], m[IMP_PRE], m[IMP_UP],
               m[IMP_CB], m[IMP_N], m[IMP_ST]);
    }
    memset(g_iml_nc, 0, sizeof g_iml_nc); memset(g_iml_ns, 0, sizeof g_iml_ns); memset(g_iml_mx_n, 0, sizeof g_iml_mx_n);
    memset(g_iml_st, 0, sizeof g_iml_st); memset(g_iml_sph, 0, sizeof g_iml_sph);
    memset(g_iml_mx, 0, sizeof g_iml_mx); memset(g_iml_mxph, 0, sizeof g_iml_mxph);
}

/* DIAG(SHADE-PERF,W80): rq_perf=1 misst die ganze Uebergabe je Draw. */
void sb_im_submit(void)
{
    long long q0, iq0 = 0;
    unsigned inv = g_im_nverts;
    int z0 = g_ph_zone; /* DIAG(PERF-TICK,W168) */
    g_ph_zone = 1;
    g_ip_p2m_ok = 0; /* W764: Projektion gilt nur fuer den P2-Draw, der sie setzt */
    g_ip_p2div = 0;  /* W769: ebenso das Merkmal Strom geteilt */
    if (g_sba_loc) { g_loc_draws++; } /* W285 DIAG(LOC-RENDER): Draws je Bild (nur LoC) */
    /* W297 LOC-MISSION: Schatten-Tiefenpass der LoC-Mission (1800x1800, Aufrufer 0x32546) bindet eine
     * Dummy-Farbflaeche (Data=0) und schreibt Farbe (Maske 0x01010101). Auf der Xbox unsichtbar, bei uns
     * landete er im Backbuffer und deckte die untere Box graublau ab (Zensus A9). Nur LoC-Profil. */
    if (g_sba_loc && g_cfg.loc_nodummy && g_rtt_dummy) { g_ph_zone = z0; return; }
    if (g_sba_loc && g_cfg.loc_dbg_skip && g_cfg.loc_dbg_xp && sb_tex_xptr() == g_cfg.loc_dbg_xp) { g_ph_zone = z0; return; } /* DIAG(W368) */
    if (g_cfg.imlock_diag) { g_iml_on = 1; memset(g_iml_ph, 0, sizeof g_iml_ph); iq0 = rq_qpc(); } /* DIAG(LOC-IM-LOCK) */
    if (!RQP_ON) { sb_im_submit_body(); mfx_end(); if (iq0) { iml_submit_end(iq0, inv); g_iml_on = 0; } g_ph_zone = z0; return; }
    q0 = rq_qpc();
    sb_im_submit_body();
    mfx_end();
    g_rqp_q[RQP_SUBMIT] += rq_qpc() - q0;
    if (iq0) { iml_submit_end(iq0, inv); g_iml_on = 0; }
    g_ph_zone = z0;
}
static void sb_im_submit_body(void)
{
    D3D11_MAPPED_SUBRESOURCE map;
    unsigned vb_start = 0;
    static im_vertex_t out[IM_VB_MAX];
    unsigned n = g_im_nverts, nout = 0, i;
    unsigned topo = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    int uvslot = 9;
    float mvp[16], tmp[16];
    int rhw = 1;
    unsigned sbon = 0, sbs = 5, sbd = 6; /* W2B-FIX Blend-Save */
    int vsh_em = 0, vsh_p2bb = 0; /* VSH2D: 0 = alter Pfad, 1 = P1, 2 = P2 */
    int self_clip = 0; /* SIDESMEAR: 1 = diesen Draw auf Aspect-Box clippen */
    float fb_vw = 0.0f, fb_vh = 0.0f; /* W657 rhw_fbclip: Xbox-Framebuffer dieses 2D-Draws (0 = kein Box-2D) */
    D3D11_RECT fb_rc;
    const vsh_prog_t *vsh_p = NULL;
    float vsh_mat[4][4]; float vsh_zadd[4];
    unsigned stride = sizeof(im_vertex_t), offset = 0;
    unsigned ip_raw = 0, ip_tex = 0; /* FPS-INTERP (W69): Eingangs-Hash, has_tex */
    ID3D11Buffer *ip_vb = NULL;      /* FPS-INTERP (W69): Tick-VB statt IM-Ring */
    ID3D11ShaderResourceView *rq_srv0 = NULL; /* RENDER-QA (W77) */
    unsigned imcbd[20]; int cb_slot = -1; /* W253 DRAW-OPT im_cb_ring; W678: 80 Byte, Korn-Felder @68..@79 = 0 (Tick-Bild) */
    unsigned ibf = 0xFFFFFFFFu, nvb; /* W264 DRAW-OPT2: Indexpuffer-Abschnitt (0xFFFFFFFF = Liste auf der CPU), Vertices im VB */
    HRESULT hr;
    /* PERF(IM-PERF,W99): fast = VB-Draw kompakt in g_imf (Positionen dort,
     * Farbe/UV schon wie nach der Umwandlung unten); sonst g_im_buf-Slots. */
    const int fast = g_im_fast;
    float *const pb = fast ? g_imf[0].pos : g_im_buf[0][0];
    const size_t pst = fast ? sizeof(im_vertex_t) / sizeof(float) : (size_t)IM_SLOTS * 4u;
    im_vertex_t *ov = fast ? g_imf : out; /* Vertices vor der Expansion */
    long long imq = 0; /* DIAG(IM-PERF,W99) */
    int fxr_on = 0, fxr_cls = 0; /* W133 REM-FX */
    int xw_on = 0; ID3D11RasterizerState *xw_saved = NULL; /* W240 FX-EXPERIMENTAL: Drahtgitter */
    ID3D11GeometryShader *lgs = NULL; /* FIX(ISSUE-EMP,W352) line_scale: Linien-Band in skalierten Spiel-RTs */
    int vq_zskip = 0; /* FIX(SB-SUN-WHITEOUT,W477) vis_zfar: Testpunkt hinter der hinteren Ebene nicht zeichnen */
    ID3D11RenderTargetView *aad_r = NULL; ID3D11DepthStencilView *aad_d = NULL; ID3D11Resource *aad_t = NULL; /* W642 */
#define IMPOS(i) (pb + (size_t)(i) * pst)
#define IMP_MARK(k) do { if (RQP_FULL || g_iml_on) { long long t_ = rq_qpc(); if (RQP_FULL) { g_imp_q[k] += t_ - imq; } g_iml_ph[k] += t_ - imq; imq = t_; } } while (0)
    if (!g_dev || n == 0) {
        return;
    }
    if (RQP_FULL || g_iml_on) { imq = rq_qpc(); if (RQP_FULL && !g_submit_vb) { g_imp_imv += n; } }
    if (fast && g_cfg.im_fast == 2) { im_fast_check_decode(n); } /* DIAG(IM-PERF,W99) */
    if (g_cfg.sbar_diag || g_cfg.sbar_skip_xp) { /* DIAG(STARTSEQ-BARS,W98) */
        unsigned scn = 0, mlp = 0, sx = sb_tex_xptr();
        __try { scn = *(volatile unsigned *)(uintptr_t)M3D_SCENE_ADDR; mlp = *(volatile unsigned *)(uintptr_t)M3D_MLOOP_ADDR; }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        if (scn == 0x2Cu && mlp == 1u) {
            if (g_cfg.sbar_diag && sx) { /* jede neue Stage-0-Textur einmal als BMP */
                static unsigned sb_seen[256], sb_n;
                unsigned sq;
                for (sq = 0; sq < sb_n && sb_seen[sq] != sx; sq++) {}
                if (sq == sb_n && sb_n < 256u) {
                    ID3D11ShaderResourceView *ssrv = sb_tex_get();
                    sb_seen[sb_n++] = sx;
                    HLOG_W("SBAR tex f=%u xp=0x%X vs=0x%X ps=0x%X n=%u srv=%u", g_present_no, sx, g_im_shader, g_im_pshader, n, ssrv ? 1u : 0u);
                    if (ssrv) { rq_dump_srv(ssrv, sx); }
                }
            }
            if (g_cfg.sbar_skip_xp && sx == g_cfg.sbar_skip_xp) { return; }
        }
    }
    /* MONITOR-FX (W105): Korn-Wash / Stoer-Zeilen der Monitore erkennen und
     * auf Original-Semantik bringen (render_mfx.c); 0 = Draw auslassen. */
    if (mfx_classify(g_im_prim, n, (g_submit_vb || fast) ? 1 : 0) != MFX_NONE) {
        if (!mfx_apply(g_im_buf, &n, &g_im_prim, IM_MAX_VERTS < IM_VB_MAX ? IM_MAX_VERTS : IM_VB_MAX)) { return; }
    }
    if (g_ip_recording) { ip_raw = fast ? sb_interp_hash(g_imf, sizeof g_imf[0], n) : sb_interp_hash(g_im_buf, sizeof g_im_buf[0], n); }
    /* SIDESMEAR (W45): Selbst-Sampling -> vor Draw auf Box clippen (s.o.).
     * Erkennung immer loggen (gedeckelt); Clip nur bei Schalter + Pillarbox
     * (aspect_mode=0 streckt gewollt Vollbild). */
    if (g_mfx_kind != MFX_LINES && rtt_self_sample()) {
        g_rtt_self_n++;
        self_clip = (g_cfg.rtt_selfclip && g_cfg.aspect_mode && !g_cfg.rtt_selfcopy) ? 1 : 0; /* W106: mit rtt_selfcopy bleibt der Draw im RT */
        if (g_rtt_self_n <= 12u || (g_rtt_self_n % 1000u) == 0u) {
            HLOG_W("RTT self #%u: f=%u xp=0x%X slot=%d %ux%u prim=%u n=%u%s",
                   g_rtt_self_n, g_present_no, sb_tex_xptr(), g_rtt_bound,
                   g_rtt[g_rtt_bound].w, g_rtt[g_rtt_bound].h, g_im_prim, n,
                   g_cfg.rtt_selfcopy ? " (Kopie, Ziel bleibt)" : self_clip ? " (clip)" : " (alt: Vollbild)");
        }
    }
    if (g_cfg.loc_raindiag) { /* DIAG(W642/W669) loc_raindiag: Linsen-Draws der Regentropfen zaehlen (LoC und SB) */
        extern void loc_raindiag_draw(unsigned, unsigned, unsigned, int, int);
        loc_raindiag_draw(sb_tex_xptr(), g_im_prim, n, rtt_self_sample(), g_rtt_bound);
    }
    /* RTT-Zaehler steht nach Draw (s.u., nur ausgefuehrte Draws). */
    g_fix_blend = 0;
    g_rtt_selfread = -1; /* W106 rtt_selfcopy: Lese-Markierung je Draw */
    if (!g_im_ready) {
        sb_im_init();
        if (!g_im_ready) {
            return;
        }
    }
    /* RENDER-QA (W77): Shading-Pfad - Eingaenge vor allen Positions-
     * Umrechnungen packen (shading=0: g_rq_active bleibt 0). */
    g_rq_active = 0;
    rq_text_flush(); /* FIX(DLGTEXT): CPU-Text einmal hochladen */
    if (g_cfg.shading) {
        long long q0 = RQP_FULL ? rq_qpc() : 0;
        rq_begin(g_submit_vb ? (g_rq_vb_ok ? (const float (*)[16][4])rq_vb_vin() : NULL)
                             : (const float (*)[16][4])g_im_buf, n, g_submit_vb);
        if (RQP_FULL) { g_rqp_q[RQP_BEGIN] += rq_qpc() - q0; }
    }
    IMP_MARK(IMP_P0); /* DIAG(IM-PERF,W99): Hash, Selbst-Sampling, Shading-Begin */
    /* Pfad-Heuristik: alle Positionen in Pixel-Range + w==1 -> RHW.
     * PERF(IM-PERF,W99): fast + force3d -> Ergebnis wird direkt danach auf
     * 0 gesetzt, Schleife ueberspringen (3D-Objektkoordinaten liegen oft
     * ganz im Pixel-Bereich -> lief bisher ueber alle Vertices). */
    { float rx0 = -64.0f, ry0 = -64.0f, rx1 = 704.0f, ry1 = 544.0f;
      /* W485 LIVEQOS: Live-Dialoge blenden die Textebene als Vollbild-Quad (720x480) ein -> Grenze dort
       * Framebuffer + 64 (loc_render_rhw_range, nur loc_live und Textebene; sonst 704x544 wie bisher). */
      if (g_sba_loc && g_cfg.loc_live) { loc_render_rhw_range(sb_tex_xptr(), &rx1, &ry1); }
      /* FIX(ISSUE111,W518) loc_ui2d: LoC-UI-Programm (oPos = v0 * cS + cO, keine Matrix) ist immer 2D. Die gezoomte
       * Einsatzkarte im Lobby-/Briefing-Menue ragt ueber -64..704 x -64..544 hinaus (gemessen y -144..624) und fiel
       * sonst in den 3D-Pfad (Positionen mit der zuletzt gesetzten Welt-Matrix -> schmales schraeges Band). */
      if (g_sba_loc && g_cfg.loc_ui2d && !g_im_force3d && g_im_shader >= 0x10000u) {
          const vsh_prog_t *up = vsh_program(g_im_shader);
          if (up && up->ui2d) {
              int wide = 1;
              /* W518b MENUBG loc_menu_bg=0: bildfuellende Ebene (x auf beiden Seiten ueber -64..704, Verbindungs-/Pilotenmenue)
               * behaelt die alte Bereichsgrenze (3D-Pfad, praktisch unsichtbar); die gezoomte Karte (nur y) bleibt 2D. */
              if (!g_cfg.loc_menu_bg) {
                  float mnx = 1e30f, mxx = -1e30f;
                  unsigned q;
                  for (q = 0; q < n; q++) {
                      const float *qp = IMPOS(q);
                      if (qp[0] < mnx) { mnx = qp[0]; }
                      if (qp[0] > mxx) { mxx = qp[0]; }
                  }
                  if (rqv_ui2d_fullbleed_x(mnx, mxx)) { wide = 0; }
              }
              if (wide) { rx0 = ry0 = -4096.0f; rx1 = ry1 = 4096.0f; }
              /* FIX(ISSUE137,W546) loc_ui2d_xform: Das Programm rechnet oPos = v0 * c[47] + c[48] in den Xbox-Puffer
               * (1440x480 bei horizontalem Supersampling: 640er-Menue -> 64,8 ... 1375,2). Bisher zeichneten wir v0 roh
               * als 720er-Einheit: das ganze Menue lag 32 Einheiten zu weit links und 2,3 % zu schmal, Elemente bis zum
               * rechten Menuerand (Hilfeleiste, Spielerzeilen) endeten 48 Einheiten vor ihrem Platz, rechts blieb ein
               * schwarzer Streifen (GitHub #137). Jetzt wie die Xbox: x = (v0.x*cS.x + cO.x) / Supersampling,
               * y = v0.y*cS.y + cO.y. Nur IM-Draws (SetVertexData*, eigener Puffer je Draw), Werte plausibel. */
              if (wide && !g_submit_vb && !fast) {
                  float cs[4], co[4];
                  if (vsh_read_ui2d(up, cs, co) && cs[0] > 0.25f && cs[0] < 16.0f && cs[1] > 0.25f && cs[1] < 16.0f &&
                      co[0] > -4096.0f && co[0] < 4096.0f && co[1] > -4096.0f && co[1] < 4096.0f) {
                      const float k = 1.0f / (float)(g_loc_ss ? g_loc_ss : 1u);
                      unsigned q;
                      for (q = 0; q < n; q++) {
                          float *qp = IMPOS(q);
                          qp[0] = (qp[0] * cs[0] + co[0]) * k;
                          qp[1] = qp[1] * cs[1] + co[1];
                      }
                  }
              }
          }
      }
    if (fast && g_im_force3d) { rhw = 0; } else
    for (i = 0; i < n; i++) {
        const float *pp = IMPOS(i);
        float x = pp[0], y = pp[1];
        float z = pp[2], w = pp[3];
        if (x < rx0 || x > rx1 || y < ry0 || y > ry1 ||
            z < -1.0f || z > 2.0f || w < 0.999f || w > 1.001f) {
            rhw = 0;
            break;
        }
    }
    }
    if (g_im_force3d) { rhw = 0; } /* VB: FLOAT3/4 -> 3D */
    /* VSH2D (W38): P1/P2-Programme emulieren (exakte oPos statt Heuristik).
     * Matrixfehler -> alter Pfad (kein degenerierter Draw). */
    if (g_im_shader) {
        vsh_p = vsh_program(g_im_shader);
        if (vsh_p && vsh_p->kind == 1) { vsh_em = 1; }
        else if (vsh_p && vsh_p->kind == 2 && vsh_read_mat(vsh_p, vsh_mat, vsh_zadd)) { vsh_em = 2; }
        /* W563 LOC-LIGHTS (#147): LoC-Effekt-Sprites (Cockpit-Lampen Kollision/BLNC/Feuer) - Quad-Ecken +-8/+-4 lagen im
         * Pixelbereich, der alte Pfad nahm sie als Bildschirmpixel (Ecke oben links). Nur IM-Draws mit rhw. */
        else if (vsh_p && vsh_p->p2x && rhw && !g_submit_vb && g_sba_loc && g_cfg.loc_fx_zadd &&
                 vsh_read_mat(vsh_p, vsh_mat, vsh_zadd)) { vsh_em = 2; }
        if (vsh_em == 2) { sb_view_zclip(vsh_mat, vsh_zadd); } /* W595 VIEW-DIST: Himmelskuppel an der Original-Fernebene */
        /* DIAG(W567 LOC-MONFX, #151) loc_lampdiag>=2: dieselben Sprites je Ziel (Backbuffer/Haupt-RT/Untermonitor-RT) zaehlen */
        if (vsh_p && vsh_p->p2x && rhw && !g_submit_vb && g_sba_loc && g_cfg.loc_lampdiag >= 2) {
            extern void loc_lampdiag_p2x(int rt, unsigned w, unsigned h, int exact);
            const int rb = rtt_active() ? g_rtt_bound : -1;
            static unsigned nd, ndf = 0xFFFFFFFFu;
            loc_lampdiag_p2x(rb, rb >= 0 ? g_rtt[rb].w : 0u, rb >= 0 ? g_rtt[rb].h : 0u, vsh_em == 2);
            if (nd < 120u && ndf != g_present_no) { /* je Bild der erste Draw */
                ndf = g_present_no;
                float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
                unsigned q;
                nd++;
                for (q = 0; q < n; q++) {
                    const float *qp = IMPOS(q);
                    x0 = fminf(x0, qp[0]); x1 = fmaxf(x1, qp[0]); y0 = fminf(y0, qp[1]); y1 = fmaxf(y1, qp[1]);
                }
                HLOG_I("LAMPD p2x-draw f=%u ziel=%s%ux%u n=%u x=%.1f..%.1f y=%.1f..%.1f vs=0x%X tex=0x%X em=%d", g_present_no,
                       rb >= 0 ? "rt" : "bb", rb >= 0 ? g_rtt[rb].w : 0u, rb >= 0 ? g_rtt[rb].h : 0u, n, (double)x0, (double)x1,
                       (double)y0, (double)y1, g_im_shader, sb_tex_xptr(), vsh_em);
            }
        }
    }
    if (g_cfg.fx_diag) { /* DIAG(FX-ORIG,W90): Rohpositionen + VSH-Matrix fuer FXKEY */
        unsigned q;
        g_fx_raw_n = n; g_fx_vsh_em = vsh_em; g_fx_vsh_kind = vsh_p ? vsh_p->kind : -1;
        for (q = 0; q < 4u; q++) { memcpy(g_fx_raw[q], g_im_buf[q < n ? q : n - 1][0], 16); }
        g_fx_slotmask = 0; g_fx_vb = g_submit_vb;
        for (q = 0; q < 16u; q++) {
            if (g_im_buf[0][q][0] != 0.0f || g_im_buf[0][q][1] != 0.0f || g_im_buf[0][q][2] != 0.0f || g_im_buf[0][q][3] != 0.0f) { g_fx_slotmask |= 1u << q; }
        }
        memcpy(g_fx_s3, g_im_buf[0][3], 16); memcpy(g_fx_s9, g_im_buf[0][9], 16); memcpy(g_fx_s2, g_im_buf[0][2], 16);
        if (vsh_em == 2) { memcpy(g_fx_mat, vsh_mat, sizeof g_fx_mat); } else { memset(g_fx_mat, 0, sizeof g_fx_mat); }
    }
    /* W2B-FIX (lin_rhw_range): linearer VB-Quad/Strip in Pixel-Range ist
     * ein UI-Quad (Movie!), kein 3D: RHW statt degeneriertem 3D-MVP.
     * Z/W-Test greift hier nicht (Spiel normalisiert UI-Z/W anders).
     * Prefetch fuellt Cache VOR Check+Norm (heilt Early-Miss). */
    if (!vsh_em && g_cfg.lin_rhw_range && !rhw && g_submit_vb && !s_im_vb_short3 &&
        (g_im_prim == 4 || g_im_prim == 6)) {
        unsigned q; int inrange = 1;
        for (q = 0; inrange && q < n; q++) {
            float x = IMPOS(q)[0], y = IMPOS(q)[1];
            if (x < -64.0f || x > 704.0f || y < -64.0f || y > 544.0f) {
                inrange = 0;
            }
        }
        if (inrange) {
            unsigned ffmt = 0; int ftlin = 0;
            static unsigned nfix;
            ID3D11ShaderResourceView *fsrv = sb_tex_get(); /* Prefetch: Cache fuellen */
            sb_tex_fmt(&ffmt, &ftlin);
            if (g_cfg.film_tex_keep && (!ftlin || !fsrv) && sb_tex_hdr_linear(sb_tex_xptr())) {
                /* W261 FILM-ALTTAB: Upload der Film-Textur gescheitert (Lock-Ersatz, lin-skip,
                 * Drossel, Cache voll). Bisher: Cache ohne Linear-Eintrag -> 3D-Pfad, Pixel-
                 * koordinaten als NDC -> weisse Flaeche (keine SRV) im rechten oberen Viertel
                 * auf Schwarz (Tester-Befund nach Alt-Tab). Jetzt: Draw auslassen - der Film
                 * loescht das Ziel nie, das letzte gute Bild bleibt stehen. */
                static unsigned nkeep, nkeep_f;
                nkeep++;
                if (nkeep <= 4u || g_present_no - nkeep_f >= 600u) {
                    nkeep_f = g_present_no;
                    HLOG_W("FILM-TEX: Quad ohne Textur ausgelassen #%u xptr=0x%X f=%u (Cache linear=%d srv=%d Grund=%u)",
                           nkeep, sb_tex_xptr(), g_present_no, ftlin, fsrv ? 1 : 0, sb_tex_why());
                }
                g_rq_active = 0;
                return;
            }
            if (ftlin) {
                unsigned r;
                rhw = 1;
                g_fix_blend = 1;
                /* W2B-FIX: RHW braucht w=1 (Offset!), Spiel liefert w=0. */
                for (r = 0; r < n; r++) {
                    IMPOS(r)[2] = 0.0f;
                    IMPOS(r)[3] = 1.0f;
                }
                if (nfix < 3) {
                    nfix++;
                    HLOG_W("TEX lin-rhw-range #%u: xptr=0x%X f=%u (VB->RHW)",
                           nfix, sb_tex_xptr(), g_present_no);
                }
            }
        }
    }
    /* W133 REM-FX: Effekt-Draws erkennen (Rohpositionen, VS-Matrix); alle
     * Optionen aus -> fxr_active() = 0, nichts geaendert. */
    fxr_on = fxr_active();
    if (fxr_on) { fxr_cls = fxr_pre(vsh_em, (const float (*)[4])vsh_mat, vsh_zadd, pb, pst, n, rhw, g_im_prim); }
    if (g_cfg.vis_diag) { extern int sb_visq_in_test(void); if (g_im_prim == 1u || sb_visq_in_test()) { /* DIAG(FLARE-OCCL,W304): Rohdaten des Testpunkts (W758: jeder Test-Draw) */
        extern float g_vqd_raw[4], g_vqd_mat[4][4]; extern int g_vqd_em, g_vqd_rowe; extern unsigned g_vqd_vs;
        memcpy(g_vqd_raw, IMPOS(0), sizeof g_vqd_raw); memcpy(g_vqd_mat, vsh_mat, sizeof g_vqd_mat);
        g_vqd_em = vsh_em; g_vqd_rowe = vsh_p ? (int)vsh_p->rowe : -1; g_vqd_vs = g_im_shader;
    } }
    /* VSH2D: Positionen emulieren (P1 = Pixel, P2 = Clip/Tail). */
    if (vsh_em == 1) {
        for (i = 0; i < n; i++) {
            IMPOS(i)[3] = 1.0f;
        }
        rhw = 1;
    } else if (vsh_em == 2) {
        if (g_cfg.heli_call > 0) { /* DIAG(ISSUE-GEO): Teile am Hubschrauber (P2-Matrix, transponiert wie m3d_vs_mvp_read) */
            float hm[16];
            int r_, c_;
            for (r_ = 0; r_ < 4; r_++) { for (c_ = 0; c_ < 4; c_++) { hm[r_ * 4 + c_] = vsh_mat[c_][r_]; } }
            heli_diag_submit(hm, pb, pst, n, fast, g_im_shader);
        }
        if (rtt_active()) {
            /* RT: Xbox-exakte Screenspace-Pixel (Tail mit Spiel-Viewport). */
            float vpw = (float)(g_vp_game.w ? g_vp_game.w : 640);
            float vph = (float)(g_vp_game.h ? g_vp_game.h : 480);
            float scx = vpw * 0.5f, scy = -vph * 0.5f;
            float scz = g_vp_game.maxz - g_vp_game.minz;
            float ofx = vpw * 0.5f + (float)g_vp_game.x;
            float ofy = vph * 0.5f + (float)g_vp_game.y;
            unsigned flash_blend, flash_src, flash_dst;
            /* FIX(W742 #166/#180, Regel W708 render_p2eye.h): JEDER P2-RT-Draw mit einer Ecke w <= 0 bleibt homogen bis zum
             * Rasterizer, der an der Augenebene schneidet wie die NV2A - fuer alle Blendmodi und Ziele, ohne Schalter.
             * Bis W742 galt das nur fuer additive ONE+ONE-Draws (W194) und den LoC-Schattenpass (W553); alle anderen wurden
             * vorzeitig durch w geteilt, die Ecke hinter dem Auge an der Augenebene gespiegelt und das Dreieck zu einem
             * langen Keil bzw. Band ueber das Bild gefaltet: halbtransparente Rauch-/Staub-/Muendungsfeuer-Sprites dicht am
             * Auge (Hauptmonitor und Lock-On-Monitor) - in jedem Spielbild, auch bei 20 FPS. Draws ganz vor der Kamera
             * bleiben bitgleich (vorzeitige Division, w = 1). */
            const int eye_clip = p2eye_cross(IMPOS(0), (unsigned)pst, n, (const float (*)[4])vsh_mat);
            sb_render_blend_state(&flash_blend, &flash_src, &flash_dst);
            {   /* W708: Zaehler fuer das F11-Paket (Zeile "p2 eye plane", nur Zahlen) */
                const int bc = !flash_blend ? 0 : (flash_src == 2u && flash_dst == 2u) ? 1 : 2;
                s_p2e_draws++;
                if (eye_clip) { s_p2e_clip[bc]++; }
            }
            if (g_cfg.p2rt_skip) { /* DIAG(W708): Draw-Klasse weglassen (Zuordnung von Bildfehlern) */
                if ((eye_clip && (g_cfg.p2rt_skip & 1)) || (!eye_clip && flash_blend && (g_cfg.p2rt_skip & 2)) ||
                    (!eye_clip && !flash_blend && (g_cfg.p2rt_skip & 4))) {
                    g_rq_active = 0;
                    return;
                }
            }
            if (g_cfg.cam_diag > 0 && n > g_camd_best_n) { /* DIAG(CAMD,W269): WVP des groessten P2-RT-Draws */
                memcpy(g_camd_best_m, vsh_mat, sizeof g_camd_best_m);
                g_camd_best_n = n;
                g_camd_best_vp = ((unsigned)g_vp_game.w << 16) | (unsigned)g_vp_game.h;
            }
            if (eye_clip && g_cfg.cam_diag > 0) { /* DIAG(CAMD,W269): P2-RT-Draws mit Ecke w <= 0 */
                g_camd_fold_draws++;
                g_camd_fold_verts += n;
            }
            if (eye_clip && g_cfg.eyeclip_diag > 0) { /* DIAG(W224) */
                static int ecd_n;
                if (ecd_n < g_cfg.eyeclip_diag) {
                    float wmin = 1e30f, wmax = -1e30f;
                    unsigned nneg = 0, q;
                    for (q = 0; q < n; q++) {
                        const float *pp = IMPOS(q);
                        float cw = pp[0] * vsh_mat[3][0] + pp[1] * vsh_mat[3][1] +
                                   pp[2] * vsh_mat[3][2] + pp[3] * vsh_mat[3][3];
                        if (cw < wmin) { wmin = cw; }
                        if (cw > wmax) { wmax = cw; }
                        if (cw <= 0.0f) { nneg++; }
                    }
                    ecd_n++;
                    HLOG_W("EYECLIP f=%u blend=%u src=%u dst=%u prim=%u n=%u neg=%u w=%.3f..%.3f vs=0x%X",
                           g_present_no, flash_blend, flash_src, flash_dst, g_im_prim, n, nneg, wmin, wmax, g_im_shader);
                }
            }
            static float ip_twb[IM_VB_MAX]; /* W237: echte Clip-w (interp_hlerp / interp_eyediag) */
            /* W237: echte Clip-w fuer den homogenen Zwischenbild-Lerp (interp_hlerp) bzw. die Diagnose;
             * eye_clip-Draws tragen w schon im Strom (dort bleibt g_ip_tw leer = w 1). */
            const int twr = g_ip_recording && (sb_ip_hlerp() || g_cfg.interp_eyediag > 0) && !eye_clip && n <= IM_VB_MAX;
            int p2w1 = 1; /* W764: alle Objekt-w = 1 (dann ist der Tiefen-Zusatz vsh_zadd Teil der Matrix) */
            for (i = 0; i < n; i++) {
                float *pp = IMPOS(i);
                float x = pp[0], y = pp[1];
                float z = pp[2], w = pp[3];
                if (w != 1.0f) { p2w1 = 0; }
                float cx = x * vsh_mat[0][0] + y * vsh_mat[0][1] + z * vsh_mat[0][2] + w * vsh_mat[0][3];
                float cy = x * vsh_mat[1][0] + y * vsh_mat[1][1] + z * vsh_mat[1][2] + w * vsh_mat[1][3];
                float cz = x * vsh_mat[2][0] + y * vsh_mat[2][1] + z * vsh_mat[2][2] + w * vsh_mat[2][3] + vsh_zadd[2];
                float cw = x * vsh_mat[3][0] + y * vsh_mat[3][1] + z * vsh_mat[3][2] + w * vsh_mat[3][3];
                if (twr) { ip_twb[i] = cw; }
                {   /* W708: Schwanz nach render_p2eye.h (homogen bzw. vorzeitig /w, inverser Viewport (pz-ofz)/scz) */
                    const float cc[4] = { cx, cy, cz, cw };
                    p2eye_tail(cc, eye_clip, eye_clip ? 0.0f : vsh_rcc(cw), scx, scy, ofx, ofy, scz != 0.0f, pp);
                    if (!eye_clip) { /* W708: Riesenkoordinaten nach vorzeitiger Division (w knapp > 0) */
                        float mxy = fmaxf(fabsf(pp[0]), fabsf(pp[1]));
                        if (mxy > 32768.0f) {
                            s_p2e_huge_v++;
                            if (mxy > s_p2e_huge_max) { s_p2e_huge_max = mxy; }
                        }
                    }
                }
            }
            if (twr) { g_ip_tw = ip_twb; g_ip_tw_n = n; g_ip_tw_prim = g_im_prim; } /* W237 */
            g_ip_p2div = !eye_clip; /* W769: Strom geteilt (w = 1) - Merkmal fuer den Zwischenbild-VS, unabhaengig von der Zeichenmatrix */
            /* W764 FX-WORLD-INTERP: Projektion des Spiels fuer die Aufzeichnung, Objekt p -> Strom s (Zeilenvektoren, homogen):
             * c = vsh_mat * p (+ vsh_zadd in z), s = (c.x*scx + c.w*ofx, c.y*scy + c.w*ofy, zon ? c.z : 0, c.w) - wie p2eye_tail
             * homogen; der vorzeitig geteilte Strom ist s / w (derselbe Punkt). Ohne alle Objekt-w = 1 ist vsh_zadd keine Matrix. */
            if (g_ip_recording && (p2w1 || vsh_zadd[2] == 0.0f)) {
                int k_;
                for (k_ = 0; k_ < 4; k_++) {
                    g_ip_p2m[k_ * 4 + 0] = vsh_mat[0][k_] * scx + vsh_mat[3][k_] * ofx;
                    g_ip_p2m[k_ * 4 + 1] = vsh_mat[1][k_] * scy + vsh_mat[3][k_] * ofy;
                    g_ip_p2m[k_ * 4 + 2] = scz != 0.0f ? vsh_mat[2][k_] + (k_ == 3 ? vsh_zadd[2] : 0.0f) : 0.0f;
                    g_ip_p2m[k_ * 4 + 3] = vsh_mat[3][k_];
                }
                g_ip_p2m_ok = 1;
            }
            rhw = 1;
        } else {
            /* BB: Clip + Hor+ weiter unten (exakt wie m3d_vs_mvp). */
            for (i = 0; i < n; i++) {
                float *pp = IMPOS(i);
                float x = pp[0], y = pp[1];
                float z = pp[2], w = pp[3];
                pp[0] = x * vsh_mat[0][0] + y * vsh_mat[0][1] + z * vsh_mat[0][2] + w * vsh_mat[0][3];
                pp[1] = x * vsh_mat[1][0] + y * vsh_mat[1][1] + z * vsh_mat[1][2] + w * vsh_mat[1][3];
                pp[2] = x * vsh_mat[2][0] + y * vsh_mat[2][1] + z * vsh_mat[2][2] + w * vsh_mat[2][3] + vsh_zadd[2];
                pp[3] = x * vsh_mat[3][0] + y * vsh_mat[3][1] + z * vsh_mat[3][2] + w * vsh_mat[3][3];
            }
            rhw = 0;
            vsh_p2bb = 1;
        }
    }
    if (rhw) {
        /* Pixel -> NDC (Spiel-Viewport als Referenz). ASPECT (W18): in
         * die zentrierte Spiel-Aspect-Box statt Vollbild (nie strecken). */
        float vw = (float)(g_vp_game.w ? g_vp_game.w : 640);
        /* RTT: Offscreen-Textur 1:1 (Aspect-Box steht weiter unten still). */
        if (rtt_active()) {
            unsigned rtdw = 0, rtdh = 0;
            rtt_cur_dims(&rtdw, &rtdh);
            if (rtdw) { vw = (float)rtdw; }
        }
        float vh = (float)(g_vp_game.h ? g_vp_game.h : 480);
        if (rtt_active()) { unsigned rtdw2 = 0, rtdh2 = 0; rtt_cur_dims(&rtdw2, &rtdh2); if (rtdh2) { vh = (float)rtdh2; } }
        float nL = -1.0f, nR = 1.0f, nT = 1.0f, nB = -1.0f;
        if (g_cfg.aspect_mode && !rtt_active()) {
            /* Feste 640x480-Referenz (RHW = Framebuffer-Pixel, s.o.). */
            vw = (float)g_game_fb_w; vh = (float)g_game_fb_h; /* W277: SB 640x480, LoC 720x480 */
            int loc_comp = g_sba_loc && loc_render_is_bbtex(sb_tex_xptr());
            /* FIX(ISSUE99,W549) loc_ui2d_bbtex: das LoC-UI-Programm (oPos = v0 * c[47] + c[48]) arbeitet immer im
             * 640er-Raum; die Backbuffer-Kopie bleibt nach der Komposition (P1-Quad 0..1440) oft als Textur
             * gebunden, auch fuer die folgenden Kaesten ohne Textur (WEAPON SETTING) -> diese sassen sonst im
             * 1440er-Raum auf halber Breite links. Nur LoC; SB ohne Wirkung. */
            if (loc_comp && g_im_shader >= 0x10000u) {
                const vsh_prog_t *ub = vsh_program(g_im_shader);
                if (ub && ub->ui2d) {
                    static unsigned nub;
                    loc_comp = 0;
                    if (++nub <= 3u) {
                        HLOG_I("LOCUI2D W549: ui2d-Draw mit Backbuffer-Textur im 640er-Raum #%u f=%u", nub, g_present_no);
                    }
                }
            }
            if (loc_comp) { vw *= (float)g_loc_ss; } /* W285: LoC-Komposition im 1440er-Puffer (W326: 720p 1:1) */
            unsigned bx, by, bw, bh;
            sb_aspect_box(&bx, &by, &bw, &bh);
            nL = (float)bx / (float)g_bb_w * 2.0f - 1.0f;
            nR = (float)(bx + bw) / (float)g_bb_w * 2.0f - 1.0f;
            nT = 1.0f - (float)by / (float)g_bb_h * 2.0f;
            nB = 1.0f - (float)(by + bh) / (float)g_bb_h * 2.0f;
            if (loc_comp && loc_render_horp_full()) {
                /* W465: LoC 4:3 + volles Hor+ - bildfuellende Komposition (Replay/Aussenkamera, Welt im BB) auf die
                 * volle Breite: die BB-Kopie umfasst dann auch die Hor+-Raender (loc_render.c bbc_copy), Texel-UV
                 * 0..Breite bilden damit genau die volle Breite ab -> keine Kante zwischen Box und Rand. */
                float mnx = 1e30f, mxx = -1e30f;
                unsigned q;
                for (q = 0; q < n; q++) {
                    float px = IMPOS(q)[0];
                    if (px < mnx) { mnx = px; }
                    if (px > mxx) { mxx = px; }
                }
                if (mnx <= 1.0f && mxx >= vw - 1.0f) { nL = -1.0f; nR = 1.0f; }
            }
            fb_vw = vw; fb_vh = vh; /* W657 rhw_fbclip */
        }
        memset(mvp, 0, sizeof mvp);
        mvp[0] = (nR - nL) / vw;
        mvp[5] = (nB - nT) / vh;
        mvp[10] = 1.0f;
        mvp[12] = nL;
        mvp[13] = nT;
        mvp[15] = 1.0f;
        g_im_rhw++;
    } else {
        /* 3D: World[0]*View*Proj(Hor+, Auge 0). Das Spiel setzt World nie
         * per SetTransform (steckt in den VS-Konstanten). */
        sb_mat4_mul(tmp, g_world[0].m, g_view.m);
        /* MISSION3D (W25): m3d_vs_mvp=1 -> MVP aus VS-Konstanten c98-c101
         * (pro-Draw-WorldViewProj des Spiels, column-major, homogen
         * skaliert). Hor+: x-Spalte mit k (4:3-Basis, VS-Proj enthaelt
         * 4:3-Aspect 1.8107); ins RT 1:1 ohne Hor+ (W23-Regel). */
        if (g_cfg.m3d_vs_mvp && m3d_vs_mvp_read(tmp)) {
            if (g_cfg.heli_call > 0) { /* DIAG(ISSUE-GEO): Teile am Hubschrauber (3D-Pfad: c98..c101, Rohpositionen) */
                heli_diag_submit(tmp, pb, pst, n, fast, g_im_shader | 0x80000000u);
            }
            if (!rtt_active()) {
                float oa = (float)g_bb_w / (float)(g_bb_h ? g_bb_h : 1);
                float vk = g_game_disp_aspect / (oa > 0.0f ? oa : 1.0f); /* W326: SB 4:3 */
                tmp[0] *= vk; tmp[4] *= vk; tmp[8] *= vk; tmp[12] *= vk;
            }
            memcpy(mvp, tmp, sizeof mvp);
        } else {
        /* RTT: originalgetreu ohne Hor+ (Spiel komponiert fuers Target). */
        if (rtt_active()) { sb_mat4_mul(mvp, tmp, g_proj_game.m); }
        else { sb_mat4_mul(mvp, tmp, g_rig[0].proj.m); }
        }
        if (vsh_p2bb) {
            /* VSH2D: Clip liegt vor (DP4), nur Hor+ (x-Spalte, 4:3-Basis). */
            float oa = (float)g_bb_w / (float)(g_bb_h ? g_bb_h : 1);
            float vk = g_game_disp_aspect / (oa > 0.0f ? oa : 1.0f); /* W326: SB 4:3 */
            memset(mvp, 0, sizeof mvp);
            mvp[0] = vk; mvp[5] = 1.0f; mvp[10] = 1.0f; mvp[15] = 1.0f;
        } else if (rtt_active()) {
            /* FIX(WORLDVIEW,W65): Clip-Raum ins RT ueber den SPIEL-Viewport
             * abbilden (Xbox: Viewport-Tail c-38/c-37), nicht ueber das
             * ganze RT (D3D11-Viewport = RT-Groesse, s. sb_rtt_on_set_target).
             * Hauptmonitor-Welt: RT31 512x512 mit Viewport 512x422 – P2-Draws
             * (Pixel per Tail) lagen richtig, die Farbpaesse der Licht-
             * Programme (alter Pfad) um 512/422 vertikal gestreckt (Census
             * W65_c1: gleiche Geometrie P2 ndcy [-2.17,-0.69] vs. alt
             * [-2.84,-1.05]; A/B W65_ab0: Welt im Monitor um ~20 % nach unten
             * verschoben). Voller Viewport -> Identitaet (keine Aenderung). */
            float rv[16];
            if (rt_vp_matrix(rv)) {
                memcpy(tmp, mvp, sizeof tmp);
                sb_mat4_mul(mvp, tmp, rv);
            }
        }
        g_im_3d++;
    }
    /* W191 UW-PERSP: Cockpit-Perspektive (nur BB, Cockpit-Ansicht; Standard
     * aus -> sb_cp_frame() = 0 ohne Speicherzugriff, MVP/Vertices unveraendert). */
    /* W264 DRAW-OPT2 im_strip_ib (Bit 0 = Draws ohne, Bit 1 = mit Shading-Pfad):
     * Strip/Fan/Quad -> Quell-Vertices + Indexpuffer. Shading-Pfad: Strom 2 in
     * Quell-Reihenfolge bzw. Roh-VS mit rq_raw.z = 5 (SV_VertexID = Index).
     * Aus bei den Diagnosen, die je expandiertem Vertex im Tick-VB zaehlen. */
    /* W319 MONITOR-VIEW: Monitor-Netze vergroessern, uebrige Cockpit-Draws auslassen (Standard aus -> 0 ohne Speicherzugriff) */
    if (!rtt_active() && sb_mv_frame() && sb_mv_draw(mvp, vsh_p2bb ? 1 : (rhw ? 2 : 0), rhw ? NULL : pb, pst, n, sb_tex_xptr())) { g_rq_active = 0; return; }
    if (fast && (g_cfg.im_strip_ib & (g_rq_active ? 2 : 1)) && g_cfg.interp_eyediag <= 0 && g_cfg.interp_diag < 3 &&
        g_cfg.interp_ddrel <= 0) {
        ibf = sb_im_ib_first(g_im_prim);
        if (ibf != 0xFFFFFFFFu && !im_ib_ensure()) { ibf = 0xFFFFFFFFu; }
    }
    if (!rtt_active() && !sb_mv_on() && sb_cp_frame()) { /* W264: indiziert liegen die Quell-Vertices 1:1 im Tick-VB (wie Liste) */
        sb_cp_draw(mvp, vsh_p2bb ? 1 : (rhw ? 2 : 0), rhw ? NULL : pb, pst, n, ibf != 0xFFFFFFFFu ? 5u : g_im_prim);
    }
    if (rhw && fb_vw > 0.0f && !self_clip && g_cfg.rhw_fbclip && rhw_fbclip_rect(mvp, pb, pst, n, fb_vw, fb_vh, &fb_rc)) {
        self_clip = 2; /* W657 FIX(ISSUE191): auf den Xbox-Framebuffer clippen */
    }
    if (g_cfg.shadow_diag) { extern float g_im_diag_mvp[16]; memcpy(g_im_diag_mvp, mvp, sizeof g_im_diag_mvp); } /* DIAG(SHADOWBUF,W127) */
    IMP_MARK(IMP_P1); /* DIAG(IM-PERF,W99): RHW-Heuristik, VSH-Emulation, MVP */
    /* UV-Slot: 9 (TEXCOORD0), Fallback 2 (Shader mappt frei).
     * PERF(IM-PERF,W99): VB-Draws fuellen Slot 2 nie (memset) -> immer 9. */
    if (!fast) {
        int allzero = 1;
        for (i = 0; i < n; i++) {
            if (g_im_buf[i][9][0] != 0.0f ||
                g_im_buf[i][9][1] != 0.0f) {
                allzero = 0;
                break;
            }
        }
        if (allzero) {
            int any2 = 0;
            for (i = 0; i < n; i++) {
                if (g_im_buf[i][2][0] != 0.0f ||
                    g_im_buf[i][2][1] != 0.0f) {
                    any2 = 1;
                    break;
                }
            }
            if (any2) {
                uvslot = 2;
            }
        }
    }
    /* FIX(FX-ORIG,W90): IM-Draw mit Transform-Programm (P2): UV aus dem
     * oT0-Quellregister des Programms (Effekte: MOV oT0, v3) statt fest
     * Slot 9 / Fallback 2 (dort steht die Farbe v2 -> Textur an falscher
     * Stelle gesampelt, Effekte als Einfarb-Kleckse). */
    if (!g_submit_vb && g_im_shader) {
        const vsh_prog_t *vt = vsh_program(g_im_shader);
        if (vt && vt->kind == 2 && vt->ot0 > 0 && vt->ot0 < IM_SLOTS) { uvslot = vt->ot0; }
    }
    /* FIX(TERRAIN-UV,W84): IM-Draws der Licht-Programme (Boden-Raster der
     * Mission, oT0 = v3 per ILU-MOV) nahmen Slot 9/Fallback 2 = Vertexfarbe v2
     * als UV (Werte k/255 -> Bodentextur entlang der Farbverlaeufe gestreckt,
     * "Marmor/Wellen", Nutzer-Playtest 3.11.). Jetzt das oT0-Quellregister. */
    if (!g_submit_vb && g_im_shader >= 0x10000u) {
        const vsh_prog_t *vt = vsh_program(g_im_shader);
        int src = vt ? (vt->ot0 > 0 ? vt->ot0 : vt->ot0i) : -1;
        if (src > 0 && src < IM_SLOTS) { uvslot = src; }
    }
    g_ta_uvslot = uvslot; /* DIAG(TEXADDR,W84) */
    /* Verts konvertieren (pos=Slot0, col=Color-Slot/weiss, uv=Slot).
     * PERF(IM-PERF,W99): fast -> g_imf ist schon umgewandelt (VB: Slot 3,
     * Farbe explizit, uv Slot 9; kein Weiss-Fallback, VB-Farben sind immer
     * geschrieben). */
    if (!fast)
    for (i = 0; i < n && i < IM_VB_MAX; i++) {
        int c, zero_fb;
        out[i].pos[0] = g_im_buf[i][0][0];
        out[i].pos[1] = g_im_buf[i][0][1];
        out[i].pos[2] = g_im_buf[i][0][2];
        out[i].pos[3] = g_im_buf[i][0][3];
        c = (g_im_col_slot >= 0) ? g_im_col_slot : 3;
        /* W50 WASH: IM-Draw ohne Color-Call nimmt Diffuse aus
         * dem oD0-Quellregister seines VSH-Programms (P1/P2-Comps: v1,
         * belegt per VSH-Dump + IM-Reg-Trace) statt stale Slot 3 (VB-Slot).
         * Explizite Color-Calls und VB-Draws unveraendert (alter Pfad). */
        if (g_im_col_slot < 0 && !g_submit_vb && g_im_shader) {
            const vsh_prog_t *vc = vsh_program(g_im_shader);
            if (vc && vc->od0 >= 0 && vc->od0 < IM_SLOTS) { c = vc->od0; }
        }
        if (c >= IM_SLOTS) {
            c = 3;
        }
        /* Leerer Slot (nie geschrieben) -> weiss (alle 0 + a=0 -> a=1?).
         * FIX(TITLEBG2,W54): mit Color-Call (written) ist (0,0,0,0) eine
         * explizite transparente Farbe (Titel-Overlay, Vollbild, geblendet),
         * kein leerer Slot: kein Weiss-Fallback.
         * Ohne Color-Call (stale/leer, od0-Pfad) unveraendert.
         * FIX(MONITORVIEW,W36): ohne Color-Call Rohwert > 1.0 (stale) -> Weiss. */
        zero_fb = (g_im_buf[i][c][3] == 0.0f && g_im_buf[i][c][0] == 0.0f &&
            g_im_buf[i][c][1] == 0.0f && g_im_buf[i][c][2] == 0.0f);
        if (g_im_col_written) { zero_fb = 0; }
        if (zero_fb || (!g_im_col_written && (g_im_buf[i][c][0] > 1.0f || g_im_buf[i][c][1] > 1.0f || g_im_buf[i][c][2] > 1.0f))) {
            out[i].col[0] = out[i].col[1] = out[i].col[2] = 1.0f;
            out[i].col[3] = 1.0f;
        } else {
            /* Sonst: Slot-Inhalt uebernehmen. */
            out[i].col[0] = g_im_buf[i][c][0];
            out[i].col[1] = g_im_buf[i][c][1];
            out[i].col[2] = g_im_buf[i][c][2];
            out[i].col[3] = g_im_buf[i][c][3];
        }
        out[i].uv[0] = g_im_buf[i][uvslot][0];
        out[i].uv[1] = g_im_buf[i][uvslot][1];
    }
    n = (n > IM_VB_MAX) ? IM_VB_MAX : n;
    /* FIX(FX-ORIG,W90): Effekt-PS R0 = (V0 + C0) * T0 im Standardpfad (C0 je
     * Vertex addieren, geklemmt wie der Combiner); Shading-Pfad rechnet selbst. */
    if (!g_rq_active && g_im_pshader) {
        float fc[4];
        if (fx_ps_add_c0(fc)) {
            unsigned q, k2;
            for (q = 0; q < n; q++) {
                for (k2 = 0; k2 < 4u; k2++) {
                    float v = ov[q].col[k2] + fc[k2];
                    ov[q].col[k2] = (v > 1.0f) ? 1.0f : (v < 0.0f ? 0.0f : v);
                }
            }
        }
    }
    /* FIX(LOAD-VT-COLOR,W257): PS-Muster Farbe = V0 * C0 im Standardpfad
     * (Drahtgitter-VT: Vertex weiss, VT-Farbe aus c0); Shading-Pfad rechnet selbst. */
    if (!g_rq_active && g_im_pshader) {
        float fc[4];
        if (fx_ps_mul_c0(fc)) {
            unsigned q, k2;
            static unsigned nlog;
            if (nlog < 4u) {
                nlog++;
                HLOG_I("VTCOL ps=0x%X c0=(%.3f,%.3f,%.3f,%.3f) n=%u prim=%u f=%u", g_im_pshader,
                       fc[0], fc[1], fc[2], fc[3], n, g_im_prim, g_present_no);
            }
            for (q = 0; q < n; q++) {
                for (k2 = 0; k2 < 4u; k2++) { ov[q].col[k2] *= fc[k2]; }
            }
        }
    }
    /* M2c: Pixel-UVs (RHW/UI) normalisieren. Manche Shader schreiben
     * Texcoords in Pixeln (0..w,0..h, z.B. Lade-BG 0..640); der Xbox-Shader
     * skaliert per Konstante (macht unser Fixed-Function-Ersatz nicht).
     * Nur RHW + max|uv|>1.5 (3D-Tiling bleibt roh).
     * A2 (lin_tex_rect): NV2A adressiert LINEARtexturen (texture
     * rectangle) mit Texel-Koords, auch als 3D-Draw (Bink-Quad:
     * UV -0.5..511.5 bei rhw=0, ehem. MOVIE-Zensus). Dann
     * /(tw,th) auch ohne RHW; DXT-3D-Tiling bleibt roh. */
    { int do_norm = rhw;
      if (!do_norm && g_cfg.lin_tex_rect) {
          unsigned tf = 0; int tlin = 0;
          sb_tex_fmt(&tf, &tlin);
          do_norm = tlin;
      }
      if (g_mfx_nonorm) { do_norm = 0; } /* MONITOR-FX (W105): Wash-UVs sind normiert (swizzled, WRAP) */
      if (do_norm) {
        unsigned tw = 0, th = 0;
        float umax = 0.0f;
        sb_tex_dims(&tw, &th);
        if ((tw == 0 || th == 0) && g_cfg.lin_tex_rect) {
            /* Erster Draw: Cache noch leer -> Upload vorziehen,
             * sonst fehlen die Dims und die Norm entfaellt. */
            sb_tex_get();
            sb_tex_dims(&tw, &th);
        }
        if ((tw == 0 || th == 0) && g_cfg.lin_rhw_range) {
            /* W2B-FIX: Header-Fallback (kein Cache-Timing mehr). */
            unsigned hw = 0, hh = 0;
            if (sb_tex_hdr_dims(sb_tex_xptr(), &hw, &hh) && hw && hh) {
                tw = hw; th = hh;
            }
        }
        if (tw > 0 && th > 0) {
            for (i = 0; i < n; i++) {
                float a = (ov[i].uv[0] < 0) ? -ov[i].uv[0] : ov[i].uv[0];
                float b = (ov[i].uv[1] < 0) ? -ov[i].uv[1] : ov[i].uv[1];
                if (a > umax) { umax = a; }
                if (b > umax) { umax = b; }
            }
            if (umax > 1.5f) {
                static unsigned nnorm;
                for (i = 0; i < n; i++) {
                    ov[i].uv[0] /= (float)tw;
                    ov[i].uv[1] /= (float)th;
                }
                if (nnorm < 3) {
                    nnorm++;
                    HLOG_I("UV norm #%u: /%ux%u (umax=%.1f prim=%u n=%u)",
                           nnorm, tw, th, umax, g_im_prim, n);
                }
            }
        }
      }
    }
    if (g_cfg.shader_nan_mark) { sb_nanmark_verts(ov, n, g_im_prim, g_rtt_bound); } /* DIAG(AMD-ARTIFACTS,W302) */
    if (sb_rpf_skip(sb_tex_xptr(), ov, n)) { g_rq_active = 0; return; } /* W290: REPLAY-Schriftzug/Logo aus (nur mit Schalter) */
    IMP_MARK(IMP_P2); /* DIAG(IM-PERF,W99): UV-Slot, Umwandlung, C0, UV-Norm */
    /* Primitiv-Expansion (Xbox -> D3D11). Cull ist aus (Winding egal). */
    {
        static im_vertex_t exp[IM_VB_MAX * 3];
        unsigned e = 0;
        switch (g_im_prim) {
        case 1: /* POINTLIST */
            topo = D3D11_PRIMITIVE_TOPOLOGY_POINTLIST;
            e = n;
            break;
        case 2: /* LINELIST */
            topo = D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
            e = n;
            break;
        case 3: /* LINELOOP -> STRIP + Schluss */
            topo = D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP;
            if (n > 0 && n + 1 <= IM_VB_MAX) {
                if (!fast) { out[n] = out[0]; } /* PERF(IM-PERF,W99): fast schreibt in im_fast_expand */
                e = n + 1;
            } else {
                e = n;
            }
            break;
        case 4: /* LINESTRIP */
            topo = D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP;
            e = n;
            break;
        case 6: /* TRIANGLESTRIP -> LIST */
        case 7: /* TRIANGLEFAN -> LIST */
        case 10: /* POLYGON -> wie FAN */
            if (fast) { e = (n > 2u) ? (n - 2u) * 3u : 0u; break; } /* PERF(IM-PERF,W99): nur zaehlen */
            for (i = 2; i < n && e + 3 <= sizeof exp / sizeof exp[0]; i++) {
                if (g_im_prim == 6) {
                    const int sw = ((i - 2u) & 1u) && sb_strip_wind(); /* W747: Umlaufrichtung */
                    exp[e++] = out[sw ? i - 1 : i - 2];
                    exp[e++] = out[sw ? i - 2 : i - 1];
                    exp[e++] = out[i];
                } else {
                    exp[e++] = out[0];
                    exp[e++] = out[i - 1];
                    exp[e++] = out[i];
                }
            }
            memcpy(out, exp, (e > IM_VB_MAX ? IM_VB_MAX : e) * sizeof out[0]); /* W383: out fasst IM_VB_MAX */
            break;
        case 8: /* QUADLIST -> LIST */
            if (fast) { e = (n / 4u) * 6u; break; } /* PERF(IM-PERF,W99) */
            for (i = 0; i + 3 < n &&
                 e + 6 <= sizeof exp / sizeof exp[0];
                 i += 4) {
                exp[e++] = out[i];
                exp[e++] = out[i + 1];
                exp[e++] = out[i + 2];
                exp[e++] = out[i];
                exp[e++] = out[i + 2];
                exp[e++] = out[i + 3];
            }
            memcpy(out, exp, (e > IM_VB_MAX ? IM_VB_MAX : e) * sizeof out[0]); /* W383: out fasst IM_VB_MAX */
            break;
        case 9: /* QUADSTRIP -> LIST */
            if (fast) { e = (n >= 4u) ? ((n - 4u) / 2u + 1u) * 6u : 0u; break; } /* PERF(IM-PERF,W99) */
            for (i = 0; i + 3 < n &&
                 e + 6 <= sizeof exp / sizeof exp[0];
                 i += 2) {
                exp[e++] = out[i];
                exp[e++] = out[i + 1];
                exp[e++] = out[i + 2];
                exp[e++] = out[i];
                exp[e++] = out[i + 2];
                exp[e++] = out[i + 3];
            }
            memcpy(out, exp, (e > IM_VB_MAX ? IM_VB_MAX : e) * sizeof out[0]); /* W383: out fasst IM_VB_MAX */
            break;
        default: /* 5 TRIANGLELIST + unbekannt: direkt */
            e = n;
            break;
        }
        /* Clamp (out fasst IM_VB_MAX; Draws sind klein, greift nie). */
        if (e > IM_VB_MAX) {
            e = IM_VB_MAX;
        }
        nout = e;
    }
    if (nout == 0) {
        g_rq_active = 0;
        return;
    }
    nvb = (ibf != 0xFFFFFFFFu) ? n : nout;
    if (fast) { /* W264: Zaehler der E-Zeile */
        if (sb_im_ib_first(g_im_prim) != 0xFFFFFFFFu) { g_dsc.cnt[DSC_N_STRIP]++; }
        if (ibf != 0xFFFFFFFFu) { g_dsc.cnt[DSC_N_IDX]++; }
        g_dsc.cnt[DSC_N_VBV] += nvb;
    }
    if (g_rq_active) { /* RENDER-QA: Stream 2 */
        long long q0 = RQP_FULL ? rq_qpc() : 0;
        rq_expand_upload(g_im_prim, n, nout, ibf != 0xFFFFFFFFu);
        if (RQP_FULL) { g_rqp_q[RQP_EXP] += rq_qpc() - q0; }
    }
    if (RQP_FULL) { g_rqp_draws++; g_rqp_vin += n; g_rqp_vout += nout; if (g_rq_active) { g_rqp_shaded++; } }
    /* Upload + Draw. IMRING (31.10.): VB als Ring mit NO_OVERWRITE, DISCARD
     * nur beim Umlauf. Vorher DISCARD des ganzen 3-MB-VB pro Draw -> der
     * Treiber muss pro Draw umbenennen; bei Draw-Stuermen (bootFCS1: ~82k
     * Draws/Frame) blockierte Map bis 116 ms -> 1 Frame/35 s. */
    { extern int g_visq_on; if (g_visq_on && rhw) { extern int sb_visq_zfar(im_vertex_t *v, unsigned n, int rhw, unsigned prim); vq_zskip = sb_visq_zfar(ov, n, rhw, g_im_prim); } } /* W477 vor dem Hochladen */
    if ((g_cfg.world_rays > 0 || g_cfg.sbfx_ab) && rhw && g_im_prim == 1u) { extern int sb_visq_in_test(void); if (sb_visq_in_test()) { fxr_sun_point(ov, n); } } /* W589 SB-FX2: Sonnen-Testpunkt (Sonnenstrahlen) */
    IMP_MARK(IMP_PRE); /* DIAG(IM-PERF,W99) */
    if (fast && g_cfg.im_fast == 2) { im_fast_check_expand(ov, g_im_prim, n, nout); } /* DIAG(IM-PERF,W99) */
    if (fast) { /* PERF(IM-PERF,W99): Expansion direkt in Tick-VB bzw. IM-Ring */
        im_vertex_t *dst = NULL;
        if (g_ip_recording) { dst = sb_interp_vb_begin(nvb, &ip_vb, &vb_start); }
        if (dst) {
            if (ibf != 0xFFFFFFFFu) { memcpy(dst, ov, (size_t)n * sizeof *dst); } /* W264: Quell-Vertices */
            else { im_fast_expand(dst, ov, g_im_prim, n, nout); }
            sb_interp_vb_end(nvb);
        } else {
            ip_vb = NULL;
            if (g_cfg.im_ring && g_im_vb_pos + nvb <= IM_VB_MAX) {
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
                g_rq_active = 0;
                return;
            }
            vb_start = g_im_vb_pos;
            if (ibf != 0xFFFFFFFFu) { memcpy((im_vertex_t *)map.pData + vb_start, ov, (size_t)n * sizeof *ov); } /* W264 */
            else { im_fast_expand((im_vertex_t *)map.pData + vb_start, ov, g_im_prim, n, nout); }
            ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_im_vb, 0);
            g_im_vb_pos = g_cfg.im_ring ? vb_start + nvb : 0;
        }
    } else
    if (g_ip_recording && sb_interp_vb_write(out, nout, &ip_vb, &vb_start)) {
        /* FPS-INTERP (W69): Vertices liegen im Tick-VB (Wiedergabe ohne Kopie). */
    } else {
    ip_vb = NULL;
    if (g_cfg.im_ring && g_im_vb_pos + nout <= IM_VB_MAX) {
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
        g_rq_active = 0;
        return;
    }
    vb_start = g_im_vb_pos;
    memcpy((im_vertex_t *)map.pData + vb_start, out, nout * sizeof out[0]);
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_im_vb, 0);
    g_im_vb_pos = g_cfg.im_ring ? vb_start + nout : 0;
    }
    IMP_MARK(IMP_UP); /* DIAG(IM-PERF,W99) */
    /* DIAG(DRAWSTORM): normal ~170 Draws/Frame in der Mission; >20000 ohne
     * Present = Sturm. Caller + Draw-Form loggen (Ursache offen). */
    if (++g_im_frame_draws == 20000u) {
        static unsigned nstorm;
        extern unsigned g_im_end_caller;
        if (nstorm < 4) {
            nstorm++;
            HLOG_W("DRAWSTORM #%u: 20000 Draws seit Present #%u, caller=0x%X "
                   "prim=%u n=%u rhw=%d tex=0x%X",
                   nstorm, g_present_no, g_im_end_caller, g_im_prim, nout,
                   rhw, sb_tex_xptr());
        }
    }
    if (g_cfg.rtt_selfcopy_seq && rtt_active()) {
        /* FIX(RAIN-DROPS,W642) rtt_selfcopy_seq: Abtastbereich der Stufe 0 (UV-Huelle) und gezeichnetes Rechteck
         * (Pixel des RT, nur bei rhw mit w = 1) fuer die Selbst-Sampling-Kopie (render_rtt.c rtt_selfcopy_srv /
         * rtt_note_draw). UV ausserhalb 0..1 (WRAP) oder kein rhw -> unbekannt = ganzes RT. */
        float hu[4] = { 1e30f, 1e30f, -1e30f, -1e30f }, hp[4] = { 1e30f, 1e30f, -1e30f, -1e30f };
        int okp = rhw && n > 0, oku = n > 0;
        for (i = 0; i < n && i < IM_VB_MAX; i++) {
            const float *pp = IMPOS(i);
            const float u = ov[i].uv[0], v = ov[i].uv[1];
            if (pp[3] < 0.999f || pp[3] > 1.001f) { okp = 0; }
            if (pp[0] < hp[0]) { hp[0] = pp[0]; }
            if (pp[1] < hp[1]) { hp[1] = pp[1]; }
            if (pp[0] > hp[2]) { hp[2] = pp[0]; }
            if (pp[1] > hp[3]) { hp[3] = pp[1]; }
            if (u < hu[0]) { hu[0] = u; }
            if (v < hu[1]) { hu[1] = v; }
            if (u > hu[2]) { hu[2] = u; }
            if (v > hu[3]) { hu[3] = v; }
        }
        if (hu[0] < -0.01f || hu[1] < -0.01f || hu[2] > 1.01f || hu[3] > 1.01f) { oku = 0; }
        rtt_self_hint(oku ? hu : NULL, okp ? hp : NULL);
    } else {
        rtt_self_hint(NULL, NULL);
    }
    {
        long long tq0 = g_iml_on ? rq_qpc() : 0; /* DIAG(LOC-IM-LOCK): Texturabruf eigens */
        struct ID3D11ShaderResourceView *srv = sb_tex_get();
        unsigned has_tex = (srv != NULL) ? 1u : 0u;
        rtt_self_hint_uv_off(); /* W642: UV-Huelle gilt nur fuer Stufe 0 */
        if (tq0) { g_iml_ph[IMP_N] += rq_qpc() - tq0; }
        /* FIX(WORLDVIEW,W65): Pixel-Shader ohne Textur-Stufe 0
         * (PSTextureModes Stufe 0 = NONE) sampelt auf der Xbox nichts –
         * die noch gebundene Stage-0-Textur ist ein Rest des vorigen Draws.
         * Beleg: Zellenkarte (RT 128x128, PS 0xAB80400 = reine Vertexfarbe,
         * texmodes=0) wurde mit einem wechselnden Fremd-Texel multipliziert
         * -> Sichtzellen falsch -> Gelaende/Objekte nur im 1. Frame nach
         * START gezeichnet (W65_d3/rb0, BERICHT W65). */
        if (has_tex && ps_stage0_none()) {
            srv = NULL;
            has_tex = 0u;
        }
        /* W315 TEX-WHITE-AMD: Stufe 0 belegt, aber keine SRV -> zaehlen (Textur-Gesundheit);
         * tex_missing_mark=1 (DIAG) bindet stattdessen eine Markierungsfarbe je Grund. */
        if (!srv && sb_tex_xptr() && !ps_stage0_none()) {
            srv = sb_th_missing(sb_tex_why(), g_present_no, sb_tex_xptr());
            has_tex = srv ? 1u : 0u;
            if (srv) { /* DIAG(ISSUE-TEX, nur mit tex_missing_mark): markierte Stufe 0 einmal je xptr ins Log */
                static unsigned mx0[64], mn0;
                unsigned q, xp0 = sb_tex_xptr(), hh[5] = { 0, 0, 0, 0, 0 };
                for (q = 0; q < mn0 && mx0[q] != xp0; q++) {}
                if (q == mn0 && mn0 < 64u) {
                    mx0[mn0++] = xp0;
                    __try { for (q = 0; q < 5u; q++) { hh[q] = *(unsigned *)(uintptr_t)(xp0 + q * 4u); } }
                    __except (EXCEPTION_EXECUTE_HANDLER) {}
                    HLOG_W("TEXMARK stufe=0 f=%u xp=0x%X hdr=[%08X %08X %08X %08X %08X] why=%u vs=0x%X ps=0x%X",
                           g_present_no, xp0, hh[0], hh[1], hh[2], hh[3], hh[4], sb_tex_why(), g_im_shader, g_im_pshader);
                }
            }
        }
        if (g_cfg.bloom_diag && !srv && sb_tex_xptr() && rtt_active() && rq_in_mission() && !ps_stage0_none()) {
            /* DIAG(SHADE-BLOOM,W112): Stufe 0 belegt, aber keine SRV (Shading: T0 = 1) */
            static unsigned nx[64], nn;
            unsigned q, xp0 = sb_tex_xptr(), sxp[4], snn[4], h[5] = { 0, 0, 0, 0, 0 };
            for (q = 0; q < nn && nx[q] != xp0; q++) {}
            if (q == nn && nn < 64u) {
                nx[nn++] = xp0;
                sb_tex_stages(sxp, snn);
                __try { for (q = 0; q < 5u; q++) { h[q] = *(unsigned *)(uintptr_t)(xp0 + q * 4u); } }
                __except (EXCEPTION_EXECUTE_HANDLER) {}
                HLOG_W("BLOOM notex f=%u xp=0x%X hdr=[%08X %08X %08X %08X %08X] why=%u sh=%d vs=0x%X ps=0x%X vb=%d prim=%u n=%u rhw=%d tgt=%d st=0x%X/0x%X/0x%X/0x%X",
                       g_present_no, xp0, h[0], h[1], h[2], h[3], h[4], sb_tex_why(), g_rq_active, g_im_shader,
                       g_im_pshader, g_submit_vb, g_im_prim, n, rhw, g_rtt_bound, sxp[0], sxp[1], sxp[2], sxp[3]);
            }
        }
        g_sub_xptr = sb_tex_xptr(); g_sub_tex = has_tex;
        rq_srv0 = srv; /* RENDER-QA: Stufe 0 wie bisher bestimmt */
        if (g_cfg.tex_addr || g_mfx_kind == MFX_WASH || g_ta_mfx) { /* FIX(TEXADDR,W84) / MONITOR-FX (W105) */
            if (g_mfx_kind != MFX_WASH) { g_ta_mfx = 0; }
            sb_ta_apply((int)has_tex);
        }
        if (g_cfg.rq_diag && has_tex && rq_in_mission()) { sb_ta_diag(out, nout, rhw); } /* DIAG(TEXADDR,W84) */
        ip_tex = has_tex;
        if (has_tex) {
            g_im_texd++;
        } else {
            g_im_notex++;
        }
        /* SHADE-PERF (W80): Shading-Draws binden t0..t3 in rq_bind selbst */
        if (!(g_rq_active && g_cfg.shade_gpuvb)) { ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &srv); }
        /* W253 DRAW-OPT: Konstanten (MVP + has_tex) erst lokal bestimmen, dann
         * Ring (im_cb_ring=1) oder wie bisher Map(DISCARD) des 80-B-Puffers. */
        /* FIX(FX-ORIG,W90): Alpha-Test im has_tex-Wort (Bit 0 bleibt has_tex,
         * die Interp-Wiedergabe uebernimmt das Wort unveraendert). */
        if (fx_nv(0x300u, 0u)) {
            unsigned af = fx_nv(0x33Cu, 0x207u) & 0xFFFFu;
            if (af >= 0x200u && af <= 0x206u) {
                has_tex |= ((af - 0x1FFu) << 8) | ((fx_nv(0x340u, 0u) & 0xFFu) << 16);
                ip_tex = has_tex;
            }
        }
        /* FIX(STARTSEQ-BARS,W98): Xbox D3DTSS_ALPHAKILL der Stufe 0
         * (Deferred-TextureState 0x21A8B0 + 11*4, D3DTALPHAKILL_ENABLE = 4).
         * Das Spiel setzt es je Missions-Frame (FUN_00045F60) und kodiert
         * z. B. die Fuellung der Status-Check-Balken nur im Texel-Alpha
         * (FUN_00092710). RT-Texturen ausgenommen (bei uns immer BGRA,
         * X8-RTs haetten sonst Alpha 0 statt 1). */
        if (g_cfg.fx_alphakill && (has_tex & 1u) && !sb_tex_rtt_hit()) {
            unsigned ak = 0, scn = 0, mlp = 0;
            __try {
                ak = *(volatile unsigned *)(uintptr_t)SBA(0x21A8DCu);
                scn = *(volatile unsigned *)(uintptr_t)M3D_SCENE_ADDR;
                mlp = *(volatile unsigned *)(uintptr_t)M3D_MLOOP_ADDR;
            } __except (EXCEPTION_EXECUTE_HANDLER) { ak = 0; }
            /* 1 = nur Mission (Szene 0x2C, mloop=1; Menues/Filme bleiben
             * bitgenau), 2 = ueberall (der Zustand bleibt nach einer Mission
             * stehen). */
            if (g_cfg.fx_alphakill < 2 && !(scn == 0x2Cu && mlp == 1u)) { ak = 0; }
            if (ak & 4u) { has_tex |= 0x1000000u; ip_tex = has_tex; }
        }
        if (g_cfg.loc_lookstat > 0) { loc_render_lookstat(rhw, has_tex); } /* DIAG(W358 LOC-LOOK) */
        if (fxr_cls) { unsigned fb = fxr_draw_bits(); if (fb) { has_tex |= fb; ip_tex = has_tex; } } /* W133 REM-FX: weicher Partikel */
        memcpy(imcbd, mvp, sizeof mvp);
        imcbd[16] = has_tex;
        imcbd[17] = imcbd[18] = imcbd[19] = 0u; /* W678 MONFX-GRAIN: kein Korn-Versatz im Spielbild (render_interp_grain.h) */
        cb_slot = g_cfg.im_cb_ring ? imcb_put(imcbd) : -1;
        if (cb_slot < 0) {
        { static LARGE_INTEGER qpf;
          LARGE_INTEGER qc0, qc1;
          static unsigned nslow;
          if (!qpf.QuadPart) { QueryPerformanceFrequency(&qpf); }
          QueryPerformanceCounter(&qc0);
        hr = ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_im_cb, 0,
                                     D3D11_MAP_WRITE_DISCARD, 0, &map);
          QueryPerformanceCounter(&qc1);
          if ((qc1.QuadPart - qc0.QuadPart) * 1000 > qpf.QuadPart * 50 &&
              nslow < 8) {
              nslow++;
              HLOG_W("IM-SLOW #%u: MapCB %lldms", nslow,
                     (qc1.QuadPart - qc0.QuadPart) * 1000 / qpf.QuadPart);
          }
        }
        if (FAILED(hr)) {
            g_rq_active = 0;
            return;
        }
        memcpy(map.pData, imcbd, sizeof imcbd);
        { LARGE_INTEGER qu0, qu1;
          LARGE_INTEGER qpf2;
          QueryPerformanceFrequency(&qpf2);
          QueryPerformanceCounter(&qu0);
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_im_cb, 0);
          QueryPerformanceCounter(&qu1);
          if ((qu1.QuadPart - qu0.QuadPart) * 1000 > qpf2.QuadPart * 50) {
              HLOG_W("IM-SLOW: UnmapCB %lldms (nout=%u)",
                     (qu1.QuadPart - qu0.QuadPart) * 1000 / qpf2.QuadPart,
                     nout);
          }
        }
        }
    }
    IMP_MARK(IMP_CB); /* DIAG(IM-PERF,W99): Textur + Konstanten */

    if (g_fix_blend) { /* W2B-FIX: scoped Blend-Off (Bink-Alpha=0). */
        sb_render_blend_state(&sbon, &sbs, &sbd);
        sb_render_blend(27, 0);
    }
    /* COLORMASK (W33): Blend-Maske + DepthStencil aus Spiel-States;
     * rs_*=0 nimmt exakt den alten Pfad (RHW->off, sonst on). */
    { int rhw_ds = rhw; /* W304 FLARE-OCCL: Test-Draw im Sichtbarkeitstest (P2 ins RT) mit Tiefentest wie NV2A */
      if (rhw && vsh_em == 2 && rtt_active()) { /* W758 (#232): jede Primitive (LoC-Sonne = Faecher), render_visqz.h */
          extern int sb_visq_ztest(void);
          if (sb_visqz_game_depth(rhw, 1, sb_visq_ztest())) { rhw_ds = 0; } }
      g_im_p2zt = 0; /* W313 P2-ZTEST: P2-Pixel ins Spiel-RT mit Tiefenflaeche -> Tiefenzustand des Spiels wie NV2A */
      if (rhw_ds && vsh_em == 2 && rtt_active() && p2z_ztest()) { rhw_ds = 0; g_im_p2zt = 1; }
      rs_apply_states(rhw_ds); }
    g_im_submits++;
    /* SHADE-PERF (W80): Shading-Draws (shade_gpuvb=1) setzen Layout/Stream 0/
     * VS/PS/t0 in rq_bind/rq_draw selbst -> hier nicht doppelt (bei
     * Fehlschlag von rq_bind unten nachgeholt). */
    if (!(g_rq_active && g_cfg.shade_gpuvb)) {
        ID3D11DeviceContext_IASetInputLayout(g_ctx, g_im_layout);
        ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, ip_vb ? &ip_vb : &g_im_vb, &stride,
                                               &offset);
    }
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, topo);
    if (!(g_rq_active && g_cfg.shade_gpuvb)) { ID3D11DeviceContext_VSSetShader(g_ctx, g_im_vs, NULL, 0); }
    if (!(g_rq_active && g_cfg.shade_gpuvb)) { ID3D11DeviceContext_PSSetShader(g_ctx, g_im_ps, NULL, 0); }
    if (cb_slot >= 0) { imcb_bind(cb_slot); } /* W253 DRAW-OPT im_cb_ring: b0 VS+PS per Versatz */
    else {
    ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 0, 1, &g_im_cb);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 0, 1, &g_im_cb);
    }
    if (g_rq_active) { /* RENDER-QA: generierte VS/PS + Stufen 0..3 */
        long long q0 = RQP_FULL ? rq_qpc() : 0;
        int lean = g_cfg.shade_gpuvb;
        if (!rq_bind(rq_srv0, rhw) && lean) { /* alter Pfad: Zustand nachholen */
            ID3D11DeviceContext_IASetInputLayout(g_ctx, g_im_layout);
            ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, ip_vb ? &ip_vb : &g_im_vb, &stride, &offset);
            ID3D11DeviceContext_VSSetShader(g_ctx, g_im_vs, NULL, 0);
            ID3D11DeviceContext_PSSetShader(g_ctx, g_im_ps, NULL, 0);
            ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &rq_srv0);
        }
        if (!g_rq_active && (g_cfg.tex_addr || g_mfx_kind == MFX_WASH)) { sb_ta_apply(rq_srv0 != NULL); } /* FIX(TEXADDR,W84): Fallback alter Pfad */
        if (RQP_FULL) { g_rqp_q[RQP_BIND] += rq_qpc() - q0; }
    }
    if (g_cfg.sbar_diag > 1 && nout == (unsigned)g_cfg.sbar_diag && sb_tex_xptr()) {
        /* DIAG(STARTSEQ-BARS,W98): Balken-Textur alle 150 Frames zwangsweise
         * neu laden + dumpen (beschreibt das Spiel die Texel zur Laufzeit?). */
        static unsigned sb_lastf, sb_pend;
        unsigned sx = sb_tex_xptr();
        if (sb_pend && g_present_no != sb_lastf) {
            char nm[32];
            ID3D11ShaderResourceView *ssrv = sb_tex_get(); /* dirty -> Neu-Upload */
            sb_pend = 0;
            _snprintf_s(nm, sizeof nm, _TRUNCATE, "_f%u", g_present_no);
            HLOG_W("SBAR texdump f=%u xp=0x%X srv=%u", g_present_no, sx, ssrv ? 1u : 0u);
            if (ssrv) { rq_dump_srv_named(ssrv, sx, nm); }
            sb_lastf = g_present_no;
        } else if (!sb_pend && g_present_no - sb_lastf >= 150u) {
            sb_tex_mark_dirty(sx);
            sb_pend = 1; sb_lastf = g_present_no;
        }
    }
    /* MISSION3D-Zensus (W25, DIAG): NDC-Bereich + Zustand je Draw,
     * Pixel per Occlusion-Query (Ergebnis in M3D-pix-Zeilen). */
    { int m3d_qs = 0;
    if (m3d_on && m3d_nskip < (unsigned)g_cfg.m3d_census_skip) { m3d_nskip++; m3d_ndraw++; } /* DIAG(W98) */
    else if (m3d_on && m3d_ndraw < M3D_MAXDRAWS + (unsigned)g_cfg.m3d_census_skip) {
        float mnx = 1e30f, mxx = -1e30f, mny = 1e30f, mxy = -1e30f;
        float mnz = 1e30f, mxz = -1e30f;
        float mpx2 = 1e30f, mpxx2 = -1e30f, mpy2 = 1e30f, mpyx2 = -1e30f;
        float mnu2 = 1e30f, mxu2 = -1e30f, mnv2 = 1e30f, mxv2 = -1e30f;
        unsigned wpos = 0, wneg = 0, wzero = 0, inside = 0, kk2;
        unsigned cbon2, cbs2, cbd2;
        char tgt2[40];
        struct ID3D11ShaderResourceView *csrv2;
        unsigned t3_fmt = 0; int t3_lin = 0;
        unsigned t3_xp[4], t3_n[4];
        for (kk2 = 0; kk2 < nout; kk2++) {
            float X2 = out[kk2].pos[0]*mvp[0]+out[kk2].pos[1]*mvp[4]+out[kk2].pos[2]*mvp[8]+out[kk2].pos[3]*mvp[12];
            float Y2 = out[kk2].pos[0]*mvp[1]+out[kk2].pos[1]*mvp[5]+out[kk2].pos[2]*mvp[9]+out[kk2].pos[3]*mvp[13];
            float Z2 = out[kk2].pos[0]*mvp[2]+out[kk2].pos[1]*mvp[6]+out[kk2].pos[2]*mvp[10]+out[kk2].pos[3]*mvp[14];
            float W2 = out[kk2].pos[0]*mvp[3]+out[kk2].pos[1]*mvp[7]+out[kk2].pos[2]*mvp[11]+out[kk2].pos[3]*mvp[15];
            if (out[kk2].pos[0] < mpx2) { mpx2 = out[kk2].pos[0]; }
            if (out[kk2].pos[0] > mpxx2) { mpxx2 = out[kk2].pos[0]; }
            if (out[kk2].pos[1] < mpy2) { mpy2 = out[kk2].pos[1]; }
            if (out[kk2].pos[1] > mpyx2) { mpyx2 = out[kk2].pos[1]; }
            if (out[kk2].uv[0] < mnu2) { mnu2 = out[kk2].uv[0]; }
            if (out[kk2].uv[0] > mxu2) { mxu2 = out[kk2].uv[0]; }
            if (out[kk2].uv[1] < mnv2) { mnv2 = out[kk2].uv[1]; }
            if (out[kk2].uv[1] > mxv2) { mxv2 = out[kk2].uv[1]; }
            if (W2 > 1e-9f) {
                float nx2 = X2 / W2, ny2 = Y2 / W2, nz2 = Z2 / W2;
                wpos++;
                if (nx2 < mnx) { mnx = nx2; } if (nx2 > mxx) { mxx = nx2; }
                if (ny2 < mny) { mny = ny2; } if (ny2 > mxy) { mxy = ny2; }
                if (nz2 < mnz) { mnz = nz2; } if (nz2 > mxz) { mxz = nz2; }
                if (nx2 >= -1.0f && nx2 <= 1.0f && ny2 >= -1.0f && ny2 <= 1.0f && nz2 >= 0.0f && nz2 <= 1.0f) { inside++; }
            } else if (W2 < -1e-9f) { wneg++; } else { wzero++; }
        }
        if (!wpos) { mnx = mxx = mny = mxy = mnz = mxz = 0.0f; }
        csrv2 = sb_tex_get();
        if (g_cfg.sbar_diag > 1 && nout == (unsigned)g_cfg.sbar_diag) { /* DIAG(STARTSEQ-BARS,W98): Vertex-Dump */
            extern unsigned g_rq_psconst[8], g_rq_psconst_set;
            unsigned vq;
            HLOG_W("SBAR vdump f=%u i=%u xp=0x%X vs=0x%X ps=0x%X n=%u psc0=0x%08X psc1=0x%08X set=0x%X",
                   g_present_no, m3d_ndraw, sb_tex_xptr(), g_im_shader, g_im_pshader, nout,
                   g_rq_psconst[0], g_rq_psconst[1], g_rq_psconst_set);
            for (vq = 0; vq < nout; vq++) {
                HLOG_W("SBAR v f=%u i=%u k=%u pos=%.4f,%.4f,%.4f,%.4f col=%.3f,%.3f,%.3f,%.3f uv=%.4f,%.4f",
                       g_present_no, m3d_ndraw, vq, out[vq].pos[0], out[vq].pos[1], out[vq].pos[2], out[vq].pos[3],
                       out[vq].col[0], out[vq].col[1], out[vq].col[2], out[vq].col[3], out[vq].uv[0], out[vq].uv[1]);
            }
        }
        sb_tex_fmt(&t3_fmt, &t3_lin);
        sb_tex_stages(t3_xp, t3_n);
        sb_render_blend_state(&cbon2, &cbs2, &cbd2);
        if (rtt_active()) {
            unsigned rw2 = 0, rh2 = 0;
            rtt_cur_dims(&rw2, &rh2);
            sprintf_s(tgt2, sizeof tgt2, "RT%d-%ux%u", g_rtt_bound, rw2, rh2);
        } else {
            sprintf_s(tgt2, sizeof tgt2, "BB-%ux%u", g_bb_w, g_bb_h);
        }
        HLOG_W("M3D draw f=%u i=%u xp=0x%X %s p=%u n=%u rhw=%d vs=0x%X x=[%.1f,%.1f] y=[%.1f,%.1f] ndcx=[%.2f,%.2f] ndcy=[%.2f,%.2f] ndcz=[%.2f,%.2f] w=%u/%u/%u in=%u col=(%.2f,%.2f,%.2f,%.2f) uv=[%.2f,%.2f]x[%.2f,%.2f] tex=%u bl=%u/%u/%u tgt=%s vp=%ux%u ds=%s zen=%u xfm=0x%X why=%u rtt=%u s1=0x%X s2=0x%X s3=0x%X ps=0x%X cm=0x%X dm=%u se=%u sf=0x%X sx=0x%X st=%u",
               g_present_no, m3d_ndraw, sb_tex_xptr(), g_submit_vb ? "VB" : "IM", g_im_prim, nout, rhw, g_im_shader,
               mpx2, mpxx2, mpy2, mpyx2, mnx, mxx, mny, mxy, mnz, mxz, wpos, wneg, wzero, inside,
               out[0].col[0], out[0].col[1], out[0].col[2], out[0].col[3],
               mnu2, mxu2, mnv2, mxv2, csrv2 ? 1u : 0u, cbon2, cbs2, cbd2, tgt2,
               g_vp_game.w, g_vp_game.h, rhw ? "off" : "on", m3d_zenable,
               t3_fmt, sb_tex_why(), sb_tex_rtt_hit(), t3_xp[1], t3_xp[2], t3_xp[3], g_im_pshader, rs_cmask, rs_dmask, rs_st_enable, rs_st_func, g_sub_xptr, g_sub_tex);
        /* DIAG(FRONT-HANGAR,W101): Spiel-Tiefenfunktion + Polygon-Offset je Draw */
        HLOG_W("M3D zst f=%u i=%u zf=0x%X zen=0x%X poe=0x%X/0x%X/0x%X pof=0x%X pob=0x%X",
               g_present_no, m3d_ndraw, fx_nv(0x354u, 0u), fx_nv(0x30Cu, 0u),
               fx_nv(0x338u, 0u), fx_nv(0x334u, 0u), fx_nv(0x330u, 0u),
               fx_nv(0x384u, 0u), fx_nv(0x388u, 0u));
        if (g_sba_loc) { /* DIAG(W448): Schattierungsmodus (NV097 0x37C SHADE_MODE, GL 0x1D00 FLAT / 0x1D01 SMOOTH) */
            HLOG_W("M3D shm f=%u i=%u sm=0x%X has=%d", g_present_no, m3d_ndraw, fx_nv(0x37Cu, 0u), fx_nv_has(0x37Cu));
        }
        if (g_sba_loc) { /* DIAG(LOC-ORIGINAL,W363): Sampler-Zustand + Texturkopf je Stufe (Kanten-Zensus loc_texfilt) */
            unsigned ls_xp[4], ls_n[4], lk;
            sb_tex_stages(ls_xp, ls_n);
            for (lk = 0; lk < 4u; lk++) {
                unsigned ts = SBA(0x21A8B0u) + lk * 128u, v[9] = {0}, fw = 0, sz = 0, q;
                if (!ls_xp[lk]) { continue; }
                for (q = 0; q < 9u; q++) { v[q] = sb_ta_u32(ts + q * 4u); }
                fw = sb_ta_u32(ls_xp[lk] + 12u); sz = sb_ta_u32(ls_xp[lk] + 16u);
                HLOG_W("M3D lsmp f=%u i=%u st=%u xp=0x%X adr=%u/%u filt=%u/%u/%u lod=0x%X maxmip=%u an=%u fmtw=0x%X size=0x%X",
                       g_present_no, m3d_ndraw, lk, ls_xp[lk], v[0], v[1], v[3], v[4], v[5], v[6], v[7], v[8], fw, sz);
            }
        }
        /* VSH-Dump (vsh_dump): Stage0-Datenzeiger je Draw (Alias-Flips
         * des Comp-Xptr sichtbar machen): nur Frames #1+#2. */
        if (g_cfg.vsh_dump && m3d_nframes <= 2u) {
            __try {
                unsigned xxp = sb_tex_xptr();
                unsigned xdata = xxp ? *(unsigned *)(uintptr_t)(xxp + 4u) : 0u;
                HLOG_W("M3D xpdata f=%u i=%u xp=0x%X data=0x%X rtt=%u",
                       g_present_no, m3d_ndraw, xxp, xdata, sb_tex_rtt_hit());
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        /* DIAG(TEX3D,W31): VS-/PS-Structs je Handle einmal (Combiner-Pfad:
         * sampelt die Weiss-PS eine Textur? Lighting-VS?). SEH-geschuetzt. */
        { static unsigned seen_vs3[16], seen_ps3[16];
          unsigned q3, fnd3;
          for (q3 = 0, fnd3 = 0; q3 < 16u; q3++) {
              if (seen_vs3[q3] == g_im_shader) { fnd3 = 1; break; }
              if (!seen_vs3[q3]) { break; }
          }
          if (!fnd3 && q3 < 16u && g_im_shader) {
              unsigned base3 = g_im_shader & ~1u;
              seen_vs3[q3] = g_im_shader;
              __try {
                  unsigned *hd3 = (unsigned *)(uintptr_t)base3;
                  int s3;
                  HLOG_W("TEX3D vs=0x%X: ref=%u flags=0x%X progsize=%u dwords=%u",
                         g_im_shader, hd3[0], hd3[1], hd3[2], hd3[3]);
                  for (s3 = 0; s3 < 8; s3++) {
                      unsigned *sl3 = (unsigned *)(uintptr_t)(base3 + 0x14u + (unsigned)s3 * 16u);
                      HLOG_W("TEX3D vs=0x%X slot[%d]: stream=%u off=%u fmt=0x%02X",
                             g_im_shader, s3, sl3[0], sl3[1], sl3[2] & 0xFFu);
                  }
              } __except (EXCEPTION_EXECUTE_HANDLER) {
                  HLOG_W("TEX3D vs=0x%X: Struct nicht lesbar", g_im_shader);
              }
          }
          for (q3 = 0, fnd3 = 0; q3 < 16u; q3++) {
              if (seen_ps3[q3] == g_im_pshader) { fnd3 = 1; break; }
              if (!seen_ps3[q3]) { break; }
          }
          if (!fnd3 && q3 < 16u && g_im_pshader) {
              unsigned base3 = g_im_pshader & ~1u;
              seen_ps3[q3] = g_im_pshader;
              __try {
                  unsigned *hd3 = (unsigned *)(uintptr_t)base3;
                  unsigned pdef = hd3[2];
                  HLOG_W("TEX3D ps=0x%X: raw=[%08X %08X %08X %08X %08X %08X %08X %08X]",
                         g_im_pshader, hd3[0], hd3[1], hd3[2], hd3[3],
                         hd3[4], hd3[5], hd3[6], hd3[7]);
                  if (pdef >= 0x10000u && pdef < SB_HOST_LIM()) { /* W315 */
                      unsigned *pd = (unsigned *)(uintptr_t)pdef;
                      HLOG_W("TEX3D ps=0x%X def=0x%X: combiner=%u texmodes=0x%08X rgbin0=0x%08X finalABCD=0x%08X inputTex=0x%X",
                             g_im_pshader, pdef, pd[0xD4u / 4u], pd[0xD8u / 4u],
                             pd[0x88u / 4u], pd[0x20u / 4u], pd[0xE0u / 4u]);
                  } else {
                      HLOG_W("TEX3D ps=0x%X: kein pPSDef (direkt?)", g_im_pshader);
                  }
              } __except (EXCEPTION_EXECUTE_HANDLER) {
                  HLOG_W("TEX3D ps=0x%X: Struct nicht lesbar", g_im_pshader);
              }
          }
        }
        /* MISSION3D: Pro-3D-Draw Konstanten-Fenster c88-c107 (nur Frames
         * #1+#2): Wo steht die WorldViewProj-Matrix pro Objekt? */
        if ((!rhw || g_cfg.vsh_dump) && m3d_nframes <= 2u) {
            __try {
                unsigned vr2;
                for (vr2 = 88u; vr2 < 108u; vr2 += 4u) {
                    const float *w0 = (const float *)(uintptr_t)(SBA(0x21BCA8u) + vr2 * 16u);
                    const float *w1 = (const float *)(uintptr_t)(SBA(0x21BCA8u) + (vr2 + 1u) * 16u);
                    const float *w2 = (const float *)(uintptr_t)(SBA(0x21BCA8u) + (vr2 + 2u) * 16u);
                    const float *w3 = (const float *)(uintptr_t)(SBA(0x21BCA8u) + (vr2 + 3u) * 16u);
                    HLOG_W("M3D vcw f=%u i=%u r=%u: %.4f %.4f %.4f %.4f ; %.4f %.4f %.4f %.4f ; %.4f %.4f %.4f %.4f ; %.4f %.4f %.4f %.4f",
                           g_present_no, m3d_ndraw, vr2,
                           w0[0], w0[1], w0[2], w0[3], w1[0], w1[1], w1[2], w1[3],
                           w2[0], w2[1], w2[2], w2[3], w3[0], w3[1], w3[2], w3[3]);
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        /* VSH-Dump (vsh_dump): Viewport-/Material-Konstanten je Draw
         * (c-38/-37 = Spiegel 58/59, c42 = Spiegel 138): nur Frames #1+#2. */
        if (g_cfg.vsh_dump && m3d_nframes <= 2u) {
            __try {
                const float *vm38 = (const float *)(uintptr_t)(SBA(0x21BCA8u) + 58u * 16u);
                const float *vm37 = (const float *)(uintptr_t)(SBA(0x21BCA8u) + 59u * 16u);
                const float *vc42 = (const float *)(uintptr_t)(SBA(0x21BCA8u) + 138u * 16u);
                HLOG_W("M3D vsh f=%u i=%u vs=0x%X: m38=[%.4f %.4f %.4f %.4f] m37=[%.4f %.4f %.4f %.4f] c42=[%.4f %.4f %.4f %.4f]",
                       g_present_no, m3d_ndraw, g_im_shader,
                       vm38[0], vm38[1], vm38[2], vm38[3], vm37[0], vm37[1], vm37[2], vm37[3],
                       vc42[0], vc42[1], vc42[2], vc42[3]);
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        if (m3d_nq < M3D_MAXQ) {
            if (!m3d_q[m3d_nq]) {
                D3D11_QUERY_DESC qd2;
                qd2.Query = D3D11_QUERY_OCCLUSION; qd2.MiscFlags = 0;
                if (FAILED(ID3D11Device_CreateQuery(g_dev, &qd2, &m3d_q[m3d_nq]))) { m3d_q[m3d_nq] = NULL; }
            }
            if (m3d_q[m3d_nq]) {
                ID3D11DeviceContext_Begin(g_ctx, (ID3D11Asynchronous *)m3d_q[m3d_nq]);
                m3d_qdraw[m3d_nq] = m3d_ndraw;
                m3d_nq++;
                m3d_qs = 1;
            }
        }
        m3d_ndraw++;
    }
    if (g_cfg.rq_diag) { rq_census_draw(rhw, nout); rq_dlg_draw(out, nout, rhw, rq_srv0, g_im_prim); } /* DIAG(RENDER-QA,W77) */
    /* SIDESMEAR: Selbst-Sampling-Draw auf Aspect-Box clippen. */
    if (self_clip) { sb_selfclip_begin(self_clip == 2 ? &fb_rc : NULL); }
    if (g_cfg.fx_wireframe) { xw_on = sb_xfx_wire_begin(rhw, &xw_saved); } /* W240: vor der FPS-INTERP-Aufzeichnung (ip_snap liest den RS) */
    IMP_MARK(IMP_ST); /* DIAG(IM-PERF,W99): Zustaende + Diagnosen */
    lgs = sb_line_gs_for_draw(topo, g_rq_active); /* FIX(ISSUE-EMP,W352) */
    g_line_gs_rec = lgs; /* W352: Zwischenbilder zeichnen die Linie gleich breit */
    if (g_sba_loc && (g_cfg.loc_trs_diag & 16) && n <= 64u && sb_tex_xptr() == g_cfg.loc_trs_tex) {
        /* DIAG(W561) Bit 16: Aufrufer der Draws mit Textur loc_trs_tex (Baeume), je Aufrufer einmal, hoechstens 16 */
        extern unsigned g_im_end_caller, dd_caller;
        static unsigned seen[16], nseen;
        unsigned c = g_submit_vb ? dd_caller : g_im_end_caller, k;
        for (k = 0; k < nseen && seen[k] != c; k++) {}
        if (k == nseen && nseen < 16u) {
            seen[nseen++] = c;
            HLOG_I("LOCTRS tex-aufrufer tex=0x%X aufrufer=0x%X vb=%d n=%u vs=0x%X f=%u", sb_tex_xptr(), c, g_submit_vb ? 1 : 0, n,
                   g_im_shader, g_present_no);
        }
    }
    if (g_sba_loc && (g_cfg.loc_trs_diag & 64)) {
        /* DIAG(W561) Bit 64: je Spielbild einmal die Teilmatrizen der Objekte aus den vier Zeichenlisten des Spiels
         * (L0 [0x3025D0] u16/Anzahl [0x2FF4C4] -> FUN_0003c2b0, L1 [0x2FE010] u32/[0x2FF990] -> FUN_0003c4c0,
         * L2 [0x2FF4D8] u16/[0x300DCC] und L3 [0x2FFA50] u16/[0x300E1C] -> FUN_0003c6d0; je Eintrag 4 Byte).
         * Objekttabelle [0x2F70AC] je 0x60, Teile ab +0x50 je 0x1E0, Weltmatrix je Puffer (k+4)*0x40, k = 0/1, gezeichnet
         * wird k = [0x3071E0], geschrieben [0x306A6C]. Je Liste: Teile, Teile mit ungleichen Puffern, Teile, deren
         * gezeichneter Puffer sich gegen das vorletzte Spielbild (gleicher Puffer) geaendert hat. Nur lesen. */
        static const unsigned lst[4][3] = { { 0x3025D0u, 0x2FF4C4u, 2u }, { 0x2FE010u, 0x2FF990u, 4u },
                                            { 0x2FF4D8u, 0x300DCCu, 2u }, { 0x2FFA50u, 0x300E1Cu, 2u } };
        static unsigned lastf2 = 0xFFFFFFFFu, nl2;
        static float snap[2][256][16];
        extern unsigned st_w561_sl; /* hoechstens 20 Zeilen je 200 Spielbilder, damit ein Respawn spaet im Match erfasst wird */
        static unsigned slf0;
        if (g_present_no - slf0 >= 200u) { slf0 = g_present_no; st_w561_sl = 0; }
        if (g_present_no != lastf2 && nl2 < 20000u && st_w561_sl < 20u && (!(g_cfg.loc_trs_diag & 2) || sb_pf_active())) {
            unsigned vw = 0, wr = 0, tab = 0, L, np_all = 0, ns = 0;
            unsigned cnt[4] = { 0, 0, 0, 0 }, nparts[4] = { 0, 0, 0, 0 }, ndiff[4] = { 0, 0, 0, 0 }, nchg[4] = { 0, 0, 0, 0 };
            float mxd = 0.0f, mxc = 0.0f;
            lastf2 = g_present_no;
            __try {
                vw = *(volatile const unsigned *)(uintptr_t)0x3071E0u;
                wr = *(volatile const unsigned *)(uintptr_t)0x306A6Cu;
                tab = *(volatile const unsigned *)(uintptr_t)0x2F70ACu;
                for (L = 0; L < 4u; L++) {
                    unsigned i;
                    cnt[L] = *(volatile const unsigned *)(uintptr_t)lst[L][1];
                    if (cnt[L] > 512u) { cnt[L] = 0; }
                    for (i = 0; i < cnt[L]; i++) {
                        unsigned id = lst[L][2] == 2u ? *(volatile const unsigned short *)(uintptr_t)(lst[L][0] + i * 4u)
                                                      : *(volatile const unsigned *)(uintptr_t)(lst[L][0] + i * 4u);
                        unsigned ent = tab + (id & 0xFFFFu) * 0x60u, np = *(volatile const unsigned char *)(uintptr_t)(ent + 0x36u);
                        unsigned parts = *(volatile const unsigned *)(uintptr_t)(ent + 0x50u), p, q;
                        for (p = 0; p < np && p < 16u; p++) {
                            const volatile float *m0 = (const volatile float *)(uintptr_t)(parts + p * 0x1E0u + 4u * 0x40u);
                            const volatile float *m1 = m0 + 16;
                            float d = 0.0f, c = 0.0f;
                            for (q = 0; q < 16u; q++) { d = fmaxf(d, fabsf(m0[q] - m1[q])); }
                            if (d > 1e-3f) { ndiff[L]++; }
                            mxd = fmaxf(mxd, d);
                            if (ns < 256u) {
                                const volatile float *mv = (vw & 1u) ? m1 : m0;
                                for (q = 0; q < 16u; q++) { c = fmaxf(c, fabsf(mv[q] - snap[vw & 1u][ns][q])); snap[vw & 1u][ns][q] = mv[q]; }
                                if (c > 1e-3f) { nchg[L]++; }
                                mxc = fmaxf(mxc, c);
                                ns++;
                            }
                            nparts[L]++; np_all++;
                        }
                    }
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) { np_all = 0xFFFFFFFFu; }
            nl2++; st_w561_sl++;
            HLOG_I("LOCTRS slot f=%u sicht=%u schreib=%u | L0 %u/%u/%u/%u L1 %u/%u/%u/%u L2 %u/%u/%u/%u L3 %u/%u/%u/%u (Objekte/Teile/ungleich/geaendert) max ungleich %.4g geaendert %.4g",
                   g_present_no, vw, wr, cnt[0], nparts[0], ndiff[0], nchg[0], cnt[1], nparts[1], ndiff[1], nchg[1], cnt[2], nparts[2],
                   ndiff[2], nchg[2], cnt[3], nparts[3], ndiff[3], nchg[3], (double)mxd, (double)mxc);
        }
    }
    if (g_sba_loc && (g_cfg.loc_trs_diag & 128) && n <= 64u && sb_tex_xptr() == g_cfg.loc_trs_tex) {
        /* DIAG(W561) Bit 128: Wettlauf-Probe je Baum-Draw: Zeichenpuffer [0x3071E0] gegen den Stand beim ersten Baum-Draw
         * dieses Spielbilds, Schreibpuffer [0x306A6C] gleich Zeichenpuffer, Render-Auftrag [0x306EEC]; Thread. Zeile je 200
         * Spielbilder (Zaehler). */
        static unsigned lastf3 = 0xFFFFFFFFu, vw0, nfr, ndr, nsw, neq, njob0, nthr, tid0, nlr;
        unsigned vw = 0, wr = 0, job = 0, tid = GetCurrentThreadId();
        __try {
            vw = *(volatile const unsigned *)(uintptr_t)0x3071E0u;
            wr = *(volatile const unsigned *)(uintptr_t)0x306A6Cu;
            job = *(volatile const unsigned *)(uintptr_t)0x306EECu;
        } __except (EXCEPTION_EXECUTE_HANDLER) { vw = wr = job = 0xFFFFFFFFu; }
        if (g_present_no != lastf3) {
            lastf3 = g_present_no; vw0 = vw; nfr++;
            if (!tid0) { tid0 = tid; }
            if (nfr >= 200u && nlr < 200u) {
                nlr++;
                HLOG_I("LOCTRS race f=%u Spielbilder=%u Baum-Draws=%u Zeichenpuffer gewechselt waehrend Bild=%u Schreib==Zeichen=%u Auftrag frei beim Zeichnen=%u anderer Thread=%u",
                       g_present_no, nfr, ndr, nsw, neq, njob0, nthr);
                nfr = ndr = nsw = neq = njob0 = nthr = 0;
            }
        }
        ndr++;
        if (vw != vw0) { nsw++; }
        if (vw == wr) { neq++; }
        if (job == 0u) { njob0++; }
        if (tid != tid0) { nthr++; }
    }
    if (g_sba_loc && (g_cfg.loc_trs_diag & 32) && n <= 64u && sb_tex_xptr() == g_cfg.loc_trs_tex) {
        /* DIAG(W561) Bit 32: Matrix der ersten 3 Draws mit Textur loc_trs_tex je Spielbild (nur Zahlen), hoechstens 1500 Zeilen;
         * mit Bit 2 nur waehrend pf_ring */
        static unsigned nml, lastf = 0xFFFFFFFFu, kf;
        if (g_present_no != lastf) { lastf = g_present_no; kf = 0; }
        if (kf < 3u && nml < 1500u && (!(g_cfg.loc_trs_diag & 2) || sb_pf_active())) {
            kf++; nml++;
            unsigned vw = 0xFFFFFFFFu;
            __try { vw = *(volatile const unsigned *)(uintptr_t)0x3071E0u; } __except (EXCEPTION_EXECUTE_HANDLER) { vw = 0xFFFFFFFFu; } /* Sicht-Index des Spiels (FUN_0003c6d0) */
            HLOG_I("LOCTRS mat f=%u k=%u sicht=%u m=%.5g %.5g %.5g %.5g | %.5g %.5g %.5g %.5g | %.5g %.5g %.5g %.5g | %.5g %.5g %.5g %.5g", g_present_no, kf, vw,
                   mvp[0], mvp[1], mvp[2], mvp[3], mvp[4], mvp[5], mvp[6], mvp[7], mvp[8], mvp[9], mvp[10], mvp[11], mvp[12], mvp[13],
                   mvp[14], mvp[15]);
        }
    }
    /* FIX(RAIN-DROPS,W642) rtt_selfcopy_seq: Draw liest sein gebundenes RT ueber die Selbstkopie -> direkt in T statt in
     * den MSAA-Zwilling (aa_direct_begin), damit die Nachkopie der Rechtecke ohne Aufloesen des ganzen RT auskommt. */
    const int aadir = g_cfg.rtt_selfcopy_seq && g_aa_on && g_rtt_selfread >= 0 && g_rtt_selfread == g_rtt_bound &&
                      aa_direct_begin(g_ctx, &aad_r, &aad_d, &aad_t);
    if (g_aa_on && !aadir) { extern int g_aa_a2c_draw; aa_predraw(g_ctx, g_rq_active && g_aa_a2c_draw); } /* W592 EDGE-AA: Laden + A2C vor der Aufzeichnung */
    g_ip_aadir = aadir; /* W642: Zwischenbilder zeichnen diesen Draw ebenso direkt */
    if (g_sba_loc && !g_ip_recording && nout >= 3u && (!rhw || vsh_em == 2)) { /* W783: Kamera des Spielbilds fuer den Bloom */
        shfx_bl_cam_note(mvp, nout, rhw != 0, rtt_active() ? (const void *)g_rtt[g_rtt_bound].rtv : (const void *)g_rtv);
    }
    ID3D11RasterizerState *cull_prev = NULL; /* FIX(W747) loc_cull: CullMode des Spiels (render_cull.h) */
    const int cull_set = sb_cull_applies(g_sba_loc, g_cfg.loc_cull, g_im_prim, !rhw || vsh_em == 2) ? im_cull_begin(&cull_prev) : 0;
    if (g_ip_recording) { /* FPS-INTERP (W69): Draw samt Zustand aufzeichnen */
        long long q0 = RQP_ON ? rq_qpc() : 0;
        g_phud_in_cap = 1; /* W125: Zwischenbilder hier stecken in cap */
        g_ip_sigparts[0] = g_im_shader; /* DIAG(FPS-INTERP-2) */
        g_ip_sigparts[1] = sb_tex_xptr();
        g_ip_sigparts[2] = g_im_pshader;
        if (fast) { /* PERF(IM-PERF,W99): Stichproben aus den Quell-Vertices */
            g_ip_ib1 = (ibf != 0xFFFFFFFFu) ? ibf + 1u : 0u; /* W264 DRAW-OPT2 */
            sb_interp_rec_draw_src(ov, g_im_prim, n, nout, topo, mvp, ip_tex, !rhw ? 1 : vsh_em == 2 ? IP_CLS_PRE : 0, /* W759: P2 im RT markiert */
                                   (g_im_shader * 16777619u) ^ (sb_tex_xptr() * 2654435761u) ^
                                       (g_im_pshader * 40503u) ^ g_im_prim,
                                   ip_raw, ip_vb ? vb_start : 0xFFFFFFFFu);
        } else
        sb_interp_rec_draw(out, nout, topo, mvp, ip_tex, !rhw ? 1 : vsh_em == 2 ? IP_CLS_PRE : 0, /* W759: P2 im RT markiert */
                           (g_im_shader * 16777619u) ^ (sb_tex_xptr() * 2654435761u) ^
                               (g_im_pshader * 40503u) ^ g_im_prim,
                           ip_raw, ip_vb ? vb_start : 0xFFFFFFFFu);
        g_phud_in_cap = 0;
        g_ip_tw = NULL; /* W237 */
        if (RQP_ON) { g_rqp_q[RQP_CAP] += rq_qpc() - q0; }
    }
    { long long q0 = RQP_ON ? rq_qpc() : 0;
    int fxq = g_cfg.fx_diag ? fx_draw_pre(out, nout, rhw, g_im_prim, mvp) : 0; /* DIAG(FX-ORIG,W90) */
    if (g_cfg.p2z_diag) { p2z_note(out, nout, rhw, vsh_em, g_im_prim, g_im_p2zt, mvp); } /* DIAG(P2-ZTEST,W313) */
    if (g_cfg.loc_zft_diag & 2) { zft_note(fast ? ov : out, fast ? n : nout, &g_im_buf[0][0][0], IM_SLOTS * 4u, rhw, vsh_em, mvp); } /* DIAG(W569) */
    if (g_projd_hit) { projd_note(fast ? ov : out, fast ? n : nout, rhw, vsh_em, g_im_prim, mvp, g_rq_active); } /* DIAG(ISSUE49) */
    if (g_cfg.line_diag) { static const float z4[4]; lined_note(out, nout, rhw, vsh_em, g_im_prim, g_im_p2zt, fast ? z4 : g_im_buf[0][2], fast ? z4 : g_im_buf[0][3], g_im_col_slot, g_rq_active); } /* DIAG(ISSUE-EMP,W352) */
    if (g_cfg.bloom_diag) { bloom_diag_pre(out, nout, n, rhw, g_im_prim, rq_srv0); } /* DIAG(SHADE-BLOOM,W112) */
    { extern int g_visq_on; if (g_visq_on) { extern void sb_visq_draw_note(void); sb_visq_draw_note(); } } /* FIX(SHADE-M2,W117) vis_query: Draws im Sichtbarkeitstest */
    if (g_cfg.vis_diag) { extern void sb_visq_draw_diag(const im_vertex_t *v, unsigned n, int rhw, unsigned prim, unsigned tex); sb_visq_draw_diag(ov, n, rhw, g_im_prim, ip_tex); } /* DIAG(FLARE-OCCL,W304) */
    if (fxr_cls) { fxr_bind(); } else if (fxr_on) { fxr_note_other(); } /* W133 REM-FX: Tiefen-Kopie, Effekt-PS */
    if (lgs) { ID3D11DeviceContext_GSSetShader(g_ctx, lgs, NULL, 0); g_ls_draws++; } /* FIX(ISSUE-EMP,W352) */
    if (vq_zskip) { /* W477 vis_zfar: auf der NV2A kein Pixel -> Abfrage zaehlt 0 */ }
    else if (g_rq_active) { rq_draw(ip_vb ? ip_vb : g_im_vb, nout, vb_start, ibf); } /* RENDER-QA; W264 ibf */
    else if (ibf != 0xFFFFFFFFu) { /* W264 DRAW-OPT2: Strip/Fan/Quad ueber festen Indexpuffer */
        sb_im_ib_bind(g_ctx);
        WD_CALL("draw_im", g_ctx, ID3D11DeviceContext_DrawIndexed(g_ctx, nout, ibf, (INT)vb_start));
    }
    else { WD_CALL("draw_im", g_ctx, ID3D11DeviceContext_Draw(g_ctx, nout, vb_start)); }
    if (cull_set) { im_cull_end(cull_prev); } /* W747 */
    if (lgs) { ID3D11DeviceContext_GSSetShader(g_ctx, NULL, NULL, 0); g_line_gs_rec = NULL; } /* FIX(ISSUE-EMP,W352): Spiel-Draws sonst ohne GS */
    if (aadir) { aa_direct_end(g_ctx, aad_r, aad_d, aad_t); } /* W642: Zwilling wieder binden, T gilt als neuer */
    if (fxr_cls) { fxr_after(fast ? ov : out, fast ? n : nout); } /* W133 REM-FX: Glut/Licht, Energie */
    if (g_cfg.bloom_diag) { bloom_diag_post(); } /* DIAG(SHADE-BLOOM,W112) */
    fx_draw_post(fxq); /* DIAG(FX-ORIG,W90) */
    if (g_cfg.p2z_diag) { p2z_post(); } /* DIAG(P2-ZTEST,W313) */
    if (g_projd_hit) { projd_post(); } /* DIAG(ISSUE49) */
    if (g_cfg.line_diag) { lined_post(); } /* DIAG(ISSUE-EMP,W352) */
    if (RQP_ON) { g_rqp_q[RQP_DRAW] += rq_qpc() - q0; } } /* DIAG(SHADE-PERF,W80): auch alter Pfad */
    if (g_cfg.sbar_probe[0] && m3d_on) { sbar_probe_after(rhw, nout); } /* DIAG(STARTSEQ-BARS,W98) */
    if (xw_on) { sb_xfx_wire_end(xw_saved); } /* W240 */
    if (self_clip) { sb_selfclip_end(); }
    if (g_ta_mfx && !g_cfg.tex_addr && !g_rq_active) { /* MONITOR-FX (W105): Wash-Sampler sofort zuruecksetzen (Init-CLAMP) */
        ID3D11SamplerState *d0 = sb_ta_sampler(0, 0);
        if (d0) { ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 1, &d0); g_ta_bound = d0; }
        g_ta_smp = NULL;
        g_ta_mfx = 0;
    }
    if (m3d_qs) { ID3D11DeviceContext_End(g_ctx, (ID3D11Asynchronous *)m3d_q[m3d_nq - 1]); }
    /* DIAG(WORLDVIEW,W65): wv_diag=2 -> grosses RT (>= 512 px)
     * nach jedem Farb-Draw (cm != 0, kein Tiefenvorpass) im Zensus-Frame
     * dumpen (Aufbau der Welt im RT31 Draw fuer Draw; Kappe wie MONDUMP). */
    if (g_cfg.wv_diag >= 2 && m3d_on && rtt_active() && rs_cmask != 0u &&
        g_rtt[g_rtt_bound].w >= 512u) {
        static unsigned wvf, wvk; /* eigener Zaehler: m3d_ndraw steht ab 400 still */
        if (wvf != g_present_no) { wvf = g_present_no; wvk = 0; }
        wvk++;
        HLOG_W("WVDUMP f=%u k=%u i=%u slot=%d vs=0x%X xp=0x%X n=%u",
               g_present_no, wvk, m3d_ndraw, g_rtt_bound, g_im_shader, sb_tex_xptr(), nout);
        mon_dump_slot(g_rtt_bound, g_present_no, 500u + wvk, 0);
    }
    }
    if (g_sba_loc && g_cfg.loc_shadow_trace && rtt_active() && g_rtt[g_rtt_bound].isdepth) { /* DIAG(W553): grosse Tiefenpass-Draws */
        extern void sb_rtt_shtrc_draw(const im_vertex_t *v, unsigned n, unsigned prim, int rhw);
        sb_rtt_shtrc_draw(fast ? ov : out, fast ? n : nout, g_im_prim, rhw);
    }
    if (g_cfg.loc_raindiag && !g_sba_loc && g_im_prim == 7u) { /* DIAG(W669): SB-Tropfen-Linsen im Dump-Bild */
        extern unsigned g_rd_dump_at;
        extern int rtt_cur_slot(void);
        static unsigned nl;
        unsigned lx = 0;
        __try { lx = *(volatile unsigned *)(uintptr_t)SBA(0x351644u); } __except (EXCEPTION_EXECUTE_HANDLER) { lx = 0; }
        if (g_rd_dump_at && g_present_no == g_rd_dump_at && lx && sb_tex_xptr() == lx && nl < 40u) {
            const im_vertex_t *q = fast ? ov : out;
            nl++;
            HLOG_I("SBRAIND draw #%u n=%u nout=%u rhw=%d vsh=%d rq=%d zskip=%d slot=%d cur=%d vp=%u,%u %ux%u "
                   "p0=(%.1f %.1f %.3f %.3f) p1=(%.1f %.1f) uv0=(%.3f %.3f) uv1=(%.3f %.3f) col0=(%.2f %.2f %.2f %.2f) ps=0x%X",
                   nl, n, nout, rhw, vsh_em, g_rq_active, vq_zskip, g_rtt_bound, rtt_cur_slot(), g_vp_game.x, g_vp_game.y,
                   g_vp_game.w, g_vp_game.h, (double)q[0].pos[0], (double)q[0].pos[1], (double)q[0].pos[2], (double)q[0].pos[3],
                   (double)q[1].pos[0], (double)q[1].pos[1], (double)q[0].uv[0], (double)q[0].uv[1], (double)q[1].uv[0],
                   (double)q[1].uv[1], (double)q[0].col[0], (double)q[0].col[1], (double)q[0].col[2], (double)q[0].col[3],
                   g_im_pshader);
            if (nl == 1u || nl == 29u) { mon_dump_slot(g_rtt_bound, g_present_no, 900u + nl, 1); }
        }
    }
    rtt_note_draw(g_im_prim, nout, rhw, sb_tex_xptr());
    if (g_cfg.tex_dump) { sb_rem_note_draw(rhw, sb_tex_xptr()); } /* DIAG(REM-FRAME,W103) */
    if (g_fix_blend) { /* W2B-FIX: Blend-Restore (kein Leck in UI/HUD). */
        sb_render_blend(27, (int)sbon);
        sb_render_blend(19, (int)sbs);
        sb_render_blend(20, (int)sbd);
        g_fix_blend = 0;
    }
    if (topo == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST) {
        g_im_tris += nout / 3;
    }
}
