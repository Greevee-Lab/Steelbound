/* loc_menuinfo.h - W541 MENU-WIDGET: Daten des Hauptmenue-Widgets (Lobby-Uebersicht + Kampagnenkarte).
 *
 * Quelle ist die steelnet-Steuernachricht "menu_info" (net/steelnet/PROTOKOLL.md W541): drei Bloecke Lobbys
 * (oeffentliche System-Link-Lobbys, Xbox-Live-Matches, Xbox-Live-Chatraeume) und auf Wunsch die Zusammenfassung der
 * oeffentlichen Kampagnendaten (Runde, Zug, Countdown, Einfluss je Seite, Sektoren des laufenden Zugs).
 * Reine Datentypen und Rechnungen (Feldbesitz der Hex-Karte, Frontlinie) - ohne Netz, ohne Zeichnung, auch im
 * Selbsttest. Die Kartenlogik folgt der steelcore-Seite (assets/app.js forceOwners/frontPaths), Geometrie aus
 * loc_theatre_geo.h (generiert, nur Zahlen). */
#pragma once

#include <stdint.h>

#define LMI_ROWS 5          /* Eintraege je Block */
#define LMI_BLOCKS 3        /* 0 = System Link (oeffentlich), 1 = Live-Matches, 2 = Live-Chatraeume */
#define LMI_SECTORS 3
#define LMI_NAME 17         /* Host-/Raumname: druckbares ASCII, hoechstens 16 Zeichen + NUL */
#define LMI_CNAME 33        /* Kampagnenname */

/* Zustaende fuer loctun_menu_get */
#define LMI_OK 1
#define LMI_OFF (-1)        /* keine steelnet-Verbindung (offline, LAN) */
#define LMI_WAIT (-2)       /* verbunden, noch keine Antwort */
#define LMI_OLD (-3)        /* Dienst kennt menu_info nicht (aelterer Server) */

enum { LMI_MODE_NONE = 0, LMI_MODE_SIM = 1, LMI_MODE_ARCADE = 2 };
enum { LMI_ST_OPEN = 0, LMI_ST_FULL = 1, LMI_ST_STARTED = 2 };
enum { LMI_K_EMPTY = 0, LMI_K_CLEAR = 1, LMI_K_CONTESTED = 2 };

typedef struct lmi_entry {
    char host[LMI_NAME];
    uint8_t mode, players, maxp, state, pc; /* pc: Ping-Klasse 0 unbekannt, 1 gut, 2 mittel, 3 schlecht */
} lmi_entry;

typedef struct lmi_block {
    int n, open, wait, ne;  /* alle, davon offen, wartende Spieler in offenen, Zahl in e */
    lmi_entry e[LMI_ROWS];
} lmi_block;

typedef struct lmi_sector {
    int slot, lead, kind;   /* slot 1..3 (A..C), lead 0 keiner / 1 HSD / 2 PRF / 3 RB, kind LMI_K_* */
    int sh[3], battles;
} lmi_sector;

typedef struct lmi_camp {
    char id[33], name[LMI_CNAME];
    int round, turn, turns;
    int end;                /* Sekunden bis Zugende beim Empfang, -1 unbekannt */
    int inf[3], join[3];    /* Kriegseinfluss % und Eintrittszug je Seite (HSD, PRF, RB) */
    int nsec;
    lmi_sector sec[LMI_SECTORS];
} lmi_camp;

typedef struct lmi_info {
    lmi_block b[LMI_BLOCKS];
    int camp_state;         /* 1 = Zusammenfassung da, 0 = nicht angefragt/nicht in dieser Antwort, -1 = Dienst hat keine */
    lmi_camp camp;
} lmi_info;

/* Antwortzeile "menu_info" (m..e, eine JSON-Zeile) streng pruefen und nach o schreiben. Jede Zahl im Wertebereich,
 * Namen nur druckbares ASCII (sonst '?'), hoechstens LMI_ROWS je Block. 1 = gueltig, 0 = verworfen.
 * (loc_tun_menu.c, nur mit dem steelnet-Transport) */
int lmi_parse(const char *m, const char *e, lmi_info *o);
/* W557: Kampagne in dieser Anfrage mitfragen? watch = loctun_menu_watch-Wert (2 = Karte sichtbar), camp_at = Zeit der
 * letzten Kampagnenanfrage (<= 0: nie), period = TUN_MENU_CAMP_MS. Rein (Selbsttest). */
static __inline int lmi_want_camp(long watch, double camp_at, double now, double period)
{
    return watch >= 2 && (camp_at <= 0 || now - camp_at >= period);
}

/* ------------------------------------------------------------------ Kampagnenkarte (rein, loc_menuinfo.c) */
/* Feldbesitz der Hex-Karte wie das Spiel bzw. die Seite: je Prozent Einfluss ein Feld, die Seiten waehlen reihum
 * aus ihrer Prioritaetsliste, danach kosmetische Tausche fuer einige Prozentpaare; RB vor dem Kriegseintritt zeigt
 * das Nachbarfeld, Basisfelder gehoeren immer ihrer Seite (im Krieg). own[i]: -1 frei, 0 HSD, 1 PRF, 2 RB. */
void lmi_owners(const lmi_camp *c, int8_t *own /* [LTG_NCELL] */);
/* Seite im Krieg (Eintrittszug <= laufender Zug) */
int lmi_in_war(const lmi_camp *c, int side);
/* Frontlinie: Indizes der inneren Feldkanten mit zwei verschiedenen Besitzern (beide besetzt). Rueckgabe: Zahl. */
int lmi_front(const int8_t *own, uint16_t *idx, int cap);
/* Missionsnummer (1..24) eines Sektors des laufenden Zugs, 0 = ausserhalb der Karte */
int lmi_mission(int turn, int slot);
/* Countdown-Text "2d 05:14:09" / "05:14:09" / "due" aus Sekunden (< 0 -> ""). */
void lmi_countdown(int secs, char *out, int cap);
