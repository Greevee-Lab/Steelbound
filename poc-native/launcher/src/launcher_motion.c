/* launcher_motion.c - W665 LAUNCHER-MOTION: Ausfahr- und Wechselanimationen des Launchers.
 *
 * Nutzer 1.12.: "eine Ausfahranimation so cool wie beim Starten, wenn ein Menue Unterpunkte hat - genauso ein Wechsel
 * von LoC -> SB oder Optionen." Stil wie die Startanimation (W639/W648): Amber-Akzent, mechanisch, kurz.
 *
 * 1. Unterpunkte der Seitenleiste (Display, Graphics, Packs, Multiplayer): fahren in MOTION_NAV_MS unter dem
 *    Elternpunkt heraus (rollen von oben aus dem Elternpunkt, die folgenden Hauptpunkte ruecken mit), die
 *    Fuehrungslinie leuchtet dabei kurz amber auf; beim Schliessen rollen sie zurueck. Technik: die Unterpunkte sind
 *    eigene (owner-drawn) Fenster - sie werden je Bild an die Zwischenlage gesetzt und oben abgeschnitten
 *    (uictl_t.cut, draw_item zeichnet den Punkt voll und zeigt nur den sichtbaren Teil). Keine Ueberlappung, kein
 *    Neuaufbau, Klicks treffen jederzeit die echten Punkte.
 * 2. Wechsel der Seite rechts (Seite, Unterseite, Bereich Optionen/steelnet) und Spielwechsel SB <-> LoC: ein eigenes,
 *    dem Launcher gehoerendes Popup (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, nie
 *    aktiv, mausdurchlaessig) liegt genau ueber der Client-Flaeche. Vor dem Wechsel zeigt es das alte Bild (GDI-Kopie
 *    des Fensters), darunter baut sich die neue Seite wie bisher in einem Zug auf (W641-Tempo, kein Flackern sichtbar),
 *    danach wischt eine Amber-Scanlinie das alte Bild weg: Seiten senkrecht von oben, Spielwechsel waagrecht in
 *    Richtung des gewaehlten Reiters, dazu gleitet der Balken unter dem Spielnamen vom alten zum neuen Reiter.
 *    Was frei wird, ist die echte Oberflaeche - Eingaben wirken sofort (das Popup laesst die Maus durch).
 * Aus: Windows "Animationseffekte" aus (SPI_GETCLIENTAREAANIMATION), Launcher-Schalter Interface > Launcher
 * "Animations" (launcher_ui.cfg animations=0, gilt auch fuer die Startanimation). Shots und Selbsttest laufen ohne
 * Animation (g_o.shot), der Selbsttest kann sie gezielt einschalten (g_motion_force). */
#include "launcher_gui_int.h"

#define MOTION_TIMER 0x665
#define MOTION_TICK_MS 10

int g_motion_on = 1;
int g_motion_force = -1;
double g_motion_clock = -1.0; /* Bildfolge/Selbsttest: feste Uhr in ms (> 0), sonst echte Zeit */

/* ------------------------------------------------------------------ */
/* Zeit, Kurven                                                        */
/* ------------------------------------------------------------------ */
static double now_ms(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (g_motion_clock > 0.0) {
        return g_motion_clock;
    }
    if (!f.QuadPart) {
        QueryPerformanceFrequency(&f);
    }
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

static double clamp01(double v)
{
    return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
}

static double e_out(double u) /* kubisch, schnell -> weich (wie die Startanimation) */
{
    double v = 1.0 - clamp01(u);
    return 1.0 - v * v * v;
}

static double e_io(double u)
{
    double v;
    u = clamp01(u);
    if (u < 0.5) {
        return 4.0 * u * u * u;
    }
    v = -2.0 * u + 2.0;
    return 1.0 - v * v * v / 2.0;
}

int motion_enabled(void)
{
    if (g_motion_force >= 0) {
        return g_motion_force;
    }
    if (gui_offscreen() || !g_motion_on || !g_hwnd || intro_reduced_motion()) {
        return 0;
    }
    return IsWindowVisible(g_hwnd) && !IsIconic(g_hwnd) && !intro_active();
}

static void timer_on(void)
{
    if (g_hwnd) {
        SetTimer(g_hwnd, MOTION_TIMER, MOTION_TICK_MS, NULL);
    }
}

/* ------------------------------------------------------------------ */
/* 1. Unterpunkte der Seitenleiste                                     */
/* ------------------------------------------------------------------ */
typedef struct {
    int tgt;      /* Ziel 0/1 (zuletzt gemeldet) */
    double from;  /* Anteil bei Beginn */
    double t0;    /* Beginn (0 = ruht) */
    double val;   /* zuletzt gelieferter Anteil */
    int opening;  /* laeuft auf (Leuchten der Fuehrungslinie) */
} navg_t;
static navg_t s_ng[NG_N];
static int s_nav_snap;

static int nav_running(void)
{
    int g;
    for (g = 0; g < NG_N; g++) {
        if (s_ng[g].t0 > 0.0) {
            return 1;
        }
    }
    return 0;
}

double motion_nav_frac(int g, int target)
{
    navg_t *n;
    if (g < 0 || g >= NG_N) {
        return target ? 1.0 : 0.0;
    }
    n = &s_ng[g];
    target = target ? 1 : 0;
    if (target != n->tgt) {
        n->tgt = target;
        if (!s_nav_snap && motion_enabled()) {
            n->from = n->val;
            n->t0 = now_ms();
            n->opening = target;
            timer_on();
        } else {
            n->t0 = 0.0;
        }
    }
    if (n->t0 > 0.0) {
        double u = (now_ms() - n->t0) / MOTION_NAV_MS;
        if (u >= 1.0 || !motion_enabled()) {
            n->t0 = 0.0;
        } else {
            n->val = n->from + (n->tgt - n->from) * e_out(u);
            return n->val;
        }
    }
    n->val = n->tgt;
    return n->val;
}

int motion_nav_glow(int g)
{
    const navg_t *n;
    double u;
    if (g < 0 || g >= NG_N) {
        return 0;
    }
    n = &s_ng[g];
    if (n->t0 <= 0.0 || !n->opening) {
        return 0;
    }
    u = clamp01((now_ms() - n->t0) / MOTION_NAV_MS);
    return (int)(255.0 * (1.0 - u) + 0.5);
}

int motion_nav_running(int g)
{
    return g >= 0 && g < NG_N && s_ng[g].t0 > 0.0;
}

int motion_nav_visible(int g)
{
    return g >= 0 && g < NG_N && s_ng[g].t0 > 0.0 && s_ng[g].val > 0.0;
}

void motion_nav_snap(int on)
{
    s_nav_snap = on;
}

int motion_nav_group(int id)
{
    if (id == ID_NAVSUB_MATCH || id == ID_NAVSUB_NET || id == ID_NAVSUB_LOBBY || id == ID_NAVSUB_ACC) {
        return NG_MP;
    }
    if (id >= ID_NAVSUB_GFX0 && id < ID_NAVSUB_GFX0 + GFX_NTAB) {
        return NG_GFX;
    }
    if (id >= ID_NAVSUB_DISP0 && id < ID_NAVSUB_DISP0 + DISP_NTAB) {
        return NG_DISP;
    }
    if (id >= ID_NAVSUB_MOD0 && id < ID_NAVSUB_MOD0 + MOD_NTAB) {
        return NG_MOD;
    }
    if (id >= ID_NAVSUB_CTL0 && id < ID_NAVSUB_CTL0 + CTL_NTAB) { /* W882 */
        return NG_CTL;
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* 2. Wechsel (Popup ueber der Client-Flaeche)                         */
/* ------------------------------------------------------------------ */
/* Ablauf: vor dem Befehl legt sich ueber die Flaeche, die wechseln wird, der leere Grund des Launchers (g_base: Hintergrund,
 * Leisten-/Kopf-/Fussband, ohne Karten und Bedienelemente) - die alte Seite verschwindet sofort, darunter baut sich die
 * neue in einem Zug auf (Zwischenstaende unsichtbar). Danach faehrt eine Amber-Scanlinie ueber die Flaeche und gibt die
 * echte neue Seite frei (Seite/Bereich senkrecht von oben, Spiel waagrecht in Richtung des gewaehlten Reiters).
 * Kein Fensterbild noetig (GDI-Lesen aus dem Fenster liefert unter DWM nicht zuverlaessig den aktuellen Stand). */
typedef struct {
    int game, area, page, gfx, disp, pk, mp, ctl; /* W882: + ctl */
} mstate_t;

static HWND s_win;
static canvas_t s_fb;    /* Bild des Popups (vormultipliziertes Alpha) */
static canvas_t s_base;  /* Grund (Kopie von g_base bei Beginn; Selbsttest: eigenes Bild) */
static int s_cw, s_ch;   /* Client-Groesse bei Beginn */
static int s_kind;       /* MW_* (laufender Wechsel), MW_NONE = Vorhang vor dem Wechsel bzw. ruht */
static int s_shown;      /* Popup sichtbar */
static double s_t0;
static int s_dur;
static RECT s_wr;        /* Flaeche (Client-Pixel): vor dem Wechsel Vorhang, danach Scanlinie */
static int s_dir;        /* MW_GAME: +1 = nach rechts (zu LoC), -1 = nach links */
static int s_bar;        /* Balken gleitet */
static RECT s_bar0, s_bar1; /* Balken alt/neu (Client-Pixel) */
static mstate_t s_before;
static int s_pending;    /* motion_cmd_begin hat den Vorhang gezeigt, Ende steht aus */

static void state_now(mstate_t *s)
{
    s->game = g_game;
    s->area = hub_area_of(g_page);
    s->page = g_page;
    s->gfx = g_page == P_GFX ? g_gfx_tab : -1;
    s->disp = g_page == P_DISPLAY ? g_disp_tab : -1;
    s->pk = g_page == P_MODS ? g_mod_tab : -1; /* W894: Unterpunkte von Mods (vorher Packs) */
    s->ctl = g_page == P_CTRL ? g_ctl_tab : -1;
    s->mp = g_game == LGAME_LOC && g_page == P_LNET ? mp_sub_cur() : -1;
}

static LRESULT CALLBACK motion_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    if (m == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static int win_make(void)
{
    static int reg;
    if (s_win) {
        return 1;
    }
    if (!reg) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = motion_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"SbLauncherMotion";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        if (!RegisterClassW(&wc)) {
            return 0;
        }
        reg = 1;
    }
    s_win = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                            L"SbLauncherMotion", L"", WS_POPUP, 0, 0, 1, 1, g_hwnd, NULL, GetModuleHandleW(NULL),
                            NULL);
    return s_win != NULL;
}

static void win_hide(void)
{
    if (s_win && s_shown) {
        ShowWindow(s_win, SW_HIDE);
    }
    s_shown = 0;
    s_kind = MW_NONE;
    s_pending = 0;
}

static uint32_t pm(COLORREF c, int a) /* vormultipliziert, BGRA */
{
    uint32_t r = (uint32_t)GetRValue(c) * (uint32_t)a / 255u, g = (uint32_t)GetGValue(c) * (uint32_t)a / 255u;
    uint32_t b = (uint32_t)GetBValue(c) * (uint32_t)a / 255u;
    return ((uint32_t)a << 24) | (r << 16) | (g << 8) | b;
}

/* Abgerundete Fensterecken (Win11, wie das Launcher-Fenster: Durchmesser SX(16)) freilassen */
static void corners(canvas_t *c)
{
    int r = SX(8), y, x;
    for (y = 0; y < r && y < c->h; y++) {
        for (x = 0; x < r && x < c->w; x++) {
            int dx = r - x, dy = r - y;
            if (dx * dx + dy * dy > r * r) {
                c->px[(size_t)y * c->w + x] = 0;
                c->px[(size_t)y * c->w + (c->w - 1 - x)] = 0;
                c->px[(size_t)(c->h - 1 - y) * c->w + x] = 0;
                c->px[(size_t)(c->h - 1 - y) * c->w + (c->w - 1 - x)] = 0;
            }
        }
    }
}

/* Bild des Popups bei Fortschritt u (0..1) in s_fb. kind = MW_NONE: Vorhang deckt s_wr (vor/waehrend des Wechsels). */
void motion_frame(int kind, double u)
{
    int w = s_fb.w, h = s_fb.h, x, y;
    int glow = SX(30) < 6 ? 6 : SX(30), line = SX(2) < 2 ? 2 : SX(2);
    uint32_t hot = pm(C_ACCENT_HI, 255);
    RECT r = s_wr;
    if (!s_fb.px || !s_base.px || s_base.w != w || s_base.h != h) {
        return;
    }
    memset(s_fb.px, 0, (size_t)w * (size_t)h * 4);
    if (r.left < 0) r.left = 0;
    if (r.top < 0) r.top = 0;
    if (r.right > w) r.right = w;
    if (r.bottom > h) r.bottom = h;
    if (kind == MW_NONE) {
        for (y = r.top; y < r.bottom; y++) {
            uint32_t *d = s_fb.px + (size_t)y * w, *b = s_base.px + (size_t)y * w;
            for (x = r.left; x < r.right; x++) {
                d[x] = b[x] | 0xFF000000u;
            }
        }
    } else if (kind == MW_GAME) { /* waagrecht in Richtung des neuen Reiters */
        int span = r.right - r.left, pos = (int)(e_out(u) * (span + glow + line) + 0.5);
        for (y = r.top; y < r.bottom; y++) {
            uint32_t *d = s_fb.px + (size_t)y * w, *b = s_base.px + (size_t)y * w;
            for (x = r.left; x < r.right; x++) {
                int q = s_dir > 0 ? x - r.left : r.right - 1 - x; /* Abstand von der Startkante */
                if (q >= pos) {
                    d[x] = b[x] | 0xFF000000u; /* noch Vorhang */
                } else if (q >= pos - line) {
                    d[x] = hot;
                } else if (q >= pos - line - glow) {
                    double f = (double)(q - (pos - line - glow)) / glow;
                    d[x] = pm(C_ACCENT, (int)(110.0 * f * f));
                }
            }
        }
    } else { /* Seite/Bereich: Scanlinie senkrecht von oben (wie im Startbild) */
        int span = r.bottom - r.top, pos = (int)(e_out(u) * (span + glow + line) + 0.5);
        for (y = r.top; y < r.bottom; y++) {
            uint32_t *d = s_fb.px + (size_t)y * w, *b = s_base.px + (size_t)y * w;
            int q = y - r.top;
            if (q >= pos) {
                for (x = r.left; x < r.right; x++) {
                    d[x] = b[x] | 0xFF000000u;
                }
            } else if (q >= pos - line) {
                for (x = r.left; x < r.right; x++) {
                    d[x] = hot;
                }
            } else if (q >= pos - line - glow) {
                double f = (double)(q - (pos - line - glow)) / glow;
                uint32_t g = pm(C_ACCENT, (int)(100.0 * f * f));
                for (x = r.left; x < r.right; x++) {
                    d[x] = g;
                }
            }
        }
    }
    if (kind == MW_GAME && s_bar) { /* Balken unter dem Spielnamen gleitet vom alten zum neuen Reiter */
        double e = e_io(u);
        int x0 = s_bar0.left + (int)((s_bar1.left - s_bar0.left) * e + (s_bar1.left > s_bar0.left ? 0.5 : -0.5));
        int bw0 = s_bar0.right - s_bar0.left, bw1 = s_bar1.right - s_bar1.left;
        int bw = bw0 + (int)((bw1 - bw0) * e + 0.5);
        int sx0 = s_bar0.left < s_bar1.left ? s_bar0.left : s_bar1.left;
        int sx1 = s_bar0.right > s_bar1.right ? s_bar0.right : s_bar1.right;
        uint32_t acc = pm(C_ACCENT, 255);
        for (y = s_bar1.top; y < s_bar1.bottom && y < h; y++) {
            uint32_t *d = s_fb.px + (size_t)y * w, *b = s_base.px + (size_t)y * w;
            for (x = sx0 < 0 ? 0 : sx0; x < sx1 && x < w; x++) {
                d[x] = (x >= x0 && x < x0 + bw) ? acc : (b[x] | 0xFF000000u); /* Grund = Kopf ohne Reiter */
            }
        }
    }
    corners(&s_fb);
}

static void win_push(void)
{
    POINT p0 = { 0, 0 }, pt = { 0, 0 };
    SIZE sz;
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    if (!s_win) {
        return;
    }
    ClientToScreen(g_hwnd, &pt);
    sz.cx = s_fb.w;
    sz.cy = s_fb.h;
    GdiFlush();
    UpdateLayeredWindow(s_win, NULL, &pt, &sz, s_fb.dc, &p0, 0, &bf, ULW_ALPHA);
    if (!s_shown) {
        SetWindowPos(s_win, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                     SWP_SHOWWINDOW | SWP_NOOWNERZORDER);
        s_shown = 1;
    }
}

/* Flaeche eines Wechsels (Client-Pixel) */
static void kind_rect(int kind, RECT *r)
{
    if (kind == MW_PAGE) {
        lay_px(NAV_W, TITLE_H, lay_tw() - NAV_W, lay_th() - TITLE_H - BOT_H, 1, 1, r);
    } else {
        lay_px(0, TITLE_H, lay_tw(), lay_th() - TITLE_H, 1, 1, r);
    }
}

/* Welcher Wechsel wuerde ein Klick ausloesen? MW_NONE = keiner (gewaehlter Punkt erneut, keine Navigation). Nur die
 * sicheren Faelle - was hier MW_NONE liefert, wechselt nie; im Zweifel zeigt motion_cmd_end das Ergebnis. */
static int click_kind(int id)
{
    int area = hub_area_of(g_page), g = motion_nav_group(id);
    if (id == ID_GAME_SB || id == ID_GAME_LOC) {
        int game = id == ID_GAME_LOC ? LGAME_LOC : LGAME_SB;
        return area != HUB_GAME ? MW_AREA : game != g_game ? MW_GAME : MW_NONE;
    }
    if ((id >= ID_HUBNAV0 && id < ID_HUBNAV_END) || id == ID_LSET_OPEN || id == ID_HUB_GOOPT || id == ID_HUB_GOACC) {
        int hp = id >= ID_HUBNAV0 && id < ID_HUBNAV_END ? hub_tab_page(id) : -1;
        if (hp >= 0 && hp == g_page) {
            return MW_NONE;
        }
        return MW_AREA; /* Bereich Optionen/steelnet bzw. zurueck: Leiste und Seite */
    }
    if (area != HUB_GAME) {
        return MW_NONE; /* Spiel-Leiste ist dort verborgen */
    }
    if (g >= 0) {
        int i = id - (g == NG_GFX ? ID_NAVSUB_GFX0 : g == NG_DISP ? ID_NAVSUB_DISP0 : g == NG_MOD ? ID_NAVSUB_MOD0
                      : g == NG_CTL ? ID_NAVSUB_CTL0 : 0);
        int cur = g == NG_GFX ? (g_page == P_GFX ? g_gfx_tab : -1) : g == NG_DISP ? (g_page == P_DISPLAY ? g_disp_tab : -1)
                  : g == NG_MOD ? (g_page == P_MODS ? g_mod_tab : -1) : g == NG_CTL ? (g_page == P_CTRL ? g_ctl_tab : -1)
                  : (g_page == P_LNET ? mp_sub_cur() : -1);
        if (g == NG_MP) {
            i = id == ID_NAVSUB_ACC ? MPS_ACC : id == ID_NAVSUB_NET ? MPS_NET : id == ID_NAVSUB_LOBBY ? MPS_LOBBY : MPS_MATCH;
        }
        return i == cur ? MW_NONE : MW_PAGE;
    }
    if (id >= ID_NAV0 && id < ID_NAV0 + P_N) {
        int p = id - ID_NAV0;
        int cur0 = (p == P_GFX && g_page == P_GFX && g_gfx_tab == 0) || (p == P_DISPLAY && g_page == P_DISPLAY && g_disp_tab == 0) ||
                   (p == P_MODS && g_page == P_MODS && g_mod_tab == 0) ||
                   (p == P_CTRL && g_page == P_CTRL && g_ctl_tab == 0) ||
                   (p == P_LNET && g_game == LGAME_LOC && g_page == P_LNET && mp_sub_cur() == MPS_MATCH);
        if (p == P_GFX || p == P_DISPLAY || p == P_MODS || p == P_CTRL || (p == P_LNET && g_game == LGAME_LOC)) {
            return cur0 ? MW_NONE : MW_PAGE; /* Elternpunkt = erster Unterpunkt */
        }
        return p == g_page ? MW_NONE : MW_PAGE;
    }
    return MW_NONE;
}

int motion_cmd_begin(int id, int code)
{
    RECT rc;
    int k;
    if (code != BN_CLICKED || !motion_enabled() || !g_hwnd || (k = click_kind(id)) == MW_NONE) {
        return 0;
    }
    GetClientRect(g_hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0 || !g_base.px || g_base.w != rc.right || g_base.h != rc.bottom ||
        !win_make() || !cv_make(&s_fb, rc.right, rc.bottom) || !cv_make(&s_base, rc.right, rc.bottom)) {
        return 0;
    }
    memcpy(s_base.px, g_base.px, (size_t)rc.right * (size_t)rc.bottom * 4);
    state_now(&s_before);
    s_cw = rc.right;
    s_ch = rc.bottom;
    kind_rect(k, &s_wr);
    s_kind = MW_NONE;
    s_bar = 0;
    motion_frame(MW_NONE, 0.0);
    win_push(); /* Vorhang liegt oben, bevor sich darunter etwas aendert */
    s_pending = 1;
    return 1;
}

static void bar_rect(int game, RECT *r)
{
    uictl_t *u = ui_find(game == LGAME_LOC ? ID_GAME_LOC : ID_GAME_SB);
    RECT q;
    int tw, bh = SX(3) < 3 ? 3 : SX(3);
    SetRectEmpty(r);
    if (!u) {
        return;
    }
    ui_px_rect(u, &q);
    tw = gametab_tw(u->h, NULL);
    if (tw <= 0) {
        return;
    }
    r->left = q.left + SX(HDR_GAME_PAD);
    r->right = r->left + tw;
    r->top = q.bottom - SX(5);
    r->bottom = r->top + bh;
}

void motion_cmd_end(int tok)
{
    mstate_t a;
    RECT rc, wr;
    if (!tok || !s_pending) {
        return;
    }
    s_pending = 0;
    state_now(&a);
    GetClientRect(g_hwnd, &rc);
    if (rc.right != s_cw || rc.bottom != s_ch || !motion_enabled()) {
        win_hide();
        return;
    }
    if (a.game != s_before.game && a.area == HUB_GAME) {
        s_kind = MW_GAME;
        s_dur = MOTION_GAME_MS;
        s_dir = a.game == LGAME_LOC ? 1 : -1;
        s_bar = s_before.area == HUB_GAME;
        if (s_bar) {
            bar_rect(s_before.game, &s_bar0);
            bar_rect(a.game, &s_bar1);
            s_bar = !IsRectEmpty(&s_bar0) && !IsRectEmpty(&s_bar1);
        }
    } else if (a.area != s_before.area || a.game != s_before.game) {
        s_kind = MW_AREA; /* Optionen/steelnet <-> Spielbereich: Leiste und Seite wechseln */
        s_dur = MOTION_PAGE_MS;
    } else if (memcmp(&a, &s_before, sizeof a) != 0) {
        s_kind = MW_PAGE;
        s_dur = MOTION_PAGE_MS;
    } else {
        win_hide(); /* doch nichts gewechselt */
        return;
    }
    kind_rect(s_kind, &wr);
    if (s_kind == MW_PAGE) { /* Vorhang war evtl. groesser (Bereich): dieselbe Flaeche weiter freigeben */
        UnionRect(&wr, &wr, &s_wr);
    }
    IntersectRect(&s_wr, &wr, &rc);
    s_t0 = now_ms();
    motion_frame(s_kind, 0.0);
    win_push();
    timer_on();
}

int motion_switch_active(void)
{
    return s_shown && s_kind != MW_NONE;
}

int motion_active(void)
{
    return motion_switch_active() || nav_running() || s_pending;
}

void motion_cancel(void)
{
    int g, nav = nav_running();
    win_hide();
    for (g = 0; g < NG_N; g++) {
        s_ng[g].t0 = 0.0;
        s_ng[g].val = s_ng[g].tgt;
    }
    if (nav && g_hwnd) {
        nav_sub_layout();
        ui_refresh_visibility();
    }
    if (g_hwnd) {
        KillTimer(g_hwnd, MOTION_TIMER);
    }
}

int motion_timer(WPARAM id)
{
    if (id != MOTION_TIMER) {
        return 0;
    }
    if (nav_running()) {
        nav_sub_layout(); /* Zwischenlage; beendete Gruppen melden sich ab */
        if (!nav_running()) {
            ui_refresh_visibility(); /* zugeklappte Unterpunkte jetzt verbergen */
        }
    }
    if (motion_switch_active()) {
        double u = (now_ms() - s_t0) / (s_dur > 0 ? s_dur : 1);
        if (u >= 1.0 || !motion_enabled()) {
            win_hide();
        } else {
            motion_frame(s_kind, u);
            win_push();
        }
    }
    if (!nav_running() && !motion_switch_active() && g_hwnd) {
        KillTimer(g_hwnd, MOTION_TIMER);
    }
    return 1;
}

HWND motion_hwnd(void)
{
    return s_shown ? s_win : NULL;
}

/* Selbsttest/Beleg: Bild bei u fuer einen Wechsel ueber einem gegebenen Grund (ohne Fenster). */
int motion_compose(const canvas_t *base, int kind, int dir, const RECT *wr, double u, canvas_t *out)
{
    if (!base || !base->px || !cv_make(&s_base, base->w, base->h) || !cv_make(&s_fb, base->w, base->h)) {
        return 1;
    }
    memcpy(s_base.px, base->px, (size_t)base->w * (size_t)base->h * 4);
    s_wr = *wr;
    s_dir = dir;
    s_bar = 0;
    motion_frame(kind, u);
    if (!cv_make(out, s_fb.w, s_fb.h)) {
        return 1;
    }
    memcpy(out->px, s_fb.px, (size_t)s_fb.w * (size_t)s_fb.h * 4);
    return 0;
}

void motion_shutdown(void)
{
    motion_cancel();
    if (s_win) {
        DestroyWindow(s_win);
        s_win = NULL;
    }
    cv_free(&s_base);
    cv_free(&s_fb);
}

/* ------------------------------------------------------------------ */
/* Bildfolge (--ui-shot play --state motion): echte Ablaeufe mit fester Uhr, je Bild das Fenster (WM_PRINT, aktueller */
/* Stand) mit dem Popup darueber. Nur Launcher-Oberflaeche (Fixture).                                                */
/* ------------------------------------------------------------------ */
static void blend_over(canvas_t *dst, const canvas_t *src) /* src vormultipliziert ueber dst (deckend) */
{
    size_t i, n = (size_t)dst->w * (size_t)dst->h;
    if (!src->px || src->w != dst->w || src->h != dst->h) {
        return;
    }
    for (i = 0; i < n; i++) {
        uint32_t s = src->px[i], d = dst->px[i], a = s >> 24, ia = 255u - a, o = 0xFF000000u;
        int k;
        for (k = 0; k < 24; k += 8) {
            uint32_t v = ((s >> k) & 255u) + (((d >> k) & 255u) * ia + 127u) / 255u;
            o |= (v > 255u ? 255u : v) << k;
        }
        dst->px[i] = o;
    }
}

static int seq_frame(const char *out_dir, const char *name, int t, canvas_t *c)
{
    RECT q;
    char path[1200];
    int r;
    GetClientRect(g_hwnd, &q);
    if (!cv_make(c, q.right, q.bottom)) {
        return 1;
    }
    PrintWindow(g_hwnd, c->dc, 1 /* PW_CLIENTONLY: WM_PRINT, Stand jetzt */);
    GdiFlush();
    if (s_shown) {
        blend_over(c, &s_fb);
    }
    _snprintf_s(path, sizeof path, _TRUNCATE, "%s/motion_%s_t%03d.png", out_dir, name, t);
    r = png_save(c->px, c->w, c->h, path);
    printf("shot: %s t=%d ms -> %s%s\n", name, t, r ? "FEHLER " : "", path);
    return r;
}

static int seq_run(const char *out_dir, const char *name, int cmd, int dur)
{
    canvas_t c;
    int t, rc = 0, tok;
    memset(&c, 0, sizeof c);
    g_motion_clock = 1000.0;
    tok = motion_cmd_begin(cmd, BN_CLICKED); /* wie on_command, mit Bild des Vorhangs dazwischen */
    rc |= seq_frame(out_dir, name, 0, &c);
    on_command_nomotion(cmd, BN_CLICKED);
    motion_cmd_end(tok);
    for (t = 0; t <= dur; t += 30) {
        g_motion_clock = 1000.0 + t;
        motion_timer(MOTION_TIMER);
        pump();
        rc |= seq_frame(out_dir, name, t + 1, &c);
    }
    g_motion_clock = 1000.0 + dur + 1000.0;
    motion_timer(MOTION_TIMER);
    pump();
    rc |= seq_frame(out_dir, name, 999, &c);
    cv_free(&c);
    return rc;
}

int motion_shot(const char *out_dir)
{
    int rc = 0, f0 = g_motion_force;
    g_motion_force = 0;
    loctab_set_game(LGAME_SB);
    show_page(P_PLAY);
    pump();
    g_motion_force = 1;
    rc |= seq_run(out_dir, "a_sb_play_to_graphics", ID_NAV0 + P_GFX, MOTION_PAGE_MS); /* Seite + Unterpunkte aus */
    rc |= seq_run(out_dir, "b_sb_graphics_to_audio", ID_NAV0 + P_AUDIO, MOTION_PAGE_MS); /* Unterpunkte ein */
    g_motion_force = 0;
    show_page(P_GFX);
    pump();
    g_motion_force = 1;
    rc |= seq_run(out_dir, "c_game_sb_to_loc", ID_GAME_LOC, MOTION_GAME_MS); /* Spielwechsel, Balken gleitet */
    rc |= seq_run(out_dir, "d_loc_graphics_to_multiplayer", ID_NAV0 + P_LNET, MOTION_PAGE_MS);
    rc |= seq_run(out_dir, "e_loc_to_options", ID_LSET_OPEN, MOTION_PAGE_MS); /* Bereich Optionen */
    g_motion_force = f0;
    g_motion_clock = -1.0;
    return rc;
}
