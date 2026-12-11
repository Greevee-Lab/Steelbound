/* loc_netwarn.h - W726 NET-INDICATOR: Netz-Hinweis im Spiel (wer stoert das Spiel und warum).
 *
 * Sichtbar nur, wenn das Spiel spuerbar betroffen ist (Regeln, Schwellen und Zuordnung: loc_netwarn_rule.h), auch ohne
 * offenes F2/F3: hoechstens 3 Zeilen ("<Pilot>: slowing the match", "Your connection: packet loss (6 %)",
 * "<Pilot>: connection lost - waiting (12 s)", ...). Ersetzt den W519-Toast "Waiting for ..." (eine Stelle, keine
 * Doppelanzeige).
 *
 * Aufbau:
 *  - Quelle: Regeln liefern Meldungen (lnw_msg: Art, wer, Wert, Vorrang, Deckung) - loc_netwarn_rule.c.
 *  - Text: je Meldung eine Zeile (Spiel-Thread, nw_line), Prioritaet weg/bremst = Problem, Strecke = Warnung,
 *    zurueck = gute Nachricht.
 *  - Anzeige und Platz: W787 NOTIFY (notify.h) - dasselbe Banner wie alle anderen Meldungen, freier Platz gegen alle
 *    aktiven Overlays und Kernbereiche der Ansicht, Einstellung notify_level.
 * Nur Anzeige: kein Einfluss auf Spielzustand, Lockstep, Rollback oder Determinismus. Schalter loc_net_warn (Standard 1,
 * Launcher und ESC-Menue Settings > General); aus = nur noch "Verbindung weg - warte" (W519). F2/F3 bleiben unabhaengig.
 * Log LOCNETWARN nur bei Aenderung, nur Arten/Zahlen (keine Namen). */
#pragma once

/* Spiel-Thread (loc_render.c, je Bild, nur LoC-Profil): abtasten (4x/s), Regeln, Meldungen an notify. */
void loc_netwarn_frame(unsigned f);
