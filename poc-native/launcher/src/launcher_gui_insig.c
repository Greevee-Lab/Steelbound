/* launcher_gui_insig.c - W554 INSIGNIA-EDITOR: Dialog "Insignia editor" (LoC > Audio & extras).
 *
 * Abzeichen (Insignien) von Line of Contact mit Maus und Tastatur zeichnen, aus PNG/BMP/JPG importieren, als PNG
 * oder Rohdatei exportieren und in einen der 100 Plaetze des Spiels speichern. Kein eigenes Programm: Fenster im
 * Launcher (W543: kein weiteres unsigniertes Hilfsprogramm). Format, Grenzen, Signatur: launcher_insig.h.
 * Grenzen wie im Editor des Spiels: 64x64, 16 Farben, Farbwerte in 8er-Schritten; Abzeichen sehen Mitspieler
 * online, darum nie mehr Daten oder andere Werte als das Spiel selbst erzeugt.
 * Speichern nur, wenn kein Client laeuft (client_running), mit Sicherung, atomar und Pruefung (insig_save).
 * Bild-Import nur PNG/BMP/JPEG/GIF (Kennung vor WIC), Datei <= 32 MB, Seiten <= 8192, Fehler ohne Absturz.
 * Shot-Modus (--insig-shot edit|import): Beispielbild, offscreen, ohne Dateizugriff auf Spielstaende.
 * Quelltext ASCII, Texte aus lang/ (gui.ins_*). Es werden keine Eingaben aufgezeichnet. */
#include "launcher_gui_int.h"
#include "launcher_insig.h"
#include "launcher_gui_insig.h"

#define INS_W 900
#define INS_H 630
#define CV_X 12
#define CV_Y 96
#define CV_Z 7 /* logische Pixel je Abzeichen-Pixel (448 x 448) */
#define RX 476 /* rechte Spalte */
#define PAL_Y 300
#define PAL_SW 44
#define PAL_SH 28
#define PREV_Y 432

#define INS_UNDO_N 64

static HWND g_ins_hd;
static insig_t g_ins;                /* aktuelles Abzeichen */
static insig_t g_ins_drag;           /* Stand beim Beginn einer Form (Linie/Rechteck/Ellipse) */
static insig_t g_ins_imp;            /* Import-Vorschau */
static insig_t g_ins_imp_base;       /* Palette vor dem Import */
static insig_t *g_ins_undo;          /* INS_UNDO_N Schritte */
static insig_t *g_ins_redo;
static int g_ins_nu, g_ins_nr;
static int g_ins_tool, g_ins_col = 1, g_ins_grid = 1, g_ins_slot, g_ins_dirty, g_ins_done, g_ins_set;
static int g_ins_down, g_ins_btn, g_ins_x0, g_ins_y0, g_ins_lx, g_ins_ly;
static int g_ins_imp_on;             /* Import-Vorschau aktiv */
static uint32_t *g_ins_imp_px;       /* dekodiertes, eingepasstes Bild (BGRA) */
static int g_ins_imp_w, g_ins_imp_h;
static wchar_t g_ins_imp_path[1024];
static int g_ins_imp_mode;              /* W560: INSIG_MODE_* (0 = Auto) */
static insig_imp_info_t g_ins_imp_info; /* W560: letzte Analyse (Modus, Hintergrund, Ausschnitt) */
static unsigned char g_ins_present[INSIG_SLOTS];
static wchar_t g_ins_hdd[1024];
wchar_t g_ins_test_hdd[1024];        /* Selbsttest: HDD-Ordner statt <Datenordner>\loc\hdd_LOC */
const char *g_ins_last_status;       /* Selbsttest: letzte Meldung (Schluessel-Text) */

/* ---- kleine Helfer ---------------------------------------------------------------------------------- */

static int ins_checked(int id)
{
    uictl_t *u = g_ins_hd ? ui_by_hwnd(bctl(g_ins_hd, id)) : NULL;
    return u ? u->checked : 0;
}

static void ins_set_checked(int id, int on)
{
    uictl_t *u = g_ins_hd ? ui_by_hwnd(bctl(g_ins_hd, id)) : NULL;
    if (u) {
        u->checked = on ? 1 : 0;
        InvalidateRect(u->h, NULL, FALSE);
    }
}

static void ins_status(const char *u8)
{
    g_ins_last_status = u8;
    if (g_ins_hd) {
        ui_settext(bctl(g_ins_hd, IDI_STAT), u8 ? u8 : "");
    }
}

static void ins_text(HDC dc, int font, COLORREF c, int x, int y, int w, int h, const char *u8, UINT fl)
{
    wchar_t *wt = u8_wdup(u8);
    RECT r = { SX(x), SX(y), SX(x + w), SX(y + h) };
    SelectObject(dc, g_f[font]);
    SetTextColor(dc, c);
    DrawTextW(dc, wt ? wt : L"", -1, &r, fl | DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    free(wt);
}

static void ins_fill_px(HDC dc, int x0, int y0, int x1, int y1, COLORREF c)
{
    RECT r = { x0, y0, x1, y1 };
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

static COLORREF argb_cr(uint32_t c)
{
    return RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
}

static const insig_t *ins_shown(void)
{
    return g_ins_imp_on ? &g_ins_imp : &g_ins;
}

static void ins_redraw(void)
{
    if (g_ins_hd) {
        RECT r = { SX(CV_X - 2), SX(CV_Y - 2), SX(INS_W - 8), SX(PREV_Y + 132) + INSIG_H * 2 + 4 };
        InvalidateRect(g_ins_hd, &r, FALSE);
    }
}

/* ---- Rueckgaengig ----------------------------------------------------------------------------------- */

static void ins_push_undo(void)
{
    if (!g_ins_undo) {
        return;
    }
    if (g_ins_nu == INS_UNDO_N) {
        memmove(g_ins_undo, g_ins_undo + 1, sizeof(insig_t) * (INS_UNDO_N - 1));
        g_ins_nu--;
    }
    g_ins_undo[g_ins_nu++] = g_ins;
    g_ins_nr = 0;
    g_ins_dirty = 1;
}

static void ins_undo(int redo)
{
    insig_t *from = redo ? g_ins_redo : g_ins_undo, *to = redo ? g_ins_undo : g_ins_redo;
    int *nf = redo ? &g_ins_nr : &g_ins_nu, *nt = redo ? &g_ins_nu : &g_ins_nr;
    if (!from || *nf == 0) {
        return;
    }
    if (*nt == INS_UNDO_N) {
        memmove(to, to + 1, sizeof(insig_t) * (INS_UNDO_N - 1));
        (*nt)--;
    }
    to[(*nt)++] = g_ins;
    g_ins = from[--(*nf)];
    g_ins_dirty = 1;
    ins_redraw();
}

/* ---- Zeichnen auf dem Index-Raster ------------------------------------------------------------------ */

static void ins_plot(insig_t *in, int x, int y, int c)
{
    if (x >= 0 && x < INSIG_W && y >= 0 && y < INSIG_H) {
        in->idx[y * INSIG_W + x] = (uint8_t)c;
    }
}

static void ins_line(insig_t *in, int x0, int y0, int x1, int y1, int c)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;) {
        int e2;
        ins_plot(in, x0, y0, c);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        e2 = 2 * e;
        if (e2 >= dy) {
            e += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            e += dx;
            y0 += sy;
        }
    }
}

static void ins_rect(insig_t *in, int x0, int y0, int x1, int y1, int c)
{
    ins_line(in, x0, y0, x1, y0, c);
    ins_line(in, x1, y0, x1, y1, c);
    ins_line(in, x1, y1, x0, y1, c);
    ins_line(in, x0, y1, x0, y0, c);
}

/* Ellipse im Rechteck (x0,y0)-(x1,y1), Umriss (Bresenham fuer Ellipsen, auch gerade Breiten) */
static void ins_ellipse(insig_t *in, int x0, int y0, int x1, int y1, int c)
{
    long a = abs(x1 - x0), b = abs(y1 - y0), b1 = b & 1;
    double dx = 4.0 * (1 - a) * b * b, dy = 4.0 * (b1 + 1) * a * a, err = dx + dy + b1 * a * a, e2;
    if (x0 > x1) {
        x0 = x1;
        x1 += (int)a;
    }
    if (y0 > y1) {
        y0 = y1;
    }
    y0 += (int)((b + 1) / 2);
    y1 = y0 - (int)b1;
    a *= 8 * a;
    b1 = 8 * b * b;
    do {
        ins_plot(in, x1, y0, c);
        ins_plot(in, x0, y0, c);
        ins_plot(in, x0, y1, c);
        ins_plot(in, x1, y1, c);
        e2 = 2 * err;
        if (e2 <= dy) {
            y0++;
            y1--;
            err += dy += a;
        }
        if (e2 >= dx || 2 * err > dy) {
            x0++;
            x1--;
            err += dx += b1;
        }
    } while (x0 <= x1);
    while (y0 - y1 <= b) {
        ins_plot(in, x0 - 1, y0, c);
        ins_plot(in, x1 + 1, y0++, c);
        ins_plot(in, x0 - 1, y1, c);
        ins_plot(in, x1 + 1, y1--, c);
    }
}

static void ins_fill(insig_t *in, int x, int y, int c)
{
    static uint16_t st[INSIG_PX];
    int n = 0, from;
    if (x < 0 || x >= INSIG_W || y < 0 || y >= INSIG_H) {
        return;
    }
    from = in->idx[y * INSIG_W + x];
    if (from == c) {
        return;
    }
    st[n++] = (uint16_t)(y * INSIG_W + x);
    in->idx[y * INSIG_W + x] = (uint8_t)c;
    while (n > 0) {
        int p = st[--n], px = p % INSIG_W, py = p / INSIG_W, k;
        static const int kd[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
        for (k = 0; k < 4; k++) {
            int qx = px + kd[k][0], qy = py + kd[k][1];
            if (qx >= 0 && qx < INSIG_W && qy >= 0 && qy < INSIG_H && in->idx[qy * INSIG_W + qx] == from &&
                n < INSIG_PX) {
                in->idx[qy * INSIG_W + qx] = (uint8_t)c;
                st[n++] = (uint16_t)(qy * INSIG_W + qx);
            }
        }
    }
}

/* Spiegeln/Drehen/Verschieben (wrap) */
static void ins_transform(int op)
{
    static uint8_t t[INSIG_PX];
    int x, y;
    ins_push_undo();
    memcpy(t, g_ins.idx, INSIG_PX);
    for (y = 0; y < INSIG_H; y++) {
        for (x = 0; x < INSIG_W; x++) {
            int sx = x, sy = y;
            switch (op) {
            case IDI_FLIPH: sx = INSIG_W - 1 - x; break;
            case IDI_FLIPV: sy = INSIG_H - 1 - y; break;
            case IDI_ROT: sx = y; sy = INSIG_W - 1 - x; break; /* 90 Grad im Uhrzeigersinn */
            case IDI_SHL: sx = (x + 1) % INSIG_W; break;
            case IDI_SHR: sx = (x + INSIG_W - 1) % INSIG_W; break;
            case IDI_SHU: sy = (y + 1) % INSIG_H; break;
            case IDI_SHD: sy = (y + INSIG_H - 1) % INSIG_H; break;
            default: break;
            }
            g_ins.idx[y * INSIG_W + x] = t[sy * INSIG_W + sx];
        }
    }
    ins_redraw();
}

/* ---- Farbwahl (R/G/B-Auswahl mit den 64 im Spiel einstellbaren Werten) ------------------------------- */

static int chan_index(unsigned v)
{
    v = insig_chan_snap(v);
    return (int)(v / 8u) * 2 + ((v & 7u) == 7u ? 1 : 0);
}

static unsigned chan_value(int sel)
{
    /* Reihenfolge der Liste: 0, 7, 8, 15, 16, ..., 248, 255 */
    int k = sel / 2;
    return (sel & 1) ? (unsigned)(k * 8 + 7) : (unsigned)(k * 8);
}

static void ins_sync_rgb(void)
{
    uint32_t c = g_ins.pal[g_ins_col];
    g_ins_set++;
    ComboBox_SetCurSel(bctl(g_ins_hd, IDI_R), chan_index((c >> 16) & 0xFF));
    ComboBox_SetCurSel(bctl(g_ins_hd, IDI_G), chan_index((c >> 8) & 0xFF));
    ComboBox_SetCurSel(bctl(g_ins_hd, IDI_B), chan_index(c & 0xFF));
    g_ins_set--;
}

static void ins_rgb_changed(void)
{
    int r = ComboBox_GetCurSel(bctl(g_ins_hd, IDI_R)), g = ComboBox_GetCurSel(bctl(g_ins_hd, IDI_G)),
        b = ComboBox_GetCurSel(bctl(g_ins_hd, IDI_B));
    uint32_t c;
    if (r < 0 || g < 0 || b < 0) {
        return;
    }
    c = 0xFF000000u | (chan_value(r) << 16) | (chan_value(g) << 8) | chan_value(b);
    if (c != g_ins.pal[g_ins_col]) {
        ins_push_undo();
        g_ins.pal[g_ins_col] = c;
        ins_redraw();
    }
}

static void ins_select_tool(int t)
{
    int k;
    g_ins_tool = t;
    for (k = 0; k < INS_T_N; k++) {
        ins_set_checked(IDI_TOOL0 + k, k == t);
    }
}

/* ---- Plaetze ---------------------------------------------------------------------------------------- */

static void ins_fill_slots(void)
{
    HWND cb = bctl(g_ins_hd, IDI_SLOT);
    int s;
    char t[96];
    g_ins_set++;
    ComboBox_ResetContent(cb);
    for (s = 0; s < INSIG_SLOTS; s++) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT(g_ins_present[s] ? "gui.ins_slot_saved" : "gui.ins_slot_empty"), s);
        combo_add(cb, t);
    }
    ComboBox_SetCurSel(cb, g_ins_slot);
    g_ins_set--;
}

static void ins_rescan(void)
{
    if (g_o.shot == 7) { /* --insig-shot: Beispiel, nie die echten Spielstaende */
        memset(g_ins_present, 0, sizeof g_ins_present);
        g_ins_present[0] = g_ins_present[1] = 1;
    } else {
        insig_scan(g_ins_hdd, g_ins_present);
    }
}

static int ins_confirm_discard(void)
{
    if (!g_ins_dirty || g_o.shot) {
        return 1;
    }
    return ui_msgbox(g_ins_hd, LT("gui.ins_discard_q"), LT("gui.ins_title"), MB_ICONQUESTION | MB_YESNO) == IDYES;
}

/* Platz laden (gespeichert) bzw. aktuelles Bild behalten (leer: "Speichern unter"). */
static void ins_load_slot(int s)
{
    insig_t t;
    insig_err_t e;
    g_ins_slot = s;
    if (!g_ins_present[s]) {
        ins_status(LT("gui.ins_st_emptyslot"));
        return;
    }
    e = insig_load(g_ins_hdd, s, &t);
    if (e == INSIG_OK || e == INSIG_E_SIG) {
        int k;
        for (k = 0; k < INSIG_NCOL; k++) {
            t.pal[k] = insig_color_snap(t.pal[k]); /* Datei vom Spiel ist immer legal; fremde Werte rasten */
        }
        g_ins = t;
        g_ins_nu = g_ins_nr = 0;
        g_ins_dirty = 0;
        ins_status(LT(e == INSIG_E_SIG ? "gui.ins_st_foreign" : "gui.ins_st_loaded"));
    } else {
        ins_status(LT("gui.ins_st_badfile"));
    }
    ins_sync_rgb();
    ins_redraw();
}

/* ---- Bild-Import (WIC) ------------------------------------------------------------------------------ */

static const GUID kInsClsidWic = { 0xcacaf262, 0x9370, 0x4615, { 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a } };
static const GUID kInsIidWic = { 0xec5ec8a9, 0xc395, 0x4314, { 0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70 } };
static const GUID kInsFmtBGRA = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0f } };
static const GUID kInsFmtBGR = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0e } };
static const GUID kInsCtPng = { 0x1b7cfaf4, 0x713f, 0x473c, { 0xbb, 0xcd, 0x61, 0x37, 0x42, 0x5f, 0xae, 0xaf } };
static const GUID kInsCtBmp = { 0x0af1d87e, 0xfcfe, 0x4188, { 0xbd, 0xeb, 0xa7, 0x90, 0x64, 0x71, 0xcb, 0xe3 } };
static const GUID kInsCtJpg = { 0x19e4a5aa, 0x5662, 0x4fc5, { 0xa0, 0xc0, 0x17, 0x58, 0x02, 0x8e, 0x10, 0x57 } };
static const GUID kInsCtGif = { 0x1f8a5601, 0x7d4d, 0x4cbd, { 0x9c, 0x82, 0x1b, 0xc8, 0xd4, 0xee, 0xb9, 0xa5 } };
static IWICImagingFactory *g_ins_wic;

static int ins_wic(void)
{
    if (!g_ins_wic && FAILED(CoCreateInstance(&kInsClsidWic, NULL, CLSCTX_INPROC_SERVER, &kInsIidWic,
                                              (void **)&g_ins_wic))) {
        g_ins_wic = NULL;
    }
    return g_ins_wic != NULL;
}

/* Kennung der erlaubten Formate (vor WIC): 1 PNG, 2 BMP, 3 JPEG, 4 GIF, 0 = abgelehnt */
static int ins_magic(const BYTE *p, DWORD n)
{
    if (n >= 8 && p[0] == 0x89 && p[1] == 'P' && p[2] == 'N' && p[3] == 'G' && p[4] == 0x0D && p[5] == 0x0A) return 1;
    if (n >= 26 && p[0] == 'B' && p[1] == 'M') return 2;
    if (n >= 4 && p[0] == 0xFF && p[1] == 0xD8 && p[2] == 0xFF) return 3;
    if (n >= 6 && p[0] == 'G' && p[1] == 'I' && p[2] == 'F' && p[3] == '8') return 4;
    return 0;
}

/* Kern des Dekodierens (ohne Objekte mit Destruktor, damit SEH greift). 0 = ok. */
static int ins_decode_mem(const BYTE *data, DWORD n, int kind, int sharp, int maxdim, uint32_t **out, int *ow, int *oh)
{
    IWICStream *st = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICFormatConverter *cvt = NULL;
    IWICBitmapScaler *scl = NULL;
    IWICBitmapSource *src = NULL;
    GUID ct;
    UINT w = 0, h = 0, tw, th;
    uint32_t *px = NULL;
    int rc = 1;
    const GUID *want = kind == 1 ? &kInsCtPng : kind == 2 ? &kInsCtBmp : kind == 3 ? &kInsCtJpg : &kInsCtGif;
    if (!ins_wic()) {
        return 1;
    }
    if (FAILED(IWICImagingFactory_CreateStream(g_ins_wic, &st)) ||
        FAILED(IWICStream_InitializeFromMemory(st, (BYTE *)data, n)) ||
        FAILED(IWICImagingFactory_CreateDecoderFromStream(g_ins_wic, (IStream *)st, NULL,
                                                          WICDecodeMetadataCacheOnDemand, &dec)) ||
        FAILED(IWICBitmapDecoder_GetContainerFormat(dec, &ct)) || !IsEqualGUID(&ct, want) ||
        FAILED(IWICBitmapDecoder_GetFrame(dec, 0, &fr)) || FAILED(IWICBitmapFrameDecode_GetSize(fr, &w, &h)) ||
        w < 1 || h < 1 || w > INSIG_IMPORT_MAX_DIM || h > INSIG_IMPORT_MAX_DIM ||
        FAILED(IWICImagingFactory_CreateFormatConverter(g_ins_wic, &cvt)) ||
        FAILED(IWICFormatConverter_Initialize(cvt, (IWICBitmapSource *)fr, &kInsFmtBGRA, WICBitmapDitherTypeNone,
                                              NULL, 0.0, WICBitmapPaletteTypeCustom))) {
        goto out;
    }
    /* auf hoechstens maxdim einpassen (Seitenverhaeltnis bleibt), groessere Bilder per WIC verkleinern (W560: Dialog
     * 512, den Rest - Zuschnitt, 64x64 - macht der Import) */
    if ((int)w <= maxdim && (int)h <= maxdim) {
        tw = w;
        th = h;
        src = (IWICBitmapSource *)cvt;
    } else {
        double sc = (double)maxdim / (double)(w > h ? w : h);
        tw = (UINT)(w * sc + 0.5);
        th = (UINT)(h * sc + 0.5);
        if (tw < 1) tw = 1;
        if (th < 1) th = 1;
        if (FAILED(IWICImagingFactory_CreateBitmapScaler(g_ins_wic, &scl)) ||
            FAILED(IWICBitmapScaler_Initialize(scl, (IWICBitmapSource *)cvt, tw, th,
                                               sharp ? WICBitmapInterpolationModeNearestNeighbor
                                                     : WICBitmapInterpolationModeFant))) {
            goto out;
        }
        src = (IWICBitmapSource *)scl;
    }
    px = (uint32_t *)malloc((size_t)tw * th * 4);
    if (!px || FAILED(IWICBitmapSource_CopyPixels(src, NULL, tw * 4, tw * th * 4, (BYTE *)px))) {
        free(px);
        px = NULL;
        goto out;
    }
    *out = px;
    *ow = (int)tw;
    *oh = (int)th;
    rc = 0;
out:
    if (scl) IWICBitmapScaler_Release(scl);
    if (cvt) IWICFormatConverter_Release(cvt);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    if (st) IWICStream_Release(st);
    return rc;
}

static int ins_decode_seh(const BYTE *data, DWORD n, int kind, int sharp, int maxdim, uint32_t **out, int *ow, int *oh)
{
    __try {
        return ins_decode_mem(data, n, kind, sharp, maxdim, out, ow, oh);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 2;
    }
}

/* Bilddatei -> eingepasstes BGRA-Bild (<= 64x64). 0 = ok, 1 = kein erlaubtes/lesbares Bild, 3 = zu gross. */
int insig_decode_file(const wchar_t *path, int sharp, uint32_t **out, int *ow, int *oh)
{
    return insig_decode_file_ex(path, sharp, INSIG_W, out, ow, oh);
}

/* W560: wie oben, laengere Seite <= maxdim (8..INSIG_IMPORT_MAX_DIM). */
int insig_decode_file_ex(const wchar_t *path, int sharp, int maxdim, uint32_t **out, int *ow, int *oh)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    LARGE_INTEGER sz;
    BYTE *buf;
    DWORD got = 0;
    int kind, rc;
    *out = NULL;
    if (f == INVALID_HANDLE_VALUE) {
        return 1;
    }
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart <= 0) {
        CloseHandle(f);
        return 1;
    }
    if (sz.QuadPart > INSIG_IMPORT_MAX_BYTES) {
        CloseHandle(f);
        return 3;
    }
    buf = (BYTE *)malloc((size_t)sz.QuadPart);
    if (!buf || !ReadFile(f, buf, (DWORD)sz.QuadPart, &got, NULL) || got != (DWORD)sz.QuadPart) {
        free(buf);
        CloseHandle(f);
        return 1;
    }
    CloseHandle(f);
    kind = ins_magic(buf, got);
    if (maxdim < 8) maxdim = 8;
    if (maxdim > INSIG_IMPORT_MAX_DIM) maxdim = INSIG_IMPORT_MAX_DIM;
    rc = kind ? ins_decode_seh(buf, got, kind, sharp, maxdim, out, ow, oh) : 1;
    free(buf);
    return rc == 0 ? 0 : 1;
}

/* W560: Regler der Import-Vorschau (-50..+50 in 10er-Schritten, Combo-Index 0..10, 5 = 0). */
static int ins_imp_slider(int id)
{
    int k = g_ins_hd ? ComboBox_GetCurSel(bctl(g_ins_hd, id)) : 5;
    return (k < 0 ? 5 : k) * 10 - 50;
}

/* Vorschau aus dem dekodierten Bild neu rechnen (eigene Farben, Modus Auto/Logo/Foto, scharfe Pixel, Kontrast,
 * Helligkeit; W560: Zuschnitt und Hintergrund immer). Meldung nennt Modus und erkannten Hintergrund. */
static void ins_imp_recalc(void)
{
    g_ins_imp = g_ins_imp_base;
    if (g_ins_imp_px) {
        insig_imp_opt_t o;
        static char t[400]; /* ins_status merkt sich den Zeiger */
        memset(&o, 0, sizeof o);
        o.own_pal = ins_checked(IDI_OWNPAL);
        o.mode = g_ins_imp_mode;
        o.sharp = ins_checked(IDI_SHARP);
        o.crop = o.bg = 1;
        o.contrast = ins_imp_slider(IDI_CON);
        o.bright = ins_imp_slider(IDI_BRI);
        insig_import_ex(g_ins_imp_px, g_ins_imp_w, g_ins_imp_h, &o, &g_ins_imp, &g_ins_imp_info);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ins_st_preview2"),
                    LT(g_ins_imp_info.mode == INSIG_MODE_LOGO ? (g_ins_imp_mode ? "gui.ins_m_logo" : "gui.ins_m_autologo")
                                                              : (g_ins_imp_mode ? "gui.ins_m_photo" : "gui.ins_m_autophoto")),
                    LT(g_ins_imp_info.bg == INSIG_BG_ALPHA ? "gui.ins_bg_alpha"
                                                           : g_ins_imp_info.bg == INSIG_BG_EDGE ? "gui.ins_bg_edge"
                                                                                                : "gui.ins_bg_none"));
        ins_status(t);
    }
    ins_redraw();
}

/* W560: Modus-Knoepfe (Auto / Logo / Foto) */
static void ins_imp_mode_show(void)
{
    int k;
    for (k = 0; k < 3; k++) {
        ins_set_checked(IDI_MODE0 + k, k == g_ins_imp_mode);
    }
}

static void ins_imp_buttons(void)
{
    int on = g_ins_imp_on;
    ShowWindow(bctl(g_ins_hd, IDI_IMP_OK), on ? SW_SHOWNA : SW_HIDE);
    ShowWindow(bctl(g_ins_hd, IDI_IMP_NO), on ? SW_SHOWNA : SW_HIDE);
    EnableWindow(bctl(g_ins_hd, IDI_SAVE), !on);
    EnableWindow(bctl(g_ins_hd, IDI_EXPORT), !on);
    EnableWindow(bctl(g_ins_hd, IDI_SLOT), !on);
    EnableWindow(bctl(g_ins_hd, IDI_R), !on);
    EnableWindow(bctl(g_ins_hd, IDI_G), !on);
    EnableWindow(bctl(g_ins_hd, IDI_B), !on);
    { /* W560: in der Import-Vorschau stehen Kontrast/Helligkeit an Stelle von R/G/B */
        static const int kRgb[6] = { IDI_R, IDI_G, IDI_B, IDI_R + 100, IDI_G + 100, IDI_B + 100 };
        static const int kImp[4] = { IDI_CON, IDI_BRI, IDI_CONL, IDI_BRIL };
        int k;
        for (k = 0; k < 6; k++) ShowWindow(bctl(g_ins_hd, kRgb[k]), on ? SW_HIDE : SW_SHOWNA);
        for (k = 0; k < 4; k++) ShowWindow(bctl(g_ins_hd, kImp[k]), on ? SW_SHOWNA : SW_HIDE);
    }
}

/* Import starten: Bild (Vorschau, erst "Uebernehmen" aendert das Abzeichen) oder Rohdatei (direkt, rueckgaengig). */
int insig_import_path(const wchar_t *path)
{
    uint32_t *px = NULL;
    int w = 0, h = 0, rc;
    insig_t raw;
    insig_err_t e = insig_read_raw(path, &raw);
    if (e == INSIG_OK || e == INSIG_E_SIG) { /* Rohdatei (auch von einer Xbox: wird beim Speichern neu signiert) */
        int k;
        for (k = 0; k < INSIG_NCOL; k++) {
            raw.pal[k] = insig_color_snap(raw.pal[k]);
        }
        ins_push_undo();
        g_ins = raw;
        ins_sync_rgb();
        ins_status(LT(e == INSIG_E_SIG ? "gui.ins_st_rawsig" : "gui.ins_st_raw"));
        ins_redraw();
        return 0;
    }
    rc = insig_decode_file_ex(path, ins_checked(IDI_SHARP), INSIG_IMPORT_WORK, &px, &w, &h); /* W560: 512 */
    if (rc != 0) {
        ins_status(LT("gui.ins_st_imgbad"));
        return rc;
    }
    free(g_ins_imp_px);
    g_ins_imp_px = px;
    g_ins_imp_w = w;
    g_ins_imp_h = h;
    wcscpy_s(g_ins_imp_path, 1024, path);
    g_ins_imp_base = g_ins;
    g_ins_imp_on = 1;
    g_ins_imp_mode = INSIG_MODE_AUTO; /* W560: je Bild neu: Auto, Regler 0 */
    ins_imp_mode_show();
    ComboBox_SetCurSel(bctl(g_ins_hd, IDI_CON), 5);
    ComboBox_SetCurSel(bctl(g_ins_hd, IDI_BRI), 5);
    ins_imp_buttons();
    ins_imp_recalc(); /* Meldung mit Modus und Hintergrund */
    return 0;
}

static void ins_imp_end(int apply)
{
    if (apply && g_ins_imp_on) {
        ins_push_undo();
        g_ins = g_ins_imp;
        ins_sync_rgb();
        ins_status(LT("gui.ins_st_imported"));
    } else {
        ins_status("");
    }
    g_ins_imp_on = 0;
    free(g_ins_imp_px);
    g_ins_imp_px = NULL;
    ins_imp_buttons();
    ins_redraw();
}

static int ins_file_dialog(int save, wchar_t *file, DWORD cap)
{
    OPENFILENAMEW ofn;
    wchar_t title[128];
    static const wchar_t kOpen[] = L"Images and insignia files (*.png;*.bmp;*.jpg;*.jpeg;*.gif;*.insignia)\0"
                                   L"*.png;*.bmp;*.jpg;*.jpeg;*.gif;*.insignia;INSIGNIA*\0All files (*.*)\0*.*\0";
    static const wchar_t kSave[] = L"PNG image (*.png)\0*.png\0Raw insignia file (*.insignia)\0*.insignia\0";
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = g_ins_hd;
    ofn.lpstrFile = file;
    ofn.nMaxFile = cap;
    ofn.lpstrFilter = save ? kSave : kOpen;
    ofn.nFilterIndex = 1;
    ofn.lpstrDefExt = L"png";
    u8_to_w(LT(save ? "gui.ins_export" : "gui.ins_import"), title, 128);
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
}

/* Export: PNG in Originalgroesse + <name>_x8.png, oder Rohdatei (*.insignia). 0 = ok. */
int insig_export_path(const wchar_t *path, const insig_t *in)
{
    static uint32_t argb[INSIG_PX], big[INSIG_PX * 64];
    char u8[1200], u8b[1240];
    size_t l = wcslen(path);
    int x, y;
    if (l > 9 && _wcsicmp(path + l - 9, L".insignia") == 0) {
        return insig_write_raw(path, in);
    }
    insig_argb(in, argb);
    w_to_u8(path, u8, sizeof u8);
    if (png_save(argb, INSIG_W, INSIG_H, u8) != 0) {
        return -1;
    }
    for (y = 0; y < INSIG_H * 8; y++) {
        for (x = 0; x < INSIG_W * 8; x++) {
            big[y * INSIG_W * 8 + x] = argb[(y / 8) * INSIG_W + x / 8];
        }
    }
    strcpy_s(u8b, sizeof u8b, u8);
    {
        char *dot = strrchr(u8b, '.');
        char *sl = strrchr(u8b, '\\');
        if (dot && (!sl || dot > sl)) {
            *dot = 0;
        }
        strcat_s(u8b, sizeof u8b, "_x8.png");
    }
    return png_save(big, INSIG_W * 8, INSIG_H * 8, u8b);
}

/* ---- Speichern -------------------------------------------------------------------------------------- */

int insig_gui_save(void)
{
    wchar_t bk[900];
    char err[64], msg[300];
    if (client_running()) {
        ins_status(LT("gui.ins_st_running"));
        return 2;
    }
    if (insig_save(g_ins_hdd, g_ins_slot, &g_ins, bk, 900, err, sizeof err) != 0) {
        static char m[300];
        _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_savefail"), err);
        ins_status(m);
        return 1;
    }
    g_ins_dirty = 0;
    ins_rescan();
    ins_fill_slots();
    {
        static char m[400];
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT(bk[0] ? "gui.ins_st_saved_bk" : "gui.ins_st_saved"), g_ins_slot);
        strcpy_s(m, sizeof m, msg);
        ins_status(m);
    }
    return 0;
}

/* ---- Maus auf der Zeichenflaeche -------------------------------------------------------------------- */

static int ins_hit(int mx, int my, int *x, int *y)
{
    int px = mx - SX(CV_X), py = my - SX(CV_Y), cell = SX(CV_Z * INSIG_W);
    if (px < 0 || py < 0 || px >= cell || py >= cell) {
        return 0;
    }
    *x = px * INSIG_W / cell;
    *y = py * INSIG_H / cell;
    return 1;
}

static void ins_shape(int x, int y)
{
    int c = g_ins_btn == 2 ? 0 : g_ins_col;
    g_ins = g_ins_drag;
    if (g_ins_tool == INS_T_LINE) {
        ins_line(&g_ins, g_ins_x0, g_ins_y0, x, y, c);
    } else if (g_ins_tool == INS_T_RECT) {
        ins_rect(&g_ins, g_ins_x0, g_ins_y0, x, y, c);
    } else if (g_ins_tool == INS_T_ELLI) {
        ins_ellipse(&g_ins, g_ins_x0, g_ins_y0, x, y, c);
    }
}

static void ins_mouse(UINT msg, int mx, int my)
{
    int x, y, in = ins_hit(mx, my, &x, &y), c;
    if (g_ins_imp_on) {
        return;
    }
    if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) {
        if (!in) {
            /* Palette: links = Farbe waehlen */
            int px = mx - SX(RX), py = my - SX(PAL_Y), k;
            for (k = 0; k < INSIG_NCOL; k++) {
                int sx = SX((k % 8) * (PAL_SW + 4)), sy = SX((k / 8) * (PAL_SH + 4));
                if (px >= sx && px < sx + SX(PAL_SW) && py >= sy && py < sy + SX(PAL_SH)) {
                    g_ins_col = k;
                    ins_sync_rgb();
                    ins_redraw();
                }
            }
            return;
        }
        g_ins_btn = msg == WM_RBUTTONDOWN ? 2 : 1;
        c = g_ins_btn == 2 ? 0 : g_ins_col;
        SetCapture(g_ins_hd);
        if (g_ins_tool == INS_T_PICK) {
            g_ins_col = g_ins.idx[y * INSIG_W + x];
            ins_sync_rgb();
            ins_select_tool(INS_T_PEN);
            ins_redraw();
            return;
        }
        ins_push_undo();
        g_ins_down = 1;
        g_ins_x0 = g_ins_lx = x;
        g_ins_y0 = g_ins_ly = y;
        if (g_ins_tool == INS_T_FILL) {
            ins_fill(&g_ins, x, y, c);
            g_ins_down = 0;
        } else if (g_ins_tool == INS_T_PEN || g_ins_tool == INS_T_ERASE) {
            ins_plot(&g_ins, x, y, g_ins_tool == INS_T_ERASE ? 0 : c);
        } else {
            g_ins_drag = g_ins;
            ins_shape(x, y);
        }
        ins_redraw();
    } else if (msg == WM_MOUSEMOVE && g_ins_down) {
        if (!in) { /* ausserhalb: an den Rand klemmen */
            int cell = SX(CV_Z * INSIG_W);
            int px = mx - SX(CV_X), py = my - SX(CV_Y);
            px = px < 0 ? 0 : px >= cell ? cell - 1 : px;
            py = py < 0 ? 0 : py >= cell ? cell - 1 : py;
            x = px * INSIG_W / cell;
            y = py * INSIG_H / cell;
        }
        c = g_ins_btn == 2 ? 0 : g_ins_col;
        if (g_ins_tool == INS_T_PEN || g_ins_tool == INS_T_ERASE) {
            ins_line(&g_ins, g_ins_lx, g_ins_ly, x, y, g_ins_tool == INS_T_ERASE ? 0 : c);
        } else {
            ins_shape(x, y);
        }
        g_ins_lx = x;
        g_ins_ly = y;
        ins_redraw();
    } else if ((msg == WM_LBUTTONUP || msg == WM_RBUTTONUP) && g_ins_down) {
        g_ins_down = 0;
        ReleaseCapture();
        ins_redraw();
    }
}

/* ---- Zeichnen des Dialogs --------------------------------------------------------------------------- */

static void ins_paint(HDC dc)
{
    static uint32_t argb[INSIG_PX];
    const insig_t *in = ins_shown();
    int x, y, k, cell = SX(CV_Z * INSIG_W);
    BITMAPINFO bi;
    SetBkMode(dc, TRANSPARENT);
    insig_argb(in, argb);
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = INSIG_W;
    bi.bmiHeader.biHeight = -INSIG_H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(dc, COLORONCOLOR);
    /* Rahmen + Zeichenflaeche (naechster Nachbar) */
    ins_fill_px(dc, SX(CV_X) - 2, SX(CV_Y) - 2, SX(CV_X) + cell + 2, SX(CV_Y) + cell + 2,
                g_ins_imp_on ? C_ACCENT : C_INPUT_BRD);
    StretchDIBits(dc, SX(CV_X), SX(CV_Y), cell, cell, 0, 0, INSIG_W, INSIG_H, argb, &bi, DIB_RGB_COLORS, SRCCOPY);
    if (g_ins_grid && cell >= INSIG_W * 4) { /* Raster: feine Linien, jede 8. etwas heller */
        for (k = 1; k < INSIG_W; k++) {
            int p = SX(CV_X) + k * cell / INSIG_W, q = SX(CV_Y) + k * cell / INSIG_H;
            COLORREF gc = (k % 8) ? RGB(32, 36, 44) : RGB(96, 104, 120);
            ins_fill_px(dc, p, SX(CV_Y), p + 1, SX(CV_Y) + cell, gc);
            ins_fill_px(dc, SX(CV_X), q, SX(CV_X) + cell, q + 1, gc);
        }
    }
    /* Werkzeug- und Farbtitel */
    ins_text(dc, F_SMALL, C_DIM, RX, CV_Y - 2, 300, 18, LT("gui.ins_tools"), DT_LEFT);
    ins_text(dc, F_SMALL, C_DIM, RX, PAL_Y - 22, INS_W - RX - 12, 18, LT("gui.ins_colours"), DT_LEFT);
    /* Palette: 2 x 8 Felder, gewaehlt = Akzentrahmen, Feld 0 = Grund */
    for (k = 0; k < INSIG_NCOL; k++) {
        int sx = SX(RX + (k % 8) * (PAL_SW + 4)), sy = SX(PAL_Y + (k / 8) * (PAL_SH + 4));
        ins_fill_px(dc, sx - 2, sy - 2, sx + SX(PAL_SW) + 2, sy + SX(PAL_SH) + 2,
                    k == g_ins_col ? C_ACCENT : C_INPUT_BRD);
        ins_fill_px(dc, sx, sy, sx + SX(PAL_SW), sy + SX(PAL_SH), argb_cr(in->pal[k]));
        if (k == 0) {
            ins_text(dc, F_TINY, (((in->pal[0] >> 8) & 0xFF) > 140) ? RGB(0, 0, 0) : RGB(255, 255, 255), RX,
                     PAL_Y, PAL_SW, PAL_SH, LT("gui.ins_bg"), DT_CENTER);
        }
    }
    if (!g_ins_imp_on) { /* W560: in der Vorschau stehen dort Kontrast/Helligkeit */
        ins_text(dc, F_TINY, C_DIM, RX + 240, 366, INS_W - RX - 252, 34, LT("gui.ins_rgb_hint"), DT_LEFT);
    }
    /* Vorschau in Originalgroesse (1:1 Bildschirmpixel) und doppelt */
    ins_text(dc, F_SMALL, C_DIM, RX, PREV_Y - 22, 160, 18, LT("gui.ins_preview"), DT_LEFT);
    x = SX(RX);
    y = SX(PREV_Y);
    ins_fill_px(dc, x - 1, y - 1, x + INSIG_W + 1, y + INSIG_H + 1, C_INPUT_BRD);
    StretchDIBits(dc, x, y, INSIG_W, INSIG_H, 0, 0, INSIG_W, INSIG_H, argb, &bi, DIB_RGB_COLORS, SRCCOPY);
    x += INSIG_W + SX(10);
    ins_fill_px(dc, x - 1, y - 1, x + INSIG_W * 2 + 1, y + INSIG_H * 2 + 1, C_INPUT_BRD);
    StretchDIBits(dc, x, y, INSIG_W * 2, INSIG_H * 2, 0, 0, INSIG_W, INSIG_H, argb, &bi, DIB_RGB_COLORS, SRCCOPY);
    ins_text(dc, F_TINY, C_DIM, RX, 566, INS_W - RX - 12, 18, LT("gui.ins_keys"), DT_LEFT); /* unter der 2x-Vorschau auch bei 100 % */
}

/* ---- Befehle ---------------------------------------------------------------------------------------- */

static void ins_command(int id, int code)
{
    if (id == IDI_CLOSE || id == IDCANCEL) {
        if (g_ins_imp_on) {
            ins_imp_end(0);
            return;
        }
        if (ins_confirm_discard()) {
            g_ins_done = 1;
        }
    } else if (id >= IDI_TOOL0 && id < IDI_TOOL0 + INS_T_N) {
        ins_select_tool(id - IDI_TOOL0);
    } else if (id >= IDI_ACOL0 && id < IDI_ACOL0 + 8) { /* W575: Tasten 1..8 = erste Farbzeile */
        g_ins_col = id - IDI_ACOL0;
        ins_sync_rgb();
        ins_redraw();
    } else if (id == IDI_GRID) {
        g_ins_grid = !g_ins_grid;
        ins_set_checked(IDI_GRID, g_ins_grid);
        ins_redraw();
    } else if (id == IDI_UNDO || id == IDI_REDO) {
        ins_undo(id == IDI_REDO);
        ins_sync_rgb();
    } else if (id == IDI_FLIPH || id == IDI_FLIPV || id == IDI_ROT || (id >= IDI_SHL && id <= IDI_SHR)) {
        if (!g_ins_imp_on) {
            ins_transform(id);
        }
    } else if (id == IDI_CLEAR) {
        if (!g_ins_imp_on) {
            ins_push_undo();
            memset(g_ins.idx, 0, sizeof g_ins.idx);
            ins_redraw();
        }
    } else if ((id == IDI_R || id == IDI_G || id == IDI_B) && code == CBN_SELCHANGE && !g_ins_set) {
        if (!g_ins_imp_on) {
            ins_rgb_changed();
        }
    } else if (id == IDI_SLOT && code == CBN_SELCHANGE && !g_ins_set) {
        int s = ComboBox_GetCurSel(bctl(g_ins_hd, IDI_SLOT));
        if (s < 0 || s >= INSIG_SLOTS || s == g_ins_slot) {
            return;
        }
        if (g_ins_present[s] && !ins_confirm_discard()) {
            g_ins_set++;
            ComboBox_SetCurSel(bctl(g_ins_hd, IDI_SLOT), g_ins_slot);
            g_ins_set--;
            return;
        }
        ins_load_slot(s);
    } else if (id == IDI_IMPORT) {
        wchar_t f[1024] = L"";
        if (g_ins_imp_on) {
            ins_imp_end(0);
        }
        if (ins_file_dialog(0, f, 1024)) {
            insig_import_path(f);
        }
    } else if (id == IDI_EXPORT) {
        wchar_t f[1024];
        _snwprintf_s(f, 1024, _TRUNCATE, L"insignia_%02d.png", g_ins_slot);
        if (ins_file_dialog(1, f, 1024)) {
            ins_status(LT(insig_export_path(f, &g_ins) == 0 ? "gui.ins_st_exported" : "gui.ins_st_exportfail"));
        }
    } else if (id == IDI_SAVE) {
        insig_gui_save();
    } else if (id == IDI_IMP_OK || id == IDI_IMP_NO) {
        ins_imp_end(id == IDI_IMP_OK);
    } else if (id >= IDI_MODE0 && id < IDI_MODE0 + 3) { /* W560: Auto / Logo / Foto */
        g_ins_imp_mode = id - IDI_MODE0;
        ins_imp_mode_show();
        if (g_ins_imp_on) {
            ins_imp_recalc();
        }
    } else if ((id == IDI_CON || id == IDI_BRI) && code == CBN_SELCHANGE) { /* W560 */
        if (g_ins_imp_on) {
            ins_imp_recalc();
        }
    } else if (id == IDI_OWNPAL || id == IDI_SHARP) {
        ins_set_checked(id, !ins_checked(id));
        if (g_ins_imp_on && id == IDI_SHARP && g_ins_imp_path[0]) { /* Skalierung neu dekodieren */
            uint32_t *px = NULL;
            int w, h;
            if (insig_decode_file_ex(g_ins_imp_path, ins_checked(IDI_SHARP), INSIG_IMPORT_WORK, &px, &w, &h) == 0) {
                free(g_ins_imp_px);
                g_ins_imp_px = px;
                g_ins_imp_w = w;
                g_ins_imp_h = h;
            }
        }
        if (g_ins_imp_on) {
            ins_imp_recalc();
        }
    }
}

/* W575 AV-070: Tastenkuerzel als Tabelle (TranslateAcceleratorW, fenstergebunden) statt eigener GetKeyState-Abfrage,
 * wie W535 im Hauptfenster. Belegung wie bisher: Strg(+Umschalt)+Z/Y/S = Rueckgaengig/Wiederholen/Speichern; ohne Strg
 * (mit oder ohne Umschalt) P E F I L R O = Werkzeuge, G = Raster, Pfeile = verschieben, 1..8 = erste Farbzeile.
 * Tabelleneintraege passen nur bei genau diesen Zusatztasten, Strg+Buchstabe loest also kein Werkzeug aus. */
HACCEL insig_acc_create(void)
{
    static const struct { WORD key, cmd; } plain[] = {
        { 'P', IDI_TOOL0 + INS_T_PEN }, { 'E', IDI_TOOL0 + INS_T_ERASE }, { 'F', IDI_TOOL0 + INS_T_FILL },
        { 'I', IDI_TOOL0 + INS_T_PICK }, { 'L', IDI_TOOL0 + INS_T_LINE }, { 'R', IDI_TOOL0 + INS_T_RECT },
        { 'O', IDI_TOOL0 + INS_T_ELLI }, { 'G', IDI_GRID }, { VK_LEFT, IDI_SHL }, { VK_RIGHT, IDI_SHR },
        { VK_UP, IDI_SHU }, { VK_DOWN, IDI_SHD },
        { '1', IDI_ACOL0 + 0 }, { '2', IDI_ACOL0 + 1 }, { '3', IDI_ACOL0 + 2 }, { '4', IDI_ACOL0 + 3 },
        { '5', IDI_ACOL0 + 4 }, { '6', IDI_ACOL0 + 5 }, { '7', IDI_ACOL0 + 6 }, { '8', IDI_ACOL0 + 7 },
    };
    static const struct { WORD key, cmd; } ctrl[] = { { 'Z', IDI_UNDO }, { 'Y', IDI_REDO }, { 'S', IDI_SAVE } };
    ACCEL acc[2 * (sizeof plain / sizeof plain[0]) + 2 * (sizeof ctrl / sizeof ctrl[0])];
    int n = 0, i, s;
    for (s = 0; s < 2; s++) {
        BYTE sh = s ? FSHIFT : 0;
        for (i = 0; i < (int)(sizeof ctrl / sizeof ctrl[0]); i++) {
            acc[n].fVirt = (BYTE)(FVIRTKEY | FCONTROL | sh);
            acc[n].key = ctrl[i].key;
            acc[n++].cmd = ctrl[i].cmd;
        }
        for (i = 0; i < (int)(sizeof plain / sizeof plain[0]); i++) {
            acc[n].fVirt = (BYTE)(FVIRTKEY | sh);
            acc[n].key = plain[i].key;
            acc[n++].cmd = plain[i].cmd;
        }
    }
    return CreateAcceleratorTableW(acc, n);
}

static HACCEL g_ins_acc;

/* Tasten (aus der Nachrichtenschleife, nicht in Eingabefeldern/Listen). 1 = verarbeitet (WM_COMMAND aus der Tabelle). */
static int ins_key(const MSG *m)
{
    wchar_t cls[16] = L"";
    if (m->message != WM_KEYDOWN || (m->hwnd != g_ins_hd && GetParent(m->hwnd) != g_ins_hd)) {
        return 0;
    }
    GetClassNameW(m->hwnd, cls, 16);
    if (!_wcsicmp(cls, L"ComboBox") || !_wcsicmp(cls, L"Edit")) {
        return 0;
    }
    return g_ins_acc && TranslateAcceleratorW(g_ins_hd, g_ins_acc, (MSG *)m) ? 1 : 0;
}

static void ins_shot(HWND hd);

static LRESULT CALLBACK ins_proc(HWND hd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND: /* W575: aus der Tastenkuerzel-Tabelle (HIWORD 1, lParam 0) wie ein Klick (Code 0) */
        ins_command(LOWORD(wp), (HIWORD(wp) == 1 && !lp) ? 0 : HIWORD(wp));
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
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
        ins_mouse(msg, (short)LOWORD(lp), (short)HIWORD(lp));
        return 0;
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
        ins_paint(mem);
        BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bm);
        DeleteDC(mem);
        EndPaint(hd, &ps);
        return 0;
    }
    case WM_TIMER:
        if (wp == 9 && g_o.shot) {
            KillTimer(hd, 9);
            ins_shot(hd);
            g_ins_done = 1;
        }
        return 0;
    case WM_CLOSE:
        ins_command(IDI_CLOSE, 0);
        return 0;
    }
    return DefWindowProcW(hd, msg, wp, lp);
}

/* Beispielbild fuer Shots (eigenes Motiv, keine Spieldaten): Schild mit Stern. */
static void ins_demo(insig_t *in)
{
    int k;
    insig_default(in);
    ins_line(in, 8, 6, 55, 6, 13);
    ins_rect(in, 10, 8, 53, 40, 11);
    ins_fill(in, 30, 20, 7);
    ins_line(in, 10, 40, 31, 58, 11);
    ins_line(in, 53, 40, 32, 58, 11);
    ins_fill(in, 31, 46, 7);
    ins_ellipse(in, 20, 14, 43, 37, 5);
    ins_fill(in, 31, 25, 3);
    ins_line(in, 31, 18, 31, 33, 1);
    ins_line(in, 24, 25, 38, 25, 1);
    for (k = 0; k < 6; k++) {
        ins_plot(in, 26 + k * 2, 50, 4);
    }
}

static void ins_shot(HWND hd)
{
    char path[1200];
    int rc;
    RedrawWindow(hd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    _snprintf_s(path, sizeof path, _TRUNCATE, "%s/w554_insignia_%s_%s_%d.png", g_o.out_dir,
                g_o.state[0] ? g_o.state : "edit", g_o.lang[0] ? g_o.lang : "en", g_dpi * 100 / 96);
    rc = shot_window(hd, path, 1);
    printf("insig-shot: %s%s\n", rc == 0 ? "" : "FEHLER ", path);
}

/* Test-CLI (--insig-write HDD SLOT [BILD], nur Test-Launcher): Abzeichen mit demselben Weg wie "Ins Spiel speichern"
 * in eine Test-HDD schreiben - Beispielmotiv oder importiertes Bild (eigene Farben, ohne Dithering). 0 = ok. */
int insig_cli_write(const char *hdd_u8, int slot, const char *img_u8)
{
    wchar_t hdd[1024], bk[900], img[1024];
    char err[64];
    insig_t in;
    if (!hdd_u8 || !hdd_u8[0] || slot < 0 || slot >= INSIG_SLOTS) {
        printf("insig-write: HDD SLOT [BILD]\n");
        return 2;
    }
    u8_to_w(hdd_u8, hdd, 1024);
    ins_demo(&in);
    if (img_u8 && img_u8[0]) {
        uint32_t *px = NULL;
        int w = 0, h = 0;
        u8_to_w(img_u8, img, 1024);
        CoInitializeEx(NULL, COINIT_APARTMENTTHREADED); /* WIC ohne Fenster-Startweg */
        if (insig_decode_file(img, 0, &px, &w, &h) != 0 || insig_import_bgra(px, w, h, 1, 0, &in) != 0) {
            free(px);
            printf("insig-write: Bild nicht importierbar\n");
            return 1;
        }
        free(px);
    }
    if (insig_save(hdd, slot, &in, bk, 900, err, sizeof err) != 0) {
        printf("insig-write: FEHLER %s\n", err);
        return 1;
    }
    printf("insig-write: Platz %02d geschrieben%s\n", slot, bk[0] ? " (Sicherung angelegt)" : "");
    return 0;
}

/* HDD-Ordner von LoC: <Datenordner>\loc\hdd_LOC (wie der Startweg: hdd_root=<loc>\hdd, Client haengt _LOC an). */
void insig_hdd_dir(wchar_t *out, size_t cap)
{
    char d[1200];
    if (g_ins_test_hdd[0]) {
        wcscpy_s(out, cap, g_ins_test_hdd);
        return;
    }
    loctab_data_dir(d, sizeof d);
    strcat_s(d, sizeof d, "\\hdd_LOC");
    u8_to_w(d, out, (int)cap);
}

/* Steuerelemente anlegen (auch fuer den Selbsttest ohne Nachrichtenschleife). */
static void ins_build(HWND hd)
{
    static const char *const kTool[INS_T_N] = { "gui.ins_t_pen", "gui.ins_t_erase", "gui.ins_t_fill",
                                                "gui.ins_t_pick", "gui.ins_t_line", "gui.ins_t_rect",
                                                "gui.ins_t_elli" };
    int k, v;
    mk(hd, K_STATIC, IDI_NOTE, PG_DIALOG, 12, 8, INS_W - 24, 40, LT("gui.ins_note"), WS_VISIBLE);
    mk(hd, K_STATIC, IDI_SLOTL, PG_DIALOG, 12, 58, 50, 22, LT("gui.ins_slot"), WS_VISIBLE);
    mk(hd, K_COMBO, IDI_SLOT, PG_DIALOG, 64, 52, 220, 30, "", WS_VISIBLE);
    mk(hd, K_BTN, IDI_IMPORT, PG_DIALOG, 476, 52, 140, 32, LT("gui.ins_import"), WS_VISIBLE);
    mk(hd, K_BTN, IDI_EXPORT, PG_DIALOG, 624, 52, 124, 32, LT("gui.ins_export"), WS_VISIBLE);
    mk(hd, K_ACCENT, IDI_SAVE, PG_DIALOG, 756, 52, 132, 32, LT("gui.ins_save"), WS_VISIBLE);
    for (k = 0; k < INS_T_N; k++) {
        mk(hd, K_SEG, IDI_TOOL0 + k, PG_DIALOG, RX + (k % 4) * 104, 118 + (k / 4) * 36, 98, 30, LT(kTool[k]),
           WS_VISIBLE);
    }
    mk(hd, K_SEG, IDI_GRID, PG_DIALOG, RX + 3 * 104, 154, 98, 30, LT("gui.ins_grid"), WS_VISIBLE);
    mk(hd, K_BTN, IDI_UNDO, PG_DIALOG, RX, 196, 98, 30, LT("gui.ins_undo"), WS_VISIBLE);
    mk(hd, K_BTN, IDI_REDO, PG_DIALOG, RX + 104, 196, 98, 30, LT("gui.ins_redo"), WS_VISIBLE);
    mk(hd, K_BTN, IDI_FLIPH, PG_DIALOG, RX + 208, 196, 98, 30, LT("gui.ins_fliph"), WS_VISIBLE);
    mk(hd, K_BTN, IDI_FLIPV, PG_DIALOG, RX + 312, 196, 98, 30, LT("gui.ins_flipv"), WS_VISIBLE);
    mk(hd, K_BTN, IDI_ROT, PG_DIALOG, RX, 232, 98, 30, LT("gui.ins_rot"), WS_VISIBLE);
    mk(hd, K_BTN, IDI_CLEAR, PG_DIALOG, RX + 104, 232, 98, 30, LT("gui.ins_clear"), WS_VISIBLE);
    mk(hd, K_BTN, IDI_SHL, PG_DIALOG, RX + 208, 232, 47, 30, "\xE2\x86\x90", WS_VISIBLE);
    mk(hd, K_BTN, IDI_SHU, PG_DIALOG, RX + 260, 232, 47, 30, "\xE2\x86\x91", WS_VISIBLE);
    mk(hd, K_BTN, IDI_SHD, PG_DIALOG, RX + 312, 232, 47, 30, "\xE2\x86\x93", WS_VISIBLE);
    mk(hd, K_BTN, IDI_SHR, PG_DIALOG, RX + 364, 232, 47, 30, "\xE2\x86\x92", WS_VISIBLE);
    for (k = 0; k < 3; k++) {
        static const char *const kL[3] = { "R", "G", "B" };
        HWND cb;
        mk(hd, K_STATIC, IDI_R + 100 + k, PG_DIALOG, RX + k * 78, 374, 14, 22, kL[k], WS_VISIBLE);
        cb = mk(hd, K_COMBO, IDI_R + k, PG_DIALOG, RX + 16 + k * 78, 368, 58, 30, "", WS_VISIBLE);
        for (v = 0; v < 64; v++) {
            char t[8];
            _snprintf_s(t, sizeof t, _TRUNCATE, "%u", chan_value(v));
            combo_add(cb, t);
        }
    }
    mk(hd, K_TOGGLE, IDI_OWNPAL, PG_DIALOG, 672, 424, 216, 28, LT("gui.ins_ownpal"), WS_VISIBLE);
    { /* W560: Modus Auto / Logo / Foto (ersetzt den Dithering-Schalter: Foto = Dithering) */
        static const char *const kMode[3] = { "gui.ins_mode_auto", "gui.ins_mode_logo", "gui.ins_mode_photo" };
        for (k = 0; k < 3; k++) {
            mk(hd, K_SEG, IDI_MODE0 + k, PG_DIALOG, 672 + k * 73, 458, 70, 28, LT(kMode[k]), WS_VISIBLE);
        }
    }
    { /* W560: Kontrast / Helligkeit (nur in der Import-Vorschau sichtbar, an Stelle von R/G/B) */
        HWND cc, cb2;
        mk(hd, K_STATIC, IDI_CONL, PG_DIALOG, RX, 374, 86, 22, LT("gui.ins_con"), 0);
        cc = mk(hd, K_COMBO, IDI_CON, PG_DIALOG, RX + 88, 368, 64, 30, "", 0);
        mk(hd, K_STATIC, IDI_BRIL, PG_DIALOG, RX + 166, 374, 96, 22, LT("gui.ins_bri"), 0);
        cb2 = mk(hd, K_COMBO, IDI_BRI, PG_DIALOG, RX + 264, 368, 64, 30, "", 0);
        for (v = -50; v <= 50; v += 10) {
            char t[8];
            _snprintf_s(t, sizeof t, _TRUNCATE, v > 0 ? "+%d" : "%d", v);
            combo_add(cc, t);
            combo_add(cb2, t);
        }
        ComboBox_SetCurSel(cc, 5);
        ComboBox_SetCurSel(cb2, 5);
    }
    mk(hd, K_TOGGLE, IDI_SHARP, PG_DIALOG, 672, 492, 216, 28, LT("gui.ins_sharp"), WS_VISIBLE);
    mk(hd, K_STATIC, IDI_STAT, PG_DIALOG, 12, 554, 452, 66, "", WS_VISIBLE);
    mk(hd, K_ACCENT, IDI_IMP_OK, PG_DIALOG, 476, 590, 140, 32, LT("gui.ins_imp_ok"), 0);
    mk(hd, K_BTN, IDI_IMP_NO, PG_DIALOG, 624, 590, 124, 32, LT("gui.ins_imp_no"), 0);
    mk(hd, K_BTN, IDI_CLOSE, PG_DIALOG, 768, 590, 120, 32, LT("gui.ins_close"), WS_VISIBLE);
    ins_set_checked(IDI_OWNPAL, 1);
    ins_set_checked(IDI_MODE0 + INSIG_MODE_AUTO, 1); /* W560 */
    ins_set_checked(IDI_GRID, g_ins_grid);
    ins_select_tool(INS_T_PEN);
}

/* Beginn (gemeinsam fuer Dialog und Selbsttest): Zustand, Platz 0 laden bzw. leeres Abzeichen. */
static void ins_begin(void)
{
    int s;
    if (!g_ins_undo) {
        g_ins_undo = (insig_t *)calloc(INS_UNDO_N, sizeof(insig_t));
        g_ins_redo = (insig_t *)calloc(INS_UNDO_N, sizeof(insig_t));
    }
    g_ins_nu = g_ins_nr = 0;
    g_ins_dirty = g_ins_imp_on = g_ins_down = 0;
    g_ins_col = 1;
    g_ins_slot = 0;
    insig_hdd_dir(g_ins_hdd, 1024);
    insig_default(&g_ins);
    ins_rescan();
    for (s = 0; s < INSIG_SLOTS && !g_ins_present[s]; s++) {
    }
    if (g_o.shot == 7) {
        ins_demo(&g_ins);
    } else if (s < INSIG_SLOTS) {
        ins_load_slot(s);
    }
    ins_fill_slots();
    ins_sync_rgb();
    ins_imp_buttons();
    if (!g_o.shot && client_running()) {
        ins_status(LT("gui.ins_st_running_open"));
    } else if (g_o.shot == 7 || s >= INSIG_SLOTS) {
        ins_status(LT("gui.ins_st_new"));
    }
}

/* Selbsttest-Zugriff (launcher_gui_test_insig.c, launcher_gui_insig.h) */
insig_t *insig_test_cur(void) { return &g_ins; }
int insig_test_import_on(void) { return g_ins_imp_on; }
void insig_test_cmd(int id) { ins_command(id, 0); }
void insig_test_mouse(int tool, int x0, int y0, int x1, int y1, int col)
{ /* Werkzeugweg wie mit der Maus (Mitte der Zellen) */
    int c = SX(CV_Z * INSIG_W);
    int ax = SX(CV_X) + x0 * c / INSIG_W + c / INSIG_W / 2, ay = SX(CV_Y) + y0 * c / INSIG_H + c / INSIG_H / 2;
    int bx = SX(CV_X) + x1 * c / INSIG_W + c / INSIG_W / 2, by = SX(CV_Y) + y1 * c / INSIG_H + c / INSIG_H / 2;
    g_ins_col = col;
    ins_select_tool(tool);
    ins_mouse(WM_LBUTTONDOWN, ax, ay);
    ins_mouse(WM_MOUSEMOVE, bx, by);
    ins_mouse(WM_LBUTTONUP, bx, by);
}
int insig_test_slot(int s)
{
    g_ins_set++;
    ComboBox_SetCurSel(bctl(g_ins_hd, IDI_SLOT), s);
    g_ins_set--;
    ins_command(IDI_SLOT, CBN_SELCHANGE);
    return g_ins_slot;
}
int insig_test_dirty(void) { return g_ins_dirty; }
const insig_imp_info_t *insig_test_import_info(void) { return &g_ins_imp_info; } /* W560 */
void insig_test_import_set(int mode, int contrast, int bright)
{ /* W560: Regler wie per Klick (Modus-Knopf, Combo-Auswahl) */
    ins_command(IDI_MODE0 + (mode >= 0 && mode < 3 ? mode : 0), 0);
    ComboBox_SetCurSel(bctl(g_ins_hd, IDI_CON), (contrast + 50) / 10);
    ComboBox_SetCurSel(bctl(g_ins_hd, IDI_BRI), (bright + 50) / 10);
    ins_command(IDI_CON, CBN_SELCHANGE);
}

HWND insig_test_open(HWND owner)
{
    static int reg;
    HWND hd;
    int x = 0, y = 0;
    if (!reg) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = ins_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"SbInsignia";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClassW(&wc);
        reg = 1;
    }
    offscreen_pos(&x, &y);
    hd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"SbInsignia", L"", WS_POPUP | WS_CLIPCHILDREN, x, y,
                         SX(INS_W), SX(INS_H), owner, NULL, GetModuleHandleW(NULL), NULL);
    if (!hd) {
        return NULL;
    }
    g_ins_hd = hd;
    ins_build(hd);
    ins_begin();
    return hd;
}

void insig_test_close(void)
{
    if (g_ins_hd) {
        DestroyWindow(g_ins_hd);
        g_ins_hd = NULL;
    }
    free(g_ins_imp_px);
    g_ins_imp_px = NULL;
    g_ins_imp_on = 0;
}

/* Modal ueber dem Launcher. Shot-Modus: offscreen, ohne Aktivierung, Bild sichern und schliessen. */
void insig_dialog_modal(HWND owner)
{
    static int reg;
    HWND hd;
    RECT rc = { 0, 0, 0, 0 };
    MSG msg;
    int ui_mark = g_ui_n, shot = g_o.shot != 0;
    DWORD exs = shot ? (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW) : 0;
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (!reg) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = ins_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"SbInsignia";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClassW(&wc);
        reg = 1;
    }
    g_ins_done = 0;
    rc.right = SX(INS_W);
    rc.bottom = SX(INS_H);
    AdjustWindowRectEx(&rc, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, exs);
    if (shot) {
        offscreen_pos(&x, &y);
    } else if (owner) {
        RECT pr;
        GetWindowRect(owner, &pr);
        x = pr.left + ((pr.right - pr.left) - (rc.right - rc.left)) / 2;
        y = pr.top + ((pr.bottom - pr.top) - (rc.bottom - rc.top)) / 2;
        if (y < 0) {
            y = 0;
        }
    }
    {
        wchar_t title[96];
        u8_to_w(LT("gui.ins_title"), title, 96);
        hd = CreateWindowExW(exs, L"SbInsignia", title, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, x,
                             y, rc.right - rc.left, rc.bottom - rc.top, owner, NULL, GetModuleHandleW(NULL), NULL);
    }
    if (!hd) {
        return;
    }
    g_ins_hd = hd;
    {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    }
    ins_build(hd);
    ins_begin();
    if (shot && strncmp(g_o.state, "import", 6) == 0) {
        /* Import-Vorschau mit erzeugtem Bild (W560: "import" = Foto-Ersatz 160x120, "import_logo" = Logo mit
         * transparentem Grund 200x120; Auto-Modus wie beim echten Import) */
        static uint32_t img[200 * 120];
        int logo = strcmp(g_o.state, "import_logo") == 0, iw = logo ? 200 : 160, ih = 120;
        if (logo) {
            insig_test_logo(img, 0);
        } else {
            insig_test_photo(img);
        }
        free(g_ins_imp_px);
        g_ins_imp_px = (uint32_t *)malloc((size_t)iw * ih * 4);
        if (g_ins_imp_px) {
            memcpy(g_ins_imp_px, img, (size_t)iw * ih * 4);
            g_ins_imp_w = iw;
            g_ins_imp_h = ih;
            g_ins_imp_base = g_ins;
            g_ins_imp_on = 1;
            g_ins_imp_mode = INSIG_MODE_AUTO;
            ins_imp_mode_show();
            ins_imp_buttons();
            ins_imp_recalc();
        }
    }
    if (owner) {
        EnableWindow(owner, FALSE);
    }
    if (shot) {
        if (!is_offscreen(hd)) {
            printf("insig-shot: FEHLER Fenster nicht au" U8_SZ "erhalb des Bildschirms - Abbruch\n");
            g_ins_done = 1;
        } else {
            ShowWindow(hd, SW_SHOWNOACTIVATE);
            SetTimer(hd, 9, 400, NULL);
        }
    } else {
        ShowWindow(hd, SW_SHOW);
    }
    UpdateWindow(hd);
    g_ins_acc = insig_acc_create(); /* W575 */
    while (!g_ins_done && GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (ins_key(&msg)) {
            continue;
        }
        if (IsDialogMessageW(hd, &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_ins_acc) {
        DestroyAcceleratorTable(g_ins_acc);
        g_ins_acc = NULL;
    }
    if (owner) {
        EnableWindow(owner, TRUE);
    }
    DestroyWindow(hd);
    g_ins_hd = NULL;
    free(g_ins_imp_px);
    g_ins_imp_px = NULL;
    g_ins_imp_on = 0;
    g_ui_n = ui_mark;
}
