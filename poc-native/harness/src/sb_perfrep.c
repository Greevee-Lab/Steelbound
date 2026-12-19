/* sb_perfrep.c - W768 PERF-REPORT: Sammler des anonymen Leistungsberichts im Spiel (Beschreibung s. sb_perfrep.h). */
#include <windows.h>
#include <intrin.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "hcfg.h"
#include "hlog.h"
#include "sb_perfrep.h"
#include "sb_perfrep_core.h"
#include "sb_crashtel.h"
#include "loc_render.h" /* W858: loc_render_tick_hz */
#include "sb_mstone.h"
#include "sb_compat.h"
#include "sb_watermark.h" /* sb_version_str */
#include "sb_edition.h"
#include "sb_profile.h" /* g_sba_loc */
#include "sb_state.h"   /* sb_in_mission, sb_state_loadcount */
#include "loc_proj.h"   /* Geschossliste (nur lesen) */
#include "loc_bot.h"    /* loc_bot_hud (nur lesen) */
#include "loc_smooth.h" /* VT-Lagen der Mission (nur lesen): Einheiten */
#include "loc_lshook.h" /* loc_ls_in_mission, loc_ls_npeers (nur lesen) */
#include "loc_sync.h"   /* loc_sync_frames */

extern unsigned g_bb_w, g_bb_h;
extern volatile unsigned g_sb_gpu_vendor;
extern volatile unsigned g_sb_gpu_vram_mb; /* W780: d3d11_render.c, aus sb_gpumem (64 Bit), 0 = unbekannt */
extern char g_sb_gpu_drv[24];
int sb_gfx_preset_match(void);
int sb_winmode_current(void);
const char *sb_render_gpu_desc(void); /* d3d11_render.c */

volatile int g_sbpr_on;
static int s_init;          /* 0 = noch nicht entschieden, 1 = an, -1 = aus */
static SRWLOCK s_lk = SRWLOCK_INIT;
static LARGE_INTEGER s_qpf;
static LONGLONG s_t0, s_sec_t0;
static sbpr_acc s_ph[SBPR_PH_N], s_sec;
static sbpr_pwin s_pw;
static int s_phase;
static unsigned s_skip_last;
static int s_skip_init;
/* Kontext dieser Sekunde (beim Sekundenwechsel gelesen) */
static unsigned s_ctx_bots, s_ctx_units, s_ctx_players;
static double s_ctx_bot_us;
static int s_ctx_ip;
/* Kampf (LoC): letzter Stand mit Waffengeschossen im Flug */
static LONGLONG s_shot_t;
static uint32_t s_proj_seq;
static loc_proj_pub_t s_proj;
static loc_smooth_pub_t s_smooth;
/* Missions-/Matchstarts */
static int s_in_m;
static unsigned s_lc;
static LONGLONG s_ld_t0;       /* SB: Ladebildschirm begonnen; LoC: Mission gemeldet */
static unsigned s_lf0;         /* LoC: Lockstep-Rahmen bei der Meldung */
static double s_lwait;         /* LoC: Wartezeit (ms) seit der Meldung */
static unsigned s_ld_n, s_lw_n;
static double s_ld_sum, s_ld_max, s_lw_sum, s_lw_max;
static int s_done;

static double q_ms(LONGLONG dq) { return (double)dq * 1000.0 / (double)s_qpf.QuadPart; }
static LONGLONG q_now(void)
{
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return q.QuadPart;
}

int sb_perfrep_wanted(void)
{
    if (s_init) return s_init > 0;
    s_init = g_cfg.perf_report >= 1 ? 1 : -1;
    if (s_init < 0) { /* Zustimmung aus bzw. zurueckgezogen: nichts behalten */
        char lines[1][SBPR_QLINE];
        if (sbpr_q_read(hcfg_out_dir(), 0, SBPR_QFILE, lines, 1) > 0 || sbpr_q_count(hcfg_out_dir(), 0, SBPR_SFILE) > 0)
            HLOG_I("PERFREP: Zustimmung aus - liegende Leistungsberichte geloescht");
        sbpr_q_forget(hcfg_out_dir(), 0);
        return 0;
    }
    QueryPerformanceFrequency(&s_qpf);
    s_t0 = s_sec_t0 = q_now();
    s_lc = g_sba_loc ? 0u : sb_state_loadcount();
    g_sbpr_on = 1;
    HLOG_I("PERFREP: Leistungsbericht an (Zustimmung) - Bildzeiten je Phase, Bericht am Sitzungsende");
    return 1;
}

/* ---- Spielzustand (nur lesen, je Sekunde) */
static int s_lst = -1; /* LoC: zuletzt gelesener Lobby-Zustand */

/* LoC-Lobby-Zustand G+0x15 (G = [0x361708], wie loc_net.c LOCLSTATE), -1 = unlesbar */
static int pr_loc_lstate(void)
{
    int v = -1;
    __try {
        const uint8_t *g = *(const uint8_t *const *)(uintptr_t)0x361708u;
        if (g) v = g[0x15];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        v = -1;
    }
    return v;
}
static int pr_in_mission(void)
{
    if (g_sba_loc) return loc_ls_in_mission();
    return sb_in_mission();
}

static void pr_sample(LONGLONG now)
{
    int in_m = pr_in_mission();
    unsigned bots = 0, units = 0, players = 1;
    double bot_us = 0.0;
    if (g_sba_loc) {
        int nb = 0, stuck = 0, j;
        double p95 = 0.0;
        int np = loc_ls_npeers();
        if (loc_bot_hud(&nb, &p95, &stuck) && nb > 0) {
            bots = (unsigned)nb;
            bot_us = p95;
        }
        /* Menschen: Plaetze der Mission (Lockstep-Haken zaehlt Bot-Plaetze als Mitspieler) ohne die Bots */
        if (in_m && np > 0 && (unsigned)np + 1u > bots)
            players = (unsigned)np + 1u - bots;
        if (in_m && loc_smooth_peek(&s_smooth)) {
            for (j = 0; j < (int)(sizeof s_smooth.v / sizeof s_smooth.v[0]); j++)
                if (s_smooth.v[j].ok) units++;
        }
        if (!units && in_m) units = players + bots;
        if (in_m && loc_proj_peek(&s_proj) && s_proj.seq != s_proj_seq) { /* Kampf: Waffengeschosse im Flug */
            int k, live = 0;
            s_proj_seq = s_proj.seq;
            for (k = 0; k < s_proj.n && k < LP_MAX; k++) {
                const loc_proj_ent_t *e = &s_proj.e[k];
                if ((e->fl & 1u) && !(e->fl & 0x2000u) && e->art < 2u) live++;
            }
            if (live) s_shot_t = now;
        }
    }
    s_ctx_bots = in_m ? bots : 0u;
    s_ctx_units = in_m ? units : 0u;
    s_ctx_players = players;
    s_ctx_bot_us = in_m ? bot_us : 0.0;
    s_ctx_ip = in_m && g_cfg.interp_fps != 0;
    if (!in_m) s_phase = SBPR_PH_MENU;
    else if (g_sba_loc && s_shot_t && q_ms(now - s_shot_t) < 3000.0) s_phase = SBPR_PH_COMBAT;
    else s_phase = SBPR_PH_MISSION;
    /* Missions-/Matchstarts */
    if (!g_sba_loc) {
        unsigned lc = sb_state_loadcount();
        if (lc != s_lc && !in_m) s_ld_t0 = now; /* neuer Ladebildschirm (auch Titel-Demo: der naechste ueberschreibt) */
        s_lc = lc;
        if (in_m && !s_in_m && s_ld_t0) {
            double ms = q_ms(now - s_ld_t0);
            if (ms < 600000.0) {
                s_ld_n++;
                s_ld_sum += ms;
                if (ms > s_ld_max) s_ld_max = ms;
                HLOG_I("PERFREP: Missionsstart nach %.0f ms (Ladebildschirm bis Mission)", ms);
            }
            s_ld_t0 = 0;
        }
    } else {
        /* LoC: Matchstart ab Lobby-Zustand 0x4C (Datentransfer nach VT-Auswahl/Bewaffnung, docs/loc/LOC_RE1.md 2.2; die
         * Auswahl selbst ist Spielerzeit) bis zum ersten Lockstep-Rahmen. Ohne gesehenes 0x4C ab der Missionsmeldung. */
        int st = pr_loc_lstate();
        if (!s_ld_t0 && ((st == 0x4C && s_lst != 0x4C) || (in_m && !s_in_m))) {
            s_ld_t0 = now;
            s_lf0 = loc_sync_frames();
            s_lwait = 0.0;
        }
        if (s_ld_t0 && !in_m && st >= 0 && st < 0x49) s_ld_t0 = 0; /* Match verlassen, bevor es begann */
        if (s_ld_t0 && loc_sync_frames() != s_lf0) {
            double ms = q_ms(now - s_ld_t0);
            if (ms < 600000.0) {
                s_ld_n++;
                s_ld_sum += ms;
                if (ms > s_ld_max) s_ld_max = ms;
                /* Warten auf andere Spieler nur mit Mitspielern: Bilder in normaler Bildzeit, waehrend das Spiel nicht
                 * laedt (Laden blockiert den Spiel-Thread -> lange Bilder). Naeherung, kein Netzsignal. */
                if (players > 1) {
                    s_lw_n++;
                    s_lw_sum += s_lwait;
                    if (s_lwait > s_lw_max) s_lw_max = s_lwait;
                }
                HLOG_I("PERFREP: Matchstart nach %.0f ms (Datentransfer bis erster Lockstep-Rahmen, %u Spieler, "
                       "Warten ~%.0f ms)", ms, players, players > 1 ? s_lwait : 0.0);
            }
            s_ld_t0 = 0;
        }
        s_lst = st;
    }
    s_in_m = in_m;
}

void sb_perfrep_frame(double ft, double pres, unsigned skip_tot, double tgt)
{
    LONGLONG now;
    unsigned held = 0;
    if (!g_sbpr_on || s_done) return;
    now = q_now();
    AcquireSRWLockExclusive(&s_lk);
    if (!s_skip_init) {
        s_skip_init = 1;
        s_skip_last = skip_tot;
    }
    if (skip_tot >= s_skip_last) held = skip_tot - s_skip_last;
    s_skip_last = skip_tot;
    /* LoC-Mission ohne Zwischenbilder: Original-Takt 20 Hz (Lockstep), also 50 ms je Bild - nicht der 30-Hz-Spieltakt */
    if (g_sba_loc && s_phase != SBPR_PH_MENU && g_cfg.interp_fps == 0) tgt = 50.0;
    sbpr_acc_frame(&s_sec, ft, pres, held, tgt);
    if (g_sba_loc && s_ld_t0 && ft > 0.0 && ft < 2.0 * tgt) s_lwait += ft; /* Spiel zeigt normale Bilder: wartet */
    if (q_ms(now - s_sec_t0) >= 1000.0) {
        s_sec.secs = q_ms(now - s_sec_t0) / 1000.0;
        sbpr_acc_ctx(&s_sec, s_ctx_bots, s_ctx_units, s_ctx_players, s_ctx_bot_us, s_ctx_ip);
        sbpr_acc_merge(&s_ph[s_phase], &s_sec);
        sbpr_pwin_sec(&s_pw, &s_sec, s_phase, g_cfg.present_interval != 0);
        memset(&s_sec, 0, sizeof s_sec);
        s_sec_t0 = now;
        pr_sample(now);
    }
    ReleaseSRWLockExclusive(&s_lk);
}

void sb_perfrep_tick(double period, double busy, double game, double render, double interp, double pres)
{
    if (!g_sbpr_on || s_done) return;
    AcquireSRWLockExclusive(&s_lk);
    sbpr_acc_tick(&s_sec, period, busy, game, render, interp, pres);
    ReleaseSRWLockExclusive(&s_lk);
}

void sb_perfrep_gpu(double ms)
{
    if (!g_sbpr_on || s_done) return;
    AcquireSRWLockExclusive(&s_lk);
    sbpr_acc_gpu(&s_sec, ms);
    ReleaseSRWLockExclusive(&s_lk);
}

/* ---- Hardware (grob) */
static void hw_cpu(sbpr_report *r)
{
    int v[4], i;
    char brand[49];
    DWORD len = 0;
    memset(brand, 0, sizeof brand);
    __cpuid(v, (int)0x80000000);
    if ((unsigned)v[0] >= 0x80000004u) {
        for (i = 0; i < 3; i++) {
            __cpuid(v, (int)(0x80000002u + (unsigned)i));
            memcpy(brand + i * 16, v, 16);
        }
    }
    sbpr_clean_model(brand, r->cpu, (int)sizeof r->cpu);
    r->thr = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, NULL, &len) && GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
        len && len < 1u << 20) {
        BYTE *b = (BYTE *)malloc(len);
        if (b && GetLogicalProcessorInformationEx(RelationProcessorCore, (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)b, &len)) {
            DWORD off = 0;
            while (off < len) {
                PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX e = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(b + off);
                if (!e->Size) break;
                if (e->Relationship == RelationProcessorCore) r->cores++;
                off += e->Size;
            }
        }
        free(b);
    }
}

typedef LONG(WINAPI *rtl_getver_t)(PRTL_OSVERSIONINFOW);
static void hw_os(sbpr_report *r)
{
    RTL_OSVERSIONINFOW vi;
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    rtl_getver_t fn = nt ? (rtl_getver_t)(void *)GetProcAddress(nt, "RtlGetVersion") : NULL;
    MEMORYSTATUSEX ms;
    memset(&vi, 0, sizeof vi);
    vi.dwOSVersionInfoSize = sizeof vi;
    if (fn && fn(&vi) == 0)
        _snprintf_s(r->os, sizeof r->os, _TRUNCATE, "%lu.%lu.%lu", vi.dwMajorVersion, vi.dwMinorVersion, vi.dwBuildNumber);
    ms.dwLength = sizeof ms;
    if (GlobalMemoryStatusEx(&ms)) r->ram = (unsigned)((ms.ullTotalPhys + (512ull << 20)) >> 30);
    sb_compat_token(sb_compat_global(), r->cmp, sizeof r->cmp);
}

static void hw_display(sbpr_report *r, HWND w)
{
    HMONITOR m = w ? MonitorFromWindow(w, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW mi;
    DEVMODEW dm;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!m || !GetMonitorInfoW(m, (MONITORINFO *)&mi)) return;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) {
        r->dw = dm.dmPelsWidth;
        r->dh = dm.dmPelsHeight;
        r->hz = dm.dmDisplayFrequency > 1 ? dm.dmDisplayFrequency : 0;
    } else {
        r->dw = (unsigned)(mi.rcMonitor.right - mi.rcMonitor.left);
        r->dh = (unsigned)(mi.rcMonitor.bottom - mi.rcMonitor.top);
    }
}

static void pr_settings(sbpr_report *r)
{
    int wm = sb_winmode_current();
    r->pre = sb_gfx_preset_match();
    r->bw = g_bb_w;
    r->bh = g_bb_h;
    r->rs = g_cfg.rt_scale > 0 ? (unsigned)g_cfg.rt_scale : 0u;
    r->aa = g_cfg.aa_mode > 0 ? (unsigned)g_cfg.aa_mode : 0u;
    r->ipf = g_cfg.interp_fps > 0 ? (unsigned)g_cfg.interp_fps : g_cfg.interp_fps < 0 ? r->hz : 0u;
    r->vs = g_cfg.present_interval != 0;
    r->wm = wm >= 0 && wm <= 2 ? (unsigned)wm : (unsigned)g_cfg.window_mode;
    r->rthr = g_cfg.render_thread != 0;
    r->tick = (unsigned)g_cfg.game_tick;
    r->xb = (g_cfg.shading ? SBCT_RB_SHADING : 0u) | (g_cfg.interp_fps != 0 ? SBCT_RB_INTERP : 0u) |
            (g_cfg.remaster ? SBCT_RB_REMASTER : 0u) | (g_cfg.remaster && g_cfg.hd_textures ? SBCT_RB_HDTEX : 0u) |
            (g_cfg.aa_mode > 0 ? SBCT_RB_AA : 0u) | (g_cfg.monitor_fx == 1 ? SBCT_RB_MONFX : 0u) |
            (g_cfg.window_mode != 0 ? SBCT_RB_FULL : 0u) | (g_cfg.vr_enable ? SBCT_RB_VR : 0u);
}

void sb_perfrep_exit(void *hwnd)
{
    static sbpr_report r;
    char line[SBPR_QLINE];
    sb_ms_state ms;
    LONGLONG now;
    DWORD t0 = GetTickCount();
    int i, n;
    if (!g_sbpr_on || s_done) return;
    while (!TryAcquireSRWLockExclusive(&s_lk)) { /* nie haengen: der Prozess endet ohnehin */
        if (GetTickCount() - t0 > 200u) return;
        Sleep(1);
    }
    s_done = 1;
    now = q_now();
    if (s_sec.frames) { /* angefangene Sekunde mitnehmen */
        s_sec.secs = q_ms(now - s_sec_t0) / 1000.0;
        sbpr_acc_ctx(&s_sec, s_ctx_bots, s_ctx_units, s_ctx_players, s_ctx_bot_us, s_ctx_ip);
        sbpr_acc_merge(&s_ph[s_phase], &s_sec);
        sbpr_pwin_sec(&s_pw, &s_sec, s_phase, g_cfg.present_interval != 0);
    }
    sbpr_pwin_flush(&s_pw, g_cfg.present_interval != 0);
    memset(&r, 0, sizeof r);
    sbpr_rand_id(r.id);
    sbct_clean_ver(sb_version_str(), r.ver, (int)sizeof r.ver);
    r.ed = SB_EDITION_COMMUNITY ? 1 : 2;
    r.game = g_sba_loc ? SBPR_G_LOC : SBPR_G_SB;
    r.dur = (unsigned)(q_ms(now - s_t0) / 1000.0);
    hw_cpu(&r);
    hw_os(&r);
    hw_display(&r, (HWND)hwnd);
    sbpr_clean_model(sb_render_gpu_desc(), r.gpu, (int)sizeof r.gpu);
    r.gven = g_sb_gpu_vendor & 0xFFFFu;
    if (sbct_drv_ok(g_sb_gpu_drv)) strcpy_s(r.drv, sizeof r.drv, g_sb_gpu_drv);
    /* W780: Grafikspeicher nur als grobe Klasse (2/4/6/8/12/16/24 GB) aus dem 64-Bit-Wert des Render-Starts (sb_gpumem);
     * unbekannt (kein sauberer Weg, z. B. aeltere Wine-Versionen) = 0 = nicht gesendet */
    r.vram = g_sb_gpu_vendor ? sbpr_vram_class(g_sb_gpu_vram_mb) : 0u;
    pr_settings(&r);
    r.bt[0] = (unsigned)g_cfg.perf_lboot;
    if (sb_ms_snapshot(&ms)) {
        r.bt[1] = ms.e[SB_MS_IMAGE].st == SB_MSS_OK ? ms.e[SB_MS_IMAGE].t_ms : 0u;
        r.bt[2] = ms.e[SB_MS_SHADER].st == SB_MSS_OK ? ms.e[SB_MS_SHADER].d_ms : 0u;
        r.bt[3] = sb_ms_reached(&ms, SB_MS_FRAME) ? ms.e[SB_MS_FRAME].t_ms : 0u;
        r.bt[4] = sb_ms_reached(&ms, SB_MS_MENU) ? ms.e[SB_MS_MENU].t_ms : 0u;
    }
    r.ld[0] = s_ld_n;
    r.ld[1] = s_ld_n ? (unsigned)(s_ld_sum / s_ld_n + 0.5) : 0u;
    r.ld[2] = (unsigned)(s_ld_max + 0.5);
    r.lw[0] = s_lw_n;
    r.lw[1] = s_lw_n ? (unsigned)(s_lw_sum / s_lw_n + 0.5) : 0u;
    r.lw[2] = (unsigned)(s_lw_max + 0.5);
    for (i = 0; i < SBPR_PH_N; i++) {
        sbpr_stats_of(&s_ph[i], r.vs != 0, &r.ph[i]);
        /* W858: Spieltakt je Abschnitt - Soll (LoC-Mission 20 Hz, sonst game_tick) und gemessen (Ticks je s) */
        r.tk[i] = sbpr_tick_nominal(g_sba_loc, i, (unsigned)g_cfg.game_tick, g_sba_loc ? (unsigned)loc_render_tick_hz() : 0u);
        r.tkm[i] = sbpr_tick_measured(&s_ph[i]);
    }
    r.npw = s_pw.n;
    memcpy(r.pw, s_pw.w, sizeof r.pw);
    ReleaseSRWLockExclusive(&s_lk);
    n = sbpr_line(line, (int)sizeof line, &r);
    if (n <= 0) {
        HLOG_W("PERFREP: Bericht passt nicht in eine Zeile - verworfen");
        return;
    }
    if (sbpr_q_push(hcfg_out_dir(), 0, SBPR_QFILE, line)) {
        HLOG_I("PERFREP: Leistungsbericht eingereiht (%d Byte, %u s, Phasen menu/mission/combat %u/%u/%u s, "
               "Engpass %s/%s/%s, Problemfenster %d, Starts %u)",
               n, r.dur, r.ph[0].secs, r.ph[1].secs, r.ph[2].secs,
               r.ph[0].on ? sbpr_bneck_name(r.ph[0].bneck) : "-", r.ph[1].on ? sbpr_bneck_name(r.ph[1].bneck) : "-",
               r.ph[2].on ? sbpr_bneck_name(r.ph[2].bneck) : "-", r.npw, r.ld[0]);
    } else {
        HLOG_W("PERFREP: Warteschlange nicht beschreibbar");
    }
    SecureZeroMemory(line, sizeof line);
}
