/* ctrl_light.h - W789 CTRL-LIGHT-OVERLAY (GitHub #244): unten mittig im Cockpit zeigen, welche Controller-Taste das
 * Spiel als Aufforderung leuchten laesst (Brand -> Extinguisher, Rakete -> Chaff, ...), und die Taste, die der Spieler
 * dafuer belegt hat (zuletzt benutztes Geraet). Schalter [overlay] ctrl_light_overlay (Standard 0 = aus).
 * Kern (Lampentabelle, Filter, Vorrang, Entprellen, Tastentext, Platz): ctrl_light_core.h.
 * Nur Anzeige: liest den LED-Stand des Spiels (Modus-Tabelle + Feedback-Puffer), keine Eingaben, kein Spielzustand. */
#pragma once
#include "input_map.h"

struct ID3D11RenderTargetView;

/* Spiel-Thread: Profil fuer die Tastennamen (einmal nach dem Laden, wie die Replay-Bedienhilfe). */
void ctl_set_profile(const imap_profile_t *prof);
/* Geraeteklasse der zuletzt benutzten Eingabe (CL_DEV_*; nur die Klasse, nie Tasten oder Werte). Aus jedem Thread. */
void ctl_note_dev(int dev);
/* Spiel-Thread je Poll: Aktivitaet von Pad/Joystick aus dem Snapshot (nur Vergleich mit dem vorigen Poll). */
void ctl_note_snap(const imap_snap_t *snap);
/* Spiel-Thread: Tasten des Original-Controllers (Vergleich mit dem vorigen Poll). */
void ctl_note_sbc(const uint16_t buttons[3]);

/* Render-Thread (unter ctx_lock): Messpunkt + Schritt, 1 = zeichnen. */
int ctl_visible(void);
void ctl_draw(struct ID3D11RenderTargetView *rtv, int save);
void ctl_restore(void);
/* TEST (ctrl_light_test): 1 = jetzt ein Bild aufnehmen (Name in name). */
int ctl_shot_due(char *name, unsigned cap);
