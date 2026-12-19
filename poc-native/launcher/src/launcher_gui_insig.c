/* launcher_gui_insig.c - W554 INSIGNIA-EDITOR, seit W928 Teil der Hangar-Seite "Insignia" (launcher_gui_hangar_insig.inc,
 * Zeichen-Komponente launcher_insig_ed.c). Hier bleiben die fensterlosen Teile des alten Dialogs:
 *  - Bild-Import ueber WIC: nur PNG/BMP/JPEG/GIF (Kennung vor WIC), Datei <= 32 MB, Seiten <= 8192, Fehler ohne Absturz.
 *  - Export als PNG (Originalgroesse + _x8) oder Rohdatei (*.insignia).
 *  - Tastenkuerzel-Tabelle (W575 AV-070, kein GetKeyState), genutzt von hangar_key.
 *  - Test-CLI --insig-write und der HDD-Ordner von LoC.
 * Grenzen wie im Editor des Spiels: 64x64, 16 Farben, Farbwerte in 8er-Schritten (launcher_insig.h).
 * Quelltext ASCII, Texte aus lang/ (gui.ins_*). Es werden keine Eingaben aufgezeichnet. */
#include "launcher_gui_int.h"
#include "launcher_insig.h"
#include "launcher_insig_ed.h"
#include "launcher_gui_insig.h"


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
    ied_demo(&in);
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
