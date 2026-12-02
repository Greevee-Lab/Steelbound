/* launcher_gui_msg.c - W632 LAUNCHER-DIALOG: Rueckfragen, Hinweise und Fehler im Steelbound-Stil.
 *
 * Nutzerbefund 30.11.: der Windows-Standarddialog (MessageBox) passte nicht zum Launcher und mischte die Sprachen
 * (Text aus en.lang, Knoepfe "Ja/Nein" aus dem Windows-Sprachpaket). Alle Launcher-Dialoge laufen jetzt ueber
 * ui_msgbox (launcher_gui_draw.c) in diese eine Funktion: dunkle Karte, Amber-Akzent (Leiste am Titel, Standard-
 * knopf), Launcher-Schriften, Knopftexte aus en/de.lang (gui.dlg_*), modal ueber dem Launcher-Fenster.
 *
 * Bedienung wie MessageBox: Enter/Leertaste = Knopf mit Fokus (anfangs der Standardknopf, MB_DEFBUTTON2/3),
 * Esc/Alt+F4 = Abbrechen (bei Ja/Nein: Nein, bei OK: OK), Tab/Pfeile wechseln den Knopf, Anfangsbuchstabe des
 * Knopfs (Y/N bzw. J/N) waehlt ihn direkt, Strg+C kopiert Titel und Text. Ziehen am Dialog verschiebt ihn.
 *
 * Test-/Shot-Betrieb (g_o.shot != 0): nie ein Fenster. ui_msgbox schreibt den Text auf die Konsole und antwortet
 * wie bisher (bzw. mit g_dlg_auto, falls gesetzt); der Selbsttest prueft Aufbau, Tasten und Zeichnung ueber
 * sbdlg_layout/sbdlg_key/sbdlg_paint ohne Fenster. Der Windows-Dialog bleibt nur, wo es noch keinen Launcher-Rahmen
 * gibt (kein sichtbares Eigentuemerfenster bzw. keine Schriften, z. B. Startfehler vor dem Fensteraufbau). ASCII only. */
#include "launcher_gui_int.h"
#include <ctype.h>

#define DLG_PAD 24
#define DLG_TITLE_Y 20
#define DLG_TITLE_H 26
#define DLG_ICON 28
#define DLG_BTN_H 32
#define DLG_BTN_GAP 8
#define DLG_BTN_MINW 96
#define DLG_MINW 400
#define DLG_MAXW 560

int g_dlg_auto;            /* Selbsttest: Antwort (IDYES/IDNO/IDOK/IDCANCEL) statt der Test-Voreinstellung, 0 = aus */
int g_dlg_count;           /* Selbsttest: Anzahl Dialoge seit Start (auch im Testbetrieb gezaehlt) */
UINT g_dlg_last_flags;     /* Selbsttest: Flags des letzten Dialogs */
char g_dlg_last_title[160]; /* Selbsttest: Titel des letzten Dialogs */

static const char *dlg_lbl(int id)
{
    switch (id) {
    case IDYES: return LT("gui.dlg_yes");
    case IDNO: return LT("gui.dlg_no");
    case IDCANCEL: return LT("gui.dlg_cancel");
    default: return LT("gui.dlg_ok");
    }
}

static int dlg_text_px(HFONT f, const char *u8, int wrap_w, int *out_w)
{
    HDC dc = GetDC(NULL);
    wchar_t *wt = u8_wdup(u8 ? u8 : "");
    RECT r = { 0, 0, wrap_w > 0 ? wrap_w : 4000, 0 };
    HGDIOBJ o = SelectObject(dc, f);
    if (wt) {
        DrawTextW(dc, wt, -1, &r, DT_CALCRECT | DT_NOPREFIX | (wrap_w > 0 ? DT_WORDBREAK : 0));
        free(wt);
    }
    SelectObject(dc, o);
    ReleaseDC(NULL, dc);
    if (out_w) {
        *out_w = r.right - r.left;
    }
    return r.bottom - r.top;
}

/* Aufbau (Pixel bei der Launcher-DPI). max_h: hoechste Dialoghoehe (0 = ohne Grenze). 0 = ok. */
int sbdlg_layout(sbdlg_t *d, const char *text, const char *title, UINT flags, int max_h)
{
    int i, bx, one_w = 0, tw, th, tx;
    UINT type = flags & MB_TYPEMASK, icon = flags & MB_ICONMASK, def = flags & MB_DEFMASK;
    memset(d, 0, sizeof *d);
    d->text = text ? text : "";
    d->title = title ? title : "";
    if (type == MB_YESNO) {
        d->id[0] = IDYES; d->id[1] = IDNO; d->n = 2; d->esc = IDNO;
    } else if (type == MB_YESNOCANCEL) {
        d->id[0] = IDYES; d->id[1] = IDNO; d->id[2] = IDCANCEL; d->n = 3; d->esc = IDCANCEL;
    } else if (type == MB_OKCANCEL) {
        d->id[0] = IDOK; d->id[1] = IDCANCEL; d->n = 2; d->esc = IDCANCEL;
    } else {
        d->id[0] = IDOK; d->n = 1; d->esc = IDOK;
    }
    for (i = 0; i < d->n; i++) {
        d->lbl[i] = dlg_lbl(d->id[i]);
    }
    d->def = def == MB_DEFBUTTON2 ? 1 : def == MB_DEFBUTTON3 ? 2 : 0;
    if (d->def >= d->n) {
        d->def = 0;
    }
    d->focus = d->def;
    d->hot = -1;
    d->down = -1;
    d->icon = icon == MB_ICONERROR ? 3 : icon == MB_ICONWARNING ? 2 : icon == MB_ICONQUESTION ? 4
            : icon == MB_ICONINFORMATION ? 1 : 0;
    if (!g_f[F_BODY] || !g_f[F_CARD] || !g_f[F_SEMI]) {
        return -1;
    }
    /* Breite: so schmal wie moeglich (eine Zeile), zwischen DLG_MINW und DLG_MAXW */
    tx = SX(DLG_PAD) + (d->icon ? SX(DLG_ICON + 14) : 0);
    dlg_text_px(g_f[F_BODY], d->text, 0, &one_w);
    {
        int title_w = 0;
        dlg_text_px(g_f[F_CARD], d->title, 0, &title_w);
        if (title_w + SX(DLG_PAD) * 2 + SX(12) > one_w + tx + SX(DLG_PAD)) {
            one_w = title_w + SX(DLG_PAD + 12) - tx + SX(DLG_PAD);
        }
    }
    d->w = one_w + tx + SX(DLG_PAD);
    if (d->w < SX(DLG_MINW)) d->w = SX(DLG_MINW);
    if (d->w > SX(DLG_MAXW)) d->w = SX(DLG_MAXW);
    /* Knoepfe: Breite je Text, rechtsbuendig */
    d->btn_w_sum = 0;
    for (i = 0; i < d->n; i++) {
        int lw = 0;
        dlg_text_px(g_f[F_SEMI], d->lbl[i], 0, &lw);
        d->bw[i] = lw + SX(32);
        if (d->bw[i] < SX(DLG_BTN_MINW)) d->bw[i] = SX(DLG_BTN_MINW);
        d->btn_w_sum += d->bw[i] + (i ? SX(DLG_BTN_GAP) : 0);
    }
    if (d->btn_w_sum + 2 * SX(DLG_PAD) > d->w) {
        d->w = d->btn_w_sum + 2 * SX(DLG_PAD);
    }
    tw = d->w - tx - SX(DLG_PAD);
    th = dlg_text_px(g_f[F_BODY], d->text, tw, NULL);
    d->tx = tx;
    d->ty = SX(DLG_TITLE_Y + DLG_TITLE_H + 14);
    d->tw = tw;
    d->th = th < SX(DLG_ICON) ? SX(DLG_ICON) : th;
    d->h = d->ty + d->th + SX(24) + SX(DLG_BTN_H) + SX(20);
    if (max_h > 0 && d->h > max_h) { /* sehr lange Texte: kuerzen (Strg+C kopiert den ganzen Text) */
        d->th -= d->h - max_h;
        d->h = max_h;
        d->clipped = 1;
    }
    d->by = d->h - SX(20) - SX(DLG_BTN_H);
    bx = d->w - SX(DLG_PAD) - d->btn_w_sum;
    for (i = 0; i < d->n; i++) {
        d->bx[i] = bx;
        bx += d->bw[i] + SX(DLG_BTN_GAP);
    }
    return 0;
}

/* Knopf unter Pixel (x, y) im Dialog, -1 = keiner */
int sbdlg_hit(const sbdlg_t *d, int x, int y)
{
    int i;
    for (i = 0; i < d->n; i++) {
        if (x >= d->bx[i] && x < d->bx[i] + d->bw[i] && y >= d->by && y < d->by + SX(DLG_BTN_H)) {
            return i;
        }
    }
    return -1;
}

/* Taste: Ergebnis (IDYES/...) oder 0 (nur Fokus bewegt / nicht verbraucht). */
int sbdlg_key(sbdlg_t *d, int vk, int shift)
{
    int i;
    switch (vk) {
    case VK_RETURN:
    case VK_SPACE:
        return d->id[d->focus];
    case VK_ESCAPE:
        return d->esc;
    case VK_TAB:
        d->focus = (d->focus + (shift ? d->n - 1 : 1)) % d->n;
        return 0;
    case VK_LEFT:
    case VK_UP:
        d->focus = d->focus > 0 ? d->focus - 1 : 0;
        return 0;
    case VK_RIGHT:
    case VK_DOWN:
        d->focus = d->focus < d->n - 1 ? d->focus + 1 : d->n - 1;
        return 0;
    }
    if (vk >= 'A' && vk <= 'Z') { /* Anfangsbuchstabe des Knopfs (Y/N, J/N, O/C ...) */
        for (i = 0; i < d->n; i++) {
            const char *l = d->lbl[i];
            if (l && l[0] && (l[0] & 0x80) == 0 && toupper((unsigned char)l[0]) == vk) {
                return d->id[i];
            }
        }
    }
    return 0;
}

/* Zeichnen an (ox, oy) in c (Fenster: 0/0; Shot: ueber dem Seitenbild). */
void sbdlg_paint(canvas_t *c, const sbdlg_t *d, int ox, int oy)
{
    int i, t1 = SX(1) < 1 ? 1 : SX(1);
    cv_fill(c, ox, oy, d->w, d->h, C_DIALOG, 255, SX(8));
    cv_ring(c, ox, oy, d->w, d->h, C_ACCENT, 110, SX(8), t1);
    /* Amber-Leiste vor dem Titel (wie die Markierung der Seitenleiste) */
    cv_fill(c, ox + SX(DLG_PAD) - SX(12), oy + SX(DLG_TITLE_Y + 4), SX(3), SX(DLG_TITLE_H - 8), C_ACCENT, 255, SX(1));
    cv_text(c, g_f[F_CARD], d->title, ox + SX(DLG_PAD), oy + SX(DLG_TITLE_Y), d->w - 2 * SX(DLG_PAD), SX(DLG_TITLE_H),
            C_TEXT, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    if (d->icon) {
        static const char *const kGlyph[] = { "", "i", "!", "!", "?" };
        COLORREF ic = d->icon == 3 ? C_ERR : d->icon == 2 ? C_WARN : C_ACCENT;
        int ix = ox + SX(DLG_PAD), iy = oy + d->ty, isz = SX(DLG_ICON);
        cv_fill(c, ix, iy, isz, isz, ic, 255, isz / 2);
        cv_text(c, g_f[F_CARD], kGlyph[d->icon], ix, iy, isz, isz, C_ON_ACCENT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    cv_text(c, g_f[F_BODY], d->text, ox + d->tx, oy + d->ty + (d->th == SX(DLG_ICON) ? SX(4) : 0), d->tw, d->th,
            C_TEXT, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS);
    for (i = 0; i < d->n; i++) {
        int acc = i == d->def, x = ox + d->bx[i], y = oy + d->by, w = d->bw[i], h = SX(DLG_BTN_H);
        COLORREF bg = acc ? C_ACCENT : C_BTN, fg = acc ? C_ON_ACCENT : C_TEXT;
        if (i == d->hot) bg = acc ? C_ACCENT_HI : C_BTN_HI;
        if (i == d->down && i == d->hot) bg = acc ? C_ACCENT_LO : RGB(36, 40, 49);
        cv_fill(c, x, y, w, h, bg, 255, SX(6));
        if (!acc) {
            cv_ring(c, x, y, w, h, RGB(255, 255, 255), 22, SX(6), 1);
        }
        if (i == d->focus) {
            cv_ring(c, x, y, w, h, acc ? RGB(255, 236, 200) : C_ACCENT, 255, SX(6), SX(2) < 2 ? 2 : SX(2));
        }
        cv_text(c, g_f[F_SEMI], d->lbl[i], x, y, w, h, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
}

/* ------------------------------------------------------------------ */
/* Fenster (nur Normalbetrieb)                                          */
/* ------------------------------------------------------------------ */
typedef struct {
    sbdlg_t d;
    int result;
    int tracking;
} dlgrun_t;

static void dlg_copy(HWND hd, const sbdlg_t *d)
{
    size_t n = strlen(d->title) + strlen(d->text) + 8;
    char *s = (char *)malloc(n);
    wchar_t *w;
    HGLOBAL g;
    if (!s) {
        return;
    }
    _snprintf_s(s, n, _TRUNCATE, "%s\r\n\r\n%s", d->title, d->text);
    w = u8_wdup(s);
    free(s);
    if (!w) {
        return;
    }
    g = GlobalAlloc(GMEM_MOVEABLE, (wcslen(w) + 1) * sizeof(wchar_t));
    if (g && OpenClipboard(hd)) {
        void *p = GlobalLock(g);
        if (p) {
            memcpy(p, w, (wcslen(w) + 1) * sizeof(wchar_t));
            GlobalUnlock(g);
            EmptyClipboard();
            if (SetClipboardData(CF_UNICODETEXT, g)) {
                g = NULL;
            }
        }
        CloseClipboard();
    }
    if (g) {
        GlobalFree(g);
    }
    free(w);
}

static LRESULT CALLBACK dlg_proc(HWND hd, UINT msg, WPARAM wp, LPARAM lp)
{
    dlgrun_t *r = (dlgrun_t *)GetWindowLongPtrW(hd, GWLP_USERDATA);
    switch (msg) {
    case WM_NCCREATE:
        SetWindowLongPtrW(hd, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW *)lp)->lpCreateParams);
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hd, &ps);
        canvas_t c;
        memset(&c, 0, sizeof c);
        if (r && cv_make(&c, r->d.w, r->d.h)) {
            cv_fill(&c, 0, 0, r->d.w, r->d.h, C_DIALOG, 255, 0);
            sbdlg_paint(&c, &r->d, 0, 0);
            GdiFlush();
            BitBlt(dc, 0, 0, r->d.w, r->d.h, c.dc, 0, 0, SRCCOPY);
            cv_free(&c);
        }
        EndPaint(hd, &ps);
        return 0;
    }
    case WM_NCHITTEST: { /* ausserhalb der Knoepfe: am Dialog ziehen */
        POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(hd, &p);
        if (r && sbdlg_hit(&r->d, p.x, p.y) < 0) {
            return HTCAPTION;
        }
        return HTCLIENT;
    }
    case WM_MOUSEMOVE:
        if (r) {
            int h = sbdlg_hit(&r->d, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (!r->tracking) {
                TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, hd, 0 };
                TrackMouseEvent(&t);
                r->tracking = 1;
            }
            if (h != r->d.hot) {
                r->d.hot = h;
                InvalidateRect(hd, NULL, FALSE);
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        if (r) {
            r->tracking = 0;
            r->d.hot = -1;
            InvalidateRect(hd, NULL, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (r) {
            r->d.down = sbdlg_hit(&r->d, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            if (r->d.down >= 0) {
                r->d.focus = r->d.down;
                SetCapture(hd);
            }
            InvalidateRect(hd, NULL, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (r && r->d.down >= 0) {
            int h = sbdlg_hit(&r->d, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            ReleaseCapture();
            if (h == r->d.down) {
                r->result = r->d.id[h];
            }
            r->d.down = -1;
            InvalidateRect(hd, NULL, FALSE);
        }
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (r) {
            int res;
            if (wp == 'C' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                dlg_copy(hd, &r->d);
                return 0;
            }
            if (msg == WM_SYSKEYDOWN && wp != VK_F4) {
                break;
            }
            if (msg == WM_SYSKEYDOWN) {
                r->result = r->d.esc; /* Alt+F4 */
                return 0;
            }
            res = sbdlg_key(&r->d, (int)wp, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            if (res) {
                r->result = res;
            }
            InvalidateRect(hd, NULL, FALSE);
        }
        return 0;
    case WM_CLOSE:
        if (r) {
            r->result = r->d.esc;
        }
        return 0;
    }
    return DefWindowProcW(hd, msg, wp, lp);
}

/* Modaler Dialog ueber owner. Rueckgabe wie MessageBox; -1 = kein Launcher-Rahmen (Aufrufer nimmt MessageBox). */
int sbdlg_modal(HWND owner, const char *text, const char *title, UINT flags)
{
    static int reg;
    dlgrun_t r;
    RECT orc;
    MONITORINFO mi;
    HWND hd, prev_focus = GetFocus();
    MSG msg;
    int x, y, quit = 0;
    BOOL owner_on;
    if (!owner) {
        owner = g_hwnd;
    }
    if (g_o.shot != 0 || !owner || !IsWindowVisible(owner) || IsIconic(owner)) {
        return -1;
    }
    while (GetWindowLongW(owner, GWL_STYLE) & WS_CHILD) {
        owner = GetParent(owner);
    }
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    GetWindowRect(owner, &orc);
    if (!GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi)) {
        mi.rcWork = orc;
    }
    memset(&r, 0, sizeof r);
    if (sbdlg_layout(&r.d, text, title, flags, (mi.rcWork.bottom - mi.rcWork.top) - SX(80)) != 0) {
        return -1;
    }
    if (!reg) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = dlg_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"SbDialog";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        if (!RegisterClassW(&wc)) {
            return -1;
        }
        reg = 1;
    }
    x = orc.left + ((orc.right - orc.left) - r.d.w) / 2;
    y = orc.top + ((orc.bottom - orc.top) - r.d.h) / 2;
    if (x + r.d.w > mi.rcWork.right) x = mi.rcWork.right - r.d.w;
    if (y + r.d.h > mi.rcWork.bottom) y = mi.rcWork.bottom - r.d.h;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    {
        wchar_t *wt = u8_wdup(title ? title : "");
        hd = CreateWindowExW(0, L"SbDialog", wt ? wt : L"", WS_POPUP, x, y, r.d.w, r.d.h, owner,
                             NULL, GetModuleHandleW(NULL), &r);
        free(wt);
    }
    if (!hd) {
        return -1;
    }
    {
        int corner = 2; /* DWMWA_WINDOW_CORNER_PREFERENCE = 33, DWMWCP_ROUND (Windows 11; sonst wirkungslos) */
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hd, 33, &corner, sizeof corner);
        DwmSetWindowAttribute(hd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    }
    g_dlg_count++;
    g_dlg_last_flags = flags;
    strncpy_s(g_dlg_last_title, sizeof g_dlg_last_title, title ? title : "", _TRUNCATE);
    if (flags & (MB_ICONERROR | MB_ICONWARNING)) {
        MessageBeep(flags & MB_ICONMASK);
    }
    owner_on = IsWindowEnabled(owner); /* schon gesperrt (anderer modaler Dialog): Zustand nicht aendern */
    if (owner_on) {
        EnableWindow(owner, FALSE);
    }
    ShowWindow(hd, SW_SHOW);
    UpdateWindow(hd);
    SetFocus(hd);
    while (!r.result) {
        int got = GetMessageW(&msg, NULL, 0, 0);
        if (got <= 0) {
            quit = got == 0;
            r.result = r.d.esc;
            break;
        }
        if ((msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) && msg.hwnd != hd) {
            msg.hwnd = hd; /* Tasten gehoeren dem Dialog (Fokus bleibt bei ihm) */
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (owner_on) {
        EnableWindow(owner, TRUE); /* vor DestroyWindow: Aktivierung geht an den Eigentuemer zurueck */
    }
    DestroyWindow(hd);
    if (prev_focus && IsWindow(prev_focus)) {
        SetFocus(prev_focus);
    }
    if (quit) {
        PostQuitMessage((int)msg.wParam);
    }
    return r.result;
}
