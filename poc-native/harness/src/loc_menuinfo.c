/* loc_menuinfo.c - W541 MENU-WIDGET: Rechnungen der Kampagnenkarte (Beschreibung in loc_menuinfo.h).
 * Uebertragung von forceOwners/frontPaths der steelcore-Seite (assets/app.js) auf die generierte Geometrie
 * loc_theatre_geo.h. Keine Abhaengigkeit von Netz oder Zeichnung. W907: dazu lmi_parse (Antwort menu_info lesen). */
#include "loc_menuinfo.h"
#include "loc_theatre_geo.h"
#include "sb_sha256.h"
#include "loc_json.h" /* W907: lmi_parse */
#include <stdio.h>
#include <string.h>

/* W885 LOC-XBE-CLEAN: Vergabe-Tabellen des Spiels (lmi_tabs_set), nie im Quelltext */
static uint8_t s_tab[LMI_TAB_LEN];
static volatile long s_tab_ok;

int lmi_tabs_set(const uint8_t *blk, uint32_t len)
{
    if (!blk || len != LMI_TAB_LEN || !sb_sha256_eq_hex(blk, len, LMI_TAB_SHA)) return 0;
    if (!s_tab_ok) {
        memcpy(s_tab, blk, LMI_TAB_LEN);
        s_tab_ok = 1;
    }
    return 1;
}

int lmi_tabs_ok(void)
{
    return s_tab_ok != 0;
}

int lmi_in_war(const lmi_camp *c, int side)
{
    if (!c || side < 0 || side > 2) return 0;
    return c->join[side] <= c->turn;
}

void lmi_owners(const lmi_camp *c, int8_t *own)
{
    const uint8_t *const prio[3] = { s_tab, s_tab + LMI_TAB_PRIO_STRIDE, s_tab + 2u * LMI_TAB_PRIO_STRIDE };
    const uint8_t *const swaps = s_tab + LMI_TAB_SWAP_OFF;
    static const int base[3] = { LTG_BASE_HSD, LTG_BASE_PRF, LTG_BASE_RB };
    int left[3], ptr[3] = { 0, 0, 0 }, sum = 0, k, i, guard = 0, h, p;
    for (i = 0; i < LTG_NCELL; i++) own[i] = -1;
    if (!c) return;
    if (!s_tab_ok) { /* ohne Spieltabellen: nur die Basisfelder */
        for (k = 0; k < 3; k++)
            if (lmi_in_war(c, k)) own[base[k]] = (int8_t)k;
        return;
    }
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
        const uint8_t *w = &swaps[i * 4];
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

/* ====================================================================== W541 menu_info lesen (W907: aus loc_tun_menu.c) */
/* Unveraendert verschoben (gleiche Pruefungen, gleiche Grenzen); rein, damit loc_net_selftest auch im Notschalter-Bau linkt. */
/* ------------------------------------------------------------------ strenges Lesen */
static int mi_int(const char *v, const char *ve, int lo, int hi, int *out)
{
    double d;
    const char *p;
    if (!v || v >= ve) return 0;
    for (p = v; p < ve; p++) /* nur Ziffern und fuehrendes Minus (kein true/false/null, keine Brueche) */
        if (!((*p >= '0' && *p <= '9') || (*p == '-' && p == v))) return 0;
    if (!js_num(v, ve, &d) || d < (double)lo || d > (double)hi) return 0;
    *out = (int)d;
    return 1;
}

static void mi_name(const char *in, char *out, int cap)
{
    int i, o = 0;
    for (i = 0; in[i] && o < cap - 1; i++) out[o++] = ((unsigned char)in[i] >= 0x20 && (unsigned char)in[i] <= 0x7E) ? in[i] : '?';
    while (o > 0 && out[o - 1] == ' ') o--;
    if (o == 0) out[o++] = '?';
    out[o] = 0;
}

static int mi_block(const char *v, const char *ve, lmi_block *b, int live)
{
    const char *x, *xe, *el, *ele;
    int k = 0;
    memset(b, 0, sizeof *b);
    if (!v || *v != '{') return 0;
    x = js_get(v, ve, "n", &xe);
    if (!mi_int(x, xe, 0, 100000, &b->n)) return 0;
    x = js_get(v, ve, "open", &xe);
    if (!mi_int(x, xe, 0, b->n, &b->open)) return 0;
    x = js_get(v, ve, "w", &xe);
    if (!mi_int(x, xe, 0, 1000000, &b->wait)) return 0;
    x = js_get(v, ve, "e", &xe);
    if (!x || *x != '[') return 0;
    for (el = js_arr_first(x, xe); el; el = js_arr_next(el, xe, NULL)) {
        lmi_entry *q;
        const char *f, *fe;
        char raw[64] = "";
        int vals[5], i;
        ele = js_skip(el, xe, 0);
        if (!ele || *el != '[') return 0;
        if (k >= LMI_ROWS) return 0; /* mehr als vereinbart: ganze Antwort verwerfen */
        q = &b->e[k];
        f = js_arr_first(el, ele);
        fe = f ? js_skip(f, ele, 0) : NULL;
        if (!f || !fe || *f != '"' || fe - f > 60 || !js_str(f, fe, raw, (int)sizeof raw)) return 0;
        mi_name(raw, q->host, (int)sizeof q->host);
        for (i = 0; i < 5; i++) {
            static const int hi[5] = { 2, 99, 99, 2, 3 };
            f = js_arr_next(f, ele, NULL);
            fe = f ? js_skip(f, ele, 0) : NULL;
            if (!f || !fe || !mi_int(f, fe, 0, hi[i], &vals[i])) return 0;
        }
        if (js_arr_next(f, ele, NULL)) return 0; /* genau 6 Felder */
        /* W870: Xbox-Live-Bloecke (Quick Match, Kampagnenraeume) sind immer normal - nie mit Hilfen markiert */
        q->mode = (uint8_t)(live && vals[0] == LMI_MODE_ARCADE ? LMI_MODE_SIM : vals[0]);
        q->players = (uint8_t)vals[1];
        q->maxp = (uint8_t)vals[2];
        q->state = (uint8_t)vals[3];
        q->pc = (uint8_t)vals[4];
        k++;
    }
    b->ne = k;
    /* W846 KAMP-K51: optional "b" = je gezeigtem Eintrag [Seite des Hosts, Gegenseite] (Bots halten die Plaetze), genau so
     * viele Paare wie Eintraege, je 0..5 - sonst ganze Antwort verwerfen (wie jede andere kaputte Zahl) */
    x = js_get(v, ve, "b", &xe);
    if (x) {
        int j = 0;
        if (*x != '[') return 0;
        for (el = js_arr_first(x, xe); el; el = js_arr_next(el, xe, NULL)) {
            const char *f, *fe;
            int bv[2], i;
            ele = js_skip(el, xe, 0);
            if (!ele || *el != '[' || j >= k) return 0;
            f = js_arr_first(el, ele);
            for (i = 0; i < 2; i++) {
                fe = f ? js_skip(f, ele, 0) : NULL;
                if (!f || !fe || !mi_int(f, fe, 0, 5, &bv[i])) return 0;
                f = js_arr_next(f, ele, NULL);
            }
            if (f) return 0; /* genau 2 Zahlen */
            b->e[j].bh = (uint8_t)bv[0];
            b->e[j].bo = (uint8_t)bv[1];
            j++;
        }
        if (j != k) return 0;
    }
    return k <= b->n;
}

static int mi_camp(const char *v, const char *ve, lmi_camp *c)
{
    static const char *const k3[2] = { "inf", "join" };
    const char *x, *xe, *el;
    char raw[80];
    int i, j;
    memset(c, 0, sizeof *c);
    if (!v || *v != '{') return 0;
    x = js_get(v, ve, "id", &xe);
    if (!x || *x != '"' || xe - x > 40 || !js_str(x, xe, raw, (int)sizeof raw)) return 0;
    for (i = 0; raw[i]; i++)
        if (!((raw[i] >= 'a' && raw[i] <= 'z') || (raw[i] >= '0' && raw[i] <= '9') || raw[i] == '-')) return 0;
    if (!raw[0] || i > 32) return 0;
    strcpy_s(c->id, sizeof c->id, raw);
    x = js_get(v, ve, "name", &xe);
    if (!x || *x != '"' || xe - x > 76 || !js_str(x, xe, raw, (int)sizeof raw)) return 0;
    mi_name(raw, c->name, (int)sizeof c->name);
    x = js_get(v, ve, "round", &xe);
    if (!mi_int(x, xe, 0, 9999, &c->round)) return 0;
    x = js_get(v, ve, "turn", &xe);
    if (!mi_int(x, xe, 1, 64, &c->turn)) return 0;
    x = js_get(v, ve, "turns", &xe);
    if (!mi_int(x, xe, 1, 64, &c->turns)) return 0;
    x = js_get(v, ve, "end", &xe);
    if (!mi_int(x, xe, -1, 100000000, &c->end)) return 0;
    for (j = 0; j < 2; j++) {
        int *dst = j ? c->join : c->inf;
        x = js_get(v, ve, k3[j], &xe);
        if (!x || *x != '[') return 0;
        el = js_arr_first(x, xe);
        for (i = 0; i < 3; i++) {
            const char *ee = el ? js_skip(el, xe, 0) : NULL;
            if (!el || !ee || !mi_int(el, ee, j ? 1 : 0, j ? 64 : 100, &dst[i])) return 0;
            el = js_arr_next(el, xe, NULL);
        }
        if (el) return 0;
    }
    x = js_get(v, ve, "sec", &xe);
    if (!x || *x != '[') return 0;
    for (el = js_arr_first(x, xe); el; el = js_arr_next(el, xe, NULL)) {
        static const int lo[7] = { 1, 0, 0, 0, 0, 0, 0 }, hi[7] = { 3, 3, 2, 100, 100, 100, 999999 };
        const char *ele = js_skip(el, xe, 0), *f;
        int vals[7];
        lmi_sector *s;
        if (!ele || *el != '[' || c->nsec >= LMI_SECTORS) return 0;
        f = js_arr_first(el, ele);
        for (i = 0; i < 7; i++) {
            const char *fe = f ? js_skip(f, ele, 0) : NULL;
            if (!f || !fe || !mi_int(f, fe, lo[i], hi[i], &vals[i])) return 0;
            f = js_arr_next(f, ele, NULL);
        }
        if (f) return 0;
        for (i = 0; i < c->nsec; i++)
            if (c->sec[i].slot == vals[0]) return 0; /* ein Eintrag je Sektor */
        s = &c->sec[c->nsec++];
        s->slot = vals[0];
        s->lead = vals[1];
        s->kind = vals[2];
        s->sh[0] = vals[3];
        s->sh[1] = vals[4];
        s->sh[2] = vals[5];
        s->battles = vals[6];
    }
    return 1;
}

/* W790: "avail":{"free":[s,h,p,r],"lobby":[...],"battle":[...]} - genau diese drei Schluessel mit je 4 ganzen Zahlen
 * 0..LMI_AV_MAX, Summe >= Summe der Seiten. 1 = gueltig. */
static int mi_avail(const char *v, const char *ve, lmi_avail *a)
{
    static const char *const kk[3] = { "free", "lobby", "battle" };
    const char *x, *xe, *el;
    int k, i;
    memset(a, 0, sizeof *a);
    if (!v || *v != '{') return 0;
    for (k = 0; k < 3; k++) {
        x = js_get(v, ve, kk[k], &xe);
        if (!x || *x != '[') return 0;
        el = js_arr_first(x, xe);
        for (i = 0; i < 4; i++) {
            const char *ee = el ? js_skip(el, xe, 0) : NULL;
            if (!el || !ee || !mi_int(el, ee, 0, LMI_AV_MAX, &a->n[k][i])) return 0;
            el = js_arr_next(el, xe, NULL);
        }
        if (el) return 0; /* genau 4 Felder */
        if (a->n[k][1] + a->n[k][2] + a->n[k][3] > a->n[k][0]) return 0;
    }
    return 1;
}

int lmi_parse(const char *m, const char *e, lmi_info *o)
{
    static const char *const bk[LMI_BLOCKS] = { "sl", "qm", "cr" };
    const char *v, *ve, *x, *xe;
    char typ[16] = "";
    int i, ver = 0;
    lmi_info n;
    if (!m || !e || !o || e <= m) return 0;
    memset(&n, 0, sizeof n);
    v = js_get(m, e, "t", &ve);
    if (!v || !js_str(v, ve, typ, (int)sizeof typ) || strcmp(typ, "menu_info") != 0) return 0;
    v = js_get(m, e, "v", &ve);
    if (!mi_int(v, ve, 1, 1000, &ver)) return 0;
    v = js_get(m, e, "lobbies", &ve);
    if (!v || *v != '{') return 0;
    for (i = 0; i < LMI_BLOCKS; i++) {
        x = js_get(v, ve, bk[i], &xe);
        if (!mi_block(x, xe, &n.b[i], i > 0)) return 0; /* W870: Block 0 System Link, 1/2 Xbox Live */
    }
    v = js_get(m, e, "camp", &ve);
    if (!v) n.camp_state = 0;
    else if (ve - v == 4 && memcmp(v, "null", 4) == 0) n.camp_state = -1;
    else if (mi_camp(v, ve, &n.camp)) n.camp_state = 1;
    else return 0;
    v = js_get(m, e, "avail", &ve); /* W790: fehlt = aelterer Dienst bzw. nicht gefragt -> Anzeige aus */
    if (v) {
        if (!mi_avail(v, ve, &n.avail)) return 0;
        n.avail_state = 1;
    }
    *o = n;
    return 1;
}
