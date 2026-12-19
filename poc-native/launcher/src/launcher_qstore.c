/* launcher_qstore.c - W896 QUESTIONS: Antwortspeicher und Warteschlange des Abfragesystems (ohne Fenster).
 * Format und Regeln: launcher_qstore.h. ASCII only. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_qstore.h"

static int is_lc(char c) { return c >= 'a' && c <= 'z'; }
static int is_dg(char c) { return c >= '0' && c <= '9'; }

int lq_id_ok(const char *id)
{
    size_t i, n;
    if (!id) return 0;
    n = strlen(id);
    if (n < 1 || n > LQ_ID_MAX || !is_lc(id[0])) return 0;
    for (i = 0; i < n; i++)
        if (!is_lc(id[i]) && !is_dg(id[i]) && id[i] != '.' && id[i] != '_' && id[i] != '-') return 0;
    return 1;
}

int lq_val_ok(const char *val)
{
    size_t i, n;
    if (!val) return 0;
    n = strlen(val);
    if (n < 1 || n > LQ_VAL_MAX) return 0;
    for (i = 0; i < n; i++)
        if (!is_lc(val[i]) && !is_dg(val[i]) && val[i] != '_' && val[i] != '-') return 0;
    return 1;
}

int lq_ver_ok(const char *ver)
{
    size_t i, n;
    if (!ver) return 0;
    n = strlen(ver);
    if (n > LQ_VER_MAX) return 0;
    for (i = 0; i < n; i++) {
        const char c = ver[i];
        if (!is_lc(c) && !(c >= 'A' && c <= 'Z') && !is_dg(c) && c != '.' && c != '+' && c != '-') return 0;
    }
    return 1;
}

/* Feld [p, e) nach out kopieren (hoechstens max Zeichen). 0 = zu lang. */
static int take(const char *p, const char *e, char *out, size_t max)
{
    const size_t n = (size_t)(e - p);
    if (n > max) return 0;
    memcpy(out, p, n);
    out[n] = 0;
    return 1;
}

int lq_parse_line(const char *line, size_t len, lq_ans_t *a)
{
    static const char kp[] = LQ_KEY_PREFIX;
    const size_t kl = sizeof kp - 1;
    const char *p, *e, *eq, *s1, *s2;
    char ts[16];
    size_t i;
    if (!line || !a) return 0;
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) len--;
    if (len <= kl || memcmp(line, kp, kl) != 0) return 0;
    for (i = 0; i < len; i++)
        if (line[i] == 0) return 0; /* eingebettete Nullbytes: keine Antwort */
    p = line + kl;
    e = line + len;
    eq = (const char *)memchr(p, '=', (size_t)(e - p));
    if (!eq) return 0;
    s1 = (const char *)memchr(eq + 1, ';', (size_t)(e - eq - 1));
    if (!s1) return 0;
    s2 = (const char *)memchr(s1 + 1, ';', (size_t)(e - s1 - 1));
    if (!s2 || memchr(s2 + 1, ';', (size_t)(e - s2 - 1))) return 0;
    memset(a, 0, sizeof *a);
    if (!take(p, eq, a->id, LQ_ID_MAX) || !take(eq + 1, s1, a->val, LQ_VAL_MAX) || !take(s1 + 1, s2, ts, 12) ||
        !take(s2 + 1, e, a->ver, LQ_VER_MAX))
        return 0;
    if (!lq_id_ok(a->id) || !lq_val_ok(a->val) || !lq_ver_ok(a->ver) || !ts[0]) return 0;
    for (i = 0; ts[i]; i++)
        if (!is_dg(ts[i])) return 0;
    a->ts = _strtoi64(ts, NULL, 10);
    return 1;
}

int lq_format_line(const lq_ans_t *a, char *out, size_t cap)
{
    int n;
    if (!a || !out || !cap || !lq_id_ok(a->id) || !lq_val_ok(a->val) || !lq_ver_ok(a->ver) || a->ts < 0 ||
        a->ts > 999999999999LL)
        return -1;
    n = _snprintf_s(out, cap, _TRUNCATE, LQ_KEY_PREFIX "%s=%s;%lld;%s", a->id, a->val, a->ts, a->ver);
    return n < 0 ? -1 : 0;
}

const lq_ans_t *lq_find(const lq_ans_t *a, int n, const char *id)
{
    int i;
    for (i = 0; a && id && i < n; i++)
        if (strcmp(a[i].id, id) == 0) return &a[i];
    return NULL;
}

int lq_parse_buf(const char *buf, size_t n, lq_ans_t *out, int cap)
{
    size_t o = 0;
    int cnt = 0;
    while (buf && o < n) {
        const char *nl = (const char *)memchr(buf + o, '\n', n - o);
        const size_t l = nl ? (size_t)(nl - (buf + o)) : n - o;
        lq_ans_t a;
        if (lq_parse_line(buf + o, l, &a)) {
            lq_ans_t *have = (lq_ans_t *)lq_find(out, cnt, a.id);
            if (have) *have = a; /* letzte Zeile gewinnt */
            else if (cnt < cap) out[cnt++] = a;
        }
        o += l + (nl ? 1 : 0);
    }
    return cnt;
}

/* Datei ganz lesen (hoechstens LQ_FILE_MAX). 1 = gelesen, 0 = fehlt, -1 = Fehler/zu gross. */
static int read_all(const char *path, char **buf, size_t *n)
{
    wchar_t w[1100];
    HANDLE h;
    LARGE_INTEGER sz;
    DWORD got = 0;
    *buf = NULL;
    *n = 0;
    if (!path || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, 1100) <= 0) return -1;
    h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? 0 : -1;
    }
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > LQ_FILE_MAX) {
        CloseHandle(h);
        return -1;
    }
    *buf = (char *)malloc((size_t)sz.QuadPart + 1);
    if (!*buf) {
        CloseHandle(h);
        return -1;
    }
    if (sz.QuadPart > 0 && (!ReadFile(h, *buf, (DWORD)sz.QuadPart, &got, NULL) || got != (DWORD)sz.QuadPart)) {
        CloseHandle(h);
        free(*buf);
        *buf = NULL;
        return -1;
    }
    CloseHandle(h);
    (*buf)[got] = 0;
    *n = got;
    return 1;
}

int lq_load(const char *path, lq_ans_t *out, int cap)
{
    char *b;
    size_t n;
    int r = read_all(path, &b, &n), cnt;
    if (r <= 0) return r;
    cnt = lq_parse_buf(b, n, out, cap);
    free(b);
    return cnt;
}

/* Zeile [p, p+l) ist eine Zeile des Schluessels launcher_q.<id>= (auch ungueltige Werte - sie werden ersetzt) */
static int line_is_id(const char *p, size_t l, const char *id)
{
    static const char kp[] = LQ_KEY_PREFIX;
    const size_t kl = sizeof kp - 1, il = strlen(id);
    return l > kl + il && memcmp(p, kp, kl) == 0 && memcmp(p + kl, id, il) == 0 && p[kl + il] == '=';
}

int lq_rewrite(const char *in, size_t n, const lq_ans_t *a, char **out, size_t *on)
{
    char line[LQ_ID_MAX + LQ_VAL_MAX + LQ_VER_MAX + 64];
    const char *eol = "\n";
    size_t o = 0, w = 0, ll, cap;
    int done = 0, head = 0;
    char *b;
    *out = NULL;
    *on = 0;
    if (lq_format_line(a, line, sizeof line) != 0 || n > LQ_FILE_MAX) return -1;
    ll = strlen(line);
    if (in && n) { /* Zeilenende der Datei uebernehmen */
        const char *nl = (const char *)memchr(in, '\n', n);
        if (nl && nl > in && nl[-1] == '\r') eol = "\r\n";
    }
    cap = n + 2 * ll + sizeof LQ_SECTION_HEAD + 16; /* ersetzte Zeile kann laenger sein als die alte; + Kopf + Enden */
    b = (char *)malloc(cap);
    if (!b) return -1;
    while (in && o < n) {
        const char *p = in + o, *nl = (const char *)memchr(p, '\n', n - o);
        const size_t l = nl ? (size_t)(nl - p) + 1 : n - o; /* mit Zeilenende */
        if (line_is_id(p, l, a->id)) {
            if (!done) { /* Zeilenende dieser Zeile bleibt (LF, CRLF bzw. keins am Dateiende) - erneutes Schreiben
                          * ergibt dieselben Bytes */
                const size_t te = l > 1 && p[l - 1] == '\n' && p[l - 2] == '\r' ? 2 : l > 0 && p[l - 1] == '\n' ? 1 : 0;
                memcpy(b + w, line, ll);
                w += ll;
                memcpy(b + w, p + l - te, te);
                w += te;
                done = 1;
            }
        } else {
            const size_t hl = sizeof LQ_SECTION_HEAD - 1;
            if (l >= hl && memcmp(p, LQ_SECTION_HEAD, hl) == 0) head = 1;
            memcpy(b + w, p, l);
            w += l;
        }
        o += l;
    }
    if (!done) {
        if (w > 0 && b[w - 1] != '\n') {
            memcpy(b + w, eol, strlen(eol));
            w += strlen(eol);
        }
        if (!head) {
            memcpy(b + w, LQ_SECTION_HEAD, sizeof LQ_SECTION_HEAD - 1);
            w += sizeof LQ_SECTION_HEAD - 1;
            memcpy(b + w, eol, strlen(eol));
            w += strlen(eol);
        }
        memcpy(b + w, line, ll);
        w += ll;
        memcpy(b + w, eol, strlen(eol));
        w += strlen(eol);
    }
    *out = b;
    *on = w;
    return 0;
}

/* Atomar schreiben: Temp-Datei frisch anlegen (vorhandene - auch Links - zuerst entfernt, CREATE_NEW folgt keinem
 * fremden Ziel), schreiben, flushen, dann per MoveFileEx ersetzen. 0 = ok. */
static int write_atomic(const char *path, const char *buf, size_t n)
{
    wchar_t w[1100], t[1200];
    HANDLE h;
    DWORD put = 0;
    int ok;
    if (n > LQ_FILE_MAX || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, 1100) <= 0 ||
        _snwprintf_s(t, 1200, _TRUNCATE, L"%s.w896tmp", w) < 0)
        return -1;
    DeleteFileW(t);
    h = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    ok = (n == 0 || (WriteFile(h, buf, (DWORD)n, &put, NULL) && put == (DWORD)n)) && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok || !MoveFileExW(t, w, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(t);
        return -1;
    }
    return 0;
}

int lq_store(const char *path, const lq_ans_t *a)
{
    char *in = NULL, *out = NULL;
    size_t n = 0, on = 0;
    int rc;
    if (read_all(path, &in, &n) < 0) return -1; /* nicht lesbar/zu gross: nichts anfassen */
    rc = lq_rewrite(in, n, a, &out, &on);
    free(in);
    if (rc == 0) rc = write_atomic(path, out, on);
    free(out);
    return rc;
}

int lq_later_count(const char *val)
{
    if (!val || strncmp(val, "later-", 6) != 0 || !is_dg(val[6]) || val[6] == '0' || val[7]) return 0;
    return val[6] - '0';
}

int lq_answered(const lq_ans_t *a, int n, const char *id)
{
    const lq_ans_t *x = lq_find(a, n, id);
    return x && strncmp(x->val, "later", 5) != 0;
}

int lq_ver_cmp(const char *a, const char *b)
{
    while (*a || *b) {
        char *ea, *eb;
        const unsigned long x = strtoul(a, &ea, 10), y = strtoul(b, &eb, 10);
        if (x != y) return x > y ? 1 : -1;
        a = ea;
        b = eb;
        while (*a && *a != '.') a++;
        while (*b && *b != '.') b++;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
    return 0;
}

int lq_since_due(const char *since, const char *cur_ver)
{
    if (!since || !since[0]) return 1;
    if (!cur_ver || !cur_ver[0] || !lq_ver_ok(cur_ver) || cur_ver[0] < '0' || cur_ver[0] > '9') return 0;
    return lq_ver_cmp(cur_ver, since) >= 0;
}

int lq_queue(const lq_qstate_t *q, int nq, const lq_ans_t *a, int na, const char *cur_ver, int *out, int cap)
{
    int i, n = 0;
    for (i = 0; q && i < nq && n < cap; i++) {
        const lq_ans_t *x = lq_find(a, na, q[i].id);
        if (!lq_id_ok(q[i].id)) continue;
        if (x && (strncmp(x->val, "later", 5) != 0 || lq_later_count(x->val) >= LQ_LATER_MAX)) continue;
        if (!lq_since_due(q[i].since, cur_ver)) continue; /* R1: ohne eigene Version keine versionierte Frage */
        if (q[i].cond != LQC_ASK) continue; /* NOT_NOW: spaeter; SETTLED: Aufrufer speichert ohne Frage */
        out[n++] = i;
    }
    return n;
}

int lq_later_next(const char *prev_val, const char *dflt, char *out, size_t cap, int *final)
{
    const int k = lq_later_count(prev_val) + 1;
    if (!out || cap < 9 || !lq_val_ok(dflt)) return -1;
    if (k >= LQ_LATER_MAX) {
        strcpy_s(out, cap, dflt);
        if (final) *final = 1;
        return 0;
    }
    _snprintf_s(out, cap, _TRUNCATE, "later-%d", k);
    if (final) *final = 0;
    return 0;
}
