/* sb_monq_sharp.h - W676 MONQ-SHARP: Regel des Schalters "Sharp monitor image" (cfg monitor_sharp, Experimental,
 * Standard 0) fuer Client (render_monq.c, render_shfx.c, ESC sb_overlay.c, render_selftest) und Launcher (Karte
 * Graphics > Monitor image). Eine Quelle, damit Launcher-Grau, ESC-Grau und Render-Pfad dieselbe Regel nutzen.
 *
 * Nutzerwunsch 1.12.: die Fokus-Unschaerfe des Monitorbilds (Regler world_focus, 100 = Original, Maske der
 * Unschaerfe-RT in der Monitor-Komposition SB bzw. Stufe 1 der LoC-Komposition) fuer alle Stufen herausnehmen;
 * Roehrenmuster, Zeilen und Korn der gewaehlten Stufe bleiben. Der Schalter ueberschreibt nur den wirksamen Wert im
 * Render-Pfad - world_focus des Nutzers bleibt unveraendert (Speichern, Regler, Presets). Presets setzen ihn nicht.
 * Die Stufen 2..4 (+ scharf, + Bildroehre, klare Bildroehre) nehmen die Fokus-Unschaerfe schon beim Start heraus
 * (render_monq.c sb_monq_apply); dort ist der Schalter ohne Wirkung und wird im Launcher/ESC grau gezeigt.
 * Wie alle Monitor-Optionen wirkt er nur mit shading=1 (W121). ASCII only. */
#ifndef SB_MONQ_SHARP_H
#define SB_MONQ_SHARP_H

/* 1 = Stufe q nimmt die Fokus-Unschaerfe selbst heraus (Schalter dort ohne Wirkung, grau) */
static int sb_monq_focus_fixed(int q)
{
    return q >= 2;
}

/* Regler world_focus nach dem Start mit Stufe q (sb_monq_apply): Stufen 2..4 setzen 0, sonst der eigene Wert */
static int sb_monq_stage_focus(int q, int focus)
{
    return sb_monq_focus_fixed(q) ? 0 : focus;
}

/* wirksame Fokus-Unschaerfe im Render-Pfad (0..200 %, 100 = Original): Schalter an -> 0 (scharf), sonst der Regler */
static int sb_monq_focus_eff(int focus, int sharp)
{
    return sharp ? 0 : focus;
}

#endif
