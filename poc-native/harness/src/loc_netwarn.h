/* loc_netwarn.h - W726 NET-INDICATOR: Netz-Hinweis im Spiel (wer stoert das Spiel und warum).
 *
 * Sichtbar nur, wenn das Spiel spuerbar betroffen ist (Regeln, Schwellen und Zuordnung: loc_netwarn_rule.h), auch ohne
 * offenes F2/F3: kleine Leiste mit Netz-Symbol und hoechstens 3 Zeilen ("<Pilot>: slowing the match", "Your connection:
 * packet loss (6 %)", "<Pilot>: connection lost - waiting (12 s)", ...). Ersetzt den W519-Toast "Waiting for ..." (eine
 * Stelle, keine Doppelanzeige).
 *
 * Aufbau (Vorlage fuer das spaetere allgemeine Hinweis-System, GitHub #226):
 *  - Quelle: Regeln liefern Meldungen (lnw_msg: Art, wer, Wert, Vorrang, Deckung) - loc_netwarn_rule.c.
 *  - Text: je Meldung eine Zeile mit Farbe und Symbolstufe (Spiel-Thread, lnw_line).
 *  - Platz (getrennt von den Netzregeln, nw_place): im Match oben mittig im Spielbild (nie im schwarzen Rand, frei von
 *    Zielkreuz/Hauptmonitor), in Lobby/Menues unten rechts ueber allem, was dort schon angemeldet ist (Lobby-Infopanel
 *    W453, Wasserzeichen) - Belegungsplan ovs_layout_*, keine Pixelwerte je Bildschirm.
 * Nur Anzeige: kein Einfluss auf Spielzustand, Lockstep, Rollback oder Determinismus. Schalter loc_net_warn (Standard 1,
 * Launcher und ESC-Menue Settings > General); aus = nur noch "Verbindung weg - warte" (W519). F2/F3 bleiben unabhaengig.
 * Log LOCNETWARN nur bei Aenderung, nur Arten/Zahlen (keine Namen). */
#pragma once

struct ID3D11RenderTargetView;

/* Spiel-Thread (loc_render.c, je Bild, nur LoC-Profil): abtasten (4x/s), Regeln, Zeilen bauen. */
void loc_netwarn_frame(unsigned f);
/* Render-Thread (unter ctx_lock): sichtbar? / zeichnen (save = Bereich sichern) / Bereich zurueck. */
int loc_netwarn_visible(void);
void loc_netwarn_draw(struct ID3D11RenderTargetView *rtv, int save);
void loc_netwarn_restore(void);
/* TEST (loc_net_warn_test): 1 = jetzt ein Bild aufnehmen (Name in name). Render-Thread. */
int loc_netwarn_shot_due(char *name, unsigned cap);
