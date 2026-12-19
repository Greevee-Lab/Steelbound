/* launcher_insig.c - W554 INSIGNIA-EDITOR: Abzeichen-Dateien von Line of Contact (Format: launcher_insig.h).
 * Reine Logik ohne Fenster: lesen, pruefen, bauen, sicher schreiben (Sicherung, temp + rename, erneut lesen),
 * Import-Rasterung auf 64x64 mit 16 Farben. Keine Spieldaten: die Grundpalette ist eine eigene Auswahl
 * legaler Werte; Signatur = 20 Nullbytes wie die Rechnung des Clients (XcSHA/XcHMAC-Stub, sb_savecheck.h). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h> /* W560: ceil (Import-Raster) */
#include "launcher_insig.h"

static const uint32_t kInsigDefaultPal[INSIG_NCOL] = {
    0xFF103040u, /* 0 Grund (dunkles Blaugrau) */
    0xFFFFFFFFu, 0xFF000000u, 0xFFE00000u, 0xFFF8C000u, 0xFFF8F800u, 0xFF00A000u, 0xFF0060E0u, 0xFF60B0F8u,
    0xFF800080u, 0xFF804010u, 0xFFC0C0C0u, 0xFF808080u, 0xFF404040u, 0xFF203818u, 0xFFB09060u,
};

int insig_chan_legal(unsigned v)
{
    return v <= 255u && ((v & 7u) == 0u || (v & 7u) == 7u);
}

unsigned insig_chan_snap(unsigned v)
{
    unsigned lo, best = 0, bd = 1000, c[4];
    int k;
    if (v > 255u) {
        v = 255u;
    }
    lo = v & ~7u;
    c[0] = lo;
    c[1] = lo + 7u;
    c[2] = lo ? lo - 1u : 0u;
    c[3] = lo + 8u <= 255u ? lo + 8u : 255u;
    for (k = 0; k < 4; k++) {
        unsigned d = c[k] > v ? c[k] - v : v - c[k];
        if (c[k] <= 255u && insig_chan_legal(c[k]) && d < bd) {
            bd = d;
            best = c[k];
        }
    }
    return best;
}

uint32_t insig_color_snap(uint32_t argb)
{
    unsigned r = (argb >> 16) & 0xFFu, g = (argb >> 8) & 0xFFu, b = argb & 0xFFu;
    return 0xFF000000u | (insig_chan_snap(r) << 16) | (insig_chan_snap(g) << 8) | insig_chan_snap(b);
}

static int color_legal(uint32_t c)
{
    return (c >> 24) == 0xFFu && insig_chan_legal((c >> 16) & 0xFFu) && insig_chan_legal((c >> 8) & 0xFFu) &&
           insig_chan_legal(c & 0xFFu);
}

int insig_valid(const insig_t *in)
{
    int i;
    for (i = 0; i < INSIG_NCOL; i++) {
        if (!color_legal(in->pal[i])) {
            return 0;
        }
    }
    for (i = 0; i < INSIG_PX; i++) {
        if (in->idx[i] >= INSIG_NCOL) {
            return 0;
        }
    }
    return 1;
}

void insig_default(insig_t *in)
{
    memcpy(in->pal, kInsigDefaultPal, sizeof in->pal);
    memset(in->idx, 0, sizeof in->idx);
}

void insig_argb(const insig_t *in, uint32_t out[INSIG_PX])
{
    int i;
    for (i = 0; i < INSIG_PX; i++) {
        unsigned k = in->idx[i];
        if (k == 0xFFu) {
            out[i] = 0;
        } else if (k == 0) {
            out[i] = in->pal[0];
        } else {
            out[i] = 0xFF000000u | (in->pal[k & 15u] & 0x00FFFFFFu);
        }
    }
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void insig_build(const insig_t *in, uint8_t file[INSIG_FILE])
{
    static uint32_t argb[INSIG_PX];
    uint8_t *d = file + INSIG_HDR;
    int i;
    memset(file, 0, INSIG_FILE);
    put32(file, INSIG_FILE);
    /* file[4..23] = Signatur 0 (Rechnung des Clients) */
    insig_argb(in, argb);
    for (i = 0; i < INSIG_PX; i++) {
        put32(d + i * 4, argb[i]);
    }
    for (i = 0; i < INSIG_NCOL; i++) {
        put32(d + 0x4000 + i * 4, in->pal[i]);
    }
    memcpy(d + 0x4040, in->idx, INSIG_PX);
}

insig_err_t insig_parse(const uint8_t *buf, size_t n, insig_t *out, int strict)
{
    static uint32_t argb[INSIG_PX];
    const uint8_t *d;
    int i, sig0 = 1;
    if (!buf || !out || n != INSIG_FILE || get32(buf) != INSIG_FILE) {
        return INSIG_E_SIZE;
    }
    d = buf + INSIG_HDR;
    for (i = 0; i < INSIG_NCOL; i++) {
        out->pal[i] = get32(d + 0x4000 + i * 4);
    }
    memcpy(out->idx, d + 0x4040, INSIG_PX);
    for (i = 4; i < (int)INSIG_HDR; i++) {
        if (buf[i]) {
            sig0 = 0;
        }
    }
    for (i = 0; i < INSIG_PX; i++) {
        if (out->idx[i] >= INSIG_NCOL) {
            return INSIG_E_INDEX;
        }
    }
    if (strict) {
        insig_argb(out, argb);
        for (i = 0; i < INSIG_PX; i++) {
            if (get32(d + i * 4) != argb[i]) {
                return INSIG_E_ARGB;
            }
        }
    }
    return sig0 ? INSIG_OK : INSIG_E_SIG;
}

void insig_name_w(int slot, wchar_t *out, size_t cap)
{
    _snwprintf_s(out, cap, _TRUNCATE, L"INSIGNIA%02d(EMBLEM)", slot < 0 ? 0 : slot > 99 ? 99 : slot);
}

void insig_udata_w(const wchar_t *hdd_loc, wchar_t *out, size_t cap)
{
    _snwprintf_s(out, cap, _TRUNCATE, L"%s\\UDATA\\" INSIG_TITLE_W, hdd_loc);
}

/* Ganze kleine Datei lesen (hoechstens cap Byte). Rueckgabe Laenge, -1 = Fehler, -2 = groesser als cap. */
static long read_small(const wchar_t *path, uint8_t *buf, size_t cap)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    LARGE_INTEGER sz;
    DWORD got = 0;
    if (h == INVALID_HANDLE_VALUE) {
        return -1;
    }
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0) {
        CloseHandle(h);
        return -1;
    }
    if ((unsigned long long)sz.QuadPart > cap) {
        CloseHandle(h);
        return -2;
    }
    if (sz.QuadPart > 0 && (!ReadFile(h, buf, (DWORD)sz.QuadPart, &got, NULL) || got != (DWORD)sz.QuadPart)) {
        CloseHandle(h);
        return -1;
    }
    CloseHandle(h);
    return (long)got;
}


static int file_exists_w(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int dir_exists_w(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* Nachtrag 1 (W931 KANN 3, wie launcher_hangar.c/launcher_modlib.c): ist ein Teil von path unterhalb von base ein Reparse
 * Point (Junction/Link)? Dann wird dort nichts gelesen, gesichert, geschrieben oder geloescht. base selbst (der vom
 * Nutzer gewaehlte HDD-Ordner) darf eine Verknuepfung sein. path ausserhalb von base oder zu lang = wie Reparse. */
static int reparse_below(const wchar_t *base, const wchar_t *path)
{
    wchar_t t[1100];
    const size_t bl = wcslen(base), n = wcslen(path);
    size_t i;
    if (n >= 1100 || n < bl || _wcsnicmp(path, base, bl) != 0) return 1;
    wcscpy_s(t, 1100, path);
    for (i = bl + 1; i <= n; i++) {
        if (t[i] == L'\\' || t[i] == L'/' || t[i] == 0) {
            const wchar_t c = t[i];
            DWORD a;
            t[i] = 0;
            a = GetFileAttributesW(t);
            t[i] = c;
            if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT)) return 1;
        }
    }
    return 0;
}

/* Ordnername eines Spielstands wie XAPI XCreateSaveGame (LoC FUN_0012BA72, B: Dekompilat + Lauf W554):
 * h = 0; je UTF-16-Zeichen c des Namens: h = (h * 0x10000 + c) mod (2^48 - 59); 12 Hex-Ziffern, gross.
 * "INSIGNIA00(EMBLEM)" -> 2D1B22C553E7 (vom Spiel angelegt). Das Spiel sucht den Platz nur unter diesem Ordner. */
void insig_dir_name_w(int slot, wchar_t out[13])
{
    wchar_t name[40];
    unsigned long long h = 0;
    const unsigned long long m = 0xFFFFFFFFFFC5ull;
    const wchar_t *c;
    insig_name_w(slot, name, 40);
    for (c = name; *c; c++) {
        h = ((h << 16) % m + (unsigned)*c) % m; /* h < 2^48 -> h << 16 < 2^64 */
    }
    _snwprintf_s(out, 13, _TRUNCATE, L"%012llX", h);
}

int insig_find_dir(const wchar_t *hdd_loc, int slot, wchar_t *dir, size_t cap)
{
    wchar_t ud[700], dn[13], d[800], p[900];
    insig_udata_w(hdd_loc, ud, 700);
    insig_dir_name_w(slot, dn);
    _snwprintf_s(d, 800, _TRUNCATE, L"%s\\%s", ud, dn);
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\SaveMeta.xbx", d);
    if (!dir_exists_w(d) || !file_exists_w(p) || reparse_below(hdd_loc, p)) {
        return 0;
    }
    { /* die Platz-Datei selbst als Link: Platz gilt als nicht vorhanden */
        wchar_t nm[40];
        insig_name_w(slot, nm, 40);
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\%s", d, nm);
        if (reparse_below(hdd_loc, p)) return 0;
    }
    wcscpy_s(dir, cap, d);
    return 1;
}

int insig_scan(const wchar_t *hdd_loc, unsigned char present[INSIG_SLOTS])
{
    wchar_t dir[900], name[40], p[960];
    int n = 0, s;
    memset(present, 0, INSIG_SLOTS);
    for (s = 0; s < INSIG_SLOTS; s++) {
        if (insig_find_dir(hdd_loc, s, dir, 900)) {
            insig_name_w(s, name, 40);
            _snwprintf_s(p, 960, _TRUNCATE, L"%s\\%s", dir, name);
            if (file_exists_w(p)) {
                present[s] = 1;
                n++;
            }
        }
    }
    return n;
}

insig_err_t insig_read_raw(const wchar_t *path, insig_t *out)
{
    static uint8_t buf[INSIG_FILE + 1];
    long n = read_small(path, buf, sizeof buf);
    if (n < 0) {
        return n == -2 ? INSIG_E_SIZE : INSIG_E_IO;
    }
    return insig_parse(buf, (size_t)n, out, 0);
}

insig_err_t insig_load(const wchar_t *hdd_loc, int slot, insig_t *out)
{
    wchar_t dir[900], name[40], p[960];
    if (!insig_find_dir(hdd_loc, slot, dir, 900)) {
        return INSIG_E_IO;
    }
    insig_name_w(slot, name, 40);
    _snwprintf_s(p, 960, _TRUNCATE, L"%s\\%s", dir, name);
    return insig_read_raw(p, out);
}

/* Datei vollstaendig schreiben (write-through, flush). 0 = ok. */
static int write_all(const wchar_t *path, const void *data, DWORD n)
{
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
    DWORD put = 0;
    int ok;
    if (h == INVALID_HANDLE_VALUE) {
        return -1;
    }
    ok = WriteFile(h, data, n, &put, NULL) && put == n && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok) {
        DeleteFileW(path);
    }
    return ok ? 0 : -1;
}

int insig_write_raw(const wchar_t *path, const insig_t *in)
{
    static uint8_t buf[INSIG_FILE];
    insig_build(in, buf);
    return write_all(path, buf, INSIG_FILE);
}

static int mkdirs_w(const wchar_t *path)
{
    wchar_t t[1000];
    size_t i, n;
    wcscpy_s(t, 1000, path);
    n = wcslen(t);
    for (i = 3; i <= n; i++) {
        if (t[i] == L'\\' || t[i] == L'/' || t[i] == 0) {
            wchar_t c = t[i];
            t[i] = 0;
            if (!dir_exists_w(t) && !CreateDirectoryW(t, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
                return -1;
            }
            t[i] = c;
        }
    }
    return dir_exists_w(path) ? 0 : -1;
}

/* Neuer Spielstand-Ordner wie XCreateSaveGame: Name = Hash des Spielstandnamens, SaveMeta.xbx (UTF-16LE mit BOM,
 * "Name=INSIGNIAnn(EMBLEM)\r\n", 52 Byte wie vom Spiel geschrieben). */
static int create_save_dir(const wchar_t *ud, int slot, wchar_t *dir, size_t cap)
{
    wchar_t name[40], meta[1000], txt[80], dn[13];
    uint8_t raw[200];
    size_t k, n;
    insig_name_w(slot, name, 40);
    insig_dir_name_w(slot, dn);
    if (mkdirs_w(ud) != 0) {
        return -1;
    }
    _snwprintf_s(dir, cap, _TRUNCATE, L"%s\\%s", ud, dn);
    if (!dir_exists_w(dir) && !CreateDirectoryW(dir, NULL)) {
        return -1;
    }
    _snwprintf_s(txt, 80, _TRUNCATE, L"\xFEFFName=%s\r\n", name);
    n = wcslen(txt);
    for (k = 0; k < n; k++) {
        raw[k * 2] = (uint8_t)(txt[k] & 0xFF);
        raw[k * 2 + 1] = (uint8_t)(txt[k] >> 8);
    }
    _snwprintf_s(meta, 1000, _TRUNCATE, L"%s\\SaveMeta.xbx", dir);
    if (write_all(meta, raw, (DWORD)(n * 2)) != 0) {
        return -1;
    }
    return 0;
}

static void set_err(char *err, size_t cap, const char *msg)
{
    if (err && cap) {
        strcpy_s(err, cap, msg);
    }
}

/* Sicherung der Platz-Datei: <hdd_loc>\_backup\insignia-<zeit>\<Ordner>\ (Datei + SaveMeta). 0 = ok. */
static int backup_slot(const wchar_t *hdd_loc, const wchar_t *dir, const wchar_t *name, const wchar_t *path,
                       wchar_t *backup_out, size_t bcap)
{
    SYSTEMTIME st;
    wchar_t bdir[1000], bf[1100], meta[960];
    const wchar_t *leaf = wcsrchr(dir, L'\\');
    GetLocalTime(&st);
    _snwprintf_s(bdir, 1000, _TRUNCATE, L"%s\\_backup\\insignia-%04u%02u%02u-%02u%02u%02u\\%s", hdd_loc, st.wYear,
                 st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, leaf ? leaf + 1 : L"x");
    { /* W928: gleiche Sekunde (mehrere Platz-Aktionen nacheinander) -> eigener Ordner je Sicherung, nie ueberschreiben */
        wchar_t base[1000];
        int k;
        wcscpy_s(base, 1000, bdir);
        for (k = 2; dir_exists_w(bdir) && k < 1000; k++) _snwprintf_s(bdir, 1000, _TRUNCATE, L"%s-%d", base, k);
    }
    if (reparse_below(hdd_loc, bdir) || mkdirs_w(bdir) != 0) { /* _backup als Junction: nie dorthin schreiben */
        return -1;
    }
    _snwprintf_s(bf, 1100, _TRUNCATE, L"%s\\%s", bdir, name);
    if (!CopyFileW(path, bf, FALSE)) {
        return -1;
    }
    _snwprintf_s(meta, 960, _TRUNCATE, L"%s\\SaveMeta.xbx", dir);
    _snwprintf_s(bf, 1100, _TRUNCATE, L"%s\\SaveMeta.xbx", bdir);
    if (file_exists_w(meta)) {
        CopyFileW(meta, bf, FALSE);
    }
    if (backup_out && bcap) {
        wcscpy_s(backup_out, bcap, bdir);
    }
    return 0;
}

/* Platz-Datei schreiben: Ordner (vorhanden oder neu mit SaveMeta.xbx), Sicherung der alten Datei, temp + MoveFileEx,
 * danach bytegleich pruefen. 0 = ok. */
static int put_file(const wchar_t *hdd_loc, int slot, const uint8_t *buf, size_t n, wchar_t *backup_out, size_t bcap,
                    char *err, size_t errcap)
{
    static uint8_t back[INSIG_RAW_MAX + 1];
    wchar_t ud[700], dir[900], name[40], path[960], tmp[980];
    long got;
    insig_udata_w(hdd_loc, ud, 700);
    insig_name_w(slot, name, 40);
    if (reparse_below(hdd_loc, ud)) {
        set_err(err, errcap, "reparse");
        return -1;
    }
    if (!insig_find_dir(hdd_loc, slot, dir, 900) && create_save_dir(ud, slot, dir, 900) != 0) {
        set_err(err, errcap, "mkdir");
        return -1;
    }
    _snwprintf_s(path, 960, _TRUNCATE, L"%s\\%s", dir, name);
    if (reparse_below(hdd_loc, path)) {
        set_err(err, errcap, "reparse");
        return -1;
    }
    _snwprintf_s(tmp, 980, _TRUNCATE, L"%s.sbtmp", path);
    if (file_exists_w(path) && backup_slot(hdd_loc, dir, name, path, backup_out, bcap) != 0) {
        set_err(err, errcap, "backup");
        return -1;
    }
    if (write_all(tmp, buf, (DWORD)n) != 0) {
        set_err(err, errcap, "write");
        return -1;
    }
    if (!MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp);
        set_err(err, errcap, "rename");
        return -1;
    }
    got = read_small(path, back, sizeof back);
    if (got != (long)n || memcmp(back, buf, n) != 0) {
        set_err(err, errcap, "verify");
        return -1;
    }
    set_err(err, errcap, "");
    return 0;
}

int insig_save(const wchar_t *hdd_loc, int slot, const insig_t *in, wchar_t *backup_out, size_t bcap,
               char *err, size_t errcap)
{
    static uint8_t buf[INSIG_FILE], back[INSIG_FILE + 1];
    wchar_t dir[900], name[40], path[960];
    insig_t chk;
    long n;
    if (backup_out && bcap) {
        backup_out[0] = 0;
    }
    if (!hdd_loc || !hdd_loc[0] || slot < 0 || slot >= INSIG_SLOTS || !in) {
        set_err(err, errcap, "arg");
        return -1;
    }
    if (!insig_valid(in)) {
        set_err(err, errcap, "invalid");
        return -1;
    }
    insig_build(in, buf);
    if (put_file(hdd_loc, slot, buf, INSIG_FILE, backup_out, bcap, err, errcap) != 0) {
        return -1;
    }
    insig_name_w(slot, name, 40);
    if (!insig_find_dir(hdd_loc, slot, dir, 900)) {
        set_err(err, errcap, "verify");
        return -1;
    }
    _snwprintf_s(path, 960, _TRUNCATE, L"%s\\%s", dir, name);
    n = read_small(path, back, sizeof back);
    if (n != (long)INSIG_FILE || memcmp(back, buf, INSIG_FILE) != 0 ||
        insig_parse(back, (size_t)n, &chk, 1) != INSIG_OK) {
        set_err(err, errcap, "verify");
        return -1;
    }
    set_err(err, errcap, "");
    return 0;
}

int insig_save_bytes(const wchar_t *hdd_loc, int slot, const uint8_t *buf, size_t n, wchar_t *backup_out, size_t bcap,
                     char *err, size_t errcap)
{
    if (backup_out && bcap) {
        backup_out[0] = 0;
    }
    if (!hdd_loc || !hdd_loc[0] || slot < 0 || slot >= INSIG_SLOTS || !buf || n == 0 || n > INSIG_RAW_MAX) {
        set_err(err, errcap, "arg");
        return -1;
    }
    return put_file(hdd_loc, slot, buf, n, backup_out, bcap, err, errcap);
}

long insig_slot_bytes(const wchar_t *hdd_loc, int slot, uint8_t *buf, size_t cap)
{
    wchar_t dir[900], name[40], p[960];
    if (slot < 0 || slot >= INSIG_SLOTS || !insig_find_dir(hdd_loc, slot, dir, 900)) {
        return -1;
    }
    insig_name_w(slot, name, 40);
    _snwprintf_s(p, 960, _TRUNCATE, L"%s\\%s", dir, name);
    if (!file_exists_w(p)) {
        return -1;
    }
    return read_small(p, buf, cap);
}

/* W928: Platz leeren - Sicherung wie beim Ueberschreiben, dann Datei, SaveMeta.xbx, SaveImage.xbx und (leer) den
 * Spielstand-Ordner entfernen. Leerer Platz = 0 ohne Aenderung. 0 = ok. */
int insig_remove(const wchar_t *hdd_loc, int slot, wchar_t *backup_out, size_t bcap, char *err, size_t errcap)
{
    wchar_t dir[900], name[40], path[960], p[960];
    if (backup_out && bcap) {
        backup_out[0] = 0;
    }
    if (!hdd_loc || !hdd_loc[0] || slot < 0 || slot >= INSIG_SLOTS) {
        set_err(err, errcap, "arg");
        return -1;
    }
    if (!insig_find_dir(hdd_loc, slot, dir, 900)) {
        set_err(err, errcap, "");
        return 0;
    }
    insig_name_w(slot, name, 40);
    _snwprintf_s(path, 960, _TRUNCATE, L"%s\\%s", dir, name);
    if (file_exists_w(path)) {
        if (backup_slot(hdd_loc, dir, name, path, backup_out, bcap) != 0) {
            set_err(err, errcap, "backup");
            return -1;
        }
        if (!DeleteFileW(path)) {
            set_err(err, errcap, "delete");
            return -1;
        }
    }
    _snwprintf_s(p, 960, _TRUNCATE, L"%s\\SaveImage.xbx", dir);
    DeleteFileW(p);
    _snwprintf_s(p, 960, _TRUNCATE, L"%s\\SaveMeta.xbx", dir);
    DeleteFileW(p);
    RemoveDirectoryW(dir); /* nur wenn leer (fremde Dateien bleiben) */
    set_err(err, errcap, "");
    return 0;
}

/* ---- Import ---------------------------------------------------------------------------------------- */

typedef struct {
    float r, g, b;
} fcol_t;

static int dist2(int r1, int g1, int b1, int r2, int g2, int b2)
{
    int dr = r1 - r2, dg = g1 - g2, db = b1 - b2;
    /* leicht gewichtet (Wahrnehmung): Gruen staerker, Blau schwaecher */
    return 3 * dr * dr + 4 * dg * dg + 2 * db * db;
}

static int nearest(const uint32_t *pal, int k0, int k1, int r, int g, int b)
{
    int k, best = k0, bd = 0x7FFFFFFF;
    for (k = k0; k <= k1; k++) {
        int d = dist2(r, g, b, (int)((pal[k] >> 16) & 0xFF), (int)((pal[k] >> 8) & 0xFF), (int)(pal[k] & 0xFF));
        if (d < bd) {
            bd = d;
            best = k;
        }
    }
    return best;
}

/* Median-Schnitt: bis zu want Farben aus n Pixeln (r,g,b je 0..255). Rueckgabe Anzahl. */
static int median_cut(const uint8_t (*px)[3], int n, int want, uint32_t *out)
{
    typedef struct {
        int a, e;
    } box_t;
    static uint8_t buf[INSIG_PX][3];
    box_t bx[INSIG_NCOL];
    int nb = 0, i, k;
    if (n <= 0) {
        return 0;
    }
    memcpy(buf, px, (size_t)n * 3);
    bx[nb].a = 0;
    bx[nb].e = n;
    nb++;
    while (nb < want) {
        int bi = -1, brange = 0, bch = 0;
        for (i = 0; i < nb; i++) { /* Kasten mit der groessten Spanne */
            int c;
            if (bx[i].e - bx[i].a < 2) {
                continue;
            }
            for (c = 0; c < 3; c++) {
                int lo = 255, hi = 0, j;
                for (j = bx[i].a; j < bx[i].e; j++) {
                    if (buf[j][c] < lo) lo = buf[j][c];
                    if (buf[j][c] > hi) hi = buf[j][c];
                }
                if (hi - lo > brange) {
                    brange = hi - lo;
                    bi = i;
                    bch = c;
                }
            }
        }
        if (bi < 0 || brange <= 4) {
            break;
        }
        { /* nach Kanal sortieren (Zaehlsortierung), am Median teilen */
            int cnt[256], j, a = bx[bi].a, e = bx[bi].e, mid, pos[256];
            static uint8_t t[INSIG_PX][3];
            memset(cnt, 0, sizeof cnt);
            for (j = a; j < e; j++) cnt[buf[j][bch]]++;
            pos[0] = 0;
            for (j = 1; j < 256; j++) pos[j] = pos[j - 1] + cnt[j - 1];
            for (j = a; j < e; j++) {
                int p = pos[buf[j][bch]]++;
                t[p][0] = buf[j][0];
                t[p][1] = buf[j][1];
                t[p][2] = buf[j][2];
            }
            memcpy(buf[a], t[0], (size_t)(e - a) * 3);
            mid = a + (e - a) / 2;
            bx[nb].a = mid;
            bx[nb].e = e;
            bx[bi].e = mid;
            nb++;
        }
    }
    for (k = 0; k < nb; k++) {
        long sr = 0, sg = 0, sb = 0, cnt = bx[k].e - bx[k].a, j;
        for (j = bx[k].a; j < bx[k].e; j++) {
            sr += buf[j][0];
            sg += buf[j][1];
            sb += buf[j][2];
        }
        out[k] = insig_color_snap(0xFF000000u | ((uint32_t)(sr / cnt) << 16) | ((uint32_t)(sg / cnt) << 8) |
                                  (uint32_t)(sb / cnt));
    }
    return nb;
}

int insig_import_bgra(const uint32_t *bgra, int w, int h, int own_pal, int dither, insig_t *io)
{
    static fcol_t acc[INSIG_PX];
    static float wsum[INSIG_PX];
    static uint8_t opaque[INSIG_PX];
    static uint8_t list[INSIG_PX][3];
    int tw, th, ox, oy, x, y, i, nl = 0, k0, k1;
    double sc;
    if (!bgra || !io || w <= 0 || h <= 0 || w > INSIG_IMPORT_MAX_DIM || h > INSIG_IMPORT_MAX_DIM) {
        return -1;
    }
    sc = (double)INSIG_W / (double)(w > h ? w : h); /* nie strecken: laengere Seite = 64 */
    tw = (int)(w * sc + 0.5);
    th = (int)(h * sc + 0.5);
    if (tw < 1) tw = 1;
    if (th < 1) th = 1;
    if (tw > INSIG_W) tw = INSIG_W;
    if (th > INSIG_H) th = INSIG_H;
    ox = (INSIG_W - tw) / 2;
    oy = (INSIG_H - th) / 2;
    memset(acc, 0, sizeof acc);
    memset(wsum, 0, sizeof wsum);
    memset(opaque, 0, sizeof opaque);
    /* Flaechenmittelung: jedes Quellpixel traegt zum Zielpixel seiner Mitte bei (alpha-gewichtet) */
    for (y = 0; y < h; y++) {
        int ty = (int)(((double)y + 0.5) * th / h);
        if (ty >= th) ty = th - 1;
        for (x = 0; x < w; x++) {
            uint32_t p = bgra[(size_t)y * (size_t)w + (size_t)x];
            int tx = (int)(((double)x + 0.5) * tw / w);
            float a = (float)((p >> 24) & 0xFF) / 255.0f;
            int t;
            if (tx >= tw) tx = tw - 1;
            t = (oy + ty) * INSIG_W + ox + tx;
            acc[t].r += a * (float)((p >> 16) & 0xFF);
            acc[t].g += a * (float)((p >> 8) & 0xFF);
            acc[t].b += a * (float)(p & 0xFF);
            wsum[t] += a;
            opaque[t] += 0; /* Zaehler unten */
        }
    }
    { /* Anteil deckender Flaeche je Zielpixel: Gewicht / Anzahl Quellpixel */
        static float cnt[INSIG_PX];
        memset(cnt, 0, sizeof cnt);
        for (y = 0; y < h; y++) {
            int ty = (int)(((double)y + 0.5) * th / h);
            if (ty >= th) ty = th - 1;
            for (x = 0; x < w; x++) {
                int tx = (int)(((double)x + 0.5) * tw / w);
                if (tx >= tw) tx = tw - 1;
                cnt[(oy + ty) * INSIG_W + ox + tx] += 1.0f;
            }
        }
        for (i = 0; i < INSIG_PX; i++) {
            if (cnt[i] > 0 && wsum[i] >= 0.5f * cnt[i]) {
                opaque[i] = 1;
                acc[i].r /= wsum[i];
                acc[i].g /= wsum[i];
                acc[i].b /= wsum[i];
                list[nl][0] = (uint8_t)(acc[i].r + 0.5f);
                list[nl][1] = (uint8_t)(acc[i].g + 0.5f);
                list[nl][2] = (uint8_t)(acc[i].b + 0.5f);
                nl++;
            }
        }
    }
    if (own_pal) {
        uint32_t cols[INSIG_NCOL];
        int nc = median_cut((const uint8_t(*)[3])list, nl, INSIG_NCOL - 1, cols), k;
        for (k = 0; k < INSIG_NCOL - 1; k++) {
            io->pal[k + 1] = k < nc ? cols[k] : (nc > 0 ? cols[nc - 1] : io->pal[k + 1]);
        }
        io->pal[0] = insig_color_snap(io->pal[0]);
        k0 = 1;
        k1 = INSIG_NCOL - 1;
    } else {
        for (i = 0; i < INSIG_NCOL; i++) {
            io->pal[i] = insig_color_snap(io->pal[i]);
        }
        k0 = 0;
        k1 = INSIG_NCOL - 1;
    }
    for (y = 0; y < INSIG_H; y++) {
        for (x = 0; x < INSIG_W; x++) {
            int t = y * INSIG_W + x, k, r, g, b;
            float er, eg, eb;
            if (!opaque[t]) {
                io->idx[t] = 0;
                continue;
            }
            r = (int)(acc[t].r + 0.5f);
            g = (int)(acc[t].g + 0.5f);
            b = (int)(acc[t].b + 0.5f);
            r = r < 0 ? 0 : r > 255 ? 255 : r;
            g = g < 0 ? 0 : g > 255 ? 255 : g;
            b = b < 0 ? 0 : b > 255 ? 255 : b;
            k = nearest(io->pal, k0, k1, r, g, b);
            io->idx[t] = (uint8_t)k;
            if (!dither) {
                continue;
            }
            er = acc[t].r - (float)((io->pal[k] >> 16) & 0xFF);
            eg = acc[t].g - (float)((io->pal[k] >> 8) & 0xFF);
            eb = acc[t].b - (float)(io->pal[k] & 0xFF);
#define FS_ADD(dx, dy, f)                                                                            \
    do {                                                                                             \
        int xx = x + (dx), yy = y + (dy);                                                            \
        if (xx >= 0 && xx < INSIG_W && yy < INSIG_H && opaque[yy * INSIG_W + xx]) {                  \
            acc[yy * INSIG_W + xx].r += er * (f);                                                    \
            acc[yy * INSIG_W + xx].g += eg * (f);                                                    \
            acc[yy * INSIG_W + xx].b += eb * (f);                                                    \
        }                                                                                            \
    } while (0)
            FS_ADD(1, 0, 7.0f / 16.0f);
            FS_ADD(-1, 1, 3.0f / 16.0f);
            FS_ADD(0, 1, 5.0f / 16.0f);
            FS_ADD(1, 1, 1.0f / 16.0f);
#undef FS_ADD
        }
    }
    return 0;
}

/* ---- W560 SMALL-2: Import mit Zuschnitt, Hintergrund, Logo-/Foto-Modus ------------------------------ */

#define IMP_BG_TOL 40 /* hoechster Kanalabstand zur Randfarbe, der noch als Hintergrund zaehlt */

static int imp_is_bg(uint32_t p, int bgk, uint32_t bg)
{
    int dr, dg, db;
    if (((p >> 24) & 0xFF) < 128) {
        return 1; /* (fast) transparent zaehlt immer als Grund, wie bisher */
    }
    if (bgk != INSIG_BG_EDGE) {
        return 0;
    }
    dr = abs((int)((p >> 16) & 0xFF) - (int)((bg >> 16) & 0xFF));
    dg = abs((int)((p >> 8) & 0xFF) - (int)((bg >> 8) & 0xFF));
    db = abs((int)(p & 0xFF) - (int)(bg & 0xFF));
    return dr <= IMP_BG_TOL && dg <= IMP_BG_TOL && db <= IMP_BG_TOL;
}

/* Hintergrund am Bildrand: ueberwiegend transparent -> ALPHA; eine Farbe (4 Bit je Kanal) mit > 60 % der Randpixel
 * -> EDGE (Mittel der genauen Farben dieses Fachs); sonst ALPHA bei einzelnen transparenten Randpixeln, sonst NONE. */
static int imp_detect_bg(const uint32_t *px, int w, int h, uint32_t *bg)
{
    static int hist[4096];
    static uint32_t sum[4096][3];
    int nb = 0, nt = 0, i, best = -1, x, y;
    memset(hist, 0, sizeof hist);
    memset(sum, 0, sizeof sum);
    for (y = 0; y < h; y++) {
        int step = (y == 0 || y == h - 1) ? 1 : (w > 1 ? w - 1 : 1);
        for (x = 0; x < w; x += step) {
            uint32_t p = px[(size_t)y * (size_t)w + (size_t)x];
            nb++;
            if (((p >> 24) & 0xFF) < 128) {
                nt++;
            } else {
                int b = (int)(((p >> 20) & 0xF) << 8 | ((p >> 12) & 0xF) << 4 | ((p >> 4) & 0xF));
                hist[b]++;
                sum[b][0] += (p >> 16) & 0xFF;
                sum[b][1] += (p >> 8) & 0xFF;
                sum[b][2] += p & 0xFF;
            }
        }
    }
    *bg = 0xFF000000u;
    if (nb == 0) {
        return INSIG_BG_NONE;
    }
    if (nt * 2 > nb) {
        return INSIG_BG_ALPHA;
    }
    for (i = 0; i < 4096; i++) {
        if (hist[i] && (best < 0 || hist[i] > hist[best])) {
            best = i;
        }
    }
    if (best >= 0 && (long)hist[best] * 10 > (long)nb * 6) {
        *bg = 0xFF000000u | ((sum[best][0] / (uint32_t)hist[best]) << 16) |
              ((sum[best][1] / (uint32_t)hist[best]) << 8) | (sum[best][2] / (uint32_t)hist[best]);
        return INSIG_BG_EDGE;
    }
    return nt ? INSIG_BG_ALPHA : INSIG_BG_NONE;
}

int insig_import_ex(const uint32_t *bgra, int w, int h, const insig_imp_opt_t *opt, insig_t *io,
                    insig_imp_info_t *info)
{
    static fcol_t col[INSIG_PX];
    static uint8_t cls[INSIG_PX]; /* 0 Grund (transparent/Rand), 1 Grund-Farbe ueberwiegt, 2 Inhalt */
    static uint8_t list[INSIG_PX][3];
    static int que[INSIG_PX];
    static int bins[4096];
    insig_imp_info_t inf;
    int bgk = INSIG_BG_NONE, cx = 0, cy = 0, cw = w, ch = h, tw, th, ox, oy, x, y, i, n = 0, nl = 0, k0, k1;
    int mode, qh = 0, qt = 0;
    uint32_t bg = 0xFF000000u;
    double sc;
    if (!bgra || !io || !opt || w <= 0 || h <= 0 || w > INSIG_IMPORT_MAX_DIM || h > INSIG_IMPORT_MAX_DIM) {
        return -1;
    }
    memset(&inf, 0, sizeof inf);
    if (opt->bg || opt->crop) {
        bgk = imp_detect_bg(bgra, w, h, &bg);
    }
    if (!opt->bg && bgk == INSIG_BG_EDGE && !opt->crop) {
        bgk = INSIG_BG_NONE;
    }
    if (opt->crop) { /* Rahmen um alles, was nicht Grund ist */
        int x0 = w, y0 = h, x1 = -1, y1 = -1;
        for (y = 0; y < h; y++) {
            const uint32_t *row = bgra + (size_t)y * (size_t)w;
            for (x = 0; x < w; x++) {
                if (!imp_is_bg(row[x], bgk, bg)) {
                    if (x < x0) x0 = x;
                    if (x > x1) x1 = x;
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                }
            }
        }
        if (x1 >= x0 && y1 >= y0) {
            cx = x0;
            cy = y0;
            cw = x1 - x0 + 1;
            ch = y1 - y0 + 1;
        }
    }
    if (!opt->bg && bgk == INSIG_BG_EDGE) {
        bgk = INSIG_BG_NONE; /* nur zum Zuschneiden erkannt, Randfarbe bleibt Inhalt */
    }
    sc = (double)INSIG_W / (double)(cw > ch ? cw : ch); /* nie strecken: laengere Seite = 64 */
    tw = (int)(cw * sc + 0.5);
    th = (int)(ch * sc + 0.5);
    tw = tw < 1 ? 1 : tw > INSIG_W ? INSIG_W : tw;
    th = th < 1 ? 1 : th > INSIG_H ? INSIG_H : th;
    ox = (INSIG_W - tw) / 2;
    oy = (INSIG_H - th) / 2;
    memset(cls, 0, sizeof cls);
    memset(col, 0, sizeof col);
    for (y = 0; y < th; y++) {
        int iy0, iy1;
        if (opt->sharp) {
            iy0 = cy + (int)(((double)y + 0.5) * ch / th);
            iy1 = iy0 + 1;
        } else {
            iy0 = cy + (int)((double)y * ch / th);
            iy1 = cy + (int)ceil((double)(y + 1) * ch / th - 1e-9);
        }
        if (iy0 >= cy + ch) iy0 = cy + ch - 1;
        if (iy1 > cy + ch) iy1 = cy + ch;
        if (iy1 <= iy0) iy1 = iy0 + 1; /* Hochskalieren: mindestens ein Quellpixel (keine Luecken) */
        for (x = 0; x < tw; x++) {
            double ar = 0, ag = 0, ab = 0, aw = 0, fr = 0, fg = 0, fb = 0, fw = 0;
            long cnt = 0, nfg = 0;
            int ix0, ix1, sx, sy, t = (oy + y) * INSIG_W + ox + x;
            if (opt->sharp) {
                ix0 = cx + (int)(((double)x + 0.5) * cw / tw);
                ix1 = ix0 + 1;
            } else {
                ix0 = cx + (int)((double)x * cw / tw);
                ix1 = cx + (int)ceil((double)(x + 1) * cw / tw - 1e-9);
            }
            if (ix0 >= cx + cw) ix0 = cx + cw - 1;
            if (ix1 > cx + cw) ix1 = cx + cw;
            if (ix1 <= ix0) ix1 = ix0 + 1;
            for (sy = iy0; sy < iy1; sy++) {
                for (sx = ix0; sx < ix1; sx++) {
                    uint32_t p = bgra[(size_t)sy * (size_t)w + (size_t)sx];
                    double a = (double)((p >> 24) & 0xFF) / 255.0;
                    cnt++;
                    ar += a * (double)((p >> 16) & 0xFF);
                    ag += a * (double)((p >> 8) & 0xFF);
                    ab += a * (double)(p & 0xFF);
                    aw += a;
                    if (!imp_is_bg(p, bgk, bg)) {
                        nfg++;
                        fr += a * (double)((p >> 16) & 0xFF);
                        fg += a * (double)((p >> 8) & 0xFF);
                        fb += a * (double)(p & 0xFF);
                        fw += a;
                    }
                }
            }
            if (cnt == 0 || aw < 0.5 * (double)cnt) {
                cls[t] = 0; /* ueberwiegend transparent */
            } else if (nfg * 2 < cnt || fw <= 0.0) {
                cls[t] = 1;
                col[t].r = (float)(ar / aw);
                col[t].g = (float)(ag / aw);
                col[t].b = (float)(ab / aw);
            } else {
                cls[t] = 2;
                col[t].r = (float)(fr / fw);
                col[t].g = (float)(fg / fw);
                col[t].b = (float)(fb / fw);
            }
        }
    }
    /* Grund-Farbe nur dort, wo sie vom Rand bzw. von transparenten Flaechen aus zusammenhaengt; eingeschlossene
     * Flaechen in Randfarbe (z. B. das Innere eines "O") bleiben Inhalt. */
    for (i = 0; i < INSIG_PX; i++) {
        x = i % INSIG_W;
        y = i / INSIG_W;
        if (cls[i] == 0 || (cls[i] == 1 && (x == ox || y == oy || x == ox + tw - 1 || y == oy + th - 1))) {
            if (cls[i] == 1) cls[i] = 0;
            que[qt++] = i;
        }
    }
    while (qh < qt) {
        static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
        int c = que[qh++], d;
        for (d = 0; d < 4; d++) {
            int xx = c % INSIG_W + dx[d], yy = c / INSIG_W + dy[d], nn;
            if (xx < 0 || yy < 0 || xx >= INSIG_W || yy >= INSIG_H) continue;
            nn = yy * INSIG_W + xx;
            if (cls[nn] == 1) {
                cls[nn] = 0;
                que[qt++] = nn;
            }
        }
    }
    /* Kontrast / Helligkeit */
    for (i = 0; i < INSIG_PX; i++) {
        if (cls[i]) {
            float f = (float)(100 + opt->contrast) / 100.0f, add = (float)opt->bright * 2.55f;
            float *c3[3];
            int c;
            c3[0] = &col[i].r;
            c3[1] = &col[i].g;
            c3[2] = &col[i].b;
            for (c = 0; c < 3; c++) {
                float v = (*c3[c] - 128.0f) * f + 128.0f + add;
                *c3[c] = v < 0.0f ? 0.0f : v > 255.0f ? 255.0f : v;
            }
            n++;
        }
    }
    /* Auto: kraeftige Farben (Fach 4 Bit je Kanal mit >= 1 % der Inhaltspixel) decken >= 75 % und sind <= 15 */
    memset(bins, 0, sizeof bins);
    for (i = 0; i < INSIG_PX; i++) {
        if (cls[i]) {
            int r = (int)col[i].r, g = (int)col[i].g, b = (int)col[i].b;
            bins[(r >> 4) << 8 | (g >> 4) << 4 | (b >> 4)]++;
        }
    }
    {
        int thr = n / 100 > 2 ? n / 100 : 2, nsig = 0, cov = 0;
        for (i = 0; i < 4096; i++) {
            if (bins[i] >= thr) {
                nsig++;
                cov += bins[i];
            }
        }
        inf.colors = nsig;
        mode = opt->mode;
        if (mode != INSIG_MODE_LOGO && mode != INSIG_MODE_PHOTO) {
            mode = (n == 0 || (nsig <= INSIG_NCOL - 1 && cov * 4 >= n * 3)) ? INSIG_MODE_LOGO : INSIG_MODE_PHOTO;
        }
    }
    for (i = 0; i < INSIG_PX; i++) {
        if (cls[i]) {
            list[nl][0] = (uint8_t)(col[i].r + 0.5f);
            list[nl][1] = (uint8_t)(col[i].g + 0.5f);
            list[nl][2] = (uint8_t)(col[i].b + 0.5f);
            nl++;
        }
    }
    io->pal[0] = insig_color_snap((opt->own_pal && opt->bg && bgk == INSIG_BG_EDGE) ? bg : io->pal[0]);
    if (opt->own_pal && mode == INSIG_MODE_LOGO) {
        /* kraeftige Farben direkt (Mittel der genauen Farben je Fach, nach Haeufigkeit); Rest der Palette bleibt */
        static long sr[4096], sg[4096], sb[4096];
        int thr = nl / 100 > 2 ? nl / 100 : 2, np = 0;
        memset(bins, 0, sizeof bins);
        memset(sr, 0, sizeof sr);
        memset(sg, 0, sizeof sg);
        memset(sb, 0, sizeof sb);
        for (i = 0; i < nl; i++) {
            int b = (list[i][0] >> 4) << 8 | (list[i][1] >> 4) << 4 | (list[i][2] >> 4);
            bins[b]++;
            sr[b] += list[i][0];
            sg[b] += list[i][1];
            sb[b] += list[i][2];
        }
        while (np < INSIG_NCOL - 1) {
            int best = -1, k, dup = 0;
            uint32_t c;
            for (i = 0; i < 4096; i++) {
                if (bins[i] >= thr && (best < 0 || bins[i] > bins[best])) best = i;
            }
            if (best < 0) break;
            c = insig_color_snap(0xFF000000u | ((uint32_t)(sr[best] / bins[best]) << 16) |
                                 ((uint32_t)(sg[best] / bins[best]) << 8) | (uint32_t)(sb[best] / bins[best]));
            bins[best] = 0;
            for (k = 1; k <= np; k++) {
                if (io->pal[k] == c) dup = 1;
            }
            if (!dup) io->pal[++np] = c;
        }
        if (np == 0 && nl > 0) { /* nur Randfarben-Rauschen: Mittel aller Inhaltspixel */
            uint32_t c[1];
            if (median_cut((const uint8_t(*)[3])list, nl, 1, c) == 1) io->pal[++np] = c[0];
        }
        for (i = np + 1; i < INSIG_NCOL; i++) io->pal[i] = insig_color_snap(io->pal[i]);
        k0 = 1;
        k1 = np > 0 ? np : 1;
    } else if (opt->own_pal) {
        uint32_t cols[INSIG_NCOL];
        int nc = median_cut((const uint8_t(*)[3])list, nl, INSIG_NCOL - 1, cols), k;
        for (k = 0; k < INSIG_NCOL - 1; k++) {
            io->pal[k + 1] = k < nc ? cols[k] : (nc > 0 ? cols[nc - 1] : insig_color_snap(io->pal[k + 1]));
        }
        k0 = 1;
        k1 = INSIG_NCOL - 1;
    } else {
        for (i = 1; i < INSIG_NCOL; i++) io->pal[i] = insig_color_snap(io->pal[i]);
        k0 = 0;
        k1 = INSIG_NCOL - 1;
    }
    if (mode == INSIG_MODE_LOGO) { /* leicht schaerfen (unscharfe Maske 3x3), nur fuer die Zuordnung - Palette bleibt kraeftig */
        static fcol_t tmp[INSIG_PX];
        memcpy(tmp, col, sizeof tmp);
        for (y = 0; y < INSIG_H; y++) {
            for (x = 0; x < INSIG_W; x++) {
                int t = y * INSIG_W + x, xx, yy, m = 0;
                float mr = 0, mg = 0, mb = 0;
                if (!cls[t]) continue;
                for (yy = y - 1; yy <= y + 1; yy++) {
                    for (xx = x - 1; xx <= x + 1; xx++) {
                        if (xx < 0 || yy < 0 || xx >= INSIG_W || yy >= INSIG_H || !cls[yy * INSIG_W + xx]) continue;
                        mr += tmp[yy * INSIG_W + xx].r;
                        mg += tmp[yy * INSIG_W + xx].g;
                        mb += tmp[yy * INSIG_W + xx].b;
                        m++;
                    }
                }
                if (m > 1) {
                    float r = tmp[t].r + 0.6f * (tmp[t].r - mr / (float)m);
                    float g = tmp[t].g + 0.6f * (tmp[t].g - mg / (float)m);
                    float b = tmp[t].b + 0.6f * (tmp[t].b - mb / (float)m);
                    col[t].r = r < 0.0f ? 0.0f : r > 255.0f ? 255.0f : r;
                    col[t].g = g < 0.0f ? 0.0f : g > 255.0f ? 255.0f : g;
                    col[t].b = b < 0.0f ? 0.0f : b > 255.0f ? 255.0f : b;
                }
            }
        }
    }
    for (y = 0; y < INSIG_H; y++) {
        for (x = 0; x < INSIG_W; x++) {
            int t = y * INSIG_W + x, k, r, g, b;
            float er, eg, eb;
            if (!cls[t]) {
                io->idx[t] = 0;
                continue;
            }
            r = (int)(col[t].r + 0.5f);
            g = (int)(col[t].g + 0.5f);
            b = (int)(col[t].b + 0.5f);
            r = r < 0 ? 0 : r > 255 ? 255 : r;
            g = g < 0 ? 0 : g > 255 ? 255 : g;
            b = b < 0 ? 0 : b > 255 ? 255 : b;
            k = nearest(io->pal, k0, k1, r, g, b);
            io->idx[t] = (uint8_t)k;
            if (mode != INSIG_MODE_PHOTO) continue;
            er = col[t].r - (float)((io->pal[k] >> 16) & 0xFF);
            eg = col[t].g - (float)((io->pal[k] >> 8) & 0xFF);
            eb = col[t].b - (float)(io->pal[k] & 0xFF);
#define FS_ADD(dx, dy, f)                                                                \
    do {                                                                                 \
        int xx = x + (dx), yy = y + (dy);                                                \
        if (xx >= 0 && xx < INSIG_W && yy < INSIG_H && cls[yy * INSIG_W + xx]) {         \
            col[yy * INSIG_W + xx].r += er * (f);                                        \
            col[yy * INSIG_W + xx].g += eg * (f);                                        \
            col[yy * INSIG_W + xx].b += eb * (f);                                        \
        }                                                                                \
    } while (0)
            FS_ADD(1, 0, 7.0f / 16.0f);
            FS_ADD(-1, 1, 3.0f / 16.0f);
            FS_ADD(0, 1, 5.0f / 16.0f);
            FS_ADD(1, 1, 1.0f / 16.0f);
#undef FS_ADD
        }
    }
    inf.mode = mode;
    inf.bg = bgk;
    inf.bg_rgb = bg;
    inf.cx = cx;
    inf.cy = cy;
    inf.cw = cw;
    inf.ch = ch;
    if (info) *info = inf;
    return 0;
}

/* W560: erzeugte Testbilder (keine fremden Bilder). Logo: 200x120, Schild 80x60 bei (60,30) rot mit blauer Scheibe
 * (Rand geglaettet) und weissem Fenster 10x10 in der Mitte; Grund transparent (white_bg=0) bzw. deckend weiss. */
void insig_test_logo(uint32_t *px, int white_bg)
{
    int x, y;
    for (y = 0; y < 120; y++) {
        for (x = 0; x < 200; x++) {
            uint32_t c = white_bg ? 0xFFFFFFFFu : 0x00000000u;
            if (x >= 60 && x < 140 && y >= 30 && y < 90) {
                int s, in = 0;
                for (s = 0; s < 16; s++) { /* 4x4 Abtastung fuer den Scheibenrand */
                    double fx = x + (s % 4 + 0.5) / 4.0 - 100.0, fy = y + (s / 4 + 0.5) / 4.0 - 60.0;
                    in += fx * fx + fy * fy < 22.0 * 22.0;
                }
                c = 0xFF000000u | ((uint32_t)((0xD8 * (16 - in) + 0x20 * in) / 16) << 16) |
                    ((uint32_t)((0x18 * (16 - in) + 0x40 * in) / 16) << 8) | (uint32_t)((0x18 * (16 - in) + 0xE8 * in) / 16);
                if (x >= 95 && x < 105 && y >= 55 && y < 65) c = 0xFFFFFFFFu;
            }
            px[y * 200 + x] = c;
        }
    }
}

/* Foto-Ersatz: 160x120 deckend, Verlaeufe in allen Kanaelen und weiche Flecken (kein einfarbiger Rand). */
void insig_test_photo(uint32_t *px)
{
    int x, y;
    for (y = 0; y < 120; y++) {
        for (x = 0; x < 160; x++) {
            double d = sqrt((double)((x - 50) * (x - 50) + (y - 70) * (y - 70)));
            int r = x * 255 / 159, g = y * 255 / 119, b = (int)(127.0 + 120.0 * cos(d / 9.0));
            px[y * 160 + x] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)(b & 0xFF);
        }
    }
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_insig_test.inc"
#endif
