/* sb_quick.c - W590 SB-QUICKSTART: "Return to main menu" / "Quick start" aus dem ESC-Menue.
 * Ablauf und Regeln: sb_quick.h. Menuefuehrung: sb_mauto.c (W272), Neustart: sb_relaunch.c (W186). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "sb_quick.h"
#include "sb_mauto.h"
#include "sb_relaunch.h"
#include "sb_state.h"
#include "sb_rauto.h"
#include "sb_cchain.h"
#include "hcfg.h"
#include "hlog.h"
#include "hooks_int.h" /* g_frames, SBA */
#include "sb_overlay.h"
#include "sb_lang.h"

extern int krnl_host_path(const char *xb, char *out, size_t cap); /* krnl_file.c (W254) */

#define SBQ_ENV_NAV   "SB_QUICK_NAV"      /* Eltern -> Kind: "menu" = ins Hauptmenue fuehren */
#define SBQ_VA_SLOT   0x6B97ACu           /* u32 aktueller Pilotenplatz (FUN_000CFF80 schreibt ihn) */
#define SBQ_XB_SLOT   "T:\\user07.sav"    /* Spielpfad des letzten Platzes ([0x2E1460] = T:\) */

typedef int(__cdecl *sbq_used_fn)(int slot);

static volatile LONG g_req;        /* SBQ_REQ_* aus dem Overlay */
static int g_gate;                 /* 1 = Platzwahl laeuft (Plaetze 0..6 gelten als belegt) */
static int g_hook_state;           /* 0 = nie versucht, 1 = installiert, -1 = Stelle passt nicht */
static uintptr_t g_used_orig;      /* FUN_000C6540 (EU) bzw. C6C70 (US) */
static unsigned g_hook_site;
static volatile LONG g_hook_hits, g_hook_forced;
static int g_slot_logged;

/* ---- Platzwahl: Aufruf-Patch in der Schleife von FUN_000CFF80 ---- */
static int __cdecl sbq_hk_slot_used(int slot)
{
    InterlockedIncrement(&g_hook_hits);
    if (g_gate && slot >= 0 && slot < SBQ_LAST_SLOT) {
        InterlockedIncrement(&g_hook_forced);
        return 1; /* fuer die Platzwahl belegt: das Spiel nimmt den letzten Platz */
    }
    return ((sbq_used_fn)g_used_orig)(slot);
}

/* Aufrufstelle in der Schleife (W598: feste Adressen je Fassung, wie sb_ally.c):
 *   push esi
 *   call FUN_000C6540                          <- Patch-Stelle (call rel32)
 *   add esp,4 / test eax,eax / je +7 / inc esi / cmp esi,ebp (ebp = 8) / jl Schleife / jmp
 *   mov [SBA(0x6B97AC)], esi
 * Vor dem Patchen geprueft: push/call-Opcode, Sprungziel, Platz-Variable und die
 * 16 Bytes nach dem Aufruf nur als FNV-1a-32 (keine Spielbytes im Quelltext,
 * clean_check); EU und US gleich. */
typedef struct { int prof; unsigned call, target; } sbq_site_t;
static const sbq_site_t kSbqSite[] = {
    { SB_PROFILE_EU, 0xD08F1u, 0xC6540u },
    { SB_PROFILE_US, 0xD1021u, 0xC6C70u },
};
#define SBQ_POST_LEN 16u
#define SBQ_POST_FNV 0xDF210569u

static int sbq_check_site(const sbq_site_t *s, unsigned var)
{
    const unsigned char *c = (const unsigned char *)(uintptr_t)s->call;
    int rel;
    unsigned v, i, hf = 2166136261u;
    __try {
        memcpy(&rel, c + 1, 4);
        if (c[-1] != 0x56 || c[0] != 0xE8 || s->call + 5u + (unsigned)rel != s->target) return 0;
        for (i = 0; i < SBQ_POST_LEN; i++) {
            hf = (hf ^ c[5 + i]) * 16777619u;
        }
        memcpy(&v, c + 5 + SBQ_POST_LEN, 4);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return hf == SBQ_POST_FNV && v == var;
}

static int sbq_hook_install(void)
{
    unsigned i, site = 0, var = SBA(SBQ_VA_SLOT);
    if (g_hook_state) {
        return g_hook_state > 0;
    }
    g_hook_state = -1;
    for (i = 0; i < sizeof kSbqSite / sizeof kSbqSite[0]; i++) {
        if (kSbqSite[i].prof == sb_profile_id() && sbq_check_site(&kSbqSite[i], var)) {
            site = kSbqSite[i].call;
            break;
        }
    }
    if (!site) {
        HLOG_W("QUICKSTART: Platzwahl-Stelle passt nicht (Fassung %s) - Quick start nicht verfuegbar", sb_profile_name());
        return 0;
    }
    {
        unsigned char *q = (unsigned char *)(uintptr_t)site;
        int rel;
        DWORD old;
        memcpy(&rel, q + 1, 4);
        g_used_orig = (uintptr_t)(site + 5u + (unsigned)rel);
        rel = (int)((unsigned)(uintptr_t)sbq_hk_slot_used - (site + 5u));
        if (!VirtualProtect(q, 5, PAGE_EXECUTE_READWRITE, &old)) {
            HLOG_W("QUICKSTART: Patch-Stelle 0x%X nicht beschreibbar (GLE=%lu)", site, GetLastError());
            return 0;
        }
        memcpy(q + 1, &rel, 4);
        VirtualProtect(q, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), q, 5);
    }
    g_hook_site = site;
    g_hook_state = 1;
    HLOG_I("QUICKSTART: Platzwahl-Haken @0x%X (Original 0x%X, Platz-Variable 0x%X)", site, (unsigned)g_used_orig, var);
    return 1;
}

/* ---- letzter Speicherplatz ---- */
static int sbq_slot_path(char *out, size_t cap)
{
    if (krnl_host_path(SBQ_XB_SLOT, out, cap) != 0 || !out[0]) return 0;
    for (char *p = out; *p; p++) {
        if (*p == '/') *p = '\\';
    }
    return 1;
}

int sb_quick_last_slot_used(void)
{
    char p[1100];
    DWORD a;
    if (!sbq_slot_path(p, sizeof p)) return 0;
    a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* Sichern (Kopie, Groesse geprueft) und erst dann leeren. 0 = Platz ist leer. */
static int sbq_slot_clear(void)
{
    char src[1100], dir[1200], dst[1300];
    SYSTEMTIME st;
    WIN32_FILE_ATTRIBUTE_DATA a, b;
    int k;
    if (!sbq_slot_path(src, sizeof src)) {
        HLOG_W("QUICKSTART: Pfad des letzten Platzes nicht aufloesbar");
        return -1;
    }
    if (!GetFileAttributesExA(src, GetFileExInfoStandard, &a)) {
        HLOG_I("QUICKSTART: letzter Platz ist leer (%s)", src);
        return 0;
    }
    GetLocalTime(&st);
    for (k = 1; k < 100; k++) {
        _snprintf_s(dir, sizeof dir, _TRUNCATE, k == 1 ? "%s\\_backup\\quickstart-%04u%02u%02u-%02u%02u%02u"
                                                         : "%s\\_backup\\quickstart-%04u%02u%02u-%02u%02u%02u-%d",
                    g_cfg.hdd_root, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, k);
        for (char *p = dir; *p; p++) {
            if (*p == '/') *p = '\\';
        }
        if (GetFileAttributesA(dir) == INVALID_FILE_ATTRIBUTES) break;
    }
    {
        char bk[1200];
        _snprintf_s(bk, sizeof bk, _TRUNCATE, "%s\\_backup", g_cfg.hdd_root);
        for (char *p = bk; *p; p++) {
            if (*p == '/') *p = '\\';
        }
        CreateDirectoryA(bk, NULL);
    }
    if (!CreateDirectoryA(dir, NULL)) {
        HLOG_W("QUICKSTART: Sicherungsordner '%s' nicht anlegbar (GLE=%lu) - nichts geaendert", dir, GetLastError());
        return -1;
    }
    _snprintf_s(dst, sizeof dst, _TRUNCATE, "%s\\user07.sav", dir);
    if (!CopyFileA(src, dst, TRUE) || !GetFileAttributesExA(dst, GetFileExInfoStandard, &b) ||
        b.nFileSizeLow != a.nFileSizeLow || b.nFileSizeHigh != a.nFileSizeHigh) {
        HLOG_W("QUICKSTART: Sicherung von '%s' fehlgeschlagen (GLE=%lu) - nichts geaendert", src, GetLastError());
        return -1;
    }
    if (!DeleteFileA(src)) {
        HLOG_W("QUICKSTART: letzter Platz nicht leerbar (GLE=%lu) - Sicherung bleibt in '%s'", GetLastError(), dir);
        return -1;
    }
    HLOG_I("QUICKSTART: letzter Platz gesichert nach '%s' (%lu Byte) und geleert", dst, a.nFileSizeLow);
    return 0;
}

/* ---- Kontext ---- */
static unsigned sbq_mloop(void)
{
    __try { return *(volatile unsigned *)(uintptr_t)SBA(SB_ST_MLOOP); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0xFFFFFFFFu; }
}

static int sbq_busy(void)
{
    return g_sba_loc || sb_mauto_active() || sb_rauto_active() || sb_cchain_active() || g_req != SBQ_REQ_NONE;
}

int sb_quick_ctx(void)
{
    unsigned sc;
    if (sbq_busy()) return SBQ_CTX_NONE;
    if (sb_in_mission()) {
        return g_cfg.xlaunch_self == 1 ? SBQ_CTX_RETURN : SBQ_CTX_NONE;
    }
    if (g_hook_state < 0) return SBQ_CTX_NONE;
    if (sb_state_mission_or_demo()) return SBQ_CTX_QUICK; /* Titel-Demo: sb_mauto bricht sie wie ein Spieler ab */
    sc = sb_state_scene();
    if ((sc == 0x00u || sc == 0x01u) && sbq_mloop() == 0u) return SBQ_CTX_QUICK; /* Titel / Hauptmenue */
    return SBQ_CTX_NONE;
}

void sb_quick_request(int req)
{
    if (req <= SBQ_REQ_NONE || req > SBQ_REQ_MISSION1) return;
    InterlockedExchange(&g_req, req);
    HLOG_I("QUICKSTART: Auswahl %s (f=%u)", req == SBQ_REQ_RETURN ? "Return to main menu" :
           req == SBQ_REQ_TRAINING ? "Quick start Training" : "Quick start Mission 01", g_frames);
}

static void sbq_fail(const char *key, const char *why)
{
    const char *l[3];
    HLOG_W("QUICKSTART: nicht ausgefuehrt (%s) - Spiel unveraendert", why);
    l[0] = LT(key);
    l[1] = "";
    l[2] = LT("ovl.ma_cont");
    sb_ovl_notice_ex("ovl.qk_title", "ovl.qk_tag", l, 3);
}

static void sbq_return_menu(void)
{
    if (!sb_in_mission() || g_cfg.xlaunch_self != 1) {
        sbq_fail("ovl.qk_st_nomission", "keine Mission bzw. xlaunch_self != 1");
        return;
    }
    HLOG_I("QUICKSTART: Return to main menu - Mission verlassen, Neustart zum Titel wie BACK TO TITLE (f=%u)", g_frames);
    SetEnvironmentVariableA(SBQ_ENV_NAV, "menu");
    sb_relaunch_exec("D:\\default.xbe"); /* kehrt nur bei Fehlschlag zurueck */
    SetEnvironmentVariableA(SBQ_ENV_NAV, NULL);
    sbq_fail("ovl.qk_st_relaunch", "Neustart nicht moeglich");
}

static void sbq_quick_start(int mno)
{
    if (sb_quick_ctx() != SBQ_CTX_QUICK) {
        sbq_fail("ovl.qk_st_state", "nicht im Titel/Hauptmenue");
        return;
    }
    if (!sbq_hook_install()) {
        sbq_fail("ovl.qk_st_fail", "Platzwahl-Haken fehlt");
        return;
    }
    if (sbq_slot_clear() != 0) {
        sbq_fail("ovl.qk_st_save", "letzter Platz nicht gesichert/geleert");
        return;
    }
    g_gate = 1;
    g_slot_logged = 0;
    InterlockedExchange(&g_hook_forced, 0);
    if (sb_mauto_start_quick(mno) != 0) {
        g_gate = 0;
        sbq_fail("ovl.qk_st_fail", "Menuefuehrung belegt");
        return;
    }
}

void sb_quick_tick(void)
{
    LONG r = InterlockedExchange(&g_req, SBQ_REQ_NONE);
    if (r == SBQ_REQ_RETURN) {
        sbq_return_menu();
    } else if (r == SBQ_REQ_TRAINING || r == SBQ_REQ_MISSION1) {
        sbq_quick_start(r == SBQ_REQ_MISSION1 ? 1 : 0);
    }
    if (g_gate) {
        int ph = sb_mauto_phase();
        if (ph != MA_TITLE && ph != MA_MENU && ph != MA_PILOT && ph != MA_NAME) {
            unsigned slot = 0xFFFFFFFFu;
            __try { slot = *(volatile unsigned *)(uintptr_t)SBA(SBQ_VA_SLOT); }
            __except (EXCEPTION_EXECUTE_HANDLER) { }
            g_gate = 0;
            if (!g_slot_logged) {
                g_slot_logged = 1;
                if (slot == SBQ_LAST_SLOT) {
                    HLOG_I("QUICKSTART: neuer Pilot im letzten Platz (DATA-%03u, Platzwahl %ld x umgelenkt, Phase %s)",
                           slot, g_hook_forced, ma_phase_name(ph));
                } else {
                    HLOG_W("QUICKSTART: Pilotenplatz %u statt %d (Platzwahl %ld x umgelenkt, Phase %s)", slot,
                           SBQ_LAST_SLOT, g_hook_forced, ma_phase_name(ph));
                }
            }
        }
    }
}

void sb_quick_init(void)
{
    char v[16];
    DWORD n = GetEnvironmentVariableA(SBQ_ENV_NAV, v, sizeof v);
    if (!n || n >= sizeof v) return;
    SetEnvironmentVariableA(SBQ_ENV_NAV, NULL); /* nur dieses Kind, kein Erbe fuer spaetere Neustarts */
    if (_stricmp(v, "menu") != 0) return;
    if (!sb_relaunch_child()) {
        HLOG_W("QUICKSTART: %s=menu ohne Neustart - ignoriert", SBQ_ENV_NAV);
        return;
    }
    sb_mauto_start_menu();
}
