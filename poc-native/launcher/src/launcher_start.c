/* launcher_start.c - W713 PROTON-DIAG: Start-Diagnose im Launcher (Beschreibung launcher_start.h).
 * Kein Fenster, kein Netz; Pfade UTF-8. Der Spielprozess wird hier nie beendet (nur im Selbsttest der eigene
 * Testprozess per eigener PID). */
#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_start.h"
#include "launcher_u8.h"
#include "launcher_cfg.h"
#include "sb_compat.h"
#include "sb_diagcore.h"

#define LS_P 1100

static int ms_path(const char *dir, const char *name, wchar_t *out, int cap)
{
    char p[LS_P];
    if (!dir || !dir[0]) return 0;
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s", dir, name);
    return u8_to_w(p, out, cap);
}

int lst_under_wine(void)
{
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    return nt && GetProcAddress(nt, "wine_get_version") != NULL;
}

/* ------------------------------------------------------------------ Launcher-Meilensteine */
unsigned lst_gamedata_code(const char *path_u8)
{
    wchar_t w[LS_P];
    DWORD a;
    unsigned c = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h;
    const wchar_t *bn, *s;
    if (!path_u8 || !path_u8[0] || !u8_to_w(path_u8, w, LS_P)) return SB_MSG_MISSING;
    if ((w[0] == L'Z' || w[0] == L'z') && w[1] == L':') c |= SB_MSG_DRIVE_Z;
    a = GetFileAttributesW(w);
    if (a == INVALID_FILE_ATTRIBUTES) {
        DWORD e = GetLastError();
        return c | (e == ERROR_ACCESS_DENIED ? SB_MSG_DENIED : SB_MSG_MISSING);
    }
    if (a & FILE_ATTRIBUTE_DIRECTORY) c |= SB_MSG_FOLDER;
    bn = w;
    for (s = w; *s; s++) {
        if (*s == L'\\' || *s == L'/') bn = s + 1;
    }
    h = *bn ? FindFirstFileW(w, &fd) : INVALID_HANDLE_VALUE;
    if (h != INVALID_HANDLE_VALUE) {
        /* Name auf der Platte vs. gespeicherter Name: gleich bis auf Gross-/Kleinschreibung -> Hinweis (unter Linux
         * entscheidet die Schreibweise, sobald Wine den Ordner nicht mehr ohne Beachtung der Schreibweise findet) */
        if (_wcsicmp(fd.cFileName, bn) == 0 && wcscmp(fd.cFileName, bn) != 0) c |= SB_MSG_CASE;
        FindClose(h);
    }
    if (!(a & FILE_ATTRIBUTE_DIRECTORY)) {
        HANDLE f = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_ACCESS_DENIED || GetLastError() == ERROR_SHARING_VIOLATION) c |= SB_MSG_DENIED;
        } else {
            CloseHandle(f);
        }
    }
    return c;
}

int lst_launch_begin(const char *logs, int game, const char *image_u8)
{
    wchar_t p[LS_P];
    unsigned gc;
    if (!ms_path(logs, SB_MS_FILE_LAUNCHER, p, LS_P)) return 0;
    lcfg_mkdir_p(logs);
    if (!sb_ms_open(p, SB_MSR_LAUNCHER, game)) return 0;
    sb_ms_mark(SB_MS_LAUNCHER, SB_MSS_OK, 0);
    sb_ms_mark(SB_MS_SETTINGS, SB_MSS_OK, 0); /* der Aufrufer hat user.cfg eben geschrieben (sonst kein Startversuch) */
    gc = lst_gamedata_code(image_u8);
    sb_ms_mark(SB_MS_GAMEDATA, (gc & (SB_MSG_MISSING | SB_MSG_DENIED)) ? SB_MSS_FAIL : SB_MSS_OK, gc);
    { /* Laufzeitumgebung des Launchers einmal je Start (start_env.txt neben den Meilensteinen; nur Klassen) */
        sb_compat_t c;
        static char ln[700], sec[1600], all[2600], cd[400];
        char e[LS_P];
        FILE *f = NULL;
        sb_compat_detect(&c);
        sb_compat_line(&c, ln, sizeof ln);
        sb_compat_section(&c, sec, sizeof sec);
        lcfg_client_dir_report(cd, sizeof cd); /* Kandidaten der Client-Suche (Art + Ergebnis, ohne Pfade) */
        _snprintf_s(all, sizeof all, _TRUNCATE, "COMPAT: %s\r\n%s%s\r\n", ln, sec, cd);
        _snprintf_s(e, sizeof e, _TRUNCATE, "%s\\start_env.txt", logs);
        if (u8_fopen_s(&f, e, "wb") == 0 && f) {
            fwrite(all, 1, strlen(all), f);
            fclose(f);
        }
    }
    return 1;
}

void lst_launch_spawned(int ok, unsigned gle, void *proc)
{
    sb_ms_mark(SB_MS_SPAWN, ok ? SB_MSS_OK : SB_MSS_FAIL, ok ? 0u : gle);
    if (ok && proc) sb_ms_child(GetProcessId((HANDLE)proc), sb_ms_proc_ctime(proc));
    if (!ok) sb_ms_end(0, 2); /* kein Spielprozess: nichts mehr auszuwerten */
}

/* ------------------------------------------------------------------ Bericht */
static int lst_compat_dxvk_txt(int d, char *o, size_t cap)
{
    strcpy_s(o, cap, d == 2 ? "yes" : d == 1 ? "no" : "unknown");
    return d;
}

void lst_compat_token(const sb_ms_state *g, char *out, size_t cap, int *dxvk)
{
    if (dxvk) *dxvk = g ? g->dxvk : 0;
    if (g && g->cmp[0]) {
        strcpy_s(out, cap, g->cmp);
        return;
    }
    {
        sb_compat_t c;
        sb_compat_detect(&c);
        sb_compat_token(&c, out, cap);
    }
}

typedef BOOL(WINAPI *mdw_fn)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                             PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);

/* Minidump des (weiterlaufenden) Spielprozesses; Text fuer info.txt. 1 = geschrieben. */
static int lst_dump(HANDLE proc, unsigned long pid, const char *dir, char *note, size_t ncap)
{
    char p[LS_P];
    wchar_t w[LS_P];
    HMODULE dh;
    mdw_fn mdw;
    HANDLE f;
    BOOL ok;
    DWORD e;
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\hang.dmp", dir);
    if (!proc || !u8_to_w(p, w, LS_P)) {
        strcpy_s(note, ncap, "minidump: not written (no process handle)");
        return 0;
    }
    dh = LoadLibraryExW(L"dbghelp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    mdw = dh ? (mdw_fn)(void *)GetProcAddress(dh, "MiniDumpWriteDump") : NULL;
    if (!mdw) {
        strcpy_s(note, ncap, "minidump: not written (dbghelp.dll/MiniDumpWriteDump not available)");
        return 0;
    }
    f = CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        strcpy_s(note, ncap, "minidump: not written (file)");
        return 0;
    }
    ok = mdw((HANDLE)proc, pid, f, (MINIDUMP_TYPE)(MiniDumpNormal | MiniDumpWithThreadInfo), NULL, NULL, NULL);
    e = GetLastError();
    CloseHandle(f);
    if (!ok) {
        DeleteFileW(w);
        _snprintf_s(note, ncap, _TRUNCATE, "minidump: not written (MiniDumpWriteDump error 0x%08lX%s)", e,
                    lst_under_wine() ? "; under Wine this is often not supported" : "");
        return 0;
    }
    {
        int rep = sb_diag_dump_scrub(p);
        _snprintf_s(note, ncap, _TRUNCATE, "minidump: hang.dmp (threads of the running game, module paths reduced to file "
                                           "names, %d replacements)", rep < 0 ? 0 : rep);
    }
    return 1;
}

static int lst_new_dir(const char *crash, const char *kind, char *d, size_t cap)
{
    SYSTEMTIME lt;
    char stamp[32];
    unsigned k;
    GetLocalTime(&lt);
    _snprintf_s(stamp, sizeof stamp, _TRUNCATE, "%04u%02u%02u-%02u%02u%02u", lt.wYear, lt.wMonth, lt.wDay, lt.wHour,
                lt.wMinute, lt.wSecond);
    lcfg_mkdir_p(crash);
    for (k = 0; k < 100; k++) { /* wie sb_crash.c new_dir / ld_exit_report */
        wchar_t wd[LS_P];
        if (k == 0) _snprintf_s(d, cap, _TRUNCATE, "%s\\%s-%s", crash, stamp, kind);
        else _snprintf_s(d, cap, _TRUNCATE, "%s\\%s-%03u-%s", crash, stamp, k, kind);
        if (!u8_to_w(d, wd, LS_P)) return 0;
        if (CreateDirectoryW(wd, NULL)) return 1;
        if (GetLastError() != ERROR_ALREADY_EXISTS) return 0;
    }
    return 0;
}

static int wr_text(const char *dir, const char *name, const char *txt)
{
    char p[LS_P];
    FILE *f = NULL;
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s", dir, name);
    if (u8_fopen_s(&f, p, "wb") != 0 || !f) return 0;
    fwrite(txt, 1, strlen(txt), f);
    fclose(f);
    return 1;
}

/* Startbericht: hang = Haenger beim Start (Spiel laeuft weiter), sonst start_fail. 1 = geschrieben. */
static int lst_write_report(const char *client, const char *logs, const char *crash, const char *data, int hang,
                            int game, const sb_ms_state *l, const sb_ms_state *g, int step, unsigned long code,
                            int known, unsigned run_s, unsigned still_s, const ld_exit_t *x, HANDLE dproc,
                            unsigned long dpid, char *name, size_t cap)
{
    char d[LS_P], cause[600], chain[2400], dn[300] = "", dx[16], tok[32], win[300] = "", still[600] = "";
    static char txt[16384], cs[1600], raw[2100];
    sb_compat_t c;
    SYSTEMTIME lt;
    int dxvk = 0, ok;
    if (name && cap) name[0] = 0;
    if (!crash || !crash[0] || !lst_new_dir(crash, hang ? "hang" : "crash", d, sizeof d)) return 0;
    sb_ms_cause(step, l, g, code, known, cause, sizeof cause);
    sb_ms_chain_text(l, g, chain, sizeof chain);
    sb_compat_detect(&c);
    sb_compat_section(&c, cs, sizeof cs);
    lst_compat_token(g, tok, sizeof tok, &dxvk);
    lst_compat_dxvk_txt(dxvk, dx, sizeof dx);
    if (hang) lst_dump(dproc, dpid, d, dn, sizeof dn);
    if (x && x->win_seen) {
        _snprintf_s(win, sizeof win, _TRUNCATE, "window: seen; not responding for up to %u s%s%s\r\n", x->hung_s,
                    x->hung_end ? " (at the last check)" : "", x->iconic_end ? "; minimized" : "");
    } else {
        strcpy_s(win, sizeof win, "window: not seen (the game window never appeared)\r\n");
    }
    if (hang) {
        _snprintf_s(still, sizeof still, _TRUNCATE,
                    "still: %u s without a new milestone (limit %u s); the game was NOT closed; %s\r\n", still_s,
                    sb_ms_hang_limit_s(step), dn);
    }
    GetLocalTime(&lt);
    _snprintf_s(txt, sizeof txt, _TRUNCATE,
                "Steelbound start report (W713, written by the launcher)\r\n"
                "status: %s\r\n"
                "created: %04u-%02u-%02u %02u:%02u:%02u (local time)\r\n"
                "reason: %s: %s%s - %s\r\n"
                "start_step: %s\r\n"
                "game: %s\r\n"
                "run time: %u s\r\n"
                "%s%s"
                "game compat: %s, DXVK %s\r\n"
                "\r\n%s"
                "\r\n[start milestones] (launcher: launcher..spawn, game: loader..menu)\r\n%s"
                "\r\n[files]\r\n"
                "info.txt = this file; start_launcher.txt, start_game.txt = raw milestone files; log_tail.txt = end of the "
                "client log (input lines removed); status.txt%s\r\n"
                "Nothing has been uploaded. User name, computer name and paths are replaced.\r\n",
                hang ? "hang" : "fatal", lt.wYear, lt.wMonth, lt.wDay, lt.wHour, lt.wMinute, lt.wSecond,
                hang ? "start_hang" : "start_fail", hang ? "no progress during the start, at " : "the start stopped at ",
                sb_ms_name(step) ? sb_ms_name(step) : "?", cause, sb_ms_name(step) ? sb_ms_name(step) : "?",
                game ? "Line of Contact" : "Steel Battalion", run_s, win, still, tok, dx, cs, chain,
                hang ? "; hang.dmp (if written)" : "");
    ld_sanitize(txt, sizeof txt, client, data);
    ok = wr_text(d, "info.txt", txt);
    ok = wr_text(d, "status.txt", hang ? "hang" : "fatal") && ok;
    if (l && sb_ms_format(l, raw, (int)sizeof raw) > 0) wr_text(d, "start_launcher.txt", raw);
    if (g && g->pid && sb_ms_format(g, raw, (int)sizeof raw) > 0) wr_text(d, "start_game.txt", raw);
    ld_write_log_tail(d, logs, client, data);
    if (name && cap) {
        const char *bn = strrchr(d, '\\');
        strcpy_s(name, cap, bn ? bn + 1 : d);
    }
    return ok;
}

/* ------------------------------------------------------------------ Beobachtung */
static void dir_cpy(char *dst, const char *src)
{
    strcpy_s(dst, LS_P, src ? src : "");
}

void lst_watch_begin(lst_watch_t *w, const char *client, const char *logs, const char *crash, const char *data,
                     void *proc, int game)
{
    wchar_t p[LS_P];
    memset(w, 0, sizeof *w);
    dir_cpy(w->client, client);
    dir_cpy(w->logs, logs);
    dir_cpy(w->crash, crash);
    dir_cpy(w->data, data);
    w->proc = proc;
    w->pid = proc ? GetProcessId((HANDLE)proc) : 0;
    w->cctime = proc ? sb_ms_proc_ctime(proc) : 0;
    w->game = game ? 1 : 0;
    w->t0 = w->prog_t = GetTickCount64();
    sb_ms_init(&w->g, SB_MSR_GAME);
    if (!sb_ms_snapshot(&w->l) || w->l.child_pid != w->pid) { /* eigener Launcher-Stand; sonst aus der Datei */
        if (!ms_path(logs, SB_MS_FILE_LAUNCHER, p, LS_P) || sb_ms_read(p, &w->l) != 1) sb_ms_init(&w->l, SB_MSR_LAUNCHER);
    }
}

/* Spiel-Datei lesen; nur gueltig, wenn sie zu genau diesem Prozess gehoert (alte Datei des vorigen Laufs zaehlt nicht). */
static int read_game(const char *logs, unsigned long pid, unsigned long long ct, sb_ms_state *g)
{
    wchar_t p[LS_P];
    sb_ms_state s;
    if (!ms_path(logs, SB_MS_FILE_GAME, p, LS_P) || sb_ms_read(p, &s) != 1) return 0;
    if (s.role != SB_MSR_GAME || s.pid != pid || (ct && s.ctime && s.ctime != ct)) return 0;
    *g = s;
    return 1;
}

static void sig_of(const sb_ms_state *g, char *o, size_t cap)
{
    int i, n = 0;
    for (i = 1; i < SB_MS_N; i++) n += g->e[i].st != SB_MSS_NONE;
    _snprintf_s(o, cap, _TRUNCATE, "%u/%d/%d/%u/%d", g->pid, g->last, g->last > 0 ? g->e[g->last].st : 0,
                g->last > 0 ? g->e[g->last].code : 0, n);
}

static void mark_recovered(const char *crash, const char *name, unsigned s)
{
    char d[LS_P], t[200];
    _snprintf_s(d, sizeof d, _TRUNCATE, "%s\\%s", crash, name);
    _snprintf_s(t, sizeof t, _TRUNCATE, "the start continued %u s after the hang was recorded\r\n", s);
    wr_text(d, "recovered.txt", t);
}

int lst_watch_tick(lst_watch_t *w, const ld_exit_t *x)
{
    unsigned long long now = GetTickCount64(), lim;
    char sig[96];
    int stop;
    const sb_ms_ent *e;
    if (!w->pid || w->done) return 0;
    read_game(w->logs, w->pid, w->cctime, &w->g);
    sig_of(&w->g, sig, sizeof sig);
    if (strcmp(sig, w->sig) != 0) {
        strcpy_s(w->sig, sizeof w->sig, sig);
        if (w->hang_done && w->hang_name[0]) { /* es ging weiter: Haenger erholt (zaehlt nicht mehr als Absturz) */
            mark_recovered(w->crash, w->hang_name, (unsigned)((now - w->prog_t) / 1000u));
            w->hang_name[0] = 0;
        }
        w->prog_t = now;
    }
    stop = sb_ms_stop_step(&w->l, &w->g);
    if (stop == 0) {
        w->done = 1;
        return 2;
    }
    if (w->hang_done) return 0;
    e = stop <= SB_MS_SPAWN ? &w->l.e[stop] : &w->g.e[stop];
    if (e->st == SB_MSS_FAIL) return 0; /* der Client meldet einen Fehler (Meldung offen) - kein Haenger */
    lim = (unsigned long long)sb_ms_hang_limit_s(stop) * (w->ms_per_s ? w->ms_per_s : 1000u);
    if (now - w->prog_t < lim) return 0;
    w->hang_done = 1;
    if (!lst_write_report(w->client, w->logs, w->crash, w->data, 1, w->game, &w->l, &w->g, stop, 0, 0,
                          (unsigned)((now - w->t0) / 1000u), (unsigned)((now - w->prog_t) / 1000u), x,
                          (HANDLE)w->proc, w->pid, w->hang_name, sizeof w->hang_name)) {
        w->hang_name[0] = 0;
        return 0;
    }
    return 1;
}

static void launcher_file_ended(const char *logs, sb_ms_state *l, unsigned long code)
{
    wchar_t p[LS_P];
    sb_ms_state cur;
    l->end = 2;
    l->exit_code = (unsigned)code;
    if (sb_ms_snapshot(&cur) && cur.child_pid == l->child_pid && l->child_pid) {
        sb_ms_end((unsigned)code, 2); /* eigener Schreiber offen: ueber ihn (gleiche Datei) */
        return;
    }
    if (ms_path(logs, SB_MS_FILE_LAUNCHER, p, LS_P)) sb_ms_write_file(p, l);
}

int lst_watch_end(lst_watch_t *w, unsigned long code, const ld_exit_t *x, char *name, size_t cap, int *ms)
{
    int stop;
    unsigned run_s = (unsigned)((GetTickCount64() - w->t0) / 1000u);
    if (name && cap) name[0] = 0;
    if (ms) *ms = 0;
    if (!w->pid) return 0;
    read_game(w->logs, w->pid, w->cctime, &w->g);
    launcher_file_ended(w->logs, &w->l, code);
    stop = sb_ms_stop_step(&w->l, &w->g);
    if (ms) *ms = stop ? stop : SB_MS_MENU;
    if (!sb_ms_exit_is_start_fail(&w->l, &w->g, code, 1)) return 0;
    if (w->hang_done && w->hang_name[0]) return 0; /* Haenger-Bericht liegt: ld_exit_report traegt das Ende nach */
    return lst_write_report(w->client, w->logs, w->crash, w->data, 0, w->game, &w->l, &w->g, stop, code, 1, run_s, 0, x,
                            NULL, 0, name, cap)
               ? 1
               : -1;
}

int lst_fallback(const char *client, const char *logs, const char *crash, const char *data, char *name, size_t cap,
                 int *ms, int *game)
{
    wchar_t p[LS_P];
    sb_ms_state l, g;
    HANDLE h;
    unsigned long code = 0;
    int known = 0, stop;
    if (name && cap) name[0] = 0;
    if (ms) *ms = 0;
    if (game) *game = 0;
    if (!ms_path(logs, SB_MS_FILE_LAUNCHER, p, LS_P) || sb_ms_read(p, &l) != 1 || l.role != SB_MSR_LAUNCHER) return 0;
    if (l.end != 0 || !l.child_pid || l.e[SB_MS_SPAWN].st != SB_MSS_OK) return 0;
    h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, l.child_pid);
    if (h) {
        DWORD c = 0;
        unsigned long long ct = sb_ms_proc_ctime(h);
        int same = !l.child_ctime || ct == l.child_ctime;
        if (same && GetExitCodeProcess(h, &c)) {
            if (c == STILL_ACTIVE) { /* das Spiel laeuft noch: nichts auswerten */
                CloseHandle(h);
                return 0;
            }
            code = c;
            known = 1;
        }
        CloseHandle(h);
    }
    sb_ms_init(&g, SB_MSR_GAME);
    read_game(logs, l.child_pid, l.child_ctime, &g);
    l.end = 2;
    l.exit_code = (unsigned)code;
    sb_ms_write_file(p, &l); /* einmalig */
    stop = sb_ms_stop_step(&l, &g);
    if (ms) *ms = stop ? stop : SB_MS_MENU;
    if (game) *game = l.game;
    if (!sb_ms_exit_is_start_fail(&l, &g, code, known)) return 0;
    return lst_write_report(client, logs, crash, data, 0, l.game, &l, &g, stop, code, known, 0, 0, NULL, NULL, 0, name,
                            cap)
               ? 1
               : -1;
}

/* ------------------------------------------------------------------ Selbsttest */
#if SB_LAUNCHER_SELFTEST
/* Testprozess (Steelbound.exe --w713-child <logs> <modus> <schritt>): schreibt start_game.txt bis vor <schritt>,
 * beginnt ihn und - hang: wartet (der Test beendet ihn per eigener PID), exit: endet mit 7, recover: geht nach
 * 2,5 s weiter. Nur im Selbsttest-Build. */
int lst_child_main(int argc, char **argv)
{
    wchar_t p[LS_P];
    int step, i;
    const char *mode;
    if (argc < 5) return 90;
    mode = argv[3];
    step = sb_ms_from_name(argv[4]);
    if (!step || !ms_path(argv[2], SB_MS_FILE_GAME, p, LS_P) || !sb_ms_open(p, SB_MSR_GAME, 0)) return 91;
    sb_ms_compat("win", 1);
    for (i = SB_MS_LOADER; i < step; i++) sb_ms_mark(i, i == SB_MS_NET ? SB_MSS_SKIP : SB_MSS_OK, 0);
    sb_ms_begin(step);
    if (strcmp(mode, "exit") == 0) {
        sb_ms_mark(step, SB_MSS_FAIL, 0x887A0004u);
        ExitProcess(7);
    }
    if (strcmp(mode, "recover") == 0) {
        Sleep(2500);
        sb_ms_mark(step, SB_MSS_OK, 0);
    }
    for (;;) Sleep(1000); /* haengt (der Test beendet den Prozess) */
}

static int child_start(const char *logs, const char *mode, const char *step, PROCESS_INFORMATION *pi)
{
    wchar_t exe[LS_P], cmd[2 * LS_P], wl[LS_P], wm[32], ws[32];
    STARTUPINFOW si;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    GetModuleFileNameW(NULL, exe, LS_P);
    u8_to_w(logs, wl, LS_P);
    u8_to_w(mode, wm, 32);
    u8_to_w(step, ws, 32);
    _snwprintf_s(cmd, 2 * LS_P, _TRUNCATE, L"\"%s\" --w713-child \"%s\" %s %s", exe, wl, wm, ws);
    return CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, pi) != 0;
}

static void rm_dir(const char *dir)
{
    char pat[LS_P];
    u8_find_t fd;
    wchar_t w[LS_P];
    _snprintf_s(pat, sizeof pat, _TRUNCATE, "%s\\*", dir);
    if (u8_find_first(pat, &fd)) {
        do {
            char q[LS_P];
            if (strcmp(fd.name, ".") == 0 || strcmp(fd.name, "..") == 0) continue;
            _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\%s", dir, fd.name);
            if (fd.attr & FILE_ATTRIBUTE_DIRECTORY) rm_dir(q);
            else u8_DeleteFile(q);
        } while (u8_find_next(&fd));
        u8_find_close(&fd);
    }
    if (u8_to_w(dir, w, LS_P)) RemoveDirectoryW(w);
}

static int file_has(const char *crash, const char *name, const char *file, const char *needle)
{
    char p[LS_P], b[20000];
    FILE *f = NULL;
    size_t n;
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s\\%s", crash, name, file);
    if (u8_fopen_s(&f, p, "rb") != 0 || !f) return 0;
    n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    return !needle || strstr(b, needle) != NULL;
}

/* Launcher-Datei wie nach einem echten Start (Kindprozess pid/ctime) */
static void fake_launcher(const char *logs, unsigned long pid, unsigned long long ct, int end)
{
    wchar_t p[LS_P];
    sb_ms_state l;
    sb_ms_init(&l, SB_MSR_LAUNCHER);
    l.pid = GetCurrentProcessId();
    l.child_pid = pid;
    l.child_ctime = ct;
    l.end = end;
    sb_ms_set(&l, SB_MS_LAUNCHER, SB_MSS_OK, 0, 5);
    sb_ms_set(&l, SB_MS_SETTINGS, SB_MSS_OK, 0, 6);
    sb_ms_set(&l, SB_MS_GAMEDATA, SB_MSS_OK, 0, 7);
    sb_ms_set(&l, SB_MS_SPAWN, SB_MSS_OK, 0, 9);
    ms_path(logs, SB_MS_FILE_LAUNCHER, p, LS_P);
    sb_ms_write_file(p, &l);
}

static void fake_game(const char *logs, unsigned long pid, int stop, int fail)
{
    wchar_t p[LS_P];
    sb_ms_state g;
    int i;
    sb_ms_init(&g, SB_MSR_GAME);
    g.pid = pid;
    strcpy_s(g.cmp, sizeof g.cmp, "proton9.0");
    g.dxvk = 2;
    for (i = SB_MS_LOADER; i < SB_MS_N && i != stop; i++) sb_ms_set(&g, i, i == SB_MS_NET ? SB_MSS_SKIP : SB_MSS_OK, 0, 20u + 10u * (unsigned)i);
    if (stop && fail) sb_ms_set(&g, stop, SB_MSS_FAIL, 0x887A0004u, 400);
    ms_path(logs, SB_MS_FILE_GAME, p, LS_P);
    sb_ms_write_file(p, &g);
}

void lst_selftest(int *pass, int *fail)
{
    char tmp[LS_P], root[LS_P], logs[LS_P], crash[LS_P], data[LS_P], client[LS_P], nm[64], why[400] = "", st[32];
    int ok = 1, k, r, ms = 0, gm = 0;
    lst_watch_t w;
    ld_exit_t x;
    sb_crash_ent_t e;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(root, sizeof root, _TRUNCATE, "%sw713_lst_%lu", tmp, GetCurrentProcessId());
    rm_dir(root);
    _snprintf_s(data, sizeof data, _TRUNCATE, "%s\\data", root);
    _snprintf_s(logs, sizeof logs, _TRUNCATE, "%s\\logs", data);
    _snprintf_s(crash, sizeof crash, _TRUNCATE, "%s\\crash", data);
    _snprintf_s(client, sizeof client, _TRUNCATE, "%s\\client", root);
    lcfg_mkdir_p(logs);
    lcfg_mkdir_p(crash);
    lcfg_mkdir_p(client);
    memset(&x, 0, sizeof x);
    { /* a) gamedata-Code: vorhanden, fehlt, Ordner, Schreibweise */
        FILE *f = NULL;
        char img[LS_P], q[LS_P];
        _snprintf_s(img, sizeof img, _TRUNCATE, "%s\\W713Img.iso", root);
        if (u8_fopen_s(&f, img, "wb") == 0 && f) { fputs("x", f); fclose(f); }
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\w713img.ISO", root);
        if (lst_gamedata_code(img) != 0 || lst_gamedata_code(q) != SB_MSG_CASE ||
            !(lst_gamedata_code(root) & SB_MSG_FOLDER) || lst_gamedata_code("") != SB_MSG_MISSING) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "gamedata %u/%u/%u", lst_gamedata_code(img), lst_gamedata_code(q),
                        lst_gamedata_code(root));
        }
    }
    /* b) simulierte Abbrueche je Meilenstein (Exitcode bekannt): Startbericht mit start_step, Menue = keiner */
    for (k = SB_MS_LOADER; ok && k <= SB_MS_MENU + 1; k++) {
        int stop = k <= SB_MS_MENU ? k : 0;
        fake_launcher(logs, 4242, 0, 0);
        fake_game(logs, 4242, stop, 0);
        lst_watch_begin(&w, client, logs, crash, data, NULL, 0);
        w.pid = 4242;
        r = lst_watch_end(&w, 0xC0000005ul, &x, nm, sizeof nm, &ms);
        if (stop == 0) {
            if (r != 0 || ms != SB_MS_MENU) { ok = 0; _snprintf_s(why, sizeof why, _TRUNCATE, "Menue erreicht: r=%d", r); }
            break;
        }
        ld_crash_start_step(crash, nm, st, sizeof st);
        if (r != 1 || ms != k || strcmp(st, sb_ms_name(k)) != 0 || !file_has(crash, nm, "info.txt", "start_fail") ||
            !file_has(crash, nm, "info.txt", "exit code 0xC0000005") || !file_has(crash, nm, "start_game.txt", "SBMS1") ||
            !file_has(crash, nm, "info.txt", "game compat: proton9.0, DXVK yes") ||
            file_has(crash, nm, "info.txt", tmp) || !file_has(crash, nm, "status.txt", "fatal")) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Abbruch vor %s: r=%d ms=%d step='%s' '%s'", sb_ms_name(k), r, ms, st, nm);
        }
    }
    if (ok) { /* geordnetes Ende vor dem Menue (0) und Startfehler mit eigener Meldung (5): kein Bericht */
        fake_launcher(logs, 4243, 0, 0);
        fake_game(logs, 4243, SB_MS_FRAME, 0);
        lst_watch_begin(&w, client, logs, crash, data, NULL, 0);
        w.pid = 4243;
        if (lst_watch_end(&w, 0, &x, nm, sizeof nm, &ms) != 0 || lst_watch_end(&w, 5, &x, nm, sizeof nm, &ms) != 0) {
            ok = 0;
            strcpy_s(why, sizeof why, "geordnetes Ende schrieb einen Startbericht");
        }
    }
    if (ok) { /* fremde/alte Spiel-Datei (andere PID) zaehlt nicht: Halt beim Loader */
        fake_launcher(logs, 4244, 0, 0);
        fake_game(logs, 999, 0, 0);
        lst_watch_begin(&w, client, logs, crash, data, NULL, 0);
        w.pid = 4244;
        r = lst_watch_end(&w, 14, &x, nm, sizeof nm, &ms);
        if (r != 1 || ms != SB_MS_LOADER || !file_has(crash, nm, "info.txt", "sb_emu.dll could not be loaded")) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "alte Spiel-Datei: r=%d ms=%d", r, ms);
        }
    }
    if (ok) { /* c) Abschuss: echter Testprozess beginnt "memory" und haengt, Test beendet ihn per eigener PID */
        PROCESS_INFORMATION pi;
        int i;
        if (!child_start(logs, "hang", "memory", &pi)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Testprozess nicht startbar");
        } else {
            fake_launcher(logs, pi.dwProcessId, sb_ms_proc_ctime(pi.hProcess), 0);
            lst_watch_begin(&w, client, logs, crash, data, pi.hProcess, 0);
            for (i = 0; i < 100 && !w.g.e[SB_MS_MEMORY].st; i++) { Sleep(30); lst_watch_tick(&w, &x); }
            TerminateProcess(pi.hProcess, 1); /* eigener Testprozess (PID aus CreateProcess) */
            WaitForSingleObject(pi.hProcess, 5000);
            r = lst_watch_end(&w, 1, &x, nm, sizeof nm, &ms);
            ld_crash_start_step(crash, nm, st, sizeof st);
            if (r != 1 || strcmp(st, "memory") != 0 || !file_has(crash, nm, "info.txt", "exit code 0x00000001")) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Abschuss: r=%d step='%s' (gelesen %d)", r, st, w.g.e[SB_MS_MEMORY].st);
            }
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    if (ok) { /* d) Haenger: Testprozess steht nach dem ersten Bild; Frist verkuerzt; Bericht + Minidump, Spiel laeuft weiter */
        PROCESS_INFORMATION pi;
        int i, t = 0;
        char hn[64];
        if (!child_start(logs, "hang", "menu", &pi)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Testprozess (Haenger) nicht startbar");
        } else {
            fake_launcher(logs, pi.dwProcessId, sb_ms_proc_ctime(pi.hProcess), 0);
            lst_watch_begin(&w, client, logs, crash, data, pi.hProcess, 0);
            w.ms_per_s = 25; /* Frist 90 s -> 2,25 s */
            for (i = 0; i < 120 && t != 1; i++) { Sleep(50); t = lst_watch_tick(&w, &x); }
            strcpy_s(hn, sizeof hn, w.hang_name);
            ld_crash_start_step(crash, hn, st, sizeof st);
            if (t != 1 || strcmp(st, "menu") != 0 || !file_has(crash, hn, "status.txt", "hang") ||
                !file_has(crash, hn, "info.txt", "the game was NOT closed") || !file_has(crash, hn, "hang.dmp", NULL) ||
                WaitForSingleObject(pi.hProcess, 0) != WAIT_TIMEOUT || !ld_crash_new(crash, &e) || strcmp(e.name, hn) != 0 ||
                e.kind != SB_CRASH_KIND_HANG) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Haenger: t=%d step='%s' name='%s' laeuft=%d", t, st, hn,
                            WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT);
            }
            TerminateProcess(pi.hProcess, 1); /* eigener Testprozess */
            WaitForSingleObject(pi.hProcess, 5000);
            if (ok && lst_watch_end(&w, 1, &x, nm, sizeof nm, &ms) != 0) { /* Bericht liegt: ld_exit_report traegt nach */
                ok = 0;
                strcpy_s(why, sizeof why, "Haenger: zweiter Bericht beim Ende");
            }
            if (ok) {
                ld_exit_t xe = x;
                xe.code = 1;
                r = ld_exit_report(client, crash, logs, data, "", &xe, nm, sizeof nm);
                if (r != 2 || strcmp(nm, hn) != 0 || !file_has(crash, hn, "exit.txt", "exit code: 0x00000001")) {
                    ok = 0;
                    _snprintf_s(why, sizeof why, _TRUNCATE, "Haenger: Ende nicht nachgetragen r=%d '%s'", r, nm);
                }
            }
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    if (ok) { /* e) Haenger erholt sich: recovered.txt, zaehlt nicht mehr */
        PROCESS_INFORMATION pi;
        int i, t = 0, rec = 0;
        char hn[64] = "";
        if (child_start(logs, "recover", "d3d11", &pi)) {
            fake_launcher(logs, pi.dwProcessId, sb_ms_proc_ctime(pi.hProcess), 0);
            lst_watch_begin(&w, client, logs, crash, data, pi.hProcess, 0);
            w.ms_per_s = 15; /* Frist 60 s -> 0,9 s */
            for (i = 0; i < 100 && !rec; i++) {
                Sleep(50);
                if (lst_watch_tick(&w, &x) == 1) strcpy_s(hn, sizeof hn, w.hang_name);
                if (hn[0] && w.hang_done && !w.hang_name[0]) rec = 1;
            }
            (void)t;
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 5000);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
        if (!rec || !file_has(crash, hn, "recovered.txt", "continued")) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "erholter Haenger: rec=%d '%s'", rec, hn);
        }
    }
    if (ok) { /* f) Rueckfall beim naechsten Start: Launcher war zu, Spiel endete bei d3d11 (Exitcode unbekannt) */
        PROCESS_INFORMATION pi;
        if (!child_start(logs, "exit", "d3d11", &pi)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Testprozess (exit) nicht startbar");
        } else {
            unsigned long long ct = sb_ms_proc_ctime(pi.hProcess);
            DWORD pid = pi.dwProcessId;
            WaitForSingleObject(pi.hProcess, 5000);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess); /* kein Handle mehr: Exitcode wirklich unbekannt */
            fake_launcher(logs, pid, ct, 0);
            r = lst_fallback(client, logs, crash, data, nm, sizeof nm, &ms, &gm);
            ld_crash_start_step(crash, nm, st, sizeof st);
            /* Exitcode: normal unbekannt; haelt ein fremder Prozess (Virenscanner, Prozessliste) das Prozessobjekt noch,
             * liest der Rueckfall ihn sauber aus (7) - beides richtig */
            if (r != 1 || ms != SB_MS_D3D11 || strcmp(st, "d3d11") != 0 || !file_has(crash, nm, "info.txt", "887A0004") ||
                !(file_has(crash, nm, "info.txt", "exit code unknown") ||
                  file_has(crash, nm, "info.txt", "exit code 0x00000007"))) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Rueckfall: r=%d ms=%d step='%s'", r, ms, st);
            } else if (lst_fallback(client, logs, crash, data, nm, sizeof nm, &ms, &gm) != 0) {
                ok = 0;
                strcpy_s(why, sizeof why, "Rueckfall doppelt");
            }
        }
    }
    if (ok) { /* g) Rueckfall, aber das Spiel laeuft noch: nichts auswerten, Datei bleibt */
        PROCESS_INFORMATION pi;
        wchar_t lp[LS_P];
        sb_ms_state l2;
        if (child_start(logs, "hang", "menu", &pi)) {
            int i;
            fake_launcher(logs, pi.dwProcessId, sb_ms_proc_ctime(pi.hProcess), 0);
            for (i = 0; i < 50; i++) { /* warten, bis der Testprozess seine Datei hat */
                sb_ms_state g2;
                if (read_game(logs, pi.dwProcessId, 0, &g2)) break;
                Sleep(20);
            }
            r = lst_fallback(client, logs, crash, data, nm, sizeof nm, &ms, &gm);
            ms_path(logs, SB_MS_FILE_LAUNCHER, lp, LS_P);
            if (r != 0 || sb_ms_read(lp, &l2) != 1 || l2.end != 0) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Rueckfall bei laufendem Spiel: r=%d end=%d", r, l2.end);
            }
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 5000);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
    if (ok) { /* h) Launcher-Datei ueber den Schreiber: launcher/settings/gamedata/spawn */
        wchar_t lp[LS_P];
        sb_ms_state l2;
        lst_launch_begin(logs, 1, root);
        lst_launch_spawned(0, 2, NULL);
        ms_path(logs, SB_MS_FILE_LAUNCHER, lp, LS_P);
        if (sb_ms_read(lp, &l2) != 1 || l2.e[SB_MS_GAMEDATA].code != SB_MSG_FOLDER || l2.e[SB_MS_SPAWN].st != SB_MSS_FAIL ||
            l2.e[SB_MS_SPAWN].code != 2 || l2.end != 2 || l2.game != 1) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Launcher-Datei: gamedata=0x%X spawn=%d end=%d", l2.e[SB_MS_GAMEDATA].code,
                        l2.e[SB_MS_SPAWN].st, l2.end);
        }
        sb_ms_close();
    }
    if (ok) { /* i) Client-Suche: eingebauter absoluter Buildpfad gilt unter Wine nicht; Bericht nennt Arten, keine Pfade */
        char rep[400], cdir[LS_P];
        int hl = 0;
        lcfg_find_client_dir(root, cdir, sizeof cdir, &hl);
        lcfg_client_dir_report(rep, sizeof rep);
        if (!lcfg_build_dir_applicable("D:\\x", 0) ||
            lcfg_build_dir_applicable("E:/y", 1) ||
            lcfg_build_dir_applicable("D:\\x", 1) || !lcfg_build_dir_applicable("relative/dir", 1) ||
            (hl ? lcfg_client_dir_kind() == LCFG_CD_OVERRIDE : lcfg_client_dir_kind() != LCFG_CD_OVERRIDE) ||
            !strstr(rep, "--client-dir=no sb_ldr.exe") || strstr(rep, root) || strstr(rep, tmp)) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Client-Suche: '%s'", rep);
        }
    }
    rm_dir(root);
    if (ok) {
        printf("PASS W713 start diagnosis (gamedata codes, simulated abort per milestone, orderly end, stale game file, "
               "kill of a test process, start hang with minidump while the game keeps running, recovered hang, fallback "
               "on the next start, still running game untouched, launcher milestone file)\n");
        (*pass)++;
    } else {
        printf("FAIL W713 start diagnosis: %s\n", why);
        (*fail)++;
    }
}
#endif
