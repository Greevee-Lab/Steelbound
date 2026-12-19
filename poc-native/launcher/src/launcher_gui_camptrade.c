/* launcher_gui_camptrade.c - W850 KAMP-HANDEL: Handel der eigenen Seite (steelnet > Campaign > Trade).
 *
 * Konzept 3.3: nur VT gegen VT, Werte hoechstens 30 % auseinander, Hangar 600, Angebot und Annahme muessen nicht
 * gleichzeitig online sein. Die Seite zeigt links die offenen Angebote anderer Piloten der eigenen Seite (Name bzw.
 * "Pilot", nie Ids), rechts die eigenen Angebote (offen und kuerzlich geschlossen, mit Ergebnis) und "Neues Angebot"
 * (eigenes freies VT, Wunsch-Typ nur aus den Typen mit hoechstens 30 % Abstand). Annehmen, Zurueckziehen und Anbieten
 * jeweils mit Rueckfrage (Standard "Nein"); das Ergebnis steht als klarer Text im Kopf.
 *
 * Daten: steelnet-Konto-API campaign_trade / campaign_trade_offer / _withdraw / _accept (PROTOKOLL.md "W850") ueber
 * den vorhandenen Konto-Weg (lach_run "camp-trade*", angemeldet mit Challenge + HMAC, launcher_camptrade.h = einzige
 * Stelle fuer das Format). Abruf nur, solange Trade sichtbar ist, nur Stufe steelnet, nur im echten Fensterbetrieb,
 * hoechstens jede Minute; 429 wartet retry_after (mindestens 60 s) und behaelt den Stand; off/Dienst ohne Aktion 5 min;
 * abgelehnte Anmeldung erst beim naechsten Oeffnen. Jede Aktion geht genau einmal hinaus; nach 503/Netzfehler wird das
 * Brett neu geladen, weil die Aktion schon gebucht sein kann, und der neue Stand entscheidet die Meldung (wie W839).
 * Bilder/Selbsttest nie Netz (g_tr_dry zaehlt nur, Attrappen ueber ctrade_set/ctrade_result). Keine Ids, Adressen
 * oder Namen im Log. */
#include "launcher_gui_int.h"
#include "launcher_camptrade.h"
#include <time.h>

#define WM_APP_CTRB (WM_APP + 85)
#define WM_APP_CTRW (WM_APP + 86)
#define CTR_TIMER 850
#define CTR_TICK_MS 5000
#define CTR_POLL_MS 60000
#define CTR_RATE_MS 60000
#define CTR_OFF_MS 300000
#define CTR_ERR_MS 120000
#define CT_MID " \xC2\xB7 "

/* Lage (logische Pixel) */
#define CT_HEAD_H 92
#define CT_Y (CY0 + CT_HEAD_H + 12)
#define CT_LIST_H 400
#define CT_ROW_H 30
#define CT_DET_Y (CT_Y + 44 + CT_ROWS * CT_ROW_H + 6)
#define CT_OWN_H 196
#define CT_OWN_ROW 26
#define CT_NEW_Y (CT_Y + CT_OWN_H + 12)
#define CT_NEW_H (CT_LIST_H - CT_OWN_H - 12)

enum { TRK_LOADING = 0, TRK_OK, TRK_NOACC, TRK_RATE, TRK_OLDSRV, TRK_AUTH, TRK_NET, TRK_BAD };
enum { TRC_NONE = 0, TRC_OFFER, TRC_WITHDRAW, TRC_ACCEPT };

typedef struct {
    HWND h;
    int gen;
    char op[24];
    char a[64];
    int k;
    char dir[1200];
    ltr_res_t r;
} ctr_job_t;

static ltr_res_t g_tr;            /* letzter guter Stand (g_tr.ok) */
static int g_tr_kind, g_tr_stale, g_tr_busy, g_tr_gen, g_tr_fails, g_tr_rate_s;
static SYSTEMTIME g_tr_when;
static ULONGLONG g_tr_t0, g_tr_wait = CTR_POLL_MS;
static uint32_t g_tr_acct;
/* Auswahl: Kennzeichen (bleibt ueber Neuladen), Seite der Liste */
static char g_tr_sel[LTR_HANDLE_LEN + 1], g_tr_own_sel[LTR_HANDLE_LEN + 1];
static int g_tr_page;
static int g_tr_give_map[LTR_MAX_VTS], g_tr_ngive; /* Combo-Eintrag -> Index in g_tr.b.vt */
static int g_tr_want_map[LCP_VT_TYPES], g_tr_nwant; /* Combo-Eintrag -> VT-Typ */
/* Schreiben */
static int g_tw_busy, g_tw_gen;
static struct {
    int kind; /* TRC_*: nach unsicherem Ausgang entscheidet der naechste Stand die Meldung */
    char handle[LTR_HANDLE_LEN + 1];
    int type;
    uint32_t serial;
} g_tw_check;
static char g_tr_msg[260];
static COLORREF g_tr_msg_col;
int g_tr_sent_n;                  /* Selbsttest: gesendete Aktionen (Trockenlauf) */
char g_tr_sent_op[24], g_tr_sent_a[64];
int g_tr_sent_k;

#define CT_ROWS 6
#define CT_OWN_ROWS 5

static long long tr_now(void)
{
    return g_tr_now_fix ? g_tr_now_fix : (long long)time(NULL);
}

static const ltr_board_t *tr_data(void)
{
    return g_tr.ok && g_tr.b.state == LCP_ST_OK ? &g_tr.b : NULL;
}

/* Listen: fremde offene Angebote bzw. eigene Angebote (Indizes in b->offer) */
static int tr_market(const ltr_board_t *b, int *idx, int cap)
{
    int k, n = 0;
    for (k = 0; b && k < b->noffer && n < cap; k++) {
        if (!b->offer[k].own && b->offer[k].state == LTR_OS_OPEN) idx[n++] = k;
    }
    return n;
}

static int tr_own(const ltr_board_t *b, int *idx, int cap)
{
    int k, n = 0;
    for (k = 0; b && k < b->noffer && n < cap; k++) {
        if (b->offer[k].own) idx[n++] = k;
    }
    return n;
}

static const ltr_offer_t *tr_find(const char *h)
{
    const ltr_board_t *b = tr_data();
    int k;
    for (k = 0; b && h[0] && k < b->noffer; k++) {
        if (strcmp(b->offer[k].handle, h) == 0) return &b->offer[k];
    }
    return NULL;
}

/* "Sat 14:00" (lokale Zeit) / Restzeit - wie launcher_gui_campme.c */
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

static void fmt_left(long long secs, char *out, size_t cap)
{
    if (secs <= 0) strcpy_s(out, cap, LT("gui.cpl_left_over"));
    else if (secs >= 86400)
        _snprintf_s(out, cap, _TRUNCATE, LT("gui.cpl_left_dh"), (int)(secs / 86400), (int)(secs % 86400 / 3600));
    else if (secs >= 3600)
        _snprintf_s(out, cap, _TRUNCATE, LT("gui.cpl_left_hm"), (int)(secs / 3600), (int)(secs % 3600 / 60));
    else _snprintf_s(out, cap, _TRUNCATE, LT("gui.cpl_left_m"), (int)((secs + 59) / 60));
}

/* "Prominence M2 (60) for Quasar (85)" */
static void offer_line(const ltr_offer_t *o, char *out, size_t cap)
{
    _snprintf_s(out, cap, _TRUNCATE, LT("gui.ctr_pair"), lcp_vt_name(o->give_type), o->give_space,
                lcp_vt_name(o->want_type), o->want_space);
}

static void tr_msg(const char *text, COLORREF c)
{
    strcpy_s(g_tr_msg, sizeof g_tr_msg, text ? text : "");
    g_tr_msg_col = c;
}

/* ------------------------------------------------------------------ */
/* Bedienelemente an den Stand anpassen                                */
/* ------------------------------------------------------------------ */
static void tr_fill_give(void)
{
    const ltr_board_t *b = tr_data();
    HWND c = ctl(ID_CTR_GIVE);
    int k, sel = -1, prev_type = -1;
    uint32_t prev_serial = 0;
    char t[120];
    if (!c) return;
    k = ComboBox_GetCurSel(c);
    if (k >= 0 && k < g_tr_ngive && g_tr_give_map[k] < g_tr.b.nvt) { /* Wahl ueber das Neuladen halten */
        prev_type = g_tr.b.vt[g_tr_give_map[k]].type;
        prev_serial = g_tr.b.vt[g_tr_give_map[k]].serial;
    }
    ComboBox_ResetContent(c);
    g_tr_ngive = 0;
    for (k = 0; b && k < b->nvt; k++) {
        const ltr_vt_t *v = &b->vt[k];
        if (v->sortied || v->offered || !lcp_vt_name(v->type)[0]) continue;
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ctr_vt_item"), lcp_vt_name(v->type), v->serial, v->space);
        combo_add(c, t);
        if (v->type == prev_type && v->serial == prev_serial) sel = g_tr_ngive;
        g_tr_give_map[g_tr_ngive++] = k;
    }
    if (g_tr_ngive > 0) ComboBox_SetCurSel(c, sel >= 0 ? sel : 0);
}

static int tr_give_vt(void)
{
    int k = ctl(ID_CTR_GIVE) ? ComboBox_GetCurSel(ctl(ID_CTR_GIVE)) : -1;
    return k >= 0 && k < g_tr_ngive ? g_tr_give_map[k] : -1;
}

static void tr_fill_want(void)
{
    const ltr_board_t *b = tr_data();
    HWND c = ctl(ID_CTR_WANT);
    int g = tr_give_vt(), w[LCP_VT_TYPES], n, k, prev = -1, sel = -1;
    char t[120];
    if (!c) return;
    k = ComboBox_GetCurSel(c);
    if (k >= 0 && k < g_tr_nwant) prev = g_tr_want_map[k];
    ComboBox_ResetContent(c);
    g_tr_nwant = 0;
    n = b && g >= 0 ? ltr_wants(b, b->vt[g].type, w, LCP_VT_TYPES) : 0;
    for (k = 0; k < n; k++) {
        if (!lcp_vt_name(w[k])[0]) continue;
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ctr_type_item"), lcp_vt_name(w[k]), b->value[w[k]]);
        combo_add(c, t);
        if (w[k] == prev) sel = g_tr_nwant;
        g_tr_want_map[g_tr_nwant++] = w[k];
    }
    if (g_tr_nwant > 0) ComboBox_SetCurSel(c, sel >= 0 ? sel : 0);
}

static int tr_want_type(void)
{
    int k = ctl(ID_CTR_WANT) ? ComboBox_GetCurSel(ctl(ID_CTR_WANT)) : -1;
    return k >= 0 && k < g_tr_nwant ? g_tr_want_map[k] : -1;
}

static void tr_sync(void)
{
    const ltr_board_t *b = tr_data();
    int idx[LTR_MAX_OFFERS], n, k;
    const ltr_offer_t *sel = tr_find(g_tr_sel), *osel = tr_find(g_tr_own_sel);
    char t[200];
    n = tr_market(b, idx, LTR_MAX_OFFERS);
    if (g_tr_page * CT_ROWS >= n) g_tr_page = 0;
    for (k = 0; k < CT_ROWS; k++) {
        int i = g_tr_page * CT_ROWS + k;
        HWND h = ctl(ID_CTR_ROW0 + k);
        if (!h || i >= n) continue;
        offer_line(&b->offer[idx[i]], t, sizeof t);
        ui_settext_if(h, t);
        ui_set_checked(ID_CTR_ROW0 + k, sel == &b->offer[idx[i]]);
    }
    n = tr_own(b, idx, CT_OWN_ROWS);
    for (k = 0; k < CT_OWN_ROWS; k++) {
        HWND h = ctl(ID_CTR_OWN0 + k);
        if (!h || k >= n) continue;
        offer_line(&b->offer[idx[k]], t, sizeof t);
        ui_settext_if(h, t);
        ui_set_checked(ID_CTR_OWN0 + k, osel == &b->offer[idx[k]]);
    }
    if (ctl(ID_CTR_ACCEPT)) EnableWindow(ctl(ID_CTR_ACCEPT), b && sel && ltr_can_accept(b, sel) && !g_tw_busy);
    if (ctl(ID_CTR_WITHDRAW))
        EnableWindow(ctl(ID_CTR_WITHDRAW), b && osel && osel->state == LTR_OS_OPEN && !g_tw_busy);
    if (ctl(ID_CTR_PREV)) EnableWindow(ctl(ID_CTR_PREV), g_tr_page > 0);
    if (ctl(ID_CTR_NEXT)) EnableWindow(ctl(ID_CTR_NEXT), (g_tr_page + 1) * CT_ROWS < tr_market(b, idx, LTR_MAX_OFFERS));
    if (ctl(ID_CTR_OFFER))
        EnableWindow(ctl(ID_CTR_OFFER), b && b->open && tr_give_vt() >= 0 && tr_want_type() >= 0 && !g_tw_busy &&
                                            ltr_own_open(b) < (b->max_open > 0 ? b->max_open : 5));
}

/* ------------------------------------------------------------------ */
/* Abruf und Schreiben                                                 */
/* ------------------------------------------------------------------ */
static DWORD WINAPI ctr_thread(LPVOID v)
{
    ctr_job_t *j = (ctr_job_t *)v;
    lach_res_t *res = (lach_res_t *)calloc(1, sizeof *res);
    char e[48] = "";
    int rc = 1, write = strcmp(j->op, "camp-trade") != 0;
    if (res) {
        rc = lach_run(j->op, j->dir, j->a[0] ? j->a : NULL, NULL, NULL, j->k, 30000, NULL, res, e, sizeof e);
        j->r = res->trade;
        SecureZeroMemory(res, sizeof *res);
        free(res);
    }
    if (rc != 0) {
        j->r.ok = 0;
        if (!j->r.error[0]) strcpy_s(j->r.error, sizeof j->r.error, e[0] ? e : "helper");
    }
    if (!PostMessageW(j->h, write ? WM_APP_CTRW : WM_APP_CTRB, (WPARAM)j->gen, (LPARAM)j)) free(j);
    return 0;
}

static int err_is(const ltr_res_t *r, const char *code)
{
    return strcmp(r->error, code) == 0;
}

static int err_auth(const ltr_res_t *r)
{
    return r->http == 401 || err_is(r, "auth_failed") || err_is(r, "hw_moved") || err_is(r, "pc_bound") ||
           err_is(r, "hw_required");
}

/* Nach einem Schreiben: hat der neue Stand die Aktion schon? (Meldung statt erneut senden) */
static void tr_check_after(void)
{
    const ltr_board_t *b = tr_data();
    int k, done = 0, still = 0;
    if (!g_tw_check.kind || !b) return;
    if (g_tw_check.kind == TRC_OFFER) {
        for (k = 0; k < b->noffer; k++) {
            const ltr_offer_t *o = &b->offer[k];
            done |= o->own && o->state == LTR_OS_OPEN && o->give_type == g_tw_check.type;
        }
        for (k = 0; k < b->nvt; k++) {
            if (b->vt[k].type == g_tw_check.type && b->vt[k].serial == g_tw_check.serial) done = b->vt[k].offered;
        }
        tr_msg(LT(done ? "gui.ctr_chk_offer_ok" : "gui.ctr_chk_offer_no"), done ? C_OK : C_WARN);
    } else if (g_tw_check.kind == TRC_WITHDRAW) {
        const ltr_offer_t *o = tr_find(g_tw_check.handle);
        still = o && o->state == LTR_OS_OPEN;
        tr_msg(LT(still ? "gui.ctr_chk_wd_no" : "gui.ctr_chk_wd_ok"), still ? C_WARN : C_OK);
    } else {
        for (k = 0; k < b->nvt; k++) {
            still |= b->vt[k].type == g_tw_check.type && b->vt[k].serial == g_tw_check.serial;
        }
        tr_msg(LT(still ? "gui.ctr_chk_acc_no" : "gui.ctr_chk_acc_ok"), still ? C_WARN : C_OK);
    }
    g_tw_check.kind = TRC_NONE;
}

/* Ergebnis von campaign_trade (auch Selbsttest/Bilder) */
void ctrade_set(const ltr_res_t *r, int hh, int mm)
{
    int keep = 0;
    if (g_acc.have) g_tr_acct = g_acc.account;
    if (r->ok) {
        g_tr = *r;
        g_tr_kind = TRK_OK;
        g_tr_fails = 0;
        g_tr_wait = r->b.state == LCP_ST_OFF ? CTR_OFF_MS : CTR_POLL_MS;
    } else if (err_is(r, "no_account")) {
        memset(&g_tr, 0, sizeof g_tr);
        g_tr_kind = TRK_NOACC;
    } else if (r->http == 429 || err_is(r, "rate_limited")) {
        ULONGLONG ra = (ULONGLONG)(r->retry_after > 0 ? r->retry_after : 0) * 1000;
        g_tr_wait = ra < CTR_RATE_MS ? CTR_RATE_MS : ra > CTR_OFF_MS ? CTR_OFF_MS : ra;
        g_tr_rate_s = (int)(g_tr_wait / 1000);
        keep = g_tr.ok;
        if (!keep) g_tr_kind = TRK_RATE;
    } else if (err_auth(r)) {
        memset(&g_tr, 0, sizeof g_tr);
        g_tr_kind = TRK_AUTH;
    } else if (r->http == 404 || err_is(r, "not_found")) {
        memset(&g_tr, 0, sizeof g_tr);
        g_tr_kind = TRK_OLDSRV;
        g_tr_wait = CTR_OFF_MS;
    } else {
        if (g_tr_fails < 4) g_tr_fails++;
        g_tr_wait = g_tr_fails > 1 ? CTR_ERR_MS : CTR_POLL_MS;
        keep = g_tr.ok;
        if (!keep) {
            memset(&g_tr, 0, sizeof g_tr);
            g_tr_kind = err_is(r, "bad") && r->http == 200 ? TRK_BAD : TRK_NET;
        }
    }
    g_tr_stale = keep;
    if (!keep) {
        if (hh >= 0) {
            memset(&g_tr_when, 0, sizeof g_tr_when);
            g_tr_when.wHour = (WORD)hh;
            g_tr_when.wMinute = (WORD)mm;
        } else {
            GetLocalTime(&g_tr_when);
        }
    }
    if (r->ok) tr_check_after();
    if (!tr_find(g_tr_sel)) g_tr_sel[0] = '\0';
    if (!tr_find(g_tr_own_sel)) g_tr_own_sel[0] = '\0';
    tr_fill_give();
    tr_fill_want();
    if (g_hwnd && g_page == P_CTRADE) {
        tr_sync();
        ui_refresh_visibility();
        redraw_all();
    }
}

void ctrade_reset(void)
{
    g_tr_gen++;
    g_tw_gen++;
    g_tr_busy = g_tw_busy = 0;
    memset(&g_tr, 0, sizeof g_tr);
    g_tr_kind = TRK_LOADING;
    g_tr_stale = 0;
    g_tr_t0 = 0;
    g_tr_wait = CTR_POLL_MS;
    g_tr_fails = 0;
    g_tr_sel[0] = g_tr_own_sel[0] = '\0';
    g_tr_page = 0;
    g_tw_check.kind = TRC_NONE;
    g_tr_msg[0] = '\0';
    g_tr_ngive = g_tr_nwant = 0;
    if (ctl(ID_CTR_GIVE)) ComboBox_ResetContent(ctl(ID_CTR_GIVE));
    if (ctl(ID_CTR_WANT)) ComboBox_ResetContent(ctl(ID_CTR_WANT));
}

/* Abruf anstossen (force: Abstand ignorieren, z. B. nach einer Aktion). 1 = gestartet (Selbsttest: gezaehlt). */
int ctrade_kick(int force)
{
    ctr_job_t *j;
    HANDLE th;
    ULONGLONG now = GetTickCount64();
    if (g_page != P_CTRADE || !hub_net_ready() || g_tr_busy || !g_hwnd) return 0;
    if (g_o.shot != 0 && !g_tr_dry) return 0;
    if (g_o.shot == 0) acc_ensure_loaded();
    if (g_acc.have && g_acc.account != g_tr_acct) { /* anderes Konto: Stand des vorigen nie zeigen */
        uint32_t a = g_acc.account;
        ctrade_reset();
        g_tr_acct = a;
    }
    if (!g_acc.have) {
        if (g_tr_kind != TRK_NOACC) {
            ltr_res_t r;
            memset(&r, 0, sizeof r);
            strcpy_s(r.error, sizeof r.error, "no_account");
            ctrade_set(&r, -1, 0);
        }
        return 0;
    }
    if (g_tr_kind == TRK_NOACC) {
        g_tr_kind = TRK_LOADING;
        g_tr_t0 = 0;
    }
    if (g_tr_kind == TRK_AUTH && !force) return 0;
    if (!force && g_tr_t0 != 0 && now - g_tr_t0 < g_tr_wait) return 0;
#if SB_LAUNCHER_SELFTEST /* W939 V8: Trockenlauf nur im Test-Launcher (launcher_testhooks.h) */
    if (g_tr_dry) {
        g_tr_dry_n++;
        g_tr_t0 = now;
        return 1;
    }
#endif
    if (!g_snp_live || g_o.shot != 0 || !IsWindowVisible(g_hwnd) || IsIconic(g_hwnd)) return 0;
    j = (ctr_job_t *)calloc(1, sizeof *j);
    if (!j) return 0;
    j->h = g_hwnd;
    j->gen = ++g_tr_gen;
    strcpy_s(j->op, sizeof j->op, "camp-trade");
    acc_dir_get(j->dir, sizeof j->dir);
    th = CreateThread(NULL, 0, ctr_thread, j, 0, NULL);
    if (!th) {
        free(j);
        return 0;
    }
    CloseHandle(th);
    g_tr_busy = 1;
    g_tr_t0 = now;
    return 1;
}

/* Ergebnis einer Aktion (auch Selbsttest). Ausgang unsicher (503, Netz) -> Brett neu laden, der Stand entscheidet. */
void ctrade_result(const ltr_res_t *r)
{
    char t[260];
    int kind = g_tw_check.kind;
    g_tw_busy = 0;
    if (r->ok) {
        static const struct {
            const char *code, *key;
        } kSt[] = {
            { "no_turn", "gui.ctr_st_no_turn" },         { "wrong_side", "gui.ctr_st_side" },
            { "vt_not_owned", "gui.ctr_st_not_owned" },  { "vt_busy", "gui.ctr_st_busy" },
            { "value_unknown", "gui.ctr_st_value" },     { "values_apart", "gui.ctr_st_values" },
            { "hangar_full", "gui.ctr_st_hangar" },      { "too_many_offers", "gui.ctr_st_many" },
            { "already_offered", "gui.ctr_st_already" }, { "no_offer", "gui.ctr_st_no_offer" },
            { "offer_expired", "gui.ctr_st_expired" },   { "own_offer", "gui.ctr_st_own" },
            { "not_wanted", "gui.ctr_st_not_wanted" },   { "no_player", "gui.ctr_noplayer" },
            { "suspended", "gui.cpl_suspended" },        { "rules_off", "gui.ctr_rulesoff" },
        };
        size_t k;
        g_tw_check.kind = TRC_NONE; /* Ausgang klar */
        if (strcmp(r->status, "ok") == 0) {
            tr_msg(LT(kind == TRC_ACCEPT ? "gui.ctr_ok_accept" : kind == TRC_WITHDRAW ? "gui.ctr_ok_withdraw"
                                                                                      : "gui.ctr_ok_offer"),
                   C_OK);
        } else {
            tr_msg(LT("gui.ctr_st_refused"), C_WARN);
            for (k = 0; k < sizeof kSt / sizeof kSt[0]; k++) {
                if (strcmp(r->status, kSt[k].code) == 0) tr_msg(LT(kSt[k].key), C_WARN);
            }
        }
    } else if (r->http == 429 || err_is(r, "rate_limited")) {
        g_tw_check.kind = TRC_NONE;
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ctr_msg_rate"), r->retry_after > 0 ? r->retry_after : 30);
        tr_msg(t, C_WARN);
    } else if (r->http == 404 || err_is(r, "not_found")) {
        g_tw_check.kind = TRC_NONE;
        tr_msg(LT("gui.ctr_msg_off"), C_WARN);
    } else if (err_auth(r)) {
        g_tw_check.kind = TRC_NONE;
        tr_msg(LT("gui.cpl_auth"), C_WARN);
    } else if (r->http == 400 || err_is(r, "bad")) {
        g_tw_check.kind = TRC_NONE;
        tr_msg(LT("gui.ctr_msg_bad"), C_WARN);
    } else { /* 503 server_busy, Netz, Zeitablauf: vielleicht gebucht -> nachsehen statt erneut senden */
        tr_msg(LT("gui.ctr_msg_unsure"), C_WARN);
    }
    ctrade_kick(1); /* immer neu laden: der Stand hat sich geaendert oder muss entscheiden */
    if (g_hwnd && g_page == P_CTRADE) {
        tr_sync();
        redraw_all();
    }
}

/* Aktion senden (einmal, nie wiederholt) */
static void tr_send(int kind, const char *op, const char *a, int k)
{
    ctr_job_t *j;
    HANDLE th;
    if (g_tw_busy) return;
    g_tr_msg[0] = '\0';
    g_tw_check.kind = kind;
    if (g_tr_dry || g_o.shot != 0) { /* Selbsttest/Bilder: nie Netz, nur festhalten */
        g_tr_sent_n++;
        strcpy_s(g_tr_sent_op, sizeof g_tr_sent_op, op);
        strcpy_s(g_tr_sent_a, sizeof g_tr_sent_a, a);
        g_tr_sent_k = k;
        g_tw_busy = 1;
        tr_sync();
        return;
    }
    j = (ctr_job_t *)calloc(1, sizeof *j);
    if (!j) return;
    j->h = g_hwnd;
    j->gen = ++g_tw_gen;
    strcpy_s(j->op, sizeof j->op, op);
    strcpy_s(j->a, sizeof j->a, a);
    j->k = k;
    acc_dir_get(j->dir, sizeof j->dir);
    th = CreateThread(NULL, 0, ctr_thread, j, 0, NULL);
    if (!th) {
        free(j);
        g_tw_check.kind = TRC_NONE;
        return;
    }
    CloseHandle(th);
    g_tw_busy = 1;
    tr_msg(LT("gui.ctr_msg_sending"), C_DIM);
    tr_sync();
    redraw_all();
}

/* Rueckfragen (Standard "Nein"); der Handel ist endgueltig */
static void tr_accept(void)
{
    const ltr_board_t *b = tr_data();
    const ltr_offer_t *o = tr_find(g_tr_sel);
    uint32_t s = 0;
    char q[600];
    if (!b || !o || !ltr_can_accept(b, o) || !ltr_give_for(b, o->want_type, &s)) return;
    _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.ctr_acc_q"), lcp_vt_name(o->want_type), s, o->want_space,
                lcp_vt_name(o->give_type), o->give_space, o->from);
    if (ui_msgbox(g_hwnd, q, LT("gui.ctr_acc_t"), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    strcpy_s(g_tw_check.handle, sizeof g_tw_check.handle, o->handle);
    g_tw_check.type = o->want_type;
    g_tw_check.serial = s;
    tr_send(TRC_ACCEPT, "camp-trade-accept", o->handle, (int)s);
}

static void tr_withdraw(void)
{
    const ltr_offer_t *o = tr_find(g_tr_own_sel);
    char q[400], pair[200];
    if (!o || !o->own || o->state != LTR_OS_OPEN) return;
    offer_line(o, pair, sizeof pair);
    _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.ctr_wd_q"), pair);
    if (ui_msgbox(g_hwnd, q, LT("gui.ctr_wd_t"), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    strcpy_s(g_tw_check.handle, sizeof g_tw_check.handle, o->handle);
    tr_send(TRC_WITHDRAW, "camp-trade-withdraw", o->handle, 0);
}

static void tr_offer(void)
{
    const ltr_board_t *b = tr_data();
    int g = tr_give_vt(), w = tr_want_type();
    char q[500], a[32];
    if (!b || !b->open || g < 0 || w < 0) return;
    _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.ctr_off_q"), lcp_vt_name(b->vt[g].type), b->vt[g].serial,
                b->vt[g].space, lcp_vt_name(w), b->value[w]);
    if (ui_msgbox(g_hwnd, q, LT("gui.ctr_off_t"), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    _snprintf_s(a, sizeof a, _TRUNCATE, "%d:%u", b->vt[g].type, b->vt[g].serial);
    g_tw_check.type = b->vt[g].type;
    g_tw_check.serial = b->vt[g].serial;
    tr_send(TRC_OFFER, "camp-trade-offer", a, w);
}

int ctrade_wndproc(UINT msg, WPARAM wp, LPARAM lp)
{
    static int last_min = -1;
    if (msg == WM_TIMER && wp == CTR_TIMER) {
        if (g_page != P_CTRADE) {
            KillTimer(g_hwnd, CTR_TIMER);
        } else {
            SYSTEMTIME s;
            ctrade_kick(0);
            GetLocalTime(&s);
            if (s.wMinute != last_min) { /* Restzeiten minutengenau */
                last_min = s.wMinute;
                tr_sync();
                redraw_all();
            }
        }
        return 1;
    }
    if (msg == WM_APP_CTRB) {
        ctr_job_t *j = (ctr_job_t *)lp;
        if (j && (int)wp == g_tr_gen && g_tr_busy) {
            g_tr_busy = 0;
            ctrade_set(&j->r, -1, 0);
        }
        if (j) SecureZeroMemory(j, sizeof *j);
        free(j);
        return 1;
    }
    if (msg == WM_APP_CTRW) {
        ctr_job_t *j = (ctr_job_t *)lp;
        if (j && (int)wp == g_tw_gen && g_tw_busy) ctrade_result(&j->r);
        if (j) SecureZeroMemory(j, sizeof *j);
        free(j);
        return 1;
    }
    return 0;
}

void ctrade_page_shown(int page)
{
    if (!g_hwnd) return;
    if (page == P_CTRADE) {
        SetTimer(g_hwnd, CTR_TIMER, CTR_TICK_MS, NULL);
        if (g_tr_kind == TRK_AUTH && (g_o.shot == 0 || g_tr_dry)) {
            g_tr_kind = TRK_LOADING;
            g_tr_t0 = 0;
        }
        tr_sync();
        ctrade_kick(0);
    } else {
        KillTimer(g_hwnd, CTR_TIMER);
    }
}

/* ------------------------------------------------------------------ */
/* Bedienelemente                                                      */
/* ------------------------------------------------------------------ */
void ctrade_build(HWND w)
{
    int k;
    for (k = 0; k < CT_ROWS; k++) {
        mk(w, K_TOGGLE, ID_CTR_ROW0 + k, P_CTRADE, CX0 + 18, CT_Y + 44 + k * CT_ROW_H, COLW - 36, 28, "", 0);
    }
    mk(w, K_BTN, ID_CTR_PREV, P_CTRADE, CX0 + 18, CT_Y + CT_LIST_H - 44, 64, 28, LT("gui.ctr_prev"), 0);
    mk(w, K_BTN, ID_CTR_NEXT, P_CTRADE, CX0 + 18 + 70, CT_Y + CT_LIST_H - 44, 64, 28, LT("gui.ctr_next"), 0);
    mk(w, K_ACCENT, ID_CTR_ACCEPT, P_CTRADE, CX0 + COLW - 18 - 160, CT_Y + CT_LIST_H - 44, 160, 28, LT("gui.ctr_accept"),
       0);
    for (k = 0; k < CT_OWN_ROWS; k++) {
        mk(w, K_TOGGLE, ID_CTR_OWN0 + k, P_CTRADE, COL2 + 18, CT_Y + 40 + k * CT_OWN_ROW, COLW - 36, 24, "", 0);
    }
    mk(w, K_BTN, ID_CTR_WITHDRAW, P_CTRADE, COL2 + COLW - 18 - 140, CT_Y + CT_OWN_H - 34, 140, 26,
       LT("gui.ctr_withdraw"), 0);
    mk(w, K_COMBO, ID_CTR_GIVE, P_CTRADE, COL2 + 100, CT_NEW_Y + 42, COLW - 118, 30, "", 0);
    mk(w, K_COMBO, ID_CTR_WANT, P_CTRADE, COL2 + 100, CT_NEW_Y + 78, COLW - 118, 30, "", 0);
    mk(w, K_ACCENT, ID_CTR_OFFER, P_CTRADE, COL2 + COLW - 18 - 160, CT_NEW_Y + CT_NEW_H - 40, 160, 28,
       LT("gui.ctr_offer"), 0);
}

void ctrade_relabel(void)
{
    if (ctl(ID_CTR_PREV)) ui_settext(ctl(ID_CTR_PREV), LT("gui.ctr_prev"));
    if (ctl(ID_CTR_NEXT)) ui_settext(ctl(ID_CTR_NEXT), LT("gui.ctr_next"));
    if (ctl(ID_CTR_ACCEPT)) ui_settext(ctl(ID_CTR_ACCEPT), LT("gui.ctr_accept"));
    if (ctl(ID_CTR_WITHDRAW)) ui_settext(ctl(ID_CTR_WITHDRAW), LT("gui.ctr_withdraw"));
    if (ctl(ID_CTR_OFFER)) ui_settext(ctl(ID_CTR_OFFER), LT("gui.ctr_offer"));
    tr_fill_give();
    tr_fill_want();
    tr_sync();
}

/* -1 = keine Vorgabe */
int ctrade_visible(int id, int page)
{
    const ltr_board_t *b;
    int idx[LTR_MAX_OFFERS], n, on;
    if (!(id >= ID_CTR_ROW0 && id <= ID_CTR_OFFER)) return -1;
    b = tr_data();
    on = page == P_CTRADE && hub_net_ready() && b != NULL;
    if (!on) return 0;
    if (id >= ID_CTR_ROW0 && id < ID_CTR_ROW0 + CT_ROWS) {
        n = tr_market(b, idx, LTR_MAX_OFFERS);
        return b->open && g_tr_page * CT_ROWS + (id - ID_CTR_ROW0) < n;
    }
    if (id == ID_CTR_PREV || id == ID_CTR_NEXT) return b->open && tr_market(b, idx, LTR_MAX_OFFERS) > CT_ROWS;
    if (id == ID_CTR_ACCEPT) return b->open && tr_market(b, idx, LTR_MAX_OFFERS) > 0;
    if (id >= ID_CTR_OWN0 && id < ID_CTR_OWN0 + CT_OWN_ROWS) return id - ID_CTR_OWN0 < tr_own(b, idx, CT_OWN_ROWS);
    if (id == ID_CTR_WITHDRAW) return tr_own(b, idx, CT_OWN_ROWS) > 0;
    return b->open && g_tr_ngive > 0; /* Neues Angebot */
}

int ctrade_command(int id, int code)
{
    const ltr_board_t *b = tr_data();
    int idx[LTR_MAX_OFFERS], n;
    if (id >= ID_CTR_ROW0 && id < ID_CTR_ROW0 + CT_ROWS) {
        int i = g_tr_page * CT_ROWS + (id - ID_CTR_ROW0);
        n = tr_market(b, idx, LTR_MAX_OFFERS);
        if (code == BN_CLICKED && b && i < n) {
            const char *h = b->offer[idx[i]].handle;
            if (strcmp(g_tr_sel, h) == 0) g_tr_sel[0] = '\0'; /* Abwahl */
            else strcpy_s(g_tr_sel, sizeof g_tr_sel, h);
            g_tr_msg[0] = '\0';
            tr_sync();
            redraw_all();
        }
        return 1;
    }
    if (id >= ID_CTR_OWN0 && id < ID_CTR_OWN0 + CT_OWN_ROWS) {
        int i = id - ID_CTR_OWN0;
        n = tr_own(b, idx, CT_OWN_ROWS);
        if (code == BN_CLICKED && b && i < n) {
            const char *h = b->offer[idx[i]].handle;
            if (strcmp(g_tr_own_sel, h) == 0) g_tr_own_sel[0] = '\0';
            else strcpy_s(g_tr_own_sel, sizeof g_tr_own_sel, h);
            g_tr_msg[0] = '\0';
            tr_sync();
            redraw_all();
        }
        return 1;
    }
    if (id == ID_CTR_PREV || id == ID_CTR_NEXT) {
        if (code == BN_CLICKED && b) {
            int np = g_tr_page + (id == ID_CTR_NEXT ? 1 : -1);
            if (np >= 0 && np * CT_ROWS < tr_market(b, idx, LTR_MAX_OFFERS)) g_tr_page = np;
            tr_sync();
            ui_refresh_visibility();
            redraw_all();
        }
        return 1;
    }
    if (id == ID_CTR_GIVE || id == ID_CTR_WANT) {
        if (code == CBN_SELCHANGE && !g_updating) {
            if (id == ID_CTR_GIVE) tr_fill_want();
            tr_sync();
            redraw_all();
        }
        return 1;
    }
    if (id == ID_CTR_ACCEPT || id == ID_CTR_WITHDRAW || id == ID_CTR_OFFER) {
        if (code == BN_CLICKED) {
            if (id == ID_CTR_ACCEPT) tr_accept();
            else if (id == ID_CTR_WITHDRAW) tr_withdraw();
            else tr_offer();
        }
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Zeichnen                                                            */
/* ------------------------------------------------------------------ */
static const char *tr_state_text(char *buf, size_t cap)
{
    if (g_tr_kind == TRK_OK) {
        switch (g_tr.b.state) {
        case LCP_ST_OK: return NULL;
        case LCP_ST_NO_PLAYER: return LT("gui.ctr_noplayer");
        case LCP_ST_SUSPENDED: return LT("gui.cpl_suspended");
        case LCP_ST_RULES_OFF: return LT("gui.ctr_rulesoff");
        case LCP_ST_OFF: return LT("gui.ctr_off");
        default: return LT("gui.cpl_unavail");
        }
    }
    switch (g_tr_kind) {
    case TRK_NOACC: return LT("gui.ctr_noacc");
    case TRK_RATE:
        _snprintf_s(buf, cap, _TRUNCATE, LT("gui.cpl_rate"), g_tr_rate_s);
        return buf;
    case TRK_OLDSRV: return LT("gui.ctr_oldsrv");
    case TRK_AUTH: return LT("gui.cpl_auth");
    case TRK_NET: return LT("gui.cpl_net");
    case TRK_BAD: return LT("gui.cw_bad");
    default: return LT("gui.cw_loading");
    }
}

static void tr_paint_when(int x, int y, int w)
{
    char t[120];
    if (g_tr_kind != TRK_OK) return;
    _snprintf_s(t, sizeof t, _TRUNCATE, LT(g_tr_stale ? "gui.cw_stale" : "gui.cw_upd"), g_tr_when.wHour,
                g_tr_when.wMinute);
    L_text(F_TINY, t, x, y, w, 22, g_tr_stale ? C_WARN : C_FAINT, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
}

static const char *own_state_text(const ltr_offer_t *o, char *buf, size_t cap, COLORREF *c)
{
    char l[40];
    *c = C_DIM;
    switch (o->state) {
    case LTR_OS_OPEN:
        fmt_left(o->expires_at - tr_now(), l, sizeof l);
        _snprintf_s(buf, cap, _TRUNCATE, LT("gui.ctr_own_open"), l);
        *c = C_ACCENT_HI;
        return buf;
    case LTR_OS_ACCEPTED: *c = C_OK; return LT("gui.ctr_own_accepted");
    case LTR_OS_CANCELLED: return LT("gui.ctr_own_cancelled");
    case LTR_OS_EXPIRED: return LT("gui.ctr_own_expired");
    default:
        *c = C_WARN;
        return LT(o->reason == LTR_FR_HANGAR   ? "gui.ctr_own_failed_hangar"
                  : o->reason == LTR_FR_VALUES ? "gui.ctr_own_failed_values"
                                               : "gui.ctr_own_failed_gone");
    }
}

void paint_camp_trade(void)
{
    char buf[260], t[300], w[40], l[40];
    const char *m;
    const ltr_board_t *b;
    const ltr_offer_t *sel;
    int idx[LTR_MAX_OFFERS], n, y;
    if (!hub_net_ready()) {
        camp_paint_off(LT("gui.cw_trade_title"));
        return;
    }
    m = tr_state_text(buf, sizeof buf);
    b = tr_data();
    if (m || !b) {
        card(CX0, CY0, CW, 150, LT("gui.cw_trade_title"));
        label(F_TINY, m ? m : LT("gui.cw_loading"), CX0 + 18, CY0 + 44, CW - 36, 60,
              g_tr_kind == TRK_BAD || g_tr_kind == TRK_RATE || g_tr_kind == TRK_AUTH ? C_WARN : C_DIM);
        return;
    }
    /* Kopf: Seite, Regeln, Hangar, Meldung */
    if (b->side != LCP_NONE) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ctr_title_side"), lcp_side_short(b->side));
    else strcpy_s(t, sizeof t, LT("gui.cw_trade_title"));
    card(CX0, CY0, CW, CT_HEAD_H, t);
    label1(F_TINY, LT("gui.ctr_rules"), CX0 + 18, CY0 + 40, CW - 36, 20, C_DIM);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ctr_hangar"), b->used, b->capacity, ltr_own_open(b), b->max_open);
    label1(F_TINY, t, CX0 + 18, CY0 + 62, 300, 20, b->capacity && b->used >= b->capacity ? C_WARN : C_TEXT);
    if (g_tr_msg[0]) label1(F_TINY, g_tr_msg, CX0 + 320, CY0 + 62, CW - 338, 20, g_tr_msg_col);
    else tr_paint_when(CX0 + 320, CY0 + 61, CW - 338);
    if (b->side == LCP_NONE) {
        card(CX0, CT_Y, CW, 120, LT("gui.ctr_market_title0"));
        label(F_TINY, LT("gui.ctr_noside"), CX0 + 18, CT_Y + 44, CW - 36, 52, C_DIM);
        return;
    }
    /* Links: Angebote der eigenen Seite */
    n = tr_market(b, idx, LTR_MAX_OFFERS);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ctr_market_title"), n);
    card(CX0, CT_Y, COLW, CT_LIST_H, t);
    if (!b->open) {
        label(F_TINY, LT("gui.ctr_closed"), CX0 + 18, CT_Y + 44, COLW - 36, 60, C_DIM);
    } else if (n == 0) {
        label(F_TINY, LT("gui.ctr_market_none"), CX0 + 18, CT_Y + 44, COLW - 36, 60, C_DIM);
    } else {
        if (n > CT_ROWS) {
            _snprintf_s(t, sizeof t, _TRUNCATE, "%d / %d", g_tr_page + 1, (n + CT_ROWS - 1) / CT_ROWS);
            L_text(F_TINY, t, CX0 + 18 + 140, CT_Y + CT_LIST_H - 44, 50, 28, C_DIM, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        }
        sel = tr_find(g_tr_sel);
        y = CT_DET_Y;
        L_fill(CX0 + 18, y, COLW - 36, 1, RGB(255, 255, 255), 22, 0);
        y += 8;
        if (!sel) {
            label(F_TINY, LT("gui.ctr_pick"), CX0 + 18, y, COLW - 36, 40, C_FAINT);
        } else {
            uint32_t s = 0;
            fmt_when(sel->expires_at, w, sizeof w);
            fmt_left(sel->expires_at - tr_now(), l, sizeof l);
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ctr_det_from"), sel->from, w, l);
            label1(F_TINY, t, CX0 + 18, y, COLW - 36, 20, C_DIM);
            if (ltr_give_for(b, sel->want_type, &s)) {
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ctr_det_give"), lcp_vt_name(sel->want_type), s,
                            sel->want_space);
                label1(F_TINY, t, CX0 + 18, y + 22, COLW - 36, 20,
                       ltr_can_accept(b, sel) ? C_TEXT : C_WARN);
                if (!ltr_can_accept(b, sel)) label1(F_TINY, LT("gui.ctr_det_hangar"), CX0 + 18, y + 44, COLW - 36, 20, C_WARN);
            } else {
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ctr_det_need"), lcp_vt_name(sel->want_type));
                label1(F_TINY, t, CX0 + 18, y + 22, COLW - 36, 20, C_WARN);
            }
        }
    }
    /* Rechts oben: eigene Angebote */
    n = tr_own(b, idx, CT_OWN_ROWS);
    card(COL2, CT_Y, COLW, CT_OWN_H, LT("gui.ctr_own_title"));
    if (n == 0) label(F_TINY, LT("gui.ctr_own_none"), COL2 + 18, CT_Y + 44, COLW - 36, 40, C_DIM);
    else {
        const ltr_offer_t *o = tr_find(g_tr_own_sel);
        if (o) {
            COLORREF c;
            const char *st = own_state_text(o, buf, sizeof buf, &c);
            label1(F_TINY, st, COL2 + 18, CT_Y + CT_OWN_H - 32, COLW - 36 - 150, 22, c);
        } else {
            label1(F_TINY, LT("gui.ctr_own_pick"), COL2 + 18, CT_Y + CT_OWN_H - 32, COLW - 36 - 150, 22, C_FAINT);
        }
    }
    /* Rechts unten: neues Angebot */
    card(COL2, CT_NEW_Y, COLW, CT_NEW_H, LT("gui.ctr_new_title"));
    if (!b->open) {
        label(F_TINY, LT("gui.ctr_closed"), COL2 + 18, CT_NEW_Y + 44, COLW - 36, 60, C_DIM);
    } else if (g_tr_ngive == 0) {
        label(F_TINY, LT("gui.ctr_new_none"), COL2 + 18, CT_NEW_Y + 44, COLW - 36, 60, C_DIM);
    } else {
        label1(F_SMALL, LT("gui.ctr_new_give"), COL2 + 18, CT_NEW_Y + 46, 80, 22, C_TEXT);
        label1(F_SMALL, LT("gui.ctr_new_want"), COL2 + 18, CT_NEW_Y + 82, 80, 22, C_TEXT);
        if (g_tr_nwant == 0) label(F_TINY, LT("gui.ctr_new_nowant"), COL2 + 18, CT_NEW_Y + 114, COLW - 36 - 170, 40, C_WARN);
        else if (ltr_own_open(b) >= (b->max_open > 0 ? b->max_open : 5))
            label(F_TINY, LT("gui.ctr_new_limit"), COL2 + 18, CT_NEW_Y + 114, COLW - 36 - 170, 40, C_WARN);
        else label(F_TINY, LT("gui.ctr_new_hint"), COL2 + 18, CT_NEW_Y + 114, COLW - 36 - 170, 40, C_FAINT);
    }
}

/* Selbsttest: Anzeige-Zustand (TRK_*), Stand-Hinweis, Daten-Zustand */
int ctrade_view(int *stale, int *state)
{
    if (stale) *stale = g_tr_stale;
    if (state) *state = g_tr.ok ? g_tr.b.state : -1;
    return g_tr_kind;
}

ULONGLONG ctrade_wait_ms(void)
{
    return g_tr_wait;
}

const char *ctrade_msg(void)
{
    return g_tr_msg;
}

int ctrade_check_kind(void)
{
    return g_tw_check.kind;
}

/* Selbsttest/Bilder: Auswahl ueber Listenindizes (-1 = keine) */
void ctrade_select(int market, int own)
{
    const ltr_board_t *b = tr_data();
    int idx[LTR_MAX_OFFERS], n;
    g_tr_sel[0] = g_tr_own_sel[0] = '\0';
    n = tr_market(b, idx, LTR_MAX_OFFERS);
    if (b && market >= 0 && market < n) strcpy_s(g_tr_sel, sizeof g_tr_sel, b->offer[idx[market]].handle);
    n = tr_own(b, idx, LTR_MAX_OFFERS);
    if (b && own >= 0 && own < n) strcpy_s(g_tr_own_sel, sizeof g_tr_own_sel, b->offer[idx[own]].handle);
    tr_sync();
}

void ctrade_busy_clear(void)
{
    g_tw_busy = 0;
    tr_sync();
}
