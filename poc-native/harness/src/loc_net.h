/* loc_net.h - W286 LOC-SYSLINK: XNet-/Winsock-HLE fuer Line of Contact (System Link).
 * Nur im LoC-Profil ([expert] loc_boot=1) und mit [expert] loc_net=1 (Standard).
 * Beide Fassungen (W292 LOC-COMM); mit loc_net=0 meldet LoC "Netz nicht bereit" (W275-Stubs). */
#pragma once

/* Installiert die Netz-Hooks (Bytevergleich vor dem Patchen, sonst exit 7).
 * Rueckgabe 0 = Netz aus (loc_net=0 oder keine Adresse) -> Aufrufer setzt die
 * W275-Stubs "Netz nicht bereit". */
int loc_net_install(void);
void loc_net_tick(int waited_s);
void loc_net_bye(void); /* W366: Client endet - Mitspielern BYE senden (eigener Transport) */
void loc_net_bye_crash(void); /* W519 STALLHOLD: Absturz im Netzspiel - BYE/bye senden (ohne Netzbericht-Abschluss) */
/* W297: Netz-Zustand fuer Testfolgen: 0 = Netz aus, 1 = Typ nicht gesehen, 2 = Typ gesehen (typ >= 256: nur Zaehler);
 * typ 512: 3 = Lockstep aktiv (eigener 0x34-Rahmen bzw. W643 Spieltick-Wechsel < 1 s alt; Solo sendet keine Rahmen). */
int loc_net_test_state(long *accepts, long *connects, int out, unsigned typ);
void loc_net_test_rearm(void); /* W375 TEST: Merkliste/Zaehler der Testfolgen neu (naechste Runde) */
/* W338 LOC-ROLLBACK-R2: Netz-Kern (Adresse, Portbasis, Mitspieler, Verzoegerungsstufe) fuer den eigenen
 * Eingabekanal; NULL = Netz aus. */
struct locnet *loc_net_core(void);
/* W353 LOC-DURCHSTICH: Netzwerte fuer das F11-Paket (Transport, Treffpunkt, Weg, Ping, Rollback) als eine Zeile;
 * nur Zustaende und Zahlen (keine Adressen, kein Raumcode, keine Eingaben). 0 = kein LoC-Netz. */
int loc_net_diag_line(char *buf, int cap);
/* W374 LOC-NET-OVERLAY (F3): Transportwerte fuer das Netz-Overlay (Abtast-Thread, hoechstens 2x/s; nur Zahlen und
 * gekuerzte Pilotnamen, keine Adressen, kein Raumcode). 0 = kein LoC-Netz (SB-Profil oder loc_net=0). */
#define LOC_NET_HUD_PEERS 8
typedef struct loc_net_hud {
    int tun;             /* 1 = eigener Transport (udp), 0 = Original-TCP */
    int known, up;       /* Mitspieler bekannt / verbunden (eigener Transport) */
    int route;           /* 0 keiner, 1 direkt, 2 Relay, 3 gemischt */
    double ping, ping_min, jitter; /* schlechtester verbundener Mitspieler (ms) */
    int loss_in, loss_out;         /* Promille, Maximum ueber die Mitspieler */
    int npeer;                     /* Zeilen in peer[] */
    struct { char name[24]; double ping; int up; } peer[LOC_NET_HUD_PEERS];
    /* W395 LOC-ROUTE: Wege des schlechtesten verbundenen Mitspielers (aktiv + gemessene Alternativen) */
    char route_name[24];           /* "direct" bzw. Relayname, leer = unbekannt */
    int nalt, nswitch;
    struct { char name[24]; int rtt, state, active; } alt[4]; /* rtt < 0 = keine Antwort; state 0 aus, 1 ?, 2 gut */
    /* W707 NET-POLISH: Leitungsqualitaet (loctun_lq) und Luecken im Spielstrom dieser Mission (nur eigener Transport) */
    int lq_grade;                  /* -1 unbekannt, LNQ_GOOD/UNSTABLE/POOR */
    unsigned lq_out_n, lq_out_max_ms, lq_poor_s, lq_mis_s;
    int lq_since_out_ms;
} loc_net_hud;
int loc_net_hud_read(loc_net_hud *o);
/* W726 NET-INDICATOR: Messwerte je Mitspieler fuer den Netz-Hinweis (Spiel-Thread, nur lesend); names[i] = Pilotname zu
 * o->p[i] (UTF-8, leer ohne Treffpunkt). 0 = kein eigener Transport (keine Zuordnung moeglich). */
struct lnw_in;
int loc_net_warn_sample(struct lnw_in *o, char names[][24], int cap);
/* W788 NET-PANEL-PILOTS: Eingabe der Netz-Uebersicht je Pilot (loc_netpilots.h): eigene Verbindungen (Weg, Grund, Werte,
 * Aussetzer im Match, NAT-Klasse aus seiner Paar-Info), Wartezeit auf ihn im Fenster (aus loc_net_warn_sample), Match ja/nein
 * und die gemeldeten Verbindungen der anderen untereinander. names[i]/relays[i] = Pilotname (UTF-8, leer ohne Treffpunkt)
 * bzw. Relayname des aktiven Wegs ("" direkt) zu in->p[i]. Beliebiger Thread (Transport-Sperre, eigene Sperre), nur
 * lesend. 0 = kein eigener Transport. */
struct lnp_in;
int loc_net_pilots_read(struct lnp_in *in, char names[][24], char relays[][24], int cap);
/* W788: wen die W726-Regel gerade als "bremst das Match" meldet (loc_netwarn.c nach lnw_step, Spiel-Thread): Kennungen
 * der Mitspieler, self = die eigene Verbindung. Dieselbe Zuordnung wie das Banner - das Panel rechnet sie nicht nach. */
#include <stdint.h>
void loc_net_pilots_slow(const uint32_t *ids, int n, int self);
/* W440 LOC-LOBBY-MODES (loc_assist.h): wirksamer Spielmodus des laufenden Spiels (LAS_FREE in SB bzw. LoC ohne Netz,
 * LAS_SIM, LAS_ARCADE), src = Quelle (LAS_SRC_*). Logzeile LOCMODE bei jedem Wechsel. */
int loc_net_assist_mode(int *src);
/* W440: wirksamer Wert einer Hilfe (aim_assist, auto_gear) vor dem Eingabewort: in Sim 0, sonst cfg_value
 * (Steel Battalion: immer cfg_value). Die gespeicherte Einstellung bleibt unveraendert. */
int loc_assist_gate(int cfg_value);
/* W357 LOC-PAUSE-NET: 1 = Mitspieler verbunden (eigener Transport mit Verbindung, eigener Lockstep-Rahmen oder
 * Empfang auf den Spiel-Sockets in den letzten SB_PN_HOLD_MS); nur lesend, je Bild vom Spiel-Thread (Overlay). */
int loc_net_peer_live(void);
/* W711 BOT-UX: 1 = LoC-Mission laeuft (sb_pn_match: Teilnehmermaske [0x306830] != 0, keine Replay-/Demo-Wiedergabe);
 * nur lesend, je Bild vom Spiel-Thread (Overlay). Auch ohne LoC-Netz (Solo, allein mit Bots). */
int loc_net_match_live(void);
/* W447 LOC-NET-AUTO: GetTickCount des letzten eigenen Lockstep-Rahmens (0 = nie / kein LoC-Netz). */
long loc_net_last34_ms(void);
/* W447: offene Spiel-TCP-Stroeme (> 0 = Sitzung: Lobby oder Match). */
long loc_net_streams(void);
/* W474 CHATTABS: zentraler Zustand "in einer Lobby bzw. im Match dieser Lobby" (LCH_SES_NONE/LOBBY/MATCH aus
 * loc_chat.h) fuer Chat-Reiter "Lobby" und Lobby-Infopanel; beliebiger Thread, nur lesend. */
int loc_net_lobby_state(void);
/* W474: wie loc_net_lobby_state, zusaetzlich *out = 1, wenn man selbst ausserhalb der Lobby-Seiten steht (lch_out_of_lobby). */
int loc_net_lobby_state_ex(int *out);
/* W350 LOC-REJOIN (DIAG, nur loc_net_diag=1): Belegung der Verbindungstabelle des Spiels je Bild lesen und bei
 * Aenderung eine Zeile LOCROSTER loggen (Plaetze, Seiten-Zaehler; keine Namen, keine Inhalte). */
void loc_net_lobby_frame(unsigned f);
/* W520 HOSTMIG: Treffpunkt aktiv (online), Host-Wechsel-Ereignis (einmal), Lobby-Eigenschaften, host_gone,
 * Auto-Host-Anfrage. Ohne Transport: 0 bzw. nichts. */
typedef struct { int me_new, me_old, reason; unsigned host_cid, old_cid; char host[24], old[24]; unsigned rules_seq; int live; } loc_hostmig_ev; /* W655: live = Xbox-Live-Lobby */
int loc_net_online(void);
int loc_net_hostmig_poll(loc_hostmig_ev *ev);
int loc_net_hostmig_info(int *mig, int *autoh, int *sugg_me, int *am_host);
void loc_net_host_gone(void);
void loc_net_hostmig_sugg_name(char *out, int cap);
int loc_net_hostmig_members(void);
void loc_net_handover(void);
/* W540 HOSTMIG-MEM: Regeln des (ersten) Hosts aus dem Lobby-Zustand: S[0..7], hx = Werte des Regel-Menues (Spielzeit u. a.,
 * loc_hostmig_rules.h), seq zaehlt die Eingaenge. Rueckgabe 0 keine, 1 nur S, 3 S + hx. Dazu vip des aktuellen Lobby-Hosts
 * (Netzwerk-Reihenfolge, 0 = unbekannt/man selbst). */
int loc_net_hostmig_rules(unsigned char s[8], long hx[5], unsigned *seq);
unsigned loc_net_hostmig_host_vip(void);
