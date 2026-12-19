/* launcher_gui_test_insig.c - W554 INSIGNIA-EDITOR: Selbsttest Abzeichen-Editor (nur Test-/Entwickler-Launcher).
 * Alles im Temp-Ordner (eigene HDD), nie im echten LoC-Datenordner. Faelle: Format/Grenzen/Import-Logik
 * (insig_selftest), Knopf nur LoC > Tools, Werkzeuge + Rueckgaengig, Speichern -> Lesen bitgleich +
 * Signatur 0, Sicherung, Speichern bei laufendem Spiel verweigert, Import aus Test-PNG (Vorschau, Uebernehmen),
 * Export (PNG + x8, Rohdatei), Fuzz-Import kaputter Dateien ohne Absturz, Rohdatei mit fremder Signatur.
 * W928: alle Faelle laufen auf der Hangar-Seite "Insignia" (echtes Fenster ausserhalb des Bildschirms, Maus ueber
 * Fensternachrichten, Tasten ueber die Tabelle); neu: Tools -> Seite, Raster/beschaedigte Datei, Platz-Aktionen mit
 * Rueckgaengig (bytegleich), Rueckfrage bei ungespeicherten Aenderungen, Pack-Export/-Import (Rundreise bytegleich,
 * freie Plaetze, Ueberschreiben nur mit Bestaetigung + Undo, boesartige Packs). */
#include "launcher_gui_int.h"
#include "launcher_gui_insig.h"
#include "launcher_gui_hangar_hx.h"
#include "launcher_insig_pack.h"
#include "launcher_modlib.h"

int hangar_test_close(void);
int hangar_test_hit(int id, int arg, RECT *r, int *en);
int hangar_test_tip_covered(int *first);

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
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { /* Junction/Link: nur den Eintrag, nie hinein */
                if (!RemoveDirectoryW(p)) DeleteFileW(p);
            } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ti_rmtree(p);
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

/* ------------------------------------------------------------------ W928 HANGAR-INSIGNIA: neue Faelle */

static long tw_bytes(const wchar_t *hdd, int s, uint8_t *buf)
{
    return insig_slot_bytes(hdd, s, buf, INSIG_RAW_MAX);
}

static int tw_same(const wchar_t *hdd, int s, const uint8_t *want, long n)
{
    static uint8_t b[INSIG_RAW_MAX + 1];
    const long l = tw_bytes(hdd, s, b);
    return n < 0 ? l == -1 : (l == n && memcmp(b, want, (size_t)n) == 0);
}

int hangar_test_reveal(int id, int arg);
static int tw_hit(int id, int arg, int *en) /* Treffer im aktuellen Bild (vorher neu zeichnen; W936: bei Bedarf ins Bild rollen) */
{
    insig_test_rescan();
    hangar_test_reveal(id, arg);
    return hangar_test_hit(id, arg, NULL, en);
}

/* Aufruf aus insig_gui_selftest: Seite offen (hd), Test-HDD hdd mit Plaetzen 3 und 9, Editor geaendert. */
static void w928_insig_cases(int *pass, int *fail, HWND hd, const wchar_t *hdd, const wchar_t *root)
{
    static uint8_t A[INSIG_RAW_MAX + 1], B[INSIG_RAW_MAX + 1], J[INSIG_RAW_MAX + 1], x1[INSIG_FILE];
    char why[300] = "", msg[200];
    const int lv0 = g_hg_test_leave, cf0 = g_hg_test_confirm;
    wchar_t p[1000], pk[1000];
    insig_t keep;
    long la, lb, lj;
    int en = -1, st0;
    (void)hd;

    /* a) Rueckfrage bei ungespeicherten Aenderungen: Platzwechsel, Seitenwechsel, Schliessen; Speichern bzw. Verwerfen */
    g_hg_test_leave = -1;
    insig_test_mouse(INS_T_PEN, 30, 30, 33, 30, 5);
    if (!insig_test_dirty()) TI_WHY("not dirty");
    if (!why[0] && (insig_test_click(HX_I_SLOT, 3), insig_test_state(5, 0) != 3 || insig_test_state(0, 0) != 9))
        TI_WHY("slot switch without question");
    insig_test_click(HX_D_CANCEL, 0);
    if (!why[0] && (insig_test_state(5, 0) != 0 || insig_test_state(0, 0) != 9 || !insig_test_dirty())) TI_WHY("cancel");
    if (!why[0] && (insig_test_click(HX_NAV, 0), insig_test_state(5, 0) != 3 || insig_test_state(8, 0) != HANGAR_TAB_INSIG))
        TI_WHY("tab switch without question");
    insig_test_click(HX_D_CANCEL, 0);
    if (!why[0] && (hangar_test_close() != 0 || insig_test_state(5, 0) != 3)) TI_WHY("close without question");
    insig_test_click(HX_D_CANCEL, 0);
    keep = *insig_test_cur();
    insig_test_click(HX_I_SLOT, 3);
    insig_test_click(HX_D_OK, 0); /* "Save to slot 09", dann weiter zu Platz 3 */
    insig_build(&keep, x1);
    if (!why[0] && (!tw_same(hdd, 9, x1, INSIG_FILE) || insig_test_state(0, 0) != 3 || insig_test_dirty()))
        TI_WHY("save from question (slot %d)", insig_test_state(0, 0));
    la = tw_bytes(hdd, 3, A);
    insig_test_mouse(INS_T_PEN, 1, 1, 9, 1, 2);
    g_hg_test_leave = 1; /* verwerfen */
    insig_test_click(HX_I_SLOT, 9);
    if (!why[0] && (insig_test_state(0, 0) != 9 || insig_test_dirty() || !tw_same(hdd, 3, A, la))) TI_WHY("discard");
    g_hg_test_leave = -1;
    if (!why[0]) { GT_OK("W928 insignia leave: unsaved changes ask on slot/tab switch and close; save writes the slot, discard keeps the file"); }
    else { GT_FAIL("W928 insignia leave", "%s", why); }

    /* b) Tools > Insignia editor oeffnet den Hangar auf der Seite Insignia */
    why[0] = 0;
    insig_test_click(HX_NAV, 0);
    if (insig_test_state(8, 0) != 0) TI_WHY("nav to pilots");
    on_command(ID_LOC_INSIG, BN_CLICKED);
    if (!why[0] && insig_test_state(8, 0) != HANGAR_TAB_INSIG) TI_WHY("tools did not open the page (%d)", insig_test_state(8, 0));
    if (!why[0] && (!tw_hit(HX_NAV, HANGAR_TAB_INSIG, NULL) || !tw_hit(HX_I_CANVAS, 0, NULL)))
        TI_WHY("page hits");
    if (!why[0]) { GT_OK("W928 insignia tools entry: LoC > Tools > Insignia editor opens Hangar > Insignia"); }
    else { GT_FAIL("W928 insignia tools entry", "%s", why); }

    /* c) Raster: 100 Plaetze, Haken nur bei belegten, beschaedigte Datei erkannt, Leeren nur mit Bestaetigung + Undo */
    why[0] = 0;
    if (!tw_hit(HX_I_SLOT, 0, NULL) || !tw_hit(HX_I_MARK, 3, NULL) || tw_hit(HX_I_MARK, 4, NULL))
        TI_WHY("grid hits");
    {
        insig_t t;
        char err[64];
        wchar_t bk[900], dir[900];
        insig_default(&t);
        if (insig_save(hdd, 5, &t, bk, 900, err, sizeof err) != 0 || !insig_find_dir(hdd, 5, dir, 900)) TI_WHY("slot 5");
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\INSIGNIA05(EMBLEM)", dir);
        memset(J, 0x5A, 300);
        ti_write(p, J, 300);
        lj = tw_bytes(hdd, 5, J);
    }
    insig_test_rescan();
    if (!why[0] && (insig_test_state(1, 5) != 1 || insig_test_state(2, 5) != 1)) TI_WHY("damaged not detected");
    insig_test_click(HX_I_SLOT, 5);
    if (!why[0] && (!g_ins_last_status || strcmp(g_ins_last_status, LT("gui.ins_st_badfile")) != 0)) TI_WHY("damaged status");
    if (!why[0] && (!tw_hit(HX_I_CLEARSLOT, 0, &en) || !en)) TI_WHY("clear offered for damaged");
    st0 = insig_test_state(3, 0);
    g_hg_test_confirm = 0;
    insig_test_click(HX_I_CLEARSLOT, 0);
    if (!why[0] && (!tw_same(hdd, 5, J, lj) || insig_test_state(3, 0) != st0)) TI_WHY("cleared without confirmation");
    g_hg_test_confirm = 1;
    insig_test_click(HX_I_CLEARSLOT, 0);
    if (!why[0] && (tw_bytes(hdd, 5, B) != -1 || insig_test_state(1, 5) != 0 || insig_test_state(3, 0) != st0 + 1)) TI_WHY("clear");
    insig_test_click(HX_I_SLOTUNDO, 0);
    if (!why[0] && (!tw_same(hdd, 5, J, lj) || insig_test_state(2, 5) != 1)) TI_WHY("undo clear (damaged bytes)");
    insig_test_click(HX_I_CLEARSLOT, 0); /* wieder weg (fuer die folgenden Faelle) */
    if (!why[0] && insig_test_state(1, 5) != 0) TI_WHY("clear 2");
    if (!why[0]) { GT_OK("W928 insignia grid: 100 slots, ticks only on saved, damaged file shown, clear only after confirmation, undo restores bytes"); }
    else { GT_FAIL("W928 insignia grid", "%s", why); }

    /* d) Platz-Aktionen: kopieren, tauschen, verschieben, ueberschreiben nur mit Bestaetigung - Undo bytegleich */
    why[0] = 0;
    insig_test_click(HX_I_SLOT, 3);
    la = tw_bytes(hdd, 3, A);
    lb = tw_bytes(hdd, 9, B);
    if (la != (long)INSIG_FILE || lb != (long)INSIG_FILE || memcmp(A, B, INSIG_FILE) == 0) TI_WHY("setup %ld %ld", la, lb);
    { /* 18.12. Nutzer: Copy to / Swap with gingen per Mausklick nicht auf - kein Bedienelement darf unter einer Tooltip-Flaeche liegen */
        int fid = -1, nc = hangar_test_tip_covered(&fid);
        if (!why[0] && nc) TI_WHY("%d control(s) covered by a tooltip area (first id %d)", nc, fid);
    }
    if (!why[0] && (!insig_test_dd(HX_I_COPY, 0, 21) || !tw_same(hdd, 20, A, la) || insig_test_state(0, 0) != 3)) TI_WHY("copy 3 -> 20");
    if (!why[0] && (!insig_test_dd(HX_I_SWAP, 0, 10) || !tw_same(hdd, 3, B, lb) || !tw_same(hdd, 9, A, la) || insig_test_state(0, 0) != 9))
        TI_WHY("swap 3 <-> 9");
    if (!why[0] && (!insig_test_dd(HX_I_SWAP, 0, 31) || !tw_same(hdd, 30, A, la) || !tw_same(hdd, 9, NULL, -1) || insig_test_state(0, 0) != 30))
        TI_WHY("move 9 -> 30");
    insig_test_click(HX_I_SLOTUNDO, 0);
    if (!why[0] && (!tw_same(hdd, 9, A, la) || !tw_same(hdd, 30, NULL, -1))) TI_WHY("undo move");
    insig_test_click(HX_I_SLOTUNDO, 0);
    if (!why[0] && (!tw_same(hdd, 3, A, la) || !tw_same(hdd, 9, B, lb))) TI_WHY("undo swap");
    insig_test_click(HX_I_SLOTUNDO, 0);
    if (!why[0] && !tw_same(hdd, 20, NULL, -1)) TI_WHY("undo copy");
    insig_test_click(HX_I_SLOT, 3);
    g_hg_test_confirm = 0;
    insig_test_dd(HX_I_COPY, 0, 10);
    if (!why[0] && !tw_same(hdd, 9, B, lb)) TI_WHY("overwrite without confirmation");
    g_hg_test_confirm = 1;
    insig_test_dd(HX_I_COPY, 0, 10);
    if (!why[0] && !tw_same(hdd, 9, A, la)) TI_WHY("overwrite after confirmation");
    insig_test_click(HX_I_SLOTUNDO, 0);
    if (!why[0] && !tw_same(hdd, 9, B, lb)) TI_WHY("undo overwrite");
    insig_test_mouse(INS_T_PEN, 2, 2, 2, 2, 4);
    if (!why[0] && (!tw_hit(HX_I_COPY, 0, &en) || en)) TI_WHY("slot actions while unsaved");
    insig_test_click(HX_I_REVERT, 0);
    if (!why[0] && (insig_test_dirty() || !tw_same(hdd, 3, A, la))) TI_WHY("revert");
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\_backup", hdd);
    if (!why[0] && !ti_exists(p)) TI_WHY("backups");
    if (!why[0]) { GT_OK("W928 insignia slot actions: copy/swap/move, overwrite only after confirmation, each undo restores the exact bytes"); }
    else { GT_FAIL("W928 insignia slot actions", "%s", why); }

    /* d2) Nachtrag 1 (W931 KANN 4): Verlauf voll (8 Schritte), dann scheitert ein Schritt beim Anlegen (Platz-Datei
     * groesser als INSIG_RAW_MAX) -> kein Schritt verworfen, alle 8 Undo stellen bytegleich her */
    why[0] = 0;
    {
        const int kSteps = 8; /* INS_STEPS */
        int k;
        insig_t t;
        char err[64];
        wchar_t bk[900], dir[900];
        insig_test_click(HX_I_SLOT, 3);
        for (k = 0; k <= kSteps && !why[0]; k++)
            if (!insig_test_dd(HX_I_COPY, 0, 61 + k) || !tw_same(hdd, 60 + k, A, la)) TI_WHY("copy 3 -> %d", 60 + k);
        if (!why[0] && insig_test_state(3, 0) != kSteps) TI_WHY("history %d", insig_test_state(3, 0));
        insig_default(&t);
        if (!why[0] && (insig_save(hdd, 11, &t, bk, 900, err, sizeof err) != 0 || !insig_find_dir(hdd, 11, dir, 900))) TI_WHY("slot 11");
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\INSIGNIA11(EMBLEM)", dir);
        memset(J, 0x33, INSIG_RAW_MAX + 1);
        ti_write(p, J, INSIG_RAW_MAX + 1);
        insig_test_rescan();
        insig_test_click(HX_I_SLOT, 11); /* sichtbarer Platz (Trefferliste) */
        if (!why[0] && insig_test_state(0, 0) != 11) TI_WHY("select 11: %d", insig_test_state(0, 0));
        g_hg_test_confirm = 1;
        insig_test_click(HX_I_CLEARSLOT, 0);
        if (!why[0] && (insig_test_state(3, 0) != kSteps || insig_test_state(1, 11) != 1)) TI_WHY("failed step changed history/slot");
        for (k = kSteps; k >= 1 && !why[0]; k--) {
            insig_test_click(HX_I_SLOTUNDO, 0);
            if (!tw_same(hdd, 60 + k, NULL, -1)) TI_WHY("undo %d (oldest dropped?)", 60 + k);
        }
        if (!why[0] && (insig_test_state(3, 0) != 0 || !tw_same(hdd, 60, A, la))) TI_WHY("history end");
        insig_remove(hdd, 60, bk, 900, err, sizeof err);
        insig_remove(hdd, 11, bk, 900, err, sizeof err);
        insig_test_rescan();
        insig_test_click(HX_I_SLOT, 3);
    }
    if (!why[0]) { GT_OK("W928 insignia undo history: full history kept when a step cannot be recorded (oversize slot), 8 undos byte-identical"); }
    else { GT_FAIL("W928 insignia undo history", "%s", why); }

    /* d3) Nachtrag 1 (W931 KANN 3): Reparse Points unter dem HDD-Ordner (UDATA bzw. _backup als Junction) - nichts
     * gelesen, geschrieben, gesichert oder geloescht (Release ohne Junction-Anlage, W513: uebersprungen) */
    why[0] = 0;
    {
        int la_test_junction(const char *link_u8, const char *target_u8);
        wchar_t th[1000], jh[1000], bh[1000], tb[1000], bk[900], dir[900];
        char j8[3000], t8[3000];
        insig_t t, t2;
        char err[64];
        int made = 0;
        unsigned char pres[INSIG_SLOTS];
        _snwprintf_s(th, 1000, _TRUNCATE, L"%s\\w928_rp_t", root);
        _snwprintf_s(jh, 1000, _TRUNCATE, L"%s\\w928_rp_j", root);
        _snwprintf_s(bh, 1000, _TRUNCATE, L"%s\\w928_rp_b", root);
        _snwprintf_s(tb, 1000, _TRUNCATE, L"%s\\w928_rp_tb", root);
        ti_rmtree(th), ti_rmtree(jh), ti_rmtree(bh), ti_rmtree(tb);
        CreateDirectoryW(jh, NULL);
        CreateDirectoryW(tb, NULL);
        insig_default(&t);
        t2 = t;
        t2.idx[0] = 5;
        if (insig_save(th, 7, &t, bk, 900, err, sizeof err) != 0) TI_WHY("target setup");
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\UDATA", th);
        WideCharToMultiByte(CP_UTF8, 0, p, -1, t8, (int)sizeof t8, NULL, NULL);
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\UDATA", jh);
        WideCharToMultiByte(CP_UTF8, 0, p, -1, j8, (int)sizeof j8, NULL, NULL);
        if (!why[0] && la_test_junction(j8, t8)) {
            made++;
            if (insig_scan(jh, pres) != 0 || insig_slot_bytes(jh, 7, x1, sizeof x1) != -1) TI_WHY("UDATA junction read");
            if (!why[0] && insig_save(jh, 8, &t, bk, 900, err, sizeof err) == 0) TI_WHY("UDATA junction written");
            if (!why[0] && (insig_remove(jh, 7, bk, 900, err, sizeof err) != 0 || insig_scan(th, pres) != 1 || !pres[7] || pres[8]))
                TI_WHY("UDATA junction: target changed");
        }
        /* _backup als Junction: Ueberschreiben braucht eine Sicherung -> verweigert, Platz und Ziel unveraendert */
        if (!why[0] && insig_save(bh, 7, &t, bk, 900, err, sizeof err) != 0) TI_WHY("backup setup");
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\_backup", bh);
        WideCharToMultiByte(CP_UTF8, 0, p, -1, j8, (int)sizeof j8, NULL, NULL);
        WideCharToMultiByte(CP_UTF8, 0, tb, -1, t8, (int)sizeof t8, NULL, NULL);
        if (!why[0] && la_test_junction(j8, t8)) {
            static uint8_t ob[INSIG_RAW_MAX + 1];
            insig_t r;
            long ol;
            made++;
            ol = insig_slot_bytes(bh, 7, ob, INSIG_RAW_MAX);
            if (insig_save(bh, 7, &t2, bk, 900, err, sizeof err) == 0) TI_WHY("saved through _backup junction");
            if (!why[0] && (insig_load(bh, 7, &r) != INSIG_OK || r.idx[0] != t.idx[0] || ol <= 0 || !tw_same(bh, 7, ob, ol))) TI_WHY("slot changed");
            if (!why[0] && insig_remove(bh, 7, bk, 900, err, sizeof err) == 0 && insig_scan(bh, pres) == 0) TI_WHY("removed without backup");
            _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\*", tb);
            {
                WIN32_FIND_DATAW fd;
                HANDLE h = FindFirstFileW(p, &fd);
                int nf = 0;
                if (h != INVALID_HANDLE_VALUE) {
                    do nf += wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..");
                    while (FindNextFileW(h, &fd));
                    FindClose(h);
                }
                if (!why[0] && nf) TI_WHY("written into junction target");
            }
        }
        (void)dir;
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\UDATA", jh);
        RemoveDirectoryW(p); /* Junction selbst, nie das Ziel */
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\_backup", bh);
        RemoveDirectoryW(p);
        ti_rmtree(th), ti_rmtree(jh), ti_rmtree(bh), ti_rmtree(tb);
        _snprintf_s(msg, sizeof msg, _TRUNCATE,
                    "W928 insignia reparse points: UDATA/_backup as junction never read, written, backed up or deleted%s",
                    made == 2 ? "" : " (junction cases skipped: release build)");
    }
    if (!why[0]) { GT_OK(msg); }
    else { GT_FAIL("W928 insignia reparse points", "%s", why); }

    /* e) Pack: Export (2 Insignien) -> Import in freie Plaetze bytegleich -> Undo; gewaehlte Plaetze mit Ueberschreiben */
    why[0] = 0;
    {
        ipk_doc_t *d = (ipk_doc_t *)calloc(1, sizeof(ipk_doc_t));
        int k;
        _snwprintf_s(pk, 1000, _TRUNCATE, L"%s\\w928_pack.zip", root);
        insig_test_click(HX_I_MARKALL, 0);
        insig_test_click(HX_I_MARK, 3);
        insig_test_click(HX_I_MARK, 9);
        if (insig_test_state(4, 0) != 2) TI_WHY("marks %d", insig_test_state(4, 0));
        wcscpy_s(g_ins_test_pack, 600, pk);
        insig_test_click(HX_I_PEXPORT, 0);
        if (!why[0] && insig_test_state(5, 0) != 1) TI_WHY("export dialog");
        insig_test_px("W928 test pack", "Tester", "Two test insignias");
        insig_test_click(HX_D_OK, 0);
        if (!why[0] && (insig_test_state(5, 0) != 0 || !ti_exists(pk))) TI_WHY("export");
        if (!why[0] && d && (ipk_read(pk, d, NULL, 0) != IPK_OK || d->n != 2 || d->e[0].slot != 3 || d->e[1].slot != 9 ||
                             strcmp(d->name, "W928 test pack") != 0))
            TI_WHY("pack content");
        if (!why[0] && d) {
            insig_build(&d->e[0].in, x1);
            if (memcmp(x1, A, INSIG_FILE) != 0) TI_WHY("pack entry 1 bytes");
            insig_build(&d->e[1].in, x1);
            if (memcmp(x1, B, INSIG_FILE) != 0) TI_WHY("pack entry 2 bytes");
        }
        free(d);
        /* Import: Hinweise 3/9 belegt -> kleinste freie Plaetze 0 und 1 */
        insig_test_click(HX_I_PIMPORT, 0);
        if (!why[0] && (insig_test_state(5, 0) != 2 || insig_test_state(6, 0) != 2 || insig_test_state(7, 0) != 0)) TI_WHY("import dialog");
        insig_test_click(HX_D_OK, 0);
        if (!why[0] && (!tw_same(hdd, 0, A, la) || !tw_same(hdd, 1, B, lb) || !tw_same(hdd, 3, A, la) || !tw_same(hdd, 9, B, lb)))
            TI_WHY("free slots round trip");
        insig_test_click(HX_I_SLOTUNDO, 0);
        if (!why[0] && (!tw_same(hdd, 0, NULL, -1) || !tw_same(hdd, 1, NULL, -1))) TI_WHY("undo import");
        /* gewaehlte Plaetze: 9 (belegt) und 40 - erst nach Bestaetigung */
        insig_test_click(HX_I_PIMPORT, 0);
        insig_test_click(HX_II_MODE, 1);
        insig_test_pk_slot(0, 9);
        insig_test_pk_slot(1, 40);
        g_hg_test_confirm = 0;
        insig_test_click(HX_D_OK, 0);
        if (!why[0] && (!tw_same(hdd, 9, B, lb) || !tw_same(hdd, 40, NULL, -1) || insig_test_state(5, 0) != 2)) TI_WHY("replaced without confirmation");
        g_hg_test_confirm = 1;
        insig_test_click(HX_D_OK, 0);
        if (!why[0] && (!tw_same(hdd, 9, A, la) || !tw_same(hdd, 40, B, lb))) TI_WHY("chosen slots");
        insig_test_click(HX_I_SLOTUNDO, 0);
        if (!why[0] && (!tw_same(hdd, 9, B, lb) || !tw_same(hdd, 40, NULL, -1))) TI_WHY("undo chosen");
        /* doppelt gewaehlter Platz: Import gesperrt; Haken weg -> Zaehler */
        insig_test_click(HX_I_PIMPORT, 0);
        insig_test_click(HX_II_MODE, 1);
        insig_test_pk_slot(0, 40);
        insig_test_pk_slot(1, 40);
        if (!why[0] && (!tw_hit(HX_D_OK, 0, &en) || en)) TI_WHY("duplicate target allowed");
        insig_test_click(HX_II_ENT, 1);
        if (!why[0] && (insig_test_state(9, 1) != 0 || !tw_hit(HX_D_OK, 0, &en) || !en)) TI_WHY("untick");
        insig_test_click(HX_D_CANCEL, 0);
        for (k = 0; k < 50; k++)
            if (k != 3 && k != 9 && !tw_same(hdd, k, NULL, -1)) {
                TI_WHY("stray slot %d", k);
                break;
            }
    }
    if (!why[0]) { GT_OK("W928 insignia pack: export 2 -> import into free slots byte-identical, undo; chosen slots replace only after confirmation; duplicate target blocked"); }
    else { GT_FAIL("W928 insignia pack", "%s", why); }

    /* f) boesartige Packs: Kern (zu gross, zu viele Eintraege, Pfad-Tricks, fremde Dateien, kaputte Bilder, Fuzz) und
     * Seite (abgelehnt, kein Dialog, nichts geschrieben) */
    why[0] = 0;
    {
        wchar_t tmp[700];
        char t8[700];
        u8_GetTempPath(t8, sizeof t8);
        u8_to_w(t8, tmp, 700);
        {
            size_t l = wcslen(tmp);
            if (l && (tmp[l - 1] == L'\\' || tmp[l - 1] == L'/')) tmp[l - 1] = 0;
        }
        if (ipk_selftest(tmp, msg, sizeof msg) != 0) TI_WHY("core: %s", msg);
        _snwprintf_s(pk, 1000, _TRUNCATE, L"%s\\w928_evil.zip", root);
        memset(J, 0x41, 4096);
        memcpy(J, "PK\x03\x04", 4);
        ti_write(pk, J, 4096);
        wcscpy_s(g_ins_test_pack, 600, pk);
        insig_test_click(HX_I_PIMPORT, 0);
        if (!why[0] && (insig_test_state(5, 0) != 0 || !g_ins_last_status || !strstr(g_ins_last_status, LT("gui.ipk_err_zip"))))
            TI_WHY("broken zip accepted");
    }
    g_ins_test_pack[0] = 0;
    if (!why[0]) { GT_OK("W928 insignia pack security: round trip byte-identical, free-slot plan, malicious packs (size, entries, paths, foreign files, bad images, fuzz) rejected"); }
    else { GT_FAIL("W928 insignia pack security", "%s", why); }

    /* g) Mods: Art Insignia - GameBanana-Kategorie, Library-Eintrag (eigene Packs-Ablage), Apply = Import-Dialog */
    why[0] = 0;
    {
        char senv[1100] = "", pkd[1100], p8[1100], id[LML_ID_MAX] = "", mr[1100], pay[1300];
        const int had = u8_GetEnv("SB_PACKS_DIR", senv, sizeof senv) > 0;
        static uint8_t z1[IPK_ZIP_MAX + 1], z2[IPK_ZIP_MAX + 1];
        long n1, n2;
        wchar_t wp[1300];
        if (lgb_cat_kind("Insignia") != LGB_KIND_INSIG || lgb_cat_kind(" Emblems ") != LGB_KIND_INSIG ||
            lgb_cat_kind("insignias") != LGB_KIND_INSIG || lgb_cat_kind("Color Pattern") != LGB_KIND_COLORS || !LGB_KIND_LOC_ONLY(LGB_KIND_INSIG))
            TI_WHY("category kind");
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\packs_w928", root);
        CreateDirectoryW(p, NULL);
        w_to_u8(p, pkd, (int)sizeof pkd);
        gt_setenv("SB_PACKS_DIR", pkd);
        _snwprintf_s(pk, 1000, _TRUNCATE, L"%s\\w928_pack.zip", root);
        w_to_u8(pk, p8, (int)sizeof p8);
        if (!why[0] && (mlib_add_insig(p8, "Library pack", "Tester", NULL, id, sizeof id) != 0 || !id[0])) TI_WHY("library add");
        if (!why[0] && mlib_root(mr, sizeof mr) == 0) {
            lml_payload_path(mr, LML_K_INSIG, id, pay, sizeof pay);
            u8_to_w(pay, wp, 1300);
            n1 = ti_read(pk, z1, sizeof z1);
            n2 = ti_read(wp, z2, sizeof z2);
            if (!pay[0] || n1 <= 0 || n1 != n2 || memcmp(z1, z2, (size_t)n1) != 0) TI_WHY("library payload");
        }
        if (!why[0] && (mlib_insig_apply(id) != 0 || insig_test_state(5, 0) != 2 || insig_test_state(6, 0) != 2 ||
                        insig_test_state(8, 0) != HANGAR_TAB_INSIG))
            TI_WHY("apply -> import dialog (%d)", insig_test_state(5, 0));
        insig_test_click(HX_D_CANCEL, 0);
        if (!why[0] && (insig_test_state(5, 0) != 0 || !tw_same(hdd, 0, NULL, -1))) TI_WHY("cancel wrote");
        if (had) gt_setenv("SB_PACKS_DIR", senv);
        else SetEnvironmentVariableA("SB_PACKS_DIR", NULL);
    }
    if (!why[0]) { GT_OK("W928 insignia mods kind: GameBanana category Insignia/Emblems, library entry (pack byte-identical), Apply opens the import dialog"); }
    else { GT_FAIL("W928 insignia mods kind", "%s", why); }
    g_hg_test_leave = lv0;
    g_hg_test_confirm = cf0;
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

    /* 3 Hangar-Seite Insignia mit eigener Test-HDD (Temp) */
    _snwprintf_s(root, 800, _TRUNCATE, L"%s\\sb_w554_gui_%lu", tmp, GetCurrentProcessId());
    ti_rmtree(root);
    CreateDirectoryW(root, NULL);
    _snwprintf_s(hdd, 820, _TRUNCATE, L"%s\\hdd_LOC", root);
    wcscpy_s(g_ins_test_hdd, 1024, hdd);
    g_save_test_busy = 0;
    hd = insig_test_open(g_hwnd);
    if (!hd) {
        GT_FAIL("W554/W928 insignia page", "%s", "open");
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
    if (insig_test_saveas(3) != 3) TI_WHY("save as slot 3: %s", g_ins_last_status ? g_ins_last_status : "?"); /* W928 */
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
    if (!why[0]) { GT_OK("W554/W928 insignia save (Hangar page): read-write-read identical, signature 0, backup, refused while game runs"); }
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
    if (insig_test_saveas(9) != 9 || !insig_find_dir(hdd, 9, dir, 900)) TI_WHY("raw save"); /* W928 */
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
        /* W928: Nachrichtenschleife -> hangar_key (nur Hangarfenster, nur Seite Insignia) */
        km.wParam = 'L';
        if (!why[0] && (!hangar_key(&km) || insig_test_state(0, 0) < 0)) TI_WHY("hangar_key L");
        km.hwnd = g_hwnd;
        if (!why[0] && hangar_key(&km)) TI_WHY("hangar_key on the main window");
        km.hwnd = hd;
    }
    if (!why[0]) { GT_OK("W575/W928 insignia keys: accelerator table (no GetKeyState), Ctrl+Z/Y/S, tools, 1..8, undo via table, hangar_key"); }
    else { GT_FAIL("W575 insignia keys", "%s", why); }

    w928_insig_cases(pass, fail, hd, hdd, root);
    insig_test_close();
    g_save_test_busy = -1;
    g_ins_test_hdd[0] = 0;
    ti_rmtree(root);
    ti_client_running(pass, fail);
}
