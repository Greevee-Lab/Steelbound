/* launcher_wpreset.c - W873 LOADOUT-DEFAULTS (#263): Kern "Jetzt uebernehmen" / "Rueckgaengig" (ohne Fenster).
 * Beschreibung: launcher_wpreset.h. Dateiformat und Regeln: harness/src/loc_wpreset_file.h. ASCII-Quelltext. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "launcher_wpreset.h"
#include "loc_wpreset_file.h"

static const wchar_t *const kNames[3] = { L"CAMPUSER", L"LIVEUSER", L"LINKUSER" };
#define LWPL_TITLE L"TDATA\\43430009"
#define LWPL_BKDIR L"_backup"
#define LWPL_MANIFEST L"manifest.txt"
#define LWPL_UNDONE L"undone.txt"
#define LWPL_MAXF 32

static void seterr(char *err, size_t cap, const char *m)
{
    if (err && cap) strcpy_s(err, cap, m);
}

/* ganze Datei lesen (hoechstens max Byte). 1 = ok. */
static int rd_file(const wchar_t *p, uint8_t *buf, size_t max, size_t *n)
{
    HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    LARGE_INTEGER sz;
    DWORD got = 0;
    int ok;
    *n = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    ok = GetFileSizeEx(h, &sz) && sz.QuadPart >= 0 && (ULONGLONG)sz.QuadPart <= max &&
         ReadFile(h, buf, (DWORD)sz.QuadPart, &got, NULL) && got == (DWORD)sz.QuadPart;
    CloseHandle(h);
    if (ok) *n = got;
    return ok;
}

/* Datei neu schreiben: erst <p>.w873tmp, dann ersetzen; danach Rueckleseprobe. 1 = ok. */
static int wr_file(const wchar_t *p, const uint8_t *buf, size_t n)
{
    static uint8_t chk[LWPF_SIZE + 16];
    wchar_t t[600];
    HANDLE h;
    DWORD put = 0;
    size_t got;
    int ok;
    if (_snwprintf_s(t, 600, _TRUNCATE, L"%s.w873tmp", p) < 0) return 0;
    h = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(h, buf, (DWORD)n, &put, NULL) && put == (DWORD)n && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok || !MoveFileExW(t, p, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(t);
        return 0;
    }
    return n <= sizeof chk && rd_file(p, chk, sizeof chk, &got) && got == n && memcmp(chk, buf, n) == 0;
}

int lwpl_table_load(const wchar_t *path, lwp_entry *e, int cap, int *badlines)
{
    FILE *f = NULL;
    char line[256];
    int n = 0;
    if (badlines) *badlines = 0;
    if (!path || !path[0] || _wfopen_s(&f, path, L"rb") != 0 || !f) return -1;
    for (;;) {
        lwp_entry x;
        const int g = lwp_read_line(f, line, (int)sizeof line);
        const int r = g < 0 ? -1 : g == 0 ? 0 : lwp_parse_line(line, &x);
        if (g == 0) break;
        if (r < 0 && badlines) (*badlines)++;
        if (r > 0 && n < cap) e[n++] = x;
    }
    fclose(f);
    return n;
}

int lwpl_find(const wchar_t *hdd, wchar_t rel[][160], int cap)
{
    wchar_t pat[700], p[900];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = 0, k;
    _snwprintf_s(pat, 700, _TRUNCATE, L"%s\\" LWPL_TITLE L"\\*", hdd);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        for (k = 0; k < 3 && n < cap; k++) {
            DWORD a;
            _snwprintf_s(p, 900, _TRUNCATE, L"%s\\" LWPL_TITLE L"\\%s\\%s", hdd, fd.cFileName, kNames[k]);
            a = GetFileAttributesW(p);
            if (a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY) &&
                _snwprintf_s(rel[n], 160, _TRUNCATE, LWPL_TITLE L"\\%s\\%s", fd.cFileName, kNames[k]) > 0)
                n++;
        }
    } while (n < cap && FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

/* Neuer Sicherungsordner (loadouts-JJJJMMTT-hhmmss[-n]) mit geoeffnetem Manifest (Kopfzeile geschrieben). */
static FILE *bk_open(const wchar_t *hdd, wchar_t *dir, size_t dcap, char *err, size_t ecap)
{
    wchar_t p[900];
    FILE *mf = NULL;
    SYSTEMTIME tm;
    int i;
    _snwprintf_s(dir, dcap, _TRUNCATE, L"%s\\" LWPL_BKDIR, hdd);
    CreateDirectoryW(dir, NULL);
    GetLocalTime(&tm);
    for (i = 0; i < 100; i++) {
        _snwprintf_s(dir, dcap, _TRUNCATE, L"%s\\" LWPL_BKDIR L"\\" LWPL_BKPFX L"%04u%02u%02u-%02u%02u%02u%s%.0d", hdd,
                     tm.wYear, tm.wMonth, tm.wDay, tm.wHour, tm.wMinute, tm.wSecond, i ? L"-" : L"", i);
        if (CreateDirectoryW(dir, NULL)) break;
        if (GetLastError() != ERROR_ALREADY_EXISTS) i = 100;
    }
    if (i >= 100) {
        seterr(err, ecap, "backup folder");
        return NULL;
    }
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\" LWPL_MANIFEST, dir);
    if (_wfopen_s(&mf, p, L"wb") != 0 || !mf) {
        seterr(err, ecap, "backup manifest");
        return NULL;
    }
    fputs("# W873 Community default loadouts: Sicherung vor \"Apply now\" (Datei<TAB>Pfad<TAB>FNV-1a 64 danach)\r\n", mf);
    return mf;
}

int lwpl_bk_mark(const wchar_t *hdd, wchar_t *bk, size_t bkcap, char *err, size_t ecap)
{
    wchar_t dir[800];
    FILE *mf;
    if (bk && bkcap) bk[0] = 0;
    seterr(err, ecap, "");
    if (!(mf = bk_open(hdd, dir, 800, err, ecap))) return -1;
    fputs("# W892: keine Pilotdatei geaendert - Sicherung nur fuer die vorher aktive VT-Konfiguration\r\n", mf);
    if (fclose(mf) != 0) {
        seterr(err, ecap, "backup manifest");
        return -1;
    }
    if (bk && bkcap) wcscpy_s(bk, bkcap, dir);
    return 0;
}

int lwpl_apply(const wchar_t *hdd, const lwp_entry *e, int ne, wchar_t *bk, size_t bkcap, lwpl_res *r, char *err,
               size_t ecap)
{
    static uint8_t org[LWPL_MAXF][LWPF_SIZE], neu[LWPL_MAXF][LWPF_SIZE];
    wchar_t rel[LWPL_MAXF][160], p[900], dir[800];
    int todo[LWPL_MAXF], nf, i, nw = 0;
    FILE *mf = NULL;
    memset(r, 0, sizeof *r);
    if (bk && bkcap) bk[0] = 0;
    seterr(err, ecap, "");
    nf = lwpl_find(hdd, rel, LWPL_MAXF);
    r->files = nf;
    for (i = 0; i < nf; i++) {
        size_t n;
        int s, b, c;
        todo[i] = 0;
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\%s", hdd, rel[i]);
        if (!rd_file(p, org[i], LWPF_SIZE, &n) || lwpf_check(org[i], n) != LWPF_OK) {
            r->foreign++;
            continue;
        }
        memcpy(neu[i], org[i], LWPF_SIZE);
        lwpf_apply(neu[i], e, ne, NULL, &s, &b, &c);
        r->set += s;
        r->bad += b;
        if (c == 0) {
            r->unchanged++;
            continue;
        }
        todo[i] = 1;
        nw++;
    }
    if (nw == 0) return 1;
    /* Sicherung zuerst (scheitert sie, wird nichts geschrieben) */
    if (!(mf = bk_open(hdd, dir, 800, err, ecap))) return -1;
    for (i = 0; i < nf; i++) {
        char r8[400];
        if (!todo[i]) continue;
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\f%02d.bin", dir, i);
        if (!wr_file(p, org[i], LWPF_SIZE)) {
            fclose(mf);
            seterr(err, ecap, "backup copy");
            return -1;
        }
        WideCharToMultiByte(CP_UTF8, 0, rel[i], -1, r8, (int)sizeof r8, NULL, NULL);
        fprintf(mf, "f%02d.bin\t%s\t%016llx\r\n", i, r8, (unsigned long long)lwpf_fnv(neu[i], LWPF_SIZE));
    }
    if (fclose(mf) != 0) {
        seterr(err, ecap, "backup manifest");
        return -1;
    }
    if (bk && bkcap) wcscpy_s(bk, bkcap, dir);
    for (i = 0; i < nf; i++) {
        if (!todo[i]) continue;
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\%s", hdd, rel[i]);
        if (!wr_file(p, neu[i], LWPF_SIZE)) {
            seterr(err, ecap, "write save file (backup kept)");
            return -1;
        }
        r->written++;
    }
    return 0;
}

static int lwpl_bk_newer(const wchar_t *a, const wchar_t *b)
{
    const int c = wcsncmp(a, b, 24); /* "loadouts-" + JJJJMMTT-hhmmss */
    if (c != 0) return c > 0;
    return wcslen(a) != wcslen(b) ? wcslen(a) > wcslen(b) : wcscmp(a, b) > 0;
}

int lwpl_undo_find(const wchar_t *hdd, wchar_t *bk, size_t bkcap)
{
    wchar_t pat[800], best[MAX_PATH] = L"", p[1000];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    _snwprintf_s(pat, 800, _TRUNCATE, L"%s\\" LWPL_BKDIR L"\\" LWPL_BKPFX L"*", hdd);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\" LWPL_BKDIR L"\\%s\\" LWPL_UNDONE, hdd, fd.cFileName);
        if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) continue;
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\" LWPL_BKDIR L"\\%s\\" LWPL_MANIFEST, hdd, fd.cFileName);
        if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) continue;
        /* Namen loadouts-JJJJMMTT-hhmmss[-n]: juengste = groesste Zeit, bei gleicher Zeit der groesste Zusatz n */
        if (!best[0] || lwpl_bk_newer(fd.cFileName, best)) wcscpy_s(best, MAX_PATH, fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (!best[0]) return 0;
    if (bk && bkcap) _snwprintf_s(bk, bkcap, _TRUNCATE, L"%s\\" LWPL_BKDIR L"\\%s", hdd, best);
    return 1;
}

int lwpl_undo(const wchar_t *hdd, wchar_t *bk, size_t bkcap, lwpl_res *r, char *err, size_t ecap)
{
    static uint8_t cur[LWPF_SIZE + 16], old[LWPF_SIZE + 16];
    wchar_t dir[MAX_PATH + 100], p[1000], rel[400], fn[40];
    char line[600];
    FILE *mf = NULL;
    int bad = 0;
    memset(r, 0, sizeof *r);
    seterr(err, ecap, "");
    if (!lwpl_undo_find(hdd, dir, MAX_PATH + 100)) return 1;
    if (bk && bkcap) wcscpy_s(bk, bkcap, dir);
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\" LWPL_MANIFEST, dir);
    if (_wfopen_s(&mf, p, L"rb") != 0 || !mf) {
        seterr(err, ecap, "backup manifest");
        return -1;
    }
    while (fgets(line, sizeof line, mf)) {
        char f8[40], r8[400];
        unsigned long long after;
        size_t nc, no;
        if (line[0] == '#' || sscanf_s(line, "%39[^\t]\t%399[^\t]\t%llx", f8, (unsigned)sizeof f8, r8, (unsigned)sizeof r8,
                                       &after) != 3)
            continue;
        r->files++;
        MultiByteToWideChar(CP_UTF8, 0, f8, -1, fn, 40);
        MultiByteToWideChar(CP_UTF8, 0, r8, -1, rel, 400);
        if (wcsstr(rel, L"..") || wcschr(fn, L'\\') || wcschr(fn, L'/')) {
            bad++;
            continue;
        }
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\%s", dir, fn);
        if (!rd_file(p, old, sizeof old, &no) || no != LWPF_SIZE) {
            bad++;
            continue;
        }
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\%s", hdd, rel);
        if (!rd_file(p, cur, sizeof cur, &nc) || nc != LWPF_SIZE || lwpf_fnv(cur, nc) != after) {
            r->changed++; /* seit dem Uebernehmen gespielt/geaendert: nicht zuruecksetzen */
            continue;
        }
        if (!wr_file(p, old, LWPF_SIZE)) {
            bad++;
            continue;
        }
        r->written++;
    }
    fclose(mf);
    if (bad) {
        seterr(err, ecap, "restore failed (backup kept)");
        return -1;
    }
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\" LWPL_UNDONE, dir);
    if (_wfopen_s(&mf, p, L"wb") == 0 && mf) {
        fprintf(mf, "undone: %d restored, %d changed since (kept)\r\n", r->written, r->changed);
        fclose(mf);
    }
    return 0;
}

void lwpl_active_hdd(const wchar_t *orig, wchar_t *out, size_t cap)
{
    wchar_t alt[600], p[700];
    char mk[700], oa[700];
    size_t n = 0;
    FILE *f = NULL;
    DWORD k = GetEnvironmentVariableW(L"LOCALAPPDATA", alt, 520);
    wcscpy_s(out, cap, orig);
    if (k == 0 || k >= 520) return;
    wcscat_s(alt, 600, L"\\Steelbound\\loc_save");
    _snwprintf_s(p, 700, _TRUNCATE, L"%s\\steelbound_loc_save.txt", alt); /* LS_MARK (krnl_file.c, W434) */
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return;
    n = fread(mk, 1, sizeof mk - 1, f);
    fclose(f);
    mk[n] = 0;
    while (n && (mk[n - 1] == '\r' || mk[n - 1] == '\n' || mk[n - 1] == ' ')) mk[--n] = 0;
    /* Der Client merkt den urspruenglichen Ordner in der ANSI-Codepage (g_cfg.hdd_root, Schraegstriche -> \) */
    if (!WideCharToMultiByte(CP_ACP, 0, orig, -1, oa, (int)sizeof oa, NULL, NULL)) return;
    for (n = 0; oa[n]; n++)
        if (oa[n] == '/') oa[n] = '\\';
    while (n > 3 && oa[n - 1] == '\\') oa[--n] = 0;
    if (_stricmp(mk, oa) == 0) wcscpy_s(out, cap, alt);
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_wpreset_test.inc"
#endif

/* Test-CLI (Test-Launcher): --loadouts-apply HDD TABELLE | --loadouts-undo HDD. 0 = ok/nichts zu tun, 1 = Fehler. */
int lwpl_cli(int undo, const char *hdd_u8, const char *table_u8)
{
    static lwp_entry e[LWPL_MAXE];
    wchar_t hdd[700], tp[700], bk[MAX_PATH + 100] = L"";
    char err[160] = "", bk8[800];
    lwpl_res r;
    int rc, ne = 0, bad = 0;
    if (!hdd_u8 || (!undo && !table_u8)) {
        printf("loadouts: --loadouts-apply HDD TABLE | --loadouts-undo HDD\n");
        return 1;
    }
    MultiByteToWideChar(CP_UTF8, 0, hdd_u8, -1, hdd, 700);
    if (!undo) {
        MultiByteToWideChar(CP_UTF8, 0, table_u8, -1, tp, 700);
        ne = lwpl_table_load(tp, e, LWPL_MAXE, &bad);
        if (ne <= 0) {
            printf("loadouts: table not readable or empty\n");
            return 1;
        }
        rc = lwpl_apply(hdd, e, ne, bk, MAX_PATH + 100, &r, err, sizeof err);
    } else {
        rc = lwpl_undo(hdd, bk, MAX_PATH + 100, &r, err, sizeof err);
    }
    WideCharToMultiByte(CP_UTF8, 0, bk, -1, bk8, (int)sizeof bk8, NULL, NULL);
    printf("loadouts-%s: rc=%d entries=%d badlines=%d files=%d written=%d unchanged=%d foreign=%d changed=%d set=%d invalid=%d "
           "backup=%s%s%s\n", undo ? "undo" : "apply", rc, ne, bad, r.files, r.written, r.unchanged, r.foreign, r.changed,
           r.set, r.bad, bk8, err[0] ? " err=" : "", err);
    return rc < 0 ? 1 : 0;
}
