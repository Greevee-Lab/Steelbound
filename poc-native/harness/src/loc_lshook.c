/* loc_lshook.c - W887 ROLLBACK-AUSBAU: Lockstep-Haken der Missionsschleife (nur LoC-Profil mit Netz-HLE).
 *
 * Verschoben aus der frueheren Rollback-Anbindung (loc_rollback.c rb_thunk/rb_before/rb_ils_*, loc_rb_hitch.c,
 * loc_rb_input.c rbi_install/rbi_mission_open, loc_rb_resim.c rbi_e920/rbi_ec80/rbi_reg_thunk). Verhalten wie dort mit
 * Rollback aus (seit 0.9 Standard): jede Mission im Original-Lockstep des Spiels. Archiv: docs/ROLLBACK_ARCHIV.md.
 * Logs nur Zaehler/Ticks, keine Eingaben. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loc_lshook.h"
#include "loc_lsarb_game.h" /* LOC-LOCKSTEP-ARBITER: Ziel des Regelungs-Thunks */
#include "loc_aim.h"        /* W613 Vorgriff Sicht/Zielen */
#include "loc_smooth.h"     /* W643 Weltanker */
#include "loc_bot.h"        /* W660/W662 Bot-Plaetze */
#include "hcfg.h"
#include "hlog.h"

typedef uint32_t u32;

/* ---- LoC-VAs (gelesen, Ghidra/capstone; Archiv §4) ---- */
#define LSH_CALL_VA 0x2F2F7u  /* push 3; call FUN_00033050 (Feld-Warten) */
#define LSH_WAIT_FN 0x33050u
#define LSH_TICK 0x3070F4u    /* Spieltick */
#define LSH_E920 0x4E920u     /* FUN_0004E920: Entnahme */
#define LSH_EC80 0x4EC80u     /* FUN_0004EC80: eigener Rahmen */
#define LSH_REG 0x1D0BFu      /* Regelung in FUN_0001D010 */
#define LSH_PREFILL 0x2C9B2Cu /* Vorlauf-Flag von FUN_0001D3D0 (1 = neue Mission) */
#define LSH_SELF 0x3071B0u
#define LSH_NPL 0x3071A0u
#define LSH_CONN 0x3116ACu    /* Zeiger Verbindungstabelle, 16 B je Platz */
#define LSH_MAXP 10u

static u32 rd32(u32 va)
{
    u32 v = 0;
    __try { v = *(volatile const u32 *)(uintptr_t)va; } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return v;
}

static long long s_qpf = 1;
static long long lsh_now(void)
{
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    return q.QuadPart;
}
static u32 lsh_us(long long d) { return d <= 0 ? 0u : (u32)(d * 1000000 / s_qpf); }

/* ================= W469 LOCHITCH: Haenger-Zuordnung je Lockstep-Rahmen =================
 * Abstand zum vorigen Lockstep-Rahmen (ls_record). Dazwischen: Sim = Spiel-Thread im Spielcode (Ende Feld-Warten bis vor
 * das naechste), Feld = Feld-Warten des Spiels (Taktgeber), Haken = eigene Zeit vor/nach dem Warten. Dazu die Zahl der
 * Felder und die Stauframes des Spiels (Warten auf fremde Eingaben). Nur Ganzzahlen. */
#define LSH_HITCH_MS 75u   /* Abstand ab dem eine LOCHITCH-Zeile entsteht (Soll 50 ms) */
#define LSH_HITCH_MAX 400u /* hoechstens so viele Zeilen je Prozess */
static long long s_h_sim, s_h_field, s_h_hook;
static long long s_h_out, s_h_bef, s_h_in, s_h_frame;
static u32 s_h_fields, s_h_logged, s_h_n, s_h_stall0, s_h_max_ms, s_h_win_max, s_h_h75, s_h_h100;

static void lsh_hitch_before(void)
{
    long long t = lsh_now();
    if (s_h_out) s_h_sim += t - s_h_out;
    s_h_bef = t;
}
static void lsh_hitch_after_in(void)
{
    long long t = lsh_now();
    s_h_in = t;
    if (!s_h_out) return;
    if (s_h_bef > s_h_out) s_h_field += t - s_h_bef;
    else s_h_sim += t - s_h_out;
}
static void lsh_hitch_after_out(void)
{
    long long t = lsh_now();
    if (s_h_in) s_h_hook += t - s_h_in;
    s_h_fields++;
    s_h_out = t;
}

static int s_on; /* 1 = Haken installiert (loc_ls_install) */

void loc_ls_hitch_frame(unsigned stallf)
{
    long long t;
    u32 gap;
    if (!s_on) return;
    t = lsh_now();
    gap = s_h_frame ? lsh_us(t - s_h_frame) / 1000u : 0u;
    if (s_h_frame) {
        s_h_n++;
        if (gap > s_h_max_ms) s_h_max_ms = gap;
        if (gap > s_h_win_max) s_h_win_max = gap;
        if (gap > LSH_HITCH_MS) s_h_h75++;
        if (gap > 100u) s_h_h100++;
        if (gap > LSH_HITCH_MS && s_h_logged < LSH_HITCH_MAX) {
            s_h_logged++;
            HLOG_I("LOCHITCH: Abstand=%u ms Tick=%u Felder=%u Stauframes=+%u | Sim=%u Feld=%u Haken=%u", gap, rd32(LSH_TICK),
                   s_h_fields, stallf - s_h_stall0, lsh_us(s_h_sim) / 1000u, lsh_us(s_h_field) / 1000u,
                   lsh_us(s_h_hook) / 1000u);
        }
    }
    s_h_frame = t;
    s_h_stall0 = stallf;
    s_h_sim = s_h_field = s_h_hook = 0;
    s_h_fields = 0;
}

/* Statuszeile alle 10 s: Rahmen, Haenger > 75/100 ms, groesster Abstand im Fenster und gesamt. Nur wenn sich etwas tat. */
static void lsh_hitch_log(int waited_s)
{
    static u32 n0, h75_0, h100_0;
    u32 n = s_h_n, mx = s_h_win_max;
    if (n == n0) return;
    s_h_win_max = 0;
    HLOG_I("LOCHITCH-SUM: t=%ds Rahmen=%u (+%u) >75ms=%u (+%u) >100ms=%u (+%u) max Fenster/gesamt=%u/%u ms", waited_s, n,
           n - n0, s_h_h75, s_h_h75 - h75_0, s_h_h100, s_h_h100 - h100_0, mx, s_h_max_ms);
    n0 = n;
    h75_0 = s_h_h75;
    h100_0 = s_h_h100;
}

/* ================= Feld-Warten @0x2F2F7 ================= */
static u32 s_wait_fn = LSH_WAIT_FN;
static int s_field_on; /* 1 = Haken am Feld-Warten installiert */

/* vor dem Feld-Warten (Tick fertig simuliert, Render-Vorbereitung abgegeben): Vorgriff fuer die Liste dieses Ticks */
static void __cdecl lsh_before(void)
{
    lsh_hitch_before();
    loc_aim_game_tick();                        /* W613: Vorgriff Sicht/Zielen (Original-Lockstep) */
    loc_smooth_anchor_tick(rd32(LSH_TICK));     /* W643 (#177): Weltanker der HUD-Marken im Lockstep */
}
static void __cdecl lsh_after(void)
{
    lsh_hitch_after_in();
    lsh_hitch_after_out();
}
static __declspec(naked) void lsh_field_thunk(void)
{
    __asm {
        pushad
        pushfd
        call lsh_before
        popfd
        popad
        mov eax, dword ptr [esp + 4]
        push eax
        call dword ptr [s_wait_fn]
        add esp, 4
        pushad
        pushfd
        call lsh_after
        popfd
        popad
        ret
    }
}

/* ================= Entnahme / eigener Rahmen / Regelung ================= */
typedef u32(__cdecl *lsh_fn2_t)(u32, u32);
static lsh_fn2_t o_e920, o_ec80;
static uint8_t *s_tramp;
volatile long g_loc_ls_own_ms;
static volatile LONG s_missions; /* begonnene Lockstep-Missionen seit Prozessstart */
static volatile LONG s_npeers = -1;
static int s_last_pre;

/* W370: verbundene Mitspieler aus der Verbindungstabelle des Spiels (10 Eintraege zu 16 Byte, Byte 0 Bit 0 belegt).
 * Rueckgabe Anzahl (Plaetze 1..9), -1 = nicht lesbar; *mask = belegte Plaetze. */
static int lsh_conn_peers(u32 *mask)
{
    int k, c = 0;
    u32 m = 0;
    __try {
        u32 tab = *(volatile const u32 *)(uintptr_t)LSH_CONN;
        if (!tab) return -1;
        for (k = 1; k < 10; k++)
            if (*(volatile const uint8_t *)(uintptr_t)(tab + (u32)k * 0x10u) & 1u) {
                m |= 1u << k;
                c++;
            }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
    if (mask) *mask = m;
    return c;
}

/* Missionsbeginn (steigende Flanke des Vorlauf-Flags): Mitspieler zaehlen (Host: Verbindungstabelle), Logzeile */
static void lsh_mission_open(void)
{
    int self = (int)rd32(LSH_SELF), npl = (int)rd32(LSH_NPL), np;
    u32 mask = 0;
    int cp = self == 0 ? lsh_conn_peers(&mask) : -1;
    np = cp > 0 ? cp : npl - 1;
    if (s_missions > 0) loc_smooth_anchor_reset(); /* wie bis 0.9 beim Ende der vorigen Mission: keine alten Anker */
    InterlockedExchange(&s_npeers, np);
    InterlockedIncrement(&s_missions);
    if (self == 0)
        HLOG_I("LOCLS: Mission %ld: Plaetze %d (NPL), verbunden 0x%03X -> %d Mitspieler erwartet%s", (long)s_missions, npl,
               mask, np, cp > 0 ? "" : " (Tabelle leer/unlesbar, Plaetze - 1)");
    HLOG_I("LOCLS: Mission %ld: Original-Lockstep, Spieler %d von %d", (long)s_missions, self, npl);
}

/* FUN_0004E920(i, &kopf): eax = Eingabesatz (14 B), *kopf = Rahmenkopf (8 B); 0 = Stau. cdecl, Spiel-Thread. */
static u32 __cdecl lsh_e920(u32 i, u32 pout)
{
    if (i < LSH_MAXP && loc_bot_slot_is(i)) return loc_bot_take(i, pout); /* W660/W662: Bot-Platz - Satz entsteht hier */
    if (i < LSH_MAXP && loc_bot_player_is(i)) { /* W662 DIAG loc_bots_player: eigener Platz von der KI (Solo-Labor) */
        u32 in = o_e920(i, pout);
        return in ? loc_bot_player_take(i, in) : in;
    }
    return o_e920(i, pout);
}

/* FUN_0004EC80(daten, kopf): eigener Rahmen; im Original TCP an alle + eigener Ring. Rueckgabe 1. */
static u32 __cdecl lsh_ec80(u32 data, u32 hdr)
{
    int pre;
    InterlockedExchange(&g_loc_ls_own_ms, (LONG)(GetTickCount() | 1u)); /* W420: eigener Rahmen = Mission laeuft */
    pre = rd32(LSH_PREFILL) == 1u;
    if (pre && !s_last_pre) lsh_mission_open(); /* Vorlauf von FUN_0001D3D0 = neue Mission */
    s_last_pre = pre;
    return o_ec80(data, hdr);
}

/* 0x1D0BF in FUN_0001D010: Ringfuellstaende der Bot-Plaetze, dann Lockstep-Zweig loc_lsarb_reg_entry (Originalbefehl
 * "mov ebx,[0x3071A0]" und weiter bei 0x1D0C5 bzw. neuer Pufferregler, loc_lsarb_game.c). eax bleibt erhalten. */
static __declspec(naked) void lsh_reg_thunk(void)
{
    __asm {
        pushad
        call loc_bot_reg /* W660/W662: Ringfuellstaende der Bot-Plaetze */
        popad
        jmp loc_lsarb_reg_entry /* LOC-LOCKSTEP-ARBITER: Original oder neuer Regler */
    }
}

static void lsh_patch_jmp(u32 va, const void *dst, unsigned len)
{
    uint8_t *p = (uint8_t *)(uintptr_t)va;
    intptr_t rel = (const uint8_t *)dst - (p + 5);
    DWORD old;
    VirtualProtect(p, len, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xE9;
    memcpy(p + 1, &rel, 4);
    if (len > 5) memset(p + 5, 0x90, len - 5);
    VirtualProtect(p, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, len);
}

static void *lsh_tramp(uint8_t *mem, u32 va, unsigned n)
{
    intptr_t rel;
    memcpy(mem, (const void *)(uintptr_t)va, n);
    mem[n] = 0xE9;
    rel = (intptr_t)(va + n) - (intptr_t)(mem + n + 5);
    memcpy(mem + n + 1, &rel, 4);
    return mem;
}

/* Feld-Warten: nur den Aufrufziel-rel32 von "call FUN_00033050" umbiegen (Befehl bleibt). Belegt loc_pace_diag/loc_fields
 * dieselbe Stelle, bleibt der Haken aus (DIAG). */
static int lsh_field_install(void)
{
    static const uint8_t expect[7] = {0x6A, 0x03, 0xE8, 0x52, 0x3D, 0x00, 0x00}; /* push 3; call 0x33050 */
    uint8_t *p = (uint8_t *)(uintptr_t)LSH_CALL_VA;
    intptr_t rel;
    DWORD old;
    if (g_cfg.loc_pace_diag || g_cfg.loc_fields > 0) {
        HLOG_W("LOCLS: loc_pace_diag/loc_fields belegen @0x%X - Feld-Haken aus (kein Vorgriff/Weltanker/LOCHITCH)",
               LSH_CALL_VA);
        return 0;
    }
    if (memcmp(p, expect, sizeof expect) != 0) {
        HLOG_E("LOCBYTES LOCLS @0x%X: Byte-Mismatch - ABBRUCH (exit 7)", LSH_CALL_VA);
        hlog_close();
        ExitProcess(7);
    }
    rel = (uint8_t *)(void *)lsh_field_thunk - (p + 7);
    VirtualProtect(p, 7, PAGE_EXECUTE_READWRITE, &old);
    memcpy(p + 3, &rel, 4);
    VirtualProtect(p, 7, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 7);
    return 1;
}

int loc_ls_install(void)
{
    static const uint8_t e920[6] = {0x8B, 0x44, 0x24, 0x04, 0x8B, 0xC8};             /* mov eax,[esp+4]; mov ecx,eax */
    static const uint8_t ec80[8] = {0x83, 0xEC, 0x20, 0xA1, 0x74, 0x96, 0x28, 0x00}; /* sub esp,20h; mov eax,[289674h] */
    static const uint8_t reg[6] = {0x8B, 0x1D, 0xA0, 0x71, 0x30, 0x00};              /* mov ebx,[3071A0h] */
    LARGE_INTEGER f;
    if (memcmp((const void *)(uintptr_t)LSH_E920, e920, 6) || memcmp((const void *)(uintptr_t)LSH_EC80, ec80, 8) ||
        memcmp((const void *)(uintptr_t)LSH_REG, reg, 6)) {
        HLOG_E("LOCBYTES LOCLS @0x%X/0x%X/0x%X: Byte-Mismatch - ABBRUCH (exit 7)", LSH_E920, LSH_EC80, LSH_REG);
        hlog_close();
        ExitProcess(7);
    }
    QueryPerformanceFrequency(&f);
    s_qpf = f.QuadPart ? f.QuadPart : 1;
    s_tramp = (uint8_t *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!s_tramp) {
        HLOG_W("LOCLS: kein Speicher fuer die Spruenge - Lockstep-Haken aus (Original, keine Bots)");
        return 0;
    }
    s_field_on = lsh_field_install();
    o_e920 = (lsh_fn2_t)lsh_tramp(s_tramp, LSH_E920, 6);
    o_ec80 = (lsh_fn2_t)lsh_tramp(s_tramp + 32, LSH_EC80, 8);
    { /* W887-Sicherheitspruefung: Sprungseite nach dem Schreiben nur noch ausfuehrbar/lesbar (kein RWX im Lauf) */
        DWORD old;
        if (!VirtualProtect(s_tramp, 4096, PAGE_EXECUTE_READ, &old)) { HLOG_W("LOCLS: Sprungseite bleibt beschreibbar (VirtualProtect)"); }
        FlushInstructionCache(GetCurrentProcess(), s_tramp, 4096);
    }
    lsh_patch_jmp(LSH_E920, (const void *)lsh_e920, 6);
    lsh_patch_jmp(LSH_EC80, (const void *)lsh_ec80, 8);
    lsh_patch_jmp(LSH_REG, (const void *)lsh_reg_thunk, 6);
    s_on = 1;
    HLOG_I("LOCLS: Lockstep-Haken aktiv: Feld-Warten @0x%X %s, Entnahme @0x%X, eigener Rahmen @0x%X, Regelung @0x%X",
           LSH_CALL_VA, s_field_on ? "an" : "aus", LSH_E920, LSH_EC80, LSH_REG);
    return 1;
}

void loc_ls_tick(int waited_s)
{
    if (s_on && waited_s > 0 && waited_s % 10 == 0) lsh_hitch_log(waited_s);
}

int loc_ls_hooked(void) { return s_on && o_e920; }
int loc_ls_in_mission(void) { return s_on && s_missions > 0; }
int loc_ls_npeers(void) { return s_on ? (int)s_npeers : -1; }

int loc_ls_diag(char *buf, int cap)
{
    if (!buf || cap <= 0) return 0;
    buf[0] = 0;
    if (!s_on) {
        _snprintf_s(buf, (size_t)cap, _TRUNCATE, "hooks=off");
        return 0;
    }
    _snprintf_s(buf, (size_t)cap, _TRUNCATE, "missions=%ld peers=%ld", (long)s_missions, (long)s_npeers);
    return 1;
}
