/* loc_net.c - W286 LOC-SYSLINK: XNet-/Winsock-HLE fuer Line of Contact.
 *
 * LoC ruft fuer System Link 33 XNET-Einstiege (LOC_HOOKS.tsv, Status loc-hle).
 * Die spielseitigen Thunks ("mov ecx,[0x73AE88]; jmp impl" bzw. mit Frame)
 * werden per 5-Byte-JMP auf eigene stdcall-Handler umgelenkt (Originalbytes
 * werden vorher verglichen). Die Handler rufen loc_net_core.c (echte Host-
 * Sockets, nur Loopback/LAN, siehe dort). htons und __WSAFDIsSet bleiben
 * original (reine Rechenfunktionen, fd_set-Aufbau = Win32).
 * Argumentzahlen = "ret N"/4 der Thunks bzw. XDK-Signatur (Thunks mit Frame). */
#include "loc_net_core.h"
#include "loc_net.h"
#include "loc_netsim.h"
#include "loc_tun.h"
#include "hcfg.h"
#include "hlog.h"
#include "kernel_hle.h"
#include "guest_wx.h" /* W339 SEC-A3 */
#include "loc_guard.h"
#include "loc_lshook.h" /* W887: Lockstep-Mission, F11-Zahlen */
#include "loc_bot.h" /* W662: loc_bot_hud */
#include "loc_lsarb_game.h" /* W577: Lockstep-Zaehler fuer den Netzbericht */
#include "sb_pausenet.h" /* W357 */
#include "loc_assist.h" /* W440 LOC-LOBBY-MODES */
#include "sb_profile.h" /* W440: g_sba_loc */
#include "loc_chat.h" /* W474: lch_session_from */
#include "loc_live_hle.h" /* W479 LIVE-LOGON */
#include "loc_camp_bridge.h" /* W491 CAMP-CLIENT */
#include "sb_lang.h" /* W517: Hinweis Fortsetzung */
#include "notify.h" /* W787 NOTIFY (W517: Treffpunkt-Verbindung) */
#include "sb_mstone.h" /* W713 PROTON-DIAG: Meilenstein net */
#include "loc_netwarn_rule.h" /* W726 NET-INDICATOR */
#include "loc_netpilots.h" /* W788 NET-PANEL-PILOTS */
#include "loc_solo_rule.h" /* W834: lsolo_session (Solo bindet nur Loopback) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <intrin.h>

typedef uint32_t u32;

static locnet g_ln;
void loc_net_bye(void)
{
    loc_live_log_counts(1); /* W485 */
    loccamp_bridge_stop(); /* W491: Bruecke beenden, Zaehler ins Log */
    if (g_ln.tun) loctun_bye_all(g_ln.tun); /* W366 */
}
void loc_net_bye_crash(void) /* W519: Absturz im Netzspiel - nur Abmelden, hoechstens ~200 ms */
{
    if (g_ln.tun) loctun_bye_crash(g_ln.tun);
}
static volatile LONG s_first[40];

static void ln_log(const char *m)
{
    HLOG_I("%s", m);
}

/* W496 NET-TELEMETRY: Spielzustand fuer den Netzbericht (Transport-Thread, hoechstens 1x/s; nur Zaehler, keine Eingaben) */
extern volatile unsigned g_sb_gpu_vendor; /* d3d11_render.c: PCI-Hersteller-ID der benutzten GPU */
static int ln_game_info(loctun_game_info *o)
{
    memset(o, 0, sizeof *o);
    o->gpu_vendor = g_sb_gpu_vendor;
    o->npeers = loc_ls_npeers();
    o->in_mission = loc_ls_in_mission();
    {
        locnet_hold_stats hs; /* W519: Luecken im Spielstrom, gehaltene Stillstaende */
        int k;
        locnet_hold_get_stats(&hs);
        for (k = 0; k < 5; k++) o->st_gh[k] = (unsigned)hs.gh[k];
        o->st_holds = (unsigned)hs.holds;
        o->st_ok = (unsigned)hs.held_ok;
        o->st_cap = (unsigned)hs.held_cap;
        for (k = 0; k < 6; k++) o->st_gp[k] = (unsigned)hs.gp[k]; /* W707: nach Phase/Ursache */
        for (k = 0; k < 5; k++) o->st_gm[k] = (unsigned)hs.gm[k];
    }
    {
        unsigned ls[5]; /* W577: Lockstep-Zaehler (Aufholen, Pufferwechsel, Beinahe-Rauswuerfe) */
        loc_lsarb_counters(ls);
        o->ls_cu_n = ls[0];
        o->ls_cu_f = ls[1];
        o->ls_up = ls[2];
        o->ls_dn = ls[3];
        o->ls_near = ls[4];
    }
    return 1;
}

static void ln_first(int id, const char *name, u32 ra)
{
    if (id >= 0 && id < 40 && InterlockedExchange(&s_first[id], 1) == 0) {
        int e = WSAGetLastError();
        HLOG_I("LOCNET: %s erster Aufruf (Aufrufer 0x%X)", name, ra);
        WSASetLastError(e);
    }
}
#define FIRST(id, nm) ln_first(id, nm, (u32)(uintptr_t)_ReturnAddress())

static void ln_copy(u32 dst, const void *src, unsigned n)
{
    if (dst && src && n) {
        __try { memcpy((void *)(uintptr_t)dst, src, n); }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
}

/* ---------- XNet ---------- */
static u32 __stdcall ln_XNetStartup(u32 params)
{
    u32 p[3] = {0, 0, 0};
    if (params) {
        ln_copy((u32)(uintptr_t)p, (const void *)(uintptr_t)params, 12);
    }
    HLOG_I("LOCNET: XNetStartup (Parameter %08X %08X %08X) -> 0 (Aufrufer 0x%X)", p[0], p[1], p[2],
           (u32)(uintptr_t)_ReturnAddress());
    return 0;
}
static u32 __stdcall ln_WSAStartup(u32 ver, u32 data)
{
    static const u32 zero[100];
    FIRST(1, "WSAStartup");
    if (data) {
        uint16_t v[2];
        ln_copy(data, zero, 400);
        v[0] = (uint16_t)ver;
        v[1] = 0x0202;
        ln_copy(data, v, 4);
    }
    return 0;
}
static u32 __stdcall ln_XNetCleanup(void) { FIRST(2, "XNetCleanup"); return 0; }
static u32 __stdcall ln_WSACleanup(void) { FIRST(3, "WSACleanup"); return 0; }
static u32 __stdcall ln_XNetGetEthernetLinkStatus(void)
{
    FIRST(4, "XNetGetEthernetLinkStatus (-> Kabel verbunden, 100 MBit, voll duplex)");
    return 0x0Bu; /* ACTIVE | 100MBPS | FULL_DUPLEX */
}
static u32 __stdcall ln_XNetGetTitleXnAddr(u32 pxna)
{
    uint8_t x[LOCNET_XNADDR_SIZE];
    FIRST(5, "XNetGetTitleXnAddr");
    locnet_xnaddr(&g_ln, g_ln.self_ip, x);
    ln_copy(pxna, x, sizeof x);
    return 0x06u; /* ETHERNET | STATIC */
}
static u32 __stdcall ln_XNetRandom(u32 pb, u32 cb)
{
    uint8_t t[256];
    FIRST(6, "XNetRandom");
    while (cb > 0) {
        unsigned k = cb > sizeof t ? (unsigned)sizeof t : cb;
        locnet_random(t, k);
        ln_copy(pb, t, k);
        pb += k;
        cb -= k;
    }
    return 0;
}
static u32 __stdcall ln_XNetCreateKey(u32 pkid, u32 pkey)
{
    uint8_t kid[8], key[16];
    FIRST(7, "XNetCreateKey");
    locnet_create_key(kid, key);
    ln_copy(pkid, kid, 8);
    ln_copy(pkey, key, 16);
    return 0;
}
static u32 __stdcall ln_XNetRegisterKey(u32 pkid, u32 pkey)
{
    FIRST(8, "XNetRegisterKey");
    if (pkid) {
        ln_copy((u32)(uintptr_t)g_ln.kid, (const void *)(uintptr_t)pkid, 8);
    }
    if (pkey) {
        ln_copy((u32)(uintptr_t)g_ln.key, (const void *)(uintptr_t)pkey, 16);
    }
    g_ln.key_set = 1;
    return 0;
}
static u32 __stdcall ln_XNetUnregisterKey(u32 pkid) { (void)pkid; FIRST(9, "XNetUnregisterKey"); return 0; }
static u32 __stdcall ln_XNetXnAddrToInAddr(u32 pxna, u32 pkid, u32 pina)
{
    uint8_t x[LOCNET_XNADDR_SIZE];
    u32 ip;
    (void)pkid;
    FIRST(10, "XNetXnAddrToInAddr");
    memset(x, 0, sizeof x);
    if (pxna) {
        ln_copy((u32)(uintptr_t)x, (const void *)(uintptr_t)pxna, sizeof x);
    }
    ip = locnet_xnaddr_ip(x);
    if (!ip || !locnet_ip_allowed(ip)) {
        char b[16];
        HLOG_W("LOCNET: XNetXnAddrToInAddr: Adresse %s nicht lokal -> WSAEINVAL", locnet_ip_str(ip, b));
        return WSAEINVAL;
    }
    {
        /* W334 (SECURITY.md §6.5): Adressen aus Spielrahmen (XNADDR-Liste 0x13, Spielertabellen) nur, wenn sie die
         * eigene oder die eines verbundenen Mitspielers sind - sonst Fehler, nie eine fremde Adresse herausgeben.
         * W548 (#120/#141, SECURITY.md §61): baut der Transport gerade eine Mitspieler-Verbindung auf (Beitritt, Relay
         * nach gescheitertem Durchstich), wartet locnet_addr_resolve begrenzt darauf - sonst setzt der Wrapper 0x4E1D0
         * Lobby-Zustand 0x52 ("cannot connect to Xbox Live", B = Lobby verlassen, A = Troubleshooter). */
        static volatile LONG warned, waitlog;
        char b[16];
        int waited = -1;
        int ok = locnet_addr_resolve(&g_ln, ip, &waited);
        if (waited >= 0 && InterlockedIncrement(&waitlog) <= 16)
            HLOG_I("LOCNET: XNetXnAddrToInAddr: Verbindung zu %s im Aufbau - %d ms gewartet -> %s", locnet_ip_str(ip, b),
                   waited, ok ? "steht" : "nicht rechtzeitig (WSAEINVAL)");
        if (!ok) {
            if (InterlockedIncrement(&warned) <= 8)
                HLOG_W("LOCNET: XNetXnAddrToInAddr: %s ist kein verbundener Mitspieler -> WSAEINVAL", locnet_ip_str(ip, b));
            return WSAEINVAL;
        }
    }
    ln_copy(pina, &ip, 4);
    return 0;
}
static u32 __stdcall ln_XNetInAddrToXnAddr(u32 ina, u32 pxna, u32 pkid)
{
    uint8_t x[LOCNET_XNADDR_SIZE];
    FIRST(11, "XNetInAddrToXnAddr");
    locnet_xnaddr(&g_ln, ina, x);
    ln_copy(pxna, x, sizeof x);
    if (pkid) {
        ln_copy(pkid, g_ln.kid, 8);
    }
    return 0;
}
static u32 __stdcall ln_XNetUnregisterInAddr(u32 ina) { (void)ina; FIRST(12, "XNetUnregisterInAddr"); return 0; }
static u32 __stdcall ln_XNetConnect(u32 ina) { (void)ina; FIRST(13, "XNetConnect"); return 0; }
static u32 __stdcall ln_XNetGetConnectStatus(u32 ina)
{
    (void)ina;
    FIRST(14, "XNetGetConnectStatus");
    return 2u; /* XNET_CONNECT_STATUS_CONNECTED */
}
/* W485 LIVE-QOS: XNQOS-Block im Live-Modus. Ziele 0..cxna-1 = Hosts/Mitspieler (XNADDR-Zeigerliste apxna),
 * danach cina Dienste (Dienst 6 = steelnet). RTT je Ziel aus dem Transport (loctun_qos_target/_service), Bitrate je
 * Weg >= 205 200 bit/s, alle Eintraege COMPLETE. Freigabe wie bisher mit locnet_qos_free (free). */
static void *ln_qos_live(u32 cxna, u32 apxna, u32 cina, u32 probes)
{
    static volatile LONG logged;
    loclive_qos_val v[LOCLIVE_QOS_MAX_TARGETS];
    unsigned n = cxna + cina, i;
    uint32_t sz;
    uint8_t *q;
    if (n == 0) n = 1;
    if (n > LOCLIVE_QOS_MAX_TARGETS) n = LOCLIVE_QOS_MAX_TARGETS;
    for (i = 0; i < n; i++) {
        v[i].src = LOCLIVE_QOS_SRC_NONE;
        v[i].rtt_min = v[i].rtt_med = LOCLIVE_QOS_RTT_DEFAULT;
        if (i < cxna) {
            u32 px = 0;
            uint8_t x[LOCNET_XNADDR_SIZE];
            uint32_t ip;
            memset(x, 0, sizeof x);
            ln_copy((u32)(uintptr_t)&px, (const void *)(uintptr_t)(apxna + 4u * i), 4);
            if (px) ln_copy((u32)(uintptr_t)x, (const void *)(uintptr_t)px, sizeof x);
            ip = locnet_xnaddr_ip(x);
            if (ip && ip == g_ln.self_ip) {
                v[i].src = LOCLIVE_QOS_SRC_DIRECT;
                v[i].rtt_min = v[i].rtt_med = 1;
            } else if (g_ln.tun) {
                loctun_qos_target(g_ln.tun, ip, &v[i]);
            }
        } else if (g_ln.tun) {
            loctun_qos_service(g_ln.tun, &v[i]);
        }
    }
    sz = 8u + LOCLIVE_QOS_INFO_SIZE * n;
    q = (uint8_t *)calloc(1, sz);
    if (!q) return NULL;
    loclive_qos_block(q, sz, probes, v, n);
    loc_live_qos_note(cxna, cina, probes, v, n, InterlockedIncrement(&logged));
    return q;
}

static u32 __stdcall ln_XNetQosListen(u32 pkid, u32 pb, u32 cb, u32 bps, u32 flags)
{
    (void)pkid; (void)pb; (void)cb;
    if (InterlockedExchange(&s_first[15], 1) == 0) {
        HLOG_I("LOCNET: XNetQosListen erster Aufruf (Flags 0x%X)", flags);
    }
    if (loc_live_active()) { /* W485: Host meldet Bereitschaft (ENABLE|SET_BITSPERSEC) bzw. Freigabe (0x10) */
        loc_live_count(LLC_QOS_LISTEN);
        loc_live_qos_listen(flags, bps);
    }
    return 0;
}
static u32 __stdcall ln_XNetQosLookup(u32 cxna, u32 apxna, u32 apkid, u32 apkey, u32 cina, u32 aina, u32 asvc,
                                      u32 probes, u32 bps, u32 flags, u32 hev, u32 ppq)
{
    void *q;
    u32 v;
    (void)apxna; (void)apkid; (void)apkey; (void)aina; (void)asvc; (void)bps; (void)flags; (void)hev;
    if (InterlockedExchange(&s_first[16], 1) == 0) {
        HLOG_I("LOCNET: XNetQosLookup erster Aufruf (%u Peers, %u Dienste, %u Proben) -> RTT %d ms", cxna, cina,
               probes, g_ln.rtt_ms);
    }
    if (loc_live_active()) loc_live_count(LLC_QOS_LOOKUP); /* W485 */
    if (loc_live_active()) { /* W485 LIVE-QOS: je Ziel echte Werte des Transports (System Link unveraendert) */
        q = ln_qos_live(cxna, apxna, cina, probes);
    } else {
        q = locnet_qos_alloc(&g_ln, cxna + cina, probes);
    }
    if (!q) {
        return WSAENOBUFS;
    }
    v = (u32)(uintptr_t)q;
    ln_copy(ppq, &v, 4);
    return 0;
}
static u32 __stdcall ln_XNetQosRelease(u32 q)
{
    FIRST(17, "XNetQosRelease");
    if (loc_live_active()) loc_live_count(LLC_QOS_RELEASE); /* W485 */
    locnet_qos_free((void *)(uintptr_t)q);
    return 0;
}

/* ---------- Winsock ---------- */
static u32 __stdcall ln_socket(u32 af, u32 type, u32 proto)
{
    SOCKET s = locnet_socket(&g_ln, (int)af, (int)type, (int)proto);
    int e = WSAGetLastError();
    HLOG_I("LOCNET: socket(%u,%u,%u) -> 0x%X (Aufrufer 0x%X)", af, type, proto, (u32)s,
           (u32)(uintptr_t)_ReturnAddress());
    WSASetLastError(e);
    return (u32)s;
}
static void lsh_forget(SOCKET s); /* W519 */
static u32 __stdcall ln_closesocket(u32 s)
{
    FIRST(18, "closesocket");
    lsh_forget((SOCKET)s); /* W519 */
    return (u32)locnet_closesocket(&g_ln, (SOCKET)s);
}
static u32 __stdcall ln_ioctlsocket(u32 s, u32 cmd, u32 argp)
{
    FIRST(19, "ioctlsocket");
    return (u32)ioctlsocket((SOCKET)s, (long)cmd, (u_long *)(uintptr_t)argp);
}
static u32 __stdcall ln_setsockopt(u32 s, u32 level, u32 opt, u32 val, u32 len)
{
    FIRST(20, "setsockopt");
    return (u32)locnet_setsockopt(&g_ln, (SOCKET)s, (int)level, (int)opt, (const char *)(uintptr_t)val, (int)len);
}
static u32 __stdcall ln_bind(u32 s, u32 a, u32 len)
{
    if (loc_live_active() && a && len >= 8) { /* W501: System-Link-Suchport 1201 im Live-Fluss = Spiel ist in System Link */
        struct sockaddr_in sa;
        memset(&sa, 0, sizeof sa);
        ln_copy((u32)(uintptr_t)&sa, (const void *)(uintptr_t)a, 8);
        if (sa.sin_family == AF_INET && ntohs(sa.sin_port) == 1201) loc_live_syslink_seen();
    }
    return (u32)locnet_bind(&g_ln, (SOCKET)s, (const struct sockaddr *)(uintptr_t)a, (int)len);
}
static u32 __stdcall ln_connect(u32 s, u32 a, u32 len)
{
    return (u32)locnet_connect(&g_ln, (SOCKET)s, (const struct sockaddr *)(uintptr_t)a, (int)len);
}
static u32 __stdcall ln_listen(u32 s, u32 backlog)
{
    int r;
    FIRST(21, "listen");
    r = listen((SOCKET)s, (int)backlog);
    if (r == 0) {
        static LONG s_lis_n;
        int stv = -1;
        InterlockedExchange(&g_ln.tcp_listen, (LONG)s); /* W409: Spiel lauscht (TCP 1000) */
        { /* W869 */
            DWORD tk = GetTickCount();
            InterlockedExchange(&g_ln.listen_ms, (LONG)(tk ? tk : 1u));
        }
        __try {
            const uint8_t *g = *(const uint8_t *const *)(uintptr_t)0x361708u;
            if (g) stv = g[0x15];
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            stv = -1;
        }
        /* W869 DIAG (#251): Beginn des Lauschens, je Lauf begrenzt (Matchstart/Lobbywechsel erzeugen je eine Zeile) */
        if (InterlockedIncrement(&s_lis_n) <= 64) {
            if (stv >= 0)
                HLOG_I("LOCNET: eigenes Spiel lauscht auf TCP 1000 (Lobby-Zustand 0x%02X)", (unsigned)stv);
            else
                HLOG_I("LOCNET: eigenes Spiel lauscht auf TCP 1000 (Lobby-Zustand ?)");
        }
    }
    return (u32)r;
}
static u32 __stdcall ln_accept(u32 s, u32 a, u32 plen)
{
    return (u32)locnet_accept(&g_ln, (SOCKET)s, (struct sockaddr *)(uintptr_t)a, (int *)(uintptr_t)plen);
}
/* ---------- W519 STALLHOLD: kurze Stillstaende im Spielstrom halten (loc_net_core.h) ----------
 * Das Spiel fragt je Platz mit select (ein Socket, Wartezeit 0) ab (FUN_00053B20). Bleibt der Strom eines Mitspielers
 * still, waehrend der Transport nur einen Stau sieht, meldet ln_select ihn als lesbar (recv: WSAEWOULDBLOCK) - der
 * Stillezaehler des Spiels bleibt 0, der Lockstep wartet wie bisher (keine erfundenen Eingaben). Dazu bleibt der
 * Eingabe-Stauzaehler [0x306900] (FUN_0001D4C0: > 600 Abfragen = eigene Mission endet) waehrend des Haltens unter der
 * Grenze. Nur online (Treffpunkt + eigener Transport); LAN/System Link und SB unveraendert. Nur Zaehler/Adressen im Log. */
#define LSH_STALL 0x306900u  /* Eingabe-Stauzaehler (Abfragen ohne alle Eingaben) */
#define LSH_ACTIVE 0x306830u /* Lockstep-Aktiv-Maske (Mission) */
#define LSH_NC 16
static SOCKET s_lsh_s[LSH_NC];
static uint32_t s_lsh_vip[LSH_NC];
static ULONGLONG s_lsh_chk[LSH_NC]; /* "kein Mitspieler": erneut pruefen ab (Verbindung kann spaeter stehen) */
static volatile LONG s_lsh_clamped;

static uint32_t lsh_vip_of(SOCKET s)
{
    int i, fr = -1;
    struct sockaddr_in pa;
    int pl = sizeof pa;
    uint32_t vip = 0;
    for (i = 0; i < LSH_NC; i++) {
        if (s_lsh_s[i] == s) {
            if (s_lsh_vip[i] || GetTickCount64() < s_lsh_chk[i]) return s_lsh_vip[i];
            s_lsh_s[i] = 0; /* neu pruefen (hoechstens alle 2 s je Socket) */
            fr = i;
            break;
        }
        if (fr < 0 && s_lsh_s[i] == 0) fr = i;
    }
    memset(&pa, 0, sizeof pa);
    if (getpeername(s, (struct sockaddr *)&pa, &pl) == 0 && pa.sin_family == AF_INET &&
        loctun_is_peer(g_ln.tun, pa.sin_addr.s_addr)) {
        char ipb[16];
        vip = pa.sin_addr.s_addr;
        HLOG_I("LOCSTALL: Spielstrom von %s erkannt (Stillstand wird bis %d s gehalten)", locnet_ip_str(vip, ipb),
               g_cfg.loc_stall_hold);
    }
    if (fr >= 0) { /* auch "kein Mitspieler" merken (erneute Pruefung fruehestens nach 2 s) */
        s_lsh_s[fr] = s;
        s_lsh_vip[fr] = vip;
        s_lsh_chk[fr] = GetTickCount64() + 2000u;
    }
    return vip;
}

static void lsh_forget(SOCKET s)
{
    int i;
    for (i = 0; i < LSH_NC; i++) {
        if (s_lsh_s[i] == s) s_lsh_s[i] = 0;
    }
}

static int lsh_peer(uint32_t vip, void *ctx)
{
    (void)ctx;
    return loctun_peer_stall(g_ln.tun, vip, NULL);
}

static int lsh_select(u32 r, u32 w, u32 x, u32 tv, SOCKET s0, int ret)
{
    fd_set *rd = (fd_set *)(uintptr_t)r;
    uint32_t vip;
    locnet_hold_stats a, b;
    int fake, real_rd;
    char ipb[16];
    (void)w;
    (void)x;
    (void)tv;
    if (ret < 0) return ret;
    real_rd = ret > 0 && FD_ISSET(s0, rd);
    vip = lsh_vip_of(s0);
    if (!vip) return ret;
    locnet_hold_set_phase(loc_ls_in_mission() ? LNH_PH_MISSION : LNH_PH_OUT); /* W707: Phase der Luecken */
    locnet_hold_get_stats(&a);
    fake = locnet_hold_poll(s0, vip, GetTickCount64(), real_rd, lsh_peer, NULL);
    locnet_hold_get_stats(&b);
    { /* W707: jede beendete Luecke >= 2,5 s mit Phase und Ursache (nur Codes/Zahlen) */
        static const char *const k_ph[4] = {"Mission", "Uebergang (Laden/Start/Ende)", "ausserhalb (Lobby/Menue/Debriefing)",
                                            "Host-Wechsel"};
        static const char *const k_ca[3] = {"unbekannt", "Leitung still (Transport hoerte nichts)",
                                            "Spiel des Mitspielers stand (Transport hoerte ihn)"};
        LONG ga = a.gh[0] + a.gh[1] + a.gh[2] + a.gh[3] + a.gh[4], gb = b.gh[0] + b.gh[1] + b.gh[2] + b.gh[3] + b.gh[4];
        if (gb != ga && b.last_ph >= 0 && b.last_ph < 4 && b.last_cause >= 0 && b.last_cause < 3)
            HLOG_I("LOCSTALL: Luecke im Spielstrom von %s vorbei nach %ld ms - Phase %s, Ursache %s", locnet_ip_str(vip, ipb),
                   b.last_ms, k_ph[b.last_ph], k_ca[b.last_cause]);
    }
    if (b.holds != a.holds) {
        int age = -1, ps = loctun_peer_stall(g_ln.tun, vip, &age);
        HLOG_W("LOCSTALL: Spielstrom von %s still - Stillstand wird gehalten (Transport %s, letztes Paket vor %d ms, "
               "Obergrenze %d s)", locnet_ip_str(vip, ipb), ps == 1 ? "hoert ihn" : "still", age, g_cfg.loc_stall_hold);
    }
    if (b.held_ok != a.held_ok)
        HLOG_I("LOCSTALL: Spielstrom von %s wieder da nach %ld ms Stillstand (gehalten, Stauzaehler %ld mal begrenzt) - Match "
               "laeuft weiter", locnet_ip_str(vip, ipb), b.last_ok_ms, s_lsh_clamped);
    if (b.held_cap != a.held_cap)
        HLOG_W("LOCSTALL: Stillstand %s erreicht die Obergrenze - Original-Grenze des Spiels laeuft (Abgang in ~10 s)",
               locnet_ip_str(vip, ipb));
    if (b.held_gone != a.held_gone)
        HLOG_W("LOCSTALL: Stillstand %s nicht mehr gehalten - Abgang gemeldet bzw. Verbindung beendet", locnet_ip_str(vip, ipb));
    if (!fake) return ret;
    FD_ZERO(rd);
    FD_SET(s0, rd);
    __try { /* Mission: Eingabe-Stauzaehler unter der Grenze halten (0x15 = Hinweis des Spiels bleibt) */
        if (*(volatile u32 *)(uintptr_t)LSH_ACTIVE != 0u && *(volatile u32 *)(uintptr_t)LSH_STALL > 0x15u) {
            *(volatile u32 *)(uintptr_t)LSH_STALL = 0x15u;
            InterlockedIncrement(&s_lsh_clamped);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return 1;
}

static u32 __stdcall ln_select(u32 nfds, u32 r, u32 w, u32 x, u32 tv)
{
    SOCKET s0 = 0;
    int ret;
    FIRST(22, "select");
    if (r && locnet_hold_enabled()) { /* W519: genau ein Socket, nur Lesen (Abfrage des Spiels) */
        const fd_set *rd = (const fd_set *)(uintptr_t)r;
        if (rd->fd_count == 1 && (!w || ((const fd_set *)(uintptr_t)w)->fd_count == 0) &&
            (!x || ((const fd_set *)(uintptr_t)x)->fd_count == 0))
            s0 = rd->fd_array[0];
    }
    ret = select((int)nfds, (fd_set *)(uintptr_t)r, (fd_set *)(uintptr_t)w, (fd_set *)(uintptr_t)x,
                 (const struct timeval *)(uintptr_t)tv);
    if (s0) ret = lsh_select(r, w, x, tv, s0, ret);
    return (u32)ret;
}
/* W339 TEST (loc_crash_test=N, Standard 0): N s nach Beginn der Netzsitzung im Spiel-Thread eine Ausnahme im
 * Gastkontext ausloesen - prueft "Absturz = Ende" (Erwartung: LOCSEC-Zeile, Absturzbericht, Exitcode 39).
 * Modus 0: Schreibzugriff auf Adresse 0 aus privatem, ausfuehrbarem Code (wie eingeschleuster Code).
 * Modus 1: Sprung in eine beschreibbare Gast-Datenseite (W^X: Ausfuehrungsfehler; ohne W^X liefe das RET durch und
 * die Zeile "W^X wirkt NICHT" erscheint - Gegenprobe). */
static void ln_crash_test(void)
{
    static ULONGLONG t0;
    static volatile LONG fired;
    if (g_cfg.loc_crash_test <= 0 || !g_locnet_session || fired) return;
    if (!t0) {
        t0 = GetTickCount64();
        return;
    }
    if (GetTickCount64() - t0 < (ULONGLONG)g_cfg.loc_crash_test * 1000u) return;
    if (InterlockedExchange(&fired, 1)) return;
    if (g_cfg.loc_crash_test_mode == 1) {
        uint32_t a = guest_wx_data_probe_addr();
        volatile uint8_t *p;
        uint8_t save;
        if (!a) {
            HLOG_W("LOCTEST: keine verwaltete Gast-Datenseite (W^X aus) - Sprung in Daten waere ungeschuetzt, entfaellt");
            return;
        }
        p = (volatile uint8_t *)(uintptr_t)(a + 0xFF0u);
        HLOG_W("LOCTEST: Sprung in Gast-Datenseite 0x%08X (erwartet: Ausnahme, Sitzung beendet)", a + 0xFF0u);
        hlog_flush();
        save = *p;
        *p = 0xC3; /* ret */
        ((void(__cdecl *)(void))(uintptr_t)p)();
        *p = save;
        HLOG_E("LOCTEST: Gast-Datenseite war ausfuehrbar - W^X wirkt NICHT");
        return;
    }
    {
        static const uint8_t code[] = { 0xC7, 0x05, 0, 0, 0, 0, 0x39, 0x03, 0, 0, 0xC3 }; /* mov dword [0], 0x339; ret */
        DWORD old;
        uint8_t *p = (uint8_t *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!p) return;
        memcpy(p, code, sizeof code);
        VirtualProtect(p, 4096, PAGE_EXECUTE_READ, &old);
        HLOG_W("LOCTEST: Schreibfehler aus privatem Code (erwartet: Sitzung beendet)");
        hlog_flush();
        ((void(__cdecl *)(void))(uintptr_t)p)();
        HLOG_E("LOCTEST: Ausnahme wurde fortgesetzt - Absturz = Ende wirkt NICHT");
    }
}

static u32 __stdcall ln_recv(u32 s, u32 buf, u32 len, u32 flags)
{
    int r;
    FIRST(23, "recv");
    ln_crash_test(); /* W339 TEST, Standard aus */
    r = locnet_recv(&g_ln, (SOCKET)s, (char *)(uintptr_t)buf, (int)len, (int)flags); /* W334: Gastfilter */
    if (r > 0) {
        int e = WSAGetLastError();
        InterlockedIncrement(&g_ln.st.rx);
        locnet_note_stream(&g_ln, (SOCKET)s, 0, (const char *)(uintptr_t)buf, r);
        WSASetLastError(e);
    }
    return (u32)r;
}
static u32 __stdcall ln_recvfrom(u32 s, u32 buf, u32 len, u32 flags, u32 from, u32 pfl)
{
    FIRST(24, "recvfrom");
    ln_crash_test(); /* W339 TEST, Standard aus (das Spiel liest auch TCP ueber recvfrom) */
    return (u32)locnet_recvfrom(&g_ln, (SOCKET)s, (char *)(uintptr_t)buf, (int)len, (int)flags,
                                (struct sockaddr *)(uintptr_t)from, (int *)(uintptr_t)pfl);
}
static u32 __stdcall ln_send(u32 s, u32 buf, u32 len, u32 flags)
{
    int r;
    FIRST(25, "send");
    if (g_ln.sim) { /* W322: ueber die Verzoegerungsstufe */
        return (u32)locnet_send(&g_ln, (SOCKET)s, (const char *)(uintptr_t)buf, (int)len, (int)flags);
    }
    r = send((SOCKET)s, (const char *)(uintptr_t)buf, (int)len, (int)flags);
    if (r > 0) {
        int e = WSAGetLastError();
        InterlockedIncrement(&g_ln.st.tx);
        locnet_note_stream(&g_ln, (SOCKET)s, 1, (const char *)(uintptr_t)buf, r);
        WSASetLastError(e);
    }
    return (u32)r;
}
static u32 __stdcall ln_sendto(u32 s, u32 buf, u32 len, u32 flags, u32 to, u32 tolen)
{
    FIRST(26, "sendto");
    return (u32)locnet_sendto(&g_ln, (SOCKET)s, (const char *)(uintptr_t)buf, (int)len, (int)flags,
                              (const struct sockaddr *)(uintptr_t)to, (int)tolen);
}
/* XOnlineStartup (Bibliothek) startet den Live-Stapel ueber den XNet-Kontext [0x73AE88],
 * den nur das echte XnInit anlegt (W286A: Schreibzugriff 0x175C7B auf [0+0xAEC]).
 * System Link braucht Live nicht -> S_OK ohne Live-Stapel. */
static u32 __stdcall ln_XOnlineStartup(u32 params)
{
    (void)params;
    FIRST(27, "XOnlineStartup (-> S_OK, ohne Live-Stapel)");
    return 0;
}
static u32 __stdcall ln_XOnlineCleanup(void) { FIRST(28, "XOnlineCleanup"); return 0; }
static u32 __stdcall ln_WSAGetLastError(void)
{
    return (u32)WSAGetLastError();
}

/* ---------- Installation ---------- */
typedef struct ln_hook {
    u32 va;
    uint8_t expect[8];
    void *handler;
    const char *name;
} ln_hook;

#define TH(b5) {0x8B, 0x0D, 0x88, 0xAE, 0x73, 0x00, 0xE9, b5} /* mov ecx,[0x73AE88]; jmp */
#define FR {0x55, 0x8B, 0xEC, 0x8B, 0x0D, 0x88, 0xAE, 0x73}  /* push ebp; mov ebp,esp; mov ecx,[..] */
static const ln_hook k_hooks[] = {
    {0x119610u, {0xE9, 0xA0, 0xE7, 0x00, 0x00, 0xCC, 0xCC, 0xCC}, (void *)ln_XNetGetEthernetLinkStatus, "XNetGetEthernetLinkStatus"},
    {0x17070Fu, TH(0x59), (void *)ln_XNetRandom, "XNetRandom"},
    {0x17071Au, TH(0x1B), (void *)ln_XNetCreateKey, "XNetCreateKey"},
    {0x170725u, TH(0x21), (void *)ln_XNetRegisterKey, "XNetRegisterKey"},
    {0x170730u, TH(0x27), (void *)ln_XNetUnregisterKey, "XNetUnregisterKey"},
    {0x17073Bu, {0x8B, 0x0D, 0x88, 0xAE, 0x73, 0x00, 0x85, 0xC9}, (void *)ln_XNetXnAddrToInAddr, "XNetXnAddrToInAddr"},
    {0x170774u, FR, (void *)ln_XNetQosListen, "XNetQosListen"},
    {0x170783u, FR, (void *)ln_XNetQosLookup, "XNetQosLookup"},
    {0x17079Fu, TH(0x1C), (void *)ln_XNetQosRelease, "XNetQosRelease"},
    {0x1707AAu, TH(0xDB), (void *)ln_XNetGetTitleXnAddr, "XNetGetTitleXnAddr"},
    {0x1707B5u, TH(0x71), (void *)ln_socket, "socket"},
    {0x1707C0u, TH(0x10), (void *)ln_closesocket, "closesocket"},
    {0x1707D6u, TH(0x08), (void *)ln_ioctlsocket, "ioctlsocket"},
    {0x1707E1u, FR, (void *)ln_setsockopt, "setsockopt"},
    {0x1707F0u, TH(0x41), (void *)ln_bind, "bind"},
    {0x1707FBu, TH(0xBA), (void *)ln_connect, "connect"},
    {0x170806u, TH(0x16), (void *)ln_listen, "listen"},
    {0x170811u, TH(0x9F), (void *)ln_accept, "accept"},
    {0x17081Cu, FR, (void *)ln_select, "select"},
    {0x170845u, TH(0x3B), (void *)ln_recv, "recv"},
    {0x17085Fu, FR, (void *)ln_recvfrom, "recvfrom"},
    {0x17086Eu, TH(0xFE), (void *)ln_send, "send"},
    {0x170888u, FR, (void *)ln_sendto, "sendto"},
    {0x1708F1u, {0x8B, 0x0D, 0x88, 0xAE, 0x73, 0x00, 0x85, 0xC9}, (void *)ln_XNetInAddrToXnAddr, "XNetInAddrToXnAddr"},
    {0x170908u, TH(0x96), (void *)ln_XNetUnregisterInAddr, "XNetUnregisterInAddr"},
    {0x170913u, TH(0x9C), (void *)ln_XNetConnect, "XNetConnect"},
    {0x17091Eu, TH(0xA2), (void *)ln_XNetGetConnectStatus, "XNetGetConnectStatus"},
    {0x170B2Fu, {0x33, 0xC0, 0x50, 0x50, 0x50, 0xFF, 0x74, 0x24}, (void *)ln_XNetStartup, "XNetStartup"},
    {0x170B46u, {0xFF, 0x74, 0x24, 0x08, 0xFF, 0x74, 0x24, 0x08}, (void *)ln_WSAStartup, "WSAStartup"},
    {0x170C34u, {0x6A, 0x00, 0x68, 0x88, 0xAE, 0x73, 0x00, 0xE8}, (void *)ln_XNetCleanup, "XNetCleanup"},
    {0x170C41u, {0x6A, 0x01, 0x68, 0x88, 0xAE, 0x73, 0x00, 0xE8}, (void *)ln_WSACleanup, "WSACleanup"},
    {0x170CD1u, {0xE9, 0xB4, 0xA0, 0xFB, 0xFF, 0x8B, 0x4C, 0x24}, (void *)ln_WSAGetLastError, "WSAGetLastError"},
    {0x157FE4u, {0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x90, 0x01, 0x00}, (void *)ln_XOnlineStartup, "XOnlineStartup"},
    {0x1580CFu, {0x53, 0x56, 0x33, 0xDB, 0xB8, 0x00, 0x00, 0x00}, (void *)ln_XOnlineCleanup, "XOnlineCleanup"},
};

/* W297: Netz-Zustand fuer LoC-Testfolgen (loc_steps): 0 = nicht bereit. */
/* Netz-Kern (NULL = Netz aus). */
struct locnet *loc_net_core(void) { return g_ln.ready ? &g_ln : NULL; }

/* W375 TEST: Testfolgen ueber mehrere Runden - Typ-Merkliste und Zaehler fuer acc>=/con>= neu (Missionsende). */
static long s_tst_acc0, s_tst_con0;
void loc_net_test_rearm(void)
{
    int i, k;
    for (i = 0; i < 2; i++)
        for (k = 0; k < 8; k++) InterlockedExchange(&g_ln.st.typ_seen[i][k], 0);
    s_tst_acc0 = g_ln.st.accepts;
    s_tst_con0 = g_ln.st.connects;
}

/* W643 (Solo-Test): Mission laeuft = Spieltick [0x3070F4] hat sich in der letzten Sekunde geaendert (steht in Lobby und
 * Menues). Allein im System Link (Solo) sendet das Spiel keinen 0x34-Rahmen ueber das Netz - ohne dieses Merkmal
 * blieben Pfeil hoch/runter die ganze Mission beim Menue-Pad (Zielhebel y fest, W297). */
static int ln_tick_running(DWORD now)
{
    static volatile LONG s_tk, s_tk_ms;
    LONG tk = 0, at;
    __try {
        tk = (LONG)*(volatile const u32 *)(uintptr_t)0x3070F4u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    if (tk != s_tk) {
        InterlockedExchange(&s_tk, tk);
        InterlockedExchange(&s_tk_ms, tk ? (LONG)(now | 1u) : 0);
    }
    at = s_tk_ms;
    return at && (LONG)(now - (DWORD)at) < 1000;
}

int loc_net_test_state(long *accepts, long *connects, int out, unsigned typ)
{
    if (!g_ln.ready) {
        return 0;
    }
    if (accepts) *accepts = g_ln.st.accepts - s_tst_acc0; /* W375: ab der letzten Neuvorlage (Runde) */
    if (connects) *connects = g_ln.st.connects - s_tst_con0;
    if (typ < 256) {
        return (g_ln.st.typ_seen[out ? 1 : 0][typ >> 5] >> (typ & 31)) & 1 ? 2 : 1;
    }
    if (typ == 512) { /* Lockstep aktiv: eigener 0x34-Rahmen bzw. (W643) Spieltick in der letzten Sekunde */
        LONG t = g_ln.st.last34_ms;
        DWORD now = GetTickCount();
        if (t && (LONG)(now - (DWORD)t) < 1000) return 3;
        return ln_tick_running(now) ? 3 : 1;
    }
    return 1;
}

/* W339 SEC-A3 (BERICHT_M2 "W339: SEC-A3", LOC_RE1 §6.6): Typ 0x38 (UDP 1202, 8 B) -> FUN_00055F40 schreibt
 * Rahmen+4 nach P[slot]+0x48 mit slot = FUN_00050DD0(Absender G+0x98): Suche ueber die belegten Plaetze
 * (FUN_0004F5A0: XNADDR T[i] = G+0xA8+i*0x300 nicht null) nach P[i]+0x24 == Absender; ohne Treffer liefert sie 0xFF
 * und FUN_00055F40 schreibt ungeprueft nach P+0xFF*0x300+0x48 und (&DAT_0038FA42)[0xFF*8] (FUN_00069D60). Darum:
 * 0x38 nur von einem Absender, der in der Spielertabelle steht - genau die Suche des Spiels, vorher. */
static int ln_udp_state(uint16_t gp, const uint8_t *d, int n, uint32_t from_ip)
{
    int ok = 0;
    if (gp != 1202 || n < 2 || ((unsigned)d[0] | ((unsigned)d[1] << 8)) != 0x38) return 1;
    __try {
        uint32_t G = *(volatile const uint32_t *)(uintptr_t)0x361708u;
        uint32_t P = *(volatile const uint32_t *)(uintptr_t)0x3116B0u;
        int i, k;
        if (G && P) {
            for (i = 0; i < 10 && !ok; i++) {
                const volatile uint32_t *t = (const volatile uint32_t *)(uintptr_t)(G + 0xA8u + (uint32_t)i * 0x300u);
                uint32_t nz = 0;
                for (k = 0; k < 9; k++) nz |= t[k];
                if (nz && *(volatile const uint32_t *)(uintptr_t)(P + (uint32_t)i * 0x300u + 0x24u) == from_ip) ok = 1;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = 0;
    }
    return ok;
}

/* W339 SEC-A3: Blockpuffer 0x20/0x2E. FUN_000569D0 (0x20) und FUN_00056770 (0x2E) haengen Rahmen+4 = n Byte an einen
 * laufenden Versatz in einem 0x5040-B-Puffer an (0x20: Puffer FUN_001095E0(1, G+0xDE29), Versatz G+0xDE54+idx*8+4,
 * Puffer angelegt mit 0x5040 B ueber 0x109730; 0x2E: Puffer conn*0x5040 + DAT_00581BEC (FUN_000A2130), Versatz
 * [*(0x37A4D8) + conn*0x14 + 0x10]) und pruefen die Summe nicht (0x20 erst NACH dem Kopieren). Der Gastfilter
 * begrenzt n zustandslos auf die Nutzlast 0x1000; hier, an der Aufrufstelle im Spielverteiler FUN_000533F0, prueft
 * ein Wrapper mit dem Spielzustand "Versatz + n <= 0x5040". Verstoss: Rahmen nicht verarbeiten, Spiel-TCP-Socket
 * dieses Mitspielers trennen (wie ein Gastfilter-Verstoss). */
typedef int(__cdecl *ln_frame_handler)(uint32_t frame, int conn, int arg3);
#define LN_BLK_SIZE 0x5040u

static int ln_blk_violation(int conn, int typ)
{
    static volatile LONG logged;
    SOCKET sk = INVALID_SOCKET;
    __try {
        uint32_t tab = *(volatile const uint32_t *)(uintptr_t)0x3116ACu;
        if (tab && conn >= 0 && conn < 10) sk = (SOCKET) * (volatile const uint32_t *)(uintptr_t)(tab + (uint32_t)conn * 0x10u + 4u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        sk = INVALID_SOCKET;
    }
    if (InterlockedIncrement(&logged) <= 8) {
        HLOG_W("LOCGUARD: Spiel-TCP Verstoss Blockpuffer (Typ 0x%02X, Platz %d) - Verbindung getrennt", typ, conn);
    }
    if (sk != INVALID_SOCKET && sk != 0) locnet_guard_kill(&g_ln, sk, LGUARD_V_CONTENT);
    return 1; /* Rahmen gilt als verarbeitet (nichts kopiert) */
}

static int __cdecl ln_hk_blk20(uint32_t frame, int conn, int arg3)
{
    int bad = 0;
    __try {
        uint32_t G = *(volatile const uint32_t *)(uintptr_t)0x361708u;
        if (*(volatile const char *)(uintptr_t)(G + 0x15u) == '?') { /* nur in diesem Zustand kopiert das Original */
            int idx = *(volatile const signed char *)(uintptr_t)(G + 0xDE29u);
            uint32_t n = *(volatile const uint32_t *)(uintptr_t)(frame + 4u), off;
            if (idx < 0 || idx > 9) {
                bad = 1; /* FUN_001095E0(1, idx): Tabelle 0x130 + (idx + 5) * 4 mit 15 Plaetzen */
            } else {
                off = *(volatile const uint32_t *)(uintptr_t)(G + 0xDE54u + (uint32_t)idx * 8u + 4u);
                bad = n > 0x1000u || off > LN_BLK_SIZE || n > LN_BLK_SIZE - off;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        bad = 1;
    }
    if (bad) return ln_blk_violation(conn, 0x20);
    return ((ln_frame_handler)(uintptr_t)0x569D0u)(frame, conn, arg3);
}

static int __cdecl ln_hk_blk2e(uint32_t frame, int conn, int arg3)
{
    int bad = 0;
    __try {
        uint32_t st = *(volatile const uint32_t *)(uintptr_t)0x37A4D8u;
        uint32_t n = *(volatile const uint32_t *)(uintptr_t)(frame + 4u), off;
        if (conn < 0 || conn > 9 || !st) {
            bad = 1;
        } else {
            off = *(volatile const uint32_t *)(uintptr_t)(st + (uint32_t)conn * 0x14u + 0x10u);
            bad = n > 0x1000u || off > LN_BLK_SIZE || n > LN_BLK_SIZE - off;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        bad = 1;
    }
    if (bad) return ln_blk_violation(conn, 0x2E);
    return ((ln_frame_handler)(uintptr_t)0x56770u)(frame, conn, arg3);
}

/* call rel32 an site von target auf fn umbiegen (nur wenn die Bytes passen). */
static int ln_patch_call(uint32_t site, uint32_t target, void *fn, const char *name)
{
    uint8_t *p = (uint8_t *)(uintptr_t)site;
    DWORD old;
    int32_t rel;
    if (p[0] != 0xE8) {
        HLOG_E("LOCBYTES LOCNET %s @0x%X: kein call - Hook fehlt", name, site);
        return 0;
    }
    memcpy(&rel, p + 1, 4);
    if ((uint32_t)(site + 5u + (uint32_t)rel) != target) {
        HLOG_E("LOCBYTES LOCNET %s @0x%X: Ziel passt nicht - Hook fehlt", name, site);
        return 0;
    }
    rel = (int32_t)((uint32_t)(uintptr_t)fn - (site + 5u));
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    memcpy(p + 1, &rel, 4);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return 1;
}

int loc_net_install(void)
{
    unsigned i, n = (unsigned)(sizeof k_hooks / sizeof k_hooks[0]);
    if (!g_cfg.loc_net) {
        HLOG_I("LOCNET: aus (loc_net=0) - Netz meldet \"nicht bereit\" wie W275");
        sb_ms_mark(SB_MS_NET, SB_MSS_SKIP, 0); /* W713 */
        return 0;
    }
    for (i = 0; i < n; i++) { /* erst alles pruefen, dann patchen */
        if (memcmp((const void *)(uintptr_t)k_hooks[i].va, k_hooks[i].expect, 8) != 0) {
            HLOG_E("LOCBYTES LOCNET %s @0x%X: Byte-Mismatch - ABBRUCH (exit 7)", k_hooks[i].name, k_hooks[i].va);
            hlog_close();
            ExitProcess(7);
        }
    }
    {
        /* W324 LOC-NETPLAY: mit eigenem Transport kommen die Mitspieler vom Transport; mit Treffpunkt eine
         * zufaellige virtuelle Adresse (eindeutig auch zwischen Rechnern). Ohne loc_transport=udp wie bisher. */
        int udp = _stricmp(g_cfg.loc_transport, "udp") == 0;
        const char *addr = g_cfg.loc_net_addr;
        if (udp && (g_cfg.loc_lobby[0] || g_cfg.loc_lan) && _stricmp(addr, "auto") == 0) { /* W454: auch LAN */
            addr = "random";
        }
        if (!locnet_init(&g_ln, addr, g_cfg.loc_net_port, udp ? "none" : g_cfg.loc_net_peers, g_cfg.loc_net_rtt,
                         ln_log)) {
            sb_ms_mark(SB_MS_NET, SB_MSS_FAIL, (unsigned)WSAGetLastError()); /* W713 */
            return 0;
        }
        { /* W713 PROTON-DIAG: Meilenstein "net" - Code Bit 0 = UDP IPv4, Bit 1 = UDP IPv6 (Socket anlegbar) */
            unsigned bits = 0;
            int fam;
            for (fam = 0; fam < 2; fam++) {
                SOCKET sk = socket(fam ? AF_INET6 : AF_INET, SOCK_DGRAM, IPPROTO_UDP);
                if (sk != INVALID_SOCKET) {
                    bits |= 1u << fam;
                    closesocket(sk);
                }
            }
            sb_ms_mark(SB_MS_NET, (bits & 1u) ? SB_MSS_OK : SB_MSS_FAIL, bits);
            HLOG_I("LOCNET: Sockets UDP IPv4 %s, IPv6 %s (W713)", (bits & 1u) ? "ok" : "FEHLT", (bits & 2u) ? "ok" : "fehlt");
        }
    }
    locnet_set_udp_state_check(ln_udp_state); /* W339 SEC-A3 */
    {
        /* W339 SEC-A3: Blockpuffer-Pruefung an den Aufrufstellen im Spielverteiler (fail closed: ohne Hook kein Netz) */
        int ok20 = ln_patch_call(0x5374Au, 0x569D0u, (void *)ln_hk_blk20, "blk20");
        int ok2e = ln_patch_call(0x5363Cu, 0x56770u, (void *)ln_hk_blk2e, "blk2e");
        if (!ok20 || !ok2e) {
            HLOG_E("LOCNET: Blockpuffer-Hooks fehlen - Netz aus (fail closed)");
            locnet_shutdown(&g_ln);
            return 0;
        }
        HLOG_I("LOCNET: Inhaltsregeln Stufe 2 aktiv (Gastfilter + 0x38-Absender + Blockpuffer 0x20/0x2E)");
    }
    g_ln.fin_pass = g_cfg.loc_net_leave_reset ? 0 : 1; /* W350: Abgang als Verbindungsreset */
    g_ln.nodelay = g_cfg.loc_net_nodelay ? 1 : 0; /* W322: TCP_NODELAY auf den Spiel-Verbindungen */
    g_ln.col_diag = g_cfg.loc_col_diag; /* W897 2c DIAG: LOCCOLNET (Ausstattungsrahmen 0x0E/0x30) */
    if (g_cfg.loc_netsim[0]) { /* W322 LOC-NETLAT (DIAG/TEST, Standard aus) */
        locnetsim_cfg sc;
        char err[96];
        if (locnetsim_parse(g_cfg.loc_netsim, &sc, err, (int)sizeof err)) {
            if (!sc.nagle_set) {
                sc.nagle = g_ln.nodelay ? 0 : 1; /* Modell folgt dem echten Socket */
            }
            g_ln.sim = locnetsim_start(&sc, ln_log);
            /* QoS wie gemessen: mindestens die Strecken-RTT (Startverzoegerung des Spiels); mit Transport misst
             * dieser selbst (W324) */
            if (g_ln.sim && _stricmp(g_cfg.loc_transport, "udp") != 0 && sc.rtt_ms + 2.0 * sc.jitter_ms > g_ln.rtt_ms) {
                g_ln.rtt_ms = (int)(sc.rtt_ms + 2.0 * sc.jitter_ms + 0.5);
                HLOG_I("LOCNETSIM: QoS-RTT -> %d ms (Strecke)", g_ln.rtt_ms);
            }
        } else if (err[0]) {
            HLOG_W("LOCNETSIM: loc_netsim=\"%s\" ungueltig (%s) - Stufe aus", g_cfg.loc_netsim, err);
        }
    }
    if (_stricmp(g_cfg.loc_transport, "udp") == 0) { /* W324 LOC-NETPLAY */
        loctun_cfg tc;
        const char *od = getenv("SB_OUT_DIR");
        loctun_cfg_default(&tc);
        tc.port = (uint16_t)(g_cfg.loc_transport_port > 0 && g_cfg.loc_transport_port < 65536 ? g_cfg.loc_transport_port : 0);
        tc.proxy_base = (uint16_t)g_cfg.loc_transport_proxy;
        tc.red_fixed = g_cfg.loc_transport_red;
        tc.gap_ms = g_cfg.loc_transport_gap;
        tc.hold_ms = g_cfg.loc_transport_hold;
        tc.qos_reserve_ms = g_cfg.loc_transport_qos;
        tc.nodirect = g_cfg.loc_transport_nodirect;
        tc.pair_info = g_cfg.loc_net_pairs; /* W788 */
        strcpy_s(tc.netcut_file, sizeof tc.netcut_file, g_cfg.loc_test_netcut); /* W366 TEST */
        tc.route_auto = g_cfg.loc_route;                                      /* W395 */
        tc.open_hold_ms = g_cfg.loc_transport_open_hold < 0 ? 0 : g_cfg.loc_transport_open_hold > 10000 ? 10000
                                                                : g_cfg.loc_transport_open_hold; /* W409 */
        tc.open_hold_start_ms = g_cfg.loc_transport_open_hold_start < 0 ? 0 : g_cfg.loc_transport_open_hold_start > 10000
                                    ? 10000 : g_cfg.loc_transport_open_hold_start; /* W869 */
        tc.test_refuse_ms = g_cfg.loc_test_open_refuse;                       /* W409 TEST */
        strcpy_s(tc.route_sim, sizeof tc.route_sim, g_cfg.loc_route_sim);   /* W395 TEST */
        tc.allow_public = g_cfg.loc_lobby[0] ? 1 : 0;
        strncpy_s(tc.peers, sizeof tc.peers, g_cfg.loc_transport_peers, _TRUNCATE);
        strncpy_s(tc.lobby, sizeof tc.lobby, g_cfg.loc_lobby, _TRUNCATE);
        strncpy_s(tc.room, sizeof tc.room, g_cfg.loc_lobby_room, _TRUNCATE);
        strncpy_s(tc.pilot, sizeof tc.pilot, g_cfg.loc_lobby_pilot, _TRUNCATE);
        strncpy_s(tc.role, sizeof tc.role, g_cfg.loc_lobby_role, _TRUNCATE);
        strncpy_s(tc.relays, sizeof tc.relays, g_cfg.loc_relays, _TRUNCATE);
        strncpy_s(tc.code, sizeof tc.code, g_cfg.loc_lobby_code, _TRUNCATE); /* W334 */
        strncpy_s(tc.vis, sizeof tc.vis, g_cfg.loc_lobby_vis, _TRUNCATE);   /* W373 */
        strncpy_s(tc.spki, sizeof tc.spki, g_cfg.loc_lobby_spki, _TRUNCATE);
        strcpy_s(tc.play_mode, sizeof tc.play_mode, g_cfg.loc_play_mode == LAS_ARCADE ? "arcade" : "sim"); /* W440 */
        tc.join_delay_ms = g_cfg.loc_lobby_join_delay;                      /* W446 TEST */
        tc.ipv6 = g_cfg.loc_ipv6;                                            /* W521 */
        tc.punch_legacy = g_cfg.loc_punch_legacy;                            /* W521 TEST */
        tc.host_mig = g_cfg.loc_host_migration;                              /* W520 */
        tc.auto_host = g_cfg.loc_host_migration && g_cfg.loc_auto_host && g_cfg.loc_hostmig_rebuild; /* W520; W523: nur TEST/0.7.0 */
        tc.cut_s = g_cfg.loc_lobby_cut;                                      /* W500 TEST */
        tc.cut_mode = g_cfg.loc_lobby_cut_mode;
        tc.live = g_cfg.loc_live ? 1 : 0;                                    /* W482 LIVE-MATCH */
        tc.lan = g_cfg.loc_lan && !g_cfg.loc_lobby[0];                       /* W454 LOC-LAN-MODE */
        tc.lan_port = (uint16_t)g_cfg.loc_lan_port;
        strncpy_s(tc.lan_room, sizeof tc.lan_room, g_cfg.loc_lan_room, _TRUNCATE);
        strncpy_s(tc.lan_pass, sizeof tc.lan_pass, g_cfg.loc_lan_pass, _TRUNCATE);
        SecureZeroMemory(g_cfg.loc_lan_pass, sizeof g_cfg.loc_lan_pass);
        strncpy_s(tc.lan_targets, sizeof tc.lan_targets, g_cfg.loc_lan_targets, _TRUNCATE);
        /* W831: Testlaeufe (SB_NO_USERCFG, wie hcfg/Overlay) binden im LAN ohne Ziele nur Loopback - keine Firewall-
         * Abfrage, kein Broadcast ins Heimnetz; der Launcher setzt SB_NO_USERCFG nie fuer das Spieler-Spiel. */
        tc.lan_test = GetEnvironmentVariableA("SB_NO_USERCFG", NULL, 0) > 0;
        /* W834: Solo (Launcher "Solo test": loc_lan=1 + loc_solo_start=1, eigener Zufallsraum ohne Mitspieler) bindet
         * ebenso nur Loopback - kein Broadcast, keine Schnittstellen-Suche, keine Firewall-Abfrage beim Spieler */
        tc.lan_solo = lsolo_session(g_cfg.loc_solo_start, g_cfg.loc_lobby[0] != 0, g_cfg.loc_live != 0);
        _snprintf_s(tc.status_path, sizeof tc.status_path, _TRUNCATE, "%s%sloc_net_status.txt", od ? od : "",
                    od ? "/" : "");
        tc.net_report = g_cfg.net_report == 1;  /* W496: nur mit Zustimmung (W757: ohne Treffpunkt nur Absturz-Teil) */
        strncpy_s(tc.netrep_dir, sizeof tc.netrep_dir, hcfg_out_dir(), _TRUNCATE); /* Warteschlange/Laufmarke */
        tc.perf_report = g_cfg.perf_report == 2; /* W768: Leistungsberichte des vorigen Laufs am Treffpunkt senden (erst nach der Vorschau im Launcher) */
        tc.gpu_vendor = g_sb_gpu_vendor;
        g_ln.tun = loctun_start(&tc, &g_ln, g_ln.sim, ln_log);
        if (g_ln.tun) loctun_set_game_fn(g_ln.tun, ln_game_info); /* W496 */
        g_ln.xna_wait_ms = g_cfg.loc_xnaddr_wait_ms; /* W548 */
        /* W519, W784: jeder Betrieb mit eigenem Transport (Treffpunkt, LAN-Modus, feste Mitspieler), nicht nur online -
         * sonst entfernt die Stille-Regel des Spiels (> 200 Abfragen) nach einem Haenger auf jedem Client lokal und zu
         * verschiedenen Ticks den jeweils anderen (Aktiv-Maske 0x3FD gegen 0x3FE) -> Lockstep laeuft auseinander */
        if (locnet_hold_cap_for(g_ln.tun != NULL, g_cfg.loc_stall_hold) > 0) {
            locnet_hold_config(2500, locnet_hold_cap_for(g_ln.tun != NULL, g_cfg.loc_stall_hold), 10000);
            HLOG_I("LOCSTALL: Stillstaende im Spielstrom werden bis %d s gehalten (ab 2,5 s Stille, danach Original-Grenze "
                   "10 s; loc_stall_hold=0 = aus)", g_cfg.loc_stall_hold);
        }
        if (!g_ln.tun) {
            HLOG_W("LOCTUN: Transport nicht gestartet - keine Mitspieler (loc_transport=tcp fuer System Link)");
        }
    }
    for (i = 0; i < n; i++) {
        uint8_t *p = (uint8_t *)(uintptr_t)k_hooks[i].va;
        intptr_t rel = (uint8_t *)k_hooks[i].handler - (p + 5);
        DWORD old;
        VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
        p[0] = 0xE9;
        memcpy(p + 1, &rel, 4);
        VirtualProtect(p, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 5);
    }
    HLOG_I("LOCNET: %u XNet-/Winsock-Einstiege umgelenkt (Bytevergleich ok)", n);
    if (g_cfg.loc_live) { /* W479 LIVE-LOGON: XOnline-HLE, steelnet als Live-Dienst (Standard aus) */
        if (!g_ln.tun || !g_cfg.loc_lobby[0])
            HLOG_W("LOCLIVE: loc_live=1 braucht Treffpunkt (loc_lobby) und eigenen Transport (loc_transport=udp) - Logon wird fehlschlagen");
        loc_live_install(g_ln.tun);
    }
    return 1;
}

/* W350 LOC-REJOIN (DIAG, loc_net_diag=1): Verbindungstabelle C = *(0x3116AC), 10 Eintraege zu 16 Byte
 * (Byte 0: Bit 0 belegt, Bit 1 verbunden; +4 Socket; +8 Stillezaehler, LOC_RE1 §6.3), Spielzustand G = *(0x361708):
 * G+0xA4/G+0xA5 Spieler je Seite, G+0x5174/G+0x5175 Gesamtzaehler (FUN_000511E0 zaehlt sie beim Entfernen herunter).
 * Zeile nur bei Aenderung, hoechstens 400. Keine Namen, keine Rahmeninhalte. */
static volatile LONG s_ln_relink; /* W726: Treffpunkt-Verbindung wird neu aufgebaut (W517 Zustand 1) */
void loc_net_lobby_frame(unsigned f)
{
    static u32 prev[5];
    static int n;
    static int s_relink;
    u32 cur[5] = {0, 0, 0, 0, 0};
    /* W517 HOSTRESUME: Treffpunkt-Verbindung abgerissen -> Hinweis "Reconnecting" statt stiller Trennung (erst nach 3 s,
     * kurze Luecken bleiben unsichtbar); danach "wieder verbunden" bzw. "gescheitert". Mitspieler bleiben verbunden. */
    if (g_ln.tun && (f & 15u) == 0) {
        int r = loctun_relink_state(g_ln.tun);
        if (r != s_relink) {
            wchar_t t1[160], t2[240];
            s_relink = r;
            InterlockedExchange(&s_ln_relink, r);
            if (r == 1) {
                sb_lang_w("loc.relink_t", t1, 160);
                sb_lang_w("loc.relink_d", t2, 240);
            } else if (r == 2) {
                sb_lang_w("loc.relink_ok_t", t1, 160);
                sb_lang_w("loc.relink_ok_d", t2, 240);
            } else if (r == 3) {
                sb_lang_w("loc.relink_fail_t", t1, 160);
                sb_lang_w("loc.relink_fail_d", t2, 240);
            }
            /* W787: ein Schluessel - "wieder verbunden"/"gescheitert" ersetzt "Reconnecting" an Ort und Stelle */
            if (r == 1) notify_post(NF_WARN, "net.relink", t1, t2, 0, NF_F_STICKY);
            else if (r == 2) notify_post(NF_INFO, "net.relink", t1, t2, 7000u, NF_F_GOOD);
            else if (r == 3) notify_post(NF_PROBLEM, "net.relink", t1, t2, 9000u, 0);
            else notify_clear("net.relink");
        }
    }
    /* W519 STALLHOLD: der Hinweis "Waiting for <Pilot> ..." (gehaltener Stillstand) ist seit W726 Teil des Netz-Hinweises
     * (loc_netwarn.c, Daten aus loc_net_warn_sample) - eine Stelle, keine Doppelanzeige. */
    /* W373 LOC-PUBLIC-LOBBY (LOC_BOOT §49.2, B): Host-Zustand fuer oeffentliche Lobbys alle 8 Bilder - Lobby-Zustand
     * G+0x15 (0x22/0x23 = Match angeboten, wartet auf Beitritte), S = G+0x5624 (Lager A/B, Sitze A/B, Modus, Mission,
     * Bestaetigung, Option), Spieler je Seite G+0xA4/A5. Nur Werte; der Transport prueft sie vor dem Veroeffentlichen. */
    if (g_ln.tun && (f & 7u) == 0) {
        LONG w0 = 0, w1 = 0, w2 = 0, hx[5] = {0, 0, 0, 0, 0};
        __try {
            const uint8_t *g = *(const uint8_t *const *)(uintptr_t)0x361708u;
            static const uint32_t va[5] = {0x307280u, 0x3067D4u, 0x3071C8u, 0x73AD00u, 0x73ACDCu}; /* W540 Regel-Menue */
            int k;
            for (k = 0; k < 5; k++) hx[k] = *(volatile const LONG *)(uintptr_t)va[k];
            if (g) {
                const uint8_t *s = g + 0x5624;
                w0 = (LONG)((u32)s[0] | ((u32)s[1] << 8) | ((u32)s[2] << 16) | ((u32)s[3] << 24));
                w1 = (LONG)((u32)s[4] | ((u32)s[5] << 8) | ((u32)s[6] << 16) | ((u32)s[7] << 24));
                w2 = (LONG)((u32)g[0x15] | ((u32)g[0xA4] << 8) | ((u32)g[0xA5] << 16) | 0x1000000u);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            w2 = 0;
        }
        InterlockedExchange(&g_ln.pub_w[2], 0); /* ungueltig, waehrend die Felder wechseln */
        InterlockedExchange(&g_ln.pub_w[0], w0);
        InterlockedExchange(&g_ln.pub_w[1], w1);
        {
            int k;
            for (k = 0; k < 5; k++) InterlockedExchange(&g_ln.pub_w[3 + k], hx[k]);
        }
        InterlockedExchange(&g_ln.pub_w[2], w2);
        { /* W869: Spielschleife lebt (0 = nie geschrieben, daher 0 -> 1; kein |1: sonst liegt der Wert bis 1 ms in der Zukunft) */
            DWORD tk = GetTickCount();
            InterlockedExchange(&g_ln.pub_ms, (LONG)(tk ? tk : 1u));
        }
    }
    if (!g_cfg.loc_net_diag || n >= 400) return;
    { /* W409 DIAG: Lobby-Zustand G+0x15 und Lauschsocket TCP 1000 (G+0x5160 != -1) bei jeder Aenderung */
        static int st_prev = -1, ls_prev = -1, st_n;
        int stv = -1, lsv = -1;
        __try {
            const uint8_t *g = *(const uint8_t *const *)(uintptr_t)0x361708u;
            if (g) {
                stv = g[0x15];
                lsv = *(const int32_t *)(g + 0x5160) != -1;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            stv = -1;
        }
        if (stv >= 0 && (stv != st_prev || lsv != ls_prev) && st_n < 400) {
            st_n++;
            HLOG_I("LOCLSTATE: Bild %u Zustand 0x%02X (vorher 0x%02X) TCP-1000-Lauschsocket %s", f, (unsigned)stv,
                   (unsigned)(st_prev & 0xFF), lsv ? "offen" : "zu");
            st_prev = stv;
            ls_prev = lsv;
        }
    }
    __try {
        const uint8_t *c = *(const uint8_t *const *)(uintptr_t)0x3116ACu;
        const uint8_t *g = *(const uint8_t *const *)(uintptr_t)0x361708u;
        int i;
        if (c) {
            for (i = 0; i < 10; i++) {
                if (c[i * 16] & 1) cur[0] |= 1u << i;
                if (c[i * 16] & 2) cur[1] |= 1u << i;
            }
        }
        if (g) {
            cur[2] = g[0xA4];
            cur[3] = g[0xA5];
            cur[4] = (u32)g[0x5174] | ((u32)g[0x5175] << 8);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }
    if (!memcmp(cur, prev, sizeof cur)) return;
    memcpy(prev, cur, sizeof prev);
    n++;
    HLOG_I("LOCROSTER: Bild %u belegt=0x%03X verbunden=0x%03X Seite0=%u Seite1=%u Zaehler=%u/%u", f, cur[0], cur[1],
           cur[2], cur[3], cur[4] & 0xFFu, cur[4] >> 8);
}

/* DIAG (loc_net_diag=1): Spiel-Threads abtasten - wo steht das Spiel im Menue? */
static void ln_sample(void)
{
    int i, n = krnl_xb_thread_count();
    __try { /* Szene (Haupttabelle 0x27E328, Index u16 [0x727988]) + Szene-6-Unterzustand [[0x6DD3F8]] */
        const u32 *sub = *(const u32 *const *)(uintptr_t)0x6DD3F8u;
        u32 v[8];
        memset(v, 0, sizeof v);
        if (sub) {
            memcpy(v, sub, sizeof v);
        }
        HLOG_I("LOCNETDIAG: Szene=%u Schritt=%u | Szene6 [%08X %08X %08X %08X %08X %08X %08X]",
               *(const uint16_t *)(uintptr_t)0x727988u, *(const uint16_t *)(uintptr_t)0x72798Au, v[0], v[1], v[2],
               v[3], v[4], v[5], v[6]);
        sub = *(const u32 *const *)(uintptr_t)0x6DC678u; /* Menue-Unterzustand (Szene 5) */
        memset(v, 0, sizeof v);
        if (sub) {
            memcpy(v, sub, sizeof v);
        }
        HLOG_I("LOCNETDIAG: Menue [%08X %08X %08X %08X %08X %08X] Logon [%08X %08X]", v[0], v[1], v[2], v[3], v[4],
               v[5], (*(const u32 *const *)(uintptr_t)0x27CFECu)[0], (*(const u32 *const *)(uintptr_t)0x27CFECu)[1]);
        /* W297: Spielmodus-Flags (Netzspiel [0x3070D8], Ablauf [0x306B30], Modus [0x306B60], Sim-Tick) */
        HLOG_I("LOCNETDIAG: Netzspiel=%u Ablauf=%u Modus=%u Tick=%u", *(const u32 *)(uintptr_t)0x3070D8u,
               *(const u32 *)(uintptr_t)0x306B30u, *(const u32 *)(uintptr_t)0x306B60u, *(const u32 *)(uintptr_t)0x3070F4u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    for (i = 0; i < n; i++) {
        void *h = NULL;
        unsigned rt = 0;
        CONTEXT cx;
        u32 ra[8];
        int k = 0;
        if (!krnl_xb_thread_get(i, &h, &rt) || !h) {
            continue;
        }
        if (SuspendThread((HANDLE)h) == (DWORD)-1) {
            continue;
        }
        memset(&cx, 0, sizeof cx);
        cx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        if (GetThreadContext((HANDLE)h, &cx)) {
            __try {
                const u32 *sp = (const u32 *)(uintptr_t)cx.Esp;
                int j;
                for (j = 0; j < 512 && k < 8; j++) {
                    if (sp[j] >= 0x11000u && sp[j] < 0x260000u) {
                        ra[k++] = sp[j];
                    }
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        ResumeThread((HANDLE)h);
        while (k < 8) {
            ra[k++] = 0;
        }
        HLOG_I("LOCNETDIAG: Thread %d (Start 0x%X) EIP=0x%08X Stack %X %X %X %X %X %X %X %X", i, rt, cx.Eip, ra[0],
               ra[1], ra[2], ra[3], ra[4], ra[5], ra[6], ra[7]);
    }
}

void loc_net_tick(int waited_s)
{
    if (g_cfg.loc_net_diag && waited_s % 10 == 0) {
        ln_sample();
    }
    if (g_ln.sim) { /* W322: Statistik der Verzoegerungsstufe alle 10 s */
        if (waited_s % 10 == 0) {
            const locnetsim_stats *ss = locnetsim_get_stats(g_ln.sim);
            HLOG_I("LOCNETSIM: t=%ds RTT=%.0f eingereiht=%ld zugestellt=%ld offen=%ld B (max %ld) Verweil p50=%d "
                   "p99=%d max=%ld ms TCP-Wdh=%ld UDP-verloren=%ld Nagle=%ld Fehler=%ld voll=%ld",
                   waited_s, locnetsim_rtt_now(g_ln.sim), ss->queued, ss->sent, ss->q_bytes, ss->q_bytes_max,
                   locnetsim_lat_pct(g_ln.sim, 50), locnetsim_lat_pct(g_ln.sim, 99), ss->lat_max_ms, ss->tcp_retx,
                   ss->udp_lost, ss->nagle_held, ss->send_err, ss->overflow);
        }
    }
    if (waited_s > 0 && waited_s % 60 == 0) loc_live_log_counts(0); /* W485: Live-Aufrufe als Zaehler (nur bei Aenderung) */
    if (g_ln.tun && waited_s % 10 == 0) { /* W324: Weg, RTT, Verlust, Redundanz je Mitspieler */
        loctun_log_stats(g_ln.tun, waited_s);
    }
    if (g_ln.ready && waited_s % 30 == 0) {
        HLOG_I("LOCNET: t=%ds Sockets=%ld gesendet=%ld empfangen=%ld Broadcasts=%ld verworfen=%ld connect=%ld "
               "accept=%ld Filter=%ld zurueck=%ld | Adresse-im-Aufbau gewartet=%ld steht=%ld zu-spaet=%ld max=%ld ms",
               waited_s, g_ln.st.sockets, g_ln.st.tx, g_ln.st.rx, g_ln.st.bc, g_ln.st.drop, g_ln.st.connects,
               g_ln.st.accepts, g_ln.st.guard, g_ln.st.hold, g_ln.xna_waits, g_ln.xna_ok, g_ln.xna_fail,
               g_ln.xna_ms_max); /* W548 */
    }
}

/* W353 LOC-DURCHSTICH: Netzwerte fuer das F11-Paket (sb_feedback.c). Nur Zustaende/Zahlen. */
/* W357 LOC-PAUSE-NET (sb_pausenet.h): nur Zaehler lesen, keine Inhalte. */
int loc_net_peer_live(void)
{
    static sb_pn_live_t s;
    int links = 0;
    if (!g_cfg.loc_boot || !g_ln.ready) return sb_pn_live_step(&s, GetTickCount(), 0, 0, 0, 0, 0);
    if (g_ln.tun) links = loctun_links_up(g_ln.tun);
    return sb_pn_live_step(&s, GetTickCount(), g_ln.st.rx, links, g_ln.st.last34_ms,
                           (long)g_ln.st.accepts + g_ln.st.connects - g_ln.st.leave, 1);
}

/* W711 BOT-UX (sb_pausenet.h): LoC-Mission laeuft - Teilnehmermaske und Spielmodus, nur lesen. */
int loc_net_match_live(void)
{
    unsigned long mask = 0;
    unsigned gm = 0;
    if (!g_cfg.loc_boot || !g_sba_loc) return 0;
    __try {
        mask = *(volatile const u32 *)(uintptr_t)LSH_ACTIVE;
        gm = *(volatile const u32 *)(uintptr_t)0x306B30u; /* Spielmodus, 2 = Replay-Wiedergabe (loc_replayctl.c LRP_MODE) */
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        mask = 0;
    }
    return sb_pn_match(mask, gm);
}

/* W440 LOC-LOBBY-MODES: wirksamer Spielmodus (loc_assist.h). Liest nur Zustaende (Eingabe-Thread je Abfrage, Overlay
 * 2x/s); Logzeile LOCMODE einmal je Wechsel von Modus/Quelle mit der Wirkung auf die eigenen Hilfen. */
int loc_net_assist_mode(int *src)
{
    static volatile LONG last = -1;
    int s = LAS_SRC_SB, m, srv, lobby = 0;
    LONG key;
    srv = g_cfg.loc_lobby[0] && _stricmp(g_cfg.loc_transport, "udp") == 0;
    if (g_sba_loc && g_ln.tun) lobby = loctun_play_mode(g_ln.tun);
    m = las_effective(g_sba_loc, g_cfg.loc_boot && g_cfg.loc_net, srv, lobby, g_cfg.loc_play_mode_test, &s);
    key = (LONG)(m * 16 + s);
    if (InterlockedExchange(&last, key) != key && g_sba_loc) {
        HLOG_I("LOCMODE: wirksam %s (Quelle %s) - Zielhilfe %d -> %d, Gang-Automatik %d -> %d (Ausweich-Hilfe und "
               "Kippschalter-Hilfe unveraendert)", las_name(m), las_src_name(s), g_cfg.aim_assist,
               las_value(m, g_cfg.aim_assist), g_cfg.auto_gear, las_value(m, g_cfg.auto_gear));
    }
    if (src) *src = s;
    return m;
}

int loc_assist_gate(int cfg_value)
{
    if (!cfg_value || !g_sba_loc) return cfg_value; /* SB und ausgeschaltete Hilfe: unveraendert, ohne Abfrage */
    return las_value(loc_net_assist_mode(NULL), cfg_value);
}

int loc_net_hud_read(loc_net_hud *o) /* W374 F3-Overlay */
{
    int i;
    loctun_peer_hud ph;
    if (!o) return 0;
    memset(o, 0, sizeof *o);
    if (!g_cfg.loc_boot || !g_cfg.loc_net) return 0;
    o->tun = g_ln.tun ? 1 : 0;
    if (!g_ln.tun) return 1;
    for (i = 0; i < 32; i++) {
        memset(&ph, 0, sizeof ph);
        if (!loctun_peer_hud_get(g_ln.tun, i, &ph)) break;
        o->known++;
        if (o->npeer < LOC_NET_HUD_PEERS) {
            strncpy_s(o->peer[o->npeer].name, sizeof o->peer[o->npeer].name, ph.pilot, _TRUNCATE);
            o->peer[o->npeer].ping = ph.srtt;
            o->peer[o->npeer].up = ph.up;
            o->npeer++;
        }
        if (!ph.up) continue;
        o->up++;
        o->route = (o->route == 0 || o->route == ph.path) ? ph.path : 3;
        if (ph.srtt >= o->ping) {
            int k;
            o->ping = ph.srtt;
            o->ping_min = ph.rtt_min;
            /* W395: Wege dieses (langsamsten) Mitspielers */
            strncpy_s(o->route_name, sizeof o->route_name, ph.route, _TRUNCATE);
            o->nswitch = ph.nswitch;
            o->nalt = ph.nalt < 4 ? ph.nalt : 4;
            for (k = 0; k < o->nalt; k++) {
                strncpy_s(o->alt[k].name, sizeof o->alt[k].name, ph.alt[k].name, _TRUNCATE);
                o->alt[k].rtt = ph.alt[k].rtt < 0 ? -1 : (int)(ph.alt[k].rtt + 0.5);
                o->alt[k].state = ph.alt[k].state;
                o->alt[k].active = ph.alt[k].active;
            }
        }
        if (ph.rttvar > o->jitter) o->jitter = ph.rttvar;
        if (ph.loss_in > o->loss_in) o->loss_in = ph.loss_in;
        if (ph.loss_peer > o->loss_out) o->loss_out = ph.loss_peer;
    }
    { /* W707: Leitungsqualitaet */
        loctun_lq q;
        loctun_lq_get(g_ln.tun, &q);
        o->lq_grade = q.grade;
        o->lq_out_n = q.out_n;
        o->lq_out_max_ms = q.out_max_ms;
        o->lq_poor_s = q.poor_s;
        o->lq_mis_s = q.mis_s;
        o->lq_since_out_ms = q.since_out_ms;
    }
    return 1;
}

/* W726 NET-INDICATOR: Messwerte fuer den Netz-Hinweis (loc_netwarn.c), Spiel-Thread, nur lesend, hoechstens 4x/s.
 * Je Mitspieler des eigenen Transports: RTT, Schwankung, Verlust (schlechtere Richtung), Alter des letzten Pakets, Name;
 * Wartezeit auf seine Eingaben: Lockstep = Plaetze mit dem knappsten Ring nach einem Stau (loc_lsarb_blame; Platz ->
 * Verbindungstabelle *(0x3116AC) +4 Socket -> Mitspieler wie beim Halten). Gehaltener Stillstand (W519) aus locnet_hold_get (einziger Leser). Ohne eigenen Transport
 * (Original-TCP, DIAG) keine Namen und keine Zuordnung -> 0. Bots haben keine Verbindung und erscheinen nie. */
static SRWLOCK s_lnp_lk = SRWLOCK_INIT; /* W788: Match ja/nein und "bremst" der W726-Regel (Spiel-Thread -> F3-Abtastung) */
static int s_lnp_match, s_lnp_nslow, s_lnp_self_slow;
static uint32_t s_lnp_slow[LNP_MAXP];

int loc_net_warn_sample(lnw_in *o, char names[][24], int cap)
{
    int i, n = 0, self = -1, k;
    unsigned bl[10], bl_all = 0, bl_tot = 0, pmask = 0;
    loctun_peer_hud ph;
    locnet_hold_info hi;
    if (!o) return 0;
    memset(o, 0, sizeof *o);
    if (!g_cfg.loc_boot || !g_cfg.loc_net || !g_ln.tun) return 0;
    o->in_match = loc_ls_in_mission() || loc_net_match_live();
    for (i = 0; i < 32 && n < LNW_MAXP && n < cap; i++) {
        lnw_peer_in *p;
        memset(&ph, 0, sizeof ph);
        if (!loctun_peer_hud_get(g_ln.tun, i, &ph)) break;
        if (!ph.vip) continue;
        p = &o->p[n];
        p->id = ph.vip;
        p->up = ph.up;
        p->rtt_ms = ph.up && ph.srtt > 0.0 ? (int)(ph.srtt + 0.5) : -1;
        p->jit_ms = ph.up ? (int)(ph.rttvar + 0.5) : -1;
        p->loss_pm = ph.loss_in > ph.loss_peer ? ph.loss_in : ph.loss_peer;
        p->rx_age_ms = ph.rx_age_ms;
        p->rx_gaps = ph.rx_gaps;
        strncpy_s(names[n], 24, ph.pilot, _TRUNCATE);
        n++;
    }
    o->npeer = n;
    if (loc_lsarb_blame(bl, &bl_all, &bl_tot, &self)) { /* Lockstep: Platz -> Mitspieler */
        __try {
            u32 tab = *(volatile const u32 *)(uintptr_t)0x3116ACu;
            for (k = 0; tab && k < 10; k++) {
                uint32_t vip;
                SOCKET s;
                if (k == self || !(*(volatile const uint8_t *)(uintptr_t)(tab + (u32)k * 0x10u) & 1u)) continue;
                s = (SOCKET) * (volatile const u32 *)(uintptr_t)(tab + (u32)k * 0x10u + 4u);
                if (!s || s == INVALID_SOCKET) continue;
                vip = lsh_vip_of(s);
                if (!vip) continue;
                pmask |= 1u << k;
                for (i = 0; i < n; i++)
                    if (o->p[i].id == vip) o->p[i].slow_ms += bl[k];
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            pmask = 0;
        }
        loc_lsarb_blame_peers(pmask);
        o->self_slow_ms = bl_all;
        o->stall_ms = bl_tot;
    }
    if (locnet_hold_enabled()) {
        locnet_hold_get(&hi, GetTickCount64());
        if (s_ln_relink != 1) { /* W517: waehrend die Treffpunkt-Verbindung neu aufgebaut wird, meldet das deren Hinweis */
            o->hold_active = hi.active;
            o->hold_tracked = hi.tracked;
            o->hold_id = hi.vip;
            o->hold_silent_ms = hi.silent_ms;
            o->hold_left_ms = hi.left_ms;
        }
        if (hi.last_ok_vip_set) o->back_id = hi.ok_vip ? hi.ok_vip : 1u;
    }
    AcquireSRWLockExclusive(&s_lnp_lk); /* W788: Match ja/nein fuer das F3-Panel */
    s_lnp_match = o->in_match;
    ReleaseSRWLockExclusive(&s_lnp_lk);
    return 1;
}

void loc_net_pilots_slow(const uint32_t *ids, int n, int self) /* W788 */
{
    int i;
    if (n < 0 || !ids) n = 0;
    if (n > LNP_MAXP) n = LNP_MAXP;
    AcquireSRWLockExclusive(&s_lnp_lk);
    for (i = 0; i < n; i++) s_lnp_slow[i] = ids[i];
    s_lnp_nslow = n;
    s_lnp_self_slow = self ? 1 : 0;
    ReleaseSRWLockExclusive(&s_lnp_lk);
}

int loc_net_pilots_read(lnp_in *in, char names[][24], char relays[][24], int cap) /* W788 */
{
    int i, k, np;
    loctun_peer_hud ph;
    loctun_pair pr[LNP_MAXREP];
    if (!in) return 0;
    memset(in, 0, sizeof *in);
    if (!g_cfg.loc_boot || !g_cfg.loc_net || !g_ln.tun) return 0;
    in->self_nat = loctun_nat_class(g_ln.tun);
    AcquireSRWLockShared(&s_lnp_lk);
    in->in_match = s_lnp_match;
    in->self_slow = s_lnp_self_slow;
    for (i = 0; i < 32 && in->npeer < LNP_MAXP && in->npeer < cap; i++) {
        lnp_peer *p;
        memset(&ph, 0, sizeof ph);
        if (!loctun_peer_hud_get(g_ln.tun, i, &ph)) break;
        if (!ph.vip) continue; /* noch ohne HELLO (Verbindung im Aufbau): keine Kennung, keine Zuordnung */
        p = &in->p[in->npeer];
        p->id = ph.vip;
        p->up = ph.up;
        p->l.path = ph.up ? ph.path : 0;
        p->l.why = ph.why;
        p->l.rtt = ph.up && ph.srtt > 0.0 ? (int)(ph.srtt + 0.5) : -1;
        p->l.jit = ph.up && ph.srtt > 0.0 ? (int)(ph.rttvar + 0.5) : -1;
        p->l.loss_pm = ph.loss_in > ph.loss_peer ? ph.loss_in : ph.loss_peer;
        p->l.outs = (int)ph.out_n;
        p->l.since_out_ms = ph.since_out_ms;
        p->nat = ph.nat;
        for (k = 0; k < s_lnp_nslow; k++) p->slow |= s_lnp_slow[k] == ph.vip;
        if (names) strncpy_s(names[in->npeer], 24, ph.pilot, _TRUNCATE);
        if (relays) strncpy_s(relays[in->npeer], 24, ph.path == 2 ? ph.route : "", _TRUNCATE);
        in->npeer++;
    }
    ReleaseSRWLockShared(&s_lnp_lk);
    np = loctun_pairs_get(g_ln.tun, pr, LNP_MAXREP);
    for (i = 0; i < np && in->nrep < LNP_MAXREP; i++) {
        lnp_rep *r = &in->r[in->nrep++];
        r->from = pr[i].from;
        r->to = pr[i].to;
        r->l.path = pr[i].path;
        r->l.why = pr[i].why;
        r->l.rtt = pr[i].rtt;
        r->l.jit = pr[i].jit;
        r->l.loss_pm = pr[i].loss_pm;
        r->l.outs = pr[i].outs;
        r->l.since_out_ms = pr[i].since_out_ms;
    }
    return 1;
}

/* W707 NET-POLISH: Leitung und Luecken im Spielstrom fuer den F11-Bericht (nur Zahlen/Codes). Trennt, was die Leitung
 * macht (Verlust, Schwankung, Aussetzer), von Luecken nach Phase und Ursache. */
static void ln_line_diag(char *o, int cap)
{
    static const char *const k_gr[4] = {"unknown", "good", "unstable", "poor"};
    loctun_lq q;
    locnet_hold_stats hs;
    loctun_lq_get(g_ln.tun, &q);
    locnet_hold_get_stats(&hs);
    _snprintf_s(o, (size_t)cap, _TRUNCATE,
                " | line: %s (loss %d.%d%%, jitter %d ms), drop-outs >= 1 s this match %u (longest %u ms, last %d s ago), "
                "match seconds poor %u / unstable %u of %u, process drop-outs %u | game-traffic gaps >= 2.5 s: mission %ld "
                "(line silent %ld, partner game stalled %ld), load/start/end %ld, outside mission %ld, host change %ld",
                k_gr[q.grade >= 0 && q.grade <= 2 ? q.grade + 1 : 0], q.loss_pm / 10, q.loss_pm % 10, q.jit_ms, q.out_n,
                q.out_max_ms, q.since_out_ms >= 0 ? q.since_out_ms / 1000 : -1, q.poor_s, q.unst_s, q.mis_s, q.tot_out,
                hs.gp[LNH_GP_MISSION], hs.gp[LNH_GP_M_LINE], hs.gp[LNH_GP_M_PEER], hs.gp[LNH_GP_TRANS], hs.gp[LNH_GP_OUT],
                hs.gp[LNH_GP_HOST]);
}

int loc_net_diag_line(char *buf, int cap)
{
    char tun[320] = "", ls[96] = "", lq[400] = "", bots[96] = "";
    int bn = 0, bst = 0;
    double bp = 0.0;
    if (!buf || cap <= 0) return 0;
    buf[0] = 0;
    if (!g_cfg.loc_boot) return 0;
    if (g_ln.tun) loctun_diag(g_ln.tun, tun, (int)sizeof tun);
    if (g_ln.tun) ln_line_diag(lq, (int)sizeof lq); /* W707 */
    loc_ls_diag(ls, (int)sizeof ls);
    if (loc_bot_hud(&bn, &bp, &bst)) /* W662 BOT-SOLO: nur Zahlen */
        _snprintf_s(bots, sizeof bots, _TRUNCATE, " | bots: n=%d cost_p95_us=%.0f stuck=%d", bn, bp, bst);
    _snprintf_s(buf, (size_t)cap, _TRUNCATE, "transport=%s%s%s netsim=%s %s | lockstep: %s%s%s",
                g_cfg.loc_net ? (_stricmp(g_cfg.loc_transport, "udp") == 0 ? "udp" : "tcp-original") : "off",
                tun[0] ? " " : "", tun, g_cfg.loc_netsim[0] ? "on" : "off", g_cfg.loc_sync ? "sync=on" : "sync=off", ls, lq, bots);
    return 1;
}

/* W447: offene Spiel-TCP-Stroeme; > 0 = das Spiel ist in einer Sitzung (Lobby/Match). W474: echte Zahl offener
 * Stroeme (eigenes Schliessen zaehlt mit, frueher nur Abgaenge des Mitspielers -> nach dem Verlassen blieb sie > 0). */
long loc_net_streams(void)
{
    return (g_cfg.loc_boot && g_ln.ready) ? (long)g_ln.st.open : 0;
}

/* W474 CHATTABS: zentraler Lobby-/Match-Zustand (LCH_SES_*, loc_chat.h lch_session_from) fuer Chat-Reiter "Lobby" und
 * Lobby-Infopanel. Liest Szene, Seite (Text-Id der ersten Menuezeile, Zeilenzahl), Lockstep-Rahmen und die Mission der
 * Eingabeschicht; ein Abgang (NONE) gilt erst nach LN_SES_HOLD_MS ununterbrochen (Uebergaenge zwischen Seiten),
 * Lobby <-> Match sofort. Beliebige Threads (Chat-Thread 10x/s, Spiel-Thread 2x/s); Log LOCSES je Wechsel (nur Zahlen). */
#define LN_SES_HOLD_MS 400u
static SRWLOCK s_ses_lock = SRWLOCK_INIT;
static int s_ses_rep;
static u32 s_ses_none_t;
int loc_net_lobby_state(void) { return loc_net_lobby_state_ex(NULL); }

/* W520 HOSTMIG: duenne Huellen um den Transport (loc_hostmig.c im Spiel-Thread). */
int loc_net_online(void) { return g_ln.ready && g_ln.tun && g_cfg.loc_lobby[0]; }
int loc_net_hostmig_poll(loc_hostmig_ev *ev)
{
    loctun_hostmig_ev e;
    if (!ev || !g_ln.tun || !loctun_hostmig_poll(g_ln.tun, &e)) return 0;
    locnet_hold_note_hostmig(); /* W707: laufende Luecken im Spielstrom zaehlen als Host-Wechsel */
    memset(ev, 0, sizeof *ev);
    ev->me_new = e.me_new;
    ev->me_old = e.me_old;
    ev->reason = e.reason;
    ev->host_cid = e.host_cid;
    ev->old_cid = e.old_cid;
    strcpy_s(ev->host, sizeof ev->host, e.host);
    strcpy_s(ev->old, sizeof ev->old, e.old);
    ev->rules_seq = e.rules_seq; /* W540 */
    ev->live = e.live;           /* W655 */
    return 1;
}
int loc_net_hostmig_info(int *mig, int *autoh, int *sugg_me, int *am_host)
{
    return g_ln.tun ? loctun_hostmig_info(g_ln.tun, mig, autoh, sugg_me, am_host) : 0;
}
void loc_net_host_gone(void) { if (g_ln.tun) loctun_host_gone(g_ln.tun); }
int loc_net_hostmig_members(void) { return g_ln.tun ? loctun_hostmig_members(g_ln.tun) : 0; }
void loc_net_hostmig_sugg_name(char *out, int cap)
{
    if (out && cap > 0) out[0] = 0;
    if (g_ln.tun) loctun_hostmig_sugg_name(g_ln.tun, out, cap);
}
void loc_net_handover(void) { if (g_ln.tun) loctun_handover(g_ln.tun); }
int loc_net_hostmig_rules(unsigned char s[8], long hx[5], unsigned *seq) /* W540 */
{
    if (hx) memset(hx, 0, 5 * sizeof(long));
    if (seq) *seq = 0;
    return g_ln.tun ? loctun_hostmig_rules(g_ln.tun, s, hx, seq) : 0;
}
unsigned loc_net_hostmig_host_vip(void) { return g_ln.tun ? (unsigned)loctun_hostmig_host_vip(g_ln.tun) : 0u; } /* W540 */

int loc_net_lobby_state_ex(int *out)
{
    int scene = -1, tid = -1, nit = -1, ls = 0, lsm, streams, page, raw, rep;
    u32 now = GetTickCount();
    if (out) *out = 1;
    if (!g_cfg.loc_boot || !g_ln.ready || !g_sba_loc) return LCH_SES_NONE;
    streams = (int)g_ln.st.open;
    __try {
        scene = *(volatile const uint16_t *)(uintptr_t)0x727988u;  /* Szene (W344) */
        tid = (int)*(volatile const u32 *)(uintptr_t)0x6DC68Cu;     /* Text-Id der ersten Menuezeile (W460) */
        nit = *(volatile const uint8_t *)(uintptr_t)0x6DD2B0u;      /* Zeilenzahl (W460) */
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        scene = -1;
    }
    /* Mission = eigene Lockstep-Rahmen in den letzten 3 s (wie W447) bzw. Lockstep-Mission (loc_lshook). Nicht [0x306830]:
     * die Aktiv-Maske bleibt nach TIME UP bis in die Nachbesprechung und ueber SIGN OUT hinaus (LOC_BOOT W375 E4/E5). */
    ls = g_ln.st.last34_ms && (u32)(now - (u32)g_ln.st.last34_ms) < 3000u;
    lsm = loc_ls_in_mission();
    page = lch_page(scene, tid, nit);
    raw = lch_session_from(streams, scene, page, ls, lsm);
    if (out) *out = lch_out_of_lobby(scene, page);
    AcquireSRWLockExclusive(&s_ses_lock);
    if (raw != LCH_SES_NONE) {
        s_ses_none_t = 0;
        rep = raw;
    } else if (s_ses_rep == LCH_SES_NONE) {
        rep = LCH_SES_NONE;
    } else {
        if (!s_ses_none_t) s_ses_none_t = now | 1u;
        rep = (u32)(now - s_ses_none_t) >= LN_SES_HOLD_MS ? LCH_SES_NONE : s_ses_rep;
    }
    if (rep != s_ses_rep) {
        HLOG_I("LOCSES: %s (Szene %d Seite %d Text-Id 0x%X/%d Stroeme %d Lockstep %d Mission %d)",
               rep == LCH_SES_MATCH ? "Match" : rep == LCH_SES_LOBBY ? "Lobby" : "keine Lobby", scene, page,
               (unsigned)tid, nit, streams, ls, lsm);
        s_ses_rep = rep;
    }
    ReleaseSRWLockExclusive(&s_ses_lock);
    return rep;
}
