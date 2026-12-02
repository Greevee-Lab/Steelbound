/* audio_lat.c - W630 AUDIO-ALTTAB (GitHub #174): Fuellstand-Regelung der Live-Ausgabe, s. audio_lat.h. */
#include "audio_lat.h"

void au_lat_init(au_lat_t *c, double target, double band, double rate)
{
    c->target = target;
    c->band = band;
    c->hold_s = 0.3;
    c->tau_s = 0.5;
    c->kp = 0.1;
    c->max_dev = 0.002;
    c->keep = 64.0;
    c->rate = rate > 0.0 ? rate : 44100.0;
    c->avg = 0.0;
    c->over_s = 0.0;
    c->ratio = 1.0;
    c->init = 0;
    c->trims = 0;
    c->dropped = 0.0;
    c->max_q = 0.0;
}

uint32_t au_lat_step(au_lat_t *c, double q, double ring, double dt)
{
    double a, dev;
    if (dt < 0.0)
        dt = 0.0;
    if (q < 0.0)
        q = 0.0;
    if (!c->init) {
        c->avg = q;
        c->init = 1;
    }
    if (q > c->max_q)
        c->max_q = q;
    a = c->tau_s > 0.0 ? dt / c->tau_s : 1.0;
    if (a > 1.0)
        a = 1.0;
    c->avg += (q - c->avg) * a;
    /* Ruecksetzen: ununterbrochen ueber dem Band (kurze Schwalle durch Blockraster/Polling bleiben) */
    if (q > c->target + c->band) {
        c->over_s += dt;
        if (c->over_s >= c->hold_s) {
            double drop = q - c->target;
            if (drop > ring - c->keep)
                drop = ring - c->keep;
            c->over_s = 0.0;
            if (drop >= 1.0) {
                c->trims++;
                c->dropped += (double)(uint32_t)drop;
                c->avg = q - (double)(uint32_t)drop;
                c->ratio = 1.0;
                return (uint32_t)drop;
            }
        }
    } else
        c->over_s = 0.0;
    /* Drift: P-Regler auf den geglaetteten Fuellstand */
    dev = c->kp * (c->avg - c->target) / c->rate;
    if (dev > c->max_dev)
        dev = c->max_dev;
    if (dev < -c->max_dev)
        dev = -c->max_dev;
    c->ratio = 1.0 + dev;
    return 0;
}

double au_lat_ppm(const au_lat_t *c)
{
    return (c->ratio - 1.0) * 1e6;
}
