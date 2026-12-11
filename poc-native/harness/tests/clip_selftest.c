/* W210: offscreen synthetic capture test, no game, window or desktop capture. */
#include "render_int.h"
#include "render_clip.h"
#include "render_vabudget.h"
#include <stdarg.h>
#include <stdlib.h>
#include <math.h>
ID3D11Device *g_dev;
ID3D11DeviceContext *g_ctx;
unsigned g_bb_w = 1920, g_bb_h = 1080;
hcfg_t g_cfg;
volatile LONG g_sb_paused;
int sb_ovl_open(void) { return 0; }
long sb_render_device_reason(void) { return g_dev ? (long)ID3D11Device_GetDeviceRemovedReason(g_dev) : -1; } /* W516 */
static unsigned t_new, t_rep, t_dup, t_back; static int t_seen; /* W551: Zeile "CLIP: Takt" */
static unsigned t_thr; static long t_thr_hr = -1; /* W817: Zeile "CLIP: Kodierer-Threads" */
void hlog_msg(int level, const char *fmt, ...) {
    char b[512]; va_list ap; (void)level; va_start(ap,fmt); vsnprintf(b,sizeof b,fmt,ap); va_end(ap); puts(b);
    if (sscanf_s(b,"CLIP: Takt neu=%u wiederholt=%u doppelt=%u rueck=%u",&t_new,&t_rep,&t_dup,&t_back)==4) t_seen=1;
    if (sscanf_s(b,"CLIP: Kodierer-Threads %u (Parameter gesetzt, hr=0x%lX",&t_thr,(unsigned long *)&t_thr_hr)==2) {}
}
int main(int argc, char **argv)
{
    ID3D11Texture2D *tex = NULL; ID3D11RenderTargetView *rtv = NULL;
    D3D11_TEXTURE2D_DESC td = {0}; D3D_FEATURE_LEVEL fl;
    ULONGLONG start; unsigned bytes=0,w=0,h=0; int result=0;
    int resize_test=argc>4 && strcmp(argv[4],"resize")==0, resized=0;
    int cadence_test=argc>4 && strcmp(argv[4],"cadence")==0; /* W551: Saegezahn im Rot-Kanal (32 je Clipbild) */
    LONGLONG cad_fps=argc>5 ? _atoi64(argv[5]) : 120; /* W551: Quellbilder/s (Standard 120, z. B. 500 = ungebremst) */
    LARGE_INTEGER qf, q0, qn;
    if (cad_fps < 1 || cad_fps > 2000) cad_fps = 120;
    const char *dir = argc>1 ? argv[1] : "clip-selftest";
    CreateDirectoryA(dir,NULL);
    if (argc>3) { g_bb_w=(unsigned)atoi(argv[2]); g_bb_h=(unsigned)atoi(argv[3]); }
    strcpy_s(g_cfg.overlay_test,sizeof g_cfg.overlay_test,"selftest");
    if(FAILED(D3D11CreateDevice(NULL,D3D_DRIVER_TYPE_HARDWARE,NULL,0,NULL,0,D3D11_SDK_VERSION,&g_dev,&fl,&g_ctx))) return 1;
    td.Width=g_bb_w; td.Height=g_bb_h; td.MipLevels=td.ArraySize=1;
    td.Format=DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count=1;
    td.BindFlags=D3D11_BIND_RENDER_TARGET;
    if(FAILED(ID3D11Device_CreateTexture2D(g_dev,&td,NULL,&tex)) ||
       FAILED(ID3D11Device_CreateRenderTargetView(g_dev,(ID3D11Resource *)tex,NULL,&rtv))) return 2;
    { /* W817 ISSUE-248: Clip nur mit Adressraum fuer Bedarf + Untergrenze (Regel an der Grenze, dann im Ablauf) */
        const unsigned long long MB = 1024ull * 1024ull;
        if (!sb_vab_clip_ok((SB_VAB_CLIP_MB + 768ull) * MB, 768u) || sb_vab_clip_ok((SB_VAB_CLIP_MB + 768ull) * MB - 1u, 768u) ||
            !sb_vab_clip_ok(0, 0)) { puts("SELFTEST W817 FAIL Regel"); return 10; }
#if defined(_M_IX86)
        g_cfg.ip_va_floor_mb = 4095; /* 32-Bit: nie genug frei -> kein Clip, Grund lowmem, nichts aktiv */
        if (sb_clip_start(dir) || !sb_clip_lowmem() || sb_clip_active()) { puts("SELFTEST W817 FAIL Sperre"); return 11; }
#endif
        g_cfg.ip_va_floor_mb = 768; /* Standard: Testprozess hat genug frei */
        puts("SELFTEST W817 Adressraum-Regel Clip OK");
    }
    if(!sb_clip_start(dir)) return 3;
    if(sb_clip_lowmem()) return 12;
    if(sb_clip_start(dir)) return 5; /* no concurrent recording */
    start=GetTickCount64();
    QueryPerformanceFrequency(&qf); QueryPerformanceCounter(&q0);
    while(GetTickCount64()-start < 30000 && !result) {
        float t=(float)(GetTickCount64()-start)/5000.0f;
        float color[4]={t,0.25f,1.0f-t,1};
        if (cadence_test) {
            double el;
            QueryPerformanceCounter(&qn);
            el=(double)(qn.QuadPart-q0.QuadPart)/(double)qf.QuadPart;
            color[0]=(float)(fmod(el*30.0*32.0,256.0)/255.0); color[1]=0.5f; color[2]=0.5f;
        }
        if (resize_test && !resized && t>0.2f) {
            ID3D11RenderTargetView_Release(rtv); ID3D11Texture2D_Release(tex);
            td.Width/=2;
            if(FAILED(ID3D11Device_CreateTexture2D(g_dev,&td,NULL,&tex)) ||
               FAILED(ID3D11Device_CreateRenderTargetView(g_dev,(ID3D11Resource *)tex,NULL,&rtv))) return 6;
            resized=1;
        }
        ID3D11DeviceContext_ClearRenderTargetView(g_ctx,rtv,color);
        sb_clip_frame(rtv);
        /* Stand-in for REC/F2 drawn after capture: must never reach the file. */
        { float marker[4]={1,0,1,1}; ID3D11DeviceContext_ClearRenderTargetView(g_ctx,rtv,marker); }
        ID3D11DeviceContext_Flush(g_ctx);
        result=sb_clip_poll(&bytes,&w,&h);
        if (cadence_test) { /* W551: cad_fps (Standard 120) Bilder/s nach QPC wie das Spiel mit interp_fps=120 (Sleep(8) ~ 64/s) */
            LONGLONG nx;
            QueryPerformanceCounter(&qn);
            nx=q0.QuadPart+((qn.QuadPart-q0.QuadPart)*cad_fps/qf.QuadPart+1)*qf.QuadPart/cad_fps;
            do { SwitchToThread(); QueryPerformanceCounter(&qn); } while (qn.QuadPart<nx);
        } else {
            Sleep(8);
        }
    }
    printf("SELFTEST result=%d bytes=%u size=%ux%u active=%d\n",result,bytes,w,h,sb_clip_active());
    ID3D11RenderTargetView_Release(rtv); ID3D11Texture2D_Release(tex);
    ID3D11DeviceContext_Release(g_ctx); ID3D11Device_Release(g_dev);
    printf("SELFTEST takt seen=%d neu=%u wiederholt=%u doppelt=%u rueck=%u\n",t_seen,t_new,t_rep,t_dup,t_back);
    printf("SELFTEST W817 Kodierer-Threads %u hr=0x%08lX\n",t_thr,(unsigned long)t_thr_hr);
    if (resize_test) return result==-1 && bytes==0 && !sb_clip_active() ? 0 : 7;
    if (!t_seen || t_dup || t_back) return 8; /* W551: je Fach hoechstens eine Aufnahme, nie ein Fach zurueck */
    if (cadence_test && t_new < 140) return 9; /* ~64-120 Bilder/s Quelle -> (fast) jedes der 150 Faecher frisch */
    if (result == 1 && (t_thr != 2u || t_thr_hr != 0)) return 13; /* W817: MP4 nur mit gesetztem Thread-Parameter */
    return result>0 && bytes>0 && bytes<9500000 && w<=1280 && h<=720 && !sb_clip_active() ? 0 : 4;
}
