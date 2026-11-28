/* loc_tun_menu.c - W541 MENU-WIDGET: Steuernachricht "menu_info" fuer das Hauptmenue-Widget (Transport-Seite).
 *
 * Solange das Widget sichtbar ist (loctun_menu_watch), fragt der Transport den Treffpunkt hoechstens alle 5 s nach der
 * Lobby-Uebersicht, die Kampagnen-Zusammenfassung hoechstens einmal je Minute (net/steelnet/PROTOKOLL.md W541). Die
 * Antwort wird streng geprueft (lmi_parse) und fuer das Widget bereitgehalten (loctun_menu_get). Kennt der Dienst die
 * Nachricht nicht (aelterer Server: bad_request "unknown type"), fragt der Transport nicht mehr und das Widget zeigt
 * wie bisher die Lobbyliste (W460). Nur lesend, keine Wirkung aufs Spiel; Log nur Zahlen. */
#include "loc_tun_int.h"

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

static int mi_block(const char *v, const char *ve, lmi_block *b)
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
        q->mode = (uint8_t)vals[0];
        q->players = (uint8_t)vals[1];
        q->maxp = (uint8_t)vals[2];
        q->state = (uint8_t)vals[3];
        q->pc = (uint8_t)vals[4];
        k++;
    }
    b->ne = k;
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
        if (!mi_block(x, xe, &n.b[i])) return 0;
    }
    v = js_get(m, e, "camp", &ve);
    if (!v) n.camp_state = 0;
    else if (ve - v == 4 && memcmp(v, "null", 4) == 0) n.camp_state = -1;
    else if (mi_camp(v, ve, &n.camp)) n.camp_state = 1;
    else return 0;
    *o = n;
    return 1;
}

/* ------------------------------------------------------------------ Transport-Thread (unter cs) */
void mi_tick(loctun *t, double now)
{
    char b[96];
    int camp;
    if (!t->mi_watch || !t->my_cid || t->mi_old || t->lan) return;
    if (t->lb_state != LB_HELLO && t->lb_state != LB_LOBBY) return;
    if (now < t->mi_retry_at) return;
    if (t->mi_pending && now - t->mi_req_at < 8000.0) return; /* Antwort unterwegs */
    if (t->mi_req_at > 0 && now - t->mi_req_at < TUN_MENU_MS) return;
    camp = lmi_want_camp(t->mi_watch, t->mi_camp_at, now, TUN_MENU_CAMP_MS); /* W557: nur mit sichtbarer Karte */
    t->mi_ref = t->mi_ref >= 999999 ? 1 : t->mi_ref + 1;
    _snprintf_s(b, sizeof b, _TRUNCATE, "{\"t\":\"menu_info\",\"v\":1,\"camp\":%s,\"ref\":\"mi%d\"}",
                camp ? "true" : "false", t->mi_ref);
    if (camp) t->mi_camp_at = now;
    t->mi_req_at = now;
    t->mi_pending = 1;
    lb_send(t, b);
}

void mi_on_line(loctun *t, const char *m, const char *e, double now)
{
    lmi_info n;
    t->mi_pending = 0;
    if (!lmi_parse(m, e, &n)) {
        if (!(t->mi_logged & 1)) tl_logf(t, "LOCMENU: Antwort menu_info verworfen (Form)");
        t->mi_logged |= 1;
        return;
    }
    if (n.camp_state == 0 && t->mi_have) { /* Kampagne nicht angefragt: die letzte behalten */
        n.camp_state = t->mi.camp_state;
        n.camp = t->mi.camp;
    } else if (n.camp_state != 0) {
        t->mi_camp_tick = GetTickCount();
    }
    if (!t->mi_have || n.b[0].n != t->mi.b[0].n || n.b[1].n != t->mi.b[1].n || n.b[2].n != t->mi.b[2].n ||
        n.camp_state != t->mi.camp_state)
        tl_logf(t, "LOCMENU: Uebersicht sl=%d qm=%d cr=%d kampagne=%d zug=%d", n.b[0].n, n.b[1].n, n.b[2].n,
                n.camp_state, n.camp_state > 0 ? n.camp.turn : 0);
    t->mi = n;
    t->mi_have = 1;
    t->mi_rx_at = now > 0 ? now : 1.0;
}

/* Fehlerzeile mit ref "mi<n>": 1 = unsere (verarbeitet). */
int mi_on_error(loctun *t, const char *m, const char *e, double now)
{
    const char *v, *ve;
    char ref[24] = "", code[32] = "";
    v = js_get(m, e, "ref", &ve);
    if (!js_str(v, ve, ref, sizeof ref) || ref[0] != 'm' || ref[1] != 'i') return 0;
    v = js_get(m, e, "code", &ve);
    js_str(v, ve, code, sizeof code);
    t->mi_pending = 0;
    if (strcmp(code, "bad_request") == 0) { /* Dienst vor W541 ("unknown type"): nicht mehr fragen, Widget wie W460 */
        t->mi_old = 1;
        tl_logf(t, "LOCMENU: Treffpunkt kennt menu_info nicht - Widget zeigt die Lobbyliste (W460)");
    } else {
        t->mi_retry_at = now + (strcmp(code, "rate_limited") == 0 ? 10000.0 : 30000.0);
        if (!(t->mi_logged & 2)) tl_logf(t, "LOCMENU: menu_info abgelehnt (%s) - neuer Versuch spaeter", code);
        t->mi_logged |= 2;
    }
    return 1;
}

/* ------------------------------------------------------------------ Widget (Spiel-Thread) */
void loctun_menu_watch(loctun *t, int on)
{
    /* W557: 1 = nur Lobby-Bloecke sichtbar, 2 = auch die Kampagnenkarte (nur dann "camp":true) */
    if (t) InterlockedExchange(&t->mi_watch, on >= 2 ? 2 : on ? 1 : 0);
}

int loctun_menu_get(loctun *t, lmi_info *out, unsigned *camp_age_ms)
{
    int r;
    if (!t || !out) return LMI_OFF;
    if (t->lan || !t->c.lobby[0]) return LMI_OFF;
    EnterCriticalSection(&t->cs);
    if (t->mi_old) r = LMI_OLD;
    else if (!t->my_cid || (t->lb_state != LB_HELLO && t->lb_state != LB_LOBBY)) r = LMI_OFF;
    else if (!t->mi_have || tl_now(t) - t->mi_rx_at > 20000.0) r = LMI_WAIT; /* keine bzw. veraltete Antwort */
    else {
        *out = t->mi;
        if (camp_age_ms) *camp_age_ms = GetTickCount() - t->mi_camp_tick;
        r = LMI_OK;
    }
    LeaveCriticalSection(&t->cs);
    return r;
}
