/* input_mouse.c - W79 INPUT-REAL: echte Tastatur/Maus im Spielerbetrieb.
 * Beschreibung s. input_mouse.h. Schalter: [input] input_source,
 * mouse_capture, input_focus_only, input_test_hook (hcfg.h). Ohne
 * input_source=1 und mouse_capture=1 wird nichts installiert (bisheriges
 * Verhalten bitgenau). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "sb_profile.h" /* W229 SBA() */
#include <stdlib.h>
#include <string.h>
#include "hcfg.h"
#include "hlog.h"
#include "input_mouse.h"
#include "input_map.h" /* W260: imap_wheel_t */
#include "input_tap.h"
#include "sb_overlay.h" /* W118 REM-OVERLAY */
#include "sb_perfhud.h" /* W122 PERF-HUD */
#include "vr.h" /* W134 VR-PROTO */
#include "sb_state.h" /* W232: sb_in_mission (zentrale Missionserkennung) */
#include "loc_pad.h" /* W341: loc_mouse_mission (LoC-Missionserkennung) */
#include "ctrl_light.h" /* W789: Geraeteklasse der zuletzt benutzten Eingabe */
#include "ctrl_light_core.h"

#define IMOUSE_MSG_INIT (WM_APP + 0x79)
#define IMOUSE_MSG_SYNC (WM_APP + 0x7D) /* W225: Spiel-Thread -> UI-Abgleich */
#define IMOUSE_TIMER_ID 0x7901
#define IMSG_MIN_FRAMES 2u /* kurzer Tipp bleibt >= 2 Spiel-Frames sichtbar */

static volatile HWND g_mwnd;          /* eigenes SB_NATIVE-Fenster */
static WNDPROC g_old_proc;
static volatile LONG g_installed;     /* 1 = Subclass gesetzt, -1 = gescheitert */
static volatile LONG g_want = 1;      /* Nutzerwunsch Maus fangen (F10 schaltet) */
static volatile LONG g_captured;      /* 1 = Maus (logisch) gefangen */
static volatile LONG g_suppress_btn;  /* 1 = Maustasten bis Loslassen sperren */
static volatile LONG g_raw_dx, g_raw_dy;
static volatile LONG g_raw_n;         /* Anzahl Raw-Pakete (Beleg/Log) */
static volatile LONG g_focus;         /* logischer Fokus (Nachrichten/Test) */
static volatile LONG g_test_focus;    /* 1 = Fokus per Test-Hook simuliert */
static volatile LONG g_test_pad_xy;   /* W271: simuliertes Pad LX | LY<<16 */
static volatile LONG g_test_pad_btn;  /* W271: Tasten | 1<<16 (an), 0 = aus */
/* W208: UI-thread-owned menu gate; g_want is only the manual preference. */
static int g_menu_open;
static volatile LONG g_force;         /* W225: F10 faengt ausserhalb der Mission */
static volatile LONG g_sync_pending;  /* W225: Abgleich vom Spiel-Thread angefordert */
static int g_last_mission = -1;       /* W225: UI-Thread, Missionsflanke */
static int imouse_is_fg(HWND w);
static unsigned imouse_state_u32(unsigned addr)
{
#ifdef IMOUSE_SELFTEST
    extern unsigned imouse_test_state(unsigned addr);
    return imouse_test_state(addr);
#else
    __try { return *(volatile unsigned *)(uintptr_t)addr; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
#endif
}
/* W225 MOUSE-ARM: Zustandsadressen (SPIELZUSTAENDE). */
#define IM_ADDR_LOADS SBA(0x2EEA34u) /* Ladezaehler 1..23 (nur Diagnose, s. u.) */
#define IM_ADDR_SCENE SBA(0x6B96DCu) /* Szene; 0x2C = Film + Mission */
#define IM_ADDR_MLOOP SBA(0x356F58u) /* Missionsschleife FUN_00045F60 */
#define IM_ADDR_DEMO  SBA(0x3B8CDCu) /* 1 = Titel-Demo/Replay, 0 = Kampagne */
static int imouse_in_mission(void)
{
    /* W225: Szene 0x2C + Missionsschleife, Titel-Demo ausgenommen.
     * [0x2EEA34] ist KEIN Missionsmerkmal: FUN_000F5AF0 zaehlt ihn bei
     * jedem Ladebildschirm hoch (auch je Titel-Demo). Testkette mit zwei
     * Demos: Mission 1 = 4; Spieler, der im Titel sofort START drueckt:
     * Mission 1 = 2 (= Wert der Titel-Demo); Mission 2 = 5 usw. Die Demo
     * erkennt [0x3B8CDC] = 1 (alle CAMP-Logs: Demo 1, Kampagne 0). */
    if (g_sba_loc) {
        /* W341 LOC-MOUSE: Die SB-Zustandsadressen lesen im LoC-Profil die Null-Seite (immer 0) ->
         * die Maus wurde nie gefangen, Raw-Deltas blieben 0 (nur Maustasten wirkten). LoC: Mission =
         * Lockstep aktiv und eigener VT abgesetzt (loc_pad.c). loc_mouse=0 = altes Verhalten. */
        return g_cfg.loc_mouse && loc_mouse_mission();
    }
    return sb_in_mission(); /* W232: Logik nach sb_state.c verschoben (Selbsttest: gleiche Test-Lesefunktion) */
}
static int imouse_menu_now(void)
{
    return g_menu_open || sb_ovl_open();
}
int imouse_assist_allowed(void)
{
    if (imouse_menu_now() || !imouse_in_mission()) return 0;
    if (g_cfg.mouse_capture && !g_want) return 0; /* F10: Maus frei */
    return 1;
}
static int imouse_allowed(void)
{
    return !imouse_menu_now() &&
        (g_cfg.mouse_capture_outside_mission || imouse_in_mission());
}

/* W225: Soll-Zustand jedes Mal vollstaendig aus dem aktuellen Zustand
 * ableiten (Grund = erste zutreffende Regel). Ab IMR_MISSION = gefangen. */
enum {
    IMR_OPTION, IMR_WINDOW, IMR_FOCUS, IMR_ICONIC, IMR_MENU, IMR_F10,
    IMR_OUTSIDE, IMR_MISSION, IMR_MANUAL, IMR_ANYWHERE
};
#define IMR_CAPTURE(r) ((r) >= IMR_MISSION)
static const char *const k_imr_name[] = {
    "option_aus", "kein_fenster", "kein_fokus", "minimiert", "menue",
    "f10_frei", "ausserhalb_mission", "mission", "f10_manuell",
    "option_ueberall"
};
static int imouse_soll(HWND w, int mission, int menu)
{
    if (!g_cfg.mouse_capture) return IMR_OPTION;
    if (!w) return IMR_WINDOW;
    if (!g_focus) return IMR_FOCUS;
    if (IsIconic(w)) return IMR_ICONIC;
    if (menu) return IMR_MENU;
    if (mission) return g_want ? IMR_MISSION : IMR_F10;
    if (g_force) return IMR_MANUAL;
    if (g_cfg.mouse_capture_outside_mission)
        return g_want ? IMR_ANYWHERE : IMR_F10;
    return IMR_OUTSIDE;
}

/* Nachrichten-Tastenzustand (input_source=1). Schreiber: UI-Thread
 * (Fenster-Nachrichten), Leser: Spiel-Thread (XInput-Poll). */
static volatile LONG g_kdown[256];    /* 1 = gedrueckt */
static volatile LONG g_kpend[256];    /* 1 = Druck vom Spiel noch nicht gesehen */
static volatile LONG g_kgen;          /* +1 bei Fokusverlust (Tipps verwerfen) */
static imap_wheel_t g_wheel;          /* W260: Mausrad-Rasten (UI -> Spiel) */
static unsigned g_kseen[256];         /* Spiel-Frame des ersten Lesens (Spiel-Thread) */
static LONG g_kseen_gen[256];         /* g_kgen beim Lesen; 0 = ungueltig */

/* Eigenes Fenster suchen: SB_NATIVE-Klasse, gleicher Prozess (andere
 * Client-Instanzen paralleler Laeufe haben dieselbe Klasse). */
static HWND imouse_find_window(void)
{
    HWND h = NULL;
    DWORD me = GetCurrentProcessId();
    if (g_mwnd) return g_mwnd;
    while ((h = FindWindowExA(NULL, h, "SB_NATIVE", NULL)) != NULL) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == me) {
            g_mwnd = h;
            return h;
        }
    }
    return NULL;
}

/* Physische Wirkung (ClipCursor/Cursor/SetCapture) NUR, wenn unser Fenster
 * wirklich das Vordergrundfenster ist - ein unsichtbares Testfenster mit
 * simuliertem Fokus darf den Cursor des Nutzers nie einsperren. */
static int imouse_is_fg(HWND w)
{
    return !g_test_focus && w && GetForegroundWindow() == w;
}

int imouse_test_pad(short *lx, short *ly, unsigned short *buttons)
{
    LONG b, xy;
    if (!g_cfg.input_test_hook) return 0;
    b = g_test_pad_btn;
    if (!(b & 0x10000) && _strnicmp(g_cfg.input_hold_test, "pad:", 4) == 0) {
        /* TEST(W423): synthetisches Pad ab Bild 0 gehalten. W634: ein per Test-Nachricht gesetztes Pad hat Vorrang (Messung
         * mit Test-Stick, ohne dass ein angeschlossener Controller vor der ersten Nachricht in den Testclient wirkt) */
        *lx = *ly = 0;
        *buttons = (unsigned short)strtoul(g_cfg.input_hold_test + 4, NULL, 16);
        return 1;
    }
    if (!(b & 0x10000)) return 0;
    xy = g_test_pad_xy;
    *lx = (short)(xy & 0xFFFF);
    *ly = (short)((xy >> 16) & 0xFFFF);
    *buttons = (unsigned short)(b & 0xFFFF);
    return 1;
}

/* W341 TEST (input_test_hook=1): Nachricht an das EIGENE Client-Fenster einreihen (PostMessage,
 * kein Fokus/Vordergrund). 0 = Fenster-Eingabe noch nicht installiert. */
int imouse_test_post(unsigned msg, uintptr_t wp, intptr_t lp)
{
    if (!g_cfg.input_test_hook || g_installed != 1 || !g_mwnd) return 0;
    return PostMessageA(g_mwnd, (UINT)msg, (WPARAM)wp, (LPARAM)lp) != 0;
}

int imouse_test_add(int dx, int dy)
{
    if (!g_cfg.input_test_hook || g_installed != 1 || !g_captured) return 0;
    InterlockedExchangeAdd(&g_raw_dx, (LONG)dx);
    InterlockedExchangeAdd(&g_raw_dy, (LONG)dy);
    InterlockedIncrement(&g_raw_n);
    return 1;
}

/* W341: 1 = Maus gerade gefangen (Raw-Deltas wirken). */
int imouse_captured(void)
{
    return g_captured != 0;
}

int imouse_has_focus(void)
{
    HWND h;
    if (g_installed == 1) return g_focus != 0;
    h = imouse_find_window();
    return h != NULL && GetForegroundWindow() == h;
}

static void imouse_clip(HWND w)
{
    RECT rc;
    POINT a, b;
    if (!imouse_is_fg(w)) return;
    GetClientRect(w, &rc);
    a.x = rc.left;
    a.y = rc.top;
    b.x = rc.right;
    b.y = rc.bottom;
    ClientToScreen(w, &a);
    ClientToScreen(w, &b);
    rc.left = a.x;
    rc.top = a.y;
    rc.right = b.x;
    rc.bottom = b.y;
    ClipCursor(&rc);
}

/* Nur aus imouse_reconcile (Soll = gefangen). */
static void imouse_capture_on(HWND w, const char *why)
{
    imouse_clip(w);
    if (imouse_is_fg(w)) SetCursor(NULL);
    if (!g_captured) {
        int phys = imouse_is_fg(w);
        InterlockedExchange(&g_raw_dx, 0);
        InterlockedExchange(&g_raw_dy, 0);
        InterlockedExchange(&g_suppress_btn, 1);
        InterlockedExchange(&g_captured, 1);
        HLOG_I("INPUT: Maus gefangen (%s; F10 = freigeben)%s", why,
               phys ? "" : " [logisch: Fenster nicht im Vordergrund, kein ClipCursor]");
    }
}

static void imouse_capture_off(const char *why)
{
    if (g_captured) {
        InterlockedExchange(&g_captured, 0);
        if (imouse_is_fg(g_mwnd)) {
            ClipCursor(NULL);
            if (GetCapture() == g_mwnd) ReleaseCapture();
            SetCursor(LoadCursorA(NULL, IDC_ARROW));
        }
        InterlockedExchange(&g_raw_dx, 0);
        InterlockedExchange(&g_raw_dy, 0);
        HLOG_I("INPUT: Maus freigegeben (%s)", why);
    }
}

/* Alle Nachrichten-Tasten loslassen (Fokusverlust: nichts klemmt). */
static void imsg_clear(void)
{
    int i;
    for (i = 0; i < 256; i++) {
        InterlockedExchange(&g_kdown[i], 0);
        InterlockedExchange(&g_kpend[i], 0);
    }
    InterlockedIncrement(&g_kgen);
    itap_clear(); /* W92: angestaute Tipper verwerfen */
    imap_wheel_clear(&g_wheel); /* W260: angestaute Rad-Rasten verwerfen */
    if (imouse_is_fg(g_mwnd) && GetCapture() == g_mwnd) ReleaseCapture();
}

static void imsg_set(int vk, int down)
{
    if (vk <= 0 || vk > 255) return;
    if (down) {
        LONG was = InterlockedExchange(&g_kdown[vk], 1);
        InterlockedExchange(&g_kpend[vk], 1);
        if (g_cfg.key_tap_queue && !was) itap_down_edge(vk); /* W92: nur Flanke */
    } else {
        LONG was = InterlockedExchange(&g_kdown[vk], 0);
        if (g_cfg.key_tap_queue && was) itap_up_edge(vk); /* W92 */
    }
    if (g_cfg.input_diag)
        HLOG_I("INPUT: msg vk=0x%02X %s (fokus=%d%s)", vk,
               down ? "down" : "up", (int)g_focus,
               g_test_focus ? " test" : "");
}

/* Tasten-Nachricht: SHIFT/CTRL/ALT zusaetzlich als Links-/Rechts-Variante
 * fuehren (GetAsyncKeyState kennt beide; Profile duerfen numerische VKs wie
 * 0xA0 binden); die generische Taste ist gedrueckt, solange eine Seite es ist. */
static void imsg_key_msg(WPARAM wp, LPARAM lp, int down)
{
    int vk = (int)wp, side = 0, l = 0, r = 0;
    UINT sc = (UINT)((lp >> 16) & 0xFF);
    int ext = (int)((lp >> 24) & 1);
    if (vk == VK_SHIFT) {
        side = (int)MapVirtualKeyA(sc, MAPVK_VSC_TO_VK_EX);
        if (side != VK_RSHIFT) side = VK_LSHIFT;
        l = VK_LSHIFT; r = VK_RSHIFT;
    } else if (vk == VK_CONTROL) {
        side = ext ? VK_RCONTROL : VK_LCONTROL;
        l = VK_LCONTROL; r = VK_RCONTROL;
    } else if (vk == VK_MENU) {
        side = ext ? VK_RMENU : VK_LMENU;
        l = VK_LMENU; r = VK_RMENU;
    }
    if (!side) {
        imsg_set(vk, down);
        return;
    }
    imsg_set(side, down);
    if (down) imsg_set(vk, 1);
    else if (!g_kdown[l] && !g_kdown[r]) imsg_set(vk, 0);
}

/* Registration belongs to the window thread, including focus return. */
static void imouse_register_raw(HWND w)
{
    RAWINPUTDEVICE rid;
    if (!g_cfg.mouse_capture) return;
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x02;
    rid.dwFlags = 0; /* foreground only, never INPUTSINK */
    rid.hwndTarget = w;
    if (!RegisterRawInputDevices(&rid, 1, sizeof rid))
        HLOG_W("INPUT: Raw Input nicht registriert (GLE=%lu)", GetLastError());
}

/* W225: Diagnose bei jedem Wechsel des Soll-Zustands (UI-Thread). */
static void imouse_diag(HWND w, int r, int mission, int menu)
{
    static int lr = -1, lmi = -1, lme = -1, lfo = -1, lmo = -1;
    int fo = g_focus != 0, mo = g_cfg.mouse_mode == 1;
    if (r == lr && mission == lmi && menu == lme && fo == lfo && mo == lmo)
        return;
    lr = r; lmi = mission; lme = menu; lfo = fo; lmo = mo;
    HLOG_I("MOUSE: soll=%s grund=%s mission=%d menue=%d fokus=%d modus=%s "
           "szene=0x%X mloop=%u demo=%u ladezaehler=%u wunsch=%d manuell=%d "
           "test=%d physisch=%d",
           IMR_CAPTURE(r) ? "gefangen" : "frei", k_imr_name[r], mission, menu,
           fo, mo ? "absolut" : "relativ", imouse_state_u32(IM_ADDR_SCENE),
           imouse_state_u32(IM_ADDR_MLOOP), imouse_state_u32(IM_ADDR_DEMO),
           imouse_state_u32(IM_ADDR_LOADS), (int)g_want, (int)g_force,
           (int)g_test_focus, imouse_is_fg(w));
}

/* W225: einzige Stelle, die fangen/freigeben entscheidet (UI-Thread). */
static void imouse_reconcile(HWND w, const char *why)
{
    int mission = imouse_in_mission(), menu = imouse_menu_now(), r;
    if (mission != g_last_mission) {
        /* Manuelles F10-Fangen gilt nur bis zur naechsten Missionsflanke;
         * beim Eintritt geht es in den normalen Missionswunsch ueber. */
        if (g_force) {
            if (mission) InterlockedExchange(&g_want, 1);
            InterlockedExchange(&g_force, 0);
        }
        g_last_mission = mission;
    }
    r = imouse_soll(w, mission, menu);
    imouse_diag(w, r, mission, menu);
    if (IMR_CAPTURE(r))
        imouse_capture_on(w, why);
    else
        imouse_capture_off(why);
}

static void imouse_focus_gain(HWND w, const char *why)
{
    if (!g_focus) {
        imouse_register_raw(w);
        InterlockedExchange(&g_focus, 1);
        HLOG_I("INPUT: Fenster-Fokus erhalten (%s)", why);
    }
    imouse_reconcile(w, why);
}

static void imouse_focus_lose(const char *why)
{
    if (g_focus) {
        InterlockedExchange(&g_focus, 0);
        HLOG_I("INPUT: Fenster-Fokus verloren (%s) -> Tasten geloest", why);
    }
    imsg_clear();
    imouse_reconcile(g_mwnd, why); /* W225: Soll = frei (kein_fokus), mit Diagnose */
    /* Test isolation survives loss and subsequent WM_ACTIVATE/SETFOCUS. */
}

static int imouse_btn_vk(UINT msg)
{
    switch (msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
        return VK_LBUTTON;
    case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
        return VK_RBUTTON;
    default:
        return VK_MBUTTON;
    }
}

/* W110: Seitentaste aus WM_XBUTTONDOWN/UP (HIWORD(wp) = 1/2). */
static int imouse_xbtn_vk(WPARAM wp)
{
    return HIWORD(wp) == XBUTTON2 ? VK_XBUTTON2 : VK_XBUTTON1;
}

static int imouse_any_btn_down(void)
{
    return g_kdown[VK_LBUTTON] || g_kdown[VK_RBUTTON] ||
        g_kdown[VK_MBUTTON] || g_kdown[VK_XBUTTON1] ||
        g_kdown[VK_XBUTTON2];
}

/* W299 REPLAY: Fokus-Klick. Aktiviert ein Mausklick das Fenster (WM_ACTIVATE mit WA_CLICKACTIVE,
 * z. B. nach Alt-Tab zurueck ins Spiel), ist der folgende Tastendruck im Client-Bereich nur das
 * Zurueckholen des Fensters: Druck und das zugehoerige Loslassen gehen weder ans Spiel noch ans
 * ESC-Menue. Gilt hoechstens IMOUSE_EAT_MS nach der Aktivierung; ein Klick auf Rahmen/Titel
 * (WM_MOUSEACTIVATE ausserhalb HTCLIENT, WM_NC*BUTTONDOWN) verwirft die Sperre. Alles nur auf dem
 * UI-Thread. Schalter [input] focus_click_eat (Standard 1). Kein Protokoll von Eingaben, nur ein
 * Hinweis je verschlucktem Fokus-Klick. */
#define IMOUSE_EAT_MS 1000u
static DWORD g_eat_arm;      /* GetTickCount() der Klick-Aktivierung, 0 = keine Sperre */
static unsigned g_eat_up;    /* Bit = Loslassen dieser Taste noch verschlucken (1 L, 2 R, 4 M, 8 X1, 16 X2) */
static DWORD g_ma_nc;        /* GetTickCount() eines WM_MOUSEACTIVATE ausserhalb des Client-Bereichs */
static unsigned g_eat_n;     /* Zaehler (Test-Hook/Log) */

static unsigned imouse_btn_bit(UINT msg, WPARAM wp)
{
    switch (msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: return 1u;
    case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK: return 2u;
    case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK: return 4u;
    case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_XBUTTONDBLCLK:
        return HIWORD(wp) == XBUTTON2 ? 16u : 8u;
    default: return 0u;
    }
}

/* 1 = Nachricht verschlucken (nicht weiterreichen). */
static int imouse_focus_click(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    unsigned bit;
    (void)w;
    if (!g_cfg.focus_click_eat) return 0;
    switch (msg) {
    case WM_MOUSEACTIVATE:
        if ((short)LOWORD(lp) != HTCLIENT) { DWORD t = GetTickCount(); g_ma_nc = t ? t : 1u; } /* 0 = keiner */
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_CLICKACTIVE && !HIWORD(wp)) {
            DWORD now = GetTickCount();
            /* Zeitstempel nie in der Zukunft (kein "| 1": sonst laeuft now - arm unsigned ueber). */
            if (g_ma_nc && now - g_ma_nc < IMOUSE_EAT_MS) g_eat_arm = 0; /* Klick auf Rahmen/Titel */
            else g_eat_arm = now ? now : 1u;
        } else if (LOWORD(wp) == WA_INACTIVE) {
            g_eat_arm = 0;
        }
        g_ma_nc = 0;
        return 0;
    case WM_NCLBUTTONDOWN: case WM_NCRBUTTONDOWN: case WM_NCMBUTTONDOWN: case WM_NCXBUTTONDOWN:
        g_eat_arm = 0;
        return 0;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN:
    case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK: case WM_MBUTTONDBLCLK: case WM_XBUTTONDBLCLK:
        if (!g_eat_arm) return 0;
        bit = imouse_btn_bit(msg, wp);
        if (GetTickCount() - g_eat_arm >= IMOUSE_EAT_MS) { g_eat_arm = 0; return 0; }
        g_eat_arm = 0;
        g_eat_up |= bit;
        g_eat_n++;
        HLOG_I("INPUT: Fokus-Klick verschluckt (Fenster per Klick aktiviert, nicht ans Spiel; #%u)", g_eat_n);
        return 1;
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP: case WM_XBUTTONUP:
        bit = imouse_btn_bit(msg, wp);
        if (g_eat_up & bit) {
            g_eat_up &= ~bit;
            return 1;
        }
        return 0;
    default:
        return 0;
    }
}

static LRESULT CALLBACK imouse_wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    /* Reconcile also controller pause requests on the UI thread, before
     * any input or cursor handling. Repeated open calls are idempotent. */
    imouse_menu_capture(sb_ovl_open());
    /* W299 REPLAY: Fokus-Klick weder ans Spiel noch ans Overlay (vor allen Abnehmern). */
    if (imouse_focus_click(w, msg, wp, lp)) return (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP ||
                                                    msg == WM_XBUTTONDBLCLK) ? TRUE : 0;
    /* W118 REM-OVERLAY: ESC und (bei offenem Overlay) Tasten/Maustasten
     * gehen ans Overlay, nicht an die Spiel-Eingabe. */
    if (sb_phud_wndproc(w, msg, wp, lp)) return 0; /* W122 PERF-HUD: F2 */
    if (g_cfg.vr_enable && sb_vr_wndproc(msg, (unsigned)wp, (long)lp)) return 0; /* W134 VR-PROTO: Recentering/Kopf */
    if (g_cfg.overlay && sb_ovl_wndproc(w, msg, wp, lp)) return 0;
    switch (msg) {
    case IMOUSE_MSG_INIT: {
        if (g_cfg.mouse_capture) {
            imouse_register_raw(w);
            HLOG_I("INPUT: Maus fangen aktiv (Raw Input; F10 = freigeben/fangen, "
                   "Fokusverlust gibt frei)");
        }
        SetTimer(w, IMOUSE_TIMER_ID, 250, NULL);
        HLOG_I("INPUT: Fenster-Eingabe installiert (input_source=%d "
               "mouse_capture=%d input_test_hook=%d, Fokus=%d)",
               g_cfg.input_source, g_cfg.mouse_capture, g_cfg.input_test_hook,
               imouse_is_fg(w));
        if (imouse_is_fg(w)) imouse_focus_gain(w, "Start");
        return 0;
    }
    case IMOUSE_MSG_SYNC:
        /* W225: Spiel-Thread hat eine Abweichung Soll/Ist gesehen; der
         * Abgleich oben (imouse_menu_capture) ist schon gelaufen. */
        InterlockedExchange(&g_sync_pending, 0);
        return 0;
    case WM_INPUT: {
        RAWINPUT ri;
        UINT sz = sizeof ri;
        if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &ri, &sz,
                            sizeof(RAWINPUTHEADER)) != (UINT)-1 &&
            ri.header.dwType == RIM_TYPEMOUSE &&
            !(ri.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) && g_captured) {
            InterlockedExchangeAdd(&g_raw_dx, ri.data.mouse.lLastX);
            InterlockedExchangeAdd(&g_raw_dy, ri.data.mouse.lLastY);
            InterlockedIncrement(&g_raw_n);
        }
        break; /* DefWindowProc (Original) raeumt WM_INPUT auf */
    }
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) imouse_focus_lose("Fokus verloren");
        else if (!HIWORD(wp)) imouse_focus_gain(w, "Fokus");
        break;
    case WM_ACTIVATEAPP:
        if (!wp) imouse_focus_lose("App deaktiviert");
        break;
    case WM_SETFOCUS:
        imouse_focus_gain(w, "Fokus");
        break;
    case WM_KILLFOCUS:
        imouse_focus_lose("Fokus verloren");
        break;
    case WM_SIZE:
    case WM_MOVE:
    case WM_EXITSIZEMOVE:
        if (g_captured) imouse_clip(w);
        break;
    case WM_TIMER:
        if (wp == IMOUSE_TIMER_ID) {
            /* Abgleich mit dem echten Vordergrund (verpasste Aktivierungs-
             * Nachrichten; Clip verwirft Windows z. B. bei UAC/Strg+Alt+Entf).
             * Simulierter Test-Fokus bleibt unberuehrt. */
            if (!g_test_focus) {
                int fg = imouse_is_fg(w);
                if (g_focus && !fg) imouse_focus_lose("kein Vordergrund");
                else if (!g_focus && fg) imouse_focus_gain(w, "Vordergrund");
                else if (g_captured && fg) imouse_clip(w);
            }
            return 0;
        }
        break;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            if (imouse_is_fg(w)) SetCursor(g_captured ? NULL : LoadCursorA(NULL, IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
    case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK: case WM_MBUTTONDBLCLK:
        if (g_cfg.mouse_capture && !g_captured && g_focus && imouse_allowed()) {
            InterlockedExchange(&g_want, 1);
            imouse_reconcile(w, "Klick");
        }
        if (g_cfg.input_source == 1) {
            imsg_set(imouse_btn_vk(msg), 1);
            if (g_captured && imouse_is_fg(w)) SetCapture(w); /* Loslassen ausserhalb */
        }
        ctl_note_dev(CL_DEV_KBM); /* W789: nur die Geraeteklasse */
        break;
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
        if (g_cfg.input_source == 1) {
            imsg_set(imouse_btn_vk(msg), 0);
            if (imouse_is_fg(w) && !imouse_any_btn_down() && GetCapture() == w)
                ReleaseCapture();
        }
        break;
    case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK:
        if (g_cfg.mouse_capture && !g_captured && g_focus && imouse_allowed()) {
            InterlockedExchange(&g_want, 1);
            imouse_reconcile(w, "Klick");
        }
        if (g_cfg.input_source == 1) {
            imsg_set(imouse_xbtn_vk(wp), 1);
            if (g_captured && imouse_is_fg(w)) SetCapture(w); /* Loslassen ausserhalb */
        }
        break;
    case WM_XBUTTONUP:
        if (g_cfg.input_source == 1) {
            imsg_set(imouse_xbtn_vk(wp), 0);
            if (imouse_is_fg(w) && !imouse_any_btn_down() && GetCapture() == w)
                ReleaseCapture();
        }
        break;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        /* W260 MOUSE-WHEEL: Rasten fuer MOUSE:WHEEL_*-Bindungen. Offenes
         * ESC-Menue/Overlay hat das Rad oben schon genommen (Menue-Scrollen);
         * ohne Fokus oder bei Spiel-Menue-Gatter nichts anstauen. Die
         * Sperre "Maus frei" (F10/W225) wirkt im Spiel-Thread (real_blocked). */
        if (g_focus && !imouse_menu_now()) {
            imap_wheel_add(&g_wheel, msg == WM_MOUSEHWHEEL,
                           GET_WHEEL_DELTA_WPARAM(wp));
            if (g_cfg.input_diag)
                HLOG_I("INPUT: Mausrad %s delta=%d", msg == WM_MOUSEHWHEEL ? "h" : "v",
                       (int)GET_WHEEL_DELTA_WPARAM(wp));
        }
        break;
    case WM_CAPTURECHANGED:
        break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (wp == VK_F10) {
            if (!(lp & 0x40000000)) { /* keine Autowiederholung */
                int mission = imouse_in_mission(), menu = imouse_menu_now();
                if (!mission && !menu && !g_cfg.mouse_capture_outside_mission) {
                    /* W225: ausserhalb der Mission manuell fangen/freigeben
                     * (Rueckfallweg, falls die Missionserkennung irrt). */
                    InterlockedExchange(&g_force, !g_force);
                    if (g_force) InterlockedExchange(&g_want, 1);
                } else {
                    InterlockedExchange(&g_want, !g_want);
                    InterlockedExchange(&g_force, 0);
                }
                HLOG_I("MOUSE: F10 -> wunsch=%d manuell=%d (mission=%d menue=%d)",
                       (int)g_want, (int)g_force, mission, menu);
                imouse_reconcile(w, "F10");
            }
            return 0; /* F10 nicht an DefWindowProc (Menue-Modus) */
        }
        /* W81-Folge (Master): Alt+Enter schaltet den Darstellungsmodus und
         * darf im Cockpit nicht als ENTER-Tipp ankommen (Kontext-Bit 29). */
        if (msg == WM_SYSKEYDOWN && wp == VK_RETURN && (lp & 0x20000000) &&
            g_cfg.alt_enter)
            break;
        if (g_cfg.input_source == 1 && !(lp & 0x40000000))
            imsg_key_msg(wp, lp, 1);
        if (!(lp & 0x40000000)) ctl_note_dev(CL_DEV_KBM); /* W789: nur die Geraeteklasse, keine Taste */
        break;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        if (wp == VK_F10) return 0;
        if (g_cfg.input_source == 1) imsg_key_msg(wp, lp, 0);
        break;
    case WM_DESTROY:
        imouse_capture_off("Fenster zu");
        break;
    default:
        if (g_cfg.input_test_hook && msg == IMOUSE_MSG_TEST_STATE) {
            HLOG_I("MOUSE-MENU: mission=%d menu=%d gefangen=%d sichtbar=%d test=%d physisch=%d",
                imouse_in_mission(), g_menu_open, (int)g_captured, !g_captured,
                (int)g_test_focus, imouse_is_fg(w));
            HLOG_I("MOUSE-FOCUS: fokus=%d wunsch=%d mission=%d menu=%d gefangen=%d test=%d physisch=%d",
                (int)g_focus, (int)g_want, imouse_in_mission(), g_menu_open,
                (int)g_captured, (int)g_test_focus, imouse_is_fg(w));
            return g_captured;
        }
        if (g_cfg.input_test_hook && msg == IMOUSE_MSG_TEST_FOCUS) {
            /* Test-Hook: Fokus logisch setzen/nehmen (ohne Vordergrund). */
            InterlockedExchange(&g_test_focus, 1);
            if (wp) {
                imouse_focus_gain(w, "Test-Fokus");
            } else {
                imouse_focus_lose("Test-Fokus weg");
            }
            return 0;
        }
        if (g_cfg.input_test_hook && msg == IMOUSE_MSG_TEST_PAD) {
            /* W271 Test-Hook: simuliertes Gamepad (Stick + Tasten). */
            InterlockedExchange(&g_test_pad_xy, (LONG)(DWORD)wp);
            InterlockedExchange(&g_test_pad_btn, (LONG)(DWORD)lp);
            return 0;
        }
        if (g_cfg.input_test_hook && msg == IMOUSE_MSG_TEST_MOVE) {
            /* Test-Hook: Mausdelta wie ein Raw-Input-Paket einspeisen. */
            if (g_captured) {
                InterlockedExchangeAdd(&g_raw_dx, (LONG)(INT_PTR)wp);
                InterlockedExchangeAdd(&g_raw_dy, (LONG)(INT_PTR)lp);
                InterlockedIncrement(&g_raw_n);
            }
            if (g_cfg.input_diag)
                HLOG_I("INPUT: test move dx=%d dy=%d (gefangen=%d)",
                       (int)(INT_PTR)wp, (int)(INT_PTR)lp, (int)g_captured);
            return 0;
        }
        break;
    }
    return CallWindowProcW(g_old_proc, w, msg, wp, lp);
}

static void imouse_install(void)
{
    HWND h;
    LONG_PTR old;
    if (g_installed) return;
    h = imouse_find_window();
    if (!h) return;
    old = SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)imouse_wndproc);
    if (!old) {
        HLOG_W("INPUT: Fenster-Eingabe nicht installiert (GLE=%lu)",
               GetLastError());
        InterlockedExchange(&g_installed, -1);
        return;
    }
    g_old_proc = (WNDPROC)old;
    InterlockedExchange(&g_installed, 1);
    /* Raw-Input-Registrierung + Erst-Fokus auf dem Fenster-Thread. */
    PostMessageA(h, IMOUSE_MSG_INIT, 0, 0);
}

/* W118: Subclass aktiv? (d3d11_render.c fragt das Overlay sonst selbst) */
int imouse_subclassed(void)
{
    return g_installed == 1;
}

/* W118: alle Nachrichten-Tasten loesen (Overlay oeffnet/schliesst; UI-Thread) */
void imouse_release_keys(void)
{
    if (g_installed == 1) imsg_clear();
}

/* W558 SBC-TOGGLES: nur Tastatur-Tasten loesen (Chatzeile oeffnet/schliesst; UI-Thread). Maustasten, Mausrad und
 * Maus-Fang bleiben - die Maus wirkt beim Tippen weiter. Kurz-Tipps der Tastatur verfallen (Generation 0). */
static int imsg_is_mouse_vk(int vk)
{
    return vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON || vk == VK_XBUTTON1 || vk == VK_XBUTTON2;
}
void imsg_clear_kbd(void)
{
    int i;
    for (i = 1; i < 256; i++) {
        if (imsg_is_mouse_vk(i)) continue;
        InterlockedExchange(&g_kdown[i], 0);
        InterlockedExchange(&g_kpend[i], 0);
        InterlockedExchange(&g_kseen_gen[i], 0);
        itap_clear_vk(i);
    }
}
void imouse_release_kbd(void)
{
    if (g_installed == 1) imsg_clear_kbd();
}

/* W208: derive capture from current state, never from capture history.
 * Called on every window message (including the timer) and menu transition. */
void imouse_menu_capture(int open)
{
    open = open != 0;
    if (open && !g_menu_open) imouse_release_keys();
    g_menu_open = open;
    imouse_reconcile(g_mwnd, open ? "Menue offen" : "Soll-Abgleich");
}

int imsg_key(int vk, unsigned frame)
{
    LONG gen;
    if (vk <= 0 || vk > 255) return 0;
    if (g_cfg.key_tap_queue)
        return itap_eval(vk, (int)g_kdown[vk]); /* W92: Warteschlange statt 2-Frame-Halte */
    gen = g_kgen + 1; /* 0 bleibt "ungueltig" */
    if (InterlockedExchange(&g_kpend[vk], 0)) {
        g_kseen[vk] = frame;
        g_kseen_gen[vk] = gen;
    }
    if (g_kdown[vk]) return 1;
    /* Kurzer Tipp (Down+Up zwischen zwei Polls): noch IMSG_MIN_FRAMES
     * Spiel-Frames als gedrueckt melden, ausser Fokus ging seither verloren. */
    return g_kseen_gen[vk] == gen && frame - g_kseen[vk] < IMSG_MIN_FRAMES;
}

int imsg_real_vk(int vk)
{
    extern unsigned g_frames;
    if (g_cfg.input_source == 1) return imsg_key(vk, g_frames);
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

/* W260: Mausrad-Impulse dieses Polls (Spiel-Thread, nach imouse_poll). */
unsigned imouse_wheel_mask(unsigned frame, int blocked)
{
    if (g_installed != 1) return 0;
    return imap_wheel_step(&g_wheel, frame, blocked);
}

unsigned imouse_wheel_steps(void) /* W384 (GH #63): Zaehl-Maske des letzten imouse_wheel_mask */
{
    if (g_installed != 1) return 0;
    return imap_wheel_steps(&g_wheel);
}

int imouse_poll(int *dx, int *dy, int *blocked)
{
    int raw = 0;
    if (g_cfg.key_tap_queue) itap_poll_begin(); /* W92: ein Poll = ein Wiedergabe-Schritt */
    *dx = *dy = 0;
    *blocked = 0;
    if ((g_cfg.mouse_capture || g_cfg.input_source == 1) && !g_installed)
        imouse_install();
    if (g_cfg.mouse_capture && g_installed == 1) {
        HWND w = g_mwnd;
        raw = 1;
        /* W225: Soll-Zustand jeden Poll (= jeden Spiel-Frame) ableiten; bei
         * Abweichung den UI-Thread anstossen (Fangen/Cursor gehoeren ihm). */
        if (w && IMR_CAPTURE(imouse_soll(w, imouse_in_mission(),
                                          imouse_menu_now())) != (g_captured != 0) &&
            !InterlockedExchange(&g_sync_pending, 1) &&
            !PostMessageA(w, IMOUSE_MSG_SYNC, 0, 0))
            InterlockedExchange(&g_sync_pending, 0);
        *dx = (int)InterlockedExchange(&g_raw_dx, 0);
        *dy = (int)InterlockedExchange(&g_raw_dy, 0);
        if (g_suppress_btn &&
            !imsg_real_vk(VK_LBUTTON) && !imsg_real_vk(VK_RBUTTON) &&
            !imsg_real_vk(VK_MBUTTON) && !imsg_real_vk(VK_XBUTTON1) &&
            !imsg_real_vk(VK_XBUTTON2))
            InterlockedExchange(&g_suppress_btn, 0);
        if (!g_captured || g_suppress_btn) {
            *dx = *dy = 0;
            /* Free pointer in the game's own menus still permits buttons
             * (e.g. primary fire = confirm); never feed aim deltas there. */
            *blocked = g_suppress_btn || g_menu_open || sb_ovl_open() ||
                imouse_in_mission() || g_cfg.mouse_capture_outside_mission;
        }
    }
    if (g_cfg.input_focus_only && !imouse_has_focus()) *blocked = 1;
    return raw;
}

/* W394 LOC-VIEW-PERFRAME: noch nicht abgeholte Raw-Deltas nur lesen (kein Leeren; die Simulation holt sie weiter genau
 * einmal je Poll per imouse_poll ab). 0 = Raw-Pfad nicht aktiv bzw. Maus nicht wirksam (wie imouse_poll: dann 0/0). */
int imouse_raw_peek(int *dx, int *dy)
{
    *dx = *dy = 0;
    if (!g_cfg.mouse_capture || g_installed != 1 || !g_captured || g_suppress_btn) return 0;
    *dx = (int)g_raw_dx;
    *dy = (int)g_raw_dy;
    return 1;
}

/* W394: Nachrichten-Taste vk jetzt gedrueckt (nur lesen, keine Tipp-Verwaltung). */
int imsg_key_peek(int vk)
{
    if (vk <= 0 || vk > 255) return 0;
    return g_kdown[vk] != 0;
}
