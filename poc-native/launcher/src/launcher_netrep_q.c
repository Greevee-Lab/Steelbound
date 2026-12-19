/* launcher_netrep_q.c - W757 REPORT-FLUSH: Warteschlange des Spiels ueber den Konto-Dienst senden (s. Header).
 * Quelltext ASCII. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "launcher_netrep_q.h"
#include "sb_crashtel.h"
#include "sb_client_mutex.h"
#include "sb_perfrep_core.h" /* W768 */
#include "launcher_testhooks.h" /* W939 V8: g_lnrq_test_running */

#define LNRQ_READ 16 /* hoechstens so viele Zeilen je Datei lesen (Rest ignoriert) */

static int client_running(void)
{
    if (g_lnrq_test_running >= 0) return g_lnrq_test_running;
    return sbcm_exists_or_denied(SBCM_ANY);
}

typedef struct {
    char l[LNRQ_READ * 2 + 2][SBCT_QLINE];
    int n;
} lnrq_lines;

static int path_of(wchar_t *out, const char *dir, const char *name)
{
    return dir && dir[0] && sbct_path(out, 700, dir, 1, name);
}

static int exists_w(const wchar_t *p)
{
    return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}

/* eigene Zeilen anhaengen (Form geprueft); 1 = Datei war da */
static int read_lines(const wchar_t *p, lnrq_lines *L)
{
    FILE *f = NULL;
    char line[SBCT_QLINE + 8];
    int k = 0;
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    while (k < LNRQ_READ && fgets(line, sizeof line, f)) {
        size_t l = strlen(line);
        int whole = l > 0 && line[l - 1] == '\n';
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        if (!whole && !feof(f)) { /* ueberlange Zeile: Rest bis zum Zeilenende verwerfen */
            int ch;
            while ((ch = fgetc(f)) != EOF && ch != '\n') {
            }
            continue;
        }
        k++;
        if (sbct_qline_ok(line, l) && L->n < (int)(sizeof L->l / sizeof L->l[0])) strcpy_s(L->l[L->n++], SBCT_QLINE, line);
    }
    fclose(f);
    return 1;
}

/* Ablage schreiben (leer -> loeschen). 1 = ok */
static int write_lines(const wchar_t *p, const lnrq_lines *L)
{
    wchar_t tmp[720];
    FILE *f = NULL;
    int i, ok = 1;
    if (L->n <= 0) return DeleteFileW(p) || GetLastError() == ERROR_FILE_NOT_FOUND;
    _snwprintf_s(tmp, sizeof tmp / sizeof tmp[0], _TRUNCATE, L"%s.tmp", p);
    if (_wfopen_s(&f, tmp, L"wb") != 0 || !f) return 0;
    for (i = 0; i < L->n; i++)
        if (fprintf(f, "%s\n", L->l[i]) < 0) ok = 0;
    if (fclose(f) != 0) ok = 0;
    if (!ok || !MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp);
        return 0;
    }
    return 1;
}

/* nur die neuesten LNRQ_MAX behalten (wie das Spiel: aelteste fallen weg) */
static int keep_newest(lnrq_lines *L)
{
    int drop = L->n - LNRQ_MAX;
    if (drop <= 0) return 0;
    memmove(L->l[0], L->l[drop], sizeof L->l[0] * (size_t)LNRQ_MAX);
    L->n = LNRQ_MAX;
    return drop;
}

static void res_init(lnrq_res_t *o)
{
    memset(o, 0, sizeof *o);
}

static int collect_in(const char *dir, const char *ver, int comm, lnrq_res_t *o, lnrq_lines *L)
{
    wchar_t qp[700], sp[700], cp[700], mp[700];
    sbct_rec cr;
    char cl[SBCT_QLINE];
    int crs, mark, n0;
    L->n = 0;
    if (!path_of(qp, dir, SBCT_QFILE) || !path_of(sp, dir, SBCT_SFILE) || !path_of(cp, dir, SBCT_FILE) ||
        !path_of(mp, dir, SBCT_MARK))
        return 0;
    read_lines(sp, L); /* Ablage zuerst (aelteste) - gehoert nur dem Launcher */
    if (client_running()) { /* Warteschlange, Datensatz und Laufmarke gehoeren dem laufenden Spiel */
        o->busy = 1;
        return -1;
    }
    n0 = L->n;
    read_lines(qp, L);
    crs = sbct_read(cp, &cr); /* 1 gueltig, -1 verworfen, 0 keiner */
    mark = exists_w(mp);
    if (crs != 0 || mark) { /* wie loc_tun_netrep.c nr_start: Datensatz, sonst nur der Code "crash" (W858: mit Grund) */
        /* W858: ohne Datensatz der Grund (Datensatz unlesbar bzw. nur Laufmarke) */
        if (sbct_report_line_nd(cl, (int)sizeof cl, crs == 1 ? &cr : NULL, ver, 0, comm, sbct_now(),
                                crs == 1 ? SBCT_ND_NONE : crs < 0 ? SBCT_ND_BAD : SBCT_ND_MARK) > 0 &&
            L->n < (int)(sizeof L->l / sizeof L->l[0])) {
            strcpy_s(L->l[L->n++], SBCT_QLINE, cl);
        }
    }
    o->taken = L->n - n0;
    o->dropped += keep_newest(L);
    if (o->taken == 0 && crs == 0 && !mark && !exists_w(qp)) return L->n; /* nichts Neues */
    if (!write_lines(sp, L)) return L->n; /* Ablage nicht schreibbar: Quellen bleiben (naechster Versuch) */
    DeleteFileW(qp);
    if (crs != 0) DeleteFileW(cp); /* uebernommen bzw. kaputt */
    if (mark) DeleteFileW(mp);
    return L->n;
}

int lnrq_collect(const char *dir_u8, const char *ver, int comm, lnrq_res_t *o)
{
    lnrq_res_t tmp;
    lnrq_lines *L = (lnrq_lines *)calloc(1, sizeof *L);
    int n;
    if (!o) o = &tmp;
    res_init(o);
    if (!L) return 0;
    n = collect_in(dir_u8, ver, comm, o, L);
    o->left = L->n;
    SecureZeroMemory(L, sizeof *L);
    free(L);
    return n;
}

int lnrq_flush(const char *dir_u8, const char *ver, int comm, lnrq_send_fn send, void *ctx, lnrq_res_t *o)
{
    lnrq_res_t tmp;
    lnrq_lines *L = (lnrq_lines *)calloc(1, sizeof *L);
    wchar_t sp[700];
    int i, k = 0;
    if (!o) o = &tmp;
    res_init(o);
    if (!L) return 0;
    collect_in(dir_u8, ver, comm, o, L); /* busy: nur die Ablage (bereits uebernommene Zeilen) */
    if (send && L->n > 0 && path_of(sp, dir_u8, SBCT_SFILE)) {
        for (i = 0; i < L->n; i++) {
            int r = send(ctx, L->l[i], o->error, sizeof o->error);
            if (r < 0) break;
            if (r == 0) o->sent++;
            else o->dropped++;
            k++;
        }
        if (k > 0) {
            memmove(L->l[0], L->l[k], sizeof L->l[0] * (size_t)(L->n - k));
            L->n -= k;
            write_lines(sp, L);
        }
    }
    o->left = L->n;
    SecureZeroMemory(L, sizeof *L);
    free(L);
    return o->left;
}

void lnrq_forget(const char *dir_u8)
{
    wchar_t p[700];
    if (path_of(p, dir_u8, SBCT_SFILE)) DeleteFileW(p);
    if (path_of(p, dir_u8, SBCT_QFILE)) DeleteFileW(p);
    if (path_of(p, dir_u8, SBCT_FILE)) DeleteFileW(p);
    if (path_of(p, dir_u8, SBCT_FILE_TMP)) DeleteFileW(p); /* W858: Zwischendatei des atomaren Schreibens */
    if (!client_running() && path_of(p, dir_u8, SBCT_MARK)) DeleteFileW(p); /* Marke eines laufenden Spiels bleibt */
}

int lnrq_pending(const char *dir_u8)
{
    wchar_t p[700];
    return (path_of(p, dir_u8, SBCT_SFILE) && exists_w(p)) || (path_of(p, dir_u8, SBCT_QFILE) && exists_w(p)) ||
           (path_of(p, dir_u8, SBCT_FILE) && exists_w(p)) || (path_of(p, dir_u8, SBCT_MARK) && exists_w(p));
}

/* ------------------------------------------------------------------ W768 PERF-REPORT */
typedef char lprq_line_t[SBPR_QLINE];

static int lprq_keep_newest(lprq_line_t *q, int n)
{
    int drop = n - SBPR_Q;
    if (drop <= 0) return n;
    memmove(q[0], q[drop], sizeof q[0] * (size_t)SBPR_Q);
    return SBPR_Q;
}

/* Ablage + (ohne laufenden Client) Warteschlange in q; take = 1: Warteschlange in die Ablage uebernehmen */
static int lprq_load(const char *dir, lprq_line_t *q, int take, lnrq_res_t *o)
{
    int n = sbpr_q_read(dir, 1, SBPR_SFILE, q, SBPR_Q), k;
    if (client_running()) {
        if (o) o->busy = 1;
        return n;
    }
    k = sbpr_q_read(dir, 1, SBPR_QFILE, q + n, SBPR_Q);
    if (o) o->taken = k;
    n += k;
    if (n > SBPR_Q && o) o->dropped += n - SBPR_Q;
    n = lprq_keep_newest(q, n);
    if (take && k > 0 && sbpr_q_write(dir, 1, SBPR_SFILE, q, n)) sbpr_q_write(dir, 1, SBPR_QFILE, q, 0);
    return n;
}

int lprq_collect(const char *dir_u8, lnrq_res_t *o)
{
    lnrq_res_t tmp;
    lprq_line_t *q = (lprq_line_t *)calloc(SBPR_Q * 2, sizeof *q);
    int n;
    if (!o) o = &tmp;
    res_init(o);
    if (!q || !dir_u8 || !dir_u8[0]) {
        free(q);
        return 0;
    }
    n = lprq_load(dir_u8, q, 1, o);
    o->left = n;
    SecureZeroMemory(q, SBPR_Q * 2 * sizeof *q);
    free(q);
    return n;
}

int lprq_flush(const char *dir_u8, lnrq_send_fn send, void *ctx, lnrq_res_t *o)
{
    lnrq_res_t tmp;
    lprq_line_t *q = (lprq_line_t *)calloc(SBPR_Q * 2, sizeof *q);
    int i, k = 0, n;
    if (!o) o = &tmp;
    res_init(o);
    if (!q || !dir_u8 || !dir_u8[0]) {
        free(q);
        return 0;
    }
    n = lprq_load(dir_u8, q, 1, o);
    if (send && n > 0) {
        for (i = 0; i < n; i++) {
            int r = send(ctx, q[i], o->error, sizeof o->error);
            if (r < 0) break;
            if (r == 0) o->sent++;
            else o->dropped++;
            k++;
        }
        if (k > 0) {
            memmove(q[0], q[k], sizeof q[0] * (size_t)(n - k));
            n -= k;
            sbpr_q_write(dir_u8, 1, SBPR_SFILE, q, n);
        }
    }
    o->left = n;
    SecureZeroMemory(q, SBPR_Q * 2 * sizeof *q);
    free(q);
    return o->left;
}

int lprq_lines(const char *dir_u8, char (*out)[2200], int max)
{
    lprq_line_t *q = (lprq_line_t *)calloc(SBPR_Q * 2, sizeof *q);
    int n, i;
    if (!q || !dir_u8 || !dir_u8[0] || max <= 0) {
        free(q);
        return 0;
    }
    n = lprq_load(dir_u8, q, 0, NULL); /* nur lesen: dieselbe Auswahl wie der Versand (neueste SBPR_Q) */
    if (n > max) n = max;
    for (i = 0; i < n; i++) strcpy_s(out[i], 2200, q[i]);
    SecureZeroMemory(q, SBPR_Q * 2 * sizeof *q);
    free(q);
    return n;
}

void lprq_forget(const char *dir_u8)
{
    if (dir_u8 && dir_u8[0]) sbpr_q_forget(dir_u8, 1);
}

int lprq_pending(const char *dir_u8)
{
    wchar_t p[700];
    return (path_of(p, dir_u8, SBPR_SFILE) && exists_w(p)) || (path_of(p, dir_u8, SBPR_QFILE) && exists_w(p));
}
typedef char lprq_qline_chk[(SBPR_QLINE == 2200) ? 1 : -1]; /* lprq_lines: Zeilenbreite im Header fest 2200 */
