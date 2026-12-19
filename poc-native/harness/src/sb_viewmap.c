/* sb_viewmap.c - W614 VIEW-150: Sicht-Zellenkarte ueber 63 Zellen (Sichtweite > 130 % in Steel Battalion).
 * Quelltext ASCII. Rechnung sb_view_calc.h (sbv_map_shift), Befund BERICHT_M2 "W614".
 *
 * Befund (EU-XBE, B): Das Spiel rastert je Bild die Sicht-Zellenkarte (128 x 128, LIN_X8R8G8B8, FUN_00030190) mit
 * fuenf Faechern in Pixelkoordinaten um die Mitte 64/64 = Kamera-Zelle. Die Leser (Gelaende FUN_00025E20/26540/
 * 26C60/27330, Objekte FUN_00021EB0/22090/22230) rechnen Welt-Zelle -> Pixel als 64 + Zelle - Mitte, die Mitte steht
 * in [0x35206C]/[0x356D50] (einziger Schreiber FUN_00037290 @0x42681/0x42690 = ftol(Kamera x/z * 0,2)). Ausser fuer
 * diese Abbildung und die Grenzen der Schleifen (Mitte +-64, Objekte |d| <= 62) benutzt kein Leser die Mitte.
 *
 * Verfahren: Die Faecher liegen fast ganz vor der Kamera. Ueber 130 % wird die Mitte um einen ganzzahligen Versatz
 * (dx, dy) in Blickrichtung gelegt und alle Ecken der Karten-Draws um denselben Versatz zurueckgeschoben. Die
 * Abbildung Welt-Zelle -> Karte bleibt fuer jede Zelle in einem Fach gleich (nur verschoben), also sehen die Leser
 * genau dieselbe Auswahl wie mit einer unbegrenzten Karte. Die Leser selbst bleiben unveraendert.
 *  - Mitte: Die beiden Speicherbefehle in FUN_00037290 (mov [abs], eax, je 5 Byte) werden beim ersten Bedarf durch
 *    call stub ersetzt; der Stub merkt sich den Spielwert (Basis) und schreibt Basis + Versatz (Versatz 0 = wie das
 *    Original, Flags und eax bleiben). Eingriff nur auf dem Spiel-Thread, waehrend er im Karten-Setup steht.
 *  - Versatz je Kartensitzung (SetRenderTarget auf die Karte, Spiel-Thread, vor den Faechern): aus Gierungen,
 *    Faecherwinkeln und Radien (sbv_map_shift), danach Mitte = Basis + Versatz neu geschrieben.
 *  - Ecken: render_im.c verschiebt die Positionen der IM-Draws in der Kartensitzung (CPU-Raster und GPU gleich).
 * Bis 130 % und im Standard: kein Eingriff (Versatz 0, Befehle nur nach erstem Bedarf ersetzt).
 * W638 US-PARITY: alle Adressen sind EU-Adressen und laufen ueber SBA() (US: Befehle per Tabelle 0x42511/0x42520,
 * Daten +0x740); die erwarteten Befehlsbytes (mov [abs], eax) werden aus den umgerechneten Zieladressen gebaut. */
#include "render_int.h"
#include "sb_profile.h" /* g_sba_loc, SBA() */
#include "sb_view.h"
#include "sb_view_calc.h"
#include <string.h>
#include <math.h>

unsigned rtt_cur_surf(void); /* render_rtt.c */

#define VM_ST_X 0x42681u     /* mov [0x35206C], eax */
#define VM_ST_Y 0x42690u     /* mov [0x356D50], eax */
#define VM_CX 0x35206Cu
#define VM_CY 0x356D50u
#define VM_SURF 0x351578u    /* Oberflaeche der Karte (FUN_0002D320) */
#define VM_MODE 0x346FB0u    /* word: 0x80 = feste Flaeche statt Faechern */

static volatile LONG g_vm_want;          /* Render-Thread: Versatz erwuenscht (Regler > 130 %, Mission) */
static int g_vm_state;                   /* 0 = nicht versucht, 1 = eingebaut, -1 = nicht moeglich */
static volatile LONG g_vm_base[2];       /* Spielwert der Mitte (vom Stub) */
static volatile LONG g_vm_shift[2];      /* aktueller Versatz (vom Stub addiert) */
static int g_vm_imdx, g_vm_imdy;         /* Versatz der laufenden Kartensitzung fuer die Ecken */
static unsigned g_vm_surf;               /* Karten-Oberflaeche der laufenden Sitzung */
static unsigned char *g_vm_stub;
/* W882 REPLAY-KAMERA: Karte aus der freien Kamera (sb_viewmap_freecam). Mitte = Zelle der freien Kamera (ueber den
 * Stub, Ecken unverschoben), Faecher um (Gier frei - Gier Spiel [0x356FAC]) gedreht und auf das eigene Sichtfeld
 * aufgeweitet (sb_viewmap_freecam_xform, vor CPU- und GPU-Raster). Die Karte ist reine Darstellungs-Hilfsgroesse. */
static volatile LONG g_vm_fc, g_vm_fc_cell[2];
static volatile float g_vm_fc_yaw, g_vm_fc_hh;
static int g_vm_fc_sess;
static float g_vm_fc_gyaw, g_vm_fc_k;
static unsigned g_vm_fc_n;
/* DIAG: Sitzungen mit Versatz, passt nicht, groesster Versatz */
static unsigned g_vm_n, g_vm_nofit, g_vm_maxd, g_vm_last_log;

int sb_viewmap_available(void)
{
    return !g_sba_loc && g_vm_state >= 0;
}

void sb_viewmap_want(int on)
{
    InterlockedExchange(&g_vm_want, on ? 1 : 0);
}

static int vm_rdu(unsigned a, unsigned *v)
{
    int ok = 0;
    __try { *v = *(volatile unsigned *)(uintptr_t)a; ok = 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; }
    return ok;
}

static float vm_rdf(unsigned a)
{
    unsigned u = 0;
    float f = 0.0f;
    if (vm_rdu(a, &u)) { memcpy(&f, &u, 4); }
    return f;
}

static void vm_wr(unsigned a, LONG v)
{
    __try { *(volatile LONG *)(uintptr_t)a = v; }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

/* Stub: pushfd; mov [base], eax; add eax, [shift]; mov [ziel], eax; sub eax, [shift]; popfd; ret */
static unsigned char *vm_stub_emit(unsigned char *p, volatile LONG *base, volatile LONG *shift, unsigned ziel)
{
    unsigned b = (unsigned)(uintptr_t)base, s = (unsigned)(uintptr_t)shift;
    *p++ = 0x9C;
    *p++ = 0xA3; memcpy(p, &b, 4); p += 4;
    *p++ = 0x03; *p++ = 0x05; memcpy(p, &s, 4); p += 4;
    *p++ = 0xA3; memcpy(p, &ziel, 4); p += 4;
    *p++ = 0x2B; *p++ = 0x05; memcpy(p, &s, 4); p += 4;
    *p++ = 0x9D;
    *p++ = 0xC3;
    return p;
}

static int vm_install(void)
{
    /* erwartete Befehle: mov [Mitte X/Y], eax (A3 + Zieladresse der geladenen Fassung) */
    const unsigned ax = SBA(VM_CX), ay = SBA(VM_CY), sx = SBA(VM_ST_X), sy_va = SBA(VM_ST_Y);
    unsigned char kx[5] = { 0xA3 }, ky[5] = { 0xA3 };
    unsigned char *px = (unsigned char *)(uintptr_t)sx, *py = (unsigned char *)(uintptr_t)sy_va, *sy;
    unsigned cx = 0, cy = 0;
    DWORD old = 0;
    int ok = 0;
    memcpy(kx + 1, &ax, 4);
    memcpy(ky + 1, &ay, 4);
    __try { ok = memcmp(px, kx, 5) == 0 && memcmp(py, ky, 5) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; }
    if (!ok || !vm_rdu(ax, &cx) || !vm_rdu(ay, &cy)) {
        HLOG_W("VIEWMAP: Befehle an 0x%X/0x%X nicht wie erwartet (%s) - Sichtweite bleibt bei %d %%", sx, sy_va,
               sb_profile_name(), SBV_EXT_FROM);
        return 0;
    }
    g_vm_stub = (unsigned char *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_vm_stub) { return 0; }
    sy = vm_stub_emit(g_vm_stub, &g_vm_base[0], &g_vm_shift[0], ax);
    vm_stub_emit(sy, &g_vm_base[1], &g_vm_shift[1], ay);
    if (!VirtualProtect(g_vm_stub, 4096, PAGE_EXECUTE_READ, &old)) { return 0; }
    FlushInstructionCache(GetCurrentProcess(), g_vm_stub, 64);
    g_vm_base[0] = (LONG)cx; g_vm_base[1] = (LONG)cy;
    g_vm_shift[0] = g_vm_shift[1] = 0;
    {
        unsigned char *pp[2] = { px, py }, *tt[2] = { g_vm_stub, sy };
        int i;
        for (i = 0; i < 2; i++) {
            intptr_t rel = tt[i] - (pp[i] + 5);
            if (!VirtualProtect(pp[i], 5, PAGE_EXECUTE_READWRITE, &old)) { return 0; }
            pp[i][0] = 0xE8;
            memcpy(pp[i] + 1, &rel, 4);
            VirtualProtect(pp[i], 5, old, &old);
            FlushInstructionCache(GetCurrentProcess(), pp[i], 5);
        }
    }
    HLOG_I("VIEWMAP: Kartenmitte ueber Stub (0x%X/0x%X, %s), Sichtweite ueber %d %% mit Kartenversatz", sx, sy_va,
           sb_profile_name(), SBV_EXT_FROM);
    return 1;
}

static void vm_set_shift(int dx, int dy)
{
    g_vm_shift[0] = dx; g_vm_shift[1] = dy;
    vm_wr(SBA(VM_CX), g_vm_base[0] + dx);
    vm_wr(SBA(VM_CY), g_vm_base[1] + dy);
}

void sb_viewmap_session(unsigned surf)
{
    unsigned ms = 0, mode = 0;
    int want, dx = 0, dy = 0;
    g_vm_imdx = g_vm_imdy = 0;
    g_vm_surf = 0;
    g_vm_fc_sess = 0;
    if (g_sba_loc || g_vm_state < 0 || !surf) { return; }
    want = g_vm_want ? 1 : 0;
    if (!want && !g_vm_fc && g_vm_state == 0) { return; } /* Standard: keine Zugriffe */
    if (!vm_rdu(SBA(VM_SURF), &ms) || ms != surf) { return; }
    if (g_vm_state == 0) {
        g_vm_state = vm_install() ? 1 : -1;
        if (g_vm_state < 0) { return; }
    }
    if (g_vm_fc) { /* W882: freie Replay-Kamera - Mitte auf ihre Zelle, Faecher werden gedreht statt verschoben */
        float h = vm_rdf(SBA(0x346F34u)), k;
        dx = (int)(g_vm_fc_cell[0] - g_vm_base[0]);
        dy = (int)(g_vm_fc_cell[1] - g_vm_base[1]);
        g_vm_fc_gyaw = vm_rdf(SBA(0x356FACu));
        k = (h > 0.05f && h < 1.6f) ? g_vm_fc_hh / h : 1.0f;
        g_vm_fc_k = k < 1.0f ? 1.0f : (k > 3.0f ? 3.0f : k);
        if (dx != g_vm_shift[0] || dy != g_vm_shift[1] || dx || dy) { vm_set_shift(dx, dy); }
        g_vm_surf = surf;
        g_vm_fc_sess = 1;
        if ((g_vm_fc_n++ % 600u) == 0u)
            HLOG_I("VIEWMAP: freie Kamera f=%u Mitte %ld/%ld (Basis %ld/%ld), Drehung %.3f rad, Aufweitung %.2f", g_present_no,
                   g_vm_fc_cell[0], g_vm_fc_cell[1], g_vm_base[0], g_vm_base[1], g_vm_fc_yaw - g_vm_fc_gyaw, g_vm_fc_k);
        return;
    }
    if (want && vm_rdu(SBA(VM_MODE), &mode) && (mode & 0xFFFFu) != 0x80u) {
        sbv_fans_t f;
        double bb[4];
        f.yaw = vm_rdf(SBA(0x356FACu)); f.yaw_sub = vm_rdf(SBA(0x354F84u));
        f.h_main = vm_rdf(SBA(0x346F34u)); f.h_sub = vm_rdf(SBA(0x35154Cu)); f.h_r = vm_rdf(SBA(0x346F64u));
        f.r_main = vm_rdf(SBA(0x260054u)); f.r_sub = vm_rdf(SBA(0x260050u)); f.r_near = vm_rdf(SBA(0x260048u));
        f.r_circ = vm_rdf(SBA(0x25FD98u));
        if ((f.r_main > SBV_CELL_MAX || (g_cfg.view_map_force && f.r_main >= 8.0f)) && f.r_main <= SBV_CELL_MAX_EXT && f.h_main > 0.0f && f.h_main < 1.6f &&
            f.h_sub >= 0.0f && f.h_sub < 1.6f && f.h_r >= 0.0f && f.h_r < 1.6f && f.r_sub > 0.0f && f.r_sub < 64.0f &&
            f.r_near > 0.0f && f.r_near < 64.0f && f.r_circ > 0.0f && f.r_circ < 64.0f) {
            unsigned d;
            if (!sbv_map_shift(&f, &dx, &dy, bb)) {
                g_vm_nofit++;
                if (g_vm_nofit <= 4u) {
                    HLOG_W("VIEWMAP f=%u: Faecher passen nicht ganz (Huelle %.1f..%.1f / %.1f..%.1f, Versatz %d/%d, "
                           "r=%.0f h=%.2f/%.2f/%.2f)", g_present_no, bb[0], bb[1], bb[2], bb[3], dx, dy, f.r_main,
                           f.h_main, f.h_sub, f.h_r);
                }
            }
            d = (unsigned)(dx < 0 ? -dx : dx) + (unsigned)(dy < 0 ? -dy : dy);
            if (d > g_vm_maxd) { g_vm_maxd = d; }
            g_vm_n++;
        }
    }
    if (dx != g_vm_shift[0] || dy != g_vm_shift[1]) { vm_set_shift(dx, dy); }
    else if (dx || dy) { vm_set_shift(dx, dy); } /* Spiel hat seit dem letzten Mal ueber den Stub neu geschrieben */
    g_vm_imdx = dx; g_vm_imdy = dy;
    g_vm_surf = surf;
    if (g_vm_n && g_present_no - g_vm_last_log >= 1800u) {
        g_vm_last_log = g_present_no;
        HLOG_I("VIEWMAP f=%u: %u Kartensitzungen mit Versatz, groesster Versatz %u Zellen, passt nicht %u, jetzt %d/%d "
               "(Basis %ld/%ld)", g_present_no, g_vm_n, g_vm_maxd, g_vm_nofit, dx, dy, g_vm_base[0], g_vm_base[1]);
    }
}

void sb_viewmap_freecam(int on, double x, double z, double yaw, double half_hfov)
{
    if (g_sba_loc) return;
    if (on) {
        g_vm_fc_cell[0] = (LONG)(x * 0.2); /* wie das Spiel: ftol(Kamera x/z * 0,2) */
        g_vm_fc_cell[1] = (LONG)(z * 0.2);
        g_vm_fc_yaw = (float)yaw;
        g_vm_fc_hh = (float)half_hfov;
    }
    InterlockedExchange(&g_vm_fc, on ? 1 : 0);
}

/* W882: Faecher-Ecken um die Kartenmitte 64/64 drehen (Gier frei - Gier Spiel) und den Bereich vor der Kamera
 * (|Winkel zur Spielgier| < 100 Grad) auf das eigene Sichtfeld aufweiten. Ecke = (sin a * r + 64, cos a * r + 64). */
void sb_viewmap_freecam_xform(float *verts, unsigned n, unsigned slots)
{
    unsigned i;
    if (!g_vm_fc_sess || !g_vm_surf || rtt_cur_surf() != g_vm_surf) { return; }
    for (i = 0; i < n; i++) {
        float *p = verts + (size_t)i * slots * 4u;
        double px = (double)p[0] - 64.0, py = (double)p[1] - 64.0, r = sqrt(px * px + py * py), a, rel;
        if (r < 1e-6) continue;
        a = atan2(px, py);
        rel = a - (double)g_vm_fc_gyaw;
        while (rel > 3.14159265358979) rel -= 6.28318530717959;
        while (rel < -3.14159265358979) rel += 6.28318530717959;
        if (fabs(rel) < 1.745) rel *= (double)g_vm_fc_k;
        a = (double)g_vm_fc_yaw + rel;
        p[0] = (float)(64.0 + sin(a) * r);
        p[1] = (float)(64.0 + cos(a) * r);
    }
}

void sb_viewmap_cur_shift(int *dx, int *dy)
{
    *dx = *dy = 0;
    if (!(g_vm_imdx | g_vm_imdy) || !g_vm_surf || rtt_cur_surf() != g_vm_surf) { return; }
    *dx = g_vm_imdx; *dy = g_vm_imdy;
}

void sb_viewmap_im(float *verts, unsigned n, unsigned slots)
{
    unsigned i;
    float fx, fy;
    if (!(g_vm_imdx | g_vm_imdy) || !g_vm_surf || rtt_cur_surf() != g_vm_surf) { return; }
    fx = (float)g_vm_imdx; fy = (float)g_vm_imdy;
    for (i = 0; i < n; i++) {
        float *p = verts + (size_t)i * slots * 4u; /* Slot 0 = Position (Pixel) */
        p[0] -= fx;
        p[1] -= fy;
    }
}
