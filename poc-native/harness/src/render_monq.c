/* render_monq.c - W539 MONITOR-Q: Einstellung monitor_quality (Experimental) fuer die Monitore.
 *
 * 0 = Original (Standard): nichts geaendert, kein Code-Pfad aktiv (bitgleich).
 * Beide Spiele zeigen die Welt auf Monitoren, die Render-to-Texture sind (Cockpit-Netz in den Backbuffer):
 *   Steel Battalion (W88): Welt-RT 512x512 (Viewport 512x422) + Kompositions-RT, FRONT VIEW 256x256, Radar.
 *   Line of Contact (W664-Zensus, Missionsbild mit geschlossener Luke): Hauptmonitor-RT 512x512 (Welt, Komposition
 *   T0*T1.a + T1*(1-T1.a) + T2 + C0*T3 und HUD im selben RT), Lock-On-Kamera 256x256 (gleich gebaut), Radar 128x128.
 *   Bei offener Luke, in Replays und Aussenkameras liegt die Welt direkt im Backbuffer (dort wirken nur Stufe 1).
 * Stufen (dieselbe Regel fuer beide Spiele, W664; vorher waren in LoC 2..4 wie 1):
 *   1 = hochaufgeloest   : Monitor-RTs immer 4x (render_rtt.c rtt_scale_for), sonst Original-Filter/-Effekte.
 *                          LoC zusaetzlich: Mip-Wahl der Welt in Ausgabeaufloesung mit dem Bias des Spiels (keine
 *                          480-Zeilen-Kompensation, W358) + anisotrop 16x (render_shade.c rq_sampler_loc).
 *   2 = + scharf         : wie 1, Fokus-Unschaerfe der Komposition aus (world_focus 0), kontrastadaptives
 *                          Schaerfen der Welt (world_sharpen >= 40), Korn/Scanlines halb.
 *   3 = + Bildroehre     : wie 1, Fokus-Unschaerfe aus, leichtes Schaerfen (>= 25), Korn/Scanlines und
 *                          Signalstoerung wie im Original.
 *   4 = klare Bildroehre (W646 MONQ-CLEAR, Nutzerwunsch 1.12.: "die Welt klarer sehen, weniger durch den Monitor
 *                          verschwommen"; W664 auch LoC): wie 1, Fokus-Unschaerfe aus, leichtes Schaerfen (>= 25),
 *                          Korn hoechstens 30 % (Stoerung unveraendert). Dazu beim Zeichnen von Hauptmonitor und
 *                          FRONT VIEW (SB) bzw. Lock-On-Kamera (LoC) in den Backbuffer (sb_monq_crt_flags, sfx-Bit
 *                          MONQ_CRT_BIT, PS rq_crt4/rq_crtm in render_psgen.c):
 *                          - Verkleinerung des 4x-Monitorbilds mit 4 Abtastungen im Pixel-Fussabdruck (gedrehtes
 *                            Raster) statt eines bilinearen Punkts: kein Flimmern/Treppen, keine Weichzeichnung;
 *                          - sehr feines Roehrenmuster in Bildschirmaufloesung: jede zweite Bildschirmzeile leicht
 *                            dunkler (MONQ_CRT_SCAN), Lochmaske RGB je 3 Spalten (MONQ_CRT_MASK), Helligkeit
 *                            ausgeglichen. So fein, wie die Anzeige es erlaubt (1440p-Cockpit ~425 Zeilen).
 *                          Nicht in VR (eigene Augen-Ziele) und nicht im Vergleich (B).
 *   Wo das Korn sitzt: SB = eigener Draw (Wash, render_mfx.c) -> monitor_grain wird gedeckelt (Regler bleibt frei);
 *   LoC = Stufe 3 der Monitor-Komposition (C0*T3), der Regler monitor_grain ist dort gesperrt -> die Stufe skaliert
 *   die Schwankung von T3 um ihren Mittelwert (sb_monq_loc_comp, MONQ_GRAIN_BIT, PS rq_grain - das Korn ist dort
 *   additiv, einfaches Skalieren machte das Bild dunkler). Fokus: SB Maske der Unschaerfe-RT (render_shfx.c), LoC Maske in
 *   Stufe 1 der Komposition (dieselbe Regel, monq_loc_comp). Schaerfen: SB beim Lesen des Welt-RTs in der
 *   Komposition, LoC beim Zeichnen des Hauptmonitors (Welt-RT = Monitor-RT) vor dem Roehrenmuster.
 *   world_focus/world_sharpen und das Roehrenmuster wirken nur mit shading=1 (W121); ohne Shading bleibt es bei der
 *   Aufloesung.
 * Werte werden einmal beim Anlegen des Geraets gesetzt (Profil SB/LoC ist dann bekannt); die ESC-Regler
 * zeigen danach die wirksamen Werte.
 * W596 MONQ-ESC: die ESC-Zeile "Monitor image" (Gruppe Anzeige), "Zurueck zum Original" und die Original-Taste
 * aendern g_cfg.monitor_quality zur Laufzeit. Die RT-Vergroesserung (render_rtt.c) und die Vorgaben gelten
 * mit dem Startwert (sb_monq_active), sonst entstuenden RTs gemischt in 1x/4x; neuer Wert = nach Neustart. Die
 * LoC-Texturschaerfe (sb_monq_loc_aniso) liest weiter g_cfg und wirkt sofort (wie bisher mit der Original-Taste).
 * Speichern (ESC): world_focus/world_sharpen/monitor_grain mit dem eigenen Wert statt der Vorgabe (sb_monq_cfg_save),
 * damit "Original" nach Speichern + Neustart nicht scharf/ohne Korn bleibt.
 * W676 MONQ-SHARP: Schalter monitor_sharp ("Sharp monitor image", Experimental) nimmt die Fokus-Unschaerfe in jeder
 * Stufe heraus - nur der wirksame Wert im Render-Pfad (sb_monq_focus, render_shfx.c), world_focus bleibt; Korn,
 * Zeilen und Roehrenmuster der Stufe bleiben. Regel und Grau-Regel (Stufen 2..4 schon scharf) in sb_monq_sharp.h. */
#include "render_int.h"
#include "sb_profile.h"
#include "hlog.h"
#include "hcfg.h"
#include "render_monq_crt.h" /* W646: Regeln/Staerken der klaren Bildroehre */
#include "sb_monq_sharp.h"   /* W676: Regel des Schalters monitor_sharp */
#include <string.h>

static int g_monq_done;
static unsigned g_monq_crt_n[2]; /* W646: Draws mit klarer Bildroehre je Monitor (Haupt, FRONT VIEW/Kamera), Logzeile beim ersten */
static unsigned g_monq_comp_n[2]; /* W664: LoC-Kompositionen mit Stufen-Regel je Monitor, Logzeile beim ersten */
static int g_monq_q;                 /* Startwert (gilt bis zum Neustart) */
static int g_monq_base[3], g_monq_set[3], g_monq_has; /* world_focus, world_sharpen, monitor_grain: eigener / gesetzter Wert */
static float g_monq_loc_grain = 1.0f; /* W664: LoC Korn der Monitor-Komposition (1 = Original) */

void sb_monq_apply(void)
{
    int q = g_cfg.monitor_quality, cap;
    if (g_monq_done) { return; }
    g_monq_done = 1;
    g_monq_q = q;
    if (g_cfg.monitor_sharp) { /* W676: wirkt ab hier je Bild (live, auch nach ESC-Wechsel) */
        HLOG_I("MONQ: Sharp monitor image an -> Fokus-Unschaerfe 0 (Stufe %d, world_focus=%d bleibt, shading=%d)", q,
               g_cfg.world_focus, g_cfg.shading);
    }
    if (q <= 0) { return; }
    g_monq_base[0] = g_cfg.world_focus; g_monq_base[1] = g_cfg.world_sharpen; g_monq_base[2] = g_cfg.monitor_grain;
    cap = monq_grain_cap(q, SB_MONQ_CLEAR);
    if (q >= 2) {
        g_cfg.world_focus = sb_monq_stage_focus(q, g_cfg.world_focus); /* W676: Regel sb_monq_sharp.h (0) */
        if (g_cfg.world_sharpen < (q == 2 ? 40 : 25)) { g_cfg.world_sharpen = q == 2 ? 40 : 25; }
        if (!g_sba_loc) {
            if (cap < 100 && g_cfg.monitor_grain > cap) { g_cfg.monitor_grain = cap; } /* Stufe 3: unveraendert */
        } else { /* LoC: Regler gesperrt (bleibt wie geladen), die Stufe deckelt das Korn der Komposition */
            int own = g_cfg.monitor_grain < 0 ? 0 : g_cfg.monitor_grain > 100 ? 100 : g_cfg.monitor_grain;
            g_monq_loc_grain = (float)(own < cap ? own : cap) / 100.0f;
        }
    }
    g_monq_set[0] = g_cfg.world_focus; g_monq_set[1] = g_cfg.world_sharpen; g_monq_set[2] = g_cfg.monitor_grain;
    g_monq_has = 1;
    if (!g_sba_loc) {
        HLOG_I("MONQ: SB monitor_quality=%d -> Monitor-RTs 4x, world_focus=%d world_sharpen=%d monitor_grain=%d "
               "monitor_glitch=%d (shading=%d)", q, g_cfg.world_focus, g_cfg.world_sharpen, g_cfg.monitor_grain,
               g_cfg.monitor_glitch, g_cfg.shading);
    } else {
        HLOG_I("MONQ: LoC monitor_quality=%d -> Monitor-RTs 4x, Mip-Wahl in Ausgabeaufloesung, anisotrop 16x, "
               "world_focus=%d world_sharpen=%d Korn=%d%% (shading=%d)", q, g_cfg.world_focus, g_cfg.world_sharpen,
               (int)(g_monq_loc_grain * 100.0f + 0.5f), g_cfg.shading);
    }
}

/* W596: wirksame Stufe fuer RT-Groesse/Vorgaben (Startwert; vor sb_monq_apply die Einstellung). */
int sb_monq_active(void)
{
    return g_monq_done ? g_monq_q : g_cfg.monitor_quality;
}

/* W596: Wert zum Speichern fuer world_focus/world_sharpen/monitor_grain: steht der Regler noch auf der Vorgabe
 * der Stufe 2..4, gilt der eigene Wert von vorher (die Vorgabe setzt der naechste Start wieder). */
int sb_monq_cfg_save(const char *key, int cur)
{
    static const char *const k[3] = { "world_focus", "world_sharpen", "monitor_grain" };
    int i;
    if (!g_monq_has || !key) { return cur; }
    for (i = 0; i < 3; i++) {
        if (strcmp(key, k[i]) == 0) { return cur == g_monq_set[i] ? g_monq_base[i] : cur; }
    }
    return cur;
}

/* W676 MONQ-SHARP: wirksame Fokus-Unschaerfe der Monitor-Komposition (SB Maske der Unschaerfe-RT, LoC Stufe 1 der
 * Komposition; 100 = Original): Schalter monitor_sharp an -> 0 in jeder Stufe, sonst world_focus. */
int sb_monq_focus(void)
{
    return sb_monq_focus_eff(g_cfg.world_focus, g_cfg.monitor_sharp);
}

static const char *monq_mon_name(int kind)
{
    return kind ? (g_sba_loc ? "Lock-On-Kamera" : "FRONT VIEW") : "Hauptmonitor";
}

/* W646 MONQ-CLEAR: Combiner-Draw (Shading-Pfad, Spiel- und Zwischenbild-Pfad gleich) in den Backbuffer, dessen Stufe 0
 * das Monitor-RT von Hauptmonitor oder FRONT VIEW bzw. LoC Lock-On-Kamera ist (sb_mv_kind; Cockpit-Netz und flache
 * Vollbild-Ansicht)? Dann Bit MONQ_CRT_BIT und Staerken in sfx2.x/y (sx[8]/sx[9]). Diese beiden Werte liest der PS nur
 * mit 0x200 (Welt-Draw mit Nebel), 0x10000/0x20000 (Bloom-Ziel, nur RT-Ziele) - beide schliessen sich mit dem Monitor-
 * Draw aus; zur Sicherheit wird bei gesetzten Bits nichts geaendert. Rueckgabe: neue Flags. */
unsigned sb_monq_crt_flags(float *sx, const int srvk[4], const unsigned xp[4], int tgt, unsigned flags)
{
    int kind;
    if (tgt >= 0 || sb_monq_active() != SB_MONQ_CLEAR) { return flags; } /* Standard: kein weiterer Aufwand */
    kind = sb_mv_kind(xp[0]);
    if (!monq_crt_want(tgt, sb_monq_active(), SB_MONQ_CLEAR, g_cfg.vr_enable, srvk[0], kind, flags)) {
        return flags;
    }
    if (++g_monq_crt_n[kind] == 1u) {
        HLOG_I("MONQ: klare Bildroehre aktiv (%s -> Backbuffer, Zeilen %.2f, Maske %.2f, f=%u)",
               monq_mon_name(kind), (double)MONQ_CRT_SCAN, (double)MONQ_CRT_MASK, g_present_no);
    }
    sx[8] = MONQ_CRT_SCAN;
    sx[9] = MONQ_CRT_MASK;
    return flags | MONQ_CRT_BIT;
}

/* W664: LoC-Monitor-Komposition (monq_loc_comp, Erkennung in render_shfx.c)? Kornschwankung der Stufe 3 mit dem Faktor der Stufe
 * (MONQ_GRAIN_BIT, sfx2.x); sfx2.x ist auf diesem Draw frei (Ziel = Monitor-RT, kein 3D, kein Bloom-Ziel, s.
 * MONQ_CRT_BUSY). Der Fokus laeuft ueber world_focus (render_shfx.c). Rueckgabe: neue Flags. */
unsigned sb_monq_loc_comp(float *sx, int kind, unsigned flags)
{
    if (!g_sba_loc || (kind != 0 && kind != 1) || sb_monq_active() < 2) { return flags; }
    if (++g_monq_comp_n[kind] == 1u) {
        HLOG_I("MONQ: LoC-Komposition %s: Stufe %d, Fokusmaske %s, Korn %d%% (f=%u)", monq_mon_name(kind),
               sb_monq_active(), (flags & (0x1000u << 1)) ? "scharf" : "Original",
               (int)(g_monq_loc_grain * 100.0f + 0.5f), g_present_no);
    }
    if (g_monq_loc_grain >= 1.0f || (flags & MONQ_CRT_BUSY)) { return flags; }
    sx[8] = g_monq_loc_grain;
    return flags | MONQ_GRAIN_BIT;
}

/* LoC: Anisotropie fuer Welt-Draws mit Mips; != 0 schaltet auch die Mip-Wahl in Ausgabeaufloesung (0 = Original). */
unsigned sb_monq_loc_aniso(void)
{
    return (g_sba_loc && g_cfg.monitor_quality >= 1) ? 16u : 0u;
}
