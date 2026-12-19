/* launcher_gui_wpsel.c - W892 Nachtrag 2 (Nutzerentscheid 14.12.): Auswahl der Waffensaetze beim Anwenden einer
 * VT-Konfiguration und Pack-Ersteller (LoC > Tools > VT configuration).
 *
 *  - Auswahl (wpx_select): Liste VT x TYPE A/B/C mit Haekchen (eigene Zeichnung, Mehrfachauswahl = Haekchen), je
 *    Zeile neu / geaendert / gleich gegenueber der aktiven Konfiguration und die Waffen; Vorgabe: alle Saetze der
 *    Datei an. Alle / Keine / ganzer VT an-aus, "Apply selected" (grau ohne Auswahl), "Cancel". Derselbe Dialog fuer
 *    Datei-Import und GameBanana-Download (wpx_import_file). Uebernehmen selbst: wpx_apply_sel (launcher_gui_wpshare.c).
 *  - Pack-Ersteller (wpx_pack_open, Knopf "Create VT pack..."): Quelle aktive Konfiguration oder ein Pilot (nur
 *    lesen), dieselbe Liste zum Abhaken, Felder Name/Autor/Beschreibung/Credits mit den Regeln des Lesers
 *    (lwj_head_ok, live geprueft; was der Leser ablehnt, laesst der Ersteller nicht zu), Ausgabe ueber den Speichern-
 *    Dialog als Zip fuer GameBanana (.sbloadout.json + README.txt) oder nur als .sbloadout.json.
 * Selbsttest ohne Fenster: g_wpl_confirm_auto/g_wpx_test_sel (Auswahl), wpx_pack_build/wpx_pack_save (Ersteller).
 * Bilder: wpx_sel_shot / wpx_pack_shot (ausserhalb des Bildschirms, ohne Aktivierung). ASCII-Quelltext. */
#include "launcher_gui_int.h"
#include "launcher_wpreset.h"
#include "launcher_wpjson.h"
#include "launcher_update.h"

enum {
    IDW_HEAD = 861, IDW_LIST, IDW_ALL, IDW_NONE, IDW_VT, IDW_COUNT, IDW_OK, IDW_JSON, IDW_CANCEL, IDW_SRCL, IDW_SRC,
    IDW_NAMEL, IDW_NAME, IDW_AUTHL, IDW_AUTH, IDW_DESCL, IDW_DESC, IDW_CREDL, IDW_CRED, IDW_INFO
};
#define WPS_W 680
#define WPS_ROW 24


int wpx_source_doc(int src, lwj_doc_t *d, char *msg, size_t cap); /* launcher_gui_wpshare.c */
int wpx_source_count(void);
void wpx_source_label(int src, char *out, size_t cap);
int wpx_active(lwj_doc_t *d);
const char *wpx_preview_text(const lwj_doc_t *imp, char *q, size_t cap);

typedef struct {
    int mode;      /* 0 Auswahl beim Anwenden, 1 Pack-Ersteller */
    int shot;      /* Bild: ausserhalb, ohne Aktivierung, Zeitgeber */
    char shot_path[1200];
    int done, result; /* result: 0 abgebrochen, 1 OK/Zip, 2 nur .sbloadout.json */
    lwj_doc_t doc;    /* Zeilen (Datei bzw. Quelle) */
    lwp_entry act[LWJ_MAXSETS];
    int na;
    unsigned char sel[LWJ_MAXSETS];
    HWND hd;
} ws_state_t;
/* W892 Nachtrag 3: Zustand je Dialog (ws_open legt an, ws_close gibt frei); nie zwei Dialoge gleichzeitig */
static ws_state_t *s_ws;
#define W (*s_ws)

static int ws_open(void)
{
    if (s_ws) return 0; /* schon ein Dialog offen */
    s_ws = (ws_state_t *)calloc(1, sizeof *s_ws);
    return s_ws != NULL;
}

static void ws_close(void)
{
    free(s_ws);
    s_ws = NULL;
}

/* ------------------------------------------------------------------ Liste */
static void ws_weapons(const lwp_entry *e, char *out, size_t cap)
{
    size_t o = 0;
    int i, first = 1;
    out[0] = 0;
    for (i = 0; i < 6 && o < cap; i++) {
        const char *n = lwj_weapon_name(i >= 3, e->w[i]);
        if (i == 3) first = 1;
        if (!n) continue;
        o += (size_t)_snprintf_s(out + o, cap - o, _TRUNCATE, "%s%s", first ? (i >= 3 && o ? "  |  " : "") : ", ", n);
        first = 0;
    }
}

static int ws_count(void)
{
    int i, n = 0;
    for (i = 0; i < W.doc.n; i++) n += W.sel[i] != 0;
    return n;
}

static void ws_sync(HWND hd)
{
    char t[200];
    HWND lb = bctl(hd, IDW_LIST);
    int i, n = 0;
    for (i = 0; i < W.doc.n; i++) {
        W.sel[i] = lb && SendMessageW(lb, LB_GETSEL, (WPARAM)i, 0) > 0;
        n += W.sel[i];
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.wps_count"), n, W.doc.n);
    ui_settext(bctl(hd, IDW_COUNT), t);
    if (W.mode == 0) EnableWindow(bctl(hd, IDW_OK), n > 0);
}

static void ws_fill(HWND hd)
{
    HWND lb = bctl(hd, IDW_LIST);
    int i;
    SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
    SendMessageW(lb, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < W.doc.n; i++) {
        SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)L"");
        SendMessageW(lb, LB_SETSEL, W.sel[i] ? TRUE : FALSE, (LPARAM)i);
    }
    SendMessageW(lb, LB_SETTOPINDEX, 0, 0);
    SendMessageW(lb, LB_SETCARETINDEX, 0, FALSE);
    SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lb, NULL, TRUE);
    ws_sync(hd);
}

static void ws_text(HDC dc, const char *u8, RECT r, COLORREF c, UINT fl)
{
    wchar_t w[400];
    u8_to_w(u8, w, 400);
    SetTextColor(dc, c);
    DrawTextW(dc, w, -1, &r, fl | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
}

static void ws_draw(const DRAWITEMSTRUCT *di)
{
    static const char *const kSt[3] = { "gui.wps_st_new", "gui.wps_st_changed", "gui.wps_st_same" };
    static const COLORREF kStC[3] = { C_OK, C_WARN, C_DIM };
    const int i = (int)di->itemID, on = (di->itemState & ODS_SELECTED) != 0;
    HDC dc = di->hDC;
    RECT r = di->rcItem, b, t;
    HBRUSH br;
    char s[400];
    if (i < 0 || i >= W.doc.n) return;
    br = CreateSolidBrush(on ? C_BTN : C_INPUT);
    FillRect(dc, &r, br);
    DeleteObject(br);
    b.left = r.left + SX(8);
    b.top = r.top + (r.bottom - r.top - SX(14)) / 2;
    b.right = b.left + SX(14);
    b.bottom = b.top + SX(14);
    br = CreateSolidBrush(on ? C_ACCENT : C_INPUT);
    FillRect(dc, &b, br);
    DeleteObject(br);
    br = CreateSolidBrush(on ? C_ACCENT_HI : C_INPUT_BRD);
    FrameRect(dc, &b, br);
    DeleteObject(br);
    if (on) { /* Haekchen */
        HPEN pen = CreatePen(PS_SOLID, SX(2), C_ON_ACCENT), op = (HPEN)SelectObject(dc, pen);
        MoveToEx(dc, b.left + SX(3), b.top + SX(7), NULL);
        LineTo(dc, b.left + SX(6), b.top + SX(10));
        LineTo(dc, b.left + SX(11), b.top + SX(4));
        SelectObject(dc, op);
        DeleteObject(pen);
    }
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, g_f[F_SMALL]);
    t = r;
    t.left = r.left + SX(32);
    t.right = r.left + SX(170);
    ws_text(dc, lwj_vt_name(W.doc.e[i].vt), t, C_TEXT, DT_LEFT);
    t.left = t.right;
    t.right = t.left + SX(64);
    _snprintf_s(s, sizeof s, _TRUNCATE, "TYPE %c", 'A' + (W.doc.e[i].type < 3 ? W.doc.e[i].type : 0));
    ws_text(dc, s, t, C_TEXT, DT_LEFT);
    t.left = t.right + SX(6);
    t.right = r.right - SX(W.mode == 0 ? 86 : 8);
    ws_weapons(&W.doc.e[i], s, sizeof s);
    SelectObject(dc, g_f[F_TINY]);
    ws_text(dc, s, t, C_DIM, DT_LEFT);
    if (W.mode == 0) {
        const int st = lwj_set_state(&W.doc.e[i], W.act, W.na);
        SelectObject(dc, g_f[F_SMALL]);
        t.left = r.right - SX(84);
        t.right = r.right - SX(8);
        ws_text(dc, LT(kSt[st]), t, kStC[st], DT_RIGHT);
    }
    if (di->itemState & ODS_FOCUS) DrawFocusRect(dc, &r);
}

/* ganzer VT der Zeile mit dem Eingabefokus: alle an, wenn nicht alle an sind, sonst alle aus */
static void ws_vt_toggle(HWND hd)
{
    HWND lb = bctl(hd, IDW_LIST);
    int c = (int)SendMessageW(lb, LB_GETCARETINDEX, 0, 0), i, all = 1;
    if (c < 0 || c >= W.doc.n) return;
    for (i = 0; i < W.doc.n; i++)
        if (W.doc.e[i].vt == W.doc.e[c].vt) all &= W.sel[i] != 0;
    for (i = 0; i < W.doc.n; i++)
        if (W.doc.e[i].vt == W.doc.e[c].vt) SendMessageW(lb, LB_SETSEL, all ? FALSE : TRUE, (LPARAM)i);
    ws_sync(hd);
}

/* ------------------------------------------------------------------ Pack-Ersteller: Felder */
static const int kFieldId[LWJ_F_N] = { IDW_NAME, IDW_AUTH, IDW_DESC, IDW_CRED };
static const char *const kFieldKey[LWJ_F_N] = { "gui.wpp_name", "gui.wpp_author", "gui.wpp_desc", "gui.wpp_credits" };
static const int kFieldMax[LWJ_F_N] = { 80, 80, 1000, 500 };

/* Felder pruefen (Regeln des Lesers). 0 = gueltig, sonst Meldung in msg. */
static int wpp_fields_ok(const char *const f[LWJ_F_N], char *msg, size_t cap)
{
    int k;
    for (k = 0; k < LWJ_F_N; k++) {
        if (lwj_head_ok(k, f[k])) continue;
        if (k == LWJ_F_NAME && !f[k][strspn(f[k], " ")]) strcpy_s(msg, cap, LT("gui.wpp_need_name"));
        else _snprintf_s(msg, cap, _TRUNCATE, LT("gui.wpp_bad_field"), LT(kFieldKey[k]), kFieldMax[k]);
        return 1;
    }
    return 0;
}

/* Pack aus Quelle src (0 aktiv, k Pilot), Auswahl sel (NULL = alle) und Feldern. 0 = ok (out), sonst msg. */
/* W892 Nachtrag 3: Pack aus einem gegebenen Stand (im Dialog: genau die angezeigten Zeilen W.doc, nicht neu geladen) */
int wpx_pack_from(const lwj_doc_t *s, const unsigned char *sel, const char *name, const char *author,
                  const char *desc, const char *credits, lwj_doc_t *out, char *msg, size_t cap)
{
    const char *f[LWJ_F_N];
    f[LWJ_F_NAME] = name, f[LWJ_F_AUTHOR] = author, f[LWJ_F_DESC] = desc, f[LWJ_F_CREDITS] = credits;
    if (wpp_fields_ok(f, msg, cap) != 0) return 1;
    if (sel) lwj_pick(s, sel, out);
    else memcpy(out, s, sizeof *out);
    if (out->n <= 0) {
        strcpy_s(msg, cap, LT("gui.wps_none"));
        return 1;
    }
    strcpy_s(out->name, sizeof out->name, name);
    strcpy_s(out->author, sizeof out->author, author);
    strcpy_s(out->desc, sizeof out->desc, desc);
    strcpy_s(out->credits, sizeof out->credits, credits);
    out->gb[0] = 0;
    out->unknown = 0;
    if (lwj_pack_check(out) != LWJ_OK) {
        strcpy_s(msg, cap, LT("gui.wpx_err_head"));
        return 1;
    }
    return 0;
}

/* Quelle laden (0 = aktiv, 1.. = Pilot), dann wie wpx_pack_from (Selbsttest, Werkzeuge ohne Dialog) */
int wpx_pack_build(int src, const unsigned char *sel, const char *name, const char *author, const char *desc,
                   const char *credits, lwj_doc_t *out, char *msg, size_t cap)
{
    lwj_doc_t *s = (lwj_doc_t *)calloc(1, sizeof *s);
    int rc = 1;
    if (!s) return 1;
    if (wpx_source_doc(src, s, msg, cap) == 0) rc = wpx_pack_from(s, sel, name, author, desc, credits, out, msg, cap);
    free(s);
    return rc;
}

int wpx_pack_save(const lwj_doc_t *d, int as_zip, const wchar_t *path, char *msg, size_t cap)
{
    const char *v = lupd_version();
    if (lwj_pack_write(d, v && v[0] ? v : "0.9", as_zip, path) != 0) {
        strcpy_s(msg, cap, LT("gui.cx_nowrite"));
        return 1;
    }
    _snprintf_s(msg, cap, _TRUNCATE, LT(as_zip ? "gui.wpp_saved_zip" : "gui.wpx_exported"), d->n);
    return 0;
}

static void wpp_get_fields(HWND hd, char f[LWJ_F_N][1100])
{
    int k;
    for (k = 0; k < LWJ_F_N; k++) ui_gettext(bctl(hd, kFieldId[k]), f[k], 1100);
}

static void wpp_check_ui(HWND hd)
{
    char f[LWJ_F_N][1100], msg[400] = "";
    const char *p[LWJ_F_N];
    int k, bad, n = ws_count();
    wpp_get_fields(hd, f);
    for (k = 0; k < LWJ_F_N; k++) p[k] = f[k];
    bad = wpp_fields_ok(p, msg, sizeof msg);
    if (!bad && n == 0) {
        strcpy_s(msg, sizeof msg, LT("gui.wps_none"));
        bad = 1;
    }
    ui_settext(bctl(hd, IDW_INFO), bad ? msg : LT("gui.wpp_hint"));
    EnableWindow(bctl(hd, IDW_OK), !bad);
    EnableWindow(bctl(hd, IDW_JSON), !bad);
}

/* Quelle laden: Zeilen (alle an), Felder aus dem Kopf der Quelle (Nennungen bleiben erhalten) */
static void wpp_load_source(HWND hd, int src)
{
    char msg[300];
    int i;
    memset(W.sel, 0, sizeof W.sel); /* W892 N3: Auswahl beim Quellwechsel vollstaendig neu */
    if (wpx_source_doc(src, &W.doc, msg, sizeof msg) != 0) {
        memset(&W.doc, 0, sizeof W.doc);
        ui_settext(bctl(hd, IDW_INFO), msg);
    }
    for (i = 0; i < W.doc.n; i++) W.sel[i] = 1;
    ui_settext(bctl(hd, IDW_NAME), W.doc.name);
    ui_settext(bctl(hd, IDW_AUTH), W.doc.author);
    ui_settext(bctl(hd, IDW_DESC), W.doc.desc);
    ui_settext(bctl(hd, IDW_CRED), W.doc.credits);
    ws_fill(hd);
    wpp_check_ui(hd);
}

/* Speichern-Dialog (zip oder .sbloadout.json). 1 = gewaehlt. */
static int wpp_save_dialog(HWND hd, int as_zip, const char *defname, wchar_t *out, size_t cap)
{
    OPENFILENAMEW ofn;
    wchar_t filter[200], title[128];
    const wchar_t *fz = L"Zip (*.zip)\0*.zip\0", *fj = L"Steelbound VT configuration (*.sbloadout.json)\0*.sbloadout.json\0";
    const wchar_t *src = as_zip ? fz : fj;
    size_t n = 0;
    while (src[n] || src[n + 1]) n++;
    memcpy(filter, src, (n + 2) * sizeof(wchar_t));
    u8_to_w(defname, out, (int)cap);
    u8_to_w(LT("gui.wpp_title"), title, 128);
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hd;
    ofn.lpstrFile = out;
    ofn.nMaxFile = (DWORD)cap;
    ofn.lpstrFilter = filter;
    ofn.lpstrTitle = title;
    ofn.lpstrDefExt = as_zip ? L"zip" : L"sbloadout.json";
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_OVERWRITEPROMPT;
    return GetSaveFileNameW(&ofn) != 0;
}

static void wpp_save(HWND hd, int as_zip)
{
    char f[LWJ_F_N][1100], msg[600], slug[80], def[120];
    wchar_t path[1100];
    lwj_doc_t *d = (lwj_doc_t *)calloc(1, sizeof *d);
    if (!d) return;
    wpp_get_fields(hd, f);
    if (wpx_pack_from(&W.doc, W.sel, f[0], f[1], f[2], f[3], d, msg, sizeof msg) != 0) {
        ui_settext(bctl(hd, IDW_INFO), msg);
    } else {
        lwj_slug(d->name, slug, sizeof slug);
        _snprintf_s(def, sizeof def, _TRUNCATE, "%s%s", slug, as_zip ? ".zip" : ".sbloadout.json");
        if (!W.shot && !g_in_gui_selftest && wpp_save_dialog(hd, as_zip, def, path, 1100)) {
            if (wpx_pack_save(d, as_zip, path, msg, sizeof msg) == 0) {
                set_status_k(msg, 1);
                W.result = as_zip ? 1 : 2;
                W.done = 1;
            } else {
                ui_settext(bctl(hd, IDW_INFO), msg);
            }
        }
    }
    free(d);
}

/* ------------------------------------------------------------------ Fenster */
static LRESULT CALLBACK ws_proc(HWND hd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND: {
        const int id = LOWORD(wp), code = HIWORD(wp);
        HWND lb = bctl(hd, IDW_LIST);
        if (id == IDW_CANCEL || id == IDCANCEL) {
            W.result = 0;
            W.done = 1;
        } else if (id == IDW_OK && W.mode == 0) {
            ws_sync(hd);
            if (ws_count() > 0) {
                W.result = 1;
                W.done = 1;
            }
        } else if (id == IDW_OK || id == IDW_JSON) {
            ws_sync(hd);
            wpp_save(hd, id == IDW_OK);
        } else if (id == IDW_ALL || id == IDW_NONE) {
            SendMessageW(lb, LB_SETSEL, id == IDW_ALL ? TRUE : FALSE, (LPARAM)-1);
            ws_sync(hd);
            if (W.mode == 1) wpp_check_ui(hd);
        } else if (id == IDW_VT) {
            ws_vt_toggle(hd);
            if (W.mode == 1) wpp_check_ui(hd);
        } else if (id == IDW_LIST && code == LBN_SELCHANGE) {
            ws_sync(hd);
            if (W.mode == 1) wpp_check_ui(hd);
        } else if (id == IDW_SRC && code == CBN_SELCHANGE) {
            wpp_load_source(hd, (int)SendMessageW(bctl(hd, IDW_SRC), CB_GETCURSEL, 0, 0));
        } else if (code == EN_CHANGE && W.mode == 1) {
            wpp_check_ui(hd);
        }
        return 0;
    }
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT *mi = (MEASUREITEMSTRUCT *)lp;
        if (mi->CtlID == IDW_LIST) {
            mi->itemHeight = (UINT)SX(WPS_ROW);
            return TRUE;
        }
        break;
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT *di = (const DRAWITEMSTRUCT *)lp;
        if (di->CtlID == IDW_LIST) ws_draw(di);
        else draw_item(di);
        return TRUE;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLORSTATIC:
        return ctlcolor((HDC)wp, (HWND)lp);
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(hd, &r);
        FillRect((HDC)wp, &r, dialog_brush());
        return 1;
    }
    case WM_TIMER:
        if (wp == 9 && W.shot) {
            int rc;
            KillTimer(hd, 9);
            RedrawWindow(hd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
            rc = shot_window(hd, W.shot_path, 1);
            printf("shot: W892 %s -> %s%s\n", W.mode ? "pack creator" : "selection", rc == 0 ? "" : "FEHLER ",
                   W.shot_path);
            W.result = rc == 0 ? 1 : -1;
            W.done = 1;
        }
        return 0;
    case WM_CLOSE:
        W.result = 0;
        W.done = 1;
        return 0;
    }
    return DefWindowProcW(hd, msg, wp, lp);
}

static int ws_modal(void)
{
    static int reg;
    const int ui_mark = g_ui_n, list_h = W.mode == 0 ? 380 : 270, top = W.mode == 0 ? 96 : 46;
    const int by = top + list_h + 8, h = W.mode == 0 ? by + 86 : by + 270;
    DWORD exs = W.shot ? (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW) : 0;
    RECT rc = { 0, 0, 0, 0 };
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT, k;
    wchar_t title[128];
    MSG m;
    HWND hd, c;
    int quit = 0;
    WPARAM quit_code = 0;
    if (!reg) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = ws_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"SbVtSelect";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        RegisterClassW(&wc);
        reg = 1;
    }
    W.done = 0;
    W.result = 0;
    rc.right = SX(WPS_W);
    rc.bottom = SX(h);
    AdjustWindowRectEx(&rc, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, exs);
    if (W.shot) {
        offscreen_pos(&x, &y);
    } else if (g_hwnd) {
        RECT pr;
        GetWindowRect(g_hwnd, &pr);
        x = pr.left + ((pr.right - pr.left) - (rc.right - rc.left)) / 2;
        y = pr.top + ((pr.bottom - pr.top) - (rc.bottom - rc.top)) / 2;
    }
    u8_to_w(LT(W.mode == 0 ? "gui.wps_title" : "gui.wpp_title"), title, 128);
    hd = CreateWindowExW(exs, L"SbVtSelect", title, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, x, y,
                         rc.right - rc.left, rc.bottom - rc.top, g_hwnd, NULL, GetModuleHandleW(NULL), NULL);
    if (!hd) return 0;
    W.hd = hd;
    {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    }
    if (W.mode == 0) {
        static char q[4000];
        char t[4400];
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s\n%s", wpx_preview_text(&W.doc, q, sizeof q), LT("gui.wps_hint"));
        mk(hd, K_STATIC, IDW_HEAD, PG_DIALOG, 12, 10, WPS_W - 24, top - 16, t, WS_VISIBLE);
    } else {
        mk(hd, K_STATIC, IDW_SRCL, PG_DIALOG, 12, 14, 110, 22, LT("gui.wpp_source"), WS_VISIBLE);
        c = mk(hd, K_COMBO, IDW_SRC, PG_DIALOG, 126, 10, WPS_W - 138, 30, "", WS_VISIBLE);
        {
            const int nf = wpx_source_count();
            char lab[400];
            for (k = 0; k <= nf; k++) {
                wpx_source_label(k, lab, sizeof lab);
                combo_add(c, lab);
            }
            ComboBox_SetCurSel(c, 0);
        }
    }
    mk(hd, K_LIST, IDW_LIST, PG_DIALOG, 12, top, WPS_W - 24, list_h, "",
       WS_VISIBLE | LBS_OWNERDRAWFIXED | LBS_MULTIPLESEL | LBS_HASSTRINGS);
    mk(hd, K_BTN, IDW_ALL, PG_DIALOG, 12, by, 96, 28, LT("gui.wps_all"), WS_VISIBLE);
    mk(hd, K_BTN, IDW_NONE, PG_DIALOG, 114, by, 96, 28, LT("gui.wps_none_btn"), WS_VISIBLE);
    mk(hd, K_BTN, IDW_VT, PG_DIALOG, 216, by, 150, 28, LT("gui.wps_vt"), WS_VISIBLE);
    mk(hd, K_STATIC, IDW_COUNT, PG_DIALOG, 376, by + 4, WPS_W - 388, 22, "", WS_VISIBLE | SS_RIGHT);
    if (W.mode == 0) {
        mk(hd, K_ACCENT, IDW_OK, PG_DIALOG, WPS_W - 12 - 120 - 8 - 170, h - 44, 170, 32, LT("gui.wps_apply"), WS_VISIBLE);
        mk(hd, K_BTN, IDW_CANCEL, PG_DIALOG, WPS_W - 12 - 120, h - 44, 120, 32, LT("gui.btn_cancel"), WS_VISIBLE);
        ws_fill(hd);
    } else {
        int fy = by + 40;
        static const int kLab[LWJ_F_N] = { IDW_NAMEL, IDW_AUTHL, IDW_DESCL, IDW_CREDL };
        for (k = 0; k < LWJ_F_N; k++, fy += 32) {
            mk(hd, K_STATIC, kLab[k], PG_DIALOG, 12, fy + 4, 110, 22, LT(kFieldKey[k]), WS_VISIBLE);
            c = mk(hd, K_EDIT, kFieldId[k], PG_DIALOG, 126, fy, WPS_W - 138, 26, "", WS_VISIBLE);
            SendMessageW(c, EM_SETLIMITTEXT, (WPARAM)kFieldMax[k], 0);
        }
        mk(hd, K_STATIC, IDW_INFO, PG_DIALOG, 12, fy + 2, WPS_W - 24, 38, "", WS_VISIBLE);
        mk(hd, K_ACCENT, IDW_OK, PG_DIALOG, WPS_W - 12 - 110 - 8 - 210 - 8 - 240, h - 44, 240, 32, LT("gui.wpp_save_zip"),
           WS_VISIBLE);
        mk(hd, K_BTN, IDW_JSON, PG_DIALOG, WPS_W - 12 - 110 - 8 - 210, h - 44, 210, 32, LT("gui.wpp_save_json"),
           WS_VISIBLE);
        mk(hd, K_BTN, IDW_CANCEL, PG_DIALOG, WPS_W - 12 - 110, h - 44, 110, 32, LT("gui.btn_cancel"), WS_VISIBLE);
        wpp_load_source(hd, 0);
    }
    if (g_hwnd) EnableWindow(g_hwnd, FALSE);
    if (W.shot) {
        if (!is_offscreen(hd)) {
            printf("shot: FEHLER W892-Dialog nicht ausserhalb des Bildschirms - Abbruch\n");
            W.result = -1;
            W.done = 1;
        } else {
            ShowWindow(hd, SW_SHOWNOACTIVATE);
            SetTimer(hd, 9, 400, NULL);
        }
    } else {
        ShowWindow(hd, SW_SHOW);
        SetFocus(bctl(hd, IDW_LIST));
    }
    UpdateWindow(hd);
    while (!W.done) {
        const BOOL got = GetMessageW(&m, NULL, 0, 0);
        if (got == 0 || got == -1) { /* WM_QUIT (bzw. Fehler): Dialog zu, Quit fuer die Hauptschleife erhalten */
            quit = got == 0;
            quit_code = m.wParam;
            W.result = 0;
            break;
        }
        if (IsDialogMessageW(hd, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (g_hwnd) EnableWindow(g_hwnd, TRUE);
    DestroyWindow(hd);
    W.hd = NULL;
    g_ui_n = ui_mark;
    if (quit) PostQuitMessage((int)quit_code);
    return W.result;
}

/* ------------------------------------------------------------------ Einstiege */
/* Auswahl beim Anwenden: sel[i] je Satz von imp. 1 = "Apply selected", 0 = abgebrochen. */
int wpx_select(const lwj_doc_t *imp, const lwp_entry *act, int na, unsigned char *sel)
{
    int i;
    for (i = 0; i < imp->n; i++) sel[i] = 1; /* Vorgabe: alle Saetze der Datei */
    if (g_wpl_confirm_auto >= 0) {   /* Selbsttest: 0 = abbrechen, sonst alle bzw. g_wpx_test_sel */
#if SB_LAUNCHER_SELFTEST
        if (g_wpx_test_sel_on) memcpy(sel, g_wpx_test_sel, (size_t)imp->n);
#endif
        return g_wpl_confirm_auto != 0;
    }
    if (gui_offscreen()) return 0;
    if (!ws_open()) return 0; /* nie verschachtelt: zweiter Aufruf = abgebrochen */
    memcpy(&W.doc, imp, sizeof W.doc);
    W.na = na < LWJ_MAXSETS ? na : LWJ_MAXSETS;
    memcpy(W.act, act, sizeof(lwp_entry) * (size_t)W.na);
    memcpy(W.sel, sel, (size_t)imp->n);
    W.mode = 0;
    W.shot = 0;
    i = ws_modal() == 1;
    if (i) memcpy(sel, W.sel, (size_t)imp->n);
    ws_close();
    return i;
}

/* Knopf "Create VT pack..." */
void wpx_pack_open(void)
{
    if (gui_offscreen() || g_share_busy > 0 || !ws_open()) return;
    share_enter(); /* W892 N3: GameBanana-Downloads warten, bis der Pack-Ersteller zu ist */
    W.mode = 1;
    W.shot = 0;
    ws_modal();
    ws_close();
    share_leave();
}

/* Bilder: Auswahl mit imp gegen die aktive Konfiguration (unsel = Zeilen ohne Haekchen), Pack-Ersteller */
int wpx_sel_shot(const lwj_doc_t *imp, const unsigned char *unsel, const char *path)
{
    lwj_doc_t *a;
    int i, rc;
    if (!ws_open()) return 1;
    a = (lwj_doc_t *)calloc(1, sizeof *a);
    if (!a) {
        ws_close();
        return 1;
    }
    memcpy(&W.doc, imp, sizeof W.doc);
    W.na = wpx_active(a) < 0 ? 0 : a->n;
    memcpy(W.act, a->e, sizeof(lwp_entry) * (size_t)W.na);
    free(a);
    for (i = 0; i < imp->n; i++) W.sel[i] = !(unsel && unsel[i]);
    W.mode = 0;
    W.shot = 1;
    strcpy_s(W.shot_path, sizeof W.shot_path, path);
    rc = ws_modal() == 1 ? 0 : 1;
    ws_close();
    return rc;
}

int wpx_pack_shot(const char *path)
{
    int rc;
    if (!ws_open()) return 1;
    W.mode = 1;
    W.shot = 1;
    strcpy_s(W.shot_path, sizeof W.shot_path, path);
    rc = ws_modal() == 1 ? 0 : 1;
    ws_close();
    return rc;
}
