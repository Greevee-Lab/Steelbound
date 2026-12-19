/* launcher_gui_test_w850.c - W850 KAMP-HANDEL: GUI-Selbsttest (Fall 80h) und Bildzustaende (--state camp_trade*) der
 * Seite Trade. Laeuft im offenen Test-Fenster (ausserhalb des Bildschirms, ohne Fokus), nur Attrappen (ltr_fixture),
 * nie Netz, nie Kontodatei. Prueft:
 *  1 Abruf nur auf Trade (Trockenlauf zaehlt), hoechstens einmal je Minute, erzwungenes Neuladen;
 *  2 Zustaende: Daten, off (5 min), no_player, 429 (behaelt den Stand, >= 60 s), Dienst ohne Aktion, abgelehnte
 *    Anmeldung (kein Abruf bis zum naechsten Oeffnen), ohne Konto (kein Abruf);
 *  3 Annehmen: nur mit Auswahl und eigenem freiem VT des Wunsch-Typs, Rueckfrage (Nein = nichts), einmal senden,
 *    Ergebnis als Text, nach 503 neu laden statt erneut senden, der neue Stand entscheidet die Meldung;
 *  4 Zurueckziehen nur eigener offener Angebote mit Rueckfrage; neues Angebot nur mit freiem VT und Wunsch-Typ
 *    innerhalb 30 %, mit Rueckfrage;
 *  5 Turn vorbei: keine Angebote anderer, kein Anbieten. */
#include "launcher_gui_int.h"
#include "launcher_campwar.h" /* g_lcw_requests */
#include "launcher_camptrade.h"

#define W850_NOW 1800000000LL

static void w850_res(int kind, ltr_res_t *r)
{
    static char buf[16384];
    memset(r, 0, sizeof *r);
    ltr_fixture(kind, W850_NOW, buf, sizeof buf);
    r->ok = ltr_parse(buf, strlen(buf), &r->b) == 0;
    r->http = 200;
}

static void w850_state_res(const char *state, ltr_res_t *r)
{
    char buf[200];
    memset(r, 0, sizeof *r);
    _snprintf_s(buf, sizeof buf, _TRUNCATE, "{\"ok\": true, \"state\": \"%s\"}", state);
    r->ok = ltr_parse(buf, strlen(buf), &r->b) == 0;
    r->http = 200;
}

static void w850_err_res(const char *err, int http, int retry, ltr_res_t *r)
{
    memset(r, 0, sizeof *r);
    strcpy_s(r->error, sizeof r->error, err);
    r->http = http;
    r->retry_after = retry;
    r->b.state = LCP_ST_UNAVAILABLE;
}

static void w850_status_res(const char *status, ltr_res_t *r)
{
    memset(r, 0, sizeof *r);
    r->ok = 1;
    r->http = 200;
    strcpy_s(r->status, sizeof r->status, status);
}

/* Bildzustaende (aus w827_shot_state): camp_trade = Daten mit Auswahl, camp_trade_closed = Turn vorbei,
 * camp_trade_none = no_player, camp_trade_noside = ohne Seite, camp_trade_done = Meldung nach einer Annahme */
void w850_shot_state(const char *st)
{
    ltr_res_t r;
    if (strncmp(st, "camp_trade", 10) != 0) return;
    g_tr_now_fix = W850_NOW;
    ctrade_reset();
    if (strcmp(st, "camp_trade_closed") == 0) w850_res(1, &r);
    else if (strcmp(st, "camp_trade_none") == 0) w850_state_res("no_player", &r);
    else if (strcmp(st, "camp_trade_noside") == 0) w850_res(3, &r);
    else w850_res(0, &r);
    ctrade_set(&r, 12, 5);
    ctrade_select(0, 0);
    if (strcmp(st, "camp_trade_done") == 0) {
        ltr_res_t ok;
        w850_status_res("ok", &ok);
        ctrade_result(&ok);
    }
}

static int w850_vis(int id)
{
    HWND h = ctl(id);
    return h && IsWindowVisible(h);
}

static int w850_en(int id)
{
    HWND h = ctl(id);
    return h && IsWindowVisible(h) && IsWindowEnabled(h);
}

static void w850_click(int id)
{
    on_command(id, BN_CLICKED);
    pump();
}

__declspec(noinline) void w850_gui_selftest(int *pass, int *fail)
{
    char why[300] = "";
    int g0 = g_game, p0 = g_page, on0 = g_loc_online, fs0 = g_onl_fix_srv, fx0 = g_onl_fixture, shot0 = g_o.shot;
    int dry0 = g_hubl_dry, n0, kind, stale, state, dlg0;
    long req0 = g_lcw_requests;
    lacc_store_t acc0 = g_acc, accfx;
    ltr_res_t r;
    g_o.shot = 2;
    g_cw_dry = 1;
    g_hubl_dry = 1;
    g_cp_dry = 1;
    g_tr_dry = 1;
    g_tr_sent_n = 0;
    w827_shot_state("camp_ok"); /* steelnet an, Konto mit Gamertag, Beispieldaten */
    accfx = g_acc;
    g_tr_now_fix = W850_NOW;
    /* 1: Abruf nur auf Trade */
    ctrade_reset();
    g_tr_dry_n = 0;
    show_page(P_CWAR);
    pump();
    show_page(P_CPILOT);
    pump();
    show_page(P_CXFER);
    pump();
    n0 = g_tr_dry_n;
    show_page(P_CTRADE);
    pump();
    if (n0 != 0 || g_tr_dry_n != 1) _snprintf_s(why, sizeof why, _TRUNCATE, "1: Abrufe andere Seiten %d, Trade %d", n0, g_tr_dry_n);
    show_page(P_CPILOT);
    pump();
    show_page(P_CTRADE);
    pump();
    if (!why[0] && g_tr_dry_n != 1) _snprintf_s(why, sizeof why, _TRUNCATE, "1: zweiter Abruf vor Ablauf (%d)", g_tr_dry_n);
    if (!why[0] && (!ctrade_kick(1) || g_tr_dry_n != 2)) strcpy_s(why, sizeof why, "1: erzwungenes Neuladen");
    /* 2: Zustaende */
    if (!why[0]) {
        w850_res(0, &r);
        ctrade_set(&r, 12, 5);
        redraw_all();
        pump();
        kind = ctrade_view(&stale, &state);
        if (kind != 1 || state != LCP_ST_OK || stale) _snprintf_s(why, sizeof why, _TRUNCATE, "2: Daten kind %d state %d", kind, state);
        w850_err_res("rate_limited", 429, 15, &r);
        ctrade_set(&r, 12, 6);
        kind = ctrade_view(&stale, &state);
        if (!why[0] && (kind != 1 || !stale || state != LCP_ST_OK || ctrade_wait_ms() < 60000))
            _snprintf_s(why, sizeof why, _TRUNCATE, "2: 429 mit Stand: kind %d stale %d", kind, stale);
    }
    if (!why[0]) {
        static const char *const kSt[] = { "unavailable", "no_player", "suspended", "rules_off", "off" };
        int k;
        for (k = 0; k < 5 && !why[0]; k++) {
            w850_state_res(kSt[k], &r);
            ctrade_set(&r, 12, 7);
            redraw_all();
            pump();
            kind = ctrade_view(&stale, &state);
            if (kind != 1 || stale || state == LCP_ST_OK || w850_vis(ID_CTR_ACCEPT) || w850_vis(ID_CTR_OFFER))
                _snprintf_s(why, sizeof why, _TRUNCATE, "2: %s kind %d", kSt[k], kind);
        }
        if (!why[0] && ctrade_wait_ms() != 300000) strcpy_s(why, sizeof why, "2: off fragt nicht erst nach 5 min");
    }
    if (!why[0]) {
        ctrade_reset();
        w850_err_res("not_found", 404, 0, &r);
        ctrade_set(&r, 12, 8);
        if (ctrade_view(NULL, NULL) != 4 || ctrade_wait_ms() != 300000) strcpy_s(why, sizeof why, "2: 404");
        w850_err_res("auth_failed", 401, 0, &r);
        ctrade_set(&r, 12, 8);
        n0 = g_tr_dry_n;
        ctrade_kick(0);
        if (!why[0] && (ctrade_view(NULL, NULL) != 5 || g_tr_dry_n != n0)) strcpy_s(why, sizeof why, "2: Abruf trotz abgelehnter Anmeldung");
        show_page(P_CPILOT);
        pump();
        show_page(P_CTRADE);
        pump();
        if (!why[0] && g_tr_dry_n != n0 + 1) strcpy_s(why, sizeof why, "2: kein neuer Versuch beim Oeffnen der Seite");
        g_acc.have = 0;
        ctrade_reset();
        n0 = g_tr_dry_n;
        ctrade_kick(1);
        if (!why[0] && (ctrade_view(NULL, NULL) != 2 || g_tr_dry_n != n0)) strcpy_s(why, sizeof why, "2: ohne Konto");
        g_acc = accfx;
    }
    /* 3: Annehmen */
    if (!why[0]) {
        ctrade_reset();
        w850_res(0, &r);
        ctrade_set(&r, 12, 9);
        pump();
        if (!w850_vis(ID_CTR_ROW0 + 2) || w850_vis(ID_CTR_ROW0 + 3) || w850_vis(ID_CTR_NEXT) || !w850_vis(ID_CTR_ACCEPT) ||
            w850_en(ID_CTR_ACCEPT) || !w850_vis(ID_CTR_OWN0 + 1) || w850_vis(ID_CTR_OWN0 + 2))
            strcpy_s(why, sizeof why, "3: Bedienelemente (3 fremde, 2 eigene Angebote)");
    }
    if (!why[0]) {
        w850_click(ID_CTR_ROW0 + 1); /* Behemoth gegen Regal Dress N: kein eigener Regal Dress */
        if (w850_en(ID_CTR_ACCEPT)) strcpy_s(why, sizeof why, "3: Annehmen ohne passenden VT");
        w850_click(ID_CTR_ROW0 + 2); /* m-Vitzh gegen Vitzh: eigener Vitzh im Einsatz */
        if (!why[0] && w850_en(ID_CTR_ACCEPT)) strcpy_s(why, sizeof why, "3: Annehmen mit VT im Einsatz");
        w850_click(ID_CTR_ROW0); /* Prominence M3 gegen Quasar: eigener freier Quasar #4711 */
        if (!why[0] && !w850_en(ID_CTR_ACCEPT)) strcpy_s(why, sizeof why, "3: Annehmen gesperrt");
    }
    if (!why[0]) { /* Rueckfrage: Nein = nichts gesendet */
        dlg0 = g_dlg_count;
        g_dlg_auto = IDNO;
        w850_click(ID_CTR_ACCEPT);
        if (g_tr_sent_n != 0 || g_dlg_count != dlg0 + 1) _snprintf_s(why, sizeof why, _TRUNCATE, "3: Nein sendete (%d)", g_tr_sent_n);
        g_dlg_auto = IDYES;
        w850_click(ID_CTR_ACCEPT);
        if (!why[0] && (g_tr_sent_n != 1 || strcmp(g_tr_sent_op, "camp-trade-accept") != 0 ||
                        strcmp(g_tr_sent_a, "0123456789abcdef0123456789abcdef") != 0 || g_tr_sent_k != 4711))
            _snprintf_s(why, sizeof why, _TRUNCATE, "3: gesendet %d %s %s %d", g_tr_sent_n, g_tr_sent_op, g_tr_sent_a, g_tr_sent_k);
        w850_click(ID_CTR_ACCEPT); /* waehrend des Sendens gesperrt */
        if (!why[0] && g_tr_sent_n != 1) strcpy_s(why, sizeof why, "3: zweimal gesendet");
    }
    if (!why[0]) { /* 503: neu laden; Stand mit dem eigenen Quasar -> "nicht geklappt" */
        n0 = g_tr_dry_n;
        w850_err_res("server_busy", 503, 30, &r);
        ctrade_result(&r);
        if (ctrade_check_kind() == 0 || g_tr_dry_n != n0 + 1 || g_tr_sent_n != 1)
            _snprintf_s(why, sizeof why, _TRUNCATE, "3: 503 check %d neu geladen %d", ctrade_check_kind(), g_tr_dry_n - n0);
        w850_res(0, &r);
        ctrade_set(&r, 12, 10);
        if (!why[0] && (ctrade_check_kind() != 0 || strcmp(ctrade_msg(), LT("gui.ctr_chk_acc_no")) != 0))
            strcpy_s(why, sizeof why, "3: Meldung nach 503 ohne Tausch");
    }
    if (!why[0]) { /* 503, danach ist der Quasar weg -> "Tausch erledigt" */
        g_dlg_auto = IDYES;
        w850_click(ID_CTR_ROW0);
        if (!w850_en(ID_CTR_ACCEPT)) w850_click(ID_CTR_ROW0); /* Auswahl war noch gesetzt (Abwahl) */
        w850_click(ID_CTR_ACCEPT);
        w850_err_res("net", 0, 0, &r);
        ctrade_result(&r);
        w850_res(0, &r);
        r.b.vt[0].type = 12; /* statt Quasar #4711 jetzt die Prominence M3 aus dem Angebot */
        ctrade_set(&r, 12, 11);
        if (strcmp(ctrade_msg(), LT("gui.ctr_chk_acc_ok")) != 0) strcpy_s(why, sizeof why, "3: Meldung nach Netzfehler mit Tausch");
    }
    if (!why[0]) { /* klare Antworten */
        w850_status_res("no_offer", &r);
        ctrade_result(&r);
        if (strcmp(ctrade_msg(), LT("gui.ctr_st_no_offer")) != 0) strcpy_s(why, sizeof why, "3: Ablehnung no_offer");
        w850_err_res("rate_limited", 429, 20, &r);
        ctrade_result(&r);
        if (!why[0] && ctrade_check_kind() != 0) strcpy_s(why, sizeof why, "3: 429 gilt als unsicher");
    }
    /* 4: Zurueckziehen und neues Angebot */
    if (!why[0]) {
        ctrade_reset();
        w850_res(0, &r);
        ctrade_set(&r, 12, 12);
        pump();
        if (w850_en(ID_CTR_WITHDRAW)) strcpy_s(why, sizeof why, "4: Zurueckziehen ohne Auswahl");
        w850_click(ID_CTR_OWN0 + 1); /* geschlossenes Angebot */
        if (!why[0] && w850_en(ID_CTR_WITHDRAW)) strcpy_s(why, sizeof why, "4: Zurueckziehen eines geschlossenen Angebots");
        w850_click(ID_CTR_OWN0);
        if (!why[0] && !w850_en(ID_CTR_WITHDRAW)) strcpy_s(why, sizeof why, "4: Zurueckziehen gesperrt");
        n0 = g_tr_sent_n;
        g_dlg_auto = IDYES;
        w850_click(ID_CTR_WITHDRAW);
        if (!why[0] && (g_tr_sent_n != n0 + 1 || strcmp(g_tr_sent_op, "camp-trade-withdraw") != 0 ||
                        strcmp(g_tr_sent_a, "fedcba9876543210fedcba9876543210") != 0))
            _snprintf_s(why, sizeof why, _TRUNCATE, "4: Zurueckziehen gesendet %s %s", g_tr_sent_op, g_tr_sent_a);
        ctrade_busy_clear();
    }
    if (!why[0]) {
        HWND gv = ctl(ID_CTR_GIVE), wv = ctl(ID_CTR_WANT);
        /* frei: nur Quasar #4711 (Prominence M2 angeboten, Vitzh im Einsatz); Wunsch fuer 85: 60er und 85er Typen */
        if (!gv || !wv || ComboBox_GetCount(gv) != 1 || ComboBox_GetCount(wv) != 5 || !w850_en(ID_CTR_OFFER))
            _snprintf_s(why, sizeof why, _TRUNCATE, "4: Auswahl neues Angebot (%d / %d)", gv ? ComboBox_GetCount(gv) : -1,
                        wv ? ComboBox_GetCount(wv) : -1);
        n0 = g_tr_sent_n;
        g_dlg_auto = IDNO;
        w850_click(ID_CTR_OFFER);
        if (!why[0] && g_tr_sent_n != n0) strcpy_s(why, sizeof why, "4: Angebot trotz Nein");
        g_dlg_auto = IDYES;
        w850_click(ID_CTR_OFFER);
        if (!why[0] && (g_tr_sent_n != n0 + 1 || strcmp(g_tr_sent_op, "camp-trade-offer") != 0 ||
                        strcmp(g_tr_sent_a, "15:4711") != 0 || g_tr_sent_k != 11))
            _snprintf_s(why, sizeof why, _TRUNCATE, "4: Angebot gesendet %s %s %d", g_tr_sent_op, g_tr_sent_a, g_tr_sent_k);
        w850_status_res("ok", &r);
        ctrade_result(&r);
        if (!why[0] && strcmp(ctrade_msg(), LT("gui.ctr_ok_offer")) != 0) strcpy_s(why, sizeof why, "4: Meldung Angebot");
    }
    /* 5: Turn vorbei */
    if (!why[0]) {
        w850_res(1, &r);
        ctrade_set(&r, 12, 13);
        pump();
        if (w850_vis(ID_CTR_ROW0) || w850_vis(ID_CTR_ACCEPT) || w850_vis(ID_CTR_OFFER) || !w850_vis(ID_CTR_OWN0))
            strcpy_s(why, sizeof why, "5: Turn vorbei");
    }
    if (!why[0] && g_lcw_requests != req0) strcpy_s(why, sizeof why, "echtes Netz benutzt");
    /* zuruecksetzen */
    g_dlg_auto = 0;
    ctrade_reset();
    campme_reset();
    campw_reset();
    g_tr_dry = 0;
    g_cp_dry = 0;
    g_cw_dry = 0;
    g_tr_now_fix = 0;
    g_cp_now_fix = 0;
    g_hubl_dry = dry0;
    hub_lobby_fixture(-2);
    g_acc = acc0;
    g_acc_fixture = 0;
    g_acc_loaded = 0;
    g_acc_st_ok = 0;
    memset(&g_acc_st, 0, sizeof g_acc_st);
    g_loc_online = on0;
    g_onl_fix_srv = fs0;
    g_onl_fixture = fx0;
    g_o.shot = shot0;
    if (g_game != g0) loctab_set_game(g0);
    show_page(p0);
    pump();
    if (why[0]) {
        printf("FAIL 80h W850 Trade (Abruf nur dort, Zustaende, Annehmen/Zurueckziehen/Anbieten mit Rueckfrage, 503): %s\n", why);
        (*fail)++;
    } else {
        printf("PASS 80h W850 Trade (Abruf nur dort, Zustaende, Annehmen/Zurueckziehen/Anbieten mit Rueckfrage, 503)\n");
        (*pass)++;
    }
    fflush(stdout);
}
