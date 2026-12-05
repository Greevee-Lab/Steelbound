/* loc_vis.c - W740 LOC-RASTER-GUARD: Leser der Sichtkarte von Line of Contact.
 *
 * Ursache (Absturzbericht 0.8.0, Host einer 6er-Lobby ~1 s nach Matchstart, av c0000005 lesend bei 0x46B5A): Die vier
 * Leser der Sichtkarte (FUN_00046840/FUN_00046A00/FUN_0003CEA0/FUN_0003D050, Render-Thread) lesen je Grobzelle um die
 * Mitte ein Byte der 256x256-Tabelle relativ zum Fensterursprung, geklemmt nur an den Kartengrenzen (Regeln und
 * Belege: loc_vis_rule.h, BERICHT_M2 "W740"). Liegen Mitte (Lesepuffer der Positionen) und Ursprung (Schreibpuffer,
 * je Tick vom Spiel-Thread) weit auseinander, liegt der Zugriff hinter der Tabelle: auf der Xbox liest das ein
 * beliebiges Byte im flachen RAM (Wirkung nur auf die Zeichenliste dieses Bildes), im Client liegt dahinter fremder
 * oder kein Speicher.
 *
 * Behebung: Zellen in der Tabelle bitgleich wie bisher. Zellen ausserhalb werden nicht gelesen und gelten als
 * unsichtbar (Byte 0) - die Sichtkarte deckt nur das 256er-Fenster ab, ausserhalb hat das Spiel in diesem Bild nichts
 * gezeichnet. Gleiche Flags wie "cmp byte 0, 0", danach laeuft das Spiel unveraendert weiter. Keine Ausnahme wird
 * unterdrueckt. Wirkung nur auf die Zeichenlisten des Render-Threads, nicht auf den Spielzustand. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "loc_vis.h"
#include "loc_vis_rule.h"
#include "hcfg.h"
#include "hlog.h"

typedef uint32_t u32;
typedef int32_t i32;

#define LV_PBITS 0x300D70u  /* Dauer-Lock der Sichtkarte */
#define LV_PITCH 0x300D6Cu
#define LV_RBUF 0x3071E0u   /* Lesepuffer der Positionen (Render) */
#define LV_WBUF 0x306A6Cu   /* Schreibpuffer (Spiel-Thread) */
#define LV_COLS 0x3069DCu
#define LV_ROWS 0x306C6Cu
#define LV_TICK 0x3070F4u   /* Ticks der Mission (FUN_0002F100) */
#define LV_FRAME 0x306A74u  /* Render-Auftraege */
#define LV_RJOB 0x306EECu   /* Render-Auftrag: 0 = Render-Thread frei */

static volatile LONG s_on = 1;   /* Schutz an (loc_vis_guard), im Selbsttest fuer die Vergleichslaeufe umgeschaltet */
static volatile LONG s_out[LOC_VIS_NSITES];
static volatile LONG s_quiet;    /* Selbsttest: zaehlen, nicht protokollieren */

typedef struct {
    u32 fn, pos, ox_va, oz_va, rad_va;
    int trunc16;     /* Mitte mit movsx auf 16 Bit gekuerzt */
    int rad_half;    /* Radius * 0.5 statt * 1e-4 */
    u32 ret_site;    /* Ruecksprung des Aufrufs (fuer die Logzeile, nur Doku) */
} lv_site_t;

static const lv_site_t k_site[LOC_VIS_NSITES] = {
    { 0x46840u, 0x307348u, 0x306BB4u, 0x3069B4u, 0x306918u, 0, 0, 0x48FC4u },
    { 0x46A00u, 0x308200u, 0x3070F0u, 0x306C3Cu, 0x306918u, 1, 0, 0x29457u },
    { 0x3CEA0u, 0x307348u, 0x306BB4u, 0x3069B4u, 0x3067C8u, 1, 1, 0x49093u },
    { 0x3D050u, 0x308200u, 0x3070F0u, 0x306C3Cu, 0x307040u, 1, 1, 0x4936Cu },
};

static u32 lv_rd(u32 va) { return *(volatile u32 *)(uintptr_t)va; }
static i32 lv_rdi(u32 va) { return *(volatile i32 *)(uintptr_t)va; }
static float lv_rdf(u32 va) { return *(volatile float *)(uintptr_t)va; }

/* Wie fld f32; fmul f32-Konstante; _ftol (Abschneiden): das Produkt zweier f32 ist in double exakt; steht die x87-
 * Genauigkeit des Threads auf 24 Bit, rundet fmul auf f32 (wie der Cast). */
static int lv_pc24(void)
{
    unsigned short cw;
    __asm fnstcw cw
    return ((cw >> 8) & 3u) == 0u;
}
static i32 lv_ftol(float v, float k)
{
    double p = (double)v * (double)k;
    if (lv_pc24()) p = (double)(float)p;
    if (!(p > -2147483648.0 && p < 2147483648.0)) return (i32)0x80000000;
    return (i32)p;
}

typedef struct {
    i32 cx, cz, r, ox, oz, fx, fz; /* Mitte (Grobzelle), Radius, Ursprung, Mitte in Feinzellen */
    u32 rb;
    loc_vis_win_t w;
} lv_view_t;

static void lv_view(int s, lv_view_t *v)
{
    const lv_site_t *k = &k_site[s];
    u32 rb = lv_rd(LV_RBUF) & 1u;
    float x = lv_rdf(k->pos + rb * 12u), z = lv_rdf(k->pos + rb * 12u + 8u), rad = lv_rdf(k->rad_va);
    v->rb = rb;
    v->r = k->rad_half ? lv_ftol(rad, 0.5f) : lv_ftol(rad, 1.0e-4f);
    v->cx = lv_ftol(x, 1.0e-4f);
    v->cz = lv_ftol(z, 1.0e-4f);
    if (k->trunc16) { v->cx = (int16_t)v->cx; v->cz = (int16_t)v->cz; }
    v->fx = lv_ftol(x, 2.0e-4f);
    v->fz = lv_ftol(z, 2.0e-4f);
    v->ox = lv_rdi(k->ox_va);
    v->oz = lv_rdi(k->oz_va);
    if (v->r < 0 || v->r > 512) v->r = v->r < 0 ? 0 : 512; /* nur Diagnose: Schleife begrenzen */
    loc_vis_window(v->cx, v->cz, v->r, lv_rdi(LV_COLS), lv_rdi(LV_ROWS), v->ox, v->oz, &v->w);
}

/* ================= Schutz (Stubs, aus dem Render-Thread) ================= */
#define LV_NOTE_MAX 24
static struct { int site; i32 ox, oz, fx, fz; } s_note[LV_NOTE_MAX];
static volatile LONG s_note_n, s_note_lock;

static void __cdecl lv_note(u32 caller, u32 lin, int site)
{
    lv_view_t v;
    LONG i, n;
    int fresh = 0;
    if (site < 0 || site >= LOC_VIS_NSITES) return;
    InterlockedIncrement(&s_out[site]);
    if (s_quiet || s_note_n >= LV_NOTE_MAX) return;
    lv_view(site, &v);
    while (InterlockedExchange(&s_note_lock, 1)) Sleep(0);
    n = s_note_n;
    for (i = 0; i < n; i++)
        if (s_note[i].site == site && s_note[i].ox == v.ox && s_note[i].oz == v.oz && s_note[i].fx == v.fx &&
            s_note[i].fz == v.fz) break;
    if (i == n && n < LV_NOTE_MAX) {
        s_note[n].site = site; s_note[n].ox = v.ox; s_note[n].oz = v.oz; s_note[n].fx = v.fx; s_note[n].fz = v.fz;
        s_note_n = n + 1;
        fresh = 1;
    }
    InterlockedExchange(&s_note_lock, 0);
    if (fresh)
        HLOG_W("LOCVIS: Sichtkarte 0x%X (Byte %d) von 0x%X: Zelle ausserhalb der Tabelle (lin %d) - nicht gelesen, "
               "unsichtbar wie ausserhalb des Fensters (W740) | Mitte %d,%d (Puffer %u) Ursprung %d,%d (Puffer %u) "
               "Abstand %d,%d, Radius %d, Zellen aussen %u/%u, Tick %u", k_site[site].fn, site, caller - 5u, (i32)lin,
               v.fx, v.fz, v.rb, v.ox, v.oz, lv_rd(LV_WBUF) & 1u, v.fx - v.ox, v.fz - v.oz, v.r, v.w.outside, v.w.cells,
               lv_rd(LV_TICK));
}

/* Je Lesestelle: Index (EAX bzw. EDX bei 0x46992) += EDI; liegt Zelle 0x8080 + Index nicht in der Tabelle, wird nicht
 * gelesen, die Flags entsprechen "cmp byte 0, 0" (der folgende je ueberspringt die Zelle). Basisregister wie im
 * Original danach = [0x300D70]. Ruecksprung der Funktion: [esp+0x24] (Rahmen 0x14 + 4 Register, alle vier gleich). */
__declspec(naked) void loc_vis_guard0(void)
{
    __asm {
        add edx, edi
        cmp dword ptr [s_on], 0
        je inside
        lea eax, [edx + 0x8080]
        cmp eax, 0x10000
        jae outside
    inside:
        mov eax, dword ptr ds:[0x300D70]
        cmp byte ptr [eax + edx*4 + 0x20200], 0
        push 0x469A1
        ret
    outside:
        pushad
        push 0
        push edx
        push dword ptr [esp + 0x28 + 0x24]
        call lv_note
        add esp, 12
        popad
        mov eax, dword ptr ds:[0x300D70]
        cmp eax, eax
        push 0x469A1
        ret
    }
}

__declspec(naked) void loc_vis_guard1(void)
{
    __asm {
        add eax, edi
        cmp dword ptr [s_on], 0
        je inside
        lea edx, [eax + 0x8080]
        cmp edx, 0x10000
        jae outside
    inside:
        mov edx, dword ptr ds:[0x300D70]
        cmp byte ptr [edx + eax*4 + 0x20201], 0
        push 0x46B62
        ret
    outside:
        pushad
        push 1
        push eax
        push dword ptr [esp + 0x28 + 0x24]
        call lv_note
        add esp, 12
        popad
        mov edx, dword ptr ds:[0x300D70]
        cmp edx, edx
        push 0x46B62
        ret
    }
}

__declspec(naked) void loc_vis_guard2(void)
{
    __asm {
        add eax, edi
        cmp dword ptr [s_on], 0
        je inside
        lea edx, [eax + 0x8080]
        cmp edx, 0x10000
        jae outside
    inside:
        mov edx, dword ptr ds:[0x300D70]
        cmp byte ptr [edx + eax*4 + 0x20202], 0
        push 0x3CFE5
        ret
    outside:
        pushad
        push 2
        push eax
        push dword ptr [esp + 0x28 + 0x24]
        call lv_note
        add esp, 12
        popad
        mov edx, dword ptr ds:[0x300D70]
        cmp edx, edx
        push 0x3CFE5
        ret
    }
}

__declspec(naked) void loc_vis_guard3(void)
{
    __asm {
        add eax, edi
        cmp dword ptr [s_on], 0
        je inside
        lea edx, [eax + 0x8080]
        cmp edx, 0x10000
        jae outside
    inside:
        mov edx, dword ptr ds:[0x300D70]
        cmp byte ptr [edx + eax*4 + 0x20203], 0
        push 0x3D195
        ret
    outside:
        pushad
        push 3
        push eax
        push dword ptr [esp + 0x28 + 0x24]
        call lv_note
        add esp, 12
        popad
        mov edx, dword ptr ds:[0x300D70]
        cmp edx, edx
        push 0x3D195
        ret
    }
}

uint32_t loc_vis_outside_count(int site)
{
    return site >= 0 && site < LOC_VIS_NSITES ? (uint32_t)s_out[site] : 0u;
}

void loc_vis_init(void)
{
    InterlockedExchange(&s_on, g_cfg.loc_vis_guard ? 1 : 0);
    if (!g_cfg.loc_vis_guard)
        HLOG_W("LOCVIS: Schutz der Sichtkarten-Leser AUS (loc_vis_guard=0, nur Labor/Gegenprobe)");
}

/* ================= DIAG: je Bild (Render-Thread) und je Tick (Spiel-Thread) ================= */
#define LV_DIAG_MAX 60
static volatile LONG s_dline;
static u32 s_df, s_df_out[LOC_VIS_NSITES], s_dmax[LOC_VIS_NSITES], s_dlast_tick, s_dmission_f;

static i32 lv_abs(i32 v) { return v < 0 ? -v : v; }
static i32 lv_cheb(const lv_view_t *v) { i32 a = lv_abs(v->fx - v->ox), b = lv_abs(v->fz - v->oz); return a > b ? a : b; }

static void lv_pos_txt(char *b, size_t n)
{
    _snprintf_s(b, n, _TRUNCATE, "A0 %d,%d A1 %d,%d B0 %d,%d B1 %d,%d", lv_ftol(lv_rdf(0x307348u), 2.0e-4f),
                lv_ftol(lv_rdf(0x307350u), 2.0e-4f), lv_ftol(lv_rdf(0x307354u), 2.0e-4f), lv_ftol(lv_rdf(0x30735Cu), 2.0e-4f),
                lv_ftol(lv_rdf(0x308200u), 2.0e-4f), lv_ftol(lv_rdf(0x308208u), 2.0e-4f), lv_ftol(lv_rdf(0x30820Cu), 2.0e-4f),
                lv_ftol(lv_rdf(0x308214u), 2.0e-4f));
}

/* Speicherlage um die Sichtkarte (was ein Zugriff davor/dahinter trifft): Bereiche von pBits - 2 MB bis + 2,25 MB. */
static void lv_mem_note(void)
{
    u32 tab = lv_rd(LV_PBITS), a = tab - 0x200000u, end = tab + 0x240000u;
    char ln[900] = "";
    int o = 0, n = 0;
    while (a < end && n < 14) {
        MEMORY_BASIC_INFORMATION mi;
        int r;
        memset(&mi, 0, sizeof mi);
        if (!VirtualQuery((LPCVOID)(uintptr_t)a, &mi, sizeof mi) || !mi.RegionSize) break;
        r = _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " [%+d KB %u KB %s%s]",
                        (int)((i32)((u32)(uintptr_t)mi.BaseAddress - tab) / 1024), (u32)(mi.RegionSize / 1024u),
                        mi.State == MEM_COMMIT ? "belegt" : mi.State == MEM_RESERVE ? "reserviert" : "frei",
                        mi.State == MEM_COMMIT ? (mi.Type == MEM_PRIVATE ? "/privat" : mi.Type == MEM_MAPPED ? "/abgebildet" : "/abbild") : "");
        if (r < 0) break;
        o += r;
        n++;
        a = (u32)(uintptr_t)mi.BaseAddress + (u32)mi.RegionSize;
    }
    HLOG_I("LOCVIS-DIAG: Sichtkarte pBits 0x%08X Pitch %u, Speicher ab -2 MB:%s", tab, lv_rd(LV_PITCH), ln);
}

static void __cdecl lv_frame_diag(void)
{
    lv_view_t v[LOC_VIS_NSITES];
    int s, any_out = 0, jump = 0, first;
    u32 tick;
    if (!g_cfg.loc_vis_diag) return;
    __try {
        if (!lv_rd(LV_PBITS) || lv_rdi(LV_COLS) <= 0 || lv_rdi(LV_ROWS) <= 0) return;
        tick = lv_rd(LV_TICK);
        if (tick < s_dlast_tick || !s_df) s_dmission_f = 0;
        s_dlast_tick = tick;
        first = s_dmission_f++ < 3u;
        s_df++;
        if (s_df == 1u) lv_mem_note();
        if (g_cfg.loc_vis_diag >= 3 && s_dmission_f <= 600u) Sleep(100); /* TEST: Bild 100 ms spaeter lesen (Rennen weiten) */
        for (s = 0; s < LOC_VIS_NSITES; s++) {
            i32 d;
            lv_view(s, &v[s]);
            d = lv_cheb(&v[s]);
            if ((u32)d > s_dmax[s]) s_dmax[s] = (u32)d;
            if (v[s].w.outside) { any_out = 1; s_df_out[s]++; }
            if (d > 16) jump = 1;
        }
        { /* gleiche Lage wie zuletzt protokolliert: nicht wiederholen (Zeilen fuer neue Lagen aufheben) */
            static u32 last_sig[2]; /* zwei: die Puffer wechseln je Tick (A,B,A,B) */
            u32 sig = 2166136261u;
            for (s = 0; s < LOC_VIS_NSITES; s++) {
                sig = (sig ^ (u32)v[s].fx) * 16777619u; sig = (sig ^ (u32)v[s].fz) * 16777619u;
                sig = (sig ^ (u32)v[s].ox) * 16777619u; sig = (sig ^ (u32)v[s].oz) * 16777619u;
                sig = (sig ^ v[s].w.outside) * 16777619u;
            }
            if ((sig == last_sig[0] || sig == last_sig[1]) && !first) any_out = jump = 0;
            if (sig != last_sig[0]) { last_sig[1] = last_sig[0]; last_sig[0] = sig; }
        }
        if ((any_out || jump || first) && InterlockedIncrement(&s_dline) <= LV_DIAG_MAX) {
            char pos[160];
            lv_pos_txt(pos, sizeof pos);
            HLOG_I("LOCVIS-DIAG: Bild %u Tick %u Auftrag %u Puffer r=%u w=%u | %s%s | Mitte/Ursprung/Radius/lin/aussen: "
                   "B0 %d,%d/%d,%d/%d/%d..%d/%u B1 %d,%d/%d,%d/%d/%d..%d/%u B2 r%d %d..%d/%u B3 r%d %d..%d/%u | %s",
                   lv_rd(LV_FRAME), tick, lv_rd(LV_RJOB), lv_rd(LV_RBUF), lv_rd(LV_WBUF),
                   any_out ? "AUSSERHALB" : jump ? "Sprung" : "Start", first && (any_out || jump) ? "+Start" : "",
                   v[0].fx, v[0].fz, v[0].ox, v[0].oz, v[0].r, v[0].w.lin_lo, v[0].w.lin_hi, v[0].w.outside,
                   v[1].fx, v[1].fz, v[1].ox, v[1].oz, v[1].r, v[1].w.lin_lo, v[1].w.lin_hi, v[1].w.outside,
                   v[2].r, v[2].w.lin_lo, v[2].w.lin_hi, v[2].w.outside, v[3].r, v[3].w.lin_lo, v[3].w.lin_hi,
                   v[3].w.outside, pos);
        }
        if ((s_df % 300u) == 0u)
            HLOG_I("LOCVIS-DIAG: Stand Bilder=%u, max Abstand Mitte-Ursprung (Feinzellen) B0..B3=%u,%u,%u,%u, Bilder mit "
                   "Zellen aussen=%u,%u,%u,%u, Zugriffe aussen (Schutz)=%u,%u,%u,%u, Karte %dx%d", s_df, s_dmax[0],
                   s_dmax[1], s_dmax[2], s_dmax[3], s_df_out[0], s_df_out[1], s_df_out[2], s_df_out[3], (u32)s_out[0],
                   (u32)s_out[1], (u32)s_out[2], (u32)s_out[3], lv_rdi(LV_COLS), lv_rdi(LV_ROWS));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

/* Eintritt FUN_00048F40 (ersetzt xor eax,eax; mov [0x306FF4],eax - 7 Byte). */
__declspec(naked) void loc_vis_frame_hook(void)
{
    __asm {
        pushad
        pushfd
        call lv_frame_diag
        popfd
        popad
        xor eax, eax
        mov dword ptr ds:[0x306FF4], eax
        push 0x48F47
        ret
    }
}

static void lv_selftest_run(void);
static i32 s_tox[2], s_toz[2];
static u32 s_tticks, s_tlast;
static int s_tinit;

static void __cdecl lv_tick_diag(void)
{
    int p;
    u32 tick;
    if (!g_cfg.loc_vis_diag) return;
    __try {
        tick = lv_rd(LV_TICK);
        if (tick < s_tlast || !s_tinit) { s_tticks = 0; s_tinit = 1; s_tox[0] = lv_rdi(0x306BB4u); s_toz[0] = lv_rdi(0x3069B4u);
                                          s_tox[1] = lv_rdi(0x3070F0u); s_toz[1] = lv_rdi(0x306C3Cu); }
        s_tlast = tick;
        s_tticks++;
        for (p = 0; p < 2; p++) {
            static i32 s_tox2[2], s_toz2[2]; /* vorletzter Tick: die Puffer wechseln je Tick */
            i32 ox = lv_rdi(p ? 0x3070F0u : 0x306BB4u), oz = lv_rdi(p ? 0x306C3Cu : 0x3069B4u);
            i32 d = lv_abs(ox - s_tox[p]) > lv_abs(oz - s_toz[p]) ? lv_abs(ox - s_tox[p]) : lv_abs(oz - s_toz[p]);
            i32 d2 = lv_abs(ox - s_tox2[p]) > lv_abs(oz - s_toz2[p]) ? lv_abs(ox - s_tox2[p]) : lv_abs(oz - s_toz2[p]);
            s_tox2[p] = s_tox[p];
            s_toz2[p] = s_toz[p];
            if (d > 16 && (d2 > 16 || s_tticks < 3u) && InterlockedIncrement(&s_dline) <= LV_DIAG_MAX) {
                char pos[160];
                lv_pos_txt(pos, sizeof pos);
                HLOG_I("LOCVIS-DIAG: Tick %u Ursprung %s springt %d,%d -> %d,%d (%d Feinzellen), Puffer r=%u w=%u, "
                       "Auftrag %u | %s", tick, p ? "B" : "A", s_tox[p], s_toz[p], ox, oz, d, lv_rd(LV_RBUF),
                       lv_rd(LV_WBUF), lv_rd(LV_RJOB), pos);
            }
            s_tox[p] = ox;
            s_toz[p] = oz;
        }
        /* 1 s nach Missionsbeginn (Position B noch nicht gesetzt, Lage wie beim Absturz ~1 s nach dem Start) */
        if (g_cfg.loc_vis_diag == 2 && s_tticks >= 20u && lv_rd(LV_RJOB) == 0u) lv_selftest_run();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

/* Aufruf FUN_00045AC0 @0x2F210 (Spiel-Thread, setzt die Fensterursprung), danach Diagnose; weiter bei 0x2F215. */
__declspec(naked) void loc_vis_tick_hook(void)
{
    __asm {
        mov eax, 0x45AC0
        call eax
        pushad
        pushfd
        call lv_tick_diag
        popfd
        popad
        push 0x2F215
        ret
    }
}

/* ================= DIAG: Selbsttest der Rasterregel im Spiel (loc_vis_diag=2) =================
 * Spiel-Thread nach FUN_00045AC0, Render-Thread frei ([0x306EEC] == 0: er startet erst mit dem naechsten Auftrag
 * dieses Threads). Ruft die vier Leser mit verschobenem Fensterursprung auf: (A) mit Schutz auf einer Kopie der
 * Sichtkarte zwischen nicht belegten Seiten (jeder Zugriff hinter die Tabelle waere eine Ausnahme), (B) ohne Schutz
 * auf einer grossen, ausserhalb genullten Kopie (= "ausserhalb unsichtbar") bzw. bei sehr weiten Verschiebungen mit
 * Schutz auf einer leeren Karte (= keine Zelle sichtbar). A und B muessen dieselben Zeichenlisten liefern, die
 * Zahl der abgefangenen Zugriffe muss dem Modell loc_vis_window entsprechen. Ursprung, Kartenzeiger, Listen und
 * Zaehler werden danach wiederhergestellt (der Render-Thread setzt die Listen ohnehin je Bild in FUN_00048F40 neu). */
typedef void(__cdecl *lv_fn_t)(void);
#define LV_PAD 0x800000u
static const u32 k_cnt[6] = { 0x2FF4C4u, 0x300E1Cu, 0x300E58u, 0x300DCCu, 0x2FF990u, 0x2FDFE4u };
static const u32 k_arr[6] = { 0x3025D0u, 0x2FFA50u, 0x30253Cu, 0x2FF4D8u, 0x2FE010u, 0x3011F0u };
static const u32 k_cap[6] = { 0x4B0u, 0x4B0u, 10u, 10u, 0x4B0u, 0x4B0u };

typedef struct {
    u32 cnt[6];
    u32 arr[6][0x4B0];
} lv_lists_t;

static lv_lists_t s_save, s_ra, s_rb;

static void lv_lists_get(lv_lists_t *l)
{
    int i;
    memset(l, 0, sizeof *l);
    for (i = 0; i < 6; i++) {
        u32 c = lv_rd(k_cnt[i]);
        l->cnt[i] = c;
        if (c > k_cap[i]) c = k_cap[i];
        memcpy(l->arr[i], (const void *)(uintptr_t)k_arr[i], c * 4u);
    }
}

static void lv_lists_save(lv_lists_t *l)
{
    int i;
    for (i = 0; i < 6; i++) {
        l->cnt[i] = lv_rd(k_cnt[i]);
        memcpy(l->arr[i], (const void *)(uintptr_t)k_arr[i], k_cap[i] * 4u);
    }
}

static void lv_lists_restore(const lv_lists_t *l)
{
    int i;
    for (i = 0; i < 6; i++) {
        *(volatile u32 *)(uintptr_t)k_cnt[i] = l->cnt[i];
        memcpy((void *)(uintptr_t)k_arr[i], l->arr[i], k_cap[i] * 4u);
    }
}

static DWORD s_xcode;
static u32 s_xeip, s_xaddr;
static int lv_xfilter(EXCEPTION_POINTERS *ep)
{
    s_xcode = ep->ExceptionRecord->ExceptionCode;
    s_xeip = (u32)ep->ContextRecord->Eip;
    s_xaddr = ep->ExceptionRecord->NumberParameters >= 2 ? (u32)ep->ExceptionRecord->ExceptionInformation[1] : 0u;
    return EXCEPTION_EXECUTE_HANDLER;
}

/* Ein Lauf: Leser s mit Kartenzeiger tab, Schutz an/aus; Ergebnis Listen + abgefangene Zugriffe. 0 = Ausnahme. */
static int lv_run(int s, u32 tab, int guard, lv_lists_t *res, u32 *outside)
{
    int i;
    u32 o0;
    InterlockedExchange(&s_on, guard);
    *(volatile u32 *)(uintptr_t)LV_PBITS = tab;
    for (i = 0; i < 6; i++) *(volatile u32 *)(uintptr_t)k_cnt[i] = 0;
    o0 = (u32)s_out[s];
    s_xcode = 0;
    __try {
        ((lv_fn_t)(uintptr_t)k_site[s].fn)();
    } __except (lv_xfilter(GetExceptionInformation())) {
        return 0;
    }
    *outside = (u32)s_out[s] - o0;
    lv_lists_get(res);
    return 1;
}

static void lv_selftest_run(void)
{
    static int done;
    static const i32 k_sh[][2] = { { 0, 0 }, { 40, 0 }, { 0, -40 }, { 90, 90 }, { -128, 0 }, { 0, 200 }, { 127, -127 },
                                   { 700, -300 }, { -3000, 2500 }, { 20000, 0 } };
    static const i32 k_far[][2] = { { 0x7FFFFFFF, 0 }, { 0, (i32)0x80000000 }, { 0x01000000, 0x01000000 },
                                    { (i32)0xC0000000, 0x40000000 } };
    u32 real, pitch, saved_o[4];
    uint8_t *tight = NULL, *big = NULL, *zero = NULL;
    int pass = 0, total = 0, s = 0, k = 0, cut = 0, mixed = 0, nofix = !g_cfg.loc_vis_guard;
    u32 out_tot = 0, cells_out = 0;
    char fails[200] = "";
#define LV_CHECK(c, name)                                                                                    \
    do {                                                                                                     \
        total++;                                                                                             \
        if (c) pass++;                                                                                       \
        else if (strlen(fails) + 16 < sizeof fails) {                                                         \
            char t_[24]; _snprintf_s(t_, sizeof t_, _TRUNCATE, " %s/B%d/%d", name, s, k);                       \
            strcat_s(fails, sizeof fails, t_); }                                                              \
    } while (0)
    if (done) return;
    done = 1;
    real = lv_rd(LV_PBITS);
    pitch = lv_rd(LV_PITCH);
    if (!real || pitch != 1024u || lv_rdi(LV_COLS) <= 0 || lv_rdi(LV_ROWS) <= 0 || lv_rdi(LV_COLS) > 4096 ||
        lv_rdi(LV_ROWS) > 4096) {
        HLOG_W("LOCVIS-SELFTEST: Sichtkarte nicht bereit (pBits 0x%X, Pitch %u, Karte %dx%d) - entfaellt", real, pitch,
               lv_rdi(LV_COLS), lv_rdi(LV_ROWS));
        return;
    }
    /* Kopie zwischen nicht belegten Seiten (je 64 KB davor/dahinter reserviert, nicht angelegt) */
    tight = (uint8_t *)VirtualAlloc(NULL, 0x60000u, MEM_RESERVE, PAGE_NOACCESS);
    if (tight && !VirtualAlloc(tight + 0x10000u, 0x40000u, MEM_COMMIT, PAGE_READWRITE)) { VirtualFree(tight, 0, MEM_RELEASE); tight = NULL; }
    big = (uint8_t *)VirtualAlloc(NULL, 0x40000u + 2u * LV_PAD, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    zero = (uint8_t *)VirtualAlloc(NULL, 0x40000u, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!tight || !big || !zero) {
        HLOG_E("LOCVIS-SELFTEST: FEHLER - kein Speicher fuer die Kopien");
        if (tight) VirtualFree(tight, 0, MEM_RELEASE);
        if (big) VirtualFree(big, 0, MEM_RELEASE);
        if (zero) VirtualFree(zero, 0, MEM_RELEASE);
        return;
    }
    memcpy(tight + 0x10000u, (const void *)(uintptr_t)real, 0x40000u);
    memcpy(big + LV_PAD, (const void *)(uintptr_t)real, 0x40000u);
    lv_lists_save(&s_save);
    saved_o[0] = lv_rd(0x306BB4u); saved_o[1] = lv_rd(0x3069B4u); saved_o[2] = lv_rd(0x3070F0u); saved_o[3] = lv_rd(0x306C3Cu);
    InterlockedExchange(&s_quiet, 1);
    for (s = 0; s < LOC_VIS_NSITES && !nofix; s++) { /* ohne Schutz (Originalcode) nur die Gegenprobe unten */
        const lv_site_t *ks = &k_site[s];
        i32 ox0 = lv_rdi(ks->ox_va), oz0 = lv_rdi(ks->oz_va);
        int nsh = (int)(sizeof k_sh / sizeof k_sh[0]), nfar = (int)(sizeof k_far / sizeof k_far[0]);
        for (k = 0; k < nsh + nfar; k++) {
            lv_view_t v;
            u32 oa = 0, ob = 0, oc = 0;
            int wide = k >= nsh, inbig;
            i32 ox = wide ? k_far[k - nsh][0] : ox0 + k_sh[k][0], oz = wide ? k_far[k - nsh][1] : oz0 + k_sh[k][1];
            *(volatile i32 *)(uintptr_t)ks->ox_va = ox;
            *(volatile i32 *)(uintptr_t)ks->oz_va = oz;
            lv_view(s, &v);
            cells_out += v.w.outside;
            /* A: mit Schutz, Kopie zwischen nicht belegten Seiten */
            if (!lv_run(s, (u32)(uintptr_t)(tight + 0x10000u), 1, &s_ra, &oa)) {
                LV_CHECK(0, "ausnahme");
                HLOG_E("LOCVIS-SELFTEST: Ausnahme 0x%lX bei 0x%X (Ziel 0x%X) im Leser 0x%X mit Schutz, Ursprung %d,%d",
                       s_xcode, s_xeip, s_xaddr, ks->fn, ox, oz);
                continue;
            }
            out_tot += oa;
            LV_CHECK(oa == v.w.outside, "modell");
            /* B: Vergleich ohne Schutz auf grosser, aussen genullter Kopie (alle Zugriffe darin) bzw. - wenn alle
             *    Zellen weit ausserhalb liegen - mit Schutz auf einer leeren Karte (keine Zelle sichtbar) */
            inbig = v.w.lin_lo >= -(i32)(LV_PAD / 4u) - (i32)LOC_VIS_CENTER + 1 &&
                    v.w.lin_hi < (i32)(LOC_VIS_CELLS - LOC_VIS_CENTER) + (i32)(LV_PAD / 4u) - 1;
            if (inbig) {
                if (!lv_run(s, (u32)(uintptr_t)(big + LV_PAD), 0, &s_rb, &ob)) { LV_CHECK(0, "ausnahme-b"); continue; }
                LV_CHECK(ob == 0u, "ohne-schutz-zaehlt");
            } else if (v.w.outside == v.w.cells) {
                cut++;
                if (!lv_run(s, (u32)(uintptr_t)zero, 1, &s_rb, &ob)) { LV_CHECK(0, "ausnahme-0"); continue; }
            } else {
                mixed++; /* teils in der Tabelle, teils weit dahinter (Ueberlauf): nur Ausnahme und Modell geprueft */
                continue;
            }
            LV_CHECK(memcmp(&s_ra, &s_rb, sizeof s_ra) == 0, "listen");
            if (k == 0) { /* unverschoben: echte Karte mit Schutz = Kopie */
                if (!lv_run(s, real, 1, &s_rb, &oc)) { LV_CHECK(0, "ausnahme-echt"); continue; }
                LV_CHECK(memcmp(&s_ra, &s_rb, sizeof s_ra) == 0 && oc == oa, "echt");
            }
        }
        *(volatile i32 *)(uintptr_t)ks->ox_va = ox0;
        *(volatile i32 *)(uintptr_t)ks->oz_va = oz0;
    }
    if (nofix) { /* Gegenprobe (loc_vis_guard=0, Originalcode ohne Patch): ueber die Tabelle hinaus -> Ausnahme wie im
                  * Absturzbericht (Spielcode 0x46B5A, der VEH schreibt den Bericht wie beim Spieler) */
        u32 ob = 0;
        lv_view_t v;
        int as_game;
        lv_view(1, &v);
        as_game = v.w.outside > 0u; /* Lage des Spiels liest schon hinter die Tabelle: unveraendert nachstellen */
        /* sonst Ursprung 128 Feinzeilen tiefer: der erste Zugriff hinter der Tabelle liegt direkt dahinter */
        if (!as_game) *(volatile i32 *)(uintptr_t)0x306C3Cu = (i32)saved_o[3] - 128;
        if (lv_run(1, (u32)(uintptr_t)(tight + 0x10000u), 0, &s_rb, &ob))
            HLOG_W("LOCVIS-SELFTEST: Gegenprobe ohne Schutz: keine Ausnahme (unerwartet)");
        else
            HLOG_W("LOCVIS-SELFTEST: Gegenprobe ohne Schutz (%s: Mitte %d,%d Ursprung %d,%d Radius %d, Zellen aussen %u/%u): "
                   "Ausnahme 0x%lX bei 0x%X (Ziel 0x%X = Kopie + 0x%X, Tabelle 0x40000)", as_game ? "Lage des Spiels" :
                   "Ursprung -128", v.fx, v.fz, v.ox, v.oz, v.r, v.w.outside, v.w.cells, s_xcode, s_xeip, s_xaddr,
                   s_xaddr - (u32)(uintptr_t)(tight + 0x10000u));
    }
    *(volatile u32 *)(uintptr_t)0x306BB4u = saved_o[0]; *(volatile u32 *)(uintptr_t)0x3069B4u = saved_o[1];
    *(volatile u32 *)(uintptr_t)0x3070F0u = saved_o[2]; *(volatile u32 *)(uintptr_t)0x306C3Cu = saved_o[3];
    *(volatile u32 *)(uintptr_t)LV_PBITS = real;
    lv_lists_restore(&s_save);
    InterlockedExchange(&s_on, g_cfg.loc_vis_guard ? 1 : 0);
    InterlockedExchange(&s_quiet, 0);
    VirtualFree(tight, 0, MEM_RELEASE);
    VirtualFree(big, 0, MEM_RELEASE);
    VirtualFree(zero, 0, MEM_RELEASE);
    if (nofix)
        ; /* nur Gegenprobe (Zeile oben) */
    else if (pass == total)
        HLOG_I("LOCVIS-SELFTEST: ok (%d/%d) Karte %dx%d, Radien %d/%d/%d, Zellen aussen (Modell) %u = abgefangen %u, "
               "weit aussen %d, gemischt %d, Tick %u", pass, total, lv_rdi(LV_COLS), lv_rdi(LV_ROWS),
               lv_ftol(lv_rdf(0x306918u), 1.0e-4f), lv_ftol(lv_rdf(0x3067C8u), 0.5f), lv_ftol(lv_rdf(0x307040u), 0.5f),
               cells_out, out_tot, cut, mixed, lv_rd(LV_TICK));
    else
        HLOG_E("LOCVIS-SELFTEST: FEHLER (%d/%d):%s", pass, total, fails);
#undef LV_CHECK
}
