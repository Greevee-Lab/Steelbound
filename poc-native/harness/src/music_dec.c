/* music_dec.c - W601 BOOMBOX-OWN (#159): Dekoder fuer eigene Musik (s. music_dec.h).
 * WAV: eigener Parser. MP3/FLAC/WMA/OGG: Windows Media Foundation (Systemkomponente, dynamisch geladen; kein
 * eingebetteter Fremdcode). Ausgabe PCM 16 Bit, 1/2 Kanaele, <= 48 kHz, optional Pegel und VT-Radio-Filter. */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include "music_dec.h"
#include "music_lib.h"
#include "music_vorbis.h"

#include <windows.h>
#include <objbase.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------- Media Foundation (dynamisch, je Thread) ---------------- */
typedef HRESULT(WINAPI *md_MFStartup_t)(ULONG, DWORD);
typedef HRESULT(WINAPI *md_MFShutdown_t)(void);
typedef HRESULT(WINAPI *md_MFCreateMediaType_t)(IMFMediaType **);
typedef HRESULT(WINAPI *md_MFCreateSourceReaderFromURL_t)(LPCWSTR, IMFAttributes *, IMFSourceReader **);
static md_MFStartup_t pm_MFStartup;
static md_MFShutdown_t pm_MFShutdown;
static md_MFCreateMediaType_t pm_MFCreateMediaType;
static md_MFCreateSourceReaderFromURL_t pm_MFCreateSourceReaderFromURL;
static __declspec(thread) int t_md_mf; /* 0 offen, 1 ok, -1 Fehler */
static __declspec(thread) int t_md_com;

static int md_mf_load(char *err, int cap)
{
    static volatile LONG done;
    HMODULE mp, mr;
    if (done == 1) {
        return 0;
    }
    if (done == -1) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "Media Foundation nicht verfuegbar");
        return -1;
    }
    mp = LoadLibraryW(L"mfplat.dll");
    mr = LoadLibraryW(L"mfreadwrite.dll");
    if (mp) {
        pm_MFStartup = (md_MFStartup_t)(void *)GetProcAddress(mp, "MFStartup");
        pm_MFShutdown = (md_MFShutdown_t)(void *)GetProcAddress(mp, "MFShutdown");
        pm_MFCreateMediaType = (md_MFCreateMediaType_t)(void *)GetProcAddress(mp, "MFCreateMediaType");
    }
    if (mr) {
        pm_MFCreateSourceReaderFromURL =
            (md_MFCreateSourceReaderFromURL_t)(void *)GetProcAddress(mr, "MFCreateSourceReaderFromURL");
    }
    if (!pm_MFStartup || !pm_MFShutdown || !pm_MFCreateMediaType || !pm_MFCreateSourceReaderFromURL) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "Media Foundation fehlt (mfplat=%d mfreadwrite=%d)", mp != NULL,
                    mr != NULL);
        InterlockedExchange(&done, -1);
        return -1;
    }
    InterlockedExchange(&done, 1);
    return 0;
}

static int md_mf_thread_init(char *err, int cap)
{
    HRESULT hr;
    if (t_md_mf) {
        if (t_md_mf < 0) {
            _snprintf_s(err, (size_t)cap, _TRUNCATE, "Media Foundation nicht verfuegbar");
        }
        return t_md_mf > 0 ? 0 : -1;
    }
    t_md_mf = -1;
    if (md_mf_load(err, cap) != 0) {
        return -1;
    }
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    t_md_com = SUCCEEDED(hr);
    hr = pm_MFStartup(MF_VERSION, MFSTARTUP_LITE);
    if (FAILED(hr)) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "MFStartup 0x%08lX", (unsigned long)hr);
        return -1;
    }
    t_md_mf = 1;
    return 0;
}

void md_thread_done(void)
{
    if (t_md_mf > 0) {
        pm_MFShutdown();
    }
    if (t_md_com) {
        CoUninitialize();
    }
    t_md_mf = 0;
    t_md_com = 0;
}

/* ---------------- Dekoder ---------------- */
#define MD_SRCBUF 4096 /* Quellrahmen je Schritt */

typedef struct {
    float b0, b1, b2, a1, a2;
    float z1[2], z2[2];
} md_bq_t;

struct md_dec {
    int fmt, mf;
    int src_rate, src_ch;  /* Quelle */
    int rate, ch;          /* Ausgabe */
    double secs;
    /* WAV */
    HANDLE h;
    uint32_t data_left;
    int wtag, wbits, wblock;
    uint8_t *io;
    uint32_t io_cap;
    /* MF */
    IMFSourceReader *rd;
    /* Ogg Vorbis (eigener Dekoder) */
    mv_dec_t *mv;
    int16_t *mvb;
    uint32_t mvb_cap;
    uint8_t *pend;
    uint32_t pend_n, pend_off, pend_cap;
    int eof, src_end;
    /* Raten-Stufe */
    int decim;             /* 1, 2, 4 */
    double step, pos;      /* linear (step != 0): Quellrahmen je Ausgaberahmen */
    int16_t *sb;           /* Quellrahmen (nach Downmix, ch Kanaele) */
    uint32_t sb_n, sb_off;
    int16_t prev[2], next[2];
    int have_prev;         /* 0, 1 (prev), 2 (prev + next) */
    /* Effekte */
    int fx_on, radio;
    float gain;
    md_bq_t hp, lp;
};

static int md_u8w(const char *s, wchar_t *w, int cap)
{
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, cap);
    if (n <= 0) {
        n = MultiByteToWideChar(CP_ACP, 0, s, -1, w, cap);
    }
    return n > 0 ? 0 : -1;
}

static void md_rel(IUnknown *u)
{
    if (u) {
        IUnknown_Release(u);
    }
}

static int16_t md_clip(int v)
{
    return (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
}

/* Quellrahmen (src_ch Kanaele, int) -> Ausgabe (ch Kanaele, int16) */
static void md_downmix(const int *s, int sch, int16_t *o, int och)
{
    if (och == 1) {
        o[0] = md_clip(s[0]);
    } else if (sch == 2) {
        o[0] = md_clip(s[0]);
        o[1] = md_clip(s[1]);
    } else { /* > 2: FL FR [FC] [LFE] [BL BR ...] -> Stereo, LFE weg */
        double l = 0.55 * s[0], r = 0.55 * s[1];
        if (sch >= 3) {
            l += 0.39 * s[2];
            r += 0.39 * s[2];
        }
        if (sch >= 5) {
            l += 0.39 * s[4];
        }
        if (sch >= 6) {
            r += 0.39 * s[5];
        } else if (sch == 5) {
            r += 0.39 * s[4];
        }
        o[0] = md_clip((int)l);
        o[1] = md_clip((int)r);
    }
}

/* ---- WAV ---- */
static int md_rd(HANDLE h, void *b, DWORD n)
{
    DWORD got = 0;
    return ReadFile(h, b, n, &got, NULL) && got == n;
}

static int md_wav_open(md_dec_t *d, HANDLE h, char *err, int cap)
{
    uint8_t hd[12];
    int have_fmt = 0;
    if (!md_rd(h, hd, 12) || memcmp(hd, "RIFF", 4) != 0 || memcmp(hd + 8, "WAVE", 4) != 0) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "kein RIFF/WAVE-Kopf");
        return -1;
    }
    for (;;) {
        uint8_t ck[8];
        uint32_t sz;
        if (!md_rd(h, ck, 8)) {
            _snprintf_s(err, (size_t)cap, _TRUNCATE, "WAV ohne data-Block");
            return -1;
        }
        memcpy(&sz, ck + 4, 4);
        if (memcmp(ck, "fmt ", 4) == 0 && sz >= 16 && sz <= 256) {
            uint8_t f[256];
            uint16_t tag, ch, blk, bits;
            uint32_t rate;
            if (!md_rd(h, f, sz + (sz & 1))) {
                return -1;
            }
            memcpy(&tag, f, 2);
            memcpy(&ch, f + 2, 2);
            memcpy(&rate, f + 4, 4);
            memcpy(&blk, f + 12, 2);
            memcpy(&bits, f + 14, 2);
            if (tag == 0xFFFE && sz >= 40) {
                memcpy(&tag, f + 24, 2); /* SubFormat-GUID: erste 2 Bytes = Formatkennung */
            }
            d->wtag = tag;
            d->wbits = bits;
            d->wblock = blk;
            d->src_rate = (int)rate;
            d->src_ch = ch;
            have_fmt = 1;
        } else if (memcmp(ck, "data", 4) == 0) {
            if (!have_fmt) {
                _snprintf_s(err, (size_t)cap, _TRUNCATE, "WAV: data vor fmt");
                return -1;
            }
            d->data_left = sz;
            break;
        } else {
            LARGE_INTEGER li;
            li.QuadPart = (LONGLONG)sz + (sz & 1);
            if (!SetFilePointerEx(h, li, NULL, FILE_CURRENT)) {
                return -1;
            }
        }
    }
    if (!((d->wtag == 1 && (d->wbits == 8 || d->wbits == 16 || d->wbits == 24 || d->wbits == 32)) ||
          (d->wtag == 3 && (d->wbits == 32 || d->wbits == 64))) ||
        d->src_ch < 1 || d->src_ch > 8 || d->wblock != d->src_ch * (d->wbits / 8) || d->src_rate < 4000 ||
        d->src_rate > 384000) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "WAV-Format nicht unterstuetzt (Tag %d, %d Bit, %d Kan.)", d->wtag,
                    d->wbits, d->src_ch);
        return 1; /* -> Media Foundation versuchen */
    }
    {
        LARGE_INTEGER sz;
        LARGE_INTEGER zero, cur;
        zero.QuadPart = 0;
        if (GetFileSizeEx(h, &sz) && SetFilePointerEx(h, zero, &cur, FILE_CURRENT) &&
            (uint64_t)cur.QuadPart + d->data_left > (uint64_t)sz.QuadPart) {
            d->data_left = (uint32_t)(sz.QuadPart - cur.QuadPart); /* abgeschnittene Datei / Groesse 0xFFFFFFFF */
        }
    }
    d->data_left -= d->data_left % (uint32_t)d->wblock;
    d->secs = (double)d->data_left / d->wblock / d->src_rate;
    d->h = h;
    return 0;
}

static int md_wav_sample(const md_dec_t *d, const uint8_t *p)
{
    switch (d->wtag == 3 ? -d->wbits : d->wbits) {
    case 8: return ((int)p[0] - 128) << 8;
    case 16: return (int)(int16_t)(p[0] | (p[1] << 8));
    case 24: return (int)((int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 16);
    case 32: return (int)((int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24) >> 16);
    case -32: { float f; memcpy(&f, p, 4); return (int)(f * 32767.0f); }
    case -64: { double v; memcpy(&v, p, 8); return (int)(v * 32767.0); }
    }
    return 0;
}

static int md_wav_src(md_dec_t *d, int16_t *dst, uint32_t frames, uint32_t *got)
{
    uint32_t want = frames, n, i;
    DWORD rd = 0;
    *got = 0;
    if (d->data_left < (uint32_t)d->wblock) {
        return 1;
    }
    if (want > d->data_left / (uint32_t)d->wblock) {
        want = d->data_left / (uint32_t)d->wblock;
    }
    n = want * (uint32_t)d->wblock;
    if (n > d->io_cap) {
        uint8_t *q = (uint8_t *)realloc(d->io, n);
        if (!q) {
            return -1;
        }
        d->io = q;
        d->io_cap = n;
    }
    if (!ReadFile(d->h, d->io, n, &rd, NULL)) {
        return -1;
    }
    rd -= rd % (DWORD)d->wblock;
    d->data_left = rd < n ? 0 : d->data_left - n;
    for (i = 0; i < rd / (DWORD)d->wblock; i++) {
        int s[8], c;
        const uint8_t *p = d->io + (size_t)i * d->wblock;
        for (c = 0; c < d->src_ch; c++) {
            s[c] = md_wav_sample(d, p + c * (d->wbits / 8));
        }
        md_downmix(s, d->src_ch, dst + (size_t)i * d->ch, d->ch);
    }
    *got = rd / (DWORD)d->wblock;
    return *got ? 0 : 1;
}

/* ---- Media Foundation ---- */
static int md_mf_open(md_dec_t *d, const wchar_t *w, char *err, int cap)
{
    IMFSourceReader *rd = NULL;
    IMFMediaType *mt = NULL, *cur = NULL;
    HRESULT hr;
    UINT32 rate = 0, ch = 0, bits = 0;
    PROPVARIANT pv;
    if (md_mf_thread_init(err, cap) != 0) {
        return -1;
    }
    hr = pm_MFCreateSourceReaderFromURL(w, NULL, &rd);
    if (FAILED(hr)) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "kein Systemdekoder fuer %s (0x%08lX)", ml_fmt_name(d->fmt),
                    (unsigned long)hr);
        return -1;
    }
    IMFSourceReader_SetStreamSelection(rd, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    hr = IMFSourceReader_SetStreamSelection(rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
    if (SUCCEEDED(hr)) {
        hr = pm_MFCreateMediaType(&mt);
    }
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetGUID(mt, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(mt, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
        IMFMediaType_SetUINT32(mt, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        hr = IMFSourceReader_SetCurrentMediaType(rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, mt);
    }
    if (SUCCEEDED(hr)) {
        hr = IMFSourceReader_GetCurrentMediaType(rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur);
    }
    if (SUCCEEDED(hr)) {
        IMFMediaType_GetUINT32(cur, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
        IMFMediaType_GetUINT32(cur, &MF_MT_AUDIO_NUM_CHANNELS, &ch);
        IMFMediaType_GetUINT32(cur, &MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
    }
    md_rel((IUnknown *)cur);
    md_rel((IUnknown *)mt);
    if (FAILED(hr) || rate < 4000 || rate > 384000 || ch < 1 || ch > 8 || bits != 16) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "PCM-Ausgabe nicht moeglich (hr 0x%08lX, %u Hz, %u Kan., %u Bit)",
                    (unsigned long)hr, rate, ch, bits);
        md_rel((IUnknown *)rd);
        return -1;
    }
    d->rd = rd;
    d->mf = 1;
    d->src_rate = (int)rate;
    d->src_ch = (int)ch;
    PropVariantInit(&pv);
    if (SUCCEEDED(IMFSourceReader_GetPresentationAttribute(rd, (DWORD)MF_SOURCE_READER_MEDIASOURCE, &MF_PD_DURATION,
                                                           &pv)) &&
        pv.vt == VT_UI8) {
        d->secs = (double)pv.uhVal.QuadPart / 1e7;
    }
    PropVariantClear(&pv);
    return 0;
}

static int md_mf_src(md_dec_t *d, int16_t *dst, uint32_t frames, uint32_t *got)
{
    uint32_t fb = (uint32_t)(2 * d->src_ch);
    *got = 0;
    while (*got < frames) {
        if (d->pend_off + fb <= d->pend_n) {
            uint32_t k = (d->pend_n - d->pend_off) / fb, i;
            if (k > frames - *got) {
                k = frames - *got;
            }
            for (i = 0; i < k; i++) {
                const int16_t *p = (const int16_t *)(d->pend + d->pend_off) + (size_t)i * d->src_ch;
                int s[8], c;
                for (c = 0; c < d->src_ch; c++) {
                    s[c] = p[c];
                }
                md_downmix(s, d->src_ch, dst + (size_t)(*got + i) * d->ch, d->ch);
            }
            d->pend_off += k * fb;
            *got += k;
            continue;
        }
        if (d->eof) {
            break;
        }
        {
            DWORD idx = 0, fl = 0, n = 0;
            LONGLONG ts = 0;
            IMFSample *smp = NULL;
            IMFMediaBuffer *mb = NULL;
            BYTE *p = NULL;
            HRESULT hr = IMFSourceReader_ReadSample(d->rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &idx, &fl,
                                                    &ts, &smp);
            if (FAILED(hr) || (fl & MF_SOURCE_READERF_ERROR)) {
                md_rel((IUnknown *)smp);
                return *got ? 0 : -1;
            }
            if (fl & MF_SOURCE_READERF_ENDOFSTREAM) {
                d->eof = 1;
            }
            if (!smp) {
                continue;
            }
            hr = IMFSample_ConvertToContiguousBuffer(smp, &mb);
            if (SUCCEEDED(hr)) {
                hr = IMFMediaBuffer_Lock(mb, &p, NULL, &n);
            }
            if (SUCCEEDED(hr)) {
                n -= n % fb;
                if (n > d->pend_cap) {
                    uint8_t *q = (uint8_t *)realloc(d->pend, n);
                    if (!q) {
                        IMFMediaBuffer_Unlock(mb);
                        md_rel((IUnknown *)mb);
                        md_rel((IUnknown *)smp);
                        return -1;
                    }
                    d->pend = q;
                    d->pend_cap = n;
                }
                memcpy(d->pend, p, n);
                d->pend_n = n;
                d->pend_off = 0;
                IMFMediaBuffer_Unlock(mb);
            }
            md_rel((IUnknown *)mb);
            md_rel((IUnknown *)smp);
            if (FAILED(hr)) {
                return *got ? 0 : -1;
            }
        }
    }
    return (*got == 0 && d->eof) ? 1 : 0;
}

/* ---- Ogg Vorbis (eigener Dekoder, music_vorbis.c) ---- */
static int md_hread(void *ctx, uint8_t *buf, uint32_t n)
{
    DWORD got = 0;
    if (!ReadFile((HANDLE)ctx, buf, n, &got, NULL)) {
        return -1;
    }
    return (int)got;
}

/* Dauer aus der Granule-Position der letzten Ogg-Seite (Ende der Datei), 0 = unbekannt */
static double md_ogg_secs(HANDLE h, int rate)
{
    LARGE_INTEGER sz, at;
    uint8_t *b;
    DWORD got = 0, i;
    double secs = 0.0;
    if (rate <= 0 || !GetFileSizeEx(h, &sz)) {
        return 0.0;
    }
    at.QuadPart = sz.QuadPart > 65536 ? sz.QuadPart - 65536 : 0;
    b = (uint8_t *)malloc(65536);
    if (!b) {
        return 0.0;
    }
    if (SetFilePointerEx(h, at, NULL, FILE_BEGIN) && ReadFile(h, b, 65536, &got, NULL) && got >= 27) {
        for (i = got - 27 + 1; i-- > 0;) {
            if (b[i] == 'O' && memcmp(b + i, "OggS", 4) == 0 && b[i + 4] == 0) {
                int64_t g;
                memcpy(&g, b + i + 6, 8);
                if (g > 0) {
                    secs = (double)g / rate;
                }
                break;
            }
        }
    }
    free(b);
    return secs;
}

static int md_mv_src(md_dec_t *d, int16_t *dst, uint32_t frames, uint32_t *got)
{
    uint32_t i;
    int r;
    if (frames > d->mvb_cap) {
        int16_t *q = (int16_t *)realloc(d->mvb, (size_t)frames * (size_t)d->src_ch * sizeof(int16_t));
        if (!q) {
            return -1;
        }
        d->mvb = q;
        d->mvb_cap = frames;
    }
    r = mv_read(d->mv, d->mvb, frames, got);
    for (i = 0; i < *got; i++) {
        int s[8], c;
        for (c = 0; c < d->src_ch; c++) {
            s[c] = d->mvb[(size_t)i * d->src_ch + c];
        }
        md_downmix(s, d->src_ch, dst + (size_t)i * d->ch, d->ch);
    }
    return r;
}

static int md_src(md_dec_t *d, int16_t *dst, uint32_t frames, uint32_t *got)
{
    if (d->mv) {
        return md_mv_src(d, dst, frames, got);
    }
    return d->mf ? md_mf_src(d, dst, frames, got) : md_wav_src(d, dst, frames, got);
}

/* ---- Effekte ---- */
static void md_bq_set(md_bq_t *q, int hp, double f0, double fs)
{
    double w0 = 2.0 * 3.14159265358979 * f0 / fs, cw = cos(w0), al = sin(w0) / (2.0 * 0.7071), a0 = 1.0 + al;
    if (hp) {
        q->b0 = (float)((1.0 + cw) / 2.0 / a0);
        q->b1 = (float)(-(1.0 + cw) / a0);
    } else {
        q->b0 = (float)((1.0 - cw) / 2.0 / a0);
        q->b1 = (float)((1.0 - cw) / a0);
    }
    q->b2 = q->b0;
    q->a1 = (float)(-2.0 * cw / a0);
    q->a2 = (float)((1.0 - al) / a0);
    memset(q->z1, 0, sizeof q->z1);
    memset(q->z2, 0, sizeof q->z2);
}

static float md_bq(md_bq_t *q, int c, float x)
{
    float y = q->b0 * x + q->z1[c];
    q->z1[c] = q->b1 * x - q->a1 * y + q->z2[c];
    q->z2[c] = q->b2 * x - q->a2 * y;
    return y;
}

static void md_fx(md_dec_t *d, int16_t *s, uint32_t frames)
{
    uint32_t i;
    int c;
    if (!d->fx_on) {
        return;
    }
    for (i = 0; i < frames; i++) {
        for (c = 0; c < d->ch; c++) {
            float x = (float)s[i * d->ch + c] / 32768.0f * d->gain;
            if (d->radio) { /* VT-Radio: Bandpass 300 Hz..4 kHz, leichte Saettigung (Kassettengeraet im Cockpit) */
                x = md_bq(&d->lp, c, md_bq(&d->hp, c, x)) * 1.6f;
                x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
                x = x * (1.5f - 0.5f * x * x) * 0.8f;
            }
            s[i * d->ch + c] = md_clip((int)lrintf(x * 32767.0f));
        }
    }
}

void md_set_fx(md_dec_t *d, int gain_db100, int radio)
{
    if (!d) {
        return;
    }
    d->gain = (float)pow(10.0, gain_db100 / 2000.0);
    d->radio = radio ? 1 : 0;
    d->fx_on = gain_db100 != 0 || d->radio;
    if (d->radio) {
        md_bq_set(&d->hp, 1, 300.0, d->rate);
        md_bq_set(&d->lp, 0, 4000.0, d->rate);
    }
}

/* ---- oeffnen / lesen ---- */
md_dec_t *md_open(const char *path_u8, char *err, int cap)
{
    wchar_t w[ML_PATH];
    md_dec_t *d;
    HANDLE h;
    uint8_t hd[64];
    DWORD got = 0;
    int rc = -1;
    if (err && cap) {
        err[0] = 0;
    }
    if (!path_u8 || md_u8w(path_u8, w, ML_PATH) != 0) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "Pfad ungueltig");
        return NULL;
    }
    h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN,
                    NULL);
    if (h == INVALID_HANDLE_VALUE) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "Datei nicht lesbar (Fehler %lu)", (unsigned long)GetLastError());
        return NULL;
    }
    d = (md_dec_t *)calloc(1, sizeof *d);
    if (!d) {
        CloseHandle(h);
        return NULL;
    }
    d->h = INVALID_HANDLE_VALUE;
    ReadFile(h, hd, sizeof hd, &got, NULL);
    d->fmt = ml_sniff(hd, got);
    if (d->fmt == ML_FMT_UNKNOWN) {
        _snprintf_s(err, (size_t)cap, _TRUNCATE, "Format unbekannt (erwartet MP3/OGG/FLAC/WAV/WMA)");
        CloseHandle(h);
        free(d);
        return NULL;
    }
    if (d->fmt == ML_FMT_WAV) {
        LARGE_INTEGER z;
        z.QuadPart = 0;
        SetFilePointerEx(h, z, NULL, FILE_BEGIN);
        rc = md_wav_open(d, h, err, cap);
        if (rc != 0) {
            CloseHandle(h);
            d->h = INVALID_HANDLE_VALUE;
        }
    } else if (d->fmt == ML_FMT_OGG) { /* eigener Vorbis-Dekoder; Opus u. a. -> Media Foundation (falls vorhanden) */
        LARGE_INTEGER z;
        z.QuadPart = 0;
        SetFilePointerEx(h, z, NULL, FILE_BEGIN);
        d->mv = mv_open(md_hread, h, err, cap);
        if (d->mv) { /* Dauer ueber ein zweites Handle (der Dekoder liest weiter am ersten) */
            HANDLE h2 = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            mv_info(d->mv, &d->src_rate, &d->src_ch);
            if (h2 != INVALID_HANDLE_VALUE) {
                d->secs = md_ogg_secs(h2, d->src_rate);
                CloseHandle(h2);
            }
        }
        if (d->mv) {
            d->h = h;
            rc = 0;
        } else {
            CloseHandle(h);
            rc = 1;
        }
    } else {
        CloseHandle(h);
    }
    if (rc != 0 && !(rc < 0 && d->fmt == ML_FMT_WAV)) {
        char e1[160], e2[160];
        e2[0] = 0;
        strncpy_s(e1, sizeof e1, err ? err : "", _TRUNCATE);
        if (md_mf_open(d, w, e2, sizeof e2) == 0) {
            rc = 0;
        } else {
            _snprintf_s(err, (size_t)cap, _TRUNCATE, "%s%s%s", e1, e1[0] ? "; " : "", e2);
        }
    }
    if (rc != 0) {
        md_close(d);
        return NULL;
    }
    d->ch = d->src_ch >= 2 ? 2 : 1;
    d->rate = d->src_rate;
    d->decim = 1;
    if (d->src_rate > 48000) {
        if (d->src_rate % 4 == 0 && d->src_rate / 4 >= 44100 && d->src_rate / 4 <= 48000) {
            d->decim = 4;
        } else if (d->src_rate % 2 == 0 && d->src_rate / 2 >= 44100 && d->src_rate / 2 <= 48000) {
            d->decim = 2;
        }
        if (d->decim > 1) {
            d->rate = d->src_rate / d->decim;
        } else {
            d->rate = 48000;
            d->step = (double)d->src_rate / 48000.0;
        }
    }
    d->sb = (int16_t *)malloc((size_t)MD_SRCBUF * 2 * sizeof(int16_t));
    if (!d->sb) {
        md_close(d);
        return NULL;
    }
    md_set_fx(d, 0, 0);
    return d;
}

void md_format(const md_dec_t *d, int *rate, int *ch)
{
    *rate = d ? d->rate : 0;
    *ch = d ? d->ch : 0;
}

double md_secs(const md_dec_t *d) { return d ? d->secs : 0.0; }
int md_fmt(const md_dec_t *d) { return d ? d->fmt : ML_FMT_UNKNOWN; }

/* naechsten Quellrahmen (nach Downmix) holen; 0 = ok, 1 = Ende, <0 = Fehler */
static int md_next_src(md_dec_t *d, int16_t *f)
{
    if (d->sb_off >= d->sb_n) {
        uint32_t g = 0;
        int r;
        if (d->src_end) {
            return 1;
        }
        r = md_src(d, d->sb, MD_SRCBUF, &g);
        if (r < 0) {
            return r;
        }
        if (r == 1 || g == 0) {
            d->src_end = 1;
            if (g == 0) {
                return 1;
            }
        }
        d->sb_n = g;
        d->sb_off = 0;
    }
    memcpy(f, d->sb + (size_t)d->sb_off * d->ch, (size_t)d->ch * sizeof(int16_t));
    d->sb_off++;
    return 0;
}

int md_read(md_dec_t *d, int16_t *dst, uint32_t frames, uint32_t *got)
{
    int r = 0;
    *got = 0;
    if (!d) {
        return -1;
    }
    if (d->decim == 1 && d->step == 0.0) {
        while (*got < frames) {
            uint32_t g = 0, k;
            if (d->sb_off < d->sb_n) {
                k = d->sb_n - d->sb_off;
                if (k > frames - *got) {
                    k = frames - *got;
                }
                memcpy(dst + (size_t)*got * d->ch, d->sb + (size_t)d->sb_off * d->ch, (size_t)k * d->ch * 2);
                d->sb_off += k;
                *got += k;
                continue;
            }
            if (d->src_end) {
                r = 1;
                break;
            }
            r = md_src(d, dst + (size_t)*got * d->ch, frames - *got, &g); /* direkt in den Zielpuffer */
            *got += g;
            if (r < 0) {
                break;
            }
            if (r == 1 || g == 0) {
                d->src_end = 1;
                r = 1;
                break;
            }
        }
    } else if (d->decim > 1) {
        while (*got < frames) {
            int acc[2] = { 0, 0 }, k, c, n = 0;
            for (k = 0; k < d->decim; k++) {
                int16_t f[2];
                r = md_next_src(d, f);
                if (r != 0) {
                    break;
                }
                for (c = 0; c < d->ch; c++) {
                    acc[c] += f[c];
                }
                n++;
            }
            if (n) {
                for (c = 0; c < d->ch; c++) {
                    dst[(size_t)*got * d->ch + c] = md_clip(acc[c] / n);
                }
                (*got)++;
            }
            if (r != 0) {
                break;
            }
        }
    } else { /* linear: Ausgabe zwischen prev (Position i) und next (i + 1), pos = Bruchteil */
        while (*got < frames) {
            int c;
            if (d->have_prev < 2) {
                if (d->have_prev == 0) {
                    r = md_next_src(d, d->prev);
                    if (r != 0) {
                        break;
                    }
                    d->have_prev = 1;
                }
                r = md_next_src(d, d->next);
                if (r != 0) {
                    break;
                }
                d->have_prev = 2;
            }
            for (c = 0; c < d->ch; c++) {
                dst[(size_t)*got * d->ch + c] = md_clip((int)lrint(d->prev[c] + (d->next[c] - d->prev[c]) * d->pos));
            }
            (*got)++;
            d->pos += d->step;
            while (d->pos >= 1.0) {
                memcpy(d->prev, d->next, sizeof d->prev);
                d->pos -= 1.0;
                r = md_next_src(d, d->next);
                if (r != 0) {
                    d->have_prev = 1;
                    break;
                }
            }
            if (r != 0) {
                break;
            }
        }
    }
    if (*got) {
        md_fx(d, dst, *got);
        return 0;
    }
    return r < 0 ? r : 1;
}

void md_close(md_dec_t *d)
{
    if (!d) {
        return;
    }
    if (d->h != INVALID_HANDLE_VALUE && d->h) {
        CloseHandle(d->h);
    }
    md_rel((IUnknown *)d->rd);
    mv_close(d->mv);
    free(d->mvb);
    free(d->io);
    free(d->pend);
    free(d->sb);
    free(d);
}

int md_probe(const char *path_u8, uint32_t *ms, int *fmt, char *err, int cap)
{
    md_dec_t *d = md_open(path_u8, err, cap);
    if (ms) {
        *ms = 0;
    }
    if (fmt) {
        *fmt = d ? d->fmt : ml_probe(path_u8);
    }
    if (!d) {
        return -1;
    }
    if (ms) {
        *ms = (uint32_t)(d->secs * 1000.0 + 0.5);
    }
    md_close(d);
    return 0;
}
