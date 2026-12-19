/* loc_net_selftest.c - W286 LOC-SYSLINK: Netz-Kern mit zwei Instanzen ueber Loopback.
 * Spielt den System-Link-Ablauf von LoC nach (LOC_RE1 §6): Suche per Broadcast auf
 * UDP 1201, Host-Info mit XNADDR zurueck, XNADDR -> IN_ADDR, Beitritt ueber UDP 1202,
 * TCP 1000 listen/connect/accept mit Rahmen bis 0x100C, VDP 1203, Sicherheitsregeln.
 * Nutzt eigene Adressen 127.0.0.21/.22 und Portbasis 30000 (stoert keine Spiellaeufe). */
#include "loc_net_core.h"
#include "loc_netsim.h"
#include "loc_tun.h"
#include "loc_route.h" /* W395 */
#include "sb_e2e.h"
#include "loc_guard.h"
#include "sb_tls.h"
#include <ws2tcpip.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "json_mini.h"
#include "sb_pausenet.h" /* W357 LOC-PAUSE-NET */
#include "loc_ray_rule.h" /* W724 LOC-GUARDPAGE */
#include "loc_vis_rule.h" /* W740 LOC-RASTER-GUARD */
#include "loc_wsel_rule.h" /* W752 LOC-CRASH-67C55 */
#include "loc_wpreset_file.h" /* W873 LOADOUT-DEFAULTS (Regeln, Datei-Kern, eingebaute VT-Tabellen) */
#include "loc_gnd_rule.h" /* W854 ISSUE-252 */
#include "loc_gnd.h" /* W885: LOC_GND_SITE + SHA-256 der Patchstelle */
#include "loc_bindack_rule.h" /* Sicherheitspruefung 13.12. N2 (W856): BIND_ACK-Fenster, Drossel */
#include "loc_commteam_rule.h" /* W760 LOC-VTSEL-DROP */
#include "loc_rule.h"     /* W420 LOC-CLIPDUMP */
#include "loc_botroster.h" /* W668 BOT-NEXT */
#include "loc_chat.h"     /* W437 LOC-CHAT */
#include "loc_assist.h"   /* W440 LOC-LOBBY-MODES */
#include "loc_lobbylist.h" /* W443 LOC-LOBBY-LIST */
#include "loc_lobbywidget.h" /* W460 LOC-LOBBY-WIDGET */
#include "loc_menuinfo.h"    /* W541 MENU-WIDGET */
#include "loc_json.h"        /* W907 OFF-SELFTEST: Mini-JSON-Leser (rein) */
#include "loc_theatre_geo.h" /* W541 */
#include "loc_lan.h"       /* W454 LOC-LAN-MODE */
#include "sb_sha256.h"
#include "loc_camp.h" /* W491 CAMP-CLIENT */
#include "loc_hostmig_prog.h" /* W520 HOSTMIG: Neuaufbau-Ablaeufe */
#include "sb_perfrep_core.h" /* W768 PERF-REPORT */
#include "loc_solo_rule.h" /* W555 SOLO-MODE: Entscheidungskern */
#include "sb_crashtel.h" /* W522 CRASH-TELEMETRY */
#include "loc_netwarn_rule.h" /* W726 NET-INDICATOR */
#include "loc_netpilots.h"    /* W788 NET-PANEL-PILOTS */

static int s_ok, s_n;
static int s_skip; /* W907: uebersprungene Transport-Gruppen (nur Notschalter-Bau ohne loc_tun) */
#define CHECK(c, msg)                                                   \
    do {                                                                \
        s_n++;                                                          \
        if (c) {                                                        \
            s_ok++;                                                     \
        } else {                                                        \
            printf("FEHLER: %s (Zeile %d)\n", msg, __LINE__);           \
        }                                                               \
    } while (0)
/* W494: CHECK mit Format-Argumenten */
#define CHECKF(c, ...)                                                  \
    do {                                                                \
        s_n++;                                                          \
        if (c) {                                                        \
            s_ok++;                                                     \
        } else {                                                        \
            printf("FEHLER: ");                                         \
            printf(__VA_ARGS__);                                        \
            printf(" (Zeile %d)\n", __LINE__);                          \
        }                                                               \
    } while (0)
#include "w824_campext_tests.h" /* W824 KAMP-K04: Erweiterungskanal (rein) */
#include "w845_campnote_tests.h" /* W845 KAMP-K34: Kaufablehnung/Beute (rein) */
#include "w911_lobbykey_tests.h" /* W911 CAMP-LOBBYKEY: Lobby-Schluessel (rein) */
#include "w924_itemroll_tests.h" /* W924 CAMP-ITEM-DROPS: item_roll (rein) */

static int s_verbose;
static volatile LONG s_lg_selfvip; /* W332: Logzeilen "dieselbe virtuelle Adresse" (Log-Flut durch Mitspieler) */
static volatile LONG s_lg_n; /* W332: alle Logzeilen (Log-Obergrenze) */
static volatile LONG s_lg_pibad, s_lg_piok; /* W788: Logzeilen "LOCPAIRS: ... ungueltig" / "... meldet seine Verbindungen" */
static volatile LONG s_lg_lanloop, s_lg_lanbc;  /* W831: "LOCLAN: LAN-Modus aktiv" nur Loopback / mit Broadcast */
static volatile LONG s_lg_lansolo;              /* W834: davon nur Loopback als Solo */
static volatile LONG s_lg_rebind, s_lg_remap;    /* W856: TEST-Zuordnungswechsel bzw. vom Client erkannt (BIND_ACK) */
static volatile LONG s_lg_rlretry;               /* W856: Relay erst bei einer Nachmessung erreicht */
static volatile LONG s_lg_tunloop, s_lg_tunany; /* W831: "LOCTUN: aktiv, UDP 127.0.0.1:..." / andere Bindung */
static int s_w869_verbose; /* W869: --w869 zeigt die Strom-Zeilen (LOCTUN: Strom ...) */
static void lg(const char *m)
{
    InterlockedIncrement(&s_lg_n);
    if (s_w869_verbose && strstr(m, "LOCTUN: Strom")) printf("  log: %s\n", m);
    if (strstr(m, "dieselbe virtuelle Adresse")) {
        InterlockedIncrement(&s_lg_selfvip);
    }
    if (strstr(m, "LOCTUN: TEST NAT-Zuordnung gewechselt")) InterlockedIncrement(&s_lg_rebind);   /* W856 */
    if (strstr(m, "LOCROUTE: Ping Relay") && strstr(m, "Nachmessung")) InterlockedIncrement(&s_lg_rlretry); /* W856 */
    if (strstr(m, "LOCLOBBY: NAT-Zuordnung beim Treffpunkt geaendert")) InterlockedIncrement(&s_lg_remap); /* W856 */
    if (strstr(m, "LOCPAIRS: ")) InterlockedIncrement(strstr(m, "ungueltig") ? &s_lg_pibad : &s_lg_piok); /* W788 */
    if (strstr(m, "LOCLAN: LAN-Modus aktiv")) InterlockedIncrement(strstr(m, "nur Loopback (") ? &s_lg_lanloop : &s_lg_lanbc); /* W831 */
    if (strstr(m, "LOCLAN: LAN-Modus aktiv") && strstr(m, "nur Loopback (Solo)")) InterlockedIncrement(&s_lg_lansolo); /* W834 */
    if (strstr(m, "LOCTUN: aktiv, UDP ")) InterlockedIncrement(strstr(m, "LOCTUN: aktiv, UDP 127.0.0.1:") ? &s_lg_tunloop : &s_lg_tunany); /* W831 */
    if (s_verbose) {
        printf("  [log] %s\n", m);
    }
}

static uint32_t ip4(const char *s)
{
    struct in_addr a;
    inet_pton(AF_INET, s, &a);
    return a.s_addr;
}

static struct sockaddr_in sa(uint32_t ip, uint16_t port)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = ip;
    a.sin_port = htons(port);
    return a;
}

/* wie LoC (FUN_0004E5E0/0004E6A0): UDP, bind INADDR_ANY:port, Broadcast, nicht blockierend */
static SOCKET game_udp(locnet *n, uint16_t port, int proto)
{
    struct sockaddr_in a = sa(INADDR_ANY, port);
    int one = 1;
    u_long nb = 1;
    SOCKET s = locnet_socket(n, AF_INET, SOCK_DGRAM, proto);
    if (s == INVALID_SOCKET) {
        return s;
    }
    if (locnet_bind(n, s, (struct sockaddr *)&a, sizeof a) != 0) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    locnet_setsockopt(n, s, SOL_SOCKET, SO_BROADCAST, (const char *)&one, 4);
    ioctlsocket(s, (long)0x8004667E, &nb);
    return s;
}

/* Polling wie im Spiel (select mit Timeout 0), hoechstens ~2 s */
/* W339: Test-Zustandspruefung - lehnt 0x38 ab und merkt sich den Absender */
static uint32_t s_w339_from;
static int w339_reject_38(uint16_t gp, const uint8_t *d, int n, uint32_t from_ip)
{
    if (gp == 1202 && n >= 2 && d[0] == 0x38 && d[1] == 0) {
        s_w339_from = from_ip;
        return 0;
    }
    return 1;
}

static int poll_recvfrom(locnet *n, SOCKET s, char *buf, int len, struct sockaddr_in *from)
{
    int t;
    for (t = 0; t < 200; t++) {
        fd_set r;
        struct timeval tv = {0, 0};
        FD_ZERO(&r);
        FD_SET(s, &r);
        if (select(0, &r, NULL, NULL, &tv) > 0 && __WSAFDIsSet(s, &r)) {
            int fl = sizeof *from;
            int k = locnet_recvfrom(n, s, buf, len, 0, (struct sockaddr *)from, &fl);
            if (k > 0) {
                return k;
            }
        }
        Sleep(10);
    }
    return -1;
}

static int recv_all(SOCKET s, char *buf, int len)
{
    int got = 0, t;
    for (t = 0; t < 400 && got < len; t++) {
        fd_set r;
        struct timeval tv = {0, 0};
        FD_ZERO(&r);
        FD_SET(s, &r);
        if (select(0, &r, NULL, NULL, &tv) > 0) {
            int k = recv(s, buf + got, len - got, 0);
            if (k <= 0) {
                break;
            }
            got += k;
        } else {
            Sleep(5);
        }
    }
    return got;
}

/* ---------- W322 LOC-NETLAT: Verzoegerungsstufe ---------- */
static double now_ms(void)
{
    LARGE_INTEGER q, f;
    QueryPerformanceCounter(&q);
    QueryPerformanceFrequency(&f);
    return (double)q.QuadPart * 1000.0 / (double)f.QuadPart;
}

static void frame(char *b, int seq)
{
    memset(b, 0, 26);
    b[0] = 0x34; /* W334: gueltiger Lockstep-Rahmen (n = 1 -> 26 B), sonst verwirft der Gastfilter */
    b[4] = 1;
    memcpy(b + 6, &seq, 4);
}

/* n Rahmen a 26 B empfangen (Polling wie im Spiel), Ankunftszeit und Folgenummer je Rahmen */
static int recv_frames(SOCKET s, int n, double *arr, int *seq, int timeout_ms, int *eof)
{
    char b[26 * 64];
    int have = 0, fr = 0;
    double t0 = now_ms();
    if (eof) *eof = 0;
    while (fr < n && now_ms() - t0 < timeout_ms) {
        fd_set r;
        struct timeval tv = {0, 0};
        FD_ZERO(&r);
        FD_SET(s, &r);
        if (select(0, &r, NULL, NULL, &tv) > 0) {
            int k = recv(s, b + have, (int)sizeof b - have, 0);
            double t = now_ms();
            if (k <= 0) {
                if (eof && k == 0) *eof = 1;
                break;
            }
            have += k;
            while (have >= 26 && fr < n) {
                arr[fr] = t;
                memcpy(&seq[fr], b + 6, 4);
                fr++;
                memmove(b, b + 26, (size_t)(have - 26));
                have -= 26;
            }
        } else {
            Sleep(0);
        }
    }
    return fr;
}

static locnetsim *sim_on(locnet *n, const char *spec)
{
    locnetsim_cfg c;
    char err[96];
    if (n->sim) {
        locnetsim_stop(n->sim);
        n->sim = NULL;
    }
    if (!locnetsim_parse(spec, &c, err, (int)sizeof err)) {
        printf("FEHLER: loc_netsim=%s (%s)\n", spec, err);
        return NULL;
    }
    n->sim = locnetsim_start(&c, lg);
    return n->sim;
}

/* Profiltabelle gegen poc-native/net/netsim/profiles.json (falls auffindbar) */
static double json_num(const char *obj, const char *end, const char *key, double dflt)
{
    char k[40];
    const char *p;
    _snprintf_s(k, sizeof k, _TRUNCATE, "\"%s\"", key);
    p = strstr(obj, k);
    if (!p || p > end) return dflt;
    p = strchr(p + strlen(k), ':');
    return p ? atof(p + 1) : dflt;
}

static void netsim_profiles_vs_json(void)
{
    static const char *paths[] = {"../net/netsim/profiles.json", "../../net/netsim/profiles.json",
                                  "../../../net/netsim/profiles.json", "poc-native/net/netsim/profiles.json"};
    static char txt[16384];
    FILE *f = NULL;
    size_t len;
    int i, bad = 0;
    for (i = 0; i < 4 && !f; i++) fopen_s(&f, paths[i], "rb");
    if (!f) {
        printf("Hinweis: profiles.json nicht gefunden - Profilabgleich uebersprungen\n");
        return;
    }
    len = fread(txt, 1, sizeof txt - 1, f);
    fclose(f);
    txt[len] = 0;
    for (i = 0; i < locnetsim_profile_count(); i++) {
        const char *nm = locnetsim_profile_name(i), *p, *prof = strstr(txt, "\"profiles\""), *e;
        char k[48];
        locnetsim_cfg c;
        memset(&c, 0, sizeof c);
        locnetsim_profile(nm, &c);
        _snprintf_s(k, sizeof k, _TRUNCATE, "\"%s\":", nm);
        p = prof ? strstr(prof, k) : NULL;
        e = p ? strchr(p, '}') : NULL;
        if (p && e && strstr(p, "\"ge\"") && strstr(p, "\"ge\"") < e) e = strchr(e + 1, '}'); /* ge-Unterobjekt */
        if (!p || !e || fabs(json_num(p, e, "rtt_ms", -1) - c.rtt_ms) > 1e-6 ||
            fabs(json_num(p, e, "jitter_ms", 0) - c.jitter_ms) > 1e-6 ||
            fabs(json_num(p, e, "loss_pct", 0) - c.loss_pct) > 1e-6 ||
            fabs(json_num(p, e, "p_gb", 0) - c.ge_p_gb) > 1e-9) {
            printf("FEHLER: Profil %s weicht von profiles.json ab\n", nm);
            bad++;
        }
    }
    CHECK(bad == 0, "eingebaute Profile = profiles.json (rtt/jitter/loss/ge)");
}

static void netsim_tests(void)
{
    locnet A, B;
    locnetsim_cfg c;
    char err[96], b[200];
    SOCKET blis, acon, bacc = INVALID_SOCKET;
    double tsend[32], arr[32], mn = 1e9, mx = 0, t0;
    int seq[32], i, k = 0, ok, eof = 0;

    /* Schluessel */
    CHECK(locnetsim_parse("", &c, err, 96) == 0, "loc_netsim leer = aus");
    CHECK(locnetsim_parse("dsl", &c, err, 96) == 1 && c.rtt_ms == 30 && c.jitter_ms == 2 && c.nagle == 1,
          "loc_netsim=dsl -> eu-eu (30 ms, Jitter 2), Nagle an");
    CHECK(locnetsim_parse("dsl", &c, err, 96) == 1 && c.nagle_set == 0, "nagle ohne Angabe folgt loc_net_nodelay");
    CHECK(locnetsim_parse("eu-jp,nagle:0", &c, err, 96) == 1 && c.rtt_ms == 250 && c.nagle == 0 && c.nagle_set,
          "Profil + Einzelwert (eu-jp, nagle:0)");
    CHECK(locnetsim_parse("nagle:0,wlan", &c, err, 96) == 1 && c.nagle == 0 && c.ge_p_gb > 0 && c.reorder == 1,
          "Einzelwert vor Profil bleibt erhalten (wlan = mobile-bad)");
    CHECK(locnetsim_parse("rtt:300,jitter:20,loss:1,bw:500", &c, err, 96) == 1 && c.rtt_ms == 300 &&
              c.jitter_ms == 20 && c.loss_pct == 1 && c.bw_kbps == 500,
          "Einzelwerte rtt/jitter/loss/bw");
    CHECK(locnetsim_parse("rtt:100,ramp:60>800/120>1600", &c, err, 96) == 1 && c.ramp_n == 2 && c.ramp_s[1] == 120 &&
              c.ramp_rtt[1] == 1600,
          "Stufen (ramp)");
    CHECK(locnetsim_parse("gibtsnicht", &c, err, 96) == 0 && err[0], "unbekanntes Profil abgelehnt");
    CHECK(locnetsim_parse("rtt:-5", &c, err, 96) == 0, "negativer Wert abgelehnt");
    netsim_profiles_vs_json();

    /* Verbindung A -> B (A verzoegert seine ausgehenden Daten) */
    CHECK(locnet_init(&A, "127.0.0.31", 32000, "127.0.0.32", 10, lg) == 1 &&
              locnet_init(&B, "127.0.0.32", 32000, "127.0.0.31", 10, lg) == 1,
          "Netzsim: Instanzen A/B");
    {
        struct sockaddr_in l = sa(INADDR_ANY, 1000), to = sa(B.self_ip, 1000);
        u_long nb = 1;
        blis = locnet_socket(&B, AF_INET, SOCK_STREAM, IPPROTO_TCP);
        locnet_bind(&B, blis, (struct sockaddr *)&l, sizeof l);
        listen(blis, 5);
        ioctlsocket(blis, (long)0x8004667E, &nb);
        A.nodelay = 1; /* loc_net_nodelay=1 (Standard) */
        B.nodelay = 1;
        acon = locnet_socket(&A, AF_INET, SOCK_STREAM, IPPROTO_TCP);
        locnet_connect(&A, acon, (struct sockaddr *)&to, sizeof to);
        for (i = 0; i < 200 && bacc == INVALID_SOCKET; i++) {
            bacc = locnet_accept(&B, blis, NULL, NULL);
            if (bacc == INVALID_SOCKET) Sleep(5);
        }
    }
    CHECK(bacc != INVALID_SOCKET, "Netzsim: TCP verbunden");
    {
        BOOL nd1 = FALSE, nd2 = FALSE;
        int l1 = sizeof nd1, l2 = sizeof nd2;
        getsockopt(acon, IPPROTO_TCP, TCP_NODELAY, (char *)&nd1, &l1);
        getsockopt(bacc, IPPROTO_TCP, TCP_NODELAY, (char *)&nd2, &l2);
        CHECK(nd1 && nd2, "loc_net_nodelay: TCP_NODELAY auf connect- und accept-Socket");
    }

    /* 1) Ablaufzeit + Reihenfolge trotz Jitter: RTT 200 (je Richtung 100), Jitter 30 */
    sim_on(&A, "rtt:200,jitter:30,seed:7,nagle:0");
    for (i = 0; i < 20; i++) {
        frame(b, i);
        tsend[i] = now_ms();
        k = locnet_send(&A, acon, b, 26, 0); /* Folge ohne Pause, Empfang danach */
    }
    CHECK(k == 26, "Netzsim: send nimmt den Rahmen sofort an");
    k = recv_frames(bacc, 20, arr, seq, 3000, NULL);
    ok = (k == 20);
    for (i = 0; i < k; i++) {
        double d = arr[i] - tsend[i];
        if (seq[i] != i) ok = 0;
        if (d < mn) mn = d;
        if (d > mx) mx = d;
    }
    CHECK(ok, "Netzsim TCP: alle 20 Rahmen vollstaendig und in Reihenfolge (Jitter sortiert nicht um)");
    CHECK(mn >= 99.0, "Netzsim TCP: kein Rahmen vor Ablauf der halben RTT (100 ms) gemeldet");
    CHECK(mx < 260.0 && mx - mn > 5.0, "Netzsim TCP: Jitter wirkt (Streuung > 5 ms), obere Grenze plausibel");
    printf("Netzsim TCP: Verweildauer %.1f..%.1f ms (Soll >= 100)\n", mn, mx);

    /* 2) Nagle-Modell: zweiter kleiner Rahmen wartet auf das ACK des ersten (RTT 100) */
    sim_on(&A, "rtt:100");
    t0 = now_ms();
    frame(b, 100);
    locnet_send(&A, acon, b, 26, 0);
    Sleep(10);
    frame(b, 101);
    locnet_send(&A, acon, b, 26, 0);
    k = recv_frames(bacc, 2, arr, seq, 2000, NULL);
    CHECK(k == 2 && seq[0] == 100 && seq[1] == 101 && arr[0] - t0 >= 49.0 && arr[0] - t0 < 90.0 &&
              arr[1] - t0 >= 148.0,
          "Netzsim Nagle: Rahmen 1 nach 50 ms, Rahmen 2 erst nach ACK (>= 150 ms)");
    CHECK(locnetsim_get_stats(A.sim)->nagle_held >= 1, "Netzsim Nagle: Zaehler");
    printf("Netzsim Nagle: %.1f / %.1f ms\n", arr[0] - t0, k == 2 ? arr[1] - t0 : -1.0);

    /* 3) TCP-Verlust = Neuuebertragung nach RTO, Strom bleibt geordnet und vollstaendig */
    sim_on(&A, "rtt:20,loss:30,seed:3,nagle:0");
    for (i = 0; i < 30; i++) {
        frame(b, 200 + i);
        tsend[i] = now_ms();
        locnet_send(&A, acon, b, 26, 0);
    }
    k = recv_frames(bacc, 30, arr, seq, 8000, NULL);
    ok = (k == 30);
    mx = 0;
    for (i = 0; i < k; i++) {
        if (seq[i] != 200 + i) ok = 0;
        if (arr[i] - tsend[i] > mx) mx = arr[i] - tsend[i];
    }
    CHECK(ok && locnetsim_get_stats(A.sim)->tcp_retx > 0 && mx >= 200.0,
          "Netzsim TCP-Verlust: vollstaendig + geordnet, Neuuebertragung nach RTO >= 200 ms");

    /* 4) Bandbreite: 104 B bei 8 kbit/s = (104+40)*8/8 = 144 ms */
    sim_on(&A, "rtt:0,bw:8,nagle:0");
    t0 = now_ms();
    frame(b, 300);
    frame(b + 26, 301);
    frame(b + 52, 302);
    frame(b + 78, 303);
    locnet_send(&A, acon, b, 104, 0);
    k = recv_frames(bacc, 4, arr, seq, 2000, NULL);
    CHECK(k == 4 && arr[3] - t0 >= 143.0, "Netzsim Bandbreite: Serialisierung (>= 144 ms fuer 104+40 B bei 8 kbit/s)");

    /* 5) UDP: Verzoegerung und Verlust */
    {
        SOCKET ua = game_udp(&A, 1202, IPPROTO_UDP), ub = game_udp(&B, 1202, IPPROTO_UDP);
        struct sockaddr_in to = sa(B.self_ip, 1202), fr;
        int got = 0;
        LONG lost;
        sim_on(&A, "rtt:160");
        t0 = now_ms();
        locnet_sendto(&A, ua, "\x05\x00\x00\x00", 4, 0, (struct sockaddr *)&to, sizeof to);
        while (now_ms() - t0 < 1000 && !got) {
            int fl = sizeof fr;
            if (locnet_recvfrom(&B, ub, b, sizeof b, 0, (struct sockaddr *)&fr, &fl) == 4) got = 1;
            else Sleep(0);
        }
        CHECK(got && now_ms() - t0 >= 79.0, "Netzsim UDP: Datagramm nach >= 80 ms (halbe RTT)");
        sim_on(&A, "loss:50,rtt:0,seed:1");
        for (i = 0; i < 40; i++) {
            locnet_sendto(&A, ua, "\x05\x00\x00\x00", 4, 0, (struct sockaddr *)&to, sizeof to);
        }
        Sleep(100);
        got = 0;
        for (i = 0; i < 100; i++) {
            int fl = sizeof fr;
            if (locnet_recvfrom(&B, ub, b, sizeof b, 0, (struct sockaddr *)&fr, &fl) == 4) got++;
        }
        lost = locnetsim_get_stats(A.sim)->udp_lost;
        CHECK(lost > 5 && got == 40 - lost, "Netzsim UDP-Verlust: verlorene Datagramme fehlen, Rest kommt an");
        sim_on(&A, "loss:50,uloss:0,rtt:0,seed:1");
        for (i = 0; i < 20; i++) {
            locnet_sendto(&A, ua, "\x05\x00\x00\x00", 4, 0, (struct sockaddr *)&to, sizeof to);
        }
        Sleep(100);
        got = 0;
        for (i = 0; i < 100; i++) {
            int fl = sizeof fr;
            if (locnet_recvfrom(&B, ub, b, sizeof b, 0, (struct sockaddr *)&fr, &fl) == 4) got++;
        }
        CHECK(got == 20 && locnetsim_get_stats(A.sim)->udp_lost == 0, "Netzsim uloss:0: UDP ohne Verlust trotz loss");
        closesocket(ua);
        closesocket(ub);
    }

    /* 6) closesocket mit offenen Sendungen: erst zustellen, dann geordnetes Ende */
    sim_on(&A, "rtt:200,nagle:0");
    t0 = now_ms();
    frame(b, 400);
    locnet_send(&A, acon, b, 26, 0);
    CHECK(locnet_closesocket(&A, acon) == 0, "Netzsim: closesocket kehrt sofort zurueck");
    k = recv_frames(bacc, 1, arr, seq, 2000, NULL);
    CHECK(k == 1 && seq[0] == 400 && arr[0] - t0 >= 99.0, "Netzsim: offener Rahmen kommt nach dem Schliessen noch an");
    k = recv_frames(bacc, 1, arr, seq, 2000, &eof);
    CHECK(k == 0 && eof, "Netzsim: danach Verbindungsende (recv 0)");

    closesocket(bacc);
    closesocket(blis);
    locnet_shutdown(&A); /* stoppt die Stufe */
    locnet_shutdown(&B);
}


/* ---------- W878 TEST-PORTS: feste Testports ausserhalb der Windows-Portreservierungen ----------
 * Windows reserviert Portbloecke je Protokoll (Hyper-V/WSL/Docker; "netsh int ipv4 show excludedportrange
 * protocol=tcp|udp", nach jedem Neustart anders), und zwar aus dem dynamischen Bereich 49152..65535; dort vergibt es
 * auch die Port-0-Nummern fortlaufend fuer alle Prozesse. Ein fester Testport dort scheitert zufaellig (10013 gesperrt,
 * 10048 belegt). Regel: feste Testports (Basis + 0..999, Transport, LAN, Stellvertreter + 0..999) liegen unter
 * ST_DYN_LO. Wer Instanzen mit vorab bekannten Ports startet (tun_pair_start, W454-LAN, W788), holt die Basis ueber
 * st_base(): Bind-Probe der genutzten Ports, bei 10013/10048 naechster Kandidat (feste Einzelreservierung,
 * zweiter Selbsttest in einem anderen Worktree). Einzelinstanzen ohne Gegenueber nutzen feste Werte unter ST_DYN_LO. */
#define ST_DYN_LO 49152
#define ST_TRIES 8

/* 1 = UDP und TCP auf 127.0.0.1:port bindbar (exklusiv, d. h. auch kein Platzhalter-Bind fremd), 0 = 10013/10048
 * (ausweichen), -1 = anderer Fehler */
static int st_port_free(int port)
{
    static int wsa;
    int k, r = 1;
    if (!wsa) { /* Laborpfade (--lobby, --punch) rufen st_base vor dem ersten locnet_init */
        WSADATA wd;
        wsa = WSAStartup(MAKEWORD(2, 2), &wd) == 0 ? 1 : -1;
    }
    for (k = 0; k < 2 && r == 1; k++) {
        SOCKET s = socket(AF_INET, k ? SOCK_STREAM : SOCK_DGRAM, k ? IPPROTO_TCP : IPPROTO_UDP);
        struct sockaddr_in a = sa(htonl(INADDR_LOOPBACK), (uint16_t)port);
        BOOL on = TRUE;
        if (s == INVALID_SOCKET) return -1;
        setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&on, sizeof on);
        if (bind(s, (struct sockaddr *)&a, sizeof a) != 0) {
            int e = WSAGetLastError();
            r = (e == WSAEACCES || e == WSAEADDRINUSE) ? 0 : -1;
        }
        closesocket(s);
    }
    return r;
}

/* Basis fuer Instanzen mit vorab bekannten Ports: want, sonst want + k * step (k < ST_TRIES). offs = genutzte Ports
 * relativ zur Basis (UDP und TCP geprueft). Reicht ein Kandidat in den dynamischen Bereich, rutscht er 20000 tiefer.
 * Ohne freien Kandidaten bleibt want (der Fall meldet dann den echten Fehler). */
static int st_base(int want, int step, const int *offs, int n)
{
    int k, i, top = 0;
    for (i = 0; i < n; i++) if (offs[i] > top) top = offs[i];
    for (k = 0; k < ST_TRIES; k++) {
        int b = want + k * step, ok = 1;
        while (b + top >= ST_DYN_LO) b -= 20000;
        for (i = 0; i < n && ok; i++) ok = st_port_free(b + offs[i]) == 1;
        if (ok) {
            if (k) printf("W878: Testports ab Basis %d belegt/gesperrt -> Basis %d\n", want, b);
            else if (b != want) printf("W878: Basis %d reicht in den dynamischen Bereich -> Basis %d\n", want, b);
            return b;
        }
    }
    printf("W878: keine freie Basis ab %d (%d Kandidaten)\n", want, ST_TRIES);
    return want;
}

/* tun_pair_start: Spielports (Basis + 0/201/202/262/263), Transport (Basis + 900/901), Stellvertreter (Basis + 3000 ff.) */
static const int k_st_pair_offs[] = {0, 201, 202, 262, 263, 900, 901, 3000, 3201, 3202, 3262, 3263};
#define ST_PAIR_NOFFS ((int)(sizeof k_st_pair_offs / sizeof k_st_pair_offs[0]))

/* ---------- W324 LOC-NETPLAY: eigener UDP-Transport ---------- */
typedef struct tun_pair {
    locnet A, B;
    int ok;
    int base; /* W878: tatsaechlich genutzte Basis (st_base) */
} tun_pair;

static char s_auth_a[180], s_auth_b[180]; /* W328: --auth-a/--auth-b "account:exp:G-hex[:PC-Hash]" (W826) */
static char s_spki[80];                     /* W334: --spki <hex64> = Pin des (Loopback-)Testtreffpunkts */
static char s_rsim_a[256], s_rsim_b[256];   /* W395: --rsim/--rsim-a/--rsim-b (loc_route_sim je Seite) */
static int s_open_hold = -1;                /* W409: >= 0 = open_hold_ms beider Seiten in tun_pair_start */
static int s_hold_start = -1;              /* W869: >= 0 = open_hold_start_ms beider Seiten */
static int s_w869_sim;                      /* W869 TEST: 1 = B startet (Spielschleife lebt, Zustand 0x30), 2 = nur 500 ms,
                                             * 3 = lebt, Zustand 0x0A (nicht Startablauf) */
static int s_w869_lim = -1;                 /* W869: erwartete Halte-Grenze (>= 0 statt hold) */
static int s_refuse_b;                      /* W409 TEST: test_refuse_ms nur bei B (connect wie unter Linux sofort abgelehnt) */
static int s_ver_check;                     /* W420 TEST: Versionspruefung im HELLO ohne Treffpunkt */
static char s_ver_a[16], s_ver_b[16];       /* W420 TEST: Versionen je Seite ("-" = ohne Feld) */
/* W521 NETPATHS: NAT-Nachbildung je Seite fuer das Durchstich-Labor (--punch) */
static int s_natf_a, s_natf_b, s_skew_a, s_skew_b, s_legacy, s_v6loop, s_pdelay_b;
static int s_rebind_a, s_bind_legacy; /* W856: A wechselt die NAT-Zuordnung nach dem Binden; Bindung wie vor W856 */

/* Zwei Instanzen mit Transport (feste Mitspieler oder Treffpunkt). simspec: Stufe auf beiden (NULL = aus). */
static int tun_pair_start(tun_pair *P, int base, const char *simspec, const char *lobby, int nodirect, int red)
{
    loctun_cfg ca, cb;
    char ipa[16], ipb2[16];
    int i;
    memset(P, 0, sizeof *P);
    P->base = base = st_base(base, 100, k_st_pair_offs, ST_PAIR_NOFFS); /* W878 */
    _snprintf_s(ipa, sizeof ipa, _TRUNCATE, "127.0.0.%d", 31 + (base / 100) % 40);
    _snprintf_s(ipb2, sizeof ipb2, _TRUNCATE, "127.0.0.%d", 71 + (base / 100) % 40);
    if (!locnet_init(&P->A, lobby ? "random" : ipa, base, "none", 10, lg)) return 0;
    if (!locnet_init(&P->B, lobby ? "random" : ipb2, base, "none", 10, lg)) return 0;
    if (simspec) {
        sim_on(&P->A, simspec);
        sim_on(&P->B, simspec);
    }
    loctun_cfg_default(&ca);
    loctun_cfg_default(&cb);
    ca.proxy_base = cb.proxy_base = (uint16_t)(base + 3000);
    ca.red_fixed = cb.red_fixed = red;
    ca.nodirect = cb.nodirect = nodirect;
    if (s_open_hold >= 0) ca.open_hold_ms = cb.open_hold_ms = s_open_hold; /* W409 */
    if (s_hold_start >= 0) ca.open_hold_start_ms = cb.open_hold_start_ms = s_hold_start; /* W869 */
    cb.test_refuse_ms = s_refuse_b;
    ca.ver_check = cb.ver_check = s_ver_check; /* W420 */
    strcpy_s(ca.ver_test, sizeof ca.ver_test, s_ver_a);
    strcpy_s(cb.ver_test, sizeof cb.ver_test, s_ver_b);
    if (lobby) {
        char room[33];
        _snprintf_s(room, sizeof room, _TRUNCATE, "selftest-%lu", GetCurrentProcessId() % 100000u);
        ca.allow_public = cb.allow_public = 1; /* wie loc_net.c: mit Treffpunkt auch oeffentliche Adressen */
        strcpy_s(ca.lobby, sizeof ca.lobby, lobby);
        strcpy_s(cb.lobby, sizeof cb.lobby, lobby);
        strcpy_s(ca.room, sizeof ca.room, room);
        strcpy_s(cb.room, sizeof cb.room, room);
        strcpy_s(ca.role, sizeof ca.role, "host");
        strcpy_s(cb.role, sizeof cb.role, "join");
        strcpy_s(ca.pilot, sizeof ca.pilot, "TestA");
        strcpy_s(cb.pilot, sizeof cb.pilot, "TestB");
        strcpy_s(ca.auth, sizeof ca.auth, s_auth_a); /* W328: Konten (leer = Gast) */
        strcpy_s(cb.auth, sizeof cb.auth, s_auth_b);
        strcpy_s(ca.spki, sizeof ca.spki, s_spki); /* W334: TLS-Pin des Testtreffpunkts */
        strcpy_s(cb.spki, sizeof cb.spki, s_spki);
        strcpy_s(ca.route_sim, sizeof ca.route_sim, s_rsim_a); /* W395 TEST: Wege mit eigener Verzoegerung */
        strcpy_s(cb.route_sim, sizeof cb.route_sim, s_rsim_b);
        ca.nat_filter = s_natf_a; /* W521 TEST: NAT-Nachbildung */
        cb.nat_filter = s_natf_b;
        ca.cand_skew = s_skew_a;
        cb.cand_skew = s_skew_b;
        ca.map_skew = s_skew_b ? 1 : 0; /* W751: B sieht A versetzt = A hinter symmetrischem NAT (Zuordnung je Relay anders) */
        cb.map_skew = s_skew_a ? 1 : 0;
        ca.punch_legacy = cb.punch_legacy = s_legacy;
        ca.v6_loop = cb.v6_loop = s_v6loop == 1; /* 1 = ::1 (TEST), 2 = echte globale Adresse dieses Rechners */
        ca.ipv6 = cb.ipv6 = s_v6loop != 0;
        cb.punch_delay_ms = s_pdelay_b;
        ca.nat_rebind_ms = s_rebind_a; /* W856 TEST */
        ca.bind_legacy = cb.bind_legacy = s_bind_legacy;
    } else {
        ca.port = (uint16_t)(base + 900);
        cb.port = (uint16_t)(base + 901);
        _snprintf_s(ca.peers, sizeof ca.peers, _TRUNCATE, "127.0.0.1:%d", base + 901);
        _snprintf_s(cb.peers, sizeof cb.peers, _TRUNCATE, "127.0.0.1:%d", base + 900);
    }
    P->A.tun = loctun_start(&ca, &P->A, P->A.sim, lg);
    if (lobby && P->A.tun) {
        /* W334: Host legt eine Lobby mit Raumcode an (Standard); B tritt mit dem Code bei */
        for (i = 0; i < 1000 && !loctun_lobby_code(P->A.tun, cb.code, sizeof cb.code); i++) Sleep(10);
        printf("Treffpunkt: Raumcode %s\n", cb.code[0] ? "erhalten" : "FEHLT");
        if (s_rebind_a) Sleep(s_rebind_a + 400); /* W856: Zuordnung von A wechselt, bevor B beitritt (lange im Menue) */
    }
    P->B.tun = loctun_start(&cb, &P->B, P->B.sim, lg);
    if (!P->A.tun || !P->B.tun) return 0;
    for (i = 0; i < (lobby ? 1500 : 500); i++) {
        if (loctun_links_up(P->A.tun) == 1 && loctun_links_up(P->B.tun) == 1 && P->A.npeers == 1 &&
            P->B.npeers == 1) {
            P->ok = 1;
            return 1;
        }
        Sleep(10);
    }
    return 0;
}

static void tun_pair_stop(tun_pair *P)
{
    locnet_shutdown(&P->A);
    locnet_shutdown(&P->B);
}

/* TCP 1000 ueber den Transport: B lauscht, A verbindet zur vip von B. */
static int tun_tcp(tun_pair *P, SOCKET *acon, SOCKET *bacc, SOCKET *blis)
{
    struct sockaddr_in l = sa(INADDR_ANY, 1000), to = sa(P->B.self_ip, 1000);
    u_long nb = 1;
    int i;
    *blis = locnet_socket(&P->B, AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (locnet_bind(&P->B, *blis, (struct sockaddr *)&l, sizeof l) != 0 || listen(*blis, 5) != 0) return 0;
    ioctlsocket(*blis, (long)0x8004667E, &nb);
    *acon = locnet_socket(&P->A, AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (locnet_connect(&P->A, *acon, (struct sockaddr *)&to, sizeof to) != 0) return 0;
    *bacc = INVALID_SOCKET;
    for (i = 0; i < 300 && *bacc == INVALID_SOCKET; i++) {
        struct sockaddr_in r;
        int rl = sizeof r;
        *bacc = locnet_accept(&P->B, *blis, (struct sockaddr *)&r, &rl);
        if (*bacc != INVALID_SOCKET) {
            CHECK(r.sin_addr.s_addr == P->A.self_ip, "Transport: accept meldet die virtuelle Adresse von A");
        } else {
            Sleep(10);
        }
    }
    return *bacc != INVALID_SOCKET;
}

/* n Lockstep-Rahmen (26 B) im Abstand gap_ms von s nach r: geordnet, vollstaendig, groesster Abstand.
 * Der Empfang laeuft gleichzeitig in einem eigenen Thread (Ankunftszeiten wie im Spiel). */
typedef struct tf_rx {
    SOCKET r;
    int n, got;
    double arr[400];
    int seq[400];
} tf_rx;

static DWORD WINAPI tf_rx_thread(LPVOID p)
{
    tf_rx *x = (tf_rx *)p;
    x->got = recv_frames(x->r, x->n, x->arr, x->seq, 15000, NULL);
    return 0;
}

static int s_tf_over; /* Abstaende > 2*gap+30 ms (Haenger im Kleinen) */
static int tun_frames(SOCKET s, SOCKET r, int n, int gap_ms, double *maxgap, int *inorder)
{
    static tf_rx x;
    HANDLE th;
    int i;
    char b[26];
    double t0;
    if (n > 400) n = 400;
    memset(&x, 0, sizeof x);
    x.r = r;
    x.n = n;
    th = CreateThread(NULL, 0, tf_rx_thread, &x, 0, NULL);
    t0 = now_ms();
    for (i = 0; i < n; i++) {
        frame(b, i);
        send(s, b, 26, 0);
        while (now_ms() - t0 < (double)(i + 1) * gap_ms) Sleep(0); /* Sleep(1) waere ohne Fenster 15,6 ms */
    }
    s_tf_over = 0;
    WaitForSingleObject(th, 20000);
    CloseHandle(th);
    *inorder = 1;
    *maxgap = 0;
    for (i = 0; i < x.got; i++) {
        if (x.seq[i] != i) *inorder = 0;
        if (i > 0 && x.arr[i] - x.arr[i - 1] > *maxgap) *maxgap = x.arr[i] - x.arr[i - 1];
        if (i > 0 && x.arr[i] - x.arr[i - 1] > 2.0 * gap_ms + 30.0) {
            s_tf_over++;
            if (s_verbose) printf("  Abstand vor Rahmen %d: %.1f ms\n", i, x.arr[i] - x.arr[i - 1]);
        }
    }
    return x.got;
}

static void tun_tests(void)
{
    tun_pair P;
    SOCKET a1201, b1201, acon, bacc, blis;
    static char buf[0x1100], big[0x100C];
    struct sockaddr_in from;
    int k, i, path = 0, red = 0, inorder;
    uint32_t vip = 0;
    double srtt = 0, maxgap;
    char relay[24];
    int red_over = 0;

    /* Schluessel/Regeln ohne Netz */
    {
        locnet X;
        loctun *t;
        loctun_cfg c;
        CHECK(locnet_init(&X, "random", 34000, "none", 10, lg) == 1, "Transport: loc_net_addr=random startet");
        CHECK((ntohl(X.self_ip) >> 22) == (0x7F400000u >> 22) && X.npeers == 0,
              "Transport: Zufallsadresse in 127.64/10, keine Mitspielerliste (none)");
        loctun_cfg_default(&c);
        strcpy_s(c.peers, sizeof c.peers, "8.8.8.8:5000");
        t = loctun_start(&c, &X, NULL, lg);
        CHECK(t != NULL, "Transport startet");
        Sleep(300);
        CHECK(t && loctun_links_up(t) == 0 && !loctun_link_info(t, 0, NULL, NULL, NULL, NULL, NULL, 0),
              "Transport: oeffentlicher Mitspieler ohne Treffpunkt abgelehnt");
        CHECK(t && loctun_dgram(t, ip4("127.0.0.99"), 1201, 1201, "x", 1) == -1,
              "Transport: Datagramm an unbekannte vip verworfen");
        X.tun = t;
        locnet_shutdown(&X);
    }

    /* 1) ohne Stoerung: Suche, Antwort, TCP-Rahmen bis 0x100C */
    CHECK(tun_pair_start(&P, 36000, NULL, NULL, 0, 0), "Transport: Verbindung A<->B steht (Durchstich + HELLO)");
    if (!P.ok) {
        tun_pair_stop(&P);
        return;
    }
    CHECK(loctun_link_info(P.A.tun, 0, &path, &srtt, &red, &vip, relay, sizeof relay) && path == 1 &&
              vip == P.B.self_ip,
          "Transport: A sieht B unter dessen Adresse, Weg direkt");
    CHECK(P.A.npeers == 1 && P.A.peers[0].ip == P.B.self_ip && P.A.peers[0].base == 39000,
          "Transport: Mitspielerliste = vip mit Stellvertreter-Basis");
    CHECK(locnet_addr_known(&P.A, P.B.self_ip) && locnet_addr_known(&P.A, P.A.self_ip) &&
              !locnet_addr_known(&P.A, ip4("127.0.0.99")) && !locnet_addr_known(&P.A, ip4("192.168.1.7")),
          "W334: XNet-HLE gibt nur eigene/verbundene Adressen heraus (fremde -> Fehler)");
    a1201 = game_udp(&P.A, 1201, IPPROTO_UDP);
    b1201 = game_udp(&P.B, 1201, IPPROTO_UDP);
    {
        struct sockaddr_in bc = sa(INADDR_BROADCAST, 1201);
        memset(buf, 0, 0x14);
        buf[0] = 1;
        k = locnet_sendto(&P.A, a1201, buf, 0x14, 0, (struct sockaddr *)&bc, sizeof bc);
        CHECK(k == 0x14, "Transport: Broadcast-Suche angenommen");
    }
    k = poll_recvfrom(&P.B, b1201, buf, sizeof buf, &from);
    CHECK(k == 0x14 && buf[0] == 1 && from.sin_addr.s_addr == P.A.self_ip && ntohs(from.sin_port) == 1201,
          "Transport: B empfaengt die Suche von A:1201 (aus Spielsicht)");
    memset(buf, 0, 100);
    buf[0] = 2;
    k = locnet_sendto(&P.B, b1201, buf, 100, 0, (struct sockaddr *)&from, sizeof from);
    k = poll_recvfrom(&P.A, a1201, buf, sizeof buf, &from);
    CHECK(k == 100 && buf[0] == 2 && from.sin_addr.s_addr == P.B.self_ip && ntohs(from.sin_port) == 1201,
          "Transport: Antwort an die Absenderadresse kommt bei A an");
    k = poll_recvfrom(&P.A, a1201, buf, sizeof buf, &from);
    CHECK(k < 0, "Transport: Datagramm genau einmal zugestellt (Kopien entdoppelt)");
    CHECK(tun_tcp(&P, &acon, &bacc, &blis), "Transport: TCP 1000 ueber den Stellvertreter verbunden");
    {
        SOCKET t = locnet_socket(&P.A, AF_INET, SOCK_STREAM, IPPROTO_TCP);
        struct sockaddr_in o = sa(ip4("127.0.0.99"), 1000);
        CHECK(locnet_connect(&P.A, t, (struct sockaddr *)&o, sizeof o) == SOCKET_ERROR,
              "Transport: connect an Nicht-Mitspieler verweigert (kein Weg am Transport vorbei)");
        closesocket(t);
    }
    for (i = 0; i < (int)sizeof big; i++) big[i] = (char)(i * 13 + 1);
    big[0] = 0x22; /* W334: gueltiger Kopf (0x100C) */
    big[1] = 0;
    big[4] = 0; big[5] = 0x10; big[6] = 0; big[7] = 0; /* W339: Blocklaenge 0x1000 (Inhaltsregel Stufe 2) */
    k = send(acon, big, sizeof big, 0);
    k = recv_all(bacc, buf, (int)sizeof big);
    CHECK(k == (int)sizeof big && memcmp(buf, big, sizeof big) == 0, "Transport: 0x100C-Rahmen A->B vollstaendig");
    k = send(bacc, big, sizeof big, 0);
    k = recv_all(acon, buf, (int)sizeof big);
    CHECK(k == (int)sizeof big && memcmp(buf, big, sizeof big) == 0, "Transport: 0x100C-Rahmen B->A vollstaendig");
    k = tun_frames(acon, bacc, 100, 5, &maxgap, &inorder);
    CHECK(k == 100 && inorder, "Transport: 100 Lockstep-Rahmen geordnet und vollstaendig");
    printf("Transport ohne Stoerung: RTT %.2f ms, groesster Rahmenabstand %.1f ms (Soll 5)\n", srtt, maxgap);
    {
        uint8_t *q;
        Sleep(300);
        q = (uint8_t *)locnet_qos_alloc(&P.A, 1, 8);
        CHECK(q && *(uint16_t *)(q + 0x14) >= 100 && *(uint16_t *)(q + 0x14) < 200,
              "Transport: QoS-RTT = gemessene RTT + Reserve 100 ms");
        locnet_qos_free(q);
    }
    closesocket(acon);
    k = recv_all(bacc, buf, 1);
    CHECK(k == 0, "Transport: Schliessen kommt beim Partner an (FIN)");
    closesocket(bacc); closesocket(blis); closesocket(a1201); closesocket(b1201);
    tun_pair_stop(&P);

    /* 2) Verlust 10 % + Jitter + Umordnung: Reihenfolge, Vollstaendigkeit, Redundanz */
    CHECK(tun_pair_start(&P, 37000, "rtt:40,jitter:8,loss:10,reorder:1,seed:7", NULL, 0, 0),
          "Transport (10 % Verlust): Verbindung steht");
    if (P.ok && tun_tcp(&P, &acon, &bacc, &blis)) {
        const loctun_stats *sa_ = loctun_get_stats(P.A.tun), *sb_ = loctun_get_stats(P.B.tun);
        double t0 = now_ms();
        k = tun_frames(acon, bacc, 300, 10, &maxgap, &inorder);
        CHECK(k == 300 && inorder, "Transport (10 % Verlust, Umordnung): 300 Rahmen geordnet und vollstaendig");
        printf("Transport 10 %% Verlust: %d Rahmen in %.0f ms, groesster Abstand %.1f ms, > 50 ms: %d; A: Kopien %ld RTO %ld; "
               "B: gerettet %ld doppelt %ld\n",
               k, now_ms() - t0, maxgap, s_tf_over, sa_->msg_copy, sa_->msg_rto, sb_->msg_saved, sb_->msg_dup);
        CHECK(sb_->msg_saved > 0, "Transport: verlorene Rahmen durch Redundanz-Kopien gerettet");
        CHECK(maxgap < 100.0 && s_tf_over <= 2,
              "Transport: kein Haenger >= 100 ms bei 10 % Verlust, hoechstens 2 Abstaende > 50 ms (TCP-RTO >= 200 ms)");
        red_over = s_tf_over;
        loctun_link_info(P.A.tun, 0, &path, &srtt, &red, &vip, relay, sizeof relay);
        CHECK(red >= 3, "Transport: Redundanz N steigt mit gemeldetem Verlust (adaptiv)");
        printf("Transport 10 %% Verlust: N=%d, RTT %.1f ms\n", red, srtt);
        for (i = 0; i < (int)sizeof big; i++) big[i] = (char)(i * 3 + 5);
        big[0] = 0x22; /* W334 */
        big[4] = 0; big[5] = 0x10; big[6] = 0; big[7] = 0; /* W339: Blocklaenge 0x1000 */
        big[1] = 0;
        send(acon, big, sizeof big, 0);
        k = recv_all(bacc, buf, (int)sizeof big);
        CHECK(k == (int)sizeof big && memcmp(buf, big, sizeof big) == 0,
              "Transport (10 % Verlust): 0x100C-Rahmen segmentiert und vollstaendig");
        a1201 = game_udp(&P.A, 1202, IPPROTO_UDP);
        b1201 = game_udp(&P.B, 1202, IPPROTO_UDP);
        {
            struct sockaddr_in to = sa(P.B.self_ip, 1202);
            int got = 0, dup = 0;
            unsigned char seen[60];
            memset(seen, 0, sizeof seen);
            for (i = 0; i < 50; i++) {
                memset(buf, 0, 0x2C4);
                buf[0] = 3; /* W334: gueltiger Rahmen (Beitritt, 0x2C4 B), Kennung in Byte 4 */
                buf[4] = (char)i;
                locnet_sendto(&P.A, a1201, buf, 0x2C4, 0, (struct sockaddr *)&to, sizeof to);
                Sleep(5);
            }
            for (i = 0; i < 100; i++) {
                k = poll_recvfrom(&P.B, b1201, buf, sizeof buf, &from);
                if (k < 0) break;
                if (seen[(unsigned char)buf[4] % 60]++) dup++;
                got++;
            }
            printf("Transport 10 %% Verlust: Datagramme %d/50 angekommen, doppelt %d\n", got, dup);
            CHECK(got >= 47 && dup == 0, "Transport: Datagramme mit Kopien >= 47/50 bei 10 % Verlust, keine Doppelten");
        }
        closesocket(acon); closesocket(bacc); closesocket(blis); closesocket(a1201); closesocket(b1201);
    } else {
        CHECK(0, "Transport (10 % Verlust): TCP verbunden");
    }
    tun_pair_stop(&P);

    /* 3) feste Redundanz N=1 (keine Kopien) als Gegenprobe: dann nur RTO */
    CHECK(tun_pair_start(&P, 38000, "rtt:40,loss:10,seed:3", NULL, 0, 1), "Transport N=1: Verbindung steht");
    if (P.ok && tun_tcp(&P, &acon, &bacc, &blis)) {
        const loctun_stats *sa_ = loctun_get_stats(P.A.tun);
        double mg1;
        k = tun_frames(acon, bacc, 200, 10, &mg1, &inorder);
        CHECK(k == 200 && inorder && sa_->msg_copy == 0 && sa_->msg_rto > 0,
              "Transport N=1: vollstaendig nur ueber Wiederholung (RTO), keine Kopien");
        printf("Transport N=1 (Gegenprobe): groesster Abstand %.1f ms, > 50 ms: %d, RTO %ld\n", mg1, s_tf_over,
               sa_->msg_rto);
        CHECK(s_tf_over > red_over, "Transport: ohne Kopien mehr Stockungen als mit Redundanz (Gegenprobe)");
        closesocket(acon); closesocket(bacc); closesocket(blis);
    }
    tun_pair_stop(&P);
}

/* ---------- W329/W334: boeswilliger Mitspieler (handgebaute Transportpakete, seit W334 als SBT2) ----------
 * Der Test-Mitspieler kennt den Testschluessel des Wegs ohne Treffpunkt (SECURITY.md §4.7) und kann daher
 * authentische Pakete mit beliebigem Inhalt bauen - genau die Lage eines eingeladenen, boeswilligen Mitspielers. */
typedef struct fpeer {
    SOCKET s;                 /* eigener UDP-Socket des "Mitspielers" */
    struct sockaddr_in b;     /* Transport-Adresse von B (aus dem Durchstich) */
    int have_b;
    uint32_t vip;             /* gemeldete virtuelle Adresse */
    uint32_t seq, acked, pseq;
    uint32_t fin_mask;        /* S_FIN von B fuer Strom-ID < 32 */
    sbe2e_link e2e;           /* Schluessel (Seite "hi": Port 44950 > 44900) */
    uint8_t last[1200];       /* zuletzt gesendetes Paket (Wiederholungstest) */
    int last_len;
    int probes_seen;          /* empfangene, authentische PROBE von B */
    int rt_pong, rt_pong_bad, small_pong; /* W395: Echos auf Wegproben (8 B, gleich), abweichend, 4-B-PONG */
    uint8_t rt_last[8];       /* W395: zuletzt gesendete Wegprobe */
} fpeer;

static void fp_put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void fp_put32(uint8_t *p, uint32_t v) { fp_put16(p, (uint16_t)v); fp_put16(p + 2, (uint16_t)(v >> 16)); }
static uint32_t fp_get32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

/* Klartext [Typ][Rumpf] versiegeln und an B senden. */
static void fp_send(fpeer *f, const uint8_t *pt, int n)
{
    int k = sbe2e_seal(&f->e2e, pt, n, f->last, sizeof f->last);
    if (k <= 0 || !f->have_b) return;
    f->last_len = k;
    sendto(f->s, (const char *)f->last, k, 0, (struct sockaddr *)&f->b, sizeof f->b);
}

static void fp_hello(fpeer *f)
{
    uint8_t p[9];
    p[0] = 1; /* T_HELLO */
    fp_put32(p + 1, f->vip);
    p[5] = 1;
    p[6] = 2;
    fp_put16(p + 7, 0);
    fp_send(f, p, sizeof p);
}

/* Ein T_DATA mit einem Eintrag (K_STREAM: sub/stream/data mit Folgenummer seq; K_DGRAM: src/dst/data). */
static void fp_data(fpeer *f, int kind, uint32_t seq, int sub, uint16_t stream, uint16_t dst, const uint8_t *d, int n)
{
    uint8_t p[1168];
    int off = 22;
    memset(p, 0, 22);
    p[0] = 3; /* T_DATA */
    fp_put32(p + 1, ++f->pseq);
    p[21] = 1;
    if (kind == 1) {
        p[off] = 1;
        fp_put32(p + off + 1, seq);
        p[off + 5] = (uint8_t)sub;
        fp_put16(p + off + 6, stream);
        p[off + 8] = 0;
        fp_put16(p + off + 9, (uint16_t)n);
        if (n) memcpy(p + off + 11, d, (size_t)n);
        off += 11 + n;
    } else {
        p[off] = 2;
        fp_put16(p + off + 1, (uint16_t)f->pseq);
        fp_put16(p + off + 3, 1202);
        fp_put16(p + off + 5, dst);
        p[off + 7] = 0;
        fp_put16(p + off + 8, (uint16_t)n);
        memcpy(p + off + 10, d, (size_t)n);
        off += 10 + n;
    }
    fp_send(f, p, off);
}

/* Pakete von B verarbeiten (Durchstich beantworten, Bestaetigung + FIN mitlesen), ms Millisekunden. */
static void fp_pump(fpeer *f, int ms)
{
    double t0 = now_ms();
    do {
        uint8_t b[2048], pt[1200];
        struct sockaddr_in from;
        int fl = sizeof from, k, n;
        while ((k = recvfrom(f->s, (char *)b, sizeof b, 0, (struct sockaddr *)&from, &fl)) > 0) {
            fl = sizeof from;
            n = sbe2e_open(&f->e2e, b, k, pt, sizeof pt);
            if (n < 1) continue;
            if (pt[0] == 7 && n == 9) { /* PROBE -> PROBE_ACK an die Absenderadresse */
                uint8_t q[9];
                f->b = from;
                f->have_b = 1;
                f->probes_seen++;
                q[0] = 8;
                memcpy(q + 1, pt + 1, 8);
                fp_send(f, q, 9);
            } else if (pt[0] == 5) { /* W395: T_PONG */
                if (n == 9 && memcmp(pt + 1, f->rt_last, 8) == 0) f->rt_pong++;
                else if (n == 9) f->rt_pong_bad++;
                else if (n == 5) f->small_pong++;
            } else if (pt[0] == 3 && n >= 22) {
                uint32_t ack = fp_get32(pt + 5);
                int cnt = pt[21], off = 22, i;
                if ((int32_t)(ack - f->acked) > 0) f->acked = ack;
                for (i = 0; i < cnt && off < n; i++) {
                    if (pt[off] == 1 && off + 11 <= n) {
                        int ml = pt[off + 9] | (pt[off + 10] << 8);
                        int st = pt[off + 6] | (pt[off + 7] << 8);
                        if (pt[off + 5] == 3 && st < 32) f->fin_mask |= 1u << st;
                        off += 11 + ml;
                    } else if (pt[off] == 2 && off + 10 <= n) {
                        off += 10 + (pt[off + 8] | (pt[off + 9] << 8));
                    } else {
                        break;
                    }
                }
            }
        }
        if (ms > 0) Sleep(1);
    } while (now_ms() - t0 < ms);
}

/* Zuverlaessig (Go-Back-N ueber die Bestaetigung von B) eine Strom-Nachricht senden. */
static int fp_stream(fpeer *f, int sub, uint16_t stream, const uint8_t *d, int n)
{
    uint32_t s = f->seq++;
    double t0 = now_ms();
    fp_data(f, 1, s, sub, stream, 0, d, n);
    fp_pump(f, 0);
    while ((int32_t)(f->acked - (s + 1)) < 0) { /* auf Bestaetigung warten, sonst wiederholen */
        fp_pump(f, 5);
        if ((int32_t)(f->acked - (s + 1)) < 0) fp_data(f, 1, s, sub, stream, 0, d, n);
        if (now_ms() - t0 > 3000) return 0;
    }
    return 1;
}

static int fp_tcp_pending(SOCKET l, int ms)
{
    fd_set r;
    struct timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    FD_ZERO(&r);
    FD_SET(l, &r);
    return select(0, &r, NULL, NULL, &tv) > 0;
}

/* Instanz B mit Transport und festem Test-Mitspieler f (Port 44950); vip = 0: keine Verbindung aufbauen. */
static int gt_start(locnet *B, fpeer *f, uint32_t vip)
{
    loctun_cfg c;
    struct sockaddr_in a;
    u_long nb = 1;
    int i;
    memset(f, 0, sizeof *f);
    if (!locnet_init(B, "127.0.0.45", 44000, "none", 10, lg)) return 0;
    f->s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    a = sa(htonl(INADDR_LOOPBACK), 44950);
    bind(f->s, (struct sockaddr *)&a, sizeof a);
    ioctlsocket(f->s, (long)FIONBIO, &nb);
    if (sbe2e_link_test(0, &f->e2e) != 0) return 0;
    loctun_cfg_default(&c);
    c.port = 44900;
    c.proxy_base = 45000; /* Stellvertreter fuer die vip des "Mitspielers" */
    strcpy_s(c.peers, sizeof c.peers, "127.0.0.1:44950");
    B->tun = loctun_start(&c, B, NULL, lg);
    if (!B->tun) return 0;
    for (i = 0; i < 200 && !f->have_b; i++) fp_pump(f, 10);
    if (!f->have_b) return 0;
    if (!vip) return 1;
    f->vip = vip;
    for (i = 0; i < 100 && loctun_links_up(B->tun) == 0; i++) {
        fp_hello(f);
        fp_pump(f, 10);
    }
    return loctun_links_up(B->tun) == 1;
}

static void gt_stop(locnet *B, fpeer *f)
{
    if (f->s != INVALID_SOCKET && f->s) closesocket(f->s);
    sbe2e_link_free(&f->e2e);
    locnet_shutdown(B);
}

/* Spiel lauscht auf TCP 1000, Mitspieler oeffnet einen Strom dorthin. INVALID_SOCKET bei Fehler. */
static SOCKET gt_open1000(locnet *B, fpeer *f, SOCKET *glis, uint16_t stream)
{
    struct sockaddr_in a = sa(INADDR_ANY, 1000);
    uint8_t od[4];
    SOCKET g = INVALID_SOCKET;
    *glis = locnet_socket(B, AF_INET, SOCK_STREAM, IPPROTO_TCP);
    locnet_bind(B, *glis, (struct sockaddr *)&a, sizeof a);
    listen(*glis, 4);
    fp_put16(od, 1000);
    fp_put16(od + 2, 0);
    if (fp_stream(f, 1, stream, od, 4) && fp_tcp_pending(*glis, 1000)) g = accept(*glis, NULL, NULL);
    return g;
}

/* W334: boeswillige Rahmen (SECURITY.md §12 B): kein Byte an den Gast, Partner getrennt. */
static void gt_bad_frame(const char *name, const uint8_t *fr, int n, int udp)
{
    locnet B;
    fpeer f;
    SOCKET glis = INVALID_SOCKET, g = INVALID_SOCKET, gu = INVALID_SOCKET;
    char msg[160], buf[64];
    int got = 0, i;
    LONG gd;
    if (!gt_start(&B, &f, ip4("127.0.0.46"))) {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, "W334: %s - Verbindung zum Test-Mitspieler", name);
        CHECK(0, msg);
        gt_stop(&B, &f);
        return;
    }
    gd = loctun_get_stats(B.tun)->guard;
    if (udp) {
        struct sockaddr_in from;
        gu = game_udp(&B, 1202, IPPROTO_UDP);
        fp_data(&f, 2, 0, 0, 0, 1202, fr, n);
        fp_pump(&f, 300);
        got = poll_recvfrom(&B, gu, buf, sizeof buf, &from) > 0;
    } else {
        g = gt_open1000(&B, &f, &glis, 2);
        if (g != INVALID_SOCKET) {
            fp_stream(&f, 2, 2, fr, n);
            fp_pump(&f, 300);
            if (fp_tcp_pending(g, 300)) got = recv(g, buf, sizeof buf, 0) > 0;
        } else {
            got = -1;
        }
    }
    for (i = 0; i < 50 && loctun_links_up(B.tun) != 0; i++) Sleep(10);
    _snprintf_s(msg, sizeof msg, _TRUNCATE, "W334: %s - kein Byte an den Gast, Mitspieler getrennt", name);
    CHECK(got == 0 && loctun_links_up(B.tun) == 0 && loctun_get_stats(B.tun)->guard > gd, msg);
    if (g != INVALID_SOCKET) closesocket(g);
    if (glis != INVALID_SOCKET) closesocket(glis);
    if (gu != INVALID_SOCKET) closesocket(gu);
    gt_stop(&B, &f);
}

/* W494 LOC-FARPING: weite Strecke (AU-EU, 350 ms RTT, 30 ms Jitter, 2 % Verlust in Bursts). Verbindung steht ohne
 * Treffpunkt binnen 5 s, TCP 1000 verbunden, 200 Rahmen geordnet und vollstaendig, groesste Luecke weit unter der
 * Stillegrenze des Spiels (Spiel: Mitspieler 200 Abfragen still ~3,3 s -> raus, LOC_RE1 6.3), Datagramme kommen an. */
static void w494_far_tun_tests(void)
{
    /* zweite Stufe: far-500 (500 ms, 40 ms Jitter, 2 % Burst) = Absturzstufe der Abnahme; Luecke < 3000 ms */
    static const struct { const char *spec, *name; double gap_max, rtt_lo, rtt_hi; } k_far[2] = {
        {"au-eu-bad,seed:11", "350 ms / 2 %% Burst", 1500.0, 300.0, 600.0},
        {"far-500,seed:5", "500 ms / 2 %% Burst", 3000.0, 450.0, 900.0},
    };
    tun_pair P;
    SOCKET acon, bacc, blis;
    double maxgap = 0, t0;
    int k, j, inorder = 0, path = 0, red = 0;
    uint32_t vip = 0;
    double srtt = 0;
    char relay[24];
    int n0 = s_n, k0 = s_ok;
    CHECK(loctun_qos_game(713, 1) == 598 && loctun_qos_game(657, 1) == 598 && loctun_qos_game(598, 1) == 598 &&
              loctun_qos_game(484, 1) == 484 && loctun_qos_game(713, 0) == 713,
          "W494: QoS ans Spiel online hoechstens 598 ms (Ping < 300, Klasse 2), LAN unveraendert");
    for (j = 0; j < 2; j++) {
        const int up = tun_pair_start(&P, 26000 + 100 * j, /* W878: unter 49152 */ k_far[j].spec, NULL, 0, 0);
        CHECKF(up, "W494: Verbindung ueber %s steht", k_far[j].spec);
        if (up && tun_tcp(&P, &acon, &bacc, &blis)) {
            t0 = now_ms();
            k = tun_frames(acon, bacc, 200, 50, &maxgap, &inorder); /* 20 Ticks/s wie der Lockstep */
            loctun_link_info(P.A.tun, 0, &path, &srtt, &red, &vip, relay, sizeof relay);
            printf("W494 ");
            printf(k_far[j].name);
            printf(": %d Rahmen in %.0f ms, groesste Luecke %.0f ms, RTT %.0f ms, N=%d\n", k, now_ms() - t0, maxgap,
                   srtt, red);
            CHECKF(k == 200 && inorder, "W494: %s: 200 Rahmen geordnet und vollstaendig (%d)", k_far[j].spec, k);
            CHECKF(maxgap < k_far[j].gap_max, "W494: %s: groesste Luecke %.0f ms < %.0f ms (Spiel trennt nach ~3,3 s)",
                   k_far[j].spec, maxgap, k_far[j].gap_max);
            CHECKF(srtt > k_far[j].rtt_lo && srtt < k_far[j].rtt_hi, "W494: %s: gemessene RTT %.0f ms passt",
                   k_far[j].spec, srtt);
            closesocket(acon);
            closesocket(bacc);
            closesocket(blis);
        } else {
            CHECKF(0, "W494: TCP ueber %s verbunden", k_far[j].spec);
        }
        tun_pair_stop(&P);
    }
    printf("W494 weite Strecke: %d/%d OK\n", s_ok - k0, s_n - n0);
}

static void tun_guard_tests(void)
{
    locnet B;
    fpeer f;
    struct sockaddr_in a;
    u_long nb = 1;
    char buf[2048];
    SOCKET vic_u, vic_t, g1202, glis, gacc = INVALID_SOCKET;
    int i, k, ok;
    if (!gt_start(&B, &f, 0)) {
        CHECK(0, "W329: Durchstich zum Test-Mitspieler (SBT2-PROBE)");
        gt_stop(&B, &f);
        return;
    }
    CHECK(f.have_b && f.probes_seen > 0, "W329: Durchstich zum Test-Mitspieler (SBT2-PROBE)");

    /* W334: Altformate SBT1/SBP1 werden ohne Ausnahme verworfen (kein Klartext-Rueckfall) */
    {
        uint8_t old[18];
        LONG eb = loctun_get_stats(B.tun)->e2e_bad;
        memcpy(old, "SBT1", 4);
        old[4] = 1;
        old[5] = 0;
        memcpy(old + 6, "SBT1", 4);
        fp_put32(old + 10, ip4("127.0.0.46"));
        old[14] = 1;
        old[15] = 1;
        fp_put16(old + 16, 0);
        for (i = 0; i < 20; i++) {
            sendto(f.s, (const char *)old, sizeof old, 0, (struct sockaddr *)&f.b, sizeof f.b);
            fp_pump(&f, 10);
        }
        memcpy(old, "SBP1", 4); /* alter PROBE */
        old[4] = 1;
        memcpy(old + 5, "SBT1TEST", 8);
        sendto(f.s, (const char *)old, 13, 0, (struct sockaddr *)&f.b, sizeof f.b);
        fp_pump(&f, 50);
        CHECK(loctun_links_up(B.tun) == 0 && loctun_get_stats(B.tun)->e2e_bad >= eb + 21,
              "W334: SBT1-HELLO und SBP1-PROBE verworfen, keine Verbindung");
    }
    /* W334: fremde sid / fremder Schluessel / veraendertes Tag / Wiederholung -> verworfen */
    {
        sbe2e_link other;
        uint8_t prk[32], pkt[64], p9[9];
        LONG eb = loctun_get_stats(B.tun)->e2e_bad;
        int n;
        memset(prk, 0x5C, sizeof prk);
        sbe2e_link_from_prk(prk, 0, &other);
        p9[0] = 1;
        fp_put32(p9 + 1, ip4("127.0.0.46"));
        p9[5] = 1;
        p9[6] = 2;
        fp_put16(p9 + 7, 0);
        n = sbe2e_seal(&other, p9, 9, pkt, sizeof pkt);
        sendto(f.s, (const char *)pkt, n, 0, (struct sockaddr *)&f.b, sizeof f.b); /* fremde sid */
        other.sid = f.e2e.sid;
        n = sbe2e_seal(&other, p9, 9, pkt, sizeof pkt);
        sendto(f.s, (const char *)pkt, n, 0, (struct sockaddr *)&f.b, sizeof f.b); /* richtige sid, falscher Schluessel */
        n = sbe2e_seal(&f.e2e, p9, 9, pkt, sizeof pkt);
        pkt[n - 1] ^= 0x01;
        sendto(f.s, (const char *)pkt, n, 0, (struct sockaddr *)&f.b, sizeof f.b); /* Tag veraendert */
        fp_pump(&f, 100);
        CHECK(loctun_links_up(B.tun) == 0 && loctun_get_stats(B.tun)->e2e_bad >= eb + 3,
              "W334: fremde sid, fremder Schluessel und veraendertes Tag verworfen");
        sbe2e_link_free(&other);
    }

    /* 1) virtuelle Adresse: 0.0.0.0 / 127.0.0.1 / eigene LAN-Adresse nie -> Stellvertreter nicht offen fuers Netz */
    f.vip = 0;
    for (i = 0; i < 20; i++) { fp_hello(&f); fp_pump(&f, 10); }
    CHECK(loctun_links_up(B.tun) == 0, "W329: HELLO mit vip 0.0.0.0 abgelehnt (kein Stellvertreter auf allen Schnittstellen)");
    f.vip = ip4("127.0.0.1");
    for (i = 0; i < 20; i++) { fp_hello(&f); fp_pump(&f, 10); }
    CHECK(loctun_links_up(B.tun) == 0, "W329: HELLO mit vip 127.0.0.1 abgelehnt");
    f.vip = ip4("192.168.77.5");
    for (i = 0; i < 20; i++) { fp_hello(&f); fp_pump(&f, 10); }
    CHECK(loctun_links_up(B.tun) == 0, "W329: HELLO mit nicht-Loopback-vip abgelehnt");
    /* W332: vip = eigene Adresse wird abgelehnt - aber nur EINE Logzeile, nicht eine je HELLO (Log-Flut) */
    f.vip = B.self_ip;
    InterlockedExchange(&s_lg_selfvip, 0);
    for (i = 0; i < 30; i++) { fp_hello(&f); fp_pump(&f, 5); }
    CHECK(loctun_links_up(B.tun) == 0 && s_lg_selfvip == 1,
          "W332: HELLO mit eigener vip abgelehnt, nur eine Logzeile (keine Log-Flut je Paket)");
    f.vip = ip4("127.0.0.46");
    for (i = 0; i < 100 && loctun_links_up(B.tun) == 0; i++) { fp_hello(&f); fp_pump(&f, 10); }
    CHECK(loctun_links_up(B.tun) == 1, "W329: HELLO mit Loopback-vip 127.0.0.46 -> Verbindung steht");
    {
        uint32_t keep = f.vip, vip = 0;
        f.vip = ip4("127.0.0.47");
        for (i = 0; i < 10; i++) { fp_hello(&f); fp_pump(&f, 10); }
        loctun_link_info(B.tun, 0, NULL, NULL, NULL, &vip, NULL, 0);
        CHECK(vip == keep, "W329: vip nach dem Verbindungsaufbau nicht mehr aenderbar");
        f.vip = keep;
    }
    /* W334: Wiederholung eines authentischen Pakets wird verworfen (Fenster) */
    {
        LONG eb = loctun_get_stats(B.tun)->e2e_bad;
        fp_hello(&f);
        sendto(f.s, (const char *)f.last, f.last_len, 0, (struct sockaddr *)&f.b, sizeof f.b);
        fp_pump(&f, 50);
        CHECK(loctun_get_stats(B.tun)->e2e_bad == eb + 1, "W334: Wiederholung eines gueltigen Pakets verworfen");
    }

    /* 2) UDP: nur an Ports, die das Spiel gebunden hat - nie an fremde lokale Dienste */
    vic_u = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    a = sa(B.self_ip, 44777);
    bind(vic_u, (struct sockaddr *)&a, sizeof a);
    ioctlsocket(vic_u, (long)FIONBIO, &nb);
    g1202 = game_udp(&B, 1202, IPPROTO_UDP);
    memset(buf, 0, 0x2C4);
    buf[0] = 3; /* gueltiger Rahmen (Beitritt) - nur der Zielport ist falsch */
    fp_data(&f, 2, 0, 0, 0, 44777, (const uint8_t *)buf, 0x2C4);
    fp_data(&f, 2, 0, 0, 0, 1999, (const uint8_t *)buf, 0x2C4); /* Spielbereich, aber nicht gebunden */
    fp_data(&f, 2, 0, 0, 0, 1202, (const uint8_t *)buf, 0x2C4);
    fp_pump(&f, 200);
    k = recv(vic_u, buf, sizeof buf, 0);
    CHECK(k <= 0, "W329: Datagramm des Mitspielers an fremden lokalen UDP-Port verworfen");
    {
        struct sockaddr_in from;
        k = poll_recvfrom(&B, g1202, buf, sizeof buf, &from);
        CHECK(k == 0x2C4, "W329: Datagramm an gebundenen Spielport 1202 kommt an (Gegenprobe)");
    }

    /* 3) TCP: OPEN nur an Spiel-TCP 1000 - nie Tunnel zu beliebigen lokalen Diensten */
    vic_t = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    a = sa(B.self_ip, 44778);
    bind(vic_t, (struct sockaddr *)&a, sizeof a);
    listen(vic_t, 4);
    {
        uint8_t od[4];
        fp_put16(od, 44778);
        fp_put16(od + 2, 0);
        ok = fp_stream(&f, 1, 2, od, 4);
        fp_pump(&f, 300);
        CHECK(ok && !fp_tcp_pending(vic_t, 200), "W329: OPEN an fremden TCP-Port 44778 baut keine Verbindung auf");
        CHECK(f.fin_mask & (1u << 2), "W329: abgelehnter OPEN wird beim Mitspieler geschlossen (FIN)");
    }
    /* W332: Log-Obergrenze - 650 Stroeme an Spiel-TCP 1000 (OPEN, Spiel nimmt an und schliesst, FIN) erzeugen je
     * eine Zeile; hoechstens 200 je 10-s-Fenster duerfen ins Log (sonst fuellt der Mitspieler die Platte). Ein
     * Zeitraum < 10 s beruehrt hoechstens zwei Fenster -> <= 400 Zeilen, ohne Grenze 650. */
    {
        uint8_t od[4];
        LONG n0 = s_lg_n;
        int sent = 0;
        double t0, el;
        SOCKET tl1000 = locnet_socket(&B, AF_INET, SOCK_STREAM, IPPROTO_TCP);
        a = sa(INADDR_ANY, 1000);
        locnet_bind(&B, tl1000, (struct sockaddr *)&a, sizeof a);
        listen(tl1000, 64);
        ioctlsocket(tl1000, (long)FIONBIO, &nb);
        fp_put16(od, 1000);
        fp_put16(od + 2, 0);
        n0 = s_lg_n;
        t0 = now_ms();
        for (i = 0; i < 650; i += 25) { /* je 25: OPEN, Spiel nimmt an und schliesst, FIN (Stroeme wieder frei) */
            int j, got = 0;
            double tw = now_ms();
            for (j = i; j < i + 25 && j < 650; j++) sent += fp_stream(&f, 1, (uint16_t)(1000 + 2 * j), od, 4);
            while (got < j - i && now_ms() - tw < 2000) {
                SOCKET g = accept(tl1000, NULL, NULL);
                if (g != INVALID_SOCKET) {
                    closesocket(g);
                    got++;
                } else {
                    fp_pump(&f, 1);
                }
            }
            for (j = i; j < i + 25 && j < 650; j++) fp_stream(&f, 3, (uint16_t)(1000 + 2 * j), NULL, 0);
        }
        el = now_ms() - t0;
        fp_pump(&f, 300);
        closesocket(tl1000);
        printf("W332: %d Stroeme in %.0f ms -> %ld Logzeilen\n", sent, el, s_lg_n - n0);
        CHECK(sent == 650 && s_lg_n - n0 >= 150 && s_lg_n - n0 <= 200 * (2 + (int)(el / 10000.0)) + 1,
              "W332: Log-Flut durch Mitspieler auf 200 Zeilen je 10-s-Fenster begrenzt");
        /* < 15 s: ohne Grenze kaemen mehr als 400 Zeilen -> Unterdrueckung pruefbar; sonst (Rechner ausgelastet) Hinweis */
        CHECK(el >= 15000.0 || s_lg_n - n0 < sent, "W332: Log-Flut - Zeilen ueber der Obergrenze unterdrueckt");
        if (el >= 15000.0) printf("Hinweis: Strom-Flut dauerte %.0f ms - Unterdrueckung nicht pruefbar\n", el);
    }
    gacc = gt_open1000(&B, &f, &glis, 4);
    CHECK(gacc != INVALID_SOCKET, "W329: OPEN an Spiel-TCP 1000 verbunden (Gegenprobe)");

    /* W334: gueltiger Lockstep-Rahmen kommt durch den Filter (Gegenprobe zu den Verstoessen unten) */
    if (gacc != INVALID_SOCKET) {
        uint8_t fr[26];
        memset(fr, 0, sizeof fr);
        fr[0] = 0x34;
        fr[4] = 1;
        fp_stream(&f, 2, 4, fr, 13); /* geteilt: Kopf in zwei Nachrichten */
        fp_stream(&f, 2, 4, fr + 13, 13);
        k = fp_tcp_pending(gacc, 1000) ? recv(gacc, buf, sizeof buf, 0) : 0;
        if (k > 0 && k < 26 && fp_tcp_pending(gacc, 500)) k += recv(gacc, buf + k, (int)sizeof buf - k, 0);
        CHECK(k == 26 && (uint8_t)buf[0] == 0x34, "W334: gueltiger 0x34-Rahmen (n = 1, geteilt) erreicht das Spiel ganz");
    }

    /* 4) Puffer zum Spiel begrenzt: Spiel liest nicht, Mitspieler sendet weiter -> Strom zu, kein Speicherlauf */
    if (gacc != INVALID_SOCKET) {
        static uint8_t chunk[1000];
        int sent = 0;
        uint32_t pos = 0;
        for (i = 0; i < 12000 && !(f.fin_mask & (1u << 4)); i++) { /* bis 12 MB, gueltige 0x22-Rahmen (0x100C B) */
            int j;
            for (j = 0; j < (int)sizeof chunk; j++, pos++) {
                uint32_t o = pos % 0x100C;
                chunk[j] = (uint8_t)(o == 0 ? 0x22 : (o == 1 ? 0 : (o == 5 ? 0x10 : (o >= 4 && o <= 7 ? 0 : 0x33)))); /* W339: Laenge 0x1000 */
            }
            if (!fp_stream(&f, 2, 4, chunk, sizeof chunk)) break;
            sent++;
        }
        fp_pump(&f, 300);
        printf("W329: Puffergrenze nach %d KB ohne Lesen des Spiels\n", sent);
        CHECK(f.fin_mask & (1u << 4), "W329: Puffer zum Spiel voll -> Strom geschlossen (FIN), kein unbegrenzter Speicher");
        closesocket(gacc);
    }
    /* W395 LOC-ROUTE: Wegproben eines boeswilligen Mitspielers (T_PING mit Kennung "RT", SECURITY.md §26) */
    {
        uint8_t q[16];
        loctun_peer_hud h;
        memset(q, 0, sizeof q);
        q[0] = 4; /* T_PING */
        q[1] = 'R'; q[2] = 'T'; q[3] = 0; q[4] = 0; q[5] = 0x34; q[6] = 0x12;
        memcpy(f.rt_last, q + 1, 8);
        f.rt_pong = f.rt_pong_bad = f.small_pong = 0;
        fp_send(&f, q, 9);
        fp_pump(&f, 150);
        CHECK(f.rt_pong == 1 && f.rt_pong_bad == 0, "W395: Wegprobe auf dem Ankunftsweg gleich gross beantwortet (Echo)");
        f.rt_pong = 0;
        fp_send(&f, q, 8);   /* 7 Byte Rumpf: alte PING-Regel (4-Byte-PONG, kleiner als die Anfrage) */
        fp_send(&f, q, 10);  /* 9 Byte Rumpf: ebenso */
        q[2] = 'X';
        fp_send(&f, q, 9);   /* falsche Kennung: alte PING-Regel */
        fp_pump(&f, 150);
        CHECK(f.rt_pong == 0 && f.rt_pong_bad == 0 && f.small_pong == 3,
              "W395: Wegprobe mit falscher Laenge/Kennung -> nur die alte 4-Byte-Antwort, kein Echo");
        q[2] = 'T';
        f.rt_pong = f.small_pong = 0;
        for (i = 0; i < 400; i++) {
            q[5] = (uint8_t)i;
            memcpy(f.rt_last, q + 1, 8);
            fp_send(&f, q, 9);
            if (i % 50 == 0) fp_pump(&f, 0);
        }
        fp_pump(&f, 200);
        printf("W395: 400 Wegproben in Folge -> %d Echos\n", f.rt_pong + f.rt_pong_bad);
        CHECK(f.rt_pong + f.rt_pong_bad <= 130, "W395: Echos auf Wegproben gebremst (100/s je Verbindung)");
        for (i = 0; i < 200; i++) { /* gefaelschte Echos (Slot/Folge beliebig) und Unsinn */
            q[0] = 5;
            q[3] = (uint8_t)(i * 37);
            q[4] = (uint8_t)i;
            q[5] = (uint8_t)(i * 11);
            fp_send(&f, q, 9 + (i % 3) - 1);
        }
        q[0] = 1; /* HELLO mit allen Flag-Bits */
        fp_put32(q + 1, f.vip);
        q[5] = 1; q[6] = 2; q[7] = 0xFF; q[8] = 0xFF;
        fp_send(&f, q, 9);
        fp_pump(&f, 200);
        memset(&h, 0, sizeof h);
        CHECK(loctun_links_up(B.tun) == 1 && loctun_peer_hud_get(B.tun, 0, &h) && h.up && !h.rt_on && h.nswitch == 0,
              "W395: gefaelschte Echos/Flags ohne Wirkung (ohne Treffpunkt keine eigene Wegwahl), Verbindung steht");
    }
    closesocket(glis);
    closesocket(vic_t);
    closesocket(vic_u);
    closesocket(g1202);
    gt_stop(&B, &f);

    /* W334: Gastfilter gegen boeswillige Rahmen (SECURITY.md §6, §12 B) - je Fall eine frische Verbindung */
    {
        uint8_t fr[32];
        memset(fr, 0, sizeof fr);
        fr[0] = 0x34;
        fr[4] = 0xFF; /* n = -1: Spielzerleger rechnet negative Laenge (rep movsd mit riesigem Zaehler) */
        gt_bad_frame("TCP 0x34 mit n = -1", fr, 26, 0);
        fr[4] = 2;    /* n = 2: Handler ueberschreibt den 16-Byte-Schlitz (Stufe 2) */
        gt_bad_frame("TCP 0x34 mit n = 2", fr, 26, 0);
        memset(fr, 0, sizeof fr);
        fr[0] = 0x09; /* Laenge 0 in der Spieltabelle (Zerleger tritt auf der Stelle) */
        gt_bad_frame("TCP Typ 0x09", fr, 4, 0);
        memset(fr, 0, sizeof fr);
        fr[0] = 0x09; /* UDP 0x09: Stufe 1 gesperrt */
        gt_bad_frame("UDP 0x09 an 1202", fr, 4, 1);
        fr[0] = 0x06; /* UDP 0x06 mit falscher Laenge */
        gt_bad_frame("UDP 0x06 mit 4 statt 0x308 Byte", fr, 4, 1);
    }
}

/* ---------- W334 LOC-SEC-CLIENT: Krypto, Fenster, Gastfilter gegen net/tools/sbt2_vectors.json ---------- */
static int hexeq(const char *v, const uint8_t *p, int n)
{
    uint8_t b[2048];
    int k = jm_hex(v, b, sizeof b);
    return k == n && memcmp(b, p, (size_t)n) == 0;
}

static void sec_unit_tests(void)
{
    char why[96];
    int t, ok;
    CHECK(sbe2e_selftest(why, sizeof why) == 0, "W334: Start-Selbsttest (X25519 RFC 7748, HKDF TC1, GCM TC16, SBT2-Paket)");
    for (t = 1; t <= 4; t++) {
        char msg[120];
        ok = sbe2e_selftest_ex(why, sizeof why, t) != 0 && why[0];
        _snprintf_s(msg, sizeof msg, _TRUNCATE, "W334: Selbsttest erkennt verfaelschten Wert %d (%s)", t, why);
        CHECK(ok, msg);
    }
    { /* Schluesselpaar, beide Seiten leiten dieselben Schluessel ab, Paket hin und zurueck */
        sbe2e_kp ka, kb;
        sbe2e_side sa_, sb_;
        sbe2e_link la, lb;
        uint8_t th[32], pkt[80], pt[80], msg[] = {3, 9, 8, 7, 6};
        int n;
        memset(&sa_, 0, sizeof sa_);
        memset(&sb_, 0, sizeof sb_);
        ok = sbe2e_keypair(&ka, sa_.pub) == 0 && sbe2e_keypair(&kb, sb_.pub) == 0;
        sa_.cid = 5;
        sb_.cid = 6;
        strcpy_s(sa_.pilot, sizeof sa_.pilot, "A");
        strcpy_s(sb_.pilot, sizeof sb_.pilot, "Guest-B");
        ok = ok && sbe2e_transcript(th, 1, (const uint8_t *)"0123456789abcdef", &sa_, &sb_) == 0;
        ok = ok && sbe2e_derive(&ka, sb_.pub, th, 5, 6, &la) == 0 && sbe2e_derive(&kb, sa_.pub, th, 6, 5, &lb) == 0;
        ok = ok && la.sid == lb.sid;
        n = ok ? sbe2e_seal(&la, msg, sizeof msg, pkt, sizeof pkt) : -1;
        ok = ok && sbe2e_open(&lb, pkt, n, pt, sizeof pt) == (int)sizeof msg && memcmp(pt, msg, sizeof msg) == 0;
        n = ok ? sbe2e_seal(&lb, msg, sizeof msg, pkt, sizeof pkt) : -1;
        ok = ok && sbe2e_open(&la, pkt, n, pt, sizeof pt) == (int)sizeof msg;
        CHECK(ok, "W334: fluechtige X25519-Paare (CNG), gleiche Paarschluessel auf beiden Seiten, SBT2 hin und zurueck");
        /* anderer Pilotname im Transkript -> andere Schluessel, keine Verbindung (§4.3) */
        strcpy_s(sb_.pilot, sizeof sb_.pilot, "Guest-X");
        sbe2e_link_free(&lb);
        ok = sbe2e_transcript(th, 1, (const uint8_t *)"0123456789abcdef", &sa_, &sb_) == 0 &&
             sbe2e_derive(&kb, sa_.pub, th, 6, 5, &lb) == 0;
        n = sbe2e_seal(&la, msg, sizeof msg, pkt, sizeof pkt);
        CHECK(ok && sbe2e_open(&lb, pkt, n, pt, sizeof pt) < 0, "W334: abweichende Identitaet im Transkript -> Paket nicht oeffenbar");
        CHECK(sbe2e_derive(&ka, sb_.pub, th, 5, 5, &lb) != 0, "W334: gleiche client_id -> Ableitung abgelehnt");
        sbe2e_link_free(&la);
        sbe2e_link_free(&lb);
        sbe2e_kp_free(&ka);
        sbe2e_kp_free(&kb);
    }
    { /* Paketgrenze 2^32 (kein Schluesselwechsel im Betrieb) */
        sbe2e_link l;
        uint8_t pkt[64], m[] = {4, 1, 2, 3, 4};
        sbe2e_link_test(1, &l);
        l.tx_ctr = SBE2E_CTR_MAX - 1;
        ok = sbe2e_seal(&l, m, sizeof m, pkt, sizeof pkt) > 0 && sbe2e_exhausted(&l) &&
             sbe2e_seal(&l, m, sizeof m, pkt, sizeof pkt) < 0;
        CHECK(ok, "W334: ctr 2^32 ist das letzte Paket, danach verweigert seal (Verbindung beenden)");
        ok = sbe2e_seal(&l, (const uint8_t *)"\x02\x00", 2, pkt, sizeof pkt) < 0;
        sbe2e_link_free(&l);
        sbe2e_link_test(1, &l);
        CHECK(ok && sbe2e_seal(&l, (const uint8_t *)"\x09\x00", 2, pkt, sizeof pkt) < 0,
              "W334: unbekannter innerer Typ wird nicht versiegelt");
        sbe2e_link_free(&l);
    }
    { /* Gastfilter ohne Puffer (HLE-Hooks) */
        lguard_walk w;
        uint8_t s[64];
        int why2 = 0;
        memset(&w, 0, sizeof w);
        memset(s, 0, sizeof s);
        s[0] = 0x34;
        s[4] = 1; /* 26 B */
        s[26] = 0x37; /* 4 B */
        ok = lguard_walk_tcp(&w, s, 4, 1, &why2) == 0; /* 0x34-Kopf ohne n: zurueckhalten */
        ok = ok && lguard_walk_tcp(&w, s, 30, 1, &why2) == 30 && w.rem == 0;
        ok = ok && lguard_walk_tcp(&w, s, 1, 1, &why2) == 0; /* 1 Byte Typ: zurueckhalten */
        s[0] = 0x34;
        s[4] = 0x80;
        ok = ok && lguard_walk_tcp(&w, s, 26, 1, &why2) < 0 && why2 == LGUARD_V_NEG;
        s[4] = 3;
        ok = ok && lguard_walk_tcp(&w, s, 26, 1, &why2) < 0 && why2 == LGUARD_V_CONTENT;
        s[0] = 0x15;
        ok = ok && lguard_walk_tcp(&w, s, 4, 1, &why2) < 0 && why2 == LGUARD_V_TYPE;
        CHECK(ok, "W334: Gastfilter-Laeufer (HLE recv): Koepfe erst entschieden freigeben, 0x34 n>=0x80 / n>1, Typ 0x15 = Verstoss");
    }
}

static SOCKET s_late_sock;
static DWORD WINAPI late_rest(LPVOID p)
{
    static const char rest[23] = {0, 1};
    (void)p;
    Sleep(100);
    send(s_late_sock, rest, 23, 0);
    return 0;
}

/* HLE-recv des Spiels: jeder Weg (auch ohne Transport) geht durch den Filter. */
static void hle_recv_tests(void)
{
    locnet A;
    SOCKET l, c, s;
    struct sockaddr_in a;
    int al = sizeof a, k;
    char b[64];
    u_long nb = 1;
    if (!locnet_init(&A, "127.0.0.25", 46000, "none", 10, lg)) {
        CHECK(0, "W334: HLE-recv-Test startet");
        return;
    }
    l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    a = sa(ip4("127.0.0.25"), 46990);
    bind(l, (struct sockaddr *)&a, sizeof a);
    listen(l, 2);
    c = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    connect(c, (struct sockaddr *)&a, sizeof a);
    s = accept(l, (struct sockaddr *)&a, &al);
    ioctlsocket(s, (long)FIONBIO, &nb);
    send(c, "\x34\x00\x00", 3, 0); /* Kopf unvollstaendig: Typ 0x34, n fehlt noch */
    Sleep(30);
    {
        HANDLE th;
        s_late_sock = c;
        th = CreateThread(NULL, 0, late_rest, NULL, 0, NULL); /* Rest nach 100 ms */
        int k0, e0, polls = 0;
        double t0 = now_ms();
        k0 = locnet_recv(&A, s, b, sizeof b, 0); /* Kopf unentschieden: sofort "noch keine Daten", nie blockieren */
        e0 = WSAGetLastError();
        CHECK(k0 == SOCKET_ERROR && e0 == WSAEWOULDBLOCK && now_ms() - t0 < 50.0,
              "W334: HLE recv blockiert nie bei unentschiedenem Kopf (WSAEWOULDBLOCK, Spiel-Thread frei)");
        do { /* das Spiel fragt wieder (nicht blockierender Socket) */
            Sleep(5);
            k = locnet_recv(&A, s, b, sizeof b, 0);
            polls++;
        } while (k == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK && now_ms() - t0 < 1900.0);
        WaitForSingleObject(th, 2000);
        CloseHandle(th);
        if (k != 26) printf("HLE recv Kopf: k=%d err=%d polls=%d nach %.0f ms\n", k, WSAGetLastError(), polls, now_ms() - t0);
        CHECK(k == 26 && b[0] == 0x34 && b[4] == 1 && polls >= 1,
              "W334: HLE recv haelt einen unentschiedenen Kopf zurueck und liefert dann den ganzen Rahmen");
    }
    send(c, "\x37\x00\x00\x00\x34\x00\x00\x00\xFF", 9, 0); /* 0x37 gueltig, dann 0x34 mit n = -1 */
    Sleep(30);
    k = locnet_recv(&A, s, b, sizeof b, 0); /* fail closed: auch der gueltige Rahmen davor geht nicht mehr hinaus */
    CHECK(k == SOCKET_ERROR && WSAGetLastError() == WSAECONNRESET && A.st.guard > 0 && b[4] == 0,
          "W334: HLE recv: 0x34 mit negativer Anzahl -> Verbindung getrennt, kein Byte zum Spiel");
    k = locnet_recv(&A, s, b, sizeof b, 0);
    CHECK(k == SOCKET_ERROR && WSAGetLastError() == WSAECONNRESET, "W334: HLE recv: getrennter Strom bleibt getrennt");
    closesocket(c);
    locnet_closesocket(&A, s); /* wie das Spiel ueber den Hook: Filterzustand des Handles vergessen */
    /* Das Spiel liest seinen TCP-Strom auch ueber recvfrom (W334-Lauf L1): gleicher TCP-Filter, kein UDP-Filter */
    c = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    a = sa(ip4("127.0.0.25"), 46990); /* accept hat a mit der Gegenadresse ueberschrieben */
    connect(c, (struct sockaddr *)&a, sizeof a);
    al = sizeof a;
    s = accept(l, (struct sockaddr *)&a, &al);
    ioctlsocket(s, (long)FIONBIO, &nb);
    send(c, "\x37\x00\x00\x00", 4, 0); /* gueltiger Rahmen 0x37 (4 Byte) */
    Sleep(30);
    {
        struct sockaddr_in fr;
        int fl = sizeof fr;
        memset(&fr, 0x5A, sizeof fr);
        memset(b, 0, sizeof b);
        k = locnet_recvfrom(&A, s, b, sizeof b, 0, (struct sockaddr *)&fr, &fl);
        CHECK(k == 4 && b[0] == 0x37, "W334: HLE recvfrom auf dem TCP-Strom liefert gueltige Rahmen (TCP-Filter)");
    }
    {
        static const char bad[26] = {0x34, 0, 0, 0, 2}; /* 0x34 mit n = 2 (Stufe 2) */
        send(c, bad, sizeof bad, 0);
    }
    Sleep(30);
    memset(b, 0, sizeof b);
    k = locnet_recvfrom(&A, s, b, sizeof b, 0, NULL, NULL);
    CHECK(k == SOCKET_ERROR && WSAGetLastError() == WSAECONNRESET && b[0] == 0,
          "W334: HLE recvfrom auf dem TCP-Strom: 0x34 mit n = 2 -> Verbindung getrennt, kein Byte zum Spiel");
    closesocket(c);
    locnet_closesocket(&A, s); /* wie das Spiel ueber den Hook: Filterzustand des Handles vergessen */
    /* Kopf bleibt > 2 s unentschieden (Mitspieler schickt den Rest nie) -> getrennt, ohne dass recv je wartet */
    c = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    a = sa(ip4("127.0.0.25"), 46990);
    connect(c, (struct sockaddr *)&a, sizeof a);
    al = sizeof a;
    s = accept(l, (struct sockaddr *)&a, &al);
    ioctlsocket(s, (long)FIONBIO, &nb);
    send(c, "\x34\x00\x00\x00", 4, 0); /* 0x34 ohne Anzahl-Byte */
    {
        double t0 = now_ms(), worst = 0;
        int e = 0;
        do {
            double t1;
            Sleep(20);
            t1 = now_ms();
            k = locnet_recv(&A, s, b, sizeof b, 0);
            e = WSAGetLastError();
            if (now_ms() - t1 > worst) worst = now_ms() - t1;
        } while (k == SOCKET_ERROR && e == WSAEWOULDBLOCK && now_ms() - t0 < 3000.0);
        printf("HLE recv unentschieden: getrennt nach %.0f ms, laengster recv-Aufruf %.1f ms\n", now_ms() - t0, worst);
        CHECK(k == SOCKET_ERROR && e == WSAECONNRESET && now_ms() - t0 >= 1900.0 && worst < 200.0,
              "W334: HLE recv: Kopf > 2 s unentschieden -> Verbindung getrennt (kein Warten im Spiel-Thread)");
    }
    closesocket(c);
    locnet_closesocket(&A, s); /* wie das Spiel ueber den Hook: Filterzustand des Handles vergessen */
    closesocket(l);
    locnet_shutdown(&A);
}

/* W350 LOC-REJOIN: Abgang eines Mitspielers. Das Spiel wertet recv 0 nicht als Fehler und haelt den Platz (Geist);
 * das Netz-HLE meldet das Stromende als WSAECONNRESET (wie XNet), dauerhaft fuer diesen Socket. Wiederbeitritt von
 * derselben Adresse = neue Verbindung mit frischem Zustand, genau ein lebender Strom. */
static SOCKET w350_accept(locnet *A, SOCKET l, int ms)
{
    int i;
    for (i = 0; i < ms / 5; i++) {
        struct sockaddr_in r;
        int rl = sizeof r;
        SOCKET s = locnet_accept(A, l, (struct sockaddr *)&r, &rl);
        if (s != INVALID_SOCKET) return s;
        Sleep(5);
    }
    return INVALID_SOCKET;
}
/* liest, bis ein Ergebnis != WSAEWOULDBLOCK kommt (hoechstens ms); *err = WSAGetLastError() */
static int w350_recv(locnet *A, SOCKET s, char *b, int len, int ms, int *err)
{
    double t0 = now_ms();
    int k;
    do {
        k = locnet_recv(A, s, b, len, 0);
        *err = k == SOCKET_ERROR ? WSAGetLastError() : 0;
        if (!(k == SOCKET_ERROR && *err == WSAEWOULDBLOCK)) return k;
        Sleep(5);
    } while (now_ms() - t0 < ms);
    return k;
}
static SOCKET w350_join(locnet *A, locnet *C, SOCKET l, const struct sockaddr_in *to, SOCKET *c)
{
    u_long nb = 1;
    SOCKET s;
    *c = locnet_socket(C, AF_INET, SOCK_STREAM, IPPROTO_TCP);
    locnet_connect(C, *c, (const struct sockaddr *)to, sizeof *to);
    s = w350_accept(A, l, 2000);
    if (s != INVALID_SOCKET) ioctlsocket(s, (long)FIONBIO, &nb);
    return s;
}
static void w350_tests(void)
{
    static const char ka[4] = {0x37, 0, 0, 0}; /* Keepalive 0x37 (4 Byte) */
    locnet A, C;
    SOCKET l, c, s, prev = INVALID_SOCKET;
    struct sockaddr_in a, to;
    int k, k2, e, e2, i, ok_leave = 1, ok_new = 1, ok_once = 1, joins = 0;
    char b[64];
    u_long nb = 1;
    if (!locnet_init(&A, "127.0.0.26", 46100, "none", 10, lg) || !locnet_init(&C, "127.0.0.27", 46100, "none", 10, lg)) {
        CHECK(0, "W350: Abgangs-Test startet");
        return;
    }
    l = locnet_socket(&A, AF_INET, SOCK_STREAM, IPPROTO_TCP);
    a = sa(INADDR_ANY, 1000);
    locnet_bind(&A, l, (struct sockaddr *)&a, sizeof a);
    listen(l, 5);
    ioctlsocket(l, (long)FIONBIO, &nb);
    to = sa(A.self_ip, 1000);
    /* 5x beitreten, Rahmen tauschen, geordnet verlassen (closesocket = FIN) */
    for (i = 0; i < 5; i++) {
        long leave0 = A.st.leave;
        s = w350_join(&A, &C, l, &to, &c);
        if (s == INVALID_SOCKET) {
            ok_new = 0;
            closesocket(c);
            break;
        }
        joins++;
        k = locnet_recv(&A, s, b, sizeof b, 0); /* frische Verbindung: nichts da, kein Reset (auch bei gleichem Handle) */
        e = WSAGetLastError();
        if (!(k == SOCKET_ERROR && e == WSAEWOULDBLOCK)) ok_new = 0;
        send(c, ka, 4, 0);
        k = w350_recv(&A, s, b, sizeof b, 1000, &e);
        if (k != 4 || b[0] != 0x37) ok_new = 0;
        locnet_closesocket(&C, c); /* Abgang (Spiel ueber den Hook) */
        k = w350_recv(&A, s, b, sizeof b, 1000, &e);
        if (!(k == SOCKET_ERROR && e == WSAECONNRESET)) ok_leave = 0;
        k = locnet_recv(&A, s, b, sizeof b, 0);
        e = WSAGetLastError();
        if (!(k == SOCKET_ERROR && e == WSAECONNRESET)) ok_leave = 0; /* bleibt getrennt */
        if (A.st.leave != leave0 + 1) ok_once = 0;                    /* ein Abgang je Verbindung */
        if (prev != INVALID_SOCKET) locnet_closesocket(&A, prev);
        prev = s; /* das Spiel schliesst den alten Platz erst spaeter: der neue Strom darf davon nichts erben */
    }
    if (prev != INVALID_SOCKET) locnet_closesocket(&A, prev);
    CHECK(joins == 5 && ok_new, "W350: 5x Wiederbeitritt derselben Adresse - je ein frischer Strom, Rahmen kommen an");
    CHECK(ok_leave, "W350: geordneter Abgang (FIN) -> Spiel sieht WSAECONNRESET, auch beim naechsten recv");
    CHECK(ok_once && A.st.leave == 5, "W350: Abgangszaehler = 5 (einmal je Verbindung)");
    /* harter Abbruch (RST, z. B. beendeter Prozess) */
    s = w350_join(&A, &C, l, &to, &c);
    if (s != INVALID_SOCKET) {
        struct linger lg0 = {1, 0};
        setsockopt(c, SOL_SOCKET, SO_LINGER, (const char *)&lg0, sizeof lg0);
        closesocket(c);
        k = w350_recv(&A, s, b, sizeof b, 1000, &e);
        CHECK(k == SOCKET_ERROR && e == WSAECONNRESET, "W350: harter Abbruch (RST) -> WSAECONNRESET");
        locnet_closesocket(&A, s);
    } else {
        CHECK(0, "W350: harter Abbruch (Verbindung)");
        closesocket(c);
    }
    /* letzter Rahmen, dann Abgang: erst der Rahmen, dann WSAECONNRESET (nichts geht verloren) */
    s = w350_join(&A, &C, l, &to, &c);
    if (s != INVALID_SOCKET) {
        send(c, ka, 4, 0);
        locnet_closesocket(&C, c);
        Sleep(30);
        k = w350_recv(&A, s, b, sizeof b, 1000, &e);
        k2 = w350_recv(&A, s, b + 8, sizeof b - 8, 1000, &e2);
        CHECK(k == 4 && b[0] == 0x37 && k2 == SOCKET_ERROR && e2 == WSAECONNRESET,
              "W350: letzter Rahmen vor dem Abgang kommt noch an, danach WSAECONNRESET");
        locnet_closesocket(&A, s);
    } else {
        CHECK(0, "W350: Rahmen vor Abgang (Verbindung)");
        closesocket(c);
    }
    /* unvollstaendiger Rahmen, dann Abgang: der Kopf (Typ 0x37) ist entschieden, die Teilbytes darf der Filter
     * weitergeben (Strom, das Spiel puffert); danach muss der Abgang kommen, nie recv 0 */
    s = w350_join(&A, &C, l, &to, &c);
    if (s != INVALID_SOCKET) {
        send(c, ka, 2, 0);
        locnet_closesocket(&C, c);
        Sleep(30);
        k = w350_recv(&A, s, b, sizeof b, 3000, &e);
        if (k > 0) k = w350_recv(&A, s, b, sizeof b, 3000, &e);
        CHECK(k == SOCKET_ERROR && e == WSAECONNRESET, "W350: halber Rahmen + Abgang -> danach WSAECONNRESET");
        locnet_closesocket(&A, s);
    } else {
        CHECK(0, "W350: halber Rahmen (Verbindung)");
        closesocket(c);
    }
    /* Schalter loc_net_leave_reset=0 (fin_pass): altes Verhalten recv 0 */
    A.fin_pass = 1;
    s = w350_join(&A, &C, l, &to, &c);
    if (s != INVALID_SOCKET) {
        locnet_closesocket(&C, c);
        k = w350_recv(&A, s, b, sizeof b, 1000, &e);
        CHECK(k == 0, "W350: loc_net_leave_reset=0 reicht recv 0 durch (Vergleichsweg)");
        locnet_closesocket(&A, s);
    } else {
        CHECK(0, "W350: Vergleichsweg (Verbindung)");
        closesocket(c);
    }
    A.fin_pass = 0;
    closesocket(l);
    locnet_shutdown(&C);
    locnet_shutdown(&A);
}

static void vector_tests(const char *path, int required)
{
    char *js = jm_load(path), name[96];
    const char *st, *sb, *in, *v, *arr;
    static uint8_t c[8192], d[8192], out[8192];
    uint8_t a[64], b[64], tag[16], th[32], prk[32];
    int i, n, k, ok;
    if (!js) {
        printf("Hinweis: Testvektoren %s nicht lesbar - Vektor-Pruefungen uebersprungen\n", path);
        /* Standardlauf: die Vektoren liegen unter net/tools (privat, nicht im Community-Export); der Start-KAT
         * (sbe2e_selftest) laeuft trotzdem. Mit --vectors PFAD ist die Datei Pflicht. */
        if (required) CHECK(0, "W334: sbt2_vectors.json lesbar");
        return;
    }
    st = jm_get(js, "standard");
    /* X25519 RFC 7748 §5.2 und §6.1 */
    v = jm_get(st, "x25519_rfc7748_5_2");
    jm_hex(jm_get(v, "scalar"), a, 32);
    jm_hex(jm_get(v, "u"), b, 32);
    k = sbe2e_x25519(a, b, out);
    printf("X25519 RFC 7748 §5.2: %s\n", k == 0 ? (hexeq(jm_get(v, "out"), out, 32) ? "gleich" : "ABWEICHUNG") : "von CNG abgelehnt");
    /* W334 (B): der u-Wert von §5.2 liegt nicht in der Untergruppe primer Ordnung (l*P != O, nachgerechnet);
     * CNG prueft das beim Import und lehnt ab. Echte oeffentliche Schluessel (Skalar * Basispunkt) liegen immer
     * darin - die Abweichung ist nur strenger (fail closed, SECURITY.md §11 Aenderung W334). */
    CHECK((k == 0 && hexeq(jm_get(v, "out"), out, 32)) || k < 0,
          "Vektor: X25519 RFC 7748 §5.2 (gleich oder als Punkt ausserhalb der Untergruppe abgelehnt)");
    v = jm_get(st, "x25519_rfc7748_6_1");
    {
        sbe2e_kp kp;
        uint8_t pub[32];
        jm_hex(jm_get(v, "alice_priv"), a, 32);
        jm_hex(jm_get(v, "bob_pub"), b, 32);
        ok = sbe2e_x25519(a, b, out) == 0 && hexeq(jm_get(v, "shared"), out, 32);
        ok = ok && sbe2e_kp_import(&kp, a, pub) == 0 && hexeq(jm_get(v, "alice_pub"), pub, 32);
        sbe2e_kp_free(&kp);
        jm_hex(jm_get(v, "bob_priv"), a, 32);
        jm_hex(jm_get(v, "alice_pub"), b, 32);
        ok = ok && sbe2e_x25519(a, b, out) == 0 && hexeq(jm_get(v, "shared"), out, 32);
        ok = ok && sbe2e_kp_import(&kp, a, pub) == 0 && hexeq(jm_get(v, "bob_pub"), pub, 32);
        sbe2e_kp_free(&kp);
        CHECK(ok, "Vektor: X25519 RFC 7748 §6.1 (beide Seiten, oeffentliche Schluessel)");
    }
    /* HKDF RFC 5869 TC1 */
    v = jm_get(st, "hkdf_rfc5869_tc1");
    {
        int il = jm_hex(jm_get(v, "ikm"), a, 64), sl = jm_hex(jm_get(v, "salt"), b, 64), nl = jm_hex(jm_get(v, "info"), c, 64);
        int len = (int)jm_num(jm_get(v, "len"));
        sbe2e_hkdf_extract(b, sl, a, il, prk);
        ok = hexeq(jm_get(v, "prk"), prk, 32) && sbe2e_hkdf_expand(prk, c, nl, out, len) == 0 && hexeq(jm_get(v, "okm"), out, len);
        CHECK(ok, "Vektor: HKDF-SHA256 RFC 5869 TC1");
    }
    /* AES-256-GCM TC13/14/16 */
    {
        static const char *tcs[3] = {"aes256gcm_tc13", "aes256gcm_tc14", "aes256gcm_tc16"};
        for (i = 0; i < 3; i++) {
            uint8_t key[32], iv[12], aad[64];
            int pl, al;
            v = jm_get(st, tcs[i]);
            jm_hex(jm_get(v, "key"), key, 32);
            jm_hex(jm_get(v, "iv"), iv, 12);
            pl = jm_hex(jm_get(v, "pt"), c, sizeof c);
            al = jm_hex(jm_get(v, "aad"), aad, sizeof aad);
            ok = sbe2e_gcm(1, key, iv, aad, al, c, pl, out, tag) == 0 && hexeq(jm_get(v, "ct"), out, pl) &&
                 hexeq(jm_get(v, "tag"), tag, 16);
            ok = ok && sbe2e_gcm(0, key, iv, aad, al, out, pl, d, tag) == 0 && memcmp(d, c, (size_t)pl) == 0;
            tag[0] ^= 1;
            ok = ok && sbe2e_gcm(0, key, iv, aad, al, out, pl, d, tag) != 0;
            _snprintf_s(name, sizeof name, _TRUNCATE, "Vektor: AES-256-GCM %s (versiegeln, oeffnen, falscher Tag)", tcs[i] + 10);
            CHECK(ok, name);
        }
    }
    /* SBT2: Ableitung */
    sb = jm_get(js, "sbt2");
    in = jm_get(sb, "inputs");
    {
        sbe2e_side sa_, sb_;
        uint8_t apriv[32], bpriv[32], pn[16], pub[32], shared[32];
        sbe2e_kp ka, kb;
        sbe2e_link la, lb;
        const char *A_ = jm_get(in, "a"), *B_ = jm_get(in, "b");
        memset(&sa_, 0, sizeof sa_);
        memset(&sb_, 0, sizeof sb_);
        sa_.cid = (uint32_t)jm_num(jm_get(A_, "cid"));
        sa_.account = (uint32_t)jm_num(jm_get(A_, "account"));
        jm_str(jm_get(A_, "pilot"), sa_.pilot, sizeof sa_.pilot);
        jm_hex(jm_get(A_, "pub"), sa_.pub, 32);
        jm_hex(jm_get(A_, "priv"), apriv, 32);
        sb_.cid = (uint32_t)jm_num(jm_get(B_, "cid"));
        sb_.account = (uint32_t)jm_num(jm_get(B_, "account"));
        jm_str(jm_get(B_, "pilot"), sb_.pilot, sizeof sb_.pilot);
        jm_hex(jm_get(B_, "pub"), sb_.pub, 32);
        jm_hex(jm_get(B_, "priv"), bpriv, 32);
        jm_hex(jm_get(in, "pair_nonce"), pn, 16);
        ok = sbe2e_transcript(th, (uint32_t)jm_num(jm_get(in, "lobby_id")), pn, &sa_, &sb_) == 0 &&
             hexeq(jm_get(sb, "transcript_hash"), th, 32);
        CHECK(ok, "Vektor: SBT2 Transkript-Hash");
        ok = sbe2e_x25519(apriv, sb_.pub, shared) == 0 && hexeq(jm_get(sb, "shared"), shared, 32) &&
             sbe2e_x25519(bpriv, sa_.pub, out) == 0 && memcmp(out, shared, 32) == 0;
        sbe2e_hkdf_extract(th, 32, shared, 32, prk);
        ok = ok && hexeq(jm_get(sb, "prk"), prk, 32);
        sbe2e_hkdf_expand(prk, "sbt2 k lo>hi", 12, out, 32);
        ok = ok && hexeq(jm_get(sb, "k_lohi"), out, 32);
        sbe2e_hkdf_expand(prk, "sbt2 k hi>lo", 12, out, 32);
        ok = ok && hexeq(jm_get(sb, "k_hilo"), out, 32);
        CHECK(ok, "Vektor: SBT2 Z, PRK, k_lohi, k_hilo");
        ok = sbe2e_kp_import(&ka, apriv, pub) == 0 && memcmp(pub, sa_.pub, 32) == 0 && sbe2e_kp_import(&kb, bpriv, pub) == 0 &&
             sbe2e_derive(&ka, sb_.pub, th, sa_.cid, sb_.cid, &la) == 0 &&
             sbe2e_derive(&kb, sa_.pub, th, sb_.cid, sa_.cid, &lb) == 0 &&
             la.sid == (uint32_t)jm_num(jm_get(sb, "sid")) && lb.sid == la.sid;
        CHECK(ok, "Vektor: SBT2 sid und Ableitung beider Seiten (sbe2e_derive)");
        /* Punkte kleiner Ordnung -> Abbruch */
        arr = jm_get(sb, "low_order_points");
        k = 0;
        for (i = 0; i < jm_len(arr); i++) {
            sbe2e_link lx;
            jm_hex(jm_idx(arr, i), b, 32);
            if (sbe2e_derive(&ka, b, th, sa_.cid, sb_.cid, &lx) != 0 && !lx.valid) k++;
            sbe2e_link_free(&lx);
        }
        CHECK(k == jm_len(arr) && k == 3, "Vektor: 3 Punkte kleiner Ordnung -> Ableitung abgelehnt");
        /* Pakete: gueltige bitgenau versiegeln + oeffnen, ungueltige verwerfen */
        arr = jm_get(sb, "packets");
        for (i = 0; i < jm_len(arr); i++) {
            const char *p = jm_idx(arr, i);
            char kn[16];
            int valid = jm_true(jm_get(p, "valid")), pl;
            int lohi;
            sbe2e_link rx, tx;
            jm_str(jm_get(p, "name"), name, sizeof name);
            jm_str(jm_get(p, "key"), kn, sizeof kn);
            lohi = strcmp(kn, "k_lohi") == 0;
            /* Empfaenger: k_lohi -> Seite hi (a, cid 9); Sender: lo (b) */
            sbe2e_link_from_prk(prk, lohi ? 0 : 1, &rx);
            sbe2e_link_from_prk(prk, lohi ? 1 : 0, &tx);
            pl = jm_hex(jm_get(p, "packet"), c, sizeof c);
            n = sbe2e_open(&rx, c, pl, d, sizeof d);
            if (valid) {
                uint64_t ctr = (uint64_t)jm_num(jm_get(p, "ctr"));
                int tl = jm_hex(jm_get(p, "pt"), a, sizeof a);
                ok = n == tl && memcmp(d, a, (size_t)tl) == 0;
                tx.tx_ctr = ctr - 1;
                k = sbe2e_seal(&tx, a, tl, out, sizeof out);
                ok = ok && k == pl && memcmp(out, c, (size_t)pl) == 0;
            } else {
                ok = n < 0;
            }
            sbe2e_link_free(&rx);
            sbe2e_link_free(&tx);
            {
                char msg[160];
                _snprintf_s(msg, sizeof msg, _TRUNCATE, "Vektor: SBT2-Paket \"%s\" %s", name,
                            valid ? "bitgenau versiegelt und geoeffnet" : "verworfen");
                CHECK(ok, msg);
            }
        }
        sbe2e_link_free(&la);
        sbe2e_link_free(&lb);
        sbe2e_kp_free(&ka);
        sbe2e_kp_free(&kb);
    }
    /* Wiederholungsfenster */
    {
        sbe2e_link w;
        memset(&w, 0, sizeof w);
        arr = jm_get(js, "replay");
        ok = jm_len(arr) > 10;
        for (i = 0; i < jm_len(arr); i++) {
            const char *e = jm_idx(arr, i);
            uint64_t ctr = (uint64_t)jm_num(jm_get(e, "ctr"));
            int acc = sbe2e_win_check(&w, ctr) && jm_true(jm_get(e, "tag_ok"));
            if (acc) sbe2e_win_commit(&w, ctr);
            if (acc != jm_true(jm_get(e, "accept"))) {
                ok = 0;
                printf("  Fenster: Schritt %d ctr %llu falsch\n", i, (unsigned long long)ctr);
            }
        }
        CHECK(ok, "Vektor: Wiederholungsfenster (Duplikat, verspaetet, zu alt, falscher Tag aendert nichts, ctr 0, 2^32+1)");
    }
    /* Gastfilter: Spieltabelle, TCP, UDP */
    {
        const char *f = jm_get(js, "filter"), *gl = jm_get(f, "game_len");
        int typ, bad = 0;
        for (typ = 0; typ < 0x40; typ++) {
            char key[8];
            uint8_t fr[8] = {0};
            const char *e;
            if (typ == 0x34) continue;
            _snprintf_s(key, sizeof key, _TRUNCATE, "0x%02X", typ);
            e = jm_get(gl, key);
            fr[0] = (uint8_t)typ;
            if (lguard_frame_len(fr, 8) != (e ? (int)jm_num(e) : 0)) bad++;
        }
        CHECK(bad == 0, "Vektor: Laengentabelle des Spiels (FUN_0004EFE0) identisch");
        arr = jm_get(f, "tcp");
        for (i = 0; i < jm_len(arr); i++) {
            const char *e = jm_idx(arr, i), *ch = jm_get(e, "chunks"), *ou = jm_get(e, "out");
            int okexp = jm_true(jm_get(e, "ok")), j, fail = 0, viol = 0;
            lguard_tcp *g = (lguard_tcp *)malloc(sizeof *g);
            lguard_tcp_init(g);
            jm_str(jm_get(e, "name"), name, sizeof name);
            for (j = 0; j < jm_len(ch); j++) {
                int cl = jm_hex(jm_idx(ch, j), c, sizeof c), ol = jm_hex(jm_idx(ou, j), d, sizeof d);
                k = lguard_tcp_feed(g, c, cl, out, sizeof out);
                if (k < 0) {
                    viol = 1;
                    break;
                }
                if (k != ol || memcmp(out, d, (size_t)k) != 0) fail = 1;
            }
            free(g);
            {
                char msg[160];
                _snprintf_s(msg, sizeof msg, _TRUNCATE, "Vektor: TCP-Filter \"%s\" %s", name, okexp ? "freigegeben" : "Verstoss");
                CHECK(okexp ? (!viol && !fail) : viol, msg);
            }
            {
                /* W339: derselbe Strom ueber den HLE-Hook-Pfad (lguard_walk_tcp ohne Puffer, wie recv mit MSG_PEEK),
                 * einmal mit grossem Spielpuffer, einmal mit 7-Byte-Puffer (Rahmen werden mittendrin entnommen) */
                static uint8_t all[16384];
                int tot = 0, pass;
                for (j = 0; j < jm_len(ch); j++) tot += jm_hex(jm_idx(ch, j), all + tot, (int)sizeof all - tot);
                for (pass = 0; pass < 2; pass++) {
                    lguard_walk w = {0};
                    int pos = 0, wv = 0, why = 0;
                    char msg[160];
                    for (;;) {
                        int kk = lguard_walk_tcp(&w, all + pos, tot - pos, 0, &why), take;
                        if (kk < 0) {
                            wv = 1;
                            break;
                        }
                        if (kk == 0) break;
                        take = pass ? (kk < 7 ? kk : 7) : kk;
                        lguard_walk_advance(&w, all + pos, tot - pos, take);
                        pos += take;
                    }
                    _snprintf_s(msg, sizeof msg, _TRUNCATE, "Vektor: Hook-Pfad%s \"%s\" %s", pass ? " (7-B-Puffer)" : "", name,
                                okexp ? "freigegeben" : "Verstoss");
                    CHECK(okexp ? (!wv && pos == tot) : wv, msg);
                }
            }
        }
        arr = jm_get(f, "udp");
        for (i = 0; i < jm_len(arr); i++) {
            const char *e = jm_idx(arr, i);
            int dl = jm_hex(jm_get(e, "dgram"), c, sizeof c);
            char msg[160];
            jm_str(jm_get(e, "name"), name, sizeof name);
            _snprintf_s(msg, sizeof msg, _TRUNCATE, "Vektor: UDP-Filter \"%s\"", name);
            CHECK(lguard_udp_ok((uint16_t)jm_num(jm_get(e, "port")), c, dl) == jm_true(jm_get(e, "ok")), msg);
        }
    }
    free(js);
}


/* W334: TLS-Pruefung gegen einen laufenden (Loopback-)Treffpunkt: Handshake mit Pin(s), bei Erfolg eine Zeile senden.
 * --expect fail: Handshake MUSS scheitern und es darf kein Anwendungsbyte gesendet werden (Mitschnitt am Server). */
static int tls_check(int argc, char **argv, const char *hp)
{
    char host[64], pins[200] = "", expect[8] = "ok", *ctx = NULL, *tok;
    uint8_t pin[2][32];
    int np = 0, i, r = SBTLS_WANT_IO, wrote = 0;
    uint16_t port;
    struct sockaddr_in a;
    SOCKET s;
    sbtls *t = NULL;
    u_long nb = 1;
    double t0;
    locnet ln; /* startet Winsock ueber den Netz-Kern */
    if (!locnet_init(&ln, "127.0.0.26", 47200, "none", 10, lg)) return 2;
    memset(pin, 0, sizeof pin);
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--spki") == 0 && i + 1 < argc) strncpy_s(pins, sizeof pins, argv[i + 1], _TRUNCATE);
        if (strcmp(argv[i], "--expect") == 0 && i + 1 < argc) strncpy_s(expect, sizeof expect, argv[i + 1], _TRUNCATE);
    }
    for (tok = strtok_s(pins, ",", &ctx); tok && np < 2; tok = strtok_s(NULL, ",", &ctx)) {
        if (strcmp(tok, "-") == 0) { np++; continue; } /* leerer Pin */
        if (sbtls_parse_pin(tok, pin[np])) np++;
    }
    {
        const char *cl = strrchr(hp, ':');
        if (!cl || (size_t)(cl - hp) >= sizeof host) return 2;
        memcpy(host, hp, (size_t)(cl - hp));
        host[cl - hp] = 0;
        port = (uint16_t)atoi(cl + 1);
    }
    a = sa(ip4(host), port);
    s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (connect(s, (struct sockaddr *)&a, sizeof a) != 0) {
        printf("tls_check: connect fehlgeschlagen\n");
        return 2;
    }
    ioctlsocket(s, (long)FIONBIO, &nb);
    if (sbtls_client_new(&t, s, "relay.steelbound.dev", (const uint8_t(*)[32])pin, np > 0 ? np : 1) == SBTLS_OK) {
        t0 = now_ms();
        while ((r = sbtls_handshake(t)) == SBTLS_WANT_IO && now_ms() - t0 < 10000) Sleep(5);
    } else {
        r = SBTLS_FAIL;
    }
    if (r == SBTLS_OK) {
        char line[] = "{\"t\":\"ping\"}\n", rb[256];
        int k = 0;
        wrote = sbtls_write(t, line, (int)strlen(line)) == SBTLS_OK;
        t0 = now_ms();
        while (now_ms() - t0 < 3000 && (k = sbtls_read(t, rb, sizeof rb - 1)) == SBTLS_WANT_IO) Sleep(5);
        printf("tls_check: verbunden (%s), Antwort %d Byte\n", sbtls_version(t), k > 0 ? k : 0);
    } else {
        /* Versuch, trotzdem zu schreiben: muss abgelehnt werden (kein Anwendungsbyte vor bestandener Pruefung) */
        wrote = t && sbtls_write(t, "x", 1) == SBTLS_OK;
        printf("tls_check: abgelehnt (%s)%s\n", sbtls_error(t), t && sbtls_pin_failed(t) ? " [Pin]" : "");
    }
    sbtls_free(t);
    closesocket(s);
    locnet_shutdown(&ln);
    if (strcmp(expect, "fail") == 0) return (r != SBTLS_OK && !wrote) ? 0 : 1;
    return (r == SBTLS_OK && wrote) ? 0 : 1;
}

/* ---------- W335 NET-AUDIT: Regressionstests der Client-Befunde N1-N3 ---------- */
/* W350: Abgang ueber den eigenen Transport: Strom-FIN (S_FIN) bzw. Ende des Mitspielers (BYE) -> der Stellvertreter
 * schliesst den Strom zum Spiel; das Spiel sieht WSAECONNRESET. Wiederbeitritt dazwischen erbt nichts. */
static void w350_tun_tests(void)
{
    static const char ka[4] = {0x37, 0, 0, 0};
    tun_pair P;
    SOCKET acon, bacc, blis;
    char b[64];
    int k, e, i;
    u_long nb = 1;
    if (!tun_pair_start(&P, 42000, NULL, NULL, 0, 0)) {
        CHECK(0, "W350 Transport: Verbindung A<->B steht");
        tun_pair_stop(&P);
        return;
    }
    if (!tun_tcp(&P, &acon, &bacc, &blis)) {
        CHECK(0, "W350 Transport: TCP ueber den Transport");
        tun_pair_stop(&P);
        return;
    }
    ioctlsocket(bacc, (long)FIONBIO, &nb);
    locnet_send(&P.A, acon, ka, 4, 0);
    k = w350_recv(&P.B, bacc, b, sizeof b, 2000, &e);
    CHECK(k == 4 && b[0] == 0x37, "W350 Transport: Rahmen ueber den Strom");
    locnet_closesocket(&P.A, acon); /* Abgang: S_FIN durch den Transport */
    k = w350_recv(&P.B, bacc, b, sizeof b, 3000, &e);
    CHECK(k == SOCKET_ERROR && e == WSAECONNRESET, "W350 Transport: Strom-FIN des Mitspielers -> WSAECONNRESET beim Host");
    locnet_closesocket(&P.B, bacc);
    /* Wiederbeitritt, dann Ende des Mitspielers (BYE, Verbindung weg) */
    {
        struct sockaddr_in to = sa(P.B.self_ip, 1000);
        acon = locnet_socket(&P.A, AF_INET, SOCK_STREAM, IPPROTO_TCP);
        locnet_connect(&P.A, acon, (struct sockaddr *)&to, sizeof to);
    }
    bacc = INVALID_SOCKET;
    for (i = 0; i < 300 && bacc == INVALID_SOCKET; i++) {
        struct sockaddr_in r;
        int rl = sizeof r;
        bacc = locnet_accept(&P.B, blis, (struct sockaddr *)&r, &rl);
        if (bacc == INVALID_SOCKET) Sleep(10);
    }
    CHECK(bacc != INVALID_SOCKET, "W350 Transport: Wiederbeitritt (neuer Strom angenommen)");
    if (bacc != INVALID_SOCKET) {
        ioctlsocket(bacc, (long)FIONBIO, &nb);
        locnet_send(&P.A, acon, ka, 4, 0);
        k = w350_recv(&P.B, bacc, b, sizeof b, 2000, &e);
        CHECK(k == 4 && b[0] == 0x37, "W350 Transport: neuer Strom erbt keinen Abgang (Rahmen kommt an)");
        locnet_shutdown(&P.A); /* Mitspieler hart weg (Prozessende: kein BYE, kein FIN) */
        k = w350_recv(&P.B, bacc, b, sizeof b, 1000, &e);
        CHECK(k == SOCKET_ERROR && (e == WSAEWOULDBLOCK || e == WSAECONNRESET),
              "W350 Transport: Mitspieler hart weg -> Strom still oder Reset, nie recv 0 (Original: 300 stille Polls entfernen)");
        locnet_closesocket(&P.B, bacc);
    } else {
        locnet_shutdown(&P.A);
    }
    closesocket(blis);
    locnet_shutdown(&P.B);
}

/* W409 LOC-MESH-KICK: Strom-OPEN zu einem Spiel, das TCP 1000 (noch) nicht lauscht. Das Original wiederholt einen
 * abgelehnten connect; beim Mitspieler steht die Verbindung zum Stellvertreter schon - ein sofortiges S_FIN wurde ihm
 * als Verbindungsreset gemeldet (W350) und sein Spiel entfernte uns (Rauswurf beim Beitritt zu 3+ Spielern). Jetzt
 * haelt der Empfaenger das OPEN bis open_hold_ms und verbindet neu. Fall 1: B lauscht erst nach ~800 ms (gehalten,
 * Rahmen kommen in beiden Richtungen an, kein Reset bei A). Fall 2: wie unter Linux sofort abgelehnt (TEST
 * test_refuse_ms, Windows wiederholt das SYN auf Loopback sonst ~2 s), mit Halten. Fall 3: open_hold=0 (altes
 * Verhalten) -> sofort Reset. Fall 4: abgelehnt ueber das Halten hinaus -> Reset nach etwa open_hold_ms (begrenzt). */
/* W869: Spiel-Thread von B nachbilden (loc_net.c schreibt pub_w/pub_ms alle 8 Bilder) - eigener Thread, weil recv bei A
 * (W519 Stillstand halten) den Testfaden blockieren kann. ms = Zeit seit dem OPEN. */
static volatile LONG s_w869_run;
static locnet *s_w869_n;
static double s_w869_t0;
static DWORD WINAPI w869_game_thread(LPVOID p)
{
    (void)p;
    while (s_w869_run) {
        double ms = now_ms() - s_w869_t0;
        if (!(s_w869_sim == 2 && ms > 500.0)) {
            InterlockedExchange(&s_w869_n->pub_w[2], 0x1000000 | (s_w869_sim == 3 ? 0x0A : 0x30));
            DWORD tk = GetTickCount();
            InterlockedExchange(&s_w869_n->pub_ms, (LONG)(tk ? tk : 1u));
        }
        Sleep(30);
    }
    return 0;
}

/* expect: 1 = gehalten und angenommen, 0 = sofort Reset, 2 = Reset nach dem Halten */
static void w409_case(int base, int hold, int refuse_ms, int listen_after_ms, int expect, const char *what)
{
    static const char ka[4] = {0x37, 0, 0, 0};
    tun_pair P;
    SOCKET acon, bacc = INVALID_SOCKET, blis = INVALID_SOCKET;
    struct sockaddr_in to, l = sa(INADDR_ANY, 1000);
    char b[64], msg[200];
    int k, e = 0;
    u_long nb = 1;
    double t0, t_reset = -1.0;
    HANDLE gth = NULL;
    if (s_w869_lim >= 0) hold = s_w869_lim; /* W869: erwartete Grenze; open_hold_ms selbst setzt der Aufrufer */
    else s_open_hold = hold;
    s_refuse_b = refuse_ms;
    if (!tun_pair_start(&P, base, NULL, NULL, 0, 0)) {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, "W409 %s: Verbindung A<->B steht", what);
        CHECK(0, msg);
        tun_pair_stop(&P);
        s_open_hold = -1;
        s_refuse_b = 0;
        return;
    }
    if (listen_after_ms == 0) { /* B lauscht schon (nur der TEST-Schalter lehnt ab) */
        blis = locnet_socket(&P.B, AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (locnet_bind(&P.B, blis, (struct sockaddr *)&l, sizeof l) == 0 && listen(blis, 5) == 0)
            ioctlsocket(blis, (long)0x8004667E, &nb);
    }
    to = sa(P.B.self_ip, 1000);
    acon = locnet_socket(&P.A, AF_INET, SOCK_STREAM, IPPROTO_TCP);
    k = locnet_connect(&P.A, acon, (struct sockaddr *)&to, sizeof to);
    ioctlsocket(acon, (long)FIONBIO, &nb);
    t0 = now_ms();
    if (s_w869_sim) { /* W869 */
        s_w869_n = &P.B;
        s_w869_t0 = t0;
        s_w869_run = 1;
        gth = CreateThread(NULL, 0, w869_game_thread, NULL, 0, NULL);
    }
    locnet_send(&P.A, acon, ka, 4, 0); /* Spiel sendet sofort nach dem connect (Rahmen wartet beim Empfaenger) */
    while (now_ms() - t0 < (listen_after_ms > 0 ? listen_after_ms : listen_after_ms == 0 ? refuse_ms + 300 : hold + 1500)) {
        k = locnet_recv(&P.A, acon, b, sizeof b, 0);
        e = k == SOCKET_ERROR ? WSAGetLastError() : 0;
        if (!(k == SOCKET_ERROR && e == WSAEWOULDBLOCK)) {
            t_reset = now_ms() - t0;
            break;
        }
        Sleep(5);
    }
    if (listen_after_ms > 0 && t_reset < 0) {
        blis = locnet_socket(&P.B, AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (locnet_bind(&P.B, blis, (struct sockaddr *)&l, sizeof l) == 0 && listen(blis, 5) == 0)
            ioctlsocket(blis, (long)0x8004667E, &nb);
    }
    if (listen_after_ms >= 0 && t_reset < 0 && blis != INVALID_SOCKET) bacc = w350_accept(&P.B, blis, 2500);
    if (expect == 1) {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, "W409 %s: kein Reset bei A, solange B noch nicht lauscht (OPEN gehalten)", what);
        CHECK(t_reset < 0, msg);
        _snprintf_s(msg, sizeof msg, _TRUNCATE, "W409 %s: B nimmt den gehaltenen Strom an, sobald es lauscht", what);
        CHECK(bacc != INVALID_SOCKET, msg);
        if (bacc != INVALID_SOCKET) {
            ioctlsocket(bacc, (long)FIONBIO, &nb);
            k = w350_recv(&P.B, bacc, b, sizeof b, 2000, &e);
            _snprintf_s(msg, sizeof msg, _TRUNCATE, "W409 %s: Rahmen von vor dem Annehmen kommt bei B an", what);
            CHECK(k == 4 && b[0] == 0x37, msg);
            locnet_send(&P.B, bacc, ka, 4, 0);
            k = w350_recv(&P.A, acon, b, sizeof b, 2000, &e);
            _snprintf_s(msg, sizeof msg, _TRUNCATE, "W409 %s: Antwort B -> A ueber denselben Strom", what);
            CHECK(k == 4 && b[0] == 0x37, msg);
            closesocket(bacc);
        }
    } else if (expect == 0) {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, "W409 %s: ohne Halten sofort Reset bei A (altes Verhalten)", what);
        CHECK(t_reset >= 0 && t_reset < 600 && e == WSAECONNRESET, msg);
    } else {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, "W409 %s: Reset bei A erst nach dem Halten (%.0f ms, Grenze %d ms)", what,
                    t_reset, hold);
        CHECK(t_reset >= hold - 300 && t_reset < hold + 1500 && e == WSAECONNRESET, msg);
    }
    if (gth) { /* W869 */
        InterlockedExchange(&s_w869_run, 0);
        WaitForSingleObject(gth, 2000);
        CloseHandle(gth);
    }
    if (blis != INVALID_SOCKET) closesocket(blis);
    locnet_closesocket(&P.A, acon);
    tun_pair_stop(&P);
    s_open_hold = -1;
    s_refuse_b = 0;
}

/* W869 ISSUE-251: Matchstart auf langsamen Geraeten (Steam Deck/Proton) - das eigene Spiel lauscht erst nach > 3 s, der
 * Strom des Mitspielers wurde nach open_hold_ms (3000) geschlossen. Jetzt bis open_hold_start_ms (10000), solange B
 * nachweislich startet (lauscht nicht, Spielschleife lebt, Lobby-Zustand im Startablauf). */
static void w869_case(int base, int refuse_ms, int sim, int expect, int lim, const char *what)
{
    s_open_hold = 3000;
    s_hold_start = 10000;
    s_w869_sim = sim;
    s_w869_lim = lim;
    w409_case(base, lim, refuse_ms, 0, expect, what);
    s_hold_start = -1;
    s_w869_sim = 0;
    s_w869_lim = -1;
}

static void w869_tests(void)
{
    const char *why = NULL;
    const long S = 0x1000000;
    /* reine Grenze */
    CHECK(loctun_open_hold_limit(3000, 10000, 0, S | 0x30, 100, &why) == 10000 && why && !why[0],
          "W869 Grenze: startet (lauscht nicht, lebt, 0x30) -> 10000");
    CHECK(loctun_open_hold_limit(3000, 10000, 0, S | 0x2E, 1999, NULL) == 10000, "W869 Grenze: 0x2E, Lebenszeichen 1999 ms -> 10000");
    CHECK(loctun_open_hold_limit(3000, 10000, 1, S | 0x30, 100, &why) == 3000 && strstr(why, "lauscht"),
          "W869 Grenze: Spiel lauscht (Umgebung lehnt ab) -> 3000");
    CHECK(loctun_open_hold_limit(3000, 10000, 0, S | 0x30, 2500, &why) == 3000 && strstr(why, "Lebenszeichen"),
          "W869 Grenze: Spielschleife steht (2500 ms) -> 3000");
    CHECK(loctun_open_hold_limit(3000, 10000, 0, S | 0x30, -1, NULL) == 3000, "W869 Grenze: nie geschrieben -> 3000");
    CHECK(loctun_open_hold_limit(3000, 10000, 0, 0x30, 100, NULL) == 3000, "W869 Grenze: Zustand ungueltig -> 3000");
    CHECK(loctun_open_hold_limit(3000, 10000, 0, S | 0x0A, 100, &why) == 3000 && strstr(why, "Startablauf"),
          "W869 Grenze: Zustand ausserhalb des Startablaufs -> 3000");
    CHECK(loctun_open_hold_limit(3000, 60000, 0, S | 0x30, 100, NULL) == 10000, "W869 Grenze: hoechstens 10000");
    CHECK(loctun_open_hold_limit(0, 10000, 0, S | 0x30, 100, NULL) == 0, "W869 Grenze: open_hold=0 bleibt altes Verhalten");
    CHECK(loctun_open_hold_limit(3000, 0, 0, S | 0x30, 100, NULL) == 3000, "W869 Grenze: open_hold_start=0 -> aus");
    CHECK(loctun_open_hold_limit(3000, 2000, 0, S | 0x30, 100, NULL) == 3000, "W869 Grenze: start <= hold -> aus");
    CHECK(loctun_start_state(0x30) && loctun_start_state(0x2E) && loctun_start_state(0x34) && !loctun_start_state(0x2F) &&
              !loctun_start_state(0x52) && !loctun_start_state(0),
          "W869 Startablauf-Zustaende");
    /* ueber den Transport (B lehnt per TEST ab = lauscht noch nicht) */
    w869_case(44200, 5000, 1, 1, 10000, "langsamer Start 5 s");
    w869_case(44500, 12000, 1, 2, 10000, "langsamer Start 12 s (Abbruch bei 10 s)");
    w869_case(44800, 5000, 0, 2, 3000, "5 s ohne Lebenszeichen (wie bisher 3 s)");
    w869_case(45100, 5000, 2, 2, 3000, "Spielschleife steht nach 0,5 s (3 s)");
    w869_case(45400, 5000, 3, 2, 3000, "Zustand ausserhalb Startablauf (3 s)");
}

static void w409_tun_tests(void)
{
    w409_case(43000, 3000, 0, 800, 1, "spaet lauschen");
    w409_case(43300, 3000, 1000, 0, 1, "sofort abgelehnt, gehalten");
    w409_case(43600, 0, 1000, 0, 0, "open_hold=0");
    w409_case(43900, 600, 5000, 0, 2, "abgelehnt ueber das Halten hinaus");
}

static void w335_tests(void)
{
    locnet B;
    fpeer f;
    loctun_cfg c;
    struct sockaddr_in a;
    u_long nb = 1;
    int i;
    /* N1: Testweg (loc_transport_peers, Schluessel oeffentlich bekannt) nie zusammen mit einem Treffpunkt.
     * Vorher: B stach zum Test-Mitspieler durch und nahm dessen HELLO an. */
    memset(&f, 0, sizeof f);
    if (!locnet_init(&B, "127.0.0.45", 44000, "none", 10, lg)) {
        CHECK(0, "W335 N1: Instanz");
        return;
    }
    f.s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    a = sa(htonl(INADDR_LOOPBACK), 44950);
    bind(f.s, (struct sockaddr *)&a, sizeof a);
    ioctlsocket(f.s, (long)FIONBIO, &nb);
    sbe2e_link_test(0, &f.e2e);
    loctun_cfg_default(&c);
    c.port = 44900;
    c.proxy_base = 45000;
    c.allow_public = 1; /* wie loc_net.c mit loc_lobby */
    strcpy_s(c.peers, sizeof c.peers, "127.0.0.1:44950");
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44999"); /* kein Treffpunkt erreichbar - genuegt */
    B.tun = loctun_start(&c, &B, NULL, lg);
    CHECK(B.tun != NULL, "W335 N1: Transport startet mit Treffpunkt + loc_transport_peers");
    if (B.tun) {
        fp_pump(&f, 600);
        f.b = sa(htonl(INADDR_LOOPBACK), 44900);
        f.have_b = 1;
        f.vip = ip4("127.0.0.46");
        for (i = 0; i < 20; i++) {
            fp_hello(&f);
            fp_pump(&f, 10);
        }
        CHECK(f.probes_seen == 0 && loctun_links_up(B.tun) == 0,
              "W335 N1: Testweg mit Treffpunkt nicht aktiv (kein Durchstich, HELLO mit Testschluessel verworfen)");
    }
    gt_stop(&B, &f);

    /* N3: UDP ueber recv wie recvfrom - abgeschnittene Datagramme nie zum Spiel, abgelehnte auch bei MSG_PEEK
     * verbraucht. Vorher: WSAEMSGSIZE mit ungeprueftem Anfang im Puffer; ein abgelehntes gepeektes Datagramm
     * blieb vorn in der Warteschlange. */
    if (locnet_init(&B, "127.0.0.47", 46000, "none", 10, lg)) {
        SOCKET g = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP), tx = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        struct sockaddr_in ga = sa(ip4("127.0.0.47"), 46201); /* Spielport 1201 */
        uint8_t big[200], ok1[0x14], bad[0x14], buf[256];
        int r, e, zero = 1;
        bind(g, (struct sockaddr *)&ga, sizeof ga);
        ioctlsocket(g, (long)FIONBIO, &nb);
        memset(big, 0x41, sizeof big);
        big[0] = 1;
        big[1] = 0;
        memset(ok1, 0, sizeof ok1);
        ok1[0] = 1;
        memset(bad, 0, sizeof bad);
        bad[0] = 9; /* Typ 0x09: nicht in der Positivliste */
        sendto(tx, (const char *)big, sizeof big, 0, (struct sockaddr *)&ga, sizeof ga);
        Sleep(20);
        memset(buf, 0, sizeof buf);
        r = locnet_recv(&B, g, (char *)buf, 0x14, 0);
        e = WSAGetLastError();
        for (i = 0; i < 0x14; i++) zero &= buf[i] == 0;
        CHECK(r == SOCKET_ERROR && e == WSAEWOULDBLOCK && zero, "W335 N3: abgeschnittenes UDP-Datagramm (recv) nie zum Spiel");
        sendto(tx, (const char *)bad, sizeof bad, 0, (struct sockaddr *)&ga, sizeof ga);
        sendto(tx, (const char *)ok1, sizeof ok1, 0, (struct sockaddr *)&ga, sizeof ga);
        Sleep(20);
        r = locnet_recv(&B, g, (char *)buf, sizeof buf, MSG_PEEK);
        CHECK(r == 0x14 && buf[0] == 1, "W335 N3: abgelehntes Datagramm bei MSG_PEEK verbraucht, gueltiges folgt");
        r = locnet_recv(&B, g, (char *)buf, sizeof buf, 0);
        CHECK(r == 0x14, "W335 N3: gueltiges Datagramm (recv) unveraendert");
        closesocket(g);
        closesocket(tx);

        /* N2: Zustandstabelle des HLE-TCP-Filters voll -> fail closed (vorher: Zustand eines fremden Sockets
         * verdraengt, Rahmengrenze vergessen). */
        {
            SOCKET ss[100];
            int n = 0, reset_at = -1;
            for (i = 0; i < 100; i++) {
                ss[i] = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                n = i + 1;
                r = locnet_recv(&B, ss[i], (char *)buf, 16, 0);
                if (r == SOCKET_ERROR && WSAGetLastError() == WSAECONNRESET) {
                    reset_at = i;
                    break;
                }
            }
            CHECK(reset_at >= 0 && reset_at <= 64, "W335 N2: volle Filtertabelle trennt den neuen Socket (fail closed)");
            for (i = 0; i < n; i++) locnet_closesocket(&B, ss[i]);
        }
        locnet_shutdown(&B);
    } else {
        CHECK(0, "W335 N3: Instanz");
    }
}

/* ---------- W332 SEC-HARDEN: Treffpunkt-Attrappe (TCP-Zeilen auf Loopback), Funde aus dem Fuzzing ---------- */
static SOCKET fl_accept(SOCKET lis, int ms)
{
    return fp_tcp_pending(lis, ms) ? accept(lis, NULL, NULL) : INVALID_SOCKET;
}

/* Datagramme am Beobachter (UDP-Port des Treffpunkts) zaehlen, die mit "SBN1" beginnen. */
static int fl_udp_count(SOCKET u, int ms)
{
    double t0 = now_ms();
    int n = 0;
    do {
        char b[256];
        int k;
        while ((k = recv(u, b, sizeof b, 0)) > 0) {
            if (k >= 5 && memcmp(b, "SBN1", 4) == 0) n++;
        }
        if (ms > 0) Sleep(5);
    } while (now_ms() - t0 < ms);
    return n;
}

static void fl_send(SOCKET c, const char *s)
{
    send(c, s, (int)strlen(s), 0);
}

/* W332 (nach W334 auf Protokoll v2 umgestellt): Treffpunkt-Attrappe im Klartext. Der Client spricht den
 * Steuerkanal nur noch per TLS mit SPKI-Pin (W334). Gepruefte Sicherheitsgrenze:
 *  a) ohne Pin: gar keine Verbindung zum Treffpunkt (kein ungepruefter Kanal);
 *  b) mit Pin gegen einen Klartext-Dienst: nur ein TLS-ClientHello, nie ein Klartext-hello; ein Klartext-
 *     welcome der Attrappe wird nicht uebernommen (Client trennt, kein UDP-BIND, kein lobby_list).
 * Die alte Klartext-Pruefung "Sitzung erst nach gueltigem welcome" deckt jetzt der welcome-Handler von W334 ab
 * (alle Felder geprueft, bevor client_id/udp_key uebernommen werden). */
static int fl_raw(SOCKET c, char *buf, int cap, int ms)
{
    double t0 = now_ms();
    int o = 0;
    while (o < cap && now_ms() - t0 < ms) {
        int k;
        if (!fp_tcp_pending(c, 50)) {
            if (o > 0) break;
            continue;
        }
        k = recv(c, buf + o, cap - o, 0);
        if (k <= 0) return o > 0 ? o : -2;
        o += k;
    }
    return o;
}

static int fl_has(const char *b, int n, const char *needle)
{
    int i, l = (int)strlen(needle);
    for (i = 0; i + l <= n; i++)
        if (memcmp(b + i, needle, (size_t)l) == 0) return 1;
    return 0;
}

static void tun_lobby_guard_tests(void)
{
    locnet B;
    loctun_cfg c;
    struct sockaddr_in a;
    u_long nb = 1;
    char buf[4096];
    SOCKET lis, uobs, con;
    int k, pass, n0 = s_n, ok0 = s_ok;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL); /* nur die Konfiguration dieses Tests zaehlt */
    lis = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    a = sa(htonl(INADDR_LOOPBACK), 46970);
    bind(lis, (struct sockaddr *)&a, sizeof a);
    listen(lis, 4);
    uobs = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    a = sa(htonl(INADDR_LOOPBACK), 46971);
    bind(uobs, (struct sockaddr *)&a, sizeof a);
    ioctlsocket(uobs, (long)FIONBIO, &nb);
    for (pass = 0; pass < 2; pass++) {
        if (!locnet_init(&B, pass ? "127.0.0.49" : "127.0.0.48", (uint16_t)(46000 + 100 * pass), "none", 10, lg)) {
            CHECK(0, "W332: Instanz B startet");
            break;
        }
        loctun_cfg_default(&c);
        c.port = (uint16_t)(46900 + 10 * pass);
        c.proxy_base = (uint16_t)(46500 + 100 * pass);
        strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:46970");
        if (pass) /* irgendein Pin: die Attrappe kann ihn nie erfuellen */
            strcpy_s(c.spki, sizeof c.spki, "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff");
        B.tun = loctun_start(&c, &B, NULL, lg);
        if (!B.tun) {
            CHECK(0, "W332: Transport B mit Treffpunkt-Attrappe startet");
            locnet_shutdown(&B);
            break;
        }
        fl_udp_count(uobs, 0);
        con = fl_accept(lis, pass ? 4000 : 2500);
        if (!pass) {
            CHECK(con == INVALID_SOCKET, "W332: ohne Server-Pin keine Verbindung zum Treffpunkt");
            if (con != INVALID_SOCKET) closesocket(con);
        } else {
            CHECK(con != INVALID_SOCKET, "W332: mit Pin baut der Client die Verbindung auf");
            if (con != INVALID_SOCKET) {
                k = fl_raw(con, buf, sizeof buf, 3000);
                CHECK(k > 5 && (unsigned char)buf[0] == 0x16 && (unsigned char)buf[1] == 0x03,
                      "W332: erstes Paket ist ein TLS-ClientHello");
                CHECK(k > 0 && !fl_has(buf, k, "\"t\":\"hello\"") && !fl_has(buf, k, "\"pilot\""),
                      "W332: kein Klartext-hello an einen Dienst ohne TLS");
                fl_send(con, "{\"t\":\"welcome\",\"v\":2,\"client_id\":42,\"udp_key\":"
                             "\"00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff\","
                             "\"udp_port\":46971,\"pilot\":\"Guest-X\"}\n");
                k = fl_raw(con, buf, sizeof buf, 3000);
                CHECK(k == -2 || (k >= 0 && !fl_has(buf, k, "lobby_list")),
                      "W332: Klartext-welcome nicht uebernommen (kein lobby_list, Client trennt)");
                CHECK(fl_udp_count(uobs, 1000) == 0, "W332: Klartext-welcome -> kein UDP-BIND");
                closesocket(con);
            }
        }
        locnet_shutdown(&B);
    }
    closesocket(lis);
    closesocket(uobs);
    printf("W332: Treffpunkt-Attrappe (TLS-Pflicht): %d/%d OK\n", s_ok - ok0, s_n - n0);
}

/* ---------- W373 LOC-PUBLIC-LOBBY: oeffentliche Lobbys ohne Netz (Steuerzeilen eingespeist, LOC_BOOT §48) ---------- */
static uint32_t pub_rand(uint32_t *s)
{
    *s = *s * 1103515245u + 12345u;
    return *s >> 8;
}

/* Liste offener Lobbys an die Instanz: eine Zeile, Eintraege als JSON-Text. fields = Spielfelder (NULL = gueltig). */
#define PUB_F(ma, mb, ms, ca, cb) "\"fa\":0,\"fb\":1,\"ma\":" ma ",\"mb\":" mb ",\"tm\":0,\"ms\":" ms ",\"cf\":0,\"op\":0,\"ca\":" ca ",\"cb\":" cb
static void pub_entry(char *b, size_t cap, int id, const char *pilot, uint32_t vip_host, const char *fields, const char *extra)
{
    size_t l = strlen(b);
    _snprintf_s(b + l, cap - l, _TRUNCATE,
                "%s{\"id\":%d,\"name\":\"%s\",\"game\":\"loc\",\"mode\":\"syslink\",\"map\":\"m02\",\"players\":1,"
                "\"max_players\":10,\"host_pilot\":\"%s\",\"rules\":{\"vip\":%u,%s%s},\"state\":\"open\"}",
                b[l - 1] == '[' ? "" : ",", id, pilot, pilot, vip_host, fields ? fields : PUB_F("5", "5", "2", "1", "0"),
                extra ? extra : "");
}

static int pub_recv_all(locnet *n, SOCKET s, uint8_t nonce[8], uint32_t *vips, int maxv, int *bad)
{
    char buf[256];
    struct sockaddr_in from;
    int k, got = 0;
    *bad = 0;
    while ((k = poll_recvfrom(n, s, buf, sizeof buf, &from)) > 0) {
        if (k != 100 || buf[0] != 2 || memcmp(buf + 4, nonce, 8) != 0 || !lguard_udp_ok(1201, (uint8_t *)buf, k) ||
            locnet_xnaddr_ip((uint8_t *)buf + 0x24) != from.sin_addr.s_addr || ntohs(from.sin_port) != 1201 ||
            memchr(buf + 0x50, 0, 16) == NULL)
            (*bad)++;
        if (got < maxv) vips[got] = from.sin_addr.s_addr;
        got++;
        if (got > 60) break;
    }
    return got;
}

static void pub_search(locnet *n, SOCKET g1201, uint8_t nonce[8], uint32_t *seed)
{
    struct sockaddr_in bc = sa(INADDR_BROADCAST, 1201);
    char buf[0x14];
    int i;
    memset(buf, 0, sizeof buf);
    buf[0] = 1;
    for (i = 0; i < 8; i++) nonce[i] = (uint8_t)pub_rand(seed);
    memcpy(buf + 4, nonce, 8);
    memcpy(buf + 0xC, "Ver 1.0", 8);
    locnet_sendto(n, g1201, buf, 0x14, 0, (struct sockaddr *)&bc, sizeof bc);
}

static void pub_tests(void)
{
    locnet G, H;
    loctun_cfg c;
    char out[8192], line[12000], buf[0x2C4 + 16];
    SOCKET g1201, g1202;
    struct sockaddr_in from;
    uint8_t nonce[8];
    uint32_t seed = 373, vips[64];
    uint32_t vA = ip4("127.88.1.2"), vB = ip4("127.88.3.4"), vG = ip4("127.88.5.6");
    int k, i, bad, n0 = s_n, ok0 = s_ok;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL); /* kein Pin -> der Transport verbindet nie (nur Einspeisung) */
    /* Raumcode geht immer privat, auch mit vis=public */
    if (locnet_init(&H, "127.0.0.58", 47300, "none", 10, lg)) {
        loctun_cfg_default(&c);
        c.port = 47390;
        c.proxy_base = 47700;
        c.allow_public = 1;
        strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44998");
        strcpy_s(c.vis, sizeof c.vis, "public");
        strcpy_s(c.code, sizeof c.code, "7K3M-Q9TX");
        H.tun = loctun_start(&c, &H, NULL, lg);
        CHECK(H.tun && loctun_test_line(H.tun, 9, NULL, out, sizeof out) == 0, "W373: mit Raumcode kein oeffentlicher Modus");
        locnet_shutdown(&H);
    }
    if (!locnet_init(&G, "127.0.0.57", 47100, "none", 10, lg)) {
        CHECK(0, "W373: Instanz startet");
        return;
    }
    loctun_cfg_default(&c);
    c.port = 47190;
    c.proxy_base = 47500;
    c.allow_public = 1;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44998");
    strcpy_s(c.vis, sizeof c.vis, "public");
    strcpy_s(c.pilot, sizeof c.pilot, "Seeker");
    G.tun = loctun_start(&c, &G, NULL, lg);
    CHECK(G.tun && loctun_test_line(G.tun, 7, NULL, out, sizeof out) == 1, "W373: oeffentlicher Modus (vis=public, kein Code)");
    if (!G.tun) {
        locnet_shutdown(&G);
        return;
    }
    CHECK(!strstr(out, "lobby_create") && !strstr(out, "lobby_list"), "W373: ohne Match und ohne Suche keine Lobby, keine Liste");
    g1201 = game_udp(&G, 1201, IPPROTO_UDP);
    g1202 = game_udp(&G, 1202, IPPROTO_UDP);
    /* Liste: zwei gueltige Hosts, ein Name mit Steuerzeichen/zu lang (bereinigt), dazu ungueltige/volle Eintraege */
    strcpy_s(line, sizeof line, "{\"t\":\"lobby_list\",\"lobbies\":[");
    pub_entry(line, sizeof line, 11, "Alpha", ntohl(vA), NULL, NULL);
    pub_entry(line, sizeof line, 12, "Guest-Bravo", ntohl(vB), NULL, ",\"rt_main\":40");
    pub_entry(line, sizeof line, 13, "Zz\\nLongEvilNameXYZ", ntohl(vG), NULL, NULL);       /* Steuerzeichen, zu lang */
    pub_entry(line, sizeof line, 14, "NotLoop", ntohl(ip4("10.1.2.3")), NULL, NULL);       /* vip nicht 127/8 */
    pub_entry(line, sizeof line, 15, "SameVip", ntohl(vA), NULL, NULL);                    /* vip wie Alpha */
    pub_entry(line, sizeof line, 16, "Self", ntohl(G.self_ip), NULL, NULL);                /* eigene Adresse */
    pub_entry(line, sizeof line, 17, "Full", ntohl(ip4("127.88.7.8")), PUB_F("5", "5", "2", "5", "5"), NULL); /* voll */
    pub_entry(line, sizeof line, 18, "Mis18", ntohl(ip4("127.88.9.1")), PUB_F("5", "5", "24", "1", "0"), NULL); /* 0x18 */
    pub_entry(line, sizeof line, 19, "Seats", ntohl(ip4("127.88.9.2")), PUB_F("6", "5", "2", "1", "0"), NULL);  /* 6+5 */
    pub_entry(line, sizeof line, 20, "Frac", ntohl(ip4("127.88.9.3")), PUB_F("5", "5", "2.5", "1", "0"), NULL); /* 2,5 */
    pub_entry(line, sizeof line, 22, "Neg", ntohl(ip4("127.88.9.4")), PUB_F("5", "-1", "2", "1", "0"), NULL);   /* < 0 */
    strcat_s(line, sizeof line, ",{\"id\":21,\"host_pilot\":\"Started\",\"state\":\"started\",\"rules\":{}}]}");
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    CHECK(loctun_pub_games(G.tun) == 3, "W373: Liste -> 3 offene Spiele (ungueltige, volle, gestartete, Adresskonflikte nicht)");
    { /* W460 LOC-LOBBY-WIDGET: Liste fuer das Widget (gleiche Geister, aelteste zuerst, Obergrenze, nur Zahlen/Namen) */
        loctun_pub_entry pe[5];
        int tot = -1, n, okc = 1;
        n = loctun_pub_list(G.tun, pe, 5, &tot);
        CHECK(n == 3 && tot == 3 && pe[0].lid == 11 && pe[1].lid == 12 && pe[2].lid == 13,
              "W460: Widget-Liste 3 offene Lobbys, aelteste (kleinste Id) zuerst");
        CHECK(n == 3 && strcmp(pe[0].pilot, "Alpha") == 0 && strcmp(pe[1].pilot, "Guest-Bravo") == 0 && pe[0].cur == 1 &&
                  pe[0].max == 10 && pe[0].mode == LAS_SIM && pe[0].est < 0,
              "W460: Eintrag Pilot, Spieler 1/10, Modus Sim, Ping unbekannt");
        for (i = 0; n == 3 && pe[2].pilot[i]; i++) okc &= (unsigned char)pe[2].pilot[i] >= 0x20;
        CHECK(n == 3 && okc, "W460: Pilotname ohne Steuerzeichen");
        n = loctun_pub_list(G.tun, pe, 2, &tot);
        CHECK(n == 2 && tot == 3 && pe[0].lid == 11 && pe[1].lid == 12, "W460: Obergrenze cap, total = alle offenen");
    }
    CHECK(locnet_addr_known(&G, vA) && locnet_addr_known(&G, vB) && !locnet_addr_known(&G, ip4("127.88.7.8")),
          "W373: XNetXnAddrToInAddr kennt nur gelistete Geister");
    /* Suche des Spiels -> Host-Info je Spiel (Nonce-Echo, XNADDR = Absender, Gastfilter), Liste wird frisch geholt */
    pub_search(&G, g1201, nonce, &seed);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    CHECK(strstr(out, "\"t\":\"lobby_list\"") && strstr(out, "\"open\":true"), "W373: Suche holt die Liste (open:true)");
    loctun_pub_watch(G.tun, 1); /* W460: Widget sichtbar, Liste eben geholt -> keine weitere Abfrage vor Ablauf von 12 s */
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    CHECK(!strstr(out, "lobby_list"), "W460: Widget sichtbar - keine zweite Abfrage binnen 12 s (Rate-Limit)");
    loctun_pub_watch(G.tun, 0);
    { /* W541 MENU-WIDGET: menu_info ueber den Transport (Anfrage nur bei sichtbarem Widget, 5-s-Takt, Kampagne, Fehler) */
        static const char ok_line[] =
            "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{\"sl\":{\"n\":2,\"open\":2,\"w\":3,\"e\":[[\"Guest-Alpha\",1,2,4,0,1],"
            "[\"Bravo\",2,1,6,0,3]]},\"qm\":{\"n\":1,\"open\":0,\"w\":0,\"e\":[[\"Charlie\",1,2,2,2,0]]},"
            "\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}},\"camp\":{\"id\":\"demo-s1\",\"name\":\"Demo Season\","
            "\"round\":1,\"turn\":4,\"turns\":8,\"end\":3661,\"inf\":[34,41,25],\"join\":[1,1,3],"
            "\"sec\":[[1,2,1,24,58,18,31],[2,1,2,41,36,23,27],[3,0,0,0,0,0,0]]},\"ref\":\"mi1\"}";
        lmi_info mi;
        unsigned age = 0;
        memset(&mi, 0, sizeof mi);
        CHECK(loctun_menu_get(G.tun, &mi, &age) == LMI_WAIT, "W541: verbunden, noch keine Uebersicht -> WAIT");
        loctun_test_line(G.tun, 0, NULL, out, sizeof out);
        CHECK(!strstr(out, "menu_info"), "W541: Widget nicht sichtbar -> keine Anfrage");
        loctun_menu_watch(G.tun, 2); /* W557: 2 = Kampagnenkarte sichtbar */
        loctun_test_line(G.tun, 0, NULL, out, sizeof out);
        CHECK(strstr(out, "\"t\":\"menu_info\"") && strstr(out, "\"camp\":true") && strstr(out, "\"ref\":\"mi1\""),
              "W541: Widget sichtbar -> menu_info mit Kampagne (ref mi1)");
        loctun_test_line(G.tun, 0, ok_line, out, sizeof out);
        CHECK(!strstr(out, "menu_info"), "W541: binnen 5 s keine zweite Anfrage");
        CHECK(loctun_menu_get(G.tun, &mi, &age) == LMI_OK && mi.b[0].n == 2 && mi.b[0].ne == 2 && mi.b[0].wait == 3 &&
                  strcmp(mi.b[0].e[0].host, "Guest-Alpha") == 0 && mi.b[0].e[1].mode == LMI_MODE_ARCADE && mi.b[0].e[1].pc == 3 &&
                  mi.b[1].e[0].state == LMI_ST_STARTED && mi.b[2].n == 0,
              "W541: Antwort -> drei Bloecke (Host, Modus, Spieler, Zustand, Ping-Klasse)");
        CHECK(mi.camp_state == 1 && strcmp(mi.camp.id, "demo-s1") == 0 && mi.camp.turn == 4 && mi.camp.end == 3661 &&
                  mi.camp.inf[1] == 41 && mi.camp.join[2] == 3 && mi.camp.nsec == 3 && mi.camp.sec[1].kind == LMI_K_CONTESTED &&
                  mi.camp.sec[0].lead == 2 && mi.camp.sec[0].battles == 31 && age < 5000u,
              "W541: Kampagne (Zug, Countdown, Einfluss, Eintritt, Sektoren)");
        loctun_test_line(G.tun, 0, "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{\"sl\":{\"n\":1}}}", out, sizeof out);
        CHECK(loctun_menu_get(G.tun, &mi, &age) == LMI_OK && mi.b[0].n == 2, "W541: kaputte Antwort verworfen, letzte gute bleibt");
        loctun_test_line(G.tun, 0, "{\"t\":\"error\",\"code\":\"rate_limited\",\"ref\":\"mi1\"}", out, sizeof out);
        CHECK(loctun_menu_get(G.tun, &mi, &age) == LMI_OK, "W541: rate_limited -> spaeter erneut, Daten bleiben");
        loctun_test_line(G.tun, 0, "{\"t\":\"error\",\"code\":\"bad_request\",\"msg\":\"unknown type\",\"ref\":\"mi2\"}", out,
                         sizeof out);
        CHECK(loctun_menu_get(G.tun, &mi, &age) == LMI_OLD, "W541: alter Dienst (unknown type) -> LMI_OLD (Widget zeigt Lobbyliste)");
        loctun_menu_watch(G.tun, 0);
    }
    k = pub_recv_all(&G, g1201, nonce, vips, 64, &bad);
    CHECK(k == 3 && bad == 0, "W373: Suche -> 3 Host-Infos (Typ 2, 100 B, Nonce-Echo, XNADDR = Absender, Gastfilter ok)");
    {
        int fA = 0, fB = 0, fG = 0;
        for (i = 0; i < k && i < 64; i++) {
            fA |= vips[i] == vA;
            fB |= vips[i] == vB;
            fG |= vips[i] == vG;
        }
        CHECK(fA && fB && fG, "W373: Host-Infos von Alpha, Bravo und dem bereinigten Namen");
    }
    /* Feldinhalt einer Host-Info (erneute Suche, nur Alpha pruefen) */
    pub_search(&G, g1201, nonce, &seed);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    {
        int seen = 0, ok = 1, okb = 0;
        while ((k = poll_recvfrom(&G, g1201, buf, sizeof buf, &from)) > 0) {
            if (from.sin_addr.s_addr == vB) okb = strcmp(buf + 0x50, "~Bravo") == 0; /* Gast: "~Name" */
            if (from.sin_addr.s_addr == vA) {
                seen = 1;
                ok &= buf[0x48] == 0 && buf[0x49] == 1 && buf[0x4A] == 5 && buf[0x4B] == 5 && buf[0x4D] == 2 &&
                     buf[0x60] == 1 && buf[0x61] == 0 && strcmp(buf + 0x50, "Alpha") == 0 && (buf[0x0C] & 0xF0) == 0;
            }
            if (from.sin_addr.s_addr == vG) {
                ok &= strlen(buf + 0x50) <= 15;
                for (i = 0x50; i < 0x60 && buf[i]; i++) ok &= buf[i] >= 0x20 && buf[i] <= 0x7E;
            }
        }
        CHECK(seen && ok && okb, "W373: Host-Info-Felder aus rules (Lager, Sitze, Mission, Zaehler, Name druckbar <= 15, Gast ~Name)");
    }
    /* Beitritt: Typ 3 an den Geist -> lobby_join mit lobby_id; Treffpunkt meldet voll -> Typ 7 (6 B) vom Geist */
    {
        struct sockaddr_in to = sa(vA, 1202);
        memset(buf, 0, sizeof buf);
        buf[0] = 3;
        k = locnet_sendto(&G, g1202, buf, 0x2C4, 0, (struct sockaddr *)&to, sizeof to);
        loctun_test_line(G.tun, 0, NULL, out, sizeof out);
        CHECK(k == 0x2C4 && strstr(out, "{\"t\":\"lobby_join\",\"lobby_id\":11}"), "W373: Beitritt am Geist -> lobby_join lobby_id 11");
        CHECK(poll_recvfrom(&G, g1202, buf, sizeof buf, &from) < 0, "W373: waehrend des Beitritts keine Antwort an das Spiel (Client wartet)");
        loctun_test_line(G.tun, 0, "{\"t\":\"error\",\"code\":\"lobby_full\",\"msg\":\"lobby full\"}", out, sizeof out);
        k = poll_recvfrom(&G, g1202, buf, sizeof buf, &from);
        CHECK(k == 6 && buf[0] == 7 && buf[4] == 0 && from.sin_addr.s_addr == vA, "W373: voll -> Ablehnung Typ 7 (6 B) vom Host-Geist");
        CHECK(loctun_pub_games(G.tun) == 2, "W373: abgelehnte Lobby verschwindet aus der Liste");
    }
    /* Neue Liste ohne Bravo (gestartet) -> verschwindet */
    strcpy_s(line, sizeof line, "{\"t\":\"lobby_list\",\"lobbies\":[");
    pub_entry(line, sizeof line, 13, "Zz", ntohl(vG), NULL, NULL);
    strcat_s(line, sizeof line, "]}");
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    CHECK(loctun_pub_games(G.tun) == 1 && !locnet_addr_known(&G, vB), "W373: gestartete/volle Lobby verschwindet (nicht mehr gelistet)");
    /* Host-Seite: Match angeboten (Spielzustand 0x22) -> oeffentliche Lobby mit rules, Aenderung -> lobby_update,
     * Lockstep -> lobby_start */
    InterlockedExchange(&G.pub_w[0], (LONG)(0u | (1u << 8) | (5u << 16) | (5u << 24)));
    InterlockedExchange(&G.pub_w[1], (LONG)(0u | (2u << 8)));
    InterlockedExchange(&G.pub_w[2], (LONG)(0x22u | (1u << 8) | 0x1000000u));
    for (i = 0; i < 30 && !strstr(out, "lobby_create"); i++) {
        loctun_test_line(G.tun, 0, NULL, out, sizeof out);
        if (!strstr(out, "lobby_create")) Sleep(100);
    }
    {
        char want[64];
        _snprintf_s(want, sizeof want, _TRUNCATE, "\"vip\":%u,", ntohl(G.self_ip));
        CHECK(strstr(out, "\"t\":\"lobby_create\"") && strstr(out, "\"visibility\":\"public\"") && strstr(out, want) &&
              strstr(out, "\"ms\":2") && strstr(out, "\"ma\":5") && strstr(out, "\"ca\":1") && strstr(out, "\"max_players\":10"),
              "W373: Match angeboten -> oeffentliche Lobby (rules: vip, Sitze, Mission, Zaehler)");
        CHECK(!strstr(out, "127.") && !strstr(out, "\"code\""), "W373: Lobby-Anlage ohne Adresse im Klartext, ohne Raumcode");
    }
    loctun_test_line(G.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"members\":[{\"client_id\":7,\"pilot\":\"Seeker\","
                               "\"controller\":\"pad\",\"host\":true}],\"visibility\":\"public\"}}", out, sizeof out);
    InterlockedExchange(&G.pub_w[2], (LONG)(0x22u | (2u << 8) | 0x1000000u));
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    Sleep(1700);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    CHECK(strstr(out, "\"t\":\"lobby_update\"") && strstr(out, "\"ca\":2"), "W373: Spielerzahl geaendert -> lobby_update");
    InterlockedExchange(&G.st.last34_ms, (LONG)GetTickCount());
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    CHECK(strstr(out, "\"t\":\"lobby_start\"") != NULL, "W373: Missionsbeginn (0x34) -> lobby_start (nicht mehr gelistet)");
    InterlockedExchange(&G.st.last34_ms, 0);
    InterlockedExchange(&G.pub_w[2], 0);
    /* W548 (#139): gestartete Lobby, Spiel bietet nichts an (Mission steht/MatchMaking). Mit Mitspieler bleiben; allein
     * nach 5 s verlassen (sonst nie wieder eine Lobbyliste bis zum Neustart) */
    loctun_test_line(G.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"members\":[{\"client_id\":7,\"host\":true},"
                               "{\"client_id\":8}],\"visibility\":\"public\"}}", out, sizeof out);
    Sleep(5300);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    CHECK(!strstr(out, "lobby_leave"), "W548: gestartete Lobby mit Mitspieler, kein Match im Spiel -> Host bleibt");
    loctun_test_line(G.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"members\":[{\"client_id\":7,\"host\":true}],"
                               "\"visibility\":\"public\"}}", out, sizeof out);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    CHECK(!strstr(out, "lobby_leave"), "W548: Mitspieler weg - nicht sofort verlassen (5 s Ruhe)");
    InterlockedExchange(&G.st.last34_ms, (LONG)GetTickCount()); /* Lockstep laeuft noch (allein) -> Zaehler neu */
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    InterlockedExchange(&G.st.last34_ms, 0);
    Sleep(2500);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    CHECK(!strstr(out, "lobby_leave"), "W548: Lockstep zwischendurch setzt die 5 s zurueck");
    for (i = 0; i < 60 && !strstr(out, "lobby_leave"); i++) {
        Sleep(100);
        loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    }
    CHECK(strstr(out, "{\"t\":\"lobby_leave\"}") != NULL && i >= 20,
          "W548: allein ohne Match 5 s -> lobby_leave (Lobbyliste wieder da, #139)");
    /* Fuzz: veraenderte Listen-, Zustands- und Fehlerzeilen - danach nur gueltige Host-Infos, hoechstens 24 Spiele */
    loctun_test_line(G.tun, 0, "{\"t\":\"lobby_closed\",\"lobby_id\":99}", out, sizeof out);
    {
        static const char *const tmpl[] = {
            "{\"t\":\"lobby_list\",\"lobbies\":[{\"id\":31,\"host_pilot\":\"Fz\",\"state\":\"open\",\"rules\":{\"vip\":2136474114,"
            "\"fa\":0,\"fb\":1,\"ma\":5,\"mb\":5,\"tm\":0,\"ms\":2,\"cf\":0,\"op\":0,\"ca\":1,\"cb\":0,\"rt_main\":30}}],\"more\":true}",
            "{\"t\":\"lobby_state\",\"lobby\":{\"id\":5,\"members\":[{\"client_id\":3,\"host\":true},{\"client_id\":7}]}}",
            "{\"t\":\"error\",\"code\":\"lobby_started\"}",
            "{\"t\":\"lobby_list\",\"lobbies\":[]}",
        };
        int it, mx = 0;
        for (it = 0; it < 3000; it++) {
            const char *tp = tmpl[pub_rand(&seed) % 4];
            int l = (int)strlen(tp), m, nm = 1 + (int)(pub_rand(&seed) % 4);
            strcpy_s(line, sizeof line, tp);
            for (m = 0; m < nm; m++) {
                int pos = (int)(pub_rand(&seed) % (unsigned)l);
                switch (pub_rand(&seed) % 4) {
                case 0: line[pos] = (char)(pub_rand(&seed) & 0xFF); if (!line[pos]) line[pos] = '9'; break;
                case 1: line[pos] = "0123456789-.e\"{}[],:"[pub_rand(&seed) % 21]; break;
                case 2: line[pos] = 0; l = pos > 0 ? pos : 1; break;
                default: line[pos] = '9'; break;
                }
            }
            loctun_test_line(G.tun, 0, line, out, sizeof out);
            k = loctun_pub_games(G.tun);
            if (k > mx) mx = k;
        }
        /* viele gueltige Eintraege: Obergrenze */
        strcpy_s(line, sizeof line, "{\"t\":\"lobby_list\",\"lobbies\":[");
        for (i = 0; i < 40; i++) {
            char nmx[16];
            _snprintf_s(nmx, sizeof nmx, _TRUNCATE, "H%d", i);
            pub_entry(line, sizeof line, 100 + i, nmx, ntohl(ip4("127.90.0.10")) + (uint32_t)(i << 8), NULL, NULL);
        }
        strcat_s(line, sizeof line, "]}");
        loctun_test_line(G.tun, 0, line, out, sizeof out);
        k = loctun_pub_games(G.tun);
        if (k > mx) mx = k;
        pub_search(&G, g1201, nonce, &seed);
        loctun_test_line(G.tun, 0, NULL, out, sizeof out);
        k = pub_recv_all(&G, g1201, nonce, vips, 64, &bad);
        CHECK(mx <= 24 && k == loctun_pub_games(G.tun) && k == 24 && bad == 0,
              "W373: Fuzz (3000 Zeilen) ohne Absturz, hoechstens 24 Spiele, alle Host-Infos gueltig");
    }
    closesocket(g1201);
    closesocket(g1202);
    locnet_shutdown(&G);
    printf("W373: oeffentliche Lobbys (eingespeist): %d/%d OK\n", s_ok - ok0, s_n - n0);
}

/* --lobby host:port [--nodirect] [--sim SPEC]: zwei Instanzen ueber einen laufenden steelnet-Treffpunkt. */
/* ---------- W395 LOC-ROUTE: Wegwahl mit mehreren Relays und Wegen eigener Verzoegerung (loc_route_sim) ----------
 * --route host:port --spki X [--rsim SPEC] [--rsim-a SPEC] [--rsim-b SPEC] [--secs N] [--expect-first NAME]
 *         [--expect-final NAME] [--max-switch N]
 * Zwei Clients ueber den (lokalen) Treffpunkt; A schickt N Sekunden lang Lockstep-Rahmen (26 B, alle 33 ms) an B.
 * Ausgabe: Zeitleiste des Weges von A und B, erste Wahl, Endweg, Wechsel/Ausfaelle, groesster Rahmenabstand. */
#define RT_MAXF 4000
typedef struct rt_rx {
    SOCKET r;
    int n, got, to_ms;
    double *arr;
    int *seq;
} rt_rx;

static DWORD WINAPI rt_rx_thread(LPVOID p)
{
    rt_rx *x = (rt_rx *)p;
    x->got = recv_frames(x->r, x->n, x->arr, x->seq, x->to_ms, NULL);
    return 0;
}

static void rt_hud(loctun *t, char *route, int cap, int *nsw, int *nfail, int *decided, int *rt_on, char *alts, int acap)
{
    loctun_peer_hud h;
    int i, o = 0;
    memset(&h, 0, sizeof h);
    route[0] = 0;
    if (alts) alts[0] = 0;
    if (!t || !loctun_peer_hud_get(t, 0, &h)) return;
    strncpy_s(route, (size_t)cap, h.route, _TRUNCATE);
    *nsw = h.nswitch;
    *nfail = h.nfail;
    *decided = h.decided;
    *rt_on = h.rt_on;
    for (i = 0; alts && i < h.nalt && o < acap - 40; i++) {
        o += _snprintf_s(alts + o, (size_t)(acap - o), _TRUNCATE, "%s%s=%.0f%s%s", i ? " " : "", h.alt[i].name,
                         h.alt[i].rtt, h.alt[i].state == 0 ? "(aus)" : h.alt[i].state == 1 ? "(?)" : "",
                         h.alt[i].active ? "*" : "");
    }
}

static int tun_route_test(const char *lobby, int secs, const char *exp_first, const char *exp_final, int max_switch)
{
    tun_pair P;
    SOCKET acon, bacc, blis;
    static rt_rx x;
    static double arr[RT_MAXF];
    static int seq[RT_MAXF];
    char first[24] = "", ra[24] = "", rb[24] = "", la[24] = "", lb2[24] = "", alts[200];
    int nswa = 0, nfa = 0, deca = 0, ona = 0, nswb = 0, nfb = 0, decb = 0, onb = 0, i, n, over = 0, inorder = 1;
    double t0, maxgap = 0, gap_at = 0, decided_at = -1;
    HANDLE th;
    char b[26];
    CHECK(tun_pair_start(&P, 41000, NULL, lobby, 0, 0), "W395: beide in der Lobby, Verbindung steht");
    if (!P.ok) {
        tun_pair_stop(&P);
        printf("loc_net_selftest --route: %d/%d OK\n", s_ok, s_n);
        return 1;
    }
    CHECK(tun_tcp(&P, &acon, &bacc, &blis), "W395: TCP 1000 verbunden");
    n = secs * 30;
    if (n > RT_MAXF) n = RT_MAXF;
    memset(&x, 0, sizeof x);
    x.r = bacc;
    x.n = n;
    x.arr = arr;
    x.seq = seq;
    x.to_ms = secs * 1000 + 15000;
    th = CreateThread(NULL, 0, rt_rx_thread, &x, 0, NULL);
    t0 = now_ms();
    for (i = 0; i < n; i++) {
        frame(b, i);
        send(acon, b, 26, 0);
        if (i % 3 == 0) { /* Zeitleiste alle 100 ms */
            rt_hud(P.A.tun, ra, sizeof ra, &nswa, &nfa, &deca, &ona, alts, sizeof alts);
            rt_hud(P.B.tun, rb, sizeof rb, &nswb, &nfb, &decb, &onb, NULL, 0);
            if (deca && decided_at < 0) {
                decided_at = (now_ms() - t0) / 1000.0;
                strcpy_s(first, sizeof first, ra);
            }
            if (strcmp(ra, la) != 0 || strcmp(rb, lb2) != 0) {
                printf("W395 t=%5.1f s: A %s, B %s (Wahl %s, A misst: %s)\n", (now_ms() - t0) / 1000.0, ra[0] ? ra : "-",
                       rb[0] ? rb : "-", ona ? (deca ? "fertig" : "misst") : "Treffpunkt", alts);
                strcpy_s(la, sizeof la, ra);
                strcpy_s(lb2, sizeof lb2, rb);
            }
            if (i % 300 == 0) printf("W395 t=%5.1f s: A misst %s\n", (now_ms() - t0) / 1000.0, alts);
        }
        while (now_ms() - t0 < (double)(i + 1) * 33.0) Sleep(0);
    }
    WaitForSingleObject(th, 20000);
    CloseHandle(th);
    for (i = 0; i < x.got; i++) {
        double g = i > 0 ? x.arr[i] - x.arr[i - 1] : 0;
        if (x.seq[i] != i) inorder = 0;
        if (g > maxgap) {
            maxgap = g;
            gap_at = (x.arr[i] - t0) / 1000.0;
        }
        if (g > 2.0 * 33 + 30.0) over++;
    }
    rt_hud(P.A.tun, ra, sizeof ra, &nswa, &nfa, &deca, &ona, alts, sizeof alts);
    rt_hud(P.B.tun, rb, sizeof rb, &nswb, &nfb, &decb, &onb, NULL, 0);
    printf("W395ROUTE: erst=%s (t=%.1f s) final=%s/%s wechsel=%d/%d ausfall=%d/%d rahmen=%d/%d geordnet=%d "
           "maxgap=%.0f ms (t=%.1f s) haenger=%d wege: %s\n",
           first[0] ? first : "-", decided_at, ra[0] ? ra : "-", rb[0] ? rb : "-", nswa, nswb, nfa, nfb, x.got, n,
           inorder, maxgap, gap_at, over, alts);
    CHECK(ona && onb, "W395: beide waehlen den Weg selbst (HELLO-Flag)");
    CHECK(x.got == n && inorder, "W395: alle Rahmen geordnet und vollstaendig (kein Desync im Strom)");
    if (exp_first) CHECK(strcmp(first, exp_first) == 0, "W395: erste Wahl wie erwartet");
    if (exp_final) CHECK(strcmp(ra, exp_final) == 0 && strcmp(rb, exp_final) == 0, "W395: Endweg wie erwartet (A und B)");
    if (max_switch >= 0) CHECK(nswa <= max_switch && nswb <= max_switch, "W395: hoechstens erwartete Zahl an Wechseln");
    printf("W856ROUTE: Relays erst per Nachmessung erreicht: %ld\n", s_lg_rlretry);
    loctun_log_stats(P.A.tun, secs);
    closesocket(acon); closesocket(bacc); closesocket(blis);
    tun_pair_stop(&P);
    printf("loc_net_selftest --route: %d/%d OK\n", s_ok, s_n);
    return s_ok == s_n ? 0 : 1;
}

/* ---------- W521 NETPATHS (#119): Durchstich-Labor mit NAT-Nachbildung, je Szenario vorher (punch_legacy) und nachher.
 * NAT-Typen (je Seite): offen/cone = kein Filter; prc = port-restricted Filter (nur Absender, an die wir gesendet haben);
 * sym = prc-Filter + der Partner sieht unsere Zuordnung falsch (cand_skew beim Partner, wie symmetrisches NAT mit eigener
 * Zuordnung je Ziel). "+v6" = beide haben IPv6 (::1, TEST v6_loop) hinter derselben Filterregel (Firewall, kein NAT);
 * "+Ns" = B beginnt N s spaeter (spaetes peer_info bzw. Hintergrund-Wiederholung). ---------- */
typedef struct punch_case {
    const char *name;
    int fa, fb, ska, skb, v6, delay_b, secs;
    int rebind_a; /* W856: A-Zuordnung wechselt N ms nach dem Binden; "vorher" = Bindung wie vor W856 (Durchstich neu) */
} punch_case;

static int tun_punch_lab(const char *lobby, int reps, const char *only)
{
    static const punch_case cs[] = {
        {"offen-offen", 0, 0, 0, 0, 0, 0, 20},
        {"prc-prc", 1, 1, 0, 0, 0, 0, 20},
        {"prc-prc+4s", 1, 1, 0, 0, 0, 4000, 20},
        {"sym-cone", 1, 0, 0, 1000, 0, 0, 20},
        {"sym-prc", 1, 1, 0, 1000, 0, 0, 20},
        {"sym-sym", 1, 1, 1000, 1000, 0, 0, 20},
        {"sym-prc+v6", 1, 1, 0, 1000, 1, 0, 20},
        {"sym-sym+v6", 1, 1, 1000, 1000, 1, 0, 20},
        {"prc-prc+25s", 1, 1, 0, 0, 0, 25000, 50}, /* Relay-Strecke 90 ms (rsim), direkt lokal -> Wechsel lohnt */
        {"sym-sym+v6g", 1, 1, 1000, 1000, 2, 0, 20}, /* globale IPv6-Adresse des Rechners (nur wenn vorhanden) */
        /* W856 ISSUE-254: cone<->cone (Zuordnung je Ziel gleich, port-eingeschraenkter Filter), aber die Zuordnung von A
         * wechselt nach dem Binden (Router-Zeitgrenze im Menue). Feld: punch_silent mit nat=cone/pnat=cone. */
        {"cone-remap-prc", 1, 1, 0, 0, 0, 0, 20, 50},
        {"cone-remap-offen", 1, 0, 0, 0, 0, 0, 20, 50}, /* Partner ohne Filter: Rueck-Stanzen fing das schon vorher */
    };
    int nc = (int)(sizeof cs / sizeof cs[0]), c, mode, r, both[2] = {0, 0}, tot[2] = {0, 0}, base = 41000;
    for (c = 0; c < nc; c++) {
        int ok_m[2] = {0, 0}, n_m[2] = {0, 0};
        if (only && only[0] && !strstr(cs[c].name, only)) continue;
        for (mode = 0; mode < 2; mode++) {
            for (r = 0; r < reps; r++) {
                tun_pair P;
                double t0, ta = -1, tb = -1;
                int da = 0, db = 0, va = 0, vb = 0, la = 0, lb2 = 0, pa = 0, pb = 0, fa = 0, fb = 0, sa = 0, sb = 0, up;
                s_natf_a = cs[c].fa;
                s_natf_b = cs[c].fb;
                s_skew_a = cs[c].ska;
                s_skew_b = cs[c].skb;
                s_v6loop = cs[c].v6;
                s_pdelay_b = cs[c].delay_b;
                s_rebind_a = cs[c].rebind_a;
                InterlockedExchange(&s_lg_rebind, 0);
                InterlockedExchange(&s_lg_remap, 0);
                s_legacy = mode == 0 && !cs[c].rebind_a;      /* W856-Faelle: vorher = heutiger Durchstich, */
                s_bind_legacy = mode == 0 && cs[c].rebind_a;  /* nur die Bindung wie vor W856 */
                strcpy_s(s_rsim_a, sizeof s_rsim_a, cs[c].delay_b >= 20000 ? "main:eu-useast" : "");
                strcpy_s(s_rsim_b, sizeof s_rsim_b, s_rsim_a);
                base += 100;
                if (base > 45800) base = 41100; /* W878: Stellvertreter (Basis + 3263) unter 49152 */
                up = tun_pair_start(&P, base, NULL, lobby, 0, 0);
                t0 = now_ms();
                while (up && now_ms() - t0 < cs[c].secs * 1000.0) {
                    loctun_link_direct(P.A.tun, 0, &da, &va, &la, &fa, &sa);
                    loctun_link_direct(P.B.tun, 0, &db, &vb, &lb2, &fb, &sb);
                    if (da && ta < 0) ta = (now_ms() - t0) / 1000.0;
                    if (db && tb < 0) tb = (now_ms() - t0) / 1000.0;
                    loctun_link_info(P.A.tun, 0, &pa, NULL, NULL, NULL, NULL, 0);
                    loctun_link_info(P.B.tun, 0, &pb, NULL, NULL, NULL, NULL, 0);
                    if (da && db && pa == 1 && pb == 1 && now_ms() - t0 > 3000.0) break; /* beide direkt und umgeschaltet */
                    Sleep(100);
                }
                if (up && (pa == 2 || pb == 2)) {
                    /* W751: Relay-Weg mit etwas Spielverkehr (TCP 1000), damit RTT-Proben entstehen und der Client den
                     * Weg samt Fehlschlagart/NAT-Klasse meldet (link_report) - ohne Verkehr kam im Labor nie eine
                     * Meldung (im Feld laeuft immer Spielverkehr) */
                    SOCKET acon, bacc, blis;
                    double mg;
                    int io;
                    if (tun_tcp(&P, &acon, &bacc, &blis)) {
                        tun_frames(acon, bacc, 40, 10, &mg, &io);
                        Sleep(1500);
                        closesocket(acon); closesocket(bacc); closesocket(blis);
                    }
                }
                n_m[mode]++;
                ok_m[mode] += up && da && db;
                printf("W521PUNCH %-12s %-7s lauf=%d paar=%s direkt=%d/%d t=%.1f/%.1f s v6=%d/%d spaet=%d/%d weg=%s/%s "
                       "gescheitert=%d/%d gesehen=%d/%d v6kand=%d/%d nat=%s/%s umzug=%ld/%ld\n",
                       cs[c].name, mode ? "nachher" : "vorher", r + 1, up ? "ok" : "FEHLT", da, db, ta, tb, va, vb, la, lb2,
                       pa == 1 ? "direkt" : pa == 2 ? "relay" : "-", pb == 1 ? "direkt" : pb == 2 ? "relay" : "-", fa, fb, sa,
                       sb, loctun_has_v6(P.A.tun), loctun_has_v6(P.B.tun), loctun_nat_name(loctun_nat_class(P.A.tun)),
                       loctun_nat_name(loctun_nat_class(P.B.tun)), /* W751 */
                       s_lg_rebind, s_lg_remap); /* W856: Zuordnungswechsel (TEST) / vom Client erkannt */
                fflush(stdout);
                tun_pair_stop(&P);
                Sleep(300);
            }
        }
        printf("W521PUNCH-SUMME %-12s vorher %d/%d direkt, nachher %d/%d direkt\n", cs[c].name, ok_m[0], n_m[0], ok_m[1], n_m[1]);
        both[0] += ok_m[0];
        both[1] += ok_m[1];
        tot[0] += n_m[0];
        tot[1] += n_m[1];
    }
    s_natf_a = s_natf_b = s_skew_a = s_skew_b = s_v6loop = s_pdelay_b = s_legacy = 0;
    s_rebind_a = s_bind_legacy = 0;
    s_rsim_a[0] = s_rsim_b[0] = 0;
    printf("W521PUNCH-GESAMT vorher %d/%d direkt, nachher %d/%d direkt\n", both[0], tot[0], both[1], tot[1]);
    return 0;
}

static int tun_lobby_test(const char *lobby, int nodirect, const char *simspec)
{
    tun_pair P;
    SOCKET acon, bacc, blis;
    int k, path = 0, red = 0, inorder;
    double srtt = 0, maxgap;
    uint32_t vip;
    char relay[24];
    CHECK(tun_pair_start(&P, 40000, simspec, lobby, nodirect, 0), "Treffpunkt: beide in der Lobby, Verbindung steht");
    if (s_auth_a[0] || s_auth_b[0]) { /* W328: beide mit Konto angemeldet (kein stiller Rueckfall auf Gast) */
        CHECK(P.A.tun && loctun_auth_state(P.A.tun) == (s_auth_a[0] ? 2 : 0), "Treffpunkt: Konto A per Challenge-Response");
        CHECK(P.B.tun && loctun_auth_state(P.B.tun) == (s_auth_b[0] ? 2 : 0), "Treffpunkt: Konto B per Challenge-Response");
    }
    if (P.ok) {
        Sleep(1500); /* Wegwahl des Treffpunkts abwarten */
        for (k = 0; k < 30 && (loctun_nat_class(P.A.tun) == LOCNAT_UNK || loctun_nat_class(P.B.tun) == LOCNAT_UNK); k++)
            Sleep(100);
        /* W751: Loopback-Treffpunkt (PING2 an alle Relays, gleiche IP) sieht unsere eigene Adresse = keine Uebersetzung */
        CHECK(loctun_nat_class(P.A.tun) == LOCNAT_OPEN && loctun_nat_class(P.B.tun) == LOCNAT_OPEN,
              "W751: NAT-Klasse ueber PING2 gemessen (Loopback = open)");
        loctun_link_info(P.A.tun, 0, &path, &srtt, &red, &vip, relay, sizeof relay);
        printf("Treffpunkt: Weg %s%s, RTT %.1f ms, N=%d\n", path == 1 ? "direkt" : (path == 2 ? "Relay " : "keiner"),
               path == 2 ? relay : "", srtt, red);
        CHECK(nodirect ? path == 2 : path == 1, nodirect ? "Treffpunkt: Weg ueber Relay" : "Treffpunkt: Weg direkt");
        CHECK(tun_tcp(&P, &acon, &bacc, &blis), "Treffpunkt: TCP 1000 verbunden");
        k = tun_frames(acon, bacc, 200, 10, &maxgap, &inorder);
        CHECK(k == 200 && inorder, "Treffpunkt: 200 Rahmen geordnet und vollstaendig");
        printf("Treffpunkt: groesster Rahmenabstand %.1f ms\n", maxgap);
        loctun_log_stats(P.A.tun, 0);
        closesocket(acon); closesocket(bacc); closesocket(blis);
    }
    tun_pair_stop(&P);
    printf("loc_net_selftest --lobby: %d/%d OK\n", s_ok, s_n);
    return s_ok == s_n ? 0 : 1;
}

/* ---------- W395 LOC-ROUTE: neue Felder der route-Zeile (link_id/ticket bei "direct", relays) gegen Unsinn ---------- */
static void route_feed_tests(void)
{
    locnet G;
    loctun_cfg c;
    static char out[16384], line[4096];
    static const char *base =
        "{\"t\":\"route\",\"mode\":\"direct\",\"max_ms\":10,\"relays\":[\"eu\",\"us\"],\"links\":[{\"peer\":77,\"via\":\"direct\","
        "\"ms\":10,\"link_id\":12345,\"ticket\":\"00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff\"},"
        "{\"peer\":77,\"via\":\"relay\",\"relay\":\"us\",\"host\":\"127.0.0.1\",\"port\":46982,\"ms\":20,\"link_id\":12345,"
        "\"ticket\":\"00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff\"}]}";
    static const char *bad[] = {
        "{\"t\":\"route\",\"links\":[{\"peer\":77,\"via\":\"direct\",\"link_id\":-1,\"ticket\":\"00\"}]}",
        "{\"t\":\"route\",\"links\":[{\"peer\":77,\"via\":\"direct\",\"link_id\":1e300,\"ticket\":\"0011\"}]}",
        "{\"t\":\"route\",\"links\":[{\"peer\":77,\"via\":\"direct\",\"link_id\":\"x\",\"ticket\":12}]}",
        "{\"t\":\"route\",\"links\":[{\"peer\":77,\"via\":\"direct\",\"link_id\":5,\"ticket\":\"0011223344556677889900112233445566778899001122334455667788990\"}]}",
        "{\"t\":\"route\",\"links\":[{\"peer\":77,\"via\":\"direct\",\"link_id\":5,\"ticket\":\"zz112233445566778899aabbccddeeff00112233445566778899aabbccddeeff\"}]}",
        "{\"t\":\"route\",\"links\":[{\"peer\":77,\"via\":\"direct\",\"link_id\":5,\"ticket\":\"00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff00\"}]}",
        "{\"t\":\"route\",\"relays\":5,\"links\":{}}",
        "{\"t\":\"route\",\"relays\":[1,2,{},[],null,true],\"links\":[]}",
        "{\"t\":\"route\",\"relays\":[\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\",\"eu\"]}",
        "{\"t\":\"route\",\"relays\":[\"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\"]}",
        "{\"t\":\"route\",\"relays\":[\"\\\"\\\\\"],\"links\":[{\"peer\":4294967296,\"via\":\"direct\"}]}",
        "{\"t\":\"route\",\"relays\":[]}",
        "{\"t\":\"route\",\"relays\":[\"eu\"",
    };
    uint32_t rng = 395;
    int i, k, n0 = s_n, ok0 = s_ok, len;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL); /* kein Pin -> der Transport verbindet nie (nur Einspeisung) */
    if (!locnet_init(&G, "127.0.0.59", 47800, "none", 10, lg)) {
        CHECK(0, "W395: Instanz startet");
        return;
    }
    loctun_cfg_default(&c);
    c.port = 47890;
    c.proxy_base = 47950;
    c.allow_public = 1;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44997");
    G.tun = loctun_start(&c, &G, NULL, lg);
    if (!G.tun) {
        CHECK(0, "W395: Transport mit Einspeisung startet");
        locnet_shutdown(&G);
        return;
    }
    loctun_test_line(G.tun, 5,
                     "{\"t\":\"welcome\",\"v\":2,\"client_id\":5,\"udp_key\":\"00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff\","
                     "\"udp_port\":44996,\"pilot\":\"Fz\",\"relays\":[{\"name\":\"eu\",\"host\":\"127.0.0.1\",\"port\":46981},"
                     "{\"name\":\"us\",\"host\":\"127.0.0.1\",\"port\":46982}]}", out, sizeof out);
    loctun_test_line(G.tun, 5,
                     "{\"t\":\"peer_info\",\"peer\":77,\"pair_nonce\":\"00112233445566778899aabbccddeeff\",\"e2e\":{\"suite\":1,"
                     "\"pub\":\"9f1e2d3c4b5a69788796a5b4c3d2e1f00f1e2d3c4b5a69788796a5b4c3d2e1f0\"},\"account\":0,\"lobby_id\":3,"
                     "\"pilot\":\"Bad\",\"local_eps\":[]}", out, sizeof out);
    CHECK(loctun_test_line(G.tun, 5, base, out, sizeof out) >= 0, "W395: gueltige route-Zeile mit link_id/ticket bei direct");
    for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++) loctun_test_line(G.tun, 5, bad[i], out, sizeof out);
    len = (int)strlen(base);
    for (k = 1; k < len; k++) { /* jede Kuerzung */
        memcpy(line, base, (size_t)k);
        line[k] = 0;
        loctun_test_line(G.tun, 5, line, out, sizeof out);
    }
    for (i = 0; i < 3000; i++) { /* zufaellige Byte-Aenderungen (fest gesaet) */
        int j, m;
        strcpy_s(line, sizeof line, base);
        for (m = 0; m < 1 + i % 4; m++) {
            rng = rng * 1103515245u + 12345u;
            j = (int)((rng >> 8) % (uint32_t)len);
            rng = rng * 1103515245u + 12345u;
            line[j] = (char)("\"{}[],:0123456789-e.x\\ "[(rng >> 8) % 23]);
        }
        loctun_test_line(G.tun, 5, line, out, sizeof out);
    }
    CHECK(loctun_test_line(G.tun, 5, base, out, sizeof out) >= 0, "W395: 3000 veraenderte und alle gekuerzten route-Zeilen ohne Absturz");
    locnet_shutdown(&G);
    printf("W395 route-Zeilen: %d/%d OK\n", s_ok - ok0, s_n - n0);
}

/* ---------- W395 LOC-ROUTE: Wahl-Logik (loc_route.c) ohne Netz, simulierte Wege ---------- */
static struct { int used, slot; unsigned short seq; double due; } s_rp[4096];
static unsigned s_rp_n;
typedef struct ru_env {
    double rtt[LOCROUTE_MAXP];
    int dead[LOCROUTE_MAXP];
    int loss_every[LOCROUTE_MAXP]; /* jede k-te Probe verloren (0 = keine) */
    int sent[LOCROUTE_MAXP];
} ru_env;

static void ru_reset(void)
{
    memset(s_rp, 0, sizeof s_rp);
    s_rp_n = 0;
}

/* Zeit in 10-ms-Schritten bis until; zaehlt Wechsel (besser/Ausfall) und merkt die Zeit des ersten Ausfallwechsels. */
static void ru_run(locroute *r, ru_env *e, double *now, double until, int ready, int *sw, double *fail_at, int *dual_seen)
{
    int s, why, k;
    while (*now < until) {
        for (s = 0; s < LOCROUTE_MAXP; s++) {
            unsigned short q;
            if (!locroute_probe_due(r, s, *now, &q)) continue;
            e->sent[s]++;
            if (e->dead[s] || (e->loss_every[s] && e->sent[s] % e->loss_every[s] == 0)) continue;
            k = (int)(s_rp_n++ % 4096);
            s_rp[k].used = 1;
            s_rp[k].slot = s;
            s_rp[k].seq = q;
            s_rp[k].due = *now + e->rtt[s];
        }
        for (k = 0; k < 4096; k++) {
            if (s_rp[k].used && s_rp[k].due <= *now) {
                s_rp[k].used = 0;
                if (!e->dead[s_rp[k].slot]) locroute_probe_ack(r, s_rp[k].slot, s_rp[k].seq, *now);
            }
        }
        locroute_step(r, *now, ready, &why);
        if (sw && (why == 2 || why == 3)) (*sw)++;
        if (fail_at && why == 3 && *fail_at < 0) *fail_at = *now;
        if (dual_seen && locroute_dual(r, *now) >= 0) *dual_seen = 1;
        *now += 10.0;
    }
}

static void route_unit_tests(void)
{
    locroute r;
    ru_env e;
    double now, t_cut, fail_at;
    int sw, dual, n0 = s_n, k0 = s_ok;
    unsigned short q;
    /* 1) Messfenster: vorlaeufig direkt, danach das schnellere Relay (60 statt 100 ms) */
    ru_reset();
    memset(&e, 0, sizeof e);
    e.rtt[0] = 100; e.rtt[1] = 60; e.rtt[2] = 150;
    locroute_init(&r);
    now = 1000;
    locroute_set_avail(&r, 0, 1, now);
    locroute_set_avail(&r, 1, 1, now);
    locroute_set_avail(&r, 2, 1, now);
    ru_run(&r, &e, &now, 3400, 1, NULL, NULL, NULL);
    CHECK(!r.decided && r.active == 0, "W395: im Messfenster vorlaeufig direkt");
    ru_run(&r, &e, &now, 4000, 1, NULL, NULL, NULL);
    CHECK(r.decided && r.active == 1 && r.nswitch == 0, "W395: nach dem Messfenster das schnellste Relay (erste Wahl kein Wechsel)");
    CHECK(fabs(r.p[0].srtt - 100) < 15 && fabs(r.p[1].srtt - 60) < 15 && r.p[1].n >= LOCROUTE_MIN_SAMPLES,
          "W395: RTT je Weg gemessen");
    /* 2) Gleichstand: direkt bleibt (97 vs 100 ms) */
    ru_reset();
    memset(&e, 0, sizeof e);
    e.rtt[0] = 100; e.rtt[1] = 97;
    locroute_init(&r);
    now = 1000;
    locroute_set_avail(&r, 0, 1, now);
    locroute_set_avail(&r, 1, 1, now);
    ru_run(&r, &e, &now, 5000, 1, NULL, NULL, NULL);
    CHECK(r.decided && r.active == 0, "W395: Gleichstand -> direkt bevorzugt");
    /* 3) Treffpunkt noch ohne Wege (ready=0): erst nach LOCROUTE_MEASURE_MAX */
    ru_reset();
    locroute_init(&r);
    now = 1000;
    locroute_set_avail(&r, 0, 1, now);
    locroute_set_avail(&r, 1, 1, now);
    ru_run(&r, &e, &now, 1000 + LOCROUTE_MEASURE_MAX - 100, 0, NULL, NULL, NULL);
    CHECK(!r.decided, "W395: ohne Wegliste des Treffpunkts noch keine Wahl");
    ru_run(&r, &e, &now, 1000 + LOCROUTE_MEASURE_MAX + 200, 0, NULL, NULL, NULL);
    CHECK(r.decided, "W395: spaetestens nach dem Messfenster-Maximum gewaehlt");
    /* 4) Hysterese: 20 ms besser -> bleibt; 40 ms besser -> Wechsel nach >= 3 s */
    ru_reset();
    memset(&e, 0, sizeof e);
    e.rtt[0] = 100; e.rtt[1] = 100;
    locroute_init(&r);
    now = 1000;
    locroute_set_avail(&r, 0, 1, now);
    locroute_set_avail(&r, 1, 1, now);
    sw = 0;
    ru_run(&r, &e, &now, 5000, 1, &sw, NULL, NULL);
    CHECK(r.active == 0, "W395: gleich schnell -> direkt");
    e.rtt[1] = 80;
    ru_run(&r, &e, &now, 25000, 1, &sw, NULL, NULL);
    CHECK(r.active == 0 && sw == 0, "W395: 20 ms Vorsprung reicht nicht (Hysterese 25 ms)");
    e.rtt[1] = 60;
    t_cut = now;
    ru_run(&r, &e, &now, t_cut + 2900, 1, &sw, NULL, NULL);
    CHECK(r.active == 0, "W395: kein Wechsel vor 3 s Vorsprung");
    ru_run(&r, &e, &now, t_cut + 6000, 1, &sw, NULL, NULL);
    CHECK(r.active == 1 && sw == 1 && r.nfail == 0, "W395: dauerhaft 40 ms besser -> genau ein Wechsel");
    CHECK(locroute_dual(&r, r.last_switch + 500) == 0 && locroute_dual(&r, r.last_switch + LOCROUTE_DUAL_MS + 10) < 0,
          "W395: nach dem Wechsel 1 s doppelt ueber den alten Weg");
    /* 5) Ausfall des aktiven Weges: Verdacht (doppelt senden), dann Wechsel < 1 s */
    sw = 0;
    fail_at = -1;
    dual = 0;
    ru_run(&r, &e, &now, now + 12000, 1, &sw, NULL, NULL); /* Doppelsenden vorbei, Mindestabstand vorbei */
    r.kick = 0;
    e.dead[1] = 1;
    t_cut = now;
    ru_run(&r, &e, &now, t_cut + 400, 1, &sw, &fail_at, &dual);
    CHECK(dual && r.active == 1 && r.kick, "W395: Verdacht -> doppelt ueber den naechsten Weg, Offenes neu senden");
    ru_run(&r, &e, &now, t_cut + 2000, 1, &sw, &fail_at, NULL);
    CHECK(r.active == 0 && r.nfail == 1 && fail_at > 0 && fail_at - t_cut < 1000.0,
          "W395: Ausfall -> sofort auf den naechsten Weg (< 1 s)");
    printf("W395: Ausfall erkannt nach %.0f ms (Verdacht vorher)\n", fail_at - t_cut);
    /* 6) Wiederkehr: Weg antwortet wieder -> nach Hysterese und Mindestabstand zurueck. W855: Rueckkehr auf den eben
     *    verlassenen Weg = Hin und Her, Mindestdauer 20 s statt 10 s und das Ziel muss so lange lueckenlos antworten */
    e.dead[1] = 0;
    t_cut = now;
    ru_run(&r, &e, &now, now + 18000, 1, &sw, NULL, NULL);
    CHECKF(r.active == 0 && r.flap == 1, "W855: kein Rueckwechsel vor 20 s Mindestdauer (aktiv %d, Stufe %d)", r.active, r.flap);
    ru_run(&r, &e, &now, t_cut + 30000, 1, &sw, NULL, NULL);
    CHECK(r.active == 1 && r.nswitch >= 3, "W395: wiederkehrender schnellerer Weg wird wieder gewaehlt");
    /* 7) Verlust-Strafe: direkt 80 ms mit 10 % Verlust gegen Relay 100 ms ohne Verlust */
    ru_reset();
    memset(&e, 0, sizeof e);
    e.rtt[0] = 80; e.rtt[1] = 100; e.loss_every[0] = 10;
    locroute_init(&r);
    now = 1000;
    locroute_set_avail(&r, 0, 1, now);
    locroute_set_avail(&r, 1, 1, now);
    ru_run(&r, &e, &now, 6000, 1, NULL, NULL, NULL);
    CHECK(r.active == 1 && locroute_loss(&r.p[0], now) > 0.05, "W395: 10 % Verlust wiegt 20 ms Vorsprung auf");
    /* 8) Antworten pruefen: unbekannt, doppelt, nach Neustart des Weges */
    locroute_init(&r);
    locroute_set_avail(&r, 0, 1, 1000);
    CHECK(locroute_probe_due(&r, 0, 1000, &q) && q == 0, "W395: erste Probe faellig");
    CHECK(!locroute_probe_ack(&r, 0, 7, 1050), "W395: Antwort auf nie gesendete Probe ignoriert");
    CHECK(locroute_probe_ack(&r, 0, 0, 1050) && !locroute_probe_ack(&r, 0, 0, 1060), "W395: doppelte Antwort ignoriert");
    CHECK(!locroute_probe_ack(&r, 3, 0, 1050) && !locroute_probe_ack(&r, -1, 0, 1050) &&
              !locroute_probe_ack(&r, LOCROUTE_MAXP, 0, 1050), "W395: fremder/ungueltiger Slot ignoriert");
    CHECK(locroute_probe_due(&r, 0, 1100, &q) && q == 1, "W395: zweite Probe");
    locroute_set_avail(&r, 0, 0, 1110);
    locroute_set_avail(&r, 0, 1, 1120);
    CHECK(!locroute_probe_ack(&r, 0, 1, 1150), "W395: Antwort aus der Zeit vor dem Neustart des Weges ignoriert");
    CHECK(locroute_score(&r.p[0], 1150) < 0, "W395: unter 8 Antworten keine Bewertung");
    CHECK(!locroute_probe_due(&r, 5, 1150, &q) && !locroute_probe_due(&r, LOCROUTE_MAXP, 1150, &q),
          "W395: nicht nutzbarer/ungueltiger Weg ohne Probe");
    /* W494 LOC-FARPING: weite Wege (AU-EU ~330 ms) */
    CHECKF(locroute_hyst(100) == LOCROUTE_HYST_MS && locroute_hyst(330) > 32.9 && locroute_hyst(330) < 33.1,
          "W494: Wechsel-Vorsprung 25 ms bis 250 ms Bewertung, darueber 10 %%");
    CHECKF(locroute_far_extra(100) == 0 && locroute_far_extra(150) == 0 && locroute_far_extra(370) > 329.9,
          "W494: Ausfall-Zuschlag nur oberhalb 150 ms Basis");
    { /* zwei weite Relays: 30 ms Unterschied bei 330 ms ist kein Wechselgrund mehr (vorher > 25 ms -> Wechsel) */
        ru_reset();
        memset(&e, 0, sizeof e);
        e.rtt[1] = 330; e.rtt[2] = 330;
        locroute_init(&r);
        now = 1000;
        locroute_set_avail(&r, 1, 1, now);
        locroute_set_avail(&r, 2, 1, now);
        sw = 0;
        ru_run(&r, &e, &now, 12000, 1, &sw, NULL, NULL);
        CHECKF(r.decided && r.active == 1, "W494: weite Relays gleich -> erstes gewaehlt (aktiv %d)", r.active);
        e.rtt[2] = 300;
        ru_run(&r, &e, &now, 72000, 1, &sw, NULL, NULL);
        CHECKF(sw == 0 && r.active == 1, "W494: 330 vs 300 ms: kein Springen (Wechsel %d)", sw);
        e.rtt[2] = 270;
        ru_run(&r, &e, &now, 92000, 1, &sw, NULL, NULL);
        CHECKF(sw == 1 && r.active == 2, "W494: 330 vs 270 ms: ein Wechsel (Wechsel %d, aktiv %d)", sw, r.active);
    }
    { /* weiter direkter Weg mit Burst-Verlust 500 ms: kein Ausfallwechsel; echter Ausfall 3 s: Wechsel */
        ru_reset();
        memset(&e, 0, sizeof e);
        e.rtt[0] = 330; e.rtt[1] = 345;
        locroute_init(&r);
        now = 1000;
        locroute_set_avail(&r, 0, 1, now);
        locroute_set_avail(&r, 1, 1, now);
        sw = 0;
        fail_at = -1;
        ru_run(&r, &e, &now, 15000, 1, &sw, &fail_at, NULL);
        CHECKF(r.active == 0 && sw == 0, "W494: weiter direkter Weg gewaehlt (aktiv %d)", r.active);
        e.dead[0] = 1;
        ru_run(&r, &e, &now, 15500, 1, &sw, &fail_at, NULL);
        e.dead[0] = 0;
        ru_run(&r, &e, &now, 25000, 1, &sw, &fail_at, NULL);
        CHECKF(sw == 0 && r.active == 0, "W494: 500 ms Burst auf 330-ms-Weg: kein Ausfallwechsel (Wechsel %d)", sw);
        e.dead[0] = 1;
        t_cut = now;
        ru_run(&r, &e, &now, now + 3000, 1, &sw, &fail_at, NULL);
        CHECKF(sw == 1 && r.active == 1 && fail_at > 0 && fail_at - t_cut < 1600,
              "W494: echter Ausfall auf weitem Weg erkannt (nach %.0f ms)", fail_at - t_cut);
    }
    { /* Gegenprobe kurzer Weg: Ausfallgrenze unveraendert (30 ms, Ausfall nach < 500 ms erkannt) */
        ru_reset();
        memset(&e, 0, sizeof e);
        e.rtt[0] = 30; e.rtt[1] = 45;
        locroute_init(&r);
        now = 1000;
        locroute_set_avail(&r, 0, 1, now);
        locroute_set_avail(&r, 1, 1, now);
        sw = 0;
        fail_at = -1;
        ru_run(&r, &e, &now, 12000, 1, &sw, &fail_at, NULL);
        e.dead[0] = 1;
        t_cut = now;
        ru_run(&r, &e, &now, now + 2000, 1, &sw, &fail_at, NULL);
        CHECKF(sw == 1 && fail_at > 0 && fail_at - t_cut < 500, "W494: kurzer Weg: Ausfall wie bisher (%.0f ms)",
              fail_at - t_cut);
    }
    printf("W395 loc_route: %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* ---------- W855 ISSUE-255: Wegwechsel-Flattern auf weiten Leitungen (reine Wahl-Logik, stochastische Wege) ----------
 * Feld (Metriken 11./12.12.): System Link ueber "mixed", 18 Wegwechsel bei einem Spieler in 1006 s, 71 % schlecht.
 * Nachbildung: je Weg RTT + Schwankung (|N(0,s)|), Burst-Verlust (Gilbert-Elliott je Probe), dazu Aussetzer der EIGENEN
 * Leitung (alle Wege gleichzeitig still, 0,6-2,2 s alle 25-65 s) bzw. nur des direkten Weges. Gezaehlt werden Wechsel
 * nach der ersten Wahl (besser/Ausfall), Ausfallwechsel und Rueckwechsel. */
typedef struct fl_path {
    double rtt, jit, loss;           /* ms, ms (Sigma), unabhaengiger Verlust 0..1 */
    double ge_gb, ge_bg, ge_bad;     /* Burst: gut->schlecht, schlecht->gut je Probe, Verlust im schlechten Zustand */
    int bad;
} fl_path;
typedef struct fl_env {
    fl_path p[LOCROUTE_MAXP];
    int np;
    double sh_min, sh_max, sh_dmin, sh_dmax; /* gemeinsame Aussetzer: Abstand s, Dauer ms (0 = keine) */
    double d0_min, d0_max, d0_dmin, d0_dmax; /* nur direkter Weg */
    double dead0_at;                         /* ab hier direkter Weg dauerhaft tot (<0 = nie) */
    uint32_t rng;
} fl_env;
static double fl_rand(fl_env *e)
{
    e->rng = e->rng * 1664525u + 1013904223u;
    return (double)(e->rng >> 8) / 16777216.0;
}
static double fl_gauss(fl_env *e)
{
    double u = fl_rand(e) + 1e-9, v = fl_rand(e);
    return sqrt(-2.0 * log(u)) * cos(6.283185307 * v);
}
/* Aussetzer-Fenster: Liste [a,b) in ms, fest gesaet */
#define FL_MAXW 256
typedef struct fl_wins { double a[FL_MAXW], b[FL_MAXW]; int n; } fl_wins;
static void fl_mkwins(fl_env *e, fl_wins *w, double t0, double t1, double smin, double smax, double dmin, double dmax)
{
    double t = t0 + 1000.0 * (smin + (smax - smin) * fl_rand(e));
    w->n = 0;
    if (smax <= 0) return;
    while (t < t1 && w->n < FL_MAXW) {
        double d = dmin + (dmax - dmin) * fl_rand(e);
        w->a[w->n] = t;
        w->b[w->n] = t + d;
        w->n++;
        t += d + 1000.0 * (smin + (smax - smin) * fl_rand(e));
    }
}
static int fl_in(const fl_wins *w, double t)
{
    int i;
    for (i = 0; i < w->n; i++)
        if (t >= w->a[i] && t < w->b[i]) return 1;
    return 0;
}
typedef struct fl_res { int sw, fail, ret, first_fail_ms, on_worse_s; double dead_detect; } fl_res;
static void fl_run(fl_env *e, double secs, fl_res *res)
{
    static struct { int used, slot; unsigned short seq; double due; } q[8192];
    locroute r;
    fl_wins sh, d0;
    double now = 1000.0, end = 1000.0 + secs * 1000.0, dead_t = -1;
    int s, k, why, prev_left = -1, qn = 0;
    memset(q, 0, sizeof q);
    memset(res, 0, sizeof *res);
    res->dead_detect = -1;
    fl_mkwins(e, &sh, now + 15000.0, end, e->sh_min, e->sh_max, e->sh_dmin, e->sh_dmax);
    fl_mkwins(e, &d0, now + 15000.0, end, e->d0_min, e->d0_max, e->d0_dmin, e->d0_dmax);
    locroute_init(&r);
    for (s = 0; s < e->np; s++) locroute_set_avail(&r, s, 1, now);
    while (now < end) {
        for (s = 0; s < e->np; s++) {
            unsigned short sq;
            fl_path *p = &e->p[s];
            double owd1, owd2, tx;
            if (!locroute_probe_due(&r, s, now, &sq)) continue;
            /* Kanal je Probe (hin und zurueck je halbe RTT, je Richtung eigene Schwankung) */
            p->bad = p->bad ? (fl_rand(e) >= p->ge_bg) : (fl_rand(e) < p->ge_gb);
            if (p->bad && fl_rand(e) < p->ge_bad) continue;
            if (fl_rand(e) < p->loss) continue;
            owd1 = p->rtt / 2 + fabs(fl_gauss(e)) * p->jit;
            owd2 = p->rtt / 2 + fabs(fl_gauss(e)) * p->jit;
            tx = now;
            if (fl_in(&sh, tx) || fl_in(&sh, tx + owd1) || fl_in(&sh, tx + owd1 + owd2)) continue; /* eigene Leitung still */
            if (s == 0 && (fl_in(&d0, tx) || fl_in(&d0, tx + owd1 + owd2))) continue;
            if (s == 0 && e->dead0_at >= 0 && tx >= e->dead0_at) continue;
            k = qn++ % 8192;
            q[k].used = 1;
            q[k].slot = s;
            q[k].seq = sq;
            q[k].due = tx + owd1 + owd2;
        }
        for (k = 0; k < 8192; k++) {
            if (q[k].used && q[k].due <= now) {
                q[k].used = 0;
                locroute_probe_ack(&r, q[k].slot, q[k].seq, now);
            }
        }
        s = r.active;
        locroute_step(&r, now, 1, &why);
        if (why == 2 || why == 3) {
            res->sw++;
            if (why == 3) res->fail++;
            if (r.active == prev_left) res->ret++;
            prev_left = s;
            if (why == 3 && e->dead0_at >= 0 && now >= e->dead0_at && res->dead_detect < 0) res->dead_detect = now - e->dead0_at;
        }
        if (r.decided && r.active != 0 && (e->dead0_at < 0 || now < e->dead0_at) && ((int)now % 1000) == 0) res->on_worse_s++;
        (void)dead_t;
        now += 10.0;
    }
}
static void fl_base(fl_env *e, double rtt0, double jit0, double ge_gb, double rtt1, uint32_t seed)
{
    memset(e, 0, sizeof *e);
    e->np = 2;
    e->p[0].rtt = rtt0; e->p[0].jit = jit0; e->p[0].ge_gb = ge_gb; e->p[0].ge_bg = 0.3; e->p[0].ge_bad = 0.8;
    e->p[1].rtt = rtt1; e->p[1].jit = 5; e->p[1].loss = 0.002;
    e->dead0_at = -1;
    e->rng = seed;
}
static void w855_route_flap_tests(void)
{
    fl_env e;
    fl_res a, tot;
    int n0 = s_n, k0 = s_ok, seed;
    /* 1) weite Leitung 200 ms (hp-200: 20 ms Schwankung, 1 % Burst-Verlust) + Relay 240 ms, eigene Leitung setzt alle
     *    25-65 s fuer 0,6-2,2 s aus: kein Weg hilft dann - Wechsel bringen nichts, nur Flattern */
    memset(&tot, 0, sizeof tot);
    for (seed = 1; seed <= 3; seed++) {
        fl_base(&e, 200, 20, 0.003797, 240, 0x855u * seed);
        e.sh_min = 25; e.sh_max = 65; e.sh_dmin = 600; e.sh_dmax = 2200;
        fl_run(&e, 1000, &a);
        printf("W855FLAP hp200-eigene-Leitung seed=%d wechsel=%d ausfall=%d rueck=%d s_auf_relay=%d\n", seed, a.sw, a.fail, a.ret, a.on_worse_s);
        tot.sw += a.sw; tot.fail += a.fail; tot.ret += a.ret;
    }
    CHECKF(tot.sw <= 6, "W855: 200 ms + eigene Aussetzer: kein Wegflattern (Wechsel %d in 3x1000 s)", tot.sw);
    /* 2) dasselbe bei 300 ms (hp-300: 30 ms, 2 % Burst-Verlust), Relay 330 ms */
    memset(&tot, 0, sizeof tot);
    for (seed = 1; seed <= 3; seed++) {
        fl_base(&e, 300, 30, 0.007692, 330, 0x2550u * seed);
        e.sh_min = 25; e.sh_max = 65; e.sh_dmin = 600; e.sh_dmax = 2200;
        fl_run(&e, 1000, &a);
        printf("W855FLAP hp300-eigene-Leitung seed=%d wechsel=%d ausfall=%d rueck=%d s_auf_relay=%d\n", seed, a.sw, a.fail, a.ret, a.on_worse_s);
        tot.sw += a.sw; tot.fail += a.fail; tot.ret += a.ret;
    }
    CHECKF(tot.sw <= 6, "W855: 300 ms + eigene Aussetzer: kein Wegflattern (Wechsel %d in 3x1000 s)", tot.sw);
    /* 3) ohne Aussetzer, nur Schwankung/Burst-Verlust: ruhig wie bisher */
    memset(&tot, 0, sizeof tot);
    for (seed = 1; seed <= 3; seed++) {
        fl_base(&e, 300, 30, 0.007692, 330, 0x77u * seed);
        fl_run(&e, 1000, &a);
        printf("W855FLAP hp300-ruhig seed=%d wechsel=%d ausfall=%d rueck=%d\n", seed, a.sw, a.fail, a.ret);
        tot.sw += a.sw;
    }
    CHECKF(tot.sw == 0, "W855: 300 ms ohne Aussetzer: kein Wechsel (%d)", tot.sw);
    /* 4) nur der direkte Weg setzt wiederholt aus (alle 40-90 s fuer 0,8-2 s), Relay gesund: Ausfallwechsel sind richtig,
     *    das Zurueckspringen nach je 10 s aber Flattern - Mindestdauer waechst bei Hin und Her */
    memset(&tot, 0, sizeof tot);
    for (seed = 1; seed <= 3; seed++) {
        fl_base(&e, 200, 20, 0.003797, 300, 0x3131u * seed); /* Relay deutlich langsamer: Rueckkehr lohnt */
        e.d0_min = 40; e.d0_max = 90; e.d0_dmin = 800; e.d0_dmax = 2000;
        fl_run(&e, 1000, &a);
        printf("W855FLAP hp200-direkt-setzt-aus seed=%d wechsel=%d ausfall=%d rueck=%d s_auf_relay=%d\n", seed, a.sw, a.fail, a.ret, a.on_worse_s);
        tot.sw += a.sw; tot.fail += a.fail; tot.ret += a.ret;
    }
    CHECKF(tot.sw <= 24, "W855: nur direkter Weg setzt aus: Wechsel gedaempft (%d in 3x1000 s, ungedaempft ~2 je Aussetzer)", tot.sw);
    /* 5) echter Ausfall des direkten Weges (dauerhaft) bei 200 und 300 ms: weiterhin schnell auf das Relay */
    for (seed = 0; seed < 2; seed++) {
        double rt = seed ? 300 : 200;
        fl_base(&e, rt, seed ? 30 : 20, seed ? 0.007692 : 0.003797, rt + 100, 0x999u + seed);
        e.dead0_at = 1000.0 + 300000.0;
        fl_run(&e, 400, &a);
        CHECKF(a.dead_detect > 0 && a.dead_detect < 2000 && a.fail == 1,
               "W855: echter Ausfall %.0f ms: Wechsel nach %.0f ms (< 2 s, Spiel trennt nach ~3,3 s), Ausfaelle %d", rt,
               a.dead_detect, a.fail);
    }
    printf("W855 Wegflattern: %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* W751 PUNCH-DIAG: NAT-Klasse aus den Relay-Beobachtungen (reine Regel loc_natclass.c, auch fuer die Anzeige W753).
 * Faelle wie die NAT-Nachbildung: offen, cone (voll/eingeschraenkt/port-eingeschraenkt sehen fuer die Zuordnung gleich
 * aus), symmetrisch (Port bzw. Adresse je Ziel), CGNAT (endpunkt-abhaengig = sym; mit fester Port-Zuordnung = cone). */
static void w751_natclass_tests(void)
{
    uint32_t own = htonl(0xC0A8010Au), pub = htonl(0xCB007105u), pub2 = htonl(0xCB007106u); /* 192.168.1.10 / Doku-Netz */
    uint32_t r2[3], r1[3], ip[3]; /* Relays auf 2 verschiedenen IPs bzw. alle auf einer IP */
    uint16_t pt[3];
    r2[0] = htonl(0xC6336401u); r2[1] = htonl(0xC6336402u); r2[2] = r2[1];
    r1[0] = r1[1] = r1[2] = r2[0];
    ip[0] = ip[1] = pub; pt[0] = pt[1] = 40001;
    CHECK(loctun_nat_classify(ip, pt, r2, 2, own, 3074) == LOCNAT_CONE, "W751: gleiche Zuordnung bei 2 Relay-IPs = cone");
    CHECK(loctun_nat_classify(ip, pt, r1, 2, own, 3074) == LOCNAT_UNK, "W751: gleiche Zuordnung, nur eine Relay-IP = unk");
    pt[1] = 40002;
    CHECK(loctun_nat_classify(ip, pt, r2, 2, own, 3074) == LOCNAT_SYM, "W751: anderer Port je Relay = sym");
    CHECK(loctun_nat_classify(ip, pt, r1, 2, own, 3074) == LOCNAT_SYM, "W751: anderer Port je Relay-Port (gleiche IP) = sym");
    pt[1] = 40001; ip[1] = pub2;
    CHECK(loctun_nat_classify(ip, pt, r2, 2, own, 3074) == LOCNAT_SYM, "W751: andere Adresse je Relay (CGNAT-Pool) = sym");
    ip[0] = ip[1] = ip[2] = own; pt[0] = pt[1] = pt[2] = 3074;
    CHECK(loctun_nat_classify(ip, pt, r2, 3, own, 3074) == LOCNAT_OPEN, "W751: Zuordnung = eigene Adresse = open");
    CHECK(loctun_nat_classify(ip, pt, r1, 1, own, 3074) == LOCNAT_OPEN, "W751: open schon mit einem Relay");
    ip[0] = pub; pt[0] = 3074;
    CHECK(loctun_nat_classify(ip, pt, r2, 1, own, 3074) == LOCNAT_UNK, "W751: ein Relay hinter NAT = unk");
    CHECK(loctun_nat_classify(ip, pt, r2, 0, own, 3074) == LOCNAT_UNK, "W751: keine Antwort (aelterer Dienst) = unk");
    ip[0] = ip[1] = ip[2] = pub; pt[0] = pt[1] = 3074; pt[2] = 3075;
    CHECK(loctun_nat_classify(ip, pt, r2, 3, own, 3074) == LOCNAT_SYM, "W751: drittes Relay weicht ab = sym");
    CHECK(strcmp(loctun_nat_name(LOCNAT_OPEN), "open") == 0 && strcmp(loctun_nat_name(LOCNAT_CONE), "cone") == 0 &&
              strcmp(loctun_nat_name(LOCNAT_SYM), "sym") == 0 && strcmp(loctun_nat_name(99), "unk") == 0,
          "W751: Klassennamen = protocol.NAT_CLASSES");
}

/* W740 LOC-RASTER-GUARD (loc_vis_rule.h): Leser der Sichtkarte (256x256-Tabelle), Fenster um die Mitte gegen den
 * Fensterursprung. */
static void w740_vis_tests(void)
{
    int n0 = s_n, k0 = s_ok;
    loc_vis_win_t w;
    /* Tabellengrenzen: Zelle 0x8080 + lin in [0, 0x10000) */
    CHECK(loc_vis_in_table(0), "W740: Mitte in der Tabelle");
    CHECK(loc_vis_in_table((uint32_t)-0x8080) && !loc_vis_in_table((uint32_t)-0x8081), "W740: erste Zelle / davor");
    CHECK(loc_vis_in_table(0x7F7Fu) && !loc_vis_in_table(0x7F80u), "W740: letzte Zelle / dahinter");
    CHECK(!loc_vis_in_table(0x80000000u) && !loc_vis_in_table(0x7FFFFFFFu) && !loc_vis_in_table(0xFFFF0000u),
          "W740: weit ausserhalb (auch negativ) nicht in der Tabelle");
    /* Grobzelle -> Feinzelle 2x+1, lin relativ zum Ursprung */
    CHECK(loc_vis_lin(200, 150, 401, 301) == 0u, "W740: Mittelzelle auf dem Ursprung -> lin 0");
    CHECK(loc_vis_lin(201, 150, 401, 301) == 2u && loc_vis_lin(200, 151, 401, 301) == 512u, "W740: Nachbarzellen 2 / 512");
    /* Mitte und Ursprung aus derselben Position (Normalfall): alles in der Tabelle */
    loc_vis_window(200, 150, 20, 600, 600, 400, 300, &w);
    CHECKF(w.x0 == 180 && w.x1 == 221 && w.z0 == 130 && w.z1 == 171 && w.cells == 41u * 41u && w.outside == 0u,
           "W740: Fenster Mitte +-20 ohne Zellen aussen (%d..%d, %d..%d, %u/%u)", w.x0, w.x1, w.z0, w.z1, w.outside, w.cells);
    CHECKF(w.lin_lo == -39 * 256 - 39 && w.lin_hi == 41 * 256 + 41, "W740: lin-Bereich %d..%d", w.lin_lo, w.lin_hi);
    /* Ursprung an alter Stelle (Positionssprung, z. B. Kartenursprung): alles hinter der Tabelle */
    loc_vis_window(200, 150, 20, 600, 600, 0, 0, &w);
    CHECKF(w.outside == w.cells && w.lin_lo > 0x7F80, "W740: Sprung 200/150 Grobzellen -> alle %u Zellen aussen (lin ab %d)",
           w.cells, w.lin_lo);
    /* Grenze: 86 Feinzeilen Abstand bei Radius 20 noch in der Tabelle, 87 nicht (letzte Zeile = 41 Zellen) */
    loc_vis_window(200, 150, 20, 600, 600, 400, 300 - 86, &w);
    CHECKF(w.outside == 0u && w.lin_hi == 127 * 256 + 41, "W740: Abstand 86 noch innen (%u, %d)", w.outside, w.lin_hi);
    loc_vis_window(200, 150, 20, 600, 600, 400, 300 - 87, &w);
    CHECKF(w.outside == 41u, "W740: Abstand 87 -> eine Zeile aussen (%u)", w.outside);
    /* seitlicher Abstand kippt in die Nachbarzeile (falsche Zelle, aber in der Tabelle) - nur der lineare Bereich zaehlt */
    loc_vis_window(200, 150, 20, 600, 600, 400 + 108, 300, &w);
    CHECKF(w.outside == 0u && w.lin_lo == -39 * 256 - 147, "W740: seitlicher Abstand 108 bleibt in der Tabelle (%u, %d)",
           w.outside, w.lin_lo);
    loc_vis_window(200, 150, 20, 600, 600, 400 + 30000, 300, &w);
    CHECKF(w.outside > 0u && w.lin_lo < -0x8080, "W740: seitlicher Abstand 30000 -> vor der Tabelle (%u)", w.outside);
    /* Klemmung nur an den Kartengrenzen (wie das Spiel), nie am Fenster */
    loc_vis_window(5, 5, 20, 600, 600, 11, 11, &w);
    CHECK(w.x0 == 0 && w.x1 == 41 && w.z0 == 0 && w.z1 == 41, "W740: Kartenrand unten links geklemmt");
    loc_vis_window(595, 598, 20, 600, 600, 1191, 1197, &w);
    CHECK(w.x0 == 559 && w.x1 == 600 && w.z0 == 559 && w.z1 == 600, "W740: Kartenrand oben rechts geklemmt");
    loc_vis_window(10, 10, 20, 30, 30, 21, 21, &w);
    CHECKF(w.x0 == -11 && w.x1 == 30 && w.cells == 41u * 41u, "W740: Karte kleiner als das Fenster -> wie das Spiel ab %d", w.x0);
    /* 32-Bit-Ueberlauf wie im Spiel: Ursprung 0x80000000 wirkt in der Zeile wie 0 (<< 8) */
    {
        loc_vis_win_t a, b;
        loc_vis_window(50, 50, 10, 600, 600, 101, (int32_t)0x80000000, &a);
        loc_vis_window(50, 50, 10, 600, 600, 101, 0, &b);
        CHECK(a.lin_lo == b.lin_lo && a.lin_hi == b.lin_hi && a.outside == b.outside, "W740: Ueberlauf wie das Spiel");
    }
    printf("W740 loc_vis: %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* W760 LOC-VTSEL-DROP (#239, loc_commteam_rule.h): Teamkanaele wie FUN_000708B0 aus der Lobby-Seitentabelle, dann der
 * Abgleich mit Maske und VT-Team. w760_orig = Nachbau des Originals (gleiche Seite, Platzreihenfolge, 5 je Zeile). */
static void w760_orig(int32_t *chan, int n, const uint8_t *side)
{
    int i, j, k;
    for (i = 0; i < LCT_SLOTS * LCT_CH; i++) chan[i] = -1;
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++)
            for (k = 0; k < LCT_CH; k++)
                if (side[i] == side[j] && chan[i * LCT_CH + k] == -1) {
                    chan[i * LCT_CH + k] = j;
                    break;
                }
}

static int w760_has(const int32_t *chan, int i, int j)
{
    int k;
    for (k = 0; k < LCT_CH; k++)
        if (chan[i * LCT_CH + k] == j) return 1;
    return 0;
}

static void w760_commteam_tests(void)
{
    int n0 = s_n, k0 = s_ok, r, i, j, it, sym = 1, cross = 0, gone = 0;
    int32_t c[LCT_SLOTS * LCT_CH], c0[LCT_SLOTS * LCT_CH];
    uint32_t rs = 0x760u;
    {   /* 2 gegen 2, Seitentabelle = VT-Team, alle im Match: unveraendert */
        static const uint8_t side[4] = { 0, 1, 0, 1 };
        static const uint16_t team[LCT_SLOTS] = { 0, 1, 0, 1 };
        w760_orig(c, 4, side);
        memcpy(c0, c, sizeof c);
        r = lct_filter(c, 4, 0xFu, team);
        CHECKF(r == 0 && memcmp(c, c0, sizeof c) == 0 && c[0] == 0 && c[1] == 2 && c[5] == 1 && c[6] == 3,
               "W760: stimmige Tabelle bleibt bitgleich (%d entfernt)", r);
    }
    {   /* #239: Host (Platz 0) steht in der Seitentabelle noch auf Seite 0 wie Platz 1, sein VT aber im anderen Team */
        static const uint8_t side[2] = { 0, 0 };
        static const uint16_t team[LCT_SLOTS] = { 1, 0 };
        w760_orig(c, 2, side);
        CHECK(c[5] == 0 && c[6] == 1, "W760: Original - Gegner-Host auf Kanal 1 von Platz 1 (Anruf/Live-Cam ueber die Teamgrenze)");
        r = lct_filter(c, 2, 0x3u, team);
        CHECKF(r == 2 && c[0] == 0 && c[1] == -1 && c[5] == 1 && c[6] == -1,
               "W760: Gegner aus beiden Zeilen entfernt, eigener Eintrag bleibt (%d entfernt)", r);
    }
    {   /* Platz 1 in der VT-Auswahl abgefallen (Maske ohne Bit 1), Seitentabelle behaelt seine alte Seite */
        static const uint8_t side[3] = { 0, 0, 0 };
        static const uint16_t team[LCT_SLOTS] = { 0, 0, 0 };
        w760_orig(c, 3, side);
        r = lct_filter(c, 3, 0x5u, team);
        CHECKF(r == 4 && c[0] == 0 && c[1] == 2 && c[2] == -1 && c[10] == 0 && c[11] == 2 && c[5] == 1 && c[6] == -1,
               "W760: abgefallener Platz aus allen Zeilen, Rest zusammengeschoben (Reihenfolge wie das Spiel, %d)", r);
    }
    {   /* Bot-Platz ohne Seiteneintrag (3 = frei) bleibt draussen; Bot mit gleicher Seite und gleichem Team bleibt drin */
        static const uint8_t side[4] = { 0, 3, 0, 1 };
        static const uint16_t team[LCT_SLOTS] = { 0, 0, 0, 1 };
        w760_orig(c, 4, side);
        memcpy(c0, c, sizeof c);
        r = lct_filter(c, 4, 0xFu, team);
        CHECK(r == 0 && memcmp(c, c0, sizeof c) == 0 && !w760_has(c, 0, 1) && w760_has(c, 0, 2),
              "W760: Bot-Zugehoerigkeit unveraendert (nur Teamgrenze/Maske wirken)");
    }
    {   /* Battle Royal: Tabelle leer (FUN_000708B0 fuellt nichts) */
        static const uint16_t team[LCT_SLOTS] = { 0 };
        for (i = 0; i < LCT_SLOTS * LCT_CH; i++) c[i] = -1;
        r = lct_filter(c, 10, 0x3FFu, team);
        CHECK(r == 0 && c[0] == -1 && c[49] == -1, "W760: leere Tabelle bleibt leer");
    }
    for (it = 0; it < 2000; it++) { /* Zufall: symmetrisch, nie ueber die Teamgrenze, nie zu Plaetzen ausser Match */
        uint8_t side[LCT_SLOTS];
        uint16_t team[LCT_SLOTS];
        uint32_t mask;
        int n;
        rs = rs * 1103515245u + 12345u;
        n = 1 + (int)((rs >> 16) % 10u);
        rs = rs * 1103515245u + 12345u;
        mask = (rs >> 8) & 0x3FFu;
        for (i = 0; i < LCT_SLOTS; i++) {
            rs = rs * 1103515245u + 12345u;
            side[i] = (uint8_t)((rs >> 16) % 4u);
            team[i] = (uint16_t)((rs >> 20) & 1u);
        }
        w760_orig(c, n, side);
        memcpy(c0, c, sizeof c);
        lct_filter(c, n, mask, team);
        for (i = 0; i < n; i++)
            for (j = 0; j < n; j++) {
                if (i == j) continue;
                /* mehr als 5 Plaetze mit gleichem Seitenbyte: schon das Original ist asymmetrisch (5 Kanaele je Zeile) */
                if (w760_has(c0, i, j) == w760_has(c0, j, i) && w760_has(c, i, j) != w760_has(c, j, i)) sym = 0;
                if (w760_has(c, i, j) && team[i] != team[j]) cross++;
                if (w760_has(c, i, j) && (!((mask >> i) & 1u) || !((mask >> j) & 1u))) gone++;
            }
    }
    CHECKF(sym && !cross && !gone, "W760: 2000 Zufallstabellen: Symmetrie erhalten, 0 ueber Teamgrenze (%d), 0 ausser Match (%d)", cross,
           gone);
    printf("W760 loc_commteam: %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* W873 LOADOUT-DEFAULTS (loc_wpreset_rule.h): Standard-Waffensaetze TYPE A/B/C fuer neue Piloten. Listen wie im Spiel
 * (VT 0 Vitzh: Haupt 00 0D 0E 0F 10 FF FE, Neben 03 11 FF FE, Tank 01 00 FF FE; VT 11 Prominence M2 mit festen N1/N2). */
static void w873_wpreset_tests(void)
{
    int n0 = s_n, k0 = s_ok;
    lwp_entry e;
    lwp_vt v0, v11, v3;
    uint16_t idx[6], t = 0;
    uint8_t blk[LWP_VT_BYTES];
    char why[96];
    static const uint8_t m0[] = { 0x00, 0x0D, 0x0E, 0x0F, 0x10, 0xFF, 0xFE }, s0[] = { 0x03, 0x11, 0xFF, 0xFE };
    static const uint8_t t0[] = { 0x01, 0x00, 0xFF, 0xFE }, t3[] = { 0x00, 0xFF, 0xFE };
    static const uint8_t m11[] = { 0x03, 0x05, 0x07, 0x13, 0xFF, 0xFE }, s11[] = { 0x03, 0x04, 0x18, 0x19, 0xFF, 0xFE };
    memset(&v0, 0, sizeof v0);
    memcpy(v0.list[0], m0, sizeof m0), v0.n[0] = (int)sizeof m0;
    memcpy(v0.list[1], s0, sizeof s0), v0.n[1] = (int)sizeof s0;
    memcpy(v0.list[2], t0, sizeof t0), v0.n[2] = (int)sizeof t0;
    v11 = v0;
    memcpy(v11.list[0], m11, sizeof m11), v11.n[0] = (int)sizeof m11;
    memcpy(v11.list[1], s11, sizeof s11), v11.n[1] = (int)sizeof s11;
    v11.fixed[3] = v11.fixed[4] = 1, v11.factory[3] = 0x18, v11.factory[4] = 0x19;
    v11.filt[1][0x18] = v11.filt[1][0x19] = 1;
    v3 = v0;
    memcpy(v3.list[2], t3, sizeof t3), v3.n[2] = (int)sizeof t3;

    CHECK(lwp_parse_line("0 A 00 0E FF 11 03 FF FF\r\n", &e) == 1 && e.vt == 0 && e.type == 0 && e.w[1] == 0x0E &&
              e.w[3] == 0x11 && e.tank == 0xFF, "W873: Zeile gelesen");
    CHECK(lwp_parse_line("# Kommentar", &e) == 0 && lwp_parse_line("  \r\n", &e) == 0, "W873: Kommentar/Leerzeile");
    CHECK(lwp_parse_line("0 D 00 0E FF 11 03 FF FF", &e) == -1 && lwp_parse_line("32 A 00 0E FF 11 03 FF FF", &e) == -1 &&
              lwp_parse_line("0 A 00 0E", &e) == -1 && lwp_parse_line("0 A 100 0E FF 11 03 FF FF", &e) == -1,
          "W873: ungueltige Zeilen (Typ, VT, zu kurz, Wert > FF) abgelehnt");
    /* Werks-Ausruestung VT 0 (00 0F FF / 03 FF FF, Tank 01) -> Indizes wie FUN_00126F20 (Datei LINKUSER: 00 03 05 00 02 02, Tank 0) */
    CHECK(lwp_index(m0, (int)sizeof m0, 0x0F) == 3 && lwp_index(m0, (int)sizeof m0, 0xFF) == 5 &&
              lwp_index(s0, (int)sizeof s0, 0xFF) == 2 && lwp_index(t0, (int)sizeof t0, 0x01) == 0 &&
              lwp_index(m0, (int)sizeof m0, 0x16) == -1, "W873: Index wie das Spiel (FF ist ein Eintrag, Ende FE)");
    lwp_parse_line("0 A 00 0E FF 11 03 FF FF", &e);
    CHECK(lwp_build(&e, &v0, idx, &t, why, 96) == 1 && idx[0] == 0 && idx[1] == 2 && idx[2] == 5 && idx[3] == 1 &&
              idx[4] == 0 && idx[5] == 2 && t == 2, "W873: Vitzh TYPE A gebaut (Indizes, ohne Tank)");
    memset(blk, 0xAB, sizeof blk);
    lwp_store(blk, 1, idx, t);
    CHECK(blk[24] == 0 && blk[26] == 2 && blk[28] == 5 && blk[30] == 1 && blk[34] == 2 && blk[24 + 20] == 2 &&
              blk[24 + 21] == 0 && blk[24 + 12] == 0xAB && blk[24 + 16] == 0xAB && blk[0] == 0xAB && blk[48] == 0xAB,
          "W873: nur Felder 0..5 und Tank im Satz B geschrieben (Optionen, andere Saetze unveraendert)");
    lwp_parse_line("0 C 10 10 FF 11 11 03 00", &e);
    CHECK(lwp_build(&e, &v0, idx, &t, why, 96) == 1 && idx[0] == 4 && idx[1] == 4 && t == 1,
          "W873: doppelte Waffe erlaubt (wie die Ausruestung), Tank 0 = Index 1");
    lwp_parse_line("11 A 05 FF FF 18 19 FF 01", &e);
    CHECK(lwp_build(&e, &v11, idx, &t, why, 96) == 1 && idx[3] == 2 && idx[4] == 3,
          "W873: feste Werkswaffen (gefiltert) im festen Slot angenommen");
    lwp_parse_line("11 A 05 FF FF 03 19 FF 01", &e);
    CHECK(lwp_build(&e, &v11, idx, &t, why, 96) == 0 && strstr(why, "fest") != NULL, "W873: fester Slot mit anderer Waffe abgelehnt");
    lwp_parse_line("11 A 05 FF FF 18 19 18 01", &e);
    CHECK(lwp_build(&e, &v11, idx, &t, why, 96) == 0 && strstr(why, "nicht waehlbar") != NULL,
          "W873: gefilterte Waffe im freien Slot abgelehnt");
    lwp_parse_line("0 C 00 FF FF FF 11 03 00", &e);
    CHECK(lwp_build(&e, &v0, idx, &t, why, 96) == 0 && strstr(why, "N1 leer") != NULL,
          "W873: Nebenslot 1 leer abgelehnt (Earthshaker C der Tabelle)");
    lwp_parse_line("0 A 05 FF FF 03 FF FF FF", &e);
    CHECK(lwp_build(&e, &v0, idx, &t, why, 96) == 0 && strstr(why, "nicht in der Liste") != NULL,
          "W873: Waffe ausserhalb der VT-Liste abgelehnt");
    lwp_parse_line("0 A 00 FF FF 03 FF FF 01", &e);
    CHECK(lwp_build(&e, &v3, idx, &t, why, 96) == 0 && strstr(why, "Tank") != NULL, "W873: 2 Tanks am VT mit Tankliste 00 FF abgelehnt");
    { /* Nachtrag (Launcher "Jetzt uebernehmen"): eingebaute VT-Tabellen (loc_wpreset_vt.h) und Datei-Kern */
        static uint8_t f[LWPF_SIZE], g[LWPF_SIZE];
        lwp_vt r0, r11;
        lwp_entry ee[2];
        int st, bd, ch, k, diff = 0;
        const uint32_t sz = LWPF_SIZE;
        lwp_vt w0 = v0, w11 = v11;
        static const uint8_t fac0[6] = { 0x00, 0x0F, 0xFF, 0x03, 0xFF, 0xFF }, fac11[6] = { 0x03, 0xFF, 0xFF, 0x18, 0x19, 0xFF };
        memcpy(w0.factory, fac0, 6); /* Werks-Ausruestung (vt_listen.txt) */
        memcpy(w11.factory, fac11, 6);
        CHECK(lwp_vt_from_rom(0, &r0) && lwp_vt_same(&r0, &w0) && lwp_vt_from_rom(11, &r11) && lwp_vt_same(&r11, &w11) &&
                  !lwp_vt_from_rom(4, &r0) && !lwp_vt_from_rom(32, &r0) && !lwp_vt_from_rom(35, &r0),
              "W873: eingebaute VT-Tabellen = Spiel (Vitzh, Prominence M2), VT 4/32 ohne Listen");
        memset(f, 0x5C, sizeof f);
        memset(f, 0, LWPF_HDR);
        memcpy(f, &sz, 4);
        CHECK(lwpf_check(f, LWPF_SIZE) == LWPF_OK && lwpf_check(f, LWPF_SIZE - 1) == LWPF_E_SIZE,
              "W873: Dateikopf (Groesse, Null-Signatur)");
        f[20] = 1;
        CHECK(lwpf_check(f, LWPF_SIZE) == LWPF_E_SIG, "W873: fremde Signatur nicht angefasst");
        f[20] = 0;
        f[0] ^= 1;
        CHECK(lwpf_check(f, LWPF_SIZE) == LWPF_E_HDR, "W873: falsches Groessenfeld");
        f[0] ^= 1;
        memcpy(g, f, sizeof g);
        lwp_parse_line("0 B 10 FF FF 11 FF FF FF", &ee[0]);
        lwp_parse_line("0 C 00 FF FF FF 11 03 00", &ee[1]); /* ungueltig: N1 leer */
        lwpf_apply(f, ee, 2, NULL, &st, &bd, &ch);
        for (k = 0; k < (int)LWPF_SIZE; k++) diff += f[k] != g[k];
        CHECKF(st == 1 && bd == 1 && ch == 1 && diff == 14 && f[LWPF_HDR + LWP_OFF + 24] == 4 &&
                   f[LWPF_HDR + LWP_OFF + 24 + 20] == 2 &&
                   memcmp(f + LWPF_HDR + LWP_OFF + 48, g + LWPF_HDR + LWP_OFF + 48, 24) == 0,
               "W873: Datei-Kern schreibt nur TYPE B (7 Felder = 14 Byte), ungueltiger TYPE C bleibt (st %d bd %d ch %d diff %d)",
               st, bd, ch, diff);
        lwpf_apply(f, ee, 2, NULL, &st, &bd, &ch);
        CHECK(st == 1 && ch == 0, "W873: zweites Anwenden aendert nichts");
        CHECK(lwpf_fnv((const uint8_t *)"a", 1) == 0xAF63DC4C8601EC8CULL, "W873: FNV-1a 64 Vektor");
    }
    printf("W873 loc_wpreset: %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* W879 (#263): die Community-Tabelle aus dem Repo (poc-native/data/, Zeerust_, mit Erlaubnis) mit dem Parser des
 * Clients lesen und jeden Satz mit der Regel gegen die eingebauten VT-Tabellen bauen: 93 Saetze (W895: v2-Vorlage;
 * W889 hatte 91 ohne Earthshaker C und Siegeszug C), alle gueltig, kein Satz doppelt, Kommentarkopf mit Nennung, Zeilen
 * kuerzer als der Puffer (256). */
static void w879_table_tests(void)
{
    int n0 = s_n, k0 = s_ok, ne = 0, bad = 0, valid = 0, dup = 0, longl = 0, es_c = 0, sz_c = 0, first = 1, credit = 0;
    unsigned char seen[32][3];
    char line[256];
    FILE *f = NULL;
    memset(seen, 0, sizeof seen);
    if (fopen_s(&f, SB_DATA_DIR "/loc_loadouts_community.txt", "rb") != 0 || !f) {
        CHECK(0, "W879: Tabelle " SB_DATA_DIR "/loc_loadouts_community.txt lesbar");
        return;
    }
    while (fgets(line, sizeof line, f)) {
        lwp_entry e;
        lwp_vt v;
        uint16_t idx[6], t;
        const size_t len = strlen(line);
        const int r = lwp_parse_line(line, &e);
        if (len + 1 >= sizeof line && line[len - 1] != '\n') longl++;
        if (first) credit = strncmp(line, "# Community default loadouts by Zeerust_ - used with permission.", 64) == 0;
        first = 0;
        if (r < 0) bad++;
        if (r <= 0) continue;
        ne++;
        if (seen[e.vt][e.type]++) dup++;
        if (e.vt == 29 && e.type == 2) es_c++;
        if (e.vt == 25 && e.type == 2) sz_c++;
        if (lwp_vt_from_rom(e.vt, &v) && lwp_build(&e, &v, idx, &t, NULL, 0)) valid++;
    }
    fclose(f);
    /* W895 (v2-Vorlage, 15.12.): 93 Saetze = je VT TYPE A/B/C, Earthshaker C und Siegeszug C jetzt gueltig enthalten */
    CHECKF(ne == 93 && bad == 0 && valid == 93, "W895: Repo-Tabelle 93 Saetze, alle gueltig (%d, %d Zeilen ungueltig, %d gueltig)",
           ne, bad, valid);
    CHECKF(dup == 0 && es_c == 1 && sz_c == 1, "W895: kein Satz doppelt (%d), Earthshaker C (%d) und Siegeszug C (%d) je einmal",
           dup, es_c, sz_c);
    CHECK(credit && longl == 0, "W879: Kopfzeile mit Nennung, keine Zeile laenger als der Puffer");
    printf("W879 Repo-Tabelle: %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* W752 LOC-CRASH-67C55 (loc_wsel_rule.h): Waffenwahl der Ausruestung FUN_00067B70 - Auswahlliste (20 Byte, gefiltert)
 * und Suche der Slot-Waffe nur im Puffer. Daten synthetisch nach dem Muster der VT-Listen (0xFF leer, Ende 0xFE). */
static void w752_wsel_tests(void)
{
    int n0 = s_n, k0 = s_ok, i, n, bitgleich = 1;
    uint8_t filt[256], buf[LOC_WSEL_BUF], mem[64], longl[24];
    static const uint8_t list[] = { 0x03, 0x05, 0x18, 0x19, 0xFF, 0xFE }; /* Neben, Werkswaffen 0x18/0x19 gefiltert */
    memset(filt, 0, sizeof filt);
    filt[0x18] = filt[0x19] = 1;
    n = loc_wsel_build(list, (int)sizeof list, filt, buf);
    CHECKF(n == 4 && buf[0] == 0x03 && buf[1] == 0x05 && buf[2] == 0xFF && buf[3] == 0xFE && buf[4] == 0 && buf[19] == 0,
           "W752: Liste wie das Spiel gefiltert (%d: %02X %02X %02X %02X, Rest 0)", n, buf[0], buf[1], buf[2], buf[3]);
    for (i = 0; i < n; i++)
        if (loc_wsel_find(buf, buf[i]) != loc_wsel_orig_scan(buf, LOC_WSEL_BUF, buf[i])) bitgleich = 0;
    CHECK(bitgleich && loc_wsel_find(buf, 0x05) == 1 && loc_wsel_find(buf, 0x03) == 0,
          "W752: Waffe in der Liste -> Index wie das Original (bitgleich)");
    CHECK(loc_wsel_find(buf, 0x00) == 4 && loc_wsel_orig_scan(buf, LOC_WSEL_BUF, 0x00) == 4,
          "W752: Waffe 0 ausserhalb der Liste trifft wie das Original die Nullen im Puffer");
    CHECK(loc_wsel_find(buf, 0x18) == -1 && loc_wsel_find(buf, 0x19) == -1,
          "W752: gefilterte Werkswaffe (fester Slot) -> nicht gefunden, kein Lesen hinter dem Puffer");
    /* Gegenprobe Original: Stapel hinter dem Puffer ohne das Byte -> laeuft bis zum Ende; mit Byte -> zufaelliger Treffer */
    memset(mem, 0x11, sizeof mem);
    memcpy(mem, buf, LOC_WSEL_BUF);
    CHECK(loc_wsel_orig_scan(mem, (int)sizeof mem, 0x18) == -1, "W752: Original ohne Treffer bis zum Stapelende (Absturz 0x67C55)");
    mem[37] = 0x18;
    CHECKF(loc_wsel_orig_scan(mem, (int)sizeof mem, 0x18) == 37 && loc_wsel_find(mem, 0x18) == -1,
           "W752: Original trifft ein fremdes Byte 18 hinter dem Puffer (Xbox), Schutz nicht (%d)",
           loc_wsel_orig_scan(mem, (int)sizeof mem, 0x18));
    /* 0xFF/0xFE werden nie gefiltert (FUN_000CFC10 gibt dafuer 0) */
    filt[0xFF] = filt[0xFE] = 1;
    n = loc_wsel_build(list, (int)sizeof list, filt, buf);
    CHECKF(n == 4 && buf[2] == 0xFF && buf[3] == 0xFE, "W752: 0xFF/0xFE bleiben in der Liste (%d)", n);
    /* Puffergrenzen: 19 Waffen + Ende passen genau, 20 + Ende nicht; ohne Endezeichen -> ungueltig */
    for (i = 0; i < 24; i++) longl[i] = (uint8_t)(0x20 + i);
    longl[19] = 0xFE;
    memset(filt, 0, sizeof filt);
    n = loc_wsel_build(longl, 24, filt, buf);
    CHECKF(n == LOC_WSEL_BUF && buf[19] == 0xFE && loc_wsel_find(buf, 0x32) == 18 && loc_wsel_find(buf, 0x40) == -1,
           "W752: volle Liste (20 Byte) -> letzte Waffe gefunden, fremde nicht (%d)", n);
    longl[19] = 0x33;
    longl[20] = 0xFE;
    CHECK(loc_wsel_build(longl, 24, filt, buf) == -1, "W752: Liste laenger als der Puffer -> ungueltig");
    CHECK(loc_wsel_build(list, 4, filt, buf) == -1, "W752: Liste ohne Endezeichen -> ungueltig");
    printf("W752 loc_wsel: %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* Sicherheitspruefung 13.12.2026, N2/B1 (loc_bindack_rule.h, zu W856): BIND_ACK ist ohne MAC. Jedes BIND2 oeffnet ein
 * Fenster von 3 s; alle BIND_ACK darin werden gesammelt und erst am Fensterende ausgewertet: eindeutig (eine Zuordnung,
 * hoechstens 8) -> gebunden, uebernommen, bei Wechsel Neu-Durchstich mit neuem Budget; widerspruechlich -> nichts
 * uebernommen, gezaehlt, nennt es eine andere Zuordnung, Neu-Durchstich ohne neues Budget (keine Dauerunterdrueckung).
 * Hoechstens ein Neu-Durchstich je 10 s. Synthetische Muster wie im Client: BIND2 alle bind_ms, Treffpunkt antwortet nach
 * 50 ms mit der echten Zuordnung, Angreifer alle 10 ms mit einer festen oder wechselnden falschen. */
typedef struct n2_sim {
    int punch, reset, bound_at, conflicts, gap_ok, first;
    double last_punch, first_punch_after_change;
} n2_sim;

/* real(t): echte Zuordnung zur Zeit t (Port), fake: 0 = kein Angreifer, 1 = feste falsche (fake_port), 2 = wechselnde.
 * change_at: ab hier ist die echte Zuordnung real_port + 1. */
static n2_sim n2_run(double bind_ms, double secs, int fake, uint16_t fake_port, double fake_from, double fake_to,
                     double change_at, int real_lost)
{
    n2_sim s;
    loc_bindack b;
    double t, sent = -1.0;
    uint32_t ip = 0x0100007Fu;
    uint16_t real_port = 40000;
    int bound = 0, r = 0;
    uint16_t roll = 1;
    memset(&s, 0, sizeof s);
    memset(&b, 0, sizeof b);
    s.gap_ok = 1;
    s.bound_at = -1;
    s.last_punch = -1e9;
    s.first_punch_after_change = -1.0;
    for (t = 0.0; t <= secs * 1000.0; t += 10.0) {
        uint16_t now_real = (uint16_t)(t >= change_at ? real_port + 1 : real_port);
        r = 0;
        if (fmod(t, bound ? 15000.0 : bind_ms) == 0.0) {
            r |= loc_ba_sent(&b, t);
            sent = t;
        }
        if (sent >= 0.0 && t == sent + 50.0 && !real_lost) loc_ba_ack(&b, t, ip, now_real);
        if (fake && t >= fake_from && t < fake_to)
            loc_ba_ack(&b, t, ip, fake == 1 ? fake_port : (uint16_t)(50000 + roll++));
        r |= loc_ba_tick(&b, t);
        if ((r & LOC_BA_R_BOUND) && !bound) {
            bound = 1;
            s.bound_at = (int)t;
        }
        if (r & LOC_BA_R_FIRST) s.first++;
        if (r & LOC_BA_R_CONFLICT) s.conflicts++;
        if (r & LOC_BA_R_PUNCH) {
            if (t - s.last_punch < LOC_BA_REMAP_MS) s.gap_ok = 0;
            s.last_punch = t;
            s.punch++;
            if (r & LOC_BA_R_RESET) s.reset++;
            if (t >= change_at && s.first_punch_after_change < 0.0) s.first_punch_after_change = t;
        }
    }
    return s;
}

static void n2_bindack_tests(void)
{
    int n0 = s_n, k0 = s_ok, r, i;
    double t;
    n2_sim s;
    loc_bindack b;
    memset(&b, 0, sizeof b);
    /* Ohne eigenes BIND2: verworfen. */
    CHECK(!loc_ba_ack(&b, 500.0, 1, 1) && b.drop_n == 1, "N2: BIND_ACK ohne BIND2 verworfen");
    /* Eindeutiges Fenster: gebunden, erste Zuordnung; ausgewertet erst am Fensterende. */
    loc_ba_sent(&b, 1000.0);
    CHECK(loc_ba_ack(&b, 1050.0, 7, 4000) && loc_ba_ack(&b, 1060.0, 7, 4000), "N2: BIND_ACK im Fenster gesammelt");
    CHECK(loc_ba_tick(&b, 3999.0) == 0, "N2: vor dem Fensterende keine Auswertung");
    r = loc_ba_tick(&b, 4000.5);
    CHECK(r == (LOC_BA_R_BOUND | LOC_BA_R_FIRST) && b.known, "N2: eindeutiges Fenster -> gebunden, erste Zuordnung");
    CHECK(!loc_ba_ack(&b, 4001.0, 7, 4000), "N2: nach dem Fensterende verworfen");
    loc_ba_sent(&b, 10000.0);
    CHECK(!loc_ba_ack(&b, 13000.5, 7, 4001), "N2: gefaelschtes BIND_ACK nach dem Fenster (3,0005 s) verworfen");
    CHECK(loc_ba_tick(&b, 13001.0) == 0 && b.map_port == 4000, "N2: leeres Fenster aendert nichts");
    /* Eindeutiger Wechsel: Neu-Durchstich mit neuem Budget; Auswertung auch beim naechsten BIND2. */
    loc_ba_sent(&b, 20000.0);
    loc_ba_ack(&b, 20050.0, 7, 4001);
    r = loc_ba_sent(&b, 20300.0);
    CHECK(r == (LOC_BA_R_BOUND | LOC_BA_R_PUNCH | LOC_BA_R_RESET) && b.map_port == 4001,
          "N2: eindeutiger eigener Wechsel -> Neu-Durchstich mit neuem Probenbudget (Auswertung beim naechsten BIND2)");
    /* Widerspruch: nichts uebernommen; nennt es eine andere Zuordnung -> Neu-Durchstich ohne Budget, gedrosselt. */
    loc_ba_ack(&b, 20350.0, 7, 4001);
    loc_ba_ack(&b, 20360.0, 7, 4999);
    r = loc_ba_tick(&b, 23400.0);
    CHECK((r & LOC_BA_R_CONFLICT) && !(r & (LOC_BA_R_BOUND | LOC_BA_R_PUNCH)) && b.map_port == 4001 && b.remap_pending &&
              b.held_n == 1,
          "N2: widerspruechliches Fenster -> nichts uebernommen, Neu-Durchstich vorgemerkt (Drossel 10 s)");
    CHECK(loc_ba_tick(&b, 30299.0) == 0 && loc_ba_tick(&b, 30300.0) == LOC_BA_R_PUNCH && loc_ba_tick(&b, 30400.0) == 0,
          "N2: vorgemerkter Neu-Durchstich genau einmal nach 10 s, ohne neues Budget");
    /* Flut mit der richtigen Zuordnung (mehr als 8): widerspruechlich, aber kein Neu-Durchstich. */
    loc_ba_sent(&b, 40000.0);
    for (i = 0; i < 9; i++) loc_ba_ack(&b, 40010.0 + i, 7, 4001);
    r = loc_ba_tick(&b, 43001.0);
    CHECK(r == LOC_BA_R_CONFLICT, "N2: 9 BIND_ACK mit der richtigen Zuordnung -> Flut, nichts uebernommen, kein Durchstich");

    /* B1: Flut mit immer GLEICHER falscher Zuordnung ab 20 s, echter Wechsel bei 60 s, 180 s lang. */
    s = n2_run(300.0, 180.0, 1, 40000, 20000.0, 1e12, 60000.0, 0);
    CHECKF(s.bound_at >= 0 && s.bound_at < 1000 && s.first == 1, "B1: vor der Flut gebunden (%d ms)", s.bound_at);
    CHECKF(s.first_punch_after_change >= 60000.0 && s.first_punch_after_change <= 60000.0 + 15000.0 + LOC_BA_WIN_MS + 10.0,
           "B1: Flut mit gleicher falscher Zuordnung - echter Wechsel bei 60 s trotzdem erkannt (Neu-Durchstich bei %.0f ms)",
           s.first_punch_after_change);
    CHECKF(s.punch <= 9 && s.gap_ok && s.reset == 0,
           "B1: unter der Flut hoechstens ein Neu-Durchstich je BIND2/10 s, nie neues Budget (%d, Budget %d)", s.punch,
           s.reset);
    CHECKF(s.conflicts >= 10, "B1: Fenster unter der Flut widerspruechlich (%d)", s.conflicts);
    /* Dieselbe Flut endet bei 100 s: das naechste Fenster ist eindeutig, der Wechsel wird uebernommen (Budget neu). */
    s = n2_run(300.0, 180.0, 1, 40000, 20000.0, 100000.0, 60000.0, 0);
    CHECKF(s.reset == 1, "B1: nach der Flut eindeutiges Fenster -> Wechsel uebernommen, einmal neues Budget (%d)", s.reset);
    /* Flut mit der echten (alten) Zuordnung ohne Wechsel: keine Neu-Durchstiche, keine Dauerwirkung. */
    s = n2_run(300.0, 120.0, 1, 40000, 20000.0, 1e12, 1e12, 0);
    CHECKF(s.punch == 0 && s.conflicts >= 6, "B1: Flut mit der richtigen Zuordnung - kein Neu-Durchstich (%d)", s.punch);
    /* Flut vor der Bindung mit wechselnden Zuordnungen: nie gebunden (300-ms-Takt bleibt), nichts uebernommen. */
    s = n2_run(300.0, 60.0, 2, 0, 0.0, 1e12, 1e12, 0);
    CHECKF(s.bound_at < 0 && s.first == 0 && s.punch == 0,
           "B1: Flut vor der Bindung - nie gebunden, keine Zuordnung, kein Durchstich (gebunden %d)", s.bound_at);
    /* Gebunden, Flut mit wechselnden Zuordnungen 120 s: Drossel. */
    s = n2_run(300.0, 140.0, 2, 0, 20000.0, 1e12, 1e12, 0);
    CHECKF(s.punch <= 9 && s.gap_ok && s.reset == 0, "N2: Flut mit wechselnden Zuordnungen - hoechstens einer je 10 s (%d)",
           s.punch);
    /* Echtes BIND_ACK verloren, kein Angreifer: nie gebunden, kein Durchstich. */
    s = n2_run(300.0, 60.0, 0, 0, 0.0, 0.0, 1e12, 1);
    CHECK(s.bound_at < 0 && s.punch == 0, "N2: ohne Antwort nie gebunden, kein Durchstich");
    /* H1 (Gegenpruefung): das Fenster schliesst vor dem echten BIND_ACK (zwei Paar-Ereignisse kurz hintereinander: BIND2
     * bei T und T+100 ms, echtes BIND_ACK erst nach 150 ms) und enthaelt nur eine Faelschung -> eindeutig falsch. */
    {
        loc_bindack h;
        int resets = 0, gap_ok = 1, k = 0;
        double last_reset = -1e9;
        memset(&h, 0, sizeof h);
        loc_ba_sent(&h, 0.0);
        loc_ba_ack(&h, 50.0, 7, 4000);
        CHECK(loc_ba_tick(&h, 3001.0) == (LOC_BA_R_BOUND | LOC_BA_R_FIRST), "H1: gebunden, Zuordnung 4000");
        loc_ba_sent(&h, 100000.0);
        loc_ba_ack(&h, 100010.0, 7, 4999);
        r = loc_ba_sent(&h, 100100.0);
        CHECK(r == (LOC_BA_R_BOUND | LOC_BA_R_PUNCH | LOC_BA_R_RESET) && h.map_port == 4999,
              "H1: eindeutig falsches Fenster wirkt wie ein Wechsel: ein Neu-Durchstich, ein neues Budget");
        loc_ba_ack(&h, 100150.0, 7, 4000);
        loc_ba_ack(&h, 100250.0, 7, 4000);
        r = loc_ba_tick(&h, 103101.0);
        CHECK(r == LOC_BA_R_BOUND && h.map_port == 4000 && h.revert_n == 1 && !h.remap_pending,
              "H1: Folgefenster korrigiert (Zuordnung zurueck, kein weiterer Durchstich, kein weiteres Budget)");
        CHECK(loc_ba_tick(&h, 110200.0) == 0, "H1: nach der Drossel nichts nachgeholt");
        /* Wiederholt alle 2 s, 120 s lang, jedes Mal eine andere Faelschung. */
        for (t = 200000.0; t <= 320000.0; t += 10.0) {
            double ph = fmod(t - 200000.0, 2000.0);
            r = 0;
            if (ph == 0.0 || ph == 100.0) r |= loc_ba_sent(&h, t);
            if (ph == 10.0) loc_ba_ack(&h, t, 7, (uint16_t)(5000 + k++));
            if (ph == 150.0 || ph == 250.0) loc_ba_ack(&h, t, 7, 4000);
            r |= loc_ba_tick(&h, t);
            if ((r & LOC_BA_R_RESET) != 0) {
                if (t - last_reset < LOC_BA_REMAP_MS) gap_ok = 0;
                last_reset = t;
                resets++;
            }
        }
        CHECKF(resets >= 1 && resets <= 13 && gap_ok && h.map_port == 4000,
               "H1: wiederholt 120 s - hoechstens ein neues Budget je 10 s (%d), Zuordnung am Ende korrigiert", resets);
    }
    /* Info: eindeutiges Fenster mit der bekannten Zuordnung verwirft einen nur aus Widerspruch vorgemerkten
     * Neu-Durchstich; neue Steuerverbindung verwirft Fenster und Vormerkung, die Zuordnung bleibt. */
    {
        loc_bindack v;
        memset(&v, 0, sizeof v);
        loc_ba_sent(&v, 0.0);
        loc_ba_ack(&v, 50.0, 7, 4000);
        loc_ba_tick(&v, 3001.0);
        v.remapped = 1;
        v.remap_last = 5000.0; /* Drossel laeuft */
        loc_ba_sent(&v, 6000.0);
        loc_ba_ack(&v, 6010.0, 7, 4000);
        loc_ba_ack(&v, 6020.0, 7, 4888);
        CHECK(loc_ba_tick(&v, 9001.0) == LOC_BA_R_CONFLICT && v.remap_pending, "Info: Widerspruch vorgemerkt");
        loc_ba_sent(&v, 9100.0);
        loc_ba_ack(&v, 9150.0, 7, 4000);
        CHECK(loc_ba_tick(&v, 12101.0) == LOC_BA_R_BOUND && !v.remap_pending && loc_ba_tick(&v, 20000.0) == 0,
              "Info: bekannte Zuordnung bestaetigt -> Vormerkung verworfen");
        loc_ba_sent(&v, 30000.0);
        loc_ba_ack(&v, 30010.0, 7, 4777);
        loc_ba_session(&v);
        CHECK(!v.open && v.n == 0 && v.known && v.map_port == 4000 && loc_ba_tick(&v, 40000.0) == 0,
              "Info: neue Steuerverbindung verwirft das offene Fenster, Zuordnung bleibt");
    }
    {
        loc_bindack c;
        int lines = 0;
        memset(&c, 0, sizeof c);
        for (t = 0.0; t <= 600000.0; t += 10.0) {
            loc_ba_ack(&c, t, 1, 1); /* nur Flut, kein BIND2 */
            if (loc_ba_drop_log_due(&c, t)) {
                lines++;
                c.drop_n = 0;
            }
        }
        CHECKF(lines <= 10, "N2: Flut 10 min - hoechstens eine Sammelzeile je Minute (%d)", lines);
    }
    printf("N2/B1 BIND_ACK-Fenster/Drossel: %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* W854 ISSUE-252 (loc_gnd_rule.h): Einsink-Wirkung FUN_00014640 - Bodenpolygon des Spielers (VT+0x740) nur in der
 * Objekttabelle pruefen. Tabelle synthetisch am Ende einer Seite, dahinter eine Seite ohne Zugriff (Speicherlage der
 * Nutzerabstuerze): Index ausserhalb darf nicht lesen. Mit SB_LOC_XBE gegen den Spielcode (Patch-Bytes, eigene
 * Pruefung des Spiels an 0xB75CC, Wirkung Typ 15 an Modell 0x458). */
static void w854_gnd_tests(void)
{
    int n0 = s_n, k0 = s_ok, i, bitgleich = 1, outside0 = 1;
    const uint32_t count = 40;
    uint8_t *blk, *tab;
    DWORD old;
    char path[512];
    size_t pl = 0;
    CHECK(loc_gnd_in_table(0, count) && loc_gnd_in_table((int16_t)(count - 1), count) &&
              !loc_gnd_in_table((int16_t)count, count),
          "W854: Index 0..Anzahl-1 in der Tabelle, Anzahl nicht");
    CHECK(!loc_gnd_in_table(LOC_GND_NONE, count) && !loc_gnd_in_table(LOC_GND_NONE, 0x7FFF) &&
              loc_gnd_in_table(0x7FFE, 0x7FFF),
          "W854: 0x7FFF (kein Bodenpolygon) nie in der Tabelle (hoechstens 0x7FFF Eintraege per movsx)");
    CHECK(!loc_gnd_in_table(-1, count) && !loc_gnd_in_table(-32768, count) && !loc_gnd_in_table(0, 0),
          "W854: negative Indizes und leere Tabelle -> ausserhalb");
    blk = (uint8_t *)VirtualAlloc(NULL, 0x3000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    CHECK(blk != NULL, "W854: Testspeicher");
    if (!blk) return;
    tab = blk + 0x2000 - count * LOC_GND_STRIDE; /* Tabelle endet genau an der Seite ohne Zugriff */
    for (i = 0; i < (int)count; i++) {
        uint16_t m = (uint16_t)((i % 7) == 3 ? LOC_GND_MODEL : 0x400 + i);
        memset(tab + i * LOC_GND_STRIDE, 0xA5, LOC_GND_STRIDE);
        tab[i * LOC_GND_STRIDE + 2] = (uint8_t)m;
        tab[i * LOC_GND_STRIDE + 3] = (uint8_t)(m >> 8);
    }
    VirtualProtect(blk + 0x2000, 0x1000, PAGE_NOACCESS, &old);
    for (i = 0; i < (int)count; i++) { /* Original: cmp word [Tabelle + i*0x60 + 2], 0x458 */
        uint16_t w;
        memcpy(&w, tab + i * LOC_GND_STRIDE + 2, 2);
        if (loc_gnd_is_458(tab, count, (int16_t)i) != (w == LOC_GND_MODEL)) bitgleich = 0;
    }
    CHECK(bitgleich && loc_gnd_is_458(tab, count, 3) && !loc_gnd_is_458(tab, count, 4),
          "W854: Index in der Tabelle -> Ergebnis wie das Original (bitgleich, 6 Objekte 0x458 von 40)");
    {
        static const int16_t k_out[] = { 40, 41, 42, 170, 0x7FFE, LOC_GND_NONE, -1, -2, -32768 };
        for (i = 0; i < (int)(sizeof k_out / sizeof k_out[0]); i++)
            if (loc_gnd_is_458(tab, count, k_out[i])) outside0 = 0;
    }
    CHECK(outside0, "W854: Index ausserhalb (Anzahl, 0x7FFF, negativ) -> 'nicht 0x458', ohne Zugriff hinter die Tabelle");
    VirtualFree(blk, 0, MEM_RELEASE);
    if (getenv_s(&pl, path, sizeof path, "SB_LOC_XBE") || pl == 0) {
        printf("  W854 gegen loc.xbe: uebersprungen (SB_LOC_XBE nicht gesetzt)\n");
    } else {
        /* W885 LOC-XBE-CLEAN: erwarteter Spielcode nur als SHA-256 (w824_xbe_sha)
         * 0x146C1 (LOC_GND_SITE_SHA): movsx eax,word [edx]; mov ebp,[0x2F70AC]; lea eax,[eax+eax*2]; shl eax,5;
         *         cmp word [eax+ebp+2],0x458; je +0xD
         * 0xB75CC: mov ax,[esi+0x740]; cmp ax,0x7FFF (das Spiel prueft dasselbe Feld selbst)
         * 0x146A8: mov edx,0x5C5810 (VT-Feld 0x5C50D0 + 0x740) */
        static const char k_own_sha[] = "2d975f412efa687fb601d393b1684eedeef199bf56f2f01136bacea304b209ad";
        static const char k_vt_sha[] = "ba7cebb73f0e8f5d3c8cecdeb40b2e75b2ca99fcc7fe3785641e708d99bccf6c";
        FILE *f = NULL;
        uint8_t *x = NULL;
        uint32_t w[5], h = 0;
        size_t n = 0;
        if (fopen_s(&f, path, "rb") == 0 && f) {
            fseek(f, 0, SEEK_END);
            n = (size_t)ftell(f);
            fseek(f, 0, SEEK_SET);
            x = (uint8_t *)malloc(n ? n : 1);
            if (x && fread(x, 1, n, f) != n) n = 0;
            fclose(f);
        }
        CHECK(x && n >= 0x1000, "W854: loc.xbe lesbar");
        if (x && n >= 0x1000) {
            CHECK(w824_xbe_sha(x, n, LOC_GND_SITE, 24, LOC_GND_SITE_SHA),
                  "W854 loc.xbe: Pruefung 0x146C1 (24 Byte) wie im Patch erwartet");
            CHECK(w824_xbe_sha(x, n, 0x146A8u, 5, k_vt_sha), "W854 loc.xbe: Schleife liest VT+0x740 (0x5C5810, Schritt 0xAE8)");
            CHECK(w824_xbe_sha(x, n, 0xB75CCu, 11, k_own_sha),
                  "W854 loc.xbe: Fahrzeug-Update 0xB75CC prueft VT+0x740 selbst auf 0x7FFF");
            CHECKF(w824_xbe_read(x, n, 0x22B718u, w, 20) && w[0] == LOC_GND_MODEL && w[4] == 15 &&
                       w824_xbe_read(x, n, 0x22D5C8u + 15u * 4u, &h, 4) && h == 0x14640u,
                   "W854 loc.xbe: Modell 0x458 -> Wirkung Typ 15 -> FUN_00014640 (Modell 0x%X, Typ %u, 0x%X)", w[0], w[4], h);
        }
        free(x);
    }
    printf("W854 loc_gnd: %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* W724 LOC-GUARDPAGE (loc_ray_rule.h): Ignorier-Index des Kollisionsstrahls, eigene Strahl-Koordinaten, Bericht bei
 * Schutzseiten-Verletzung. */
static float w724_bits(uint32_t u)
{
    float f;
    memcpy(&f, &u, sizeof f);
    return f;
}
static void w724_ray_tests(void)
{
    int n0 = s_n, k0 = s_ok;
    float p[3] = { 140000.0f, 500.0f, 140000.0f };
    /* Index: genau [0x30675C] Eintraege, vorzeichenlos (0x7FFF "kein Objekt", Festwert 0x1000, -1) */
    CHECK(loc_ray_ign_in_table(0, 600), "W724: Index 0 in der Tabelle");
    CHECK(loc_ray_ign_in_table(599, 600), "W724: letzter Eintrag in der Tabelle");
    CHECK(!loc_ray_ign_in_table(600, 600), "W724: Index = Anzahl ausserhalb");
    CHECK(!loc_ray_ign_in_table(0x7FFFu, 600), "W724: 0x7FFF (kein Objekt) ausserhalb");
    CHECK(!loc_ray_ign_in_table(0x1000u, 600), "W724: Festwert 0x1000 ausserhalb bei 600 Eintraegen");
    CHECK(loc_ray_ign_in_table(0x1000u, 0x1001u), "W724: 0x1000 in einer grossen Tabelle");
    CHECK(!loc_ray_ign_in_table(0xFFFFFFFFu, 600), "W724: -1 ausserhalb (vorzeichenlos)");
    CHECK(!loc_ray_ign_in_table(0x80000000u, 0x7FFFFFFFu), "W724: negativ ausserhalb");
    CHECK(!loc_ray_ign_in_table(0, 0), "W724: leere Tabelle -> nichts in der Tabelle");
    /* Koordinaten */
    CHECK(loc_ray_point_ok(p), "W724: Kartenpunkt gueltig");
    CHECK(loc_ray_coord_ok(0.0f) && loc_ray_coord_ok(-0.0f), "W724: 0 gueltig");
    CHECK(loc_ray_coord_ok(LOC_RAY_COORD_MAX) && loc_ray_coord_ok(-LOC_RAY_COORD_MAX), "W724: Grenze gueltig");
    CHECK(!loc_ray_coord_ok(1.0e9f) && !loc_ray_coord_ok(-2.0e13f), "W724: zu gross ungueltig (ftol-Ueberlauf)");
    CHECK(!loc_ray_coord_ok(w724_bits(0x7FC00000u)) && !loc_ray_coord_ok(w724_bits(0xFFC00001u)), "W724: NaN ungueltig");
    CHECK(!loc_ray_coord_ok(w724_bits(0x7F800000u)) && !loc_ray_coord_ok(w724_bits(0xFF800000u)), "W724: Inf ungueltig");
    CHECK(loc_ray_coord_ok(w724_bits(0x00000001u)), "W724: Denormal gueltig");
    p[1] = w724_bits(0x7FC00000u);
    CHECK(!loc_ray_point_ok(p), "W724: Punkt mit NaN in y ungueltig");
    CHECK(!loc_ray_point_ok(NULL), "W724: kein Punkt ungueltig");
    /* Bericht bei 0x80000001: Stapel 0x00A00000..0x00B00000; letzter Wert = Stelle liegt in einem DLL-Abbild */
    CHECK(loc_ray_guard_page_report(0x05400008u, 0x00A00000u, 0x00B00000u, 0x00094CA5u, 0),
          "W724: Spielcode (0x94CA5) liest fremde Schutzseite -> Bericht");
    CHECK(loc_ray_guard_page_report(0x05400008u, 0x00A00000u, 0x00B00000u, 0x00094CA5u, 1),
          "W724: Gastbereich zaehlt auch, wenn als Abbild gemeldet");
    CHECK(!loc_ray_guard_page_report(0x00A3F000u, 0x00A00000u, 0x00B00000u, 0x00094CA5u, 0),
          "W724: eigener Stapel (Wachstum) -> kein Bericht");
    CHECK(!loc_ray_guard_page_report(0x00AFFFFFu, 0x00A00000u, 0x00B00000u, 0x00012345u, 0),
          "W724: letztes Byte des eigenen Stapels -> kein Bericht");
    CHECK(loc_ray_guard_page_report(0x00B00000u, 0x00A00000u, 0x00B00000u, 0x00012345u, 0),
          "W724: erstes Byte ueber dem Stapel -> Bericht");
    CHECK(!loc_ray_guard_page_report(0x05400008u, 0x00A00000u, 0x00B00000u, 0x30012345u, 1),
          "W724: eigene DLL (eigenes __try) -> kein Bericht");
    CHECK(!loc_ray_guard_page_report(0x05400008u, 0x00A00000u, 0x00B00000u, 0x77001234u, 1),
          "W724: System-DLL (z. B. IsBadWritePtr mit eigenem __try) -> kein Bericht");
    CHECK(loc_ray_guard_page_report(0x05400008u, 0x00A00000u, 0x00B00000u, 0x053E0000u, 0),
          "W724: Code im privaten Speicher (kein Abbild) -> Bericht");
    CHECK(!loc_ray_guard_page_report(0x05400008u, 0x00A00000u, 0x00B00000u, 0x02810000u, 1),
          "W724: erste Adresse hinter dem Gastbereich (Abbild) -> kein Bericht");
    printf("W724 loc_ray: %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* W357 LOC-PAUSE-NET (sb_pausenet.h): Netzspiel-Erkennung und Regel "Overlays halten den Takt nicht an". */
static void pause_net_tests(void)
{
    sb_pn_live_t s;
    int w, n0 = s_n, k0 = s_ok;
    memset(&s, 0, sizeof s);
    /* Netz aus / erster Zaehlerstand ist nur Bezug */
    CHECK(sb_pn_live_step(&s, 1000, 50, 0, 0, 1, 0) == 0, "W357: Netz aus -> kein Mitspieler");
    CHECK(sb_pn_live_step(&s, 1000, 50, 0, 0, 1, 1) == 0, "W357: erster rx-Stand ist kein Lebenszeichen");
    CHECK(sb_pn_live_step(&s, 1500, 50, 0, 0, 1, 1) == 0, "W357: rx unveraendert -> allein");
    CHECK(sb_pn_live_step(&s, 1800, 52, 0, 0, 0, 1) == 0, "W357: Empfang ohne Spiel-Strom (allein) -> kein Mitspieler");
    CHECK(sb_pn_live_step(&s, 2000, 51, 0, 0, 1, 1) == 1, "W357: Empfang -> verbunden");
    CHECK(sb_pn_live_step(&s, 2000 + SB_PN_HOLD_MS - 1, 51, 0, 0, 1, 1) == 1, "W357: innerhalb der Haltezeit verbunden");
    CHECK(sb_pn_live_step(&s, 2000 + SB_PN_HOLD_MS + 1, 51, 0, 0, 1, 1) == 0, "W357: nach der Haltezeit allein");
    CHECK(sb_pn_live_step(&s, 9000, 51, 1, 0, 1, 1) == 1, "W357: Transport-Verbindung -> verbunden");
    CHECK(sb_pn_live_step(&s, 9000, 51, 0, 8500 | 1, 1, 1) == 1, "W357: eigener Lockstep-Rahmen -> verbunden");
    CHECK(sb_pn_live_step(&s, 0xFFFFFF00u, 51, 0, (long)0xFFFFFE00u, 1, 1) == 1, "W357: GetTickCount-Ueberlauf");
    CHECK(sb_pn_live_step(&s, 100, 51, 0, (long)0xFFFFFF00u, 1, 1) == 1, "W357: Lockstep ueber den Ueberlauf");
    CHECK(sb_pn_live_step(&s, 20000, 51, 0, 20001, 1, 1) == 1, "W357: Lockstep-Stempel |1 (1 ms voraus)");
    CHECK(sb_pn_live_step(&s, 100, 51, 0, 0, 1, 0) == 0 && !s.seen, "W357: Netz aus setzt zurueck");
    /* Schalter */
    CHECK(sb_pn_net(0, 1, 1, 1) == 0, "W357: pause_net=0 -> immer wie bisher");
    CHECK(sb_pn_net(1, 1, 1, 0) == 1, "W357: pause_net=1, LoC + Mitspieler -> Netzspiel");
    CHECK(sb_pn_net(1, 0, 1, 1) == 0, "W357: pause_net=1, SB -> kein Netzspiel");
    CHECK(sb_pn_net(1, 1, 0, 0) == 0, "W357/W711: pause_net=1, LoC-Menue allein -> kein Netzspiel");
    CHECK(sb_pn_net(2, 0, 0, 0) == 1, "W357: pause_net=2 (TEST) -> Netzspiel");
    /* W711 BOT-UX: eine LoC-Mission haelt nie an - allein (Solo), allein mit Bots (LAN/Solo), online */
    CHECK(sb_pn_net(1, 1, 0, 1) == 1, "W711: LoC-Mission allein bzw. nur mit Bots -> Netzspiel");
    CHECK(sb_pn_net(1, 1, 1, 1) == 1, "W711: LoC-Mission mit Mitspielern -> Netzspiel");
    CHECK(sb_pn_net(1, 0, 0, 1) == 0, "W711: SB (Missionsflag ohne LoC) -> unveraendert");
    CHECK(sb_pn_match(0x1ul, 0u) == 1, "W711: Maske nur eigener Platz (Solo) -> Mission");
    CHECK(sb_pn_match(0x3E1ul, 0u) == 1, "W711: Maske eigener Platz + 5 Bots -> Mission");
    CHECK(sb_pn_match(0x201ul, 1u) == 1, "W711: Spielmodus 1 (nicht Replay) -> Mission");
    CHECK(sb_pn_match(0x0ul, 0u) == 0, "W711: Maske leer (Menue/Lobby) -> keine Mission");
    CHECK(sb_pn_match(0x1ul, SB_PN_GMODE_REPLAY) == 0, "W711: Replay-/Demo-Wiedergabe -> keine Mission (eigene Pause)");
    { /* ganze Kette: LoC-Mission allein -> ESC laeuft, Pause-Taste/Foto gesperrt; LoC-Menue allein -> wie bisher */
        int nm = sb_pn_net(1, 1, 0, sb_pn_match(0x1ul, 0u)), nl = sb_pn_net(1, 1, 0, sb_pn_match(0x0ul, 0u));
        CHECK(sb_pn_policy(SB_PN_ESC, nm, 1) == SB_PN_RUN, "W711: Solo-Mission ESC (menu_pause=1) laeuft weiter");
        CHECK(sb_pn_policy(SB_PN_PAUSEKEY, nm, 1) == SB_PN_BLOCK, "W711: Solo-Mission Pause-Taste gesperrt");
        CHECK(sb_pn_policy(SB_PN_PHOTO, nm, 1) == SB_PN_BLOCK, "W711: Solo-Mission Fotomodus gesperrt");
        CHECK(sb_pn_policy(SB_PN_ESC, nl, 1) == SB_PN_PAUSE, "W711: LoC-Menue allein ESC wie bisher");
        CHECK(sb_pn_policy(SB_PN_ESC, sb_pn_net(1, 0, 0, 1), 1) == SB_PN_PAUSE, "W711: SB ESC pausiert (menu_pause)");
    }
    /* Regel ohne Netz: unveraendert (Pause wie bisher, ESC nach menu_pause) */
    CHECK(sb_pn_policy(SB_PN_ESC, 0, 1) == SB_PN_PAUSE, "W357: allein ESC pausiert");
    CHECK(sb_pn_policy(SB_PN_ESC, 0, 0) == SB_PN_RUN, "W357: allein ESC mit menu_pause=0 laeuft");
    for (w = SB_PN_PAUSEKEY; w < SB_PN_N; w++) CHECK(sb_pn_policy(w, 0, 1) == SB_PN_PAUSE, "W357: allein pausiert alles");
    /* Regel im Netzspiel */
    CHECK(sb_pn_policy(SB_PN_ESC, 1, 1) == SB_PN_RUN, "W357: Netz ESC laeuft weiter");
    CHECK(sb_pn_policy(SB_PN_FEEDBACK, 1, 1) == SB_PN_RUN, "W357: Netz F11 laeuft weiter");
    CHECK(sb_pn_policy(SB_PN_WELCOME, 1, 1) == SB_PN_RUN, "W357: Netz Alpha-Hinweis laeuft weiter");
    CHECK(sb_pn_policy(SB_PN_PAUSEKEY, 1, 1) == SB_PN_BLOCK, "W357: Netz Pause-Taste gesperrt");
    CHECK(sb_pn_policy(SB_PN_PHOTO, 1, 1) == SB_PN_BLOCK, "W357: Netz Fotomodus gesperrt");
    CHECK(sb_pn_policy(SB_PN_QSHOT, 1, 1) == SB_PN_ASYNC, "W357: Netz Schnell-Screenshot asynchron");
    for (w = 0; w < SB_PN_N; w++) CHECK(sb_pn_policy(w, 1, 0) != SB_PN_PAUSE, "W357: Netz pausiert nie");
    printf("W357/W711 pause_net: %d/%d OK\n", s_ok - k0, s_n - n0);
}


/* ---------- W420 LOC-CLIPDUMP: Match-Regel (SBRU, loc_rule.c) und Client-Version im Tunnel-HELLO ---------- */
/* Modell der Spielstelle (LoC-XBE, Dekompilat): Schuss FUN_000CD7B0 (Einzelschuss: Pause = WEPDAT+0x2A), Tick
 * FUN_000CA680 (Pause - 1), Nachladen FUN_000CF3C0 (Magazin voll, Magazine - 1, dann FUN_000CF390 = Pause 0; mit Regel
 * entfaellt nur dieser Aufruf). Liefert die Schuesse in n Ticks bei gehaltenem Abzug; Nachladen alle spam Ticks, 0 = erst bei
 * leerem Magazin (normales Spiel), -1 = nie. */
typedef struct { int cd, ammo, mags; } w420_vt;
static int w420_model(int rule, int ticks, int interval, int magsize, int mags, int spam, unsigned *hash)
{
    w420_vt v = {0, magsize, mags};
    int t, shots = 0;
    unsigned h = 2166136261u;
    for (t = 0; t < ticks; t++) {
        if (v.mags > 0 && ((spam > 0 && t % spam == spam - 1) || (spam == 0 && v.ammo == 0))) { /* FUN_000CF3C0 */
            v.ammo = magsize;
            v.mags--;
            if (!(rule & LRU_BIT_CLIPDUMP)) v.cd = 0; /* FUN_000CF390 (Original) */
        }
        if (v.cd <= 0) { /* FUN_000CD7B0 */
            if (v.ammo < 1) v.cd = interval; /* leer: Klick, Pause */
            else {
                v.ammo--;
                v.cd = interval;
                shots++;
            }
        }
        if (v.cd > -1) v.cd--; /* FUN_000CA680 */
        h = (h ^ (unsigned)(v.cd * 131 + v.ammo * 7 + v.mags)) * 16777619u;
    }
    if (hash) *hash = h;
    return shots;
}

/* W668 BOT-NEXT: Bot-Liste des Hosts (SBBT) - Textform, Paket, Empfang, Entscheidung, Zulassen, Gegenprobe */
static void w668_roster_tests(void)
{
    uint8_t b[LBR_PKT_LEN], c[LBR_PKT_LEN];
    lbr_roster r, r2, out;
    lbr_pkt k;
    lbr_t t;
    char tx[LBR_TEXT_MAX];
    int src, i, bad;
    const uint32_t HOST = 0x0A00007Fu, J2 = 0x0B00007Fu, J3 = 0x0C00007Fu;
    lbr_clear(&r, 7u);
    CHECK(lbr_add(&r, LBR_SIDE_ENEMY, LBR_VT_RANDOM, LBR_SK_VETERAN) && lbr_add(&r, LBR_SIDE_ALLY, LBR_VT_GEN3, LBR_SK_ACE) &&
              !lbr_add(&r, 2, 0, 0) && !lbr_add(&r, 0, 4, 0) && !lbr_add(&r, 0, 0, 4) && r.n == 2, /* W691: Staerke 3 = Godlike gueltig */
          "W668: Liste - gueltige Eintraege angefuegt, Seite/VT/Staerke ausserhalb verworfen");
    CHECK(lbr_build_text(&r, tx, sizeof tx) && strcmp(tx, "e1r,a23") == 0, "W668: Textform e1r,a23");
    CHECK(lbr_parse_text("e1r, a23", &r2, 7u) && lbr_equal(&r, &r2) && lbr_hash(&r) == lbr_hash(&r2) && lbr_hash(&r) != 0,
          "W668: Textform zurueck gelesen, gleiche Pruefsumme");
    CHECK(!lbr_parse_text("e1r,", &r2, 7u) && !lbr_parse_text("x1r", &r2, 7u) && !lbr_parse_text("e4r", &r2, 7u) &&
              !lbr_parse_text("e14", &r2, 7u) && !lbr_parse_text("e1rr", &r2, 7u) &&
              !lbr_parse_text("e1r,e1r,e1r,e1r,e1r,e1r,e1r,e1r,e1r,e1r", &r2, 7u) && lbr_parse_text("", &r2, 7u) && r2.n == 0,
          "W668: Textform streng (Komma am Ende, Zeichen, Staerke 4, VT 4, Laenge, mehr als 9); leer = keine Bots");
    { /* W691: 4. Stufe Godlike (Staerke 3) in Textform und SBBT v1/v2 */
        lbr_roster g, g2;
        lbr_pkt kg;
        uint8_t gb[LBR_PKT_MAXLEN];
        int ok = lbr_parse_text("e3r,a3v151", &g, 7u) && g.n == 2 && g.b[0].skill == LBR_SK_GODLIKE && g.b[1].skill == LBR_SK_GODLIKE &&
                 lbr_build_text(&g, tx, sizeof tx) && strcmp(tx, "e3r,a3v151") == 0;
        ok = ok && lbr_build(gb, sizeof gb, 0x2345u, 0, &g) == LBR_PKT_LEN2 && lbr_parse(gb, LBR_PKT_LEN2, &kg) && lbr_equal(&kg.r, &g);
        lbr_clear(&g2, 7u);
        ok = ok && lbr_add(&g2, LBR_SIDE_ENEMY, LBR_VT_GEN2, LBR_SK_GODLIKE) && lbr_build(gb, sizeof gb, 0x2345u, 0, &g2) == LBR_PKT_LEN &&
             gb[16] == (uint8_t)(0u | (2u << 1) | (3u << 3)) && lbr_parse(gb, LBR_PKT_LEN, &kg) && kg.r.b[0].skill == LBR_SK_GODLIKE;
        r2 = g2;
        r2.b[0].skill = LBR_SK_ACE;
        CHECK(ok && lbr_hash(&g2) != lbr_hash(&r2), "W691: Staerke 3 (Godlike) in Textform, SBBT v1 (Bit 3-4 = 3) und v2, eigene Pruefsumme");
    }
    lbr_from_counts(&r2, 3, 1, 2, 9u);
    CHECK(r2.n == 4 && lbr_count_side(&r2, LBR_SIDE_ENEMY) == 3 && r2.b[3].side == LBR_SIDE_ALLY && r2.b[0].skill == 2 &&
              r2.b[1].vt == LBR_VT_RANDOM,
          "W668: Schnellstart-Werte (3 Gegner, 1 Verbuendeter, Ass) -> Liste");
    lbr_from_counts(&r2, 9, 9, 1, 9u);
    CHECK(r2.n == LBR_MAX, "W668: hoechstens 9 Bots");
    r2 = r;
    r2.seed = 8u;
    CHECK(!lbr_equal(&r, &r2) && lbr_hash(&r) != lbr_hash(&r2), "W668: anderer Seed = andere Liste");
    CHECK(lbr_remove(&r2, 0) && r2.n == 1 && r2.b[0].side == LBR_SIDE_ALLY && !lbr_remove(&r2, 1), "W668: Eintrag entfernen");
    /* Paket */
    CHECK(lbr_build(b, sizeof b, 0x1234u, 0, &r) == LBR_PKT_LEN && lbr_parse(b, LBR_PKT_LEN, &k) && lbr_equal(&k.r, &r) &&
              k.in_mission == 0 && k.nonce == 0x1234u,
          "W668: SBBT bauen und streng lesen");
    CHECK(lbr_build(b, sizeof b, 0, 0, &r) == 0, "W668: Kennung 0 wird nicht gebaut");
    lbr_build(b, sizeof b, 0x1234u, 1, &r);
    for (i = 0, bad = 0; i < 12; i++) { /* je eine Verfaelschung -> verworfen */
        int len = LBR_PKT_LEN;
        memcpy(c, b, sizeof c);
        switch (i) {
        case 0: len = LBR_PKT_LEN - 1; break;
        case 1: len = LBR_PKT_LEN + 1; break;
        case 2: c[1] = 'X'; break;
        case 3: c[4] = 2; break;             /* Paketversion */
        case 4: c[5] = 10; break;            /* mehr als 9 Bots */
        case 5: c[6] = 4; break;             /* unbekanntes Flag (W689: Bit 1 = Bot-Kern bereit) */
        case 6: memset(c + 8, 0, 4); break;  /* Kennung 0 */
        case 7: c[16] = 0x20; break;         /* Reservebit im Eintrag */
        case 8: c[16] = 0x80u; break;        /* Reservebit 7 im Eintrag (W691: Staerke 3 = Godlike ist gueltig) */
        case 9: c[18] = 1; break;            /* ungenutzter Eintrag != 0 */
        case 10: c[27] = 1; break;           /* Reserve */
        case 11: c[5] = 0; c[16] = c[17] = 0; break; /* ohne Bots, aber Seed */
        }
        bad += !lbr_parse(c, len, NULL);
    }
    CHECK(bad == 12, "W668: SBBT-Verfaelschungen (Laenge, Kennung, Version, Anzahl, Flags, Eintraege, Reserve, Seed) verworfen");
    /* Empfang, Entscheidung */
    lbr_init(&t, 0x1111u);
    lbr_build(b, sizeof b, 0x1111u, 0, &r);
    CHECK(lbr_rx(&t, 1000, HOST, b, LBR_PKT_LEN) == 0 && t.rx_self == 1, "W668: eigenes SBBT ignoriert");
    lbr_decide(&t, LBR_ROLE_OFFLINE, 0, &r, &out, &src);
    CHECK(lbr_equal(&out, &r) && src == LBR_SRC_LOCAL, "W668: offline = eigene Liste");
    lbr_decide(&t, LBR_ROLE_HOST, 0, &r, &out, &src);
    CHECK(lbr_equal(&out, &r) && src == LBR_SRC_HOST_SELF, "W668: Host = eigene Liste");
    lbr_decide(&t, LBR_ROLE_JOIN, HOST, &r, &out, &src);
    CHECK(out.n == 0 && src == LBR_SRC_HOST_NONE, "W668: Beitretender ohne SBBT des Hosts -> keine Bots (eigene Liste zaehlt nie)");
    lbr_from_counts(&r2, 2, 0, 0, 0xABCDu);
    lbr_build(b, sizeof b, 0x2222u, 0, &r2);
    CHECK(lbr_rx(&t, 1000, HOST, b, LBR_PKT_LEN) == 1, "W668: SBBT des Hosts uebernommen");
    lbr_decide(&t, LBR_ROLE_JOIN, HOST, &r, &out, &src);
    CHECK(lbr_equal(&out, &r2) && out.seed == 0xABCDu && src == LBR_SRC_HOST, "W668: Beitretender uebernimmt Liste und Seed des Hosts");
    lbr_build(b, sizeof b, 0x9999u, 0, &r);
    lbr_rx(&t, 1100, J2, b, LBR_PKT_LEN);
    lbr_decide(&t, LBR_ROLE_JOIN, HOST, &r, &out, &src);
    CHECK(lbr_equal(&out, &r2), "W668: SBBT eines anderen Mitspielers aendert die Liste nicht");
    /* W689/W836: ohne Bot-Sitzung (z. B. Kampagnen-Byte ausserhalb des Live-Flusses) - auch ein gueltiges SBBT des Hosts
     * ergibt keine Bots, die eigene Liste auch nicht */
    lbr_decide_mode(&t, LBR_ROLE_JOIN, HOST, &r, lbr_session_ok(LBR_MODE_CAMPAIGN, 0), &out, &src);
    CHECK(out.n == 0 && out.seed == 0 && src == LBR_SRC_NOSL, "W689: Beitretender ohne Bot-Sitzung -> keine Bots (Host-SBBT ohne Wirkung)");
    lbr_decide_mode(&t, LBR_ROLE_HOST, 0, &r, 0, &out, &src);
    CHECK(out.n == 0 && src == LBR_SRC_NOSL && strcmp(lbr_src_name(src), "keine-bot-sitzung") == 0,
          "W689: Host ohne Bot-Sitzung -> eigene Liste ohne Wirkung");
    lbr_decide_mode(&t, LBR_ROLE_JOIN, HOST, &r, 1, &out, &src);
    CHECK(lbr_equal(&out, &r2) && src == LBR_SRC_HOST, "W689: im System Link wie lbr_decide");
    lbr_decide_mode(&t, LBR_ROLE_JOIN, HOST, &r, lbr_session_ok(LBR_MODE_CAMPAIGN, 1), &out, &src);
    CHECK(lbr_equal(&out, &r2) && src == LBR_SRC_HOST, "W836: Kampagnen-Sitzung (Xbox Live) - Beitretender uebernimmt die Liste des Hosts");
    lbr_decide_mode(&t, LBR_ROLE_JOIN, HOST, &r, lbr_session_ok(LBR_MODE_LIVEFREE, 1), &out, &src);
    CHECK(lbr_equal(&out, &r2) && src == LBR_SRC_HOST, "W836: Live Free Mission - Beitretender uebernimmt die Liste des Hosts");
    lbr_build(b, sizeof b, 0x2222u, 0, &r2);
    CHECK(lbr_rx(&t, 1200, J3, b, LBR_PKT_LEN) == -1, "W668: fremde Adresse mit frischer Kennung des Hosts verworfen");
    /* Zulassen */
    lbr_clear(&out, 0);
    CHECK(lbr_admit(&t, J3, &out, 50000, 1000) == 1, "W668: Host ohne Bots -> aelterer Client zugelassen");
    CHECK(lbr_admit(&t, J3, &r, 1000 + LBR_ADMIT_MS - 1, 1000) == 1 && lbr_admit(&t, J3, &r, 1000 + LBR_ADMIT_MS, 1000) == 0,
          "W668: Host mit Bots -> Frist fuer das erste SBBT, danach getrennt");
    CHECK(lbr_admit(&t, J2, &r, 60000, 1000) == LBR_ADM_NOCORE,
          "W689: Mitspieler mit SBBT, aber ohne Bot-Kern (Netzmodus Lockstep) -> getrennt");
    lbr_build(b, sizeof b, 0x9999u, LBR_FL_READY, &r);
    lbr_rx(&t, 1150, J2, b, LBR_PKT_LEN);
    CHECK(lbr_admit(&t, J2, &r, 60000, 1000) == LBR_ADM_OK, "W668/W689: Mitspieler mit SBBT und Bot-Kern zugelassen");
    lbr_clear(&out, 0);
    CHECK(lbr_admit(&t, J2, &out, 60000, 1000) == LBR_ADM_OK, "W689: Host ohne Bots -> Mitspieler ohne Bot-Kern zugelassen");
    /* Gegenprobe */
    lbr_build(b, sizeof b, 0x9999u, 1, &r);
    lbr_rx(&t, 3000, J2, b, LBR_PKT_LEN);
    CHECK(lbr_mismatch(lbr_find(&t, J2), &r2, 3100) == 1 && lbr_mismatch(lbr_find(&t, J2), &r, 3100) == 0,
          "W668: abweichende angewandte Liste in der Mission erkannt");
    CHECK(lbr_mismatch(lbr_find(&t, J2), &r2, 3000 + LBR_FRESH_MS + 1) == 0, "W668: veraltetes SBBT zaehlt nicht");
    lbr_build(b, sizeof b, 0x9999u, 0, &r);
    lbr_rx(&t, 3200, J2, b, LBR_PKT_LEN);
    CHECK(lbr_mismatch(lbr_find(&t, J2), &r2, 3300) == 0, "W668: ausserhalb der Mission keine Gegenprobe");
    /* W689: Rueckfallpruefung beim Missionsstart (Mitspieler rechnet keine Bots) */
    lbr_mission_reset(&t);
    lbr_rx(&t, 3300 + LBR_MISSION_MS - 100, J2, b, LBR_PKT_LEN); /* frisch, aber nie "in der Mission" */
    CHECK(lbr_mission_absent(lbr_find(&t, J2), &r, 3300 + LBR_MISSION_MS - 1, 3300) == 0,
          "W689: Frist nach dem eigenen Missionsstart laeuft");
    CHECK(lbr_mission_absent(lbr_find(&t, J2), &r, 3300 + LBR_MISSION_MS, 3300) == 1,
          "W689: Mitspieler ohne Mission mit Bots nach der Frist erkannt");
    lbr_clear(&out, 0);
    CHECK(lbr_mission_absent(lbr_find(&t, J2), &out, 3300 + LBR_MISSION_MS, 3300) == 0, "W689: ohne eigene Bots keine Pruefung");
    CHECK(lbr_mission_absent(lbr_find(&t, J2), &r, 3300 + LBR_MISSION_MS + LBR_FRESH_MS, 3300) == 0,
          "W689: veraltetes SBBT (Mitspieler weg) zaehlt nicht");
    lbr_build(b, sizeof b, 0x9999u, LBR_FL_MISSION | LBR_FL_READY, &r);
    lbr_rx(&t, 5000, J2, b, LBR_PKT_LEN);
    lbr_build(b, sizeof b, 0x9999u, LBR_FL_READY, &r); /* Missionsende frueher erkannt als hier */
    lbr_rx(&t, 9000, J2, b, LBR_PKT_LEN);
    CHECK(lbr_mission_absent(lbr_find(&t, J2), &r, 9100, 1000) == 0,
          "W689: einmal \"in der Mission\" gemeldet gilt bis zum naechsten Start (Missionsende je Client verschieden)");
    lbr_mission_reset(&t);
    lbr_rx(&t, 9100 + LBR_MISSION_MS - 100, J2, b, LBR_PKT_LEN);
    CHECK(lbr_mission_absent(lbr_find(&t, J2), &r, 9100 + LBR_MISSION_MS, 9100) == 1,
          "W689: nach dem Reset gilt die Frist neu (naechste Mission)");
    CHECK(lbr_build(b, sizeof b, 0x9999u, LBR_FL_MISSION | LBR_FL_READY | 0x80u, &r) == LBR_PKT_LEN && b[6] == 3u,
          "W689: unbekannte Flags werden nie gesendet");
    CHECK(lbr_parse(b, LBR_PKT_LEN, &k) && k.ready == 1 && k.in_mission == 1, "W689: Flags Mission + Bot-Kern gelesen");
    for (i = 0, bad = 0; i < 3000; i++) { /* Zufallspakete: nie uebernommen */
        int j, len = 1 + (int)(((unsigned)i * 2654435761u) % 32u);
        uint8_t z[32];
        for (j = 0; j < 32; j++) z[j] = (uint8_t)(((unsigned)i * 31u + (unsigned)j * 17u) * 2654435761u >> 24);
        if (i % 3 == 0 && len >= 5) { memcpy(z, "SBBT", 4); z[4] = 1; }
        bad += lbr_rx(&t, 4000, J3, z, len) == 1;
    }
    CHECK(bad == 0, "W668: 3000 Zufallspakete verworfen");
}

/* W705 BOT-VTPICK: Einzel-VT/Preset in der Bot-Liste - SBBT v2 (nur mit Einzel-VT), streng, Gegenprobe */
static void w705_roster_tests(void)
{
    uint8_t b[LBR_PKT_MAXLEN], c[LBR_PKT_MAXLEN];
    lbr_roster r, r1;
    lbr_pkt k;
    lbr_t t;
    int i, bad, len;
    const uint32_t HOST = 0x0A00007Fu;
    CHECK(lbr_parse_text("e1r,a23", &r1, 7u) && lbr_build(b, sizeof b, 0x1234u, 0, &r1) == LBR_PKT_LEN && b[4] == 1,
          "W705: Liste ohne Einzel-VT bleibt SBBT v1 (aeltere Clients verstehen sie)");
    CHECK(lbr_parse_text("e2v151,a1r,e0v290", &r, 9u), "W705: Liste mit Einzel-VT");
    len = lbr_build(b, sizeof b, 0x1234u, LBR_FL_READY, &r);
    CHECK(len == LBR_PKT_LEN2 && b[4] == 2 && lbr_parse(b, len, &k) && lbr_equal(&k.r, &r) && k.r.b[0].vtype == 15 &&
              k.r.b[0].preset == 1 && k.r.b[2].vtype == 29 && k.ready,
          "W705: SBBT v2 bauen und streng lesen (Typ/Preset gleich)");
    CHECK(lbr_build(b, LBR_PKT_LEN, 0x1234u, 0, &r) == 0, "W705: v2 passt nicht in einen v1-Puffer -> nicht gebaut");
    len = lbr_build(b, sizeof b, 0x1234u, 0, &r);
    for (i = 0, bad = 0; i < 12; i++) { /* je eine Verfaelschung -> verworfen */
        int l = len;
        memcpy(c, b, sizeof c);
        switch (i) {
        case 0: l = LBR_PKT_LEN; break;          /* v2 mit v1-Laenge */
        case 1: l = LBR_PKT_LEN2 - 1; break;
        case 2: c[4] = 1; break;                 /* v1-Version mit v2-Laenge */
        case 3: c[16] |= 0x40u; break;           /* Reservebit b6 */
        case 4: c[16] |= 0x02u; break;           /* Einzel-VT und VT-Wahl zugleich */
        case 5: c[28] = 4; break;                /* Typ 4 (Dammy) */
        case 6: c[28] = 23 | (1u << 5); break;   /* Sheepdog hat nur Preset 0 */
        case 7: c[28] |= 0x80u; break;           /* Reservebit Zusatzbyte */
        case 8: c[29] = 3; break;                /* Zusatzbyte ohne Einzel-VT */
        case 9: c[34] = 1; break;                /* ungenutzter Eintrag (Zusatz) != 0 */
        case 10: c[28] = 31u | (3u << 5); break; /* Preset 3 */
        case 11: c[30] = 0; break;               /* Earth Shaker -> Vitzh Preset 0: gueltig, aber andere Liste */
        }
        if (i == 11) bad += lbr_parse(c, l, &k) && !lbr_equal(&k.r, &r);
        else bad += !lbr_parse(c, l, NULL);
    }
    CHECKF(bad == 12, "W705: SBBT-v2-Verfaelschungen (Laenge, Version, Bits, Typ, Preset, Zusatzbytes) verworfen bzw. erkannt (%d/12)",
          bad);
    /* Beitretender uebernimmt die v2-Liste des Hosts; Gegenprobe erkennt ein anderes Preset */
    lbr_init(&t, 0x5555u);
    CHECK(lbr_rx(&t, 1000u, HOST, b, len) == 1, "W705: v2 vom Host empfangen");
    {
        lbr_roster out;
        int src = -1;
        lbr_decide_mode(&t, LBR_ROLE_JOIN, HOST, NULL, 1, &out, &src);
        CHECK(src == LBR_SRC_HOST && lbr_equal(&out, &r) && lbr_hash(&out) == lbr_hash(&r),
              "W705: Beitretender wendet dieselbe Einzel-VT-Liste an (gleiche Pruefsumme)");
    }
    r1 = r;
    r1.b[0].preset = 0;
    len = lbr_build(b, sizeof b, 0x1234u, LBR_FL_MISSION, &r1);
    lbr_rx(&t, 1100u, HOST, b, len);
    CHECK(lbr_mismatch(lbr_find(&t, HOST), &r, 1200u) == 1, "W705: Gegenprobe - anderes Preset in der Mission = Abweichung");
}

/* ---------- W736 BOT-EDIT-AFTER-MATCH (GitHub #233): Missionsklammer endet mit dem Verlassen des Matches ----------
 * Modell des Regelkanal-Threads (loc_rulenet.c lrn_thread) mit denselben reinen Bausteinen: lru_clamp_lobby, Rolle und
 * Bot-Liste nur ausserhalb der Mission (lbr_decide_mode), lru_clamp_mission; Bearbeiten wie loc_rule_bots_set_local. */
typedef struct {
    lru_clamp c;
    lbr_roster local, eff;
    uint32_t t_host, jmark, host_ip;
    int role, freed, frozen_n;
} w736_sim;

static void w736_tick(w736_sim *s, const lbr_t *t, int ls, uint32_t now, uint32_t hint)
{
    uint32_t h[3];
    int src;
    h[0] = hint;
    h[1] = h[2] = 0;
    if (ls == 0x22 || ls == 0x23) s->t_host = now | 1u;
    s->freed = lru_clamp_lobby(&s->c, ls, now, s->t_host, s->jmark);
    if (!s->c.ph.frozen) {
        s->role = (s->t_host && (!s->jmark || (int32_t)(s->t_host - s->jmark) > 0)) ? LBR_ROLE_HOST
                  : s->jmark ? LBR_ROLE_JOIN : LBR_ROLE_OFFLINE;
        lbr_decide_mode(t, s->role, s->role == LBR_ROLE_JOIN ? s->host_ip : 0u, &s->local, 1, &s->eff, &src);
    }
    s->frozen_n += lru_clamp_mission(&s->c, h, 3, now, ls == 0x22 || ls == 0x23, s->t_host, s->jmark);
}

static int w736_edit(w736_sim *s, const lbr_roster *r) /* wie loc_rule_bots_set_local */
{
    if (s->c.ph.frozen || s->role == LBR_ROLE_JOIN) return 0;
    s->local = *r;
    return 1;
}

/* ls je Abfrage ueber [t0, t1) im 200-ms-Takt; hint_on = Lockstep-Rahmen laufen (Hinweis = jetzt) */
static int w736_run(w736_sim *s, const lbr_t *t, int ls, uint32_t *now, uint32_t ms, int hint_on, uint32_t *last_hint)
{
    uint32_t end = *now + ms;
    int frees = 0;
    for (; (int32_t)(end - *now) > 0; *now += 200u) {
        if (hint_on) *last_hint = *now;
        w736_tick(s, t, ls, *now, *last_hint);
        frees += s->freed != 0;
    }
    return frees;
}

static void w736_clamp_tests(void)
{
    lbr_t t;
    lbr_roster A, B, C, D;
    w736_sim s;
    uint32_t now = 100000u, lh = 0;
    int ok, i;
    lbr_init(&t, 1u);
    lbr_parse_text("e3r,e3r,a0r", &A, 777u);
    lbr_parse_text("e1r,e1r,a0r", &B, 777u);
    lbr_parse_text("e2r,e2r,e2r,a0r", &C, 777u);
    lbr_parse_text("e0r", &D, 777u);
    CHECK(lru_ls_in_match(0x4C) && lru_ls_in_match(0x4E) && lru_ls_in_match(0x4F) && lru_ls_in_match(0x50) &&
              !lru_ls_in_match(0x4A) && !lru_ls_in_match(0x2F) && !lru_ls_in_match(0x22) && !lru_ls_in_match(0x00) &&
              !lru_ls_in_match(0x31) && !lru_ls_in_match(0x51) && !lru_ls_in_match(-1),
          "W736: Match-Zustaende 0x4C..0x50 (Missionsstart, Match, Ergebnis, Nachbesprechung)");
    {
        lru_leave lv = {0, 0};
        uint32_t n0;
        ok = lru_leave_step(&lv, 0x22) == 0 && lru_leave_step(&lv, 0x2F) == 0 && lru_leave_step(&lv, 0x4A) == 0;
        ok &= lru_leave_step(&lv, 0x4C) == 0 && lru_leave_step(&lv, 0x4E) == 0;
        ok &= lru_leave_step(&lv, -1) == 0 && lru_leave_step(&lv, 0x4F) == 0 && lru_leave_step(&lv, 0x50) == 0;
        n0 = lru_leave_step(&lv, 0x00);
        ok &= n0 == 1 && lru_leave_step(&lv, 0x01) == 1 && lru_leave_step(&lv, 0x4E) == 1 && lru_leave_step(&lv, 0x31) == 2;
        CHECK(ok, "W736: Marke Match verlassen - zaehlt nur Match -> anderer Zustand, nicht lesbar haelt den Stand");
    }
    CHECK(lru_mission_hint(5000, 5100, 0) && !lru_mission_hint(0, 5100, 0) && !lru_mission_hint(5000, 8000, 0) &&
              !lru_mission_hint(5000, 5100, 5050) && lru_mission_hint(5100, 5200, 5050),
          "W736: Missionshinweis - frisch (< 3 s) und nach dem letzten Verlassen des Matches");

    /* Host (Solo bzw. System Link): Lobby, Mission 1, Nachbesprechung, SIGN OUT, MAIN MENU, neue Lobby, Mission 2 */
    memset(&s, 0, sizeof s);
    s.local = A;
    w736_run(&s, &t, 0x01, &now, 2000, 0, &lh);                       /* MAIN MENU */
    w736_run(&s, &t, 0x22, &now, 3000, 0, &lh);                       /* Create Match: Lobby, Host bietet an */
    ok = s.role == LBR_ROLE_HOST && !s.c.ph.frozen && w736_edit(&s, &B);  /* Lobby: aenderbar */
    w736_run(&s, &t, 0x22, &now, 600, 0, &lh);
    ok &= lbr_equal(&s.eff, &B);
    w736_run(&s, &t, 0x32, &now, 1000, 0, &lh);                       /* BEGIN */
    w736_run(&s, &t, 0x2F, &now, 3000, 0, &lh);                       /* VT-Wahl */
    w736_run(&s, &t, 0x4C, &now, 1000, 1, &lh);                       /* Missionsstart: Rahmen laufen */
    ok &= s.c.ph.frozen && s.frozen_n == 1 && lbr_equal(&s.eff, &B) && !w736_edit(&s, &C);
    w736_run(&s, &t, 0x4E, &now, 60000, 1, &lh);                      /* Match */
    ok &= s.c.ph.frozen && !w736_edit(&s, &C);
    CHECK(ok, "W736: Host - in der Lobby aenderbar, ab Missionsbeginn gesperrt, Liste B fest");
    ok = w736_run(&s, &t, 0x4E, &now, 5000, 0, &lh) == 0;             /* TIME UP: Rahmen stehen */
    ok &= w736_run(&s, &t, 0x4F, &now, 5000, 0, &lh) == 0;            /* Ergebnis */
    ok &= w736_run(&s, &t, 0x50, &now, 30000, 0, &lh) == 0;           /* Nachbesprechung */
    ok &= s.c.ph.frozen && !w736_edit(&s, &C);
    CHECK(ok, "W736: Host - Ergebnis/Nachbesprechung (0x4F/0x50) gehoeren noch zum Match: gesperrt (W420 Luecken)");
    lh = now - 100u;                                                     /* letzter Rahmen kurz vor SIGN OUT (frisch, alt) */
    w736_tick(&s, &t, 0x00, now, lh);                                   /* SIGN OUT -> Replay-Seite */
    ok = s.freed == LRU_FREE_LEFT && !s.c.ph.frozen;
    now += 200u;
    w736_run(&s, &t, 0x00, &now, 2000, 0, &lh);
    w736_run(&s, &t, 0x01, &now, 4000, 0, &lh);                         /* MAIN MENU (Issue: hier "match is in progress") */
    ok &= !s.c.ph.frozen && s.frozen_n == 1 && w736_edit(&s, &C);
    w736_run(&s, &t, 0x01, &now, 600, 0, &lh);
    ok &= lbr_equal(&s.eff, &C);
    CHECK(ok, "W736: Host - nach SIGN OUT frei (Grund Match verlassen), alte Rahmen frieren nicht neu ein, MAIN MENU aenderbar");
    w736_run(&s, &t, 0x22, &now, 3000, 0, &lh);                       /* neue Lobby */
    ok = !s.c.ph.frozen && w736_edit(&s, &D) && w736_edit(&s, &C);
    w736_run(&s, &t, 0x22, &now, 400, 0, &lh);
    w736_run(&s, &t, 0x32, &now, 1000, 0, &lh);
    w736_run(&s, &t, 0x4C, &now, 1000, 1, &lh);
    ok &= s.c.ph.frozen && s.frozen_n == 2 && lbr_equal(&s.eff, &C) && !lbr_equal(&s.eff, &B) && !w736_edit(&s, &A);
    w736_run(&s, &t, 0x4E, &now, 10000, 1, &lh);
    ok &= s.c.ph.frozen && lbr_equal(&s.eff, &C);
    CHECK(ok, "W736: Host - Mission 2 nutzt die nach Mission 1 geaenderte Liste C, wieder gesperrt");

    /* Abbruch/Verbindungsabbruch im Match (Lobby-Zustand verlaesst 0x4E ohne Nachbesprechung), nicht lesbarer Zustand */
    ok = w736_run(&s, &t, -1, &now, 2000, 1, &lh) == 0 && s.c.ph.frozen;  /* G nicht lesbar: Stand halten */
    w736_run(&s, &t, 0x4E, &now, 1000, 1, &lh);
    w736_tick(&s, &t, 0x51, now, lh);                                   /* Spiel bricht das Match ab */
    ok &= s.freed == LRU_FREE_LEFT && !s.c.ph.frozen;
    now += 200u;
    w736_run(&s, &t, 0x51, &now, 2000, 0, &lh);
    ok &= !s.c.ph.frozen && w736_edit(&s, &B);
    CHECK(ok, "W736: Abbruch im Match - frei, sobald das Spiel das Match verlaesst; nicht lesbar aendert nichts");

    /* Klammer vor dem Match (Hinweis schon in der VT-Wahl): Zustandswechsel vor dem Match geben nicht frei */
    memset(&s, 0, sizeof s);
    s.local = A;
    lh = 0;
    w736_run(&s, &t, 0x22, &now, 1000, 0, &lh);
    w736_run(&s, &t, 0x2F, &now, 1000, 1, &lh);
    ok = s.c.ph.frozen;
    ok &= w736_run(&s, &t, 0x49, &now, 1000, 1, &lh) == 0 && w736_run(&s, &t, 0x4A, &now, 400, 1, &lh) == 0;
    ok &= w736_run(&s, &t, 0x4C, &now, 400, 1, &lh) == 0 && w736_run(&s, &t, 0x4E, &now, 2000, 1, &lh) == 0;
    ok &= s.c.ph.frozen && s.frozen_n == 1;
    CHECK(ok, "W736: Hinweis vor dem Match - Wechsel 0x2F/0x49/0x4A/0x4C vor dem Match geben nicht frei");
    /* Zustand allein beginnt keine Mission (0x49-0x4C: Mindestzahlpruefung des Spiels braucht die Bots ausserhalb der
     * Mission, loc_bot_seats); erst der Hinweis sperrt */
    memset(&s, 0, sizeof s);
    s.local = A;
    lh = 0;
    w736_run(&s, &t, 0x22, &now, 1000, 0, &lh);
    w736_run(&s, &t, 0x4A, &now, 1000, 0, &lh);
    w736_run(&s, &t, 0x4C, &now, 1000, 0, &lh);
    ok = !s.c.ph.frozen && s.frozen_n == 0;
    w736_run(&s, &t, 0x4C, &now, 200, 1, &lh);
    ok &= s.c.ph.frozen && s.frozen_n == 1;
    CHECK(ok, "W736: Lobby-Zustand 0x4C allein sperrt nicht (Mindestzahl des Spiels), der erste Missionshinweis schon");
    /* Match ohne Lobby-Handlung abgebrochen, Host bietet wieder an: Freigabe wie bisher (Angebot) */
    memset(&s, 0, sizeof s);
    s.local = A;
    lh = 0;
    w736_run(&s, &t, 0x22, &now, 1000, 0, &lh);
    w736_run(&s, &t, 0x2F, &now, 1000, 1, &lh);
    ok = s.c.ph.frozen && w736_run(&s, &t, 0x22, &now, 400, 0, &lh) == 1 && !s.c.ph.frozen && w736_edit(&s, &B);
    CHECK(ok, "W736: Abbruch in der VT-Wahl, zurueck in der Lobby - frei (Grund Match-Angebot, W420 unveraendert)");

    /* Gast: Liste immer vom Host, bearbeiten nie; nach dem Match uebernimmt er die neue Host-Liste fuer Mission 2 */
    {
        uint8_t b[LBR_PKT_MAXLEN];
        const uint32_t HIP = 0x0A00007Fu;
        int len;
        memset(&s, 0, sizeof s);
        s.local = D;          /* eigener Wert des Gastes bleibt ohne Wirkung */
        s.host_ip = HIP;
        lh = 0;
        len = lbr_build(b, (int)sizeof b, 0x55u, LBR_FL_READY, &B);
        ok = len > 0 && lbr_rx(&t, now, HIP, b, len) == 1;
        s.jmark = now | 1u;   /* Beitrittsanfrage */
        w736_run(&s, &t, 0x2E, &now, 2000, 0, &lh);
        ok &= s.role == LBR_ROLE_JOIN && lbr_equal(&s.eff, &B) && !w736_edit(&s, &C);
        w736_run(&s, &t, 0x4C, &now, 1000, 1, &lh);
        w736_run(&s, &t, 0x4E, &now, 20000, 1, &lh);
        len = lbr_build(b, (int)sizeof b, 0x55u, LBR_FL_READY, &C); /* Host aendert nach dem Match (kommt im Match an) */
        ok &= lbr_rx(&t, now, HIP, b, len) == 1;
        w736_run(&s, &t, 0x4E, &now, 1000, 1, &lh);
        ok &= s.c.ph.frozen && lbr_equal(&s.eff, &B);                     /* im Match bleibt B fest */
        w736_run(&s, &t, 0x50, &now, 10000, 0, &lh);
        ok &= s.c.ph.frozen && lbr_equal(&s.eff, &B);
        ok &= w736_run(&s, &t, 0x00, &now, 1000, 0, &lh) == 1 && !s.c.ph.frozen; /* SIGN OUT */
        ok &= s.role == LBR_ROLE_JOIN && !w736_edit(&s, &A) && lbr_equal(&s.eff, &C);
        s.jmark = now | 1u;   /* tritt wieder bei */
        w736_run(&s, &t, 0x2E, &now, 2000, 0, &lh);
        w736_run(&s, &t, 0x4C, &now, 1000, 1, &lh);
        ok &= s.c.ph.frozen && s.frozen_n == 2 && lbr_equal(&s.eff, &C);
        for (i = 0; i < 3; i++) ok &= !w736_edit(&s, &A);
        CHECK(ok, "W736: Gast - nie bearbeitbar, Liste vom Host; nach dem Match neue Host-Liste C fuer Mission 2");
    }
}

#include "w836_k30_tests.h" /* W836 KAMP-K30: Bots in Xbox-Live-/Kampagnen-Sitzungen (nutzt w736_sim) */
#include "w864_online_bots_tests.h" /* W864 LOC-ONLINE-BOTS: Host-Bots in Xbox Live Free Play, Kampagne gesperrt */
#include "w851_lobby_tests.h" /* W851 KAMP-LOBBY: Bots ab Lobby-Oeffnung, 4 gegen 4, BEGIN N je Seite */
#include "w863_fraktion_tests.h" /* W863 KAMP-FRAKTION-CLIENT: Plan v2, Fraktion je Seite in der Bot-Liste */
#include "w958_campbots_tests.h" /* W958 HOTFIX-CAMPBOTS: Paarung aus dem Spiel, fraktionsreine Bots in der Kampagne */
#include "w860_netmenu_tests.h" /* W860 ISSUE-260: CONNECTION TYPE nur mit passendem Netzweg */
#include "w947_widget_net_tests.h" /* W947 LOBBY-WIDGET-MODE (#273): Widget nur mit Lobbys des Netzwegs */

static void w420_rule_tests(void)
{
    uint8_t b[LRU_PKT_LEN], c[LRU_PKT_LEN];
    lru_pkt k;
    lru_t r;
    const lru_peer *P;
    int src, i, bad;
    unsigned h0, h1, h2;
    const uint32_t HOST = 0x0A00007Fu, J2 = 0x0B00007Fu, J3 = 0x0C00007Fu;
    /* Paket: bauen, streng pruefen */
    CHECK(lru_build(b, sizeof b, 0x1234u, -1, LRU_BIT_CLIPDUMP, 0, LRU_BIT_CLIPDUMP) == LRU_PKT_LEN, "W420: SBRU bauen");
    CHECK(lru_parse(b, LRU_PKT_LEN, &k) && k.pref == 1 && k.applied == 0 && k.in_mission == 0 && k.pidx == -1 &&
              k.ruleset == LRU_RULESET && k.nonce == 0x1234u,
          "W420: SBRU gueltig, angewandte Regel nur in der Mission");
    CHECK(lru_build(b, sizeof b, 0, 0, 1, 0, 0) == 0, "W420: Kennung 0 wird nicht gebaut");
    lru_build(b, sizeof b, 0x1234u, 3, 1, 1, 1);
    CHECK(lru_parse(b, LRU_PKT_LEN, &k) && k.pidx == 3 && k.applied == 1, "W420: SBRU in der Mission");
    for (i = 0, bad = 0; i < 11; i++) { /* je eine Verfaelschung -> verworfen */
        int len = LRU_PKT_LEN;
        memcpy(c, b, sizeof c);
        switch (i) {
        case 0: len = LRU_PKT_LEN - 1; break;
        case 1: len = LRU_PKT_LEN + 1; break;
        case 2: c[0] = 'X'; break;
        case 3: c[4] = 2; break;               /* Paketversion */
        case 4: c[5] = 0; break;               /* Regelsatz 0 */
        case 5: c[6] = 10; break;              /* Spielerindex */
        case 6: c[7] = 2; break;               /* unbekanntes Flag */
        case 7: memset(c + 8, 0, 4); break;    /* Kennung 0 */
        case 8: c[12] = 2; break;              /* unbekannte Regel im eigenen Regelsatz */
        case 9: c[15] = 1; break;              /* Reserve */
        case 10: c[7] = 0; break;              /* angewandte Regel ausserhalb der Mission */
        }
        bad += !lru_parse(c, len, NULL);
    }
    CHECK(bad == 11, "W420: SBRU-Verfaelschungen (Laenge, Kennung, Version, Index, Flags, Bits, Reserve) verworfen");
    memcpy(c, b, sizeof c);
    c[5] = LRU_RULESET + 1;
    c[12] = 3;
    CHECK(lru_parse(c, LRU_PKT_LEN, &k) && k.pref == 3, "W420: neuerer Regelsatz mit unbekannter Regel lesbar (Ablehnung)");
    /* Empfang, Bindung, Entscheidung */
    lru_init(&r, 0x1111u);
    lru_build(b, sizeof b, 0x1111u, -1, 1, 0, 0);
    CHECK(lru_rx(&r, 1000, HOST, b, LRU_PKT_LEN) == 0 && r.rx_self == 1, "W420: eigenes SBRU ignoriert");
    CHECK(lru_decide(&r, LRU_ROLE_OFFLINE, 0, 1, &src) == 1 && src == LRU_SRC_LOCAL, "W420: offline = eigene Einstellung");
    CHECK(lru_decide(&r, LRU_ROLE_HOST, 0, 0, &src) == 0 && src == LRU_SRC_HOST_SELF, "W420: Host = eigene Einstellung");
    CHECK(lru_decide(&r, LRU_ROLE_JOIN, HOST, 1, &src) == 0 && src == LRU_SRC_HOST_OLD,
          "W420: Host ohne Regel-Feld (aelter) -> Original, auch bei eigener Einstellung an");
    lru_build(b, sizeof b, 0x2222u, -1, LRU_BIT_CLIPDUMP, 0, 0); /* Host: Regel an */
    CHECK(lru_rx(&r, 1000, HOST, b, LRU_PKT_LEN) == 1, "W420: SBRU des Hosts uebernommen");
    CHECK(lru_decide(&r, LRU_ROLE_JOIN, HOST, 0, &src) == 1 && src == LRU_SRC_HOST,
          "W420: Beitretender uebernimmt die Regel des Hosts (eigene Einstellung aus)");
    lru_build(b, sizeof b, 0x2223u, -1, 0, 0, 0);
    CHECK(lru_rx(&r, 1100, HOST, b, LRU_PKT_LEN) == 1 && lru_decide(&r, LRU_ROLE_JOIN, HOST, 1, &src) == 0 &&
              lru_find(&r, HOST)->first_ms == 1100,
          "W420: Neustart des Hosts (neue Kennung) mit Regel aus -> Original");
    lru_build(b, sizeof b, 0x2223u, -1, 0, 0, 0);
    CHECK(lru_rx(&r, 1200, J2, b, LRU_PKT_LEN) == -1, "W420: fremde Adresse mit frischer Kennung des Hosts verworfen");
    memcpy(c, b, sizeof c);
    c[5] = LRU_RULESET + 1;
    c[12] = 3;
    c[8] = 0x77;
    CHECK(lru_rx(&r, 1300, HOST, c, LRU_PKT_LEN) == 1 && lru_decide(&r, LRU_ROLE_JOIN, HOST, 1, &src) == 0 &&
              src == LRU_SRC_HOST_NEWER,
          "W420: Host mit neuerem Regelsatz und unbekannter Regel -> ablehnen (bitte aktualisieren)");
    /* Zulassen beim Host */
    CHECK(lru_admit(&r, J3, 0, 50000, 1000) == 1, "W420: Regel aus (Original) -> aelterer Client zugelassen");
    CHECK(lru_admit(&r, J3, 1, 1000 + LRU_ADMIT_MS - 1, 1000) == 1, "W420: Regel an -> Frist fuer das erste SBRU");
    CHECK(lru_admit(&r, J3, 1, 1000 + LRU_ADMIT_MS, 1000) == 0, "W420: Regel an, kein SBRU nach der Frist -> getrennt");
    lru_build(b, sizeof b, 0x3333u, -1, 0, 0, 0);
    lru_rx(&r, 2000, J3, b, LRU_PKT_LEN);
    CHECK(lru_admit(&r, J3, 1, 60000, 1000) == 1, "W420: Regel an, Mitspieler kennt das Regel-Feld -> zugelassen");
    /* Gegenprobe in der Mission */
    lru_build(b, sizeof b, 0x3333u, 1, 0, 1, 0);
    lru_rx(&r, 3000, J3, b, LRU_PKT_LEN);
    P = lru_find(&r, J3);
    CHECK(lru_mismatch(P, 1, 3100) == 1 && lru_mismatch(P, 0, 3100) == 0, "W420: abweichende angewandte Regel erkannt");
    CHECK(lru_mismatch(P, 1, 3000 + LRU_FRESH_MS + 1) == 0, "W420: veraltetes SBRU zaehlt nicht");
    lru_build(b, sizeof b, 0x3333u, -1, 0, 0, 0);
    lru_rx(&r, 3200, J3, b, LRU_PKT_LEN);
    CHECK(lru_mismatch(lru_find(&r, J3), 1, 3300) == 0, "W420: ausserhalb der Mission keine Gegenprobe");
    for (i = 0, bad = 0; i < 3000; i++) { /* Zufallspakete: nie uebernommen, Tabelle bleibt heil */
        int j, len = 1 + (int)(((unsigned)i * 2654435761u) % 24u);
        uint8_t z[24];
        for (j = 0; j < 24; j++) z[j] = (uint8_t)(((unsigned)i * 31u + (unsigned)j * 17u) * 2654435761u >> 24);
        if (i % 3 == 0 && len >= 4) memcpy(z, "SBRU", 4);
        bad += lru_rx(&r, 4000, J2, z, len) == 1;
    }
    CHECK(bad == 0, "W420: 3000 Zufallspakete verworfen");
    { /* Missionsklammer: Luecken der Hinweise aendern nichts, neue Runde gibt frei (W375-Ablauf) */
        lru_phase ph = {0, 0, 0, 0};
        int ok = 1, k2;
        ok &= !lru_phase_lobby(&ph, 100, 0, 0) && !ph.frozen;           /* Lobby, Host bietet an */
        ok &= lru_phase_mission(&ph, 1, 100, 0, 0) && ph.frozen;         /* Mission 1 beginnt */
        for (k2 = 0; k2 < 20; k2++) {                                     /* Luecken (Stau, Nachbesprechung) */
            ok &= !lru_phase_lobby(&ph, 100, 0, 0);
            ok &= !lru_phase_mission(&ph, k2 & 1, 100, 0, 0) && ph.frozen;
        }
        ok &= lru_phase_lobby(&ph, 900, 0, 0) && !ph.frozen;              /* Runde 2: Host bietet neu an */
        ok &= lru_phase_mission(&ph, 1, 900, 0, 0) && ph.frozen;
        ok &= !lru_phase_lobby(&ph, 900, 0, 0) && ph.frozen;
        CHECK(ok, "W420: Missionsklammer Host - fest ueber Luecken, frei erst mit neuem Match-Angebot");
        memset(&ph, 0, sizeof ph);
        ok = lru_phase_mission(&ph, 1, 0, 5000, 0) && !lru_phase_lobby(&ph, 0, 5000, 0) && ph.frozen; /* Beitretender */
        ok &= !lru_phase_mission(&ph, 0, 0, 5000, 0) && ph.frozen;        /* Missionsende ohne Lobby-Handlung */
        ok &= lru_phase_lobby(&ph, 0, 9000, 0) && !ph.frozen;             /* neue Beitrittsanfrage */
        ok &= !lru_phase_mission(&ph, 0, 0, 9000, 0) && !ph.frozen;
        CHECK(ok, "W420: Missionsklammer Beitretender - frei erst mit neuer Beitrittsanfrage");
    }
    w736_clamp_tests();
    w836_k30_tests(); /* W836 KAMP-K30 */
    w851_tests();     /* W851 KAMP-LOBBY */
    w863_tests();     /* W863 KAMP-FRAKTION-CLIENT */
    w958_tests();     /* W958 HOTFIX-CAMPBOTS */
    w864_tests();     /* W864 LOC-ONLINE-BOTS */
    /* Spielstelle als Modell: Regel aus = Original (Pause 0 nach Nachladen), Regel an = nie schneller als Dauerfeuer */
    {
        int s_off_n = w420_model(0, 100, 60, 3, 3, 0, NULL), s_off = w420_model(0, 100, 60, 3, 3, 4, &h1);
        int s_norm = w420_model(1, 100, 60, 3, 3, 0, NULL), s_on = w420_model(1, 100, 60, 3, 3, 4, &h2);
        int s_on2 = w420_model(1, 100, 60, 3, 3, 4, &h0);
        unsigned h3, h4;
        CHECK(s_off > s_off_n && s_off > s_on, "W420: Modell Regel aus - Clip dumping schneller als Dauerfeuer (Original)");
        CHECK(s_on <= s_norm && s_on == s_on2 && h0 == h2,
              "W420: Modell Regel an - Spam nicht schneller als Dauerfeuer, deterministisch");
        CHECK(w420_model(1, 600, 60, 3, 3, -1, &h3) == w420_model(0, 600, 60, 3, 3, -1, &h4) && h3 == h4,
              "W420: Modell ohne Nachladen - Regel an bitgleich zum Original");
        printf("W420 Modell (100 Ticks, Intervall 60, Magazin 3, 3 Reserve): Dauerfeuer aus %d / an %d, Spam aus %d / an %d\n",
               s_off_n, s_norm, s_off, s_on);
        (void)h1;
        (void)h2;
    }
}

/* Client-Version im Tunnel-HELLO (TEST ver_check: wie mit Treffpunkt, ohne Netz nach aussen) */
static void w420_ver_case(int base, const char *va, const char *vb, int expect_up, const char *what)
{
    tun_pair P;
    char need[16], peer[16], msg[200];
    int up, i, sa_, sb_;
    s_ver_check = 1;
    strcpy_s(s_ver_a, sizeof s_ver_a, va);
    strcpy_s(s_ver_b, sizeof s_ver_b, vb);
    up = tun_pair_start(&P, base, NULL, NULL, 0, 0);
    if (!up) for (i = 0; i < 100; i++) Sleep(10); /* HELLO-Runden abwarten */
    sa_ = P.A.tun ? loctun_version_state(P.A.tun, need, sizeof need, peer, sizeof peer) : -1;
    _snprintf_s(msg, sizeof msg, _TRUNCATE, "W420 %s: Verbindung %s", what, expect_up ? "steht" : "abgelehnt");
    CHECK(up == expect_up, msg);
    if (!expect_up) {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, "W420 %s: A meldet Mitspieler-Version '%s' (neuere %s)", what, peer, need);
        CHECK(sa_ == 2 && strcmp(peer, strcmp(vb, "-") == 0 ? "" : vb) == 0, msg);
        if (strcmp(vb, "-") != 0) {
            sb_ = loctun_version_state(P.B.tun, need, sizeof need, peer, sizeof peer);
            _snprintf_s(msg, sizeof msg, _TRUNCATE, "W420 %s: B lehnt ebenfalls ab (Mitspieler '%s')", what, peer);
            CHECK(sb_ == 2 && strcmp(peer, va) == 0, msg);
        }
    } else {
        CHECK(sa_ == 0, "W420: gleiche Version - keine Ablehnung");
    }
    tun_pair_stop(&P);
    s_ver_check = 0;
    s_ver_a[0] = s_ver_b[0] = 0;
}
/* ---------- W437 LOC-CHAT: Chatkanal SBCH ueber den eigenen Transport (Spielport 1262, nie an das Spiel) ---------- */
static volatile LONG s_w437_n, s_w437_len, s_w437_ok;
static void w437_cb(uint32_t vip, const char *pilot, const uint8_t *d, int len)
{
    lch_pkt p;
    (void)vip;
    (void)pilot; /* ohne Treffpunkt leer; Name kommt sonst aus peer_info */
    InterlockedIncrement(&s_w437_n);
    InterlockedExchange(&s_w437_len, len);
    if (lch_parse(d, len, &p) && p.len == 5 && memcmp(p.text, "Hallo", 5) == 0) InterlockedIncrement(&s_w437_ok);
}
static void w437_wait(volatile LONG *v, LONG want, int ms)
{
    int i;
    for (i = 0; i < ms / 10 && *v < want; i++) Sleep(10);
}
static void w437_chat_tun_tests(void)
{
    tun_pair P;
    uint8_t pkt[LCH_PKT_MAX];
    int up, len, i;
    LONG bad0, n1;
    up = tun_pair_start(&P, 43400, NULL, NULL, 0, 0);
    CHECK(up, "W437: Tunnelpaar fuer den Chatkanal steht");
    if (up) {
        loctun_set_chat(P.B.tun, (uint16_t)LCH_PORT_GP, w437_cb);
        len = lch_build(pkt, sizeof pkt, 0x1234u, 1u, (const uint8_t *)"Hallo", 5);
        CHECK(loctun_dgram(P.A.tun, INADDR_BROADCAST, (uint16_t)LCH_PORT_GP, (uint16_t)LCH_PORT_GP, (const char *)pkt,
                           len) == len, "W437: SBCH an alle verbundenen Mitspieler angenommen");
        w437_wait(&s_w437_n, 1, 2000);
        Sleep(300); /* Kopien der Redundanz abwarten */
        CHECK(s_w437_n == 1 && s_w437_ok == 1 && s_w437_len == len,
              "W437: SBCH kommt beim Mitspieler genau einmal und unveraendert an (Kopien entdoppelt)");
        for (i = 0; i < 20; i++) { /* Flut: Transport-Bremse 4/s, Burst 8 */
            len = lch_build(pkt, sizeof pkt, 0x1234u, (uint32_t)(i + 2), (const uint8_t *)"Hallo", 5);
            loctun_dgram(P.A.tun, INADDR_BROADCAST, (uint16_t)LCH_PORT_GP, (uint16_t)LCH_PORT_GP, (const char *)pkt, len);
        }
        Sleep(800);
        n1 = s_w437_n - 1;
        {
            char m[160];
            _snprintf_s(m, sizeof m, _TRUNCATE, "W437: Flut von 20 Chatpaketen gebremst (%ld zugestellt, erwartet 7..12)", n1);
            CHECK(n1 >= 7 && n1 <= 12, m);
        }
        bad0 = loctun_get_stats(P.A.tun)->bad;
        len = lch_build(pkt, sizeof pkt, 0x99u, 1u, (const uint8_t *)"Hallo", 5);
        loctun_dgram(P.B.tun, INADDR_BROADCAST, (uint16_t)LCH_PORT_GP, (uint16_t)LCH_PORT_GP, (const char *)pkt, len);
        Sleep(400);
        CHECK(loctun_get_stats(P.A.tun)->bad > bad0 && loctun_get_stats(P.A.tun)->guard == 0,
              "W437: ohne Chat-Empfaenger verworfen (Port nicht gebunden, nie an das Spiel, kein Gastfilter-Verstoss)");
        loctun_set_chat(P.B.tun, (uint16_t)LCH_PORT_GP, NULL);
    }
    tun_pair_stop(&P);
}

/* ---------- W440 LOC-LOBBY-MODES: Spielmodus der Lobby (Protokoll im Transport, Durchsetzungsregel) ---------- */
static void w440_las_tests(void)
{
    int src = -1, m, loc, net, srv, lob, tst;
    /* Codec: nur genau "sim"/"arcade" (wie der Dienst) */
    CHECK(las_parse("sim") == LAS_SIM && las_parse("arcade") == LAS_ARCADE, "W440: Modus sim/arcade erkannt");
    CHECK(!las_parse("") && !las_parse("SIM") && !las_parse("Arcade") && !las_parse("arcade ") && !las_parse("free") &&
              !las_parse(NULL) && !las_parse("arcadex"),
          "W440: andere Werte ungueltig (Gross/Klein, Leerzeichen, leer, NULL)");
    /* SB: nie veraendert */
    m = las_effective(0, 1, 1, LAS_SIM, LAS_SIM, &src);
    CHECK(m == LAS_FREE && src == LAS_SRC_SB && las_value(m, 2) == 2 && las_value(m, 1) == 1, "W440: Steel Battalion unveraendert");
    /* LoC ohne Netz: eigene Einstellung */
    m = las_effective(1, 0, 0, 0, 0, &src);
    CHECK(m == LAS_FREE && src == LAS_SRC_OFFLINE && las_value(m, 1) == 1, "W440: LoC ohne Netz = eigene Einstellung");
    /* Lobby sim/arcade */
    m = las_effective(1, 1, 1, LAS_SIM, 0, &src);
    CHECK(m == LAS_SIM && src == LAS_SRC_LOBBY && las_value(m, 2) == 0 && las_value(m, 1) == 0, "W440: Sim-Lobby schaltet Hilfen ab");
    m = las_effective(1, 1, 1, LAS_ARCADE, 0, &src);
    CHECK(m == LAS_ARCADE && src == LAS_SRC_LOBBY && las_value(m, 2) == 2 && las_value(m, 0) == 0 && las_value(m, 1) == 1,
          "W440: Arcade-Lobby laesst die eigene Einstellung (nichts erzwungen)");
    /* ohne Lobby-Angabe: Sim; Testschluessel nur ohne Treffpunkt und nie neben einer Lobby */
    m = las_effective(1, 1, 1, 0, LAS_ARCADE, &src);
    CHECK(m == LAS_SIM && src == LAS_SRC_NOLOBBY, "W440: Treffpunkt ohne Lobby = Sim, Testschluessel wirkungslos");
    m = las_effective(1, 1, 0, 0, 0, &src);
    CHECK(m == LAS_SIM && src == LAS_SRC_NOLOBBY, "W440: System Link ohne Treffpunkt = Sim");
    m = las_effective(1, 1, 0, 0, LAS_ARCADE, &src);
    CHECK(m == LAS_ARCADE && src == LAS_SRC_TEST, "W440: Testschluessel ohne Treffpunkt");
    m = las_effective(1, 1, 1, LAS_SIM, LAS_ARCADE, &src);
    CHECK(m == LAS_SIM && src == LAS_SRC_LOBBY, "W440: Lobby-Modus geht vor dem Testschluessel");
    /* vollstaendige Tabelle: in Sim nie eine Hilfe, sonst immer genau die eigene Einstellung */
    {
        int bad = 0, cfgv;
        for (loc = 0; loc < 2; loc++)
            for (net = 0; net < 2; net++)
                for (srv = 0; srv < 2; srv++)
                    for (lob = -1; lob < 4; lob++)
                        for (tst = -1; tst < 4; tst++)
                            for (cfgv = 0; cfgv < 3; cfgv++) {
                                m = las_effective(loc, net, srv, lob, tst, NULL);
                                if (m != LAS_FREE && m != LAS_SIM && m != LAS_ARCADE) bad++;
                                if (las_value(m, cfgv) != (m == LAS_SIM ? 0 : cfgv)) bad++;
                                if (!loc && m != LAS_FREE) bad++;
                                if (loc && net && m == LAS_FREE) bad++;              /* LoC online nie "frei" */
                                if (loc && net && m == LAS_ARCADE && lob != LAS_ARCADE && !(lob != LAS_SIM && !srv && tst == LAS_ARCADE)) bad++;
                            }
        CHECK(bad == 0, "W440: Modus-Tabelle (600 Faelle: Sim = 0, sonst eigene Einstellung, Arcade nur aus Lobby/Test)");
    }
    CHECK(strcmp(las_name(LAS_SIM), "sim") == 0 && strcmp(las_name(LAS_ARCADE), "arcade") == 0, "W440: Namen fuer Log/Overlay");
    /* W870 LOBBY-NAMES: normale Lobby ohne Marke, Hilfen = ASSISTS; Kampagne/Live immer normal */
    CHECK(!las_tag(LAS_SIM) && !las_tag(LAS_FREE) && !las_tag(3) && las_tag(LAS_ARCADE) && strcmp(las_tag(LAS_ARCADE), "ASSISTS") == 0,
          "W870: Marke nur fuer Lobbys mit Hilfen (ASSISTS), normale ohne");
    CHECK(las_lobby_mode("arcade", 0) == LAS_ARCADE && las_lobby_mode("sim", 0) == LAS_SIM && las_lobby_mode(NULL, 0) == LAS_SIM &&
              las_lobby_mode("ARCADE", 0) == LAS_SIM && las_lobby_mode("", 0) == LAS_SIM,
          "W870: Lobby-Modus aus play_mode (nur genau arcade, sonst normal)");
    CHECK(las_lobby_mode("arcade", 1) == LAS_SIM && las_lobby_mode("sim", 1) == LAS_SIM && las_lobby_mode(NULL, 1) == LAS_SIM,
          "W870: Live/Kampagne immer normal, auch mit play_mode arcade");
    {
        int bad = 0, cfgv;
        for (tst = -1; tst < 4; tst++)
            for (cfgv = 0; cfgv < 3; cfgv++) { /* Kampagne: Treffpunkt aktiv, Lobby live, Host-Schalter/Testschluessel beliebig */
                m = las_effective(1, 1, 1, las_lobby_mode("arcade", 1), tst, NULL);
                if (m != LAS_SIM || las_value(m, cfgv) != 0) bad++;
                m = las_effective(1, 1, 1, las_lobby_mode(NULL, 1), tst, NULL);
                if (m != LAS_SIM || las_value(m, cfgv) != 0) bad++;
            }
        CHECK(bad == 0, "W870: Kampagne nie mit Hilfen (Testschluessel 5 Werte x Einstellung 3 x play_mode 2)");
    }
}

static void w440_mode_tun_tests(void)
{
    locnet G;
    loctun_cfg c;
    char out[8192];
    int i, pass;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL); /* kein Pin -> nur Einspeisung, keine Verbindung */
    for (pass = 0; pass < 2; pass++) { /* 0 = Standard (sim), 1 = Host waehlt arcade */
        if (!locnet_init(&G, "127.0.0.59", 47800 + pass * 40, "none", 10, lg)) {
            CHECK(0, "W440: Instanz startet");
            return;
        }
        loctun_cfg_default(&c);
        c.port = (uint16_t)(47890 + pass);
        c.proxy_base = (uint16_t)(22100 + pass * 200); /* W878: -26000 (dynamischer Bereich ab 49152) */
        c.allow_public = 1;
        strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44998");
        strcpy_s(c.vis, sizeof c.vis, "public");
        strcpy_s(c.pilot, sizeof c.pilot, "Host");
        if (pass) strcpy_s(c.play_mode, sizeof c.play_mode, "arcade");
        G.tun = loctun_start(&c, &G, NULL, lg);
        CHECK(G.tun && loctun_test_line(G.tun, 7, NULL, out, sizeof out) == 1, "W440: oeffentlicher Modus");
        if (!G.tun) {
            locnet_shutdown(&G);
            return;
        }
        CHECK(loctun_play_mode(G.tun) == 0, "W440: vor der Lobby kein Modus");
        InterlockedExchange(&G.pub_w[0], (LONG)(0u | (1u << 8) | (5u << 16) | (5u << 24)));
        InterlockedExchange(&G.pub_w[1], (LONG)(0u | (2u << 8)));
        InterlockedExchange(&G.pub_w[2], (LONG)(0x22u | (1u << 8) | 0x1000000u));
        InterlockedExchange(&G.pub_bots, pass ? 3 : 0); /* W689: Bots des Hosts fuer die Lobbyliste */
        for (i = 0; i < 30 && !strstr(out, "lobby_create"); i++) {
            loctun_test_line(G.tun, 0, NULL, out, sizeof out);
            if (!strstr(out, "lobby_create")) Sleep(100);
        }
        CHECK(strstr(out, "\"t\":\"lobby_create\"") &&
                  strstr(out, pass ? "\"play_mode\":\"arcade\"," : "\"play_mode\":\"sim\",") && strstr(out, "\"rules\":{"),
              pass ? "W440: Host arcade -> lobby_create mit play_mode arcade" : "W440: Standard -> lobby_create mit play_mode sim");
        CHECK(strstr(out, pass ? "\"bots\":3}" : "\"bots\":0}") != NULL,
              pass ? "W689: lobby_create meldet 3 Bots des Hosts" : "W689: lobby_create ohne Bots meldet bots 0");
        /* lobby_state: Modus der Lobby uebernehmen (der Dienst sendet ihn jedem Mitglied) */
        loctun_test_line(G.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"play_mode\":\"arcade\",\"members\":[{\"client_id\":7,"
                                   "\"pilot\":\"Host\",\"controller\":\"pad\",\"host\":true}],\"visibility\":\"public\"}}", out, sizeof out);
        CHECK(loctun_play_mode(G.tun) == LAS_ARCADE, "W440: lobby_state play_mode arcade -> arcade");
        loctun_test_line(G.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"play_mode\":\"sim\",\"members\":[]}}", out, sizeof out);
        CHECK(loctun_play_mode(G.tun) == LAS_SIM, "W440: lobby_state play_mode sim -> sim");
        loctun_test_line(G.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"play_mode\":\"arcade\",\"members\":[]}}", out, sizeof out);
        loctun_test_line(G.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"members\":[]}}", out, sizeof out);
        CHECK(loctun_play_mode(G.tun) == LAS_SIM, "W440: Feld fehlt (aelterer Dienst) -> sim");
        /* W870: Xbox-Live-Session (Kampagne/Quick Match) immer normal, auch wenn der Dienst arcade meldet */
        loctun_test_line(G.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"mode\":\"live\",\"play_mode\":\"arcade\",\"members\":[]}}",
                         out, sizeof out);
        CHECK(loctun_play_mode(G.tun) == LAS_SIM, "W870: lobby_state mode live + play_mode arcade -> normal (Kampagne)");
        loctun_test_line(G.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"mode\":\"syslink\",\"play_mode\":\"arcade\",\"members\":[]}}",
                         out, sizeof out);
        CHECK(loctun_play_mode(G.tun) == LAS_ARCADE, "W870: System-Link-Lobby mit Hilfen bleibt ASSISTS");
        {
            static const char *const bad[] = { "\"ARCADE\"", "\"arcade \"", "1", "true", "null", "[\"arcade\"]", "{\"m\":1}",
                                               "\"\"", "\"arcadearcadearcadearcade\"" };
            int k, ok = 1;
            char line[400];
            for (k = 0; k < (int)(sizeof bad / sizeof bad[0]); k++) {
                loctun_test_line(G.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"play_mode\":\"arcade\",\"members\":[]}}", out,
                                 sizeof out);
                _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"play_mode\":%s,\"members\":[]}}",
                            bad[k]);
                loctun_test_line(G.tun, 0, line, out, sizeof out);
                if (loctun_play_mode(G.tun) != LAS_SIM) ok = 0;
            }
            CHECK(ok, "W440: ungueltiger play_mode (9 Formen) -> sim (fail closed)");
        }
        loctun_test_line(G.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":99,\"play_mode\":\"arcade\",\"members\":[]}}", out, sizeof out);
        loctun_test_line(G.tun, 0, "{\"t\":\"lobby_closed\",\"lobby_id\":99}", out, sizeof out);
        CHECK(loctun_play_mode(G.tun) == 0, "W440: Lobby geschlossen -> kein Modus (wirksam Sim)");
        InterlockedExchange(&G.pub_w[2], 0);
        locnet_shutdown(&G);
    }
}

/* ---------- W443 LOC-LOBBY-LIST: Modus/Ping je Zeile der Suchliste (Zuordnung ueber die XNKID) ---------- */
static void w443_entry(uint8_t e[LLV_ENTRY], int lid)
{
    uint8_t d[100];
    memset(d, 0, sizeof d); /* Aufbau wie pub_hostinfo (loc_tun.c), das Spiel kopiert ab +0xC 0x58 B */
    d[0] = 2;
    d[0x0C] = 0;
    memcpy(d + 0x0D, "SBP", 3);
    d[0x10] = (uint8_t)lid; d[0x11] = (uint8_t)(lid >> 8); d[0x12] = (uint8_t)(lid >> 16); d[0x13] = (uint8_t)(lid >> 24);
    memcpy(d + 0x14, "SBPUBLIC", 8);
    memcpy(d + 0x1C, d + 0x10, 4);
    memcpy(e, d + 0x0C, LLV_ENTRY);
}

/* W541 MENU-WIDGET: reine Teile (Antwort pruefen, Feldbesitz gegen unabhaengige Python-Uebertragung der Seite, Front, Seiten) */
/* W885 LOC-XBE-CLEAN: Vergabe-Tabellen der Kampagnenkarte aus loc.xbe (SB_LOC_XBE) wie im Spiel aus LMI_TAB_VA.
 * 1 = gesetzt, 0 = keine XBE bzw. Block weicht ab. */
static int w541_tabs_from_xbe(void)
{
    char path[512];
    size_t pl = 0, n = 0;
    FILE *f = NULL;
    uint8_t *x = NULL, *b = (uint8_t *)malloc(LMI_TAB_LEN);
    int ok = 0;
    if (lmi_tabs_ok()) ok = 1;
    else if (b && !getenv_s(&pl, path, sizeof path, "SB_LOC_XBE") && pl > 0 && fopen_s(&f, path, "rb") == 0 && f) {
        fseek(f, 0, SEEK_END);
        n = (size_t)ftell(f);
        fseek(f, 0, SEEK_SET);
        x = (uint8_t *)malloc(n ? n : 1);
        if (x && fread(x, 1, n, f) != n) n = 0;
        fclose(f);
        ok = x && w824_xbe_read(x, n, LMI_TAB_VA, b, LMI_TAB_LEN) && lmi_tabs_set(b, LMI_TAB_LEN);
    }
    free(x);
    free(b);
    return ok;
}

static void w541_unit_tests(void)
{
    static const struct { int inf[3], join[3], turn; const char *own; } kOwn[] = {
        { { 34, 41, 25 }, { 1, 1, 3 }, 4,
          "2222222222000022222221000000222221110000022221111100000011111111100000011111111110000011111111100011111" },
        { { 50, 50, 0 }, { 1, 1, 3 }, 2,
          "0111000011000000001111000000001111110000000111111100000001111111100000001111111110000001111111100011111" },
        { { 1, 46, 53 }, { 1, 1, 1 }, 5, /* mit kosmetischem Tausch (1 %, 46 %) */
          "2222222222222222222221222222222221112222222222111100222222211111122112211111111112111111111111111111111" },
        { { 20, 30, 0 }, { 1, 1, 3 }, 1,
          "..........0000.......10000.......111000......11111000......111111000......111111100......11111100...111" },
    };
#define W541_EMPTY "\"qm\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]},\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}"
#define W541_SL0 "\"sl\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}"
    static const char *const bad[] = {
        "{\"t\":\"menu_info\",\"v\":1}",                                        /* ohne Bloecke */
        "{\"t\":\"lobby_list\",\"v\":1,\"lobbies\":{}}",                        /* anderer Typ */
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{\"sl\":{\"n\":1,\"open\":1,\"w\":1,\"e\":[[\"A\",1,1,4,0]]}," W541_EMPTY "}}",   /* 5 Felder */
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{\"sl\":{\"n\":1,\"open\":1,\"w\":1,\"e\":[[\"A\",7,1,4,0,0]]}," W541_EMPTY "}}", /* Modus 7 */
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{\"sl\":{\"n\":1,\"open\":1,\"w\":true,\"e\":[]}," W541_EMPTY "}}",              /* true */
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{\"sl\":{\"n\":1,\"open\":2,\"w\":1,\"e\":[]}," W541_EMPTY "}}",                 /* open > n */
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},\"camp\":{\"id\":\"BAD\",\"name\":\"x\",\"round\":1,"
        "\"turn\":1,\"turns\":8,\"end\":0,\"inf\":[1,2,3],\"join\":[1,1,1],\"sec\":[]}}", /* Kampagnen-Id gross */
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},\"camp\":{\"id\":\"a\",\"name\":\"x\",\"round\":1,"
        "\"turn\":1,\"turns\":8,\"end\":0,\"inf\":[1,2,3],\"join\":[1,1,1],\"sec\":[[1,0,0,0,0,0,0],[1,0,0,0,0,0,0]]}}", /* doppelt */
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},\"camp\":{\"id\":\"a\",\"name\":\"x\",\"round\":1,"
        "\"turn\":1,\"turns\":8,\"end\":0,\"inf\":[1,2,300],\"join\":[1,1,1],\"sec\":[]}}", /* Einfluss > 100 */
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},\"camp\":{\"id\":\"a\",\"name\":\"x\",\"round\":1,"
        "\"turn\":1,\"turns\":8,\"end\":0,\"inf\":[1,2],\"join\":[1,1,1],\"sec\":[]}}", /* 2 Seiten */
    };
    static const char six[] =
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{\"sl\":{\"n\":9,\"open\":9,\"w\":9,\"e\":[[\"A\",1,1,4,0,0],[\"B\",1,1,4,0,0],"
        "[\"C\",1,1,4,0,0],[\"D\",1,1,4,0,0],[\"E\",1,1,4,0,0],[\"F\",1,1,4,0,0]]}," W541_EMPTY "}}";
    static const char ctl[] =
        "{\"t\":\"menu_info\",\"v\":2,\"lobbies\":{\"sl\":{\"n\":1,\"open\":1,\"w\":1,\"e\":[[\"Ev\\nil\\tName1234567890\",1,1,4,0,0]]},"
        W541_EMPTY "},\"camp\":null,\"extra\":[1,2]}";
    lmi_info mi;
    lmi_camp c;
    int8_t own[LTG_NCELL];
    uint16_t fr[LTG_NEDGE];
    char txt[LTG_NCELL + 1], cd[32];
    int i, k, ok, nf;
    for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++)
        CHECKF(!lmi_parse(bad[i], bad[i] + strlen(bad[i]), &mi), "W541: ungueltige menu_info-Antwort %d verworfen", i);
    CHECK(!lmi_parse(six, six + strlen(six), &mi), "W541: mehr als 5 Eintraege je Block -> verworfen");
    ok = lmi_parse(ctl, ctl + strlen(ctl), &mi);
    for (k = 0, i = 0; ok && mi.b[0].e[0].host[i]; i++) k |= (unsigned char)mi.b[0].e[0].host[i] < 0x20;
    CHECK(ok && !k && strlen(mi.b[0].e[0].host) <= 16 && mi.camp_state == -1,
          "W541: Steuerzeichen im Namen ersetzt, Laenge <= 16, camp null = Dienst ohne Kampagne, Zusatzfelder/v2 ok");
    { /* W870: Xbox-Live-Bloecke (Quick Match, Kampagnenraeume) nie mit Hilfen markiert, System Link schon */
        static const char lv[] =
            "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{\"sl\":{\"n\":2,\"open\":2,\"w\":2,\"e\":[[\"A\",2,1,4,0,0],[\"B\",1,1,4,0,0]]},"
            "\"qm\":{\"n\":1,\"open\":1,\"w\":1,\"e\":[[\"C\",2,1,4,0,0]]},\"cr\":{\"n\":2,\"open\":2,\"w\":2,\"e\":[[\"D\",2,1,4,0,0],"
            "[\"E\",0,1,4,0,0]]}}}";
        ok = lmi_parse(lv, lv + strlen(lv), &mi);
        CHECK(ok && mi.b[0].e[0].mode == LMI_MODE_ARCADE && mi.b[0].e[1].mode == LMI_MODE_SIM && mi.b[1].e[0].mode == LMI_MODE_SIM &&
                  mi.b[2].e[0].mode == LMI_MODE_SIM && mi.b[2].e[1].mode == LMI_MODE_NONE,
              "W870: menu_info - Live/Kampagne immer normal, System Link mit Hilfen bleibt ASSISTS");
    }
    { /* W885 LOC-XBE-CLEAN: Vergabe-Tabellen nur aus dem Spiel; ohne sie nur die Basisfelder, fremder Block abgelehnt */
        static uint8_t z[LMI_TAB_LEN];
        memset(&c, 0, sizeof c);
        c.turn = 1;
        c.join[0] = c.join[1] = c.join[2] = 1;
        c.inf[0] = 34;
        c.inf[1] = 41;
        c.inf[2] = 25;
        if (!lmi_tabs_ok()) {
            lmi_owners(&c, own);
            for (ok = 1, k = 0; k < LTG_NCELL; k++)
                ok &= own[k] == (k == LTG_BASE_HSD ? 0 : k == LTG_BASE_PRF ? 1 : k == LTG_BASE_RB ? 2 : -1);
            CHECK(ok, "W885: ohne Vergabe-Tabellen des Spiels nur die Basisfelder (keine Spieldaten im Client)");
        }
        CHECK(!lmi_tabs_set(z, LMI_TAB_LEN) && !lmi_tabs_set(z, 16) && !lmi_tabs_set(NULL, LMI_TAB_LEN),
              "W885: Tabellenblock mit falscher Pruefsumme/Laenge abgelehnt");
    }
    if (!w541_tabs_from_xbe()) {
        printf("  W541 Feldbesitz/Front: uebersprungen (SB_LOC_XBE nicht gesetzt oder Tabellen weichen ab)\n");
    } else {
        for (i = 0; i < (int)(sizeof kOwn / sizeof kOwn[0]); i++) {
            memset(&c, 0, sizeof c);
            for (k = 0; k < 3; k++) {
                c.inf[k] = kOwn[i].inf[k];
                c.join[k] = kOwn[i].join[k];
            }
            c.turn = kOwn[i].turn;
            lmi_owners(&c, own);
            for (k = 0; k < LTG_NCELL; k++) txt[k] = own[k] < 0 ? '.' : (char)('0' + own[k]);
            txt[LTG_NCELL] = 0;
            CHECKF(strcmp(txt, kOwn[i].own) == 0, "W541: Feldbesitz %d/%d/%d Zug %d wie die Seite (forceOwners)", c.inf[0],
                   c.inf[1], c.inf[2], c.turn);
        }
        memset(&c, 0, sizeof c);
        c.turn = 1;
        c.join[0] = c.join[1] = c.join[2] = 1;
        c.inf[0] = 100;
        lmi_owners(&c, own);
        CHECK(lmi_front(own, fr, LTG_NEDGE) > 0, "W541: 100 Prozent HSD -> Basisfelder PRF/RB bilden Fronten");
        c.inf[0] = 34;
        c.inf[1] = 41;
        c.inf[2] = 25;
        lmi_owners(&c, own);
        nf = lmi_front(own, fr, LTG_NEDGE);
        for (ok = 1, i = 0; i < nf; i++) {
            int a = ltg_edges[fr[i] * 6], b = ltg_edges[fr[i] * 6 + 1];
            ok &= own[a] >= 0 && own[b] >= 0 && own[a] != own[b];
        }
        CHECKF(nf > 10 && nf < LTG_NEDGE && ok, "W541: Frontkanten nur zwischen zwei verschiedenen Seiten (%d)", nf);
    }
    CHECK(lmi_mission(4, 1) == 10 && lmi_mission(8, 3) == 24 && lmi_mission(9, 1) == 0 && lmi_mission(1, 4) == 0,
          "W541: Sektor -> Missionsort (Zug, Platz)");
    lmi_countdown(2 * 86400 + 5 * 3600 + 14 * 60 + 9, cd, (int)sizeof cd);
    ok = strcmp(cd, "2d 05:14:09") == 0;
    lmi_countdown(59, cd, (int)sizeof cd);
    ok &= strcmp(cd, "00:00:59") == 0;
    lmi_countdown(0, cd, (int)sizeof cd);
    ok &= strcmp(cd, "due") == 0;
    lmi_countdown(-1, cd, (int)sizeof cd);
    CHECK(ok && cd[0] == 0, "W541: Countdown-Text");
    CHECK(lw_menu_screen_from(5, LW_TID_CONNECT, 3, LW_MODE_NONE, 0) == LW_SCR_CONNECT &&
              lw_menu_screen_from(8, LW_TID_MAIN, 7, LW_MODE_SL, 0) == 1 &&
              lw_menu_screen_from(8, LW_TID_MATCH, 2, LW_MODE_SL, 0) == 2 && lw_menu_screen_from(8, 0x3A3, 13, LW_MODE_SL, 0) == 0 &&
              lw_menu_screen_from(1, 0, 0, LW_MODE_NONE, 0) == 0 && lw_menu_screen_from(0x2C, 0, 0, LW_MODE_SL, 0) == 0,
          "W541: Seiten der Uebersicht: Verbindungsmenue, MAIN MENU, MatchMaking; nie Lobby/Titel/Mission");
    /* W557 MENU-WIDGET-2: Modus aus [G+0x5179]/[G+4], Seiten je Modus (Werte aus dem Laufzeit-Zensus c1/k1) */
    CHECK(lw_mode_from(1, 1) == LW_MODE_SL && lw_mode_from(1, 0) == LW_MODE_SL && lw_mode_from(2, 1) == LW_MODE_MP &&
              lw_mode_from(2, 0) == LW_MODE_CAMP && lw_mode_from(0, 0) == LW_MODE_NONE && lw_mode_from(2, 7) == LW_MODE_NONE &&
              lw_mode_from(-1, -1) == LW_MODE_NONE,
          "W557: Modus System Link / Mission Play / Kampagne aus Verbindungsart und Free-Mission-Byte");
    CHECK(lw_menu_screen_from(5, 0, 0, LW_MODE_NONE, 0) == 0 && lw_menu_screen_from(5, LW_TID_CONNECT, 3, LW_MODE_MP, 1) == 0 &&
              lw_menu_screen_from(5, LW_TID_LIVE_MENU, 2, LW_MODE_CAMP, 1) == LW_SCR_LIVE &&
              lw_menu_screen_from(5, LW_TID_LIVE_MENU, 2, LW_MODE_CAMP, 0) == 0,
          "W557: Szene 5 - CONNECTION TYPE nur ausserhalb des Live-Flusses (Kontenauswahl = Dialog), Live-Hauptmenue 0x160/2");
    CHECK(lw_menu_screen_from(8, LW_TID_MAIN, 7, LW_MODE_MP, 1) == LW_SCR_MP &&
              lw_menu_screen_from(8, LW_TID_LIVE_MATCH, 3, LW_MODE_MP, 1) == LW_SCR_MP &&
              lw_menu_screen_from(8, LW_TID_MATCH, 2, LW_MODE_MP, 1) == 0 && lw_menu_screen_from(8, 0x1B5, 25, LW_MODE_MP, 1) == 0 &&
              lw_menu_screen_from(8, 0x3A3, 18, LW_MODE_MP, 1) == 0 && lw_menu_screen_from(8, 0x164, 4, LW_MODE_MP, 1) == 0,
          "W557: Mission Play - MAIN MENU und Live-MatchMaking (3 Zeilen); Missionswahl, Lobby, Pilotwahl nicht");
    CHECK(lw_menu_screen_from(8, LW_TID_MAIN, 7, LW_MODE_CAMP, 1) == LW_SCR_CAMP &&
              lw_menu_screen_from(8, LW_TID_LIVE_MATCH, 3, LW_MODE_CAMP, 1) == LW_SCR_CAMP &&
              lw_menu_screen_from(LW_SCENE_NEUTRAL, LW_TID_NEUTRAL, 4, LW_MODE_CAMP, 1) == LW_SCR_CAMP &&
              lw_menu_screen_from(LW_SCENE_NEUTRAL, LW_TID_NEUTRAL, 4, LW_MODE_MP, 1) == 0 &&
              lw_menu_screen_from(LW_SCENE_NEUTRAL, 0x1B8, 4, LW_MODE_CAMP, 1) == 0 && lw_menu_screen_from(8, 0x163, 4, LW_MODE_CAMP, 1) == 0 &&
              lw_menu_screen_from(8, LW_TID_MAIN, 7, LW_MODE_NONE, 1) == 0,
          "W557: Kampagne - MAIN MENU, NEUTRAL ZONE (Szene 10), CHAT ROOM; andere Seiten bzw. unbekannter Modus nicht");
    CHECK(lw_screen_content(LW_SCR_CONNECT) == (LW_C_SL | LW_C_QM | LW_C_CR | LW_C_MAP | LW_C_BIG) &&
              lw_screen_content(1) == LW_C_SL && lw_screen_content(2) == LW_C_SL && lw_screen_content(LW_SCR_MP) == LW_C_QM &&
              lw_screen_content(LW_SCR_CAMP) == (LW_C_CR | LW_C_MAP) &&
              lw_screen_content(LW_SCR_LIVE) == (LW_C_QM | LW_C_CR | LW_C_MAP) && lw_screen_content(0) == 0u,
          "W557: Inhalte je Seite - CONNECTION TYPE alles gross, System Link nur sl, Mission Play nur qm, Kampagne cr + Karte");
    CHECK(lmi_want_camp(2, 0.0, 1000.0, 60000.0) && !lmi_want_camp(1, 0.0, 1000.0, 60000.0) &&
              !lmi_want_camp(0, 0.0, 1000.0, 60000.0) && !lmi_want_camp(2, 1000.0, 30000.0, 60000.0) &&
              lmi_want_camp(2, 1000.0, 61000.0, 60000.0),
          "W557: Kampagne nur anfragen, wenn die Karte sichtbar ist (hoechstens 1x/min)");
    { /* W790 CAMP-AVAILABLE (#209): Pilotenzahlen in menu_info, Anzeige-Entscheidung, Seite aus GetUserInfo */
        static const char av_ok[] = "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},"
                                    "\"avail\":{\"free\":[3,1,1,0],\"lobby\":[1,0,0,1],\"battle\":[2,1,1,0]}}";
        static const char av_zero[] = "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},"
                                      "\"avail\":{\"free\":[0,0,0,0],\"lobby\":[0,0,0,0],\"battle\":[0,0,0,0]}}";
        static const char av_old[] = "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "}}";
        static const char *const av_bad[] = {
            "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},"
            "\"avail\":{\"free\":[3,1,1],\"lobby\":[0,0,0,0],\"battle\":[0,0,0,0]}}", /* 3 Felder */
            "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},"
            "\"avail\":{\"free\":[1,1,1,0],\"lobby\":[0,0,0,0],\"battle\":[0,0,0,0]}}", /* Seiten > Summe */
            "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},"
            "\"avail\":{\"free\":[-1,0,0,0],\"lobby\":[0,0,0,0],\"battle\":[0,0,0,0]}}", /* negativ */
            "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},"
            "\"avail\":{\"free\":[0,0,0,0],\"lobby\":[0,0,0,0]}}", /* battle fehlt */
            "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},"
            "\"avail\":{\"free\":[100001,0,0,0],\"lobby\":[0,0,0,0],\"battle\":[0,0,0,0]}}", /* zu gross */
            "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},\"avail\":[1,2,3]}", /* kein Objekt */
            "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W541_SL0 "," W541_EMPTY "},"
            "\"avail\":{\"free\":[true,0,0,0],\"lobby\":[0,0,0,0],\"battle\":[0,0,0,0]}}", /* true */
        };
        wchar_t sd[64];
        uint8_t uf[4 + 20 + 32];
        lmi_info m2;
        for (i = 0; i < (int)(sizeof av_bad / sizeof av_bad[0]); i++)
            CHECKF(!lmi_parse(av_bad[i], av_bad[i] + strlen(av_bad[i]), &m2), "W790: ungueltige Pilotenzahlen %d -> Antwort verworfen", i);
        ok = lmi_parse(av_ok, av_ok + strlen(av_ok), &m2);
        CHECK(ok && m2.avail_state == 1 && m2.avail.n[LMI_AV_FREE][0] == 3 && m2.avail.n[LMI_AV_FREE][2] == 1 &&
                  m2.avail.n[LMI_AV_LOBBY][3] == 1 && m2.avail.n[LMI_AV_BATTLE][0] == 2 && lmi_avail_show(&m2) == 3 &&
                  lmi_avail_total(&m2) == 6,
              "W790: Pilotenzahlen frei/Lobby/Gefecht je Seite gelesen, Anzeige 3 frei, 6 gesamt");
        lmi_avail_sides(&m2, LMI_AV_FREE, sd, 64);
        CHECK(wcscmp(sd, L"HSD 1 \u00B7 PRF 1") == 0, "W790: Seiten nur mit Piloten (RB 0 fehlt), ohne Seite nur in der Summe");
        lmi_avail_sides(&m2, LMI_AV_LOBBY, sd, 64);
        CHECK(wcscmp(sd, L"RB 1") == 0, "W790: eine Seite ohne Trenner");
        ok = lmi_parse(av_zero, av_zero + strlen(av_zero), &m2);
        lmi_avail_sides(&m2, LMI_AV_FREE, sd, 64);
        CHECK(ok && lmi_avail_show(&m2) == LMI_AVS_ZERO && lmi_avail_total(&m2) == 0 && sd[0] == 0,
              "W790: niemand da -> 0-Fall (\"No other pilots available right now\")");
        ok = lmi_parse(av_old, av_old + strlen(av_old), &m2);
        CHECK(ok && m2.avail_state == 0 && lmi_avail_show(&m2) == LMI_AVS_NONE && lmi_avail_show(NULL) == LMI_AVS_NONE,
              "W790: alter Dienst (Feld fehlt) -> Antwort gueltig, Anzeige aus");
        CHECK(lmi_presence_want(1, 1, 2) == 2 && lmi_presence_want(0, 1, 2) == -1 && lmi_presence_want(1, 0, 2) == -1 &&
                  lmi_presence_want(1, 1, -1) == -1 && lmi_presence_want(1, 1, -9) == -1 && lmi_presence_want(1, 1, 0) == 0 &&
                  lmi_presence_want(1, 1, 4) == -1,
              "W790: Anwesenheit nur im Live-Fluss, mit Ticket und gelistetem Piloten (Seite 0..3)");
        CHECK(lmi_presence_step(2, -9, 0, 120000) == 2 && lmi_presence_step(2, 2, 1000, 120000) == -2 &&
                  lmi_presence_step(2, 2, 120000, 120000) == 2 && lmi_presence_step(3, 2, 10, 120000) == 3 &&
                  lmi_presence_step(-1, 2, 10, 120000) == -1 && lmi_presence_step(-1, -1, 10, 120000) == -2 &&
                  lmi_presence_step(-1, -9, 10, 120000) == -2,
              "W790: melden bei Wechsel und alle 120 s, verlassen einmal, sonst nichts");
        memset(uf, 0, sizeof uf);
        uf[0] = 50; /* Laenge 50 >= 18 */
        uf[2] = 0x21;
        uf[3] = 0x20;
        uf[4] = 0;           /* gelistet */
        memcpy(uf + 5, "SynthPilot", 10);
        uf[4 + 17] = 2;      /* PRF */
        CHECK(loccamp_user_side(uf, 54) == 2, "W790: GetUserInfo (0x2021) gelistet, Lager PRF -> Seite 2");
        uf[4 + 17] = 4;
        CHECK(loccamp_user_side(uf, 54) == 0, "W790: Lager JAR/sonst -> ohne Seite (0)");
        uf[4] = 1;
        CHECK(loccamp_user_side(uf, 54) == -1, "W790: nicht gelistet -> -1 (keine Anwesenheit)");
        uf[4] = 0;
        uf[2] = 0x40;
        CHECK(loccamp_user_side(uf, 54) == LOCCAMP_SIDE_SKIP, "W790: anderer Befehl (0x2040) -> uebergangen");
        uf[2] = 0x21;
        uf[0] = 10;
        CHECK(loccamp_user_side(uf, 14) == LOCCAMP_SIDE_SKIP && loccamp_user_side(uf, 3) == LOCCAMP_SIDE_SKIP &&
                  loccamp_user_side(NULL, 0) == LOCCAMP_SIDE_SKIP,
              "W790: zu kurz (Status 0 ohne Lager) bzw. unvollstaendig -> uebergangen");
        {   /* W924 I3: Item-Bestand des Piloten aus GetUserInfo (Pilotdaten 0x718 Byte, Bestand +0x21C) */
            static uint8_t pf[4 + 20 + 0x718];
            uint8_t st[LOCCAMP_N_ITEMS];
            const unsigned L = 20u + 0x718u;
            memset(pf, 0, sizeof pf);
            pf[0] = (uint8_t)L;
            pf[1] = (uint8_t)(L >> 8);
            pf[2] = 0x21;
            pf[3] = 0x20;
            pf[4 + 17] = 1;
            pf[4 + 18] = 0x18; /* u16 0x718 */
            pf[4 + 19] = 0x07;
            pf[4 + 20 + 0x21C + 15] = 1;
            pf[4 + 20 + 0x21C + 29] = 99;
            memset(st, 0xEE, sizeof st);
            CHECK(loccamp_user_items(pf, (int)sizeof pf, st) == 2 && st[15] == 1 && st[29] == 99 && st[0] == 0 && st[14] == 0,
                  "W924: Item-Bestand aus 0x2021 (Item 15 = 1, Item 29 = 99, sonst 0)");
            pf[4 + 20 + 0x21C + 15] = 0;
            pf[4 + 20 + 0x21C + 29] = 0;
            CHECK(loccamp_user_items(pf, (int)sizeof pf, st) == 0, "W924: gelistet ohne Items -> 0 Arten");
            pf[4] = 1;
            CHECK(loccamp_user_items(pf, (int)sizeof pf, st) == -1, "W924: nicht gelistet -> -1");
            pf[4] = 0;
            pf[4 + 18] = 0x30; /* Pilotdaten 0x230 < 0x21C + 30 */
            pf[4 + 19] = 0x02;
            CHECK(loccamp_user_items(pf, (int)sizeof pf, st) == -1, "W924: Pilotdaten zu kurz -> -1");
            pf[4 + 18] = 0x18;
            pf[4 + 19] = 0x08; /* 0x818 > Rahmen */
            CHECK(loccamp_user_items(pf, (int)sizeof pf, st) == -1, "W924: Pilotlaenge groesser als Rahmen -> -1");
            pf[4 + 19] = 0x07;
            CHECK(loccamp_user_items(pf, 100, st) == -1 && loccamp_user_items(NULL, 0, st) == -1 &&
                      loccamp_user_items(uf, 54, st) == -1,
                  "W924: unvollstaendiger Rahmen / anderer Rahmen -> -1");
        }
    }
#undef W541_EMPTY
#undef W541_SL0
}

/* W790 CAMP-AVAILABLE: Transport - menu_info fragt die Pilotenzahlen der eingestellten Kampagne beim Hosten (ohne
 * Widget), Antwort mit/ohne Zahlen, kaputte Zahlen verworfen; ohne Live-Fluss bzw. Ticket keine camp_presence; Fehler
 * zu camp_presence (ref cp) ist kein Lobby-Fehler. */
static void w790_avail_tun_tests(void)
{
    locnet G;
    loctun_cfg c;
    static char out[16384];
    lmi_info mi;
    unsigned age = 0;
    static const char ans[] = "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{\"sl\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]},"
                              "\"qm\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]},\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}},"
                              "\"avail\":{\"free\":[2,1,1,0],\"lobby\":[0,0,0,0],\"battle\":[1,0,0,1]},\"ref\":\"mi1\"}";
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL);
    if (!locnet_init(&G, "127.0.0.69", 23700, "none", 10, lg)) {
        CHECK(0, "W790: Instanz startet");
        return;
    }
    loctun_cfg_default(&c);
    c.port = 23790;
    c.proxy_base = 23800; /* W878: -26000 (dynamischer Bereich ab 49152) */
    c.allow_public = 1;
    c.live = 1;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44996");
    strcpy_s(c.pilot, sizeof c.pilot, "AvailA");
    G.tun = loctun_start(&c, &G, NULL, lg);
    if (!G.tun) {
        CHECK(0, "W790: Transport startet");
        locnet_shutdown(&G);
        return;
    }
    loctun_test_line(G.tun, 7, NULL, out, sizeof out);
    CHECK(!strstr(out, "menu_info") && !strstr(out, "camp_presence"), "W790: ohne Widget/Hosten keine Anfrage, keine Anwesenheit");
    loctun_avail_watch(G.tun, 1);
    loctun_test_line(G.tun, 7, NULL, out, sizeof out);
    CHECK(!strstr(out, "menu_info"), "W790: Hosten ohne eingestellte Kampagne -> keine Anfrage");
    loctun_avail_campaign(G.tun, "Bad Id");
    loctun_avail_campaign(G.tun, "steelbound-s1");
    loctun_test_line(G.tun, 7, NULL, out, sizeof out);
    CHECK(strstr(out, "\"t\":\"menu_info\"") && strstr(out, "\"avail\":\"steelbound-s1\"") && strstr(out, "\"camp\":false"),
          "W790: Hosten -> menu_info mit avail der Kampagne (ohne Kampagnenkarte)");
    loctun_test_line(G.tun, 7, ans, out, sizeof out);
    CHECK(!strstr(out, "menu_info"), "W790: binnen 15 s keine zweite Anfrage");
    memset(&mi, 0, sizeof mi);
    CHECK(loctun_menu_get(G.tun, &mi, &age) == LMI_OK && mi.avail_state == 1 && lmi_avail_show(&mi) == 2 &&
              mi.avail.n[LMI_AV_BATTLE][3] == 1,
          "W790: Antwort -> 2 frei (HSD 1, PRF 1), 1 RB im Gefecht");
    loctun_camp_side(G.tun, 2); /* Bruecke sah GetUserInfo PRF - aber nicht im Live-Fluss und ohne Ticket */
    loctun_test_line(G.tun, 7, NULL, out, sizeof out);
    CHECK(!strstr(out, "camp_presence"), "W790: ohne Live-Fluss/Ticket keine camp_presence");
    loctun_live_mode(G.tun, 1);
    loctun_test_line(G.tun, 7, NULL, out, sizeof out);
    CHECK(!strstr(out, "camp_presence"), "W790: im Live-Fluss, aber ohne Kampagnen-Ticket keine camp_presence");
    loctun_test_line(G.tun, 7, "{\"t\":\"error\",\"code\":\"not_found\",\"ref\":\"cp1\"}", out, sizeof out);
    CHECK(!strstr(out, "lobby_leave") && loctun_menu_get(G.tun, &mi, &age) == LMI_OK,
          "W790: Fehler zu camp_presence (ref cp) - kein Lobby-Fehler, Uebersicht bleibt");
    loctun_avail_watch(G.tun, 0);
    locnet_shutdown(&G);
}

#include "w846_k51_tests.h" /* W846 KAMP-K51/K42: Bot-Plaetze je Seite (lmi_parse, Transport) */

static void w443_llv_tests(void)
{
    static uint8_t list[LLV_MAX_ENTRIES * LLV_ENTRY];
    uint8_t e[LLV_ENTRY];
    llv_view v;
    char pt[16];
    int i, y0, y1, ok = 1;
    w443_entry(e, 31);
    /* W460 LOC-LOBBY-WIDGET: Seitenerkennung (Szene 8, Text-Id der ersten Zeile, Zahl der Zeilen) */
    CHECK(lw_screen_from(8, LW_TID_MAIN, 7) == 1 && lw_screen_from(8, LW_TID_MATCH, 2) == 2,
          "W460: MAIN MENU (0x1B4, 7 Zeilen) und MatchMaking (0x3A0, 2 Zeilen) erkannt");
    CHECK(lw_screen_from(8, 0x1B5, 25) == 0 && lw_screen_from(8, 0x432, 1) == 0 && lw_screen_from(5, LW_TID_MAIN, 7) == 0 &&
              lw_screen_from(8, LW_TID_MAIN, 2) == 0 && lw_screen_from(8, LW_TID_MATCH, 7) == 0 && lw_screen_from(12, LW_TID_MATCH, 2) == 0 &&
              lw_screen_from(-1, -1, -1) == 0,
          "W460: Missionswahl, Suchergebnis/Cancel-Dialog, andere Szenen und Mischwerte -> kein Widget");
    CHECK(llv_entry_lid(e) == 31, "W443: Listeneintrag eines Geists -> Lobby-Id aus der XNKID");
    w443_entry(e, 2147483647);
    CHECK(llv_entry_lid(e) == 2147483647, "W443: groesste Lobby-Id");
    {
        static const int off[] = { 0, 1, 3, 8, 15, 0x10, 0x14 }; /* Typ, Kennung, Schluessel, Id-Kopie, Rest */
        for (i = 0; i < (int)(sizeof off / sizeof off[0]); i++) {
            w443_entry(e, 31);
            e[off[i]] ^= 0x41;
            if (llv_entry_lid(e) != 0) ok = 0;
        }
        w443_entry(e, 0);
        if (llv_entry_lid(e) != 0) ok = 0;
        w443_entry(e, -5);
        if (llv_entry_lid(e) != 0) ok = 0;
        memset(e, 0, sizeof e); /* echter Host: zufaellige XNKID/XNKEY */
        for (i = 0; i < 0x18; i++) e[i] = (uint8_t)(i * 37 + 11);
        if (llv_entry_lid(e) != 0) ok = 0;
        if (llv_entry_lid(NULL) != 0) ok = 0;
        CHECK(ok, "W443: fremde/verfaelschte Eintraege (echter Host, Id 0/negativ, Kennung/Schluessel/Id-Kopie) -> keine Lobby");
    }
    for (i = 0; i < LLV_MAX_ENTRIES; i++) w443_entry(list + (size_t)i * LLV_ENTRY, 100 + i);
    memset(list + 4 * LLV_ENTRY, 0x5A, LLV_ENTRY); /* Eintrag 4 = echter Host */
    CHECK(llv_view_from(2, 1, 10, 3, 0, 1, list, &v) && v.nvis == 3 && v.lid[0] == 100 && v.lid[2] == 102 && v.sel_lid == 101,
          "W443: Ansicht 3 Eintraege, gewaehlt 1");
    CHECK(llv_view_from(2, 1, 10, 13, 2, 4, list, &v) && v.nvis == 10 && v.lid[0] == 102 && v.lid[2] == 0 &&
              v.lid[9] == 111 && v.sel_lid == 0,
          "W443: 13 Eintraege ab Zeile 2 -> 10 sichtbar, echter Host ohne Lobby");
    CHECK(llv_view_from(2, 1, 1, 49, 44, 48, list, &v) && v.nvis == 5 && v.lid[4] == 148 && v.sel_lid == 148,
          "W443: 49 Eintraege (Obergrenze), letzte Seite");
    ok = !llv_view_from(0, 1, 10, 3, 0, 0, list, &v) && !llv_view_from(2, 3, 10, 3, 0, 0, list, &v) &&
         !llv_view_from(2, 1, 0, 3, 0, 0, list, &v) && !llv_view_from(2, 1, 10, 0, 0, 0, list, &v) &&
         !llv_view_from(2, 1, 10, 50, 0, 0, list, &v) && !llv_view_from(2, 1, 10, 3, 3, 0, list, &v) &&
         !llv_view_from(2, 1, 10, 3, -1, 0, list, &v) && !llv_view_from(2, 1, 10, 3, 0, 3, list, &v) &&
         !llv_view_from(2, 1, 10, 3, 0, -1, list, &v) && !llv_view_from(2, 1, 10, 3, 0, 0, NULL, &v) && !v.active;
    CHECK(ok, "W443: keine Anzeige ausserhalb der System-Link-Suchliste bzw. bei unplausiblen Werten (10 Faelle)");
    CHECK(!llv_mode_label(1) && strcmp(llv_mode_label(2), "ASSISTS") == 0 && !llv_mode_label(0) &&
              !llv_mode_label(3),
          "W443/W870: Marke ASSISTS nur mit Hilfen, normale Lobbys ohne Marke");
    llv_ping_text(120, pt, sizeof pt);
    ok = strcmp(pt, "~120 ms") == 0;
    llv_ping_text(-1, pt, sizeof pt);
    ok &= strcmp(pt, "--") == 0;
    llv_ping_text(5000, pt, sizeof pt);
    ok &= strcmp(pt, "~999 ms HIGH") == 0; /* W494: weite Lobby markiert */
    llv_ping_text(250, pt, sizeof pt);
    ok &= strcmp(pt, "~250 ms") == 0;
    llv_ping_text(320, pt, sizeof pt);
    ok &= strcmp(pt, "~320 ms HIGH") == 0;
    llv_row_y(0, &y0, &y1);
    ok &= y0 == 0x57 && y1 == 0x6E;
    llv_row_y(9, &y0, &y1);
    ok &= y0 == 0x57 + 9 * 28 && y1 == 0x6E + 9 * 28;
    CHECK(ok, "W443: Ping-Text und Zeilenlage (FUN_000FADD0: 0x57 + 28 k)");
}

static void w443_tun_entry(char *b, size_t cap, int id, const char *pilot, uint32_t vip_host, const char *pm)
{
    size_t l = strlen(b);
    _snprintf_s(b + l, cap - l, _TRUNCATE,
                "%s{\"id\":%d,\"name\":\"%s\",\"game\":\"loc\",\"mode\":\"syslink\",\"map\":\"m02\",\"players\":1,"
                "\"max_players\":10,\"host_pilot\":\"%s\",\"rules\":{\"vip\":%u,%s},\"state\":\"open\"%s%s}",
                b[l - 1] == '[' ? "" : ",", id, pilot, pilot, vip_host, PUB_F("5", "5", "2", "1", "0"),
                pm ? ",\"play_mode\":" : "", pm ? pm : "");
}

static void w443_tun_tests(void)
{
    locnet G;
    loctun_cfg c;
    char out[8192], line[8000], buf[256];
    static uint8_t list[LLV_MAX_ENTRIES * LLV_ENTRY];
    struct sockaddr_in from;
    SOCKET g1201;
    uint8_t nonce[8];
    uint32_t seed = 443, vip[4] = { ip4("127.88.21.1"), ip4("127.88.21.2"), ip4("127.88.21.3"), ip4("127.88.21.4") };
    int lids[6] = { 31, 32, 33, 34, 99, 0 }, md[6], es[6], k, n = 0, ok;
    llv_view v;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL); /* kein Pin -> nur Einspeisung, keine Verbindung */
    if (!locnet_init(&G, "127.0.0.61", 22600, "none", 10, lg)) {
        CHECK(0, "W443: Instanz startet");
        return;
    }
    loctun_cfg_default(&c);
    c.port = 22690;
    c.proxy_base = 22800; /* W878: -26000 (dynamischer Bereich ab 49152) */
    c.allow_public = 1;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44998");
    strcpy_s(c.vis, sizeof c.vis, "public");
    strcpy_s(c.pilot, sizeof c.pilot, "Seeker");
    G.tun = loctun_start(&c, &G, NULL, lg);
    CHECK(G.tun && loctun_test_line(G.tun, 7, NULL, out, sizeof out) == 1, "W443: oeffentlicher Modus");
    if (!G.tun) {
        locnet_shutdown(&G);
        return;
    }
    g1201 = game_udp(&G, 1201, IPPROTO_UDP);
    strcpy_s(line, sizeof line, "{\"t\":\"lobby_list\",\"lobbies\":[");
    w443_tun_entry(line, sizeof line, 31, "Arc", ntohl(vip[0]), "\"arcade\"");
    w443_tun_entry(line, sizeof line, 32, "Sim", ntohl(vip[1]), "\"sim\"");
    w443_tun_entry(line, sizeof line, 33, "Old", ntohl(vip[2]), NULL);       /* aelterer Dienst ohne Feld */
    w443_tun_entry(line, sizeof line, 34, "Odd", ntohl(vip[3]), "\"ARCADE\""); /* ungueltig */
    strcat_s(line, sizeof line, "]}");
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    CHECK(loctun_pub_games(G.tun) == 4, "W443: Liste -> 4 offene Spiele");
    k = loctun_pub_lookup(G.tun, lids, 6, md, es);
    CHECK(k == 4 && md[0] == LAS_ARCADE && md[1] == LAS_SIM && md[2] == LAS_SIM && md[3] == LAS_SIM && md[4] == 0 &&
              md[5] == 0 && es[0] == -1 && es[4] == -1,
          "W443: Modus je Lobby (arcade, sim, Feld fehlt = sim, ungueltig = sim; unbekannt/0 = keine; ohne Relay kein Ping)");
    CHECK(loctun_pub_lookup(G.tun, NULL, 3, md, es) == 0 && loctun_pub_lookup(G.tun, lids, 0, md, es) == 0,
          "W443: Abfrage ohne Ids");
    /* Kette wie im Spiel: Suche -> Host-Infos -> Liste (ab +0xC, je 0x58 B) -> Lobby-Id je Zeile -> Modus */
    pub_search(&G, g1201, nonce, &seed);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    ok = 1;
    while ((k = poll_recvfrom(&G, g1201, buf, sizeof buf, &from)) > 0 && n < LLV_MAX_ENTRIES) {
        if (k != 100 || buf[0] != 2) { ok = 0; continue; }
        memcpy(list + (size_t)n * LLV_ENTRY, buf + 0x0C, LLV_ENTRY);
        n++;
    }
    CHECK(ok && n == 4, "W443: Suche -> 4 Host-Infos fuer die Spielliste");
    ok = n == 4 && llv_view_from(2, 1, 10, n, 0, n - 1, list, &v) && v.nvis == 4;
    if (ok) {
        int seen = 0;
        ok = loctun_pub_lookup(G.tun, v.lid, v.nvis, md, es) == 4;
        for (k = 0; k < v.nvis && ok; k++) {
            int want = v.lid[k] == 31 ? LAS_ARCADE : (v.lid[k] >= 32 && v.lid[k] <= 34) ? LAS_SIM : -1;
            ok = md[k] == want;
            if (ok) seen |= 1 << (v.lid[k] - 31);
        }
        ok = ok && seen == 15;
    }
    CHECK(ok, "W443: jede Zeile der Spielliste findet ihre Lobby und deren Modus (Zuordnung ueber die XNKID)");
    /* Lobby verschwindet (gestartet) -> Zeile der eingefrorenen Liste ohne Modus */
    strcpy_s(line, sizeof line, "{\"t\":\"lobby_list\",\"lobbies\":[");
    w443_tun_entry(line, sizeof line, 32, "Sim", ntohl(vip[1]), "\"sim\"");
    strcat_s(line, sizeof line, "]}");
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    k = loctun_pub_lookup(G.tun, lids, 6, md, es);
    CHECK(k == 1 && md[0] == 0 && md[1] == LAS_SIM, "W443: verschwundene Lobby -> keine Marke mehr");
    closesocket(g1201);
    locnet_shutdown(&G);
}

/* ---------- W482 LIVE-MATCH: Live-Sessions im Transport (Einspeisung, ohne Netz) ---------- */
static void w482_sess(char *b, size_t cap, const char *sid, int lid, uint32_t vip_host, const char *attrs)
{
    char e[700];
    _snprintf_s(e, sizeof e, _TRUNCATE,
                "%s{\"sid\":\"%s\",\"lobby_id\":%d,\"vip\":%u,\"kind\":\"match\",\"slots\":[9,1,0,0],\"attrs\":%s}",
                b[strlen(b) - 1] == '[' ? "" : ",", sid, lid, vip_host, attrs);
    strcat_s(b, cap, e);
}

/* W514 ISSUE-112: Chatraum der Kampagne (Neutral Zone) - Beitritt mit Typ 4 an einen Live-Geist -> live_join, Handel
 * (UDP 1202 Typ 0x15-0x19, je 4 B) nur im Live-Betrieb durch die Positivliste. */
static void w514_chat_tun_tests(void)
{
    locnet G;
    loctun_cfg c;
    static char out[16384], line[8192];
    static loclive_sess ss[LOCLIVE_MAX_RESULTS];
    char err[24];
    uint8_t tp4[0x2C4], t4[4] = {0}, t5[5] = {0};
    uint32_t vC = ip4("127.88.32.1");
    int id, r, n = 0, why = 0;
    unsigned typ;
    /* Positivliste: Handelstypen nur live, exakt 4 B; ohne Live unveraendert gesperrt (System Link/LAN bitgleich) */
    for (typ = 0x15; typ <= 0x19; typ++) {
        t4[0] = (uint8_t)typ;
        t5[0] = (uint8_t)typ;
        CHECK(!lguard_udp_check(1202, t4, 4, &why) && why == LGUARD_V_TYPE && !lguard_udp_check_live(1202, t4, 4, &why, 0),
              "W514: Handelstyp ohne Live gesperrt (wie bisher)");
        CHECK(lguard_udp_check_live(1202, t4, 4, &why, 1) && why == LGUARD_OK, "W514: Handelstyp im Live-Betrieb frei (4 B)");
        CHECK(!lguard_udp_check_live(1202, t5, 5, &why, 1) && !lguard_udp_check_live(1202, t4, 3, &why, 1),
              "W514: Handelstyp mit falscher Laenge gesperrt");
        CHECK(!lguard_udp_check_live(1201, t4, 4, &why, 1), "W514: Handelstyp nur an UDP 1202");
    }
    t4[0] = 0x14;
    CHECK(!lguard_udp_check_live(1202, t4, 4, &why, 1), "W514: Nachbartyp 0x14 bleibt gesperrt");
    t4[0] = 0x1A;
    CHECK(!lguard_udp_check_live(1202, t4, 4, &why, 1), "W514: Nachbartyp 0x1A bleibt gesperrt");
    t4[0] = 0x3B;
    CHECK(!lguard_udp_check_live(1202, t4, 4, &why, 1), "W514: 0x3B bleibt auch live gesperrt");

    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL);
    if (!locnet_init(&G, "127.0.0.65", 22903, "none", 10, lg)) {
        CHECK(0, "W514: Instanz startet");
        return;
    }
    loctun_cfg_default(&c);
    c.port = 22993;
    c.proxy_base = 23400; /* W878: -26000 (dynamischer Bereich ab 49152) */
    c.allow_public = 1;
    c.live = 1;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44997");
    strcpy_s(c.pilot, sizeof c.pilot, "ChatA");
    G.tun = loctun_start(&c, &G, NULL, lg);
    CHECK(G.tun && !loctun_is_live(G.tun) && !loctun_is_live(NULL), "W514: vor dem Live-Fluss nicht live");
    if (!G.tun) {
        locnet_shutdown(&G);
        return;
    }
    loctun_live_mode(G.tun, 1);
    loctun_test_line(G.tun, 7, NULL, out, sizeof out);
    CHECK(loctun_is_live(G.tun), "W514: im Live-Fluss live");
    /* Chatraum-Suche (Prozedur 2) mit einem Treffer -> Geist */
    id = loctun_live_send(G.tun, "{\"t\":\"live_search\",\"lv\":1,\"proc\":2,\"max\":50,\"params\":[]}", 0);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"live_results\",\"proc\":2,\"ref\":\"lv%d\",\"sessions\":[", id);
    w482_sess(line, sizeof line, "80cc000000000001", 61, ntohl(vC), "[[1048591,\"Chat\"],[18,0],[19,10],[26,0]]");
    strcat_s(line, sizeof line, "]}");
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    r = loctun_live_poll(G.tun, id, err, sizeof err, NULL, NULL, ss, LOCLIVE_MAX_RESULTS, &n);
    CHECK(r == 1 && n == 1 && locnet_addr_known(&G, vC), "W514: Chatraum gefunden, Host als Geist bekannt");
    /* falsche Laenge: kein Beitritt */
    memset(tp4, 0, sizeof tp4);
    tp4[0] = 4;
    loctun_dgram(G.tun, vC, 1202, 1202, (const char *)tp4, 0x2C0);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    CHECK(!strstr(out, "live_join"), "W514: Typ 4 mit falscher Laenge ist keine Beitrittsanfrage");
    /* Beitrittsanfrage Chatraum (Typ 4, 0x2C4 B, FUN_00054030) -> live_join mit der sid des Raums (#112) */
    CHECK(loctun_dgram(G.tun, vC, 1202, 1202, (const char *)tp4, (int)sizeof tp4) == (int)sizeof tp4,
          "W514: Chatraum-Beitrittsanfrage an den Geist angenommen (gemerkt)");
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    CHECK(strstr(out, "{\"t\":\"live_join\",\"lv\":1,\"sid\":\"80cc000000000001\"}") && !strstr(out, "lobby_join"),
          "W514: Chatraum-Beitritt per live_join (vorher: Client wartete endlos auf den Host)");
    loctun_live_mode(G.tun, 0);
    loctun_test_line(G.tun, 7, NULL, out, sizeof out);
    CHECK(!loctun_is_live(G.tun), "W514: nach Xbox Live wieder nicht live (Handelstypen gesperrt)");
    locnet_shutdown(&G);
}

static void w482_live_tun_tests(void)
{
    locnet G;
    loctun_cfg c;
    static char out[16384], line[8192];
    static loclive_sess ss[LOCLIVE_MAX_RESULTS];
    char err[24];
    uint8_t sid[8], key[16], tp3[0x2C4];
    uint32_t vA = ip4("127.88.31.1"), vB = ip4("127.88.31.2"), seed = 482;
    int id, r, n = 0, i, k;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL); /* kein Pin -> nur Einspeisung, keine Verbindung */
    if (!locnet_init(&G, "127.0.0.62", 22900, "none", 10, lg)) {
        CHECK(0, "W482: Instanz startet");
        return;
    }
    loctun_cfg_default(&c);
    c.port = 22990;
    c.proxy_base = 23100; /* W878: -26000 (dynamischer Bereich ab 49152) */
    c.allow_public = 1;
    c.live = 1;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44998");
    strcpy_s(c.pilot, sizeof c.pilot, "LiveA");
    G.tun = loctun_start(&c, &G, NULL, lg);
    /* W501 ONLINE-BOTH: mit loc_live=1 startet der Transport im System-Link-Zustand (hier Code-Lobby, pub = 0);
     * Live erst, wenn das Spiel den Live-Fluss betritt (loctun_live_mode). */
    CHECK(G.tun && loctun_test_line(G.tun, 7, NULL, out, sizeof out) == 0 &&
              loctun_live_send(G.tun, "{\"t\":\"live_search\",\"lv\":1}", 0) == 0,
          "W501: loc_live=1 startet als System Link (kein Live-Modus, keine Live-Anfrage)");
    if (G.tun) loctun_live_mode(G.tun, 1);
    CHECK(G.tun && loctun_test_line(G.tun, 7, NULL, out, sizeof out) == 1, "W482: Live-Modus nutzt die Geister-Mechanik");
    if (!G.tun) {
        locnet_shutdown(&G);
        return;
    }
    CHECK(!strstr(out, "lobby_create") && !strstr(out, "lobby_list") && !strstr(out, "lobby_join"),
          "W482: Live-Modus - keine Lobby beim Start, keine System-Link-Liste");
    CHECK(loctun_live_send(G.tun, "kein json", 0) == 0 && loctun_live_send(G.tun, NULL, 0) == 0,
          "W482: Anfrage ohne Objekt abgelehnt");
    /* Create: eigene vip wird eingesetzt, ref lv<n> */
    id = loctun_live_send(G.tun, "{\"t\":\"live_create\",\"lv\":1,\"kind\":\"match\",\"slots\":[9,1,0,0],\"attrs\":[[1,0]]}", 1);
    CHECK(id > 0 && loctun_live_poll(G.tun, id, err, sizeof err, sid, key, NULL, 0, &n) == 0, "W482: Create eingereiht, laeuft");
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"ref\":\"lv%d\",\"vip\":%u,\"t\":\"live_create\"", id, (unsigned)ntohl(G.self_ip));
    CHECK(strstr(out, line) != NULL, "W482: Create gesendet mit ref und eigener vip");
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    CHECK(!strstr(out, "live_create"), "W482: Create nur einmal gesendet");
    _snprintf_s(line, sizeof line, _TRUNCATE,
                "{\"t\":\"live_session\",\"sid\":\"8011223344556677\",\"key\":\"00112233445566778899aabbccddeeff\","
                "\"lobby_id\":5,\"kind\":\"match\",\"ref\":\"lv%d\"}", id);
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    r = loctun_live_poll(G.tun, id, err, sizeof err, sid, key, NULL, 0, &n);
    CHECK(r == 1 && sid[0] == 0x80 && sid[7] == 0x77 && key[0] == 0x00 && key[15] == 0xFF, "W482: live_session -> XNKID/XNKEY");
    CHECK(loctun_live_poll(G.tun, id, err, sizeof err, sid, key, NULL, 0, &n) == -2, "W482: Ergebnis nur einmal abholbar");
    /* kaputte Antwort (Schluessel zu kurz) -> Fehler */
    id = loctun_live_send(G.tun, "{\"t\":\"live_create\",\"lv\":1}", 1);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"live_session\",\"sid\":\"80\",\"key\":\"00\",\"ref\":\"lv%d\"}", id);
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    CHECK(loctun_live_poll(G.tun, id, err, sizeof err, sid, key, NULL, 0, &n) == -1 && strcmp(err, "bad_answer") == 0,
          "W482: unvollstaendige live_session -> Fehler");
    /* Fehler des Dienstes */
    id = loctun_live_send(G.tun, "{\"t\":\"live_update\",\"lv\":1,\"sid\":\"8011223344556677\"}", 0);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    loctun_test_line(G.tun, 0, "{\"t\":\"error\",\"code\":\"x\",\"msg\":\"m\",\"ref\":\"lv999\"}", out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"error\",\"code\":\"not_owner\",\"msg\":\"no\",\"ref\":\"lv%d\"}", id);
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    CHECK(loctun_live_poll(G.tun, id, err, sizeof err, sid, key, NULL, 0, &n) == -1 && strcmp(err, "not_owner") == 0,
          "W482: error mit ref lv<n> -> Fehlercode des Dienstes (fremdes ref ignoriert)");
    /* Suche: gueltig, int64 voll, String mit \u-Maskierung; ungueltige Eintraege verworfen */
    id = loctun_live_send(G.tun, "{\"t\":\"live_search\",\"lv\":1,\"proc\":1,\"max\":50,\"params\":[]}", 0);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"live_results\",\"proc\":1,\"ref\":\"lv%d\",\"sessions\":[", id);
    w482_sess(line, sizeof line, "80aa000000000001", 41, ntohl(vA),
              "[[1,0],[8,-9223372036854775808],[1048591,\"Gr\\u00fc\\u00dfe \\\"A\\\"\"],[16,9007199254740993]]");
    w482_sess(line, sizeof line, "80aa000000000002", 42, ntohl(vB), "[[1,1],[1048591,\"Bravo\"]]");
    w482_sess(line, sizeof line, "80aa000000000003", 43, ntohl(ip4("10.1.2.3")), "[[1,1]]");        /* vip nicht 127/8 */
    w482_sess(line, sizeof line, "80aa000000000004", 44, ntohl(G.self_ip), "[[1,1]]");               /* eigene vip */
    w482_sess(line, sizeof line, "80aa000000000005", 45, ntohl(ip4("127.88.31.5")), "[[1048591,\"0123456789ABCDEF\"]]"); /* 16 */
    w482_sess(line, sizeof line, "80aa000000000006", 46, ntohl(ip4("127.88.31.6")), "[[1048591,\"a\\nb\"]]"); /* Steuerz. */
    w482_sess(line, sizeof line, "80aa000000000007", 47, ntohl(ip4("127.88.31.7")), "[[1,\"x\"]]");   /* Typ */
    w482_sess(line, sizeof line, "80aa000000000008", 48, ntohl(ip4("127.88.31.8")), "[[2097153,1]]"); /* Blob */
    w482_sess(line, sizeof line, "80aa00000000000", 49, ntohl(ip4("127.88.31.9")), "[[1,1]]");        /* sid 15 */
    w482_sess(line, sizeof line, "80aa00000000000a", 0, ntohl(ip4("127.88.31.10")), "[[1,1]]");       /* lobby 0 */
    w482_sess(line, sizeof line, "80aa00000000000b", 51, ntohl(ip4("127.88.31.11")), "[[1,1,2]]");    /* 3 Elemente */
    w482_sess(line, sizeof line, "80aa00000000000c", 52, ntohl(ip4("127.88.31.12")), "[[1,1.5]]");    /* Bruch */
    strcat_s(line, sizeof line, "]}");
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    memset(ss, 0, sizeof ss);
    r = loctun_live_poll(G.tun, id, err, sizeof err, NULL, NULL, ss, LOCLIVE_MAX_RESULTS, &n);
    CHECK(r == 1 && n == 2, "W482: Suche -> 2 gueltige Sessions (vip/Laenge/Steuerzeichen/Typ/Blob/sid/Lobby/Form verworfen)");
    CHECK(n == 2 && ss[0].lobby_id == 41 && ss[0].vip == vA && ss[0].slots[0] == 9 && ss[0].slots[1] == 1 && ss[0].nattr == 4,
          "W482: Session: Lobby, vip (Netzreihenfolge), Plaetze, Attribute");
    CHECK(n == 2 && ss[0].attr[1].v == INT64_MIN && ss[0].attr[3].v == 9007199254740993ll,
          "W482: int64 ohne Rundung (auch > 2^53)");
    CHECK(n == 2 && ss[0].attr[2].is_str && ss[0].attr[2].w[2] == 0xFC && ss[0].attr[2].w[3] == 0xDF &&
              ss[0].attr[2].w[6] == '"' && ss[0].attr[2].w[8] == '"' && ss[0].attr[2].w[9] == 0,
          "W482: String \\u-Maskierung und \\\" -> WCHAR");
    CHECK(locnet_addr_known(&G, vA) && locnet_addr_known(&G, vB) && !locnet_addr_known(&G, ip4("127.88.31.5")),
          "W482: XNetXnAddrToInAddr kennt die Hosts der Treffer (Geister), nicht verworfene");
    CHECK(loctun_pub_games(G.tun) == 2 && loctun_pub_list(G.tun, NULL, 0, NULL) == LOCTUN_PL_OFF,
          "W482: 2 Geister, nicht im System-Link-Widget");
    /* Beitritt: Typ 3 des Spiels an die vip von B -> live_join mit sid (nicht lobby_join) */
    memset(tp3, 0, sizeof tp3);
    tp3[0] = 3;
    CHECK(loctun_dgram(G.tun, vB, 1202, 1202, (const char *)tp3, (int)sizeof tp3) == (int)sizeof tp3,
          "W482: Beitrittsanfrage an den Geist angenommen (gemerkt)");
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    CHECK(strstr(out, "{\"t\":\"live_join\",\"lv\":1,\"sid\":\"80aa000000000002\"}") && !strstr(out, "lobby_join"),
          "W482: Beitritt per live_join mit der sid des gewaehlten Hosts");
    /* neue Suche ohne B: der gewaehlte Geist bleibt, A verschwindet */
    id = loctun_live_send(G.tun, "{\"t\":\"live_search\",\"lv\":1,\"proc\":1,\"max\":50,\"params\":[]}", 0);
    loctun_test_line(G.tun, 0, NULL, out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"live_results\",\"proc\":1,\"ref\":\"lv%d\",\"sessions\":[]}", id);
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    r = loctun_live_poll(G.tun, id, err, sizeof err, NULL, NULL, ss, LOCLIVE_MAX_RESULTS, &n);
    CHECK(r == 1 && n == 0 && !locnet_addr_known(&G, vA) && locnet_addr_known(&G, vB),
          "W482: leere Suche verwirft alte Geister, gewaehlter Host bleibt bis zum Ende des Beitritts");
    /* Ablauf beim Dienst: live_deleted ohne ref */
    loctun_test_line(G.tun, 0, "{\"t\":\"live_deleted\",\"sid\":\"8011223344556677\",\"left\":true,\"reason\":\"expired\"}", out,
                     sizeof out);
    CHECK(1, "W482: live_deleted (Ablauf) ohne Absturz");
    /* Mutationen der Ergebniszeile: kein Absturz, Ergebnisse immer begrenzt */
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"live_results\",\"proc\":1,\"ref\":\"lv%d\",\"sessions\":[", 0);
    w482_sess(line, sizeof line, "80aa000000000001", 41, ntohl(vA), "[[1,0],[1048591,\"Gr\\u00fc\"],[16,7]]");
    strcat_s(line, sizeof line, "]}");
    k = 1;
    for (i = 0; i < 3000; i++) {
        char m[1024], ref[24];
        size_t l, j;
        int r2, nn = 0;
        id = loctun_live_send(G.tun, "{\"t\":\"live_search\",\"lv\":1,\"proc\":1,\"params\":[]}", 0);
        loctun_test_line(G.tun, 0, NULL, out, sizeof out);
        strcpy_s(m, sizeof m, line);
        _snprintf_s(ref, sizeof ref, _TRUNCATE, "\"ref\":\"lv%d\"", id);
        {
            char *q = strstr(m, "\"ref\":\"lv0\"");
            if (q) { /* ref einsetzen */
                char tail[1024];
                strcpy_s(tail, sizeof tail, q + 11);
                *q = 0;
                strcat_s(m, sizeof m, ref);
                strcat_s(m, sizeof m, tail);
            }
        }
        l = strlen(m);
        for (j = 0; j < 1 + (size_t)(pub_rand(&seed) % 4); j++) {
            uint32_t pos = 40 + pub_rand(&seed) % (uint32_t)(l - 40);
            m[pos] = (char)("[]{},:\"0123456789-\\un"[pub_rand(&seed) % 21]);
        }
        if (pub_rand(&seed) % 5 == 0) m[40 + pub_rand(&seed) % (uint32_t)(l - 40)] = 0; /* gekuerzt */
        loctun_test_line(G.tun, 0, m, out, sizeof out);
        r2 = loctun_live_poll(G.tun, id, err, sizeof err, NULL, NULL, ss, LOCLIVE_MAX_RESULTS, &nn);
        if (r2 == 0) { /* keine passende Antwort erkannt: Anfrage aufgeben */
            _snprintf_s(m, sizeof m, _TRUNCATE, "{\"t\":\"error\",\"code\":\"x\",\"ref\":\"lv%d\"}", id);
            loctun_test_line(G.tun, 0, m, out, sizeof out);
            r2 = loctun_live_poll(G.tun, id, err, sizeof err, NULL, NULL, ss, LOCLIVE_MAX_RESULTS, &nn);
        }
        k &= r2 != 0 && nn >= 0 && nn <= 1;
        for (j = 0; j < (size_t)nn; j++) k &= ss[j].nattr <= LOCLIVE_MAX_ATTR && (ntohl(ss[j].vip) >> 24) == 127u;
        if (!k) {
            printf("W482 Fuzz-Abweichung bei Lauf %d: r=%d n=%d\n", i, r2, nn);
            break;
        }
    }
    CHECK(k, "W482: 3000 veraenderte/gekuerzte live_results ohne Absturz, Treffer begrenzt und geprueft");
    { /* W501 ONLINE-BOTH: Xbox Live verlassen (Logon-Task zu) -> System Link wie beim Start, Wiedereintritt */
        int id2 = loctun_live_send(G.tun, "{\"t\":\"live_search\",\"lv\":1}", 0);
        loctun_live_mode(G.tun, 0);
        r = loctun_test_line(G.tun, 7, NULL, out, sizeof out);
        err[0] = 0;
        CHECK(id2 > 0 && r == 0 && loctun_live_poll(G.tun, id2, err, sizeof err, sid, key, ss, LOCLIVE_MAX_RESULTS, &n) == -1 &&
                  strcmp(err, "offline") == 0 && loctun_pub_games(G.tun) == 0 &&
                  loctun_live_send(G.tun, "{\"t\":\"live_search\",\"lv\":1}", 0) == 0,
              "W501: Xbox Live verlassen -> offene Live-Anfrage offline, Geister weg, System Link (pub wie beim Start)");
        loctun_live_mode(G.tun, 1);
        r = loctun_test_line(G.tun, 7, NULL, out, sizeof out);
        id2 = loctun_live_send(G.tun, "{\"t\":\"live_search\",\"lv\":1}", 0);
        CHECK(r == 1 && id2 > 0, "W501: erneut Xbox Live -> Live-Modus, Anfrage eingereiht");
    }
    locnet_shutdown(&G);
    { /* W501: oeffentliche System-Link-Lobbys mit loc_live=1 wie ohne (pub = 1, aber kein Live-Modus) */
        locnet G2;
        loctun_cfg c2;
        if (locnet_init(&G2, "127.0.0.63", 22901, "none", 10, lg)) {
            loctun_cfg_default(&c2);
            c2.port = 22991;
            c2.proxy_base = 23200; /* W878: -26000 (dynamischer Bereich ab 49152) */
            c2.allow_public = 1;
            c2.live = 1;
            strcpy_s(c2.vis, sizeof c2.vis, "public");
            strcpy_s(c2.lobby, sizeof c2.lobby, "127.0.0.1:44998");
            strcpy_s(c2.pilot, sizeof c2.pilot, "LiveP");
            G2.tun = loctun_start(&c2, &G2, NULL, lg);
            r = G2.tun ? loctun_test_line(G2.tun, 8, NULL, out, sizeof out) : -1;
            CHECK(r == 1 && loctun_live_send(G2.tun, "{\"t\":\"live_search\",\"lv\":1}", 0) == 0,
                  "W501: loc_live=1 + oeffentlich -> System-Link-Lobbys (pub), keine Live-Anfrage");
            if (G2.tun) {
                loctun_live_mode(G2.tun, 1);
                loctun_test_line(G2.tun, 8, NULL, out, sizeof out);
                loctun_live_mode(G2.tun, 0);
                r = loctun_test_line(G2.tun, 8, NULL, out, sizeof out);
                CHECK(r == 1 && loctun_live_send(G2.tun, "{\"t\":\"live_search\",\"lv\":1}", 0) == 0,
                      "W501: zurueck aus Xbox Live -> wieder oeffentliche System-Link-Lobbys");
            }
            locnet_shutdown(&G2);
        } else {
            CHECK(0, "W501: Instanz startet");
        }
    }
    { /* W501: ohne loc_live wirkt loctun_live_mode nicht */
        locnet G3;
        loctun_cfg c3;
        if (locnet_init(&G3, "127.0.0.64", 22902, "none", 10, lg)) {
            loctun_cfg_default(&c3);
            c3.port = 22992;
            c3.proxy_base = 23300; /* W878: -26000 (dynamischer Bereich ab 49152) */
            c3.allow_public = 1;
            strcpy_s(c3.lobby, sizeof c3.lobby, "127.0.0.1:44998");
            G3.tun = loctun_start(&c3, &G3, NULL, lg);
            if (G3.tun) loctun_live_mode(G3.tun, 1);
            r = G3.tun ? loctun_test_line(G3.tun, 9, NULL, out, sizeof out) : -1;
            CHECK(r == 0 && loctun_live_send(G3.tun, "{\"t\":\"live_search\",\"lv\":1}", 0) == 0,
                  "W501: loc_live=0 -> loctun_live_mode ohne Wirkung");
            locnet_shutdown(&G3);
        } else {
            CHECK(0, "W501: Instanz startet");
        }
    }
}

/* ---------- W446 STEELNET-CHAT: steelnet-Chat ueber den Steuerkanal (Einspeisung, ohne Netz) ---------- */
static volatile LONG s_w446_n[3];
static char s_w446_from[24], s_w446_txt[600];
static int s_w446_len;
static void w446_cb(int kind, const char *from, const uint8_t *text, int len)
{
    if (kind < 0 || kind > 2) return;
    InterlockedIncrement(&s_w446_n[kind]);
    strcpy_s(s_w446_from, sizeof s_w446_from, from ? from : "");
    s_w446_len = len < (int)sizeof s_w446_txt - 1 ? len : (int)sizeof s_w446_txt - 1;
    memcpy(s_w446_txt, text, (size_t)s_w446_len);
    s_w446_txt[s_w446_len] = 0;
}

/* ---------- W500 LOBBY-RESUME: Abriss der Steuerverbindung -> dieselbe Sitzung fortsetzen (ohne Netz) ---------- */
static int w500_val(const char *info, const char *key, char *out, int cap)
{
    char k[24];
    const char *p, *q;
    _snprintf_s(k, sizeof k, _TRUNCATE, "%s=", key);
    p = strstr(info, k);
    out[0] = 0;
    if (!p || (p != info && p[-1] != ' ')) return 0;
    p += strlen(k);
    q = strchr(p, ' ');
    if (!q) q = p + strlen(p);
    if (q - p >= cap) return 0;
    memcpy(out, p, (size_t)(q - p));
    out[q - p] = 0;
    return 1;
}

static unsigned w500_fnv(const char *s)
{
    unsigned h = 2166136261u;
    if (!s[0]) return 0;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

static int w500_tok(const char *info, const char *tok)
{
    char v[40], want[16];
    _snprintf_s(want, sizeof want, _TRUNCATE, "%08x", w500_fnv(tok));
    return w500_val(info, "tok", v, sizeof v) && strcmp(v, want) == 0;
}

static long long w500_num(const char *info, const char *key)
{
    char v[40];
    return w500_val(info, key, v, sizeof v) ? _atoi64(v) : -1;
}

/* W548: Verbindung steht nach ms Millisekunden (Transport-Testpfad op 12 = erste Verbindung mit vip, aus einem Thread) */
typedef struct w548_up {
    loctun *t;
    uint32_t vip;
    int ms;
} w548_up;

static DWORD WINAPI w548_up_thread(LPVOID p)
{
    w548_up *u = (w548_up *)p;
    char o[4096];
    Sleep((DWORD)u->ms);
    loctun_test_resume(u->t, 12, u->vip, o, sizeof o);
    return 0;
}

static void w500_resume_tests(void)
{
    static const char tok1[] = "1111111111111111111111111111111111111111111111111111111111111111";
    static const char tok2[] = "2222222222222222222222222222222222222222222222222222222222222222";
    static const char key_a[] = "aaaaaaaa00000000000000000000000000000000000000000000000000000000";
    static const char key_b[] = "bbbbbbbb00000000000000000000000000000000000000000000000000000000";
    static const char peer[] = "{\"t\":\"peer_info\",\"peer\":77,\"pair_nonce\":\"00112233445566778899aabbccddeeff\",\"e2e\":{\"suite\":1,"
                               "\"pub\":\"9f1e2d3c4b5a69788796a5b4c3d2e1f00f1e2d3c4b5a69788796a5b4c3d2e1f0\"},\"account\":12,"
                               "\"lobby_id\":3,\"pilot\":\"Peer\",\"local_eps\":[]}";
    static const char state[] = "{\"t\":\"lobby_state\",\"lobby\":{\"id\":3,\"members\":[{\"client_id\":9},{\"client_id\":77}],"
                                "\"play_mode\":\"sim\"}}";
    locnet G;
    loctun_cfg c;
    char out[16384], a[1024], b[1024], line[1024], v1[40], v2[40];
    long long tx;
    int n0 = s_n, ok0 = s_ok;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL); /* kein Pin -> keine echte Verbindung (nur Einspeisung) */
    if (!locnet_init(&G, "127.0.0.62", 47960, "none", 10, lg)) {
        CHECK(0, "W500: Instanz startet");
        return;
    }
    loctun_cfg_default(&c);
    c.port = 47995;
    c.proxy_base = 22900; /* W878: -26000 (dynamischer Bereich ab 49152) */
    c.allow_public = 1;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44997");
    strcpy_s(c.pilot, sizeof c.pilot, "Res");
    G.tun = loctun_start(&c, &G, NULL, lg);
    if (!G.tun) {
        CHECK(0, "W500: Transport startet");
        locnet_shutdown(&G);
        return;
    }
    /* 1. fortsetzbare Sitzung: Konto, welcome mit Token, Lobby, Mitspieler mit Paarschluessel */
    loctun_test_resume(G.tun, 1, 4242, out, sizeof out);
    loctun_test_resume(G.tun, 3, 0, out, sizeof out);
    CHECK(strstr(out, "\"account\":4242") && (strstr(out, "\"rs\":1}") || strstr(out, "\"rs\":1,\"eps6\":")) &&
              !strstr(out, "\"resume\""), /* W521: mit globalem IPv6 folgt eps6 */
          "W500: hello einer Konto-Sitzung bittet um Fortsetzbarkeit (rs:1, ohne resume)");
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,"
                "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"rtok\":\"%s\",\"rttl\":90}", key_a, tok1);
    loctun_test_resume(G.tun, 7, 0, out, sizeof out); /* Zeile vor dem welcome (frische Verbindung, Konto) */
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(w500_num(a, "qn") == 1 && w500_num(a, "count") == 0, "W500: Zeile vor dem welcome wird gehalten (Pruefung F4)");
    loctun_test_line(G.tun, 9, line, out, sizeof out);
    CHECK(strstr(out, "{\"t\":\"x7\"}") != NULL, "W500: gehaltene Zeile geht direkt nach dem welcome hinaus (gezaehlt)");
    loctun_test_line(G.tun, 0, state, out, sizeof out);
    loctun_test_line(G.tun, 0, peer, out, sizeof out);
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(w500_num(a, "count") == 1 && w500_num(a, "rx") == 2 && w500_tok(a, tok1) && w500_num(a, "links") == 1 &&
              w500_num(a, "valid") == 1 && w500_num(a, "lobby") == 3,
          "W500: welcome mit rtok -> Zaehlung ab dem welcome (rx 2), Lobby, Paarschluessel abgeleitet");
    CHECK(w500_num(a, "qn") >= 1, "W500: eigene Zeilen nach dem welcome bis zur Bestaetigung behalten (lobby_create)");
    tx = w500_num(a, "base") + w500_num(a, "qn");
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"pong\",\"seq\":0,\"rx\":%lld}", tx);
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(w500_num(a, "qn") == 0 && w500_num(a, "base") == tx && w500_num(a, "rx") == 3,
          "W500: pong rx bestaetigt alle eigenen Zeilen (Schlange leer, Klartext geloescht)");
    loctun_test_line(G.tun, 0, "{\"t\":\"pong\",\"seq\":0,\"rx\":99999}", out, sizeof out);
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(w500_num(a, "base") == tx, "W500: pong rx groesser als gesendet -> ignoriert");
    /* 2. Abriss: Sitzung bleibt, Mitspieler + Schluessel unveraendert, Spiel sieht weiter die Lobby */
    loctun_test_resume(G.tun, 2, 0, out, sizeof out);
    loctun_test_resume(G.tun, 4, 0, b, sizeof b);
    CHECK(w500_num(b, "susp") == 1 && w500_num(b, "links") == 1 && w500_num(b, "valid") == 1 && w500_num(b, "cid") == 9,
          "W500: Abriss -> Fortsetzung laeuft, Mitspieler-Verbindung bleibt (kein lb_close)");
    CHECK(w500_num(a, "brk") >= 0 && w500_num(b, "brk") == w500_num(a, "brk") + 1,
          "W836 K32: Abriss mit laufender Fortsetzung zaehlt als Abriss (loctun_ctl_breaks)");
    CHECK(w500_val(a, "sid", v1, sizeof v1) && w500_val(b, "sid", v2, sizeof v2) && strcmp(v1, v2) == 0 &&
              w500_val(a, "ktx", v1, sizeof v1) && w500_val(b, "ktx", v2, sizeof v2) && strcmp(v1, v2) == 0 &&
              w500_val(a, "pub", v1, sizeof v1) && w500_val(b, "pub", v2, sizeof v2) && strcmp(v1, v2) == 0,
          "W500: Paarschluessel (sid, Schluesselplan) und eigenes E unveraendert");
    CHECK(w500_num(b, "lobby") == 3 && w500_num(b, "joined") == 1, "W500: Spiel sieht waehrend der Luecke weiter die Lobby");
    loctun_test_resume(G.tun, 7, 0, out, sizeof out); /* Zeile waehrend der Luecke */
    loctun_test_resume(G.tun, 4, 0, b, sizeof b);
    CHECK(w500_num(b, "qn") == 1, "W500: Zeile waehrend der Luecke wartet auf das Nachsenden");
    loctun_test_resume(G.tun, 3, 0, out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE, "\"resume\":{\"cid\":9,\"tok\":\"%s\",\"rx\":4}", tok1);
    CHECK(strstr(out, line) != NULL && strstr(out, "\"rs\":1"), "W500: hello der Fortsetzung mit cid, Token und rx");
    loctun_test_resume(G.tun, 4, 0, b, sizeof b);
    CHECK(w500_num(b, "qn") == 1, "W500: hello geht direkt hinaus, nicht in die Nachsende-Schlange");
    CHECK(w500_val(a, "pub", v1, sizeof v1) && strstr(out, "\"pub\":\"") != NULL, "W500: hello der Fortsetzung mit demselben E");
    loctun_test_line(G.tun, 0, "{\"t\":\"auth_challenge\",\"nonce\":\"00112233445566778899aabbccddeeff\",\"client_id\":41}", out,
                     sizeof out);
    loctun_test_resume(G.tun, 4, 0, b, sizeof b);
    CHECK(strstr(out, "{\"t\":\"auth\",\"proof\":\"") != NULL && w500_num(b, "qn") == 1 && w500_num(b, "rx") == 4 &&
              w500_num(b, "susp") == 1,
          "W500: Beweis auf die Challenge der Fortsetzung geht sofort hinaus (nicht in die Schlange, nicht gezaehlt)");
    /* 3. welcome der Fortsetzung: neues Token, neuer udp_key, nur Unbestaetigtes wird nachgesendet */
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,"
                "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"resumed\":true,\"rx\":%lld,\"rtok\":\"%s\",\"rttl\":90}",
                key_b, tx, tok2);
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    loctun_test_resume(G.tun, 4, 0, b, sizeof b);
    CHECK(w500_num(b, "susp") == 0 && w500_num(b, "st") == 3 && w500_tok(b, tok2) && strstr(b, "udp=bbbbbbbb") &&
              w500_num(b, "bctr") <= 1 && w500_num(b, "bound") == 0,
          "W500: Fortsetzung ok -> neues Token, neuer udp_key, BIND2 neu ab Zaehler 1");
    CHECK(w500_num(b, "brk") == w500_num(a, "brk") + 1, "W836 K32: gelungene Fortsetzung zaehlt den Abriss genau einmal");
    CHECK(strstr(out, "{\"t\":\"x7\"}") != NULL && !strstr(out, "lobby_create"),
          "W500: nur die unbestaetigte Zeile der Luecke wird nachgesendet");
    CHECK(w500_val(a, "sid", v1, sizeof v1) && w500_val(b, "sid", v2, sizeof v2) && strcmp(v1, v2) == 0 &&
              w500_num(b, "valid") == 1 && w500_num(b, "rx") == 4,
          "W500: nach der Fortsetzung dieselben Paarschluessel, Zaehlung laeuft weiter");
    /* 4. Ablehnung (welcome ohne resumed = normaler neuer Einstieg) -> lb_close wie bisher */
    loctun_test_resume(G.tun, 2, 0, out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":31,\"udp_key\":\"%s\",\"udp_port\":47000,"
                "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"rtok\":\"%s\",\"rttl\":90}", key_a, tok1);
    loctun_test_line(G.tun, 0, line, out, sizeof out);
    loctun_test_resume(G.tun, 4, 0, b, sizeof b);
    CHECK(w500_num(b, "susp") == 0 && w500_num(b, "links") == 0 && w500_num(b, "st") == 0 && w500_num(b, "count") == 0 &&
              w500_tok(b, ""),
          "W500: Fortsetzung abgelehnt -> sauberer Neuaufbau (Mitspieler getrennt, Token geloescht)");
    /* 5. resumed mit falscher cid bzw. rx ausserhalb -> ebenfalls lb_close */
    {
        static const char *const badw[] = {
            "{\"t\":\"welcome\",\"v\":2,\"client_id\":8,\"udp_key\":\"%s\",\"udp_port\":47000,\"pilot\":\"Res\",\"relays\":[],"
            "\"resumed\":true,\"rx\":%lld,\"rtok\":\"%s\"}",
            "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,\"pilot\":\"Res\",\"relays\":[],"
            "\"resumed\":true,\"rx\":%lld9,\"rtok\":\"%s\"}",
            "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,\"pilot\":\"Res\",\"relays\":[],"
            "\"resumed\":true,\"rx\":%lld,\"rtok\":\"%s0\"}"};
        int k, good = 0;
        for (k = 0; k < 3; k++) {
            loctun_test_resume(G.tun, 1, 4242, out, sizeof out); /* neues E wie nach dem TLS-Aufbau */
            _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,"
                        "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"rtok\":\"%s\",\"rttl\":90}", key_a, tok1);
            loctun_test_line(G.tun, 9, line, out, sizeof out);
            loctun_test_line(G.tun, 0, state, out, sizeof out);
            loctun_test_line(G.tun, 0, peer, out, sizeof out);
            loctun_test_resume(G.tun, 4, 0, a, sizeof a);
            tx = w500_num(a, "base") + w500_num(a, "qn");
            loctun_test_resume(G.tun, 2, 0, out, sizeof out);
            _snprintf_s(line, sizeof line, _TRUNCATE, badw[k], key_b, tx, tok2);
            loctun_test_line(G.tun, 0, line, out, sizeof out);
            loctun_test_resume(G.tun, 4, 0, b, sizeof b);
            good += w500_num(a, "valid") == 1 && w500_num(b, "links") == 0 && w500_num(b, "susp") == 0;
        }
        CHECK(good == 3, "W500: resumed mit fremder cid, rx ausserhalb oder kaputtem Token -> Neuaufbau");
    }
    /* 6. Frist abgelaufen -> lb_close */
    loctun_test_resume(G.tun, 1, 4242, out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,"
                "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"rtok\":\"%s\",\"rttl\":90}", key_a, tok1);
    loctun_test_line(G.tun, 9, line, out, sizeof out);
    loctun_test_line(G.tun, 0, state, out, sizeof out);
    loctun_test_line(G.tun, 0, peer, out, sizeof out);
    loctun_test_resume(G.tun, 2, 0, out, sizeof out);
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    loctun_test_resume(G.tun, 5, 0, out, sizeof out);
    loctun_test_resume(G.tun, 4, 0, b, sizeof b);
    CHECK(w500_num(a, "susp") == 1 && w500_num(a, "valid") == 1 && w500_num(b, "susp") == 0 && w500_num(b, "links") == 0,
          "W500: Frist abgelaufen -> lb_close wie bisher (Mitspieler getrennt)");
    CHECK(w500_num(b, "brk") == w500_num(a, "brk"), "W836 K32: Frist-Ende nach dem Abriss zaehlt nicht doppelt");
    /* 7. Gast (kein Konto): kein rs, Abriss = lb_close */
    loctun_test_resume(G.tun, 1, 0, out, sizeof out);
    loctun_test_resume(G.tun, 3, 0, out, sizeof out);
    CHECK(!strstr(out, "\"rs\":1"), "W500: Gast bittet nicht um Fortsetzung");
    loctun_test_line(G.tun, 9, line, out, sizeof out);
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(w500_num(a, "count") == 0, "W500: Gast nimmt kein Token an");
    /* ---- W517 HOSTRESUME: Frist rttl - 10 s, Stille-Erkennung, Hinweis, "bye" ---- */
    {
        char wl[1024];
        _snprintf_s(wl, sizeof wl, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,"
                    "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"rtok\":\"%s\",\"rttl\":120}", key_a, tok1);
        loctun_test_resume(G.tun, 1, 4242, out, sizeof out);
        loctun_test_line(G.tun, 9, wl, out, sizeof out);
        loctun_test_line(G.tun, 0, state, out, sizeof out);
        loctun_test_line(G.tun, 0, peer, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, a, sizeof a);
        tx = w500_num(a, "base") + w500_num(a, "qn");
        loctun_test_resume(G.tun, 10, 39000, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(w500_num(a, "count") == 1 && w500_num(b, "susp") == 0, "W517: 39 s ohne Zeile vom Treffpunkt -> noch kein Abriss");
        loctun_test_resume(G.tun, 10, 2000, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(w500_num(b, "susp") == 1 && w500_num(b, "links") == 1 && w500_num(b, "valid") == 1,
              "W517: 40 s Stille (stiller Abriss) -> Fortsetzung, Mitspieler bleiben");
        CHECK(w500_num(b, "dl") == 110000, "W517: Frist des Clients rttl - 10 s (110 s bei rttl 120)");
        CHECK(w500_num(b, "hint") == 0 && w500_num(b, "relink") == 0, "W517: kein Hinweis in den ersten 3 s der Luecke");
        loctun_test_resume(G.tun, 10, 3500, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(w500_num(b, "hint") == 1 && w500_num(b, "relink") == 1 && w500_num(b, "lobby") == 3,
              "W517: nach 3 s Hinweis \"Reconnecting\" (Spiel sieht weiter die Lobby)");
        loctun_test_resume(G.tun, 3, 0, out, sizeof out);
        _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,"
                    "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"resumed\":true,\"rx\":%lld,\"rtok\":\"%s\",\"rttl\":120}",
                    key_b, tx, tok2);
        loctun_test_line(G.tun, 0, line, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(w500_num(b, "susp") == 0 && w500_num(b, "relink") == 2 && w500_num(b, "hint") == 0 && w500_num(b, "links") == 1,
              "W517: Fortsetzung gelingt -> Hinweis \"wieder verbunden\"");
        loctun_test_resume(G.tun, 9, 0, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(strstr(out, "{\"t\":\"bye\"}") != NULL && w500_num(b, "bye") == 1,
              "W517: Spiel endet geordnet -> \"bye\" an den Treffpunkt");
        loctun_test_resume(G.tun, 2, 0, out, sizeof out);
        loctun_test_resume(G.tun, 10, 4000, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(w500_num(b, "hint") == 0 && w500_num(b, "st") == 0, "W517: nach \"bye\" keine Neuverbindung, kein Hinweis");
        loctun_test_resume(G.tun, 11, 0, out, sizeof out);
        /* Frist vorbei, Hinweis lief -> "gescheitert" */
        loctun_test_resume(G.tun, 5, 0, out, sizeof out);
        loctun_test_resume(G.tun, 1, 4242, out, sizeof out);
        loctun_test_line(G.tun, 9, wl, out, sizeof out);
        loctun_test_line(G.tun, 0, state, out, sizeof out);
        loctun_test_line(G.tun, 0, peer, out, sizeof out);
        loctun_test_resume(G.tun, 2, 0, out, sizeof out);
        loctun_test_resume(G.tun, 10, 3500, out, sizeof out);
        loctun_test_resume(G.tun, 5, 0, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(w500_num(b, "relink") == 3 && w500_num(b, "susp") == 0 && w500_num(b, "links") == 0,
              "W517: Frist vorbei -> Hinweis \"gescheitert\", Neuaufbau wie bisher");
        /* Ablehnung der Fortsetzung: den ungenutzten normalen Einstieg mit "bye" abmelden */
        loctun_test_resume(G.tun, 1, 4242, out, sizeof out);
        loctun_test_line(G.tun, 9, wl, out, sizeof out);
        loctun_test_line(G.tun, 0, state, out, sizeof out);
        loctun_test_line(G.tun, 0, peer, out, sizeof out);
        loctun_test_resume(G.tun, 2, 0, out, sizeof out);
        _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":31,\"udp_key\":\"%s\",\"udp_port\":47000,"
                    "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"rtok\":\"%s\",\"rttl\":120}", key_a, tok1);
        loctun_test_line(G.tun, 0, line, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(strstr(out, "{\"t\":\"bye\"}") != NULL && w500_num(b, "susp") == 0 && w500_num(b, "links") == 0,
              "W517: Fortsetzung abgelehnt -> ungenutzten Einstieg mit \"bye\" abmelden, dann Neuaufbau");
        /* aelterer Dienst (rttl 90): Frist 80 s */
        _snprintf_s(wl, sizeof wl, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,"
                    "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"rtok\":\"%s\",\"rttl\":90}", key_a, tok1);
        loctun_test_resume(G.tun, 5, 0, out, sizeof out);
        loctun_test_resume(G.tun, 1, 4242, out, sizeof out);
        loctun_test_line(G.tun, 9, wl, out, sizeof out);
        loctun_test_line(G.tun, 0, state, out, sizeof out);
        loctun_test_resume(G.tun, 2, 0, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(w500_num(b, "susp") == 1 && w500_num(b, "dl") == 80000, "W517: aelterer Dienst (rttl 90) -> Frist 80 s");
        loctun_test_resume(G.tun, 5, 0, out, sizeof out);
    }
    /* ---- W519 STALLHOLD: Zustand des Mitspielers fuer das Halten, peer_conn vom Treffpunkt ---- */
    {
        char wl[1024];
        static const char state1[] = "{\"t\":\"lobby_state\",\"lobby\":{\"id\":3,\"members\":[{\"client_id\":9}],"
                                     "\"play_mode\":\"sim\"}}";
        uint32_t pv = ip4("127.77.1.2");
        int age = 0;
        _snprintf_s(wl, sizeof wl, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,"
                    "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"rtok\":\"%s\",\"rttl\":120}", key_a, tok1);
        loctun_test_resume(G.tun, 1, 4242, out, sizeof out);
        loctun_test_line(G.tun, 9, wl, out, sizeof out);
        loctun_test_line(G.tun, 0, state, out, sizeof out);
        loctun_test_line(G.tun, 0, peer, out, sizeof out);
        CHECK(loctun_peer_stall(G.tun, pv, &age) == 0 && age == -1, "W519: Mitspieler ohne aufgebaute Verbindung -> nie halten");
        loctun_test_resume(G.tun, 12, pv, out, sizeof out);
        CHECK(loctun_peer_stall(G.tun, pv, &age) == 1 && age >= 0 && age < 1000,
              "W519: Verbindung steht, Transport hoert ihn -> Stau (halten, Spiel des Mitspielers steht)");
        loctun_test_resume(G.tun, 13, 5000, out, sizeof out);
        CHECK(loctun_peer_stall(G.tun, pv, &age) == 2 && age >= 5000, "W519: Transport still, kein Abgang gemeldet -> Stau");
        CHECK(loctun_peer_stall(G.tun, ip4("127.77.1.3"), NULL) == 0, "W519: fremde Adresse -> keine Verbindung");
        loctun_test_line(G.tun, 0, "{\"t\":\"peer_conn\",\"cid\":77,\"st\":\"lost\",\"why\":\"timeout\"}", out, sizeof out);
        CHECK(loctun_peer_stall(G.tun, pv, NULL) == 2, "W519: peer_conn lost/timeout (Stille) bleibt ein Stau");
        loctun_test_line(G.tun, 0, "{\"t\":\"peer_conn\",\"cid\":77,\"st\":\"lost\",\"why\":\"protocol\"}", out, sizeof out);
        loctun_test_line(G.tun, 0, "{\"t\":\"peer_conn\",\"cid\":78,\"st\":\"lost\",\"why\":\"reset\"}", out, sizeof out);
        loctun_test_line(G.tun, 0, "{\"t\":\"peer_conn\",\"cid\":-1,\"st\":\"lost\",\"why\":\"reset\"}", out, sizeof out);
        loctun_test_line(G.tun, 0, "{\"t\":\"peer_conn\",\"cid\":77,\"st\":\"lostlost\",\"why\":\"reset\"}", out, sizeof out);
        loctun_test_line(G.tun, 0, "{\"t\":\"peer_conn\",\"cid\":77,\"st\":\"lost\",\"why\":\"resetresetreset\"}", out, sizeof out);
        CHECK(loctun_peer_stall(G.tun, pv, NULL) == 2,
              "W519: peer_conn mit fremdem Code / fremder bzw. ungueltiger cid / zu langen Werten -> verworfen");
        loctun_test_line(G.tun, 0, "{\"t\":\"peer_conn\",\"cid\":77,\"st\":\"lost\",\"why\":\"reset\"}", out, sizeof out);
        CHECK(loctun_peer_stall(G.tun, pv, NULL) == 3, "W519: peer_conn lost/reset (Rechner beendete die Verbindung) -> Abgang");
        loctun_test_line(G.tun, 0, "{\"t\":\"peer_conn\",\"cid\":77,\"st\":\"back\"}", out, sizeof out);
        CHECK(loctun_peer_stall(G.tun, pv, NULL) == 2, "W519: peer_conn back (fortgesetzt) -> wieder Stau statt Abgang");
        loctun_test_line(G.tun, 0, "{\"t\":\"peer_conn\",\"cid\":77,\"st\":\"lost\",\"why\":\"closed\"}", out, sizeof out);
        CHECK(loctun_peer_stall(G.tun, pv, NULL) == 3, "W519: peer_conn lost/closed -> Abgang");
        loctun_test_line(G.tun, 0, "{\"t\":\"peer_conn\",\"cid\":77,\"st\":\"back\"}", out, sizeof out);
        loctun_test_line(G.tun, 0, state1, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(loctun_peer_stall(G.tun, pv, NULL) == 3 && w500_num(b, "gh") == 1,
              "W519: Mitspieler nicht mehr in der Lobby (Treffpunkt) -> Abgang, kein Halten");
        loctun_test_resume(G.tun, 12, 0, out, sizeof out);
        CHECK(loctun_peer_stall(G.tun, pv, NULL) == 0, "W519: Verbindung beendet -> keine Verbindung");
        loctun_test_resume(G.tun, 5, 0, out, sizeof out);
    }
    /* ---- W545: session_replaced (zweite Instanz desselben Kontos) -> keine Fortsetzung, keine sofortige Neuanmeldung ---- */
    {
        char wl[1024];
        _snprintf_s(wl, sizeof wl, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,"
                    "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"rtok\":\"%s\",\"rttl\":120}", key_a, tok1);
        loctun_test_resume(G.tun, 1, 4242, out, sizeof out);
        loctun_test_line(G.tun, 9, wl, out, sizeof out);
        loctun_test_line(G.tun, 0, state, out, sizeof out);
        loctun_test_line(G.tun, 0, peer, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, a, sizeof a);
        loctun_test_line(G.tun, 0, "{\"t\":\"error\",\"code\":\"session_replaced\",\"msg\":\"signed in elsewhere\"}", out,
                         sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(w500_num(a, "count") == 1 && w500_num(a, "links") == 1 && w500_num(b, "susp") == 0 &&
                  w500_num(b, "links") == 0 && w500_num(b, "st") == 0 && w500_num(b, "count") == 0 && w500_tok(b, ""),
              "W545: session_replaced -> Sitzung beendet, keine Fortsetzung (Token geloescht, Mitspieler getrennt)");
        w500_val(b, "err", v1, sizeof v1);
        CHECK(strcmp(v1, "replaced") == 0 && w500_num(b, "ntry") >= 590,
              "W545: session_replaced -> Launcher-Grund \"replaced\", naechster Versuch erst in 10 min (kein Ping-Pong)");
        loctun_test_resume(G.tun, 6, 0, out, sizeof out);
        loctun_test_resume(G.tun, 4, 0, b, sizeof b);
        CHECK(w500_num(b, "st") == 0, "W545: lb_poll baut danach keine Verbindung auf");
    }
    /* ---- W548 NET-LOBBY-BUGS (#120/#141): XNetXnAddrToInAddr waehrend eine Mitspieler-Verbindung aufgebaut wird ---- */
    {
        char wl[1024];
        uint32_t pv = ip4("127.77.4.5"), px = ip4("127.77.4.6"), py = ip4("127.77.4.7");
        int w = 0, r;
        w548_up up;
        HANDLE th;
        _snprintf_s(wl, sizeof wl, _TRUNCATE, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"%s\",\"udp_port\":47000,"
                    "\"pilot\":\"Res\",\"guest\":false,\"relays\":[],\"rtok\":\"%s\",\"rttl\":120}", key_a, tok1);
        loctun_test_resume(G.tun, 1, 4242, out, sizeof out);
        loctun_test_line(G.tun, 9, wl, out, sizeof out);
        loctun_test_line(G.tun, 0, state, out, sizeof out);
        loctun_test_line(G.tun, 0, peer, out, sizeof out);
        CHECK(G.xna_wait_ms == 6000, "W548: Standard 6 s Warten auf eine Mitspieler-Verbindung im Aufbau");
        CHECK(loctun_pending(G.tun, LOCNET_XNA_PENDING_AGE_MS) == 1 && !locnet_addr_known(&G, pv),
              "W548: gepaarter Mitspieler ohne Weg = Verbindung im Aufbau, vip noch unbekannt");
        G.xna_wait_ms = 600;
        r = locnet_addr_resolve(&G, px, &w);
        CHECK(r == 0 && w >= 580 && w < 2000, "W548: Verbindung kommt nicht -> nach der Frist Fehler wie vorher (WSAEINVAL)");
        r = locnet_addr_resolve(&G, px, &w);
        CHECK(r == 0 && w == -1, "W548: dieselbe Adresse noch einmal -> kein zweites Warten (Merker 30 s)");
        up.t = G.tun;
        up.vip = pv;
        up.ms = 200;
        G.xna_wait_ms = 6000;
        th = CreateThread(NULL, 0, w548_up_thread, &up, 0, NULL);
        r = locnet_addr_resolve(&G, pv, &w);
        if (th) {
            WaitForSingleObject(th, 5000);
            CloseHandle(th);
        }
        CHECK(r == 1 && w >= 150 && w < 1500,
              "W548: Verbindung steht nach 0,2 s -> XNetXnAddrToInAddr gelingt (kein Lobby-Zustand 0x52 'cannot connect to Xbox Live')");
        CHECK(loctun_pending(G.tun, LOCNET_XNA_PENDING_AGE_MS) == 0, "W548: nach dem Aufbau keine Verbindung mehr im Aufbau");
        r = locnet_addr_resolve(&G, py, &w);
        CHECK(r == 0 && w == -1, "W548: fremde Adresse ohne Verbindung im Aufbau -> sofort Fehler (W334 bleibt)");
        CHECK(locnet_addr_resolve(&G, pv, &w) == 1 && w == -1, "W548: verbundener Mitspieler -> sofort");
        CHECK(G.xna_waits == 2 && G.xna_ok == 1 && G.xna_fail == 1, "W548: Zaehler gewartet/steht/zu spaet");
        loctun_test_resume(G.tun, 12, 0, out, sizeof out);
        G.xna_wait_ms = 0;
        loctun_test_resume(G.tun, 5, 0, out, sizeof out);
        loctun_test_resume(G.tun, 1, 4242, out, sizeof out);
        loctun_test_line(G.tun, 9, wl, out, sizeof out);
        loctun_test_line(G.tun, 0, state, out, sizeof out);
        loctun_test_line(G.tun, 0, peer, out, sizeof out);
        r = locnet_addr_resolve(&G, ip4("127.77.4.8"), &w);
        CHECK(r == 0 && w == -1, "W548: loc_xnaddr_wait_ms=0 -> altes Verhalten (sofort Fehler)");
        loctun_test_resume(G.tun, 5, 0, out, sizeof out);
    }
    locnet_shutdown(&G);
    printf("W500 Fortsetzung: %d/%d OK\n", s_ok - ok0, s_n - n0);
}

static void w446_snchat_tun_tests(void)
{
    static const char welcome[] = "{\"t\":\"welcome\",\"v\":2,\"client_id\":7,\"udp_key\":\"000000000000000000000000000000000000"
                                  "0000000000000000000000000000\",\"udp_port\":47000,\"pilot\":\"Host\",\"guest\":true,"
                                  "\"relays\":[],\"chat\":true}";
    locnet G;
    loctun_cfg c;
    char out[8192];
    int pass;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL);
    for (pass = 0; pass < 2; pass++) { /* 0 = Ablauf, 1 = TEST join_delay_ms (Lobby erst spaeter) */
        if (!locnet_init(&G, "127.0.0.61", 47900 + pass * 40, "none", 10, lg)) {
            CHECK(0, "W446: Instanz startet");
            return;
        }
        loctun_cfg_default(&c);
        c.port = (uint16_t)(47990 + pass);
        c.proxy_base = (uint16_t)(22500 + pass * 200); /* W878: -26000 (dynamischer Bereich ab 49152) */
        c.allow_public = 1;
        strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44997");
        strcpy_s(c.pilot, sizeof c.pilot, "Host");
        if (pass) c.join_delay_ms = 600000;
        G.tun = loctun_start(&c, &G, NULL, lg);
        if (!G.tun) {
            CHECK(0, "W446: Transport startet");
            locnet_shutdown(&G);
            return;
        }
        loctun_set_snchat(G.tun, w446_cb, pass ? 0 : 1); /* pass 1: Schalter erst nach dem welcome */
        loctun_test_line(G.tun, 7, NULL, out, sizeof out);
        CHECK(loctun_snchat_state(G.tun) == 0 && !strstr(out, "chat_sub"), "W446: vor dem welcome kein Abonnement");
        loctun_test_line(G.tun, 0, welcome, out, sizeof out);
        if (pass) {
            CHECK(!strstr(out, "lobby_create") && !strstr(out, "chat_sub"),
                  "W446: ohne Schalter kein chat_sub (auch kein Abbestellen); TEST join_delay: Lobby noch nicht");
            loctun_set_snchat(G.tun, w446_cb, 1);
            loctun_test_line(G.tun, 0, NULL, out, sizeof out);
            CHECK(!strstr(out, "lobby_create") && strstr(out, "{\"t\":\"chat_sub\",\"on\":true,\"hist\":true}"),
                  "W446 TEST join_delay: steelnet ja (mit Verlauf), Lobby noch nicht");
            locnet_shutdown(&G);
            break;
        }
        CHECK(loctun_snchat_state(G.tun) == 1 && strstr(out, "{\"t\":\"chat_sub\",\"on\":true,\"hist\":true}") &&
                  strstr(out, "lobby_create"), "W446: welcome chat:true -> Abonnement mit Verlauf (Lobby wie bisher)");
        CHECK(loctun_snchat_send(G.tun, "{\"t\":\"chat\",\"text\":\"x\"}", 24) == 0, "W446: Senden erst abonniert");
        loctun_test_line(G.tun, 0, "{\"t\":\"chat_sub\",\"on\":true}", out, sizeof out);
        CHECK(loctun_snchat_state(G.tun) == 2, "W446: chat_sub on -> abonniert");
        loctun_test_line(G.tun, 0, "{\"t\":\"chat\",\"id\":5,\"from\":\"Alpha\",\"text\":\"hi \\u00e4 \\ud83d\\ude00\",\"ts\":1}", out,
                         sizeof out);
        CHECK(s_w446_n[0] == 1 && strcmp(s_w446_from, "Alpha") == 0 && strcmp(s_w446_txt, "hi \xC3\xA4 \xF0\x9F\x98\x80") == 0,
              "W446: Nachricht an den Chat (Name, UTF-8 aus \\u und Surrogatpaar)");
        loctun_test_line(G.tun, 0, "{\"t\":\"chat\",\"id\":3,\"from\":\"Bravo\",\"text\":\"alt\",\"ts\":1,\"hist\":1}", out, sizeof out);
        CHECK(s_w446_n[1] == 1 && strcmp(s_w446_from, "Bravo") == 0, "W446: Verlaufszeile als Verlauf");
        {
            static const char *const bad[] = {
                "{\"t\":\"chat\",\"id\":6,\"text\":\"x\"}",                                      /* ohne Absender */
                "{\"t\":\"chat\",\"id\":6,\"from\":\"\",\"text\":\"x\"}",                         /* leerer Absender */
                "{\"t\":\"chat\",\"id\":6,\"from\":\"ABCDEFGHIJKLMNOPQRS\",\"text\":\"x\"}",      /* zu lang */
                "{\"t\":\"chat\",\"id\":6,\"from\":7,\"text\":\"x\"}",                            /* keine Zeichenkette */
                "{\"t\":\"chat\",\"id\":6,\"from\":\"A\",\"text\":5}",                            /* Text keine Zeichenkette */
                "{\"t\":\"chat\",\"id\":6,\"from\":\"A\",\"text\":\"a\\qb\"}",                    /* kaputtes Escape */
                "{\"t\":\"chat\",\"id\":6,\"from\":\"A\",\"text\":\"\"}",                         /* leer */
                "{\"t\":\"chat\",\"id\":6,\"from\":\"A\\u0001\",\"text\":\"x\"}" };               /* Escape im Namen */
            int k;
            LONG before = s_w446_n[0];
            for (k = 0; k < (int)(sizeof bad / sizeof bad[0]); k++) loctun_test_line(G.tun, 0, bad[k], out, sizeof out);
            CHECK(s_w446_n[0] == before, "W446: 8 ungueltige chat-Zeilen verworfen");
        }
        loctun_test_line(G.tun, 0, "{\"t\":\"chat_status\",\"code\":\"rate\"}", out, sizeof out);
        CHECK(s_w446_n[2] == 1 && strcmp(s_w446_txt, "rate") == 0, "W446: Statuscode an den Chat");
        loctun_test_line(G.tun, 0, "{\"t\":\"chat_status\",\"code\":\"ok\",\"id\":9}", out, sizeof out);
        loctun_test_line(G.tun, 0, "{\"t\":\"chat_status\",\"code\":\"R4te!\"}", out, sizeof out);
        CHECK(s_w446_n[2] == 1, "W446: ok und unbekannte Form ohne Meldung");
        CHECK(loctun_snchat_send(G.tun, "{\"t\":\"chat\",\"text\":\"hallo\"}", 28) == 1, "W446: Zeile eingereiht");
        loctun_test_line(G.tun, 0, NULL, out, sizeof out);
        CHECK(strstr(out, "{\"t\":\"chat\",\"text\":\"hallo\"}\n") != NULL, "W446: eingereihte Zeile ueber den Steuerkanal gesendet");
        loctun_set_snchat(G.tun, w446_cb, 0);
        loctun_test_line(G.tun, 0, NULL, out, sizeof out);
        CHECK(strstr(out, "{\"t\":\"chat_sub\",\"on\":false,\"hist\":false}") != NULL, "W446: Schalter aus -> abbestellt");
        loctun_test_line(G.tun, 0, "{\"t\":\"chat_sub\",\"on\":false}", out, sizeof out);
        loctun_test_line(G.tun, 0, "{\"t\":\"chat\",\"id\":7,\"from\":\"Alpha\",\"text\":\"spaet\",\"ts\":1}", out, sizeof out);
        CHECK(loctun_snchat_state(G.tun) == 1 && s_w446_n[0] == 1, "W446: nicht abonniert -> nichts angenommen");
        loctun_set_snchat(G.tun, w446_cb, 1);
        loctun_test_line(G.tun, 0, NULL, out, sizeof out);
        CHECK(strstr(out, "{\"t\":\"chat_sub\",\"on\":true,\"hist\":false}") != NULL,
              "W446: erneut abonniert ohne zweiten Verlauf (keine Doppel)");
        loctun_test_line(G.tun, 0, "{\"t\":\"welcome\",\"v\":2,\"client_id\":7,\"udp_key\":\"0000000000000000000000000000000000000000"
                                   "000000000000000000000000\",\"udp_port\":47000,\"pilot\":\"Host\",\"relays\":[]}", out, sizeof out);
        CHECK(loctun_snchat_state(G.tun) == 0 && !strstr(out, "chat_sub"), "W446: aelterer Dienst ohne chat-Feld -> kein Tab");
        loctun_set_snchat(G.tun, NULL, 0);
        locnet_shutdown(&G);
    }
}

/* W487 LIVE-GAMERTAG: Gamertag im welcome (nur Konto-Sitzungen, Regel wie steelcore, ungueltig = keiner) */
/* ---------- W826 HW-BIND: PC-Hash aus SB_LOC_AUTH ins hello, Ablehnung -> Gast (ohne Netz) ---------- */
static void w826_hw_tests(void)
{
    static const char g64[] = "0101010101010101010101010101010101010101010101010101010101010101";
    static const char hw[] = "f2fa80646045f5a94494b42996e87716962a362a1a84d37378e7d456b2df383f";
    static const char *const err_codes[] = {"pc_bound", "hw_moved", "hw_required", "rate_limited"}; /* N1: rate_limited vor dem welcome */
    locnet G;
    loctun_cfg c;
    char out[8192], line[256];
    int pass, n0 = s_n, ok0 = s_ok;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL);
    /* 0..3 = mit PC-Hash + Ablehnung (je Code), 4 = ohne PC-Hash (aelterer Launcher), 5..8 = ungueltige Formen */
    for (pass = 0; pass < 9; pass++) {
        if (!locnet_init(&G, "127.0.0.62", (uint16_t)(46620 + pass * 40), "none", 10, lg)) {
            CHECK(0, "W826: Instanz startet");
            return;
        }
        loctun_cfg_default(&c);
        c.port = (uint16_t)(46400 + pass);
        c.proxy_base = (uint16_t)(42100 + pass * 200);
        c.allow_public = 1;
        strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44995");
        strcpy_s(c.pilot, sizeof c.pilot, "Host");
        if (pass < 4) _snprintf_s(c.auth, sizeof c.auth, _TRUNCATE, "5:9999999999:%s:%s", g64, hw);
        else if (pass == 4) _snprintf_s(c.auth, sizeof c.auth, _TRUNCATE, "5:9999999999:%s", g64);
        else if (pass == 5) _snprintf_s(c.auth, sizeof c.auth, _TRUNCATE, "5:9999999999:%s:%s", g64, "F2FA80646045F5A94494B42996E87716962A362A1A84D37378E7D456B2DF383F");
        else if (pass == 6) _snprintf_s(c.auth, sizeof c.auth, _TRUNCATE, "5:9999999999:%s:%.63s", g64, hw);
        else if (pass == 7) _snprintf_s(c.auth, sizeof c.auth, _TRUNCATE, "5:9999999999:%s;%s", g64, hw);
        else _snprintf_s(c.auth, sizeof c.auth, _TRUNCATE, "5:9999999999:%s:%s\",\"x\":\"", g64, hw);
        G.tun = loctun_start(&c, &G, NULL, lg);
        if (!G.tun) {
            CHECK(0, "W826: Transport startet");
            locnet_shutdown(&G);
            return;
        }
        loctun_test_resume(G.tun, 3, 0, out, sizeof out); /* hello senden */
        if (pass < 4) {
            CHECK(strstr(out, "\"account\":5,\"exp\":9999999999,\"hw\":\"f2fa80646045") != NULL &&
                      loctun_auth_state(G.tun) == 1,
                  "W826: hello traegt den PC-Hash hinter account/exp");
            _snprintf_s(line, sizeof line, _TRUNCATE, "{\"t\":\"error\",\"code\":\"%s\",\"msg\":\"x\"}", err_codes[pass]);
            loctun_test_line(G.tun, 0, line, out, sizeof out);
            CHECK(loctun_auth_state(G.tun) == -1, "W826: pc_bound/hw_moved/hw_required/rate_limited vor dem welcome -> Konto abgelehnt (wie auth_failed)");
            loctun_test_resume(G.tun, 3, 0, out, sizeof out);
            CHECK(!strstr(out, "\"account\"") && !strstr(out, "\"hw\""), "W826: danach hello als Gast, ohne PC-Hash");
        } else if (pass == 4) {
            CHECK(strstr(out, "\"account\":5") && !strstr(out, "\"hw\""),
                  "W826: ohne PC-Hash (aelterer Launcher) hello mit Konto, ohne hw");
        } else {
            CHECK(!strstr(out, "\"account\"") && !strstr(out, "\"hw\"") && !strstr(out, "\"x\"") &&
                      loctun_auth_state(G.tun) == 0,
                  "W826: ungueltiger PC-Hash in SB_LOC_AUTH -> Gast (nichts ins hello eingeschleust)");
        }
        locnet_shutdown(&G);
    }
    printf("W826 PC-Bindung: %d/%d OK\n", s_ok - ok0, s_n - n0);
}

static void w487_gamertag_tests(void)
{
    static const char w1[] = "{\"t\":\"welcome\",\"v\":2,\"client_id\":7,\"udp_key\":\"00000000000000000000000000000000000000"
                             "00000000000000000000000000\",\"udp_port\":47000,\"pilot\":\"acct name\",\"guest\":false,"
                             "\"relays\":[],\"gamertag\":\"Night Hawk\"}";
    static const char *const bad[] = {"\"1Hawk\"", "\"Night  Hawk\"", "\"Night_Hawk\"", "\"ABCDEFGHIJKLMNOP\"", "\"\"",
                                      "\"Hawk \"", "42", "\"ABCDEFGHIJKLMNOPQRSTUVWXYZABCDEFGHIJ\""};
    locnet G;
    loctun_cfg c;
    char out[8192], line[512], g[24];
    int pass, i, nbad = 0;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL);
    for (pass = 0; pass < 2; pass++) { /* 0 = Konto, 1 = Gast */
        if (!locnet_init(&G, "127.0.0.62", 47700 + pass * 40, "none", 10, lg)) {
            CHECK(0, "W487: Instanz startet");
            return;
        }
        loctun_cfg_default(&c);
        c.port = (uint16_t)(47980 + pass);
        c.proxy_base = (uint16_t)(22900 + pass * 200); /* W878: -26000 (dynamischer Bereich ab 49152) */
        c.allow_public = 1;
        strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44996");
        strcpy_s(c.pilot, sizeof c.pilot, "Host");
        if (!pass)
            strcpy_s(c.auth, sizeof c.auth, "5:9999999999:0101010101010101010101010101010101010101010101010101010101010101");
        G.tun = loctun_start(&c, &G, NULL, lg);
        if (!G.tun) {
            CHECK(0, "W487: Transport startet");
            locnet_shutdown(&G);
            return;
        }
        loctun_test_line(G.tun, 7, NULL, out, sizeof out);
        CHECK(!loctun_my_gamertag(G.tun, g, sizeof g) && !g[0], "W487: vor dem welcome kein Gamertag");
        loctun_test_line(G.tun, 0, w1, out, sizeof out);
        if (pass) {
            CHECK(!loctun_my_gamertag(G.tun, g, sizeof g), "W487: Gast bekommt nie einen Gamertag (auch wenn gesendet)");
        } else {
            CHECK(loctun_my_gamertag(G.tun, g, sizeof g) && strcmp(g, "Night Hawk") == 0,
                  "W487: Gamertag aus dem welcome (Konto), unabhaengig vom Pilotnamen");
            for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++) {
                _snprintf_s(line, sizeof line, _TRUNCATE,
                            "{\"t\":\"welcome\",\"v\":2,\"client_id\":7,\"udp_key\":\"000000000000000000000000000000000000"
                            "0000000000000000000000000000\",\"udp_port\":47000,\"pilot\":\"acct name\",\"relays\":[],"
                            "\"gamertag\":%s}", bad[i]);
                loctun_test_line(G.tun, 0, line, out, sizeof out);
                nbad += !loctun_my_gamertag(G.tun, g, sizeof g);
            }
            CHECK(nbad == (int)(sizeof bad / sizeof bad[0]), "W487: ungueltiger Gamertag im welcome -> keiner (8 Faelle)");
            loctun_test_line(G.tun, 0, w1, out, sizeof out);
            loctun_test_line(G.tun, 0, "{\"t\":\"welcome\",\"v\":2,\"client_id\":7,\"udp_key\":\"0000000000000000000000000000"
                                       "000000000000000000000000000000000000\",\"udp_port\":47000,\"pilot\":\"acct name\","
                                       "\"relays\":[]}", out, sizeof out);
            CHECK(!loctun_my_gamertag(G.tun, g, sizeof g), "W487: neues welcome ohne Gamertag loescht den alten");
        }
        locnet_shutdown(&G);
    }
}

static void w420_ver_tests(void)
{
    w420_ver_case(43000, "0.3.2", "0.3.2", 1, "gleiche Version");
    w420_ver_case(43100, "0.3.2", "0.3.1", 0, "aeltere Version");
    w420_ver_case(43200, "0.3.2", "0.3.10", 0, "neuere Version");
    w420_ver_case(43300, "0.3.2", "-", 0, "aelterer Client ohne Versionsfeld");
}

/* ---------- W454 LOC-LAN-MODE: LAN ohne steelnet (reiner Kern + Transport ueber Loopback) ---------- */
static void w454_hex(const uint8_t *p, int n, char *out)
{
    static const char H[] = "0123456789abcdef";
    int i;
    for (i = 0; i < n; i++) {
        out[2 * i] = H[p[i] >> 4];
        out[2 * i + 1] = H[p[i] & 15];
    }
    out[2 * n] = 0;
}

static void w454_beacon_fixed(llan_beacon *o)
{
    int i;
    memset(o, 0, sizeof *o);
    o->tport = 47555;
    o->cid = 0x12345678u;
    strcpy_s(o->room, sizeof o->room, "LAN");
    o->room_id = llan_room_id("LAN");
    for (i = 0; i < 16; i++) o->nonce[i] = (uint8_t)i;
    for (i = 0; i < 32; i++) o->pub[i] = (uint8_t)(64 + i);
    strcpy_s(o->pilot, sizeof o->pilot, "Alice");
    strcpy_s(o->ver, sizeof o->ver, "0.4.1");
    o->mode = 1;
}

/* Vektoren unabhaengig mit Python hashlib berechnet (pbkdf2_hmac, sha256, hmac) - BERICHT_M2 W454 */
/* W519 STALLHOLD: Halten eines Stillstands im Spielstrom (reines Modul in loc_net_core.c, Zeit von aussen) */
static int s_w519_ps, s_w519_calls;
static int w519_peer(uint32_t vip, void *ctx)
{
    (void)vip;
    (void)ctx;
    s_w519_calls++;
    return s_w519_ps;
}

/* W555 SOLO-MODE (#144): BEGIN allein nur offline im System Link mit Schalter; Missionsende im Solo-Fall nur durch
 * Zeitende bzw. eigene Niederlage; Mehrspieler und andere Aufrufer unveraendert. */
static void w555_solo_unit_tests(void)
{
    const uint32_t rt = 0x2C0A2u, ra = 0x2C17Fu, rs = 0x2C1F8u, r4 = 0x2C246u, r3 = 0x2C295u, rp = 0x2C2C6u, r0 = 0x2C37Du;
    unsigned c;
    CHECK(lsolo_begin_ok(1, 2, 0, 0, 1), "W555: BEGIN allein - Schalter an, System Link, offline, 1 Teilnehmer");
    CHECK(!lsolo_begin_ok(0, 2, 0, 0, 1), "W555: Schalter aus -> Original (zu wenige Teilnehmer)");
    CHECK(!lsolo_begin_ok(1, 2, 0, 0, 2), "W555: 2 Teilnehmer -> Original-Regel (kein Solo)");
    CHECK(!lsolo_begin_ok(1, 2, 1, 0, 1), "W555: mit Treffpunkt (steelnet) kein Solo");
    CHECK(!lsolo_begin_ok(1, 2, 0, 1, 1), "W555: Xbox-Live-HLE kein Solo");
    CHECK(!lsolo_begin_ok(1, 0, 0, 0, 1) && !lsolo_begin_ok(1, 1, 0, 0, 1), "W555: Kampagne/Live Free Mission unberuehrt");
    CHECK(lsolo_alone(0x1u, 0) && lsolo_alone(0x8u, 3) && !lsolo_alone(0x3u, 0) && !lsolo_alone(0x1u, 1) &&
              !lsolo_alone(0x0u, 0) && !lsolo_alone(0x1u, 10),
          "W555: allein = Maske genau der eigene Platz");
    /* Solo, Seite 0: Siege gegen die leere Seite 1 (1, 3) und "Gegner weg" (9) unterdrueckt */
    CHECK(lsolo_end_suppress(1, 2, ra, 1, 0, 0x1, 0, 0), "W555: allein-Pruefung Code 1 (Seite 0 gewinnt) unterdrueckt");
    CHECK(lsolo_end_suppress(1, 2, ra, 9, 0, 0x1, 0, 0), "W555: Code 9 (Gegner weg) unterdrueckt");
    CHECK(lsolo_end_suppress(1, 2, rs, 1, 0, 0x1, 0, 0), "W555: Seite 1 leer -> Code 1 unterdrueckt");
    CHECK(lsolo_end_suppress(1, 2, r3, 3, 0, 0x1, 0, 0), "W555: Seite 1 aus (3) unterdrueckt");
    CHECK(lsolo_end_suppress(1, 2, r0, 1, 0, 0x1, 0, 0), "W555: Modus-0-Pruefung Code 1 unterdrueckt");
    CHECK(!lsolo_end_suppress(1, 2, rt, 6, 0, 0x1, 0, 0), "W555: Zeitende (6) bleibt");
    CHECK(!lsolo_end_suppress(1, 2, r4, 4, 0, 0x1, 0, 0), "W555: eigene Seite aus (4) bleibt");
    CHECK(!lsolo_end_suppress(1, 2, rp, 2, 0, 0x1, 0, 0), "W555: eigene Punkte 0 (2) bleibt");
    CHECK(!lsolo_end_suppress(1, 2, rp, 5, 0, 0x1, 0, 0), "W555: unentschieden (5) bleibt");
    /* Solo, Seite 1 (Platz 2) */
    CHECK(lsolo_end_suppress(1, 2, rs, 2, 0, 0x4, 2, 1) && lsolo_end_suppress(1, 2, r4, 4, 0, 0x4, 2, 1),
          "W555: Seite 1 - Sieg 2/4 gegen die leere Seite 0 unterdrueckt");
    CHECK(!lsolo_end_suppress(1, 2, rp, 1, 0, 0x4, 2, 1) && !lsolo_end_suppress(1, 2, r3, 3, 0, 0x4, 2, 1),
          "W555: Seite 1 - eigene Niederlage 1/3 bleibt");
    /* Modus 1: nur das Zeitende */
    CHECK(lsolo_end_suppress(1, 2, rp, 1, 1, 0x1, 0, 0) && !lsolo_end_suppress(1, 2, rt, 6, 1, 0x1, 0, 0),
          "W555: Modus 1 - nur noch einer (1) unterdrueckt, Zeitende bleibt");
    /* Mehrspieler und Abgrenzung */
    for (c = 1; c <= 10; c++) {
        if (lsolo_end_suppress(0, 2, ra, c, 0, 0x1, 0, 0) || lsolo_end_suppress(1, 2, ra, c, 0, 0x3, 0, 0) ||
            lsolo_end_suppress(1, 0, ra, c, 0, 0x1, 0, 0) || lsolo_end_suppress(1, 2, 0x1C491u, c, 0, 0x1, 0, 0) ||
            lsolo_end_suppress(1, 2, 0x2C460u, c, 0, 0x1, 0, 0))
            break;
    }
    CHECK(c == 11, "W555: nicht scharf / Mitspieler in der Maske / nicht System Link / andere Aufrufer -> nie unterdrueckt");
    /* W711 BOT-UX: Bots zaehlen bei BEGIN und im Lobby-Abbruch als Teilnehmer ihrer Seite (nur Bots mit Platz) */
    CHECK(lsolo_count_bots(1, 0, 3) == 3, "W711: BEGIN Host allein + 3 Gegner-Bots -> Gegenseite 3");
    CHECK(lsolo_count_bots(1, 1, 2) == 3, "W711: BEGIN 1 Mensch + 2 Bots auf der Gegenseite -> 3");
    CHECK(lsolo_count_bots(1, 0, 0) == 0, "W711: ohne Bots Originalwert (zu wenige Teilnehmer bleibt)");
    CHECK(lsolo_count_bots(1, 1, -1) == 1, "W711: ungueltige Bot-Zahl -> Originalwert");
    CHECK(lsolo_count_bots(0, 0, 3) == 0 && lsolo_count_bots(0, 1, 3) == 1, "W711/W836: ohne Bot-Sitzung unberuehrt");
    CHECK(lsolo_count_bots(lbr_session_ok(LBR_MODE_CAMPAIGN, 1), 1, 2) == 3 &&
              lsolo_count_bots(lbr_session_ok(LBR_MODE_LIVEFREE, 1), 1, 2) == 3 &&
              lsolo_count_bots(lbr_session_ok(LBR_MODE_CAMPAIGN, 0), 1, 2) == 1,
          "W836: Kampagne/Live Free Mission im Live-Fluss zaehlen Bots, ausserhalb nicht");
    CHECK(lsolo_cancel_bots_hold(1, 0, 1, 1) && lsolo_cancel_bots_hold(1, 2, 2, 3), "W711: Conquest/CTC Bot auf der Gegenseite haelt die Lobby");
    CHECK(!lsolo_cancel_bots_hold(1, 0, 0, 2), "W711: nur verbuendete Bots -> Original-Abbruch (Gegenseite leer)");
    CHECK(lsolo_cancel_bots_hold(1, 1, 0, 1) && !lsolo_cancel_bots_hold(1, 1, 0, 0), "W711: Battle Royal - ein Bot reicht");
    CHECK(!lsolo_cancel_bots_hold(0, 0, 3, 3), "W711/W836: ausserhalb einer Bot-Sitzung nie");
    { /* Kette mit der Belegung des Missionsstarts (lbr_assign, wie loc_bot_seats): Host allein (Platz 0, Seite 0) */
        lbr_roster r;
        int occ[10], sl[LBR_MAX], sd[LBR_MAX], i, o = 0, m = 0;
        for (i = 0; i < 10; i++) occ[i] = -1;
        occ[0] = 0;
        lbr_clear(&r, 7u);
        lbr_add(&r, LBR_SIDE_ENEMY, LBR_VT_RANDOM, 1);
        lbr_add(&r, LBR_SIDE_ENEMY, LBR_VT_RANDOM, 1);
        lbr_add(&r, LBR_SIDE_ALLY, LBR_VT_RANDOM, 1);
        lbr_assign(&r, occ, lbr_host_side(occ, 0), 0, sl, sd);
        for (i = 0; i < r.n; i++)
            if (sl[i] >= 0) { if (sd[i] == 0) m++; else o++; }
        CHECK(o == 2 && m == 1 && lsolo_count_bots(1, 0, o) == 2 && lsolo_cancel_bots_hold(1, 0, o, o + m),
              "W711: Host allein, Liste e,e,a -> 2 Gegner mit Platz, BEGIN und Lobby gehen");
        for (i = 1; i < 10; i++) occ[i] = 0; /* alle Plaetze von Menschen der eigenen Seite belegt: kein Bot bekommt Platz */
        lbr_assign(&r, occ, lbr_host_side(occ, 0), 0, sl, sd);
        for (o = 0, i = 0; i < r.n; i++) o += sl[i] >= 0;
        CHECK(o == 0 && lsolo_count_bots(1, 0, o) == 0, "W711: Bots ohne Platz zaehlen nicht");
    }
}

static void w519_hold_unit_tests(void)
{
    const SOCKET s = (SOCKET)0x1234, s2 = (SOCKET)0x1238;
    const uint32_t v = 0x0201407Fu, v2 = 0x0301407Fu;
    unsigned long long t0 = 1000000ull;
    locnet_hold_stats st;
    locnet_hold_info hi;
    int n0 = s_n, ok0 = s_ok, k, r;
    locnet_hold_reset();
    locnet_hold_config(2500, 0, 10000);
    CHECK(!locnet_hold_enabled() && locnet_hold_poll(s, v, t0, 0, w519_peer, NULL) == 0 &&
              locnet_hold_poll(s, v, t0 + 30000, 0, w519_peer, NULL) == 0,
          "W519: loc_stall_hold=0 -> nie halten (Original)");
    locnet_hold_config(2500, 12000, 10000);
    CHECK(!locnet_hold_enabled(), "W519: Obergrenze kleiner als Beginn + Restlauf -> aus");
    locnet_hold_config(2500, 60000, 10000);
    CHECK(locnet_hold_enabled(), "W519: Obergrenze 60 s -> an");
    s_w519_ps = LNH_PEER_ALIVE;
    s_w519_calls = 0;
    CHECK(locnet_hold_poll(s, v, t0, 0, w519_peer, NULL) == 0, "W519: erste Abfrage beginnt die Messung");
    CHECK(locnet_hold_poll(s, v, t0 + 50, 1, w519_peer, NULL) == 0 && locnet_hold_poll(s, v, t0 + 2000, 0, w519_peer, NULL) == 0 &&
              s_w519_calls == 0,
          "W519: Daten bzw. Stille < 2,5 s -> unveraendert, Transport nicht gefragt (Normalbetrieb bitgleich)");
    locnet_hold_get_stats(&st);
    CHECK(st.gaps == 0 && st.holds == 0, "W519: kurze Ruckler zaehlen nicht als Luecke");
    CHECK(locnet_hold_poll(s, v, t0 + 2600, 0, w519_peer, NULL) == 1 && locnet_hold_active(s),
          "W519: 2,5 s Stille, Transport sieht Stau -> als lesbar melden (Spiel zaehlt nicht weiter)");
    locnet_hold_get(&hi, t0 + 2600);
    CHECK(hi.active == 1 && hi.tracked == 1 && hi.vip == v && hi.silent_ms == 2550 && hi.left_ms == 60000 - 2550,
          "W519: Anzeige kennt Mitspieler, Stille und Restzeit bis zur Obergrenze");
    s_w519_ps = LNH_PEER_SILENT;
    CHECK(locnet_hold_poll(s, v, t0 + 30000, 0, w519_peer, NULL) == 1, "W519: Transport still (Netz weg), kein Abgang -> weiter halten");
    CHECK(locnet_hold_poll(s, v, t0 + 50049, 0, w519_peer, NULL) == 1, "W519: knapp vor Obergrenze - Restlauf -> weiter halten");
    CHECK(locnet_hold_poll(s, v, t0 + 50050, 0, w519_peer, NULL) == 0 && !locnet_hold_active(s),
          "W519: Obergrenze - 10 s erreicht -> Original-Grenze laeuft (Entfernen bei ~60 s, geordnet)");
    s_w519_calls = 0;
    CHECK(locnet_hold_poll(s, v, t0 + 52000, 0, w519_peer, NULL) == 0 && s_w519_calls == 0,
          "W519: nach der Obergrenze in derselben Luecke kein erneutes Halten");
    locnet_hold_get_stats(&st);
    CHECK(st.gaps == 1 && st.holds == 1 && st.held_cap == 1 && st.held_ok == 0 && st.gap_max_ms >= 51950,
          "W519: Zaehler Luecke 1, gehalten 1, Obergrenze 1");
    CHECK(locnet_hold_poll(s, v, t0 + 55000, 1, w519_peer, NULL) == 0, "W519: Daten wieder da -> unveraendert");
    locnet_hold_get_stats(&st);
    CHECK(st.gh[3] == 1 && st.held_ok == 0, "W519: beendete Luecke 30-60 s gezaehlt (ohne Fortsetzung, Obergrenze war erreicht)");
    /* zweite Luecke: Fortsetzung nach 8 s */
    s_w519_ps = LNH_PEER_ALIVE;
    CHECK(locnet_hold_poll(s, v, t0 + 58000, 0, w519_peer, NULL) == 1, "W519: neue Luecke -> wieder halten");
    CHECK(locnet_hold_poll(s, v, t0 + 63000, 1, w519_peer, NULL) == 0 && !locnet_hold_active(s), "W519: Daten -> Halten endet");
    locnet_hold_get_stats(&st);
    CHECK(st.held_ok == 1 && st.last_ok_ms == 8000 && st.gh[1] == 1 && st.holds == 2 && st.gaps == 2,
          "W519: Fortsetzung nach Stau gezaehlt (8 s, Klasse 5-15 s)");
    locnet_hold_get(&hi, t0 + 63000);
    CHECK(hi.last_ok_vip_set && hi.ok_vip == v && hi.ok_ms == 8000 && hi.active == 0, "W519: Anzeige bekommt die Fortsetzung einmal");
    locnet_hold_get(&hi, t0 + 63000);
    CHECK(!hi.last_ok_vip_set, "W519: Fortsetzungs-Meldung nur einmal");
    /* Abgang gemeldet: nie halten, auch nicht spaeter in derselben Luecke */
    s_w519_ps = LNH_PEER_GONE;
    CHECK(locnet_hold_poll(s, v, t0 + 66000, 0, w519_peer, NULL) == 0, "W519: Abgang gemeldet (Reset beim Treffpunkt) -> nicht halten");
    s_w519_ps = LNH_PEER_ALIVE;
    CHECK(locnet_hold_poll(s, v, t0 + 67000, 0, w519_peer, NULL) == 0, "W519: nach Abgangsmeldung in derselben Luecke nicht mehr halten");
    CHECK(locnet_hold_poll(s, v, t0 + 68000, 1, w519_peer, NULL) == 0, "W519: Daten beenden die Luecke");
    /* gehalten, dann Verbindung weg */
    CHECK(locnet_hold_poll(s, v, t0 + 71000, 0, w519_peer, NULL) == 1, "W519: Luecke 4 gehalten");
    s_w519_ps = LNH_PEER_NONE;
    CHECK(locnet_hold_poll(s, v, t0 + 72000, 0, w519_peer, NULL) == 0, "W519: Verbindung beendet -> Halten endet sofort");
    locnet_hold_get_stats(&st);
    CHECK(st.held_gone == 1 && st.holds == 3, "W519: gehalten, dann Abgang gezaehlt");
    /* kein Mitspieler / neue Socket-Nummer / Tabelle voll / Schliessen */
    s_w519_ps = LNH_PEER_ALIVE;
    CHECK(locnet_hold_poll(s2, 0, t0, 0, w519_peer, NULL) == 0 && locnet_hold_poll(s2, 0, t0 + 9000, 0, w519_peer, NULL) == 0,
          "W519: Strom ohne Mitspieler (vip 0) -> nie halten");
    locnet_hold_poll(s, v2, t0 + 80000, 0, w519_peer, NULL);
    CHECK(locnet_hold_poll(s, v2, t0 + 81000, 0, w519_peer, NULL) == 0, "W519: Socket-Nummer neu vergeben -> Messung beginnt frisch");
    CHECK(locnet_hold_poll(s, v2, t0 + 83000, 0, w519_peer, NULL) == 1, "W519: ... und haelt erst nach 2,5 s eigener Stille");
    locnet_hold_forget(s);
    CHECK(!locnet_hold_active(s), "W519: geschlossener Socket wird vergessen");
    locnet_hold_get_stats(&st);
    CHECK(st.gh[0] >= 1, "W519: Luecke endet mit dem Schliessen -> nach Laenge gezaehlt");
    for (k = 0; k < 16; k++) locnet_hold_poll((SOCKET)(0x2000 + 4 * k), v, t0, 0, w519_peer, NULL);
    r = locnet_hold_poll((SOCKET)0x3000, v, t0, 0, w519_peer, NULL);
    r |= locnet_hold_poll((SOCKET)0x3000, v, t0 + 9000, 0, w519_peer, NULL);
    CHECK(r == 0, "W519: Tabelle voll -> weiterer Strom nie gehalten (Original-Verhalten)");
    locnet_hold_get(&hi, t0 + 9000);
    CHECK(hi.tracked == 16, "W519: 16 Mitspieler-Stroeme verfolgt");
    for (k = 0; k < 16; k++) locnet_hold_poll((SOCKET)(0x2000 + 4 * k), v, t0 + 9000, 0, w519_peer, NULL);
    locnet_hold_get(&hi, t0 + 9000);
    CHECK(hi.active == 16 && hi.active >= hi.tracked, "W519: alle Mitspieler still -> Anzeige \"Verbindung unterbrochen\"");
    for (k = 0; k < 16; k++) locnet_hold_forget((SOCKET)(0x2000 + 4 * k));
    /* recv eines gehaltenen Stroms ohne Daten wartet nie (auch auf einem blockierenden Socket) */
    {
        locnet X;
        SOCKET ls = INVALID_SOCKET, cs = INVALID_SOCKET, as = INVALID_SOCKET;
        struct sockaddr_in a;
        int al = sizeof a;
        char rb[16];
        DWORD tq;
        if (locnet_init(&X, "127.0.0.63", 47860, "none", 10, lg)) {
            ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            a = sa(ip4("127.0.0.1"), 0);
            bind(ls, (struct sockaddr *)&a, sizeof a);
            listen(ls, 1);
            getsockname(ls, (struct sockaddr *)&a, &al);
            cs = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            connect(cs, (struct sockaddr *)&a, sizeof a);
            as = accept(ls, NULL, NULL);
            locnet_hold_poll(as, v, t0, 1, w519_peer, NULL);
            CHECK(locnet_hold_poll(as, v, t0 + 3000, 0, w519_peer, NULL) == 1, "W519: echter Strom gehalten");
            tq = GetTickCount();
            r = locnet_recv(&X, as, rb, sizeof rb, 0);
            CHECK(r == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK && GetTickCount() - tq < 500,
                  "W519: recv eines gehaltenen Stroms ohne Daten -> WSAEWOULDBLOCK sofort (nie blockieren)");
            send(cs, "\x37\x00\x00\x00", 4, 0);
            Sleep(50);
            r = locnet_recv(&X, as, rb, sizeof rb, 0);
            CHECK(r == 4, "W519: Daten waehrend des Haltens kommen normal an (Gastfilter wie immer)");
            locnet_hold_forget(as);
            closesocket(as);
            closesocket(cs);
            closesocket(ls);
            locnet_shutdown(&X);
        } else {
            CHECK(0, "W519: Instanz fuer recv-Fall startet");
        }
    }
    /* W707 NET-POLISH: Luecken nach Phase (Stand beim letzten echten Lesen gegen das Ende) und Ursache */
    locnet_hold_reset();
    locnet_hold_config(2500, 60000, 10000);
    s_w519_ps = LNH_PEER_ALIVE;
    locnet_hold_set_phase(LNH_PH_MISSION);
    locnet_hold_poll(s, v, t0, 1, w519_peer, NULL);
    locnet_hold_poll(s, v, t0 + 3000, 0, w519_peer, NULL);
    locnet_hold_poll(s, v, t0 + 4000, 1, w519_peer, NULL);
    locnet_hold_get_stats(&st);
    CHECK(st.gp[LNH_GP_MISSION] == 1 && st.gp[LNH_GP_M_PEER] == 1 && st.gp[LNH_GP_M_LINE] == 0 && st.gm[0] == 1 &&
              st.last_ph == LNH_GP_MISSION && st.last_cause == LNH_GC_PEER && st.last_ms == 4000,
          "W707: Luecke in der Mission, Transport hoerte den Mitspieler -> Mission/Spiel des Mitspielers stand");
    s_w519_ps = LNH_PEER_SILENT;
    locnet_hold_poll(s, v, t0 + 9000, 0, w519_peer, NULL);
    s_w519_ps = LNH_PEER_ALIVE;
    locnet_hold_poll(s, v, t0 + 9500, 0, w519_peer, NULL);
    locnet_hold_poll(s, v, t0 + 10000, 1, w519_peer, NULL);
    locnet_hold_get_stats(&st);
    CHECK(st.gp[LNH_GP_MISSION] == 2 && st.gp[LNH_GP_M_LINE] == 1 && st.gm[1] == 1 && st.last_cause == LNH_GC_LINE,
          "W707: Leitung zeitweise still -> Ursache Leitung (6 s, Klasse 5-15 s)");
    locnet_hold_set_phase(LNH_PH_MISSION); /* gleiche Phase: kein Uebergang */
    locnet_hold_poll(s, v, t0 + 13000, 0, w519_peer, NULL);
    locnet_hold_set_phase(LNH_PH_OUT);     /* Missionsende in der Luecke */
    locnet_hold_poll(s, v, t0 + 14000, 1, w519_peer, NULL);
    locnet_hold_poll(s, v, t0 + 17000, 0, w519_peer, NULL);
    locnet_hold_poll(s, v, t0 + 18000, 1, w519_peer, NULL);
    locnet_hold_poll(s, v, t0 + 21000, 0, w519_peer, NULL);
    locnet_hold_note_hostmig();
    locnet_hold_poll(s, v, t0 + 22000, 1, w519_peer, NULL);
    locnet_hold_poll(s, v, t0 + 22500, 1, w519_peer, NULL); /* kurze Pause ohne Luecke */
    locnet_hold_get_stats(&st);
    CHECK(st.gp[LNH_GP_TRANS] == 1 && st.gp[LNH_GP_OUT] == 1 && st.gp[LNH_GP_HOST] == 1 && st.gp[LNH_GP_MISSION] == 2 &&
              st.gh[0] == 4 && st.gh[1] == 1,
          "W707: Missionsende in der Luecke -> Uebergang; Lobby -> ausserhalb; Host-Wechsel in der Luecke -> Host-Wechsel");
    CHECK(locnet_line_grade(0, 0, -1) == LNQ_GOOD && locnet_line_grade(9, 24, 15000) == LNQ_GOOD &&
              locnet_line_grade(10, 0, -1) == LNQ_UNSTABLE && locnet_line_grade(0, 25, -1) == LNQ_UNSTABLE &&
              locnet_line_grade(50, 0, -1) == LNQ_POOR && locnet_line_grade(0, 60, -1) == LNQ_POOR &&
              locnet_line_grade(0, 0, 14999) == LNQ_POOR && locnet_line_grade(0, 0, 0) == LNQ_POOR,
          "W707: Leitung gut/unruhig/schlecht (1 %/25 ms, 5 %/60 ms, Aussetzer in den letzten 15 s)");
    locnet_hold_reset();
    locnet_hold_config(2500, 0, 10000); /* aus: andere Faelle unberuehrt */
    printf("W519 Stillstand halten: %d/%d OK\n", s_ok - ok0, s_n - n0);
}

/* W784 LS-HITCH-DESYNC: Stille-Regel des Spiels (FUN_00053B20: Zaehler +1 je Abfrage ohne lesbaren Strom, 0 bei lesbar;
 * FUN_00050EF0: > 200 = Mitspieler entfernt) mit dem Halten, eine Abfrage je 50 ms, Luecke im Spielstrom ab 1 s.
 * ps = Transport-Zustand in der Luecke. Rueckgabe: Dauer der Luecke bis zum Entfernen in ms (-1 = nie entfernt). */
static int w784_drop_ms(int cap_ms, int gap_ms, int ps, int total_ms)
{
    const SOCKET s = (SOCKET)0x2234;
    const uint32_t v = 0x0401407Fu;
    const unsigned long long t0 = 7000000ull;
    int k, c = 0, n = total_ms / 50;
    locnet_hold_reset();
    locnet_hold_config(2500, cap_ms, 10000);
    s_w519_ps = ps;
    for (k = 0; k < n; k++) {
        int ms = k * 50, real = !(ms >= 1000 && ms < 1000 + gap_ms);
        int rd = locnet_hold_poll(s, v, t0 + (unsigned long long)ms, real, w519_peer, NULL) || real;
        if (rd)
            c = 0;
        else if (++c > 200)
            return ms - 1000;
    }
    return -1;
}

static void w784_hitch_unit_tests(void)
{
    static const int k_gap[5] = {1100, 3000, 9950, 14400, 30000}; /* 9950/14400 ms: Luecken im Befund F1_desync_0908c */
    int n0 = s_n, ok0 = s_ok, i, d, all = 1;
    const int cap = locnet_hold_cap_for(1, 60);
    CHECK(cap == 60000 && locnet_hold_cap_for(0, 60) == 0 && locnet_hold_cap_for(1, 0) == 0 &&
              locnet_hold_cap_for(1, 500) == 120000,
          "W784: Halten mit eigenem Transport (auch LAN/feste Mitspieler ohne Treffpunkt), ohne Transport bzw. 0 = Original");
    for (i = 0; i < 5; i++) all &= w784_drop_ms(cap, k_gap[i], LNH_PEER_SILENT, k_gap[i] + 5000) < 0;
    CHECK(all, "W784: Aussetzer 1,1/3/9,95/14,4/30 s (Transport hoert nichts) -> kein Abgang");
    CHECK(w784_drop_ms(cap, 12000, LNH_PEER_ALIVE, 17000) < 0, "W784: Haenger des Mitspieler-Spiels 12 s (Transport hoert ihn) -> kein Abgang");
    d = w784_drop_ms(cap, 15000, LNH_PEER_GONE, 20000);
    CHECK(d >= 10000 && d <= 10100, "W784: echter Abgang (gemeldet) -> Original-Grenze ~10 s");
    d = w784_drop_ms(cap, 15000, LNH_PEER_NONE, 20000);
    CHECK(d >= 10000 && d <= 10100, "W784: Verbindung im Transport beendet (BYE/LAN-Eintrag weg) -> Original-Grenze ~10 s");
    d = w784_drop_ms(cap, 120000, LNH_PEER_SILENT, 125000);
    CHECK(d >= 59000 && d <= 61000, "W784: still ohne Abgangsmeldung (hart beendet) -> Abgang an der Obergrenze ~60 s");
    d = w784_drop_ms(locnet_hold_cap_for(0, 60), 12000, LNH_PEER_SILENT, 17000);
    CHECK(d >= 10000 && d <= 10100 && w784_drop_ms(0, 3000, LNH_PEER_SILENT, 8000) < 0,
          "W784: ohne Transport (System Link TCP) Original: 3 s bleibt, 12 s entfernt nach ~10 s");
    locnet_hold_reset();
    locnet_hold_config(2500, 0, 10000); /* aus: andere Faelle unberuehrt */
    printf("W784 Haenger ohne Abgang: %d/%d OK\n", s_ok - ok0, s_n - n0);
}

static void w454_lan_unit_tests(void)
{
    char room[32], pil[32], hx[80];
    uint8_t psk[32], pn[16], th[32], key[32], b[LLAN_BEACON_LEN + 4], d[32];
    uint8_t nlo[16], nhi[16];
    llan_beacon o, q;
    int i, ok;
    CHECK(llan_room_norm("", room, sizeof room) && strcmp(room, "LAN") == 0, "W454: Raumname leer = LAN");
    CHECK(llan_room_norm("  Party  ", room, sizeof room) && strcmp(room, "Party") == 0, "W454: Raumname ohne Randleerzeichen");
    CHECK(!llan_room_norm("12345678901234567", room, sizeof room) && !llan_room_norm("R\xc3\xa4um", room, sizeof room) &&
              !llan_room_norm("a\tb", room, sizeof room),
          "W454: Raumname zu lang / nicht ASCII / Steuerzeichen abgelehnt");
    llan_pilot_norm("J\xc3\xbcrgen", pil, sizeof pil);
    CHECK(strcmp(pil, "J?rgen") == 0, "W454: Pilotname UTF-8 -> ein '?' je Zeichen");
    llan_pilot_norm("", pil, sizeof pil);
    CHECK(strcmp(pil, "Pilot") == 0, "W454: Pilotname leer = Pilot");
    llan_pilot_norm("ABCDEFGHIJKLMNOPQRS", pil, sizeof pil);
    CHECK(strlen(pil) == 16, "W454: Pilotname auf 16 Zeichen gekuerzt");
    CHECK(llan_room_id("LAN") == 0x1efa18b4u && llan_room_id("Party") == 0x62a20445u, "W454: Raumkennung (Vektor)");
    llan_psk("LAN", "geheim", 0, psk);
    w454_hex(psk, 32, hx);
    CHECK(strcmp(hx, "898c8a6e172f1e9be38139ec23a9bae2f7b7828e1478bf646d2536f50b71d656") == 0,
          "W454: Raumschluessel PBKDF2-HMAC-SHA256 20000 (Vektor, Passwort)");
    llan_psk("LAN", "", 0, psk);
    w454_hex(psk, 32, hx);
    CHECK(strcmp(hx, "8d6221e9cdd995a97569321fbad3906b5191320053d21a15117b35a449e6e553") == 0,
          "W454: Raumschluessel ohne Passwort (Vektor, oeffentlich bekannt)");
    llan_psk("Party", "pw", 3, psk);
    w454_hex(psk, 32, hx);
    CHECK(strcmp(hx, "3640831340daae6135df699567c110de0eee30a6fc3e432dc0d40f8535a4549d") == 0,
          "W454: Raumschluessel Raum als Salz (Vektor, 3 Runden)");
    for (i = 0; i < 16; i++) {
        nlo[i] = (uint8_t)i;
        nhi[i] = (uint8_t)(16 + i);
    }
    llan_pair_nonce(nlo, nhi, pn);
    w454_hex(pn, 16, hx);
    CHECK(strcmp(hx, "8e36c42208e422f1f2863381533ebbe1") == 0, "W454: pair_nonce aus beiden Zufallswerten (Vektor)");
    memset(th, 0x11, 32);
    memset(key, 0x22, 32);
    llan_th_mix(th, key);
    w454_hex(th, 32, hx);
    CHECK(strcmp(hx, "978bde21bf424836c6df1fdab109215951cdfbbb4ddc0552094a75796b8fa76c") == 0,
          "W454: Transkript an den Raumschluessel gebunden (Vektor)");
    /* Paket: Bau gegen Vektor, Rundweg */
    w454_beacon_fixed(&o);
    CHECK(llan_beacon_build(b, sizeof b, &o) == LLAN_BEACON_LEN, "W454: SBL1 gebaut (116 Byte)");
    sb_sha256(b, LLAN_BEACON_LEN, d);
    w454_hex(d, 32, hx);
    CHECK(strcmp(hx, "4b162cbd5de409301b3e62f7dfe426fcac20a2d27f6faae025fc524fb6222dc8") == 0, "W454: SBL1 Byte fuer Byte (Vektor)");
    memset(&q, 0, sizeof q);
    CHECK(llan_beacon_parse(b, LLAN_BEACON_LEN, &q) == 1 && q.cid == o.cid && q.tport == o.tport &&
              strcmp(q.room, "LAN") == 0 && strcmp(q.pilot, "Alice") == 0 && strcmp(q.ver, "0.4.1") == 0 && q.mode == 1 &&
              memcmp(q.pub, o.pub, 32) == 0 && memcmp(q.nonce, o.nonce, 16) == 0,
          "W454: SBL1 Rundweg (alle Felder)");
    /* Bau verweigert ungueltige Felder */
    q = o; q.cid = 0; ok = llan_beacon_build(b, sizeof b, &q) == 0;
    q = o; q.tport = 0; ok &= llan_beacon_build(b, sizeof b, &q) == 0;
    q = o; q.room_id ^= 1; ok &= llan_beacon_build(b, sizeof b, &q) == 0;
    q = o; strcpy_s(q.ver, sizeof q.ver, "0.4/1"); ok &= llan_beacon_build(b, sizeof b, &q) == 0;
    q = o; q.mode = 3; ok &= llan_beacon_build(b, sizeof b, &q) == 0;
    CHECK(ok, "W454: SBL1-Bau verweigert ungueltige Felder");
    /* Pruefung: jede Verletzung verworfen */
    {
        static const struct { int off; uint8_t val; const char *why; } kMut[] = {
            { 0, 'X', "Magic" }, { 4, 2, "Protokoll" }, { 5, 1, "Reserve 5" }, { 115, 1, "Reserve 115" },
            { 64, 0, "Raum leer" }, { 64, 17, "Raum zu lang" }, { 65, 0x7F, "Raum Steuerzeichen" }, { 70, 'x', "Raum-Fuellung" },
            { 81, 0, "Pilot leer" }, { 81, 17, "Pilot zu lang" }, { 82, 0x19, "Pilot Steuerzeichen" }, { 90, 'x', "Pilot-Fuellung" },
            { 98, 0, "Version leer" }, { 99, '/', "Version Zeichen" }, { 110, 'x', "Version-Fuellung" }, { 113, '1', "Version 16 Zeichen" },
            { 114, 0, "Modus 0" }, { 114, 3, "Modus 3" }, { 12, 0, "Raumkennung passt nicht" },
        };
        uint8_t m[LLAN_BEACON_LEN + 4];
        int k, all = 1;
        llan_beacon_build(b, sizeof b, &o);
        for (k = 0; k < (int)(sizeof kMut / sizeof kMut[0]); k++) {
            memcpy(m, b, LLAN_BEACON_LEN);
            m[kMut[k].off] = kMut[k].val;
            if (llan_beacon_parse(m, LLAN_BEACON_LEN, &q)) {
                all = 0;
                printf("  W454: Mutation %s angenommen\n", kMut[k].why);
            }
        }
        memcpy(m, b, LLAN_BEACON_LEN);
        m[6] = m[7] = 0; /* tport 0 */
        all &= !llan_beacon_parse(m, LLAN_BEACON_LEN, &q);
        memcpy(m, b, LLAN_BEACON_LEN);
        memset(m + 8, 0, 4); /* cid 0 */
        all &= !llan_beacon_parse(m, LLAN_BEACON_LEN, &q);
        memcpy(m, b, LLAN_BEACON_LEN);
        memset(m + 32, 0, 32); /* Schluessel 0 */
        all &= !llan_beacon_parse(m, LLAN_BEACON_LEN, &q);
        all &= !llan_beacon_parse(b, LLAN_BEACON_LEN - 1, &q) && !llan_beacon_parse(b, LLAN_BEACON_LEN + 1, &q) &&
               !llan_beacon_parse(b, 0, &q) && !llan_beacon_parse(NULL, LLAN_BEACON_LEN, &q);
        CHECK(all, "W454: SBL1-Pruefung verwirft jede Feldverletzung (Laenge, Magic, Reserve, Namen, Fuellung, Version, Modus, Kennung)");
    }
    /* Fuzz: zufaellige Mutationen und Zufallspuffer - nie Absturz, angenommen nur kanonische Pakete */
    {
        uint32_t rng = 0x454u;
        uint8_t m[160], r2[LLAN_BEACON_LEN + 4];
        int k, acc = 0, noncanon = 0;
        llan_beacon_build(b, sizeof b, &o);
        for (k = 0; k < 200000; k++) {
            int n = LLAN_BEACON_LEN, j, flips;
            rng = rng * 1103515245u + 12345u;
            if ((k & 7) == 0) { /* Zufallspuffer beliebiger Laenge */
                n = (int)((rng >> 8) % 160u);
                for (j = 0; j < n; j++) {
                    rng = rng * 1103515245u + 12345u;
                    m[j] = (uint8_t)(rng >> 16);
                }
                if (n >= 5 && (k & 15) == 0) {
                    memcpy(m, "SBL1", 4);
                    m[4] = 1;
                }
            } else {
                memcpy(m, b, LLAN_BEACON_LEN);
                flips = 1 + (int)((rng >> 12) % 4u);
                for (j = 0; j < flips; j++) {
                    rng = rng * 1103515245u + 12345u;
                    m[(rng >> 8) % LLAN_BEACON_LEN] ^= (uint8_t)(1u << ((rng >> 4) & 7u));
                }
            }
            if (llan_beacon_parse(m, n, &q)) {
                acc++;
                if (llan_beacon_build(r2, sizeof r2, &q) != LLAN_BEACON_LEN || memcmp(r2, m, LLAN_BEACON_LEN) != 0) noncanon++;
            }
        }
        {
            char msg[160];
            _snprintf_s(msg, sizeof msg, _TRUNCATE,
                        "W454: Fuzz 200000 SBL1-Mutationen ohne Absturz, %d angenommen, alle kanonisch (%d abweichend)", acc,
                        noncanon);
            CHECK(noncanon == 0, msg);
        }
    }
    /* Schluessel: beide Seiten gleich mit gleichem Passwort, ungleich mit anderem (wie loc_tun_lan.c/tl_link_pair) */
    {
        static const uint8_t ka[32] = { 0x77, 0x07, 0x6d, 0x0a, 0x73, 0x18, 0xa5, 0x7d, 0x3c, 0x16, 0xc1, 0x72, 0x51, 0xb2,
                                        0x66, 0x45, 0xdf, 0x4c, 0x2f, 0x87, 0xeb, 0xc0, 0x99, 0x2a, 0xb1, 0x77, 0xfb, 0xa5,
                                        0x1d, 0xb9, 0x2c, 0x2a };
        static const uint8_t kb[32] = { 0x5d, 0xab, 0x08, 0x7e, 0x62, 0x4a, 0x8a, 0x4b, 0x79, 0xe1, 0x7f, 0x8b, 0x83, 0x80,
                                        0x0e, 0xe6, 0x6f, 0x3b, 0xb1, 0x29, 0x26, 0x18, 0xb6, 0xfd, 0x1c, 0x2f, 0x8b, 0x27,
                                        0xff, 0x88, 0xe0, 0xeb };
        sbe2e_kp A, B;
        sbe2e_side sa_, sb2;
        sbe2e_link LA, LB, LC;
        uint8_t tha[32], thb[32], thc[32], pskA[32], pskC[32], pkt[128], pt[64];
        int n1, r1, r2;
        memset(&sa_, 0, sizeof sa_);
        memset(&sb2, 0, sizeof sb2);
        memset(&LA, 0, sizeof LA);
        memset(&LB, 0, sizeof LB);
        memset(&LC, 0, sizeof LC);
        sbe2e_kp_import(&A, ka, sa_.pub);
        sbe2e_kp_import(&B, kb, sb2.pub);
        sa_.cid = 100;
        sb2.cid = 200;
        strcpy_s(sa_.pilot, sizeof sa_.pilot, "Alice");
        strcpy_s(sb2.pilot, sizeof sb2.pilot, "Bob");
        llan_psk("LAN", "geheim", 3, pskA);
        llan_psk("LAN", "falsch", 3, pskC);
        sbe2e_transcript(tha, llan_room_id("LAN"), pn, &sa_, &sb2);
        memcpy(thb, tha, 32);
        memcpy(thc, tha, 32);
        llan_th_mix(tha, pskA);
        llan_th_mix(thb, pskA);
        llan_th_mix(thc, pskC);
        r1 = sbe2e_derive(&A, sb2.pub, tha, 100, 200, &LA);
        r2 = sbe2e_derive(&B, sa_.pub, thb, 200, 100, &LB);
        sbe2e_derive(&B, sa_.pub, thc, 200, 100, &LC);
        CHECK(r1 == 0 && r2 == 0 && LA.sid == LB.sid && LA.sid != LC.sid, "W454: gleiche Schluessel nur mit gleichem Raumpasswort");
        memset(pt, 0, sizeof pt);
        pt[0] = 4; /* PING */
        n1 = sbe2e_seal(&LA, pt, 5, pkt, sizeof pkt);
        CHECK(n1 > 0 && sbe2e_open(&LB, pkt, n1, pt, sizeof pt) == 5, "W454: SBT2 mit LAN-Schluessel: Gegenseite oeffnet");
        n1 = sbe2e_seal(&LA, pt, 5, pkt, sizeof pkt);
        CHECK(n1 > 0 && sbe2e_open(&LC, pkt, n1, pt, sizeof pt) < 0, "W454: anderes Raumpasswort: Paket wird verworfen");
        sbe2e_link_free(&LA);
        sbe2e_link_free(&LB);
        sbe2e_link_free(&LC);
        sbe2e_kp_free(&A);
        sbe2e_kp_free(&B);
    }
}

/* Transport im LAN-Modus ueber Loopback (TEST-Ziele statt Broadcast): Instanz i mit Entdeckungs-Port base+10+i. */
typedef struct w454_inst {
    locnet N;
} w454_inst;

static int w454_start(w454_inst *I, int idx, int base, int n, const char *room, const char *pass, const char *ver,
                      const char *pilot)
{
    loctun_cfg c;
    int k;
    size_t l;
    memset(I, 0, sizeof *I);
    if (!locnet_init(&I->N, "random", base + idx * 10, "none", 10, lg)) return 0;
    loctun_cfg_default(&c);
    c.proxy_base = (uint16_t)(base + 3000 + idx * 100);
    c.port = (uint16_t)(base + 900 + idx);
    c.lan = 1;
    c.lan_port = (uint16_t)(base + 10 + idx);
    strcpy_s(c.lan_room, sizeof c.lan_room, room);
    strcpy_s(c.lan_pass, sizeof c.lan_pass, pass);
    strcpy_s(c.pilot, sizeof c.pilot, pilot);
    if (ver) strcpy_s(c.ver_test, sizeof c.ver_test, ver);
    c.lan_targets[0] = 0;
    for (k = 0; k < n; k++) {
        if (k == idx) continue;
        l = strlen(c.lan_targets);
        _snprintf_s(c.lan_targets + l, sizeof c.lan_targets - l, _TRUNCATE, "%s127.0.0.1:%d", l ? "," : "", base + 10 + k);
    }
    I->N.tun = loctun_start(&c, &I->N, NULL, lg);
    return I->N.tun != NULL;
}

static int w454_wait_links(w454_inst *I, int n, int want, int ms)
{
    int t, k, all;
    for (t = 0; t < ms; t += 20) {
        all = 1;
        for (k = 0; k < n; k++) all &= loctun_links_up(I[k].N.tun) == want && I[k].N.npeers == want;
        if (all) return 1;
        Sleep(20);
    }
    return 0;
}

/* W878: Basis einer LAN-Gruppe aus n Instanzen (Ports wie w454_start) ueber st_base - einmal je Gruppe */
static int w454_base(int want, int n)
{
    int offs[3 * 9], m = 0, i;
    for (i = 0; i < n && i < 3; i++) {
        offs[m++] = i * 10;            /* Spielports der Instanz (Basis + i * 10 + 0/201/202) */
        offs[m++] = i * 10 + 201;
        offs[m++] = i * 10 + 202;
        offs[m++] = 10 + i;            /* LAN-Entdeckung */
        offs[m++] = 900 + i;           /* Transport */
        offs[m++] = 3000 + i * 100;    /* Stellvertreter */
        offs[m++] = 3000 + i * 100 + 201;
        offs[m++] = 3000 + i * 100 + 202;
        offs[m++] = 3000 + i * 100 + 262;
    }
    return st_base(want, 50, offs, m);
}

/* W878 TEST-PORTS: st_base weicht gesperrten/belegten Ports aus (UDP wie TCP) und bleibt unter dem dynamischen
 * Bereich. Die Sperre bildet ein exklusiver Bind nach (10048; eine Windows-Reservierung liefert 10013, gleicher Weg). */
static void w878_port_tests(void)
{
    static const int offs[] = {0, 201, 900};
    int want, b, k, ok;
    SOCKET h;
    struct sockaddr_in a;
    BOOL on = TRUE;
    for (want = 27400; want < 28400; want += 10) { /* freie Ausgangsbasis (alle drei Ports frei) */
        for (k = 0, ok = 1; k < 3 && ok; k++) ok = st_port_free(want + offs[k]) == 1;
        if (ok) break;
    }
    CHECK(want < 28400 && st_base(want, 50, offs, 3) == want, "W878: freie Basis bleibt unveraendert");
    for (k = 0; k < 2; k++) {
        h = socket(AF_INET, k ? SOCK_STREAM : SOCK_DGRAM, k ? IPPROTO_TCP : IPPROTO_UDP);
        setsockopt(h, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&on, sizeof on);
        a = sa(htonl(INADDR_LOOPBACK), (uint16_t)(want + (k ? 900 : 201)));
        ok = bind(h, (struct sockaddr *)&a, sizeof a) == 0 && (!k || listen(h, 1) == 0);
        CHECKF(ok && st_port_free(want + (k ? 900 : 201)) == 0, "W878: %s-Port belegt -> Probe meldet ausweichen",
               k ? "TCP" : "UDP");
        b = st_base(want, 50, offs, 3);
        CHECKF(b != want && b > want && (b - want) % 50 == 0 && st_port_free(b) == 1 && st_port_free(b + 201) == 1 &&
                   st_port_free(b + 900) == 1,
               "W878: %s gesperrt -> naechster freier Kandidat (%d -> %d)", k ? "TCP" : "UDP", want, b);
        closesocket(h);
    }
    b = st_base(57000, 500, k_st_pair_offs, ST_PAIR_NOFFS); /* alte W788-Basis: Stellvertreter 60000 ff. */
    CHECKF(b + k_st_pair_offs[ST_PAIR_NOFFS - 1] < ST_DYN_LO, "W878: Basis 57000 rutscht unter 49152 (%d)", b);
    b = w454_base(45900, 2); /* alte W454-Basis: Stellvertreter bis 49262 */
    CHECKF(b + 3362 < ST_DYN_LO, "W878: LAN-Gruppe 45900 rutscht unter 49152 (%d)", b);
}

static void w454_stop(w454_inst *I, int n)
{
    int k;
    for (k = 0; k < n; k++) locnet_shutdown(&I[k].N);
}

static volatile LONG s_w454_chat;
static char s_w454_from[24];
static void w454_chat_cb(uint32_t vip, const char *pilot, const uint8_t *d, int len)
{
    (void)vip; (void)d; (void)len;
    strncpy_s(s_w454_from, sizeof s_w454_from, pilot ? pilot : "", _TRUNCATE);
    InterlockedIncrement(&s_w454_chat);
}

static void w454_lan_tun_tests(void)
{
    w454_inst I[3];
    int ok, peers = 0, up = 0, k, b;
    char need[16], pv[16], nm[24];
    /* drei Clients im selben Raum mit Passwort: jeder findet jeden (Masche), Pilotnamen aus der Entdeckung */
    b = w454_base(45400, 3); /* W878 */
    ok = w454_start(&I[0], 0, b, 3, "Party", "geheim", NULL, "Alice") &&
         w454_start(&I[1], 1, b, 3, "Party", "geheim", NULL, "Bob") &&
         w454_start(&I[2], 2, b, 3, "Party", "geheim", NULL, "Carol");
    CHECK(ok, "W454: drei Transporte im LAN-Modus gestartet (ohne Treffpunkt)");
    ok = ok && w454_wait_links(I, 3, 2, 8000);
    CHECK(ok, "W454: LAN-Entdeckung + Durchstich: drei Clients verbinden sich untereinander (je 2 Verbindungen, SBT2)");
    if (ok) {
        CHECK(loctun_lan_state(I[0].N.tun, &peers, &up) == 1 && peers == 2 && up == 2 && loctun_lobby_state(I[0].N.tun) == 3 &&
                  loctun_sec_state(I[0].N.tun) == 0,
              "W454: LAN-Zustand (2 Mitspieler, 2 verbunden, Raum = Lobby fuer den Chat, sec ok)");
        nm[0] = 0;
        CHECK(loctun_my_pilot(I[1].N.tun, nm, sizeof nm) && strcmp(nm, "Bob") == 0, "W454: eigener Pilotname im LAN");
        nm[0] = 0;
        CHECK(loctun_peer_pilot(I[0].N.tun, I[2].N.self_ip, nm, sizeof nm) && strcmp(nm, "Carol") == 0,
              "W454: Pilotname des Mitspielers aus der Entdeckung (an die Schluessel gebunden)");
        { /* Spiel-Suche (UDP 1201 Broadcast) ueber den Transport an alle */
            SOCKET a = locnet_socket(&I[0].N, AF_INET, SOCK_DGRAM, IPPROTO_UDP), b = locnet_socket(&I[1].N, AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            struct sockaddr_in la = sa(INADDR_ANY, 1201), to = sa(INADDR_BROADCAST, 1201), fr;
            BOOL on = TRUE;
            char q[0x14], r[64];
            int fl = sizeof fr, got = -1, t;
            u_long nb = 1;
            memset(q, 0, sizeof q);
            q[0] = 1;
            locnet_bind(&I[0].N, a, (struct sockaddr *)&la, sizeof la);
            locnet_bind(&I[1].N, b, (struct sockaddr *)&la, sizeof la);
            setsockopt(a, SOL_SOCKET, SO_BROADCAST, (const char *)&on, sizeof on);
            ioctlsocket(b, (long)0x8004667E, &nb);
            locnet_sendto(&I[0].N, a, q, sizeof q, 0, (struct sockaddr *)&to, sizeof to);
            for (t = 0; t < 100 && got < 0; t++) {
                fl = sizeof fr;
                got = locnet_recvfrom(&I[1].N, b, r, sizeof r, 0, (struct sockaddr *)&fr, &fl);
                if (got < 0) Sleep(20);
            }
            CHECK(got == 0x14 && r[0] == 1 && fr.sin_addr.s_addr == I[0].N.self_ip,
                  "W454: System-Link-Suche (Broadcast 1201) erreicht den LAN-Mitspieler mit virtueller Absenderadresse");
            locnet_closesocket(&I[0].N, a);
            locnet_closesocket(&I[1].N, b);
        }
        { /* Lobby-Chat P2P im LAN */
            uint8_t pkt[LCH_PKT_MAX];
            int len = lch_build(pkt, sizeof pkt, 0x454u, 1u, (const uint8_t *)"Hallo LAN", 9);
            s_w454_chat = 0;
            loctun_set_chat(I[2].N.tun, (uint16_t)LCH_PORT_GP, w454_chat_cb);
            loctun_dgram(I[0].N.tun, INADDR_BROADCAST, (uint16_t)LCH_PORT_GP, (uint16_t)LCH_PORT_GP, (const char *)pkt, len);
            for (k = 0; k < 100 && !s_w454_chat; k++) Sleep(20);
            Sleep(200);
            CHECK(s_w454_chat == 1 && strcmp(s_w454_from, "Alice") == 0,
                  "W454: Lobby-Chat im LAN genau einmal beim Mitspieler, Absendername aus der Sitzung");
            loctun_set_chat(I[2].N.tun, (uint16_t)LCH_PORT_GP, NULL);
        }
    }
    w454_stop(I, 3);
    /* falsches Passwort: Entdeckung ja, Verbindung nie (andere Schluessel) */
    b = w454_base(45600, 2); /* W878 */
    ok = w454_start(&I[0], 0, b, 2, "Party", "geheim", NULL, "Alice") &&
         w454_start(&I[1], 1, b, 2, "Party", "falsch", NULL, "Mallory");
    CHECK(ok, "W454: zwei Transporte mit verschiedenen Passwoertern gestartet");
    if (ok) {
        Sleep(3000);
        loctun_lan_state(I[0].N.tun, &peers, &up);
        CHECK(loctun_links_up(I[0].N.tun) == 0 && loctun_links_up(I[1].N.tun) == 0 && peers == 1 && up == 0 &&
                  loctun_get_stats(I[0].N.tun)->e2e_bad + loctun_get_stats(I[1].N.tun)->e2e_bad > 0,
              "W454: anderes Raumpasswort: gefunden, aber keine Verbindung (Pakete scheitern an der Authentisierung)");
        Sleep(13500); /* LAN_PAIR_MS 15 s: Verbindungsplatz frei, Kennung uebergangen */
        loctun_lan_state(I[0].N.tun, &peers, &up);
        CHECK(peers == 0 && up == 0 && loctun_links_up(I[0].N.tun) == 0,
              "W454: Paar ohne Verbindung nach 15 s freigegeben (kein dauerhaft belegter Platz durch falsches Passwort)");
    }
    w454_stop(I, 2);
    /* andere Version: vor dem Schluesseltausch abgelehnt, Meldung 3 mit der neueren Version */
    b = w454_base(45700, 2); /* W878 */
    ok = w454_start(&I[0], 0, b, 2, "LAN", "", "0.4.1", "Alice") && w454_start(&I[1], 1, b, 2, "LAN", "", "0.4.2", "Bob");
    CHECK(ok, "W454: zwei Transporte mit verschiedenen Versionen gestartet");
    if (ok) {
        Sleep(2500);
        CHECK(loctun_links_up(I[0].N.tun) == 0 && loctun_version_state(I[0].N.tun, need, sizeof need, pv, sizeof pv) == 3 &&
                  strcmp(need, "0.4.2") == 0 && strcmp(pv, "0.4.2") == 0,
              "W454: andere Client-Version im LAN: keine Verbindung, Meldung (3) mit der neueren Version");
    }
    w454_stop(I, 2);
    /* anderer Raum: still uebergangen (keine Verbindung, keine Versionsmeldung) */
    b = w454_base(24800, 2); /* W878: 45800 + 3362 reichte in den dynamischen Bereich */
    ok = w454_start(&I[0], 0, b, 2, "Rot", "", NULL, "Alice") && w454_start(&I[1], 1, b, 2, "Blau", "", NULL, "Bob");
    if (ok) {
        Sleep(2500);
        loctun_lan_state(I[0].N.tun, &peers, &up);
        CHECK(loctun_links_up(I[0].N.tun) == 0 && peers == 0 && loctun_version_state(I[0].N.tun, NULL, 0, NULL, 0) == 0,
              "W454: anderer Raum: still uebergangen (keine Verbindung)");
    } else {
        CHECK(0, "W454: Transporte fuer den Raumtest gestartet");
    }
    w454_stop(I, 2);
    /* ohne Passwort (Standard-Raum LAN) verbinden sich zwei Clients */
    b = w454_base(24900, 2); /* W878: dito */
    ok = w454_start(&I[0], 0, b, 2, "", "", NULL, "Alice") && w454_start(&I[1], 1, b, 2, "LAN", "", NULL, "Bob");
    CHECK(ok && w454_wait_links(I, 2, 1, 6000), "W454: Standard-Raum ohne Passwort: zwei Clients verbunden");
    w454_stop(I, 2);
    /* LAN nie zusammen mit dem festen Testweg bzw. Treffpunkt */
    {
        locnet X;
        loctun_cfg c;
        if (locnet_init(&X, "random", 46000, "none", 10, lg)) {
            loctun_cfg_default(&c);
            c.lan = 1;
            strcpy_s(c.peers, sizeof c.peers, "127.0.0.1:46901");
            X.tun = loctun_start(&c, &X, NULL, lg);
            CHECK(X.tun && loctun_lan_state(X.tun, NULL, NULL) == 0, "W454: loc_lan neben dem festen Testweg abgelehnt (LAN aus)");
            locnet_shutdown(&X);
        }
    }
    /* W831: Testlauf (SB_NO_USERCFG) im LAN ohne loc_lan_targets bindet nur Loopback, kein Broadcast. Die Gegenprobe
     * (Spieler-LAN ohne Ziele = alle Schnittstellen) nur als Regel: ein echter 0.0.0.0-Socket loeste hier die
     * Firewall-Abfrage aus. */
    CHECK(llan_loopback_only(0, 1, 0, 0) == 0 && llan_loopback_only(0, 1, 1, 0) == 1 && llan_loopback_only(2, 1, 0, 0) == 1 &&
              llan_loopback_only(2, 1, 1, 0) == 1 && llan_loopback_only(1, 0, 0, 0) == 0 && llan_loopback_only(1, 0, 1, 0) == 0,
          "W831: Regel Loopback im LAN (Spieler ohne Ziele alle Schnittstellen, Testlauf ohne Ziele Loopback, feste Ziele entscheiden allein)");
    /* W834: Solo-Session (loc_solo_start offline) ohne Ziele = Loopback wie der Testlauf; feste Ziele entscheiden weiter
     * allein; Solo nur offline (Treffpunkt bzw. Xbox-Live-HLE -> keine Solo-Session, normale Bindung) */
    CHECK(llan_loopback_only(0, 1, 0, 1) == 1 && llan_loopback_only(0, 1, 1, 1) == 1 && llan_loopback_only(1, 0, 0, 1) == 0 &&
              llan_loopback_only(2, 1, 0, 1) == 1,
          "W834: Regel Loopback im LAN - Solo ohne Ziele nur Loopback, feste Ziele entscheiden allein");
    CHECK(lsolo_session(1, 0, 0) && !lsolo_session(0, 0, 0) && !lsolo_session(1, 1, 0) && !lsolo_session(1, 0, 1),
          "W834: Solo-Session nur mit Schalter, ohne Treffpunkt und ohne Xbox-Live-HLE");
    {
        locnet X;
        loctun_cfg c;
        LONG ll0 = s_lg_lanloop, lb0 = s_lg_lanbc, tl0 = s_lg_tunloop, ta0 = s_lg_tunany;
        if (locnet_init(&X, "random", 46160, "none", 10, lg)) {
            loctun_cfg_default(&c);
            c.proxy_base = 23360; /* W878: -26000 (dynamischer Bereich ab 49152) */
            c.port = 46180;
            c.lan = 1;
            c.lan_port = 46170;
            c.lan_test = 1;
            c.lan_targets[0] = 0;
            strcpy_s(c.lan_room, sizeof c.lan_room, "W831");
            X.tun = loctun_start(&c, &X, NULL, lg);
            CHECK(X.tun && loctun_lan_state(X.tun, NULL, NULL) != 0 && s_lg_lanloop == ll0 + 1 && s_lg_lanbc == lb0 &&
                      s_lg_tunloop == tl0 + 1 && s_lg_tunany == ta0,
                  "W831: Testlauf im LAN ohne Ziele: Transport und Entdeckung auf 127.0.0.1, kein Broadcast (LAN aktiv)");
            locnet_shutdown(&X);
        } else {
            CHECK(0, "W831: Instanz fuer den Loopback-Test gestartet");
        }
    }
    { /* W834: Solo (Launcher "Solo test", kein Testlauf) ohne Ziele - Transport und Entdeckung auf 127.0.0.1 */
        locnet X;
        loctun_cfg c;
        LONG ll0 = s_lg_lanloop, lb0 = s_lg_lanbc, ls0 = s_lg_lansolo, tl0 = s_lg_tunloop, ta0 = s_lg_tunany;
        if (locnet_init(&X, "random", 46162, "none", 10, lg)) {
            loctun_cfg_default(&c);
            c.proxy_base = 23380; /* W878: -26000 (dynamischer Bereich ab 49152) */
            c.port = 46182;
            c.lan = 1;
            c.lan_port = 46172;
            c.lan_test = 0;
            c.lan_solo = 1;
            c.lan_targets[0] = 0;
            strcpy_s(c.lan_room, sizeof c.lan_room, "Solo-W834");
            X.tun = loctun_start(&c, &X, NULL, lg);
            CHECK(X.tun && loctun_lan_state(X.tun, NULL, NULL) != 0 && s_lg_lanloop == ll0 + 1 && s_lg_lansolo == ls0 + 1 &&
                      s_lg_lanbc == lb0 && s_lg_tunloop == tl0 + 1 && s_lg_tunany == ta0,
                  "W834: Solo im LAN ohne Ziele: Transport und Entdeckung auf 127.0.0.1, kein Broadcast (LAN aktiv)");
            locnet_shutdown(&X);
        } else {
            CHECK(0, "W834: Instanz fuer den Solo-Loopback-Test gestartet");
        }
    }
}

/* ---- W491 CAMP-CLIENT: connect zur virtuellen Kampagnenadresse -> Bruecke (hier ein Loopback-Listener) ---- */
static int s_camp_mode;    /* 1 = umlenken, -1 = Kampagne nicht verfuegbar */
static uint16_t s_camp_port; /* Port des Test-Listeners */
static volatile LONG s_camp_calls;
static int camp_fake(SOCKET s, struct sockaddr_in *dst)
{
    (void)s;
    InterlockedIncrement(&s_camp_calls);
    if (s_camp_mode <= 0) return s_camp_mode;
    dst->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    dst->sin_port = htons(s_camp_port);
    return 1;
}
static void t_camp_redirect(locnet *n)
{
    struct sockaddr_in a, vip;
    int l = sizeof a, r, k;
    SOCKET L, s, g;
    LONG open0;
    char b[64];
    static const char frame[] = "\x05\x00\x22\x60\x00\xFF\xFF\xFF\xFF"; /* 0x6022-Antwort: fuer den Gastfilter Unsinn */
    u_long nb = 1;
    L = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(L, (struct sockaddr *)&a, sizeof a);
    listen(L, 4);
    getsockname(L, (struct sockaddr *)&a, &l);
    s_camp_port = ntohs(a.sin_port);
    vip = sa(htonl(LOCCAMP_VIP), (uint16_t)LOCCAMP_GAME_PORT);
    locnet_set_camp_redirect(camp_fake);

    s_camp_mode = -1;
    s = locnet_socket(n, AF_INET, SOCK_STREAM, IPPROTO_TCP);
    r = locnet_connect(n, s, (struct sockaddr *)&vip, sizeof vip);
    CHECK(r == SOCKET_ERROR && WSAGetLastError() == WSAECONNREFUSED && !locnet_is_camp(s),
          "Kampagne nicht verfuegbar: connect zur virtuellen Adresse -> WSAECONNREFUSED");
    locnet_closesocket(n, s);

    s_camp_mode = 1;
    open0 = n->st.open;
    s = locnet_socket(n, AF_INET, SOCK_STREAM, IPPROTO_TCP);
    r = locnet_connect(n, s, (struct sockaddr *)&vip, sizeof vip);
    g = accept(L, NULL, NULL);
    CHECK(r == 0 && g != INVALID_SOCKET, "Umleitung: connect zur virtuellen Kampagnenadresse erreicht die Bruecke");
    CHECK(locnet_is_camp(s) && n->st.open == open0, "Umleitung: Kampagnen-Socket markiert, zaehlt nicht als Spielsitzung");
    send(g, frame, 9, 0);
    k = 0;
    for (r = 0; r < 200 && k < 9; r++) {
        int got = locnet_recv(n, s, b + k, (int)sizeof b - k, 0);
        if (got > 0) k += got;
        else Sleep(5);
    }
    CHECK(k == 9 && memcmp(b, frame, 9) == 0, "Kampagnen-Strom am Gastfilter vorbei, Bytes unveraendert");
    CHECK(locnet_send(n, s, "\x00\x00\x10\x20", 4, 0) == 4 && recv(g, b, sizeof b, 0) == 4 && b[2] == 0x10,
          "Kampagnen-Strom Spiel -> Bruecke unveraendert");
    closesocket(g);
    for (r = 0; r < 200; r++) {
        k = locnet_recv(n, s, b, sizeof b, 0);
        if (k == 0 || (k < 0 && WSAGetLastError() != WSAEWOULDBLOCK)) break;
        Sleep(5);
    }
    CHECK(k == 0, "Stromende des Kampagnenservers geht unveraendert ans Spiel (kein Verbindungsreset)");
    locnet_closesocket(n, s);
    CHECK(!locnet_is_camp(s), "closesocket: Kampagnen-Markierung entfernt");

    s_camp_calls = 0;
    s = locnet_socket(n, AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ioctlsocket(s, FIONBIO, &nb);
    vip.sin_port = htons((uint16_t)(LOCCAMP_GAME_PORT + 1));
    locnet_connect(n, s, (struct sockaddr *)&vip, sizeof vip);
    CHECK(s_camp_calls == 0 && !locnet_is_camp(s), "anderer Port der virtuellen Adresse wird nicht umgelenkt");
    locnet_closesocket(n, s);
    locnet_set_camp_redirect(NULL);
    closesocket(L);
}

/* W496 NET-TELEMETRY Stufe 2: Netzbericht nur mit Zustimmung, nur Codes; Warteschlange, Laufmarke ("crash"), Senden nur
 * an einen Dienst mit "netlog". Ohne Netz (kein Pin -> der Transport verbindet nie), Dateien in %TEMP%. */
static int nr_exists(const char *p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }
static void nr_put(const char *p, const char *text)
{
    FILE *f = NULL;
    if (fopen_s(&f, p, "wb") == 0 && f) {
        fputs(text, f);
        fclose(f);
    }
}
static int nr_private(const char *s) /* 1 = etwas Persoenliches in der Zeile */
{
    return strstr(s, "Seeker") || strstr(s, "127.0.") || strstr(s, "pilot") || strstr(s, "account") || strstr(s, "code\"");
}
static loctun *nr_tun(locnet *N, int consent, const char *dir)
{
    loctun_cfg c;
    if (!locnet_init(N, "127.0.0.59", 48100, "none", 10, lg)) return NULL;
    loctun_cfg_default(&c);
    c.port = 48190;
    c.proxy_base = 22500; /* W878: -26000 (dynamischer Bereich ab 49152) */
    c.allow_public = 1;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44998");
    strcpy_s(c.pilot, sizeof c.pilot, "Seeker");
    strcpy_s(c.netrep_dir, sizeof c.netrep_dir, dir);
    c.net_report = consent;
    c.gpu_vendor = 0x10DE;
    N->tun = loctun_start(&c, N, NULL, lg);
    return N->tun;
}
/* W520 HOSTMIG: eingebaute Neuaufbau-Ablaeufe zerlegen sich vollstaendig, alle Sprungziele liegen im Ablauf (bzw. 99 =
 * gescheitert), jeder endet mit dem Ziel-Lobbyzustand (0x22 Host, 0x2E Mitspieler); kaputte Ablaeufe werden abgelehnt. */
static int hm_prog_ok(const char *prog, int n_want, int last_ls)
{
    hm_step st[64];
    int n = hm_parse(prog, st, 64), i;
    if (n != n_want) return 0;
    for (i = 0; i < n; i++) {
        int to = st[i].kind == HM_K_J ? st[i].arg : st[i].to_j;
        if ((st[i].kind == HM_K_J || st[i].to > 0) && to != 99 && (to < 1 || to > n)) return 0;
        if (st[i].kind != HM_K_J && (st[i].len < 1 || st[i].len > 120)) return 0;
    }
    return st[n - 1].kind == HM_K_LS && st[n - 1].arg == last_ls && st[n - 1].to_j == 99;
}

static void t_hostmig_prog(void)
{
    hm_step st[8];
    CHECK(hm_prog_ok(HM_PROG_HOST, 8, 0x22), "W520: Ablauf neuer Host (8 Schritte, Ziel 0x22, Sprungziele gueltig)");
    CHECK(hm_prog_ok(HM_PROG_JOIN, 13, 0x2E), "W520: Ablauf Mitspieler (13 Schritte, Ziel 0x2E, Sprungziele gueltig)");
    CHECK(hm_prog_ok(HM_PROG_LEAVE, 17, 0x2E), "W520: Ablauf Auto-Host-Abgabe (17 Schritte, Ziel 0x2E, Sprungziele gueltig)");
    CHECK(hm_parse("ls=0x31+60A,8", st, 8) < 0 && hm_parse("zz=1>A", st, 8) < 0, "W520: Schritt ohne '>' bzw. unbekannt abgelehnt");
    CHECK(hm_parse("f>A,8;f>B,999;j=1", st, 8) == 3 && st[0].btn == 0x100 && st[1].btn == 0x200 && st[1].len == 8 &&
              st[2].kind == HM_K_J && st[2].arg == 1, "W520: Tasten A/B, Laenge begrenzt, Sprung");
    CHECK(hm_parse("f>A;f>A;f>A;f>A;f>A;f>A;f>A;f>A;f>A;f>A", st, 8) == 8, "W520: hoechstens Platz fuer cap Schritte");
    { /* W523 HOSTMIG-SCOPE: ohne loc_hostmig_rebuild nie ein Ablauf; Hinweise je Lage; mit dem Schalter wie W520 */
        const char *d = "";
        int ok = 1, ls, r;
        static const int lss[] = {0x02, 0x22, 0x23, 0x2E, 0x31, 0x4E, 0x4F, 0x50};
        for (ls = 0; ls < (int)(sizeof lss / sizeof lss[0]); ls++)
            for (r = 1; r <= 3; r++) {
                int a = hm_decide(0, lss[ls], 0, 0, r, 0, &d), b = hm_decide(0, lss[ls], 1, 0, r, 0, &d),
                    c = hm_decide(0, lss[ls], 0, 1, r, 0, &d);
                if (a == HM_ACT_PEND || a == HM_ACT_LEAVE || b == HM_ACT_PEND || b == HM_ACT_LEAVE || c != HM_ACT_NONE) ok = 0;
            }
        CHECK(ok, "W523: ohne loc_hostmig_rebuild kein Neuaufbau und keine Auto-Host-Abgabe (alle Zustaende, Rollen, Gruende)");
        CHECK(hm_decide(0, 0x4E, 0, 0, 1, 0, &d) == HM_ACT_HINT_AFTER && strcmp(d, "loc.hostmig_inmatch_hand_d") == 0 &&
                  hm_decide(0, 0x50, 1, 0, 2, 0, &d) == HM_ACT_HINT_AFTER && strcmp(d, "loc.hostmig_inmatch_hand_d") == 0,
              "W523: Wechsel im Match/Debriefing -> Mission laeuft weiter, Hinweis nach der Mission");
        CHECK(hm_decide(0, 0x2E, 1, 0, 1, 0, &d) == HM_ACT_HINT_31 && strcmp(d, "loc.hostmig_hand_new_d") == 0 &&
                  hm_decide(0, 0x22, 0, 0, 1, 0, &d) == HM_ACT_HINT_31 && strcmp(d, "loc.hostmig_hand_d") == 0 &&
                  hm_decide(0, 0x31, 0, 0, 2, 0, &d) == HM_ACT_NONE && strcmp(d, "loc.hostmig_hand_d") == 0,
              "W523: Wechsel in der Lobby -> nur Hinweis (neuer Host erstellt, die anderen suchen), erneut zur Meldung 0x31");
        CHECK(hm_decide(1, 0x2E, 1, 0, 1, 0, &d) == HM_ACT_PEND && strcmp(d, "loc.hostmig_rebuild_d") == 0 &&
                  hm_decide(1, 0x4E, 0, 0, 2, 0, &d) == HM_ACT_PEND && strcmp(d, "loc.hostmig_inmatch_d") == 0 &&
                  hm_decide(1, 0x22, 0, 1, 3, 0, &d) == HM_ACT_LEAVE && hm_decide(1, 0x2E, 0, 1, 1, 0, &d) == HM_ACT_NONE &&
                  hm_decide(1, 0x31, 0, 0, 1, 1, &d) == HM_ACT_NONE,
              "W523: mit loc_hostmig_rebuild=1 (TEST/0.7.0) Neuaufbau und Auto-Host wie W520");
    }
}

/* W540 HOSTMIG-MEM: Treiber im Lobby-Verteiler (rein): Menue-Ergebnisse und Aktionen je Zustand und Rolle, Warten im
 * Match, Zeitgrenzen, Wahl des Eintrags, Entscheidung, Regel-Pruefung; dazu ein kleines Zustandsmodell des Spiels. */
static hmm_out hmm_t(int role, int ls, int in_state, int pick, int joined, int slot0, int dropped)
{
    hmm_in in;
    hmm_out o;
    memset(&in, 0, sizeof in);
    in.role = role;
    in.ls = ls;
    in.in_state = in_state;
    in.pick = pick;
    in.joined = joined;
    in.slot0 = slot0;
    in.dropped = dropped;
    in.rules_ok = 1;
    hmm_step(&in, &o);
    return o;
}
/* Zustandsmodell nach dem Dekompilat (FUN_00057710 und Handler): Menue-Ergebnis -> naechster Zustand. host_up = der
 * neue Host bietet an (antwortet auf die Suche). Rueckgabe: Bilder bis fertig, -1 gescheitert/haengt. */
static int hmm_sim(int role, int start_ls, int host_up_at, int *n_drop)
{
    hmm_in in;
    hmm_out o;
    int ls = start_ls, prev = -1, f, in_state = 0, slot0 = 1, dropped = 0, joined = 0, retries = 0, active = 0, srch = 0;
    *n_drop = 0;
    for (f = 0; f < 4000; f++) {
        int nx = ls;
        if (ls != prev) {
            in_state = 0;
            if (ls == 0x26) retries++;
            if (ls == 0x24) joined = 1;
            prev = ls;
        } else {
            in_state++;
        }
        memset(&in, 0, sizeof in);
        in.role = role;
        in.ls = ls;
        in.slot0 = slot0;
        in.dropped = dropped;
        in.in_state = in_state;
        in.active = active;
        in.rules_ok = in_state >= 2 || ls != 0x02;
        in.pick = (ls == 0x05 || ls == 0x06) && srch && f >= host_up_at ? 0 : -1;
        in.joined = joined;
        in.retries = retries;
        hmm_step(&in, &o);
        if (!(o.act & HMM_A_WAIT)) active++;
        if (o.act & HMM_A_DROP) { slot0 = 0; dropped = 1; (*n_drop)++; }
        if (o.act & HMM_A_DONE) return f;
        if (o.act & HMM_A_FAIL) return -1;
        if (o.act & HMM_A_SEARCH_AGAIN) srch = 1;
        if (o.act & HMM_A_RESTART) { nx = 0x01; retries++; }
        switch (ls) {
        case 0x2E: if (!slot0 && !joined) nx = 0x31; break;
        case 0x31: if (o.param == 0x1D) nx = 0x01; break;
        case 0x01: nx = 0x02; slot0 = 0; break;
        case 0x02: if (o.param == 2) nx = 0x03; else if (o.param == 3) { nx = 0x05; srch = 1; } break;
        case 0x03: if (o.param == 7) nx = 0x04; break;
        case 0x04: if (o.param == 4) nx = 0x22; break;
        case 0x05: if (o.act & HMM_A_SEARCH_END) nx = 0x06; else if (in_state > 0x5A && !(o.act & HMM_A_SEARCH_AGAIN) &&
                                                                   in_state >= HMM_SEARCH_MAX) nx = 0x26; break;
        case 0x06: if (o.param == 5) nx = 0x24; break;
        case 0x26: if (o.param == 0x12) nx = 0x01; break;
        case 0x24: if (in_state >= 3) nx = 0x2D; break;
        case 0x2D: if (in_state >= 3) { nx = 0x2E; slot0 = 1; } break;
        case 0x51: if (o.param == 0x3D) nx = 0x01; break; /* W777: FUN_0005CBE0 -> FUN_0005CCD0 */
        }
        ls = nx;
    }
    return -1;
}
static void t_hostmig_mem(void)
{
    hmm_out o;
    const char *d = "";
    int ok, n_drop = 0, f;
    unsigned ina[3] = {0x0A000001u, 0x0A000005u, 0x0A000007u};
    /* neuer Host: alten Host entfernen, Meldung, Create, Mission, Regeln + anlegen, angeboten */
    o = hmm_t(HMM_NEW, 0x2E, 0, -1, 0, 1, 0);
    CHECK(o.act == HMM_A_DROP && o.param == -1, "W540: in der Lobby zuerst den alten Host (Platz 0) entfernen");
    o = hmm_t(HMM_NEW, 0x2E, 1, -1, 0, 1, 1);
    CHECK(o.act == 0 && o.param == -1, "W540: alter Host nur einmal entfernen");
    CHECK(hmm_t(HMM_NEW, 0x31, 0, -1, 0, 0, 1).param == 0x1D && hmm_t(HMM_JOIN, 0x31, 0, -1, 0, 0, 1).param == 0x1D,
          "W540: Meldung 0x31 -> Menue-Ergebnis 0x1D (Netz neu)");
    CHECK(hmm_t(HMM_NEW, 0x01, 0, -1, 0, 0, 1).param == -1, "W540: Zustand 1 laeuft selbst");
    o = hmm_t(HMM_NEW, 0x02, 0, -1, 0, 0, 1);
    CHECK(o.param == 2, "W540: neuer Host -> Create Match (2)");
    {
        hmm_in in;
        memset(&in, 0, sizeof in);
        in.role = HMM_NEW;
        in.ls = 0x02;
        hmm_step(&in, &o);
        CHECK(o.param == -1 && o.act == 0, "W540: neuer Host wartet auf die Regeln");
    }
    CHECK(hmm_t(HMM_NEW, 0x03, 0, -1, 0, 0, 1).param == 7, "W540: Mission bestaetigen (7)");
    o = hmm_t(HMM_NEW, 0x04, 0, -1, 0, 0, 1);
    CHECK(o.param == 4 && o.act == HMM_A_RULES, "W540: Regeln des ersten Hosts schreiben, anlegen (4)");
    CHECK(hmm_t(HMM_NEW, 0x22, 0, -1, 0, 0, 1).act == HMM_A_DONE && hmm_t(HMM_NEW, 0x23, 0, -1, 0, 0, 1).act == HMM_A_DONE,
          "W540: Match angeboten -> fertig");
    /* Mitspieler */
    CHECK(hmm_t(HMM_JOIN, 0x02, HMM_JOIN_WAIT - 1, -1, 0, 0, 1).param == -1 && hmm_t(HMM_JOIN, 0x02, HMM_JOIN_WAIT, -1, 0, 0, 1).param == 3,
          "W540: Mitspieler sucht kurz nach dem neuen Host (3)");
    CHECK(hmm_t(HMM_JOIN, 0x05, HMM_RESEND, -1, 0, 0, 1).act == HMM_A_SEARCH_AGAIN &&
              hmm_t(HMM_JOIN, 0x05, HMM_RESEND + 1, -1, 0, 0, 1).act == 0 &&
              hmm_t(HMM_JOIN, 0x05, HMM_SEARCH_MAX + HMM_RESEND - HMM_SEARCH_MAX % HMM_RESEND, -1, 0, 0, 1).act == 0,
          "W540: ohne Antwort Suche alle ~0,5 s erneut, hoechstens ~10 s");
    CHECK(hmm_t(HMM_JOIN, 0x05, 3, 1, 0, 0, 1).act == HMM_A_SEARCH_END, "W540: neuer Host in der Liste -> Fenster beenden");
    o = hmm_t(HMM_JOIN, 0x06, 0, 1, 0, 0, 1);
    CHECK(o.act == HMM_A_PICK && o.param == 5, "W540: Eintrag des neuen Hosts waehlen, beitreten (5)");
    CHECK(hmm_t(HMM_JOIN, 0x06, 0, -1, 0, 0, 1).act == HMM_A_RESTART, "W540: neuer Host nicht in der Liste -> neu suchen");
    CHECK(hmm_t(HMM_JOIN, 0x26, 0, -1, 0, 0, 1).param == 0x12, "W540: keine Treffer -> neu suchen (0x12)");
    {
        hmm_in in;
        memset(&in, 0, sizeof in);
        in.role = HMM_JOIN;
        in.ls = 0x26;
        in.pick = -1;
        in.retries = HMM_RETRY_MAX;
        hmm_step(&in, &o);
        ok = o.act == HMM_A_FAIL;
        in.ls = 0x06;
        hmm_step(&in, &o);
        ok = ok && o.act == HMM_A_FAIL;
        in.ls = 0x29;
        hmm_step(&in, &o);
        ok = ok && o.act == HMM_A_FLIP && o.param == 0x17;
        in.flips = 1;
        hmm_step(&in, &o);
        ok = ok && o.act == HMM_A_FAIL;
        CHECK(ok, "W540: Wiederholungen begrenzt; Seite voll -> andere Seite, beide voll -> gescheitert");
    }
    CHECK(hmm_t(HMM_JOIN, 0x24, 0, -1, 1, 0, 1).act == 0, "W540: Antwort des neuen Hosts abwarten");
    CHECK(hmm_t(HMM_JOIN, 0x2E, 0, -1, 1, 1, 1).act == HMM_A_DONE && hmm_t(HMM_JOIN, 0x2D, 0, -1, 1, 1, 1).act == 0,
          "W540: beim neuen Host in der Lobby (0x2E) -> fertig");
    CHECK(hmm_t(HMM_JOIN, 0x22, 0, -1, 0, 0, 1).act == HMM_A_FAIL && hmm_t(HMM_JOIN, 0x04, 0, -1, 0, 0, 1).act == HMM_A_FAIL &&
              hmm_t(HMM_NEW, 0x27, 0, -1, 0, 0, 1).act == HMM_A_FAIL && hmm_t(HMM_JOIN, 0x44, 0, -1, 0, 0, 1).act == HMM_A_FAIL &&
              hmm_t(HMM_JOIN, 0x00, 0, -1, 0, 0, 1).act == HMM_A_FAIL,
          "W540: unerwartete Zustaende (eigenes Match, Regel-Menue, abgelehnt, Abbruch) -> gescheitert, keine Taste");
    { /* Match, Start, Ergebnis: warten ohne Taste, Zeitgrenze ruht; aktive Zeitgrenze je Lage */
        static const int wl[] = {0x4E, 0x4F, 0x50, 0x49, 0x4C, 0x32, 0x33, 0x34, 0x35, 0x2F, 0x30, 0x36, 0x0B, -1};
        hmm_in in;
        int i, r;
        ok = 1;
        for (r = HMM_NEW; r <= HMM_JOIN; r++)
            for (i = 0; i < (int)(sizeof wl / sizeof wl[0]); i++) {
                memset(&in, 0, sizeof in);
                in.role = r;
                in.ls = wl[i];
                in.active = 999999;
                hmm_step(&in, &o);
                ok = ok && o.act == HMM_A_WAIT && o.param == -1;
            }
        CHECK(ok, "W540: Match/Start/Ergebnis/Live -> warten ohne Menue-Ergebnis (auch nach langer Zeit)");
        memset(&in, 0, sizeof in);
        in.role = HMM_JOIN;
        in.ls = 0x24;
        in.active = HMM_T_LOBBY + 1;
        hmm_step(&in, &o);
        ok = o.act == HMM_A_FAIL;
        in.post = 1;
        hmm_step(&in, &o);
        ok = ok && o.act == 0;
        in.active = HMM_T_POST + 1;
        hmm_step(&in, &o);
        CHECK(ok && o.act == HMM_A_FAIL, "W540: Zeitgrenze ~30 s in der Lobby, ~90 s nach dem Match");
        memset(&in, 0, sizeof in);
        in.role = HMM_ACCEPT;
        in.ls = 0x23;
        in.confirm = 1;
        hmm_step(&in, &o);
        ok = o.param == 0x0F;
        in.confirm = 0;
        hmm_step(&in, &o);
        ok = ok && o.param == -1;
        in.ls = 0x22;
        in.confirm = 1;
        hmm_step(&in, &o);
        CHECK(ok && o.param == -1 && o.act == 0, "W540: neuer Host nimmt Beitritte an, nur wenn die Regel fragen wuerde");
        memset(&in, 0, sizeof in);
        in.ls = 0x31;
        hmm_step(&in, &o);
        CHECK(o.param == -1 && o.act == 0, "W540: ohne Auftrag nie ein Menue-Ergebnis");
    }
    /* Zustandsmodell: schnelle Abschluesse, auch wenn der neue Host spaet antwortet */
    f = hmm_sim(HMM_NEW, 0x2E, 0, &n_drop);
    CHECKF(f >= 0 && f <= 12 && n_drop == 1, "W540: Modell neuer Host fertig nach %d Bildern (Entfernen %d)", f, n_drop);
    f = hmm_sim(HMM_JOIN, 0x2E, 0, &n_drop);
    CHECKF(f >= 0 && f <= HMM_JOIN_WAIT + 30 && n_drop == 1, "W540: Modell Mitspieler fertig nach %d Bildern", f);
    f = hmm_sim(HMM_JOIN, 0x2E, 200, &n_drop);
    CHECKF(f >= 200 && f <= 260, "W540: Modell Mitspieler, Host antwortet erst nach 200 Bildern -> fertig nach %d", f);
    f = hmm_sim(HMM_JOIN, 0x31, 0, &n_drop);
    CHECKF(f >= 0 && n_drop == 0, "W540: Modell ab Meldung 0x31 (Host verloren) fertig nach %d, nichts zu entfernen", f);
    f = hmm_sim(HMM_JOIN, 0x2E, 100000, &n_drop);
    CHECK(f == -1, "W540: Modell ohne neuen Host -> gescheitert (Zeitgrenze/Wiederholungen), kein Haengen");
    CHECK(hmm_side(1, 0, 1) == 0 && hmm_side(0, 0, 1) == 0 && hmm_side(1, 1, 1) == 1 && hmm_side(0, 1, 0) == 1 &&
              hmm_side(1, 0, 2) == 0 && hmm_side(-1, 1, 0) == 1 && hmm_side(-1, 0, 0) == 0 && hmm_side(-1, 2, 3) == 0 &&
              hmm_side(0, 0, 0) == 0,
          "W540: Seite wie bisher, ausser die andere Seite ist beim neuen Host leer (dann dorthin); unbekannt -> weniger Spieler");
    /* Wahl, Entscheidung, Regeln */
    CHECK(hmm_pick(ina, 3, 0x0A000005u) == 1 && hmm_pick(ina, 3, 0x0A000009u) == -1 && hmm_pick(ina, 1, 0) == 0 &&
              hmm_pick(ina, 2, 0) == -1 && hmm_pick(ina, 0, 0x0A000001u) == -1,
          "W540: Eintrag nach vip des neuen Hosts; ohne vip nur ein eindeutiger Eintrag");
    CHECK(hm_decide_mem(0, 1, 0x2E, 1, 0, 1, 0, &d) == HM_ACT_MEM && strcmp(d, "loc.hostmig_mem_new_d") == 0 &&
              hm_decide_mem(0, 1, 0x2E, 0, 0, 2, 0, &d) == HM_ACT_MEM && strcmp(d, "loc.hostmig_mem_d") == 0 &&
              hm_decide_mem(0, 1, 0x31, 0, 0, 2, 0, &d) == HM_ACT_MEM &&
              hm_decide_mem(0, 1, 0x4E, 0, 0, 1, 0, &d) == HM_ACT_MEM && strcmp(d, "loc.hostmig_mem_inmatch_d") == 0 &&
              hm_decide_mem(0, 1, 0x50, 1, 0, 1, 0, &d) == HM_ACT_MEM && strcmp(d, "loc.hostmig_mem_inmatch_d") == 0,
          "W540: Lobby, Meldung, Match, Ergebnis -> Wechsel im Spielspeicher (Hinweis je Lage)");
    CHECK(hm_decide_mem(0, 0, 0x2E, 1, 0, 1, 0, &d) == HM_ACT_HINT_31 && hm_decide_mem(1, 1, 0x2E, 1, 0, 1, 0, &d) == HM_ACT_PEND &&
              hm_decide_mem(0, 1, 0x2E, 0, 1, 1, 0, &d) == HM_ACT_NONE && hm_decide_mem(0, 1, 0x22, 0, 1, 3, 0, &d) == HM_ACT_NONE,
          "W540: ohne Schalter wie W523, mit Menue-Neuaufbau (TEST) wie W520, abgebender Host/Auto-Host unveraendert");
    {
        unsigned char s1[8] = {0, 1, 5, 5, 0, 7, 0, 0}, s2[8] = {0, 1, 0, 5, 0, 7, 0, 0}, s3[8] = {0, 1, 5, 5, 0, 0x18, 0, 0},
                      s4[8] = {4, 1, 5, 5, 0, 7, 0, 0}, s5[8] = {0, 1, 6, 5, 0, 7, 0, 0}, s6[8] = {0, 1, 5, 5, 0, 7, 0, 2};
        CHECK(hmm_rules_ok(s1) && !hmm_rules_ok(s2) && !hmm_rules_ok(s3) && !hmm_rules_ok(s4) && !hmm_rules_ok(s5) &&
                  !hmm_rules_ok(s6), "W540: Regeln im Wertebereich der Host-Info");
        CHECK(hmm_pt_ok(12000) && hmm_pt_ok(72000) && hmm_pt_ok(1200) && !hmm_pt_ok(0) && !hmm_pt_ok(1199) &&
                  !hmm_pt_ok(0x6CC3C1) && !hmm_pt_ok(-5), "W540: Spielzeit im Bereich des Originals");
    }
    /* W777 LOC-HOSTDROP-VTSEL: Host faellt in VT-Auswahl/Briefing ab -> das Spiel bricht die Session mit der Meldung 0x51
     * ab (Labor V1h). Sie gilt wie 0x31: bestaetigen (0x3D) und beim neuen Host neu aufbauen, kein Warten, kein
     * Hinweis „Mission laeuft weiter“. Match/Start/Ergebnis unveraendert. */
    {
        hmm_in in;
        memset(&in, 0, sizeof in);
        in.role = HMM_JOIN;
        in.ls = HM_LS_CANCELED;
        in.post = 1;
        in.active = HMM_T_POST - 1;
        hmm_step(&in, &o);
        ok = o.param == 0x3D && !(o.act & (HMM_A_WAIT | HMM_A_FAIL));
        in.role = HMM_NEW;
        hmm_step(&in, &o);
        ok = ok && o.param == 0x3D && !(o.act & (HMM_A_WAIT | HMM_A_FAIL));
        in.ls = 0x4C;
        hmm_step(&in, &o);
        ok = ok && o.act == HMM_A_WAIT && o.param == -1;
        in.ls = 0x31;
        hmm_step(&in, &o);
        CHECK(ok && o.param == 0x1D, "W777: Meldung 0x51 -> Menue-Ergebnis 0x3D (wie 0x31 -> 0x1D), Briefing 0x4C wartet weiter");
    }
    CHECK(!hm_ls_post(0x51) && hm_ls_post(0x49) && hm_ls_post(0x4C) && hm_ls_post(0x4E) && hm_ls_post(0x50) &&
              hm_ls_post(0x52) && hm_ls_post(0x33) && !hm_ls_post(0x31) && !hm_ls_post(0x2E) && !hm_ls_ingame(0x51) &&
              hm_ls_ingame(0x4E) && hm_ls_ingame(0x50) && !hm_ls_ingame(0x4C) && hm_ls_lost_msg(0x51) && hm_ls_lost_msg(0x31) &&
              !hm_ls_lost_msg(0x4C),
          "W777: 0x51 ist Meldung (wie 0x31), weder Match noch Start; uebrige Zustaende unveraendert");
    f = hmm_sim(HMM_JOIN, HM_LS_CANCELED, 0, &n_drop);
    CHECKF(f >= 0 && n_drop == 0, "W777: Modell Mitspieler ab Meldung 0x51 fertig nach %d Bildern, nichts zu entfernen", f);
    f = hmm_sim(HMM_NEW, HM_LS_CANCELED, 0, &n_drop);
    CHECKF(f >= 0 && f <= 12 && n_drop == 0, "W777: Modell neuer Host ab Meldung 0x51 bietet nach %d Bildern an", f);
    f = hmm_sim(HMM_JOIN, HM_LS_CANCELED, 100000, &n_drop);
    CHECK(f == -1, "W777: Modell ab 0x51 ohne neuen Host -> gescheitert (Zeitgrenze), kein Haengen");
    CHECK(hm_decide_mem(0, 1, 0x51, 1, 0, 2, 0, &d) == HM_ACT_MEM && strcmp(d, "loc.hostmig_mem_new_d") == 0 &&
              hm_decide_mem(0, 1, 0x51, 0, 0, 2, 0, &d) == HM_ACT_MEM && strcmp(d, "loc.hostmig_mem_d") == 0 &&
              hm_decide_mem(0, 1, 0x4C, 0, 0, 2, 0, &d) == HM_ACT_MEM && strcmp(d, "loc.hostmig_mem_inmatch_d") == 0,
          "W777: Wechsel waehrend der Meldung 0x51 -> Speicher-Wechsel mit Lobby-Hinweis; im Briefing (Mission folgt) wie bisher");
    CHECK(hm_decide(0, 0x51, 0, 0, 2, 0, &d) == HM_ACT_NONE && strcmp(d, "loc.hostmig_hand_d") == 0 &&
              hm_decide(0, 0x4C, 0, 0, 2, 0, &d) == HM_ACT_HINT_31 && hm_decide(0, 0x4E, 0, 0, 2, 0, &d) == HM_ACT_HINT_AFTER &&
              hm_decide_live(0x51, 0, 0, &d) == HM_ACT_NONE && strcmp(d, "loc.hostmig_live_d") == 0 &&
              hm_decide_live(0x4E, 0, 0, &d) == HM_ACT_HINT_AFTER,
          "W777: ohne Speicher-Wechsel bzw. Xbox Live: 0x51 wie 0x31 (Hinweis von Hand), Match unveraendert");
}

/* W655 HOSTMIG-CAMP (#183): Host-Wechsel in einer Xbox-Live-Lobby mit laufendem Match. Entscheidung (nie ein Neuaufbau
 * ueber System-Link-Wege), Ereignis traegt live, die Freigabe-Regel "Mitglied ohne Spielverbindung zum Host" zeigt auf
 * den neuen Host, ein neuer Host sendet kein zweites lobby_start; lobby_closed trennt weiter alle (Gegenprobe). */
static void t_hostmig_live(void)
{
    static const char peer[] = "{\"t\":\"peer_info\",\"peer\":77,\"pair_nonce\":\"00112233445566778899aabbccddeeff\",\"e2e\":{\"suite\":1,"
                               "\"pub\":\"9f1e2d3c4b5a69788796a5b4c3d2e1f00f1e2d3c4b5a69788796a5b4c3d2e1f0\"},\"account\":12,"
                               "\"lobby_id\":3,\"pilot\":\"Peer\",\"local_eps\":[]}";
    static const char state[] = "{\"t\":\"lobby_state\",\"lobby\":{\"id\":3,\"state\":\"started\",\"visibility\":\"live\","
                                "\"host_migration\":true,\"members\":[{\"client_id\":5,\"pilot\":\"Alpha\",\"host\":true},"
                                "{\"client_id\":9,\"pilot\":\"Me\",\"host\":false},{\"client_id\":77,\"pilot\":\"Peer\","
                                "\"host\":false}]}}";
    const char *d = "";
    locnet G;
    loctun_cfg c;
    loctun_hostmig_ev ev;
    char out[16384], a[1024];
    int ok = 1, ls, r;
    /* Entscheidung (rein): Match/Debriefing -> Mission laeuft weiter + Hinweis danach; ausserhalb -> nur Hinweis; nie
     * Ablauf/Speicher-Wechsel, unabhaengig von der Rolle; abgebender Host nichts */
    for (ls = 0; ls <= 0x50; ls++) {
        r = hm_decide_live(ls, 0, 0, &d);
        ok = ok && (ls >= 0x4E ? r == HM_ACT_HINT_AFTER && strcmp(d, "loc.hostmig_live_inmatch_d") == 0
                               : r == HM_ACT_NONE && strcmp(d, "loc.hostmig_live_d") == 0);
        r = hm_decide_live(ls, 1, 0, &d);
        ok = ok && r != HM_ACT_PEND && r != HM_ACT_MEM && r != HM_ACT_LEAVE &&
             (ls >= 0x4E || strcmp(d, "loc.hostmig_live_new_d") == 0);
        ok = ok && hm_decide_live(ls, 0, 1, &d) == HM_ACT_NONE;
    }
    CHECK(ok, "W655: Xbox-Live-Wechsel -> Mission laeuft weiter (Hinweis danach), nie Menue-/Speicher-Neuaufbau");
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL); /* kein Pin -> keine echte Verbindung (nur Einspeisung) */
    if (!locnet_init(&G, "127.0.0.66", 23600, "none", 10, lg)) {
        CHECK(0, "W655: Instanz startet");
        return;
    }
    loctun_cfg_default(&c);
    c.port = 23690;
    c.proxy_base = 23700; /* W878: -26000 (dynamischer Bereich ab 49152) */
    c.live = 1;
    c.host_mig = 1;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44996");
    strcpy_s(c.pilot, sizeof c.pilot, "Me");
    G.tun = loctun_start(&c, &G, NULL, lg);
    if (!G.tun) {
        CHECK(0, "W655: Transport startet");
        locnet_shutdown(&G);
        return;
    }
    loctun_test_resume(G.tun, 1, 4243, out, sizeof out);
    loctun_live_mode(G.tun, 1);
    r = loctun_test_line(G.tun, 9, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"aaaaaaaa00000000000000000000000000"
                         "000000000000000000000000000000\",\"udp_port\":47000,\"pilot\":\"Me\",\"guest\":false,\"relays\":[]}",
                         out, sizeof out);
    CHECK(r == 1, "W655: Transport im Xbox-Live-Modus");
    loctun_test_line(G.tun, 0, state, out, sizeof out);
    loctun_test_line(G.tun, 0, peer, out, sizeof out);
    loctun_test_resume(G.tun, 12, 0x7F40014Du, out, sizeof out); /* Verbindung zu c77 steht (vip 127.64.1.77) */
    loctun_test_resume(G.tun, 14, 0x7F400105u, out, sizeof out); /* beigetreten: Spielverbindung zum Host c5 */
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(w500_num(a, "joined") == 1 && w500_num(a, "links") == 1 && w500_num(a, "phv") == 0x7F400105LL &&
              w500_num(a, "ph") == 0, "W655: Mitglied einer gestarteten Live-Lobby, Freigabe-Regel zeigt auf den Host c5");
    /* Host c5 geht im Match (Dienst bewegt den Host, W655-Dienst) -> c77 ist Host */
    loctun_test_line(G.tun, 0, "{\"t\":\"host_changed\",\"lobby_id\":3,\"host\":77,\"pilot\":\"Peer\",\"old\":5,"
                     "\"old_pilot\":\"Alpha\",\"reason\":\"left\"}", out, sizeof out);
    memset(&ev, 0, sizeof ev);
    CHECK(loctun_hostmig_poll(G.tun, &ev) && ev.live == 1 && ev.me_new == 0 && ev.host_cid == 77 && ev.old_cid == 5,
          "W655: host_changed in der Live-Lobby -> Ereignis mit live = 1 (Mitspieler)");
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(w500_num(a, "phv") == 0x7F40014DLL && w500_num(a, "pst") == 1 && w500_num(a, "ph") == 0 &&
              w500_num(a, "joined") == 1 && w500_num(a, "links") == 1 && !strstr(out, "lobby_leave"),
          "W655: Freigabe-Regel zeigt danach auf den neuen Host c77 (nicht auf den gegangenen), Lobby und Verbindung bleiben");
    /* naechster Wechsel: dieser Client wird Host, Match laeuft (0x34 gerade gesendet) -> kein zweites lobby_start */
    InterlockedExchange(&G.st.last34_ms, (LONG)GetTickCount());
    loctun_test_line(G.tun, 0, "{\"t\":\"host_changed\",\"lobby_id\":3,\"host\":9,\"pilot\":\"Me\",\"old\":77,"
                     "\"old_pilot\":\"Peer\",\"reason\":\"lost\"}", out, sizeof out);
    loctun_test_line(G.tun, 0, NULL, a, sizeof a);
    memset(&ev, 0, sizeof ev);
    CHECK(loctun_hostmig_poll(G.tun, &ev) && ev.live == 1 && ev.me_new == 1 && ev.reason == 2,
          "W655: Wechsel auf diesen Client (Host verloren) -> Ereignis live, neuer Host");
    CHECK(!strstr(out, "lobby_start") && !strstr(a, "lobby_start"), "W655: neuer Host im laufenden Match sendet kein zweites lobby_start");
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(w500_num(a, "ph") == 1 && w500_num(a, "pst") == 1 && w500_num(a, "phv") == 0,
          "W655: als Host keine Freigabe-Regel (kein Host-Strom noetig)");
    /* Gegenprobe: lobby_closed (alter Dienst bzw. Lobby vor dem Match) trennt weiter alle Verbindungen */
    InterlockedExchange(&G.st.last34_ms, 0);
    loctun_test_line(G.tun, 0, "{\"t\":\"lobby_closed\",\"lobby_id\":3,\"reason\":\"host_left\"}", out, sizeof out);
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(w500_num(a, "links") == 0 && w500_num(a, "joined") == 0,
          "W655: Gegenprobe lobby_closed -> alle Verbindungen getrennt (so endete #183 fuer die anderen)");
    locnet_shutdown(&G);
}

/* W728 LOC-STARTDROP (#225): Host geht kurz nach dem Matchstart (Live-Lobby, Dienst bewegt den Host). Dieses Mitglied
 * spielt mit einem weiteren Mitglied (Spielstrom), hat aber keinen Strom zum neuen Host. Bisher galt es nach 20 s als
 * "ohne Spielverbindung zum Host" und verliess die Lobby -> alle Verbindungen getrennt, Spiel stand (Feld: Tick 391).
 * Regel jetzt: Strom zu irgendeinem Mitglied genuegt; ganz ohne Strom wird der Platz weiter nach 20 s frei. */
static void t_startdrop(void)
{
    static const char p77[] = "{\"t\":\"peer_info\",\"peer\":77,\"pair_nonce\":\"00112233445566778899aabbccddeeff\",\"e2e\":{\"suite\":1,"
                              "\"pub\":\"9f1e2d3c4b5a69788796a5b4c3d2e1f00f1e2d3c4b5a69788796a5b4c3d2e1f0\"},\"account\":12,"
                              "\"lobby_id\":3,\"pilot\":\"Peer\",\"local_eps\":[]}";
    static const char p78[] = "{\"t\":\"peer_info\",\"peer\":78,\"pair_nonce\":\"ffeeddccbbaa99887766554433221100\",\"e2e\":{\"suite\":1,"
                              "\"pub\":\"0f1e2d3c4b5a69788796a5b4c3d2e1f09f1e2d3c4b5a69788796a5b4c3d2e1f1\"},\"account\":13,"
                              "\"lobby_id\":3,\"pilot\":\"Other\",\"local_eps\":[]}";
    static const char state[] = "{\"t\":\"lobby_state\",\"lobby\":{\"id\":3,\"state\":\"started\",\"visibility\":\"live\","
                                "\"host_migration\":true,\"members\":[{\"client_id\":5,\"pilot\":\"Alpha\",\"host\":true},"
                                "{\"client_id\":9,\"pilot\":\"Me\",\"host\":false},{\"client_id\":77,\"pilot\":\"Peer\","
                                "\"host\":false},{\"client_id\":78,\"pilot\":\"Other\",\"host\":false}]}}";
    locnet G;
    loctun_cfg c;
    loctun_hostmig_ev ev;
    char out[16384], a[1024];
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL); /* kein Pin -> keine echte Verbindung (nur Einspeisung) */
    if (!locnet_init(&G, "127.0.0.68", 23500, "none", 10, lg)) {
        CHECK(0, "W728: Instanz startet");
        return;
    }
    loctun_cfg_default(&c);
    c.port = 23590;
    c.proxy_base = 24000; /* W878: -26000 (dynamischer Bereich ab 49152) */
    c.live = 1;
    c.host_mig = 1;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44997");
    strcpy_s(c.pilot, sizeof c.pilot, "Me");
    G.tun = loctun_start(&c, &G, NULL, lg);
    if (!G.tun) {
        CHECK(0, "W728: Transport startet");
        locnet_shutdown(&G);
        return;
    }
    loctun_test_resume(G.tun, 1, 4244, out, sizeof out);
    loctun_live_mode(G.tun, 1);
    loctun_test_line(G.tun, 9, "{\"t\":\"welcome\",\"v\":2,\"client_id\":9,\"udp_key\":\"aaaaaaaa00000000000000000000000000"
                     "000000000000000000000000000000\",\"udp_port\":47000,\"pilot\":\"Me\",\"guest\":false,\"relays\":[]}",
                     out, sizeof out);
    loctun_test_line(G.tun, 0, state, out, sizeof out);
    loctun_test_line(G.tun, 0, p77, out, sizeof out);
    loctun_test_line(G.tun, 0, p78, out, sizeof out);
    loctun_test_resume(G.tun, 15, 0x7F40014Du, out, sizeof out); /* c77 (wird Host) steht, vip 127.64.1.77 */
    loctun_test_resume(G.tun, 15, 0x7F40014Eu, out, sizeof out); /* c78 steht, vip 127.64.1.78 */
    loctun_test_resume(G.tun, 14, 0x7F400105u, out, sizeof out); /* beigetreten beim Host c5 */
    loctun_test_resume(G.tun, 16, 0x7F40014Eu, out, sizeof out); /* Spielstrom nur zu c78 (Mesh), keiner zu c77 */
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(w500_num(a, "joined") == 1 && w500_num(a, "links") == 2 && w500_num(a, "phv") == 0x7F400105LL,
          "W728: Mitglied einer gestarteten Live-Lobby mit zwei Mitspielern, Freigabe-Regel scharf");
    /* Host c5 stuerzt 1 s nach dem Start ab (BYE) -> Dienst: host_changed auf c77 */
    loctun_test_line(G.tun, 0, "{\"t\":\"host_changed\",\"lobby_id\":3,\"host\":77,\"pilot\":\"Peer\",\"old\":5,"
                     "\"old_pilot\":\"Alpha\",\"reason\":\"left\"}", out, sizeof out);
    memset(&ev, 0, sizeof ev);
    CHECK(loctun_hostmig_poll(G.tun, &ev) && ev.live == 1 && ev.me_new == 0 && ev.host_cid == 77,
          "W728: host_changed im laufenden Match -> Mitglied, neuer Host c77");
    loctun_test_resume(G.tun, 17, 21000, out, sizeof out); /* 21 s spaeter (Feld: Abgang nach 20,13 s) */
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(!strstr(out, "lobby_leave") && w500_num(a, "joined") == 1 && w500_num(a, "links") == 2,
          "W728: kein Strom zum neuen Host, aber zu c78 -> bleibt nach 21 s in der Lobby (#225: vorher lobby_leave, alle "
          "Verbindungen getrennt)");
    loctun_diag(G.tun, a, sizeof a);
    CHECK(strstr(a, " left=-") != NULL, "W728: F11-Netzzeile ohne eigenen Abgang -> left=-");
    /* Gegenprobe: ganz ohne Spielstrom wird der Platz weiter frei (W373-Regel), unter 20 s noch nicht */
    loctun_test_resume(G.tun, 16, 0, out, sizeof out);
    loctun_test_resume(G.tun, 17, 0, out, sizeof out); /* Stand jetzt: kein Strom mehr, Uhr laeuft ab hier */
    loctun_test_resume(G.tun, 17, 19000, out, sizeof out);
    CHECK(!strstr(out, "lobby_leave"), "W728: ohne Spielstrom nach 19 s noch Mitglied");
    loctun_test_resume(G.tun, 17, 2000, out, sizeof out);
    loctun_test_resume(G.tun, 4, 0, a, sizeof a);
    CHECK(strstr(out, "lobby_leave") && w500_num(a, "joined") == 0 && w500_num(a, "links") == 0,
          "W728: ohne jeden Spielstrom nach 21 s -> lobby_leave, Platz frei (Freigabe-Regel bleibt)");
    loctun_diag(G.tun, a, sizeof a);
    CHECK(strstr(a, " left=no_game_link/") != NULL, "W728: F11-Netzzeile nennt den eigenen Abgang (left=no_game_link/<s>)");
    locnet_shutdown(&G);
}

/* W520 HOSTMIG: lobby_state (host_migration, auto_host, suggest, Host) und host_changed -> Ereignis fuer das Spiel genau
 * einmal, Namen bereinigt, ungueltige Zeilen ohne Wirkung; lobby_closed loescht den Zustand. */
static void t_hostmig(void)
{
    locnet N;
    loctun_cfg c;
    loctun_hostmig_ev ev;
    char out[4096], nm[24];
    int mig = -1, autoh = -1, sme = -1, amh = -1;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL);
    if (!locnet_init(&N, "127.0.0.59", 47900, "none", 10, lg)) {
        CHECK(0, "W520: Instanz startet");
        return;
    }
    loctun_cfg_default(&c);
    c.port = 47990;
    c.proxy_base = 48100;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44998");
    strcpy_s(c.code, sizeof c.code, "7K3M-Q9TX");
    c.host_mig = 1;
    N.tun = loctun_start(&c, &N, NULL, lg);
    if (!N.tun) {
        CHECK(0, "W520: Transport startet");
        locnet_shutdown(&N);
        return;
    }
    loctun_test_line(N.tun, 7, NULL, out, sizeof out);
    CHECK(!loctun_hostmig_info(N.tun, &mig, &autoh, &sme, &amh) && !mig && !amh, "W520: ohne Lobby keine Eigenschaften");
    loctun_test_line(N.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":4,\"play_mode\":\"sim\",\"host_migration\":true,"
                     "\"auto_host\":false,\"suggest\":5,\"members\":[{\"client_id\":5,\"pilot\":\"Alpha\",\"host\":true},"
                     "{\"client_id\":7,\"pilot\":\"Me\",\"host\":false}]}}", out, sizeof out);
    CHECK(loctun_hostmig_info(N.tun, &mig, &autoh, &sme, &amh) && mig == 1 && autoh == 0 && sme == 0 && amh == 0,
          "W520: lobby_state -> Host-Wechsel an, kein Auto-Host, Vorschlag/Host = anderer");
    CHECK(!loctun_hostmig_poll(N.tun, &ev), "W520: lobby_state allein ist kein Wechsel");
    { /* W540 HOSTMIG-MEM: Regeln des Hosts aus lobby_state (rules), Spielzeit optional, ungueltige ohne Wirkung */
        uint8_t rs[8];
        long hx[5] = {-1, -1, -1, -1, -1};
        unsigned seq0 = 0, seq = 0;
        CHECK(!loctun_hostmig_rules(N.tun, rs, hx, &seq0) && hx[0] == 0, "W540: ohne rules keine Regeln");
        loctun_test_line(N.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":4,\"host_migration\":true,\"rules\":{\"vip\":1,"
                         "\"fa\":0,\"fb\":1,\"ma\":4,\"mb\":3,\"tm\":1,\"ms\":7,\"cf\":0,\"op\":1,\"ca\":1,\"cb\":0,\"hx\":\"12000/3/0/10/150\"},"
                         "\"members\":[{\"client_id\":5,\"pilot\":\"Alpha\",\"host\":true},{\"client_id\":7,\"pilot\":\"Me\","
                         "\"host\":false}]}}", out, sizeof out);
        CHECK(loctun_hostmig_rules(N.tun, rs, hx, &seq) == 3 && seq == seq0 + 1 && rs[0] == 0 && rs[1] == 1 && rs[2] == 4 &&
                  rs[3] == 3 && rs[4] == 1 && rs[5] == 7 && rs[6] == 0 && rs[7] == 1 && hx[0] == 12000 && hx[1] == 3 &&
                  hx[2] == 0 && hx[3] == 10 && hx[4] == 150,
              "W540: rules -> S[0..7] und Werte des Regel-Menues (hx)");
        loctun_test_line(N.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":4,\"host_migration\":true,\"rules\":{"
                         "\"fa\":0,\"fb\":1,\"ma\":0,\"mb\":3,\"tm\":1,\"ms\":7,\"cf\":0,\"op\":1},\"members\":[]}}", out, sizeof out);
        loctun_test_line(N.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":4,\"rules\":{\"fa\":0,\"fb\":1,\"ma\":4,\"mb\":3,"
                         "\"tm\":1,\"ms\":24,\"cf\":0,\"op\":1},\"members\":[]}}", out, sizeof out);
        loctun_test_line(N.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":4,\"rules\":{\"fa\":0,\"fb\":1,\"ma\":4,\"mb\":3,"
                         "\"tm\":1,\"ms\":7,\"cf\":0},\"members\":[]}}", out, sizeof out);
        loctun_test_line(N.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":4,\"rules\":{\"fa\":0,\"fb\":1,\"ma\":4,\"mb\":3,"
                         "\"tm\":1,\"ms\":7,\"cf\":0,\"op\":1.5},\"members\":[]}}", out, sizeof out);
        CHECK(loctun_hostmig_rules(N.tun, rs, hx, &seq) == 3 && seq == seq0 + 1 && rs[2] == 4 && rs[5] == 7 && hx[0] == 12000,
              "W540: ungueltige rules (Sitze 0, Mission 0x18, Feld fehlt, keine ganze Zahl) aendern nichts");
        loctun_test_line(N.tun, 0, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":4,\"host_migration\":true,\"rules\":{"
                         "\"fa\":2,\"fb\":3,\"ma\":5,\"mb\":5,\"tm\":0,\"ms\":3,\"cf\":0,\"op\":0,\"hx\":\"77/3/0/10/150\"},"
                         "\"members\":[{\"client_id\":5,\"pilot\":\"Alpha\",\"host\":true},{\"client_id\":7,\"pilot\":\"Me\","
                         "\"host\":false}]}}", out, sizeof out);
        CHECK(loctun_hostmig_rules(N.tun, rs, hx, &seq) == 1 && seq == seq0 + 2 && rs[0] == 2 && rs[5] == 3 && hx[0] == 0,
              "W540: Spielzeit ausserhalb des Bereichs -> hx ungueltig, Regeln gelten");
        {
            static const char *const bad[] = {"12000/3/0/10", "12000/3/0/10/150/1", "12000/3/0/10/150x", "12000/-1/0/10/150",
                                              "12000/3/0/10/99999999", "a/3/0/10/150", ""};
            int k, okb = 1;
            for (k = 0; k < (int)(sizeof bad / sizeof bad[0]); k++) {
                char ln[400];
                _snprintf_s(ln, sizeof ln, _TRUNCATE,
                            "{\"t\":\"lobby_state\",\"lobby\":{\"id\":4,\"rules\":{\"fa\":0,\"fb\":1,\"ma\":4,\"mb\":3,"
                            "\"tm\":1,\"ms\":7,\"cf\":0,\"op\":1,\"hx\":\"%s\"},\"members\":[{\"client_id\":5,"
                            "\"pilot\":\"Alpha\",\"host\":true}]}}", bad[k]);
                loctun_test_line(N.tun, 0, ln, out, sizeof out);
                okb = okb && loctun_hostmig_rules(N.tun, rs, hx, &seq) == 1 && hx[0] == 0;
            }
            CHECK(okb, "W540: kaputtes hx (zu kurz, zu lang, Rest, negativ, zu gross, kein Wert) -> nur S");
        }
    }
    loctun_test_line(N.tun, 0, "{\"t\":\"host_changed\",\"lobby_id\":4,\"host\":0,\"pilot\":\"X\",\"old\":5,\"reason\":\"left\"}",
                     out, sizeof out);
    loctun_test_line(N.tun, 0, "{\"t\":\"host_changed\",\"lobby_id\":4,\"host\":\"7\",\"old\":5}", out, sizeof out);
    loctun_test_line(N.tun, 0, "{\"t\":\"host_changed\",\"lobby_id\":4,\"host\":4294967296}", out, sizeof out);
    CHECK(!loctun_hostmig_poll(N.tun, &ev), "W520: host_changed mit ungueltigem Host (0, Text, zu gross) ohne Wirkung");
    loctun_test_line(N.tun, 0, "{\"t\":\"host_changed\",\"lobby_id\":4,\"host\":7,\"pilot\":\"Me\\u0001\\u00e4Y\",\"old\":5,"
                     "\"old_pilot\":\"Alpha\nBeta\",\"reason\":\"left\"}", out, sizeof out);
    memset(&ev, 0, sizeof ev);
    CHECK(loctun_hostmig_poll(N.tun, &ev) && ev.me_new == 1 && ev.me_old == 0 && ev.reason == 1 && ev.host_cid == 7 &&
              ev.old_cid == 5, "W520: host_changed -> Ereignis (neuer Host = dieser Client, Grund gegangen)");
    CHECK(strchr(ev.host, 1) == NULL && strchr(ev.old, '\n') == NULL && strncmp(ev.host, "Me", 2) == 0,
          "W520: Namen ohne Steuerzeichen");
    CHECK(!loctun_hostmig_poll(N.tun, &ev), "W520: Ereignis genau einmal");
    CHECK(loctun_hostmig_info(N.tun, &mig, &autoh, &sme, &amh) && amh == 1, "W520: danach ist dieser Client Host");
    CHECK(ev.rules_seq > 0, "W540: Ereignis nennt den Regel-Zaehler beim Wechsel");
    { /* W540: Code-Lobby, dieser Client Host, Spiel bietet an (0x22) -> Regeln + Spielzeit per lobby_update (nach 1 s Ruhe) */
        int i, got = 0;
        InterlockedExchange(&N.pub_w[0], (LONG)(0u | (1u << 8) | (4u << 16) | (4u << 24)));
        InterlockedExchange(&N.pub_w[1], (LONG)(1u | (9u << 8)));
        InterlockedExchange(&N.pub_w[3], 12000);
        InterlockedExchange(&N.pub_w[4], 3);
        InterlockedExchange(&N.pub_w[5], 0);
        InterlockedExchange(&N.pub_w[6], 10);
        InterlockedExchange(&N.pub_w[7], 150);
        InterlockedExchange(&N.pub_w[2], (LONG)(0x05u | 0x1000000u));
        loctun_test_line(N.tun, 0, NULL, out, sizeof out);
        CHECK(!strstr(out, "lobby_update"), "W540: ohne angebotenes Match keine Regeln");
        InterlockedExchange(&N.pub_w[2], (LONG)(0x22u | (1u << 8) | 0x1000000u));
        for (i = 0; i < 30 && !got; i++) {
            loctun_test_line(N.tun, 0, NULL, out, sizeof out);
            got = strstr(out, "\"t\":\"lobby_update\"") != NULL;
            if (!got) Sleep(100);
        }
        CHECK(got && strstr(out, "\"ms\":9") && strstr(out, "\"ma\":4") && strstr(out, "\"tm\":1") && strstr(out, "\"hx\":\"12000/3/0/10/150\"") &&
                  !strstr(out, "127."), "W540: Code-Lobby als Host -> lobby_update mit Regeln und Spielzeit (ohne Adresse)");
        loctun_test_line(N.tun, 0, NULL, out, sizeof out);
        CHECK(!strstr(out, "lobby_update"), "W540: unveraenderte Regeln nicht erneut");
    }
    loctun_test_line(N.tun, 0, "{\"t\":\"host_changed\",\"lobby_id\":4,\"host\":9,\"pilot\":\"Z\",\"old\":7,\"reason\":\"auto\"}",
                     out, sizeof out);
    CHECK(loctun_hostmig_poll(N.tun, &ev) && ev.me_new == 0 && ev.me_old == 1 && ev.reason == 3,
          "W520: Auto-Host -> dieser Client gibt den Host ab");
    InterlockedExchange(&N.pub_w[0], (LONG)(0u | (1u << 8) | (5u << 16) | (4u << 24))); /* Regeln geaendert */
    loctun_test_line(N.tun, 0, NULL, out, sizeof out);
    Sleep(1600);
    loctun_test_line(N.tun, 0, NULL, out, sizeof out);
    CHECK(!strstr(out, "lobby_update"), "W540: nicht mehr Host -> keine Regeln");
    InterlockedExchange(&N.pub_w[2], 0);
    loctun_test_line(N.tun, 0, "{\"t\":\"host_changed\",\"lobby_id\":4,\"host\":5,\"old\":9,\"reason\":\"lost\"}", out, sizeof out);
    CHECK(loctun_hostmig_poll(N.tun, &ev) && ev.reason == 2 && !ev.me_new && !ev.me_old && ev.host[0] == 0,
          "W520: Host verloren, Mitspieler, fehlender Name = leer");
    loctun_hostmig_sugg_name(N.tun, nm, sizeof nm);
    CHECK(nm[0] == 0, "W520: Vorschlag ohne bekannten Mitspieler -> kein Name");
    loctun_host_gone(N.tun); /* ohne Verbindung: nur keine Wirkung, kein Absturz */
    loctun_handover(N.tun);
    loctun_test_line(N.tun, 0, "{\"t\":\"lobby_closed\",\"lobby_id\":4,\"reason\":\"host_left\"}", out, sizeof out);
    CHECK(!loctun_hostmig_info(N.tun, &mig, &autoh, &sme, &amh) && !mig && !amh, "W520: lobby_closed -> kein Zustand");
    locnet_shutdown(&N);
}

/* W522 CRASH-TELEMETRY: Datensatz (Zeile, strenges Lesen, JSON), Einordnung (Ausnahme, Exitcode, Modul), Launcher-Stufe
 * (anlegen/ergaenzen) - Dateien in %TEMP%. */
static void ct_mkrec(sbct_rec *r, int cls)
{
    memset(r, 0, sizeof *r);
    r->ts = 1700000000u;
    r->cls = cls;
    r->exc = 0xC0000005u;
    r->acc = SBCT_A_WRITE;
    r->mod = SBCT_M_SB_EMU;
    r->rva = 0x0012ab34u;
    r->bkt = 0x89abcdefu;
    r->ph = SBCT_P_MATCH;
    r->game = SBCT_G_LOC;
    r->rt = 3;
    r->mem = 2;
    r->rb = SBCT_RB_SHADING | SBCT_RB_FULL;
    r->gpu = 0x1002;
    r->ed = SBCT_E_PRIVATE;
    strcpy_s(r->ver, sizeof r->ver, "0.6.3");
}
/* W746: x86-Abbild einer MSVC-ThrowInfo (absolute Zeiger) fuer sbct_cxx_info - ohne C++ im Test */
typedef struct { const void *vft; void *spare; char name[24]; } w746_td;
typedef struct { unsigned props; const w746_td *type; int disp[3]; int size; const void *copy; } w746_ct;
typedef struct { int n; const w746_ct *arr[2]; } w746_cta;
typedef struct { unsigned attr; const void *unwind; const void *fwd; const w746_cta *cta; } w746_ti;
static int w746_cxx(const w746_ti *ti, int *thr)
{
    EXCEPTION_RECORD er;
    memset(&er, 0, sizeof er);
    er.ExceptionCode = 0xE06D7363u;
    er.NumberParameters = 3;
    er.ExceptionInformation[0] = 0x19930520u;
    er.ExceptionInformation[2] = (ULONG_PTR)ti;
    return sbct_cxx_info(&er, thr);
}
static void t_crashtel746(void)
{
    static const w746_td td_ba = {NULL, NULL, ".?AVbad_alloc@std@@"}, td_ex = {NULL, NULL, ".?AVexception@std@@"},
                         td_rt = {NULL, NULL, ".?AVruntime_error@std@@"}, td_x = {NULL, NULL, ".?AVDrvErr@@"};
    static const w746_ct ct_ba = {0, &td_ba, {0, -1, 0}, 12, NULL}, ct_ex = {0, &td_ex, {0, -1, 0}, 12, NULL},
                         ct_rt = {0, &td_rt, {0, -1, 0}, 12, NULL}, ct_x = {0, &td_x, {0, -1, 0}, 4, NULL};
    static const w746_cta a_ba = {2, {&ct_ba, &ct_ex}}, a_rt = {2, {&ct_rt, &ct_ex}}, a_x = {1, {&ct_x, NULL}};
    static const w746_ti ti_ba = {0, NULL, NULL, &a_ba}, ti_rt = {0, NULL, NULL, &a_rt}, ti_x = {0, NULL, NULL, &a_x},
                         ti_bad = {0, NULL, NULL, (const w746_cta *)(uintptr_t)0x10u};
    sbct_rec r, q;
    char line[512], js[768];
    int thr = -1, n;
    EXCEPTION_RECORD er;
    unsigned rva = 0;
    CHECK(w746_cxx(&ti_ba, &thr) == SBCT_X_BAD_ALLOC && thr != 0 && thr == sbct_mod_at((uintptr_t)&ti_ba, &rva),
          "W746: C++-Ausnahme bad_alloc + Werfer-Modul (Ort der ThrowInfo)");
    CHECK(w746_cxx(&ti_rt, NULL) == SBCT_X_STD && w746_cxx(&ti_x, NULL) == SBCT_X_OTHER,
          "W746: Standardausnahme (Basis std::exception) bzw. fremder Typ");
    CHECK(w746_cxx(&ti_bad, &thr) == SBCT_X_OTHER && w746_cxx(NULL, NULL) == 0, "W746: unlesbare Liste ohne Absturz");
    memset(&er, 0, sizeof er);
    er.ExceptionCode = 0xC0000005u;
    CHECK(sbct_cxx_info(&er, &thr) == 0 && thr == 0, "W746: keine C++-Ausnahme -> keine Angabe");
    CHECK(sbct_vfb_class_mb(63) == 1 && sbct_vfb_class_mb(64) == 2 && sbct_vfb_class_mb(1023) == 3 && sbct_vfb_class_mb(1024) == 4 &&
              sbct_vfb_class() >= 1 && sbct_vram_class(128) == 1 && sbct_vram_class(512) == 2 && sbct_vram_class(8191) == 3 &&
              sbct_vram_class(24564) == 4, "W746: Klassen groesster freier Block / Grafikspeicher");
    { /* W811 ISSUE-246: Adressraum-Zeile (Absturzbericht/Watchdog); ein 64-MB-Block verkleinert "frei" um ~64 MB */
        sbct_va_t a, b;
        char ln[200];
        void *blk;
        int ok_a = sbct_va_stat(&a);
        blk = VirtualAlloc(NULL, 64u << 20, MEM_RESERVE, PAGE_NOACCESS);
        CHECK(ok_a && a.total_mb >= 1024u && a.used_mb + a.free_mb == a.total_mb && a.big_mb <= a.free_mb && blk &&
                  sbct_va_stat(&b) && b.free_mb + 70u >= a.free_mb && b.free_mb + 58u <= a.free_mb,
              "W811: Adressraum belegt/frei/groesster Block (MEM_RESERVE zaehlt)");
        if (blk) { VirtualFree(blk, 0, MEM_RELEASE); }
        sbct_va_line(&a, ln, sizeof ln);
        CHECK(strstr(ln, "address space: used ") == ln && strstr(ln, "largest free block") && !strstr(ln, "exhausted"),
              "W811: Adressraum-Zeile");
        a.big_mb = 12u;
        sbct_va_line(&a, ln, sizeof ln);
        CHECK(strstr(ln, "(nearly exhausted)") != NULL, "W811: Adressraum fast erschoepft markiert");
        memset(&a, 0, sizeof a);
        sbct_va_line(&a, ln, sizeof ln);
        CHECK(strcmp(ln, "address space: unknown") == 0 && !sbct_va_stat(NULL), "W811: unbekannt / ohne Ziel");
    }
    CHECK(sbct_drv_ok("31.0.101.5590") && sbct_drv_ok("32.0.15.6094") && !sbct_drv_ok("31.0.101") && !sbct_drv_ok("1.2.3.65536") &&
              !sbct_drv_ok("1.2.3.4.5") && !sbct_drv_ok("1..3.4") && !sbct_drv_ok("C:/x") && !sbct_drv_ok(""),
          "W746: Treiberversion nur a.b.c.d");
    ct_mkrec(&r, SBCT_C_OTHER);
    r.exc = 0xE06D7363u;
    r.mod = SBCT_M_KERNEL;
    r.thr = SBCT_M_INTEL;
    r.cxx = SBCT_X_BAD_ALLOC;
    r.vfb = 2;
    r.vram = 1;
    r.rthr = 1;
    strcpy_s(r.drv, sizeof r.drv, "31.0.101.5590");
    n = sbct_format(line, sizeof line, &r);
    CHECK(n > 0 && strstr(line, " thr=intel cxx=bad_alloc vfb=64_256 vram=lt512 rthr=0 drv=31.0.101.5590\n") &&
              sbct_parse(line, &q) == 1 && memcmp(&q, &r, sizeof q) == 0, "W746: neue Felder verlustfrei in der Zeile");
    CHECK(!sbct_parse("SBCT1 ts=1 cls=av thr=evil.dll\n", &q) && !sbct_parse("SBCT1 ts=1 cls=av cxx=Foo\n", &q) &&
              !sbct_parse("SBCT1 ts=1 cls=av vfb=2\n", &q) && !sbct_parse("SBCT1 ts=1 cls=av rthr=2\n", &q) &&
              !sbct_parse("SBCT1 ts=1 cls=av drv=Intel(R)\n", &q) && !sbct_parse("SBCT1 ts=1 cls=av vram=gt8g vram=lt512\n", &q),
          "W746: falsche Werte der neuen Felder -> verworfen");
    n = sbct_json(js, sizeof js, &r, 0);
    CHECK(n > 0 && strstr(js, ",\"thr\":\"intel\",\"cxx\":\"bad_alloc\",\"vfb\":\"64_256\",\"vram\":\"lt512\",\"rthr\":0,"
                              "\"drv\":\"31.0.101.5590\""), "W746: JSON-Felder");
}
static void t_crashtel(void)
{
    sbct_rec r, q;
    char line[512], js[512], tmp[MAX_PATH], dir[MAX_PATH], mk[MAX_PATH];
    wchar_t cp[700];
    int n, k;
    unsigned rva = 0;
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    FARPROC fp = nt ? GetProcAddress(nt, "NtClose") : NULL;
    ct_mkrec(&r, SBCT_C_AV);
    n = sbct_format(line, sizeof line, &r);
    CHECK(n > 0 && strcmp(line, "SBCT1 ts=1700000000 cls=av exc=c0000005 acc=w mod=sb_emu rva=0012ab34 bkt=89abcdef ph=match "
                                "game=loc rt=5_15 mem=1_2 rb=65 gpu=4098 ed=private ver=0.6.3\n") == 0,
          "W522: Datensatz als eine Zeile (nur Codes und Zahlen)");
    CHECK(sbct_parse(line, &q) == 1 && memcmp(&q, &r, sizeof q) == 0, "W522: Zeile wird verlustfrei gelesen");
    CHECK(!sbct_parse("SBCT1 ts=1 cls=av foo=1\n", &q) && !sbct_parse("SBCT1 ts=1 cls=bogus\n", &q) &&
              !sbct_parse("SBCT1 ts=1 cls=av cls=hang\n", &q) && !sbct_parse("SBCT1 ts=1 cls=av ver=C:\\Users\n", &q) &&
              !sbct_parse("SBCT1 cls=av\n", &q) && !sbct_parse("SBCT1 ts=1 cls=av rva=0012AB34\n", &q) &&
              !sbct_parse("SBCT2 ts=1 cls=av\n", &q) && !sbct_parse("SBCT1 ts=1 cls=av gpu=70000\n", &q) &&
              !sbct_parse("SBCT1 ts=1 cls=av rb=256\n", &q) && !sbct_parse("SBCT1 ts=1 cls=av mod=evil.dll\n", &q),
          "W522: unbekannter Schluessel, falscher Wert, doppelt, Pfad, fehlende Pflicht, Grossbuchstaben -> verworfen");
    n = sbct_json(js, sizeof js, &r, r.ts + 60u);
    CHECK(n > 0 && strcmp(js, ",\"cls\":\"av\",\"exc\":\"c0000005\",\"acc\":\"w\",\"mod\":\"sb_emu\",\"rva\":\"0012ab34\","
                              "\"bkt\":\"89abcdef\",\"ph\":\"match\",\"game\":\"loc\",\"rt\":\"5_15\",\"mem\":\"1_2\",\"rb\":65,"
                              "\"rs\":1") == 0 && !strstr(js, "1700000000"),
          "W522: JSON-Felder fuer den Bericht, Neustart-Merker innerhalb 2 min, ohne Zeitstempel");
    sbct_json(js, sizeof js, &r, r.ts + 121u);
    CHECK(!strstr(js, "\"rs\""), "W522: Neustart nach mehr als 2 min -> kein Merker");
    r.mod = SBCT_M_OTHER;
    sbct_json(js, sizeof js, &r, 0);
    CHECK(strstr(js, "\"mod\":\"other\"") && !strstr(js, "\"rva\""), "W522: Fremdmodul -> nur \"other\", keine RVA");
    CHECK(sbct_exc_cls(0xC0000005u) == SBCT_C_AV && sbct_exc_cls(0xC00000FDu) == SBCT_C_STACK &&
              sbct_exc_cls(0xC0000017u) == SBCT_C_OOM && sbct_exc_cls(0xC0000409u) == SBCT_C_ABORT &&
              sbct_exc_cls(0xC0000094u) == SBCT_C_OTHER, "W522: Ausnahmecode -> Klasse");
    CHECK(sbct_exit_cls(0, 0) == SBCT_C_NONE && sbct_exit_cls(0, 1) == SBCT_C_CLOSED && sbct_exit_cls(1, 0) == SBCT_C_KILLED &&
              sbct_exit_cls(16, 0) == SBCT_C_GPU_LOST && sbct_exit_cls(0xC0000005ul, 1) == SBCT_C_AV &&
              sbct_exit_cls(0xC00000FDul, 0) == SBCT_C_STACK && sbct_exit_cls(5, 1) == SBCT_C_NONE &&
              sbct_exit_cls(3, 0) == SBCT_C_ABORT && sbct_exit_cls(7, 0) == SBCT_C_OTHER,
          "W522: Exitcode -> Klasse (geordnet nichts, Laufmarke -> closed, 1 -> killed, 16 -> gpu_lost)");
    CHECK(sbct_mod_from_name("SB_EMU.DLL") == SBCT_M_SB_EMU && sbct_mod_from_name("nvwgf2um.dll") == SBCT_M_NVIDIA &&
              sbct_mod_from_name("atidxx32.dll") == SBCT_M_AMD && sbct_mod_from_name("igd10iumd32.dll") == SBCT_M_INTEL &&
              sbct_mod_from_name("d3dcompiler_47.dll") == SBCT_M_D3DCOMP && sbct_mod_from_name("KernelBase.dll") == SBCT_M_KERNEL &&
              sbct_mod_from_name("overlay_hook.dll") == SBCT_M_OTHER && sbct_mod_from_name("") == SBCT_M_OTHER,
          "W522: Modulname -> feste Kennung, Treiber nur Hersteller, Fremdmodul -> other");
    CHECK(fp && sbct_mod_at((uintptr_t)fp, &rva) == SBCT_M_NTDLL && rva == (unsigned)((uintptr_t)fp - (uintptr_t)nt),
          "W522: Adresse in ntdll -> Modul ntdll + RVA");
    CHECK(sbct_mod_at((uintptr_t)GetProcAddress(GetModuleHandleA("ws2_32.dll"), "socket"), &rva) == SBCT_M_OTHER && rva == 0,
          "W522: fremdes Modul -> other ohne RVA");
    CHECK(sbct_mod_at(0x24E1D3u, &rva) == SBCT_M_GAME && rva == 0x24E1D3u, "W522: Gastbereich -> game + Gast-EIP");
    CHECK(sbct_rt_class(30) == 1 && sbct_rt_class(299) == 2 && sbct_rt_class(900) == 4 && sbct_rt_class(7200) == 5 &&
              sbct_dxr_from_hr((long)0x887A0006ul) == SBCT_D_HUNG && sbct_dxr_from_hr(0) == SBCT_D_OK,
          "W522: Laufzeitklasse, DXGI-Grund");
    /* Launcher-Stufe in %TEMP% */
    GetTempPathA(sizeof tmp, tmp);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%ssb_w522_%lu", tmp, GetCurrentProcessId());
    CreateDirectoryA(dir, NULL);
    _snprintf_s(mk, sizeof mk, _TRUNCATE, "%s\\%s", dir, SBCT_MARK);
    sbct_path(cp, 700, dir, 1, SBCT_FILE);
    DeleteFileW(cp);
    DeleteFileA(mk);
    CHECK(sbct_launcher_note(dir, 0, SBCT_G_SB, 600) == 0 && sbct_read(cp, &q) == 0, "W522: geordnetes Ende -> keine Datei");
    k = sbct_launcher_note(dir, 1, SBCT_G_LOC, 1000);
    CHECK(k == 1 && sbct_read(cp, &q) == 1 && q.cls == SBCT_C_KILLED && q.game == SBCT_G_LOC && q.rt == 4 && !q.exc,
          "W522: Exit 1 ohne Datensatz -> killed (Spiel, Laufzeitklasse)");
    DeleteFileW(cp);
    nr_put(mk, "1\n");
    CHECK(sbct_launcher_note(dir, 0, SBCT_G_LOC, 10) == 1 && sbct_read(cp, &q) == 1 && q.cls == SBCT_C_CLOSED,
          "W522: Exit 0 mit liegender Laufmarke -> closed");
    DeleteFileA(mk);
    ct_mkrec(&r, SBCT_C_HANG);
    sbct_write(cp, &r);
    CHECK(sbct_launcher_note(dir, 1, SBCT_G_LOC, 10) == 2 && sbct_read(cp, &q) == 1 && q.cls == SBCT_C_HANG &&
              q.xc == SBCT_C_KILLED && q.rva == r.rva, "W522: Haenger, danach beendet -> Datensatz ergaenzt (xc killed)");
    ct_mkrec(&r, SBCT_C_AV);
    sbct_write(cp, &r);
    CHECK(sbct_launcher_note(dir, 1, SBCT_G_LOC, 10) == 0 && sbct_read(cp, &q) == 1 && memcmp(&q, &r, sizeof q) == 0,
          "W522: Absturz-Datensatz des Clients bleibt unveraendert (Exit 1 des Handlers)");
    CHECK(sbct_launcher_note(dir, 0xC0000005ul, SBCT_G_SB, 10) == 0, "W522: vorhandener Datensatz wird nicht ersetzt");
    DeleteFileW(cp);
    CHECK(sbct_launcher_note(dir, 0xC0000005ul, SBCT_G_SB, 10) == 1 && sbct_read(cp, &q) == 1 && q.cls == SBCT_C_AV &&
              q.exc == 0xC0000005u && q.mod == SBCT_M_NONE, "W522: Absturz ohne Datensatz -> Klasse aus dem Exitcode");
    nr_put(mk, "1\n");
    {
        char p8[MAX_PATH];
        _snprintf_s(p8, sizeof p8, _TRUNCATE, "%s\\%s", dir, SBCT_FILE);
        nr_put(p8, "SBCT1 ts=1 cls=av\nSBCT1 ts=2 cls=hang\n");
        CHECK(sbct_read(cp, &q) == -1, "W522: Datei mit zwei Zeilen -> verworfen");
        nr_put(p8, "C:\\Users\\x\\secret\n");
        CHECK(sbct_read(cp, &q) == -1, "W522: fremder Inhalt -> verworfen");
        DeleteFileA(p8);
    }
    DeleteFileA(mk);
    RemoveDirectoryA(dir);
}

static int w757_qok(const char *l)
{
    return sbct_qline_ok(l, strlen(l));
}

/* W757 REPORT-FLUSH: Instanz ohne Treffpunkt (LAN-Modus, System Link mit Bots) */
static loctun *nr_tun_lan(locnet *N, int consent, const char *dir)
{
    loctun_cfg c;
    if (!locnet_init(N, "127.0.0.59", 48100, "none", 10, lg)) return NULL;
    loctun_cfg_default(&c);
    c.port = 48191;
    c.proxy_base = 22600; /* W878: -26000 (dynamischer Bereich ab 49152) */
    c.lan = 1;
    c.lan_port = 48197;
    strcpy_s(c.lan_room, sizeof c.lan_room, "w757");
    c.lan_targets[0] = 0;
    strcpy_s(c.pilot, sizeof c.pilot, "Seeker");
    strcpy_s(c.netrep_dir, sizeof c.netrep_dir, dir);
    c.net_report = consent;
    c.gpu_vendor = 0x10DE;
    N->tun = loctun_start(&c, N, NULL, lg);
    return N->tun;
}

/* W757: LAN-Modus mit Absturz-Datensatz -> eingereiht (nicht mehr geloescht/liegen gelassen), offline bleibt die
 * Warteschlange, beim naechsten Kontakt (Online-Start bzw. Launcher) geht sie raus; ohne Zustimmung alles weg. */
static void t_netrep_lan(const char *dir, const char *qp, const char *mp, const char *cpa, const sbct_rec *cr)
{
    locnet N;
    loctun *t;
    char out[8192], line[1024], sp[MAX_PATH], b[1100];
    wchar_t cpw[700];
    int k;
    _snprintf_s(sp, sizeof sp, _TRUNCATE, "%s\\%s", dir, SBCT_SFILE);
    sbct_path(cpw, 700, dir, 0, SBCT_FILE);
    DeleteFileA(qp);
    /* gemeinsame Bausteine: Zeile ohne Datensatz, Formpruefung */
    k = sbct_report_line(b, (int)sizeof b, NULL, "0.9.1", 0x8086, 1, sbct_now());
    CHECK(k > 0 && strcmp(b, "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"crash\",\"ver\":\"0.9.1\",\"ed\":\"community\","
                             "\"gpu\":32902}}") == 0 && sbct_qline_ok(b, strlen(b)),
          "W757: crash-Zeile ohne Datensatz (gemeinsamer Bauer Client/Launcher), Form gueltig");
    k = sbct_report_line_nd(b, (int)sizeof b, NULL, "0.9.1", 0x8086, 0, sbct_now(), SBCT_ND_BAD);
    CHECK(k > 0 && strcmp(b, "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"crash\",\"ver\":\"0.9.1\",\"ed\":\"private\","
                             "\"gpu\":32902,\"nd\":\"bad\"}}") == 0 && sbct_qline_ok(b, strlen(b)),
          "W858: crash-Zeile ohne Datensatz mit Grund nd (bad)");
    {
        sbct_rec rr;
        memset(&rr, 0, sizeof rr);
        rr.ts = 1;
        rr.cls = SBCT_C_AV;
        k = sbct_report_line_nd(b, (int)sizeof b, &rr, "0.9.1", 0, 0, sbct_now(), SBCT_ND_MARK);
        CHECK(k > 0 && strstr(b, "\"cls\":\"av\"") && !strstr(b, "\"nd\""), "W858: mit Datensatz nie nd");
    }
    k = sbct_report_line(b, (int)sizeof b, NULL, "C:\\Users\\x", 0, 0, sbct_now());
    CHECK(k > 0 && !strstr(b, "ver") && !strstr(b, "Users"), "W757: Pfad statt Version -> Feld weggelassen");
    CHECK(!w757_qok("{\"t\":\"lobby_create\",\"r\":{\"v\":1,}") &&
              !w757_qok("{\"t\":\"net_report\",\"r\":{\"v\":1,\"x\":\"a\\b\"}}") &&
              !w757_qok("{\"t\":\"net_report\",\"r\":{\"v\":1,\"x\":\"\xc3\xa4\"}}") &&
              !w757_qok("{\"t\":\"net_report\",\"r\":{\"v\":1,\"x\":1") &&
              w757_qok("{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"crash\"}}"),
          "W757: fremde/kaputte Zeilen (anderer Typ, Backslash, Nicht-ASCII, offen) werden nicht geladen");
    /* 1. LAN + Zustimmung, Datensatz + Laufmarke des abgestuerzten Laufs -> eingereiht, Datensatz weg, neue Marke */
    sbct_write(cpw, cr);
    nr_put(mp, "1\n");
    t = nr_tun_lan(&N, 1, dir);
    k = t ? loctun_netrep_test(t, 6, 0, 0, 0, NULL, line, sizeof line) : -9;
    CHECK(k == 1 && strstr(line, "\"kind\":\"crash\"") && strstr(line, "\"cls\":\"av\"") && !nr_private(line),
          "W757: LAN-Modus - Absturz-Datensatz wird eingereiht (vorher geloescht)");
    CHECK(!nr_exists(cpa) && nr_exists(qp) && nr_exists(mp), "W757: LAN - Datensatz weg, Warteschlange als Datei, eigene Laufmarke");
    if (t) {
        loctun_netrep_test(t, 1, 1, 0, 0, NULL, out, sizeof out); /* Mission laeuft (Bots) */
        k = loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
        loctun_netrep_test(t, 1, 0, 0, 0, NULL, out, sizeof out);
        loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
        CHECK(k == 1 && !strstr(out, "net_report") && sbct_phase() == SBCT_P_MENU,
              "W757: LAN - keine Match-/Lobby-Berichte, kein Senden ohne Steuerkanal, Phase fuer den Datensatz");
        k = loctun_netrep_test(t, 7, 0, 0, 0, NULL, out, sizeof out);
        CHECK(k == 1 && nr_exists(qp) && !nr_exists(mp), "W757: LAN - geordnetes Ende: Warteschlange bleibt, Laufmarke weg");
    }
    locnet_shutdown(&N);
    /* 2. offline weiter im LAN: Warteschlange bleibt (kein doppelter crash) */
    t = nr_tun_lan(&N, 1, dir);
    k = t ? loctun_netrep_test(t, 6, 0, 0, 0, NULL, line, sizeof line) : -9;
    CHECK(k == 1 && strstr(line, "\"cls\":\"av\""), "W757: offline (LAN) - Warteschlange bleibt, kein zweiter crash");
    if (t) loctun_netrep_test(t, 7, 0, 0, 0, NULL, out, sizeof out);
    locnet_shutdown(&N);
    /* 3. naechster Kontakt (Online-Start mit Zustimmung): angemeldet + Dienst nimmt Berichte -> gesendet, Datei weg */
    t = nr_tun(&N, 1, dir);
    if (t) {
        loctun_netrep_test(t, 3, 1, 0, 0, NULL, out, sizeof out);
        k = loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
        CHECK(k == 0 && strstr(out, "\"kind\":\"crash\"") && strstr(out, "\"cls\":\"av\"") && !nr_exists(qp),
              "W757: im LAN eingereihter Absturz geht beim naechsten Kontakt raus, Warteschlange geloescht");
        loctun_netrep_test(t, 7, 0, 0, 0, NULL, out, sizeof out);
    } else {
        CHECK(0, "W757: Online-Instanz startet");
    }
    locnet_shutdown(&N);
    /* 4. ohne Zustimmung im LAN: Warteschlange, Versand-Ablage des Launchers, Datensatz und Laufmarke geloescht */
    nr_put(qp, "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"crash\"}}\n");
    nr_put(sp, "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"crash\"}}\n");
    nr_put(mp, "1\n");
    sbct_write(cpw, cr);
    t = nr_tun_lan(&N, 0, dir);
    CHECK(t && !nr_exists(qp) && !nr_exists(sp) && !nr_exists(mp) && !nr_exists(cpa),
          "W757: ohne Zustimmung (LAN) - Warteschlange, Versand-Ablage, Datensatz und Laufmarke geloescht");
    locnet_shutdown(&N);
    DeleteFileA(qp);
    DeleteFileA(sp);
    DeleteFileA(mp);
    DeleteFileA(cpa);
}

/* W768 PERF-REPORT: Leistungsberichte des vorigen Laufs gehen beim Anmelden raus - eigene Zustimmung (auch ohne
 * Netzbericht), Dienst meldet "perflog", nur im Menue (nicht in Lobby/Mission), einmal je Lauf, danach Datei weg. */
static loctun *pq_tun(locnet *N, int perf, int net, const char *dir)
{
    loctun_cfg c;
    if (!locnet_init(N, "127.0.0.59", 48100, "none", 10, lg)) return NULL;
    loctun_cfg_default(&c);
    c.port = 48191;
    c.proxy_base = 22600; /* W878: -26000 (dynamischer Bereich ab 49152) */
    c.lan = 1;
    c.lan_port = 48197;
    strcpy_s(c.lan_room, sizeof c.lan_room, "w768");
    c.lan_targets[0] = 0;
    strcpy_s(c.pilot, sizeof c.pilot, "Seeker");
    strcpy_s(c.netrep_dir, sizeof c.netrep_dir, dir);
    c.net_report = net;
    c.perf_report = perf;
    N->tun = loctun_start(&c, N, NULL, lg);
    return N->tun;
}

static void t_perfq(const char *dir)
{
    locnet N;
    loctun *t;
    sbpr_report r;
    char line[SBPR_QLINE], out[16384];
    int k;
    memset(&r, 0, sizeof r);
    strcpy_s(r.id, sizeof r.id, "1234abcd");
    r.game = SBPR_G_LOC;
    r.dur = 60;
    sbpr_q_forget(dir, 0);
    k = sbpr_line(line, (int)sizeof line, &r);
    CHECK(k > 0 && sbpr_q_push(dir, 0, SBPR_QFILE, line) && sbpr_q_push(dir, 0, SBPR_QFILE, line),
          "W768: zwei Leistungsberichte des vorigen Laufs liegen");
    /* Zustimmung nur fuer den Leistungsbericht (Netzbericht aus) */
    t = pq_tun(&N, 1, 0, dir);
    if (t) {
        loctun_perfq_test(t, 1, 0, out, sizeof out); /* Dienst ohne perflog (aelter) */
        k = loctun_perfq_test(t, 2, 0, out, sizeof out);
        CHECK(k == 0 && !strstr(out, "perf_report") && sbpr_q_count(dir, 0, SBPR_QFILE) == 2,
              "W768: Dienst ohne perflog - nichts gesendet, Warteschlange bleibt");
        loctun_perfq_test(t, 1, 1, out, sizeof out);
        loctun_perfq_test(t, 3, 1, out, sizeof out); /* in einer Lobby */
        k = loctun_perfq_test(t, 2, 0, out, sizeof out);
        CHECK(k == 0 && !strstr(out, "perf_report"), "W768: in einer Lobby - nichts gesendet");
        loctun_perfq_test(t, 3, 0, out, sizeof out);
        k = loctun_perfq_test(t, 2, 1, out, sizeof out); /* Mission laeuft */
        CHECK(k == 0 && !strstr(out, "perf_report"), "W768: waehrend einer Mission - nichts gesendet");
        k = loctun_perfq_test(t, 2, 0, out, sizeof out);
        CHECK(k == 2 && strstr(out, "{\"t\":\"perf_report\",\"r\":{\"v\":1,\"id\":\"1234abcd\"") &&
                  sbpr_q_count(dir, 0, SBPR_QFILE) == 0,
              "W768: im Menue angemeldet - beide gesendet (perf_report), Datei weg");
        sbpr_q_push(dir, 0, SBPR_QFILE, line);
        k = loctun_perfq_test(t, 2, 0, out, sizeof out);
        CHECK(k == 0 && sbpr_q_count(dir, 0, SBPR_QFILE) == 1, "W768: einmal je Lauf (neue Zeile wartet auf den naechsten)");
    } else {
        CHECK(0, "W768: Instanz startet");
    }
    locnet_shutdown(&N);
    /* ohne Zustimmung: nichts gesendet (Loeschen macht der Sammler beim Start, sb_perfrep.c) */
    t = pq_tun(&N, 0, 1, dir);
    if (t) {
        loctun_perfq_test(t, 1, 1, out, sizeof out);
        loctun_perfq_test(t, 4, 0, out, sizeof out);
        k = loctun_perfq_test(t, 2, 0, out, sizeof out);
        CHECK(k == 0 && !strstr(out, "perf_report"), "W768: ohne Zustimmung (nur Netzbericht) - kein Leistungsbericht gesendet");
    }
    locnet_shutdown(&N);
    sbpr_q_forget(dir, 0);
}

static void t_netrep(void)
{
    locnet N;
    loctun *t;
    char tmp[MAX_PATH], dir[MAX_PATH], qp[MAX_PATH], mp[MAX_PATH], out[8192], line[1024];
    int k;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL);
    GetTempPathA(sizeof tmp, tmp);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%ssb_w496_%lu", tmp, GetCurrentProcessId());
    CreateDirectoryA(dir, NULL);
    _snprintf_s(qp, sizeof qp, _TRUNCATE, "%s\\net_report_q.txt", dir);
    _snprintf_s(mp, sizeof mp, _TRUNCATE, "%s\\net_report_run.txt", dir);
    /* 1. ohne Zustimmung: alte Warteschlange und Laufmarke weg, kein Zustand, keine Zeile */
    nr_put(qp, "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"lobby\"}}\n");
    nr_put(mp, "1\n");
    t = nr_tun(&N, 0, dir);
    CHECK(t && loctun_netrep_test(t, 3, 1, 0, 0, NULL, out, sizeof out) == -1, "W496: ohne Zustimmung kein Netzbericht");
    CHECK(!nr_exists(qp) && !nr_exists(mp), "W496: ohne Zustimmung alte Warteschlange und Laufmarke geloescht");
    if (t) {
        loctun_test_line(t, 7, "{\"t\":\"lobby_closed\",\"lobby_id\":3,\"reason\":\"host_left\"}", out, sizeof out);
        CHECK(!strstr(out, "net_report"), "W496: ohne Zustimmung keine Zeile net_report");
    }
    locnet_shutdown(&N);
    /* 2. Zustimmung, voriger Lauf ohne geordnetes Ende (Laufmarke liegt noch) -> nur der Code "crash" */
    nr_put(mp, "1\n");
    t = nr_tun(&N, 1, dir);
    if (!t) {
        CHECK(0, "W496: Instanz mit Zustimmung startet");
        locnet_shutdown(&N);
        return;
    }
    k = loctun_netrep_test(t, 6, 0, 0, 0, NULL, line, sizeof line);
    CHECK(k == 1 && strstr(line, "\"kind\":\"crash\"") && strstr(line, "\"gpu\":4318") && !strstr(line, "\"peers\"") &&
              !nr_private(line), "W496: Laufmarke vom vorigen Lauf -> Bericht crash (nur Code, Version, GPU-ID)");
    CHECK(k == 1 && strstr(line, "\"nd\":\"mark\"") && !strstr(line, "\"cls\""),
          "W858: nur Laufmarke -> Grund nd=mark im Bericht");
    CHECK(nr_exists(mp) && nr_exists(qp), "W496: neue Laufmarke, Warteschlange als Datei");
    loctun_netrep_test(t, 3, 0, 0, 0, NULL, out, sizeof out); /* welcome ohne netlog */
    k = loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    CHECK(k == 1 && !strstr(out, "net_report"), "W496: Dienst ohne netlog -> nichts gesendet, Bericht bleibt");
    loctun_netrep_test(t, 3, 1, 0, 0, NULL, out, sizeof out); /* zweites welcome, Dienst mit netlog (Neuverbindung 1) */
    k = loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    CHECK(k == 0 && strstr(out, "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"crash\"") && !nr_exists(qp),
          "W496: Dienst mit netlog -> gesendet, Warteschlange und Datei geloescht");
    /* Lobby + Match (Spielzustand per Test); W887: ohne Rollback keine Felder rbs/desync/nm, ls in jedem Match */
    loctun_netrep_test(t, 5, 1, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 1, 1, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 1, 1, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 8, 0, 2, 0, NULL, out, sizeof out); /* W519: im Match 2 Luecken < 5 s, 1 Luecke 15-30 s */
    loctun_netrep_test(t, 8, 2, 1, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 9, 1, 1, 0, NULL, out, sizeof out); /* ... davon 1 gehalten und fortgesetzt */
    loctun_netrep_test(t, 24, 0, 2, 0, NULL, out, sizeof out); /* W707: 2 Luecken in der Mission (< 5 s) ... */
    loctun_netrep_test(t, 24, 4, 1, 0, NULL, out, sizeof out); /* ... eine davon mit stiller Leitung */
    loctun_netrep_test(t, 24, 1, 1, 0, NULL, out, sizeof out); /* ... und eine ueber den Missionsbeginn (Laden) */
    loctun_netrep_test(t, 25, 2, 7, 3, NULL, out, sizeof out); /* W707: Leitung 2 Aussetzer, 7 s schlecht, 3 s unruhig */
    loctun_netrep_test(t, 2, 30000, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 1, 0, 0, 0, NULL, out, sizeof out);
    k = loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    CHECK(k == 0 && strstr(out, "\"kind\":\"match\"") && !strstr(out, "\"end\":\"desync\"") && !strstr(out, "\"rbs\"") &&
              !strstr(out, "\"desync\"") && !strstr(out, "\"nm\"") && strstr(out, "\"ls\":[0,0,0,0,0]") &&
              strstr(out, "\"recon\":1") && strstr(out, "\"dur\":3") && strstr(out, "\"path\":\"none\"") && !nr_private(out),
          "W496/W887: Match-Bericht (Neuverbindungen, Lockstep-Feld ls; ohne rbs/desync/nm) ohne Namen/Adressen");
    CHECK(strstr(out, "\"sgh\":[2,0,1,0,0],\"sh\":1,\"sho\":1,\"shc\":0") != NULL,
          "W519: Match-Bericht mit Luecken nach Laenge und gehaltenen Stillstaenden (Differenz seit Matchbeginn)");
    CHECK(strstr(out, "\"sgp\":[2,1,0,0,1,0],\"sgm\":[2,0,0,0,0]") != NULL && strstr(out, "\"lq\":[2,2,7,3]") != NULL &&
              !nr_private(out) && strlen(out) < 1000,
          "W707: Match-Bericht mit Luecken nach Phase/Ursache, Mission-Luecken nach Laenge und Leitung (Zahlen)");
    CHECK(strstr(out, "\"psw\":0") && strstr(out, "\"d6\":0") && strstr(out, "\"plb\":0") && strstr(out, "\"plh\":0") &&
              strstr(out, "\"plc\":0"),
          "W521: Match-Bericht traegt Wegwechsel, IPv6-Wege und Trennungsgruende (Zahlen)");
    loctun_netrep_test(t, 8, 4, 1, 0, NULL, out, sizeof out); /* W519: nach dem Match noch eine Luecke >= 60 s (Lobby) */
    loctun_netrep_test(t, 9, 1, 0, 1, NULL, out, sizeof out);
    loctun_netrep_test(t, 24, 2, 1, 0, NULL, out, sizeof out); /* W707: ... ausserhalb der Mission */
    /* W521 (#118): Host schliesst die Lobby im Match -> "host_left" statt "peer_lost" (vorher gewann peer_lost) */
    loctun_netrep_test(t, 1, 1, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 22, 0, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 21, 2, 1, 1, NULL, out, sizeof out);
    loctun_netrep_test(t, 1, 0, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    CHECK(strstr(out, "\"kind\":\"match\"") && strstr(out, "\"end\":\"host_left\"") && strstr(out, "\"plh\":1"),
          "W521: Lobby-Ende durch den Host im Match -> end host_left, plh 1");
    /* Mitspieler beendet sein Spiel (BYE): bleibt peer_lost (Rueckwaerts-Vergleich), plb zeigt den Grund */
    loctun_netrep_test(t, 1, 1, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 21, 1, 1, 1, NULL, out, sizeof out);
    loctun_netrep_test(t, 1, 0, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    CHECK(strstr(out, "\"end\":\"peer_lost\"") && strstr(out, "\"plb\":1") && strstr(out, "\"plh\":0"),
          "W521: BYE eines Mitspielers -> peer_lost mit plb 1");
    /* W577 NET-JITTER: Lockstep-Match - Aufhol-Phasen, Sekunden im Aufholen, Pufferwechsel, Beinahe-Rauswuerfe als
     * Differenz seit Matchbeginn (Stand vorher zaehlt nicht), nur Zahlen */
    loctun_netrep_test(t, 23, 0, 4, 100, "up", out, sizeof out);
    loctun_netrep_test(t, 1, 1, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 23, 0, 2, 50, "up", out, sizeof out);
    loctun_netrep_test(t, 23, 0, 0, 0, "dn", out, sizeof out);
    loctun_netrep_test(t, 23, 0, 0, 0, "near", out, sizeof out);
    loctun_netrep_test(t, 1, 0, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    CHECK(strstr(out, "\"ls\":[2,3,1,1,1]") && !strstr(out, "\"nm\"") && !nr_private(out),
          "W577: Match-Bericht mit Lockstep-Feld ls (Differenz seit Matchbeginn)");
    loctun_netrep_test(t, 5, 0, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    CHECK(strstr(out, "\"kind\":\"lobby\"") && strstr(out, "\"end\":\"left\"") && !nr_private(out),
          "W496: Lobby verlassen -> Lobby-Bericht");
    CHECK(strstr(out, "\"sgh\":[2,0,1,0,1],\"sh\":2,\"sho\":1,\"shc\":1") != NULL,
          "W519: Lobby-Bericht zaehlt Luecken seit Lobbybeginn (Match eingeschlossen)");
    CHECK(strstr(out, "\"sgp\":[2,1,1,0,1,0],\"sgm\":[2,0,0,0,0]") != NULL && !strstr(out, "\"lq\":"),
          "W707: Lobby-Bericht mit Luecken nach Phase seit Lobbybeginn, Leitung nur im Match-Bericht");
    /* Trennung -> Bericht disconnect in der Warteschlange (offline), beim naechsten welcome gesendet */
    loctun_netrep_test(t, 4, 0, 0, 0, "timeout", out, sizeof out);
    k = loctun_netrep_test(t, 6, 0, 0, 0, NULL, line, sizeof line);
    CHECK(k == 1 && strstr(line, "\"kind\":\"disconnect\"") && strstr(line, "\"why\":\"timeout\"") && nr_exists(qp),
          "W496: Trennung -> Bericht disconnect (why timeout) in der Warteschlange");
    loctun_netrep_test(t, 3, 1, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    CHECK(strstr(out, "\"kind\":\"disconnect\"") && !nr_exists(qp), "W496: nach der Neuanmeldung gesendet");
    /* geordnetes Ende waehrend eines Matches -> "quit" in der Datei, Laufmarke weg */
    loctun_netrep_test(t, 5, 1, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 1, 1, 0, 0, NULL, out, sizeof out);
    loctun_netrep_test(t, 2, 1500, 0, 0, NULL, out, sizeof out);
    k = loctun_netrep_test(t, 7, 0, 0, 0, NULL, out, sizeof out);
    CHECK(k == 1 && nr_exists(qp) && !nr_exists(mp), "W496: Prozessende im Match -> Bericht in der Datei, Laufmarke weg");
    locnet_shutdown(&N);
    /* 3. Neustart: Bericht aus der Datei, keine "crash"-Meldung (geordnetes Ende) */
    t = nr_tun(&N, 1, dir);
    k = t ? loctun_netrep_test(t, 6, 0, 0, 0, NULL, line, sizeof line) : -9;
    CHECK(k == 1 && strstr(line, "\"end\":\"quit\"") && !strstr(line, "crash"),
          "W496: Neustart laedt die Warteschlange, kein crash nach geordnetem Ende");
    locnet_shutdown(&N);
    /* 4. Zustimmung zurueckgezogen -> Warteschlange geloescht */
    t = nr_tun(&N, 0, dir);
    CHECK(t && !nr_exists(qp) && !nr_exists(mp), "W496: Zustimmung zurueckgezogen -> Warteschlange geloescht");
    locnet_shutdown(&N);
    { /* W522: Absturz-Datensatz des vorigen Laufs -> Bericht "crash" mit Klasse und Ort, Datei weg */
        char cpa[MAX_PATH];
        sbct_rec cr;
        wchar_t cpw[700];
        _snprintf_s(cpa, sizeof cpa, _TRUNCATE, "%s\\%s", dir, SBCT_FILE);
        sbct_path(cpw, 700, dir, 0, SBCT_FILE);
        ct_mkrec(&cr, SBCT_C_AV);
        cr.ts = sbct_now() - 30u;
        sbct_write(cpw, &cr);
        nr_put(mp, "1\n");
        t = nr_tun(&N, 1, dir);
        k = t ? loctun_netrep_test(t, 6, 0, 0, 0, NULL, line, sizeof line) : -9;
        CHECK(k == 1 && strstr(line, "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"crash\",\"ver\":\"0.6.3\",\"ed\":\"private\","
                                     "\"gpu\":4098,\"cls\":\"av\",\"exc\":\"c0000005\",\"acc\":\"w\",\"mod\":\"sb_emu\","
                                     "\"rva\":\"0012ab34\",\"bkt\":\"89abcdef\",\"ph\":\"match\",\"game\":\"loc\",\"rt\":\"5_15\","
                                     "\"mem\":\"1_2\",\"rb\":65,\"rs\":1}}") == line && !nr_private(line),
              "W522: Datensatz -> Bericht crash (Version/GPU des abgestuerzten Laufs, Klasse, Ort, Neustart-Merker)");
        CHECK(!nr_exists(cpa) && nr_exists(qp), "W522: Datensatz nach dem Einreihen geloescht, Bericht in der Warteschlange");
        if (t) loctun_netrep_test(t, 7, 0, 0, 0, NULL, out, sizeof out);
        locnet_shutdown(&N);
        /* kaputter Datensatz -> verworfen, nur der Code wie bisher (Laufmarke) */
        DeleteFileA(qp);
        nr_put(cpa, "SBCT1 ts=1 cls=av path=C:\\x\n");
        nr_put(mp, "1\n");
        t = nr_tun(&N, 1, dir);
        k = t ? loctun_netrep_test(t, 6, 0, 0, 0, NULL, line, sizeof line) : -9;
        CHECK(k == 1 && strstr(line, "\"kind\":\"crash\"") && !strstr(line, "\"cls\"") && !strstr(line, "C:") && !nr_exists(cpa),
              "W522: kaputter Datensatz verworfen und geloescht, nur der Code crash");
        locnet_shutdown(&N);
        /* W858: leerer Datensatz (Abbruch zwischen Anlegen und Schreiben, alte sbct_write) -> Grund nd=bad, auch ohne
         * Laufmarke (vorher: ohne Marke still verworfen, mit Marke Bericht ohne Grund) */
        DeleteFileA(qp);
        DeleteFileA(mp);
        nr_put(cpa, "");
        t = nr_tun(&N, 1, dir);
        k = t ? loctun_netrep_test(t, 6, 0, 0, 0, NULL, line, sizeof line) : -9;
        CHECK(k == 1 && strstr(line, "\"nd\":\"bad\"") && !strstr(line, "\"cls\"") && !nr_exists(cpa),
              "W858: leerer Datensatz -> Bericht crash mit nd=bad, Datei geloescht");
        locnet_shutdown(&N);
        /* W858: atomares Schreiben - Zwischendatei weg, Datensatz gueltig, Ueberschreiben eines liegenden Datensatzes */
        {
            sbct_rec q2;
            char tpa[MAX_PATH];
            _snprintf_s(tpa, sizeof tpa, _TRUNCATE, "%s.tmp", cpa);
            CHECK(sbct_write(cpw, &cr) == 1 && sbct_read(cpw, &q2) == 1 && q2.cls == cr.cls && !nr_exists(tpa),
                  "W858: sbct_write atomar (gueltig, keine Zwischendatei)");
            int ph0 = cr.ph;
            cr.ph = SBCT_P_LOBBY;
            CHECK(sbct_write(cpw, &cr) == 1 && sbct_read(cpw, &q2) == 1 && q2.ph == SBCT_P_LOBBY && !nr_exists(tpa),
                  "W858: liegender Datensatz wird ersetzt (Umbenennen ueber das Ziel)");
            cr.ph = ph0;
            DeleteFileA(cpa);
        }
        /* ohne Zustimmung -> Datensatz geloescht, nichts gesendet */
        sbct_write(cpw, &cr);
        t = nr_tun(&N, 0, dir);
        CHECK(t && !nr_exists(cpa) && !nr_exists(qp), "W522: ohne Zustimmung Absturz-Datensatz geloescht");
        locnet_shutdown(&N);
        t_netrep_lan(dir, qp, mp, cpa, &cr); /* W757 REPORT-FLUSH */
        t_perfq(dir); /* W768 PERF-REPORT */
    }
    RemoveDirectoryA(dir);
}

/* W726 NET-INDICATOR: Regeln des Netz-Hinweises (Schwellen, Hysterese, Mindestdauer, Zuordnung, Ausblenden) */
typedef struct {
    int seen, kind, who, value, max_lines;
    uint32_t id;
    float alpha_min;
} w726_obs;

static void w726_peer(lnw_peer_in *p, uint32_t id, int rtt, int loss_pm, int rx_age)
{
    memset(p, 0, sizeof *p);
    p->id = id;
    p->up = 1;
    p->rtt_ms = rtt;
    p->jit_ms = 5;
    p->loss_pm = loss_pm;
    p->rx_age_ms = rx_age;
}

/* Zeitraum [t0, t1) in Schritten von 250 ms abtasten; erste Meldung (Art/wer/id/Wert) und groesste Zeilenzahl merken */
static void w726_run(lnw_state *st, lnw_in *in, unsigned t0, unsigned t1, w726_obs *o)
{
    unsigned t;
    lnw_msg m[LNW_LINES];
    memset(o, 0, sizeof *o);
    o->alpha_min = 2.0f;
    for (t = t0; t < t1; t += 250) {
        int n, j;
        in->now_ms = t;
        n = lnw_step(st, in, m, LNW_LINES);
        if (n > o->max_lines) o->max_lines = n;
        for (j = 0; j < n; j++)
            if (m[j].alpha < o->alpha_min) o->alpha_min = m[j].alpha;
        if (n > 0 && !o->seen) {
            o->seen = 1;
            o->kind = m[0].kind;
            o->who = m[0].who;
            o->id = m[0].id;
            o->value = m[0].value;
        }
    }
}

static int w726_now(lnw_state *st, lnw_in *in, unsigned t, lnw_msg *m)
{
    in->now_ms = t;
    return lnw_step(st, in, m, LNW_LINES);
}

static void w726_netwarn_unit_tests(void)
{
    lnw_state st;
    lnw_in in;
    lnw_msg m[LNW_LINES];
    w726_obs o;
    int n, k, i;
    unsigned t;
    const uint32_t A = 0x0A00007Fu, B = 0x0B00007Fu, C = 0x0C00007Fu, D = 0x0D00007Fu, E = 0x0E00007Fu;

    /* 1. Gegenprobe: gute Leitung (2 Mitspieler, 80/120 ms, kein Verlust, Pakete alle 50 ms) - nie sichtbar */
    lnw_reset(&st);
    memset(&in, 0, sizeof in);
    in.npeer = 2;
    in.in_match = 1;
    w726_peer(&in.p[0], A, 80, 0, 50);
    w726_peer(&in.p[1], B, 120, 3, 60);
    w726_run(&st, &in, 1000, 121000, &o);
    CHECK(!o.seen, "W726: gute Leitung 2 min - kein Hinweis");
    /* auch 280 ms (weltweit gut spielbar) und 1-2 % Verlust bleiben unsichtbar */
    in.p[0].rtt_ms = 280;
    in.p[1].loss_pm = 15;
    w726_run(&st, &in, 121000, 241000, &o);
    CHECK(!o.seen, "W726: 280 ms und 1,5 % Verlust - kein Hinweis (Ping erst ab 300 ms)");

    /* 2. hoher Ping: ab 300 ms erst nach 5 s, einmal 6 s, dann trotz 320 ms nie wieder; nur ein Mitspieler = neutral */
    lnw_reset(&st);
    memset(&in, 0, sizeof in);
    in.npeer = 1;
    w726_peer(&in.p[0], A, 320, 0, 50);
    w726_run(&st, &in, 1000, 5750, &o);
    CHECK(!o.seen, "W726 Ping: unter 5 s am Stueck unsichtbar");
    w726_run(&st, &in, 6000, 6500, &o);
    CHECKF(o.seen && o.kind == LNW_K_PING && o.who == LNW_WHO_ANON && o.value == 320,
           "W726 Ping: nach 5 s sichtbar, neutral (ein Mitspieler: Seite nicht belegbar), 320 ms (seen %d kind %d who %d v %d)",
           o.seen, o.kind, o.who, o.value);
    n = w726_now(&st, &in, 11500, m);
    CHECK(n == 1 && m[0].alpha > 0.99f, "W726 Ping: nach 5,5 s noch voll sichtbar");
    w726_run(&st, &in, 11750, 13500, &o);
    w726_run(&st, &in, 13500, 200000, &o);
    CHECK(!o.seen, "W726 Ping: nach einmal ~6 s weg und bleibt weg (kein erneutes Einblenden bei anhaltend 320 ms)");
    /* kurz unter 270 und wieder hoch: Pause 3 min - kein erneutes Einblenden im Sekundentakt */
    in.p[0].rtt_ms = 200;
    w726_run(&st, &in, 200000, 204000, &o);
    in.p[0].rtt_ms = 330;
    w726_run(&st, &in, 204000, 260000, &o);
    CHECK(!o.seen, "W726 Ping: erneut hoch binnen 3 min - kein zweites Einblenden");
    in.p[0].rtt_ms = 200;
    w726_run(&st, &in, 260000, 390000, &o);
    in.p[0].rtt_ms = 330;
    w726_run(&st, &in, 390000, 400000, &o);
    CHECK(o.seen && o.kind == LNW_K_PING && o.value == 330, "W726 Ping: nach der Pause wieder einmal sichtbar");
    /* Schwanken um 300 (290/310 je Sekunde) - nie 5 s am Stueck -> nie sichtbar */
    lnw_reset(&st);
    for (t = 1000; t < 60000; t += 250) {
        in.p[0].rtt_ms = ((t / 1000) & 1) ? 310 : 290;
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
        if (n) break;
    }
    CHECK(t >= 60000, "W726 Ping: Schwanken um 300 ms - kein Flackern");
    /* zwei Mitspieler: nur A hoch -> A mit Namen; beide hoch -> eigene Verbindung */
    lnw_reset(&st);
    memset(&in, 0, sizeof in);
    in.npeer = 2;
    w726_peer(&in.p[0], A, 340, 0, 50);
    w726_peer(&in.p[1], B, 90, 0, 50);
    w726_run(&st, &in, 1000, 7000, &o);
    CHECK(o.seen && o.kind == LNW_K_PING && o.who == LNW_WHO_PEER && o.id == A, "W726 Ping: nur A hoch -> A mit Namen");
    lnw_reset(&st);
    in.p[1].rtt_ms = 310;
    w726_run(&st, &in, 1000, 7000, &o);
    CHECK(o.seen && o.kind == LNW_K_PING && o.who == LNW_WHO_SELF && o.value == 340,
          "W726 Ping: alle Mitspieler hoch -> eigene Verbindung (hoechster Wert)");

    /* 3. Paketverlust: 8 % unter 3 s unsichtbar, danach mit Namen einmal 8 s (das Spiel laeuft meist weiter - bremst es,
     *    meldet das "slowing"); Hysterese 2..5 %, danach 2 min Pause */
    lnw_reset(&st);
    memset(&in, 0, sizeof in);
    in.npeer = 2;
    w726_peer(&in.p[0], A, 90, 80, 50);
    w726_peer(&in.p[1], B, 90, 0, 50);
    w726_run(&st, &in, 1000, 3750, &o);
    CHECK(!o.seen, "W726 Verlust: unter 3 s unsichtbar");
    w726_run(&st, &in, 4000, 4500, &o);
    CHECKF(o.seen && o.kind == LNW_K_LOSS && o.who == LNW_WHO_PEER && o.id == A && o.value == 8,
           "W726 Verlust: ab 3 s 'A: packet loss (8 %%)' (kind %d who %d v %d)", o.kind, o.who, o.value);
    n = w726_now(&st, &in, 11500, m);
    CHECK(n == 1 && m[0].kind == LNW_K_LOSS && m[0].alpha > 0.99f, "W726 Verlust: nach 7,5 s noch voll sichtbar");
    w726_run(&st, &in, 11750, 13500, &o);
    in.p[0].loss_pm = 30; /* zwischen den Schwellen: Lage haelt, keine neue Einblendung */
    w726_run(&st, &in, 13500, 40000, &o);
    CHECK(!o.seen, "W726 Verlust: einmal ~8 s, danach weg trotz anhaltendem Verlust (Hysterese haelt die Lage)");
    in.p[0].loss_pm = 5; /* Lage endet nach 5 s, 2 min Pause */
    w726_run(&st, &in, 40000, 50000, &o);
    in.p[0].loss_pm = 80;
    w726_run(&st, &in, 50000, 150000, &o);
    CHECK(!o.seen, "W726 Verlust: erneut binnen 2 min - kein zweites Einblenden");
    in.p[0].loss_pm = 5;
    w726_run(&st, &in, 150000, 300000, &o);
    in.p[0].loss_pm = 80;
    w726_run(&st, &in, 300000, 305000, &o);
    CHECK(o.seen && o.kind == LNW_K_LOSS, "W726 Verlust: nach der Pause wieder einmal sichtbar");
    /* flackernder Verlust (6 % / 0 % je Sekunde) - nie sichtbar */
    lnw_reset(&st);
    for (t = 1000; t < 60000; t += 250) {
        in.p[0].loss_pm = ((t / 1000) & 1) ? 60 : 0;
        in.now_ms = t;
        if (lnw_step(&st, &in, m, LNW_LINES)) break;
    }
    CHECK(t >= 60000, "W726 Verlust: kurz an/aus - kein Flackern");

    /* 4. Unruhe: ein Aussetzer 1,5 s unsichtbar; zwei binnen 20 s bzw. einer >= 2 s -> unruhig */
    lnw_reset(&st);
    memset(&in, 0, sizeof in);
    in.npeer = 2;
    w726_peer(&in.p[0], A, 90, 0, 50);
    w726_peer(&in.p[1], B, 90, 0, 50);
    for (t = 1000; t < 40000; t += 250) {
        in.p[0].rx_age_ms = (t >= 10000 && t < 11500) ? (int)(t - 10000) : 50;
        in.now_ms = t;
        if (lnw_step(&st, &in, m, LNW_LINES)) break;
    }
    CHECK(t >= 40000, "W726 Unruhe: ein Aussetzer 1,5 s - unsichtbar (kurzer Ruckler)");
    for (k = 0, t = 40000; t < 52000; t += 250) {
        in.p[0].rx_age_ms = ((t >= 41000 && t < 42250) || (t >= 48000 && t < 49250)) ? (int)(t - (t < 45000 ? 41000 : 48000)) : 50;
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
        if (n && !k) k = (int)t;
    }
    CHECKF(k >= 49250 && k < 50000 && n == 1 && m[0].kind == LNW_K_UNSTABLE && m[0].who == LNW_WHO_PEER && m[0].id == A,
           "W726 Unruhe: zweiter Aussetzer binnen 20 s -> 'A: connection unstable' (ab %d)", k);
    in.p[0].rx_age_ms = 50;
    w726_run(&st, &in, 52000, 58000, &o);
    CHECK(o.seen, "W726 Unruhe: haelt 10 s nach dem letzten Aussetzer");
    w726_run(&st, &in, 58000, 61000, &o);
    w726_run(&st, &in, 61000, 70000, &o);
    CHECK(!o.seen, "W726 Unruhe: danach weg");
    lnw_reset(&st);
    for (k = 0, t = 1000; t < 10000; t += 250) {
        in.p[1].rx_age_ms = (t >= 3000 && t < 5500) ? (int)(t - 3000) : 50;
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
        if (n && !k) k = (int)t;
    }
    CHECK(k == 5500 && m[0].kind == LNW_K_UNSTABLE && m[0].id == B, "W726 Unruhe: ein Aussetzer 2,5 s reicht (B)");

    /* 5. bremst das Match: Wartezeit auf A in 3 von 5 Sekunden -> A; einzelner Ruckler unsichtbar; ausserhalb des
     *    Matches nie; Wartezeit auf alle -> eigene Seite; ein Mitspieler -> mit Namen (seine Eingaben fehlen) */
    lnw_reset(&st);
    memset(&in, 0, sizeof in);
    in.npeer = 2;
    in.in_match = 1;
    w726_peer(&in.p[0], A, 90, 0, 50);
    w726_peer(&in.p[1], B, 90, 0, 50);
    for (t = 1000; t < 30000; t += 250) {
        if (t == 10000) in.p[0].slow_ms += 800; /* ein Ruckler 0,8 s */
        in.now_ms = t;
        if (lnw_step(&st, &in, m, LNW_LINES)) break;
    }
    CHECK(t >= 30000, "W726 Bremse: ein einzelner Ruckler (0,8 s) - unsichtbar");
    for (k = 0, t = 30000; t < 40000; t += 250) {
        in.p[0].slow_ms += 40; /* 160 ms Wartezeit je Sekunde */
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
        if (n && !k) k = (int)t;
    }
    CHECKF(k >= 32000 && k <= 34000 && n == 1 && m[0].kind == LNW_K_SLOW && m[0].who == LNW_WHO_PEER && m[0].id == A,
           "W726 Bremse: ~160 ms/s Wartezeit auf A -> 'A: slowing the match' nach ~3 s (ab %d)", k);
    w726_run(&st, &in, 40000, 45000, &o);
    CHECK(o.seen && o.kind == LNW_K_SLOW, "W726 Bremse: haelt nach dem Ende noch bis 5 s ohne Wartezeit");
    w726_run(&st, &in, 45000, 48000, &o);
    w726_run(&st, &in, 48000, 52000, &o);
    CHECK(!o.seen, "W726 Bremse: danach weg");
    in.in_match = 0;
    for (t = 52000; t < 70000; t += 250) {
        in.p[0].slow_ms += 60;
        in.now_ms = t;
        if (lnw_step(&st, &in, m, LNW_LINES)) break;
    }
    CHECK(t >= 70000, "W726 Bremse: ausserhalb des Matches nie");
    in.in_match = 1;
    lnw_reset(&st);
    for (t = 1000; t < 8000; t += 250) {
        in.self_slow_ms += 50;
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
    }
    CHECK(n == 1 && m[0].kind == LNW_K_SLOW && m[0].who == LNW_WHO_SELF, "W726 Bremse: Eingaben aller fehlen -> eigene Seite");
    lnw_reset(&st);
    in.npeer = 1;
    for (t = 1000; t < 8000; t += 250) {
        in.p[0].slow_ms += 50;
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
    }
    CHECK(n == 1 && m[0].kind == LNW_K_SLOW && m[0].who == LNW_WHO_PEER && m[0].id == A,
          "W726 Bremse: ein Mitspieler, Leitung lief - mit Namen (seine Eingaben kamen spaet, belegt)");
    lnw_reset(&st);
    for (t = 1000; t < 8000; t += 250) {
        in.p[0].slow_ms += 50;
        if ((t % 1000) == 0) in.p[0].rx_gaps++; /* Leitung in jeder Sekunde kurz still */
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
    }
    CHECK(n == 1 && m[0].kind == LNW_K_SLOW && m[0].who == LNW_WHO_ANON,
          "W726 Bremse: ein Mitspieler, Leitung still - neutral (eigene oder seine Seite nicht belegbar)");
    for (k = 0; t < 14000; t += 250) { /* Labor T6: Nachlauf ohne Luecken - dieselbe Episode bleibt neutral */
        in.p[0].slow_ms += 30;
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
        for (i = 0; i < n; i++) k |= m[i].kind == LNW_K_SLOW && m[i].who == LNW_WHO_PEER;
    }
    CHECK(!k, "W726 Bremse: Episode mit stiller Leitung bleibt bis zu ihrem Ende neutral (kein Wechsel auf einen Namen)");
    in.npeer = 2;
    lnw_reset(&st);
    for (t = 1000; t < 8000; t += 250) {
        in.p[0].slow_ms += 50;
        if ((t % 1000) == 0) in.p[0].rx_gaps++;
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
    }
    CHECK(n == 1 && m[0].kind == LNW_K_SLOW && m[0].who == LNW_WHO_PEER && m[0].id == A,
          "W726 Bremse: zwei Mitspieler, nur A still - A mit Namen (B lief, eigene Seite ok)");
    /* Labor S5: Leitung von A je Sekunde 350 ms still; der Transport liefert A's Rahmen danach gebuendelt, der knappste
     * Ring ist dann B (B wartete ebenfalls auf A) - die stille Leitung entscheidet: A, nie B */
    lnw_reset(&st);
    in.p[0].slow_ms = in.p[1].slow_ms = 0;
    in.p[0].rx_gaps = in.p[1].rx_gaps = 0;
    in.stall_ms = 0;
    for (k = 0, t = 1000; t < 9000; t += 250) {
        in.stall_ms += 90;
        in.p[1].slow_ms += 90;                       /* Ring-Zuordnung zeigt auf B */
        in.p[0].loss_pm = 90;                        /* Schaetzer zaehlt die Pakete der kurzen Aussetzer mit */
        if ((t % 1000) == 0) in.p[0].rx_gaps++;      /* nur A's Leitung war still */
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
        for (i = 0; i < n; i++) k |= (m[i].kind == LNW_K_SLOW && m[i].id == B ? 2 : 0) | (m[i].kind == LNW_K_LOSS ? 4 : 0);
    }
    CHECK(!(k & 4), "W726 Bremse: Verlust-Artefakt der kurzen Aussetzer wird nicht gemeldet");
    in.p[0].loss_pm = 0;
    CHECKF(n == 1 && m[0].kind == LNW_K_SLOW && m[0].who == LNW_WHO_PEER && m[0].id == A && !(k & 2),
           "W726 Bremse: stille Leitung entscheidet vor dem Ring - A, nie B (n %d id %08X)", n, n ? m[0].id : 0u);
    /* Labor U7 (Sicht des Verursachers): Leitung zu A und B still -> "Your connection"; danach Rest-Wartezeit nur ueber A's
     * Ring - die eigene Episode darf beim Abklingen nicht auf A uebergehen */
    lnw_reset(&st);
    in.p[0].loss_pm = 0;
    for (k = 0, t = 1000; t < 20000; t += 250) {
        in.stall_ms += 60;
        if (t < 8000) {
            if ((t % 1000) == 0) in.p[0].rx_gaps++, in.p[1].rx_gaps++;
        } else {
            in.p[0].slow_ms += 30; /* Rest: knappster Ring A, Leitung laeuft */
        }
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
        for (i = 0; i < n; i++) k |= (m[i].kind == LNW_K_SLOW && m[i].who == LNW_WHO_SELF ? 1 : 0) |
                                    (m[i].kind == LNW_K_SLOW && m[i].who == LNW_WHO_PEER ? 2 : 0);
    }
    CHECKF(k == 1, "W726 Bremse: eigene Episode ('Your connection') geht beim Abklingen nicht auf einen Mitspieler ueber (%d)", k);
    in.stall_ms = 0;

    /* 6. Verbindung weg (W519-Halten): ab 4 s mit Restzeit, "ist zurueck" 4 s; alle still -> eigene Verbindung allein */
    lnw_reset(&st);
    memset(&in, 0, sizeof in);
    in.npeer = 2;
    in.in_match = 1;
    w726_peer(&in.p[0], A, 90, 0, 50);
    w726_peer(&in.p[1], B, 90, 0, 50);
    in.hold_active = 1;
    in.hold_tracked = 2;
    in.hold_id = A;
    in.hold_silent_ms = 3500;
    in.hold_left_ms = 56500;
    n = w726_now(&st, &in, 1000, m);
    CHECK(n == 0, "W726 weg: 3,5 s still - noch kein Hinweis");
    in.hold_silent_ms = 4200;
    in.hold_left_ms = 55800;
    n = w726_now(&st, &in, 1700, m);
    CHECK(n == 1 && m[0].kind == LNW_K_LOST && m[0].who == LNW_WHO_PEER && m[0].id == A && m[0].value == 56 &&
              m[0].alpha < 0.5f,
          "W726 weg: ab 4 s 'A: connection lost - waiting (56 s)', blendet ein");
    in.hold_silent_ms = 12000;
    in.hold_left_ms = 48000;
    n = w726_now(&st, &in, 9500, m);
    CHECK(n == 1 && m[0].value == 48 && m[0].alpha > 0.99f, "W726 weg: Restzeit zaehlt herunter");
    in.hold_active = 0;
    in.back_id = A;
    n = w726_now(&st, &in, 9750, m);
    in.back_id = 0;
    CHECK(n == 1 && m[0].kind == LNW_K_BACK && m[0].id == A, "W726 weg: Fortsetzung -> 'A is back' (gleiche Zeile)");
    w726_run(&st, &in, 10000, 13500, &o);
    CHECK(o.seen && o.kind == LNW_K_BACK, "W726 weg: 'is back' steht ~4 s");
    w726_run(&st, &in, 13500, 15000, &o);
    n = w726_now(&st, &in, 15000, m);
    CHECK(n == 0, "W726 weg: danach weg");
    /* Ablauf nach einem echten Ausfall (Transport hoert A 12 s nicht): "weg" -> "ist zurueck" 4 s, danach weder "unruhig"
     * (derselbe Aussetzer) noch "Verlust" (Schaetzer zaehlt die Pakete des Aussetzers: 30 % fuer 25 s) */
    lnw_reset(&st);
    in.hold_active = 0;
    in.back_id = 0;
    in.p[0].loss_pm = 0;
    w726_run(&st, &in, 1000, 5000, &o);
    for (k = 0, t = 5000; t < 17000; t += 250) {
        in.p[0].rx_age_ms = (int)(t - 5000);
        in.hold_active = t >= 6000 ? 1 : 0;
        in.hold_silent_ms = (int)(t - 5000);
        in.hold_left_ms = 60000 - (int)(t - 5000);
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
        if (n && m[0].kind == LNW_K_LOST && !k) k = (int)t;
    }
    CHECK(k == 9000, "W726 weg: Ausfall ab 4 s Stille gemeldet");
    in.hold_active = 0;
    in.hold_silent_ms = 0;
    in.p[0].rx_age_ms = 50;
    in.p[0].loss_pm = 300;
    in.back_id = A;
    n = w726_now(&st, &in, 17000, m);
    in.back_id = 0;
    CHECK(n == 1 && m[0].kind == LNW_K_BACK && m[0].id == A, "W726 weg: danach 'A is back'");
    n = w726_now(&st, &in, 20500, m);
    CHECK(n == 1 && m[0].kind == LNW_K_BACK, "W726 weg: 'is back' behaelt seine 4 s (nicht von 'unruhig'/'Verlust' ueberschrieben)");
    w726_run(&st, &in, 20750, 22500, &o);
    w726_run(&st, &in, 22500, 42000, &o);
    CHECKF(!o.seen, "W726 weg: kein 'unruhig'/'Verlust' aus demselben Ausfall (gesehen Art %d)", o.kind);
    in.p[0].loss_pm = 10;
    w726_run(&st, &in, 42000, 60000, &o);
    CHECK(!o.seen, "W726 weg: Verlust-Schaetzer klingt ab - nichts");
    /* alle still + gleichzeitig Verlust bei B: nur "Your connection: lost" */
    lnw_reset(&st);
    in.p[1].loss_pm = 90;
    w726_run(&st, &in, 1000, 6000, &o);
    in.hold_active = 2;
    in.hold_tracked = 2;
    in.hold_silent_ms = 5000;
    in.hold_left_ms = 55000;
    w726_run(&st, &in, 6000, 7250, &o);
    n = w726_now(&st, &in, 7250, m);
    CHECK(n == 1 && m[0].kind == LNW_K_LOST && m[0].who == LNW_WHO_SELF, "W726 weg: alle still -> nur 'Your connection: lost'");

    /* 7. hoechstens 3 Zeilen, Vorrang Bremse > Verlust > Unruhe > Ping */
    lnw_reset(&st);
    memset(&in, 0, sizeof in);
    in.npeer = 5;
    in.in_match = 1;
    w726_peer(&in.p[0], A, 90, 70, 50);
    w726_peer(&in.p[1], B, 90, 90, 50);
    w726_peer(&in.p[2], C, 350, 0, 50);
    w726_peer(&in.p[3], D, 90, 60, 50);
    w726_peer(&in.p[4], E, 90, 0, 50);
    for (t = 1000; t < 8000; t += 250) {
        in.p[2].slow_ms += 50;
        in.now_ms = t;
        n = lnw_step(&st, &in, m, LNW_LINES);
    }
    CHECKF(n == 3 && m[0].kind == LNW_K_SLOW && m[0].id == C && m[1].kind == LNW_K_LOSS && m[2].kind == LNW_K_LOSS,
           "W726: hoechstens 3 Zeilen, Bremse vor Verlust (n %d k0 %d k1 %d)", n, n > 0 ? m[0].kind : -1, n > 1 ? m[1].kind : -1);

    /* 8. Lockstep-Zuordnung: knappster Mitspieler-Ring nach einem Stau; Gleichstand aller = eigene Seite */
    {
        lnw_blame b;
        uint32_t bl;
        int all, q[4] = { 6, 1, 3, 3 };
        unsigned ms;
        memset(&b, 0, sizeof b);
        lnw_blame_step(&b, 1000, 100, 50, q, 4, 0xFu, 0, 50, &bl, &all);
        ms = lnw_blame_step(&b, 1050, 101, 50, q, 4, 0xFu, 0, 50, &bl, &all);
        CHECK(ms == 0 && bl == 0, "W726 Zuordnung: kein Stau - nichts zugeschrieben");
        ms = lnw_blame_step(&b, 1350, 102, 56, q, 4, 0xFu, 0, 50, &bl, &all);
        CHECKF(ms == 250 && bl == 2u && !all, "W726 Zuordnung: Stau 300 ms -> 250 ms an Platz 1 (knappster Ring) (%u, %X)", ms, bl);
        q[1] = 3;
        ms = lnw_blame_step(&b, 1700, 103, 60, q, 4, 0xFu, 0, 50, &bl, &all);
        CHECK(ms == 300 && bl == 0 && all == 1, "W726 Zuordnung: alle Mitspieler-Ringe gleich knapp -> eigene Seite");
        q[1] = 1;
        ms = lnw_blame_step(&b, 1800, 104, 61, q, 4, 0xBu, 0, 50, &bl, &all);
        CHECK(ms == 50 && bl == 2u, "W726 Zuordnung: Platz ausserhalb der Aktiv-Maske zaehlt nicht");
        ms = lnw_blame_step(&b, 900, 10, 0, q, 4, 0xFu, 0, 50, &bl, &all);
        CHECK(ms == 0, "W726 Zuordnung: neue Mission (Tick kleiner) beginnt neu");
        ms = lnw_blame_step(&b, 9000, 11, 5, q, 2, 0x3u, 0, 50, &bl, &all);
        CHECK(ms == 5000 && bl == 2u, "W726 Zuordnung: Wartezeit gedeckelt (Laden/Pause), ein Mitspieler = er");
    }
    printf("W726 NET-INDICATOR: Regeln geprueft\n");
}

/* ---------- W788 NET-PANEL-PILOTS (#222): Netz-Uebersicht je Pilot (loc_netpilots.h) ---------- */
static lnp_link w788_l(int path, int why, int rtt, int jit, int loss, int outs, int so)
{
    lnp_link l;
    l.path = path;
    l.why = why;
    l.rtt = rtt;
    l.jit = jit;
    l.loss_pm = loss;
    l.outs = outs;
    l.since_out_ms = so;
    return l;
}
static uint32_t w788_id(int k) { return 0x0A00007Fu + ((uint32_t)k << 24); } /* 127.0.0.(10+k), Netzbyte-Reihenfolge */
static void w788_peer(lnp_in *in, int k, int up, lnp_link l, int slow)
{
    lnp_peer *p = &in->p[in->npeer++];
    memset(p, 0, sizeof *p);
    p->id = w788_id(k);
    p->up = up;
    p->l = l;
    p->slow = slow;
}
static void w788_rep(lnp_in *in, int from, int to, lnp_link l)
{
    lnp_rep *r = &in->r[in->nrep++];
    r->from = w788_id(from);
    r->to = w788_id(to);
    r->l = l;
}

static void w788_pilots_tests(void)
{
    int k0 = s_ok, n0 = s_n, n, nat, i;
    lnp_link l;
    lnp_wire_ent e[LNP_MAXQ + 1], d[LNP_MAXQ];
    uint8_t b[LNP_WIRE_MAX + 32];
    lnp_in in;
    lnp_out o;
    /* --- Einstufung --- */
    l = w788_l(1, LNP_W_DIRECT, 45, 3, 0, 0, -1);
    CHECK(lnp_grade(&l) == LNP_G_GOOD, "W788: 45 ms, 3 ms Schwankung, 0 % Verlust -> gut");
    l.jit = 30;
    CHECK(lnp_grade(&l) == LNP_G_UNST, "W788: Schwankung 30 ms -> instabil (W707 ab 25 ms)");
    l.jit = 3; l.loss_pm = 60;
    CHECK(lnp_grade(&l) == LNP_G_POOR, "W788: 6 % Verlust -> schlecht (W707 ab 5 %)");
    l.loss_pm = 0; l.since_out_ms = 5000;
    CHECK(lnp_grade(&l) == LNP_G_POOR, "W788: Aussetzer vor 5 s -> schlecht");
    l.since_out_ms = 20000;
    CHECK(lnp_grade(&l) == LNP_G_GOOD, "W788: Aussetzer vor 20 s -> wieder gut");
    l.rtt = 320;
    CHECK(lnp_grade(&l) == LNP_G_UNST, "W788: 320 ms bei sauberer Leitung -> instabil (Ping ab 300 ms, W726)");
    l.rtt = 520;
    CHECK(lnp_grade(&l) == LNP_G_POOR, "W788: 520 ms -> schlecht (ab 500 ms, W570)");
    l = w788_l(0, LNP_W_NONE, 45, 3, 0, 0, -1);
    CHECK(lnp_grade(&l) == LNP_G_NONE && lnp_cost(&l) < 0, "W788: ohne Weg keine Einstufung, keine Kosten");
    l = w788_l(2, LNP_W_RELAY_SILENT, -1, -1, 0, 0, -1);
    CHECK(lnp_grade(&l) == LNP_G_NONE, "W788: ohne RTT keine Einstufung");
    l = w788_l(1, LNP_W_DIRECT, 100, 20, 0, 0, -1);
    CHECK(lnp_cost(&l) == 140, "W788: Kosten = RTT + 2 x Schwankung (Formel des Lockstep-Reglers)");
    /* --- Kennung: nur virtuelle Spielkennungen (127/8), keine Netzadressen --- */
    CHECK(lnp_id_ok(w788_id(0)) && !lnp_id_ok(ip4("127.0.0.1")) && !lnp_id_ok(ip4("10.0.0.5")) &&
              !lnp_id_ok(ip4("8.8.8.8")) && !lnp_id_ok(ip4("127.1.2.0")) && !lnp_id_ok(ip4("127.1.2.255")) &&
              lnp_id_ok(ip4("127.44.9.17")),
          "W788: Kennung nur 127/8 ausser 127.0.0.1, .0, .255");
    /* --- Draht: Rundreise --- */
    memset(e, 0, sizeof e);
    e[0].id = w788_id(1);
    e[0].l = w788_l(2, LNP_W_RELAY_ONEWAY, 402, 22, 8, 3, 40000);
    e[1].id = w788_id(2);
    e[1].l = w788_l(1, LNP_W_DIRECT, -1, -1, 0, 0, -1);
    n = lnp_wire_pack(b, sizeof b, LNP_NAT_SYM, e, 2);
    CHECK(n == LNP_WIRE_HDR + 2 * LNP_WIRE_ENT && n == 31, "W788: Paar-Info 2 Eintraege = 31 Byte (3 + 2 x 14)");
    nat = -1;
    i = lnp_wire_parse(b, n, &nat, d, LNP_MAXQ);
    CHECK(i == 2 && nat == LNP_NAT_SYM && d[0].id == e[0].id && d[0].l.path == 2 && d[0].l.why == LNP_W_RELAY_ONEWAY &&
              d[0].l.rtt == 402 && d[0].l.jit == 22 && d[0].l.loss_pm == 8 && d[0].l.outs == 3 &&
              d[0].l.since_out_ms == 40000 && d[1].l.rtt == -1 && d[1].l.jit == -1 && d[1].l.since_out_ms == -1,
          "W788: Rundreise: Weg, Grund, Werte, Aussetzer, unbekannte Werte, NAT-Klasse");
    CHECK(lnp_wire_parse(b, LNP_WIRE_HDR, &nat, d, LNP_MAXQ) == LNP_PARSE_BAD, "W788: Laenge passt nicht zu n -> verworfen");
    b[2] = 0;
    CHECK(lnp_wire_parse(b, LNP_WIRE_HDR, &nat, d, LNP_MAXQ) == 0, "W788: leere Paar-Info (n = 0) ist gueltig");
    b[2] = 2;
    CHECK(lnp_wire_parse(b, n + 1, &nat, d, LNP_MAXQ) == LNP_PARSE_BAD && lnp_wire_parse(b, n - 1, &nat, d, LNP_MAXQ) == LNP_PARSE_BAD,
          "W788: ein Byte zu viel/zu wenig -> verworfen");
    b[0] = 2;
    CHECK(lnp_wire_parse(b, n, &nat, d, LNP_MAXQ) == LNP_PARSE_NEWER, "W788: neuere Fassung -> still ignoriert");
    b[0] = 0;
    CHECK(lnp_wire_parse(b, n, &nat, d, LNP_MAXQ) == LNP_PARSE_BAD, "W788: Fassung 0 -> verworfen");
    b[0] = 1;
    b[1] = 4;
    CHECK(lnp_wire_parse(b, n, &nat, d, LNP_MAXQ) == LNP_PARSE_BAD, "W788: NAT-Klasse ausserhalb 0..3 -> verworfen");
    b[1] = 3;
    {
        static const struct { int off; uint8_t v; const char *m; } kb[5] = {
            { 4, 3, "W788: Weg 3 -> verworfen" },
            { 5, LNP_W_N, "W788: unbekannter Grund -> verworfen" },
            { 13, 0x03, "W788: Verlust > 1000 Promille -> verworfen" },
            { 11, 0xEA, "W788: RTT 60001..65534 -> verworfen" },
            { 0, 0x08, "W788: Kennung 8.x.x.x (Netzadresse) -> verworfen" },
        };
        uint8_t c[64];
        for (i = 0; i < 5; i++) {
            memcpy(c, b, (size_t)n);
            if (kb[i].off == 11) { c[LNP_WIRE_HDR + 8] = 0x61; c[LNP_WIRE_HDR + 9] = 0xEA; } /* 60001 */
            else if (kb[i].off == 13) { c[LNP_WIRE_HDR + 12] = 0xE9; c[LNP_WIRE_HDR + 13] = 0x03; } /* 1001 */
            else c[LNP_WIRE_HDR + kb[i].off] = kb[i].v;
            CHECK(lnp_wire_parse(c, n, &nat, d, LNP_MAXQ) == LNP_PARSE_BAD, kb[i].m);
        }
        memcpy(c, b, (size_t)n);
        memcpy(c + LNP_WIRE_HDR + LNP_WIRE_ENT, c + LNP_WIRE_HDR, 4); /* zweiter Eintrag mit derselben Kennung */
        CHECK(lnp_wire_parse(c, n, &nat, d, LNP_MAXQ) == LNP_PARSE_BAD, "W788: doppelte Kennung -> verworfen");
    }
    for (i = 0; i <= LNP_MAXQ; i++) {
        e[i].id = w788_id(i);
        e[i].l = w788_l(1, LNP_W_DIRECT, 50 + i, 2, 0, 0, -1);
    }
    n = lnp_wire_pack(b, sizeof b, 0, e, LNP_MAXQ);
    CHECK(n == LNP_WIRE_MAX && n == 157 && lnp_wire_parse(b, n, &nat, d, LNP_MAXQ) == LNP_MAXQ,
          "W788: groesste Paar-Info 11 Eintraege = 157 Byte, gueltig");
    CHECK(lnp_wire_pack(b, sizeof b, 0, e, LNP_MAXQ + 1) == 0 && lnp_wire_pack(b, 30, 0, e, 2) == 0,
          "W788: mehr als 11 Eintraege bzw. zu kleiner Puffer -> nicht gebaut");
    b[2] = LNP_MAXQ + 1;
    CHECK(lnp_wire_parse(b, LNP_WIRE_HDR + (LNP_MAXQ + 1) * LNP_WIRE_ENT, &nat, d, LNP_MAXQ) == LNP_PARSE_BAD,
          "W788: n = 12 -> verworfen");
    e[0].l = w788_l(2, LNP_W_RELAY_SILENT, 70000, 300, 5000, 999, 999999);
    n = lnp_wire_pack(b, sizeof b, 9, e, 1);
    i = lnp_wire_parse(b, n, &nat, d, LNP_MAXQ);
    CHECK(i == 1 && nat == 3 && d[0].l.rtt == 60000 && d[0].l.loss_pm == 1000 && d[0].l.outs == 255 &&
              d[0].l.since_out_ms == 254000,
          "W788: Werte ausserhalb werden beim Bauen begrenzt (Empfaenger nimmt sie an)");
    /* --- Uebersicht --- */
    memset(&in, 0, sizeof in);
    in.in_match = 1;
    w788_peer(&in, 1, 1, w788_l(1, LNP_W_DIRECT, 400, 10, 0, 0, -1), 0);
    lnp_build(&in, &o);
    CHECK(o.nrow == 1 && o.row[0].mark == LNP_M_NONE && o.row[0].grade == LNP_G_UNST && o.drive_kind == 0,
          "W788: 1v1 - die einzige Verbindung bekommt keine Marke 'bestimmt die Verzoegerung'");
    in.p[0].slow = 1;
    lnp_build(&in, &o);
    CHECK(o.row[0].mark == LNP_M_SLOW, "W788: 1v1 im Match, W726-Regel meldet die Verbindung -> bremst");
    in.in_match = 0;
    lnp_build(&in, &o);
    CHECK(o.row[0].mark == LNP_M_NONE, "W788: in der Lobby kein 'bremst' (nur Lockstep im Match)");
    memset(&in, 0, sizeof in);
    w788_peer(&in, 1, 1, w788_l(1, LNP_W_DIRECT, 40, 3, 0, 0, -1), 0);
    w788_peer(&in, 2, 1, w788_l(1, LNP_W_DIRECT, 200, 10, 0, 0, -1), 0);
    lnp_build(&in, &o);
    CHECK(o.row[1].mark == LNP_M_DRIVE && o.row[0].mark == LNP_M_NONE && o.drive_kind == 1,
          "W788: drei Piloten - die langsamste eigene Verbindung (220 > 150) bestimmt die Verzoegerung");
    in.p[1].l.rtt = 120;
    lnp_build(&in, &o);
    CHECK(o.row[1].mark == LNP_M_NONE && o.drive_kind == 0, "W788: alle unter 150 ms Kosten -> niemand bestimmt etwas");
    in.p[1].l.rtt = 200;
    in.in_match = 1;
    in.p[1].slow = 1;
    lnp_build(&in, &o);
    CHECK(o.row[1].mark == LNP_M_SLOW, "W788: gemeldetes 'bremst' hat auf derselben Zeile Vorrang");
    in.p[1].slow = 0;
    in.self_slow = 1;
    lnp_build(&in, &o);
    CHECK(o.self_slow == 1 && o.row[0].mark != LNP_M_SLOW && o.row[1].mark != LNP_M_SLOW,
          "W788: W726 meldet die eigene Seite -> eigene Zeile, keine Pilotenmarke 'bremst'");
    in.in_match = 0;
    lnp_build(&in, &o);
    CHECK(o.self_slow == 0, "W788: eigene Seite bremst nur im Match");
    in.in_match = 1;
    in.self_slow = 0;
    w788_rep(&in, 1, 2, w788_l(1, LNP_W_DIRECT, 100, 5, 0, 0, -1));
    w788_rep(&in, 2, 1, w788_l(2, LNP_W_RELAY_SILENT, 450, 20, 30, 1, -1));
    lnp_build(&in, &o);
    CHECK(o.npair == 1 && o.pair[0].a == 0 && o.pair[0].b == 1 && o.pair[0].l.path == 2 &&
              o.pair[0].l.why == LNP_W_RELAY_SILENT && o.pair[0].relay_by == 1 && o.pair[0].l.rtt == 450 &&
              o.pair[0].l.jit == 20 && o.pair[0].l.loss_pm == 30 && o.pair[0].l.outs == 1,
          "W788: Paar aus beiden Meldungen: Relay vor direkt, Grund von der Relay-Seite, schlechtere Werte");
    CHECK(o.pair[0].mark == LNP_M_DRIVE && o.drive_kind == 2 && o.row[1].mark == LNP_M_NONE,
          "W788: langsamstes Paar der anderen (490) bestimmt die Verzoegerung, nicht die eigene Verbindung (220)");
    CHECK(o.pair[0].grade == LNP_G_UNST, "W788: Paar 450 ms, 3 % Verlust -> instabil");
    w788_rep(&in, 1, 9, w788_l(2, LNP_W_RELAY_SILENT, 900, 20, 0, 0, -1)); /* unbekannter Pilot */
    lnp_build(&in, &o);
    CHECK(o.npair == 1 && o.drive_kind == 2, "W788: Meldung ueber einen unbekannten Piloten wird ignoriert");
    memset(&in, 0, sizeof in);
    for (i = 0; i < 4; i++) w788_peer(&in, i, 1, w788_l(1, LNP_W_DIRECT, 40, 2, 0, 0, -1), 0);
    for (i = 0; i < 4; i++)
        for (n = 0; n < 4; n++)
            if (i != n) w788_rep(&in, i, n, w788_l(1, LNP_W_DIRECT, 50, 2, 0, 0, -1));
    lnp_build(&in, &o);
    CHECK(o.npair == 0 && o.pairs_ok == 6 && o.pairs_more == 0 && o.drive_kind == 0 && o.worst == -1,
          "W788: 5 Piloten, alle direkt und gut -> eine Sammelzeile (6 Paare), keine Marke, nichts auffaellig");
    memset(&in, 0, sizeof in);
    for (i = 0; i < 9; i++) w788_peer(&in, i, 1, w788_l(1, LNP_W_DIRECT, 40, 2, 0, 0, -1), 0);
    for (i = 0; i < 9; i++)
        for (n = i + 1; n < 9; n++) w788_rep(&in, i, n, w788_l(2, LNP_W_RELAY_SILENT, 100 + i * 10 + n, 2, 0, 0, -1));
    lnp_build(&in, &o);
    CHECK(o.npair == LNP_PAIRS_SHOW && o.pairs_more == 36 - LNP_PAIRS_SHOW && o.pair[0].mark == LNP_M_DRIVE &&
              o.pair[0].a == 7 && o.pair[0].b == 8,
          "W788: 10 Piloten, 36 Relay-Paare -> 6 Zeilen (das bestimmende zuerst), Rest als '+30 weitere'");
    memset(&in, 0, sizeof in);
    w788_peer(&in, 1, 1, w788_l(1, LNP_W_DIRECT, 40, 2, 0, 0, -1), 0);
    w788_peer(&in, 2, 1, w788_l(2, LNP_W_RELAY_FASTER, 60, 2, 0, 0, -1), 0);
    w788_peer(&in, 3, 1, w788_l(1, LNP_W_DIRECT, 40, 30, 0, 0, -1), 0);
    lnp_build(&in, &o);
    CHECK(o.worst == 2, "W788: auffaelligste eigene Verbindung: instabil vor Relay (Infopanel)");
    in.p[0].up = 0;
    lnp_build(&in, &o);
    CHECK(o.worst == 0 && o.row[0].grade == LNP_G_NONE, "W788: getrennte Verbindung ist die auffaelligste");
    { /* Beruhigung (Labor L1: Ping um 300 ms und zwei fast gleich langsame Verbindungen sprangen je Abtastung) */
        lnp_hold hd;
        int flips = 0, last = -1;
        lnp_hold_reset(&hd);
        memset(&in, 0, sizeof in);
        w788_peer(&in, 1, 1, w788_l(1, LNP_W_DIRECT, 310, 0, 0, 0, -1), 0);
        lnp_build_ex(&in, &hd, 0, &o);
        CHECK(o.row[0].grade == LNP_G_UNST, "W788 Beruhigung: 310 ms -> instabil");
        in.p[0].l.rtt = 290;
        lnp_build_ex(&in, &hd, 1000, &o);
        lnp_build_ex(&in, &hd, 9000, &o);
        CHECK(o.row[0].grade == LNP_G_UNST, "W788 Hysterese: 290 ms (ueber der Aus-Schwelle 270) -> bleibt instabil, auch nach 8 s");
        CHECK(lnp_grade(&in.p[0].l) == LNP_G_GOOD && lnp_grade_from(&in.p[0].l, LNP_G_UNST) == LNP_G_UNST,
              "W788 Hysterese: 290 ms frisch gut, aus instabil kommend instabil");
        in.p[0].l.rtt = 260;
        lnp_build_ex(&in, &hd, 10000, &o);
        lnp_build_ex(&in, &hd, 12000, &o);
        CHECK(o.row[0].grade == LNP_G_UNST, "W788 Beruhigung: 2 s unter 270 ms -> noch instabil");
        lnp_build_ex(&in, &hd, 13500, &o);
        CHECK(o.row[0].grade == LNP_G_GOOD, "W788 Beruhigung: 3 s am Stueck unter 270 ms -> gut");
        in.p[0].l.rtt = 40;
        in.p[0].l.loss_pm = 12;
        lnp_build_ex(&in, &hd, 14000, &o);
        CHECK(o.row[0].grade == LNP_G_UNST, "W788 Hysterese: 1,2 % Verlust -> instabil (sofort)");
        in.p[0].l.loss_pm = 7;
        lnp_build_ex(&in, &hd, 20000, &o);
        CHECK(o.row[0].grade == LNP_G_UNST, "W788 Hysterese: 0,7 % (ueber 0,5 %) -> bleibt instabil");
        in.p[0].l.loss_pm = 4;
        lnp_build_ex(&in, &hd, 21000, &o);
        lnp_build_ex(&in, &hd, 24500, &o);
        CHECK(o.row[0].grade == LNP_G_GOOD, "W788 Hysterese: 0,4 % 3 s lang -> gut (gezeigter Wert passt zur Farbe)");
        in.p[0].l.loss_pm = 0;
        in.p[0].l.rtt = 305;
        lnp_build_ex(&in, &hd, 25000, &o);
        CHECK(o.row[0].grade == LNP_G_UNST, "W788 Beruhigung: schlechter sofort (305 ms)");
        in.p[0].l.rtt = 305;
        lnp_build_ex(&in, &hd, 25500, &o);
        CHECK(o.row[0].grade == LNP_G_UNST, "W788 Beruhigung: bleibt instabil bei gleichem Wert");
        for (i = 0; i < 40; i++) { /* Pendeln 295/305 je Abtastung: Farbe springt nicht */
            in.p[0].l.rtt = (i & 1) ? 305 : 295;
            lnp_build_ex(&in, &hd, 26000u + 500u * (unsigned)i, &o);
            if (last >= 0 && o.row[0].grade != last) flips++;
            last = o.row[0].grade;
        }
        CHECKF(flips == 0 && last == LNP_G_UNST, "W788 Beruhigung: Ping pendelt um 300 ms 20 s lang -> %d Wechsel (0 erwartet)", flips);
        lnp_build(&in, &o);
        CHECK(o.row[0].grade == LNP_G_UNST, "W788: lnp_build ohne Beruhigung unveraendert (305 ms -> instabil)");
        lnp_hold_reset(&hd);
        memset(&in, 0, sizeof in);
        w788_peer(&in, 1, 1, w788_l(1, LNP_W_DIRECT, 345, 0, 0, 0, -1), 0);
        w788_peer(&in, 2, 1, w788_l(2, LNP_W_RELAY_SILENT, 340, 0, 0, 0, -1), 0);
        lnp_build_ex(&in, &hd, 0, &o);
        CHECK(o.row[0].mark == LNP_M_DRIVE && o.row[1].mark == LNP_M_NONE, "W788 Beruhigung: Dreieck bei der langsamsten (345)");
        flips = 0;
        for (i = 0; i < 20; i++) { /* 340/345 wechseln sich ab */
            in.p[0].l.rtt = (i & 1) ? 345 : 340;
            in.p[1].l.rtt = (i & 1) ? 340 : 345;
            lnp_build_ex(&in, &hd, 500u * (unsigned)(i + 1), &o);
            flips += o.row[0].mark != LNP_M_DRIVE;
        }
        CHECKF(flips == 0, "W788 Beruhigung: zwei fast gleich langsame Verbindungen - Dreieck bleibt (%d Spruenge)", flips);
        in.p[1].l.rtt = 400;
        lnp_build_ex(&in, &hd, 20000, &o);
        CHECK(o.row[1].mark == LNP_M_DRIVE && o.row[0].mark == LNP_M_NONE, "W788 Beruhigung: deutlich langsamer (400 > 340 + 10 %) -> wechselt");
        in.p[0].l.rtt = 100;
        in.p[1].l.rtt = 140;
        lnp_build_ex(&in, &hd, 20500, &o);
        CHECK(o.row[1].mark == LNP_M_DRIVE, "W788 Beruhigung: Traeger faellt auf 140 ms (> 150 - 20) -> Dreieck bleibt");
        in.p[1].l.rtt = 120;
        lnp_build_ex(&in, &hd, 21000, &o);
        CHECK(o.row[1].mark == LNP_M_NONE && o.drive_kind == 0, "W788 Beruhigung: unter 130 ms -> kein Dreieck mehr");
    }
    printf("W788 loc_netpilots: %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* W788: Paar-Info Ende zu Ende - drei Transporte im LAN-Modus ueber Loopback (wie W454: TEST-Ziele statt Broadcast,
 * Vollvermaschung; der Testweg mit festen Mitspielern kennt nur einen). Jeder meldet den anderen seine Verbindungen;
 * nichts davon erreicht das Spiel; ungueltige bzw. adresshaltige Meldungen werden verworfen; Gegenprobe
 * loc_net_pairs = 0 auf einer Seite. */
static void w788_tun_tests(void)
{
    static const char *const kpl[3] = { "Alpha", "Bravo", "Charlie" }; /* erfunden */
    int k0 = s_ok, n0 = s_n, pass, i, k;
    for (pass = 0; pass < 2; pass++) {
        locnet N[3];
        loctun_cfg c;
        loctun_pair pr[16];
        loctun_peer_hud h;
        int base = w454_base(25000 + pass * 500, 3), up = 0, np0 = 0, np2 = 0, okv = 1; /* W878: war 57000 (Stellvertreter 60000 ff. in UDP-Reservierung) */
        LONG bad0;
        size_t l;
        memset(N, 0, sizeof N);
        for (i = 0; i < 3 && okv; i++) {
            if (!locnet_init(&N[i], "random", base + i * 10, "none", 10, lg)) { okv = 0; break; }
            loctun_cfg_default(&c);
            c.proxy_base = (uint16_t)(base + 3000 + i * 100);
            c.port = (uint16_t)(base + 900 + i);
            c.lan = 1;
            c.lan_port = (uint16_t)(base + 10 + i);
            strcpy_s(c.lan_room, sizeof c.lan_room, "W788");
            strcpy_s(c.pilot, sizeof c.pilot, kpl[i]);
            c.lan_targets[0] = 0;
            for (k = 0; k < 3; k++) {
                if (k == i) continue;
                l = strlen(c.lan_targets);
                _snprintf_s(c.lan_targets + l, sizeof c.lan_targets - l, _TRUNCATE, "%s127.0.0.1:%d", l ? "," : "", base + 10 + k);
            }
            if (pass == 1 && i == 2) c.pair_info = 0; /* Gegenprobe: C meldet nichts und nimmt nichts an */
            N[i].tun = loctun_start(&c, &N[i], NULL, lg);
            if (!N[i].tun) okv = 0;
        }
        for (k = 0; k < 1000 && okv; k++) {
            up = 0;
            for (i = 0; i < 3; i++) up += loctun_links_up(N[i].tun);
            if (up == 6) break;
            Sleep(10);
        }
        CHECKF(okv && up == 6, "W788 Transport (Lauf %d): drei Piloten untereinander verbunden (%d/6)", pass, up);
        if (!okv || up != 6) {
            for (i = 0; i < 3; i++) locnet_shutdown(&N[i]);
            continue;
        }
        bad0 = loctun_get_stats(N[0].tun)->bad;
        for (k = 0; k < 600; k++) { /* bis A die Meldungen der anderen hat (Takt 2 s) */
            np0 = loctun_pairs_get(N[0].tun, pr, 16);
            if (np0 >= (pass ? 1 : 2)) break;
            Sleep(10);
        }
        Sleep(2500); /* noch eine Runde: Gegenprobe darf auch dann nichts zeigen */
        np0 = loctun_pairs_get(N[0].tun, pr, 16);
        np2 = loctun_pairs_get(N[2].tun, pr + 8, 8);
        if (pass == 0) {
            int fb = 0, fc = 0;
            for (i = 0; i < np0; i++) {
                if (pr[i].from == N[1].self_ip && pr[i].to == N[2].self_ip && pr[i].path == 1 && pr[i].why == LNP_W_LAN &&
                    pr[i].rtt >= 0 && pr[i].loss_pm >= 0 && pr[i].loss_pm <= 1000)
                    fb = 1;
                if (pr[i].from == N[2].self_ip && pr[i].to == N[1].self_ip && pr[i].path == 1) fc = 1;
            }
            CHECKF(np0 == 2 && fb && fc, "W788 Transport: A kennt B->C und C->B aus deren Paar-Info (%d Eintraege)", np0);
            CHECK(np2 == 2, "W788 Transport: C kennt A->B und B->A");
            CHECK(loctun_peer_hud_get(N[0].tun, 0, &h) && h.up && h.why == LNP_W_LAN && h.out_n == 0 && h.since_out_ms == -1 &&
                      h.nat == LOCNAT_UNK,
                  "W788 Transport: eigene Verbindung direkt im LAN (Grund LAN), keine Aussetzer, NAT-Klasse unbekannt (ohne Relays)");
        } else {
            int fromc = 0;
            for (i = 0; i < np0; i++) fromc |= pr[i].from == N[2].self_ip;
            CHECKF(np0 == 1 && !fromc && np2 == 0,
                   "W788 Gegenprobe loc_net_pairs=0 bei C: A nur B->C (%d), nichts von C, C nimmt nichts an (%d)", np0, np2);
        }
        CHECKF(loctun_get_stats(N[0].tun)->bad == bad0,
               "W788 Transport (Lauf %d): Paar-Info erreicht nie das Spiel (kein Verstoss am ungebundenen Port 1263)", pass);
        if (pass == 0) { /* ungueltige Meldungen ueber den echten Weg: Kennung, Laenge, Netzadresse */
            uint8_t m[64];
            lnp_wire_ent e1;
            LONG bb = loctun_get_stats(N[1].tun)->bad, pb = s_lg_pibad;
            int ml;
            memcpy(m, "SBPI", 4);
            e1.id = ip4("8.8.8.8");
            e1.l = w788_l(1, LNP_W_DIRECT, 40, 2, 0, 0, -1);
            ml = lnp_wire_pack(m + 4, (int)sizeof m - 4, 0, &e1, 1);
            if (ml > 0) { m[4 + 3 + 0] = 8; m[4 + 3 + 1] = 8; m[4 + 3 + 2] = 8; m[4 + 3 + 3] = 8; }
            loctun_dgram(N[0].tun, N[1].self_ip, 1263, 1263, (const char *)m, 4 + ml);
            Sleep(600);
            CHECKF(loctun_get_stats(N[1].tun)->bad > bb && s_lg_pibad > pb,
                   "W788 Transport: Paar-Info mit einer Netzadresse als Kennung verworfen (bad +%ld, Log %ld)",
                   loctun_get_stats(N[1].tun)->bad - bb, s_lg_pibad - pb);
            bb = loctun_get_stats(N[1].tun)->bad;
            memcpy(m, "XXXX", 4);
            Sleep(1100); /* Bremse 1/s */
            loctun_dgram(N[0].tun, N[1].self_ip, 1263, 1263, (const char *)m, 4 + 3);
            Sleep(600);
            CHECK(loctun_get_stats(N[1].tun)->bad > bb, "W788 Transport: falsche Kennung (nicht SBPI) verworfen");
            np0 = loctun_pairs_get(N[1].tun, pr, 16);
            CHECKF(np0 == 2, "W788 Transport: gueltige Meldungen bleiben stehen (%d)", np0);
            CHECK(s_lg_piok >= 4, "W788 Transport: Logzeile 'meldet seine Verbindungen' je Verbindung (nur Kennung cN, Zahl, Klasse)");
        }
        for (i = 0; i < 3; i++) locnet_shutdown(&N[i]);
    }
    printf("W788 Paar-Info (Transport): %d/%d OK\n", s_ok - k0, s_n - n0);
}

/* W907 OFF-SELFTEST: Gruppe, die den eigenen Transport (loc_tun) braucht. Im Notschalter-Bau (-DSB_LOC_PLAY=OFF,
 * Platzhalter loc_tun_stub.c, loctun_available() == 0) sichtbar uebersprungen und gezaehlt, nie stumm weggelassen;
 * alle reinen Gruppen (u. a. lmi_parse, js_*) laufen dort wie sonst. */
static void tun_group(void (*fn)(void), const char *name)
{
    if (loctun_available()) {
        fn();
        return;
    }
    s_skip++;
    printf("UEBERSPRUNGEN (Notschalter-Bau, kein Transport): %s\n", name);
}
#define TUN_GROUP(fn) tun_group(fn, #fn)

/* W907: Labormodi (--lobby/--punch/--route) brauchen den Transport; im Notschalter-Bau klare Meldung statt Fehlstart. */
static int tun_lab_off(const char *mode)
{
    printf("loc_net_selftest %s: nur mit eigenem Transport (Notschalter-Bau -DSB_LOC_PLAY=OFF hat keinen)\n", mode);
    return 2;
}

/* W907: Mini-JSON-Leser als eigenes reines Modul (loc_json.c, vorher loc_tun_lobby.c) - Grenzen wie bisher:
 * nie hinter e lesen (Puffer exakter Laenge ohne 0), Verschachtelung hoechstens 16, Zahlen/Zeichenketten streng. */
static void w907_json_tests(void)
{
    static const char doc[] = "{ \"a\" : [1, \"x\\\"y\", {\"b\":2}] , \"n\":-12.5,\"s\":\"ab\\ncd\",\"z\":null}";
    const size_t L = sizeof doc - 1;
    char *buf = (char *)malloc(L), out[16], sm[3], deep[36];
    const char *v, *ve, *el, *ee, *e;
    double d = 0;
    int i, n = 0;
    if (!buf) {
        CHECK(0, "W907: Speicher");
        return;
    }
    memcpy(buf, doc, L); /* ohne abschliessende 0: jedes Lesen hinter e waere ein Fehler */
    e = buf + L;
    CHECK(js_skip(buf, e, 0) == e, "W907: js_skip ueber das ganze Objekt bis genau e");
    CHECK(js_skip(buf, e - 1, 0) == NULL, "W907: abgeschnittenes Objekt -> NULL");
    v = js_get(buf, e, "a", &ve);
    CHECK(v && *v == '[' && ve && ve[-1] == ']', "W907: js_get findet das Feld a (Array)");
    for (el = js_arr_first(v, ve); el; el = js_arr_next(el, ve, &ee)) n++;
    CHECK(n == 3, "W907: js_arr_first/js_arr_next zaehlen 3 Elemente");
    v = js_get(buf, e, "n", &ve);
    CHECK(v && js_num(v, ve, &d) && d == -12.5, "W907: js_num liest -12.5");
    v = js_get(buf, e, "s", &ve);
    CHECK(v && js_str(v, ve, out, (int)sizeof out) && strcmp(out, "ab\ncd") == 0, "W907: js_str mit Escape \\n");
    CHECK(v && js_str(v, ve, sm, (int)sizeof sm) && strcmp(sm, "ab") == 0, "W907: js_str kuerzt auf die Kapazitaet");
    v = js_get(buf, e, "z", &ve);
    CHECK(v && !js_num(v, ve, &d), "W907: null ist keine Zahl");
    CHECK(js_get(buf, e, "b", &ve) == NULL, "W907: js_get sucht nur auf der obersten Ebene");
    CHECK(js_get(buf, e, "fehlt", &ve) == NULL, "W907: fehlendes Feld -> NULL");
    for (i = 0; i < 18; i++) {
        deep[i] = '[';
        deep[18 + i] = ']';
    }
    CHECK(js_skip(deep, deep + 36, 0) == NULL, "W907: Verschachtelung 18 Ebenen -> NULL");
    CHECK(js_skip(deep + 1, deep + 35, 0) == deep + 35, "W907: Verschachtelung 17 Ebenen (Tiefe 16) gilt noch");
    free(buf);
}

int main(int argc, char **argv)
{
    locnet A, B, C, X1, X2;
    char ipb[16];
    char buf[0x1100], big[0x100C];
    uint8_t xna[LOCNET_XNADDR_SIZE];
    struct sockaddr_in from;
    SOCKET a1201, b1201, a1202, b1202, bvdp, blis, acon, bacc;
    int k, i;
    s_verbose = (argc > 1 && strcmp(argv[1], "-v") == 0);
    for (i = 1; i < argc; i++) { /* W324: --lobby host:port [--nodirect] [--sim SPEC] */
        if (strcmp(argv[i], "-v") == 0) s_verbose = 1;
    }
    for (i = 1; i < argc; i++) { /* W869: --w869 = nur die W409/W869-Faelle (Halten beim langsamen Start), Logzeilen sichtbar */
        if (strcmp(argv[i], "--w869") == 0) {
            s_w869_verbose = 1;
            TUN_GROUP(w869_tests);
            TUN_GROUP(w409_tun_tests);
            printf("loc_net_selftest --w869: %d/%d OK\n", s_ok, s_n);
            return s_ok == s_n ? 0 : 1;
        }
    }
    for (i = 1; i < argc; i++) { /* W788: --w788 = nur die W788-Faelle (Modell + Transport) */
        if (strcmp(argv[i], "--w788") == 0) {
            w788_pilots_tests();
            TUN_GROUP(w788_tun_tests);
            printf("loc_net_selftest --w788: %d/%d OK\n", s_ok, s_n);
            return s_ok == s_n ? 0 : 1;
        }
    }
    for (i = 1; i < argc; i++) { /* W334: --vectors <pfad>: Krypto/Filter gegen sbt2_vectors.json */
        if (strcmp(argv[i], "--vectors") == 0 && i + 1 < argc) {
            sec_unit_tests();
            w454_lan_unit_tests(); /* W454: LAN-Kern (Vektoren, Fuzz) */
            w519_hold_unit_tests(); /* W519 STALLHOLD */
            w784_hitch_unit_tests(); /* W784 LS-HITCH-DESYNC */
            w555_solo_unit_tests(); /* W555 SOLO-MODE */
            w726_netwarn_unit_tests(); /* W726 NET-INDICATOR */
            vector_tests(argv[i + 1], 1);
            printf("loc_net_selftest --vectors: %d/%d OK\n", s_ok, s_n);
            return s_ok == s_n ? 0 : 1;
        }
    }
    for (i = 1; i < argc; i++) { /* TEST(W522): --ct-note DIR EXITCODE sb|loc SECS = Launcher-Stufe fuer den Labor-Nachweis */
        if (strcmp(argv[i], "--ct-note") == 0 && i + 4 < argc) {
            int rc = sbct_launcher_note(argv[i + 1], strtoul(argv[i + 2], NULL, 0),
                                        strcmp(argv[i + 3], "loc") == 0 ? SBCT_G_LOC : SBCT_G_SB, (unsigned)atoi(argv[i + 4]));
            printf("ct-note: %d\n", rc);
            return rc < 0 ? 1 : 0;
        }
    }
    for (i = 1; i < argc; i++) { /* W855: --flap = nur Wegwahl-Logik (W395 + Wegflattern), ohne Netz */
        if (strcmp(argv[i], "--flap") == 0) {
            route_unit_tests();
            w855_route_flap_tests();
            printf("loc_net_selftest --flap: %d/%d OK\n", s_ok, s_n);
            return s_ok == s_n ? 0 : 1;
        }
    }
    for (i = 1; i < argc; i++) { /* W334: --tls-check host:port --spki HEX[,HEX2] --expect ok|fail */
        if (strcmp(argv[i], "--tls-check") == 0 && i + 1 < argc) return tls_check(argc, argv, argv[i + 1]);
    }
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--lobby") == 0 && i + 1 < argc) {
            if (!loctun_available()) return tun_lab_off("--lobby"); /* W907 */
            int nd = 0, j;
            const char *sp = NULL;
            for (j = 1; j < argc; j++) {
                if (strcmp(argv[j], "--nodirect") == 0) nd = 1;
                if (strcmp(argv[j], "--sim") == 0 && j + 1 < argc) sp = argv[j + 1];
                if (strcmp(argv[j], "--auth-a") == 0 && j + 1 < argc) strncpy_s(s_auth_a, sizeof s_auth_a, argv[j + 1], _TRUNCATE);
                if (strcmp(argv[j], "--auth-b") == 0 && j + 1 < argc) strncpy_s(s_auth_b, sizeof s_auth_b, argv[j + 1], _TRUNCATE);
                if (strcmp(argv[j], "--spki") == 0 && j + 1 < argc) strncpy_s(s_spki, sizeof s_spki, argv[j + 1], _TRUNCATE);
                if (strcmp(argv[j], "--rsim") == 0 && j + 1 < argc) { /* W395 */
                    strncpy_s(s_rsim_a, sizeof s_rsim_a, argv[j + 1], _TRUNCATE);
                    strncpy_s(s_rsim_b, sizeof s_rsim_b, argv[j + 1], _TRUNCATE);
                }
                if (strcmp(argv[j], "--rsim-a") == 0 && j + 1 < argc) strncpy_s(s_rsim_a, sizeof s_rsim_a, argv[j + 1], _TRUNCATE);
                if (strcmp(argv[j], "--rsim-b") == 0 && j + 1 < argc) strncpy_s(s_rsim_b, sizeof s_rsim_b, argv[j + 1], _TRUNCATE);
            }
            return tun_lobby_test(argv[i + 1], nd, sp);
        }
        if (strcmp(argv[i], "--punch") == 0 && i + 1 < argc) { /* W521: --punch host:port [--spki HEX] [--reps N] [--only NAME] */
            if (!loctun_available()) return tun_lab_off("--punch"); /* W907 */
            int j, reps = 2;
            const char *only = NULL;
            for (j = 1; j < argc - 1; j++) {
                if (strcmp(argv[j], "--spki") == 0) strncpy_s(s_spki, sizeof s_spki, argv[j + 1], _TRUNCATE);
                if (strcmp(argv[j], "--reps") == 0) reps = atoi(argv[j + 1]);
                if (strcmp(argv[j], "--only") == 0) only = argv[j + 1];
            }
            return tun_punch_lab(argv[i + 1], reps < 1 ? 1 : reps, only);
        }
        if (strcmp(argv[i], "--route") == 0 && i + 1 < argc) { /* W395 LOC-ROUTE */
            if (!loctun_available()) return tun_lab_off("--route"); /* W907 */
            int j, secs = 30, maxsw = -1;
            const char *ef = NULL, *el = NULL;
            for (j = 1; j < argc - 1; j++) {
                if (strcmp(argv[j], "--spki") == 0) strncpy_s(s_spki, sizeof s_spki, argv[j + 1], _TRUNCATE);
                if (strcmp(argv[j], "--rsim") == 0) {
                    strncpy_s(s_rsim_a, sizeof s_rsim_a, argv[j + 1], _TRUNCATE);
                    strncpy_s(s_rsim_b, sizeof s_rsim_b, argv[j + 1], _TRUNCATE);
                }
                if (strcmp(argv[j], "--rsim-a") == 0) strncpy_s(s_rsim_a, sizeof s_rsim_a, argv[j + 1], _TRUNCATE);
                if (strcmp(argv[j], "--rsim-b") == 0) strncpy_s(s_rsim_b, sizeof s_rsim_b, argv[j + 1], _TRUNCATE);
                if (strcmp(argv[j], "--secs") == 0) secs = atoi(argv[j + 1]);
                if (strcmp(argv[j], "--expect-first") == 0) ef = argv[j + 1];
                if (strcmp(argv[j], "--expect-final") == 0) el = argv[j + 1];
                if (strcmp(argv[j], "--max-switch") == 0) maxsw = atoi(argv[j + 1]);
            }
            if (secs < 5) secs = 5;
            return tun_route_test(argv[i + 1], secs, ef, el, maxsw);
        }
    }

    /* --- Init + Sicherheitsregeln --- */
    CHECK(locnet_init(&A, "127.0.0.21", 30000, "127.0.0.22:30000, 8.8.8.8, 127.0.0.23:35000, 1.2.3", 10, lg) == 1,
          "Instanz A startet");
    CHECK(A.npeers == 2, "oeffentliche Adresse 8.8.8.8 und Unsinn in loc_net_peers abgelehnt");
    CHECK(locnet_init(&B, "127.0.0.22", 30000, "127.0.0.21", 10, lg) == 1, "Instanz B startet");
    CHECK(locnet_init(&C, "127.0.0.21", 30000, "auto", 10, lg) == 0, "zweite Instanz mit gleicher Adresse abgelehnt");
    CHECK(locnet_init(&C, "8.8.8.8", 30000, "auto", 10, lg) == 0, "oeffentliche eigene Adresse abgelehnt");
    CHECK(locnet_ip_allowed(ip4("192.168.1.5")) && locnet_ip_allowed(ip4("10.1.2.3")) &&
              locnet_ip_allowed(ip4("172.20.0.1")) && !locnet_ip_allowed(ip4("172.32.0.1")) &&
              !locnet_ip_allowed(ip4("8.8.4.4")) && !locnet_ip_allowed(INADDR_BROADCAST),
          "Adressfilter Loopback/privat");

    t_camp_redirect(&A); /* W491 CAMP-CLIENT */
    t_crashtel(); /* W522 CRASH-TELEMETRY */
    t_crashtel746(); /* W746 INTEL-GPU-CRASH */
    TUN_GROUP(t_netrep); /* W496 NET-TELEMETRY */
    TUN_GROUP(t_hostmig); /* W520 HOSTMIG */
    TUN_GROUP(t_hostmig_live); /* W655 HOSTMIG-CAMP: Host-Wechsel in Xbox-Live-Lobbys */
    TUN_GROUP(t_startdrop); /* W728 LOC-STARTDROP (#225): Host-Abgang kurz nach dem Start trennt kein Mitglied mehr */
    t_hostmig_prog(); /* W520: Neuaufbau-Ablaeufe */
    t_hostmig_mem(); /* W540 HOSTMIG-MEM: Treiber im Lobby-Verteiler */

    /* --- Portabbildung --- */
    CHECK(locnet_port_out(&A, ip4("127.0.0.23"), 1202) == 35202, "Port 1202 -> Basis des Mitspielers");
    CHECK(locnet_port_in(&A, ip4("127.0.0.23"), 35202) == 1202, "Rueckabbildung 35202 -> 1202");
    CHECK(locnet_port_out(&A, ip4("127.0.0.22"), 1000) == 30000, "TCP 1000 -> 30000");
    CHECK(locnet_port_out(&A, ip4("127.0.0.22"), 80) == 80, "Port ausserhalb 1000-1999 unveraendert");

    /* --- System-Link-Suche (UDP 1201, Broadcast) --- */
    a1201 = game_udp(&A, 1201, IPPROTO_UDP);
    b1201 = game_udp(&B, 1201, IPPROTO_UDP);
    CHECK(a1201 != INVALID_SOCKET && b1201 != INVALID_SOCKET, "UDP 1201 an beiden Instanzen gebunden");
    {
        struct sockaddr_in me;
        int l = sizeof me;
        getsockname(a1201, (struct sockaddr *)&me, &l);
        CHECK(me.sin_addr.s_addr == ip4("127.0.0.21") && ntohs(me.sin_port) == 30201,
              "bind INADDR_ANY:1201 -> 127.0.0.21:30201 (nie alle Schnittstellen)");
    }
    {
        struct sockaddr_in bc = sa(INADDR_BROADCAST, 1201);
        memset(buf, 0, 0x14);
        buf[0] = 1; /* Typ 1: Suche */
        k = locnet_sendto(&A, a1201, buf, 0x14, 0, (struct sockaddr *)&bc, sizeof bc);
        CHECK(k == 0x14, "Broadcast-Suche gesendet");
    }
    k = poll_recvfrom(&B, b1201, buf, sizeof buf, &from);
    CHECK(k == 0x14 && buf[0] == 1, "B empfaengt die Suche");
    CHECK(from.sin_addr.s_addr == ip4("127.0.0.21") && ntohs(from.sin_port) == 1201,
          "Absender aus Spielsicht 127.0.0.21:1201");

    /* --- Host-Info (Typ 2, 100 B) mit XNADDR + XNKID/XNKEY --- */
    {
        struct sockaddr_in bc = sa(INADDR_BROADCAST, 1201);
        uint8_t kid[8], key[16];
        memset(buf, 0, 100);
        buf[0] = 2;
        locnet_create_key(kid, key);
        CHECK((kid[0] & 0xF0) == 0, "XNKID ist System-Link-Typ");
        memcpy(buf + 0x0C, kid, 8);
        memcpy(buf + 0x14, key, 16);
        locnet_xnaddr(&B, B.self_ip, (uint8_t *)buf + 0x24);
        k = locnet_sendto(&B, b1201, buf, 100, 0, (struct sockaddr *)&bc, sizeof bc);
        CHECK(k == 100, "Host-Info gesendet");
    }
    k = poll_recvfrom(&A, a1201, buf, sizeof buf, &from);
    CHECK(k == 100 && buf[0] == 2, "A empfaengt die Host-Info");
    memcpy(xna, buf + 0x24, sizeof xna);
    CHECK(locnet_xnaddr_ip(xna) == ip4("127.0.0.22"), "XNADDR -> IN_ADDR = Adresse von B");
    {
        uint8_t x2[LOCNET_XNADDR_SIZE];
        locnet_xnaddr(&A, ip4("127.0.0.22"), x2);
        CHECK(memcmp(x2, xna, sizeof xna) == 0, "XNetInAddrToXnAddr ist an beiden Enden gleich");
    }

    /* --- Beitritt (UDP 1202, Typ 3, 0x2C4 B) an die Host-Adresse --- */
    a1202 = game_udp(&A, 1202, IPPROTO_UDP);
    b1202 = game_udp(&B, 1202, IPPROTO_UDP);
    {
        struct sockaddr_in to = sa(locnet_xnaddr_ip(xna), 1202);
        memset(buf, 0x5A, 0x2C4);
        buf[0] = 3;
        buf[1] = 0;
        /* W339: Inhaltsregeln Stufe 2 - Gamertag mit NUL, Portrait im Bereich, Pilotname mit NUL */
        buf[0x1F] = 0;
        buf[0x20 + 5] = 0;
        buf[0x20 + 0x26] = 0;
        buf[0x20 + 0x27] = 0;
        buf[0x20 + 0x28 + 22] = 0;
        k = locnet_sendto(&A, a1202, buf, 0x2C4, 0, (struct sockaddr *)&to, sizeof to);
        CHECK(k == 0x2C4, "Beitrittsanfrage gesendet");
    }
    k = poll_recvfrom(&B, b1202, buf, sizeof buf, &from);
    CHECK(k == 0x2C4 && buf[0] == 3, "Host empfaengt die Beitrittsanfrage");
    CHECK(from.sin_addr.s_addr == A.self_ip && ntohs(from.sin_port) == 1202, "Antwortadresse 127.0.0.21:1202");
    memset(buf, 0, 0x308);
    buf[0] = 6; /* W334: Typ 6 (angenommen) hat 0x308 B - kuerzer verwirft der Gastfilter */
    k = locnet_sendto(&B, b1202, buf, 0x308, 0, (struct sockaddr *)&from, sizeof from);
    k = poll_recvfrom(&A, a1202, buf, sizeof buf, &from);
    CHECK(k == 0x308 && buf[0] == 6, "Antwort des Hosts kommt an");
    {
        LONG g0 = A.st.guard;
        struct sockaddr_in toA = sa(A.self_ip, 1202);
        k = locnet_sendto(&B, b1202, "\x06\x00", 2, 0, (struct sockaddr *)&toA, sizeof toA);
        k = poll_recvfrom(&A, a1202, buf, sizeof buf, &from);
        CHECK(k < 0 && A.st.guard > g0, "W334: Gastfilter in recvfrom - Typ 6 mit falscher Laenge erreicht das Spiel nie");
    }
    {
        /* W339: Zustandspruefung fuer UDP (0x38 nur von einem Absender mit Platz in der Spielertabelle, loc_net.c) */
        LONG g0 = A.st.guard;
        struct sockaddr_in toA = sa(A.self_ip, 1202);
        char f38[8] = {0x38, 0, 0, 0, 1, 0, 0, 0};
        locnet_set_udp_state_check(w339_reject_38);
        k = locnet_sendto(&B, b1202, f38, 8, 0, (struct sockaddr *)&toA, sizeof toA);
        k = poll_recvfrom(&A, a1202, buf, sizeof buf, &from);
        CHECK(k < 0 && A.st.guard > g0 && s_w339_from == B.self_ip,
              "W339: 0x38 von unbekanntem Absender verworfen (Zustandspruefung sieht die Absenderadresse)");
        locnet_set_udp_state_check(NULL);
        k = locnet_sendto(&B, b1202, f38, 8, 0, (struct sockaddr *)&toA, sizeof toA);
        k = poll_recvfrom(&A, a1202, buf, sizeof buf, &from);
        CHECK(k == 8 && buf[0] == 0x38, "W339: 0x38 ohne Zustandspruefung zugestellt (Gegenprobe)");
    }

    /* --- VDP 1203 (Protokoll 0xFE) --- */
    bvdp = game_udp(&B, 1203, 0xFE);
    CHECK(bvdp != INVALID_SOCKET, "VDP-Socket (0xFE) als UDP 1203");

    /* --- TCP 1000 (listen/connect/accept, wie FUN_0004E7C0) --- */
    {
        struct sockaddr_in l = sa(INADDR_ANY, 1000), to = sa(B.self_ip, 1000);
        int one = 1;
        u_long nb = 1;
        blis = locnet_socket(&B, AF_INET, SOCK_STREAM, IPPROTO_TCP);
        locnet_setsockopt(&B, blis, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, 4);
        CHECK(locnet_bind(&B, blis, (struct sockaddr *)&l, sizeof l) == 0, "TCP 1000 gebunden");
        CHECK(listen(blis, 5) == 0, "listen(5)");
        ioctlsocket(blis, (long)0x8004667E, &nb);
        acon = locnet_socket(&A, AF_INET, SOCK_STREAM, IPPROTO_TCP);
        CHECK(locnet_connect(&A, acon, (struct sockaddr *)&to, sizeof to) == 0, "connect zum Host");
    }
    bacc = INVALID_SOCKET;
    for (i = 0; i < 200 && bacc == INVALID_SOCKET; i++) {
        struct sockaddr_in r;
        int rl = sizeof r;
        bacc = locnet_accept(&B, blis, (struct sockaddr *)&r, &rl);
        if (bacc != INVALID_SOCKET) {
            CHECK(r.sin_addr.s_addr == A.self_ip, "accept meldet die Adresse von A");
        } else {
            Sleep(10);
        }
    }
    CHECK(bacc != INVALID_SOCKET, "Host nimmt die Verbindung an");
    memset(buf, 0, 26);
    buf[0] = 0x34; /* 0x34: 26 B je Tick und Peer */
    buf[4] = 1;
    k = locnet_sendto(&A, acon, buf, 26, 0, NULL, 0);
    CHECK(k == 26, "0x34-Rahmen ueber sendto(NULL) auf TCP");
    k = recv_all(bacc, buf, 26);
    CHECK(k == 26 && buf[0] == 0x34, "0x34-Rahmen vollstaendig");
    for (i = 0; i < (int)sizeof big; i++) {
        big[i] = (char)(i * 7);
    }
    big[0] = 0x22; /* W334: Typ 0x22 = 0x100C B */
    big[4] = 0; big[5] = 0x10; big[6] = 0; big[7] = 0; /* W339: Blocklaenge 0x1000 */
    big[1] = 0;
    k = send(bacc, big, sizeof big, 0);
    CHECK(k == (int)sizeof big, "0x100C-Rahmen gesendet");
    k = recv_all(acon, buf, (int)sizeof big);
    CHECK(k == (int)sizeof big && memcmp(buf, big, sizeof big) == 0, "0x100C-Rahmen vollstaendig und gleich");
    { /* W324: Typ-Merkliste zerlegt den TCP-Strom (zusammengelegte und geteilte Rahmen, LOC_RE1 §6.4) */
        static char fb[0x1A0 + 4 + 26];
#define SEEN(t) ((A.st.typ_seen[0][(t) >> 5] >> ((t) & 31)) & 1)
        memset(fb, 0x0F, sizeof fb); /* Inhalt sieht aus wie Typ 0x0F */
        fb[0] = 0x0E; fb[1] = 0;            /* 0x0E: 0x1A0 B */
        fb[0x1A0] = 0x0F; fb[0x1A1] = 0;    /* 0x0F: 4 B */
        fb[0x1A4] = 0x34; fb[0x1A5] = 0;    /* 0x34: 26 B */
        memset((void *)A.st.typ_seen, 0, sizeof A.st.typ_seen);
        locnet_note_stream(&A, acon, 0, fb, 100);
        CHECK(SEEN(0x0E) && !SEEN(0x0F), "Strom: Inhalt eines geteilten Rahmens zaehlt nicht als Typ");
        locnet_note_stream(&A, acon, 0, fb + 100, (int)sizeof fb - 100);
        CHECK(SEEN(0x0F) && SEEN(0x34), "Strom: zusammengelegte Rahmen einzeln erkannt (0x0F hinter 0x0E)");
#undef SEEN
    }

    /* --- nie ins Internet --- */
    {
        struct sockaddr_in pub = sa(ip4("8.8.8.8"), 1202);
        LONG d0 = A.st.drop;
        SOCKET t;
        k = locnet_sendto(&A, a1202, "x", 1, 0, (struct sockaddr *)&pub, sizeof pub);
        CHECK(k == 1 && A.st.drop == d0 + 1, "UDP an oeffentliche Adresse still verworfen");
        t = locnet_socket(&A, AF_INET, SOCK_STREAM, IPPROTO_TCP);
        pub = sa(ip4("8.8.8.8"), 1000);
        CHECK(locnet_connect(&A, t, (struct sockaddr *)&pub, sizeof pub) == SOCKET_ERROR &&
                  WSAGetLastError() == WSAEHOSTUNREACH,
              "connect an oeffentliche Adresse verweigert");
        closesocket(t);
    }

    /* --- QoS-Block (Aufbau wie FUN_0011F1C0 liest) --- */
    {
        uint8_t *q = (uint8_t *)locnet_qos_alloc(&A, 1, 8);
        CHECK(q && ((uint32_t *)q)[0] == 1 && (q[8] & 1) && !(q[8] & 4) && *(uint16_t *)(q + 0x14) == 10 &&
                  *(uint16_t *)(q + 0x16) == 10 && *(uint32_t *)(q + 0x18) >= 205200u,
              "XNQOS: COMPLETE, RTT 10 ms, Bandbreite >= 205200 bit/s");
        locnet_qos_free(q);
    }

    closesocket(a1201); closesocket(b1201); closesocket(a1202); closesocket(b1202); closesocket(bvdp);
    closesocket(acon); closesocket(bacc); closesocket(blis);
    locnet_shutdown(&A);
    locnet_shutdown(&B);

    /* --- auto: zwei Instanzen auf einem Rechner bekommen verschiedene Adressen --- */
    CHECK(locnet_init(&X1, "auto", 31000, "auto", 10, lg) == 1, "auto-Instanz 1");
    CHECK(locnet_init(&X2, "auto", 31000, "auto", 10, lg) == 1, "auto-Instanz 2");
    CHECK(X1.self_ip != X2.self_ip, "auto: verschiedene Loopback-Adressen");
    CHECK(X1.npeers == 7 && X2.npeers == 7, "auto: 7 Mitspieler-Adressen (127.0.0.2-9 ohne sich)");
    printf("auto-Adressen: %s", locnet_ip_str(X1.self_ip, ipb));
    printf(" / %s\n", locnet_ip_str(X2.self_ip, ipb));
    locnet_shutdown(&X1);
    locnet_shutdown(&X2);

    netsim_tests(); /* W322 */
    sec_unit_tests(); /* W334 */
    hle_recv_tests(); /* W334 */
    w350_tests();     /* W350 LOC-REJOIN */
    {
        /* W334: Vektoren am Standardort (Exe in harness/build/Release) */
        char vp[MAX_PATH], *sl;
        GetModuleFileNameA(NULL, vp, sizeof vp);
        sl = strrchr(vp, '\\');
        if (sl) *sl = 0;
        strcat_s(vp, sizeof vp, "\\..\\..\\..\\net\\tools\\sbt2_vectors.json");
        vector_tests(vp, 0);
    }
    /* W907: Transport-Gruppen einzeln (Notschalter-Bau: gezaehlt uebersprungen, s. tun_group) */
    TUN_GROUP(tun_tests); /* W324 */
    TUN_GROUP(tun_guard_tests); /* W329 */
    TUN_GROUP(w335_tests);      /* W335 NET-AUDIT */
    TUN_GROUP(w350_tun_tests);  /* W350 LOC-REJOIN */
    TUN_GROUP(w409_tun_tests);  /* W409 LOC-MESH-KICK */
    TUN_GROUP(w869_tests);      /* W869 ISSUE-251 */
    TUN_GROUP(w494_far_tun_tests); /* W494 LOC-FARPING: 350 ms + 2 % Burst-Verlust */
    TUN_GROUP(tun_lobby_guard_tests); /* W332 */
    TUN_GROUP(pub_tests);             /* W373 LOC-PUBLIC-LOBBY */
    TUN_GROUP(route_feed_tests);      /* W395 LOC-ROUTE */
    TUN_GROUP(w420_ver_tests);        /* W420 LOC-CLIPDUMP: Client-Version im HELLO */
    TUN_GROUP(w437_chat_tun_tests);   /* W437 LOC-CHAT: Chatkanal */
    TUN_GROUP(w440_mode_tun_tests);   /* W440 LOC-LOBBY-MODES: play_mode im Transport */
    TUN_GROUP(w443_tun_tests);        /* W443 LOC-LOBBY-LIST: Modus je Zeile der Suchliste */
    TUN_GROUP(w446_snchat_tun_tests); /* W446 STEELNET-CHAT: steelnet-Chat im Steuerkanal */
    TUN_GROUP(w500_resume_tests);     /* W500 LOBBY-RESUME: Fortsetzung der Steuerverbindung */
    TUN_GROUP(w487_gamertag_tests); /* W487 LIVE-GAMERTAG: Gamertag im welcome */
    TUN_GROUP(w826_hw_tests);       /* W826 HW-BIND: PC-Hash im hello, Ablehnung -> Gast */
    TUN_GROUP(w482_live_tun_tests);   /* W482 LIVE-MATCH: Live-Sessions im Transport */
    TUN_GROUP(w514_chat_tun_tests);   /* W514 ISSUE-112: Chatraum-Beitritt (Typ 4) und Handelstypen */
    TUN_GROUP(w790_avail_tun_tests);  /* W790 CAMP-AVAILABLE: Pilotenzahlen beim Hosten, camp_presence */
    w846_rule_tests();                /* W846 KAMP-K51/K42: Bot-Plaetze je Seite - Regeln (rein) */
    w846_menu_tests();                /* W846: menu_info "b" (lmi_parse, rein) */
    TUN_GROUP(w846_tun_tests);        /* W846: Transport */
    TUN_GROUP(w454_lan_tun_tests);    /* W454 LOC-LAN-MODE: LAN ohne steelnet */

    w824_campext_tests(); /* W824 KAMP-K04/K31/K32/K33: Erweiterungskanal (rein) */
    w824_map_tests();     /* W824 Nachbesserung: Karte wie AddUserPoint (mit SB_LOC_XBE gegen den Spielcode) */
    w824_frames_tests();  /* W824 N3: Antwortrahmen je Lesen neu gezaehlt */
    w824_job_tests();     /* W824 N4: Auftragsplatz, Abbruch gibt sofort frei */
    w824_server_vectors(); /* W824: Layout gegen sbcampaign master 08d9690 */
    w845_campnote_tests(); /* W845 KAMP-K34: Kaufablehnung und Beute aus VtAdd/VtCapture mitgelesen */
    w911_lobbykey_tests(); /* W911 CAMP-LOBBYKEY: SBMK im Regelkanal, lobby_key-Rahmen */
    w924_itemroll_tests(); /* W924 CAMP-ITEM-DROPS: item_roll-Rahmen, Urteil, Buchung */
    w920_lobbykey_tests(); /* W920 LOBBYKEY-HARDEN: Wiederholung/Aufgeben, Bruecke, verspaetetes SBMK */
    route_unit_tests(); /* W395 */
    w855_route_flap_tests(); /* W855 ISSUE-255 */
    w420_rule_tests(); /* W420 LOC-CLIPDUMP: Match-Regel */
    w668_roster_tests(); /* W668 BOT-NEXT: Bot-Liste des Hosts */
    w705_roster_tests(); /* W705 BOT-VTPICK: Einzel-VT/Preset, SBBT v2 */
    w440_las_tests();  /* W440 LOC-LOBBY-MODES: Durchsetzungsregel */
    w443_llv_tests();  /* W443 LOC-LOBBY-LIST: Zuordnung Zeile <-> Lobby */
    w541_unit_tests(); /* W541 MENU-WIDGET */
    w907_json_tests(); /* W907 OFF-SELFTEST: Mini-JSON-Leser als reines Modul */
    w454_lan_unit_tests(); /* W454 LOC-LAN-MODE: LAN-Kern */
    w519_hold_unit_tests(); /* W519 STALLHOLD: Stillstand im Spielstrom halten */
    w784_hitch_unit_tests(); /* W784 LS-HITCH-DESYNC: Haenger ohne Abgang */
    w555_solo_unit_tests(); /* W555 SOLO-MODE */
    w726_netwarn_unit_tests(); /* W726 NET-INDICATOR */
    pause_net_tests(); /* W357 */
    w724_ray_tests(); /* W724 LOC-GUARDPAGE */
    w740_vis_tests(); /* W740 LOC-RASTER-GUARD */
    w751_natclass_tests(); /* W751 PUNCH-DIAG */
    w752_wsel_tests(); /* W752 LOC-CRASH-67C55 */
    w873_wpreset_tests(); /* W873 LOADOUT-DEFAULTS */
    w879_table_tests(); /* W879 Community-Tabelle aus dem Repo */
    w854_gnd_tests(); /* W854 ISSUE-252 */
    w860_netmenu_tests(); /* W860 ISSUE-260 */
    w947_widget_net_tests(); /* W947 LOBBY-WIDGET-MODE (#273) */
    n2_bindack_tests(); /* Sicherheitspruefung 13.12. N2 (W856) */
    w760_commteam_tests(); /* W760 LOC-VTSEL-DROP */
    w788_pilots_tests(); /* W788 NET-PANEL-PILOTS: Einstufung, Marken, Paar-Info-Format */
    TUN_GROUP(w788_tun_tests); /* W788: Paar-Info Ende zu Ende (drei Transporte, Gegenprobe) */
    w878_port_tests();   /* W878 TEST-PORTS: Testports ausserhalb der Windows-Reservierungen */
    CHECK(loctun_available() ? s_skip == 0 : s_skip > 0, "W907: Transport-Gruppen nur ohne Transport uebersprungen");
    if (s_skip) /* W907: eigene Zeile, die Summenzeile bleibt im gewohnten Format */
        printf("loc_net_selftest: %d Transport-Gruppen uebersprungen (Notschalter-Bau ohne eigenen Transport)\n", s_skip);
    printf("loc_net_selftest: %d/%d OK\n", s_ok, s_n);
    return s_ok == s_n ? 0 : 1;
}
