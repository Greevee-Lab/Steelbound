/* launcher_gui_test_insig.c - W554 INSIGNIA-EDITOR: Selbsttest Abzeichen-Editor (nur Test-/Entwickler-Launcher).
 * Alles im Temp-Ordner (eigene HDD), nie im echten LoC-Datenordner. Faelle: Format/Grenzen/Import-Logik
 * (insig_selftest), Knopf nur LoC > Audio & extras, Werkzeuge + Rueckgaengig, Speichern -> Lesen bitgleich +
 * Signatur 0, Sicherung, Speichern bei laufendem Spiel verweigert, Import aus Test-PNG (Vorschau, Uebernehmen),
 * Export (PNG + x8, Rohdatei), Fuzz-Import kaputter Dateien ohne Absturz, Rohdatei mit fremder Signatur. */
#include "launcher_gui_int.h"
#include "launcher_gui_insig.h"

static int ti_read(const wchar_t *p, uint8_t *buf, size_t cap)
{
    FILE *f = NULL;
    size_t n = 0;
    if (_wfopen_s(&f, p, L"rb") == 0 && f) {
        n = fread(buf, 1, cap, f);
        fclose(f);
        return (int)n;
    }
    return -1;
}

static int ti_write(const wchar_t *p, const uint8_t *buf, size_t n)
{
    FILE *f = NULL;
    if (_wfopen_s(&f, p, L"wb") == 0 && f) {
        size_t w = fwrite(buf, 1, n, f);
        fclose(f);
        return w == n ? 0 : -1;
    }
    return -1;
}

static int ti_exists(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES;
}

static void ti_rmtree(const wchar_t *dir)
{
    wchar_t pat[1100], p[1200];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    _snwprintf_s(pat, 1100, _TRUNCATE, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            _snwprintf_s(p, 1200, _TRUNCATE, L"%s\\%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ti_rmtree(p);
            else DeleteFileW(p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}

/* W560: PNG mit Alpha (32bpp BGRA) fuer den Import-Fall "transparentes Logo" (png_save schreibt nur BGR). */
static int ti_png_bgra(const uint32_t *px, int w, int h, const wchar_t *path)
{
    static const GUID kClsWic = { 0xcacaf262, 0x9370, 0x4615, { 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a } };
    static const GUID kIidWic = { 0xec5ec8a9, 0xc395, 0x4314, { 0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70 } };
    static const GUID kBgra = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0f } };
    static const GUID kPng = { 0x1b7cfaf4, 0x713f, 0x473c, { 0xbb, 0xcd, 0x61, 0x37, 0x42, 0x5f, 0xae, 0xaf } };
    IWICImagingFactory *f = NULL;
    IWICStream *st = NULL;
    IWICBitmapEncoder *enc = NULL;
    IWICBitmapFrameEncode *fr = NULL;
    IPropertyBag2 *props = NULL;
    IWICBitmap *bmp = NULL;
    int rc = 1;
    if (SUCCEEDED(CoCreateInstance(&kClsWic, NULL, CLSCTX_INPROC_SERVER, &kIidWic, (void **)&f)) &&
        SUCCEEDED(IWICImagingFactory_CreateBitmapFromMemory(f, (UINT)w, (UINT)h, &kBgra, (UINT)w * 4, (UINT)(w * h * 4),
                                                            (BYTE *)px, &bmp)) &&
        SUCCEEDED(IWICImagingFactory_CreateStream(f, &st)) &&
        SUCCEEDED(IWICStream_InitializeFromFilename(st, path, GENERIC_WRITE)) &&
        SUCCEEDED(IWICImagingFactory_CreateEncoder(f, &kPng, NULL, &enc)) &&
        SUCCEEDED(IWICBitmapEncoder_Initialize(enc, (IStream *)st, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(enc, &fr, &props)) && SUCCEEDED(IWICBitmapFrameEncode_Initialize(fr, props)) &&
        SUCCEEDED(IWICBitmapFrameEncode_SetSize(fr, (UINT)w, (UINT)h)) &&
        SUCCEEDED(IWICBitmapFrameEncode_WriteSource(fr, (IWICBitmapSource *)bmp, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_Commit(fr)) && SUCCEEDED(IWICBitmapEncoder_Commit(enc))) {
        rc = 0;
    }
    if (props) IPropertyBag2_Release(props);
    if (fr) IWICBitmapFrameEncode_Release(fr);
    if (enc) IWICBitmapEncoder_Release(enc);
    if (st) IWICStream_Release(st);
    if (bmp) IWICBitmap_Release(bmp);
    if (f) IWICImagingFactory_Release(f);
    return rc;
}

#define TI_WHY(...)                                              \
    do {                                                         \
        if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__); \
    } while (0)

/* W573 (Nutzerbefund 28.11.): "Spiel laeuft" nur fuer die eigene sb_ldr.exe. W575 AV-070: Erkennung ueber den benannten
 * Mutex des Clients (sb_client_mutex.h, dieselben Funktionen wie emu_main.c). Stellvertreter: der Test legt die Mutexe
 * fuer zwei Temp-Ordner ("fremd", "eigen") selbst an - kein Kindprozess, keine Prozessliste. */
static void ti_client_running(int *pass, int *fail)
{
    wchar_t tmp[MAX_PATH], root[800], dfor[820], down[820], efor[900], eown[900], nfor[SBCM_NAME_CAP],
        nown[SBCM_NAME_CAP], nalt[SBCM_NAME_CAP], alt[900], *p;
    char why[200] = "", cd0[1024];
    HANDLE hf = NULL, ho = NULL, ha = NULL;
    int b0 = g_save_test_busy;
    GetTempPathW(MAX_PATH, tmp);
    _snwprintf_s(root, 800, _TRUNCATE, L"%ssb_w575_cr_%lu", tmp, GetCurrentProcessId());
    ti_rmtree(root);
    CreateDirectoryW(root, NULL);
    _snwprintf_s(dfor, 820, _TRUNCATE, L"%s\\fremd", root);
    _snwprintf_s(down, 820, _TRUNCATE, L"%s\\Eigen", root);
    CreateDirectoryW(dfor, NULL);
    CreateDirectoryW(down, NULL);
    _snwprintf_s(efor, 900, _TRUNCATE, L"%s\\sb_ldr.exe", dfor);
    _snwprintf_s(eown, 900, _TRUNCATE, L"%s\\sb_ldr.exe", down);
    strcpy_s(cd0, sizeof cd0, g_client_dir);
    g_save_test_busy = -1;
    if (!sbcm_name_exe(efor, nfor, SBCM_NAME_CAP) || !sbcm_name_exe(eown, nown, SBCM_NAME_CAP)) TI_WHY("name");
    if (!why[0] && (wcsncmp(nown, SBCM_ANY L"-", wcslen(SBCM_ANY) + 1) != 0 || wcslen(nown) != wcslen(SBCM_ANY) + 17))
        TI_WHY("name format");
    if (!why[0] && !wcscmp(nfor, nown)) TI_WHY("names equal");
    /* gleicher Ordner anders geschrieben (Gross/klein, '/', Schluss-'\', "..") -> gleicher Name */
    _snwprintf_s(alt, 900, _TRUNCATE, L"%s/fremd/../EIGEN/", root);
    for (p = alt; *p; p++) *p = (wchar_t)towlower(*p);
    if (!why[0] && (!sbcm_name_dir(alt, nalt, SBCM_NAME_CAP) || wcscmp(nalt, nown) != 0)) TI_WHY("normalisation");
    if (!why[0] && client_running_exe(eown)) TI_WHY("own path already running");
    if (!why[0] && !(hf = CreateMutexW(NULL, FALSE, nfor))) TI_WHY("create foreign");
    if (!why[0]) {
        if (client_running_exe(eown)) TI_WHY("foreign client blocks");
        if (!why[0] && !client_running_exe(efor)) TI_WHY("foreign client itself not found");
        if (!why[0]) { /* ueber g_client_dir wie Abzeichen-Editor/Spielstaende */
            if (w_to_u8(down, g_client_dir, (int)sizeof g_client_dir) <= 0) TI_WHY("client dir");
            else if (client_running()) TI_WHY("client_running: foreign client blocks");
        }
    }
    if (!why[0] && !(ho = CreateMutexW(NULL, FALSE, nown))) TI_WHY("create own");
    if (!why[0]) {
        if (!client_running_exe(eown)) TI_WHY("own client not found");
        if (!why[0] && !client_running()) TI_WHY("client_running: own client not found");
    }
    if (ho) { CloseHandle(ho); ho = NULL; }
    if (!why[0] && client_running_exe(eown)) TI_WHY("own client still found after exit");
    /* Client-Ordner unbekannt: jeder Client der Sitzung (Rueckfall-Mutex) */
    if (!why[0] && !(ha = CreateMutexW(NULL, FALSE, SBCM_ANY))) TI_WHY("create any");
    if (!why[0] && (!client_running_exe(NULL) || !client_running_exe(L""))) TI_WHY("unknown dir: any client not found");
    if (ha) CloseHandle(ha);
    if (hf) CloseHandle(hf);
    strcpy_s(g_client_dir, sizeof g_client_dir, cd0);
    g_save_test_busy = b0;
    ti_rmtree(root);
    if (!why[0]) { GT_OK("W573/W575 client_running: mutex of a foreign client folder does not block, own folder does, unknown folder = any client"); }
    else { GT_FAIL("W573/W575 client_running", "%s", why); }
}

void insig_gui_selftest(int *pass, int *fail)
{
    char msg[200], why[240] = "", tmp8[700];
    wchar_t tmp[700], root[800], hdd[820], dir[900], p[1000], q[1000];
    static uint8_t buf[INSIG_FILE + 16], buf2[INSIG_FILE + 16];
    static uint32_t img[96 * 64];
    insig_t *cur, keep, t;
    unsigned char pres[INSIG_SLOTS];
    HWND hd;
    int i, n;
    u8_GetTempPath(tmp8, sizeof tmp8);
    u8_to_w(tmp8, tmp, 700);
    {
        size_t l = wcslen(tmp);
        if (l && (tmp[l - 1] == L'\\' || tmp[l - 1] == L'/')) tmp[l - 1] = 0;
    }
    /* 1 Format, Grenzen, Schreiben mit Sicherung, Import-Rasterung (ohne Fenster) */
    if (insig_selftest(tmp, msg, sizeof msg) == 0) { GT_OK("W554 insignia core: format, limits, save/backup/verify, import"); }
    else { GT_FAIL("W554 insignia core", "%s", msg); }

    /* 2 Knopf nur bei LoC auf Audio & extras */
    {
        int g0 = g_game, ok;
        loctab_set_game(LGAME_LOC);
        ok = ui_visible_on(ui_find(ID_LOC_INSIG), P_TOOLS) && !ui_visible_on(ui_find(ID_LOC_INSIG), P_GFX) &&
             !ui_visible_on(ui_find(ID_LOC_INSIG), P_AUDIO); /* W573: Seite Tools */
        loctab_set_game(LGAME_SB);
        ok = ok && !ui_visible_on(ui_find(ID_LOC_INSIG), P_TOOLS) && !ui_visible_on(ui_find(ID_LOC_INSIG), P_AUDIO);
        loctab_set_game(g0);
        if (ok) { GT_OK("W554 insignia button: LoC > Tools only (W573)"); }
        else { GT_FAIL("W554 insignia button", "%s", "visibility"); }
    }

    /* 3 Dialog mit eigener Test-HDD (Temp) */
    _snwprintf_s(root, 800, _TRUNCATE, L"%s\\sb_w554_gui_%lu", tmp, GetCurrentProcessId());
    ti_rmtree(root);
    CreateDirectoryW(root, NULL);
    _snwprintf_s(hdd, 820, _TRUNCATE, L"%s\\hdd_LOC", root);
    wcscpy_s(g_ins_test_hdd, 1024, hdd);
    g_save_test_busy = 0;
    hd = insig_test_open(g_hwnd);
    if (!hd) {
        GT_FAIL("W554 insignia dialog", "%s", "open");
        g_ins_test_hdd[0] = 0;
        g_save_test_busy = -1;
        return;
    }
    cur = insig_test_cur();
    /* Werkzeuge: Linie, Rechteck, Fuellen, Ellipse, Pipette, Stift, Radierer + Rueckgaengig/Wiederholen */
    insig_test_mouse(INS_T_LINE, 2, 2, 20, 2, 3);
    if (cur->idx[2 * 64 + 2] != 3 || cur->idx[2 * 64 + 20] != 3 || cur->idx[2 * 64 + 21] != 0) TI_WHY("line");
    insig_test_mouse(INS_T_RECT, 10, 10, 30, 30, 5);
    if (cur->idx[10 * 64 + 20] != 5 || cur->idx[30 * 64 + 30] != 5 || cur->idx[20 * 64 + 20] != 0) TI_WHY("rect");
    insig_test_mouse(INS_T_FILL, 20, 20, 20, 20, 7);
    if (cur->idx[20 * 64 + 20] != 7 || cur->idx[11 * 64 + 11] != 7 || cur->idx[40 * 64 + 40] != 0) TI_WHY("fill");
    insig_test_mouse(INS_T_ELLI, 34, 34, 60, 50, 2);
    for (i = 0, n = 0; i < 64 * 64; i++) n += cur->idx[i] == 2;
    if (n < 40 || cur->idx[42 * 64 + 47] != 0) TI_WHY("ellipse %d", n);
    insig_test_mouse(INS_T_PICK, 20, 20, 20, 20, 1); /* nimmt Farbe 7 auf, danach Stift */
    insig_test_mouse(INS_T_PEN, 50, 5, 55, 5, 7);
    if (cur->idx[5 * 64 + 53] != 7) TI_WHY("pen");
    insig_test_mouse(INS_T_ERASE, 50, 5, 51, 5, 7);
    if (cur->idx[5 * 64 + 50] != 0 || cur->idx[5 * 64 + 53] != 7) TI_WHY("eraser");
    keep = *cur;
    insig_test_cmd(IDI_UNDO);
    if (cur->idx[5 * 64 + 50] != 7) TI_WHY("undo");
    insig_test_cmd(IDI_REDO);
    if (memcmp(cur, &keep, sizeof keep) != 0) TI_WHY("redo");
    insig_test_cmd(IDI_FLIPH);
    if (cur->idx[2 * 64 + 61] != 3) TI_WHY("flip h");
    insig_test_cmd(IDI_FLIPH);
    insig_test_cmd(IDI_ROT);
    insig_test_cmd(IDI_ROT);
    insig_test_cmd(IDI_ROT);
    insig_test_cmd(IDI_ROT);
    insig_test_cmd(IDI_SHR);
    insig_test_cmd(IDI_SHL);
    if (memcmp(cur, &keep, sizeof keep) != 0) TI_WHY("rotate/shift round trip");
    if (!why[0]) { GT_OK("W554 insignia tools: line/rect/fill/ellipse/picker/pen/eraser, undo/redo, mirror/rotate/shift"); }
    else { GT_FAIL("W554 insignia tools", "%s", why); }

    /* 4 Speichern -> Lesen bitgleich, Signatur 0, Sicherung, laufendes Spiel */
    why[0] = 0;
    insig_test_slot(3);
    if (insig_gui_save() != 0) TI_WHY("save: %s", g_ins_last_status ? g_ins_last_status : "?");
    if (!insig_find_dir(hdd, 3, dir, 900)) TI_WHY("dir");
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\INSIGNIA03(EMBLEM)", dir);
    n = ti_read(p, buf, sizeof buf);
    insig_build(cur, buf2);
    if (n != (int)INSIG_FILE || memcmp(buf, buf2, INSIG_FILE) != 0) TI_WHY("file bytes (%d)", n);
    for (i = 4; i < 24; i++) if (buf[i]) TI_WHY("signature byte %d", i);
    if (insig_parse(buf, (size_t)n, &t, 1) != INSIG_OK || memcmp(&t, cur, sizeof t) != 0) TI_WHY("read back");
    if (insig_scan(hdd, pres) != 1 || !pres[3] || insig_test_dirty()) TI_WHY("scan/dirty");
    insig_test_mouse(INS_T_PEN, 1, 60, 1, 60, 4);
    if (insig_gui_save() != 0) TI_WHY("save 2");
    _snwprintf_s(q, 1000, _TRUNCATE, L"%s\\_backup", hdd);
    if (!ti_exists(q)) TI_WHY("no backup folder");
    { /* Sicherung = Datei vor dem 2. Speichern */
        wchar_t pat[1100];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        int found = 0;
        _snwprintf_s(pat, 1100, _TRUNCATE, L"%s\\insignia-*", q);
        h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            wchar_t b2[1300];
            const wchar_t *leaf = wcsrchr(dir, L'\\');
            _snwprintf_s(b2, 1300, _TRUNCATE, L"%s\\%s\\%s\\INSIGNIA03(EMBLEM)", q, fd.cFileName, leaf ? leaf + 1 : L"");
            found = ti_read(b2, buf2, sizeof buf2) == (int)INSIG_FILE && memcmp(buf2, buf, INSIG_FILE) == 0;
            FindClose(h);
        }
        if (!found) TI_WHY("backup content");
    }
    /* laufendes Spiel: verweigert, Datei unveraendert */
    n = ti_read(p, buf, sizeof buf);
    insig_test_mouse(INS_T_PEN, 2, 60, 2, 60, 4);
    g_save_test_busy = 1;
    if (insig_gui_save() != 2 || !g_ins_last_status || strcmp(g_ins_last_status, LT("gui.ins_st_running")) != 0)
        TI_WHY("running: not refused");
    g_save_test_busy = 0;
    if (ti_read(p, buf2, sizeof buf2) != n || memcmp(buf, buf2, (size_t)n) != 0) TI_WHY("running: file changed");
    if (!why[0]) { GT_OK("W554 insignia save: read-write-read identical, signature 0, backup, refused while game runs"); }
    else { GT_FAIL("W554 insignia save", "%s", why); }

    /* 5 Import aus Test-PNG (96x64, links rot, rechts weiss, Mitte transparent nicht moeglich bei BGR) */
    why[0] = 0;
    for (i = 0; i < 96 * 64; i++) img[i] = (i % 96) < 48 ? 0xFFE00000u : 0xFFFFFFFFu;
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\test.png", root);
    {
        char p8[1100];
        w_to_u8(p, p8, sizeof p8);
        if (png_save(img, 96, 64, p8) != 0) TI_WHY("png_save");
    }
    keep = *cur;
    if (insig_import_path(p) != 0 || !insig_test_import_on()) TI_WHY("import start");
    if (memcmp(cur, &keep, sizeof keep) != 0) TI_WHY("preview changed the insignia");
    insig_test_cmd(IDI_IMP_OK);
    if (insig_test_import_on()) TI_WHY("still preview");
    /* 96x64 -> 64x43, Rand oben 10 Zeilen Grund */
    if (cur->idx[5 * 64 + 10] != 0 || cur->idx[60 * 64 + 10] != 0) TI_WHY("letterbox");
    if (cur->pal[cur->idx[32 * 64 + 5]] != 0xFFE00000u || cur->pal[cur->idx[32 * 64 + 60]] != 0xFFFFFFFFu) TI_WHY("colours");
    if (!insig_valid(cur)) TI_WHY("limits");
    insig_test_cmd(IDI_UNDO);
    if (memcmp(cur, &keep, sizeof keep) != 0) TI_WHY("undo import");
    insig_test_cmd(IDI_REDO);
    /* Verwerfen aendert nichts */
    keep = *cur;
    insig_import_path(p);
    insig_test_cmd(IDI_IMP_NO);
    if (insig_test_import_on() || memcmp(cur, &keep, sizeof keep) != 0) TI_WHY("discard");
    if (!why[0]) { GT_OK("W554 insignia import: test PNG -> preview -> apply (aspect kept, game limits), discard, undo"); }
    else { GT_FAIL("W554 insignia import", "%s", why); }

    /* 6 Export: PNG + x8, Rohdatei */
    why[0] = 0;
    {
        uint32_t *px = NULL, argb[INSIG_PX];
        int w = 0, h = 0;
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\out.png", root);
        _snwprintf_s(q, 1000, _TRUNCATE, L"%s\\out_x8.png", root);
        if (insig_export_path(p, cur) != 0 || !ti_exists(q)) TI_WHY("export png");
        insig_argb(cur, argb);
        if (insig_decode_file(p, 1, &px, &w, &h) != 0 || w != 64 || h != 64) TI_WHY("export decode %dx%d", w, h);
        else {
            for (i = 0; i < INSIG_PX; i++) if ((px[i] & 0xFFFFFFu) != (argb[i] & 0xFFFFFFu)) { TI_WHY("export pixel %d", i); break; }
        }
        free(px);
        px = NULL;
        if (insig_decode_file(q, 1, &px, &w, &h) != 0 || w != 64 || h != 64) TI_WHY("x8 decode");
        free(px);
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\out.insignia", root);
        if (insig_export_path(p, cur) != 0 || insig_read_raw(p, &t) != INSIG_OK || memcmp(&t, cur, sizeof t) != 0)
            TI_WHY("raw export");
    }
    if (!why[0]) { GT_OK("W554 insignia export: PNG original + x8 (pixels = game colours), raw file"); }
    else { GT_FAIL("W554 insignia export", "%s", why); }

    /* 7 Fuzz-Import: kaputte/abgeschnittene/fremde Dateien ohne Absturz, Ergebnis immer <= 64x64 */
    why[0] = 0;
    {
        static uint8_t png[64 * 1024], mut[64 * 1024];
        wchar_t src[1000], fz[1000];
        int pn, k, oks = 0;
        unsigned s = 0x5554u;
        _snwprintf_s(src, 1000, _TRUNCATE, L"%s\\test.png", root);
        _snwprintf_s(fz, 1000, _TRUNCATE, L"%s\\fuzz.bin", root);
        pn = ti_read(src, png, sizeof png);
        if (pn <= 0) TI_WHY("fuzz source");
        for (k = 0; k < 400 && pn > 0; k++) {
            uint32_t *px = NULL;
            int w = 0, h = 0, len = pn, j, rc;
            memcpy(mut, png, (size_t)pn);
            if (k % 4 == 1) { /* abschneiden */
                s = s * 1103515245u + 12345u;
                len = 1 + (int)((s >> 8) % (unsigned)pn);
            } else if (k % 4 == 2) { /* zufaellige Bytes mit gueltiger Kennung */
                for (j = 8; j < pn; j++) { s = s * 1103515245u + 12345u; mut[j] = (uint8_t)(s >> 16); }
            } else { /* einzelne Bytes kippen (auch IHDR-Groessen) */
                for (j = 0; j < 1 + k % 16; j++) {
                    s = s * 1103515245u + 12345u;
                    mut[8 + (s >> 8) % (unsigned)(pn - 8)] ^= (uint8_t)(1u << ((s >> 4) & 7));
                }
            }
            if (k == 3) { /* BMP-Kopf mit absurder Groesse */
                memset(mut, 0, 64);
                mut[0] = 'B'; mut[1] = 'M';
                mut[14] = 40; mut[18] = 0xFF; mut[19] = 0xFF; mut[20] = 0xFF; mut[21] = 0x7F;
                mut[22] = 0xFF; mut[23] = 0xFF; mut[24] = 0xFF; mut[25] = 0x7F; mut[26] = 1; mut[28] = 32;
                len = 64;
            }
            if (k == 7) { /* fremde Kennung (z. B. EXE) */
                mut[0] = 'M'; mut[1] = 'Z';
            }
            ti_write(fz, mut, (size_t)len);
            rc = insig_decode_file(fz, k & 1, &px, &w, &h);
            if (rc == 0) {
                oks++;
                if (w < 1 || h < 1 || w > 64 || h > 64) TI_WHY("fuzz %d size %dx%d", k, w, h);
            } else if (px) {
                TI_WHY("fuzz %d leak", k);
            }
            free(px);
            if ((k == 3 || k == 7) && rc == 0) TI_WHY("fuzz %d accepted", k);
        }
        /* Dialogweg: kaputte Datei -> Meldung, keine Vorschau */
        memset(mut, 0x41, 512);
        ti_write(fz, mut, 512);
        if (insig_import_path(fz) == 0 || insig_test_import_on()) TI_WHY("dialog accepted garbage");
        _snprintf_s(msg, sizeof msg, _TRUNCATE, "W554 insignia fuzz import: 400 broken files, no crash (%d decodable, all <= 64x64)", oks);
    }
    if (!why[0]) { GT_OK(msg); }
    else { GT_FAIL("W554 insignia fuzz import", "%s", why); }

    /* 8 Rohdatei mit fremder Signatur (z. B. von einer Xbox): Import, Speichern signiert neu (0) */
    why[0] = 0;
    insig_build(cur, buf);
    for (i = 4; i < 24; i++) buf[i] = (uint8_t)(0xA0 + i);
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\xbox.insignia", root);
    ti_write(p, buf, INSIG_FILE);
    if (insig_import_path(p) != 0 || strcmp(g_ins_last_status, LT("gui.ins_st_rawsig")) != 0) TI_WHY("raw import");
    insig_test_slot(9);
    if (insig_gui_save() != 0 || !insig_find_dir(hdd, 9, dir, 900)) TI_WHY("raw save");
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\INSIGNIA09(EMBLEM)", dir);
    n = ti_read(p, buf2, sizeof buf2);
    if (n != (int)INSIG_FILE) TI_WHY("raw file size");
    for (i = 4; i < 24; i++) if (buf2[i]) { TI_WHY("raw not re-signed"); break; }
    if (!why[0]) { GT_OK("W554 insignia raw: foreign signature imported, saved re-signed (0)"); }
    else { GT_FAIL("W554 insignia raw", "%s", why); }

    /* 9 W560: transparentes Logo (PNG mit Alpha) -> zugeschnitten, Grund = Index 0, Logo-Modus, scharf */
    why[0] = 0;
    {
        static uint32_t lg[200 * 120];
        const insig_imp_info_t *inf = insig_test_import_info();
        uint32_t bg0 = cur->pal[0];
        if (insig_import_selftest(0, msg, sizeof msg) != 0) TI_WHY("core: %s", msg);
        insig_test_logo(lg, 0);
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\logo_alpha.png", root);
        if (ti_png_bgra(lg, 200, 120, p) != 0) TI_WHY("png bgra");
        if (insig_import_path(p) != 0 || !insig_test_import_on()) TI_WHY("import start");
        if (inf->bg != INSIG_BG_ALPHA || inf->mode != INSIG_MODE_LOGO) TI_WHY("dialog: bg %d mode %d", inf->bg, inf->mode);
        if (inf->cw < 60 || inf->cw > 82 || inf->ch < 45 || inf->ch > 62) TI_WHY("dialog: crop %dx%d", inf->cw, inf->ch);
        if (!g_ins_last_status || !strstr(g_ins_last_status, LT("gui.ins_m_autologo"))) TI_WHY("status");
        insig_test_cmd(IDI_IMP_OK);
        if (cur->pal[0] != bg0 || cur->idx[3 * 64 + 32] != 0 || cur->idx[10 * 64 + 0] == 0 || !insig_valid(cur))
            TI_WHY("applied: letterbox/BG/limits");
    }
    if (!why[0]) { GT_OK("W560 insignia import logo: transparent PNG -> trimmed, background = index 0, logo mode (strong colours, sharp)"); }
    else { GT_FAIL("W560 insignia import logo", "%s", why); }

    /* 10 W560: Foto-Ersatz -> Foto-Modus (Dithering, viele Farben), Regler und Modus wirken live */
    why[0] = 0;
    {
        static uint32_t ph[160 * 120];
        const insig_imp_info_t *inf = insig_test_import_info();
        insig_t k1;
        if (insig_import_selftest(1, msg, sizeof msg) != 0) TI_WHY("core: %s", msg);
        insig_test_photo(ph);
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\photo.png", root);
        {
            char p8[1100];
            w_to_u8(p, p8, sizeof p8);
            if (png_save(ph, 160, 120, p8) != 0) TI_WHY("png_save");
        }
        keep = *cur;
        if (insig_import_path(p) != 0 || !insig_test_import_on()) TI_WHY("import start");
        if (inf->bg != INSIG_BG_NONE || inf->mode != INSIG_MODE_PHOTO || inf->cw != 160) TI_WHY("dialog: bg %d mode %d w %d", inf->bg, inf->mode, inf->cw);
        if (!g_ins_last_status || !strstr(g_ins_last_status, LT("gui.ins_m_autophoto"))) TI_WHY("status");
        insig_test_import_set(INSIG_MODE_AUTO, 20, 40);
        insig_test_cmd(IDI_IMP_OK);
        k1 = *cur;
        insig_test_cmd(IDI_UNDO);
        if (memcmp(cur, &keep, sizeof keep) != 0) TI_WHY("undo");
        insig_import_path(p);
        insig_test_import_set(INSIG_MODE_LOGO, 0, 0);
        if (inf->mode != INSIG_MODE_LOGO) TI_WHY("forced logo");
        insig_test_cmd(IDI_IMP_OK);
        if (memcmp(&k1, cur, sizeof k1) == 0) TI_WHY("sliders/mode without effect");
        if (!insig_valid(cur) || !insig_valid(&k1)) TI_WHY("limits");
        insig_test_cmd(IDI_UNDO);
    }
    if (!why[0]) { GT_OK("W560 insignia import photo: gradient -> photo mode (dithering), contrast/brightness + mode switch live, undo"); }
    else { GT_FAIL("W560 insignia import photo", "%s", why); }

    /* W575 AV-070: Tastenkuerzel als Tabelle (kein GetKeyState). Eintraege pruefen, synthetische WM_KEYDOWN nur ueber
     * TranslateAcceleratorW an den eigenen (unsichtbaren) Dialog, WM_COMMAND aus der Tabelle wirkt wie ein Klick. */
    why[0] = 0;
    {
        HACCEL ha = insig_acc_create();
        ACCEL ac[64];
        int na = ha ? CopyAcceleratorTableW(ha, ac, 64) : 0, k, f = 0, bad = 0;
        insig_t keep;
        MSG km;
        for (k = 0; k < na; k++) {
            f |= (ac[k].key == 'Z' && ac[k].fVirt == (FVIRTKEY | FCONTROL) && ac[k].cmd == IDI_UNDO) ? 1 : 0;
            f |= (ac[k].key == 'Z' && ac[k].fVirt == (FVIRTKEY | FCONTROL | FSHIFT) && ac[k].cmd == IDI_UNDO) ? 2 : 0;
            f |= (ac[k].key == 'S' && ac[k].fVirt == (FVIRTKEY | FCONTROL) && ac[k].cmd == IDI_SAVE) ? 4 : 0;
            f |= (ac[k].key == 'P' && ac[k].fVirt == FVIRTKEY && ac[k].cmd == IDI_TOOL0 + INS_T_PEN) ? 8 : 0;
            f |= (ac[k].key == 'P' && ac[k].fVirt == (FVIRTKEY | FSHIFT) && ac[k].cmd == IDI_TOOL0 + INS_T_PEN) ? 16 : 0;
            f |= (ac[k].key == '8' && ac[k].fVirt == FVIRTKEY && ac[k].cmd == IDI_ACOL0 + 7) ? 32 : 0;
            f |= (ac[k].key == VK_DOWN && ac[k].fVirt == FVIRTKEY && ac[k].cmd == IDI_SHD) ? 64 : 0;
            bad += (ac[k].fVirt & FCONTROL) && ac[k].key != 'Z' && ac[k].key != 'Y' && ac[k].key != 'S';
        }
        if (na != 46 || f != 127 || bad) TI_WHY("table: %d entries, mask %d, ctrl+other %d", na, f, bad);
        if (ha) DestroyAcceleratorTable(ha);
        keep = *insig_test_cur();
        insig_test_mouse(INS_T_PEN, 5, 62, 6, 62, 4);
        if (!why[0] && memcmp(insig_test_cur(), &keep, sizeof keep) == 0) TI_WHY("stroke without effect");
        memset(&km, 0, sizeof km);
        km.hwnd = hd;
        km.message = WM_KEYDOWN;
        km.wParam = 'Z'; /* ohne Strg: kein Eintrag -> nichts */
        ha = insig_acc_create();
        if (!why[0] && ha && TranslateAcceleratorW(hd, ha, &km)) TI_WHY("Z without Ctrl translated");
        km.wParam = '3';
        if (!why[0] && ha && !TranslateAcceleratorW(hd, ha, &km)) TI_WHY("3 not translated");
        if (ha) DestroyAcceleratorTable(ha);
        if (!why[0] && memcmp(insig_test_cur(), &keep, sizeof keep) == 0) TI_WHY("key changed the image");
        SendMessageW(hd, WM_COMMAND, MAKEWPARAM(IDI_UNDO, 1), 0); /* wie Strg+Z aus der Tabelle */
        if (!why[0] && memcmp(insig_test_cur(), &keep, sizeof keep) != 0) TI_WHY("accelerator undo without effect");
    }
    if (!why[0]) { GT_OK("W575 insignia keys: accelerator table (no GetKeyState), Ctrl+Z/Y/S, tools, 1..8, undo via table"); }
    else { GT_FAIL("W575 insignia keys", "%s", why); }

    insig_test_close();
    g_save_test_busy = -1;
    g_ins_test_hdd[0] = 0;
    ti_rmtree(root);
    ti_client_running(pass, fail);
}
