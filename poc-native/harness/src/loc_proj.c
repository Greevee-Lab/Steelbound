/* loc_proj.c - W762 PROJ-INTERP (siehe loc_proj.h). Spiel-Thread: Geschossliste lesen und veroeffentlichen; Render-Thread:
 * loc_proj_peek. Nur lesen, keine Eingaben, keine Wirkung auf den Spielzustand. */
#include "loc_proj.h"
#include "sb_profile.h"
#include "render_pace.h" /* W393: letzter fertiger Stand ohne Sperre */

#include <windows.h>
#include <string.h>
#include <math.h>

#define LP_HEAD 0x6D0CD8u /* Kopf der Geschossliste (LOC_BOT_AI 12.1) */
#define LP_NEXT 0x1B4u

static loc_proj_pub_t s_pub[PACE_PUB_SLOTS];
static volatile LONG s_pub_seq;

static int lp_ok3(const float v[3]) { return fabsf(v[0]) < 1e8f && fabsf(v[1]) < 1e8f && fabsf(v[2]) < 1e8f; }

void loc_proj_tick(uint32_t gtick)
{
    static loc_proj_pub_t pb; /* Spiel-Thread, ein Schreiber */
    int guard = 0;
    if (!g_sba_loc) { return; }
    pb.gtick = gtick;
    pb.n = 0;
    pb.trunc = 0;
    __try {
        uint32_t p = *(volatile const uint32_t *)(uintptr_t)LP_HEAD;
        while (p >= 0x10000u && p < 0x80000000u) {
            const uint32_t fl = *(volatile const uint32_t *)(uintptr_t)(p + 4u);
            if (++guard > 1024) { pb.trunc = 1; break; }
            if (fl & 1u) {
                loc_proj_ent_t *e = &pb.e[pb.n];
                int k;
                if (pb.n == LP_MAX) { pb.trunc = 1; break; }
                e->ent = p;
                e->fl = fl;
                e->art = (uint16_t)*(volatile const uint32_t *)(uintptr_t)(p + 8u);
                e->wid = *(volatile const uint16_t *)(uintptr_t)(p + 0xEu);
                for (k = 0; k < 3; k++) {
                    e->p[k] = *(volatile const float *)(uintptr_t)(p + 0xB0u + 4u * (unsigned)k);
                    e->q[k] = *(volatile const float *)(uintptr_t)(p + 0x80u + 4u * (unsigned)k);
                }
                if (lp_ok3(e->p) && lp_ok3(e->q)) { pb.n++; }
            }
            p = *(volatile const uint32_t *)(uintptr_t)(p + LP_NEXT);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        pb.n = 0;
        pb.trunc = 1;
    }
    pb.seq = (uint32_t)(s_pub_seq + 1);
    pace_pub_write(&s_pub_seq, s_pub, sizeof s_pub[0], &pb);
}

int loc_proj_peek(loc_proj_pub_t *out)
{
    if (!pace_pub_read(&s_pub_seq, s_pub, sizeof s_pub[0], out)) { memset(out, 0, sizeof *out); return 0; }
    return 1;
}
