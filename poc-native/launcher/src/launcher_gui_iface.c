/* launcher_gui_iface.c - W573 LAUNCHER-TIDY: Seiten "Interface" (Overlay-Stil, Farbschema, kleine Vorschau) und
 * "Tools" (Werkzeug-Karten, vorerst nur LoC mit dem Abzeichen-Editor); W666: Seite "Extras" (nur SB, unten).
 *
 * Die Vorschau zeichnet ein Mini-ESC-Menue und einen Hinweis-Toast mit denselben Farb- und Schriftwerten wie der Client:
 * Tabellen, Farbschemata und scheme_apply kommen aus harness/src/overlay_theme_tab.h (gemeinsam mit overlay_theme.c),
 * Masse aus overlay_style.h (OVS_FRAME_MENU-Werte, OVS_FS_MENU, OVS_BORDER, OVS_LP_BAR). Die Spielschriften liest nur der
 * Client von der Disc; hier steht dieselbe Ersatzschrift wie im Client ohne Disc (Arial bzw. Bahnschrift). */
#include "launcher_gui_int.h"
#include "overlay_style.h"
#include "overlay_theme_tab.h"
#include "sb_retro_gb.h" /* W673: Farbabbildung Game-Boy-Look (wie der Client) */

/* ------------------------------------------------------------------ Interface */

/* Auswahl wie im Client: Skin 0..2, Schema 0..5 (5 Auto: ohne laufendes Spiel = Default) */
static const ovs_theme_t *if_theme(int sk, int loc, int sch, ovs_theme_t *buf)
{
    static const int map[5] = OVS_TAB_SCHEME_MAP;
    const ovs_theme_t *b;
    int gs;
    sk = (sk >= 0 && sk < OVS_SKIN_N) ? sk : OVS_SKIN_STEELBOUND;
    b = sk == OVS_SKIN_SB ? (loc ? &kSbLoc : &kSbSb) : sk == OVS_SKIN_CHROMA ? &kChroma : &kSteelbound;
    gs = (sch >= 0 && sch < 5) ? map[sch] : 0;
    if (gs <= 0) {
        return b;
    }
    scheme_apply(buf, b, &kScheme[gs], sk);
    return buf;
}

/* Schrift einer Rolle wie ovs_face_resolve (Spielschriften -> Ersatz wie gf_fallback im Client) */
static HFONT if_font(const ovs_theme_t *th, int face, int weight, int px)
{
    const ovs_face_def *d = &th->face[face];
    int bold, w;
    const wchar_t *nm;
    if (!d->name) { /* W612: Rolle ohne Eintrag (OVS_FACE_HELP) wie im Client = MENU */
        d = &th->face[OVS_FACE_MENU];
    }
    bold = d->bold && weight >= d->bold_from;
    nm = bold ? d->bold : d->name;
    w = bold ? d->weight_bold : d->weight;
    if (w <= 0) {
        w = weight;
    }
    if (!wcscmp(nm, OVS_GF_NAME_SB)) {
        nm = L"Arial";
        w = FW_BOLD;
    } else if (!wcscmp(nm, OVS_GF_NAME_SB16)) { /* W612 */
        nm = L"Arial";
        w = FW_NORMAL;
    } else if (!wcscmp(nm, OVS_GF_NAME_LOC_MENU) || !wcscmp(nm, OVS_GF_NAME_LOC_SMALL)) { /* W612 */
        nm = L"Bahnschrift SemiCondensed";
        w = FW_NORMAL;
    } else if (!wcscmp(nm, OVS_GF_NAME_LOC_HEAD)) {
        nm = L"Bahnschrift SemiCondensed";
        w = FW_BOLD;
    } else if (!wcscmp(nm, OVS_GF_NAME_LOC_BODY)) {
        nm = L"Bahnschrift";
        w = FW_NORMAL;
    }
    return CreateFontW(-px, 0, 0, 0, w, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       ANTIALIASED_QUALITY, d->pitch, nm);
}

static int if_px(float f, float u)
{
    int v = (int)(u * f + 0.5f);
    return v < 1 ? 1 : v;
}

static void if_textw(HFONT f, const wchar_t *t, int x, int y, int w, int h, COLORREF c, UINT fmt)
{
    cv_textw(&g_bb, f, t, -1, x, y, w, h, c, fmt | DT_SINGLELINE | DT_NOPREFIX);
}

static void if_text8(HFONT f, const char *t, int x, int y, int w, int h, COLORREF c, UINT fmt)
{
    cv_text(&g_bb, f, t, x, y, w, h, c, fmt | DT_SINGLELINE | DT_END_ELLIPSIS);
}

/* Deckung des Skins (alpha) und Scanlines (jede zweite Zeile, wie ovs_finish ab Faktor 2) auf ein Rechteck */
static void if_scan(const ovs_theme_t *th, int x, int y, int w, int h)
{
    int yy, a = (int)((1.0f - th->scanline) * 255.0f + 0.5f);
    if (a <= 0) {
        return;
    }
    for (yy = y + 1; yy < y + h; yy += 2) {
        cv_fill(&g_bb, x, yy, w, 1, RGB(0, 0, 0), a, 0);
    }
}

/* Mini-ESC-Menue (Aufbau wie ov_paint_menu/ovs_frame: Rahmen, Kopfbalken, Zeilen, Auswahl, Trennlinie, Hinweis) */
static int if_menu(const ovs_theme_t *th, float f, int x0, int y0)
{
    static const char *const rows[5] = { "ovl.m_continue", "ovl.m_settings", "ovl.m_photo", "ovl.m_feedback",
                                         "ovl.m_quit" };
    int W = if_px(f, 196.0f), b = if_px(f, OVS_BORDER), head = if_px(f, 20.0f), pad = if_px(f, 6.0f);
    int in = if_px(f, 2.0f), i2 = if_px(f, 2.0f), rowh = if_px(f, 12.5f), fpx = if_px(f, OVS_FS_MENU);
    int H, hint_h = if_px(f, 11.0f), y, k, al = (int)(th->alpha * 255.0f);
    HFONT fm = if_font(th, OVS_FACE_MENU, FW_NORMAL, fpx);
    wchar_t wt[64];
    TEXTMETRICW tm;
    SelectObject(g_bb.dc, fm);
    if (GetTextMetricsW(g_bb.dc, &tm) && tm.tmHeight > hint_h) {
        hint_h = tm.tmHeight; /* Ersatzschrift mit hoeherer Zeile (Segoe UI): Hinweiszeile nicht abschneiden */
    }
    H = head + if_px(f, 5.0f) + 5 * rowh + if_px(f, 6.0f) + b + hint_h + if_px(f, 4.0f);
    cv_fill(&g_bb, x0, y0, W, H, th->c_bg, al, 0);
    cv_fill(&g_bb, x0, y0, W, b, th->c_line, al, 0);
    cv_fill(&g_bb, x0, y0 + H - b, W, b, th->c_line, al, 0);
    cv_fill(&g_bb, x0, y0, b, H, th->c_line, al, 0);
    cv_fill(&g_bb, x0 + W - b, y0, b, H, th->c_line, al, 0);
    if (th->brackets == 1) { /* HUD-Eckwinkel oben links / unten rechts */
        int cl = if_px(f, 8.0f);
        cv_fill(&g_bb, x0, y0, cl, 2 * b + 1, th->c_bracket, 255, 0);
        cv_fill(&g_bb, x0, y0, 2 * b + 1, cl, th->c_bracket, 255, 0);
        cv_fill(&g_bb, x0 + W - cl, y0 + H - 2 * b - 1, cl, 2 * b + 1, th->c_bracket, 255, 0);
        cv_fill(&g_bb, x0 + W - 2 * b - 1, y0 + H - cl, 2 * b + 1, cl, th->c_bracket, 255, 0);
    } else if (th->brackets == 2) { /* Steelbound: Akzentlinie links */
        cv_fill(&g_bb, x0, y0, if_px(f, OVS_LP_BAR), H, th->c_bracket, 255, 0);
    }
    cv_fill(&g_bb, x0 + b + i2, y0 + b + i2, W - 2 * (b + i2), head - b - i2, th->c_head, al, 0);
    if_textw(fm, L"\x25A0 SYS-MENU", x0 + pad + in, y0 + b + i2, W - 2 * (pad + in), head - b - i2, th->c_head_txt,
             DT_LEFT | DT_VCENTER);
    if_textw(fm, L"ESC", x0 + pad + in, y0 + b + i2, W - 2 * (pad + in), head - b - i2, th->c_head_txt,
             DT_RIGHT | DT_VCENTER);
    y = y0 + head + if_px(f, 5.0f);
    for (k = 0; k < 5; k++) {
        int sel = k == 1;
        if (sel) {
            cv_fill(&g_bb, x0 + b + if_px(f, 2.0f), y, W - 2 * (b + if_px(f, 2.0f)), rowh, th->c_sel, al, 0);
            cv_fill(&g_bb, x0 + b + if_px(f, 2.0f), y, if_px(f, 2.0f), rowh, th->c_mark, 255, 0);
        }
        if_text8(fm, LT(rows[k]), x0 + pad + if_px(f, 6.0f), y, W - 2 * pad - if_px(f, 30.0f), rowh,
                 sel ? th->c_seltxt : th->c_txt, DT_LEFT | DT_VCENTER);
        if (sel) {
            if_textw(fm, th->ar_l, x0, y, W - pad - if_px(f, 2.0f), rowh, th->c_mark, DT_RIGHT | DT_VCENTER);
        } else if (k == 2) {
            if_textw(fm, L"Shift+F12", x0, y, W - pad - if_px(f, 2.0f), rowh, th->c_dim, DT_RIGHT | DT_VCENTER);
        }
        y += rowh;
    }
    y += if_px(f, 3.0f);
    cv_fill(&g_bb, x0 + pad, y, W - 2 * pad, b, th->c_line, al, 0);
    y += if_px(f, 3.0f);
    u8_to_w(LT("ovl.hint_back"), wt, 64);
    if_textw(fm, wt, x0 + pad + if_px(f, 2.0f), y, W - 2 * pad, hint_h, th->c_dim, DT_LEFT | DT_TOP);
    if_scan(th, x0, y0, W, H);
    DeleteObject(fm);
    return W;
}

/* Hinweis-Toast (wie to_render in sb_origview.c: Titel fett im Akzent, Zeile 2 im Text, Rand im Akzent) */
static void if_toast(const ovs_theme_t *th, float f, int cx, int y0, int maxw)
{
    int p1 = if_px(f, 10.0f), p2 = if_px(f, 7.5f), pad = if_px(f, 5.0f), gap = if_px(f, 2.0f), bd = if_px(f, 1.0f);
    HFONT f1 = if_font(th, OVS_FACE_MENU, FW_BOLD, p1), f2 = if_font(th, OVS_FACE_MENU, FW_NORMAL, p2);
    wchar_t t1[96], t2[96];
    SIZE s1 = { 0, 0 }, s2 = { 0, 0 };
    int w, h, x0, al = (int)(th->alpha * 255.0f), st = if_px(f, 3.0f);
    u8_to_w(LT("ovl.qs_saved"), t1, 96);
    u8_to_w(LT("gui.if_toast_l"), t2, 96);
    SelectObject(g_bb.dc, f1);
    GetTextExtentPoint32W(g_bb.dc, t1, (int)wcslen(t1), &s1);
    SelectObject(g_bb.dc, f2);
    GetTextExtentPoint32W(g_bb.dc, t2, (int)wcslen(t2), &s2);
    /* W787 NOTIFY: wie das Banner im Spiel (notify.c) - Streifen links in der Farbe der Meldung, Text linksbuendig,
     * Rahmen in der Linienfarbe des Stils */
    w = (s1.cx > s2.cx ? s1.cx : s2.cx) + st + 2 * pad + bd + SX(6); /* etwas Luft: DrawText mit Auslassung misst knapper */
    if (w > maxw) {
        w = maxw;
    }
    h = s1.cy + gap + s2.cy + 2 * pad;
    x0 = cx - w / 2;
    cv_fill(&g_bb, x0, y0, w, h, th->c_bg, al, 0);
    cv_ring(&g_bb, x0, y0, w, h, th->c_line, al, 0, bd);
    { /* "Screenshot saved" ist im Spiel eine gute Nachricht (gruen, notify.c nf_tone) */
        COLORREF ok = RGB((th->rgb_ok >> 16) & 255u, (th->rgb_ok >> 8) & 255u, th->rgb_ok & 255u);
        cv_fill(&g_bb, x0, y0, st, h, ok, 255, 0);
        if_textw(f1, t1, x0 + st + pad, y0 + pad, w - st - 2 * pad - bd, s1.cy, ok, DT_LEFT | DT_END_ELLIPSIS);
    }
    if_textw(f2, t2, x0 + st + pad, y0 + pad + s1.cy + gap, w - st - 2 * pad - bd, s2.cy, th->c_txt,
             DT_LEFT | DT_END_ELLIPSIS);
    DeleteObject(f1);
    DeleteObject(f2);
}

/* W612 SKIN-AUTHENTIC: Vorschau des Stils "Original game" - Aufbau und Masse wie overlay_authentic.c (u480), ohne Disc
 * nachgezeichnet (Pad-Symbole als Kreise, Hintergrund gestreift, Ersatzschriften wie im Client ohne Disc). */
static COLORREF if_mix(COLORREF a, COLORREF b, float t)
{
    return RGB((int)(GetRValue(a) * (1.0f - t) + GetRValue(b) * t + 0.5f), (int)(GetGValue(a) * (1.0f - t) + GetGValue(b) * t + 0.5f),
               (int)(GetBValue(a) * (1.0f - t) + GetBValue(b) * t + 0.5f));
}

static void if_btn(float s, int x, int y, int btn)
{
    static const COLORREF kc[2] = { RGB(90, 172, 74), RGB(190, 60, 50) };
    int d = if_px(s, 12.0f);
    cv_fill(&g_bb, x, y, d, d, kc[btn & 1], 255, d / 2);
}

/* Menue im Aufbau der Spielmenues in x0/y0, Hoehe hmax (Rueckgabe Breite) */
static int if_menu_au(const ovs_theme_t *th, int x0, int y0, int hmax, int wmax)
{
    static const char *const rows[5] = { "ovl.m_continue", "ovl.m_settings", "ovl.m_photo", "ovl.m_feedback", "ovl.m_quit" };
    const int loc = th->authentic == 2, al = (int)(th->alpha * 255.0f);
    float Hu = loc ? (48.0f + 28.0f * 4.0f + 22.0f + 18.0f + 29.0f) : (32.0f + 8.0f + 24.0f * 5.0f + 4.0f + 26.0f), Wu = loc ? 340.0f : 330.0f, s; /* W612: wie overlay_authentic.c (LoC 340 mit Rahmen 20 eingerueckt, SB 330, Feld 250) */
    int W, H, k;
    wchar_t wt[96];
    HFONT ft, fr, fh, ff;
    s = (float)(hmax - SX(8)) / Hu;
    if (Wu * s > (float)wmax) {
        s = (float)wmax / Wu;
    }
    W = if_px(s, Wu);
    H = if_px(s, Hu);
    ft = if_font(th, OVS_FACE_MENU, FW_BOLD, if_px(s, loc ? 17.0f : 19.0f));
    fr = if_font(th, OVS_FACE_MENU, FW_NORMAL, if_px(s, loc ? 16.0f : 19.0f));
    fh = loc ? if_font(th, OVS_FACE_HELP, FW_NORMAL, if_px(s, 16.0f)) : if_font(th, OVS_FACE_MENU, FW_NORMAL, if_px(s, 12.0f));
    ff = if_font(th, loc ? OVS_FACE_UI : OVS_FACE_HELP, FW_NORMAL, if_px(s, loc ? 14.0f : 16.0f));
    cv_fill(&g_bb, x0, y0, W, H, th->c_bg, al, 0);
    if (loc) {
        int fi = if_px(s, 20.0f), fy = if_px(s, Hu - 29.0f), rx1 = fi + (W - 2 * fi) * 62 / 100, tx = fi + if_px(s, 25.0f), gy = if_px(s, 33.0f), x;
        for (k = 0; k < fy; k += 2) { /* Streifen wie der Menue-Hintergrund */
            cv_fill(&g_bb, x0 + fi, y0 + k, W - 2 * fi, 1, RGB(6, 7, 11), 160, 0);
        }
        cv_fill(&g_bb, x0 + fi + 1, y0 + if_px(s, 8.0f), W - 2 * fi - 2, if_px(s, 22.0f), th->c_head, 255, 0);
        if_textw(ft, L"SYS-MENU", x0 + tx, y0 + if_px(s, 8.0f), W, if_px(s, 22.0f), th->c_head_txt, DT_LEFT | DT_VCENTER);
        x = x0 + W - fi - if_px(s, 13.0f) - if_px(s, 12.0f);
        if_btn(s, x, y0 + gy, 0);
        u8_to_w(LT("ovl.au_select"), wt, 80);
        wcscat_s(wt, 96, L" - ");
        if_textw(fh, wt, x - if_px(s, 90.0f), y0 + gy - if_px(s, 1.0f), if_px(s, 90.0f), if_px(s, 14.0f), RGB(210, 210, 214), DT_RIGHT | DT_VCENTER);
        x -= if_px(s, 90.0f) + if_px(s, 8.0f) + if_px(s, 12.0f);
        if_btn(s, x, y0 + gy, 1);
        u8_to_w(LT("ovl.au_back"), wt, 80);
        wcscat_s(wt, 96, L" - ");
        if_textw(fh, wt, x - if_px(s, 70.0f), y0 + gy - if_px(s, 1.0f), if_px(s, 70.0f), if_px(s, 14.0f), RGB(210, 210, 214), DT_RIGHT | DT_VCENTER);
        for (k = 0; k < 5; k++) {
            int yy = y0 + if_px(s, 48.0f + 28.0f * (float)k), hh = if_px(s, 22.0f), sel = k == 1;
            cv_fill(&g_bb, x0, yy, rx1, hh, th->c_sel, al, 0);
            if (sel) {
                cv_ring(&g_bb, x0, yy, rx1, hh, th->c_mark, 255, 0, 1);
            }
            if_text8(fr, LT(rows[k]), x0 + tx, yy, rx1 - tx, hh, sel ? th->c_seltxt : if_mix(th->c_txt, RGB(0, 0, 0), 0.4f),
                     DT_LEFT | DT_VCENTER);
        }
        cv_ring(&g_bb, x0 + fi, y0, W - 2 * fi, fy, th->c_line, 255, 0, 1);
        cv_fill(&g_bb, x0, y0 + fy + if_px(s, 3.0f), W, H - fy - if_px(s, 3.0f), RGB(2, 2, 2), 230, 0);
        u8_to_w(LT("ovl.hint_menu"), wt, 96);
        if_textw(ff, wt, x0, y0 + fy + if_px(s, 3.0f), W, H - fy - if_px(s, 3.0f), RGB(204, 204, 204), DT_CENTER | DT_VCENTER);
    } else {
        int px0 = x0 + W - if_px(s, 4.0f) - if_px(s, 250.0f), pw = if_px(s, 250.0f), py0 = y0 + if_px(s, 32.0f), ph = if_px(s, 8.0f + 24.0f * 5.0f + 4.0f);
        int bx = x0 + if_px(s, 4.0f), by = y0 + if_px(s, 4.0f), bh = if_px(s, 19.0f), sq = if_px(s, 9.0f), gx, gy2;
        cv_ring(&g_bb, bx, by, if_px(s, 120.0f), bh, th->c_line, 255, 0, 1);
        cv_fill(&g_bb, bx + if_px(s, 5.0f), by + (bh - sq) / 2, sq, sq, th->c_bracket, 255, 0);
        if_textw(fr, L"SYS-MENU", bx + if_px(s, 5.0f) + sq + if_px(s, 6.0f), by, if_px(s, 110.0f), bh, th->c_txt, DT_LEFT | DT_VCENTER);
        u8_to_w(LT("ovl.au_sb_ok"), wt, 96);
        if_textw(fh, wt, x0, y0 + if_px(s, 4.0f), W - if_px(s, 4.0f), if_px(s, 11.0f), th->c_txt, DT_RIGHT | DT_TOP);
        u8_to_w(LT("ovl.au_sb_back"), wt, 96);
        if_textw(fh, wt, x0, y0 + if_px(s, 15.0f), W - if_px(s, 4.0f), if_px(s, 11.0f), th->c_txt, DT_RIGHT | DT_TOP);
        for (gy2 = 0; gy2 < ph; gy2 += 3) { /* diagonaler Verlauf (Bloecke) */
            for (gx = 0; gx < pw; gx += 3) {
                float t = ((float)gx / (float)pw + (float)gy2 / (float)ph) * 0.5f;
                cv_fill(&g_bb, px0 + gx, py0 + gy2, 3, 3, if_mix(th->c_bg, th->c_line, t * t), 255, 0);
            }
        }
        cv_fill(&g_bb, px0 + pw - 1, py0, 1, ph, if_mix(th->c_line, RGB(255, 255, 255), 0.08f), 255, 0);
        cv_fill(&g_bb, px0, py0 + ph - 1, pw, 1, if_mix(th->c_line, RGB(255, 255, 255), 0.08f), 255, 0);
        for (k = 0; k < 5; k++) {
            int yy = py0 + if_px(s, 8.0f + 24.0f * (float)k);
            u8_to_w(LT(rows[k]), wt, 96);
            CharUpperBuffW(wt, (DWORD)wcslen(wt));
            if_textw(fr, wt, px0, yy, pw - if_px(s, 8.0f), if_px(s, 24.0f), k == 1 ? th->c_seltxt : if_mix(th->c_txt, RGB(0, 0, 0), 0.66f),
                     DT_RIGHT | DT_VCENTER);
        }
        u8_to_w(LT("ovl.hint_menu"), wt, 96);
        if_textw(ff, wt, x0, py0 + ph + if_px(s, 6.0f), W, if_px(s, 16.0f), th->c_txt, DT_CENTER | DT_VCENTER);
    }
    DeleteObject(ft);
    DeleteObject(fr);
    DeleteObject(fh);
    DeleteObject(ff);
    return W;
}

/* Meldung im Stil: LoC gelber Titelbalken + Rahmen, SB Verlaufskasten mit Lavendel-Titel */
static void if_toast_au(const ovs_theme_t *th, float f, int cx, int y0, int maxw)
{
    int p1 = if_px(f, 10.0f), p2 = if_px(f, 7.5f), pad = if_px(f, 5.0f), gap = if_px(f, 2.0f), w, h, x0, bar;
    HFONT f1 = if_font(th, OVS_FACE_MENU, FW_BOLD, p1), f2 = if_font(th, OVS_FACE_MENU, FW_NORMAL, p2);
    wchar_t t1[96], t2[96];
    SIZE s1 = { 0, 0 }, s2 = { 0, 0 };
    u8_to_w(LT("ovl.qs_saved"), t1, 96);
    u8_to_w(LT("gui.if_toast_l"), t2, 96);
    SelectObject(g_bb.dc, f1);
    GetTextExtentPoint32W(g_bb.dc, t1, (int)wcslen(t1), &s1);
    SelectObject(g_bb.dc, f2);
    GetTextExtentPoint32W(g_bb.dc, t2, (int)wcslen(t2), &s2);
    w = (s1.cx > s2.cx ? s1.cx : s2.cx) + 2 * pad + SX(8);
    if (w > maxw) {
        w = maxw;
    }
    h = s1.cy + gap + s2.cy + 2 * pad;
    x0 = cx - w / 2;
    bar = pad + s1.cy + gap / 2;
    cv_fill(&g_bb, x0, y0, w, h, th->c_bg, (int)(th->alpha * 255.0f), 0);
    if (th->authentic == 2) {
        cv_fill(&g_bb, x0, y0, w, bar, th->c_head, 255, 0);
        cv_ring(&g_bb, x0, y0, w, h, th->c_line, 255, 0, 1);
    } else {
        cv_fill(&g_bb, x0 + w - 1, y0, 1, h, th->c_line, 255, 0);
        cv_fill(&g_bb, x0, y0 + h - 1, w, 1, th->c_line, 255, 0);
    }
    if_textw(f1, t1, x0 + pad, y0 + pad, w - 2 * pad, s1.cy, th->authentic == 2 ? th->c_head_txt : th->c_title, DT_CENTER | DT_END_ELLIPSIS);
    if_textw(f2, t2, x0 + pad, y0 + pad + s1.cy + gap, w - 2 * pad, s2.cy, th->c_txt, DT_CENTER | DT_END_ELLIPSIS);
    DeleteObject(f1);
    DeleteObject(f2);
}

void paint_iface(void)
{
    int sk = ctl(ID_OVLSKIN) ? ComboBox_GetCurSel(ctl(ID_OVLSKIN)) : 0;
    int sch = ctl(ID_OVLSCHEME) ? ComboBox_GetCurSel(ctl(ID_OVLSCHEME)) : 0, py = CY0 + IF_CARD_H + 12;
    static const char *const kDesc[3] = { "gui.if_d_steelbound", "gui.if_d_sb", "gui.if_d_chroma" };
    ovs_theme_t buf;
    const ovs_theme_t *th;
    RECT q;
    float f;
    if (sk < 0 || sk > 2) {
        sk = 0;
    }
    /* Karte Overlays: Stil | Farbschema, Beschreibung, Hinweis aufs ESC-Menue */
    card(CX0, CY0, CW, IF_CARD_H, LT("gui.if_card"));
    label1(F_SMALL, LT("gui.ovlskin"), CX0 + 18, CY0 + 44, 118, 30, C_DIM);
    label1(F_SMALL, LT("gui.ovlscheme"), COL2 + 18, CY0 + 44, 118, 30, C_DIM);
    label1(F_TINY, LT(kDesc[sk]), CX0 + 18, CY0 + 84, CW - 36, 18, C_TEXT);
    if (sch == 5) {
        label1(F_TINY, LT("gui.if_d_auto"), CX0 + 18, CY0 + 103, CW - 36, 18, C_DIM);
    }
    label1(F_TINY, LT("gui.if_ingame"), CX0 + 18, CY0 + 126, CW - 36, 18, C_FAINT);
    /* W787 NOTIFY: Zeile Benachrichtigungen (Auswahl ID_NOTIFY bei CX0 + 140), Hinweis rechts daneben */
    label1(F_SMALL, LT("gui.notify"), CX0 + 18, IF_NOTIFY_Y, 118, 30, C_DIM);
    label1(F_TINY, LT("gui.notify_hint"), COL2 + 18, IF_NOTIFY_Y + 6, COLW - 36, 18, C_TEXT);
    /* W789 CTRL-LIGHT-OVERLAY: Schalter ID_CTRLLIGHT links (mit Beschriftung), Hinweis rechts daneben */
    label1(F_TINY, LT("gui.ctrllight_hint"), COL2 + 18, IF_CTRLLIGHT_Y + 1, COLW - 36, 30, C_TEXT);
    /* Karte Vorschau: Spielszene angedeutet, darauf Mini-ESC-Menue und Toast im gewaehlten Stil */
    card(CX0, py, CW, IF_LCARD_Y - 12 - py, LT("gui.if_preview")); /* W648: endet vor der Karte Launcher */
    if (lay_b()) {
        lay_paint_px(CX0 + 18, py + 44, CW - 36, IF_PV_H, &q);
    } else {
        lay_px(CX0 + 18, py + 44, CW - 36, IF_PV_H, 0, 0, &q);
    }
    {
        int h = q.bottom - q.top, w = q.right - q.left, k;
        for (k = 0; k < 8; k++) { /* Himmel -> Boden, gedeckt (kein Spielbild) */
            int c = 46 - k * 4;
            cv_fill(&g_bb, q.left, q.top + k * h / 8, w, h / 8 + 1, RGB(c - 6, c, c + 6), 255, 0);
        }
        /* W574: keine Horizontlinie mehr (lief quer hinter dem Menue); Verlauf genuegt */
        cv_ring(&g_bb, q.left, q.top, w, h, RGB(255, 255, 255), 24, 0, 1);
        th = if_theme(sk, g_game == LGAME_LOC, sch, &buf);
        f = (float)h / 150.0f; /* Menue ~110 Einheiten hoch */
        if (th->authentic) { /* W612: Stil "Original game" im Aufbau der Spielmenues */
            int mw = if_menu_au(th, q.left + SX(20), q.top + SX(6), h - SX(4), (w * 3) / 5);
            int rx = q.left + SX(20) + mw + SX(16);
            if_toast_au(th, f, rx + (q.right - rx) / 2, q.top + SX(18), q.right - rx - SX(12));
        } else {
            int mw = if_menu(th, f, q.left + SX(28), q.top + (h - if_px(f, 110.0f)) / 2);
            int rx = q.left + SX(28) + mw + SX(16);
            if_toast(th, f, rx + (q.right - rx) / 2, q.top + SX(18), q.right - rx - SX(16));
        }
    }
    if (sk == OVS_SKIN_SB) {
        label1(F_TINY, LT("gui.if_font_note"), CX0 + 18, py + 44 + IF_PV_H + 8, CW - 36, 18, C_FAINT);
    }
    /* W648: Karte Launcher - Schalter "Start sound" (ID_IF_SNDSTART) in der Kopfzeile */
    card(CX0, IF_LCARD_Y, CW, IF_LCARD_H, LT("gui.if_lcard"));
}

/* ------------------------------------------------------------------ Tools */
/* Werkzeug-Karten untereinander (Tabelle; neue Werkzeuge = neue Zeile + Knopf in build_controls bei
 * CY0 + k * (TL_CARD_H + 12) + 40). loc_only: nur im LoC-Bereich (Seite Tools gibt es bei SB erst mit einem Werkzeug). */
static const struct {
    const char *title, *text;
    int loc_only;
} kTools[] = {
    { "gui.tool_ins", "gui.tool_ins_txt", 1 }, /* W554 Abzeichen-Editor, Knopf ID_LOC_INSIG */
    { "gui.tool_solo", "gui.tool_solo_txt", 1 }, /* W629 Solo test (offline, Testmodus), Knopf ID_LOC_SOLO */
    { "gui.hg_card", "gui.hg_card_txt", 1 }, /* W897 Hangar (Index WPL_CARD; vorher W873/W892 VT configuration) */
#if defined(SB_HAVE_LOCTP) && SB_HAVE_LOCTP
    { "gui.loctp_title", "gui.tool_tp_txt", 1 }, /* W632: LoC-Testpartner (nur interne Ausgabe), vorher auf Spielen */
#endif
};

void paint_tools(void)
{
    int k, n = 0;
    for (k = 0; k < (int)(sizeof kTools / sizeof kTools[0]); k++) {
        int y = TL_CARD_Y(n);
        if (kTools[k].loc_only && g_game != LGAME_LOC) {
            continue;
        }
        card(CX0, y, CW, TL_CARD_H, LT(kTools[k].title));
        label(F_SMALL, LT(kTools[k].text), CX0 + 18, y + 44, CW - 36 - 160 - (k == WPL_CARD ? 20 : 0), 56, C_DIM);
        n++;
    }
}

/* ------------------------------------------------------------------ Extras */
/* W666 SB-EXTRAS: Seite "Extras" (nur Steel Battalion). Eine Karte "Look (Experimental)". W681 EXTRAS-PAGE (Nutzer 2.12.:
 * "Look-Dropdown und Auswahl doppelt - nur die Auswahl wie bei der Cockpit-Cam und 2 Toggles"): keine Auswahlliste mehr,
 * der Look wird nur ueber vier Bildkacheln (Aus / Vaporwave / PS2 / Game Boy) mit Optionsfeld darunter gewaehlt, wie die
 * Grafik-Presets (hoechstens ein Look: alle drei sind Vollbild-Farb-/Rasterumwandlungen des Missionsbilds und schliessen
 * sich aus). Darunter eine Leiste mit den Schaltern Wireframe (Geometrie, mit jedem Look kombinierbar) und PS2:
 * Halbbild-Flimmern (nur beim Look PS2 frei), dann eine Zeile Hinweis.
 * Die Kacheln zeigen die eigene Testszene der Preset-Kacheln (pv_motif_px, launcher_gui_monq.c: Boden-Raster, Kloetze,
 * Lampe, Himmel, HUD-Linien; zur Laufzeit berechnet, keine Spielbilder) mit vereinfachten Filtern wie im Client
 * (render_retro.c, Vaporwave-Pass):
 *  PS2      - grobes Raster mit Nearest-Abtastung je Zelle, RGB565 mit 4x4-Bayer-Dithering;
 *  Game Boy - noch groeberes Raster, Zellmittel aus 4 Abtastungen, Kontur und Palette wie der Client (sb_retro_gb.h);
 *  Vaporwave - Helligkeit -> Verlauf Schwarz/Lila/Pink/Cyan, leichte Scanlines.
 * Schluessel [render] fx_wireframe, fx_vaporwave, fx_retro, fx_retro_flicker (gleiche Datei wie ESC > Extras). */

const char *ext_look_key(int look)
{
    static const char *const k[LCFG_LOOK_N] = { "gui.ext_look_off", "gui.ext_look_vapor", "gui.ext_look_ps2",
                                                "gui.ext_look_gb" };
    return k[look < 0 || look >= LCFG_LOOK_N ? 0 : look];
}

static const char *ext_desc_key(int look)
{
    static const char *const k[LCFG_LOOK_N] = { "gui.ext_d_off", "gui.ext_d_vapor", "gui.ext_d_ps2", "gui.ext_d_gb" };
    return k[look < 0 || look >= LCFG_LOOK_N ? 0 : look];
}

int extras_on(const launcher_settings_t *s)
{
    return s->fx_wireframe || s->fx_vaporwave || s->fx_retro > 0; /* Flimmern allein zaehlt nicht (wirkt nur mit PS2) */
}

int ext_look_sel(void)
{
    int i;
    for (i = 0; i < LCFG_LOOK_N; i++) {
        if (ui_checked(ID_EXT_R0 + i)) {
            return i;
        }
    }
    return LCFG_LOOK_OFF;
}

void ext_look_set(int look)
{
    int i;
    look = look >= 0 && look < LCFG_LOOK_N ? look : LCFG_LOOK_OFF;
    for (i = 0; i < LCFG_LOOK_N; i++) {
        ui_set_checked(ID_EXT_R0 + i, i == look);
    }
}

static void ext_radio_text(int look, char *out, size_t cap)
{
    _snprintf_s(out, cap, _TRUNCATE, "%s\n%s", LT(ext_look_key(look)), LT(ext_desc_key(look)));
}

void extras_build_controls(HWND w)
{
    char t[300];
    int i;
    /* Kopfzeile: Experimentell-Symbol rechts (wie die anderen Experimental-Karten) */
    mk(w, K_ICON, ID_XEXP_EXTRAS, P_EXTRAS, CX0 + CW - 18 - XI_W, CY0 + 12, XI_W, XI_H, "", 0);
    for (i = 0; i < EXT_PV_N; i++) { /* Kachel (Klick waehlt) + Optionsfeld darunter */
        mk(w, K_ICON, ID_EXT_PV0 + i, P_EXTRAS, EXT_PV_X(i), EXT_PV_Y, EXT_PV_W, EXT_PV_H, LT(ext_look_key(i)), 0);
        ext_radio_text(i, t, sizeof t);
        mk(w, K_RADIO, ID_EXT_R0 + i, P_EXTRAS, EXT_PV_X(i), EXT_R_Y, EXT_PV_W, EXT_R_H, t, 0);
    }
    ext_look_set(LCFG_LOOK_OFF);
    /* Leiste: zwei Schalter nebeneinander (Flimmern gehoert zum Look PS2) */
    mk(w, K_TOGGLE, ID_EXT_WIRE, P_EXTRAS, CX0 + 18 + 12, EXT_BAR_Y + (EXT_BAR_H - 28) / 2, EXT_GRID_W / 2 - 24, 28,
       LT("gui.ext_wire"), 0);
    mk(w, K_TOGGLE, ID_EXT_FLICK, P_EXTRAS, CX0 + 18 + EXT_GRID_W / 2 + 12, EXT_BAR_Y + (EXT_BAR_H - 28) / 2,
       EXT_GRID_W / 2 - 24, 28, LT("gui.ext_flicker"), 0);
}

void extras_relabel(void)
{
    char t[300];
    int i;
    ui_settext(ctl(ID_EXT_WIRE), LT("gui.ext_wire"));
    ui_settext(ctl(ID_EXT_FLICK), LT("gui.ext_flicker"));
    for (i = 0; i < EXT_PV_N; i++) { /* Fenstertext = zugaenglicher Name (Tooltip: xtip_text) */
        ui_settext(ctl(ID_EXT_PV0 + i), LT(ext_look_key(i)));
        ext_radio_text(i, t, sizeof t);
        ui_settext(ctl(ID_EXT_R0 + i), t);
    }
}

int extras_visible(const uictl_t *u, int page)
{
    if (u->id == ID_NAV0 + P_EXTRAS) {
        return g_game != LGAME_LOC; /* die Looks wirken nur in der SB-Mission (Client) */
    }
    if (u->id >= ID_EXT_FIRST && u->id <= ID_EXT_LAST) {
        return g_game != LGAME_LOC && page == P_EXTRAS;
    }
    return -1;
}

void extras_sync_enable(void)
{
    HWND f = ctl(ID_EXT_FLICK);
    int en = ext_look_sel() == LCFG_LOOK_PS2;
    if (f && (IsWindowEnabled(f) != FALSE) != en) {
        EnableWindow(f, en ? TRUE : FALSE);
        InvalidateRect(f, NULL, FALSE);
    }
}

void extras_from_settings(const launcher_settings_t *s)
{
    ext_look_set(lcfg_look(s));
    ui_set_checked(ID_EXT_WIRE, s->fx_wireframe ? 1 : 0);
    ui_set_checked(ID_EXT_FLICK, s->fx_retro_flicker ? 1 : 0);
    extras_sync_enable();
}

void extras_to_settings(launcher_settings_t *s)
{
    if (!ctl(ID_EXT_R0)) {
        return; /* ohne Fenster (Kommandozeile): Werte wie geladen */
    }
    lcfg_look_set(s, ext_look_sel()); /* exklusiv: Vaporwave und Retro nie gleichzeitig in der Datei */
    s->fx_wireframe = ui_checked(ID_EXT_WIRE) ? 1 : 0;
    s->fx_retro_flicker = ui_checked(ID_EXT_FLICK) ? 1 : 0; /* bleibt gemerkt, auch wenn ein anderer Look gewaehlt ist */
}

int extras_command(int id, int code)
{
    int look = -1, i;
    (void)code;
    if (id < ID_EXT_FIRST || id > ID_EXT_LAST) {
        return 0;
    }
    if (id == ID_EXT_WIRE || id == ID_EXT_FLICK) {
        ui_set_checked(id, !ui_checked(id));
        set_status(LT("gui.ext_st"));
        redraw_all();
        return 1;
    }
    if (id >= ID_EXT_R0 && id < ID_EXT_R0 + EXT_PV_N) { /* Optionsfeld */
        look = id - ID_EXT_R0;
    } else if (id >= ID_EXT_PV0 && id < ID_EXT_PV0 + EXT_PV_N) { /* Klick auf eine Kachel = Klick auf ihr Optionsfeld */
        look = id - ID_EXT_PV0;
    }
    if (look >= 0 && !g_updating && look != ext_look_sel()) {
        ext_look_set(look);
        extras_sync_enable();
        set_status(LT("gui.ext_st"));
        for (i = 0; i < EXT_PV_N; i++) { /* Rahmen der Kacheln */
            if (ctl(ID_EXT_PV0 + i)) {
                InvalidateRect(ctl(ID_EXT_PV0 + i), NULL, FALSE);
            }
        }
        redraw_all();
    }
    return 1;
}

void paint_extras(void)
{
    card(CX0, CY0, CW, EXT_CARD_H, LT("gui.ext_card")); /* Symbol ID_XEXP_EXTRAS rechts im Kopf */
    L_text(F_TINY, LT("gui.ext_pv_demo"), CX0 + 18, CY0 + 38, CW - 36, 18, C_FAINT,
           DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    /* Leiste der beiden Schalter im Kachelraster (wie die Vivid-Leiste der Grafik-Presets) */
    L_fill(CX0 + 18, EXT_BAR_Y, EXT_GRID_W, EXT_BAR_H, RGB(255, 255, 255), 10, 8);
    L_ring(CX0 + 18, EXT_BAR_Y, EXT_GRID_W, EXT_BAR_H, RGB(255, 255, 255), 28, 8);
    L_text(F_TINY, LT("gui.ext_hint"), CX0 + 18, EXT_HINT_Y, CW - 36, 18, C_FAINT,
           DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
}

/* ---- Vorschau: Testszene (u, v in 0..1, Seitenverhaeltnis 4:3), bilinear aus pv_motif_px ---- */
static const uint32_t *g_ext_src;
static int g_ext_sw, g_ext_sh;

static void ext_pat(float u, float v, float *r, float *g, float *b)
{
    float fx = u * (float)g_ext_sw - 0.5f, fy = v * (float)g_ext_sh - 0.5f, ax, ay, c[3] = { 0, 0, 0 };
    int x0, y0, k;
    if (!g_ext_src) {
        *r = *g = *b = 0.0f;
        return;
    }
    fx = fx < 0 ? 0 : fx > (float)(g_ext_sw - 1) ? (float)(g_ext_sw - 1) : fx;
    fy = fy < 0 ? 0 : fy > (float)(g_ext_sh - 1) ? (float)(g_ext_sh - 1) : fy;
    x0 = (int)fx;
    y0 = (int)fy;
    x0 = x0 > g_ext_sw - 2 ? g_ext_sw - 2 : x0;
    y0 = y0 > g_ext_sh - 2 ? g_ext_sh - 2 : y0;
    ax = fx - (float)x0;
    ay = fy - (float)y0;
    for (k = 0; k < 3; k++) {
        int s = 16 - 8 * k;
        float p00 = (float)((g_ext_src[y0 * g_ext_sw + x0] >> s) & 255u);
        float p10 = (float)((g_ext_src[y0 * g_ext_sw + x0 + 1] >> s) & 255u);
        float p01 = (float)((g_ext_src[(y0 + 1) * g_ext_sw + x0] >> s) & 255u);
        float p11 = (float)((g_ext_src[(y0 + 1) * g_ext_sw + x0 + 1] >> s) & 255u);
        c[k] = ((p00 + (p10 - p00) * ax) * (1.0f - ay) + (p01 + (p11 - p01) * ax) * ay) / 255.0f;
    }
    *r = c[0];
    *g = c[1];
    *b = c[2];
}

static uint32_t ext_rgb(float r, float g, float b)
{
    int R = (int)(r * 255.0f + 0.5f), G = (int)(g * 255.0f + 0.5f), B = (int)(b * 255.0f + 0.5f);
    R = R < 0 ? 0 : R > 255 ? 255 : R;
    G = G < 0 ? 0 : G > 255 ? 255 : G;
    B = B < 0 ? 0 : B > 255 ? 255 : B;
    return ((uint32_t)R << 16) | ((uint32_t)G << 8) | (uint32_t)B;
}

/* 4x4-Bayer-Schwelle in -0.5..0.5 (wie der Client) */
static float ext_bayer(int x, int y)
{
    static const int kB[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    return ((float)kB[y & 3][x & 3] + 0.5f) / 16.0f - 0.5f;
}

/* W673 Game Boy: Mittel aus 4 Abtastungen der Zelle (cx, cy) im Raster cols x rows (am Rand geklemmt) */
static void ext_gb_cell(int cx, int cy, int cols, int rows, float s[3])
{
    int k;
    cx = cx < 0 ? 0 : cx > cols - 1 ? cols - 1 : cx;
    cy = cy < 0 ? 0 : cy > rows - 1 ? rows - 1 : cy;
    s[0] = s[1] = s[2] = 0.0f;
    for (k = 0; k < 4; k++) {
        float r1, g1, b1;
        ext_pat((cx + 0.25f + 0.5f * (k & 1)) / (float)cols, (cy + 0.25f + 0.5f * (k >> 1)) / (float)rows, &r1, &g1, &b1);
        s[0] += r1 * 0.25f;
        s[1] += g1 * 0.25f;
        s[2] += b1 * 0.25f;
    }
}

static int ext_q(float v, int levels, float thr) /* v 0..1 -> 0..levels-1 mit Dither-Schwelle */
{
    int q = (int)floorf(v * (float)(levels - 1) + thr + 0.5f);
    return q < 0 ? 0 : q > levels - 1 ? levels - 1 : q;
}

static void ext_render(uint32_t *out, int w, int h, int look)
{
    static const float kVap[4][3] = { { 0, 0, 0 }, { 0.26f, 0.05f, 0.46f }, { 0.98f, 0.32f, 0.78f }, { 0.38f, 0.92f, 1.0f } };
    int x, y, cols = look == LCFG_LOOK_GB ? EXT_GB_COLS : EXT_PS2_COLS, rows = (cols * h + w / 2) / w;
    if (rows < 1) {
        rows = 1;
    }
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            float r = 0, g = 0, b = 0, u = (x + 0.5f) / (float)w, v = (y + 0.5f) / (float)h;
            int cx = x * cols / w, cy = y * rows / h;
            if (look == LCFG_LOOK_PS2) { /* Nearest je Zelle, RGB565 + Bayer (Zellraster) */
                float thr = ext_bayer(cx, cy);
                int r5, g6, b5;
                ext_pat((cx + 0.5f) / (float)cols, (cy + 0.5f) / (float)rows, &r, &g, &b);
                r5 = ext_q(r, 32, thr);
                g6 = ext_q(g, 64, thr);
                b5 = ext_q(b, 32, thr);
                out[y * w + x] = ((uint32_t)((r5 << 3) | (r5 >> 2)) << 16) | ((uint32_t)((g6 << 2) | (g6 >> 4)) << 8) |
                                 (uint32_t)((b5 << 3) | (b5 >> 2));
                continue;
            }
            if (look == LCFG_LOOK_GB) { /* W673: Zellmittel + Kontur der Nachbarzellen, Abbildung wie der Client */
                static const int kN[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
                float s[3], sn[3], o[3], lnb = 0.0f, ln;
                int k;
                ext_gb_cell(cx, cy, cols, rows, s);
                for (k = 0; k < 4; k++) {
                    ext_gb_cell(cx + kN[k][0], cy + kN[k][1], cols, rows, sn);
                    ln = sb_retro_gb_lum(sn);
                    lnb = ln > lnb ? ln : lnb;
                }
                sb_retro_gb_map(s, lnb, ext_bayer(cx, cy) + 0.5f, o);
                out[y * w + x] = ext_rgb(o[0], o[1], o[2]);
                continue;
            }
            { /* volle Aufloesung, 2x2 ueberabgetastet */
                int k;
                for (k = 0; k < 4; k++) {
                    float r1, g1, b1;
                    ext_pat(u + ((k & 1) ? 0.25f : -0.25f) / (float)w, v + ((k >> 1) ? 0.25f : -0.25f) / (float)h, &r1,
                            &g1, &b1);
                    r += r1 * 0.25f;
                    g += g1 * 0.25f;
                    b += b1 * 0.25f;
                }
            }
            if (look == LCFG_LOOK_VAPOR) { /* Helligkeit -> Verlauf (drei Abschnitte), jede dritte Zeile 18 % dunkler */
                float l = (0.299f * r + 0.587f * g + 0.114f * b) * 3.0f, t, s = (y % 3 == 2) ? 0.82f : 1.0f;
                int i = (int)l;
                i = i < 0 ? 0 : i > 2 ? 2 : i;
                t = l - (float)i;
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                r = (kVap[i][0] + (kVap[i + 1][0] - kVap[i][0]) * t) * s;
                g = (kVap[i][1] + (kVap[i + 1][1] - kVap[i][1]) * t) * s;
                b = (kVap[i][2] + (kVap[i + 1][2] - kVap[i][2]) * t) * s;
            }
            out[y * w + x] = ext_rgb(r, g, b);
        }
    }
}

static uint32_t *g_ext_px[EXT_PV_N];
static int g_ext_w, g_ext_h;

const uint32_t *ext_preview_px(int look, int w, int h)
{
    int i;
    if (look < 0 || look >= EXT_PV_N || w < 8 || h < 8) {
        return NULL;
    }
    if (g_ext_w != w || g_ext_h != h) {
        g_ext_src = pv_motif_px(w * 2, h * 2); /* W681: Testszene in doppelter Aufloesung (Abtastung je Look) */
        g_ext_sw = w * 2;
        g_ext_sh = h * 2;
        for (i = 0; i < EXT_PV_N; i++) {
            free(g_ext_px[i]);
            g_ext_px[i] = (uint32_t *)malloc((size_t)w * h * 4);
            if (g_ext_px[i]) {
                ext_render(g_ext_px[i], w, h, i);
            }
        }
        g_ext_w = w;
        g_ext_h = h;
    }
    return g_ext_px[look];
}

void ext_preview_paint(canvas_t *c, int w, int h, int look, int sel)
{
    const uint32_t *src = ext_preview_px(look, w, h);
    int y;
    if (!src || !c->px || c->w < w || c->h < h) {
        return;
    }
    for (y = 0; y < h; y++) {
        memcpy(c->px + (size_t)y * c->w, src + (size_t)y * w, (size_t)w * 4);
    }
    cv_ring(c, 0, 0, w, h, sel ? C_ACCENT : RGB(70, 77, 90), 255, SX(4), sel ? SX(3) : SX(1));
}
