/* sb_mstone.c - W713 PROTON-DIAG: Start-Meilensteine (Beschreibung sb_mstone.h). */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include "sb_mstone.h"

static const char *const k_ms[SB_MS_N] = {NULL,     "launcher", "settings", "gamedata", "spawn", "loader",
                                          "config", "d3d11",    "shader",   "image",    "memory", "audio",
                                          "input",  "net",      "frame",    "menu"};
static const char *const k_st[SB_MSS_N] = {"-", "ok", "fail", "skip", "warn", "run"};
/* Frist ohne Fortschritt je Schritt, an dem der Start steht (s). Grosszuegig: Erststart unter Wine/Proton
 * (Shader-Cache, langsame Platte) darf dauern; ein echter Haenger steht danach weiter. */
static const unsigned short k_hang_s[SB_MS_N] = {0, 30, 30, 30, 45, 45, 60, 60, 60, 60, 90, 90, 90, 90, 90, 90};

const char *sb_ms_name(int id) { return id > 0 && id < SB_MS_N ? k_ms[id] : NULL; }
const char *sb_ms_st_name(int st) { return st >= 0 && st < SB_MSS_N ? k_st[st] : k_st[0]; }

int sb_ms_from_name(const char *n)
{
    int i;
    if (!n) return 0;
    for (i = 1; i < SB_MS_N; i++) {
        if (strcmp(k_ms[i], n) == 0) return i;
    }
    return 0;
}

static int st_from_name(const char *n)
{
    int i;
    for (i = 1; i < SB_MSS_N; i++) {
        if (strcmp(k_st[i], n) == 0) return i;
    }
    return 0;
}

static int is_launcher_id(int id) { return id >= SB_MS_LAUNCHER && id <= SB_MS_SPAWN; }

/* Kurzkennung wie sbct_cmp_ok: [a-z0-9.-]{1,20} */
static int tok_ok(const char *s)
{
    size_t i;
    if (!s || !s[0]) return 0;
    for (i = 0; s[i]; i++) {
        char c = s[i];
        if (i >= 20 || !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) return 0;
    }
    return 1;
}

void sb_ms_init(sb_ms_state *s, int role)
{
    memset(s, 0, sizeof *s);
    s->role = role;
}

static unsigned last_t(const sb_ms_state *s, int except)
{
    unsigned t = 0;
    int i;
    for (i = 1; i < SB_MS_N; i++) {
        if (i != except && s->e[i].st != SB_MSS_NONE && s->e[i].t_ms > t) t = s->e[i].t_ms;
    }
    return t;
}

int sb_ms_set(sb_ms_state *s, int id, int st, unsigned code, unsigned now_ms)
{
    sb_ms_ent *e;
    unsigned from;
    if (id <= 0 || id >= SB_MS_N || st <= SB_MSS_NONE || st >= SB_MSS_N) return 0;
    e = &s->e[id];
    if (st == SB_MSS_RUN) {
        if (e->st != SB_MSS_NONE) return 0; /* schon begonnen oder fertig */
        e->st = SB_MSS_RUN;
        e->t_ms = now_ms;
        e->d_ms = 0;
        e->code = 0;
        s->last = id;
        return 1;
    }
    if (e->st == st && e->code == code) return 0;
    from = e->st == SB_MSS_RUN ? e->t_ms : last_t(s, id);
    e->d_ms = now_ms >= from ? now_ms - from : 0;
    e->t_ms = now_ms;
    e->st = st;
    e->code = code;
    s->last = id;
    return 1;
}

static int apf(char *out, int cap, int o, const char *fmt, ...)
{
    va_list ap;
    int n;
    if (o < 0 || o >= cap) return -1;
    va_start(ap, fmt);
    n = _vsnprintf_s(out + o, (size_t)(cap - o), _TRUNCATE, fmt, ap);
    va_end(ap);
    return n < 0 ? -1 : o + n;
}

int sb_ms_format(const sb_ms_state *s, char *out, int cap)
{
    int o, i;
    o = apf(out, cap, 0, "SBMS1 role=%s pid=%u ctime=%llu t0=%u last=%s end=%d exit=%u frames=%u game=%d",
            s->role == SB_MSR_LAUNCHER ? "launcher" : "game", s->pid, s->ctime, s->t0,
            sb_ms_name(s->last) ? sb_ms_name(s->last) : "-", s->end, s->exit_code, s->frames, s->game ? 1 : 0);
    if (s->role == SB_MSR_LAUNCHER) o = apf(out, cap, o, " child=%u cctime=%llu", s->child_pid, s->child_ctime);
    if (tok_ok(s->cmp)) o = apf(out, cap, o, " cmp=%s", s->cmp);
    if (s->dxvk == 1 || s->dxvk == 2) o = apf(out, cap, o, " dxvk=%d", s->dxvk - 1);
    o = apf(out, cap, o, "\n");
    for (i = 1; i < SB_MS_N; i++) {
        const sb_ms_ent *e = &s->e[i];
        if (e->st == SB_MSS_NONE) continue;
        o = apf(out, cap, o, "ms=%s st=%s t=%u d=%u c=%x\n", k_ms[i], k_st[e->st], e->t_ms, e->d_ms, e->code);
    }
    return o;
}

static int num(const char *v, unsigned long long max, unsigned long long *out, int hex)
{
    unsigned long long x = 0;
    int i;
    if (!v[0] || strlen(v) > 20) return 0;
    for (i = 0; v[i]; i++) {
        int d;
        char ch = v[i];
        if (ch >= '0' && ch <= '9') d = ch - '0';
        else if (hex && ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
        else return 0;
        if (x > (max - (unsigned)d) / (hex ? 16u : 10u)) return 0;
        x = x * (hex ? 16u : 10u) + (unsigned)d;
    }
    *out = x;
    return 1;
}

static int parse_head(char *line, sb_ms_state *s)
{
    char *ctx = NULL, *tok = strtok_s(line, " ", &ctx);
    unsigned long long u;
    unsigned seen = 0;
    if (!tok || strcmp(tok, "SBMS1") != 0) return 0;
    while ((tok = strtok_s(NULL, " ", &ctx)) != NULL) {
        char *eq = strchr(tok, '=');
        const char *k, *v;
        unsigned bit;
        int ok;
        if (!eq) return 0;
        *eq = 0;
        k = tok;
        v = eq + 1;
        ok = 0;
        u = 0;
        if (strcmp(k, "role") == 0) {
            bit = 1;
            s->role = strcmp(v, "launcher") == 0 ? SB_MSR_LAUNCHER : strcmp(v, "game") == 0 ? SB_MSR_GAME : 0;
            ok = s->role != 0;
        } else if (strcmp(k, "pid") == 0) { bit = 2; ok = num(v, 0xFFFFFFFFu, &u, 0); s->pid = (unsigned)u; }
        else if (strcmp(k, "ctime") == 0) { bit = 4; ok = num(v, ~0ull, &u, 0); s->ctime = u; }
        else if (strcmp(k, "t0") == 0) { bit = 8; ok = num(v, 0xFFFFFFFFu, &u, 0); s->t0 = (unsigned)u; }
        else if (strcmp(k, "last") == 0) { bit = 16; s->last = sb_ms_from_name(v); ok = s->last || strcmp(v, "-") == 0; }
        else if (strcmp(k, "end") == 0) { bit = 32; ok = num(v, 2, &u, 0); s->end = (int)u; }
        else if (strcmp(k, "exit") == 0) { bit = 64; ok = num(v, 0xFFFFFFFFu, &u, 0); s->exit_code = (unsigned)u; }
        else if (strcmp(k, "frames") == 0) { bit = 128; ok = num(v, 0xFFFFFFFFu, &u, 0); s->frames = (unsigned)u; }
        else if (strcmp(k, "game") == 0) { bit = 256; ok = num(v, 1, &u, 0); s->game = (int)u; }
        else if (strcmp(k, "child") == 0) { bit = 512; ok = num(v, 0xFFFFFFFFu, &u, 0); s->child_pid = (unsigned)u; }
        else if (strcmp(k, "cctime") == 0) { bit = 1024; ok = num(v, ~0ull, &u, 0); s->child_ctime = u; }
        else if (strcmp(k, "cmp") == 0) { bit = 2048; ok = tok_ok(v); if (ok) strcpy_s(s->cmp, sizeof s->cmp, v); }
        else if (strcmp(k, "dxvk") == 0) { bit = 4096; ok = num(v, 1, &u, 0); s->dxvk = (int)u + 1; }
        else return 0;
        if (!ok || (seen & bit)) return 0;
        seen |= bit;
    }
    return (seen & 0x1FFu) == 0x1FFu;
}

static int parse_ms(char *line, sb_ms_state *s)
{
    char *ctx = NULL, *tok;
    int id = 0, st = 0;
    unsigned long long t = 0, d = 0, c = 0;
    unsigned seen = 0;
    for (tok = strtok_s(line, " ", &ctx); tok; tok = strtok_s(NULL, " ", &ctx)) {
        char *eq = strchr(tok, '=');
        unsigned bit;
        int ok;
        if (!eq) return 0;
        *eq = 0;
        if (strcmp(tok, "ms") == 0) { bit = 1; id = sb_ms_from_name(eq + 1); ok = id != 0; }
        else if (strcmp(tok, "st") == 0) { bit = 2; st = st_from_name(eq + 1); ok = st != 0; }
        else if (strcmp(tok, "t") == 0) { bit = 4; ok = num(eq + 1, 0xFFFFFFFFu, &t, 0); }
        else if (strcmp(tok, "d") == 0) { bit = 8; ok = num(eq + 1, 0xFFFFFFFFu, &d, 0); }
        else if (strcmp(tok, "c") == 0) { bit = 16; ok = num(eq + 1, 0xFFFFFFFFu, &c, 1); }
        else return 0;
        if (!ok || (seen & bit)) return 0;
        seen |= bit;
    }
    if (seen != 31u || s->e[id].st != SB_MSS_NONE) return 0;
    s->e[id].st = st;
    s->e[id].t_ms = (unsigned)t;
    s->e[id].d_ms = (unsigned)d;
    s->e[id].code = (unsigned)c;
    return 1;
}

int sb_ms_parse(const char *txt, sb_ms_state *s)
{
    char buf[2048], *line, *ctx = NULL;
    size_t n;
    int first = 1;
    memset(s, 0, sizeof *s);
    if (!txt) return 0;
    n = strlen(txt);
    if (n == 0 || n >= sizeof buf) return 0;
    memcpy(buf, txt, n + 1);
    for (line = strtok_s(buf, "\r\n", &ctx); line; line = strtok_s(NULL, "\r\n", &ctx)) {
        int ok = first ? parse_head(line, s) : parse_ms(line, s);
        if (!ok) {
            memset(s, 0, sizeof *s);
            return 0;
        }
        first = 0;
    }
    if (first) return 0;
    return 1;
}

/* ------------------------------------------------------------------ Auswertung */
int sb_ms_reached(const sb_ms_state *s, int id)
{
    int st;
    if (!s || id <= 0 || id >= SB_MS_N) return 0;
    st = s->e[id].st;
    return st == SB_MSS_OK || st == SB_MSS_SKIP || st == SB_MSS_WARN;
}

int sb_ms_failed(const sb_ms_state *s)
{
    int i;
    for (i = 1; s && i < SB_MS_N; i++) {
        if (s->e[i].st == SB_MSS_FAIL) return i;
    }
    return 0;
}

int sb_ms_progress(const sb_ms_state *s)
{
    int i, p = 0;
    for (i = 1; s && i < SB_MS_N; i++) {
        if (sb_ms_reached(s, i)) p = i;
    }
    return p;
}

static const sb_ms_ent *ent(const sb_ms_state *l, const sb_ms_state *g, int id)
{
    const sb_ms_state *s = is_launcher_id(id) ? l : g;
    return s ? &s->e[id] : NULL;
}

int sb_ms_stop_step(const sb_ms_state *l, const sb_ms_state *g)
{
    int i, p = 0;
    /* Menue erreicht: Start vollstaendig (ein spaeterer Fehler, z. B. ein Zusatz-Shader, gehoert nicht zum Start) */
    if (g && sb_ms_reached(g, SB_MS_MENU)) return 0;
    for (i = 1; i < SB_MS_N; i++) { /* Fehler */
        const sb_ms_ent *e = ent(l, g, i);
        if (e && e->st == SB_MSS_FAIL) return i;
    }
    for (i = 1; i < SB_MS_N; i++) { /* begonnen, nicht beendet */
        const sb_ms_ent *e = ent(l, g, i);
        if (e && e->st == SB_MSS_RUN) return i;
    }
    /* fehlender Teil (NULL) zaehlt weder als erreicht noch als Halt: der Client kennt den Launcher-Teil nicht */
    for (i = 1; i < SB_MS_N; i++) { /* Fortschritt: nur ausgefuehrte Schritte (ein vorab uebersprungener zaehlt nicht) */
        const sb_ms_state *s = is_launcher_id(i) ? l : g;
        if (s && (s->e[i].st == SB_MSS_OK || s->e[i].st == SB_MSS_WARN)) p = i;
    }
    for (i = p + 1; i < SB_MS_N; i++) {
        const sb_ms_state *s = is_launcher_id(i) ? l : g;
        if (s && !sb_ms_reached(s, i)) return i;
    }
    return 0;
}

unsigned sb_ms_hang_limit_s(int step)
{
    return step > 0 && step < SB_MS_N ? k_hang_s[step] : 90u;
}

static const char *ldr_exit_text(unsigned long c)
{
    switch (c) {
    case 11: return "the loader's reserved memory region was damaged";
    case 12: return "the loader could not be placed at its fixed address 0x10000 (address space already in use)";
    case 13: return "the install path is too long for the loader";
    case 14: return "sb_emu.dll could not be loaded (file missing, or a DLL it needs is missing, e.g. the Visual C++ "
                    "2015-2022 runtime)";
    case 15: return "sb_emu.dll does not match sb_ldr.exe (mixed versions)";
    case 0xC0000135ul: return "a required DLL was not found (STATUS_DLL_NOT_FOUND)";
    case 0xC0000139ul: return "a DLL entry point was not found (mixed or outdated DLLs)";
    case 0xC0000142ul: return "a DLL failed to initialise (STATUS_DLL_INIT_FAILED)";
    case 0xC000007Bul: return "a DLL has the wrong format (32-/64-bit mix, STATUS_INVALID_IMAGE_FORMAT)";
    default: return NULL;
    }
}

void sb_ms_cause(int step, const sb_ms_state *l, const sb_ms_state *g, unsigned long ec, int known, char *out,
                 size_t cap)
{
    const sb_ms_ent *e = step > 0 && step < SB_MS_N ? ent(l, g, step) : NULL;
    unsigned c = e ? e->code : 0;
    const char *lx = known ? ldr_exit_text(ec) : NULL;
    char t[300];
    switch (step) {
    case SB_MS_LAUNCHER: strcpy_s(t, sizeof t, "the launcher did not finish starting"); break;
    case SB_MS_SETTINGS: strcpy_s(t, sizeof t, "the settings folder (user.cfg) is not writable"); break;
    case SB_MS_GAMEDATA:
        _snprintf_s(t, sizeof t, _TRUNCATE, "game image %s%s%s",
                    (c & SB_MSG_MISSING) ? "not found" : (c & SB_MSG_DENIED) ? "not readable (permissions)" : "problem",
                    (c & SB_MSG_CASE) ? "; the name on disk differs only in upper/lower case" : "",
                    (c & SB_MSG_DRIVE_Z) ? "; on drive Z:" : "");
        break;
    case SB_MS_SPAWN: _snprintf_s(t, sizeof t, _TRUNCATE, "sb_ldr.exe could not be started (error %u)", c); break;
    case SB_MS_LOADER:
        strcpy_s(t, sizeof t, lx ? lx : "the game process ended or stalled before its engine started (loader, DLLs)");
        lx = NULL;
        break;
    case SB_MS_CONFIG: strcpy_s(t, sizeof t, "reading the configuration / preparing the data folder"); break;
    case SB_MS_D3D11:
        _snprintf_s(t, sizeof t, _TRUNCATE,
                    "no Direct3D 11 device (hr 0x%08X): graphics driver, Vulkan/DXVK or feature level 10.0 missing", c);
        break;
    case SB_MS_SHADER:
        _snprintf_s(t, sizeof t, _TRUNCATE, "the shader compiler d3dcompiler_47.dll is missing or incomplete (hr 0x%08X)", c);
        break;
    case SB_MS_IMAGE:
        _snprintf_s(t, sizeof t, _TRUNCATE, "opening the game image / checking its version did not finish%s",
                    known && ec == 4 ? " (image not usable)" : known && ec == 5 ? " (unsupported version)" : "");
        break;
    case SB_MS_MEMORY: strcpy_s(t, sizeof t, "mapping the game into memory / reserving its address ranges did not finish"); break;
    case SB_MS_AUDIO: strcpy_s(t, sizeof t, "starting the audio output"); break;
    case SB_MS_INPUT: strcpy_s(t, sizeof t, "the game never polled its controller (stalled after the engine started)"); break;
    case SB_MS_NET: strcpy_s(t, sizeof t, "opening the network sockets (UDP IPv4/IPv6)"); break;
    case SB_MS_FRAME: strcpy_s(t, sizeof t, "no first frame was shown (stalled or crashed during the first frame)"); break;
    case SB_MS_MENU: strcpy_s(t, sizeof t, "the game showed frames but did not reach its menu"); break;
    default: strcpy_s(t, sizeof t, "unknown step"); break;
    }
    if (known) {
        _snprintf_s(out, cap, _TRUNCATE, "%s%s%s - exit code 0x%08lX", t, lx ? "; " : "", lx ? lx : "", ec);
    } else {
        _snprintf_s(out, cap, _TRUNCATE, "%s - exit code unknown (the launcher was closed while the game ran)", t);
    }
}

int sb_ms_chain_text(const sb_ms_state *l, const sb_ms_state *g, char *out, size_t cap)
{
    int i;
    size_t u;
    if (!cap) return 0;
    out[0] = 0;
    for (i = 1; i < SB_MS_N; i++) {
        const sb_ms_ent *e = ent(l, g, i);
        u = strlen(out);
        if (u + 2 >= cap) break;
        if (!e || e->st == SB_MSS_NONE) {
            _snprintf_s(out + u, cap - u, _TRUNCATE, "  %-8s -\r\n", k_ms[i]);
        } else {
            _snprintf_s(out + u, cap - u, _TRUNCATE, "  %-8s %-4s at %u ms, took %u ms, code 0x%X\r\n", k_ms[i],
                        k_st[e->st], e->t_ms, e->d_ms, e->code);
        }
    }
    return (int)strlen(out);
}

int sb_ms_exit_is_start_fail(const sb_ms_state *l, const sb_ms_state *g, unsigned long ec, int known)
{
    (void)l;
    if (g && sb_ms_reached(g, SB_MS_MENU)) return 0;
    if (known) return !(ec == 0 || ec == 2 || ec == 5 || ec == 8); /* geordnet bzw. eigene Meldung (W231) */
    if (g && sb_ms_failed(g)) return 1;
    if (g && g->end == 1) return 0; /* geordnet beendet (DLL-Abmeldung beim ExitProcess) */
    return 1;
}

/* ------------------------------------------------------------------ Schreiber */
static SRWLOCK g_lk = SRWLOCK_INIT;
static HANDLE g_f = INVALID_HANDLE_VALUE;
static sb_ms_state g_s;
static unsigned long long g_ct; /* eigene Erzeugungszeit */
static int g_open;

unsigned long long sb_ms_proc_ctime(void *process)
{
    FILETIME c, e, k, u;
    if (!process || !GetProcessTimes((HANDLE)process, &c, &e, &k, &u)) return 0;
    return ((unsigned long long)c.dwHighDateTime << 32) | c.dwLowDateTime;
}

static unsigned now_ms(void)
{
    FILETIME n;
    unsigned long long t;
    GetSystemTimeAsFileTime(&n);
    t = ((unsigned long long)n.dwHighDateTime << 32) | n.dwLowDateTime;
    return g_ct && t > g_ct ? (unsigned)((t - g_ct) / 10000u) : 0u;
}

static void flush_locked(void)
{
    char b[2048];
    int n = sb_ms_format(&g_s, b, (int)sizeof b);
    DWORD w = 0;
    if (g_f == INVALID_HANDLE_VALUE || n <= 0) return;
    SetFilePointer(g_f, 0, NULL, FILE_BEGIN);
    WriteFile(g_f, b, (DWORD)n, &w, NULL);
    SetEndOfFile(g_f);
}

int sb_ms_open(const wchar_t *path, int role, int game)
{
    FILETIME n;
    AcquireSRWLockExclusive(&g_lk);
    if (g_f != INVALID_HANDLE_VALUE) CloseHandle(g_f);
    g_f = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS,
                      FILE_ATTRIBUTE_NORMAL, NULL);
    sb_ms_init(&g_s, role);
    g_s.pid = GetCurrentProcessId();
    g_ct = sb_ms_proc_ctime(GetCurrentProcess());
    g_s.ctime = g_ct;
    GetSystemTimeAsFileTime(&n);
    g_s.t0 = (unsigned)(((((unsigned long long)n.dwHighDateTime << 32) | n.dwLowDateTime) - 116444736000000000ull) /
                        10000000ull);
    g_s.game = game ? 1 : 0;
    g_open = g_f != INVALID_HANDLE_VALUE;
    flush_locked();
    ReleaseSRWLockExclusive(&g_lk);
    return g_open;
}

static sb_ms_log_fn g_log;
void sb_ms_set_log(sb_ms_log_fn fn) { g_log = fn; }

static void log_ent(int id, const sb_ms_ent *e)
{
    char b[160];
    if (!g_log) return;
    _snprintf_s(b, sizeof b, _TRUNCATE, "%s %s at %u ms, took %u ms, code 0x%X", k_ms[id], k_st[e->st], e->t_ms, e->d_ms,
                e->code);
    g_log(b);
}

void sb_ms_mark(int id, int st, unsigned code)
{
    sb_ms_ent e;
    int ch;
    if (!g_open) return;
    AcquireSRWLockExclusive(&g_lk);
    ch = sb_ms_set(&g_s, id, st, code, now_ms());
    if (ch) {
        flush_locked();
        e = g_s.e[id];
    }
    ReleaseSRWLockExclusive(&g_lk);
    if (ch) log_ent(id, &e); /* ausserhalb der Sperre */
}

void sb_ms_begin(int id)
{
    sb_ms_mark(id, SB_MSS_RUN, 0);
}

void sb_ms_frame(void)
{
    static volatile LONG n;
    LONG k;
    if (!g_open) return;
    k = InterlockedIncrement(&n);
    if (k == 1) {
        sb_ms_mark(SB_MS_FRAME, SB_MSS_OK, 0);
    } else if (k == (LONG)SB_MS_MENU_FRAMES + 1) {
        sb_ms_ent e;
        int ch;
        AcquireSRWLockExclusive(&g_lk);
        g_s.frames = (unsigned)k - 1u;
        ch = sb_ms_set(&g_s, SB_MS_MENU, SB_MSS_OK, 0, now_ms());
        if (ch) {
            flush_locked();
            e = g_s.e[SB_MS_MENU];
        }
        ReleaseSRWLockExclusive(&g_lk);
        if (ch) log_ent(SB_MS_MENU, &e);
    }
}

void sb_ms_child(unsigned pid, unsigned long long ctime)
{
    if (!g_open) return;
    AcquireSRWLockExclusive(&g_lk);
    g_s.child_pid = pid;
    g_s.child_ctime = ctime;
    flush_locked();
    ReleaseSRWLockExclusive(&g_lk);
}

void sb_ms_compat(const char *tok, int dxvk)
{
    if (!g_open) return;
    AcquireSRWLockExclusive(&g_lk);
    if (tok_ok(tok)) strcpy_s(g_s.cmp, sizeof g_s.cmp, tok);
    g_s.dxvk = dxvk >= 0 && dxvk <= 2 ? dxvk : 0;
    flush_locked();
    ReleaseSRWLockExclusive(&g_lk);
}

void sb_ms_end(unsigned exit_code, int how)
{
    if (!g_open) return;
    /* auch aus DllMain (Prozessende): nie warten - haelt ein beendeter Thread die Sperre, bleibt die Datei wie sie ist */
    if (!TryAcquireSRWLockExclusive(&g_lk)) return;
    g_s.end = how;
    g_s.exit_code = exit_code;
    flush_locked();
    ReleaseSRWLockExclusive(&g_lk);
}

void sb_ms_close(void)
{
    AcquireSRWLockExclusive(&g_lk);
    if (g_f != INVALID_HANDLE_VALUE) CloseHandle(g_f);
    g_f = INVALID_HANDLE_VALUE;
    g_open = 0;
    ReleaseSRWLockExclusive(&g_lk);
}

int sb_ms_snapshot(sb_ms_state *out)
{
    int o, i;
    /* auch im Absturz-Handler: nie unbegrenzt warten (haelt der abstuerzende Thread die Sperre, gibt es keinen Stand) */
    for (i = 0; i < 50 && !TryAcquireSRWLockShared(&g_lk); i++) Sleep(1);
    if (i >= 50) {
        memset(out, 0, sizeof *out);
        return 0;
    }
    *out = g_s;
    o = g_open;
    ReleaseSRWLockShared(&g_lk);
    return o;
}

int sb_ms_read(const wchar_t *path, sb_ms_state *s)
{
    char b[2048];
    HANDLE f;
    DWORD got = 0;
    memset(s, 0, sizeof *s);
    if (!path || !path[0]) return 0;
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (!ReadFile(f, b, sizeof b - 1, &got, NULL)) got = 0;
    CloseHandle(f);
    b[got] = 0;
    if (got == 0 || got >= sizeof b - 1) return -1;
    return sb_ms_parse(b, s) ? 1 : -1;
}

int sb_ms_write_file(const wchar_t *path, const sb_ms_state *s)
{
    char b[2048];
    int n = sb_ms_format(s, b, (int)sizeof b);
    HANDLE f;
    DWORD w = 0;
    if (n <= 0) return 0;
    f = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    WriteFile(f, b, (DWORD)n, &w, NULL);
    CloseHandle(f);
    return w == (DWORD)n;
}
