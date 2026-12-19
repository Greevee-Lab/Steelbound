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
    uint8_t bh, bo;         /* W846 KAMP-K51: Plaetze, die Bots halten (Seite des Hosts, Gegenseite; Block "b") */
} lmi_entry;

/* W846: Bot-Plaetze eines Eintrags fuer die Anzeige (nur offene Eintraege; 0 = keine Marke). */
static __inline int lmi_entry_bots(const lmi_entry *e)
{
    return e && e->state == LMI_ST_OPEN ? e->bh + e->bo : 0;
}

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

/* W790 CAMP-AVAILABLE (#209): Kampagnenpiloten je Art und Seite, der eigene Pilot nie mitgezaehlt (Dienst zaehlt). */
#define LMI_AV_FREE 0       /* frei: verbunden, in der Kampagne, in keiner Match-Lobby, in keinem Match */
#define LMI_AV_LOBBY 1      /* wartet in einer Match-Lobby */
#define LMI_AV_BATTLE 2     /* im Gefecht */
#define LMI_AV_MAX 100000
typedef struct lmi_avail {
    int n[3][4];            /* [Art][Summe, HSD, PRF, RB]; Summe >= Seiten (Rest = Piloten ohne Seite) */
} lmi_avail;

typedef struct lmi_info {
    lmi_block b[LMI_BLOCKS];
    int camp_state;         /* 1 = Zusammenfassung da, 0 = nicht angefragt/nicht in dieser Antwort, -1 = Dienst hat keine */
    lmi_camp camp;
    int avail_state;        /* W790: 1 = Pilotenzahlen da, 0 = nicht in der Antwort (aelterer Dienst, nicht gefragt) */
    lmi_avail avail;
} lmi_info;

/* W790: was die Anzeige zeigt (rein, Selbsttest). LMI_AVS_NONE = keine Zahlen (Dienst alt/aus, keine Antwort) ->
 * Anzeige aus; LMI_AVS_ZERO = niemand frei ("No other pilots available right now"); > 0 = Zahl der freien Piloten. */
#define LMI_AVS_NONE (-1)
#define LMI_AVS_ZERO 0
static __inline int lmi_avail_show(const lmi_info *mi)
{
    if (!mi || mi->avail_state != 1) return LMI_AVS_NONE;
    return mi->avail.n[LMI_AV_FREE][0] > 0 ? mi->avail.n[LMI_AV_FREE][0] : LMI_AVS_ZERO;
}
/* W790: Seiten mit Piloten der Art kind als "HSD 1 - PRF 1" (Trenner U+00B7, nur Seiten > 0; leer = keine). */
#include <wchar.h>
#include <stdio.h>
static __inline void lmi_avail_sides(const lmi_info *mi, int kind, wchar_t *out, int cap)
{
    static const wchar_t *const nm[3] = { L"HSD", L"PRF", L"RB" };
    int s, o = 0;
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (!mi || mi->avail_state != 1 || kind < 0 || kind > 2) return;
    for (s = 1; s <= 3; s++) {
        int r;
        if (mi->avail.n[kind][s] <= 0) continue;
        r = _snwprintf_s(out + o, (size_t)(cap - o), _TRUNCATE, L"%s%s %d", o ? L" \u00B7 " : L"", nm[s - 1],
                         mi->avail.n[kind][s]);
        if (r < 0) break;
        o += r;
    }
}
/* W790 camp_presence (rein, Selbsttest): gewuenschte Meldung - Seite 0..3 nur im Xbox-Live-Fluss mit Kampagnen-Ticket
 * dieser Sitzung und einem gelisteten Piloten (side von der Bruecke), sonst -1. */
static __inline int lmi_presence_want(int live, int have_ticket, int side)
{
    return live && have_ticket && side >= 0 && side <= 3 ? side : -1;
}
/* Was jetzt senden: -2 nichts, -1 "verlassen" (side null), 0..3 Seite. sent = zuletzt gesendet (-9 nichts, -1 verlassen,
 * 0..3), age_ms = seit dem letzten Senden, period = Wiederholung (Dienst zaehlt eine Meldung 300 s). */
static __inline int lmi_presence_step(int want, int sent, double age_ms, double period)
{
    if (want < 0) return sent >= 0 ? -1 : -2;
    return sent != want || age_ms >= period ? want : -2;
}
/* W790: alle anderen Kampagnenpiloten (frei + Lobby + Gefecht); 0 = niemand (Widget: knapper Satz). */
static __inline int lmi_avail_total(const lmi_info *mi)
{
    if (!mi || mi->avail_state != 1) return 0;
    return mi->avail.n[0][0] + mi->avail.n[1][0] + mi->avail.n[2][0];
}

/* Antwortzeile "menu_info" (m..e, eine JSON-Zeile) streng pruefen und nach o schreiben. Jede Zahl im Wertebereich,
 * Namen nur druckbares ASCII (sonst '?'), hoechstens LMI_ROWS je Block. 1 = gueltig, 0 = verworfen.
 * (loc_menuinfo.c, rein; W907: auch im Notschalter-Bau SB_LOC_PLAY=OFF, Nutzer loc_tun_menu.c) */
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
 * das Nachbarfeld, Basisfelder gehoeren immer ihrer Seite (im Krieg). own[i]: -1 frei, 0 HSD, 1 PRF, 2 RB.
 * W885 LOC-XBE-CLEAN: Prioritaetslisten und Tausche sind Tabellen des Spiels; sie stehen nicht im Quelltext, sondern
 * kommen per lmi_tabs_set aus dem laufenden Spiel (bzw. im Selbsttest aus loc.xbe). Ohne Tabellen gehoeren nur die
 * Basisfelder ihrer Seite (Karte ohne Verteilung). */
void lmi_owners(const lmi_camp *c, int8_t *own /* [LTG_NCELL] */);
/* Block der Vergabe-Tabellen im Spiel (.data): 3 x 100 Byte Prioritaet (HSD, PRF, RB), 4 Fuellbytes, 214 x 4 Byte Tausch
 * (HSD %, PRF %, Feld a, Feld b). Im Quelltext nur Adresse, Laenge und SHA-256 (feste Adresse wie die Patchstellen in loc_boot.c). */
#define LMI_TAB_VA 0x27D7F0u
#define LMI_TAB_LEN 0x488u
#define LMI_TAB_PRIO_STRIDE 100u
#define LMI_TAB_SWAP_OFF 0x130u
#define LMI_TAB_SHA "09e5acc69cd221a8c91d72bc026f2868f201b821a11cba065f0380e523bc2d82"
/* Tabellenblock (LMI_TAB_LEN Bytes ab LMI_TAB_VA) uebernehmen, wenn die SHA-256 stimmt. 1 = gesetzt, 0 = abgelehnt. */
int lmi_tabs_set(const uint8_t *blk, uint32_t len);
/* 1 = Vergabe-Tabellen gesetzt */
int lmi_tabs_ok(void);
/* Seite im Krieg (Eintrittszug <= laufender Zug) */
int lmi_in_war(const lmi_camp *c, int side);
/* Frontlinie: Indizes der inneren Feldkanten mit zwei verschiedenen Besitzern (beide besetzt). Rueckgabe: Zahl. */
int lmi_front(const int8_t *own, uint16_t *idx, int cap);
/* Missionsnummer (1..24) eines Sektors des laufenden Zugs, 0 = ausserhalb der Karte */
int lmi_mission(int turn, int slot);
/* Countdown-Text "2d 05:14:09" / "05:14:09" / "due" aus Sekunden (< 0 -> ""). */
void lmi_countdown(int secs, char *out, int cap);
