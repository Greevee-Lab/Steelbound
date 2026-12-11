/* render_vabudget.c - W746 INTEL-VA: Adressraum-Regel der Zwischenbild-Tick-Puffer (Beschreibung s. render_vabudget.h). */
#include "render_vabudget.h"

unsigned sb_vab_grow(unsigned want, unsigned need, unsigned max)
{
    unsigned long long w;
    if (need <= want) { return want; }
    w = (unsigned long long)need + need / 4u;
    w = (w + 0xFFFFull) & ~0xFFFFull;
    return w > max ? max : (unsigned)w;
}

int sb_vab_room(unsigned long long avail, unsigned long long bytes, unsigned floor_mb)
{
    if (!floor_mb) { return 1; }
    return avail >= bytes + ((unsigned long long)floor_mb << 20);
}

int sb_vab_clip_ok(unsigned long long avail, unsigned floor_mb)
{
    return sb_vab_room(avail, (unsigned long long)SB_VAB_CLIP_MB << 20, floor_mb);
}
