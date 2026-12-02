/* music_box.c - W601 BOOMBOX-OWN (#159): eigene Musik auf der BOOM BOX (s. music_box.h). */
#define WIN32_LEAN_AND_MEAN
#include "music_box.h"
#include "music_dec.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MB_SELFTEST
#include "hcfg.h"
#include "hlog.h"
#include "loc_rollback.h" /* LOC_RB_PREWRITE */
#include "sb_profile.h"   /* g_sba_loc, SBA() */
#include "sb_userdata.h"
#endif

/* ---------------- ST.DB (Xbox-Soundtrack-Datenbank) ----------------
 * Belegt an der LoC-XBE (XAPI statisch gelinkt, 0x12B5AE..0x12B9CB, nur gelesen):
 *   Block = 512 Bytes. Block 0 Kopf: +4 Zahl der Soundtracks, +0xC Soundtrack-IDs[100].
 *   Block 1 + i: Soundtrack i: +0 Kennung 0x21371, +4 ID, +8 Liedzahl, +0xC Gruppen-Nummern[84], +0x15C Gesamtdauer ms,
 *                +0x160 Name WCHAR[32].
 *   Block 0x65 + g: Liedgruppe g (6 Lieder): +0 Kennung 0x31073, +4 Soundtrack-ID, +8 Gruppenindex im Soundtrack,
 *                +0x10 Lied-IDs[6], +0x28 Dauer ms[6], +0x40 Namen WCHAR[6][32].
 *   Lied-Datei: \Device\Harddisk0\Partition1\TDATA\FFFE0000\MUSIC\%04x\%08x.WMA (Lied-ID >> 16, Lied-ID). */
#define MB_BLK 512u
#define MB_ST_MAGIC 0x21371u
#define MB_GRP_MAGIC 0x31073u
#define MB_GRP_BASE 0x65u

static void mb_put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static uint32_t mb_get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

static void mb_wname(uint8_t *dst, const char *u8)
{
    wchar_t w[64];
    int n = MultiByteToWideChar(CP_UTF8, 0, u8 ? u8 : "", -1, w, 64);
    if (n <= 0) {
        n = MultiByteToWideChar(CP_ACP, 0, u8 ? u8 : "", -1, w, 64);
    }
    if (n <= 0) {
        w[0] = 0;
    }
    w[31] = 0; /* WCHAR[32] mit Nullzeichen */
    memcpy(dst, w, 64);
    {
        size_t k = wcslen(w);
        memset(dst + k * 2, 0, 64 - k * 2);
    }
}

int mb_stdb_build(const ml_lib_t *l, uint32_t *const *dur_ms, uint8_t *const *ok, uint8_t **out, uint32_t *n)
{
    int s, nst = l->n < 100 ? l->n : 100;
    uint32_t groups = 0, g = 0, maxid = 0;
    uint8_t *b;
    for (s = 0; s < nst; s++) {
        int t, v = 0;
        for (t = 0; t < l->st[s].n; t++) {
            v += (!ok || ok[s][t]) ? 1 : 0;
        }
        if (v > 84 * 6) {
            v = 84 * 6;
        }
        groups += (uint32_t)(v + 5) / 6;
    }
    *n = (MB_GRP_BASE + groups) * MB_BLK;
    b = (uint8_t *)calloc(1, *n);
    if (!b) {
        return -1;
    }
    mb_put32(b + 0, 1);
    mb_put32(b + 4, (uint32_t)nst);
    for (s = 0; s < nst; s++) {
        const ml_st_t *st = &l->st[s];
        uint8_t *sb = b + (uint32_t)(s + 1) * MB_BLK;
        uint32_t cnt = 0, total = 0;
        int t;
        mb_put32(b + 0xC + 4 * s, st->id);
        if (st->id > maxid) {
            maxid = st->id;
        }
        mb_put32(sb + 0, MB_ST_MAGIC);
        mb_put32(sb + 4, st->id);
        mb_wname(sb + 0x160, st->name);
        for (t = 0; t < st->n && cnt < 84 * 6; t++) {
            uint32_t gi = cnt / 6, k = cnt % 6, ms;
            uint8_t *gb;
            char dn[ML_NAME];
            if (ok && !ok[s][t]) {
                continue;
            }
            if (k == 0) {
                mb_put32(sb + 0xC + 4 * gi, g);
                gb = b + (MB_GRP_BASE + g) * MB_BLK;
                mb_put32(gb + 0, MB_GRP_MAGIC);
                mb_put32(gb + 4, st->id);
                mb_put32(gb + 8, gi);
                g++;
            }
            gb = b + (MB_GRP_BASE + g - 1) * MB_BLK;
            ms = dur_ms ? dur_ms[s][t] : 0;
            mb_put32(gb + 0x10 + 4 * k, (st->id << 16) | (uint32_t)t);
            mb_put32(gb + 0x28 + 4 * k, ms);
            ml_display_name(st->t[t], dn, sizeof dn);
            mb_wname(gb + 0x40 + 64 * k, dn);
            total += ms;
            cnt++;
        }
        mb_put32(sb + 8, cnt);
        mb_put32(sb + 0x15C, total);
    }
    mb_put32(b + 8, maxid + 1);
    *out = b;
    return 0;
}

static const uint8_t *mb_blk(const uint8_t *db, uint32_t n, uint32_t i, uint32_t magic)
{
    const uint8_t *p;
    if ((uint64_t)(i + 1) * MB_BLK > n) {
        return NULL;
    }
    p = db + i * MB_BLK;
    return (magic == 0 || mb_get32(p) == magic) ? p : NULL;
}

int mb_xapi_find(const uint8_t *db, uint32_t n, int index, uint32_t *st_id, uint32_t *songs, uint32_t *total_ms,
                 wchar_t *name, int ncap)
{
    const uint8_t *h = mb_blk(db, n, 0, 0), *s;
    if (!h || index < 0 || (uint32_t)index >= mb_get32(h + 4)) {
        return 0;
    }
    s = mb_blk(db, n, (uint32_t)index + 1, MB_ST_MAGIC);
    if (!s) {
        return 0;
    }
    *st_id = mb_get32(s + 4);
    *songs = mb_get32(s + 8);
    *total_ms = mb_get32(s + 0x15C);
    if (name && ncap > 0) {
        wcsncpy_s(name, (size_t)ncap, (const wchar_t *)(s + 0x160), ncap - 1 < 32 ? ncap - 1 : 32);
    }
    return 1;
}

int mb_xapi_song(const uint8_t *db, uint32_t n, uint32_t st_id, uint32_t index, uint32_t *song_id, uint32_t *ms,
                 wchar_t *name, int ncap)
{
    const uint8_t *h = mb_blk(db, n, 0, 0), *s, *g;
    uint32_t cnt, k;
    if (!h) {
        return 0;
    }
    cnt = mb_get32(h + 4);
    if (cnt > 100) {
        cnt = 100;
    }
    for (k = 0; k < cnt && mb_get32(h + 0xC + 4 * k) != st_id; k++) {
    }
    if (k == cnt) {
        return 0; /* ERROR_INVALID_PARAMETER */
    }
    s = mb_blk(db, n, k + 1, MB_ST_MAGIC); /* SetFilePointer(k*512, FILE_CURRENT) nach dem Kopf */
    if (!s || mb_get32(s + 4) != st_id || mb_get32(s + 8) <= index) {
        return 0;
    }
    g = mb_blk(db, n, MB_GRP_BASE + mb_get32(s + 0xC + 4 * (index / 6)), MB_GRP_MAGIC);
    if (!g || mb_get32(g + 4) != st_id || mb_get32(g + 8) != index / 6) {
        return 0;
    }
    *song_id = mb_get32(g + 0x10 + 4 * (index % 6));
    *ms = mb_get32(g + 0x28 + 4 * (index % 6));
    if (name && ncap > 0) {
        wcsncpy_s(name, (size_t)ncap, (const wchar_t *)(g + 0x40 + 64 * (index % 6)), ncap - 1 < 32 ? ncap - 1 : 32);
    }
    return 1;
}

/* ---------------- SB-Kassette als WAV ---------------- */
static void mb_wav_hdr(uint8_t *h, uint32_t rate, uint32_t data)
{
    uint16_t w;
    memcpy(h, "RIFF", 4);
    mb_put32(h + 4, 36 + data);
    memcpy(h + 8, "WAVEfmt ", 8);
    mb_put32(h + 16, 16);
    w = 1; memcpy(h + 20, &w, 2);  /* PCM */
    w = 2; memcpy(h + 22, &w, 2);  /* Stereo */
    mb_put32(h + 24, rate);
    mb_put32(h + 28, rate * 4);
    w = 4; memcpy(h + 32, &w, 2);
    w = 16; memcpy(h + 34, &w, 2);
    memcpy(h + 36, "data", 4);
    mb_put32(h + 40, data);
}

int mb_sb_convert(const char *src_u8, const wchar_t *dst, int radio, char *err, int cap, uint32_t *ms)
{
    md_dec_t *d = md_open(src_u8, err, cap);
    wchar_t tmp[600];
    HANDLE h;
    uint8_t hdr[44];
    int16_t *buf = NULL, *st = NULL;
    uint32_t data = 0, frames = 0, maxf;
    int rate, ch, rc = -1;
    DWORD put;
    if (ms) {
        *ms = 0;
    }
    if (!d) {
        return -1;
    }
    md_format(d, &rate, &ch);
    md_set_fx(d, MB_SB_GAIN, radio);
    maxf = (uint32_t)rate * MB_SB_MAX_SECS;
    _snwprintf_s(tmp, 600, _TRUNCATE, L"%s.tmp", dst);
    h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "Zwischenspeicher nicht beschreibbar (Fehler %lu)",
                    (unsigned long)GetLastError());
        md_close(d);
        return -1;
    }
    mb_wav_hdr(hdr, (uint32_t)rate, 0);
    buf = (int16_t *)malloc(16384 * 2 * sizeof(int16_t));
    st = (int16_t *)malloc(16384 * 2 * sizeof(int16_t));
    if (!buf || !st || !WriteFile(h, hdr, 44, &put, NULL)) {
        goto out;
    }
    for (;;) {
        uint32_t got = 0, i;
        int r = md_read(d, buf, 16384, &got);
        if (r < 0) {
            _snprintf_s(err, (size_t)cap, _TRUNCATE, "Dekoderfehler nach %u Rahmen", frames);
            if (frames == 0) {
                goto out;
            }
            break;
        }
        if (got > maxf - frames) {
            got = maxf - frames;
        }
        if (ch == 1) {
            for (i = 0; i < got; i++) {
                st[2 * i] = st[2 * i + 1] = buf[i];
            }
        } else {
            memcpy(st, buf, (size_t)got * 4);
        }
        if (got && (!WriteFile(h, st, got * 4, &put, NULL) || put != got * 4)) {
            _snprintf_s(err, (size_t)cap, _TRUNCATE, "Schreibfehler (Datentraeger voll?)");
            goto out;
        }
        frames += got;
        if (r == 1 || frames >= maxf) {
            break;
        }
    }
    if (frames == 0) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "keine Tondaten");
        goto out;
    }
    data = frames * 4;
    mb_wav_hdr(hdr, (uint32_t)rate, data);
    {
        LARGE_INTEGER z;
        z.QuadPart = 0;
        if (!SetFilePointerEx(h, z, NULL, FILE_BEGIN) || !WriteFile(h, hdr, 44, &put, NULL)) {
            goto out;
        }
    }
    rc = 0;
    if (ms) {
        *ms = (uint32_t)((uint64_t)frames * 1000u / (uint32_t)rate);
    }
out:
    free(buf);
    free(st);
    CloseHandle(h);
    md_close(d);
    if (rc == 0 && !MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING)) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "Umbenennen fehlgeschlagen (Fehler %lu)", (unsigned long)GetLastError());
        rc = -1;
    }
    if (rc != 0) {
        DeleteFileW(tmp);
    }
    return rc;
}

#ifndef MB_SELFTEST
/* ======================== Client ======================== */
#define MB_WAIT_SB_MS 12000u  /* Startphase: Warten auf die Kassetten (erste Umwandlung), danach Original */
#define MB_WAIT_LOC_MS 10000u /* ST.DB: Warten auf die Dauer-Pruefung */
#define MB_WORKERS 4

static struct {
    volatile LONG init;   /* 0 offen, 1 laeuft/fertig */
    int on, loc;
    ml_lib_t lib;
    int lib_rc;
    char lib_path[ML_PATH];  /* UTF-8 */
    char cache_a[600];       /* ANSI (Host-Pfade in krnl_file) */
    wchar_t cache_w[600];
    /* SB */
    HANDLE slot_ev[ML_SB_SLOTS];
    volatile LONG slot_ok[ML_SB_SLOTS];  /* 1 = Datei bereit, -1 = Fehler */
    int slot_track[ML_SB_SLOTS];
    volatile LONG next_slot;
    volatile LONG redirects, conv, conv_cached, conv_fail;
    /* LoC */
    HANDLE loc_ev;
    volatile LONG stdb_ok, loc_opens, loc_fail, fills;
    uint32_t songs_ok, songs_bad;
} s_mb;

static void mb_mkdir_w(const wchar_t *d)
{
    wchar_t t[600];
    wchar_t *p;
    wcsncpy_s(t, 600, d, _TRUNCATE);
    for (p = t; *p; p++) {
        if ((*p == L'\\' || *p == L'/') && p > t && p[-1] != L':') {
            wchar_t c = *p;
            *p = 0;
            CreateDirectoryW(t, NULL);
            *p = c;
        }
    }
    CreateDirectoryW(t, NULL);
}

static void mb_acp_to_u8(const char *a, char *o, size_t cap)
{
    wchar_t w[ML_PATH];
    if (MultiByteToWideChar(CP_ACP, 0, a, -1, w, ML_PATH) <= 0 ||
        WideCharToMultiByte(CP_UTF8, 0, w, -1, o, (int)cap, NULL, NULL) <= 0) {
        strncpy_s(o, cap, a, _TRUNCATE);
    }
}

static void mb_data_root(char *out, size_t cap) /* ANSI */
{
    if (sb_userdata_path(SB_UD_ROOT, out, cap) != 1) {
        char *p;
        GetModuleFileNameA(NULL, out, (DWORD)cap);
        p = strrchr(out, '\\');
        if (p) {
            *p = 0;
        }
    }
}

/* Schluessel einer Kassette: Quelle (Pfad, Groesse, Zeit) + Einstellungen; gleich = Zwischenspeicher gilt */
static int mb_slot_key(const char *src_u8, int radio, char *key, size_t cap)
{
    wchar_t w[ML_PATH];
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (MultiByteToWideChar(CP_UTF8, 0, src_u8, -1, w, ML_PATH) <= 0 ||
        !GetFileAttributesExW(w, GetFileExInfoStandard, &fa)) {
        return -1;
    }
    _snprintf_s(key, cap, _TRUNCATE, "w601v1|radio=%d|gain=%d|max=%d|%lu:%lu|%lu:%lu|%s", radio, MB_SB_GAIN,
                MB_SB_MAX_SECS, (unsigned long)fa.nFileSizeHigh, (unsigned long)fa.nFileSizeLow,
                (unsigned long)fa.ftLastWriteTime.dwHighDateTime, (unsigned long)fa.ftLastWriteTime.dwLowDateTime,
                src_u8);
    return 0;
}

static int mb_read_small(const wchar_t *p, char *o, size_t cap)
{
    HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD got = 0;
    if (h == INVALID_HANDLE_VALUE) {
        return -1;
    }
    ReadFile(h, o, (DWORD)cap - 1, &got, NULL);
    CloseHandle(h);
    o[got] = 0;
    return 0;
}

static void mb_write_small(const wchar_t *p, const char *s)
{
    HANDLE h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD put;
    if (h != INVALID_HANDLE_VALUE) {
        WriteFile(h, s, (DWORD)strlen(s), &put, NULL);
        CloseHandle(h);
    }
}

static DWORD WINAPI mb_sb_worker(LPVOID a)
{
    const ml_st_t *tape;
    (void)a;
    tape = &s_mb.lib.st[ml_sb_tape_index(&s_mb.lib)];
    for (;;) {
        LONG k = InterlockedIncrement(&s_mb.next_slot) - 1;
        wchar_t wav[600], keyf[600];
        char key[ML_PATH + 160], old[ML_PATH + 160], err[256];
        const char *src;
        uint32_t ms = 0;
        if (k >= ML_SB_SLOTS) {
            break;
        }
        src = tape->t[s_mb.slot_track[k]];
        _snwprintf_s(wav, 600, _TRUNCATE, L"%s\\sb_tape%ld.wav", s_mb.cache_w, (long)k + 1);
        _snwprintf_s(keyf, 600, _TRUNCATE, L"%s\\sb_tape%ld.key", s_mb.cache_w, (long)k + 1);
        err[0] = 0;
        if (mb_slot_key(src, g_cfg.boombox_radio, key, sizeof key) != 0) {
            _snprintf_s(err, sizeof err, _TRUNCATE, "Datei fehlt");
        } else if (mb_read_small(keyf, old, sizeof old) == 0 && strcmp(old, key) == 0 &&
                   GetFileAttributesW(wav) != INVALID_FILE_ATTRIBUTES) {
            InterlockedIncrement(&s_mb.conv_cached);
            InterlockedExchange(&s_mb.slot_ok[k], 1);
            HLOG_I("BOOMBOX: SB-Kassette %ld <- Lied %d (Zwischenspeicher)", (long)k + 1, s_mb.slot_track[k] + 1);
        } else {
            ULONGLONG t0 = GetTickCount64();
            DeleteFileW(keyf);
            if (mb_sb_convert(src, wav, g_cfg.boombox_radio, err, sizeof err, &ms) == 0) {
                mb_write_small(keyf, key);
                InterlockedIncrement(&s_mb.conv);
                InterlockedExchange(&s_mb.slot_ok[k], 1);
                HLOG_I("BOOMBOX: SB-Kassette %ld <- Lied %d umgewandelt (%.1f s Ton, %llu ms)", (long)k + 1,
                       s_mb.slot_track[k] + 1, ms / 1000.0, (unsigned long long)(GetTickCount64() - t0));
            }
        }
        if (s_mb.slot_ok[k] != 1) {
            InterlockedIncrement(&s_mb.conv_fail);
            InterlockedExchange(&s_mb.slot_ok[k], -1);
            HLOG_I("BOOMBOX: SB-Kassette %ld bleibt Original (Lied %d: %s)", (long)k + 1, s_mb.slot_track[k] + 1, err);
        }
        SetEvent(s_mb.slot_ev[k]);
    }
    md_thread_done();
    return 0;
}

static DWORD WINAPI mb_loc_worker(LPVOID a)
{
    uint32_t **dur = NULL;
    uint8_t **ok = NULL;
    uint8_t *db = NULL;
    uint32_t n = 0;
    int s;
    (void)a;
    dur = (uint32_t **)calloc((size_t)s_mb.lib.n + 1, sizeof *dur);
    ok = (uint8_t **)calloc((size_t)s_mb.lib.n + 1, sizeof *ok);
    for (s = 0; dur && ok && s < s_mb.lib.n; s++) {
        int t;
        dur[s] = (uint32_t *)calloc((size_t)s_mb.lib.st[s].n + 1, sizeof **dur);
        ok[s] = (uint8_t *)calloc((size_t)s_mb.lib.st[s].n + 1, 1);
        for (t = 0; dur[s] && ok[s] && t < s_mb.lib.st[s].n; t++) {
            char err[200];
            int fmt = 0;
            if (md_probe(s_mb.lib.st[s].t[t], &dur[s][t], &fmt, err, sizeof err) == 0) {
                ok[s][t] = 1;
                s_mb.songs_ok++;
            } else {
                s_mb.songs_bad++;
                HLOG_I("BOOMBOX: Soundtrack %d Lied %d ausgelassen (%s: %s)", s + 1, t + 1, ml_fmt_name(fmt), err);
            }
        }
    }
    if (dur && ok && mb_stdb_build(&s_mb.lib, dur, ok, &db, &n) == 0) {
        wchar_t p[600];
        HANDLE h;
        DWORD put = 0;
        _snwprintf_s(p, 600, _TRUNCATE, L"%s\\loc_ST.DB", s_mb.cache_w);
        h = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            if (WriteFile(h, db, n, &put, NULL) && put == n) {
                InterlockedExchange(&s_mb.stdb_ok, 1);
            }
            CloseHandle(h);
        }
        HLOG_I("BOOMBOX: LoC-ST.DB %s (%d Soundtracks, %u Lieder, %u ausgelassen, %u Bytes)",
               s_mb.stdb_ok ? "bereit" : "nicht schreibbar", s_mb.lib.n < 100 ? s_mb.lib.n : 100, s_mb.songs_ok,
               s_mb.songs_bad, n);
    }
    free(db);
    for (s = 0; s < s_mb.lib.n; s++) {
        if (dur) free(dur[s]);
        if (ok) free(ok[s]);
    }
    free(dur);
    free(ok);
    md_thread_done();
    SetEvent(s_mb.loc_ev);
    return 0;
}

static void mb_init(void)
{
    char root[600], a[600];
    int k;
    if (InterlockedCompareExchange(&s_mb.init, 1, 0) != 0) {
        return;
    }
    s_mb.on = g_cfg.boombox_own != 0;
    s_mb.loc = g_sba_loc != 0;
    if (!s_mb.on) {
        return;
    }
    mb_data_root(root, sizeof root);
    if (g_cfg.boombox_lib[0]) {
        mb_acp_to_u8(g_cfg.boombox_lib, s_mb.lib_path, sizeof s_mb.lib_path);
    } else {
        ml_default_path(root, a, sizeof a);
        mb_acp_to_u8(a, s_mb.lib_path, sizeof s_mb.lib_path);
    }
    if (g_cfg.boombox_cache[0]) {
        strcpy_s(s_mb.cache_a, sizeof s_mb.cache_a, g_cfg.boombox_cache);
    } else {
        _snprintf_s(s_mb.cache_a, sizeof s_mb.cache_a, _TRUNCATE, "%s\\music\\cache", root);
    }
    MultiByteToWideChar(CP_ACP, 0, s_mb.cache_a, -1, s_mb.cache_w, 600);
    mb_mkdir_w(s_mb.cache_w);
    s_mb.lib_rc = ml_load(&s_mb.lib, s_mb.lib_path);
    HLOG_I("BOOMBOX: eigene Musik an (%s), Bibliothek %s: %s, %d Soundtracks, %d Lieder, Radio-Filter %d",
           s_mb.loc ? "LoC: Xbox-Soundtracks" : "SB: 8 Kassetten", s_mb.lib_path,
           s_mb.lib_rc == 0 ? "ok" : (s_mb.lib_rc == 1 ? "fehlt" : "FEHLER"), s_mb.lib.n, ml_total_tracks(&s_mb.lib),
           g_cfg.boombox_radio);
    if (s_mb.loc) {
        s_mb.loc_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!s_mb.loc_ev || !CreateThread(NULL, 256 * 1024, mb_loc_worker, NULL, 0, NULL)) {
            if (s_mb.loc_ev) SetEvent(s_mb.loc_ev);
        }
        return;
    }
    {
        int ti = ml_sb_tape_index(&s_mb.lib);
        const ml_st_t *tape = ti >= 0 ? &s_mb.lib.st[ti] : NULL;
        if (!tape || tape->n <= 0) {
            HLOG_I("BOOMBOX: SB-Kassetten bleiben Original (kein Soundtrack mit Liedern)");
            for (k = 0; k < ML_SB_SLOTS; k++) {
                s_mb.slot_ok[k] = -1;
            }
            return;
        }
        for (k = 0; k < ML_SB_SLOTS; k++) {
            s_mb.slot_track[k] = k % tape->n; /* weniger als 8 Lieder: der Reihe nach wiederholt */
            s_mb.slot_ev[k] = CreateEventW(NULL, TRUE, FALSE, NULL);
        }
        HLOG_I("BOOMBOX: SB-Band '%s' (%d Lieder) -> Kassetten 1..8", tape->name, tape->n);
        for (k = 0; k < MB_WORKERS; k++) {
            HANDLE th = CreateThread(NULL, 256 * 1024, mb_sb_worker, NULL, 0, NULL);
            if (th) {
                SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL);
                CloseHandle(th);
            }
        }
    }
}

static int mb_tail_eq(const char *s, const char *tail)
{
    size_t a = strlen(s), b = strlen(tail);
    return a >= b && _stricmp(s + a - b, tail) == 0;
}

int music_box_redirect(const char *host, int is_d, const char *drel, char *out, size_t cap)
{
    if (!g_cfg.boombox_own || !host) {
        return 0;
    }
    mb_init();
    if (!s_mb.on) {
        return 0;
    }
    if (!s_mb.loc && is_d && drel) {
        /* Xbox-Laufwerk D: Media/bgm/bgm2N.wav (N = 0..7) */
        char r[64];
        size_t n = strlen(drel);
        int k;
        if (n < 9 || n >= sizeof r) {
            return 0;
        }
        strcpy_s(r, sizeof r, drel);
        for (k = 0; r[k]; k++) {
            if (r[k] == '/') r[k] = '\\';
        }
        if (_strnicmp(r, "media\\bgm\\bgm2", 14) != 0 || r[14] < '0' || r[14] > '7' || _stricmp(r + 15, ".wav") != 0) {
            return 0;
        }
        k = r[14] - '0';
        if (s_mb.slot_ev[k]) {
            static volatile LONG budget = (LONG)MB_WAIT_SB_MS;
            ULONGLONG t0 = GetTickCount64();
            DWORD w = budget > 0 ? (DWORD)budget : 0;
            WaitForSingleObject(s_mb.slot_ev[k], w);
            InterlockedExchangeAdd(&budget, -(LONG)(GetTickCount64() - t0));
        }
        if (s_mb.slot_ok[k] != 1) {
            return 0;
        }
        _snprintf_s(out, cap, _TRUNCATE, "%s\\sb_tape%d.wav", s_mb.cache_a, k + 1);
        InterlockedIncrement(&s_mb.redirects);
        HLOG_I("BOOMBOX: '%s' -> eigene Musik (Kassette %d)", drel, k + 1);
        return 1;
    }
    if (s_mb.loc && !is_d && mb_tail_eq(host, "\\TDATA\\FFFE0000\\MUSIC\\ST.DB")) {
        if (s_mb.loc_ev) {
            WaitForSingleObject(s_mb.loc_ev, MB_WAIT_LOC_MS);
        }
        if (!s_mb.stdb_ok) {
            return 0;
        }
        _snprintf_s(out, cap, _TRUNCATE, "%s\\loc_ST.DB", s_mb.cache_a);
        if (InterlockedIncrement(&s_mb.redirects) <= 8) {
            HLOG_I("BOOMBOX: ST.DB -> eigene Soundtracks (%s)", out);
        }
        return 1;
    }
    return 0;
}

#define MB_SB_VA_TAPE 0x6B9768u  /* EU: Kassetten-Wahl der BOOM BOX (1..8, 0 = keine; US 0x6B9EA8), Missionsbeginn FUN_000C1B00 */
#define MB_SB_VA_PILOT 0x69D61Cu /* EU: Kassetten-Wahl im Pilotendatensatz (US 0x69DD5C), beim Laden nach MB_SB_VA_TAPE kopiert (0xCB862) */
void music_box_tick(void)
{
    static int logged;
    if (g_cfg.boombox_test <= 0 || g_sba_loc) {
        return;
    }
    __try {
        volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)SBA(MB_SB_VA_TAPE);
        volatile uint32_t *pp = (volatile uint32_t *)(uintptr_t)SBA(MB_SB_VA_PILOT);
        uint32_t v = (uint32_t)(g_cfg.boombox_test > 8 ? 8 : g_cfg.boombox_test);
        if (*pp != v) {
            *pp = v; /* TEST: Pilotendatensatz (Lauf-Spielstand im Scratch) - das Laden kopiert die Wahl */
        }
        if (*p != v) {
            *p = v;
            if (logged < 4) {
                logged++;
                HLOG_I("BOOMBOX: TEST Kassette %u vorgewaehlt", v);
            }
        }
        { /* DIAG: Missionszustand (0x66ABF4 == 5 = Mission laeuft) und Sperre 0x53831C, die der Missionsbeginn prueft */
            static unsigned n;
            static uint32_t last_key = 0xFFFFFFFFu;
            uint16_t st = *(volatile uint16_t *)(uintptr_t)SBA(0x66ABF4u);
            uint32_t on = *(volatile uint32_t *)(uintptr_t)SBA(0x53831Cu), key = ((uint32_t)st << 8) | (on & 0xFFu);
            if (key != last_key && n < 16) {
                n++;
                last_key = key;
                HLOG_I("BOOMBOX: TEST Zustand=%u VT-online=%u Wahl=%u", st, on, *p);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

/* LoC Soundtrack-Einstellung (wie loc_audio.c LW_VA_*): 0x57B529 an, 0x57B52A Modus, 0x57B524 Anzahl,
 * 0x57B538 Eintraege {u32 Soundtrack-ID, u32 Lied-ID, u8 ?, u8 Lautstaerke, u16 Spiel-Lied (0xFFFF = Festplatte)},
 * 0x57B9DC Menue-Puffer. */
void music_box_loc_fill(void)
{
    uint32_t cnt = 1, menu = 1;
    int s, t, n = 0;
    if (g_cfg.boombox_test <= 0 || !g_sba_loc || !g_cfg.boombox_own) {
        return;
    }
    mb_init();
    if (s_mb.loc_ev) {
        WaitForSingleObject(s_mb.loc_ev, MB_WAIT_LOC_MS);
    }
    __try {
        cnt = *(volatile uint32_t *)(uintptr_t)0x57B524u;
        menu = *(volatile uint32_t *)(uintptr_t)0x57B9DCu;
        if (cnt != 0 || menu != 0) {
            return;
        }
        for (s = 0; s < s_mb.lib.n && n < 99; s++) {
            for (t = 0; t < s_mb.lib.st[s].n && t < 504 && n < 99; t++) {
                uint8_t e[12];
                uint32_t id = s_mb.lib.st[s].id, sid = (id << 16) | (uint32_t)t;
                uint16_t gs = 0xFFFF;
                memcpy(e, &id, 4);
                memcpy(e + 4, &sid, 4);
                e[8] = 0;
                e[9] = 0xFF;
                memcpy(e + 10, &gs, 2);
                LOC_RB_PREWRITE(0x57B538u + 12u * (unsigned)n, 12);
                memcpy((void *)(uintptr_t)(0x57B538u + 12u * (unsigned)n), e, 12);
                n++;
            }
        }
        if (n > 0) {
            LOC_RB_PREWRITE(0x57B524u, 4);
            *(volatile uint32_t *)(uintptr_t)0x57B524u = (uint32_t)n;
            LOC_RB_PREWRITE(0x57B529u, 2);
            *(volatile uint8_t *)(uintptr_t)0x57B52Au = 0;
            *(volatile uint8_t *)(uintptr_t)0x57B529u = 1;
            InterlockedIncrement(&s_mb.fills);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    HLOG_I("BOOMBOX: TEST Einsatz-Soundtrack mit %d eigenen Liedern vorbelegt", n);
}

static const char *mb_song_path(uint32_t st_id, uint32_t song_id)
{
    int s;
    uint32_t t = song_id & 0xFFFFu;
    if ((song_id >> 16) != st_id) {
        return NULL;
    }
    for (s = 0; s < s_mb.lib.n; s++) {
        if (s_mb.lib.st[s].id == st_id) {
            return t < (uint32_t)s_mb.lib.st[s].n ? s_mb.lib.st[s].t[t] : NULL;
        }
    }
    return NULL;
}

struct md_dec *music_box_loc_open(uint32_t st_id, uint32_t song_id, char *err, int cap)
{
    const char *p;
    md_dec_t *d;
    if (!g_cfg.boombox_own) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "Xbox-Soundtrack der Festplatte (eigene Musik aus)");
        return NULL;
    }
    mb_init();
    if (s_mb.loc_ev) {
        WaitForSingleObject(s_mb.loc_ev, MB_WAIT_LOC_MS);
    }
    p = mb_song_path(st_id, song_id);
    if (!p) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "Soundtrack %u Lied 0x%08X nicht in der Bibliothek", st_id, song_id);
        InterlockedIncrement(&s_mb.loc_fail);
        return NULL;
    }
    d = md_open(p, err, cap);
    if (!d) {
        InterlockedIncrement(&s_mb.loc_fail);
        return NULL;
    }
    md_set_fx(d, 0, g_cfg.boombox_radio);
    InterlockedIncrement(&s_mb.loc_opens);
    return d;
}

int music_box_song_name(uint32_t st_id, uint32_t song_id, char *out, size_t cap)
{
    const char *p = s_mb.on ? mb_song_path(st_id, song_id) : NULL;
    if (!p) {
        return -1;
    }
    ml_display_name(p, out, cap);
    return 0;
}

void music_box_stats(char *buf, int cap)
{
    _snprintf_s(buf, (size_t)cap, _TRUNCATE,
                "BOOMBOX: an=%d spiel=%s umgelenkt=%ld umgewandelt=%ld zwischengespeichert=%ld fehler=%ld st.db=%ld "
                "loc-lieder=%ld loc-fehler=%ld vorbelegt=%ld",
                s_mb.on, s_mb.loc ? "LoC" : "SB", s_mb.redirects, s_mb.conv, s_mb.conv_cached, s_mb.conv_fail,
                s_mb.stdb_ok, s_mb.loc_opens, s_mb.loc_fail, s_mb.fills);
}
#endif /* !MB_SELFTEST */
