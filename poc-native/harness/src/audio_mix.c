/* audio_mix.c - DirectSound-HLE: WAV-Capture, WinMM-Ausgabe, Loader-Header-
 * Fenster (A7B), WASAPI-Live-Ausgabe (Ring + Thread) und Mixer-Thread.
 * W68 SPLIT: 1:1 aus audio_out.c verschoben. */
#include "audio_int.h"
#include "sb_profile.h" /* W229 SBA() */
#include "sb_pause.h" /* W188 GAME-MENU: g_sb_paused */
#include "render_vexp.h" /* W255 VIDEO-EXPORT */
#include "audio_vol.h" /* W303 AUDIO-VOLUME */
#include "audio_lat.h" /* W630 AUDIO-ALTTAB */
#include "sb_mstone.h" /* W713 PROTON-DIAG: Meilenstein audio */
static int g_ms_audio_skip; /* W713: Meilenstein audio "skip" gesetzt */
#include <share.h> /* _SH_DENYNO (W102) */

/* W633 ESC-SIMPLE: 1 = Spieler hat im ESC-Menue "Ton" ausgeschaltet (Start mit Ton): alle Stimmen stumm, cfg audio=0
 * gilt ab dem naechsten Start ganz. Schreibt nur sb_overlay.c (Render-Thread), liest der Mischer je Stimme. */
volatile long g_au_user_mute;

/* ---------- WAV-Writer (kill-sicher: Header pro Chunk neu) ---------- */
static void au_wav_write_header(void)
{
    uint8_t h[44];
    au32 datasz = g_wav_bytes;
    au32 riff = 36 + datasz;
    if (!g_wav)
        return;
    memcpy(h, "RIFF", 4);
    memcpy(h + 4, &riff, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    h[16] = 16;
    h[17] = h[18] = h[19] = 0;
    h[20] = 1;
    h[21] = 0; /* PCM */
    h[22] = 2;
    h[23] = 0; /* stereo */
    {
        au32 r = MIXRATE;
        au32 b = MIXRATE * 4;
        memcpy(h + 24, &r, 4);
        memcpy(h + 28, &b, 4);
    }
    h[32] = 4;
    h[33] = 0; /* blockalign */
    h[34] = 16;
    h[35] = 0; /* bits */
    memcpy(h + 36, "data", 4);
    memcpy(h + 40, &datasz, 4);
    fseek(g_wav, 0, SEEK_SET);
    fwrite(h, 1, 44, g_wav);
    fseek(g_wav, 0, SEEK_END);
    fflush(g_wav);
}

static void au_wav_open(void)
{
    if (g_wav || !g_cfg.audio_capture)
        return;
    _snprintf_s(g_wav_path, sizeof g_wav_path, _TRUNCATE, "%s/audio.wav",
                hcfg_out_dir());
    if (fopen_s(&g_wav, g_wav_path, "wb") == 0 && g_wav) {
        g_wav_bytes = 0;
        au_wav_write_header();
        HLOG_I("AUDIO capture: %s (44100/16/stereo)", g_wav_path);
    } else {
        g_wav = NULL;
        HLOG_W("AUDIO capture: %s nicht schreibbar", g_wav_path);
    }
}

/* ---------- WinMM-Ausgabe (best-effort) ---------- */
/* A7B: Header-Fenster (Definition vor WASAPI-Abschnitt, WinMM nutzt mit) */
static int au_hdr_to_loader(void);
static void au_hdr_to_game(int token);
#define WO_NBUF 6
static WAVEHDR g_wo_hdr[WO_NBUF];
static int16_t *g_wo_buf[WO_NBUF];
static int g_wo_next;

static void CALLBACK au_wo_cb(HWAVEOUT hwo, UINT msg, DWORD_PTR inst,
                                       DWORD_PTR p1, DWORD_PTR p2)
{
    (void)hwo;
    (void)inst;
    (void)p1;
    (void)p2;
    if (msg == WOM_DONE)
        InterlockedDecrement(&g_wo_queued);
}

static void au_wo_open(void)
{
    WAVEFORMATEX w;
    int i;
    if (g_wo_ok != 0)
        return;
    memset(&w, 0, sizeof w);
    w.wFormatTag = WAVE_FORMAT_PCM;
    w.nChannels = 2;
    w.nSamplesPerSec = MIXRATE;
    w.nAvgBytesPerSec = MIXRATE * 4;
    w.nBlockAlign = 4;
    w.wBitsPerSample = 16;
    /* Best-effort: waveOutOpen kann auf kopflosen/defekten Stacks
     * faulten (0xC000000D, W4_a5) -> SEH-geschuetzt, WAV weiter. */
    __try {
        if (waveOutOpen(&g_wo, WAVE_MAPPER, &w, (DWORD_PTR)au_wo_cb, 0,
                        CALLBACK_FUNCTION) != MMSYSERR_NOERROR) {
            g_wo_ok = -1;
            HLOG_W("AUDIO waveOutOpen: kein Geraet (WAV weiter)");
            sb_ms_mark(SB_MS_AUDIO, SB_MSS_WARN, 1); /* W713: still weiter */
            return;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_wo_ok = -1;
        HLOG_W("AUDIO waveOutOpen fault (Subsystem defekt, WAV weiter)");
        return;
    }
    for (i = 0; i < WO_NBUF; i++) {
        g_wo_buf[i] =
            (int16_t *)malloc(MIXCHUNK * 2 * sizeof(int16_t));
        memset(&g_wo_hdr[i], 0, sizeof g_wo_hdr[i]);
        g_wo_hdr[i].lpData = (LPSTR)g_wo_buf[i];
        g_wo_hdr[i].dwBufferLength = MIXCHUNK * 4;
        waveOutPrepareHeader(g_wo, &g_wo_hdr[i], sizeof(WAVEHDR));
    }
    g_wo_ok = 1;
    HLOG_I("AUDIO live: WinMM waveOut 44100/16/stereo");
    sb_ms_mark(SB_MS_AUDIO, SB_MSS_OK, 0); /* W713 */
}

static void au_wo_write(const int16_t *s)
{
    if (g_wo_ok == 0)
        { /* A7B: Header-Fenster (W4-Faultursache: WinMM validiert Header) */
            int htok = au_hdr_to_loader();
            __try {
                au_wo_open();
            } __finally {
                au_hdr_to_game(htok);
            }
        }
    if (g_wo_ok != 1)
        return;
    if (g_wo_queued >= WO_NBUF)
        return; /* Ueberlauf: Chunk verwerfen (Live bleibt synchron) */
    memcpy(g_wo_buf[g_wo_next], s, MIXCHUNK * 4);
    waveOutWrite(g_wo, &g_wo_hdr[g_wo_next], sizeof(WAVEHDR));
    g_wo_next = (g_wo_next + 1) % WO_NBUF;
    InterlockedIncrement(&g_wo_queued);
}

/* ---------- Loader-Header-Fenster (A7B) ----------
 * WURZELURSACHE WinMM/WASAPI-Fault (0xC000000D): Das XBE liegt ueber dem
 * Loader-Image (Basis 0x10000); seit dem Mappen stehen dort XBE-Bytes statt
 * PE-Headern. Windows-APIs, die die Haupt-Image-Header validieren
 * (CreateThread, COM-Aktivierung, waveOutOpen u. a.), faulten. kernel_hle.c
 * loest das fuer CreateThread per xbe_swap_headers (Kernel-Datei, fremde
 * Baustelle); hier die lokale Variante fuer Audio-COM/WinMM: Loader-Header
 * einmalig aus der Exe-Datei lesen, pro Aufruf einblenden -> Aufruf
 * (SEH-gesichert) -> zurueck. Rest-Risiko wie beim Kernel-Swap (partielles
 * Ineinandergreifen hinterlaesst Loader-Bytes, mikrosekunden-klein, Setup
 * laeuft 1x pro Lauf) -> W10 (Swap unter Sperre stellen). */
static uint8_t *au_hdr_loader, *au_hdr_shadow;
static au32 au_hdr_n;
static uintptr_t au_hdr_base;
static int au_hdr_ready; /* -1 defekt, 0 unversucht, 1 bereit */
static CRITICAL_SECTION au_hdr_cs;
static int au_hdr_cs_init;

static au32 au_rd32le(const uint8_t *p)
{
    return (au32)p[0] | ((au32)p[1] << 8) | ((au32)p[2] << 16) |
        ((au32)p[3] << 24);
}

static void au_hdr_init(void)
{
    char path[512];
    FILE *f = NULL;
    uint8_t *file = NULL;
    long sz = 0;
    au32 e_lfanew, sizeh;
    if (au_hdr_ready)
        return;
    au_hdr_ready = -1;
    if (!au_hdr_cs_init) {
        InitializeCriticalSection(&au_hdr_cs);
        au_hdr_cs_init = 1;
    }
    au_hdr_base = (uintptr_t)GetModuleHandle(NULL);
    if (!au_hdr_base)
        return;
    if (!GetModuleFileNameA(NULL, path, sizeof path))
        return;
    if (fopen_s(&f, path, "rb") != 0 || !f)
        return;
    fseek(f, 0, SEEK_END);
    sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0x400 || sz > 64 * 1024 * 1024) {
        fclose(f);
        return;
    }
    file = (uint8_t *)malloc((size_t)sz);
    if (!file || fread(file, 1, (size_t)sz, f) != (size_t)sz) {
        free(file);
        fclose(f);
        return;
    }
    fclose(f);
    if (file[0] != 'M' || file[1] != 'Z') {
        free(file);
        return;
    }
    e_lfanew = au_rd32le(file + 0x3c);
    if (e_lfanew > (au32)sz - 6 || memcmp(file + e_lfanew, "PE\0\0", 4) != 0) {
        free(file);
        return;
    }
    sizeh = au_rd32le(file + e_lfanew + 4 + 20 + 60); /* SizeOfHeaders */
    if (sizeh < 0x200 || sizeh > 0x10000 || sizeh > (au32)sz) {
        free(file);
        return;
    }
    au_hdr_loader = (uint8_t *)malloc(sizeh);
    au_hdr_shadow = (uint8_t *)malloc(sizeh);
    if (!au_hdr_loader || !au_hdr_shadow) {
        free(au_hdr_loader);
        free(au_hdr_shadow);
        au_hdr_loader = au_hdr_shadow = NULL;
        free(file);
        return;
    }
    memcpy(au_hdr_loader, file, sizeh);
    au_hdr_n = sizeh;
    free(file);
    au_hdr_ready = 1;
    HLOG_I("audio: Loader-Header gerettet (%u Bytes @0x%p)", sizeh,
           (void *)au_hdr_base);
}

/* 1 = umgeschaltet (zurueckschalten noetig), 0 = schon Loader/defekt. */
static int au_hdr_to_loader(void)
{
    au_hdr_init();
    if (au_hdr_ready != 1)
        return 0;
    EnterCriticalSection(&au_hdr_cs);
    if (memcmp((void *)au_hdr_base, au_hdr_loader, 64) == 0)
        return 0; /* fremder Swap aktiv (Kernel): mitbenutzen */
    memcpy(au_hdr_shadow, (void *)au_hdr_base, au_hdr_n);
    memcpy((void *)au_hdr_base, au_hdr_loader, au_hdr_n);
    return 1;
}

static void au_hdr_to_game(int token)
{
    if (au_hdr_ready != 1)
        return;
    if (token)
        memcpy((void *)au_hdr_base, au_hdr_shadow, au_hdr_n);
    LeaveCriticalSection(&au_hdr_cs);
}

/* ---------- WASAPI-Live-Ausgabe (A7B, audio_live=1) ----------
 * Shared-Mode-Renderer auf eigenem Thread: der Mixer schreibt Audiobloecke
 * in einen Ringpuffer (eigene Sperre, nie blockierend, bei Ueberlauf wird
 * Aeltestes verworfen = live-synchron), der WASAPI-Thread resampelt
 * 44100 -> Geraete-Rate (linear) und fuettert den Shared-Puffer per Polling
 * (s16/float/s32, Mono..7.1: L/R + Stille). Ohne Geraet: still weiter
 * (WAV laeuft), Reconnect alle 2 s. Kein Fehler ist je fatal (nur Log). */
#define RING_SEC 4
#define RING_FRAMES (MIXRATE * RING_SEC)
static int16_t *g_ring;
static LONG g_ring_rd, g_ring_wr, g_ring_n;
static uint64_t g_ring_total;
static CRITICAL_SECTION g_ring_cs;
static int g_ring_init;
static HANDLE g_wa_thread;
static volatile LONG g_wa_ready;
static volatile LONG g_output_latency_ms;

au32 audio_output_latency_ms(void)
{
    return (au32)InterlockedCompareExchange(&g_output_latency_ms, 0, 0);
}

static int16_t *g_ringx; /* W356 Surround: C, LFE, BL, BR je Ring-Frame (gleiche Indizes) */
static volatile LONG g_wa_ch, g_wa_mask; /* W356: Kanalzahl/-maske des WASAPI-Geraets (0 = keins) */

/* ---------- W630 AUDIO-ALTTAB (GitHub #174): Latenz der Live-Ausgabe halten ----------
 * Befund: Der Ring verwarf erst bei 4 s Inhalt, eine Rueckregelung gab es nicht. Alles, was einmal zu viel
 * darin lag, blieb dauerhaft als Verzoegerung: (a) Uhrendrift QPC-Mischer gegen Geraeteuhr, (b) Aufholschwall
 * des Mischers nach einem Rueckstand. (b) entsteht nach Alt+Tab: Windows 11 vergroebert Sleep bei minimiertem
 * oder verdecktem Fenster trotz timeBeginPeriod(1) auf ~15,6 ms (gemessen: Sleep(1) 1,5 -> 15,4 ms ~2 s nach dem
 * Minimieren). Der Mischer (5-ms-Bloecke, W205) schafft dann nur ~1/3 Echtzeit, sein Rueckstand waechst; bei
 * Rueckkehr holt er ihn im Schwall nach (Sleep(1) wieder 1 ms) und der Ring behielt ihn als Verzoegerung.
 * Fix (audio_lat_ctl=1, Standard; 0 = alt): Mischer und Ausgabe-Thread warten auf einem hochaufloesenden
 * Zeitgeber (nicht vergroebert), der Mischer holt hoechstens 200 ms Rueckstand nach (darueber springt seine
 * Zeit), und der Ausgabe-Thread haelt den Fuellstand per audio_lat.c (Drift-Regelung + Ruecksetzen mit
 * 2-ms-Aus-/Einblendung). Gilt fuer jeden Live-Pfad (SB und LoC teilen Mischer und Ausgabe). */
static au_lat_t g_lat; /* Regler (nur Ausgabe-Thread) */
static volatile LONG g_lat_on;                /* Regler aktiv (Geraet/Null-Ausgabe laeuft) */
static volatile LONG g_lat_q_us, g_lat_ring_us, g_lat_tgt_us, g_lat_ppm; /* letzter Stand fuer Log/F11 */
static volatile LONG g_lat_trims, g_lat_drop_ms;
static volatile LONG g_mix_lag_us, g_mix_lag_max_us, g_mix_resyncs, g_mix_skip_ms; /* Mischer-Rueckstand */
static volatile LONG g_bgsim_bg; /* TEST: 1 = simulierte Hintergrundphase (audio_test_bgsim) */
static volatile LONG g_au_focus_n0, g_au_focus_n1; /* WM_ACTIVATEAPP 0/1 gesehen */

/* Live-Ring-Pfad aktiv: WASAPI (audio_live=1) oder Null-Ausgabe (Test, audio_null_out=1, ohne Ton). */
static int au_live_ring(void)
{
    return g_cfg.audio_live == 1 || (g_cfg.audio_null_out && g_cfg.audio_live != 2);
}

static double au_qpc_us(void)
{
    static LONGLONG f;
    LARGE_INTEGER q;
    if (!f) {
        LARGE_INTEGER x;
        QueryPerformanceFrequency(&x);
        f = x.QuadPart ? x.QuadPart : 1;
    }
    QueryPerformanceCounter(&q);
    return (double)q.QuadPart * 1e6 / (double)f;
}

/* Warten der Live-Ausgabe. hr = 1: hochaufloesender Zeitgeber (CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, von der
 * Windows-11-Vergroeberung nicht betroffen), sonst Sleep wie bisher. TEST audio_test_bgsim: in der simulierten
 * Hintergrundphase endet ein Sleep-Warten erst auf dem naechsten 15,625-ms-Raster (wie gemessen), der Zeitgeber
 * nur mit audio_test_bgsim_hr=1. */
#define AU_BG_TICK_US 15625.0
static void au_wait_us(HANDLE *tm, double us, int hr)
{
    if (us <= 0.0)
        return;
    if (InterlockedCompareExchange(&g_bgsim_bg, 0, 0) && (!hr || g_cfg.audio_test_bgsim_hr)) {
        double now = au_qpc_us();
        us = ceil((now + us) / AU_BG_TICK_US) * AU_BG_TICK_US - now;
        hr = 1; /* Raster genau treffen */
    }
    if (hr) {
        if (!*tm) {
            *tm = CreateWaitableTimerExW(NULL, NULL, 0x00000002u /* HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
            if (!*tm)
                *tm = CreateWaitableTimerExW(NULL, NULL, 0, TIMER_ALL_ACCESS);
            if (!*tm)
                *tm = INVALID_HANDLE_VALUE;
        }
        if (*tm != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER due;
            due.QuadPart = -(LONGLONG)(us * 10.0);
            if (due.QuadPart > -1)
                due.QuadPart = -1;
            if (SetWaitableTimer(*tm, &due, 0, NULL, NULL, FALSE)) {
                WaitForSingleObject(*tm, 1000);
                return;
            }
        }
    }
    Sleep((DWORD)((us + 999.0) / 1000.0));
}

/* TEST audio_test_bgsim: Phasen abwechselnd Vordergrund/Hintergrund (je audio_test_bgsim s, ab Mischerstart);
 * beim Wechsel WM_ACTIVATEAPP an das eigene (verborgene) Fenster posten - kein Fokuswechsel, keine Eingabe. */
HWND sb_render_hwnd(void); /* d3d11_render.c */
static void au_bgsim_tick(void)
{
    static double t0;
    static int last_ph;
    static unsigned cyc;
    double now;
    int ph;
    if (g_cfg.audio_test_bgsim <= 0)
        return;
    now = au_qpc_us();
    if (t0 == 0.0)
        t0 = now;
    ph = (int)((uint64_t)((now - t0) / ((double)g_cfg.audio_test_bgsim * 1e6)) & 1u);
    if (ph != last_ph) {
        HWND h = sb_render_hwnd();
        last_ph = ph;
        if (ph)
            cyc++;
        InterlockedExchange(&g_bgsim_bg, ph);
        if (h)
            PostMessageA(h, WM_ACTIVATEAPP, ph ? FALSE : TRUE, 0);
        HLOG_I("AUDIO-BGSIM (W630): %s, Zyklus %u (WM_ACTIVATEAPP %d %s)", ph ? "Hintergrund" : "Vordergrund", cyc,
               ph ? 0 : 1, h ? "gepostet" : "ohne Fenster");
    }
}

static void ring_init(void)
{
    if (!g_ring_init) {
        InitializeCriticalSection(&g_ring_cs);
        g_ring = (int16_t *)malloc((size_t)RING_FRAMES * 2 * sizeof(int16_t));
        g_ringx = (int16_t *)calloc((size_t)RING_FRAMES * 4, sizeof(int16_t));
        g_ring_init = 1;
    }
}

/* Append one mixer block; the low-latency path uses shorter blocks.
 * W356: s6 != NULL = 6 Kanaele je Frame (Surround), sonst s = Stereo (weitere Kanaele 0). */
static void ring_write_any(const int16_t *s, const int16_t *s6, au32 n)
{
    au32 i;
    ring_init();
    if (!g_ring)
        return;
    EnterCriticalSection(&g_ring_cs);
    for (i = 0; i < n; i++) {
        if (g_ring_n >= RING_FRAMES) {
            if (++g_ring_rd >= RING_FRAMES)
                g_ring_rd = 0;
            g_ring_n--;
        }
        if (s6) {
            g_ring[g_ring_wr * 2] = s6[i * 6];
            g_ring[g_ring_wr * 2 + 1] = s6[i * 6 + 1];
            if (g_ringx)
                memcpy(g_ringx + (size_t)g_ring_wr * 4, s6 + i * 6 + 2, 4 * sizeof(int16_t));
        } else {
            g_ring[g_ring_wr * 2] = s[i * 2];
            g_ring[g_ring_wr * 2 + 1] = s[i * 2 + 1];
            if (g_ringx)
                memset(g_ringx + (size_t)g_ring_wr * 4, 0, 4 * sizeof(int16_t));
        }
        if (++g_ring_wr >= RING_FRAMES)
            g_ring_wr = 0;
        g_ring_n++;
    }
    g_ring_total += n;
    LeaveCriticalSection(&g_ring_cs);
}

static void ring_write(const int16_t *s, au32 n)
{
    ring_write_any(s, NULL, n);
}

static void ring_write6(const int16_t *s6, au32 n)
{
    ring_write_any(NULL, s6, n);
}

/* Bis zu n Frames lesen, Rueckgabe Anzahl. W356: dstx != NULL = weitere 4 Kanaele je Frame. */
static LONG ring_read_x(int16_t *dst, int16_t *dstx, LONG n);

static LONG ring_read_x(int16_t *dst, int16_t *dstx, LONG n)
{
    LONG got = 0;
    if (!g_ring_init || !g_ring)
        return 0;
    EnterCriticalSection(&g_ring_cs);
    while (got < n && g_ring_n > 0) {
        dst[got * 2] = g_ring[g_ring_rd * 2];
        dst[got * 2 + 1] = g_ring[g_ring_rd * 2 + 1];
        if (dstx) {
            if (g_ringx)
                memcpy(dstx + got * 4, g_ringx + (size_t)g_ring_rd * 4, 4 * sizeof(int16_t));
            else
                memset(dstx + got * 4, 0, 4 * sizeof(int16_t));
        }
        if (++g_ring_rd >= RING_FRAMES)
            g_ring_rd = 0;
        g_ring_n--;
        got++;
    }
    LeaveCriticalSection(&g_ring_cs);
    return got;
}

static LONG ring_count(void)
{
    LONG n;
    if (!g_ring_init || !g_ring)
        return 0;
    EnterCriticalSection(&g_ring_cs);
    n = g_ring_n;
    LeaveCriticalSection(&g_ring_cs);
    return n;
}

static uint64_t ring_consumed(void)
{
    uint64_t n;
    EnterCriticalSection(&g_ring_cs);
    n = g_ring_total - g_ring_n;
    LeaveCriticalSection(&g_ring_cs);
    return n;
}

/* W630: die aeltesten n Frames verwerfen (mindestens keep bleiben stehen), Rueckgabe verworfen. Zaehlt als
 * gelesen (ring_consumed bleibt die Position im Mischstrom). */
static LONG ring_drop(LONG n, LONG keep)
{
    if (!g_ring_init || !g_ring || n <= 0)
        return 0;
    EnterCriticalSection(&g_ring_cs);
    if (n > g_ring_n - keep)
        n = g_ring_n - keep;
    if (n > 0) {
        g_ring_rd = (LONG)(((int64_t)g_ring_rd + n) % RING_FRAMES);
        g_ring_n -= n;
    } else
        n = 0;
    LeaveCriticalSection(&g_ring_cs);
    return n;
}

/* PKEY_Device_FriendlyName = {A45C254E-DF1C-4EFD-8020-67D146A850E0}, PID 14
 * (manuell definiert: kein Link gegen propsys-GUIDs noetig). */
static const PROPERTYKEY kPKEY_DevName = { { 0xa45c254e, 0xdf1c, 0x4efd,
                                             { 0x80, 0x20, 0x67, 0xd1, 0x46,
                                               0xa8, 0x50, 0xe0 } },
                                           14 };

/* KSDATAFORMAT_SUBTYPE_IEEE_FLOAT = 00000003-0000-0010-8000-00AA00389B71 */
/* WASAPI-Klassen/Interfaces (Werte aus SDK mmdeviceapi.h/audioclient.h;
 * die IID_*-Symbole liegen nicht in uuid.lib, daher manuell). */
static const GUID kCLSID_MMDE = { 0xbcde0395, 0xe52f, 0x467c,
                                  { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69,
                                    0x2e } };
static const GUID kIID_MMDE = { 0xa95664d2, 0x9614, 0x4f35,
                                { 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17,
                                  0xe6 } };
static const GUID kIID_AudioCli = { 0x1cb9ad4c, 0xdbfa, 0x4c32,
                                    { 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03,
                                      0xb2 } };
static const GUID kIID_RenderCli = { 0xf294acfc, 0x3146, 0x4483,
                                     { 0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2,
                                       0x60, 0xe2 } };
static const GUID kIID_AudioClock = { 0xcd63314f, 0x3fba, 0x4a1b,
                                    { 0x81, 0x2c, 0xef, 0x96, 0x35, 0x87, 0x28, 0xe7 } };
static const GUID kSubFloat = { 0x00000003, 0x0000, 0x0010,
                                { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b,
                                  0x71 } };

static void wa_device_name(IMMDevice *dev, char *out, size_t cap)
{
    IPropertyStore *ps = NULL;
    PROPVARIANT pv;
    strncpy_s(out, cap, "Standardgeraet", cap - 1);
    if (!dev)
        return;
    if (FAILED(dev->lpVtbl->OpenPropertyStore(dev, STGM_READ, &ps)) || !ps)
        return;
    memset(&pv, 0, sizeof pv);
    if (SUCCEEDED(ps->lpVtbl->GetValue(ps, &kPKEY_DevName, &pv))) {
        if (pv.vt == VT_LPWSTR && pv.pwszVal) {
            WideCharToMultiByte(CP_ACP, 0, pv.pwszVal, -1, out, (int)cap,
                                NULL, NULL);
            CoTaskMemFree(pv.pwszVal); /* statt PropVariantClear */
        }
    }
    ps->lpVtbl->Release(ps);
}

/* W356 Surround: Matrix Geraetekanal <- FL FR C LFE BL BR aus der Kanalmaske (i-tes gesetztes Bit =
 * Kanal i). Fehlende Mitte/Rueckkanaele werden nach ITU (-3 dB) auf vorn gefaltet, LFE ohne Lautsprecher
 * entfaellt; 7.1: hinten auf Rueck- und Seitenpaar je -3 dB. */
#define WA_MAXCH 8
static float g_wa_map[WA_MAXCH][6];
static void wa_build_map(DWORD mask, WORD ch)
{
    DWORD bits[WA_MAXCH];
    int n = 0, c, back, side, fc;
    DWORD b;
    memset(g_wa_map, 0, sizeof g_wa_map);
    if (!mask) /* kein EXTENSIBLE: Standardbelegung */
        mask = ch >= 8 ? 0x63Fu : ch >= 6 ? 0x3Fu : ch >= 4 ? 0x33u : 0x3u;
    for (b = 1; b && n < WA_MAXCH; b <<= 1)
        if (mask & b)
            bits[n++] = b;
    back = (mask & 0x30u) == 0x30u;
    side = (mask & 0x600u) == 0x600u;
    fc = (mask & 0x4u) != 0;
    for (c = 0; c < (int)ch && c < n; c++) {
        float *m = g_wa_map[c];
        switch (bits[c]) {
        case 0x1u:
        case 0x2u: {
            int s = bits[c] == 0x2u;
            m[s] = 1.0f;
            if (!fc)
                m[2] = 0.7071f;
            if (!back && !side)
                m[4 + s] = 0.7071f;
            break;
        }
        case 0x4u:
            m[2] = 1.0f;
            break;
        case 0x8u:
            m[3] = 1.0f;
            break;
        case 0x10u:
        case 0x20u:
            m[bits[c] == 0x10u ? 4 : 5] = side ? 0.7071f : 1.0f;
            break;
        case 0x200u:
        case 0x400u:
            m[bits[c] == 0x200u ? 4 : 5] = back ? 0.7071f : 1.0f;
            break;
        default:
            break;
        }
    }
}

static void wa_put_frame6(BYTE **pp, const float *f6, WORD ch, WORD bits, int isfloat)
{
    BYTE *p = *pp;
    WORD c;
    for (c = 0; c < ch; c++) {
        float s = 0.0f;
        int k;
        if (c < WA_MAXCH)
            for (k = 0; k < 6; k++)
                s += g_wa_map[c][k] * f6[k];
        if (s > 1.0f)
            s = 1.0f;
        if (s < -1.0f)
            s = -1.0f;
        if (isfloat) {
            *(float *)p = s;
            p += 4;
        } else if (bits == 32) {
            *(int32_t *)p = (int32_t)(s * 2147483647.0f);
            p += 4;
        } else {
            *(int16_t *)p = (int16_t)(s * 32767.0f);
            p += 2;
        }
    }
    *pp = p;
}

/* Ein Ziel-Frame (Stereo float) ins Geraetepuffer-Format schreiben. */
static void wa_put_frame(BYTE **pp, float l, float r, WORD ch, WORD bits,
                         int isfloat)
{
    BYTE *p = *pp;
    WORD c;
    if (l > 1.0f)
        l = 1.0f;
    if (l < -1.0f)
        l = -1.0f;
    if (r > 1.0f)
        r = 1.0f;
    if (r < -1.0f)
        r = -1.0f;
    if (ch == 1) { /* Mono: Mitte */
        float m = (l + r) * 0.5f;
        if (isfloat) {
            *(float *)p = m;
            p += 4;
        } else if (bits == 32) {
            *(int32_t *)p = (int32_t)(m * 2147483647.0f);
            p += 4;
        } else {
            *(int16_t *)p = (int16_t)(m * 32767.0f);
            p += 2;
        }
    } else {
        for (c = 0; c < ch; c++) {
            float s = c == 0 ? l : (c == 1 ? r : 0.0f);
            if (isfloat) {
                *(float *)p = s;
                p += 4;
            } else if (bits == 32) {
                *(int32_t *)p = (int32_t)(s * 2147483647.0f);
                p += 4;
            } else {
                *(int16_t *)p = (int16_t)(s * 32767.0f);
                p += 2;
            }
        }
    }
    *pp = p;
}

static DWORD WINAPI au_wa_thread(LPVOID p)
{
    HRESULT hr;
    LARGE_INTEGER diag_freq;
    int coinited = 0;
    static au32 wano; /* Drossel fuer "kein Geraet" */
    static HANDLE wa_tm; /* W630: Wartezeitgeber dieses Threads */
    static float nul_buf[4096 * 2]; /* W630 TEST: Ziel der Null-Ausgabe (Stereo float) */
    (void)p;
    QueryPerformanceFrequency(&diag_freq);
    if (g_cfg.audio_low_latency)
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    __try {
        { /* A7B: Header-Fenster (COM validiert Image-Header) */
            int htok0 = au_hdr_to_loader();
            __try {
                hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
            } __finally {
                au_hdr_to_game(htok0);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        HLOG_W("audio: WASAPI CoInitialize-Fault, still weiter");
        hr = E_FAIL;
    }
    coinited = SUCCEEDED(hr);
    for (;;) {
        IMMDeviceEnumerator *de = NULL;
        IMMDevice *dev = NULL;
        IAudioClient *cli = NULL;
        IAudioRenderClient *rc = NULL;
        IAudioClock *clock = NULL;
        UINT64 clock_freq = 0, submitted = 0;
        int started = 0;
        au32 device_gap_polls = 0;
        double device_gap_max_ms = 0.0;
        LONGLONG empty_since = 0;
        double empty_max_ms = 0.0;
        WAVEFORMATEX *mix = NULL;
        UINT32 rate = 0, bufFrames = 0;
        WORD ch = 0, bits = 0;
        WORD vbits = 0, ftag = 0; /* W713: gueltige Bits (nur Log), Format-Kennung */
        int isfloat = 0;
        char name[128];
        double step = 1.0, frac = 0.0;
        int16_t cur[2] = { 0, 0 }, nxt[2] = { 0, 0 };
        int16_t curx[4] = { 0, 0, 0, 0 }, nxtx[4] = { 0, 0, 0, 0 }; /* W356 Surround */
        DWORD chmask = 0;
        int primed = 0;
        /* W630: Null-Ausgabe (TEST), Regelung, Aus-/Einblenden beim Ruecksetzen */
        const int nul = g_cfg.audio_null_out != 0;
        double nul_t0 = 0.0, lat_last = 0.0, lat_diag_next = 0.0, step_eff = 1.0;
        unsigned nul_under = 0;
        int lat_init = 0, fade_dir = 0;
        UINT32 fade_pos = 0, fade_len = 96;
        LONG pend_drop = 0;

        if (nul) { /* W630 TEST: simuliertes Geraet 48 kHz Stereo float, Uhr = QPC * (1 + audio_null_ppm) */
            rate = 48000;
            ch = 2;
            bits = 32;
            isfloat = 1;
            bufFrames = g_cfg.audio_low_latency ? rate / 50u : rate / 5u;
            strcpy_s(name, sizeof name, "null (test)");
            if (!g_cfg.audio_low_latency) {
                nul_t0 = au_qpc_us();
                started = 1;
            }
            InterlockedExchange(&g_wa_ch, 2);
            HLOG_I("audio: Null-Ausgabe (W630 TEST, ohne Ton): %u Hz, Puffer %u Frames, Uhr %+d ppm", rate, bufFrames,
                   g_cfg.audio_null_ppm);
            sb_ms_mark(SB_MS_AUDIO, SB_MSS_SKIP, 2); /* W713: Testausgabe ohne Geraet */
        } else
        { /* A7B: Header-Fenster fuers Setup (COM validiert Image-Header) */
            int htok = au_hdr_to_loader();
            __try {
                __try {
        hr = CoCreateInstance(&kCLSID_MMDE, NULL, CLSCTX_ALL,
                              &kIID_MMDE, (void **)&de);
        if (FAILED(hr) || !de) {
            if (hlog_throttle(&wano))
                HLOG_W("audio: WASAPI ohne COM-Enumerator (hr=0x%lX), still weiter",
                       hr);
            sb_ms_mark(SB_MS_AUDIO, SB_MSS_WARN, (unsigned)hr); /* W713: still weiter */
            Sleep(5000);
            continue;
        }
        hr = de->lpVtbl->GetDefaultAudioEndpoint(de, eRender, eConsole, &dev);
        de->lpVtbl->Release(de);
        if (FAILED(hr) || !dev) {
            if (hlog_throttle(&wano))
                HLOG_W("audio: WASAPI kein Ausgabegeraet (hr=0x%lX), still weiter",
                       hr);
            sb_ms_mark(SB_MS_AUDIO, SB_MSS_WARN, (unsigned)hr); /* W713: still weiter */
            Sleep(2000);
            continue;
        }
        wa_device_name(dev, name, sizeof name);
        hr = dev->lpVtbl->Activate(dev, &kIID_AudioCli, CLSCTX_ALL, NULL,
                                   (void **)&cli);
        dev->lpVtbl->Release(dev);
        if (FAILED(hr) || !cli) {
            HLOG_W("audio: WASAPI Activate fehlgeschlagen (hr=0x%lX)", hr);
            sb_ms_mark(SB_MS_AUDIO, SB_MSS_WARN, (unsigned)hr); /* W713 */
            Sleep(2000);
            continue;
        }
        hr = cli->lpVtbl->GetMixFormat(cli, &mix);
        if (FAILED(hr) || !mix) {
            HLOG_W("audio: WASAPI GetMixFormat fehlgeschlagen (hr=0x%lX)", hr);
            cli->lpVtbl->Release(cli);
            Sleep(2000);
            continue;
        }
        rate = mix->nSamplesPerSec;
        ch = mix->nChannels;
        bits = mix->wBitsPerSample;
        vbits = bits;
        ftag = mix->wFormatTag;
        if (mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT)
            isfloat = 1;
        else if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
            WAVEFORMATEXTENSIBLE *x = (WAVEFORMATEXTENSIBLE *)mix;
            if (IsEqualGUID(&x->SubFormat, &kSubFloat))
                isfloat = 1;
            /* W713 PROTON-DIAG: geschrieben wird im Container (wBitsPerSample); gueltige Bits nur fuers Log. Vorher
             * ersetzten sie bits - ein Mix-Format "24 gueltig in 32" (z. B. winealsa) galt als nicht unterstuetzt und
             * das Spiel blieb still. Int32 voll ausgesteuert ist dort korrekt (linksbuendig, untere Bits ignoriert);
             * Windows' gemeinsames Mix-Format (float32, 32 gueltig) ist unveraendert. */
            vbits = x->Samples.wValidBitsPerSample ? x->Samples.wValidBitsPerSample : bits;
            chmask = x->dwChannelMask; /* W356 */
        }
        if (rate < 8000 || rate > 192000 || ch < 1 || ch > 8 ||
            !(bits == 16 || bits == 32) || vbits > bits ||
            (mix->wFormatTag != WAVE_FORMAT_PCM &&
             mix->wFormatTag != WAVE_FORMAT_IEEE_FLOAT &&
             mix->wFormatTag != WAVE_FORMAT_EXTENSIBLE)) {
            HLOG_W("audio: WASAPI Mix-Format %u Hz/%u Kanaele/%u Bit (tag 0x%X) nicht unterstuetzt, still weiter",
                   rate, ch, bits, mix->wFormatTag);
            CoTaskMemFree(mix);
            cli->lpVtbl->Release(cli);
            Sleep(5000);
            continue;
        }
        hr = cli->lpVtbl->Initialize(cli, AUDCLNT_SHAREMODE_SHARED, 0,
                                     g_cfg.audio_low_latency ? 0 : 2000000, 0, mix, NULL);
        if (FAILED(hr)) {
            HLOG_W("audio: WASAPI Initialize fehlgeschlagen (hr=0x%lX)", hr);
            CoTaskMemFree(mix);
            cli->lpVtbl->Release(cli);
            Sleep(2000);
            continue;
        }
        CoTaskMemFree(mix);
        if (FAILED(cli->lpVtbl->GetBufferSize(cli, &bufFrames)) || !bufFrames) {
            HLOG_W("audio: WASAPI GetBufferSize fehlgeschlagen");
            cli->lpVtbl->Release(cli);
            Sleep(2000);
            continue;
        }
        if (g_cfg.audio_sync_diag)
            HLOG_I("AVSYNC setup: capacity_ms=%.3f rate=%u low_latency=%d",
                   1000.0 * bufFrames / rate, rate, g_cfg.audio_low_latency);
        { /* W713 PROTON-DIAG: Ton-Weg im Detail (einmal je Geraet; unter Wine = winepulse/winealsa hinter WASAPI) -
           * Betriebsart, Format, Puffer, Geraeteperiode, Stream-Latenz. Nur Zahlen. */
            REFERENCE_TIME pdef = 0, pmin = 0, slat = 0;
            if (FAILED(cli->lpVtbl->GetDevicePeriod(cli, &pdef, &pmin))) pdef = pmin = 0;
            if (FAILED(cli->lpVtbl->GetStreamLatency(cli, &slat))) slat = 0;
            HLOG_I("AUDIO-PATH: backend=wasapi mode=shared feed=polling format=%s tag=0x%X %u Hz %u ch mask=0x%lX "
                   "bits=%u/%u buffer=%u frames (%.1f ms, requested %s) period_default=%.2f ms period_min=%.2f ms "
                   "stream_latency=%.2f ms low_latency=%d lat_ctl=%d",
                   isfloat ? "float" : "pcm", ftag, rate, ch, (unsigned long)chmask, vbits, bits, bufFrames,
                   1000.0 * bufFrames / rate, g_cfg.audio_low_latency ? "0 = device minimum" : "200 ms",
                   pdef / 10000.0, pmin / 10000.0, slat / 10000.0, g_cfg.audio_low_latency, g_cfg.audio_lat_ctl);
        }
        hr = cli->lpVtbl->GetService(cli, &kIID_RenderCli,
                                     (void **)&rc);
        if (FAILED(hr) || !rc) {
            HLOG_W("audio: WASAPI RenderClient fehlgeschlagen (hr=0x%lX)", hr);
            cli->lpVtbl->Release(cli);
            Sleep(2000);
            continue;
        }
        if (!g_cfg.audio_low_latency) {
            Sleep(200); /* Legacy startup and queue depth for A/B. */
            if (FAILED(cli->lpVtbl->Start(cli))) {
                HLOG_W("audio: WASAPI Start fehlgeschlagen");
                rc->lpVtbl->Release(rc);
                cli->lpVtbl->Release(cli);
                Sleep(2000);
                continue;
            }
            started = 1;
        }
        HLOG_I("audio: WASAPI läuft (Gerät %s, %u Hz/%u Kanäle/%u Bit%s)",
               name, rate, ch, bits, isfloat ? " float" : "");
        sb_ms_mark(SB_MS_AUDIO, SB_MSS_OK, 0); /* W713 */
        wa_build_map(chmask, ch); /* W356 Surround */
        InterlockedExchange(&g_wa_mask, (LONG)chmask);
        InterlockedExchange(&g_wa_ch, (LONG)ch);
        if (ch >= 4)
            HLOG_I("audio: Raumklang (W356): %u Kanäle, Maske 0x%lX, audio_surround=%d audio_hrtf=%d -> %s", ch,
                   (unsigned long)chmask, g_cfg.audio_surround, g_cfg.audio_hrtf,
                   g_cfg.audio_hrtf ? "Kopfhörer (Stereo)" : g_cfg.audio_surround ? "Surround" : "Stereo");
                } __finally {
                    au_hdr_to_game(htok);
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                HLOG_W("audio: WASAPI Setup-Fault, still weiter (Retry)");
                if (de)
                    de->lpVtbl->Release(de);
                if (dev)
                    dev->lpVtbl->Release(dev);
                if (cli)
                    cli->lpVtbl->Release(cli);
                if (rc)
                    rc->lpVtbl->Release(rc);
                if (mix)
                    CoTaskMemFree(mix);
                Sleep(2000);
                continue;
            }
        }
        step = (double)MIXRATE / (double)rate;
        if (!nul && (g_cfg.audio_sync_diag || g_cfg.audio_bink_delay) && SUCCEEDED(cli->lpVtbl->GetService(
                cli, &kIID_AudioClock, (void **)&clock)))
            clock->lpVtbl->GetFrequency(clock, &clock_freq);
        InterlockedExchange(&g_wa_ready, 1);
        /* Render-Schleife bis Geraet weg */
        for (;;) {
            UINT32 pad = 0, avail, f;
            BYTE *dst = NULL;
            if (nul) { /* W630 TEST: Fuellstand des simulierten Geraets aus seiner Uhr */
                hr = S_OK;
                pad = 0;
                if (started) {
                    double spd = (double)rate * (1.0 + g_cfg.audio_null_ppm * 1e-6);
                    double played = (au_qpc_us() - nul_t0) * 1e-6 * spd;
                    if (played > (double)submitted) { /* leer gelaufen: Geraeteuhr wartet auf Daten */
                        nul_t0 += (played - (double)submitted) / spd * 1e6;
                        played = (double)submitted;
                        nul_under++;
                    }
                    pad = (UINT32)(submitted - (UINT64)played);
                }
            } else
            hr = cli->lpVtbl->GetCurrentPadding(cli, &pad);
            if (hr == AUDCLNT_E_DEVICE_INVALIDATED)
                break;
            if (FAILED(hr)) {
                Sleep(10);
                continue;
            }
            avail = (pad < bufFrames) ? bufFrames - pad : 0;
            if (started && !pad && g_cfg.audio_sync_diag) {
                LARGE_INTEGER tick;
                double empty_ms;
                QueryPerformanceCounter(&tick);
                if (!empty_since) empty_since = tick.QuadPart;
                empty_ms = 1000.0 * (tick.QuadPart - empty_since) / diag_freq.QuadPart;
                if (empty_ms > empty_max_ms) empty_max_ms = empty_ms;
            } else empty_since = 0;
            if (g_cfg.audio_sync_diag || g_cfg.audio_bink_delay) {
                static ULONGLONG next_diag;
                ULONGLONG tick = GetTickCount64();
                UINT64 pos = 0, qpc = 0;
                double pending = 0.0;
                int valid_clock = clock && clock_freq &&
                    SUCCEEDED(clock->lpVtbl->GetPosition(clock, &pos, &qpc));
                if (valid_clock) {
                    LARGE_INTEGER now, freq;
                    double elapsed;
                    QueryPerformanceCounter(&now);
                    QueryPerformanceFrequency(&freq);
                    elapsed = (double)now.QuadPart / freq.QuadPart - (double)qpc / 10000000.0;
                    pending = (double)submitted / rate - (double)pos / clock_freq - elapsed;
                    if (started) {
                        double delay = 1000.0 * (pending + (double)(ring_count() + 2) / MIXRATE);
                        if (delay < 0) delay = 0;
                        if (delay > 1000) delay = 1000;
                        InterlockedExchange(&g_output_latency_ms, (LONG)(delay + 0.5));
                    }
                    if (started && pending < -0.001) {
                        device_gap_polls++;
                        if (-pending * 1000.0 > device_gap_max_ms)
                            device_gap_max_ms = -pending * 1000.0;
                    }
                }
                if (g_cfg.audio_sync_diag && tick >= next_diag) {
                    REFERENCE_TIME latency = 0;
                    if (cli)
                        cli->lpVtbl->GetStreamLatency(cli, &latency);
                    HLOG_I("AVSYNC device: pad_ms=%.3f ring_ms=%.3f stream_ms=%.3f under=%u",
                           1000.0 * pad / rate, 1000.0 * ring_count() / MIXRATE,
                           (double)latency / 10000.0, g_stat_wa_under);
                    if (valid_clock) {
                            double heard = (double)ring_consumed() - 2.0 + frac - pending * MIXRATE;
                            unsigned frame = sb_pause_movie_presented_frame();
                            HLOG_I("AVSYNC clock: queued_ms=%.3f submitted=%llu position=%llu frequency=%llu",
                                   1000.0 * ((double)submitted / rate - (double)pos / clock_freq +
                                   (double)(ring_count() + 2) / MIXRATE), submitted, pos, clock_freq);
                            if (frame && !g_sb_paused)
                                HLOG_I("AVSYNC heard: out=%.3f movie=%u under=%u gaps=%u max_gap_ms=%.3f empty_max_ms=%.3f",
                                       heard, frame, g_stat_wa_under, device_gap_polls, device_gap_max_ms, empty_max_ms);
                    }
                    next_diag = tick + 1000;
                }
            }
            step_eff = step;
            { /* W630: Gesamt-Fuellstand (Ring + Geraetepuffer, Mischer-Frames) messen und regeln */
                double now_us = au_qpc_us();
                LONG rn = ring_count();
                double q = (double)rn + (double)pad * MIXRATE / rate;
                if (!lat_init) {
                    UINT32 dev_t = g_cfg.audio_low_latency ? rate * 30u / 1000u : bufFrames;
                    if (dev_t > bufFrames)
                        dev_t = bufFrames;
                    au_lat_init(&g_lat,
                                (double)dev_t * MIXRATE / rate + (g_cfg.audio_low_latency ? MIXRATE / 200.0 : (double)MIXCHUNK),
                                MIXRATE * (g_cfg.audio_low_latency ? 0.040 : 0.060), MIXRATE);
                    InterlockedExchange(&g_lat_tgt_us, (LONG)(g_lat.target * 1e6 / MIXRATE));
                    InterlockedExchange(&g_lat_on, 1);
                    lat_init = 1;
                    lat_last = now_us;
                    fade_len = rate / 500u; /* 2 ms */
                    HLOG_I("AUDIO-LAT (W630): audio_lat_ctl=%d Ziel %.1f ms (Geraet %.1f ms), Ruecksetzen ab +%.0f ms",
                           g_cfg.audio_lat_ctl, g_lat.target * 1000.0 / MIXRATE, 1000.0 * dev_t / rate,
                           g_lat.band * 1000.0 / MIXRATE);
                }
                if (g_cfg.audio_lat_ctl && started) {
                    UINT32 drop = au_lat_step(&g_lat, q, (double)rn, (now_us - lat_last) * 1e-6);
                    if (drop && !fade_dir) {
                        pend_drop = (LONG)drop;
                        fade_dir = -1;
                        fade_pos = 0;
                        if (g_lat.trims <= 50u || g_lat.trims % 100u == 0u)
                            HLOG_I("AUDIO-LAT (W630): Ruecksetzen %u: %.1f ms ueberzaehlig verworfen (Fuellstand %.1f ms, "
                                   "Ziel %.1f ms, Mischer-Rueckstand %.1f ms)",
                                   g_lat.trims, drop * 1000.0 / MIXRATE, q * 1000.0 / MIXRATE,
                                   g_lat.target * 1000.0 / MIXRATE, InterlockedCompareExchange(&g_mix_lag_us, 0, 0) / 1000.0);
                    }
                    step_eff = step * g_lat.ratio;
                } else if (q > g_lat.max_q)
                    g_lat.max_q = q;
                lat_last = now_us;
                InterlockedExchange(&g_lat_q_us, (LONG)(q * 1e6 / MIXRATE));
                InterlockedExchange(&g_lat_ring_us, (LONG)(rn * 1e6 / MIXRATE));
                InterlockedExchange(&g_lat_ppm, (LONG)au_lat_ppm(&g_lat));
                InterlockedExchange(&g_lat_trims, (LONG)g_lat.trims);
                if (nul && started)
                    InterlockedExchange(&g_output_latency_ms, (LONG)(q * 1000.0 / MIXRATE + 0.5));
                if (g_cfg.audio_lat_diag && now_us >= lat_diag_next) {
                    LONG lag = InterlockedExchange(&g_mix_lag_max_us, 0);
                    HLOG_I("AUDIOLAT t=%.1f q_ms=%.2f ring_ms=%.2f pad_ms=%.2f lag_ms=%.2f total_ms=%.2f ppm=%.0f trims=%u "
                           "drop_ms=%ld resync=%ld under=%u dev_under=%u bg=%ld",
                           now_us * 1e-6, q * 1000.0 / MIXRATE, rn * 1000.0 / MIXRATE, 1000.0 * pad / rate, lag / 1000.0,
                           q * 1000.0 / MIXRATE + lag / 1000.0, au_lat_ppm(&g_lat), g_lat.trims,
                           InterlockedCompareExchange(&g_lat_drop_ms, 0, 0), InterlockedCompareExchange(&g_mix_resyncs, 0, 0),
                           g_stat_wa_under, nul_under, InterlockedCompareExchange(&g_bgsim_bg, 0, 0));
                    lat_diag_next = now_us + 1e6;
                }
            }
            if (g_cfg.audio_low_latency) {
                UINT32 target = rate * 30u / 1000u;
                LONG source = ring_count() - 2;
                UINT32 ready = source <= 0 ? 0
                    : g_cfg.audio_lat_ctl ? (UINT32)((double)source / step_eff)
                                          : (UINT32)((uint64_t)source * rate / MIXRATE);
                UINT32 room = pad < target ? target - pad : 0;
                if (avail > room) avail = room;
                if (avail > ready) avail = ready;
                if (!started) {
                    UINT32 prime = bufFrames;
                    if (prime > target) prime = target;
                    if (ready < prime) avail = 0;
                }
            }
            if (!avail) {
                au_wait_us(&wa_tm, g_cfg.audio_low_latency ? 1000.0 : 8000.0, g_cfg.audio_lat_ctl);
                continue;
            }
            if (avail > 4096)
                avail = 4096;
            if (nul) {
                dst = (BYTE *)nul_buf;
                hr = S_OK;
            } else
            hr = rc->lpVtbl->GetBuffer(rc, avail, &dst);
            if (hr == AUDCLNT_E_DEVICE_INVALIDATED)
                break;
            if (FAILED(hr) || !dst) {
                Sleep(10);
                continue;
            }
            {
            /* W356: Surround-Geraet (>= 4 Kanaele, audio_surround, nicht Kopfhoerer) -> alle 6 Ring-Kanaele */
            int surr = ch >= 4 && g_cfg.audio_surround && !g_cfg.audio_hrtf;
            if (!primed) { /* erste zwei Quell-Samples */
                if (ring_read_x(cur, curx, 1) < 1) {
                    cur[0] = cur[1] = 0;
                    memset(curx, 0, sizeof curx);
                }
                if (ring_read_x(nxt, nxtx, 1) < 1) {
                    nxt[0] = cur[0];
                    nxt[1] = cur[1];
                    memcpy(nxtx, curx, sizeof nxtx);
                }
                primed = 1;
            }
            for (f = 0; f < avail; f++) {
                float fl = (cur[0] + (nxt[0] - cur[0]) * (float)frac) / 32768.0f;
                float fr = (cur[1] + (nxt[1] - cur[1]) * (float)frac) / 32768.0f;
                /* Diagnostic 2 exercises the actual device queue silently;
                 * capture and all sample/cursor accounting stay unchanged. */
                float fg = 1.0f;
                if (g_cfg.audio_sync_diag == 2) fl = fr = 0.0f;
                if (fade_dir) { /* W630: Ruecksetzen - 2 ms aus, Ueberzaehliges verwerfen, 2 ms ein */
                    fg = fade_dir < 0 ? 1.0f - (float)fade_pos / (float)fade_len : (float)fade_pos / (float)fade_len;
                    if (++fade_pos >= fade_len) {
                        fade_pos = 0;
                        if (fade_dir < 0) {
                            LONG d = ring_drop(pend_drop, 64);
                            static LONG drop_frames;
                            drop_frames += d;
                            InterlockedExchange(&g_lat_drop_ms, (LONG)((int64_t)drop_frames * 1000 / MIXRATE));
                            pend_drop = 0;
                            fade_dir = 1;
                        } else
                            fade_dir = 0;
                    }
                    fl *= fg;
                    fr *= fg;
                }
                if (surr) {
                    float f6[6];
                    int c;
                    f6[0] = fl;
                    f6[1] = fr;
                    for (c = 0; c < 4; c++)
                        f6[2 + c] = g_cfg.audio_sync_diag == 2 ? 0.0f
                                                                : fg * (curx[c] + (nxtx[c] - curx[c]) * (float)frac) / 32768.0f;
                    wa_put_frame6(&dst, f6, ch, bits, isfloat);
                } else
                wa_put_frame(&dst, fl, fr, ch, bits, isfloat);
                frac += step_eff;
                while (frac >= 1.0) {
                    int16_t s[2], sx[4];
                    frac -= 1.0;
                    cur[0] = nxt[0];
                    cur[1] = nxt[1];
                    memcpy(curx, nxtx, sizeof curx);
                    if (ring_read_x(s, sx, 1) < 1) {
                        g_stat_wa_under++;
                        s[0] = s[1] = 0;
                        memset(sx, 0, sizeof sx);
                    }
                    nxt[0] = s[0];
                    nxt[1] = s[1];
                    memcpy(nxtx, sx, sizeof nxtx);
                }
            }
            }
            hr = nul ? S_OK : rc->lpVtbl->ReleaseBuffer(rc, avail, 0);
            if (SUCCEEDED(hr)) submitted += avail;
            if (hr == AUDCLNT_E_DEVICE_INVALIDATED)
                break;
            if (!started && SUCCEEDED(hr)) {
                /* Start only after the first real chunk has been submitted.
                 * No initial device-clock gap and no discarded source audio. */
                if (nul)
                    nul_t0 = au_qpc_us();
                else if (FAILED(cli->lpVtbl->Start(cli))) break;
                started = 1;
            }
            au_wait_us(&wa_tm, g_cfg.audio_low_latency ? 1000.0 : 5000.0, g_cfg.audio_lat_ctl);
        }
        InterlockedExchange(&g_wa_ready, 0);
        InterlockedExchange(&g_wa_ch, 0); /* W356 */
        InterlockedExchange(&g_output_latency_ms, 0);
        InterlockedExchange(&g_lat_on, 0); /* W630: neues Geraet -> neues Ziel */
        if (nul) { /* W630 TEST: Null-Ausgabe endet nie regulaer */
            Sleep(2000);
            continue;
        }
        cli->lpVtbl->Stop(cli);
        if (clock) clock->lpVtbl->Release(clock);
        rc->lpVtbl->Release(rc);
        cli->lpVtbl->Release(cli);
        HLOG_W("audio: WASAPI Geraet weg (Reconnect in 2 s)");
        Sleep(2000);
    }
    if (coinited)
        CoUninitialize();
    return 0;
}

static void au_ensure_wasapi(void)
{
    static au32 wfail;
    unsigned long tid = 0;
    if (g_wa_thread)
        return;
    /* Wie Mixer-Thread: krnl_CreateThread (rohes CreateThread scheitert an
     * ueberschriebenen PE-Headern mit Fehler 193). */
    g_wa_thread = (HANDLE)krnl_CreateThread(au_wa_thread, NULL, 0, &tid);
    if (g_wa_thread)
        HLOG_I("audio: WASAPI-Thread startet (T%04x)", tid);
    else if (hlog_throttle(&wfail))
        HLOG_W("audio: WASAPI-Thread nicht erstellbar (GLE=%lu), still weiter",
               GetLastError());
}

/* W630: Fensterwechsel (WM_ACTIVATEAPP, render_winmode.c) - nur Diagnose, die Regelung braucht keinen Sonderfall. */
void audio_focus_event(int active)
{
    LONG n = InterlockedIncrement(active ? &g_au_focus_n1 : &g_au_focus_n0);
    if (!au_live_ring())
        return;
    if (n <= 20 || n % 50 == 0)
        HLOG_I("AUDIO-LAT (W630): Fenster %s (%ld.), Fuellstand %.1f ms (Ziel %.1f ms), Mischer-Rueckstand %.1f ms, "
               "Ruecksetzen bisher %ld",
               active ? "aktiv" : "inaktiv", n, InterlockedCompareExchange(&g_lat_q_us, 0, 0) / 1000.0,
               InterlockedCompareExchange(&g_lat_tgt_us, 0, 0) / 1000.0,
               InterlockedCompareExchange(&g_mix_lag_us, 0, 0) / 1000.0, InterlockedCompareExchange(&g_lat_trims, 0, 0));
}

/* W630: F11 info.txt "audio:" und Log-Zeile (nur Zahlen/Zustaende). */
int audio_lat_diag_line(char *o, int cap)
{
    const char *out = g_cfg.audio_live == 2 ? "winmm"
        : au_live_ring() ? (g_cfg.audio_null_out && g_cfg.audio_live != 1 ? "null (test)"
                            : InterlockedCompareExchange(&g_wa_ch, 0, 0) > 0 ? "wasapi" : "wasapi (no device)")
                         : "off";
    if (!o || cap < 2)
        return 0;
    if (!au_live_ring() || !InterlockedCompareExchange(&g_lat_on, 0, 0)) {
        _snprintf_s(o, (size_t)cap, _TRUNCATE, "output=%s (no live queue) latency_control=%s", out,
                    g_cfg.audio_lat_ctl ? "on" : "off");
        return 1;
    }
    _snprintf_s(o, (size_t)cap, _TRUNCATE,
                "output=%s latency_ms=%lu queue_ms=%.1f target_ms=%.1f max_queue_ms=%.1f ring_ms=%.1f drift_ppm=%+ld "
                "resets=%ld dropped_ms=%ld mixer_lag_ms=%.1f mixer_resyncs=%ld skipped_ms=%ld underruns=%lu "
                "focus_changes=%ld/%ld latency_control=%s",
                out, (unsigned long)audio_output_latency_ms(), InterlockedCompareExchange(&g_lat_q_us, 0, 0) / 1000.0,
                InterlockedCompareExchange(&g_lat_tgt_us, 0, 0) / 1000.0, g_lat.max_q * 1000.0 / MIXRATE,
                InterlockedCompareExchange(&g_lat_ring_us, 0, 0) / 1000.0, InterlockedCompareExchange(&g_lat_ppm, 0, 0),
                InterlockedCompareExchange(&g_lat_trims, 0, 0), InterlockedCompareExchange(&g_lat_drop_ms, 0, 0),
                InterlockedCompareExchange(&g_mix_lag_us, 0, 0) / 1000.0, InterlockedCompareExchange(&g_mix_resyncs, 0, 0),
                InterlockedCompareExchange(&g_mix_skip_ms, 0, 0), (unsigned long)g_stat_wa_under,
                InterlockedCompareExchange(&g_au_focus_n0, 0, 0), InterlockedCompareExchange(&g_au_focus_n1, 0, 0),
                g_cfg.audio_lat_ctl ? "on" : "off");
    return 1;
}

static void audio_lat_log(void)
{
    char ln[512];
    if (au_live_ring() && audio_lat_diag_line(ln, (int)sizeof ln))
        HLOG_I("AUDIO-LAT (W630): %s", ln);
}

/* ---------- Mixer ---------- */
static float g_mixbuf[MIXCHUNK * 2];
/* W356 AUDIO-2: Raumklang-Modus je Mischdurchgang (audio_hrtf / audio_surround) */
enum { AUSP_MODE_STEREO = 0, AUSP_MODE_HRTF = 1, AUSP_MODE_SURR = 2 };
static int g_spatial;
static float g_hrbuf[MIXCHUNK]; /* Mono-Eingang je HRTF-Stimme */
static float g_mixx_buf[MIXCHUNK * 4]; /* Surround: C, LFE, BL, BR (FL/FR in g_mixbuf) */
static float *g_mixx; /* = g_mixx_buf bei Surround-Ausgabe, sonst NULL */
static LONGLONG g_sp_q; /* QPC-Summe HRTF-Bloecke */
static uint64_t g_sp_hrtf_frames, g_sp_surr_frames;
static float g_rearbuf[MIXCHUNK * 2]; /* Surround: Nachhall hinten (BL/BR) */
static int16_t g_out6[MIXCHUNK * 6]; /* Surround: Geraete-Frames FL FR C LFE BL BR */

int audio_out_channels(void)
{
    return (int)InterlockedCompareExchange(&g_wa_ch, 0, 0);
}

const char *audio_spatial_mode(void)
{
    return g_spatial == AUSP_MODE_HRTF ? "kopfhoerer" : g_spatial == AUSP_MODE_SURR ? "surround" : "stereo";
}

void ausp_log_stats(void)
{
    LARGE_INTEGER f;
    double blocks = (double)g_mixed_total / (MIXRATE / 100.0);
    QueryPerformanceFrequency(&f);
    HLOG_I("AUDIO raumklang (W356): modus=%s audio_hrtf=%d audio_surround=%d geraet_kanaele=%d hrtf_frames=%llu "
           "hrtf_kosten=%.4f ms/10ms surround_frames=%llu",
           audio_spatial_mode(), g_cfg.audio_hrtf, g_cfg.audio_surround, audio_out_channels(),
           (unsigned long long)g_sp_hrtf_frames,
           blocks > 0.0 ? (double)g_sp_q * 1000.0 / (double)f.QuadPart / blocks : 0.0,
           (unsigned long long)g_sp_surr_frames);
}

/* W356: 5.1-Quellen ungefaltet speichern, wenn Surround-Ausgabe moeglich ist. */
int au_keep51(void)
{
    return g_cfg.audio_surround == 2 || (g_cfg.audio_surround == 1 && g_cfg.audio_live == 1);
}

/* W356 TEST (audio_surround=2 + audio_capture): 6-Kanal-Mitschnitt <out>/audio51.wav (FL FR C LFE BL BR). */
static FILE *g_wav6;
static au32 g_wav6_bytes;
static void au_wav6_header(void)
{
    uint8_t h[44];
    au32 riff = 36 + g_wav6_bytes, r = MIXRATE, b = MIXRATE * 12;
    memcpy(h, "RIFF", 4);
    memcpy(h + 4, &riff, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    h[16] = 16; h[17] = h[18] = h[19] = 0;
    h[20] = 1; h[21] = 0; /* PCM */
    h[22] = 6; h[23] = 0; /* 6 Kanaele */
    memcpy(h + 24, &r, 4);
    memcpy(h + 28, &b, 4);
    h[32] = 12; h[33] = 0; /* blockalign */
    h[34] = 16; h[35] = 0;
    memcpy(h + 36, "data", 4);
    memcpy(h + 40, &g_wav6_bytes, 4);
    fseek(g_wav6, 0, SEEK_SET);
    fwrite(h, 1, 44, g_wav6);
    fseek(g_wav6, 0, SEEK_END);
    fflush(g_wav6);
}

static void au_wav6_write(const int16_t *s, au32 n)
{
    if (!g_wav6) {
        static int failed;
        char p[600];
        if (failed)
            return;
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/audio51.wav", hcfg_out_dir());
        if (fopen_s(&g_wav6, p, "wb") != 0 || !g_wav6) {
            g_wav6 = NULL;
            failed = 1;
            return;
        }
        g_wav6_bytes = 0;
        au_wav6_header();
        HLOG_I("AUDIO capture51 (W356 TEST): %s (44100/16/6 Kanaele)", p);
    }
    fwrite(s, 1, n * 12u, g_wav6);
    g_wav6_bytes += n * 12u;
    au_wav6_header();
}
static uint64_t g_stat_lim, g_stat_hclip, g_stat_out; /* W348: Begrenzer-Frames, hart begrenzte Samples, Samples */
static double g_stat_lim_db, g_stat_lim_max; /* W348: Summe/Maximum Pegelabsenkung (dB) des Begrenzers */
static int16_t g_outbuf[MIXCHUNK * 2];

/* W34: faellige In-Flight-Pakete vollziehen. Muss unter au_lock laufen;
 * wartefrei (nur Speicher-Schreibungen + SetEvent, keine Sperren). all=1:
 * alle (Flush/Release), sonst nur faellige (Kopf zuerst, geordnet). */
void au_complete_due(audio_voice_t *v, int all, au32 st)
{
    while (v->ninflight > 0) {
        audio_inflight_t *r = &v->inflight[0];
        au32 i;
        if (!all && v->pc_done < r->frames_end)
            break;
        au_probe_write(r->pdwCompleted, &r->done_size, 4);
        au_probe_write(r->pdwStatus, &st, 4);
        if (r->hev)
            SetEvent(r->hev);
        for (i = 1; i < v->ninflight; i++)
            v->inflight[i - 1] = v->inflight[i];
        v->ninflight--;
    }
}

/* W568 LOC-SHEEPDOG-BUZZ (#145, nur LoC): Abspielkopf eines Puffers in double statt float. Die Daten
 * liegen bereits in 44,1 kHz vor (Sheepdog-Motor E07: 147168 Frames); ab 2^17 Frames hat float nur 1/64 Frame
 * Aufloesung, der Schritt (Tonhoehe) wird je Zweierpotenz-Bereich anders gerundet: Leerlauf 0,588 -> 0,594 (+20 Cent)
 * im letzten Schleifenteil, alle 4,8 s ein Tonhoehensprung; RPC-Tonhoehe nur in 1/64-Stufen (bis 46 Cent). Gleiche
 * Logik wie der float-Zweig in au_render_voice (Schleife, Einmal-Ton, Ende). 1 = Frame geliefert, 0 = Ende (Stopp). */
static int au_fetch_data_d(audio_voice_t *v, float g, float *l, float *r, float *xs, int *hx)
{
    double step = g_cfg.audio_freq ? v->freq_step : 1.0f;
    double fpos = (double)v->playhead + v->play_frac;
    au32 lo_end = v->loop_len ? v->loop_start + v->loop_len : v->datalen;
    au32 smp0, smp1;
    float smpfr;
    if (v->step_mul != 1.0f && v->step_mul > 0.0f)
        step *= v->step_mul;
    if (!v->looping)
        lo_end = v->datalen;
    if (lo_end > v->datalen)
        lo_end = v->datalen;
    if (step <= 0.0)
        step = 1.0;
    if ((au32)fpos >= lo_end) {
        if (v->looping && v->datalen) {
            fpos = (double)(v->loop_len ? v->loop_start % v->datalen : 0);
        } else {
            v->playing = 0;
            v->playhead = v->datalen;
            v->play_frac = 0.0f;
            if (v->kind == 1) {
                g_stat_end++;
                au_sfx_trace(v, "ENDE", 0, 0, 0, 0);
            }
            return 0;
        }
    }
    smp0 = (au32)fpos;
    smpfr = (float)(fpos - (double)smp0);
    smp1 = (smp0 + 1 < v->datalen) ? smp0 + 1 : (v->looping ? (v->loop_len ? v->loop_start % v->datalen : 0) : smp0);
    if (smp0 >= v->datalen)
        return 2; /* wie float-Zweig: kein Frame, kein Stopp */
    *l = (v->data[smp0 * 2] + (v->data[smp1 * 2] - v->data[smp0 * 2]) * smpfr) * g;
    *r = (v->data[smp0 * 2 + 1] + (v->data[smp1 * 2 + 1] - v->data[smp0 * 2 + 1]) * smpfr) * g;
    if (v->datax) {
        int c;
        for (c = 0; c < 4; c++)
            xs[c] = (v->datax[smp0 * 4 + c] + (v->datax[smp1 * 4 + c] - v->datax[smp0 * 4 + c]) * smpfr) * g;
        *hx = 1;
    }
    fpos += step;
    if (v->loop_len && v->looping && (au32)fpos >= v->loop_start + v->loop_len)
        fpos = (double)v->loop_start + fmod(fpos - (double)v->loop_start, (double)v->loop_len);
    v->playhead = (au32)fpos;
    v->play_frac = (float)(fpos - (double)v->playhead);
    return 1;
}

/* Rendert eine Stimme in den Mix (additiv). Muss unter au_lock laufen. */
static void au_render_voice(audio_voice_t *v, au32 n, int bink_start_ready)
{
    au32 i;
    float g = v->gain;
    int use_pan = g_cfg.audio_pan; /* A7B: MixBin-Pan + Headroom */
    int use_freq = g_cfg.audio_freq; /* A7B: Frequenz-Schritt */
    int lvl = g_cfg.audio_level_diag; /* W102 DIAG(LVL) */
    float rl = 0, rr = 0; /* W102: Pegel vor Filter (DIAG) */
    int ru; /* ISSUE-10 */
    float *rvs = NULL, rvg = 0.0f, rva = 1.0f, g3 = 1.0f; /* W348 Hall-Send */
    float ea0 = 1.0f, ead = 0.0f; /* W348 EA-Rampe */
    int eon = 0;
    float dg = 1.0f, da = 1.0f, sg[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; /* W356 Direktpfad, Surround-Ecken */
    int hrtf = 0, quad = 0;
    int dpos = g_sba_loc; /* W568 (#145): Abspielkopf in double, nur LoC */
    au32 nr = 0; /* W356: gerenderte Frames (HRTF-Block) */
    /* W102 (audio_filter): DLS2-Tiefpass; Koeffizient fuer 2x MIXRATE */
    int flt = g_cfg.audio_filter && v->flt_mode == 1 && v->flt_n;
    float ff = 0.0f, fq = 1.0f;
    if (flt) {
        float s2 = v->flt_f * 0.5f; /* f = 2 sin(pi fc/fs) -> sin-Wert */
        double w = asin(s2 > 1.0f ? 1.0 : (double)s2); /* pi fc/MIXRATE */
        ff = (float)(2.0 * sin(w * 0.5));
        fq = v->flt_qd;
    }
    if (use_pan)
        g *= v->hr_gain;
    if (v->paused)
        return;
    au3d_update(v); /* W89: DS3D-Daempfung/Pan (audio_3d; sonst 1/1/1) */
    au3d_doppler(v); /* W348: v->dop (audio_doppler; sonst 1) */
    aufx_chunk(v, n); /* W348: Huellkurven (audio_eg) -> eg_ea0..eg_lv[1], step_mul */
    if (g_cfg.audio_reverb && (v->kind == 1 ? v->playing : v->active)) { /* W348 I3DL2-Send */
        rvg = aufx_voice_send(v);
        if (rvg > 0.0f)
            rvs = aufx_reverb_send();
        rva = v->rv_sendhf;
    }
    dg = aufx_voice_direct(v, &da); /* W356: Direktpfad lDirect + Obstruction/Occlusion (audio_occlusion; sonst 1/1) */
    if (rvs)
        g3 = v->g3d * dg; /* W348: Distanzdaempfung erst nach dem Send (Raumanteil ohne DS3D-Abfall) */
    else if (dg != 1.0f)
        g *= v->g3d * dg;
    else
        g *= v->g3d;
    /* W356 (audio_hrtf): positionierte 3D-Stimmen binaural statt Stereo-Balance (Kopfhoerer) */
    hrtf = g_cfg.audio_hrtf && g_cfg.audio_3d && v->is3d && v->mode3d != 2 && g_spatial == AUSP_MODE_HRTF;
    quad = !hrtf && g_spatial == AUSP_MODE_SURR && g_mixx;
    if (quad && g_cfg.audio_3d && v->is3d && v->mode3d != 2)
        ausp_quad_gains(v->dir3, sg);
    else if (quad)
        quad = 2; /* 2D: Mixbins direkt auf die Kanaele */
    if (g_cfg.audio_eg && (v->eg_ea0 != 1.0f || v->eg_lv[1] != 1.0f)) { /* W348 EA-Rampe */
        ea0 = v->eg_ea0;
        ead = (v->eg_lv[1] - v->eg_ea0) / (float)(n ? n : 1);
        eon = 1;
    }
    if (g_cfg.audio_pitch_diag == 2 && v->pd_lmin == v->pd_lmax)
        g = 0.0f; /* W343 DIAG(PITCH) Solo: nur Stimmen mit wechselndem Pitch (Motor) hoerbar, Ablauf unveraendert */
    { /* W303 AUDIO-VOLUME: Nutzerlautstaerke (Kategorie x Gesamt), laufend aus g_cfg (ESC wirkt
       * sofort). Alle Regler 100 = Original: keine Rechnung, keine Multiplikation (bitgleich). */
        int vm = g_au_user_mute ? 0 : g_cfg.volume_master, vmu = g_cfg.volume_music, vs = g_cfg.volume_sfx,
            vv = g_cfg.volume_voice; /* W633: ESC "Ton" aus = stumm wie Gesamt 0 (Standard 0: unveraendert) */
        if (!avol_all100(vm, vmu, vs, vv)) {
            /* Bink-Filmton = nur Gesamt; Streams mono = Sprache, sonst Musik (die 6-kanaligen
             * 3D-Streams 0x1071F8 landen damit auch bei Musik - bekannte Unschaerfe); Rest Effekte */
            int film = !g_sba_loc && v->create_ret != 0 && v->create_ret == SBA(0x2435FCu); /* LoC: Kategorie je Cue */
            float vf = avol_factor(avol_category(v->ucat, (int)v->kind, v->have_fmt ? (int)v->fmt.ch : 0, film),
                                   vm, vmu, vs, vv);
            if (vf != 1.0f)
                g *= vf;
        }
    }
    /* Puffer brauchen Play(); Streams laufen sobald aktiv (Xbox: Process
     * startet den Fluss implizit, Play gibt es fuer Streams nicht). */
    if (v->kind == 1 && !v->playing)
        return;
    if (v->kind == 2 && !v->active)
        return;
    if (!bink_start_ready && v->create_ret == SBA(0x2435FCu) && !v->played &&
        au_ring_first_start(v, g_cfg.audio_ring_underrun))
        return;
    /* ISSUE-10 (audio_ring.c): gefuetterte Bink-Ringstimme -> Unterlauf still, Einblenden danach */
    ru = g_cfg.audio_ring_underrun && v->ring_fed && v->create_ret == SBA(0x2435FCu);
    for (i = 0; i < n; i++) {
        float l = 0, r = 0;
        float xs[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; /* W356: C/LFE/BL/BR einer 5.1-Quelle */
        int have = 0, hx = 0;
        if (v->fifo_n) {
            l = v->fifo[v->fifo_rd * 2] * g;
            r = v->fifo[v->fifo_rd * 2 + 1] * g;
            if (v->fifox) {
                const float *x = v->fifox + (size_t)v->fifo_rd * 4;
                xs[0] = x[0] * g;
                xs[1] = x[1] * g;
                xs[2] = x[2] * g;
                xs[3] = x[3] * g;
                hx = 1;
            }
            v->fifo_rd = (v->fifo_rd + 1) % v->fifo_cap;
            v->fifo_n--;
            v->pc_done++; /* W34: Vollzugs-Uhr (nur FIFO-Konsum) */
            have = 1;
            if (ru && ((v->ring_hold | v->ring_ramp | (au32)v->ring_starved) || v->fifo_n < AU_RING_FADE)) {
                float k = au_ring_gain(v); /* ISSUE-10: Ein-/Ausblenden nach Unterlauf/Reset */
                l *= k;
                r *= k;
            }
        } else if (v->data && v->datalen && dpos) { /* W568: LoC-Abspielkopf in double */
            if (au_fetch_data_d(v, g, &l, &r, xs, &hx) != 1)
                break;
            have = 1;
            if (ru) {
                l = r = 0.0f;
                v->ring_starved = 1;
            }
        } else if (v->data && v->datalen) {
            /* A7B: fraktionaler Playhead, SetFrequency/SetPitch = Schritt */
            float step = use_freq ? v->freq_step : 1.0f;
            if (v->step_mul != 1.0f && v->step_mul > 0.0f)
                step *= v->step_mul; /* W348: Doppler x EF-Pitch */
            float fpos = (float)v->playhead + v->play_frac;
            au32 lo_end = v->loop_len ? v->loop_start + v->loop_len : v->datalen;
            if (!v->looping)
                lo_end = v->datalen; /* W89: Einmal-Ton bis Datenende */
            if (lo_end > v->datalen)
                lo_end = v->datalen; /* W89: sonst haengt er still in PLAYING */
            au32 smp0, smp1;
            float smpfr;
            if (step <= 0.0f)
                step = 1.0f;
            if ((au32)fpos >= lo_end) {
                if (v->looping && v->datalen) {
                    fpos = (float)(v->loop_len ? v->loop_start % v->datalen : 0);
                } else {
                    v->playing = 0; /* ehrlich STOPPED am Ende */
                    v->playhead = v->datalen;
                    v->play_frac = 0.0f;
                    if (v->kind == 1) { /* W89 */
                        g_stat_end++;
                        au_sfx_trace(v, "ENDE", 0, 0, 0, 0);
                    }
                    break;
                }
            }
            smp0 = (au32)fpos;
            smpfr = fpos - (float)smp0;
            smp1 = (smp0 + 1 < v->datalen) ? smp0 + 1 : (v->looping ? (v->loop_len ? v->loop_start % v->datalen : 0) : smp0);
            /* A7B: Loop-Wrap passiert nach Advance (fpos, s. u.) */
                /* (alte Integer-Wrap-Zeile ersetzt) */
            if (smp0 < v->datalen) {
                l = (v->data[smp0 * 2] + (v->data[smp1 * 2] - v->data[smp0 * 2]) * smpfr) * g;
                r = (v->data[smp0 * 2 + 1] + (v->data[smp1 * 2 + 1] - v->data[smp0 * 2 + 1]) * smpfr) * g;
                if (v->datax) { /* W356: 5.1-Quelle, weitere Kanaele */
                    int c;
                    for (c = 0; c < 4; c++)
                        xs[c] = (v->datax[smp0 * 4 + c] + (v->datax[smp1 * 4 + c] - v->datax[smp0 * 4 + c]) * smpfr) * g;
                    hx = 1;
                }
                fpos += step;
                /* W95: Loop-Wrap nur bei Schleife. Das
                 * Spiel setzt die Loop-Region bei JEDEM Ton auf die volle
                 * Laenge (0x107C71) und spielt Einmal-Toene mit Play(0). Der
                 * Wrap hier sprang vor dem Ende-Check (lo_end) zurueck ->
                 * kein Einmal-Ton erreichte je das Datenende (W95_d1:
                 * ends=0, 45-64 Stimmen dauerhaft aktiv, Pool voll). */
                if (v->loop_len && v->looping &&
                    (au32)fpos >= v->loop_start + v->loop_len)
                    fpos = (float)v->loop_start + fmodf(fpos - (float)v->loop_start, (float)v->loop_len);
                v->playhead = (au32)fpos;
                v->play_frac = fpos - (float)v->playhead;
                have = 1;
                if (ru) { /* ISSUE-10: Unterlauf - Stille statt alter Ring-Momentaufnahme, Uhr laeuft weiter */
                    l = r = 0.0f;
                    v->ring_starved = 1;
                }
            }
        }
        if (!have) {
            if (ru)
                v->ring_starved = 1; /* ISSUE-10 */
            break; /* Stream ohne Daten: Stille, bleibt PLAYING */
        }
        if (hx && quad != 2) { /* W356: 5.1-Quelle ohne Surround-Ausgabe: hier falten (audio_downmix) */
            float m6[6] = { l, r, xs[0], xs[1], xs[2], xs[3] };
            ausp_downmix51(m6, g_cfg.audio_downmix, &l, &r);
            hx = 0;
        }
        if (lvl) {
            rl = l;
            rr = r;
        }
        if (flt) { /* W102: DLS2-Tiefpass (Chamberlin-SVF, 2x ueberabgetastet) */
            float in[2] = { l, r };
            int c, k;
            for (c = 0; c < 2; c++) {
                float lp = v->svf_lp[c], bp = v->svf_bp[c];
                for (k = 0; k < 2; k++) {
                    float hp;
                    lp += ff * bp;
                    hp = in[c] - lp - fq * bp;
                    bp += ff * hp;
                }
                if (!(lp == lp) || lp > 1e4f || lp < -1e4f) { /* Schutz */
                    lp = 0.0f;
                    bp = 0.0f;
                }
                v->svf_lp[c] = lp;
                v->svf_bp[c] = bp;
            }
            l = v->svf_lp[0];
            r = v->svf_lp[1];
        }
        if (eon) { /* W348: Amplituden-Huellkurve, linear ueber den Chunk */
            float k = ea0 + ead * (float)i;
            l *= k;
            r *= k;
            xs[0] *= k; /* W356: 5.1-Kanaele (nur bei Surround-Ausgabe noch getrennt) */
            xs[1] *= k;
            xs[2] *= k;
            xs[3] *= k;
        }
        if (use_pan && quad != 2) { /* A7B: Stimme links/rechts aus MixBins (W356 Surround 2D: Bins einzeln, s. u.) */
            l *= v->pan_l;
            r *= v->pan_r;
            rl *= v->pan_l;
            rr *= v->pan_r;
        }
        if (rvs) { /* W348: I3DL2-Send (lRoom, HF-Daempfung lRoomHF), dann Distanz */
            v->rv_lp[0] += rva * (l * rvg - v->rv_lp[0]);
            v->rv_lp[1] += rva * (r * rvg - v->rv_lp[1]);
            rvs[i * 2] += v->rv_lp[0];
            rvs[i * 2 + 1] += v->rv_lp[1];
            l *= g3;
            r *= g3;
        }
        if (da < 1.0f) { /* W356 (audio_occlusion): HF-Daempfung Direktpfad (Obstruction/Occlusion, lDirectHF) */
            v->oc_lp[0] += da * (l - v->oc_lp[0]);
            v->oc_lp[1] += da * (r - v->oc_lp[1]);
            l = v->oc_lp[0];
            r = v->oc_lp[1];
        }
        nr = i + 1;
        if (hrtf) { /* W356: Mono-Eingang des Kugelkopf-Modells, Ausgabe nach der Schleife */
            g_hrbuf[i] = 0.5f * (l + r);
            if (lvl) {
                v->lv_e += (double)l * l + (double)r * r;
                v->lv_eraw += (double)rl * rl + (double)rr * rr;
                v->lv_fr++;
            }
        } else if (quad == 1) { /* W356 Surround: 3D-Stimme auf vier Ecken (konstante Leistung) */
            float m = 0.5f * (l + r);
            g_mixbuf[i * 2] += m * sg[0];
            g_mixbuf[i * 2 + 1] += m * sg[1];
            g_mixx[i * 4 + 2] += m * sg[2];
            g_mixx[i * 4 + 3] += m * sg[3];
        } else if (quad == 2) { /* W356 Surround: 2D-Stimme, Mixbins direkt (Mono/Stereo; 5.1-Quellen je Kanal) */
            const float *b = v->bin_gain;
            if (!use_pan) {
                g_mixbuf[i * 2] += l;
                g_mixbuf[i * 2 + 1] += r;
            } else if (hx) {
                g_mixbuf[i * 2] += l * b[0];
                g_mixbuf[i * 2 + 1] += r * b[1];
                g_mixx[i * 4] += xs[0] * b[2];
                g_mixx[i * 4 + 1] += xs[1] * b[3];
                g_mixx[i * 4 + 2] += xs[2] * b[4];
                g_mixx[i * 4 + 3] += xs[3] * b[5];
            } else {
                float m = 0.5f * (l + r);
                g_mixbuf[i * 2] += l * b[0];
                g_mixbuf[i * 2 + 1] += r * b[1];
                g_mixx[i * 4] += m * b[2];
                g_mixx[i * 4 + 1] += m * b[3];
                g_mixx[i * 4 + 2] += l * b[4];
                g_mixx[i * 4 + 3] += r * b[5];
            }
        } else {
        l *= v->pan3l; /* W89: DS3D-Balance (1 ohne audio_3d/3D) */
        r *= v->pan3r;
        if (lvl) { /* W102 DIAG(LVL) */
            rl *= v->pan3l;
            rr *= v->pan3r;
            v->lv_e += (double)l * l + (double)r * r;
            v->lv_eraw += (double)rl * rl + (double)rr * rr;
            v->lv_fr++;
        }
        g_mixbuf[i * 2] += l;
        g_mixbuf[i * 2 + 1] += r;
        }
        if (g_cfg.audio_sfx_diag > 0) { /* W89 DIAG(SFX) */
            v->dbg_energy += (double)l * l + (double)r * r;
            v->dbg_eframes++;
        }
        v->played++;
        v->dbg_consumed++; /* W14: nie zurueckgesetzt (DIAG) */
    }
    if (hrtf && nr) { /* W356: Kugelkopf-HRTF (Laufzeit + Kopfschatten je Ohr), additiv in den Mix */
        LARGE_INTEGER q0, q1;
        QueryPerformanceCounter(&q0);
        ausp_hrtf_block(&v->hr, v->dir3, (float)MIXRATE, g_hrbuf, nr, g_mixbuf);
        QueryPerformanceCounter(&q1);
        g_sp_q += q1.QuadPart - q0.QuadPart;
        g_sp_hrtf_frames += nr;
    } else if (!hrtf) {
        v->hr.init = 0; /* naechster HRTF-Block ohne Rampe von alten Werten */
    }
    if (v->played)
        v->ring_once = 1; /* ISSUE-10: Stimme lief schon (Startgatter W205 nur fuer den ersten Start) */
    if (v->ninflight) /* W34: Async-Vollzug (Echtzeit) */
        au_complete_due(v, 0, XMP_SUCCESS);
}

/* W95 DIAG(SFXN): einmal pro Sekunde aktive Puffer-Stimmen (ohne Bink) zaehlen.
 * Muss unter au_lock laufen. act = Play aktiv, loop = davon mit Schleife,
 * mute = davon mit wirksamer Lautstaerke < -60 dB, old = Einmal-Toene laenger
 * als 10 s aktiv; starts/ends/stops/cuts = Zuwachs seit letzter Zeile. */
static void au_voice_diag(void)
{
    static au32 last_play, last_end, last_stop, last_cut;
    audio_voice_t *v, *oldest[3] = { 0, 0, 0 };
    au32 tot = 0, act = 0, loop = 0, mute = 0, old = 0, act3d = 0, i;
    double sumg = 0.0;
    for (v = g_voices; v; v = v->next) {
        float ge;
        if (v->kind != 1 || v->create_ret == SBA(0x2435FCu))
            continue;
        tot++;
        if (!v->playing || v->paused)
            continue;
        act++;
        if (v->looping)
            loop++;
        if (v->is3d)
            act3d++;
        ge = v->gain * (g_cfg.audio_pan ? v->hr_gain : 1.0f) * v->g3d;
        if (ge < 0.001f)
            mute++;
        sumg += ge;
        if (!v->looping && g_mixed_total - v->play_mix > (uint64_t)MIXRATE * 10)
            old++;
        for (i = 0; i < 3; i++) {
            if (!oldest[i] || v->play_mix < oldest[i]->play_mix) {
                au32 k;
                for (k = 2; k > i; k--)
                    oldest[k] = oldest[k - 1];
                oldest[i] = v;
                break;
            }
        }
    }
    HLOG_I("DIAG(SFXN) t=%.1f tot=%u act=%u loop=%u mute=%u act3d=%u old=%u sumg=%.2f "
           "starts=%u ends=%u stops=%u cuts=%u",
           (double)g_mixed_total / MIXRATE, tot, act, loop, mute, act3d, old, sumg,
           g_stat_bufplay - last_play, g_stat_end - last_end,
           g_stat_stop - last_stop, g_stat_cut - last_cut);
    last_play = g_stat_bufplay;
    last_end = g_stat_end;
    last_stop = g_stat_stop;
    last_cut = g_stat_cut;
    for (i = 0; i < 3 && oldest[i]; i++) {
        v = oldest[i];
        HLOG_I("DIAG(SFXN)   alt#%u v%u age=%.1f fl=0x%X loop=%d ph=%u/%u lr=%u+%u st=%.3f "
               "g=%.4f hr=%.3f g3d=%.3f d=%.0f nfy=%u",
               i, v->id, (double)(g_mixed_total - v->play_mix) / MIXRATE,
               v->play_flags, v->looping, v->playhead, v->datalen, v->loop_start,
               v->loop_len, v->freq_step, v->gain, v->hr_gain, v->g3d, v->dbg_d3,
               v->nnotify);
    }
}

/* W102 DIAG(LVL): einmal pro Sekunde Pegel je Stimme (alle Arten, auch Bink/
 * Streams) nach <out>/voice_levels.csv; alle 30 s Rangliste nach Gesamtenergie
 * (= Laufzeit x mittlerer Pegel) als DIAG(LVLT). Muss unter au_lock laufen. */
static FILE *g_lv_csv;
static void au_level_diag(void)
{
    audio_voice_t *v;
    double t = (double)g_mixed_total / MIXRATE;
    static int tick;
    if (!g_lv_csv) {
        char path[600];
        _snprintf_s(path, sizeof path, _TRUNCATE, "%s/voice_levels.csv",
                    hcfg_out_dir());
        g_lv_csv = _fsopen(path, "w", _SH_DENYNO); /* waehrend des Laufs lesbar */
        if (g_lv_csv)
            fprintf(g_lv_csv, "t,id,kind,cr,datap,datalen,loop,playing,rms_db,rawrms_db,"
                              "fr,gain,hr,g3d,d3,panl,panr,step,fmode,fc0,fc1,fn,"
                              "i3d,i3ddir,i3ddirhf,i3droom,eg,egn,dbins,fmt,rate\n");
    }
    for (v = g_voices; v; v = v->next) {
        double rms, raw;
        if (v->lv_fr == 0) {
            v->lv_e = v->lv_eraw = 0.0;
            continue;
        }
        rms = sqrt(v->lv_e / (2.0 * MIXRATE));
        raw = sqrt(v->lv_eraw / (2.0 * MIXRATE));
        v->lv_etot += v->lv_e;
        if (rms > 0.001)
            v->lv_secs++;
        if (g_lv_csv)
            fprintf(g_lv_csv,
                    "%.1f,%u,%u,0x%X,0x%X,%u,%d,%d,%.1f,%.1f,%llu,%.4f,%.3f,%.3f,%.0f,%.2f,%.2f,"
                    "%.3f,%u,0x%X,0x%X,%u,%d,%d,%d,%d,0x%X,%u,0x%X,%u,%u\n",
                    t, v->id, v->kind, v->create_ret, v->dbg_setbuf_p, v->datalen,
                    v->looping, v->playing, rms > 1e-7 ? 20.0 * log10(rms) : -140.0,
                    raw > 1e-7 ? 20.0 * log10(raw) : -140.0,
                    (unsigned long long)v->lv_fr, v->gain, v->hr_gain, v->g3d, v->dbg_d3,
                    v->pan_l, v->pan_r, v->freq_step, v->flt_mode, v->flt_c[0], v->flt_c[1],
                    v->flt_n, v->has_i3dl2, v->i3d_direct, v->i3d_directhf, v->i3d_room,
                    v->eg_p, v->eg_n, v->desc_bins, v->have_fmt ? v->fmt.tag : 0, v->src_rate);
        v->lv_e = v->lv_eraw = 0.0;
        v->lv_fr = 0;
    }
    if (g_lv_csv)
        fflush(g_lv_csv);
    if (++tick % 30 == 0) {
        audio_voice_t *top[8];
        int nt = 0, k;
        double tot = 0.0;
        for (v = g_voices; v; v = v->next) {
            tot += v->lv_etot;
            if (v->lv_etot <= 0.0)
                continue;
            if (nt < 8)
                top[nt++] = v;
            else if (v->lv_etot > top[7]->lv_etot)
                top[7] = v;
            else
                continue;
            for (k = nt - 1; k > 0 && top[k - 1]->lv_etot < top[k]->lv_etot; k--) {
                audio_voice_t *x = top[k];
                top[k] = top[k - 1];
                top[k - 1] = x;
            }
        }
        for (k = 0; k < nt; k++) {
            v = top[k];
            HLOG_I("DIAG(LVLT) t=%.0f #%d v%u kind=%u cr=0x%X anteil=%.1f%% secs=%u "
                   "rms_mittel=%.0f loop=%d datap=0x%X len=%u fmode=%u fc=0x%X/0x%X fn=%u "
                   "i3d=%d dir=%d g=%.3f hr=%.3f g3d=%.3f",
                   t, k, v->id, v->kind, v->create_ret,
                   tot > 0 ? 100.0 * v->lv_etot / tot : 0.0, v->lv_secs,
                   v->lv_secs ? sqrt(v->lv_etot / (2.0 * MIXRATE * v->lv_secs)) * 32767.0 : 0.0,
                   v->looping, v->dbg_setbuf_p, v->datalen, v->flt_mode, v->flt_c[0],
                   v->flt_c[1], v->flt_n, v->has_i3dl2, v->i3d_direct, v->gain,
                   v->hr_gain, v->g3d);
        }
    }
}

/* Quell-Position (Bytes) aus gerenderten Frames ableiten. */
uint64_t au_src_pos(audio_voice_t *v)
{
    if (!v->have_fmt)
        return v->played * 4;
    {
        uint64_t frames =
            v->played * (uint64_t)v->src_rate / MIXRATE;
        if (v->fmt.tag == 105)
            return (frames / 64) * 36u * v->fmt.ch;
        return frames * v->fmt.align;
    }
}

static void au_pump_notifies(audio_voice_t *v)
{
    uint64_t newpos;
    au32 i;
    if (!v->nnotify)
        return;
    newpos = au_src_pos(v);
    for (i = 0; i < v->nnotify; i++) {
        au32 off = v->notifies[i].off;
        HANDLE hev;
        int fire = 0;
        if (off == DSBPN_OFFSETSTOP) {
            if (!v->playing && v->last_pump_pos)
                fire = 1; /* angehalten nach Lauf */
        } else if (newpos >= v->last_pump_pos) {
            if (off > v->last_pump_pos && (uint64_t)off <= newpos)
                fire = 1;
        } else {
            /* Wrap: Offset im umbrochenen Intervall */
            if ((uint64_t)off <= newpos || off > v->last_pump_pos)
                fire = 1;
        }
        if (!fire)
            continue;
        hev = (HANDLE)krnl_event_host(v->notifies[i].xhev);
        if (hev)
            SetEvent(hev);
    }
    v->last_pump_pos = newpos;
}

extern volatile LONG g_au_want; /* W168 PERF-TICK */
extern DWORD g_au_mix_tid;
extern volatile LONGLONG g_aul_wait_q, g_aul_wait_max_q, g_aul_hold_q, g_aul_hold_max_q;
extern volatile LONG g_aul_wait_n, g_aul_hold_n, g_aul_yield_n;
extern volatile LONGLONG g_aul_sb_q, g_aul_sb_max_q;
extern volatile LONG g_aul_sb_n;
/* W633 ESC-SIMPLE: Lautstaerke und "Ton aus" aus dem ESC-Menue wirken im naechsten Mischblock (Stimmen lesen g_cfg
 * bzw. g_au_user_mute laufend). Je Aenderung eine Logzeile mit Mischblock und Mitschnitt-Position (audio.wav-Bytes),
 * damit sich "wirkt live" am Mitschnitt belegen laesst. Keine Aenderung = keine Zeile. */
static void au_vol_watch(au32 mix_n)
{
    static int last[5] = { -1, -1, -1, -1, -1 };
    int now[5];
    now[0] = g_cfg.volume_master;
    now[1] = g_cfg.volume_music;
    now[2] = g_cfg.volume_sfx;
    now[3] = g_cfg.volume_voice;
    now[4] = g_au_user_mute ? 1 : 0;
    if (memcmp(now, last, sizeof now) == 0)
        return;
    if (last[0] >= 0)
        HLOG_I("AUDIO-VOL: live gesamt=%d musik=%d effekte=%d sprache=%d stumm=%d (Mischblock %llu, audio.wav %lu Bytes)",
               now[0], now[1], now[2], now[3], now[4], (unsigned long long)(g_mixed_total / (mix_n ? mix_n : 1u)),
               (unsigned long)g_wav_bytes);
    memcpy(last, now, sizeof now);
}

static DWORD WINAPI au_mix_thread(LPVOID p)
{
    LARGE_INTEGER qpf, last, now;
    /* Audio block granularity only: game ticks and all guest clocks stay
     * unchanged. 220 samples are paced at their exact 44100 Hz duration. */
    const au32 mix_n = (au_live_ring() && g_cfg.audio_low_latency)
        ? MIXRATE / 200u : MIXCHUNK;
    const au32 lock_window = (10u * MIXRATE + mix_n - 1u) / mix_n;
    (void)p;
    if (au_live_ring() && g_cfg.audio_low_latency) {
        ULONGLONG deadline = GetTickCount64() + 2000;
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        /* Prepare the endpoint before starting the mixer clock. Otherwise
         * device setup time becomes a permanent queue of old source samples.
         * Bounded fallback keeps capture working without an audio device. */
        ring_init();
        au_ensure_wasapi();
        while (!g_wa_ready && GetTickCount64() < deadline) Sleep(1);
        if (g_cfg.audio_capture && !g_wav)
            au_wav_open(); /* File setup must not age the first audio block. */
    }
    QueryPerformanceFrequency(&qpf);
    QueryPerformanceCounter(&last);
    g_au_mix_tid = GetCurrentThreadId(); /* W168 PERF-TICK */
    for (;;) {
        au32 i;
        int bink_start_ready = 1;
        static au32 mix_pass;
        static LONG au_was_paused; /* W188 */
        LARGE_INTEGER h0, h1;
        /* mischen */
        memset(g_mixbuf, 0, sizeof g_mixbuf);
        { /* W356: Raumklang je Durchgang - Kopfhoerer-HRTF, Surround (Geraet >= 4 Kanaele) oder Stereo */
            int dch = (int)InterlockedCompareExchange(&g_wa_ch, 0, 0);
            g_mixx = NULL;
            g_spatial = AUSP_MODE_STEREO;
            if (g_cfg.audio_hrtf)
                g_spatial = AUSP_MODE_HRTF;
            else if (g_cfg.audio_surround == 2 || (g_cfg.audio_surround == 1 && g_cfg.audio_live == 1 && dch >= 4)) {
                g_spatial = AUSP_MODE_SURR;
                g_mixx = g_mixx_buf;
                memset(g_mixx_buf, 0, sizeof g_mixx_buf);
                memset(g_rearbuf, 0, sizeof g_rearbuf);
            }
        }
        aufx_reverb_begin(mix_n); /* W348: Hall-Send leeren (audio_reverb) */
        au_lock();
        QueryPerformanceCounter(&h0);
        if (g_cfg.audio_bink_sync) {
            audio_voice_t *v;
            /* Bink creates its selected tracks before issuing their first
             * Play calls. Latch readiness once for this whole mix pass, so
             * a pass crossing those calls cannot separate tracks by 20 ms.
             * Already running tracks and all non-Bink voices are untouched. */
            for (v = g_voices; v; v = v->next)
                if (v->create_ret == SBA(0x2435FCu) && !v->played && !v->playing &&
                    au_ring_first_start(v, g_cfg.audio_ring_underrun))
                    bink_start_ready = 0;
        }
        if (g_cfg.audio_sync_diag && !g_sb_paused) {
            static unsigned last_frame;
            unsigned frame = sb_pause_movie_presented_frame();
            if (frame && frame <= 6000u && frame / 30u != last_frame / 30u)
                HLOG_I("AVSYNC sample: out=%llu movie=%u", g_mixed_total, frame);
            last_frame = frame;
        }
        if (g_sb_paused != au_was_paused) {
            /* W188: Pause-Wechsel mit Position im Ausgabestrom (audio.wav: Frame = 1/44100 s) */
            au_was_paused = g_sb_paused;
            HLOG_I("AUDIO: Pause %s bei Ausgabe-Frame %llu", au_was_paused ? "an (Mischer stumm)" : "aus",
                   (unsigned long long)g_mixed_total);
        }
        if (au_was_paused) {
            /* W188 GAME-MENU: Pause - Stille ausgeben, keine Stimme rueckt vor (Positionen, Notifies und
             * Stream-Pakete stehen), die Live-Ausgabe bleibt versorgt.
             * W612 SKIN-AUTHENTIC: nur die Menuetoene des Overlays (interne Stimmen 9010..9015, audio_ui_play-Slots
             * 10..15) laufen weiter - das ESC-Menue haelt das Spiel an, seine Toene sollen trotzdem klingen. */
            audio_voice_t *v;
            for (v = g_voices; v; v = v->next)
                if (v->id >= 9010u && v->id < 9016u)
                    au_render_voice(v, mix_n, 1);
        } else if (g_cfg.audio_mix_yield) {
            /* PERF(PERF-TICK,W168): jede Stimme genau einmal je Durchgang (mix_pass); wartet ein anderer
             * Thread auf au_lock, nach der laufenden Stimme abgeben und danach die Liste von vorn durchgehen
             * (gemischte Stimmen ueberspringen) - eingefuegte/freigegebene Stimmen bleiben so sicher. */
            audio_voice_t *v;
            mix_pass++;
            v = g_voices;
            while (v) {
                if (v->mix_pass != mix_pass) {
                    v->mix_pass = mix_pass;
                    au_render_voice(v, mix_n, bink_start_ready);
                    au_pump_notifies(v);
                }
                if (g_au_want) {
                    int k = 0;
                    QueryPerformanceCounter(&h1);
                    g_aul_hold_q += h1.QuadPart - h0.QuadPart;
                    if (h1.QuadPart - h0.QuadPart > g_aul_hold_max_q) { g_aul_hold_max_q = h1.QuadPart - h0.QuadPart; }
                    au_unlock();
                    while (g_au_want && k < 4000) { if (++k < 64) { YieldProcessor(); } else { SwitchToThread(); } }
                    g_aul_yield_n++;
                    au_lock();
                    QueryPerformanceCounter(&h0);
                    v = g_voices;
                    continue;
                }
                v = v->next;
            }
        } else
        {
            audio_voice_t *v = g_voices;
            while (v) {
                au_render_voice(v, mix_n, bink_start_ready);
                au_pump_notifies(v);
                v = v->next;
            }
        }
        if (g_cfg.audio_voice_diag && (g_mixed_total % MIXRATE) < mix_n)
            au_voice_diag(); /* W95: 1x pro Sekunde */
        if (g_cfg.audio_test_stall_ms > 0 && (g_mixed_total % MIXRATE) < mix_n) {
            /* ISSUE-10 TEST: FIFO-Stand (Verzug) und Pegel der Bink-Ringstimmen 1x pro Sekunde */
            char ln[512];
            int o = 0;
            audio_voice_t *v;
            for (v = g_voices; v && o < (int)sizeof ln - 64; v = v->next)
                if (v->create_ret == SBA(0x2435FCu) && v->ring_fed) {
                    /* W332: snprintf statt _snprintf (/sdl); kein -1 bei Kürzung, Schleife endet über o */
                    int r = snprintf(ln + o, sizeof ln - o, " v%u=%u/%.2f%s", v->id, v->fifo_n, v->gain,
                                     v->playing ? "" : "(stop)");
                    if (r < 0)
                        break;
                    o += r;
                }
            if (o)
                HLOG_I("AUDIO TEST fifo:%s", ln);
        }
        if (g_cfg.audio_level_diag && (g_mixed_total % MIXRATE) < mix_n)
            au_level_diag(); /* W102: 1x pro Sekunde */
        QueryPerformanceCounter(&h1);
        g_aul_hold_q += h1.QuadPart - h0.QuadPart; /* DIAG(PERF-TICK,W168) */
        if (h1.QuadPart - h0.QuadPart > g_aul_hold_max_q) { g_aul_hold_max_q = h1.QuadPart - h0.QuadPart; }
        g_aul_hold_n++;
        au_unlock();
        if (!au_was_paused && g_mixx) { /* W356 Surround: Nachhall vorn und hinten */
            aufx_reverb_end2(g_mixbuf, g_rearbuf, mix_n);
            for (i = 0; i < mix_n; i++) {
                g_mixx[i * 4 + 2] += g_rearbuf[i * 2];
                g_mixx[i * 4 + 3] += g_rearbuf[i * 2 + 1];
            }
        } else if (!au_was_paused)
            aufx_reverb_end(g_mixbuf, mix_n); /* W348: I3DL2-Hall (audio_reverb), Pause bleibt still */

        if (g_cfg.audio_lock_diag && (g_aul_hold_n % lock_window) == 0u) { /* DIAG(PERF-TICK,W168): alle ~10 s */
            double k = 1000.0 / (double)qpf.QuadPart;
            HLOG_I("AUDIOLOCK 10s: mischer_haelt=%.2fms mittel (max %.2fms) n=%ld abgegeben=%ld | andere_warten=%.1fms (n=%ld, max %.2fms) | setbuf=%.1fms (n=%ld, max %.2fms)",
                   g_aul_hold_n ? (double)g_aul_hold_q * k / lock_window : 0.0, (double)g_aul_hold_max_q * k, (long)g_aul_hold_n,
                   (long)g_aul_yield_n, (double)g_aul_wait_q * k, (long)g_aul_wait_n, (double)g_aul_wait_max_q * k,
                   (double)g_aul_sb_q * k, (long)g_aul_sb_n, (double)g_aul_sb_max_q * k);
            g_aul_hold_q = g_aul_hold_max_q = g_aul_wait_q = g_aul_wait_max_q = 0;
            g_aul_wait_n = g_aul_yield_n = 0;
            g_aul_sb_q = g_aul_sb_max_q = 0; g_aul_sb_n = 0;
        }
        if (g_cfg.audio_limiter && !au_was_paused) { /* W348: Pegelschutz statt harter Begrenzung */
            /* Spitzenbegrenzer: Schwelle -1 dBFS, sofortiger Eingriff, Rueckkehr 150 ms. Unter der
             * Schwelle Faktor 1 (unveraendert); verhindert die Hart-Clips gleichzeitiger SFX. */
            static float lim_g = 1.0f;
            static const float thr = 0.891f;
            const float rel = 0.99985f; /* exp(-1 / (0,15 s * 44100)) */
            for (i = 0; i < mix_n; i++) {
                float a = fabsf(g_mixbuf[i * 2]), b = fabsf(g_mixbuf[i * 2 + 1]), want;
                if (b > a)
                    a = b;
                if (g_mixx) { /* W356 Surround: Spitze ueber alle Kanaele */
                    int c;
                    for (c = 0; c < 4; c++)
                        if (fabsf(g_mixx[i * 4 + c]) > a)
                            a = fabsf(g_mixx[i * 4 + c]);
                }
                want = a > thr ? thr / a : 1.0f;
                if (want < lim_g)
                    lim_g = want;
                else
                    lim_g = want - (want - lim_g) * rel;
                if (lim_g < 0.9999f) {
                    g_mixbuf[i * 2] *= lim_g;
                    g_mixbuf[i * 2 + 1] *= lim_g;
                    if (g_mixx) {
                        g_mixx[i * 4] *= lim_g;
                        g_mixx[i * 4 + 1] *= lim_g;
                        g_mixx[i * 4 + 2] *= lim_g;
                        g_mixx[i * 4 + 3] *= lim_g;
                    }
                    g_stat_lim++;
                    {
                        double gr = -20.0 * log10((double)lim_g);
                        g_stat_lim_db += gr;
                        if (gr > g_stat_lim_max)
                            g_stat_lim_max = gr;
                    }
                }
            }
        }
        if (g_mixx) { /* W356 Surround: 6 Kanaele fuers Geraet (FL FR C LFE BL BR), Stereo-Faltung fuer Mitschnitt */
            for (i = 0; i < mix_n; i++) {
                float m6[6], l, r;
                int c;
                m6[0] = g_mixbuf[i * 2];
                m6[1] = g_mixbuf[i * 2 + 1];
                for (c = 0; c < 4; c++)
                    m6[2 + c] = g_mixx[i * 4 + c];
                for (c = 0; c < 6; c++) {
                    float s = m6[c] > 1.0f ? 1.0f : m6[c] < -1.0f ? -1.0f : m6[c];
                    g_out6[i * 6 + c] = (int16_t)(int)(s * 32767.0f);
                }
                /* Mitschnitt/Video-Export: Faltung wie die Mixbin-Faltung des Stereo-Pfads (gleiche Pegel wie
                 * bei Stereo-Ausgabe; 5.1-Quellen wurden schon ungefaltet gemischt) */
                l = m6[0] + 0.7071f * m6[2] + 0.5f * m6[3] + 0.5f * m6[4];
                r = m6[1] + 0.7071f * m6[2] + 0.5f * m6[3] + 0.5f * m6[5];
                g_mixbuf[i * 2] = l;
                g_mixbuf[i * 2 + 1] = r;
            }
            g_sp_surr_frames += mix_n;
            if (g_cfg.audio_surround == 2 && g_cfg.audio_capture) /* TEST: 6-Kanal-Mitschnitt */
                au_wav6_write(g_out6, mix_n);
        }
        /* Clamp + s16 + Peak */
        for (i = 0; i < mix_n * 2; i++) {

            float s = g_mixbuf[i];
            float a;
            int v;
            if (s > 1.0f || s < -1.0f)
                g_stat_hclip++; /* W348: Zaehler (unveraendertes Verhalten) */
            if (s > 1.0f)
                s = 1.0f;
            if (s < -1.0f)
                s = -1.0f;
            a = s < 0 ? -s : s;
            if (a > g_peak)
                g_peak = a;
            v = (int)(s * 32767.0f);
            g_outbuf[i] = (int16_t)v;
        }
        if (au_live_ring()) { /* A7B: WASAPI (neu, Default) */
            if (g_mixx)
                ring_write6(g_out6, mix_n); /* W356 Surround */
            else
                ring_write(g_outbuf, mix_n);
            au_ensure_wasapi();
        } else if (g_cfg.audio_live == 2) { /* WinMM (alt) */
            au_wo_write(g_outbuf);
        } else if (!g_ms_audio_skip) { /* 0 = nur Capture */
            g_ms_audio_skip = 1;
            sb_ms_mark(SB_MS_AUDIO, SB_MSS_SKIP, 0); /* W713: ohne Live-Ton (Testlaeufe) */
        }
        if (g_cfg.audio_capture) {
            if (!g_wav)
                au_wav_open();
            if (g_wav) {
                fwrite(g_outbuf, 1, mix_n * 4u, g_wav);
                g_wav_bytes += mix_n * 4u;
                au_wav_write_header();
            }
        }
        au_vol_watch(mix_n); /* W633 */
        g_mixed_total += mix_n;
        g_stat_out += mix_n * 2u;
        if ((g_mixed_total % (MIXRATE * 60u)) < mix_n) { /* alle ~60 s */
            audio_log_stats();
            audio_lat_log(); /* W630 */
            HLOG_I("AUDIO pegel (W348): audio_limiter=%d begrenzt=%.3f%% absenkung_mittel=%.2f dB (je begrenztem Frame %.2f, max %.1f) hart_geclippt=%.4f%%", g_cfg.audio_limiter,
                   g_stat_out ? 200.0 * (double)g_stat_lim / (double)g_stat_out : 0.0,
                   g_stat_out ? 2.0 * g_stat_lim_db / (double)g_stat_out : 0.0, g_stat_lim ? g_stat_lim_db / (double)g_stat_lim : 0.0,
                   g_stat_lim_max,
                   g_stat_out ? 100.0 * (double)g_stat_hclip / (double)g_stat_out : 0.0);
        }

        if (g_cfg.audio_pitch_diag && (g_mixed_total % (MIXRATE * 10u)) < mix_n) /* W343 DIAG(PITCH), alle ~10 s */
            audio_pitch_diag_log();
        if (sb_vexp_audio()) {
            /* W255 VIDEO-EXPORT: Block an den Encoder, Takt = virtuelle Spielzeit statt Echtzeit */
            sb_vexp_audio_push(g_outbuf, mix_n);
            sb_vexp_audio_pace();
            QueryPerformanceCounter(&last);
            continue;
        }
        /* Pace the selected audio block at the unchanged sample rate. */
        QueryPerformanceCounter(&now);
        au_bgsim_tick(); /* W630 TEST (audio_test_bgsim) */
        {
            static HANDLE mix_tm; /* W630: Wartezeitgeber des Mischers */
            LONGLONG want =
                last.QuadPart + qpf.QuadPart * mix_n / MIXRATE;
            LONGLONG diff = want - now.QuadPart;
            LONG ms =
                (LONG)(diff * 1000 / (qpf.QuadPart ? qpf.QuadPart : 1));
            if (au_live_ring()) { /* W630: Rueckstand des Mischers gegen die Echtzeit (Diagnose) */
                LONG lag = diff < 0 ? (LONG)(-diff * 1000000 / (qpf.QuadPart ? qpf.QuadPart : 1)) : 0;
                InterlockedExchange(&g_mix_lag_us, lag);
                if (lag > InterlockedCompareExchange(&g_mix_lag_max_us, 0, 0))
                    InterlockedExchange(&g_mix_lag_max_us, lag);
            }
            if (g_cfg.audio_lat_ctl && au_live_ring()) {
                /* W630: mehr als 200 ms Rueckstand nicht im Schwall nachholen - die Mischer-Zeit springt (der
                 * Ausgabe-Thread haette den Schwall ohnehin als Verzoegerung im Ring); Warten auf dem
                 * hochaufloesenden Zeitgeber (Windows 11 vergroebert Sleep bei minimiertem Fenster). */
                if (-diff > qpf.QuadPart / 5) {
                    InterlockedIncrement(&g_mix_resyncs);
                    InterlockedExchangeAdd(&g_mix_skip_ms, (LONG)(-diff * 1000 / (qpf.QuadPart ? qpf.QuadPart : 1)));
                    want = now.QuadPart;
                    diff = 0;
                }
                last.QuadPart = want;
                if (diff > 0)
                    au_wait_us(&mix_tm, (double)diff * 1e6 / (double)(qpf.QuadPart ? qpf.QuadPart : 1), 1);
                else if (g_cfg.audio_test_bgsim_hr && InterlockedCompareExchange(&g_bgsim_bg, 0, 0))
                    au_wait_us(&mix_tm, 1000.0, 1); /* TEST: Mischer kommt nicht nach (wie alt) -> Rueckstand, Schwall, Regelung */
                continue;
            }
            last.QuadPart = want;
            if (ms < 1)
                ms = 1;
            if (ms > 100)
                ms = 100;
            /* WinMM-Flusskontrolle: nicht schneller als Abspiel */
            if (g_wo_ok == 1 && g_wo_queued >= WO_NBUF)
                ms = 15;
            au_wait_us(&mix_tm, ms * 1000.0, 0); /* = Sleep(ms); W630 TEST: im simulierten Hintergrund grob */
        }
    }
    return 0;
}

void au_ensure_thread(void)
{
    if (g_mix_thread)
        return;
    au_lock();
    if (!g_mix_thread) {
        unsigned long tid = 0;
        /* WICHTIG: krnl_CreateThread (nicht roh): CreateThread validiert per
         * RtlImageNtHeader die PE-Header, die das Spiel ueberschrieben hat
         * (-> Fehler 193). Der Wrapper blendet sie kurz ein. */
        g_mix_thread = (HANDLE)krnl_CreateThread(au_mix_thread, NULL, 0, &tid);
        if (g_mix_thread)
            HLOG_I("AUDIO Mixer-Thread startet (T%04x, 20-ms-Takt)", tid);
        if (g_mix_thread && !avol_all100(g_cfg.volume_master, g_cfg.volume_music, g_cfg.volume_sfx,
                                         g_cfg.volume_voice)) /* W303: nur bei Abweichung */
            HLOG_I("AUDIO-VOL: gesamt=%d musik=%d effekte=%d sprache=%d", g_cfg.volume_master,
                   g_cfg.volume_music, g_cfg.volume_sfx, g_cfg.volume_voice);
        if (!g_mix_thread)
            HLOG_E("AUDIO Mixer-CreateThread FEHLER %lu", GetLastError());
    }
    au_unlock();
}
