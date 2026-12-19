/* loc_smooth.h - W643 (#177) Lockstep-Weltanker: simulierte Lage je VT eines Spielticks fuer die HUD-Marken (W394
 * li_hud_plain) beim Sicht-Vorgriff (W613), dazu Geschossliste des Ticks (W762 loc_proj_tick).
 *
 * Spiel-Thread (loc_lshook.c, vor dem Feld-Warten): loc_smooth_anchor_tick veroeffentlicht Lage + Gier je VT (kein
 * Versatz). Render-Thread: loc_smooth_peek liest den juengsten Stand ohne Sperre (render_pace.h). Die Simulation bleibt
 * unberuehrt. W887: die frueheren Teile fuer Rollback (W385 Glaettung, W387 Gegner verzoegert, W390 eigene Vorhersage)
 * sind ausgebaut (docs/ROLLBACK_ARCHIV.md); der Modulname blieb. Keine Eingaben im Log. */
#pragma once
#include <stdint.h>

#define LS_MAXV 10 /* VT-Objekte = Spielerplaetze */

typedef struct {
    uint32_t seq;   /* je Veroeffentlichung (0 = nie) */
    uint32_t gtick; /* Spieltick */
    int own;        /* eigener Spielerindex (-1 unbekannt) */
    struct {
        int ok;     /* VT gelesen */
        float p[3]; /* simulierte Lage dieses Ticks */
        float yaw;
    } v[LS_MAXV];
} loc_smooth_pub_t;

/* Lockstep-Tick (vor dem Feld-Warten): Lage je VT veroeffentlichen. */
void loc_smooth_anchor_tick(uint32_t gtick);
/* Neue Mission (ab der zweiten im Prozess): leeren Stand veroeffentlichen, bis der erste Tick neue Anker liefert. */
void loc_smooth_anchor_reset(void);
/* Render-Seite: juengsten Stand kopieren (0 = nichts veroeffentlicht). */
int loc_smooth_peek(loc_smooth_pub_t *out);
