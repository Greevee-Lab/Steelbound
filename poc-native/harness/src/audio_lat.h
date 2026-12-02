/* audio_lat.h - W630 AUDIO-ALTTAB (GitHub #174): Fuellstand-Regelung der Live-Ausgabe.
 *
 * Die Live-Ausgabe (audio_mix.c) hat zwei Uhren: Der Mischer schreibt Bloecke nach der QPC-Uhr in den
 * Ausgabe-Ring, der Ausgabe-Thread entnimmt nach der Geraeteuhr. Bisher gab es keine Rueckregelung: der
 * Ring verwarf erst bei 4 s Inhalt; was einmal zu viel drin war (Aufholschwall des Mischers nach einem
 * Haenger, Uhrendrift), blieb fuer immer als Verzoegerung. Dieser Regler haelt den Gesamt-Fuellstand
 * (Ring + Geraetepuffer, in Mischer-Frames) im Zielband:
 *  - Drift: Verbrauchsfaktor ratio = 1 + kp * Abweichung (geglaettet), begrenzt auf +-max_dev
 *    (Standard 0,2 %, nicht hoerbar); gleicht Uhrendrift dauerhaft aus.
 *  - Ruecksetzen: liegt der Fuellstand laenger als hold_s ununterbrochen mehr als band ueber dem Ziel,
 *    werden die ueberzaehligen (aeltesten) Ring-Frames verworfen -> Ziel-Latenz sofort wieder.
 * Reine Rechenfunktionen ohne Windows-Aufrufe (Selbsttest tests/audio_lat_selftest.c). */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct au_lat {
    /* Parameter: Frames in Mischer-Rate bzw. Sekunden */
    double target;  /* Ziel-Fuellstand (Ring + Geraetepuffer) */
    double band;    /* Toleranz ueber dem Ziel; darueber anhaltend -> Ruecksetzen */
    double hold_s;  /* so lange ununterbrochen ueber dem Band, bevor verworfen wird */
    double tau_s;   /* Glaettung fuer die Drift-Regelung */
    double kp;      /* relative Schrittanpassung je Sekunde Abweichung */
    double max_dev; /* Grenze der Schrittanpassung (relativ) */
    double keep;    /* so viele Ring-Frames bleiben beim Verwerfen mindestens stehen */
    double rate;    /* Mischer-Rate (Frames/s) */
    /* Zustand */
    double avg;
    double over_s;
    double ratio; /* Verbrauchsfaktor (> 1 = Ausgabe entnimmt schneller) */
    int init;
    /* Zaehler (Diagnose) */
    unsigned trims;
    double dropped; /* verworfene Frames gesamt */
    double max_q;   /* hoechster Fuellstand seit Start */
} au_lat_t;

/* Standardwerte: target/band in Frames, rate = Mischer-Rate. */
void au_lat_init(au_lat_t *c, double target, double band, double rate);
/* Ein Regelschritt. q = aktueller Gesamt-Fuellstand (Frames), ring = davon im Ring (verwerfbar),
 * dt = Sekunden seit dem letzten Schritt. Rueckgabe: jetzt zu verwerfende Ring-Frames (0 = keine);
 * c->ratio ist danach der Verbrauchsfaktor. */
uint32_t au_lat_step(au_lat_t *c, double q, double ring, double dt);
/* Drift-Anteil in ppm (aus c->ratio), fuer Log/F11. */
double au_lat_ppm(const au_lat_t *c);

#ifdef __cplusplus
}
#endif
