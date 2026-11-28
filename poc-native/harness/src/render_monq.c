/* render_monq.c - W539 MONITOR-Q: Einstellung monitor_quality (Experimental) fuer den Hauptmonitor.
 *
 * 0 = Original (Standard): nichts geaendert, kein Code-Pfad aktiv (bitgleich).
 * Steel Battalion (Hauptmonitor und FRONT VIEW sind Render-to-Texture, W88: Welt-RT 512x512 mit Viewport
 * 512x422 + Kompositions-RT, Sub-Monitor 256x256):
 *   1 = hochaufgeloest   : Monitor-RTs immer 4x (render_rtt.c rtt_scale_for), sonst Original-Filter/-Effekte.
 *   2 = + scharf         : wie 1, Fokus-Unschaerfe der Komposition aus (world_focus 0), kontrastadaptives
 *                          Schaerfen der Welt-RT (world_sharpen >= 40), Korn/Scanlines halb (monitor_grain <= 50).
 *   3 = + Bildroehre     : wie 1, Fokus-Unschaerfe aus, leichtes Schaerfen (>= 25), Korn/Scanlines und
 *                          Signalstoerung wie im Original (monitor_grain/-glitch unveraendert).
 *   world_focus/world_sharpen wirken nur mit shading=1 (W121); ohne Shading bleibt es bei der Aufloesung.
 * Line of Contact (keine Monitor-RT: die Welt liegt im Backbuffer in Ausgabeaufloesung, W285/W539-Befund; weich
 * wirkt das Bild, weil loc_texfilt=3 die Mip-Wahl auf das 480-Zeilen-Raster des Originals zurueckrechnet, W358):
 *   1 = Mip-Wahl in Ausgabeaufloesung mit dem Bias des Spiels (keine 480-Zeilen-Kompensation) + anisotrop 16x
 *       fuer Welt-Draws mit Mips (render_shade.c rq_sampler_loc); die Kamera-RTs (Lock-on-Monitor 256x256, Zensus
 *       W539 DC2: RT4 mit ~32k Vertices je Bild) wie bei SB in 4x (render_rtt.c),
 *   2, 3 = derzeit wie 1. Versuch W539: Korn-Stufen 2/3 des Kompositions-Quads (W285-Formel) halb - Streifen im
 *       Himmel messbar unveraendert (LQ1 21,4 / LQ2 21,7), Quelle der Streifen also anderswo; verworfen, offen.
 * Werte werden einmal beim Anlegen des Geraets gesetzt (Profil SB/LoC ist dann bekannt); die ESC-Regler
 * zeigen danach die wirksamen Werte. */
#include "render_int.h"
#include "sb_profile.h"
#include "hlog.h"
#include "hcfg.h"

static int g_monq_done;

void sb_monq_apply(void)
{
    int q = g_cfg.monitor_quality;
    if (g_monq_done) { return; }
    g_monq_done = 1;
    if (q <= 0) { return; }
    if (!g_sba_loc) {
        if (q >= 2) {
            g_cfg.world_focus = 0;
            if (q == 2) {
                if (g_cfg.world_sharpen < 40) { g_cfg.world_sharpen = 40; }
                if (g_cfg.monitor_grain > 50) { g_cfg.monitor_grain = 50; }
            } else if (g_cfg.world_sharpen < 25) {
                g_cfg.world_sharpen = 25;
            }
        }
        HLOG_I("MONQ: SB monitor_quality=%d -> Monitor-RTs 4x, world_focus=%d world_sharpen=%d monitor_grain=%d "
               "monitor_glitch=%d (shading=%d)", q, g_cfg.world_focus, g_cfg.world_sharpen, g_cfg.monitor_grain,
               g_cfg.monitor_glitch, g_cfg.shading);
    } else {
        HLOG_I("MONQ: LoC monitor_quality=%d -> Mip-Wahl in Ausgabeaufloesung (Spiel-Bias), anisotrop 16x, Kamera-RTs 4x"
               " (2/3 wie 1)", q);
    }
}

/* LoC: Anisotropie fuer Welt-Draws mit Mips; != 0 schaltet auch die Mip-Wahl in Ausgabeaufloesung (0 = Original). */
unsigned sb_monq_loc_aniso(void)
{
    return (g_sba_loc && g_cfg.monitor_quality >= 1) ? 16u : 0u;
}
