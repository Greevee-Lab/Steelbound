/* launcher_gbanana.c - W650 PACK-MGR: GameBanana-Client (Katalog, Download, sichere Installation), ohne Fenster.
 * Ueberblick und Regeln: launcher_gbanana.h. Inflater, MD5, CRC32 und JSON-Leser sind eigener Code (GPL-3.0-or-later
 * wie der Rest), keine Fremdbibliothek. */
#include "launcher_gbanana.h"
#include "launcher_u8.h"
#include "launcher_jdoc.h" /* W827: JSON-Leser (vorher hier) */

#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <io.h>

volatile LONG g_lgb_requests;

static const char *const kErr[LGB_E_N] = {
    "ok", "net", "busy", "http", "host", "redir", "toobig", "badjson", "cancel", "size", "md5", "io",
    "format", "zip", "unsafe", "deny", "bomb", "nopack", "multi", "check", "game", "unavail"
};

const char *lgb_err_code(int e)
{
    return e >= 0 && e < LGB_E_N ? kErr[e] : "net";
}

static int lgb_cancelled(volatile LONG *c)
{
    return c && *c;
}

/* ------------------------------------------------------------------ */
/* URL + Allowlist                                                     */
/* ------------------------------------------------------------------ */
int lgb_host_ok(const char *host)
{
    char h[128];
    size_t i, n;
    if (!host || !host[0]) {
        return 0;
    }
    n = strlen(host);
    if (n >= sizeof h) {
        return 0;
    }
    for (i = 0; i <= n; i++) {
        h[i] = (char)tolower((unsigned char)host[i]);
    }
    if (strcmp(h, "gamebanana.com") == 0 || strcmp(h, "files.gamebanana.com") == 0 ||
        strcmp(h, "images.gamebanana.com") == 0) {
        return 1;
    }
    /* filecacheNN.gamebanana.com (am 30.11./1.12. beobachtet: Weiterleitung von files.gamebanana.com) */
    if (strncmp(h, "filecache", 9) == 0) {
        const char *p = h + 9;
        int d = 0;
        while (*p >= '0' && *p <= '9' && d < 4) {
            p++;
            d++;
        }
        return d >= 1 && d <= 3 && strcmp(p, ".gamebanana.com") == 0;
    }
    return 0;
}

/* https://host/pfad zerlegen: Host (ohne Port), Pfad ab '/'. 0 = keine erlaubte Form. */
static int lgb_url_split(const char *url, char *host, size_t hcap, const char **path)
{
    const char *p, *e;
    size_t n;
    if (!url || _strnicmp(url, "https://", 8) != 0) {
        return 0;
    }
    p = url + 8;
    e = p;
    while (*e && *e != '/' && *e != '?' && *e != '#') {
        if (*e == '@' || *e == ':' || *e == '\\' || (unsigned char)*e <= ' ') {
            return 0; /* keine Anmeldedaten, keine Ports, keine Sonderformen */
        }
        e++;
    }
    n = (size_t)(e - p);
    if (n == 0 || n >= hcap || *e != '/') {
        return 0;
    }
    memcpy(host, p, n);
    host[n] = '\0';
    *path = e;
    return 1;
}

int lgb_url_ok(const char *url, int kind)
{
    char host[128];
    const char *path, *s;
    if (!url || strlen(url) >= 1000 || !lgb_url_split(url, host, sizeof host, &path) || !lgb_host_ok(host)) {
        return 0;
    }
    for (s = url; *s; s++) {
        if ((unsigned char)*s <= ' ' || (unsigned char)*s >= 0x7f || *s == '"' || *s == '\\') {
            return 0;
        }
    }
    if (strstr(path, "/../") || strstr(path, "/./")) {
        return 0;
    }
    if (kind == LGB_K_API) {
        return _stricmp(host, "gamebanana.com") == 0 && strncmp(path, "/apiv11/", 8) == 0;
    }
    if (kind == LGB_K_FILE) {
        const char *d = path + 4;
        if (_stricmp(host, "gamebanana.com") != 0 || strncmp(path, "/dl/", 4) != 0 || !*d) {
            return 0;
        }
        for (; *d; d++) {
            if (*d < '0' || *d > '9') {
                return 0;
            }
        }
        return 1;
    }
    if (kind == LGB_K_IMG) {
        return _stricmp(host, "images.gamebanana.com") == 0 && strncmp(path, "/img/", 5) == 0;
    }
    return 1;
}

/* Location aufloesen: absolut (https://...) oder pfad-absolut (/...) relativ zum Host von base. */
static int lgb_resolve_loc(const char *base, const char *loc, char *out, size_t cap)
{
    char host[128];
    const char *path;
    if (!loc || !loc[0]) {
        return 0;
    }
    if (_strnicmp(loc, "https://", 8) == 0) {
        return strncpy_s(out, cap, loc, _TRUNCATE) == 0;
    }
    if (loc[0] == '/' && loc[1] != '/' && lgb_url_split(base, host, sizeof host, &path)) {
        return _snprintf_s(out, cap, _TRUNCATE, "https://%s%s", host, loc) > 0;
    }
    return 0; /* http://, //host, relative Pfade: nicht erlaubt */
}

/* ------------------------------------------------------------------ */
/* Speicher-Cache (API-Antworten, 10 min) + max. 2 parallele Anfragen  */
/* ------------------------------------------------------------------ */
#define LGB_CACHE_N 24
#define LGB_CACHE_MS (10u * 60u * 1000u)
typedef struct {
    char url[600];
    char *body;
    size_t n;
    ULONGLONG t;
} lgb_cent_t;
static lgb_cent_t g_cache[LGB_CACHE_N];
static SRWLOCK g_cache_lock = SRWLOCK_INIT;
static HANDLE g_sem;
static INIT_ONCE g_sem_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK lgb_sem_init(PINIT_ONCE o, PVOID p, PVOID *ctx)
{
    (void)o;
    (void)p;
    (void)ctx;
    g_sem = CreateSemaphoreW(NULL, 2, 2, NULL);
    return TRUE;
}

void lgb_cache_clear(void)
{
    int i;
    AcquireSRWLockExclusive(&g_cache_lock);
    for (i = 0; i < LGB_CACHE_N; i++) {
        free(g_cache[i].body);
        memset(&g_cache[i], 0, sizeof g_cache[i]);
    }
    ReleaseSRWLockExclusive(&g_cache_lock);
}

static int lgb_cache_get(const char *url, char **out, size_t *n)
{
    int i, hit = 0;
    ULONGLONG now = GetTickCount64();
    AcquireSRWLockShared(&g_cache_lock);
    for (i = 0; i < LGB_CACHE_N; i++) {
        if (g_cache[i].body && strcmp(g_cache[i].url, url) == 0 && now - g_cache[i].t < LGB_CACHE_MS) {
            *out = (char *)malloc(g_cache[i].n + 1);
            if (*out) {
                memcpy(*out, g_cache[i].body, g_cache[i].n + 1);
                *n = g_cache[i].n;
                hit = 1;
            }
            break;
        }
    }
    ReleaseSRWLockShared(&g_cache_lock);
    return hit;
}

static void lgb_cache_put(const char *url, const char *body, size_t n)
{
    int i, slot = 0;
    ULONGLONG old = (ULONGLONG)-1;
    if (strlen(url) >= sizeof g_cache[0].url || n > 4u * 1024u * 1024u) {
        return;
    }
    AcquireSRWLockExclusive(&g_cache_lock);
    for (i = 0; i < LGB_CACHE_N; i++) {
        if (!g_cache[i].body || strcmp(g_cache[i].url, url) == 0) {
            slot = i;
            break;
        }
        if (g_cache[i].t < old) {
            old = g_cache[i].t;
            slot = i;
        }
    }
    free(g_cache[slot].body);
    g_cache[slot].body = (char *)malloc(n + 1);
    if (g_cache[slot].body) {
        memcpy(g_cache[slot].body, body, n);
        g_cache[slot].body[n] = '\0';
        g_cache[slot].n = n;
        g_cache[slot].t = GetTickCount64();
        strcpy_s(g_cache[slot].url, sizeof g_cache[slot].url, url);
    }
    ReleaseSRWLockExclusive(&g_cache_lock);
}

/* ------------------------------------------------------------------ */
/* WinHTTP-Transport                                                   */
/* ------------------------------------------------------------------ */
static void lgb_sleep_real(DWORD ms, volatile LONG *cancel)
{
    while (ms > 0 && !lgb_cancelled(cancel)) {
        DWORD s = ms > 100 ? 100 : ms;
        Sleep(s);
        ms -= s;
    }
}

static int lgb_winhttp(void *tctx, const char *url, int head, lgb_resp_t *r, lgb_sink_fn sink, void *sctx,
                       volatile LONG *cancel)
{
    lgb_client_t *c = (lgb_client_t *)tctx;
    HINTERNET con = NULL, req = NULL;
    wchar_t whost[160], wpath[1000], buf[1100];
    DWORD opt, sz, status = 0;
    int rc = LGB_E_NET;
    if (!c->winhttp) {
        wchar_t ua[96];
        HINTERNET ses;
        _snwprintf_s(ua, 96, _TRUNCATE, L"%S", c->ua);
        /* System-Proxy, keine Anmeldung, keine Cookies (wie der Update-Check, W250/W332) */
        ses = WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!ses) {
            ses = WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        }
        if (!ses) {
            return LGB_E_NET;
        }
        WinHttpSetTimeouts(ses, 8000, 8000, 10000, 20000);
        opt = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
        if (!WinHttpSetOption(ses, WINHTTP_OPTION_SECURE_PROTOCOLS, &opt, sizeof opt)) {
            opt = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
            WinHttpSetOption(ses, WINHTTP_OPTION_SECURE_PROTOCOLS, &opt, sizeof opt);
        }
        c->winhttp = ses;
    }
    {
        char host[128];
        const char *path;
        if (!lgb_url_split(url, host, sizeof host, &path)) {
            return LGB_E_HOST;
        }
        MultiByteToWideChar(CP_UTF8, 0, host, -1, whost, 160);
        MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 1000); /* Pfad samt Abfrage */
        con = WinHttpConnect((HINTERNET)c->winhttp, whost, INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (con) {
            req = WinHttpOpenRequest(con, head ? L"HEAD" : L"GET", wpath, NULL, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        }
    }
    WideCharToMultiByte(CP_UTF8, 0, whost, -1, r->host, (int)sizeof r->host, NULL, NULL);
    if (req) {
        opt = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        WinHttpSetOption(req, WINHTTP_OPTION_DISABLE_FEATURE, &opt, sizeof opt);
        opt = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH; /* nie Windows-Anmeldedaten senden */
        WinHttpSetOption(req, WINHTTP_OPTION_AUTOLOGON_POLICY, &opt, sizeof opt);
        opt = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;  /* Weiterleitungen prueft lgb_get (Allowlist) */
        WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &opt, sizeof opt);
    }
    if (req && !lgb_cancelled(cancel) &&
        WinHttpSendRequest(req, L"Accept: application/json, */*\r\n", (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(req, NULL)) {
        sz = sizeof status;
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &sz, WINHTTP_NO_HEADER_INDEX);
        r->status = (int)status;
        sz = sizeof buf;
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, buf, &sz,
                                WINHTTP_NO_HEADER_INDEX)) {
            WideCharToMultiByte(CP_UTF8, 0, buf, -1, r->location, (int)sizeof r->location, NULL, NULL);
        }
        sz = sizeof buf;
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_RETRY_AFTER, WINHTTP_HEADER_NAME_BY_INDEX, buf, &sz,
                                WINHTTP_NO_HEADER_INDEX)) {
            r->retry_after = _wtoi(buf);
        }
        sz = sizeof buf;
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, buf, &sz,
                                WINHTTP_NO_HEADER_INDEX)) {
            r->length = _wtoi64(buf);
        }
        sz = sizeof buf;
        if (WinHttpQueryHeaders(req, WINHTTP_QUERY_ACCEPT_RANGES, WINHTTP_HEADER_NAME_BY_INDEX, buf, &sz,
                                WINHTTP_NO_HEADER_INDEX)) {
            r->ranges = _wcsicmp(buf, L"bytes") == 0;
        }
        rc = LGB_OK;
        if (status == 200 && !head && sink) {
            static const size_t kChunk = 64 * 1024;
            unsigned char *b = (unsigned char *)malloc(kChunk);
            if (!b) {
                rc = LGB_E_IO;
            }
            while (b && rc == LGB_OK) {
                DWORD got = 0;
                if (lgb_cancelled(cancel)) {
                    rc = LGB_E_CANCEL;
                    break;
                }
                if (!WinHttpReadData(req, b, (DWORD)kChunk, &got)) {
                    rc = LGB_E_NET;
                    break;
                }
                if (got == 0) {
                    break;
                }
                if (!sink(sctx, b, got)) {
                    rc = LGB_E_IO;
                }
            }
            free(b);
        }
    } else if (lgb_cancelled(cancel)) {
        rc = LGB_E_CANCEL;
    }
    if (req) {
        WinHttpCloseHandle(req);
    }
    if (con) {
        WinHttpCloseHandle(con);
    }
    return rc;
}

void lgb_client_init(lgb_client_t *c, const char *version)
{
    memset(c, 0, sizeof *c);
    c->tr = lgb_winhttp;
    c->tctx = c;
    c->sleep_ms = lgb_sleep_real;
    _snprintf_s(c->ua, sizeof c->ua, _TRUNCATE, "Steelbound-Launcher/%s", version && version[0] ? version : "dev");
}

void lgb_client_free(lgb_client_t *c)
{
    if (c->winhttp) {
        WinHttpCloseHandle((HINTERNET)c->winhttp);
        c->winhttp = NULL;
    }
}

/* ------------------------------------------------------------------ */
/* GET mit Weiterleitungen + Wiederholungen                            */
/* ------------------------------------------------------------------ */
static int lgb_request(lgb_client_t *c, const char *url0, int kind, int head, lgb_sink_fn sink, void *sctx,
                       lgb_resp_t *final)
{
    static const DWORD kDelay[3] = { 2000, 5000, 10000 };
    char cur[1024];
    int attempt = 0, net_retry = 0;
    if (!lgb_url_ok(url0, kind)) {
        return LGB_E_HOST;
    }
    InitOnceExecuteOnce(&g_sem_once, lgb_sem_init, NULL, NULL);
    for (;;) {
        lgb_resp_t r;
        int rc, hops = 0, retry;
        strncpy_s(cur, sizeof cur, url0, _TRUNCATE);
        if (sink) {
            sink(sctx, NULL, 0); /* neu beginnen */
        }
        for (;;) {
            memset(&r, 0, sizeof r);
            r.retry_after = -1;
            r.length = -1;
            if (g_sem) {
                WaitForSingleObject(g_sem, INFINITE);
            }
            InterlockedIncrement(&g_lgb_requests);
            c->nreq++;
            rc = c->tr(c->tctx, cur, head, &r, sink, sctx, c->cancel);
            if (g_sem) {
                ReleaseSemaphore(g_sem, 1, NULL);
            }
            if (rc == LGB_OK && (r.status == 301 || r.status == 302 || r.status == 303 || r.status == 307 ||
                                 r.status == 308)) {
                char nxt[1024];
                if (++hops > 5) {
                    return LGB_E_REDIR;
                }
                if (!lgb_resolve_loc(cur, r.location, nxt, sizeof nxt) || !lgb_url_ok(nxt, -1)) {
                    return LGB_E_HOST;
                }
                strcpy_s(cur, sizeof cur, nxt);
                continue;
            }
            break;
        }
        if (rc == LGB_E_CANCEL || lgb_cancelled(c->cancel)) {
            return LGB_E_CANCEL;
        }
        if (rc == LGB_E_IO || rc == LGB_E_HOST) {
            return rc;
        }
        if (rc == LGB_OK && r.status == 200) {
            if (final) {
                *final = r;
            }
            return LGB_OK;
        }
        if (final) {
            *final = r;
        }
        retry = rc != LGB_OK || r.status == 429 || (r.status >= 500 && r.status <= 599);
        if (!retry) {
            return LGB_E_HTTP;
        }
        if (rc != LGB_OK) { /* keine Verbindung: einmal kurz wiederholen, dann melden */
            if (net_retry++ >= 1) {
                return LGB_E_NET;
            }
        } else if (attempt >= 3) {
            return LGB_E_BUSY;
        }
        {
            DWORD d = kDelay[attempt < 3 ? attempt : 2];
            if (rc == LGB_OK && r.retry_after > 0) {
                DWORD ra = (DWORD)(r.retry_after > 30 ? 30 : r.retry_after) * 1000u;
                if (ra > d) {
                    d = ra;
                }
            }
            if (rc == LGB_OK) {
                attempt++;
            }
            c->nretry++;
            c->slept_ms += d;
            c->sleep_ms(d, c->cancel);
            if (lgb_cancelled(c->cancel)) {
                return LGB_E_CANCEL;
            }
        }
    }
}

int lgb_get(lgb_client_t *c, const char *url, int kind, lgb_sink_fn sink, void *sctx, lgb_resp_t *final)
{
    return lgb_request(c, url, kind, 0, sink, sctx, final);
}

int lgb_head(lgb_client_t *c, const char *url, int kind, lgb_resp_t *final)
{
    return lgb_request(c, url, kind, 1, NULL, NULL, final);
}

typedef struct {
    char *buf;
    size_t n, cap, max;
    int over;
} lgb_mem_t;

static int lgb_mem_sink(void *ctx, const void *data, size_t n)
{
    lgb_mem_t *m = (lgb_mem_t *)ctx;
    if (!data) {
        m->n = 0;
        m->over = 0;
        return 1;
    }
    if (m->n + n > m->max) {
        m->over = 1;
        return 0;
    }
    if (m->n + n + 1 > m->cap) {
        size_t nc = m->cap ? m->cap * 2 : 65536;
        char *nb;
        while (nc < m->n + n + 1) {
            nc *= 2;
        }
        nb = (char *)realloc(m->buf, nc);
        if (!nb) {
            return 0;
        }
        m->buf = nb;
        m->cap = nc;
    }
    memcpy(m->buf + m->n, data, n);
    m->n += n;
    m->buf[m->n] = '\0';
    return 1;
}

int lgb_get_mem(lgb_client_t *c, const char *url, int kind, size_t max, char **out, size_t *n)
{
    lgb_mem_t m;
    int rc;
    *out = NULL;
    *n = 0;
    if ((kind == LGB_K_API || kind == LGB_K_IMG) && !c->no_cache && lgb_cache_get(url, out, n)) {
        return LGB_OK;
    }
    memset(&m, 0, sizeof m);
    m.max = max;
    rc = lgb_get(c, url, kind, lgb_mem_sink, &m, NULL);
    if (rc == LGB_E_IO && m.over) {
        rc = LGB_E_TOOBIG;
    }
    if (rc != LGB_OK) {
        free(m.buf);
        return rc;
    }
    if (!m.buf) {
        m.buf = (char *)calloc(1, 1);
        if (!m.buf) {
            return LGB_E_IO;
        }
    }
    if (kind == LGB_K_API || kind == LGB_K_IMG) { /* W650: Vorschaubilder ebenfalls 10 min */
        lgb_cache_put(url, m.buf, m.n);
    }
    *out = m.buf;
    *n = m.n;
    return LGB_OK;
}

/* JSON-Leser: launcher_jdoc.c (W827, vorher hier) */

/* ------------------------------------------------------------------ */
/* HTML -> Text (Beschreibung, Lizenz)                                 */
/* ------------------------------------------------------------------ */
void lgb_html_to_text(const char *in, char *out, size_t cap, int one_line)
{
    size_t o = 0;
    int nl = 0, sp = 0;
    const char *p = in;
    if (!cap) {
        return;
    }
    out[0] = '\0';
    if (!in) {
        return;
    }
    while (*p && o + 4 < cap) {
        if (*p == '<') {
            const char *e = strchr(p, '>');
            int brk;
            if (!e) {
                break;
            }
            brk = _strnicmp(p, "<br", 3) == 0 || _strnicmp(p, "</p", 3) == 0 || _strnicmp(p, "<li", 3) == 0 ||
                  _strnicmp(p, "</h", 3) == 0 || _strnicmp(p, "</div", 5) == 0 || _strnicmp(p, "</tr", 4) == 0 ||
                  _strnicmp(p, "</li", 4) == 0;
            if (_strnicmp(p, "<li", 3) == 0 && !one_line) {
                if (o && out[o - 1] != '\n') {
                    out[o++] = '\n';
                }
                out[o++] = '-';
                out[o++] = ' ';
                nl = 0;
                sp = 1;
            } else if (brk) {
                if (one_line) {
                    if (o && !sp) { /* Zeilenumbruch -> ein Leerzeichen */
                        out[o++] = ' ';
                    }
                    sp = 1;
                } else if (nl < 2 && o) {
                    out[o++] = '\n';
                    nl++;
                    sp = 1;
                }
            }
            /* Inhalt von <script>/<style> ueberspringen */
            if (_strnicmp(p, "<script", 7) == 0 || _strnicmp(p, "<style", 6) == 0) {
                const char *z = strstr(e, "</");
                e = z ? strchr(z, '>') : NULL;
                if (!e) {
                    break;
                }
            }
            p = e + 1;
            continue;
        }
        {
            char ch = *p;
            unsigned cp = 0;
            if (ch == '&') {
                const char *semi = strchr(p, ';');
                if (semi && semi - p <= 8) {
                    size_t L = (size_t)(semi - p);
                    if (L == 4 && strncmp(p, "&amp", 4) == 0) cp = '&';
                    else if (L == 3 && strncmp(p, "&lt", 3) == 0) cp = '<';
                    else if (L == 3 && strncmp(p, "&gt", 3) == 0) cp = '>';
                    else if (L == 5 && strncmp(p, "&quot", 5) == 0) cp = '"';
                    else if (L == 5 && strncmp(p, "&apos", 5) == 0) cp = '\'';
                    else if (L == 5 && strncmp(p, "&nbsp", 5) == 0) cp = ' ';
                    else if (L >= 3 && p[1] != '#') { /* haeufige benannte Zeichen */
                        static const struct { const char *n; unsigned cp; } kEnt[] = {
                            { "times", 0xD7 }, { "hellip", 0x2026 }, { "mdash", 0x2014 }, { "ndash", 0x2013 },
                            { "copy", 0xA9 }, { "reg", 0xAE }, { "trade", 0x2122 }, { "deg", 0xB0 },
                            { "middot", 0xB7 }, { "laquo", 0xAB }, { "raquo", 0xBB }, { "lsquo", 0x2018 },
                            { "rsquo", 0x2019 }, { "ldquo", 0x201C }, { "rdquo", 0x201D }, { "bull", 0x2022 },
                            { "auml", 0xE4 }, { "ouml", 0xF6 }, { "uuml", 0xFC }, { "Auml", 0xC4 },
                            { "Ouml", 0xD6 }, { "Uuml", 0xDC }, { "szlig", 0xDF }, { "eacute", 0xE9 },
                            { "rarr", 0x2192 }, { "larr", 0x2190 }
                        };
                        size_t k;
                        for (k = 0; k < sizeof kEnt / sizeof kEnt[0]; k++) {
                            if (strlen(kEnt[k].n) == L - 1 && strncmp(p + 1, kEnt[k].n, L - 1) == 0) {
                                cp = kEnt[k].cp;
                                break;
                            }
                        }
                    }
                    else if (L >= 3 && p[1] == '#') {
                        cp = (p[2] == 'x' || p[2] == 'X') ? (unsigned)strtoul(p + 3, NULL, 16)
                                                          : (unsigned)strtoul(p + 2, NULL, 10);
                    }
                    if (cp) {
                        p = semi + 1;
                    }
                }
            }
            if (!cp) {
                cp = (unsigned char)ch;
                p++;
                if (cp == '\r') {
                    continue;
                }
                if (cp == '\n' || cp == '\t') {
                    cp = ' ';
                }
                if (cp >= 0x80) { /* UTF-8-Byte unveraendert */
                    out[o++] = (char)cp;
                    nl = 0;
                    sp = 0;
                    continue;
                }
            }
            if (cp == ' ') {
                if (!sp && o) {
                    out[o++] = ' ';
                }
                sp = 1;
                continue;
            }
            if (cp < 0x20 || cp == 0x7f || (cp >= 0xD800 && cp < 0xE000) || cp > 0x10FFFF) {
                continue;
            }
            jd_utf8(cp, out, cap, &o);
            nl = 0;
            sp = 0;
        }
    }
    while (o && (out[o - 1] == ' ' || out[o - 1] == '\n')) {
        o--;
    }
    out[o] = '\0';
    /* Leerzeichen am Zeilenanfang entfernen */
    {
        char *r = out, *w = out;
        int bol = 1;
        while (*r) {
            if (bol && *r == ' ') {
                r++;
                continue;
            }
            bol = *r == '\n';
            *w++ = *r++;
        }
        *w = '\0';
    }
}

/* ------------------------------------------------------------------ */
/* Katalog                                                             */
/* ------------------------------------------------------------------ */
const char *lgb_sort_api(int sort)
{
    switch (sort) {
    case LGB_SORT_NEW: return "Generic_Newest";
    case LGB_SORT_DOWNLOADS: return "Generic_MostDownloaded";
    case LGB_SORT_LIKES: return "Generic_MostLiked"; /* W894 N2: 14.12. live 200 mit Eintraegen (ungueltige liefern nichts) */
    case LGB_SORT_NAME: return "Generic_Alphabetically";
    default: return "Generic_LatestModified"; /* am 1.12. geprueft (Generic_LatestUpdated liefert nichts) */
    }
}

void lgb_mod_url(int mod_id, char *out, size_t cap)
{
    _snprintf_s(out, cap, _TRUNCATE, "https://gamebanana.com/mods/%d", mod_id);
}

void lgb_report_url(int mod_id, char *out, size_t cap)
{
    /* Melden ueber die Seite auf GameBanana (Menue "Report" der Einreichung); kein eigenes Formular */
    _snprintf_s(out, cap, _TRUNCATE, "https://gamebanana.com/mods/%d", mod_id);
}

static int lgb_cat_from_url(const char *u)
{
    const char *p = u ? strstr(u, "/cats/") : NULL;
    return p ? atoi(p + 6) : 0;
}

/* W892 Nachtrag 2: Art aus dem Kategorienamen (Mod/Categories liefert fuer neue Spielseiten nur "Other/Misc") */
int lgb_cat_kind(const char *name)
{
    static const char *const kCtrl[] = { "Controls" };
    static const char *const kLoad[] = { "Loadouts", "VT configurations", "VT configs" };
    static const char *const kCol[] = { "Color Pattern", "Color Patterns", "VT color schemes", "VT colors" }; /* W897 2c */
    static const char *const kIns[] = { "Insignia", "Insignias", "Insignia packs", "Insignia pack", "Emblems", "Emblem" }; /* W928 */
    char b[64];
    const unsigned char *q;
    size_t i, a, e;
    if (!name) return LGB_KIND_PACK;
    for (q = (const unsigned char *)name; *q; q++) {
        if (*q >= 0x80) return LGB_KIND_PACK;
    }
    for (a = 0; name[a] == ' '; a++) {
    }
    e = strlen(name);
    while (e > a && name[e - 1] == ' ') e--;
    if (e - a >= sizeof b) return LGB_KIND_PACK;
    memcpy(b, name + a, e - a);
    b[e - a] = '\0';
    for (i = 0; i < sizeof kCtrl / sizeof kCtrl[0]; i++)
        if (_stricmp(b, kCtrl[i]) == 0) return LGB_KIND_CONTROLS;
    for (i = 0; i < sizeof kLoad / sizeof kLoad[0]; i++)
        if (_stricmp(b, kLoad[i]) == 0) return LGB_KIND_LOADOUT;
    for (i = 0; i < sizeof kCol / sizeof kCol[0]; i++)
        if (_stricmp(b, kCol[i]) == 0) return LGB_KIND_COLORS;
    for (i = 0; i < sizeof kIns / sizeof kIns[0]; i++)
        if (_stricmp(b, kIns[i]) == 0) return LGB_KIND_INSIG;
    return LGB_KIND_PACK;
}

/* W894 Nachtrag 2: Zaehler aus dem Katalog (fremde Daten): negativ/unsinnig gross = 0 */
static int lgb_count(long long v)
{
    return v > 0 && v < 2000000000LL ? (int)v : 0;
}

static void lgb_parse_mod(const jdoc_t *d, int r, lgb_mod_t *m)
{
    int s, im;
    char u[300];
    memset(m, 0, sizeof *m);
    m->id = (int)jd_ll(d, jd_get(d, r, "_idRow"));
    jd_str(d, jd_get(d, r, "_sName"), m->name, sizeof m->name);
    jd_str(d, jd_get(d, r, "_sVersion"), m->version, sizeof m->version);
    m->t_added = jd_ll(d, jd_get(d, r, "_tsDateAdded"));
    m->t_mod = jd_ll(d, jd_get(d, r, "_tsDateModified"));
    m->likes = lgb_count(jd_ll(d, jd_get(d, r, "_nLikeCount")));
    m->views = lgb_count(jd_ll(d, jd_get(d, r, "_nViewCount")));
    s = jd_get(d, r, "_aSubmitter");
    jd_str(d, jd_get(d, s, "_sName"), m->submitter, sizeof m->submitter);
    s = jd_get(d, r, "_aRootCategory");
    jd_str(d, jd_get(d, s, "_sName"), m->cat_name, sizeof m->cat_name);
    jd_str(d, jd_get(d, s, "_sProfileUrl"), u, sizeof u);
    m->cat_id = lgb_cat_from_url(u);
    m->kind = lgb_cat_kind(m->cat_name);
    if (m->kind == LGB_KIND_PACK) { /* W892 Nachtrag 2: Unterkategorie "Controls"/"Loadouts" unter anderer Wurzel */
        char sub[64];
        jd_str(d, jd_get(d, jd_get(d, r, "_aCategory"), "_sName"), sub, sizeof sub);
        m->kind = lgb_cat_kind(sub);
    }
    s = jd_get(d, jd_get(d, r, "_aPreviewMedia"), "_aImages");
    im = jd_item(d, s, 0);
    if (im >= 0) {
        char base[200], f[120];
        jd_str(d, jd_get(d, im, "_sBaseUrl"), base, sizeof base);
        jd_str(d, jd_get(d, im, "_sFile220"), f, sizeof f);
        if (!f[0]) {
            jd_str(d, jd_get(d, im, "_sFile100"), f, sizeof f);
        }
        if (base[0] && f[0] && !strchr(f, '/')) {
            _snprintf_s(m->thumb, sizeof m->thumb, _TRUNCATE, "%s/%s", base, f);
            if (!lgb_url_ok(m->thumb, LGB_K_IMG)) {
                m->thumb[0] = '\0';
            }
        }
    }
}

/* Eine Seite Mod/Index: Mods (gefiltert nach cat_id > 0) nach mods[cap], *nrec = Eintraege der Seite (alle Arten) */
static int lgb_parse_page(const char *js, size_t n, int cat_id, lgb_mod_t *mods, int cap, int *cnt, int *total,
                          int *complete, int *nrec)
{
    jdoc_t d;
    int recs, meta, k, c;
    *cnt = *total = *complete = *nrec = 0;
    if (!jd_parse(&d, js, n) || d.t[0].type != JT_OBJ) {
        jd_free(&d);
        return LGB_E_BADJSON;
    }
    meta = jd_get(&d, 0, "_aMetadata");
    *total = (int)jd_ll(&d, jd_get(&d, meta, "_nRecordCount"));
    *complete = jd_bool(&d, jd_get(&d, meta, "_bIsComplete"));
    recs = jd_get(&d, 0, "_aRecords");
    if (recs < 0 || d.t[recs].type != JT_ARR) {
        jd_free(&d);
        return LGB_E_BADJSON;
    }
    *nrec = d.t[recs].size;
    for (c = 0, k = recs + 1; c < d.t[recs].size && k < d.n; c++, k = jd_skip(&d, k)) {
        lgb_mod_t m;
        int mn = jd_get(&d, k, "_sModelName");
        if (d.t[k].type != JT_OBJ || (mn >= 0 && !jd_is(&d, mn, "Mod"))) {
            continue; /* nur Mods (keine Tools/Fragen/...) */
        }
        lgb_parse_mod(&d, k, &m);
        if (m.id <= 0 || (cat_id > 0 && m.cat_id != cat_id)) {
            continue;
        }
        if (*cnt < cap) {
            mods[(*cnt)++] = m;
        }
    }
    jd_free(&d);
    return LGB_OK;
}

int lgb_parse_list(const char *js, size_t n, int cat_id, lgb_list_t *out)
{
    int nrec;
    memset(out, 0, sizeof *out);
    return lgb_parse_page(js, n, cat_id, out->mods, LGB_PERPAGE, &out->n, &out->total, &out->complete, &nrec);
}

static int lgb_suffix_is(const char *n, const char *suf)
{
    size_t a = strlen(n), b = strlen(suf);
    return a > b && _stricmp(n + a - b, suf) == 0;
}

/* Version aus dem Dateinamen der Studio-Konvention <pack-id>-<version>.zip|.sbpack (keine Pflicht). */
static void lgb_ver_from_name(const char *name, char *out, size_t cap)
{
    char b[160], *dot, *p;
    out[0] = '\0';
    strncpy_s(b, sizeof b, name, _TRUNCATE);
    dot = strrchr(b, '.');
    if (!dot) {
        return;
    }
    *dot = '\0';
    for (p = b + strlen(b); p > b; p--) {
        if (p[-1] == '-' && p[0] >= '0' && p[0] <= '9') {
            const char *q = p;
            int dots = 0, ok = 1;
            for (; *q; q++) {
                if (*q == '.') {
                    dots++;
                } else if (!(*q >= '0' && *q <= '9') && !(dots >= 2 && (isalnum((unsigned char)*q) || *q == '-'))) {
                    ok = 0;
                    break;
                }
            }
            if (ok && dots >= 1) {
                strncpy_s(out, cap, p, _TRUNCATE);
            }
            return;
        }
    }
}

int lgb_file_installable(const lgb_file_t *f)
{
    return f->state == LGB_FS_OK;
}

int lgb_parse_detail(const char *js, size_t n, lgb_detail_t *d)
{
    jdoc_t j;
    int fa, k, c, s;
    char lic[2048];
    memset(d, 0, sizeof *d);
    if (!jd_parse(&j, js, n) || j.t[0].type != JT_OBJ) {
        jd_free(&j);
        return LGB_E_BADJSON;
    }
    d->id = (int)jd_ll(&j, jd_get(&j, 0, "_idRow"));
    d->trashed = jd_bool(&j, jd_get(&j, 0, "_bIsTrashed"));
    d->withheld = jd_bool(&j, jd_get(&j, 0, "_bIsWithheld"));
    jd_str(&j, jd_get(&j, 0, "_sLicense"), lic, sizeof lic);
    lgb_html_to_text(lic, d->license, sizeof d->license, 1);
    jd_str(&j, jd_get(&j, 0, "_sName"), d->name, sizeof d->name);
    jd_str(&j, jd_get(&j, 0, "_sVersion"), d->version, sizeof d->version);
    d->t_added = jd_ll(&j, jd_get(&j, 0, "_tsDateAdded"));
    d->t_mod = jd_ll(&j, jd_get(&j, 0, "_tsDateModified"));
    d->downloads = lgb_count(jd_ll(&j, jd_get(&j, 0, "_nDownloadCount")));
    d->likes = lgb_count(jd_ll(&j, jd_get(&j, 0, "_nLikeCount")));
    s = jd_get(&j, 0, "_aSubmitter");
    jd_str(&j, jd_get(&j, s, "_sName"), d->submitter, sizeof d->submitter);
    s = jd_get(&j, 0, "_sText");
    if (s >= 0) {
        size_t L = (size_t)(j.t[s].end - j.t[s].start) + 1;
        char *raw = (char *)malloc(L);
        if (raw) {
            jd_str(&j, s, raw, L);
            lgb_html_to_text(raw, d->text, sizeof d->text, 0);
            free(raw);
        }
    }
    s = jd_get(&j, 0, "_aCredits");
    if (s >= 0 && j.t[s].type == JT_ARR) { /* "Gruppe: Name (Rolle), Name; Gruppe2: ..." */
        size_t o = 0;
        for (c = 0, k = s + 1; c < j.t[s].size && k < j.n; c++, k = jd_skip(&j, k)) {
            char g[64], nm[64], role[64];
            int au = jd_get(&j, k, "_aAuthors"), a, kk;
            jd_str(&j, jd_get(&j, k, "_sGroupName"), g, sizeof g);
            if (o && o + 2 < sizeof d->credits) {
                d->credits[o++] = ';';
                d->credits[o++] = ' ';
            }
            if (g[0] && o + 1 < sizeof d->credits) {
                _snprintf_s(d->credits + o, sizeof d->credits - o, _TRUNCATE, "%s: ", g);
                o = strlen(d->credits);
            }
            for (a = 0, kk = au + 1; au >= 0 && a < j.t[au].size && kk < j.n; a++, kk = jd_skip(&j, kk)) {
                jd_str(&j, jd_get(&j, kk, "_sName"), nm, sizeof nm);
                jd_str(&j, jd_get(&j, kk, "_sRole"), role, sizeof role);
                if (o >= sizeof d->credits - 1) {
                    break;
                }
                _snprintf_s(d->credits + o, sizeof d->credits - o, _TRUNCATE, "%s%s%s%s%s", a ? ", " : "", nm,
                            role[0] && _stricmp(role, g) != 0 ? " (" : "", role[0] && _stricmp(role, g) != 0 ? role : "",
                            role[0] && _stricmp(role, g) != 0 ? ")" : "");
                o = strlen(d->credits);
            }
        }
    }
    fa = jd_get(&j, 0, "_aFiles");
    for (c = 0, k = fa + 1; fa >= 0 && j.t[fa].type == JT_ARR && c < j.t[fa].size && k < j.n;
         c++, k = jd_skip(&j, k)) {
        lgb_file_t *f;
        char st[32], res[32], avs[32], avr[32];
        if (d->nfiles >= LGB_MAXFILES || j.t[k].type != JT_OBJ) {
            continue;
        }
        f = &d->files[d->nfiles];
        memset(f, 0, sizeof *f);
        f->id = (int)jd_ll(&j, jd_get(&j, k, "_idRow"));
        jd_str(&j, jd_get(&j, k, "_sFile"), f->name, sizeof f->name);
        f->size = jd_ll(&j, jd_get(&j, k, "_nFilesize"));
        f->t_added = jd_ll(&j, jd_get(&j, k, "_tsDateAdded"));
        jd_str(&j, jd_get(&j, k, "_sMd5Checksum"), f->md5, sizeof f->md5);
        jd_str(&j, jd_get(&j, k, "_sDescription"), f->desc, sizeof f->desc);
        jd_str(&j, jd_get(&j, k, "_sVersion"), f->version, sizeof f->version);
        if (!f->version[0]) {
            lgb_ver_from_name(f->name, f->version, sizeof f->version);
        }
        f->archived = jd_bool(&j, jd_get(&j, k, "_bIsArchived"));
        jd_str(&j, jd_get(&j, k, "_sAnalysisState"), st, sizeof st);
        jd_str(&j, jd_get(&j, k, "_sAnalysisResult"), res, sizeof res);
        jd_str(&j, jd_get(&j, k, "_sAvState"), avs, sizeof avs);
        jd_str(&j, jd_get(&j, k, "_sAvResult"), avr, sizeof avr);
        if (f->id <= 0) {
            continue;
        }
        /* Download nur ueber https://gamebanana.com/dl/<Datei-ID> (eigene URL, nicht die gelieferte) */
        _snprintf_s(f->url, sizeof f->url, _TRUNCATE, "https://gamebanana.com/dl/%d", f->id);
        if (!lgb_suffix_is(f->name, ".zip") && !lgb_suffix_is(f->name, ".sbpack")) {
            f->state = LGB_FS_SUFFIX;
        } else if (strcmp(st, "done") != 0 || strcmp(res, "ok") != 0 || strlen(f->md5) != 32 || f->size <= 0) {
            f->state = LGB_FS_SCAN;
        } else if (avs[0] && (strcmp(avs, "done") != 0 || strcmp(avr, "clean") != 0)) {
            f->state = LGB_FS_AV;
        }
        d->nfiles++;
    }
    jd_free(&j);
    return LGB_OK;
}

int lgb_installable_count(const lgb_detail_t *d)
{
    int i, n = 0;
    if (d->trashed || d->withheld) {
        return 0;
    }
    for (i = 0; i < d->nfiles; i++) {
        n += lgb_file_installable(&d->files[i]);
    }
    return n;
}

int lgb_newest_file(const lgb_detail_t *d)
{
    int i, best = -1;
    if (d->trashed || d->withheld) {
        return -1;
    }
    for (i = 0; i < d->nfiles; i++) {
        const lgb_file_t *f = &d->files[i];
        if (!lgb_file_installable(f)) {
            continue;
        }
        if (best < 0 || f->t_added > d->files[best].t_added ||
            (f->t_added == d->files[best].t_added && f->id > d->files[best].id)) {
            best = i;
        }
    }
    return best;
}

static void lgb_urlenc(const char *s, char *out, size_t cap)
{
    static const char hx[] = "0123456789ABCDEF";
    size_t o = 0;
    for (; *s && o + 4 < cap; s++) {
        unsigned char ch = (unsigned char)*s;
        if (isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            out[o++] = (char)ch;
        } else {
            out[o++] = '%';
            out[o++] = hx[ch >> 4];
            out[o++] = hx[ch & 15];
        }
    }
    out[o] = '\0';
}

static void lgb_index_url(int game_id, int cat_id, const char *search, int sort, int page, int perpage, char *url,
                          size_t cap)
{
    char q[300] = "", catq[64] = "";
    if (search && search[0]) {
        char e[240];
        lgb_urlenc(search, e, sizeof e);
        _snprintf_s(q, sizeof q, _TRUNCATE, "&_aFilters%%5BGeneric_Name%%5D=contains,%s", e);
    }
    if (cat_id > 0) {
        _snprintf_s(catq, sizeof catq, _TRUNCATE, "&_aFilters%%5BGeneric_Category%%5D=%d", cat_id);
    }
    _snprintf_s(url, cap, _TRUNCATE,
                "https://gamebanana.com/apiv11/Mod/Index?_nPage=%d&_nPerpage=%d&_aFilters%%5BGeneric_Game%%5D=%d%s%s"
                "&_sSort=%s",
                page < 1 ? 1 : page, perpage, game_id, catq, q, lgb_sort_api(sort));
}

int lgb_list(lgb_client_t *c, int game_id, int cat_id, const char *search, int sort, int page, lgb_list_t *out)
{
    char url[900];
    char *body;
    size_t n;
    int rc;
    memset(out, 0, sizeof *out);
    if (game_id <= 0) {
        return LGB_E_HTTP;
    }
    lgb_index_url(game_id, cat_id, search, sort, page, LGB_PERPAGE, url, sizeof url);
    rc = lgb_get_mem(c, url, LGB_K_API, 2u * 1024u * 1024u, &body, &n);
    if (rc != LGB_OK) {
        return rc;
    }
    rc = lgb_parse_list(body, n, 0, out); /* Kategorie filtert der Server (Unterkategorien eingeschlossen) */
    free(body);
    return rc;
}

/* W892 Nachtrag 2: Mod/Categories ist fuer neue Spielseiten unbrauchbar (nur "Other/Misc"); die Art steht aber in jedem
 * Mod-Eintrag. Daher: ganzen Katalog (Suche/Sortierung serverseitig, Seiten zu 50, hoechstens LGB_SCAN_PAGES) holen,
 * je Eintrag einordnen und clientseitig blaettern - eine Abfrage-Art fuer alle drei Arten, "alles andere = Texturpaket"
 * braucht keine Kategorie-ID, Seitenzahl und Summe stimmen. */
int lgb_list_kind(lgb_client_t *c, int game_id, int kind, const char *search, int sort, int page, lgb_list_t *out)
{
    /* W892 Nachtrag 3: Puffer je Aufruf (jeder Listenauftrag laeuft in einem eigenen Thread; ein gemeinsamer
     * statischer Puffer mischte ID und Name/Bild zweier Mods). ids: bereits gezaehlte Mods dieser Art (entdoppeln,
     * falls sich der Katalog zwischen zwei Seitenabrufen verschiebt). */
    lgb_mod_t *buf;
    int *ids, nids = 0, rc_all = LGB_OK;
    char url[900];
    const int first = ((page < 1 ? 1 : page) - 1) * LGB_PERPAGE;
    int p, seen = 0, all = 0;
    memset(out, 0, sizeof *out);
    if (game_id <= 0) {
        return LGB_E_HTTP;
    }
    buf = (lgb_mod_t *)malloc(sizeof *buf * LGB_SCAN_PERPAGE);
    ids = (int *)malloc(sizeof *ids * LGB_SCAN_PERPAGE * LGB_SCAN_PAGES);
    if (!buf || !ids) {
        free(buf);
        free(ids);
        return LGB_E_IO;
    }
    for (p = 1; p <= LGB_SCAN_PAGES; p++) {
        char *body;
        size_t n;
        int rc, cnt, tot, comp, nrec, i;
        lgb_index_url(game_id, 0, search, sort, p, LGB_SCAN_PERPAGE, url, sizeof url);
        rc = lgb_get_mem(c, url, LGB_K_API, 2u * 1024u * 1024u, &body, &n);
        if (rc != LGB_OK) {
            rc_all = rc;
            break;
        }
        rc = lgb_parse_page(body, n, 0, buf, LGB_SCAN_PERPAGE, &cnt, &tot, &comp, &nrec);
        free(body);
        if (rc != LGB_OK) {
            rc_all = rc;
            break;
        }
        for (i = 0; i < cnt; i++) {
            int d, dup = 0;
            if (kind == LGB_KIND_ALL_NOVT ? LGB_KIND_LOC_ONLY(buf[i].kind)
                                          : kind != LGB_KIND_ALL && buf[i].kind != kind) {
                continue; /* W894: All = jede Art, All ohne VT = SB */
            }
            for (d = 0; d < nids && !dup; d++) {
                dup = ids[d] == buf[i].id;
            }
            if (dup) {
                continue;
            }
            if (nids < LGB_SCAN_PERPAGE * LGB_SCAN_PAGES) {
                ids[nids++] = buf[i].id;
            }
            if (seen >= first && out->n < LGB_PERPAGE) {
                out->mods[out->n++] = buf[i];
            }
            seen++;
        }
        all += nrec;
        if (nrec < LGB_SCAN_PERPAGE || comp || (tot > 0 && all >= tot)) {
            break;
        }
    }
    free(buf);
    free(ids);
    if (rc_all != LGB_OK) {
        memset(out, 0, sizeof *out); /* nichts halb */
        return rc_all;
    }
    out->total = seen;
    out->complete = p <= LGB_SCAN_PAGES;
    out->capped = !out->complete;
    return LGB_OK;
}

static int lgb_detail_get(lgb_client_t *c, int mod_id, const char *what, lgb_detail_t *d)
{
    char url[200];
    char *body;
    size_t n;
    int rc;
    memset(d, 0, sizeof *d);
    if (mod_id <= 0) {
        return LGB_E_HTTP;
    }
    _snprintf_s(url, sizeof url, _TRUNCATE, "https://gamebanana.com/apiv11/Mod/%d/%s", mod_id, what);
    rc = lgb_get_mem(c, url, LGB_K_API, 4u * 1024u * 1024u, &body, &n);
    if (rc != LGB_OK) {
        return rc;
    }
    rc = lgb_parse_detail(body, n, d);
    free(body);
    if (rc == LGB_OK && d->id == 0) {
        d->id = mod_id;
    }
    return rc;
}

int lgb_profile(lgb_client_t *c, int mod_id, lgb_detail_t *d)
{
    return lgb_detail_get(c, mod_id, "ProfilePage", d);
}

int lgb_files(lgb_client_t *c, int mod_id, lgb_detail_t *d)
{
    return lgb_detail_get(c, mod_id, "DownloadPage", d);
}

/* ------------------------------------------------------------------ */
/* Spielseite finden (24-h-Cache)                                      */
/* ------------------------------------------------------------------ */
const char *const kLgbTitles[2] = { "Steel Battalion", "Steel Battalion: Line of Contact" };

void lgb_norm_title(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    for (; in && *in && o + 1 < cap; in++) {
        unsigned char ch = (unsigned char)*in;
        if (ch >= 0x80 || isalnum(ch)) {
            out[o++] = (char)(ch < 0x80 ? tolower(ch) : ch);
        }
    }
    if (cap) {
        out[o] = '\0';
    }
}

int lgb_parse_game_search(const char *js, size_t n, const char *title, int *id, int *matches)
{
    jdoc_t d;
    int recs, k, c;
    char want[160];
    *id = 0;
    *matches = 0;
    if (!jd_parse(&d, js, n) || d.t[0].type != JT_OBJ) {
        jd_free(&d);
        return LGB_E_BADJSON;
    }
    lgb_norm_title(title, want, sizeof want);
    recs = jd_get(&d, 0, "_aRecords");
    for (c = 0, k = recs + 1; recs >= 0 && d.t[recs].type == JT_ARR && c < d.t[recs].size && k < d.n;
         c++, k = jd_skip(&d, k)) {
        char nm[200], nn[200];
        int mn = jd_get(&d, k, "_sModelName"), rid;
        if (mn >= 0 && !jd_is(&d, mn, "Game")) {
            continue;
        }
        jd_str(&d, jd_get(&d, k, "_sName"), nm, sizeof nm);
        lgb_norm_title(nm, nn, sizeof nn);
        rid = (int)jd_ll(&d, jd_get(&d, k, "_idRow"));
        if (rid > 0 && nn[0] && strcmp(nn, want) == 0) {
            if (*matches == 0 || *id != rid) {
                (*matches)++;
            }
            *id = rid;
        }
    }
    jd_free(&d);
    if (*matches != 1) {
        *id = 0;
    }
    return LGB_OK;
}

static int lgb_cache_read(const char *path, int game, time_t now, lgb_game_t *out)
{
    FILE *f = NULL;
    char line[200], key[16];
    int found = 0;
    if (!path || !path[0] || u8_fopen_s(&f, path, "r") != 0 || !f) {
        return 0;
    }
    _snprintf_s(key, sizeof key, _TRUNCATE, "%s=", game ? "loc" : "sb");
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, key, strlen(key)) == 0) {
            int id = 0, st = 0;
            long long t = 0;
            if (sscanf_s(line + strlen(key), "%d %d %lld", &id, &st, &t) == 3 && t <= (long long)now &&
                (long long)now - t < 24LL * 3600LL && (st == LGB_GS_NONE || st == LGB_GS_FOUND || st == LGB_GS_AMBIG)) {
                out->id = st == LGB_GS_FOUND ? id : 0;
                out->state = st;
                out->cached = 1;
                found = 1;
            }
        }
    }
    fclose(f);
    return found;
}

static void lgb_cache_write(const char *path, int game, const lgb_game_t *g, time_t now)
{
    FILE *f = NULL;
    char other[200] = "", line[200], key[16];
    if (!path || !path[0]) {
        return;
    }
    _snprintf_s(key, sizeof key, _TRUNCATE, "%s=", game ? "sb" : "loc"); /* Zeile des anderen Spiels behalten */
    if (u8_fopen_s(&f, path, "r") == 0 && f) {
        while (fgets(line, sizeof line, f)) {
            if (strncmp(line, key, strlen(key)) == 0) {
                strcpy_s(other, sizeof other, line);
            }
        }
        fclose(f);
    }
    if (u8_fopen_s(&f, path, "w") == 0 && f) {
        fputs("# W650: GameBanana-Spielseite (Suche, 24 h gueltig; id state time)\n", f);
        if (other[0]) {
            fputs(other, f);
        }
        fprintf(f, "%s=%d %d %lld\n", game ? "loc" : "sb", g->id, g->state, (long long)now);
        fclose(f);
    }
}

void lgb_resolve_game(lgb_client_t *c, int game, int cfg_id, const char *cache_path, time_t now, lgb_game_t *out)
{
    char url[300], enc[120];
    char *body;
    size_t n;
    int rc, id = 0, m = 0;
    memset(out, 0, sizeof *out);
    game = game ? 1 : 0;
    if (cfg_id > 0) { /* gesetzte Konfig-ID hat immer Vorrang */
        out->id = cfg_id;
        out->state = LGB_GS_CFG;
        return;
    }
    if (game == 1) { /* W892 Nachtrag 2: LoC-Seite 26692 - die Spielsuche der API findet sie nicht */
        out->id = LGB_GAME_LOC;
        out->state = LGB_GS_FOUND;
        out->builtin = 1;
        return;
    }
    if (lgb_cache_read(cache_path, game, now, out)) {
        return;
    }
    lgb_urlenc(kLgbTitles[game], enc, sizeof enc);
    _snprintf_s(url, sizeof url, _TRUNCATE,
                "https://gamebanana.com/apiv11/Util/Search/Results?_sModelName=Game&_sSearchString=%s", enc);
    rc = lgb_get_mem(c, url, LGB_K_API, 1024u * 1024u, &body, &n);
    if (rc == LGB_OK) {
        rc = lgb_parse_game_search(body, n, kLgbTitles[game], &id, &m);
        free(body);
    }
    if (rc != LGB_OK) {
        out->state = LGB_GS_ERR; /* Fehler nicht cachen (naechstes Oeffnen versucht erneut) */
        out->err = rc;
        return;
    }
    out->id = m == 1 ? id : 0;
    out->state = m == 1 ? LGB_GS_FOUND : m > 1 ? LGB_GS_AMBIG : LGB_GS_NONE;
    lgb_cache_write(cache_path, game, out, now); /* auch "nichts gefunden" */
}

/* ------------------------------------------------------------------ */
/* MD5 (RFC 1321, eigene Umsetzung) + CRC32                             */
/* ------------------------------------------------------------------ */
typedef struct {
    unsigned a, b, c, d;
    unsigned long long len;
    unsigned char buf[64];
    size_t nb;
} md5_t;

#define MD5_ROL(x, s) (((x) << (s)) | ((x) >> (32 - (s))))
static void md5_block(md5_t *m, const unsigned char *p)
{
    static const unsigned K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
    };
    static const unsigned char S[64] = { 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                                         5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
                                         4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                         6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21 };
    unsigned w[16], a = m->a, b = m->b, c = m->c, d = m->d;
    int i;
    for (i = 0; i < 16; i++) {
        w[i] = (unsigned)p[i * 4] | ((unsigned)p[i * 4 + 1] << 8) | ((unsigned)p[i * 4 + 2] << 16) |
               ((unsigned)p[i * 4 + 3] << 24);
    }
    for (i = 0; i < 64; i++) {
        unsigned f, g, t;
        if (i < 16) {
            f = (b & c) | (~b & d);
            g = (unsigned)i;
        } else if (i < 32) {
            f = (d & b) | (~d & c);
            g = (unsigned)(5 * i + 1) & 15u;
        } else if (i < 48) {
            f = b ^ c ^ d;
            g = (unsigned)(3 * i + 5) & 15u;
        } else {
            f = c ^ (b | ~d);
            g = (unsigned)(7 * i) & 15u;
        }
        t = d;
        d = c;
        c = b;
        b = b + MD5_ROL(a + f + K[i] + w[g], S[i]);
        a = t;
    }
    m->a += a;
    m->b += b;
    m->c += c;
    m->d += d;
}

static void md5_init(md5_t *m)
{
    memset(m, 0, sizeof *m);
    m->a = 0x67452301;
    m->b = 0xefcdab89;
    m->c = 0x98badcfe;
    m->d = 0x10325476;
}

static void md5_add(md5_t *m, const void *data, size_t n)
{
    const unsigned char *p = (const unsigned char *)data;
    m->len += n;
    while (n) {
        size_t k = 64 - m->nb;
        if (k > n) {
            k = n;
        }
        memcpy(m->buf + m->nb, p, k);
        m->nb += k;
        p += k;
        n -= k;
        if (m->nb == 64) {
            md5_block(m, m->buf);
            m->nb = 0;
        }
    }
}

static void md5_hex(md5_t *m, char hex[33])
{
    static const char hx[] = "0123456789abcdef";
    unsigned long long bits = m->len * 8;
    unsigned char pad = 0x80, z = 0, lb[8];
    unsigned v[4];
    int i;
    md5_add(m, &pad, 1);
    while (m->nb != 56) {
        md5_add(m, &z, 1);
    }
    for (i = 0; i < 8; i++) {
        lb[i] = (unsigned char)(bits >> (8 * i));
    }
    md5_add(m, lb, 8);
    v[0] = m->a;
    v[1] = m->b;
    v[2] = m->c;
    v[3] = m->d;
    for (i = 0; i < 16; i++) {
        unsigned char b = (unsigned char)(v[i / 4] >> (8 * (i % 4)));
        hex[i * 2] = hx[b >> 4];
        hex[i * 2 + 1] = hx[b & 15];
    }
    hex[32] = '\0';
}

void lgb_md5_buf(const void *p, size_t n, char hex[33])
{
    md5_t m;
    md5_init(&m);
    md5_add(&m, p, n);
    md5_hex(&m, hex);
}

int lgb_md5_file(const char *path_u8, char hex[33])
{
    FILE *f = NULL;
    md5_t m;
    unsigned char *b;
    size_t got;
    hex[0] = '\0';
    if (u8_fopen_s(&f, path_u8, "rb") != 0 || !f) {
        return 0;
    }
    b = (unsigned char *)malloc(1 << 16);
    if (!b) {
        fclose(f);
        return 0;
    }
    md5_init(&m);
    while ((got = fread(b, 1, 1 << 16, f)) > 0) {
        md5_add(&m, b, got);
    }
    free(b);
    fclose(f);
    md5_hex(&m, hex);
    return 1;
}

static unsigned g_crc_tab[256];
static INIT_ONCE g_crc_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK crc_init(PINIT_ONCE o, PVOID p, PVOID *ctx)
{
    unsigned i, k;
    (void)o;
    (void)p;
    (void)ctx;
    for (i = 0; i < 256; i++) {
        unsigned c = i;
        for (k = 0; k < 8; k++) {
            c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        }
        g_crc_tab[i] = c;
    }
    return TRUE;
}

static unsigned crc_add(unsigned crc, const void *data, size_t n)
{
    const unsigned char *p = (const unsigned char *)data;
    InitOnceExecuteOnce(&g_crc_once, crc_init, NULL, NULL);
    crc = ~crc;
    while (n--) {
        crc = g_crc_tab[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    }
    return ~crc;
}

/* ------------------------------------------------------------------ */
/* Download                                                            */
/* ------------------------------------------------------------------ */
typedef struct {
    FILE *f;
    md5_t md5;
    long long n, max, total;
    int over, ioerr;
    lgb_prog_fn prog;
    void *pctx;
} lgb_dl_t;

static int lgb_dl_sink(void *ctx, const void *data, size_t n)
{
    lgb_dl_t *d = (lgb_dl_t *)ctx;
    if (!data) { /* neu beginnen (Wiederholung) */
        if (d->f) {
            fflush(d->f);
            _fseeki64(d->f, 0, SEEK_SET);
            _chsize_s(_fileno(d->f), 0);
        }
        md5_init(&d->md5);
        d->n = 0;
        return 1;
    }
    if (d->n + (long long)n > d->max) {
        d->over = 1;
        return 0;
    }
    if (fwrite(data, 1, n, d->f) != n) {
        d->ioerr = 1;
        return 0;
    }
    md5_add(&d->md5, data, n);
    d->n += (long long)n;
    if (d->prog) {
        d->prog(d->pctx, d->n, d->total);
    }
    return 1;
}

int lgb_download(lgb_client_t *c, const lgb_file_t *f, const char *dst_u8, long long max_bytes, lgb_prog_fn prog,
                 void *pctx)
{
    lgb_dl_t d;
    char hex[33];
    int rc;
    if (!lgb_file_installable(f)) {
        return LGB_E_UNAVAIL;
    }
    if (f->size > max_bytes) {
        return LGB_E_TOOBIG;
    }
    memset(&d, 0, sizeof d);
    if (u8_fopen_s(&d.f, dst_u8, "wb") != 0 || !d.f) {
        return LGB_E_IO;
    }
    setvbuf(d.f, NULL, _IOFBF, 1 << 20);
    md5_init(&d.md5);
    /* Fehlerseiten (z. B. 107 Byte HTML bei 503) kommen nie hier an (nur Status 200); Groesse + MD5 fangen
     * dennoch jeden abweichenden Inhalt ab. Etwas Spielraum ueber _nFilesize, damit "zu gross" als SIZE gilt. */
    d.max = f->size + 1;
    d.total = f->size;
    d.prog = prog;
    d.pctx = pctx;
    rc = lgb_get(c, f->url, LGB_K_FILE, lgb_dl_sink, &d, NULL);
    if (fclose(d.f) != 0 && rc == LGB_OK) {
        rc = LGB_E_IO;
    }
    if (rc == LGB_E_IO && d.over) {
        rc = LGB_E_SIZE;
    }
    if (rc == LGB_OK && d.n != f->size) {
        rc = LGB_E_SIZE;
    }
    if (rc == LGB_OK) {
        md5_hex(&d.md5, hex);
        if (_stricmp(hex, f->md5) != 0) {
            rc = LGB_E_MD5;
        }
    }
    if (rc != LGB_OK) {
        u8_DeleteFile(dst_u8);
    }
    return rc;
}

/* ------------------------------------------------------------------ */
/* Streamender Inflater (RFC 1951, eigene Umsetzung)                    */
/* ------------------------------------------------------------------ */
typedef int (*inf_out_fn)(void *ctx, const unsigned char *p, size_t n);
typedef struct {
    FILE *in;
    long long in_left; /* komprimierte Bytes, die noch gelesen werden duerfen */
    unsigned char ib[1 << 16];
    size_t ip, il;
    int overrun;       /* > 0: Bits hinter dem Ende angefordert */
    unsigned bb;
    int bn;
    unsigned char win[32768];
    unsigned wp;       /* Schreibposition im Fenster */
    unsigned wfill;    /* bisher geschrieben (fuer Abstandspruefung, gedeckelt) */
    unsigned wflush;   /* bis hier ausgegeben */
    long long out_n, out_max;
    unsigned crc;
    inf_out_fn out;
    void *octx;
    volatile LONG *cancel;
    int err;
} inf_t;

typedef struct {
    short count[16];
    short sym[320];
    short fast[512]; /* 9-Bit-Tabelle: (sym << 4) | len, -1 = langsamer Weg */
} huff_t;

static int inf_byte(inf_t *s)
{
    if (s->ip >= s->il) {
        size_t want = sizeof s->ib;
        if (s->in_left <= 0) {
            s->overrun++;
            return 0;
        }
        if ((long long)want > s->in_left) {
            want = (size_t)s->in_left;
        }
        s->il = fread(s->ib, 1, want, s->in);
        s->ip = 0;
        if (s->il == 0) {
            s->overrun++;
            s->in_left = 0;
            return 0;
        }
        s->in_left -= (long long)s->il;
    }
    return s->ib[s->ip++];
}

static int inf_abyte(inf_t *s) /* naechstes ganzes Byte (erst aus dem Bitpuffer) */
{
    if (s->bn >= 8) {
        int b = (int)(s->bb & 255u);
        s->bb >>= 8;
        s->bn -= 8;
        return b;
    }
    return inf_byte(s);
}

static int inf_need(inf_t *s, int n)
{
    while (s->bn < n) {
        s->bb |= (unsigned)inf_byte(s) << s->bn;
        s->bn += 8;
    }
    return s->overrun <= 4;
}

static unsigned inf_bits(inf_t *s, int n)
{
    unsigned v;
    if (n == 0) {
        return 0;
    }
    inf_need(s, n);
    v = s->bb & ((1u << n) - 1u);
    s->bb >>= n;
    s->bn -= n;
    return v;
}

static int inf_flush(inf_t *s)
{
    unsigned from = s->wflush, to = s->wp;
    if (to == from) {
        return 1;
    }
    if (to < from) { /* Umlauf */
        if (!s->out(s->octx, s->win + from, sizeof s->win - from)) {
            return 0;
        }
        s->crc = crc_add(s->crc, s->win + from, sizeof s->win - from);
        from = 0;
    }
    if (to > from) {
        if (!s->out(s->octx, s->win + from, to - from)) {
            return 0;
        }
        s->crc = crc_add(s->crc, s->win + from, to - from);
    }
    s->wflush = to;
    return 1;
}

static int inf_put(inf_t *s, unsigned char b)
{
    if (s->out_n >= s->out_max) {
        s->err = LGB_E_BOMB; /* mehr als angegeben */
        return 0;
    }
    s->win[s->wp] = b;
    s->wp = (s->wp + 1) & 32767u;
    s->out_n++;
    if (s->wfill < 32768u) {
        s->wfill++;
    }
    if (s->wp == s->wflush) { /* Fenster voll: vorher ausgeben */
        /* wflush == wp nach Umlauf -> genau 32768 Byte offen */
        unsigned from = s->wflush;
        if (!s->out(s->octx, s->win + from, sizeof s->win - from) ||
            (from && !s->out(s->octx, s->win, from))) {
            s->err = LGB_E_IO;
            return 0;
        }
        s->crc = crc_add(s->crc, s->win + from, sizeof s->win - from);
        if (from) {
            s->crc = crc_add(s->crc, s->win, from);
        }
    }
    return 1;
}

static int huff_build(huff_t *h, const unsigned char *len, int n)
{
    short offs[16];
    int i, left = 1;
    memset(h->count, 0, sizeof h->count);
    for (i = 0; i < n; i++) {
        h->count[len[i]]++;
    }
    if (h->count[0] == n) {
        for (i = 0; i < 512; i++) {
            h->fast[i] = -1;
        }
        return 0; /* leerer Code (nur Distanzen erlaubt) */
    }
    for (i = 1; i < 16; i++) {
        left <<= 1;
        left -= h->count[i];
        if (left < 0) {
            return -1; /* ueberbelegt */
        }
    }
    offs[1] = 0;
    for (i = 1; i < 15; i++) {
        offs[i + 1] = (short)(offs[i] + h->count[i]);
    }
    for (i = 0; i < n; i++) {
        if (len[i]) {
            h->sym[offs[len[i]]++] = (short)i;
        }
    }
    /* 9-Bit-Tabelle fuer Codes bis 9 Bit (kanonisch, bitumgekehrt) */
    for (i = 0; i < 512; i++) {
        h->fast[i] = -1;
    }
    {
        int code = 0, first = 0, index = 0, l;
        for (l = 1; l <= 9; l++) {
            int k;
            for (k = 0; k < h->count[l]; k++) {
                int c = code + k, rev = 0, b, f;
                for (b = 0; b < l; b++) {
                    rev |= ((c >> b) & 1) << (l - 1 - b);
                }
                for (f = rev; f < 512; f += 1 << l) {
                    h->fast[f] = (short)((h->sym[index + k] << 4) | l);
                }
            }
            index += h->count[l];
            first += h->count[l];
            code = (code + h->count[l]) << 1;
        }
        (void)first;
    }
    return left;
}

static int huff_dec(inf_t *s, const huff_t *h)
{
    int code = 0, first = 0, index = 0, l;
    short f;
    inf_need(s, 9);
    f = h->fast[s->bb & 511u];
    if (f >= 0 && (f & 15) <= s->bn) {
        s->bb >>= (f & 15);
        s->bn -= (f & 15);
        return f >> 4;
    }
    for (l = 1; l <= 15; l++) {
        int cnt;
        code |= (int)inf_bits(s, 1);
        cnt = h->count[l];
        if (code - cnt < first) {
            return h->sym[index + (code - first)];
        }
        index += cnt;
        first += cnt;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static int inf_codes(inf_t *s, const huff_t *lc, const huff_t *dc)
{
    static const short lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                     67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const short lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4,
                                    5, 5, 5, 5, 0 };
    static const short dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513,
                                     769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const short dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10,
                                    11, 11, 12, 12, 13, 13 };
    unsigned iter = 0;
    for (;;) {
        int sym = huff_dec(s, lc);
        if (s->overrun > 4 || sym < 0) {
            return LGB_E_ZIP;
        }
        if ((++iter & 0xFFFFu) == 0 && lgb_cancelled(s->cancel)) {
            return LGB_E_CANCEL;
        }
        if (sym < 256) {
            if (!inf_put(s, (unsigned char)sym)) {
                return s->err ? s->err : LGB_E_IO;
            }
        } else if (sym == 256) {
            return LGB_OK;
        } else {
            int len, dist, k;
            sym -= 257;
            if (sym >= 29) {
                return LGB_E_ZIP;
            }
            len = lbase[sym] + (int)inf_bits(s, lext[sym]);
            sym = huff_dec(s, dc);
            if (sym < 0 || sym >= 30) {
                return LGB_E_ZIP;
            }
            dist = dbase[sym] + (int)inf_bits(s, dext[sym]);
            if ((unsigned)dist > s->wfill) {
                return LGB_E_ZIP; /* Abstand vor dem Anfang */
            }
            for (k = 0; k < len; k++) {
                if (!inf_put(s, s->win[(s->wp - (unsigned)dist) & 32767u])) {
                    return s->err ? s->err : LGB_E_IO;
                }
            }
        }
    }
}

static int inf_stored(inf_t *s)
{
    unsigned len, nlen;
    /* auf Bytegrenze: nur die Restbits des angebrochenen Bytes verwerfen; ganze Bytes, die schon im Bitpuffer
     * liegen (Vorauslesen der Huffman-Tabelle), gehoeren zu LEN/NLEN bzw. zu den Daten */
    s->bb >>= (s->bn & 7);
    s->bn -= s->bn & 7;
    len = (unsigned)inf_abyte(s);
    len |= (unsigned)inf_abyte(s) << 8;
    nlen = (unsigned)inf_abyte(s);
    nlen |= (unsigned)inf_abyte(s) << 8;
    if (s->overrun || len != (~nlen & 0xFFFFu)) {
        return LGB_E_ZIP;
    }
    while (len--) {
        int b = inf_abyte(s);
        if (s->overrun) {
            return LGB_E_ZIP;
        }
        if (!inf_put(s, (unsigned char)b)) {
            return s->err ? s->err : LGB_E_IO;
        }
    }
    return LGB_OK;
}

static int inf_fixed(inf_t *s)
{
    static huff_t lc, dc;
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    static int built;
    if (!built) {
        BOOL pend = FALSE;
        if (InitOnceBeginInitialize(&once, 0, &pend, NULL) && pend) {
            unsigned char l[288];
            int i;
            for (i = 0; i < 144; i++) l[i] = 8;
            for (; i < 256; i++) l[i] = 9;
            for (; i < 280; i++) l[i] = 7;
            for (; i < 288; i++) l[i] = 8;
            huff_build(&lc, l, 288);
            for (i = 0; i < 30; i++) l[i] = 5;
            huff_build(&dc, l, 30);
            built = 1;
            InitOnceComplete(&once, 0, NULL);
        }
    }
    return inf_codes(s, &lc, &dc);
}

static int inf_dynamic(inf_t *s)
{
    static const unsigned char ord[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    unsigned char len[320];
    huff_t *lc = (huff_t *)malloc(sizeof(huff_t) * 2), *dc;
    int nlen, ndist, ncode, i, rc, err;
    if (!lc) {
        return LGB_E_IO;
    }
    dc = lc + 1;
    nlen = (int)inf_bits(s, 5) + 257;
    ndist = (int)inf_bits(s, 5) + 1;
    ncode = (int)inf_bits(s, 4) + 4;
    rc = LGB_E_ZIP;
    if (nlen > 286 || ndist > 30) {
        goto done;
    }
    memset(len, 0, sizeof len);
    for (i = 0; i < ncode; i++) {
        len[ord[i]] = (unsigned char)inf_bits(s, 3);
    }
    if (huff_build(lc, len, 19) != 0) {
        goto done;
    }
    i = 0;
    while (i < nlen + ndist) {
        int sym = huff_dec(s, lc), rep;
        unsigned char v = 0;
        if (sym < 0 || s->overrun > 4) {
            goto done;
        }
        if (sym < 16) {
            len[i++] = (unsigned char)sym;
            continue;
        }
        if (sym == 16) {
            if (i == 0) {
                goto done;
            }
            v = len[i - 1];
            rep = 3 + (int)inf_bits(s, 2);
        } else if (sym == 17) {
            rep = 3 + (int)inf_bits(s, 3);
        } else {
            rep = 11 + (int)inf_bits(s, 7);
        }
        if (i + rep > nlen + ndist) {
            goto done;
        }
        while (rep--) {
            len[i++] = v;
        }
    }
    if (len[256] == 0) {
        goto done;
    }
    err = huff_build(lc, len, nlen);
    if (err < 0 || (err > 0 && nlen - lc->count[0] != 1)) {
        goto done;
    }
    err = huff_build(dc, len + nlen, ndist);
    if (err < 0 || (err > 0 && ndist - dc->count[0] != 1)) {
        goto done;
    }
    rc = inf_codes(s, lc, dc);
done:
    free(lc);
    return rc;
}

/* in: Datei an der Datenposition, csize Bytes. Ausgabe streamt an out. *crc = CRC32 der Ausgabe. */
static int inf_stream(FILE *in, long long csize, long long usize, inf_out_fn out, void *octx, volatile LONG *cancel,
                      unsigned *crc, long long *outn)
{
    inf_t *s = (inf_t *)calloc(1, sizeof(inf_t));
    int last, rc = LGB_OK;
    if (!s) {
        return LGB_E_IO;
    }
    s->in = in;
    s->in_left = csize;
    s->out_max = usize;
    s->out = out;
    s->octx = octx;
    s->cancel = cancel;
    do {
        int type;
        last = (int)inf_bits(s, 1);
        type = (int)inf_bits(s, 2);
        if (s->overrun > 4) {
            rc = LGB_E_ZIP;
            break;
        }
        rc = type == 0 ? inf_stored(s) : type == 1 ? inf_fixed(s) : type == 2 ? inf_dynamic(s) : LGB_E_ZIP;
    } while (rc == LGB_OK && !last);
    if (rc == LGB_OK && !inf_flush(s)) {
        rc = LGB_E_IO;
    }
    *crc = s->crc;
    *outn = s->out_n;
    free(s);
    return rc;
}

/* ------------------------------------------------------------------ */
/* ZIP lesen (aeusseres Archiv)                                        */
/* ------------------------------------------------------------------ */
typedef struct {
    char name[512];
    int method, flags, is_dir, is_link;
    unsigned crc;
    long long csize, usize, lho;
} zent_t;

typedef struct {
    FILE *f;
    long long fsize;
    zent_t *e;
    int n;
} zarc_t;

static unsigned rd16(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned rd32(const unsigned char *p)
{
    return rd16(p) | (rd16(p + 2) << 16);
}

static unsigned long long rd64(const unsigned char *p)
{
    return (unsigned long long)rd32(p) | ((unsigned long long)rd32(p + 4) << 32);
}

static void zarc_close(zarc_t *z)
{
    if (z->f) {
        fclose(z->f);
    }
    free(z->e);
    memset(z, 0, sizeof *z);
}

/* Zentralverzeichnis lesen. Rueckgabe LGB_OK oder Fehlercode. */
static int zarc_open(zarc_t *z, const char *path, const lgb_limits_t *lim)
{
    unsigned char tail[65557 + 20], *cd = NULL;
    long long off, cdoff, cdsize, nent;
    size_t tn, i;
    long long eocd = -1;
    memset(z, 0, sizeof *z);
    if (u8_fopen_s(&z->f, path, "rb") != 0 || !z->f) {
        return LGB_E_IO;
    }
    _fseeki64(z->f, 0, SEEK_END);
    z->fsize = _ftelli64(z->f);
    if (z->fsize < 22) {
        return LGB_E_ZIP;
    }
    off = z->fsize > (long long)sizeof tail ? z->fsize - (long long)sizeof tail : 0;
    _fseeki64(z->f, off, SEEK_SET);
    tn = fread(tail, 1, (size_t)(z->fsize - off), z->f);
    for (i = tn >= 22 ? tn - 22 : 0;; i--) {
        if (rd32(tail + i) == 0x06054b50u) {
            eocd = off + (long long)i;
            break;
        }
        if (i == 0) {
            break;
        }
    }
    if (eocd < 0) {
        return LGB_E_ZIP;
    }
    i = (size_t)(eocd - off);
    if (rd16(tail + i + 4) != 0 || rd16(tail + i + 6) != 0) {
        return LGB_E_ZIP; /* mehrteilig */
    }
    nent = rd16(tail + i + 10);
    cdsize = rd32(tail + i + 12);
    cdoff = rd32(tail + i + 16);
    if ((nent == 0xFFFF || cdsize == 0xFFFFFFFFLL || cdoff == 0xFFFFFFFFLL) && i >= 20 &&
        rd32(tail + i - 20) == 0x07064b50u) { /* ZIP64 */
        unsigned char z64[56];
        long long z64off = (long long)rd64(tail + i - 20 + 8);
        if (z64off < 0 || z64off + 56 > z->fsize) {
            return LGB_E_ZIP;
        }
        _fseeki64(z->f, z64off, SEEK_SET);
        if (fread(z64, 1, 56, z->f) != 56 || rd32(z64) != 0x06064b50u) {
            return LGB_E_ZIP;
        }
        nent = (long long)rd64(z64 + 32);
        cdsize = (long long)rd64(z64 + 40);
        cdoff = (long long)rd64(z64 + 48);
    }
    if (nent > lim->max_entries) {
        return LGB_E_BOMB;
    }
    if (cdoff < 0 || cdsize < 0 || cdoff + cdsize > z->fsize || cdsize > 64LL * 1024 * 1024) {
        return LGB_E_ZIP;
    }
    cd = (unsigned char *)malloc((size_t)cdsize + 1);
    z->e = (zent_t *)calloc((size_t)(nent > 0 ? nent : 1), sizeof(zent_t));
    if (!cd || !z->e) {
        free(cd);
        return LGB_E_IO;
    }
    _fseeki64(z->f, cdoff, SEEK_SET);
    if (fread(cd, 1, (size_t)cdsize, z->f) != (size_t)cdsize) {
        free(cd);
        return LGB_E_ZIP;
    }
    {
        size_t p = 0;
        long long k;
        for (k = 0; k < nent; k++) {
            zent_t *e = &z->e[z->n];
            unsigned nl, xl, cl, ver_made;
            unsigned long ext;
            if (p + 46 > (size_t)cdsize || rd32(cd + p) != 0x02014b50u) {
                free(cd);
                return LGB_E_ZIP;
            }
            ver_made = rd16(cd + p + 4);
            e->flags = (int)rd16(cd + p + 8);
            e->method = (int)rd16(cd + p + 10);
            e->crc = rd32(cd + p + 16);
            e->csize = rd32(cd + p + 20);
            e->usize = rd32(cd + p + 24);
            nl = rd16(cd + p + 28);
            xl = rd16(cd + p + 30);
            cl = rd16(cd + p + 32);
            ext = rd32(cd + p + 38);
            e->lho = rd32(cd + p + 42);
            if (p + 46 + nl + xl + cl > (size_t)cdsize) {
                free(cd);
                return LGB_E_ZIP;
            }
            if (nl == 0 || nl >= sizeof e->name) {
                free(cd);
                return LGB_E_UNSAFE;
            }
            memcpy(e->name, cd + p + 46, nl);
            e->name[nl] = '\0';
            if (memchr(e->name, 0, nl)) {
                free(cd);
                return LGB_E_UNSAFE;
            }
            { /* ZIP64-Extrafeld */
                size_t x = p + 46 + nl, xe = x + xl;
                while (x + 4 <= xe) {
                    unsigned id = rd16(cd + x), sz = rd16(cd + x + 2);
                    if (x + 4 + sz > xe) {
                        break;
                    }
                    if (id == 0x0001) {
                        size_t q = x + 4, qe = q + sz;
                        if (e->usize == 0xFFFFFFFFLL && q + 8 <= qe) {
                            e->usize = (long long)rd64(cd + q);
                            q += 8;
                        }
                        if (e->csize == 0xFFFFFFFFLL && q + 8 <= qe) {
                            e->csize = (long long)rd64(cd + q);
                            q += 8;
                        }
                        if (e->lho == 0xFFFFFFFFLL && q + 8 <= qe) {
                            e->lho = (long long)rd64(cd + q);
                        }
                    }
                    x += 4 + sz;
                }
            }
            e->is_dir = e->name[nl - 1] == '/' || e->name[nl - 1] == '\\';
            /* Unix-Symlink (Hostsystem 3, S_IFLNK) */
            e->is_link = (ver_made >> 8) == 3 && ((ext >> 16) & 0170000u) == 0120000u;
            if (e->csize < 0 || e->usize < 0 || e->lho < 0 || e->lho + 30 > z->fsize) {
                free(cd);
                return LGB_E_ZIP;
            }
            p += 46 + nl + xl + cl;
            z->n++;
        }
    }
    free(cd);
    return LGB_OK;
}

/* Datenbeginn eines Eintrags (hinter dem lokalen Kopf) */
static int zarc_data(zarc_t *z, const zent_t *e, long long *pos)
{
    unsigned char lh[30];
    _fseeki64(z->f, e->lho, SEEK_SET);
    if (fread(lh, 1, 30, z->f) != 30 || rd32(lh) != 0x04034b50u) {
        return 0;
    }
    *pos = e->lho + 30 + rd16(lh + 26) + rd16(lh + 28);
    if (*pos + e->csize > z->fsize) {
        return 0;
    }
    _fseeki64(z->f, *pos, SEEK_SET);
    return 1;
}

typedef struct {
    FILE *f;
    int err;
    unsigned char *mem; /* W928: Ziel im Speicher statt Datei (mcap Byte) */
    size_t mlen, mcap;
} wr_t;

static int wr_out(void *ctx, const unsigned char *p, size_t n)
{
    wr_t *w = (wr_t *)ctx;
    if (w->mem) {
        if (n > w->mcap - w->mlen) {
            w->err = 1;
            return 0;
        }
        memcpy(w->mem + w->mlen, p, n);
        w->mlen += n;
        return 1;
    }
    if (fwrite(p, 1, n, w->f) != n) {
        w->err = 1;
        return 0;
    }
    return 1;
}

/* Eintrag entpacken und an f schreiben (stored/deflate), CRC + Groesse pruefen. */
static int zarc_extract_w(zarc_t *z, const zent_t *e, wr_t *wp, volatile LONG *cancel);

static int zarc_extract_to(zarc_t *z, const zent_t *e, FILE *f, volatile LONG *cancel)
{
    wr_t w;
    memset(&w, 0, sizeof w);
    w.f = f;
    return zarc_extract_w(z, e, &w, cancel);
}

/* Eintrag entpacken an das Ziel w (Datei oder Speicher), CRC + Groesse pruefen. */
static int zarc_extract_w(zarc_t *z, const zent_t *e, wr_t *wp, volatile LONG *cancel)
{
    long long pos, outn = 0;
    unsigned crc = 0;
    wr_t w = *wp;
    int rc;
    if (e->flags & 1) {
        return LGB_E_ZIP; /* verschluesselt */
    }
    if (!zarc_data(z, e, &pos)) {
        return LGB_E_ZIP;
    }
    w.err = 0;
    if (e->method == 0) {
        unsigned char *b = (unsigned char *)malloc(1 << 16);
        long long left = e->csize;
        if (!b) {
            return LGB_E_IO;
        }
        if (e->csize != e->usize) {
            free(b);
            return LGB_E_ZIP;
        }
        rc = LGB_OK;
        while (left > 0) {
            size_t k = left > (1 << 16) ? (1 << 16) : (size_t)left;
            if (lgb_cancelled(cancel)) {
                rc = LGB_E_CANCEL;
                break;
            }
            if (fread(b, 1, k, z->f) != k) {
                rc = LGB_E_ZIP;
                break;
            }
            crc = crc_add(crc, b, k);
            if (!wr_out(&w, b, k)) {
                rc = LGB_E_IO;
                break;
            }
            left -= (long long)k;
            outn += (long long)k;
        }
        free(b);
    } else if (e->method == 8) {
        rc = inf_stream(z->f, e->csize, e->usize, wr_out, &w, cancel, &crc, &outn);
        if (rc == LGB_E_IO && !w.err) {
            rc = LGB_E_ZIP;
        }
    } else {
        return LGB_E_FORMAT; /* andere Verfahren (bzip2, lzma, ...) */
    }
    if (rc == LGB_OK && (outn != e->usize || crc != e->crc)) {
        rc = LGB_E_ZIP;
    }
    wp->mlen = w.mlen;
    wp->err = w.err;
    return rc;
}

/* ------------------------------------------------------------------ */
/* Pfad-/Endungsregeln                                                 */
/* ------------------------------------------------------------------ */
int lgb_entry_name_ok(const char *name)
{
    const char *p = name, *seg;
    size_t n = strlen(name);
    if (n == 0 || n > 240 || name[0] == '/' || name[0] == '\\') {
        return 0;
    }
    for (; *p; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch < 0x20 || ch == ':' || ch == '\\' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' ||
            ch == '|') {
            return 0; /* Laufwerk/ADS (:), Windows-Trenner, Platzhalter */
        }
    }
    seg = name;
    for (;;) {
        const char *e = strchr(seg, '/');
        size_t L = e ? (size_t)(e - seg) : strlen(seg);
        char b[64];
        if (L == 0 && e) {
            return 0; /* "//" */
        }
        if ((L == 1 && seg[0] == '.') || (L == 2 && seg[0] == '.' && seg[1] == '.')) {
            return 0;
        }
        if (L && (seg[L - 1] == '.' || seg[L - 1] == ' ')) {
            return 0; /* Windows schneidet Punkt/Leerzeichen am Ende ab */
        }
        if (L < sizeof b) { /* Geraetenamen (auch mit Endung): CON, PRN, AUX, NUL, COM1-9, LPT1-9 */
            size_t k;
            char *dot;
            for (k = 0; k < L; k++) {
                b[k] = (char)toupper((unsigned char)seg[k]);
            }
            b[L] = '\0';
            dot = strchr(b, '.');
            if (dot) {
                *dot = '\0';
            }
            while (strlen(b) && b[strlen(b) - 1] == ' ') {
                b[strlen(b) - 1] = '\0';
            }
            if (strcmp(b, "CON") == 0 || strcmp(b, "PRN") == 0 || strcmp(b, "AUX") == 0 || strcmp(b, "NUL") == 0 ||
                strcmp(b, "CONIN$") == 0 || strcmp(b, "CONOUT$") == 0 ||
                ((strncmp(b, "COM", 3) == 0 || strncmp(b, "LPT", 3) == 0) && strlen(b) == 4 && b[3] >= '0' &&
                 b[3] <= '9')) {
                return 0;
            }
        }
        if (!e) {
            break;
        }
        seg = e + 1;
        if (!*seg) {
            break; /* Ordner-Eintrag "a/b/" */
        }
    }
    return 1;
}

static const char *lgb_base(const char *n)
{
    const char *s = strrchr(n, '/');
    return s ? s + 1 : n;
}

int lgb_outer_suffix_ok(const char *name)
{
    static const char *const kSuf[] = { ".sbpack", ".json", ".dds", ".png", ".jpg", ".jpeg", ".txt", ".md" };
    static const char *const kBare[] = { "LICENSE", "LICENCE", "README", "COPYING", "CREDITS", "AUTHORS", "NOTICE",
                                         "CHANGELOG" };
    const char *b = lgb_base(name);
    size_t i;
    for (i = 0; i < sizeof kSuf / sizeof kSuf[0]; i++) {
        if (lgb_suffix_is(b, kSuf[i])) {
            return 1;
        }
    }
    if (!strchr(b, '.')) {
        for (i = 0; i < sizeof kBare / sizeof kBare[0]; i++) {
            if (_stricmp(b, kBare[i]) == 0) {
                return 1;
            }
        }
    }
    return 0;
}

/* Systemreste, die nie entpackt werden (macOS/Windows) */
static int lgb_junk(const char *n)
{
    const char *b = lgb_base(n);
    return strncmp(n, "__MACOSX/", 9) == 0 || _stricmp(b, ".DS_Store") == 0 || _stricmp(b, "Thumbs.db") == 0 ||
           _stricmp(b, "desktop.ini") == 0;
}

void lgb_limits_default(lgb_limits_t *l, long long max_bytes)
{
    l->max_total = max_bytes > 0 ? max_bytes : 2LL * 1024 * 1024 * 1024;
    if (l->max_total > 3500LL * 1024 * 1024) { /* gepacktes .sbpack ohne ZIP64 (Schreiber unten) */
        l->max_total = 3500LL * 1024 * 1024;
    }
    l->max_entries = 50000;
    l->max_ratio = 200;
}

/* ------------------------------------------------------------------ */
/* Ordner-Pack -> .sbpack (stored, ohne ZIP64; Groessen < 3,5 GB)      */
/* ------------------------------------------------------------------ */
static void wr16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void wr32(unsigned char *p, unsigned v)
{
    wr16(p, v & 0xFFFF);
    wr16(p + 2, v >> 16);
}

static int lgb_repack(zarc_t *z, const char *root, const char *dst, volatile LONG *cancel, char *detail, size_t dcap)
{
    FILE *f = NULL;
    unsigned char *cdir = NULL;
    size_t cdn = 0, cdcap = 0, rl = strlen(root);
    long long pos = 0;
    int i, nent = 0, rc = LGB_OK;
    if (u8_fopen_s(&f, dst, "wb") != 0 || !f) {
        return LGB_E_IO;
    }
    setvbuf(f, NULL, _IOFBF, 1 << 20);
    for (i = 0; i < z->n && rc == LGB_OK; i++) {
        const zent_t *e = &z->e[i];
        const char *rel;
        unsigned char lh[30];
        size_t nl;
        long long start;
        if (e->is_dir || e->is_link || lgb_junk(e->name) || strncmp(e->name, root, rl) != 0) {
            continue;
        }
        rel = e->name + rl;
        nl = strlen(rel);
        if (!nl || e->usize > 0xFFFFFFF0LL || pos > 0xFFFFFFF0LL - e->usize || nent >= 65000) {
            rc = LGB_E_BOMB;
            break;
        }
        memset(lh, 0, sizeof lh);
        wr32(lh, 0x04034b50u);
        wr16(lh + 4, 20);
        wr16(lh + 6, 0x0800); /* UTF-8-Namen */
        wr16(lh + 8, 0);      /* stored */
        wr32(lh + 14, e->crc);
        wr32(lh + 18, (unsigned)e->usize);
        wr32(lh + 22, (unsigned)e->usize);
        wr16(lh + 26, (unsigned)nl);
        start = pos;
        if (fwrite(lh, 1, 30, f) != 30 || fwrite(rel, 1, nl, f) != nl) {
            rc = LGB_E_IO;
            break;
        }
        rc = zarc_extract_to(z, e, f, cancel); /* prueft CRC + Groesse gegen den Kopf */
        if (rc != LGB_OK) {
            lgb_safe_detail(detail, dcap, e->name);
            break;
        }
        pos += 30 + (long long)nl + e->usize;
        if (cdn + 46 + nl > cdcap) {
            size_t nc = cdcap ? cdcap * 2 : 65536;
            unsigned char *nb;
            while (nc < cdn + 46 + nl) {
                nc *= 2;
            }
            nb = (unsigned char *)realloc(cdir, nc);
            if (!nb) {
                rc = LGB_E_IO;
                break;
            }
            cdir = nb;
            cdcap = nc;
        }
        memset(cdir + cdn, 0, 46);
        wr32(cdir + cdn, 0x02014b50u);
        wr16(cdir + cdn + 4, 20);
        wr16(cdir + cdn + 6, 20);
        wr16(cdir + cdn + 8, 0x0800);
        wr32(cdir + cdn + 16, e->crc);
        wr32(cdir + cdn + 20, (unsigned)e->usize);
        wr32(cdir + cdn + 24, (unsigned)e->usize);
        wr16(cdir + cdn + 28, (unsigned)nl);
        wr32(cdir + cdn + 42, (unsigned)start);
        memcpy(cdir + cdn + 46, rel, nl);
        cdn += 46 + nl;
        nent++;
    }
    if (rc == LGB_OK) {
        unsigned char eo[22];
        memset(eo, 0, sizeof eo);
        wr32(eo, 0x06054b50u);
        wr16(eo + 8, (unsigned)nent);
        wr16(eo + 10, (unsigned)nent);
        wr32(eo + 12, (unsigned)cdn);
        wr32(eo + 16, (unsigned)pos);
        if ((cdn && fwrite(cdir, 1, cdn, f) != cdn) || fwrite(eo, 1, 22, f) != 22) {
            rc = LGB_E_IO;
        }
    }
    free(cdir);
    if (fclose(f) != 0 && rc == LGB_OK) {
        rc = LGB_E_IO;
    }
    if (rc != LGB_OK) {
        u8_DeleteFile(dst);
    }
    return rc;
}

/* ------------------------------------------------------------------ */
/* Vorbereitung: Download -> genau ein .sbpack                         */
/* ------------------------------------------------------------------ */
static int lgb_magic(const char *path, unsigned char m[8])
{
    FILE *f = NULL;
    size_t n;
    memset(m, 0, 8);
    if (u8_fopen_s(&f, path, "rb") != 0 || !f) {
        return 0;
    }
    n = fread(m, 1, 8, f);
    fclose(f);
    return (int)n;
}

int lgb_prepare(const char *dl_u8, const char *gb_name, const char *work_dir_u8, const lgb_limits_t *lim,
                char *out_pack, size_t cap, char *detail, size_t dcap, volatile LONG *cancel)
{
    unsigned char mg[8];
    zarc_t z;
    int i, rc, npk = 0, nman = 0, pk = -1;
    long long total = 0;
    char root[512] = "", dst[1200];
    out_pack[0] = '\0';
    if (detail && dcap) {
        detail[0] = '\0';
    }
    if (lgb_magic(dl_u8, mg) < 4) {
        return LGB_E_FORMAT;
    }
    if (memcmp(mg, "7z\xBC\xAF\x27\x1C", 6) == 0 || memcmp(mg, "Rar!\x1A\x07", 6) == 0) {
        return LGB_E_FORMAT; /* 7z/rar: bitte .sbpack/.zip */
    }
    if (memcmp(mg, "PK\x03\x04", 4) != 0 && memcmp(mg, "PK\x05\x06", 4) != 0) {
        return LGB_E_FORMAT;
    }
    if (lgb_suffix_is(gb_name, ".sbpack")) { /* direkt ein Pack: Pruefung macht pack-check */
        return strncpy_s(out_pack, cap, dl_u8, _TRUNCATE) == 0 ? LGB_OK : LGB_E_IO;
    }
    rc = zarc_open(&z, dl_u8, lim);
    if (rc != LGB_OK) {
        zarc_close(&z);
        return rc;
    }
    /* 1. Durchgang: Regeln fuer jeden Eintrag, Pack suchen */
    for (i = 0; i < z.n; i++) {
        const zent_t *e = &z.e[i];
        if (!lgb_entry_name_ok(e->name)) {
            lgb_safe_detail(detail, dcap, e->name);
            zarc_close(&z);
            return LGB_E_UNSAFE;
        }
        if (e->is_dir || e->is_link || lgb_junk(e->name)) {
            continue; /* Symlinks und Systemreste werden nie entpackt */
        }
        if (e->flags & 1) {
            lgb_safe_detail(detail, dcap, e->name);
            zarc_close(&z);
            return LGB_E_ZIP;
        }
        if (!lgb_outer_suffix_ok(e->name)) {
            lgb_safe_detail(detail, dcap, e->name);
            zarc_close(&z);
            return LGB_E_DENY;
        }
        total += e->usize;
        if (total > lim->max_total ||
            (e->usize > 1024 * 1024 && e->usize / (e->csize > 0 ? e->csize : 1) > lim->max_ratio)) {
            lgb_safe_detail(detail, dcap, e->name);
            zarc_close(&z);
            return LGB_E_BOMB;
        }
        if (lgb_suffix_is(e->name, ".sbpack")) {
            npk++;
            pk = i;
        } else if (_stricmp(lgb_base(e->name), "manifest.json") == 0) {
            nman++;
            if (nman == 1) {
                size_t L = (size_t)(lgb_base(e->name) - e->name);
                memcpy(root, e->name, L);
                root[L] = '\0';
            }
        }
    }
    if (npk + nman == 0) {
        zarc_close(&z);
        return LGB_E_NOPACK;
    }
    if (npk + nman > 1) {
        zarc_close(&z);
        return LGB_E_MULTI;
    }
    _snprintf_s(dst, sizeof dst, _TRUNCATE, "%s/candidate.sbpack", work_dir_u8);
    if (npk == 1) {
        FILE *f = NULL;
        if (u8_fopen_s(&f, dst, "wb") != 0 || !f) {
            zarc_close(&z);
            return LGB_E_IO;
        }
        setvbuf(f, NULL, _IOFBF, 1 << 20);
        rc = zarc_extract_to(&z, &z.e[pk], f, cancel);
        if (fclose(f) != 0 && rc == LGB_OK) {
            rc = LGB_E_IO;
        }
        if (rc != LGB_OK) {
            lgb_safe_detail(detail, dcap, z.e[pk].name);
            u8_DeleteFile(dst);
        }
    } else {
        rc = lgb_repack(&z, root, dst, cancel, detail, dcap);
    }
    zarc_close(&z);
    if (rc == LGB_OK) {
        strncpy_s(out_pack, cap, dst, _TRUNCATE);
    }
    return rc;
}

/* ------------------------------------------------------------------ */
/* W892 SHARE: Steuerungen und VT-Konfigurationen                      */
/* ------------------------------------------------------------------ */
/* Begleitdateien in einem Austausch-Zip (werden nie entpackt) */
static int lgb_share_doc(const char *name)
{
    const char *b = lgb_base(name);
    size_t i;
    static const char *const kBare[] = { "LICENSE", "LICENCE", "README", "COPYING", "CREDITS", "AUTHORS", "NOTICE" };
    if (lgb_suffix_is(b, ".txt") || lgb_suffix_is(b, ".md")) {
        return 1;
    }
    for (i = 0; i < sizeof kBare / sizeof kBare[0]; i++) {
        if (_stricmp(b, kBare[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

/* W928 Nachtrag 1 (Review W931 SOLL 1): Zip-Eintragsnamen kommen vom Pack-Autor und landen in Statuszeilen
 * ("Pack rejected - <name>"). Darum zentral gefiltert: ungueltiges UTF-8, C0/DEL, C1 und die unsichtbaren bzw.
 * Richtungszeichen der Kopf-Regel (launcher_wpjson.c head_chars_ok: U+00AD, U+061C, U+200B-200F, U+2028-202E,
 * U+2060-2064, U+2066-2069, U+FEFF) werden zu '?'; gekuerzt wird nur an Zeichengrenzen, hoechstens LGB_DETAIL_MAX Bytes.
 * d darf NULL sein (W892: Detail nur, wenn der Aufrufer einen Puffer gibt). */
static int safe_cp_ok(unsigned cp)
{
    if (cp < 0x20 || (cp >= 0x7F && cp <= 0x9F)) return 0;
    if (cp == 0xAD || cp == 0x61C || cp == 0xFEFF) return 0;
    if ((cp >= 0x200B && cp <= 0x200F) || (cp >= 0x2028 && cp <= 0x202E)) return 0;
    if ((cp >= 0x2060 && cp <= 0x2064) || (cp >= 0x2066 && cp <= 0x2069)) return 0;
    return 1;
}

void lgb_safe_detail(char *d, size_t cap, const char *s)
{
    size_t o = 0, i = 0;
    if (!d || !cap) return;
    if (cap > LGB_DETAIL_MAX + 1) cap = LGB_DETAIL_MAX + 1;
    while (s && s[i]) {
        const unsigned char *u = (const unsigned char *)s + i;
        unsigned cp = 0;
        int n = 0, k;
        if (u[0] < 0x80) cp = u[0], n = 1;
        else if (u[0] >= 0xC2 && u[0] <= 0xDF) cp = u[0] & 0x1Fu, n = 2;
        else if (u[0] >= 0xE0 && u[0] <= 0xEF) cp = u[0] & 0x0Fu, n = 3;
        else if (u[0] >= 0xF0 && u[0] <= 0xF4) cp = u[0] & 0x07u, n = 4;
        for (k = 1; k < n; k++) {
            if ((u[k] & 0xC0) != 0x80) break;
            cp = (cp << 6) | (u[k] & 0x3Fu);
        }
        if (n == 0 || k < n || (n == 3 && cp < 0x800) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF)) ||
            (cp >= 0xD800 && cp <= 0xDFFF)) {
            n = 1; /* ungueltiges Byte einzeln ersetzen */
            cp = 0;
        }
        if (!safe_cp_ok(cp)) {
            if (o + 1 >= cap) break;
            d[o++] = '?';
        } else {
            if (o + (size_t)n >= cap) break; /* ganzes Zeichen passt nicht mehr -> an der Grenze kuerzen */
            memcpy(d + o, u, (size_t)n);
            o += (size_t)n;
        }
        i += (size_t)n;
    }
    d[o] = 0;
}

static void pf_detail(char *d, size_t cap, const char *s)
{
    lgb_safe_detail(d, cap, s);
}

int lgb_prepare_file(const char *dl_u8, const char *ext, long long max_file, const char *work_dir_u8,
                     const lgb_limits_t *lim, char *out, size_t cap, char *detail, size_t dcap, volatile LONG *cancel)
{
    unsigned char mg[8];
    zarc_t z;
    int i, rc, hit = -1, nhit = 0;
    long long total = 0;
    char dst[1200];
    FILE *f = NULL;
    out[0] = '\0';
    if (detail && dcap) {
        detail[0] = '\0';
    }
    if (lgb_magic(dl_u8, mg) < 4 || (memcmp(mg, "PK\x03\x04", 4) != 0 && memcmp(mg, "PK\x05\x06", 4) != 0)) {
        return LGB_E_FORMAT; /* nur .zip (GameBanana-Archiv), 7z/rar/sonstiges nicht */
    }
    rc = zarc_open(&z, dl_u8, lim);
    if (rc != LGB_OK) {
        zarc_close(&z);
        return rc;
    }
    for (i = 0; i < z.n; i++) {
        const zent_t *e = &z.e[i];
        if (!lgb_entry_name_ok(e->name)) {
            pf_detail(detail, dcap, e->name);
            zarc_close(&z);
            return LGB_E_UNSAFE;
        }
        if (e->is_dir || e->is_link || lgb_junk(e->name)) {
            continue;
        }
        if (e->flags & 1) {
            pf_detail(detail, dcap, e->name);
            zarc_close(&z);
            return LGB_E_ZIP;
        }
        if (lgb_suffix_is(lgb_base(e->name), ext)) {
            nhit++;
            hit = i;
        } else if (!lgb_share_doc(e->name)) {
            pf_detail(detail, dcap, e->name); /* nur die eine Datei + README/LICENSE, nichts anderes */
            zarc_close(&z);
            return LGB_E_DENY;
        }
        total += e->usize;
        if (total > lim->max_total) {
            pf_detail(detail, dcap, e->name);
            zarc_close(&z);
            return LGB_E_BOMB;
        }
    }
    if (nhit != 1) {
        zarc_close(&z);
        return nhit ? LGB_E_MULTI : LGB_E_NOPACK;
    }
    if (z.e[hit].usize > max_file) {
        pf_detail(detail, dcap, z.e[hit].name);
        zarc_close(&z);
        return LGB_E_TOOBIG;
    }
    _snprintf_s(dst, sizeof dst, _TRUNCATE, "%s/candidate%s", work_dir_u8, ext); /* fester Name, nie aus dem Archiv */
    if (u8_fopen_s(&f, dst, "wb") != 0 || !f) {
        zarc_close(&z);
        return LGB_E_IO;
    }
    rc = zarc_extract_to(&z, &z.e[hit], f, cancel);
    if (fclose(f) != 0 && rc == LGB_OK) {
        rc = LGB_E_IO;
    }
    if (rc != LGB_OK) {
        pf_detail(detail, dcap, z.e[hit].name);
        u8_DeleteFile(dst);
    } else {
        strncpy_s(out, cap, dst, _TRUNCATE);
    }
    zarc_close(&z);
    return rc;
}

/* W928 Teil 2: kleines Zip (Insignien-Pack) ganz in den Speicher - dieselben Regeln wie lgb_prepare_file (nur .zip,
 * sichere Namen, keine Links, verschluesselt/fremde Verfahren abgelehnt, Anzahl/Summe nach lim), je Eintrag hoechstens
 * max_entry Byte. Ordner und Systemreste (__MACOSX, .DS_Store ...) werden uebersprungen. cb bekommt Name, Daten, Laenge;
 * eine Rueckgabe != LGB_OK bricht ab (detail = Name). Ohne Datei auf der Platte. */
int lgb_zip_each(const char *zip_u8, const lgb_limits_t *lim, long long max_entry, lgb_zip_cb cb, void *ctx, char *detail,
                 size_t dcap)
{
    unsigned char mg[8];
    zarc_t z;
    int i, rc;
    long long total = 0;
    if (detail && dcap) {
        detail[0] = '\0';
    }
    if (lgb_magic(zip_u8, mg) < 4 || (memcmp(mg, "PK\x03\x04", 4) != 0 && memcmp(mg, "PK\x05\x06", 4) != 0)) {
        return LGB_E_FORMAT;
    }
    rc = zarc_open(&z, zip_u8, lim);
    if (rc != LGB_OK) {
        zarc_close(&z);
        return rc;
    }
    for (i = 0; i < z.n && rc == LGB_OK; i++) { /* erst alle Namen/Groessen pruefen, dann entpacken */
        const zent_t *e = &z.e[i];
        if (!lgb_entry_name_ok(e->name) || e->is_link) {
            pf_detail(detail, dcap, e->name);
            rc = LGB_E_UNSAFE;
        } else if (e->is_dir || lgb_junk(e->name)) {
            continue;
        } else if (e->flags & 1) {
            pf_detail(detail, dcap, e->name);
            rc = LGB_E_ZIP;
        } else if (e->usize > max_entry) {
            pf_detail(detail, dcap, e->name);
            rc = LGB_E_TOOBIG;
        } else if ((total += e->usize) > lim->max_total) {
            pf_detail(detail, dcap, e->name);
            rc = LGB_E_BOMB;
        }
    }
    for (i = 0; i < z.n && rc == LGB_OK; i++) {
        const zent_t *e = &z.e[i];
        wr_t w;
        if (e->is_dir || lgb_junk(e->name)) {
            continue;
        }
        memset(&w, 0, sizeof w);
        w.mcap = (size_t)e->usize;
        w.mem = (unsigned char *)malloc(w.mcap + 1);
        if (!w.mem) {
            rc = LGB_E_IO;
            break;
        }
        rc = zarc_extract_w(&z, e, &w, NULL);
        if (rc == LGB_OK) {
            rc = cb(ctx, e->name, w.mem, w.mlen);
        }
        if (rc != LGB_OK) {
            pf_detail(detail, dcap, e->name);
        }
        free(w.mem);
    }
    zarc_close(&z);
    return rc;
}

/* ------------------------------------------------------------------ */
/* Herkunft + Versionen                                                */
/* ------------------------------------------------------------------ */
void lgb_origin_path(const char *pack_path_u8, char *out, size_t cap)
{
    _snprintf_s(out, cap, _TRUNCATE, "%s.gamebanana.json", pack_path_u8);
}

static void lgb_jesc(FILE *f, const char *s)
{
    fputc('"', f);
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') {
            fputc('\\', f);
            fputc(ch, f);
        } else if (ch < 0x20) {
            fprintf(f, "\\u%04x", ch);
        } else {
            fputc(ch, f);
        }
    }
    fputc('"', f);
}

int lgb_origin_write(const char *pack_path_u8, const lgb_origin_t *o)
{
    char p[1300];
    FILE *f = NULL;
    lgb_origin_path(pack_path_u8, p, sizeof p);
    if (u8_fopen_s(&f, p, "w") != 0 || !f) {
        return 0;
    }
    /* Phase 2 (links.gamebanana im Manifest) wird nur eine weitere Quelle fuer mod_id - Format bleibt gleich */
    fprintf(f, "{\n  \"source\": \"gamebanana\",\n  \"mod_id\": %d,\n  \"file_id\": %d,\n  \"file_time\": %lld,\n",
            o->mod_id, o->file_id, o->t_file);
    fputs("  \"file_name\": ", f);
    lgb_jesc(f, o->file_name);
    fputs(",\n  \"md5\": ", f);
    lgb_jesc(f, o->md5);
    fputs(",\n  \"pack_id\": ", f);
    lgb_jesc(f, o->pack_id);
    fputs(",\n  \"pack_version\": ", f);
    lgb_jesc(f, o->pack_version);
    fprintf(f, ",\n  \"installed\": %lld\n}\n", o->installed);
    return fclose(f) == 0;
}

int lgb_origin_read(const char *pack_path_u8, lgb_origin_t *o)
{
    char p[1300], buf[4096];
    FILE *f = NULL;
    size_t n;
    jdoc_t d;
    memset(o, 0, sizeof *o);
    lgb_origin_path(pack_path_u8, p, sizeof p);
    if (u8_fopen_s(&f, p, "rb") != 0 || !f) {
        return 0;
    }
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    if (!jd_parse(&d, buf, n) || d.t[0].type != JT_OBJ || !jd_is(&d, jd_get(&d, 0, "source"), "gamebanana")) {
        jd_free(&d);
        return 0;
    }
    o->mod_id = (int)jd_ll(&d, jd_get(&d, 0, "mod_id"));
    o->file_id = (int)jd_ll(&d, jd_get(&d, 0, "file_id"));
    o->t_file = jd_ll(&d, jd_get(&d, 0, "file_time"));
    o->installed = jd_ll(&d, jd_get(&d, 0, "installed"));
    jd_str(&d, jd_get(&d, 0, "file_name"), o->file_name, sizeof o->file_name);
    jd_str(&d, jd_get(&d, 0, "md5"), o->md5, sizeof o->md5);
    jd_str(&d, jd_get(&d, 0, "pack_id"), o->pack_id, sizeof o->pack_id);
    jd_str(&d, jd_get(&d, 0, "pack_version"), o->pack_version, sizeof o->pack_version);
    jd_free(&d);
    return o->mod_id > 0;
}

int lgb_update_file(const lgb_origin_t *o, const lgb_detail_t *d)
{
    int k = lgb_newest_file(d);
    if (k < 0 || !o || o->mod_id <= 0) {
        return -1;
    }
    if (o->file_id <= 0) { /* W895: mitgelieferter Mod ohne bekannte Datei-ID - neuer = andere Datei als die Zip (MD5) */
        return o->md5[0] && d->files[k].md5[0] && _stricmp(d->files[k].md5, o->md5) != 0 ? k : -1;
    }
    if (d->files[k].id == o->file_id) {
        return -1;
    }
    if (d->files[k].t_added > o->t_file || (d->files[k].t_added == o->t_file && d->files[k].id > o->file_id)) {
        return k;
    }
    return -1;
}

int lgb_ver_cmp(const char *a, const char *b)
{
    const char *pa = a ? a : "", *pb = b ? b : "";
    if (*pa == 'v' || *pa == 'V') pa++;
    if (*pb == 'v' || *pb == 'V') pb++;
    for (;;) {
        long long x = 0, y = 0;
        int ha = 0, hb = 0;
        while (*pa >= '0' && *pa <= '9') {
            x = x * 10 + (*pa++ - '0');
            ha = 1;
            if (x > 1000000000LL) x = 1000000000LL;
        }
        while (*pb >= '0' && *pb <= '9') {
            y = y * 10 + (*pb++ - '0');
            hb = 1;
            if (y > 1000000000LL) y = 1000000000LL;
        }
        if (x != y) {
            return x < y ? -1 : 1;
        }
        if (*pa == '.' && *pb == '.') {
            pa++;
            pb++;
            continue;
        }
        if (*pa == '.' && !*pb) { /* 1.0.1 > 1.0 ; 1.0.0 == 1.0 */
            pa++;
            if (strspn(pa, "0.") == strlen(pa)) return 0;
            return 1;
        }
        if (*pb == '.' && !*pa) {
            pb++;
            if (strspn(pb, "0.") == strlen(pb)) return 0;
            return -1;
        }
        /* Vorabversion (-beta) ist kleiner als ohne */
        if (*pa == '-' && *pb != '-') return -1;
        if (*pb == '-' && *pa != '-') return 1;
        (void)ha;
        (void)hb;
        return strcmp(pa, pb) < 0 ? -1 : strcmp(pa, pb) > 0 ? 1 : 0;
    }
}

int lgb_install_decide(int have, const char *old_ver, const char *old_md5, const char *new_ver, const char *new_md5)
{
    int c;
    if (!have) {
        return LGB_INST_NEW;
    }
    c = lgb_ver_cmp(new_ver, old_ver);
    if (c > 0) {
        return LGB_INST_UPGRADE;
    }
    if (c < 0) {
        return LGB_INST_DOWNGRADE;
    }
    if (old_md5 && new_md5 && old_md5[0] && _stricmp(old_md5, new_md5) == 0) {
        return LGB_INST_SAME;
    }
    return LGB_INST_REINSTALL; /* gleiche Version, anderer Inhalt -> nachfragen */
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_gbanana_inflate_test.inc"
#endif
