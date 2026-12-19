/* loc_net_core.h - W286 LOC-SYSLINK: Netz-Kern fuer Line of Contact "System Link".
 *
 * Bildet die Xbox-Winsock-/XNet-Aufrufe des Spiels auf echte Host-Sockets ab:
 *  - Adresse = Identitaet: jede Instanz hat eine eigene IPv4 (Standard: erste freie
 *    aus 127.0.0.2-127.0.0.9), die auch in der XNADDR steht. Zwei Clients auf einem
 *    Rechner finden sich so ohne Port-Umrechnung im Spiel.
 *  - Ports: Spielport 1000-1999 -> Basis + (Port - 1000), Basis je Instanz/Mitspieler.
 *  - Broadcast (255.255.255.255) -> Unicast an jeden Mitspieler der Liste.
 *  - Nur Loopback/private/link-local Adressen; fremde Absender werden verworfen.
 * Ohne Bezug auf Spielspeicher (testbar: loc_net_selftest). */
#pragma once
#include <winsock2.h>
#include <stdint.h>

#define LOCNET_MAX_PEERS 16
#define LOCNET_XNADDR_SIZE 36

typedef struct locnet_peer {
    uint32_t ip;   /* Netzwerk-Byte-Reihenfolge */
    uint16_t base; /* Portbasis des Mitspielers */
} locnet_peer;

typedef struct locnet_stats {
    volatile LONG tx, rx, bc, drop, sockets, accepts, connects;
    volatile LONG guard; /* W334: vom Gastfilter in den HLE-Hooks verworfen */
    volatile LONG hold;  /* W334: recv mit unentschiedenem Rahmenkopf (WSAEWOULDBLOCK, nur Zaehler) */
    volatile LONG leave; /* W350: Stromende eines Mitspielers dem Spiel als Verbindungsreset gemeldet (Abgaenge) */
    volatile LONG open; /* W474: offene Spiel-TCP-Stroeme jetzt (connect/accept bis eigenes Schliessen bzw. Abgang) */
    volatile LONG last34_ms; /* W297: GetTickCount des letzten gesendeten 0x34-Rahmens (Lockstep aktiv) */
    volatile LONG typ_seen[2][8]; /* W297: Rahmentyp < 256 gesehen (Bit), [0] empfangen, [1] gesendet - nur Typ, kein Inhalt */
} locnet_stats;

typedef void (*locnet_log_fn)(const char *msg);

typedef struct locnet {
    int ready;
    uint32_t self_ip; /* Netzwerk-Byte-Reihenfolge */
    uint16_t base;
    int auto_addr;
    locnet_peer peers[LOCNET_MAX_PEERS];
    int npeers;
    SOCKET claim; /* belegt <self>:<basis+200> exklusiv (Doppelstart-Schutz) */
    uint8_t kid[8], key[16];
    int key_set;
    int rtt_ms;
    locnet_stats st;
    locnet_log_fn log;
    struct locnetsim *sim; /* W322 LOC-NETLAT: Verzoegerungsstufe (NULL = aus, Standard) */
    int fin_pass;          /* W350: 0 = Stromende eines Mitspielers -> WSAECONNRESET (Standard), 1 = recv 0 durchreichen */
    int nodelay;           /* W322: 1 = TCP_NODELAY auf den Spiel-TCP-Verbindungen (kein Nagle-Stau) */
    struct loctun *tun;    /* W324 LOC-NETPLAY: eigener UDP-Transport (NULL = Original-TCP/UDP, Standard) */
    /* W329: Host-UDP-Ports, die das Spiel an der eigenen Adresse gebunden hat (Bit je Port). Der Transport stellt
     * Datagramme von Mitspielern nur an diese Ports zu - nie an fremde Dienste auf Loopback. */
    volatile LONG udp_bound[65536 / 32];
    /* W409 LOC-MESH-KICK: Lauschsocket des Spiels (TCP 1000), 0 = keiner - der Transport nennt im Log, ob das Spiel bei
     * einem abgelehnten Strom ueberhaupt lauschte (Spiellogik) oder der connect trotz Lauschen scheiterte (Umgebung) */
    volatile LONG tcp_listen;
    /* W373 LOC-PUBLIC-LOBBY: Host-Zustand des Spiels fuer oeffentliche Lobbys (Spiel-Thread schreibt, Transport liest;
     * nur Werte): [0] S[0..3], [1] S[4..7] (G+0x5624: Lager A/B, Sitze A/B, Modus, Mission, Bestaetigung, Option),
     * [2] Bit 0-7 Lobby-Zustand G+0x15, 8-15 / 16-23 Spieler je Seite (G+0xA4/A5), Bit 24 gueltig;
     * [3..7] W540: Werte des Regel-Menues (Spielzeit 0x307280, 0x3067D4, 0x3071C8, 0x73AD00, 0x73ACDC). */
    volatile LONG pub_w[8];
    /* W869: GetTickCount (|1) des letzten pub_w-Schreibens (0 = nie) - Lebenszeichen der Spielschleife fuer das Halten
     * eines Stroms, solange das eigene Spiel noch startet; listen_ms = Tick, seit dem das Spiel TCP 1000 lauscht (Diagnose) */
    volatile LONG pub_ms, listen_ms;
    /* W689 BOT-MP: Zahl der Bots des Hosts (0..9, nur Host in einer System-Link-Lobby, sonst 0) - der Regelkanal
     * (loc_rulenet.c) schreibt, der Transport meldet sie oeffentlichen Lobbys als "bots" (Lobbyliste, SECURITY Ae68) */
    volatile LONG pub_bots;
    /* W846 KAMP-K51: Bot-Plaetze je Seite des Hosts einer Bot-Sitzung (loc_livebots.h: Bit 24 gueltig, 0-7 Seite des Hosts,
     * 8-15 Gegenseite; sonst 0) - der Regelkanal schreibt, der Transport meldet sie der eigenen Xbox-Live-Session */
    volatile LONG pub_bot_sides;
    uint16_t tun_base; /* W373: Portbasis fuer Absender ohne Eintrag im Transportbetrieb (= Stellvertreter-Basis) */
    /* W420 LOC-CLIPDUMP: Ziel der letzten eigenen Beitrittsanfrage des Spiels (UDP 1202 Typ 3, Adresse wie im Spiel,
     * Netzwerk-Byte-Reihenfolge) und GetTickCount|1 dazu, 0 = keine. Der Host einer Mitspielergruppe ist fuer den
     * Beitretenden genau diese Adresse (Match-Regel des Hosts, loc_rule.c). Nur Adresse und Zeit, kein Inhalt. */
    volatile LONG join_ip, join_ms;
    /* W548 NET-LOBBY-BUGS (#120/#141): XNetXnAddrToInAddr wartet hoechstens xna_wait_ms auf einen Mitspieler, dessen
     * Verbindung gerade aufgebaut wird (0 = alte Antwort sofort). Je vip hoechstens ein Warten in LOCNET_XNA_MEMO_MS
     * (Ringpuffer, nur Adressen und Zeiten; nur der Spiel-Thread ruft XNet). */
    int xna_wait_ms;
    uint32_t xna_vip[8];
    DWORD xna_at[8];
    int xna_pos;
    volatile LONG xna_waits, xna_ok, xna_fail, xna_ms_max;
    int col_diag; /* W897 2c DIAG: LOCCOLNET (VT, Pattern, FNV des Farbblocks in 0x0E/0x30), 0 = aus */
} locnet;

/* W339: 1 = Daten eines Mitspielers haben das Spiel erreicht (Netzsitzung, bis Prozessende). */
extern volatile LONG g_locnet_session;
/* W339: Zustandspruefung fuer UDP-Rahmen nach bestandenem Gastfilter (1 = zum Spiel, 0 = verwerfen). from_ip =
 * Absender, wie ihn das Spiel sieht (Netzwerk-Byte-Reihenfolge). NULL = keine (Selbsttest). */
typedef int (*locnet_udp_state_fn)(uint16_t game_port, const uint8_t *d, int n, uint32_t from_ip);
void locnet_set_udp_state_check(locnet_udp_state_fn f);
/* W339: Spiel-TCP-Socket wegen eines Verstosses trennen (wie der Gastfilter: shutdown, recv meldet WSAECONNRESET). */
void locnet_guard_kill(locnet *n, SOCKET s, int why);

/* W491 CAMP-CLIENT: connect zur virtuellen Kampagnenadresse (loc_camp.h) umlenken. Rueckruf: 1 = dst ersetzt
 * (Loopback-Bruecke), <= 0 = Kampagne nicht verfuegbar (connect scheitert mit WSAECONNREFUSED). NULL = aus (Standard:
 * ohne Live-Modus ist die Adresse ein normales, verweigertes Ziel). Kampagnen-Sockets umgehen den Gastfilter (eigene
 * Rahmenpruefung in der Bruecke) und zaehlen nicht als offene Spielsitzung. */
typedef int (*locnet_camp_fn)(SOCKET s, struct sockaddr_in *dst);
void locnet_set_camp_redirect(locnet_camp_fn f);
int locnet_is_camp(SOCKET s);
/* 1 = Loopback (127/8), privat (10/8, 172.16/12, 192.168/16) oder link-local (169.254/16). */
int locnet_ip_allowed(uint32_t ip_net);

/* addr: "auto", "random" (W324: zufaellige 127.64-127.127.x.y, eindeutig ueber Rechner hinweg) oder IPv4;
 * peers: "auto", "none" (W324: Liste kommt vom Transport) oder "ip[:basis],..."; base 1000..64000.
 * Rueckgabe 1 = bereit. Ruft WSAStartup selbst. */
int locnet_init(locnet *n, const char *addr, int base, const char *peers, int rtt_ms, locnet_log_fn log);
void locnet_shutdown(locnet *n);
/* W324: Mitspieler zur Laufzeit ergaenzen (Transport: vip mit Stellvertreter-Basis). Thread-sicher fuer
 * gleichzeitige Leser (Eintrag erst schreiben, dann Zahl erhoehen). Vorhandene ip: Basis aktualisieren. */
void locnet_peer_add(locnet *n, uint32_t ip, uint16_t base);

/* W329: 1 = das Spiel hat UDP <self_ip>:host_port gebunden (locnet_bind bzw. implizit beim ersten sendto). */
int locnet_udp_bound(const locnet *n, uint16_t host_port);

/* Portabbildung (Host-Byte-Reihenfolge). */
uint16_t locnet_port_out(const locnet *n, uint32_t ip_net, uint16_t game_port);
uint16_t locnet_port_in(const locnet *n, uint32_t ip_net, uint16_t host_port);

/* Winsock mit Spiel-Semantik (Xbox-Strukturen = Win32-Strukturen). */
SOCKET locnet_socket(locnet *n, int af, int type, int proto);
int locnet_closesocket(locnet *n, SOCKET s);
void locnet_note_stream(locnet *n, SOCKET s, int out, const char *buf, int len); /* TCP recv/send: Typ-Erstsichtung */
int locnet_setsockopt(locnet *n, SOCKET s, int level, int opt, const char *val, int len);
int locnet_bind(locnet *n, SOCKET s, const struct sockaddr *a, int len);
int locnet_connect(locnet *n, SOCKET s, const struct sockaddr *a, int len);
SOCKET locnet_accept(locnet *n, SOCKET s, struct sockaddr *a, int *len);
int locnet_sendto(locnet *n, SOCKET s, const char *buf, int len, int flags, const struct sockaddr *to, int tolen);
int locnet_send(locnet *n, SOCKET s, const char *buf, int len, int flags); /* W322: TCP send (ueber sim, falls aktiv) */
int locnet_recvfrom(locnet *n, SOCKET s, char *buf, int len, int flags, struct sockaddr *from, int *fromlen);
/* W334: recv des Spiels durch den Gastfilter (TCP: nur Bytes mit entschiedenem gueltigem Rahmenkopf, Verstoss =
 * Verbindung getrennt; UDP: Positivliste). */
int locnet_recv(locnet *n, SOCKET s, char *buf, int len, int flags);
/* W334: 1 = eigene Adresse oder verbundener Mitspieler (XNet-HLE gibt nur solche heraus). */
int locnet_addr_known(locnet *n, uint32_t ip_net);
/* W548 (#120/#141): wie locnet_addr_known; ist die Adresse unbekannt, waehrend der Transport eine Mitspieler-
 * Verbindung aufbaut (loctun_pending), wartet es bis zu n->xna_wait_ms, bis sie steht (Spiel-Thread; auf der Xbox
 * gelingt XNetXnAddrToInAddr sofort, den Schluesselaustausch macht XNet im Hintergrund). waited_ms (optional) =
 * gewartete Zeit, -1 = nicht gewartet. Je vip hoechstens ein Warten in LOCNET_XNA_MEMO_MS. */
#define LOCNET_XNA_MEMO_MS 30000
#define LOCNET_XNA_PENDING_AGE_MS 30000
int locnet_addr_resolve(locnet *n, uint32_t ip_net, int *waited_ms);

/* XNADDR (36 B): ina, inaOnline, wPortOnline, abEnet[6], abOnline[20]. */
void locnet_xnaddr(const locnet *n, uint32_t ip_net, uint8_t out[LOCNET_XNADDR_SIZE]);
uint32_t locnet_xnaddr_ip(const uint8_t xna[LOCNET_XNADDR_SIZE]);
void locnet_create_key(uint8_t kid[8], uint8_t key[16]);
void locnet_random(uint8_t *p, unsigned len);

/* XNQOS-Block fuer cnt Ziele (alle "erreicht", RTT = rtt_ms), Freigabe mit locnet_qos_free. */
void *locnet_qos_alloc(const locnet *n, unsigned cnt, unsigned probes);
void locnet_qos_free(void *q);

const char *locnet_ip_str(uint32_t ip_net, char buf[16]);

/* W519 STALLHOLD: kurze Stillstaende im Spielverkehr halten statt den Mitspieler zu entfernen.
 * Das Spiel zaehlt je Platz die Abfragen ohne lesbaren Strom (FUN_00053B20 erhoeht C[i]+8 je Abfrage und setzt ihn auf
 * 0, sobald select "lesbar" meldet); FUN_00050EF0 entfernt im Spiel einen Mitspieler ab 200 (eigener Platz ab 400),
 * FUN_000520B0 in der Lobby ab 300 (je ~10 s). Solange der Transport fuer diesen Mitspieler nur einen Stau sieht
 * (Verbindung besteht, kein Abgang gemeldet), meldet ln_select seinen Strom nach start_ms Stille als lesbar; recv
 * liefert dann WSAEWOULDBLOCK (wie beim unentschiedenen Rahmenkopf, W334). Ab cap_ms - orig_ms Stille endet das
 * Halten, die Original-Grenze laeuft dann noch orig_ms -> Entfernen bei ~cap_ms wie bisher geordnet.
 * Reines Modul (Zeit von aussen, kein Spielspeicher), testbar im loc_net_selftest. */
enum {
    LNH_PEER_NONE = 0,   /* keine Verbindung im Transport (beendet, blockiert, unbekannt) -> nie halten */
    LNH_PEER_ALIVE = 1,  /* Transport hoert den Mitspieler (Spiel des Mitspielers steht) -> halten */
    LNH_PEER_SILENT = 2, /* Transport hoert nichts, kein Abgang gemeldet (Netz weg/Stau) -> halten */
    LNH_PEER_GONE = 3    /* Abgang gemeldet (Treffpunkt: Steuerverbindung per Reset/Ende zu) -> nicht halten */
};
typedef int (*locnet_hold_peer_fn)(uint32_t vip, void *ctx); /* LNH_PEER_* */
/* W707 NET-POLISH: Phase des Spiels fuer die Zuordnung der Luecken (locnet_hold_set_phase, vom Spiel-Thread gesetzt) */
enum { LNH_PH_OUT = 0, LNH_PH_MISSION = 1 };
/* Phase einer beendeten Luecke; die letzten beiden Plaetze zaehlen die Mission-Luecken nach Ursache */
enum {
    LNH_GP_MISSION = 0, /* Beginn und Ende in derselben laufenden Mission */
    LNH_GP_TRANS = 1,   /* Missionsbeginn/-ende in der Luecke (Laden, Start, Ende -> Debriefing) */
    LNH_GP_OUT = 2,     /* ganz ausserhalb einer Mission (Lobby, Menue, Debriefing) */
    LNH_GP_HOST = 3,    /* Host-Wechsel in der Luecke */
    LNH_GP_M_LINE = 4,  /* davon (MISSION): Transport hoerte den Mitspieler auch nicht (Leitung/Netz) */
    LNH_GP_M_PEER = 5,  /* davon (MISSION): Transport hoerte ihn, nur sein Spielstrom stand (Rechner/Spiel des Mitspielers) */
    LNH_GP_N = 6
};
enum { LNH_GC_NONE = 0, LNH_GC_LINE = 1, LNH_GC_PEER = 2 }; /* Ursache: unbekannt / Leitung / Spiel des Mitspielers */
typedef struct locnet_hold_stats {
    LONG gaps;      /* Luecken >= start_ms im Spielstrom (je Strom und Luecke einmal) */
    LONG gap_max_ms;/* laengste Luecke (ms, auch ohne Halten) */
    LONG holds;     /* davon gehalten */
    LONG held_ok;   /* gehalten und Daten kamen wieder (Fortsetzung nach Stau) */
    LONG held_cap;  /* gehalten bis zur Obergrenze (danach Original-Grenze) */
    LONG held_gone; /* gehalten, dann Abgang gemeldet bzw. Verbindung weg */
    LONG last_ok_ms;/* Dauer der zuletzt fortgesetzten (gehaltenen) Luecke */
    LONG gh[5];     /* beendete Luecken >= start_ms nach Laenge: < 5 s, < 15 s, < 30 s, < 60 s, >= 60 s (Daten kamen wieder
                     * bzw. Strom geschlossen) */
    /* W707 NET-POLISH: dieselben beendeten Luecken nach Phase (LNH_GP_*): ganz in der laufenden Mission, ueber einen
     * Wechsel Mission <-> ausserhalb (Laden/Start/Ende), ganz ausserhalb (Lobby/Menue/Debriefing), mit Host-Wechsel;
     * dazu fuer die Luecken in der Mission: Transport hoerte den Mitspieler auch nicht (Leitung) bzw. hoerte ihn (sein
     * Spiel stand) und die Laengen wie gh */
    LONG gp[LNH_GP_N];
    LONG gm[5];
    LONG last_ph, last_cause, last_ms; /* zuletzt beendete Luecke: Phase (LNH_GP_*), Ursache (LNH_GC_*), Dauer */
} locnet_hold_stats;
typedef struct locnet_hold_info {
    int active;          /* Stroeme, die gerade gehalten werden */
    int tracked;         /* Mitspieler-Stroeme insgesamt (bekannt, offen) */
    uint32_t vip;        /* laengste gehaltene Luecke: Mitspieler */
    int silent_ms;       /* ... Stille bisher */
    int left_ms;         /* ... Restzeit bis zur Obergrenze (Entfernen) */
    int last_ok_vip_set; /* 1 = seit der letzten Abfrage endete ein Halten mit Fortsetzung (vip in ok_vip) */
    uint32_t ok_vip;
    int ok_ms;           /* ... Dauer dieser Luecke */
} locnet_hold_info;
/* cap_ms <= 0 schaltet aus (Standard aus bis zum Aufruf). start_ms: Stille bis zum Halten; orig_ms: Restlauf der
 * Original-Grenze nach dem Halten. */
void locnet_hold_config(int start_ms, int cap_ms, int orig_ms);
int locnet_hold_enabled(void);
/* W784 LS-HITCH-DESYNC: Obergrenze (ms) fuer locnet_hold_config. Halten gilt fuer jeden Betrieb mit eigenem Transport
 * (online mit Treffpunkt, LAN-Modus, feste Mitspieler), denn nur der Transport weiss, ob ein Mitspieler gegangen ist
 * (BYE, Verbindungsende, LAN-Eintrag weg, Treffpunkt-Meldung). Ohne Transport (System Link ueber TCP) bzw.
 * hold_s <= 0 bleibt das Original (0 = aus). Die Stille-Regel des Spiels entscheidet auf jedem Client lokal nach
 * Abfragen, nicht im Lockstep: beim Haenger eines Clients bzw. einer Luecke in beiden Richtungen entfernt jeder den
 * anderen zu eigenen Ticks -> Aktiv-Masken verschieden, Lockstep laeuft auseinander (Befund W784). */
int locnet_hold_cap_for(int have_transport, int hold_s);
/* Eine select-Abfrage des Spiels auf genau einen Strom s (vip = Mitspieler, 0 = kein Mitspieler-Strom):
 * real_rd = select meldete lesbar. Rueckgabe 1 = als lesbar melden (Halten), 0 = Ergebnis unveraendert. */
int locnet_hold_poll(SOCKET s, uint32_t vip, unsigned long long now_ms, int real_rd, locnet_hold_peer_fn fn, void *ctx);
/* 1 = s wird gerade gehalten (recv: WSAEWOULDBLOCK statt zu warten, falls keine Daten anstehen). */
int locnet_hold_active(SOCKET s);
void locnet_hold_forget(SOCKET s);
void locnet_hold_get(locnet_hold_info *o, unsigned long long now_ms);
void locnet_hold_get_stats(locnet_hold_stats *o);
void locnet_hold_reset(void); /* Selbsttest: Tabelle und Zaehler leeren */
/* W707: Phase (LNH_PH_*) fuer neue Luecken bzw. das Ende laufender; ein Wechsel zaehlt als Uebergang */
void locnet_hold_set_phase(int ph);
/* W707: ein Host-Wechsel wurde gemeldet (laufende Luecken zaehlen als LNH_GP_HOST) */
void locnet_hold_note_hostmig(void);

/* W707 NET-POLISH: Leitungsqualitaet (rein, fuer F3/F11/Netzbericht). Ein Aussetzer = mindestens LNQ_OUT_MS ohne ein
 * Paket des Mitspielers bei bestehender Verbindung (Lebenszeichen alle 200 ms). Bewertung aus Verlust (Promille,
 * schlechtere Richtung), Schwankung (RTTVAR ms) und der Zeit seit dem letzten Aussetzer (< 0 = keiner):
 * LNQ_POOR ab 5 % Verlust, 60 ms Schwankung oder einem Aussetzer in den letzten 15 s; LNQ_UNSTABLE ab 1 % bzw. 25 ms.
 * Verlust und RTTVAR sind im Transport schon geglaettet (schnell hoch, langsam runter). */
#define LNQ_OUT_MS 1000
#define LNQ_OUT_RECENT_MS 15000
enum { LNQ_GOOD = 0, LNQ_UNSTABLE = 1, LNQ_POOR = 2 };
int locnet_line_grade(int loss_pm, int jit_ms, int since_out_ms);
