/* W196: real capture/message implementation, simulated focus only.
 * Physical cursor APIs are spies: even an accidental call fails the test. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "hcfg.h"
static int physical, overlay, minimized;
static HCURSOR cursor_value;
static HWND foreground = (HWND)(INT_PTR)1;
unsigned test_mode, test_scene, test_loop, test_demo;
static int test_loc_mission; /* W341: Stub fuer loc_pad.c */
int loc_mouse_mission(void) { return test_loc_mission; }
static int test_ctl_dev = -1; /* W789: Stub fuer ctrl_light.c (Geraeteklasse) */
void ctl_note_dev(int dev) { test_ctl_dev = dev; }
unsigned imouse_test_state(unsigned addr)
{
    return addr == 0x2EEA34u ? test_mode : addr == 0x6B96DCu ? test_scene :
        addr == 0x3B8CDCu ? test_demo : test_loop;
}
/* W225: PostMessage spy (game-thread sync request), no real window. */
static UINT posted_msg;
static int posted_n;
static BOOL WINAPI test_post(HWND w, UINT m, WPARAM a, LPARAM b)
{ (void)w; (void)a; (void)b; posted_msg = m; posted_n++; return TRUE; }
#define PostMessageA test_post
static char last_mouse[512]; /* last "MOUSE: soll=" diagnostic line */
static HWND WINAPI test_foreground(void) { return foreground; }
static BOOL WINAPI test_clip(const RECT *r) { (void)r; physical++; return TRUE; }
static HCURSOR WINAPI test_cursor(HCURSOR c) { physical++; cursor_value = c; return c; }
static HWND WINAPI test_capture(HWND w) { physical++; return w; }
static BOOL WINAPI test_release(void) { physical++; return TRUE; }
static LRESULT WINAPI test_old(WNDPROC p, HWND w, UINT m, WPARAM a, LPARAM b)
{ (void)p; (void)w; (void)m; (void)a; (void)b; return 0; }
static int registrations, bad_registration;
static BOOL WINAPI test_register(PCRAWINPUTDEVICE r, UINT n, UINT size)
{
    registrations++;
    if (n != 1 || size != sizeof *r || r->dwFlags != 0 ||
        r->usUsagePage != 1 || r->usUsage != 2 || !r->hwndTarget)
        bad_registration++;
    return TRUE;
}
static UINT WINAPI test_raw(HRAWINPUT h, UINT cmd, LPVOID data, PUINT size, UINT hdr)
{
    RAWINPUT *r = (RAWINPUT *)data;
    (void)h; (void)cmd; (void)hdr;
    memset(r, 0, sizeof *r);
    r->header.dwType = RIM_TYPEMOUSE;
    r->data.mouse.lLastX = 7; r->data.mouse.lLastY = -3;
    *size = sizeof *r;
    return sizeof *r;
}
#define RegisterRawInputDevices test_register
#define GetRawInputData test_raw
static BOOL WINAPI test_rect(HWND w, LPRECT r)
{ (void)w; r->left = r->top = 0; r->right = 640; r->bottom = 480; return TRUE; }
static BOOL WINAPI test_screen(HWND w, LPPOINT p) { (void)w; (void)p; return TRUE; }
static BOOL WINAPI test_iconic(HWND w) { (void)w; return minimized; }
#define GetClientRect test_rect
#define ClientToScreen test_screen
#define IsIconic test_iconic
#define GetForegroundWindow test_foreground
#define ClipCursor test_clip
#define SetCursor test_cursor
#define SetCapture test_capture
#define ReleaseCapture test_release
#define CallWindowProcW test_old
#define IMOUSE_SELFTEST
#include "input_mouse.c"
#define SB_STATE_SELFTEST /* W232: sb_in_mission liest ueber imouse_test_state */
#include "sb_state.c"
hcfg_t g_cfg;
unsigned g_frames;
int sb_ovl_open(void) { return overlay; }
int sb_ovl_wndproc(HWND w, UINT m, WPARAM a, LPARAM b) { return 0; }
int sb_phud_wndproc(HWND w, UINT m, WPARAM a, LPARAM b) { return 0; }
int sb_vr_wndproc(unsigned m, unsigned a, long b) { return 0; }
void hlog_msg(int level, const char *fmt, ...)
{
    (void)level;
    if (strncmp(fmt, "MOUSE-FOCUS:", 12) == 0) {
        va_list ap;
        va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); putchar('\n');
    }
    if (strncmp(fmt, "MOUSE: soll=", 12) == 0) {
        va_list ap;
        va_start(ap, fmt); vsnprintf(last_mouse, sizeof last_mouse, fmt, ap); va_end(ap);
        printf("  %s\n", last_mouse);
    }
}

/* All events use the production subclass. Page names exercise the shared
 * aggregate overlay gate; no rendered page or real desktop is involved. */
static void event(UINT msg, WPARAM wp)
{
    imouse_wndproc(g_mwnd, msg, wp, 0);
}
static int check_state(const char *step, int capture)
{
    int dx, dy, blocked, bad;
    event(IMOUSE_MSG_TEST_STATE, 0);
    imouse_poll(&dx, &dy, &blocked); /* clear button suppression */
    event(WM_INPUT, 0);
    imouse_poll(&dx, &dy, &blocked);
    bad = (g_captured != capture || dx != (capture ? 7 : 0) ||
        dy != (capture ? -3 : 0) || (capture && blocked));
    printf("W208 %s: capture=%d sichtbar=%d raw=%d,%d %s\n",
        step, (int)g_captured, !g_captured, dx, dy, bad ? "FAIL" : "OK");
    return bad;
}
static void menu(int open)
{
    overlay = open;
    imouse_menu_capture(open);
}
int imouse_selftest(void)
{
    int fail = 0, page, path, activation, order, before, i;
    const char *pages[] = { "ESC", "Foto", "Feedback", "Einstellungen", "Quit", "Pause" };
#define VERIFY(c, name) do { if (!(c)) { printf("W208 FAIL: %s\n", name); fail++; } } while (0)
    g_mwnd = (HWND)(INT_PTR)1;
    g_cfg.mouse_capture = g_cfg.input_test_hook = g_cfg.input_focus_only = 1;
    g_cfg.input_source = 1; g_installed = 1;
    test_mode = 4; test_scene = 0x2C; test_loop = 1;
    event(IMOUSE_MSG_TEST_FOCUS, 1);
    fail += check_state("initial focus", 1);
    /* Cross product: all menu/focus paths, activation styles, and focus
     * message orders. Click activation is checked BEFORE the click arrives. */
    for (page = 0; page < sizeof pages / sizeof pages[0]; page++)
    for (path = 0; path < 4; path++)
    for (activation = 0; activation < 3; activation++)
    for (order = 0; order < 2; order++) {
        printf("W208 sequence page=%s path=%d activation=%s order=%d\n", pages[page], path,
            activation == 0 ? "Alt-Tab" : activation == 1 ? "Taskleiste" : "Klick", order);
        menu(0); g_want = 1; event(IMOUSE_MSG_TEST_FOCUS, 1);
        fail += check_state("start", 1);
        if (path != 1) { menu(1); fail += check_state("open", 0); }
        if (path != 0) {
            event(order ? WM_KILLFOCUS : WM_ACTIVATE, order ? 0 : WA_INACTIVE);
            fail += check_state("loss first", 0);
            event(order ? WM_ACTIVATE : WM_KILLFOCUS, order ? WA_INACTIVE : 0);
            event(WM_ACTIVATEAPP, 0);
            fail += check_state("loss duplicate", 0);
            if (path == 3) { menu(0); fail += check_state("close unfocused", 0); }
            before = registrations;
            event(order ? WM_SETFOCUS : WM_ACTIVATE,
                order ? 0 : activation == 2 ? WA_CLICKACTIVE : WA_ACTIVE);
            fail += check_state("gain first", path == 2 ? 0 : 1);
            event(order ? WM_ACTIVATE : WM_SETFOCUS,
                order ? (activation == 2 ? WA_CLICKACTIVE : WA_ACTIVE) : 0);
            fail += check_state("gain duplicate", path == 2 ? 0 : 1);
            VERIFY(registrations == before + 1, "Raw Input registered once on focus return");
        }
        if (path == 0 || path == 2) { menu(0); fail += check_state("close focused", 1); }
        if (activation == 2) {
            event(WM_LBUTTONDOWN, 0); event(WM_LBUTTONUP, 0);
            imsg_clear(); fail += check_state("activation click", 1);
        }
    }
    /* Delayed mission resume and stale close while aggregate overlay is open. */
    menu(1); imouse_menu_capture(0);
    fail += check_state("stale close still open", 0);
    overlay = 0; test_loop = 0; event(WM_TIMER, IMOUSE_TIMER_ID);
    fail += check_state("resume loop missing", 0);
    event(IMOUSE_MSG_TEST_FOCUS, 0);
    test_loop = 1; event(IMOUSE_MSG_TEST_FOCUS, 1);
    fail += check_state("resume after focus hook", 1);
    menu(1); overlay = 0; test_loop = 0; imouse_menu_capture(0);
    event(WM_KILLFOCUS, 0); event(WM_SETFOCUS, 0);
    fail += check_state("return before loop", 0);
    test_loop = 1; event(WM_TIMER, IMOUSE_TIMER_ID);
    fail += check_state("timer restores delayed mission", 1);
    menu(1); menu(0); menu(1); menu(1); menu(0);
    fail += check_state("rapid reopen", 1);
    /* Manual release must survive both menu and focus transitions. */
    event(WM_KEYDOWN, VK_F10);
    fail += check_state("F10 release", 0);
    menu(1); menu(0); fail += check_state("manual release survives focused menu", 0);
    menu(1); event(WM_KILLFOCUS, 0); menu(0); event(WM_SETFOCUS, 0);
    fail += check_state("manual release survives menu and focus", 0);
    event(WM_KEYDOWN, VK_F10); fail += check_state("F10 recapture", 1);
    event(WM_KEYDOWN, VK_F10); event(WM_LBUTTONDOWN, 0); event(WM_LBUTTONUP, 0);
    imsg_clear(); fail += check_state("click overrides manual release", 1);
    menu(1); event(WM_KEYDOWN, VK_F10);
    fail += check_state("F10 release inside menu", 0);
    menu(0); fail += check_state("F10 menu preference persists", 0);
    event(WM_KEYDOWN, VK_F10);
    imouse_wndproc(g_mwnd, WM_KEYDOWN, VK_F10, 0x40000000);
    fail += check_state("F10 repeat ignored", 1);
    event(IMOUSE_MSG_TEST_MOVE, 11);
    { int dx, dy, blocked; imouse_poll(&dx, &dy, &blocked);
      VERIFY(dx == 11 && dy == 0 && !blocked, "test movement hook"); }
    g_cfg.mouse_capture = 0; event(WM_TIMER, IMOUSE_TIMER_ID);
    fail += check_state("option off", 0);
    g_cfg.mouse_capture = 1; event(WM_TIMER, IMOUSE_TIMER_ID);
    fail += check_state("option on", 1);
    test_mode = 3;
    for (i = 0; i < 0x2C; i++) {
        test_scene = i; event(WM_TIMER, IMOUSE_TIMER_ID);
        VERIFY(!g_captured, "outside mission free");
    }
    test_mode = 2; test_scene = 0x2C; test_demo = 1;
    fail += check_state("title demo", 0);
    g_cfg.mouse_capture_outside_mission = 1;
    event(WM_TIMER, IMOUSE_TIMER_ID); fail += check_state("explicit outside opt-in", 1);
    menu(1); fail += check_state("opt-in still respects menu", 0);
    menu(0); g_cfg.mouse_capture_outside_mission = 0;
    event(WM_TIMER, IMOUSE_TIMER_ID); fail += check_state("default outside free", 0);
    test_mode = 4; test_demo = 0; event(WM_TIMER, IMOUSE_TIMER_ID);
    fail += check_state("mission entry automatic", 1);
    minimized = 1; event(WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 1));
    fail += check_state("minimized", 0);
    minimized = 0; event(WM_ACTIVATE, WA_ACTIVE);
    fail += check_state("restored", 1);
    test_demo = 0;
    { extern int imouse_w225_selftest(void); fail += imouse_w225_selftest(); }
    { extern int sb_state_w232_selftest(void); fail += sb_state_w232_selftest(); }
    { extern int imouse_w260_selftest(void); fail += imouse_w260_selftest(); }
    { extern int imouse_w299_selftest(void); fail += imouse_w299_selftest(); }
    { extern int imouse_w341_selftest(void); fail += imouse_w341_selftest(); }
    { extern int imouse_w436_selftest(void); fail += imouse_w436_selftest(); }
    { extern int imouse_w542_selftest(void); fail += imouse_w542_selftest(); }
    { extern int imouse_w552_selftest(void); fail += imouse_w552_selftest(); }
    { extern int imouse_w558_selftest(void); fail += imouse_w558_selftest(); }
    VERIFY(!bad_registration, "foreground-only Raw Input registration");
    VERIFY(physical == 0, "test focus never invokes physical cursor APIs");
    printf("W208 simulated physical calls=%d\n", physical);
    /* Actual foreground branch with cursor API spies (no real cursor changes). */
    g_test_focus = 0; g_want = 0;
    imouse_wndproc(g_mwnd, WM_SETCURSOR, 0, HTCLIENT);
    VERIFY(cursor_value != NULL, "free foreground arrow");
    g_want = 1;
    imouse_wndproc(g_mwnd, WM_SETCURSOR, 0, HTCLIENT);
    VERIFY(cursor_value == NULL, "captured foreground invisible");
    event(WM_KILLFOCUS, 0);
    VERIFY(cursor_value != NULL, "loss restores arrow");
    event(WM_SETFOCUS, 0);
    VERIFY(cursor_value == NULL, "focus gain hides without WM_SETCURSOR or click");
    cursor_value = (HCURSOR)(INT_PTR)1;
    event(WM_TIMER, IMOUSE_TIMER_ID);
    VERIFY(cursor_value == NULL, "timer repairs visible cursor while captured");
    before = physical; foreground = NULL;
    event(WM_KILLFOCUS, 0); event(WM_SETFOCUS, 0);
    VERIFY(physical == before, "no physical capture without foreground");
    printf("W208 MOUSE-FOCUS: Fehler=%d\n", fail);
    return fail;
}

/* ---- W225 MOUSE-ARM: real user flow from the alpha.5 log ----
 * Title -> START without title demo -> menus -> mission at load counter 2
 * (not 4!), ESC/settings/feedback/photo/welcome, Alt-Tab, F10, both mouse
 * modes, title demo, mission 2 (counter 5), F10 outside the mission. */
static int w225_reason(const char *step, int capture, const char *why)
{
    int bad = check_state(step, capture);
    char want[64];
    snprintf(want, sizeof want, "soll=%s grund=%s ", capture ? "gefangen" : "frei", why);
    if (!strstr(last_mouse, want)) {
        printf("W225 FAIL %s: erwartet '%s', Diagnose '%s'\n", step, want, last_mouse);
        bad++;
    }
    return bad;
}
static void w225_set(unsigned counter, unsigned scene, unsigned loop, unsigned demo)
{
    test_mode = counter; test_scene = scene; test_loop = loop; test_demo = demo;
}
/* Game-thread poll sees the new state; UI thread applies it on the posted
 * sync message only (no other window message in between). */
static int w225_poll_sync(const char *step, int capture)
{
    int dx, dy, blocked, n0 = posted_n, bad = 0;
    imouse_poll(&dx, &dy, &blocked);
    if (posted_n != n0 + 1 || posted_msg != IMOUSE_MSG_SYNC) {
        printf("W225 FAIL %s: kein Abgleich vom Spiel-Thread angefordert\n", step);
        bad++;
    }
    imouse_poll(&dx, &dy, &blocked);
    if (posted_n != n0 + 1) {
        printf("W225 FAIL %s: Abgleich doppelt angefordert\n", step);
        bad++;
    }
    imouse_wndproc(g_mwnd, IMOUSE_MSG_SYNC, 0, 0);
    if (g_captured != capture || g_sync_pending) {
        printf("W225 FAIL %s: nach Abgleich capture=%d\n", step, (int)g_captured);
        bad++;
    }
    printf("W225 %s: capture=%d %s\n", step, (int)g_captured, bad ? "FAIL" : "OK");
    return bad;
}
static int w225_mission_block(const char *mode)
{
    int fail = 0, i;
    const char *pages[] = { "ESC", "Einstellungen", "Feedback", "Foto", "Willkommen" };
    char name[96];
    printf("W225 Mission (%s)\n", mode);
    fail += w225_reason("mission (ladezaehler 2)", 1, "mission");
    if (!strstr(last_mouse, g_cfg.mouse_mode ? "modus=absolut" : "modus=relativ")) {
        printf("W225 FAIL modus in Diagnose: %s\n", last_mouse); fail++;
    }
    for (i = 0; i < 5; i++) {
        snprintf(name, sizeof name, "%s auf", pages[i]); menu(1);
        fail += w225_reason(name, 0, "menue");
        snprintf(name, sizeof name, "%s zu", pages[i]); menu(0);
        fail += w225_reason(name, 1, "mission");
    }
    /* Alt-Tab away and back (real message order WM_ACTIVATE, WM_KILLFOCUS). */
    event(WM_ACTIVATE, WA_INACTIVE); event(WM_KILLFOCUS, 0); event(WM_ACTIVATEAPP, 0);
    fail += w225_reason("Alt-Tab weg", 0, "kein_fokus");
    event(WM_ACTIVATE, WA_ACTIVE); event(WM_SETFOCUS, 0);
    fail += w225_reason("Alt-Tab zurueck", 1, "mission");
    /* Alt-Tab away, menu opened meanwhile (controller pause), back, close. */
    event(WM_KILLFOCUS, 0); menu(1); event(WM_SETFOCUS, 0);
    fail += w225_reason("zurueck ins offene Menue", 0, "menue");
    menu(0); fail += w225_reason("Menue zu nach Rueckkehr", 1, "mission");
    event(WM_KEYDOWN, VK_F10); fail += w225_reason("F10 frei", 0, "f10_frei");
    event(WM_KEYDOWN, VK_F10); fail += w225_reason("F10 fangen", 1, "mission");
    event(IMOUSE_MSG_TEST_MOVE, 5);
    { int dx, dy, blocked; imouse_poll(&dx, &dy, &blocked);
      if (dx != 5 || blocked) { printf("W225 FAIL Zielhebel-Delta %d\n", dx); fail++; } }
    return fail;
}
int imouse_w225_selftest(void)
{
    int fail = 0, mode, c;
    for (mode = 0; mode < 2; mode++) {
        g_cfg.mouse_mode = mode;
        printf("W225 Nutzerablauf mouse_mode=%s\n", mode ? "absolute" : "relative");
        menu(0); g_want = 1; g_force = 0;
        event(IMOUSE_MSG_TEST_FOCUS, 1);
        w225_set(1, 0, 0, 0);
        event(WM_TIMER, IMOUSE_TIMER_ID);
        fail += w225_reason("Titel", 0, "ausserhalb_mission");
        menu(1); fail += w225_reason("Willkommen im Titel", 0, "menue");
        menu(0); fail += w225_reason("Willkommen zu", 0, "ausserhalb_mission");
        event(WM_KEYDOWN, VK_F10); fail += w225_reason("F10 im Titel", 1, "f10_manuell");
        event(WM_KEYDOWN, VK_F10); fail += w225_reason("F10 im Titel zurueck", 0, "ausserhalb_mission");
        event(WM_LBUTTONDOWN, 0); event(WM_LBUTTONUP, 0); imsg_clear();
        fail += w225_reason("Klick im Spielmenue", 0, "ausserhalb_mission");
        w225_set(1, 0x1, 0, 0); event(WM_TIMER, IMOUSE_TIMER_ID);
        w225_set(1, 0xC, 0, 0); event(WM_TIMER, IMOUSE_TIMER_ID);
        fail += w225_reason("Spielmenue", 0, "ausserhalb_mission");
        w225_set(2, 0x2B, 0, 0); event(WM_TIMER, IMOUSE_TIMER_ID);
        fail += w225_reason("Missions-Load", 0, "ausserhalb_mission");
        /* Mission at load counter 2 (old code: never captured). Applied by
         * the per-frame game-thread check without any other window message. */
        w225_set(2, 0x2C, 1, 0);
        fail += w225_poll_sync("Missionsbeginn per Frame-Abgleich", 1);
        fail += w225_mission_block(mode ? "absolut" : "relativ");
        w225_set(2, 0x2C, 0, 0);
        fail += w225_poll_sync("Missionsende per Frame-Abgleich", 0);
    }
    g_cfg.mouse_mode = 0;
    /* Title demo stays free at any counter; campaign missions capture at
     * any counter (mission 2 = 5 after mission 1, wrap 1..23). */
    for (c = 1; c <= 23; c++) {
        w225_set(c, 0x2C, 1, 1); event(WM_TIMER, IMOUSE_TIMER_ID);
        if (g_captured) { printf("W225 FAIL Titel-Demo ladezaehler=%d gefangen\n", c); fail++; }
        w225_set(c, 0x2C, 1, 0); event(WM_TIMER, IMOUSE_TIMER_ID);
        if (!g_captured) { printf("W225 FAIL Mission ladezaehler=%d frei\n", c); fail++; }
    }
    w225_set(2, 0x2C, 1, 1); fail += w225_reason("Titel-Demo", 0, "ausserhalb_mission");
    w225_set(5, 0x2C, 1, 0); fail += w225_reason("Mission 2 (ladezaehler 5)", 1, "mission");
    /* Manual F10 capture in a game menu ends at the next mission edge. */
    w225_set(5, 0x30, 0, 0); fail += w225_reason("Nachbereitung", 0, "ausserhalb_mission");
    event(WM_KEYDOWN, VK_F10); fail += w225_reason("F10 Nachbereitung", 1, "f10_manuell");
    w225_set(6, 0x2C, 1, 0); fail += w225_reason("F10 -> Mission 3", 1, "mission");
    w225_set(6, 0x2C, 0, 0); fail += w225_reason("nach Mission 3 frei", 0, "ausserhalb_mission");
    event(WM_KEYDOWN, VK_F10); menu(1);
    fail += w225_reason("F10 manuell, dann Menue", 0, "menue");
    menu(0); fail += w225_reason("Menue zu, manuell bleibt", 1, "f10_manuell");
    event(WM_KILLFOCUS, 0); fail += w225_reason("manuell ohne Fokus", 0, "kein_fokus");
    event(WM_SETFOCUS, 0); fail += w225_reason("manuell Fokus zurueck", 1, "f10_manuell");
    event(WM_KEYDOWN, VK_F10); fail += w225_reason("manuell aus", 0, "ausserhalb_mission");
    w225_set(4, 0x2C, 1, 0); event(WM_TIMER, IMOUSE_TIMER_ID);
    printf("W225 MOUSE-ARM: Fehler=%d\n", fail);
    return fail;
}

/* W232 STATE-LOADCOUNT: zentrale Missionserkennung sb_in_mission (sb_state.c,
 * hier mit derselben Test-Lesefunktion wie input_mouse.c). Der Ladezaehler
 * [0x2EEA34] darf das Ergebnis nie beeinflussen. */
static int w232_case(const char *name, unsigned counter, unsigned scene, unsigned loop,
                     unsigned demo, int want, int want_or_demo)
{
    int got, god, bad = 0;
    w225_set(counter, scene, loop, demo);
    got = sb_in_mission();
    god = sb_state_mission_or_demo();
    if (got != want || god != want_or_demo || sb_state_loadcount() != counter ||
        sb_state_mission_eval(scene, loop, demo) != want) { bad = 1; }
    printf("W232 %-34s ladezaehler=%-2u szene=0x%02X mloop=%u demo=%u -> mission=%d (soll %d) mission_or_demo=%d %s\n",
           name, counter, scene, loop, demo, got, want, god, bad ? "FAIL" : "OK");
    return bad;
}
int sb_state_w232_selftest(void)
{
    int fail = 0, c;
    fail += w232_case("Logos", 1, 0x00, 0, 0, 0, 0);
    fail += w232_case("Titel-Demo (Nutzerweg, Zaehler 2)", 2, 0x2C, 1, 1, 0, 1);
    fail += w232_case("Titel-Demo 2 (Testkette, Zaehler 3)", 3, 0x2C, 1, 1, 0, 1);
    fail += w232_case("Spielmenue", 3, 0x0C, 0, 0, 0, 0);
    fail += w232_case("Missions-Load", 4, 0x2B, 0, 0, 0, 0);
    fail += w232_case("Mission 1 (Testkette, Zaehler 4)", 4, 0x2C, 1, 0, 1, 1);
    fail += w232_case("Mission 1 (Nutzerweg, Zaehler 2)", 2, 0x2C, 1, 0, 1, 1);
    fail += w232_case("Missionsende (mloop 0)", 4, 0x2C, 0, 0, 0, 0);
    fail += w232_case("Nachbereitung", 4, 0x30, 0, 0, 0, 0);
    fail += w232_case("Mission 2 (Zaehler 5)", 5, 0x2C, 1, 0, 1, 1);
    fail += w232_case("Mission neu geladen (Zaehler 6)", 6, 0x2C, 1, 0, 1, 1);
    /* Wrap 1..23: Kampagne immer Mission, Demo nie. */
    for (c = 1; c <= 23; c++) {
        w225_set((unsigned)c, 0x2C, 1, 0);
        if (!sb_in_mission()) { printf("W232 FAIL Mission ladezaehler=%d\n", c); fail++; }
        w225_set((unsigned)c, 0x2C, 1, 1);
        if (sb_in_mission()) { printf("W232 FAIL Titel-Demo ladezaehler=%d\n", c); fail++; }
    }
    w225_set(4, 0x2C, 1, 0);
    printf("W232 STATE-LOADCOUNT: Fehler=%d\n", fail);
    return fail;
}

/* ---- W260 MOUSE-WHEEL: Rad-Nachrichten der echten Subclass ----
 * Rasten werden nur mit Fokus und ohne Menue angenommen; offenes ESC-Menue
 * laesst das Rad dem Menue (hier: Gatter, im Client nimmt sb_ovl_wndproc
 * die Nachricht vorher); Maus frei (F10) bzw. Fokusverlust verwirft. */
static int w260_pend(int d) { return (int)g_wheel.pend[d]; }
int imouse_w260_selftest(void)
{
    int fail = 0, dx, dy, blocked;
    unsigned m, f = 5000;
#define W260(c, name) do { int ok_ = (c); printf("W260 %-52s %s\n", name, ok_ ? "OK" : "FAIL"); if (!ok_) fail++; } while (0)
    foreground = (HWND)(INT_PTR)1;
    w225_set(4, 0x2C, 1, 0); /* Mission */
    menu(0); g_want = 1; g_force = 0;
    event(IMOUSE_MSG_TEST_FOCUS, 1);
    imap_wheel_clear(&g_wheel);
    imouse_poll(&dx, &dy, &blocked);
    W260(g_captured && !blocked, "Mission gefangen, Maus nicht gesperrt");
    event(WM_MOUSEWHEEL, MAKEWPARAM(0, 120));
    W260(w260_pend(IMAP_WHEEL_UP) == 1 && w260_pend(IMAP_WHEEL_DOWN) == 0, "Raste hoch -> 1x WHEEL_UP");
    event(WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)(SHORT)-240));
    W260(w260_pend(IMAP_WHEEL_DOWN) == 2 && w260_pend(IMAP_WHEEL_UP) == 1, "2 Rasten runter -> 2x WHEEL_DOWN, hoch getrennt");
    event(WM_MOUSEHWHEEL, MAKEWPARAM(0, 120));
    event(WM_MOUSEHWHEEL, MAKEWPARAM(0, (WORD)(SHORT)-120));
    W260(w260_pend(IMAP_WHEEL_RIGHT) == 1 && w260_pend(IMAP_WHEEL_LEFT) == 1, "Kipprad rechts/links getrennt");
    m = imouse_wheel_mask(f, blocked);
    W260(m == 0xFu, "Impuls aller vier Richtungen im selben Frame");
    W260(imouse_wheel_mask(f, 0) == 0xFu, "gleicher Frame = gleiches Ergebnis");
    W260(imouse_wheel_mask(f + 1, 0) == 0xFu && imouse_wheel_mask(f + 2, 0) == 0 &&
         imouse_wheel_mask(f + 3, 0) == 0, "2 Frames gedrueckt, 2 Frames los");
    W260(imouse_wheel_mask(f + 4, 0) == (1u << IMAP_WHEEL_DOWN) &&
         imouse_wheel_mask(f + 8, 0) == 0, "2. Raste runter als eigener Impuls, dann Ruhe");
    f += 20;
    /* ESC-Menue offen: Rad gehoert dem Menue, nichts angestaut. */
    menu(1);
    event(WM_MOUSEWHEEL, MAKEWPARAM(0, 120));
    event(WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)(SHORT)-120));
    W260(w260_pend(IMAP_WHEEL_UP) == 0 && w260_pend(IMAP_WHEEL_DOWN) == 0, "ESC-Menue offen: keine Rasten fuers Spiel");
    menu(0);
    W260(imouse_wheel_mask(f, 0) == 0, "nach Menue: kein Nachfeuern");
    f += 10;
    /* Angestaute Rasten beim Menue-Oeffnen verwerfen. */
    event(WM_MOUSEWHEEL, MAKEWPARAM(0, 360));
    menu(1); menu(0);
    W260(w260_pend(IMAP_WHEEL_UP) == 0, "Menue-Oeffnen verwirft angestaute Rasten");
    /* F10: Maus frei in der Mission -> gesperrt, Rasten verworfen. */
    event(WM_KEYDOWN, VK_F10);
    imouse_poll(&dx, &dy, &blocked);
    event(WM_MOUSEWHEEL, MAKEWPARAM(0, 120));
    W260(!g_captured && blocked, "F10: Maus frei, Spiel-Eingabe gesperrt");
    W260(imouse_wheel_mask(f, blocked) == 0 && w260_pend(IMAP_WHEEL_UP) == 0, "F10 frei: Raste verworfen");
    event(WM_KEYDOWN, VK_F10);
    imouse_poll(&dx, &dy, &blocked);
    W260(g_captured && !blocked && imouse_wheel_mask(f + 1, blocked) == 0, "F10 wieder gefangen: kein Nachfeuern");
    f += 10;
    /* Fokusverlust: verwerfen + ohne Fokus nichts annehmen. */
    event(WM_MOUSEWHEEL, MAKEWPARAM(0, 120));
    event(IMOUSE_MSG_TEST_FOCUS, 0);
    W260(w260_pend(IMAP_WHEEL_UP) == 0, "Fokusverlust verwirft Rasten");
    event(WM_MOUSEWHEEL, MAKEWPARAM(0, 120));
    W260(w260_pend(IMAP_WHEEL_UP) == 0, "ohne Fokus keine Rasten");
    event(IMOUSE_MSG_TEST_FOCUS, 1);
    imap_wheel_clear(&g_wheel);
    printf("W260 MOUSE-WHEEL (Fenster): Fehler=%d\n", fail);
#undef W260
    return fail;
}

/* W299 REPLAY: Fokus-Klick (Fenster per Klick aktiviert) geht nicht ans Spiel. Nur Fenster-Nachrichten,
 * keine echte Maus, kein Fokuswechsel. */
int imouse_w299_selftest(void)
{
    int fail = 0, saved_eat = g_cfg.focus_click_eat, saved_cap = g_cfg.mouse_capture;
#define W299(c, name) do { if (!(c)) { printf("W299 FAIL: %s\n", name); fail++; } else { printf("W299 ok: %s\n", name); } } while (0)
    menu(0);
    g_cfg.focus_click_eat = 1;
    g_cfg.mouse_capture = 0; /* reine Nachrichten-Tasten, keine Fang-Logik */
    g_cfg.input_source = 1;
    event(IMOUSE_MSG_TEST_FOCUS, 1);
    imsg_clear();
    g_eat_arm = 0; g_eat_up = 0; g_ma_nc = 0;
    {
        unsigned n0 = g_eat_n;
        imouse_wndproc(g_mwnd, WM_MOUSEACTIVATE, (WPARAM)g_mwnd, MAKELPARAM(HTCLIENT, WM_LBUTTONDOWN));
        event(WM_ACTIVATEAPP, TRUE); event(WM_ACTIVATE, WA_CLICKACTIVE); event(WM_SETFOCUS, 0);
        event(WM_LBUTTONDOWN, MK_LBUTTON);
        W299(!g_kdown[VK_LBUTTON] && g_eat_n == n0 + 1, "Klick-Aktivierung: Druck verschluckt");
        event(WM_LBUTTONUP, 0);
        W299(!g_kdown[VK_LBUTTON] && g_eat_up == 0, "Klick-Aktivierung: Loslassen verschluckt");
        event(WM_LBUTTONDOWN, MK_LBUTTON);
        W299(g_kdown[VK_LBUTTON] && g_eat_n == n0 + 1, "naechster Klick geht ans Spiel");
        event(WM_LBUTTONUP, 0);
        W299(!g_kdown[VK_LBUTTON], "naechster Klick losgelassen");
    }
    /* Tastatur-Aktivierung (Alt-Tab zurueck): erster Klick ist ein echter Klick. */
    event(WM_ACTIVATE, WA_INACTIVE); event(WM_KILLFOCUS, 0);
    event(IMOUSE_MSG_TEST_FOCUS, 1);
    event(WM_ACTIVATE, WA_ACTIVE); event(WM_SETFOCUS, 0);
    event(WM_LBUTTONDOWN, MK_LBUTTON);
    W299(g_kdown[VK_LBUTTON], "Alt-Tab (WA_ACTIVE): erster Klick geht ans Spiel");
    event(WM_LBUTTONUP, 0);
    /* Klick auf Titel/Rahmen aktiviert: kein Client-Klick zu verschlucken. */
    imouse_wndproc(g_mwnd, WM_MOUSEACTIVATE, (WPARAM)g_mwnd, MAKELPARAM(HTCAPTION, WM_LBUTTONDOWN));
    event(WM_ACTIVATE, WA_CLICKACTIVE);
    event(WM_LBUTTONDOWN, MK_LBUTTON);
    W299(g_kdown[VK_LBUTTON], "Aktivierung ueber Titelleiste: Klick danach geht ans Spiel");
    event(WM_LBUTTONUP, 0);
    event(WM_ACTIVATE, WA_CLICKACTIVE);
    event(WM_NCLBUTTONDOWN, HTCAPTION);
    event(WM_LBUTTONDOWN, MK_LBUTTON);
    W299(g_kdown[VK_LBUTTON], "Rahmen-Klick verwirft die Sperre");
    event(WM_LBUTTONUP, 0);
    /* Rechte Taste: eigenes Loslassen, linke bleibt unberuehrt. */
    event(WM_ACTIVATE, WA_CLICKACTIVE);
    event(WM_RBUTTONDOWN, MK_RBUTTON);
    W299(!g_kdown[VK_RBUTTON] && g_eat_up == 2u, "Klick-Aktivierung rechts verschluckt");
    event(WM_LBUTTONDOWN, MK_LBUTTON);
    W299(g_kdown[VK_LBUTTON], "linke Taste danach normal");
    event(WM_LBUTTONUP, 0); event(WM_RBUTTONUP, 0);
    W299(!g_kdown[VK_LBUTTON] && !g_kdown[VK_RBUTTON] && g_eat_up == 0, "beide losgelassen");
    /* Seitentaste X2. */
    event(WM_ACTIVATE, WA_CLICKACTIVE);
    event(WM_XBUTTONDOWN, MAKEWPARAM(0, XBUTTON2));
    W299(!g_kdown[VK_XBUTTON2] && g_eat_up == 16u, "Klick-Aktivierung Seitentaste verschluckt");
    event(WM_XBUTTONUP, MAKEWPARAM(0, XBUTTON2));
    W299(g_eat_up == 0, "Seitentaste losgelassen");
    /* Zeitablauf: kommt der Klick erst spaeter, ist er ein echter Klick. */
    event(WM_ACTIVATE, WA_CLICKACTIVE);
    g_eat_arm -= IMOUSE_EAT_MS + 10u; /* simuliert: Aktivierung liegt > 1 s zurueck */
    event(WM_LBUTTONDOWN, MK_LBUTTON);
    W299(g_kdown[VK_LBUTTON], "Zeitablauf: spaeter Klick geht ans Spiel");
    event(WM_LBUTTONUP, 0);
    /* Fokusverlust verwirft die Sperre. */
    event(WM_ACTIVATE, WA_CLICKACTIVE);
    event(WM_ACTIVATE, WA_INACTIVE);
    event(IMOUSE_MSG_TEST_FOCUS, 1);
    event(WM_LBUTTONDOWN, MK_LBUTTON);
    W299(g_kdown[VK_LBUTTON], "Fokusverlust verwirft die Sperre");
    event(WM_LBUTTONUP, 0);
    /* Schalter aus: wie bisher. */
    g_cfg.focus_click_eat = 0;
    event(WM_ACTIVATE, WA_CLICKACTIVE);
    event(WM_LBUTTONDOWN, MK_LBUTTON);
    W299(g_kdown[VK_LBUTTON], "focus_click_eat=0: Klick-Aktivierung geht ans Spiel (bisher)");
    event(WM_LBUTTONUP, 0);
    imsg_clear();
    g_eat_arm = 0; g_eat_up = 0;
    g_cfg.focus_click_eat = saved_eat;
    g_cfg.mouse_capture = saved_cap;
    printf("W299 Fokus-Klick (Fenster): Fehler=%d\n", fail);
#undef W299
    return fail;
}

/* ---- W341 LOC-MOUSE: Fangen im LoC-Profil ----
 * Vorher las das Soll die SB-Zustandsadressen (im LoC-Profil Null-Seite) -> nie gefangen, Deltas 0.
 * Jetzt: LoC-Mission (loc_mouse_mission, hier Stub) -> gefangen und Raw-Deltas wirken; SB-Merkmale
 * zaehlen im LoC-Profil nicht; loc_mouse=0 = altes Verhalten; Menue/F10 wie in SB. */
int imouse_w341_selftest(void)
{
    extern int g_sba_loc;
    int fail = 0, dx, dy, blocked, save_loc = g_sba_loc;
    menu(0); g_want = 1; g_force = 0;
    g_cfg.loc_mouse = 1;
    event(IMOUSE_MSG_TEST_FOCUS, 1);
    g_sba_loc = 1;
    w225_set(4, 0x2C, 1, 0); /* SB-Mission sichtbar - im LoC-Profil ohne Bedeutung */
    test_loc_mission = 0;
    event(WM_TIMER, IMOUSE_TIMER_ID);
    fail += w225_reason("W341 LoC Karte/Lobby (SB-Merkmal Mission)", 0, "ausserhalb_mission");
    test_loc_mission = 1;
    event(WM_TIMER, IMOUSE_TIMER_ID);
    fail += w225_reason("W341 LoC Mission", 1, "mission");
    imouse_poll(&dx, &dy, &blocked);
    event(IMOUSE_MSG_TEST_MOVE, 0); /* leer */
    imouse_wndproc(g_mwnd, IMOUSE_MSG_TEST_MOVE, (WPARAM)(INT_PTR)12, (LPARAM)(INT_PTR)-5);
    imouse_poll(&dx, &dy, &blocked);
    if (dx != 12 || dy != -5 || blocked) {
        printf("W341 FAIL Deltas in der LoC-Mission dx=%d dy=%d blocked=%d (soll 12,-5,0)\n", dx, dy, blocked);
        fail++;
    } else {
        printf("W341 LoC Mission: Deltas kommen an (dx=%d dy=%d) OK\n", dx, dy);
    }
    menu(1); fail += w225_reason("W341 LoC Mission + eigenes Menue", 0, "menue");
    menu(0); fail += w225_reason("W341 LoC Mission nach Menue", 1, "mission");
    event(WM_KEYDOWN, VK_F10); fail += w225_reason("W341 LoC F10 frei", 0, "f10_frei");
    event(WM_KEYDOWN, VK_F10); fail += w225_reason("W341 LoC F10 zurueck", 1, "mission");
    g_cfg.loc_mouse = 0;
    event(WM_TIMER, IMOUSE_TIMER_ID);
    fail += w225_reason("W341 loc_mouse=0 (altes Verhalten)", 0, "ausserhalb_mission");
    g_cfg.loc_mouse = 1;
    test_loc_mission = 0;
    event(WM_TIMER, IMOUSE_TIMER_ID);
    fail += w225_reason("W341 LoC Missionsende", 0, "ausserhalb_mission");
    g_sba_loc = save_loc;
    event(WM_TIMER, IMOUSE_TIMER_ID);
    fail += w225_reason("W341 SB-Profil unveraendert (Mission)", 1, "mission");
    printf("W341 LOC-MOUSE: Fehler=%d\n", fail);
    return fail;
}

/* W436 LOC-EJECT (GitHub #76): kurzer Druck Umschalt+Entf ganz zwischen zwei Abfragen des Spiels (Down und Up kommen
 * als Fenster-Nachrichten vor dem naechsten Poll, Launcher-Weg input_source=1). Die naechste Abfrage sieht beide
 * Tasten gleichzeitig (Akkord -> Eject), das Folgebild auch noch (IMSG_MIN_FRAMES), danach ist alles los. Ebenso,
 * wenn Umschalt gehalten bleibt und nur Entf kurz getippt wird. Je Spieltick fragt LoC den SBC genau einmal ab
 * (LOCRBI-LAT "mehrere=0"), direkt danach entsteht der eigene Rahmen -> der Druck landet in einem Rahmen. */
int imouse_w436_selftest(void)
{
    int fail = 0, sh, de;
    unsigned f = 5000;
    int save_src = g_cfg.input_source;
    g_cfg.input_source = 1;
    imsg_clear();
    sh = imsg_key(VK_SHIFT, f);
    de = imsg_key(VK_DELETE, f);
    if (sh || de) { printf("W436 FAIL vorher gedrueckt (%d %d)\n", sh, de); fail++; }
    event(WM_KEYDOWN, VK_SHIFT);
    event(WM_KEYDOWN, VK_DELETE);
    event(WM_KEYUP, VK_DELETE);
    event(WM_KEYUP, VK_SHIFT);
    f++;
    sh = imsg_key(VK_SHIFT, f);
    de = imsg_key(VK_DELETE, f);
    if (!sh || !de) { printf("W436 FAIL kurzer Akkord nicht in der naechsten Abfrage (%d %d)\n", sh, de); fail++; }
    sh = imsg_key(VK_SHIFT, f + 1);
    de = imsg_key(VK_DELETE, f + 1);
    if (!sh || !de) { printf("W436 FAIL kurzer Akkord fehlt im Folgebild (%d %d)\n", sh, de); fail++; }
    sh = imsg_key(VK_SHIFT, f + 2);
    de = imsg_key(VK_DELETE, f + 2);
    if (sh || de) { printf("W436 FAIL Akkord klemmt (%d %d)\n", sh, de); fail++; }
    event(WM_KEYDOWN, VK_SHIFT); /* Umschalt gehalten, Entf kurz zwischen zwei Abfragen */
    sh = imsg_key(VK_SHIFT, f + 3);
    event(WM_KEYDOWN, VK_DELETE);
    event(WM_KEYUP, VK_DELETE);
    sh = imsg_key(VK_SHIFT, f + 4);
    de = imsg_key(VK_DELETE, f + 4);
    if (!sh || !de) { printf("W436 FAIL Entf-Tipp bei gehaltenem Umschalt verloren (%d %d)\n", sh, de); fail++; }
    event(WM_KEYUP, VK_SHIFT);
    imsg_clear();
    g_cfg.input_source = save_src;
    printf("W436 LOC-EJECT kurzer Druck (Fenster-Nachrichten): Fehler=%d\n", fail);
    return fail;
}

/* ---- W542 ISSUE-127: Alt+Tab und Kippschalter ----
 * Fokusverlust loest gedrueckte Tasten (imsg_clear), die Rast der Kippschalter bi34-38 (imap_toggles_apply, tog_latch)
 * bleibt. Nachgestellt mit den echten Nachrichten des Alt+Tab (Alt gedrueckt, Fokus weg, zurueck, Alt los), Minimieren
 * und einer beim Wegwechseln gehaltenen Schalter-Taste; je Poll derselbe Tastenweg wie hook_XInputGetState (key_down:
 * Fenster-Nachrichten, nur mit Fokus). Beide Tipp-Modi (key_tap_queue 0/1). Nur simulierte Nachrichten. */
static unsigned w542_f;
static int w542_key(int vk, void *ctx)
{
    int down;
    (void)ctx;
    down = imsg_key(vk, w542_f);
    if (down && g_cfg.input_focus_only && !imouse_has_focus()) down = 0;
    return down;
}
static unsigned w542_poll(imap_state_t *st, uint16_t *bits)
{
    imap_block_t blk;
    imap_snap_t snap;
    w542_f++;
    if (g_cfg.key_tap_queue) itap_poll_begin();
    memset(&blk, 0, sizeof blk);
    memset(&snap, 0, sizeof snap);
    snap.key = w542_key;
    imap_toggles_apply(&blk, st, &snap);
    *bits = (uint16_t)((blk.buttons[34 / 16] >> (34 % 16)) & 0x1Fu);
    return st->tog_latch;
}
static int w542_expect(const char *step, imap_state_t *st, unsigned want, int polls)
{
    int fail = 0, k;
    for (k = 0; k < polls; k++) {
        uint16_t bits = 0;
        unsigned l = w542_poll(st, &bits);
        if (l != want || bits != want) {
            printf("W542 FAIL %s (Poll %d): Rast=0x%02X Bits=0x%02X, erwartet 0x%02X\n", step, k, l, bits, want);
            fail++;
            break;
        }
    }
    return fail;
}
int imouse_w542_selftest(void)
{
    int fail = 0, tq;
    int save_src = g_cfg.input_source, save_tq = g_cfg.key_tap_queue, save_fo = g_cfg.input_focus_only;
    g_cfg.input_source = 1;
    g_cfg.input_focus_only = 1;
    for (tq = 0; tq <= 1; tq++) {
        imap_state_t st;
        g_cfg.key_tap_queue = tq;
        memset(&st, 0, sizeof st);
        event(WM_SETFOCUS, 0);
        imsg_clear();
        fail += w542_expect("Start", &st, 0x00u, 2);
        event(WM_KEYDOWN, '1'); event(WM_KEYUP, '1');         /* Tipp zwischen zwei Polls */
        fail += w542_expect("Tipp 1 rastet", &st, 0x01u, 3);
        event(WM_KEYDOWN, '3');                                /* 3 bleibt gedrueckt */
        fail += w542_expect("3 gedrueckt", &st, 0x05u, 2);
        /* Alt+Tab weg (Reihenfolge wie Windows), 3 noch gedrueckt */
        imouse_wndproc(g_mwnd, WM_SYSKEYDOWN, VK_MENU, 0x20000000);
        event(WM_ACTIVATE, WA_INACTIVE); event(WM_KILLFOCUS, 0); event(WM_ACTIVATEAPP, 0);
        fail += w542_expect("Alt+Tab weg", &st, 0x05u, 4);
        /* zurueck, Alt und 3 erst danach los */
        event(WM_ACTIVATEAPP, 1); event(WM_ACTIVATE, WA_ACTIVE); event(WM_SETFOCUS, 0);
        imouse_wndproc(g_mwnd, WM_SYSKEYUP, VK_MENU, (LPARAM)0xC0000001u);
        event(WM_KEYUP, '3');
        fail += w542_expect("Alt+Tab zurueck", &st, 0x05u, 4);
        /* Minimieren und Wiederherstellen */
        minimized = 1; event(WM_SIZE, SIZE_MINIMIZED); event(WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 1)); event(WM_KILLFOCUS, 0);
        fail += w542_expect("minimiert", &st, 0x05u, 3);
        minimized = 0; event(WM_SIZE, SIZE_RESTORED); event(WM_ACTIVATE, WA_ACTIVE); event(WM_SETFOCUS, 0);
        fail += w542_expect("wiederhergestellt", &st, 0x05u, 3);
        /* Gegenprobe: Schalter wirken nach der Rueckkehr wie vorher */
        event(WM_KEYDOWN, '1'); event(WM_KEYUP, '1');
        fail += w542_expect("Tipp 1 nach Rueckkehr = AUS", &st, 0x04u, 3);
        event(WM_KEYDOWN, '5');
        fail += w542_expect("5 gedrueckt", &st, 0x14u, 1);
        event(WM_KILLFOCUS, 0);                              /* 5 gedrueckt beim Wegwechseln: einmal AN, kein Nachklappen */
        event(WM_SETFOCUS, 0);
        fail += w542_expect("5 beim Wegwechseln gedrueckt", &st, 0x14u, 3);
        event(WM_KEYUP, '5');
        fail += w542_expect("5 los nach Rueckkehr", &st, 0x14u, 2);
        imsg_clear();
    }
    g_cfg.input_source = save_src; g_cfg.key_tap_queue = save_tq; g_cfg.input_focus_only = save_fo;
    printf("W542 ISSUE-127 Alt+Tab haelt Kippschalter-Rast: Fehler=%d\n", fail);
    return fail;
}

/* ---- W552 ISSUE-127B: Kippschalter mit Zustand an Geraeten (Joystick/HOTAS, Pad, Original-Controller) ----
 * Simuliertes Geraet (kein echtes Geraet, keine Aufzeichnung): Schalter 1 = JOY0:B1, 2 = PAD:A, 3 = SBC:bi36,
 * 4 = nur Taste F4 (ohne Geraet), 5 = JOY0:B5. Ein Schalter oben = Taste gedrueckt, solange er oben steht.
 * Fokuswechsel ueber die echten Fenster-Nachrichten (input_mouse.c), Poll wie hook_XInputGetState: Profil-Abbildung,
 * imap_toggle_dev_eval (tog_blind = input_focus_only und kein Fokus), imap_toggles_apply, Hilfen ohne tog_lvlchg.
 * nb = Geraet meldet ohne Fokus "neutral" (XInput/Hersteller-Software, Annahme fuer die Nachstellung),
 * Overlay = ESC-Menue (Pad/Joystick werden nicht gelesen), Chat = imap_snap_block_ui. hold = toggle_dev_hold. */
typedef struct {
    int sw[5];              /* Schalter 1..5 physisch oben */
    int joy, pad, sbc;      /* Geraet verbunden */
    int nb;                 /* ohne Fokus neutral */
    int chat;               /* Chatzeile offen */
} w552_dev_t;
static const char kW552Prof[] =
    "bi34 = KEY:F1, JOY0:B1\n"
    "bi35 = PAD:A\n"
    "bi36 = SBC:bi36\n"
    "bi37 = KEY:F4\n"
    "bi38 = JOY0:B5\n";
static imap_key_fn w552_keyfn = w542_key;
static uint8_t w552_k[256]; /* w552_same: Tastenstand direkt (gleich fuer beide Durchlaeufe) */
static int w552_keystub(int vk, void *ctx)
{
    (void)ctx;
    return vk > 0 && vk < 256 && w552_k[vk];
}
static void w552_snap(imap_snap_t *s, const w552_dev_t *d)
{
    int nb = d->nb && !imouse_has_focus(), k;
    memset(s, 0, sizeof *s);
    s->key = w552_keyfn;
    s->frame = w542_f;
    for (k = 0; k < IMAP_JOY_MAX; k++) s->joy[k].pov[0] = s->joy[k].pov[1] = -1;
    if (d->joy && !overlay) {
        s->joy_mask = 1u;
        if (!nb && d->sw[0]) s->joy[0].btn[0] |= 1u;
        if (!nb && d->sw[4]) s->joy[0].btn[0] |= 1u << 4;
    }
    if (d->pad && !overlay) {
        s->pad_present = 1;
        if (!nb && d->sw[1]) s->pad.buttons = IMAP_PAD_A;
    }
    if (d->sbc) {
        s->sbc_present = 1;
        if (!nb && d->sw[2]) s->sbc[2] = (uint16_t)(1u << (36 - 32));
    }
    if (d->chat) imap_snap_block_ui(s);
}
typedef struct {
    unsigned chg, assist, bits, latch;
} w552_res_t;
static w552_res_t w552_poll(const imap_profile_t *p, imap_state_t *st, const w552_dev_t *d, int hold)
{
    imap_block_t blk;
    imap_snap_t s;
    w552_res_t r;
    w542_f++;
    if (g_cfg.key_tap_queue) itap_poll_begin();
    w552_snap(&s, d);
    imap_profile_apply(&blk, st, p, &s);
    if (hold) {
        s.tog_blind = g_cfg.input_focus_only && !imouse_has_focus();
        imap_toggle_dev_eval(p, st, &s);
    }
    r.chg = imap_toggles_apply(&blk, st, &s);
    r.assist = r.chg & ~(unsigned)st->tog_lvlchg;
    r.bits = (unsigned)((blk.buttons[34 / 16] >> (34 % 16)) & 0x1Fu);
    r.latch = st->tog_latch;
    return r;
}
/* n Polls; alle muessen Rast == Bits == want haben. chg_sum = ODER der Aenderungen (Netz: nur echte Wechsel). */
static int w552_expect(const char *tag, const char *step, const imap_profile_t *p, imap_state_t *st,
                       const w552_dev_t *d, int hold, unsigned want, int polls, unsigned *chg_sum)
{
    int k;
    for (k = 0; k < polls; k++) {
        w552_res_t r = w552_poll(p, st, d, hold);
        if (chg_sum) *chg_sum |= r.chg;
        if (r.latch != want || r.bits != want) {
            printf("W552 FAIL %s %s (Poll %d): Rast=0x%02X Bits=0x%02X, erwartet 0x%02X\n", tag, step, k, r.latch,
                   r.bits, want);
            return 1;
        }
    }
    return 0;
}
static void w552_alttab_away(void)
{
    imouse_wndproc(g_mwnd, WM_SYSKEYDOWN, VK_MENU, 0x20000000);
    event(WM_ACTIVATE, WA_INACTIVE); event(WM_KILLFOCUS, 0); event(WM_ACTIVATEAPP, 0);
}
static void w552_alttab_back(void)
{
    event(WM_ACTIVATEAPP, 1); event(WM_ACTIVATE, WA_ACTIVE); event(WM_SETFOCUS, 0);
    imouse_wndproc(g_mwnd, WM_SYSKEYUP, VK_MENU, (LPARAM)0xC0000001u);
}
static void w552_min(int on)
{
    minimized = on;
    if (on) { event(WM_SIZE, SIZE_MINIMIZED); event(WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 1)); event(WM_KILLFOCUS, 0); }
    else { event(WM_SIZE, SIZE_RESTORED); event(WM_ACTIVATE, WA_ACTIVE); event(WM_SETFOCUS, 0); }
}
static void w552_dev_init(w552_dev_t *d)
{
    memset(d, 0, sizeof *d);
    d->joy = d->pad = d->sbc = 1;
}
static const char *const kW552Steps[5] = { "Alt+Tab", "Minimieren", "ESC-Menue", "Chat", "Geraet weg/da" };
static void w552_step_on(int step, w552_dev_t *d)
{
    if (step == 0) w552_alttab_away();
    if (step == 1) w552_min(1);
    if (step == 2) overlay = 1;
    if (step == 3) d->chat = 1;
    if (step == 4) d->joy = d->pad = d->sbc = 0;
}
static void w552_step_off(int step, w552_dev_t *d)
{
    if (step == 0) w552_alttab_back();
    if (step == 1) w552_min(0);
    if (step == 2) overlay = 0;
    if (step == 3) d->chat = 0;
    if (step == 4) d->joy = d->pad = d->sbc = 1;
}
/* Taster (umschalten, Standard): ein Schalter mit Zustand rastet beim Hochklappen; Fokus/Menue/Chat/Geraeteausfall
 * duerfen ihn nicht mehr umklappen. hold = 0: Gegenprobe alt (Ursache: Pegel faellt weg -> neue Flanke). */
static int w552_edge(const imap_profile_t *p, int hold, int *old_flips)
{
    imap_state_t st;
    w552_dev_t d;
    unsigned cs;
    int fail = 0, flips = 0, step, k;
    const char *tag = hold ? "Taster" : "Taster-alt";
    imap_state_init(&st);
    w552_dev_init(&d);
    d.nb = 1;
    event(WM_SETFOCUS, 0);
    imsg_clear();
    fail += w552_expect(tag, "Start", p, &st, &d, hold, 0x00u, 2, NULL);
    d.sw[0] = d.sw[1] = d.sw[2] = d.sw[4] = 1; /* vier Geraete-Schalter hoch */
    fail += w552_expect(tag, "hochgeklappt", p, &st, &d, hold, 0x17u, 3, NULL);
    for (step = 0; step < 5; step++) {
        w552_res_t a;
        w552_step_on(step, &d);
        for (k = 0; k < 4; k++) (void)w552_poll(p, &st, &d, hold);
        w552_step_off(step, &d);
        a = w552_poll(p, &st, &d, hold);
        for (k = 0; k < 3; k++) (void)w552_poll(p, &st, &d, hold);
        if (a.latch != 0x17u) flips++;
        if (hold) {
            cs = 0;
            fail += w552_expect(tag, kW552Steps[step], p, &st, &d, hold, 0x17u, 2, &cs);
            if (cs) {
                printf("W552 FAIL %s %s: Aenderung 0x%02X ohne Schalterbewegung\n", tag, kW552Steps[step], cs);
                fail++;
            }
        }
        st.tog_latch = 0x17u; /* alt: fuer den naechsten Schritt wieder AN (Gegenprobe zaehlt nur das Kippen) */
    }
    if (hold) {
        /* Taster-Semantik bleibt: Runterklappen aendert nichts, naechstes Hochklappen klappt um; Taste F4 rastet. */
        d.sw[0] = 0;
        fail += w552_expect(tag, "1 runter", p, &st, &d, hold, 0x17u, 2, NULL);
        d.sw[0] = 1;
        fail += w552_expect(tag, "1 wieder hoch = AUS", p, &st, &d, hold, 0x16u, 2, NULL);
        event(WM_KEYDOWN, VK_F4); event(WM_KEYUP, VK_F4);
        fail += w552_expect(tag, "Taste F4 rastet 4", p, &st, &d, hold, 0x1Eu, 3, NULL);
        /* Fokus weg, waehrend weg Schalter 2 runter und wieder hoch (Geraet live): zaehlt nicht (ohne Fokus). */
        w552_alttab_away();
        d.nb = 0;
        d.sw[1] = 0;
        (void)w552_poll(p, &st, &d, hold);
        d.sw[1] = 1;
        (void)w552_poll(p, &st, &d, hold);
        w552_alttab_back();
        fail += w552_expect(tag, "ohne Fokus bewegt (zurueck in Stellung)", p, &st, &d, hold, 0x1Eu, 2, NULL);
        /* Waehrend weg runtergeklappt und unten gelassen: beim Zurueckkommen keine Flanke, naechstes Hoch klappt. */
        w552_alttab_away();
        d.sw[4] = 0;
        (void)w552_poll(p, &st, &d, hold);
        w552_alttab_back();
        fail += w552_expect(tag, "ohne Fokus runter", p, &st, &d, hold, 0x1Eu, 2, NULL);
        d.sw[4] = 1;
        fail += w552_expect(tag, "5 hoch nach Rueckkehr = AUS", p, &st, &d, hold, 0x0Eu, 2, NULL);
    }
    *old_flips = flips;
    return fail;
}
/* Schalter (Zustand): Rast folgt dem Geraet; Fokus/Menue/Chat/Geraeteausfall ohne Bewegung aendern nichts,
 * eine Bewegung waehrend der Abwesenheit wird beim Zurueckkommen genau einmal uebernommen. */
static int w552_level(const imap_profile_t *p)
{
    imap_state_t st;
    w552_dev_t d;
    unsigned cs;
    int fail = 0, step;
    const char *tag = "Zustand";
    w552_res_t r;
    imap_state_init(&st);
    w552_dev_init(&d);
    d.nb = 1;
    event(WM_SETFOCUS, 0);
    imsg_clear();
    fail += w552_expect(tag, "Start", p, &st, &d, 1, 0x00u, 2, NULL);
    d.sw[0] = d.sw[1] = d.sw[2] = d.sw[4] = 1;
    r = w552_poll(p, &st, &d, 1);
    if (r.latch != 0x17u || r.chg != 0x17u || r.assist != 0) {
        printf("W552 FAIL Zustand hoch: Rast=0x%02X chg=0x%02X Hilfe=0x%02X\n", r.latch, r.chg, r.assist);
        fail++;
    }
    for (step = 0; step < 5; step++) {
        cs = 0;
        w552_step_on(step, &d);
        fail += w552_expect(tag, kW552Steps[step], p, &st, &d, 1, 0x17u, 4, &cs);
        w552_step_off(step, &d);
        fail += w552_expect(tag, kW552Steps[step], p, &st, &d, 1, 0x17u, 3, &cs);
        if (cs) {
            printf("W552 FAIL Zustand %s: Aenderung 0x%02X ohne Bewegung\n", kW552Steps[step], cs);
            fail++;
        }
    }
    /* Bewegung ohne Fokus: Schalter 1 und 2 runter, waehrend weg -> beim Zurueckkommen genau einmal AUS. */
    w552_alttab_away();
    d.nb = 0;
    d.sw[0] = d.sw[1] = 0;
    cs = 0;
    fail += w552_expect(tag, "ohne Fokus runter (zaehlt noch nicht)", p, &st, &d, 1, 0x17u, 3, &cs);
    w552_alttab_back();
    r = w552_poll(p, &st, &d, 1);
    if (r.latch != 0x14u || r.chg != 0x03u || r.assist != 0 || cs) {
        printf("W552 FAIL Zustand Rueckkehr: Rast=0x%02X chg=0x%02X Hilfe=0x%02X vorher=0x%02X\n", r.latch, r.chg,
               r.assist, cs);
        fail++;
    }
    cs = 0;
    fail += w552_expect(tag, "nach Rueckkehr", p, &st, &d, 1, 0x14u, 3, &cs);
    if (cs) {
        printf("W552 FAIL Zustand: Nachklappen 0x%02X\n", cs);
        fail++;
    }
    /* Live: runter = AUS, hoch = AN (wie der Original-Controller). */
    d.sw[2] = 0;
    fail += w552_expect(tag, "3 runter", p, &st, &d, 1, 0x10u, 2, NULL);
    d.sw[2] = 1;
    fail += w552_expect(tag, "3 hoch", p, &st, &d, 1, 0x14u, 2, NULL);
    /* Taste klappt um wie bisher; das Geraet uebernimmt erst bei der naechsten Bewegung. */
    event(WM_KEYDOWN, '5'); event(WM_KEYUP, '5');
    fail += w552_expect(tag, "Taste 5 klappt AUS", p, &st, &d, 1, 0x04u, 3, NULL);
    d.sw[4] = 0;
    fail += w552_expect(tag, "5 runter (schon AUS)", p, &st, &d, 1, 0x04u, 2, NULL);
    d.sw[4] = 1;
    fail += w552_expect(tag, "5 hoch = AN", p, &st, &d, 1, 0x14u, 2, NULL);
    /* Geraet weg, Schalter waehrenddessen bewegt, Geraet wieder da: neuer Zustand einmal uebernommen. */
    d.joy = 0;
    d.sw[4] = 0;
    d.sw[0] = 1;
    fail += w552_expect(tag, "Joystick weg", p, &st, &d, 1, 0x14u, 3, NULL);
    d.joy = 1;
    fail += w552_expect(tag, "Joystick wieder da", p, &st, &d, 1, 0x05u, 3, NULL);
    /* Schalter 4 (nur Taste, kein Geraet) bleibt Taster, auch mit tog.state. */
    event(WM_KEYDOWN, VK_F4); event(WM_KEYUP, VK_F4);
    fail += w552_expect(tag, "4 nur Taste rastet", p, &st, &d, 1, 0x0Du, 3, NULL);
    return fail;
}
/* LoC-Schalterpruefung (W451) mit Geraeten: Taster -> Hilfe legt wie bisher neu um; Zustand -> keine Hilfe, der
 * Spieler klappt runter/hoch wie am Original. v = simulierte Spielwerte (Cockpit +0x214/+0x220/+0x224). */
static int w552_loc(const imap_profile_t *pe, const imap_profile_t *pl)
{
    int fail = 0, mode;
    for (mode = 0; mode < 2; mode++) {
        const imap_profile_t *p = mode ? pl : pe;
        const char *tag = mode ? "Zustand" : "Taster";
        imap_state_t st;
        imap_loctog_t t;
        imap_loctog_view_t v;
        w552_dev_t d;
        w552_res_t r;
        unsigned refl_sum = 0, rf;
        uint16_t b2;
        int k;
        imap_state_init(&st);
        memset(&t, 0, sizeof t);
        memset(&v, 0, sizeof v);
        w552_dev_init(&d);
        event(WM_SETFOCUS, 0);
        imsg_clear();
        d.sw[0] = 1; /* Schalter 1 oben (vor dem Eject eingeschaltet) */
        (void)w552_poll(p, &st, &d, 1);
        /* Eject -> neuer VT: Pruefung laeuft, Schalter steht noch oben -> Zustand 4 (blinkt rot). Alt+Tab dazwischen. */
        v.valid = 1; v.phase = 1; v.sub = 1; v.st[0] = 4;
        w552_alttab_away();
        for (k = 0; k < 6; k++) {
            if (k == 3) w552_alttab_back();
            r = w552_poll(p, &st, &d, 1);
            b2 = (uint16_t)(r.bits << 2);
            refl_sum |= imap_loctog_step(&t, &v, &st.tog_latch, r.assist, &b2);
        }
        if (refl_sum || !(st.tog_latch & 1)) {
            printf("W552 FAIL LoC %s: Alt+Tab im Zustand 4 Rast=0x%02X neu=0x%02X\n", tag, st.tog_latch, refl_sum);
            fail++;
        }
        /* Spieler klappt runter ... */
        d.sw[0] = 0;
        r = w552_poll(p, &st, &d, 1);
        b2 = (uint16_t)(r.bits << 2);
        rf = imap_loctog_step(&t, &v, &st.tog_latch, r.assist, &b2);
        if (mode == 1 && (rf || (st.tog_latch & 1) || r.assist || (b2 & 4))) {
            printf("W552 FAIL LoC Zustand: runter Rast=0x%02X Hilfe=0x%02X neu=0x%02X\n", st.tog_latch, r.assist, rf);
            fail++;
        }
        if (mode == 0 && (rf || !(st.tog_latch & 1))) {
            printf("W552 FAIL LoC Taster: runter aendert Rast=0x%02X\n", st.tog_latch);
            fail++;
        }
        if (mode == 1) v.st[0] = 0; /* Spiel sieht AUS */
        /* ... und wieder hoch. */
        d.sw[0] = 1;
        r = w552_poll(p, &st, &d, 1);
        b2 = (uint16_t)(r.bits << 2);
        rf = imap_loctog_step(&t, &v, &st.tog_latch, r.assist, &b2);
        if (mode == 1 && (rf || !(st.tog_latch & 1) || !(b2 & 4))) {
            printf("W552 FAIL LoC Zustand: hoch Rast=0x%02X Bit=%d neu=0x%02X\n", st.tog_latch, (b2 & 4) != 0, rf);
            fail++;
        }
        if (mode == 0 && (rf != 1 || !(st.tog_latch & 1) || (b2 & 4))) {
            printf("W552 FAIL LoC Taster: Hochklappen im Zustand 4 legt nicht neu um (Rast=0x%02X neu=0x%02X)\n",
                   st.tog_latch, rf);
            fail++;
        }
    }
    return fail;
}
/* Bitgleich: ohne Geraete-Ausfall und mit Fokus ist Taster-neu == alt; ohne Geraete-Quelle immer (auch mit Fokus-
 * wechseln). Tasten direkt (w552_keystub), damit beide Durchlaeufe denselben Stand sehen. */
static int w552_same(const imap_profile_t *p, int focus_noise)
{
    imap_state_t a, b;
    w552_dev_t d;
    unsigned x = 0x5520127u;
    int k, fail = 0;
    imap_state_init(&a);
    imap_state_init(&b);
    w552_dev_init(&d);
    memset(w552_k, 0, sizeof w552_k);
    w552_keyfn = w552_keystub;
    event(WM_SETFOCUS, 0);
    imsg_clear();
    for (k = 0; k < 4000; k++) {
        w552_res_t ra, rb;
        x = x * 1103515245u + 12345u;
        switch ((x >> 16) % 9u) {
        case 0: d.sw[(x >> 8) % 5u] ^= 1; break;
        case 1: w552_k['1' + (x >> 8) % 5u] = 1; break;
        case 2: w552_k['1' + (x >> 8) % 5u] = 0; break;
        case 3: w552_k[VK_F4] ^= 1; break;
        case 4: if (focus_noise) { if ((x >> 9) & 1) w552_alttab_away(); else w552_alttab_back(); } break;
        default: break;
        }
        ra = w552_poll(p, &a, &d, 0);
        rb = w552_poll(p, &b, &d, 1);
        if (ra.bits != rb.bits || ra.latch != rb.latch || ra.chg != rb.chg) {
            printf("W552 FAIL bitgleich (Poll %d): alt 0x%02X/0x%02X neu 0x%02X/0x%02X\n", k, ra.bits, ra.chg,
                   rb.bits, rb.chg);
            fail++;
            break;
        }
    }
    w552_keyfn = w542_key;
    w552_alttab_back();
    imsg_clear();
    return fail;
}
int imouse_w552_selftest(void)
{
    imap_profile_t pe, pl, pk;
    int fail = 0, tq, flips_old = 0, flips_new = 0;
    int save_src = g_cfg.input_source, save_tq = g_cfg.key_tap_queue, save_fo = g_cfg.input_focus_only;
    char txt[512], txe[512];
    g_cfg.input_source = 1;
    g_cfg.input_focus_only = 1;
    _snprintf_s(txt, sizeof txt, _TRUNCATE, "%s[toggles]\ntog.state = 1,2,3,5\n", kW552Prof);
    /* W558: SBC:bi36 ist ein Original-Controller-Kippschalter und waere seitdem automatisch "Schalter (Zustand)" -
     * der Taster-Teil prueft ihn daher mit ausdruecklicher Wahl "Taster" (tog.pulse). */
    _snprintf_s(txe, sizeof txe, _TRUNCATE, "%s[toggles]\ntog.pulse = 3\n", kW552Prof);
    if (imap_profile_parse(txe, "w552e", &pe) != 0 || imap_profile_parse(txt, "w552l", &pl) != 0 ||
        imap_profile_parse("bi34 = KEY:F1\nbi37 = KEY:F4\n", "w552k", &pk) != 0) {
        printf("W552 FAIL Profile\n");
        return 1;
    }
    if (pe.tog_state != 0 || pl.tog_state != 0x17u || imap_profile_equal(&pe, &pl) == 0) {
        printf("W552 FAIL tog.state (%u/%u)\n", pe.tog_state, pl.tog_state);
        fail++;
    }
    for (tq = 0; tq <= 1; tq++) {
        int f;
        g_cfg.key_tap_queue = tq;
        fail += w552_edge(&pe, 0, &f); /* Gegenprobe alt: zaehlt nur Kipper */
        flips_old += f;
        fail += w552_edge(&pe, 1, &f);
        flips_new += f;
        fail += w552_level(&pl);
        fail += w552_loc(&pe, &pl);
        fail += w552_same(&pe, 0);
        fail += w552_same(&pk, 1);
        overlay = 0;
        imsg_clear();
    }
    /* Ursache nachgestellt: alt kippt in allen fuenf Faellen (je Tipp-Modus) einen gehaltenen Geraete-Schalter. */
    if (flips_old != 10) {
        printf("W552 FAIL Gegenprobe alt: %d/10 Faelle gekippt\n", flips_old);
        fail++;
    }
    if (flips_new != 0) {
        printf("W552 FAIL neu: %d Faelle gekippt\n", flips_new);
        fail++;
    }
    g_cfg.input_source = save_src; g_cfg.key_tap_queue = save_tq; g_cfg.input_focus_only = save_fo;
    printf("W552 ISSUE-127B Geraete-Kippschalter (Taster/Zustand, Fokus/Minimieren/Menue/Chat/Geraet, LoC): "
           "alt gekippt %d/10, neu %d, Fehler=%d\n", flips_old, flips_new, fail);
    return fail;
}

/* ---- W558 SBC-TOGGLES: Original-Controller-Kippschalter (Chat, Report-Aussetzer, Standard "Schalter mit Zustand") ----
 * Nur simulierte Geraete und Nachrichten, Fixture-Datei fixtures/sbc/w558_gap.sbc, keine Aufzeichnung.
 * A Chat (Nutzerentscheid): Chatzeile pausiert nur die Tastatur (imap_snap_block_keys + imsg_clear_kbd wie
 *   chat_open/chat_close) - Maus, Pad, Joystick und Original-Controller (Achse, Knopf, Kippschalter) wirken weiter,
 *   keine klemmende Taste, Tastatur-Rast unveraendert. Gegenprobe alt (imap_snap_block_ui) sperrt die Geraete.
 * B Report-Aussetzer (sbc_usb_hold_step, Fixture mit "gap"): 1 und 60 Abfragen sowie fehlerhafte Reports halten
 *   Kippschalter/Tuner, > 2 s wie bisher (kein Geraet). Gegenprobe alt (hold_ms = 0) faellt auf AUS.
 * C Belegungsquelle Original-Controller: SBC:bi34..38 auf einem Kippschalter -> automatisch "Schalter (Zustand)",
 *   ausser tog.pulse waehlt "Taster"; SBC-Taster (bi3) bleibt Taster. */
#include "input_sbc_usb.h"
#include "sbc_fixture.h"
static const char kW558Prof[] =
    "bi0 = KEY:SPACE\n"
    "bi1 = PAD:A\n"
    "bi2 = JOY0:B2\n"
    "bi3 = SBC:bi3\n"
    "bi4 = MOUSE:LEFT\n"
    "bi34 = KEY:F1, SBC:bi34\n"
    "bi35 = JOY0:B5\n"
    "bi36 = PAD:B\n"
    "aim_x = JOY0:X\n"
    "rot = PAD:RX\n"
    "pedal_r = KEY:W\n"
    "gear.up = KEY:E\n"
    "gear.down = KEY:Q\n";
typedef struct {
    int pad_a, pad_b, pad_rx, joy_b2, joy_b5, joy_x, sbc_b3, sbc_t34; /* Geraete-Stand */
    int chat, old;                                                   /* Chat offen, alt = W437-Sperre */
} w558_dev_t;
static int w558_mouse_vk(int vk) { return imsg_key(vk, w542_f); } /* Maustasten aus den Fenster-Nachrichten */
static imap_block_t w558_poll(const imap_profile_t *p, imap_state_t *st, const w558_dev_t *d)
{
    imap_block_t blk;
    imap_snap_t s;
    int k;
    w542_f++;
    if (g_cfg.key_tap_queue) itap_poll_begin();
    memset(&s, 0, sizeof s);
    s.key = w542_key;
    s.frame = w542_f;
    s.mouse_buttons = 1;
    s.real_vk = w558_mouse_vk;
    for (k = 0; k < IMAP_JOY_MAX; k++) s.joy[k].pov[0] = s.joy[k].pov[1] = -1;
    s.pad_present = 1;
    if (d->pad_a) s.pad.buttons |= IMAP_PAD_A;
    if (d->pad_b) s.pad.buttons |= IMAP_PAD_B;
    s.pad.rx = (short)d->pad_rx;
    s.joy_mask = 1u;
    if (d->joy_b2) s.joy[0].btn[0] |= 1u << 1;
    if (d->joy_b5) s.joy[0].btn[0] |= 1u << 4;
    s.joy[0].axis[0] = (int16_t)d->joy_x;
    s.sbc_present = 1;
    if (d->sbc_b3) s.sbc[0] |= 1u << 3;
    if (d->sbc_t34) s.sbc[2] |= 1u << (34 - 32);
    if (d->chat && d->old) imap_snap_block_ui(&s);
    else if (d->chat) imap_snap_block_keys(&s);
    imap_profile_apply(&blk, st, p, &s);
    imap_toggle_dev_eval(p, st, &s);
    (void)imap_toggles_apply(&blk, st, &s);
    return blk;
}
#define W558_BIT(b, bi) (((b).buttons[(bi) / 16] >> ((bi) % 16)) & 1u)
static int w558_chat(const imap_profile_t *p, int old, int *dev_live)
{
    imap_state_t st;
    w558_dev_t d;
    imap_block_t b;
    int fail = 0, k, live = 0;
    unsigned gear0;
    const char *tag = old ? "Chat-alt" : "Chat";
    imap_state_init(&st);
    memset(&d, 0, sizeof d);
    d.old = old;
    event(WM_SETFOCUS, 0);
    imsg_clear();
    /* Vor dem Chat: Leertaste + W gehalten, Taste 5 rastet Schalter 5, Maustaste links gehalten. */
    event(WM_KEYDOWN, VK_SPACE); event(WM_KEYDOWN, 'W');
    event(WM_KEYDOWN, '5'); event(WM_KEYUP, '5');
    event(WM_LBUTTONDOWN, 0);
    for (k = 0; k < 3; k++) b = w558_poll(p, &st, &d);
    if (!W558_BIT(b, 0) || b.pedal_r == 0 || !W558_BIT(b, 4) || !(st.tog_latch & 0x10u)) {
        printf("W558 FAIL %s vorher: bi0=%u pedal_r=%u Maus=%u Rast=0x%02X\n", tag, W558_BIT(b, 0), b.pedal_r,
               W558_BIT(b, 4), st.tog_latch);
        fail++;
    }
    gear0 = b.gear;
    /* Chat oeffnen (chat_open: nur Tastatur loesen bzw. alt alles), Leertaste/W bleiben physisch unten. */
    if (old) imsg_clear(); else imsg_clear_kbd();
    d.chat = 1;
    /* Beim Tippen: Geraete bewegen, Original-Controller-Kippschalter hoch, Joystick-Schalter hoch, Tasten tippen. */
    d.pad_a = 1; d.pad_rx = 30000; d.joy_b2 = 1; d.joy_x = -30000; d.sbc_b3 = 1; d.sbc_t34 = 1; d.joy_b5 = 1;
    event(WM_KEYDOWN, '3'); event(WM_KEYUP, '3'); event(WM_KEYDOWN, 'E'); event(WM_KEYUP, 'E');
    for (k = 0; k < 4; k++) b = w558_poll(p, &st, &d);
    if (W558_BIT(b, 1) && W558_BIT(b, 2) && W558_BIT(b, 3) && b.rot_lever > 0 && b.aiming_x < 0x40) live = 1;
    if (!old) {
        if (W558_BIT(b, 0) || b.pedal_r != 0 || b.gear != gear0) {
            printf("W558 FAIL %s: Tastatur nicht pausiert (bi0=%u pedal_r=%u Gang %u statt %u)\n", tag, W558_BIT(b, 0),
                   b.pedal_r, b.gear, gear0);
            fail++;
        }
        if (!live) {
            printf("W558 FAIL %s: Geraete nicht live (Pad A=%u Joy B2=%u SBC bi3=%u rot=%d aim_x=0x%02X)\n", tag,
                   W558_BIT(b, 1), W558_BIT(b, 2), W558_BIT(b, 3), (int)b.rot_lever, b.aiming_x);
            fail++;
        }
        if (!W558_BIT(b, 4)) {
            printf("W558 FAIL %s: Maustaste beim Oeffnen geloest\n", tag);
            fail++;
        }
        /* Kippschalter: 1 = SBC-Schalter (automatisch Zustand) AN, 2 = Joystick-Taster AN, 3 per Tippen NICHT,
         * 5 = Tastatur-Rast unveraendert AN. */
        if (st.tog_latch != 0x13u || ((b.buttons[2] >> 2) & 0x1Fu) != 0x13u) {
            printf("W558 FAIL %s: Kippschalter Rast=0x%02X Bits=0x%02X, erwartet 0x13\n", tag, st.tog_latch,
                   (unsigned)((b.buttons[2] >> 2) & 0x1Fu));
            fail++;
        }
        /* Original-Controller-Kippschalter beim Tippen runter: Zustand folgt sofort (Geraet live). */
        d.sbc_t34 = 0;
        b = w558_poll(p, &st, &d);
        if (st.tog_latch != 0x12u) {
            printf("W558 FAIL %s: SBC-Schalter runter beim Tippen Rast=0x%02X\n", tag, st.tog_latch);
            fail++;
        }
        d.sbc_t34 = 1;
        b = w558_poll(p, &st, &d);
    }
    /* Chat schliessen (chat_close loest wieder nur die Tastatur); Leertaste/W wurden beim Tippen losgelassen. */
    event(WM_KEYUP, VK_SPACE); event(WM_KEYUP, 'W');
    if (old) imsg_clear(); else imsg_clear_kbd();
    d.chat = 0;
    for (k = 0; k < 3; k++) b = w558_poll(p, &st, &d);
    if (W558_BIT(b, 0) || b.pedal_r != 0) {
        printf("W558 FAIL %s: Taste klemmt nach dem Chat (bi0=%u pedal_r=%u)\n", tag, W558_BIT(b, 0), b.pedal_r);
        fail++;
    }
    if (!old && (!W558_BIT(b, 4) || !(st.tog_latch & 0x10u) || (st.tog_latch & 0x04u))) {
        printf("W558 FAIL %s nachher: Maus=%u Rast=0x%02X\n", tag, W558_BIT(b, 4), st.tog_latch);
        fail++;
    }
    event(WM_LBUTTONUP, 0);
    imsg_clear();
    *dev_live = live;
    return fail;
}
static int w558_find_fixture(char *path, size_t cap)
{
    FILE *f = NULL;
    char exe[384], *sep;
    _snprintf_s(path, cap, _TRUNCATE, "fixtures/sbc/w558_gap.sbc");
    if (fopen_s(&f, path, "r") == 0 && f) { fclose(f); return 1; }
    if (GetModuleFileNameA(NULL, exe, sizeof exe) && (sep = strrchr(exe, '\\')) != NULL) {
        *sep = '\0';
        _snprintf_s(path, cap, _TRUNCATE, "%s/../../fixtures/sbc/w558_gap.sbc", exe);
        if (fopen_s(&f, path, "r") == 0 && f) { fclose(f); return 1; }
    }
    return 0;
}
/* Fixture abspielen (60 Abfragen/s), fehlerhafte Reports bei f30..f39 eingestreut. Rueckgabe Fehler; *off = Abfragen
 * mit Kippschaltern AUS waehrend der Aussetzer <= 2 s. */
static int w558_gap(const sbc_fixture_t *fx0, unsigned hold_ms, int *off, sbc_hold_t *out)
{
    sbc_fixture_t fx = *fx0;
    sbc_hold_t h;
    unsigned f;
    int fail = 0, n_off = 0;
    memset(&h, 0, sizeof h);
    for (f = 0; f < 300; f++) {
        uint64_t ms = (uint64_t)f * 1000u / 60u;
        unsigned idx = 0;
        sbc_state_t st;
        uint8_t raw[26];
        int have = 0, r, tog;
        memset(&st, 0, sizeof st);
        if (sbc_fixture_at(&fx, f, ms, NULL, &idx) && !fx.e[idx].gap) {
            memcpy(raw, fx.e[idx].raw, sizeof raw);
            if (f >= 85 && f < 95) raw[1] = 0x00; /* fehlerhafter Report (Laenge) */
            have = sbc_usb_parse_report(raw, &st) == SBC_OK;
        }
        r = sbc_usb_hold_step(&h, have, &st, ms, hold_ms);
        tog = r ? (int)((st.buttons[2] >> 2) & 0x1Fu) : 0;
        /* Soll: Kippschalter 1 und 3 an (0x05), Tuner 5; im langen Aussetzer (f100..f249) bis 2 s nach seinem Beginn
         * (erste Abfrage ohne Report f100 = 1666 ms) gehalten. */
        if (f < 100 || f >= 250 || ms <= 1666u + 2000u) {
            if (tog != 0x05) n_off++;
            if (hold_ms && (tog != 0x05 || st.tuner != 5)) {
                printf("W558 FAIL Aussetzer f=%u: Kippschalter 0x%02X Tuner %u\n", f, tog, st.tuner);
                fail++;
                break;
            }
            if (hold_ms && !have && (st.buttons[0] || st.buttons[1] || st.aiming_x != 0x80 || st.gear != 0 ||
                                     st.pedal_r)) {
                printf("W558 FAIL Aussetzer f=%u: nicht neutral (Taster/Achsen/Gang)\n", f);
                fail++;
                break;
            }
        } else if (hold_ms && (r || tog)) {
            printf("W558 FAIL langer Aussetzer f=%u (%llu ms): noch gehalten\n", f, (unsigned long long)ms);
            fail++;
            break;
        }
    }
    *off = n_off;
    if (out) *out = h;
    return fail;
}
static int w558_auto(void)
{
    static const struct { const char *txt; unsigned autom, eff; } kc[] = {
        { "bi34 = SBC:bi34\n", 0x01u, 0x01u },
        { "bi35 = SBC:TOGOXYGEN\nbi38 = KEY:F5, SBC:togvtloc\n", 0x12u, 0x12u },
        { "bi36 = KEY:F3+SBC:bi36\n", 0x04u, 0x04u },
        { "bi34 = SBC:bi3\nbi35 = PAD:A\nbi36 = JOY0:B1\nbi37 = KEY:F4\n", 0x00u, 0x00u },
        { "bi34 = SBC:bi34\n[toggles]\ntog.pulse = 1\n", 0x01u, 0x00u },
        { "bi34 = SBC:bi34\nbi35 = JOY0:B5\n[toggles]\ntog.state = 2\n", 0x01u, 0x03u },
        { "bi35 = SBC:bi34\n", 0x02u, 0x02u }, /* Schalter 1 des Controllers auf Kippschalter 2 */
    };
    imap_profile_t p, q;
    unsigned i;
    int fail = 0;
    for (i = 0; i < sizeof kc / sizeof kc[0]; i++) {
        if (imap_profile_parse(kc[i].txt, "w558a", &p) != 0 || imap_tog_auto_mask(&p) != kc[i].autom ||
            imap_tog_state_eff(&p) != kc[i].eff) {
            printf("W558 FAIL Auto-Zustand Fall %u: auto=0x%02X wirksam=0x%02X, erwartet 0x%02X/0x%02X\n", i,
                   imap_tog_auto_mask(&p), imap_tog_state_eff(&p), kc[i].autom, kc[i].eff);
            fail++;
        }
    }
    if (imap_profile_parse("bi34 = SBC:bi34\n", "a", &p) != 0 ||
        imap_profile_parse("bi34 = SBC:bi34\n[toggles]\ntog.pulse = 1\n", "b", &q) != 0 ||
        imap_profile_equal(&p, &q) == 0 || p.tog_pulse != 0 || q.tog_pulse != 1u) {
        printf("W558 FAIL tog.pulse Profilzeile/Vergleich\n");
        fail++;
    }
    /* Verhalten: Original-Controller-Kippschalter 1 hoch/runter/hoch. Automatisch: AN/AUS/AN (wie am Original).
     * Ausdruecklich Taster: AN/AN/AUS (jedes zweite Umlegen). */
    {
        static const unsigned want[2][3] = { { 1u, 0u, 1u }, { 1u, 1u, 0u } };
        int m;
        for (m = 0; m < 2; m++) {
            imap_state_t st;
            w558_dev_t d;
            int k;
            (void)imap_profile_parse(m ? "bi34 = SBC:bi34\n[toggles]\ntog.pulse = 1\n" : "bi34 = SBC:bi34\n", "c",
                                     &p);
            imap_state_init(&st);
            memset(&d, 0, sizeof d);
            event(WM_SETFOCUS, 0);
            imsg_clear();
            for (k = 0; k < 3; k++) {
                d.sbc_t34 = (k != 1);
                (void)w558_poll(&p, &st, &d);
                (void)w558_poll(&p, &st, &d);
                if ((st.tog_latch & 1u) != want[m][k]) {
                    printf("W558 FAIL %s Schritt %d: Rast=0x%02X\n", m ? "Taster (tog.pulse)" : "automatisch Zustand",
                           k, st.tog_latch);
                    fail++;
                }
            }
        }
    }
    return fail;
}
int imouse_w558_selftest(void)
{
    imap_profile_t p;
    sbc_fixture_t fx;
    sbc_hold_t h;
    char path[512];
    int fail = 0, tq, live_new = 0, live_old = 0, off_new = 0, off_old = 0, l;
    int save_src = g_cfg.input_source, save_tq = g_cfg.key_tap_queue, save_fo = g_cfg.input_focus_only;
    g_cfg.input_source = 1;
    g_cfg.input_focus_only = 1;
    if (imap_profile_parse(kW558Prof, "w558", &p) != 0 || imap_tog_state_eff(&p) != 0x01u) {
        printf("W558 FAIL Profil (wirksam 0x%02X)\n", imap_tog_state_eff(&p));
        return 1;
    }
    for (tq = 0; tq <= 1; tq++) {
        g_cfg.key_tap_queue = tq;
        fail += w558_chat(&p, 0, &l);
        live_new += l;
        fail += w558_chat(&p, 1, &l);
        live_old += l;
    }
    if (live_new != 2 || live_old != 0) {
        printf("W558 FAIL Chat: Geraete live neu %d/2, alt %d/0\n", live_new, live_old);
        fail++;
    }
    if (!w558_find_fixture(path, sizeof path) || sbc_fixture_load(path, &fx) != 0) {
        printf("W558 FAIL Fixture w558_gap.sbc nicht gefunden/geladen\n");
        fail++;
    } else {
        unsigned i, ngap = 0;
        for (i = 0; i < fx.n; i++) ngap += fx.e[i].gap != 0;
        if (ngap != 3) {
            printf("W558 FAIL Fixture: %u gap-Eintraege, erwartet 3\n", ngap);
            fail++;
        }
        fail += w558_gap(&fx, 2000u, &off_new, &h);
        if (off_new != 0 || h.gaps != 3 || h.expired != 1 || h.held < 61u + 10u) {
            printf("W558 FAIL Aussetzer: AUS %d, Aussetzer %u, abgelaufen %u, gehalten %u\n", off_new, h.gaps,
                   h.expired, h.held);
            fail++;
        }
        fail += w558_gap(&fx, 0u, &off_old, NULL);
        if (off_old < 61 + 10) {
            printf("W558 FAIL Gegenprobe alt: nur %d Abfragen AUS\n", off_old);
            fail++;
        }
        printf("W558 Aussetzer: 1/60 Abfragen + 10 fehlerhafte Reports gehalten (%u Abfragen), > 2 s wie bisher, "
               "alt AUS in %d Abfragen\n", h.held, off_old);
        sbc_fixture_free(&fx);
    }
    { /* Seltene Abfragen (Ladephase: 3 s keine Abfrage, dann Aussetzer): die 2 s zaehlen ab Beginn des Aussetzers. */
        sbc_hold_t hs;
        sbc_state_t st, ok;
        memset(&hs, 0, sizeof hs);
        memset(&ok, 0, sizeof ok);
        ok.buttons[2] = 0x14u;
        ok.tuner = 5;
        st = ok;
        if (sbc_usb_hold_step(&hs, 1, &st, 0u, 2000u) != 1 ||
            sbc_usb_hold_step(&hs, 0, &st, 3000u, 2000u) != 1 || st.buttons[2] != 0x14u ||
            sbc_usb_hold_step(&hs, 0, &st, 5000u, 2000u) != 1 || st.buttons[2] != 0x14u ||
            sbc_usb_hold_step(&hs, 0, &st, 5001u, 2000u) != 0 || hs.expired != 1u ||
            (st = ok, sbc_usb_hold_step(&hs, 1, &st, 6000u, 2000u)) != 1 ||
            sbc_usb_hold_step(&hs, 0, &st, 6100u, 2000u) != 1 || st.buttons[2] != 0x14u) {
            printf("W558 FAIL seltene Abfragen: Aussetzer-Beginn falsch gemessen\n");
            fail++;
        }
    }
    fail += w558_auto();
    g_cfg.input_source = save_src; g_cfg.key_tap_queue = save_tq; g_cfg.input_focus_only = save_fo;
    imsg_clear();
    printf("W558 SBC-TOGGLES (Chat nur Tastatur, Report-Aussetzer, Original-Controller = Schalter mit Zustand): "
           "Geraete im Chat live neu %d/2 alt %d, Fehler=%d\n", live_new, live_old, fail);
    return fail;
}
