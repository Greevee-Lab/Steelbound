/* loc_tun_menu.c - W541 MENU-WIDGET: Steuernachricht "menu_info" fuer das Hauptmenue-Widget (Transport-Seite).
 *
 * Solange das Widget sichtbar ist (loctun_menu_watch), fragt der Transport den Treffpunkt hoechstens alle 5 s nach der
 * Lobby-Uebersicht, die Kampagnen-Zusammenfassung hoechstens einmal je Minute (net/steelnet/PROTOKOLL.md W541). Die
 * Antwort wird streng geprueft (lmi_parse) und fuer das Widget bereitgehalten (loctun_menu_get). Kennt der Dienst die
 * Nachricht nicht (aelterer Server: bad_request "unknown type"), fragt der Transport nicht mehr und das Widget zeigt
 * wie bisher die Lobbyliste (W460). Nur lesend, keine Wirkung aufs Spiel; Log nur Zahlen. */
#include "loc_tun_int.h"

/* Strenges Lesen der Antwort (lmi_parse): loc_menuinfo.c (W907, rein, auch im Notschalter-Bau) */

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
