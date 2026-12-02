/* render_retro.c - W666 SB-EXTRAS: Retro-Look der Mission (fx_retro), Experimental, Standard aus.
 *
 *  fx_retro = 1  PS2-Look, 2 = Game-Boy-Look (Raster, Farben, Dithering: render_retro_core.h).
 *
 * Zwei Eingriffe, beide nur in der SB-Mission (sb_in_mission, nicht LoC), nie in VR (wie W240):
 *  1. Pass "retro" in der Nachbearbeitungskette (render_post.c, nach vapor, vor edge): Kopie des gezeigten
 *     Bildes + ein Vollbild-Dreieck (sb_post_fs_t). Wirkt damit auf Welt, Cockpit, Monitore und HUD
 *     gleich (Monitore konsistent), mit FPS-INTERP auf jedes gezeigte Bild (auch das Pause-Standbild).
 *     Waehrend der Look aktiv ist, laufen die Remaster-Bildpaesse shfx/fxr (Cockpit-Licht/-Leuchten,
 *     Farbe, FXAA/SMAA, SSAO, Explosionslicht) nicht (render_post.c) und Vaporwave tritt zurueck (ein Look).
 *  2. Mip-Grenze der Spieltexturen (sb_retro_tex, aus sb_tex_get): Texturen mit Mip-Kette werden ab der
 *     Stufe mit Kante <= sb_retro_tex_cap (PS2 256 px, GB 128 px) gebunden (eigene SRV auf dieselbe Textur,
 *     MostDetailedMip); Render-Targets, Tiefe und Texturen ohne Mip-Kette bleiben. Kleiner Zwischenspeicher
 *     je Quell-SRV (mit Referenz, damit kein Zeiger-Recycling falsche Ansichten liefert), geleert beim
 *     Abschalten/ausserhalb der Mission, beim Wechsel des Looks (andere Grenze) und wenn er voll wird.
 * Look aus: kein Pass, sb_retro_tex gibt die SRV unveraendert zurueck (kein Zustand, bitgleich). */
#include "render_int.h"
#include "sb_profile.h"  /* g_sba_loc */
#include "sb_state.h"    /* sb_in_mission */
#include "render_post.h" /* sb_post_fs_t */
#include "render_retro.h"
#include "render_retro_core.h"

static sb_post_fs_t rp = { kSbRetroVS, kSbRetroPS, 48, "XFX: Retro-Ressourcen gescheitert -> fx_retro wirkungslos" };
static unsigned rp_nlog, rp_field;

int sb_retro_mode(void)
{
    if (g_cfg.fx_retro <= 0 || g_cfg.vr_enable || g_sba_loc || rp.state < 0 || !sb_in_mission()) { return SB_RETRO_OFF; }
    return g_cfg.fx_retro >= 2 ? SB_RETRO_GB : SB_RETRO_PS2;
}

void sb_retro_apply(ID3D11RenderTargetView *rtv, ID3D11Resource *res)
{
    D3D11_MAPPED_SUBRESOURCE map;
    sb_retro_grid_t g;
    unsigned bx = 0, by = 0, bw = 0, bh = 0;
    float cb[12];
    int mode = sb_retro_mode();
    if (!mode || !rtv || !res || !g_ctx) { return; }
    if (!sb_post_fs_init(&rp) || !sb_post_fs_ensure_copy(&rp, res)) { return; }
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)rp.tex, res);
    if (FAILED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)rp.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) { return; }
    sb_aspect_box(&bx, &by, &bw, &bh);
    if (!bh || bh > rp.th || !bw || bw > rp.tw) { bx = 0; by = 0; bw = rp.tw; bh = rp.th; } /* Box ausserhalb der Kopie (unerwartet): ganzes Bild */
    sb_retro_grid(mode, (float)bx, (float)by, (float)bh, &g);
    if (!g_post_capture) { rp_field ^= 1u; } /* Halbbild je gezeigtem Bild; Aufnahmen (W559) schreiben nicht fort */
    cb[0] = g.x0;
    cb[1] = g.y0;
    cb[2] = g.cw;
    cb[3] = g.ch;
    cb[4] = (float)mode;
    cb[5] = (mode == SB_RETRO_PS2 && g_cfg.fx_retro_flicker) ? (float)rp_field : -1.0f;
    cb[6] = (float)rp.tw;
    cb[7] = (float)rp.th;
    cb[8] = (float)bx;
    cb[9] = (float)by;
    cb[10] = (float)(bx + bw);
    cb[11] = (float)(by + bh);
    memcpy(map.pData, cb, sizeof cb);
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)rp.cb, 0);
    sb_post_fs_draw(&rp, rtv, (float)rp.tw, (float)rp.th);
    if (rp_nlog < 3u && !g_post_capture) {
        rp_nlog++;
        HLOG_I("XFX: Retro-Pass %s %ux%u Box %u,%u %ux%u Zelle %.2fx%.2f flimmern=%d f=%u", mode == SB_RETRO_GB ? "GB" : "PS2",
               rp.tw, rp.th, bx, by, bw, bh, g.cw, g.ch, cb[5] >= 0.0f, g_present_no);
    }
}

/* ------------------------------------------------------------------ */
/* Mip-Grenze der Spieltexturen                                         */
/* ------------------------------------------------------------------ */
#define RT_SLOTS 4096u          /* Zweierpotenz */
#define RT_FLUSH (RT_SLOTS * 3u / 4u)
typedef struct {
    ID3D11ShaderResourceView *src; /* Schluessel (mit Referenz) */
    ID3D11ShaderResourceView *lo;  /* Ansicht ab kleinerer Stufe, NULL = Quelle unveraendert binden */
} rt_slot_t;
static rt_slot_t rt_tab[RT_SLOTS];
static unsigned rt_n, rt_frame = 0xFFFFFFFFu, rt_nlo, rt_nlog;
static int rt_mode; /* Look, fuer den die Ansichten im Zwischenspeicher gelten */
static SRWLOCK rt_lock = SRWLOCK_INIT;

static unsigned rt_hash(const void *p)
{
    unsigned v = (unsigned)(uintptr_t)p;
    v ^= v >> 15;
    v *= 0x2C1B3C6Du;
    v ^= v >> 12;
    return v & (RT_SLOTS - 1u);
}

static void rt_flush(void) /* unter rt_lock */
{
    unsigned i;
    for (i = 0; i < RT_SLOTS && rt_n; i++) {
        if (!rt_tab[i].src) { continue; }
        if (rt_tab[i].lo) { ID3D11ShaderResourceView_Release(rt_tab[i].lo); }
        ID3D11ShaderResourceView_Release(rt_tab[i].src);
        rt_tab[i].src = rt_tab[i].lo = NULL;
        rt_n--;
    }
    rt_n = 0;
}

/* Ansicht ab der Stufe mit Kante <= cap, NULL = nicht noetig/nicht moeglich */
static ID3D11ShaderResourceView *rt_make_lo(ID3D11ShaderResourceView *s, unsigned cap)
{
    D3D11_SHADER_RESOURCE_VIEW_DESC vd;
    D3D11_TEXTURE2D_DESC td;
    D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    ID3D11Resource *r = NULL;
    ID3D11ShaderResourceView *lo = NULL;
    unsigned levels, w, h, k, m0;
    ID3D11ShaderResourceView_GetDesc(s, &vd);
    if (vd.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) { return NULL; }
    ID3D11ShaderResourceView_GetResource(s, &r);
    if (!r) { return NULL; }
    ID3D11Resource_GetType(r, &dim);
    if (dim != D3D11_RESOURCE_DIMENSION_TEXTURE2D) { ID3D11Resource_Release(r); return NULL; }
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)r, &td);
    if (td.BindFlags & (D3D11_BIND_RENDER_TARGET | D3D11_BIND_DEPTH_STENCIL)) { ID3D11Resource_Release(r); return NULL; }
    m0 = vd.Texture2D.MostDetailedMip;
    levels = vd.Texture2D.MipLevels == (UINT)-1 ? td.MipLevels - m0 : vd.Texture2D.MipLevels;
    w = td.Width >> m0;
    h = td.Height >> m0;
    k = sb_retro_mip_skip(w ? w : 1u, h ? h : 1u, levels, cap);
    if (k) {
        vd.Texture2D.MostDetailedMip = m0 + k;
        vd.Texture2D.MipLevels = levels - k;
        if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, r, &vd, &lo))) { lo = NULL; }
        if (lo) {
            rt_nlo++;
            if (rt_nlog < 6u) {
                rt_nlog++;
                HLOG_I("XFX: Retro-Mip #%u %ux%u (%u Stufen) -> ab Stufe %u (%ux%u) f=%u", rt_nlo, w, h, levels, k,
                       w >> k ? w >> k : 1u, h >> k ? h >> k : 1u, g_present_no);
            }
        }
    }
    ID3D11Resource_Release(r);
    return lo;
}

ID3D11ShaderResourceView *sb_retro_tex(ID3D11ShaderResourceView *s)
{
    ID3D11ShaderResourceView *out = s;
    unsigned i, n;
    if (g_cfg.fx_retro <= 0 && !rt_n) { return s; } /* Standard: kein Zugriff, kein Zustand */
    AcquireSRWLockExclusive(&rt_lock);
    if (rt_frame != g_present_no) { /* Gatter einmal je Spielbild */
        int mode = sb_retro_mode();
        rt_frame = g_present_no;
        if (mode != rt_mode && rt_n) { rt_flush(); } /* aus oder anderer Look (andere Grenze) */
        rt_mode = mode;
    }
    if (rt_mode != SB_RETRO_OFF && s) {
        i = rt_hash(s);
        for (n = 0; n < RT_SLOTS && rt_tab[i].src && rt_tab[i].src != s; n++) { i = (i + 1u) & (RT_SLOTS - 1u); }
        if (rt_tab[i].src != s) { /* neu */
            if (rt_n >= RT_FLUSH) {
                rt_flush();
                i = rt_hash(s);
            }
            ID3D11ShaderResourceView_AddRef(s);
            rt_tab[i].src = s;
            rt_tab[i].lo = rt_make_lo(s, sb_retro_tex_cap(rt_mode));
            rt_n++;
        }
        if (rt_tab[i].lo) { out = rt_tab[i].lo; }
    }
    ReleaseSRWLockExclusive(&rt_lock);
    return out;
}
