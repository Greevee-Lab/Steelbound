/* loc_rulenet.c - W420 LOC-CLIPDUMP: "Clip dumping unterbinden" als Match-Regel des Hosts (LOC_BOOT §83).
 *
 * Spielstelle (LoC-XBE, B = Disassembly/Dekompilat):
 *   Nachladen der Hauptwaffe FUN_000CF3C0(0, Platz, VT) (einziger Aufrufer 0xB34A4, Taste "Magazin" als Flanke):
 *   Magazine > 0 -> Munition = WEPDAT+0x32, Magazine - 1, Ton 0x197, dann FUN_000CF390(0, VT) (Aufruf 0xCF4BE) =
 *   Feuerpause VT+0x2AC, Salvenabstand VT+0x2B4 und Salvenzaehler VT+0x2BC der Hauptwaffe auf 0. Der Schuss
 *   (FUN_000CD7B0) setzt die Pause auf (short)(WEPDAT+0x2A * [0x6D81BC]=1.0) und verweigert, solange sie > 0 ist; je
 *   Spieltick zieht FUN_000CA680 eins ab. Darum ist nach einem Magazinwechsel sofort der naechste Schuss frei.
 *   Eingriff (nur mit Regel): der Aufruf 0xCF4BE entfaellt, die laufende Pause/Salve bleibt; Nachladen selbst unveraendert.
 *   Deterministisch: reine Funktion des Spielzustands und der im Match festen Regel (gleich auf allen Clients). Regel aus
 *   = Originalaufruf (bitgleich).
 * Regel des Matches: loc_rule.c (Kern), hier Kanal (SBRU, Spielport 1261), Rolle, Zulassen/Trennen, Log, Anzeige. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <bcrypt.h> /* W911: Lobby-Schluessel (BCryptGenRandom) */

#include "loc_rulenet.h"
#include "loc_livebots.h" /* W846 KAMP-K51 */
#include "loc_rule.h"
#include "loc_botroster.h" /* W668 BOT-NEXT: Bot-Liste des Hosts im selben Kanal */
#include "loc_bot.h"       /* W689: Bot-Kern einsatzbereit (loc_bot_session) */
#include "loc_campbots.h"  /* W824 KAMP-K31: Bot-Plan vom Kampagnenserver */
#include "loc_net.h"
#include "loc_net_core.h"
#include "loc_tun.h"
#include "loc_guard.h"
#include "loc_lshook.h" /* W420: g_loc_ls_own_ms */
#include "hcfg.h"
#include "hlog.h"
#include "sb_lang.h"
#include "notify.h" /* W787 NOTIFY: Regel-/Versionshinweise */

typedef uint32_t u32;

#define LRN_PATCH_VA 0xCF4BEu /* call FUN_000CF390 in FUN_000CF3C0 (Hauptwaffe) */
#define LRN_RESET_FN 0xCF390u
#define LRN_VT_LOCAL 0x5C47D0u /* Zeiger auf den eigenen VT (HUD liest Munition dort) */
#define LRN_CONN 0x3116ACu     /* Verbindungstabelle C: 10 x 16 B, Byte 0 Bit 0 belegt, +4 Socket */
#define LRN_G 0x361708u        /* Spielzustand G, G+0x15 Lobby-Zustand (0x22/0x23 = Match angeboten) */
#define LRN_SELF 0x3071B0u     /* eigener Spielerindex in der Mission (0 = Host) */
#define LRN_TICK 0x3070F4u     /* Spieltick (DIAG) */
#define LRN_MODE 0x72799Cu     /* u8: 0 Kampagne, 1 Live Free Mission, 2 System Link (W689: Bots nur hier) */
#define LRN_PEERS 0x3116B0u    /* W689 (wie loc_bot.c LB_PEERS): *: Spielertabelle, 0x300 B je Platz, +0x4C Pilot, Pilot+0x24 Seite */
#define LRN_OWNPILOT 0x72702Cu /* W689 (wie LB_OWNPILOT): *: eigener Pilot, +0x24 Seite */
#define LRN_GMODE 0x306B1Cu    /* W689 (wie LB_GMODE): 0 Conquest, 1 Battle Royal, 2 Capture the Container */
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

static volatile LONG s_inst, s_eff, s_src = LRU_SRC_LOCAL, s_mission;
static volatile LONG s_kept, s_passed; /* Thunk: Pause behalten / Originalaufruf (Zaehler, auch im Neurechnen) */
static lru_t s_lru;
static lmk_t s_lmk;       /* W911: SBMK je Absender (unter s_cs) */
static lmk_mission s_mk;  /* W911: Lobby-Schluessel der laufenden Mission (nur Regelkanal-Thread) */
static CRITICAL_SECTION s_cs;
static SOCKET s_sock = INVALID_SOCKET;
static int s_sock_fail, s_tun_set, s_role, s_mission_n;
static u32 s_host_ip, s_t_host;
static u32 s_kills, s_kill_old, s_kill_mis, s_kill_newer;
/* W668 BOT-NEXT: Bot-Liste (SBBT im Regelkanal). local = eigene Liste (Host/offline), eff = Liste des Matches (Lobby: neu
 * bestimmt, Mission: fest), applied = beim Missionsstart von loc_bot.c angewandte Liste (Gegenprobe). Alles unter s_cs. */
static lbr_t s_lbr;
static lbr_roster s_bot_local, s_bot_eff, s_bot_applied;
static volatile LONG s_bot_src = LBR_SRC_LOCAL, s_bot_have_applied, s_bot_gen, s_bot_role;
static u32 s_bot_kill_old, s_bot_kill_mis, s_bot_kill_core, s_bot_kill_absent, s_bot_applied_ms;
static volatile LONG s_bot_apply_gen;
static volatile LONG s_fill_min; /* W836: Mindestzahl je Seite der aktuellen Lobby (0 = kein Auffuellen) */
/* W864: die eigene Liste gehoert gerade der Kampagne (s_bot_free = eigene Liste davor, kommt in der naechsten System-Link-/
 * Free-Play-Sitzung zurueck). Unter s_cs. */
static lbr_roster s_bot_free;
static int s_bot_campown;
static HANDLE s_wake;

/* W689/W836: Spielmodus [0x72799C] (LBR_MODE_*, 0xFF = nicht lesbar) */
static int lrn_mode(void)
{
    int v = 0xFF;
    __try {
        v = *(volatile const uint8_t *)(uintptr_t)LRN_MODE;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        v = 0xFF;
    }
    return v;
}
/* W836: Spiel im Xbox-Live-Fluss (eigener Transport, loc_live; W501) */
static int lrn_live(void)
{
    locnet *n = loc_net_core();
    return n && n->tun && loctun_is_live(n->tun);
}
/* W689 -> W836 KAMP-K30: Bot-Sitzung? System Link oder Xbox-Live-Sitzung (Kampagne, Live Free Mission; lbr_session_ok).
 * Sonst ist die Liste leer - auch wenn ein (manipulierter) Host eine schickt; der Bot-Kern prueft beim Missionsstart
 * zusaetzlich selbst (loc_bot.c). */
static int lrn_botnet(void) { return lbr_session_ok(lrn_mode(), lrn_live()); }
/* W836: Mindestzahl je Seite, auf die der Host auffuellt (0 = nicht; Kampagne 3, Labor loc_bots_fill) */
static int lrn_fill_min(void) { return lbr_fill_min(g_cfg.loc_bots_fill, lrn_mode(), lrn_live()); }
/* W864: Art der Bot-Sitzung (LBR_SESS_*) */
static int lrn_kind(void) { return lbr_session_kind(lrn_mode(), lrn_live()); }

typedef int(__cdecl *lrn_reset_t)(int kind, u32 vt);
/* ersetzt "call 0xCF390" bei 0xCF4BE (Argumente 0, VT auf dem Stapel; Rueckgabe wird verworfen) */
static int __cdecl lrn_reload_reset(int kind, u32 vt)
{
    if (s_eff & LRU_BIT_CLIPDUMP) {
        InterlockedIncrement(&s_kept);
        return 0;
    }
    InterlockedIncrement(&s_passed);
    return ((lrn_reset_t)(uintptr_t)LRN_RESET_FN)(kind, vt);
}

/* ------------------------------------------------------------------ Spielzustand (nur lesen, SEH) */
static int lrn_lobby_state(void)
{
    int v = -1;
    __try {
        u32 g = *(volatile const u32 *)(uintptr_t)LRN_G;
        if (g) v = *(volatile const uint8_t *)(uintptr_t)(g + 0x15u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        v = -1;
    }
    return v;
}
static int lrn_self(void)
{
    int v = -1;
    __try {
        v = *(volatile const int *)(uintptr_t)LRN_SELF;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        v = -1;
    }
    return (v >= 0 && v < 10) ? v : -1;
}
/* Socket des Platzes k (0 = keiner) */
static SOCKET lrn_slot(int k)
{
    SOCKET s = 0;
    __try {
        u32 c = *(volatile const u32 *)(uintptr_t)LRN_CONN;
        if (c && (*(volatile const uint8_t *)(uintptr_t)(c + (u32)k * 0x10u) & 1u))
            s = (SOCKET) * (volatile const u32 *)(uintptr_t)(c + (u32)k * 0x10u + 4u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        s = 0;
    }
    return s == INVALID_SOCKET ? 0 : s;
}
static u32 lrn_sock_ip(SOCKET s)
{
    struct sockaddr_in a;
    int l = (int)sizeof a, e = WSAGetLastError();
    u32 ip = 0;
    if (s && getpeername(s, (struct sockaddr *)&a, &l) == 0 && a.sin_family == AF_INET) ip = a.sin_addr.s_addr;
    WSASetLastError(e);
    return ip;
}
/* W689: 1 = ein Platz der Verbindungstabelle des Spiels haengt an Adresse ip (Mitspieler ist im Match, nicht nur in der
 * steelnet-Lobby - z. B. ein vor dem Start getrennter Spieler sendet dort weiter SBBT). */
static int lrn_ip_connected(u32 ip)
{
    int k;
    for (k = 0; k < 10 && ip; k++)
        if (lrn_sock_ip(lrn_slot(k)) == ip) return 1;
    return 0;
}
/* Spiel-TCP zu Adresse ip trennen (wie der Gastfilter). Rueckgabe Anzahl. */
static int lrn_kill_ip(locnet *n, u32 ip)
{
    int k, c = 0;
    for (k = 0; k < 10 && ip; k++) {
        SOCKET s = lrn_slot(k);
        if (s && lrn_sock_ip(s) == ip) {
            locnet_guard_kill(n, s, LGUARD_V_STATE);
            c++;
        }
    }
    return c;
}
/* Hinweis im Spiel (Schluessel als Literal an sb_lang_w, damit lang_check sie sieht) */
static wchar_t s_t1[200], s_t2[320];
static void lrn_toast(void) { notify_post(NF_WARN, "net.rules", s_t1, s_t2, 10000u, 0); } /* W787: eine Zeile je Regelhinweis */

/* ------------------------------------------------------------------ Kanal */
static void lrn_rx(u32 ip, const uint8_t *d, int len)
{
    EnterCriticalSection(&s_cs);
    if (len >= 4 && memcmp(d, "SBBT", 4) == 0) (void)lbr_rx(&s_lbr, GetTickCount(), ip, d, len); /* W668: Bot-Liste */
    else if (len >= 4 && memcmp(d, "SBMK", 4) == 0) (void)lmk_rx(&s_lmk, GetTickCount(), ip, d, len); /* W911 */
    else (void)lru_rx(&s_lru, GetTickCount(), ip, d, len);
    LeaveCriticalSection(&s_cs);
}
static void lrn_tun_rx(uint32_t vip, const uint8_t *d, int len) { lrn_rx(vip, d, len); } /* Transport-Thread */

static void lrn_sock_open(locnet *n)
{
    struct sockaddr_in a;
    u_long nb = 1;
    BOOL off = FALSE, excl = TRUE;
    DWORD ret = 0;
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        s_sock_fail = 1;
        return;
    }
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&excl, (int)sizeof excl);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = n->self_ip;
    a.sin_port = htons(locnet_port_out(n, n->self_ip, (uint16_t)LRU_PORT_GP));
    if (bind(s, (const struct sockaddr *)&a, (int)sizeof a) != 0) {
        HLOG_W("LOCRULE: Regelkanal Port %u nicht frei (WSA %d) - Regel nur lokal/nach Host-Alt", ntohs(a.sin_port),
               WSAGetLastError());
        closesocket(s);
        s_sock_fail = 1;
        return;
    }
    ioctlsocket(s, FIONBIO, &nb);
    WSAIoctl(s, SIO_UDP_CONNRESET, &off, (DWORD)sizeof off, NULL, 0, &ret, NULL, NULL);
    s_sock = s;
    HLOG_I("LOCRULE: Regelkanal UDP Port %u (Basis+261), nur bekannte Mitspieler", ntohs(a.sin_port));
}
static void lrn_send(locnet *n, const uint8_t *b, int len)
{
    int i;
    if (n->tun) {
        (void)loctun_dgram(n->tun, INADDR_BROADCAST, (uint16_t)LRU_PORT_GP, (uint16_t)LRU_PORT_GP, (const char *)b, len);
        return;
    }
    if (s_sock == INVALID_SOCKET) return;
    for (i = 0; i < n->npeers && i < LOCNET_MAX_PEERS; i++) {
        struct sockaddr_in to;
        if (n->peers[i].ip == n->self_ip) continue;
        memset(&to, 0, sizeof to);
        to.sin_family = AF_INET;
        to.sin_addr.s_addr = n->peers[i].ip;
        to.sin_port = htons(locnet_port_out(n, n->peers[i].ip, (uint16_t)LRU_PORT_GP));
        sendto(s_sock, (const char *)b, len, 0, (const struct sockaddr *)&to, (int)sizeof to);
    }
}
static void lrn_poll_raw(locnet *n)
{
    int k, i;
    if (s_sock == INVALID_SOCKET) return;
    for (k = 0; k < 64; k++) {
        uint8_t b[64];
        struct sockaddr_in f;
        int fl = (int)sizeof f, ok = 0;
        int len = recvfrom(s_sock, (char *)b, (int)sizeof b, 0, (struct sockaddr *)&f, &fl);
        if (len < 0) {
            if (WSAGetLastError() == WSAECONNRESET) continue;
            break;
        }
        if (fl < (int)sizeof f || f.sin_family != AF_INET || f.sin_addr.s_addr == n->self_ip ||
            !locnet_ip_allowed(f.sin_addr.s_addr))
            continue;
        for (i = 0; i < n->npeers && i < LOCNET_MAX_PEERS && !ok; i++) /* nur bekannte Mitspieler, deren Regelport */
            ok = n->peers[i].ip == f.sin_addr.s_addr &&
                 locnet_port_out(n, f.sin_addr.s_addr, (uint16_t)LRU_PORT_GP) == ntohs(f.sin_port);
        if (ok) lrn_rx(f.sin_addr.s_addr, b, len);
    }
}

/* ------------------------------------------------------------------ DIAG */
static void lrn_diag(u32 now)
{
    int shots = 0, ammo = 0, mags = 0, cd = 0, bd = 0, bc = 0, iv = 0, ms = 0, bdn = 0;
    unsigned wid = 0xFFFF, sel = 0, bn = 0, tick = 0;
    __try {
        u32 vt = *(volatile const u32 *)(uintptr_t)LRN_VT_LOCAL;
        tick = *(volatile const u32 *)(uintptr_t)LRN_TICK;
        if (vt) {
            u32 wp = *(volatile const u32 *)(uintptr_t)(vt + 0x268u);
            shots = *(volatile const int *)(uintptr_t)(vt + 0x918u);
            wid = *(volatile const uint16_t *)(uintptr_t)(vt + 0x274u);
            sel = *(volatile const uint8_t *)(uintptr_t)(vt + 0xFAu);
            if (sel < 3) {
                ammo = *(volatile const int16_t *)(uintptr_t)(vt + 0x2CCu + sel * 2u);
                mags = *(volatile const int8_t *)(uintptr_t)(vt + 0x2E4u + sel);
            }
            cd = *(volatile const int16_t *)(uintptr_t)(vt + 0x2ACu);
            bd = *(volatile const int16_t *)(uintptr_t)(vt + 0x2B4u);
            bc = *(volatile const int16_t *)(uintptr_t)(vt + 0x2BCu);
            if (wp) {
                bn = *(volatile const uint16_t *)(uintptr_t)(wp + 0x26u);
                bdn = *(volatile const int16_t *)(uintptr_t)(wp + 0x28u);
                iv = *(volatile const int16_t *)(uintptr_t)(wp + 0x2Au);
                ms = *(volatile const int16_t *)(uintptr_t)(wp + 0x32u);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }
    HLOG_I("LOCCLIP t=%u tick=%u schuesse=%d waffe=%u platz=%u munition=%d magazine=%d pause=%d salve=%d/%d "
           "(wepdat: intervall %d, magazin %d, salve %u/%d) regel=%ld mission=%ld behalten=%ld original=%ld",
           now, tick, shots, wid, sel, ammo, mags, cd, bc, bd, iv, ms, bn, bdn, s_eff, s_mission, s_kept, s_passed);
}

/* ------------------------------------------------------------------ Thread */
static const char *lrn_role_name(int r) { return r == LRU_ROLE_HOST ? "host" : r == LRU_ROLE_JOIN ? "join" : "offline"; }

/* W836 KAMP-K30: Host in einer Lobby mit Mindestgroesse (Kampagne 3 gegen 3, Labor loc_bots_fill) - eigene Liste auf
 * Menschen + Bots = Ziel je Seite bringen (lbr_camp_fill). Nur Lobby (Aufrufer), nur mit frischem Lobby-Stand (Menschen
 * je Seite aus der Lobby-Liste, loc_bot_lobby_humans), nie Battle Royal. *on = 0: erste Runde dieser Lobby - die Liste
 * beginnt leer (Eintraege aus System Link/Overlay gehoeren nicht in die Kampagne); danach nur die Zahl je Seite (ein vom
 * Bot-Plan K31 gesetzter Eintrag bleibt). Die Liste verteilt wie immer nur der Host per SBBT (Lockstep). */
/* W864: Kampagne - eigene Liste beiseitelegen (einmal je Kampagnenzeit), sie kommt in der naechsten System-Link-/Free-Play-
 * Sitzung zurueck (lrn_camp_leave). Aufrufer haelt s_cs. */
static void lrn_camp_take(void)
{
    if (s_bot_campown) return;
    s_bot_free = s_bot_local;
    s_bot_campown = 1;
}
static void lrn_camp_leave(void)
{
    lbr_roster r;
    int back = 0;
    EnterCriticalSection(&s_cs);
    if (s_bot_campown && !s_mission) {
        s_bot_local = s_bot_free;
        r = s_bot_free;
        s_bot_campown = 0;
        back = 1;
    }
    LeaveCriticalSection(&s_cs);
    if (back)
        HLOG_I("LOCBOTS: Kampagne verlassen - eigene Bot-Liste zurueck: %d Bots (Gegner %d, Verbuendete %d) Pruefsumme %08X", r.n,
               lbr_count_side(&r, LBR_SIDE_ENEMY), lbr_count_side(&r, LBR_SIDE_ALLY), lbr_hash(&r));
}

static void lrn_fill(int fm, int camp, int *on, int *hint)
{
    lbr_roster r;
    int a = 0, e = 0, br = 0, ch, set = 0, pa = 0, pe = 0;
    /* W958 (Nutzer): in der Kampagne fliegt jeder Bot einen VT der Fraktion seiner Seite - auch vor dem Plan. Ohne
     * Paarung (Grund im Log, loc_campbots_pairing) ist die Fraktion einer Seite unbekannt: dann nicht auffuellen. */
    int nopair = camp && fm > 0 && !loc_campbots_pairing(camp, &pa, &pe);
    if (camp && (loc_campbots_nobots() || nopair)) { /* W923: der Kampagnenserver sagt "keine Bots" (Admin-Seite) - nicht auffuellen */
        int was = 0;
        EnterCriticalSection(&s_cs);
        if (!s_mission && s_bot_local.n > 0) {
            lrn_camp_take();
            was = s_bot_local.n;
            lbr_clear(&s_bot_local, s_bot_local.seed);
        }
        LeaveCriticalSection(&s_cs);
        *on = 1;
        if (was)
            HLOG_I("LOCBOTS: Kampagne ohne Bot-Auffuellung (%s) - %d Bots aus der Liste genommen, kein Auffuellen",
                   nopair ? "keine Paarung" : "Kampagnenserver", was);
        return;
    }
    if (fm <= 0) { /* W864: Kampagne ohne Auffuellen (loc_bots_fill=0): Liste beginnt trotzdem leer - nie die eigene Liste */
        int was = 0;
        if (*on || !camp) return;
        EnterCriticalSection(&s_cs);
        if (!s_mission) {
            lrn_camp_take();
            was = s_bot_local.n;
            lbr_clear(&s_bot_local, s_bot_local.seed);
            *on = 1;
        }
        LeaveCriticalSection(&s_cs);
        if (*on) HLOG_I("LOCBOTS: Kampagnen-Lobby ohne Auffuellen - Liste beginnt leer (eigene Liste %d Bots beiseite), nur Bot-Plan", was);
        return;
    }
    if (!loc_bot_lobby_humans(&a, &e, &br) || br) {
        if (!*hint) {
            *hint = 1;
            HLOG_I("LOCBOTS: Auffuellen auf %d je Seite wartet (%s)", fm, br ? "Battle Royal - kein Auffuellen" : "kein frischer Lobby-Stand");
        }
        return;
    }
    *hint = 0;
    EnterCriticalSection(&s_cs);
    r = s_bot_local;
    if (!*on) lbr_clear(&r, r.seed);
    ch = lbr_camp_fill(&r, a, e, fm);
    if (ch >= 0 && camp) { /* W958: Fraktion je Seite + Einzel-VT Gen 1 der Seitenfraktion (Plan-Eintraege bleiben) */
        int fx = lce_fill_factions(&r, pa, pe);
        ch = fx < 0 ? -1 : ch + fx;
    }
    { /* DIAG W863 (Labor, Kampagnen-Ersatz nur in Live Free Mission): Fraktion je Seite wie ein Plan v2, mit Labor-Kennung
       * in der Liste - ob sie gilt, entscheidet jeder Client allein aus der Liste (lbr_game_faction), nicht aus dem Schalter */
        int fa, fe;
        if (ch >= 0 && !r.fac[0] && !r.fac[1] && lrn_mode() == LBR_MODE_LIVEFREE && lbr_fac_text(g_cfg.loc_bots_fac_lab, &fa, &fe))
            lbr_set_factions_lab(&r, fa, fe);
    }
    if (ch >= 0 && !s_mission && camp && !*on) lrn_camp_take(); /* W864: eigene Liste beiseite (kommt danach zurueck) */
    if (ch >= 0 && !s_mission && !lbr_equal(&r, &s_bot_local)) {
        s_bot_local = r;
        set = 1;
    }
    LeaveCriticalSection(&s_cs);
    if (ch < 0) return;
    if (!*on || set)
        HLOG_I("LOCBOTS: Auffuellen auf %d je Seite (Menschen %d + %d): Bots Seite des Hosts %d, Gegenseite %d%s", fm, a, e,
               lbr_count_side(&r, LBR_SIDE_ALLY), lbr_count_side(&r, LBR_SIDE_ENEMY),
               !*on ? " (neue Lobby, Liste der Kampagne)" : " (Beitritt/Abgang)");
    *on = 1;
}

/* W911 CAMP-LOBBYKEY: Lobby-Schluessel (loc_rule.h "SBMK"). Der Host zieht ihn beim Missionsstart, Beitretende uebernehmen
 * ihn vom Host. Gemeldet wird er nur ueber den Erweiterungskanal (loc_campbots_lobby_key), also nur mit bereitem
 * Kampagnenkanal - den gibt es nur im eigenen Transport (steelnet/Xbox Live, SBT2 authentisch und verschluesselt). Im
 * LAN-System-Link (Rohsockets, unverschluesselt) laeuft die Verteilung mit, der Schluessel ist dort aber wertlos (keine
 * Kampagne, nichts gemeldet); so ist sie auch im Zwei-Client-Lauf ueber Loopback pruefbar. Der Schluessel selbst steht
 * nie im Log, nur 4 Hex-Ziffern Kennung zum Abgleich zwischen den Clients einer Lobby. */
static unsigned lrn_key_tag(const uint8_t k[LMK_KEY_LEN])
{
    unsigned h = 2166136261u;
    int i;
    for (i = 0; i < LMK_KEY_LEN; i++) h = (h ^ k[i]) * 16777619u;
    return (h ^ h >> 16) & 0xFFFFu;
}
/* W920: kann diese Sitzung einen Kampagnenkanal haben? Nein nur eindeutig: ausserhalb des Xbox-Live-Flusses bzw. laut
 * Spielmodus System Link oder Free Play (unlesbar zaehlt als moeglich). Entscheidet, ob ein Schluessel auf eine noch
 * nicht bereite Kampagnenbruecke wartet (lce_key_bridge). */
static int lrn_key_camp(void)
{
    int m = lrn_mode();
    return lrn_live() && m != LBR_MODE_SYSLINK && m != LBR_MODE_LIVEFREE;
}
static void lrn_key_start(const locnet *n)
{
    uint8_t rnd[LMK_KEY_LEN];
    if (!n) return;
    if (s_role != LRU_ROLE_HOST) {
        HLOG_I("LOCKEY: Mission %d - warte auf den Lobby-Schluessel des Hosts", s_mission_n);
        return;
    }
    if (BCryptGenRandom(NULL, rnd, (ULONG)sizeof rnd, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        HLOG_W("LOCKEY: kein Zufall fuer den Lobby-Schluessel (BCryptGenRandom) - Mission ohne Schluessel");
        return;
    }
    lmk_mission_host(&s_mk, rnd);
    SecureZeroMemory(rnd, sizeof rnd);
    HLOG_I("LOCKEY: Mission %d - Lobby-Schluessel gezogen (Kennung %04X), wird an die Mitspieler verteilt", s_mission_n,
           lrn_key_tag(s_mk.key));
    loc_campbots_lobby_key(s_mk.key, lrn_key_camp());
}
static void lrn_key_tick(locnet *n, u32 now)
{
    if (!n) return;
    if (s_role == LRU_ROLE_HOST) {
        uint8_t b[LMK_PKT_LEN];
        if (s_mk.have && lmk_build(b, (int)sizeof b, s_mk.key) > 0) lrn_send(n, b, LMK_PKT_LEN);
        return;
    }
    if (s_role == LRU_ROLE_JOIN && !s_mk.have) {
        int got;
        EnterCriticalSection(&s_cs);
        got = lmk_mission_join(&s_mk, &s_lmk, now, s_host_ip);
        LeaveCriticalSection(&s_cs);
        if (got) {
            HLOG_I("LOCKEY: Mission %d - Lobby-Schluessel vom Host uebernommen (Kennung %04X)", s_mission_n,
                   lrn_key_tag(s_mk.key));
            loc_campbots_lobby_key(s_mk.key, lrn_key_camp());
        }
    }
}
static void lrn_key_end(void)
{
    if (s_mk.have) HLOG_I("LOCKEY: Mission %d zu Ende - Lobby-Schluessel %04X verworfen", s_mission_n, lrn_key_tag(s_mk.key));
    else if (s_role == LRU_ROLE_JOIN) HLOG_I("LOCKEY: Mission %d ohne Lobby-Schluessel des Hosts", s_mission_n);
    EnterCriticalSection(&s_cs);
    lmk_mission_end(&s_mk, &s_lmk, s_role == LRU_ROLE_JOIN ? s_host_ip : 0u); /* W920: auch ohne Uebernahme "vorig" */
    memset(s_lmk.p, 0, sizeof s_lmk.p);
    LeaveCriticalSection(&s_cs);
}

static DWORD WINAPI lrn_thread(LPVOID unused)
{
    u32 loop = 0;
    SOCKET seen_sk[10] = {0};
    u32 conn_at[10] = {0};
    u32 newer_nonce = 0, mis_streak[LRU_MAXPEER] = {0}, bot_streak[LBR_MAXPEER] = {0}, last_tick = 0, tick_at = 0;
    u32 bot_need_hint = 0, bot_absent_done[LBR_MAXPEER] = {0};
    int bot_view_last = -2;
    LONG bot_apply_seen = 0;
    lru_clamp cl; /* W736: Missionsklammer (Beginn, Ende, Match verlassen) */
    int last_eff = -1, last_src = -1;
    int last_vs = 0;
    int fill_on = 0, fill_hint = 0; /* W836: Auffuellen in dieser Lobby begonnen / Warte-Hinweis geloggt */
    (void)unused;
    memset(&cl, 0, sizeof cl);
    for (;; loop++) {
        u32 now;
        locnet *n;
        unsigned local = g_cfg.loc_rule_clipdump_block ? LRU_BIT_CLIPDUMP : 0u;
        int inm = 0, ls, k, why;
        u32 jmark = 0, hint[3] = {0, 0, 0};
        if (s_wake) WaitForSingleObject(s_wake, 200); /* W668: Bot-Liste geaendert -> sofort senden */
        else Sleep(200);
        now = GetTickCount();
        n = loc_net_core();
        ls = lrn_lobby_state();
        if (n) {
            /* Mission = Spieltick laeuft (Lobby: steht) bzw. eigener Lockstep-Rahmen (TCP-0x34 bzw. FUN_0004EC80) in den
             * letzten 3 s (Lauf R1b: Rahmen allein mit Luecken > 1,5 s) */
            LONG t34 = n->st.last34_ms, tow = g_loc_ls_own_ms;
            u32 tk = 0;
            __try {
                tk = *(volatile const u32 *)(uintptr_t)LRN_TICK;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                tk = 0;
            }
            if (tk != last_tick) {
                last_tick = tk;
                if (tk) tick_at = now | 1u;
            }
            hint[0] = (u32)t34; /* W736: Frische und "nach dem Verlassen des Matches" prueft lru_clamp_mission */
            hint[1] = (u32)tow;
            hint[2] = tick_at;
            jmark = (u32)n->join_ms;
            if (n->tun && !s_tun_set) {
                loctun_set_app2(n->tun, (uint16_t)LRU_PORT_GP, lrn_tun_rx);
                s_tun_set = 1;
                HLOG_I("LOCRULE: Regelkanal ueber den eigenen Transport (SBT2-Datagramm, Spielport %u, nicht an das Spiel)",
                       LRU_PORT_GP);
            }
            if (!n->tun && s_sock == INVALID_SOCKET && !s_sock_fail) lrn_sock_open(n);
            if (!n->tun) lrn_poll_raw(n);
        }
        if (ls == 0x22 || ls == 0x23) s_t_host = now | 1u; /* eigenes Spiel bietet ein Match an = Host */
        /* neue Runde: Host bietet an, neue Beitrittsanfrage oder (W736) das Spiel hat das Match verlassen */
        if ((why = lru_clamp_lobby(&cl, ls, now, s_t_host, jmark)) != 0)
            HLOG_I("LOCRULE: Lobby nach Mission %d erkannt (%s, Lobby-Zustand 0x%02X) - Regel wird neu bestimmt", s_mission_n,
                   lru_free_name(why), ls & 0xFF);
        inm = cl.ph.frozen;
        if (!inm) { /* Rolle und Regel nur ausserhalb der Mission; in der Mission bleibt beides fest */
            u32 jt = n ? (u32)n->join_ms : 0u;
            int role = LRU_ROLE_OFFLINE, src = LRU_SRC_LOCAL;
            unsigned eff;
            if (n) {
                if (s_t_host && (!jt || (LONG)(s_t_host - jt) > 0)) role = LRU_ROLE_HOST;
                else if (jt) role = LRU_ROLE_JOIN;
            }
            s_role = role;
            s_host_ip = role == LRU_ROLE_JOIN ? (u32)n->join_ip : 0u;
            EnterCriticalSection(&s_cs);
            eff = lru_decide(&s_lru, role, s_host_ip, local, &src);
            if (src == LRU_SRC_HOST_NEWER) {
                const lru_peer *P = lru_find(&s_lru, s_host_ip);
                u32 nn = P ? P->nonce : 1u;
                LeaveCriticalSection(&s_cs);
                if (nn != newer_nonce && n) { /* einmal je Host-Prozess: trennen + Hinweis */
                    newer_nonce = nn;
                    s_kill_newer++;
                    s_kills += (u32)lrn_kill_ip(n, s_host_ip);
                    HLOG_W("LOCRULE: Host nutzt einen neueren Regelsatz (unbekannte Regel) - Verbindung getrennt, bitte "
                           "aktualisieren");
                    sb_lang_w("loc.rule_newer_t", s_t1, 200);
                    sb_lang_w("loc.rule_newer_d", s_t2, 320);
                    lrn_toast();
                }
            } else {
                LeaveCriticalSection(&s_cs);
            }
            InterlockedExchange(&s_eff, (LONG)eff);
            InterlockedExchange(&s_src, (LONG)src);
            if ((int)eff != last_eff || src != last_src) {
                HLOG_I("LOCRULE clipdump=%u quelle=%s (Rolle %s, Einstellung %u, Lobby)", eff & LRU_BIT_CLIPDUMP,
                       src == LRU_SRC_LOCAL ? "lokal" : "host", lrn_role_name(role), local);
                if (src == LRU_SRC_HOST_OLD) HLOG_I("LOCRULE: Host ohne Regel-Feld (aelterer Client) - Original-Regel");
                last_eff = (int)eff;
                last_src = src;
            }
            { /* W668: Bot-Liste des Matches (Host/offline: eigene, Beitretender: die des Hosts) */
                lbr_roster br;
                int bsrc = LBR_SRC_LOCAL;
                u32 h;
                int sl = lrn_botnet(); /* W836: Bot-Sitzung (System Link oder Xbox Live), nicht mehr nur System Link */
                int fm = sl ? lrn_fill_min() : 0;
                int kind = lrn_kind(), camp = kind == LBR_SESS_CAMPAIGN; /* W864 */
                InterlockedExchange(&s_fill_min, fm);
                if (why) fill_on = 0; /* neue Lobby-Runde: die Kampagnen-Liste beginnt neu */
                if ((fm > 0 || camp) && role == LRU_ROLE_HOST) lrn_fill(fm, camp, &fill_on, &fill_hint);
                else fill_on = 0;
                if (kind == LBR_SESS_SYSLINK || kind == LBR_SESS_LIVEFREE) lrn_camp_leave(); /* W864: eigene Liste zurueck */
                EnterCriticalSection(&s_cs);
                lbr_decide_mode(&s_lbr, role, s_host_ip, &s_bot_local, sl, &br, &bsrc); /* W689/W836: nur in Bot-Sitzungen */
                h = lbr_hash(&br);
                if (!lbr_equal(&br, &s_bot_eff) || bsrc != (int)s_bot_src) {
                    s_bot_eff = br;
                    InterlockedIncrement(&s_bot_gen);
                    LeaveCriticalSection(&s_cs);
                    HLOG_I("LOCBOTS: Bot-Liste %d Bots (Gegner %d, Verbuendete %d) Pruefsumme %08X Quelle %s (Rolle %s, Lobby)", br.n,
                           lbr_count_side(&br, LBR_SIDE_ENEMY), lbr_count_side(&br, LBR_SIDE_ALLY), h, lbr_src_name(bsrc),
                           lrn_role_name(role));
                } else {
                    LeaveCriticalSection(&s_cs);
                }
                InterlockedExchange(&s_bot_src, bsrc);
                InterlockedExchange(&s_bot_role, role);
                if (n) InterlockedExchange(&n->pub_bots, role == LRU_ROLE_HOST ? br.n : 0); /* W689: Lobbyliste ("bots") */
                if (n) /* W846 KAMP-K51: Bot-Plaetze je Seite fuer die eigene Xbox-Live-Session (Transport meldet) */
                    InterlockedExchange(&n->pub_bot_sides,
                                        lvb_pack(role == LRU_ROLE_HOST && sl, lbr_count_side(&br, LBR_SIDE_ALLY),
                                                 lbr_count_side(&br, LBR_SIDE_ENEMY)));
                /* W689: Beitretender ohne Bot-Kern (Haken nicht gesetzt, z. B. Byte-Mismatch) in einer Lobby mit Bots: einmal je Host-Liste
                 * Hinweis; der Host trennt ihn vor dem Start (lbr_admit LBR_ADM_NOCORE) */
                if (role == LRU_ROLE_JOIN && br.n > 0 && !loc_bot_session()) {
                    if (h != bot_need_hint) {
                        bot_need_hint = h;
                        HLOG_W("LOCBOTS: der Host nutzt %d Bots - dieser Client kann keine Bots rechnen (Bot-Kern aus: "
                               "Haken nicht gesetzt); der Host trennt die Verbindung", br.n);
                        sb_lang_w("loc.bots_need_t", s_t1, 200);
                        sb_lang_w("loc.bots_need_d", s_t2, 320);
                        lrn_toast();
                    }
                } else if (!br.n) {
                    bot_need_hint = 0;
                }
                /* W824 KAMP-K31: Host in der Lobby einer Bot-Sitzung (W836: System Link oder Xbox Live) - Bot-Plan anfragen/
                 * anwenden (W958: Kampagne mit der Paarung aus dem Spiel, sonst nur mit Labor-Schalter loc_camp_bots) */
                loc_campbots_tick(role == LRU_ROLE_HOST, sl != 0, camp, (n && n->tun) ? loctun_account(n->tun) : 0u, now);
                if (role == LRU_ROLE_JOIN && br.n > 0) { /* W689: Anzeige aus eigener Sicht (Log bei Aenderung) */
                    int vf = 0, vb = 0, vk;
                    vk = loc_rule_bots_view(&vf, &vb) ? (vf | vb << 1 | h << 2) : -1;
                    if (vk != bot_view_last) {
                        bot_view_last = vk;
                        HLOG_I("LOCBOTS: Anzeige beim Beitretenden: %s%s (Seiten der Liste relativ zum Host)",
                               vk < 0 ? "Seiten nicht lesbar" : vf ? "andere Seite als der Host - Gegner/Verbuendete getauscht"
                                                                    : "Seite des Hosts",
                               vb ? ", Battle Royal: alle Bots Gegner" : "");
                    }
                }
            }
        }
        /* W836 K32: Transport + Abrisse der Treffpunkt-Verbindung fuer das Bot-Ergebnis (vor Missionsstart/bg_tick) */
        loc_campbots_session(n ? (const void *)n->tun : NULL, (n && n->tun) ? loctun_ctl_breaks(n->tun) : 0u);
        /* Host in der Lobby (Angebot): nie Mission (Spieltick dort ohne Bedeutung) */
        if (lru_clamp_mission(&cl, hint, 3, now, ls == 0x22 || ls == 0x23, s_t_host, jmark)) inm = 1;
        if (inm && !s_mission) {
            InterlockedExchange(&s_mission, 1);
            s_mission_n++;
            loc_campbots_mission_start(); /* W824 K32: Plan dieser Mission fuer das Ergebnis merken */
            lrn_key_start(n);             /* W911: Lobby-Schluessel (Host zieht, Beitretende warten) */
            HLOG_I("LOCRULE clipdump=%ld quelle=%s (Mission %d, Rolle %s, Spieler %d, %s)", s_eff & LRU_BIT_CLIPDUMP,
                   s_src == LRU_SRC_LOCAL ? "lokal" : "host", s_mission_n, lrn_role_name(s_role), lrn_self(),
                   lru_src_name((int)s_src));
        } else if (!inm && s_mission) {
            InterlockedExchange(&s_mission, 0);
            lrn_key_end();                               /* W911 */
            InterlockedExchange(&s_bot_have_applied, 0); /* W668: naechste Mission meldet ihre Liste neu */
            loc_campbots_reset();                        /* W824: naechstes Gefecht = neuer Bot-Plan */
            HLOG_I("LOCRULE: Mission %d zu Ende, Regel frei (Magazinwechsel: Pause behalten %ld, Original %ld)", s_mission_n,
                   s_kept, s_passed);
            HLOG_I("LOCBOTS: Match %d zu Ende - Bot-Liste wieder frei (Rolle %s, %s)", s_mission_n,
                   lrn_role_name((int)s_bot_role), s_bot_role == LBR_ROLE_JOIN ? "nur der Host aendert sie" : "aenderbar");
        }
        loc_campbots_bg_tick(s_role == LRU_ROLE_HOST, now); /* W824 K32/K33: Seitenzahlen, Bot-Ergebnis vom Missionsende */
        if (!n) {
            if (g_cfg.loc_clip_diag && loop % 5u == 0u) lrn_diag(now);
            continue;
        }
        { /* SBRU senden */
            uint8_t b[LRU_PKT_LEN];
            int len = lru_build(b, (int)sizeof b, s_lru.nonce, inm ? lrn_self() : -1, local, inm, (unsigned)s_eff);
            if (len > 0) {
                lrn_send(n, b, len);
                s_lru.tx++;
            }
        }
        { /* W668: SBBT senden - wirksame Liste, in der Mission die angewandte (Gegenprobe) */
            uint8_t bb[LBR_PKT_MAXLEN]; /* W705: v2 mit Einzel-VT */
            lbr_roster br;
            int len;
            EnterCriticalSection(&s_cs);
            br = (inm && s_bot_have_applied) ? s_bot_applied : s_bot_eff;
            LeaveCriticalSection(&s_cs);
            len = lbr_build(bb, (int)sizeof bb, s_lbr.nonce,
                            ((inm && s_bot_have_applied) ? LBR_FL_MISSION : 0u) | (loc_bot_session() ? LBR_FL_READY : 0u), &br);
            if (len > 0) {
                lrn_send(n, bb, len);
                s_lbr.tx++;
            }
        }
        if (inm) lrn_key_tick(n, now); /* W911: SBMK senden (Host) bzw. Schluessel uebernehmen (Beitretender) */
        /* Host: Mitspieler zulassen (abweichende Regel braucht ein Regel-Feld) */
        if (s_role == LRU_ROLE_HOST) {
            for (k = 0; k < 10; k++) {
                SOCKET sk = lrn_slot(k);
                u32 ip;
                int adm, badm;
                if (!sk) {
                    seen_sk[k] = 0;
                    continue;
                }
                if (sk != seen_sk[k]) {
                    seen_sk[k] = sk;
                    conn_at[k] = now;
                }
                ip = lrn_sock_ip(sk);
                if (!ip) continue;
                EnterCriticalSection(&s_cs);
                adm = lru_admit(&s_lru, ip, (unsigned)s_eff, now, conn_at[k]);
                badm = adm ? lbr_admit(&s_lbr, ip, (inm && s_bot_have_applied) ? &s_bot_applied : &s_bot_eff, now, conn_at[k])
                           : LBR_ADM_OK;
                if (badm != LBR_ADM_OK) { /* W668: Bots brauchen den Bot-Kern; W689: auch einsatzbereit (LBR_FL_READY) */
                    int nb = s_bot_eff.n;
                    LeaveCriticalSection(&s_cs);
                    locnet_guard_kill(n, sk, LGUARD_V_STATE);
                    s_kills++;
                    if (badm == LBR_ADM_NOCORE) {
                        s_bot_kill_core++;
                        HLOG_W("LOCBOTS: Mitspieler Platz %d ohne Bot-Kern (Haken nicht gesetzt oder alter Stand) bei %d "
                               "Bots - getrennt%s", k, nb, inm ? " (Mission)" : " (Lobby)");
                        sb_lang_w("loc.bots_core_t", s_t1, 200);
                        sb_lang_w("loc.bots_core_d", s_t2, 320);
                    } else {
                        s_bot_kill_old++;
                        HLOG_W("LOCBOTS: Mitspieler Platz %d ohne Bot-Liste (aelterer Client) bei %d Bots - getrennt%s", k, nb,
                               inm ? " (Mission)" : " (Lobby)");
                        sb_lang_w("loc.bots_old_t", s_t1, 200);
                        sb_lang_w("loc.bots_old_d", s_t2, 320);
                    }
                    lrn_toast();
                    seen_sk[k] = 0;
                    continue;
                }
                LeaveCriticalSection(&s_cs);
                if (!adm) {
                    locnet_guard_kill(n, sk, LGUARD_V_STATE);
                    s_kills++;
                    s_kill_old++;
                    HLOG_W("LOCRULE: Mitspieler Platz %d ohne Regel-Feld (aelterer Client) bei Regel clipdump=%ld - "
                           "getrennt%s", k, s_eff & LRU_BIT_CLIPDUMP, inm ? " (Mission)" : " (Lobby)");
                    sb_lang_w("loc.rule_old_t", s_t1, 200);
                    sb_lang_w("loc.rule_old_d", s_t2, 320);
                    lrn_toast();
                    seen_sk[k] = 0;
                }
            }
        }
        /* Gegenprobe in der Mission: angewandte Regel gleich (Host: jeder Mitspieler; Beitretender: der Host) */
        if (inm) {
            int i;
            for (i = 0; i < LRU_MAXPEER; i++) {
                const lru_peer *P = &s_lru.p[i];
                int bad;
                u32 ip;
                EnterCriticalSection(&s_cs);
                ip = P->ip;
                bad = P->used && (s_role == LRU_ROLE_HOST || (s_role == LRU_ROLE_JOIN && ip == s_host_ip)) &&
                      lru_mismatch(P, (unsigned)s_eff, now);
                LeaveCriticalSection(&s_cs);
                mis_streak[i] = bad ? mis_streak[i] + 1u : 0u;
                if (mis_streak[i] == 2u) { /* zweimal in Folge (400 ms) */
                    s_kills += (u32)lrn_kill_ip(n, ip);
                    s_kill_mis++;
                    HLOG_W("LOCRULE: angewandte Regel weicht ab (eigene clipdump=%ld, Rolle %s) - Verbindung getrennt",
                           s_eff & LRU_BIT_CLIPDUMP, lrn_role_name(s_role));
                    sb_lang_w("loc.rule_mis_t", s_t1, 200);
                    sb_lang_w("loc.rule_mis_d", s_t2, 320);
                    lrn_toast();
                }
            }
            for (i = 0; i < LBR_MAXPEER && s_bot_have_applied; i++) { /* W668: angewandte Bot-Liste gleich */
                const lbr_peer *P = &s_lbr.p[i];
                int bad;
                u32 ip;
                EnterCriticalSection(&s_cs);
                ip = P->ip;
                bad = P->used && (s_role == LRU_ROLE_HOST || (s_role == LRU_ROLE_JOIN && ip == s_host_ip)) &&
                      lbr_mismatch(P, &s_bot_applied, now);
                LeaveCriticalSection(&s_cs);
                bot_streak[i] = bad ? bot_streak[i] + 1u : 0u;
                if (bot_streak[i] == 2u) {
                    s_kills += (u32)lrn_kill_ip(n, ip);
                    s_bot_kill_mis++;
                    HLOG_W("LOCBOTS: angewandte Bot-Liste weicht ab (eigene %08X, Rolle %s) - Verbindung getrennt",
                           lbr_hash(&s_bot_applied), lrn_role_name(s_role));
                    sb_lang_w("loc.bots_mis_t", s_t1, 200);
                    sb_lang_w("loc.bots_mis_d", s_t2, 320);
                    lrn_toast();
                }
            }
            if (s_bot_apply_gen != bot_apply_seen) { /* W689: neue Mission mit angewandter Liste */
                bot_apply_seen = s_bot_apply_gen;
                memset(bot_absent_done, 0, sizeof bot_absent_done);
            }
            for (i = 0; i < LBR_MAXPEER && s_bot_have_applied; i++) { /* W689: Mitspieler rechnet keine Bots */
                const lbr_peer *P = &s_lbr.p[i];
                int bad;
                u32 ip;
                if (bot_absent_done[i]) continue;
                EnterCriticalSection(&s_cs);
                ip = P->ip;
                bad = P->used && (s_role == LRU_ROLE_HOST || (s_role == LRU_ROLE_JOIN && ip == s_host_ip)) &&
                      lbr_mission_absent(P, &s_bot_applied, now, s_bot_applied_ms);
                LeaveCriticalSection(&s_cs);
                if (bad && s_role == LRU_ROLE_HOST && !lrn_ip_connected(ip)) bad = 0; /* nur Mitspieler im Match */
                if (!bad) continue;
                bot_absent_done[i] = 1;
                s_kills += (u32)lrn_kill_ip(n, ip);
                s_bot_kill_absent++;
                HLOG_W("LOCBOTS: %s meldet %u s nach dem Start keine Mission mit Bots (rechnet keine Bots) - Verbindung "
                       "getrennt (Rolle %s)", s_role == LRU_ROLE_HOST ? "Mitspieler" : "Host", LBR_MISSION_MS / 1000u,
                       lrn_role_name(s_role));
                sb_lang_w("loc.bots_mis_t", s_t1, 200);
                sb_lang_w("loc.bots_mis_d", s_t2, 320);
                lrn_toast();
            }
        }
        if (n->tun) { /* W420: steelnet nur mit gleicher Client-Version - Ablehnung im Spiel melden */
            char need[16], peer[16];
            int vs = loctun_version_state(n->tun, need, (int)sizeof need, peer, (int)sizeof peer);
            if (vs && vs != last_vs) {
                wchar_t t1[200], fmt[300], t2[300], wn[16];
                int i;
                for (i = 0; i < 15 && need[i]; i++) wn[i] = (wchar_t)(unsigned char)need[i];
                wn[i] = 0;
                if (vs == 3) sb_lang_w("loc.ver_t_lan", fmt, 300); /* W454: LAN */
                else sb_lang_w("loc.ver_t", fmt, 300);
                if (wcsstr(fmt, L"%s")) _snwprintf_s(t1, 200, _TRUNCATE, fmt, wn[0] ? wn : L"?");
                else wcsncpy_s(t1, 200, fmt, _TRUNCATE);
                if (vs == 1) sb_lang_w("loc.ver_d_srv", t2, 300);
                else if (vs == 3) sb_lang_w("loc.ver_d_lan", t2, 300); /* W454: LAN-Mitspieler */
                else sb_lang_w("loc.ver_d_peer", t2, 300);
                notify_post(NF_PROBLEM, "net.version", t1, t2, 15000u, 0); /* W787 */
                HLOG_W("LOCVER: %s - %s braucht dieselbe Version (%s), Hinweis im Spiel",
                       vs == 1 ? "Treffpunkt lehnt ab" : "Mitspieler mit anderer Version abgelehnt", vs == 3 ? "LAN" : "steelnet",
                       need[0] ? need : "?");
            }
            last_vs = vs;
        }
        if (g_cfg.loc_clip_diag && loop % 5u == 0u) lrn_diag(now);
        if (loop % 150u == 0u) {
            HLOG_I("LOCRULE-TEL: gesendet=%u empfangen=%u ungueltig=%u eigene=%u voll=%u getrennt=%u (alt %u, abweichend %u, "
                   "neuer %u) Magazinwechsel: behalten=%ld original=%ld",
                   s_lru.tx, s_lru.rx_ok, s_lru.rx_bad, s_lru.rx_self, s_lru.rx_full, s_kills, s_kill_old, s_kill_mis,
                   s_kill_newer, s_kept, s_passed);
            HLOG_I("LOCBOTS-TEL: gesendet=%u empfangen=%u ungueltig=%u eigene=%u voll=%u getrennt alt=%u abweichend=%u "
                   "ohne-Kern=%u ohne-Mission=%u Bots=%d Kern=%d Quelle=%s", s_lbr.tx, s_lbr.rx_ok, s_lbr.rx_bad, s_lbr.rx_self,
                   s_lbr.rx_full, s_bot_kill_old, s_bot_kill_mis, s_bot_kill_core, s_bot_kill_absent, s_bot_eff.n,
                   loc_bot_session(), lbr_src_name((int)s_bot_src));
        }
    }
}

/* ------------------------------------------------------------------ W668 BOT-NEXT: Bot-Liste (API) */
static volatile LONG s_bot_init;
static SRWLOCK s_bot_init_lock = SRWLOCK_INIT;

/* Eigene Liste aus der Konfiguration (Schnellstart des Launchers bzw. Labor): loc_bots=1 und loc_bots_roster ("e1r,a23")
 * oder - leer - loc_bots_enemies/_allies/_skill. Seed: loc_bots_seed, 0 = zufaellig (gilt dann fuer alle Clients, weil
 * die Beitretenden den Seed des Hosts uebernehmen). */
static void lrn_bots_init(void)
{
    lbr_roster r;
    u32 seed;
    AcquireSRWLockExclusive(&s_bot_init_lock);
    if (s_bot_init) {
        ReleaseSRWLockExclusive(&s_bot_init_lock);
        return;
    }
    seed = g_cfg.loc_bots_seed;
    if (!seed) {
        LARGE_INTEGER q;
        QueryPerformanceCounter(&q);
        seed = (u32)(q.QuadPart * 2654435761u) ^ (u32)GetCurrentProcessId() ^ GetTickCount();
        if (!seed) seed = 1u;
    }
    lbr_clear(&r, seed);
    if (g_cfg.loc_bots) {
        if (g_cfg.loc_bots_roster[0]) {
            if (!lbr_parse_text(g_cfg.loc_bots_roster, &r, seed)) {
                HLOG_W("LOCBOTS: loc_bots_roster ungueltig - keine Bots (Form \"e1r,a23,e2v151,e1r+50\": Seite e/a, Staerke 0-3, VT r/1/2/3 oder v + Typ 2-stellig + Preset, optional +1..99 Feinstaerke)");
                lbr_clear(&r, seed);
            }
        } else {
            lbr_from_counts(&r, g_cfg.loc_bots_enemies < 0 ? 0 : g_cfg.loc_bots_enemies,
                            g_cfg.loc_bots_allies < 0 ? 0 : g_cfg.loc_bots_allies, g_cfg.loc_bots_skill, seed);
        }
    }
    s_bot_local = r;
    InterlockedExchange(&s_bot_init, 1);
    ReleaseSRWLockExclusive(&s_bot_init_lock);
    HLOG_I("LOCBOTS: eigene Bot-Liste %d Bots (Gegner %d, Verbuendete %d, aus der Konfiguration, loc_bots=%d)", r.n,
           lbr_count_side(&r, LBR_SIDE_ENEMY), lbr_count_side(&r, LBR_SIDE_ALLY), g_cfg.loc_bots);
}

int loc_rule_bots_get(lbr_roster *out, int *src, int *role)
{
    int m;
    lrn_bots_init();
    if (!s_inst) { /* ohne Regelkanal (z. B. Selbsttest-Aufbau): eigene Liste */
        if (out) *out = s_bot_local;
        if (src) *src = LBR_SRC_LOCAL;
        if (role) *role = LBR_ROLE_OFFLINE;
        return 0;
    }
    EnterCriticalSection(&s_cs);
    if (out) *out = s_bot_eff;
    m = (int)s_mission;
    LeaveCriticalSection(&s_cs);
    if (src) *src = (int)s_bot_src;
    if (role) *role = (int)s_bot_role;
    return m;
}

int loc_rule_bots_local(lbr_roster *out)
{
    lrn_bots_init();
    if (!s_inst) {
        if (out) *out = s_bot_local;
        return 1;
    }
    EnterCriticalSection(&s_cs);
    if (out) *out = s_bot_local;
    LeaveCriticalSection(&s_cs);
    return 1;
}

static int lrn_bots_set(const lbr_roster *r, int plan)
{
    int ok = 0, kind;
    if (!r || !lbr_valid(r)) return 0;
    lrn_bots_init();
    if (!s_inst) {
        s_bot_local = *r;
        return 1;
    }
    kind = lrn_kind(); /* W864: ausserhalb von s_cs lesen */
    EnterCriticalSection(&s_cs);
    /* nur Host/offline, nur in der Lobby; W824 N5: ein Kampagnenplan auch nicht mehr, sobald das Spiel die Liste fuer
     * den Missionsstart genommen hat (lb_prepare -> loc_rule_bots_applied), bevor dieser Thread die Mission erkennt */
    if (!s_mission && s_bot_role != LBR_ROLE_JOIN && !(plan && s_bot_have_applied) &&
        (plan || kind != LBR_SESS_CAMPAIGN)) { /* W864: in der Kampagne nie von Hand (nur Auffuellen/Bot-Plan) */
        s_bot_local = *r;
        ok = 1;
    }
    LeaveCriticalSection(&s_cs);
    if (ok) {
        HLOG_I("LOCBOTS: eigene Bot-Liste geaendert: %d Bots (Gegner %d, Verbuendete %d) Pruefsumme %08X", r->n,
               lbr_count_side(r, LBR_SIDE_ENEMY), lbr_count_side(r, LBR_SIDE_ALLY), lbr_hash(r));
        if (s_wake) SetEvent(s_wake);
    }
    return ok;
}

int loc_rule_bots_set_local(const lbr_roster *r) { return lrn_bots_set(r, 0); }

int loc_rule_bots_set_plan(const lbr_roster *r) { return lrn_bots_set(r, 1); }

int loc_rule_bots_applied_get(lbr_roster *out)
{
    int have;
    if (!s_inst) return 0;
    EnterCriticalSection(&s_cs);
    have = (int)s_bot_have_applied;
    if (have && out) *out = s_bot_applied;
    LeaveCriticalSection(&s_cs);
    return have;
}

void loc_rule_bots_applied(const lbr_roster *r)
{
    if (!s_inst || !r) return;
    EnterCriticalSection(&s_cs);
    s_bot_applied = *r;
    s_bot_applied_ms = GetTickCount();
    lbr_mission_reset(&s_lbr); /* W689: Rueckfallpruefung - wer meldet die Mission mit Bots? */
    InterlockedIncrement(&s_bot_apply_gen);
    InterlockedExchange(&s_bot_have_applied, 1); /* W824 N5: unter s_cs, damit lrn_bots_set (Plan) es sicher sieht */
    LeaveCriticalSection(&s_cs);
    HLOG_I("LOCBOTS: Mission mit %d Bots (Pruefsumme %08X, Rolle %s)", r->n, lbr_hash(r), lrn_role_name((int)s_bot_role));
    if (s_wake) SetEvent(s_wake);
}

int loc_rule_botnet(void) { return lrn_botnet(); }
int loc_rule_fac_session(void) { return lbr_fac_session(lrn_mode(), lrn_live()); } /* W863: ohne lokalen Schalter */
int loc_rule_bots_fill(void) { return (int)s_fill_min; }
int loc_rule_bots_kind(void) { return lrn_kind(); }

int loc_rule_bots_view(int *flip, int *br)
{
    int ok = 1, f = 0, b = 0;
    __try {
        b = *(volatile const u32 *)(uintptr_t)LRN_GMODE == 1u;
        if (s_bot_role == LBR_ROLE_JOIN) {
            u32 P = *(volatile const u32 *)(uintptr_t)LRN_PEERS, op = *(volatile const u32 *)(uintptr_t)LRN_OWNPILOT;
            if (P && op)
                f = ((*(volatile const uint8_t *)(uintptr_t)(op + 0x24u)) & 1u) !=
                    ((*(volatile const uint8_t *)(uintptr_t)(P + 0x4Cu + 0x24u)) & 1u);
            else
                ok = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = 0;
        f = b = 0;
    }
    if (flip) *flip = f;
    if (br) *br = b;
    return ok;
}

int loc_rule_bots_view_side(int side, int flip, int br)
{
    if (br) return LBR_SIDE_ENEMY;
    return flip ? (side == LBR_SIDE_ALLY ? LBR_SIDE_ENEMY : LBR_SIDE_ALLY) : side;
}

void loc_rule_bots_hostmig(int me_new, int live)
{
    lbr_roster r;
    int ok = 0, src, kind;
    if (!s_inst || !me_new) return;
    kind = lrn_kind();
    if (!lbr_hostmig_take(live, kind)) { /* W864: Xbox Live nur Free Play (Kampagne: Liste der Kampagne) */
        HLOG_I("LOCBOTS: Host-Wechsel (Xbox Live, Sitzung %s) - Bot-Liste wird nicht uebernommen", lbr_kind_name(kind));
        return;
    }
    lrn_bots_init();
    EnterCriticalSection(&s_cs);
    src = (int)s_bot_src;
    if (s_bot_role == LBR_ROLE_JOIN && src == LBR_SRC_HOST) { /* Liste des bisherigen Hosts liegt vor */
        r = s_bot_eff;
        s_bot_local = r;
        ok = 1;
    }
    LeaveCriticalSection(&s_cs);
    if (ok) {
        HLOG_I("LOCBOTS: Host-Wechsel%s - neuer Host uebernimmt die Bot-Liste des bisherigen Hosts: %d Bots (Gegner %d, "
               "Verbuendete %d) Pruefsumme %08X (nur im Speicher)", live ? " (Xbox Live Free Play)" : "", r.n,
               lbr_count_side(&r, LBR_SIDE_ENEMY), lbr_count_side(&r, LBR_SIDE_ALLY), lbr_hash(&r));
        if (s_wake) SetEvent(s_wake);
    } else {
        HLOG_I("LOCBOTS: Host-Wechsel - keine Liste des bisherigen Hosts (Quelle %s, Rolle %s) - eigene Liste bleibt",
               lbr_src_name(src), lrn_role_name((int)s_bot_role));
    }
}

void loc_rule_install(void)
{
    static const uint8_t k_call[5] = {0xE8, 0xCD, 0xFE, 0xFF, 0xFF}; /* call 0xCF390 */
    uint8_t *p = (uint8_t *)(uintptr_t)LRN_PATCH_VA;
    intptr_t rel = (uint8_t *)(void *)lrn_reload_reset - (p + 5);
    DWORD old;
    LARGE_INTEGER q;
    if (InterlockedExchange(&s_inst, 1)) return;
    if (memcmp(p, k_call, 5) != 0) {
        HLOG_E("LOCBYTES LOCRULE @0x%X: Byte-Mismatch - ABBRUCH (exit 7)", LRN_PATCH_VA);
        hlog_close();
        ExitProcess(7);
    }
    InitializeCriticalSection(&s_cs);
    QueryPerformanceCounter(&q);
    lru_init(&s_lru, (u32)(q.QuadPart ^ (q.QuadPart >> 32) ^ ((u32)GetCurrentProcessId() << 12)) | 1u);
    lbr_init(&s_lbr, s_lru.nonce); /* W668: Bot-Liste im selben Kanal */
    lrn_bots_init();
    s_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    InterlockedExchange(&s_eff, g_cfg.loc_rule_clipdump_block ? (LONG)LRU_BIT_CLIPDUMP : 0);
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xE8;
    memcpy(p + 1, &rel, 4);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    HLOG_I("LOCRULE: Eingriff Magazinwechsel Hauptwaffe @0x%X (FUN_000CF3C0 -> FUN_000CF390), Einstellung "
           "loc_rule_clipdump_block=%d (Host-Regel, Standard 1), Regelsatz %d",
           LRN_PATCH_VA, g_cfg.loc_rule_clipdump_block, LRU_RULESET);
    if (!CreateThread(NULL, 0, lrn_thread, NULL, 0, NULL)) HLOG_W("LOCRULE: Thread fehlt - Regel nur lokal");
}

int loc_rule_hud(int *on, int *src, int *mission)
{
    if (!s_inst) return 0;
    if (on) *on = (s_eff & LRU_BIT_CLIPDUMP) ? 1 : 0;
    if (src) *src = (int)s_src;
    if (mission) *mission = (int)s_mission;
    return 1;
}
