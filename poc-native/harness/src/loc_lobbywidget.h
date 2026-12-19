/* loc_lobbywidget.h - W460 LOC-LOBBY-WIDGET (GitHub #95): Widget "offene Lobbys" im LoC-Hauptmenue und MatchMaking.
 *
 * Solange das Spiel MAIN MENU oder das MatchMaking-Menue (Search Match / Create Match) zeigt, steht rechts in der
 * Bildschirmmitte (Backbuffer, Slot OVS_SLOT_LOBBYWIDGET) ein kleines Panel im gemeinsamen Overlay-Look: Kopfzeile mit
 * der Zahl offener Lobbys, darunter hoechstens 5 Zeilen Host-Pilot, SIM/ARCADE (Farben wie die Suchliste W443),
 * Spieler x/y und Ping-Schaetzung farbig (gruen bis 80 ms, gelb bis 150 ms, rot darueber). Leer: "No open lobbies -
 * host one!", ohne oeffentlichen Treffpunkt (System Link, Raumcode, offline) ein dezenter Hinweis.
 * Daten: dieselbe steelnet-Liste wie die Suche (lobby_list, Transport loc_tun_pub.c); nur solange das Widget sichtbar
 * ist, fragt der Transport hoechstens alle 12 s nach. Die Quelle ist austauschbar (lw_source, fuer den LAN-Modus W454).
 * Aus in Lobby/Mission/anderen Menues, bei ESC-Menue und VR (W474: F3 blendet nicht aus); Schalter loc_lobby_widget (Standard 1,
 * Launcher und ESC-Menue). Nur lesend: aendert nichts am Spielzustand. Log LOCWIDGET nur Zahlen (keine Namen/IPs). */
#pragma once

#include <wchar.h>
#include <stdint.h>
#include "loc_netmenu.h" /* W947: Netzweg (lnm_mode, LNM_*) */

struct ID3D11RenderTargetView;

#define LW_MAX_ROWS 5   /* sichtbare Zeilen */
#define LW_SRC_OFF (-1) /* Quelle nicht verfuegbar (kein oeffentlicher Treffpunkt / offline) */
#define LW_SRC_WAIT (-2) /* Quelle verbindet bzw. Liste noch nicht da */
#define LW_SRC_CODE (-3) /* privat mit Raumcode: keine oeffentliche Liste */

typedef struct lw_entry {
    int mode;           /* 1 = SIM, 2 = ARCADE (LAS_*), 0 = unbekannt */
    int est;            /* Ping-Schaetzung ms, -1 = unbekannt */
    int cur, max;       /* Spieler belegt / Sitze */
    wchar_t name[24];   /* Host-Pilot bzw. Lobbyname */
} lw_entry;

/* Datenquelle (Spiel-Thread). watch(1/0): Widget sichtbar/aus (Quelle darf nur dann abfragen). fetch: hoechstens cap
 * Eintraege, *total = alle; Rueckgabe Zahl in out oder LW_SRC_OFF/LW_SRC_WAIT/LW_SRC_CODE. */
typedef struct lw_source {
    const char *name;
    void (*watch)(int on);
    int (*fetch)(lw_entry *out, int cap, int *total);
} lw_source;

/* Erkennung der Seite (reine Funktion, auch Selbsttest): 1 = MAIN MENU, 2 = MatchMaking, 0 = sonst.
 * Werte aus dem Spielspeicher (LoC-XBE, Abzuege W460): Szene u16 [0x727988] = 8 (Hauptmenue-Hub); Text-Id der ersten
 * Menuezeile u32 [0x6DC68C]: 0x1B4 MISSION SELECT (MAIN MENU), 0x3A0 Search Match (MatchMaking); andere Seiten der
 * Szene 8: 0x1B5 Missionswahl (Create Match), 0x432 Suchergebnis und "Cancel?"-Dialog. Zahl der Zeilen u8 [0x6DD2B0]:
 * 7 im MAIN MENU, 2 im MatchMaking (zweite Bedingung gegen Zufallstreffer). Unabhaengig von der Cursorzeile. */
#define LW_TID_MAIN 0x1B4
#define LW_TID_MATCH 0x3A0
static __inline int lw_screen_from(int scene, int text_id, int nitems)
{
    if (scene != 8) return 0;
    if (text_id == LW_TID_MAIN && nitems == 7) return 1;
    if (text_id == LW_TID_MATCH && nitems == 2) return 2;
    return 0;
}

/* W541 MENU-WIDGET: Seiten der Hauptmenue-Uebersicht - wie lw_screen_from, dazu 3 = Verbindungsmenue (CONNECTION TYPE,
 * Szene 5, LOC_BOOT 30.1). Nie in Lobby, Mission oder Nachbesprechung (Szene 8 mit anderen Werten bzw. andere Szenen). */
#define LW_SCR_CONNECT 3

/* W557 MENU-WIDGET-2: Modus aus dem Spielzustand (Dekompilat): Zeiger G = u32 [0x361708].
 *  - u8 [G+0x5179] Verbindungsart, gesetzt beim Verlassen von CONNECTION TYPE (FUN_000EDF..: Text-Id der Zeile 0x160
 *    "Xbox Live" -> 2, 0x161 "System Link Play" -> 1, sonst 0 = LOAD REPLAY).
 *  - u8 [G+4] im Xbox-Live-Hauptmenue (FUN_00123450): CAMPAIGN -> FUN_00122DF0 -> 0, FREE MISSION -> FUN_00122DD0 -> 1.
 * Die Kampagnenzweige des Spiels pruefen genau dieses Paar ([G+0x5179]==2 && [G+4]==0). */
#define LW_MODE_NONE 0
#define LW_MODE_SL 1   /* System Link */
#define LW_MODE_MP 2   /* Xbox Live, Free Mission (Mission Play: Quick/OptiMatch/Create Match) */
#define LW_MODE_CAMP 3 /* Xbox Live, Kampagne */
static __inline int lw_mode_from(int conn, int free_byte)
{
    if (conn == 1) return LW_MODE_SL;
    if (conn == 2) return free_byte == 1 ? LW_MODE_MP : free_byte == 0 ? LW_MODE_CAMP : LW_MODE_NONE;
    return LW_MODE_NONE;
}

/* Seiten der Uebersicht (W557). 1/2 bleiben die System-Link-Seiten der Lobbyliste W460. */
#define LW_SCR_LIVE 4  /* Xbox-Live-Hauptmenue (CAMPAIGN / FREE MISSION), Szene 5 im Live-Fluss */
#define LW_SCR_MP 5    /* Mission Play: MAIN MENU / MatchMaking im Free-Mission-Weg von Xbox Live */
#define LW_SCR_CAMP 6  /* Kampagnenmenues: MAIN MENU, NEUTRAL ZONE, CHAT ROOM */

/* Text-Id der ersten Zeile (u32 [0x6DC68C]) und Zeilenzahl (u8 [0x6DD2B0]), Laufzeit-Zensus W557 (Laeufe c1/k1):
 *  - Szene 5: CONNECTION TYPE 0x15F/3 (Xbox Live, System Link Play, LOAD REPLAY); Xbox-Live-Hauptmenue 0x160/2
 *    (CAMPAIGN, FREE MISSION). Kontenauswahl und Logon-Hinweis liegen noch auf 0x15F/3, aber schon im Live-Fluss
 *    (ganzes Bild als Dialog) -> dort keine Uebersicht.
 *  - Szene 8 im Live-Weg: MAIN MENU 0x1B4/7, MatchMaking Quick Match / OptiMatch / Create Match 0x3A0/3 (Free Mission
 *    und CHAT ROOM der Kampagne). NEUTRAL ZONE (CHAT ROOM, MESSAGE BOARD, RANKINGS, ACCEPT AWARD) ist Szene 10 mit
 *    0x1B7/4. Pilotwahl (Szene 3/8 0x163 bzw. 0x164/4), Missionswahl 0x1B5, Lobby 0x3A3: keine Seite. */
#define LW_TID_CONNECT 0x15F
#define LW_TID_LIVE_MENU 0x160
#define LW_TID_LIVE_MATCH 0x3A0
#define LW_SCENE_NEUTRAL 10
#define LW_TID_NEUTRAL 0x1B7

/* Seite aus Szene, Menuewerten, Modus (lw_mode_from) und Live-Fluss (Live-HLE). Rein, auch Selbsttest. Nie in Lobby,
 * Missionswahl, Suche, Mission oder Nachbesprechung (andere Werte bzw. andere Szenen).
 * W860: crows = Zeilen von CONNECTION TYPE (3 Original, 2 mit Netzweg-Filter loc_netmenu.h lnm_rows). */
static __inline int lw_menu_screen_from_n(int scene, int text_id, int nitems, int mode, int live, int crows)
{
    int s;
    if (scene == 5) {
        if (text_id == LW_TID_CONNECT && nitems == crows) return live ? 0 : LW_SCR_CONNECT;
        return text_id == LW_TID_LIVE_MENU && nitems == 2 && live ? LW_SCR_LIVE : 0;
    }
    if (scene == LW_SCENE_NEUTRAL) /* NEUTRAL ZONE gibt es nur in der Kampagne */
        return mode == LW_MODE_CAMP && text_id == LW_TID_NEUTRAL && nitems == 4 ? LW_SCR_CAMP : 0;
    if (scene != 8) return 0;
    if (mode == LW_MODE_SL) return lw_screen_from(scene, text_id, nitems);
    if (mode != LW_MODE_MP && mode != LW_MODE_CAMP) return 0;
    s = text_id == LW_TID_MAIN && nitems == 7;                      /* MAIN MENU (beide Live-Wege) */
    s = s || (text_id == LW_TID_LIVE_MATCH && nitems == 3);          /* MatchMaking bzw. CHAT ROOM */
    return s ? (mode == LW_MODE_MP ? LW_SCR_MP : LW_SCR_CAMP) : 0;
}
static __inline int lw_menu_screen_from(int scene, int text_id, int nitems, int mode, int live)
{
    return lw_menu_screen_from_n(scene, text_id, nitems, mode, live, 3);
}

/* Inhalte je Seite (W557, Nutzerwunsch 28.11.): Bloecke sl/qm/cr, Kampagnenkarte, grosse Ansicht. */
#define LW_C_SL 1u
#define LW_C_QM 2u
#define LW_C_CR 4u
#define LW_C_MAP 8u
#define LW_C_BIG 16u
static __inline unsigned lw_screen_content(int scr)
{
    switch (scr) {
    case LW_SCR_CONNECT: return LW_C_SL | LW_C_QM | LW_C_CR | LW_C_MAP | LW_C_BIG;
    case 1: case 2: return LW_C_SL;                   /* System Link: nur offene System-Link-Lobbys */
    case LW_SCR_LIVE: return LW_C_QM | LW_C_CR | LW_C_MAP; /* Wahl Kampagne / Free Mission */
    case LW_SCR_MP: return LW_C_QM;                   /* Mission Play: nur Live-Matches */
    case LW_SCR_CAMP: return LW_C_CR | LW_C_MAP;      /* Kampagne: offene Kampagnenraeume + Karte */
    default: return 0u;
    }
}
/* W860 ISSUE-260: online ohne System Link Play (hide_sl) faellt der Block der offenen System-Link-Lobbys weg */
static __inline unsigned lw_screen_content_f(int scr, int hide_sl)
{
    return lw_screen_content(scr) & (hide_sl ? ~LW_C_SL : ~0u);
}
/* W947 LOBBY-WIDGET-MODE (#273): Netzweg des Widgets - nur Lobbys, die im aktuellen Modus erreichbar sind. Gleiche
 * Quelle wie CONNECTION TYPE (W860, loc_netmenu.h): lnm = loc_netmenu_mode(), dazu die Schalter, aus denen lnm_mode
 * rechnet (filter = loc_menu_net_filter, boot = loc_boot, live = loc_live, lan = loc_lan).
 *  - online mit Gamertag (LNM_ONLINE): Xbox-Live-Bloecke (Quick Matches, Kampagnenraeume), kein System Link,
 *  - LAN (LNM_LAN) und online ohne Gamertag (steelnet nur System Link, kein Xbox-Live-Zugang): nur System Link,
 *  - Filter aus (loc_menu_net_filter=0), Solo, ohne loc_boot: alles wie bisher.
 * Offline faellt unter "nur System Link"; ohne steelnet hat das Widget dort ohnehin keine Daten. Rein (Selbsttest). */
#define LW_NET_ALL 0
#define LW_NET_LIVE 1
#define LW_NET_SL 2
static __inline int lw_net_from(int lnm, int filter, int boot, int live, int lan)
{
    if (lnm == LNM_ONLINE) return LW_NET_LIVE;
    if (lnm == LNM_LAN) return LW_NET_SL;
    return filter && boot && !live && !lan ? LW_NET_SL : LW_NET_ALL;
}
/* Bloecke, die der Netzweg zulaesst (Karte und grosse Ansicht bleiben) */
static __inline unsigned lw_net_keep(int net)
{
    return net == LW_NET_LIVE ? ~LW_C_SL : net == LW_NET_SL ? ~(LW_C_QM | LW_C_CR) : ~0u;
}
/* Inhalte der Seite im Netzweg. Bleibt von den Lobby-Bloecken der Seite keiner uebrig, ist die Seite im Netzweg leer
 * (0 = kein Widget) - nie die Verteilung "alle drei Bloecke" ohne Seiteninhalt (mw_rows_alloc). */
static __inline unsigned lw_screen_content_net(int scr, int net)
{
    const unsigned lob = LW_C_SL | LW_C_QM | LW_C_CR;
    unsigned c = lw_screen_content(scr), k = c & lw_net_keep(net);
    return (c & lob) && !(k & lob) ? 0u : k;
}
/* W790 CAMP-AVAILABLE (#209): Kampagnenpiloten fuer das Lobby-Infopanel beim Hosten/Warten in einer Kampagnen-Match-
 * Lobby. -1 = nicht in einer solchen Lobby, 0 = dort, aber keine Zahlen (aelterer Dienst / noch keine Antwort), 1 = Zahlen
 * in out. Spiel-Thread (Wert aus loc_lobbywidget_frame). */
struct lmi_info;
int loc_lobbywidget_avail(struct lmi_info *out);
/* W541: Taste zum Ein-/Ausblenden der Uebersicht (loc_menu_overview_key, Standard F1), nur in den Menueseiten des
 * Widgets ausgewertet (sonst geht die Taste unveraendert ans Spiel). UI-Thread; 1 = verbraucht. */
int loc_lobbywidget_wndproc(void *hwnd, unsigned msg, uintptr_t wp, intptr_t lp);

/* Spiel-Thread (loc_render.c, je Bild, nur LoC-Profil). */
void loc_lobbywidget_frame(unsigned f);
/* Render-Thread (unter ctx_lock): sichtbar? / zeichnen (save = Bereich sichern) / Bereich zurueck. */
int loc_lobbywidget_visible(void);
void loc_lobbywidget_draw(struct ID3D11RenderTargetView *rtv, int save);
void loc_lobbywidget_restore(void);
/* TEST (loc_lobby_widget_test): 1 = jetzt ein Bild aufnehmen (Name in name). Render-Thread. */
int loc_lobbywidget_shot_due(char *name, unsigned cap);
