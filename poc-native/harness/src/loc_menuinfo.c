/* loc_menuinfo.c - W541 MENU-WIDGET: Rechnungen der Kampagnenkarte (Beschreibung in loc_menuinfo.h).
 * Uebertragung von forceOwners/frontPaths der steelcore-Seite (assets/app.js) auf die generierte Geometrie
 * loc_theatre_geo.h. Keine Abhaengigkeit von Netz oder Zeichnung. */
#include "loc_menuinfo.h"
#include "loc_theatre_geo.h"
#include <stdio.h>
#include <string.h>

int lmi_in_war(const lmi_camp *c, int side)
{
    if (!c || side < 0 || side > 2) return 0;
    return c->join[side] <= c->turn;
}

void lmi_owners(const lmi_camp *c, int8_t *own)
{
    static const uint8_t *const prio[3] = { ltg_prio_hsd, ltg_prio_prf, ltg_prio_rb };
    static const int base[3] = { LTG_BASE_HSD, LTG_BASE_PRF, LTG_BASE_RB };
    int left[3], ptr[3] = { 0, 0, 0 }, sum = 0, k, i, guard = 0, h, p;
    for (i = 0; i < LTG_NCELL; i++) own[i] = -1;
    if (!c) return;
    for (k = 0; k < 3; k++) {
        int v = c->inf[k];
        left[k] = lmi_in_war(c, k) ? (v < 0 ? 0 : v > 100 ? 100 : v) : 0;
        sum += left[k];
    }
    if (sum > 100) left[0] = left[0] - (sum - 100) > 0 ? left[0] - (sum - 100) : 0;
    while ((left[0] || left[1] || left[2]) && guard++ < 400) {
        for (k = 0; k < 3; k++) {
            if (!left[k]) continue;
            while (ptr[k] < LTG_NPRIO && own[prio[k][ptr[k]]] >= 0) ptr[k]++;
            if (ptr[k] >= LTG_NPRIO) {
                left[k] = 0;
                continue;
            }
            own[prio[k][ptr[k]]] = (int8_t)k;
            ptr[k]++;
            left[k]--;
        }
    }
    h = c->inf[0];
    p = c->inf[1];
    for (i = 0; i < LTG_NSWAP; i++) {
        const uint8_t *w = &ltg_swaps[i * 4];
        if (w[0] == h && w[1] == p && w[2] < LTG_NCELL && w[3] < LTG_NCELL) {
            int8_t t = own[w[2]];
            own[w[2]] = own[w[3]];
            own[w[3]] = t;
        }
    }
    if (!lmi_in_war(c, 2)) own[LTG_RBPROXY_TO] = own[LTG_RBPROXY_FROM];
    for (k = 0; k < 3; k++)
        if (lmi_in_war(c, k)) own[base[k]] = (int8_t)k;
}

int lmi_front(const int8_t *own, uint16_t *idx, int cap)
{
    int i, n = 0;
    for (i = 0; i < LTG_NEDGE && n < cap; i++) {
        int a = ltg_edges[i * 6], b = ltg_edges[i * 6 + 1];
        if (a < 0 || b < 0 || a >= LTG_NCELL || b >= LTG_NCELL) continue;
        if (own[a] >= 0 && own[b] >= 0 && own[a] != own[b]) idx[n++] = (uint16_t)i;
    }
    return n;
}

int lmi_mission(int turn, int slot)
{
    if (turn < 1 || turn > 8 || slot < 1 || slot > 3) return 0;
    return (turn - 1) * 3 + slot;
}

void lmi_countdown(int secs, char *out, int cap)
{
    int d, h, m, s;
    if (!out || cap <= 0) return;
    out[0] = 0;
    if (secs < 0) return;
    if (secs == 0) {
        _snprintf_s(out, (size_t)cap, _TRUNCATE, "due");
        return;
    }
    d = secs / 86400;
    h = secs % 86400 / 3600;
    m = secs % 3600 / 60;
    s = secs % 60;
    if (d) _snprintf_s(out, (size_t)cap, _TRUNCATE, "%dd %02d:%02d:%02d", d, h, m, s);
    else _snprintf_s(out, (size_t)cap, _TRUNCATE, "%02d:%02d:%02d", h, m, s);
}
