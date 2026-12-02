/* sb_view.c - W595 VIEW-DIST: Sichtweite, Nebel-Ende und Sonne als Experimental-Regler (Beschreibung sb_view.h,
 * Rechnung sb_view_calc.h, Grenzwerte BERICHT_M2 "W595"). Quelltext ASCII.
 *
 * Verfahren (SB): Die Werte stehen in Spiel-Globals, die das Spiel beim Missionsstart bzw. Laden der Stage-Datei setzt
 * und je Bild liest (Projektion, Zellenkarte, Nebel-Konstante, Lichtrichtung). Je Global merkt sich das Modul den
 * Original-Wert ("base") und den zuletzt geschriebenen Wert. Schreibt das Spiel einen neuen Wert (neue Mission), wird
 * dieser die neue Basis. Regler auf Original bzw. ausserhalb der Mission: Basis zurueck, danach keine Schreibzugriffe
 * mehr (Standard bitgleich). Nur Darstellung: SB-Simulation liest keinen dieser Werte fuer Spiellogik (BERICHT_M2).
 *
 * Himmelskuppel: Das Original schneidet die Kuppel (Z-Test aus) an der Fernebene; die Teile dahinter zeigen die
 * Clear-/Nebelfarbe. Mit groesserer Fernebene erschienen diese Teile (helle Keile M19/M06, Nutzerbefund
 * "Skybox abgeschnitten"). sb_view_zclip skaliert die Tiefe solcher Draws so, dass sie genau an der Original-Fernebene
 * geschnitten werden - der Himmel bleibt wie im Original, nur Gelaende/Objekte reichen weiter. */
#include "render_int.h"
#include "sb_profile.h" /* g_sba_loc */
#include "sb_state.h"   /* sb_in_mission */
#include "sb_view.h"
#include "sb_view_calc.h"
#include "loc_assist.h"   /* LAS_* */
#include "loc_net.h"      /* loc_net_assist_mode */
#include "loc_render.h"   /* loc_render_post_scene */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned sb_render_zenable(void); /* render_diag.c */

/* SB-Globals (EU-Adressen; W638: Zugriff nur ueber SBA(), US = +0x740): Fernebene, Nebenkamera, Zellen-Radius
 * (.rdata), Nebel START/END, START SUB/END SUB, Sonnen-Azimut, -Elevation */
enum { SV_FAR, SV_SUB, SV_CELL, SV_FS, SV_FE, SV_FSS, SV_FES, SV_AZ, SV_EL, SV_N };
static const unsigned kSbAddr[SV_N] = { 0x354688u, 0x351584u, 0x260054u, 0x356DA0u, 0x35227Cu,
                                         0x354F68u, 0x356EDCu, 0x352168u, 0x352110u };
typedef struct { unsigned base, wr; unsigned char has, act; } sv_slot_t;
static sv_slot_t g_sv[SV_N];
static int g_sv_any;                        /* mindestens ein Slot aktiv */
static volatile LONG g_sv_zc;               /* 1 = Himmelskuppel-Schnitt aktiv */
static float g_sv_zs_main = 1.0f, g_sv_zs_sub = 1.0f;
static int g_ab_on, g_ab_v[4];              /* TEST stage_ab: pct, fog, azim, elev (-1 = Einstellung) */
static int g_eff_pct = 100;

void sb_view_ab_set(int on, int pct, int fog, int azim, int elev)
{
    g_ab_on = on;
    g_ab_v[0] = pct; g_ab_v[1] = fog; g_ab_v[2] = azim; g_ab_v[3] = elev;
}

int sb_view_max_pct(void) { return g_sba_loc ? SBV_MAX_LOC : sb_viewmap_available() ? SBV_MAX_SB : SBV_EXT_FROM; } /* W614 */
int sb_view_effective_pct(void) { return g_eff_pct; }

static int sv_rd(unsigned a, unsigned *v)
{
    int ok = 0;
    __try { *v = *(volatile unsigned *)(uintptr_t)a; ok = 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; }
    return ok;
}

static void sv_wr(unsigned a, unsigned v)
{
    DWORD old = 0;
    if (!g_sba_loc && a == SBA(0x260054u)) { /* .rdata: Schreibschutz nur fuer diesen Wert aufheben */
        if (!VirtualProtect((void *)(uintptr_t)a, 4, PAGE_READWRITE, &old)) { return; }
        *(volatile unsigned *)(uintptr_t)a = v;
        VirtualProtect((void *)(uintptr_t)a, 4, old, &old);
        return;
    }
    __try { *(volatile unsigned *)(uintptr_t)a = v; }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static float u2f(unsigned u) { float f; memcpy(&f, &u, 4); return f; }
static unsigned f2u(float f) { unsigned u; memcpy(&u, &f, 4); return u; }

/* Basis nachfuehren: nicht aktiv -> Basis = aktueller Wert; aktiv und Spiel hat neu geschrieben -> neue Basis. */
static void sv_track(sv_slot_t *s, unsigned a)
{
    unsigned cur;
    if (!sv_rd(a, &cur)) { return; }
    if (!s->has) { s->base = cur; s->has = 1; s->act = 0; return; }
    if (s->act) {
        if (cur != s->wr) { s->base = cur; s->act = 0; }
    } else {
        s->base = cur;
    }
}

static void sv_apply(sv_slot_t *s, unsigned a, int want, unsigned t)
{
    unsigned cur = 0;
    if (!s->has || !sv_rd(a, &cur)) { return; }
    if (want) {
        if (cur != t) { sv_wr(a, t); }
        s->wr = t;
        s->act = 1;
    } else if (s->act) {
        if (cur == s->wr) { sv_wr(a, s->base); } /* sonst hat das Spiel schon neu gesetzt */
        s->act = 0;
    }
}

/* LoC (W595): Die Sicht endet im Original am Nebel. fog_end x 0,0002 ist zugleich der Zellen-Radius der Sichtkarte
 * ([0x3067C8], FUN_00043C90). Die Fernebene [0x306918] rechnet das Spiel je Bild als (30 + CLIP EX + Zoom) x 5000
 * (CLIP EX = [0x3068C8], in der Retail-Mission 0 -> Fernebene 150 000, Tag-Nebel-Ende 118 099). Sichtweite = Nebel
 * START/END x pct/100 (Himmelsnebel SKY FOG bleibt); reicht die Fernebene dafuer nicht (Nebel-Ende hoechstens 2 Zellen
 * davor), wird CLIP EX um die fehlenden Zellen angehoben. Geltung nur Arcade-Lobby bzw. ohne Netz (loc_assist.h). */
enum { LV_FS, LV_FE, LV_FAR, LV_CLIP, LV_N };
static const unsigned kLocAddr[LV_N] = { 0x307234u, 0x306744u, 0x306918u, 0x3068C8u }; /* Nebel START/END, Fernebene (nur gelesen), CLIP EX */
static sv_slot_t g_lv[LV_N];
static int g_lv_any;
static volatile LONG g_lv_allow = 1;

int sb_view_allowed(const char **why)
{
    if (why) { *why = NULL; }
    if (!g_sba_loc) { return 1; }
    if (!g_lv_allow && why) { *why = "ovl.ll_viewarcade"; }
    return g_lv_allow ? 1 : 0;
}

static int lv_mode_allowed(void)
{
    int m = loc_net_assist_mode(NULL);
    return m == LAS_ARCADE || m == LAS_FREE; /* FREE = ohne Netz (keine Mitspieler moeglich) */
}

static void sv_loc(unsigned n)
{
    int pct = g_cfg.view_dist, want, i, allow;
    static int lp = -1, la = -1;
    static unsigned lastq;
    if (g_ab_on && g_ab_v[0] >= 0) { pct = g_ab_v[0]; }
    pct = sbv_clamp_pct(pct, SBV_MAX_LOC);
    if (n - lastq >= 30u || lastq == 0u) { lastq = n; InterlockedExchange(&g_lv_allow, lv_mode_allowed()); } /* liest nur */
    if (pct == 100 && !g_lv_any) { g_eff_pct = 100; return; } /* Standard: keine Zugriffe */
    allow = g_lv_allow ? 1 : 0;
    want = allow && pct != 100 && loc_render_post_scene() != 0;
    g_eff_pct = allow ? pct : 100;
    if (!want && !g_lv_any) { return; }
    for (i = 0; i < LV_N; i++) { sv_track(&g_lv[i], kLocAddr[i]); }
    {
        float fs = u2f(g_lv[LV_FS].base), fe = u2f(g_lv[LV_FE].base), clip = u2f(g_lv[LV_CLIP].base);
        float farc = 0.0f, clipc = 0.0f, zoom, ofe, oclip, lim, k = (float)pct / 100.0f;
        unsigned u = 0;
        if (sv_rd(kLocAddr[LV_FAR], &u)) { farc = u2f(u); }
        if (sv_rd(0x306B2Cu, &u)) { clipc = u2f(u); }
        zoom = clipc * 0.0181818176f * 33.0f; /* Zoom-Anteil wie FUN_00043C90 ([0x306B2C] x 0,01818 x 33) */
        if (want && !(fe > 1000.0f && fe < 2.0e6f && farc > 20000.0f && farc < 5.0e7f && clip >= 0.0f && clip < 200.0f &&
                      zoom > -30.0f && zoom < 200.0f)) {
            static unsigned nw;
            if (nw < 4u) { nw++; HLOG_W("VIEW LoC: Werte unplausibel (Nebel %.0f/%.0f, Fernebene %.0f, CLIP EX %.1f) - Original",
                                        fs, fe, farc, clip); }
            want = 0;
        }
        ofe = fe * k;
        oclip = clip;
        {
            float need = (ofe + 2.0f * 5000.0f) / 5000.0f - 30.0f - zoom; /* CLIP EX fuer Nebel-Ende + 2 Zellen */
            need = (float)(int)(need + 0.999f);
            if (need > oclip) { oclip = need > 150.0f ? 150.0f : need; }
        }
        lim = (30.0f + oclip + zoom) * 5000.0f - 2.0f * 5000.0f;
        if (ofe > lim) { k = lim / fe; ofe = lim; }
        if (k < 1.0f) { k = 1.0f; ofe = fe; }
        sv_apply(&g_lv[LV_FS], kLocAddr[LV_FS], want, f2u(fs * k));
        sv_apply(&g_lv[LV_FE], kLocAddr[LV_FE], want, f2u(ofe));
        sv_apply(&g_lv[LV_CLIP], kLocAddr[LV_CLIP], want && oclip != clip, f2u(oclip));
        if ((want && (pct != lp || allow != la)) || (!want && la == 1 && lp != -1)) {
            static unsigned nl;
            if (nl < 64u) {
                nl++;
                HLOG_I("VIEW LoC f=%u: Sichtweite %d %% %s (Nebel %.0f/%.0f -> %.0f/%.0f, CLIP EX %.0f -> %.0f, Fernebene %.0f, Zoom %.1f)",
                       n, pct, want ? "aktiv" : (allow ? "aus (keine Mission)" : "aus (nur Arcade-Lobby/ohne Netz)"), fs, fe,
                       want ? fs * k : fs, want ? ofe : fe, clip, want ? oclip : clip, farc, zoom);
            }
        }
        lp = want ? pct : -1; la = allow;
    }
    g_lv_any = 0;
    for (i = 0; i < LV_N; i++) { g_lv_any |= g_lv[i].act; }
}

static void sv_sb(unsigned n)
{
    int pct = g_cfg.view_dist, fog = g_cfg.view_fog, az = g_cfg.sun_azim, el = g_cfg.sun_elev;
    int wv, ws, i, inm;
    unsigned a[SV_N];
    static int lp = -1, lf = -1, la = -1000, le = -1;
    if (g_ab_on) {
        if (g_ab_v[0] >= 0) { pct = g_ab_v[0]; }
        if (g_ab_v[1] >= 0) { fog = g_ab_v[1]; }
        if (g_ab_v[2] > -1000) { az = g_ab_v[2]; }
        if (g_ab_v[3] >= 0) { el = g_ab_v[3]; }
    }
    pct = sbv_clamp_pct(pct, SBV_MAX_SB);
    if (pct > SBV_EXT_FROM && !sb_viewmap_available()) { pct = SBV_EXT_FROM; } /* W614: ohne Kartenversatz bis 130 % */
    fog = sbv_clamp_fog(fog);
    if (az < -180) { az = -180; } else if (az > 180) { az = 180; }
    if (el < 50) { el = 50; } else if (el > 150) { el = 150; }
    inm = sb_in_mission();
    wv = inm && (pct != 100 || fog != 0);
    ws = inm && (az != 0 || el != 100);
    g_eff_pct = pct;
    sb_viewmap_want(wv && (pct > SBV_EXT_FROM || (g_cfg.view_map_force && pct > 100))); /* W614: Versatz nur ueber 130 % (TEST view_map_force: ab 101 %) */
    if (!wv && !ws && !g_sv_any) { InterlockedExchange(&g_sv_zc, 0); return; } /* Standard: keine Zugriffe */
    for (i = 0; i < SV_N; i++) { a[i] = SBA(kSbAddr[i]); sv_track(&g_sv[i], a[i]); } /* W638: EU/US */
    {
        sbv_view_t b, o;
        float oaz = 0.0f, oel = 0.0f;
        b.far_main = u2f(g_sv[SV_FAR].base); b.far_sub = u2f(g_sv[SV_SUB].base); b.cell = u2f(g_sv[SV_CELL].base);
        b.fs = u2f(g_sv[SV_FS].base); b.fe = u2f(g_sv[SV_FE].base);
        b.fss = u2f(g_sv[SV_FSS].base); b.fes = u2f(g_sv[SV_FES].base);
        /* Plausibilitaet (unbekannter Stand/Edition): sonst nichts anfassen */
        if (wv && !(b.far_main > 50.0f && b.far_main < 2000.0f && b.far_sub > 20.0f && b.far_sub < 2000.0f &&
                    b.cell >= 8.0f && b.cell <= 64.0f)) {
            static unsigned nw;
            if (nw < 4u) { nw++; HLOG_W("VIEW: Werte unplausibel (far=%.1f sub=%.1f cell=%.1f) - Sichtweite bleibt Original",
                                        b.far_main, b.far_sub, b.cell); }
            wv = 0;
        }
        sbv_targets(pct, fog, &b, &o);
        sbv_sun(u2f(g_sv[SV_AZ].base), u2f(g_sv[SV_EL].base), az, el, &oaz, &oel);
        sv_apply(&g_sv[SV_FAR], a[SV_FAR], wv && pct != 100, f2u(o.far_main));
        sv_apply(&g_sv[SV_SUB], a[SV_SUB], wv && pct != 100, f2u(o.far_sub));
        sv_apply(&g_sv[SV_CELL], a[SV_CELL], wv && pct > 100 && o.cell != b.cell, f2u(o.cell));
        sv_apply(&g_sv[SV_FS], a[SV_FS], wv, f2u(o.fs));
        sv_apply(&g_sv[SV_FE], a[SV_FE], wv, f2u(o.fe));
        sv_apply(&g_sv[SV_FSS], a[SV_FSS], wv, f2u(o.fss));
        sv_apply(&g_sv[SV_FES], a[SV_FES], wv, f2u(o.fes));
        sv_apply(&g_sv[SV_AZ], a[SV_AZ], ws && az != 0, f2u(oaz));
        sv_apply(&g_sv[SV_EL], a[SV_EL], ws && el != 100, f2u(oel));
        g_sv_zs_main = wv ? sbv_zclip_scale(b.far_main, o.far_main) : 1.0f;
        g_sv_zs_sub = wv ? sbv_zclip_scale(b.far_sub, o.far_sub) : 1.0f;
        InterlockedExchange(&g_sv_zc, (wv && pct > 100 && g_cfg.view_skyfix) ? 1 : 0);
        if ((wv || ws) && (pct != lp || fog != lf || az != la || el != le)) {
            static unsigned nl;
            if (nl < 64u) {
                nl++;
                HLOG_I("VIEW f=%u: Sichtweite %d %% (Fernebene %.1f->%.1f, FRONT VIEW %.1f->%.1f, Zellen %.0f->%.0f), Nebel %s "
                       "%.0f/%.0f->%.0f/%.0f (SUB %.0f/%.0f->%.0f/%.0f), Sonne %+d Grad / %d %% (%.3f/%.3f->%.3f/%.3f rad), "
                       "Himmel-Schnitt %s", n, pct, b.far_main, o.far_main, b.far_sub, o.far_sub, b.cell, o.cell,
                       fog ? "fest" : "auto", b.fs, b.fe, o.fs, o.fe, b.fss, b.fes, o.fss, o.fes, az, el,
                       u2f(g_sv[SV_AZ].base), u2f(g_sv[SV_EL].base), oaz, oel, g_sv_zc ? "an" : "aus");
            }
            lp = pct; lf = fog; la = az; le = el;
        }
    }
    g_sv_any = 0;
    for (i = 0; i < SV_N; i++) { g_sv_any |= g_sv[i].act; }
    if (!g_sv_any) { lp = -1; }
}

/* TEST(W595) view_ab="113|130|130f100": wie stage_ab - je Screenshot (screenshot_frame/_every) Bild +0 = Einstellung,
 * Variante k fuer die Bilder +2k-1/+2k, Bild +2k als shot_<f>_v<k>. Werte gelten nur fuer die Variantenbilder. */
static void sv_ab(unsigned n)
{
    static int nv = -1, pv[4], fv[4];
    unsigned sf = (unsigned)g_cfg.screenshot_frame, ev = (unsigned)g_cfg.screenshot_every, p;
    int want = 0;
    if (nv < 0) {
        const char *s = g_cfg.view_ab;
        nv = 0;
        while (*s && nv < 4) {
            const char *f;
            pv[nv] = atoi(s); fv[nv] = -1;
            f = strchr(s, 'f');
            if (f && (!strchr(s, '|') || f < strchr(s, '|'))) { fv[nv] = atoi(f + 1); }
            if (pv[nv] >= 100) { nv++; }
            s = strchr(s, '|');
            if (!s) { break; }
            s++;
        }
        HLOG_I("VIEWAB: %d Varianten (%s)", nv, g_cfg.view_ab);
    }
    if (nv <= 0 || !sf || !ev || n < sf || ev < (unsigned)(2 * nv + 2) ||
        n > sf + (unsigned)g_cfg.screenshot_max * ev + ev) { sb_view_ab_set(0, -1, -1, -1000, -1); return; }
    p = (n - sf) % ev;
    if (p >= 2u && p <= (unsigned)(2 * nv) && (p & 1u) == 0u && g_ab_on) {
        char nm[48];
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "shot_%06u_v%u", n - p, p / 2u);
        sb_render_shot_name(nm, NULL);
    }
    if (p + 1u <= (unsigned)(2 * nv)) { want = (int)((p + 2u) / 2u); } /* naechstes Bild */
    if (want > 0) { sb_view_ab_set(1, pv[want - 1], fv[want - 1], -1000, -1); }
    else { sb_view_ab_set(0, -1, -1, -1000, -1); }
}

void sb_view_present(unsigned n)
{
    if (g_cfg.view_ab[0]) { sv_ab(n); }
    if (g_sba_loc) { sv_loc(n); return; }
    sv_sb(n);
}

void sb_view_zclip(float m[4][4], float zadd[4])
{
    unsigned w = 0, h = 0;
    float s;
    if (!g_sv_zc || sb_render_zenable() || !rtt_active()) { return; }
    rtt_cur_dims(&w, &h);
    s = w >= 400u ? g_sv_zs_main : w >= 200u ? g_sv_zs_sub : 1.0f; /* Haupt-Monitor 512, FRONT VIEW 256; Zellenkarte 128 nie */
    if (s == 1.0f) { return; }
    m[2][0] *= s; m[2][1] *= s; m[2][2] *= s; m[2][3] *= s;
    zadd[2] *= s;
}
