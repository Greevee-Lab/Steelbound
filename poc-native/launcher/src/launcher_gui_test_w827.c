/* launcher_gui_test_w827.c - W827 KAMP-K40/K42: GUI-Selbsttest (Fall 78m) und Bildzustaende (--state camp_*) des
 * Kampagnen-Tabs (steelnet > Campaign). Laeuft im offenen Test-Fenster (ausserhalb des Bildschirms, ohne Fokus), nur
 * Attrappen (launcher_campwar_test.c), nie Netz, nie Kontodatei. Prueft:
 *  1 Reiter: Tabelle (Seiten, Bereich steelnet), Zwischentitel rueckt die Kampagnen-Reiter nach unten, alle Reiter
 *    im Fenster, nur im Bereich steelnet sichtbar, Klick waehlt die Seite;
 *  2 Abruf nur auf Situation / My pilot (Trockenlauf zaehlt), nie auf Trade/Transfer, nie echtes Netz;
 *  3 Knoepfe je Zustand: Open war map (Situation, steelnet an) oeffnet nur gezaehlt; ohne steelnet Weg in die
 *    Einstellungen; ohne Gamertag Weg zur Konto-Seite;
 *  4 Stand: Netzfehler nach gutem Stand behaelt ihn (Hinweis "zuletzt"), 404 ersetzt ihn (Leerzustand). */
#include "launcher_gui_int.h"
#include "launcher_campwar.h"
#include "loc_camp.h" /* LOCCAMP_ID_SEASON (Kampagne der Beispieldaten) */

/* W903: Bildzustaende aus den echten W880-Dateien (Zeitraffer): Index, Krieg, Hauptdatei je Zustand */
static int w903_bundle(const char *st, lcw_bundle_t *b)
{
    static const struct {
        const char *st, *index, *war, *main;
    } kW[] = {
        { "camp_live", "index_r1t4", "war1_r1t4_mid", "main_r1t4" },    /* laufende Woche mitten im Turn (Prognose) */
        { "camp_fields", "index_r1t4", "war1_r2t1", "main_r2t1" },    /* geteilte Zone, Woche mit Feldwechsel */
        { "camp_decided", "index_r1t4", "war1_r2t5", "main_r2t5" },     /* Regel b: entschieden, Konsolidierung */
        { "camp_lastturn", "index_r1t4", "war1_r2t7", "main_r2t5" },    /* entschieden, Kriegsende mit diesem Turn */
        { "camp_warend", "index_r2t8", "war2_r2t8", "main_r2t8" },      /* Kriegsende: War I vorbei, War II beginnt */
    };
    int k;
    size_t n;
    const char *js;
    if (strcmp(st, "camp_long") == 0) { /* W903 R1: lange Zonennamen, 9 Feldwechsel, 6 Befehle (Textaufbau) */
        char *t = lcw_fixture_w880_long();
        js = lcw_fixture_w880("index_r1t4", &n);
        b->st_war = lcw_parse_index_ex(js, n, "timelapse", &b->idx);
        if (b->st_war == LCW_OK) b->st_war = t ? lcw_parse_war(t, strlen(t), "timelapse", &b->war) : LCW_E_BAD;
        free(t);
        js = lcw_fixture_w880("main_r1t4", &n);
        b->st_main = lcw_parse_main(js, n, "timelapse", "", &b->main);
        return 1;
    }
    for (k = 0; k < (int)(sizeof kW / sizeof kW[0]); k++) {
        if (strcmp(st, kW[k].st) != 0) continue;
        js = lcw_fixture_w880(kW[k].index, &n);
        b->st_war = lcw_parse_index_ex(js, n, "timelapse", &b->idx);
        js = lcw_fixture_w880(kW[k].war, &n);
        if (b->st_war == LCW_OK) b->st_war = lcw_parse_war(js, n, "timelapse", &b->war);
        js = lcw_fixture_w880(kW[k].main, &n);
        b->st_main = lcw_parse_main(js, n, "timelapse", "", &b->main);
        return 1;
    }
    return 0;
}

static void w827_bundle(const char *st, lcw_bundle_t *b)
{
    const char *gt = strcmp(st, "camp_nogt") == 0 ? "" : "Kestrel";
    const char *js;
    int kind = strcmp(st, "camp_hq") == 0 ? 1 : strcmp(st, "camp_end") == 0 ? 2 : 0;
    memset(b, 0, sizeof *b);
    b->st_pilot = -1;
    b->war.live.change_reg = b->war.last.change_reg = -1;
    if (w903_bundle(st, b)) { /* W903: Feldermodell aus echten Exportdateien (camp_decided seit W903 auch) */
        return;
    }
    if (strcmp(st, "camp_net") == 0) { /* W908: ein Durchlauf gegen den lokalen Server (Testweg), ohne ihn Netzfehler */
        char camp[48], gt[64], host[64];
        int port;
        if (!lcw_test_api(host, sizeof host, &port)) {
            b->st_war = b->st_main = LCW_E_NET;
            return;
        }
        lcw_test_params(camp, sizeof camp, gt, sizeof gt);
        lcw_cache_clear();
        lcw_load_all(camp, gt, GetTickCount64(), b);
        return;
    }
    if (strcmp(st, "camp_none") == 0) {
        b->st_war = b->st_main = LCW_E_NONE;
        return;
    }
    if (strcmp(st, "camp_err") == 0) {
        b->st_war = b->st_main = LCW_E_NET;
        return;
    }
    if (strcmp(st, "camp_bad") == 0) {
        b->st_war = LCW_E_BAD;
        b->st_main = LCW_E_BIG;
        return;
    }
    js = lcw_fixture_war(kind);
    b->st_war = lcw_parse_war(js, strlen(js), LOCCAMP_ID_SEASON, &b->war);
    js = lcw_fixture_main();
    b->st_main = lcw_parse_main(js, strlen(js), LOCCAMP_ID_SEASON, gt, &b->main);
    if (b->st_main == LCW_OK && b->main.me_found) {
        js = lcw_fixture_pilot();
        b->st_pilot = lcw_parse_pilot(js, strlen(js), LOCCAMP_ID_SEASON, b->main.me_slug, &b->pilot);
    }
    if (strcmp(st, "camp_one") == 0) { /* W877: alle Zaehler auf 1 (Einzahl-Bild) */
        int k;
        b->main.me_sorties = b->main.me_wins = b->main.me_kills = 1;
        b->war.battles = b->war.pilots = 1;
        if (!b->war.has_live) b->war.weeks = 1;
        for (k = 0; k < b->pilot.nvt; k++) b->pilot.vt[k].driven = b->pilot.vt[k].wins = 1;
    }
}

/* Attrappen fuer Bilder: steelnet an (bzw. aus bei camp_off), Konto mit Gamertag "Kestrel" (camp_nogt ohne),
 * Lobbyliste mit zwei Xbox-Live-Sessions, Kampagnendaten aus den Beispieldateien. */
void w827_shot_state(const char *st)
{
    lcw_bundle_t b;
    if (strncmp(st, "camp_", 5) != 0) {
        return;
    }
    g_onl_fix_srv = 1;
    g_onl_fixture = 1;
    g_loc_online = strcmp(st, "camp_off") != 0;
    acc_fixture(1, 1, 1, 0, 0);
    strcpy_s(g_acc_st.gamertag, sizeof g_acc_st.gamertag, strcmp(st, "camp_nogt") == 0 ? "" : "Kestrel");
    if (strcmp(st, "camp_net") == 0) { /* W908: Gamertag des Testwegs (SB_CAMPWAR_GAMERTAG) */
        char camp[48], gt[64];
        /* R1: in 64 Byte lesen; laenger als ein Gamertag (15 Byte) -> keiner statt abgeschnitten */
        lcw_test_params(camp, sizeof camp, gt, sizeof gt);
        strcpy_s(g_acc_st.gamertag, sizeof g_acc_st.gamertag, strlen(gt) < sizeof g_acc_st.gamertag ? gt : "");
    }
    hub_lobby_fixture(2);
    campw_reset();
    w827_bundle(st, &b);
    campw_set(&b, 12, 5);
    w839_shot_state(st); /* W839: eigene Kampagnendaten (Claims, Hangar, Uebertrag) */
    w850_shot_state(st); /* W850: Handel (camp_trade*) */
    netm_sync_ui();
    ui_refresh_visibility();
    redraw_all();
}

static int w827_vis(int id)
{
    HWND h = ctl(id);
    return h && IsWindowVisible(h);
}

__declspec(noinline) void w827_gui_selftest(int *pass, int *fail)
{
    char why[300] = "";
    int g0 = g_game, p0 = g_page, on0 = g_loc_online, fs0 = g_onl_fix_srv, fx0 = g_onl_fixture, shot0 = g_o.shot;
    int dry0 = g_hubl_dry, k, n0, st, nreg, stale;
    long req0 = g_lcw_requests;
    lacc_store_t acc0 = g_acc;
    lcw_bundle_t b;
    RECT cr;
    g_o.shot = 2;
    g_cw_dry = 1;
    g_cw_dry_n = 0;
    g_cw_open_n = 0;
    g_hubl_dry = 1;
    w827_shot_state("camp_ok");
    /* 1: Reiter */
    for (k = 0; k < 4 && !why[0]; k++) {
        int p = hub_tab_page(ID_HUBNAV0 + 2 + k);
        if (p != P_CWAR + k || hub_area_of(p) != HUB_NET || !camp_page(p))
            _snprintf_s(why, sizeof why, _TRUNCATE, "1: Reiter %d -> Seite %d (Bereich %d)", k, p, hub_area_of(p));
    }
    if (!why[0]) {
        uictl_t *info = ui_find(ID_HUBNAV0 + 1), *war = ui_find(ID_HUBNAV0 + 2), *last = ui_find(ID_HUBNAV0 + 5);
        GetClientRect(g_hwnd, &cr);
        if (!info || !war || !last || war->y < info->y + 44 + 20 || SX(last->y + last->h_) > cr.bottom)
            strcpy_s(why, sizeof why, "1: Lage der Reiter (Zwischentitel / Fenster)");
    }
    if (!why[0]) {
        show_page(P_PLAY);
        pump();
        if (w827_vis(ID_HUBNAV0 + 2)) strcpy_s(why, sizeof why, "1: Kampagnen-Reiter im Spielbereich sichtbar");
    }
    if (!why[0]) {
        show_page(P_NETI);
        pump();
        on_command(ID_HUBNAV0 + 3, BN_CLICKED);
        pump();
        if (g_page != P_CPILOT || !w827_vis(ID_HUBNAV0 + 2) || !w827_vis(ID_HUBNAV0 + 5))
            _snprintf_s(why, sizeof why, _TRUNCATE, "1: Klick My pilot -> Seite %d", g_page);
    }
    /* 2: Abruf nur auf den Datenseiten (Trockenlauf), nie echtes Netz */
    if (!why[0]) {
        campw_reset();
        g_cw_dry_n = 0;
        show_page(P_CTRADE);
        pump();
        show_page(P_CXFER);
        pump();
        n0 = g_cw_dry_n;
        show_page(P_CWAR);
        pump();
        if (n0 != 0 || g_cw_dry_n != 1) _snprintf_s(why, sizeof why, _TRUNCATE, "2: Abrufe Trade/Transfer %d, Situation %d", n0, g_cw_dry_n);
        show_page(P_CPILOT);
        pump();
        if (!why[0] && g_cw_dry_n != 1) _snprintf_s(why, sizeof why, _TRUNCATE, "2: zweiter Abruf vor Ablauf (%d)", g_cw_dry_n);
        if (!why[0] && g_lcw_requests != req0) strcpy_s(why, sizeof why, "2: echtes Netz benutzt");
    }
    /* 3: Knoepfe je Zustand */
    if (!why[0]) {
        w827_shot_state("camp_ok");
        show_page(P_CWAR);
        pump();
        if (!w827_vis(ID_CAMP_WEB) || w827_vis(ID_CAMP_GOOPT) || w827_vis(ID_CAMP_GOACC))
            strcpy_s(why, sizeof why, "3: Situation mit steelnet: Knoepfe");
        on_command(ID_CAMP_WEB, BN_CLICKED);
        if (!why[0] && g_cw_open_n != 1) strcpy_s(why, sizeof why, "3: Open war map nicht (gezaehlt) geoeffnet");
    }
    if (!why[0]) {
        w827_shot_state("camp_nogt");
        show_page(P_CPILOT);
        pump();
        if (!w827_vis(ID_CAMP_GOACC) || w827_vis(ID_CAMP_WEB)) strcpy_s(why, sizeof why, "3: My pilot ohne Gamertag");
        w827_shot_state("camp_ok");
        show_page(P_CPILOT);
        pump();
        if (!why[0] && w827_vis(ID_CAMP_GOACC)) strcpy_s(why, sizeof why, "3: Konto-Knopf trotz Gamertag");
    }
    if (!why[0]) {
        w827_shot_state("camp_off");
        show_page(P_CWAR);
        pump();
        if (!w827_vis(ID_CAMP_GOOPT) || w827_vis(ID_CAMP_WEB)) strcpy_s(why, sizeof why, "3: ohne steelnet");
        show_page(P_CTRADE);
        pump();
        /* W850: Trade hat eigene Daten (wie Transfer): ohne steelnet der Weg in die Einstellungen */
        if (!why[0] && !w827_vis(ID_CAMP_GOOPT)) strcpy_s(why, sizeof why, "3: Einstellungen-Knopf fehlt auf Trade");
    }
    /* 5 (W903 R1, Befund 1): Lage mit 40-Byte-Zonennamen, 9 Feldwechseln und 6 Befehlen zeichnen - vorher CRT-Abbruch
     * in takes_text (strcat_s auf vollem Puffer); danach steht die Seite mit dem gelesenen Krieg */
    if (!why[0]) {
        w827_shot_state("camp_long");
        show_page(P_CWAR);
        pump();
        redraw_all();
        pump();
        st = campw_view(&nreg, &stale);
        if (st != LCW_OK || nreg != 11) _snprintf_s(why, sizeof why, _TRUNCATE, "5: camp_long: st %d nreg %d", st, nreg);
    }
    /* 4: Stand bei Fehlern */
    if (!why[0]) {
        w827_shot_state("camp_ok");
        w827_bundle("camp_err", &b);
        campw_set(&b, 12, 6);
        st = campw_view(&nreg, &stale);
        if (st != LCW_OK || nreg != 11 || !stale) _snprintf_s(why, sizeof why, _TRUNCATE, "4: Netzfehler: st %d nreg %d stale %d", st, nreg, stale);
        w827_bundle("camp_none", &b);
        campw_set(&b, 12, 7);
        st = campw_view(&nreg, &stale);
        if (!why[0] && (st != LCW_E_NONE || nreg != 0 || stale))
            _snprintf_s(why, sizeof why, _TRUNCATE, "4: 404: st %d nreg %d stale %d", st, nreg, stale);
    }
    if (!why[0] && g_lcw_requests != req0) strcpy_s(why, sizeof why, "echtes Netz benutzt");
    /* zuruecksetzen */
    campw_reset();
    campme_reset(); /* W839 */
    g_cp_now_fix = 0;
    g_cw_dry = 0;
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
        printf("FAIL 78m W827 Kampagnen-Tab (Reiter, Abruf nur auf Datenseiten, Knoepfe, Stand bei Fehlern): %s\n", why);
        (*fail)++;
    } else {
        printf("PASS 78m W827 Kampagnen-Tab (Reiter, Abruf nur auf Datenseiten, Knoepfe, Stand bei Fehlern)\n");
        (*pass)++;
    }
    fflush(stdout);
}
