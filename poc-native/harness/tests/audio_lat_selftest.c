/* audio_lat_selftest.c - W630 AUDIO-ALTTAB (GitHub #174): Selbsttest der Fuellstand-Regelung (audio_lat.c)
 * mit einem synthetischen Modell der Live-Ausgabe, ohne Spiel, ohne Geraet, ohne Spieldaten.
 *
 * Modell (wie audio_mix.c, 1-ms-Schritte): Der Mischer schreibt 5-ms-Bloecke (220 Frames bei 44100 Hz) nach
 * seiner Uhr in den Ring; der Ausgabe-Thread fuellt einen Geraetepuffer bis 30 ms, das Geraet verbraucht nach
 * seiner Uhr (Drift in ppm). Gesamt-Fuellstand = Ring + Geraetepuffer = Verzoegerung des Tons.
 *
 * Faelle (je alt = ohne Regelung, neu = audio_lat.c):
 *  1. Drift -500 ppm (Geraet langsamer) ueber 10 min: alt waechst um ~300 ms, neu bleibt im Zielband.
 *  2. Drift +500 ppm (Geraet schneller): neu haelt das Ziel ohne Unterlauf des Geraetepuffers.
 *  3. Simulierter Alt+Tab-Zyklus (20 x 15 s Hintergrund): Mischer schafft im Hintergrund nur 1/3 Echtzeit
 *     (Sleep 15,6 ms statt 5 ms), holt bei Rueckkehr im Schwall nach -> alt: Verzoegerung waechst je Zyklus
 *     (bis zur 4-s-Ringgrenze), neu: nach jeder Rueckkehr binnen 1 s wieder im Zielband.
 *  4. Ruecksetzen nur bei anhaltendem Ueberschuss: kurze Spitzen (Blockraster, ein 50-ms-Schwall) loesen
 *     kein Verwerfen aus; Drift-Faktor bleibt in +-0,2 %.
 *  5. Ruhiger Lauf ohne Drift: kein Ruecksetzen, Faktor praktisch 1 (|ppm| < 100).
 * Exit 0 = alles gruen. */
#include "../src/audio_lat.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define RATE 44100.0
#define BLOCK 220.0
#define RING_MAX (RATE * 4.0)
#define DEV_TARGET (RATE * 0.030)

static int g_fail;
#define CHECK(c, ...)                                                                                              \
    do {                                                                                                           \
        if (!(c)) {                                                                                                \
            printf("  FEHLER: ");                                                                                  \
            printf(__VA_ARGS__);                                                                                   \
            printf("\n");                                                                                          \
            g_fail++;                                                                                              \
        }                                                                                                          \
    } while (0)

typedef struct {
    double max_q, end_q, max_after_ret; /* ms */
    double max_dev_ppm, end_ppm;
    unsigned trims, dev_under, settle_bad;
} res_t;

/* bg_period_s > 0: Hintergrund-Phasen (je bg_period_s) im Wechsel mit Vordergrund, ab t = bg_period_s.
 * spike_at_s >= 0: einmaliger 50-ms-Haenger des Mischers (danach Aufholen) zu dieser Zeit. */
static void run(int ctl, double ppm, double secs, double bg_period_s, double spike_at_s, res_t *r)
{
    au_lat_t c;
    double ring = 0.0, pad = 0.0, mix_t = 0.0, next_mix = 0.0, dt = 0.001;
    double t, ratio = 1.0;
    double ret_t = -1.0;
    double target = DEV_TARGET + BLOCK;
    unsigned step = 0;
    memset(r, 0, sizeof *r);
    au_lat_init(&c, target, RATE * 0.040, RATE);
    for (t = 0.0; t < secs; t += dt, step++) {
        int bg = bg_period_s > 0.0 && t >= bg_period_s && ((unsigned)(t / bg_period_s) & 1u);
        double q, ms;
        /* Mischer: im Vordergrund holt er Rueckstand mit 1-ms-Schritten nach (5 ms Ton je 1 ms), im
         * Hintergrund schlaeft er je Block 15,625 ms (Windows-11-Raster) */
        if (t >= next_mix) {
            if (spike_at_s >= 0.0 && t >= spike_at_s && t < spike_at_s + 0.050) {
                next_mix = spike_at_s + 0.050;
            } else {
                ring += BLOCK;
                if (ring > RING_MAX)
                    ring = RING_MAX;
                mix_t += BLOCK / RATE;
                if (bg)
                    next_mix = t + 0.015625;
                else if (mix_t > t)
                    next_mix = mix_t;
                else
                    next_mix = t + 0.001;
                if (ctl && mix_t < t - 0.2) /* Mischer-Grenze 200 ms (audio_mix.c) */
                    mix_t = t;
            }
        }
        /* Geraet verbraucht nach seiner Uhr */
        pad -= RATE * dt * (1.0 + ppm * 1e-6);
        if (pad < 0.0) {
            if (t > 1.0)
                r->dev_under++;
            pad = 0.0;
        }
        /* Ausgabe-Thread: Fuellstand messen, regeln, Geraetepuffer bis 30 ms auffuellen */
        q = ring + pad;
        if (ctl) {
            uint32_t drop = au_lat_step(&c, q, ring, dt);
            if (drop) {
                ring -= drop;
                r->trims++;
            }
            ratio = c.ratio;
            if (fabs(au_lat_ppm(&c)) > r->max_dev_ppm)
                r->max_dev_ppm = fabs(au_lat_ppm(&c));
        }
        {
            double room = DEV_TARGET - pad; /* Geraete-Frames (hier gleiche Rate) */
            double take = room * ratio;     /* Quell-Frames fuer room Geraete-Frames */
            if (room > 0.0) {
                if (take > ring - 2.0)
                    take = ring - 2.0 > 0.0 ? ring - 2.0 : 0.0;
                ring -= take;
                pad += take / ratio;
            }
        }
        q = ring + pad;
        ms = q * 1000.0 / RATE;
        if (t > 1.0 && ms > r->max_q)
            r->max_q = ms;
        if (bg_period_s > 0.0) {
            int was_bg = t - dt >= bg_period_s && ((unsigned)((t - dt) / bg_period_s) & 1u);
            if (was_bg && !bg)
                ret_t = t;
            /* 1 s nach jeder Rueckkehr: muss im Zielband sein (Ziel + Band) */
            if (ret_t >= 0.0 && t - ret_t > 1.0 && t - ret_t < 1.0 + dt * 1.5) {
                if (ms > r->max_after_ret)
                    r->max_after_ret = ms;
                if (ms > (target + RATE * 0.040) * 1000.0 / RATE)
                    r->settle_bad++;
            }
        }
    }
    r->end_q = (ring + pad) * 1000.0 / RATE;
    r->trims = ctl ? c.trims : 0u;
    r->end_ppm = ctl ? au_lat_ppm(&c) : 0.0;
}

int main(void)
{
    res_t a, n;
    const double tgt_ms = (DEV_TARGET + BLOCK) * 1000.0 / RATE, band_ms = 40.0;

    /* 1. Drift -500 ppm, 10 min */
    run(0, -500.0, 600.0, 0.0, -1.0, &a);
    run(1, -500.0, 600.0, 0.0, -1.0, &n);
    printf("Drift -500 ppm, 10 min: Fuellstand Ende alt %.1f ms, neu %.1f ms (Ziel %.1f), neu max %.1f, Faktor max %.0f ppm, "
           "Ruecksetzen %u\n", a.end_q, n.end_q, tgt_ms, n.max_q, n.max_dev_ppm, n.trims);
    CHECK(a.end_q > tgt_ms + 250.0, "alt sollte um ~300 ms wachsen (%.1f)", a.end_q);
    CHECK(fabs(n.end_q - tgt_ms) < 10.0, "neu nicht am Ziel (%.1f)", n.end_q);
    CHECK(n.max_q < tgt_ms + band_ms, "neu verlaesst das Band (%.1f)", n.max_q);
    CHECK(n.max_dev_ppm <= 2000.0 + 1e-6, "Faktor ausserhalb +-0,2 %% (%.0f ppm)", n.max_dev_ppm);

    /* 2. Drift +500 ppm (Geraet schneller) */
    run(0, 500.0, 300.0, 0.0, -1.0, &a);
    run(1, 500.0, 300.0, 0.0, -1.0, &n);
    printf("Drift +500 ppm, 5 min: Geraete-Unterlaeufe alt %u, neu %u; Fuellstand Ende neu %.1f ms\n", a.dev_under,
           n.dev_under, n.end_q);
    CHECK(n.dev_under == 0, "neu: Geraetepuffer laeuft leer (%u)", n.dev_under);
    CHECK(fabs(n.end_q - tgt_ms) < 10.0, "neu nicht am Ziel (%.1f)", n.end_q);

    /* 3. Alt+Tab-Zyklus: 20 x (15 s Hintergrund + 15 s Vordergrund) = 10 min */
    run(0, 0.0, 608.0, 15.0, -1.0, &a);
    run(1, 0.0, 608.0, 15.0, -1.0, &n);
    printf("Alt+Tab 20x15 s: Fuellstand Ende alt %.1f ms (max %.1f), neu %.1f ms (max 1 s nach Rueckkehr %.1f), "
           "Ruecksetzen neu %u, ausserhalb Band %u\n", a.end_q, a.max_q, n.end_q, n.max_after_ret, n.trims,
           n.settle_bad);
    CHECK(a.end_q > 1000.0, "alt sollte nach Alt+Tab weit hinterherlaufen (%.1f)", a.end_q);
    CHECK(n.settle_bad == 0, "neu: %u Rueckkehren nicht binnen 1 s im Zielband", n.settle_bad);
    CHECK(fabs(n.end_q - tgt_ms) < 10.0, "neu nicht am Ziel (%.1f)", n.end_q);
    CHECK(n.trims >= 1, "neu: kein Ruecksetzen trotz Aufholschwall");

    /* 4. Kurzer 50-ms-Haenger + Blockraster: kein Ruecksetzen, Drift baut den Rest ab */
    run(1, 0.0, 60.0, 0.0, 20.0, &n);
    printf("50-ms-Haenger: Ruecksetzen %u, max %.1f ms, Ende %.1f ms\n", n.trims, n.max_q, n.end_q);
    CHECK(n.trims == 0, "50-ms-Schwall darf nicht verwerfen (%u)", n.trims);
    CHECK(fabs(n.end_q - tgt_ms) < 5.0, "nach Haenger nicht zurueck am Ziel (%.1f)", n.end_q);

    /* 5. Ruhiger Lauf */
    run(1, 0.0, 120.0, 0.0, -1.0, &n);
    printf("ruhig: Ruecksetzen %u, Faktor Ende %+.0f ppm, Fuellstand Ende %.1f ms\n", n.trims, n.end_ppm, n.end_q);
    CHECK(n.trims == 0, "ruhig: Ruecksetzen %u", n.trims);
    CHECK(fabs(n.end_ppm) < 100.0, "ruhig: Faktor %.0f ppm", n.end_ppm);

    printf("audio_lat_selftest: %s (%d Fehler)\n", g_fail ? "FEHLER" : "OK", g_fail);
    return g_fail ? 1 : 0;
}
