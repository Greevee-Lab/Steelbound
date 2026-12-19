/* launcher_start.c - W713 PROTON-DIAG: Start-Diagnose im Launcher (Beschreibung launcher_start.h).
 * Kein Fenster, kein Netz; Pfade UTF-8. Der Spielprozess wird hier nie beendet (nur im Selbsttest der eigene
 * Testprozess per eigener PID). */
#include <windows.h>
#include <dbghelp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_start.h"
#include "launcher_testhooks.h" /* W939 V8: g_lst_rt_sim */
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

/* W857 (#253): Shader-Compiler des Prefix vor dem Start. Unter Wine 7.0 kann die eingebaute d3dcompiler_47 gar kein
 * SM4 (E_NOTIMPL), unter Wine 8.0 fehlen Sprachmerkmale der Spiel-Shader; das Spiel endete dann still beim Schritt
 * shader. Dieselbe Probe wie im Spiel (sb_compat_dcomp_probe), einmal je Launcher-Lauf; Launcher und Spiel teilen
 * Prefix und WINEDLLOVERRIDES. Windows: immer der System-Compiler, keine Probe. */
static int g_lst_dc = -1, g_lst_dc_sim = -1;
static unsigned g_lst_dc_hr, g_lst_dc_sim_hr;
static char g_lst_dc_ver[24], g_lst_dc_sim_ver[24];

void lst_shader_sim(int st, unsigned hr, const char *wine_ver)
{
    g_lst_dc_sim = st;
    g_lst_dc_sim_hr = hr;
    strcpy_s(g_lst_dc_sim_ver, sizeof g_lst_dc_sim_ver, wine_ver ? wine_ver : "");
}

int lst_shader_check(unsigned *hr, char *wine_ver, size_t cap)
{
    if (g_lst_dc_sim >= 0) {
        if (hr) *hr = g_lst_dc_sim_hr;
        if (wine_ver && cap) strcpy_s(wine_ver, cap, g_lst_dc_sim_ver);
        return g_lst_dc_sim;
    }
    if (g_lst_dc < 0) {
        if (lst_under_wine()) {
            sb_compat_t c;
            sb_compat_detect(&c);
            g_lst_dc = sb_compat_dcomp_probe(&c);
            g_lst_dc_hr = c.dcomp_hr;
            strcpy_s(g_lst_dc_ver, sizeof g_lst_dc_ver, c.wine_ver);
        } else {
            g_lst_dc = SB_CS_OK;
        }
    }
    if (hr) *hr = g_lst_dc_hr;
    if (wine_ver && cap) strcpy_s(wine_ver, cap, g_lst_dc_ver);
    return g_lst_dc;
}

int lst_shader_blocks(int st)
{
    return st == SB_CS_MISSING || st == SB_CS_NOENTRY || st == SB_CS_FAILED || st == SB_CS_OLD;
}

/* ------------------------------------------------------------------ W866 (#262): Laufzeit-Art, Launcher allein */
/* Befund W866 (WSL, Wine 9.0): liegt nur Steelbound.exe im sichtbaren Ordner (Flatpak-Dokument-Portal), oeffnet der
 * Launcher mit Schluesseln statt Texten (lang\en.lang fehlt, W543) und kann das Spiel nicht starten (sb_ldr.exe
 * fehlt). Mit dem ganzen Ordner startet das Spiel auch unter reinem Wine aus dem Launcher bis ins Menue. */
int lst_portal_path(const char *path)
{
    char b[LS_P];
    const char *p;
    size_t i;
    if (!path) return 0;
    for (i = 0; path[i] && i + 1 < sizeof b; i++) {
        char ch = path[i] == '/' ? '\\' : path[i];
        b[i] = (ch >= 'A' && ch <= 'Z') ? (char)(ch - 'A' + 'a') : ch;
    }
    b[i] = '\0';
    if (strstr(b, "\\run\\flatpak\\doc\\")) return 1;
    for (p = strstr(b, "\\run\\user\\"); p; p = strstr(p + 1, "\\run\\user\\")) {
        const char *q = p + 10; /* "\run\user\" */
        if (*q < '0' || *q > '9') continue;
        while (*q >= '0' && *q <= '9') q++;
        if (strncmp(q, "\\doc\\", 5) == 0) return 1;
    }
    return 0;
}

int lst_runtime_kind(void)
{
    char exe[LS_P];
    sb_compat_t c;
    if (g_lst_rt_sim >= 0) return g_lst_rt_sim;
    if (!lst_under_wine()) return LST_RT_WINDOWS;
    sb_compat_detect(&c);
    if (c.proton || c.steam || c.umu || c.slr) return LST_RT_PROTON; /* auch Steam als Flatpak: Proton zuerst */
    if (GetEnvironmentVariableA("FLATPAK_ID", NULL, 0) > 0 ||
        GetFileAttributesA("Z:\\.flatpak-info") != INVALID_FILE_ATTRIBUTES ||
        (u8_ExeDir(exe, sizeof exe) && lst_portal_path(exe))) {
        return LST_RT_FLATPAK;
    }
    return LST_RT_WINE;
}

int lst_plain_wine(void)
{
    int k = lst_runtime_kind();
    return k == LST_RT_WINE || k == LST_RT_FLATPAK;
}

/* Ohne lang\en.lang gibt es keine Uebersetzung: der Text steht deshalb fest im Launcher (nur ASCII). */
#define LST_STEAM_STEPS                                                                                              \
    "Add Steelbound to Steam as a non-Steam game and start it from there:\n"                                         \
    "1. Unpack the whole Steelbound folder (for example into your home folder).\n"                                   \
    "2. Steam > Games > Add a Non-Steam Game to My Library > Browse > pick Steelbound.exe in that folder.\n"         \
    "3. Right-click the new entry > Properties > Compatibility > force a Proton version.\n"                          \
    "On the Steam Deck do this in Desktop Mode, then play in Game Mode."

int lst_alone_text(int kind, char *out, size_t cap)
{
    static const char head[] = "Steelbound cannot find its own files next to Steelbound.exe "
                               "(lang\\en.lang and sb_ldr.exe are missing).\n\n";
    if (!out || !cap) return 0;
    switch (kind) {
    case LST_RT_FLATPAK:
        _snprintf_s(out, cap, _TRUNCATE, "%s%s", head,
                    "Steelbound runs here in a Flatpak sandbox (for example Bottles or Wine from Flathub, which a "
                    "double-click uses on the Steam Deck). The sandbox shows Steelbound only this one file, not the "
                    "folder around it, so the game cannot start.\n\n" LST_STEAM_STEPS
                    "\n\nAlternatively give that app access to the whole Steelbound folder (for example with Flatseal).");
        break;
    case LST_RT_WINE:
        _snprintf_s(out, cap, _TRUNCATE, "%s%s", head,
                    "Either the Steelbound folder is incomplete, or the program that opened Steelbound.exe can see "
                    "only this one file (for example a sandboxed app such as Bottles or Wine from Flathub).\n\n"
                    LST_STEAM_STEPS);
        break;
    case LST_RT_PROTON:
        _snprintf_s(out, cap, _TRUNCATE, "%s%s", head,
                    "Unpack the whole Steelbound release folder (for example into your home folder) and let Steam "
                    "start the Steelbound.exe inside it.");
        break;
    default:
        _snprintf_s(out, cap, _TRUNCATE, "%s%s", head,
                    "Please extract the whole Steelbound ZIP into a folder and start Steelbound.exe from there - not "
                    "from inside the ZIP.");
        break;
    }
    return (int)strlen(out);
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

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_start_test.inc"
#endif
