/* launcher_gui_campme.c - W839 KAMP-K40b: eigene Kampagnendaten im Kampagnen-Tab (steelnet > Campaign).
 *
 * My pilot (unter der Pilotenkarte von W827): Claims mit Platz ("Place 2 of 7"), Bezugsscheine mit Ablauf (Countdown,
 * lokale Zeit), Hangar je Seite mit Belegung (x/600) und Kaufstand je Klasse der eigenen Seite (offen, Grenze erreicht,
 * gesperrt bis Turn X, Schein noetig/da). Transfer: Uebertrag am Round-Wechsel (Kandidaten mit Frist und Grenzen,
 * Auswahl, einmal senden; "nichts uebertragen" nur nach ausdruecklicher Bestaetigung), danach das Ergebnis (eigene
 * Wahl oder Automatik). Hinweis-Symbol an den Reitern My pilot (neuer Schein) und Transfer (Uebertrag offen), nur
 * wenn die Daten es sagen.
 *
 * Daten: steelnet-Konto-API campaign_pilot / campaign_carryover (PROTOKOLL.md "W838") ueber den vorhandenen Konto-Weg
 * (lach_run "camp-pilot"/"camp-carry", angemeldet mit Challenge + HMAC, launcher_camppilot.h = einzige Stelle fuer das
 * Format). Abruf nur, solange My pilot oder Transfer sichtbar ist, nur Stufe steelnet, nur im echten Fensterbetrieb,
 * hoechstens jede Minute (der Dienst haelt die Antwort je Konto 10 s; 6 Abrufe sofort, dann 1 je 15 s). 429 wartet
 * retry_after (mindestens 60 s) und behaelt den letzten Stand; off/Dienst ohne Aktion fragt erst nach 5 min wieder;
 * abgelehnte Anmeldung erst beim naechsten Oeffnen der Seite. Eine Auswahl geht genau einmal hinaus (keine
 * Wiederholung); nach 503/Netzfehler wird campaign_pilot neu geladen, weil die Auswahl schon gebucht sein kann.
 * Bilder/Selbsttest nie Netz (g_cp_dry zaehlt nur, Attrappen ueber campme_set/campx_result). Keine Ids, Adressen
 * oder Namen im Log. */
#include "launcher_gui_int.h"
#include "launcher_campwar.h"
#include "launcher_camppilot.h"
#include <time.h>

#define WM_APP_CAMPP (WM_APP + 83)
#define WM_APP_CAMPX (WM_APP + 84)
#define CAMPP_TIMER 839
#define CAMPP_TICK_MS 5000
#define CAMPP_POLL_MS 60000     /* hoechstens ein Abruf je Minute */
#define CAMPP_RATE_MS 60000     /* 429: mindestens 60 s Pause */
#define CAMPP_OFF_MS 300000     /* Dienst gibt die Daten (noch) nicht frei bzw. kennt die Aktion nicht: 5 min */
#define CAMPP_ERR_MS 120000     /* Netzfehler: 60 -> 120 s */
#define CP_MID " \xC2\xB7 "       /* Mittelpunkt mit Leerzeichen (UTF-8, Quelltext ASCII) */

/* Lage (logische Pixel): My pilot unten (unter der Pilotenkarte), Transfer ganze Seite */
#define CP_TOP_H 200            /* Hoehe der Pilotenkarte (launcher_gui_camp.c CP_CARD_H) */
#define CA_Y (CY0 + CP_TOP_H + 12)
#define CA_H 320
#define CA_ROW 24
#define CX_HEAD_H 112
#define CX_LIST_Y (CY0 + CX_HEAD_H + 12)
#define CX_LIST_H 338
#define CX_ROWS 8
#define CX_ROW_H 30
#define CX_BTN_Y (CX_LIST_Y + CX_LIST_H + 12)

/* Anzeige: Ergebnis des letzten Abrufs */
enum { CPK_LOADING = 0, CPK_OK, CPK_NOACC, CPK_RATE, CPK_OLDSRV, CPK_AUTH, CPK_NET, CPK_BAD };

typedef struct {
    HWND h;
    int gen, carry, round, none;
    char picks[80];
    char dir[1200];
    lcp_res_t r;
} campp_job_t;

static lcp_res_t g_cp;            /* letzter guter Stand (g_cp.ok) */
static int g_cp_kind;             /* CPK_* */
static int g_cp_stale;            /* letzter Abruf scheiterte, gezeigt wird der vorige Stand */
static SYSTEMTIME g_cp_when;
static int g_cp_busy, g_cp_gen, g_cp_fails, g_cp_rate_s;
static ULONGLONG g_cp_t0, g_cp_wait = CAMPP_POLL_MS;
static uint32_t g_cp_acct;        /* Konto des Stands (Wechsel -> vergessen) */
static long long g_cp_seen;       /* neuester gesehener Schein (held_since) - Hinweis "neuer Schein" */
/* Uebertrag */
static struct {
    int type;
    uint32_t serial;
} g_cx_sel[LCP_MAX_CAND];
static int g_cx_nsel, g_cx_page, g_cx_round;
static int g_cx_busy, g_cx_gen;
static int g_cx_check;            /* 1 = nach "ok", 2 = nach unsicherem Ausgang: naechster Stand entscheidet die Meldung */
static char g_cx_msg[240];
static COLORREF g_cx_msg_col;
int g_cx_sent_n, g_cx_sent_none;  /* Selbsttest: gesendete Auswahlen (Trockenlauf) */
char g_cx_sent_picks[80];

static long long cp_now(void)
{
    return g_cp_now_fix ? g_cp_now_fix : (long long)time(NULL);
}

int campme_page(int p)
{
    return p == P_CPILOT || p == P_CXFER;
}

static const lcp_pilot_t *cp_data(void)
{
    return g_cp.ok && g_cp.p.state == LCP_ST_OK ? &g_cp.p : NULL;
}

/* ------------------------------------------------------------------ */
/* Texte                                                               */
/* ------------------------------------------------------------------ */
static const char *cls_name(int cls)
{
    switch (cls) {
    case LCP_CL_GEN1: return LT("gui.cpl_cl_gen1");
    case LCP_CL_GEN2W: return LT("gui.cpl_cl_gen2w");
    case LCP_CL_GEN2S: return LT("gui.cpl_cl_gen2s");
    case LCP_CL_GEN3: return LT("gui.cpl_cl_gen3");
    case LCP_CL_JARN: return LT("gui.cpl_cl_jarn");
    default: return LT("gui.cpl_cl_jarc");
    }
}

static const char *tier_name(int tier)
{
    return cls_name(tier == LCP_T_GEN3 ? LCP_CL_GEN3 : LCP_CL_GEN2S);
}

static COLORREF side_col(int side)
{
    return side >= LCP_HSD && side <= LCP_RB ? camp_side_color(side) : RGB(0xB8, 0x9A, 0x5A); /* JAR: Sand */
}

/* Unix s -> "Sat 14:00" (lokale Zeit) */
static void fmt_when(long long t, char *out, size_t cap)
{
    static const char *const kDow[7] = { "gui.cpl_dow0", "gui.cpl_dow1", "gui.cpl_dow2", "gui.cpl_dow3",
                                         "gui.cpl_dow4", "gui.cpl_dow5", "gui.cpl_dow6" };
    ULARGE_INTEGER u;
    FILETIME ft;
    SYSTEMTIME su, sl;
    u.QuadPart = (ULONGLONG)(t + 11644473600LL) * 10000000ULL;
    ft.dwLowDateTime = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    if (t <= 0 || !FileTimeToSystemTime(&ft, &su) || !SystemTimeToTzSpecificLocalTime(NULL, &su, &sl)) {
        strcpy_s(out, cap, "-");
        return;
    }
    _snprintf_s(out, cap, _TRUNCATE, "%s %02d:%02d", LT(kDow[sl.wDayOfWeek % 7]), sl.wHour, sl.wMinute);
}

/* Restzeit: "3d 21h" / "5h 12m" / "14 min" */
static void fmt_left(long long secs, char *out, size_t cap)
{
    if (secs <= 0) {
        strcpy_s(out, cap, LT("gui.cpl_left_over"));
    } else if (secs >= 86400) {
        _snprintf_s(out, cap, _TRUNCATE, LT("gui.cpl_left_dh"), (int)(secs / 86400), (int)(secs % 86400 / 3600));
    } else if (secs >= 3600) {
        _snprintf_s(out, cap, _TRUNCATE, LT("gui.cpl_left_hm"), (int)(secs / 3600), (int)(secs % 3600 / 60));
    } else {
        _snprintf_s(out, cap, _TRUNCATE, LT("gui.cpl_left_m"), (int)((secs + 59) / 60));
    }
}

/* Turn-Zeile fuer die Pilotenkarte (launcher_gui_camp.c): 0 = keine Daten */
int campme_turn_text(char *out, size_t cap)
{
    const lcp_pilot_t *p = cp_data();
    char w[40];
    if (!p || p->round <= 0) return 0;
    if (p->turn_ends_at > 0) {
        fmt_when(p->turn_ends_at, w, sizeof w);
        _snprintf_s(out, cap, _TRUNCATE, LT("gui.cpl_turn_val"), p->round, p->turn, w);
    } else {
        _snprintf_s(out, cap, _TRUNCATE, LT("gui.cpl_turn_val0"), p->round, p->turn);
    }
    return 1;
}

/* Hinweis-Symbol am Reiter (nur aus den Daten): My pilot = Schein, der auf My pilot noch nicht gesehen wurde;
 * Transfer = Uebertrag offen (noch nicht gewaehlt, Frist laeuft). */
int camp_tab_badge(int page)
{
    const lcp_pilot_t *p = cp_data();
    if (!p || !hub_net_ready()) return 0;
    if (page == P_CPILOT) return lcp_voucher_newest(p) > g_cp_seen;
    if (page == P_CXFER) return lcp_carry_open(&p->carry, cp_now());
    return 0;
}

/* ------------------------------------------------------------------ */
/* Uebertrag: Auswahl                                                  */
/* ------------------------------------------------------------------ */
static int cx_is_sel(const lcp_cand_t *c)
{
    int k;
    for (k = 0; k < g_cx_nsel; k++) {
        if (g_cx_sel[k].type == c->type && g_cx_sel[k].serial == c->serial) return 1;
    }
    return 0;
}

/* Indizes der gewaehlten Kandidaten (in Listenreihenfolge) */
static int cx_sel_idx(const lcp_carry_t *c, int *idx, int cap)
{
    int k, n = 0;
    for (k = 0; k < c->ncand && n < cap; k++) {
        if (cx_is_sel(&c->cand[k])) idx[n++] = k;
    }
    return n;
}

static int cx_open(void)
{
    const lcp_pilot_t *p = cp_data();
    return p && lcp_carry_open(&p->carry, cp_now());
}

/* Gewaehlte Eintraege, die es nicht mehr gibt, fallen weg; neue Round -> leere Auswahl */
static void cx_prune(void)
{
    const lcp_pilot_t *p = cp_data();
    int k, n = 0, j;
    if (!p || !p->carry.have || p->carry.round != g_cx_round) {
        g_cx_nsel = 0;
        g_cx_page = 0;
        g_cx_round = p && p->carry.have ? p->carry.round : 0;
        return;
    }
    for (k = 0; k < g_cx_nsel; k++) {
        for (j = 0; j < p->carry.ncand; j++) {
            if (p->carry.cand[j].type == g_cx_sel[k].type && p->carry.cand[j].serial == g_cx_sel[k].serial) {
                g_cx_sel[n++] = g_cx_sel[k];
                break;
            }
        }
    }
    g_cx_nsel = n;
    if (g_cx_page * CX_ROWS >= p->carry.ncand) g_cx_page = 0;
}

/* Bedienelemente der Transfer-Seite an den Stand anpassen (Texte, Schalter, Freigabe) */
static void cx_sync(void)
{
    const lcp_pilot_t *p = cp_data();
    int k, idx[LCP_MAX_CAND], n, chk;
    char t[160];
    for (k = 0; k < CX_ROWS; k++) {
        int i = g_cx_page * CX_ROWS + k;
        HWND h = ctl(ID_CXF_ROW0 + k);
        if (!h) continue;
        if (p && i < p->carry.ncand) {
            const lcp_cand_t *c = &p->carry.cand[i];
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cxf_row"), lcp_vt_name(c->type), c->gen, lcp_side_short(c->side),
                        c->space);
            ui_settext_if(h, t);
            ui_set_checked(ID_CXF_ROW0 + k, cx_is_sel(c));
        }
    }
    n = p ? cx_sel_idx(&p->carry, idx, LCP_MAX_CAND) : 0;
    chk = p ? lcp_pick_check(&p->carry, idx, n, NULL, NULL) : LCP_PICK_BAD;
    if (ctl(ID_CXF_SEND)) EnableWindow(ctl(ID_CXF_SEND), chk == LCP_PICK_OK && !g_cx_busy);
    if (ctl(ID_CXF_NONE)) EnableWindow(ctl(ID_CXF_NONE), p && !g_cx_busy);
    if (ctl(ID_CXF_PREV)) EnableWindow(ctl(ID_CXF_PREV), g_cx_page > 0);
    if (ctl(ID_CXF_NEXT)) EnableWindow(ctl(ID_CXF_NEXT), p && (g_cx_page + 1) * CX_ROWS < p->carry.ncand);
}

static void cx_msg(const char *text, COLORREF c)
{
    strcpy_s(g_cx_msg, sizeof g_cx_msg, text ? text : "");
    g_cx_msg_col = c;
}

/* ------------------------------------------------------------------ */
/* Abruf                                                               */
/* ------------------------------------------------------------------ */
static DWORD WINAPI campp_thread(LPVOID v)
{
    campp_job_t *j = (campp_job_t *)v;
    lach_res_t *res = (lach_res_t *)calloc(1, sizeof *res);
    char e[48] = "";
    int rc = 1;
    if (res) {
        if (j->carry) {
            rc = lach_run("camp-carry", j->dir, NULL, j->none ? "" : j->picks, j->none ? "none" : "", j->round, 30000,
                          NULL, res, e, sizeof e);
        } else {
            rc = lach_run("camp-pilot", j->dir, NULL, NULL, NULL, 0, 30000, NULL, res, e, sizeof e);
        }
        j->r = res->camp;
        SecureZeroMemory(res, sizeof *res);
        free(res);
    }
    if (rc != 0) {
        j->r.ok = 0;
        if (!j->r.error[0]) strcpy_s(j->r.error, sizeof j->r.error, e[0] ? e : "helper");
    }
    if (!PostMessageW(j->h, j->carry ? WM_APP_CAMPX : WM_APP_CAMPP, (WPARAM)j->gen, (LPARAM)j)) {
        free(j);
    }
    return 0;
}

static int err_is(const lcp_res_t *r, const char *code)
{
    return strcmp(r->error, code) == 0;
}

static int err_auth(const lcp_res_t *r)
{
    return r->http == 401 || err_is(r, "auth_failed") || err_is(r, "hw_moved") || err_is(r, "pc_bound") ||
           err_is(r, "hw_required");
}

/* Ergebnis von campaign_pilot uebernehmen (auch Selbsttest/Bilder). Netz-/Dienstfehler und 429 behalten einen guten
 * Stand (Hinweis "zuletzt"); Leerzustaende ersetzen ihn. */
void campme_set(const lcp_res_t *r, int hh, int mm)
{
    int keep = 0;
    if (g_acc.have) g_cp_acct = g_acc.account; /* Stand gehoert zu diesem Konto */
    if (r->ok) {
        g_cp = *r;
        g_cp_kind = CPK_OK;
        g_cp_fails = 0;
        g_cp_wait = r->p.state == LCP_ST_OFF ? CAMPP_OFF_MS : CAMPP_POLL_MS;
    } else if (err_is(r, "no_account")) {
        memset(&g_cp, 0, sizeof g_cp);
        g_cp_kind = CPK_NOACC;
    } else if (r->http == 429 || err_is(r, "rate_limited")) {
        ULONGLONG ra = (ULONGLONG)(r->retry_after > 0 ? r->retry_after : 0) * 1000;
        g_cp_wait = ra < CAMPP_RATE_MS ? CAMPP_RATE_MS : ra > CAMPP_OFF_MS ? CAMPP_OFF_MS : ra;
        g_cp_rate_s = (int)(g_cp_wait / 1000);
        keep = g_cp.ok;
        if (!keep) g_cp_kind = CPK_RATE;
    } else if (err_auth(r)) {
        memset(&g_cp, 0, sizeof g_cp);
        g_cp_kind = CPK_AUTH; /* kein neuer Versuch bis zum naechsten Oeffnen der Seite */
    } else if (r->http == 404 || err_is(r, "not_found")) {
        memset(&g_cp, 0, sizeof g_cp);
        g_cp_kind = CPK_OLDSRV;
        g_cp_wait = CAMPP_OFF_MS;
    } else { /* Netz, Pin, Zeitablauf, 5xx, kaputte Antwort */
        if (g_cp_fails < 4) g_cp_fails++;
        g_cp_wait = g_cp_fails > 1 ? CAMPP_ERR_MS : CAMPP_POLL_MS;
        keep = g_cp.ok;
        if (!keep) {
            memset(&g_cp, 0, sizeof g_cp);
            g_cp_kind = err_is(r, "bad") && r->http == 200 ? CPK_BAD : CPK_NET;
        }
    }
    g_cp_stale = keep;
    if (!keep) {
        if (hh >= 0) {
            memset(&g_cp_when, 0, sizeof g_cp_when);
            g_cp_when.wHour = (WORD)hh;
            g_cp_when.wMinute = (WORD)mm;
        } else {
            GetLocalTime(&g_cp_when);
        }
    }
    cx_prune();
    if (g_cx_check && r->ok) { /* nach dem Senden: ist die Auswahl gebucht? */
        const lcp_pilot_t *p = cp_data();
        if (p && p->carry.have && p->carry.decided != LCP_DEC_NONE) {
            cx_msg(LT("gui.cxf_msg_saved"), C_OK);
        } else if (g_cx_check == 2) {
            cx_msg(LT("gui.cxf_msg_unsaved"), C_WARN);
        }
        g_cx_check = 0;
    }
    if (g_page == P_CPILOT && cp_data()) g_cp_seen = lcp_voucher_newest(cp_data()); /* My pilot zeigt die Scheine */
    if (g_hwnd && camp_page(g_page)) {
        cx_sync();
        ui_refresh_visibility();
        redraw_all();
    }
}

/* Bilder/Selbsttest: alles vergessen */
void campme_reset(void)
{
    g_cp_gen++;
    g_cx_gen++;
    g_cp_busy = g_cx_busy = 0;
    memset(&g_cp, 0, sizeof g_cp);
    g_cp_kind = CPK_LOADING;
    g_cp_stale = 0;
    g_cp_t0 = 0;
    g_cp_wait = CAMPP_POLL_MS;
    g_cp_fails = 0;
    g_cp_seen = 0;
    g_cx_nsel = g_cx_page = g_cx_round = 0;
    g_cx_check = 0;
    g_cx_msg[0] = '\0';
}

/* Abruf anstossen (force: Abstand ignorieren, z. B. nach dem Senden). 1 = gestartet (Selbsttest: gezaehlt). */
int campme_kick(int force)
{
    campp_job_t *j;
    HANDLE th;
    ULONGLONG now = GetTickCount64();
    if (!campme_page(g_page) || !hub_net_ready() || g_cp_busy || !g_hwnd) return 0;
    if (g_o.shot != 0 && !g_cp_dry) return 0; /* Bilder: Stand aus campme_set bleibt, nie Kontodatei/Netz */
    if (g_o.shot == 0) acc_ensure_loaded();
    if (g_acc.have && g_acc.account != g_cp_acct) { /* anderes Konto: Stand des vorigen nie zeigen */
        uint32_t a = g_acc.account;
        campme_reset();
        g_cp_acct = a;
    }
    if (!g_acc.have) {
        if (g_cp_kind != CPK_NOACC) {
            lcp_res_t r;
            memset(&r, 0, sizeof r);
            strcpy_s(r.error, sizeof r.error, "no_account");
            campme_set(&r, -1, 0);
        }
        return 0;
    }
    if (g_cp_kind == CPK_NOACC) { /* Konto inzwischen da */
        g_cp_kind = CPK_LOADING;
        g_cp_t0 = 0;
    }
    if (g_cp_kind == CPK_AUTH && !force) return 0;
    if (!force && g_cp_t0 != 0 && now - g_cp_t0 < g_cp_wait) return 0;
#if SB_LAUNCHER_SELFTEST /* W939 V8: Trockenlauf nur im Test-Launcher (launcher_testhooks.h) */
    if (g_cp_dry) {
        g_cp_dry_n++;
        g_cp_t0 = now;
        return 1;
    }
#endif
    if (!g_snp_live || g_o.shot != 0 || !IsWindowVisible(g_hwnd) || IsIconic(g_hwnd)) return 0;
    j = (campp_job_t *)calloc(1, sizeof *j);
    if (!j) return 0;
    j->h = g_hwnd;
    j->gen = ++g_cp_gen;
    acc_dir_get(j->dir, sizeof j->dir);
    th = CreateThread(NULL, 0, campp_thread, j, 0, NULL);
    if (!th) {
        free(j);
        return 0;
    }
    CloseHandle(th);
    g_cp_busy = 1;
    g_cp_t0 = now;
    return 1;
}

/* Ergebnis einer Auswahl (auch Selbsttest). Ausgang unsicher (503, Netz, Frist) -> campaign_pilot neu laden. */
void campx_result(const lcp_res_t *r)
{
    char t[200];
    g_cx_busy = 0;
    if (r->ok) {
        static const struct {
            const char *code, *key;
        } kSt[] = {
            { "decided", "gui.cxf_st_decided" },       { "too_late", "gui.cxf_st_too_late" },
            { "not_candidate", "gui.cxf_st_not_cand" }, { "too_many_gen1", "gui.cxf_st_gen1" },
            { "too_many_gen2", "gui.cxf_st_gen2" },     { "hangar", "gui.cxf_st_hangar" },
            { "no_carryover", "gui.cxf_st_none" },      { "no_player", "gui.cpl_noplayer" },
            { "suspended", "gui.cpl_suspended" },       { "rules_off", "gui.cpl_rulesoff" },
        };
        size_t k;
        if (strcmp(r->status, "ok") == 0) {
            cx_msg(LT("gui.cxf_msg_ok"), C_DIM);
            g_cx_check = 1;
        } else {
            cx_msg(LT("gui.cxf_msg_refused"), C_WARN);
            for (k = 0; k < sizeof kSt / sizeof kSt[0]; k++) {
                if (strcmp(r->status, kSt[k].code) == 0) cx_msg(LT(kSt[k].key), C_WARN);
            }
        }
    } else if (r->http == 429 || err_is(r, "rate_limited")) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cxf_msg_rate"), r->retry_after > 0 ? r->retry_after : 30);
        cx_msg(t, C_WARN);
    } else if (r->http == 404 || err_is(r, "not_found")) {
        cx_msg(LT("gui.cxf_msg_off"), C_WARN);
    } else if (err_auth(r)) {
        cx_msg(LT("gui.cpl_auth"), C_WARN);
    } else if (r->http == 400) {
        cx_msg(LT("gui.cxf_msg_bad"), C_WARN);
    } else { /* 503 server_busy, Netz, Zeitablauf: vielleicht gebucht -> nachsehen statt erneut senden */
        cx_msg(LT("gui.cxf_msg_unsure"), C_WARN);
        g_cx_check = 2;
    }
    if (r->ok || g_cx_check) campme_kick(1);
    if (g_hwnd && camp_page(g_page)) {
        cx_sync();
        redraw_all();
    }
}

/* Auswahl senden (einmal, nie wiederholt). none = ausdrueckliche leere Auswahl. */
static void cx_send(int none)
{
    const lcp_pilot_t *p = cp_data();
    int idx[LCP_MAX_CAND], n, k, type[LCP_MAX_PICKS];
    uint32_t serial[LCP_MAX_PICKS];
    campp_job_t *j;
    HANDLE th;
    if (!p || g_cx_busy || !cx_open()) return;
    n = none ? 0 : cx_sel_idx(&p->carry, idx, LCP_MAX_CAND);
    if (!none && lcp_pick_check(&p->carry, idx, n, NULL, NULL) != LCP_PICK_OK) return;
    for (k = 0; k < n; k++) {
        type[k] = p->carry.cand[idx[k]].type;
        serial[k] = p->carry.cand[idx[k]].serial;
    }
    j = (campp_job_t *)calloc(1, sizeof *j);
    if (!j) return;
    j->carry = 1;
    j->none = none;
    j->round = p->carry.round;
    lcp_picks_fmt(type, serial, n, j->picks, sizeof j->picks);
    g_cx_msg[0] = '\0';
    if (g_cp_dry || g_o.shot != 0) { /* Selbsttest/Bilder: nie Netz, nur festhalten */
        g_cx_sent_n++;
        g_cx_sent_none = none;
        strcpy_s(g_cx_sent_picks, sizeof g_cx_sent_picks, j->picks);
        free(j);
        g_cx_busy = 1;
        cx_sync();
        return;
    }
    j->h = g_hwnd;
    j->gen = ++g_cx_gen;
    acc_dir_get(j->dir, sizeof j->dir);
    th = CreateThread(NULL, 0, campp_thread, j, 0, NULL);
    if (!th) {
        free(j);
        return;
    }
    CloseHandle(th);
    g_cx_busy = 1;
    cx_msg(LT("gui.cxf_msg_sending"), C_DIM);
    cx_sync();
    redraw_all();
}

/* Rueckfrage vor dem Senden (die Wahl ist endgueltig; "nichts" besonders deutlich) */
static void cx_confirm(int none)
{
    const lcp_pilot_t *p = cp_data();
    char names[200] = "", q[480];
    int idx[LCP_MAX_CAND], n, k;
    if (!p || !cx_open()) return;
    if (none) {
        if (ui_msgbox(g_hwnd, LT("gui.cxf_none_q"), LT("gui.cxf_none_t"), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) ==
            IDYES)
            cx_send(1);
        return;
    }
    n = cx_sel_idx(&p->carry, idx, LCP_MAX_CAND);
    for (k = 0; k < n; k++) { /* W903 R1: nie strcat_s auf einem womoeglich vollen Puffer (bis 64 Kandidaten) */
        if (!lcw_join(names, sizeof names, ", ", lcp_vt_name(p->carry.cand[idx[k]].type))) break;
    }
    _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.cxf_send_q"), names);
    if (ui_msgbox(g_hwnd, q, LT("gui.cxf_send_t"), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) cx_send(0);
}

int campme_wndproc(UINT msg, WPARAM wp, LPARAM lp)
{
    static int last_min = -1;
    if (msg == WM_TIMER && wp == CAMPP_TIMER) {
        if (!campme_page(g_page)) {
            KillTimer(g_hwnd, CAMPP_TIMER);
        } else {
            SYSTEMTIME s;
            campme_kick(0);
            GetLocalTime(&s);
            if (s.wMinute != last_min) { /* Countdown minutengenau */
                last_min = s.wMinute;
                cx_sync();
                ui_refresh_visibility();
                redraw_all();
            }
        }
        return 1;
    }
    if (msg == WM_APP_CAMPP) {
        campp_job_t *j = (campp_job_t *)lp;
        if (j && (int)wp == g_cp_gen && g_cp_busy) {
            g_cp_busy = 0;
            campme_set(&j->r, -1, 0);
        }
        if (j) SecureZeroMemory(j, sizeof *j);
        free(j);
        return 1;
    }
    if (msg == WM_APP_CAMPX) {
        campp_job_t *j = (campp_job_t *)lp;
        if (j && (int)wp == g_cx_gen && g_cx_busy) campx_result(&j->r);
        if (j) SecureZeroMemory(j, sizeof *j);
        free(j);
        return 1;
    }
    return 0;
}

void campme_page_shown(int page)
{
    if (!g_hwnd) return;
    if (campme_page(page)) {
        SetTimer(g_hwnd, CAMPP_TIMER, CAMPP_TICK_MS, NULL);
        if (g_cp_kind == CPK_AUTH && (g_o.shot == 0 || g_cp_dry)) { /* neues Oeffnen = ein neuer Versuch */
            g_cp_kind = CPK_LOADING;
            g_cp_t0 = 0;
        }
        if (page == P_CPILOT && cp_data()) g_cp_seen = lcp_voucher_newest(cp_data());
        cx_sync();
        campme_kick(0);
    } else {
        KillTimer(g_hwnd, CAMPP_TIMER);
    }
}

/* ------------------------------------------------------------------ */
/* Bedienelemente                                                      */
/* ------------------------------------------------------------------ */
void campme_build(HWND w)
{
    int k;
    for (k = 0; k < CX_ROWS; k++) {
        mk(w, K_TOGGLE, ID_CXF_ROW0 + k, P_CXFER, CX0 + 18, CX_LIST_Y + 44 + k * CX_ROW_H, CW - 36, 28, "", 0);
    }
    mk(w, K_BTN, ID_CXF_PREV, P_CXFER, CX0 + CW - 18 - 2 * 96 - 8, CX_LIST_Y + CX_LIST_H - 42, 96, 28,
       LT("gui.cxf_prev"), 0);
    mk(w, K_BTN, ID_CXF_NEXT, P_CXFER, CX0 + CW - 18 - 96, CX_LIST_Y + CX_LIST_H - 42, 96, 28, LT("gui.cxf_next"), 0);
    mk(w, K_ACCENT, ID_CXF_SEND, P_CXFER, CX0, CX_BTN_Y, 230, 32, LT("gui.cxf_send"), 0);
    mk(w, K_BTN, ID_CXF_NONE, P_CXFER, CX0 + 242, CX_BTN_Y, 200, 32, LT("gui.cxf_nothing"), 0);
}

void campme_relabel(void)
{
    if (ctl(ID_CXF_PREV)) ui_settext(ctl(ID_CXF_PREV), LT("gui.cxf_prev"));
    if (ctl(ID_CXF_NEXT)) ui_settext(ctl(ID_CXF_NEXT), LT("gui.cxf_next"));
    if (ctl(ID_CXF_SEND)) ui_settext(ctl(ID_CXF_SEND), LT("gui.cxf_send"));
    if (ctl(ID_CXF_NONE)) ui_settext(ctl(ID_CXF_NONE), LT("gui.cxf_nothing"));
    cx_sync();
}

/* -1 = keine Vorgabe */
int campme_visible(int id, int page)
{
    const lcp_pilot_t *p;
    int open;
    if (!(id >= ID_CXF_ROW0 && id <= ID_CXF_NONE)) return -1;
    p = cp_data();
    open = page == P_CXFER && hub_net_ready() && cx_open();
    if (id >= ID_CXF_ROW0 && id < ID_CXF_ROW0 + CX_ROWS) {
        return open && g_cx_page * CX_ROWS + (id - ID_CXF_ROW0) < p->carry.ncand;
    }
    if (id == ID_CXF_PREV || id == ID_CXF_NEXT) return open && p->carry.ncand > CX_ROWS;
    return open; /* Senden / nichts */
}

int campme_command(int id, int code)
{
    const lcp_pilot_t *p = cp_data();
    if (id >= ID_CXF_ROW0 && id < ID_CXF_ROW0 + CX_ROWS) {
        int i = g_cx_page * CX_ROWS + (id - ID_CXF_ROW0), k;
        if (code == BN_CLICKED && p && i < p->carry.ncand && !g_cx_busy) {
            const lcp_cand_t *c = &p->carry.cand[i];
            if (cx_is_sel(c)) {
                for (k = 0; k < g_cx_nsel; k++) {
                    if (g_cx_sel[k].type == c->type && g_cx_sel[k].serial == c->serial) {
                        g_cx_sel[k] = g_cx_sel[--g_cx_nsel];
                        break;
                    }
                }
            } else if (g_cx_nsel < LCP_MAX_CAND) {
                g_cx_sel[g_cx_nsel].type = c->type;
                g_cx_sel[g_cx_nsel].serial = c->serial;
                g_cx_nsel++;
            }
            g_cx_msg[0] = '\0';
            cx_sync();
            redraw_all();
        }
        return 1;
    }
    if (id == ID_CXF_PREV || id == ID_CXF_NEXT) {
        if (code == BN_CLICKED && p) {
            int np = g_cx_page + (id == ID_CXF_NEXT ? 1 : -1);
            if (np >= 0 && np * CX_ROWS < p->carry.ncand) g_cx_page = np;
            cx_sync();
            ui_refresh_visibility();
            redraw_all();
        }
        return 1;
    }
    if (id == ID_CXF_SEND || id == ID_CXF_NONE) {
        if (code == BN_CLICKED) cx_confirm(id == ID_CXF_NONE);
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Zeichnen                                                            */
/* ------------------------------------------------------------------ */
/* Leer-/Fehlerzustand als Text (NULL = Daten da) */
static const char *cp_state_text(char *buf, size_t cap)
{
    if (g_cp_kind == CPK_OK) {
        switch (g_cp.p.state) {
        case LCP_ST_OK: return NULL;
        case LCP_ST_NO_PLAYER: return LT("gui.cpl_noplayer");
        case LCP_ST_SUSPENDED: return LT("gui.cpl_suspended");
        case LCP_ST_RULES_OFF: return LT("gui.cpl_rulesoff");
        case LCP_ST_OFF: return LT("gui.cpl_off");
        default: return LT("gui.cpl_unavail");
        }
    }
    switch (g_cp_kind) {
    case CPK_NOACC: return LT("gui.cpl_noacc");
    case CPK_RATE:
        _snprintf_s(buf, cap, _TRUNCATE, LT("gui.cpl_rate"), g_cp_rate_s);
        return buf;
    case CPK_OLDSRV: return LT("gui.cpl_oldsrv");
    case CPK_AUTH: return LT("gui.cpl_auth");
    case CPK_NET: return LT("gui.cpl_net");
    case CPK_BAD: return LT("gui.cw_bad");
    default: return LT("gui.cw_loading");
    }
}

static void cp_paint_when(int x, int y, int w)
{
    char t[120];
    if (g_cp_kind != CPK_OK) return;
    _snprintf_s(t, sizeof t, _TRUNCATE, LT(g_cp_stale ? "gui.cw_stale" : "gui.cw_upd"), g_cp_when.wHour,
                g_cp_when.wMinute);
    L_text(F_TINY, t, x, y, w, 22, g_cp_stale ? C_WARN : C_FAINT, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
}

static void sec_head(const char *t, int x, int y, int w)
{
    label1(F_TINY, t, x, y, w, 18, C_FAINT);
    L_fill(x, y + 19, w, 1, RGB(255, 255, 255), 22, 0);
}

/* W924 (K22): Items des Piloten (Original-Drops, gespeicherter Pilotdatensatz), zweispaltig bis bottom; was nicht
 * passt, als "+N weitere" in der letzten Zelle. Gibt das neue y zurueck. */
static int paint_items(const lcp_pilot_t *p, int x, int y, int bottom)
{
    char t[120];
    int cw = (COLW - 36 - 12) / 2, rows, cells, k;
    sec_head(LT("gui.cpl_items_h"), x + 18, y, COLW - 36);
    y += 24;
    if (p->nitem == 0) {
        label(F_TINY, LT("gui.cpl_items_none"), x + 18, y, COLW - 36, 36, C_DIM);
        return y + 38;
    }
    rows = (bottom - y) / 20;
    if (rows < 1) rows = 1;
    cells = rows * 2;
    for (k = 0; k < p->nitem && k < cells; k++) {
        int cx = x + 18 + (k % 2) * (cw + 12), cy = y + (k / 2) * 20;
        if (k == cells - 1 && p->nitem > cells) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_more"), p->nitem - k);
            label1(F_TINY, t, cx, cy, cw, 20, C_FAINT);
            break;
        }
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cpl_item_row"), lcp_item_name(p->item[k].item), p->item[k].count);
        L_text(F_TINY, t, cx, cy, cw, 20, C_TEXT, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    k = p->nitem < cells ? p->nitem : cells;
    return y + (k + 1) / 2 * 20 + 2;
}

static void paint_claims(const lcp_pilot_t *p, int x, int y0)
{
    char t[200], w[40], l[40];
    int y = y0 + 44, k, shown = 0;
    long long now = cp_now();
    card(x, y0, COLW, CA_H, LT("gui.cpl_claims_title"));
    sec_head(LT("gui.cpl_claims_h"), x + 18, y, COLW - 36);
    y += 24;
    if (p->nclaim == 0) {
        label(F_TINY, LT("gui.cpl_claims_none"), x + 18, y, COLW - 36, 40, C_DIM);
        y += 44;
    }
    for (k = 0; k < p->nclaim && shown < 4; k++, shown++, y += CA_ROW) {
        const lcp_claim_t *c = &p->claim[k];
        L_fill(x + 18, y + 7, 8, 8, side_col(c->side), 255, 4);
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s" CP_MID "%s", tier_name(c->tier), lcp_side_short(c->side));
        label1(F_SMALL, t, x + 32, y, COLW - 50 - 130, 22, C_TEXT);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cpl_claim_place"), c->place, c->of);
        L_text(F_SEMI, t, x + COLW - 18 - 130, y, 130, 22, c->place == 1 ? C_ACCENT_HI : C_TEXT,
               DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    }
    if (p->nclaim > shown) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_more"), p->nclaim - shown);
        label1(F_TINY, t, x + 32, y, COLW - 50, 20, C_FAINT);
        y += 22;
    }
    y += 8;
    sec_head(LT("gui.cpl_vouch_h"), x + 18, y, COLW - 36);
    y += 24;
    if (p->nvoucher == 0) {
        label(F_TINY, LT("gui.cpl_vouch_none"), x + 18, y, COLW - 36, 40, C_DIM);
    }
    for (k = 0; k < p->nvoucher && k < 2; k++, y += 42) {
        const lcp_voucher_t *v = &p->voucher[k];
        long long left = v->expires_at - now;
        L_fill(x + 18, y + 7, 8, 8, side_col(v->side), 255, 4);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cpl_vouch_row"), tier_name(v->tier), lcp_side_short(v->side));
        label1(F_SMALL, t, x + 32, y, COLW - 50, 22, C_TEXT);
        fmt_when(v->expires_at, w, sizeof w);
        fmt_left(left, l, sizeof l);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cpl_vouch_line"),
                    LT(v->source == LCP_SRC_TOD ? "gui.cpl_src_tod" : "gui.cpl_src_convoy"), w, l);
        label1(F_TINY, t, x + 32, y + 20, COLW - 50, 20, left < 86400 ? C_WARN : C_DIM);
    }
    if (p->nvoucher > 2) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_more"), p->nvoucher - 2);
        label1(F_TINY, t, x + 32, y, COLW - 50, 20, C_FAINT);
        y += 22;
    }
    if (p->nvoucher == 0) y += 24;
    y = paint_items(p, x, y + 4, y0 + CA_H - 12);
    if (y + 4 <= y0 + CA_H - 44) { /* Hinweis nur, wenn Platz bleibt */
        label(F_TINY, LT("gui.cpl_claims_hint"), x + 18, y0 + CA_H - 44, COLW - 36, 36, C_FAINT);
    }
}

static void paint_hangar(const lcp_pilot_t *p, int x, int y0)
{
    char t[160];
    int y = y0 + 44, k, side = p->side, bx = x + 66, bw = COLW - 36 - 48 - 150;
    card(x, y0, COLW, CA_H, LT("gui.cpl_hangar_title"));
    sec_head(LT("gui.cpl_hangar_h"), x + 18, y, COLW - 36);
    y += 26;
    if (p->nhangar == 0) {
        label1(F_TINY, LT("gui.cpl_hangar_none"), x + 18, y, COLW - 36, 22, C_DIM);
        y += 26;
    }
    for (k = 0; k < p->nhangar; k++, y += 26) {
        const lcp_hangar_t *h = &p->hangar[k];
        int cap = h->capacity > 0 ? h->capacity : 1, fill = h->used > cap ? cap : h->used;
        label1(F_SEMI, lcp_side_short(h->side), x + 18, y, 46, 22, side_col(h->side));
        L_fill(bx, y + 8, bw, 6, RGB(255, 255, 255), 22, 3);
        if (fill > 0) L_fill(bx, y + 8, bw * fill / cap < 3 ? 3 : bw * fill / cap, 6, side_col(h->side), 255, 3);
        char nv[48];
        camp_count(nv, sizeof nv, "gui.cw_u_vts", "gui.cw_u_vts_1", h->count);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cpl_hangar_row"), h->used, h->capacity, nv);
        L_text(F_TINY, t, x + COLW - 18 - 146, y, 146, 22, h->used >= h->capacity && h->capacity ? C_WARN : C_TEXT,
               DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    }
    y += 6;
    if (side == LCP_NONE && p->npurch > 0) side = p->purch[0].side; /* ohne Seite: die erste gelieferte */
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cpl_purch_h"), side ? lcp_side_short(side) : "-");
    sec_head(t, x + 18, y, COLW - 36);
    y += 24;
    {
        int cls, any = 0;
        for (cls = 0; cls < LCP_CL_N; cls++) { /* feste Reihenfolge Gen 1 .. JAR */
            for (k = 0; k < p->npurch; k++) {
                const lcp_purchase_t *u = &p->purch[k];
                COLORREF c = C_TEXT;
                if (u->side != side || u->cls != cls) continue;
                label1(F_SMALL, cls_name(cls), x + 18, y, 150, 22, C_TEXT);
                switch (u->state) {
                case LCP_PS_OPEN:
                    if (u->left >= 0) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cpl_ps_left"), u->left);
                    else strcpy_s(t, sizeof t, LT("gui.cpl_ps_open"));
                    c = C_OK;
                    break;
                case LCP_PS_LIMIT:
                    strcpy_s(t, sizeof t, LT("gui.cpl_ps_limit"));
                    c = C_WARN;
                    break;
                case LCP_PS_LOCKED:
                    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cpl_ps_locked"), u->from_turn);
                    c = C_DIM;
                    break;
                case LCP_PS_VOUCHER:
                    strcpy_s(t, sizeof t, LT("gui.cpl_ps_voucher"));
                    c = C_ACCENT_HI;
                    break;
                default:
                    strcpy_s(t, sizeof t, LT("gui.cpl_ps_novoucher"));
                    c = C_DIM;
                    break;
                }
                L_text(F_TINY, t, x + 18 + 150, y, COLW - 36 - 150, 22, c,
                       DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                y += 22;
                any = 1;
                break;
            }
        }
        if (!any) label1(F_TINY, LT("gui.cpl_purch_none"), x + 18, y, COLW - 36, 22, C_DIM);
    }
    cp_paint_when(x + 180, y0 + 12, COLW - 198); /* Stand rechts in der Titelzeile (unten ist Platz fuer 4 Klassen) */
}

/* My pilot: Kartenzeile unter der Pilotenkarte (launcher_gui_camp.c paint_camp_pilot) */
void paint_campme_assets(void)
{
    char buf[200];
    const char *m = cp_state_text(buf, sizeof buf);
    const lcp_pilot_t *p = cp_data();
    if (m || !p) {
        card(CX0, CA_Y, CW, 150, LT("gui.cpl_assets_title"));
        label(F_TINY, m ? m : LT("gui.cw_loading"), CX0 + 18, CA_Y + 44, CW - 36, 60,
              g_cp_kind == CPK_BAD || g_cp_kind == CPK_RATE || g_cp_kind == CPK_AUTH ? C_WARN : C_DIM);
        return;
    }
    paint_claims(p, CX0, CA_Y);
    paint_hangar(p, COL2, CA_Y);
}

/* Preis/Nachschub-Zeile des Uebertrags */
static void cx_extra_line(const lcp_carry_t *c, char *out, size_t cap)
{
    char t[120];
    int k;
    out[0] = '\0';
    if (c->has_prize) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cxf_prize"), lcp_vt_name(c->prize_type), lcp_side_short(c->prize_side));
        lcw_utf8_trim(t);
        lcw_join(out, cap, CP_MID, t); /* W903 R1: Teile ueber lcw_join (nie strcat_s auf vollem Puffer) */
    }
    for (k = 0; k < c->nsupply; k++) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT(c->supply[k].reason == LCP_SUP_WINNER ? "gui.cxf_win" : "gui.cxf_sp"),
                    c->supply[k].amount);
        lcw_utf8_trim(t);
        if (!lcw_join(out, cap, CP_MID, t)) break;
    }
}

static void paint_xfer_result(const lcp_carry_t *c)
{
    char t[240], w[40];
    int k, y = CY0 + 76, n = 0;
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cxf_title_r"), c->round);
    card(CX0, CY0, CW, 380, t);
    if (c->decided == LCP_DEC_NONE) { /* Frist vorbei, noch keine Entscheidung gemeldet */
        label(F_SMALL, LT("gui.cxf_expired"), CX0 + 18, CY0 + 44, CW - 36, 48, C_DIM);
    } else {
        fmt_when(c->deadline, w, sizeof w);
        label1(F_SEMI, LT(c->decided == LCP_DEC_AUTO ? "gui.cxf_dec_auto" : "gui.cxf_dec_pilot"), CX0 + 18, CY0 + 44,
               CW - 36, 24, c->decided == LCP_DEC_AUTO ? C_TEXT : C_ACCENT_HI);
        for (k = 0; k < c->ncand; k++) {
            const lcp_cand_t *e = &c->cand[k];
            if (!e->chosen) continue;
            if (n < 8) {
                L_fill(CX0 + 18, y + 7, 8, 8, side_col(e->side), 255, 4);
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cxf_row"), lcp_vt_name(e->type), e->gen,
                            lcp_side_short(e->side), e->space);
                label1(F_SMALL, t, CX0 + 32, y, CW - 50, 22, C_TEXT);
                y += 26;
            }
            n++;
        }
        if (n == 0) {
            label1(F_SMALL, LT("gui.cxf_dec_nothing"), CX0 + 18, y, CW - 36, 22, C_DIM);
            y += 26;
        } else if (n > 8) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cw_more"), n - 8);
            label1(F_TINY, t, CX0 + 32, y, CW - 50, 20, C_FAINT);
            y += 22;
        }
    }
    cx_extra_line(c, t, sizeof t);
    if (t[0]) label1(F_TINY, t, CX0 + 18, CY0 + 380 - 74, CW - 36, 20, C_DIM);
    if (g_cx_msg[0]) label1(F_TINY, g_cx_msg, CX0 + 18, CY0 + 380 - 52, CW - 36, 20, g_cx_msg_col);
    cp_paint_when(CX0 + 18, CY0 + 380 - 34, CW - 36);
}

void paint_camp_xfer(void)
{
    char buf[240], t[240], w[40], l[40];
    const char *m;
    const lcp_pilot_t *p;
    const lcp_carry_t *c;
    int idx[LCP_MAX_CAND], n, g1, g2, chk;
    if (!hub_net_ready()) {
        camp_paint_off(LT("gui.cw_xfer_title"));
        return;
    }
    m = cp_state_text(buf, sizeof buf);
    p = cp_data();
    if (m || !p) {
        card(CX0, CY0, CW, 150, LT("gui.cw_xfer_title"));
        label(F_TINY, m ? m : LT("gui.cw_loading"), CX0 + 18, CY0 + 44, CW - 36, 60,
              g_cp_kind == CPK_BAD || g_cp_kind == CPK_RATE || g_cp_kind == CPK_AUTH ? C_WARN : C_DIM);
        return;
    }
    c = &p->carry;
    if (!c->have) {
        card(CX0, CY0, CW, 170, LT("gui.cw_xfer_title"));
        label1(F_BODY, LT("gui.cxf_nothing_now"), CX0 + 18, CY0 + 46, CW - 36, 26, C_TEXT);
        label(F_TINY, LT("gui.cxf_nothing_text"), CX0 + 18, CY0 + 80, CW - 36, 52, C_DIM);
        cp_paint_when(CX0 + 18, CY0 + 170 - 34, CW - 36);
        return;
    }
    if (!lcp_carry_open(c, cp_now())) {
        paint_xfer_result(c);
        return;
    }
    /* Kopf: Frist, Grenzen, Preis/Nachschub */
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cxf_title_r"), c->round);
    card(CX0, CY0, CW, CX_HEAD_H, t);
    fmt_when(c->deadline, w, sizeof w);
    fmt_left(c->deadline - cp_now(), l, sizeof l);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cxf_until"), w, l);
    label1(F_SEMI, t, CX0 + 18, CY0 + 42, CW - 36, 22, c->deadline - cp_now() < 86400 ? C_WARN : C_ACCENT_HI);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT(c->ranked ? "gui.cxf_limits_rank" : "gui.cxf_limits"), c->max_gen1, c->max_gen2);
    label1(F_TINY, t, CX0 + 18, CY0 + 64, CW - 36, 20, C_DIM);
    cx_extra_line(c, t, sizeof t);
    if (t[0]) label1(F_TINY, t, CX0 + 18, CY0 + 84, CW - 36, 20, C_DIM);
    /* Liste (Schalter = Bedienelemente), Stand der Auswahl */
    n = cx_sel_idx(c, idx, LCP_MAX_CAND);
    chk = lcp_pick_check(c, idx, n, &g1, &g2);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cxf_list_title"), c->ncand);
    card(CX0, CX_LIST_Y, CW, CX_LIST_H, t);
    if (c->ncand == 0) label(F_TINY, LT("gui.cxf_list_none"), CX0 + 18, CX_LIST_Y + 44, CW - 36, 40, C_DIM);
    if (c->ncand > CX_ROWS) {
        int pages = (c->ncand + CX_ROWS - 1) / CX_ROWS;
        _snprintf_s(t, sizeof t, _TRUNCATE, "%d / %d", g_cx_page + 1, pages);
        L_text(F_TINY, t, CX0 + CW - 18 - 2 * 96 - 8 - 70, CX_LIST_Y + CX_LIST_H - 42, 62, 28, C_DIM,
               DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    }
    if (chk == LCP_PICK_GEN1) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cxf_sel_gen1"), c->max_gen1);
    } else if (chk == LCP_PICK_GEN2) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cxf_sel_gen2"), c->max_gen2);
    } else if (chk == LCP_PICK_EMPTY) {
        strcpy_s(t, sizeof t, LT("gui.cxf_sel_empty"));
    } else {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.cxf_sel"), g1, g2);
    }
    label1(F_TINY, t, CX0 + 18, CX_LIST_Y + CX_LIST_H - 40, CW - 36 - 2 * 96 - 8 - 80, 22,
           chk == LCP_PICK_GEN1 || chk == LCP_PICK_GEN2 ? C_WARN : C_DIM);
    /* Meldung rechts neben den Knoepfen */
    if (g_cx_msg[0]) {
        label(F_TINY, g_cx_msg, CX0 + 454, CX_BTN_Y - 4, CW - 454, 40, g_cx_msg_col);
    } else {
        cp_paint_when(CX0 + 454, CX_BTN_Y + 5, CW - 454);
    }
}

/* Selbsttest: Anzeige-Zustand (CPK_*), Stand-Hinweis, Daten-Zustand, gewaehlte Eintraege */
int campme_view(int *stale, int *state, int *nsel)
{
    if (stale) *stale = g_cp_stale;
    if (state) *state = g_cp.ok ? g_cp.p.state : -1;
    if (nsel) *nsel = g_cx_nsel;
    return g_cp_kind;
}

ULONGLONG campme_wait_ms(void)
{
    return g_cp_wait;
}

int campme_check_flag(void)
{
    return g_cx_check;
}

const char *campme_msg(void)
{
    return g_cx_msg;
}

/* Selbsttest/Bilder: Auswahl ueber die Kandidaten-Indizes setzen (-1 beendet die Liste) */
void campme_select(const int *idx, int n)
{
    const lcp_pilot_t *p = cp_data();
    int k;
    g_cx_nsel = 0;
    for (k = 0; p && k < n && idx[k] >= 0 && idx[k] < p->carry.ncand; k++) {
        g_cx_sel[g_cx_nsel].type = p->carry.cand[idx[k]].type;
        g_cx_sel[g_cx_nsel].serial = p->carry.cand[idx[k]].serial;
        g_cx_nsel++;
    }
    cx_sync();
}

void campme_busy_clear(void)
{
    g_cx_busy = 0;
    cx_sync();
}
