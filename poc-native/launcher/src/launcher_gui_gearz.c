/* launcher_gui_gearz.c - W546 (GitHub #124) GEAR-ZONES: Dialog "Ganghebel aus Achsen-Zonen".
 *
 * Aus dem Belegungs-Dialog (Aktion gear.r/n/1..5, Knopf "Ganghebel aus Achse...") oeffnet sich dieser Dialog:
 * Geraet + Achse waehlen, Richtung (Invertieren), sechs Grenzen fuer R, N, 1..5 (Prozent des Wegs), Hysterese,
 * Rastpunkt ("N an der aktuellen Stellung") und eine Live-Leiste mit dem Gang, den der Client waehlen wuerde
 * (gleiche Regel wie input_map.c, lctrl_gz_gear_at). "Uebernehmen" schreibt die Zonen in die Belegung
 * (lctrl_gz_apply, Slot per lctrl_joy_slot_for); gespeichert wird wie immer mit "Belegung speichern".
 * Im Shot-Modus (--bind-shot=gearz) mit Beispielgeraet, ohne DirectInput, ausserhalb des Bildschirms.
 * Quelltext ASCII, Texte aus lang/ (gui.gz_*). Es werden keine Eingaben aufgezeichnet: die Live-Stellung wird
 * nur angezeigt. */
#include "launcher_gui_int.h"

#define IDG_EXP 701
#define IDG_DEVL 702
#define IDG_DEV 703
#define IDG_AXL 704
#define IDG_AX 705
#define IDG_INV 706
#define IDG_DETENT 707
#define IDG_DFLT 708
#define IDG_BL0 710 /* + k: Beschriftung der Grenze k */
#define IDG_B0 720  /* + k: Grenze k (Prozent) */
#define IDG_HYSTL 730
#define IDG_HYST 731
#define IDG_STAT 732
#define IDG_REMOVE 733
#define IDG_APPLY 734
#define IDG_CANCEL 735
#define GZ_TIMER 12
#define GZ_W 640
#define GZ_H 440
#define GZ_BAR_X 12
#define GZ_BAR_Y 232
#define GZ_BAR_W 616
#define GZ_BAR_H 34

static HWND g_gz_hd;
static lctrl_bind_t *g_gz_b;
static ijoy_info_t g_gz_list[IJOY_MAX_DEV];
static int g_gz_n, g_gz_demo, g_gz_done, g_gz_result, g_gz_set;
static int g_gz_devmap[IJOY_MAX_DEV], g_gz_ndev, g_gz_axmap[IJOY_AXES], g_gz_nax;
static int g_gz_prev = -1;   /* Gang der Live-Vorschau (Hysterese) */
static float g_gz_pct = -1;  /* Live-Stellung in Prozent (schon gespiegelt), < 0 = unbekannt */
static int g_gz_raw_ok;

static int gz_checked(int id)
{
    uictl_t *u = g_gz_hd ? ui_by_hwnd(bctl(g_gz_hd, id)) : NULL;
    return u ? u->checked : 0;
}

static void gz_set_checked(int id, int on)
{
    uictl_t *u = g_gz_hd ? ui_by_hwnd(bctl(g_gz_hd, id)) : NULL;
    if (u) {
        u->checked = on ? 1 : 0;
        InvalidateRect(u->h, NULL, FALSE);
    }
}

static void gz_status(const char *u8)
{
    ui_settext(bctl(g_gz_hd, IDG_STAT), u8 ? u8 : "");
}

static int gz_dev_sel(void)
{
    int s = ComboBox_GetCurSel(bctl(g_gz_hd, IDG_DEV));
    return (s >= 0 && s < g_gz_ndev) ? g_gz_devmap[s] : -1;
}

static int gz_ax_sel(void)
{
    int s = ComboBox_GetCurSel(bctl(g_gz_hd, IDG_AX));
    return (s >= 0 && s < g_gz_nax) ? g_gz_axmap[s] : -1;
}

/* Achsen des gewaehlten Geraets; want = bevorzugte Achse (-1 = Schub-typisch Z, S0, S1, RZ, sonst die erste). */
static void gz_fill_axes(int want)
{
    static const int kPref[] = { 2, 6, 7, 5, 1, 0, 3, 4 };
    HWND cb = bctl(g_gz_hd, IDG_AX);
    int dev = gz_dev_sel(), a, sel = 0, k;
    g_gz_set++;
    ComboBox_ResetContent(cb);
    g_gz_nax = 0;
    if (dev >= 0) {
        for (a = 0; a < IJOY_AXES; a++) {
            if ((g_gz_list[dev].axmask >> a) & 1u) {
                combo_add(cb, ijoy_axis_name(a));
                g_gz_axmap[g_gz_nax++] = a;
            }
        }
    }
    if (want < 0) {
        for (k = 0; k < (int)(sizeof kPref / sizeof kPref[0]) && want < 0; k++) {
            if (dev >= 0 && ((g_gz_list[dev].axmask >> kPref[k]) & 1u)) { want = kPref[k]; }
        }
    }
    for (a = 0; a < g_gz_nax; a++) {
        if (g_gz_axmap[a] == want) { sel = a; }
    }
    if (g_gz_nax > 0) { ComboBox_SetCurSel(cb, sel); }
    g_gz_set--;
    g_gz_prev = -1;
}

static void gz_put(const lctrl_gz_t *g)
{
    char t[16];
    int k;
    g_gz_set++;
    for (k = 0; k < LCTRL_GZ_N; k++) {
        _snprintf_s(t, sizeof t, _TRUNCATE, "%d", g->b[k]);
        ui_settext(bctl(g_gz_hd, IDG_B0 + k), t);
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, "%d", g->hyst);
    ui_settext(bctl(g_gz_hd, IDG_HYST), t);
    gz_set_checked(IDG_INV, g->inv);
    g_gz_set--;
    g_gz_prev = -1;
}

/* Oberflaeche -> Zonen (Slot folgt erst beim Uebernehmen). 1 = gueltig. */
static int gz_get(lctrl_gz_t *g)
{
    char t[16];
    int k;
    lctrl_gz_default(g, 0, gz_ax_sel() >= 0 ? gz_ax_sel() : 0);
    for (k = 0; k < LCTRL_GZ_N; k++) {
        ui_gettext(bctl(g_gz_hd, IDG_B0 + k), t, sizeof t);
        g->b[k] = t[0] ? atoi(t) : -1;
    }
    ui_gettext(bctl(g_gz_hd, IDG_HYST), t, sizeof t);
    g->hyst = t[0] ? atoi(t) : -1;
    g->inv = gz_checked(IDG_INV);
    return gz_ax_sel() >= 0 && lctrl_gz_valid(g);
}

/* Live-Stellung lesen (nur Anzeige, nichts wird gespeichert oder aufgezeichnet). */
static void gz_poll(void)
{
    int dev = gz_dev_sel(), ax = gz_ax_sel(), raw = 0;
    float p;
    g_gz_raw_ok = 0;
    if (dev < 0 || ax < 0) {
        g_gz_pct = -1;
        return;
    }
    if (g_gz_demo) {
        raw = -5900; /* Beispiel: 41 % */
        g_gz_raw_ok = 1;
    } else {
        imap_joy_state_t st;
        if (ijoy_read(dev, &st)) {
            raw = st.axis[ax];
            g_gz_raw_ok = 1;
        }
    }
    if (!g_gz_raw_ok) {
        g_gz_pct = -1;
        return;
    }
    p = ((float)raw + 32768.0f) * 100.0f / 65535.0f;
    g_gz_pct = gz_checked(IDG_INV) ? 100.0f - p : p;
}

static void gz_text(HDC dc, int font, COLORREF c, int x, int y, int w, int h, const char *u8, UINT fl)
{
    wchar_t *wt = u8_wdup(u8);
    RECT r = { SX(x), SX(y), SX(x + w), SX(y + h) };
    SelectObject(dc, g_f[font]);
    SetTextColor(dc, c);
    DrawTextW(dc, wt ? wt : L"", -1, &r, fl | DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    free(wt);
}

static void gz_fill(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    RECT r = { SX(x), SX(y), SX(x + w), SX(y + h) };
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

/* Zonenleiste: R, N, 1..5 in ihrer Breite, aktueller Gang hervorgehoben, weisse Marke = Stellung. */
static void gz_paint(HDC dc)
{
    static const char *const kG[LCTRL_GZ_N + 1] = { "R", "N", "1", "2", "3", "4", "5" };
    lctrl_gz_t g;
    char t[200];
    int k, ok = gz_get(&g), cur = -1, lo = 0;
    SetBkMode(dc, TRANSPARENT);
    if (ok && g_gz_pct >= 0) {
        cur = lctrl_gz_gear_at(&g, g_gz_pct, g_gz_prev);
    }
    if (!ok) {
        gz_fill(dc, GZ_BAR_X, GZ_BAR_Y, GZ_BAR_W, GZ_BAR_H, C_PANEL);
        gz_text(dc, F_SMALL, C_WARN, GZ_BAR_X, GZ_BAR_Y, GZ_BAR_W, GZ_BAR_H, LT("gui.gz_invalid"), DT_CENTER);
    } else {
        for (k = 0; k <= LCTRL_GZ_N; k++) {
            int hi = k < LCTRL_GZ_N ? g.b[k] : 100;
            int x0 = GZ_BAR_X + GZ_BAR_W * lo / 100, x1 = GZ_BAR_X + GZ_BAR_W * hi / 100;
            gz_fill(dc, x0, GZ_BAR_Y, x1 - x0 - 1, GZ_BAR_H, k == cur ? C_ACCENT : (k & 1) ? C_INPUT_BRD : C_PANEL);
            gz_text(dc, F_SEMI, k == cur ? C_DIALOG : C_TEXT, x0, GZ_BAR_Y, x1 - x0 - 1, GZ_BAR_H, kG[k], DT_CENTER);
            lo = hi;
        }
    }
    if (g_gz_pct >= 0) {
        int mx = GZ_BAR_X + (int)((float)GZ_BAR_W * g_gz_pct / 100.0f);
        gz_fill(dc, mx - 1, GZ_BAR_Y - 4, 3, GZ_BAR_H + 8, C_TEXT);
        if (cur >= 0) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gz_live"), (int)(g_gz_pct + 0.5f), kG[cur]);
        } else {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gz_live_nog"), (int)(g_gz_pct + 0.5f));
        }
    } else {
        strncpy_s(t, sizeof t, LT(gz_dev_sel() < 0 ? "gui.gz_nodev" : "gui.gz_live_none"), _TRUNCATE);
    }
    gz_text(dc, F_SMALL, C_DIM, GZ_BAR_X, GZ_BAR_Y + GZ_BAR_H + 8, GZ_BAR_W, 20, t, DT_LEFT);
}

static void gz_invalidate_bar(void)
{
    RECT r = { SX(GZ_BAR_X - 4), SX(GZ_BAR_Y - 6), SX(GZ_BAR_X + GZ_BAR_W + 4), SX(GZ_BAR_Y + GZ_BAR_H + 30) };
    InvalidateRect(g_gz_hd, &r, FALSE);
}

static void gz_apply(void)
{
    lctrl_gz_t g;
    lctrl_bind_t copy;
    int dev = gz_dev_sel(), slot;
    if (!gz_get(&g) || dev < 0) {
        gz_status(LT("gui.gz_invalid"));
        return;
    }
    copy = *g_gz_b;
    slot = lctrl_joy_slot_for(&copy, g_gz_list, g_gz_n, dev);
    if (slot < 0) {
        gz_status(LT("gui.gz_noslot"));
        return;
    }
    g.slot = slot;
    if (lctrl_gz_apply(&copy, &g) != 0) {
        gz_status(LT("gui.gz_full"));
        return;
    }
    *g_gz_b = copy;
    g_gz_result = 1;
    g_gz_done = 1;
}

static void gz_command(int id, int code)
{
    lctrl_gz_t g;
    if (id == IDG_CANCEL || id == IDCANCEL) {
        g_gz_done = 1;
    } else if (id == IDG_APPLY) {
        gz_apply();
    } else if (id == IDG_REMOVE) {
        lctrl_gz_remove(g_gz_b);
        g_gz_result = 2;
        g_gz_done = 1;
    } else if (id == IDG_INV) {
        gz_set_checked(IDG_INV, !gz_checked(IDG_INV));
        g_gz_prev = -1;
        gz_poll();
        gz_invalidate_bar();
    } else if (id == IDG_DFLT) {
        lctrl_gz_default(&g, 0, 0);
        g.inv = gz_checked(IDG_INV);
        gz_put(&g);
        gz_status(LT("gui.gz_dflt_done"));
        gz_invalidate_bar();
    } else if (id == IDG_DETENT) { /* Rastpunkt: N um die aktuelle Stellung */
        gz_poll();
        gz_get(&g);
        if (g_gz_pct < 0) {
            gz_status(LT("gui.gz_live_none"));
        } else if (lctrl_gz_detent(&g, (int)(g_gz_pct + 0.5f)) != 0) {
            gz_status(LT("gui.gz_detent_bad"));
        } else {
            gz_put(&g);
            gz_status(LT("gui.gz_detent_ok"));
        }
        gz_invalidate_bar();
    } else if (id == IDG_DEV && code == CBN_SELCHANGE && !g_gz_set) {
        gz_fill_axes(-1);
        gz_poll();
        gz_invalidate_bar();
    } else if (id == IDG_AX && code == CBN_SELCHANGE && !g_gz_set) {
        g_gz_prev = -1;
        gz_poll();
        gz_invalidate_bar();
    } else if ((id == IDG_HYST || (id >= IDG_B0 && id < IDG_B0 + LCTRL_GZ_N)) && code == EN_CHANGE && !g_gz_set) {
        g_gz_prev = -1;
        gz_status(gz_get(&g) ? "" : LT("gui.gz_invalid"));
        gz_invalidate_bar();
    }
}

static LRESULT CALLBACK gz_proc(HWND hd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        gz_command(LOWORD(wp), HIWORD(wp));
        return 0;
    case WM_DRAWITEM:
        draw_item((const DRAWITEMSTRUCT *)lp);
        return TRUE;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLORSTATIC:
        return ctlcolor((HDC)wp, (HWND)lp, msg == WM_CTLCOLORSTATIC);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        RECT r;
        HDC dc = BeginPaint(hd, &ps), mem;
        HBITMAP bm, old;
        GetClientRect(hd, &r);
        mem = CreateCompatibleDC(dc);
        bm = CreateCompatibleBitmap(dc, r.right, r.bottom);
        old = (HBITMAP)SelectObject(mem, bm);
        if (!g_br_dialog) {
            g_br_dialog = CreateSolidBrush(C_DIALOG);
        }
        FillRect(mem, &r, g_br_dialog);
        gz_paint(mem);
        BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bm);
        DeleteDC(mem);
        EndPaint(hd, &ps);
        return 0;
    }
    case WM_TIMER:
        if (wp == GZ_TIMER) {
            lctrl_gz_t g;
            gz_poll();
            if (g_gz_pct >= 0 && gz_get(&g)) {
                g_gz_prev = lctrl_gz_gear_at(&g, g_gz_pct, g_gz_prev);
            }
            gz_invalidate_bar();
        } else if (wp == 9 && g_o.shot) { /* --bind-shot=gearz: Bild sichern, Beispiel uebernehmen */
            char path[1200];
            int rc;
            KillTimer(hd, 9);
            RedrawWindow(hd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
            _snprintf_s(path, sizeof path, _TRUNCATE, "%s/w546_gearzones_%d.png", g_o.out_dir, g_dpi * 100 / 96);
            rc = shot_window(hd, path, 1);
            printf("gearz-shot: %s%s\n", rc == 0 ? "" : "FEHLER ", path);
            gz_apply();
            g_gz_done = 1;
        }
        return 0;
    case WM_CLOSE:
        g_gz_done = 1;
        return 0;
    }
    return DefWindowProcW(hd, msg, wp, lp);
}

/* Modal ueber dem Belegungs-Dialog. b = Belegung (wird nur bei "Uebernehmen"/"Entfernen" geaendert).
 * Rueckgabe 0 = abgebrochen, 1 = Zonen uebernommen, 2 = entfernt. */
int gearz_dialog_modal(HWND owner, lctrl_bind_t *b)
{
    static int reg;
    static const char *const kBl[LCTRL_GZ_N] = { "R | N", "N | 1", "1 | 2", "2 | 3", "3 | 4", "4 | 5" };
    HWND hd;
    RECT rc = { 0, 0, 0, 0 };
    MSG msg;
    int ui_mark = g_ui_n, shot = g_o.shot != 0, i, k, have, dev0 = 0, ax0 = -1;
    DWORD exs = shot ? (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW) : 0;
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    lctrl_gz_t g;
    if (!b) {
        return 0;
    }
    if (!reg) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = gz_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"SbGearZones";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClassW(&wc);
        reg = 1;
    }
    g_gz_b = b;
    g_gz_done = 0;
    g_gz_result = 0;
    g_gz_prev = -1;
    g_gz_pct = -1;
    g_gz_demo = shot;
    g_gz_n = 0;
    if (g_gz_demo) { /* Beispielgeraet wie --joy-shot */
        memset(g_gz_list, 0, sizeof g_gz_list);
        strcpy_s(g_gz_list[0].name, sizeof g_gz_list[0].name, "Example HOTAS Throttle");
        strcpy_s(g_gz_list[0].product, sizeof g_gz_list[0].product, "Example HOTAS Throttle");
        g_gz_list[0].axmask = 0x7Fu;
        g_gz_n = 1;
    } else if (ijoy_init() == 0) {
        int n = ijoy_scan();
        for (i = 0; i < n && g_gz_n < IJOY_MAX_DEV; i++) {
            const ijoy_info_t *in = ijoy_info(i);
            if (!in) {
                break;
            }
            g_gz_list[g_gz_n++] = *in;
        }
    }
    rc.right = SX(GZ_W);
    rc.bottom = SX(GZ_H);
    AdjustWindowRectEx(&rc, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, exs);
    if (shot) {
        offscreen_pos(&x, &y);
    } else if (owner) {
        RECT pr;
        GetWindowRect(owner, &pr);
        x = pr.left + ((pr.right - pr.left) - (rc.right - rc.left)) / 2;
        y = pr.top + ((pr.bottom - pr.top) - (rc.bottom - rc.top)) / 2;
    }
    {
        wchar_t title[96];
        u8_to_w(LT("gui.gz_title"), title, 96);
        hd = CreateWindowExW(exs, L"SbGearZones", title, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, x, y,
                             rc.right - rc.left, rc.bottom - rc.top, owner, NULL, GetModuleHandleW(NULL), NULL);
    }
    if (!hd) {
        return 0;
    }
    g_gz_hd = hd;
    {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    }
    mk(hd, K_STATIC, IDG_EXP, PG_DIALOG, 12, 10, GZ_W - 24, 52, LT("gui.gz_exp"), WS_VISIBLE);
    mk(hd, K_STATIC, IDG_DEVL, PG_DIALOG, 12, 76, 84, 22, LT("gui.gz_dev"), WS_VISIBLE);
    mk(hd, K_COMBO, IDG_DEV, PG_DIALOG, 100, 70, 300, 30, "", WS_VISIBLE);
    mk(hd, K_STATIC, IDG_AXL, PG_DIALOG, 416, 76, 60, 22, LT("gui.gz_axis"), WS_VISIBLE);
    mk(hd, K_COMBO, IDG_AX, PG_DIALOG, 480, 70, 148, 30, "", WS_VISIBLE);
    mk(hd, K_TOGGLE, IDG_INV, PG_DIALOG, 12, 112, 170, 28, LT("gui.joy_inv"), WS_VISIBLE);
    mk(hd, K_BTN, IDG_DETENT, PG_DIALOG, 190, 110, 250, 30, LT("gui.gz_detent"), WS_VISIBLE);
    mk(hd, K_BTN, IDG_DFLT, PG_DIALOG, 448, 110, 180, 30, LT("gui.gz_dflt"), WS_VISIBLE);
    for (k = 0; k < LCTRL_GZ_N; k++) {
        mk(hd, K_STATIC, IDG_BL0 + k, PG_DIALOG, 12 + k * 104, 156, 46, 22, kBl[k], WS_VISIBLE);
        mk(hd, K_EDIT, IDG_B0 + k, PG_DIALOG, 60 + k * 104, 152, 44, 28, "", WS_VISIBLE | ES_NUMBER);
    }
    mk(hd, K_STATIC, IDG_HYSTL, PG_DIALOG, 12, 194, 200, 22, LT("gui.gz_hyst"), WS_VISIBLE);
    mk(hd, K_EDIT, IDG_HYST, PG_DIALOG, 216, 190, 44, 28, "", WS_VISIBLE | ES_NUMBER);
    mk(hd, K_STATIC, IDG_STAT, PG_DIALOG, 12, 300, GZ_W - 24, 64, "", WS_VISIBLE);
    mk(hd, K_BTN, IDG_REMOVE, PG_DIALOG, 12, 392, 150, 34, LT("gui.gz_remove"), WS_VISIBLE);
    mk(hd, K_ACCENT, IDG_APPLY, PG_DIALOG, GZ_W - 12 - 140 - 8 - 150, 392, 150, 34, LT("gui.gz_apply"), WS_VISIBLE);
    mk(hd, K_BTN, IDG_CANCEL, PG_DIALOG, GZ_W - 12 - 140, 392, 140, 34, LT("gui.btn_cancel"), WS_VISIBLE);
    /* Geraete mit Achsen; vorhandener Ganghebel (gleiche Achse, lueckenlos) wird vorbelegt */
    g_gz_ndev = 0;
    g_gz_set++;
    for (i = 0; i < g_gz_n; i++) {
        if (g_gz_list[i].axmask) {
            char e[140];
            _snprintf_s(e, sizeof e, _TRUNCATE, "%d: %s", i + 1,
                        g_gz_list[i].name[0] ? g_gz_list[i].name : g_gz_list[i].product);
            combo_add(bctl(hd, IDG_DEV), e);
            g_gz_devmap[g_gz_ndev++] = i;
        }
    }
    have = lctrl_gz_get(b, &g);
    if (have) {
        int d = ijoy_match_list(g_gz_list, g_gz_n, b->joy[g.slot], g.slot);
        for (i = 0; i < g_gz_ndev; i++) {
            if (g_gz_devmap[i] == d) { dev0 = i; }
        }
        ax0 = g.axis;
    } else {
        lctrl_gz_default(&g, 0, 0);
        g.inv = 1; /* Schubhebel liefern "vorn" meist das Minimum (EINGABE.md S15) */
    }
    if (g_gz_ndev > 0) {
        ComboBox_SetCurSel(bctl(hd, IDG_DEV), dev0);
    }
    g_gz_set--;
    gz_fill_axes(ax0);
    gz_put(&g);
    gz_status(LT(g_gz_ndev == 0 ? "gui.gz_nodev" : have ? "gui.gz_have" : "gui.gz_new"));
    EnableWindow(bctl(hd, IDG_REMOVE), have);
    gz_poll();
    if (owner) {
        EnableWindow(owner, FALSE);
    }
    if (shot) {
        if (!is_offscreen(hd)) {
            printf("gearz-shot: FEHLER Fenster nicht au" U8_SZ "erhalb des Bildschirms - Abbruch\n");
            g_gz_done = 1;
        } else {
            ShowWindow(hd, SW_SHOWNOACTIVATE);
            SetTimer(hd, 9, 400, NULL);
        }
    } else {
        ShowWindow(hd, SW_SHOW);
        SetTimer(hd, GZ_TIMER, 100, NULL); /* Live-Anzeige nur solange offen */
    }
    UpdateWindow(hd);
    while (!g_gz_done && GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(hd, &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    KillTimer(hd, GZ_TIMER);
    if (owner) {
        EnableWindow(owner, TRUE);
    }
    DestroyWindow(hd);
    g_gz_hd = NULL;
    g_ui_n = ui_mark;
    return g_gz_result;
}
