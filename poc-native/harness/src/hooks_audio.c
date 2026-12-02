/* hooks_audio.c - XDK-Hooks: DirectSound (Fake-Pfad audio=0, DS-Wrapper,
 * HLE-Slots DSa_* -> audio_out, ds_audio_install).
 * W68 SPLIT: 1:1 aus xdk_hooks.c verschoben. */
#include "hooks_int.h"

/* IDirectSound_CreateSoundStream (0x221658, 4 Args, RET 0x10). M1: kein
 * Audio (MCP-Audio-HW fehlt) -> S_OK + Fake-Stream (stumm). E_FAIL+NULL geht
 * nicht: Spiel ruft Stop(NULL) ohne Pruefung (Fault [0+0x20] @0x21E7F1).
 * (Arg2 [ESP+8] = ppStream (LEA, Caller-Stack).) */
u32 __stdcall hook_DS_CreateSoundStream(u32 a1, u32 ppStream, u32 a3,
                                               u32 a4)
{
    static u32 calls;
    (void)a1;
    (void)a3;
    (void)a4;
    if (ppStream) {
        *(u32 *)(uintptr_t)ppStream = (u32)(uintptr_t)g_fake_stream;
    }
    if (hlog_throttle(&calls)) {
        HLOG_T("DSB CreateSoundStream -> S_OK (Fake, stumm)");
    }
    return 0; /* S_OK */
}

/* CDirectSoundBuffer_Stop (0x21E7C5, 1 Arg, RET 4). M1: S_OK (stumm). */
u32 __stdcall hook_DS_BufferStop(u32 buf)
{
    static u32 calls;
    (void)buf;
    if (hlog_throttle(&calls)) {
        HLOG_T("DSB BufferStop -> S_OK (stumm)");
    }
    return 0; /* S_OK */
}

/* CDirectSoundBuffer_GetStatus (0x21E86D, 2 Args, RET 8). M1: S_OK +
 * Status=0 (STOPPED, stumm). */
u32 __stdcall hook_DS_BufferGetStatus(u32 buf, u32 pStatus)
{
    static u32 calls;
    extern unsigned g_present_no;
    (void)buf;
    /* BIKFIX-AUS: verzoerrt Timing (Load-Loop). */
    if (pStatus) {
        *(u32 *)(uintptr_t)pStatus = 0;
    }
    if (hlog_throttle(&calls)) {
        HLOG_T("DSB BufferGetStatus -> S_OK");
    }
    return 0; /* S_OK */
}

/* FUN_00106E30: DS-Wrapper (thiscall, 2 Args, RET 8) -> SetI3DL2Source.
 * Faultet bei NULL-this ([ECX+4]). M1: S_OK (stumm). */
u32 __stdcall hook_DS_Wrapper106E30(u32 a1, u32 a2)
{
    static u32 calls;
    (void)a1;
    (void)a2;
    if (hlog_throttle(&calls)) {
        HLOG_T("DSB Wrapper106E30 -> S_OK (stumm)");
    }
    return 0; /* S_OK */
}

/* FUN_001066C0: DS-Setter (thiscall, 2 Args, RET 8): [ECX+0x3C]=ARG1.
 * Faultet bei NULL-this. M1: S_OK (stumm). */
u32 __stdcall hook_DS_Wrapper1066C0(u32 a1, u32 a2)
{
    static u32 calls;
    (void)a1;
    (void)a2;
    if (hlog_throttle(&calls)) {
        HLOG_T("DSB Wrapper1066C0 -> S_OK (stumm)");
    }
    return 0; /* S_OK */
}

/* DS-Wrapper-RET-N (0x106xxx, vermessen 2026-10-28, fuer Bedarfs-Hooks):
 * 1065B0:RET4 106710:RET10 106750:RET10 106790:RET8 1067B0:RET8
 * 106810:RET8 106850:RET8 1068B0:RET4 106DE0:RET10 106FA0:TAILCALL. */

/* FUN_00106E00: DS-Setter+Call (thiscall, 2 Args, RET 8): [ECX+0x40]=ARG1,
 * dann CALL 0x2208C6. Faultet bei NULL-this. M1: S_OK (stumm). */
u32 __stdcall hook_DS_Wrapper106E00(u32 a1, u32 a2)
{
    static u32 calls;
    (void)a1;
    (void)a2;
    if (hlog_throttle(&calls)) {
        HLOG_T("DSB Wrapper106E00 -> S_OK (stumm)");
    }
    return 0; /* S_OK */
}

/* Wrapper106DE0 (0x106DE0, ECX-this + 4 Args, RET 0x10): ruft
 * 0x2209C7 mit [this+4] als Arg1. Mission ruft mit this=NULL
 * (kein DSound-Geraet) -> Fault [0+4]. M2b: S_OK (stumm). */
u32 __stdcall hook_DS_Wrapper106DE0(u32 a1, u32 a2, u32 a3,
                                           u32 a4)
{
    static u32 calls;
    (void)a1;
    (void)a2;
    (void)a3;
    (void)a4;
    if (hlog_throttle(&calls)) {
        HLOG_T("DS Wrapper106DE0 -> S_OK (stumm)");
    }
    return 0;
}

/* CDirectSound_SetI3DL2Listener (0x220EAE, 3 Args, RET 0xC). M1: S_OK. */
u32 __stdcall hook_DS_SetI3DL2Listener(u32 a1, u32 a2, u32 a3)
{
    static u32 calls;
    if (hlog_throttle(&calls)) {
        HLOG_T("DSB SetI3DL2Listener -> S_OK (stumm)");
    }
    if (g_cfg.audio_level_diag) { /* DIAG(W300 M1-START-SFX): angeforderter Hall-Raum (DSI3DL2LISTENER) */
        static u32 last[12], nlog;
        u32 d[12];
        int ok = 0;
        __try { memcpy(d, (const void *)(uintptr_t)a2, sizeof d); ok = 1; }
        __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; }
        if (ok && memcmp(d, last, sizeof d) != 0 && nlog < 64u) {
            nlog++;
            memcpy(last, d, sizeof d);
            HLOG_I("DIAG(I3DL2L) this=0x%X apply=%u room=%d roomhf=%d rolloff=%.2f decay=%.2f hfratio=%.2f "
                   "refl=%d refldelay=%.3f reverb=%d revdelay=%.3f diff=%.1f dens=%.1f hfref=%.0f",
                   a1, a3, (int)d[0], (int)d[1], *(float *)&d[2], *(float *)&d[3], *(float *)&d[4],
                   (int)d[5], *(float *)&d[6], (int)d[7], *(float *)&d[8], *(float *)&d[9],
                   *(float *)&d[10], *(float *)&d[11]);
        }
    }
    return 0; /* S_OK */
}

/* DSound-intern (0x21E58C, 2 Args, RET 8): Voice/Buffer-Fortschritt
 * ([EDX+0x10]-Objekt, Zähler +0x1C/+0x20). Caller reicht NULL durch
 * (kein echtes Audio) -> [0+0x10]-Crash. M1: NULL -> 0 (stumm);
 * non-NULL ebenfalls 0 + WARN (Fall bisher nicht beobachtet). */
u32 __stdcall hook_DS_21E58C(u32 a1, u32 a2)
{
    static u32 calls, warned;
    (void)a2;
    if (a1 && !warned) {
        warned = 1;
        HLOG_W("DS 21E58C: non-NULL a1=0x%X (unerwartet, -> 0)", a1);
    }
    if (hlog_throttle(&calls)) {
        HLOG_T("DS 21E58C(a1=0x%X) -> 0", a1);
    }
    return 0;
}

/* A7 (W4): DirectSound-HLE-Hooks. Nur installiert wenn [audio] audio=1
 * (sonst laufen die alten Stubs/Originale wie bisher). Alle Signaturen per
 * RET-N vermessen (s. BERICHT W4). Fremd-/NULL-this -> S_OK, nie Crash. */
#define dsa_ret() ((u32)(uintptr_t)_ReturnAddress())
static void dsapi_vals(const char *what, au32 obj, au32 ret, const au32 *d, unsigned n); /* W348 DIAG(DSVAL) */
static void dsapi_rd(au32 p, au32 *d, unsigned n);

/* Generische Accept-Hooks pro argc (Setter etc.): Stimme/DS-Objekt prüfen. */
static u32 __stdcall hook_DSa_A4(u32 v)
{
    static u32 w;
    if (v && !audio_is_voice(v) && !audio_is_ds(v) && hlog_throttle(&w))
        HLOG_W("AUDIO fremd-this 0x%X (ret=0x%X)", v, dsa_ret());
    return 0;
}
static u32 __stdcall hook_DSa_A8(u32 v, u32 a)
{
    (void)a;
    return hook_DSa_A4(v);
}

/* W89 DIAG(SFX): Ereignis-Spur (nur bei audio_sfx_diag > 0 aktiv). */
#define SFXD(v, w, a, b, c)                                                  \
    do {                                                                     \
        if (g_cfg.audio_sfx_diag > 0)                                        \
            audio_sfx_evt((v), (w), (a), (b), (c), dsa_ret());               \
    } while (0)
/* W89: 3D-/Filter-Setter mit Spur (sonst wie die generischen Accept-Hooks). */
static u32 __stdcall hook_DSa_BufSetAllParams(u32 v, u32 p, u32 apply)
{
    au32 d[16];
    memset(d, 0, sizeof d);
    if (g_cfg.audio_sfx_diag > 0 && p) {
        __try {
            memcpy(d, (void *)(uintptr_t)p, sizeof d);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        /* DS3DBUFFER: size, pos xyz, vel xyz, cone in/out, orient xyz,
         * outsideVol, minDist, maxDist, mode */
        SFXD(v, "SetAllParams", d[1], d[2], d[3]);
        SFXD(v, "SetAllParams2", d[13], d[14], d[15]);
    }
    (void)apply;
    if (g_cfg.audio_api_diag && p) { /* W348 DIAG(DSVAL): ohne Position (0..3) */
        au32 q[19];
        dsapi_rd(p, q, 19); /* Xbox-DS3DBUFFER: +0x40 Distanz-, +0x44 Rolloff-, +0x48 Dopplerfaktor */
        q[3] = q[0]; /* Groesse statt Position z */
        dsapi_vals("AllParameters(size,vel,cone,min,max,mode,distf,rollf,dopf)", v, dsa_ret(), q + 3, 16);
    }
    if (g_cfg.audio_3d && v && p)
        audio_3d_voice_allparams(v, p);
    return hook_DSa_A4(v);
}
static u32 __stdcall hook_DSa_BufSetPosition3D(u32 v, u32 x, u32 y, u32 z,
                                               u32 apply)
{
    SFXD(v, "SetPosition", x, y, z);
    (void)apply;
    if (g_cfg.audio_3d && v)
        audio_3d_voice_pos(v, x, y, z);
    return hook_DSa_A4(v);
}
/* W89 DS3D: Stream-Distanzen (v, float, apply), Listener-Setter. */
static u32 __stdcall hook_DSa_StrSetMaxDist(u32 v, u32 f, u32 apply)
{
    (void)apply;
    if (g_cfg.audio_3d && v)
        audio_3d_voice_dist(v, 1, f);
    return hook_DSa_A4(v);
}
static u32 __stdcall hook_DSa_StrSetMinDist(u32 v, u32 f, u32 apply)
{
    (void)apply;
    if (g_cfg.audio_3d && v)
        audio_3d_voice_dist(v, 0, f);
    return hook_DSa_A4(v);
}
static u32 __stdcall hook_DSa_DSSetPosition(u32 o, u32 x, u32 y, u32 z, u32 apply)
{
    if (g_cfg.audio_sfx_diag > 0) { /* W89 DIAG(SFXL): Listener-Wechsel */
        static u32 lx, ly, lz, n;
        if ((x != lx || y != ly || z != lz) && n < 3000) {
            float fx, fy, fz;
            memcpy(&fx, &x, 4);
            memcpy(&fy, &y, 4);
            memcpy(&fz, &z, 4);
            n++;
            HLOG_I("DIAG(SFXL) Listener-Pos (%.1f,%.1f,%.1f) apply=%u ret=0x%X",
                   fx, fy, fz, apply, dsa_ret());
            lx = x;
            ly = y;
            lz = z;
        }
    }
    (void)apply;
    if (g_cfg.audio_3d)
        audio_3d_listener_pos(x, y, z);
    return hook_DSa_A4(o);
}
static u32 __stdcall hook_DSa_DSSetOrientation(u32 o, u32 fx, u32 fy, u32 fz,
                                               u32 tx, u32 ty, u32 tz,
                                               u32 apply)
{
    (void)apply;
    if (g_cfg.audio_3d)
        audio_3d_listener_orient(fx, fy, fz, tx, ty, tz);
    return hook_DSa_A4(o);
}
static u32 __stdcall hook_DSa_DSSetRolloff(u32 o, u32 f, u32 apply)
{
    (void)apply;
    if (g_cfg.audio_3d)
        audio_3d_rolloff(f);
    return hook_DSa_A4(o);
}
static u32 __stdcall hook_DSa_BufSetEG(u32 v, u32 p)
{
    SFXD(v, "SetEG", p, 0, 0);
    if (g_cfg.audio_api_diag && p) { /* W348 DIAG(DSVAL) */
        au32 q[10];
        dsapi_rd(p, q, 10);
        dsapi_vals("BufSetEG", v, dsa_ret(), q, 10);
    }
    if (v)
        audio_note_eg(v, p); /* W102 DIAG */
    if (g_cfg.audio_sfx_diag > 0 && p) { /* W89 DIAG(SFXEG): Inhalt je Desc */
        static u32 seen_p[64], seen_h[64], n;
        u32 d[10], h = 0, i;
        memset(d, 0, sizeof d);
        __try {
            memcpy(d, (void *)(uintptr_t)p, sizeof d);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        for (i = 0; i < 10; i++)
            h = h * 31u + d[i];
        for (i = 0; i < n && (seen_p[i] != p || seen_h[i] != h); i++)
            ;
        if (i == n && n < 64) {
            seen_p[n] = p;
            seen_h[n] = h;
            n++;
            /* DSENVELOPEDESC: EG, Mode, Delay, Attack, Hold, Decay, Release,
             * Sustain, PitchScale, FilterCutOff */
            HLOG_I("DIAG(SFXEG) p=0x%X eg=%u mode=%u delay=%u attack=%u hold=%u "
                   "decay=%u release=%u sustain=%u pitch=%d filter=%d ret=0x%X",
                   p, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], (int)d[8],
                   (int)d[9], dsa_ret());
        }
    }
    return hook_DSa_A4(v);
}
static u32 __stdcall hook_DSa_BufSetFilter(u32 v, u32 p)
{
    SFXD(v, "SetFilter", p, 0, 0);
    if (g_cfg.audio_api_diag && p) { /* W348 DIAG(DSVAL) */
        au32 q[6];
        dsapi_rd(p, q, 6);
        dsapi_vals("BufSetFilter", v, dsa_ret(), q, 6);
    }
    if (v && p) /* W102: DSFILTERDESC speichern (Wirkung bei audio_filter=1) */
        audio_set_filter(v, p);
    return hook_DSa_A4(v);
}
/* W102: Stream-SetFilter (0x21F654, v + Desc) und SetEG/SetI3DL2Source
 * (Puffer 0x220A31 / Stream 0x220B3F: v, Params, apply) mit Speicherung. */
static u32 __stdcall hook_DSa_StrSetFilter(u32 v, u32 p)
{
    if (g_cfg.audio_api_diag && p) { /* W348 DIAG(DSVAL) */
        au32 q[6];
        dsapi_rd(p, q, 6);
        dsapi_vals("StrSetFilter", v, dsa_ret(), q, 6);
    }
    if (v && p)
        audio_set_filter(v, p);
    return hook_DSa_A4(v);
}
static u32 __stdcall hook_DSa_StrSetEG(u32 v, u32 p)
{
    if (g_cfg.audio_api_diag && p) { /* W348 DIAG(DSVAL) */
        au32 q[10];
        dsapi_rd(p, q, 10);
        dsapi_vals("StrSetEG", v, dsa_ret(), q, 10);
    }
    if (v)
        audio_note_eg(v, p);
    return hook_DSa_A4(v);
}
static u32 __stdcall hook_DSa_SetI3DL2Src(u32 v, u32 p, u32 apply)
{
    (void)apply;
    if (g_cfg.audio_api_diag && p) { /* W348 DIAG(DSVAL): DSI3DL2BUFFER */
        au32 q[9];
        dsapi_rd(p, q, 9);
        dsapi_vals("I3DL2Source", v, dsa_ret(), q, 9);
    }
    if (v && p)
        audio_set_i3dl2(v, p);
    return hook_DSa_A4(v);
}

/* Erzeugung: (this,pDesc,ppOut,0) bzw. global (pDesc,ppOut). */
static u32 __stdcall hook_DSa_CreateSoundStream(u32 a1, u32 pDesc, u32 ppOut,
                                                u32 a4)
{
    au32 v;
    (void)a1;
    (void)a4;
    v = audio_stream_create(pDesc, dsa_ret());
    if (ppOut)
        *(u32 *)(uintptr_t)ppOut = v;
    return 0;
}
static u32 __stdcall hook_DSa_CreateSoundBuffer(u32 a1, u32 pDesc, u32 ppOut,
                                                u32 a4)
{
    au32 v;
    (void)a1;
    (void)a4;
    v = audio_buffer_create(pDesc, dsa_ret());
    if (ppOut)
        *(u32 *)(uintptr_t)ppOut = v;
    return 0;
}
static u32 __stdcall hook_DSa_DirectSoundCreate(u32 a1, u32 ppOut, u32 a3)
{
    au32 o;
    (void)a1;
    (void)a3;
    o = audio_ds_create();
    if (ppOut)
        *(u32 *)(uintptr_t)ppOut = o;
    return 0;
}
static u32 __stdcall hook_DSa_DirectSoundCreateBuffer(u32 pDesc, u32 ppOut)
{
    au32 v = audio_buffer_create(pDesc, dsa_ret());
    if (ppOut)
        *(u32 *)(uintptr_t)ppOut = v;
    return 0;
}
static u32 __stdcall hook_DSa_DirectSoundCreateStream(u32 pDesc, u32 ppOut)
{
    au32 v = audio_stream_create(pDesc, dsa_ret());
    if (ppOut)
        *(u32 *)(uintptr_t)ppOut = v;
    return 0;
}
/* Puffer-Release/AddRef + DS-Release (ret4). */
static u32 __stdcall hook_DSa_BufferRelease(u32 v)
{
    audio_release(v);
    return 0;
}
static u32 __stdcall hook_DSa_BufferAddRef(u32 v)
{
    audio_addref(v);
    return 0;
}
static u32 __stdcall hook_DSa_DSRelease(u32 o)
{
    audio_ds_release(o);
    return 0;
}
static u32 __stdcall hook_DSa_DSCommit(u32 o)
{
    (void)o;
    audio_commit_deferred(); /* W348: zurueckgestellte Listener-Werte (I3DL2) */
    return 0;
}
/* Play/Stop/Status/Position. */
static u32 __stdcall hook_DSa_Play(u32 v, u32 r1, u32 r2, u32 flags)
{
    SFXD(v, "Play", flags, 0, 0);
    (void)r1;
    (void)r2;
    if (v)
        audio_play(v, flags);
    return 0;
}
static u32 __stdcall hook_DSa_Stop(u32 v)
{
    if (v)
        audio_stop(v);
    return 0;
}
static u32 __stdcall hook_DSa_StopEx(u32 v, u32 a, u32 b, u32 c)
{
    SFXD(v, "StopEx", a, b, c);
    (void)a;
    (void)b;
    if (v) {
        audio_note_stopex(v, c); /* W456 DIAG: DSBSTOPEX_ENVELOPE (Release) - Verhalten unveraendert sofort */
        audio_stop(v);
    }
    return 0;
}
static u32 __stdcall hook_DSa_GetStatus(u32 v, u32 pStatus)
{
    u32 st = v ? audio_get_status(v) : 0;
    if (pStatus)
        *(u32 *)(uintptr_t)pStatus = st;
    return 0;
}
/* W89: Die oeffentlichen Wrapper IDirectSoundBuffer_Stop
 * (0x21F53C) und _GetStatus (0x21F598) rufen die C-Ebene (0x21E7C5/0x21E86D,
 * dort sassen die Hooks) mit this-0x1C (Interface -> CDirectSoundBuffer).
 * Unsere Stimme ist das Interface-Objekt -> au_lookup schlug fehl: Stop wirkte
 * nie, GetStatus meldete immer STOPPED. Das Spiel (Stimmen-Pool 0x107B60)
 * hielt so jede SFX-Stimme fuer frei und vergab sie sofort neu (jeder Ton
 * nach Millisekunden abgeschnitten). Hier am Wrapper = richtiger Zeiger.
 * Einzige Aufrufer der C-Ebene sind diese Wrapper (xbe_disasm callers). */
static u32 __stdcall hook_DSa_IStop(u32 v)
{
    SFXD(v, "Stop", 0, 0, 0);
    if (v)
        audio_stop(v);
    return 0;
}
static u32 __stdcall hook_DSa_IGetStatus(u32 v, u32 pStatus)
{
    u32 st = v ? audio_get_status(v) : 0;
    if (pStatus)
        *(u32 *)(uintptr_t)pStatus = st;
    SFXD(v, "GetStatus", st, 0, 0);
    return 0;
}
static u32 __stdcall hook_DSa_GetCurrentPosition(u32 v, u32 pPlay, u32 pWrite)
{
    audio_get_pos(v, pPlay, pWrite);
    return 0;
}
static u32 __stdcall hook_DSa_SetCurrentPosition(u32 v, u32 off)
{
    SFXD(v, "SetCurPos", off, 0, 0);
    if (v)
        audio_set_pos(v, off);
    return 0;
}
static u32 __stdcall hook_DSa_SetBufferData(u32 v, u32 pData, u32 bytes)
{
    SFXD(v, "SetBufferData", pData, bytes, 0);
    if (v)
        audio_set_buffer_data(v, pData, bytes);
    return 0;
}
static u32 __stdcall hook_DSa_Lock(u32 v, u32 off, u32 bytes, au32 pp1,
                                   au32 pb1, au32 pp2, au32 pb2, u32 flags)
{
    if (!v)
        return 0x80004005u;
    return audio_lock(v, off, bytes, pp1, pb1, pp2, pb2, flags);
}
static u32 __stdcall hook_DSa_Unlock(u32 v, au32 p1, au32 b1, au32 p2, au32 b2)
{
    if (v)
        audio_unlock(v, p1, b1, p2, b2);
    return 0;
}
/* Setter mit Wirkung. */
static u32 __stdcall hook_DSa_SetVolume(u32 v, u32 vol)
{
    SFXD(v, "SetVolume", vol, 0, 0);
    if (v)
        audio_set_volume(v, (int)vol);
    return 0;
}
static u32 __stdcall hook_DSa_SetFormat(u32 v, u32 pwfx)
{
    SFXD(v, "SetFormat", pwfx, 0, 0);
    if (v)
        audio_set_format(v, pwfx);
    return 0;
}
static u32 __stdcall hook_DSa_SetFrequency(u32 v, u32 hz)
{
    SFXD(v, "SetFrequency", hz, 0, 0);
    if (v)
        audio_set_frequency(v, hz);
    return 0;
}
static u32 __stdcall hook_DSa_SetNotify(u32 v, u32 count, u32 pN)
{
    SFXD(v, "SetNotify", count, pN, 0);
    if (v)
        audio_set_notify(v, count, pN);
    return 0;
}
static u32 __stdcall hook_DSa_SetLoop(u32 v, u32 start, u32 len)
{
    SFXD(v, "SetLoopRegion", start, len, 0);
    if (v)
        audio_set_loop(v, start, len);
    return 0;
}
/* A7B: Pan (MixBins), Headroom, Pitch mit Wirkung (audio_pan/audio_freq). */
static u32 __stdcall hook_DSa_SetMixBins(u32 v, u32 pMixBins)
{
    SFXD(v, "SetMixBins", pMixBins, 0, 0);
    if (g_cfg.audio_api_diag && pMixBins) { /* W348 DIAG(DSVAL): {Anzahl, Paare{Bin, mB}} */
        au32 h[2], q[17];
        dsapi_rd(pMixBins, h, 2);
        if (h[0] && h[0] <= 8) {
            q[0] = h[0];
            dsapi_rd(h[1], q + 1, h[0] * 2);
            dsapi_vals("SetMixBins", v, dsa_ret(), q, 1 + h[0] * 2);
        }
    }
    if (v)
        audio_set_mixbins(v, pMixBins);
    return 0;
}
static u32 __stdcall hook_DSa_SetMixBinVolumes(u32 v, u32 pMixBins)
{
    SFXD(v, "SetMixBinVol", pMixBins, 0, 0);
    if (g_cfg.audio_api_diag && pMixBins) { /* W348 DIAG(DSVAL) */
        au32 h[2], q[17];
        dsapi_rd(pMixBins, h, 2);
        if (h[0] && h[0] <= 8) {
            q[0] = h[0];
            dsapi_rd(h[1], q + 1, h[0] * 2);
            dsapi_vals("SetMixBinVolumes", v, dsa_ret(), q, 1 + h[0] * 2);
        }
    }
    if (v)
        audio_set_mixbin_volumes(v, pMixBins);
    return 0;
}
static u32 __stdcall hook_DSa_SetHeadroom(u32 v, u32 hr)
{
    SFXD(v, "SetHeadroom", hr, 0, 0);
    if (g_cfg.audio_api_diag) { /* W348 DIAG(DSVAL) */
        au32 q[1] = { hr };
        dsapi_vals("SetHeadroom", v, dsa_ret(), q, 1);
    }
    if (v)
        audio_set_headroom(v, hr);
    return 0;
}
static u32 __stdcall hook_DSa_SetPitch(u32 v, u32 pitch)
{
    SFXD(v, "SetPitch", pitch, 0, 0);
    if (v)
        audio_set_pitch(v, (int)pitch);
    return 0;
}
static u32 __stdcall hook_DSa_SetPlayRegion(u32 v, u32 start, u32 len)
{
    SFXD(v, "SetPlayRegion", start, len, 0);
    if (v)
        audio_set_play_region(v, start, len);
    return 0;
}
static u32 __stdcall hook_DSa_Pause(u32 v, u32 p)
{
    if (v)
        audio_pause(v, p);
    return 0;
}
static u32 __stdcall hook_DSa_FlushEx(u32 v, u32 a, u32 b, u32 c)
{
    (void)a;
    (void)b;
    (void)c;
    if (v)
        audio_flush(v);
    return 0;
}
static u32 __stdcall hook_DSa_Duplicate(u32 v, u32 a, u32 ppOut)
{
    (void)a;
    audio_duplicate(v, ppOut);
    return 0;
}
static u32 __stdcall hook_DSa_GetCaps(u32 o, u32 pCaps)
{
    /* W24: Xbox-DSOUNDCAPS ist 12 Bytes (dwSize, dwFlags,
     * dwMaxSecondarySampleRate). Das Spiel uebergibt teils dwSize > Puffer
     * (belegt: 28 bei 16-Byte-Stack-Slot im Banner-Handler 0x110650) ->
     * audio_get_caps nullte sonst Return-Adresse + Args auf dem Stack ->
     * Sprung nach 0 beim Missionsende. Nur (12,1024] klemmen: <=12 ist
     * claim-konform, >1024 schreibt audio_get_caps ohnehin nichts. */
    if (pCaps) {
        __try {
            u32 sz = *(volatile u32 *)(uintptr_t)pCaps;
            if (sz > 12 && sz <= 1024)
                *(volatile u32 *)(uintptr_t)pCaps = 12;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    audio_get_caps(o, pCaps);
    return 0;
}
static u32 __stdcall hook_DSa_DoWork(void)
{
    static u32 calls;
    audio_dowork();
    if (hlog_throttle(&calls))
        HLOG_T("AUDIO DoWork -> S_OK (HLE)");
    return 0;
}

/* ---------- W258 NAME-SFX: Menuetoene (DirectMusic-Segmente) ----------
 * Das Spiel spielt Menue-, Cursor- und Namenseingabe-Toene ueber DirectMusic:
 * 0x10BF40(id) (rund 290 Aufrufstellen, Menues und Mission) ruft am Objekt
 * 0x6C9010 erst 0x1065B0 (AudioPath-SetVolume, Pegel [0x6C0BC4] in 1/100 dB)
 * und dann 0x106640 (IsPlaying/StopEx/PlaySegmentEx auf Segment id). Die
 * zehn Segmente D:/Media/title/snk_000..009.sgt laedt 0x106560; jedes
 * enthaelt nur einen Wave-Track mit snk_00N.wav (0 dB, ohne Wiederholung).
 * 0x106560 ist seit M1 stillgelegt (No-Op), echtes Laden bringt den
 * DirectMusic-Synth auf die DSound-HLE und stuerzt ab (W258_us1: 0x2258DF
 * im Synth-Thread) - darum waren alle diese Toene stumm (EU und US).
 * HLE: 0x106640 spielt snk_00<id>.wav direkt ueber den Mischer (interne
 * Stimme je id), 0x1065B0 merkt den Pegel. Schalter audio_menu_sfx. */
#define UI_SFX_N 10
extern int krnl_host_path(const char *xb, char *out, size_t cap); /* krnl_file.c */
static struct {
    int tried;
    uint8_t *file; /* ganze Datei (malloc) */
    const uint8_t *wfx, *data;
    unsigned bytes;
} g_ui_sfx[UI_SFX_N];
static volatile LONG g_ui_db100; /* letzter AudioPath-Pegel (1/100 dB) */
/* W680 INPUT-MENUSND (#188): Zaehler fuer das F11-Paket - fordert das Spiel Menuetoene an, und spielt die HLE sie? */
static volatile LONG g_ui_req, g_ui_played, g_ui_fail, g_ui_cursor;

static int ui_sfx_parse(unsigned id)
{
    uint8_t *b = g_ui_sfx[id].file;
    unsigned n = g_ui_sfx[id].bytes, o = 12;
    const uint8_t *wfx = NULL, *data = NULL;
    unsigned dn = 0;
    if (!b || n < 12 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4))
        return 0;
    while (o + 8 <= n) {
        unsigned cn = *(const uint32_t *)(b + o + 4);
        if (cn > n - o - 8)
            cn = n - o - 8;
        if (!memcmp(b + o, "fmt ", 4) && cn >= 16)
            wfx = b + o + 8;
        else if (!memcmp(b + o, "data", 4)) {
            data = b + o + 8;
            dn = cn;
        }
        o += 8 + cn + (cn & 1);
    }
    if (!wfx || !data || !dn)
        return 0;
    g_ui_sfx[id].wfx = wfx;
    g_ui_sfx[id].data = data;
    g_ui_sfx[id].bytes = dn;
    return 1;
}

static int ui_sfx_load(unsigned id)
{
    char xb[64];
    unsigned char *buf = NULL;
    unsigned len = 0;
    if (g_ui_sfx[id].tried)
        return g_ui_sfx[id].data != NULL;
    g_ui_sfx[id].tried = 1;
    _snprintf_s(xb, sizeof xb, _TRUNCATE, "Media\\title\\snk_%03u.wav", id);
    if (krnl_vfs_active()) {
        if (krnl_vfs_read_all(xb, &buf, &len) != 0)
            buf = NULL;
    } else {
        char dx[80], host[1024];
        FILE *f = NULL;
        _snprintf_s(dx, sizeof dx, _TRUNCATE, "D:\\%s", xb);
        if (krnl_host_path(dx, host, sizeof host) == 0 &&
            fopen_s(&f, host, "rb") == 0 && f) {
            long sz;
            fseek(f, 0, SEEK_END);
            sz = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (sz > 0 && sz < 4 * 1024 * 1024) {
                buf = (unsigned char *)malloc((size_t)sz);
                if (buf && fread(buf, 1, (size_t)sz, f) == (size_t)sz)
                    len = (unsigned)sz;
                else {
                    free(buf);
                    buf = NULL;
                }
            }
            fclose(f);
        }
    }
    g_ui_sfx[id].file = buf;
    g_ui_sfx[id].bytes = len;
    if (!ui_sfx_parse(id)) {
        HLOG_W("AUDIO W258 Menueton snk_%03u.wav nicht ladbar (stumm)", id);
        return 0;
    }
    HLOG_I("AUDIO W258 Menueton snk_%03u.wav geladen (%u Bytes Daten)", id,
           g_ui_sfx[id].bytes);
    return 1;
}

/* 0x1065B0 (thiscall, 1 Arg, RET 4): AudioPath->SetVolume(vol, 0). */
static u32 __fastcall hook_ui_sfx_volume(u32 ecx_this, u32 edx_ign, u32 vol)
{
    (void)ecx_this;
    (void)edx_ign;
    InterlockedExchange(&g_ui_db100, (LONG)vol);
    return 0;
}

/* 0x106640 (thiscall, 1 Arg id, RET 4): Segment id (neu) starten. Original
 * setzt am Ende [this+0x38+id*4] = 1 (Spiel-Flag "laeuft"), das bleibt. */
static u32 __fastcall hook_ui_sfx_play(u32 ecx_this, u32 edx_ign, u32 id)
{
    static u32 logged;
    (void)edx_ign;
    if (g_cfg.audio_sfx_diag > 0) { /* DIAG(UISFX,W258): jeder Aufruf mit Aufrufer von 0x10BF40 */
        extern unsigned g_present_no;
        HLOG_I("DIAG(UISFX) id=%u db=%d f=%u caller=0x%X", id, (int)g_ui_db100, g_present_no,
               ((u32 *)_AddressOfReturnAddress())[2]);
    }
    InterlockedIncrement(&g_ui_req);
    if (id == 1u)
        InterlockedIncrement(&g_ui_cursor); /* snk_001 = Cursor */
    if (id >= UI_SFX_N) {
        InterlockedIncrement(&g_ui_fail);
        return 0;
    }
    if (!ui_sfx_load(id))
        InterlockedIncrement(&g_ui_fail);
    else {
        InterlockedIncrement(&g_ui_played);
        audio_ui_play(id, g_ui_sfx[id].wfx, g_ui_sfx[id].data,
                      g_ui_sfx[id].bytes, (int)g_ui_db100);
        if (hlog_throttle(&logged))
            HLOG_I("AUDIO W258 Menueton snk_%03u (%d/100 dB)", id, (int)g_ui_db100);
    }
    if (ecx_this) {
        __try {
            *(volatile u32 *)(uintptr_t)(ecx_this + 0x38u + id * 4u) = 1;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    return 0;
}

/* W680: Zeile "menu sounds:" fuer info.txt (nur Zaehler, keine Eingaben). 1 = geschrieben. */
int ui_sfx_diag_line(char *o, int cap)
{
    if (!o || cap < 32)
        return 0;
    _snprintf_s(o, (size_t)cap, _TRUNCATE, "game requested %ld (cursor %ld), played %ld, failed %ld, level %ld/100 dB",
                (long)g_ui_req, (long)g_ui_cursor, (long)g_ui_played, (long)g_ui_fail, (long)g_ui_db100);
    return 1;
}

void ds_ui_sfx_install(void)
{
    patch_jmp(0x1065B0u, hook_ui_sfx_volume, "UI-SFX SetVolume (W258)");
    patch_jmp(0x106640u, hook_ui_sfx_play, "UI-SFX PlaySegment (W258)");
}

/* W348: Werte-Spur fuer die API-Inventur (audio_api_diag): je Art die ersten 48
 * verschiedenen Inhalte (Hash), danach nur noch Zaehler. */
static void dsapi_vals(const char *what, au32 obj, au32 ret, const au32 *d, unsigned n)
{
    static struct { const char *w; au32 h; } seen[256];
    static unsigned ns;
    static LONG lk;
    au32 h = 2166136261u;
    unsigned i, per = 0;
    if (!g_cfg.audio_api_diag)
        return;
    for (i = 0; i < n; i++)
        h = (h ^ d[i]) * 16777619u;
    while (InterlockedCompareExchange(&lk, 1, 0))
        YieldProcessor();
    for (i = 0; i < ns; i++) {
        if (seen[i].w == what) {
            per++;
            if (seen[i].h == h) {
                InterlockedExchange(&lk, 0);
                return;
            }
        }
    }
    if (per >= 48 || ns >= 256) {
        InterlockedExchange(&lk, 0);
        return;
    }
    seen[ns].w = what;
    seen[ns].h = h;
    ns++;
    InterlockedExchange(&lk, 0);
    {
        char b[600];
        size_t o = 0;
        for (i = 0; i < n && o < sizeof b - 24; i++) {
            float f;
            au32 ex = (d[i] >> 23) & 0xFFu;
            memcpy(&f, &d[i], 4);
            /* Ganzzahl, bei plausiblem Gleitkomma-Exponenten (2^-20..2^20) als Float */
            if (ex >= 107u && ex <= 147u)
                o += (size_t)_snprintf_s(b + o, sizeof b - o, _TRUNCATE, " %.4gf", f);
            else
                o += (size_t)_snprintf_s(b + o, sizeof b - o, _TRUNCATE, " %d", (int)d[i]);
        }
        HLOG_I("DIAG(DSVAL) %s obj=0x%X ret=0x%X:%s", what, obj, ret, b);
    }
}

static void dsapi_rd(au32 p, au32 *d, unsigned n)
{
    memset(d, 0, n * 4);
    if (!p)
        return;
    __try {
        memcpy(d, (const void *)(uintptr_t)p, n * 4);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        memset(d, 0, n * 4);
    }
}

/* W348: DS3D-Geschwindigkeiten (Puffer/Strom: v, x, y, z, apply; Listener: o, x, y, z, apply). */
static u32 __stdcall hook_DSa_BufSetVelocity(u32 v, u32 x, u32 y, u32 z, u32 apply)
{
    au32 d[3] = { x, y, z };
    (void)apply;
    if ((x | y | z) & 0x7FFFFFFFu)
        dsapi_vals("VoiceVelocity", v, dsa_ret(), d, 3);
    if (v)
        audio_3d_voice_vel(v, x, y, z);
    return hook_DSa_A4(v);
}
static u32 __stdcall hook_DSa_DSSetVelocity(u32 o, u32 x, u32 y, u32 z, u32 apply)
{
    au32 d[3] = { x, y, z };
    (void)apply;
    if ((x | y | z) & 0x7FFFFFFFu)
        dsapi_vals("ListenerVelocity", o, dsa_ret(), d, 3);
    audio_3d_listener_vel(x, y, z);
    return hook_DSa_A4(o);
}
/* IDirectSound_SetI3DL2Listener (o, DSI3DL2LISTENER*, apply): Hallraum fuer audio_reverb. */
static u32 __stdcall hook_DSa_DSSetI3DL2List(u32 o, u32 p, u32 apply)
{
    au32 d[12];

    dsapi_rd(p, d, 12);
    if (p) {
        dsapi_vals("I3DL2Listener", o, dsa_ret(), d, 12);
        audio_set_i3dl2_listener(d, apply == 1); /* DS3D_DEFERRED = 1 */
    }
    return hook_DSa_A4(o);
}
/* IDirectSound_SetDistanceFactor (o, float, apply): Beleg 0x220C6A schreibt DS3DLISTENER
 * +0x68 (vor RolloffFactor +0x6C) - SB setzt 2,0 (Meter je Einheit, wirkt auf Doppler). */
static u32 __stdcall hook_DSa_DSSetDistFactor(u32 o, u32 f, u32 apply)
{
    au32 d[2] = { f, apply };
    dsapi_vals("DistanceFactor", o, dsa_ret(), d, 2);
    audio_3d_distance_factor(f);
    return hook_DSa_A4(o);
}

static u32 __stdcall hook_DSa_DSSetMixBinHead(u32 o, u32 bin, u32 hr)
{
    au32 d[2] = { bin, hr };
    dsapi_vals("MixBinHeadroom", o, dsa_ret(), d, 2);
    return hook_DSa_A4(o);
}
static u32 __stdcall hook_DSa_DSDownloadFX(u32 o, u32 img, u32 size, u32 loc, u32 ppdesc)
{
    au32 d[2] = { size, loc };
    (void)img;
    (void)ppdesc;
    dsapi_vals("DownloadEffectsImage", o, dsa_ret(), d, 2);
    return hook_DSa_A4(o);
}

/* W348 DIAG(DSAPI) (audio_api_diag=1): Aufrufzaehler je DirectSound-Einstieg fuer
 * die API-Inventur. Jeder Hook bekommt einen Thunk "lock inc [n]; jmp hook" (x86,
 * Stack/Register unberuehrt) - ohne Schalter wird direkt gepatcht (unveraendert). */
#define DSAPI_MAX 96
static struct {
    const char *name;
    volatile LONG n;
} s_dsapi[DSAPI_MAX];
static unsigned s_dsapi_n;
static void *dsapi_thunk(void *handler, const char *name)
{
    static uint8_t *pool;
    static unsigned used;
    uint8_t *t;
    intptr_t rel;
    au32 cnt;
    if (!g_cfg.audio_api_diag || s_dsapi_n >= DSAPI_MAX)
        return handler;
    if (!pool) {
        pool = (uint8_t *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!pool)
            return handler;
    }
    if (used + 16 > 4096)
        return handler;
    t = pool + used;
    used += 16;
    s_dsapi[s_dsapi_n].name = name;
    cnt = (au32)(uintptr_t)&s_dsapi[s_dsapi_n].n;
    s_dsapi_n++;
    t[0] = 0xF0; /* lock inc dword ptr [cnt] */
    t[1] = 0xFF;
    t[2] = 0x05;
    memcpy(t + 3, &cnt, 4);
    t[7] = 0xE9; /* jmp handler */
    rel = (uint8_t *)handler - (t + 12);
    memcpy(t + 8, &rel, 4);
    FlushInstructionCache(GetCurrentProcess(), t, 12);
    return t;
}
#define DSA_PATCH(va, fn, name) patch_jmp((va), dsapi_thunk((void *)(fn), (name)), (name))

void ds_api_diag_log(void)
{
    char ln[1400];
    size_t o = 0;
    unsigned i;
    if (!g_cfg.audio_api_diag || !s_dsapi_n)
        return;
    for (i = 0; i < s_dsapi_n; i++) {
        int r = _snprintf_s(ln + o, sizeof ln - o, _TRUNCATE, " %s=%ld", s_dsapi[i].name, s_dsapi[i].n);
        if (r < 0)
            break;
        o += (size_t)r;
        if (o > sizeof ln - 80 || i + 1 == s_dsapi_n) {
            HLOG_I("DIAG(DSAPI)%s", ln);
            o = 0;
            ln[0] = 0;
        }
    }
}

/* Installation aller A7-Hooks (nur bei audio=1). Adressen + RET-N vermessen:
 * Erzeugung/Methoden s. BERICHT W4 (Inventar-Tabelle). */
void ds_audio_install(void)
{
    /* Erzeugung */
    DSA_PATCH(0x221658u, hook_DSa_CreateSoundStream, "DSa-CreateSoundStream");
    DSA_PATCH(0x221733u, hook_DSa_CreateSoundBuffer, "DSa-CreateSoundBuffer");
    DSA_PATCH(0x2218EDu, hook_DSa_DirectSoundCreate, "DSa-DirectSoundCreate");
    DSA_PATCH(0x221934u, hook_DSa_DirectSoundCreateBuffer, "DSa-DSCBuffer");
    DSA_PATCH(0x22198Bu, hook_DSa_DirectSoundCreateStream, "DSa-DSCStream");
    /* Puffer-Leben + Transport */
    DSA_PATCH(0x21E123u, hook_DSa_BufferAddRef, "DSa-BufAddRef");
    DSA_PATCH(0x21E139u, hook_DSa_BufferRelease, "DSa-BufRelease");
    DSA_PATCH(0x21E11Eu, hook_DSa_Unlock, "DSa-Unlock");
    DSA_PATCH(0x21F518u, hook_DSa_Play, "DSa-Play");
    DSA_PATCH(0x21E7C5u, hook_DSa_Stop, "DSa-Stop");
    { /* W89: I-Wrapper (richtiger this) */
        DSA_PATCH(0x21F53Cu, hook_DSa_IStop, "DSa-IStop");
        DSA_PATCH(0x21F598u, hook_DSa_IGetStatus, "DSa-IGetStatus");
    }
    DSA_PATCH(0x21F554u, hook_DSa_StopEx, "DSa-StopEx");
    DSA_PATCH(0x21E86Du, hook_DSa_GetStatus, "DSa-GetStatus");
    DSA_PATCH(0x21F5B4u, hook_DSa_GetCurrentPosition, "DSa-GetCurPos");
    DSA_PATCH(0x21F5D4u, hook_DSa_SetCurrentPosition, "DSa-SetCurPos");
    DSA_PATCH(0x2213F9u, hook_DSa_SetBufferData, "DSa-SetBufferData");
    DSA_PATCH(0x21F5F0u, hook_DSa_Lock, "DSa-Lock");
    DSA_PATCH(0x21F620u, hook_DSa_SetNotify, "DSa-SetNotify");
    DSA_PATCH(0x21F578u, hook_DSa_SetLoop, "DSa-SetLoop");
    DSA_PATCH(0x220A51u, hook_DSa_SetPlayRegion, "DSa-SetPlayRegion");
    DSA_PATCH(0x21F421u, hook_DSa_Duplicate, "DSa-Duplicate");
    /* Puffer-Setter (Wirkung: Volume/Format/Frequenz) */
    DSA_PATCH(0x21F438u, hook_DSa_SetVolume, "DSa-BufSetVolume");
    DSA_PATCH(0x220872u, hook_DSa_SetFormat, "DSa-BufSetFormat");
    DSA_PATCH(0x22088Eu, hook_DSa_SetFrequency, "DSa-BufSetFreq");
    DSA_PATCH(0x21F454u, hook_DSa_SetPitch, "DSa-BufSetPitch");
    DSA_PATCH(0x21F48Cu, hook_DSa_BufSetEG, "DSa-BufSetEG");
    DSA_PATCH(0x21F4A8u, hook_DSa_BufSetFilter, "DSa-BufSetFilter");
    DSA_PATCH(0x21F4C4u, hook_DSa_SetHeadroom, "DSa-BufSetHeadroom");
    DSA_PATCH(0x21F4E0u, hook_DSa_SetMixBins, "DSa-BufSetMixBins");
    DSA_PATCH(0x21F4FCu, hook_DSa_SetMixBinVolumes, "DSa-BufSetMixBinVol");
    DSA_PATCH(0x2208C6u, hook_DSa_BufSetAllParams, "DSa-BufSetAllParams");
    DSA_PATCH(0x2209C7u, hook_DSa_BufSetPosition3D, "DSa-BufSetPosition");
    DSA_PATCH(0x2209FCu, hook_DSa_BufSetVelocity, "DSa-BufSetVelocity");
    DSA_PATCH(0x220A31u, hook_DSa_SetI3DL2Src, "DSa-BufSetI3DL2Src");
    /* Stream-Setter direkt (Vtable: GetInfo/Status/Process in audio_out.c) */
    DSA_PATCH(0x21F640u, hook_DSa_SetVolume, "DSa-StrSetVolume");
    DSA_PATCH(0x220A71u, hook_DSa_SetFormat, "DSa-StrSetFormat");
    DSA_PATCH(0x21F668u, hook_DSa_Pause, "DSa-StrPause");
    DSA_PATCH(0x21F66Du, hook_DSa_FlushEx, "DSa-StrFlushEx");
    DSA_PATCH(0x21F64Fu, hook_DSa_StrSetEG, "DSa-StrSetEG");
    DSA_PATCH(0x21F654u, hook_DSa_StrSetFilter, "DSa-StrSetFilter");
    DSA_PATCH(0x21F659u, hook_DSa_SetHeadroom, "DSa-StrSetHeadroom");
    DSA_PATCH(0x21F65Eu, hook_DSa_SetMixBins, "DSa-StrSetMixBins");
    DSA_PATCH(0x220AB8u, hook_DSa_StrSetMaxDist, "DSa-StrSetMaxDist");
    DSA_PATCH(0x220AD0u, hook_DSa_StrSetMinDist, "DSa-StrSetMinDist");
    DSA_PATCH(0x220AEDu, hook_DSa_BufSetPosition3D, "DSa-StrSetPosition");
    DSA_PATCH(0x220B16u, hook_DSa_BufSetVelocity, "DSa-StrSetVelocity");
    DSA_PATCH(0x220B3Fu, hook_DSa_SetI3DL2Src, "DSa-StrSetI3DL2Src");
    /* DirectSound-Objekt */
    DSA_PATCH(0x21E108u, hook_DSa_DSRelease, "DSa-DSRelease");
    DSA_PATCH(0x21F3BEu, hook_DSa_GetCaps, "DSa-DSGetCaps");
    DSA_PATCH(0x22085Au, hook_DSa_DSCommit, "DSa-DSCommit");
    DSA_PATCH(0x21F3DAu, hook_DSa_DSDownloadFX, "DSa-DSDownloadFX");
    DSA_PATCH(0x21F401u, hook_DSa_DSSetMixBinHead, "DSa-DSSetMixBinHead");
    DSA_PATCH(0x22083Eu, hook_DSa_A8, "DSa-DSHeadphones");
    DSA_PATCH(0x2212DDu, hook_DSa_DSSetDistFactor, "DSa-DSSetDistFactor");
    DSA_PATCH(0x221301u, hook_DSa_DSSetOrientation, "DSa-DSSetOrient");
    DSA_PATCH(0x22134Bu, hook_DSa_DSSetPosition, "DSa-DSSetPosition");
    DSA_PATCH(0x221380u, hook_DSa_DSSetRolloff, "DSa-DSSetRolloff");
    DSA_PATCH(0x2213A4u, hook_DSa_DSSetVelocity, "DSa-DSSetVelocity");
    DSA_PATCH(0x2213D9u, hook_DSa_DSSetI3DL2List, "DSa-DSSetI3DL2List");

    DSA_PATCH(0x21F685u, hook_DSa_DoWork, "DSa-DoWork");
    HLOG_I("AUDIO HLE-Hooks installiert (audio=1)");
}
