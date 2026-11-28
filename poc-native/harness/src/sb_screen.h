#pragma once
/* sb_screen.h - W546 (GitHub #138) SCREEN-SELECT: Bildschirmwahl fuer Launcher (Liste unter Anzeige) und
 * Client (Fensterlage beim Start). Nur Header (statische Funktionen) wie sb_fpsrate.h, ASCII only.
 *
 * cfg [display] screen = GDI-Geraetename des Monitors (z. B. "\\.\DISPLAY2", wie MONITORINFOEX.szDevice und
 * DXGI_OUTPUT_DESC.DeviceName). Leer = Hauptbildschirm = Standard: der Client oeffnet das Fenster wie bisher
 * mit CW_USEDEFAULT (bitgleich). Mit Wert oeffnet er es zentriert im Arbeitsbereich des gewaehlten Monitors;
 * randlos und exklusiv folgen dem Monitor des Fensters (render_winmode.c, fs_monitor=0). Fehlt der Monitor
 * (abgesteckt), gilt der Hauptbildschirm (Log-Zeile, Launcher-Hinweis). */
#include <windows.h>
#include <string.h>
#include <wchar.h>

#define SB_SCREEN_MAX 16
#define SB_SCREEN_DEV 40

typedef struct {
    HMONITOR hm;
    char dev[SB_SCREEN_DEV]; /* GDI-Geraetename (ASCII) */
    wchar_t name[64];        /* Anzeigename aus der EDID (leer = unbekannt) */
    RECT rc, work;           /* Monitor- und Arbeitsbereich (virtuelle Desktop-Koordinaten) */
    int w, h, hz;            /* aktueller Modus (physische Pixel), hz 0 = unbekannt */
    int primary;             /* 1 = Hauptbildschirm */
    int num;                 /* Nummer aus dem Geraetenamen (DISPLAYn), 0 = keine */
} sb_screen_t;

typedef struct {
    sb_screen_t *out;
    int n, max;
} sb_screen_enum_t;

/* Nummer am Ende des Geraetenamens ("\\.\DISPLAY12" -> 12), 0 = keine. */
static int sb_screen_devnum(const char *dev)
{
    const char *p = dev + strlen(dev);
    int v = 0, mul = 1;
    while (p > dev && p[-1] >= '0' && p[-1] <= '9' && mul <= 1000) {
        p--;
        v += (*p - '0') * mul;
        mul *= 10;
    }
    return v;
}

/* Anzeigename (EDID) zum GDI-Geraetenamen per DisplayConfig; 0 = keiner. */
static int sb_screen_friendly(const wchar_t *gdi, wchar_t *out, int cap)
{
    UINT32 np = 0, nm = 0, i;
    DISPLAYCONFIG_PATH_INFO *pa = NULL;
    DISPLAYCONFIG_MODE_INFO *mo = NULL;
    int found = 0;
    out[0] = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) != ERROR_SUCCESS || !np || np > 64 || nm > 128) {
        return 0;
    }
    pa = (DISPLAYCONFIG_PATH_INFO *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, np * sizeof *pa);
    mo = (DISPLAYCONFIG_MODE_INFO *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (nm ? nm : 1) * sizeof *mo);
    if (pa && mo && QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, pa, &nm, mo, NULL) == ERROR_SUCCESS) {
        for (i = 0; i < np && !found; i++) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME sn;
            DISPLAYCONFIG_TARGET_DEVICE_NAME tn;
            ZeroMemory(&sn, sizeof sn);
            sn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            sn.header.size = sizeof sn;
            sn.header.adapterId = pa[i].sourceInfo.adapterId;
            sn.header.id = pa[i].sourceInfo.id;
            if (DisplayConfigGetDeviceInfo(&sn.header) != ERROR_SUCCESS || _wcsicmp(sn.viewGdiDeviceName, gdi) != 0) {
                continue;
            }
            ZeroMemory(&tn, sizeof tn);
            tn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
            tn.header.size = sizeof tn;
            tn.header.adapterId = pa[i].targetInfo.adapterId;
            tn.header.id = pa[i].targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&tn.header) == ERROR_SUCCESS && tn.monitorFriendlyDeviceName[0]) {
                wcsncpy_s(out, (size_t)cap, tn.monitorFriendlyDeviceName, _TRUNCATE);
                found = 1;
            }
        }
    }
    if (pa) { HeapFree(GetProcessHeap(), 0, pa); }
    if (mo) { HeapFree(GetProcessHeap(), 0, mo); }
    return found;
}

static BOOL CALLBACK sb_screen_enum_cb(HMONITOR hm, HDC dc, LPRECT rc, LPARAM lp)
{
    sb_screen_enum_t *e = (sb_screen_enum_t *)lp;
    MONITORINFOEXW mi;
    DEVMODEW dm;
    sb_screen_t *s;
    (void)dc;
    (void)rc;
    if (e->n >= e->max) { return FALSE; }
    ZeroMemory(&mi, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(hm, (MONITORINFO *)&mi)) { return TRUE; }
    s = &e->out[e->n];
    ZeroMemory(s, sizeof *s);
    s->hm = hm;
    WideCharToMultiByte(CP_ACP, 0, mi.szDevice, -1, s->dev, (int)sizeof s->dev, NULL, NULL);
    s->rc = mi.rcMonitor;
    s->work = mi.rcWork;
    s->primary = (mi.dwFlags & MONITORINFOF_PRIMARY) ? 1 : 0;
    s->w = mi.rcMonitor.right - mi.rcMonitor.left;
    s->h = mi.rcMonitor.bottom - mi.rcMonitor.top;
    ZeroMemory(&dm, sizeof dm);
    dm.dmSize = sizeof dm;
    if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) {
        if (dm.dmPelsWidth && dm.dmPelsHeight) {
            s->w = (int)dm.dmPelsWidth;
            s->h = (int)dm.dmPelsHeight;
        }
        s->hz = dm.dmDisplayFrequency > 1 ? (int)dm.dmDisplayFrequency : 0;
    }
    s->num = sb_screen_devnum(s->dev);
    sb_screen_friendly(mi.szDevice, s->name, 64);
    e->n++;
    return TRUE;
}

/* Alle Monitore, Hauptbildschirm zuerst, dann nach Geraetenummer. Anzahl. */
static int sb_screen_list(sb_screen_t *out, int max)
{
    sb_screen_enum_t e;
    int i, j;
    e.out = out;
    e.n = 0;
    e.max = max;
    if (max <= 0) { return 0; }
    EnumDisplayMonitors(NULL, NULL, sb_screen_enum_cb, (LPARAM)&e);
    for (i = 1; i < e.n; i++) { /* Einfuegesortierung: primary, dann num */
        sb_screen_t t = out[i];
        for (j = i; j > 0; j--) {
            const sb_screen_t *p = &out[j - 1];
            int before = (t.primary && !p->primary) || (t.primary == p->primary && t.num < p->num);
            if (!before) { break; }
            out[j] = out[j - 1];
        }
        out[j] = t;
    }
    return e.n;
}

/* Index des Monitors mit Geraetenamen dev in der Liste, -1 = nicht da (oder dev leer). */
static int sb_screen_find(const sb_screen_t *l, int n, const char *dev)
{
    int i;
    if (!dev || !dev[0]) { return -1; }
    for (i = 0; i < n; i++) {
        if (_stricmp(l[i].dev, dev) == 0) { return i; }
    }
    return -1;
}

/* Client: Fensterlage (Aussenmass ww x wh) fuer cfg screen. 1 = zentriert auf dem gewaehlten Monitor (*x, *y
 * gesetzt), 0 = leer (Standard, unveraendert), -1 = Monitor fehlt (unveraendert = Hauptbildschirm). Ein
 * Fenster groesser als der Arbeitsbereich beginnt an dessen linker oberer Ecke. */
static int sb_screen_window_pos(const char *dev, int ww, int wh, int *x, int *y)
{
    sb_screen_t l[SB_SCREEN_MAX];
    int n, k, aw, ah;
    if (!dev || !dev[0]) { return 0; }
    n = sb_screen_list(l, SB_SCREEN_MAX);
    k = sb_screen_find(l, n, dev);
    if (k < 0) { return -1; }
    aw = l[k].work.right - l[k].work.left;
    ah = l[k].work.bottom - l[k].work.top;
    *x = l[k].work.left + (ww < aw ? (aw - ww) / 2 : 0);
    *y = l[k].work.top + (wh < ah ? (ah - wh) / 2 : 0);
    return 1;
}
