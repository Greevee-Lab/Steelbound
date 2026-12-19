/* loc_slowpc.c - W859 SLOW-PC (#259): Langsamer-PC-Warnung im LoC-Netzspiel (Beschreibung loc_slowpc.h, Regeln
 * loc_slowpc_core.h). Nur Anzeige und eine lokale Datei: kein Eingriff in Spiel, Lockstep oder Netz, nichts gesendet,
 * keine Eingaben. Quelltext ASCII. */
#include <windows.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <wchar.h>
#include "hcfg.h"
#include "hlog.h"
#include "notify.h"
#include "sb_lang.h"
#include "sb_profile.h"     /* g_sba_loc */
#include "loc_lsarb_game.h" /* loc_lsarb_pace (nur lesen) */
#include "loc_slowpc.h"
#include "loc_slowpc_core.h"

extern unsigned g_bb_w, g_bb_h;
int sb_gfx_preset_match(void);

static SRWLOCK s_lk = SRWLOCK_INIT;
static volatile LONG s_meas;      /* Netz-Mission: Leistungsanzeige misst */
static sbpr_acc s_sec;            /* laufende Sekunde (Bild/Tick/GPU) */
static sbpr_acc s_ring[LSPC_WIN]; /* gueltige Sekunden wie das Fenster des Kerns */
static unsigned short s_ring_def[LSPC_WIN];
static int s_ring_i, s_ring_n;
static sbpr_acc s_ep;             /* schlechte Sekunden der laufenden Episode */
static lspc_state s_st;
static lspc_rec s_rec;            /* Stand der Datei (Sitzung) */
static int s_rec_have;
static unsigned s_dur0;           /* Sekunden frueherer Episoden dieser Sitzung */
static unsigned s_last_file, s_last_stat;
static int s_was_active, s_done;

static int spc_enabled(void) { return g_sba_loc && g_cfg.loc_slowpc_warn != 0; }

int loc_slowpc_meas(void) { return s_meas != 0; }

void loc_slowpc_frame(double ft, double pres)
{
    if (!s_meas) return;
    AcquireSRWLockExclusive(&s_lk);
    sbpr_acc_frame(&s_sec, ft, pres, 0, (double)LSPC_TICK_MS);
    ReleaseSRWLockExclusive(&s_lk);
}

void loc_slowpc_tick(double period, double busy, double game, double render, double interp, double pres)
{
    if (!s_meas) return;
    AcquireSRWLockExclusive(&s_lk);
    sbpr_acc_tick(&s_sec, period, busy, game, render, interp, pres);
    ReleaseSRWLockExclusive(&s_lk);
}

void loc_slowpc_gpu(double ms)
{
    if (!s_meas) return;
    AcquireSRWLockExclusive(&s_lk);
    sbpr_acc_gpu(&s_sec, ms);
    ReleaseSRWLockExclusive(&s_lk);
}

static void ring_clear(void)
{
    s_ring_i = s_ring_n = 0;
}

/* Ursache, Ticks/s, Bilder/s der laufenden Episode in den Datensatz; Datei schreiben */
static void rec_update(int final)
{
    int bn = SBPR_B_NONE;
    unsigned cpu = 0, gpu = 0, tps10 = lspc_ep_tps10(&s_st);
    int cause = lspc_cause(&s_ep, tps10, g_cfg.present_interval != 0, &bn, &cpu, &gpu);
    if (!s_rec_have) {
        memset(&s_rec, 0, sizeof s_rec);
        s_rec.t = (unsigned long long)_time64(NULL) - s_st.ep_secs; /* Beginn der ersten Episode */
        s_rec_have = 1;
    }
    s_rec.dur = s_dur0 + s_st.ep_secs;
    s_rec.n = s_st.ep_n;
    s_rec.tps10 = tps10;
    s_rec.fps10 = s_ep.secs > 0.5 ? (unsigned)(s_ep.frames * 10.0 / s_ep.secs + 0.5) : 0u;
    if (s_rec.fps10 > 100000u) s_rec.fps10 = 100000u;
    s_rec.cause = cause;
    s_rec.bneck = bn;
    s_rec.cpu = cpu;
    s_rec.gpu = gpu;
    s_rec.pre = sb_gfx_preset_match();
    if (s_rec.pre < -1 || s_rec.pre > 15) s_rec.pre = -1;
    s_rec.ipf = g_cfg.interp_fps > 0 ? (unsigned)g_cfg.interp_fps : g_cfg.interp_fps < 0 ? 1u : 0u; /* 1 = auto */
    if (s_rec.ipf > 1000u) s_rec.ipf = 1000u;
    s_rec.w = g_bb_w > 16384u ? 16384u : g_bb_w;
    s_rec.h = g_bb_h > 16384u ? 16384u : g_bb_h;
    s_rec.rs = g_cfg.rt_scale > 0 && g_cfg.rt_scale <= 16 ? (unsigned)g_cfg.rt_scale : 0u;
    if (!lspc_file_write(hcfg_out_dir(), 0, &s_rec)) {
        HLOG_W("LOCSLOWPC: Datei %s nicht beschreibbar", LSPC_FILE);
    } else if (final) {
        HLOG_I("LOCSLOWPC: Datei %s (Episoden %u, %u s, %u.%u Ticks/s, Ursache %s/%s, CPU %u %%, GPU %u %%)", LSPC_FILE,
               s_rec.n, s_rec.dur, s_rec.tps10 / 10u, s_rec.tps10 % 10u, lspc_cause_name(cause),
               bn ? sbpr_bneck_name(bn) : "none", cpu, gpu);
    }
}

static void banner(void)
{
    wchar_t title[96], fmt[160], text[160];
    unsigned tps10 = lspc_ep_tps10(&s_st);
    const char *k = s_rec.cause == LSPC_C_GPU ? "ovl.spc_gpu" : s_rec.cause == LSPC_C_CPU ? "ovl.spc_cpu" : "ovl.spc_unk";
    if (sb_lang_w("ovl.spc_title", title, 96) != 0) title[0] = 0;
    if (sb_lang_w(k, fmt, 160) != 0) fmt[0] = 0;
    if (!title[0] || !fmt[0]) return;
    _snwprintf_s(text, 160, _TRUNCATE, fmt, (int)(tps10 / 10u), (int)(tps10 % 10u));
    notify_post(NF_WARN, "perf.slowpc", title, text, 10000u, 0);
}

void loc_slowpc_sample(unsigned now, int net, int match, int hold, unsigned wait_ms)
{
    lspc_in in;
    lspc_sec c;
    unsigned tick = 0, stallf = 0, xtra = 0;
    int ev, act;
    if (!spc_enabled() || s_done) return;
    memset(&in, 0, sizeof in);
    act = net && match && !hold && loc_lsarb_pace(&tick, &stallf, &xtra);
    InterlockedExchange(&s_meas, net && match ? 1 : 0); /* Messung schon waehrend gehaltener Stillstaende */
    in.now_ms = now;
    in.active = act;
    in.tick = tick;
    in.stallf = stallf;
    in.xtra = xtra;
    in.wait_ms = wait_ms;
    AcquireSRWLockExclusive(&s_lk);
    if (act && !s_was_active) memset(&s_sec, 0, sizeof s_sec);
    s_was_active = act;
    ev = lspc_step(&s_st, &in, &c);
    if (ev & LSPC_F_SEC) {
        sbpr_acc a = s_sec;
        memset(&s_sec, 0, sizeof s_sec);
        a.secs = c.dt_ms / 1000.0;
        if (c.valid) {
            s_ring[s_ring_i] = a;
            s_ring_def[s_ring_i] = (unsigned short)c.def_ms;
            s_ring_i = (s_ring_i + 1) % LSPC_WIN;
            if (s_ring_n < LSPC_WIN) s_ring_n++;
            if (s_st.on && !(ev & LSPC_F_ON) && c.def_ms >= LSPC_SEC_MS) sbpr_acc_merge(&s_ep, &a);
        }
    }
    if (s_st.w_n == 0) ring_clear(); /* wie das Fenster des Kerns (neue Mission, kein Netzspiel) */
    if (ev & LSPC_F_ON) { /* Episode beginnt mit den schlechten Sekunden des Fensters */
        int i;
        unsigned avg = 0, bad = 0;
        memset(&s_ep, 0, sizeof s_ep);
        for (i = 0; i < s_ring_n; i++)
            if (s_ring_def[i] >= LSPC_SEC_MS) sbpr_acc_merge(&s_ep, &s_ring[i]);
        lspc_window(&s_st, &avg, &bad);
        rec_update(0);
        s_last_file = now;
        HLOG_I("LOCSLOWPC: an (Episode %u) - %u.%u Ticks/s, eigener Rueckstand %u ms/s, %u %% der Sekunden, Ursache %s/%s "
               "(CPU %u %%, GPU %u %%), Banner %s",
               s_st.ep_n, s_rec.tps10 / 10u, s_rec.tps10 % 10u, avg, bad, lspc_cause_name(s_rec.cause),
               s_rec.bneck ? sbpr_bneck_name(s_rec.bneck) : "none", s_rec.cpu, s_rec.gpu,
               (ev & LSPC_F_BANNER) ? "ja" : "nein (Sperre)");
        if (ev & LSPC_F_BANNER) banner();
    } else if (s_st.on && now - s_last_file >= 30000u) { /* Stand der Episode alle 30 s (Absturz verliert wenig) */
        rec_update(0);
        s_last_file = now;
    }
    if (ev & LSPC_F_OFF) {
        rec_update(1);
        s_dur0 += s_st.ep_secs;
        s_st.ep_secs = 0;
        HLOG_I("LOCSLOWPC: aus (Episode %u)%s", s_st.ep_n, act ? "" : " - Mission vorbei bzw. kein Netzspiel");
    }
    if (act && (!s_last_stat || now - s_last_stat >= 30000u)) { /* Stand (nur Zahlen): Rauschen/Schwellen pruefen */
        unsigned avg = 0, bad = 0;
        int n = lspc_window(&s_st, &avg, &bad);
        if (n > 0) {
            HLOG_I("LOCSLOWPC: Stand Fenster %d s, eigener Rueckstand %u ms/s, schlecht %u %%, an=%d, Tick %u, Stau-Bilder %u, "
                   "Wartezeit %u ms", n, avg, bad, s_st.on, tick, stallf, wait_ms);
            s_last_stat = now | 1u;
        }
    }
    ReleaseSRWLockExclusive(&s_lk);
}

void loc_slowpc_exit(void)
{
    DWORD t0 = GetTickCount();
    if (!spc_enabled() || s_done) return;
    while (!TryAcquireSRWLockExclusive(&s_lk)) { /* nie haengen */
        if (GetTickCount() - t0 > 200u) return;
        Sleep(1);
    }
    s_done = 1;
    InterlockedExchange(&s_meas, 0);
    if (s_st.on) {
        rec_update(1);
        HLOG_I("LOCSLOWPC: Ende waehrend Episode %u", s_st.ep_n);
    }
    ReleaseSRWLockExclusive(&s_lk);
}
