/* sb_grain_gif.c - W756 GRAIN-GIF (GitHub #228): Bild als 1-Sekunden-GIF mit laufendem Monitor-Korn; W871 Groesse/Dauer
 * einstellbar, Aufnahme in Teilen.
 * Beschreibung s. sb_grain_gif.h; Kodierung sb_gif.c; Korn-Regel render_interp_grain.h (ip_grain_d_gif). */
#include "render_int.h"
#include "sb_grain_gif.h"
#include "sb_gif.h"
#include "sb_photo.h"
#include "sb_texhealth.h"
#include <stdio.h>
#include <stdlib.h>

int sb_render_offscreen(void);                              /* d3d11_render.c: 1 = FPS-INTERP-Offscreen-BB */
ID3D11Resource *sb_render_post_copy(ID3D11Resource *src);   /* d3d11_render.c (W559): Kopie mit Nachbearbeitung */

#define GG_RING 3          /* W871: Staging-Ring (Rueckholen ohne Warten auf die GPU je Bild) */
#define GG_CHUNK_MS 12.0   /* W871: Mindest-Arbeitszeit je Teil ohne GPU-Zwischenspeicher (kurze GIFs in einem Teil) */
#define GG_READ_MS 6.0     /* W871: Arbeitszeit je Present beim Rueckholen aus dem GPU-Zwischenspeicher (mindestens 1 Bild) */
#define GG_VRAM_MAX (768u << 20) /* W871: GPU-Zwischenspeicher hoechstens 768 MB bzw. die Haelfte des freien VRAM */

enum { GG_IDLE, GG_REC, GG_CAP, GG_READ, GG_ENC };
static volatile LONG gg_req;    /* Anforderung */
static volatile LONG gg_busy;   /* Anforderung bis Ergebnis */
static volatile LONG gg_done;   /* Ergebnis liegt bereit */
static volatile LONG gg_thr_done; /* Kodier-Thread fertig (Spiel-Thread setzt GG_ENC -> GG_IDLE) */
static int gg_st;               /* GG_* (Spiel-Thread) */
static int gg_rec1;             /* Aufzeichnung bei Bedarf angefordert (freigeben) */
static ULONGLONG gg_t0;
static sb_ggif_res_t gg_res;

typedef struct {
    unsigned char **frame; /* n Bilder RGB24 w x h */
    unsigned w, h, n;      /* n = Ziel-Bildzahl */
    unsigned k;            /* naechstes zu zeichnende Bild */
    unsigned ser;          /* Tick-Liste (Serie), fest ab Bild 0 */
    unsigned hits;
    int fx, reduced, bgra;
    unsigned sw, sh, bx, by, bw, bh; /* Spielbild, Ausschnitt */
    D3D11_TEXTURE2D_DESC td;         /* Staging bw x bh */
    ID3D11Texture2D *stg[GG_RING];
    /* W871: GPU-Zwischenspeicher - Bilder [0, nslot) werden waehrend der Tick-Liste nur auf der GPU kopiert und danach
     * verteilt zurueckgeholt (GG_READ); Bilder [nslot, n) direkt im Teil (Staging-Ring, nrd). */
    ID3D11Texture2D **slot;
    unsigned nslot, nrd, rb_iss, rb_done, rb_idle; /* rb_idle: Presents ohne fertiges Bild in Folge */
    unsigned vram_mb;      /* geplanter Zwischenspeicher */
    wchar_t path[800];
    char name[160];
    double ms_cap, ms_max; /* Spiel-Thread gesamt / laengster Present */
    double ms_map, ms_down; /* davon: Map (Warten auf die GPU) und Verkleinern/Umsetzen */
    unsigned parts, reads; /* Presents: Zeichnen / Rueckholen */
} gg_job_t;
static gg_job_t *gg_job; /* GG_CAP / GG_READ */

static double gg_ms(LARGE_INTEGER a, LARGE_INTEGER b)
{
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)f.QuadPart;
}

static void gg_finish(const sb_ggif_res_t *r)
{
    gg_res = *r;
    InterlockedExchange(&gg_done, 1);
    InterlockedExchange(&gg_busy, 0);
}

static void gg_fail(int err, const char *why)
{
    sb_ggif_res_t r;
    memset(&r, 0, sizeof r);
    r.err = err;
    HLOG_W("GRAINGIF: nicht gespeichert - %s (f=%u)", why, g_present_no);
    gg_finish(&r);
}

/* D3D-Objekte frei (Spiel-Thread) */
static void gg_job_d3d_free(gg_job_t *j)
{
    unsigned i;
    for (i = 0; i < GG_RING; i++) {
        if (j->stg[i]) { ID3D11Texture2D_Release(j->stg[i]); j->stg[i] = NULL; }
    }
    if (j->slot) {
        for (i = 0; i < j->n; i++) {
            if (j->slot[i]) { ID3D11Texture2D_Release(j->slot[i]); }
        }
        free(j->slot);
        j->slot = NULL;
    }
}

static void gg_job_free(gg_job_t *j)
{
    unsigned k;
    if (!j) { return; }
    if (j->frame) {
        for (k = 0; k < j->n; k++) { free(j->frame[k]); }
        free(j->frame);
    }
    free(j);
}

static DWORD WINAPI gg_thread(LPVOID arg)
{
    gg_job_t *j = (gg_job_t *)arg;
    sb_ggif_res_t r;
    LARGE_INTEGER q0, q1;
    FILE *f = NULL;
    size_t bytes = 0;
    int ok;
    memset(&r, 0, sizeof r);
    QueryPerformanceCounter(&q0);
    ok = _wfopen_s(&f, j->path, L"wb") == 0 && f; /* W871: laufend in die Datei (kein GIF-Puffer im Speicher) */
    if (ok) {
        ok = sb_gif_encode_file((const unsigned char *const *)j->frame, j->n, j->w, j->h, SB_GG_DELAY_CS, f, &bytes);
        ok = (fclose(f) == 0) && ok;
        if (!ok) { DeleteFileW(j->path); }
    }
    QueryPerformanceCounter(&q1);
    r.ok = ok;
    r.err = ok ? SB_GG_OK : SB_GG_E_FAIL;
    strcpy_s(r.name, sizeof r.name, j->name);
    r.w = j->w;
    r.h = j->h;
    r.frames = j->n;
    r.kb = ok ? (unsigned)((bytes + 1023u) / 1024u) : 0u;
    r.ms_cap = j->ms_cap;
    r.ms_cap_max = j->ms_max;
    r.parts = j->parts + j->reads;
    r.reduced = j->reduced;
    r.ms_enc = gg_ms(q0, q1);
    if (ok) { /* ohne Ordner (Pfad koennte den Nutzernamen enthalten) */
        HLOG_I("GRAINGIF: gespeichert %s (%ux%u, %u Bilder x %u ms, Schleife, %u KB, Spiel-Thread %.0f ms in %u Presents (laengster "
               "%.0f ms), Kodierung %.0f ms%s)", r.name, r.w, r.h, r.frames, SB_GG_DELAY_CS * 10u, r.kb, r.ms_cap, r.parts,
               r.ms_cap_max, r.ms_enc, r.reduced ? ", Speichergrenze: verkleinert" : "");
    } else {
        HLOG_W("GRAINGIF: Kodierung/Datei fehlgeschlagen (%s, %ux%u, %u Bilder)", r.name, r.w, r.h, r.frames);
    }
    gg_job_free(j);
    InterlockedExchange(&gg_thr_done, 1); /* vor gg_finish: eine neue Anforderung findet GG_IDLE */
    gg_finish(&r);
    return 0;
}

/* Bild i aus Staging st lesen (Spiel-Thread, unter ctx_lock). 1 = ok, 0 = Fehler, -1 = GPU noch nicht fertig (nowait). */
static int gg_read(gg_job_t *j, ID3D11Texture2D *st, unsigned i, int nowait)
{
    D3D11_MAPPED_SUBRESOURCE m;
    LARGE_INTEGER q0, q1, q2;
    HRESULT hr;
    QueryPerformanceCounter(&q0);
    hr = ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, nowait ? D3D11_MAP_FLAG_DO_NOT_WAIT : 0, &m);
    if (hr == DXGI_ERROR_WAS_STILL_DRAWING) { return -1; }
    if (FAILED(hr)) { return 0; }
    QueryPerformanceCounter(&q1);
    sb_gif_downscale32((const unsigned char *)m.pData, m.RowPitch, j->bgra, 0, 0, j->bw, j->bh, j->frame[i], j->w, j->h);
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)st, 0);
    QueryPerformanceCounter(&q2);
    j->ms_map += gg_ms(q0, q1);
    j->ms_down += gg_ms(q1, q2);
    return 1;
}

/* Ausschnitt von src in die Textur dst (bw x bh) kopieren */
static void gg_copy_box(gg_job_t *j, ID3D11Texture2D *dst, ID3D11Resource *src)
{
    D3D11_BOX bx;
    bx.left = j->bx;
    bx.top = j->by;
    bx.front = 0;
    bx.right = j->bx + j->bw;
    bx.bottom = j->by + j->bh;
    bx.back = 1;
    ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)dst, 0, 0, 0, 0, src, 0, &bx);
}

/* Erstes Bild: Format, Ausschnitt, Groesse (Stufe, Speichergrenze), Bildspeicher, Staging-Ring und Plan des
 * GPU-Zwischenspeichers. SB_GG_OK bzw. Fehler. */
static int gg_setup(gg_job_t *j, ID3D11Resource *src)
{
    unsigned mw, mh, i, fw, fh;
    MEMORYSTATUSEX ms;
    size_t budget = SB_GG_MEM_MAX, per;
    unsigned long long vb = GG_VRAM_MAX;
    int vf;
    D3D11_TEXTURE2D_DESC td;
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)src, &td);
    if (td.Format != DXGI_FORMAT_R8G8B8A8_UNORM && td.Format != DXGI_FORMAT_B8G8R8A8_UNORM &&
        td.Format != DXGI_FORMAT_B8G8R8X8_UNORM) {
        HLOG_W("GRAINGIF: Bildformat %d nicht unterstuetzt", (int)td.Format);
        return SB_GG_E_FAIL;
    }
    j->bgra = td.Format != DXGI_FORMAT_R8G8B8A8_UNORM;
    j->sw = td.Width;
    j->sh = td.Height;
    sb_photo_frame_box(td.Width, td.Height, &j->bx, &j->by, &j->bw, &j->bh);
    sb_gif_stage_box(g_cfg.grain_gif_size, &mw, &mh); /* W871: Stufe (0 = Full) */
    sb_gif_fit(j->bw, j->bh, mw, mh, &j->w, &j->h);
    fw = j->w;
    fh = j->h;
    memset(&ms, 0, sizeof ms);
    ms.dwLength = sizeof ms;
    if (GlobalMemoryStatusEx(&ms) && ms.ullAvailVirtual / 3u < (DWORDLONG)budget) { budget = (size_t)(ms.ullAvailVirtual / 3u); }
    j->reduced = sb_gif_mem_fit(&j->w, &j->h, j->n, budget);
    if (j->reduced) {
        HLOG_I("GRAINGIF: Speichergrenze %u MB (freier Adressraum %u MB) - %ux%u x %u Bilder -> %ux%u", (unsigned)(budget >> 20),
               (unsigned)(ms.ullAvailVirtual >> 20), fw, fh, j->n, j->w, j->h);
    }
    j->frame = (unsigned char **)calloc(j->n, sizeof *j->frame);
    j->slot = (ID3D11Texture2D **)calloc(j->n, sizeof *j->slot);
    if (!j->frame || !j->slot) { return SB_GG_E_MEM; }
    for (i = 0; i < j->n; i++) {
        j->frame[i] = (unsigned char *)malloc((size_t)j->w * j->h * 3u);
        if (!j->frame[i]) {
            HLOG_W("GRAINGIF: kein Speicher fuer Bild %u/%u (%ux%u)", i + 1u, j->n, j->w, j->h);
            return SB_GG_E_MEM;
        }
    }
    td.Width = j->bw; /* Staging und Zwischenspeicher: nur der Ausschnitt */
    td.Height = j->bh;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.SampleDesc.Count = 1;
    td.SampleDesc.Quality = 0;
    td.Usage = D3D11_USAGE_STAGING;
    td.BindFlags = 0;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    td.MiscFlags = 0;
    j->td = td;
    for (i = 0; i < GG_RING && i < j->n; i++) {
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &j->stg[i]))) { j->stg[i] = NULL; return SB_GG_E_FAIL; }
    }
    /* GPU-Zwischenspeicher: so viele Bilder, wie in min(768 MB, halber freier VRAM) passen; ohne DXGI 1.4 256 MB */
    vf = sb_th_vram_free_mb();
    if (vf < 0) { vb = 256u << 20; }
    else if ((unsigned long long)vf * 1048576ull / 2u < vb) { vb = (unsigned long long)vf * 1048576ull / 2u; }
    per = (size_t)j->bw * j->bh * 4u;
    j->nslot = per ? (unsigned)(vb / per) : 0u;
    if (j->nslot > j->n) { j->nslot = j->n; }
    j->nrd = j->nslot;
    j->vram_mb = (unsigned)(((unsigned long long)j->nslot * per) >> 20);
    if (j->nslot < j->n) {
        HLOG_I("GRAINGIF: GPU-Zwischenspeicher fuer %u/%u Bilder (%u MB, freier VRAM %d MB) - Rest direkt", j->nslot, j->n, j->vram_mb, vf);
    }
    return SB_GG_OK;
}

/* Ein Zeichen-Teil (Spiel-Thread, unter ctx_lock): Neuzeichnungen desselben Ticks mit je eigenem Korn. Bilder mit
 * GPU-Zwischenspeicher: nur Kopie auf der GPU (fairer Anteil bis die Liste aus der Historie faellt); sonst Kopie in den
 * Staging-Ring und Rueckholen mit GG_RING-1 Bildern Abstand, am Teilende alle. SB_GG_OK bzw. Fehler. */
static int gg_part(gg_job_t *j)
{
    LARGE_INTEGER q0, q1, qf;
    unsigned left = 0, quota, done = 0;
    int err = SB_GG_OK;
    QueryPerformanceCounter(&q0);
    QueryPerformanceFrequency(&qf);
    if (j->k > 0 && !sb_interp_hist_has(j->ser, &left)) { return SB_GG_E_LOST; }
    quota = j->k > 0 ? (j->n - j->k + left) / (left + 1u) : 1u; /* fairer Anteil bis die Liste herausfaellt */
    while (j->k < j->n) {
        sb_pl_info_t inf;
        ID3D11Resource *img, *src;
        unsigned k = j->k;
        sb_interp_grain_gif(k); /* Bild 0 ohne Versatz = das Tick-Bild */
        img = k == 0 ? sb_interp_pause_render(&inf) : sb_interp_pause_render_ser(j->ser, &inf);
        if (!img) { err = k == 0 ? SB_GG_E_NOREC : SB_GG_E_LOST; break; }
        if (k == 0) { /* Liste fest; fairer Anteil wie unten */
            j->ser = inf.ser;
            sb_interp_hist_has(j->ser, &left);
            quota = (j->n + left) / (left + 1u);
        }
        if (k == 1u) {
            j->hits = sb_interp_grain_gif_hits();
            if (!j->hits) {
                unsigned ng, nm;
                sb_interp_grain_census(&ng, &nm);
                HLOG_I("GRAINGIF: kein Korn-Draw in der Neuzeichnung (Tick ser=%u ops=%u: Korn-Stufen %u, Monitor-Effekt-Draws %u, "
                       "monitor_fx=%d monitor_grain=%d)", inf.ser, inf.nops, ng, nm, g_cfg.monitor_fx, g_cfg.monitor_grain);
                err = SB_GG_E_NOGRAIN;
                break;
            }
        }
        src = img;
        if (g_cfg.photo_fx) { /* W559: wie gezeigt (die Liste ist das Bild VOR der Endbild-Nachbearbeitung) */
            ID3D11Resource *pc = sb_render_post_copy(img);
            if (pc) { src = pc; j->fx = 1; }
        }
        if (k == 0) {
            err = gg_setup(j, src);
            if (err != SB_GG_OK) { break; }
        }
        if (k < j->nslot && !j->slot[k]) { /* GPU-Zwischenspeicher (DEFAULT, nur Kopierziel) */
            D3D11_TEXTURE2D_DESC sd = j->td;
            sd.Usage = D3D11_USAGE_DEFAULT;
            sd.CPUAccessFlags = 0;
            if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &sd, NULL, &j->slot[k]))) { /* VRAM knapp: ab hier direkt */
                j->slot[k] = NULL;
                HLOG_I("GRAINGIF: GPU-Zwischenspeicher bei Bild %u/%u voll - Rest direkt", k + 1u, j->n);
                j->nslot = j->nrd = k;
            }
        }
        if (k < j->nslot) {
            gg_copy_box(j, j->slot[k], src);
        } else {
            gg_copy_box(j, j->stg[k % GG_RING], src);
        }
        j->k = k + 1u;
        done++;
        if (j->k > j->nslot && j->k - j->nrd >= GG_RING) { /* Ring voll: aeltestes Bild holen (die GPU ist damit laengst fertig) */
            if (gg_read(j, j->stg[j->nrd % GG_RING], j->nrd, 0) != 1) { err = SB_GG_E_FAIL; break; }
            j->nrd++;
        }
        QueryPerformanceCounter(&q1);
        if (done >= quota && (j->k <= j->nslot || (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)qf.QuadPart >= GG_CHUNK_MS)) {
            break; /* mit Zwischenspeicher genau der Anteil (GPU-Last verteilt), sonst bis GG_CHUNK_MS */
        }
    }
    sb_interp_grain_gif(0);
    while (err == SB_GG_OK && j->nrd < j->k) { /* Teilende: Rest des Rings holen (wird im naechsten Teil neu belegt) */
        if (gg_read(j, j->stg[j->nrd % GG_RING], j->nrd, 0) != 1) { err = SB_GG_E_FAIL; break; }
        j->nrd++;
    }
    QueryPerformanceCounter(&q1);
    {
        double ms = gg_ms(q0, q1);
        j->ms_cap += ms;
        if (ms > j->ms_max) { j->ms_max = ms; }
        j->parts++;
        if (g_cfg.photo_diag) { HLOG_I("GRAINGIF: Teil %u: Bilder bis %u/%u, %.1f ms (Liste noch %u Swaps)", j->parts, j->k, j->n, ms, left); }
    }
    return err;
}

/* Rueckholen aus dem GPU-Zwischenspeicher (Spiel-Thread, unter ctx_lock, ein Present): Kopien in den Staging-Ring
 * vorausschicken, fertige ohne Warten (DO_NOT_WAIT) lesen, bis GG_READ_MS um ist. SB_GG_OK bzw. Fehler. */
static int gg_readback(gg_job_t *j)
{
    LARGE_INTEGER q0, q1;
    int err = SB_GG_OK;
    unsigned got = 0;
    QueryPerformanceCounter(&q0);
    for (;;) {
        int r;
        while (j->rb_iss < j->nslot && j->rb_iss - j->rb_done < GG_RING) { /* vorausschicken */
            ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)j->stg[j->rb_iss % GG_RING], (ID3D11Resource *)j->slot[j->rb_iss]);
            j->rb_iss++;
        }
        if (j->rb_done >= j->nslot) { break; }
        r = gg_read(j, j->stg[j->rb_done % GG_RING], j->rb_done, got > 0 || j->rb_idle < 8u); /* ohne Warten; nach 8 leeren Presents einmal warten */
        if (r < 0) { break; }
        if (r == 0) { err = SB_GG_E_FAIL; break; }
        ID3D11Texture2D_Release(j->slot[j->rb_done]); /* VRAM gleich frei */
        j->slot[j->rb_done] = NULL;
        j->rb_done++;
        got++;
        QueryPerformanceCounter(&q1);
        if (gg_ms(q0, q1) >= GG_READ_MS) { break; }
    }
    j->rb_idle = got ? 0u : j->rb_idle + 1u;
    QueryPerformanceCounter(&q1);
    {
        double ms = gg_ms(q0, q1);
        j->ms_cap += ms;
        if (ms > j->ms_max) { j->ms_max = ms; }
        j->reads++;
        if (g_cfg.photo_diag && (j->reads <= 3u || j->rb_done >= j->nslot)) {
            HLOG_I("GRAINGIF: Rueckholen %u: %u Bilder, bis %u/%u, %.1f ms", j->reads, got, j->rb_done, j->nslot, ms);
        }
    }
    return err;
}

static void gg_end(int err)
{
    gg_job_t *j = gg_job;
    HANDLE th;
    gg_job = NULL;
    if (gg_rec1) { sb_interp_rec1_free(); gg_rec1 = 0; }
    if (j) { gg_job_d3d_free(j); }
    if (err != SB_GG_OK) {
        gg_job_free(j);
        gg_st = GG_IDLE;
        gg_fail(err, err == SB_GG_E_NOREC ? "keine Tick-Liste" : err == SB_GG_E_NOGRAIN ? "kein Monitor-Korn im Bild"
                     : err == SB_GG_E_MEM ? "kein Speicher fuer die Bilder" : err == SB_GG_E_LOST ? "Tick-Liste waehrend der Aufnahme verloren"
                     : "Grafik");
        return;
    }
    HLOG_I("GRAINGIF: %u Bilder neu gezeichnet (Spielbild %ux%u, Ausschnitt %u,%u %ux%u -> %ux%u, Korn-Draws je Bild %u, "
           "Nachbearbeitung %s; Zeichnen %u Teile, Rueckholen %u Presents, GPU-Zwischenspeicher %u Bilder/%u MB; Spiel-Thread %.0f ms "
           "(davon Map %.0f ms, Verkleinern %.0f ms), laengster Present %.0f ms)", j->n, j->sw, j->sh, j->bx, j->by, j->bw, j->bh,
           j->w, j->h, j->hits, j->fx ? "wie gezeigt" : "keine", j->parts, j->reads, j->nslot, j->vram_mb, j->ms_cap, j->ms_map,
           j->ms_down, j->ms_max);
    if (!sb_photo_new_file("gif", j->name, sizeof j->name, j->path, 800)) {
        gg_job_free(j);
        gg_st = GG_IDLE;
        gg_fail(SB_GG_E_FAIL, "kein Fotoordner");
        return;
    }
    gg_st = GG_ENC;
    InterlockedExchange(&gg_thr_done, 0);
    th = CreateThread(NULL, 0, gg_thread, j, 0, NULL);
    if (!th) {
        gg_job_free(j);
        gg_st = GG_IDLE;
        gg_fail(SB_GG_E_FAIL, "kein Thread");
        return;
    }
    SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL);
    CloseHandle(th);
}

/* Aufnahme beginnen bzw. fortsetzen (ein Teil je Present: zeichnen, danach zurueckholen). */
static void gg_run(void)
{
    int err;
    if (!gg_job) {
        int secs = g_cfg.grain_gif_secs;
        gg_job = (gg_job_t *)calloc(1, sizeof *gg_job);
        if (!gg_job) { gg_end(SB_GG_E_MEM); return; }
        if (secs < 1) { secs = 1; }
        if (secs > (int)SB_GG_SECS_MAX) { secs = (int)SB_GG_SECS_MAX; }
        gg_job->n = SB_GG_FRAMES * (unsigned)secs;
        gg_st = GG_CAP;
    }
    sb_ctx_enter();
    if (gg_st == GG_CAP) {
        err = gg_part(gg_job);
        if (err == SB_GG_OK && gg_job->k >= gg_job->n) {
            if (gg_rec1) { sb_interp_rec1_free(); gg_rec1 = 0; } /* Tick-Liste nicht mehr noetig */
            gg_st = GG_READ;
        }
    } else {
        err = gg_readback(gg_job);
    }
    sb_ctx_leave();
    if (err != SB_GG_OK || (gg_st == GG_READ && gg_job->rb_done >= gg_job->nslot)) { gg_end(err); }
}

void sb_ggif_request(const char *why)
{
    if (InterlockedCompareExchange(&gg_busy, 1, 0) != 0) {
        HLOG_I("GRAINGIF: Druck ignoriert (Aufnahme laeuft)");
        return;
    }
    InterlockedExchange(&gg_req, 1);
    HLOG_I("GRAINGIF: angefordert (%s, f=%u)", why ? why : "", g_present_no);
}

void sb_ggif_tick(int paused)
{
    if (gg_st == GG_ENC && InterlockedExchange(&gg_thr_done, 0)) { gg_st = GG_IDLE; } /* Thread fertig */
    if (gg_st == GG_CAP || gg_st == GG_READ) { /* W871: naechster Teil (derselbe Tick, live und in der Pause) bzw. Rueckholen */
        if (!g_dev || !g_ctx || g_cfg.vr_enable) { gg_end(SB_GG_E_LOST); return; }
        gg_run();
        return;
    }
    if (gg_st == GG_IDLE && InterlockedExchange(&gg_req, 0)) {
        if (!g_dev || !g_ctx) { gg_fail(SB_GG_E_FAIL, "keine Grafik"); return; }
        if (g_cfg.vr_enable) { gg_fail(SB_GG_E_VR, "VR-Betrieb"); return; }
        if (sb_render_offscreen()) { gg_run(); return; } /* FPS-INTERP: Liste des juengsten Ticks liegt vor (auch in der Pause) */
        if (paused) { gg_fail(SB_GG_E_NOREC, "Pause ohne FPS-INTERP (keine Tick-Liste)"); return; }
        sb_interp_rec1_request(); /* ISSUE-PHOTO-Weg: zwei Ticks aufzeichnen, das Spiel laeuft weiter */
        gg_rec1 = 1;
        gg_t0 = GetTickCount64();
        gg_st = GG_REC;
        HLOG_I("GRAINGIF: ohne FPS-INTERP - Tick-Aufzeichnung bei Bedarf angefordert (f=%u)", g_present_no);
        return;
    }
    if (gg_st == GG_REC) {
        int s = sb_interp_rec1_state();
        if (s == SB_REC1_READY) {
            gg_run();
        } else if (s == SB_REC1_FAIL || s == SB_REC1_NONE || paused || GetTickCount64() - gg_t0 > 3000u) {
            HLOG_I("GRAINGIF: Aufzeichnung bei Bedarf %s (Zustand %d)", paused ? "durch Pause abgebrochen" : "nicht moeglich", s);
            sb_interp_rec1_free();
            gg_rec1 = 0;
            gg_st = GG_IDLE;
            gg_fail(SB_GG_E_NOREC, "keine Tick-Liste (ausserhalb der Mission?)");
        }
    }
}

int sb_ggif_result(sb_ggif_res_t *r)
{
    if (!InterlockedExchange(&gg_done, 0)) { return 0; }
    if (r) { *r = gg_res; }
    return 1;
}
