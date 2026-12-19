/* launcher_intro.c - W639 LAUNCHER-POLISH2: Startanimation des Launchers (Entwurf 0,5 s, laeuft seit 1.12. 1,5 s).
 *
 * Nutzer 30.11.: "0,5 Sekunden coole Ladeanimation, die in die Launcher-Oberflaeche ueberfuehrt (bewegende Teile)".
 * Ablauf (INTRO_MS = 500):
 *   0..220 ms  Aufbau auf dunkler Flaeche: Amber-Scanlinie laeuft von oben nach unten, vier Eckwinkel fahren aus den
 *              Fensterecken zur Wortmarke, "STEELBOUND" wird von links freigelegt (Zeichenabstand zieht sich
 *              zusammen), Amber-Linie waechst aus der Mitte, darunter "GAME PRESERVATION PROJECT".
 *   220..500   "Schotttueren": die Flaeche teilt sich an der Mittelnaht, obere Haelfte faehrt nach oben, untere nach
 *              unten (ease-in-out) und gibt die fertige Oberflaeche frei.
 * Eigene GDI-Zeichnung, keine Spielgrafik, keine Bilder, keine weiteren Abhaengigkeiten.
 *
 * Technik: eigenes, dem Launcher gehoerendes Popup (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, nie aktiv, kein Taskleisten-
 * Eintrag) genau ueber dem Launcher-Fenster. Die Oberflaeche ist darunter schon vollstaendig aufgebaut (gui_fill vor
 * dem Zeigen) - die Animation verzoegert den Start nicht. Die Tueren sind eine schrumpfende Fensterregion: was frei
 * wird, ist die echte Oberflaeche. Ein Kindfenster ginge nicht sauber (die Bedienelemente haben kein WS_CLIPSIBLINGS
 * und malten beim Neuzeichnen ueber die Animation).
 * Ueberspringen: Mausklick auf die Animation oder eine Taste (gui_main verschluckt sie). Aus: --no-intro,
 * Umgebung SB_NO_INTRO=1 oder Windows "Animationseffekte" aus (SPI_GETCLIENTAREAANIMATION). Shots und Selbsttest
 * erreichen den sichtbaren Startweg nie; --ui-shot play --state ready_intro legt die Bildfolge ab (intro_compose).
 *
 * W648 INTRO-PLUS (Nutzer 1.12.: "vor der aktuellen Animation ... in ~0,5 Sekunden aus dem Nichts die Flaeche
 * entstehen lassen"): Vorspann in echter Zeit 0..INTRO_PRE_MS, danach die Animation oben unveraendert.
 *   0..90 ms    leuchtender Punkt in der Fenstermitte
 *   90..250     Punkt zieht sich zur waagrechten Leuchtlinie ueber die volle Breite (CRT-Einschalten)
 *   250..500    die Linie oeffnet sich senkrecht zur vollen Flaeche; innen schon das erste Bild der Animation
 *               (t = 0) mit abklingendem Aufleuchten und Strahlkanten - bei 500 ms bildgleich mit t = 0
 * Technik: Form = Fensterregion des Popups (ausserhalb ist der Desktop zu sehen), das Launcher-Fenster ist waehrend des
 * Vorspanns per DWMWA_CLOAK verborgen (es zeichnet sich darunter normal fertig) und wird beim Uebergang zur Animation
 * sichtbar, waehrend das Popup die volle Flaeche deckt. Laesst sich das Fenster nicht verbergen, entfaellt der
 * Vorspann (sonst stuende die Oberflaeche schon um die Form herum). Zu Beginn der Animation startet der Startsound
 * (launcher_intro_snd.c); Ueberspringen beendet Vorspann, Animation und Ton. */
#include "launcher_gui_int.h"
#include <math.h>

#define INTRO_P1 220      /* Ende des Aufbaus, Beginn der Tueren */
#define INTRO_TIMER 0x639 /* Takt (USER_TIMER_MINIMUM, real ~15,6 ms) */
#define INTRO_BG_TOP RGB(18, 21, 27)
#define INTRO_BG_BOT RGB(8, 10, 13)

static HWND s_win;
static HWND s_owner;
static RECT s_orect;
static ULONGLONG s_t0;   /* 0 = Takt laeuft noch nicht (erst ab dem ersten Timer, nach dem ersten Bild der Oberflaeche) */
static ULONGLONG s_born; /* Sicherheitsgrenze */
static canvas_t s_cv;
static HFONT s_fw, s_fs;
static int s_fdpi;
static int s_pre_ms;  /* W648: Laenge des Vorspanns bei diesem Start (0 = ohne, Launcher nicht verbergbar) */
static int s_cloaked; /* W648: Launcher-Fenster per DWM verborgen */
static int s_main;    /* W648: Hauptteil begonnen (Launcher sichtbar, Ton gestartet) */
static int s_snd;     /* W648: Startsound bei diesem Start */

#define INTRO_DWM_CLOAK 13  /* DWMWA_CLOAK (Windows 8+) */
#define INTRO_DWM_CLOAKED 14 /* DWMWA_CLOAKED */
#define INTRO_HOT RGB(255, 236, 200) /* Kern von Punkt und Linie (warmes Weiss) */

/* ------------------------------------------------------------------ */
/* Hilfen                                                              */
/* ------------------------------------------------------------------ */
static double clamp01(double v)
{
    return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
}

static double e_out(double u) /* kubisch, schnell -> weich */
{
    double v = 1.0 - clamp01(u);
    return 1.0 - v * v * v;
}

static double e_io(double u) /* kubisch ein/aus */
{
    double v;
    u = clamp01(u);
    if (u < 0.5) {
        return 4.0 * u * u * u;
    }
    v = -2.0 * u + 2.0;
    return 1.0 - v * v * v / 2.0;
}

static COLORREF mix(COLORREF a, COLORREF b, double k)
{
    k = clamp01(k);
    return RGB((int)(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * k + 0.5),
               (int)(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * k + 0.5),
               (int)(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * k + 0.5));
}

static void fill(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    RECT r;
    if (w <= 0 || h <= 0) {
        return;
    }
    r.left = x;
    r.top = y;
    r.right = x + w;
    r.bottom = y + h;
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}

static COLORREF bg_at(int y, int h)
{
    return mix(INTRO_BG_TOP, INTRO_BG_BOT, h > 0 ? (double)y / h : 0.0);
}

static void fonts_ensure(void)
{
    if (s_fw && s_fdpi == g_dpi) {
        return;
    }
    if (s_fw) {
        DeleteObject(s_fw);
    }
    if (s_fs) {
        DeleteObject(s_fs);
    }
    s_fw = CreateFontW(-SX(46), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    s_fs = CreateFontW(-SX(12), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    s_fdpi = g_dpi;
}

static void fonts_drop(void)
{
    if (s_fw) {
        DeleteObject(s_fw);
        s_fw = NULL;
    }
    if (s_fs) {
        DeleteObject(s_fs);
        s_fs = NULL;
    }
    s_fdpi = 0;
}

/* Eckwinkel: Ecke (x, y), Arme in Richtung dx/dy (+1/-1) */
static void bracket(HDC dc, int x, int y, int dx, int dy, int len, int th, COLORREF c)
{
    fill(dc, dx > 0 ? x : x - len + 1, dy > 0 ? y : y - th + 1, len, th, c);
    fill(dc, dx > 0 ? x : x - th + 1, dy > 0 ? y : y - len + 1, th, len, c);
}

/* ------------------------------------------------------------------ */
/* Abschaltung                                                         */
/* ------------------------------------------------------------------ */
int intro_reduced_motion(void)
{
    BOOL on = TRUE;
    if (g_intro_force_reduced >= 0) {
        return g_intro_force_reduced;
    }
    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0)) {
        return 0;
    }
    return on ? 0 : 1;
}

int intro_wanted(void)
{
    char t[8];
    if (g_o.no_intro || g_o.shot != 0 || !g_motion_on) { /* W665: Launcher-Schalter "Animations" */
        return 0;
    }
    if (GetEnvironmentVariableA("SB_NO_INTRO", t, sizeof t) > 0 && t[0] == '1') {
        return 0;
    }
    return !intro_reduced_motion();
}

/* ------------------------------------------------------------------ */
/* Bild                                                                */
/* ------------------------------------------------------------------ */
int intro_door_gap(int h, int t_ms)
{
    int half = (h + 1) / 2, g;
    if (t_ms <= INTRO_P1) {
        return 0;
    }
    if (t_ms >= INTRO_MS) {
        return half;
    }
    g = (int)(e_io((double)(t_ms - INTRO_P1) / (INTRO_MS - INTRO_P1)) * half + 0.5);
    return g < 0 ? 0 : (g > half ? half : g);
}

void intro_render(HDC dc, int w, int h, int t_ms)
{
    static const wchar_t kWord[] = L"STEELBOUND";
    static const wchar_t kSub[] = L"GAME PRESERVATION PROJECT";
    int y, half = h / 2, step = SX(3) > 2 ? SX(3) : 3;
    int sp, tw, th, tx, ty, sw, shh, sx, sy, bx0, by0, bx1, by1, len, bt;
    double p, r;
    SIZE sz;
    RECT clip;
    HGDIOBJ of;

    /* Grund: dunkler Verlauf mit feinen Rasterzeilen */
    for (y = 0; y < h; y += 4) {
        fill(dc, 0, y, w, 4, bg_at(y, h));
    }
    for (y = step - 1; y < h; y += step) {
        fill(dc, 0, y, w, 1, mix(bg_at(y, h), RGB(0, 0, 0), 0.35));
    }

    /* Scanlinie (Aufbau): Amber-Band mit Nachleuchten, laeuft einmal ueber die Flaeche */
    if (t_ms < INTRO_P1 + 40) {
        int sy0 = (int)(e_io((double)t_ms / INTRO_P1) * h), k, band = SX(28);
        double fade = 1.0 - clamp01((double)(t_ms - INTRO_P1 + 40) / 80.0);
        for (k = 0; k < band; k++) {
            int yy = sy0 - k;
            if (yy >= 0 && yy < h) {
                fill(dc, 0, yy, w, 1, mix(bg_at(yy, h), C_ACCENT, 0.20 * fade * (1.0 - (double)k / band)));
            }
        }
        if (sy0 >= 0 && sy0 < h) {
            fill(dc, 0, sy0, w, 1, mix(bg_at(sy0, h), C_ACCENT_HI, 0.85 * fade));
        }
    }

    fonts_ensure();
    SetBkMode(dc, TRANSPARENT);

    /* Wortmarke ueber der Naht (obere Tuer), Zeichenabstand zieht sich zusammen */
    of = SelectObject(dc, s_fw);
    sp = SX(20) - (int)((SX(20) - SX(9)) * e_out((double)t_ms / 280.0));
    SetTextCharacterExtra(dc, sp);
    GetTextExtentPoint32W(dc, kWord, (int)(sizeof kWord / sizeof kWord[0]) - 1, &sz);
    tw = sz.cx - sp; /* ohne Abstand nach dem letzten Zeichen */
    th = sz.cy;
    tx = (w - tw) / 2;
    ty = half - SX(22) - th;
    r = e_out((double)(t_ms - 30) / 200.0);
    clip.left = tx;
    clip.top = ty;
    clip.right = tx + (int)(tw * r);
    clip.bottom = ty + th;
    SetTextColor(dc, mix(C_ACCENT_HI, C_TEXT, e_out((double)(t_ms - 120) / 220.0)));
    if (clip.right > clip.left) {
        ExtTextOutW(dc, tx, ty, ETO_CLIPPED, &clip, kWord, (UINT)(sizeof kWord / sizeof kWord[0]) - 1, NULL);
    }
    if (r > 0.0 && r < 1.0) { /* Freilege-Kante */
        fill(dc, clip.right - SX(8), ty + SX(4), SX(8), th - SX(8), mix(bg_at(ty, h), C_ACCENT, 0.30));
        fill(dc, clip.right, ty + SX(2), SX(2), th - SX(4), C_ACCENT_HI);
    }
    SetTextCharacterExtra(dc, 0);

    /* Amber-Linie unter der Wortmarke, waechst aus der Mitte */
    {
        int uw = (int)((tw + SX(24)) * e_out((double)(t_ms - 10) / 230.0));
        fill(dc, (w - uw) / 2, half - SX(14), uw, SX(2), C_ACCENT);
    }

    /* Untertitel unter der Naht (untere Tuer) */
    SelectObject(dc, s_fs);
    SetTextCharacterExtra(dc, SX(5));
    GetTextExtentPoint32W(dc, kSub, (int)(sizeof kSub / sizeof kSub[0]) - 1, &sz);
    sw = sz.cx - SX(5);
    shh = sz.cy;
    sx = (w - sw) / 2;
    sy = half + SX(16);
    SetTextColor(dc, mix(bg_at(sy, h), C_DIM, e_out((double)(t_ms - 130) / 200.0)));
    TextOutW(dc, sx, sy, kSub, (int)(sizeof kSub / sizeof kSub[0]) - 1);
    SetTextCharacterExtra(dc, 0);
    SelectObject(dc, of);

    /* Eckwinkel: aus den Fensterecken zur Wortmarke */
    bx0 = (tx < sx ? tx : sx) - SX(34);
    bx1 = (tx + tw > sx + sw ? tx + tw : sx + sw) + SX(34);
    by0 = ty - SX(20);
    by1 = sy + shh + SX(18);
    p = e_out((double)t_ms / 260.0);
    len = SX(26);
    bt = SX(2);
    {
        int m = SX(18);
        COLORREF c = mix(C_ACCENT_LO, C_ACCENT, p);
        int x0 = m + (int)((bx0 - m) * p), y0 = m + (int)((by0 - m) * p);
        int x1 = (w - 1 - m) + (int)((bx1 - (w - 1 - m)) * p), y1 = (h - 1 - m) + (int)((by1 - (h - 1 - m)) * p);
        bracket(dc, x0, y0, 1, 1, len, bt, c);
        bracket(dc, x1, y0, -1, 1, len, bt, c);
        bracket(dc, x0, y1, 1, -1, len, bt, c);
        bracket(dc, x1, y1, -1, -1, len, bt, c);
    }

    /* Naht der Schotttueren: leuchtet kurz vor dem Oeffnen auf, faehrt mit den Tuerkanten auseinander */
    if (t_ms > INTRO_P1 - 40) {
        double k = clamp01((double)(t_ms - (INTRO_P1 - 40)) / 40.0);
        int e = SX(3), x;
        fill(dc, 0, half - e, w, e, mix(bg_at(half, h), C_ACCENT_LO, k));
        fill(dc, 0, half, w, e, mix(bg_at(half, h), C_ACCENT_LO, k));
        fill(dc, 0, half - 1, w, 2, mix(bg_at(half, h), C_ACCENT_HI, k));
        for (x = SX(24); x < w - SX(24); x += SX(56)) { /* Verriegelungen */
            fill(dc, x, half - e - SX(3), SX(18), SX(3), mix(bg_at(half, h), C_ACCENT, k * 0.8));
            fill(dc, x + SX(28), half + e, SX(18), SX(3), mix(bg_at(half, h), C_ACCENT, k * 0.8));
        }
    }
}

/* Tueren: obere Haelfte um gap nach oben, untere um gap nach unten (Quelle = geschlossenes Bild) */
static void doors_blit(HDC dst, HDC src, int w, int h, int gap)
{
    int half = h / 2;
    if (half - gap > 0) {
        BitBlt(dst, 0, 0, w, half - gap, src, 0, gap, SRCCOPY);
    }
    if (h - (half + gap) > 0) {
        BitBlt(dst, 0, half + gap, w, h - (half + gap), src, 0, half, SRCCOPY);
    }
}

int intro_compose(canvas_t *ui, int t_ms)
{
    canvas_t c;
    int gap;
    if (!ui || !ui->dc || ui->w <= 0 || ui->h <= 0) {
        return 1;
    }
    memset(&c, 0, sizeof c);
    if (!cv_make(&c, ui->w, ui->h)) {
        return 1;
    }
    intro_render(c.dc, c.w, c.h, t_ms);
    gap = intro_door_gap(c.h, t_ms);
    doors_blit(ui->dc, c.dc, c.w, c.h, gap);
    GdiFlush();
    cv_free(&c);
    fonts_drop();
    return 0;
}

/* ------------------------------------------------------------------ */
/* W648: Vorspann (Rechteck spannt sich auf)                           */
/* ------------------------------------------------------------------ */
int intro_pre_shape(int w, int h, int p_ms, RECT *r)
{
    int cx = w / 2, cy = h / 2, d = SX(20), lh = SX(4) > 3 ? SX(4) : 4, ew, eh;
    SetRectEmpty(r);
    if (w <= 0 || h <= 0 || p_ms <= 0) {
        return 0;
    }
    if (p_ms >= INTRO_PRE_MS) {
        SetRect(r, 0, 0, w, h);
        return 2;
    }
    if (p_ms < INTRO_PRE_LINE) {
        if (p_ms < INTRO_PRE_DOT) { /* Punkt waechst */
            ew = eh = (int)(d * e_out((double)p_ms / INTRO_PRE_DOT) + 0.5);
        } else { /* Punkt -> Linie: breiter bis zur vollen Breite, flacher bis zur Linienstaerke */
            double u = (double)(p_ms - INTRO_PRE_DOT) / (INTRO_PRE_LINE - INTRO_PRE_DOT);
            ew = d + (int)((w - d) * e_io(u) + 0.5);
            eh = d - (int)((d - lh) * e_out(u * 2.5) + 0.5);
        }
        if (ew < 2 || eh < 2) {
            return 0;
        }
        SetRect(r, cx - ew / 2, cy - eh / 2, cx - ew / 2 + ew, cy - eh / 2 + eh);
        return 1;
    }
    { /* Linie oeffnet sich senkrecht zur Flaeche */
        double u = (double)(p_ms - INTRO_PRE_LINE) / (INTRO_PRE_MS - INTRO_PRE_LINE);
        int oh = lh + (int)((h - lh) * e_out(u) + 0.5), top;
        oh = oh > h ? h : oh;
        top = cy - oh / 2;
        top = top < 0 ? 0 : (top + oh > h ? h - oh : top);
        SetRect(r, 0, top, w, top + oh);
        return 2;
    }
}

/* Form des Vorspanns als Fensterregion (mit den runden Ecken des Launcher-Fensters wie intro_region) */
static HRGN pre_rgn(int w, int h, int p_ms)
{
    RECT r;
    int k = intro_pre_shape(w, h, p_ms, &r);
    HRGN s, rr;
    if (k == 0) {
        return CreateRectRgn(0, 0, 0, 0);
    }
    s = k == 1 ? CreateEllipticRgn(r.left, r.top, r.right + 1, r.bottom + 1) : CreateRectRgn(r.left, r.top, r.right, r.bottom);
    rr = CreateRoundRectRgn(0, 0, w + 1, h + 1, SX(16), SX(16));
    if (s && rr) {
        CombineRgn(s, s, rr, RGN_AND);
    }
    if (rr) {
        DeleteObject(rr);
    }
    return s;
}

void intro_pre_render(canvas_t *cv, int p_ms)
{
    RECT r;
    int w = cv->w, h = cv->h, k = intro_pre_shape(w, h, p_ms, &r);
    HDC dc = cv->dc;
    if (k == 2) { /* Flaeche: erstes Bild der Animation, Aufleuchten an der Mittellinie klingt ab, Strahlkanten */
        double u = clamp01((double)(p_ms - INTRO_PRE_LINE) / (INTRO_PRE_MS - INTRO_PRE_LINE)), fl = (1.0 - u) * (1.0 - u);
        intro_render(dc, w, h, 0);
        GdiFlush();
        if (fl > 0.0) { /* Strahl: an der Mittellinie heiss, nach aussen Amber, klingt mit dem Oeffnen ab */
            int y, x, half = h / 2;
            double hh = (r.bottom - r.top) * 0.5 + 1.0;
            for (y = r.top; y < r.bottom; y++) {
                double dd = fabs(y + 0.5 - half) / hh, kk, q;
                uint32_t *row = cv->px + (size_t)y * w;
                COLORREF tc;
                int tr, tg, tb;
                dd = dd > 1.0 ? 1.0 : dd;
                q = (1.0 - dd) * (1.0 - dd);
                kk = fl * (0.80 * q * (1.0 - dd) + 0.10);
                if (kk < 0.004) {
                    continue;
                }
                kk = kk > 0.95 ? 0.95 : kk;
                tc = mix(C_ACCENT, INTRO_HOT, q * q);
                tr = GetRValue(tc);
                tg = GetGValue(tc);
                tb = GetBValue(tc);
                for (x = 0; x < w; x++) {
                    uint32_t p = row[x];
                    int pr = (p >> 16) & 255, pg = (p >> 8) & 255, pb = p & 255;
                    pr += (int)((tr - pr) * kk + 0.5);
                    pg += (int)((tg - pg) * kk + 0.5);
                    pb += (int)((tb - pb) * kk + 0.5);
                    row[x] = ((uint32_t)pr << 16) | ((uint32_t)pg << 8) | (uint32_t)pb;
                }
            }
            { /* Strahlkanten oben/unten an der Oeffnung */
                int e = SX(2) > 1 ? SX(2) : 2;
                double ke = 0.9 * (1.0 - u); /* klingt bis 500 ms auf 0 ab (Uebergang bildgleich) */
                fill(dc, 0, r.top, w, e, mix(bg_at(r.top, h), C_ACCENT_HI, ke));
                fill(dc, 0, r.bottom - e, w, e, mix(bg_at(r.bottom - e, h), C_ACCENT_HI, ke));
            }
        }
        GdiFlush(); /* Aufrufer lesen ggf. die Pixel direkt */
        return;
    }
    /* Punkt / Linie: Amber, nach innen bis zum heissen Kern (konzentrische Ellipsen; nur die Form ist sichtbar) */
    fill(dc, 0, 0, w, h, C_ACCENT);
    if (k == 1) {
        int ew = r.right - r.left, eh = r.bottom - r.top, i;
        HGDIOBJ ob = SelectObject(dc, GetStockObject(DC_BRUSH)), op = SelectObject(dc, GetStockObject(NULL_PEN));
        for (i = 1; i <= 5; i++) {
            int cw = ew * (6 - i) / 6, ch = eh * (6 - i) / 6;
            cw = cw < 1 ? 1 : cw;
            ch = ch < 1 ? 1 : ch;
            SetDCBrushColor(dc, mix(C_ACCENT_HI, INTRO_HOT, i / 5.0));
            Ellipse(dc, r.left + (ew - cw) / 2, r.top + (eh - ch) / 2, r.left + (ew - cw) / 2 + cw + 1,
                    r.top + (eh - ch) / 2 + ch + 1);
        }
        SelectObject(dc, op);
        SelectObject(dc, ob);
    }
    GdiFlush();
}

/* Shot: Vorspann ueber einem Platzhalter fuer den Desktop (neutrales Schachbrett, "aus dem Nichts");
 * W954: g_intro_shot_black = 1 (nur Bildfolge ready_intro60 fuer Videos) -> schwarz statt Schachbrett */
int g_intro_shot_black;
int intro_pre_compose(canvas_t *ui, int p_ms)
{
    canvas_t c;
    HRGN rg;
    int x, y;
    if (!ui || !ui->dc || !ui->px || ui->w <= 0 || ui->h <= 0) {
        return 1;
    }
    for (y = 0; y < ui->h; y++) {
        for (x = 0; x < ui->w; x++) {
            ui->px[(size_t)y * ui->w + x] = g_intro_shot_black ? 0u
                                                               : (((x >> 4) + (y >> 4)) & 1) ? 0x585C62u : 0x6A6E74u;
        }
    }
    memset(&c, 0, sizeof c);
    if (!cv_make(&c, ui->w, ui->h)) {
        return 1;
    }
    intro_pre_render(&c, p_ms);
    rg = pre_rgn(ui->w, ui->h, p_ms);
    if (rg) {
        SelectClipRgn(ui->dc, rg);
        BitBlt(ui->dc, 0, 0, ui->w, ui->h, c.dc, 0, 0, SRCCOPY);
        SelectClipRgn(ui->dc, NULL);
        DeleteObject(rg);
    }
    GdiFlush();
    cv_free(&c);
    fonts_drop();
    return rg ? 0 : 1;
}

/* ------------------------------------------------------------------ */
/* Fenster                                                             */
/* ------------------------------------------------------------------ */
/* Nutzer 1.12.: Animation "eine ganze Sekunde oder sogar 1,5 Sekunden" - die Zeichnung bleibt in Entwurfszeit
 * 0..INTRO_MS (Selbsttests, Bildfolge unveraendert), die echte Laufzeit wird auf INTRO_REAL_MS gedehnt (INTRO_REAL_MS in launcher_gui_int.h). */
static void intro_end(int ring_out);

static int intro_e(void) /* W648: echte Zeit seit Beginn (Vorspann + Hauptteil) */
{
    return s_t0 ? (int)(GetTickCount64() - s_t0) : 0;
}

static int intro_t(void) /* Entwurfszeit des Hauptteils (0 waehrend des Vorspanns) */
{
    int e = intro_e() - s_pre_ms;
    return e > 0 ? (int)((ULONGLONG)e * INTRO_MS / INTRO_REAL_MS) : 0;
}

static void owner_cloak(int on) /* W648: Launcher-Fenster waehrend des Vorspanns verbergen */
{
    BOOL v = on ? TRUE : FALSE;
    if (!s_owner || !IsWindow(s_owner)) {
        s_cloaked = 0;
        return;
    }
    if (on) {
        s_cloaked = SUCCEEDED(DwmSetWindowAttribute(s_owner, INTRO_DWM_CLOAK, &v, sizeof v)) ? 1 : 0;
    } else if (s_cloaked) {
        DwmSetWindowAttribute(s_owner, INTRO_DWM_CLOAK, &v, sizeof v);
        s_cloaked = 0;
    }
}

int intro_owner_cloaked(void)
{
    DWORD v = 0;
    if (!s_owner || !IsWindow(s_owner) ||
        FAILED(DwmGetWindowAttribute(s_owner, INTRO_DWM_CLOAKED, &v, sizeof v))) {
        return 0;
    }
    return v != 0;
}

int intro_in_pre(void)
{
    return s_win != NULL && !s_main && s_pre_ms > 0;
}

static void pre_region(int w, int h, int p_ms)
{
    HRGN rg = pre_rgn(w, h, p_ms);
    if (rg && !SetWindowRgn(s_win, rg, TRUE)) {
        DeleteObject(rg);
    }
}

static void intro_region(int w, int h, int gap)
{
    HRGN rr = CreateRoundRectRgn(0, 0, w + 1, h + 1, SX(16), SX(16)); /* Ecken wie das Launcher-Fenster (Win11) */
    if (gap > 0 && rr) {
        int half = h / 2;
        HRGN a = CreateRectRgn(0, 0, w, half - gap > 0 ? half - gap : 0);
        HRGN b = CreateRectRgn(0, half + gap < h ? half + gap : h, w, h);
        if (a && b) {
            CombineRgn(a, a, b, RGN_OR);
            CombineRgn(rr, rr, a, RGN_AND);
        }
        if (a) {
            DeleteObject(a);
        }
        if (b) {
            DeleteObject(b);
        }
    }
    if (rr && !SetWindowRgn(s_win, rr, TRUE)) {
        DeleteObject(rr);
    }
}

static void intro_tick(void)
{
    RECT r;
    int w, h, e;
    if (!s_win) {
        return;
    }
    if (!s_t0) {
        s_t0 = GetTickCount64(); /* erster Takt: die Oberflaeche darunter ist gezeichnet, ab jetzt laeuft die Zeit */
    }
    e = intro_e();
    if (e >= s_pre_ms + INTRO_REAL_MS) {
        intro_end(1); /* von selbst zu Ende: der Startsound (kuerzer als die Animation) klingt aus */
        return;
    }
    if (GetTickCount64() - s_born > (ULONGLONG)s_pre_ms + INTRO_REAL_MS + 2500 || !s_owner || !IsWindow(s_owner) ||
        !IsWindowVisible(s_owner) || IsIconic(s_owner)) {
        intro_skip();
        return;
    }
    GetWindowRect(s_owner, &r);
    w = r.right - r.left;
    h = r.bottom - r.top;
    if (!EqualRect(&r, &s_orect)) { /* Fenster verschoben/vergroessert: mitgehen */
        s_orect = r;
        SetWindowPos(s_win, NULL, r.left, r.top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (e < s_pre_ms) { /* W648: Vorspann */
        pre_region(w, h, e);
    } else {
        intro_region(w, h, intro_door_gap(h, intro_t()));
        if (!s_main) { /* W648: Uebergang - erst das volle Bild, dann den Launcher zeigen und den Ton starten */
            s_main = 1;
            InvalidateRect(s_win, NULL, FALSE);
            UpdateWindow(s_win);
            owner_cloak(0);
            if (s_snd) {
                intro_snd_start();
            }
        }
    }
    InvalidateRect(s_win, NULL, FALSE);
    UpdateWindow(s_win);
}

static void intro_paint(HWND hw)
{
    PAINTSTRUCT ps;
    RECT cr;
    HDC dc = BeginPaint(hw, &ps);
    int e = intro_e(), t = intro_t();
    GetClientRect(hw, &cr);
    if (cr.right > 0 && cr.bottom > 0 && cv_make(&s_cv, cr.right, cr.bottom)) {
        if (e < s_pre_ms) { /* W648: Vorspann (sichtbar nur in der Form = Fensterregion) */
            intro_pre_render(&s_cv, e);
            BitBlt(dc, 0, 0, cr.right, cr.bottom, s_cv.dc, 0, 0, SRCCOPY);
        } else {
            intro_render(s_cv.dc, cr.right, cr.bottom, t);
            GdiFlush();
            doors_blit(dc, s_cv.dc, cr.right, cr.bottom, intro_door_gap(cr.bottom, t));
        }
    }
    EndPaint(hw, &ps);
}

static LRESULT CALLBACK intro_proc(HWND hw, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT:
        intro_paint(hw);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE; /* nie aktivieren (Fokus bleibt im Launcher) */
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN:
        intro_skip(); /* Klick ueberspringt (und loest im Launcher nichts aus) */
        return 0;
    case WM_TIMER:
        if (wp == INTRO_TIMER) {
            intro_tick();
        }
        return 0;
    case WM_DESTROY:
        if (s_win == hw) {
            s_win = NULL;
        }
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hw, msg, wp, lp);
}

int intro_begin(HWND owner)
{
    static ATOM cls;
    RECT r;
    int w, h;
    if (s_win) {
        return 1;
    }
    if (!owner || !IsWindow(owner)) {
        return 0;
    }
    if (!cls) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = intro_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"SbLauncherIntro";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        cls = RegisterClassW(&wc);
        if (!cls) {
            return 0;
        }
    }
    GetWindowRect(owner, &r);
    w = r.right - r.left;
    h = r.bottom - r.top;
    if (w <= 0 || h <= 0) {
        return 0;
    }
    s_owner = owner;
    s_orect = r;
    s_t0 = 0;
    s_born = GetTickCount64();
    s_main = 0;
    s_pre_ms = 0;
    s_cloaked = 0;
    s_win = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"SbLauncherIntro", L"", WS_POPUP, r.left, r.top, w,
                            h, owner, NULL, GetModuleHandleW(NULL), NULL);
    if (!s_win) {
        return 0;
    }
    /* W648: Vorspann nur, wenn sich das Launcher-Fenster so lange verbergen laesst; Ton vorab erzeugen (der Uebergang
     * zur Animation startet ihn nur noch) */
    owner_cloak(1);
    s_pre_ms = s_cloaked ? INTRO_PRE_MS : 0;
    s_snd = intro_snd_wanted() && intro_snd_prepare();
    if (s_pre_ms) {
        pre_region(w, h, 0); /* noch nichts zu sehen */
    } else {
        intro_region(w, h, 0);
    }
    { /* Fenster-Einblendung von Windows aus (sonst waechst das Launcher-Fenster unter der schon vollen Animation
       * auf); nach dem Ende wieder an (Minimieren/Wiederherstellen wie gewohnt) */
        BOOL off = TRUE;
        DwmSetWindowAttribute(owner, 3 /* DWMWA_TRANSITIONS_FORCEDISABLED */, &off, sizeof off);
        DwmSetWindowAttribute(s_win, 3, &off, sizeof off);
    }
    SetTimer(s_win, INTRO_TIMER, USER_TIMER_MINIMUM, NULL);
    ShowWindow(s_win, SW_SHOWNOACTIVATE);
    UpdateWindow(s_win);
    return 1;
}

int intro_active(void)
{
    return s_win != NULL;
}

HWND intro_hwnd(void)
{
    return s_win;
}

void intro_skip(void)
{
    intro_end(0);
}

/* Ende: ring_out = 1 nur beim natuerlichen Ende (Ton laeuft aus), sonst (Klick/Taste, Fenster weg) Ton sofort aus */
static void intro_end(int ring_out)
{
    HWND w = s_win;
    if (w) {
        BOOL on = FALSE;
        s_win = NULL;
        KillTimer(w, INTRO_TIMER);
        owner_cloak(0); /* W648: Launcher zeigen, bevor das Popup verschwindet (Ueberspringen im Vorspann) */
        DestroyWindow(w);
        if (s_owner && IsWindow(s_owner)) {
            DwmSetWindowAttribute(s_owner, 3 /* DWMWA_TRANSITIONS_FORCEDISABLED */, &on, sizeof on);
        }
    }
    owner_cloak(0);
    if (w && !ring_out) {
        intro_snd_stop(); /* W648: Ueberspringen beendet auch den Startsound */
    }
    s_snd = 0;
    s_main = 0;
    cv_free(&s_cv);
    fonts_drop();
    s_t0 = 0;
}
