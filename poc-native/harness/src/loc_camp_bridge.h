/* loc_camp_bridge.h - W491 CAMP-CLIENT: Kampagnen-Bruecke der Netz-HLE (Loopback -> TLS zum Steelbound-Zugang).
 *
 * Nur im Xbox-Live-Modus mit Treffpunkt. Eigener Netz-Thread; der Spiel-Thread wartet nie (connect/recv/send des
 * Spiels laufen auf echten, nicht blockierenden Loopback-Sockets). Je Kampagnen-Transaktion des Spiels eine eigene
 * Verbindung: TLS (Pin) -> Vorspann "SBGW" + Ticket -> Original-Protokoll unveraendert in beide Richtungen.
 * Doku: docs/loc/LOC_CAMPAIGN.md "Client-Weg (W491)". */
#pragma once
#include <winsock2.h>
#include <stdint.h>
#include "loc_camp.h"
#include "loc_campext.h" /* W824: LCX_* (Auftragszustand) */

struct loctun;

typedef struct loccamp_cfg {
    char host[128];     /* Zugang (Hostname), "" = SB_STEELNET_HOST */
    uint16_t port;      /* 0 = nach Kampagne (47100 Saison, 47103 Test) */
    char campaign[33];  /* Kampagnen-ID fuer das Ticket (steelbound-s1 / steelbound-test) */
    char spki[65];      /* zusaetzlicher Pin, NUR fuer ein Loopback-Ziel (lokaler Test-Zugang); "" = keiner */
} loccamp_cfg;

typedef void (*loccamp_log_fn)(const char *msg);

/* Startet Ticketanforderung, Bereitschaftspruefung und Bruecken-Thread. 1 = laeuft. */
int loccamp_bridge_start(struct loctun *t, const loccamp_cfg *c, loccamp_log_fn log);
void loccamp_bridge_stop(void);
/* LOCCAMP_ST_* (OFF, solange nicht gestartet) */
int loccamp_bridge_state(void);
/* connect()-Umlenkung im Netz-HLE: s = Spiel-Socket, dst = Ziel des Spiels. 1 = Ziel war die virtuelle
 * Kampagnenadresse und wurde ersetzt (dst = 127.0.0.1:Brueckenport; s ist an 127.0.0.1 gebunden und bei der Bruecke
 * angemeldet). 0 = kein Kampagnenziel. -1 = Kampagnenziel, aber Bruecke nicht bereit (connect scheitert). */
int loccamp_bridge_redirect(SOCKET s, struct sockaddr_in *dst);

/* W824 KAMP-K04: Erweiterungskanal (loc_campext.h). Eigene kurze Verbindung je Auftrag: TLS (Pin) -> Vorspann mit
 * Flag 0x01 + Ticket -> die fertigen SBXF-Rahmen frames -> want Antwortrahmen (oder ein Fehlerrahmen). Nur wenn die
 * Bruecke bereit ist (Xbox-Live-Modus, Ticket, Zugang erreichbar); sonst 0 = Aufrufer nimmt seinen Rueckfall. Der
 * aufrufende Thread wartet nie: abholen mit loccamp_ext_poll. Ein Platz je Nutzer, je Platz hoechstens eine eigene
 * Verbindung ausserhalb der CB_MAX_CONN Spielverbindungen (Spielverbindungen werden nie verdraengt). */
#define LOCCAMP_EXT_SLOTS 3
/* Plaetze: Bot-Plan/-Ergebnis (Host), Pilotenzahlen (Widget), W911 Lobby-Schluessel der Mission (jeder Pilot) */
enum { LOCCAMP_EXT_PLAN = 0, LOCCAMP_EXT_COUNTS = 1, LOCCAMP_EXT_KEY = 2 };
/* 1 = angenommen (Platz frei, Bruecke bereit). want = erwartete Antwortrahmen (1..2). */
int loccamp_ext_submit(int slot, const uint8_t *frames, int n, int want);
/* LCX_IDLE/LCX_BUSY, oder einmalig: LCX_DONE (Antwortrahmen in out, *len), LCX_OLD (Server ohne Kanal: Status 3),
 * LCX_FAIL (kein Ticket, nicht erreichbar, Zeit, kaputter Rahmen). Danach ist der Platz wieder frei. */
int loccamp_ext_poll(int slot, uint8_t *out, int cap, int *len);
/* Auftrag verwerfen (Lobby verlassen, neuer Plan noetig): Platz sofort frei, die laufende Verbindung schliesst der
 * Netz-Thread im naechsten Durchlauf (20 ms). */
void loccamp_ext_cancel(int slot);
