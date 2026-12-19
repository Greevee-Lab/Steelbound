/* launcher_gui_draw.c - Zeichnen/Theme: Kleinkram, Zeichenflaeche, Schriften, Hintergrundbild, launcher_ui.cfg, Texte, Steuerelemente anlegen, Bild zusammensetzen, eigene Knoepfe.
 * W462 LAUNCHER-SPLIT: aus launcher_gui.c verschoben (unveraendert), gemeinsamer Zustand
 * in launcher_gui_int.h. */
#include "launcher_gui_int.h"
/* Kleinkram                                                          */
/* ------------------------------------------------------------------ */
void ui_settext(HWND h, const char *u8)
{
    wchar_t *w = u8_wdup(u8);
    const uictl_t *u = h ? ui_by_hwnd(h) : NULL;
    /* W641 LAUNCHER-SPEED: eigene Knoepfe/Texte zeichnen sich bei WM_SETTEXT sofort neu (mitten im Wechsel, vor dem
     * fertigen Seitenbild). Gleicher Text -> nur zum Neuzeichnen vormerken (Bild wie vorher, ohne Zwischenzeichnen).
     * Eingabefelder immer setzen (EN_CHANGE wie bisher). */
    if (u && u->kind != K_EDIT && u->kind != K_MEMO && u->kind != K_COMBO && u->kind != K_COMBOEDIT) {
        wchar_t cur[1024];
        int n = GetWindowTextLengthW(h);
        if (n < 1024 && GetWindowTextW(h, cur, 1024) == n && wcscmp(cur, w ? w : L"") == 0) {
            InvalidateRect(h, NULL, FALSE);
            free(w);
            return;
        }
    }
    SetWindowTextW(h, w ? w : L"");
    free(w);
}

void ui_gettext(HWND h, char *out, size_t cap)
{
    wchar_t w[2048];
    GetWindowTextW(h, w, 2048);
    w_to_u8(w, out, (int)cap);
}

void trim_u8(char *s)
{
    char *p = s, *e;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (p != s) {
        memmove(s, p, strlen(p) + 1);
    }
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t')) {
        e--;
    }
    *e = '\0';
}

uictl_t *ui_find(int id)
{
    int i;
    for (i = 0; i < g_ui_n; i++) {
        if (g_ui[i].id == id && g_ui[i].parent == g_hwnd) {
            return &g_ui[i];
        }
    }
    return NULL;
}

uictl_t *ui_by_hwnd(HWND h)
{
    int i;
    for (i = 0; i < g_ui_n; i++) {
        if (g_ui[i].h == h) {
            return &g_ui[i];
        }
    }
    return NULL;
}

HWND ctl(int id)
{
    uictl_t *u = ui_find(id);
    return u ? u->h : NULL;
}

int ui_checked(int id)
{
    uictl_t *u = ui_find(id);
    return u ? u->checked : 0;
}

void ui_set_checked(int id, int on)
{
    uictl_t *u = ui_find(id);
    if (u) {
        u->checked = on ? 1 : 0;
        InvalidateRect(u->h, NULL, FALSE);
    }
}

/* Nachrichtenfenster nur im Normalbetrieb (Test-/Shot-Modi: Text auf
 * die Konsole, Antwort = Standard bzw. g_dlg_auto, nie ein Fenster).
 * W632: im Normalbetrieb der eigene Launcher-Dialog (launcher_gui_msg.c); MessageBox nur ohne Launcher-Rahmen. */
int ui_msgbox(HWND owner, const char *text, const char *title,
                     UINT flags)
{
    if (g_o.shot != 0) {
        printf("[%s] %s\n", title, text);
        g_dlg_count++;
        g_dlg_last_flags = flags;
        strncpy_s(g_dlg_last_title, sizeof g_dlg_last_title, title ? title : "", _TRUNCATE);
        if (g_dlg_auto) {
            return g_dlg_auto;
        }
        return (flags & MB_YESNO) ? IDNO : IDOK;
    }
    {
        int r = sbdlg_modal(owner, text, title, flags);
        if (r > 0) {
            return r;
        }
    }
    {
        wchar_t *wt = u8_wdup(text), *wc = u8_wdup(title);
        int r = MessageBoxW(owner, wt, wc, flags);
        free(wt);
        free(wc);
        return r;
    }
}

/* ------------------------------------------------------------------ */
/* Zeichenflaeche (32-bit-DIB, eigenes Alpha-Mischen mit Kantenglaettung) */
/* ------------------------------------------------------------------ */

canvas_t g_base, g_bb; /* Hintergrund-Schicht / fertiges Bild */

void cv_free(canvas_t *c)
{
    if (c->dc) {
        SelectObject(c->dc, c->old);
        DeleteDC(c->dc);
    }
    if (c->bmp) {
        DeleteObject(c->bmp);
    }
    memset(c, 0, sizeof *c);
}

int cv_make(canvas_t *c, int w, int h)
{
    BITMAPINFO bi;
    void *bits = NULL;
    if (c->dc && c->w == w && c->h == h) {
        return 1;
    }
    cv_free(c);
    if (w <= 0 || h <= 0) {
        return 0;
    }
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    c->dc = CreateCompatibleDC(NULL);
    c->bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!c->dc || !c->bmp || !bits) {
        cv_free(c);
        return 0;
    }
    c->px = (uint32_t *)bits;
    c->old = SelectObject(c->dc, c->bmp);
    c->w = w;
    c->h = h;
    return 1;
}

/* Gefuelltes (abgerundetes) Rechteck, alpha 0..255, Pixel-Koordinaten. */
void cv_fill(canvas_t *c, int x, int y, int w, int h, COLORREF col,
                    int alpha, int rad)
{
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > c->w ? c->w : x + w, y1 = y + h > c->h ? c->h : y + h;
    int R = GetRValue(col), G = GetGValue(col), B = GetBValue(col);
    int xx, yy;
    if (!c->px || x0 >= x1 || y0 >= y1) {
        return;
    }
    GdiFlush();
    for (yy = y0; yy < y1; yy++) {
        uint32_t *row = c->px + (size_t)yy * (size_t)c->w;
        int inner_y = rad <= 0 || (yy >= y + rad && yy < y + h - rad);
        for (xx = x0; xx < x1; xx++) {
            int a;
            if (inner_y || (xx >= x + rad && xx < x + w - rad)) {
                a = alpha * 256 / 255;
            } else {
                float cv = rr_cov((float)xx + 0.5f, (float)yy + 0.5f,
                                  (float)x, (float)y, (float)w, (float)h,
                                  (float)rad);
                a = (int)(alpha * cv * 256.f / 255.f);
            }
            if (a > 0) {
                px_blend(row + xx, R, G, B, a);
            }
        }
    }
}

/* Rahmen der Dicke t (abgerundet). */
void cv_ring(canvas_t *c, int x, int y, int w, int h, COLORREF col,
                    int alpha, int rad, int t)
{
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > c->w ? c->w : x + w, y1 = y + h > c->h ? c->h : y + h;
    int R = GetRValue(col), G = GetGValue(col), B = GetBValue(col);
    int xx, yy;
    float ir = (float)(rad - t);
    if (!c->px || x0 >= x1 || y0 >= y1) {
        return;
    }
    if (ir < 0) {
        ir = 0;
    }
    GdiFlush();
    for (yy = y0; yy < y1; yy++) {
        uint32_t *row = c->px + (size_t)yy * (size_t)c->w;
        for (xx = x0; xx < x1; xx++) {
            float co, ci, cv;
            int a;
            /* Innenbereich weit weg von Kanten: ueberspringen */
            if (xx >= x + rad + t && xx < x + w - rad - t && yy >= y + t + 1 &&
                yy < y + h - t - 1) {
                continue;
            }
            if (yy >= y + rad + t && yy < y + h - rad - t && xx >= x + t + 1 &&
                xx < x + w - t - 1) {
                continue;
            }
            co = rr_cov((float)xx + 0.5f, (float)yy + 0.5f, (float)x,
                        (float)y, (float)w, (float)h, (float)rad);
            ci = rr_cov((float)xx + 0.5f, (float)yy + 0.5f, (float)(x + t),
                        (float)(y + t), (float)(w - 2 * t),
                        (float)(h - 2 * t), ir);
            cv = co - ci;
            if (cv <= 0) {
                continue;
            }
            a = (int)(alpha * cv * 256.f / 255.f);
            if (a > 0) {
                px_blend(row + xx, R, G, B, a);
            }
        }
    }
}

void cv_text(canvas_t *c, HFONT f, const char *u8, int x, int y,
                    int w, int h, COLORREF col, UINT fmt)
{
    RECT r;
    wchar_t *wt;
    if (!c->dc || !u8 || !*u8) {
        return;
    }
    wt = u8_wdup(u8);
    if (!wt) {
        return;
    }
    r.left = x;
    r.top = y;
    r.right = x + w;
    r.bottom = y + h;
    SelectObject(c->dc, f);
    SetBkMode(c->dc, TRANSPARENT);
    SetTextColor(c->dc, col);
    DrawTextW(c->dc, wt, -1, &r, fmt | DT_NOPREFIX);
    free(wt);
}

void cv_textw(canvas_t *c, HFONT f, const wchar_t *wt, int n, int x,
                     int y, int w, int h, COLORREF col, UINT fmt)
{
    RECT r;
    r.left = x;
    r.top = y;
    r.right = x + w;
    r.bottom = y + h;
    SelectObject(c->dc, f);
    SetBkMode(c->dc, TRANSPARENT);
    SetTextColor(c->dc, col);
    DrawTextW(c->dc, wt, n, &r, fmt | DT_NOPREFIX);
}

/* Logische Wrapper auf das fertige Bild g_bb. */
/* W281: Layout b bildet das Entwurfsraster ab (launcher_layout.c). */
int lay_b(void)
{
    return g_lay.id == LLAY_B;
}
int lay_tw(void)
{
    return lay_b() ? g_lay.tw : WIN_W;
}
int lay_th(void)
{
    return lay_b() ? g_lay.th : WIN_H;
}
static int lay_nav(void)
{
    return lay_b() ? g_lay.nav : NAV_W;
}
/* Pixel-Rechteck eines Entwurfs-Rechtecks (sw/sh: Breite/Hoehe strecken). */
void lay_px(int x, int y, int w, int h, int sw, int sh, RECT *r)
{
    int o[4];
    if (lay_b()) {
        llay_map_rect(&g_lay, x, y, w, h, sw, sh, o);
        x = o[0];
        y = o[1];
        w = o[2];
        h = o[3];
    }
    r->left = SX(x);
    r->top = SX(y);
    r->right = SX(x + w);
    r->bottom = SX(y + h);
}
/* Gezeichnete Flaeche/Text (Streckregel llay_map_paint). */
void lay_paint_px(int x, int y, int w, int h, RECT *r)
{
    int o[4];
    llay_map_paint(&g_lay, x, y, w, h, o);
    r->left = SX(o[0]);
    r->top = SX(o[1]);
    r->right = SX(o[0] + o[2]);
    r->bottom = SX(o[1] + o[3]);
}

void L_fill(int x, int y, int w, int h, COLORREF c, int a, int r)
{
    if (lay_b()) {
        RECT q;
        lay_paint_px(x, y, w, h, &q);
        cv_fill(&g_bb, q.left, q.top, q.right - q.left, q.bottom - q.top, c, a, SX(r));
        return;
    }
    cv_fill(&g_bb, SX(x), SX(y), SX(x + w) - SX(x), SX(y + h) - SX(y), c, a,
            SX(r));
}

void L_ring(int x, int y, int w, int h, COLORREF c, int a, int r)
{
    int t = SX(1) < 1 ? 1 : SX(1);
    if (lay_b()) {
        RECT q;
        lay_paint_px(x, y, w, h, &q);
        cv_ring(&g_bb, q.left, q.top, q.right - q.left, q.bottom - q.top, c, a, SX(r), t);
        return;
    }
    cv_ring(&g_bb, SX(x), SX(y), SX(x + w) - SX(x), SX(y + h) - SX(y), c, a,
            SX(r), t);
}

void L_text(int font, const char *u8, int x, int y, int w, int h,
                   COLORREF c, UINT fmt)
{
    if (lay_b()) {
        RECT q;
        lay_paint_px(x, y, w, h, &q);
        if ((fmt & DT_WORDBREAK) && h >= 28 && u8 && *u8 && g_bb.dc) {
            /* W281: Absatz waechst mit der Flaeche (wie Karten) und darf in den
             * leeren Entwurfsabstand darunter (16) laufen - weniger Abschneiden. */
            wchar_t *wt = u8_wdup(u8);
            RECT m = { 0, 0, q.right - q.left, 0 };
            int cap = SX(llay_mapy(&g_lay, y + h + 16)) - q.top;
            int st = SX(llay_mapy(&g_lay, y + h)) - q.top;
            if (wt) {
                SelectObject(g_bb.dc, g_f[font]);
                DrawTextW(g_bb.dc, wt, -1, &m, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
                free(wt);
                q.bottom = q.top + (st > m.bottom ? st : (m.bottom < cap ? m.bottom : cap));
            }
        }
        cv_text(&g_bb, g_f[font], u8, q.left, q.top, q.right - q.left, q.bottom - q.top, c,
                fmt);
        return;
    }
    cv_text(&g_bb, g_f[font], u8, SX(x), SX(y), SX(x + w) - SX(x),
            SX(y + h) - SX(y), c, fmt);
}

/* ------------------------------------------------------------------ */
/* Schriften                                                          */
/* ------------------------------------------------------------------ */
static HFONT mkfont(const wchar_t *const *faces, int pt10, int weight,
                    wchar_t *used, int used_cap)
{
    HDC dc = GetDC(NULL);
    HFONT f = NULL;
    int i;
    for (i = 0; faces[i]; i++) {
        wchar_t got[64];
        if (g_o.font_classic && wcsstr(faces[i], L"Variable") && faces[i + 1]) {
            continue; /* W745 --ui-font classic: Windows 10/Server haben keine Segoe UI Variable */
        }
        f = CreateFontW(-MulDiv(pt10, g_dpi_font, 720), 0, 0, 0, weight, FALSE, /* W281 */
                        FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, faces[i]);
        if (!f) {
            continue;
        }
        if (!faces[i + 1]) {
            break; /* letzte Wahl: nehmen */
        }
        {
            HGDIOBJ o = SelectObject(dc, f);
            got[0] = 0;
            GetTextFaceW(dc, 64, got);
            SelectObject(dc, o);
        }
        if (_wcsicmp(got, faces[i]) == 0) {
            break;
        }
        DeleteObject(f);
        f = NULL;
    }
    if (f && used) {
        HGDIOBJ o = SelectObject(dc, f);
        GetTextFaceW(dc, used_cap, used);
        SelectObject(dc, o);
    }
    ReleaseDC(NULL, dc);
    if (!f) {
        f = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    }
    return f;
}

void fonts_free(void)
{
    int i;
    for (i = 0; i < F_N; i++) {
        if (g_f[i]) {
            DeleteObject(g_f[i]);
            g_f[i] = NULL;
        }
    }
}

void fonts_make(void)
{
    static const wchar_t *const text[] = { L"Segoe UI Variable Text",
                                           L"Segoe UI", NULL };
    static const wchar_t *const semi[] = {
        L"Segoe UI Variable Text Semibold", L"Segoe UI Semibold",
        L"Segoe UI", NULL
    };
    static const wchar_t *const disp[] = {
        L"Segoe UI Variable Display Semib", L"Segoe UI Variable Display",
        L"Segoe UI Semibold", L"Segoe UI", NULL
    };
    static const wchar_t *const bold[] = { L"Segoe UI Variable Display",
                                           L"Segoe UI", NULL };
    static const wchar_t *const icon[] = { L"Segoe Fluent Icons",
                                           L"Segoe MDL2 Assets", NULL };
    static const wchar_t *const mono[] = { L"Cascadia Mono", L"Consolas",
                                           NULL };
    wchar_t used[64];
    fonts_free();
    g_f[F_BODY] = mkfont(text, 100, FW_NORMAL, g_face_body, 64);
    g_f[F_SMALL] = mkfont(text, 90, FW_NORMAL, NULL, 0);
    g_f[F_TINY] = mkfont(text, 82, FW_NORMAL, NULL, 0);
    g_f[F_SEMI] = mkfont(semi, 100, FW_SEMIBOLD, NULL, 0);
    g_f[F_CARD] = mkfont(disp, 110, FW_SEMIBOLD, NULL, 0);
    g_f[F_BRAND] = mkfont(disp, 105, FW_SEMIBOLD, NULL, 0);
    g_f[F_HERO] = mkfont(bold, 300, FW_BOLD, NULL, 0);
    g_f[F_BIG] = mkfont(disp, 140, FW_SEMIBOLD, NULL, 0);
    g_f[F_GAME] = mkfont(disp, 150, FW_SEMIBOLD, NULL, 0); /* W398 */
    g_f[F_MONO] = mkfont(mono, 90, FW_NORMAL, NULL, 0);
    used[0] = 0;
    g_f[F_ICON] = mkfont(icon, 110, FW_NORMAL, used, 64);
    g_f[F_ICONSM] = mkfont(icon, 75, FW_NORMAL, NULL, 0);
    g_has_icons = _wcsicmp(used, L"Segoe Fluent Icons") == 0 ||
                  _wcsicmp(used, L"Segoe MDL2 Assets") == 0;
    g_icon_fluent = _wcsicmp(used, L"Segoe Fluent Icons") == 0;
}

/* ------------------------------------------------------------------ */
/* Hintergrundbild (Datei res/launcher_bg.png neben der Exe, per WIC)  */
/* ------------------------------------------------------------------ */
static const GUID kCLSID_WICFactory = {
    0xcacaf262, 0x9370, 0x4615, { 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a }
};
static const GUID kIID_WICFactory = {
    0xec5ec8a9, 0xc395, 0x4314, { 0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70 }
};
static const GUID kFmt32BGR = {
    0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0e }
};
static const GUID kPngContainer = {
    0x1b7cfaf4, 0x713f, 0x473c, { 0xbb, 0xcd, 0x61, 0x37, 0x42, 0x5f, 0xae, 0xaf }
};

static IWICImagingFactory *g_wic;
uint32_t *g_img;  /* Quelle 32bpp BGR */
int g_img_w, g_img_h;
uint32_t *g_bgs;  /* skaliert + ausgeblichen fuer g_bgs_w x g_bgs_h */
static int g_bgs_w, g_bgs_h;

static int wic_init(void)
{
    if (g_wic) {
        return 1;
    }
    if (FAILED(CoCreateInstance(&kCLSID_WICFactory, NULL,
                                CLSCTX_INPROC_SERVER, &kIID_WICFactory,
                                (void **)&g_wic))) {
        g_wic = NULL;
        return 0;
    }
    return 1;
}

/* W535 AVVT: Datei ganz einlesen (bis LAUNCHER_BG_MAX). -> malloc-Puffer oder NULL. */
static BYTE *bg_read_file(const wchar_t *path, DWORD *n_out)
{
    HANDLE f;
    LARGE_INTEGER sz;
    BYTE *buf = NULL;
    DWORD got = 0;
    *n_out = 0;
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    if (GetFileSizeEx(f, &sz) && sz.QuadPart > 0 && sz.QuadPart <= (LONGLONG)LAUNCHER_BG_MAX) {
        buf = (BYTE *)malloc((size_t)sz.QuadPart);
        if (buf && (!ReadFile(f, buf, (DWORD)sz.QuadPart, &got, NULL) || got != (DWORD)sz.QuadPart)) {
            free(buf);
            buf = NULL;
        }
    }
    CloseHandle(f);
    if (buf) {
        *n_out = got;
    }
    return buf;
}

/* W535 AVVT: Pfad des Hintergrundbilds (Exe-Ordner + LAUNCHER_BG_REL). 1 = ok. */
int bg_default_path(wchar_t *out, size_t cap)
{
    wchar_t *sep;
    DWORD n = GetModuleFileNameW(NULL, out, (DWORD)cap);
    if (n == 0 || n >= cap) {
        return 0;
    }
    sep = wcsrchr(out, L'\\');
    if (!sep) {
        return 0;
    }
    sep[1] = 0;
    return wcscat_s(out, cap, LAUNCHER_BG_REL) == 0;
}

/* PNG-Datei dekodieren (W535: statt RCDATA-Ressource). 1 = ok, 0 = fehlt/unlesbar -> einfarbiger Verlauf.
 * path NULL = Standardpfad neben der Exe. Setzt bei Erfolg g_img/g_img_w/g_img_h. */
int bg_load_file(const wchar_t *path)
{
    wchar_t def[MAX_PATH + 32];
    BYTE *p;
    DWORD n = 0;
    IWICStream *st = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cvt = NULL;
    UINT w = 0, h = 0;
    int ok = 0;
    if (!wic_init()) {
        return 0;
    }
    if (!path) {
        if (!bg_default_path(def, sizeof(def) / sizeof(def[0]))) {
            return 0;
        }
        path = def;
    }
    p = bg_read_file(path, &n);
    if (!p) {
        return 0;
    }
    if (SUCCEEDED(IWICImagingFactory_CreateStream(g_wic, &st)) &&
        SUCCEEDED(IWICStream_InitializeFromMemory(st, p, n)) &&
        SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(
            g_wic, (IStream *)st, NULL, WICDecodeMetadataCacheOnDemand,
            &dec)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(dec, 0, &fr)) &&
        SUCCEEDED(IWICImagingFactory_CreateFormatConverter(g_wic, &cvt)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(
            cvt, (IWICBitmapSource *)fr, &kFmt32BGR, WICBitmapDitherTypeNone,
            NULL, 0.0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICFormatConverter_GetSize(cvt, &w, &h)) && w > 0 &&
        h > 0 && w <= 8192 && h <= 8192) {
        uint32_t *img = (uint32_t *)malloc((size_t)w * h * 4);
        if (img &&
            SUCCEEDED(IWICFormatConverter_CopyPixels(cvt, NULL, w * 4,
                                                     w * h * 4,
                                                     (BYTE *)img))) {
            free(g_img); /* erneutes Laden (Selbsttest) ersetzt das alte Bild */
            g_img = img;
            g_img_w = (int)w;
            g_img_h = (int)h;
            g_bgs_w = g_bgs_h = 0; /* Skalier-Cache neu bauen */
            ok = 1;
        } else {
            free(img);
        }
    }
    if (cvt) {
        IWICFormatConverter_Release(cvt);
    }
    if (fr) {
        IWICBitmapFrameDecode_Release(fr);
    }
    if (dec) {
        IWICBitmapDecoder_Release(dec);
    }
    if (st) {
        IWICStream_Release(st);
    }
    free(p); /* WIC-Stream ist freigegeben, Pixel liegen kopiert in g_img */
    return ok;
}

/* Hintergrundbild einmal laden (Standardpfad). 1 = ok. */
/* W650 PACK-MGR: Bild aus dem Speicher (Vorschaubilder von images.gamebanana.com: JPG/PNG/WebP, soweit WIC sie kennt)
 * -> 32bpp BGR (malloc, Aufrufer gibt frei) oder NULL. Groesse gedeckelt (maxdim), nur im Fenster-Thread. */
uint32_t *img_decode_mem(const void *p, size_t n, int *w_out, int *h_out, int maxdim)
{
    IWICStream *st = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cvt = NULL;
    UINT w = 0, h = 0;
    uint32_t *img = NULL;
    *w_out = *h_out = 0;
    if (!p || n == 0 || n > 8u * 1024u * 1024u || !wic_init()) {
        return NULL;
    }
    if (SUCCEEDED(IWICImagingFactory_CreateStream(g_wic, &st)) &&
        SUCCEEDED(IWICStream_InitializeFromMemory(st, (BYTE *)p, (DWORD)n)) &&
        SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(g_wic, (IStream *)st, NULL,
                                                             WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(dec, 0, &fr)) &&
        SUCCEEDED(IWICImagingFactory_CreateFormatConverter(g_wic, &cvt)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(cvt, (IWICBitmapSource *)fr, &kFmt32BGR, WICBitmapDitherTypeNone,
                                                 NULL, 0.0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(IWICFormatConverter_GetSize(cvt, &w, &h)) && w > 0 && h > 0 && (int)w <= maxdim &&
        (int)h <= maxdim) {
        img = (uint32_t *)malloc((size_t)w * h * 4);
        if (img && FAILED(IWICFormatConverter_CopyPixels(cvt, NULL, w * 4, w * h * 4, (BYTE *)img))) {
            free(img);
            img = NULL;
        }
        if (img) {
            *w_out = (int)w;
            *h_out = (int)h;
        }
    }
    if (cvt) {
        IWICFormatConverter_Release(cvt);
    }
    if (fr) {
        IWICBitmapFrameDecode_Release(fr);
    }
    if (dec) {
        IWICBitmapDecoder_Release(dec);
    }
    if (st) {
        IWICStream_Release(st);
    }
    return img;
}

int bg_load(void)
{
    static int tried;
    if (g_img) {
        return 1;
    }
    if (tried) {
        return 0; /* fehlende Datei nicht bei jedem Neuaufbau erneut suchen */
    }
    tried = 1;
    return bg_load_file(NULL);
}

/* Zuschnitt "fuellen ohne Strecken": groesster Ausschnitt der Quelle mit
 * dem Seitenverhaeltnis des Ziels (Mitte, vertikal leicht oben). */
void bg_cover_rect(int sw, int sh, int dw, int dh, WICRect *out)
{
    double sa = (double)sw / sh, da = (double)dw / dh;
    if (da > sa) { /* Ziel breiter: Hoehe beschneiden */
        int ch = (int)(sw / da + 0.5);
        out->X = 0;
        out->Width = sw;
        out->Height = ch > sh ? sh : ch;
        out->Y = (int)((sh - out->Height) * 0.45);
    } else {       /* Ziel schmaler: Breite beschneiden */
        int cw = (int)(sh * da + 0.5);
        out->Y = 0;
        out->Height = sh;
        out->Width = cw > sw ? sw : cw;
        out->X = (sw - out->Width) / 2;
    }
}

/* Skaliertes, ausgeblichenes Bild fuer dw x dh bauen (Cache). */
int bg_scaled(int dw, int dh)
{
    IWICBitmap *src = NULL;
    IWICBitmapClipper *clip = NULL;
    IWICBitmapScaler *sc = NULL;
    WICRect cr;
    int ok = 0;
    if (g_bgs && g_bgs_w == dw && g_bgs_h == dh) {
        return 1;
    }
    if (!g_img || !wic_init() || dw <= 0 || dh <= 0) {
        return 0;
    }
    free(g_bgs);
    g_bgs = (uint32_t *)malloc((size_t)dw * dh * 4);
    if (!g_bgs) {
        return 0;
    }
    bg_cover_rect(g_img_w, g_img_h, dw, dh, &cr);
    if (SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(
            g_wic, (UINT)g_img_w, (UINT)g_img_h, &kFmt32BGR,
            (UINT)g_img_w * 4, (UINT)(g_img_w * g_img_h * 4), (BYTE *)g_img,
            &src)) &&
        SUCCEEDED(IWICImagingFactory_CreateBitmapClipper(g_wic, &clip)) &&
        SUCCEEDED(IWICBitmapClipper_Initialize(clip, (IWICBitmapSource *)src,
                                               &cr)) &&
        SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(g_wic, &sc)) &&
        SUCCEEDED(IWICBitmapScaler_Initialize(sc, (IWICBitmapSource *)clip,
                                              (UINT)dw, (UINT)dh,
                                              WICBitmapInterpolationModeFant)) &&
        SUCCEEDED(IWICBitmapScaler_CopyPixels(sc, NULL, (UINT)dw * 4,
                                              (UINT)(dw * dh * 4),
                                              (BYTE *)g_bgs))) {
        /* Ausbleichen/abdunkeln: Graustufe -> dunkle Palette, links
         * (Navigation) und unten staerker, leichter Kaltton. */
        int x, y;
        for (y = 0; y < dh; y++) {
            double fy = (double)y / dh;
            double vy = 1.0 - 0.30 * fy * fy;
            for (x = 0; x < dw; x++) {
                uint32_t p = g_bgs[(size_t)y * dw + x];
                int g = (int)(((p >> 16) & 255) * 30 + ((p >> 8) & 255) * 59 +
                              (p & 255) * 11) / 100;
                double fx = (double)x / dw;
                double k = (0.20 + 0.24 * fx) * vy;
                int r = 11 + (int)(g * k * 0.96);
                int gg = 13 + (int)(g * k * 1.00);
                int b = 17 + (int)(g * k * 1.08);
                if (r > 255) r = 255;
                if (gg > 255) gg = 255;
                if (b > 255) b = 255;
                g_bgs[(size_t)y * dw + x] =
                    ((uint32_t)r << 16) | ((uint32_t)gg << 8) | (uint32_t)b;
            }
        }
        g_bgs_w = dw;
        g_bgs_h = dh;
        ok = 1;
    }
    if (sc) {
        IWICBitmapScaler_Release(sc);
    }
    if (clip) {
        IWICBitmapClipper_Release(clip);
    }
    if (src) {
        IWICBitmap_Release(src);
    }
    if (!ok) {
        free(g_bgs);
        g_bgs = NULL;
    }
    return ok;
}

/* 32bpp-Pixel als PNG speichern (WIC). 0 = ok. */
int png_save(const uint32_t *px, int w, int h, const char *path)
{
    IWICStream *st = NULL;
    IWICBitmapEncoder *enc = NULL;
    IWICBitmapFrameEncode *fr = NULL;
    IPropertyBag2 *props = NULL;
    IWICBitmap *bmp = NULL;
    wchar_t wp[1024];
    int rc = 1;
    if (!wic_init()) {
        return 1;
    }
    u8_to_w(path, wp, 1024);
    if (SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(
            g_wic, (UINT)w, (UINT)h, &kFmt32BGR, (UINT)w * 4,
            (UINT)(w * h * 4), (BYTE *)px, &bmp)) &&
        SUCCEEDED(IWICImagingFactory_CreateStream(g_wic, &st)) &&
        SUCCEEDED(IWICStream_InitializeFromFilename(st, wp, GENERIC_WRITE)) &&
        SUCCEEDED(IWICImagingFactory_CreateEncoder(g_wic, &kPngContainer,
                                                   NULL, &enc)) &&
        SUCCEEDED(IWICBitmapEncoder_Initialize(enc, (IStream *)st,
                                               WICBitmapEncoderNoCache)) &&
        SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(enc, &fr, &props)) &&
        SUCCEEDED(IWICBitmapFrameEncode_Initialize(fr, props)) &&
        SUCCEEDED(IWICBitmapFrameEncode_SetSize(fr, (UINT)w, (UINT)h)) &&
        SUCCEEDED(IWICBitmapFrameEncode_WriteSource(
            fr, (IWICBitmapSource *)bmp, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_Commit(fr)) &&
        SUCCEEDED(IWICBitmapEncoder_Commit(enc))) {
        rc = 0;
    }
    if (props) {
        IPropertyBag2_Release(props);
    }
    if (fr) {
        IWICBitmapFrameEncode_Release(fr);
    }
    if (enc) {
        IWICBitmapEncoder_Release(enc);
    }
    if (st) {
        IWICStream_Release(st);
    }
    if (bmp) {
        IWICBitmap_Release(bmp);
    }
    return rc;
}

/* ------------------------------------------------------------------ */
/* Launcher-eigene Einstellung (Hintergrundbild): launcher_ui.cfg      */
/* ------------------------------------------------------------------ */
void ui_cfg_path(const char *client_dir, char *out, size_t cap)
{
    _snprintf_s(out, cap, _TRUNCATE, "%s/launcher_ui.cfg", client_dir);
}

/* key=0/1 aus der UI-cfg (dflt, wenn Datei/Schluessel fehlt). */
int ui_cfg_load_key(const char *client_dir, const char *key, int dflt)
{
    char p[1200], line[256];
    FILE *f = NULL;
    size_t kl = strlen(key);
    int v = dflt;
    ui_cfg_path(client_dir, p, sizeof p);
    if (u8_fopen_s(&f, p, "r") == 0 && f) {
        while (fgets(line, sizeof line, f)) {
            if (strncmp(line, key, kl) == 0 && line[kl] == '=') {
                v = atoi(line + kl + 1) ? 1 : 0;
            }
        }
        fclose(f);
    }
    return v;
}

/* W281 LAUNCHER-SIZE: Text-Wert aus der UI-cfg (leer, wenn er fehlt). */
void ui_cfg_load_str(const char *client_dir, const char *key, char *out, size_t cap)
{
    char p[1200], line[256];
    FILE *f = NULL;
    size_t kl = strlen(key);
    out[0] = '\0';
    ui_cfg_path(client_dir, p, sizeof p);
    if (u8_fopen_s(&f, p, "r") == 0 && f) {
        while (fgets(line, sizeof line, f)) {
            if (strncmp(line, key, kl) == 0 && line[kl] == '=') {
                char *v = line + kl + 1, *e = v + strlen(v);
                while (e > v && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ')) {
                    *--e = '\0';
                }
                strncpy_s(out, cap, v, _TRUNCATE);
            }
        }
        fclose(f);
    }
}

/* W281: gemerkte Layout-Wahl (launcher_ui.cfg launcher_layout / ui_size);
 * -1 = nie gewaehlt (dann schreibt ui_cfg_save_bg nichts dazu, Layout 0
 * bleibt byte-gleich). */
int g_lay_cfg_id = -1, g_lay_cfg_size = -1;

/* W301 BETA-VERSION: Seite "Test tools" - neuer Schluessel test_tools, alte
 * launcher_ui.cfg mit alpha_tools gelten weiter (Rueckfall), Standard 1. */
int ui_cfg_load_tools(const char *client_dir)
{
    int v = ui_cfg_load_key(client_dir, "test_tools", -1);
    return v >= 0 ? v : ui_cfg_load_key(client_dir, "alpha_tools", 1);
}

int ui_cfg_load_bg(const char *client_dir)
{
    return ui_cfg_load_key(client_dir, "bg_image", 1); /* Standard: an */
}

int ui_cfg_save_bg(const char *client_dir, int bg)
{
    char p[1200];
    FILE *f = NULL;
    ui_cfg_path(client_dir, p, sizeof p);
    if (u8_fopen_s(&f, p, "w") != 0 || !f) {
        return 1;
    }
    /* W171: + diag_open (Erweitert > Diagnose aufgeklappt) */
    fprintf(f, "# Launcher-Oberflaeche (W82), nicht vom Client gelesen\n"
               "bg_image=%d\n"
               "diag_open=%d\n"
               "test_tools=%d\n", /* W272/W301: Seite Test tools (0 = aus; alte cfg: alpha_tools) */
            bg ? 1 : 0, g_diag_open ? 1 : 0, g_alpha_tools ? 1 : 0); /* W635: show_advanced entfaellt (Schalter weg) */
    if (g_log_window) { /* W639: Log-Fenster beim Spielstart (Standard aus = Zeile fehlt, Datei wie bisher) */
        fprintf(f, "log_window=1\n");
    }
    if (!g_start_sound) { /* W648: Startsound (Standard an = Zeile fehlt) */
        fprintf(f, "start_sound=0\n");
    }
    if (g_lx_autostart) { /* W755: SBC-Bridge mit Steelbound starten (nur reines Wine; Standard aus = Zeile fehlt) */
        fprintf(f, "lx_bridge_start=1\n");
    }
    if (!g_motion_on) { /* W665: Animationen (Standard an = Zeile fehlt) */
        fprintf(f, "animations=0\n");
    }
    if (!g_xmas_on) { /* W792: saisonales Design (Standard an = Zeile fehlt) */
        fprintf(f, "seasonal=0\n");
    }
    if (g_loctp_mode_cfg >= 0) { /* W351: Testpartner-Ablauf */
        fprintf(f, "loctp_mode=%d\n", g_loctp_mode_cfg);
    }
    if (g_lay_cfg_id >= 0) { /* W281: Layout-Vorschau 0|a|b + UI-Groesse */
        fprintf(f, "launcher_layout=%s\nui_size=%s\n", llay_name(g_lay_cfg_id),
                llay_size_name(g_lay_cfg_size >= 0 ? g_lay_cfg_size : LLAY_SZ_NORMAL));
    }
    fclose(f);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Texte                                                              */
/* ------------------------------------------------------------------ */


/* W107 EDGE-MODE: Verlaufsbreite (% der 4:3-Breite) und Abdunklung (%).
 * W170 LAUNCHER-P1/B19: Standard 10 % ist ein Listeneintrag (kein Roheintrag). */

/* ------------------------------------------------------------------ */
/* Steuerelemente anlegen / anordnen                                   */
/* ------------------------------------------------------------------ */
static LRESULT CALLBACK hover_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                                   UINT_PTR sid, DWORD_PTR ref)
{
    uictl_t *u;
    (void)sid;
    (void)ref;
    switch (msg) {
    case WM_MOUSEMOVE:
        u = ui_by_hwnd(h);
        if (u && !u->hover) {
            TRACKMOUSEEVENT t;
            u->hover = 1;
            memset(&t, 0, sizeof t);
            t.cbSize = sizeof t;
            t.dwFlags = TME_LEAVE;
            t.hwndTrack = h;
            TrackMouseEvent(&t);
            InvalidateRect(h, NULL, FALSE);
        }
        break;
    case WM_MOUSELEAVE:
        u = ui_by_hwnd(h);
        if (u) {
            u->hover = 0;
            InvalidateRect(h, NULL, FALSE);
        }
        break;
    case WM_SETCURSOR: /* W398: Handcursor auf dem inaktiven Spielnamen (Wortmarken-Tab) */
        u = ui_by_hwnd(h);
        if (u && gametab_id(u->id) && !gametab_active(u) && LOWORD(lp) == HTCLIENT) { /* W473: auch in Optionen/steelnet */
            SetCursor(LoadCursor(NULL, IDC_HAND));
            return TRUE;
        }
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_NCDESTROY:
        RemoveWindowSubclass(h, hover_proc, 1);
        break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

void ui_place(uictl_t *u);
static int ui_place_rect_simple(const uictl_t *u, RECT *o);

HWND mk(HWND parent, int kind, int id, int page, int x, int y, int w,
               int h, const char *text, DWORD extra)
{
    uictl_t *u;
    const wchar_t *cls = L"BUTTON";
    DWORD st = WS_CHILD | extra;
    HWND hw;
    wchar_t *wt;
    RECT r0;
    if (g_ui_n >= UI_MAX) {
        static int warned;
        if (!warned++) {
            fprintf(stderr, "launcher: UI_MAX (%d) erreicht - Steuerelement %d fehlt\n", UI_MAX, id); /* W373 */
        }
        return NULL;
    }
    switch (kind) {
    case K_EDIT:
        cls = L"EDIT";
        st |= ES_AUTOHSCROLL | WS_TABSTOP;
        break;
    case K_MEMO:
        cls = L"EDIT";
        st |= ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL |
              WS_TABSTOP;
        break;
    case K_COMBO:
        cls = WC_COMBOBOXW;
        st |= CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP;
        break;
    case K_COMBOEDIT:
        cls = WC_COMBOBOXW;
        st |= CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP;
        break;
    case K_STATIC:
        cls = L"STATIC";
        st |= SS_LEFT | SS_NOPREFIX;
        break;
    case K_ICON: /* W287: Symbol; SS_NOTIFY = Maus fuer den Tooltip, kein Tabstopp */
        cls = L"STATIC";
        st |= SS_OWNERDRAW | SS_NOTIFY | SS_NOPREFIX;
        break;
    case K_LIST:
        cls = L"LISTBOX";
        st |= LBS_NOTIFY | WS_VSCROLL | WS_HSCROLL | WS_BORDER | WS_TABSTOP | /* W148: +HScroll */
              LBS_NOINTEGRALHEIGHT;
        break;
    case K_TRACK:
        cls = TRACKBAR_CLASSW;
        st |= TBS_HORZ | TBS_AUTOTICKS | WS_TABSTOP;
        break;
    case K_PKLIST: /* W172: Zeilen zeichnet packs_draw_row, Daten = Index */
        cls = L"LISTBOX";
        st |= LBS_NOTIFY | LBS_OWNERDRAWFIXED | WS_VSCROLL | WS_TABSTOP |
              LBS_NOINTEGRALHEIGHT;
        break;
    case K_TBMIN:
    case K_TBCLOSE:
        st |= BS_OWNERDRAW;
        break;
    default:
        st |= BS_OWNERDRAW | WS_TABSTOP;
        break;
    }
    wt = u8_wdup(text ? text : "");
    { /* W641: einfache Elemente gleich am Ziel anlegen (ui_place muss sie dann nicht mehr verschieben) */
        uictl_t t;
        memset(&t, 0, sizeof t);
        t.parent = parent;
        t.id = id;
        t.kind = kind;
        t.x = x;
        t.y = y;
        t.w = w;
        t.h_ = h;
        /* Memo nicht: Edit-Steuerelemente rechnen ihr Textfeld beim Groessenwechsel nach der Schrift (W641: am Ziel
         * angelegt stand der Text der Tastenuebersicht 1 Pixel versetzt) */
        if (kind == K_MEMO || !ui_place_rect_simple(&t, &r0)) {
            SetRect(&r0, 0, 0, 10, 10);
        }
    }
    hw = CreateWindowExW(0, cls, wt, st, r0.left, r0.top, r0.right - r0.left, r0.bottom - r0.top, parent,
                         (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    free(wt);
    if (!hw) {
        return NULL;
    }
    u = &g_ui[g_ui_n++];
    memset(u, 0, sizeof *u);
    u->h = hw;
    u->parent = parent;
    u->id = id;
    u->page = page;
    u->kind = kind;
    u->x = x;
    u->y = y;
    u->w = w;
    u->h_ = h;
    if (kind < K_EDIT) {
        SetWindowSubclass(hw, hover_proc, 1, 0);
    }
    if (kind == K_COMBO || kind == K_COMBOEDIT) {
        SetWindowTheme(hw, L"DarkMode_CFD", NULL);
        {
            COMBOBOXINFO ci;
            memset(&ci, 0, sizeof ci);
            ci.cbSize = sizeof ci;
            if (GetComboBoxInfo(hw, &ci) && ci.hwndList) {
                SetWindowTheme(ci.hwndList, L"DarkMode_Explorer", NULL);
            }
        }
    } else if (kind == K_MEMO || kind == K_LIST || kind == K_PKLIST) {
        SetWindowTheme(hw, L"DarkMode_Explorer", NULL);
    }
    ui_place(u);
    return hw;
}

/* W281 LAUNCHER-SIZE: Layout b ordnet die Spielen-Seite neu (Start-Bereich,
 * Statuskarten). Entwurfs-Rechteck je Element, 0 = keine Vorgabe. */
static int lay_b_override(int id, int o[4])
{
    if (!lay_b()) {
        return 0;
    }
    if (id == ID_START_BIG) {
        llay_b_start_big(o);
        return 1;
    }
    if (id == ID_START_VR) {
        llay_b_start_vr(o);
        return 1;
    }
    if (id >= ID_SUM_GO0 && id < ID_SUM_GO0 + SUM_GO_N) {
        llay_b_card_go(id - ID_SUM_GO0, o);
        return 1;
    }
    return 0;
}

/* W281: Pixel-Rechteck eines Elements (Layout 0/a wie bisher SX). */
void ui_px_rect(const uictl_t *u, RECT *r)
{
    int o[4], sh;
    if (!lay_b() || u->parent != g_hwnd) {
        r->left = SX(u->x);
        r->top = SX(u->y + u->cut); /* W665: oben abgeschnitten beim Aus-/Einfahren (sonst 0) */
        r->right = SX(u->x + u->w);
        r->bottom = SX(u->y + u->h_);
        return;
    }
    if (!lay_b_override(u->id, o)) {
        o[0] = u->x;
        o[1] = u->y;
        o[2] = u->w;
        o[3] = u->h_;
    }
    /* Listen/Memos strecken mit, Knoepfe/Kombis/Felder behalten die Hoehe */
    sh = u->kind == K_MEMO || u->kind == K_LIST || u->kind == K_PKLIST ||
         (u->kind == K_STATIC && o[3] >= 48);
    lay_px(o[0], o[1], o[2], o[3], 1, sh, r);
    if (u->cut > 0) { /* W665 */
        r->top += SX(u->cut);
        if (r->top > r->bottom) {
            r->top = r->bottom;
        }
    }
}

/* W629 (Nutzer 30.11.): Auswahllisten einheitlich hoch. CB_SETDROPPEDWIDTH (Liste breiter als das Feld) setzt bei
 * Common Controls 6 die Hoehe des Auswahlfelds auf die Schrifthoehe zurueck - diese Listen waren sichtbar niedriger
 * (Maus/Zielhilfe/Stick, Overlay-Stil, Bildschirm ...). Nach dem Aufbau alle Listen des Hauptfensters neu setzen. */
void combo_heights_fix(void)
{
    int i;
    for (i = 0; i < g_ui_n; i++) {
        uictl_t *u = &g_ui[i];
        if ((u->kind == K_COMBO || u->kind == K_COMBOEDIT) && u->h && u->parent == g_hwnd) {
            ui_place(u);
        }
    }
}

/* W629: Hoehe des Auswahlfelds in Pixeln (Selbsttest: alle gleich) */
int combo_field_h(HWND c)
{
    RECT r;
    if (!c || !GetWindowRect(c, &r)) {
        return -1;
    }
    {
        COMBOBOXINFO ci;
        memset(&ci, 0, sizeof ci);
        ci.cbSize = sizeof ci;
        if (GetComboBoxInfo(c, &ci)) {
            return ci.rcItem.bottom - ci.rcItem.top;
        }
    }
    return r.bottom - r.top;
}

/* W641 LAUNCHER-SPEED: Jeder Fenster-Aufruf kostet (auf dem Nutzer-PC gemessen ~0,1-1,3 ms je SetWindowPos/WM_SETFONT,
 * auch ohne Aenderung). Spiel-/Seitenwechsel und Aufbau setzten Hunderte Elemente unveraendert neu. Ab hier: nur, was
 * sich aendert - Ergebnis gleich (gleiches Rechteck, gleiche Schrift, gleiche Zeilenhoehen). */
static int ui_rect_is(HWND h, int x, int y, int w, int hh)
{
    RECT r;
    if (!GetWindowRect(h, &r)) {
        return 0;
    }
    MapWindowPoints(NULL, GetParent(h), (POINT *)&r, 2);
    return r.left == x && r.top == y && r.right - r.left == w && (hh < 0 || r.bottom - r.top == hh);
}

/* W687 NAV-GHOST (Nutzer 2.12.: zweites, oben abgeschnittenes "Tools" ueber "Advanced"): ein verschobenes Element
 * zeichnet an der neuen Lage neu (SWP_NOCOPYBITS), Windows kopiert nicht den alten Fensterinhalt mit. Die Elemente haben
 * kein WS_CLIPSIBLINGS (W82-Aufbau) und die owner-drawn Punkte nehmen ihren Grund aus g_bb an ihrer Lage - der alte
 * Inhalt ist an der neuen Lage nie gueltig. Beim Nachruecken der Leiste (W665: je Bild, Punkte nacheinander) blieben die
 * Hauptpunkte ohne Neuzeichnen mit altem Grund stehen, und weil ein schon verschobener Punkt kurz den naechsten
 * ueberlappt, konnte ein Ausschnitt des Nachbarn in der Kopie stecken (Nutzerbild). Gilt fuer jede Verschiebung eines
 * Elements (UI_MOVE_FLAGS: ui_place, ui_move_xy, Fussleiste), unveraenderte Lagen kosten nichts. Selbsttest 75g. */
static void ui_setpos(HWND h, int x, int y, int w, int hh)
{
    if (!ui_rect_is(h, x, y, w, hh)) {
        SetWindowPos(h, NULL, x, y, w, hh, UI_MOVE_FLAGS);
    }
}

static HFONT ui_font_of(const uictl_t *u)
{
    if (u->kind == K_MEMO || (u->kind == K_STATIC && u->parent != g_hwnd)) {
        return g_f[F_SMALL];
    }
    return g_f[F_BODY];
}

/* W641: Rechteck, das ui_place fuer einfache Elemente setzt (ohne Schriftmessung): 1 = bekannt (Knoepfe, Texte,
 * Listen, Symbole, Regler, Memo), 0 = Edit/Combobox (Hoehe aus Schrift bzw. Liste, ui_place rechnet selbst). */
static int ui_place_rect_simple(const uictl_t *u, RECT *o)
{
    RECT pr;
    if (u->kind == K_EDIT || u->kind == K_COMBO || u->kind == K_COMBOEDIT) {
        return 0;
    }
    ui_px_rect(u, &pr);
    if (u->kind == K_MEMO) {
        o->left = pr.left + SX(8);
        o->top = pr.top + SX(6);
        o->right = o->left + (pr.right - pr.left) - SX(10);
        o->bottom = o->top + (pr.bottom - pr.top) - SX(12);
    } else {
        *o = pr;
    }
    return 1;
}

/* Pixel-Rechteck eines Elements (Rahmen; Edits liegen innen). */
void ui_place(uictl_t *u)
{
    RECT pr;
    int x, y, w, h;
    HFONT f = ui_font_of(u);
    int newfont;
    ui_px_rect(u, &pr);
    x = pr.left;
    y = pr.top;
    w = pr.right - pr.left;
    h = pr.bottom - pr.top;
    newfont = (HFONT)SendMessageW(u->h, WM_GETFONT, 0, 0) != f; /* W641: gleiche Schrift nicht erneut setzen */
    if (u->kind == K_COMBO || u->kind == K_COMBOEDIT) {
        RECT q0;
        uictl_t t0 = *u;
        int fh, ih = SX(24);
        /* W629: Feldhoehe aus der logischen Hoehe an fester Lage (sonst je nach y +-1 Pixel Rundung) */
        t0.y = 0;
        ui_px_rect(&t0, &q0);
        fh = (q0.bottom - q0.top) - SX(6);
        /* W641: unveraendert (Schrift, Lage/Breite, Listenhoehe, beide Zeilenhoehen) -> nichts tun; sonst die ganze
         * bisherige Folge (Schrift, Rechteck inkl. Liste, Zeilenhoehen), damit der Zustand genau wie vorher entsteht
         * (z. B. nach CB_SETDROPPEDWIDTH, das die Feldhoehe zuruecksetzt, W629). */
        if (!newfont && u->ph == SX(320) && ui_rect_is(u->h, x, y, w, -1) &&
            (int)SendMessageW(u->h, CB_GETITEMHEIGHT, (WPARAM)-1, 0) == fh &&
            (int)SendMessageW(u->h, CB_GETITEMHEIGHT, 0, 0) == ih) {
            return;
        }
        SendMessageW(u->h, WM_SETFONT, (WPARAM)f, FALSE);
        SetWindowPos(u->h, NULL, x, y, w, SX(320), UI_MOVE_FLAGS);
        u->ph = SX(320);
        SendMessageW(u->h, CB_SETITEMHEIGHT, (WPARAM)-1, fh);
        SendMessageW(u->h, CB_SETITEMHEIGHT, 0, ih);
        return;
    }
    if (newfont) {
        SendMessageW(u->h, WM_SETFONT, (WPARAM)f, FALSE);
    }
    if (u->kind == K_EDIT) {
        /* Text vertikal mittig: Edit innen, Rahmen zeichnet compose(). */
        TEXTMETRICW tm;
        HDC dc = GetDC(u->h);
        HGDIOBJ o = SelectObject(dc, f);
        int th;
        GetTextMetricsW(dc, &tm);
        SelectObject(dc, o);
        ReleaseDC(u->h, dc);
        th = tm.tmHeight + 2;
        if (mods_search_id(u->id)) { /* W894 N2: Suchfeld - links Lupe, rechts "x" im Rahmen */
            ui_setpos(u->h, x + SX(32), y + (h - th) / 2, w - SX(32) - SX(34), th);
        } else {
            ui_setpos(u->h, x + SX(9), y + (h - th) / 2, w - SX(18), th);
        }
    } else {
        RECT q;
        ui_place_rect_simple(u, &q);
        ui_setpos(u->h, q.left, q.top, q.right - q.left, q.bottom - q.top);
        if (u->kind == K_PKLIST) { /* W172: Zeilenhoehe folgt der DPI; W650: Community-Liste hoeher (Vorschaubild) */
            int rh = SX(u->id == ID_GB_LIST || u->id == ID_ML_LIST ? GB_ROW_H : PK_ROW_H); /* W894: + Library */
            if ((int)SendMessageW(u->h, LB_GETITEMHEIGHT, 0, 0) != rh) {
                SendMessageW(u->h, LB_SETITEMHEIGHT, 0, rh);
            }
        }
    }
}

/* W296 PRESET-ORIG: Verlaufsbreite/Abdunklung (ID_EDGE_W/S) gehoeren zur Breitbild-Zeile und stehen sichtbar, sobald
 * "Fade out" gewaehlt ist. W635 LAUNCHER-CLEAN2: Schalter "Show advanced settings" (W291) entfernt - Cockpit-Kamera,
 * Panini und Breite stehen immer auf Display > Advanced (Karte Cockpit-Ansicht, nur SB), Weiche Schatten und
 * Zieletikett ohnehin auf Graphics > Advanced. */

/* W296: Verlaufszeile der Karte Breitbild sichtbar? (Fade out = Index 2 = edge_mode 2) */
static int edge_fade_shown(void)
{
    HWND c = ctl(ID_EDGE);
    return c && ComboBox_GetCurSel(c) == 2;
}

/* W635: Elemente der Karte Cockpit-Ansicht (Display > Advanced) */
static int disp_cam_ctl(int id)
{
    return id == ID_CPERSP || id == ID_CPANINI || id == ID_CWIDTH;
}

/* W635 LAUNCHER-CLEAN2: Elemente ganzer Karten, die es in Line of Contact nicht gibt (W402-Sperre, Client-Code: LoC-Profil
 * ohne SB-Hooks) - bei LoC ausgeblendet statt grau: Cockpit-Ansicht (Display > Advanced), VR (Display), Cockpit &
 * Monitor (Graphics > Advanced: Monitor-Effekt, Cockpit, Kolben; das Zieletikett blendet W588 aus). */
int loc_void_ctl(int id)
{
    return disp_cam_ctl(id) || id == ID_VR || id == ID_VRPRESET || id == ID_VRRES || id == ID_MONFX || id == ID_CHIDE ||
           id == ID_XEXP_HUD; /* W664: klare Bildroehre (5. Vorschaubild) gibt es auch in LoC */
}

/* W296: Lage der Vorschau auf der Karte Breitbild (Entwurfseinheiten ab CY0): unter der Verlaufszeile (+ Regelzeile
 * R11/R12) bzw. direkt unter der Rand-Auswahl. */
int disp_preview_y(void)
{
    return edge_fade_shown() ? 194 : 150;
}

/* W291: Kartenlage der Seite Grafik. W626 GFX-SIMPLE: Reiter Erweitert zeigt immer alle Optionen (kein Schalter
 * "Erweiterte Einstellungen" mehr auf dieser Seite): links Cockpit & Monitor, Welt & Licht, Sichtweite; rechts Effekte
 * und Grafikchip. */
typedef struct { int cm_y, cm_h, wl_y, wl_h, wl_rr, vw_y, fx_y, fx_h, gp_y; } lay_gfx_t;
static void lay_gfx(lay_gfx_t *l)
{
    l->cm_y = GFX_Y0;
    l->cm_h = g_game != LGAME_LOC ? 160 : 0; /* Monitor-Effekt, Cockpit, Zieletikett; W635: Karte gibt es in LoC nicht */
    l->wl_y = g_game != LGAME_LOC ? l->cm_y + l->cm_h + 8 : GFX_Y0;
    l->wl_rr = 152;                           /* Begruendungszeile unter den Zeilen */
    l->wl_h = l->wl_rr + 24;                  /* Weltbeleuchtung, Schatten, Weiche Schatten */
    l->vw_y = l->wl_y + l->wl_h + 8;          /* W595 Sichtweite */
    l->fx_y = GFX_Y0;
    l->fx_h = g_game == LGAME_LOC ? 204 : 168; /* Effekte, Kantenglaettung, MSAA + interne Aufloesung, [Menue-Leuchten] */
    l->gp_y = l->fx_y + l->fx_h + 8;          /* W551 Grafikchip */
}


static void ui_move_xy(int id, int x, int y)
{
    uictl_t *u = ui_find(id);
    RECT q;
    if (!u || (u->x == x && u->y == y)) {
        return;
    }
    u->x = x;
    u->y = y;
    ui_px_rect(u, &q);
    SetWindowPos(u->h, NULL, q.left, q.top, 0, 0, SWP_NOSIZE | UI_MOVE_FLAGS);
}

/* W626 GFX-SIMPLE: vier Presets (Original, Enhanced, Remastered, Custom) in beiden Spielen - feste Lage.
 * W627 GFX-NAV: Original/Enhanced/Remastered je unter ihrer Bildkachel (drei Spalten), Custom als Zeile darunter
 * (Zuruecksetzen rechts). */
void gfx_preset_layout(void)
{
    int i;
    for (i = 0; i < LGP_CUSTOM; i++) {
        ui_move_xy(ID_GPV0 + i, CX0 + 18 + i * (GPV_W + 16), GPV_Y);
        ui_move_xy(ID_GP0 + i, CX0 + 18 + i * (GPV_W + 16), GP_Y0);
    }
    ui_move_xy(ID_GP0 + LGP_CUSTOM, CX0 + 18, GP_CUSTOM_Y);
    ui_move_xy(ID_GP_RESET, CX0 + 18 + GP_GRID_W - 84, GP_CUSTOM_Y + 4); /* W629: rechte Rasterkante */
    ui_move_xy(ID_GFX_VIVID, CX0 + 18 + 12, GP_VIVID_Y + (GP_VIVID_H - 28) / 2);
}

/* W291: Steuerelemente der Grafik-Seite an die aktuelle Kartenlage setzen */
void lay_gfx_apply(void)
{
    lay_gfx_t l;
    lay_gfx(&l);
    gfx_preset_layout();
    ui_move_xy(ID_MONFX, CX0 + 120, l.cm_y + 44);
    ui_move_xy(ID_CHIDE, CX0 + 120, l.cm_y + 80); /* W319: Auswahl statt Schalter */
    ui_move_xy(ID_REM_LABEL, CX0 + 18, l.cm_y + 116);
    ui_move_xy(ID_XEXP_HUD, CX0 + COLW - 18 - XI_W, l.cm_y + 12);
    ui_move_xy(ID_GFX_LIGHT, CX0 + 120, l.wl_y + 44);
    ui_move_xy(ID_GFX_SHADOW, CX0 + 120, l.wl_y + 80);
    ui_move_xy(ID_GFX_SOFT, CX0 + 120, l.wl_y + 116);
    ui_move_xy(ID_XEXP_WORLD, CX0 + COLW - 18 - XI_W, l.wl_y + 12);
    ui_move_xy(ID_GFX_VIEW, CX0 + 120, l.vw_y + 44); /* W595 */
    ui_move_xy(ID_GFX_FX, COL2 + 120, l.fx_y + 44);
    ui_move_xy(ID_AAMODE, COL2 + 120, l.fx_y + 80);
    ui_move_xy(ID_AAMSAA, COL2 + 62, l.fx_y + 116); /* W592: Zeile MSAA + interne Aufloesung */
    ui_move_xy(ID_AASS, COL2 + 212, l.fx_y + 116);
    ui_move_xy(ID_GFX_MGLOW, COL2 + 120, l.fx_y + 152); /* W588 */
    ui_move_xy(ID_XEXP_IMAGE, COL2 + COLW - 18 - XI_W, l.fx_y + 12);
    ui_move_xy(ID_GPUPREF, COL2 + 120, l.gp_y + 44); /* W551 */
    lay_disp_apply(); /* W632: Karte Breitbild der Seite Anzeige haengt ebenfalls vom Spiel ab */
}

/* W632 LAUNCHER-POLISH: Karte Breitbild (Seite Anzeige). Bei LoC steht oben die Zeile Bildformat (ID_LOC_WIDE, vorher
 * LoC > Erweitert), die Zeilen darunter ruecken um DISP_LOC_DY; SB unveraendert. Laeuft mit lay_gfx_apply (Aufbau,
 * Spielwechsel loctab_nav_layout). */
void lay_disp_apply(void)
{
    int dy = g_game == LGAME_LOC ? DISP_LOC_DY : 0;
    ui_move_xy(ID_EDGE, COL2 + 120, CY0 + dy + 100);
    ui_move_xy(ID_EDGE_W, COL2 + 120, CY0 + dy + 136);
    ui_move_xy(ID_EDGE_S, COL2 + 120 + EDGE_W1 + 8, CY0 + dy + 136);
    ui_move_xy(ID_CPERSP, DISP_FT_X, DISP_CAM_Y + 40); /* W635: Display > Advanced, Karte Cockpit-Ansicht */
    ui_move_xy(ID_CPANINI, DISP_FT_X, DISP_CAM_Y + 74);
    ui_move_xy(ID_CWIDTH, DISP_FT_X, DISP_CAM_Y + 108);
}

/* W632 (Selbsttest Layout): Elemente der Karte Breitbild an ihrer Zeile fuer das aktuelle Spiel. NULL = ok. */
const char *disp_layout_check(void)
{
    static char why[160];
    static const struct { int id, row; } kR[] = {
        { ID_EDGE, 100 }, { ID_EDGE_W, 136 }, { ID_EDGE_S, 136 },
    };
    static const struct { int id, row; } kC[] = { /* W635: Karte Cockpit-Ansicht auf Display > Advanced */
        { ID_CPERSP, 40 }, { ID_CPANINI, 74 }, { ID_CWIDTH, 108 },
    };
    int i, dy = g_game == LGAME_LOC ? DISP_LOC_DY : 0;
    for (i = 0; i < (int)(sizeof kR / sizeof kR[0]); i++) {
        const uictl_t *u = ui_find(kR[i].id);
        if (u && u->y != CY0 + dy + kR[i].row) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Element %d y=%d statt %d", kR[i].id, u->y, CY0 + dy + kR[i].row);
            return why;
        }
    }
    for (i = 0; i < (int)(sizeof kC / sizeof kC[0]); i++) {
        const uictl_t *u = ui_find(kC[i].id);
        if (u && (u->y != DISP_CAM_Y + kC[i].row || u->x != DISP_FT_X || disp_tab_of(kC[i].id) != 1)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Cockpit-Zeile %d bei %d/%d statt %d/%d (Teil %d)", kC[i].id, u->x, u->y,
                        DISP_FT_X, DISP_CAM_Y + kC[i].row, disp_tab_of(kC[i].id));
            return why;
        }
    }
    return NULL;
}

/* W629 (Selbsttest Layout): Lage der Elemente von Graphics > Advanced passt zu den Karten des aktuellen Spiels
 * (lay_gfx). NULL = ok, sonst Beschreibung. */
const char *gfx_adv_layout_check(void)
{
    static char why[160];
    static const struct { int id, card, row; } kR[] = { /* card 0 Cockpit, 1 Welt, 2 Sichtweite, 3 Effekte, 4 Grafikchip */
        { ID_MONFX, 0, 44 }, { ID_CHIDE, 0, 80 }, { ID_GFX_LIGHT, 1, 44 }, { ID_GFX_SHADOW, 1, 80 }, { ID_GFX_SOFT, 1, 116 },
        { ID_GFX_VIEW, 2, 44 }, { ID_GFX_FX, 3, 44 }, { ID_AAMODE, 3, 80 }, { ID_AAMSAA, 3, 116 }, { ID_GPUPREF, 4, 44 },
        { ID_XEXP_HUD, 0, 12 }, { ID_XEXP_WORLD, 1, 12 }, { ID_XEXP_IMAGE, 3, 12 },
    };
    lay_gfx_t l;
    int i;
    lay_gfx(&l);
    for (i = 0; i < (int)(sizeof kR / sizeof kR[0]); i++) {
        const uictl_t *u = ui_find(kR[i].id);
        int y0 = kR[i].card == 0 ? l.cm_y : kR[i].card == 1 ? l.wl_y : kR[i].card == 2 ? l.vw_y : kR[i].card == 3 ? l.fx_y : l.gp_y;
        if (u && u->y != y0 + kR[i].row) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Element %d y=%d statt %d (Karte %d)", kR[i].id, u->y, y0 + kR[i].row,
                        kR[i].card);
            return why;
        }
    }
    return NULL;
}

/* W632: Teil der Seite Anzeige je Element: 1 = Display > Advanced (Feinabstimmung; W635: + Cockpit-Ansicht), sonst 0 */
int disp_tab_of(int id)
{
    return id == ID_VSYNC || id == ID_FPS || id == ID_PACING || disp_cam_ctl(id) ? 1 : 0;
}

/* W626: Reiter der Seite Grafik je Steuerelement (0 Voreinstellung, 1 Erweitert, 2 Monitorbild, -1 beide/keiner) */
static int gfx_tab_of(int id)
{
    if ((id >= ID_GP0 && id <= ID_GP0 + LGP_CUSTOM) || id == ID_GP_RESET || id == ID_GFX_VIVID ||
        (id >= ID_GPV0 && id < ID_GPV0 + LGP_CUSTOM)) { /* W627: Kacheln statt Aufloesung/Bildrate */
        return 0;
    }
    if (id == ID_MONQ_SHARP || id == ID_GCLOCK || (id >= ID_MONQ_PV0 && id < ID_MONQ_PV0 + MONQ_PV_N) ||
        (id >= ID_MONQ_R0 && id < ID_MONQ_R0 + MONQ_PV_N)) { /* + W676; W683: Optionsfelder, Grain timing */
        return 2;
    }
    if (id == ID_GPUPREF || id == ID_AAMODE || id == ID_AAMSAA || id == ID_AASS || id == ID_GFX_VIEW || id == ID_MONFX ||
        id == ID_GFX_LIGHT || id == ID_GFX_SHADOW || id == ID_GFX_SOFT || id == ID_GFX_MGLOW || id == ID_GFX_FX ||
        id == ID_REM_LABEL || id == ID_CHIDE || id == ID_XEXP_IMAGE || id == ID_XEXP_WORLD || id == ID_XEXP_HUD) {
        return 1;
    }
    return -1;
}

int ui_visible_on(const uictl_t *u, int page)
{
    if (!u) { /* W201: edition-specific controls need not exist. */
        return 0;
    }
    if (g_game == LGAME_LOC && loc_void_ctl(u->id)) { /* W635: in LoC wirkungslose Karten ausgeblendet statt grau */
        return 0;
    }
    { /* W496 NET-TELEMETRY: Dialog "anonyme Netzwerkstatistik" offen = nur seine Knoepfe */
        int nv = nrq_visible(u->id);
        if (nv >= 0) {
            return nv;
        }
    }
    if (g_game == LGAME_LOC && page == P_LNET && lnet_tab_hidden(u->id)) {
        return 0; /* W629: Element einer anderen Multiplayer-Unterseite (vor allen anderen Regeln) */
    }
    { /* W556 LTX: LoC-Packs auf dem Platz der Seite Grafik (statt der Grafik-Elemente) */
        int pv = lpk_visible(u, page);
        if (pv >= 0) {
            return pv;
        }
    }
    { /* W650 PACK-MGR / W894 MODS: Unterseiten der Seite Mods (Browse = GameBanana, Library) */
        int gv = gbc_visible(u, page);
        if (gv >= 0) {
            return gv;
        }
        gv = mlib_visible(u->id, page);
        if (gv >= 0) {
            return gv;
        }
    }
    { /* W882 REPLAY-KAMERA: Unterpunkte der Seite Steuerung (Controller / Replay camera) */
        int rv = rcam_visible(u->id, page);
        if (rv >= 0) {
            return rv;
        }
        if (u->page == P_CTRL && page == P_CTRL && g_ctl_tab != 0) {
            return 0; /* Elemente von Controller */
        }
    }
    { /* W470 LAUNCHER-HUB: Spiel-Navigation nur im Spielbereich, Reiter je Bereich */
        int hv = hub_visible(u->id, page);
        if (hv >= 0) {
            return hv;
        }
    }
    { /* W397 LAUNCHER-STRUCT: Zahnrad, Launcher-Einstellungen, Erstabfrage, Multiplayer-Spruenge */
        int sv = lset_visible(u->id, page);
        if (sv >= 0) {
            return sv;
        }
    }
    { /* W278 ORIG-FLAG: Knoepfe am Hinweis (beide Bereiche) */
        int ov = orig_visible(u->id, page);
        if (ov >= 0) {
            return ov;
        }
    }
    { /* W601: Seite Music (Band-Knopf nur SB) */
        int mv = music_visible(u, page);
        if (mv >= 0) {
            return mv;
        }
    }
    { /* W666: Seite Extras und ihr Navigationspunkt nur SB */
        int ev = extras_visible(u, page);
        if (ev >= 0) {
            return ev;
        }
    }
    { /* W276: Bereich Line of Contact (LoC-Seite statt SB-Spielen, ohne Packs/Erweitert) */
        int lv = loctab_visible(u, page);
        if (lv >= 0) {
            return lv;
        }
    }
    /* W626 GFX-SIMPLE: Reiter der Seite Grafik */
    if (u->page == P_GFX && gfx_tab_of(u->id) >= 0 && gfx_tab_of(u->id) != g_gfx_tab) {
        return 0;
    }
    /* W632: Teil der Seite Anzeige (Display / Advanced) */
    if (u->page == P_DISPLAY && disp_tab_of(u->id) != g_disp_tab) {
        return 0;
    }
    /* W173 LAUNCHER-P4: "Zuruecksetzen" nur bei Benutzerdefiniert. */
    if (u->id == ID_GP_RESET && !ui_checked(ID_GP0 + LGP_CUSTOM)) {
        return 0;
    }
    if (u->id == ID_GFX_TEX) { /* W626: Texturen nur noch auf der Seite Packs (Band, ID_PK_USEHD); Kombi = Traeger */
        return 0;
    }
    /* W172/P5: Texturstufe nur noch auf der Seite Packs (Texturdetail);
     * die alte Kombi bleibt unsichtbar als Traeger fuer hd_scale. */
    if (u->id == ID_REM_SCALE) {
        return 0; /* W573: auch LoC nur noch auf Packs (Texturdetail); W539 zeigte die LoC-Stufe hier */
    }
    /* W588 LOC-MENU-GLOW-UI: "Menu glow" nur in LoC. Das HUD-Etikett (in LoC ohnehin gesperrt, W427) entfaellt dort,
     * damit die rechte Spalte mit "Erweitert" nicht hoeher wird. */
    if ((u->id == ID_GFX_MGLOW && g_game != LGAME_LOC) || (u->id == ID_REM_LABEL && g_game == LGAME_LOC)) {
        return 0;
    }
    if (u->id == ID_PK_USEHD) { /* W573: Knopf im Band der Packs-Seite; W626: immer (Texturen Original <-> Packs) */
        return page == P_PACKS;
    }
    if ((u->id == ID_EDGE_W || u->id == ID_EDGE_S) && !edge_fade_shown()) { /* W296 PRESET-ORIG */
        return 0;
    }
    /* W172/P6: Spielen zeigt entweder die Einrichtungskarte (Disc-Abbild)
     * oder die Bereitschaft mit Sprunglinks. */
    if (u->id == ID_IMAGE || u->id == ID_IMAGE_B || u->id == ID_IMAGE_C) { /* W635: ohne ID_PLAY_FOLDER */
        if (!play_setup_shown()) {
            return 0;
        }
    }
    if (u->id >= ID_SUM_GO0 && u->id < ID_SUM_GO0 + SUM_GO_N && play_setup_shown()) {
        return 0;
    }
    /* W172/P5: Liste + Detailknoepfe nur mit Packs, Pack Creator nur im
     * leeren Zustand und nur, wenn die Anwendung neben dem Launcher liegt. */
    if ((u->id == ID_PK_LIST || u->id == ID_PK_UP || u->id == ID_PK_DOWN ||
         u->id == ID_PK_CHECKALL || u->id == ID_PK_TOGGLE ||
         u->id == ID_PK_CHECK || u->id == ID_PK_DEL) && packs_count() == 0) {
        return 0;
    }
    if (u->id == ID_PK_CREATOR && (SB_EDITION_COMMUNITY || packs_count() != 0 || g_creator != 1)) {
        return 0;
    }
    /* W170 LAUNCHER-P1/B4+B7: Schalter ohne Wirkung sind keine Bedienung.
     * Die Elemente bleiben angelegt, damit Speichern/Laden/Voreinstellungen
     * unveraendert laufen (W171: auch keine Infozeile mehr, Konzept 0.8). */
    if (u->id == ID_ASPECT) {
        return 0;
    }
    if (!dg_ctl_visible(u->id)) { /* W279: Absturz-Karte (Knoepfe nur mit Karte, Update-Karte weicht) */
        return 0;
    }
    /* W250: Hinweis nur bei neuerer Version, Einstellung nur mit Release-Version (sonst Hinweistext).
     * Die Erstabfrage ist seit W896 eine Frage des Abfragesystems (launcher_questions.c). */
    if (u->id == ID_UPD_OPEN && (g_upd_ask || g_upd_res.result != LUPD_R_NEWER)) {
        return 0;
    }
    if ((u->id == ID_UPD_AUTO || u->id == ID_UPD_NOW) && !g_upd_ver[0]) {
        return 0;
    }
    /* W171: Live-Ton liegt in der eingeklappten Diagnose (Erweitert) */
    if ((u->id == ID_LIVE || u->id == ID_LOGWIN) && !g_diag_open) { /* W639: + Log-Fenster */
        return 0;
    }
    /* W171: Rueckgaengig nur, solange ein automatisches Umschalten offen ist */
    if (u->id == ID_UNDO && !g_undo_on) {
        return 0;
    }
    if ((u->id == ID_LAYOUT || u->id == ID_LAYOUT_LBL) && g_lay.id == LLAY_0) { /* W281: Layout 0 bleibt wie heute */
        return 0;
    }
    return u->page == PG_ALL || u->page == page ||
           (u->page == PG_NOTPLAY && page != P_PLAY);
}

/* Tabstopps der Tastenuebersicht (Dialog-Einheiten aus der Schrift). */
void keys_tabstops(void)
{
    HWND e = ctl(ID_KEYS);
    TEXTMETRICW tm;
    HDC dc;
    HGDIOBJ o;
    int du;
    if (!e) {
        return;
    }
    dc = GetDC(e);
    o = SelectObject(dc, g_f[F_SMALL]);
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, o);
    ReleaseDC(e, dc);
    du = MulDiv(SX(100), 4, tm.tmAveCharWidth ? tm.tmAveCharWidth : 7); /* W227: 112 -> 100, zweite Spalte passt */
    SendMessageW(e, EM_SETTABSTOPS, 1, (LPARAM)&du);
}

void ui_relayout(void)
{
    int i;
    for (i = 0; i < g_ui_n; i++) {
        if (g_ui[i].parent == g_hwnd) {
            ui_place(&g_ui[i]);
        }
    }
    keys_tabstops();
    tips_place(); /* W172 */
}

/* ------------------------------------------------------------------ */
/* Bild zusammensetzen                                                 */
/* ------------------------------------------------------------------ */
static int g_in_compose; /* W792: compose_body laeuft (card() notiert Karten fuer den Weihnachts-Skin) */

void base_build(void)
{
    int W = SX(lay_tw()), H = SX(lay_th()), x, y, NW = SX(lay_nav()); /* W281 */
    if (!cv_make(&g_base, W, H)) {
        return;
    }
    GdiFlush();
    if (g_bg_on && bg_load() && bg_scaled(W, H)) {
        memcpy(g_base.px, g_bgs, (size_t)W * H * 4);
    } else {
        for (y = 0; y < H; y++) {
            double fy = (double)y / H;
            int r = 17 - (int)(6 * fy), g = 19 - (int)(6 * fy),
                b = 24 - (int)(7 * fy);
            uint32_t c = ((uint32_t)r << 16) | ((uint32_t)g << 8) |
                         (uint32_t)b;
            for (x = 0; x < W; x++) {
                g_base.px[(size_t)y * W + x] = c;
            }
        }
    }
    /* Titelleiste, Navigation, Fussleiste: halbtransparente Flaechen. */
    cv_fill(&g_base, 0, 0, W, SX(TITLE_H), RGB(4, 5, 7), 150, 0);
    cv_fill(&g_base, 0, SX(TITLE_H), NW, H - SX(TITLE_H),
            RGB(6, 7, 10), 165, 0);
    cv_fill(&g_base, NW - 1, SX(TITLE_H), 1, H - SX(TITLE_H),
            RGB(255, 255, 255), 16, 0);
    cv_fill(&g_base, 0, SX(TITLE_H) - 1, W, 1, RGB(255, 255, 255), 16, 0);
    cv_fill(&g_base, NW, H - SX(BOT_H), W - NW, SX(BOT_H),
            RGB(4, 5, 7), 120, 0);
    cv_fill(&g_base, NW, H - SX(BOT_H), W - NW, 1,
            RGB(255, 255, 255), 14, 0);
    /* W398 LAUNCHER-GAMESWITCH: Das Logo links entfaellt, die Spielnamen selbst sind der Umschalter (Tabs
     * ID_GAME_*). Darueber klein und gedimmt die Projektzeile. Plaketten (Edition/Beta) stehen rechts neben der
     * Statusanzeige und werden mit ihr in hdr_paint_status gezeichnet. */
    hdr_paint_sub(); /* W401: Projektzeile + Edition/Beta */
    /* Fuss der Navigation (W281: in a/b steht dort die Layout-Vorschau) */
    if (g_lay.id == LLAY_0) {
        cv_text(&g_base, g_f[F_TINY], LT("gui.foot_hint"),
                SX(20), H - SX(58), SX(NAV_W - 28), SX(44), C_FAINT,
                DT_LEFT | DT_WORDBREAK);
    }
}

void card(int x, int y, int w, int h, const char *title)
{
    if (g_in_compose) { /* W792: Lage der Karte fuer die Schneekante des Weihnachts-Skins (nur Geometrie) */
        RECT q;
        if (lay_b()) {
            lay_paint_px(x, y, w, h, &q);
        } else {
            q.left = SX(x);
            q.top = SX(y);
            q.right = SX(x + w);
            q.bottom = SX(y + h);
        }
        xmas_card_note(&q);
    }
    L_fill(x, y, w, h, C_PANEL, 214, 10);
    L_ring(x, y, w, h, RGB(255, 255, 255), 20, 10);
    if (title && *title) {
        L_text(F_CARD, title, x + 18, y + 12, w - 36, 24, C_TEXT,
               DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    }
}

void label(int font, const char *t, int x, int y, int w, int h,
                  COLORREF c)
{
    L_text(font, t, x, y, w, h, c, DT_LEFT | DT_WORDBREAK);
}

void label1(int font, const char *t, int x, int y, int w, int h,
                   COLORREF c)
{
    L_text(font, t, x, y, w, h, c,
           DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
}

void dot(int x, int y, COLORREF c)
{
    L_fill(x, y, 10, 10, c, 255, 5);
}

/* Spiel-Box: 4:3, maximal in w x h (Pillar-/Letterbox). */
int pergame_box_169(void); /* W402: LoC mit Bildformat 16:9 -> Box 16:9 statt 4:3 */
void aspect_box_for(unsigned w, unsigned h, unsigned *bw, unsigned *bh)
{
    unsigned ax = 4, ay = 3;
    if (w == 0 || h == 0) {
        *bw = 0;
        *bh = 0;
        return;
    }
    if (pergame_box_169()) {
        ax = 16;
        ay = 9;
    }
    *bw = h * ax / ay;
    *bh = h;
    if (*bw > w) {
        *bw = w;
        *bh = w * ay / ax;
    }
}

static void paint_preview(int x, int y, int w, int h)
{
    L_fill(x, y, w, h, RGB(0, 0, 0), 235, 8);
    if (g_prev_w > 0 && g_prev_h > 0) {
        RECT pr; /* W281: Flaeche wie L_fill (Layout b abgebildet) */
        int ow, oh;
        long pw = (long)g_prev_w, ph = (long)g_prev_h;
        int ox, oy;
        unsigned bw, bh;
        if (lay_b()) {
            lay_paint_px(x, y, w, h, &pr);
        } else {
            pr.left = SX(x);
            pr.top = SX(y);
            pr.right = SX(x) + SX(w);
            pr.bottom = SX(y) + SX(h);
        }
        ow = (pr.right - pr.left) - SX(20);
        oh = (pr.bottom - pr.top) - SX(20);
        if ((long)ow * ph > (long)oh * pw) {
            ow = (int)((long)oh * pw / ph);
        } else {
            oh = (int)((long)ow * ph / pw);
        }
        ox = pr.left + ((pr.right - pr.left) - ow) / 2;
        oy = pr.top + ((pr.bottom - pr.top) - oh) / 2;
        cv_fill(&g_bb, ox, oy, ow, oh, RGB(10, 10, 10), 255, 0);
        aspect_box_for((unsigned)ow, (unsigned)oh, &bw, &bh);
        { /* W107: Hor+-Rand der Mission je nach Bildraender-Einstellung */
            int ix = ox + (ow - (int)bw) / 2, iy = oy + (oh - (int)bh) / 2, side;
            int pill = (int)bw < ow;
            int len = pill ? ix - ox : iy - oy;
            int fw = (int)((long)g_prev_ew * (long)(pill ? (int)bw : (int)bh) / 100);
            for (side = 0; side < 2 && len > 0 && g_prev_edge != 1; side++) {
                int d; /* harter Schnitt: Rand bleibt schwarz */
                for (d = 0; d < len; d++) {
                    double f = 1.0, u;
                    int r, g, b;
                    if (g_prev_edge == 2) {
                        u = fw > 0 ? ((double)d + 0.5) / (double)fw : 1.0;
                        if (u > 1.0) { u = 1.0; }
                        u = u * u * (3.0 - 2.0 * u);
                        f = 1.0 - (double)g_prev_es / 100.0 * u;
                    }
                    r = 10 + (int)((58 - 10) * f);
                    g = 10 + (int)((72 - 10) * f);
                    b = 10 + (int)((88 - 10) * f);
                    if (pill) {
                        cv_fill(&g_bb, side ? ix + (int)bw + d : ix - 1 - d, oy, 1, oh,
                                RGB(r, g, b), 255, 0);
                    } else {
                        cv_fill(&g_bb, ox, side ? iy + (int)bh + d : iy - 1 - d, ow, 1,
                                RGB(r, g, b), 255, 0);
                    }
                }
            }
        }
        cv_ring(&g_bb, ox, oy, ow, oh, RGB(255, 255, 255), 40, 0, 1);
        {
            int ix = ox + (ow - (int)bw) / 2, iy = oy + (oh - (int)bh) / 2;
            int sh = (int)bh < 70 || (int)bw < SX(200); /* W171: kurz, wenn der Text nicht passt */
            cv_fill(&g_bb, ix, iy, (int)bw, (int)bh, RGB(44, 92, 128), 255, 0);
            cv_text(&g_bb, g_f[sh ? F_TINY : F_SEMI], pergame_box_169() ? (sh ? "16:9" : LT("gui.preview_169")) /* W402 */
                                                         : sh ? "4:3" : LT("gui.preview_43"), ix, /* W148 */
                    iy, (int)bw, (int)bh, C_TEXT,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    } else {
        L_text(F_BODY, LT("gui.preview_nores"), x, y, w, h, C_DIM,
               DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
}

/* W172/P6: Spiel, Grafik, Anzeige, Packs, Steuerung (Konzept 4.1) */
sumrow_t g_sum[SUM_N];
const int kSumPage[SUM_N] = { P_ADV, P_GFX, P_DISPLAY, P_PACKS, P_CTRL };
/* W159: VR-Hinweis unter dem VR-Knopf + Runtime da (update_vr_button). */
char g_vr_hint[256];
int g_vr_present;

/* W171: Begruendungszeile einer Regel (Muster A/B/D/E), nur wenn sie greift.
 * Rueckgabe = belegte Hoehe (0 = nichts gezeichnet). */
int paint_reason(int rule, int x, int y, int w, int h)
{
    const lr_res_t *r;
    COLORREF c;
    int tx = x;
    if (rule < LR_FIRST || rule > LR_LAST || !g_rr[rule].active) {
        return 0;
    }
    r = &g_rr[rule];
    c = r->level == LR_LVL_ERR    ? C_ERR
        : r->level == LR_LVL_WARN ? C_WARN
        : r->level == LR_LVL_LOCK ? C_ACCENT_HI
                                  : C_DIM;
    if (r->level == LR_LVL_LOCK && g_has_icons) { /* Muster D: Schloss */
        wchar_t ic = 0xE72E;
        RECT q; /* W281 */
        lay_px(x, y, 14, 16, 0, 0, &q);
        cv_textw(&g_bb, g_f[F_ICONSM], &ic, 1, q.left, q.top, SX(14), SX(16), c,
                 DT_LEFT | DT_TOP | DT_SINGLELINE);
        tx += 16;
    }
    L_text(F_TINY, r->text, tx, y, w - (tx - x), h, c,
           h > 18 ? (DT_LEFT | DT_WORDBREAK)
                  : (DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS));
    return h;
}

/* Erster greifender Grund einer Liste (Startsperre: R4/R3 vor R5). */
int first_rule(const int *rules, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        if (g_rr[rules[i]].active) {
            return rules[i];
        }
    }
    return 0;
}

int launch_blocked(void)
{
    return g_rr[3].disable || g_rr[4].disable;
}

/* W220 PLAY-LAYOUT: Textzeilen der Einrichtungskarte (eine Quelle fuer
 * Zeichnen und Selbsttest 62). text == NULL: Zeile leer. */

char g_img_path[1024]; /* W220: Pfad, zu dem g_img_msg gehoert */
/* W220: Pruef-Fixture (Selbsttest/Shots ohne echtes Abbild): gilt nur fuer
 * genau diesen Pfad, sonst echte Pruefung. */
char g_imgfix_path[1024];
int g_imgfix_rc;
char g_imgfix_msg[600];
int g_imgfix_ed; /* W231: Fassung der Fixture (LCFG_ED_*) */

/* W641 LAUNCHER-SPEED: Ergebnis der letzten Abbildpruefung. ui_from_settings (Start, jeder Spielwechsel, Profil laden)
 * oeffnete das Abbild jedes Mal neu, las die default.xbe (MB) und rechnete SHA-256 - im UI-Thread. Unveraenderte Datei
 * (gleicher Pfad, gleiche Groesse, gleiche Zeitstempel, gleiche Datei-ID) und gleiche Sprache (Meldung) = gleiches
 * Ergebnis. Nur fuer Dateien (Ordner-Modus pruefte die default.xbe darin: nie gemerkt). "Pruefen" prueft immer neu. */
static struct {
    int have, rc;
    char path[1024], lang[8], msg[600];
    BY_HANDLE_FILE_INFORMATION fi;
} g_imgc;

static int img_file_id(const char *path, BY_HANDLE_FILE_INFORMATION *fi)
{
    wchar_t w[1100];
    HANDLE h;
    int ok;
    if (!path || !path[0] || !u8_to_w(path, w, 1100)) {
        return 0;
    }
    h = CreateFileW(w, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    ok = GetFileInformationByHandle(h, fi) && !(fi->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    CloseHandle(h);
    return ok;
}

static int img_check_fresh(const char *path, char *msg, size_t cap)
{
    BY_HANDLE_FILE_INFORMATION fi;
    int rc = lcfg_image_check(path, msg, cap), fok = img_file_id(path, &fi);
    g_imgc.have = 0;
    if (fok && strlen(path) < sizeof g_imgc.path && strlen(msg) < sizeof g_imgc.msg) {
        g_imgc.fi = fi;
        g_imgc.rc = rc;
        strcpy_s(g_imgc.path, sizeof g_imgc.path, path);
        strcpy_s(g_imgc.msg, sizeof g_imgc.msg, msg);
        strncpy_s(g_imgc.lang, sizeof g_imgc.lang, sb_lang_code(), _TRUNCATE);
        g_imgc.have = 1;
    }
    return rc;
}

int img_check(const char *path, char *msg, size_t cap)
{
    if (g_imgfix_path[0] && path && strcmp(path, g_imgfix_path) == 0) {
        strcpy_s(msg, cap, g_imgfix_msg);
        return g_imgfix_rc;
    }
    return img_check_fresh(path, msg, cap);
}

/* W641: wie img_check, aber eine unveraenderte Datei nicht erneut lesen (siehe g_imgc) */
int img_check_cached(const char *path, char *msg, size_t cap)
{
    BY_HANDLE_FILE_INFORMATION fi;
    if (g_imgfix_path[0] && path && strcmp(path, g_imgfix_path) == 0) {
        return img_check(path, msg, cap);
    }
    if (g_imgc.have && path && strcmp(path, g_imgc.path) == 0 && strcmp(sb_lang_code(), g_imgc.lang) == 0 &&
        img_file_id(path, &fi) && fi.nFileSizeHigh == g_imgc.fi.nFileSizeHigh &&
        fi.nFileSizeLow == g_imgc.fi.nFileSizeLow && fi.nFileIndexHigh == g_imgc.fi.nFileIndexHigh &&
        fi.nFileIndexLow == g_imgc.fi.nFileIndexLow && fi.dwVolumeSerialNumber == g_imgc.fi.dwVolumeSerialNumber &&
        CompareFileTime(&fi.ftLastWriteTime, &g_imgc.fi.ftLastWriteTime) == 0 &&
        CompareFileTime(&fi.ftCreationTime, &g_imgc.fi.ftCreationTime) == 0) {
        strcpy_s(msg, cap, g_imgc.msg);
        return g_imgc.rc;
    }
    return img_check_fresh(path, msg, cap);
}

void imgfix_set(const char *path, int rc, const char *msg)
{
    strcpy_s(g_imgfix_path, sizeof g_imgfix_path, path ? path : "");
    g_imgfix_rc = rc;
    strcpy_s(g_imgfix_msg, sizeof g_imgfix_msg, msg ? msg : "");
}

void play_setup_rows(psrow_t *rw)
{
    char cur[1024];
    memset(rw, 0, sizeof(psrow_t) * PSR_N);
    rw[PSR_TXT].text = LT("gui.play_setup_txt");
    rw[PSR_TXT].font = F_SMALL;
    rw[PSR_TXT].x = CX0 + 18; rw[PSR_TXT].y = CY0 + 250;
    rw[PSR_TXT].w = CW - 36; rw[PSR_TXT].h = 20;
    rw[PSR_TXT].single = 1; rw[PSR_TXT].col = C_DIM;
    /* Ergebniszeile unter dem Pfadfeld: Pruefergebnis (nur fuer den
     * aktuellen Pfad), sonst Erststart-Schritte (W217), sonst Fehler (R3) */
    rw[PSR_MSG].font = F_SMALL;
    rw[PSR_MSG].x = CX0 + 18; rw[PSR_MSG].y = CY0 + 318;
    rw[PSR_MSG].w = CW - 36; rw[PSR_MSG].h = 36;
    cur[0] = '\0';
    if (ctl(ID_IMAGE)) {
        ui_gettext(ctl(ID_IMAGE), cur, sizeof cur);
    }
    if (g_img_msg[0] && cur[0] && strcmp(cur, g_img_path) == 0) {
        rw[PSR_MSG].text = g_img_msg;
        rw[PSR_MSG].col = g_img_ok ? C_OK : C_ERR;
    } else if (!cur[0] && !g_cur.game_image[0] && !g_cur.media_root[0] &&
               !g_cur.xbe_path[0]) {
        rw[PSR_MSG].text = LT("gui.play_firstrun"); /* W217 FIRST-RUN */
        rw[PSR_MSG].col = C_TEXT;
    } else if (g_rr[3].active) {
        rw[PSR_MSG].text = g_rr[3].text;
        rw[PSR_MSG].reason = 1;
    } else if (!cur[0] && g_cur.media_root[0]) {
        rw[PSR_MSG].text = LT("gui.play_folder_used");
        rw[PSR_MSG].col = C_DIM;
    }
#if SB_EDITION_COMMUNITY
    rw[PSR_DISC].text = LT("gui.play_own_disc");
#endif
    rw[PSR_DISC].font = F_TINY;
    rw[PSR_DISC].x = CX0 + 18; rw[PSR_DISC].y = CY0 + 360;
    rw[PSR_DISC].w = CW - 36; rw[PSR_DISC].h = 30;
    rw[PSR_DISC].col = C_FAINT;
    /* W635: Zeile "Have an extracted game folder instead?" + Sprungknopf entfallen */
}

/* W250 UPDATE-CHECK: Karte rechts neben den Startknoepfen (frei auf jeder
 * Spielen-Ansicht): Hinweis auf eine
 * neuere Version. Knopf ID_UPD_OPEN (build_controls); die Erstabfrage ist seit W896 eine Frage. */
void upd_tag_disp(const char *tag, char *out, size_t cap)
{
    strcpy_s(out, cap, (tag[0] == 'v' || tag[0] == 'V') ? tag + 1 : tag);
}

static void upd_paint_play(void)
{
    char t[256], v[64];
    if (dg_paint_play()) { /* W279: "The last session crashed" hat Vorrang */
        return;
    }
    if (g_upd_res.result == LUPD_R_NEWER) { /* W896: Erstabfrage ist eine Frage des Abfragesystems (keine Karte) */
        card(UPD_X, UPD_Y, UPD_W, 96, LT("gui.upd_new_title"));
        upd_tag_disp(g_upd_res.rel.tag, v, sizeof v);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.upd_new"), v);
        label1(F_SMALL, t, UPD_X + 18, UPD_Y + 34, UPD_W - 36, 20, C_ACCENT_HI);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.upd_cur"), g_upd_ver);
        label1(F_TINY, t, UPD_X + 18, UPD_Y + 64, UPD_W - 36 - 168, 24, C_DIM);
    }
}

/* W281 LAUNCHER-SIZE: Spielen in Layout b - Start-Bereich (Knoepfe links,
 * Kurzstand rechts) und sechs Statuskarten (Spiel, Grafik, Anzeige, Packs,
 * Steuerung, Primaerfeuer); Einrichtungskarte wie heute. Rechtecke im
 * Entwurfsraster aus launcher_layout.c (llay_b_*). */
static void paint_play_b(void)
{
    int i, r[4], sa[4], hn[4];
    static const int kBig[] = { 4, 3 }, kVr[] = { 5 };
    SetTextCharacterExtra(g_bb.dc, SX(3));
    L_text(F_HERO, "STEEL BATTALION", CX0 - 2, CY0 - 2, CW, 50, C_TEXT,
           DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    SetTextCharacterExtra(g_bb.dc, 0);
    label1(F_BODY, LT("gui.start_sub"), CX0, CY0 + 50, CW, 22, C_DIM);
    llay_b_start_area(sa);
    card(sa[0], sa[1], sa[2], sa[3], NULL);
    llay_b_start_hint(hn);
    {
        int rr = first_rule(kBig, 2);
        if (!rr) {
            rr = first_rule(kVr, 1);
        }
        if (rr) {
            paint_reason(rr, hn[0], hn[1], hn[2], hn[3]);
        } else {
            label1(F_TINY, g_vr_hint, hn[0], hn[1], hn[2], hn[3], C_DIM);
        }
    }
    if (g_upd_res.result != LUPD_R_NEWER) { /* Platz der Update-Karte */
        int x = sa[0] + 372, w = sa[0] + sa[2] - 18 - x;
        dot(x, sa[1] + 27, g_sum[0].col);
        label1(F_CARD, LT(launch_blocked() ? "gui.play_setup" : "gui.sum_title"), x + 18,
               sa[1] + 18, w - 18, 26, C_TEXT);
        label(F_SMALL, g_sum[0].value, x, sa[1] + 52, w, 40, C_DIM);
        label(F_TINY, LT("gui.foot_hint"), x, sa[1] + 98, w, 34, C_FAINT);
    }
    upd_paint_play();
    if (play_setup_shown()) { /* wie paint_play (Einrichtungskarte) */
        psrow_t rw[PSR_N];
        int k;
        play_setup_rows(rw);
        card(CX0, CY0 + 216, CW, PLAY_SETUP_H, LT("gui.play_setup"));
        for (k = 0; k < PSR_N; k++) {
            if (!rw[k].text) {
                continue;
            }
            if (rw[k].reason) {
                paint_reason(3, rw[k].x, rw[k].y, rw[k].w, rw[k].h);
            } else if (rw[k].single) {
                label1(rw[k].font, rw[k].text, rw[k].x, rw[k].y, rw[k].w, rw[k].h,
                       rw[k].col);
            } else {
                label(rw[k].font, rw[k].text, rw[k].x, rw[k].y, rw[k].w, rw[k].h,
                      rw[k].col);
            }
        }
        return;
    }
    for (i = 0; i < SUM_N && i < LLAY_BCARD_N - 1; i++) {
        llay_b_card(i, r);
        card(r[0], r[1], r[2], r[3], NULL);
        dot(r[0] + 18, r[1] + 20, g_sum[i].col);
        label1(F_SEMI, g_sum[i].label, r[0] + 36, r[1] + 13, r[2] - 54, 24, C_TEXT);
        label(F_SMALL, g_sum[i].value, r[0] + 18, r[1] + 44, r[2] - 36, 44, C_DIM);
    }
    llay_b_card(LLAY_BCARD_N - 1, r);
    if (!g_rr[26].active) { /* Primaerfeuer (nur Tastatur-Standardbelegung, R26) */
        L_fill(r[0], r[1], r[2], r[3], C_ACCENT, 46, 10);
        L_ring(r[0], r[1], r[2], r[3], C_ACCENT, 140, 10);
        label1(F_SEMI, LT("gui.primfeuer"), r[0] + 18, r[1] + 13, r[2] - 36, 24, C_ACCENT_HI);
        label(F_BODY, LT("gui.primfeuer_hint"), r[0] + 18, r[1] + 44, r[2] - 36, 72, C_TEXT);
    } else {
        card(r[0], r[1], r[2], r[3], NULL);
        label(F_SMALL, g_sum[4].value, r[0] + 18, r[1] + 44, r[2] - 36, 44, C_DIM);
    }
}

static void paint_play(void)
{
    int i, y;
    static const int kBig[] = { 4, 3 }, kVr[] = { 5 };
    if (lay_b()) { /* W281 */
        paint_play_b();
        return;
    }
    SetTextCharacterExtra(g_bb.dc, SX(3));
    L_text(F_HERO, "STEEL BATTALION", CX0 - 2, CY0 - 2, CW, 50, C_TEXT,
           DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    SetTextCharacterExtra(g_bb.dc, 0);
    label1(F_BODY, LT("gui.start_sub"), CX0, CY0 + 50, CW, 22, C_DIM);
    /* Nutzer 7.11.: keine Schnellhilfe neben dem Startknopf (schlichter);
     * Tastenhilfe steht auf der Seite Controls. */
    /* Grund unter den Startknoepfen (Muster E/A), sonst VR-Hinweis */
    {
        int r = first_rule(kBig, 2);
        if (!r) {
            r = first_rule(kVr, 1);
        }
        if (r) {
            paint_reason(r, CX0, CY0 + 190, 330, 18);
        } else {
            label1(F_TINY, g_vr_hint, CX0, CY0 + 190, 330, 18, C_DIM);
        }
    }
    if (play_setup_shown()) {
        /* W172/P6: Einrichtungskarte (Spieldaten fehlen/ungueltig oder
         * "Aendern" an der Spiel-Zeile): Disc-Abbild waehlen + pruefen,
         * Ordner-Modus nur als Verweis nach Erweitert (Konzept 4.1). */
        psrow_t rw[PSR_N];
        int k;
        play_setup_rows(rw);
        card(CX0, CY0 + 216, CW, PLAY_SETUP_H, LT("gui.play_setup"));
        for (k = 0; k < PSR_N; k++) {
            if (!rw[k].text) {
                continue;
            }
            if (rw[k].reason) { /* konkreter Fehler aus dem Regelwerk (R3) */
                paint_reason(3, rw[k].x, rw[k].y, rw[k].w, rw[k].h);
            } else if (rw[k].single) {
                label1(rw[k].font, rw[k].text, rw[k].x, rw[k].y, rw[k].w, rw[k].h,
                       rw[k].col);
            } else {
                label(rw[k].font, rw[k].text, rw[k].x, rw[k].y, rw[k].w, rw[k].h,
                      rw[k].col);
            }
        }
    } else {
        /* W172/P6: Bereitschaft mit Sprunglinks ("Aendern" = Seite der
         * Ursache; Punkt gruen/gelb/rot). */
        card(CX0, CY0 + 216, CW, 232, LT("gui.sum_title"));
        for (i = 0, y = CY0 + 256; i < SUM_N; i++, y += 36) {
            dot(CX0 + 20, y + 6, g_sum[i].col);
            label1(F_SMALL, g_sum[i].label, CX0 + 40, y, 100, 22, C_DIM);
            label1(F_SMALL, g_sum[i].value, CX0 + 142, y, CW - 142 - 18 - 112, 22,
                   C_TEXT);
        }
    }
    upd_paint_play(); /* W250 */
    if (g_orig_mask && !play_setup_shown()) { /* W278: Hinweis statt Primaerfeuer (neue Installation = Original, ohne Hinweis) */
        orig_paint_play(0);
    } else
    /* Primaerfeuer deutlich (nur Tastatur-Standardbelegung, R26) */
    if (!g_rr[26].active) {
        L_fill(CX0, CY0 + 456, CW, 40, C_ACCENT, 46, 10);
        L_ring(CX0, CY0 + 456, CW, 40, C_ACCENT, 140, 10);
        label1(F_SEMI, LT("gui.primfeuer"), CX0 + 18, CY0 + 465, 130, 22,
               C_ACCENT_HI);
        label1(F_BODY, LT("gui.primfeuer_hint"), CX0 + 140, CY0 + 465, CW - 156,
               22, C_TEXT);
    }
}

void combo_add(HWND cb, const char *u8);
/* W227: Eintraege mit Beschriftung ("Res. 80 %"), auch beim Sprachwechsel */
void vrres_fill(HWND c)
{
    int i, sel = ComboBox_GetCurSel(c);
    ComboBox_ResetContent(c);
    for (i = 0; i < KVRRES_N; i++) {
        char t[32];
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.vr_res_fmt"), kVrRes[i]);
        combo_add(c, t);
    }
    if (sel >= 0) {
        ComboBox_SetCurSel(c, sel);
    }
}

int vrres_index(int pct)
{
    int k, best = 0;
    for (k = 0; k < KVRRES_N; k++) {
        if (abs(kVrRes[k] - pct) < abs(kVrRes[best] - pct)) { best = k; }
    }
    return best;
}

/* Nutzer 14.11.: auf der Anzeige-Seite nur Warnungen/Fehler/Sperren zeigen,
 * reine Erklaerzeilen (Stufe Info) entfallen. */
static int paint_reason_alert(int rule, int x, int y, int w, int h)
{
    if (rule < LR_FIRST || rule > LR_LAST || !g_rr[rule].active || g_rr[rule].level == LR_LVL_INFO) {
        return 0;
    }
    return paint_reason(rule, x, y, w, h);
}

/* W171: Seite Anzeige (Bildschirm, Bildrate, VR-Vorschau, Bildformat,
 * Render-Skalierung). */
static void paint_display(void)
{
    /* Nutzer 14.11.: Erklaerzeilen weg (nur Warnungen/Sperren). W291 ESC-REWORK:
     * links eine Karte "Anzeige" (Bildschirm, Bildrate, Render-Skalierung) und
     * VR, rechts "Breitbild"; Verlauf und Cockpit-Ansicht nur mit "Erweitert"
     * (wie das ESC-Menue). */
    int py = disp_preview_y(); /* W296: Verlauf bei "Fade out" */
    int dy = g_game == LGAME_LOC ? DISP_LOC_DY : 0; /* W632: LoC - Zeile Bildformat oben in der Karte Breitbild */
    if (g_disp_tab == 1) { /* W632: Display > Advanced (vorher Karte auf Erweitert) */
        paint_adv_shared();
        if (g_game != LGAME_LOC) { /* W635: Cockpit-Ansicht (vorher nur mit "Show advanced settings" auf Display) */
            card(CX0, DISP_CAM_Y, CW, DISP_CAM_H, LT("gui.disp_cam_card"));
            label1(F_SMALL, LT("gui.cpersp"), CX0 + 18, DISP_CAM_Y + 40, DISP_FT_LBL_W, 30, C_DIM);
            label1(F_SMALL, LT("gui.cpanini"), CX0 + 18, DISP_CAM_Y + 74, DISP_FT_LBL_W, 30, C_DIM); /* W227 */
            label1(F_SMALL, LT("gui.cwidth"), CX0 + 18, DISP_CAM_Y + 108, DISP_FT_LBL_W, 30, C_DIM); /* W235 */
            paint_reason_alert(34, CX0 + 18, DISP_CAM_Y + 144, CW - 36, 16); /* R34 nur als Sperre (VR) */
        }
        return;
    }
    /* W546 (#138): Zeile "Bildschirm" unter dem Anzeigemodus; W539: Zeile "Monitor-Bild"; Zeilen 32 px, VR-Karte endet vor LAY_ADV_Y */
    card(CX0, CY0, COLW, 308, LT("gui.grp_display")); /* W626: Zeile Monitor-Bild -> Grafik, Karte 32 kuerzer */
    label1(F_SMALL, LT("gui.gfx_winmode"), CX0 + 18, CY0 + 44, 100, 30, C_DIM);
    label1(F_SMALL, LT("gui.disp_screen"), CX0 + 18, CY0 + 76, 100, 30, C_DIM);
    label1(F_SMALL, LT("gui.disp_hz"), CX0 + 18, CY0 + 108, 100, 30, C_DIM);
    label1(F_SMALL, LT("gui.gfx_res"), CX0 + 18, CY0 + 140, 100, 30, C_DIM);
    label1(F_SMALL, LT("gui.gfx_wh"), CX0 + 18, CY0 + 172, 100, 30, C_DIM);
    label1(F_BODY, U8_TIMES, CX0 + 215, CY0 + 172, 14, 30, C_DIM);
    label1(F_SMALL, LT("gui.gfx_ipfps"), CX0 + 18, CY0 + 204, 100, 30, C_DIM);
    label1(F_SMALL, LT("gui.rs_label"), CX0 + 18, CY0 + 236, 100, 30, C_DIM);
    if (!paint_reason_alert(10, CX0 + 18, CY0 + 268, COLW - 36, 30)) {
        paint_reason_alert(9, CX0 + 18, CY0 + 268, COLW - 36, 30);
    }

    if (g_game != LGAME_LOC) { /* W635: VR-Karte nur SB - in LoC wirkungslos (W402 gui.loc_lock_vr), ausgeblendet */
        card(CX0, CY0 + 318, COLW, 118, LT("gui.disp_vr"));
        label1(F_SMALL, LT("gui.gfx_vr"), CX0 + 18, CY0 + 362, 100, 30, C_DIM);
        label1(F_SMALL, LT("gui.vr_perf"), CX0 + 18, CY0 + 396, 100, 30, C_DIM); /* W183 */
    }

    card(COL2, CY0, COLW, DISP_WIDE_H, LT("gui.disp_wide"));
    /* W278/W287: Breitbild/Cockpit-Ansicht experimentell = Symbol ID_XEXP_DISP */
    /* R13: festes Bildformat (S3.10) als Info, kein Schalter */
    if (g_game == LGAME_LOC) { /* W632: Bildformat (vorher LoC > Erweitert) als erste Zeile, Kurztext je Modus */
        int v = loctab_wide_val();
        label1(F_SMALL, LT("gui.loc_wide_title"), COL2 + 18, CY0 + 44, 100, 30, C_DIM);
        label(F_TINY, LT(v == LGAME_WIDE_169 ? "gui.loc_pf_169" : "gui.loc_pf_43"), COL2 + 18, CY0 + 80, COLW - 36, 48,
              C_DIM);
    } else {
        label(F_SMALL, g_rr[13].text, COL2 + 18, CY0 + 42, COLW - 36, 52, C_DIM); /* W402 */
    }
    label1(F_SMALL, LT("gui.gfx_edge"), COL2 + 18, CY0 + dy + 100, 100, 30, C_DIM);
    if (edge_fade_shown()) { /* W296 PRESET-ORIG: Verlaufszeile gehoert zu "Fade out" */
        label1(F_SMALL, LT("gui.gfx_edgefade"), COL2 + 18, CY0 + dy + 136, 100, 30, C_DIM);
        if (!paint_reason(11, COL2 + 120, CY0 + dy + 168, COLW - 138, 16)) {
            paint_reason(12, COL2 + 120, CY0 + dy + 168, COLW - 138, 16);
        }
    }
    /* W635: Cockpit-Kamera/Panini/Breite stehen auf Display > Advanced (Karte Cockpit-Ansicht) */
    paint_preview(COL2 + 18, CY0 + dy + py, COLW - 36, 104);
    { /* W632: bei LoC endet der Text an der Karte (mit "Erweitert" zwei Zeilen) */
        int iy = py + dy + 110, ih = DISP_WIDE_H - 8 - iy;
        label(F_SMALL, g_aspect_info, COL2 + 18, CY0 + iy, COLW - 36, ih < 64 ? ih : 64, C_TEXT);
    }
}

/* W171: Seite Grafik (Voreinstellungen, Bild, Remaster, HUD). */
/* W173: Abweichungs-Punkt (Konzept 4.3 "*") vor der Beschriftung. */
static void gfx_label(const char *key, int x, int y, int mark)
{
    if (mark) {
        L_fill(x + 6, y + 12, 6, 6, C_ACCENT_HI, 255, 3);
    }
    label1(F_SMALL, LT(key), x + 18, y, 100, 30, C_DIM);
}

static void paint_gfx(void)
{
    lgp_mask_t lock = gfx_lock_now(), dm = 0;
    int p = lcfg_gfx_preset(&g_gfx, lock);
    int fxbits = 0, k;
    lay_gfx_t l;
    lay_gfx(&l);
    if (p == LGP_CUSTOM) {
        lcfg_gfx_diff(&g_gfx, lcfg_gfx_base(&g_gfx, lock), lock, &dm);
    }
    for (k = 0; k < LFX_N; k++) {
        if (dm & ((lgp_mask_t)1 << (LGK_FX0 + k))) {
            fxbits = 1;
        }
    }
    if (g_gfx_tab == 0) { /* W626 GFX-SIMPLE: Voreinstellung - Presets + Vivid. W627 GFX-NAV: drei Bildkacheln (eigenes
                           * Testbild), Custom und Vivid darunter; Aufloesung/Bildrate nur auf der Seite Anzeige */
        card(CX0, GFX_Y0, CW, GFX_PRESET_CARD_H, LT("gui.gfx_preset_card"));
        L_text(F_TINY, LT("gui.gfx_pv_demo"), CX0 + 18, GFX_Y0 + 38, CW - 36, 18, C_FAINT,
               DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        /* W629: Vivid-Leiste im Kachelraster (gleiche Kanten wie die Kacheln), Erklaerung rechts neben dem Schalter */
        L_fill(CX0 + 18, GP_VIVID_Y, GP_GRID_W, GP_VIVID_H, RGB(255, 255, 255), 10, 8);
        L_ring(CX0 + 18, GP_VIVID_Y, GP_GRID_W, GP_VIVID_H, RGB(255, 255, 255), 28, 8);
        {
            int tx = CX0 + 18 + 12 + GP_VIVID_TW + 12, tw = GP_GRID_W - (tx - CX0 - 18) - 12;
            if (g_rr[20].active) { /* Muster D an der Voreinstellung */
                L_text(F_TINY, g_rr[20].text2, tx, GP_VIVID_Y, tw, GP_VIVID_H, C_ACCENT_HI,
                       DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            } else {
                L_text(F_SMALL, LT(LGP_COL(p == LGP_CUSTOM ? lcfg_gfx_base(&g_gfx, lock) : p) == LGP_ORIGINAL ?
                                   "gui.gfx_vivid_orig" : "gui.gfx_vivid_txt"),
                       tx, GP_VIVID_Y, tw, GP_VIVID_H, C_DIM, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            }
        }
        return;
    }
    if (g_gfx_tab == 2) { /* W626: Reiter Monitorbild. W683 (Nutzer 2.12.): ohne Auswahlliste - Kacheln mit Optionsfeld
                           * (Controls), im 6. Feld die Erklaerung der Stufen, darunter die Leiste Sharp | Grain timing */
        const int gx = CX0 + 18, hx = MONQ_PV_X(MONQ_PV_N), hy = MONQ_PV_Y(MONQ_PV_N);
        card(CX0, GFX_Y0, CW, MONQ_CARD_H, LT("gui.monq_label"));
        if (dm & LGP_MASK_MONQ) { /* weicht vom gewaehlten Preset ab (Marke wie gfx_label) */
            L_fill(CX0 + 6, GFX_Y0 + 38 + 6, 6, 6, C_ACCENT_HI, 255, 3);
        }
        L_text(F_TINY, LT("gui.gfx_monq_demo"), gx, GFX_Y0 + 38, CW - 36, 18, C_FAINT, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        L_text(F_TINY, LT(g_game == LGAME_LOC ? "gui.gfx_monq_txt_loc" : "gui.gfx_monq_txt"), hx + 4, hy, MONQ_PV_W - 8,
               MONQ_PV_H + 4 + MONQ_R_H, C_DIM, DT_LEFT | DT_WORDBREAK);
        L_fill(gx, MONQ_BAR_Y, GP_GRID_W, MONQ_BAR_H, RGB(255, 255, 255), 10, 8); /* Leiste wie Vivid */
        L_ring(gx, MONQ_BAR_Y, GP_GRID_W, MONQ_BAR_H, RGB(255, 255, 255), 28, 8);
        L_text(F_SMALL, LT("gui.grain_clock"), GCLOCK_LBL_X, MONQ_BAR_Y, GCLOCK_LBL_W, MONQ_BAR_H, C_DIM,
               DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        /* Erklaerungen unter den Haelften (Sharp grau: Stufe ist schon scharf) */
        L_text(F_TINY, LT(IsWindowEnabled(ctl(ID_MONQ_SHARP)) ? "gui.monq_sharp_txt" : "gui.monq_sharp_fixed"), gx + 4,
               MONQ_HINT_Y, MONQ_BAR_HALF - 16, MONQ_HINT_H, C_DIM, DT_LEFT | DT_WORDBREAK);
        L_text(F_TINY, LT("gui.grain_clock_txt"), gx + MONQ_BAR_HALF + 8, MONQ_HINT_Y, GP_GRID_W - MONQ_BAR_HALF - 12, MONQ_HINT_H,
               C_DIM, DT_LEFT | DT_WORDBREAK);
        return;
    }
    /* Reiter Erweitert: alle bisherigen Grafikoptionen (Karten mit den Gruppennamen des ESC-Menues) */
    if (g_game != LGAME_LOC) { /* W635: Cockpit & Monitor nur SB (in LoC beide Zeilen wirkungslos, W402) */
        card(CX0, l.cm_y, COLW, l.cm_h, LT("gui.grp_cockpit"));
        /* W287: Symbol ID_XEXP_HUD */
        gfx_label("gui.gfx_monitor", CX0, l.cm_y + 44, (dm & ((lgp_mask_t)1 << LGK_MFX)) != 0); /* W252 */
        gfx_label("gui.gfx_cview", CX0, l.cm_y + 80, ctl(ID_CHIDE) && ComboBox_GetCurSel(ctl(ID_CHIDE)) > 0); /* W319 */
    }

    card(CX0, l.wl_y, COLW, l.wl_h, LT("gui.grp_world"));
    /* W287: Symbol ID_XEXP_WORLD */
    gfx_label("gui.gfx_light", CX0, l.wl_y + 44, (dm & ((lgp_mask_t)1 << LSHX_SHADING)) != 0);
    gfx_label("gui.gfx_shadow", CX0, l.wl_y + 80, (dm & ((lgp_mask_t)1 << LSHX_SHADOW)) != 0);
    gfx_label("gui.gfx_soft", CX0, l.wl_y + 116, (dm & ((lgp_mask_t)1 << LSHX_SOFT)) != 0);
    if (!paint_reason(15, CX0 + 18, l.wl_y + l.wl_rr, COLW - 36, 16)) {
        paint_reason(16, CX0 + 18, l.wl_y + l.wl_rr, COLW - 36, 16);
    }

    card(CX0, l.vw_y, COLW, 84, LT("gui.gfx_view_card")); /* W595 VIEW-DIST */
    gfx_label("gui.gfx_view", CX0, l.vw_y + 44, (dm & LGP_MASK_VIEW) != 0);

    card(COL2, l.fx_y, COLW, l.fx_h, LT("gui.gfx_fx"));
    /* W287: Symbol ID_XEXP_IMAGE */
    gfx_label("gui.gfx_fx", COL2, l.fx_y + 44, fxbits);
    gfx_label("gui.gfx_aa", COL2, l.fx_y + 80, (dm & ((lgp_mask_t)1 << LSHX_AA)) != 0);
    { /* W592 EDGE-AA: MSAA und interne Aufloesung in einer Zeile (Punkt = weicht vom Preset ab) */
        int y = l.fx_y + 116;
        if (dm & LGP_MASK_AAMS) { L_fill(COL2 + 6, y + 12, 6, 6, C_ACCENT_HI, 255, 3); }
        label1(F_SMALL, LT("gui.gfx_msaa"), COL2 + 18, y, 44, 30, C_DIM);
        if (dm & LGP_MASK_AASS) { L_fill(COL2 + 128, y + 12, 6, 6, C_ACCENT_HI, 255, 3); }
        label(F_TINY, LT("gui.gfx_aass"), COL2 + 136, y + 3, 72, 28, C_DIM); /* zweizeilig: Internal / resolution */
    }
    if (g_game == LGAME_LOC) { /* W588: Menue-Leuchten; grau -> Hinweis in der Begruendungszeile */
        gfx_label("gui.gfx_mglow", COL2, l.fx_y + 152, (dm & LGP_MASK_MGLOW) != 0);
        if (!paint_reason(20, COL2 + 18, l.fx_y + 184, COLW - 36, 16) && !mglow_free()) {
            L_text(F_TINY, LT("gui.mglow_only"), COL2 + 18, l.fx_y + 184, COLW - 36, 16, C_DIM,
                   DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    } else {
        paint_reason(20, COL2 + 18, l.fx_y + 148, COLW - 36, 16);
    }

    card(COL2, l.gp_y, COLW, 104, LT("gui.gpu_card")); /* W551 Grafikchip */
    label1(F_SMALL, LT("gui.gpu_label"), COL2 + 18, l.gp_y + 44, 100, 30, C_DIM);
    L_text(F_TINY, LT("gui.gpu_txt"), COL2 + 18, l.gp_y + 80, COLW - 36, 18, C_DIM, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
}

/* W195 PHOTO-MODE: Standard-Fotoordner (wie der Client: <Nutzerdaten>\Screenshots, legacy <Client>\out\Screenshots) */
void extras_default_dir(char *out, size_t cap)
{
    if (sb_userdata_path_peek(SB_UD_SCREENSHOTS, out, cap) == 1) {
        return;
    }
    _snprintf_s(out, cap, _TRUNCATE, "%s\\out\\Screenshots", g_client_disp[0] ? g_client_disp : (g_client_dir[0] ? g_client_dir : "."));
}

/* W195 R33: Fotoordner nutzbar? Leer = Standard (ok); sonst absolut (X:\\ bzw. \\\\server) und vorhanden
 * oder der uebergeordnete Ordner vorhanden (der Client legt die letzte Ebene an). */
int extras_dir_ok(const char *d)
{
    char p[600];
    size_t n;
    if (!d || !d[0]) {
        return 1;
    }
    if (!((((d[0] | 32) >= 'a' && (d[0] | 32) <= 'z') && d[1] == ':' && (d[2] == '\\' || d[2] == '/')) ||
          (d[0] == '\\' && d[1] == '\\'))) {
        return 0;
    }
    if (is_dir_u8(d)) {
        return 1;
    }
    strcpy_s(p, sizeof p, d);
    n = strlen(p);
    while (n > 0 && (p[n - 1] == '\\' || p[n - 1] == '/')) {
        p[--n] = 0;
    }
    while (n > 0 && p[n - 1] != '\\' && p[n - 1] != '/') {
        p[--n] = 0;
    }
    return n > 0 ? is_dir_u8(p) : 0;
}

/* W195: wirksamer Fotoordner (Feld oder Standard) */
void extras_dir(char *out, size_t cap)
{
    char cur[600];
    ui_gettext(ctl(ID_PH_DIR), cur, sizeof cur);
    trim_u8(cur);
    if (cur[0]) {
        strcpy_s(out, cap, cur);
    } else {
        extras_default_dir(out, cap);
    }
}

/* W871 GRAIN-GIF-OPTS: Satz zur Dateigroesse (Auswahl size_idx 0..4, secs 1..3); W886: gleiche Regel wie das Foto-Panel */
static void ggif_estimate(int size_idx, int secs, char *out, size_t cap)
{
    sb_ggif_estimate_text(size_idx, secs, LT("gui.gg_est"), LT("gui.gg_est_full"), LT("gui.gg_est_mem"), LT("gui.gg_dec")[0], out, cap);
}

static void paint_audio(void)
{
    /* W290: Ton und Spieltempo nebeneinander (W929: Karte "Fotos & Screenshots" jetzt auf der Seite Photos) */
    /* W303 AUDIO-VOLUME: Karte "Ton & Lautstaerke" (158 hoch): Schalter + Ausgabe, darunter 2x2 Regler */
    /* W629: ohne Karte Extras (50-Hz-Tempo ausgeblendet) ueber die volle Breite, die vier Regler in einer Reihe */
    card(CX0, CY0, PAL50_UI ? COLW : CW, 140 + EXY, LT("gui.audio_card"));
    /* W356: rechts neben "Ton an" der Schalter "Kopfhoerer" (statt des Hinweises zum Ausgabegeraet) */
    {
        int k;
        for (k = 0; k < 4; k++) { /* Gesamt | Musik / Effekte | Sprache/Funk */
            if (PAL50_UI) {
                label1(F_SMALL, LT(kVolKey[k]), CX0 + 18 + (k & 1) * 152, CY0 + 82 + (k >> 1) * 36, k & 1 ? 74 : 66, 30,
                       C_DIM);
            } else {
                label1(F_SMALL, LT(kVolKey[k]), AUD_VOL_X(k), AUD_VOL_Y, AUD_VOL_LW, 30, C_DIM);
            }
        }
    }
    if (PAL50_UI) {
        /* W234 PAL50: Karte "Extras - Spieltempo" (Schalter + kurze Erklaerung). W573: nur noch das Spieltempo -
         * Overlay-Stil steht auf Interface, der Abzeichen-Editor auf Tools; LoC zeigt den Grund. */
        card(COL2, CY0, COLW, 140 + EXY, LT("gui.pal50_card"));
        label(F_TINY, LT(g_game == LGAME_LOC ? "gui.loc_lock_tick" : "gui.pal50_txt"), COL2 + 18, CY0 + 84, COLW - 36,
              60, C_DIM); /* W402 */
    }
}

/* W929 LAUNCHER-PHOTOS-PAGE: eigene Seite Photos (beide Spiele; vorher die untere Karte auf Audio) */
static void paint_photos(void)
{
    /* W195 PHOTO-MODE / W290 QUICK-SHOT: Karte "Fotos & Screenshots" (eine Konfiguration fuer Fotomodus und
     * Schnell-Screenshot: Ordner, Ansicht, Groesse, Format, Bildformat der Aussenwelt; Replays & Video-Export) */
    card(CX0, PHY_TOP, CW, PHY_CARD_H, LT("gui.extras_card"));
    label1(F_TINY, LT("gui.extras_dir"), CX0 + 18, PHY_TOP + PHY_DIRL, CW - 36, 16, C_DIM);
    label1(F_SMALL, LT("gui.extras_view"), CX0 + 18, PHY_TOP + PHY_VIEW, 110, 30, C_DIM);
    label1(F_SMALL, LT("gui.extras_res"), CX0 + 372, PHY_TOP + PHY_VIEW, 66, 30, C_DIM);
    label1(F_SMALL, LT("gui.extras_fmt"), CX0 + 18, PHY_TOP + PHY_FMT, 110, 30, C_DIM);
    label1(F_SMALL, LT("gui.extras_asp"), CX0 + 250, PHY_TOP + PHY_FMT, 188, 30, C_DIM);
    /* W445: Cinematic-Reichweite eigene VT-Teile (Liste) mit kurzem Hinweis rechts daneben */
    label1(F_SMALL, LT("gui.extras_cself"), CX0 + 18, PHY_TOP + PHY_CS, 226, 30, C_DIM);
    label(F_TINY, LT("gui.extras_cself_txt"), PHY_HINT_X, PHY_TOP + PHY_CS - 2, PHY_HINT_W, PHY_HINT_H, C_DIM);
    { /* W871 GRAIN-GIF-OPTS: Korn-GIF - Groesse, Dauer, zu erwartende Dateigroesse */
        char t[400];
        int si = ctl(ID_GG_SIZE) ? ComboBox_GetCurSel(ctl(ID_GG_SIZE)) : 1, sc = ctl(ID_GG_SECS) ? ComboBox_GetCurSel(ctl(ID_GG_SECS)) : 0;
        label1(F_SMALL, LT("gui.gg_label"), CX0 + 18, PHY_TOP + PHY_GG, 108, 30, C_DIM);
        ggif_estimate(si, sc + 1, t, sizeof t);
        label(F_TINY, t, PHY_HINT_X, PHY_TOP + PHY_GG - 2, PHY_HINT_W, PHY_HINT_H, C_DIM);
    }
    label1(F_TINY, LT("gui.extras_rp"), CX0 + 18, PHY_TOP + PHY_RP, CW - 36, 16, C_DIM);
    {
        char d[600], t[900];
        extras_default_dir(d, sizeof d);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.extras_txt"), d);
        if (!paint_reason(33, CX0 + 18, PHY_TOP + PHY_TXT, CW - 36, PHY_TXTH)) { /* W195 R33: Ordner nicht nutzbar */
            label(F_TINY, t, CX0 + 18, PHY_TOP + PHY_TXT, CW - 36, PHY_TXTH, C_DIM);
        }
    }
}

static void paint_ctrl(void)
{
    card(CX0, CY0, COLW, 248, LT("gui.ctl_device"));
    label(F_SMALL, g_sbc_txt, CX0 + 18, CY0 + 80, COLW - 36, 34, C_TEXT);
    paint_reason(25, CX0 + 18, CY0 + 116, COLW - 36, 30);
    paint_reason(23, CX0 + 18, CY0 + 180, COLW - 36, 16);

    card(CX0, CY0 + 260, COLW, 120, LT("gui.ctl_profile"));

    card(CX0, CY0 + 392, COLW, 104, LT("gui.ctl_pad"));
    /* W217: Zustand und Detail untereinander (lagen uebereinander) */
    label(F_BODY, g_pad_txt, CX0 + 18, CY0 + 430, COLW - 36, 22, C_TEXT);
    label(F_SMALL, g_padlive_txt, CX0 + 18, CY0 + 454, COLW - 36, 36, C_DIM);

    card(COL2, CY0, COLW, 496, LT("gui.ctl_keymap"));
    L_fill(COL2 + 18, CY0 + 46, COLW - 36, 50, C_ACCENT, 46, 8);
    L_ring(COL2 + 18, CY0 + 46, COLW - 36, 50, C_ACCENT, 150, 8);
    label1(F_TINY, LT("gui.ctl_prim"), COL2 + 32, CY0 + 50, COLW - 60, 18,
           C_ACCENT_HI);
    label1(F_SEMI, LT("gui.ctl_prim_keys"), COL2 + 32, CY0 + 68, COLW - 60, 24,
           C_TEXT);
    label1(F_SMALL, LT("gui.ctl_mouse"), COL2 + 18, CY0 + 108, 56, 30, C_DIM);
    label1(F_SMALL, LT("gui.ctl_sens"), COL2 + COLW - 18 - 54 - 48, CY0 + 108,
           48, 30, C_DIM);
    if (!paint_reason(24, COL2 + 18, CY0 + 142, COLW - 36, 16) && g_game == LGAME_LOC) { /* W440: Hilfen nur Arcade */
        label1(F_TINY, LT("gui.loc_arcade_only"), COL2 + 18, CY0 + 142, COLW - 36, 16, C_DIM);
    }
    /* W271 STICK-RELATIVE: Stick-Zielen wie die Maus-Zeile */
    label1(F_SMALL, LT("gui.ctl_stick"), COL2 + 18, CY0 + 228, 56, 30, C_DIM); /* W424: 228 -> 262; W546: wieder 228 */
    label1(F_SMALL, LT("gui.ctl_sens"), COL2 + COLW - 18 - 54 - 48, CY0 + 228,
           48, 30, C_DIM);
}

/* Erweitert: Diagnose-Zeile (Bezeichnung klein, Wert darunter). */
static void diag_row(const char *lbl, const char *val, COLORREF c, int y)
{
    label1(F_TINY, lbl, COL2 + 18, y, COLW - 36, 14, C_DIM);
    label1(F_SMALL, val, COL2 + 18, y + 14, COLW - 36, 18, c); /* W250: Zeilen 32 statt 36 */
}


/* W172/P7: Datenort im Klartext (gleiche Quelle wie --userdata:
 * sb_userdata_mode + sb_userdata_path_peek). mode = Sprachschluessel. */
void adv_data_loc(char *path, size_t cap, const char **mode)
{
    char p[1024];
    sb_ud_mode_t m = sb_userdata_mode();
    *mode = m == SB_UD_PROFILE    ? "gui.ud_profile"
            : m == SB_UD_PORTABLE ? "gui.ud_portable"
                                  : "gui.ud_legacy";
    if (sb_userdata_path_peek(SB_UD_ROOT, p, sizeof p) == 1) {
        u8_from_acp(p, path, cap);
    } else {
        strcpy_s(path, cap, g_client_disp);
    }
}

/* W172/P7: Ordner der Spielstaende wie der Client (hcfg.c: "HDD" im
 * Profil-/Portabel-Modus = <Datenordner>\hdd, sonst relativ zum Client). */
void adv_hdd_path(char *out, size_t cap)
{
    /* W231 US-LAUNCHER: US-Spielstaende getrennt in <hdd>\us (gleiche
     * Title-ID 43430002); Anzeige, Oeffnen, Import/Export und Zuruecksetzen
     * gelten fuer die Fassung des eingestellten Spiels. */
    char base[1100];
    app_hdd_base(g_client_disp, g_cur.hdd_root, base, sizeof base);
    lcfg_hdd_for_edition(base, g_edition, out, cap);
}

/* W231 US-LAUNCHER: Import-Hinweis zur Fassung. Spielstaende von EU und US
 * tragen dieselbe Title-ID und lassen sich nicht unterscheiden; nur ein
 * Launcher-Exportname ("-us-") verraet die Herkunft. Rein, testbar. */
void saves_edition_hint(const char *src_u8, int edition, char *out, size_t cap)
{
    const char *b = src_u8 ? src_u8 + strlen(src_u8) : "";
    int us_name, eu_name;
    while (src_u8 && b > src_u8 && b[-1] != '\\' && b[-1] != '/') {
        b--;
    }
    us_name = _strnicmp(b, "Steelbound-saves-us-", 20) == 0;
    eu_name = !us_name && _strnicmp(b, "Steelbound-saves-", 17) == 0 &&
              b[17] >= '0' && b[17] <= '9';
    if ((us_name && edition != LCFG_ED_US) || (eu_name && edition == LCFG_ED_US)) {
        _snprintf_s(out, cap, _TRUNCATE, LT("gui.si_ed_mismatch"),
                    LT(us_name ? "gui.ed_us" : "gui.ed_eu"),
                    LT(edition == LCFG_ED_US ? "gui.ed_us" : "gui.ed_eu"));
    } else {
        _snprintf_s(out, cap, _TRUNCATE, LT("gui.si_ed_hint"),
                    LT(edition == LCFG_ED_US ? "gui.ed_us" : "gui.ed_eu"));
    }
}

/* W187 KIA-LOAD: laeuft ein Spiel-Client (sb_ldr.exe)? */
int g_app_active; /* W575: Launcher ist die aktive Anwendung (WM_ACTIVATEAPP im Hauptfenster; Menue-Abbruch bei Wechsel) */
/* W575 AV-070: "Spiel laeuft" ueber den benannten Mutex des Clients (sb_client_mutex.h) statt Prozessliste und
 * Pfadabfrage fremder Prozesse (W573: CreateToolhelp32Snapshot + OpenProcess + QueryFullProcessImageNameW).
 * own = Pfad der eigenen sb_ldr.exe: nur ein Client aus genau diesem Ordner zaehlt (wie W573; fremde Kopien, z. B.
 * Test-Clients aus anderen Arbeitskopien, nicht). "" bzw. NULL = Ordner unbekannt: jeder Client dieser Sitzung zaehlt
 * (Rueckfall-Mutex, wie bisher "jedes sb_ldr.exe"). Existiert der Mutex, ist aber nicht zu oeffnen (Zugriff
 * verweigert, z. B. Client als Administrator gestartet), zaehlt das konservativ als "laeuft". */
int client_running_exe(const wchar_t *own)
{
    wchar_t name[SBCM_NAME_CAP];
    if (own && own[0] && sbcm_name_exe(own, name, SBCM_NAME_CAP)) {
        return sbcm_exists_or_denied(name);
    }
    return sbcm_exists_or_denied(SBCM_ANY);
}

int client_running(void)
{
    wchar_t own[MAX_PATH * 2];
    char p[1200];
    if (g_save_test_busy >= 0) return g_save_test_busy;
    own[0] = 0;
    if (g_client_dir[0]) { /* dieselbe Programmdatei, die der Launcher startet (SB und LoC) */
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\sb_ldr.exe", g_client_dir);
        if (u8_to_w(p, own, (int)(sizeof own / sizeof own[0])) <= 0) {
            own[0] = 0;
        }
    }
    return client_running_exe(own);
}

/* W187 KIA-LOAD: Spielstaende (TDATA/UDATA unter hdd) mit Rueckfrage in
 * <hdd>\_backup\saves-<zeit>\ sichern und leer neu anlegen. Rueckgabe wie
 * sb_saves_reset (0 ok, 1 nichts zu tun, -1 Fehler), 2 = abgelehnt/gesperrt. */
int adv_saves_reset_at(const char *hdd_u8, int check_running)
{
    char q[2000], err[300], bk8[1200];
    wchar_t w[1100], bk[800];
    int rc;
    if (!is_dir_u8(hdd_u8)) {
        set_status_k(LT("gui.saves_reset_none"), 0);
        return 1;
    }
    if (check_running && client_running()) {
        set_status_k(LT("gui.saves_reset_running"), 2);
        return 2;
    }
    _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.saves_reset_q"), hdd_u8);
    if (!ui_confirm(q, LT("gui.saves_reset_title"))) {
        return 2;
    }
    u8_to_w(hdd_u8, w, 1100);
    rc = sb_saves_reset(w, bk, 800, err, sizeof err);
    if (rc == 0) {
        w_to_u8(bk, bk8, sizeof bk8);
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.saves_reset_done"), bk8);
        set_status_k(q, 1);
    } else if (rc == 1) {
        set_status_k(LT("gui.saves_reset_none"), 0);
    } else {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.saves_reset_fail"), err);
        set_status_k(q, 2);
    }
    return rc;
}


/* W199: native dialogs only; same effective HDD path and running-client gate as reset. */
void ui_to_settings(launcher_settings_t *s);
void adv_saves_transfer(int exporting)
{
    wchar_t file[1024] = L"", hdd[1100], title[160];
    char path[1024], msg[4096];
    const char *error = NULL;
    ls_counts counts;
    ls_plan *plan;
    int mode = 1, rc;
    OPENFILENAMEW ofn;
    SYSTEMTIME tm;
    if (client_running())
    {
        set_status_k(LT("gui.saves_reset_running"), 2);
        return;
    }
    ui_to_settings(&g_cur);
    adv_hdd_path(path, sizeof path);
    u8_to_w(path, hdd, 1100);
    u8_to_w(LT(exporting ? "gui.si_export" : "gui.si_import"), title, 160);
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFile = file;
    ofn.nMaxFile = 1024;
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST;
    if (exporting)
    {
        GetLocalTime(&tm);
        /* W231: US-Export traegt "-us-" im Namen (Daten selbst sind gleich) */
        _snwprintf_s(file, 1024, _TRUNCATE, L"Steelbound-saves-%s%04u%02u%02u-%02u%02u%02u.zip",
                     g_edition == LCFG_ED_US ? L"us-" : L"",
                     tm.wYear, tm.wMonth, tm.wDay, tm.wHour, tm.wMinute, tm.wSecond);
        ofn.lpstrFilter = L"ZIP\0*.zip\0\0";
        ofn.lpstrDefExt = L"zip";
        if (!GetSaveFileNameW(&ofn))
            return;
        if (client_running())
        {
            set_status_k(LT("gui.saves_reset_running"), 2);
            return;
        }
        rc = ls_export(hdd, file, &error);
        set_status_k(LT(rc == 1 ? "gui.si_exported" : error), rc == 1 ? 1 : 2);
        if (rc < 0) ui_msgbox(g_hwnd, LT(error), LT("gui.si_export"), MB_OK | MB_ICONERROR);
        return;
    }
    else
    {
        HMENU menu = CreatePopupMenu();
        RECT rect;
        wchar_t a[160], b[160];
        int choice;
        u8_to_w(LT("gui.si_folder"), a, 160);
        u8_to_w(LT("gui.si_file"), b, 160);
        AppendMenuW(menu, MF_STRING, 1, a);
        AppendMenuW(menu, MF_STRING, 2, b);
        GetWindowRect(ctl(ID_SAVES_IMPORT), &rect);
        choice = TrackPopupMenu(menu, TPM_RETURNCMD, rect.left, rect.bottom, 0, g_hwnd, NULL);
        DestroyMenu(menu);
        if (choice == 1)
        {
            BROWSEINFOW bi;
            LPITEMIDLIST pidl;
            memset(&bi, 0, sizeof bi);
            bi.hwndOwner = g_hwnd;
            bi.lpszTitle = title;
            bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
            pidl = SHBrowseForFolderW(&bi);
            if (!pidl)
                return;
            rc = SHGetPathFromIDListW(pidl, file);
            CoTaskMemFree(pidl);
            if (!rc)
                return;
        }
        else if (choice == 2)
        {
            ofn.lpstrFilter = L"ZIP / SAV\0*.zip;*.sav\0\0";
            ofn.Flags |= OFN_FILEMUSTEXIST;
            if (!GetOpenFileNameW(&ofn))
                return;
        }
        else
            return;
    }
    plan = ls_open(file, hdd, &counts, &error);
    if (!plan)
    {
        set_status_k(LT(error), 2);
        ui_msgbox(g_hwnd, LT(error), LT("gui.si_import"), MB_OK | MB_ICONERROR);
        return;
    }
    _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.si_preview"), counts.saves, counts.pilots,
                counts.replays, counts.conflicts);
    { /* W231: Fassung ist in den Daten nicht erkennbar -> Hinweis (+ Name) */
        char f8[1100], hint[600];
        w_to_u8(file, f8, sizeof f8);
        saves_edition_hint(f8, g_edition, hint, sizeof hint);
        strcat_s(msg, sizeof msg, "\n\n");
        strcat_s(msg, sizeof msg, hint);
    }
    if (counts.conflicts)
    {
        int answer;
        wchar_t names[2200];
        char names8[2200];
        ls_conflict_names(plan, names, 2200);
        w_to_u8(names, names8, sizeof names8);
        strcat_s(msg, sizeof msg, "\n\n");
        strcat_s(msg, sizeof msg, names8);
        strcat_s(msg, sizeof msg, "\n");
        strcat_s(msg, sizeof msg, LT("gui.si_conflict"));
        answer = ui_msgbox(g_hwnd, msg, LT("gui.si_import"), MB_YESNOCANCEL | MB_ICONQUESTION);
        mode = answer == IDYES ? 1 : answer == IDNO ? 2 : 0;
    }
    else
        mode = ui_confirm(msg, LT("gui.si_import")) ? 1 : 0;
    if (mode && client_running())
    {
        ls_close(plan);
        set_status_k(LT("gui.saves_reset_running"), 2);
        return;
    }
    rc = ls_import(plan, mode, &error);
    ls_close(plan);
    if (rc == 1)
    {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.si_done"), counts.saves, counts.pilots,
                    counts.replays);
        set_status_k(msg, 1);
        ui_msgbox(g_hwnd, msg, LT("gui.si_import"), MB_OK | MB_ICONINFORMATION);
    }
    else if (rc < 0) {
        set_status_k(LT(error), 2);
        ui_msgbox(g_hwnd, LT(error), LT("gui.si_import"), MB_OK | MB_ICONERROR);
    }
}

/* Erweitert, rechte Spalte oben: Feinabstimmung (VSync, FPS-Grenze) und
 * Launcher (Hintergrund, Update-Pruefung). Gilt fuer beide Spiele
 * (W293: auch im Bereich LoC sichtbar). */
void paint_adv_shared(void)
{
    /* W632 LAUNCHER-POLISH: Seite Display > Advanced (vorher rechte Spalte von Erweitert, Auswahl 152 breit schnitt
     * "Monitor sync (recommended)" ab), Karte ueber die ganze Breite, Auswahl DISP_FT_CW */
    card(CX0, CY0, CW, 148, LT("gui.adv_finetune")); /* W468: 124 -> 148 (Zeile Bildtakt) */
    label1(F_SMALL, LT("gui.adv_vsync"), CX0 + 18, CY0 + 40, DISP_FT_LBL_W, 30, C_DIM);
    label1(F_SMALL, LT("gui.adv_fpslimit"), CX0 + 18, CY0 + 74, DISP_FT_LBL_W, 30, C_DIM);
    label1(F_SMALL, LT("gui.adv_pacing"), CX0 + 18, CY0 + 108, DISP_FT_LBL_W, 30, C_DIM); /* W468 */
    /* W397: Karte "Launcher" (Hintergrund, Versionspruefung) liegt jetzt auf den Launcher-Einstellungen */
}

void paint_loc_adv(void); /* W293: Bereich LoC (Block "W276 LOCTAB") */

static void paint_adv(void)
{
    char t[1400];
    if (g_game == LGAME_LOC) { /* W293 LOC-LAYOUT: LoC-Karten links, gemeinsame rechts */
        paint_loc_adv();
        return;
    }
    /* Spieldateien (Ordner-Modus, Konzept 4.7) */
    card(CX0, CY0, COLW, 184, LT("gui.adv_files"));
    label1(F_TINY, LT("gui.adv_files_txt"), CX0 + 18, CY0 + 38, COLW - 36, 16, C_DIM);
    label1(F_TINY, LT("gui.adv_folder"), CX0 + 18, CY0 + 58, COLW - 36, 16, C_DIM);
    label1(F_TINY, LT("gui.adv_xbe"), CX0 + 18, CY0 + 108, COLW - 36, 16, C_DIM);
    if (!paint_reason(1, CX0 + 18, CY0 + 160, COLW - 36, 16)) {
        if (g_cur.media_root[0] && !g_data_ok) { /* Ordner gesetzt, aber ungueltig */
            label1(F_TINY, g_data_err, CX0 + 18, CY0 + 160, COLW - 36, 16, C_ERR);
        } else if (g_cur.media_root[0]) {
            label1(F_TINY, LT(g_rr[2].active ? "gui.adv_folder_ok" : "gui.adv_folder_ok2"),
                   CX0 + 18, CY0 + 160, COLW - 36, 16, C_OK);
        }
    }

    /* Spielstaende + Datenort */
    card(CX0, CY0 + 196, COLW, 146, LT("gui.adv_saves"));
    label1(F_SMALL, LT("gui.adv_hdd"), CX0 + 18, CY0 + 236, 84, 30, C_DIM);
    {
        char path[1024];
        const char *mk2;
        adv_data_loc(path, sizeof path, &mk2);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.adv_data_fmt"), LT(mk2));
        if (g_edition == LCFG_ED_US) { /* W231: eigener US-Saveordner sichtbar */
            strncpy_s(t, sizeof t, LT("gui.adv_hdd_us"), _TRUNCATE);
            adv_hdd_path(path, sizeof path);
        }
        label1(F_TINY, t, CX0 + 18, CY0 + 270, COLW - 36 - 118, 15, C_DIM);
        L_text(F_TINY, path, CX0 + 18, CY0 + 285, COLW - 36 - 118, 15, C_TEXT,
               DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_PATH_ELLIPSIS);
    }

    /* Gespeicherte Einstellungen (Glossar: "Saved setup") */
    card(CX0, CY0 + 354, COLW, 142, LT("gui.adv_setups"));
    if (!paint_reason(28, CX0 + 18, CY0 + 479, COLW - 36, 12)) {
        label1(F_TINY, g_prof_info, CX0 + 18, CY0 + 479, COLW - 36, 12, C_DIM);
    }

    /* W632: Feinabstimmung steht jetzt auf Display > Advanced; Diagnose und Spielablauf ruecken nach oben */

    /* W546 (#136): Spiel-Optionen unter der Diagnose (Diagnose-Karte 88 px kuerzer, aufgeklappt passt sie) */
    card(COL2, ADV_PLAY_Y, COLW, ADV_PLAY_H, LT("gui.adv_gameplay"));
    card(COL2, ADV_DIAG_Y, COLW, ADV_PLAY_Y - 12 - ADV_DIAG_Y, LT("gui.adv_diag"));
    /* W190 SAVE-LOCK: Schalter "Spielstaende schuetzen (Testhilfe)" oben in der
     * Karte (immer sichtbar), Erklaerung darunter (eingeklappt). */
    if (!g_diag_open) {
        label(F_TINY, LT("gui.save_lock_txt"), COL2 + 18, ADV_DIAG_Y + 72, COLW - 36, 30, C_DIM);
        label(F_TINY, LT("gui.adv_diag_txt"), COL2 + 18, ADV_DIAG_Y + 112,
              COLW - 36, 32, C_FAINT);
        return;
    }
    /* W250: Zeilen 32 px (Karte 32 px niedriger) */
    diag_row(LT("gui.path_client_dir"), g_client_disp, C_TEXT, ADV_DIAG_Y + ADV_DIAG_DY + 36);
    diag_row(LT("gui.path_exe"),
             g_has_ldr ? LT("gui.path_found") : LT("gui.path_missing"),
             g_has_ldr ? C_OK : C_ERR, ADV_DIAG_Y + ADV_DIAG_DY + 68);
    if (sb_userdata_mode() != SB_UD_LEGACY) { /* W150 USER-DATA */
        lcfg_user_cfg_path(g_client_dir, t, sizeof t);
    } else {
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s\\user.cfg", g_client_disp);
    }
    diag_row(LT("gui.path_usercfg"), t, C_TEXT, ADV_DIAG_Y + ADV_DIAG_DY + 100);
    diag_row(LT("gui.sum_settings"), g_profile_line, C_TEXT, ADV_DIAG_Y + ADV_DIAG_DY + 132);
    paint_reason(27, COL2 + 18, ADV_DIAG_Y + ADV_DIAG_DY + 192, COLW - 36, 12);
}

void paint_packs(void); /* W148: unten definiert (Packs-Engine) */
static void compose_body(void);
static void compose(void)
{
    LPERF_T0(t0); /* W641: Messzaehler (Test-Launcher) */
    g_in_compose = 1; /* W792: card() merkt sich die Kartenlage */
    compose_body();
    g_in_compose = 0;
    LPERF_ADD(compose_n, compose_t, t0);
}

static void compose_body(void)
{
    int W = SX(lay_tw()), H = SX(lay_th()), i; /* W281 */
    xmas_cards_reset(); /* W792: Karten dieses Bildes */
    if (!g_base.px || g_base.w != W || g_base.h != H) {
        base_build();
    }
    if (!cv_make(&g_bb, W, H) || !g_base.px) {
        return;
    }
    GdiFlush();
    memcpy(g_bb.px, g_base.px, (size_t)W * H * 4);
    g_bb_setup = g_page == P_PLAY ? play_setup_shown() : -1; /* W220 */
    switch (g_page) {
    case P_PLAY: if (g_game == LGAME_LOC) { paint_loc_play(); } else { paint_play(); } break; /* W276 */
    case P_DISPLAY: paint_display(); break;
    case P_GFX: paint_gfx(); break;
    case P_PACKS: paint_packs(); break; /* W572: beide Spiele */
    case P_MODS: if (g_mod_tab == 0) { paint_gbc(); } else { paint_mlib(); } break; /* W894: Browse / Library */
    case P_LMP: paint_lnet(); break; /* W392: LoC Netzwerk (W397 Multiplayer, W572 eigene Seite) */
    case P_CTRL: if (g_ctl_tab == 1) { rcam_paint(); } else { paint_ctrl(); } break; /* W882: Replay camera */
    case P_AUDIO: paint_audio(); break;
    case P_ADV: paint_adv(); break;
    case P_ALPHA: paint_alpha(); break; /* W272 */
    case P_IFACE: paint_iface(); break; /* W573: Overlay-Stil, Farbschema, Vorschau */
    case P_TOOLS: paint_tools(); break; /* W573: Werkzeug-Karten (nur LoC) */
    case P_MUSIC: paint_music(); break; /* W601: eigene Musik auf der BOOM BOX */
    case P_EXTRAS: paint_extras(); break; /* W666: Looks (nur SB) */
    case P_PHOTOS: paint_photos(); break; /* W929: Fotos & Screenshots, Replays & Video-Export */
    case P_LSET: paint_lset(); break; /* W397 */
    case P_NETI: paint_neti(); break; /* W470: steelnet > Info */
    case P_CWAR: paint_camp_war(); break; /* W827: steelnet > Campaign > Situation */
    case P_CPILOT: paint_camp_pilot(); break; /* W827: My pilot */
    case P_CTRADE: paint_camp_trade(); break; /* W850: Trade (Handel der eigenen Seite) */
    case P_CXFER: paint_camp_xfer(); break; /* W839: Transfer (Uebertrag, eigene Daten) */
    }
    hub_paint_nav(); /* W470: Bereichstitel ueber den Reitern (Optionen/steelnet) */
    hdr_paint_status(); /* W397: Kopf rechts (steelnet / neue Version) */
    nrq_paint(); /* W496: Dialog ueber allem (Seite abgedunkelt) */
    /* Eingabefelder: Rahmen (Fokus = Akzent) */
    for (i = 0; i < g_ui_n; i++) {
        uictl_t *u = &g_ui[i];
        if (u->parent != g_hwnd || !ui_visible_on(u, g_page)) {
            continue;
        }
        if (u->kind == K_EDIT || u->kind == K_MEMO) {
            int en = IsWindowEnabled(u->h);
            if (lay_b()) { /* W281: Rahmen = Element-Rechteck */
                RECT q;
                int t = SX(1) < 1 ? 1 : SX(1);
                ui_px_rect(u, &q);
                cv_fill(&g_bb, q.left, q.top, q.right - q.left, q.bottom - q.top, C_INPUT,
                        255, SX(6));
                cv_ring(&g_bb, q.left, q.top, q.right - q.left, q.bottom - q.top,
                        g_focus_id == u->id ? C_ACCENT : C_INPUT_BRD, en ? 255 : 120, SX(6), t);
            } else {
                L_fill(u->x, u->y, u->w, u->h_, C_INPUT, 255, 6);
                L_ring(u->x, u->y, u->w, u->h_,
                       g_focus_id == u->id ? C_ACCENT : C_INPUT_BRD,
                       en ? 255 : 120, 6);
            }
            if (mods_search_id(u->id) && g_has_icons) { /* W894 N2: Lupe links im Suchfeld */
                RECT q;
                wchar_t ic = 0xE721;
                ui_px_rect(u, &q);
                cv_textw(&g_bb, g_f[F_ICONSM], &ic, 1, q.left + SX(10), q.top, SX(16), q.bottom - q.top, C_DIM,
                         DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
        }
    }
    /* W171: Startsperre (Muster E) in der Fussleiste der Unterseiten:
     * Grund unter der Statuszeile, Statuszeile darueber. */
    {
        int lw = WIN_W - NAV_W - 28 - 330 - (g_undo_on ? 122 : 0);
        int blk = g_page != P_PLAY && g_game != LGAME_LOC && launch_blocked(); /* W276: SB-Sperre nicht im Bereich LoC */
        if (blk) {
            static const int kBlk[] = { 4, 3 };
            paint_reason(first_rule(kBlk, 2), NAV_W + 28, WIN_H - 22, lw, 16);
        } else if (g_page != P_PLAY && g_game == LGAME_LOC && !loc_launch_ok()) {
            char m[700]; /* LoC-Sperre (Disc/steelnet): Grund wie auf der Spielen-Seite */
            loc_gate_msg(m, sizeof m);
            L_text(F_TINY, m, NAV_W + 28, WIN_H - 22, lw, 16, C_WARN,
                   DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            blk = 1;
        }
    if (g_status[0]) {
        wchar_t *wt = u8_wdup(g_status);
        if (wt) {
            RECT r;
            int bw = SX(lw + lay_tw() - WIN_W), th; /* W281: b breiter */
            int area = blk ? SX(BOT_H) - SX(22) : SX(BOT_H);
            r.left = 0;
            r.top = 0;
            r.right = bw;
            r.bottom = 0;
            SelectObject(g_bb.dc, g_f[F_SMALL]);
            DrawTextW(g_bb.dc, wt, -1, &r,
                      DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            th = r.bottom - r.top;
            if (th > area - SX(8)) {
                th = area - SX(8);
            }
            cv_textw(&g_bb, g_f[F_SMALL], wt, -1, SX(lay_nav() + 28),
                     SX(lay_th() - BOT_H) + (area - th) / 2, bw, th,
                     g_status_kind == 2   ? C_ERR
                     : g_status_kind == 1 ? C_OK
                                          : C_DIM,
                     DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS);
            free(wt);
        }
    }
    }
}

/* W641 LAUNCHER-SPEED: Neuzeichnen sammeln. Ein Spiel- oder Seitenwechsel setzte das ganze Bild bis zu sechsmal
 * zusammen und zeichnete das Fenster mittendrin komplett (Regeln, Packs, Statuszeile, Seite). Zwischen
 * ui_batch_begin/ui_batch_end merken sich redraw_all/redraw_rect nur, was zu tun ist; am Ende einmal zusammensetzen
 * und zeichnen (redraw_all) bzw. zusammensetzen (redraw_rect: Flaechen sind schon ungueltig). Das Endbild ist dasselbe
 * (gleicher Endzustand, gleiche Zeichnung). Kommt waehrenddessen doch ein Zeichnen (z. B. eine Meldung mit eigener
 * Nachrichtenschleife), setzt ui_batch_paint vorher den aktuellen Stand zusammen - nie ein veraltetes Bild. */
static int g_bat, g_bat_full, g_bat_dirty, g_bat_composed, g_bat_inval;

void ui_batch_begin(void)
{
    g_bat++;
}

void ui_batch_end(void)
{
    if (g_bat <= 0 || --g_bat > 0) {
        return;
    }
    g_bat_inval = 0;
    if (g_bat_full) {
        g_bat_full = g_bat_dirty = 0;
        redraw_all();
    } else if (g_bat_dirty) {
        g_bat_dirty = 0;
        if (!g_bat_composed) {
            compose();
        }
    }
    g_bat_composed = 0;
}

int ui_batch_busy(void)
{
    return g_bat > 0;
}

void ui_batch_paint(void)
{
    if (g_bat > 0 && (g_bat_full || g_bat_dirty) && !g_bat_composed) {
        compose();
        g_bat_composed = 1;
    }
    g_bat_inval = 0; /* gezeichnet: ein spaeteres redraw_all muss wieder ungueltig machen */
}

void redraw_all(void)
{
    if (g_bat > 0) { /* W641: am Ende des Wechsels einmal zusammensetzen und zeichnen */
        g_bat_full = 1;
        g_bat_composed = 0;
        if (g_hwnd && !g_bat_inval) { /* ungueltig schon jetzt: zeichnet zwischendurch etwas (Dialog), stimmt das Bild */
            g_bat_inval = 1;
            RedrawWindow(g_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
        }
        return;
    }
    compose();
    if (g_hwnd) {
        RedrawWindow(g_hwnd, NULL, NULL,
                     RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
}

/* Nur Hintergrund neu (Text-Aenderung ohne Elemente darueber). */
void redraw_rect(int x, int y, int w, int h)
{
    RECT r;
    if (g_bat > 0) { /* W641: Flaeche jetzt ungueltig, zusammensetzen am Ende des Wechsels */
        g_bat_dirty = 1;
        g_bat_composed = 0;
    } else {
        compose();
    }
    lay_px(x, y, w, h, 1, 1, &r); /* W281 */
    if (g_hwnd) {
        InvalidateRect(g_hwnd, &r, FALSE);
    }
}

void set_status_k(const char *msg, int kind)
{
    strcpy_s(g_status, sizeof g_status, msg ? msg : "");
    g_status_kind = kind;
    if (g_undo_on) { /* W171: neue Meldung beendet das Rueckgaengig-Angebot */
        HWND u;
        g_undo_on = 0;
        u = ctl(ID_UNDO);
        if (u) {
            ShowWindow(u, SW_HIDE);
        }
    }
    redraw_rect(NAV_W, WIN_H - BOT_H, WIN_W - NAV_W, BOT_H);
}

/* W171 Muster C: Meldung zum automatischen Umschalten + "Rueckgaengig"
 * (Knopf in der Fussleiste, Strg+Z). before = Stand vor dem Umschalten. */
void set_status_undo(const char *msg, const launcher_settings_t *before)
{
    HWND u;
    set_status_k(msg, 0);
    g_undo_s = *before;
    g_undo_on = 1;
    u = ctl(ID_UNDO);
    if (u) {
        ShowWindow(u, SW_SHOWNA);
    }
    redraw_rect(NAV_W, WIN_H - BOT_H, WIN_W - NAV_W, BOT_H);
}

void set_status(const char *msg)
{
    set_status_k(msg, 0);
}

/* ------------------------------------------------------------------ */
/* Eigene Knoepfe zeichnen                                             */
/* ------------------------------------------------------------------ */
/* ------------------------------------------------------------------ */
/* W287 EXP-ICON: Experimentell-Symbol (Kolben, Akzentfarbe) und Warn-  */
/* Symbol (Dreieck, gelb). Ohne passende Symbolschrift: kurze Plakette  */
/* "EXP" bzw. "!" im Ring. Die Bedeutung haengt nie nur an der Farbe:   */
/* Form + Tooltip + zugaenglicher Name (Fenstertext).                   */
/* ------------------------------------------------------------------ */
static int xicon_glyph_ok(int warn)
{
    return warn ? g_has_icons : g_icon_fluent;
}

static void xicon_paint(canvas_t *c, int x, int y, int w, int h, int warn, int big)
{
    COLORREF col = warn ? C_WARN : C_ACCENT_HI;
    if (xicon_glyph_ok(warn)) {
        wchar_t ic = warn ? 0xE7BA : 0xF196;
        cv_textw(c, g_f[big ? F_ICON : F_ICONSM], &ic, 1, x, y, w, h, col,
                 DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return;
    }
    if (warn) {
        int d = (w < h ? w : h) - SX(4);
        cv_ring(c, x + (w - d) / 2, y + (h - d) / 2, d, d, col, 255, d / 2, SX(2) < 2 ? 2 : SX(2));
        cv_textw(c, g_f[F_SEMI], L"!", 1, x, y, w, h, col, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else {
        wchar_t t[16];
        int ph = SX(16) < h ? SX(16) : h;
        u8_to_w(LT("gui.exp_short"), t, 16);
        cv_fill(c, x, y + (h - ph) / 2, w, ph, col, 40, SX(3));
        cv_ring(c, x, y + (h - ph) / 2, w, ph, col, 150, SX(3), 1);
        cv_textw(c, g_f[F_TINY], t, -1, x, y, w, h, col, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
}

/* Gruppen, die auf einer Seite eingestellt werden (Warn-Symbol in der
 * Navigation). Effect Packs: Packs; Breitbild/Cockpit-Ansicht: Anzeige;
 * Rest (Licht, Nachbearbeitung, Effekte, Monitor, HD, Cockpit, HUD): Grafik.
 * W666: Wireframe/Vaporwave/PS2/Game Boy (Gruppe Effekte) stehen auf Extras; Grafik zeigt die Effekte-Gruppe dann nur,
 * wenn ein anderer Effekt-Schluessel abweicht. */
unsigned xwarn_page_mask(int page)
{
    unsigned wide = 1u << SB_OFG_WIDE, packs = 1u << SB_OFG_PACKS, fx = 1u << SB_OFG_FX;
    switch (page) {
    case P_DISPLAY: return g_orig_mask & wide;
    case P_GFX: return g_orig_mask & ~(wide | packs | ((g_orig_ext & 2) ? fx : 0u));
    case P_EXTRAS: return g_game == LGAME_LOC ? 0 : ((g_orig_ext & 1) ? (g_orig_mask & fx) : 0u);
    case P_PACKS: return g_game == LGAME_LOC ? 0 : (g_orig_mask & packs);
    default: return 0;
    }
}

/* Preset (LGP_*) experimentell? (Tabelle sb_origflag.h ueber lorig;
 * die Presets sind fest, darum einmal gerechnet) */
int xexp_preset(int p)
{
    static int done[2];
    static unsigned m[2][LGP_CUSTOM];
    int g = lcfg_gfx_loc(); /* W465: je Spiel (LoC: Enhanced-Werte sind kein Experimental) */
    if (!done[g]) {
        int i;
        for (i = 0; i < LGP_CUSTOM; i++) {
            m[g][i] = lorig_preset_mask(i);
        }
        done[g] = 1;
    }
    return p >= 0 && p < LGP_CUSTOM && m[g][p] != 0;
}

/* " (experimental)": steht im Fenstertext der experimentellen Presets
 * (zugaenglicher Name), gezeichnet wird statt dessen das Symbol. */
void xexp_sfx(char *out, size_t cap)
{
    _snprintf_s(out, cap, _TRUNCATE, " (%s)", LT("gui.exp_word"));
}

/* Sichtbare Laenge des Titels eines Preset-Optionsfelds (ohne Suffix). */
int xexp_title_len(int id, const wchar_t *txt, int n1)
{
    char s8[80];
    wchar_t sfx[80];
    int sl;
    if (id < ID_GP0 || id >= ID_GP0 + LGP_CUSTOM || !xexp_preset(id - ID_GP0)) {
        return n1;
    }
    xexp_sfx(s8, sizeof s8);
    u8_to_w(s8, sfx, 80);
    sl = (int)wcslen(sfx);
    if (sl > 0 && n1 >= sl && wcsncmp(txt + n1 - sl, sfx, sl) == 0) {
        return n1 - sl;
    }
    return n1;
}

/* W398 LAUNCHER-GAMESWITCH (Block vor hdr_paint_status) */
void gametab_paint(canvas_t *c, const uictl_t *u, int w, int h, const wchar_t *txt, int n, int focus);
int acc_danger_id(int id); /* W418: Konto loeschen (W502: Aufklapper-Textlinks entfielen, alles echte Knoepfe) */
void draw_item(const DRAWITEMSTRUCT *d)
{
    uictl_t *u = ui_by_hwnd(d->hwndItem);
    canvas_t c;
    int w = d->rcItem.right - d->rcItem.left, h = d->rcItem.bottom - d->rcItem.top;
    int pressed = (d->itemState & ODS_SELECTED) != 0;
    int focus = (d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT);
    int dis = (d->itemState & ODS_DISABLED) != 0;
    wchar_t txt[256];
    int n, cut_px = 0;
    if (d->CtlType == ODT_LISTBOX) { /* W172: Packs-Liste */
        if (u && u->id == ID_GB_LIST) { /* W650: Liste Community (GameBanana) */
            gbc_draw_row(d);
            return;
        }
        if (u && u->id == ID_ML_LIST) { /* W894: Mods > Library */
            mlib_draw_row(d);
            return;
        }
        packs_draw_row(d);
        return;
    }
    memset(&c, 0, sizeof c);
    if (u && u->cut > 0) { /* W665: Unterpunkt faehrt aus/ein - voll zeichnen, nur den unteren (sichtbaren) Teil zeigen */
        int hf = SX(u->y + u->h_) - SX(u->y);
        if (hf > h) {
            cut_px = hf - h;
            h = hf;
        }
    }
    if (!u || !cv_make(&c, w, h)) {
        return;
    }
    /* Hintergrund: aus dem fertigen Bild (Hauptfenster) oder einfarbig */
    GdiFlush();
    if (u->parent == g_hwnd && g_bb.px) {
        POINT p = { 0, 0 };
        int y;
        MapWindowPoints(d->hwndItem, g_hwnd, &p, 1);
        p.y -= cut_px;
        for (y = 0; y < h; y++) {
            int sy = p.y + y;
            if (sy < 0 || sy >= g_bb.h || p.x < 0 || p.x + w > g_bb.w) {
                cv_fill(&c, 0, y, w, 1, C_BASE, 255, 0);
                continue;
            }
            memcpy(c.px + (size_t)y * w, g_bb.px + (size_t)sy * g_bb.w + p.x,
                   (size_t)w * 4);
        }
    } else {
        cv_fill(&c, 0, 0, w, h, C_DIALOG, 255, 0);
    }
    n = GetWindowTextW(d->hwndItem, txt, 256);
    switch (u->kind) {
    case K_NAV: {
        int hp = hub_tab_page(u->id); /* W470: Reiter der Bereiche Optionen/steelnet (sonst -1) */
        int sel = hp >= 0 ? hp == g_page : u->id - ID_NAV0 == g_page;
        if (u->id == ID_NAVSUB_MATCH || u->id == ID_NAVSUB_ACC || u->id == ID_NAVSUB_NET || u->id == ID_NAVSUB_LOBBY ||
            (u->id >= ID_NAVSUB_GFX0 && u->id < ID_NAVSUB_GFX0 + GFX_NTAB) ||
            (u->id >= ID_NAVSUB_DISP0 && u->id < ID_NAVSUB_DISP0 + DISP_NTAB) ||
            (u->id >= ID_NAVSUB_MOD0 && u->id < ID_NAVSUB_MOD0 + MOD_NTAB) ||
            (u->id >= ID_NAVSUB_CTL0 && u->id < ID_NAVSUB_CTL0 + CTL_NTAB)) { /* W399: Unterpunkt von Multiplayer;
                                                                                * W627: von Graphics, W632: von Display,
                                                                                * W650: von Packs */
            int ms = mp_sub_cur(); /* W629 */
            int ssel = u->id >= ID_NAVSUB_CTL0 ? u->id - ID_NAVSUB_CTL0 == g_ctl_tab /* W882 */
                       : u->id >= ID_NAVSUB_MOD0 ? u->id - ID_NAVSUB_MOD0 == g_mod_tab
                       : u->id >= ID_NAVSUB_DISP0 ? u->id - ID_NAVSUB_DISP0 == g_disp_tab
                       : u->id >= ID_NAVSUB_GFX0 ? u->id - ID_NAVSUB_GFX0 == g_gfx_tab
                       : u->id == ID_NAVSUB_ACC ? ms == MPS_ACC : u->id == ID_NAVSUB_NET ? ms == MPS_NET
                       : u->id == ID_NAVSUB_LOBBY ? ms == MPS_LOBBY : ms == MPS_MATCH;
            int gx = SX(g_has_icons ? 25 : 12); /* Fuehrungslinie unter dem Symbol des Elternpunkts */
            int glow = motion_nav_glow(motion_nav_group(u->id)); /* W665: leuchtet beim Ausfahren kurz amber */
            cv_fill(&c, gx, 0, SX(1), h, RGB(255, 255, 255), 40, 0);
            if (glow > 0) {
                cv_fill(&c, gx - SX(1), 0, SX(3) < 3 ? 3 : SX(3), h, C_ACCENT, glow * 3 / 4, 0);
            }
            if (ssel) {
                cv_fill(&c, gx + SX(14), 0, w - gx - SX(14), h, RGB(255, 255, 255), 14, SX(5));
                cv_fill(&c, gx - SX(1), SX(7), SX(3), h - SX(14), C_ACCENT, 255, SX(1));
            } else if (u->hover) {
                cv_fill(&c, gx + SX(14), 0, w - gx - SX(14), h, RGB(255, 255, 255), 10, SX(5));
            }
            cv_textw(&c, g_f[F_SMALL], txt, n, gx + SX(24), 0, w - gx - SX(30), h,
                     ssel ? C_TEXT : C_DIM, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            break;
        }
        if (sel) {
            cv_fill(&c, 0, 0, w, h, RGB(255, 255, 255), 22, SX(6));
            cv_fill(&c, 0, SX(9), SX(3), h - SX(18), C_ACCENT, 255, SX(1));
        } else if (u->hover) {
            cv_fill(&c, 0, 0, w, h, RGB(255, 255, 255), 12, SX(6));
        }
        if (g_has_icons) {
            wchar_t ic = hp >= 0 ? hub_tab_icon(u->id) /* W470 */
                         : kPageIcon[u->id - ID_NAV0]; /* W392; W572: Multiplayer eigene Seite (Globus in kPageIcon) */
            cv_textw(&c, g_f[F_ICON], &ic, 1, SX(14), 0, SX(24), h,
                     sel ? C_ACCENT_HI : C_DIM,
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        { /* W287: zweite Zeile = zugaenglicher Hinweis (nicht gezeichnet), Warn-Symbol rechts */
            wchar_t *nl = wcschr(txt, L'\n');
            int warn = hp < 0 && xwarn_page_mask(u->id - ID_NAV0) != 0;
            if (nl) {
                n = (int)(nl - txt);
            }
            cv_textw(&c, sel ? g_f[F_SEMI] : g_f[F_BODY], txt, n,
                     SX(g_has_icons ? 46 : 18), 0, w - SX(g_has_icons ? 46 : 18) - (warn ? SX(40) : 0), h, /* W403 */
                     sel ? C_TEXT : C_DIM, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (warn) {
                xicon_paint(&c, w - SX(14) - SX(24), 0, SX(24), h, 1, 0); /* W403: Rand rechts 14 = Symbol links */
            }
            if (hp >= 0 && camp_tab_badge(hp)) { /* W839: Hinweis-Symbol (neuer Schein / Uebertrag offen) */
                int d = SX(8) < 6 ? 6 : SX(8);
                cv_fill(&c, w - SX(14) - d, (h - d) / 2, d, d, C_ACCENT, 255, d / 2);
            }
        }
        break;
    }
    case K_ICON: /* W287 */
        if (u->id >= ID_MONQ_PV0 && u->id < ID_MONQ_PV0 + MONQ_PV_N) { /* W626: Vorschau Monitorbild */
            monq_preview_set_sharp(ui_checked(ID_MONQ_SHARP)); /* W676 */
            monq_preview_paint(&c, w, h, u->id - ID_MONQ_PV0, monq_sel() == u->id - ID_MONQ_PV0, /* W683: Optionsfelder */
                               !IsWindowEnabled(ctl(ID_MONQ_R0 + u->id - ID_MONQ_PV0)));
            break;
        }
        if (u->id >= ID_GPV0 && u->id < ID_GPV0 + LGP_CUSTOM) { /* W627: Preset-Kachel (Vivid wirkt sofort) */
            int pi = u->id - ID_GPV0, sel = ui_checked(ID_GP0 + pi) ? 1 : 0;
            if (!sel && ui_checked(ID_GP0 + LGP_CUSTOM)) { /* Custom: Basis schmal markiert */
                lgp_mask_t lock = gfx_lock_now();
                sel = LGP_COL(lcfg_gfx_base(&g_gfx, lock)) == pi ? 2 : 0;
            }
            gfx_preview_paint(&c, w, h, pi, sel, !IsWindowEnabled(ctl(ID_GP0 + pi)), ui_checked(ID_GFX_VIVID));
            break;
        }
        if (u->id >= ID_EXT_PV0 && u->id < ID_EXT_PV0 + EXT_PV_N) { /* W666: Vorschau Look (W681: Testszene) */
            ext_preview_paint(&c, w, h, u->id - ID_EXT_PV0, ext_look_sel() == u->id - ID_EXT_PV0);
            break;
        }
        xicon_paint(&c, 0, 0, w, h, u->id == ID_XWARN_SB || u->id == ID_XWARN_LOC, 1);
        break;
    case K_TBMIN:
    case K_TBCLOSE: {
        if (u->hover) {
            cv_fill(&c, 0, 0, w, h,
                    u->kind == K_TBCLOSE ? RGB(196, 43, 28) : RGB(255, 255, 255),
                    u->kind == K_TBCLOSE ? 255 : 26, 0);
        }
        if (g_has_icons) {
            wchar_t ic = u->kind == K_TBCLOSE ? 0xE8BB : 0xE921;
            cv_textw(&c, g_f[F_ICONSM], &ic, 1, 0, 0, w, h, C_TEXT,
                     DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            cv_textw(&c, g_f[F_BODY], u->kind == K_TBCLOSE ? L"x" : L"_", 1,
                     0, 0, w, h, C_TEXT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        break;
    }
    case K_TOGGLE: {
        int tw = SX(38), th = SX(20), ty = (h - th) / 2;
        COLORREF track = u->checked ? C_ACCENT : RGB(70, 77, 90);
        if (u->hover && !dis) {
            track = u->checked ? C_ACCENT_HI : RGB(84, 92, 106);
        }
        cv_fill(&c, 0, ty, tw, th, track, dis ? 110 : 255, th / 2);
        {
            int kd = th - SX(6);
            int kx = u->checked ? tw - SX(3) - kd : SX(3);
            cv_fill(&c, kx, ty + SX(3), kd, kd,
                    u->checked ? C_ON_ACCENT : RGB(230, 233, 238),
                    dis ? 140 : 255, kd / 2);
        }
        if (focus) {
            cv_ring(&c, 0, ty - SX(2), tw + SX(4), th + SX(4), C_ACCENT_HI,
                    200, th / 2 + SX(2), 1);
        }
        cv_textw(&c, g_f[F_BODY], txt, n, tw + SX(12), 0, w - tw - SX(12), h,
                 dis ? C_FAINT : C_TEXT,
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        break;
    }
    case K_RADIO: { /* W173: Kreis + Titel, darunter Hilfe (gedimmt) */
        int d0 = SX(18), rx = SX(2), ry = SX(3), tx = d0 + SX(14), n1 = n, nt, xi = 0;
        wchar_t *nl = wcschr(txt, L'\n');
        COLORREF ring = u->checked ? C_ACCENT : RGB(120, 128, 140);
        if (nl) {
            n1 = (int)(nl - txt);
        }
        if (u->hover && !dis) {
            ring = u->checked ? C_ACCENT_HI : C_DIM;
        }
        cv_ring(&c, rx, ry, d0, d0, ring, dis ? 110 : 255, d0 / 2, SX(2) < 2 ? 2 : SX(2));
        if (u->checked) {
            int di = d0 - SX(10);
            cv_fill(&c, rx + SX(5), ry + SX(5), di, di, C_ACCENT, dis ? 140 : 255, di / 2);
        }
        if (focus) {
            cv_ring(&c, 0, ry - SX(2), d0 + SX(4), d0 + SX(4), C_ACCENT_HI, 200,
                    d0 / 2 + SX(2), 1);
        }
        nt = xexp_title_len(u->id, txt, n1);
        if (u->id >= ID_GP0 && u->id < ID_GP0 + LGP_CUSTOM && xexp_preset(u->id - ID_GP0)) {
            /* W287: "(experimental)" bleibt im Fenstertext (zugaenglicher Name),
             * gezeichnet wird statt dessen das Symbol hinter dem Namen */
            SIZE sz;
            SelectObject(c.dc, g_f[u->checked ? F_SEMI : F_BODY]);
            GetTextExtentPoint32W(c.dc, txt, nt, &sz);
            xi = sz.cx;
            if (xi > w - tx - SX(36)) {
                xi = w - tx - SX(36);
            }
        }
        cv_textw(&c, g_f[u->checked ? F_SEMI : F_BODY], txt, nt, tx, 0, xi ? xi + SX(2) : w - tx, SX(24),
                 dis ? C_FAINT : C_TEXT,
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (xi) {
            xicon_paint(&c, tx + xi + SX(6), 0, xicon_glyph_ok(0) ? SX(22) : SX(30), SX(24), 0, 1);
        }
        if (nl) {
            cv_textw(&c, g_f[F_TINY], nl + 1, n - n1 - 1, tx, SX(21), w - tx, h - SX(21),
                     C_DIM, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
        }
        break;
    }
    default: { /* K_BTN, K_ACCENT, K_BIG, K_SEG (W172: gewaehlt = Akzent) */
        int acc;
        COLORREF bg, fg;
        int rad;
        if (gametab_id(u->id)) { /* W398: Wortmarken-Tab statt Knopf (kein Hintergrund) */
            gametab_paint(&c, u, w, h, txt, n, focus);
            break;
        }
        if (mods_seg_id(u->id) >= 0) { /* W894 N2: ruhige Segment-Leiste der Arten (Mods > Browse/Library) */
            mods_paint_seg(&c, u, w, h, txt, n);
            if (focus) cv_ring(&c, 0, 0, w, h, C_ACCENT, 255, SX(6), SX(2) < 2 ? 2 : SX(2));
            break;
        }
        if (u->id == ID_GB_CLEAR || u->id == ID_ML_CLEAR) { /* W894 N2: "x" im Suchfeld (flach, Grund des Felds) */
            wchar_t ic = g_has_icons ? 0xE711 : L'x';
            cv_fill(&c, 0, 0, w, h, C_INPUT, 255, 0);
            if (u->hover || focus) cv_fill(&c, SX(2), SX(2), w - SX(4), h - SX(4), RGB(255, 255, 255), 20, SX(4));
            cv_textw(&c, g_has_icons ? g_f[F_ICONSM] : g_f[F_SMALL], &ic, 1, 0, 0, w, h, u->hover ? C_TEXT : C_DIM,
                     DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            break;
        }
        acc = u->kind == K_ACCENT || u->kind == K_BIG || (u->kind == K_SEG && u->checked);
        bg = acc ? C_ACCENT : C_BTN;
        fg = acc ? C_ON_ACCENT : C_TEXT;
        if (acc_danger_id(u->id) && !dis) { /* W418: Konto loeschen rot (selten, ganz unten) */
            fg = C_DANGER;
        }
        rad = SX(u->kind == K_BIG ? 10 : 6);
        if (!dis && u->hover) {
            bg = acc ? C_ACCENT_HI : C_BTN_HI;
        }
        if (!dis && pressed) {
            bg = acc ? C_ACCENT_LO : RGB(36, 40, 49);
        }
        if (dis) {
            bg = RGB(40, 44, 52);
            fg = C_FAINT;
        }
        cv_fill(&c, 0, 0, w, h, bg, u->parent == g_hwnd ? 240 : 255, rad);
        if (!acc) {
            if (acc_danger_id(u->id) && !dis) {
                cv_ring(&c, 0, 0, w, h, C_DANGER, 110, rad, 1); /* W418 */
            } else {
                cv_ring(&c, 0, 0, w, h, RGB(255, 255, 255), 22, rad, 1);
            }
        }
        if (focus) {
            cv_ring(&c, 0, 0, w, h, acc ? RGB(255, 236, 200) : C_ACCENT, 255,
                    rad, SX(2) < 2 ? 2 : SX(2));
        }
        if (u->kind == K_BIG) {
            SetTextCharacterExtra(c.dc, SX(2));
        }
        if (u->id == ID_GB_REFRESH && g_has_icons) { /* W894 N2: Refresh als Symbol (Fenstertext = Name) */
            wchar_t ic = 0xE72C;
            cv_textw(&c, g_f[F_ICONSM], &ic, 1, 0, 0, w, h, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            break;
        }
        if (u->id == ID_LSET_OPEN) { /* W397: Zahnrad (Fenstertext = zugaenglicher Name) */
            wchar_t ic = g_has_icons ? 0xE713 : L'*';
            cv_textw(&c, g_has_icons ? g_f[F_ICON] : g_f[F_SEMI], &ic, 1, 0, 0, w, h, fg,
                     DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            break;
        }
        if (u->id == ID_START_MENU || u->id == ID_LOC_START_MENU) { /* W171: Pfeil "v" (Launch-Menue); W555c: LoC-Start */
            wchar_t ic = g_has_icons ? 0xE70D : L'v';
            cv_textw(&c, g_has_icons ? g_f[u->kind == K_BIG ? F_ICON : F_ICONSM] : g_f[F_SEMI], &ic, 1, 0,
                     0, w, h, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SetTextCharacterExtra(c.dc, 0);
            break;
        }
        if (u->id == ID_LOC_START) { /* W555c: DT_CENTER misst ohne Zeichenabstand (SetTextCharacterExtra) und
                                      * rueckt den Text nach rechts - im schmaleren Split-Knopf selbst mittig setzen */
            SIZE ts;
            SelectObject(c.dc, g_f[F_BIG]);
            if (GetTextExtentPoint32W(c.dc, txt, n, &ts) && ts.cx > 0) {
                int tx = (w - ts.cx + SX(2)) / 2; /* Abstand nach dem letzten Zeichen nicht mitzaehlen */
                cv_textw(&c, g_f[F_BIG], txt, n, tx < 0 ? 0 : tx, 0, w - (tx < 0 ? 0 : tx), h, fg,
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                SetTextCharacterExtra(c.dc, 0);
                break;
            }
        }
        cv_textw(&c, u->kind == K_BIG ? g_f[F_BIG] : g_f[F_SEMI], txt, n, 0,
                 0, w, h, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SetTextCharacterExtra(c.dc, 0);
        break;
    }
    }
    GdiFlush();
    BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, w, h - cut_px, c.dc, 0, cut_px, SRCCOPY);
    cv_free(&c);
}

/* Farben der System-Elemente (Edits, Listen, Combos); Pinsel einmal angelegt, leben bis zum Prozessende */
static HBRUSH s_br_input, s_br_dialog;

/* Hintergrund der eigenen Dialoge (WM_ERASEBKGND/WM_PAINT der Dialogfenster, statische Texte) */
HBRUSH dialog_brush(void)
{
    if (!s_br_dialog) s_br_dialog = CreateSolidBrush(C_DIALOG);
    return s_br_dialog;
}

LRESULT ctlcolor(HDC dc, HWND child)
{
    uictl_t *u = ui_by_hwnd(child);
    if (!s_br_input) s_br_input = CreateSolidBrush(C_INPUT);
    if (u && u->kind == K_STATIC) {
        SetTextColor(dc, C_TEXT);
        SetBkColor(dc, C_DIALOG);
        return (LRESULT)dialog_brush();
    }
    SetTextColor(dc, (u && !IsWindowEnabled(child)) ? C_FAINT : C_TEXT);
    SetBkColor(dc, C_INPUT);
    return (LRESULT)s_br_input;
}

/* ------------------------------------------------------------------ */
/* W565 LAUNCH-MENU: Pfeilmenue im Steelbound-Look                     */
/* ------------------------------------------------------------------ */
/* Nutzer 28.11.: statt des weissen Systemmenues (TrackPopupMenu) ein eigenes Menue wie die Karten: dunkle Flaeche,
 * Rand und abgerundete Ecken, Launcher-Schrift, Akzentfarbe beim Hover/Fokus, Trennlinie, optionale Zweitzeile,
 * ausgegraute Eintraege gedaempft (fokussierbar; Auswahl liefert -id, damit der Aufrufer den Sperrgrund zeigt).
 * Groessen in 96-dpi-Einheiten ueber SX (DPI-fest). Das echte Menue ist ein Popup ohne Aktivierung (WS_EX_NOACTIVATE,
 * oeffnet nur auf Nutzerklick), Tastatur ueber die eigene Nachrichtenschleife (Pfeile, Pos1/Ende, Enter/Leertaste,
 * Esc/Alt/F10/Tab), Maus per Capture; es schliesst bei Klick daneben, Capture-Verlust und Fokusverlust der Anwendung.
 * Shots zeichnen dasselbe Bild ueber das Seitenbild (lmenu_paint mit Schatten). */
#define LM_PAD 6
#define LM_ROW 34
#define LM_ROW2 50
#define LM_SEP 11
#define LM_TX 14
#define LM_MINW 230
#define LM_RAD 8

int g_lmenu_shown, g_lmenu_refused;
RECT g_lmenu_last;

static int lm_text_w(HDC dc, int font, const char *u8)
{
    wchar_t *w;
    SIZE sz = { 0, 0 };
    if (!u8 || !*u8 || (w = u8_wdup(u8)) == NULL) {
        return 0;
    }
    SelectObject(dc, g_f[font]);
    GetTextExtentPoint32W(dc, w, (int)wcslen(w), &sz);
    free(w);
    return sz.cx;
}

static int lm_row_h(const lmenu_item_t *e)
{
    return e->id == 0 ? SX(LM_SEP) : SX((e->sub && *e->sub) ? LM_ROW2 : LM_ROW);
}

/* Groesse des Menues (Pixel) und Oberkanten der Zeilen ys[0..n] (ys[n] = Ende der letzten Zeile). */
void lmenu_layout(const lmenu_item_t *it, int n, int *w, int *h, int *ys)
{
    HDC dc = CreateCompatibleDC(NULL);
    HGDIOBJ of = dc ? SelectObject(dc, g_f[F_BODY]) : NULL;
    int i, y = SX(LM_PAD), tw = 0;
    if (n > LMENU_MAX) {
        n = LMENU_MAX;
    }
    for (i = 0; i < n; i++) {
        if (ys) {
            ys[i] = y;
        }
        y += lm_row_h(&it[i]);
        if (dc && it[i].id) {
            int a = lm_text_w(dc, F_BODY, it[i].text), b = lm_text_w(dc, F_SMALL, it[i].sub);
            if (a > tw) {
                tw = a;
            }
            if (b > tw) {
                tw = b;
            }
        }
    }
    if (ys) {
        ys[n] = y;
    }
    if (dc) {
        SelectObject(dc, of);
        DeleteDC(dc);
    }
    tw += 2 * SX(LM_PAD) + 2 * SX(LM_TX) + SX(8);
    if (tw < SX(LM_MINW)) {
        tw = SX(LM_MINW);
    }
    if (w) {
        *w = tw;
    }
    if (h) {
        *h = y + SX(LM_PAD);
    }
}

void lmenu_paint(canvas_t *c, const lmenu_item_t *it, int n, int x, int y, int hot, int shadow)
{
    int ys[LMENU_MAX + 1], w, h, i, t = SX(1) < 1 ? 1 : SX(1);
    const UINT fmt = DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS;
    if (n > LMENU_MAX) {
        n = LMENU_MAX;
    }
    lmenu_layout(it, n, &w, &h, ys);
    if (shadow) { /* nur Shots: das echte Popup bekommt den Schatten vom System (CS_DROPSHADOW) */
        cv_fill(c, x - SX(3), y + SX(1), w + SX(6), h + SX(8), RGB(0, 0, 0), 40, SX(LM_RAD + 4));
        cv_fill(c, x - SX(1), y + SX(1), w + SX(2), h + SX(4), RGB(0, 0, 0), 70, SX(LM_RAD + 1));
    }
    cv_fill(c, x, y, w, h, C_DIALOG, 255, SX(LM_RAD));
    cv_ring(c, x, y, w, h, C_INPUT_BRD, 255, SX(LM_RAD), t);
    for (i = 0; i < n; i++) {
        const lmenu_item_t *e = &it[i];
        int ry = y + ys[i], rh = ys[i + 1] - ys[i], rx = x + SX(LM_PAD), rw = w - 2 * SX(LM_PAD);
        int tx = rx + SX(LM_TX), tw = rw - 2 * SX(LM_TX);
        COLORREF ct, cs;
        if (e->id == 0) { /* Trennlinie */
            cv_fill(c, rx + SX(6), ry + rh / 2, rw - SX(12), t, RGB(255, 255, 255), 30, 0);
            continue;
        }
        if (i == hot) {
            cv_fill(c, rx, ry, rw, rh, e->gray ? C_BTN : C_ACCENT, 255, SX(6));
        }
        if (e->gray) {
            ct = C_FAINT;
            cs = i == hot ? C_FAINT : RGB(92, 99, 110);
        } else if (i == hot) {
            ct = C_ON_ACCENT;
            cs = RGB(76, 50, 18);
        } else {
            ct = C_TEXT;
            cs = C_DIM;
        }
        if (e->sub && *e->sub) {
            cv_text(c, g_f[F_BODY], e->text, tx, ry + SX(7), tw, SX(20), ct, fmt);
            cv_text(c, g_f[F_SMALL], e->sub, tx, ry + SX(27), tw, SX(17), cs, fmt);
        } else {
            cv_text(c, g_f[F_BODY], e->text, tx, ry, tw, rh, ct, fmt);
        }
    }
}

/* Naechster fokussierbarer Eintrag (Trennlinien uebersprungen, grau zaehlt), im Kreis; hot < 0: erster/letzter. */
int lmenu_step(const lmenu_item_t *it, int n, int hot, int dir)
{
    int i, k = hot;
    if (n > LMENU_MAX) {
        n = LMENU_MAX;
    }
    for (i = 0; i < n; i++) {
        if (k < 0 || k >= n) {
            k = dir > 0 ? 0 : n - 1;
        } else {
            k = (k + (dir > 0 ? 1 : n - 1)) % n;
        }
        if (it[k].id) {
            return k;
        }
    }
    return -1;
}

/* Eintrag unter dem Punkt (Menue-Koordinaten in Pixeln), -1 = keiner/Trennlinie/Rand. */
int lmenu_hit(const lmenu_item_t *it, int n, int px, int py)
{
    int ys[LMENU_MAX + 1], w, h, i;
    if (n > LMENU_MAX) {
        n = LMENU_MAX;
    }
    lmenu_layout(it, n, &w, &h, ys);
    if (px < SX(LM_PAD) || px >= w - SX(LM_PAD)) {
        return -1;
    }
    for (i = 0; i < n; i++) {
        if (py >= ys[i] && py < ys[i + 1]) {
            return it[i].id ? i : -1;
        }
    }
    return -1;
}

/* Lage am Pfeil: rechtsbuendig, unter (below) bzw. ueber dem Pfeil mit kleinem Abstand. */
void lmenu_place(const RECT *a, int below, int w, int h, RECT *o)
{
    int x = a->right - w, y = below ? a->bottom + SX(4) : a->top - SX(4) - h;
    SetRect(o, x, y, x + w, y + h);
}

static void lm_clamp(const RECT *a, int below, RECT *r)
{
    HMONITOR mo = MonitorFromRect(a, MONITOR_DEFAULTTONULL);
    MONITORINFO mi;
    int w = r->right - r->left, h = r->bottom - r->top;
    if (!mo) {
        return; /* Pfeil auf keinem Bildschirm (Selbsttest ausserhalb): nicht hereinziehen */
    }
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(mo, &mi)) {
        return;
    }
    if (!below && r->top < mi.rcWork.top) {
        r->top = a->bottom + SX(4); /* oben kein Platz: nach unten klappen */
    } else if (below && r->top + h > mi.rcWork.bottom) {
        r->top = a->top - SX(4) - h;
    }
    if (r->left < mi.rcWork.left) {
        r->left = mi.rcWork.left;
    }
    if (r->left + w > mi.rcWork.right) {
        r->left = mi.rcWork.right - w;
    }
    r->right = r->left + w;
    r->bottom = r->top + h;
}

typedef struct {
    const lmenu_item_t *it;
    int n, w, h, hot, done, res, fg;
    LPARAM last_mv;
    HWND hw;
    canvas_t cv;
} lm_run_t;
static lm_run_t *g_lm;

static void lm_set_hot(lm_run_t *s, int i)
{
    if (i != s->hot) {
        s->hot = i;
        InvalidateRect(s->hw, NULL, FALSE);
    }
}

static void lm_pick(lm_run_t *s, int i)
{
    if (i < 0 || i >= s->n || !s->it[i].id) {
        return;
    }
    s->res = s->it[i].gray ? -s->it[i].id : s->it[i].id;
    s->done = 1;
}

static void lm_cancel(lm_run_t *s)
{
    s->res = 0;
    s->done = 1;
}

static LRESULT CALLBACK lm_proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    lm_run_t *s = g_lm;
    if (s && s->hw == h) {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp), in = x >= 0 && y >= 0 && x < s->w && y < s->h;
        switch (m) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            if (cv_make(&s->cv, s->w, s->h)) {
                cv_fill(&s->cv, 0, 0, s->w, s->h, C_BASE, 255, 0);
                lmenu_paint(&s->cv, s->it, s->n, 0, 0, s->hot, 0);
                BitBlt(dc, 0, 0, s->w, s->h, s->cv.dc, 0, 0, SRCCOPY);
            }
            EndPaint(h, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (lp != s->last_mv) { /* nur echte Bewegung (Tastaturfokus bleibt sonst stehen) */
                s->last_mv = lp;
                lm_set_hot(s, in ? lmenu_hit(s->it, s->n, x, y) : -1);
            }
            return 0;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
            if (!in) {
                lm_cancel(s); /* Klick daneben */
            }
            return 0;
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
            if (in) {
                lm_pick(s, lmenu_hit(s->it, s->n, x, y));
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (!s->done && (HWND)lp != h) {
                lm_cancel(s); /* z. B. Alt+Tab / anderes Fenster */
            }
            return 0;
        case WM_TIMER:
            if ((s->fg && !g_app_active) || IsIconic(g_hwnd)) { /* W575: WM_ACTIVATEAPP statt GetForegroundWindow */
                lm_cancel(s); /* Fokusverlust der Anwendung */
            }
            return 0;
        default:
            break;
        }
    }
    return DefWindowProcW(h, m, wp, lp);
}

/* Zeigt das Menue am Pfeil und wartet auf die Wahl: id, -id (grauer Eintrag gewaehlt) bzw. 0 (abgebrochen). Im
 * Selbsttest/Shot nur, wenn das Menue komplett ausserhalb des Bildschirms laege (sonst 0, g_lmenu_refused). */
int lmenu_track(const lmenu_item_t *it, int n, HWND anchor, int below)
{
    static int reg;
    lm_run_t s;
    RECT a, r;
    POINT pt;
    MSG msg;
    if (g_lm || n <= 0 || !anchor || !g_hwnd) {
        return 0;
    }
    if (n > LMENU_MAX) {
        n = LMENU_MAX;
    }
    if (!reg) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = lm_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
        wc.lpszClassName = L"SbLaunchMenu";
        reg = RegisterClassW(&wc) != 0;
        if (!reg) {
            return 0;
        }
    }
    memset(&s, 0, sizeof s);
    s.it = it;
    s.n = n;
    s.hot = -1;
    s.last_mv = -1;
    lmenu_layout(it, n, &s.w, &s.h, NULL);
    GetWindowRect(anchor, &a);
    lmenu_place(&a, below, s.w, s.h, &r);
    lm_clamp(&a, below, &r);
    if (gui_offscreen()) {
        RECT v, x;
        v.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
        v.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
        v.right = v.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        v.bottom = v.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (IntersectRect(&x, &r, &v)) {
            g_lmenu_refused++; /* Tests zeigen nie etwas auf dem Bildschirm */
            return 0;
        }
    }
    { /* W575 AV-070: Position der ausloesenden Nachricht (Klick bzw. Taste) statt GetCursorPos, wie W535 */
        DWORD mp = GetMessagePos();
        pt.x = GET_X_LPARAM(mp);
        pt.y = GET_Y_LPARAM(mp);
    }
    if (!PtInRect(&a, pt)) {
        s.hot = lmenu_step(it, n, -1, 1); /* per Tastatur geoeffnet: erster Eintrag fokussiert */
    }
    s.fg = g_app_active; /* W575: Anwendung aktiv (WM_ACTIVATEAPP) statt GetForegroundWindow */
    g_lm = &s;
    s.hw = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"SbLaunchMenu", L"", WS_POPUP, r.left, r.top, s.w,
                           s.h, g_hwnd, NULL, GetModuleHandleW(NULL), NULL);
    if (!s.hw) {
        g_lm = NULL;
        return 0;
    }
    {
        DWORD pref = 2;            /* DWMWCP_ROUND (Windows 11; sonst ohne Wirkung) */
        COLORREF none = 0xFFFFFFFEu; /* DWMWA_COLOR_NONE: eigener Rand statt Systemrand */
        DwmSetWindowAttribute(s.hw, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &pref, sizeof pref);
        DwmSetWindowAttribute(s.hw, 34 /* DWMWA_BORDER_COLOR */, &none, sizeof none);
    }
    g_lmenu_last = r;
    g_lmenu_shown++;
    ShowWindow(s.hw, SW_SHOWNOACTIVATE);
    UpdateWindow(s.hw);
    SetCapture(s.hw);
    SetTimer(s.hw, 1, 100, NULL);
    while (!s.done) {
        BOOL gm = GetMessageW(&msg, NULL, 0, 0);
        if (gm == 0) {
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (gm < 0) {
            break;
        }
        if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
            switch (msg.wParam) {
            case VK_DOWN:
                lm_set_hot(&s, lmenu_step(it, n, s.hot, 1));
                break;
            case VK_UP:
                lm_set_hot(&s, lmenu_step(it, n, s.hot, -1));
                break;
            case VK_HOME:
                lm_set_hot(&s, lmenu_step(it, n, -1, 1));
                break;
            case VK_END:
                lm_set_hot(&s, lmenu_step(it, n, -1, -1));
                break;
            case VK_RETURN:
            case VK_SPACE:
                lm_pick(&s, s.hot);
                break;
            case VK_ESCAPE:
            case VK_MENU:
            case VK_F10:
            case VK_TAB:
                lm_cancel(&s);
                break;
            default:
                break;
            }
            continue;
        }
        if (msg.message >= WM_KEYFIRST && msg.message <= WM_KEYLAST) {
            continue; /* Zeichen/Loslassen gehoeren dem Menue */
        }
        if (msg.hwnd != s.hw && (msg.message == WM_LBUTTONDOWN || msg.message == WM_RBUTTONDOWN ||
                                 msg.message == WM_MBUTTONDOWN || msg.message == WM_NCLBUTTONDOWN ||
                                 msg.message == WM_NCRBUTTONDOWN)) {
            lm_cancel(&s); /* Klick auf ein anderes Fenster (ohne Capture) */
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    KillTimer(s.hw, 1);
    if (GetCapture() == s.hw) {
        ReleaseCapture();
    }
    g_lm = NULL;
    DestroyWindow(s.hw);
    cv_free(&s.cv);
    return s.res;
}

/* ------------------------------------------------------------------ */
