/* bot_math.c - W661 BOT-AI: deterministische Mathematik und Zufall (ohne CRT-Transzendenten).
 *
 * Nur +, -, *, /, sqrt und floor (IEEE-genau, ohne FMA-Zusammenziehen unter /fp:precise). Die UCRT waehlt fuer
 * sin/cos/atan2/exp je nach CPU unterschiedliche Pfade (FMA3) -> auf allen Rechnern andere Bits. Hier: Reduktion
 * nach Cody-Waite und Taylor-Polynome mit fester Gliedzahl. Genauigkeit ~1e-15 (reicht fuer die KI; massgeblich
 * ist die Bitgleichheit, Selbsttest Szenario 8). */
#include "bot_api.h"
#include <math.h>

#define PIO2_HI 1.5707963267341256e+00   /* pi/2 in zwei Teilen (33 Bit + Rest) */
#define PIO2_LO 6.0771005065061922e-11
#define TWOPI   6.28318530717958647692
#define LN2_HI  6.93147180369123816490e-01
#define LN2_LO  1.90821492927058770002e-10

static double sin_poly(double r)
{
    double r2 = r * r;
    double p = -1.0 / 1307674368000.0;
    p = 1.0 / 6227020800.0 + r2 * p;
    p = -1.0 / 39916800.0 + r2 * p;
    p = 1.0 / 362880.0 + r2 * p;
    p = -1.0 / 5040.0 + r2 * p;
    p = 1.0 / 120.0 + r2 * p;
    p = -1.0 / 6.0 + r2 * p;
    return r + r * r2 * p;
}

static double cos_poly(double r)
{
    double r2 = r * r;
    double p = 1.0 / 20922789888000.0;
    p = -1.0 / 87178291200.0 + r2 * p;
    p = 1.0 / 479001600.0 + r2 * p;
    p = -1.0 / 3628800.0 + r2 * p;
    p = 1.0 / 40320.0 + r2 * p;
    p = -1.0 / 720.0 + r2 * p;
    p = 1.0 / 24.0 + r2 * p;
    p = -0.5 + r2 * p;
    return 1.0 + r2 * p;
}

/* x -> r in [-pi/4, pi/4], Quadrant q (0..3) */
static double reduce(double x, int *q)
{
    double k = floor(x * (1.0 / 1.57079632679489661923) + 0.5);
    double r = (x - k * PIO2_HI) - k * PIO2_LO;
    long long kk = (long long)k;
    *q = (int)(kk & 3);
    return r;
}

double bot_sin(double x)
{
    int q;
    double r;
    if (x != x) return x;
    if (x > 1e6 || x < -1e6) x = x - TWOPI * floor(x / TWOPI);
    r = reduce(x, &q);
    switch (q) {
    case 0: return sin_poly(r);
    case 1: return cos_poly(r);
    case 2: return -sin_poly(r);
    default: return -cos_poly(r);
    }
}

double bot_cos(double x)
{
    int q;
    double r;
    if (x != x) return x;
    if (x > 1e6 || x < -1e6) x = x - TWOPI * floor(x / TWOPI);
    r = reduce(x, &q);
    switch (q) {
    case 0: return cos_poly(r);
    case 1: return -sin_poly(r);
    case 2: return -cos_poly(r);
    default: return sin_poly(r);
    }
}

/* atan fuer |t| <= tan(pi/12) ~ 0.268: Reihe bis t^29 */
static double atan_small(double t)
{
    double t2 = t * t;
    double p = 1.0 / 29.0;
    p = 1.0 / 27.0 - t2 * p;
    p = 1.0 / 25.0 - t2 * p;
    p = 1.0 / 23.0 - t2 * p;
    p = 1.0 / 21.0 - t2 * p;
    p = 1.0 / 19.0 - t2 * p;
    p = 1.0 / 17.0 - t2 * p;
    p = 1.0 / 15.0 - t2 * p;
    p = 1.0 / 13.0 - t2 * p;
    p = 1.0 / 11.0 - t2 * p;
    p = 1.0 / 9.0 - t2 * p;
    p = 1.0 / 7.0 - t2 * p;
    p = 1.0 / 5.0 - t2 * p;
    p = 1.0 / 3.0 - t2 * p;
    return t - t * t2 * p;
}

double bot_atan(double x)
{
    const double SQ3 = 1.73205080756887729353;
    const double TAN15 = 0.26794919243112270647;
    double s = 1.0, r = 0.0;
    int inv = 0;
    if (x != x) return x;
    if (x < 0.0) { s = -1.0; x = -x; }
    if (x > 1.0) { x = 1.0 / x; inv = 1; }
    if (x > TAN15) r = (BOT_PI / 6.0) + atan_small((x * SQ3 - 1.0) / (x + SQ3));
    else r = atan_small(x);
    if (inv) r = (BOT_PI / 2.0) - r;
    return s * r;
}

double bot_atan2(double y, double x)
{
    if (x > 0.0) return bot_atan(y / x);
    if (x < 0.0) {
        if (y >= 0.0) return bot_atan(y / x) + BOT_PI;
        return bot_atan(y / x) - BOT_PI;
    }
    if (y > 0.0) return BOT_PI / 2.0;
    if (y < 0.0) return -BOT_PI / 2.0;
    return 0.0;
}

double bot_asin(double x)
{
    if (x >= 1.0) return BOT_PI / 2.0;
    if (x <= -1.0) return -BOT_PI / 2.0;
    return bot_atan2(x, sqrt(1.0 - x * x));
}

double bot_exp(double x)
{
    double k, r, p;
    long long kk;
    union { double d; uint64_t u; } sc;
    if (x != x) return x;
    if (x > 700.0) x = 700.0;
    if (x < -700.0) return 0.0;
    k = floor(x * 1.44269504088896340736 + 0.5);
    r = (x - k * LN2_HI) - k * LN2_LO;
    p = 1.0 / 6227020800.0;
    p = 1.0 / 479001600.0 + r * p;
    p = 1.0 / 39916800.0 + r * p;
    p = 1.0 / 3628800.0 + r * p;
    p = 1.0 / 362880.0 + r * p;
    p = 1.0 / 40320.0 + r * p;
    p = 1.0 / 5040.0 + r * p;
    p = 1.0 / 720.0 + r * p;
    p = 1.0 / 120.0 + r * p;
    p = 1.0 / 24.0 + r * p;
    p = 1.0 / 6.0 + r * p;
    p = 0.5 + r * p;
    p = 1.0 + r * p;
    p = 1.0 + r * p;
    kk = (long long)k;
    sc.u = (uint64_t)(kk + 1023) << 52;   /* 2^k, k in [-1010, 1010] */
    return p * sc.d;
}

double bot_wrap(double a)
{
    if (a != a) return 0.0;
    if (a > BOT_PI || a <= -BOT_PI) {
        a -= TWOPI * floor((a + BOT_PI) / TWOPI);
        if (a <= -BOT_PI) a += TWOPI;
        if (a > BOT_PI) a -= TWOPI;
    }
    return a;
}

double bot_hypot2(double x, double z) { return sqrt(x * x + z * z); }

static uint32_t fmix32(uint32_t h)
{
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    h ^= h >> 16;
    return h;
}

uint32_t bot_rand(uint32_t seed, int64_t tick, int platz, uint32_t zweck)
{
    uint64_t t = (uint64_t)tick;
    uint32_t h = fmix32(seed ^ 0x9E3779B9u);
    h = fmix32(h ^ (uint32_t)t);
    h = fmix32(h ^ (uint32_t)(t >> 32) ^ 0x7F4A7C15u);
    h = fmix32(h ^ ((uint32_t)platz * 0x27D4EB2Fu));
    h = fmix32(h ^ (zweck * 0x165667B1u));
    return h;
}

double bot_rand01(uint32_t seed, int64_t tick, int platz, uint32_t zweck)
{
    return (double)(bot_rand(seed, tick, platz, zweck) >> 8) * (1.0 / 16777216.0);
}

/* ------------------------------------------------------------------ Eingabesatz */
const int bot_switch_bits[5] = { BOT_BTN_FILTER, BOT_BTN_OXYGEN, BOT_BTN_FUEL, BOT_BTN_BUFFER, BOT_BTN_VTLOC };

void bot_cmd_clear(bot_cmd *c)
{
    int i;
    for (i = 0; i < 14; i++) c->b[i] = 0;
    c->b[8] = 1; /* Gang N */
}
void bot_cmd_set_button(bot_cmd *c, int bit, int on)
{
    if (bit < 0 || bit >= 40) return;
    if (on) c->b[bit >> 3] |= (uint8_t)(1u << (bit & 7));
    else c->b[bit >> 3] &= (uint8_t)~(1u << (bit & 7));
}
int bot_cmd_button(const bot_cmd *c, int bit)
{
    if (bit < 0 || bit >= 40) return 0;
    return (c->b[bit >> 3] >> (bit & 7)) & 1;
}
static uint8_t clampu8(int v) { return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v)); }
static uint8_t clamps8(int v) { return (uint8_t)(int8_t)(v < -127 ? -127 : (v > 127 ? 127 : v)); }
void bot_cmd_set_pedals(bot_cmd *c, int left, int mid, int right)
{
    c->b[5] = clampu8(left);
    c->b[6] = clampu8(mid);
    c->b[7] = clampu8(right);
}
void bot_cmd_set_gear(bot_cmd *c, int gear)
{
    if (gear < -1) gear = -1;
    if (gear > 5) gear = 5;
    c->b[8] = (uint8_t)((c->b[8] & 0xF0u) | (uint8_t)(gear + 1));
}
int bot_cmd_gear(const bot_cmd *c) { return (int)(c->b[8] & 0x0Fu) - 1; }
void bot_cmd_set_tuner(bot_cmd *c, int raste) { c->b[8] = (uint8_t)((c->b[8] & 0x0Fu) | (uint8_t)((raste & 15) << 4)); }
void bot_cmd_set_turn(bot_cmd *c, int v) { c->b[9] = clamps8(v); }
void bot_cmd_set_aim(bot_cmd *c, int x, int y)
{
    c->b[10] = clamps8(x);
    c->b[11] = clamps8(y);
}
uint32_t bot_cmd_hash(uint32_t h, const bot_cmd *c)
{
    int i;
    if (h == 0) h = 2166136261u;
    for (i = 0; i < 14; i++) {
        h ^= c->b[i];
        h *= 16777619u;
    }
    return h;
}
