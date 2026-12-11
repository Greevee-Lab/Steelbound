/* loc_proj.h - W762 PROJ-INTERP: Geschossliste des Spiels je Tick fuer die Darstellung (nur LoC, nur lesen).
 *
 * Spiel-Thread (loc_smooth_anchor_tick, Lockstep, vor dem Feld-Warten - Weltanker W643): loc_proj_tick liest die
 * Geschossliste (Kopf [0x6D0CD8], naechster Eintrag +0x1B4; Felder siehe docs/loc/LOC_BOT_AI.md 12.1) und veroeffentlicht je
 * aktivem Eintrag die Lage dieses Ticks (+0xB0) und die des Vorticks (+0x80, Abstand genau ein Tick). Der Render-Thread
 * zeichnet diesen Stand waehrend des Wartens (W376) und holt ihn am Swap (loc_proj_peek).
 *
 * Kennung eines Geschosses ueber zwei Ticks (nur lokal, nur Darstellung): derselbe Eintrag (Adresse) UND Lage des Vorticks
 * laut Spiel (+0x80 in Tick N) gleich der Lage, die derselbe Eintrag in Tick N-1 trug (+0xB0) - ein wiederbelegter Eintrag
 * (Einschlag und neuer Abschuss im selben Tick) besteht diese Pruefung nicht. Rollback (loc_smooth_tick) veroeffentlicht keinen
 * Stand: dort bleibt die Bild-Zuordnung wie bisher (Nutzerentscheid 7.12.: nur Lockstep).
 * Die Simulation bleibt unberuehrt (nur lesen, kein Schreiben in den Gastspeicher). */
#pragma once
#include <stdint.h>

#define LP_MAX 128 /* Eintraege je Tick (Spiel: Pools mit 60-200 Plaetzen; mehr -> Rest ohne Kennung) */

typedef struct {
    uint32_t ent;   /* Adresse des Eintrags (lokal) */
    uint32_t fl;    /* +4 Flags (Bit 0 aktiv, 0x2000 kosmetisch) */
    uint16_t art;   /* +8 Art (0 Hauptwaffe, 1 Nebenwaffe, sonst kosmetisch) */
    uint16_t wid;   /* +0xE Waffe */
    float p[3];     /* +0xB0 Lage dieses Ticks (Spieleinheiten = Weltraum der Zeichenmatrizen) */
    float q[3];     /* +0x80 Lage des Vorticks */
} loc_proj_ent_t;

typedef struct {
    uint32_t seq;   /* je Veroeffentlichung (0 = nie) */
    uint32_t gtick; /* Spieltick */
    int n;          /* gueltige Eintraege */
    int trunc;      /* Liste laenger als LP_MAX bzw. Kette unterbrochen */
    loc_proj_ent_t e[LP_MAX];
} loc_proj_pub_t;

void loc_proj_tick(uint32_t gtick);      /* Spiel-Thread */
int loc_proj_peek(loc_proj_pub_t *out);  /* Render-Thread: juengster Stand, 1 = vorhanden */
