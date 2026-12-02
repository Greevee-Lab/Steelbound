/* music_lib.c - W601 BOOMBOX-OWN (#159): Musikbibliothek der BOOM BOX (s. music_lib.h).
 * Reines C (CRT + Win32-Dateizugriff); Client und Launcher teilen den Code. */
#define WIN32_LEAN_AND_MEAN
#include "music_lib.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ml_u8_to_w(const char *s, wchar_t *w, int cap)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, w, cap);
    if (n <= 0) {
        n = MultiByteToWideChar(CP_ACP, 0, s, -1, w, cap); /* Rueckfall: ANSI */
    }
    if (n <= 0 && cap > 0) {
        w[0] = 0;
    }
    return n > 0 ? 0 : -1;
}

void ml_init(ml_lib_t *l)
{
    memset(l, 0, sizeof *l);
    l->version = 1;
    l->sb_tape = 1;
    l->next_id = 1;
}

void ml_free(ml_lib_t *l)
{
    int i;
    for (i = 0; i < l->n; i++) {
        free(l->st[i].t);
    }
    ml_init(l);
}

static void ml_trim(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
        s[--n] = 0;
    }
    if (s[0] == ' ' || s[0] == '\t') {
        size_t k = strspn(s, " \t");
        memmove(s, s + k, strlen(s + k) + 1);
    }
}

static void ml_clean_name(char *s)
{
    char *p;
    for (p = s; *p; p++) {
        if ((unsigned char)*p < 0x20) {
            *p = ' ';
        }
    }
    ml_trim(s);
}

static int ml_track_push(ml_st_t *s, const char *path)
{
    if (s->n >= ML_MAX_TRACKS) {
        return -1;
    }
    if (s->n >= s->cap) {
        int nc = s->cap ? s->cap * 2 : 16;
        void *q;
        if (nc > ML_MAX_TRACKS) {
            nc = ML_MAX_TRACKS;
        }
        q = realloc(s->t, (size_t)nc * ML_PATH);
        if (!q) {
            return -1;
        }
        s->t = (char (*)[ML_PATH])q;
        s->cap = nc;
    }
    strncpy_s(s->t[s->n], ML_PATH, path, _TRUNCATE);
    return s->n++;
}

static uint32_t ml_free_id(const ml_lib_t *l, uint32_t want)
{
    uint32_t id = want ? want : 1;
    int guard = 0;
    for (;;) {
        int i, used = 0;
        if (id == 0 || id > 0xFFFFu) {
            id = 1;
        }
        for (i = 0; i < l->n; i++) {
            if (l->st[i].id == id) {
                used = 1;
            }
        }
        if (!used || ++guard > 0x10000) {
            return id;
        }
        id++;
    }
}

int ml_add_st(ml_lib_t *l, const char *name)
{
    ml_st_t *s;
    if (l->n >= ML_MAX_ST) {
        return -1;
    }
    s = &l->st[l->n];
    memset(s, 0, sizeof *s);
    s->id = ml_free_id(l, l->next_id);
    l->next_id = s->id + 1 > 0xFFFFu ? 1 : s->id + 1;
    strncpy_s(s->name, sizeof s->name, (name && *name) ? name : "Soundtrack", _TRUNCATE);
    ml_clean_name(s->name);
    if (!s->name[0]) {
        strcpy_s(s->name, sizeof s->name, "Soundtrack");
    }
    return l->n++;
}

int ml_del_st(ml_lib_t *l, int si)
{
    if (si < 0 || si >= l->n) {
        return -1;
    }
    free(l->st[si].t);
    memmove(&l->st[si], &l->st[si + 1], (size_t)(l->n - si - 1) * sizeof l->st[0]);
    l->n--;
    memset(&l->st[l->n], 0, sizeof l->st[0]);
    if (l->sb_tape > si + 1) {
        l->sb_tape--;
    } else if (l->sb_tape == si + 1) {
        l->sb_tape = 1;
    }
    return 0;
}

int ml_move_st(ml_lib_t *l, int si, int dir)
{
    int j = si + (dir < 0 ? -1 : 1);
    ml_st_t t;
    if (si < 0 || si >= l->n || j < 0 || j >= l->n) {
        return si;
    }
    t = l->st[si];
    l->st[si] = l->st[j];
    l->st[j] = t;
    if (l->sb_tape == si + 1) {
        l->sb_tape = j + 1;
    } else if (l->sb_tape == j + 1) {
        l->sb_tape = si + 1;
    }
    return j;
}

int ml_add_track(ml_lib_t *l, int si, const char *path)
{
    int i;
    ml_st_t *s;
    if (si < 0 || si >= l->n || !path || !*path || strlen(path) >= ML_PATH) {
        return -1;
    }
    s = &l->st[si];
    for (i = 0; i < s->n; i++) {
        if (_stricmp(s->t[i], path) == 0) {
            return -1; /* doppelt */
        }
    }
    return ml_track_push(s, path);
}

int ml_del_track(ml_lib_t *l, int si, int ti)
{
    ml_st_t *s;
    if (si < 0 || si >= l->n || ti < 0 || ti >= l->st[si].n) {
        return -1;
    }
    s = &l->st[si];
    memmove(s->t[ti], s->t[ti + 1], (size_t)(s->n - ti - 1) * ML_PATH);
    s->n--;
    return 0;
}

int ml_move_track(ml_lib_t *l, int si, int ti, int dir)
{
    ml_st_t *s;
    int j;
    char tmp[ML_PATH];
    if (si < 0 || si >= l->n) {
        return ti;
    }
    s = &l->st[si];
    j = ti + (dir < 0 ? -1 : 1);
    if (ti < 0 || ti >= s->n || j < 0 || j >= s->n) {
        return ti;
    }
    memcpy(tmp, s->t[ti], ML_PATH);
    memcpy(s->t[ti], s->t[j], ML_PATH);
    memcpy(s->t[j], tmp, ML_PATH);
    return j;
}

int ml_sb_tape_index(const ml_lib_t *l)
{
    if (l->n <= 0) {
        return -1;
    }
    return (l->sb_tape >= 1 && l->sb_tape <= l->n) ? l->sb_tape - 1 : 0;
}

int ml_total_tracks(const ml_lib_t *l)
{
    int i, n = 0;
    for (i = 0; i < l->n; i++) {
        n += l->st[i].n;
    }
    return n;
}

int ml_parse(ml_lib_t *l, const char *text, size_t n)
{
    const char *p = text, *end = text + n;
    ml_st_t *cur = NULL;
    ml_free(l);
    if (n >= 3 && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
        p += 3; /* UTF-8-BOM */
    }
    while (p < end) {
        char line[ML_PATH + 64];
        const char *e = p;
        size_t k;
        char *eq;
        while (e < end && *e != '\n') {
            e++;
        }
        k = (size_t)(e - p);
        if (k >= sizeof line) {
            k = sizeof line - 1;
        }
        memcpy(line, p, k);
        line[k] = 0;
        p = e < end ? e + 1 : end;
        ml_trim(line);
        if (!line[0] || line[0] == '#' || line[0] == ';') {
            continue;
        }
        if (_stricmp(line, "[soundtrack]") == 0) {
            cur = NULL;
            if (l->n < ML_MAX_ST) { /* ID 0 = noch offen (am Ende vergeben, damit keine IDs verbraucht werden) */
                cur = &l->st[l->n++];
                memset(cur, 0, sizeof *cur);
                strcpy_s(cur->name, sizeof cur->name, "Soundtrack");
            }
            continue;
        }
        eq = strchr(line, '=');
        if (!eq) {
            continue;
        }
        *eq = 0;
        ml_trim(line);
        {
            char *v = eq + 1;
            ml_trim(v);
            if (!cur) {
                if (strcmp(line, "version") == 0) {
                    l->version = atoi(v);
                } else if (strcmp(line, "sb_tape") == 0) {
                    l->sb_tape = atoi(v);
                } else if (strcmp(line, "next_id") == 0) {
                    l->next_id = (uint32_t)strtoul(v, NULL, 10);
                }
            } else if (strcmp(line, "id") == 0) {
                uint32_t id = (uint32_t)strtoul(v, NULL, 10);
                int i, dup = 0;
                for (i = 0; i < l->n; i++) {
                    if (&l->st[i] != cur && l->st[i].id == id) {
                        dup = 1;
                    }
                }
                if (id >= 1 && id <= 0xFFFFu && !dup) {
                    cur->id = id;
                }
            } else if (strcmp(line, "name") == 0) {
                strncpy_s(cur->name, sizeof cur->name, v, _TRUNCATE);
                ml_clean_name(cur->name);
            } else if (strcmp(line, "track") == 0 && v[0]) {
                ml_track_push(cur, v);
            }
        }
    }
    {
        int i;
        uint32_t maxid = 0;
        for (i = 0; i < l->n; i++) {
            if (l->st[i].id > maxid) {
                maxid = l->st[i].id;
            }
            if (!l->st[i].name[0]) {
                strcpy_s(l->st[i].name, sizeof l->st[i].name, "Soundtrack");
            }
        }
        if (l->next_id <= maxid) {
            l->next_id = maxid + 1;
        }
        if (l->next_id == 0 || l->next_id > 0xFFFFu) {
            l->next_id = 1;
        }
        for (i = 0; i < l->n; i++) { /* fehlende/doppelte IDs neu vergeben */
            if (l->st[i].id == 0) {
                l->st[i].id = ml_free_id(l, l->next_id);
                l->next_id = l->st[i].id + 1 > 0xFFFFu ? 1 : l->st[i].id + 1;
            }
        }
    }
    return 0;
}

int ml_load(ml_lib_t *l, const char *path_u8)
{
    wchar_t w[ML_PATH];
    HANDLE h;
    DWORD sz, got = 0;
    char *buf;
    int rc;
    ml_init(l);
    if (!path_u8 || !*path_u8 || ml_u8_to_w(path_u8, w, ML_PATH) != 0) {
        return -1;
    }
    h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? 1 : -1;
    }
    {
        LARGE_INTEGER li; /* GetFileSizeEx: im Launcher schon importiert (keine neuen Importe) */
        if (!GetFileSizeEx(h, &li) || li.QuadPart > 16 * 1024 * 1024) {
            CloseHandle(h);
            return -1;
        }
        sz = (DWORD)li.QuadPart;
    }
    buf = (char *)malloc(sz + 1);
    if (!buf) {
        CloseHandle(h);
        return -1;
    }
    if (!ReadFile(h, buf, sz, &got, NULL) || got != sz) {
        free(buf);
        CloseHandle(h);
        return -1;
    }
    CloseHandle(h);
    buf[sz] = 0;
    rc = ml_parse(l, buf, sz);
    free(buf);
    return rc;
}

char *ml_format(const ml_lib_t *l)
{
    size_t cap = 512, n = 0;
    int i, j;
    char *o;
    for (i = 0; i < l->n; i++) {
        cap += 64 + ML_NAME + (size_t)l->st[i].n * (ML_PATH + 8);
    }
    o = (char *)malloc(cap);
    if (!o) {
        return NULL;
    }
#define ML_PUT(...) do { int m_ = _snprintf_s(o + n, cap - n, _TRUNCATE, __VA_ARGS__); if (m_ > 0) n += (size_t)m_; } while (0)
    ML_PUT("# Steelbound BOOM BOX (own music). UTF-8. Managed by the launcher (page Music).\r\n");
    ML_PUT("version=1\r\nsb_tape=%d\r\nnext_id=%u\r\n", l->sb_tape, l->next_id);
    for (i = 0; i < l->n; i++) {
        const ml_st_t *s = &l->st[i];
        ML_PUT("\r\n[soundtrack]\r\nid=%u\r\nname=%s\r\n", s->id, s->name);
        for (j = 0; j < s->n; j++) {
            ML_PUT("track=%s\r\n", s->t[j]);
        }
    }
#undef ML_PUT
    return o;
}

static void ml_mkdirs_w(const wchar_t *file)
{
    wchar_t d[ML_PATH];
    wchar_t *p;
    wcsncpy_s(d, ML_PATH, file, _TRUNCATE);
    p = wcsrchr(d, L'\\');
    if (!p) {
        p = wcsrchr(d, L'/');
    }
    if (!p) {
        return;
    }
    *p = 0;
    for (p = d; *p; p++) {
        if ((*p == L'\\' || *p == L'/') && p > d && p[-1] != L':') {
            wchar_t c = *p;
            *p = 0;
            CreateDirectoryW(d, NULL);
            *p = c;
        }
    }
    CreateDirectoryW(d, NULL);
}

int ml_save(const ml_lib_t *l, const char *path_u8)
{
    wchar_t w[ML_PATH], t[ML_PATH + 8];
    HANDLE h;
    DWORD put = 0;
    char *txt;
    int ok;
    if (!path_u8 || !*path_u8 || ml_u8_to_w(path_u8, w, ML_PATH) != 0) {
        return -1;
    }
    txt = ml_format(l);
    if (!txt) {
        return -1;
    }
    ml_mkdirs_w(w);
    _snwprintf_s(t, ML_PATH + 8, _TRUNCATE, L"%s.tmp", w);
    h = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        free(txt);
        return -1;
    }
    ok = WriteFile(h, txt, (DWORD)strlen(txt), &put, NULL) && put == (DWORD)strlen(txt);
    CloseHandle(h);
    free(txt);
    if (!ok || !MoveFileExW(t, w, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(t);
        return -1;
    }
    return 0;
}

int ml_sniff(const uint8_t *b, size_t n)
{
    static const uint8_t asf[8] = { 0x30, 0x26, 0xB2, 0x75, 0x8E, 0x66, 0xCF, 0x11 };
    if (!b || n < 4) {
        return ML_FMT_UNKNOWN;
    }
    if (n >= 12 && memcmp(b, "RIFF", 4) == 0 && memcmp(b + 8, "WAVE", 4) == 0) {
        return ML_FMT_WAV;
    }
    if (memcmp(b, "OggS", 4) == 0) {
        return ML_FMT_OGG;
    }
    if (memcmp(b, "fLaC", 4) == 0) {
        return ML_FMT_FLAC;
    }
    if (n >= 8 && memcmp(b, asf, 8) == 0) {
        return ML_FMT_WMA;
    }
    if (n >= 10 && memcmp(b, "ID3", 3) == 0) {
        /* ID3v2 vor MP3 (oder selten FLAC): Groesse syncsafe, Rest unbekannt -> MP3 annehmen */
        return ML_FMT_MP3;
    }
    if (b[0] == 0xFF && (b[1] & 0xE0) == 0xE0 && (b[1] & 0x06) != 0 && (b[2] & 0xF0) != 0xF0 &&
        (b[2] & 0x0C) != 0x0C) {
        return ML_FMT_MP3; /* MPEG-Audio-Rahmenkopf (Layer I-III, gueltige Bitrate/Rate) */
    }
    return ML_FMT_UNKNOWN;
}

int ml_probe(const char *path_u8)
{
    wchar_t w[ML_PATH];
    HANDLE h;
    uint8_t b[64];
    DWORD got = 0;
    if (!path_u8 || ml_u8_to_w(path_u8, w, ML_PATH) != 0) {
        return ML_FMT_MISSING;
    }
    h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return ML_FMT_MISSING;
    }
    if (!ReadFile(h, b, sizeof b, &got, NULL)) {
        got = 0;
    }
    CloseHandle(h);
    return ml_sniff(b, got);
}

const char *ml_fmt_name(int fmt)
{
    static const char *const nm[ML_FMT_N] = { "?", "WAV", "MP3", "OGG", "FLAC", "WMA", "missing" };
    return (fmt >= 0 && fmt < ML_FMT_N) ? nm[fmt] : "?";
}

int ml_ext_ok(const char *path_u8)
{
    static const char *const ext[] = { ".mp3", ".ogg", ".oga", ".flac", ".wav", ".wma", NULL };
    const char *d = path_u8 ? strrchr(path_u8, '.') : NULL;
    int i;
    if (!d || strchr(d, '\\') || strchr(d, '/')) {
        return 0;
    }
    for (i = 0; ext[i]; i++) {
        if (_stricmp(d, ext[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

void ml_display_name(const char *path_u8, char *out, size_t cap)
{
    const char *b = path_u8 ? path_u8 : "";
    const char *s1 = strrchr(b, '\\'), *s2 = strrchr(b, '/');
    char *d;
    if (s2 > s1) {
        s1 = s2;
    }
    strncpy_s(out, cap, s1 ? s1 + 1 : b, _TRUNCATE);
    d = strrchr(out, '.');
    if (d && d != out) {
        *d = 0;
    }
}

void ml_default_path(const char *data_root, char *out, size_t cap)
{
    size_t n = data_root ? strlen(data_root) : 0;
    _snprintf_s(out, cap, _TRUNCATE, "%s%smusic\\boombox.txt", data_root ? data_root : "",
                (n && data_root[n - 1] != '\\' && data_root[n - 1] != '/') ? "\\" : "");
}

/* ---------------- Selbsttest ---------------- */
int ml_selftest(char *msg, size_t cap)
{
    ml_lib_t a, b;
    char *t1, *t2;
    int ok = 1, si;
    static const uint8_t mp3a[4] = { 0xFF, 0xFB, 0x90, 0x64 }, bad[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
    static const uint8_t wav[12] = { 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E' };
    const char *step = "";
#define ML_CHK(c, s) do { if (ok && !(c)) { ok = 0; step = s; } } while (0)
    ml_init(&a);
    ml_init(&b);
    ML_CHK(ml_sniff(wav, 12) == ML_FMT_WAV, "sniff wav");
    ML_CHK(ml_sniff((const uint8_t *)"OggS\0\x02", 6) == ML_FMT_OGG, "sniff ogg");
    ML_CHK(ml_sniff((const uint8_t *)"fLaC\0\0\0\x22", 8) == ML_FMT_FLAC, "sniff flac");
    ML_CHK(ml_sniff((const uint8_t *)"ID3\x04\0\0\0\0\0\x10", 10) == ML_FMT_MP3, "sniff id3");
    ML_CHK(ml_sniff(mp3a, 4) == ML_FMT_MP3, "sniff mp3 sync");
    ML_CHK(ml_sniff(bad, 4) == ML_FMT_UNKNOWN, "sniff bad");
    ML_CHK(ml_sniff((const uint8_t *)"MThd", 4) == ML_FMT_UNKNOWN, "sniff midi");
    ML_CHK(ml_ext_ok("m\\a.FLAC") && ml_ext_ok("x.wma") && !ml_ext_ok("x.mid") && !ml_ext_ok("a.b\\c"), "ext");
    si = ml_add_st(&a, "Tape \x01one");
    ML_CHK(si == 0 && strcmp(a.st[0].name, "Tape  one") == 0 && a.st[0].id == 1, "add_st");
    ML_CHK(ml_add_track(&a, 0, "Music\\\xC3\xBC.mp3") == 0, "add_track utf8");
    ML_CHK(ml_add_track(&a, 0, "music\\\xC3\xBC.MP3") < 0, "dup track");
    ML_CHK(ml_add_track(&a, 0, "D:\\b.ogg") == 1 && ml_add_track(&a, 0, "D:\\c.flac") == 2, "add more");
    ML_CHK(ml_move_track(&a, 0, 2, -1) == 1 && strcmp(a.st[0].t[1], "D:\\c.flac") == 0, "move track");
    ML_CHK(ml_add_st(&a, "Second") == 1 && a.st[1].id == 2, "add second");
    a.sb_tape = 2;
    ML_CHK(ml_move_st(&a, 1, -1) == 0 && a.sb_tape == 1 && a.st[0].id == 2, "move st + tape");
    t1 = ml_format(&a);
    ML_CHK(t1 && ml_parse(&b, t1, strlen(t1)) == 0, "parse");
    t2 = ml_format(&b);
    ML_CHK(t1 && t2 && strcmp(t1, t2) == 0, "roundtrip");
    ML_CHK(b.n == 2 && b.st[1].n == 3 && b.st[0].id == 2 && b.st[1].id == 1 && b.next_id == 3, "parsed content");
    ML_CHK(ml_sb_tape_index(&b) == 0 && ml_total_tracks(&b) == 3, "tape/total");
    ML_CHK(ml_del_st(&b, 0) == 0 && b.n == 1 && b.st[0].id == 1 && b.sb_tape == 1, "del st");
    ML_CHK(ml_add_st(&b, "") >= 0 && b.st[1].id == 3, "id continues");
    {
        char dn[64];
        ml_display_name("a.b\\Track 01.flac", dn, sizeof dn);
        ML_CHK(strcmp(dn, "Track 01") == 0, "display name");
    }
    {
        int k;
        for (k = 0; k < ML_MAX_TRACKS + 3; k++) {
            char p[40];
            _snprintf_s(p, sizeof p, _TRUNCATE, "E:\\t%d.wav", k);
            ml_add_track(&b, 1, p);
        }
        ML_CHK(b.st[1].n == ML_MAX_TRACKS, "track limit");
        for (k = 0; k < ML_MAX_ST + 3; k++) {
            ml_add_st(&b, "x");
        }
        ML_CHK(b.n == ML_MAX_ST, "st limit");
    }
    {
        static const char ids[] = "next_id=70000\n[soundtrack]\nid=0\nname=a\n[soundtrack]\nid=5\n[soundtrack]\nid=5\n";
        ml_parse(&b, ids, sizeof ids - 1);
    }
    ML_CHK(b.n == 3 && b.st[0].id >= 1 && b.st[1].id == 5 && b.st[2].id != 5, "ids sanitized");
    free(t1);
    free(t2);
    ml_free(&a);
    ml_free(&b);
#undef ML_CHK
    _snprintf_s(msg, cap, _TRUNCATE, ok ? "music_lib ok" : "music_lib FAIL: %s", step);
    return ok ? 0 : 1;
}
