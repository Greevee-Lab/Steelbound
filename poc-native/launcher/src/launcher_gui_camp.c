/* launcher_gui_camp.c - W827 KAMP-K40/K42: Kampagnen-Tab im Launcher (Bereich steelnet, Reiter unter "Campaign").
 *
 * Unterseiten (Tabelle kTabsNet in launcher_gui_hub.c): Situation (P_CWAR: WAR-Karte kompakt aus war/<n>/war.json,
 * Stand des Turns, aktive Piloten je Seite und offene Kampagnen-Lobbys), My pilot (P_CPILOT: Gefechte, VTs,
 * Seite aus dem oeffentlichen Profil), Trade (P_CTRADE) und Transfer (P_CXFER).
 * Warum im Bereich steelnet und nicht als weiterer Punkt der LoC-Leiste: die Leiste ist mit offenem Multiplayer
 * bis zur Fensterhoehe belegt (W665, WIN_H 696); steelnet ist der Online-Bereich von LoC und zeigt die Lobbyliste
 * schon (W470/W472).
 *
 * Daten: launcher_campwar.c (einzige Stelle mit dem Exportformat). Netz nur im echten Fensterbetrieb (g_snp_live),
 * nur Stufe steelnet (hub_net_ready), nur solange Situation oder My pilot sichtbar ist, hoechstens jede Minute ein
 * Durchlauf (Dateien 120 s im Zwischenspeicher, Fehler 60 s). Bilder/Selbsttest nie Netz (g_cw_dry zaehlt nur,
 * Attrappen ueber campw_set). Bei Netzfehlern bleibt der letzte gute Stand sichtbar (mit Hinweis). Keine Namen oder
 * Adressen im Log. Ohne Daten erscheinen klare Leerzustaende, nie Platzhalterzahlen.
 *
 * W839: Claims, Bezugsscheine, Hangar und Kaufstand (unter "My pilot") sowie die Seite Transfer kommen aus den
 * eigenen Kampagnendaten der Konto-API (launcher_gui_campme.c, angemeldet). W850: Trade = Handel der eigenen Seite
 * (launcher_gui_camptrade.c, angemeldet). */
#include "launcher_gui_int.h"
#include "launcher_campwar.h"
#include "loc_camp.h" /* LOCCAMP_ID_SEASON / LOCCAMP_ID_TEST */

#define WM_APP_CAMPW (WM_APP + 82)
#define CAMPW_TIMER 827
#define CAMPW_TICK_MS 5000
#define CAMPW_POLL_MS 60000 /* hoechstens ein Durchlauf je Minute (Dateien frisch aus dem Zwischenspeicher) */

/* Lage der Karten (logische Pixel, Inhalt CX0/CY0, unten frei bis zur Fussleiste) */
#define CW_MAP_H 300
#define CW_LOW_Y (CY0 + CW_MAP_H + 12)
#define CW_LOW_H 220
#define CW_COLS 4
#define CW_COL_GAP 12
#define CW_COL_W ((CW - 36 - (CW_COLS - 1) * CW_COL_GAP) / CW_COLS)
#define CW_ROW 24
#define CW_ROWS_Y (CY0 + 76 + 30)
#define CW_ROWS_MAX ((CY0 + CW_MAP_H - 12 - CW_ROWS_Y) / CW_ROW)
#define CP_CARD_H 200 /* W839: darunter Claims/Scheine/Hangar/Kaufstand (launcher_gui_campme.c CP_TOP_H) */
#define CAMP_KV_W 170

typedef struct {
    HWND h;
    int gen;
    char camp[LCW_ID_CAP];
    char gt[LACC_GT_CAP];
    lcw_bundle_t b;
} campw_job_t;

static lcw_bundle_t g_cw;     /* angezeigter Stand */
static int g_cw_have;         /* 1 = mindestens ein Ergebnis da (sonst "wird geladen") */
static int g_cw_stale;        /* 1 = letzter Abruf scheiterte, gezeigt wird der vorige Stand */
static SYSTEMTIME g_cw_when;  /* Zeitpunkt des angezeigten Stands */
static int g_cw_busy, g_cw_gen;
static ULONGLONG g_cw_t0;     /* letzter Anstoss (0 = noch keiner) */
static char g_cw_gt_used[LACC_GT_CAP]; /* Gamertag des letzten Durchlaufs (neu da -> sofort neu holen) */
int g_cw_open_n;              /* Selbsttest/Bilder: Webseite "geoeffnet" (gezaehlt statt Browser) */

int camp_page(int p)
{
    return p >= P_CWAR && p <= P_CXFER;
}

static int camp_data_page(int p)
{
    return p == P_CWAR || p == P_CPILOT;
}

static const char *camp_id(void)
{
    return camp_sel() ? LOCCAMP_ID_TEST : LOCCAMP_ID_SEASON;
}

/* Gamertag aus dem letzten Kontostatus (leer = keiner bzw. Status unbekannt) */
static const char *camp_gt(void)
{
    return g_acc.have && g_acc_st_ok && g_acc_st.gamertag[0] ? g_acc_st.gamertag : "";
}

COLORREF camp_side_color(int side)
{
    switch (side) { /* Seitenfarben der Kampagnenseite (steelcore-web style.css, dunkles Thema) */
    case LCW_HSD: return RGB(0xCC, 0x4A, 0x40);
    case LCW_PRF: return RGB(0x3B, 0x8C, 0xE0);
    case LCW_RB: return RGB(0x4F, 0xB3, 0x6E);
    default: return RGB(0x80, 0x88, 0x94);
    }
}

/* W877: Zahl mit Substantiv; n == 1 nimmt den Einzahl-Schluessel (beide als Literale, damit lang_check sie findet) */
void camp_count(char *buf, size_t size, const char *many, const char *one, int n)
{
    _snprintf_s(buf, size, _TRUNCATE, LT(n == 1 ? one : many), n);
}

static const char *side_name(int side)
{
    return side > 0 ? lcw_side_short(side) : LT("gui.cw_neutral");
}

/* ------------------------------------------------------------------ */
/* Abruf                                                               */
/* ------------------------------------------------------------------ */
static DWORD WINAPI campw_thread(LPVOID p)
{
    campw_job_t *j = (campw_job_t *)p;
    lcw_load_all(j->camp, j->gt, GetTickCount64(), &j->b);
    if (!PostMessageW(j->h, WM_APP_CAMPW, (WPARAM)j->gen, (LPARAM)j)) {
        free(j);
    }
    return 0;
}

int campw_kick(void)
{
    campw_job_t *j;
    HANDLE th;
    ULONGLONG now = GetTickCount64();
    if (!camp_data_page(g_page) || !hub_net_ready() || g_cw_busy || !g_hwnd) {
        return 0;
    }
    if (g_o.shot != 0 && !g_cw_dry) { /* Bilder: Stand aus campw_set bleibt, nie Netz */
        return 0;
    }
    if (strcmp(g_cw_gt_used, camp_gt()) != 0) { /* Gamertag inzwischen bekannt bzw. geaendert: gleich neu */
        g_cw_t0 = 0;
    }
    if (g_cw_t0 != 0 && now - g_cw_t0 < CAMPW_POLL_MS) {
        return 0;
    }
#if SB_LAUNCHER_SELFTEST /* W939 V8: Trockenlauf nur im Test-Launcher (launcher_testhooks.h) */
    if (g_cw_dry) {
        g_cw_dry_n++;
        g_cw_t0 = now;
        strcpy_s(g_cw_gt_used, sizeof g_cw_gt_used, camp_gt());
        return 1;
    }
#endif
    if (!g_snp_live || g_o.shot != 0 || !IsWindowVisible(g_hwnd) || IsIconic(g_hwnd)) {
        return 0;
    }
    j = (campw_job_t *)calloc(1, sizeof *j);
    if (!j) {
        return 0;
    }
    j->h = g_hwnd;
    j->gen = ++g_cw_gen;
    strcpy_s(j->camp, sizeof j->camp, camp_id());
    strcpy_s(j->gt, sizeof j->gt, camp_gt());
    th = CreateThread(NULL, 0, campw_thread, j, 0, NULL);
    if (!th) {
        free(j);
        return 0;
    }
    CloseHandle(th);
    g_cw_busy = 1;
    g_cw_t0 = now;
    strcpy_s(g_cw_gt_used, sizeof g_cw_gt_used, j->gt);
    return 1;
}

/* Ergebnis uebernehmen. Netz-/HTTP-Fehler: voriger guter Stand bleibt (Hinweis "zuletzt"), 404/leer/kaputt
 * ersetzen ihn (dann gilt der Leer- bzw. Fehlerzustand). */
static int keep_old(int st_new, int st_old)
{
    return (st_new == LCW_E_NET || st_new == LCW_E_HTTP) && st_old == LCW_OK;
}

void campw_set(const lcw_bundle_t *b, int hh, int mm)
{
    int stale = 0;
    if (g_cw_have && keep_old(b->st_war, g_cw.st_war)) {
        stale = 1;
    } else {
        g_cw.st_war = b->st_war;
        g_cw.war = b->war;
        g_cw.idx = b->idx; /* W903: Kriegsliste (Vorgaenger fuer das Kriegsende) */
    }
    if (g_cw_have && keep_old(b->st_main, g_cw.st_main)) {
        stale = 1; /* Hauptdatei und Profil bleiben */
    } else {
        int same = strcmp(g_cw.main.me_slug, b->main.me_slug) == 0;
        g_cw.st_main = b->st_main;
        g_cw.main = b->main;
        if (g_cw_have && same && b->st_main == LCW_OK && keep_old(b->st_pilot, g_cw.st_pilot)) {
            stale = 1; /* nur das Profil scheiterte: voriges Profil desselben Piloten bleibt */
        } else {
            g_cw.st_pilot = b->st_pilot;
            g_cw.pilot = b->pilot;
        }
    }
    g_cw_stale = stale;
    if (!stale) {
        if (hh >= 0) {
            g_cw_when.wHour = (WORD)hh;
            g_cw_when.wMinute = (WORD)mm;
        } else {
            GetLocalTime(&g_cw_when);
        }
    }
    g_cw_have = 1;
    if (g_hwnd && camp_page(g_page)) {
        ui_refresh_visibility();
        redraw_all();
    }
}

/* Bilder/Selbsttest: alles vergessen (Zustand "wird geladen") */
void campw_reset(void)
{
    g_cw_gen++;
    g_cw_busy = 0;
    g_cw_have = 0;
    g_cw_stale = 0;
    g_cw_t0 = 0;
    g_cw_gt_used[0] = '\0';
    memset(&g_cw, 0, sizeof g_cw);
    g_cw.st_pilot = -1;
    g_cw.war.live.change_reg = g_cw.war.last.change_reg = -1;
}

int camp_wndproc(UINT msg, WPARAM wp, LPARAM lp)
{
    if (campme_wndproc(msg, wp, lp)) { /* W839: eigene Kampagnendaten, Uebertrag */
        return 1;
    }
    if (ctrade_wndproc(msg, wp, lp)) { /* W850: Handel */
        return 1;
    }
    if (msg == WM_TIMER && wp == CAMPW_TIMER) {
        if (!camp_data_page(g_page)) {
            KillTimer(g_hwnd, CAMPW_TIMER);
        } else {
            campw_kick();
        }
        return 1;
    }
    if (msg == WM_APP_CAMPW) {
        campw_job_t *j = (campw_job_t *)lp;
        if (j && (int)wp == g_cw_gen && g_cw_busy) {
            g_cw_busy = 0;
            campw_set(&j->b, -1, 0);
        }
        free(j);
        return 1;
    }
    return 0;
}

void camp_page_shown(int page)
{
    if (!g_hwnd) {
        return;
    }
    if (camp_data_page(page)) {
        SetTimer(g_hwnd, CAMPW_TIMER, CAMPW_TICK_MS, NULL);
        acc_page_shown(); /* Gamertag fuer "My pilot": Konto laden, Status einmal holen (wie steelnet > Info) */
        campw_kick();
    } else {
        KillTimer(g_hwnd, CAMPW_TIMER);
    }
    campme_page_shown(page); /* W839: My pilot / Transfer (eigene Kampagnendaten) */
    ctrade_page_shown(page); /* W850: Trade */
}

/* Stufe gewechselt bzw. Kampagne umgestellt: Stand vergessen, auf der Seite gleich neu holen */
void camp_net_changed(void)
{
    campw_reset();
    lcw_cache_clear();
    campw_kick();
    campme_reset(); /* W839 */
    campme_kick(0);
    ctrade_reset(); /* W850 */
    ctrade_kick(0);
}

/* ------------------------------------------------------------------ */
/* Bedienelemente                                                      */
/* ------------------------------------------------------------------ */
void camp_build(HWND w)
{
    mk(w, K_BTN, ID_CAMP_WEB, P_CWAR, COL2 + 18, CW_LOW_Y + CW_LOW_H - 44, 180, 28, LT("gui.cw_web"), 0);
    mk(w, K_BTN, ID_CAMP_GOOPT, PG_ALL, CX0 + 18, CY0 + 110, 190, 28, LT("gui.hub_goopt"), 0);
    mk(w, K_BTN, ID_CAMP_GOACC, P_CPILOT, CX0 + 18, CY0 + 100, 190, 28, LT("gui.hub_goacc"), 0);
    campme_build(w); /* W839: Transfer (Auswahl, Senden) */
    ctrade_build(w); /* W850: Trade (Angebote, Annehmen, Zurueckziehen, Anbieten) */
}

void camp_relabel(void)
{
    if (ctl(ID_CAMP_WEB)) ui_settext(ctl(ID_CAMP_WEB), LT("gui.cw_web"));
    if (ctl(ID_CAMP_GOOPT)) ui_settext(ctl(ID_CAMP_GOOPT), LT("gui.hub_goopt"));
    if (ctl(ID_CAMP_GOACC)) ui_settext(ctl(ID_CAMP_GOACC), LT("gui.hub_goacc"));
    campme_relabel(); /* W839 */
    ctrade_relabel(); /* W850 */
}

int camp_visible(int id, int page)
{
    int mv = campme_visible(id, page); /* W839: Transfer */
    if (mv >= 0) {
        return mv;
    }
    mv = ctrade_visible(id, page); /* W850: Trade */
    if (mv >= 0) {
        return mv;
    }
    if (id == ID_CAMP_GOOPT) { /* Datenseiten ohne Stufe steelnet: Weg in die Einstellungen (W839: + Transfer, W850: + Trade) */
        return (camp_data_page(page) || page == P_CXFER || page == P_CTRADE) && !hub_net_ready();
    }
    if (id == ID_CAMP_WEB) {
        return page == P_CWAR && hub_net_ready();
    }
    if (id == ID_CAMP_GOACC) { /* My pilot ohne Gamertag: Weg zur Konto-Seite */
        return page == P_CPILOT && hub_net_ready() && !camp_gt()[0];
    }
    return -1;
}

/* Webseite der WAR-Karte im Browser (fester Ziel-URL, nie aus den Daten) */
void camp_open_web(void)
{
    if (gui_offscreen()) {
        g_cw_open_n++;
        printf("[camp] oeffnen: %s\n", LCW_WEB_WAR_URL);
        return;
    }
    ShellExecuteW(g_hwnd, L"open", L"" LCW_WEB_WAR_URL, NULL, NULL, SW_SHOWNORMAL);
}

int camp_command(int id, int code)
{
    if (campme_command(id, code)) { /* W839: Transfer */
        return 1;
    }
    if (ctrade_command(id, code)) { /* W850: Trade */
        return 1;
    }
    if (id == ID_CAMP_WEB) {
        if (code == BN_CLICKED) camp_open_web();
        return 1;
    }
    if (id == ID_CAMP_GOOPT) {
        if (code == BN_CLICKED) show_page(P_LSET);
        return 1;
    }
    if (id == ID_CAMP_GOACC) { /* wie steelnet > Info: LoC > Multiplayer > Account */
        if (code == BN_CLICKED) {
            if (g_game != LGAME_LOC) {
                g_page = hub_game_page();
                loctab_set_game(LGAME_LOC);
            }
            acc_nav_sub(1);
        }
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Zeichnen                                                            */
/* ------------------------------------------------------------------ */
static void kv(int x, int y, int w, const char *key, const char *val, COLORREF c)
{
    label1(F_TINY, LT(key), x + 18, y, CAMP_KV_W - 8, 22, C_DIM);
    label1(F_TINY, val, x + 18 + CAMP_KV_W, y, w - 36 - CAMP_KV_W, 22, c);
}

/* Zustandstext einer Datei (kein Erfolg), NULL bei Erfolg */
static const char *st_text(int st, const char *none_key)
{
    if (!g_cw_have) return LT("gui.cw_loading");
    switch (st) {
    case LCW_OK: return NULL;
    case LCW_E_NONE:
    case LCW_E_EMPTY: return LT(none_key);
    case LCW_E_BIG:
    case LCW_E_BAD: return LT("gui.cw_bad");
    default: return LT("gui.cw_net");
    }
}

void camp_paint_off(const char *title)
{
    card(CX0, CY0, CW, 156, title);
    label(F_TINY, LT(onl_srv_on() ? "gui.cw_off" : "gui.loc_onl_nosrv"), CX0 + 18, CY0 + 42, CW - 36, 56, C_DIM);
}

/* Stand-Zeile unten in einer Karte: "Updated 12:05" bzw. "Offline - last update 12:05" */
static void paint_when(int x, int y, int w)
{
    char t[120];
    if (!g_cw_have) return;
    _snprintf_s(t, sizeof t, _TRUNCATE, LT(g_cw_stale ? "gui.cw_stale" : "gui.cw_upd"), g_cw_when.wHour,
                g_cw_when.wMinute);
    L_text(F_TINY, t, x, y, w, 22, g_cw_stale ? C_WARN : C_FAINT, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
}

/* W903: Feldwechsel eines Turns als Text: "2 fields: Airlift from RB" bzw. mehrere Zonen mit Komma; je (Zone,
 * Herkunft) ein Teil in der Reihenfolge des Servers. Gibt die Seite zurueck, die nimmt (0 = keine).
 * W903 R1: Liste ueber lcw_takes_text (vorher strcat_s auf dem vollen Puffer bei 5-9 langen Zonennamen = CRT-Abbruch
 * bei jedem Zeichnen). */
static int takes_text(const lcw_war_t *w, const lcw_turn_t *t, char *nf, size_t nfcap, char *list, size_t cap)
{
    nf[0] = '\0';
    if (t->ntake > 0) camp_count(nf, nfcap, "gui.cw_u_fields", "gui.cw_u_fields_1", t->ntake);
    return lcw_takes_text(w, t, LT("gui.cw_take_from"), LT("gui.cw_take_neu"), list, cap);
}

/* W903: Lagezeile im Feldermodell (W880): Kriegsende, Regel b (entschieden, Ende mit der Round), neuer Krieg nach dem
 * Ende des vorigen, laufender Turn "NOW" mit den Feldern, die beim jetzigen Stand wechseln wuerden, letzte Woche */
static void paint_war_line_f(const lcw_war_t *w, int x, int y, int wd)
{
    char t[300], rom[16], nf[48], list[200];
    COLORREF c = C_DIM;
    int tx = x;
    const lcw_turn_t *lt = w->has_live ? &w->live : &w->last;
    lcw_roman(w->number, rom, sizeof rom);
    if (w->ended && w->winner > 0) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_won"), rom, lcw_side_short(w->winner));
        c = C_ACCENT_HI;
    } else if (w->decided > 0) { /* Regel b: entschieden, Brett eingefroren, Ende mit der Round */
        if (w->has_live && w->live.ends_war) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_decided_last"), rom, lcw_side_short(w->decided));
        } else if (w->has_live && w->dec_turns_left > 0) {
            char left[48];
            camp_count(left, sizeof left, "gui.cw_u_turns_left", "gui.cw_u_turns_left_1", w->dec_turns_left);
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_decided_left"), rom, lcw_side_short(w->decided), left);
        } else {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_decided"), rom, lcw_side_short(w->decided));
        }
        c = C_ACCENT_HI;
    } else if (w->weeks == 0 && g_cw.idx.prev_war > 0 && g_cw.idx.prev_war < w->number &&
               !(w->has_live && w->live.ntake > 0)) { /* Kriegsende: der vorige Krieg ist vorbei, dieser beginnt */
        char prom[16], wk[48];
        lcw_roman(g_cw.idx.prev_war, prom, sizeof prom);
        camp_count(wk, sizeof wk, "gui.cw_u_weeks", "gui.cw_u_weeks_1", g_cw.idx.prev_weeks);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_new"), prom, wk, lcw_side_short(g_cw.idx.prev_winner), rom);
        c = C_ACCENT_HI;
    } else if (w->has_live) {
        int side;
        L_fill(x, y + 2, 44, 18, C_ACCENT, 255, 3);
        L_text(F_TINY, LT("gui.cw_now"), x, y + 2, 44, 18, C_ON_ACCENT, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        tx = x + 54;
        side = takes_text(w, lt, nf, sizeof nf, list, sizeof list);
        if (side <= 0) {
            strcpy_s(t, sizeof t, LT("gui.cw_now_none_f"));
        } else {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT(lt->war_won > 0 ? "gui.cw_now_dec" : "gui.cw_now_f"),
                        lcw_side_short(side), nf, list);
            c = C_ACCENT_HI;
        }
    } else if (lt->week > 0 && lt->ntake > 0) {
        int side = takes_text(w, lt, nf, sizeof nf, list, sizeof list);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_last_f"), lt->week, lcw_side_short(side), nf, list);
    } else if (lt->week > 0) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT(lt->frozen ? "gui.cw_last_frozen" : "gui.cw_last_none"), lt->week);
    } else {
        strcpy_s(t, sizeof t, LT("gui.cw_start"));
    }
    lcw_utf8_trim(t); /* W903 R1: gekuerzt nie mitten in einem Zeichen */
    L_text(F_SMALL, t, tx, y, x + wd - tx, 22, c, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
}

/* Lagezeile: laufender Turn "NOW" + was beim jetzigen Stand wechseln wuerde, sonst Kriegsende bzw. letzte Woche */
static void paint_war_line(const lcw_war_t *w, int x, int y, int wd)
{
    char t[220], rom[16];
    COLORREF c = C_DIM;
    int tx = x;
    const lcw_turn_t *lt = w->has_live ? &w->live : &w->last;
    const char *reg = lt->change_reg >= 0 ? w->reg[lt->change_reg].name : "";
    if (w->fields_model) { /* W903: Feldermodell (W880) */
        paint_war_line_f(w, x, y, wd);
        return;
    }
    lcw_roman(w->number, rom, sizeof rom);
    if (w->has_live) {
        L_fill(x, y + 2, 44, 18, C_ACCENT, 255, 3);
        L_text(F_TINY, LT("gui.cw_now"), x, y + 2, 44, 18, C_ON_ACCENT, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        tx = x + 54;
        c = C_ACCENT_HI;
        if (lt->change_reg < 0) {
            strcpy_s(t, sizeof t, LT("gui.cw_now_none"));
            c = C_DIM;
        } else if (lt->war_won > 0) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_now_won"), lcw_side_short(lt->change_to), reg);
        } else if (lt->change_hq) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_now_hq"), lcw_side_short(lt->change_to), reg,
                        side_name(lt->change_from));
        } else if (lt->change_from == LCW_NEU) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_now_neu"), lcw_side_short(lt->change_to), reg);
        } else {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_now_take"), lcw_side_short(lt->change_to), reg,
                        side_name(lt->change_from));
        }
    } else if (w->ended && w->winner > 0) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_won"), rom, lcw_side_short(w->winner));
        c = C_ACCENT_HI;
    } else if (lt->week > 0 && lt->change_reg >= 0) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_last_take"), lt->week, lcw_side_short(lt->change_to), reg);
    } else if (lt->week > 0) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_last_none"), lt->week);
    } else {
        strcpy_s(t, sizeof t, LT("gui.cw_start"));
    }
    lcw_utf8_trim(t); /* W903 R1: gekuerzt nie mitten in einem Zeichen */
    L_text(F_SMALL, t, tx, y, x + wd - tx, 22, c, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
}

/* W903: Zeilen je Spalte - im Feldermodell weniger, darunter stehen immer Anteilsleiste (Kurzform des Lagebretts,
 * KRIEG_UND_KAMPAGNE §3.3/§7.1 Nr. 4) und die Befehle der Operation */
#define CW_ROWS_F 5
static int cw_rows(const lcw_war_t *w)
{
    return w->fields_model ? CW_ROWS_F : CW_ROWS_MAX;
}

/* W903: Zone im laufenden Turn betroffen: 0 = nein, 1 = Felder wechseln, 2 = die Zone wechselt den Besitzer
 * (*to = neue Seite). Regionenmodell: live.change. */
static int cw_live_mark(const lcw_war_t *w, int zone, int *to)
{
    int k, m = 0;
    *to = 0;
    if (!w->has_live) return 0;
    if (!w->fields_model) {
        *to = w->live.change_to;
        return zone == w->live.change_reg ? 2 : 0;
    }
    for (k = 0; k < w->live.ntake; k++) {
        if (w->live.take[k].zone != zone) continue;
        if (m < 1) m = 1;
        if (w->live.take[k].owner_change) {
            m = 2;
            *to = w->live.take[k].to;
        }
    }
    return m;
}

/* Spalte je Besitzer: Kopf (Seite, Zahl bzw. "OUT"), darunter die Regionen bzw. Zonen; HQ und der wechselnde Platz
 * markiert. W903 Feldermodell: Zahl = Felder der Seite; geteilte Zonen mit "2/3" und einer Leiste der Felder unten. */
static void paint_war_col(const lcw_war_t *w, int side, int x)
{
    char t[64];
    int k, row = 0, n = w->count[side], ry, out = side > 0 && !w->in_war[side], rmax = cw_rows(w);
    COLORREF sc = camp_side_color(side);
    L_fill(x, CY0 + 76, CW_COL_W, 3, sc, out ? 90 : 255, 1);
    L_text(F_SEMI, side_name(side), x, CY0 + 82, CW_COL_W - 40, 22, side && !out ? sc : C_DIM,
           DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (out) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_out"), w->out_week[side]);
        L_text(F_TINY, t, x + CW_COL_W - 90, CY0 + 82, 90, 22, C_DIM, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    } else {
        _snprintf_s(t, sizeof t, _TRUNCATE, "%d", w->fields_model ? w->fcount[side] : n);
        L_text(F_SEMI, t, x + CW_COL_W - 40, CY0 + 82, 40, 22, C_TEXT, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    }
    for (k = 0; k < w->nreg; k++) {
        const lcw_region_t *r = &w->reg[k];
        int to, mark = cw_live_mark(w, k, &to), mixed = w->fields_model && r->fields[side] < w->fpz;
        if (r->owner != side) continue;
        if (row == rmax - 1 && n > rmax) { /* letzte Zeile: Rest zusammengefasst */
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_more"), n - row);
            label1(F_TINY, t, x + 8, CW_ROWS_Y + row * CW_ROW, CW_COL_W - 8, 22, C_DIM);
            break;
        }
        ry = CW_ROWS_Y + row * CW_ROW;
        L_fill(x, ry, CW_COL_W, 22, sc, side ? 46 : 30, 4);
        if (mixed) { /* Felder der Zone als Leiste unten: je Feld ein Abschnitt in der Farbe des Halters, Besitzer zuerst */
            static const int kOrd[4] = { LCW_HSD, LCW_PRF, LCW_RB, LCW_NEU };
            int order[4], no = 0, j, c, seg = 0, sw = (CW_COL_W - 8) / w->fpz;
            order[no++] = side;
            for (j = 0; j < 4; j++) {
                if (kOrd[j] != side) order[no++] = kOrd[j];
            }
            for (j = 0; j < 4; j++) {
                for (c = 0; c < r->fields[order[j]]; c++, seg++) {
                    L_fill(x + 4 + seg * sw, ry + 18, sw - 2, 3, camp_side_color(order[j]), order[j] ? 255 : 160, 1);
                }
            }
        }
        if (mark) L_ring(x, ry, CW_COL_W, 22, C_ACCENT, 255, 4);
        L_text(F_TINY, r->name, x + 8, ry, CW_COL_W - 50, 22, C_TEXT,
               DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (mark == 2) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_to"), lcw_side_short(to));
            L_text(F_TINY, t, x + CW_COL_W - 46, ry, 40, 22, C_ACCENT_HI, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        } else if (mixed) {
            _snprintf_s(t, sizeof t, _TRUNCATE, "%d/%d", r->fields[side], w->fpz);
            L_text(F_TINY, t, x + CW_COL_W - 46, ry, 40, 22, C_DIM, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        } else if (r->hq) {
            L_text(F_TINY, LT("gui.cw_hq"), x + CW_COL_W - 46, ry, 40, 22, C_DIM, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        }
        row++;
    }
}

/* Anteil der Regionen als Leiste unter den Spalten (nur, wenn keine Spalte mehr als CW_SHARE_ROWS Zeilen braucht -
 * sonst gehoert der Platz den Regionen). W903 Feldermodell: immer, Felder je Seite von allen Feldern des Bretts. */
#define CW_SHARE_ROWS (CW_ROWS_MAX - 1)
static void paint_war_share(const lcw_war_t *w)
{
    char t[64];
    int f, x, wd, y = CW_ROWS_Y + (w->fields_model ? CW_ROWS_F : CW_SHARE_ROWS) * CW_ROW + 8, cum = 0;
    int total = w->fields_model ? w->nreg * w->fpz : w->nreg;
    const int *cnt = w->fields_model ? w->fcount : w->count;
    static const int kOrd[4] = { LCW_HSD, LCW_PRF, LCW_RB, LCW_NEU };
    for (f = 0; f < 4 && !w->fields_model; f++) {
        if (w->count[f] > CW_SHARE_ROWS) return;
    }
    if (total <= 0) return;
    label1(F_TINY, LT(w->fields_model ? "gui.cw_share_f" : "gui.cw_share"), CX0 + 18, y, 130, 22, C_FAINT);
    x = CX0 + 18 + 130;
    wd = CW - 36 - 130;
    for (f = 0; f < 4; f++) { /* Abschnitte in Seitenfarbe, Zahl darin */
        int n = cnt[kOrd[f]], x0 = x + wd * cum / total, x1 = x + wd * (cum + n) / total;
        cum += n;
        if (n <= 0) continue;
        L_fill(x0, y + 4, x1 - x0 - 2, 14, camp_side_color(kOrd[f]), kOrd[f] ? 200 : 120, 3);
        _snprintf_s(t, sizeof t, _TRUNCATE, "%d", n);
        L_text(F_TINY, t, x0, y + 4, x1 - x0 - 2, 14, RGB(255, 255, 255), DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }
}

/* W903: Befehle der laufenden Operation (KRIEG_UND_KAMPAGNE §8.2) als eine Zeile unter der Anteilsleiste: nur die
 * im laufenden oder einem spaeteren Turn geltenden ("ab Turn 3"), in der Reihenfolge des Servers. */
static void paint_war_orders(const lcw_war_t *w)
{
    char t[400];
    int y = CW_ROWS_Y + CW_ROWS_F * CW_ROW + 8 + 28;
    /* W903 R1: Zusammenbau in lcw_orders_text (vorher strcat_s auf dem vollen Puffer bei 6 Befehlen mit langen Namen);
     * Ziel schon ganz gehalten = "taken" (Befehl gilt ab Round-Start), spaetere = "from turn N" */
    lcw_orders_text(w, LT("gui.cw_ord_cons"), LT("gui.cw_ord_done"), LT("gui.cw_ord_from"), LT("gui.cw_ord_att"),
                    "  \xC2\xB7  ", t, sizeof t);
    if (!t[0]) return;
    label1(F_TINY, LT("gui.cw_orders"), CX0 + 18, y, 130, 22, C_FAINT);
    L_text(F_TINY, t, CX0 + 18 + 130, y, CW - 36 - 130, 22, C_DIM,
           DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
}

static void paint_war_map(void)
{
    const lcw_war_t *w = &g_cw.war;
    const char *m = st_text(g_cw.st_war, "gui.cw_war_none");
    char t[160], rom[16];
    int f;
    card(CX0, CY0, CW, CW_MAP_H, LT("gui.cw_war_title"));
    if (m) {
        label(F_TINY, m, CX0 + 18, CY0 + 44, CW - 36, 60, g_cw.st_war == LCW_E_BAD ? C_WARN : C_DIM);
        return;
    }
    lcw_roman(w->number, rom, sizeof rom);
    if (w->has_live && w->live.op[0]) { /* W881: Round mit Operationsnamen, sobald der Server ihn liefert */
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_war_head_live_op"), rom, w->live.week, w->live.op,
                    w->live.round, w->live.turn);
    } else if (w->has_live) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_war_head_live"), rom, w->live.week, w->live.round, w->live.turn);
    } else {
        char wk[48];
        camp_count(wk, sizeof wk, "gui.cw_u_weeks", "gui.cw_u_weeks_1", w->weeks);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT(w->ended ? "gui.cw_war_head_end" : "gui.cw_war_head"), rom, wk);
    }
    L_text(F_TINY, t, CX0 + 180, CY0 + 12, CW - 198, 24, C_DIM, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS |
                                                                   DT_NOPREFIX);
    paint_war_line(w, CX0 + 18, CY0 + 44, CW - 36);
    for (f = 0; f < CW_COLS; f++) { /* HSD, PRF, RB, neutral */
        paint_war_col(w, f < 3 ? f + 1 : LCW_NEU, CX0 + 18 + f * (CW_COL_W + CW_COL_GAP));
    }
    paint_war_share(w);
    paint_war_orders(w);
}

/* Stand des Turns (Konzept §11.5: nach jedem Turn ein Gebietswechsel): laufend "Week n · standing now", sonst das
 * Ergebnis der letzten Woche. Platzierung der verglichenen Seiten nach der Quote dieses Turns. */
static void paint_war_turn(void)
{
    const lcw_war_t *w = &g_cw.war;
    const lcw_turn_t *lt = w->has_live ? &w->live : &w->last;
    char t[160];
    int x = CX0, y = CW_LOW_Y, k;
    int have = g_cw.st_war == LCW_OK && lt->week > 0;
    if (have) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT(w->has_live ? "gui.cw_turn_live" : "gui.cw_turn_done"), lt->week);
    } else {
        strcpy_s(t, sizeof t, LT("gui.cw_turn"));
    }
    card(x, y, COLW, CW_LOW_H, t);
    if (!have || lt->nplace == 0) {
        label(F_TINY, LT(g_cw.st_war == LCW_OK ? "gui.cw_turn_none" : "gui.cw_turn_nodata"), x + 18, y + 44, COLW - 36, 40,
              C_DIM);
        return;
    }
    for (k = 0; k < lt->nplace; k++) { /* Platz, Seite, gewonnen/moeglich, Quote mit Balken */
        int f = lt->placement[k], ry = y + 44 + k * 36, pos = lt->possible[f], won = lt->won[f];
        int pct = pos ? (won * 100 + pos / 2) / pos : 0;
        COLORREF sc = camp_side_color(f);
        _snprintf_s(t, sizeof t, _TRUNCATE, "%d.", k + 1);
        label1(F_SEMI, t, x + 18, ry, 24, 22, C_DIM);
        label1(F_SEMI, lcw_side_short(f), x + 44, ry, 50, 22, sc);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_sectors"), won, pos);
        label1(F_TINY, t, x + 98, ry, COLW - 98 - 70, 22, C_DIM);
        _snprintf_s(t, sizeof t, _TRUNCATE, "%d %%", pct);
        L_text(F_SEMI, t, x + COLW - 18 - 60, ry, 60, 22, C_TEXT, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        L_fill(x + 44, ry + 25, COLW - 62, 4, RGB(255, 255, 255), 22, 2);
        if (pct > 0) L_fill(x + 44, ry + 25, (COLW - 62) * pct / 100, 4, sc, 255, 2);
    }
    if (w->decided > 0 && !w->ended) { /* W881 Regel b: Konsolidierung statt Regelzeile */
        char cs[300];
        _snprintf_s(cs, sizeof cs, _TRUNCATE, LT("gui.cw_consol"), lcw_side_short(w->decided));
        label(F_TINY, cs, x + 18, y + 44 + 3 * 36 + 4, COLW - 36, 36, C_DIM);
    } else { /* W903: Feldermodell nennt die Felder (Platz 1 nimmt dem Letzten 1 bis 3) */
        label(F_TINY, LT(w->fields_model ? "gui.cw_rule_f" : "gui.cw_rule"), x + 18, y + 44 + 3 * 36 + 4, COLW - 36, 36,
              C_FAINT);
    }
    if (w->battles >= 0 && w->pilots >= 0) {
        char nb[48], np[48];
        camp_count(nb, sizeof nb, "gui.cw_u_battles", "gui.cw_u_battles_1", w->battles);
        camp_count(np, sizeof np, "gui.cw_u_pilots", "gui.cw_u_pilots_1", w->pilots);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_war_cnt"), nb, np);
        label1(F_TINY, t, x + 18, y + CW_LOW_H - 30, COLW - 36, 20, C_FAINT);
    }
}

/* K42: aktive Piloten je Seite (Hauptdatei, wie die Webseite) und offene Kampagnen-Lobbys (Lobbyliste, Gruppe
 * Xbox Live: Kampagnen-Matches, ohne Chatraeume und laufende Spiele) */
static void paint_war_now(void)
{
    char t[160];
    int x = COL2, y = CW_LOW_Y, f, k, shown = 0, open = 0, cx;
    card(x, y, COLW, CW_LOW_H, LT("gui.cw_now_title"));
    if (g_cw.st_main == LCW_OK && g_cw.main.op[0]) { /* W903: Operation der laufenden Round (period.operation) */
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_op"), g_cw.main.op);
        L_text(F_TINY, t, x + COLW - 18 - 150, y + 12, 150, 24, C_DIM,
               DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    label1(F_TINY, LT("gui.cw_active"), x + 18, y + 44, COLW - 36, 22, C_DIM);
    if (g_cw.st_main == LCW_OK && g_cw.main.has_sides) {
        char inf[120] = "";
        for (f = LCW_HSD, cx = x + 18; f <= LCW_RB; f++) {
            if (g_cw.main.influence[f] >= 0) { /* W903: Einfluss des Turns je Seite (sides[].influence) */
                char one[32];
                _snprintf_s(one, sizeof one, _TRUNCATE, "%s %d %%", lcw_side_short(f), g_cw.main.influence[f]);
                lcw_join(inf, sizeof inf, "  \xC2\xB7  ", one); /* W903 R1: nie strcat_s mit Netzwerten */
            }
            if (g_cw.main.active[f] < 0) continue;
            L_fill(cx, y + 74, 10, 10, camp_side_color(f), 255, 5);
            _snprintf_s(t, sizeof t, _TRUNCATE, "%s %d", lcw_side_short(f), g_cw.main.active[f]);
            label1(F_SEMI, t, cx + 16, y + 68, 80, 22, C_TEXT);
            cx += 100;
        }
        if (inf[0]) { /* Einfluss statt des Hinweises (gleiche Zeile) */
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_infl"), inf);
            label1(F_TINY, t, x + 18, y + 92, COLW - 36, 20, C_DIM);
        } else {
            label1(F_TINY, LT("gui.cw_active_hint"), x + 18, y + 92, COLW - 36, 20, C_FAINT);
        }
    } else {
        label1(F_TINY, st_text(g_cw.st_main, "gui.cw_active_none") ? st_text(g_cw.st_main, "gui.cw_active_none")
                                                                     : "-",
               x + 18, y + 68, COLW - 36, 22, C_FAINT);
    }
    L_fill(x + 18, y + 118, COLW - 36, 1, RGB(255, 255, 255), 22, 0);
    if (g_hubl_state != 1) {
        label1(F_TINY, LT(g_hubl_state == -4 || g_hubl_state == -5 ? "gui.cw_lob_noacc"
                          : g_hubl_state == -2 ? "gui.cw_lob_wait" : "gui.cw_lob_na"),
               x + 18, y + 124, COLW - 36, 22, C_FAINT);
        paint_when(x + 18 + 180 + 8, y + CW_LOW_H - 44 + 3, COLW - 36 - 188);
        return;
    }
    for (k = 0; k < g_hubl.nlive; k++) {
        open += !g_hubl.lv[k].chat && !g_hubl.lv[k].started;
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_lob"), open);
    label1(F_TINY, t, x + 18, y + 124, COLW - 36, 22, open ? C_TEXT : C_FAINT);
    for (k = 0; k < g_hubl.nlive && shown < 2; k++) {
        const lacc_lobby_t *e = &g_hubl.lv[k];
        int ry = y + 146 + shown * 22, freep = e->max_players - e->players;
        if (e->chat || e->started) continue;
        L_text(F_TINY, e->host, x + 30, ry, 110, 20, C_TEXT, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS |
                                                                DT_NOPREFIX);
        /* W846 K51/K42: Plaetze, die Bots halten ("2 slots open, bots hold them"), sonst freie Plaetze */
        if (e->bot_side[0] + e->bot_side[1] > 0)
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_lob_bots"), e->bot_side[0] + e->bot_side[1]);
        else
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_lob_free"), freep > 0 ? freep : 0);
        label1(F_TINY, t, x + 146, ry, COLW - 164, 20, C_DIM); /* W846: breiter fuer den Bot-Satz */
        shown++;
    }
    paint_when(x + 18 + 180 + 8, y + CW_LOW_H - 44 + 3, COLW - 36 - 188);
}

void paint_camp_war(void)
{
    if (!hub_net_ready()) {
        camp_paint_off(LT("gui.cw_war_title"));
        return;
    }
    paint_war_map();
    paint_war_turn();
    paint_war_now();
}

void paint_camp_pilot(void)
{
    char t[160];
    const char *gt = camp_gt(), *m;
    int x = CX0, y = CY0 + 44, k;
    if (!hub_net_ready()) {
        camp_paint_off(LT("gui.cw_pilot_title"));
        return;
    }
    card(x, CY0, COLW, CP_CARD_H, LT("gui.cw_pilot_title"));
    if (!gt[0]) { /* ohne Gamertag kein Pilot (Knopf ID_CAMP_GOACC darunter) */
        label(F_TINY, LT("gui.cw_pilot_nogt"), x + 18, y, COLW - 36, 52, C_DIM);
    } else {
        kv(x, y, COLW, "gui.cw_pilot_gt", gt, C_TEXT);
        y += 26;
        m = st_text(g_cw.st_main, "gui.cw_pilot_nodata");
        if (!m && !g_cw.main.me_found) m = LT("gui.cw_pilot_none");
        if (m) {
            label(F_TINY, m, x + 18, y + 4, COLW - 36, 56, g_cw.st_main == LCW_E_BAD ? C_WARN : C_DIM);
            y += 64;
        } else {
            kv(x, y, COLW, "gui.cw_pilot_side", side_name(g_cw.main.me_side), camp_side_color(g_cw.main.me_side));
            y += 26;
            /* W839: Gefechte/Siege/Abschuesse in einer Zeile (darunter der Turn aus den eigenen Daten) */
            char nb[48], nw[48], nk[48];
            camp_count(nb, sizeof nb, "gui.cw_u_battles", "gui.cw_u_battles_1", g_cw.main.me_sorties);
            camp_count(nw, sizeof nw, "gui.cw_u_wins", "gui.cw_u_wins_1", g_cw.main.me_wins);
            camp_count(nk, sizeof nk, "gui.cw_u_kills", "gui.cw_u_kills_1", g_cw.main.me_kills);
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_pilot_round_val"), nb, nw, nk);
            label1(F_TINY, t, x + 18, y, COLW - 36, 22, C_TEXT); /* ganze Breite (DE laenger) */
            y += 26;
        }
        if (campme_turn_text(t, sizeof t)) { /* W839: Round/Turn mit Ende (lokale Zeit) aus campaign_pilot, ganze Breite */
            label1(F_TINY, t, x + 18, y, COLW - 36, 22, C_DIM);
        }
        /* W915: wann ein Gefecht hier erscheint (Meldefenster 120 s + 10 s, Abrechnung alle 15 s, Export alle 2 min,
         * Zwischenspeicher hier 120 s: meist ~5, hoechstens ~8 min), zwei Zeilen unter der Turnzeile */
        label(F_TINY, LT("gui.cw_pilot_hint"), x + 18, CY0 + CP_CARD_H - 42, COLW - 36, 36, C_FAINT);
    }
    /* VTs (Pilotenprofil); W839: hoechstens 3 Zeilen, Rest als "+N more" */
    card(COL2, CY0, COLW, CP_CARD_H, LT("gui.cw_vts_title"));
    y = CY0 + 44;
    if (!gt[0] || g_cw.st_pilot != LCW_OK || g_cw.pilot.nvt == 0) {
        label(F_TINY, LT(!gt[0] || g_cw.st_pilot == LCW_OK || g_cw.st_pilot == LCW_E_NONE || g_cw.st_pilot == -1
                             ? "gui.cw_vts_none"
                         : g_cw.st_pilot == LCW_E_BAD || g_cw.st_pilot == LCW_E_BIG ? "gui.cw_bad"
                                                                                       : "gui.cw_net"),
              COL2 + 18, y, COLW - 36, 60, C_DIM);
    } else {
        int shown = g_cw.pilot.nvt < 3 ? g_cw.pilot.nvt : 3;
        for (k = 0; k < shown; k++, y += 26) {
            label1(F_SMALL, g_cw.pilot.vt[k].vt, COL2 + 18, y, CAMP_KV_W, 22, C_TEXT);
            char nb[48], nw[48];
            camp_count(nb, sizeof nb, "gui.cw_u_battles", "gui.cw_u_battles_1", g_cw.pilot.vt[k].driven);
            camp_count(nw, sizeof nw, "gui.cw_u_wins", "gui.cw_u_wins_1", g_cw.pilot.vt[k].wins);
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_vt_line"), nb, nw);
            label1(F_TINY, t, COL2 + 18 + CAMP_KV_W, y, COLW - 36 - CAMP_KV_W, 22, C_DIM);
        }
        if (g_cw.pilot.vt_total > shown) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_more"), g_cw.pilot.vt_total - shown);
            label1(F_TINY, t, COL2 + 18, y, COLW - 36, 22, C_FAINT);
        }
    }
    paint_when(COL2 + 18, CY0 + CP_CARD_H - 34, COLW - 36);
    paint_campme_assets(); /* W839: Claims, Scheine, Hangar, Kaufstand (eigene Daten, angemeldet) */
}

/* Selbsttest: Lage-Eckdaten (Zeilen je Spalte) */
int camp_layout_rows(void)
{
    return CW_ROWS_MAX;
}

/* Selbsttest: angezeigter Stand (Zustand der Kriegsdatei, Regionen, "zuletzt"-Hinweis) */
int campw_view(int *nreg, int *stale)
{
    if (nreg) *nreg = g_cw.war.nreg;
    if (stale) *stale = g_cw_stale;
    return g_cw_have ? g_cw.st_war : -2;
}
