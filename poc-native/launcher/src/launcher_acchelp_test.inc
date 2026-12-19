/* launcher_acchelp_test.inc - Selbsttest Konto-Hilfsauftraege (lach_selftest).
 * W939 V9: mechanisch aus launcher_acchelp.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_acchelp.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

typedef struct {
    volatile long *flag;
    DWORD ms;
} lach_tcancel_t;

static DWORD WINAPI lach_tcancel(LPVOID v)
{
    lach_tcancel_t *t = (lach_tcancel_t *)v;
    Sleep(t->ms);
    InterlockedExchange(t->flag, 1);
    return 0;
}

/* Laeuft noch ein sb_account.exe, das dieser Launcher gestartet hat? (Kindprozesse per Snapshot, nur zaehlen) */
#include <tlhelp32.h>
static int lach_children(void)
{
    HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe;
    DWORD me = GetCurrentProcessId();
    int n = 0;
    if (sn == INVALID_HANDLE_VALUE) return -1;
    pe.dwSize = sizeof pe;
    if (Process32FirstW(sn, &pe)) {
        do {
            if (pe.th32ParentProcessID == me && _wcsicmp(pe.szExeFile, L"" LACH_EXE) == 0) n++;
        } while (Process32NextW(sn, &pe));
    }
    CloseHandle(sn);
    return n;
}

void lach_selftest(int *pass, int *fail_n)
{
    char why[200] = "", e[48];
    lach_res_t *res = (lach_res_t *)calloc(1, sizeof *res);
    int rc, wait_ok = 1;
    /* 1) nur die Discord-Autorisierung (Test-Launcher zusaetzlich Loopback) wird geoeffnet */
    if (!url_allowed(SB_DISCORD_AUTHORIZE_URL "?response_type=code") ||
        url_allowed("https://discord.com.evil.example/oauth2/authorize?x") ||
        url_allowed(SB_DISCORD_AUTHORIZE_URL "X?y") || url_allowed("file:///C:/x") ||
        url_allowed("https://example.com/?" SB_DISCORD_AUTHORIZE_URL))
        strcpy_s(why, sizeof why, "URL-Pruefung");
    if (!why[0] && (open_url("https://example.com/") == 0 || open_url(SB_DISCORD_AUTHORIZE_URL "?a b") == 0))
        strcpy_s(why, sizeof why, "fremde URL wuerde geoeffnet");
    /* 2) echte Aufrufe: ping, unbekannter Auftrag (mit Zeilenumbruch im Wert) */
    if (!why[0]) {
        rc = lach_run("ping", NULL, NULL, NULL, NULL, 0, 10000, NULL, res, e, sizeof e);
        if (rc != 0) _snprintf_s(why, sizeof why, _TRUNCATE, "ping rc %d err %s (sb_account.exe neben dem Launcher?)", rc, e);
    }
    if (!why[0]) {
        rc = lach_run("gibt-es-nicht", "gibt_es_nicht_w537", "a\nb", "x", NULL, 0, 10000, NULL, res, e, sizeof e);
        if (rc != 1 || strcmp(e, "bad") != 0) _snprintf_s(why, sizeof why, _TRUNCATE, "unbekannter Auftrag rc %d err %s", rc, e);
    }
    /* 3) Abbruch und Frist (Auftrag "wait" gibt es nur im Entwickler-/Test-Hilfsprogramm; ausgeliefertes -> "bad") */
    if (!why[0]) {
        volatile long flag = 0;
        lach_tcancel_t t = { &flag, 300 };
        HANDLE th = CreateThread(NULL, 0, lach_tcancel, &t, 0, NULL);
        ULONGLONG t0 = GetTickCount64();
        rc = lach_run("wait", NULL, NULL, NULL, NULL, 0, 20000, &flag, res, e, sizeof e);
        if (th) {
            WaitForSingleObject(th, 5000);
            CloseHandle(th);
        }
        if (rc == 1 && strcmp(e, "bad") == 0) {
            wait_ok = 0; /* ausgeliefertes Hilfsprogramm neben dem Test-Launcher */
        } else if (rc != 1 || strcmp(e, "cancel") != 0 || GetTickCount64() - t0 > 4000) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Abbruch rc %d err %s nach %llu ms", rc, e, GetTickCount64() - t0);
        }
    }
    if (!why[0] && wait_ok) {
        ULONGLONG t0 = GetTickCount64();
        rc = lach_run("wait", NULL, NULL, NULL, NULL, 0, 1200, NULL, res, e, sizeof e);
        if (rc != 1 || strcmp(e, "timeout") != 0 || GetTickCount64() - t0 > 6000)
            _snprintf_s(why, sizeof why, _TRUNCATE, "Frist rc %d err %s nach %llu ms", rc, e, GetTickCount64() - t0);
    }
    if (!why[0] && lach_children() > 0) strcpy_s(why, sizeof why, "sb_account.exe laeuft nach dem Auftrag weiter");
    free(res);
    if (!why[0]) {
        printf("PASS W537/W543 Konto-Auftraege (%s): URL-Pruefung (nur Discord-Autorisierung), ping, unbekannter "
               "Auftrag, %s, kein Restprozess\n", LACH_SPAWN ? "sb_account.exe" : "im Launcher",
               wait_ok ? "Abbruch + Frist" : "Abbruch/Frist uebersprungen (Release-Hilfsprogramm)");
        (*pass)++;
    } else {
        printf("FAIL W537/W543 Konto-Auftraege (%s): %s\n", LACH_SPAWN ? "sb_account.exe" : "im Launcher", why);
        (*fail_n)++;
    }
}
