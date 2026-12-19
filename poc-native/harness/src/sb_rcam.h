/* sb_rcam.h - W882 REPLAY-KAMERA (Experimental): freie Live-Kamera in Spiel-Replays von SB1 und Line of Contact.
 *
 * Weg (RE, report W882 / BERICHT_M2 §W882): die ECHTE Spielkamera der Wiedergabe wird je Bild uebersteuert, das Spiel
 * zeichnet, projiziert und cullt selbst aus der neuen Sicht (kein Neuzeichnen aufgezeichneter Draws wie im Fotomodus):
 *  - SB1: FUN_00037290 baut im Aussenkamera-Zweig der Wiedergabe ([0x3B8CF4] >= 2) Sicht [0x357E20] (LookAtLH) und
 *    Projektion [0x357870] (PerspectiveFovLH, Aufruf @0x420F7). Der Aufruf wird umgelenkt: Original, danach Sicht und
 *    Projektion aus der eigenen Pose. Die Wiedergabe-Ansicht steht waehrend der freien Kamera auf 3 (Aussenkamera,
 *    ohne Cockpit), beim Ausschalten wieder auf dem gemerkten Wert.
 *  - LoC: FUN_00045AC0 baut Sicht/Projektion und das Sichtfenster der Karte aus Ort [0x307348 + P*12], Gier
 *    [0x306AC0], Nick [0x307254], Rollen [0x307018] und Zoom [0x307284]. Beide Aufrufe im Takt (0x2F16F Replay-Zweig,
 *    0x2F210 Simulation) werden umgelenkt: Pose schreiben, Original, Zoom zurueck. Der Viewer steht dabei auf der
 *    spieleigenen freien Kamera (Kamera-Abstand 0x10, ohne Cockpit).
 * Nur waehrend einer Spiel-Wiedergabe (SB: [0x3B8CC0]/[0x3B8CDC] wie W299; LoC: Viewer-Modus 2, keine Titel-Demo
 * ausser TEST), nie im Match. Schreibt nur Kameragroessen der Darstellung, nichts an Simulation oder Netz.
 * replay_freecam=0: keine Haken, keine Aktionen -> bitgleich zum Stand vor W882. */
#pragma once
#include <stdint.h>
#include "input_map.h"

void sb_rcam_init(void);       /* nach Profil-Erkennung (SB: xdk_hooks, LoC: loc_boot); setzt die Haken bei replay_freecam=1 */
int sb_rcam_active(void);      /* 1 = freie Kamera laeuft */

/* Eingabe-Hook (Spiel-Thread, nach imap_profile_apply): Aktionen auswerten. 1 = freie Kamera aktiv -> der Aufrufer
 * ersetzt den Controller-Block durch den neutralen Block (Spiel bekommt keine Fahr-/Menue-Eingaben). */
int sb_rcam_input(const imap_profile_t *prof, const imap_snap_t *snap);
/* Spiel-Thread je Bild (SB: Swap, LoC: loc_render): Replay-Ende, Ansicht halten, TEST-Folge. */
void sb_rcam_frame(unsigned f);
/* TEST: 1 = jetzt ein Bild aufnehmen (Name in name). Render-Thread. */
int sb_rcam_shot_due(char *name, unsigned cap);

/* Tiefenschaerfe der freien Kamera (Render-Thread): Modus 0 aus / 1 fest / 2 Auto-Fokus, Schaerfeebene und Projektion. */
typedef struct {
    int mode;
    float focus;      /* Spiel-Einheiten */
    float strength;   /* 0..1 */
    float zn, zf;     /* Projektion der freien Kamera (Tiefe linearisieren) */
    float fovy;       /* rad */
} sb_rcam_dof_t;
int sb_rcam_dof(sb_rcam_dof_t *o); /* 1 = Tiefenschaerfe jetzt anwenden */
/* Auto-Fokus: gemessene Blicktiefe der Bildmitte (Render-Thread nach dem Pass, Spiel-Einheiten). */
void sb_rcam_dof_autofocus(float depth);

/* Bedienhilfe: Zeilen fuer das Replay-Panel (loc_replayctl.c). 0 = freie Kamera aus. */
int sb_rcam_help_rows(const imap_profile_t *p, wchar_t (*row)[112], unsigned *col, int cap, int help);
