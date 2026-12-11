/* sb_grain_gif.c - W756 GRAIN-GIF (GitHub #228): Bild als 1-Sekunden-GIF mit laufendem Monitor-Korn.
 * Beschreibung s. sb_grain_gif.h; Kodierung sb_gif.c; Korn-Regel render_interp_grain.h (ip_grain_d_gif). */
#include "render_int.h"
#include "sb_grain_gif.h"
#include "sb_gif.h"
#include "sb_photo.h"
#include <stdio.h>
#include <stdlib.h>

int sb_render_offscreen(void);                              /* d3d11_render.c: 1 = FPS-INTERP-Offscreen-BB */
ID3D11Resource *sb_render_post_copy(ID3D11Resource *src);   /* d3d11_render.c (W559): Kopie mit Nachbearbeitung */

enum { GG_IDLE, GG_REC, GG_ENC };
static volatile LONG gg_req;    /* Anforderung */
static volatile LONG gg_busy;   /* Anforderung bis Ergebnis */
static volatile LONG gg_done;   /* Ergebnis liegt bereit */
static volatile LONG gg_thr_done; /* Kodier-Thread fertig (Spiel-Thread setzt GG_ENC -> GG_IDLE) */
static int gg_st;               /* GG_* (Spiel-Thread) */
static int gg_rec1;             /* Aufzeichnung bei Bedarf angefordert (freigeben) */
static ULONGLONG gg_t0;
static sb_ggif_res_t gg_res;

typedef struct {
    unsigned char *frame[SB_GG_FRAMES]; /* RGB24 w x h */
    unsigned w, h, n;
    wchar_t path[800];
    char name[160];
    double ms_cap;
} gg_job_t;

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

static void gg_job_free(gg_job_t *j)
{
    unsigned k;
    if (!j) { return; }
    for (k = 0; k < SB_GG_FRAMES; k++) { free(j->frame[k]); }
    free(j);
}

static DWORD WINAPI gg_thread(LPVOID arg)
{
    gg_job_t *j = (gg_job_t *)arg;
    sb_gif_buf_t b;
    sb_ggif_res_t r;
    LARGE_INTEGER q0, q1;
    FILE *f = NULL;
    int ok;
    memset(&r, 0, sizeof r);
    QueryPerformanceCounter(&q0);
    ok = sb_gif_encode((const unsigned char *const *)j->frame, j->n, j->w, j->h, SB_GG_DELAY_CS, &b);
    if (ok) {
        ok = _wfopen_s(&f, j->path, L"wb") == 0 && f;
        if (ok) {
            ok = fwrite(b.data, 1, b.len, f) == b.len;
            ok = (fclose(f) == 0) && ok;
            if (!ok) { DeleteFileW(j->path); }
        }
    }
    QueryPerformanceCounter(&q1);
    r.ok = ok;
    r.err = ok ? SB_GG_OK : SB_GG_E_FAIL;
    strcpy_s(r.name, sizeof r.name, j->name);
    r.w = j->w;
    r.h = j->h;
    r.frames = j->n;
    r.kb = ok ? (unsigned)((b.len + 1023u) / 1024u) : 0u;
    r.ms_cap = j->ms_cap;
    r.ms_enc = gg_ms(q0, q1);
    if (ok) { /* ohne Ordner (Pfad koennte den Nutzernamen enthalten) */
        HLOG_I("GRAINGIF: gespeichert %s (%ux%u, %u Bilder x %u ms, Schleife, %u KB, Aufnahme %.0f ms, Kodierung %.0f ms)", r.name,
               r.w, r.h, r.frames, SB_GG_DELAY_CS * 10u, r.kb, r.ms_cap, r.ms_enc);
    } else {
        HLOG_W("GRAINGIF: Kodierung/Datei fehlgeschlagen (%s, %ux%u)", r.name, r.w, r.h);
    }
    sb_gif_free(&b);
    gg_job_free(j);
    InterlockedExchange(&gg_thr_done, 1); /* vor gg_finish: eine neue Anforderung findet GG_IDLE */
    gg_finish(&r);
    return 0;
}

/* SB_GG_FRAMES Neuzeichnungen des juengsten Ticks mit je eigenem Korn -> j->frame (unter ctx_lock). SB_GG_OK bzw. Fehler. */
static int gg_capture(gg_job_t *j, unsigned *hits)
{
    ID3D11Texture2D *stg = NULL;
    D3D11_TEXTURE2D_DESC td;
    unsigned bx = 0, by = 0, bw = 0, bh = 0, k;
    int err = SB_GG_OK, fx = 0;
    *hits = 0;
    memset(&td, 0, sizeof td);
    for (k = 0; k < SB_GG_FRAMES && err == SB_GG_OK; k++) {
        sb_pl_info_t inf;
        ID3D11Resource *img, *src;
        D3D11_MAPPED_SUBRESOURCE m;
        sb_interp_grain_gif(k); /* Bild 0 ohne Versatz = das Tick-Bild */
        img = sb_interp_pause_render(&inf);
        if (!img) { err = SB_GG_E_NOREC; break; }
        if (k == 1u) {
            *hits = sb_interp_grain_gif_hits();
            if (!*hits) {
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
            if (pc) { src = pc; fx = 1; }
        }
        if (!stg) {
            ID3D11Texture2D_GetDesc((ID3D11Texture2D *)src, &td);
            if (td.Format != DXGI_FORMAT_R8G8B8A8_UNORM && td.Format != DXGI_FORMAT_B8G8R8A8_UNORM &&
                td.Format != DXGI_FORMAT_B8G8R8X8_UNORM) {
                HLOG_W("GRAINGIF: Bildformat %d nicht unterstuetzt", (int)td.Format);
                err = SB_GG_E_FAIL;
                break;
            }
            sb_photo_frame_box(td.Width, td.Height, &bx, &by, &bw, &bh);
            sb_gif_fit(bw, bh, SB_GG_MAXW, SB_GG_MAXH, &j->w, &j->h);
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.SampleDesc.Count = 1;
            td.SampleDesc.Quality = 0;
            td.Usage = D3D11_USAGE_STAGING;
            td.BindFlags = 0;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            td.MiscFlags = 0;
            if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &stg))) { stg = NULL; err = SB_GG_E_FAIL; break; }
        }
        j->frame[k] = (unsigned char *)malloc((size_t)j->w * j->h * 3u);
        if (!j->frame[k]) { err = SB_GG_E_FAIL; break; }
        ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)stg, src);
        if (FAILED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)stg, 0, D3D11_MAP_READ, 0, &m))) { err = SB_GG_E_FAIL; break; }
        sb_gif_downscale32((const unsigned char *)m.pData, m.RowPitch, td.Format != DXGI_FORMAT_R8G8B8A8_UNORM, bx, by, bw, bh,
                           j->frame[k], j->w, j->h);
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)stg, 0);
        j->n = k + 1u;
    }
    sb_interp_grain_gif(0);
    if (stg) { ID3D11Texture2D_Release(stg); }
    if (err == SB_GG_OK) {
        HLOG_I("GRAINGIF: %u Bilder neu gezeichnet (Spielbild %ux%u, Ausschnitt %u,%u %ux%u -> %ux%u, Korn-Draws je Bild %u, "
               "Nachbearbeitung %s)", j->n, td.Width, td.Height, bx, by, bw, bh, j->w, j->h, *hits, fx ? "wie gezeigt" : "keine");
    }
    return err;
}

static void gg_run(void)
{
    gg_job_t *j = (gg_job_t *)calloc(1, sizeof *j);
    LARGE_INTEGER q0, q1;
    unsigned hits = 0;
    int err;
    HANDLE th;
    if (!j) { gg_fail(SB_GG_E_FAIL, "kein Speicher"); return; }
    QueryPerformanceCounter(&q0);
    sb_ctx_enter();
    err = gg_capture(j, &hits);
    sb_ctx_leave();
    QueryPerformanceCounter(&q1);
    j->ms_cap = gg_ms(q0, q1);
    if (gg_rec1) { sb_interp_rec1_free(); gg_rec1 = 0; }
    if (err != SB_GG_OK) {
        gg_job_free(j);
        gg_st = GG_IDLE;
        gg_fail(err, err == SB_GG_E_NOREC ? "keine Tick-Liste" : err == SB_GG_E_NOGRAIN ? "kein Monitor-Korn im Bild" : "Grafik/Speicher");
        return;
    }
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

void sb_ggif_request(const char *why)
{
    if (InterlockedCompareExchange(&gg_busy, 1, 0) != 0) {
        HLOG_I("GRAINGIF: Druck ignoriert (Aufnahme laeuft)");
        return;
    }
    InterlockedExchange(&gg_req, 1);
    HLOG_I("GRAINGIF: angefordert (%s, f=%u)", why ? why : "", g_present_no);
}

int sb_ggif_busy(void)
{
    return gg_busy != 0;
}

void sb_ggif_tick(int paused)
{
    if (gg_st == GG_ENC && InterlockedExchange(&gg_thr_done, 0)) { gg_st = GG_IDLE; } /* Thread fertig */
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
            gg_st = GG_IDLE;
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
