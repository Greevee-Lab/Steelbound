/* launcher_gui_test_w839.c - W839 KAMP-K40b: GUI-Selbsttest (Fall 79i) und Bildzustaende (--state camp_*) fuer
 * My pilot (Claims, Scheine, Hangar, Kaufstand) und Transfer (Uebertrag). Laeuft im offenen Test-Fenster (ausserhalb
 * des Bildschirms, ohne Fokus), nur Attrappen (lcp_fixture), nie Netz, nie Kontodatei. Prueft:
 *  1 Abruf nur auf My pilot / Transfer (Trockenlauf zaehlt), nicht auf Situation/Trade, hoechstens einmal je Minute;
 *  2 Zustaende: Daten, off/unavailable/no_player, 429 (behaelt den Stand, wartet >= 60 s), Dienst ohne Aktion (5 min),
 *    abgelehnte Anmeldung (kein Abruf bis zum naechsten Oeffnen), ohne Konto (kein Abruf);
 *  3 Transfer: Schalter je Kandidat, Senden erst mit gueltiger Auswahl, Grenzen, Rueckfrage (Nein = nichts gesendet),
 *    "nichts uebertragen" nur nach ausdruecklichem Ja, nach 503 neu laden statt erneut senden, Ergebnis danach;
 *  4 Hinweis-Symbol: Transfer bei offenem Uebertrag, My pilot bei ungesehenem Schein (weg nach dem Ansehen). */
#include "launcher_gui_int.h"
#include "launcher_campwar.h"
#include "launcher_camppilot.h"

#define W839_NOW 1800000000LL /* feste Uhrzeit fuer Bilder/Test (Beispiele relativ dazu) */

static void w839_res(int kind, lcp_res_t *r)
{
    char buf[16384];
    memset(r, 0, sizeof *r);
    lcp_fixture(kind, W839_NOW, buf, sizeof buf);
    r->ok = lcp_parse(buf, strlen(buf), &r->p) == 0;
    r->http = 200;
}

static void w839_state_res(const char *state, lcp_res_t *r)
{
    char buf[400];
    memset(r, 0, sizeof *r);
    _snprintf_s(buf, sizeof buf, _TRUNCATE, "{\"ok\": true, \"state\": \"%s\", \"carryover\": null}", state);
    r->ok = lcp_parse(buf, strlen(buf), &r->p) == 0;
    r->http = 200;
}

static void w839_err_res(const char *err, int http, int retry, lcp_res_t *r)
{
    memset(r, 0, sizeof *r);
    strcpy_s(r->error, sizeof r->error, err);
    r->http = http;
    r->retry_after = retry;
    r->p.state = LCP_ST_UNAVAILABLE;
}

/* Bildzustaende (aus w827_shot_state): Standard = laufender Turn mit Daten; camp_xfer_* = Uebertrag; camp_cp_* =
 * Leer-/Fehlerzustaende der eigenen Daten. */
void w839_shot_state(const char *st)
{
    lcp_res_t r;
    static const int kSelOpen[] = { 0, 4 }, kSelWarn[] = { 0, 1, 2, 3 };
    g_cp_now_fix = W839_NOW;
    campme_reset();
    if (strcmp(st, "camp_off") == 0) return;
    if (strcmp(st, "camp_xfer_open") == 0 || strcmp(st, "camp_xfer_warn") == 0) w839_res(1, &r);
    else if (strcmp(st, "camp_xfer_done") == 0) w839_res(2, &r);
    else if (strcmp(st, "camp_xfer_auto") == 0) w839_res(3, &r);
    else if (strcmp(st, "camp_cp_off") == 0) w839_state_res("off", &r);
    else if (strcmp(st, "camp_cp_unavail") == 0) w839_state_res("unavailable", &r);
    else if (strcmp(st, "camp_cp_noplayer") == 0 || strcmp(st, "camp_nogt") == 0 || strcmp(st, "camp_none") == 0)
        w839_state_res("no_player", &r);
    else if (strcmp(st, "camp_cp_suspended") == 0) w839_state_res("suspended", &r);
    else if (strcmp(st, "camp_cp_rulesoff") == 0) w839_state_res("rules_off", &r);
    else if (strcmp(st, "camp_cp_rate") == 0) w839_err_res("rate_limited", 429, 15, &r);
    else if (strcmp(st, "camp_cp_oldsrv") == 0) w839_err_res("not_found", 404, 0, &r);
    else if (strcmp(st, "camp_cp_auth") == 0) w839_err_res("auth_failed", 401, 0, &r);
    else if (strcmp(st, "camp_err") == 0) w839_err_res("net", 0, 0, &r);
    else if (strcmp(st, "camp_bad") == 0) w839_err_res("bad", 200, 0, &r);
    else if (strcmp(st, "camp_cp_noacc") == 0) {
        g_acc.have = 0;
        w839_err_res("no_account", 0, 0, &r);
    } else w839_res(0, &r);
    campme_set(&r, 12, 5);
    if (strcmp(st, "camp_cp_stale") == 0) { /* guter Stand, danach Netzfehler */
        w839_err_res("net", 0, 0, &r);
        campme_set(&r, 12, 6);
    }
    if (strcmp(st, "camp_xfer_open") == 0) campme_select(kSelOpen, 2);
    if (strcmp(st, "camp_xfer_warn") == 0) campme_select(kSelWarn, 4);
    if (strcmp(st, "camp_xfer_done") == 0) { /* Meldung nach dem Senden (wie nach dem Neuladen) */
        lcp_res_t ok;
        memset(&ok, 0, sizeof ok);
        ok.ok = 1;
        strcpy_s(ok.status, sizeof ok.status, "ok");
        campx_result(&ok);
        campme_set(&r, 12, 5);
    }
}

static int w839_vis(int id)
{
    HWND h = ctl(id);
    return h && IsWindowVisible(h);
}

static int w839_en(int id)
{
    HWND h = ctl(id);
    return h && IsWindowVisible(h) && IsWindowEnabled(h);
}

static void w839_click(int id)
{
    on_command(id, BN_CLICKED);
    pump();
}

__declspec(noinline) void w839_gui_selftest(int *pass, int *fail)
{
    char why[300] = "";
    int g0 = g_game, p0 = g_page, on0 = g_loc_online, fs0 = g_onl_fix_srv, fx0 = g_onl_fixture, shot0 = g_o.shot;
    int dry0 = g_hubl_dry, n0, kind, stale, state, nsel, dlg0;
    long req0 = g_lcw_requests;
    lacc_store_t acc0 = g_acc, accfx;
    lcp_res_t r;
    g_o.shot = 2;
    g_cw_dry = 1;
    g_hubl_dry = 1;
    g_cp_dry = 1;
    g_cx_sent_n = 0;
    w827_shot_state("camp_ok"); /* steelnet an, Konto mit Gamertag, Beispieldaten (ruft w839_shot_state) */
    accfx = g_acc;
    /* 1: Abruf nur auf My pilot / Transfer */
    campme_reset();
    g_cp_dry_n = 0;
    show_page(P_CWAR);
    pump();
    show_page(P_CTRADE);
    pump();
    n0 = g_cp_dry_n;
    show_page(P_CPILOT);
    pump();
    if (n0 != 0 || g_cp_dry_n != 1) _snprintf_s(why, sizeof why, _TRUNCATE, "1: Abrufe Situation/Trade %d, My pilot %d", n0, g_cp_dry_n);
    show_page(P_CXFER);
    pump();
    if (!why[0] && g_cp_dry_n != 1) _snprintf_s(why, sizeof why, _TRUNCATE, "1: zweiter Abruf vor Ablauf (%d)", g_cp_dry_n);
    if (!why[0] && (!campme_kick(1) || g_cp_dry_n != 2)) strcpy_s(why, sizeof why, "1: erzwungenes Neuladen");
    /* 2: Zustaende */
    if (!why[0]) {
        show_page(P_CPILOT);
        pump();
        w839_res(0, &r);
        campme_set(&r, 12, 5);
        redraw_all();
        pump();
        kind = campme_view(&stale, &state, NULL);
        if (kind != 1 || state != LCP_ST_OK || stale) _snprintf_s(why, sizeof why, _TRUNCATE, "2: Daten kind %d state %d", kind, state);
        w839_err_res("rate_limited", 429, 15, &r);
        campme_set(&r, 12, 6);
        kind = campme_view(&stale, &state, NULL);
        if (!why[0] && (kind != 1 || !stale || state != LCP_ST_OK || campme_wait_ms() < 60000))
            _snprintf_s(why, sizeof why, _TRUNCATE, "2: 429 mit Stand: kind %d stale %d wait %llu", kind, stale, campme_wait_ms());
    }
    if (!why[0]) {
        static const char *const kSt[] = { "off", "unavailable", "no_player", "suspended", "rules_off" };
        int k;
        for (k = 0; k < 5 && !why[0]; k++) {
            w839_state_res(kSt[k], &r);
            campme_set(&r, 12, 7);
            redraw_all();
            pump();
            kind = campme_view(&stale, &state, NULL);
            if (kind != 1 || stale || state == LCP_ST_OK) _snprintf_s(why, sizeof why, _TRUNCATE, "2: %s kind %d", kSt[k], kind);
        }
        if (!why[0] && campme_wait_ms() != 60000) strcpy_s(why, sizeof why, "2: Abstand nach rules_off");
        w839_state_res("off", &r);
        campme_set(&r, 12, 7);
        if (!why[0] && campme_wait_ms() != 300000) strcpy_s(why, sizeof why, "2: off fragt nicht erst nach 5 min");
    }
    if (!why[0]) {
        campme_reset();
        w839_err_res("rate_limited", 429, 0, &r);
        campme_set(&r, 12, 8);
        if (campme_view(NULL, NULL, NULL) != 3) strcpy_s(why, sizeof why, "2: 429 ohne Stand");
        w839_err_res("not_found", 404, 0, &r);
        campme_set(&r, 12, 8);
        if (!why[0] && (campme_view(NULL, NULL, NULL) != 4 || campme_wait_ms() != 300000)) strcpy_s(why, sizeof why, "2: 404");
        w839_err_res("auth_failed", 401, 0, &r);
        campme_set(&r, 12, 8);
        n0 = g_cp_dry_n;
        campme_kick(0);
        if (!why[0] && (campme_view(NULL, NULL, NULL) != 5 || g_cp_dry_n != n0)) strcpy_s(why, sizeof why, "2: Abruf trotz abgelehnter Anmeldung");
        show_page(P_CXFER);
        pump();
        if (!why[0] && g_cp_dry_n != n0 + 1) strcpy_s(why, sizeof why, "2: kein neuer Versuch beim Oeffnen der Seite");
        g_acc.have = 0;
        campme_reset();
        n0 = g_cp_dry_n;
        campme_kick(1);
        if (!why[0] && (campme_view(NULL, NULL, NULL) != 2 || g_cp_dry_n != n0)) strcpy_s(why, sizeof why, "2: ohne Konto");
        g_acc = accfx;
    }
    /* 3: Transfer */
    if (!why[0]) {
        campme_reset();
        show_page(P_CXFER);
        pump();
        w839_res(1, &r);
        campme_set(&r, 12, 9);
        pump();
        if (!w839_vis(ID_CXF_ROW0) || !w839_vis(ID_CXF_ROW0 + 7) || !w839_vis(ID_CXF_NEXT) || !w839_vis(ID_CXF_SEND) ||
            w839_en(ID_CXF_SEND) || !w839_en(ID_CXF_NONE))
            strcpy_s(why, sizeof why, "3: Bedienelemente bei offenem Uebertrag");
    }
    if (!why[0]) {
        w839_click(ID_CXF_ROW0);     /* Colt */
        w839_click(ID_CXF_ROW0 + 4); /* Sheepdog */
        campme_view(NULL, NULL, &nsel);
        if (nsel != 2 || !w839_en(ID_CXF_SEND)) _snprintf_s(why, sizeof why, _TRUNCATE, "3: Auswahl 2 (nsel %d)", nsel);
        w839_click(ID_CXF_ROW0 + 1);
        w839_click(ID_CXF_ROW0 + 2);
        w839_click(ID_CXF_ROW0 + 3); /* 4 Gen 1 */
        if (!why[0] && w839_en(ID_CXF_SEND)) strcpy_s(why, sizeof why, "3: Senden trotz 4 Gen 1");
        w839_click(ID_CXF_ROW0 + 3);
        if (!why[0] && !w839_en(ID_CXF_SEND)) strcpy_s(why, sizeof why, "3: Senden bei 3 + 1 gesperrt");
        w839_click(ID_CXF_NEXT);
        if (!why[0] && (!w839_vis(ID_CXF_ROW0) || w839_vis(ID_CXF_ROW0 + 1))) strcpy_s(why, sizeof why, "3: Seite 2 (1 Kandidat)");
        w839_click(ID_CXF_PREV);
    }
    if (!why[0]) { /* Rueckfrage: Nein = nichts gesendet; "nichts" nur mit Ja */
        dlg0 = g_dlg_count;
        g_dlg_auto = IDNO;
        w839_click(ID_CXF_NONE);
        w839_click(ID_CXF_SEND);
        if (g_cx_sent_n != 0 || g_dlg_count != dlg0 + 2) _snprintf_s(why, sizeof why, _TRUNCATE, "3: Nein sendete (%d, Dialoge %d)", g_cx_sent_n, g_dlg_count - dlg0);
        g_dlg_auto = IDYES;
        w839_click(ID_CXF_SEND);
        if (!why[0] && (g_cx_sent_n != 1 || g_cx_sent_none || strcmp(g_cx_sent_picks, "27:12,26:31,31:8,23:3") != 0))
            _snprintf_s(why, sizeof why, _TRUNCATE, "3: gesendet %d none %d picks %s", g_cx_sent_n, g_cx_sent_none, g_cx_sent_picks);
        w839_click(ID_CXF_SEND); /* waehrend des Sendens gesperrt */
        if (!why[0] && g_cx_sent_n != 1) strcpy_s(why, sizeof why, "3: zweimal gesendet");
    }
    if (!why[0]) { /* 503: nicht erneut senden, sondern neu laden; Stand ohne Entscheidung -> "nicht gespeichert" */
        n0 = g_cp_dry_n;
        w839_err_res("server_busy", 503, 30, &r);
        campx_result(&r);
        if (campme_check_flag() != 2 || g_cp_dry_n != n0 + 1 || g_cx_sent_n != 1)
            _snprintf_s(why, sizeof why, _TRUNCATE, "3: 503 check %d neu geladen %d", campme_check_flag(), g_cp_dry_n - n0);
        w839_res(1, &r);
        campme_set(&r, 12, 10);
        if (!why[0] && (campme_check_flag() != 0 || strcmp(campme_msg(), LT("gui.cxf_msg_unsaved")) != 0))
            strcpy_s(why, sizeof why, "3: Meldung nach 503 ohne Buchung");
    }
    if (!why[0]) { /* "nichts uebertragen" ausdruecklich, danach gebucht -> Ergebnis */
        w839_click(ID_CXF_NONE);
        if (g_cx_sent_n != 2 || !g_cx_sent_none || g_cx_sent_picks[0]) strcpy_s(why, sizeof why, "3: nichts uebertragen");
        memset(&r, 0, sizeof r);
        r.ok = 1;
        strcpy_s(r.status, sizeof r.status, "ok");
        campx_result(&r);
        w839_res(2, &r);
        campme_set(&r, 12, 11);
        pump();
        if (!why[0] && (strcmp(campme_msg(), LT("gui.cxf_msg_saved")) != 0 || w839_vis(ID_CXF_ROW0) || w839_vis(ID_CXF_SEND)))
            strcpy_s(why, sizeof why, "3: Ergebnis nach dem Senden");
        memset(&r, 0, sizeof r);
        r.ok = 1;
        strcpy_s(r.status, sizeof r.status, "decided");
        campx_result(&r);
        if (!why[0] && strcmp(campme_msg(), LT("gui.cxf_st_decided")) != 0) strcpy_s(why, sizeof why, "3: Ablehnung decided");
    }
    /* 4: Hinweis-Symbol */
    if (!why[0]) {
        w839_res(1, &r);
        campme_set(&r, 12, 12);
        if (!camp_tab_badge(P_CXFER)) strcpy_s(why, sizeof why, "4: Transfer ohne Hinweis bei offenem Uebertrag");
        w839_res(2, &r);
        campme_set(&r, 12, 12);
        if (!why[0] && camp_tab_badge(P_CXFER)) strcpy_s(why, sizeof why, "4: Transfer-Hinweis nach der Wahl");
        campme_reset();
        show_page(P_CXFER);
        pump();
        w839_res(0, &r);
        campme_set(&r, 12, 13);
        if (!why[0] && !camp_tab_badge(P_CPILOT)) strcpy_s(why, sizeof why, "4: My pilot ohne Hinweis bei neuem Schein");
        show_page(P_CPILOT);
        pump();
        if (!why[0] && camp_tab_badge(P_CPILOT)) strcpy_s(why, sizeof why, "4: Hinweis bleibt nach dem Ansehen");
        if (!why[0] && camp_tab_badge(P_CWAR)) strcpy_s(why, sizeof why, "4: Hinweis auf Situation");
    }
    if (!why[0] && g_lcw_requests != req0) strcpy_s(why, sizeof why, "echtes Netz benutzt");
    /* zuruecksetzen */
    g_dlg_auto = 0;
    campme_reset();
    campw_reset();
    g_cp_dry = 0;
    g_cw_dry = 0;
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
    if (!why[0]) { /* W877: Einzahl bei genau 1, Mehrzahl bei 0 und 2 (je Substantiv) */
        static const char *const kMany[6] = { "gui.cw_u_battles", "gui.cw_u_wins", "gui.cw_u_kills",
                                              "gui.cw_u_pilots", "gui.cw_u_weeks", "gui.cw_u_vts" };
        static const char *const kOne[6] = { "gui.cw_u_battles_1", "gui.cw_u_wins_1", "gui.cw_u_kills_1",
                                             "gui.cw_u_pilots_1", "gui.cw_u_weeks_1", "gui.cw_u_vts_1" };
        int k, n;
        for (k = 0; k < 6 && !why[0]; k++) {
            for (n = 0; n < 3 && !why[0]; n++) {
                char got[64], want[64];
                camp_count(got, sizeof got, kMany[k], kOne[k], n);
                _snprintf_s(want, sizeof want, _TRUNCATE, LT(n == 1 ? kOne[k] : kMany[k]), n);
                if (strcmp(got, want) != 0 || strchr(got, '%') || strcmp(LT(kOne[k]), LT(kMany[k])) == 0)
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W877 Einzahl/Mehrzahl %s n=%d '%s'", kMany[k], n, got);
            }
        }
    }
    if (why[0]) {
        printf("FAIL 79i W839 My pilot/Transfer (Abruf nur dort, Zustaende, Auswahl, Rueckfrage, 503, Hinweis): %s\n", why);
        (*fail)++;
    } else {
        printf("PASS 79i W839 My pilot/Transfer (Abruf nur dort, Zustaende, Auswahl, Rueckfrage, 503, Hinweis)\n");
        (*pass)++;
    }
    fflush(stdout);
}
