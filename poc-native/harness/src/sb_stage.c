/* sb_stage.c - W579 SB-ATMOS: Stage-Licht-Daten aus einem Override-Ordner + Vorher/Nachher-Test-Haken.
 * Beschreibung s. sb_stage.h, Feldtabelle s. docs/SB_STAGE_LICHT.md. Quelltext ASCII.
 *
 * Format-Wissen aus eigener Analyse der Retail-XBE (Kopierroutine nach dem Laden der STGDAT-Datei: Datei-Offset ->
 * Spiel-Global, Beschriftungen aus dem im Retail-Spiel enthaltenen Licht-Editor). Kein uebernommener Code. */
#include "render_int.h"
#include "sb_profile.h" /* g_sba_loc */
#include "sb_state.h"   /* sb_in_mission */
#include "sb_stage.h"
#include "sb_stage_name.h"
#include "sb_view.h" /* W595: view.txt pct=/fog=/azim=/elev= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int krnl_read_d(const char *rel, unsigned char **buf, unsigned *len); /* krnl_file.c */
void sb_render_shot_name(const char *name, ID3D11Resource *src);    /* d3d11_render.c */

/* zuletzt vom Spiel geoeffnete Stage-Datei (D:-relativ) */
static char g_stg_drel[260];
static char g_stg_host[MAX_PATH]; /* Datei aus stage_dir, falls umgeleitet (sonst leer) */
static int g_stg_kind;

int sb_stage_redirect(const char *drel, char *host, size_t cap)
{
    char fn[40], p[MAX_PATH];
    int kind = 0;
    DWORD at;
    static unsigned nlog;
    if (!sb_stage_name_ok(drel, fn, sizeof fn, &kind)) { return 0; }
    strncpy_s(g_stg_drel, sizeof g_stg_drel, drel, _TRUNCATE);
    g_stg_kind = kind;
    g_stg_host[0] = 0;
    if (!g_cfg.stage_dir[0] || !host || cap < 8) { return 0; }
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s", g_cfg.stage_dir, fn);
    at = GetFileAttributesA(p);
    if (at == INVALID_FILE_ATTRIBUTES || (at & FILE_ATTRIBUTE_DIRECTORY)) {
        if (nlog < 64u) { nlog++; HLOG_I("STAGE override: '%s' nicht im Ordner, Original", fn); }
        return 0;
    }
    strncpy_s(host, cap, p, _TRUNCATE);
    strncpy_s(g_stg_host, sizeof g_stg_host, p, _TRUNCATE);
    if (nlog < 64u) { nlog++; HLOG_I("STAGE override: '%s' <- '%s'", fn, p); }
    return 1;
}

/* ---- TEST(W579) stage_ab ---------------------------------------------------------------------------------- */
/* SB1: Datei-Offset -> Spiel-Global (EU-Adressen, Zugriff ueber SBA(); US gleich gebaut, Daten +0x740). Nur Felder, die
 * das Spiel je Bild liest (Licht, Nebel, Schatten, Wasser/Rauschen/Regen-Farben, Sonnenblitz, Himmel, Zellenkarten-
 * Winkel). Nicht live: Startposition, Missions-Schalter, Partikelzahlen (Int). */
typedef struct { unsigned short off; unsigned g; } stg_live_t;
static const stg_live_t kStgLive[] = {
    { 0x00, 0x356C74 }, { 0x04, 0x356C78 }, { 0x08, 0x356C7C }, { 0x0C, 0x356C80 }, /* world light */
    { 0x10, 0x35224C }, { 0x14, 0x352250 }, { 0x18, 0x352254 }, { 0x1C, 0x352258 }, /* world ambient */
    { 0x20, 0x351608 }, { 0x24, 0x35160C }, { 0x28, 0x351610 }, { 0x2C, 0x351614 }, /* cockpit light */
    { 0x30, 0x352084 }, { 0x34, 0x352088 }, { 0x38, 0x35208C }, { 0x3C, 0x352090 }, /* cockpit ambient */
    { 0x40, 0x35222C }, { 0x44, 0x352230 }, { 0x48, 0x352234 }, { 0x4C, 0x352238 }, /* cockpit ambient-A */
    { 0x50, 0x354E98 },                                                             /* fog color ARGB */
    { 0x54, 0x356DA0 }, { 0x58, 0x35227C }, { 0x5C, 0x354F68 }, { 0x60, 0x356EDC }, /* fog start/end/sub */
    { 0x64, 0x352168 }, { 0x68, 0x352110 }, { 0x6C, 0x3515CC }, { 0x70, 0x352164 }, /* shadow dir/zofs/slope */
    { 0x74, 0x34702C }, { 0x78, 0x356C98 }, { 0x7C, 0x352BB4 },                     /* shadow dist/z start/end */
    { 0x80, 0x347018 }, { 0x84, 0x351820 }, { 0x88, 0x356D44 },                     /* mip bias, wave */
    { 0x8C, 0x356EA0 }, { 0x90, 0x3559F0 }, { 0x94, 0x352BB8 }, { 0x98, 0x346F30 }, /* noise */
    { 0x9C, 0x352150 }, { 0xA0, 0x354EC4 },
    { 0xA4, 0x356FB0 }, { 0xA8, 0x355008 }, { 0xAC, 0x351528 }, { 0xB0, 0x352BA0 }, /* rain color */
    { 0xB8, 0x3516C0 }, { 0xC4, 0x351574 }, { 0xC8, 0x356F84 },                     /* rain speed, spot */
    { 0xD4, 0x34784C }, { 0xD8, 0x3514D4 },                                         /* sun flash */
    { 0xF0, 0x35152C },                                                             /* bump rate */
    { 0x114, 0x346F34 }, { 0x118, 0x35154C }, { 0x11C, 0x346F64 },                  /* cell-map half angles */
    { 0x120, 0x352050 }, { 0x124, 0x352054 }, { 0x128, 0x352058 }, { 0x12C, 0x35205C }, /* BG (sky) color */
    { 0x130, 0x355EF4 }, { 0x134, 0x3514DC }, { 0x138, 0x347028 },                  /* sky ofs y, scroll */
};
#define STG_NLIVE ((int)(sizeof kStgLive / sizeof kStgLive[0]))
#define STG_MAXV 8

static unsigned char *g_ab_org, *g_ab_var[STG_MAXV];
static unsigned g_ab_orglen, g_ab_varlen[STG_MAXV];
static char g_ab_for[260];          /* Stage-Datei, fuer die die Puffer gelten */
static int g_ab_nv, g_ab_active;    /* Anzahl Varianten, aktive Variante (0 = Original) */
static unsigned g_ab_save[STG_NLIVE];
static unsigned char g_ab_saved[STG_NLIVE];

/* TEST(W579) Sichtweite ausserhalb der Stage-Datei: optionale Datei <ordner k>\view.txt mit "far=<u> far_sub=<u>
 * cell=<zellen>". Fernebene Hauptkamera [0x354688] (Missionsstart 230), Nebenkamera [0x351584] (184), Radius der
 * Sicht-Zellenkarte .rdata 0x260054 (52 Zellen a 5u, nur FUN_00030190 liest ihn). Nur fuer Vorher/Nachher-Bilder. */
static const unsigned kViewAddr[3] = { 0x354688u, 0x351584u, 0x260054u };
static float g_ab_view[STG_MAXV][3];   /* 0 = unveraendert */
static int g_ab_vx[STG_MAXV][4];       /* W595: pct, fog, azim, elev ueber sb_view (-1 bzw. -1000 = Einstellung) */
static unsigned g_ab_vsave[3];
static unsigned char g_ab_vsaved[3];

/* W638: eu = EU-Adresse, Zugriff ueber SBA() (US +0x740) */
static unsigned view_peek(unsigned eu)
{
    return *(volatile unsigned *)(uintptr_t)SBA(eu);
}

static void view_poke(unsigned eu, unsigned v)
{
    DWORD old = 0;
    const unsigned a = SBA(eu);
    if (eu == 0x260054u) { /* .rdata: Schreibschutz nur fuer diesen Wert aufheben */
        if (!VirtualProtect((void *)(uintptr_t)a, 4, PAGE_READWRITE, &old)) { return; }
        *(volatile unsigned *)(uintptr_t)a = v;
        VirtualProtect((void *)(uintptr_t)a, 4, old, &old);
        return;
    }
    *(volatile unsigned *)(uintptr_t)a = v;
}

static int ab_dirs(char dirs[STG_MAXV][MAX_PATH])
{
    const char *s = g_cfg.stage_ab;
    int n = 0;
    while (*s && n < STG_MAXV) {
        const char *e = strchr(s, '|');
        size_t l = e ? (size_t)(e - s) : strlen(s);
        if (l > 0 && l < MAX_PATH) { memcpy(dirs[n], s, l); dirs[n][l] = '\0'; n++; }
        if (!e) { break; }
        s = e + 1;
    }
    return n;
}

static unsigned char *read_host(const char *p, unsigned *len)
{
    FILE *f = NULL;
    unsigned char *b;
    long n;
    *len = 0;
    if (fopen_s(&f, p, "rb") != 0 || !f) { return NULL; }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 4096) { fclose(f); return NULL; }
    b = (unsigned char *)malloc((size_t)n);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b) { *len = (unsigned)n; }
    return b;
}

/* W595: "pct=<%> fog=<%> azim=<grad> elev=<%>" -> x[4] (Regler-Werte fuer sb_view, -1 bzw. azim -1000 = Einstellung) */
static void parse_viewx(const char *t, int x[4])
{
    const char *s;
    x[0] = x[1] = x[3] = -1; x[2] = -1000;
    if ((s = strstr(t, "pct=")) != NULL) { x[0] = atoi(s + 4); }
    if ((s = strstr(t, "fog=")) != NULL && (s == t || s[-1] != '_')) { x[1] = atoi(s + 4); }
    if ((s = strstr(t, "azim=")) != NULL) { x[2] = atoi(s + 5); }
    if ((s = strstr(t, "elev=")) != NULL) { x[3] = atoi(s + 5); }
}

/* "far=<u> far_sub=<u> cell=<zellen>" -> v[3] (0 = unveraendert; ausserhalb der Grenzen ebenfalls 0) */
static void parse_view(const char *t, float v[3])
{
    const char *s;
    v[0] = v[1] = v[2] = 0.0f;
    if ((s = strstr(t, "far_sub=")) != NULL) { v[1] = (float)atof(s + 8); }
    if ((s = strstr(t, "far=")) != NULL && (s == t || s[-1] != '_')) { v[0] = (float)atof(s + 4); }
    if ((s = strstr(t, "cell=")) != NULL) { v[2] = (float)atof(s + 5); }
    if (v[0] < 0.0f || v[0] > 2000.0f) { v[0] = 0.0f; }
    if (v[1] < 0.0f || v[1] > 2000.0f) { v[1] = 0.0f; }
    if (v[2] < 0.0f || v[2] > 60.0f) { v[2] = 0.0f; } /* Karte 128x128 um (64,64) */
}

static int ab_load(void)
{
    char dirs[STG_MAXV][MAX_PATH], fn[40], p[MAX_PATH];
    int k, n, kind = 0;
    if (g_stg_kind != 1 || !g_stg_drel[0]) { return 0; }
    if (g_ab_org && strcmp(g_ab_for, g_stg_drel) == 0) { return g_ab_nv; }
    free(g_ab_org); g_ab_org = NULL; g_ab_orglen = 0;
    for (k = 0; k < STG_MAXV; k++) { free(g_ab_var[k]); g_ab_var[k] = NULL; g_ab_varlen[k] = 0; }
    g_ab_nv = 0;
    strncpy_s(g_ab_for, sizeof g_ab_for, g_stg_drel, _TRUNCATE);
    if (g_stg_host[0]) { g_ab_org = read_host(g_stg_host, &g_ab_orglen); } /* Basis = tatsaechlich geladene Datei (stage_dir) */
    if (!sb_stage_name_ok(g_stg_drel, fn, sizeof fn, &kind) ||
        (!g_ab_org && krnl_read_d(g_stg_drel, &g_ab_org, &g_ab_orglen) != 0)) {
        HLOG_W("STAGEAB: Original '%s' nicht lesbar", g_stg_drel);
        g_ab_org = NULL;
        return 0;
    }
    n = ab_dirs(dirs);
    for (k = 0; k < n; k++) {
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s", dirs[k], fn);
        g_ab_var[k] = read_host(p, &g_ab_varlen[k]);
        HLOG_I("STAGEAB: Variante %d '%s' %s (%u B)", k + 1, p, g_ab_var[k] ? "geladen" : "FEHLT (= Original)", g_ab_varlen[k]);
        {
            unsigned vl = 0;
            unsigned char *vt;
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\view.txt", dirs[k]);
            vt = read_host(p, &vl);
            g_ab_view[k][0] = g_ab_view[k][1] = g_ab_view[k][2] = 0.0f;
            g_ab_vx[k][0] = g_ab_vx[k][1] = g_ab_vx[k][3] = -1; g_ab_vx[k][2] = -1000;
            if (vt) {
                char t[256];
                size_t m = vl < sizeof t - 1 ? vl : sizeof t - 1;
                memcpy(t, vt, m);
                t[m] = '\0';
                free(vt);
                parse_view(t, g_ab_view[k]);
                parse_viewx(t, g_ab_vx[k]);
                HLOG_I("STAGEAB: Variante %d Sicht far=%.0f far_sub=%.0f cell=%.0f (0 = Original)", k + 1, g_ab_view[k][0],
                       g_ab_view[k][1], g_ab_view[k][2]);
            }
        }
    }
    g_ab_nv = n;
    return n;
}

static void ab_apply(int k)
{
    int i, nch = 0;
    if (k == g_ab_active) { return; }
    for (i = 0; i < STG_NLIVE; i++) { /* zurueck auf den Spielstand */
        if (g_ab_saved[i]) { *(volatile unsigned *)(uintptr_t)SBA(kStgLive[i].g) = g_ab_save[i]; g_ab_saved[i] = 0; }
    }
    for (i = 0; i < 3; i++) {
        if (g_ab_vsaved[i]) { view_poke(kViewAddr[i], g_ab_vsave[i]); g_ab_vsaved[i] = 0; }
    }
    g_ab_active = 0;
    sb_view_ab_set(0, -1, -1, -1000, -1);
    if (k <= 0 || k > g_ab_nv || !g_ab_org) { return; }
    if (g_ab_vx[k - 1][0] >= 0 || g_ab_vx[k - 1][1] >= 0 || g_ab_vx[k - 1][2] > -1000 || g_ab_vx[k - 1][3] >= 0) {
        sb_view_ab_set(1, g_ab_vx[k - 1][0], g_ab_vx[k - 1][1], g_ab_vx[k - 1][2], g_ab_vx[k - 1][3]); /* W595 */
        nch++;
    }
    for (i = 0; i < 3; i++) {
        if (g_ab_view[k - 1][i] > 0.0f) {
            unsigned v;
            memcpy(&v, &g_ab_view[k - 1][i], 4);
            g_ab_vsave[i] = view_peek(kViewAddr[i]);
            g_ab_vsaved[i] = 1;
            view_poke(kViewAddr[i], v);
            nch++;
        }
    }
    if (!g_ab_var[k - 1]) { g_ab_active = k; return; }
    for (i = 0; i < STG_NLIVE; i++) {
        unsigned o = kStgLive[i].off, vo, vv;
        if (o + 4u > g_ab_orglen || o + 4u > g_ab_varlen[k - 1]) { continue; }
        memcpy(&vo, g_ab_org + o, 4);
        memcpy(&vv, g_ab_var[k - 1] + o, 4);
        if (vo == vv) { continue; }
        g_ab_save[i] = *(volatile unsigned *)(uintptr_t)SBA(kStgLive[i].g);
        g_ab_saved[i] = 1;
        *(volatile unsigned *)(uintptr_t)SBA(kStgLive[i].g) = vv;
        nch++;
    }
    g_ab_active = k;
    {
        static unsigned nlog;
        if (nlog < 400u) { nlog++; HLOG_I("STAGEAB f=%u Variante %d aktiv (%d Felder)", g_present_no, k, nch); }
    }
}

void sb_stage_ab_present(unsigned n)
{
    unsigned sf = (unsigned)g_cfg.screenshot_frame, ev = (unsigned)g_cfg.screenshot_every, p, q;
    int nv, want = 0;
    if (g_sba_loc) { return; }
    if (!g_cfg.stage_ab[0]) { return; }
    if (!sf || !ev || n < sf || !sb_in_mission()) { ab_apply(0); return; }
    nv = ab_load();
    if (nv <= 0 || ev < (unsigned)(2 * nv + 2)) { ab_apply(0); return; }
    if (n > sf + (unsigned)g_cfg.screenshot_max * ev + ev) { ab_apply(0); return; }
    p = (n - sf) % ev;
    if (g_cfg.view_census && g_cfg.m3d_census > 0) { /* DIAG(W595): Zensus im Bild p+2 (Original-Bild bzw. Variante) */
        extern volatile int g_fx_census_req;
        unsigned q2 = p + 2u;
        if (q2 == ev || (q2 >= 2u && q2 <= (unsigned)(2 * nv) && (q2 & 1u) == 0u)) { g_fx_census_req = 1; }
    }
    if (p >= 2u && p <= (unsigned)(2 * nv) && (p & 1u) == 0u && g_ab_active == (int)(p / 2u)) {
        char nm[48];
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "shot_%06u_s%u", n - p, p / 2u);
        sb_render_shot_name(nm, NULL);
    }
    q = p + 1u; /* naechstes Bild */
    if (q >= 1u && q <= (unsigned)(2 * nv)) { want = (int)((q + 1u) / 2u); }
    ab_apply(want);
}
