/* loc_solo.c - W555 SOLO-MODE (GitHub #144): System-Link-Spiel allein starten. Siehe loc_solo.h / loc_solo_rule.h,
 * LOC_BOOT §105.
 *
 * Eingriffe (nur mit loc_solo_start=1, System Link, offline; Originalbytes vorher verglichen, sonst Funktion aus):
 *   0xFC544  call FUN_000F3DF0(1)  Spieler der eigenen Seite beim BEGIN -> lsolo_cnt_mine (W851, nur Bots)
 *   0xFC54D  call FUN_000F3DF0(2)  Spieler der Gegenseite beim BEGIN   -> lsolo_cnt_other
 *   0xFC57E  call FUN_000F3DF0(0)  alle Spieler beim BEGIN (Modus 1)  -> lsolo_cnt_all
 *   0x57E01  call FUN_00052BA0 in der Lobby-Schleife (Abbruch 0x51, wenn eine Seite leer ist bzw. Modus 1 < 2)
 *                                                                     -> lsolo_cancel_check
 *   0x4EE2C  call FUN_00050EF0 in FUN_0004EDC0 (Stille-Regel: hoert der Spieler 400 Abfragen niemanden, nimmt er
 *            sich selbst heraus -> Missionsende Code 9; allein immer wahr)  -> lsolo_silence_check
 *   0x29C60  Einstieg FUN_00029C60 (Missionsende setzen)              -> lsolo_end_hook (Ruecksprung-Filter)
 * Mehrspieler bleibt unveraendert: Mit Mitspielern liefern die Zaehler den Originalwert, und das Missionsende greift
 * nur in einer scharfen Solo-Session, solange die Teilnehmermaske allein den eigenen Platz enthaelt.
 *
 * W711 BOT-UX (Nutzer 3.12.: Bots nur noch ueber die Lobby im Spiel): BEGIN-Pruefung (0xFC54D/0xFC57E) und Lobby-Abbruch
 * (0x57E01) sind auch ohne loc_solo_start installiert (Bots moeglich), in jeder
 * System-Link-Lobby (offline/LAN und ueber steelnet), W836 KAMP-K30 auch in Xbox-Live-Sitzungen (Kampagne, Live Free
 * Mission; dieselbe Lobby-Schleife). Regel (loc_solo_rule.h): Bots, die beim Missionsstart einen Platz
 * bekaemen (loc_bot_seats), zaehlen als Teilnehmer ihrer Seite. Ohne Bots liefern die Eingriffe den Originalwert.
 *
 * W851 KAMP-LOBBY (Nutzer 12.12.): Kampagnen-Lobbys starten erst mit 3 je Seite, Bots zaehlen mit. Die Mindestzahl je
 * Seite liefert loc_solo_begin_min (Eingriff @0xFC538 in loc_boot.c, Regel lsolo_begin_min); damit auch die eigene Seite
 * ihre Bots zaehlt, zaehlt lsolo_cnt_mine (0xFC544) wie lsolo_cnt_other. System Link: eigene Seite verlangt >= 1 (der Host
 * selbst), die Bots dort aendern am Ergebnis nichts. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loc_solo.h"
#include "loc_solo_rule.h"
#include "loc_bot.h" /* W711 BOT-UX: Bots zaehlen als Teilnehmer */
#include "loc_rulenet.h" /* W851: Mindestzahl des Auffuellens (loc_rule_bots_fill) */
#include "hcfg.h"
#include "hlog.h"

typedef uint32_t u32;

#define LSOLO_VA_BEGIN_MINE 0xFC544u  /* call 0xF3DF0 (push 1), W851 */
#define LSOLO_VA_BEGIN_OTHER 0xFC54Du /* call 0xF3DF0 (push 2) */
#define LSOLO_VA_BEGIN_ALL 0xFC57Eu   /* call 0xF3DF0 (push 0), Modus 1 */
#define LSOLO_VA_END 0x29C60u         /* FUN_00029C60: mov eax,[0x3068E0] */
#define LSOLO_VA_CANCEL 0x57E01u      /* call 0x52BA0 (Lobby-Schleife FUN_00057DA0) */
#define LSOLO_FN_CANCEL 0x52BA0u      /* FUN_00052BA0: Teilnehmer unter Mindestzahl -> Lobby-Zustand 0x51 */
#define LSOLO_FN_NSES 0x4FE70u        /* FUN_0004FE70: Teilnehmer der Session (Plaetze 0..9) */
#define LSOLO_VA_SILENCE 0x4EE2Cu     /* call 0x50EF0 (FUN_0004EDC0) */
#define LSOLO_FN_SILENCE 0x50EF0u     /* FUN_00050EF0: eigene Stille > 400 bzw. Mitspieler > 200 -> entfernen */
#define LSOLO_CONN 0x3116ACu          /* *: Verbindungstabelle, 16 B je Platz, +8 Stille-Zaehler */
#define LSOLO_VA_CNT 0xF3DF0u         /* FUN_000F3DF0(Maske): Teilnehmer zaehlen (1 eigene Seite, 2 Gegenseite) */
#define LSOLO_MODE_PTR 0x72799Cu      /* u8 0 Kampagne, 1 Live Free Mission, 2 System Link */
#define LSOLO_RULE_MODE 0x306B1Cu     /* Regel-Modus des Matches */
#define LSOLO_MASK 0x306830u          /* Teilnehmermaske der Mission */
#define LSOLO_ME 0x3071B0u            /* eigener Platz */
#define LSOLO_TEAM 0x5C515Cu          /* u16 Seite je Platz, Abstand 0xAE8 */
#define LSOLO_PTS0 0x3068D4u          /* Punkte Seite 0 / 1 (DIAG) */
#define LSOLO_PTS1 0x3068D8u
#define LSOLO_ENDED 0x3068E0u
#define LSOLO_G 0x361708u             /* Lobby-Automat G, Zustand G+0x15 */

typedef int(__cdecl *cnt_fn)(u32 mask);
typedef void(__cdecl *void_fn)(void);
typedef int(__cdecl *int_fn)(void);

static volatile LONG s_ok;      /* Eingriffe installiert */
static volatile LONG s_armed;   /* Solo-Session scharf */
static volatile LONG s_supp;    /* unterdrueckte Enden (Log-Grenze) */
static volatile LONG s_hint;    /* Host allein in der Lobby SESSION (NET-Panel) */
static int s_prev_ls = -1;

static unsigned rd_u8(u32 va)
{
    unsigned v = 0;
    __try { v = *(volatile const uint8_t *)(uintptr_t)va; } __except (EXCEPTION_EXECUTE_HANDLER) { v = 0xFFu; }
    return v;
}
static u32 rd_u32(u32 va)
{
    u32 v = 0;
    __try { v = *(volatile const u32 *)(uintptr_t)va; } __except (EXCEPTION_EXECUTE_HANDLER) { v = 0; }
    return v;
}

static int lsolo_cond(int participants)
{
    return lsolo_begin_ok(g_cfg.loc_solo_start, rd_u8(LSOLO_MODE_PTR), g_cfg.loc_lobby[0] != 0, g_cfg.loc_live != 0,
                          participants);
}

static void lsolo_arm(int on, const char *why)
{
    LONG was = InterlockedExchange(&s_armed, on ? 1 : 0);
    if (was != (on ? 1 : 0)) {
        HLOG_I("LOCSOLO: Solo-Session %s (%s)", on ? "an - BEGIN allein freigegeben, Ende nur durch Zeitlimit" : "aus",
               why);
        if (on) InterlockedExchange(&s_supp, 0);
    }
}

/* BEGIN, Modus != 1: Spieler der Gegenseite. W711: Bots mit Platz zaehlen mit (lsolo_count_bots). Allein ohne Bots
 * (Solo-Fall) zaehlt die Gegenseite als besetzt. */
static int __cdecl lsolo_cnt_other(u32 mask)
{
    int r = ((cnt_fn)(uintptr_t)LSOLO_VA_CNT)(mask);
    int all = ((cnt_fn)(uintptr_t)LSOLO_VA_CNT)(0u);
    int mine = 0, other = 0, nb = loc_bot_seats(&mine, &other);
    int rb = lsolo_count_bots(loc_bot_session(), r, other);
    if (rb != r) {
        HLOG_I("LOCBEGIN: Gegenseite %d Spieler + %d Bots (Bots mit Platz %d, eigene Seite %d) - BEGIN mit Bots", r, other,
               nb, mine);
        if (s_armed) lsolo_arm(0, "BEGIN mit Bots");
        return rb;
    }
    if (s_ok && lsolo_cond(all)) {
        lsolo_arm(1, "BEGIN, Host allein im System Link");
        return r < 9 ? 9 : r;
    }
    if (s_armed) lsolo_arm(0, "BEGIN mit Mitspielern");
    return r;
}

/* W851: BEGIN, Modus != 1: Spieler der eigenen Seite. Bots mit Platz zaehlen mit (lsolo_count_bots) - sonst koennte die
 * Kampagnen-Regel "3 je Seite" mit Bots auf der Seite des Hosts nie erfuellt werden. */
static int __cdecl lsolo_cnt_mine(u32 mask)
{
    int r = ((cnt_fn)(uintptr_t)LSOLO_VA_CNT)(mask);
    int mine = 0, other = 0, nb = loc_bot_seats(&mine, &other);
    int rb = lsolo_count_bots(loc_bot_session(), r, mine);
    if (rb != r)
        HLOG_I("LOCBEGIN: eigene Seite %d Spieler + %d Bots (Bots mit Platz %d, Gegenseite %d)", r, mine, nb, other);
    return rb;
}

/* W851: Mindestzahl je Seite fuer BEGIN (Eingriff @0xFC538, loc_boot.c). Auffuellen zaehlt nur mit Bot-Kern
 * (loc_bot_session), sonst bekaeme kein Bot einen Platz und die Lobby waere nie startbar. */
int __cdecl loc_solo_begin_min(int campaign)
{
    unsigned mb = rd_u8(LSOLO_MODE_PTR);
    int fm = loc_bot_session() ? loc_rule_bots_fill() : 0;
    int m = lsolo_begin_min(campaign != 0, mb, g_cfg.loc_camp_min_side, fm);
    HLOG_I("LOCBEGIN: Mindestzahl je Seite %d (%s; Modus %u, Kampagne %d, Auffuellen %d, loc_camp_min_side %d)", m,
           m == fm && mb != LSOLO_MODE_SYSLINK ? "Auffuellen der Lobby - Bots zaehlen mit"
           : g_cfg.loc_camp_min_side >= 1 ? "loc_camp_min_side (Beta)" : "Original",
           mb, campaign != 0, fm, g_cfg.loc_camp_min_side);
    return m;
}

/* BEGIN, Modus 1: alle Spieler (Original verlangt >= 2). W711: Bots mit Platz zaehlen mit. */
static int __cdecl lsolo_cnt_all(u32 mask)
{
    int r = ((cnt_fn)(uintptr_t)LSOLO_VA_CNT)(mask);
    int mine = 0, other = 0, nb = loc_bot_seats(&mine, &other);
    int rb = lsolo_count_bots(loc_bot_session(), r, nb);
    if (rb != r) {
        HLOG_I("LOCBEGIN: %d Spieler + %d Bots (Modus 1) - BEGIN mit Bots", r, nb);
        if (s_armed) lsolo_arm(0, "BEGIN mit Bots");
        return rb;
    }
    if (r == 1 && s_ok && lsolo_cond(r)) {
        lsolo_arm(1, "BEGIN, Host allein im System Link, Modus 1");
        return 2;
    }
    if (s_armed) lsolo_arm(0, "BEGIN mit Mitspielern");
    return r;
}

/* Lobby-Schleife: Abbruchpruefung (Zustand 0x51 "session was canceled ... dropped below the number of players").
 * In der scharfen Solo-Session, solange der Host allein ist, entfaellt sie; W711: ebenso, solange Bots mit Platz die
 * Mindestzahl halten (lsolo_cancel_bots_hold); sonst Original. */
static void __cdecl lsolo_cancel_check(void)
{
    static volatile LONG once, once_b;
    unsigned mb = rd_u8(LSOLO_MODE_PTR);
    int mine = 0, other = 0, nb;
    loc_bot_lobby_note(); /* W824 KAMP-K31: Lobby-Stand (Menschen, VTs) fuer den Bot-Plan - jede Runde der Lobby-Schleife */
    if (s_armed && mb == LSOLO_MODE_SYSLINK && ((int_fn)(uintptr_t)LSOLO_FN_NSES)() == 1) {
        if (!InterlockedExchange(&once, 1)) HLOG_I("LOCSOLO: Abbruchpruefung der Lobby (Mindestzahl) im Solo-Fall uebergangen");
        return;
    }
    nb = loc_bot_seats(&mine, &other);
    if (nb > 0 && lsolo_cancel_bots_hold(loc_bot_session(), rd_u32(LSOLO_RULE_MODE), other, nb)) {
        if (!InterlockedExchange(&once_b, 1))
            HLOG_I("LOCBEGIN: Abbruchpruefung der Lobby (Mindestzahl) - Bots halten sie (Gegenseite %d, alle %d)", other, nb);
        return;
    }
    ((void_fn)(uintptr_t)LSOLO_FN_CANCEL)();
}

/* Mission: eigener Stille-Zaehler. Allein hoert der Spieler nie jemanden; in der scharfen Solo-Session (Maske = nur
 * der eigene Platz) bleibt der Zaehler 0, sonst Original. */
static void __cdecl lsolo_silence_check(void)
{
    static volatile LONG once;
    u32 me = rd_u32(LSOLO_ME);
    if (s_armed && rd_u8(LSOLO_MODE_PTR) == LSOLO_MODE_SYSLINK && lsolo_alone(rd_u32(LSOLO_MASK), me)) {
        u32 tab = rd_u32(LSOLO_CONN);
        if (tab) {
            __try {
                *(volatile u32 *)(uintptr_t)(tab + me * 0x10u + 8u) = 0;
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
            if (!InterlockedExchange(&once, 1)) HLOG_I("LOCSOLO: eigene Stille-Regel (400 Abfragen ohne Mitspieler) im Solo-Fall aus");
        }
    }
    ((void_fn)(uintptr_t)LSOLO_FN_SILENCE)();
}

/* 1 = Missionsende unterdruecken */
static void lsolo_chain(const u32 *frame, char *o, int cap)
{
    int i, n = 0, k = 0;
    o[0] = 0;
    __try {
        for (i = 1; i < 96 && k < 10 && n >= 0 && n < cap - 12; i++) {
            u32 v = frame[i];
            if (v >= 0x11000u && v < 0x1E0000u) { n += sprintf_s(o + n, cap - n, " %X", v); k++; }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static int __cdecl lsolo_end_filter(u32 ret, u32 code, u32 delay, const u32 *frame)
{
    u32 mask, me, team, mode;
    int sup;
    (void)delay;
    if (!s_armed) return 0;
    mask = rd_u32(LSOLO_MASK);
    me = rd_u32(LSOLO_ME);
    team = me < 10u ? (u32)(*(volatile const uint16_t *)(uintptr_t)(LSOLO_TEAM + me * 0xAE8u)) : 0xFFFFu;
    mode = rd_u32(LSOLO_RULE_MODE);
    sup = lsolo_end_suppress(1, rd_u8(LSOLO_MODE_PTR), ret, code, mode, mask, me, team);
    if (sup) {
        if (InterlockedIncrement(&s_supp) <= 4)
            HLOG_I("LOCSOLO: Missionsende Code %u von 0x%X unterdrueckt (allein: Maske=0x%X Platz=%u Seite=%u Modus=%u "
                   "Punkte %u/%u)", code, ret, mask, me, team, mode, rd_u32(LSOLO_PTS0), rd_u32(LSOLO_PTS1));
    } else if (rd_u32(LSOLO_ENDED) == 0) {
        char ch[128];
        lsolo_chain(frame, ch, sizeof ch);
        HLOG_I("LOCSOLO: Missionsende Code %u von 0x%X (Maske=0x%X Platz=%u Seite=%u Modus=%u Punkte %u/%u, Stapel%s)", code,
               ret, mask, me, team, mode, rd_u32(LSOLO_PTS0), rd_u32(LSOLO_PTS1), ch);
    }
    return sup;
}

static __declspec(naked) void lsolo_end_hook(void)
{
    __asm {
        pushad
        lea eax, [esp + 32]
        push eax
        push dword ptr [esp + 44]
        push dword ptr [esp + 44]
        push dword ptr [esp + 44]
        call lsolo_end_filter
        add esp, 16
        test eax, eax
        popad
        jnz suppressed
        mov eax, dword ptr ds:[0x3068E0]
        push 0x29C65
        ret
    suppressed:
        xor eax, eax
        ret
    }
}

static int lsolo_put(u32 va, const uint8_t *expect, uint8_t op, void *target)
{
    uint8_t *p = (uint8_t *)(uintptr_t)va;
    intptr_t rel = (uint8_t *)target - (p + 5);
    DWORD old;
    if (memcmp(p, expect, 5) != 0) return 0;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = op;
    memcpy(p + 1, &rel, 4);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return 1;
}

void loc_solo_install(void)
{
    static const uint8_t k_mine[5] = { 0xE8, 0xA7, 0x78, 0xFF, 0xFF };  /* call 0xF3DF0 */
    static const uint8_t k_other[5] = { 0xE8, 0x9E, 0x78, 0xFF, 0xFF }; /* call 0xF3DF0 */
    static const uint8_t k_all[5] = { 0xE8, 0x6D, 0x78, 0xFF, 0xFF };   /* call 0xF3DF0 */
    static const uint8_t k_end[5] = { 0xA1, 0xE0, 0x68, 0x30, 0x00 };   /* mov eax,[0x3068E0] */
    static const uint8_t k_cancel[5] = { 0xE8, 0x9A, 0xAD, 0xFF, 0xFF }; /* call 0x52BA0 */
    static const uint8_t k_silence[5] = { 0xE8, 0xBF, 0x20, 0x00, 0x00 }; /* call 0x50EF0 */
    int solo = lsolo_session(g_cfg.loc_solo_start, g_cfg.loc_lobby[0] != 0, g_cfg.loc_live != 0);
    if (g_cfg.loc_solo_start && !solo)
        HLOG_I("LOCSOLO: loc_solo_start=1, aber %s - Solo nur offline im System Link, Original-Regel bleibt",
               g_cfg.loc_live ? "Xbox-Live-HLE" : "Treffpunkt (steelnet)");
    if (memcmp((const void *)(uintptr_t)LSOLO_VA_BEGIN_OTHER, k_other, 5) != 0 ||
        memcmp((const void *)(uintptr_t)LSOLO_VA_BEGIN_MINE, k_mine, 5) != 0 ||
        memcmp((const void *)(uintptr_t)LSOLO_VA_BEGIN_ALL, k_all, 5) != 0 ||
        memcmp((const void *)(uintptr_t)LSOLO_VA_CANCEL, k_cancel, 5) != 0 ||
        (solo && (memcmp((const void *)(uintptr_t)LSOLO_VA_END, k_end, 5) != 0 ||
                  memcmp((const void *)(uintptr_t)LSOLO_VA_SILENCE, k_silence, 5) != 0))) {
        HLOG_W("LOCBYTES LOCSOLO: Originalbytes BEGIN-Pruefung/Missionsende abweichend - Solo-Modus und Bot-Teilnehmer aus");
        return;
    }
    /* W711: BEGIN-Pruefung und Lobby-Abbruch auch fuer Bots (jede System-Link-Lobby, offline und ueber steelnet); ohne Bots
     * und ohne Solo liefern sie den Originalwert. Stille-Regel und Missionsende nur im Solo-Modus. */
    lsolo_put(LSOLO_VA_BEGIN_OTHER, k_other, 0xE8, (void *)lsolo_cnt_other);
    lsolo_put(LSOLO_VA_BEGIN_MINE, k_mine, 0xE8, (void *)lsolo_cnt_mine); /* W851 */
    lsolo_put(LSOLO_VA_BEGIN_ALL, k_all, 0xE8, (void *)lsolo_cnt_all);
    lsolo_put(LSOLO_VA_CANCEL, k_cancel, 0xE8, (void *)lsolo_cancel_check);
    HLOG_I("LOCBEGIN: Bots zaehlen als Teilnehmer (BEGIN-Pruefung @0x%X/@0x%X/@0x%X, Lobby-Abbruch @0x%X; System Link "
               "und Xbox-Live-Sitzungen, nur Bots mit Platz)", LSOLO_VA_BEGIN_MINE, LSOLO_VA_BEGIN_OTHER, LSOLO_VA_BEGIN_ALL,
               LSOLO_VA_CANCEL);
    if (!solo) return;
    lsolo_put(LSOLO_VA_SILENCE, k_silence, 0xE8, (void *)lsolo_silence_check);
    lsolo_put(LSOLO_VA_END, k_end, 0xE9, (void *)lsolo_end_hook);
    InterlockedExchange(&s_ok, 1);
    HLOG_I("LOCSOLO: Solo-Modus bereit (BEGIN-Pruefung @0x%X/@0x%X, Abbruch @0x%X, Stille @0x%X, Missionsende @0x%X) - "
           "System Link allein startbar, Ende durch Zeitlimit", LSOLO_VA_BEGIN_OTHER, LSOLO_VA_BEGIN_ALL, LSOLO_VA_CANCEL,
           LSOLO_VA_SILENCE, LSOLO_VA_END);
}

void loc_solo_frame(unsigned f)
{
    int ls = -1, hint = 0;
    (void)f;
    if (!s_ok) return;
    __try {
        const unsigned char *g = *(const unsigned char *const *)(uintptr_t)LSOLO_G;
        if (g) ls = g[0x15];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ls = -1;
    }
    /* Lobby SESSION des Hosts (0x22) bzw. Start-Rueckfrage (0x32/0x33), allein im System Link: Hinweis im NET-Panel */
    if ((ls == 0x22 || ls == 0x32 || ls == 0x33) && rd_u8(LSOLO_MODE_PTR) == LSOLO_MODE_SYSLINK)
        hint = ((int_fn)(uintptr_t)LSOLO_FN_NSES)() == 1;
    InterlockedExchange(&s_hint, hint);
    if (ls == s_prev_ls) return;
    s_prev_ls = ls;
    /* neue Session (Anlegen 4) bzw. Beitritt/Annahme (0x23 Anfrage beim Host, 0x24/0x2D/0x2E beim Mitspieler):
     * die Solo-Session ist vorbei */
    if (s_armed && (ls == 4 || ls == 0x23 || ls == 0x24 || ls == 0x2D || ls == 0x2E))
        lsolo_arm(0, ls == 4 ? "neue Session" : "Beitritt");
}

int loc_solo_active(void) { return s_ok && s_armed; }
int loc_solo_lobby_hint(void) { return s_ok && s_hint; }
