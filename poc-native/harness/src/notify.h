/* notify.h - W787 NOTIFY (GitHub #226): ein Benachrichtigungssystem fuer beide Spiele.
 *
 * Kurze Banner gleiten ein, sagen etwas und gleiten von selbst wieder aus - derselbe Stil fuer alles (Netz-Hinweise,
 * Verbindung weg/zurueck, Host-Wechsel, Screenshot/Korn-GIF gespeichert, Controller getrennt, Original-Vergleich, ...).
 * Kern (Warteschlange, Entprellen, Stufen, Platzwahl): notify_core.h. Hier: Sperre, Einstellung, Ansicht/Spiel,
 * Zeichnung im Overlay-Stil des Spielers (Steelbound / Original game / Chromatic), Test-Haken.
 *
 * Aufrufer (aus jedem Thread):
 *   notify_post(NF_WARN, "net.ping.2", L"Pilot: high ping (320 ms)", NULL, 0, 0);
 *   notify_post(NF_PROBLEM, "net.conn.2", L"Pilot: connection lost - waiting (12 s)", NULL, 0, NF_F_STICKY | NF_F_ESSENTIAL);
 *   notify_post(NF_INFO, "net.conn.2", L"Pilot is back", NULL, 4000, NF_F_GOOD | NF_F_ESSENTIAL); // ersetzt per Schluessel
 *   notify_clear("net.ping.2");                                                                 // Aufloesung
 *  - prio: NF_INFO / NF_WARN / NF_PROBLEM (Farbe, Vorrang, Filter der Einstellung).
 *  - key: Schluessel zum Ersetzen/Zusammenfassen (Konvention "bereich.art.wer", z. B. "net.conn.<platz>", "shot",
 *    "bot.<team>.<bot>"); NULL = aus dem Text (gleicher Text = gleiche Meldung).
 *  - title: Zeile 1 (fett), text: Zeile 2 (optional, NULL/leer = einzeilig).
 *  - ttl_ms: Anzeigedauer (0 = Standard je Prioritaet 4/6/8 s); laeuft erst, wenn die Meldung sichtbar ist.
 *  - flags: NF_F_STICKY (bis notify_clear), NF_F_ESSENTIAL (auch bei Einstellung "Aus" - nur "Spiel wartet"),
 *    NF_F_GOOD (gruen), NF_F_COUNT (Wiederholung zaehlt "x2" statt nur zu verlaengern).
 * Nur Anzeige: Wanduhr, kein Spielzustand, kein Netz (jeder Client zeigt nur, was er selbst postet). Texte werden nicht
 * geloggt (Log NOTIFY nur Schluessel-Kennung, Stufe, Lage).
 *
 * Schnittstelle fuer Team-Meldungen (#238, Bot-Befehle/-Antworten): notify verschickt nichts. Der Aufrufer (Bot-Sitzung)
 * postet auf dem Client, dessen Spieler die Meldung sehen soll, und prueft vorher selbst, dass dieser Spieler im
 * eigenen Team des Bots ist (nie fuer den Gegner); fremde Clients erhalten Team-Meldungen nur ueber den Team-Weg der
 * Bot-Sitzung und posten dort ebenfalls lokal. Schluessel "bot.<team>.<bot>" (eine Zeile je Bot, Antwort ersetzt den
 * Befehl), NF_INFO, ttl 3500, ohne NF_F_ESSENTIAL. Einzelheiten: BUILD.md "Benachrichtigungen". */
#pragma once
#include "notify_core.h"

struct ID3D11RenderTargetView;

void notify_post(int prio, const char *key, const wchar_t *title, const wchar_t *text, unsigned ttl_ms, unsigned flags);
void notify_clear(const char *key);

/* Render-Thread (unter ctx_lock): Zeitsteuerung + sichtbar? / zeichnen (save = Bereich sichern) / Bereich zurueck. */
int notify_visible(void);
void notify_draw(struct ID3D11RenderTargetView *rtv, int save);
void notify_restore(void);
/* TEST (notify_test): 1 = jetzt ein Bild aufnehmen (Name in name). Render-Thread. */
int notify_shot_due(char *name, unsigned cap);
