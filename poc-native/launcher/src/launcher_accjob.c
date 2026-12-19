/* launcher_accjob.c - W543 AV-MOTW: Ausfuehrung eines Konto-Auftrags (s. launcher_acchelp.h, lach_job).
 *
 * Bis W543 lag dieser Code nur im Hilfsprogramm sb_account.exe (W537). Seit W543 fuehrt der Launcher die Auftraege
 * standardmaessig selbst aus (SB_ACCOUNT_HELPER=OFF, im Hintergrund-Thread des Aufrufers): ein kleines, fensterloses
 * Programm mit Netz + DPAPI + Loopback-Empfaenger, das der Launcher alle paar Sekunden unsichtbar startet, wurde von
 * Microsoft Defender als Trojaner eingestuft (0.6.4). Mit SB_ACCOUNT_HELPER=ON bleibt der W537-Weg (gleicher Code).
 * Quelltext ASCII. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "launcher_acchelp.h"
#include "launcher_account.h"
#include "launcher_camp.h"
#include "launcher_camppilot.h" /* W839 */

static void fail(char *err, size_t ecap, const char *code)
{
    strcpy_s(err, ecap, code);
}

/* W757 REPORT-FLUSH: eine Zeile der Warteschlange an den Konto-Dienst (POST /v1/net_report, Rumpf = die Zeile selbst;
 * TLS + SPKI-Pin wie alle Konto-Aufrufe). 0 angenommen, 1 vom Dienst abgelehnt (verwerfen), -1 jetzt nicht (behalten):
 * kein Netz, Pin, Dienst ohne die Aktion bzw. ohne Netzprotokoll (404), zu viele (429), 5xx. */
static int job_netrep_send(void *ctx, const char *line, char *err, size_t ecap)
{
    lacc_resp_t *r = (lacc_resp_t *)calloc(1, sizeof *r);
    int rc;
    if (!r) return -1;
    if (lacc_http((const lacc_srv_t *)ctx, "POST", "/v1/net_report", line, r) == 0 && r->ok) rc = 0;
    else if (r->http == 400 || r->http == 413) rc = 1;
    else rc = -1;
    if (rc != 0 && err && ecap) strcpy_s(err, ecap, r->error[0] ? r->error : "net");
    SecureZeroMemory(r, sizeof *r);
    free(r);
    return rc;
}

/* W768 PERF-REPORT: eine Zeile der Leistungsberichte an den Konto-Dienst (POST /v1/perf_report, Rumpf = die Zeile; Rueckgabe
 * wie job_netrep_send) */
static int job_perfrep_send(void *ctx, const char *line, char *err, size_t ecap)
{
    lacc_resp_t *r = (lacc_resp_t *)calloc(1, sizeof *r);
    int rc;
    if (!r) return -1;
    if (lacc_http((const lacc_srv_t *)ctx, "POST", "/v1/perf_report", line, r) == 0 && r->ok) rc = 0;
    else if (r->http == 400 || r->http == 413) rc = 1;
    else rc = -1;
    if (rc != 0 && err && ecap) strcpy_s(err, ecap, r->error[0] ? r->error : "net");
    SecureZeroMemory(r, sizeof *r);
    free(r);
    return rc;
}

/* Auftrag ausfuehren. Rueckgabe rc (0 ok), err gesetzt bei Fehler. */
static int job_run(const lach_shm_t *q, lach_res_t *res, char *err, size_t ecap, volatile long *cancel,
                   lacc_url_fn open_url)
{
    lacc_srv_t srv;
    lacc_store_t st;
    int rc = 1;
    const char *dir = q->dir;
    memset(&st, 0, sizeof st);
    err[0] = '\0';
    if (strcmp(q->op, "ping") == 0) return 0;
#if (defined(SB_TEST_HOOKS) && SB_TEST_HOOKS) || (defined(SB_LAUNCHER_SELFTEST) && SB_LAUNCHER_SELFTEST)
    if (strcmp(q->op, "wait") == 0) { /* Selbsttest (lach_selftest): bis Abbruch bzw. Frist warten, hoechstens 30 s */
        ULONGLONG t0 = GetTickCount64();
        int i;
        for (i = 0; i < 3000 && !*cancel && GetTickCount64() - t0 < (ULONGLONG)q->timeout_ms; i++) Sleep(10);
        fail(err, ecap, *cancel ? "cancel" : "timeout");
        return 1;
    }
#endif
    if (strcmp(q->op, "camp") == 0) { /* Kampagnen-Erreichbarkeit (reines TCP, W534) */
        int to = q->timeout_ms > 2500 ? q->timeout_ms - 2000 : 500; /* Frist des Aufrufers minus Reserve */
        if (to > 15000) to = 15000;
        return lcamp_probe(q->k, to, err, ecap);
    }
    if (strcmp(q->op, "info") == 0) { /* Kopf-Chip: GET /v1/info */
        rc = lacc_probe(&res->probe);
        if (rc != 0) strcpy_s(err, ecap, res->probe.error[0] ? res->probe.error : "net");
        return rc;
    }
    if (!dir[0]) {
        fail(err, ecap, "bad");
        return 1;
    }
    if (strcmp(q->op, "netrep") == 0) { /* W757 REPORT-FLUSH: dir = Ausgabeordner des Clients, a = eigene Version, k = Fassung */
        int ok = lacc_server(&srv);
        lnrq_flush(dir, q->a, q->k ? 1 : 0, ok ? job_netrep_send : NULL, &srv, &res->nrq);
        if (!ok) fail(err, ecap, "off");
        else if (res->nrq.error[0]) fail(err, ecap, res->nrq.error);
        return res->nrq.left > 0 || res->nrq.busy;
    }
    if (strcmp(q->op, "perfrep") == 0) { /* W768 PERF-REPORT: dir = Ausgabeordner des Clients; Ergebnis in res->nrq */
        int ok = lacc_server(&srv);
        lprq_flush(dir, ok ? job_perfrep_send : NULL, &srv, &res->nrq);
        if (!ok) fail(err, ecap, "off");
        else if (res->nrq.error[0]) fail(err, ecap, res->nrq.error);
        return res->nrq.left > 0 || res->nrq.busy;
    }
    if (lacc_store_load(dir, &st) != 1) memset(&st, 0, sizeof st);
    if (strcmp(q->op, "load") == 0) { /* oeffentliche Felder (Ergebnis st, s. lach_job) */
        SecureZeroMemory(&st, sizeof st);
        return 0;
    }
    if (strcmp(q->op, "recovery-show") == 0 || strcmp(q->op, "game-auth") == 0) {
        if (!st.have) {
            fail(err, ecap, "no_account");
        } else if (q->op[0] == 'r') {
            lacc_recovery_code(st.account, st.key, res->code, sizeof res->code);
            rc = 0;
        } else {
            lacc_game_auth(&st, (long long)time(NULL), res->auth, sizeof res->auth);
            rc = 0;
        }
        SecureZeroMemory(&st, sizeof st);
        return rc;
    }
    if (strcmp(q->op, "lobbies") == 0) {
        rc = lacc_lobbies(st.have ? &st : NULL, &res->lob);
        if (rc != 0) strcpy_s(err, ecap, res->lob.error[0] ? res->lob.error : "bad");
        SecureZeroMemory(&st, sizeof st);
        return rc;
    }
    if (strcmp(q->op, "camp-pilot") == 0) { /* W839: eigene Kampagnendaten (angemeldet) */
        rc = lacc_camp_pilot(st.have ? &st : NULL, &res->camp);
        if (rc != 0) strcpy_s(err, ecap, res->camp.error[0] ? res->camp.error : "bad");
        SecureZeroMemory(&st, sizeof st);
        return rc;
    }
    if (strcmp(q->op, "camp-carry") == 0) { /* W839: Uebertrag waehlen; k = Round, b = "t:s,...", c = "none" */
        int type[LCP_MAX_PICKS];
        uint32_t serial[LCP_MAX_PICKS];
        int n = lcp_picks_parse(q->b, type, serial, LCP_MAX_PICKS);
        if (n < 0 || (n == 0 && strcmp(q->c, "none") != 0) || (n > 0 && q->c[0])) {
            strcpy_s(res->camp.error, sizeof res->camp.error, "bad");
            fail(err, ecap, "bad");
            rc = 1;
        } else {
            rc = lacc_camp_carry(st.have ? &st : NULL, q->k, type, serial, n, n == 0, &res->camp);
            if (rc != 0) strcpy_s(err, ecap, res->camp.error[0] ? res->camp.error : "bad");
        }
        SecureZeroMemory(&st, sizeof st);
        return rc;
    }
    if (strncmp(q->op, "camp-trade", 10) == 0) { /* W850: Handel; offer: a = "t:s", k = Wunsch-Typ; withdraw: a =
                                                   * Kennzeichen; accept: a = Kennzeichen, k = eigene Seriennummer */
        const char *w = q->op + 10;
        if (!w[0]) rc = lacc_camp_trade(st.have ? &st : NULL, &res->trade);
        else if (strcmp(w, "-offer") == 0) rc = lacc_camp_trade_write(st.have ? &st : NULL, 'o', q->a, q->k, &res->trade);
        else if (strcmp(w, "-withdraw") == 0) rc = lacc_camp_trade_write(st.have ? &st : NULL, 'w', q->a, 0, &res->trade);
        else if (strcmp(w, "-accept") == 0) rc = lacc_camp_trade_write(st.have ? &st : NULL, 'a', q->a, q->k, &res->trade);
        else {
            strcpy_s(res->trade.error, sizeof res->trade.error, "bad");
            rc = 1;
        }
        if (rc != 0) strcpy_s(err, ecap, res->trade.error[0] ? res->trade.error : "bad");
        SecureZeroMemory(&st, sizeof st);
        return rc;
    }
    lacc_server(&srv);
    if (strcmp(q->op, "status") == 0) rc = lacc_op_status(&srv, &st, &res->status, err, ecap);
    else if (strcmp(q->op, "check") == 0) rc = lacc_op_check(&srv, q->a, &res->avail, err, ecap);
    else if (strcmp(q->op, "create") == 0) rc = lacc_op_create_gt(&srv, dir, q->a, q->c, &st, &res->gts, err, ecap);
    else if (strcmp(q->op, "gtcheck") == 0)
        rc = lacc_op_gamertag_check(&srv, q->a[0] ? q->a : NULL, q->c[0] ? q->c : NULL, &res->gtc, err, ecap);
    else if (strcmp(q->op, "gtset") == 0) rc = lacc_op_gamertag_set(&srv, &st, q->a, &res->gts, err, ecap);
    else if (strcmp(q->op, "discord-link") == 0 || strcmp(q->op, "discord-login") == 0) {
        int to = q->timeout_ms > 7000 ? q->timeout_ms - 5000 : 180000; /* Frist des Aufrufers minus Reserve */
        lacc_url_fn prev = g_lacc_open_url;
        g_lacc_open_url = open_url; /* Browser: geprueft im Launcher (launcher_acchelp.c) */
        rc = lacc_op_discord(&srv, dir, strcmp(q->op, "discord-login") == 0, &st, to, cancel, err, ecap);
        g_lacc_open_url = prev;
    } else if (strcmp(q->op, "login-set") == 0) rc = lacc_op_login_set(&srv, &st, q->a, q->b, err, ecap);
    else if (strcmp(q->op, "login") == 0) rc = lacc_op_login(&srv, dir, q->a, q->b, &st, err, ecap);
    else if (strcmp(q->op, "transfer") == 0) rc = lacc_op_transfer(&srv, dir, q->a, &st, err, ecap);
    else if (strcmp(q->op, "recovery") == 0) rc = lacc_op_recovery(&srv, dir, q->a, &st, err, ecap);
    else if (strcmp(q->op, "delete") == 0) rc = lacc_op_delete(&srv, dir, &st, err, ecap);
    else fail(err, ecap, "bad");
    SecureZeroMemory(&st, sizeof st);
    if (rc != 0 && !err[0]) fail(err, ecap, "bad");
    return rc;
}

int lach_job(const lach_shm_t *q, lach_res_t *res, char *err, size_t ecap, volatile long *cancel,
             lacc_url_fn open_url)
{
    volatile long never = 0;
    int rc;
    memset(res, 0, sizeof *res);
    rc = job_run(q, res, err, ecap, cancel ? cancel : &never, open_url);
    if (q->dir[0] && strcmp(q->op, "netrep") != 0 && strcmp(q->op, "perfrep") != 0) { /* Schluesseldatei nach dem Auftrag: nur oeffentliche Felder (W757: netrep hat den Ausgabeordner) */
        res->st_load = lacc_store_load(q->dir, &res->st);
        SecureZeroMemory(res->st.key, sizeof res->st.key);
    }
    res->filled = 1;
    return rc;
}
