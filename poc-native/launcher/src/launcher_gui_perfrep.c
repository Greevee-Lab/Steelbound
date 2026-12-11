/* launcher_gui_perfrep.c - W768 PERF-REPORT: Launcher-Frage "anonyme Leistungsberichte" (eigene, zweite Zustimmung),
 * Schalter, Vorschau und Versand.
 *
 * Zustimmung unabhaengig von der Netzwerkstatistik (W496) und den Absturzberichten: eigene Frage nach jener (gleiche
 * Bauart, "Yes" Standard-Knopf, Esc/Fenster zu = "No" fuer jetzt, hoechstens noch einmal fragen), nur mit Stufe
 * "Mit steelnet verbinden". Standard aus: bis zur Antwort startet das Spiel mit perf_report=0 (nichts messen, nichts
 * behalten). Schalter + Knopf "Preview" auf Optionen > Karte Datenordner (gilt fuer beide Spiele).
 *
 * Stufen im Start-Set (SB und LoC): perf_report=0 aus, 1 sammeln (Vorschau noch nicht gesehen: niemand sendet),
 * 2 sammeln und senden. Vor dem ersten Senden zeigt der Launcher genau die Zeilen, die rausgehen wuerden (lesbar,
 * alle Felder, sbpr_preview) - beim naechsten Launcher-Start von selbst (eigenes Fenster, der Launcher ist dann vorn),
 * jederzeit per Knopf. Abschalten loescht Warteschlange und Versand-Ablage (lprq_forget), das Spiel loescht beim
 * naechsten Start ebenfalls (sb_perfrep.c).
 *
 * user.cfg: launcher_perf_report (fehlt = nie beantwortet, 0, 1), launcher_perf_report_dismiss, launcher_perf_report_seen.
 * Shots/Selbsttest beruehren nie die echten Ordner (prq_real_dirs). Quelltext ASCII. */
#include "launcher_gui_int.h"
#include "sb_perfrep_core.h"

#define PRQ_KEY "launcher_perf_report"
#define PRQ_DISMISS_KEY "launcher_perf_report_dismiss"
#define PRQ_SEEN_KEY "launcher_perf_report_seen"
#define PRQ_X (CX0 + 8)
#define PRQ_W (CW - 16)
#define PRQ_Y (CY0 + 56)
#define PRQ_H 312
#define PRQ_YES_W 280
#define PRQ_NO_W 160
#define IDPR_TEXT 730
#define IDPR_CLOSE 731
#define IDPR_SEND 732
#define IDPR_OFF 733

int g_prq_cfg = -1;      /* -1 nie beantwortet, 0 nein, 1 ja */
int g_prq_dismiss = 0;
int g_prq_seen = 0;      /* 1 = Vorschau eines echten Berichts gesehen (erst dann wird gesendet) */
int g_prq_open = 0;      /* Frage sichtbar */
int g_prq_asked_now = 0;
unsigned g_prq_boot_ms;  /* Launcher-Start bis Fenster (ms), fuer den Bericht */
int g_prq_test_dir;      /* Selbsttest: prq_logs liefert g_prq_test_logs */
int g_prq_test;          /* Selbsttest W768: Frage auch im Selbsttest zulassen */
char g_prq_test_logs[1200];

int prq_should_ask(int cfg, int dismiss, int steel, int upd_ask, int nrq_open)
{
    return cfg < 0 && dismiss < 2 && steel && !upd_ask && !nrq_open;
}

int prq_consent(void) { return g_prq_cfg == 1; }

/* 0 aus, 1 sammeln (Vorschau fehlt), 2 sammeln und senden */
int prq_level(void) { return !prq_consent() ? 0 : g_prq_seen ? 2 : 1; }

static int prq_real_dirs(void) { return g_o.shot == 0 && !g_ucfg_test[0]; }

/* Ausgabeordner des Clients (Logs, UTF-8); 0 = nicht verfuegbar (Shots/Selbsttest ohne Testordner) */
int prq_logs(char *logs, size_t cap)
{
    logs[0] = 0;
    if (g_prq_test_dir) {
        strcpy_s(logs, cap, g_prq_test_logs);
        return logs[0] != 0;
    }
    if (!prq_real_dirs()) return 0;
    ld_dirs(g_client_dir, NULL, logs, NULL, cap);
    return logs[0] != 0;
}

/* ";perf_report=N" (immer, auch 0: ein alter Wert zaehlt nicht) und mit Zustimmung die Startdauer des Launchers */
void prq_set_append(char *set, size_t cap)
{
    size_t k = strlen(set);
    int lv = prq_level();
    _snprintf_s(set + k, cap - k, _TRUNCATE, "%sperf_report=%d", k ? ";" : "", lv);
    if (lv && g_prq_boot_ms) {
        k = strlen(set);
        _snprintf_s(set + k, cap - k, _TRUNCATE, ";perf_lboot=%u", g_prq_boot_ms);
    }
}

/* Launcher-Start bis Fenster sichtbar (einmal, nach ShowWindow) */
void prq_note_boot(void)
{
    FILETIME c, e, k, u, now;
    ULARGE_INTEGER a, b;
    if (g_prq_boot_ms || !GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return;
    GetSystemTimeAsFileTime(&now);
    a.LowPart = c.dwLowDateTime;
    a.HighPart = c.dwHighDateTime;
    b.LowPart = now.dwLowDateTime;
    b.HighPart = now.dwHighDateTime;
    if (b.QuadPart > a.QuadPart && b.QuadPart - a.QuadPart < 6000000000ull) g_prq_boot_ms = (unsigned)((b.QuadPart - a.QuadPart) / 10000ull);
}

static void prq_forget(void)
{
    char logs[1200];
    if (prq_logs(logs, sizeof logs)) lprq_forget(logs);
}

void prq_load(void)
{
    char up[1200], line[256];
    FILE *f = NULL;
    g_prq_cfg = -1;
    g_prq_dismiss = 0;
    g_prq_seen = 0;
    user_cfg_path(up, sizeof up);
    if (u8_fopen_s(&f, up, "r") == 0 && f) {
        while (fgets(line, sizeof line, f)) { /* letzte Zeile gewinnt */
            if (strncmp(line, PRQ_KEY "=", sizeof PRQ_KEY) == 0) {
                const char *v = line + sizeof PRQ_KEY;
                g_prq_cfg = v[0] == '1' ? 1 : v[0] == '0' ? 0 : -1;
            } else if (strncmp(line, PRQ_DISMISS_KEY "=", sizeof PRQ_DISMISS_KEY) == 0) {
                int d = atoi(line + sizeof PRQ_DISMISS_KEY);
                g_prq_dismiss = d < 0 ? 0 : d > 9 ? 9 : d;
            } else if (strncmp(line, PRQ_SEEN_KEY "=", sizeof PRQ_SEEN_KEY) == 0) {
                g_prq_seen = line[sizeof PRQ_SEEN_KEY] == '1';
            }
        }
        fclose(f);
    }
    if (g_prq_cfg != 1) prq_forget(); /* ohne Zustimmung nichts liegen lassen */
}

void prq_set(int yes)
{
    g_prq_cfg = yes ? 1 : 0;
    onl_save_key(PRQ_KEY, g_prq_cfg); /* Shots/Selbsttest: nie geschrieben */
    if (!g_prq_cfg) prq_forget();
    if (ctl(ID_LSET_PERF)) ui_set_checked(ID_LSET_PERF, g_prq_cfg == 1);
    if (g_prq_cfg) nrq_flush_kick();
}

static void prq_mark_seen(void)
{
    if (g_prq_seen) return;
    g_prq_seen = 1;
    onl_save_key(PRQ_SEEN_KEY, 1);
}

/* ------------------------------------------------------------------ Frage */
static void prq_show(int on)
{
    g_prq_open = on;
    if (!g_hwnd) return;
    ui_refresh_visibility();
    if (on && ctl(ID_PRQ_YES) && g_o.shot == 0) SetFocus(ctl(ID_PRQ_YES)); /* eigenes Fenster, kein Fensterwechsel */
    redraw_all();
}

/* nach der Frage zur Netzwerkstatistik; danach die Frage nach dem Original-Controller (W629) */
void prq_eval(void)
{
    if (g_prq_open || g_nrq_open) return;
    if (!g_prq_test && (g_o.shot != 0 || g_in_gui_selftest)) { /* Shots/andere Selbsttests unberuehrt */
        sbcq_eval();
        return;
    }
    if (!g_prq_asked_now && prq_should_ask(g_prq_cfg, g_prq_dismiss, netm_get() == NETM_STEEL, g_upd_ask, g_nrq_open)) {
        g_prq_asked_now = 1;
        prq_show(1);
        return;
    }
    sbcq_eval();
}

static void prq_answer(int yes)
{
    prq_set(yes);
    set_status_k(LT(yes ? "gui.prq_done_yes" : "gui.prq_done_no"), 1);
    prq_show(0);
    sbcq_eval();
}

void prq_dismiss(void)
{
    if (!g_prq_open) return;
    g_prq_dismiss++;
    onl_save_key(PRQ_DISMISS_KEY, g_prq_dismiss);
    g_prq_open = 0;
    if (g_hwnd) {
        ui_refresh_visibility();
        redraw_all();
    }
    if (g_hwnd && g_o.shot == 0) sbcq_eval();
}

void prq_build(HWND w)
{
    int by = PRQ_Y + PRQ_H - 52;
    mk(w, K_ACCENT, ID_PRQ_YES, P_PLAY, PRQ_X + PRQ_W - 22 - PRQ_YES_W, by, PRQ_YES_W, 34, LT("gui.prq_yes"), 0);
    mk(w, K_BTN, ID_PRQ_NO, P_PLAY, PRQ_X + PRQ_W - 22 - PRQ_YES_W - 12 - PRQ_NO_W, by, PRQ_NO_W, 34, LT("gui.prq_no"), 0);
}

/* Optionen > Karte Datenordner: Schalter + Vorschau (unter der Zeile mit dem Ordner), y = Oberkante der Karte */
void prq_build_lset(HWND w, int x, int y, int cw)
{
    mk(w, K_TOGGLE, ID_LSET_PERF, P_LSET, x + 18, y + 80, cw - 36 - 124, 28, LT("gui.lset_perf"), 0);
    mk(w, K_BTN, ID_LSET_PERFPV, P_LSET, x + cw - 18 - 112, y + 81, 112, 26, LT("gui.lset_perf_pv"), 0);
    ui_set_checked(ID_LSET_PERF, g_prq_cfg == 1);
}

void prq_relabel(void)
{
    if (ctl(ID_PRQ_YES)) ui_settext(ctl(ID_PRQ_YES), LT("gui.prq_yes"));
    if (ctl(ID_PRQ_NO)) ui_settext(ctl(ID_PRQ_NO), LT("gui.prq_no"));
    if (ctl(ID_LSET_PERF)) ui_settext(ctl(ID_LSET_PERF), LT("gui.lset_perf"));
    if (ctl(ID_LSET_PERFPV)) ui_settext(ctl(ID_LSET_PERFPV), LT("gui.lset_perf_pv"));
}

/* offen = nur die beiden Knoepfe (und Fenster-Knoepfe); -1 = keine Aussage */
int prq_visible(int id)
{
    if (id == ID_PRQ_YES || id == ID_PRQ_NO) return g_prq_open;
    if (!g_prq_open || id == ID_CLOSE || id == ID_MIN) return -1;
    return 0;
}

void prq_paint(void)
{
    if (!g_prq_open) return;
    L_fill(0, TITLE_H, WIN_W, WIN_H - TITLE_H, C_DIALOG, 235, 0);
    L_fill(PRQ_X, PRQ_Y, PRQ_W, PRQ_H, C_DIALOG, 255, 12);
    card(PRQ_X, PRQ_Y, PRQ_W, PRQ_H, LT("gui.prq_title"));
    label(F_SMALL, LT("gui.prq_text"), PRQ_X + 22, PRQ_Y + 50, PRQ_W - 44, PRQ_H - 50 - 70, C_TEXT);
}

/* ------------------------------------------------------------------ Vorschau */
/* Genau die Zeilen, die gesendet wuerden (Ablage + Warteschlange, neueste SBPR_Q), je lesbar; *n = Zahl der Berichte.
 * Zeilen ohne gueltige Vorschau (nicht bitgleich) erscheinen roh - nichts geht raus, das hier nicht steht. */
int prq_preview_text(char *out, size_t cap, int *n_out)
{
    char logs[1200];
    char (*q)[2200] = (char (*)[2200])calloc(SBPR_Q, 2200);
    char *pv = (char *)malloc(16384);
    size_t k = 0;
    int n = 0, i;
    if (n_out) *n_out = 0;
    out[0] = 0;
    if (!q || !pv) {
        free(q);
        free(pv);
        return 0;
    }
    if (prq_logs(logs, sizeof logs)) n = lprq_lines(logs, q, SBPR_Q);
    if (!n) {
        _snprintf_s(out, cap, _TRUNCATE, "%s", LT("gui.prv_none"));
    } else {
        k = (size_t)_snprintf_s(out, cap, _TRUNCATE, "%s\r\n\r\n", LT("gui.prv_head"));
        for (i = 0; i < n && k < cap; i++) {
            int l = sbpr_preview(q[i], pv, 16384);
            int w = _snprintf_s(out + k, cap - k, _TRUNCATE, "%s%s\r\n", i ? "\r\n----------------------------------------\r\n\r\n" : "",
                                l > 0 ? pv : q[i]);
            if (w < 0) break;
            k += (size_t)w;
        }
    }
    if (n_out) *n_out = n;
    SecureZeroMemory(q, (size_t)SBPR_Q * 2200);
    free(q);
    free(pv);
    return (int)strlen(out);
}

/* Zeilenenden fuer das EDIT-Feld: einzelne LF (Sprachdatei) -> CRLF */
static void prv_crlf(const char *in, char *out, size_t cap)
{
    size_t k = 0;
    for (; *in && k + 2 < cap; in++) {
        if (*in == 0x0A && (k == 0 || out[k - 1] != 0x0D)) out[k++] = 0x0D;
        out[k++] = *in;
    }
    out[k] = 0;
}

static int g_prv_done, g_prv_mode, g_prv_choice;
static HFONT g_prv_font;

static LRESULT CALLBACK prv_proc(HWND hd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wp) == IDPR_CLOSE || LOWORD(wp) == IDCANCEL) g_prv_done = 1;
        if (LOWORD(wp) == IDPR_SEND) {
            g_prv_choice = 1;
            g_prv_done = 1;
        }
        if (LOWORD(wp) == IDPR_OFF) {
            g_prv_choice = -1;
            g_prv_done = 1;
        }
        return 0;
    case WM_DRAWITEM:
        draw_item((const DRAWITEMSTRUCT *)lp);
        return TRUE;
    case WM_CTLCOLORSTATIC:
        return ctlcolor((HDC)wp, (HWND)lp, 1);
    case WM_ERASEBKGND: {
        RECT r;
        HBRUSH b = CreateSolidBrush(C_DIALOG);
        GetClientRect(hd, &r);
        FillRect((HDC)wp, &r, b);
        DeleteObject(b);
        return 1;
    }
    case WM_TIMER:
        if (wp == 9 && g_prv_mode != 0) { /* Selbsttest: gleich wieder schliessen */
            KillTimer(hd, 9);
            SendMessageW(hd, WM_COMMAND, MAKEWPARAM(IDPR_CLOSE, BN_CLICKED), 0);
        }
        return 0;
    case WM_CLOSE:
        g_prv_done = 1;
        return 0;
    }
    return DefWindowProcW(hd, msg, wp, lp);
}

/* Vorschau-Fenster. mode 0 = normal, 2 = Selbsttest (ausserhalb, ohne Aktivierung, schliesst sich). gate = 1: vor dem
 * ersten Senden (Knoepfe "Send reports" / "Turn off"), sonst "Close" (+ "Send now", wenn Berichte liegen und die
 * Vorschau noch fehlte). Rueckgabe 1 = senden, -1 = abschalten, 0 = geschlossen. */
int prq_preview_modal(int mode, int gate)
{
    static int reg;
    HWND hd, ed;
    RECT rc = { 0, 0, 0, 0 };
    MSG msg;
    int ui_mark = g_ui_n, n = 0;
    DWORD exs = mode ? (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW) : 0;
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    char *txt = (char *)malloc(40000), *crlf = (char *)malloc(44000);
    wchar_t *wt = (wchar_t *)malloc(40000 * sizeof(wchar_t)), title[96];
    if (!txt || !wt || !crlf) {
        free(txt);
        free(wt);
        free(crlf);
        return 0;
    }
    if (!reg) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = prv_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"SbPerfPreview";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClassW(&wc);
        reg = 1;
    }
    prq_preview_text(txt, 40000, &n);
    prv_crlf(txt, crlf, 44000);
    u8_to_w(crlf, wt, 40000);
    free(crlf);
    g_prv_done = 0;
    g_prv_mode = mode;
    g_prv_choice = 0;
    rc.right = SX(720);
    rc.bottom = SX(560);
    AdjustWindowRectEx(&rc, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, exs);
    if (mode) {
        offscreen_pos(&x, &y);
    } else if (g_hwnd) {
        RECT pr;
        GetWindowRect(g_hwnd, &pr);
        x = pr.left + ((pr.right - pr.left) - (rc.right - rc.left)) / 2;
        y = pr.top + ((pr.bottom - pr.top) - (rc.bottom - rc.top)) / 2;
    }
    u8_to_w(LT("gui.prv_title"), title, 96);
    hd = CreateWindowExW(exs, L"SbPerfPreview", title, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, x, y,
                         rc.right - rc.left, rc.bottom - rc.top, g_hwnd, NULL, GetModuleHandleW(NULL), NULL);
    if (!hd) {
        free(txt);
        free(wt);
        return 0;
    }
    {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    }
    /* lesbarer, rollbarer Text (nur lesen): genau der Inhalt der Berichte */
    ed = CreateWindowExW(0, L"EDIT", wt, WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                         SX(16), SX(14), SX(688), SX(482), hd, (HMENU)(INT_PTR)IDPR_TEXT, GetModuleHandleW(NULL), NULL);
    if (!g_prv_font)
        g_prv_font = CreateFontW(-SX(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY,
                                 FIXED_PITCH | FF_MODERN, L"Consolas");
    if (ed && g_prv_font) SendMessageW(ed, WM_SETFONT, (WPARAM)g_prv_font, TRUE);
    if (gate && n) {
        mk(hd, K_ACCENT, IDPR_SEND, PG_DIALOG, 704 - 200, 510, 200, 32, LT("gui.prv_send"), WS_VISIBLE);
        mk(hd, K_BTN, IDPR_OFF, PG_DIALOG, 704 - 200 - 12 - 160, 510, 160, 32, LT("gui.prv_off"), WS_VISIBLE);
    } else {
        mk(hd, K_ACCENT, IDPR_CLOSE, PG_DIALOG, 704 - 120, 510, 120, 32, LT("gui.btn_close"), WS_VISIBLE);
    }
    if (g_hwnd) EnableWindow(g_hwnd, FALSE);
    if (mode) {
        ShowWindow(hd, SW_SHOWNOACTIVATE);
        SetTimer(hd, 9, 30, NULL);
    } else {
        ShowWindow(hd, SW_SHOW);
        SetFocus(bctl(hd, gate && n ? IDPR_SEND : IDPR_CLOSE));
    }
    UpdateWindow(hd);
    while (!g_prv_done && GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(hd, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_hwnd) EnableWindow(g_hwnd, TRUE);
    DestroyWindow(hd);
    g_ui_n = ui_mark;
    SecureZeroMemory(txt, 40000);
    free(txt);
    free(wt);
    if (n && mode == 0) prq_mark_seen(); /* ein echter Bericht wurde gezeigt: ab jetzt darf gesendet werden */
    return g_prv_choice;
}

/* Knopf "Preview" bzw. Start: Vorschau zeigen und Wahl umsetzen */
void prq_preview_run(int gate)
{
    int r = prq_preview_modal(g_o.shot != 0 || g_in_gui_selftest ? 2 : 0, gate);
    if (r < 0) {
        prq_set(0);
        set_status_k(LT("gui.prq_done_no"), 1);
    } else if (prq_level() == 2) {
        nrq_flush_kick();
    }
}

/* Launcher-Start (echter Fensterbetrieb): Zustimmung, aber noch keine Vorschau und Berichte liegen -> Vorschau zeigen,
 * bevor irgendetwas gesendet wird (eigenes Fenster, kein Fokuswechsel zu anderen Programmen). */
void prq_gate_eval(void)
{
    char logs[1200];
    if (!prq_consent() || g_prq_seen || g_prq_open || g_nrq_open || !g_hwnd) return;
    if (g_o.shot != 0 || g_in_gui_selftest || !prq_logs(logs, sizeof logs) || !lprq_pending(logs)) return;
    PostMessageW(g_hwnd, WM_APP_PRQ, 0, 0);
}

void prq_gate_msg(void)
{
    if (!prq_consent() || g_prq_seen || g_prq_open || g_nrq_open) return;
    prq_preview_run(1);
}

/* Spielende: Berichte liegen, Vorschau fehlt -> Hinweis in der Statuszeile (kein Fenster, solange das Spiel eben zu ist) */
void prq_after_exit(void)
{
    char logs[1200];
    if (!prq_consent() || g_prq_seen || !prq_logs(logs, sizeof logs)) return;
    lprq_collect(logs, NULL); /* Warteschlange in die Ablage (nur ohne laufenden Client) */
    if (lprq_pending(logs)) set_status_k(LT("gui.prv_review"), 1);
}

int prq_command(int id)
{
    if (id == ID_PRQ_YES || id == ID_PRQ_NO) {
        prq_answer(id == ID_PRQ_YES);
        return 1;
    }
    if (id == ID_LSET_PERF) {
        prq_set(g_prq_cfg != 1);
        set_status_k(LT(g_prq_cfg == 1 ? "gui.prq_done_yes" : "gui.prq_done_no"), 1);
        return 1;
    }
    if (id == ID_LSET_PERFPV) {
        prq_preview_run(prq_consent() && !g_prq_seen);
        return 1;
    }
    return 0;
}
