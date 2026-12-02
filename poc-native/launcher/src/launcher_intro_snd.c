/* launcher_intro_snd.c - W648 INTRO-PLUS: Startsound der Launcher-Startanimation.
 *
 * Nutzer 1.12.: "kannst du auch einen Startsound, wenn die 1,5-Sekunden-Animation kommt, abspielen?"
 * Der Ton wird bei jedem Start zur Laufzeit synthetisiert (keine Spieltoene, keine Dateien, keine fremden Daten) und
 * folgt dem Ablauf der Hauptanimation (echte Zeit, Beginn = Ende des Vorspanns):
 *   0..0,62 s   tiefes Hochfahren: Grundton 42 -> 96 Hz mit Obertoenen und leichter Schwebung, dazu ein leises
 *               Servo-Singen (260 -> 820 Hz), beides schwillt an (Aufbau, Wortmarke, Naht leuchtet auf)
 *   0,60 s      Hochfahren endet (das metallische Einrasten ist seit 1.12. entfernt, Nutzer: "Topfschlag")
 *   0,66..1,3   Schotttueren fahren auf: Band-Rauschen und tiefes Rumpeln, Lautstaerke folgt der Tuergeschwindigkeit
 *   1,30 s      weicher Anschlag der Tueren, Ausklang bis INTRO_SND_MS (vor dem Ende der Animation)
 * Leise: Spitzenpegel INTRO_SND_PEAK (~ -16 dBFS, Spiel-Mischungen liegen nahe 0 dBFS), 22,05 kHz mono 16 bit.
 * Wiedergabe ueber die Windows-Standardausgabe: PlaySound aus dem Speicher, asynchron (winmm, Teil von Windows);
 * Ueberspringen beendet den Ton sofort (PlaySound(NULL)); endet die Animation von selbst, klingt er aus (er ist
 * kuerzer als die Animation). Aus: Schalter "Start sound" (Interface), --no-intro,
 * SB_NO_INTRO=1, Windows-Animationseffekte aus, Shots und Selbsttest (dort nur simuliert, nie hoerbar). */
#include "launcher_gui_int.h"
#include <mmsystem.h>
#include <math.h>

int g_start_sound = 1;
int g_intro_snd_test = -1;

/* Ton im festen Puffer (64 KB): PlaySound liest ihn asynchron, auch nach dem natuerlichen Ende der Animation noch
 * bis zum Ausklang - der Puffer lebt deshalb so lange wie der Launcher (keine Freigabe waehrend der Wiedergabe). */
#define SND_N (INTRO_SND_RATE * INTRO_SND_MS / 1000)
static unsigned char s_wav[44 + SND_N * 2];
static size_t s_wav_len; /* 0 = noch nicht erzeugt */
static int s_on;   /* Wiedergabe gestartet und nicht beendet */
static int s_dry;  /* Testbetrieb: Wiedergabe nur simuliert */
static ULONGLONG s_t0;

#define SND_PI 3.14159265358979323846
#define SND_T_LATCH 0.60 /* Einrasten (Naht leuchtet auf, Tueren beginnen bei 0,66 s) */
#define SND_T_DOOR0 0.66 /* Tueren: Beginn/Ende wie intro_door_gap (Entwurf 220..500 -> echt 0,66..1,5 s) */
#define SND_T_DOOR1 1.50
#define SND_T_STOP 1.30  /* weicher Anschlag (Tueren fast ganz offen) */

/* ------------------------------------------------------------------ */
/* Synthese                                                            */
/* ------------------------------------------------------------------ */
static double s01(double u) /* weich 0..1 */
{
    u = u < 0.0 ? 0.0 : (u > 1.0 ? 1.0 : u);
    return u * u * (3.0 - 2.0 * u);
}

static double dec(double dt, double tau) /* Abklingen ab dt = 0 */
{
    return dt < 0.0 ? 0.0 : exp(-dt / tau);
}

static double noise(uint32_t *st) /* gleichverteilt -1..1, feste Folge (gleicher Ton bei jedem Start) */
{
    *st = *st * 1664525u + 1013904223u;
    return (double)(*st >> 8) / 8388608.0 - 1.0;
}

static double harm(double ph) /* Grundton mit Obertoenen (Maschinenklang) */
{
    return sin(ph) + 0.50 * sin(2.0 * ph) + 0.30 * sin(3.0 * ph) + 0.12 * sin(5.0 * ph);
}

static void le16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v & 255);
    p[1] = (unsigned char)((v >> 8) & 255);
}

static void le32(unsigned char *p, unsigned long v)
{
    le16(p, (unsigned)(v & 0xFFFF));
    le16(p + 2, (unsigned)((v >> 16) & 0xFFFF));
}

int intro_snd_make(unsigned char **wav, size_t *len)
{
    const int n = SND_N, fin = INTRO_SND_RATE * 4 / 1000,
              fout = INTRO_SND_RATE * 40 / 1000;
    const double dt = 1.0 / INTRO_SND_RATE;
    const double a_hi = 1.0 - exp(-2.0 * SND_PI * 900.0 / INTRO_SND_RATE), a_lo = 1.0 - exp(-2.0 * SND_PI * 160.0 / INTRO_SND_RATE);
    double *f, peak = 0.0, ph1 = 0.0, ph2 = 0.0, phw = 0.0, phr = 0.0, lp0 = 0.0, lp1 = 0.0, lp2 = 0.0, g;
    uint32_t st = 0x648u;
    unsigned char *b;
    size_t bytes = (size_t)n * 2;
    int i;
    if (!wav || !len) {
        return 1;
    }
    *wav = NULL;
    *len = 0;
    f = (double *)malloc((size_t)n * sizeof *f);
    b = (unsigned char *)malloc(44 + bytes);
    if (!f || !b) {
        free(f);
        free(b);
        return 1;
    }
    for (i = 0; i < n; i++) {
        double t = i * dt, v = 0.0, fh, a, w, u, spd;
        /* Hochfahren: Grundton steigt exponentiell, faellt nach dem Einrasten etwas ab */
        fh = 42.0 * pow(96.0 / 42.0, t < 0.62 ? t / 0.62 : 1.0) - 20.0 * s01((t - SND_T_DOOR0) / 0.70);
        ph1 += 2.0 * SND_PI * fh * dt;
        ph2 += 2.0 * SND_PI * fh * 1.012 * dt; /* Schwebung */
        a = t < SND_T_LATCH + 0.02 ? pow(s01(t / 0.58), 1.5) : 0.45 + 0.55 * dec(t - (SND_T_LATCH + 0.02), 0.12);
        a *= 1.0 - s01((t - 1.05) / 0.35);
        v += 0.55 * a * (harm(ph1) + 0.45 * harm(ph2)) / 1.45;
        /* Servo-Singen beim Aufladen, bricht beim Einrasten ab */
        if (t > 0.12 && t < SND_T_LATCH + 0.04) {
            double fw = 260.0 * pow(820.0 / 260.0, s01((t - 0.12) / 0.48));
            phw += 2.0 * SND_PI * fw * dt;
            w = s01((t - 0.12) / 0.40) * (1.0 - s01((t - (SND_T_LATCH - 0.04)) / 0.06));
            v += 0.10 * w * (sin(phw) + 0.30 * sin(2.0 * phw));
        }
        /* Nutzer 1.12.: kein metallisches Einrasten mehr ("klingt wie ein Topfschlag") - nur Hochfahren und Woosh */
        /* Tueren: Band-Rauschen (zweifach Tiefpass 900 Hz minus Tiefpass 160 Hz, dumpf statt Zischen) + Rumpeln, nach Tuergeschwindigkeit */
        {
            double nz = noise(&st);
            lp0 += a_hi * (nz - lp0);
            lp1 += a_hi * (lp0 - lp1);
            lp2 += a_lo * (nz - lp2);
        }
        if (t >= SND_T_DOOR0 && t < SND_T_DOOR1) {
            u = (t - SND_T_DOOR0) / (SND_T_DOOR1 - SND_T_DOOR0);
            spd = u < 0.5 ? 4.0 * u * u : 4.0 * (1.0 - u) * (1.0 - u); /* Ableitung von e_io, auf 1 normiert */
            phr += 2.0 * SND_PI * 58.0 * dt;
            v += 0.45 * spd * ((lp1 - lp2) * 2.4 + 0.35 * sin(phr));
        }
        /* weicher Anschlag der Tueren */
        {
            double d = t - SND_T_STOP;
            if (d >= 0.0) {
                v += 0.50 * (sin(2.0 * SND_PI * 92.0 * d) * dec(d, 0.070) + 0.40 * sin(2.0 * SND_PI * 236.0 * d) * dec(d, 0.040) +
                             0.30 * noise(&st) * dec(d, 0.004));
            }
        }
        /* Ein- und Ausblenden (kein Knacken) */
        if (i < fin) {
            v *= (double)i / fin;
        }
        if (i >= n - fout) {
            v *= 0.5 + 0.5 * cos(SND_PI * (double)(i - (n - fout)) / fout);
        }
        f[i] = v;
        if (fabs(v) > peak) {
            peak = fabs(v);
        }
    }
    g = peak > 0.0 ? INTRO_SND_PEAK * 32767.0 / peak : 0.0;
    memcpy(b, "RIFF", 4);
    le32(b + 4, (unsigned long)(36 + bytes));
    memcpy(b + 8, "WAVEfmt ", 8);
    le32(b + 16, 16);
    le16(b + 20, 1); /* PCM */
    le16(b + 22, 1); /* mono */
    le32(b + 24, INTRO_SND_RATE);
    le32(b + 28, INTRO_SND_RATE * 2);
    le16(b + 32, 2);
    le16(b + 34, 16);
    memcpy(b + 36, "data", 4);
    le32(b + 40, (unsigned long)bytes);
    for (i = 0; i < n; i++) {
        long s = (long)floor(f[i] * g + 0.5);
        s = s > 32767 ? 32767 : (s < -32768 ? -32768 : s);
        le16(b + 44 + (size_t)i * 2, (unsigned)(s & 0xFFFF));
    }
    free(f);
    *wav = b;
    *len = 44 + bytes;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Wiedergabe                                                          */
/* ------------------------------------------------------------------ */
int intro_snd_wanted(void)
{
    if (!g_start_sound || !intro_wanted()) { /* Schalter, --no-intro, SB_NO_INTRO, Animationen aus, Shots */
        return 0;
    }
    if (g_intro_snd_test >= 0) {
        return g_intro_snd_test; /* Selbsttest: gewuenscht erzwungen, Wiedergabe nur simuliert */
    }
    return !g_in_gui_selftest;
}

int intro_snd_prepare(void)
{
    unsigned char *w = NULL;
    size_t n = 0;
    s_dry = g_intro_snd_test >= 0;
    if (s_wav_len) {
        return 1;
    }
    if (intro_snd_make(&w, &n) != 0 || n != sizeof s_wav) {
        free(w);
        return 0;
    }
    memcpy(s_wav, w, n);
    free(w);
    s_wav_len = n;
    return 1;
}

void intro_snd_start(void)
{
    if (!s_wav_len || s_on) {
        return;
    }
    s_t0 = GetTickCount64();
    if (s_dry) {
        s_on = 1; /* Testbetrieb: nie hoerbar */
        return;
    }
    s_on = PlaySoundW((LPCWSTR)s_wav, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT) ? 1 : 0;
}

void intro_snd_stop(void)
{
    if (s_on && !s_dry) {
        PlaySoundW(NULL, NULL, 0); /* beendet die eigene Wiedergabe sofort */
    }
    s_on = 0;
}

int intro_snd_playing(void)
{
    return s_on && GetTickCount64() - s_t0 < (ULONGLONG)INTRO_SND_MS + 100;
}

int intro_snd_write(const char *path)
{
    unsigned char *w = NULL;
    size_t n = 0;
    FILE *fp = NULL;
    int rc = 1;
    if (!path || !*path || intro_snd_make(&w, &n) != 0) {
        return 1;
    }
    if (u8_fopen_s(&fp, path, "wb") == 0 && fp) {
        rc = fwrite(w, 1, n, fp) == n ? 0 : 1;
        fclose(fp);
    }
    free(w);
    return rc;
}

int gui_intro_wav(const char *path) /* launcher_app.h: --intro-wav (Entwickler-Build) */
{
    return intro_snd_write(path);
}
