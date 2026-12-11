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
        if (!mi_block(x, xe, &n.b[i])) return 0;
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

/* ------------------------------------------------------------------ W790 camp_presence (Transport-Thread, unter cs) */
/* Gewuenschte Meldung: Seite 0..3, solange das Spiel im Xbox-Live-Fluss ist, ein Kampagnen-Ticket dieser Sitzung hat
 * und die Bruecke einen gelisteten Piloten gesehen hat; sonst -1 (verlassen bzw. nichts). */
static void cp_tick(loctun *t, double now)
{
    char b[128];
    int want;
    if (t->cp_old || t->lan || !t->my_cid || (t->lb_state != LB_HELLO && t->lb_state != LB_LOBBY)) return;
    if (now < t->cp_retry_at) return;
    want = lmi_presence_want(t->live, t->ct_camp[0] && t->ct_state == 1 && t->acct != 0, (int)t->cp_side);
    if (t->cp_cid != t->my_cid) { /* neue Sitzung beim Dienst: dort ist nichts gemeldet */
        t->cp_cid = t->my_cid;
        t->cp_sent = -9;
    }
    want = lmi_presence_step(want, t->cp_sent, now - t->cp_at, TUN_PRES_MS);
    if (want == -2) return;
    if (want == -1) { /* gemeldet, jetzt nicht mehr (Xbox Live verlassen, kein Ticket/Pilot): verlassen */
        t->cp_ref = t->cp_ref >= 999999 ? 1 : t->cp_ref + 1;
        _snprintf_s(b, sizeof b, _TRUNCATE, "{\"t\":\"camp_presence\",\"side\":null,\"ref\":\"cp%d\"}", t->cp_ref);
        t->cp_sent = -1;
    } else {
        t->cp_ref = t->cp_ref >= 999999 ? 1 : t->cp_ref + 1;
        _snprintf_s(b, sizeof b, _TRUNCATE, "{\"t\":\"camp_presence\",\"campaign\":\"%s\",\"side\":%d,\"ref\":\"cp%d\"}",
                    t->ct_camp, want, t->cp_ref);
        if (t->cp_sent != want) tl_logf(t, "LOCCAMP: Anwesenheit gemeldet (Seite %d)", want);
        t->cp_sent = want;
    }
    t->cp_at = now;
    lb_send(t, b);
}

/* ------------------------------------------------------------------ Transport-Thread (unter cs) */
void mi_tick(loctun *t, double now)
{
    char b[160], av[64] = "";
    int camp;
    cp_tick(t, now); /* W790: eigene Anwesenheit in der Kampagne (unabhaengig vom Widget) */
    if ((!t->mi_watch && !(t->av_watch && t->av_camp[0])) || !t->my_cid || t->mi_old || t->lan) return;
    if (t->lb_state != LB_HELLO && t->lb_state != LB_LOBBY) return;
    if (now < t->mi_retry_at) return;
    if (t->mi_pending && now - t->mi_req_at < 8000.0) return; /* Antwort unterwegs */
    if (t->mi_req_at > 0 && now - t->mi_req_at < (t->mi_watch ? TUN_MENU_MS : TUN_AVAIL_MS)) return;
    camp = lmi_want_camp(t->mi_watch, t->mi_camp_at, now, TUN_MENU_CAMP_MS); /* W557: nur mit sichtbarer Karte */
    if (t->av_camp[0]) _snprintf_s(av, sizeof av, _TRUNCATE, ",\"avail\":\"%s\"", t->av_camp); /* W790 */
    t->mi_ref = t->mi_ref >= 999999 ? 1 : t->mi_ref + 1;
    _snprintf_s(b, sizeof b, _TRUNCATE, "{\"t\":\"menu_info\",\"v\":1,\"camp\":%s%s,\"ref\":\"mi%d\"}",
                camp ? "true" : "false", av, t->mi_ref);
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
    if (n.avail_state != t->mi.avail_state || memcmp(&n.avail, &t->mi.avail, sizeof n.avail) != 0 || !t->mi_have)
        if (n.avail_state) /* W790: nur Zahlen */
            tl_logf(t, "LOCMENU: Kampagnenpiloten frei=%d (%d/%d/%d) lobby=%d gefecht=%d", n.avail.n[0][0],
                    n.avail.n[0][1], n.avail.n[0][2], n.avail.n[0][3], n.avail.n[1][0], n.avail.n[2][0]);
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
    if (!js_str(v, ve, ref, sizeof ref)) return 0;
    if (ref[0] == 'c' && ref[1] == 'p') { /* W790: Antwort auf camp_presence */
        v = js_get(m, e, "code", &ve);
        js_str(v, ve, code, sizeof code);
        if (strcmp(code, "bad_request") == 0) { /* Dienst vor W790 ("unknown type"): nicht mehr melden */
            t->cp_old = 1;
            tl_logf(t, "LOCCAMP: Treffpunkt kennt camp_presence nicht - keine Pilotenzahlen");
        } else {           /* not_found (Ticket fehlt noch), rate_limited, ...: spaeter erneut, ganz neu melden */
            t->cp_sent = -9;
            /* not_found: diese Sitzung beim Dienst hat kein Ticket (z. B. neue Sitzung nach Abriss ohne Fortsetzung,
             * das alte Ticket gilt noch) -> ein neues anfordern, das alte bleibt bis zur Antwort gueltig */
            if (strcmp(code, "not_found") == 0 && t->ct_camp[0] && !t->ct_pending) t->ct_want = 1;
            t->cp_retry_at = now + (strcmp(code, "rate_limited") == 0 ? 15000.0 : 30000.0);
            if (!(t->cp_logged & 1)) tl_logf(t, "LOCCAMP: camp_presence abgelehnt (%s) - neuer Versuch spaeter", code);
            t->cp_logged |= 1;
        }
        return 1;
    }
    if (ref[0] != 'm' || ref[1] != 'i') return 0;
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

/* ------------------------------------------------------------------ W790 (Bruecke / Spiel-Thread) */
void loctun_camp_side(loctun *t, int side)
{
    if (!t || side < -1 || side > 3) return;
    if (InterlockedExchange(&t->cp_side, side) != side) SetEvent(t->ev_app);
}

void loctun_avail_campaign(loctun *t, const char *campaign)
{
    size_t i, l;
    if (!t || !campaign) return;
    l = strlen(campaign);
    if (l >= sizeof t->av_camp) return;
    for (i = 0; i < l; i++) { /* [a-z0-9-] wie der Dienst (menu_info "avail") */
        char c = campaign[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return;
    }
    EnterCriticalSection(&t->cs);
    strcpy_s(t->av_camp, sizeof t->av_camp, campaign);
    LeaveCriticalSection(&t->cs);
}

int loctun_live_wait(loctun *t)
{
    int r;
    if (!t) return 0;
    EnterCriticalSection(&t->cs);
    r = t->live && t->lb_joined && !t->hm_started && !t->hm_chat;
    LeaveCriticalSection(&t->cs);
    return r;
}

void loctun_avail_watch(loctun *t, int on)
{
    if (t && InterlockedExchange(&t->av_watch, on ? 1 : 0) != (on ? 1 : 0) && on) SetEvent(t->ev_app);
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
