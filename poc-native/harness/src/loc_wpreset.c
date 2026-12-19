/* loc_wpreset.c - W873 LOADOUT-DEFAULTS (#263, Prototyp): Standard-Bewaffnungen TYPE A/B/C je VT fuer neue LoC-Piloten.
 *
 * Das Spiel legt die Waffensaetze je Pilot ab (Pilotblock @0x727AE0 +0x4854, Datei CAMPUSER/LIVEUSER/LINKUSER) und
 * fuellt sie nur bei der Neuanlage eines Piloten mit der Werks-Ausruestung (FUN_0010E290: FUN_00127050, FUN_00127890,
 * dann Speichern). Genau dort, nach der Werks-Fuellung und vor dem Speichern, setzt dieser Eingriff TYPE A/B/C aus einer
 * Tabelle (Regeln loc_wpreset_rule.h). Bestehende Piloten/Spielstaende werden nie gelesen oder geaendert; CUSTOM (Satz 3)
 * bleibt Werks-Ausruestung. Ungueltige Eintraege bleiben Werks-Ausruestung (Log). Kein Lockstep-Zustand: die Saetze
 * sind lokale Vorauswahl im Menue; im Match zaehlt die gewaehlte Ausruestung, die das Spiel selbst uebertraegt.
 *
 * Schalter loc_wpreset (Standard 0 = Original; Launcher LoC > Tools "Community default loadouts" schreibt ihn in
 * user_loc.cfg). Tabelle: loc_wpreset_file, leer = <Programmordner>\data\loc_loadouts_community.txt (W879: die
 * Community-Tabelle von Zeerust_ liegt mit Erlaubnis fest im Repo, poc-native/data/, und immer im Paket).
 * Bestehende Piloten: Launcher "Jetzt uebernehmen" (launcher_wpreset.c, ohne Spiel, eingebaute VT-Tabellen). */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loc_wpreset.h"
#include "loc_wpreset_file.h" /* W873 Launcher-Weg: eingebaute VT-Tabellen (Abgleich mit dem Speicher) */
#include "loc_colors_rule.h"  /* W897 HANGAR 2b: Farben fuer neue Piloten */
#include "hcfg.h"
#include "hlog.h"

typedef uint32_t u32;
typedef uint8_t u8;

#define LWP_BLOCK 0x727AE0u     /* Pilotblock (0x131F0 B) */
#define LWP_MODE 0x72799Cu      /* u8: 0 Kampagne, 1 Live/Free, 2 System Link */
#define LWP_VTTAB 0x285C20u     /* je VT 0x18 B: Listen Haupt, Neben, Tank, (4.) */
#define LWP_FACTORY 0x2810B0u   /* je VT Zeiger auf die Werks-Ausruestung (8 B) */
#define LWP_FIXED 0x281140u     /* je VT Zeiger auf die Slot-Sperren (6 B) */
#define LWP_FILTER_FN 0xCFC10u  /* int __cdecl FUN_000CFC10(int art, int waffe): 1 = nicht waehlbar */
#define LWP_COLORS_FN 0x127890u /* void __cdecl FUN_00127890(pilot, block): Farben je VT (Original an der Hakenstelle) */
#define LWP_MAXE 96

typedef int(__cdecl *lwp_filter_fn)(int art, int waffe);
typedef void(__cdecl *lwp_colors_fn)(u32 a, u32 b);

static lwp_entry s_e[LWP_MAXE];
static int s_n, s_on;

static u32 lwp_rd(u32 va) { return *(volatile u32 *)(uintptr_t)va; }

static int lwp_copy_list(u32 p, u8 *out)
{
    int i;
    if (!p) return 0;
    for (i = 0; i < LWP_LIST_MAX; i++) {
        out[i] = *(const u8 *)(uintptr_t)(p + (u32)i);
        if (out[i] == 0xFE) return i + 1;
    }
    return 0; /* ohne Endezeichen: ungueltig */
}

/* Spieltabellen eines VT aus dem Speicher; 0 = VT ohne Listen. */
static int lwp_read_vt(int vt, lwp_vt *v)
{
    const lwp_filter_fn filt = (lwp_filter_fn)(uintptr_t)LWP_FILTER_FN;
    u32 pf = lwp_rd(LWP_FACTORY + 4u * (u32)vt), px = lwp_rd(LWP_FIXED + 4u * (u32)vt);
    int b, i;
    memset(v, 0, sizeof *v);
    for (b = 0; b < 3; b++) v->n[b] = lwp_copy_list(lwp_rd(LWP_VTTAB + (u32)vt * 0x18u + 4u * (u32)b), v->list[b]);
    if (!pf || !v->n[0] || !v->n[1] || !v->n[2]) return 0;
    for (i = 0; i < 6; i++) {
        v->factory[i] = *(const u8 *)(uintptr_t)(pf + (u32)i);
        v->fixed[i] = px ? (*(const u8 *)(uintptr_t)(px + (u32)i) != 0) : 0;
    }
    for (b = 0; b < 2; b++)
        for (i = 0; i < v->n[b]; i++) {
            const u8 w = v->list[b][i];
            if (w < LWP_LIST_MAX && w != 0xFF && w != 0xFE) v->filt[b][w] = (u8)(filt(b, w) != 0);
        }
    return 1;
}

/* Launcher-Weg "Jetzt uebernehmen" schreibt ohne Spiel mit den eingebauten VT-Tabellen (loc_wpreset_vt.h, aus loc.xbe).
 * Einmal je Lauf: dieselben Werte aus dem Spielspeicher (zur Laufzeit) gegen die eingebaute Tabelle pruefen. */
static void lwp_rom_check(void)
{
    static int done;
    int vt, same = 0, diff = 0, none = 0;
    if (done) return;
    done = 1;
    for (vt = 0; vt < LWP_NVT; vt++) {
        lwp_vt m, r;
        const int hm = lwp_read_vt(vt, &m), hr = lwp_vt_from_rom(vt, &r);
        if (!hm && !hr) none++;
        else if (hm && hr && lwp_vt_same(&m, &r)) same++;
        else {
            diff++;
            HLOG_W("LOCWPRESET: VT %d: Spieltabelle weicht von der eingebauten Tabelle ab (Speicher %d, eingebaut %d)", vt, hm, hr);
        }
    }
    HLOG_I("LOCWPRESET: Spieltabellen = eingebaute Tabelle: %d VT gleich, %d abweichend, %d ohne Listen", same, diff, none);
}

static void lwp_apply(void)
{
    u8 *blk = (u8 *)(uintptr_t)(LWP_BLOCK + LWP_OFF);
    int i, set = 0, bad = 0;
    lwp_rom_check();
    for (i = 0; i < s_n; i++) {
        lwp_vt v;
        uint16_t idx[6], t;
        char why[96];
        const lwp_entry *e = &s_e[i];
        if (!lwp_read_vt(e->vt, &v)) {
            bad++;
            HLOG_W("LOCWPRESET: VT %u TYPE %c: VT ohne Listen - Werks-Ausruestung bleibt", e->vt, 'A' + e->type);
            continue;
        }
        if (!lwp_build(e, &v, idx, &t, why, (int)sizeof why)) {
            bad++;
            HLOG_W("LOCWPRESET: VT %u TYPE %c: %s - Werks-Ausruestung bleibt", e->vt, 'A' + e->type, why);
            continue;
        }
        lwp_store(blk + e->vt * LWP_VT_BYTES, e->type, idx, t);
        set++;
    }
    HLOG_I("LOCWPRESET: neuer Pilot (Modus %u): %d Waffensaetze gesetzt, %d ungueltig (Werks-Ausruestung), CUSTOM unveraendert",
           (unsigned)*(const u8 *)(uintptr_t)LWP_MODE, set, bad);
}

/* W897 HANGAR 2b: VT-Farben fuer neue Piloten (loc_colors_rule.h). Werkswerte (-1) aus der Spieltabelle 0x2811D0
 * (35 VT x 4 Pattern x 0x84 B, im Spielspeicher), wie DEFAULT COLOR im Editor. */
#define LWP_FACCOL 0x2811D0u
static lcr_entry s_c[LCR_MAXE];
static int s_nc, s_con;

static void lwp_apply_colors(void)
{
    u8 *blk = (u8 *)(uintptr_t)LWP_BLOCK;
    int i, chg = 0;
    for (i = 0; i < s_nc; i++) chg += lcr_apply(blk, &s_c[i], (const u8 *)(uintptr_t)LWP_FACCOL);
    HLOG_I("LOCWPRESET: neuer Pilot (Modus %u): Farben %d VT/Pattern gesetzt (%d geaendert)",
           (unsigned)*(const u8 *)(uintptr_t)LWP_MODE, s_nc, chg);
}

/* ersetzt "call 0x127890" in FUN_0010E290 (0x10E2CC): Original, dann Tabellen (vor dem Speichern 0x10E2D9). */
static void __cdecl lwp_after_factory(u32 a, u32 b)
{
    ((lwp_colors_fn)(uintptr_t)LWP_COLORS_FN)(a, b);
    if (s_on && s_n > 0) lwp_apply();
    if (s_con && s_nc > 0) lwp_apply_colors();
}

static void lwp_load_colors(const char *path)
{
    wchar_t wp[MAX_PATH];
    FILE *f = NULL;
    char line[LCR_LINE];
    int ln = 0, err = 0;
    s_nc = 0;
    if (!path || !path[0] || !MultiByteToWideChar(CP_UTF8, 0, path, -1, wp, MAX_PATH) || _wfopen_s(&f, wp, L"rb") != 0 || !f) {
        HLOG_E("LOCWPRESET: Farbtabelle (loc_wpreset_colors_file) nicht lesbar - Werksfarben");
        return;
    }
    for (;;) {
        lcr_entry e;
        int r;
        const int g = lwp_read_line(f, line, (int)sizeof line);
        if (g == 0) break;
        ln++;
        r = g < 0 ? -1 : lcr_parse_line(line, &e);
        if (r < 0) {
            err++;
            HLOG_W("LOCWPRESET: Farbzeile %d ungueltig", ln);
            continue;
        }
        if (r > 0 && s_nc < LCR_MAXE) s_c[s_nc++] = e;
    }
    fclose(f);
    HLOG_I("LOCWPRESET: Farbtabelle %d Eintraege, %d Zeilen ungueltig", s_nc, err);
}

static void lwp_load(const char *path)
{
    wchar_t wp[MAX_PATH], dflt[MAX_PATH];
    FILE *f = NULL;
    char line[256];
    int ln = 0, err = 0;
    s_n = 0;
    if (!path || !path[0]) { /* Standard: Tabelle im Installationsordner (Launcher-Option, release.sh packt sie mit) */
        wchar_t *sl;
        DWORD n = GetModuleFileNameW(NULL, dflt, MAX_PATH);
        if (n == 0 || n >= MAX_PATH || !(sl = wcsrchr(dflt, L'\\'))) {
            HLOG_E("LOCWPRESET: Programmordner unbekannt - Neuanlage wie Original");
            return;
        }
        sl[1] = 0;
        if (wcscat_s(dflt, MAX_PATH, LOC_WPRESET_TABLE_REL_W) != 0) return;
        wcscpy_s(wp, MAX_PATH, dflt);
    } else if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wp, MAX_PATH)) {
        wp[0] = 0;
    }
    if (!wp[0] || _wfopen_s(&f, wp, L"rb") != 0 || !f) {
        HLOG_E("LOCWPRESET: Tabelle %s nicht lesbar - Neuanlage wie Original", (path && path[0]) ? "(loc_wpreset_file)" : "(" LOC_WPRESET_TABLE_REL ")");
        return;
    }
    for (;;) {
        lwp_entry e;
        int r;
        const int g = lwp_read_line(f, line, (int)sizeof line); /* W892: ueberlange Zeile = ungueltig, Rest verworfen */
        if (g == 0) break;
        ln++;
        r = g < 0 ? -1 : lwp_parse_line(line, &e);
        if (r < 0) { err++; HLOG_W("LOCWPRESET: Zeile %d ungueltig", ln); continue; }
        if (r == 0) continue;
        if (s_n < LWP_MAXE) s_e[s_n++] = e;
    }
    fclose(f);
    HLOG_I("LOCWPRESET: Tabelle %d Eintraege, %d Zeilen ungueltig", s_n, err);
}

int loc_wpreset_init(void)
{
    s_on = g_cfg.loc_wpreset != 0;
    if (s_on) lwp_load(g_cfg.loc_wpreset_file);
    s_con = g_cfg.loc_wpreset_colors != 0; /* W897 2b */
    if (s_con) lwp_load_colors(g_cfg.loc_wpreset_colors_file);
    return s_on || s_con;
}

void *loc_wpreset_hook(void) { return (void *)lwp_after_factory; }
