/* loc_lsarb_cases.c - LOC-LOCKSTEP-ARBITER: Selbsttest des Pufferreglers (src/loc_lsarb.c), Teil von loc_lsarb_selftest (W887; vorher loc_rbi_selftest).
 *
 * Synthetisch, ohne Spieldaten. Ein Lockstep-Modell nach FUN_0001D4C0/FUN_0001D010 (Durchgang alle 50 ms in fester
 * Phase, Ringe je Spieler, eigener Ring fuellt sich beim Senden, Stau = Durchgang ohne Entnahme, Zusatzrahmen/Rahmen-weg
 * aus dem Rahmen des Taktgebers, TCP-Reihenfolge mit Laufzeit + Schwankung + Spitze) mit zwei Clients. Geprueft:
 *  1. Konfiguration, RTT-Untergrenze mit Hysterese, Taktgeber, Original-Regel @0x1D31D (vollster Ring faellt raus).
 *  2. Beide Seiten wenden Zusatzrahmen/Rahmen-weg im selben Tick an (gleiche Tick->Rahmen-Folge), auch gemischt
 *     (Taktgeber neu, Mitspieler Original und umgekehrt): nur der Taktgeber entscheidet.
 *  3. Neuer Regler: Vorlauf nah ~2, fern ~3-4 Ticks, nie Rauswurf; Original: mehr Vorlauf, Rauswurf bei Spitze. */
#include "loc_lsarb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t u32;

static int s_fail, s_ok;
#define LCHECK(c, ...)                                                                                                 \
    do {                                                                                                               \
        if (c) s_ok++;                                                                                                 \
        else {                                                                                                         \
            s_fail++;                                                                                                  \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                                \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

/* ---- Modell ---- */
#define MQ 512
#define MLOG 14000 /* W868: Tick-Protokoll bis 11 min (vorher 6000 = 5 min) */
typedef struct { u32 flags, set; int arr; } mfr; /* arr = Ankunftszeit (ms) */
typedef struct {
    int newarb;            /* 1 = neuer Regler, 0 = Original */
    mfr q[2][MQ];          /* Ringe je Spieler (FIFO) */
    int qh[2], qt[2];
    u32 tick, stall, sent; /* Spieltick, Stau-Durchgaenge, gesendete eigene Rahmen (= Satznummer) */
    lsarb_cfg cfg;
    lsarb_st st;
    lsarb_ovars ov;
    u32 drop_pending;
    long long lsum;
    u32 ln, kicked;
    u32 stall_seen;        /* W707: Stau-Stand beim letzten Regler-Aufruf (Absacken des Vorlaufs nach Stau) */
    lsarb_bu bu;           /* W868: Pufferwechsel wie im Spiel (Vorlauf 10 Ticks stabil) */
    u32 log_set[MLOG];     /* Tick -> Satz, mit dem der Tick gerechnet wurde */
    uint8_t log_x[MLOG];   /* Tick -> Zusatzrahmen angewandt */
} mcl;

typedef struct { int owd, jit, spike_t0, spike_t1, spike_ms, phase_b, rtt_meas, pb, per, per_len, per_ms, loss_pm;
                 int bl_t0, bl_lo, bl_hi, bl_len; } mlink;
/* W868: Aussetzer der Leitung (beide Richtungen still): ab bl_t0 ms alle bl_lo..bl_hi ms (Zufall, eigener Generator)
 * bl_len ms lang; was in dieser Zeit ankaeme oder gesendet wird, kommt erst nach dem Aussetzer an (TCP-Wiederholung) */
/* pb = Takt B (ms, 0 = 50); W577: per/per_len/per_ms = alle per ms eine kurze Spitze (per_len ms lang +per_ms) */
static int s_m_calm; /* W577: Modell mit loc_ls_calm=1 (add_eps 2 in 600 Ticks) */
static int s_m_trace; /* W868: Entscheidungsspur Taktgeber (Diagnose) */
static const char *s_m_opts; /* W868: loc_ls_opts im Modell (NULL = keine) */
static int s_m_pb;   /* W707: Modell mit gemerkter gescheiterter Absenkung (pb_win 600) */
static int s_m_sag;  /* W707: der Regler liest den eigenen Vorlauf im ersten Tick nach einem Stau eins zu niedrig (Spiel:
                      * der eigene Satz des gestauten Ticks ist schon entnommen; Lauf T250 LOCLSTRACE "L=3 sd=1") */

static u32 s_mr = 0x2468ACE1u;
static int mrnd(int n)
{
    s_mr ^= s_mr << 13;
    s_mr ^= s_mr >> 17;
    s_mr ^= s_mr << 5;
    return n > 0 ? (int)(s_mr % (u32)n) : 0;
}

static int s_last_arr[2];
#define MBL 64
static int s_bl0[MBL], s_bl1[MBL], s_bln; /* W868: Aussetzer-Plan (ms) */
static void m_blip_plan(const mlink *k, int ms)
{
    u32 r = 0x13579BDFu;
    int t = k->bl_t0;
    s_bln = 0;
    if (k->bl_len <= 0 || k->bl_lo <= 0) return;
    while (t < ms && s_bln < MBL) {
        s_bl0[s_bln] = t;
        s_bl1[s_bln] = t + k->bl_len;
        s_bln++;
        r ^= r << 13;
        r ^= r >> 17;
        r ^= r << 5;
        t += k->bl_lo + (k->bl_hi > k->bl_lo ? (int)(r % (u32)(k->bl_hi - k->bl_lo + 1)) : 0);
    }
}
static void m_send(mcl *C, int me, mcl *O, const mlink *k, int now, u32 flags)
{
    mfr f;
    int a;
    f.flags = flags;
    f.set = C->sent++;
    f.arr = now;
    C->q[me][C->qt[me]++ % MQ] = f; /* eigener Ring sofort */
    a = now + k->owd + mrnd(k->jit + 1);
    if (now >= k->spike_t0 && now < k->spike_t1) a += k->spike_ms;
    if (k->per > 0 && (now % k->per) < k->per_len) a += k->per_ms;
    if (k->loss_pm > 0 && mrnd(1000) < k->loss_pm) a += 2 * k->owd + 20; /* W577: Verlust -> Wiederholung nach ~RTT */
    {   /* W868: Aussetzer - gesendet oder ankommend waehrend der Stille -> nach dem Ende (+ einfache Laufzeit) */
        int b;
        for (b = 0; b < s_bln; b++) {
            if (now >= s_bl0[b] && now < s_bl1[b] && a < s_bl1[b] + k->owd) a = s_bl1[b] + k->owd;
            if (a >= s_bl0[b] && a < s_bl1[b]) a = s_bl1[b];
        }
    }
    if (a < s_last_arr[me]) a = s_last_arr[me]; /* TCP: Reihenfolge bleibt */
    s_last_arr[me] = a;
    f.arr = a;
    O->q[me][O->qt[me]++ % MQ] = f;
}

static int m_fill(const mcl *C, int i, int now)
{
    int n = 0, j;
    for (j = C->qh[i]; j < C->qt[i]; j++) {
        if (C->q[i][j % MQ].arr <= now) n++;
        else break;
    }
    return n;
}

/* ein Durchgang von Client me (Platz me, Taktgeber = Platz 0) */
static void m_pass(mcl *C, int me, mcl *O, const mlink *k, int now)
{
    lsarb_in in;
    lsarb_out o;
    int i, extra = 0;
    u32 tkflags = 0, set = 0;
    memset(&in, 0, sizeof in);
    in.npl = 2;
    in.mask = C->kicked ? 0u : 3u;
    in.self = in.local = me;
    for (i = 0; i < 2; i++) in.q[i] = m_fill(C, i, now);
    if (C->kicked) return;
    if (in.q[0] == 0 || in.q[1] == 0) {
        C->stall++;
        return;
    }
    C->lsum += in.q[me];
    C->ln++;
    /* Entnahme (FUN_0001D4C0): ein Satz; Rahmen-weg im Taktgeber-Rahmen -> der Satz verfaellt, der Tick rechnet mit dem
     * naechsten (fehlt der noch, wartet der Tick; ein Zusatzrahmen-Bit bleibt bis zum Tickende gemerkt) */
    for (;;) {
        mfr *t = &C->q[0][C->qh[0] % MQ];
        tkflags = t->flags;
        set = t->set;
        C->qh[0]++;
        C->qh[1]++;
        if (tkflags & LSARB_F_EXTRA) C->drop_pending |= 2u;
        if (!(tkflags & LSARB_F_DROP)) break;
        if (m_fill(C, 0, now) == 0 || m_fill(C, 1, now) == 0) {
            C->stall++;
            return;
        }
    }
    extra = (C->drop_pending & 2u) ? 1 : 0;
    C->drop_pending = 0;
    if (C->tick < (u32)MLOG) {
        C->log_set[C->tick] = set;
        C->log_x[C->tick] = (uint8_t)extra;
    }
    C->tick++;
    in.tick = C->tick;
    in.stall_total = C->stall;
    if (s_m_sag && C->stall != C->stall_seen && in.q[me] > 1) in.q[me]--; /* W707 */
    C->stall_seen = C->stall;
    lsarb_bu_step(&C->bu, in.q[me]); /* W868 */
    /* Rahmenbau (FUN_0001D010) */
    for (i = 0; i <= extra; i++) {
        u32 fl = 0;
        if (C->newarb) {
            if ((in.tick % 20u) == 0) lsarb_need_update(&C->st, &C->cfg, k->rtt_meas);
            lsarb_tk_step(&C->cfg, &C->st, &C->ov, &in, &o);
            if (s_m_trace && me == 0 && o.tk_pass && C->st.last_dec)
                printf("    T t=%6d tick=%5u dec=%d L=%d r=%d sd=%u floor=%d hold=%d pb=%d/%u eps=%u\n", now, in.tick, C->st.last_dec, o.lead, o.r,
                       C->st.last_sd, C->st.need, C->st.hold, C->st.pb_block, C->st.pb_until, C->st.ep_n);
        } else {
            lsarb_orig_step(&C->ov, &in, &o);
        }
        fl = o.flags_or;
        if (o.mask_clear) {
            fl |= o.mask_clear << 1; /* Markierung im Modell: Rauswurf */
            C->kicked = 1;
            O->kicked = 1; /* alle Clients entfernen beim Entnehmen dieses Rahmens */
        }
        m_send(C, me, O, k, now, fl);
    }
}

typedef struct { double la, lb; u32 sa, sb, kicked, ticks, same, xa, drops, adds, pbf, lchg, fast, addst, bup, bdn, calm, rel; } mres; /* W707: + Entscheidungen */

static void m_run(const mlink *k, int new_a, int new_b, int ms, mres *r)
{
    static mcl A, B;
    int t, i, L0, delay0;
    memset(&A, 0, sizeof A);
    memset(&B, 0, sizeof B);
    s_mr = 0x2468ACE1u;
    s_last_arr[0] = s_last_arr[1] = 0;
    m_blip_plan(k, ms); /* W868 */
    A.newarb = new_a;
    B.newarb = new_b;
    lsarb_cfg_default(&A.cfg);
    lsarb_cfg_default(&B.cfg);
    if (s_m_calm) {
        A.cfg.add_eps = B.cfg.add_eps = 2;
        A.cfg.eps_win = B.cfg.eps_win = 600;
        A.cfg.ep_gap = B.cfg.ep_gap = 20;
        A.cfg.ep_span = B.cfg.ep_span = 40;
    }
    if (s_m_pb) A.cfg.pb_win = B.cfg.pb_win = 600; /* W707 */
    if (s_m_opts) { /* W868: zusaetzliche Reglerwerte (wie loc_ls_opts) */
        lsarb_cfg_parse(&A.cfg, s_m_opts);
        lsarb_cfg_parse(&B.cfg, s_m_opts);
    }
    lsarb_reset(&A.st, &A.cfg);
    lsarb_reset(&B.st, &B.cfg);
    delay0 = (k->owd < 100 ? 100 : k->owd) / 50; /* clamp(Ping = RTT/2, 100, 5000)/50 */
    A.ov.D = B.ov.D = A.ov.delay0 = B.ov.delay0 = delay0;
    L0 = delay0 + 2;
    for (i = 0; i < L0; i++) { /* Vorlauf beim Start (FUN_0001D3D0) */
        m_send(&A, 0, &B, k, 0, 0);
        m_send(&B, 1, &A, k, k->phase_b, 0);
    }
    for (t = 50; t < ms; t += 1) {
        if (t % 50 == 0) m_pass(&A, 0, &B, k, t);
        if ((t - k->phase_b) % (k->pb > 0 ? k->pb : 50) == 0 && t > k->phase_b) m_pass(&B, 1, &A, k, t);
    }
    memset(r, 0, sizeof *r);
    r->la = A.ln ? (double)A.lsum / A.ln : 0;
    r->lb = B.ln ? (double)B.lsum / B.ln : 0;
    r->sa = A.stall;
    r->sb = B.stall;
    r->kicked = A.kicked || B.kicked;
    r->ticks = A.tick < B.tick ? A.tick : B.tick;
    r->drops = A.st.n_drop + A.st.n_fast;
    r->adds = A.st.n_add + A.st.n_add_rtt;
    r->pbf = A.st.n_pb_fail;
    r->fast = A.st.n_fast;
    r->addst = A.st.n_add;
    r->lchg = r->drops + r->adds;
    r->bup = A.bu.up; /* W868 */
    r->bdn = A.bu.dn;
    r->calm = A.st.n_calm;
    r->rel = A.st.n_fast_held;
    r->same = 1;
    for (i = 0; i < (int)r->ticks && i < MLOG; i++) {
        if (A.log_set[i] != B.log_set[i] || A.log_x[i] != B.log_x[i]) { r->same = 0; break; }
        r->xa += A.log_x[i];
    }
}

/* W707 NET-POLISH: gescheiterte Absenkung merken (Taktgeber, synthetische Folge) */
static int t7_step(const lsarb_cfg *c, lsarb_st *st, lsarb_ovars *ov, u32 tick, int L, int r, u32 stall)
{
    lsarb_in in;
    lsarb_out o;
    memset(&in, 0, sizeof in);
    in.npl = 2;
    in.mask = 3u;
    in.self = in.local = 0;
    in.q[0] = L;
    in.q[1] = r;
    in.tick = tick;
    in.stall_total = stall;
    lsarb_tk_step(c, st, ov, &in, &o);
    return (int)(o.flags_or >> 28);
}

static void unit_w707(void)
{
    lsarb_cfg c;
    lsarb_st st;
    lsarb_ovars ov;
    u32 tk, stall, tfail, first = 0;
    int pass, f, k, drops;
    for (pass = 0; pass < 2; pass++) { /* 0 = mit Merken (pb_win 600), 1 = alt (pb_win 0) */
        lsarb_cfg_default(&c);
        LCHECK(c.pb_win == 0 && c.pb_base == 1200 && c.pb_max == 9600, "W707: Standard pb_win/pb_base/pb_max");
        if (pass == 0) LCHECK(lsarb_cfg_parse(&c, "pb_win=600") == 0 && c.pb_win == 600, "W707: pb_win lesbar");
        lsarb_reset(&st, &c);
        memset(&ov, 0, sizeof ov);
        lsarb_need_update(&st, &c, 300); /* Untergrenze 4 */
        LCHECK(st.need == 4, "W707: Untergrenze %d statt 4", st.need);
        stall = 0;
        drops = 0;
        for (tk = 1; tk < 400; tk++) {
            if (t7_step(&c, &st, &ov, tk, 5, 2, stall) & 1) { /* Rahmen weg = Bit 28 */
                drops++;
                first = tk;
                break;
            }
        }
        LCHECK(drops == 1 && (pass == 1 || st.pb_lvl == 4), "W707: erste Absenkung 5 -> 4 als Probe (%d, Stufe %d)", drops,
               st.pb_lvl);
        for (tk++; tk < first + 60; tk++) t7_step(&c, &st, &ov, tk, 4, 1, stall);
        stall++; /* Stau, der Taktgeber liest den Vorlauf eins zu niedrig -> Zusatzrahmen wegen der Untergrenze */
        f = t7_step(&c, &st, &ov, tk, 3, 1, stall);
        tfail = tk++;
        LCHECK(f & 4, "W707: Stau nach der Absenkung hebt sofort an (Sicherheit unveraendert)");
        if (pass == 0)
            LCHECK(st.n_pb_fail == 1 && st.pb_block == 4 && st.pb_back == 1200 && st.pb_until == tfail + 1200,
                   "W707: gescheiterte Probe gemerkt (Fehlschlaege %u, Stufe %d, Sperre %d)", st.n_pb_fail, st.pb_block,
                   st.pb_back);
        else
            LCHECK(st.n_pb_fail == 0 && st.pb_block == 0, "W707: pb_win 0 merkt nichts (alt)");
        drops = 0;
        for (; tk < tfail + 1100; tk++)
            if (t7_step(&c, &st, &ov, tk, 5, 2, stall) & 1) drops++;
        if (pass == 0) {
            LCHECK(drops == 0 && st.n_pb_held == 1, "W707: gesperrte Stufe nicht erneut probiert (%d, gehalten %u)", drops,
                   st.n_pb_held);
            for (; tk < tfail + 1400 && !drops; tk++)
                if (t7_step(&c, &st, &ov, tk, 5, 2, stall) & 1) drops++;
            LCHECK(drops == 1 && st.pb_lvl == 4 && st.pb_block == 0, "W707: nach Ablauf der Sperre neue Probe");
            for (k = 0; k < 30; k++, tk++) t7_step(&c, &st, &ov, tk, 4, 1, stall);
            stall++;
            t7_step(&c, &st, &ov, tk++, 3, 1, stall);
            LCHECK(st.n_pb_fail == 2 && st.pb_back == 2400, "W707: zweiter Fehlschlag verdoppelt die Sperre (%d)", st.pb_back);
            lsarb_need_update(&st, &c, 150); /* RTT-Schaetzung sinkt kurz: Untergrenze 2, Sperre bleibt (Lauf B300n) */
            LCHECK(st.need == 2 && st.pb_block == 4 && st.pb_back == 2400, "W707: schwankende Untergrenze hebt die Sperre nicht auf");
            st.pb_back = 2400; /* gehaltene Probe halbiert */
            st.pb_lvl = 3;
            st.pb_t = tk;
            for (k = 0; k < 700; k++, tk++) t7_step(&c, &st, &ov, tk, 3, 1, stall);
            LCHECK(st.pb_lvl == 0 && st.pb_back == 1200, "W707: gehaltene Probe halbiert die Sperre (%d)", st.pb_back);
            for (k = 0; k < 40; k++) { /* Sperre waechst nie ueber pb_max */
                st.pb_lvl = 3;
                st.pb_t = tk;
                t7_step(&c, &st, &ov, tk++, 1, 1, ++stall);
                for (f = 0; f < 30; f++, tk++) t7_step(&c, &st, &ov, tk, 4, 1, stall);
            }
            LCHECK(st.pb_back == 9600, "W707: Sperre begrenzt auf pb_max (%d)", st.pb_back);
        } else {
            LCHECK(drops >= 1, "W707: alt - dieselbe Stufe wird nach ~5 s erneut probiert (Pendel, %d)", drops);
        }
    }
}

/* W577 NET-JITTER: Aufhol-Tempo je Bild, Pufferwechsel-Zaehler, Optionen */
static void unit_w577(void)
{
    lsarb_cu cu;
    lsarb_bu bu;
    lsarb_cfg c;
    int f, x2 = 0, st, i;
    lsarb_cfg_default(&c);
    LCHECK(c.add_eps == 1 && c.eps_win == 600, "W577: Standard add_eps/eps_win falsch (%d/%d)", c.add_eps, c.eps_win);
    LCHECK(lsarb_cfg_parse(&c, "add_eps=2,eps_win=150") == 0 && c.add_eps == 2 && c.eps_win == 150, "W577: add_eps/eps_win");
    /* x1,25: 40 Bilder mit Aufholwunsch -> 10 Bilder mit zwei Schritten; zweiter Aufruf im selben Bild gleich */
    lsarb_cu_reset(&cu);
    for (f = 1; f <= LSARB_CU_ESC; f++) {
        st = lsarb_cu_step(&cu, 125, (u32)f, 1);
        LCHECK(lsarb_cu_step(&cu, 125, (u32)f, 1) == st && lsarb_cu_step(&cu, 125, (u32)f, 0) == st,
               "W577: Aufrufe im selben Bild liefern verschiedene Schritte (Bild %d)", f);
        if (st == 2) x2++;
        if (f == 1) LCHECK(st == 2, "W577: erstes Bild einer Aufhol-Phase ohne Zusatzschritt");
    }
    LCHECK(x2 == 10 && cu.xsteps == 10u && cu.ph_n == 1u && cu.want_frames == 40u && cu.ph_max == 40u,
           "W577: x1,25 ergab %d Doppelschritte (Phasen %u, Bilder %u)", x2, cu.ph_n, cu.want_frames);
    /* lange Phase: Tempo steigt bis 200 (nach 2 s + 3 Stufen zu 1 s), danach jedes Bild zwei Schritte */
    for (; f <= LSARB_CU_ESC + 4 * LSARB_CU_ESC_STEP; f++) lsarb_cu_step(&cu, 125, (u32)f, 1);
    for (x2 = 0, i = 0; i < 20; i++, f++) x2 += lsarb_cu_step(&cu, 125, (u32)f, 1) == 2;
    LCHECK(x2 == 20 && cu.pace_eff == 200, "W577: lange Aufhol-Phase nicht auf x2 gestiegen (%d/20, Tempo %d)", x2,
           cu.pace_eff);
    /* Phase endet erst nach LSARB_CU_GAP Bildern ohne Wunsch, danach neue Phase */
    for (i = 0; i < LSARB_CU_GAP - 1; i++) lsarb_cu_step(&cu, 125, (u32)(f++), 0);
    LCHECK(cu.on == 1, "W577: Phase endet zu frueh");
    lsarb_cu_step(&cu, 125, (u32)(f++), 0);
    LCHECK(cu.on == 0, "W577: Phase endet nicht");
    lsarb_cu_step(&cu, 125, (u32)(f++), 1);
    LCHECK(cu.ph_n == 2u, "W577: zweite Phase nicht gezaehlt");
    /* Original (200): je Aufruf want ? 2 : 1, kein Guthaben */
    lsarb_cu_reset(&cu);
    LCHECK(lsarb_cu_step(&cu, 200, 7u, 1) == 2 && lsarb_cu_step(&cu, 200, 7u, 0) == 1 && lsarb_cu_step(&cu, 200, 8u, 1) == 2,
           "W577: Tempo 200 entspricht nicht dem Original (0x1D0D4/0x1D232)");
    lsarb_cu_reset(&cu);
    for (f = 1; f <= 40; f++) lsarb_cu_step(&cu, 200, (u32)f, 1);
    LCHECK(cu.xsteps == 40u, "W577: Tempo 200 zaehlt %u statt 40 Zusatzschritte", cu.xsteps);
    /* Pufferwechsel: erst nach LSARB_BU_HOLD Ticks auf dem neuen Wert; kurzes Zucken zaehlt nicht */
    memset(&bu, 0, sizeof bu);
    lsarb_bu_step(&bu, 3);
    for (i = 0; i < 5; i++) lsarb_bu_step(&bu, 4);
    for (i = 0; i < 20; i++) lsarb_bu_step(&bu, 3);
    LCHECK(bu.up == 0u && bu.dn == 0u, "W577: kurzes Zucken als Pufferwechsel gezaehlt");
    for (i = 0; i < LSARB_BU_HOLD; i++) lsarb_bu_step(&bu, 5);
    for (i = 0; i < LSARB_BU_HOLD; i++) lsarb_bu_step(&bu, 4);
    LCHECK(bu.up == 1u && bu.up_t == 2u && bu.dn == 1u && bu.dn_t == 1u && bu.stable == 4,
           "W577: Pufferwechsel %u(+%u)/%u(-%u) L=%d", bu.up, bu.up_t, bu.dn, bu.dn_t, bu.stable);
    { /* bf_all: Rauf wegen der Untergrenze 20 s nach einem Runter verdoppelt die Sperre (Pendel), alt nicht */
        int h;
        for (h = 0; h < 2; h++) {
            lsarb_st s3;
            lsarb_ovars o3;
            lsarb_in in3;
            lsarb_out ou;
            int t, drop_t = -1, add_t = -1;
            lsarb_cfg_default(&c);
            c.bf_all = h;
            lsarb_reset(&s3, &c);
            memset(&o3, 0, sizeof o3);
            lsarb_need_update(&s3, &c, 266); /* Untergrenze 4 */
            memset(&in3, 0, sizeof in3);
            in3.npl = 2;
            in3.mask = 3;
            in3.self = in3.local = 0;
            in3.q[1] = 3;
            for (t = 1; t <= 700; t++) {
                in3.tick = (u32)t;
                in3.q[0] = drop_t < 0 ? 5 : (t < drop_t + 400 ? 4 : 3); /* Ueberhang -> Rahmen weg; 20 s spaeter Absacken */
                lsarb_tk_step(&c, &s3, &o3, &in3, &ou);
                if ((ou.flags_or & LSARB_F_DROP) && drop_t < 0) drop_t = t;
                if ((ou.flags_or & LSARB_F_EXTRA) && add_t < 0 && drop_t > 0) add_t = t;
            }
            LCHECK(drop_t > 0 && add_t == drop_t + 400, "W577 bf_all=%d: Ablauf (Runter %d, Rauf %d)", h, drop_t, add_t);
            LCHECK(h ? (s3.hold == 2 * c.hold0 && s3.n_bf == 1u) : (s3.hold == c.hold0 && s3.n_bf == 0u),
                   "W577 bf_all=%d: Sperre %d (Verdopplungen %u)", h, s3.hold, s3.n_bf);
        }
    }
    { /* ep_gap: ein kurzer Aussetzer staut beim Nachliefern mehrmals (Stau bei Tick 100, 105, 110) - mit ep_gap 20 eine
       * Phase (kein Zusatzrahmen), mit ep_gap 1 drei Phasen (Zusatzrahmen); anhaltender Stau (> ep_span) hebt an */
        int h;
        for (h = 0; h < 3; h++) {
            lsarb_st s4;
            lsarb_ovars o4;
            lsarb_in in4;
            lsarb_out ou;
            int t, adds = 0;
            u32 stall = 0;
            lsarb_cfg_default(&c);
            c.add_eps = 2;
            c.ep_gap = h ? 20 : 1;
            c.ep_span = 40;
            lsarb_reset(&s4, &c);
            memset(&o4, 0, sizeof o4);
            lsarb_need_update(&s4, &c, 266); /* Untergrenze 4 */
            memset(&in4, 0, sizeof in4);
            in4.npl = 2;
            in4.mask = 3;
            in4.self = in4.local = 0;
            in4.q[0] = 4;
            in4.q[1] = 2;
            for (t = 1; t <= 300; t++) {
                in4.tick = (u32)t;
                if (t == 100 || t == 105 || t == 110 || (h == 2 && t > 110 && t < 200 && t % 5 == 0)) stall += 3;
                in4.stall_total = stall;
                lsarb_tk_step(&c, &s4, &o4, &in4, &ou);
                if (ou.flags_or & LSARB_F_EXTRA) adds++;
            }
            if (h == 0) LCHECK(adds >= 1, "W577 ep_gap 1: drei Phasen ohne Zusatzrahmen");
            else if (h == 1) LCHECK(adds == 0 && s4.n_calm >= 1u, "W577 ep_gap 20: kurzer Aussetzer hob an (%d)", adds);
            else LCHECK(adds >= 1, "W577 ep_gap 20: anhaltender Stau (> 2 s) ohne Zusatzrahmen");
        }
    }
    { /* einzelner Aussetzer mit Absacken des Vorlaufs (Tick 100: Stau, L 3 statt 4 bis Tick 103): ruhig kein Zusatzrahmen,
       * alt sofort; bleibt L danach unter der Untergrenze, hebt auch ruhig an */
        int h;
        for (h = 0; h < 3; h++) {
            lsarb_st s5;
            lsarb_ovars o5;
            lsarb_in in5;
            lsarb_out ou;
            int t, adds = 0;
            u32 stall = 0;
            lsarb_cfg_default(&c);
            if (h) {
                c.add_eps = 2;
                c.ep_gap = 20;
                c.ep_span = 40;
            }
            lsarb_reset(&s5, &c);
            memset(&o5, 0, sizeof o5);
            lsarb_need_update(&s5, &c, 266); /* Untergrenze 4 */
            memset(&in5, 0, sizeof in5);
            in5.npl = 2;
            in5.mask = 3;
            in5.self = in5.local = 0;
            in5.q[1] = 2;
            for (t = 1; t <= 300; t++) {
                in5.tick = (u32)t;
                if (t == 100) stall += 5;
                in5.stall_total = stall;
                in5.q[0] = (t >= 100 && t <= 103) || (h == 2 && t >= 100) ? 3 : 4;
                lsarb_tk_step(&c, &s5, &o5, &in5, &ou);
                if (ou.flags_or & LSARB_F_EXTRA) adds++;
            }
            if (h == 0) LCHECK(adds >= 1, "W577 Absacken alt: kein Zusatzrahmen");
            else if (h == 1) LCHECK(adds == 0 && s5.n_calm >= 1u, "W577 Absacken ruhig: Zusatzrahmen (%d)", adds);
            else LCHECK(adds >= 1, "W577 Absacken ruhig, L bleibt darunter: kein Zusatzrahmen");
        }
    }
    { /* low_hold: kurzes Absacken unter die Untergrenze (nach einem Stau) hebt nicht an, anhaltendes schon; 0 = sofort */
        static const int kHold[2] = {0, 20};
        int h;
        for (h = 0; h < 2; h++) {
            lsarb_st s2;
            lsarb_ovars o2;
            lsarb_in in2;
            lsarb_out ou;
            int t, first = -1;
            lsarb_cfg_default(&c);
            c.low_hold = kHold[h];
            lsarb_reset(&s2, &c);
            memset(&o2, 0, sizeof o2);
            lsarb_need_update(&s2, &c, 266); /* Untergrenze 4 */
            memset(&in2, 0, sizeof in2);
            in2.npl = 2;
            in2.mask = 3;
            in2.self = in2.local = 0;
            in2.q[1] = 3;
            for (t = 1; t <= 60; t++) {
                in2.tick = (u32)t;
                in2.q[0] = (t <= 10 || (t > 15 && t <= 25)) ? 4 : 3; /* 5 Ticks drunter, dann 10 Ticks gut, dann dauerhaft */
                lsarb_tk_step(&c, &s2, &o2, &in2, &ou);
                if ((ou.flags_or & LSARB_F_EXTRA) && first < 0) first = t;
            }
            if (h == 0) LCHECK(first == 11, "W577 low_hold 0: Zusatzrahmen bei Tick %d statt sofort (11)", first);
            else LCHECK(first == 26 + 20 && s2.n_low_held == 2u, "W577 low_hold 20: Zusatzrahmen bei Tick %d (erwartet 46), "
                        "gehalten %u", first, s2.n_low_held);
        }
    }
}

static void unit_tests(void)
{
    lsarb_cfg c;
    lsarb_st st;
    lsarb_ovars ov;
    lsarb_in in;
    lsarb_out o;
    lsarb_cfg_default(&c);
    LCHECK(lsarb_cfg_parse(&c, "lmin=3,drop_rmin=4;hold0=50") == 0 && c.lmin == 3 && c.drop_rmin == 4 && c.hold0 == 50,
           "loc_ls_opts nicht uebernommen");
    LCHECK(lsarb_cfg_parse(&c, "foo=1,lmin") == 2, "ungueltige Teile nicht gezaehlt");
    lsarb_cfg_default(&c);
    lsarb_reset(&st, &c);
    LCHECK(lsarb_need_update(&st, &c, 34) == 2, "Untergrenze nah (RTT 30 + 2x2) != 2");
    LCHECK(lsarb_need_update(&st, &c, 186) == 3, "Untergrenze fern (RTT 170 + 2x8) != 3");
    LCHECK(lsarb_need_update(&st, &c, 266) == 4, "Untergrenze Uebersee (RTT 250 + 2x8) != 4");
    LCHECK(lsarb_need_update(&st, &c, 245) == 4, "Hysterese: 245 ms muss bei 4 bleiben");
    LCHECK(lsarb_need_update(&st, &c, 205) == 3, "Hysterese: 205 ms muss auf 3");
    LCHECK(lsarb_need_update(&st, &c, -1) == 2, "RTT unbekannt -> Lmin");
    LCHECK(lsarb_timekeeper(4, 0xCu) == 2 && lsarb_timekeeper(2, 0) == -1, "Taktgeber falsch");
    /* Original-Regel @0x1D31D: der Taktgeber mit vollstem Ring nimmt sich selbst aus der Maske */
    memset(&ov, 0, sizeof ov);
    ov.D = ov.delay0 = 2;
    memset(&in, 0, sizeof in);
    in.npl = 2;
    in.mask = 3;
    in.self = in.local = 0;
    in.q[0] = 47;
    in.q[1] = 3;
    in.tick = 101;
    lsarb_orig_step(&ov, &in, &o);
    LCHECK(o.tk_pass && o.mask_clear == 1u, "Original: Platz 0 (vollster Ring) muesste fallen (0x%X)", o.mask_clear);
    in.self = in.local = 1; /* gleiche Lage, aber wir sind nicht Taktgeber: keine Entscheidung */
    memset(&ov, 0, sizeof ov);
    ov.D = ov.delay0 = 2;
    lsarb_orig_step(&ov, &in, &o);
    LCHECK(!o.tk_pass && o.mask_clear == 0u, "Original: Nicht-Taktgeber darf nicht entscheiden");
    /* neu: gleiche Lage -> kein Rauswurf, Abbau */
    memset(&ov, 0, sizeof ov);
    lsarb_reset(&st, &c);
    in.self = in.local = 0;
    lsarb_tk_step(&c, &st, &ov, &in, &o);
    LCHECK(o.mask_clear == 0u && st.n_spike == 1u, "neu: Rauswurf oder Spitze nicht gezaehlt");
    { /* W643: Solo (ein Platz, allein) - Start-Vorlauf 5 auf lsolo 1 abbauen; zwei Plaetze allein (Mitspieler weg): nichts */
        int t, drops = 0, reach = -1, npl;
        for (npl = 1; npl <= 2; npl++) {
            lsarb_cfg_default(&c);
            lsarb_reset(&st, &c);
            memset(&ov, 0, sizeof ov);
            memset(&in, 0, sizeof in);
            in.npl = npl;
            in.mask = 1;
            in.self = in.local = 0;
            in.q[0] = 5;
            drops = 0;
            reach = -1;
            for (t = 0; t < 200; t++) {
                in.tick = 1000u + (u32)t;
                lsarb_tk_step(&c, &st, &ov, &in, &o);
                if (o.flags_or & LSARB_F_DROP) { in.q[0]--; drops++; }
                LCHECK(!(o.flags_or & LSARB_F_EXTRA), "W643 Solo: kein Zusatzrahmen (npl %d, Tick %d)", npl, t);
                if (in.q[0] == c.lsolo && reach < 0) reach = t;
            }
            if (npl == 1)
                LCHECK(drops == 4 && in.q[0] == 1 && reach >= 0 && reach <= 4 * (c.fast_cd + 1) && st.n_solo == 4u,
                       "W643 Solo: Vorlauf 5 -> 1 (drops %d, L %d, erreicht Tick %d)", drops, in.q[0], reach);
            else
                LCHECK(drops == 0 && in.q[0] == 5, "W643 zwei Plaetze allein: Vorlauf bleibt (drops %d)", drops);
        }
        lsarb_cfg_default(&c);
        LCHECK(c.lsolo == 1 && lsarb_cfg_parse(&c, "lsolo=0") == 0 && c.lsolo == 0, "W643 lsolo Standard/Parse");
    }
    unit_w577();
    unit_w707();
}

static void scen(const char *name, const mlink *k, int ms, double lmax_new, double lmin_gain)
{
    mres ro, rn, rm1, rm2;
    m_run(k, 0, 0, ms, &ro);
    m_run(k, 1, 1, ms, &rn);
    m_run(k, 1, 0, ms, &rm1); /* Taktgeber neu, Mitspieler Original */
    m_run(k, 0, 1, ms, &rm2); /* Taktgeber Original, Mitspieler neu */
    printf("  %-22s Original: L %.2f/%.2f Stau %u/%u Ticks %u Zusatz %u %s | neu: L %.2f/%.2f Stau %u/%u Ticks %u Zusatz %u"
           " %s\n",
           name, ro.la, ro.lb, ro.sa, ro.sb, ro.ticks, ro.xa, ro.kicked ? "RAUSWURF" : "-", rn.la, rn.lb, rn.sa, rn.sb,
           rn.ticks, rn.xa, rn.kicked ? "RAUSWURF" : "-");
    LCHECK(ro.same && rn.same && rm1.same && rm2.same, "%s: Seiten wenden Rahmen nicht im selben Tick an", name);
    LCHECK(!rn.kicked && !rm1.kicked, "%s: neuer Regler warf jemanden raus", name);
    LCHECK(rm1.ticks == rn.ticks && rm1.sa == rn.sa && rm1.xa == rn.xa,
           "%s: Mitspieler-Schalter aenderte das Ergebnis (nur der Taktgeber zaehlt)", name);
    LCHECK(rm2.ticks == ro.ticks && rm2.sa == ro.sa && rm2.kicked == ro.kicked,
           "%s: Mitspieler-Schalter aenderte das Original-Ergebnis", name);
    LCHECK(rn.la <= lmax_new, "%s: Vorlauf neu %.2f > %.2f", name, rn.la, lmax_new);
    if (!ro.kicked) {
        LCHECK(rn.la <= ro.la + 0.15, "%s: neu (%.2f) mehr Vorlauf als Original (%.2f)", name, rn.la, ro.la);
        if (lmin_gain > 0.0)
            LCHECK(rn.la + lmin_gain <= ro.la, "%s: neu (%.2f) nicht um %.1f unter Original (%.2f)", name, rn.la, lmin_gain, ro.la);
        LCHECK(rn.sa + rn.sb <= ro.sa + ro.sb + 20u, "%s: neu mehr Stau (%u/%u) als Original (%u/%u)", name, rn.sa, rn.sb, ro.sa, ro.sb);
    }
    LCHECK(rn.ticks + 60u >= (ro.kicked ? 0u : ro.ticks) * 98u / 100u, "%s: neu zu langsam (%u Ticks vs. %u)", name, rn.ticks, ro.ticks);
}

/* W868 LOC-LOCKSTEP-PUFFER: Spielregler (loc_ls_calm=1 inkl. W707-Merken, Absacken nach Stau) auf Leitungen 20/80/200/300 ms
 * ohne und mit Jitter bzw. Aussetzern (1,5 s alle 30-50 s, wie W855), je 10 min. Vorher = Spielwerte bis W855, nachher =
 * mit den W868-Werten (opts). */
typedef struct { const char *name; int owd, jit, lpm, bl; } w868p;
static const w868p W868P[] = {
    {"20 ms", 10, 2, 0, 0},          {"80 ms", 40, 5, 0, 0},          {"80 ms J15", 40, 15, 0, 0},
    {"200 ms J20", 100, 20, 0, 0},   {"300 ms J30", 150, 30, 0, 0},   {"300 ms J30 V5", 150, 30, 5, 0},
    {"20 ms Auss.", 10, 2, 0, 1},   {"80 ms Auss.", 40, 5, 0, 1},    {"200 ms J20 Auss.", 100, 20, 0, 1},
    {"300 ms J30 Auss.", 150, 30, 0, 1}, {"300 ms J30 V5 Auss.", 150, 30, 5, 1},
    {"80 ms V5", 40, 5, 5, 0},       {"200 ms J20 V5", 100, 20, 5, 0}, {"200 ms J20 V5 Auss.", 100, 20, 5, 1},
};
static void w868_run(const w868p *p, const char *opts, int peer_new, mres *r)
{
    mlink k;
    memset(&k, 0, sizeof k);
    k.owd = p->owd; k.jit = p->jit; k.phase_b = 23; k.rtt_meas = 2 * p->owd + 2 * p->jit; k.loss_pm = p->lpm;
    if (p->bl) { k.bl_t0 = 20000; k.bl_lo = 30000; k.bl_hi = 50000; k.bl_len = 1500; }
    s_m_calm = s_m_pb = s_m_sag = 1;
    s_m_opts = opts;
    m_run(&k, 1, peer_new, 600000, r);
    s_m_calm = s_m_pb = s_m_sag = 0;
    s_m_opts = NULL;
}
static void w868_cases(void)
{
    int i;
    {   /* Einheit: Standard aus, lesbar; Taktgeber mit L = Untergrenze + 2 und viel Reserve baut nicht schnell ab (Sperrzeit) */
        lsarb_cfg c;
        lsarb_st st;
        lsarb_ovars ov;
        u32 tk;
        int f, fast0 = 0, fast1 = 0;
        lsarb_cfg_default(&c);
        LCHECK(c.fast_ovh == 0, "W868: fast_ovh Standard %d statt 0", c.fast_ovh);
        for (i = 0; i < 2; i++) {
            lsarb_cfg_default(&c);
            if (i) LCHECK(lsarb_cfg_parse(&c, "fast_ovh=4") == 0 && c.fast_ovh == 4, "W868: fast_ovh nicht lesbar");
            lsarb_reset(&st, &c);
            memset(&ov, 0, sizeof ov);
            lsarb_need_update(&st, &c, 300); /* Untergrenze 4 */
            st.last_add = 1;                 /* eben angehoben: Sperrzeit hold0 = 100 Ticks */
            for (tk = 2; tk < 60; tk++) {
                f = t7_step(&c, &st, &ov, tk, 6, 6, 0);
                if (f & 1) { if (i) fast1++; else fast0++; }
            }
        }
        LCHECK(fast0 >= 1 && fast1 == 0 && st.n_fast_held == 1,
               "W868: kleiner Ueberhang alt schnell abgebaut (%d), mit fast_ovh gehalten (%d, gezaehlt %u)", fast0, fast1,
               st.n_fast_held);
    }
    const char *tr = getenv("W868_TRACE"), *nopt = getenv("W868_OPTS") ? getenv("W868_OPTS") : "fast_ovh=4";
    printf("  W868 Spielregler 10 min: Pufferwechsel rauf/runter, mittlerer Vorlauf L, Stau A/B, Zusatz Stau/Untergrenze, Abbau schnell\n");
    for (i = 0; i < (int)(sizeof W868P / sizeof W868P[0]); i++) {
        mres ro, rn, rnm;
        const w868p *p = &W868P[i];
        s_m_trace = tr && atoi(tr) == i + 1;
        w868_run(p, NULL, 1, &ro);
        s_m_trace = tr && atoi(tr) == -(i + 1);
        w868_run(p, nopt, 1, &rn);
        s_m_trace = 0;
        w868_run(p, nopt, 0, &rnm); /* Mitspieler alt: nur der Taktgeber zaehlt */
        printf("  W868 %-19s vorher: Wechsel %2u/%2u L %.2f Stau %3u/%3u Zusatz %2u/%u schnell %2u | nachher: Wechsel %2u/%2u L %.2f "
               "Stau %3u/%3u Zusatz %2u/%u schnell %2u Fehlschl. %u%s",
               p->name, ro.bup, ro.bdn, ro.la, ro.sa, ro.sb, ro.addst, ro.adds - ro.addst, ro.fast, rn.bup, rn.bdn, rn.la, rn.sa,
               rn.sb, rn.addst, rn.adds - rn.addst, rn.fast, rn.pbf, "\n");
        LCHECK(ro.same && rn.same && rnm.same && !ro.kicked && !rn.kicked && !rnm.kicked, "W868 %s: abweichend oder Rauswurf", p->name);
        LCHECK(rnm.xa == rn.xa && rnm.ticks == rn.ticks, "W868 %s: Mitspieler-Schalter aenderte das Ergebnis", p->name);
        LCHECK(rn.bup + rn.bdn <= ro.bup + ro.bdn, "W868 %s: mehr Pufferwechsel (%u vs. %u)", p->name, rn.bup + rn.bdn,
               ro.bup + ro.bdn);
        LCHECK(rn.sa + rn.sb <= ro.sa + ro.sb + 10u, "W868 %s: mehr Stau (%u/%u vs. %u/%u)", p->name, rn.sa, rn.sb, ro.sa, ro.sb);
        LCHECK(rn.ticks + 20u >= ro.ticks, "W868 %s: langsamer (%u vs. %u Ticks)", p->name, rn.ticks, ro.ticks);
        if (ro.fast < 10u) /* gute Leitungen (auch Jitter, Aussetzer, wenig Verlust): kein Pendel, Eingabe-Latenz unveraendert */
            LCHECK(rn.la <= ro.la + 0.02 && rn.bup + rn.bdn == ro.bup + ro.bdn,
                   "W868 %s: ohne Pendel veraendert (Vorlauf %.2f vs. %.2f, Wechsel %u vs. %u)", p->name, rn.la, ro.la,
                   rn.bup + rn.bdn, ro.bup + ro.bdn);
        else /* Verlust bei 200/300 ms (Pendel ueber den schnellen Abbau): Wechsel hoechstens 60 %, Stau hoechstens 80 %, Vorlauf
              * hoechstens +2,5 Ticks */
            LCHECK(10u * (rn.bup + rn.bdn) <= 6u * (ro.bup + ro.bdn) && 10u * (rn.sa + rn.sb) <= 8u * (ro.sa + ro.sb) &&
                       rn.la <= ro.la + 2.5,
                   "W868 %s: Wechsel %u (vorher %u), Stau %u (vorher %u), Vorlauf %.2f (vorher %.2f)", p->name, rn.bup + rn.bdn,
                   ro.bup + ro.bdn, rn.sa + rn.sb, ro.sa + ro.sb, rn.la, ro.la);
    }
}

int lsarb_selftest(int *ok)
{
    mlink k;
    printf("LOC-LOCKSTEP-ARBITER (loc_lsarb): Einheiten + Lockstep-Modell (2 Clients, Taktgeber Platz 0)\n");
    unit_tests();
    memset(&k, 0, sizeof k);
    k.owd = 15; k.jit = 4; k.phase_b = 17; k.rtt_meas = 38;
    scen("nah 30 ms", &k, 240000, 2.3, 0.0);
    k.owd = 85; k.jit = 8; k.phase_b = 31; k.rtt_meas = 186;
    scen("fern 170 ms", &k, 240000, 3.6, 0.0);
    k.owd = 75; k.jit = 30; k.phase_b = 9; k.rtt_meas = 210;
    scen("fern 150 ms, Jitter 30", &k, 240000, 4.2, 1.0);
    k.owd = 85; k.jit = 8; k.phase_b = 31; k.rtt_meas = 186;
    k.spike_t0 = 60000; k.spike_t1 = 64000; k.spike_ms = 2600; /* Spitze: 4 s lang +2,6 s je Richtung */
    scen("fern + Spitze 2,6 s", &k, 240000, 4.2, 0.0);
    memset(&k, 0, sizeof k);
    k.owd = 15; k.jit = 4; k.phase_b = 17; k.rtt_meas = 38; k.pb = 55; /* Mitspieler 10 % langsamer (schwacher PC) */
    {
        mres ro, rn;
        m_run(&k, 0, 0, 240000, &ro);
        m_run(&k, 1, 1, 240000, &rn);
        printf("  %-22s Original: L %.2f Stau %u Ticks %u %s | neu: L %.2f Stau %u Ticks %u %s\n", "nah, B 10% langsamer",
               ro.la, ro.sa, ro.ticks, ro.kicked ? "RAUSWURF" : "-", rn.la, rn.sa, rn.ticks, rn.kicked ? "RAUSWURF" : "-");
        /* Original im Modell nur zur Info: im echten Lauf (V5, loc_fields=4) hielt die Original-Regelung L ~3 */
        LCHECK(!rn.kicked && rn.la <= 7.0 && rn.same, "langsamer Mitspieler: neu Rauswurf oder Vorlauf %.2f > 7", rn.la);
    }
    { /* W577 NET-JITTER: seltene kurze Spitzen (alle 40 s 300 ms lang +350 ms) - die alte Regel hebt bei jeder Spitze an und
       * senkt wieder (Schwingen), die ruhige Regel (loc_ls_calm=1) haelt den Puffer; wiederkehrende Spitzen (alle 12 s)
       * gleicht auch die ruhige Regel aus; immer synchron, kein Rauswurf */
        static const int per[2] = {40000, 12000};
        int pi;
        for (pi = 0; pi < 2; pi++) {
            mres ra, rc, rcm;
            memset(&k, 0, sizeof k);
            k.owd = 100; k.jit = 6; k.phase_b = 23; k.rtt_meas = 212; k.per = per[pi]; k.per_len = 300; k.per_ms = 350;
            m_run(&k, 1, 1, 240000, &ra);
            s_m_calm = 1;
            m_run(&k, 1, 1, 240000, &rc);
            m_run(&k, 1, 0, 240000, &rcm); /* Mitspieler alt: nur der Taktgeber zaehlt */
            s_m_calm = 0;
            printf("  Spitzen alle %2d s       alt: L %.2f Stau %u/%u Zusatz %u | ruhig: L %.2f Stau %u/%u Zusatz %u%s",
                   per[pi] / 1000, ra.la, ra.sa, ra.sb, ra.xa, rc.la, rc.sa, rc.sb, rc.xa, "\n");
            LCHECK(ra.same && rc.same && rcm.same && !ra.kicked && !rc.kicked, "W577 Spitzen: abweichend oder Rauswurf");
            LCHECK(rcm.xa == rc.xa && rcm.ticks == rc.ticks, "W577 Spitzen: Mitspieler-Schalter aenderte das Ergebnis");
            if (pi == 0) {
                LCHECK(rc.xa < ra.xa && rc.la < ra.la, "W577 seltene Spitzen: ruhig (Zusatz %u, L %.2f) nicht ruhiger als alt "
                       "(%u, %.2f)", rc.xa, rc.la, ra.xa, ra.la);
            } else {
                LCHECK(rc.sa + rc.sb <= ra.sa + ra.sb + 30u, "W577 wiederkehrende Spitzen: ruhig deutlich mehr Stau "
                       "(%u/%u vs. %u/%u)", rc.sa, rc.sb, ra.sa, ra.sb);
            }
        }
    }
    { /* W577: 1 % Verlust bei 200 ms (Wiederholung nach ~RTT) - ruhige Regel nicht mehr Stau, weniger Hin und Her */
        mres ra, rc;
        memset(&k, 0, sizeof k);
        k.owd = 100; k.jit = 10; k.phase_b = 23; k.rtt_meas = 230; k.loss_pm = 10;
        m_run(&k, 1, 1, 240000, &ra);
        s_m_calm = 1;
        m_run(&k, 1, 1, 240000, &rc);
        s_m_calm = 0;
        printf("  %-22s alt: L %.2f Stau %u/%u Zusatz %u | ruhig: L %.2f Stau %u/%u Zusatz %u%s", "Verlust 1 %, 200 ms",
               ra.la, ra.sa, ra.sb, ra.xa, rc.la, rc.sa, rc.sb, rc.xa, "\n");
        LCHECK(rc.same && !rc.kicked && rc.sa + rc.sb <= ra.sa + ra.sb + 10u && rc.xa <= ra.xa,
               "W577 Verlust: ruhige Regel abweichend/Rauswurf/mehr Stau/mehr Zusatz (%u/%u Zusatz %u vs. %u/%u Zusatz %u)",
               rc.sa, rc.sb, rc.xa, ra.sa, ra.sb, ra.xa);
    }
    { /* W577: echter Jitter (30 ms) - ruhige Regel muss weiter anheben, wenn es wiederholt staut */
        mres ra, rc;
        memset(&k, 0, sizeof k);
        k.owd = 75; k.jit = 30; k.phase_b = 9; k.rtt_meas = 210;
        m_run(&k, 1, 1, 240000, &ra);
        s_m_calm = 1;
        m_run(&k, 1, 1, 240000, &rc);
        s_m_calm = 0;
        printf("  %-22s alt: L %.2f Stau %u/%u Zusatz %u | ruhig: L %.2f Stau %u/%u Zusatz %u\n", "Jitter 30, ruhig",
               ra.la, ra.sa, ra.sb, ra.xa, rc.la, rc.sa, rc.sb, rc.xa);
        LCHECK(rc.same && !rc.kicked && rc.sa + rc.sb <= ra.sa + ra.sb + 20u,
               "W577 Jitter: ruhige Regel abweichend/Rauswurf/mehr Stau (%u/%u vs. %u/%u)", rc.sa, rc.sb, ra.sa, ra.sb);
    }
    { /* W707 NET-POLISH: Pendel wie im Spiel (Lauf T250): Absenkung auf die Untergrenze -> Stau -> der Taktgeber liest den
       * Vorlauf eins zu niedrig -> Zusatzrahmen -> nach 5 s wieder Absenkung. Mit Merken der gescheiterten Absenkung deutlich
       * weniger Wechsel und weniger Stau; synchron, Mitspieler-Schalter ohne Wirkung */
        mres rc, rp, rpm;
        memset(&k, 0, sizeof k);
        k.owd = 125; k.jit = 20; k.phase_b = 23; k.rtt_meas = 300; k.per = 8000; k.per_len = 60; k.per_ms = 100;
        s_m_calm = s_m_sag = 1;
        m_run(&k, 1, 1, 300000, &rc);
        s_m_pb = 1;
        m_run(&k, 1, 1, 300000, &rp);
        m_run(&k, 1, 0, 300000, &rpm);
        s_m_pb = s_m_sag = s_m_calm = 0;
        printf("  W707 Pendel 250 ms J20+Spitzen ruhig: L %.2f Stau %u/%u Wechsel %u (rauf %u/Stau %u runter %u/Abbau %u) | + Merken: L %.2f "
               "Stau %u/%u Wechsel %u (Fehlschlaege %u)%s", rc.la, rc.sa, rc.sb, rc.lchg, rc.adds, rc.addst, rc.drops, rc.fast,
               rp.la, rp.sa, rp.sb, rp.lchg, rp.pbf, "\n");
        LCHECK(rp.same && rpm.same && !rp.kicked && rpm.xa == rp.xa && rpm.ticks == rp.ticks,
               "W707 Pendel: abweichend, Rauswurf oder Mitspieler-Schalter wirkt");
        LCHECK(rc.lchg >= 10u, "W707 Pendel: Modell zeigt das Pendel nicht (%u Wechsel)", rc.lchg);
        LCHECK(rp.lchg * 2u <= rc.lchg, "W707 Pendel: Merken nicht mindestens halb so viele Wechsel (%u vs. %u)", rp.lchg, rc.lchg);
        LCHECK(rp.sa + rp.sb <= rc.sa + rc.sb, "W707 Pendel: Merken mehr Stau (%u/%u vs. %u/%u)", rp.sa, rp.sb, rc.sa, rc.sb);
        LCHECK(rp.la <= rc.la + 0.6, "W707 Pendel: Merken mehr als +0,6 Ticks Vorlauf (%.2f vs. %.2f)", rp.la, rc.la);
    }
    { /* W707 NET-POLISH: 250/300 ms mit Jitter und Verlust (Feld 200-300 ms) - ruhige Regel mit/ohne Merken der
       * gescheiterten Absenkung: nicht mehr Pufferwechsel, nicht mehr Stau, synchron, Mitspieler-Schalter ohne Wirkung */
        static const int owd[2] = {125, 150}, jit[2] = {25, 40}, lpm[2] = {5, 10};
        int si;
        for (si = 0; si < 2; si++) {
            mres rc, rp, rpm;
            memset(&k, 0, sizeof k);
            k.owd = owd[si]; k.jit = jit[si]; k.phase_b = 23; k.rtt_meas = 2 * owd[si] + 2 * jit[si]; k.loss_pm = lpm[si];
            s_m_calm = 1;
            m_run(&k, 1, 1, 300000, &rc);
            s_m_pb = 1;
            m_run(&k, 1, 1, 300000, &rp);
            m_run(&k, 1, 0, 300000, &rpm);
            s_m_pb = 0;
            s_m_calm = 0;
            printf("  W707 %3d ms J%-2d V%d   ruhig: L %.2f Stau %u/%u Wechsel %u (rauf %u/Stau %u runter %u/Abbau %u) | + Merken: L %.2f Stau %u/%u "
                   "Wechsel %u (rauf %u runter %u, Fehlschlaege %u)%s", 2 * owd[si], jit[si], lpm[si], rc.la, rc.sa, rc.sb,
                   rc.lchg, rc.adds, rc.addst, rc.drops, rc.fast, rp.la, rp.sa, rp.sb, rp.lchg, rp.adds, rp.drops, rp.pbf, "\n");
            LCHECK(rp.same && rpm.same && !rp.kicked, "W707 %d ms: abweichend oder Rauswurf", 2 * owd[si]);
            LCHECK(rpm.xa == rp.xa && rpm.ticks == rp.ticks, "W707 %d ms: Mitspieler-Schalter aenderte das Ergebnis", 2 * owd[si]);
            LCHECK(rp.lchg <= rc.lchg, "W707 %d ms: Merken mehr Wechsel (%u) als ohne (%u)", 2 * owd[si], rp.lchg, rc.lchg);
            LCHECK(rp.sa + rp.sb <= rc.sa + rc.sb + 10u, "W707 %d ms: Merken mehr Stau (%u/%u vs. %u/%u)", 2 * owd[si], rp.sa,
                   rp.sb, rc.sa, rc.sb);
        }
    }
    w868_cases();
    memset(&k, 0, sizeof k); /* wie Lauf V6: ab 40 s einfache Laufzeit 2,5 s (RTT 5000) */
    k.owd = 85; k.jit = 6; k.phase_b = 31; k.rtt_meas = 5018;
    k.spike_t0 = 40000; k.spike_t1 = 1000000000; k.spike_ms = 2415;
    {
        mres ro, rn;
        m_run(&k, 0, 0, 240000, &ro);
        m_run(&k, 1, 1, 240000, &rn);
        printf("  %-22s Original: L %.2f Stau %u Ticks %u %s | neu: L %.2f Stau %u Ticks %u %s\n", "RTT 5000 ab 40 s",
               ro.la, ro.sa, ro.ticks, ro.kicked ? "RAUSWURF" : "-", rn.la, rn.sa, rn.ticks, rn.kicked ? "RAUSWURF" : "-");
        LCHECK(ro.kicked, "RTT 5000: Original-Regel (Warteschlange > 45) muesste greifen (wie Lauf V6)");
        LCHECK(!rn.kicked && rn.same && rn.ticks > ro.ticks, "RTT 5000: neu Rauswurf/abweichend/kuerzer");
    }
    *ok += s_ok;
    return s_fail;
}
