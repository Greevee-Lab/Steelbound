/* loc_smooth.c - W643 (#177) Lockstep-Weltanker (siehe loc_smooth.h). Spiel-Thread: Lage je VT vor dem Feld-Warten
 * veroeffentlichen; Render-Thread: nur loc_smooth_peek. W887: Rollback-Teile (W385/W387/W390) ausgebaut. */
#include "loc_smooth.h"
#include "hcfg.h"
#include "sb_profile.h"  /* g_sba_loc */
#include "loc_proj.h"    /* W762 PROJ-INTERP */
#include "render_pace.h" /* W393 LOC-PACING: letzter fertiger Stand ohne Sperre */

#include <windows.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

typedef uint32_t u32;

#define LS_PLAYER 0x306A84u /* eigener Spieler-Index (W341) */
#define LS_VT0 0x5C50D0u    /* VT-Objekt 0 (W376) */
#define LS_VSTRIDE 0xAE8u

static loc_smooth_pub_t s_pub[PACE_PUB_SLOTS]; /* W393: drei Plaetze (render_pace.h) */
static volatile LONG s_pub_seq;

/* Lage + Gier je VT aus dem Spielspeicher (gelesen, nie geschrieben). 0 = nicht lesbar. */
static int ls_read(loc_smooth_pub_t *pb)
{
    int j, k;
    __try {
        u32 pl = *(volatile const u32 *)(uintptr_t)LS_PLAYER;
        pb->own = pl < LS_MAXV ? (int)pl : -1;
        for (j = 0; j < LS_MAXV; j++) {
            u32 vt = LS_VT0 + (u32)j * LS_VSTRIDE, obj = *(volatile const u32 *)(uintptr_t)(vt + 0xCu);
            double p[3], yaw;
            pb->v[j].ok = 0;
            if (obj < 0x10000u || obj >= 0x80000000u) continue;
            p[0] = *(volatile const float *)(uintptr_t)(obj + 0xCu);
            p[1] = *(volatile const float *)(uintptr_t)(obj + 0x10u);
            p[2] = *(volatile const float *)(uintptr_t)(obj + 0x14u);
            yaw = *(volatile const float *)(uintptr_t)(obj + 0x1Cu);
            if (!(fabs(p[0]) < 1e7 && fabs(p[1]) < 1e7 && fabs(p[2]) < 1e7 && fabs(yaw) < 100.0)) continue;
            pb->v[j].ok = 1;
            for (k = 0; k < 3; k++) pb->v[j].p[k] = (float)p[k];
            pb->v[j].yaw = (float)yaw;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return 1;
}

static void ls_publish(const loc_smooth_pub_t *v)
{
    loc_smooth_pub_t w = *v;
    w.seq = (uint32_t)(s_pub_seq + 1);
    pace_pub_write(&s_pub_seq, s_pub, sizeof s_pub[0], &w);
}

/* W643 (#177): Lockstep - nur die Weltanker (simulierte Lage je VT). Ohne sie hatten die HUD-Marken (W394) im Lockstep
 * keine Bildlage und blieben beim Sicht-Vorgriff (W613) an der simulierten Kamera haengen. */
void loc_smooth_anchor_tick(u32 gtick)
{
    loc_smooth_pub_t pb;
    if (!g_sba_loc) return;
    memset(&pb, 0, sizeof pb);
    if (!ls_read(&pb)) return;
    pb.gtick = gtick;
    ls_publish(&pb);
    loc_proj_tick(gtick); /* W762 (#241): Geschossliste dieses Lockstep-Ticks fuer die Darstellung (nur lesen) */
}

void loc_smooth_anchor_reset(void)
{
    loc_smooth_pub_t pb;
    memset(&pb, 0, sizeof pb); /* keine alten Anker in die Listen der naechsten Mission */
    pb.own = -1;
    ls_publish(&pb);
}

int loc_smooth_peek(loc_smooth_pub_t *out)
{
    memset(out, 0, sizeof *out);
    if (!pace_pub_read(&s_pub_seq, s_pub, sizeof s_pub[0], out)) { memset(out, 0, sizeof *out); return 0; } /* W393 */
    return 1;
}
