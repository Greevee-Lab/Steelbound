/* render_shfx.c - W121 SHADE-FX: Shader-Optionen (Remaster, Standard = Original).
 *
 * Alle Optionen sind Abweichungen vom Original und stehen per Standard auf
 * "Original" (wirkungslos). Sie sind live umschaltbar (ESC-Overlay, Seite
 * "Shader") und werden wie die anderen Overlay-Werte in user.cfg gespeichert.
 *
 * 1. Aussenwelt (nur shading=1, wirkt in den uebersetzten Combinern):
 *    - world_fog      Nebelstaerke 0..100 % (100 = Original): FOG.a des
 *                     Final-Combiners -> 1 - (1 - FOG.a) * k.
 *    - world_contrast Kontrast 50..200 % (Drehpunkt 0,2 = mittlere Weltwelt-
 *                     Helligkeit), world_gamma 50..200 % (Exponent v/100),
 *    - world_sharpen  Schaerfe 0..100 %: kontrastadaptives Schaerfen (eigene
 *                     Umsetzung der bekannten Idee "Gewicht der Nachbarn nach
 *                     lokalem Min/Max", vgl. AMD FidelityFX CAS (MIT) - kein
 *                     uebernommener Code).
 *    Die drei letzten wirken beim LESEN der Welt-RTs (512^2 Hauptmonitor,
 *    256^2 FRONT VIEW: RTs mit >= 32 3D-Draws im laufenden/letzten Bild) durch
 *    Filter/Monitor-Komposition des Spiels - gleiche Wirkung wie eine
 *    Nachbearbeitung der Welt-RT, ohne Kopie. Selbst-Sampling (Hitzeflimmer-
 *    Sprites, W106) bleibt unberuehrt (sonst doppelt).
 *    - bloom_strength 0..200 % (100 = Original): Lesen der kleinen Bloom-RTs
 *                     (<= 32^2, 20^2/6^2) durch Draws in grosse Ziele (>= 128,
 *                     Monitor-Komposition: y^4 + T2) skaliert.
 *    Umsetzung: zwei PS-Konstanten sfx0/sfx1 hinter pflags (render_psgen.c,
 *    Fenster bleibt 32 Konstanten), Bits je Stufe; alles 0 = Original.
 *
 * 2. Cockpit-Licht (Nachbearbeitung des fertigen Bildes, nur Mission):
 *    - cockpit_glow   0..100 %: Leuchten heller Lampen-/LED-/Anzeigepixel
 *                     (Hellpass auf max(R,G,B), 1/4-Aufloesung, Gauss).
 *    - cockpit_spill  0..100 %: weites Licht-Abstrahlen derselben Quellen auf
 *                     die Umgebung (1/16-Aufloesung, breiter Gauss).
 *    - cockpit_light  30..100 % (100 = Original): Helligkeit unbeleuchteter
 *                     Flaechen; helle (leuchtende) Pixel bleiben (mehr Kontrast).
 *    Aufrufstellen wie EDGE-MODE (vor der Randmaske): ohne FPS-INTERP im
 *    Present vor dem Screenshot, mit FPS-INTERP im Swapchain-BB nach der Kopie
 *    -> Aufzeichnung/interp_verify sehen die Nachbearbeitung nie.
 *
 * DIAG/TEST: shfx_ab=1 -> Screenshot-Bild mit Original-Werten, Partnerbild
 * (+1) mit den eingestellten Optionen; zusaetzlich <shot>_fx = dasselbe
 * Bild mit Cockpit-Nachbearbeitung (gleiches Bild, Kopie). shfx_ab=2 wie 1,
 * je Paar die naechste Option aus kSfxSets (Log "SHFX ab #k"). shot_mission=1 ->
 * screenshot_frame zaehlt ab Beginn der Kampagnen-Mission (Modus 4). */
#include "render_int.h"
#include <math.h> /* W465: expf, ldexp */
#include "sb_profile.h" /* W229 SBA() */
#include "render_qa.h"
#include "sb_tex.h"
#include "sb_gfxpreset.h" /* W173 LAUNCHER-P4: einheitliches Grafik-Preset */
#include "sb_remaster.h" /* W173: sb_rem_fx_locked (Effect-Pack-Ausnahme) */
#include "sb_ovl_loclock.h" /* W629: sb_ovl_loc_keep169 (LoC-16:9-Raender bleiben beim Preset) */
#include "sb_state.h" /* W232: sb_in_mission */
#include "render_sblook.h" /* W459: SB look (LoC) */
#include "render_bloomlag.h" /* W507: Bloom-Nachlauf (LoC) */
#include "render_interp_cam.h" /* W783: icm_cam_pick_pre (Kamera des Spielbilds, wie das Kamera-Modell) */
#include "vr.h" /* W783: sb_vr_active */
#include "loc_render.h" /* W465: loc_render_post_scene */
#include "render_post.h" /* W559: g_post_capture */
#include "render_aa.h" /* W620: aa_note_write nach der Kopie in den Schatten */
#include "render_monq_crt.h" /* W664: monq_loc_comp (LoC-Monitor-Komposition) */

int rq_ab_base(void); /* render_shade.c */
extern int g_fxr_bypass; /* W589: Vergleich (B) der SB-FX-Optionen (render_fx_rem.c) */

#define SFX_W3D_MIN 32u

/* ---- Welt-RT-Erkennung ---- */
static unsigned g_sfx_w3d_f[RTT_MAX], g_sfx_w3d_n[RTT_MAX], g_sfx_world_f[RTT_MAX];
static unsigned g_sfx_nflag[5];

static int sfx_pct(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

int g_shfx_bypass; /* Overlay "Vergleich (B)": 1 = Optionen voruebergehend aus (Original) */

/* A-Bild eines shfx_ab-Paares bzw. Overlay-Vergleich: Original-Werte */
static int sfx_neutral(void)
{
    return g_shfx_bypass || (g_cfg.shfx_ab && rq_ab_base());
}

/* W459 LOC-FX-LIGHT: wirksame Bloom-Staerke. SB look (Experimental, nur LoC, Bit SBLOOK_BLOOM_BOOST) legt den
 * SB-Bloom-Regler auf den spieleigenen LoC-Bloom: die LoC-Komposition (PS T0*T1.a + T1*(1-T1.a) + T2 + C0*T3)
 * liest das 14^2-Bloom-RT (Hauptbild) bzw. 9^2 (Lock-On-Kamera) in ein Ziel >= 128 - dieselbe Regel wie die
 * SB-Monitor-Komposition (render_sblook.h). Sonst bloom_strength (100 = Original). */
static int sfx_bloom_pct(void)
{
    if (g_sba_loc && (sblook_bits(g_cfg.loc_sblook, g_cfg.loc_sblook_mask) & SBLOOK_BLOOM_BOOST)) {
        return g_cfg.loc_sblook_bloom;
    }
    return g_cfg.bloom_strength;
}

int shfx_world_on(void)
{
    return g_cfg.world_fog != 100 || g_cfg.world_contrast != 100 || g_cfg.world_gamma != 100 ||
           g_cfg.world_sharpen > 0 || sfx_bloom_pct() != 100 || g_cfg.bloom_threshold > 0 ||
           g_cfg.world_exposure != 100 || g_cfg.tonemap != 0 || g_cfg.light_world != 100 ||
           g_cfg.light_cockpit != 100 || sb_monq_focus() != 100 || /* W676: wirksamer Fokus (Sharp monitor image) */
           (g_cfg.aa_mode & 2) || (g_cfg.shadow_soft && g_cfg.shade_shadow) || /* W131 SHADER-OPT2 */
           (g_cfg.shadow_hq > 0 && g_cfg.shade_shadow && !g_sba_loc) || ((g_cfg.world_detail > 0 || g_cfg.fx_ao_view == 5) && !g_sba_loc) || /* W589 */
           (g_sba_loc && g_cfg.shade_shadow && g_cfg.shadow_sun > 0); /* W466 */
}

int shfx_cockpit_on(void)
{
    return g_cfg.cockpit_glow > 0 || g_cfg.cockpit_spill > 0 || g_cfg.cockpit_light < 100;
}

/* Draw in ein Bloom-Ziel mit Historie? Klasse aus Zielgroesse und aktuellem Blend-Zustand (Spielpfad; die Pause-
 * Wiedergabe nimmt die aufgezeichnete Klasse, rq_rec.sfx_fl). W507: LoC 14^2 Hauptbild / 9^2 Kamera (Abklingen +
 * additiv); W620 R6: SB 20^2 Hauptmonitor / 6^2 FRONT VIEW (ein Lerp-Draw, W112) - nur fuer die Zwischenbilder. */
unsigned shfx_loc_bloom_class(int tgt)
{
    unsigned on = 0, src = 0, dst = 0;
    if (tgt < 0 || tgt >= g_rtt_n) { return 0u; }
    sb_render_blend_state(&on, &src, &dst);
    return g_sba_loc ? bloomlag_class(1, g_rtt[tgt].w, g_rtt[tgt].h, on, src, dst)
                     : bloomlag_class_sb(g_rtt[tgt].w, g_rtt[tgt].h, on, src, dst);
}

static unsigned s_lb_n[2]; /* W507: Draws mit schnellerem Bloom (Abklingen, additiv) */
static unsigned s_bl_cls; /* W620: Klasse/Abklingwert/k des letzten Bloom-Draws im Spielpfad (0 = keiner) */
static float s_bl_a, s_bl_k;

/* W620 R6: war der letzte shfx_rq_consts-Aufruf (Spielpfad) ein Draw in ein Bloom-Ziel mit Historie? Dann Klasse
 * (BLOOMLAG_DECAY/ADD), Abklingwert a (LoC; SB 0: Alpha aus dem PS) und k - die Zwischenbilder fuehren damit die
 * Historie je Bild weiter (shfx_bh_pre). */
unsigned shfx_loc_bloom_last(float *a, float *k)
{
    if (!s_bl_cls) { return 0u; }
    *a = s_bl_a; *k = s_bl_k;
    return s_bl_cls;
}
static unsigned s_lb_last[2] = { 0xFFFFFFFFu, 0xFFFFFFFFu }, s_lb_nlog; /* W507: Zeile LOCBLOOM fast je Ziel bei neuem
                                                                         * Abklingwert (max. 24) */

/* W507: Abklingwert a des LoC-Bloom-Ziels aus dem Spiel ([0x307044] Hauptbild, [0x3071A8] Kamera), 0 = keiner. */
static unsigned sfx_bl_a8(int tgt)
{
    unsigned a8 = 0;
    __try { a8 = *(volatile const unsigned *)(uintptr_t)(g_rtt[tgt].w <= 11u ? 0x3071A8u : 0x307044u); }
    __except (EXCEPTION_EXECUTE_HANDLER) { a8 = 0; }
    return a8;
}

/* W620 R6: Bloom-Draw fuer die Zwischenbilder merken (Original wie Enhanced; der Spielpfad bleibt unberuehrt). */
static void sfx_bl_note(unsigned lbc, int tgt)
{
    float a = 0.0f;
    if (!lbc || !g_ip_recording || tgt < 0 || tgt >= g_rtt_n) { return; }
    if (g_sba_loc && (a = bloomlag_a(sfx_bl_a8(tgt))) <= 0.0f) { return; } /* LoC ohne Abklingen: Tick-Schritt lassen */
    s_bl_cls = lbc; s_bl_a = a;
    s_bl_k = (float)bloomlag_k(g_sba_loc, g_cfg.loc_bloom_fast, sfx_bloom_pct(), g_cfg.bloom_threshold);
}

/* W507: Faktor k und Ausgleich c fuer einen Draw der Klasse lbc in Ziel tgt; 0 = Original. Den Abklingwert a
 * liest der Pfad aus dem Spiel, damit das Gleichgewicht exakt bleibt. */
static int sfx_bloomlag(unsigned lbc, int tgt, float *k_out, float *c_out)
{
    int k = bloomlag_k(g_sba_loc, g_cfg.loc_bloom_fast, sfx_bloom_pct(), g_cfg.bloom_threshold);
    unsigned a8;
    float a;
    if (k <= 1 || !lbc || tgt < 0 || tgt >= g_rtt_n) { return 0; }
    a8 = sfx_bl_a8(tgt);
    a = bloomlag_a(a8);
    if (a <= 0.0f) { return 0; } /* kein Abklingen im Spiel (a = 0): Original lassen */
    *k_out = (float)k;
    *c_out = bloomlag_comp(a, k);
    if (a8 != s_lb_last[g_rtt[tgt].w <= 11u] && s_lb_nlog < 24u) {
        s_lb_last[g_rtt[tgt].w <= 11u] = a8;
        s_lb_nlog++;
        HLOG_I("LOCBLOOM fast: Bloom-Nachlauf %dx schneller (Ziel %ux%u, a=%u/255 -> %.3f, Ausgleich %.2f), Zeitkonstante "
               "%.2f -> %.2f s (Draws %u/%u)", k, g_rtt[tgt].w, g_rtt[tgt].h, a8, bloomlag_alpha(a, k), *c_out,
               -0.05 / log(1.0 - a), -0.05 / log(1.0 - bloomlag_alpha(a, k)), s_lb_n[0], s_lb_n[1]);
    }
    s_lb_n[lbc == BLOOMLAG_DECAY ? 0 : 1]++;
    return 1;
}

/* W131 SHADER-OPT2: Farbabstimmung des Endbilds aktiv? */
static int shfx_grade_on(void)
{
    return g_cfg.color_sat != 100 || g_cfg.color_temp != 0 || g_cfg.color_lift != 0 ||
           g_cfg.color_gamma != 100 || g_cfg.color_gain != 100;
}

/* W465 LOC-ENHANCED: Licht bei Muendungsfeuer, Treffern und Explosionen im LoC-Cockpit (fx_light_cockpit, in SB
 * macht das render_fx_rem.c aus den Explosionsdaten des Spiels). LoC: bildbasiert - Hellpass des Endbilds
 * (1/16), Mittelwert 1x1, gleitender Mittelwert ~0,6 s; Licht = Anstieg ueber den Mittelwert (Farbe des
 * Feuers), Abklingen ~0,2 s, aufs Cockpit (nicht auf leuchtende Pixel), am staerksten zum Fenster hin. Reine
 * Darstellung, keine Rueckwirkung auf das Spiel; ganz auf der GPU (keine Rueckleseverzoegerung). */
static int sfx_flash_on(void)
{
    return g_sba_loc && g_cfg.fx_light_cockpit > 0;
}

/* W131 SHADER-OPT2: irgendeine Nachbearbeitung des Endbilds (Mission) aktiv?
 * Cockpit-Licht (W121), Farbabstimmung, FXAA Endbild (aa_mode Bit 1), SSAO. */
int shfx_post_on(void)
{
    return shfx_cockpit_on() || shfx_grade_on() || (g_cfg.aa_mode & 5) || g_cfg.ssao > 0 || sfx_flash_on(); /* W592: Bit 4 = SMAA */
}

/* RT-Slot zu einer Texturadresse (wie sb_rtt_lookup, ohne Nebenwirkung) */
static int sfx_slot(unsigned xptr)
{
    unsigned data = 0;
    int i;
    if (!xptr) { return -1; }
    __try { data = *(volatile unsigned *)(uintptr_t)(xptr + 4); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
    if (!data) { return -1; }
    for (i = 0; i < g_rtt_n; i++) {
        if (g_rtt[i].surf && g_rtt[i].data == data && !g_rtt[i].isdepth) { return i; }
    }
    return -1;
}

/* Shading-Pfad (rq_bind): 3D-Draw (kind 0, kein RHW) in ein RT */
void shfx_note_3d(int slot)
{
    if (slot < 0 || slot >= RTT_MAX) { return; }
    if (g_sfx_w3d_f[slot] != g_present_no) { g_sfx_w3d_f[slot] = g_present_no; g_sfx_w3d_n[slot] = 0; }
    if (++g_sfx_w3d_n[slot] == SFX_W3D_MIN) { g_sfx_world_f[slot] = g_present_no; }
}

static int sfx_is_world(int slot)
{
    return slot >= 0 && slot < RTT_MAX && g_sfx_world_f[slot] && g_present_no - g_sfx_world_f[slot] <= 2u;
}

/* rq_bind: sfx0/sfx1 (8 floats) fuer den aktuellen Shading-Draw.
 * srvk = Stufe k hat eine SRV, tgt = gebundener RT-Slot (-1 = BB). */
/* W121 Teil 2: Draw-Klassen fuer den Ausgabezweig (render_psgen.c):
 *   Aussenwelt = 3D-Draw (kind 0, kein RHW) mit FOGENABLE an und Nebel im
 *                Final-Combiner des Spiel-PS (Welt in RT31/32 und im BB),
 *   Cockpit    = 3D-Draw in den Backbuffer ohne Nebel, Stufe 0 kein RT
 *                (Monitor-Flaechen zeigen RT-Inhalte und bleiben unberuehrt).
 * Bits in sfx0.x: 0x200 Aussenwelt (Belichtung/Tonemapping/Licht), 0x400
 * Gamma am Ausgang (Aussenwelt direkt im BB; Welt-RTs bekommen Gamma beim
 * Lesen), 0x800 Cockpit-Licht. sfx2 = (Belichtung, Tonemapping, Licht, Gamma). */
/* W193 PAUSE-LIVE: gemeinsamer Kern. xp_in = Stufen-Texturadressen der Aufzeichnung (Pause-
 * Wiedergabe, ohne Zaehler) bzw. NULL = aktuelle Stufen (rq_bind, bisheriger Weg). */
static void sfx_consts_core(float *sx, const int srvk[4], const unsigned *xp_in, int tgt, int is3d, int fog_ps,
                            int st0rt, unsigned nstages, unsigned lbc);
void shfx_rq_consts(float *sx, const int srvk[4], int tgt, int is3d, int fog_ps, int st0rt, unsigned nstages, unsigned lbc)
{
    s_bl_cls = 0u; /* W620 R6 */
    sfx_consts_core(sx, srvk, NULL, tgt, is3d, fog_ps, st0rt, nstages, lbc);
    sfx_bl_note(lbc, tgt);
}

void shfx_rq_consts_rep(float *sx, const unsigned xp[4], int tgt, int is3d, int fog_ps, int st0rt, unsigned nstages,
                        unsigned lbc)
{
    unsigned nf[5], ln[2], bcls = s_bl_cls;
    float ba = s_bl_a, bk = s_bl_k;
    int srvk[4], k;
    memcpy(nf, g_sfx_nflag, sizeof nf);
    memcpy(ln, s_lb_n, sizeof ln);
    for (k = 0; k < 4; k++) { srvk[k] = xp[k] != 0u; }
    sfx_consts_core(sx, srvk, xp, tgt, is3d, fog_ps, st0rt, nstages, lbc);
    memcpy(g_sfx_nflag, nf, sizeof nf); /* Statistik nur aus dem Spielpfad */
    memcpy(s_lb_n, ln, sizeof ln);
    s_bl_cls = bcls; s_bl_a = ba; s_bl_k = bk; /* W620: nur der Spielpfad meldet Bloom-Draws */
}

static void sfx_consts_core(float *sx, const int srvk[4], const unsigned *xp_in, int tgt, int is3d, int fog_ps,
                            int st0rt, unsigned nstages, unsigned lbc)
{
    unsigned flags = 0, xp[4], nn[4], k;
    int mkind, loc_comp; /* W664: Monitor-RT der Stufe 0 (sb_mv_kind), LoC-Monitor-Komposition */
    memset(sx, 0, 16 * sizeof(float));
    sx[12] = 1.0f;
    if (!g_cfg.shading || sfx_neutral()) { return; }
    if (!shfx_world_on()) { /* W646 MONQ-CLEAR: klare Bildroehre auch ohne Welt-Optionen (eigene Werte, render_monq.c) */
        union { unsigned u; float f; } fc;
        if (tgt >= 0 || sb_monq_active() != SB_MONQ_CLEAR) { return; } /* Standard: kein weiterer Aufwand */
        if (xp_in) { memcpy(xp, xp_in, sizeof xp); } else { sb_tex_stages(xp, nn); }
        fc.u = sb_monq_crt_flags(sx, srvk, xp, tgt, 0u);
        if (fc.u) { sx[0] = fc.f; }
        return;
    }
    sx[8] = 1.0f; sx[9] = 0.0f; sx[10] = 1.0f; sx[11] = 1.0f;
    if (is3d && fog_ps && (g_cfg.world_exposure != 100 || g_cfg.tonemap != 0 || g_cfg.light_world != 100 ||
                           (tgt < 0 && g_cfg.world_gamma != 100))) {
        flags |= 0x200u;
        sx[8] = (float)sfx_pct(g_cfg.world_exposure, 25, 400) / 100.0f;
        sx[9] = (float)sfx_pct(g_cfg.tonemap, 0, 2);
        sx[10] = (float)sfx_pct(g_cfg.light_world, 0, 200) / 100.0f;
        if (tgt < 0 && g_cfg.world_gamma != 100) {
            flags |= 0x400u;
            sx[11] = (float)sfx_pct(g_cfg.world_gamma, 50, 200) / 100.0f;
        }
        g_sfx_nflag[3]++;
    } else if (is3d && !fog_ps && tgt < 0 && !st0rt && g_cfg.light_cockpit != 100) {
        flags |= 0x800u;
        sx[10] = (float)sfx_pct(g_cfg.light_cockpit, 0, 200) / 100.0f;
        g_sfx_nflag[4]++;
    }
    if ((g_cfg.world_detail > 0 || g_cfg.fx_ao_view == 5) && is3d && fog_ps && !st0rt && !g_sba_loc && !g_fxr_bypass &&
        rq_in_mission()) { /* DIAG fx_ao_view=5: Abblendung/Rauschen als Farbe (Bit 0x80000) */
        if (g_cfg.fx_ao_view == 5) { flags |= 0x80000u; }
        /* W589 SB-FX2 Feindetail: Stufe 0 der Welt-Draws (rq_detail), Staerke in Bits 20..27 */
        flags |= 0x40000u | ((unsigned)sfx_pct(g_cfg.world_detail, 0, 200) << 20);
    }
    if (g_cfg.world_fog != 100) {
        flags |= 1u;
        sx[1] = (float)sfx_pct(g_cfg.world_fog, 0, 100) / 100.0f;
    }
    if (xp_in) { memcpy(xp, xp_in, sizeof xp); } else { sb_tex_stages(xp, nn); }
    mkind = sb_mv_kind(xp[0]);
    loc_comp = monq_loc_comp(g_sba_loc, tgt, srvk[0] ? sfx_slot(xp[0]) : -1, mkind, srvk[1], srvk[3]); /* W664 */
    for (k = 0; k < 4u; k++) {
        int s;
        if (!srvk[k]) { continue; }
        s = sfx_slot(xp[k]);
        if (s < 0 || s == tgt) { continue; } /* kein RT bzw. Selbst-Sampling */
        if ((g_cfg.world_contrast != 100 || g_cfg.world_gamma != 100 || g_cfg.world_sharpen > 0 || (g_cfg.aa_mode & 2)) &&
            sfx_is_world(s)) {
            flags |= 2u << k;
            g_sfx_nflag[0]++;
        } else if ((sfx_bloom_pct() != 100 || g_cfg.bloom_threshold > 0) && g_rtt[s].w <= 32u && g_rtt[s].h <= 32u &&
                   tgt >= 0 && tgt < g_rtt_n && g_rtt[tgt].w >= 128u &&
                   !(g_sba_loc && nstages > 4u)) {
            /* FIX(W542 ISSUE-100): Enhanced-Bloom (Schwelle/Staerke) nur in der normalen Monitor-Komposition des Spiels
             * (4 Combiner-Stufen, Bloom additiv). Die Nachtsicht-Komposition (7 Stufen) rechnet R1 = R1*R1 + Bloom (2x)
             * und verstaerkt danach dot(R1, R1) * 4: die Schwelle loeschte dort den Bloom-Anteil dunkler Flaechen, der Rest
             * kippte in die Saettigung -> Nachtsicht in Enhanced nur noch gruene Flecken auf Blau. Dort Bloom wie Original. */
            flags |= 0x20u << k;
            g_sfx_nflag[1]++;
        } else if (sb_monq_focus() != 100 && /* W676: wirksamer Wert (monitor_sharp -> 0, world_focus bleibt) */
                   ((nstages >= 5u && g_rtt[s].w > 32u && g_rtt[s].w < 256u && tgt >= 0 && tgt < g_rtt_n &&
                     g_rtt[tgt].w >= 256u) || (loc_comp && k == 1u))) {
            /* Fokus-Unschaerfe: kleine Unschaerfe-RT (200^2 bzw. 128^2, Maske im Alpha)
             * in der Monitor-Komposition (>= 5 Stufen) -> Maske Richtung 1 = scharf.
             * W664: LoC-Monitor-Komposition (T0*T1.a + T1*(1-T1.a) + ...): Stufe 1 = Weichbild, Maske im Alpha - dieselbe
             * Regel (der Regler wirkte in LoC vorher nirgends; alle Presets haben 100 = Original). */
            flags |= 0x1000u << k;
            sx[12] = (float)sfx_pct(sb_monq_focus(), 0, 200) / 100.0f; /* W595: bis 200 % (weicher als Original) */
            g_sfx_nflag[1]++;
        }
    }
    if (lbc && !(flags & 0x200u)) { /* W507 LOC-BLOOM-LAG: Bloom-Ziel des Spiels (sfx2.x/y sind ohne 0x200 frei) */
        float lk = 1.0f, lc = 1.0f;
        if (sfx_bloomlag(lbc, tgt, &lk, &lc)) {
            if (lbc == BLOOMLAG_DECAY) { flags |= 0x10000u; sx[8] = lk; } /* Abkling-Quad: a' = 1 - (1 - a)^k */
            else { flags |= 0x20000u; sx[9] = lc; }                      /* additiv: RGB * c */
        }
    }
    flags = sb_monq_crt_flags(sx, srvk, xp, tgt, flags); /* W646 MONQ-CLEAR (Monitor-RT -> Backbuffer) */
    if (loc_comp) { flags = sb_monq_loc_comp(sx, mkind, flags); } /* W664: LoC-Komposition, Korn der Stufe */
    {
        union { unsigned u; float f; } fu;
        fu.u = flags;
        sx[0] = fu.f;
    }
    sx[2] = (float)sfx_pct(g_cfg.world_sharpen, 0, 100) / 100.0f;
    sx[3] = (float)sfx_pct(sfx_bloom_pct(), 0, 200) / 100.0f; /* W459: LoC SB look */
    sx[4] = (float)sfx_pct(g_cfg.world_contrast, 50, 200) / 100.0f;
    sx[5] = (float)sfx_pct(g_cfg.world_gamma, 50, 200) / 100.0f;
    sx[6] = 0.2f; /* Drehpunkt Kontrast */
    sx[7] = (float)sfx_pct(g_cfg.bloom_threshold, 0, 90) / 100.0f; /* Bloom-Schwelle */
    sx[13] = (g_cfg.aa_mode & 2) ? 1.0f : 0.0f;                         /* W131: FXAA Welt-RT (rq_sfx) */
    sx[14] = !g_cfg.shade_shadow ? 0.0f : (g_cfg.shadow_hq > 0 && !g_sba_loc && !g_fxr_bypass) ? 2.0f : /* W589: PCSS-artig */
             g_cfg.shadow_soft ? 1.0f : 0.0f;                                   /* W131: 3x3-Gauss-PCF (rq_shadow) */
    sx[15] = (g_sba_loc && g_cfg.shade_shadow && g_cfg.shadow_sun > 0) ?  /* W466: Sonnen-/Schattenkontrast (LoC) */
             (float)sfx_pct(g_cfg.shadow_sun, 0, 200) / 100.0f : 0.0f;
    if (flags) { g_sfx_nflag[2]++; }
}

/* ------------------------------------------------------------------ */
/* Cockpit-Nachbearbeitung                                             */
/* ------------------------------------------------------------------ */
#define SFX_BPTR(b) ((b)->lpVtbl->GetBufferPointer(b))
#define SFX_BSIZE(b) ((b)->lpVtbl->GetBufferSize(b))
#define SFX_BREL(b) ((b)->lpVtbl->Release(b))

static const char kSFX_VS[] =
    "struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"
    "O main(uint id : SV_VertexID) { O o; float2 t = float2((id << 1) & 2, id & 2);\n"
    "  o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1); o.uv = t; return o; }\n";

/* ---------- W620 CAM-W4 R6: Bildraum-Historie je gezeigtem Bild (Bloom LoC + SB, render_bloomlag.h) ----------
 * Zwischenbilder zeichnen die Bloom-Draws eines Ticks nicht mehr ab dem Tick-Stand B(N-1) (Schatten der Wiedergabe),
 * sondern in eine eigene Historie H je Bloom-Ziel, die von Bild zu Bild weiterlaeuft: ein Schritt ueber die Zeit seit
 * dem letzten Bild (bloomlag_span) mit dem Glow dieses Bilds. H hat 16 Bit UNORM (klemmt beim Blenden auf 0..1 wie das
 * Spielziel; 8 Bit bliebe bei kleinen Schritten haengen, Gleitkomma liefe ueber 1).
 * 8-Bit-Verhalten des Spiels: Im 8-Bit-Ziel bleibt das laufende Mittel je Tick um bis zu 0,5/(255 a) Stufen hinter dem
 * Gleichgewicht haengen (Rundungs-Hysterese; LoC Original bis 6/255, SB je nach Alpha mehr) - das Spielbild ist dadurch
 * in dunklen Szenen messbar heller (LoC Original 1,9, SB 4,7 Graustufen gegen eine reine 16-Bit-Historie). Deshalb
 * laufen je Tick dieselben Bloom-Draws mit dem Spiel-Schritt zusaetzlich in G (Format des Spielziels, 8 Bit) und E
 * (16 Bit); G - E ist genau die Rundungs-Abweichung des Spiels bei gleichem Glow. Das Bild bekommt H + (G - E): glatt
 * je Bild, im Mittel wie das 8-Bit-Spielziel, ohne Kenntnis des Alpha (SB) - die Spielmathematik rechnet selbst.
 * Nach jedem Bloom-Draw schreibt ein 14^2-Pass das Ergebnis in den Schatten (das Bild liest ihn wie bisher).
 * Start/Neubeginn (Luecke, Schnitt): H, G, E aus dem Schatten (Tick-Stand).
 * Ersetzt W583 (Bruchteil ab B(N-1), loc_bloom_frac): dort sprang der Verlauf an jedem Tickwechsel auf den Spielstand,
 * dessen Glow aus der Spielkamera kommt, waehrend die Zwischenbilder die angezeigte Kamera zeigen (F4). */
#define BH_N 4
enum { BH_H = 0, BH_G, BH_E, BH_P, BH_NT }; /* BH_P: Kopie von H fuer die Umprojektion (W781) */
typedef struct {
    ID3D11Resource *res;            /* Schatten-Textur des Bloom-Ziels (Schluessel, eigene Referenz) */
    ID3D11RenderTargetView *srtv;   /* Schatten als Ziel (Ergebnis -> Schatten) */
    ID3D11ShaderResourceView *ssrv; /* Schatten als Quelle (Start aus dem Tick-Stand) */
    ID3D11Texture2D *tex[BH_NT];    /* H (16 Bit, je Bild), G (Spielformat, je Tick), E (16 Bit, je Tick) */
    ID3D11RenderTargetView *rtv[BH_NT];
    ID3D11ShaderResourceView *srv[BH_NT];
    unsigned w, h, ser, lop, tser, use; /* ser/t = Bild, dessen Schritt in H steckt; lop = letzter Bloom-Draw darin;
                                         * tser = Tick, dessen Schritt in G/E steckt */
    float t, s;                     /* s = Schritt dieses Bilds (Ticks) */
    int ok, tick;                   /* tick: dieses Bild fuehrt G/E einen Tick weiter */
    bloomlag_cam_t cam;             /* W781/W783: Weltkamera des Bilds, dessen Schritt in H steckt (render_bloomlag.h) */
} bh_t;
static bh_t s_bh[BH_N];
static unsigned s_bh_use;
static int s_bh_state; /* 0 noch nicht, 1 bereit, -1 gescheitert */
static ID3D11VertexShader *s_bh_vs;
#define BH_NPS 3
static ID3D11PixelShader *s_bh_ps[BH_NPS]; /* 0 Kopie, 1 H + (G - E), 2 Umprojektion (W781) */
static ID3D11RasterizerState *s_bh_rs;
static ID3D11DepthStencilState *s_bh_dss;
static ID3D11BlendState *s_bh_bs;
typedef struct { /* zwischen shfx_bh_pre und shfx_bh_post (je Wiedergabe-Thread) */
    bh_t *e;
    ID3D11RenderTargetView *ort;
    ID3D11DepthStencilView *ods;
    ID3D11DeviceContext1 *c1;
    ID3D11Buffer *cbl;
    const float *pc;
} bh_cur_t;
static __declspec(thread) bh_cur_t s_bh_cur;
LONG g_bh_draws, g_bh_frames, g_bh_restart, g_bh_fail; /* Zeile INTERP bloomR6 */
LONG g_bh_reproj; /* W781: Bilder mit umprojizierter Historie (Zeile INTERP bloomR6, umprojiziert=) */
#define BH_RP_CB 5u /* W781: PS-Konstanten der Umprojektion (b5, sonst ungenutzt; wird wiederhergestellt) */

static int bh_ready(void)
{
    /* 2 (W781): H des vorigen Bilds an der Bildstelle dieses Bilds lesen - Homographie h (render_bloomlag.h, Zeilen h0..h2),
     * sz = Zielgroesse; Catmull-Rom 4x4 (wiederholtes bilineares Lesen wuerde H je Bild weichzeichnen), Rand geklemmt. */
    static const char *const kPS[BH_NPS] = {
        "Texture2D t0 : register(t0);\n"
        "float4 main(float4 p : SV_Position, float2 uv : TEXCOORD0) : SV_Target { return t0.Load(int3(p.xy, 0)); }\n",
        "Texture2D t0 : register(t0); Texture2D t1 : register(t1); Texture2D t2 : register(t2);\n"
        "float4 main(float4 p : SV_Position, float2 uv : TEXCOORD0) : SV_Target { int3 q = int3(p.xy, 0);\n"
        "  return saturate(t0.Load(q) + t1.Load(q) - t2.Load(q)); }\n",
        "Texture2D t0 : register(t0); cbuffer R : register(b5) { float4 h0; float4 h1; float4 h2; float4 sz; };\n"
        "float4 tap(int2 q) { return t0.Load(int3(clamp(q, int2(0, 0), int2(sz.xy) - 1), 0)); }\n"
        "float4 cr(float f) { return float4(f * (-0.5 + f * (1.0 - 0.5 * f)), 1.0 + f * f * (-2.5 + 1.5 * f),\n"
        "  f * (0.5 + f * (2.0 - 1.5 * f)), f * f * (-0.5 + 0.5 * f)); }\n"
        "float4 main(float4 p : SV_Position, float2 uv : TEXCOORD0) : SV_Target {\n"
        "  float2 n = float2(p.x / sz.x * 2.0 - 1.0, 1.0 - p.y / sz.y * 2.0);\n"
        "  float3 q = n.x * h0.xyz + n.y * h1.xyz + h2.xyz;\n"
        "  if (q.z <= 1e-6) { return t0.Load(int3(p.xy, 0)); }\n"
        "  float2 m = q.xy / q.z, s = float2((m.x + 1.0) * 0.5 * sz.x, (1.0 - m.y) * 0.5 * sz.y) - 0.5, b = floor(s);\n"
        "  float4 wx = cr(s.x - b.x), wy = cr(s.y - b.y), r = 0;\n"
        "  int2 o = int2(b) - 1;\n"
        "  [unroll] for (int j = 0; j < 4; j++) { float4 row = wx.x * tap(o + int2(0, j)) + wx.y * tap(o + int2(1, j)) +\n"
        "    wx.z * tap(o + int2(2, j)) + wx.w * tap(o + int2(3, j)); r += wy[j] * row; }\n"
        "  return saturate(r); }\n" };
    ID3DBlob *b = NULL;
    D3D11_RASTERIZER_DESC rd;
    D3D11_DEPTH_STENCIL_DESC dsd;
    D3D11_BLEND_DESC bld;
    int k;
    if (s_bh_state) { return s_bh_state > 0; }
    s_bh_state = -1;
    if (!g_dev || !sb_im_compile(kSFX_VS, "vs_4_0", &b)) { return 0; }
    ID3D11Device_CreateVertexShader(g_dev, SFX_BPTR(b), SFX_BSIZE(b), NULL, &s_bh_vs);
    SFX_BREL(b);
    for (k = 0; k < BH_NPS; k++) {
        b = NULL;
        if (!sb_im_compile(kPS[k], "ps_4_0", &b)) { return 0; }
        ID3D11Device_CreatePixelShader(g_dev, SFX_BPTR(b), SFX_BSIZE(b), NULL, &s_bh_ps[k]);
        SFX_BREL(b);
        if (!s_bh_ps[k]) { return 0; }
    }
    memset(&rd, 0, sizeof rd);
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    memset(&dsd, 0, sizeof dsd);
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dsd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    memset(&bld, 0, sizeof bld);
    bld.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (!s_bh_vs || FAILED(ID3D11Device_CreateRasterizerState(g_dev, &rd, &s_bh_rs)) ||
        FAILED(ID3D11Device_CreateDepthStencilState(g_dev, &dsd, &s_bh_dss)) ||
        FAILED(ID3D11Device_CreateBlendState(g_dev, &bld, &s_bh_bs))) { return 0; }
    s_bh_state = 1;
    return 1;
}

/* W904 PRE-REL-KLEIN: Ein R6-Eintrag haelt eine eigene Referenz auf die RTV des Zwischenbild-Schattens (srtv, AddRef in
 * bh_get). ssrv ist eine eigene View auf die Schatten-Textur (im Lauf belegt: nicht dieselbe wie die Schatten-SRV) und
 * wird nur der Vollstaendigkeit halber mitgezaehlt. Die W361-Zaehlerwache (ip_sh_rc_watch) rechnet sie ueber
 * shfx_bh_view_refs ins Soll. s_bh_seq: ungerade, solange bh_get/bh_free Eintraege aendern (Render-Thread neben
 * der Wache am Swap); die Wache verwirft eine Zaehlung, waehrend der sich s_bh_seq bewegt hat. */
static volatile LONG s_bh_seq;
LONG shfx_bh_seq(void) { return InterlockedCompareExchange(&s_bh_seq, 0, 0); }
unsigned shfx_bh_view_refs(const void *v)
{
    unsigned n = 0;
    int i;
    for (i = 0; v && i < BH_N; i++) {
        const bh_t *e = &s_bh[i];
        n += ((const void *)e->srtv == v) + ((const void *)e->ssrv == v);
    }
    return n;
}

static void bh_free(bh_t *e)
{
    int k;
    InterlockedIncrement(&s_bh_seq); /* W904 */
    for (k = 0; k < BH_NT; k++) {
        if (e->srv[k]) { ID3D11ShaderResourceView_Release(e->srv[k]); }
        if (e->rtv[k]) { ID3D11RenderTargetView_Release(e->rtv[k]); }
        if (e->tex[k]) { ID3D11Texture2D_Release(e->tex[k]); }
    }
    if (e->ssrv) { ID3D11ShaderResourceView_Release(e->ssrv); }
    if (e->srtv) { ID3D11RenderTargetView_Release(e->srtv); }
    if (e->res) { ID3D11Resource_Release(e->res); }
    memset(e, 0, sizeof *e);
    InterlockedIncrement(&s_bh_seq); /* W904 */
}

/* Eintrag zum Schatten-Ziel (neu: H/G/E anlegen, aeltesten verdraengen). */
static bh_t *bh_get(ID3D11RenderTargetView *sh_rtv)
{
    ID3D11Resource *res = NULL;
    D3D11_TEXTURE2D_DESC dd;
    DXGI_FORMAT sf;
    bh_t *e = NULL;
    int i;
    ID3D11View_GetResource((ID3D11View *)sh_rtv, &res);
    if (!res) { return NULL; }
    for (i = 0; i < BH_N; i++) {
        if (s_bh[i].res == res) { ID3D11Resource_Release(res); s_bh[i].use = ++s_bh_use; return &s_bh[i]; }
        if (!e || s_bh[i].use < e->use) { e = &s_bh[i]; }
    }
    bh_free(e);
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &dd);
    InterlockedIncrement(&s_bh_seq); /* W904: Schatten-Referenzen entstehen (Zaehlerwache wartet) */
    e->res = res; /* Referenz aus GetResource: die Adresse bleibt eindeutig, solange der Eintrag lebt */
    e->w = dd.Width; e->h = dd.Height;
    e->srtv = sh_rtv;
    ID3D11RenderTargetView_AddRef(sh_rtv);
    sf = dd.Format;
    dd.MipLevels = 1; dd.ArraySize = 1; dd.SampleDesc.Count = 1; dd.SampleDesc.Quality = 0;
    dd.Usage = D3D11_USAGE_DEFAULT; dd.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    dd.CPUAccessFlags = 0; dd.MiscFlags = 0;
    if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, res, NULL, &e->ssrv))) {
        InterlockedIncrement(&s_bh_seq);
        bh_free(e);
        return NULL;
    }
    InterlockedIncrement(&s_bh_seq); /* W904 */
    for (i = 0; i < BH_NT; i++) {
        dd.Format = i == BH_G ? sf : DXGI_FORMAT_R16G16B16A16_UNORM;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &e->tex[i])) ||
            FAILED(ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)e->tex[i], NULL, &e->rtv[i])) ||
            FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)e->tex[i], NULL, &e->srv[i]))) {
            bh_free(e);
            return NULL;
        }
    }
    e->use = ++s_bh_use;
    return e;
}

/* Pass in dst (gleiche Groesse) aus src[0..n-1] mit PS ps (0 Kopie, 1 H + G - E), eigener Zustand; alles Beruehrte wird
 * wiederhergestellt (die Wiedergabe merkt sich gebundene Zustaende). OM bindet der Aufrufer danach selbst. */
static void bh_blit(ID3D11DeviceContext *c, ID3D11RenderTargetView *dst, ID3D11ShaderResourceView *const *src, unsigned n,
                    int ps_i, unsigned w, unsigned h)
{
    ID3D11InputLayout *il = NULL;
    D3D11_PRIMITIVE_TOPOLOGY tp;
    ID3D11VertexShader *vs = NULL;
    ID3D11GeometryShader *gs = NULL;
    ID3D11PixelShader *ps = NULL;
    ID3D11ShaderResourceView *sv[3] = { NULL, NULL, NULL }, *nul[3] = { NULL, NULL, NULL };
    ID3D11BlendState *bs = NULL;
    FLOAT bf[4];
    UINT sm = 0, sref = 0, nvp = 1, k;
    ID3D11DepthStencilState *ds = NULL;
    ID3D11RasterizerState *rs = NULL;
    D3D11_VIEWPORT vp, nv;
    ID3D11DeviceContext_IAGetInputLayout(c, &il);
    ID3D11DeviceContext_IAGetPrimitiveTopology(c, &tp);
    ID3D11DeviceContext_VSGetShader(c, &vs, NULL, NULL);
    ID3D11DeviceContext_GSGetShader(c, &gs, NULL, NULL);
    ID3D11DeviceContext_PSGetShader(c, &ps, NULL, NULL);
    ID3D11DeviceContext_PSGetShaderResources(c, 0, 3, sv);
    ID3D11DeviceContext_OMGetBlendState(c, &bs, bf, &sm);
    ID3D11DeviceContext_OMGetDepthStencilState(c, &ds, &sref);
    ID3D11DeviceContext_RSGetState(c, &rs);
    memset(&vp, 0, sizeof vp);
    ID3D11DeviceContext_RSGetViewports(c, &nvp, &vp);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &dst, NULL);
    ID3D11DeviceContext_IASetInputLayout(c, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(c, s_bh_vs, NULL, 0);
    ID3D11DeviceContext_GSSetShader(c, NULL, NULL, 0);
    ID3D11DeviceContext_PSSetShader(c, s_bh_ps[ps_i], NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, n, src);
    ID3D11DeviceContext_OMSetBlendState(c, s_bh_bs, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(c, s_bh_dss, 0);
    ID3D11DeviceContext_RSSetState(c, s_bh_rs);
    memset(&nv, 0, sizeof nv);
    nv.Width = (FLOAT)w; nv.Height = (FLOAT)h; nv.MaxDepth = 1.0f;
    ID3D11DeviceContext_RSSetViewports(c, 1, &nv);
    ID3D11DeviceContext_Draw(c, 3, 0);
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 3, nul);
    ID3D11DeviceContext_IASetInputLayout(c, il);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, tp);
    ID3D11DeviceContext_VSSetShader(c, vs, NULL, 0);
    ID3D11DeviceContext_GSSetShader(c, gs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(c, ps, NULL, 0);
    ID3D11DeviceContext_OMSetBlendState(c, bs, bf, sm);
    ID3D11DeviceContext_OMSetDepthStencilState(c, ds, sref);
    ID3D11DeviceContext_RSSetState(c, rs);
    if (nvp) { ID3D11DeviceContext_RSSetViewports(c, 1, &vp); }
    ID3D11DeviceContext_PSSetShaderResources(c, 0, 3, sv); /* zuletzt: Quellen des Draws duerfen wieder gebunden sein */
    if (il) { ID3D11InputLayout_Release(il); }
    if (vs) { ID3D11VertexShader_Release(vs); }
    if (gs) { ID3D11GeometryShader_Release(gs); }
    if (ps) { ID3D11PixelShader_Release(ps); }
    for (k = 0; k < 3u; k++) { if (sv[k]) { ID3D11ShaderResourceView_Release(sv[k]); } }
    if (bs) { ID3D11BlendState_Release(bs); }
    if (ds) { ID3D11DepthStencilState_Release(ds); }
    if (rs) { ID3D11RasterizerState_Release(rs); }
}

/* PS-Fenster pc (32 float4) in b4 binden; cls/ks/a: Schritt einsetzen (cls 0 = Konstanten des Spiels unveraendert). */
static int bh_bind_pc(ID3D11DeviceContext *c, ID3D11DeviceContext1 *c1, ID3D11Buffer *cbl, const float *pc, unsigned cls,
                      float a, float ks, int add_on)
{
    D3D11_MAPPED_SUBRESOURCE m;
    UINT first = 0, num = 32u;
    union { float f; unsigned u; } fl;
    float cc;
    if (FAILED(ID3D11DeviceContext_Map(c, (ID3D11Resource *)cbl, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { return 0; }
    {
        float *p = (float *)m.pData;
        memcpy(p, pc, 32u * 4u * sizeof(float));
        if (cls) {
            fl.f = pc[24u * 4u];
            if (cls == BLOOMLAG_DECAY) { fl.u |= 0x10000u; p[26u * 4u + 0u] = ks; }   /* sfx2.x: a' = 1 - (1 - a)^(k s) */
            else { (void)bloomlag_step(a, ks, &cc); fl.u |= 0x20000u; p[26u * 4u + 1u] = add_on ? cc : 0.0f; } /* sfx2.y */
            p[24u * 4u] = fl.f;
        }
    }
    ID3D11DeviceContext_Unmap(c, (ID3D11Resource *)cbl, 0);
    ID3D11DeviceContext1_PSSetConstantBuffers1(c1, 4, 1, &cbl, &first, &num);
    return 1;
}

/* W781/W783: gemeinsamer Umprojektions-Pass beider Wege. Ziel dst (Ressource dres, View drtv, w x h) mit der Homographie h
 * (render_bloomlag.h bloomlag_reproj) an die Kamera dieses Schritts anpassen: dst -> tmp kopieren (Mip 0), tmp umprojiziert
 * (PS 2, Catmull-Rom) nach dst. Konstanten im DYNAMIC-Puffer cb (WRITE_DISCARD; Zwischenbilder: cbl des Wiedergabe-Contexts,
 * der folgende Bloom-Draw bekommt mit bh_bind_pc eigenen Speicher), gebunden an b5 und danach zurueckgesetzt. Alle Zustaende
 * ausser OM stellt bh_blit wieder her; OM bindet der Aufrufer. Zaehler g_bh_reproj nur fuer die Zwischenbilder. 1 = umprojiziert. */
static int bl_reproj_rt(ID3D11DeviceContext *c, ID3D11Buffer *cb, ID3D11Resource *dres, ID3D11RenderTargetView *drtv,
                        ID3D11Resource *tmp, ID3D11ShaderResourceView *tsrv, unsigned w, unsigned h, const float hm[9])
{
    D3D11_MAPPED_SUBRESOURCE m;
    ID3D11Buffer *ob = NULL;
    float *p;
    int i;
    if (FAILED(ID3D11DeviceContext_Map(c, (ID3D11Resource *)cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { return 0; }
    p = (float *)m.pData;
    memset(p, 0, 16u * sizeof(float));
    for (i = 0; i < 3; i++) { p[4 * i + 0] = hm[3 * i + 0]; p[4 * i + 1] = hm[3 * i + 1]; p[4 * i + 2] = hm[3 * i + 2]; }
    p[12] = (float)w; p[13] = (float)h;
    ID3D11DeviceContext_Unmap(c, (ID3D11Resource *)cb, 0);
    ID3D11DeviceContext_PSGetConstantBuffers(c, BH_RP_CB, 1, &ob);
    ID3D11DeviceContext_PSSetConstantBuffers(c, BH_RP_CB, 1, &cb);
    ID3D11DeviceContext_CopySubresourceRegion(c, tmp, 0, 0, 0, 0, dres, 0, NULL);
    bh_blit(c, drtv, &tsrv, 1, 2, w, h);
    ID3D11DeviceContext_PSSetConstantBuffers(c, BH_RP_CB, 1, &ob);
    if (ob) { ID3D11Buffer_Release(ob); }
    return 1;
}

/* Vor einem aufgezeichneten Bloom-Draw (Klasse cls, Abklingwert a, W507-Faktor k, PS-Fenster pc = 32 float4 aus der
 * Aufzeichnung, Op-Index op) im Zwischenbild der Liste ser zur Phase t: Schritt dieses Bilds bestimmen, PS-Konstanten
 * mit dem Schritt binden (b4, Puffer cbl) und H statt des Schattens als Ziel setzen. 1 = gebunden (danach
 * shfx_bh_post), 0 = Draw unveraendert (Tick-Schritt ab B(N-1)).
 * W781: V = Weltkamera dieses Bilds (ic_frame_view, NULL = keine). LoC-Hauptbild-Bloom (Ziel > 11^2, nicht die Lock-On-Kamera)
 * mit Enhanced-Bloom (k > 1; Original bleibt bitgleich): H vor dem Schritt mit der Kameradrehung seit dem letzten Bild
 * umprojizieren. */
int shfx_bh_pre(ID3D11DeviceContext *c, ID3D11DeviceContext1 *c1, ID3D11Buffer *cbl, ID3D11RenderTargetView *sh_rtv,
                unsigned cls, float a, float k, const float *pc, unsigned op, unsigned ser, float t, const double *V)
{
    bh_t *e;
    union { float f; unsigned u; } fl;
    memset(&s_bh_cur, 0, sizeof s_bh_cur);
    if (!c || !c1 || !cbl || !sh_rtv || !pc || !bh_ready()) { return 0; }
    fl.f = pc[24u * 4u];
    if ((fl.u & 0x200u) || (cls == BLOOMLAG_ADD && !(a > 0.0f && a < 1.0f)) || !(k >= 1.0f)) { return 0; } /* sfx2 belegt */
    if (!(e = bh_get(sh_rtv))) { InterlockedIncrement(&g_bh_fail); return 0; }
    if (!(e->ok && e->ser == ser && e->t == t)) { /* neues Bild fuer dieses Ziel */
        float s = e->ok ? bloomlag_span(e->ser, e->t, ser, t) : -1.0f;
        const int restart = s < 0.0f;
        if (restart) { /* Neubeginn ab dem Tick-Stand B(N-1) (Schatten nach dem Wiedergabe-Start) */
            bh_blit(c, e->rtv[BH_H], &e->ssrv, 1, 0, e->w, e->h);
            bh_blit(c, e->rtv[BH_E], &e->ssrv, 1, 0, e->w, e->h);
            ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)e->tex[BH_G], e->res);
            e->tser = ser - 1u;
            s = t;
            InterlockedIncrement(&g_bh_restart);
        }
        { /* W781/W783: Umprojektion nach der gemeinsamen Regel (nicht beim Neubeginn: H kommt dann aus B(N-1)) */
            float hm[9];
            const int on = !restart && s > 0.0f && k > 1.0f && g_sba_loc && e->w > 11u;
            if (bloomlag_cam_step(&e->cam, V, on, hm) &&
                bl_reproj_rt(c, cbl, (ID3D11Resource *)e->tex[BH_H], e->rtv[BH_H], (ID3D11Resource *)e->tex[BH_P],
                             e->srv[BH_P], e->w, e->h, hm)) {
                InterlockedIncrement(&g_bh_reproj);
            }
        }
        e->tick = e->tser != ser; /* erstes Bild dieses Ticks: G/E einen Spiel-Schritt weiter */
        e->tser = ser;
        e->ser = ser; e->t = t; e->s = s; e->ok = 1;
        InterlockedIncrement(&g_bh_frames);
    } else if (op <= e->lop) {
        e->s = 0.0f; e->tick = 0; /* dasselbe Bild noch einmal gezeichnet: H/G/E enthalten seinen Schritt schon */
    }
    e->lop = op;
    if (!bh_bind_pc(c, c1, cbl, pc, cls, a, k * (e->s > 1e-4f ? e->s : 1e-4f), e->s > 0.0f)) { /* > 0: pow(0, 0) im PS */
        e->ok = 0;
        InterlockedIncrement(&g_bh_fail);
        return 0;
    }
    ID3D11DeviceContext_OMGetRenderTargets(c, 1, &s_bh_cur.ort, &s_bh_cur.ods);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &e->rtv[BH_H], s_bh_cur.ods);
    s_bh_cur.e = e; s_bh_cur.c1 = c1; s_bh_cur.cbl = cbl; s_bh_cur.pc = pc;
    InterlockedIncrement(&g_bh_draws);
    return 1;
}

/* Nach dem Bloom-Draw (n Vertices bzw. Indizes, ib1 = Indexabschnitt + 1 wie ip_op_t): im ersten Bild eines Ticks
 * denselben Draw mit dem Spiel-Schritt in G und E, dann H + (G - E) in den Schatten (das Bild liest den Schatten),
 * Bindung der Wiedergabe zurueck. */
void shfx_bh_post(ID3D11DeviceContext *c, unsigned n, unsigned ib1)
{
    bh_cur_t cu = s_bh_cur;
    bh_t *e = cu.e;
    ID3D11ShaderResourceView *src[3];
    int k;
    if (!e) { return; }
    memset(&s_bh_cur, 0, sizeof s_bh_cur);
    if (e->tick && bh_bind_pc(c, cu.c1, cu.cbl, cu.pc, 0u, 0.0f, 0.0f, 0)) {
        for (k = BH_G; k <= BH_E; k++) {
            ID3D11DeviceContext_OMSetRenderTargets(c, 1, &e->rtv[k], cu.ods);
            if (ib1) { sb_im_ib_bind(c); ID3D11DeviceContext_DrawIndexed(c, n, ib1 - 1u, 0); }
            else { ID3D11DeviceContext_Draw(c, n, 0); }
        }
    }
    src[0] = e->srv[BH_H]; src[1] = e->srv[BH_G]; src[2] = e->srv[BH_E];
    bh_blit(c, e->srtv, src, 3u, 1, e->w, e->h);
    ID3D11DeviceContext_OMSetRenderTargets(c, 1, &cu.ort, cu.ods);
    if (cu.ort) { ID3D11RenderTargetView_Release(cu.ort); }
    if (cu.ods) { ID3D11DepthStencilView_Release(cu.ods); }
    if (g_aa_on) { aa_note_write(e->res); }
}

/* DIAG(W625 #169) bh_diag=N: alle N Spiel-Presents (Swap-Anfang, Immediate-Kontext) Mittelwerte zuruecklesen - Spielziele
 * <= 32^2 (Spiel-Bloom B(N)), je R6-Eintrag Schatten (zuletzt gezeigtes Bloom = H + G - E), H, G, E. Zeile BHDIAG. */
static int bhd_mean(ID3D11Resource *res, float m[4])
{
    D3D11_TEXTURE2D_DESC dd;
    D3D11_MAPPED_SUBRESOURCE mp;
    ID3D11Texture2D *st = NULL;
    double s[4] = { 0, 0, 0, 0 };
    unsigned x, y, k, n = 0;
    m[0] = m[1] = m[2] = m[3] = -1.0f;
    if (!res) { return 0; }
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &dd);
    if (dd.SampleDesc.Count != 1 || dd.Width > 64u || dd.Height > 64u) { return 0; }
    dd.MipLevels = 1; dd.ArraySize = 1; dd.Usage = D3D11_USAGE_STAGING; dd.BindFlags = 0;
    dd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; dd.MiscFlags = 0;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &st))) { return 0; }
    ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)st, 0, 0, 0, 0, res, 0, NULL);
    if (FAILED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)st, 0, D3D11_MAP_READ, 0, &mp))) {
        ID3D11Texture2D_Release(st);
        return 0;
    }
    for (y = 0; y < dd.Height; y++) {
        const unsigned char *row = (const unsigned char *)mp.pData + (size_t)y * mp.RowPitch;
        for (x = 0; x < dd.Width; x++) {
            float v[4] = { 0, 0, 0, 0 };
            if (dd.Format == DXGI_FORMAT_B8G8R8A8_UNORM || dd.Format == DXGI_FORMAT_B8G8R8X8_UNORM) {
                const unsigned char *p = row + 4u * x;
                v[0] = p[2] / 255.0f; v[1] = p[1] / 255.0f; v[2] = p[0] / 255.0f; v[3] = p[3] / 255.0f;
            } else if (dd.Format == DXGI_FORMAT_R8G8B8A8_UNORM) {
                const unsigned char *p = row + 4u * x;
                for (k = 0; k < 4u; k++) { v[k] = p[k] / 255.0f; }
            } else if (dd.Format == DXGI_FORMAT_R16G16B16A16_UNORM) {
                const unsigned short *p = (const unsigned short *)(row + 8u * x);
                for (k = 0; k < 4u; k++) { v[k] = p[k] / 65535.0f; }
            } else {
                ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)st, 0);
                ID3D11Texture2D_Release(st);
                m[3] = (float)dd.Format;
                return 0;
            }
            for (k = 0; k < 4u; k++) { s[k] += v[k]; }
            n++;
        }
    }
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)st, 0);
    ID3D11Texture2D_Release(st);
    for (k = 0; k < 4u; k++) { m[k] = n ? (float)(s[k] * 255.0 / n) : 0.0f; } /* in 8-Bit-Stufen */
    return 1;
}

/* ---------- W783 LOC-HALO-LAG-20: dieselbe Umprojektion im Spielpfad ohne Zwischenbilder (20 FPS) ----------
 * Ohne Aufzeichnung gibt es kein Kamera-Modell; die Kamera kommt aus dem Spielbild selbst, nach derselben Regel wie das
 * Kamera-Modell fuer LoC (la_world_rtv/ic_cam_attach): 3D-Draws (auch P2 im RT) je Ziel zaehlen; Weltziel = das erste Ziel, das
 * bei seiner Kopie mindestens 32 Draws hat - Backbuffer (loc_render.c bbc_copy) oder RT (Selbstkopie render_rtt.c; Messung W783:
 * je nach Lage zeichnet LoC die Welt in den Backbuffer oder in ein RT); kleinere Gruppen (z. B. Kartenfenster): Zaehlung dieses
 * Ziels neu, weiter suchen. Kamera = icm_cam_pick_pre ueber die Draws des Weltziels (haeufigste Matrix bzw. Himmel-Regel, Vorrang
 * der Draws mit Weltlage). An dieser Kopie (einmal je Spielbild) laeuft der Schritt der gemeinsamen Regel (blg_step): 14^2-Spielziel
 * mit bloomlag_cam_step/bl_reproj_rt an die Kamera der Welt anpassen. Keine Umprojektion (Historie bleibt) ohne sichere Kamera in
 * diesem oder im vorigen Schritt, ohne laufendes Hauptbild-Bloom bzw. nach einer Luecke > 0,25 s (Menue, Ladebild, Szenenwechsel),
 * bei Schnitt/Sprung (bloomlag_reproj), mit Zwischenbildern (die Historie fuehrt dann shfx_bh_pre), VR, MSAA-Ziel und
 * Original-Bloom (k = 1: Spielpfad bitgleich). Lock-On-Kamera (9^2-Bloom) unberuehrt. Reine Darstellung: kein Spielzustand. */
#define BLG_NMAX 4096u
typedef struct {
    unsigned f, n, done;   /* Spielbild der Sammlung, gesammelte Draws, 1 = Kamera bestimmt, 2 = keine */
    double V[16];
    float m[BLG_NMAX][16]; /* Matrizen in Zeichenreihenfolge (Adresse = Reihenfolge, wie die Ops einer Liste) */
    const void *key[BLG_NMAX]; /* Ziel des Draws (RTV) */
    icm_mv_t v[BLG_NMAX], sel[BLG_NMAX], tmp[BLG_NMAX];
    icm_run_t runs[BLG_NMAX];
    unsigned char pre[BLG_NMAX], spre[BLG_NMAX];
} blg_cam_t;
static blg_cam_t *s_blg;
static unsigned s_blg_st[10]; /* Zeile LOCBLOOM rp: Schritte, umprojiziert, ohne Kamera, ohne Hauptbild-Bloom, Weltziel RT, Draws
                               * ueber BLG_NMAX, Fehler; ohne Umprojektion bei bekannter Kamera: Bedingung aus, gleiche Kamera,
                               * Schnitt */
static ID3D11Texture2D *s_blg_tmp;
static ID3D11ShaderResourceView *s_blg_tsrv;
static ID3D11Buffer *s_blg_cb;
static unsigned s_blg_tw, s_blg_th;
static DXGI_FORMAT s_blg_tf;
static void blg_step(const double *V);

static int blg_on(void)
{
    return g_sba_loc && !g_ip_recording &&
           bloomlag_k(g_sba_loc, g_cfg.loc_bloom_fast, sfx_bloom_pct(), g_cfg.bloom_threshold) > 1;
}
static void blg_frame(void)
{
    if (s_blg->f != g_present_no) { s_blg->f = g_present_no; s_blg->n = 0; s_blg->done = 0; }
}
/* 3D-Draw (render_im.c) in das Ziel key: Matrix sammeln, bis die Kamera dieses Spielbilds feststeht. pre = P2 im RT. */
void shfx_bl_cam_note(const float mvp[16], unsigned nv, int pre, const void *key)
{
    unsigned n;
    if (!key || !blg_on() || (!s_blg && !(s_blg = (blg_cam_t *)calloc(1, sizeof *s_blg)))) { return; }
    blg_frame();
    if (s_blg->done) { return; }
    if ((n = s_blg->n) >= BLG_NMAX) { s_blg_st[5]++; return; }
    memcpy(s_blg->m[n], mvp, sizeof s_blg->m[n]);
    s_blg->v[n].m = s_blg->m[n]; s_blg->v[n].nv = nv; s_blg->pre[n] = (unsigned char)(pre != 0); s_blg->key[n] = key;
    s_blg->n = n + 1u;
}
/* Kopie des Ziels key (Backbuffer: loc_render.c bbc_copy; RT: render_rtt.c Selbstkopie). Erstes Ziel mit >= 32 Draws bei seiner
 * Kopie = Weltziel (la_world_rtv): Kamera aus seinen Draws, dann der Schritt. Sonst Draws dieses Ziels verwerfen (kleine Gruppe). */
void shfx_bl_cam_copy(const void *key)
{
    static unsigned nlog;
    unsigned i, ns = 0, nk = 0;
    icm_pick_t r;
    if (!s_blg || !key || !blg_on()) { return; }
    blg_frame();
    if (s_blg->done) { return; }
    for (i = 0; i < s_blg->n; i++) {
        if (s_blg->key[i] == key) { s_blg->sel[ns] = s_blg->v[i]; s_blg->spre[ns] = s_blg->pre[i]; ns++; }
    }
    if (ns < 32u) { /* kleine Gruppe: Zaehlung dieses Ziels neu (die Draws der uebrigen Ziele bleiben in Reihenfolge) */
        for (i = 0; i < s_blg->n; i++) {
            if (s_blg->key[i] == key) { continue; }
            if (nk != i) { memcpy(s_blg->m[nk], s_blg->m[i], sizeof s_blg->m[nk]); } /* nach vorn: Reihenfolge bleibt */
            s_blg->v[nk].m = s_blg->m[nk]; s_blg->v[nk].nv = s_blg->v[i].nv;
            s_blg->pre[nk] = s_blg->pre[i]; s_blg->key[nk] = s_blg->key[i];
            nk++;
        }
        s_blg->n = nk;
        return;
    }
    icm_cam_pick_pre(s_blg->sel, s_blg->spre, ns, s_blg->tmp, s_blg->runs, &r);
    s_blg->done = 2;
    if (r.cam) {
        for (i = 0; i < 16u; i++) { s_blg->V[i] = r.cam[i]; }
        s_blg->done = 1;
    }
    if (key != (const void *)g_rtv) { s_blg_st[4]++; }
    if ((g_cfg.loc_bloom_diag & 2) && nlog < 60u && (g_present_no % 100u) == 0u) { /* DIAG(W783): Kamerawahl am Weltziel */
        unsigned w = 0, h = 0;
        int k;
        for (k = 0; k < g_rtt_n; k++) { if ((const void *)g_rtt[k].rtv == key) { w = g_rtt[k].w; h = g_rtt[k].h; break; } }
        nlog++;
        HLOG_I("LOCBLOOM cam: f=%u Weltziel %s %ux%u Draws=%u alle=%u Kamera=%d Regel=%u haeufigste=%u", g_present_no,
               key == (const void *)g_rtv ? "BB" : "RT", w, h, ns, s_blg->n, r.cam != NULL, r.how, r.mcnt);
    }
    blg_step(s_blg->done == 1 ? s_blg->V : NULL);
}
/* Hilfsziel (Kopie des Spielziels, Format der Ziel-View) und Konstantenpuffer bereitstellen; 1 = bereit (s_blg_tw/th/tf). */
static int blg_prep(rtt_entry_t *r)
{
    D3D11_TEXTURE2D_DESC dd;
    D3D11_RENDER_TARGET_VIEW_DESC rd;
    if (!g_dev || !g_ctx || !bh_ready()) { return 0; }
    ID3D11Texture2D_GetDesc(r->tex, &dd);
    ID3D11RenderTargetView_GetDesc(r->rtv, &rd);
    if (dd.SampleDesc.Count != 1 || rd.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D || rd.Texture2D.MipSlice != 0) { return 0; }
    if (!s_blg_cb) {
        D3D11_BUFFER_DESC bd;
        memset(&bd, 0, sizeof bd);
        bd.ByteWidth = 16u * sizeof(float); bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &s_blg_cb))) { s_blg_cb = NULL; return 0; }
    }
    if (s_blg_tmp && (s_blg_tw != dd.Width || s_blg_th != dd.Height || s_blg_tf != rd.Format)) {
        ID3D11ShaderResourceView_Release(s_blg_tsrv); ID3D11Texture2D_Release(s_blg_tmp);
        s_blg_tsrv = NULL; s_blg_tmp = NULL;
    }
    if (!s_blg_tmp) {
        D3D11_TEXTURE2D_DESC td;
        memset(&td, 0, sizeof td);
        td.Width = dd.Width; td.Height = dd.Height; td.MipLevels = 1; td.ArraySize = 1; td.Format = rd.Format;
        td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &s_blg_tmp)) ||
            FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)s_blg_tmp, NULL, &s_blg_tsrv))) {
            if (s_blg_tmp) { ID3D11Texture2D_Release(s_blg_tmp); }
            s_blg_tmp = NULL; s_blg_tsrv = NULL;
            return 0;
        }
        s_blg_tw = dd.Width; s_blg_th = dd.Height; s_blg_tf = rd.Format;
    }
    return 1;
}
/* Spielziel r an die Kamera dieses Schritts anpassen (bl_reproj_rt); OM des Spiels bleibt. */
static int blg_reproj(rtt_entry_t *r, const float hm[9])
{
    ID3D11RenderTargetView *ort = NULL;
    ID3D11DepthStencilView *ods = NULL;
    int ok;
    if (!blg_prep(r)) { return 0; }
    sb_ctx_enter();
    ID3D11DeviceContext_OMGetRenderTargets(g_ctx, 1, &ort, &ods);
    ok = bl_reproj_rt(g_ctx, s_blg_cb, (ID3D11Resource *)r->tex, r->rtv, (ID3D11Resource *)s_blg_tmp, s_blg_tsrv, s_blg_tw,
                      s_blg_th, hm);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &ort, ods);
    if (ort) { ID3D11RenderTargetView_Release(ort); }
    if (ods) { ID3D11DepthStencilView_Release(ods); }
    sb_ctx_leave();
    if (ok) { r->wgen++; } /* W106 rtt_selfcopy: Ziel geschrieben */
    return ok;
}
/* DIAG(W783) loc_bloom_diag Bit 2: Versatz Schein gegen Glow aus dem echten Spielziel. Je Schritt n wird das 14^2-Ziel vor der
 * Umprojektion (= B nach Schritt n-1) und nach ihr (= B' vor dem Abklingen) zurueckgelesen (blockiert). Glow des Schritts n-1:
 * G = B(n-1) - (1 - a') B'(n-1) (das Spiel rechnet B = B' (1 - a') + c G). Verschiebung d von B gegen G (beide normiert, eine
 * Translation nach Lucas-Kanade, Texel) und Bildfluss f des Schritts n-1 aus den Kameras (Bildmitte, Texel): ohne Umprojektion
 * liegt B um das mittlere Alter hinter G, d = -f (1 - a') / a'. Ausgabe Alter = -sum(d f) / sum(f f) in Ticks (Enhanced erwartet
 * ~2,6 ohne, ~0 mit Umprojektion). Bit 4: ohne Umprojektion messen (Gegenprobe). Zeile LOCBLOOM lag je 100 Schritte mit Fluss. */
#define BLG_DG_N 1024u
typedef struct {
    int ok;                 /* pre/f/a gelten fuer den vorigen Schritt */
    float pre[BLG_DG_N];    /* B' des vorigen Schritts (Helligkeit 0..1) */
    float f[2], a;          /* Bildfluss (Texel) und a' des vorigen Schritts */
    unsigned w, h;
    double sdf, sff, sabs;  /* Summen der Ausgabe */
    unsigned nst, nmv, nrun, nmv_run;
    double sdf_run, sff_run;
} blg_dg_t;
static blg_dg_t s_blg_dg;
static ID3D11Texture2D *s_blg_stage;

static int blg_dg_read(rtt_entry_t *r, float *L, unsigned w, unsigned h)
{
    D3D11_TEXTURE2D_DESC sd;
    D3D11_MAPPED_SUBRESOURCE m;
    unsigned x, y;
    int ok = 0;
    if (w * h > BLG_DG_N) { return 0; }
    if (s_blg_stage) {
        ID3D11Texture2D_GetDesc(s_blg_stage, &sd);
        if (sd.Width != w || sd.Height != h || sd.Format != s_blg_tf) { ID3D11Texture2D_Release(s_blg_stage); s_blg_stage = NULL; }
    }
    if (!s_blg_stage) {
        memset(&sd, 0, sizeof sd);
        sd.Width = w; sd.Height = h; sd.MipLevels = 1; sd.ArraySize = 1; sd.Format = s_blg_tf; sd.SampleDesc.Count = 1;
        sd.Usage = D3D11_USAGE_STAGING; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &sd, NULL, &s_blg_stage))) { s_blg_stage = NULL; return 0; }
    }
    sb_ctx_enter();
    ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)s_blg_stage, 0, 0, 0, 0, (ID3D11Resource *)r->tex, 0, NULL);
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)s_blg_stage, 0, D3D11_MAP_READ, 0, &m))) {
        for (y = 0; y < h; y++) {
            const unsigned char *s = (const unsigned char *)m.pData + y * m.RowPitch;
            for (x = 0; x < w; x++) { L[y * w + x] = (float)(s[x * 4u] + s[x * 4u + 1u] + s[x * 4u + 2u]) / 765.0f; }
        }
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)s_blg_stage, 0);
        ok = 1;
    }
    sb_ctx_leave();
    return ok;
}

/* Verschiebung d von b gegen g (b(x) ~ g(x - d)), beide auf Mittel 0/Streuung 1 normiert, eine Lucas-Kanade-Stufe im Inneren. */
static int blg_dg_shift(const float *b, const float *g, unsigned w, unsigned h, float d[2])
{
    double mb = 0, mg = 0, vb = 0, vg = 0, a11 = 0, a12 = 0, a22 = 0, r1 = 0, r2 = 0, det;
    unsigned x, y, n = w * h;
    for (x = 0; x < n; x++) { mb += b[x]; mg += g[x]; }
    mb /= n; mg /= n;
    for (x = 0; x < n; x++) { vb += (b[x] - mb) * (b[x] - mb); vg += (g[x] - mg) * (g[x] - mg); }
    if (!(vb > 1e-8 && vg > 1e-8)) { return 0; }
    vb = sqrt(vb / n); vg = sqrt(vg / n);
    for (y = 1; y + 1 < h; y++) {
        for (x = 1; x + 1 < w; x++) {
            const unsigned i = y * w + x;
            const double gx = (g[i + 1] - g[i - 1]) * 0.5 / vg, gy = (g[i + w] - g[i - w]) * 0.5 / vg;
            const double e = (b[i] - mb) / vb - (g[i] - mg) / vg;
            a11 += gx * gx; a12 += gx * gy; a22 += gy * gy; r1 += gx * e; r2 += gy * e;
        }
    }
    det = a11 * a22 - a12 * a12;
    if (!(det > 1e-9)) { return 0; }
    d[0] = (float)(-(a22 * r1 - a12 * r2) / det);
    d[1] = (float)(-(a11 * r2 - a12 * r1) / det);
    return 1;
}

static void blg_dg_step(rtt_entry_t *r, const float *cur, float a1, const float *hd, int reproj)
{
    blg_dg_t *q = &s_blg_dg;
    float g[BLG_DG_N], d[2];
    const unsigned w = s_blg_tw, h = s_blg_th;
    unsigned k;
    if (q->ok && q->w == w && q->h == h) { /* Schritt n-1 auswerten */
        const float fm = q->f[0] * q->f[0] + q->f[1] * q->f[1];
        for (k = 0; k < w * h; k++) { g[k] = cur[k] - (1.0f - q->a) * q->pre[k]; }
        q->nst++;
        if (fm > 0.01f && fm < 9.0f && blg_dg_shift(cur, g, w, h, d)) {
            q->sdf += d[0] * q->f[0] + d[1] * q->f[1]; q->sff += fm; q->sabs += sqrt(d[0] * d[0] + d[1] * d[1]); q->nmv++;
        }
    }
    q->ok = 0;
    if (!hd) { return; }
    { /* Bildfluss dieses Schritts: Bildmitte dieser Kamera lag im vorigen Bild bei (xp, yp) */
        float xp = 0.0f, yp = 0.0f;
        if (!bloomlag_rp_map(hd, 0.0f, 0.0f, &xp, &yp)) { return; }
        q->f[0] = -xp * 0.5f * (float)w; q->f[1] = yp * 0.5f * (float)h; /* Texel, y nach unten */
    }
    if (reproj) { if (!blg_dg_read(r, q->pre, w, h)) { return; } }
    else { memcpy(q->pre, cur, w * h * sizeof(float)); }
    q->a = a1; q->w = w; q->h = h; q->ok = 1;
    if (q->nmv >= 100u) {
        q->nrun += q->nst; q->nmv_run += q->nmv; q->sdf_run += q->sdf; q->sff_run += q->sff;
        HLOG_I("LOCBLOOM lag: Schritte=%u mit_Fluss=%u Fluss=%.3f Texel/Tick Versatz=%.3f Texel Alter=%.2f Ticks (gesamt %u: %.2f) "
               "Umprojektion=%s (W783 DIAG)", q->nst, q->nmv, sqrt(q->sff / q->nmv), q->sabs / q->nmv, -q->sdf / q->sff,
               q->nmv_run, q->sff_run > 0.0 ? -q->sdf_run / q->sff_run : 0.0, (g_cfg.loc_bloom_diag & 4) ? "aus" : "an");
        q->nst = q->nmv = 0; q->sdf = q->sff = q->sabs = 0.0;
    }
}

/* Abkling-Quad in das Hauptbild-Bloom-Ziel (render_shade.c, vor dem Draw): Ziel und Zeit merken. LoC zeichnet Abklingen und Glow
 * des Spielbilds vor der Welt (der Glow stammt aus der Kopie des vorigen Spielbilds, Messung LOCBLOOM rp W783); die Umprojektion
 * laeuft deshalb, sobald die Kamera der Welt feststeht (blg_step an der Kopie des Weltziels): B liegt dann fuer die
 * Komposition in der Kamera der angezeigten Welt, und der naechste Abklingschritt mischt den Glow derselben Kamera hinein. */
static int s_blg_tgt = -1;
static LONGLONG s_blg_tdec;
void shfx_bl_game_decay(int tgt)
{
    LARGE_INTEGER now;
    if (!g_sba_loc || tgt < 0 || tgt >= g_rtt_n || g_rtt[tgt].w <= 11u) { return; } /* nur Hauptbild 14^2 */
    QueryPerformanceCounter(&now);
    s_blg_tgt = tgt;
    s_blg_tdec = now.QuadPart;
}

/* Schritt der gemeinsamen Regel im Spielpfad (an der Kopie des Weltziels, einmal je Spielbild): V = Kamera der Welt dieses
 * Spielbilds, NULL = keine sichere Kamera. */
static void blg_step(const double *V)
{
    static bloomlag_cam_t st;
    static LONGLONG t_last;
    LARGE_INTEGER now, fq;
    rtt_entry_t *r;
    float hm[9], hd[9], cur[BLG_DG_N];
    int on, rp = 0, hdok = 0, dgcur = 0, tgt = s_blg_tgt;
    const int dg = (g_cfg.loc_bloom_diag & 2) != 0; /* DIAG(W783) Versatzmessung */
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&fq);
    s_blg_st[0]++;
    if (!V) { s_blg_st[2]++; }
    if (tgt < 0 || tgt >= g_rtt_n || g_rtt[tgt].w <= 11u || now.QuadPart - s_blg_tdec >= fq.QuadPart / 4) {
        st.ok = 0; s_blg_st[3]++; /* kein laufendes Hauptbild-Bloom (Menue, Ladebild): Kamera vergessen */
        return;
    }
    r = &g_rtt[tgt];
    on = !sb_vr_active() && r->aak == AA_K_NONE && r->tex && r->rtv && bloomlag_a(sfx_bl_a8(tgt)) > 0.0f && t_last &&
         now.QuadPart - t_last < fq.QuadPart / 4;
    t_last = now.QuadPart;
    if (dg) { /* DIAG(W783): B vor der Umprojektion und Bildfluss dieses Schritts (auch ohne Umprojektion) */
        if (g_cfg.loc_bloom_diag & 4) { on = 0; } /* Gegenprobe */
        hdok = V && st.ok && bloomlag_reproj(st.V, V, hd);
        dgcur = blg_prep(r) && blg_dg_read(r, cur, s_blg_tw, s_blg_th);
    }
    if (V && st.ok) { /* Gruende (Zeile LOCBLOOM rp): Bedingung aus, gleiche Kamera, sonst Schnitt (unten zurueckgezaehlt) */
        if (!on) { s_blg_st[7]++; } else if (!memcmp(st.V, V, sizeof st.V)) { s_blg_st[8]++; } else { s_blg_st[9]++; }
    }
    if (bloomlag_cam_step(&st, V, on, hm)) {
        s_blg_st[9]--;
        if ((rp = blg_reproj(r, hm)) != 0) { s_blg_st[1]++; } else { s_blg_st[6]++; }
    }
    if (dg && dgcur) {
        blg_dg_step(r, cur, bloomlag_alpha(bloomlag_a(sfx_bl_a8(tgt)),
                                           bloomlag_k(g_sba_loc, g_cfg.loc_bloom_fast, sfx_bloom_pct(), g_cfg.bloom_threshold)),
                    hdok ? hd : NULL, rp);
    }
    if (s_blg_st[0] >= 400u) {
        HLOG_I("LOCBLOOM rp: Spielpfad Schritte=%u umprojiziert=%u ohne_Kamera=%u ohne_Bloom=%u Weltziel_RT=%u Draws_ueber=%u "
               "Fehler=%u Ziel=%ux%u aus=%u gleich=%u Schnitt=%u (W783)", s_blg_st[0], s_blg_st[1], s_blg_st[2], s_blg_st[3],
               s_blg_st[4], s_blg_st[5], s_blg_st[6], r->pw, r->ph, s_blg_st[7], s_blg_st[8], s_blg_st[9]);
        memset(s_blg_st, 0, sizeof s_blg_st);
    }
}

void shfx_bh_diag(unsigned n_present)
{
    static unsigned next;
    char b[1600];
    int i, o = 0;
    float m[4];
    if (g_cfg.bh_diag <= 0 || !g_dev || !g_ctx || n_present < next) { return; }
    next = n_present + (unsigned)g_cfg.bh_diag;
    sb_ctx_enter();
    for (i = 0; i < g_rtt_n && o < 700; i++) {
        if (!g_rtt[i].tex || g_rtt[i].isdepth || !g_rtt[i].w || g_rtt[i].w > 32u || g_rtt[i].h > 32u) { continue; }
        bhd_mean((ID3D11Resource *)g_rtt[i].tex, m);
        o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, " spiel%ux%u=%.2f/%.2f/%.2f", g_rtt[i].w, g_rtt[i].h, m[0], m[1], m[2]);
    }
    for (i = 0; i < BH_N && o < 1400; i++) {
        bh_t *e = &s_bh[i];
        float h[4], g[4], ee[4], p[4];
        if (!e->res || !e->ok) { continue; }
        bhd_mean(e->res, m); bhd_mean((ID3D11Resource *)e->tex[BH_H], h);
        bhd_mean((ID3D11Resource *)e->tex[BH_G], g); bhd_mean((ID3D11Resource *)e->tex[BH_E], ee);
        bhd_mean(ip_bl_game_res(e->res), p); /* Spielziel dieses Eintrags (Bloom des Ticks, -1 = nicht gefunden) */
        o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE,
                         " | r6_%ux%u S=%.2f/%.2f/%.2f H=%.2f/%.2f/%.2f G=%.2f/%.2f/%.2f E=%.2f/%.2f/%.2f P=%.2f/%.2f/%.2f",
                         e->w, e->h, m[0], m[1], m[2], h[0], h[1], h[2], g[0], g[1], g[2], ee[0], ee[1], ee[2], p[0], p[1], p[2]);
    }
    sb_ctx_leave();
    if (o > 0) { HLOG_I("BHDIAG n=%u%s", n_present, b); }
}

/* W900 SB-WHITEOUT (GitHub #266): dieselben Mittelwerte wie BHDIAG einmal fuer das F11-Paket (sb_th_format live, nie im
 * Absturz). Die Nachtsicht-Komposition rechnet R1 = R1*R1 + 2*Bloom und verstaerkt danach dot(R1, R1)*4 - ein gesaettigtes
 * Bloom-Ziel (Spielziel <= 32^2 bzw. R6-Historie der Zwischenbilder) ergaebe ein weisses Bild. Werte in 8-Bit-Stufen
 * (255 = weiss), -1 = nicht lesbar. Nur Zahlen, keine Eingaben. */
void shfx_bloom_f11(char *o, size_t cap)
{
    float m[4];
    int i, n = 0;
    size_t u;
    if (!o || !cap) { return; }
    o[0] = '\0';
    if (!g_dev || !g_ctx) { return; }
    u = 0;
    sb_ctx_enter();
    for (i = 0; i < g_rtt_n && n < 6; i++) {
        if (!g_rtt[i].tex || g_rtt[i].isdepth || !g_rtt[i].w || g_rtt[i].w > 32u || g_rtt[i].h > 32u) { continue; }
        bhd_mean((ID3D11Resource *)g_rtt[i].tex, m);
        _snprintf_s(o + u, cap - u, _TRUNCATE, " game%ux%u=%.0f/%.0f/%.0f", g_rtt[i].w, g_rtt[i].h, m[0], m[1], m[2]);
        u = strlen(o);
        n++;
    }
    for (i = 0; i < BH_N; i++) {
        bh_t *e = &s_bh[i];
        float h[4], s[4];
        if (!e->res || !e->ok) { continue; }
        bhd_mean(e->res, s);
        bhd_mean((ID3D11Resource *)e->tex[BH_H], h);
        _snprintf_s(o + u, cap - u, _TRUNCATE, " r6_%ux%u=%.0f/%.0f/%.0f (history %.0f/%.0f/%.0f, tick %u)", e->w, e->h,
                    s[0], s[1], s[2], h[0], h[1], h[2], e->tser);
        u = strlen(o);
    }
    sb_ctx_leave();
}

/* p0 = (Texelgroesse Quelle x/y, Schwelle, Knie), p1 = (Richtung x/y, Sigma-Schritt, -),
 * p2 = (glow, spill, light, -), p3 = (SSAO: Radius px, -, -, Staerke),
 * p4 = (Farbtemperatur r/g/b, Saettigung), p5 = (Lift, 1/Gamma, Gain, Farbe an),
 * p6 = (DIAG-Ansicht, -, -, -) */
#define SFX_PS_HEAD \
    "cbuffer P : register(b0) { float4 p0; float4 p1; float4 p2; float4 p3; float4 p4; float4 p5; float4 p6; float4 p7; };\n" \
    "Texture2D t0 : register(t0); Texture2D t1 : register(t1); Texture2D t2 : register(t2); Texture2D t3 : register(t3);\n" \
    "Texture2D t4 : register(t4);\n" \
    "SamplerState s0 : register(s0);\n" \
    "struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };\n"

/* Hellpass + 4x4-Mittel (vier bilineare Abgriffe) */
static const char kSFX_PS_BRIGHT[] = SFX_PS_HEAD
    "float3 bp(float3 c, float th) { float m = max(c.r, max(c.g, c.b));\n"
    "  return c * saturate((m - th) / p0.w); }\n"
    "float4 main(O i) : SV_Target { float2 d = p0.xy;\n"
    "  float th = p0.z;\n"
    "  if (p1.w > 0.0) { float3 l = t1.SampleLevel(s0, i.uv, 0).rgb; th = max(th, max(l.r, max(l.g, l.b)) * p1.w); }\n" /* W465 LoC: lokaler Kontrast */
    "  float3 c = bp(t0.Sample(s0, i.uv + float2(-d.x, -d.y)).rgb, th) + bp(t0.Sample(s0, i.uv + float2(d.x, -d.y)).rgb, th)\n"
    "           + bp(t0.Sample(s0, i.uv + float2(-d.x, d.y)).rgb, th) + bp(t0.Sample(s0, i.uv + float2(d.x, d.y)).rgb, th);\n"
    "  return float4(c * 0.25, 1); }\n";

/* 4x4-Verkleinerung ohne Hellpass */
static const char kSFX_PS_DOWN[] = SFX_PS_HEAD
    "float4 main(O i) : SV_Target { float2 d = p0.xy;\n"
    "  float3 c = t0.Sample(s0, i.uv + float2(-d.x, -d.y)).rgb + t0.Sample(s0, i.uv + float2(d.x, -d.y)).rgb\n"
    "           + t0.Sample(s0, i.uv + float2(-d.x, d.y)).rgb + t0.Sample(s0, i.uv + float2(d.x, d.y)).rgb;\n"
    "  return float4(c * 0.25, 1); }\n";

/* Gauss 9 Abgriffe (bilinear, effektiv 17 Texel), Richtung p1.xy */
static const char kSFX_PS_BLUR[] = SFX_PS_HEAD
    "float4 main(O i) : SV_Target {\n"
    "  static const float w[5] = { 0.2270270270, 0.3162162162, 0.0702702703, 0.0, 0.0 };\n"
    "  static const float o[3] = { 0.0, 1.3846153846, 3.2307692308 };\n"
    "  float2 d = p1.xy * p1.z; float3 c = t0.Sample(s0, i.uv).rgb * w[0];\n"
    "  [unroll] for (int k = 1; k < 3; k++) { c += (t0.Sample(s0, i.uv + d * o[k]).rgb + t0.Sample(s0, i.uv - d * o[k]).rgb) * w[k]; }\n"
    "  return float4(c, 1); }\n";

/* Zusammensetzen: Original * Abdunklung(unbeleuchtet) + Glow + Spill (W121, unveraendert) */
static const char kSFX_PS_COMP[] = SFX_PS_HEAD
    "float4 main(O i) : SV_Target {\n"
    "  float4 c = t0.Load(int3(int2(i.p.xy), 0));\n"
    "  float m = max(c.r, max(c.g, c.b));\n"
    "  float k = lerp(p2.z, 1.0, smoothstep(0.35, 0.8, m));\n"
    "  float3 g = t1.Sample(s0, i.uv).rgb * p2.x + t2.Sample(s0, i.uv).rgb * p2.y;\n"
    "  float3 r = c.rgb * k + g * (1.0 - c.rgb * 0.5);\n"
    "  return float4(saturate(r), c.a); }\n";

/* W131 SHADER-OPT2: wie COMP, dazu SSAO (t3, ausser an leuchtenden Pixeln) und
 * Farbabstimmung (Farbtemperatur, Lift/Gain, Gamma, Saettigung). */
static const char kSFX_PS_COMPX[] = SFX_PS_HEAD
    "float4 main(O i) : SV_Target {\n"
    "  float4 c = t0.Load(int3(int2(i.p.xy), 0));\n"
    "  float m = max(c.r, max(c.g, c.b));\n"
    "  float k = lerp(p2.z, 1.0, smoothstep(0.35, 0.8, m));\n"
    "  float3 g = t1.Sample(s0, i.uv).rgb * p2.x + t2.Sample(s0, i.uv).rgb * p2.y;\n"
    "  float3 r = c.rgb * k + g * (1.0 - c.rgb * 0.5);\n"
    "  float ao = 1.0;\n"
    "  if (p3.w > 0.0) { ao = t3.Load(int3(int2(i.p.xy), 0)).r; r *= saturate(1.0 - (1.0 - ao) * 2.0 * p3.w * (1.0 - smoothstep(0.6, 0.9, m))); }\n" /* 100 % = doppelte Verdeckung (W131_d1: AO min 0,62) */
    "  if (p5.w > 0.0) { r = saturate(r) * p4.rgb;\n"
    "    r = saturate(r * p5.z + p5.x * (1.0 - r));\n"
    "    r = pow(max(r, 0.0), p5.y);\n"
    "    float l = dot(r, float3(0.2126, 0.7152, 0.0722)); r = l + (r - l) * p4.w; }\n"
    "  if (p7.x > 0.0) { float3 fl = t4.Load(int3(1, 0, 0)).rgb * p7.x;\n" /* W465: LoC-Blitzlicht */
    "    float2 q = (i.p.xy - p7.yz) / max(p7.w, 1.0); float fa = 0.45 + 0.55 * saturate(1.0 - 0.6 * dot(q, q));\n"
    "    r += (r * 1.6 + 0.035) * fl * fa * (1.0 - smoothstep(0.55, 0.9, m)); }\n"
    "  if (p6.x == 1.0) { r = ao.xxx; }\n"
    "  return float4(saturate(r), c.a); }\n";

/* W465: warm gewichteter Mittelwert des Hellpass-Bilds (1/16, t0, lokaler Kontrast) im Fensterbereich (Mitte,
 * x 0,2..0,8, y 0,05..0,6) -> 1x1. Warm = Feuer/Explosion/Muendungsfeuer; Himmel (blau), Radar/HUD (gruen) und
 * grosse helle Flaechen zaehlen kaum (Messung W465: Schuss 5x Grundwert). */
static const char kSFX_PS_MEAN[] = SFX_PS_HEAD
    "float4 main(O i) : SV_Target { float3 c = float3(0, 0, 0);\n"
    "  [unroll] for (int y = 0; y < 12; y++) { [unroll] for (int x = 0; x < 16; x++) {\n"
    "    float2 uv = float2(0.2 + 0.6 * (x + 0.5) / 16.0, 0.05 + 0.55 * (y + 0.5) / 12.0);\n"
    "    float3 s = t0.SampleLevel(s0, uv, 0).rgb; c += s * saturate((s.r - s.b) * 3.0 / max(max(s.r, s.g), 1e-4)); } }\n"
    "  return float4(c / 192.0, 1); }\n";

/* W465: Blitz-Zustand 2x1: x=0 gleitender Mittelwert, x=1 Lichtfarbe (Anstieg, abklingend).
 * t0 = Mittelwert jetzt (1x1), t1 = Zustand vorher; p0 = (Mischrate Mittelwert, Abklingfaktor, Verstaerkung, Neustart) */
static const char kSFX_PS_FLASH[] = SFX_PS_HEAD
    "float4 main(O i) : SV_Target { float3 cur = t0.Load(int3(0, 0, 0)).rgb;\n"
    "  float3 avg = t1.Load(int3(0, 0, 0)).rgb, fl = t1.Load(int3(1, 0, 0)).rgb;\n"
    "  if (p0.w > 0.5) { avg = cur; fl = float3(0, 0, 0); }\n"
    "  if (i.p.x < 1.0) { return float4(lerp(avg, cur, p0.x), 1); }\n"
    "  float3 d = max(cur - avg * 1.1 - 0.0004, 0.0) * p0.z;\n"
    "  return float4(min(max(fl * p0.y, d), 1.5), 1); }\n";

/* W131 SHADER-OPT2: FXAA (eigene Umsetzung des veroeffentlichten Verfahrens,
 * Lottes 2009 - Luma-Kontrast, Kantenrichtung, Kantensuche, Subpixel-Anteil;
 * kein uebernommener Code). Gleiche Rechnung wie rq_fxaa (render_psgen.c). */
static const char kSFX_PS_FXAA[] = SFX_PS_HEAD
    "float lu(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }\n"
    "float3 sm(float2 uv) { return t0.SampleLevel(s0, uv, 0).rgb; }\n"
    "float4 main(O i) : SV_Target {\n"
    "  float2 d = p0.xy, uv = i.uv; float4 c4 = t0.Load(int3(int2(i.p.xy), 0)); float3 cm = c4.rgb;\n"
    "  float lm = lu(cm), ln = lu(sm(uv + float2(0.0, -d.y))), ls = lu(sm(uv + float2(0.0, d.y)));\n"
    "  float le = lu(sm(uv + float2(d.x, 0.0))), lw = lu(sm(uv + float2(-d.x, 0.0)));\n"
    "  float lmin = min(lm, min(min(ln, ls), min(le, lw))), lmax = max(lm, max(max(ln, ls), max(le, lw)));\n"
    "  float rng = lmax - lmin; if (rng < max(0.0312, lmax * 0.125)) { return c4; }\n"
    "  float lnw = lu(sm(uv - d)), lse = lu(sm(uv + d)), lne = lu(sm(uv + float2(d.x, -d.y))), lsw = lu(sm(uv + float2(-d.x, d.y)));\n"
    "  float eh = abs(0.25 * lnw - 0.5 * ln + 0.25 * lne) + abs(0.5 * lw - lm + 0.5 * le) + abs(0.25 * lsw - 0.5 * ls + 0.25 * lse);\n"
    "  float ev = abs(0.25 * lnw - 0.5 * lw + 0.25 * lsw) + abs(0.5 * ln - lm + 0.5 * ls) + abs(0.25 * lne - 0.5 * le + 0.25 * lse);\n"
    "  bool hz = eh >= ev;\n"
    "  float sub = saturate(abs((2.0 * (ln + ls + le + lw) + lnw + lne + lsw + lse) / 12.0 - lm) / rng);\n"
    "  sub = smoothstep(0.0, 1.0, sub); sub = sub * sub * 0.75;\n"
    "  float l1 = hz ? ln : lw, l2 = hz ? ls : le, g1 = abs(l1 - lm), g2 = abs(l2 - lm);\n"
    "  float st = hz ? d.y : d.x, ll, gr; if (g1 >= g2) { st = -st; ll = 0.5 * (l1 + lm); gr = g1; } else { ll = 0.5 * (l2 + lm); gr = g2; }\n"
    "  float2 e = uv; if (hz) { e.y += st * 0.5; } else { e.x += st * 0.5; }\n"
    "  float2 of = hz ? float2(d.x, 0.0) : float2(0.0, d.y); float2 q1 = e - of, q2 = e + of;\n"
    "  float e1 = lu(sm(q1)) - ll, e2 = lu(sm(q2)) - ll;\n"
    "  bool r1 = abs(e1) >= gr * 0.25, r2 = abs(e2) >= gr * 0.25;\n"
    "  static const float qs[10] = { 1.0, 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 4.0, 8.0 };\n"
    "  [unroll] for (int k = 1; k < 10; k++) {\n"
    "    if (!r1) { q1 -= of * qs[k]; e1 = lu(sm(q1)) - ll; r1 = abs(e1) >= gr * 0.25; }\n"
    "    if (!r2) { q2 += of * qs[k]; e2 = lu(sm(q2)) - ll; r2 = abs(e2) >= gr * 0.25; } }\n"
    "  float d1 = hz ? uv.x - q1.x : uv.y - q1.y, d2 = hz ? q2.x - uv.x : q2.y - uv.y;\n"
    "  bool dir1 = d1 < d2; float po = 0.5 - min(d1, d2) / max(d1 + d2, 1e-6);\n"
    "  bool ok = ((dir1 ? e1 : e2) < 0.0) != (lm < ll);\n"
    "  float fo = max(ok ? po : 0.0, sub); float2 fu = uv; if (hz) { fu.y += fo * st; } else { fu.x += fo * st; }\n"
    "  return float4(sm(fu), c4.a); }\n";

/* W592 EDGE-AA: SMAA (eigene Umsetzung des veroeffentlichten morphologischen Verfahrens, Jimenez et al. 2012 /
 * MLAA Reshetov 2009 - Luma-Kanten mit lokaler Kontrastanpassung, orthogonale Muster mit Suche entlang der Kante,
 * Abdeckung analytisch aus der Linie durch die Stufenmitten statt Flaechen-/Suchtextur, Nachbarmischung; ohne
 * Diagonalen/Ecken, ohne TAA; kein uebernommener Code/keine fremden Daten). Modell und Pruefung: BERICHT_M2 W592.
 * Pass 1: Kanten (t0 = Bild) -> R8G8 (r = Kante links, g = Kante oben). p0.x = Schwelle, p0.zw = Groesse. */
static const char kSFX_PS_SMAA_E[] = SFX_PS_HEAD
    "float lu(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }\n"
    "float lp(int2 q) { return lu(t0.Load(int3(clamp(q, int2(0, 0), int2(p0.zw) - 1), 0)).rgb); }\n"
    "float4 main(O i) : SV_Target {\n"
    "  int2 px = int2(i.p.xy);\n"
    "  float l = lp(px), ll = lp(px + int2(-1, 0)), lt = lp(px + int2(0, -1));\n"
    "  float2 d = abs(l - float2(ll, lt));\n"
    "  float2 e = step(p0.x, d);\n"
    "  if (px.x == 0) { e.x = 0.0; } if (px.y == 0) { e.y = 0.0; }\n"
    "  if (e.x + e.y == 0.0) { return float4(0, 0, 0, 0); }\n"
    "  float lr = lp(px + int2(1, 0)), lb = lp(px + int2(0, 1)), l2 = lp(px + int2(-2, 0)), t2 = lp(px + int2(0, -2));\n"
    "  float m = max(max(d.x, d.y), max(max(abs(l - lr), abs(l - lb)), max(abs(ll - l2), abs(lt - t2))));\n"
    "  e *= step(m, 2.0 * d);\n"
    "  return float4(e, 0, 0); }\n";

/* Pass 2: Gewichte (t0 = Kanten) -> RGBA8: r = Pixel nimmt Farbe von oben, g = oberer Nachbar nimmt Farbe des Pixels,
 * b/a ebenso fuer links. Kante entlang gesucht (bis 24 Pixel je Richtung, Abbruch an kreuzenden Kanten); die Enden
 * biegen um eine halbe Stufe zur Seite der kreuzenden Kante (+-0,5), Linie Ende -> Mitte -> Ende, Flaeche je Pixel. */
static const char kSFX_PS_SMAA_W[] = SFX_PS_HEAD
    "float2 E(int2 q) { if (q.x < 0 || q.y < 0 || q.x >= (int)p0.z || q.y >= (int)p0.w) { return float2(0, 0); } return t0.Load(int3(q, 0)).rg; }\n"
    "float2 sar(float xa, float ya, float xb, float yb, float x) {\n"
    "  float x1 = max(x, xa), x2 = min(x + 1.0, xb); if (x2 <= x1) { return float2(0, 0); }\n"
    "  float k = (yb - ya) / (xb - xa), y1 = ya + k * (x1 - xa), y2 = ya + k * (x2 - xa);\n"
    "  if (y1 * y2 >= 0.0) { float a = (y1 + y2) * 0.5 * (x2 - x1); return a > 0.0 ? float2(a, 0.0) : float2(0.0, -a); }\n"
    "  float xc = x1 + (x2 - x1) * y1 / (y1 - y2), a1 = y1 * (xc - x1) * 0.5, a2 = y2 * (x2 - xc) * 0.5;\n"
    "  return float2(max(a1, 0.0) + max(a2, 0.0), max(-a1, 0.0) + max(-a2, 0.0)); }\n"
    "float2 area(float d1, float d2, float h1, float h2) {\n"
    "  float L = d1 + d2 + 1.0; float2 r = float2(0, 0);\n"
    "  if (h1 != 0.0) { r += sar(0.0, h1, L * 0.5, 0.0, d1); }\n"
    "  if (h2 != 0.0) { r += sar(L * 0.5, 0.0, L, h2, d1); }\n"
    "  return r; }\n"
    "float hv(float b, float a) { return (b > 0.5 && a < 0.5) ? -0.5 : ((a > 0.5 && b < 0.5) ? 0.5 : 0.0); }\n"
    "float4 main(O i) : SV_Target {\n"
    "  int2 p = int2(i.p.xy); float2 e = E(p); float4 w = float4(0, 0, 0, 0); int k, d1, d2;\n"
    "  if (e.y > 0.5) {\n"
    "    d1 = 0; [loop] for (k = 0; k < 24; k++) { int x = p.x - d1; if (E(int2(x - 1, p.y)).y > 0.5 && E(int2(x, p.y)).x < 0.5 && E(int2(x, p.y - 1)).x < 0.5) { d1++; } else { break; } }\n"
    "    d2 = 0; [loop] for (k = 0; k < 24; k++) { int x = p.x + d2 + 1; if (E(int2(x, p.y)).y > 0.5 && E(int2(x, p.y)).x < 0.5 && E(int2(x, p.y - 1)).x < 0.5) { d2++; } else { break; } }\n"
    "    float2 a = area((float)d1, (float)d2, hv(E(int2(p.x - d1, p.y)).x, E(int2(p.x - d1, p.y - 1)).x),\n"
    "                    hv(E(int2(p.x + d2 + 1, p.y)).x, E(int2(p.x + d2 + 1, p.y - 1)).x));\n"
    "    w.r = a.y; w.g = a.x; }\n"
    "  if (e.x > 0.5) {\n"
    "    d1 = 0; [loop] for (k = 0; k < 24; k++) { int y = p.y - d1; if (E(int2(p.x, y - 1)).x > 0.5 && E(int2(p.x, y)).y < 0.5 && E(int2(p.x - 1, y)).y < 0.5) { d1++; } else { break; } }\n"
    "    d2 = 0; [loop] for (k = 0; k < 24; k++) { int y = p.y + d2 + 1; if (E(int2(p.x, y)).x > 0.5 && E(int2(p.x, y)).y < 0.5 && E(int2(p.x - 1, y)).y < 0.5) { d2++; } else { break; } }\n"
    "    float2 a = area((float)d1, (float)d2, hv(E(int2(p.x, p.y - d1)).y, E(int2(p.x - 1, p.y - d1)).y),\n"
    "                    hv(E(int2(p.x, p.y + d2 + 1)).y, E(int2(p.x - 1, p.y + d2 + 1)).y));\n"
    "    w.b = a.y; w.a = a.x; }\n"
    "  return w; }\n";

/* Pass 3: Nachbarmischung (t0 = Bild, t1 = Gewichte), staerkere Richtung (waagrecht/senkrecht) wie SMAA. */
static const char kSFX_PS_SMAA_N[] = SFX_PS_HEAD
    "float4 main(O i) : SV_Target {\n"
    "  int2 p = int2(i.p.xy), mx = int2(p0.zw) - 1;\n"
    "  float4 c = t0.Load(int3(p, 0)), w = t1.Load(int3(p, 0));\n"
    "  float wt = w.r, wl = w.b;\n"
    "  float wb = p.y < mx.y ? t1.Load(int3(p + int2(0, 1), 0)).g : 0.0;\n"
    "  float wr = p.x < mx.x ? t1.Load(int3(p + int2(1, 0), 0)).a : 0.0;\n"
    "  if (max(wl, wr) > max(wt, wb)) { float s = wl + wr; if (s > 1.0) { wl /= s; wr /= s; }\n"
    "    return float4(c.rgb * (1.0 - wl - wr) + t0.Load(int3(max(p - int2(1, 0), int2(0, 0)), 0)).rgb * wl +\n"
    "                  t0.Load(int3(min(p + int2(1, 0), mx), 0)).rgb * wr, c.a); }\n"
    "  if (max(wt, wb) > 0.0) { float s = wt + wb; if (s > 1.0) { wt /= s; wb /= s; }\n"
    "    return float4(c.rgb * (1.0 - wt - wb) + t0.Load(int3(max(p - int2(0, 1), int2(0, 0)), 0)).rgb * wt +\n"
    "                  t0.Load(int3(min(p + int2(0, 1), mx), 0)).rgb * wb, c.a); }\n"
    "  return c; }\n";

/* W131 SHADER-OPT2: SSAO aus der Backbuffer-Tiefe (t0 = D24 als R24). Eigene
 * Umsetzung: Tiefe linearisiert (1/(1-z) ~ w/n bei fernem far), Ebene der
 * Mitte aus den kleineren einseitigen Gradienten, 8 Abgriffe auf einer Spirale
 * (4x4-Rotationsmuster, das AOBLUR wieder ausmittelt); ein Abgriff verdeckt,
 * wenn er vor der Ebene liegt (relativ 1..5 % voll, ab 20..40 % ausgeblendet). */
#define SFX_PS_LZ "float lz(float z) { return 1.0 / max(1.0 - z, 1e-6); }\n"
static const char kSFX_PS_AO[] = SFX_PS_HEAD SFX_PS_LZ
    "float4 main(O i) : SV_Target {\n"
    "  int2 px = int2(i.p.xy), mx = int2(p0.zw) - 1;\n"
    "  float z = t0.Load(int3(px, 0)).r;\n"
    "  if (p3.y == 2.0) { float v = saturate(-log10(max(1.0 - z, 1e-7)) / 7.0); return float4(v, v, v, 1); }\n" /* DIAG ssao_view=2 */
    "  if (z >= 0.999999) { return float4(1, 1, 1, 1); }\n"
    "  float dc = lz(z);\n"
    "  float dl = lz(t0.Load(int3(clamp(px + int2(-1, 0), int2(0, 0), mx), 0)).r), dr = lz(t0.Load(int3(clamp(px + int2(1, 0), int2(0, 0), mx), 0)).r);\n"
    "  float du = lz(t0.Load(int3(clamp(px + int2(0, -1), int2(0, 0), mx), 0)).r), dd = lz(t0.Load(int3(clamp(px + int2(0, 1), int2(0, 0), mx), 0)).r);\n"
    "  float gx = abs(dr - dc) < abs(dc - dl) ? dr - dc : dc - dl;\n"
    "  float gy = abs(dd - dc) < abs(dc - du) ? dd - dc : dc - du;\n"
    "  float ang = ((float)((px.x & 3) * 4 + (px.y & 3)) + 0.5) * 0.39269908;\n"
    "  float occ = 0.0;\n"
    "  [unroll] for (int k = 0; k < 8; k++) {\n"
    "    float a = ang + (float)k * 2.3999632, rr = ((float)k + 0.5) / 8.0;\n"
    "    float2 o = float2(cos(a), sin(a)) * (rr * p3.x);\n"
    "    int2 q = clamp(px + int2(round(o)), int2(0, 0), mx);\n"
    "    float ds = lz(t0.Load(int3(q, 0)).r);\n"
    "    float df = (dc + gx * o.x + gy * o.y - ds) / dc;\n"
    "    occ += saturate(df * 25.0 - 0.25) * saturate((0.4 - df) * 5.0); }\n"
    "  float ao = 1.0 - occ / 8.0;\n"
    "  return float4(ao, ao, ao, 1); }\n";

/* 4x4-Mittel der AO (t0) mit Tiefengewicht (t1 = Tiefe) */
static const char kSFX_PS_AOBLUR[] = SFX_PS_HEAD SFX_PS_LZ
    "float4 main(O i) : SV_Target {\n"
    "  int2 px = int2(i.p.xy), mx = int2(p0.zw) - 1;\n"
    "  float dc = lz(t1.Load(int3(px, 0)).r), acc = 0.0, ws = 0.0;\n"
    "  [unroll] for (int y = -2; y < 2; y++) { [unroll] for (int x = -2; x < 2; x++) {\n"
    "    int2 q = clamp(px + int2(x, y), int2(0, 0), mx);\n"
    "    float w = saturate(1.0 - abs(lz(t1.Load(int3(q, 0)).r) - dc) / (dc * 0.05)) + 0.001;\n"
    "    acc += t0.Load(int3(q, 0)).r * w; ws += w; } }\n"
    "  float ao = acc / ws;\n"
    "  return float4(ao, ao, ao, 1); }\n";

enum { SP_BRIGHT, SP_DOWN, SP_BLUR, SP_COMP, SP_COMPX, SP_FXAA, SP_AO, SP_AOBLUR, SP_MEAN, SP_FLASH, SP_SMAA_E, SP_SMAA_W, SP_SMAA_N, SP_N }; /* W592: SMAA */
#define SFX_NTEX 13 /* W465: 8 = Mittelwert 1x1, 9/10 = Blitz-Zustand 2x1 (Wechselpuffer); W592: 11 = SMAA-Kanten, 12 = SMAA-Gewichte */
static ID3D11VertexShader *sfx_vs;
static ID3D11PixelShader *sfx_ps[SP_N];
static ID3D11Buffer *sfx_cb;
static ID3D11SamplerState *sfx_smp;
static ID3D11BlendState *sfx_bs;
static ID3D11RasterizerState *sfx_rs;
static ID3D11DepthStencilState *sfx_ds;
static int sfx_state; /* 0 noch nicht, 1 bereit, -1 gescheitert */
/* Zwischenbilder: 0 = Kopie (BB-Format), 1/2 = 1/4, 3/4 = 1/16,
 * W131: 5 = Zwischenstand vor FXAA (BB-Format), 6/7 = SSAO roh/geglaettet (R8, bei Bedarf) */
static ID3D11Texture2D *sfx_tex[SFX_NTEX];
static ID3D11ShaderResourceView *sfx_srv[SFX_NTEX];
static ID3D11RenderTargetView *sfx_rtv[SFX_NTEX];
static unsigned sfx_w[SFX_NTEX], sfx_h[SFX_NTEX];
static DXGI_FORMAT sfx_fmt;
static unsigned sfx_napply;
static ID3D11ShaderResourceView *sfx_t4; /* W465: 5. Eingang (t4) fuer sfx_pass, sonst NULL */
static int sfx_fl_cur = 9, sfx_fl_reset = 1; /* W465: aktueller Blitz-Zustand (9/10), Neustart */
static LONGLONG sfx_fl_t; /* W465: letzte Auswertung (QPC) */
static int sfx_noupd; /* TEST(W465) shfx_var: Blitz-Zustand nur lesen */
static ID3D11ShaderResourceView *sfx_bsrc; /* W559: Quelle der Leuchten-Kette (hochaufgeloestes Foto: verkleinerte Mip-Stufe), NULL = Kopie 0 */
static unsigned sfx_bsw, sfx_bsh;
static float sfx_fl_hold; /* W465: Sekunden seit Neustart des Blitz-Zustands */
static int sfx_scene_last = -1; /* W465: Szenenwechsel -> Blitz-Zustand neu */
static int sfx_scene; /* W465: LoC-Szene dieses Bilds (loc_render_post_scene), SB 1 */

static int sfx_init(void)
{
    static const char *const ps_src[SP_N] = { kSFX_PS_BRIGHT, kSFX_PS_DOWN, kSFX_PS_BLUR, kSFX_PS_COMP,
                                              kSFX_PS_COMPX, kSFX_PS_FXAA, kSFX_PS_AO, kSFX_PS_AOBLUR,
                                              kSFX_PS_MEAN, kSFX_PS_FLASH, kSFX_PS_SMAA_E, kSFX_PS_SMAA_W, kSFX_PS_SMAA_N };
    ID3DBlob *b = NULL;
    D3D11_BUFFER_DESC bd;
    D3D11_SAMPLER_DESC sd;
    D3D11_BLEND_DESC bld;
    D3D11_RASTERIZER_DESC rd;
    D3D11_DEPTH_STENCIL_DESC dsd;
    int k;
    if (sfx_state) { return sfx_state > 0; }
    sfx_state = -1;
    if (!g_dev) { return 0; }
    if (!sb_im_compile(kSFX_VS, "vs_4_0", &b)) { HLOG_E("SHFX: VS-Uebersetzung gescheitert"); return 0; }
    ID3D11Device_CreateVertexShader(g_dev, SFX_BPTR(b), SFX_BSIZE(b), NULL, &sfx_vs);
    SFX_BREL(b);
    for (k = 0; k < SP_N; k++) {
        b = NULL;
        if (!sb_im_compile(ps_src[k], "ps_4_0", &b)) { HLOG_E("SHFX: PS %d gescheitert", k); return 0; }
        ID3D11Device_CreatePixelShader(g_dev, SFX_BPTR(b), SFX_BSIZE(b), NULL, &sfx_ps[k]);
        SFX_BREL(b);
        if (!sfx_ps[k]) { return 0; }
    }
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = 128;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &sfx_cb))) { return 0; }
    memset(&sd, 0, sizeof sd);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(ID3D11Device_CreateSamplerState(g_dev, &sd, &sfx_smp))) { return 0; }
    memset(&bld, 0, sizeof bld);
    bld.RenderTarget[0].BlendEnable = FALSE;
    bld.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(ID3D11Device_CreateBlendState(g_dev, &bld, &sfx_bs))) { return 0; }
    memset(&rd, 0, sizeof rd);
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if (FAILED(ID3D11Device_CreateRasterizerState(g_dev, &rd, &sfx_rs))) { return 0; }
    memset(&dsd, 0, sizeof dsd);
    dsd.DepthEnable = FALSE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dsd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    if (FAILED(ID3D11Device_CreateDepthStencilState(g_dev, &dsd, &sfx_ds))) { return 0; }
    sfx_state = 1;
    HLOG_I("SHFX: Nachbearbeitung bereit (%d Shader, W131: Farbe/FXAA/SSAO)", SP_N);
    return 1;
}

static void sfx_free_tex(void)
{
    int k;
    for (k = 0; k < SFX_NTEX; k++) {
        if (sfx_rtv[k]) { ID3D11RenderTargetView_Release(sfx_rtv[k]); sfx_rtv[k] = NULL; }
        if (sfx_srv[k]) { ID3D11ShaderResourceView_Release(sfx_srv[k]); sfx_srv[k] = NULL; }
        if (sfx_tex[k]) { ID3D11Texture2D_Release(sfx_tex[k]); sfx_tex[k] = NULL; }
        sfx_w[k] = sfx_h[k] = 0;
    }
    sfx_fl_reset = 1; /* W465 */
}

static int sfx_mk(int k, unsigned w, unsigned h, DXGI_FORMAT f, int rt)
{
    D3D11_TEXTURE2D_DESC td;
    memset(&td, 0, sizeof td);
    td.Width = w ? w : 1;
    td.Height = h ? h : 1;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = f;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (rt ? D3D11_BIND_RENDER_TARGET : 0);
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &sfx_tex[k]))) { return 0; }
    if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)sfx_tex[k], NULL, &sfx_srv[k]))) { return 0; }
    if (rt && FAILED(ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)sfx_tex[k], NULL, &sfx_rtv[k]))) { return 0; }
    sfx_w[k] = td.Width;
    sfx_h[k] = td.Height;
    return 1;
}

static int sfx_size(unsigned w, unsigned h, DXGI_FORMAT f)
{
    if (sfx_tex[0] && sfx_w[0] == w && sfx_h[0] == h && sfx_fmt == f) { return 1; }
    sfx_free_tex();
    sfx_fmt = f;
    if (!sfx_mk(0, w, h, f, 0) ||
        !sfx_mk(1, (w + 3) / 4, (h + 3) / 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 1) ||
        !sfx_mk(2, (w + 3) / 4, (h + 3) / 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 1) ||
        !sfx_mk(3, (w + 15) / 16, (h + 15) / 16, DXGI_FORMAT_R16G16B16A16_FLOAT, 1) ||
        !sfx_mk(4, (w + 15) / 16, (h + 15) / 16, DXGI_FORMAT_R16G16B16A16_FLOAT, 1)) {
        HLOG_W("SHFX: Zwischenbilder %ux%u fmt=%d nicht anlegbar", w, h, (int)f);
        sfx_free_tex();
        return 0;
    }
    HLOG_I("SHFX: Zwischenbilder %ux%u (1/4 %ux%u, 1/16 %ux%u)", w, h, sfx_w[1], sfx_h[1], sfx_w[3], sfx_h[3]);
    return 1;
}

/* W131: Zwischenbild k (5..7) bei Bedarf in voller Groesse anlegen */
static int sfx_need(int k, DXGI_FORMAT f)
{
    if (sfx_tex[k]) { return 1; }
    if (!sfx_mk(k, sfx_w[0], sfx_h[0], f, 1)) {
        HLOG_W("SHFX: Zwischenbild %d (%ux%u fmt=%d) nicht anlegbar", k, sfx_w[0], sfx_h[0], (int)f);
        return 0;
    }
    return 1;
}

static void sfx_pass(int ps, ID3D11RenderTargetView *rtv, unsigned w, unsigned h,
                     ID3D11ShaderResourceView *a, ID3D11ShaderResourceView *b, ID3D11ShaderResourceView *c,
                     ID3D11ShaderResourceView *d, const float p[32])
{
    D3D11_MAPPED_SUBRESOURCE m;
    D3D11_VIEWPORT vp;
    ID3D11ShaderResourceView *sv[5];
    ID3D11ShaderResourceView *nul[5] = { NULL, NULL, NULL, NULL, NULL };
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)sfx_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, p, 128);
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)sfx_cb, 0);
    }
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 5, nul); /* Ziel nie zugleich als SRV */
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &rtv, NULL); /* auch kein DSV (BB-Tiefe als SRV) */
    vp.TopLeftX = 0.0f; vp.TopLeftY = 0.0f;
    vp.Width = (float)w; vp.Height = (float)h;
    vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_PSSetShader(g_ctx, sfx_ps[ps], NULL, 0);
    sv[0] = a; sv[1] = b; sv[2] = c; sv[3] = d; sv[4] = sfx_t4;
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 5, sv);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);
}

/* W131: Parameter der Farbabstimmung (p4/p5) */
static void sfx_grade_params(float p[32])
{
    float t = (float)sfx_pct(g_cfg.color_temp, -100, 100) / 100.0f;
    float r = 1.0f + 0.10f * t, g = 1.0f + 0.01f * t, b = 1.0f - 0.10f * t;
    float l = 0.2126f * r + 0.7152f * g + 0.0722f * b; /* Helligkeit erhalten */
    p[16] = r / l; p[17] = g / l; p[18] = b / l;
    p[19] = (float)sfx_pct(g_cfg.color_sat, 0, 200) / 100.0f;
    p[20] = (float)sfx_pct(g_cfg.color_lift, -50, 50) / 500.0f;          /* +-0,1 */
    p[21] = 100.0f / (float)sfx_pct(g_cfg.color_gamma, 50, 200);         /* Exponent 1/Gamma */
    p[22] = (float)sfx_pct(g_cfg.color_gain, 50, 200) / 100.0f;
    p[23] = 1.0f;
}

/* DIAG(W465) shfx_flash_diag=1: Blitz-Zustand (2x1) und Mittelwert (1x1) zuruecklesen und alle 10 Bilder loggen
 * (Kalibrierung; blockiert die GPU, nur fuer Messlaeufe). */
static float sfx_h2f(unsigned short h)
{
    unsigned e = (h >> 10) & 31u, m = h & 1023u;
    float v = e == 0u ? (float)m / 16777216.0f : (float)ldexp((double)(1024u + m), (int)e - 25);
    return (h & 0x8000u) ? -v : v;
}

static void sfx_flash_diag(ID3D11Texture2D *st, ID3D11Texture2D *cur)
{
    static ID3D11Texture2D *stg;
    static unsigned n;
    D3D11_TEXTURE2D_DESC td;
    D3D11_MAPPED_SUBRESOURCE m;
    D3D11_BOX bx = { 0, 0, 0, 2, 1, 1 };
    if ((++n % (unsigned)(g_cfg.shfx_flash_diag > 1 ? g_cfg.shfx_flash_diag : 10)) != 0u) { return; }
    if (!stg) {
        memset(&td, 0, sizeof td);
        td.Width = 4; td.Height = 1; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &stg))) { stg = NULL; return; }
    }
    ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)stg, 0, 0, 0, 0, (ID3D11Resource *)st, 0, &bx);
    bx.right = 1;
    ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)stg, 0, 2, 0, 0, (ID3D11Resource *)cur, 0, &bx);
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)stg, 0, D3D11_MAP_READ, 0, &m))) {
        const unsigned short *h = (const unsigned short *)m.pData;
        float v[12];
        int i;
        for (i = 0; i < 12; i++) { v[i] = sfx_h2f(h[(i / 3) * 4 + (i % 3)]); }
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)stg, 0);
        HLOG_I("SHFXFLASH f=%u cur=%.3f/%.3f/%.3f avg=%.3f/%.3f/%.3f licht=%.3f/%.3f/%.3f", g_present_no,
               v[6], v[7], v[8], v[0], v[1], v[2], v[3], v[4], v[5]);
    }
}

/* DIAG(W465) shfx_gpu_diag=1: GPU-Zeit je Stufe der Nachbearbeitung (Zeitstempel-Abfragen, Auslesen 4 Bilder
 * spaeter ohne Warten). Stufen: 0 Kopie, 1 Leuchten/Spill (Hellpass + Unschaerfe), 2 Blitzlicht, 3 SSAO,
 * 4 Komposition (Licht/Farbe), 5 FXAA. Log SHFXGPU alle 300 ausgewerteten Bilder (Mittel in ms). */
#define SFX_GQ_N 4
#define SFX_GQ_ST 7
static ID3D11Query *sfx_gq_dis[SFX_GQ_N], *sfx_gq_ts[SFX_GQ_N][SFX_GQ_ST];
static int sfx_gq_used[SFX_GQ_N], sfx_gq_i, sfx_gq_on;
static double sfx_gq_sum[SFX_GQ_ST];
static unsigned sfx_gq_n;
static void sfx_gq_mark(int st)
{
    if (sfx_gq_on && sfx_gq_ts[sfx_gq_i][st]) { ID3D11DeviceContext_End(g_ctx, (ID3D11Asynchronous *)sfx_gq_ts[sfx_gq_i][st]); }
}
static void sfx_gq_begin(void)
{
    int j, k;
    sfx_gq_on = 0;
    if (!g_cfg.shfx_gpu_diag) { return; }
    j = (sfx_gq_i + 1) % SFX_GQ_N;
    if (!sfx_gq_dis[j]) {
        D3D11_QUERY_DESC qd;
        memset(&qd, 0, sizeof qd);
        qd.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
        if (FAILED(ID3D11Device_CreateQuery(g_dev, &qd, &sfx_gq_dis[j]))) { sfx_gq_dis[j] = NULL; return; }
        qd.Query = D3D11_QUERY_TIMESTAMP;
        for (k = 0; k < SFX_GQ_ST; k++) {
            if (FAILED(ID3D11Device_CreateQuery(g_dev, &qd, &sfx_gq_ts[j][k]))) { sfx_gq_ts[j][k] = NULL; return; }
        }
    }
    if (sfx_gq_used[j]) { /* aelteste Messung auswerten (4 Bilder alt), sonst verwerfen */
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
        UINT64 t[SFX_GQ_ST];
        int ok = ID3D11DeviceContext_GetData(g_ctx, (ID3D11Asynchronous *)sfx_gq_dis[j], &dj, sizeof dj,
                                             D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && !dj.Disjoint && dj.Frequency;
        for (k = 0; ok && k < SFX_GQ_ST; k++) {
            ok = ID3D11DeviceContext_GetData(g_ctx, (ID3D11Asynchronous *)sfx_gq_ts[j][k], &t[k], sizeof t[k],
                                             D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
        }
        if (ok) {
            for (k = 1; k < SFX_GQ_ST; k++) { sfx_gq_sum[k - 1] += (double)(t[k] - t[k - 1]) * 1000.0 / (double)dj.Frequency; }
            if (++sfx_gq_n % 300u == 0u) {
                HLOG_I("SHFXGPU n=%u ms: kopie=%.3f leuchten=%.3f blitz=%.3f ssao=%.3f komp=%.3f fxaa=%.3f summe=%.3f bb=%ux%u",
                       sfx_gq_n, sfx_gq_sum[0] / 300.0, sfx_gq_sum[1] / 300.0, sfx_gq_sum[2] / 300.0, sfx_gq_sum[3] / 300.0,
                       sfx_gq_sum[4] / 300.0, sfx_gq_sum[5] / 300.0,
                       (sfx_gq_sum[0] + sfx_gq_sum[1] + sfx_gq_sum[2] + sfx_gq_sum[3] + sfx_gq_sum[4] + sfx_gq_sum[5]) / 300.0,
                       sfx_w[0], sfx_h[0]);
                memset(sfx_gq_sum, 0, sizeof sfx_gq_sum);
            }
        }
        sfx_gq_used[j] = 0;
    }
    sfx_gq_i = j;
    sfx_gq_on = 1;
    ID3D11DeviceContext_Begin(g_ctx, (ID3D11Asynchronous *)sfx_gq_dis[j]);
    sfx_gq_mark(0);
}
static void sfx_gq_end(void)
{
    if (!sfx_gq_on) { return; }
    sfx_gq_mark(SFX_GQ_ST - 1);
    ID3D11DeviceContext_End(g_ctx, (ID3D11Asynchronous *)sfx_gq_dis[sfx_gq_i]);
    sfx_gq_used[sfx_gq_i] = 1;
    sfx_gq_on = 0;
}

/* Nachbearbeitung auf rtv (Ressource res, Backbuffer-Groesse). Aufruf unter ctx_lock. */
static void sfx_apply(ID3D11RenderTargetView *rtv, ID3D11Resource *res, int quiet)
{
    D3D11_TEXTURE2D_DESC dd;
    float p[32];
    float glow = (float)sfx_pct(g_cfg.cockpit_glow, 0, 100) / 100.0f;
    float spill = (float)sfx_pct(g_cfg.cockpit_spill, 0, 100) / 100.0f;
    float light = (float)sfx_pct(g_cfg.cockpit_light, 30, 100) / 100.0f;
    int grade = shfx_grade_on(), aa = (g_cfg.aa_mode & 5) != 0, ssao = g_cfg.ssao > 0;
    int smaa = (g_cfg.aa_mode & 4) != 0; /* W592 EDGE-AA: SMAA Endbild (vor FXAA, wenn beides gesetzt) */
    int flash = sfx_flash_on() && sfx_scene == 1; /* W465: nur Cockpit-Mission */
    int bloom = glow > 0.0f || spill > 0.0f || flash;
    int comp = shfx_cockpit_on() || grade || ssao || flash;
    ID3D11ShaderResourceView *ao_srv = NULL;
    /* gesicherter Zustand */
    ID3D11RenderTargetView *s_rtv = NULL;
    ID3D11DepthStencilView *s_dsv = NULL;
    ID3D11BlendState *s_bs = NULL;
    FLOAT s_bf[4];
    UINT s_mask = 0, s_sref = 0, s_nvp = 1;
    ID3D11DepthStencilState *s_ds = NULL;
    ID3D11RasterizerState *s_rs = NULL;
    D3D11_VIEWPORT s_vp;
    ID3D11InputLayout *s_lay = NULL;
    D3D11_PRIMITIVE_TOPOLOGY s_topo;
    ID3D11VertexShader *s_vs = NULL;
    ID3D11PixelShader *s_ps = NULL;
    ID3D11ShaderResourceView *s_srv[5] = { NULL, NULL, NULL, NULL, NULL };
    ID3D11SamplerState *s_smp = NULL;
    ID3D11Buffer *s_cb = NULL;
    int k;

    if (sfx_scene == 2) { light = 1.0f; } /* W465: LoC Replay/Aussenkamera - kein Cockpit zum Abdunkeln */
    if (g_sba_loc && sfx_scene == 0) { ssao = 0; } /* W581: Menue-Leuchten ohne SSAO (keine Szenentiefe) */
    if (!rtv || !res || !g_ctx || !sfx_init()) { return; }
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &dd);
    if (!sfx_size(dd.Width, dd.Height, dd.Format)) { return; }
    if (aa && comp && !sfx_need(5, dd.Format)) { aa = 0; }
    if (aa && smaa && (!sfx_need(11, DXGI_FORMAT_R8G8_UNORM) || !sfx_need(12, DXGI_FORMAT_R8G8B8A8_UNORM))) {
        smaa = 0; aa = (g_cfg.aa_mode & 1) != 0; /* W592: ohne Zwischenbilder FXAA bzw. aus */
    }
    if (ssao) {
        /* BB-Tiefe als SRV (typlos, d3d11_render.c) in gleicher Groesse? */
        D3D11_TEXTURE2D_DESC zd;
        ID3D11Resource *zr = NULL;
        if (g_bb_dsrv) {
            ID3D11ShaderResourceView_GetResource(g_bb_dsrv, &zr);
            if (zr) {
                ID3D11Texture2D_GetDesc((ID3D11Texture2D *)zr, &zd);
                ID3D11Resource_Release(zr);
                if (zd.Width == dd.Width && zd.Height == dd.Height && sfx_need(6, DXGI_FORMAT_R8_UNORM) &&
                    sfx_need(7, DXGI_FORMAT_R8_UNORM)) {
                    ao_srv = sfx_srv[7];
                }
            }
        }
    }

    ID3D11DeviceContext_OMGetRenderTargets(g_ctx, 1, &s_rtv, &s_dsv);
    ID3D11DeviceContext_OMGetBlendState(g_ctx, &s_bs, s_bf, &s_mask);
    ID3D11DeviceContext_OMGetDepthStencilState(g_ctx, &s_ds, &s_sref);
    ID3D11DeviceContext_RSGetState(g_ctx, &s_rs);
    ID3D11DeviceContext_RSGetViewports(g_ctx, &s_nvp, &s_vp);
    ID3D11DeviceContext_IAGetInputLayout(g_ctx, &s_lay);
    ID3D11DeviceContext_IAGetPrimitiveTopology(g_ctx, &s_topo);
    ID3D11DeviceContext_VSGetShader(g_ctx, &s_vs, NULL, NULL);
    ID3D11DeviceContext_PSGetShader(g_ctx, &s_ps, NULL, NULL);
    ID3D11DeviceContext_PSGetShaderResources(g_ctx, 0, 5, s_srv);
    ID3D11DeviceContext_PSGetSamplers(g_ctx, 0, 1, &s_smp);
    ID3D11DeviceContext_PSGetConstantBuffers(g_ctx, 0, 1, &s_cb);

    if (flash && !sfx_tex[8] && (!sfx_mk(8, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, 1) ||
                                 !sfx_mk(9, 2, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, 1) ||
                                 !sfx_mk(10, 2, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, 1))) {
        flash = 0; /* Zwischenbilder fehlen: ohne Blitzlicht weiter */
    }
    sfx_gq_begin(); /* DIAG(W465) */
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)sfx_tex[0], res);
    sfx_gq_mark(1);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, sfx_bs, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, sfx_ds, 0);
    ID3D11DeviceContext_RSSetState(g_ctx, sfx_rs);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, sfx_vs, NULL, 0);
    ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 1, &sfx_smp);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 0, 1, &sfx_cb);

    memset(p, 0, sizeof p);
    if (bloom) {
        ID3D11ShaderResourceView *loc_mean = NULL;
        ID3D11ShaderResourceView *bsrv = sfx_bsrc ? sfx_bsrc : sfx_srv[0]; /* W559 */
        unsigned bsw = sfx_bsrc ? sfx_bsw : sfx_w[0], bsh = sfx_bsrc ? sfx_bsh : sfx_h[0];
        if (g_sba_loc) { /* W465 LoC: lokales Mittel (1/16) - grosse helle Flaechen (Himmel) leuchten nicht, nur
                          * kleine Lichtquellen (Lampen, LEDs, Anzeigen, Feuer, Funken) */
            p[0] = 1.0f / (float)bsw; p[1] = 1.0f / (float)bsh;
            sfx_pass(SP_DOWN, sfx_rtv[2], sfx_w[2], sfx_h[2], bsrv, NULL, NULL, NULL, p);
            p[0] = 1.0f / (float)sfx_w[2]; p[1] = 1.0f / (float)sfx_h[2];
            sfx_pass(SP_DOWN, sfx_rtv[4], sfx_w[4], sfx_h[4], sfx_srv[2], NULL, NULL, NULL, p);
            loc_mean = sfx_srv[4];
            p[7] = (float)sfx_pct(g_cfg.shfx_loc_lc, 0, 300) / 100.0f; /* Schwelle = lokales Mittel x Faktor */
        }
        /* Hellpass Kopie -> 1/4 (Abgriffe in der Mitte der 2x2-Bloecke) */
        p[0] = 1.0f / (float)bsw; p[1] = 1.0f / (float)bsh;
        p[2] = 0.55f; p[3] = 0.35f; /* Schwelle max(R,G,B) 0,55 .. 0,9 */
        if (g_sba_loc) { p[2] = (float)sfx_pct(g_cfg.shfx_loc_th, 0, 100) / 100.0f; p[3] = 0.25f; }
        sfx_pass(SP_BRIGHT, sfx_rtv[1], sfx_w[1], sfx_h[1], bsrv, loc_mean, NULL, NULL, p);
        p[7] = 0.0f;
        /* Glow: Gauss H/V auf 1/4 */
        p[4] = 1.0f / (float)sfx_w[1]; p[5] = 0.0f; p[6] = 1.0f;
        sfx_pass(SP_BLUR, sfx_rtv[2], sfx_w[2], sfx_h[2], sfx_srv[1], NULL, NULL, NULL, p);
        p[4] = 0.0f; p[5] = 1.0f / (float)sfx_h[1];
        sfx_pass(SP_BLUR, sfx_rtv[1], sfx_w[1], sfx_h[1], sfx_srv[2], NULL, NULL, NULL, p);
        /* Spill: 1/4 -> 1/16, zweimal Gauss H/V (breit) */
        p[0] = 1.0f / (float)sfx_w[1]; p[1] = 1.0f / (float)sfx_h[1];
        sfx_pass(SP_DOWN, sfx_rtv[3], sfx_w[3], sfx_h[3], sfx_srv[1], NULL, NULL, NULL, p);
        for (k = 0; k < 2; k++) {
            p[4] = 1.0f / (float)sfx_w[3]; p[5] = 0.0f; p[6] = 1.5f;
            sfx_pass(SP_BLUR, sfx_rtv[4], sfx_w[4], sfx_h[4], sfx_srv[3], NULL, NULL, NULL, p);
            p[4] = 0.0f; p[5] = 1.0f / (float)sfx_h[3];
            sfx_pass(SP_BLUR, sfx_rtv[3], sfx_w[3], sfx_h[3], sfx_srv[4], NULL, NULL, NULL, p);
        }
    }
    sfx_gq_mark(2);
    if (flash && sfx_noupd) { sfx_t4 = sfx_srv[sfx_fl_cur]; } /* TEST(W465) Variante: Zustand nur lesen */
    else if (flash) { /* W465: Mittelwert des Hellpass (1/16) -> 1x1, Zustand fortschreiben (Wechselpuffer 9/10) */
        LARGE_INTEGER qn, qf;
        float dt, q[32];
        int nx = sfx_fl_cur == 9 ? 10 : 9;
        QueryPerformanceCounter(&qn); QueryPerformanceFrequency(&qf);
        dt = sfx_fl_t ? (float)((double)(qn.QuadPart - sfx_fl_t) / (double)qf.QuadPart) : 0.0f;
        if (dt > 0.25f || dt <= 0.0f) { dt = dt > 0.25f ? 0.25f : 0.0f; }
        sfx_fl_t = qn.QuadPart;
        memset(q, 0, sizeof q);
        q[0] = 1.0f - expf(-dt / 0.6f);  /* gleitender Mittelwert ~0,6 s */
        q[1] = expf(-dt / 0.2f);         /* Abklingen ~0,2 s */
        if (sfx_fl_reset) { sfx_fl_hold = 0.0f; }
        sfx_fl_hold += dt;               /* Szenenbeginn (Einblenden) ~2 s ohne Blitzlicht */
        q[2] = sfx_fl_hold < 2.0f ? 0.0f : (float)sfx_pct(g_cfg.shfx_flash_gain, 0, 1000); /* Verstaerkung Anstieg -> Lichtfarbe */
        q[3] = sfx_fl_reset ? 1.0f : 0.0f;
        sfx_pass(SP_MEAN, sfx_rtv[8], 1, 1, sfx_srv[3], NULL, NULL, NULL, q);
        sfx_pass(SP_FLASH, sfx_rtv[nx], 2, 1, sfx_srv[8], sfx_srv[sfx_fl_cur], NULL, NULL, q);
        sfx_fl_cur = nx;
        sfx_fl_reset = 0;
        sfx_t4 = sfx_srv[nx];
        if (g_cfg.shfx_flash_diag) { sfx_flash_diag(sfx_tex[nx], sfx_tex[8]); }
    }
    sfx_gq_mark(3);
    if (ao_srv) { /* W131 SSAO: roh (6) -> geglaettet (7), Radius 2 % der Bildhoehe */
        float q[32];
        memset(q, 0, sizeof q);
        q[2] = (float)sfx_w[0]; q[3] = (float)sfx_h[0];
        q[12] = (float)sfx_h[0] * 0.02f;
        q[13] = g_cfg.ssao_view == 2 ? 2.0f : 0.0f; /* DIAG: Tiefenansicht -log10(1-z)/7 */
        if (q[12] < 4.0f) { q[12] = 4.0f; }
        sfx_pass(SP_AO, sfx_rtv[6], sfx_w[0], sfx_h[0], g_bb_dsrv, NULL, NULL, NULL, q);
        sfx_pass(SP_AOBLUR, sfx_rtv[7], sfx_w[0], sfx_h[0], sfx_srv[6], g_bb_dsrv, NULL, NULL, q);
    }
    sfx_gq_mark(4);
    p[8] = glow * 1.6f;   /* Glow-Faktor bei 100 % */
    p[9] = spill * 2.5f;  /* Spill-Faktor bei 100 % (breit verteilt -> schwach) */
    p[10] = light;
    if (flash) { /* W465: Staerke, Zentrum (Fenster: Mitte, obere 40 % des Bilds), Radius */
        p[28] = (float)sfx_pct(g_cfg.fx_light_cockpit, 0, 200) / 100.0f;
        p[29] = 0.5f * (float)dd.Width; p[30] = 0.36f * (float)dd.Height; p[31] = 0.75f * (float)dd.Height;
    }
    if (comp) {
        ID3D11RenderTargetView *ct = aa ? sfx_rtv[5] : rtv;
        if (!grade && !ao_srv && !g_cfg.ssao_view && !flash) {
            sfx_pass(SP_COMP, ct, dd.Width, dd.Height, sfx_srv[0], bloom ? sfx_srv[1] : NULL,
                     bloom ? sfx_srv[3] : NULL, NULL, p);
        } else {
            if (ao_srv) { p[15] = (float)sfx_pct(g_cfg.ssao, 0, 100) / 100.0f; }
            if (grade) { sfx_grade_params(p); }
            p[24] = (ao_srv && g_cfg.ssao_view) ? 1.0f : 0.0f;
            sfx_pass(SP_COMPX, ct, dd.Width, dd.Height, sfx_srv[0], bloom ? sfx_srv[1] : NULL,
                     bloom ? sfx_srv[3] : NULL, ao_srv, p);
        }
    }
    sfx_gq_mark(5);
    if (aa && smaa) { /* W592 SMAA Endbild: Kanten -> Gewichte -> Mischung (Quelle 5 bzw. Kopie 0) */
        float q[32];
        ID3D11ShaderResourceView *src = comp ? sfx_srv[5] : sfx_srv[0];
        memset(q, 0, sizeof q);
        q[0] = 0.1f; q[2] = (float)sfx_w[0]; q[3] = (float)sfx_h[0];
        sfx_pass(SP_SMAA_E, sfx_rtv[11], dd.Width, dd.Height, src, NULL, NULL, NULL, q);
        sfx_pass(SP_SMAA_W, sfx_rtv[12], dd.Width, dd.Height, sfx_srv[11], NULL, NULL, NULL, q);
        sfx_pass(SP_SMAA_N, rtv, dd.Width, dd.Height, src, sfx_srv[12], NULL, NULL, q);
    } else if (aa) { /* W131 FXAA Endbild: nach Licht/Farbe (Quelle 5 bzw. Kopie 0) */
        float q[32];
        memset(q, 0, sizeof q);
        q[0] = 1.0f / (float)sfx_w[0]; q[1] = 1.0f / (float)sfx_h[0];
        sfx_pass(SP_FXAA, rtv, dd.Width, dd.Height, comp ? sfx_srv[5] : sfx_srv[0], NULL, NULL, NULL, q);
    }

    sfx_gq_end(); /* DIAG(W465) */
    sfx_t4 = NULL;
    {
        ID3D11ShaderResourceView *nul[5] = { NULL, NULL, NULL, NULL, NULL };
        ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 5, nul);
    }
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &s_rtv, s_dsv);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, s_bs, s_bf, s_mask);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, s_ds, s_sref);
    ID3D11DeviceContext_RSSetState(g_ctx, s_rs);
    if (s_nvp) { ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &s_vp); }
    ID3D11DeviceContext_IASetInputLayout(g_ctx, s_lay);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, s_topo);
    ID3D11DeviceContext_VSSetShader(g_ctx, s_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, s_ps, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 5, s_srv);
    ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 1, &s_smp);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 0, 1, &s_cb);
    if (s_rtv) { ID3D11RenderTargetView_Release(s_rtv); }
    if (s_dsv) { ID3D11DepthStencilView_Release(s_dsv); }
    if (s_bs) { ID3D11BlendState_Release(s_bs); }
    if (s_ds) { ID3D11DepthStencilState_Release(s_ds); }
    if (s_rs) { ID3D11RasterizerState_Release(s_rs); }
    if (s_lay) { ID3D11InputLayout_Release(s_lay); }
    if (s_vs) { ID3D11VertexShader_Release(s_vs); }
    if (s_ps) { ID3D11PixelShader_Release(s_ps); }
    for (k = 0; k < 5; k++) { if (s_srv[k]) { ID3D11ShaderResourceView_Release(s_srv[k]); } }
    if (s_smp) { ID3D11SamplerState_Release(s_smp); }
    if (s_cb) { ID3D11Buffer_Release(s_cb); }
    if (quiet) { return; }
    if (++sfx_napply == 1u || (sfx_napply % 3000u) == 0u) {
        HLOG_I("SHFX cockpit #%u f=%u glow=%d spill=%d light=%d bb=%ux%u", sfx_napply, g_present_no,
               g_cfg.cockpit_glow, g_cfg.cockpit_spill, g_cfg.cockpit_light, dd.Width, dd.Height);
        HLOG_I("SHFX post #%u f=%u aa=%d ssao=%d(tiefe=%d) farbe=%d (sat=%d temp=%d lift=%d gamma=%d gain=%d)",
               sfx_napply, g_present_no, g_cfg.aa_mode, g_cfg.ssao, ao_srv != NULL, grade, g_cfg.color_sat,
               g_cfg.color_temp, g_cfg.color_lift, g_cfg.color_gamma, g_cfg.color_gain);
    }
}

/* W581 LOC-MENU-BLOOM (Nutzer 28.11.): Menue-Leuchten in LoC. Die Cockpit-Nachbearbeitung (Leuchten, Abstrahlung,
 * Licht, Farbe, FXAA) laeuft mit loc_menu_glow (Standard 1) auch ausserhalb der Cockpit-Mission (Titel, Menues, Lobby,
 * Karte, Debriefing) - so, wie die Menues bis W581 nur nach einem Missionsende ohne Abblende aussahen (Szene blieb 1).
 * Wirkt nur, wenn das Preset Cockpit-Leuchten setzt (Enhanced/Enhanced Vivid, eigene Werte); Original setzt keins ->
 * unveraendert. Blitzlicht (W465/W509) und SSAO bleiben der Cockpit-Mission vorbehalten. */
static int sfx_menu_glow(void)
{
    static int logged;
    int on = g_sba_loc && g_cfg.loc_menu_glow && shfx_cockpit_on();
    if (on && !logged) {
        logged = 1;
        HLOG_I("SHFX: LoC-Menue-Leuchten an (W581, glow=%d spill=%d light=%d f=%u)", g_cfg.cockpit_glow,
               g_cfg.cockpit_spill, g_cfg.cockpit_light, g_present_no);
    }
    return on;
}

static int sfx_mission(void)
{
    unsigned s = 0, m = 0;
    if (g_sba_loc) { /* W465 LOC-ENHANCED: LoC-eigene Szenenerkennung statt SB-Adressen (Null-Seite) */
        sfx_scene = loc_render_post_scene();
        if (sfx_scene != sfx_scene_last) { sfx_fl_reset = 1; sfx_scene_last = sfx_scene; }
        return sfx_scene != 0 || sfx_menu_glow(); /* W581: Menue-Leuchten (Szene 0) */
    }
    sfx_scene = 1;
    __try {
        s = *(volatile unsigned *)(uintptr_t)M3D_SCENE_ADDR;
        m = *(volatile unsigned *)(uintptr_t)M3D_MLOOP_ADDR;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return s == 0x2Cu && m == 1u;
}

/* TEST(W465) shfx_var="name:key=v,key=v|name2:...": zu jedem LoC-Testbild (loc_shot_tick_every, Bild ohne
 * Zwischenbilder) zusaetzlich je Variante dasselbe Bild mit anderen Nachbearbeitungs-Werten als
 * loct_<Tick>_<name>.jpg (gleicher Augenblick, Vergleich/Abstimmung der Effekte). Das gezeigte Bild bleibt
 * unveraendert (vorher/nachher gesichert); Blitzlicht-Zustand wird gelesen, nicht fortgeschrieben. */
static ID3D11Texture2D *sfx_vpre, *sfx_vfin;
static int sfx_vok;
static int sfx_vtex(ID3D11Texture2D **t, ID3D11Resource *res)
{
    D3D11_TEXTURE2D_DESC td, cd;
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &td);
    if (*t) {
        ID3D11Texture2D_GetDesc(*t, &cd);
        if (cd.Width == td.Width && cd.Height == td.Height && cd.Format == td.Format) { return 1; }
        ID3D11Texture2D_Release(*t);
        *t = NULL;
    }
    td.MipLevels = 1; td.ArraySize = 1; td.SampleDesc.Count = 1; td.SampleDesc.Quality = 0;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE; td.CPUAccessFlags = 0; td.MiscFlags = 0;
    return SUCCEEDED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, t));
}
void sb_shfx_var_pre(ID3D11Resource *res)
{
    sfx_vok = 0;
    if (!g_cfg.shfx_var[0] || !g_sba_loc || !res) { return; }
    if (!sfx_vtex(&sfx_vpre, res)) { return; }
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)sfx_vpre, res);
    sfx_vok = 1;
}
void sb_shfx_var_shots(ID3D11RenderTargetView *rtv, ID3D11Resource *res, const char *base)
{
    static hcfg_t save;
    char list[sizeof g_cfg.shfx_var], *v, *ctx = NULL;
    if (!sfx_vok || !rtv || !res || !sfx_vtex(&sfx_vfin, res)) { return; }
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)sfx_vfin, res);
    strcpy_s(list, sizeof list, g_cfg.shfx_var);
    save = g_cfg;
    for (v = strtok_s(list, "|", &ctx); v; v = strtok_s(NULL, "|", &ctx)) {
        char nm[96], set[512], *c = strchr(v, ':'), *q;
        if (!c) { continue; }
        *c = '\0';
        strcpy_s(set, sizeof set, c + 1);
        for (q = set; *q; q++) { if (*q == ',') { *q = ';'; } }
        g_cfg = save;
        g_cfg.shfx_var[0] = '\0';
        hcfg_apply_set(set, "shfx_var");
        ID3D11DeviceContext_CopyResource(g_ctx, res, (ID3D11Resource *)sfx_vpre);
        if (shfx_post_on() && sfx_mission()) { sfx_noupd = 1; sfx_apply(rtv, res, 1); sfx_noupd = 0; }
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "%s_%s", base, v);
        sb_render_shot_name(nm, NULL);
    }
    g_cfg = save;
    ID3D11DeviceContext_CopyResource(g_ctx, res, (ID3D11Resource *)sfx_vfin);
}

/* Aufrufstelle Present/Blit (unter ctx_lock): rtv/res = gezeigtes Bild */
void sb_shfx_post(ID3D11RenderTargetView *rtv, ID3D11Resource *res)
{
    /* Im Present gilt g_present_no = dieses Bild (rq_ab_base prueft das naechste) */
    unsigned sf = (unsigned)g_cfg.screenshot_frame, ev = (unsigned)g_cfg.screenshot_every;
    int abase = g_cfg.shfx_ab && sf && ev && g_present_no >= sf && ((g_present_no - sf) % ev) == 0u;
    if (!shfx_post_on() || g_shfx_bypass || abase || !sfx_mission()) { return; }
    if (g_post_capture) { sfx_noupd = 1; sfx_apply(rtv, res, 1); sfx_noupd = 0; return; } /* W559: Aufnahme-Kopie */
    sfx_apply(rtv, res, 0);
}

/* W559 SHOT-POSTFX: Nachbearbeitung auf ein hochaufgeloestes Foto (rtv/res, Groesse beliebig), wie im gezeigten
 * Bild. Leuchten (1/4) und Abstrahlung (1/16) entstehen in der Groesse, die dieser Bildausschnitt auf dem
 * Bildschirm hat (bw x bh), damit Hof und Abstrahlung relativ gleich breit bleiben; Licht, Farbe, Blitzlicht und
 * FXAA rechnen in voller Groesse. Eigener Satz Zwischenbilder (der Satz des gezeigten Bilds bleibt unberuehrt),
 * Blitzlicht-Zustand nur gelesen. Unter ctx_lock. 1 = angewendet, 0 = nichts aktiv bzw. nicht anlegbar. */
int sb_shfx_post_photo(ID3D11RenderTargetView *rtv, ID3D11Resource *res, unsigned bw, unsigned bh)
{
    ID3D11Texture2D *st[SFX_NTEX];
    ID3D11ShaderResourceView *ss[SFX_NTEX];
    ID3D11RenderTargetView *sr[SFX_NTEX];
    unsigned sw[SFX_NTEX], sh[SFX_NTEX];
    DXGI_FORMAT sfmt = sfx_fmt;
    int sreset = sfx_fl_reset, k, ok = 0;
    D3D11_TEXTURE2D_DESC dd;
    if (!rtv || !res || !g_dev || !shfx_post_on() || g_shfx_bypass || !sfx_mission() || !sfx_init()) { return 0; }
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &dd);
    if (bw < 16u) { bw = 16u; }
    if (bh < 16u) { bh = 16u; }
    for (k = 0; k < SFX_NTEX; k++) {
        st[k] = sfx_tex[k]; ss[k] = sfx_srv[k]; sr[k] = sfx_rtv[k]; sw[k] = sfx_w[k]; sh[k] = sfx_h[k];
        if (k < 8) { sfx_tex[k] = NULL; sfx_srv[k] = NULL; sfx_rtv[k] = NULL; sfx_w[k] = sfx_h[k] = 0; } /* 8..10: Blitz-Zustand */
    }
    sfx_fmt = dd.Format;
    if (sfx_mk(0, dd.Width, dd.Height, dd.Format, 0) &&
        sfx_mk(1, (bw + 3) / 4, (bh + 3) / 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 1) &&
        sfx_mk(2, (bw + 3) / 4, (bh + 3) / 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 1) &&
        sfx_mk(3, (bw + 15) / 16, (bh + 15) / 16, DXGI_FORMAT_R16G16B16A16_FLOAT, 1) &&
        sfx_mk(4, (bw + 15) / 16, (bh + 15) / 16, DXGI_FORMAT_R16G16B16A16_FLOAT, 1)) {
        /* Hellpass aus einer verkleinerten Mip-Stufe (>= Bildschirmgroesse, Box-Mittel), nicht aus dem vollen Bild:
         * sonst trifft der Hellpass (Abgriffe fuer 4:1) bei 8:1 und mehr nur die Mitte der Bloecke (Leuchten zu stark) */
        ID3D11Texture2D *mt = NULL;
        ID3D11ShaderResourceView *mall = NULL, *mlev = NULL;
        unsigned lev = 0, mw = dd.Width, mh = dd.Height;
        while (lev < 12u && mw / 2u >= bw && mh / 2u >= bh) { mw /= 2u; mh /= 2u; lev++; }
        if (lev > 0u) {
            D3D11_TEXTURE2D_DESC md = dd;
            D3D11_SHADER_RESOURCE_VIEW_DESC sd;
            md.MipLevels = lev + 1u;
            md.ArraySize = 1;
            md.SampleDesc.Count = 1;
            md.SampleDesc.Quality = 0;
            md.Usage = D3D11_USAGE_DEFAULT;
            md.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            md.CPUAccessFlags = 0;
            md.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
            memset(&sd, 0, sizeof sd);
            sd.Format = dd.Format;
            sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            sd.Texture2D.MostDetailedMip = lev;
            sd.Texture2D.MipLevels = 1;
            if (SUCCEEDED(ID3D11Device_CreateTexture2D(g_dev, &md, NULL, &mt)) &&
                SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)mt, NULL, &mall)) &&
                SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)mt, &sd, &mlev))) {
                ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)mt, 0, 0, 0, 0, res, 0, NULL);
                ID3D11DeviceContext_GenerateMips(g_ctx, mall);
                sfx_bsrc = mlev;
                sfx_bsw = mw;
                sfx_bsh = mh;
            } else {
                HLOG_W("SHFX: Foto-Mip-Stufe %u (%ux%u) nicht anlegbar - Hellpass aus dem vollen Bild", lev, mw, mh);
            }
        }
        sfx_noupd = 1;
        sfx_apply(rtv, res, 1);
        sfx_noupd = 0;
        sfx_bsrc = NULL;
        if (mlev) { ID3D11ShaderResourceView_Release(mlev); }
        if (mall) { ID3D11ShaderResourceView_Release(mall); }
        if (mt) { ID3D11Texture2D_Release(mt); }
        ok = 1;
    } else {
        HLOG_W("SHFX: Foto-Zwischenbilder %ux%u (Bezug %ux%u) nicht anlegbar - Foto ohne Nachbearbeitung", dd.Width,
               dd.Height, bw, bh);
    }
    for (k = 0; k < SFX_NTEX; k++) { /* nur die eigenen Zwischenbilder freigeben, dann den Satz des gezeigten Bilds zurueck */
        if (sfx_rtv[k] && sfx_rtv[k] != sr[k]) { ID3D11RenderTargetView_Release(sfx_rtv[k]); }
        if (sfx_srv[k] && sfx_srv[k] != ss[k]) { ID3D11ShaderResourceView_Release(sfx_srv[k]); }
        if (sfx_tex[k] && sfx_tex[k] != st[k]) { ID3D11Texture2D_Release(sfx_tex[k]); }
        sfx_tex[k] = st[k]; sfx_srv[k] = ss[k]; sfx_rtv[k] = sr[k]; sfx_w[k] = sw[k]; sfx_h[k] = sh[k];
    }
    sfx_fmt = sfmt;
    sfx_fl_reset = sreset;
    return ok;
}

/* DIAG(W121) shfx_ab: zum Screenshot <base> (Original-Werte) dasselbe Bild
 * mit Cockpit-Nachbearbeitung als <base>_fx (Kopie; Spiel-Bild unberuehrt). */
void sb_shfx_ab_shot(const char *base)
{
    ID3D11Resource *bb = NULL;
    ID3D11Texture2D *tmp = NULL;
    ID3D11RenderTargetView *trtv = NULL;
    D3D11_TEXTURE2D_DESC dd;
    if (!g_cfg.shfx_ab || !shfx_post_on() || !g_rtv || !g_dev || !sfx_mission()) { return; }
    ID3D11RenderTargetView_GetResource(g_rtv, &bb);
    if (!bb) { return; }
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)bb, &dd);
    dd.BindFlags = D3D11_BIND_RENDER_TARGET;
    dd.Usage = D3D11_USAGE_DEFAULT;
    dd.CPUAccessFlags = 0;
    dd.MiscFlags = 0;
    if (SUCCEEDED(ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &tmp)) &&
        SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)tmp, NULL, &trtv))) {
        char nm[64];
        ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)tmp, bb);
        sfx_apply(trtv, (ID3D11Resource *)tmp, 1);
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "%s_fx", base);
        sb_render_shot_name(nm, (ID3D11Resource *)tmp);
    }
    if (trtv) { ID3D11RenderTargetView_Release(trtv); }
    if (tmp) { ID3D11Texture2D_Release(tmp); }
    ID3D11Resource_Release(bb);
}

/* DIAG(W121) shfx_ab=2: je Screenshot-Paar eine Option (Board-Paare aus einem
 * Lauf). Reihenfolge = Titel der A/B-Paare (pairs.json). */
typedef struct {
    const char *name;
    int fog, con, gam, sharp, bloom, glow, spill, light;   /* Teil 1 */
    int expo, tone, bthr, lworld, lckp, focus;              /* Teil 2 */
} sfx_set_t;
/* shfx_ab=2: Serie Teil 1 (M2/M5) */
static const sfx_set_t kSfxSets[] = {
    { "nebel_reduziert",   50, 100, 100,  0, 100,  0,  0, 100, 100, 0, 0, 100, 100, 100 },
    { "nebel_aus",          0, 100, 100,  0, 100,  0,  0, 100, 100, 0, 0, 100, 100, 100 },
    { "kontrast_130",     100, 130, 100,  0, 100,  0,  0, 100, 100, 0, 0, 100, 100, 100 },
    { "gamma_130",        100, 100, 130,  0, 100,  0,  0, 100, 100, 0, 0, 100, 100, 100 },
    { "schaerfe_60",      100, 100, 100, 60, 100,  0,  0, 100, 100, 0, 0, 100, 100, 100 },
    { "bloom_50",         100, 100, 100,  0,  50,  0,  0, 100, 100, 0, 0, 100, 100, 100 },
    { "bloom_150",        100, 100, 100,  0, 150,  0,  0, 100, 100, 0, 0, 100, 100, 100 },
    { "leuchten_60",      100, 100, 100,  0, 100, 60,  0, 100, 100, 0, 0, 100, 100, 100 },
    { "lichtschein_60",   100, 100, 100,  0, 100,  0, 60, 100, 100, 0, 0, 100, 100, 100 },
    { "grundlicht_60",    100, 100, 100,  0, 100,  0,  0,  60, 100, 0, 0, 100, 100, 100 },
    { "kombi_welt",        50, 120, 110, 50, 100,  0,  0, 100, 100, 0, 0, 100, 100, 100 },
    { "kombi_cockpit",    100, 100, 100,  0, 100, 50, 40,  70, 100, 0, 0, 100, 100, 100 },
};
/* shfx_ab=3: Serie Teil 2 (Hangar-Start M1 / Aussenwelt: Belichtung, Tonemapping,
 * Gamma, Licht Welt/Cockpit, Bloom-Schwelle/-Staerke) */
static const sfx_set_t kSfxSets2[] = {
    { "belichtung_70",    100, 100, 100,  0, 100,  0,  0, 100,  70, 0,  0, 100, 100, 100 },
    { "belichtung_50",    100, 100, 100,  0, 100,  0,  0, 100,  50, 0,  0, 100, 100, 100 },
    { "tonemap_reinhard", 100, 100, 100,  0, 100,  0,  0, 100, 100, 1,  0, 100, 100, 100 },
    { "tonemap_aces",     100, 100, 100,  0, 100,  0,  0, 100, 100, 2,  0, 100, 100, 100 },
    { "gamma_130",        100, 100, 130,  0, 100,  0,  0, 100, 100, 0,  0, 100, 100, 100 },
    { "licht_welt_60",    100, 100, 100,  0, 100,  0,  0, 100, 100, 0,  0,  60, 100, 100 },
    { "licht_welt_40",    100, 100, 100,  0, 100,  0,  0, 100, 100, 0,  0,  40, 100, 100 },
    { "licht_cockpit_70", 100, 100, 100,  0, 100,  0,  0, 100, 100, 0,  0, 100,  70, 100 },
    { "bloom_schwelle_30",100, 100, 100,  0, 100,  0,  0, 100, 100, 0, 30, 100, 100, 100 },
    { "bloom_s30_150",    100, 100, 100,  0, 150,  0,  0, 100, 100, 0, 30, 100, 100, 100 },
    { "randschaerfe_0",   100, 100, 100,  0, 100,  0,  0, 100, 100, 0,  0, 100, 100,   0 },
    { "randschaerfe_50",  100, 100, 100,  0, 100,  0,  0, 100, 100, 0,  0, 100, 100,  50 },
    { "kombi_belichtung", 100, 100, 110,  0, 100,  0,  0, 100,  85, 2,  0,  80, 100, 100 },
    { "kombi_cockpit",    100, 100, 100,  0, 100, 50, 40,  70, 100, 0,  0, 100, 100, 100 },
};

static void sfx_cycle(unsigned n)
{
    static int k = -1, saved, sv[14];
    unsigned sf = (unsigned)g_cfg.screenshot_frame, ev = (unsigned)g_cfg.screenshot_every;
    const sfx_set_t *tab = g_cfg.shfx_ab == 3 ? kSfxSets2 : kSfxSets, *t;
    int nsets = g_cfg.shfx_ab == 3 ? (int)(sizeof kSfxSets2 / sizeof kSfxSets2[0]) : (int)(sizeof kSfxSets / sizeof kSfxSets[0]);
    if (g_cfg.shfx_ab < 2 || g_cfg.shfx_ab > 3 || !sf || !ev || n < sf) { return; } /* W131: 4/5 in sb_shfx_present_end */
    if (!saved) {
        saved = 1;
        sv[0] = g_cfg.world_fog; sv[1] = g_cfg.world_contrast; sv[2] = g_cfg.world_gamma; sv[3] = g_cfg.world_sharpen;
        sv[4] = g_cfg.bloom_strength; sv[5] = g_cfg.cockpit_glow; sv[6] = g_cfg.cockpit_spill; sv[7] = g_cfg.cockpit_light;
        sv[8] = g_cfg.world_exposure; sv[9] = g_cfg.tonemap; sv[10] = g_cfg.bloom_threshold; sv[11] = g_cfg.light_world;
        sv[12] = g_cfg.light_cockpit; sv[13] = g_cfg.world_focus;
    }
    /* nach dem letzten Paar die Ausgangswerte zurueck (z. B. fuer overlay_test danach) */
    if (k == nsets - 1 && (n - sf) / ev >= (unsigned)k && (n - sf) % ev == 2u) {
        g_cfg.world_fog = sv[0]; g_cfg.world_contrast = sv[1]; g_cfg.world_gamma = sv[2]; g_cfg.world_sharpen = sv[3];
        g_cfg.bloom_strength = sv[4]; g_cfg.cockpit_glow = sv[5]; g_cfg.cockpit_spill = sv[6]; g_cfg.cockpit_light = sv[7];
        g_cfg.world_exposure = sv[8]; g_cfg.tonemap = sv[9]; g_cfg.bloom_threshold = sv[10]; g_cfg.light_world = sv[11];
        g_cfg.light_cockpit = sv[12]; g_cfg.world_focus = sv[13];
        HLOG_I("SHFX ab: Zyklus fertig (%d Paare), Ausgangswerte zurueck f=%u", k + 1, n);
        k = nsets;
        return;
    }
    if (k >= nsets - 1 || (n - sf) % ev != 0u) { return; }
    k++;
    t = &tab[k];
    g_cfg.world_fog = t->fog; g_cfg.world_contrast = t->con; g_cfg.world_gamma = t->gam;
    g_cfg.world_sharpen = t->sharp; g_cfg.bloom_strength = t->bloom; g_cfg.cockpit_glow = t->glow;
    g_cfg.cockpit_spill = t->spill; g_cfg.cockpit_light = t->light;
    g_cfg.world_exposure = t->expo; g_cfg.tonemap = t->tone; g_cfg.bloom_threshold = t->bthr;
    g_cfg.light_world = t->lworld; g_cfg.light_cockpit = t->lckp; g_cfg.world_focus = t->focus;
    HLOG_I("SHFX ab #%d f=%u A=shot_%06u (Original) B=shot_%06u (%s)", k, n, n, n + 1u, t->name);
}

/* ------------------------------------------------------------------ */
/* W131 SHADER-OPT2 / W173 LAUNCHER-P4: einheitliches Grafik-Preset      */
/* ------------------------------------------------------------------ */
/* Ein Preset setzt die Einzelwerte; danach bleiben sie einzeln aenderbar.
 * Werte: sb_gfxpreset.h (einzige Quelle, gleiche Tabelle im Launcher).
 * Begruendung der Shader-Werte BERICHT_M2 W131, neu abgestimmt W136 nach
 * Nutzer-Feedback 6.11. (Nebel immer Original, Schaerfe 60, gleiche mittlere
 * Helligkeit wie das Original +-5 % in M1-Hangar/M2/M5):
 *  Original = Client-Standard (W173: shading=1 explizit, Effekte aus, keine
 *             HD-Texturen; vorher blieb shading stehen),
 *  dezent   = technische Glaettung: Schattenpuffer (Original-Detail der
 *             Xbox, W127), FXAA Endbild + Welt, Schaerfe 60, SSAO 25, Saettigung
 *             105, Gain 103 (gleicht Schatten/SSAO-Abdunklung aus) + Effekte dezent,
 *  stark    = deutlich: dazu weiche Schatten, Randunschaerfe 50, Kontrast 110,
 *             Reinhard + Bloom-Schwelle 20 (Lichter komprimiert, kein Ausbrennen),
 *             kraeftigere SSAO/Farbe (Saettigung 115, waermer, Gain 110), Nebel
 *             Original, kein Cockpit-Leuchten/Lichtschein/Grundlicht (W131: M5-Himmel
 *             ueberstrahlt bzw. M1-Hangar zu dunkel), Lift 0 + Effekte stark.
 * W173 (PO 7.11.): hud_label_avoid gehoert nicht mehr zum Preset (vorher stark=1).
 * Effect-Pack-Ausnahme: Schluessel aktiver Effect Packs (sb_rem_fx_locked)
 * zaehlen bei der Erkennung nicht und bleiben beim Anwenden stehen. */
typedef struct {
    const char *name;
    int shading;                                             /* -1 = unveraendert (DIAG-Ausgangswerte) */
    int fog, con, gam, sharp, bloom, glow, spill, light;     /* W121 Teil 1 */
    int expo, tone, bthr, lworld, lckp, focus;               /* W121 Teil 2 */
    int aa, ssao, sat, temp, lift, cgam, gain, shadow, soft; /* W131 */
    int sun;                                                 /* W471 */
} sfx_preset_t;
static const char *const kSfxName[SB_GP_NPRE] = { "original", "enhanced", "remastered" }; /* W626 */

/* W615 PRESET-MODERN: cfg-Feld je Zusatzzeile (Reihenfolge = kSbGpExt) */
typedef char sb_gp_next_chk[(SB_GP_NEXT == 16 && SB_GP_EXT_AASS == 0 && SB_GP_EXT_VIEW == 11 && SB_GP_EXT_MONQ == 15) ? 1 : -1];
static int *const kGpExtField[SB_GP_NEXT] = {
    &g_cfg.aa_ss, &g_cfg.tex_aniso, &g_cfg.world_ao, &g_cfg.fx_glow, &g_cfg.fx_plight, &g_cfg.shadow_hq,
    &g_cfg.world_rays, &g_cfg.world_hfog, &g_cfg.fx_haze, &g_cfg.world_detail, &g_cfg.monitor_glass,
    &g_cfg.view_dist, &g_cfg.view_fog, &g_cfg.sun_azim, &g_cfg.sun_elev, &g_cfg.monitor_quality,
};

/* cfg-Feld je Preset-Schluessel (Reihenfolge = kSbGfxPreset). */
typedef char sb_gp_nkey_chk[(SB_GP_NKEY == 34 && SB_GP_FX0 == 25 && SB_GP_NOPT == SB_GP_FX0 + SB_GP_NFX &&
                              SB_GP_MFX == SB_GP_NOPT && SB_GP_EDGE == 31 && SB_GP_EDGE + SB_GP_NEDGE == SB_GP_NKEY) ? 1 : -1];
static int *const kGpField[SB_GP_NKEY] = {
    &g_cfg.shading, &g_cfg.world_fog, &g_cfg.world_contrast, &g_cfg.world_gamma, &g_cfg.world_sharpen,
    &g_cfg.bloom_strength, &g_cfg.cockpit_glow, &g_cfg.cockpit_spill, &g_cfg.cockpit_light,
    &g_cfg.world_exposure, &g_cfg.tonemap, &g_cfg.bloom_threshold, &g_cfg.light_world, &g_cfg.light_cockpit,
    &g_cfg.world_focus, &g_cfg.aa_mode, &g_cfg.ssao, &g_cfg.color_sat, &g_cfg.color_temp, &g_cfg.color_lift,
    &g_cfg.color_gamma, &g_cfg.color_gain, &g_cfg.shade_shadow, &g_cfg.shadow_soft,
    &g_cfg.shadow_sun, /* W471 */
    &g_cfg.fx_soft, &g_cfg.fx_embers, &g_cfg.fx_light, &g_cfg.fx_light_cockpit, &g_cfg.fx_interp,
    &g_cfg.monitor_fx, /* W252 */
    &g_cfg.edge_mode, &g_cfg.edge_fade_width, &g_cfg.edge_fade_strength, /* W266 */
};

/* W471: Preset-Wert fuer das laufende Spiel (LoC-Original = Spalte 0 mit den Schatten des Spiels) */
static int gp_loc(void) { return g_sba_loc || g_cfg.loc_boot; }
static int gp_want(int k, int c) { return sb_gp_val(k, c, gp_loc()); }
/* Preset-Zeile k nicht anfassen/zaehlen: Effect-Pack-Schluessel (W173) bzw. W629 die Raender bei LoC 16:9 (seit W629
 * im ESC bedienbar, Presets lassen sie wie im Launcher stehen) */
static int gp_skip(int k)
{
    return sb_rem_fx_locked(kSbGfxPreset[k].key) ||
           sb_ovl_loc_keep169(kSbGfxPreset[k].key, gp_loc(), g_cfg.loc_widescreen != 0);
}

static void gp_range(int part, int *k0, int *k1)
{
    *k0 = part == SB_GFX_FX ? SB_GP_FX0 : 0;
    *k1 = part == SB_GFX_SHADER ? SB_GP_FX0 : part == SB_GFX_FX ? SB_GP_NOPT : SB_GP_NKEY;
}

/* Aktueller Wert (fx_interp 0/1) */
static int gp_cur(int k)
{
    if (k == SB_GP_FX0 + 4) { return *kGpField[k] != 0; }
    return *kGpField[k];
}

/* Abweichungen der Zeilen [k0, k1) vom Preset-Code c (gesperrte Schluessel zaehlen nicht) */
static int gp_rows_diff(int c, int k0, int k1)
{
    int k, n = 0;
    for (k = k0; k < k1; k++) {
        int want = gp_want(k, c);
        if (gp_skip(k)) { continue; }
        if (k == SB_GP_FX0 + 4) { want = want != 0; }
        n += gp_cur(k) != want;
    }
    return n;
}

/* Entsprechen die Werte des Teils dem Preset-Code c? */
int sb_gfx_part_is(int c, int part)
{
    int k0, k1;
    if (!sb_gp_code_ok(c)) { return 0; }
    gp_range(part, &k0, &k1);
    return gp_rows_diff(c, k0, k1) == 0;
}

/* Preset-Code c auf den Teil anwenden (SB_GFX_ALL inkl. monitor_fx und Breitbild-Raender, live je Present gelesen) */
void sb_gfx_part_apply(int c, int part)
{
    int k, k0, k1;
    if (!sb_gp_code_ok(c)) { return; }
    gp_range(part, &k0, &k1);
    for (k = k0; k < k1; k++) {
        if (gp_skip(k)) { continue; }
        *kGpField[k] = gp_want(k, c);
    }
}

/* W615: Abweichungen der Zusatzwerte (kSbGpExt) vom Preset-Code c; freie und gesperrte zaehlen nicht */
static int gp_ext_diff(int c)
{
    int r, n = 0;
    for (r = 0; r < SB_GP_NEXT; r++) {
        int want = sb_gp_ext_val(r, c, gp_loc());
        if (want == SB_GP_FREE || sb_rem_fx_locked(kSbGpExt[r].key)) { continue; }
        n += *kGpExtField[r] != want;
    }
    return n;
}

/* W626 GFX-SIMPLE: Abweichungen aller Preset-Schluessel vom Preset-Code c (gleiche Regel wie launcher_cfg.c
 * lcfg_gfx_diff): Tabellenzeilen, MSAA (W592/W599), Zusatzwerte (W615), LoC Menue-Leuchten (W588). */
int sb_gfx_preset_diff(int c)
{
    int n;
    if (!sb_gp_code_ok(c)) { return 1 << 20; }
    n = gp_rows_diff(c, 0, SB_GP_NKEY) + gp_ext_diff(c);
    n += g_cfg.aa_msaa != sb_gp_msaa(c, gp_loc());
    if (gp_loc() && sb_gp_mglow(c) >= 0 && (g_cfg.loc_menu_glow ? 1 : 0) != sb_gp_mglow(c)) { n++; }
    return n;
}

/* Erkanntes Preset: Code (0, 1, 2, 1|V, 2|V), -1 = Custom (gleiche Semantik wie Launcher lcfg_gfx_match) */
int sb_gfx_preset_match(void)
{
    int i;
    for (i = 0; i < SB_GP_NCODE; i++) {
        if (sb_gfx_preset_diff(kSbGpCode[i]) == 0) { return kSbGpCode[i]; }
    }
    return -1;
}

/* Basis von Custom: Code mit den wenigsten Abweichungen (Gleichstand: erster Code, wie Launcher lcfg_gfx_base) */
int sb_gfx_preset_base(void)
{
    int i, best = 0, bn = 1 << 30;
    for (i = 0; i < SB_GP_NCODE; i++) {
        int n = sb_gfx_preset_diff(kSbGpCode[i]);
        if (n < bn) { bn = n; best = kSbGpCode[i]; }
    }
    return best;
}

/* W626: Preset-Code c vollstaendig setzen (wie Launcher lcfg_gfx_apply): Tabellenzeilen, MSAA, Zusatzwerte,
 * LoC Menue-Leuchten. aa_ss und monitor_quality wirken nach Neustart. Bildrate/Aufloesung/Texturen bleiben. */
void sb_gfx_preset_apply(int c)
{
    int r;
    if (!sb_gp_code_ok(c)) { return; }
    sb_gfx_part_apply(c, SB_GFX_ALL);
    g_cfg.aa_msaa = sb_gp_msaa(c, gp_loc());
    for (r = 0; r < SB_GP_NEXT; r++) {
        int want = sb_gp_ext_val(r, c, gp_loc());
        if (want == SB_GP_FREE || sb_rem_fx_locked(kSbGpExt[r].key)) { continue; }
        *kGpExtField[r] = want;
    }
    if (gp_loc()) { g_cfg.loc_menu_glow = sb_gp_mglow(c) > 0; }
}

/* W626: Vivid-Schalter. Ein = die Vivid-Werte setzen, aus = die Werte der Basis ohne Vivid (nur die Vivid-Zeilen;
 * alle anderen eigenen Werte bleiben). Nicht bei Original. Rueckgabe 1 = geaendert. */
int sb_gfx_vivid_set(int on)
{
    int base = sb_gfx_preset_base(), k;
    if (sb_gp_col(base) == SB_GP_ORIGINAL) { return 0; }
    base = on ? (base | SB_GP_V) : (base & ~SB_GP_V);
    for (k = 0; k < SB_GP_NKEY; k++) {
        if (sb_gp_vivid_val(k) == SB_GP_FREE || sb_rem_fx_locked(kSbGfxPreset[k].key)) { continue; }
        *kGpField[k] = gp_want(k, base);
    }
    return 1;
}

/* W465 LOC-ENHANCED: LoC-Spieler-cfg ohne Marke gfx_loc_rev (vor Enhanced bzw. ohne Launcher-Umstellung) ->
 * Optik-Schluessel (Shader + Effekte, ohne Bildrate/Skalierung/Raender) auf Enhanced, SB look (W459) aus - er ist
 * Teil von Enhanced. Gleiche Regel wie der Launcher (Migration user_loc.cfg). Nur zur Laufzeit, Datei unberuehrt.
 * W466: Marke 1 (W465-Enhanced ohne Schatten) -> Enhanced mit Schatten.
 * W471 LOC-SHADOW-ORIG: Marke 1/2 -> genau das alte Enhanced (Rev 1 bzw. 2, sb_gp_enh_old) wird das neue Enhanced
 * (Kontrast 100, gedeckter, Sonne 115); genau das alte Original (Spalte 0 ohne Schatten) wird Original mit den
 * Schatten des Spiels; eigene Werte bleiben, nur shadow_sun bekommt (falls nicht in der Datei) den bis W471
 * wirksamen Wert 140. shadow_sun < 0 = nicht in der Datei (hcfg). */
static int gp_optic_is(int col, int rev)
{
    int k;
    for (k = 0; k < SB_GP_NOPT; k++) {
        int v = *kGpField[k], want;
        if (k == SB_GP_SUN) {
            if (col == 0 || rev == 1) { continue; } /* ohne Schatten wirkungslos (ESC schrieb 140 auch in Original) */
            if (v < 0) { continue; }               /* fehlt = 140 (alt) */
        }
        want = col == 0 ? kSbGfxPreset[k].v[0] : sb_gp_enh_old(k, rev);
        if (k == SB_GP_FX0 + 4) { v = v != 0; want = want != 0; }
        if (v != want) { return 0; }
    }
    return 1;
}

static void gp_optic_set(int q)
{
    int k;
    for (k = 0; k < SB_GP_NOPT; k++) { *kGpField[k] = sb_gp_val(k, q, 1); }
}

void sb_gfx_loc_default(void)
{
    int rev = g_cfg.gfx_loc_rev;
    if (rev == 1 || rev == 2) {
        if (gp_optic_is(SB_GP_ENHANCED, rev)) {
            gp_optic_set(SB_GP_ENHANCED);
            HLOG_I("cfg: LoC %s=%d (altes Enhanced) -> Enhanced W471", SB_GP_LOC_REV_KEY, rev);
        } else if (gp_optic_is(0, rev)) {
            gp_optic_set(0);
            HLOG_I("cfg: LoC %s=%d (Original) -> Original mit den Schatten des Spiels (W471)", SB_GP_LOC_REV_KEY, rev);
        } else {
            if (g_cfg.shadow_sun < 0) { g_cfg.shadow_sun = SB_GP_SUN_REV2; }
            HLOG_I("cfg: LoC %s=%d, eigene Optik -> unveraendert (shadow_sun=%d, W471)", SB_GP_LOC_REV_KEY, rev,
                   g_cfg.shadow_sun);
        }
        return;
    }
    gp_optic_set(SB_GP_ENHANCED);
    g_cfg.loc_sblook = 0;
    HLOG_I("cfg: LoC ohne %s -> Grafik-Preset Enhanced (W465)", SB_GP_LOC_REV_KEY);
}

/* W599 LOC-ENH-MSAA: LoC-Spieler-cfg ohne Marke gfx_msaa_rev: passen alle Preset-Werte genau auf Enhanced oder Enhanced
 * Vivid, steht kein eigener MSAA-Wert (aa_msaa 0) und keine interne Aufloesung > 100 % in der cfg -> MSAA 4x (nur
 * Laufzeit, Datei unberuehrt; gleiche Regel wie Launcher lgame_loc_msaa_migrate). Nach sb_gfx_loc_default aufrufen. */
void sb_gfx_loc_msaa_default(void)
{
    int q;
    if (g_cfg.aa_msaa != 0 || g_cfg.aa_ss > 100) { return; }
    for (q = SB_GP_ENHANCED; q <= (SB_GP_ENHANCED | SB_GP_V); q += SB_GP_V) { /* W626: Enhanced, Enhanced + Vivid */
        if (sb_gfx_part_is(q, SB_GFX_SHADER) && sb_gfx_part_is(q, SB_GFX_FX)) {
            g_cfg.aa_msaa = sb_gp_msaa(q, 1);
            HLOG_I("cfg: LoC Enhanced/Vivid ohne eigenen MSAA-Wert -> MSAA %dx (W599)", g_cfg.aa_msaa);
            return;
        }
    }
}

/* DIAG-Kopie der Shader-Werte des Presets q (Reihenfolge = kSbGfxPreset). */
static void sfx_preset_get(int q, sfx_preset_t *t)
{
    int *f[SB_GP_FX0];
    int k;
    memset(t, 0, sizeof *t);
    f[0] = &t->shading; f[1] = &t->fog; f[2] = &t->con; f[3] = &t->gam; f[4] = &t->sharp;
    f[5] = &t->bloom; f[6] = &t->glow; f[7] = &t->spill; f[8] = &t->light; f[9] = &t->expo;
    f[10] = &t->tone; f[11] = &t->bthr; f[12] = &t->lworld; f[13] = &t->lckp; f[14] = &t->focus;
    f[15] = &t->aa; f[16] = &t->ssao; f[17] = &t->sat; f[18] = &t->temp; f[19] = &t->lift;
    f[20] = &t->cgam; f[21] = &t->gain; f[22] = &t->shadow; f[23] = &t->soft; f[24] = &t->sun;
    t->name = kSfxName[q];
    for (k = 0; k < SB_GP_FX0; k++) { *f[k] = gp_want(k, q); }
}

static void sfx_preset_set(const sfx_preset_t *t)
{
    if (t->shading >= 0) { g_cfg.shading = t->shading; }
    g_cfg.world_fog = t->fog; g_cfg.world_contrast = t->con; g_cfg.world_gamma = t->gam;
    g_cfg.world_sharpen = t->sharp; g_cfg.bloom_strength = t->bloom; g_cfg.cockpit_glow = t->glow;
    g_cfg.cockpit_spill = t->spill; g_cfg.cockpit_light = t->light;
    g_cfg.world_exposure = t->expo; g_cfg.tonemap = t->tone; g_cfg.bloom_threshold = t->bthr;
    g_cfg.light_world = t->lworld; g_cfg.light_cockpit = t->lckp; g_cfg.world_focus = t->focus;
    g_cfg.aa_mode = t->aa; g_cfg.ssao = t->ssao; g_cfg.color_sat = t->sat; g_cfg.color_temp = t->temp;
    g_cfg.color_lift = t->lift; g_cfg.color_gamma = t->cgam; g_cfg.color_gain = t->gain;
    g_cfg.shade_shadow = t->shadow; g_cfg.shadow_soft = t->soft; g_cfg.shadow_sun = t->sun;
}

/* Welches Preset entspricht den Shader-Werten? 0..2, -1 = Benutzerdefiniert */
int shfx_preset_match(void)
{
    int k;
    for (k = 0; k < SB_GP_NPRE; k++) {
        if (sb_gfx_part_is(k, SB_GFX_SHADER)) { return k; }
    }
    return -1;
}

const char *shfx_preset_name(int which)
{
    return (which >= 0 && which < SB_GP_NPRE) ? kSfxName[which] : "benutzer";
}

/* DIAG(W131) shfx_ab=4: Serie der neuen Optionen; shfx_ab=5: Preset-Tripel.
 * Umschalten am ENDE des Presents (Werte gelten fuer Zeichnen UND Nachbearbeitung
 * des naechsten Bildes). Phase ph des naechsten Bildes = (n+1-sf) % ev:
 *  4: ph 0 -> naechste Option (A-Bild bleibt per abase/sfx_neutral Original, sein
 *     _fx-Shot zeigt die Nachbearbeitungs-Optionen am GLEICHEN Bild), B = +1;
 *     ph 2 -> Ausgangswerte zurueck.
 *  5: ph 0 -> dezent (A = Original per abase, A_fx = Nachbearbeitung dezent),
 *     ph 1 -> dezent (B = +1), ph 2 -> stark (C = +2), ph 3 -> zurueck. Der Lauf
 *     braucht shading=1;shade_shadow=1 (A-Bild ohne Schattenvergleich, s. render_shade.c). */
typedef struct { const char *name; int aa, ssao, sat, temp, lift, cgam, gain, soft; } sfx_set3_t;
static const sfx_set3_t kSfxSets3[] = {
    { "aa_fxaa_endbild",  1,   0, 100,   0,   0, 100, 100, 0 },
    { "aa_fxaa_welt",     2,   0, 100,   0,   0, 100, 100, 0 },
    { "aa_fxaa_beides",   3,   0, 100,   0,   0, 100, 100, 0 },
    { "ssao_50",          0,  50, 100,   0,   0, 100, 100, 0 },
    { "ssao_100",         0, 100, 100,   0,   0, 100, 100, 0 },
    { "saettigung_130",   0,   0, 130,   0,   0, 100, 100, 0 },
    { "saettigung_70",    0,   0,  70,   0,   0, 100, 100, 0 },
    { "temp_warm_50",     0,   0, 100,  50,   0, 100, 100, 0 },
    { "temp_kalt_50",     0,   0, 100, -50,   0, 100, 100, 0 },
    { "lift_m20",         0,   0, 100,   0, -20, 100, 100, 0 },
    { "farbgamma_120",    0,   0, 100,   0,   0, 120, 100, 0 },
    { "gain_120",         0,   0, 100,   0,   0, 100, 120, 0 },
    { "schatten_weich",   0,   0, 100,   0,   0, 100, 100, 1 },
    { "kombi_farbe",      0,   0, 115,  10, -10, 100, 105, 0 },
};

void sb_shfx_present_end(unsigned n)
{
    static int k = -1, saved;
    static sfx_preset_t sv;
    unsigned sf = (unsigned)g_cfg.screenshot_frame, ev = (unsigned)g_cfg.screenshot_every, ph;
    int nsets = (int)(sizeof kSfxSets3 / sizeof kSfxSets3[0]);
    if (g_cfg.shfx_ab == 9 && sf && ev >= 8u && n + 2u >= sf) { /* TEST(W615) Modern-Paar im selben Lauf: Bild +0 Original,
                                                                * +4 Preset Modern (je zwei Bilder Vorlauf, weil Sichtweite/Nebel
                                                                * ein Bild spaeter im Spiel ankommen); nur laufzeitfaehige Werte -
                                                                * aa_ss/monitor_quality (RT-Groesse) bleiben wie gestartet */
        static int sv9[SB_GP_NOPT], sx9[SB_GP_NEXT], m9, have9;
        int kk, loc = gp_loc();
        unsigned p = (n + 2u - sf) % ev; /* Phase des naechsten Bildes + 1 */
        if (!have9) {
            for (kk = 0; kk < SB_GP_NOPT; kk++) { sv9[kk] = *kGpField[kk]; }
            for (kk = 0; kk < SB_GP_NEXT; kk++) { sx9[kk] = *kGpExtField[kk]; }
            m9 = g_cfg.aa_msaa;
            have9 = 1;
        }
        if (p == ev - 1u || p == 3u) { /* naechstes Bild = Phase ev-2 (Original) bzw. 2 (Modern) */
            int q = p == 3u ? SB_GP_REMASTERED : 0; /* W626: Modern = Remastered */
            for (kk = 0; kk < SB_GP_NOPT; kk++) { *kGpField[kk] = sb_gp_val(kk, q, loc); }
            for (kk = 0; kk < SB_GP_NEXT; kk++) {
                int v = sb_gp_ext_val(kk, q, loc);
                if (kk != SB_GP_EXT_AASS && kk != SB_GP_EXT_MONQ && v != SB_GP_FREE) { *kGpExtField[kk] = v; }
            }
            g_cfg.aa_msaa = sb_gp_msaa(q, loc);
            if (q == 0) { HLOG_I("SHFX modernpaar f=%u A=shot_%06u (Original) B=shot_%06u (Modern)", n + 1u, n + 3u, n + 7u); }
        } else if (p == 6u) {
            for (kk = 0; kk < SB_GP_NOPT; kk++) { *kGpField[kk] = sv9[kk]; }
            for (kk = 0; kk < SB_GP_NEXT; kk++) { *kGpExtField[kk] = sx9[kk]; }
            g_cfg.aa_msaa = m9;
        }
        return;
    }
    if (g_cfg.shfx_ab < 4 || !sf || !ev || n + 1u < sf) { return; }
    if (g_cfg.shfx_ab == 8) { /* TEST(W580) SB-Tripel: +0 Original (Spalte 0), +1 bisher bestes (Spalte 2 "Remastered stark"
                               * inkl. Effekte), +2 Werte der cfg (Kandidat "Modern" mit den W580-Optionen) */
        static int sv8[SB_GP_NOPT], have8, a8, w8, g8;
        int kk;
        ph = (n + 1u - sf) % ev;
        if (!have8) {
            for (kk = 0; kk < SB_GP_NOPT; kk++) { sv8[kk] = *kGpField[kk]; }
            a8 = g_cfg.tex_aniso; w8 = g_cfg.world_ao; g8 = g_cfg.fx_glow;
            have8 = 1;
        }
        if (ph <= 1u) {
            for (kk = 0; kk < SB_GP_NOPT; kk++) { *kGpField[kk] = sb_gp_val(kk, ph == 0u ? 0 : 2, 0); }
            g_cfg.tex_aniso = 0; g_cfg.world_ao = 0; g_cfg.fx_glow = 0;
            if (ph == 0u) { HLOG_I("SHFX sbtripel f=%u A=shot_%06u (Original) B=shot_%06u (stark) C=shot_%06u (modern)", n + 1u, n + 1u, n + 2u, n + 3u); }
        } else if (ph == 2u) {
            for (kk = 0; kk < SB_GP_NOPT; kk++) { *kGpField[kk] = sv8[kk]; }
            g_cfg.tex_aniso = a8; g_cfg.world_ao = w8; g_cfg.fx_glow = g8;
        }
        return;
    }
    if (g_cfg.shfx_ab == 7) { /* TEST(W471) LoC-Quartett: +0 Original alt (ohne Schatten, Bypass), +1 Original neu
                               * (mit den Schatten des Spiels), +2 Enhanced bis W471, +3 Werte der cfg (Kandidat) */
        static int sv7[SB_GP_NOPT], have7;
        int kk;
        ph = (n + 1u - sf) % ev; /* Versatz des naechsten Bilds; die Werte gelten ab dem naechsten Bild */
        if (!have7) { for (kk = 0; kk < SB_GP_NOPT; kk++) { sv7[kk] = *kGpField[kk]; } have7 = 1; }
        if (ph <= 1u) { for (kk = 0; kk < SB_GP_NOPT; kk++) { *kGpField[kk] = sb_gp_val(kk, 0, 1); } }
        else if (ph == 2u) { for (kk = 0; kk < SB_GP_NOPT; kk++) { *kGpField[kk] = sb_gp_enh_old(kk, 2); } }
        else if (ph == 3u) { for (kk = 0; kk < SB_GP_NOPT; kk++) { *kGpField[kk] = sv7[kk]; } }
        return;
    }
    if (!saved) {
        saved = 1;
        memset(&sv, 0, sizeof sv);
        sv.name = "ausgang"; sv.shading = -1;
        sv.fog = g_cfg.world_fog; sv.con = g_cfg.world_contrast; sv.gam = g_cfg.world_gamma;
        sv.sharp = g_cfg.world_sharpen; sv.bloom = g_cfg.bloom_strength; sv.glow = g_cfg.cockpit_glow;
        sv.spill = g_cfg.cockpit_spill; sv.light = g_cfg.cockpit_light; sv.expo = g_cfg.world_exposure;
        sv.tone = g_cfg.tonemap; sv.bthr = g_cfg.bloom_threshold; sv.lworld = g_cfg.light_world;
        sv.lckp = g_cfg.light_cockpit; sv.focus = g_cfg.world_focus; sv.aa = g_cfg.aa_mode; sv.ssao = g_cfg.ssao;
        sv.sat = g_cfg.color_sat; sv.temp = g_cfg.color_temp; sv.lift = g_cfg.color_lift;
        sv.cgam = g_cfg.color_gamma; sv.gain = g_cfg.color_gain; sv.shadow = g_cfg.shade_shadow;
        sv.soft = g_cfg.shadow_soft;
    }
    ph = (n + 1u - sf) % ev;
    if (g_cfg.shfx_ab == 4) {
        if (ph == 0u && k < nsets - 1) {
            const sfx_set3_t *t;
            sfx_preset_set(&sv);
            k++;
            t = &kSfxSets3[k];
            g_cfg.aa_mode = t->aa; g_cfg.ssao = t->ssao; g_cfg.color_sat = t->sat; g_cfg.color_temp = t->temp;
            g_cfg.color_lift = t->lift; g_cfg.color_gamma = t->cgam; g_cfg.color_gain = t->gain;
            g_cfg.shadow_soft = t->soft;
            HLOG_I("SHFX ab #%d f=%u A=shot_%06u (Original) B=shot_%06u (%s)", k, n + 1u, n + 1u, n + 2u, t->name);
        } else if (ph == 2u && k >= 0 && k < nsets) { /* nach dem Zyklus nichts mehr anfassen (Overlay-Tests) */
            sfx_preset_set(&sv);
            if (k == nsets - 1) { HLOG_I("SHFX ab: Zyklus fertig (%d Paare), Ausgangswerte zurueck f=%u", k + 1, n); k = nsets; }
        }
        return;
    }
    if (g_cfg.shfx_ab == 6) { /* DIAG(W131): "stark ohne X" - A Original, B = +1 Variante */
        static const char *const nm[9] = { "stark", "stark_ohne_bloom", "stark_ohne_tonemap", "stark_ohne_nebel",
                                           "stark_ohne_kontrast", "stark_ohne_schaerfe", "stark_ohne_randunschaerfe",
                                           "stark_ohne_farbe", "stark_ohne_cockpitlicht" };
        static int k6 = -1;
        if (ph == 0u && k6 < 8) {
            sfx_preset_t t;
            sfx_preset_get(2, &t);
            k6++;
            switch (k6) {
            case 1: t.bloom = 100; t.bthr = 0; break;
            case 2: t.tone = 0; break;
            case 3: t.fog = 100; break;
            case 4: t.con = 100; break;
            case 5: t.sharp = 0; break;
            case 6: t.focus = 100; break;
            case 7: t.sat = 100; t.temp = 0; t.lift = 0; t.gain = 100; break;
            case 8: t.glow = 0; t.spill = 0; t.light = 100; break;
            default: break;
            }
            sfx_preset_set(&t);
            HLOG_I("SHFX ab #%d f=%u A=shot_%06u (Original) B=shot_%06u (%s)", k6, n + 1u, n + 1u, n + 2u, nm[k6]);
        } else if (ph == 2u && k6 >= 0 && k6 <= 8) {
            sfx_preset_set(&sv);
            if (k6 == 8) { k6 = 9; }
        }
        return;
    }
    if (g_cfg.shfx_ab == 5) {
        static int nt, done;
        if (done) { return; } /* nach dem letzten Tripel nichts mehr anfassen (Overlay-Tests) */
        if (ph == 0u && nt < g_cfg.screenshot_max) {
            sfx_preset_t t;
            sfx_preset_get(1, &t);
            sfx_preset_set(&t);
            HLOG_I("SHFX tripel #%d f=%u A=shot_%06u (Original) B=shot_%06u (dezent) C=shot_%06u (stark)", nt, n + 1u,
                   n + 1u, n + 2u, n + 3u);
            nt++;
        } else if (ph == 2u) {
            sfx_preset_t t;
            sfx_preset_get(2, &t);
            sfx_preset_set(&t);
        } else if (ph == 3u && nt > 0) {
            sfx_preset_set(&sv);
            if (nt >= g_cfg.screenshot_max) { done = 1; HLOG_I("SHFX tripel: fertig (%d), Ausgangswerte zurueck f=%u", nt, n); }
        }
    }
}

/* FIX(SHADE-FX,W121): Wechselt `shading` zur Laufzeit (ESC-Menue),
 * halten die zeitlich gemischten Bloom-RTs (20^2/6^2, Blend SRCALPHA/INVSRCALPHA)
 * den Stand des anderen Pfads: Der Bright-Pass ueberschreibt nur, wo er anspringt.
 * Beleg W121_h3: T2 = 0,225 (Rest des alten Pfads) statt 0,000 bei Shading ab Start
 * (W121_h1) -> Hangar-Komposition 0,37 statt 0,13. Auf der Xbox gibt es keinen
 * Pfadwechsel. Daher beim Wechsel alle kleinen RTs (beide Kanten <= 64) leeren;
 * pro Bild neu gezeichnete RTs ueberschreibt das Spiel ohnehin. Aufruf am
 * Present-Anfang (vor den Draws des naechsten Bildes). */
void sb_shfx_shading_watch(void)
{
    static int last = -1;
    int i, n = 0;
    if (last < 0) { last = g_cfg.shading; return; }
    if (g_cfg.shading == last) { return; }
    last = g_cfg.shading;
    if (!g_ctx) { return; }
    sb_ctx_enter();
    for (i = 0; i < g_rtt_n; i++) {
        static const float z[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        if (!g_rtt[i].rtv || g_rtt[i].isdepth || g_rtt[i].w > 64u || g_rtt[i].h > 64u) { continue; }
        ID3D11DeviceContext_ClearRenderTargetView(g_ctx, g_rtt[i].rtv, z);
        n++;
    }
    sb_ctx_leave();
    HLOG_I("SHFX: shading -> %d zur Laufzeit, %d kleine RTs (Bloom-Akkumulatoren) geleert, f=%u", last, n, g_present_no);
}

/* Je Present (vor der Screenshot-Logik): shot_mission-Anker, DIAG-Zaehler. */
void sb_shfx_present(unsigned n)
{
    static int anchored, init;
    static int off;
    static unsigned last;
    sfx_cycle(n);
    if (g_cfg.shot_mission) {
        if (!init) { init = 1; off = g_cfg.screenshot_frame; g_cfg.screenshot_frame = 0; }
        if (!anchored) {
            if (g_cfg.shot_mission == 2 ? p2z_scene_mission() : sb_in_mission()) { /* W232: Spielermission statt Ladezaehler == 4; W313: 2 = erstes Missionsbild inkl. Titel-Demo */
                anchored = 1;
                g_cfg.screenshot_frame = (int)n + off;
                HLOG_I("SHFX shot_mission: Missionsbeginn f=%u -> screenshot_frame=%d (every=%d)", n,
                       g_cfg.screenshot_frame, g_cfg.screenshot_every);
            }
        }
    }
    if (g_cfg.shfx_diag && n - last >= 600u && sfx_mission()) {
        last = n;
        HLOG_I("SHFX stat f=%u welt=%d (fog=%d kontrast=%d gamma=%d schaerfe=%d bloom=%d) cockpit=%d "
               "(glow=%d spill=%d licht=%d) weltstufen=%u bloomstufen=%u draws=%u | belichtung=%d tonemap=%d "
               "licht_welt=%d licht_cockpit=%d bloom_schwelle=%d weltdraws=%u cockpitdraws=%u",
               n, shfx_world_on(), g_cfg.world_fog, g_cfg.world_contrast, g_cfg.world_gamma,
               g_cfg.world_sharpen, g_cfg.bloom_strength, shfx_cockpit_on(), g_cfg.cockpit_glow,
               g_cfg.cockpit_spill, g_cfg.cockpit_light, g_sfx_nflag[0], g_sfx_nflag[1], g_sfx_nflag[2],
               g_cfg.world_exposure, g_cfg.tonemap, g_cfg.light_world, g_cfg.light_cockpit, g_cfg.bloom_threshold,
               g_sfx_nflag[3], g_sfx_nflag[4]);
    }
}
