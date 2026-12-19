/* launcher_gui_test_w687.c - W687 NAV-GHOST: GUI-Selbsttest (Fall 75g). Laeuft im offenen Test-Fenster (ausserhalb des
 * Bildschirms, ohne Fokus), Klicks als WM_COMMAND-Weg wie W665 (on_command, kein SendInput), feste Uhr fuer die
 * Animation. Nutzerbefund 2.12.: nach dem Ausfahren von LoC > Multiplayer stand ueber "Advanced" ein zweites, oben
 * abgeschnittenes "Tools". Ursache: verschobene Leistenpunkte (SetWindowPos ohne SWP_NOCOPYBITS) behielten ihren alten
 * Fensterinhalt (Kopie) und zeichneten nicht neu - der Grund der owner-drawn Punkte stammt aber aus g_bb an der Lage,
 * und ohne WS_CLIPSIBLINGS kann in der Kopie ein Ausschnitt des Nachbarn stecken (beim Nachruecken ueberlappt ein schon
 * verschobener Punkt kurz den naechsten). Fix: ui_setpos/UI_MOVE_FLAGS (launcher_gui_draw.c).
 * Prueft je Folge (Animation an und aus, LoC und SB, auch mitten im Ausfahren): das tatsaechlich gezeigte Bild der
 * Seitenleiste (Fensterflaeche, GDI) ist pixelgleich mit dem ruhenden Neuaufbau (redraw_all) im selben Zustand. Ohne
 * Fix weichen alle Folgen mit Animation ab (alter Grund in den nachgerueckten Punkten). */
#include "launcher_gui_int.h"

/* Ausserhalb des Bildschirms hat das Test-Fenster keinen sichtbaren Bereich (Systemregion leer): GDI zeichnet dort nichts,
 * SetWindowPos hat nichts zu kopieren und erklaert das ganze Fenster ungueltig - der Fehler entsteht dort nie, und
 * PrintWindow zeichnet per WM_PRINT frisch. Fuer diesen Fall liegt das Fenster daher kurz im Arbeitsbereich seines
 * Monitors, fuer den Nutzer unsichtbar und unberuehrbar: von DWM verborgen (DWMWA_CLOAK), zusaetzlich geschichtet mit
 * Deckkraft 0 und mausdurchlaessig (WS_EX_LAYERED | WS_EX_TRANSPARENT), nie aktiviert (SWP_NOACTIVATE, das Fenster hat
 * WS_EX_NOACTIVATE). Unter DWM hat jedes Fenster seine eigene Flaeche - andere Fenster bleiben unberuehrt. */
typedef struct {
    RECT wr;
    LONG_PTR ex;
    BOOL cloak;
} w687_place_t;

static int w687_onscreen(w687_place_t *s)
{
    MONITORINFO mi;
    BOOL on = TRUE;
    RECT wr;
    HDC dc;
    int vis;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    GetWindowRect(g_hwnd, &s->wr);
    s->ex = GetWindowLongPtrW(g_hwnd, GWL_EXSTYLE);
    s->cloak = FALSE;
    if (!GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
        return 0;
    }
    /* erst unsichtbar machen, dann in den Bildschirm */
    if (FAILED(DwmSetWindowAttribute(g_hwnd, DWMWA_CLOAK, &on, sizeof on))) {
        return 0;
    }
    s->cloak = TRUE;
    SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, s->ex | WS_EX_LAYERED | WS_EX_TRANSPARENT);
    SetLayeredWindowAttributes(g_hwnd, 0, 0, LWA_ALPHA);
    SetWindowPos(g_hwnd, NULL, mi.rcWork.left, mi.rcWork.top, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    redraw_all();
    pump();
    GetWindowRect(g_hwnd, &wr);
    dc = GetDC(g_hwnd);
    vis = 0;
    if (dc) {
        RECT cb;
        vis = GetClipBox(dc, &cb) != NULLREGION;
        ReleaseDC(g_hwnd, dc);
    }
    { /* Maus des Nutzers trifft das Fenster nie (sonst sofort zurueck) */
        POINT pc = { (wr.left + wr.right) / 2, (wr.top + wr.bottom) / 2 };
        HWND hp = WindowFromPoint(pc);
        if (hp && (hp == g_hwnd || IsChild(g_hwnd, hp))) {
            vis = 0;
        }
    }
    return vis && wr.left == mi.rcWork.left && wr.top == mi.rcWork.top;
}

static void w687_offscreen(const w687_place_t *s)
{
    BOOL off = FALSE;
    SetWindowPos(g_hwnd, NULL, s->wr.left, s->wr.top, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, s->ex);
    if (s->cloak) {
        DwmSetWindowAttribute(g_hwnd, DWMWA_CLOAK, &off, sizeof off);
    }
    redraw_all();
    pump();
}

/* W894 Nachtrag 1: dieselbe verborgene Lage im Arbeitsbereich fuer andere Faelle (gezeigtes Bild per GDI lesen).
 * ui_test_cloak_off immer aufrufen, auch wenn ui_test_cloak_on 0 lieferte. */
static w687_place_t s_ext_place;
int ui_test_cloak_on(void)
{
    return w687_onscreen(&s_ext_place);
}

void ui_test_cloak_off(void)
{
    w687_offscreen(&s_ext_place);
}

/* Gezeigtes Bild der Seitenleiste (Client-Pixel r) aus der Fensterflaeche: Grund aus dem Hauptfenster (WS_CLIPCHILDREN),
 * darueber jedes sichtbare Kindfenster aus seiner eigenen Flaeche - per GDI gelesen, kein WM_PRINT (das wuerde frisch
 * zeichnen und den Fehler verdecken). */
static int w687_grab(const RECT *r, canvas_t *c)
{
    int w = r->right - r->left, h = r->bottom - r->top, i;
    HDC dc;
    if (w <= 0 || h <= 0 || !cv_make(c, w, h)) {
        return 1;
    }
    GdiFlush();
    dc = GetDC(g_hwnd);
    if (!dc) {
        return 1;
    }
    BitBlt(c->dc, 0, 0, w, h, dc, r->left, r->top, SRCCOPY);
    ReleaseDC(g_hwnd, dc);
    for (i = 0; i < g_ui_n; i++) {
        const uictl_t *u = &g_ui[i];
        RECT q, x;
        HDC cd;
        if (!u->h || u->parent != g_hwnd || !IsWindowVisible(u->h)) {
            continue;
        }
        GetClientRect(u->h, &q);
        MapWindowPoints(u->h, g_hwnd, (POINT *)&q, 2);
        if (!IntersectRect(&x, &q, r) || !(cd = GetDC(u->h))) {
            continue;
        }
        BitBlt(c->dc, q.left - r->left, q.top - r->top, q.right - q.left, q.bottom - q.top, cd, 0, 0, SRCCOPY);
        ReleaseDC(u->h, cd);
    }
    GdiFlush();
    return 0;
}

static void w687_rect(RECT *r)
{
    lay_px(0, TITLE_H, NAV_W, lay_th() - TITLE_H, 1, 1, r); /* ganze Hoehe: Advanced reicht in das Fussband */
}

/* Animation in Schritten wie der Timer (16 ms, ein Windows-Takt), je Schritt alle Nachrichten; bis t0 + upto */
static void w687_run(double t0, double upto)
{
    double t;
    for (t = t0 + 16.0; t < t0 + upto; t += 16.0) {
        g_motion_clock = t;
        SendMessageW(g_hwnd, WM_TIMER, 0x665, 0); /* MOTION_TIMER */
        pump();
    }
}

/* Vergleich gezeigtes Bild <-> ruhender Neuaufbau (mid: mitten in der Animation, gleiche feste Uhr). dump: Bilder in
 * den TEMP-Ordner (Beleg, nur mit Umgebung SB_W687_DUMP) */
static void w687_cmp(char *why, size_t cap, const char *tag, int mid)
{
    canvas_t a, b;
    RECT r;
    int n, k, diff = 0, first = -1, lit = 0;
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    pump();
    if (!mid && motion_active()) {
        _snprintf_s(why, cap, _TRUNCATE, "W687 %s: Animation laeuft noch", tag);
        return;
    }
    if (mid && !motion_active()) {
        _snprintf_s(why, cap, _TRUNCATE, "W687 %s: Animation schon vorbei", tag);
        return;
    }
    w687_rect(&r);
    if (w687_grab(&r, &a) != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W687 %s: Bild lesen", tag);
        return;
    }
    redraw_all();
    pump();
    if (w687_grab(&r, &b) != 0) {
        cv_free(&a);
        _snprintf_s(why, cap, _TRUNCATE, "W687 %s: Bild lesen (Neuaufbau)", tag);
        return;
    }
    n = a.w * a.h;
    for (k = 0; k < n; k++) {
        if ((b.px[k] & 0xC0C0C0u) != 0) {
            lit++; /* Schrift/Symbole der Leiste (hell) */
        }
        if ((a.px[k] & 0xFFFFFFu) != (b.px[k] & 0xFFFFFFu)) {
            if (first < 0) {
                first = k;
            }
            diff++;
        }
    }
    if (lit < n / 200) { /* Lesen liefert nichts (z. B. kein sichtbarer Bereich): Vergleich waere blind */
        _snprintf_s(why, cap, _TRUNCATE, "W687 %s: Bild der Leiste leer (%d helle Pixel)", tag, lit);
    }
    if (GetEnvironmentVariableA("SB_W687_DUMP", NULL, 0) > 0) {
        char p[1300], tmp[1100];
        DWORD tn = GetTempPathA(sizeof tmp, tmp);
        if (tn > 0 && tn < sizeof tmp) {
            _snprintf_s(p, sizeof p, _TRUNCATE, "%sw687_%s_shown.png", tmp, tag);
            png_save(a.px, a.w, a.h, p);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%sw687_%s_fresh.png", tmp, tag);
            png_save(b.px, b.w, b.h, p);
        }
    }
    if (diff && !why[0]) {
        _snprintf_s(why, cap, _TRUNCATE, "W687 %s: Leiste weicht vom Neuaufbau ab (%d Pixel, erstes bei x %d y %d)", tag,
                    diff, first % a.w, first / a.w);
    }
    cv_free(&a);
    cv_free(&b);
}

#define W687_END_MS ((MOTION_GAME_MS > MOTION_PAGE_MS ? MOTION_GAME_MS : MOTION_PAGE_MS) + 40.0)

/* Klick wie der Nutzer (Befehlsweg des Fensters), danach Animation zu Ende */
static void w687_click(int id, double *clk)
{
    *clk += 1000.0;
    g_motion_clock = *clk;
    on_command(id, BN_CLICKED);
    pump();
    w687_run(*clk, W687_END_MS);
}

static void w687_seq(char *why, size_t cap, int anim)
{
    double clk = 1000.0;
    char tag[64];
    const char *a = anim ? "anim" : "still";
    /* Ausgangslage ohne Animation: LoC, Play */
    g_motion_force = 0;
    loctab_set_game(LGAME_LOC);
    show_page(P_PLAY);
    pump();
    g_motion_force = anim;
    /* 1 Nutzerfolge: Play -> Multiplayer (vier Unterpunkte fahren aus, Tools/Advanced ruecken nach); mit Animation auch
     * mitten im Ausfahren (nach 3 Takten) */
    if (anim) {
        clk += 1000.0;
        g_motion_clock = clk;
        on_command(ID_NAV0 + P_LNET, BN_CLICKED);
        pump();
        w687_run(clk, 3 * 16.0 + 1.0);
        _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s_1_mp_mid", a);
        w687_cmp(why, cap, tag, 1);
        w687_run(clk, W687_END_MS);
    } else {
        w687_click(ID_NAV0 + P_LNET, &clk);
    }
    _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s_1_mp_open", a);
    if (!why[0] && g_page != P_LNET) {
        _snprintf_s(why, cap, _TRUNCATE, "W687 %s: Multiplayer nicht offen (Seite %d)", tag, g_page);
    }
    if (!why[0]) { w687_cmp(why, cap, tag, 0); }
    /* 2 Multiplayer -> Graphics (eine Gruppe ein, die andere aus) */
    if (!why[0]) {
        w687_click(ID_NAV0 + P_GFX, &clk);
        _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s_2_mp_gfx", a);
        w687_cmp(why, cap, tag, 0);
    }
    /* 3 Graphics -> Multiplayer > Account */
    if (!why[0]) {
        w687_click(ID_NAVSUB_ACC, &clk);
        _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s_3_gfx_acc", a);
        w687_cmp(why, cap, tag, 0);
    }
    /* 4 Multiplayer zu (Advanced) */
    if (!why[0]) {
        w687_click(ID_NAV0 + P_ADV, &clk);
        _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s_4_mp_close", a);
        w687_cmp(why, cap, tag, 0);
    }
    /* 5 Display und Packs (offene Gruppen) -> Multiplayer */
    if (!why[0]) {
        w687_click(ID_NAV0 + P_DISPLAY, &clk);
        w687_click(ID_NAV0 + P_PACKS, &clk);
        w687_click(ID_NAV0 + P_LNET, &clk);
        _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s_5_packs_mp", a);
        w687_cmp(why, cap, tag, 0);
    }
    /* 6 Spielwechsel LoC -> SB -> LoC (SB ohne Multiplayer/Tools) */
    if (!why[0]) {
        w687_click(ID_GAME_SB, &clk);
        _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s_6_to_sb", a);
        w687_cmp(why, cap, tag, 0);
    }
    if (!why[0]) {
        w687_click(ID_NAV0 + P_GFX, &clk);
        w687_click(ID_GAME_LOC, &clk);
        _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s_6_to_loc", a);
        w687_cmp(why, cap, tag, 0);
    }
    if (!why[0]) {
        w687_click(ID_NAV0 + P_LNET, &clk);
        w687_click(ID_GAME_SB, &clk);
        w687_click(ID_GAME_LOC, &clk);
        _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s_6_loc_sb_loc", a);
        w687_cmp(why, cap, tag, 0);
    }
    /* 7 Bereich Optionen hin und zurueck */
    if (!why[0]) {
        w687_click(ID_NAV0 + P_LNET, &clk);
        w687_click(ID_LSET_OPEN, &clk);
        w687_click(ID_GAME_LOC, &clk);
        _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s_7_options", a);
        w687_cmp(why, cap, tag, 0);
    }
}

__declspec(noinline) void w687_gui_selftest(int *pass, int *fail)
{
    char why[300] = "";
    int keep_game = g_game, keep_page = g_page;
    HWND fg = GetForegroundWindow();
    w687_place_t pl;
    if (!w687_onscreen(&pl)) {
        strcpy_s(why, sizeof why, "W687: Fenster ohne sichtbaren Bereich (verborgen im Arbeitsbereich)");
    }
    if (!why[0]) {
        w687_seq(why, sizeof why, 1);
    }
    if (!why[0]) {
        w687_seq(why, sizeof why, 0);
    }
    motion_cancel();
    w687_offscreen(&pl);
    { /* nie Vordergrund genommen (ein Wechsel durch den Nutzer selbst zaehlt nicht) */
        HWND f = GetForegroundWindow();
        DWORD pid = 0;
        if (f) {
            GetWindowThreadProcessId(f, &pid);
        }
        if (!why[0] && f != fg && pid == GetCurrentProcessId()) {
            strcpy_s(why, sizeof why, "W687: Vordergrund an das Test-Fenster gewechselt");
        }
    }
    if (!why[0] && !is_offscreen(g_hwnd)) {
        strcpy_s(why, sizeof why, "W687: Fenster nicht zurueck ausserhalb des Bildschirms");
    }
    g_motion_force = -1;
    g_motion_clock = -1.0;
    loctab_set_game(keep_game);
    show_page(keep_page);
    pump();
    if (!why[0]) {
        GT_OK("75g W687 NAV-GHOST (Seitenleiste nach Ausfahren/Einfahren, Gruppenwechsel, Spielwechsel LoC/SB und "
              "Bereich Optionen, Animation an/aus: gezeigtes Bild pixelgleich mit dem ruhenden Neuaufbau)");
    } else {
        GT_FAIL("75g W687 NAV-GHOST", "%s", why);
    }
}
