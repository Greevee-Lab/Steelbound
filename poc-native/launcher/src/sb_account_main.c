/* sb_account_main.c - W537 LAUNCHER-SLIM: Konto-Hilfsprogramm sb_account.exe (s. launcher_acchelp.h).
 *
 * Wird nur vom Steelbound Launcher gestartet ("--job <Handle>", unsichtbar) und beendet sich nach genau einem
 * Auftrag. Auftrag und Ergebnis stehen im vom Launcher vererbten, unbenannten Speicherblock. Ohne gueltigen Block tut
 * es nichts (Exit 2). Kein Fenster, keine Konsole, keine Pipes, kein Autostart, keine Dateien ausser der eigenen
 * Schluesseldatei im Ordner, den der Launcher nennt.
 * Quelltext ASCII. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "launcher_acchelp.h"
#include "launcher_account.h"
#include "launcher_camp.h"
#include "launcher_app.h"

static lach_shm_t *g_m;
static volatile long g_cancel;

/* Die Kontologik gibt im Hilfsprogramm nichts aus (CLI und Testausgaben sind nur im Launcher). */
int cli_printf(const char *fmt, ...)
{
    (void)fmt;
    return 0;
}

/* Discord: URL in den Block, Launcher wecken (er oeffnet den Browser) */
static int url_to_launcher(const char *url)
{
    if (strlen(url) >= sizeof g_m->url) return 1;
    strcpy_s(g_m->url, sizeof g_m->url, url);
    return SetEvent((HANDLE)(UINT_PTR)g_m->ev_url) ? 0 : 1;
}

/* Abbruch: Ereignis des Launchers oder Launcher beendet */
static DWORD WINAPI cancel_watch(LPVOID p)
{
    HANDLE w[2];
    (void)p;
    w[0] = (HANDLE)(UINT_PTR)g_m->ev_cancel;
    w[1] = (HANDLE)(UINT_PTR)g_m->h_parent;
    WaitForMultipleObjects(2, w, FALSE, INFINITE);
    InterlockedExchange(&g_cancel, 1);
    return 0;
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show)
{
    static lach_res_t res;
    lach_shm_t *q;
    const char *p;
    char err[48] = "";
    unsigned long hv;
    HANDLE map, th;
    int rc;
    (void)hi;
    (void)hp;
    (void)show;
    p = cmd ? strstr(cmd, "--job ") : NULL;
    if (!p) return 2;
    hv = strtoul(p + 6, NULL, 10);
    map = (HANDLE)(UINT_PTR)hv;
    if (!hv) return 2;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    g_m = (lach_shm_t *)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(lach_shm_t));
    if (!g_m) return 2;
    if (memcmp(g_m->magic, LACH_MAGIC, sizeof LACH_MAGIC) != 0 || g_m->size != sizeof *g_m ||
        g_m->res_size != sizeof(lach_res_t)) {
        UnmapViewOfFile(g_m);
        return 3; /* andere Fassung: der Launcher meldet "helper" */
    }
    /* Auftrag lokal kopieren (Block kann waehrenddessen nur url/Ergebnis bekommen) */
    q = (lach_shm_t *)calloc(1, sizeof *q);
    if (!q) return 4;
    memcpy(q, g_m, sizeof *q);
    q->op[sizeof q->op - 1] = q->dir[sizeof q->dir - 1] = '\0';
    q->a[sizeof q->a - 1] = q->b[sizeof q->b - 1] = q->c[sizeof q->c - 1] = '\0';
    SecureZeroMemory(g_m->b, sizeof g_m->b); /* Passwort nur noch in der lokalen Kopie */
    th = CreateThread(NULL, 0, cancel_watch, NULL, 0, NULL);
    if (th) CloseHandle(th);
    rc = lach_job(q, &res, err, sizeof err, &g_cancel, url_to_launcher); /* W543: gemeinsamer Code (launcher_accjob.c) */
    SecureZeroMemory(q, sizeof *q);
    free(q);
    g_m->rc = rc;
    strcpy_s(g_m->err, sizeof g_m->err, rc ? err : "");
    g_m->res = res;
    SecureZeroMemory(&res, sizeof res);
    MemoryBarrier();
    g_m->done = 1;
    UnmapViewOfFile(g_m);
    return 0;
}
