/* sb_discwait.c - W714 DISC-WAIT (siehe sb_discwait.h). */
#include "sb_discwait.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

static char g_dw_path[512];          /* Pfad relativ zu D:, klein, '\\'-getrennt */
static unsigned g_dw_n;              /* gleiche Fehlversuche in Folge */
static unsigned long long g_dw_last; /* Zeit des letzten Fehlversuchs (ms) */
static volatile LONG g_dw_lk;

static void dw_lock(void)
{
    while (InterlockedExchange(&g_dw_lk, 1)) {
        SwitchToThread();
    }
}

static void dw_unlock(void) { InterlockedExchange(&g_dw_lk, 0); }

/* Schreibweise vereinheitlichen: klein, '/' -> '\\', fuehrende Trenner weg (Spiele schreiben "D:\", "\" oder nichts). */
static void dw_norm(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    if (!cap) return;
    if (in) {
        while (*in == '\\' || *in == '/') in++;
        for (; *in && o + 1 < cap; in++) {
            char c = *in == '/' ? '\\' : *in;
            out[o++] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
        }
    }
    out[o] = '\0';
}

unsigned sb_dw_fail(const char *drel, unsigned long long now_ms)
{
    char p[sizeof g_dw_path];
    unsigned n;
    dw_norm(drel, p, sizeof p);
    dw_lock();
    if (g_dw_n && strcmp(g_dw_path, p) == 0) {
        if (g_dw_n < 0xFFFFFFFFu) g_dw_n++;
    } else {
        strcpy_s(g_dw_path, sizeof g_dw_path, p);
        g_dw_n = 1;
    }
    g_dw_last = now_ms;
    n = g_dw_n;
    dw_unlock();
    return n;
}

void sb_dw_ok(void)
{
    if (!g_dw_n) return; /* haeufigster Fall ohne Sperre */
    dw_lock();
    g_dw_n = 0;
    g_dw_path[0] = '\0';
    dw_unlock();
}

int sb_dw_log_this(unsigned n)
{
    while (n >= 10u && n % 10u == 0) n /= 10u; /* 1, 10, 100, 1000, ... (Zehnerpotenzen) */
    return n == 1;
}

int sb_dw_waiting(unsigned long long now_ms, char *drel, size_t cap, unsigned *n)
{
    int w;
    dw_lock();
    w = g_dw_n >= SB_DW_MIN && now_ms >= g_dw_last && now_ms - g_dw_last <= SB_DW_RECENT_MS;
    if (w) {
        if (drel && cap) strcpy_s(drel, cap, g_dw_path);
        if (n) *n = g_dw_n;
    }
    dw_unlock();
    return w;
}

int sb_dw_selftest(char *msg, size_t cap)
{
    char p[64] = "";
    unsigned n = 0, k, logged = 0;
    int fail = 0;
    unsigned long long t = 1000000ull;
    sb_dw_ok();
    if (sb_dw_fail("\\media\\sprdata\\spr100.uv", t) != 1) fail = 1;
    else if (sb_dw_fail("MEDIA/sprdata/SPR100.UV", t) != 2) fail = 2;              /* Schreibweise egal */
    else if (sb_dw_waiting(t, p, sizeof p, &n)) fail = 3;                          /* erst ab SB_DW_MIN */
    if (!fail) {
        for (k = 3; k <= 20000; k++) {
            if (sb_dw_fail("media\\sprdata\\spr100.uv", t) != k) { fail = 4; break; }
            if (sb_dw_log_this(k)) logged++;
        }
    }
    if (!fail && (logged != 4 || !sb_dw_log_this(1000000u) || sb_dw_log_this(20u) ||
                  sb_dw_log_this(0x7FFFFFFFu))) fail = 5;                          /* 10, 100, 1000, 10000 */
    else if (!fail && (!sb_dw_waiting(t + 10, p, sizeof p, &n) || n != 20000 ||
                       strcmp(p, "media\\sprdata\\spr100.uv") != 0)) fail = 6;
    else if (!fail && sb_dw_waiting(t + SB_DW_RECENT_MS + 1, p, sizeof p, &n)) fail = 7; /* lange her: wartet nicht */
    if (!fail) {                                                                   /* andere Datei: neue Folge */
        if (sb_dw_fail("media\\other.bin", t) != 1 || sb_dw_waiting(t, p, sizeof p, &n)) fail = 8;
    }
    if (!fail) {                                                                   /* Erfolg dazwischen: neue Folge */
        for (k = 0; k < 200; k++) sb_dw_fail("a.bin", t);
        sb_dw_ok();
        if (sb_dw_waiting(t, p, sizeof p, &n) || sb_dw_fail("a.bin", t) != 1) fail = 9;
    }
    sb_dw_ok();
    if (msg && cap) {
        _snprintf_s(msg, cap, _TRUNCATE,
                    fail ? "discwait Selbsttest FEHLER %d"
                         : "discwait Selbsttest ok (Folge, Schreibweise, Log nur Zehnerpotenzen, Schwelle, Frist, Reset)",
                    fail);
    }
    return fail;
}
