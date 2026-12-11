/* ctrl_light.c - W789 CTRL-LIGHT-OVERLAY (GitHub #244): Anbindung und Zeichnung (Beschreibung in ctrl_light.h, Kern in
 * ctrl_light_core.h). Ein kleines Element unten mittig im Spielbild im Stil einer VT-Warnanzeige: dunkles Glasfeld mit
 * Metallrand, links die Lampe (pulsiert mit der Helligkeit der echten Lampe), daneben das Ereignis in Leuchtschrift
 * (Farbe nach Dringlichkeit) und die belegte Taste als Tastenkappe. Ein Quad nach Clip/Video/F11-Bild (nie in
 * Aufnahmen), vor Chat/Benachrichtigungen (die ihm ausweichen), Bereich gesichert. Keine Eingriffe ins Spiel. */
#include "render_int.h"
#include "sb_overlay.h"
#include "overlay_style.h"
#include "sb_photo.h"
#include "sb_state.h"
#include "sb_lang.h"
#include "loc_pad.h"
#include "loc_replayctl.h"
#include "input_sbc_usb.h"
#include "ctrl_light_core.h"
#include "ctrl_light.h"
#include "hlog.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* LED-Stand des Spiels (CONTROLLER.md §9): Modus-Tabelle je LED (Schritt 16, Modus bei +0), Mapper-Port, Feedback. */
#define CL_MODE_SB 0x4AF218u
#define CL_MODE_LOC 0x28EDC8u
#define CL_PORT_SB 0x352274u
#define CL_PORT_LOC 0x306B20u
#define CL_FB_STRIDE 0x56u
#define CL_FB_LEDS 66u
/* Farben 0xRRGGBB aus Dezimalanteilen (keine Hex-Literale, die wie Spieladressen aussehen - REGION-GUARD) */
#define CL_RGB(r, g, b) ((unsigned)(((r) << 16) | ((g) << 8) | (b)))

/* Masse in Einheiten (ovs_px): Hoehe 20, Rand 4, Lampe 12 */
#define CU_H 20.0f
#define CU_PAD 4.0f
#define CU_LAMP 12.0f
#define CU_GAP 5.0f
#define CU_EV 11.5f
#define CU_KEY 10.0f
#define CU_CAP_H 14.0f
#define CU_CAP_PAD 4.0f

static SRWLOCK s_plock = SRWLOCK_INIT;
static imap_profile_t s_prof;
static volatile LONG s_have_prof;
static volatile LONG s_dev = CL_DEV_KBM;

void ctl_set_profile(const imap_profile_t *prof)
{
    if (!prof) return;
    AcquireSRWLockExclusive(&s_plock);
    s_prof = *prof;
    ReleaseSRWLockExclusive(&s_plock);
    InterlockedExchange(&s_have_prof, 1);
}

void ctl_note_dev(int dev)
{
    if (!g_cfg.ctrl_light_overlay || dev < 0 || dev >= CL_DEV_N) return;
    if (InterlockedExchange(&s_dev, dev) != dev && g_cfg.ctrl_light_test)
        HLOG_I("CTRLLIGHT: zuletzt benutztes Geraet %d (f=%u)", dev, g_present_no);
}

/* Aktivitaet = Wechsel gegenueber dem vorigen Poll (nur Vergleich, nichts gespeichert ausser dem letzten Stand):
 * Pad-Tasten, Sticks ueber 40 %, Trigger ueber 50 %; Joystick-Tasten und POV. */
void ctl_note_snap(const imap_snap_t *snap)
{
    static unsigned pad_prev, joy_prev;
    unsigned pad = 0, joy = 0;
    int j, k;
    if (!g_cfg.ctrl_light_overlay || !snap) return;
    if (snap->pad_present) {
        pad = snap->pad.buttons;
        pad |= (snap->pad.lx > 13107 || snap->pad.lx < -13107) ? 1u << 16 : 0u;
        pad |= (snap->pad.ly > 13107 || snap->pad.ly < -13107) ? 1u << 17 : 0u;
        pad |= (snap->pad.rx > 13107 || snap->pad.rx < -13107) ? 1u << 18 : 0u;
        pad |= (snap->pad.ry > 13107 || snap->pad.ry < -13107) ? 1u << 19 : 0u;
        pad |= snap->pad.lt > 127 ? 1u << 20 : 0u;
        pad |= snap->pad.rt > 127 ? 1u << 21 : 0u;
    }
    for (j = 0; j < IMAP_JOY_MAX; j++) {
        if (!(snap->joy_mask & (1u << j))) continue;
        for (k = 0; k < IJOY_BTNS / 32; k++) joy = joy * 31u + snap->joy[j].btn[k];
        for (k = 0; k < IJOY_POVS; k++) joy = joy * 31u + (unsigned)(snap->joy[j].pov[k] + 1);
    }
    if (pad != pad_prev && pad) ctl_note_dev(CL_DEV_PAD);
    if (joy != joy_prev && joy_prev) ctl_note_dev(CL_DEV_JOY);
    pad_prev = pad;
    joy_prev = joy;
}

void ctl_note_sbc(const uint16_t buttons[3])
{
    static uint16_t prev[3];
    static int have;
    uint16_t b2;
    if (!g_cfg.ctrl_light_overlay || !buttons) return;
    b2 = (uint16_t)(buttons[2] & 0x0003u); /* bi32/33; Kippschalter bi34..38 stehen und zaehlen nicht */
    if (have && (buttons[0] != prev[0] || buttons[1] != prev[1] || b2 != prev[2]) && (buttons[0] | buttons[1] | b2))
        ctl_note_dev(CL_DEV_SBC);
    prev[0] = buttons[0];
    prev[1] = buttons[1];
    prev[2] = b2;
    have = 1;
}

/* ------------------------------------------------------------------ Messpunkt */
static int ctl_ctx(int *ctx)
{
    *ctx = CL_CTX_COCKPIT;
    if (g_cfg.vr_enable || sb_photo_active() || sb_ovl_open()) return 0;
    if (g_sba_loc) return loc_mouse_mission() && !loc_rpc_viewer(); /* eigener VT abgesetzt, kein Replay */
    if (!sb_in_mission()) return 0; /* Live-Mission (nicht Titel-Demo/Wiedergabe) */
    {
        int full = 0;
        __try {
            full = (*(volatile const unsigned short *)(uintptr_t)SBA(0x3516DCu) & 0xFFFFu) == 1u;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            full = 0;
        }
        if (full || g_cfg.monitor_view > 0) *ctx = CL_CTX_VIEW;
    }
    return 1;
}

static void ctl_read(cl_sample_t *s)
{
    uint32_t mb = g_sba_loc ? CL_MODE_LOC : SBA(CL_MODE_SB);
    uint32_t pa = g_sba_loc ? CL_PORT_LOC : SBA(CL_PORT_SB);
    uint32_t fb = g_sba_loc ? SBC_FB_BASE_LOC : SBA(SBC_FB_BASE_SB);
    uint8_t b[20];
    int k;
    s->lvl_ok = 0;
    __try {
        uint32_t port;
        for (k = 0; k < CL_SLOTS; k++) s->mode[k] = *(volatile const uint32_t *)(uintptr_t)(mb + 16u * (uint32_t)k);
        port = *(volatile const uint32_t *)(uintptr_t)pa;
        if (port < 4u) {
            memcpy(b, (const void *)(uintptr_t)(fb + port * CL_FB_STRIDE + CL_FB_LEDS), sizeof b);
            for (k = 0; k < CL_SLOTS; k++) s->lvl[k] = (uint8_t)((k & 1) ? (b[k >> 1] >> 4) : (b[k >> 1] & 15u));
            s->lvl_ok = 1;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        memset(s->mode, 0, sizeof s->mode);
        s->lvl_ok = 0;
    }
}

/* ------------------------------------------------------------------ TEST (ctrl_light_test) */
static volatile LONG s_shot_req, s_shot_n;

/* ctrl_light_test = 2: Probelampen ohne Spielbezug (nur Anzeige, ueberlagert den Messpunkt): Nachladen, dann Brand
 * (loest sofort ab), Brand aus -> Nachladen wieder, aus; danach Sicht verschmutzt. Beginnt, sobald der Spieler 120
 * Bilder lang steuert; einmal je Eintritt (3 = alle 40 s wiederholt). */
static void ctl_test_probe(cl_sample_t *s, uint32_t now)
{
    static uint32_t t0;
    static unsigned ok_frames;
    uint32_t t;
    int lvl, on[CL_SLOTS] = { 0 }, k;
    if (g_cfg.ctrl_light_test < 2) return;
    if (!s->ctx_ok) {
        ok_frames = 0;
        t0 = 0;
        return;
    }
    if (++ok_frames < 120u) return;
    if (!t0) {
        t0 = now ? now : 1u;
        HLOG_I("CTRLLIGHT: TEST Probefolge beginnt (f=%u)", g_present_no);
    }
    t = now - t0;
    if (g_cfg.ctrl_light_test >= 3) t %= 40000u; /* 3: Folge alle 40 s wiederholen (z. B. nach dem Start ohne Cockpit) */
    if (t < 12000u) on[24] = 1;                 /* Nachladen 0..12 s */
    if (t >= 3000u && t < 9000u) on[14] = 1;    /* Brand 3..9 s (wichtiger) */
    if (t >= 14000u && t < 19000u) on[13] = 1;  /* Sicht verschmutzt 14..19 s */
    lvl = (int)((now / 33u) % 16u);
    lvl = lvl < 8 ? lvl * 2 : (15 - lvl) * 2; /* Pulsieren 0..F wie Modus 3 */
    if (lvl > 15) lvl = 15;
    for (k = 0; k < CL_SLOTS; k++) {
        if (!on[k]) continue;
        s->mode[k] = CL_MODE_PULSE;
        s->lvl[k] = (uint8_t)lvl;
    }
}

/* ------------------------------------------------------------------ Zustand */
static cl_state_t s_st;
static int s_st_init;
static int s_disp = -1, s_ctx = CL_CTX_COCKPIT;
static float s_alpha;
static DWORD s_t_last;
static uint32_t s_mode_prev[CL_SLOTS];

int ctl_visible(void)
{
    cl_sample_t smp;
    DWORD now = GetTickCount();
    int slot, ctx = CL_CTX_COCKPIT, k;
    float dt;
    if (!g_cfg.ctrl_light_overlay) {
        if (s_st_init) {
            cl_reset(&s_st);
            s_disp = -1;
            s_alpha = 0.0f;
        }
        return 0;
    }
    if (!s_st_init) {
        cl_reset(&s_st);
        s_st_init = 1;
        HLOG_I("CTRLLIGHT: an (Lampen aus dem LED-Stand des Spiels, Test %d)", g_cfg.ctrl_light_test);
    }
    memset(&smp, 0, sizeof smp);
    smp.ctx_ok = ctl_ctx(&ctx);
    ctl_read(&smp);
    if (g_cfg.ctrl_light_test) { /* Modus-Wechsel der Tabellen-Lampen (Spielzustand, keine Eingaben) */
        for (k = 0; k < CL_SLOTS; k++) {
            const cl_lamp_t *l = cl_lamp_find(k, g_sba_loc ? CL_GAME_LOC : CL_GAME_SB);
            if (l && smp.mode[k] != s_mode_prev[k])
                HLOG_I("CTRLLIGHT: Lampe %d (%s) Modus %u -> %u, Helligkeit %d, Spieler steuert %d (f=%u)", k, l->ev_key,
                       s_mode_prev[k], smp.mode[k], smp.lvl_ok ? smp.lvl[k] : -1, smp.ctx_ok, g_present_no);
            s_mode_prev[k] = smp.mode[k];
        }
    }
    ctl_test_probe(&smp, (uint32_t)now);
    slot = cl_step(&s_st, &smp, (uint32_t)now, g_sba_loc ? CL_GAME_LOC : CL_GAME_SB);
    dt = s_t_last ? (float)(now - s_t_last) / 1000.0f : 0.0f;
    s_t_last = now;
    if (dt > 0.1f) dt = 0.1f;
    if (!smp.ctx_ok) { /* Menue/Pause/Karte: sofort weg */
        if (s_disp >= 0) HLOG_I("CTRLLIGHT: aus (Spieler steuert nicht, f=%u)", g_present_no);
        s_alpha = 0.0f;
        s_disp = -1;
        return 0;
    }
    s_ctx = ctx;
    if (slot >= 0) {
        if (slot != s_disp) {
            const cl_lamp_t *l = cl_lamp_find(slot, g_sba_loc ? CL_GAME_LOC : CL_GAME_SB);
            HLOG_I("CTRLLIGHT: Meldung %s (Lampe %d, Prio %d, Geraet %d, f=%u)", l ? l->ev_key : "?", slot,
                   l ? l->prio : -1, (int)s_dev, g_present_no);
            if (s_disp >= 0) s_alpha = 0.6f; /* Wechsel: kurz neu einblenden statt hart */
        }
        s_disp = slot;
        s_alpha += dt / 0.15f;
        if (s_alpha > 1.0f) s_alpha = 1.0f;
    } else if (s_disp >= 0) {
        s_alpha -= dt / 0.25f;
        if (s_alpha <= 0.0f) {
            HLOG_I("CTRLLIGHT: aus (Lampe aus, f=%u)", g_present_no);
            s_alpha = 0.0f;
            s_disp = -1;
        }
    }
    return s_disp >= 0 && s_alpha > 0.0f;
}

/* ------------------------------------------------------------------ Zeichnung */
typedef struct ctl_card {
    uint32_t sig;
    float f;
    unsigned w, h;
    int lx, ly, ls;                 /* Lampe */
    int cx, cy, cw, ch;             /* Tastenkappe */
    unsigned char *cov, *glow;      /* Abdeckung: [0] Ereignis, [1] Pfeil, [2] Taste; Leuchtsaum Ereignis */
    unsigned covcap;
    unsigned *pm, pmcap;
    int lvl_q, aq;                  /* zusammengesetzt mit Helligkeit/Deckung */
    int tone;
    ovs_tex_t tx;
    sb_ovl_save_t save;
    int saved;
} ctl_card;

static ctl_card s_cd;
static ovs_canvas_t s_cv;
static ovs_font_t s_fn[2];

static uint32_t ctl_hash_w(uint32_t h, const wchar_t *s)
{
    for (; s && *s; s++) h = (h ^ (uint32_t)*s) * 16777619u;
    return h;
}

/* Tastenname fuer Tasten ohne eingebauten Kurznamen (Tastatursprache des Systems). */
static int ctl_vkname(int vk, wchar_t *o, int cap)
{
    LONG ext = (vk == VK_PRIOR || vk == VK_NEXT || vk == VK_HOME || vk == VK_END || vk == VK_INSERT ||
                vk == VK_DELETE) ? (1L << 24) : 0;
    UINT sc = MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC);
    if (!sc || GetKeyNameTextW((LONG)(sc << 16) | ext, o, cap) <= 0) return 0;
    return (int)wcslen(o);
}

static unsigned ctl_tone_rgb(int tone)
{
    return tone == CL_TONE_ALERT ? CL_RGB(255, 90, 60) : tone == CL_TONE_WARN ? CL_RGB(255, 181, 46) : CL_RGB(124, 240, 160);
}

static void ctl_box(unsigned *bx, unsigned *by, unsigned *bw, unsigned *bh)
{
    if (g_sba_loc) ovs_loc_box(bx, by, bw, bh);
    else ovs_fit_box(640.0f / 480.0f, g_bb_w, g_bb_h, bx, by, bw, bh);
}

/* Texte der Meldung: Ereignis, Taste (bzw. Name der Controller-Taste) und ob sie belegt ist. */
static void ctl_texts(const cl_lamp_t *l, int dev, wchar_t *ev, int evcap, wchar_t *key, int keycap, int *bound)
{
    if (sb_lang_w(l->ev_key, ev, evcap) != 0) ev[0] = 0;
    *bound = 1;
    if (dev == CL_DEV_SBC) { /* die Taste leuchtet selbst: ihr Name */
        if (sb_lang_w(l->bt_key, key, keycap) != 0) key[0] = 0;
        return;
    }
    key[0] = 0;
    if (s_have_prof) {
        AcquireSRWLockShared(&s_plock);
        *bound = cl_bind_text(&s_prof.btn[l->bi], dev, key, keycap, ctl_vkname);
        ReleaseSRWLockShared(&s_plock);
    } else {
        *bound = 0;
    }
    if (!*bound && sb_lang_w("ovl.cl_unbound", key, keycap) != 0) wcscpy_s(key, keycap, L"\x2013");
}

/* Grundbild: GDI-Text in Kanaele (Ereignis rot, Pfeil gruen, Taste blau), Masse der Formen. 1 = ok. */
static int ctl_render(ctl_card *c, const cl_lamp_t *l, int dev, float f, unsigned maxw)
{
    wchar_t ev[48], key[48];
    const wchar_t *arrow = L"\x25B8";
    int bound, pad = ovs_px(f, CU_PAD), ls = ovs_px(f, CU_LAMP), gap = ovs_px(f, CU_GAP), h = ovs_px(f, CU_H);
    int ch = ovs_px(f, CU_CAP_H), cpad = ovs_px(f, CU_CAP_PAD), bd = ovs_px(f, 1.0f), x, evw, aw, kw, w;
    int ecut = 0, kcut = 0;
    HFONT fe, fk, fold;
    HDC dc;
    SIZE se, sa, sk;
    RECT r;
    uint32_t sig;
    unsigned i, n;
    ctl_texts(l, dev, ev, 48, key, 48, &bound);
    sig = ctl_hash_w(ctl_hash_w(2166136261u, ev), key);
    sig = ((sig ^ (uint32_t)l->slot) * 16777619u ^ (uint32_t)dev ^ (uint32_t)(bound << 8) ^ maxw) | 1u;
    if (c->pm && c->sig == sig && c->f == f) return 1;
    dc = ovs_canvas_dc(&s_cv);
    if (!dc) return 0;
    fe = ovs_font_get(&s_fn[0], OVS_FACE_COND, FW_BOLD, ovs_px(f, CU_EV));
    fk = ovs_font_get(&s_fn[1], OVS_FACE_COND, FW_SEMIBOLD, ovs_px(f, CU_KEY));
    if (!fe || !fk) return 0;
    fold = (HFONT)SelectObject(dc, fe);
    { /* Breite so messen, wie gezeichnet wird (DrawText), nicht per GetTextExtentPoint32 */
        RECT rc = { 0, 0, 4096, 256 };
        se.cx = DrawTextW(dc, ev, -1, &rc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX) > 0 ? rc.right : 0;
    }
    SelectObject(dc, fk);
    if (!GetTextExtentPoint32W(dc, arrow, 1, &sa)) sa.cx = gap;
    {
        RECT rc = { 0, 0, 4096, 256 };
        sk.cx = DrawTextW(dc, key, -1, &rc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX) > 0 ? rc.right : 0;
    }
    /* etwas Luft: DrawText misst mit Ueberhang knapper als GetTextExtentPoint32 (sonst Auslassung ohne Not) */
    evw = se.cx + ovs_px(f, 3.0f);
    aw = sa.cx;
    kw = sk.cx + 2 * cpad + ovs_px(f, 2.0f);
    w = pad + ls + gap + evw + gap + aw + gap + kw + pad;
    if ((unsigned)w > maxw) { /* zu breit: erst die Tastenkappe kuerzen (Auslassung), dann das Ereignis */
        int over = w - (int)maxw, kmin = 2 * cpad + ovs_px(f, 14.0f);
        int cut = kw - kmin < over ? kw - kmin : over;
        if (cut > 0) {
            kw -= cut;
            over -= cut;
            kcut = 1;
        }
        if (over > 0) {
            evw -= over;
            ecut = 1;
        }
        if (evw < ovs_px(f, 20.0f)) {
            SelectObject(dc, fold);
            return 0;
        }
        w = pad + ls + gap + evw + gap + aw + gap + kw + pad;
    }
    if (w < 32 || h < 12 || !ovs_canvas_size(&s_cv, (unsigned)w, (unsigned)h)) {
        SelectObject(dc, fold);
        return 0;
    }
    memset(s_cv.bits, 0, (size_t)w * (size_t)h * 4u);
    SetBkMode(dc, TRANSPARENT);
    x = pad + ls + gap;
    SelectObject(dc, fe);
    SetTextColor(dc, RGB(255, 0, 0));
    r.left = x; r.top = 0; r.right = x + evw; r.bottom = h;
    DrawTextW(dc, ev, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | (ecut ? DT_END_ELLIPSIS : 0));
    x += evw + gap;
    SelectObject(dc, fk);
    SetTextColor(dc, RGB(0, 255, 0));
    r.left = x; r.right = x + aw;
    DrawTextW(dc, arrow, 1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    x += aw + gap;
    c->cx = x;
    c->cw = kw;
    c->ch = ch < h - 2 * bd ? ch : h - 2 * bd;
    c->cy = (h - c->ch) / 2;
    SetTextColor(dc, RGB(0, 0, 255));
    r.left = x + cpad; r.right = x + kw - cpad;
    DrawTextW(dc, key, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | (kcut ? DT_END_ELLIPSIS : 0));
    GdiFlush();
    SelectObject(dc, fold);
    n = (unsigned)w * (unsigned)h;
    if (c->covcap < n) {
        unsigned char *nc = (unsigned char *)realloc(c->cov, (size_t)n * 4u);
        if (!nc) return 0;
        c->cov = nc;
        c->covcap = n;
    }
    c->glow = c->cov + 3u * n;
    for (i = 0; i < n; i++) {
        unsigned p = s_cv.bits[i];
        c->cov[i] = (unsigned char)((p >> 16) & 255u);
        c->cov[n + i] = (unsigned char)((p >> 8) & 255u);
        c->cov[2u * n + i] = (unsigned char)(p & 255u);
    }
    { /* Leuchtsaum der Schrift: groesste Abdeckung im 1-Pixel-Umkreis (Phosphor-Eindruck) */
        int yy, xx;
        for (yy = 0; yy < h; yy++) {
            for (xx = 0; xx < w; xx++) {
                int m = 0, dy, dx;
                for (dy = -1; dy <= 1; dy++) {
                    for (dx = -1; dx <= 1; dx++) {
                        int sx = xx + dx, sy = yy + dy;
                        if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
                        if (c->cov[sy * w + sx] > m) m = c->cov[sy * w + sx];
                    }
                }
                c->glow[yy * w + xx] = (unsigned char)m;
            }
        }
    }
    c->w = (unsigned)w;
    c->h = (unsigned)h;
    c->lx = pad;
    c->ls = ls;
    c->ly = (h - ls) / 2;
    c->f = f;
    c->sig = sig;
    c->tone = l->tone;
    c->lvl_q = -1;
    c->aq = -1;
    return 1;
}

static void ctl_mix(float *r, float *g, float *b, float *a, unsigned rgb, float cov)
{
    float sr = (float)((rgb >> 16) & 255u), sg = (float)((rgb >> 8) & 255u), sb = (float)(rgb & 255u);
    *r = sr * cov + *r * (1.0f - cov);
    *g = sg * cov + *g * (1.0f - cov);
    *b = sb * cov + *b * (1.0f - cov);
    *a = cov + *a * (1.0f - cov);
}

/* Zusammensetzen mit Lampen-Helligkeit (0..15) und Deckung (0..32): vormultipliziertes BGRA. 1 = ok. */
static int ctl_compose(ctl_card *c, int lvl, int aq)
{
    unsigned x, y, i, n = c->w * c->h;
    const unsigned tone = ctl_tone_rgb(c->tone);
    const float lit = 0.22f + 0.78f * (float)lvl / 15.0f, fa = (float)aq / 32.0f;
    const int bd = c->f >= 2.0f ? 2 : 1;
    if (c->lvl_q == lvl && c->aq == aq) return 1;
    if (!ovs_buf(&c->pm, &c->pmcap, n)) return 0;
    for (y = 0, i = 0; y < c->h; y++) {
        for (x = 0; x < c->w; x++, i++) {
            float r = 9.0f, g = 13.0f, b = 11.0f, a = 0.88f; /* Glasfeld, leicht gruenstichig */
            int edge = (int)x < bd || (int)y < bd || x >= c->w - (unsigned)bd || y >= c->h - (unsigned)bd;
            int lx = (int)x - c->lx, ly = (int)y - c->ly, kx = (int)x - c->cx, ky = (int)y - c->cy;
            if (edge) { /* Metallrand: oben heller, unten dunkler */
                unsigned m = (int)y < bd ? CL_RGB(110, 117, 108) : y >= c->h - (unsigned)bd ? CL_RGB(46, 50, 46) : CL_RGB(80, 86, 79);
                r = (float)((m >> 16) & 255u); g = (float)((m >> 8) & 255u); b = (float)(m & 255u); a = 0.96f;
            }
            if (lx >= 0 && ly >= 0 && lx < c->ls && ly < c->ls) { /* Leuchttaster mit abgerundeten Ecken */
                int cr = c->ls / 5, ex = lx < cr ? cr - lx : lx >= c->ls - cr ? lx - (c->ls - 1 - cr) : 0;
                int ey = ly < cr ? cr - ly : ly >= c->ls - cr ? ly - (c->ls - 1 - cr) : 0;
                if (ex * ex + ey * ey <= cr * cr) {
                    int rim = lx == 0 || ly == 0 || lx == c->ls - 1 || ly == c->ls - 1;
                    float k = rim ? lit * 0.55f : lit;
                    float hl = (ly < c->ls / 3 && !rim) ? 0.18f * lit : 0.0f; /* Glanz oben */
                    r = ((float)((tone >> 16) & 255u) * k) + 255.0f * hl;
                    g = ((float)((tone >> 8) & 255u) * k) + 255.0f * hl;
                    b = ((float)(tone & 255u) * k) + 255.0f * hl;
                    if (r > 255.0f) r = 255.0f;
                    if (g > 255.0f) g = 255.0f;
                    if (b > 255.0f) b = 255.0f;
                    a = 1.0f;
                }
            }
            if (kx >= 0 && ky >= 0 && kx < c->cw && ky < c->ch) { /* Tastenkappe */
                int rim = kx == 0 || ky == 0 || kx == c->cw - 1 || ky == c->ch - 1;
                int corner = (kx == 0 || kx == c->cw - 1) && (ky == 0 || ky == c->ch - 1);
                if (!corner) {
                    unsigned m = rim ? CL_RGB(154, 161, 150) : CL_RGB(27, 31, 28);
                    r = (float)((m >> 16) & 255u); g = (float)((m >> 8) & 255u); b = (float)(m & 255u);
                    a = rim ? 0.95f : 0.92f;
                }
            }
            { /* Leuchtsaum, Ereignis, Pfeil, Taste */
                float gl = (float)c->glow[i] / 255.0f * 0.30f;
                if (gl > 0.0f) ctl_mix(&r, &g, &b, &a, tone, gl);
                if (c->cov[i]) ctl_mix(&r, &g, &b, &a, tone, (float)c->cov[i] / 255.0f);
                if (c->cov[n + i]) ctl_mix(&r, &g, &b, &a, CL_RGB(124, 132, 120), (float)c->cov[n + i] / 255.0f);
                if (c->cov[2u * n + i]) ctl_mix(&r, &g, &b, &a, CL_RGB(236, 239, 232), (float)c->cov[2u * n + i] / 255.0f);
            }
            a *= fa;
            c->pm[i] = ((unsigned)(a * 255.0f + 0.5f) << 24) | ((unsigned)(r * a + 0.5f) << 16) |
                       ((unsigned)(g * a + 0.5f) << 8) | (unsigned)(b * a + 0.5f);
        }
    }
    if (!ovs_tex_ensure(&c->tx, c->w, c->h) || !ovs_tex_write(&c->tx, c->pm)) return 0;
    c->lvl_q = lvl;
    c->aq = aq;
    return 1;
}

void ctl_draw(ID3D11RenderTargetView *rtv, int save)
{
    unsigned bx, by, bw, bh;
    const cl_lamp_t *l;
    cl_rect box, o;
    float f, fmax;
    int dev, aq, lvl, maxw;
    s_cd.saved = 0;
    if (!rtv || !g_dev || !g_ctx || !g_bb_w || !g_bb_h || s_disp < 0) return;
    l = cl_lamp_find(s_disp, g_sba_loc ? CL_GAME_LOC : CL_GAME_SB);
    if (!l) return;
    ctl_box(&bx, &by, &bw, &bh);
    if (bw < 64u || bh < 48u) return;
    box.x = (int)bx; box.y = (int)by; box.w = (int)bw; box.h = (int)bh;
    f = ovs_scale_ui(bh);
    fmax = CL_H_MAX * (float)bh / (CU_H + 0.5f); /* kleine Fenster: Hoehe bleibt unter dem Untermonitor-Bild */
    if (f > fmax) f = fmax;
    dev = g_cfg.ctrl_light_test_dev > 0 ? g_cfg.ctrl_light_test_dev - 1 : (int)s_dev;
    maxw = cl_max_w(&box);
    if (maxw < 32 || !ctl_render(&s_cd, l, dev, f, (unsigned)maxw)) return;
    lvl = cl_level(&s_st, s_disp);
    aq = (int)(s_alpha * 32.0f + 0.5f);
    if (aq <= 0 || !ctl_compose(&s_cd, lvl, aq)) return;
    if (!cl_place(&box, (int)g_bb_w, (int)g_bb_h, (int)s_cd.w, (int)s_cd.h, &o)) return;
    ovs_layout_claim(OVS_SLOT_CTRLLIGHT, (unsigned)o.x, (unsigned)o.y, (unsigned)o.w, (unsigned)o.h);
    if (g_cfg.ctrl_light_test) { /* TEST: Lage gegen Kernbereiche und Anmeldungen, je neue Meldung/Lage ein Bild */
        static int lg[7], shots;
        int cur[7] = { o.x, o.y, o.w, o.h, s_disp, dev, s_ctx };
        if (memcmp(cur, lg, sizeof cur) != 0 && aq >= 32) {
            cl_rect z[8];
            int nz = cl_zones(&box, s_ctx, g_sba_loc ? CL_GAME_LOC : CL_GAME_SB, z, 8), i;
            long hit = 0;
            for (i = 0; i < nz; i++) hit += cl_overlap(&o, &z[i]);
            memcpy(lg, cur, sizeof cur);
            HLOG_I("CTRLLIGHT: Lage %d,%d %dx%d im Bild %ux%u, Spielbild %u,%u %ux%u, %s, Ansicht %s, Lampe %d (%s), "
                   "Geraet %d, Kernbereiche %s, Anmeldungen %s", o.x, o.y, o.w, o.h, g_bb_w, g_bb_h, bx, by, bw, bh,
                   g_sba_loc ? "LoC" : "SB", s_ctx == CL_CTX_VIEW ? "ohne Cockpit" : "Cockpit", s_disp, l->ev_key, dev,
                   hit ? "UEBERSCHNEIDUNG" : "frei",
                   ovs_layout_hits(OVS_SLOT_CTRLLIGHT, (unsigned)o.x, (unsigned)o.y, (unsigned)o.w, (unsigned)o.h)
                       ? "UEBERSCHNEIDUNG" : "frei");
            if (shots < 16) {
                shots++;
                InterlockedExchange(&s_shot_req, 1);
            }
        }
    }
    if (save) {
        sb_ovl_save_take(&s_cd.save, rtv, (unsigned)o.x, (unsigned)o.y, s_cd.w, s_cd.h);
        s_cd.saved = 1;
    }
    sb_ovl_quad(rtv, s_cd.tx.srv, (unsigned)o.x, (unsigned)o.y, s_cd.w, s_cd.h);
}

void ctl_restore(void)
{
    if (!s_cd.saved) return;
    sb_ctx_enter();
    if (s_cd.save.saved) sb_ovl_save_put(&s_cd.save);
    sb_ctx_leave();
    s_cd.saved = 0;
}

int ctl_shot_due(char *name, unsigned cap)
{
    if (!s_shot_req || !name || cap < 16u) return 0;
    InterlockedExchange(&s_shot_req, 0);
    _snprintf_s(name, cap, _TRUNCATE, "w789_ctrllight_%02ld", InterlockedIncrement(&s_shot_n));
    return 1;
}
