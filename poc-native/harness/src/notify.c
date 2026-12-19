/* notify.c - W787 NOTIFY (GitHub #226): Anbindung und Zeichnung des Benachrichtigungssystems (Beschreibung in notify.h,
 * Kern in notify_core.h). Je sichtbare Meldung eine kleine Textur im Overlay-Stil des Spielers (wie der bisherige
 * Hinweis W278: Titel fett, Text darunter), links ein Streifen in der Farbe der Prioritaet; ein Quad je Meldung nach
 * Clip/Video/F11-Bild und allen anderen Overlays, vor ESC-Menue und F2/F3 (die sich vorab anmelden). Bereich gesichert.
 * Keine Eingriffe ins Spiel, keine Eingaben, keine Texte im Log. */
#include "render_int.h"
#include "sb_overlay.h"
#include "overlay_style.h"
#include "overlay_authentic.h"
#include "sb_photo.h"
#include "sb_state.h"
#include "sb_lang.h"
#include "loc_net.h"
#include "loc_lshook.h" /* W887: Lockstep-Mission */
#include "notify.h"
#include "hlog.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static SRWLOCK s_lock = SRWLOCK_INIT;
static nf_state s_q;
static int s_q_init;

static int nf_cfg_level(void)
{
    int l = g_cfg.notify_level;
    return l < NF_LEVEL_OFF ? NF_LEVEL_OFF : l >= NF_LEVEL_N ? NF_LEVEL_ALL : l;
}

void notify_post(int prio, const char *key, const wchar_t *title, const wchar_t *text, unsigned ttl_ms, unsigned flags)
{
    int r, n;
    uint32_t k = key && key[0] ? nf_hash(key) : 0;
    AcquireSRWLockExclusive(&s_lock);
    if (!s_q_init) {
        nf_reset(&s_q);
        s_q_init = 1;
    }
    r = nf_post(&s_q, GetTickCount(), nf_cfg_level(), k, prio, title, text, ttl_ms, flags);
    n = s_q.n;
    ReleaseSRWLockExclusive(&s_lock);
    if (r == NF_R_NEW || r == NF_R_DROP || r == NF_R_REPEAT) /* nur Schluessel/Stufe, nie Texte (Namen) */
        HLOG_I("NOTIFY: %s %s Stufe %d ttl %u Flags 0x%X (Einstellung %d, Warteschlange %d, f=%u)",
               r == NF_R_NEW ? "neu" : r == NF_R_DROP ? "verworfen (Einstellung)" : "Wiederholung unterdrueckt",
               key && key[0] ? key : "(Text)", prio, ttl_ms, flags, nf_cfg_level(), n, g_present_no);
}

void notify_clear(const char *key)
{
    if (!key || !key[0]) return;
    AcquireSRWLockExclusive(&s_lock);
    if (s_q_init) nf_clear(&s_q, GetTickCount(), nf_hash(key));
    ReleaseSRWLockExclusive(&s_lock);
}

/* ------------------------------------------------------------------ Ansicht */
static int s_ctx_replay; /* SB: Titel-Demo/Wiedergabe (Schriftzug REPLAY) */

/* Ansicht aus dem Spielzustand (nur lesen, hoechstens 4x/s): LoC Match = Cockpit, sonst Menue/Lobby; SB Mission bzw.
 * Wiedergabe = Cockpit, mit tatsaechlich ausgeblendetem Cockpit (Vollbild-Flag u16 [0x3516DC] = 1: Option
 * cockpit_hide oder Spieler-Kniff IGNITION+START) bzw. Monitoransicht in der Live-Mission = Spielbild ohne Cockpit. */
static int nf_ctx_now(void)
{
    static DWORD t;
    static int ctx;
    DWORD now = GetTickCount();
    if (t && now - t < 250u) return ctx;
    t = now | 1u;
    s_ctx_replay = 0;
    if (g_sba_loc) {
        ctx = (loc_net_match_live() || loc_ls_in_mission()) ? NF_CTX_COCKPIT : NF_CTX_MENU;
    } else if (!sb_state_mission_or_demo()) {
        ctx = NF_CTX_MENU;
    } else {
        int live = sb_in_mission(), full = 0;
        __try {
            full = (*(volatile const unsigned short *)(uintptr_t)SBA(0x3516DCu) & 0xFFFFu) == 1u;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            full = 0;
        }
        s_ctx_replay = !live;
        ctx = live && (full || g_cfg.monitor_view > 0) ? NF_CTX_VIEW : NF_CTX_COCKPIT;
    }
    return ctx;
}

static void nf_box(unsigned *bx, unsigned *by, unsigned *bw, unsigned *bh)
{
    if (g_sba_loc) ovs_loc_box(bx, by, bw, bh);
    else ovs_fit_box(640.0f / 480.0f, g_bb_w, g_bb_h, bx, by, bw, bh);
}

/* ------------------------------------------------------------------ TEST (notify_test) */
static volatile LONG s_shot_req, s_shot_n;

static int nf_ctx_now(void);

/* notify_test >= 2: feste Probemeldungen ohne Spielbezug (Bildbeleg Lage/Stapeln/Entprellen/Ersetzen/Aufloesen); die
 * Folge beginnt neu, sobald die Ansicht wechselt (Menue -> Cockpit -> ...) und 120 Bilder lang gleich bleibt */
static void nf_test_drive(unsigned f)
{
    static unsigned f0, stage, fctx;
    static int ctx = -1, cand = -1;
    int c;
    if (g_cfg.notify_test < 2) return;
    c = nf_ctx_now();
    if (c != cand) {
        cand = c;
        fctx = f;
    }
    if (cand != ctx && f - fctx >= 120u) {
        ctx = cand;
        f0 = f ? f : 1u;
        stage = 0;
        HLOG_I("NOTIFY: TEST Probefolge neu (Ansicht %s, f=%u)", nf_ctx_name(ctx), f);
    }
    if (!f0 || f < f0 + 240u) return;
    switch (stage) {
    case 0:
        notify_post(NF_INFO, "test.info", L"Screenshot saved", L"Sample_0001.png  \x00B7  1920\x00D7" L"1080", 60000u, NF_F_COUNT);
        stage++;
        break;
    case 1:
        if (f < f0 + 300u) return;
        notify_post(NF_WARN, "test.warn", L"Pilot-Alpha: high ping (320 ms)", NULL, 60000u, 0);
        stage++;
        break;
    case 2:
        if (f < f0 + 360u) return;
        notify_post(NF_PROBLEM, "test.conn", L"Guest-Bravo: connection lost \x2013 waiting (42 s)", NULL, 0,
                    NF_F_STICKY | NF_F_ESSENTIAL);
        stage++;
        break;
    case 3: /* Entprellen: dieselbe Meldung 20x (bleibt eine Zeile), Zaehler fuer Nutzer-Aktion */
        if (f < f0 + 600u) return;
        {
            int k;
            for (k = 0; k < 20; k++) notify_post(NF_WARN, "test.warn", L"Pilot-Alpha: high ping (320 ms)", NULL, 60000u, 0);
        }
        notify_post(NF_INFO, "test.info", L"Screenshot saved", L"Sample_0001.png  \x00B7  1920\x00D7" L"1080", 60000u, NF_F_COUNT);
        stage++;
        break;
    case 4:
        if (f < f0 + 640u) return;
        notify_post(NF_INFO, "test.info", L"Screenshot saved", L"Sample_0001.png  \x00B7  1920\x00D7" L"1080", 60000u, NF_F_COUNT);
        HLOG_I("NOTIFY: TEST Entprellen/Zaehler gesendet (20x Warnung, 2x Info, f=%u)", f);
        stage++;
        break;
    case 5: /* Ersetzen per Schluessel: Verbindung zurueck (gruen) */
        if (f < f0 + 900u) return;
        notify_post(NF_INFO, "test.conn", L"Guest-Bravo is back", NULL, 60000u, NF_F_GOOD | NF_F_ESSENTIAL);
        stage++;
        break;
    case 6: /* Aufloesung */
        if (f < f0 + 1200u) return;
        notify_clear("test.warn");
        notify_clear("test.info");
        notify_clear("test.conn");
        HLOG_I("NOTIFY: TEST aufgeloest (f=%u)", f);
        stage++;
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ Zeichnung */
typedef struct nf_card {
    uint32_t key, sig, ser;
    float f;
    unsigned w, h, maxw;
    unsigned *pm, pmcap;  /* Grundbild (vormultipliziert, volle Deckung) */
    unsigned *ab, abcap;  /* mit Deckung */
    int aq;               /* hochgeladene Deckungsstufe (0..32), -1 = neu */
    ovs_tex_t tx;
    sb_ovl_save_t save;
    int used;
} nf_card;

static nf_card s_card[NF_VIEW_MAX];
static ovs_canvas_t s_cv;
static ovs_font_t s_fn[2];
static nf_view s_v[NF_VIEW_MAX];
static int s_nv;
static int s_saved[NF_VIEW_MAX], s_nsaved;
static int s_prev_cand = -1, s_prev_ctx = -1;

static COLORREF nf_rgb(unsigned rgb)
{
    return RGB((rgb >> 16) & 255u, (rgb >> 8) & 255u, rgb & 255u);
}

/* Farbe von Streifen und Titel: gute Nachricht gruen, Problem rot (Farbe der REC-Marke des Stils), Warnung gelb, Info im
 * Akzent des Stils (Streifen) mit hellem Titel - in jedem Stil klar unterscheidbar */
static COLORREF nf_tone(const nf_view *v)
{
    if (v->flags & NF_F_GOOD) return nf_rgb(OVS_RGB_OK);
    if (v->prio >= NF_PROBLEM) return OVS_C_REC;
    if (v->prio == NF_WARN) return nf_rgb(OVS_RGB_MID);
    return OVS_C_ACCENT;
}

static COLORREF nf_title_col(const nf_view *v)
{
    return (v->flags & NF_F_GOOD) || v->prio > NF_INFO ? nf_tone(v) : OVS_C_TXT;
}

static uint32_t nf_sig(const nf_view *v)
{
    uint32_t h = nf_hash_w(v->t1, v->t2);
    h = (h ^ (uint32_t)v->count) * 16777619u;
    h = (h ^ (uint32_t)v->prio) * 16777619u;
    return ((h ^ v->flags) * 16777619u) | 1u;
}

/* Karte bei Faktor f rendern (Titel fett, Text darunter, links Streifen in der Farbe der Prioritaet). 1 = ok. */
static int nf_render(nf_card *c, const nf_view *v, float f, unsigned maxw)
{
    HFONT f1, f2, fold;
    SIZE s1, s2;
    RECT r;
    HDC dc;
    wchar_t t1[NF_T1 + 16];
    int p1 = ovs_px(f, 10.0f), p2 = ovs_px(f, 7.5f), pad = ovs_px(f, 5.0f), gap = ovs_px(f, 2.0f), bd = ovs_px(f, 1.0f);
    int st = ovs_px(f, 3.0f), tx, n1, n2 = v->t2 ? (int)wcslen(v->t2) : 0, h1 = -1, h2 = -1;
    UINT fl1 = DT_SINGLELINE | DT_END_ELLIPSIS, fl2 = DT_SINGLELINE | DT_END_ELLIPSIS;
    unsigned w, h, i, x, y;
    const COLORREF tone = nf_tone(v), ttl = nf_title_col(v), ctxt = OVS_C_TXT;
    const int au = OVS_TH->authentic;
    uint32_t sig = nf_sig(v);
    if (c->pm && c->sig == sig && c->f == f && c->ser == ovs_theme_serial() && c->maxw == maxw) return 1;
    wcsncpy_s(t1, NF_T1 + 16, v->t1 ? v->t1 : L"", _TRUNCATE);
    if (v->count > 1) {
        wchar_t cn[16];
        _snwprintf_s(cn, 16, _TRUNCATE, L"  \x00D7%d", v->count);
        wcsncat_s(t1, NF_T1 + 16, cn, _TRUNCATE);
    }
    n1 = (int)wcslen(t1);
    dc = ovs_canvas_dc(&s_cv);
    if (!dc) return 0;
    f1 = ovs_font_get(&s_fn[0], OVS_FACE_MENU, FW_BOLD, p1);
    f2 = ovs_font_get(&s_fn[1], OVS_FACE_MENU, FW_NORMAL, p2);
    if (!f1 || !f2) return 0;
    tx = st + pad;
    fold = (HFONT)SelectObject(dc, f1);
    if (!GetTextExtentPoint32W(dc, t1, n1, &s1)) { s1.cx = p1 * n1 / 2; s1.cy = p1; }
    SelectObject(dc, f2);
    if (!n2 || !GetTextExtentPoint32W(dc, v->t2, n2, &s2)) { s2.cx = 0; s2.cy = n2 ? p2 : 0; }
    { /* passt eine Zeile nicht in maxw (z. B. schmaler Cockpit-Rahmen): umbrechen, hoechstens 2 Zeilen je Teil */
        int tw = (int)maxw - tx - pad - bd, w1 = s1.cx, w2 = s2.cx;
        if (tw < 8) tw = 8;
        if (s1.cx > tw) {
            RECT rc = { 0, 0, tw, 0 };
            SelectObject(dc, f1);
            DrawTextW(dc, t1, n1, &rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            w1 = rc.right;
            h1 = rc.bottom < 2 * s1.cy ? rc.bottom : 2 * s1.cy;
            fl1 = DT_WORDBREAK;
        }
        if (n2 && s2.cx > tw) {
            RECT rc = { 0, 0, tw, 0 };
            SelectObject(dc, f2);
            DrawTextW(dc, v->t2, n2, &rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            w2 = rc.right;
            h2 = rc.bottom < 2 * s2.cy ? rc.bottom : 2 * s2.cy;
            fl2 = DT_WORDBREAK;
        }
        if (h1 < 0) h1 = s1.cy;
        if (h2 < 0) h2 = n2 ? s2.cy : 0;
        w = (unsigned)((w1 > w2 ? w1 : w2) + tx + pad + bd);
    }
    if (w > maxw) w = maxw;
    h = (unsigned)(h1 + (n2 ? gap + h2 : 0) + 2 * pad);
    if (w < 16u || h < 8u || !ovs_canvas_size(&s_cv, w, h)) {
        SelectObject(dc, fold);
        return 0;
    }
    memset(s_cv.bits, 0, (size_t)w * h * 4u);
    SetBkMode(dc, TRANSPARENT);
    /* Abdeckung: Titel im Rotkanal, Zeile 2 im Gruenkanal (Graustufen-AA) */
    SelectObject(dc, f1);
    SetTextColor(dc, RGB(255, 0, 0));
    r.left = tx; r.top = pad; r.right = (LONG)w - pad - bd; r.bottom = pad + h1;
    DrawTextW(dc, t1, n1, &r, DT_LEFT | DT_NOPREFIX | fl1);
    if (n2) {
        SelectObject(dc, f2);
        SetTextColor(dc, RGB(0, 255, 0));
        r.top = pad + h1 + gap; r.bottom = r.top + h2;
        DrawTextW(dc, v->t2, n2, &r, DT_LEFT | DT_NOPREFIX | fl2);
    }
    GdiFlush();
    SelectObject(dc, fold);
    if (!ovs_buf(&c->pm, &c->pmcap, w * h)) return 0;
    for (y = 0, i = 0; y < h; y++) {
        for (x = 0; x < w; x++, i++) {
            float c1 = (float)((s_cv.bits[i] >> 16) & 255u) / 255.0f, c2 = (float)((s_cv.bits[i] >> 8) & 255u) / 255.0f;
            float a = OVS_ALPHA, rr, gg, bb;
            int edge = x >= w - (unsigned)bd || y < (unsigned)bd || y >= h - (unsigned)bd;
            COLORREF bg = OVS_C_BG;
            if (au) {
                unsigned b = ovs_au_bg_rgb((int)x, (int)y, (int)w, (int)h, f * (540.0f / 480.0f));
                bg = RGB((b >> 16) & 255u, (b >> 8) & 255u, b & 255u);
            }
            rr = GetRValue(bg) * a; gg = GetGValue(bg) * a; bb = GetBValue(bg) * a;
            if (edge) {
                COLORREF e = OVS_C_LINE;
                rr = GetRValue(e) * a; gg = GetGValue(e) * a; bb = GetBValue(e) * a;
            }
            if (x < (unsigned)st) { /* Streifen der Prioritaet */
                rr = GetRValue(tone); gg = GetGValue(tone); bb = GetBValue(tone); a = 1.0f;
            }
            rr = GetRValue(ttl) * c1 + rr * (1.0f - c1); gg = GetGValue(ttl) * c1 + gg * (1.0f - c1);
            bb = GetBValue(ttl) * c1 + bb * (1.0f - c1); a = c1 + a * (1.0f - c1);
            rr = GetRValue(ctxt) * c2 + rr * (1.0f - c2); gg = GetGValue(ctxt) * c2 + gg * (1.0f - c2);
            bb = GetBValue(ctxt) * c2 + bb * (1.0f - c2); a = c2 + a * (1.0f - c2);
            c->pm[i] = ((unsigned)(a * 255.0f + 0.5f) << 24) | ((unsigned)(rr + 0.5f) << 16) |
                       ((unsigned)(gg + 0.5f) << 8) | (unsigned)(bb + 0.5f);
        }
    }
    c->w = w;
    c->h = h;
    c->f = f;
    c->sig = sig;
    c->maxw = maxw;
    c->ser = ovs_theme_serial();
    c->aq = -1;
    return 1;
}

/* Deckung anwenden und hochladen (nur bei neuer Stufe). 1 = ok. */
static int nf_upload(nf_card *c, int aq)
{
    int r = ovs_tex_ensure(&c->tx, c->w, c->h);
    unsigned i, n = c->w * c->h;
    if (!r) return 0;
    if (r == 2) c->aq = -1;
    if (c->aq == aq) return 1;
    if (aq >= 32) {
        if (!ovs_tex_write(&c->tx, c->pm)) return 0;
    } else {
        if (!ovs_buf(&c->ab, &c->abcap, n)) return 0;
        for (i = 0; i < n; i++) {
            unsigned p = c->pm[i];
            c->ab[i] = ((((p >> 24) & 255u) * (unsigned)aq / 32u) << 24) | ((((p >> 16) & 255u) * (unsigned)aq / 32u) << 16) |
                       ((((p >> 8) & 255u) * (unsigned)aq / 32u) << 8) | ((p & 255u) * (unsigned)aq / 32u);
        }
        if (!ovs_tex_write(&c->tx, c->ab)) return 0;
    }
    c->aq = aq;
    return 1;
}

static nf_card *nf_card_for(uint32_t key)
{
    int i, fr = -1;
    for (i = 0; i < NF_VIEW_MAX; i++) {
        if (s_card[i].used && s_card[i].key == key) return &s_card[i];
        if (!s_card[i].used && fr < 0) fr = i;
    }
    if (fr < 0) return NULL;
    s_card[fr].used = 1;
    s_card[fr].key = key;
    s_card[fr].sig = 0;
    s_card[fr].aq = -1;
    return &s_card[fr];
}

int notify_visible(void)
{
    int i, k;
    if (!s_q_init) {
        AcquireSRWLockExclusive(&s_lock);
        if (!s_q_init) {
            nf_reset(&s_q);
            s_q_init = 1;
        }
        ReleaseSRWLockExclusive(&s_lock);
    }
    nf_test_drive(g_present_no);
    AcquireSRWLockExclusive(&s_lock);
    nf_step(&s_q, GetTickCount(), nf_cfg_level());
    s_nv = nf_view_list(&s_q, GetTickCount(), s_v, NF_VIEW_MAX);
    for (i = 0; i < s_nv; i++) { /* Texte kopieren (Zeiger zeigen in die Warteschlange) */
        static wchar_t t1[NF_VIEW_MAX][NF_T1], t2[NF_VIEW_MAX][NF_T2];
        wcsncpy_s(t1[i], NF_T1, s_v[i].t1, _TRUNCATE);
        wcsncpy_s(t2[i], NF_T2, s_v[i].t2, _TRUNCATE);
        s_v[i].t1 = t1[i];
        s_v[i].t2 = t2[i];
    }
    ReleaseSRWLockExclusive(&s_lock);
    for (k = 0; k < NF_VIEW_MAX; k++) { /* Karten ohne Meldung freigeben (Textur bleibt fuer die naechste) */
        int keep = 0;
        if (!s_card[k].used) continue;
        for (i = 0; i < s_nv; i++) keep |= s_v[i].key == s_card[k].key;
        if (!keep) s_card[k].used = 0;
    }
    if (g_cfg.vr_enable || sb_photo_active() || sb_ovl_open()) return 0; /* ESC-Menue offen: es deckt die Mitte ab */
    return s_nv > 0;
}

void notify_draw(ID3D11RenderTargetView *rtv, int save)
{
    unsigned bx, by, bw, bh, busy[NF_MAXBUSY][4];
    nf_card *cd[NF_VIEW_MAX];
    nf_place_in in;
    nf_place_out o;
    float f;
    int i, n = 0, W = 0, H = 0, y, gap, nb, ctx;
    unsigned fw = 0;
    s_nsaved = 0;
    if (!rtv || !g_dev || !g_ctx || !g_bb_w || !g_bb_h || s_nv <= 0) return;
    nf_box(&bx, &by, &bw, &bh);
    if (bw < 64u || bh < 48u) return;
    f = ovs_scale_ui(bh);
    gap = ovs_px(f, OVS_LP_GAP);
    ctx = nf_ctx_now();
    if (ctx != NF_CTX_MENU) { /* im Spiel: Breite des Rahmens links vom Hauptmonitor (bzw. bis zur Missionszeit) - Text bricht
                               * dort um, statt in den Monitor zu ragen; zu schmal (kleine Fenster) -> normale Breite */
        int left = (int)(bx + bw / 2u) - (int)((ctx == NF_CTX_COCKPIT ? 0.40f : 0.47f) * (float)bh + 0.5f) - 2 * ovs_px(f, OVS_MARGIN);
        if (left >= ovs_px(f, 120.0f)) fw = (unsigned)left;
    }
    for (i = 0; i < s_nv; i++) {
        nf_card *c = nf_card_for(s_v[i].key);
        unsigned maxw = (unsigned)ovs_px(f, 300.0f);
        if (maxw > bw - 2u * (unsigned)ovs_px(f, OVS_MARGIN)) maxw = bw - 2u * (unsigned)ovs_px(f, OVS_MARGIN);
        if (fw && maxw > fw) maxw = fw;
        if (!c || !nf_render(c, &s_v[i], f, maxw)) continue;
        cd[n] = c;
        if ((int)c->w > W) W = (int)c->w;
        H += (int)c->h + (n ? gap : 0);
        s_v[n] = s_v[i];
        n++;
    }
    if (!n) return;
    memset(&in, 0, sizeof in);
    in.sw = (int)g_bb_w;
    in.sh = (int)g_bb_h;
    in.box.x = (int)bx;
    in.box.y = (int)by;
    in.box.w = (int)bw;
    in.box.h = (int)bh;
    in.game = g_sba_loc ? NF_GAME_LOC : NF_GAME_SB;
    in.ctx = ctx;
    nb = ovs_layout_list(OVS_SLOT_NOTIFY, busy, NF_MAXBUSY);
    for (i = 0; i < nb; i++) {
        in.busy[i].x = (int)busy[i][0];
        in.busy[i].y = (int)busy[i][1];
        in.busy[i].w = (int)busy[i][2];
        in.busy[i].h = (int)busy[i][3];
    }
    in.nbusy = nb;
    in.w = W;
    in.h = H;
    in.margin = ovs_px(f, OVS_MARGIN);
    in.gap = gap;
    if (in.ctx != s_prev_ctx) s_prev_cand = -1; /* andere Ansicht: Kandidaten neu nach Vorrang */
    s_prev_ctx = in.ctx;
    in.replay = !g_sba_loc && in.ctx != NF_CTX_MENU && s_ctx_replay; /* SB: Titel-Demo/Wiedergabe */
    in.prev_cand = s_prev_cand;
    if (!nf_place(&in, &o)) return; /* Fenster zu klein */
    ovs_layout_claim(OVS_SLOT_NOTIFY, (unsigned)o.x, (unsigned)o.y, (unsigned)W, (unsigned)H);
    if (g_cfg.notify_test) { /* TEST: Lage-Regel pruefen (gegen alle Anmeldungen dieses Bildes), je neue Lage ein Bild */
        static int lg[8], shots;
        int cur[8] = { o.x, o.y, W, H, in.ctx, o.cand, (int)g_bb_w, (int)g_bb_h }, full = 1;
        for (i = 0; i < n; i++) full &= s_v[i].alpha >= 1.0f;
        if (memcmp(cur, lg, sizeof cur) != 0 && full) {
            memcpy(lg, cur, sizeof cur);
            HLOG_I("NOTIFY: Lage %d,%d %dx%d (%d Meldung(en)) im Bild %ux%u, Spielbild %u,%u %ux%u, %s %s, Ansicht %s, "
                   "Kandidat %s, Anmeldungen %d, %s (Stoerung %ld)",
                   o.x, o.y, W, H, n, g_bb_w, g_bb_h, bx, by, bw, bh, g_sba_loc ? "LoC" : "SB",
                   g_sba_loc && g_loc_wide ? "16:9" : "4:3", nf_ctx_name(in.ctx), nf_cand_name(o.cand), nb,
                   ovs_layout_hits(OVS_SLOT_NOTIFY, (unsigned)o.x, (unsigned)o.y, (unsigned)W, (unsigned)H) ? "UEBERSCHNEIDUNG"
                   : o.cost ? "kleinste Stoerung" : "frei", o.cost);
            if (shots < 16) {
                shots++;
                InterlockedExchange(&s_shot_req, 1);
            }
        }
    }
    s_prev_cand = o.cand;
    for (i = 0, y = o.y; i < n; i++) {
        nf_card *c = cd[i];
        const nf_view *v = &s_v[i];
        int aq = (int)(v->alpha * 32.0f + 0.5f), x, yy = y;
        int sl = (int)(v->slide * (float)c->w * 0.30f + 0.5f);
        /* Gleiten vom naechsten Rand her: links/rechts waagerecht, oben mittig von oben, Seitenbalken nach aussen */
        if (o.align == NF_AL_LEFT) x = o.x - sl;
        else if (o.align == NF_AL_RIGHT) x = o.x + W - (int)c->w + sl;
        else {
            x = o.x + (W - (int)c->w) / 2;
            if (o.cand == NF_C_TOP) yy = y - (int)(v->slide * (float)c->h * 0.6f + 0.5f);
            else if (o.cand == NF_C_BAR_L) x -= sl;
            else if (o.cand == NF_C_BAR_R) x += sl;
        }
        y += (int)c->h + gap;
        if (x < 0) x = 0;
        if (x + (int)c->w > (int)g_bb_w) x = (int)g_bb_w - (int)c->w;
        if (yy < 0) yy = 0;
        if (yy + (int)c->h > (int)g_bb_h) continue;
        if (aq <= 0 || !nf_upload(c, aq)) continue;
        if (save) {
            sb_ovl_save_take(&c->save, rtv, (unsigned)x, (unsigned)yy, c->w, c->h);
            s_saved[s_nsaved++] = (int)(c - s_card);
        }
        sb_ovl_quad(rtv, c->tx.srv, (unsigned)x, (unsigned)yy, c->w, c->h);
    }
}

void notify_restore(void)
{
    int i;
    if (!s_nsaved) return;
    sb_ctx_enter();
    for (i = s_nsaved - 1; i >= 0; i--) /* umgekehrte Reihenfolge (Gleiten kann Nachbarn streifen) */
        if (s_card[s_saved[i]].save.saved) sb_ovl_save_put(&s_card[s_saved[i]].save);
    sb_ctx_leave();
    s_nsaved = 0;
}

int notify_shot_due(char *name, unsigned cap)
{
    if (!s_shot_req || !name || cap < 16u) return 0;
    InterlockedExchange(&s_shot_req, 0);
    _snprintf_s(name, cap, _TRUNCATE, "w787_notify_%02ld", InterlockedIncrement(&s_shot_n));
    return 1;
}
