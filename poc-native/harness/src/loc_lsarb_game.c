/* loc_lsarb_game.c - LOC-LOCKSTEP-ARBITER: Anbindung des Pufferreglers (loc_lsarb.c) an FUN_0001D010 (nur LoC-Profil).
 *
 * Thunk @0x1D0BF (Befehl "mov ebx,[0x3071A0]", 6 Byte): mit loc_ls_arbiter=1 ersetzt lsarb_game_new die Regelung bis
 * 0x1D381 (Kopf mit Maske/Flags in [esp+0x10] der Spielfunktion); mit 0 laeuft der Originalcode, auf Wunsch nur
 * beobachtet (loc_sync=1: Messzeile LOCLSARB, Vorhersage des Original-Rauswurfs). Mit den Lockstep-Haken (loc_lshook.c)
 * liegt dort schon deren Regelungs-Thunk (Bot-Ringfuellstaende); er springt danach hierher.
 * Logs nur mit Zaehlern/Fuellstaenden, keine Eingaben, keine Paketinhalte. */
#include <winsock2.h>
#include <windows.h>
#include "loc_lsarb.h"
#include "loc_lsarb_game.h"
#include "hcfg.h"
#include "hlog.h"
#include "loc_net.h"
#include "loc_net_core.h"
#include "loc_netwarn_rule.h" /* W726 NET-INDICATOR: wessen Eingaben fehlen */

#include <string.h>

typedef uint32_t u32;

#define LA_VA 0x1D0BFu
#define LA_MASK 0x306830u
#define LA_NPL 0x3071A0u
#define LA_LOBBY 0x361708u /* Zeiger; +0x5180+4i = Ringfuellstand */
#define LA_SELF 0x3071B0u
#define LA_LOCAL 0x306A84u
#define LA_D 0x306F04u
#define LA_PEAK 0x3067B4u
#define LA_ACC 0x30719Cu
#define LA_TICK 0x3070F4u
#define LA_STEPS 0x306944u
#define LA_COOL 0x306B58u
#define LA_LASTT 0x2C9B40u
#define LA_STALLF 0x306C34u
#define LA_XTRA 0x28DFA8u /* je Spieler: angewandte Zusatzrahmen (FUN_0001D4C0) */
#define LA_FRAME 0x306A74u /* W577: Bildzaehler, +1 je Bild nach den Schritten (FUN_0002F100) */
#define LA_STALLC 0x306900u /* W577: Eingabe-Stauzaehler (FUN_0001D4C0: > 600 = eigene Mission endet) */
#define LA_CONN 0x3116ACu /* W577: Zeiger Verbindungstabelle, 16 B je Platz, +8 Stillezaehler (> 200 = Spieler entfernt) */
/* W577: Beinahe-Rauswurf = halbe Original-Grenze bzw. 2/3 bei der Warteschlange (Phase endet unter der Haelfte davon) */
#define LA_NEAR_Q 30   /* Warteschlange qmax (Original-Rauswurf > 45 @0x1D31D, neuer Regler: kein Rauswurf) */
#define LA_NEAR_S 300  /* Stauzaehler (> 600) */
#define LA_NEAR_C 100  /* Stillezaehler (> 200 Abfragen = 10 s, FUN_00050EF0) */

#define G32(a) (*(volatile u32 *)(uintptr_t)(a))
#define GI(a) (*(volatile int *)(uintptr_t)(a))

static int s_on, s_mode, s_obs;
static lsarb_cfg s_cfg;
static lsarb_st s_st;
static lsarb_ovars s_ov;
/* Messfenster (je Tick einmal) */
static u32 s_stat_tick, s_win_t0, s_win_n, s_win_stall0, s_win_xtra0, s_mask_last, s_logs_kick, s_logs_mask, s_have;
static long long s_win_lsum;
static int s_win_lmin, s_win_lmax, s_win_rmin, s_win_qmax, s_win_tk;
static long long s_win_rsum;
static u32 s_win_rn, s_spike_logged, s_win_add0, s_win_drop0, s_win_fast0, s_win_rtt0;
static int s_rtt_last = -1;
/* F3 */
static volatile LONG s_hud_ms, s_hud_lead, s_hud_tk;
/* W577 NET-JITTER: Aufholen, Pufferwechsel, Beinahe-Rauswuerfe (je Mission; s_tot0 = Summe frueherer Missionen) */
static int s_pace = 200;
static lsarb_cu s_cu;
static lsarb_bu s_bu;
static int s_nq_on, s_ns_on, s_nc_on, s_mx_q, s_mx_s, s_mx_c, s_cu_logged, s_cu_was_on;
static u32 s_near_q, s_near_s, s_near_c, s_cu_t0;
static unsigned s_tot0[5];
static volatile LONG s_pub[5], s_hud_cu;
/* W726 NET-INDICATOR (nur Anzeige): Wartezeit je Platz, wenn nach einem Stau dessen Ring der knappste war (ms, monoton);
 * s_bl_all = alle Mitspieler-Ringe gleich knapp (eigene Seite). Liest nur Fuellstaende, schreibt nichts ins Spiel. */
static lnw_blame s_bl;
static volatile LONG s_bl_ms[LSARB_MAXP], s_bl_all, s_bl_tot; /* s_bl_tot = Wartezeit insgesamt */
static volatile LONG s_bl_pmask; /* Plaetze mit Netz-Mitspieler (loc_net.c), 0 = unbekannt; Bots/leere Plaetze zaehlen nie */

static u32 la_xtra_sum(int npl)
{
    u32 s = 0;
    int i;
    for (i = 0; i < npl && i < LSARB_MAXP; i++) s += G32(LA_XTRA + 4u * (u32)i);
    return s;
}

static void la_fill(lsarb_in *in)
{
    int i;
    u32 lob = G32(LA_LOBBY);
    memset(in, 0, sizeof *in);
    in->npl = GI(LA_NPL);
    if (in->npl > LSARB_MAXP) in->npl = LSARB_MAXP;
    if (in->npl < 0) in->npl = 0;
    in->mask = G32(LA_MASK) & 0x3FFu;
    in->self = GI(LA_SELF);
    in->local = GI(LA_LOCAL);
    for (i = 0; i < in->npl; i++) in->q[i] = lob ? GI(lob + 0x5180u + 4u * (u32)i) : 0;
    in->tick = G32(LA_TICK);
    in->stall_total = G32(LA_STALLF);
}

/* RTT-Schaetzung mit Jitter-Reserve (ms): eigener Transport = schlechtester verbundener Mitspieler SRTT + 2*RTTVAR,
 * sonst der QoS-Wert des Netz-HLE (Verzoegerungsstufe: Strecke + 2*Jitter); -1 = unbekannt */
static int la_rtt(void)
{
    loc_net_hud h;
    struct locnet *n;
    if (loc_net_hud_read(&h) && h.tun && h.up > 0 && h.ping > 0.0) return (int)(h.ping + 2.0 * h.jitter + 0.5);
    n = loc_net_core();
    if (n && n->rtt_ms > 0) return n->rtt_ms;
    return -1;
}

static void la_win_reset(const lsarb_in *in)
{
    s_win_t0 = in->tick;
    s_win_n = 0;
    s_win_lsum = 0;
    s_win_rsum = 0;
    s_win_rn = 0;
    s_win_lmin = 0x7FFF;
    s_win_lmax = 0;
    s_win_rmin = 0x7FFF;
    s_win_qmax = 0;
    s_win_stall0 = in->stall_total;
    s_win_xtra0 = la_xtra_sum(in->npl);
    s_win_add0 = s_st.n_add;
    s_win_drop0 = s_st.n_drop;
    s_win_fast0 = s_st.n_fast;
    s_win_rtt0 = s_st.n_add_rtt;
}

/* W577: groesster Stillezaehler verbundener Mitspieler (Verbindungstabelle, eigener Platz ausgenommen), -1 = unlesbar */
static int la_silence_max(int self)
{
    int k, mx = -1;
    __try {
        u32 tab = G32(LA_CONN);
        if (!tab) return -1;
        for (k = 0; k < 10; k++) {
            int c;
            if (k == self || !(*(volatile const uint8_t *)(uintptr_t)(tab + (u32)k * 0x10u) & 1u)) continue;
            c = GI(tab + (u32)k * 0x10u + 8u);
            if (c > mx) mx = c;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
    return mx;
}

static unsigned la_near_sum(void) { return s_near_q + s_near_s + s_near_c; }

static void la_publish(void)
{
    InterlockedExchange(&s_pub[0], (LONG)(s_tot0[0] + s_cu.ph_n));
    InterlockedExchange(&s_pub[1], (LONG)(s_tot0[1] + s_cu.want_frames));
    InterlockedExchange(&s_pub[2], (LONG)(s_tot0[2] + s_bu.up));
    InterlockedExchange(&s_pub[3], (LONG)(s_tot0[3] + s_bu.dn));
    InterlockedExchange(&s_pub[4], (LONG)(s_tot0[4] + la_near_sum()));
}

static void la_jit_reset(void)
{
    s_tot0[0] += s_cu.ph_n;
    s_tot0[1] += s_cu.want_frames;
    s_tot0[2] += s_bu.up;
    s_tot0[3] += s_bu.dn;
    s_tot0[4] += la_near_sum();
    lsarb_cu_reset(&s_cu);
    memset(&s_bu, 0, sizeof s_bu);
    s_nq_on = s_ns_on = s_nc_on = 0;
    s_mx_q = s_mx_s = s_mx_c = 0;
    s_near_q = s_near_s = s_near_c = 0;
    s_cu_logged = s_cu_was_on = 0;
    s_cu_t0 = 0;
}

/* W577: Zusammenfassung je Mission (nur Zaehler, keine Eingaben) */
static void la_jit_log(u32 tick, const char *what)
{
    HLOG_I("LOCLSJIT: %s t=%us Aufholen Tempo=%d%% Phasen=%u Bilder=%u (%.1f s, laengste %u) Zusatzschritte=%u "
           "Puffer L=%d rauf=%u (+%u) runter=%u (-%u) Beinahe-Rauswurf=%u (Warteschlange %u max %d/45, Stau %u max %d/600, "
           "Stille %u max %d/200) Spitze-gehalten=%u Absacken-gehalten=%u Sperre=%d (x2 %u) Probe-gescheitert=%u "
           "Absenken-gesperrt=%u Abbau-gehalten=%u",
           what, tick / 20u, s_pace, s_cu.ph_n, s_cu.want_frames, (double)s_cu.want_frames / 20.0, s_cu.ph_max,
           s_cu.xsteps, s_bu.stable, s_bu.up, s_bu.up_t, s_bu.dn, s_bu.dn_t, la_near_sum(), s_near_q, s_mx_q, s_near_s,
           s_mx_s, s_near_c, s_mx_c, s_st.n_calm, s_st.n_low_held, s_st.hold, s_st.n_bf, s_st.n_pb_fail, s_st.n_pb_held, s_st.n_fast_held);
}

/* W577: je Tick - Pufferwechsel, Beinahe-Rauswuerfe, Ende einer Aufhol-Phase */
static void la_jit_tick(const lsarb_in *in, const lsarb_out *o)
{
    int sc = GI(LA_STALLC), sil = la_silence_max(in->self);
    lsarb_bu_step(&s_bu, o->lead);
    if (o->qmax > s_mx_q) s_mx_q = o->qmax;
    if (sc > s_mx_s) s_mx_s = sc;
    if (sil > s_mx_c) s_mx_c = sil;
    if (!s_nq_on && o->qmax >= LA_NEAR_Q) { s_nq_on = 1; s_near_q++; }
    else if (s_nq_on && o->qmax < LA_NEAR_Q / 2) s_nq_on = 0;
    if (!s_ns_on && sc >= LA_NEAR_S) { s_ns_on = 1; s_near_s++; }
    else if (s_ns_on && sc < LA_NEAR_S / 2) s_ns_on = 0;
    if (!s_nc_on && sil >= LA_NEAR_C) { s_nc_on = 1; s_near_c++; }
    else if (s_nc_on && sil >= 0 && sil < LA_NEAR_C / 2) s_nc_on = 0;
    if (s_cu.on && !s_cu_was_on) s_cu_t0 = in->tick;
    if (!s_cu.on && s_cu_was_on && s_cu_logged < 20) { /* Phase vorbei */
        s_cu_logged++;
        HLOG_I("LOCLSJIT: Aufhol-Phase %u vorbei bei Tick %u: %u Bilder (%u Ticks), Tempo %d%%, Vorlauf %d, Rest %d",
               s_cu.ph_n, in->tick, s_cu.ph_cur, in->tick - s_cu_t0, s_pace, o->lead, o->r);
    }
    s_cu_was_on = s_cu.on;
    InterlockedExchange(&s_hud_cu, s_cu.on);
    la_publish();
}

/* W726: Wartezeit dem knappsten Mitspieler-Ring zuschreiben (je Tick, nur Zaehler) */
static void la_blame(const lsarb_in *in)
{
    uint32_t m = 0, pm = (uint32_t)s_bl_pmask, mask = pm ? (in->mask & pm) : in->mask;
    int all = 0, i;
    unsigned ms = lnw_blame_step(&s_bl, GetTickCount(), in->tick, in->stall_total, in->q, in->npl, mask, in->self, 50u,
                                 &m, &all);
    if (!ms) return;
    InterlockedExchangeAdd(&s_bl_tot, (LONG)ms);
    if (all) {
        InterlockedExchangeAdd(&s_bl_all, (LONG)ms);
        return;
    }
    for (i = 0; i < in->npl && i < LSARB_MAXP; i++)
        if (m & (1u << i)) InterlockedExchangeAdd(&s_bl_ms[i], (LONG)ms);
}

static void la_stats(const lsarb_in *in, const lsarb_out *o)
{
    int tk = lsarb_timekeeper(in->npl, in->mask);
    la_blame(in); /* W726 */
    if (!s_have || in->tick < s_stat_tick) { /* neue Mission */
        if (s_have && s_cu.have) la_jit_log(s_stat_tick, "Mission vorbei:");
        la_jit_reset();
        s_have = 1;
        s_mask_last = in->mask;
        s_spike_logged = 0;
        lsarb_reset(&s_st, &s_cfg);
        s_rtt_last = -1;
        la_win_reset(in);
        HLOG_I("LOCLSARB: Mission im Lockstep, Regler %s, Taktgeber Platz %d (%s), Plaetze %d", s_mode ? "neu" : "Original",
               tk, tk == in->self ? "wir" : "Mitspieler", in->npl);
        if (g_cfg.test_tick_slow_ms > 0)
            HLOG_I("LOCLSARB: TEST test_tick_slow_ms=%d (Spiel-Thread je Tick langsamer, W859)", g_cfg.test_tick_slow_ms);
    }
    if ((in->mask & s_mask_last) != s_mask_last && s_logs_mask < 40) { /* Platz faellt aus der Aktiv-Maske */
        s_logs_mask++;
        HLOG_W("LOCLSARB: Aktiv-Maske 0x%X -> 0x%X bei Tick %u (eigener Platz %d, Taktgeber %d, qmax %d, Regler %s)",
               s_mask_last, in->mask, in->tick, in->self, tk, o->qmax, s_mode ? "neu" : "Original");
    }
    s_mask_last = in->mask;
    if (in->tick == s_stat_tick) return;
    s_stat_tick = in->tick;
    if (g_cfg.test_tick_slow_ms > 0) { /* TEST(W859): langsamer PC - Spiel-Thread rechnet je Tick N ms mehr (nur Zeit, nie
                                        * Spielzustand; nur Ganzzahlen, x87 des Spiels unberuehrt) */
        LARGE_INTEGER f, a, b;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&a);
        do { YieldProcessor(); QueryPerformanceCounter(&b); } while ((b.QuadPart - a.QuadPart) * 1000 < (LONGLONG)g_cfg.test_tick_slow_ms * f.QuadPart);
    }
    s_win_n++;
    s_win_lsum += o->lead;
    if (o->lead < s_win_lmin) s_win_lmin = o->lead;
    if (o->lead > s_win_lmax) s_win_lmax = o->lead;
    if (o->r >= 0) {
        s_win_rsum += o->r;
        s_win_rn++;
        if (o->r < s_win_rmin) s_win_rmin = o->r;
    }
    if (o->qmax > s_win_qmax) s_win_qmax = o->qmax;
    s_win_tk = tk == in->self;
    InterlockedExchange(&s_hud_ms, (LONG)GetTickCount());
    InterlockedExchange(&s_hud_lead, o->lead);
    InterlockedExchange(&s_hud_tk, s_win_tk);
    la_jit_tick(in, o); /* W577 */
    if (s_win_n >= 200u) { /* 10 s */
        la_jit_log(in->tick, "Stand"); /* W577: eigene Zeile, LOCLSARB bleibt unveraendert (geparst) */
        u32 st = in->stall_total - s_win_stall0, xt = la_xtra_sum(in->npl) - s_win_xtra0;
        double la = (double)s_win_lsum / (double)s_win_n;
        HLOG_I("LOCLSARB: t=%us Regler=%s Taktgeber=%s Vorlauf L=%.2f (%d..%d) = %d ms Rest r=%d/%.2f qmax=%d Stau+%u "
               "Zusatz+%u Entscheid +%u/+%u -%u/-%u RTT=%d Untergrenze=%d Spitzen>45=%u",
               in->tick / 20u, s_mode ? "neu" : "Original", s_win_tk ? "ja" : "nein", la, s_win_lmin, s_win_lmax,
               (int)(la * 50.0 + 0.5), s_win_rmin == 0x7FFF ? -1 : s_win_rmin,
               s_win_rn ? (double)s_win_rsum / (double)s_win_rn : -1.0, s_win_qmax, st, xt, s_st.n_add - s_win_add0,
               s_st.n_add_rtt - s_win_rtt0, s_st.n_drop - s_win_drop0, s_st.n_fast - s_win_fast0, s_rtt_last,
               s_st.need, s_st.n_spike);
        la_win_reset(in);
    }
}

/* loc_ls_arbiter=0 (nur mit loc_sync=1): beobachten, Originalcode laeuft danach */
static void __cdecl la_observe(void)
{
    lsarb_in in;
    lsarb_out o;
    la_fill(&in);
    lsarb_measure(&in, &o);
    lsarb_cu_step(&s_cu, 200, G32(LA_FRAME), o.steps == 2); /* W577: nur zaehlen, der Originalcode setzt die Schritte */
    if (lsarb_timekeeper(in.npl, in.mask) == in.self && G32(LA_LASTT) != in.tick && G32(LA_COOL) == 0 &&
        o.qmax > LSARB_KICK_Q) {
        u32 vict = 0;
        int i;
        s_st.n_spike++;
        for (i = 0; i < in.npl; i++)
            if ((in.mask & (1u << i)) && in.q[i] == o.qmax) vict |= 1u << i;
        if (s_logs_kick < 40) {
            s_logs_kick++;
            HLOG_W("LOCLSARB: Original-Regel @0x1D31D bei Tick %u: qmax %d > 45 -> Taktgeber nimmt Plaetze 0x%X aus der "
                   "Maske (vollster Ring; eigener Platz %d, knappster Mitspieler-Ring %d)",
                   in.tick, o.qmax, vict, in.self, o.r);
        }
    }
    if ((in.tick % 20u) == 0 && in.tick != s_stat_tick) { /* nur Anzeige: RTT und Untergrenze des neuen Reglers */
        s_rtt_last = la_rtt();
        lsarb_need_update(&s_st, &s_cfg, s_rtt_last);
    }
    la_stats(&in, &o);
}

/* loc_ls_arbiter=1: Regelung 0x1D0BF..0x1D381 ersetzen; flags = [esp+0x10] von FUN_0001D010 */
static void __cdecl la_new(u32 *flags)
{
    lsarb_in in;
    lsarb_out o;
    u32 peak;
    la_fill(&in);
    s_ov.lasttick = G32(LA_LASTT);
    s_ov.have_last = 1;
    {
        uint32_t ns = s_st.n_solo;
        lsarb_tk_step(&s_cfg, &s_st, &s_ov, &in, &o);
        if (s_st.n_solo != ns) /* W643: hoechstens ein paar Zeilen je Mission */
            HLOG_I("LOCLSARB: allein (Solo, Plaetze 1) - Rahmen weg, Vorlauf L=%d -> Ziel %d (Tick %u)", o.lead, s_cfg.lsolo,
                   in.tick);
    }
    G32(LA_LASTT) = s_ov.lasttick;
    GI(LA_STEPS) = lsarb_cu_step(&s_cu, s_pace, G32(LA_FRAME), o.steps == 2); /* W577: Aufhol-Tempo (200 = Original) */
    peak = G32(LA_PEAK);
    if ((u32)o.qmax > peak) G32(LA_PEAK) = (u32)o.qmax;
    if (in.self >= 0 && in.self < LSARB_MAXP) G32(LA_ACC) += (u32)in.q[in.self];
    GI(LA_D) = o.lead > 0 ? o.lead : 1; /* Anzeige (LOCSYNC Verz=): wirksamer Vorlauf */
    if (o.tk_pass && (in.tick % 20u) == 0) { /* RTT-Untergrenze je Sekunde */
        s_rtt_last = la_rtt();
        lsarb_need_update(&s_st, &s_cfg, s_rtt_last);
    }
    *flags |= o.flags_or;
    if (s_cfg.trace) { /* W707 DIAG (loc_ls_opts trace=1): Entscheidungen, Stau und Vorlauf-Wechsel je Tick (nur Zahlen) */
        static int s_tr_l = -1;
        static u32 s_tr_n;
        if (s_tr_n < 4000u && ((o.tk_pass && ((s_st.last_dec && s_st.last_dec != LSARB_DEC_PBHELD && s_st.last_dec != LSARB_DEC_FASTHELD) || s_st.last_sd)) ||
                                o.lead != s_tr_l)) {
            s_tr_n++;
            HLOG_I("LOCLSTRACE: tick=%u L=%d r=%d qmax=%d qmin=%d sd=%u need=%d dec=%d flags=%X tk=%d rtt=%d", in.tick, o.lead,
                   o.r, o.qmax, o.qmin, o.tk_pass ? s_st.last_sd : 0u, s_st.need, o.tk_pass ? s_st.last_dec : -1,
                   o.flags_or >> 28, o.tk_pass, s_rtt_last);
        }
        s_tr_l = o.lead;
    }
    if (o.tk_pass && o.qmax > LSARB_KICK_Q && s_spike_logged < 20 && (s_st.n_spike % 100u) == 1u) {
        s_spike_logged++;
        HLOG_I("LOCLSARB: qmax %d > 45 bei Tick %u - kein Rauswurf (Original haette Platz mit vollstem Ring entfernt), "
               "Vorlauf %d, knappster Mitspieler-Ring %d", o.qmax, in.tick, o.lead, o.r);
    }
    la_stats(&in, &o);
}

static int s_mode_ref, s_obs_ref; /* fuer den Thunk (einfache Wortvergleiche) */

__declspec(naked) void loc_lsarb_reg_entry(void)
{
    __asm {
        cmp dword ptr [s_mode_ref], 0
        jne la_newp
        cmp dword ptr [s_obs_ref], 0
        je la_orig
        pushad
        call la_observe
        popad
    la_orig:
        mov ebx, dword ptr ds:[3071A0h]
        push 1D0C5h
        ret
    la_newp:
        pushad
        lea eax, [esp + 30h]
        push eax
        call la_new
        add esp, 4
        popad
        push 1D381h
        ret
    }
}

int loc_lsarb_hud(int *mode, int *lead, int *tk)
{
    LONG t = s_hud_ms;
    if (!s_on || !t || GetTickCount() - (DWORD)t > 2000u) return 0;
    if (mode) *mode = s_mode;
    if (lead) *lead = (int)s_hud_lead;
    if (tk) *tk = (int)s_hud_tk;
    return 1;
}

int loc_lsarb_hud_catchup(int *pace)
{
    LONG t = s_hud_ms;
    if (!s_on || !t || GetTickCount() - (DWORD)t > 2000u) return 0;
    if (pace) *pace = !s_mode ? 200 : (s_pace < 200 && s_cu.pace_eff > s_pace) ? s_cu.pace_eff : s_pace; /* W577: steigt bei langer Phase */
    return (int)s_hud_cu;
}

void loc_lsarb_blame_peers(unsigned slot_mask)
{
    InterlockedExchange(&s_bl_pmask, (LONG)slot_mask);
}

int loc_lsarb_blame(unsigned ms[10], unsigned *all_ms, unsigned *tot_ms, int *self)
{
    LONG t = s_hud_ms;
    int k;
    for (k = 0; k < 10; k++) ms[k] = k < LSARB_MAXP ? (unsigned)s_bl_ms[k] : 0u;
    if (all_ms) *all_ms = (unsigned)s_bl_all;
    if (tot_ms) *tot_ms = (unsigned)s_bl_tot;
    if (self) *self = GI(LA_SELF);
    return s_on && t && GetTickCount() - (DWORD)t <= 2000u;
}

int loc_lsarb_pace(unsigned *tick, unsigned *stallf, unsigned *xtra) /* W859 */
{
    LONG t = s_hud_ms;
    int npl, ok = s_on && t && GetTickCount() - (DWORD)t <= 2000u;
    if (tick) *tick = 0;
    if (stallf) *stallf = 0;
    if (xtra) *xtra = 0;
    if (!ok) return 0;
    __try {
        npl = GI(LA_NPL);
        if (npl < 0) npl = 0;
        if (npl > LSARB_MAXP) npl = LSARB_MAXP;
        if (tick) *tick = G32(LA_TICK);
        if (stallf) *stallf = G32(LA_STALLF);
        if (xtra) *xtra = la_xtra_sum(npl);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = 0;
    }
    return ok;
}

void loc_lsarb_counters(unsigned out[5])
{
    int k;
    for (k = 0; k < 5; k++) out[k] = (unsigned)s_pub[k];
}

int loc_lsarb_install(void)
{
    static const uint8_t orig[6] = {0x8B, 0x1D, 0xA0, 0x71, 0x30, 0x00}; /* mov ebx,[3071A0h] */
    uint8_t *p = (uint8_t *)(uintptr_t)LA_VA;
    int bad;
    s_mode = g_cfg.loc_ls_arbiter > 0 ? 1 : 0;
    s_obs = s_mode || g_cfg.loc_sync > 0;
    lsarb_cfg_default(&s_cfg);
    if (g_cfg.loc_ls_calm) { /* W577: vor loc_ls_opts, damit DIAG-Werte gewinnen */
        s_cfg.add_eps = 2;
        s_cfg.eps_win = 600;
        s_cfg.ep_gap = 20;  /* Stau-Ticks binnen 1 s = eine Phase (Nachliefern nach einem Aussetzer) */
        s_cfg.ep_span = 40; /* nur Phasen bis 2 s zurueckhalten */
        s_cfg.pb_win = 600; /* W707: gescheiterte Absenkung merken (Sperre 60 s, je Fehlschlag x2 bis 8 min) */
        s_cfg.pb_base = 1200;
        s_cfg.pb_max = 9600;
        s_cfg.fast_ovh = 4; /* W868: Stau-Zusatzrahmen (bis add_max) nicht schnell, sondern mit Sperrzeit/Probe abbauen */
        /* low_hold/bf_all bleiben DIAG (0): beide nahmen dem Regler die schnelle Reaktion auf Verlust - mehr Haenger
         * (K_N480, F_N200) bzw. Vorlauf bis zur Kappe (H_N200), LOC_BOOT §109.4 */
    }
    s_pace = g_cfg.loc_ls_catchup < 110 ? 110 : g_cfg.loc_ls_catchup > 200 ? 200 : g_cfg.loc_ls_catchup;
    if (!s_mode) s_pace = 200; /* Originalcode setzt die Schritte selbst */
    bad = lsarb_cfg_parse(&s_cfg, g_cfg.loc_ls_opts);
    if (bad) HLOG_W("LOCLSARB: loc_ls_opts mit %d unbekannten/ungueltigen Teilen (ignoriert)", bad);
    lsarb_reset(&s_st, &s_cfg);
    if (!s_obs) return 0; /* Original ohne Beobachtung: kein Eingriff (der Thunk aus loc_lshook.c springt trotzdem sicher hierher) */
    if (memcmp(p, orig, sizeof orig) == 0) {
        DWORD old;
        intptr_t rel = (intptr_t)(void *)loc_lsarb_reg_entry - (intptr_t)(p + 5);
        VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &old);
        p[0] = 0xE9;
        memcpy(p + 1, &rel, 4);
        p[5] = 0x90;
        VirtualProtect(p, 6, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 6);
    } else if (p[0] != 0xE9) {
        HLOG_E("LOCBYTES LOCLSARB @0x%X: Byte-Mismatch - Regler aus (Original-Lockstep)", LA_VA);
        return 0;
    } /* sonst: Regelungs-Thunk der Lockstep-Haken (loc_lshook.c) liegt dort und springt hierher */
    s_mode_ref = s_mode;
    s_obs_ref = s_obs;
    s_on = 1;
    HLOG_I("LOCLSARB: aktiv @0x%X, Regler %s (loc_ls_arbiter=%d): Lmin %d, Stau %d/%d Ticks, Rahmen weg ab Rest %d "
           "(%d Ticks), Abbau ab Rest %d, Sperre %d..%d, RTT-Reserve %d ms, %s",
           LA_VA, s_mode ? "neu" : "Original (nur Messung)", g_cfg.loc_ls_arbiter, s_cfg.lmin, s_cfg.add_stalls, s_cfg.add_win, s_cfg.drop_rmin, s_cfg.drop_win, s_cfg.fast_rmin, s_cfg.hold0,
           s_cfg.hold_max, s_cfg.need_add_ms,
           s_mode ? "kein Rauswurf nach Warteschlange" : "Original-Regeln inkl. Grenze 45 (@0x1D31D)");
    HLOG_I("LOCLSJIT: Aufholen %s (loc_ls_catchup=%d, Original @0x1D232 = 200), Stau-Zusatzrahmen ab %d Stau-Phasen in %d "
           "Ticks, Untergrenze erst nach %d Ticks, Sperre waechst bei jedem Hin und Her %d, gescheiterte Absenkung gesperrt %d..%d "
           "Ticks (Probe %d, loc_ls_calm=%d), Beinahe-Rauswurf ab Warteschlange %d/45, Stau %d/600, Stille %d/200",
           s_mode ? (s_pace >= 200 ? "Original x2" : "sanft") : "Original x2 (nur Messung)", s_mode ? s_pace : 200,
           s_cfg.add_eps, s_cfg.eps_win, s_cfg.low_hold, s_cfg.bf_all, s_cfg.pb_base, s_cfg.pb_max, s_cfg.pb_win,
           g_cfg.loc_ls_calm, LA_NEAR_Q, LA_NEAR_S, LA_NEAR_C);
    return 1;
}
