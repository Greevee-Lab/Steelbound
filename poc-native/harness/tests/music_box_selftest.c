/* music_box_selftest.c - W601 BOOMBOX-OWN (#159): Bibliothek, ST.DB (gegen die Nachbildung der XAPI-Lesefunktionen
 * der LoC-XBE), WAV-Dekoder (synthetische Testtoene), Raten-/Kanalumsetzung, Pegel, VT-Radio, SB-Kassette.
 * Optional: SB_TEST_MUSIC_DIR=<Ordner> mit synthetischen Testtoenen in MP3/OGG/FLAC/WMA/WAV (z. B. per ffmpeg
 * erzeugt, nie Musik) -> jede Datei wird dekodiert und auf Frequenz/Dauer geprueft (OGG nur Hinweis, wenn Windows
 * keinen Vorbis-Dekoder hat). Exit 0 = ok. Keine Dateien ausserhalb des Temp-Ordners. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "music_box.h"
#include "music_dec.h"
#include "music_lib.h"
#include "music_vorbis.h"

static int g_fail, g_n;
#define CHECK(c, ...) do { g_n++; if (!(c)) { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char g_dir[MAX_PATH];

static void put16(FILE *f, int v) { unsigned short s = (unsigned short)v; fwrite(&s, 2, 1, f); }
static void put32(FILE *f, unsigned v) { fwrite(&v, 4, 1, f); }

/* synthetischer Sinus: tag 1 (PCM) / 3 (Float), bits, ch, rate, Sekunden, Frequenz, Amplitude (0..1) */
static int mk_wav(const char *path, int tag, int bits, int ch, int rate, double secs, double hz, double amp, int ext)
{
    FILE *f;
    int frames = (int)(rate * secs), i, c, blk = ch * bits / 8;
    if (fopen_s(&f, path, "wb") != 0) {
        return -1;
    }
    fwrite("RIFF", 1, 4, f);
    put32(f, (unsigned)(4 + 8 + (ext ? 40 : 16) + 12 + 8 + frames * blk));
    fwrite("WAVEfmt ", 1, 8, f);
    put32(f, ext ? 40u : 16u);
    put16(f, ext ? 0xFFFE : tag);
    put16(f, ch);
    put32(f, (unsigned)rate);
    put32(f, (unsigned)(rate * blk));
    put16(f, blk);
    put16(f, bits);
    if (ext) {
        static const unsigned char guid_tail[14] = { 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00,
                                                     0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 };
        put16(f, 22);
        put16(f, bits);
        put32(f, ch == 6 ? 0x3Fu : 0x3u);
        put16(f, tag);
        fwrite(guid_tail, 1, 14, f);
    }
    fwrite("LIST", 1, 4, f); /* fremder Block vor data (muss uebersprungen werden) */
    put32(f, 4);
    fwrite("INFO", 1, 4, f);
    fwrite("data", 1, 4, f);
    put32(f, (unsigned)(frames * blk));
    for (i = 0; i < frames; i++) {
        for (c = 0; c < ch; c++) {
            double v = amp * sin(2.0 * 3.14159265358979 * hz * i / rate) * (c == 3 && ch == 6 ? 0.0 : 1.0);
            if (tag == 3 && bits == 32) {
                float fv = (float)v;
                fwrite(&fv, 4, 1, f);
            } else if (bits == 8) {
                unsigned char b = (unsigned char)(128 + (int)lrint(v * 127));
                fwrite(&b, 1, 1, f);
            } else if (bits == 16) {
                put16(f, (int)lrint(v * 32767));
            } else if (bits == 24) {
                int s = (int)lrint(v * 8388607);
                fwrite(&s, 3, 1, f);
            }
        }
    }
    fclose(f);
    return 0;
}

typedef struct {
    int rate, ch;
    double secs, hz, rms, peak;
    long frames;
} dec_res_t;

/* ganz dekodieren, Frequenz ueber Nulldurchgaenge des linken Kanals, Pegel */
static int dec_all(const char *path, int gain, int radio, dec_res_t *r, char *err, int cap)
{
    md_dec_t *d = md_open(path, err, cap);
    int16_t buf[4096 * 2];
    long zc = 0;
    double ss = 0, pk = 0;
    int prev = 0;
    memset(r, 0, sizeof *r);
    if (!d) {
        return -1;
    }
    md_format(d, &r->rate, &r->ch);
    r->secs = md_secs(d);
    md_set_fx(d, gain, radio);
    for (;;) {
        uint32_t got = 0, i;
        int rc = md_read(d, buf, 4096, &got);
        for (i = 0; i < got; i++) {
            int v = buf[i * (uint32_t)r->ch];
            if ((prev < 0 && v >= 0)) {
                zc++;
            }
            prev = v;
            ss += (double)v * v;
            if (fabs((double)v) > pk) {
                pk = fabs((double)v);
            }
        }
        r->frames += (long)got;
        if (rc != 0) {
            if (rc < 0) {
                md_close(d);
                _snprintf_s(err, (size_t)cap, _TRUNCATE, "Lesefehler");
                return -1;
            }
            break;
        }
    }
    md_close(d);
    if (r->frames > 0 && r->rate > 0) {
        r->hz = zc / ((double)r->frames / r->rate);
        r->rms = 20.0 * log10(sqrt(ss / r->frames) / 32768.0 + 1e-12);
        r->peak = 20.0 * log10(pk / 32768.0 + 1e-12);
    }
    return 0;
}

static void test_stdb(void)
{
    ml_lib_t l;
    uint32_t *dur[3];
    uint8_t *ok[3], *db = NULL;
    uint32_t n = 0, id, songs, total, sid, ms;
    wchar_t nm[40];
    int t;
    ml_init(&l);
    ml_add_st(&l, "My tape");
    ml_add_st(&l, "Seconds \xC3\xA4 long name over thirty-one characters");
    ml_add_st(&l, "Big");
    for (t = 0; t < 8; t++) {
        char p[64];
        _snprintf_s(p, sizeof p, _TRUNCATE, "m\\a%d.mp3", t);
        ml_add_track(&l, 0, p);
    }
    for (t = 0; t < 13; t++) {
        char p[64];
        _snprintf_s(p, sizeof p, _TRUNCATE, "m\\b\\Song %02d.flac", t);
        ml_add_track(&l, 1, p);
    }
    for (t = 0; t < 504; t++) {
        char p[64];
        _snprintf_s(p, sizeof p, _TRUNCATE, "D:\\x\\%d.ogg", t);
        ml_add_track(&l, 2, p);
    }
    for (t = 0; t < 3; t++) {
        int k;
        dur[t] = (uint32_t *)calloc(510, 4);
        ok[t] = (uint8_t *)calloc(510, 1);
        for (k = 0; k < 510; k++) {
            dur[t][k] = 1000u * (uint32_t)(k + 1) + (uint32_t)t;
            ok[t][k] = 1;
        }
    }
    ok[1][3] = 0; /* ungueltiges Lied: ausgelassen, IDs der anderen bleiben stabil */
    CHECK(mb_stdb_build(&l, dur, ok, &db, &n) == 0, "stdb build");
    CHECK(n == (0x65u + 2 + 2 + 84) * 512u, "stdb Groesse %u", n);
    CHECK(mb_xapi_find(db, n, 0, &id, &songs, &total, nm, 40) && id == 1 && songs == 8 &&
              total == 36000 && wcscmp(nm, L"My tape") == 0, "find 0: id %u songs %u total %u", id, songs, total);
    CHECK(mb_xapi_find(db, n, 1, &id, &songs, &total, nm, 40) && id == 2 && songs == 12 && wcslen(nm) == 31 &&
              nm[8] == 0xE4, "find 1: id %u songs %u len %u", id, songs, (unsigned)wcslen(nm));
    CHECK(!mb_xapi_find(db, n, 3, &id, &songs, &total, nm, 40), "find 3 = Ende");
    CHECK(mb_xapi_song(db, n, 1, 7, &sid, &ms, nm, 40) && sid == 0x10007 && ms == 8000 && wcscmp(nm, L"a7") == 0,
          "song 1/7: 0x%X %u", sid, ms);
    CHECK(mb_xapi_song(db, n, 2, 3, &sid, &ms, nm, 40) && sid == 0x20004 && ms == 5001 && wcscmp(nm, L"Song 04") == 0,
          "song 2/3 (Luecke): 0x%X %u", sid, ms);
    CHECK(mb_xapi_song(db, n, 2, 6, &sid, &ms, nm, 40) && sid == 0x20007, "song 2/6 (2. Gruppe): 0x%X", sid);
    CHECK(mb_xapi_song(db, n, 2, 11, &sid, &ms, nm, 40) && sid == 0x2000C, "song 2/11 (letztes): 0x%X", sid);
    CHECK(!mb_xapi_song(db, n, 2, 12, &sid, &ms, nm, 40), "song 2/12 = ausserhalb");
    CHECK(!mb_xapi_song(db, n, 9, 0, &sid, &ms, nm, 40), "unbekannter Soundtrack");
    CHECK(mb_xapi_find(db, n, 2, &id, &songs, &total, nm, 40) && songs == 504, "504 Lieder");
    CHECK(mb_xapi_song(db, n, 3, 503, &sid, &ms, nm, 40) && sid == (3u << 16 | 503u), "song 3/503: 0x%X", sid);
    free(db);
    for (t = 0; t < 3; t++) {
        free(dur[t]);
        free(ok[t]);
    }
    ml_free(&l);
}

static void test_wav(void)
{
    char p[MAX_PATH], err[256];
    dec_res_t r;
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\s16.wav", g_dir);
    mk_wav(p, 1, 16, 2, 44100, 2.0, 1000.0, 0.5, 0);
    CHECK(dec_all(p, 0, 0, &r, err, sizeof err) == 0 && r.rate == 44100 && r.ch == 2 && r.frames == 88200 &&
              fabs(r.hz - 1000) < 3 && fabs(r.peak + 6.02) < 0.2 && fabs(r.secs - 2.0) < 0.01,
          "WAV16: %s %d Hz %d Kan. %ld Rahmen %.1f Hz %.2f dB", err, r.rate, r.ch, r.frames, r.hz, r.peak);
    CHECK(dec_all(p, -500, 0, &r, err, sizeof err) == 0 && fabs(r.peak + 11.02) < 0.2, "Pegel -5 dB: %.2f", r.peak);
    CHECK(dec_all(p, 0, 1, &r, err, sizeof err) == 0 && r.peak > -9.0, "Radio 1 kHz bleibt (%.2f dB)", r.peak);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\s16lo.wav", g_dir);
    mk_wav(p, 1, 16, 2, 44100, 2.0, 80.0, 0.5, 0);
    CHECK(dec_all(p, 0, 1, &r, err, sizeof err) == 0 && r.rms < -16.0, "Radio daempft 80 Hz (RMS %.1f)", r.rms);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\m24_96k.wav", g_dir);
    mk_wav(p, 1, 24, 1, 96000, 1.5, 440.0, 0.8, 0);
    CHECK(dec_all(p, 0, 0, &r, err, sizeof err) == 0 && r.rate == 48000 && r.ch == 1 && r.frames == 72000 &&
              fabs(r.hz - 440) < 3, "WAV24 96k mono: %s %d Hz %ld Rahmen %.1f Hz", err, r.rate, r.frames, r.hz);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\f32_51.wav", g_dir);
    mk_wav(p, 3, 32, 6, 48000, 1.0, 2000.0, 0.5, 1);
    CHECK(dec_all(p, 0, 0, &r, err, sizeof err) == 0 && r.rate == 48000 && r.ch == 2 && r.frames == 48000 &&
              fabs(r.hz - 2000) < 4 && r.peak > -4.5, "WAV float 5.1 -> Stereo: %s %d Kan. %.1f Hz %.2f dB", err,
          r.ch, r.hz, r.peak);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\u8_22k.wav", g_dir);
    mk_wav(p, 1, 8, 1, 22050, 1.0, 500.0, 0.5, 0);
    CHECK(dec_all(p, 0, 0, &r, err, sizeof err) == 0 && r.rate == 22050 && r.frames == 22050 && fabs(r.hz - 500) < 3,
          "WAV8: %s %.1f Hz", err, r.hz);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\s16_88k.wav", g_dir);
    mk_wav(p, 1, 16, 2, 88200, 1.0, 3000.0, 0.5, 0);
    CHECK(dec_all(p, 0, 0, &r, err, sizeof err) == 0 && r.rate == 44100 && r.frames == 44100 && fabs(r.hz - 3000) < 5,
          "WAV 88.2k -> 44.1k: %d Hz %ld Rahmen %.1f Hz", r.rate, r.frames, r.hz);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\s16_64k.wav", g_dir);
    mk_wav(p, 1, 16, 2, 64000, 1.0, 1000.0, 0.5, 0);
    CHECK(dec_all(p, 0, 0, &r, err, sizeof err) == 0 && r.rate == 48000 && labs(r.frames - 48000) <= 2 &&
              fabs(r.hz - 1000) < 3, "WAV 64k linear -> 48k: %ld Rahmen %.1f Hz", r.frames, r.hz);
    { /* kaputt / unbekannt */
        FILE *f;
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\bad.mp3", g_dir);
        if (fopen_s(&f, p, "wb") == 0) {
            fwrite("not audio at all, just text", 1, 27, f);
            fclose(f);
        }
        CHECK(md_open(p, err, sizeof err) == NULL && strstr(err, "Format unbekannt"), "unbekannt: %s", err);
        CHECK(ml_probe(p) == ML_FMT_UNKNOWN, "probe unbekannt");
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\missing.wav", g_dir);
        CHECK(md_open(p, err, sizeof err) == NULL && ml_probe(p) == ML_FMT_MISSING, "fehlt: %s", err);
    }
}

static void test_sb_convert(void)
{
    char src[MAX_PATH], err[256], dstu[MAX_PATH];
    wchar_t dst[MAX_PATH];
    dec_res_t r;
    uint32_t ms = 0;
    _snprintf_s(src, sizeof src, _TRUNCATE, "%s\\m24_96k.wav", g_dir);
    _snprintf_s(dstu, sizeof dstu, _TRUNCATE, "%s\\sb_tape1.wav", g_dir);
    MultiByteToWideChar(CP_ACP, 0, dstu, -1, dst, MAX_PATH);
    CHECK(mb_sb_convert(src, dst, 0, err, sizeof err, &ms) == 0 && ms == 1500, "SB-Kassette: %s %u ms", err, ms);
    CHECK(dec_all(dstu, 0, 0, &r, err, sizeof err) == 0 && r.rate == 48000 && r.ch == 2 && r.frames == 72000 &&
              fabs(r.hz - 440) < 3 && fabs(r.peak - (20 * log10(0.8) - 5.0)) < 0.3,
          "SB-Kassette WAV: %d Hz %d Kan. %ld Rahmen %.1f Hz %.2f dB", r.rate, r.ch, r.frames, r.hz, r.peak);
    {
        FILE *f;
        unsigned char h[44];
        if (fopen_s(&f, dstu, "rb") == 0) {
            fread(h, 1, 44, f);
            fclose(f);
            CHECK(memcmp(h, "RIFF", 4) == 0 && h[20] == 1 && h[22] == 2 && *(unsigned *)(h + 40) == 72000u * 4u,
                  "SB-Kassette Kopf");
        }
    }
    _snprintf_s(src, sizeof src, _TRUNCATE, "%s\\bad.mp3", g_dir);
    CHECK(mb_sb_convert(src, dst, 0, err, sizeof err, &ms) != 0, "SB-Kassette aus kaputter Datei scheitert");
}

/* Signal-Rausch-Abstand zweier Dateien (gleiche Rate/Kanaele, beste Verschiebung -64..64 Rahmen) */
static double cmp_files(const char *a, const char *b)
{
    char err[200];
    md_dec_t *da = md_open(a, err, sizeof err), *db = md_open(b, err, sizeof err);
    int16_t *xa = NULL, *xb = NULL;
    long na = 0, nb = 0, cap = 1 << 22;
    int ra, ca, rb, cb, sh, best_sh = 0;
    double best = -1e9;
    if (!da || !db) {
        md_close(da);
        md_close(db);
        return -1.0;
    }
    md_format(da, &ra, &ca);
    md_format(db, &rb, &cb);
    xa = (int16_t *)malloc((size_t)cap * 2 * sizeof(int16_t));
    xb = (int16_t *)malloc((size_t)cap * 2 * sizeof(int16_t));
    if (xa && xb && ra == rb && ca == cb) {
        uint32_t g;
        while (na < cap - 4096 && md_read(da, xa + na * ca, 4096, &g) == 0 && g) na += (long)g;
        while (nb < cap - 4096 && md_read(db, xb + nb * cb, 4096, &g) == 0 && g) nb += (long)g;
        for (sh = -64; sh <= 64; sh++) {
            double se = 0, ss = 0;
            long i, n = 0;
            for (i = 4096; i < (na < nb ? na : nb) - 4096; i += 3) {
                double s = xb[i * cb], e = xa[(i + sh) * ca] - s;
                ss += s * s;
                se += e * e;
                n++;
            }
            if (n && ss > 0) {
                double snr = 10.0 * log10(ss / (se + 1e-9));
                if (snr > best) {
                    best = snr;
                    best_sh = sh;
                }
            }
        }
        if (best_sh != 0) {
            printf("    (Verschiebung %d Rahmen, Laenge %ld/%ld)\n", best_sh, na, nb);
        }
    }
    free(xa);
    free(xb);
    md_close(da);
    md_close(db);
    return best;
}

static void test_dir(const char *dir)
{
    char pat[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int seen[ML_FMT_N] = { 0 }, ok[ML_FMT_N] = { 0 };
    _snprintf_s(pat, sizeof pat, _TRUNCATE, "%s\\*.*", dir);
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        printf("SB_TEST_MUSIC_DIR leer/fehlt: %s\n", dir);
        return;
    }
    do {
        char p[MAX_PATH], err[256];
        dec_res_t r;
        int fmt, rc;
        double want;
        const char *hz;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || !ml_ext_ok(fd.cFileName)) {
            continue;
        }
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s", dir, fd.cFileName);
        fmt = ml_probe(p);
        rc = dec_all(p, 0, 0, &r, err, sizeof err);
        hz = strstr(fd.cFileName, "hz");
        want = hz ? atof(fd.cFileName) : 0.0; /* Dateiname "<Hz>hz_..." */
        seen[fmt]++;
        printf("  %-28s %-5s %s %d Hz %d Kan. %.2f s (Kopf %.2f s) %.1f Hz RMS %.1f dBFS%s%s\n", fd.cFileName,
               ml_fmt_name(fmt), rc == 0 ? "ok" : "FEHLER", r.rate, r.ch, r.rate ? (double)r.frames / r.rate : 0.0,
               r.secs, r.hz, r.rms, rc ? " - " : "", rc ? err : "");
        if (rc == 0 && (want <= 0 || fabs(r.hz - want) < want * 0.02 + 3)) {
            ok[fmt]++;
        } else {
            CHECK(0, "Testton %s nicht dekodierbar/falsch (%s)", fd.cFileName, err);
        }
        if (rc == 0) { /* Bezug "<datei>.ref.wav" (z. B. ffmpeg-Dekodierung derselben Datei): Abstand in dB */
            char ref[MAX_PATH];
            double snr;
            _snprintf_s(ref, sizeof ref, _TRUNCATE, "%s.ref.wav", p);
            if (GetFileAttributesA(ref) != INVALID_FILE_ATTRIBUTES) {
                snr = cmp_files(p, ref);
                printf("    Bezug %s: Abstand %.1f dB\n", fd.cFileName, snr);
                CHECK(snr > 60.0, "%s weicht vom Bezug ab (%.1f dB)", fd.cFileName, snr);
            }
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    printf("  Formate: WAV %d/%d MP3 %d/%d FLAC %d/%d WMA %d/%d OGG %d/%d%s\n", ok[ML_FMT_WAV], seen[ML_FMT_WAV],
           ok[ML_FMT_MP3], seen[ML_FMT_MP3], ok[ML_FMT_FLAC], seen[ML_FMT_FLAC], ok[ML_FMT_WMA], seen[ML_FMT_WMA],
           ok[ML_FMT_OGG], seen[ML_FMT_OGG],
           seen[ML_FMT_OGG] && !ok[ML_FMT_OGG] ? " (OGG: kein Vorbis-Dekoder in Windows - Hinweis, kein Fehler)" : "");
}

/* Robustheit: zufaellig veraenderte Kopien einer Datei dekodieren (kein Absturz, kein Haengen) */
static void test_fuzz(const char *src, int rounds)
{
    FILE *f;
    unsigned char *buf, *mut;
    long n;
    int r, ok = 0, err = 0;
    unsigned seed = 0xC0FFEEu;
    char tmp[MAX_PATH];
    if (fopen_s(&f, src, "rb") != 0) {
        return;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (unsigned char *)malloc((size_t)n);
    mut = (unsigned char *)malloc((size_t)n);
    if (!buf || !mut || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(buf);
        free(mut);
        return;
    }
    fclose(f);
    _snprintf_s(tmp, sizeof tmp, _TRUNCATE, "%s\\fuzz%s", g_dir, strrchr(src, '.'));
    for (r = 0; r < rounds; r++) {
        int k, flips = 1 + r % 16;
        long len = n;
        md_dec_t *d;
        char e[200];
        memcpy(mut, buf, (size_t)n);
        for (k = 0; k < flips; k++) {
            long at;
            seed = seed * 1103515245u + 12345u;
            at = (long)((seed >> 8) % (unsigned)n);
            if (r & 1) {
                at = at % (n < 6000 ? n : 6000); /* Kopfbereich (Setup/Codebuecher) */
            }
            seed = seed * 1103515245u + 12345u;
            mut[at] ^= (unsigned char)(1u << ((seed >> 16) & 7));
        }
        if (r % 7 == 3) {
            len = n / 2 + (long)(seed % (unsigned)(n / 2)); /* abgeschnitten */
        }
        if (fopen_s(&f, tmp, "wb") != 0) {
            break;
        }
        fwrite(mut, 1, (size_t)len, f);
        fclose(f);
        d = md_open(tmp, e, sizeof e);
        if (d) {
            int16_t pcm[4096 * 2];
            uint32_t g;
            long total = 0;
            while (md_read(d, pcm, 4096, &g) == 0 && g && total < 48000L * 600) {
                total += (long)g;
            }
            md_close(d);
            ok++;
        } else {
            err++;
        }
    }
    DeleteFileA(tmp);
    free(buf);
    free(mut);
    printf("  Robustheit %s: %d Varianten (%d geoeffnet, %d abgelehnt), kein Absturz\n", strrchr(src, '\\') ? strrchr(src, '\\') + 1 : src,
           rounds, ok, err);
}

int main(void)
{
    char msg[200], tmp[MAX_PATH];
    const char *md = getenv("SB_TEST_MUSIC_DIR");
    GetTempPathA(sizeof tmp, tmp);
    _snprintf_s(g_dir, sizeof g_dir, _TRUNCATE, "%ssb_w601_selftest_%lu", tmp, (unsigned long)GetCurrentProcessId());
    CreateDirectoryA(g_dir, NULL);
    g_n++;
    if (ml_selftest(msg, sizeof msg) != 0) {
        g_fail++;
    }
    printf("%s\n", msg);
    g_n++;
    if (mv_selftest(msg, sizeof msg) != 0) {
        g_fail++;
    }
    printf("%s\n", msg);
    test_stdb();
    test_wav();
    test_sb_convert();
    if (md && *md) {
        test_dir(md);
    }
    { /* SB_TEST_FUZZ=<Datei>[;<Datei>] Runden je Datei 300 */
        const char *fz = getenv("SB_TEST_FUZZ");
        char list[2048], *ctx = NULL, *t;
        if (fz && *fz) {
            strncpy_s(list, sizeof list, fz, _TRUNCATE);
            for (t = strtok_s(list, ";", &ctx); t; t = strtok_s(NULL, ";", &ctx)) {
                test_fuzz(t, 300);
            }
        }
    }
    {
        char pat[MAX_PATH];
        WIN32_FIND_DATAA fd;
        HANDLE h;
        _snprintf_s(pat, sizeof pat, _TRUNCATE, "%s\\*", g_dir);
        h = FindFirstFileA(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                char p[MAX_PATH];
                _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s", g_dir, fd.cFileName);
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileA(p);
            } while (FindNextFileA(h, &fd));
            FindClose(h);
        }
        RemoveDirectoryA(g_dir);
    }
    md_thread_done();
    printf("music_box_selftest: %d/%d ok\n", g_n - g_fail, g_n);
    return g_fail ? 1 : 0;
}
