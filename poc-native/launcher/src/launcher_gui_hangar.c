/* launcher_gui_hangar.c - W897 HANGAR (Phase 2, Teil 2a): eigenes Fenster "Hangar" fuer Line of Contact - Piloten,
 * Waffensaetze und VT-Farben verwalten (Spezifikation: Klickdummy hangar_mock_final.html, Brief W897 "PHASE 2").
 *
 *  - Fenster: aus LoC > Tools > Karte "Hangar" (Open Hangar...) und aus Mods > Library (Use in Hangar... bei
 *    VT-Konfigurationen). Gross (90 % der Arbeitsflaeche, mindestens 1280 x 800 bzw. die Arbeitsflaeche), frei
 *    vergroesserbar, DPI je Monitor (WM_DPICHANGED), eigenes Fenster neben dem Launcher (gehoert ihm, kein Vordergrund-
 *    Zwang). Alles selbst gezeichnet (Leinwand canvas_t, Trefferliste je Bild), nur die Textfelder sind EDIT-Fenster.
 *    Spalten mit festen Breiten je Fensterbreite, gleiche Hoehen, Inhalte scrollen in ihren Karten.
 *  - Navigation: Pilots, Collection, Paint shop (2b), Weapon shop (2d), Share packs (2c); Kopfzeile mit "? How it works", Fusszeile mit
 *    Statuszeile und "Undo last apply" (Verlauf: jeder Schritt einzeln, beliebig oft).
 *  - Pilots: Pilotenliste (aktueller Gamertag) + "New pilots"; Tabelle aller VTs (Waffensaetze als Chip mit Herkunft,
 *    STD/URB/WDL/DES als Farbfelder: Werk = gestrichelt/blass, sonst Herkunftspunkt, Auswahl = heller Rahmen);
 *    rechts die VT-Karte und nur das angeklickte Element; unten Save all / Reset all.
 *  - Apply-Dialog (Targets -> Preview), Reset to factory, Details-Dialog (Save to collection, Rename / edit details),
 *    Collection (Suche, Segmente Art/Herkunft, Karten, Detail, Where it is used, Remove/Hide).
 *  - Solange LoC laeuft: nur lesen (Hinweis oben, schreibende Knoepfe aus), vor jedem Schreiben erneut geprueft.
 * Daten und Schreiben: launcher_hangar.c (ohne Fenster). Texte gui.hg_*. ASCII-Quelltext. */
#include "launcher_gui_int.h"
#include "launcher_hangar.h"
#include "launcher_gui_hangar_hx.h"
#include "launcher_update.h"
#include "launcher_wpreset.h"
#include "launcher_modlib.h"
#include "launcher_insig.h"      /* W928 HANGAR-INSIGNIA */
#include "launcher_insig_ed.h"
#include "launcher_insig_pack.h"
#include "launcher_gui_insig.h"
#include "loc_wpreset_file.h"
#include "loc_wpreset_names.h" /* 2d: Zahl der Waffen je Art */
#include <commdlg.h>
#include <math.h>
#include <time.h>

/* ------------------------------------------------------------------ Selbsttest-Haken */

int wpx_activate(const lwj_doc_t *d, int own);  /* launcher_gui_wpshare.c */
int wpx_active(lwj_doc_t *d);
void wpx_keep_prev(const wchar_t *bk, const char *prev_key);
void wpx_undo_after(const wchar_t *bk);
void wpx_key_value(char *out, size_t cap);
void wpx_dir(wchar_t *out, size_t cap);          /* Ordner der Vorgaben fuer neue Piloten */
int loc_cfg_setkey(const char *key, const char *val); /* launcher_gui_loc.c: 0 ok, 1 gesperrt, 2 Datei fehlt */
int wpl_set_on(int on);                         /* launcher_gui_wpreset.c */
int wpl_is_running(void);
void wpl_default_path(wchar_t *out, size_t cap);
int wpx_comm_newer(char *ver, size_t cap);      /* launcher_gui_wpshare.c (W895) */
int wpx_comm_in_use(void);                      /* launcher_gui_wpshare.c (W896) */
static void hg_invalidate(void);
extern int g_loc_wpreset;

/* ------------------------------------------------------------------ Farben (Klickdummy) */
#define HC_BG RGB(0x12, 0x15, 0x1b)
#define HC_PANEL RGB(0x1b, 0x1f, 0x27)
#define HC_PANEL2 RGB(0x22, 0x27, 0x33)
#define HC_LINE RGB(0x2e, 0x34, 0x43)
#define HC_LINE2 RGB(0x25, 0x2a, 0x36)
#define HC_TEXT RGB(0xe6, 0xe8, 0xec)
#define HC_MUTED RGB(0x9a, 0xa1, 0xad)
#define HC_DIM RGB(0x6c, 0x73, 0x81)
#define HC_ACC RGB(0xe0, 0x91, 0x3a)
#define HC_ACC2 RGB(0xf2, 0xa5, 0x4d)
#define HC_SEL RGB(0xe8, 0xec, 0xf2)
#define HC_INPUT RGB(0x15, 0x19, 0x22)
#define HC_TITLE RGB(0x0f, 0x12, 0x17)
#define HC_NAV RGB(0x14, 0x17, 0x1e)
#define HC_ROWSEL RGB(0x26, 0x2c, 0x39)
#define HC_HOVER RGB(0x20, 0x25, 0x2f)
#define HC_SLOT RGB(0x18, 0x1c, 0x24)
#define HC_OK RGB(0x5f, 0xbf, 0x77)
#define HC_WARN RGB(0xe0, 0xb8, 0x4a)
#define HC_ERR RGB(0xec, 0x60, 0x54)
#define HC_PIL RGB(0x4f, 0x8f, 0xd6)  /* W925: Modus "Edit pilot" (Spielstand) */
#define HC_PILBG RGB(0x17, 0x22, 0x31)

/* Herkunft: Punkt-/Badgefarben (Badge: Text, Rand, Grund) - nie die Auswahlfarbe */
static const COLORREF kDot[HG_O_N] = { RGB(0x8a, 0x93, 0xa3), RGB(0x5f, 0xbf, 0x77), RGB(0x4f, 0x8f, 0xd6),
                                       RGB(0xa0, 0x7a, 0xd6), RGB(0x4f, 0xc1, 0xb8), RGB(0xe0, 0x91, 0x3a),
                                       RGB(0x8a, 0x93, 0xa3) };
static const COLORREF kBadge[HG_O_N][3] = {
    { RGB(0x6c, 0x73, 0x81), RGB(0x3a, 0x40, 0x4c), HC_PANEL },          /* factory */
    { RGB(0xbf, 0xe3, 0xc8), RGB(0x2f, 0x6a, 0x40), RGB(0x15, 0x27, 0x1b) }, /* own */
    { RGB(0x9c, 0xc4, 0xef), RGB(0x2f, 0x5a, 0x8a), RGB(0x17, 0x25, 0x36) }, /* game */
    { RGB(0xd9, 0xc2, 0xf7), RGB(0x5b, 0x3f, 0x86), RGB(0x22, 0x19, 0x2f) }, /* made */
    { RGB(0x9f, 0xe3, 0xdc), RGB(0x2b, 0x6b, 0x66), RGB(0x12, 0x28, 0x2a) }, /* file */
    { RGB(0xf3, 0xb6, 0x79), RGB(0x7a, 0x4e, 0x1f), RGB(0x2b, 0x1e, 0x10) }, /* mod */
    { RGB(0xc3, 0xc8, 0xd1), RGB(0x4a, 0x50, 0x5c), RGB(0x23, 0x26, 0x2d) }, /* incl */
};

enum { HF_BODY, HF_SMALL, HF_TINY, HF_MINI, HF_SEMI, HF_H2, HF_H3, HF_BADGE, HF_TITLE, HF_N };
enum { TAB_PILOTS = 0, TAB_COLL, TAB_PAINT, TAB_WEAPON, TAB_SHARE, TAB_INSIG, TAB_N }; /* TAB_INSIG: W928 (angehaengt, Navigation
                                                                                 * zeigt sie vor Share packs) */
enum { DLG_NONE = 0, DLG_APPLY, DLG_RESET, DLG_DETAILS, DLG_HELP, DLG_PICK, DLG_LEAVE, DLG_IEXPORT, DLG_IIMPORT }; /* LEAVE: W922 N2
                                                                                 * ungespeicherte Aenderungen; I*: W928 Insignien-Packs */
enum { SR_PLIST = 0, SR_VTT, SR_DET, SR_COLL, SR_CDET, SR_DLG, SR_PICK, SR_DD, SR_VTL, SR_PTAB, SR_SHARE, SR_SHLIST, SR_WVT, SR_WCMP, SR_WMID, SR_ISLOTS, SR_ITOOLS, SR_N };

/* Treffer-IDs: launcher_gui_hangar_hx.h */

/* Anzeige der Farben (2c): HG_LOOK_MODEL (Standard) oder HG_LOOK_MENU; gilt fuer alle Farbfelder des Hangars, bleibt fuer
 * die Launcher-Sitzung (nur Darstellung). W922: Schalter nur auf Seiten mit Farbfeldern (Pilots, Collection, Paint shop,
 * Farbwahl, Apply mit Farben), in der Seite selbst - nicht mehr in der Kopfzeile */
static int s_look = HG_LOOK_MODEL;
static int sh_has(const char *ref); /* Share packs: Eintrag im Pack */

typedef struct {
    RECT r;
    int id, arg, en;
    const char *tip;
} hhit_t;

#define HG_HITS 1600
#define HG_DDMAX 104 /* W928: 100 Insignien-Plaetze */

typedef struct {
    int step;
    int fam;          /* HG_K_WS oder HG_K_COL (Farben: Schemata und Liveries) */
    int item;         /* Index in H.it */
    int entry;        /* Farben: 0..ns-1 Schema, ns.. Livery */
    int pil[HG_MAXP];
    int newp;
    int vtmode;       /* 0 nur dieser VT, 1 alle, 2 Auswahl, 3 Matrix (W927, nur ohne VT-Kontext) */
    uint32_t pick;
    int pat;
    int wsscope;      /* 0 nur dieser VT, 1 alle VTs des Pakets, 2 Matrix (W927, nur ohne VT-Kontext) */
    int wsfrom[3];    /* -1 behalten, 0..2 Typ des Pakets */
    int ovw;
    int vt;
    int vtctx;        /* W927: 1 = aus Pilots mit gewaehltem VT ("Only <VT>"), 0 = aus der Collection / ohne VT */
    uint32_t msel[4]; /* W927 Matrix: je Spalte (TYPE A/B/C bzw. Pattern; Schema: Spalte 0) ein Bit je VT */
    lwj_doc_t *wd;
    lcs_doc_t *cd;
} hg_apply_t;

typedef struct {
    int ws, p[HG_NPAT], all;
} hg_reset_t;

enum { DT_SAVE_PAT = 1, DT_SAVE_LIV, DT_SAVE_WS, DT_RENAME, DT_PAINT_COL, DT_PAINT_LIV, DT_WSHOP, DT_PEXPORT }; /* PAINT_*: aus dem Paint shop, WSHOP: Weapon shop, PEXPORT: W925 Export aus "Edit pilot" */

typedef struct {
    int mode, kind;   /* DT_*, HG_K_* */
    char name[96], desc[LML_DESC + 4];
    int pat, vt;      /* Vorschlag-Pattern / made for (LCS_ANY) */
    int src_pat;      /* DT_SAVE_PAT: Quelle Pattern */
    int item;         /* DT_RENAME */
    int apply_after;  /* DT_PAINT_*: nach dem Speichern den Apply-Dialog oeffnen (Save & apply...) */
    int shop;         /* DT_PEXPORT: 0 Weapon shop, 1 Paint shop; kind HG_K_LIV / HG_K_COL = Livery / Schema (pat) */
    uint32_t vts;     /* DT_PEXPORT: gewaehlte VTs (Bit je VT) */
    int types;        /* DT_PEXPORT Weapon: TYPE A/B/C (Bit 0..2) */
} hg_details_t;

static struct {
    HWND w;
    int dpi, cw, ch, shot;
    canvas_t cv;
    HFONT f[HF_N];
    int fdpi;
    int tab;
    /* Daten */
    hg_rom_t rom;
    int rom_src; /* 0 keine, 1 Spiel, 2 Kopie, 3 Test */
    hg_ctx_t ctx;
    int ctx_ok;
    char tag[16];
    hg_item_t *it;
    int ni;
    char root[1100];
    wchar_t incl[1200];
    /* Pilots */
    int pilot, vt, el; /* el: -1 nichts, 0..3 Pattern, 4 Waffensaetze */
    /* Collection */
    int kind, origin;
    char q[128], selref[HG_REF];
    /* Status */
    char status[700];
    int stk;
    int ro;
    hg_step_t last;
    int has_last;
    /* Dialoge */
    int dlg;
    int dlg_want, dlg_used; /* gemessene Hoehe (Inhalt + Kopf + Fuss) / beim Zeichnen benutzt */
    hg_apply_t ap;
    hg_reset_t rs;
    hg_details_t dt;
    /* Auswahlliste */
    int dd_open, dd_id, dd_arg, dd_n, dd_sel;
    RECT dd_anchor;
    char dd_txt[HG_DDMAX][100];
    int dd_en[HG_DDMAX];
    /* Treffer, Maus */
    hhit_t hit[HG_HITS];
    int nhit, hot_i, press_i;
    int mx, my, mouse_in;
    char tips[24000];
    size_t ntips;
    /* Scrollen */
    int so[SR_N], sh[SR_N];
    RECT sr[SR_N], sr_prev[SR_N]; /* Bereich, Ausschnitt davor (verschachtelte Bereiche) */
    int sr_drag, sr_drag_y0, sr_drag_so;
    RECT clip;
    /* Textfelder */
    HWND ed_q, ed_name, ed_desc, ed_pname, ed_hex, ed_sname, ed_sauth, ed_sdesc;
    RECT ed_q_r, ed_name_r, ed_desc_r, ed_pname_r, ed_hex_r, ed_sname_r, ed_sauth_r, ed_sdesc_r;
    int ed_q_on, ed_name_on, ed_desc_on, ed_pname_on, ed_hex_on, ed_sname_on, ed_sauth_on, ed_sdesc_on;
    char sh_name[96], sh_author[96], sh_desc[1000]; /* 2c Share packs */
    char last_url[200];   /* zuletzt geoeffnete Seite (Selbsttest) */
    /* W897 2b */
    hg_paint_t P;
    hg_pick_t PK;
    hg_wshop_t W;         /* 2d: Weapon shop */
    HWND ed_wname;
    RECT ed_wname_r;
    int ed_wname_on;
    int sl_drag;          /* Regler, der gerade gezogen wird (Teil*3+Kanal), -1 = keiner */
    RECT sl_r;
    int ncol_on, ncol_n;  /* Farben fuer neue Piloten: Schalter, Eintraege der Tabelle */
    char ncol_name[96];
    int in_edit_sync;
    /* W922 N2: Rueckfrage bei ungespeicherten Aenderungen - aufgeschobene Aktion (Art LV_*, Treffer-ID/Wert) */
    struct {
        int on, shop, kind, id, arg;
    } lv;
    int close_req;        /* Schliessen freigegeben (Selbsttest ohne Fenster) */
    int ws_first;         /* Weapon shop: VTs des Eintrags zuerst */
    int csort;            /* Sammlung: 0 neueste, 1 Name, 2 zuletzt geaendert, 3 Art */
    char csel[64][HG_REF]; /* Sammlung: Mehrfachauswahl (Referenzen) */
    int ncsel;
    HWND ed_iname, ed_iauth, ed_idesc; /* W928: Pack-Export Name / Autor / Beschreibung */
    RECT ed_iname_r, ed_iauth_r, ed_idesc_r;
    int ed_iname_on, ed_iauth_on, ed_idesc_on;
} H;
enum { LV_CLICK = 1, LV_DD, LV_CLOSE };

static void hg_render(void);
static void hg_reload(int coll);
static void clean_text(char *s, size_t lim);
static void hg_click(int id, int arg);
static void start_pick(int id, int v);
static int leave_check(int shop, int kind, int id, int arg);
static int leave_close_ok(void);
static void dlg_leave(void);
static int hg_confirm(const char *text, const char *title);
static void pe_sync(void); /* W925 */
static int pe_can_undo(int shop);
static int shop_dirty(int shop);
static int shop_title(int x, int y, int w, int shop, int pmode, const char *lead);
/* W928 HANGAR-INSIGNIA (launcher_gui_hangar_insig.inc) */
static int ins_dd_fill(int id, int arg);
static int ins_dd_pick(int id, int arg, int v);
static void view_insig(int x, int y, int w, int h);
static int ins_click(int id, int arg);
static int ins_dirty(void);
static void ins_revert(void);
static int ins_save_to(int s, int ask);
static void dlg_iexport(void);
static void dlg_iimport(void);
static void ins_state_reset(void);
static int ins_mouse(UINT msg, int mx, int my);
static void ins_leave_text(char *name, size_t cap);
static void ins_on_activate(void);
static void ins_edits_read(void);
static void ins_cmd(int id);
static int ins_cur_slot(void);
static int ins_can_save(void);
static int pe_toolbar(int x, int y, int w, int shop, int can, const char *why);

/* ------------------------------------------------------------------ Masse, Schriften */
static int S(int v)
{
    return MulDiv(v, H.dpi ? H.dpi : 96, 96);
}

static void fonts_free_h(void)
{
    int i;
    for (i = 0; i < HF_N; i++) {
        if (H.f[i]) DeleteObject(H.f[i]);
        H.f[i] = NULL;
    }
}

static HFONT mkf(int px, int weight)
{
    static const wchar_t *const face[] = { L"Segoe UI Variable Text", L"Segoe UI" };
    HFONT f = NULL;
    int i;
    for (i = 0; i < 2 && !f; i++) {
        HDC dc;
        wchar_t got[64] = L"";
        if (i == 0 && g_o.font_classic) continue;
        f = CreateFontW(-MulDiv(px, H.dpi, 96), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face[i]);
        if (!f || i == 1) break;
        dc = GetDC(NULL);
        {
            HGDIOBJ o = SelectObject(dc, f);
            GetTextFaceW(dc, 64, got);
            SelectObject(dc, o);
        }
        ReleaseDC(NULL, dc);
        if (_wcsicmp(got, face[i]) != 0) {
            DeleteObject(f);
            f = NULL;
        }
    }
    return f;
}

static void fonts_make_h(void)
{
    if (H.fdpi == H.dpi && H.f[0]) return;
    fonts_free_h();
    H.f[HF_BODY] = mkf(14, FW_NORMAL);
    H.f[HF_SMALL] = mkf(13, FW_NORMAL);
    H.f[HF_TINY] = mkf(12, FW_NORMAL);
    H.f[HF_MINI] = mkf(11, FW_NORMAL);
    H.f[HF_SEMI] = mkf(14, FW_SEMIBOLD);
    H.f[HF_H2] = mkf(20, FW_SEMIBOLD);
    H.f[HF_H3] = mkf(15, FW_SEMIBOLD);
    H.f[HF_BADGE] = mkf(11, FW_SEMIBOLD);
    H.f[HF_TITLE] = mkf(15, FW_SEMIBOLD);
    H.fdpi = H.dpi;
    if (H.ed_q) SendMessageW(H.ed_q, WM_SETFONT, (WPARAM)H.f[HF_BODY], TRUE);
    if (H.ed_name) SendMessageW(H.ed_name, WM_SETFONT, (WPARAM)H.f[HF_BODY], TRUE);
    if (H.ed_desc) SendMessageW(H.ed_desc, WM_SETFONT, (WPARAM)H.f[HF_BODY], TRUE);
    if (H.ed_pname) SendMessageW(H.ed_pname, WM_SETFONT, (WPARAM)H.f[HF_BODY], TRUE);
    if (H.ed_hex) SendMessageW(H.ed_hex, WM_SETFONT, (WPARAM)H.f[HF_BODY], TRUE);
    if (H.ed_sname) SendMessageW(H.ed_sname, WM_SETFONT, (WPARAM)H.f[HF_BODY], TRUE);
    if (H.ed_sauth) SendMessageW(H.ed_sauth, WM_SETFONT, (WPARAM)H.f[HF_BODY], TRUE);
    if (H.ed_sdesc) SendMessageW(H.ed_sdesc, WM_SETFONT, (WPARAM)H.f[HF_BODY], TRUE);
    if (H.ed_wname) SendMessageW(H.ed_wname, WM_SETFONT, (WPARAM)H.f[HF_BODY], TRUE);
}

/* ------------------------------------------------------------------ Zeichnen (mit Ausschnitt) */
static void hfill(int x, int y, int w, int h, COLORREF c, int alpha, int rad)
{
    const int x0 = max(x, (int)H.clip.left), y0 = max(y, (int)H.clip.top);
    const int x1 = min(x + w, (int)H.clip.right), y1 = min(y + h, (int)H.clip.bottom);
    const int R = GetRValue(c), G = GetGValue(c), B = GetBValue(c);
    int xx, yy;
    if (!H.cv.px || x0 >= x1 || y0 >= y1) return;
    GdiFlush();
    for (yy = y0; yy < y1; yy++) {
        uint32_t *row = H.cv.px + (size_t)yy * (size_t)H.cv.w;
        const int iny = rad <= 0 || (yy >= y + rad && yy < y + h - rad);
        for (xx = x0; xx < x1; xx++) {
            int a;
            if (iny || (xx >= x + rad && xx < x + w - rad)) a = alpha * 256 / 255;
            else a = (int)(alpha * rr_cov((float)xx + .5f, (float)yy + .5f, (float)x, (float)y, (float)w, (float)h, (float)rad) * 256.f / 255.f);
            if (a > 0) px_blend(row + xx, R, G, B, a);
        }
    }
}

static void hring(int x, int y, int w, int h, COLORREF c, int alpha, int rad, int t)
{
    const int x0 = max(x, (int)H.clip.left), y0 = max(y, (int)H.clip.top);
    const int x1 = min(x + w, (int)H.clip.right), y1 = min(y + h, (int)H.clip.bottom);
    const int R = GetRValue(c), G = GetGValue(c), B = GetBValue(c);
    float ir = (float)(rad - t);
    int xx, yy;
    if (!H.cv.px || x0 >= x1 || y0 >= y1) return;
    if (ir < 0) ir = 0;
    GdiFlush();
    for (yy = y0; yy < y1; yy++) {
        uint32_t *row = H.cv.px + (size_t)yy * (size_t)H.cv.w;
        for (xx = x0; xx < x1; xx++) {
            float co, ci, cv;
            int a;
            if (xx >= x + rad + t && xx < x + w - rad - t && yy >= y + t + 1 && yy < y + h - t - 1) continue;
            if (yy >= y + rad + t && yy < y + h - rad - t && xx >= x + t + 1 && xx < x + w - t - 1) continue;
            co = rr_cov((float)xx + .5f, (float)yy + .5f, (float)x, (float)y, (float)w, (float)h, (float)rad);
            ci = rr_cov((float)xx + .5f, (float)yy + .5f, (float)(x + t), (float)(y + t), (float)(w - 2 * t), (float)(h - 2 * t), ir);
            cv = co - ci;
            if (cv <= 0) continue;
            a = (int)(alpha * cv * 256.f / 255.f);
            if (a > 0) px_blend(row + xx, R, G, B, a);
        }
    }
}

static void hline(int x, int y, int w, int h, COLORREF c)
{
    hfill(x, y, w, h, c, 255, 0);
}

static void hdash(int x, int y, int w, int h, COLORREF c) /* gestrichelter Rahmen (Werksfarbe) */
{
    const int d = S(4), g = S(3);
    int i;
    for (i = 0; i < w; i += d + g) {
        hline(x + i, y, min(d, w - i), 1, c);
        hline(x + i, y + h - 1, min(d, w - i), 1, c);
    }
    for (i = 0; i < h; i += d + g) {
        hline(x, y + i, 1, min(d, h - i), c);
        hline(x + w - 1, y + i, 1, min(d, h - i), c);
    }
}

static void htext(int f, const char *u8, int x, int y, int w, int h, COLORREF c, UINT fmt)
{
    HRGN rg;
    RECT r;
    wchar_t *wt;
    if (!H.cv.dc || !u8 || !*u8 || w <= 0 || h <= 0) return;
    if (x >= H.clip.right || y >= H.clip.bottom || x + w <= H.clip.left || y + h <= H.clip.top) return;
    wt = u8_wdup(u8);
    if (!wt) return;
    rg = CreateRectRgn(H.clip.left, H.clip.top, H.clip.right, H.clip.bottom);
    SelectClipRgn(H.cv.dc, rg);
    r.left = x, r.top = y, r.right = x + w, r.bottom = y + h;
    SelectObject(H.cv.dc, H.f[f]);
    SetBkMode(H.cv.dc, TRANSPARENT);
    SetTextColor(H.cv.dc, c);
    DrawTextW(H.cv.dc, wt, -1, &r, fmt | DT_NOPREFIX);
    SelectClipRgn(H.cv.dc, NULL);
    DeleteObject(rg);
    free(wt);
}

static void htext1(int f, const char *u8, int x, int y, int w, int h, COLORREF c) /* eine Zeile, Ellipse */
{
    htext(f, u8, x, y, w, h, c, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
}

static int htw(int f, const char *u8)
{
    SIZE sz = { 0, 0 };
    wchar_t *wt;
    HDC dc = H.cv.dc;
    if (!u8 || !*u8 || !dc) return 0;
    wt = u8_wdup(u8);
    if (!wt) return 0;
    SelectObject(dc, H.f[f]);
    GetTextExtentPoint32W(dc, wt, (int)wcslen(wt), &sz);
    free(wt);
    return sz.cx;
}

static int hth(int f, const char *u8, int w) /* Hoehe eines umbrochenen Textes */
{
    RECT r = { 0, 0, 0, 0 };
    wchar_t *wt;
    if (!u8 || !*u8 || !H.cv.dc) return 0;
    wt = u8_wdup(u8);
    if (!wt) return 0;
    r.right = w;
    SelectObject(H.cv.dc, H.f[f]);
    DrawTextW(H.cv.dc, wt, -1, &r, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
    free(wt);
    return r.bottom;
}

static int htextw(int f, const char *u8, int x, int y, int w, COLORREF c) /* umbrochen, Rueckgabe Hoehe */
{
    const int hh = hth(f, u8, w);
    htext(f, u8, x, y, w, hh + 2, c, DT_WORDBREAK);
    return hh;
}

static void set_clip(int x, int y, int w, int h)
{
    H.clip.left = max(0, x);
    H.clip.top = max(0, y);
    H.clip.right = min(H.cw, x + w);
    H.clip.bottom = min(H.ch, y + h);
}

static void clip_all(void)
{
    set_clip(0, 0, H.cw, H.ch);
}

/* ------------------------------------------------------------------ Treffer */
static const char *tip_dup(const char *s)
{
    size_t n;
    char *p;
    if (!s || !*s) return NULL;
    n = strlen(s) + 1;
    if (H.ntips + n > sizeof H.tips) return NULL;
    p = H.tips + H.ntips;
    memcpy(p, s, n);
    H.ntips += n;
    return p;
}

static int hit_add(int x, int y, int w, int h, int id, int arg, int en, const char *tip)
{
    hhit_t *t;
    RECT r;
    r.left = max(x, (int)H.clip.left);
    r.top = max(y, (int)H.clip.top);
    r.right = min(x + w, (int)H.clip.right);
    r.bottom = min(y + h, (int)H.clip.bottom);
    if (r.left >= r.right || r.top >= r.bottom || H.nhit >= HG_HITS) return -1;
    t = &H.hit[H.nhit];
    t->r = r;
    t->id = id;
    t->arg = arg;
    t->en = en;
    t->tip = tip_dup(tip);
    return H.nhit++;
}

static int hit_at(int x, int y)
{
    int i;
    for (i = H.nhit - 1; i >= 0; i--) {
        const RECT *r = &H.hit[i].r;
        if (x >= r->left && x < r->right && y >= r->top && y < r->bottom) return i;
    }
    return -1;
}

static int is_hot(int id, int arg)
{
    return H.hot_i >= 0 && H.hot_i < H.nhit && H.hit[H.hot_i].id == id && H.hit[H.hot_i].arg == arg;
}

/* ------------------------------------------------------------------ Bausteine */
enum { BS_NORMAL = 0, BS_PRIMARY, BS_LINK, BS_MINI, BS_DANGER }; /* BS_DANGER: rote Aktion (Entfernen), Nutzer 17.12. */

static int btn(int x, int y, int w, int h, const char *t, int id, int arg, int style, int en, const char *tip)
{
    const int hot = en && is_hot(id, arg);
    COLORREF tc = HC_TEXT;
    if (style == BS_LINK) {
        const int tw = htw(HF_SMALL, t);
        htext1(HF_SMALL, t, x, y, tw + 2, h, en ? (hot ? HC_SEL : HC_ACC2) : HC_DIM);
        hit_add(x, y, tw + 2, h, id, arg, en, tip);
        return tw + 2;
    }
    if (style == BS_PRIMARY && en) {
        hfill(x, y, w, h, hot ? HC_ACC2 : HC_ACC, 255, S(6));
        tc = RGB(0x1a, 0x12, 0x05);
    } else if (style == BS_DANGER && en) {
        hfill(x, y, w, h, hot ? RGB(0xd2, 0x4a, 0x40) : RGB(0xb0, 0x3a, 0x32), 255, S(6));
        tc = RGB(0xff, 0xff, 0xff);
    } else {
        /* gesperrt klar anders als bedienbar (17.12.): ohne Rahmen, flacher Grund, gedimmte Schrift */
        hfill(x, y, w, h, en ? HC_PANEL2 : HC_PANEL, 255, S(6));
        if (en) hring(x, y, w, h, hot ? RGB(0x5a, 0x64, 0x80) : RGB(0x3a, 0x42, 0x55), 255, S(6), 1);
        tc = en ? HC_TEXT : HC_DIM;
    }
    htext(style == BS_PRIMARY ? HF_SEMI : (style == BS_MINI ? HF_TINY : HF_SMALL), t, x + S(4), y, w - S(8), h, tc,
          DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);
    hit_add(x, y, w, h, id, arg, en, tip);
    return w;
}

static int btn_w(const char *t, int style)
{
    return htw(style == BS_PRIMARY ? HF_SEMI : style == BS_MINI ? HF_TINY : HF_SMALL, t) + S(24);
}

static void hcard(int x, int y, int w, int h)
{
    hfill(x, y, w, h, HC_PANEL, 255, S(8));
    hring(x, y, w, h, HC_LINE, 255, S(8), 1);
}

static void note(int x, int y, int w, int h, const char *t, int warn)
{
    hfill(x, y, w, h, warn ? RGB(0x2a, 0x24, 0x10) : RGB(0x1a, 0x22, 0x30), 255, S(7));
    hring(x, y, w, h, warn ? RGB(0x7a, 0x6a, 0x1f) : RGB(0x2b, 0x3a, 0x52), 255, S(7), 1);
    htext(HF_SMALL, t, x + S(10), y + S(7), w - S(20), h - S(10), warn ? RGB(0xee, 0xdd, 0x9a) : RGB(0xb9, 0xcb, 0xe4),
          DT_WORDBREAK);
}

static int note_h(const char *t, int w)
{
    return hth(HF_SMALL, t, w - S(20)) + S(16);
}

/* Kaestchen S(16): on 0 leer, 1 Haken, 2 teilweise (Strich; W927 Matrix-Zeile/-Spalte) */
static void cbox(int x, int by, int on, int en, int hot)
{
    const int b = S(16);
    hfill(x, by, b, b, on ? HC_ACC : HC_INPUT, en ? 255 : 120, S(4));
    hring(x, by, b, b, hot ? HC_SEL : HC_LINE, 255, S(4), 1);
    if (on == 2) {
        hfill(x + S(4), by + S(7), b - S(8), S(2), RGB(0x1a, 0x12, 0x05), 255, 0);
    } else if (on) {
        /* Haken aus zwei Strichen */
        int i;
        for (i = 0; i < S(3); i++) hfill(x + S(4) + i, by + S(8) + i, S(2), S(2), RGB(0x1a, 0x12, 0x05), 255, 0);
        for (i = 0; i < S(7); i++) hfill(x + S(7) + i, by + S(10) - i, S(2), S(2), RGB(0x1a, 0x12, 0x05), 255, 0);
    }
}

static int check(int x, int y, int w, const char *t, int on, int id, int arg, int en, int radio, COLORREF tc)
{
    const int b = S(16), h = S(26), hot = en && is_hot(id, arg);
    const int by = y + (h - b) / 2;
    if (radio) {
        hfill(x, by, b, b, on ? HC_ACC : HC_INPUT, en ? 255 : 120, b / 2);
        hring(x, by, b, b, hot ? HC_SEL : HC_LINE, 255, b / 2, 1);
        if (on) hfill(x + S(5), by + S(5), b - S(10), b - S(10), RGB(0x1a, 0x12, 0x05), 255, (b - S(10)) / 2);
    } else {
        cbox(x, by, on, en, hot);
    }
    htext1(HF_SMALL, t, x + b + S(8), y, w - b - S(8), h, en ? tc : HC_DIM);
    hit_add(x, y, w, h, id, arg, en, NULL);
    return h;
}

static int seg(int x, int y, int h, const char *const *txt, int n, int sel, int id, int en)
{
    int i, cx = x, tot = 0;
    for (i = 0; i < n; i++) tot += htw(HF_SMALL, txt[i]) + S(24);
    hfill(x, y, tot, h, HC_INPUT, 255, S(7));
    for (i = 0; i < n; i++) {
        const int w = htw(HF_SMALL, txt[i]) + S(24), hot = is_hot(id, i);
        if (i == sel) {
            hfill(cx, y, w, h, HC_PANEL2, 255, 0);
            hline(cx, y + h - S(2), w, S(2), HC_ACC);
        } else if (hot) {
            hfill(cx, y, w, h, HC_HOVER, 255, 0);
        }
        htext(HF_SMALL, txt[i], cx, y, w, h, i == sel ? HC_TEXT : HC_MUTED, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        hit_add(cx, y, w, h, id, i, en, NULL);
        cx += w;
    }
    hring(x, y, tot, h, HC_LINE, 255, S(7), 1);
    return tot;
}

static const char *origin_key(int o)
{
    static const char *const k[HG_O_N] = { "gui.hg_o_factory", "gui.hg_o_own", "gui.hg_o_game", "gui.hg_o_made",
                                           "gui.hg_o_file",    "gui.hg_o_mod", "gui.hg_o_incl" };
    return k[o >= 0 && o < HG_O_N ? o : 1];
}

static int src_to_o(int src)
{
    return src == HG_SRC_GAME ? HG_O_GAME : src == HG_SRC_MADE ? HG_O_MADE : src == HG_SRC_FILE ? HG_O_FILE
                                                                    : src == HG_SRC_MOD ? HG_O_MOD : HG_O_INCL;
}

static int badge(int x, int y, int o, const char *txt, int maxw)
{
    const char *t = txt && *txt ? txt : LT(origin_key(o));
    int w = htw(HF_BADGE, t) + S(18), h = S(20);
    if (o < 0 || o >= HG_O_N) o = HG_O_OWN;
    if (maxw > 0 && w > maxw) w = maxw;
    hfill(x, y, w, h, kBadge[o][2], 255, h / 2);
    hring(x, y, w, h, kBadge[o][1], 255, h / 2, 1);
    htext(HF_BADGE, t, x + S(9), y, w - S(18), h, kBadge[o][0], DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    return w;
}

static void hdot(int x, int y, COLORREF c, COLORREF ring)
{
    const int d = S(10);
    hfill(x - S(2), y - S(2), d + S(4), d + S(4), ring, 255, (d + S(4)) / 2);
    hfill(x, y, d, d, c, 255, d / 2);
}

/* Farbe eines Teils, wie das Farbfeld in EDIT VT COLOR (W897 2b: im Spielbild gemessen, Formel ohne Faktor) */
static COLORREF part_rgb(const float hls[3])
{
    uint8_t c[3];
    lcs_rgb(hls[0], hls[1], hls[2], 0, c);
    hg_look_rgb(s_look, hls[1], c); /* 2c: Model look / Menu colors */
    return RGB(c[0], c[1], c[2]);
}

/* 11 Teile eines Patterns (Rohbytes) bzw. Schema-Werte (Werksteile aus der Tabelle fuer vt/p) -> Farben; nur die
 * Teile, die der VT hat (vt < 0 oder ohne Tabelle: alle). Rueckgabe Zahl. */
static int pat_colors(const uint8_t *raw, const lcs_pat *lp, int vt, int p, COLORREF out[HG_NPART], int idx[HG_NPART])
{
    int k, n = 0;
    for (k = 0; k < HG_NPART; k++) {
        float f[3];
        if (vt >= 0 && H.rom.ok && !H.rom.parts[vt][k]) continue;
        if (raw) {
            memcpy(f, raw + k * 12, 12);
        } else if (lp->p[k].fac) {
            if (!H.rom.ok) {
                out[n] = RGB(0x50, 0x55, 0x60);
                idx[n++] = k;
                continue;
            }
            memcpy(f, H.rom.fac[vt >= 0 ? vt : 0][p] + k * 12, 12);
        } else {
            f[0] = lcs_n2f(lp->p[k].h), f[1] = lcs_n2f(lp->p[k].l), f[2] = lcs_n2f(lp->p[k].s);
        }
        out[n] = part_rgb(f);
        idx[n++] = k;
    }
    return n;
}

/* Farbfeld: Streifen je Teil; fac = Werksfarbe (blass, gestrichelt), o = Herkunftspunkt (< 0 keiner), sel = Auswahl */
static void swatch(int x, int y, int w, int h, const uint8_t *raw, const lcs_pat *lp, int vt, int p, int fac, int o, int sel)
{
    COLORREF c[HG_NPART];
    int idx[HG_NPART], n = pat_colors(raw, lp, vt, p, c, idx), i, cx = x;
    if (n <= 0) {
        hfill(x, y, w, h, HC_INPUT, 255, S(4));
        return;
    }
    for (i = 0; i < n; i++) {
        const int sw = (w * (i + 1)) / n - (cx - x);
        hfill(cx, y, sw, h, c[i], fac ? 140 : 255, 0);
        cx += sw;
    }
    if (fac) hdash(x, y, w, h, RGB(0x8a, 0x93, 0xa3));
    else hring(x, y, w, h, RGB(0, 0, 0), 100, S(3), 1);
    if (sel) hring(x - S(3), y - S(3), w + S(6), h + S(6), HC_SEL, 255, S(5), S(2));
    if (o >= HG_O_GAME || o == HG_O_OWN) hdot(x + w - S(6), y - S(4), kDot[o], HC_PANEL);
}

static void tip_pattern(char *t, size_t cap, const uint8_t *raw, const char *head)
{
    size_t o = (size_t)_snprintf_s(t, cap, _TRUNCATE, "%s", head);
    int k;
    for (k = 0; k < HG_NPART && raw && o < cap; k++) {
        float f[3];
        memcpy(f, raw + k * 12, 12);
        o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "\n%s  H %d  L %d  S %d", lcs_part_name(k), lcs_f2n(f[0]),
                                 lcs_f2n(f[1]), lcs_f2n(f[2]));
    }
}

static void tip_lcs(char *t, size_t cap, const lcs_pat *lp, const char *head)
{
    size_t o = (size_t)_snprintf_s(t, cap, _TRUNCATE, "%s", head);
    int k;
    for (k = 0; k < HG_NPART && o < cap; k++) {
        if (lp->p[k].fac)
            o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "\n%s  %s", lcs_part_name(k), LT("gui.hg_factory_l"));
        else
            o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "\n%s  H %u  L %u  S %u", lcs_part_name(k), lp->p[k].h,
                                     lp->p[k].l, lp->p[k].s);
    }
}

/* Auswahlfeld (oeffnet die Liste) */
static void dropdown(int x, int y, int w, int h, const char *t, int id, int arg, int en)
{
    const int hot = en && is_hot(id, arg);
    hfill(x, y, w, h, HC_INPUT, 255, S(6));
    hring(x, y, w, h, hot ? RGB(0x47, 0x50, 0x6a) : HC_LINE, 255, S(6), 1);
    htext1(HF_SMALL, t, x + S(10), y, w - S(34), h, en ? HC_TEXT : HC_DIM);
    /* Pfeil */
    {
        int i;
        const int ax = x + w - S(20), ay = y + h / 2 - S(2);
        for (i = 0; i < S(5); i++) hfill(ax + i, ay + i, S(10) - 2 * i, 1, en ? HC_MUTED : HC_DIM, 255, 0);
    }
    hit_add(x, y, w, h, id, arg, en, NULL);
}

/* Textfeld: Rahmen + Text im Bild (Bilder), im Fenster liegt das EDIT-Fenster darauf */
static void editbox(int x, int y, int w, int h, const char *txt, const char *ph, HWND e, RECT *er, int *on, int multi)
{
    hfill(x, y, w, h, HC_INPUT, 255, S(6));
    hring(x, y, w, h, HC_LINE, 255, S(6), 1);
    if (txt && txt[0]) htext(HF_BODY, txt, x + S(10), y + S(6), w - S(20), h - S(10), HC_TEXT, multi ? DT_WORDBREAK : DT_SINGLELINE | DT_END_ELLIPSIS);
    else if (ph) htext(HF_BODY, ph, x + S(10), y + S(6), w - S(20), h - S(10), HC_DIM, DT_SINGLELINE | DT_END_ELLIPSIS);
    if (e) {
        er->left = x + S(8);
        er->top = y + S(5);
        er->right = x + w - S(8);
        er->bottom = y + h - S(4);
        *on = 1;
    }
}

/* Scrollbereich: Inhalt ab content_y (ungescrollt), Rueckgabe Verschiebung */
static int scroll_begin(int sr, int x, int y, int w, int h)
{
    RECT r = { x, y, x + w, y + h };
    H.sr[sr] = r;
    H.sr_prev[sr] = H.clip;
    if (H.so[sr] < 0) H.so[sr] = 0;
    IntersectRect(&H.clip, &H.sr_prev[sr], &r); /* in einem anderen Bereich: nur dessen sichtbarer Teil */
    return H.so[sr];
}

static void scroll_end(int sr, int content_h)
{
    const RECT r = H.sr[sr];
    const int vh = r.bottom - r.top;
    H.sh[sr] = content_h;
    if (H.so[sr] > max(0, content_h - vh)) H.so[sr] = max(0, content_h - vh);
    H.clip = H.sr_prev[sr];
    if (content_h > vh && vh > S(20)) {
        const int th = max(S(24), vh * vh / content_h), ty = r.top + (int)((long long)(vh - th) * H.so[sr] / max(1, content_h - vh));
        hfill(r.right - S(6), r.top, S(4), vh, HC_LINE2, 255, S(2));
        hfill(r.right - S(6), ty, S(4), th, RGB(0x47, 0x50, 0x6a), 255, S(2));
        hit_add(r.right - S(10), r.top, S(10), vh, HX_SCROLLBAR, sr, 1, NULL);
    }
}

/* ------------------------------------------------------------------ Daten */
static int hg_running(void)
{
    return g_hg_test_running >= 0 ? g_hg_test_running : wpl_is_running();
}

static void hg_status(const char *t, int kind)
{
    strcpy_s(H.status, sizeof H.status, t);
    H.stk = kind;
}

static void rom_path(wchar_t *out, size_t cap)
{
    char d[1200];
    loctab_data_dir(d, sizeof d);
    strcat_s(d, sizeof d, "\\hangar\\vt_factory.bin");
    u8_to_w(d, out, (int)cap);
}

/* Werkstabelle: aus dem eingestellten LoC-Abbild des Nutzers (default.xbe), sonst die lokale Kopie */
static void rom_load(void)
{
    wchar_t p[1200];
    memset(&H.rom, 0, sizeof H.rom);
    H.rom_src = 0;
    if (g_hg_test_rom[0]) {
        if (hg_rom_load(g_hg_test_rom, &H.rom) == 0) H.rom_src = 3;
        return;
    }
    rom_path(p, 1200);
    if (g_loc.loc_image[0]) {
        uint8_t *xb = NULL;
        size_t xn = 0;
        if (lgame_xbe_bytes(g_loc.loc_image, &xb, &xn) == 0) {
            lgame_img_t r;
            memset(&r, 0, sizeof r);
            lgame_check_xbe(xb, xn, &r);
            if (r.kind == LGAME_IMG_LOC && !r.ver_unknown && hg_rom_from_xbe(xb, xn, &H.rom) == 0) {
                char d[1200];
                H.rom_src = 1;
                loctab_data_dir(d, sizeof d);
                strcat_s(d, sizeof d, "\\hangar");
                lcfg_mkdir_p(d);
                hg_rom_save(p, &H.rom);
            }
            free(xb);
        }
    }
    if (!H.rom.ok && hg_rom_load(p, &H.rom) == 0) H.rom_src = 2;
}

static void hg_hdd(wchar_t *out, size_t cap)
{
    wpl_hdd(out, cap);
}

static void cur_tag(char tag[16])
{
    wchar_t hdd[1200];
    tag[0] = 0;
    if (g_hg_test_tag[0]) {
        if (strcmp(g_hg_test_tag, "-") != 0) strcpy_s(tag, 16, g_hg_test_tag);
        return;
    }
    if (!g_acc_loaded || !g_acc.have) return;
    hg_hdd(hdd, 1200);
    hg_live_tag(hdd, g_acc.account, tag);
}

static int item_find(const char *ref)
{
    int i;
    for (i = 0; ref && ref[0] && i < H.ni; i++)
        if (!strcmp(H.it[i].ref, ref)) return i;
    return -1;
}

/* ---- W897 2b: Farben fuer neue Piloten - Schluessel loc_wpreset_colors / loc_wpreset_colors_file in user_loc.cfg
 * (fehlt die Datei noch, vorgemerkt und beim Speichern der LoC-Einstellungen nachgetragen, wie loc_wpreset) ---- */
static int s_ncol_pend;
static char s_ncol_pend_on[4], s_ncol_pend_file[1200];

static void ncol_path(wchar_t *out, size_t cap)
{
    wpx_dir(out, cap);
    wcscat_s(out, cap, L"\\newpilots_colors.txt");
}

static void ncol_key(const char *key, char *out, size_t cap)
{
    char lp[1200];
    out[0] = 0;
    if (s_ncol_pend) {
        strcpy_s(out, cap, !strcmp(key, "loc_wpreset_colors") ? s_ncol_pend_on : s_ncol_pend_file);
        return;
    }
    game_cfg_path(LGAME_LOC, lp, sizeof lp);
    cfg_read_key(lp, key, out, cap);
}

static int ncol_set(int on, const char *file)
{
    int r1, r2;
    strcpy_s(s_ncol_pend_on, sizeof s_ncol_pend_on, on ? "1" : "0");
    strcpy_s(s_ncol_pend_file, sizeof s_ncol_pend_file, file ? file : "");
    r1 = loc_cfg_setkey("loc_wpreset_colors", s_ncol_pend_on);
    r2 = loc_cfg_setkey("loc_wpreset_colors_file", s_ncol_pend_file);
    s_ncol_pend = r1 == 2 || r2 == 2;
    return (r1 < 0 || r1 == 1 || r2 < 0 || r2 == 1) ? -1 : 0;
}

/* nach dem Speichern der LoC-Einstellungen: vorgemerkte Werte nachtragen (wpl_flush) */
void hangar_cfg_flush(void)
{
    if (s_ncol_pend) {
        char on[4], f[1200];
        strcpy_s(on, sizeof on, s_ncol_pend_on);
        strcpy_s(f, sizeof f, s_ncol_pend_file);
        ncol_set(on[0] == '1', f);
    }
}

static void ncol_state(void)
{
    static lcr_entry e[LCR_MAXE];
    char v[8], f[1200];
    wchar_t w[1200];
    ncol_key("loc_wpreset_colors", v, sizeof v);
    ncol_key("loc_wpreset_colors_file", f, sizeof f);
    H.ncol_on = v[0] == '1';
    H.ncol_n = 0;
    H.ncol_name[0] = 0;
    if (f[0]) u8_to_w(f, w, 1200);
    else ncol_path(w, 1200);
    if (H.ncol_on) H.ncol_n = max(0, hg_lcr_load(w, e, LCR_MAXE, H.ncol_name, sizeof H.ncol_name));
}

/* Pilot nach Dateipfad (rel) im aktuellen Kontext, -1 = nicht (mehr) da */
static int pilot_by_rel(const wchar_t *rel)
{
    int i;
    for (i = 0; rel && rel[0] && i < H.ctx.np; i++)
        if (!_wcsicmp(H.ctx.p[i].rel, rel)) return i;
    return -1;
}

/* aktueller Pilot mit Daten oder NULL (nie p[-1]) */
static const hg_pilot_t *pil_cur(void)
{
    return H.pilot >= 0 && H.pilot < H.ctx.np && H.ctx.p[H.pilot].d ? &H.ctx.p[H.pilot] : NULL;
}

/* Ablage der Sammlung (Library) und alte Community-Tabelle als "Included" (nur ohne mitgelieferten Mod, W895).
 * root[rcap] ("" = keine Ablage), incl[1200] (L"" = keine Tabelle). Eine Stelle fuer Hangar und Frage (R1). */
static void coll_paths(char *root, size_t rcap, wchar_t *incl)
{
    char b8[1300], bid[40];
    root[0] = 0;
    if (mlib_root(root, rcap) != 0) root[0] = 0;
    wpl_default_path(incl, 1200);
    if (GetFileAttributesW(incl) == INVALID_FILE_ATTRIBUTES) incl[0] = 0;
    /* W895: mitgelieferter Mod in der Library -> er ist "Included" (keine zweite Quelle aus der Tabelle) */
    if (mlib_bundled_vt(b8, sizeof b8, bid, sizeof bid, NULL, 0) && bid[0]) incl[0] = 0;
}

static void hg_reload(int coll)
{
    /* R1 MUSS 2: Neulesen kann Piloten- und Sammlungsindizes verschieben (WM_TIMER/WM_ACTIVATE/hg_open), auch bei
     * offenem Dialog. Piloten ueber rel, Eintraege ueber ref merken und danach neu zuordnen; was verschwunden ist,
     * schliesst den Dialog mit Meldung - geschrieben wird dann nichts. */
    static wchar_t prel[HG_MAXP][160];
    wchar_t hdd[1200], selrel[160] = L"";
    char apref[HG_REF] = "", dtref[HG_REF] = "";
    int pil_old[HG_MAXP], nold = H.ctx_ok ? H.ctx.np : 0, i, gone = 0, had_pilot = H.pilot >= 0 && H.pilot < nold;
    memset(prel, 0, sizeof prel);
    for (i = 0; i < nold && i < HG_MAXP; i++) wcscpy_s(prel[i], 160, H.ctx.p[i].rel);
    if (had_pilot) wcscpy_s(selrel, 160, prel[H.pilot]);
    memcpy(pil_old, H.ap.pil, sizeof pil_old);
    if (H.it && H.ap.item >= 0 && H.ap.item < H.ni) strcpy_s(apref, sizeof apref, H.it[H.ap.item].ref);
    if (H.it && H.dt.item >= 0 && H.dt.item < H.ni) strcpy_s(dtref, sizeof dtref, H.it[H.dt.item].ref);
    ncol_state();
    if (H.ctx_ok) hg_ctx_free(&H.ctx);
    hg_hdd(hdd, 1200);
    cur_tag(H.tag);
    H.ctx_ok = hg_ctx_load(&H.ctx, hdd, H.tag, &H.rom) == 0;
    if (had_pilot) {
        H.pilot = pilot_by_rel(selrel);
        if (H.pilot < 0) gone |= H.dlg == DLG_RESET || (H.dlg == DLG_DETAILS && H.dt.mode != DT_RENAME && H.dt.mode != DT_PAINT_COL &&
                                                        H.dt.mode != DT_PAINT_LIV && H.dt.mode != DT_WSHOP);
        if (H.pilot < 0 && H.dlg == DLG_NONE) H.pilot = H.ctx.np > 0 ? 0 : -1;
    } else if (H.pilot >= H.ctx.np) {
        H.pilot = H.ctx.np > 0 ? 0 : -1;
    }
    memset(H.ap.pil, 0, sizeof H.ap.pil);
    for (i = 0; i < nold && i < HG_MAXP; i++) {
        int j;
        if (!pil_old[i]) continue;
        j = pilot_by_rel(prel[i]);
        if (j >= 0 && j < HG_MAXP) H.ap.pil[j] = 1;
        else gone |= H.dlg == DLG_APPLY;
    }
    if (coll) {
        if (!H.it) H.it = (hg_item_t *)calloc(HG_MAXI, sizeof *H.it);
        coll_paths(H.root, sizeof H.root, H.incl);
        H.ni = H.it ? hg_coll_scan(H.root, H.incl, H.it, HG_MAXI) : 0;
        if (apref[0]) {
            H.ap.item = item_find(apref);
            gone |= H.ap.item < 0 && H.dlg == DLG_APPLY;
        }
        if (dtref[0]) {
            H.dt.item = item_find(dtref);
            gone |= H.dt.item < 0 && H.dlg == DLG_DETAILS && H.dt.mode == DT_RENAME;
        }
    }
    if (gone) {
        H.dlg = DLG_NONE;
        H.dd_open = 0;
        if (H.pilot < 0 && H.ctx.np > 0) H.pilot = 0;
        hg_status(LT("gui.hg_gone"), 2);
    }
    H.has_last = hg_hist(hdd, &H.last, 1) > 0;
    H.ro = hg_running();
    pe_sync(); /* W925: Shops im Modus "Edit pilot" ohne eigene Aenderungen zeigen den neuen Spielstand */
}

static const char *mode_key(int m)
{
    return m == HG_MODE_CAMP ? "gui.hg_mode_camp" : m == HG_MODE_FREE ? "gui.hg_mode_free" : "gui.hg_mode_link";
}

/* W925: "Name · Campaign" (Auswahl im Modus Edit pilot) */
static void pilot_label(int pi, char *out, size_t cap)
{
    if (pi < 0 || pi >= H.ctx.np) {
        out[0] = 0;
        return;
    }
    _snprintf_s(out, cap, _TRUNCATE, "%s \xC2\xB7 %s", H.ctx.p[pi].name, LT(mode_key(H.ctx.p[pi].mode)));
}

/* W925: Pilot fuer "Edit pilot" ohne ausdrueckliche Wahl - der in Pilots gewaehlte, sonst der erste lesbare; -1 = keiner */
static int pe_default_pilot(void)
{
    int i;
    if (H.pilot >= 0 && H.pilot < H.ctx.np && H.ctx.p[H.pilot].d) return H.pilot;
    for (i = 0; i < H.ctx.np; i++)
        if (H.ctx.p[i].d) return i;
    return -1;
}

static int vt_list(int *out) /* die 31 VTs mit Farben/Waffensaetzen in Spielreihenfolge */
{
    int v, n = 0;
    for (v = 0; v < 32; v++)
        if (lcs_vt_ok(v)) out[n++] = v;
    return n;
}

static int changed_patterns(int pi)
{
    int v, p, n = 0;
    const hg_pilot_t *pl = &H.ctx.p[pi];
    if (!pl->d || !H.rom.ok) return -1;
    for (v = 0; v < 32; v++)
        if (lcs_vt_ok(v))
            for (p = 0; p < HG_NPAT; p++) n += !hg_pat_factory(&H.rom, pl->d, v, p);
    return n;
}

static void ws_line(const lwp_entry *e, int ok, char *out, size_t cap, int sub)
{
    size_t o = 0;
    int s, any = 0;
    out[0] = 0;
    if (!ok) {
        strcpy_s(out, cap, LT("gui.hg_ws_invalid"));
        return;
    }
    o = (size_t)_snprintf_s(out, cap, _TRUNCATE, "%s ", LT(sub ? "gui.hg_ws_sub" : "gui.hg_ws_main"));
    for (s = sub ? 3 : 0; s < (sub ? 6 : 3) && o < cap; s++) {
        const char *n = lwj_weapon_name(sub, e->w[s]);
        if (!n) continue;
        o += (size_t)_snprintf_s(out + o, cap - o, _TRUNCATE, "%s%s", any ? ", " : "", n);
        any = 1;
    }
    if (!any && o < cap) _snprintf_s(out + o, cap - o, _TRUNCATE, "-");
    if (sub && o < cap) {
        o = strlen(out);
        _snprintf_s(out + o, cap - o, _TRUNCATE, " \xC2\xB7 %s", LT(e->tank == 0 ? "gui.hg_tank1" : e->tank == 1 ? "gui.hg_tank2" : "gui.hg_tank0"));
    }
}

/* Chip-Text der Waffensaetze eines VT */
static int ws_chip(int pi, int vt, char *t, size_t cap)
{
    const hg_orig_t *rec;
    const int o = hg_cell_origin(&H.ctx, pi, vt, HG_SLOT_WS, &rec);
    if (rec) strcpy_s(t, cap, rec->label);
    else strcpy_s(t, cap, LT(origin_key(o)));
    return o;
}

/* ------------------------------------------------------------------ Kopf, Navigation, Fuss */
static int layout_cols(int *c1, int *c3) /* Spaltenbreiten je Fensterbreite (logisch), wie der Dummy */
{
    const int lw = MulDiv(H.cw, 96, H.dpi);
    if (lw >= 1700) *c1 = 270, *c3 = 480;
    else if (lw >= 1400) *c1 = 230, *c3 = 400;
    else *c1 = 210, *c3 = 360;
    *c1 = S(*c1);
    *c3 = S(*c3);
    return 0;
}

static void draw_header(void)
{
    const int h = S(52);
    char t[200];
    int bw;
    hfill(0, 0, H.cw, h, HC_TITLE, 255, 0);
    hline(0, h - 1, H.cw, 1, HC_LINE);
    htext1(HF_TITLE, "HANGAR", S(18), 0, S(120), h, HC_TEXT);
    _snprintf_s(t, sizeof t, _TRUNCATE, "%s", LT("gui.hg_sub"));
    htext1(HF_TINY, t, S(18) + htw(HF_TITLE, "HANGAR") + S(12), 0, H.cw / 2, h, HC_MUTED);
    bw = btn_w(LT("gui.hg_help"), BS_NORMAL);
    btn(H.cw - S(18) - bw, S(11), bw, S(30), LT("gui.hg_help"), HX_HELP, 0, BS_NORMAL, 1, NULL);
}

static int draw_banner(int y)
{
    const int h = S(34);
    if (!H.ro) return 0;
    hfill(0, y, H.cw, h, RGB(0x2a, 0x24, 0x10), 255, 0);
    hline(0, y + h - 1, H.cw, 1, RGB(0x7a, 0x6a, 0x1f));
    htext1(HF_SMALL, LT("gui.hg_ro"), S(18), y, H.cw - S(36), h, RGB(0xee, 0xdd, 0x9a));
    return h;
}

static void draw_nav(int y, int h)
{
    static const char *const kTab[TAB_N] = { "gui.hg_tab_pilots", "gui.hg_tab_coll", "gui.hg_tab_paint", "gui.hg_tab_weapon",
                                             "gui.hg_tab_share", "gui.hg_tab_insig" };
    static const char *const kHint[TAB_N] = { "gui.hg_hint_pilots", "gui.hg_hint_coll", "gui.hg_hint_paint",
                                              "gui.hg_hint_weapon", "gui.hg_hint_share", "gui.hg_hint_insig" };
    /* W928: Insignia als Werkstatt neben den Shops (selbst gestalten), Share packs bleibt der letzte Schritt (teilen) */
    static const int kOrder[TAB_N] = { TAB_PILOTS, TAB_COLL, TAB_PAINT, TAB_WEAPON, TAB_INSIG, TAB_SHARE };
    const int w = S(210);
    int k, yy = y + S(12);
    hfill(0, y, w, h, HC_NAV, 255, 0);
    hline(w - 1, y, 1, h, HC_LINE);
    for (k = 0; k < TAB_N; k++) {
        const int i = kOrder[k], on = H.tab == i, hot = is_hot(HX_NAV, i);
        if (on || hot) hfill(S(8), yy, w - S(16), S(40), on ? HC_PANEL2 : HC_HOVER, 255, S(6));
        if (on) hfill(S(8), yy, S(3), S(40), HC_ACC, 255, 0);
        htext1(HF_BODY, LT(kTab[i]), S(20), yy, w - S(36), S(40), on ? HC_TEXT : HC_MUTED);
        hit_add(S(8), yy, w - S(16), S(40), HX_NAV, i, 1, NULL);
        yy += S(42);
    }
    htext(HF_TINY, LT(kHint[H.tab]), S(20), yy + S(10), w - S(36), h - (yy - y) - S(20), HC_DIM, DT_WORDBREAK);
}

static void draw_footer(void)
{
    const int h = S(46), y = H.ch - h;
    char t[400];
    int bw;
    hfill(0, y, H.cw, h, HC_TITLE, 255, 0);
    hline(0, y, H.cw, 1, HC_LINE);
    bw = btn_w(LT("gui.hg_undo"), BS_NORMAL);
    if (H.has_last) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_undo_tip"), H.last.label[0] ? H.last.label : LT("gui.hg_step_lwpl"),
                    H.last.when);
    } else {
        strcpy_s(t, sizeof t, LT("gui.hg_undo_none"));
    }
    htext1(HF_SMALL, H.status[0] ? H.status : LT("gui.hg_status0"), S(18), y, H.cw - S(36) - bw - S(12), h,
           H.stk == 2 ? HC_ERR : H.stk == 1 ? HC_OK : H.stk == 3 ? HC_WARN : HC_OK);
    btn(H.cw - S(18) - bw, y + S(8), bw, S(30), LT("gui.hg_undo"), HX_UNDO, 0, BS_NORMAL, H.has_last && !H.ro, t);
}

/* ------------------------------------------------------------------ Pilots */
static void det_pattern_block(int x, int y, int w, int *yo);

/* 2c: Farbanzeige Model look / Menu colors; W922: nur auf Seiten mit Farbfeldern, rechts in der Seite (x+w = rechter Rand).
 * Rueckgabe Breite */
static int look_switch(int xr, int y, int h)
{
    static const char *seg_t[2];
    int tot, lw;
    seg_t[0] = LT("gui.hg_look_model");
    seg_t[1] = LT("gui.hg_look_menu");
    tot = htw(HF_SMALL, seg_t[0]) + htw(HF_SMALL, seg_t[1]) + S(48);
    lw = htw(HF_TINY, LT("gui.hg_look"));
    seg(xr - tot, y, h, seg_t, 2, s_look == HG_LOOK_MENU, HX_LOOK, 1);
    htext(HF_TINY, LT("gui.hg_look"), xr - tot - S(8) - lw, y, lw, h, HC_MUTED, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    hit_add(xr - tot - S(8) - lw, y, lw, h, HX_TIP, 0, 1, LT("gui.hg_look_tip"));
    return tot + S(16) + lw;
}

/* Schalter in einer Dialog-Fusszeile neben "Cancel" (Farbwahl, Apply mit Farben) */
static void look_foot(int x, int y, int h)
{
    const int cw = btn_w(LT("gui.btn_cancel"), BS_NORMAL), xl = x + S(18) + cw + S(24);
    const int tot = htw(HF_SMALL, LT("gui.hg_look_model")) + htw(HF_SMALL, LT("gui.hg_look_menu")) + S(48);
    look_switch(xl + htw(HF_TINY, LT("gui.hg_look")) + S(8) + tot, y + h - S(46) + S(2), S(30));
}

/* Titel + Einleitung einer Seite; look = 1: Farbanzeige-Schalter rechts neben dem Titel */
static int view_title(int x, int y, int w, const char *title, const char *lead, int look)
{
    int h, lw = 0;
    if (look) lw = look_switch(x + w, y - S(2), S(30)) + S(16);
    htext1(HF_H2, title, x, y, w - lw, S(28), HC_TEXT);
    h = htextw(HF_SMALL, lead, x, y + S(30), w, HC_MUTED);
    return S(30) + h + S(14);
}

static void pilots_list(int x, int y, int w, int h)
{
    int i, yy, off, cy;
    char t[200];
    hcard(x, y, w, h);
    htext1(HF_H3, LT("gui.hg_your_pilots"), x + S(12), y + S(8), w - S(24), S(24), HC_TEXT);
    off = scroll_begin(SR_PLIST, x + S(4), y + S(38), w - S(8), h - S(42));
    cy = y + S(38) - off;
    yy = cy;
    if (H.ctx.np == 0) {
        yy += htextw(HF_SMALL, LT(H.tag[0] ? "gui.hg_no_pilots" : "gui.hg_no_pilots_link"), x + S(12), yy, w - S(24), HC_MUTED) + S(10);
    }
    for (i = 0; i < H.ctx.np; i++) {
        const hg_pilot_t *p = &H.ctx.p[i];
        const int on = H.pilot == i, hot = is_hot(HX_PILOT, i), rh = S(52);
        const int ch = changed_patterns(i);
        if (on || hot) hfill(x + S(6), yy, w - S(12), rh, HC_PANEL2, 255, S(6));
        if (on) {
            hring(x + S(6), yy, w - S(12), rh, RGB(0x3b, 0x43, 0x56), 255, S(6), 1);
            hfill(x + S(6), yy, S(3), rh, HC_ACC, 255, 0);
        }
        htext1(HF_SEMI, p->name, x + S(16), yy + S(6), w / 2, S(20), HC_TEXT);
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s", LT(mode_key(p->mode)));
        htext1(HF_TINY, t, x + S(16), yy + S(26), w / 2, S(18), HC_MUTED);
        if (p->foreign) strcpy_s(t, sizeof t, LT("gui.hg_foreign"));
        else if (ch < 0) strcpy_s(t, sizeof t, LT("gui.hg_nofac_short"));
        else _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_changed_n"), ch);
        htext(HF_TINY, t, x + w / 2, yy + S(6), w / 2 - S(16), rh - S(10), HC_MUTED, DT_RIGHT | DT_WORDBREAK);
        hit_add(x + S(6), yy, w - S(12), rh, HX_PILOT, i, 1, NULL);
        yy += rh + S(2);
    }
    /* Neue Piloten */
    yy += S(6);
    hline(x + S(10), yy, w - S(20), 1, HC_LINE);
    yy += S(6);
    {
        const int on = H.pilot == -1, hot = is_hot(HX_PILOT, -1), rh = S(48);
        if (on || hot) hfill(x + S(6), yy, w - S(12), rh, HC_PANEL2, 255, S(6));
        if (on) hfill(x + S(6), yy, S(3), rh, HC_ACC, 255, 0);
        htext1(HF_SEMI, LT("gui.hg_newp"), x + S(16), yy + S(4), w - S(32), S(20), HC_ACC2);
        htext1(HF_TINY, LT("gui.hg_newp_sub"), x + S(16), yy + S(24), w - S(32), S(18), HC_MUTED);
        hit_add(x + S(6), yy, w - S(12), rh, HX_PILOT, -1, 1, NULL);
        yy += rh + S(10);
    }
    /* Legende */
    {
        int lx = x + S(12);
        lx += badge(lx, yy, HG_O_FACTORY, NULL, 0) + S(6);
        htext1(HF_TINY, LT("gui.hg_leg_unchanged"), lx, yy, w - (lx - x) - S(12), S(20), HC_MUTED);
        yy += S(26);
        lx = x + S(12);
        lx += badge(lx, yy, HG_O_OWN, NULL, 0) + S(6);
        yy += htextw(HF_TINY, LT("gui.hg_leg_own"), lx, yy + S(2), w - (lx - x) - S(12), HC_MUTED) + S(10);
    }
    scroll_end(SR_PLIST, yy - cy);
}

/* Legende ueber der Tabelle; bricht in eine zweite Zeile um, wenn die Karte schmal ist. Rueckgabe Hoehe. */
static int legend_row(int x, int y, int w)
{
    static const int kO[6] = { HG_O_OWN, HG_O_MOD, HG_O_GAME, HG_O_MADE, HG_O_FILE, HG_O_INCL };
    static const char *const kK[6] = { "gui.hg_leg_d_own", "gui.hg_leg_d_mod", "gui.hg_leg_d_game", "gui.hg_leg_d_made",
                                       "gui.hg_leg_d_file", "gui.hg_leg_d_incl" };
    const int lh = S(20);
    int lx = x, ly = y, i, iw;
    hdash(lx, ly + S(4), S(22), S(12), RGB(0x8a, 0x93, 0xa3));
    lx += S(28);
    iw = htw(HF_TINY, LT("gui.hg_leg_d_factory"));
    htext1(HF_TINY, LT("gui.hg_leg_d_factory"), lx, ly, iw + S(4), lh, HC_MUTED);
    lx += iw + S(12);
    for (i = 0; i <= 6; i++) {
        const char *t = LT(i < 6 ? kK[i] : "gui.hg_leg_sel");
        const int tw = htw(HF_TINY, t);
        iw = (i < 6 ? S(16) : S(34)) + tw;
        if (lx + iw > x + w) {
            lx = x;
            ly += lh;
        }
        if (i < 6) {
            hdot(lx + S(2), ly + S(5), kDot[kO[i]], HC_PANEL);
            htext1(HF_TINY, t, lx + S(16), ly, tw + S(4), lh, HC_MUTED);
        } else {
            hfill(lx + S(2), ly + S(4), S(22), S(12), RGB(0x44, 0x44, 0x44), 255, S(2));
            hring(lx, ly + S(2), S(26), S(16), HC_SEL, 255, S(3), S(2));
            htext1(HF_TINY, t, lx + S(34), ly, tw + S(4), lh, HC_MUTED);
        }
        lx += iw + S(12);
    }
    return ly - y + lh;
}

static void pilots_table(int x, int y, int w, int h)
{
    const hg_pilot_t *pl = &H.ctx.p[H.pilot];
    int vts[32], nv = vt_list(vts), i, k, off, cy, yy;
    const int rh = S(36), c0 = w * 28 / 100, c1 = w * 24 / 100, pw = (w - S(24) - c0 - c1) / 4;
    char t[1400], head[200];
    hcard(x, y, w, h);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_all_vts"), pl->name);
    htext1(HF_H3, t, x + S(12), y + S(8), w - S(24), S(24), HC_TEXT);
    /* Kopf */
    yy = y + S(42) + legend_row(x + S(12), y + S(36), w - S(24));
    htext1(HF_TINY, LT("gui.hg_col_vt"), x + S(20), yy, c0, S(24), HC_MUTED);
    htext1(HF_TINY, LT("gui.hg_col_ws"), x + S(12) + c0, yy, c1, S(24), HC_MUTED);
    for (k = 0; k < HG_NPAT; k++) {
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s", lcs_pat_name(k));
        htext(HF_TINY, lcs_pat_short(k), x + S(12) + c0 + c1 + k * pw, yy, pw, S(24), HC_MUTED,
              DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        hit_add(x + S(12) + c0 + c1 + k * pw, yy, pw, S(24), HX_TIP, k, 1, t);
    }
    hline(x + S(12), yy + S(25), w - S(24), 1, HC_LINE);
    if (!pl->d) {
        note(x + S(12), yy + S(34), w - S(24), note_h(LT("gui.hg_foreign_note"), w - S(24)), LT("gui.hg_foreign_note"), 1);
        return;
    }
    off = scroll_begin(SR_VTT, x + S(4), yy + S(27), w - S(8), h - (yy + S(27) - y) - S(6));
    cy = yy + S(27) - off;
    yy = cy;
    for (i = 0; i < nv; i++) {
        const int v = vts[i], on = H.vt == v;
        const int hot = is_hot(HX_VTROW, v);
        int o;
        if (on) hfill(x + S(8), yy, w - S(16), rh, HC_ROWSEL, 255, 0);
        else if (hot) hfill(x + S(8), yy, w - S(16), rh, HC_HOVER, 255, 0);
        hline(x + S(12), yy + rh - 1, w - S(24), 1, HC_LINE2);
        hit_add(x + S(8), yy, w - S(16), rh, HX_VTROW, v, 1, NULL);
        htext1(HF_SMALL, lcs_vt_name(v), x + S(20), yy, c0 - S(8), rh, HC_TEXT);
        /* Waffensaetze */
        o = ws_chip(H.pilot, v, t, sizeof t);
        {
            const int cx = x + S(12) + c0, sel = on && H.el == HG_SLOT_WS;
            if (sel) hring(cx - S(2), yy + S(3), c1 - S(4), rh - S(6), HC_SEL, 255, S(6), S(2));
            badge(cx + S(4), yy + (rh - S(20)) / 2, o, o == HG_O_FACTORY ? NULL : t, c1 - S(16));
            hit_add(cx, yy + S(2), c1 - S(4), rh - S(4), HX_CELL, v * 8 + HG_SLOT_WS, 1, NULL);
        }
        for (k = 0; k < HG_NPAT; k++) {
            const hg_orig_t *rec;
            const int po = hg_cell_origin(&H.ctx, H.pilot, v, k, &rec);
            const int cx = x + S(12) + c0 + c1 + k * pw;
            const int sw = min(pw - S(16), S(150));
            _snprintf_s(head, sizeof head, _TRUNCATE, "%s \xC2\xB7 %s", lcs_pat_name(k),
                        rec ? rec->label : LT(origin_key(po)));
            tip_pattern(t, sizeof t, hg_patc(pl->d, v, k), head);
            swatch(cx + (pw - sw) / 2, yy + S(7), sw, rh - S(14), hg_patc(pl->d, v, k), NULL, v, k, po == HG_O_FACTORY, po,
                   on && H.el == k);
            hit_add(cx + S(2), yy + S(2), pw - S(4), rh - S(4), HX_CELL, v * 8 + k, 1, t);
        }
        yy += rh;
    }
    scroll_end(SR_VTT, yy - cy);
}

static void ws_block(int x, int y, int w, const lwp_entry e[3], const int ok[3], int *yo)
{
    int t, yy = y;
    char a[300], b[300];
    for (t = 0; t < 3; t++) {
        char ty[40];
        _snprintf_s(ty, sizeof ty, _TRUNCATE, LT("gui.hg_type"), 'A' + t);
        htext1(HF_SEMI, ty, x, yy, S(70), S(20), HC_TEXT);
        ws_line(&e[t], ok[t], a, sizeof a, 0);
        ws_line(&e[t], ok[t], b, sizeof b, 1);
        htext1(HF_TINY, a, x + S(74), yy, w - S(74), S(18), HC_TEXT);
        htext1(HF_TINY, b, x + S(74), yy + S(17), w - S(74), S(18), HC_MUTED);
        yy += S(40);
    }
    *yo = yy;
}

static void pilots_detail(int x, int y, int w, int h)
{
    const hg_pilot_t *pl = &H.ctx.p[H.pilot];
    const int v = H.vt, cx = x + S(12), cw = w - S(24), wr = !H.ro && pl->d;
    int off, yy, k, o, bx, bh = S(28);
    char t[1400], head[300];
    hcard(x, y, w, h);
    off = scroll_begin(SR_DET, x + S(2), y + S(2), w - S(4), h - S(4));
    yy = y + S(12) - off;
    {
        const int top = yy;
        /* VT-Karte */
        yy += S(10);
        htext1(HF_MINI, LT("gui.hg_vt"), cx + S(10), yy, S(60), S(16), HC_DIM);
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s \xC2\xB7 %s", pl->name, lcs_vt_name(v));
        htext1(HF_H3, t, cx + S(10), yy + S(16), cw - S(20) - S(130), S(24), HC_TEXT);
        o = ws_chip(H.pilot, v, head, sizeof head);
        badge(cx + cw - S(10) - min(S(130), btn_w(head, BS_MINI)), yy + S(18), o, o == HG_O_FACTORY ? NULL : head, S(130));
        yy += S(50);
        for (k = 0; k < HG_NPAT; k++) {
            const hg_orig_t *rec;
            const int po = hg_cell_origin(&H.ctx, H.pilot, v, k, &rec);
            const int pw = (cw - S(20) - S(18)) / 4, px = cx + S(10) + k * (pw + S(6));
            swatch(px, yy, pw, S(24), hg_patc(pl->d, v, k), NULL, v, k, po == HG_O_FACTORY, po, H.el == k);
            htext(HF_MINI, lcs_pat_short(k), px, yy + S(26), pw, S(16), HC_DIM, DT_CENTER | DT_SINGLELINE);
            _snprintf_s(head, sizeof head, _TRUNCATE, "%s \xC2\xB7 %s", lcs_pat_name(k), rec ? rec->label : LT(origin_key(po)));
            tip_pattern(t, sizeof t, hg_patc(pl->d, v, k), head);
            hit_add(px, yy - S(2), pw, S(46), HX_DETPAT, k, 1, t);
        }
        yy += S(50);
        /* Aktionen (zwei Zeilen, feste Breiten) */
        {
            const int hw = (cw - S(26)) / 2;
            btn(cx + S(10), yy, hw, bh, LT("gui.hg_a_ws"), HX_A_WS, 0, BS_PRIMARY, wr && hg_vt_has_sets(v), NULL);
            btn(cx + S(16) + hw, yy, hw, bh, LT("gui.hg_a_liv"), HX_A_LIV, 0, BS_PRIMARY, wr && H.rom.ok, NULL);
            yy += bh + S(6);
            btn(cx + S(10), yy, hw, bh, LT("gui.hg_save_liv"), HX_SAVE_LIV, 0, BS_NORMAL, pl->d != NULL, NULL);
            btn(cx + S(16) + hw, yy, hw, bh, LT("gui.hg_reset_vt"), HX_RESET_VT, 0, BS_NORMAL, wr, NULL);
            yy += bh + S(6);
            btn(cx + S(10), yy, cw - S(20), bh, LT("gui.hg_edit_paint"), HX_PAINT, -1, BS_NORMAL, pl->d != NULL, LT("gui.hg_pe_jump_tip"));
            yy += bh + S(6);
            btn(cx + S(10), yy, cw - S(20), bh, LT("gui.hg_edit_wshop"), HX_WSHOP, 0, BS_NORMAL, pl->d && hg_vt_has_sets(v),
                LT(hg_vt_has_sets(v) ? "gui.hg_pe_jump_tip" : "gui.hg_no_sets")); /* W925 */
            yy += bh + S(12);
        }
        /* Rahmen der VT-Karte */
        {
            const int hh = yy - top;
            /* Nutzer 17.12.: kein Flaechen-Ueberzug nach dem Inhalt (verschleierte die Knoepfe, sahen gesperrt aus) - nur Rahmen */
            hring(cx, top, cw, hh, RGB(0x3b, 0x43, 0x56), 255, S(7), 1);
        }
        yy += S(10);
    }
    /* angeklicktes Element */
    if (H.el < 0) {
        const int nh = note_h(LT("gui.hg_click_el"), cw);
        note(cx, yy, cw, nh, LT("gui.hg_click_el"), 0);
        yy += nh + S(8);
    } else if (H.el == HG_SLOT_WS) {
        lwp_entry e[3];
        int ok[3], top, fac = !hg_vt_has_sets(v) || hg_sets_factory(pl->d, v);
        htext1(HF_MINI, LT("gui.hg_el_ws"), cx, yy, cw, S(18), HC_MUTED);
        yy += S(22);
        top = yy;
        yy += S(8);
        htext1(HF_SEMI, LT("gui.hg_type_abc"), cx + S(10), yy, cw / 2, S(22), HC_TEXT);
        o = ws_chip(H.pilot, v, head, sizeof head);
        badge(cx + cw - S(10) - S(120), yy, o, NULL, S(120));
        yy += S(30);
        if (hg_vt_has_sets(v)) {
            hg_sets_read(pl->d, v, e, ok);
            ws_block(cx + S(10), yy, cw - S(20), e, ok, &yy);
        } else {
            yy += htextw(HF_SMALL, LT("gui.hg_no_sets"), cx + S(10), yy, cw - S(20), HC_MUTED) + S(6);
        }
        {
            const int bw = (cw - S(32)) / 3;
            btn(cx + S(10), yy, bw, bh, LT("gui.hg_save_coll"), HX_SAVE_WS, 0, BS_NORMAL, hg_vt_has_sets(v), NULL);
            btn(cx + S(16) + bw, yy, bw, bh, LT("gui.hg_a_from_coll"), HX_A_WS, 1, BS_NORMAL, wr && hg_vt_has_sets(v), NULL);
            btn(cx + S(22) + 2 * bw, yy, bw, bh, LT("gui.hg_reset_f"), HX_RESET_WS, 0, BS_NORMAL, wr && !fac, NULL);
            yy += bh + S(6);
            btn(cx + S(10), yy, cw - S(20), bh, LT("gui.hg_edit_wshop_s"), HX_WSHOP, 1, BS_NORMAL, pl->d && hg_vt_has_sets(v),
                LT("gui.hg_pe_jump_tip")); /* W925 */
            yy += bh + S(10);
        }
        hring(cx, top, cw, yy - top, HC_LINE, 255, S(7), 1); /* nur Rahmen, kein Ueberzug ueber die Knoepfe (17.12.) */
        yy += S(8);
    } else {
        const hg_orig_t *rec;
        const int p = H.el, po = hg_cell_origin(&H.ctx, H.pilot, v, p, &rec);
        int top;
        htext1(HF_MINI, LT("gui.hg_el_pat"), cx, yy, cw, S(18), HC_MUTED);
        yy += S(22);
        top = yy;
        yy += S(8);
        htext1(HF_SEMI, lcs_pat_name(p), cx + S(10), yy, cw / 2, S(22), HC_TEXT);
        badge(cx + cw - S(10) - S(120), yy, po, NULL, S(120));
        yy += S(30);
        swatch(cx + S(10), yy, cw - S(20), S(28), hg_patc(pl->d, v, p), NULL, v, p, 0, -1, 0);
        yy += S(34);
        htext1(HF_TINY, po == HG_O_FACTORY ? LT("gui.hg_fac_free") : rec ? rec->label : LT("gui.hg_own_label"), cx + S(10), yy,
               cw - S(20), S(18), HC_MUTED);
        yy += S(22);
        /* H/L/S wie im Menue */
        for (k = 0; k < HG_NPART; k++) {
            float f[3];
            if (H.rom.ok && !H.rom.parts[v][k]) continue;
            memcpy(f, hg_patc(pl->d, v, p) + k * 12, 12);
            _snprintf_s(t, sizeof t, _TRUNCATE, "H %d  L %d  S %d", lcs_f2n(f[0]), lcs_f2n(f[1]), lcs_f2n(f[2]));
            hfill(cx + S(10), yy + S(4), S(12), S(12), part_rgb(f), 255, S(2));
            htext1(HF_MINI, lcs_part_name(k), cx + S(28), yy, cw / 2 - S(28), S(20), HC_MUTED);
            htext1(HF_MINI, t, cx + cw / 2, yy, cw / 2 - S(10), S(20), HC_TEXT);
            yy += S(19);
        }
        yy += S(6);
        {
            const int hw = (cw - S(26)) / 2;
            btn(cx + S(10), yy, hw, bh, LT("gui.hg_save_coll"), HX_SAVE_PAT, p, BS_NORMAL, po != HG_O_FACTORY, NULL);
            btn(cx + S(16) + hw, yy, hw, bh, LT("gui.hg_a_col"), HX_A_COL, p, BS_NORMAL, wr && H.rom.ok, NULL);
            yy += bh + S(6);
            btn(cx + S(10), yy, hw, bh, LT("gui.hg_edit_paint_s"), HX_PAINT, p, BS_NORMAL, 1, NULL);
            btn(cx + S(16) + hw, yy, hw, bh, LT("gui.hg_reset_f"), HX_RESET_PAT, p, BS_NORMAL, wr && po != HG_O_FACTORY && H.rom.ok,
                NULL);
            yy += bh + S(10);
        }
        hring(cx, top, cw, yy - top, HC_LINE, 255, S(7), 1); /* nur Rahmen, kein Ueberzug ueber die Knoepfe (17.12.) */
        yy += S(8);
    }
    /* ganzer Pilot */
    {
        int lx = cx;
        yy += S(4);
        hline(cx, yy, cw, 1, HC_LINE);
        yy += S(8);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_save_all"), pl->name);
        { /* W922 N2: im Stil der Sekundaerknoepfe */
            const int sw = min(btn_w(t, BS_NORMAL), cw);
            btn(lx, yy - S(4), sw, S(30), t, HX_SAVE_ALL, 0, BS_NORMAL, pl->d != NULL, NULL);
            lx += sw + S(14);
        }
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_reset_all"), pl->name);
        { /* 17.12.: Zuruecksetzen als eigene rote Aktion (wie Entfernen), kein Text-Link */
            const int rw = min(btn_w(t, BS_DANGER), cw);
            if (lx + rw > cx + cw) {
                lx = cx;
                yy += S(36);
            }
            btn(lx, yy - S(4), rw, S(30), t, HX_RESET_ALL, 0, BS_DANGER, wr, NULL);
        }
        yy += S(34);
    }
    bx = 0;
    (void)bx;
    scroll_end(SR_DET, yy - (y + S(12) - off));
}

static void newpilots_card(int x, int y, int w, int h)
{
    static lwj_doc_t a;
    const int cx = x + S(16), cw = w - S(32);
    int yy = y + S(14), k, own, bw;
    char t[600];
    hcard(x, y, w, h);
    htext1(HF_H3, LT("gui.hg_newp_title"), cx, yy, cw, S(24), HC_TEXT);
    yy += S(28);
    yy += htextw(HF_SMALL, LT("gui.hg_newp_lead"), cx, yy, cw, HC_MUTED) + S(14);
    /* Waffensaetze */
    own = wpx_active(&a);
    hfill(cx, yy, cw, S(92), HC_SLOT, 255, S(7));
    hring(cx, yy, cw, S(92), HC_LINE, 255, S(7), 1);
    htext1(HF_SEMI, LT("gui.hg_newp_ws"), cx + S(12), yy + S(10), cw / 2, S(22), HC_TEXT);
    htext1(HF_TINY, LT("gui.hg_newp_ws_sub"), cx + S(12), yy + S(32), cw / 2, S(18), HC_MUTED);
    if (!g_loc_wpreset || own < 0) {
        k = badge(cx + cw / 2, yy + S(12), HG_O_FACTORY, LT("gui.hg_newp_fac"), cw / 2 - S(12));
    } else {
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s", a.name);
        k = badge(cx + cw / 2, yy + S(12), own == 0 ? HG_O_INCL : HG_O_FILE, t, cw / 2 - S(12));
    }
    (void)k;
    bw = btn_w(LT("gui.hg_newp_change"), BS_NORMAL);
    btn(cx + S(12), yy + S(56), bw, S(28), LT("gui.hg_newp_change"), HX_NEWP_CHANGE, 0, BS_NORMAL, !H.ro, NULL);
    btn(cx + S(18) + bw, yy + S(56), btn_w(LT("gui.hg_newp_factory"), BS_NORMAL), S(28), LT("gui.hg_newp_factory"),
        HX_NEWP_FACTORY, 0, BS_NORMAL, !H.ro && g_loc_wpreset, NULL);
    yy += S(104);
    /* Farben (2b): Tabelle fuer den Haken beim Anlegen (loc_wpreset_colors[_file], gilt auch nach KIA) */
    hfill(cx, yy, cw, S(92), HC_SLOT, 255, S(7));
    hring(cx, yy, cw, S(92), HC_LINE, 255, S(7), 1);
    htext1(HF_SEMI, LT("gui.hg_newp_col"), cx + S(12), yy + S(10), cw / 2, S(22), HC_TEXT);
    htext1(HF_TINY, LT("gui.hg_newp_col_sub"), cx + S(12), yy + S(32), cw / 2, S(18), HC_MUTED);
    if (H.ncol_on && H.ncol_n > 0) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_newp_col_set"), H.ncol_name[0] ? H.ncol_name : "-", H.ncol_n);
        badge(cx + cw / 2, yy + S(12), HG_O_MADE, t, cw / 2 - S(12));
    } else {
        badge(cx + cw / 2, yy + S(12), HG_O_FACTORY, LT("gui.hg_newp_colfac"), cw / 2 - S(12));
    }
    {
        int bx = cx + S(12);
        bw = btn_w(LT("gui.hg_newp_liv"), BS_NORMAL);
        btn(bx, yy + S(56), bw, S(28), LT("gui.hg_newp_liv"), HX_NEWP_LIV, 0, BS_NORMAL, !H.ro && H.rom.ok, NULL);
        bx += bw + S(6);
        bw = btn_w(LT("gui.hg_newp_sch"), BS_NORMAL);
        btn(bx, yy + S(56), bw, S(28), LT("gui.hg_newp_sch"), HX_NEWP_COL, 0, BS_NORMAL, !H.ro && H.rom.ok, NULL);
        bx += bw + S(6);
        btn(bx, yy + S(56), btn_w(LT("gui.hg_newp_factory"), BS_NORMAL), S(28), LT("gui.hg_newp_factory"), HX_NEWP_COLFAC, 0,
            BS_NORMAL, !H.ro && H.ncol_on, NULL);
    }
    yy += S(104);
    htextw(HF_TINY, LT("gui.hg_newp_col_note"), cx, yy, cw, HC_DIM);
}

static void view_pilots(int x, int y, int w, int h)
{
    int c1, c3, c2, hh, gy;
    hh = view_title(x, y, w, LT("gui.hg_tab_pilots"), LT("gui.hg_pilots_lead"), 1);
    gy = y + hh;
    h -= hh;
    layout_cols(&c1, &c3);
    c2 = w - c1 - c3 - S(32);
    if (!H.rom.ok) { /* Werkstabelle fehlt: Hinweis ueber den Karten */
        const int nh = note_h(LT("gui.hg_nofac"), w);
        note(x, gy, w, nh, LT("gui.hg_nofac"), 1);
        gy += nh + S(10);
        h -= nh + S(10);
    }
    pilots_list(x, gy, c1, h);
    if (H.pilot < 0 || H.pilot >= H.ctx.np) {
        newpilots_card(x + c1 + S(16), gy, c2 + c3 + S(16), h);
        return;
    }
    pilots_table(x + c1 + S(16), gy, c2, h);
    if (pil_cur()) pilots_detail(x + c1 + c2 + S(32), gy, c3, h);
    else hcard(x + c1 + c2 + S(32), gy, c3, h); /* fremde Datei: nur der Hinweis in der Tabelle, keine Aktionen */
}

/* ------------------------------------------------------------------ Collection */
static const char *kind_key(int k)
{
    return k == HG_K_WS ? "gui.hg_k_ws" : k == HG_K_LIV ? "gui.hg_k_liv" : "gui.hg_k_col";
}

static int ascii_has(const char *hay, const char *q)
{
    size_t i, j, n = strlen(q);
    if (!n) return 1;
    for (i = 0; hay[i]; i++) {
        for (j = 0; j < n && hay[i + j]; j++) {
            char a = hay[i + j], b = q[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) break;
        }
        if (j == n) return 1;
    }
    return 0;
}

static int coll_vis(const hg_item_t *it)
{
    static const int kKind[4] = { 0, HG_K_WS, HG_K_COL, HG_K_LIV };
    static const int kSrc[6] = { -1, HG_SRC_GAME, HG_SRC_MADE, HG_SRC_FILE, HG_SRC_MOD, HG_SRC_INCL };
    if (H.kind > 0 && it->kind != kKind[H.kind]) return 0;
    if (H.origin > 0 && it->src != kSrc[H.origin]) return 0;
    return ascii_has(it->e.name, H.q) || ascii_has(it->e.author, H.q);
}

static void item_info(const hg_item_t *it, char *t, size_t cap)
{
    if (it->kind == HG_K_WS) {
        _snprintf_s(t, cap, _TRUNCATE, LT("gui.hg_info_ws"), it->nsets, it->nvts);
    } else if (it->kind == HG_K_LIV) {
        _snprintf_s(t, cap, _TRUNCATE, LT(it->nl == 1 ? "gui.hg_info_liv1" : "gui.hg_info_livn"), it->nl,
                    it->prev_vt >= 0 ? lcs_vt_name(it->prev_vt) : LT("gui.hg_any_vt"));
    } else {
        char vts[200] = "";
        int v, k = 0;
        size_t o = 0;
        for (v = 0; v < 32 && it->vtmask; v++) /* VT-Bindungen der Schemata, z. B. "Vitzh, Decider, Rapier" */
            if ((it->vtmask >> v) & 1u) {
                if (k < 3) o += (size_t)_snprintf_s(vts + o, sizeof vts - o, _TRUNCATE, "%s%s", k ? ", " : "", lcs_vt_name(v));
                k++;
            }
        if (k > 3) _snprintf_s(vts + o, sizeof vts - o, _TRUNCATE, " +%d", k - 3);
        _snprintf_s(t, cap, _TRUNCATE, LT(it->ns == 1 ? "gui.hg_info_col1" : "gui.hg_info_coln"), it->ns,
                    vts[0] ? vts : LT("gui.hg_any_vt"));
        if (it->nl > 0) {
            const size_t o = strlen(t);
            _snprintf_s(t + o, cap - o, _TRUNCATE, LT("gui.hg_info_plusliv"), it->nl);
        }
    }
}

static void item_date(const hg_item_t *it, char *t, size_t cap)
{
    struct tm tm;
    time_t tt = (time_t)it->e.added;
    t[0] = 0;
    if (it->src == HG_SRC_INCL) {
        strcpy_s(t, cap, LT("gui.hg_incl_with"));
        return;
    }
    if (it->e.added <= 0 || localtime_s(&tm, &tt) != 0) return;
    _snprintf_s(t, cap, _TRUNCATE, "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

static void liv_swatches_h(int x, int y, int w, const lcs_pat *pl, int vt, int sh)
{
    int k;
    const int pw = (w - S(18)) / 4;
    for (k = 0; k < HG_NPAT; k++) {
        swatch(x + k * (pw + S(6)), y, pw, sh, NULL, &pl[k], vt, k, 0, -1, 0);
        htext(HF_MINI, lcs_pat_short(k), x + k * (pw + S(6)), y + sh + S(1), pw, S(14), HC_DIM, DT_CENTER | DT_SINGLELINE);
    }
}

static void liv_swatches(int x, int y, int w, const lcs_pat *pl, int vt)
{
    liv_swatches_h(x, y, w, pl, vt, S(22));
}

static int used_text(const hg_item_t *it, char *t, size_t cap)
{
    int i, n = 0;
    size_t o = 0;
    t[0] = 0;
    for (i = 0; i < H.ctx.no && o < cap; i++) {
        const hg_orig_t *r = &H.ctx.o[i];
        int pi;
        if (strcmp(r->ref, it->ref) != 0) continue;
        for (pi = 0; pi < H.ctx.np; pi++) {
            const hg_orig_t *cur;
            if (_wcsicmp(H.ctx.p[pi].rel, r->rel) != 0) continue;
            if (hg_cell_origin(&H.ctx, pi, r->vt, r->slot, &cur) < HG_O_GAME || cur != r) continue;
            if (n < 6)
                o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "%s%s \xC2\xB7 %s \xC2\xB7 %s", n ? "\n" : "",
                                         H.ctx.p[pi].name, lcs_vt_name(r->vt),
                                         r->slot == HG_SLOT_WS ? LT("gui.hg_el_ws") : lcs_pat_name(r->slot));
            n++;
        }
    }
    if (it->src == HG_SRC_INCL && g_loc_wpreset) {
        static lwj_doc_t a;
        if (wpx_active(&a) == 0 && o < cap)
            o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "%s%s", n ? "\n" : "", LT("gui.hg_newp")), n++;
    }
    if (n > 6 && o < cap) _snprintf_s(t + o, cap - o, _TRUNCATE, LT("gui.hg_used_more"), n - 6);
    if (!n) strcpy_s(t, cap, LT("gui.hg_used_none"));
    return n;
}

/* ---- W922 N2: Mehrfachauswahl (Referenzen, bleibt beim Neuladen) und Sortierung der Karten ---- */
static int csel_has(const char *ref)
{
    int i;
    for (i = 0; i < H.ncsel; i++)
        if (!strcmp(H.csel[i], ref)) return 1;
    return 0;
}

static void csel_toggle(const char *ref)
{
    int i;
    for (i = 0; i < H.ncsel; i++)
        if (!strcmp(H.csel[i], ref)) {
            memmove(H.csel[i], H.csel[i + 1], sizeof H.csel[0] * (size_t)(H.ncsel - i - 1));
            H.ncsel--;
            return;
        }
    if (H.ncsel < (int)(sizeof H.csel / sizeof H.csel[0])) strcpy_s(H.csel[H.ncsel++], HG_REF, ref);
}

static int s_cord[HG_MAXI];

static long long item_changed(const hg_item_t *it)
{
    return it->e.modified > it->e.added ? it->e.modified : it->e.added;
}

static int coll_cmp(const void *pa, const void *pb)
{
    const hg_item_t *a = &H.it[*(const int *)pa], *b = &H.it[*(const int *)pb];
    int c = 0;
    if (H.csort == 1) c = _stricmp(a->e.name, b->e.name);
    else if (H.csort == 2) c = item_changed(a) > item_changed(b) ? -1 : item_changed(a) < item_changed(b) ? 1 : 0;
    else if (H.csort == 3) c = a->kind != b->kind ? a->kind - b->kind : _stricmp(a->e.name, b->e.name);
    return c ? c : *(const int *)pa - *(const int *)pb; /* sonst Reihenfolge der Sammlung (neueste zuerst) */
}

static void coll_order(void)
{
    int i;
    for (i = 0; i < H.ni && i < HG_MAXI; i++) s_cord[i] = i;
    if (H.csort > 0 && H.ni > 1) qsort(s_cord, (size_t)min(H.ni, HG_MAXI), sizeof s_cord[0], coll_cmp);
}

/* Auswahl entfernen: eine Rueckfrage mit Anzahl. W930: Mitgeliefertes ist nicht anhakbar (csel_toggle) und wird hier
 * ohnehin uebersprungen (nie entfernbar) */
static void csel_remove(void)
{
    char t[600];
    int i, n = 0, ok = 0;
    for (i = 0; i < H.ni; i++) n += csel_has(H.it[i].ref) && hg_coll_removable(&H.it[i]);
    if (!n) return;
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_sel_remove_q"), n);
    if (!hg_confirm(t, LT("gui.hg_sel_remove"))) return;
    for (i = 0; i < H.ni; i++)
        if (csel_has(H.it[i].ref) && hg_coll_removable(&H.it[i]) && hg_coll_remove(H.root, &H.it[i]) == 0) ok++;
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_sel_removed"), ok, n);
    hg_status(t, ok == n ? 1 : 2);
    H.ncsel = 0;
    H.selref[0] = 0;
    hg_reload(1);
}

static void coll_card(int x, int y, int w, int h, int i)
{
    const hg_item_t *it = &H.it[i];
    const int on = !strcmp(H.selref, it->ref), hot = is_hot(HX_C_ITEM, i);
    char t[400], d[60];
    hfill(x, y, w, h, HC_PANEL, 255, S(8));
    hring(x, y, w, h, on ? HC_SEL : hot ? RGB(0x47, 0x50, 0x6a) : HC_LINE, 255, S(8), on ? S(2) : 1);
    badge(x + S(10), y + S(10), src_to_o(it->src), NULL, w / 2);
    htext(HF_MINI, LT(kind_key(it->kind)), x + w / 2, y + S(10), w / 2 - S(40), S(20), HC_DIM, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    htext1(HF_SEMI, it->e.name, x + S(10), y + S(36), w - S(20), S(22), HC_TEXT);
    item_info(it, t, sizeof t);
    htext1(HF_TINY, t, x + S(10), y + S(58), w - S(20), S(18), HC_MUTED);
    item_date(it, d, sizeof d);
    if (it->e.modified > 0) { /* W922 N2: zuletzt geaendert statt angelegt */
        struct tm tm;
        const time_t tt = (time_t)it->e.modified;
        if (localtime_s(&tm, &tt) == 0) {
            char dd[24];
            _snprintf_s(dd, sizeof dd, _TRUNCATE, "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
            _snprintf_s(d, sizeof d, _TRUNCATE, LT("gui.hg_changed_on"), dd);
        }
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, "%s%s%s", it->src == HG_SRC_GAME || it->src == HG_SRC_MADE ? LT("gui.hg_by_you") : it->e.author,
                d[0] ? " \xC2\xB7 " : "", d);
    hit_add(x, y, w, h, HX_C_ITEM, i, 1, NULL);
    if (hg_coll_removable(it)) /* N2: Mehrfachauswahl (nur zum Entfernen - W930: Mitgeliefertes ohne Haken) */
        check(x + w - S(30), y + S(7), S(22), "", csel_has(it->ref), HX_C_SEL, i, 1, 0, HC_TEXT);
    if (hg_coll_own(it)) { /* W922: eigener Eintrag -> "Edit" direkt auf der Karte (oeffnet den passenden Shop) */
        const int ew = btn_w(LT("gui.hg_edit"), BS_MINI);
        btn(x + w - S(10) - ew, y + S(72), ew, S(24), LT("gui.hg_edit"), HX_C_CEDIT, i, BS_MINI, 1,
            LT(it->kind == HG_K_WS ? "gui.hg_edit_ws_tip" : "gui.hg_edit_paint_own_tip"));
        htext1(HF_TINY, t, x + S(10), y + S(76), w - S(28) - ew, S(18), HC_MUTED);
    } else {
        htext1(HF_TINY, t, x + S(10), y + S(76), w - S(20), S(18), HC_MUTED);
    }
    if (it->kind == HG_K_COL) swatch(x + S(10), y + S(100), w - S(20), S(40), NULL, &it->prev, it->prev_vt >= 0 ? it->prev_vt : H.vt, 0, 0, -1, 0);
    else if (it->kind == HG_K_LIV) liv_swatches_h(x + S(10), y + S(100), w - S(20), it->prevl, it->prev_vt >= 0 ? it->prev_vt : H.vt, S(26));
}

static void coll_detail(int x, int y, int w, int h, int i)
{
    const hg_item_t *it = &H.it[i];
    const int cx = x + S(14), cw = w - S(28), bh = S(30), own = hg_coll_own(it);
    int yy, off, k;
    char t[1600], d[60];
    hcard(x, y, w, h);
    off = scroll_begin(SR_CDET, x + S(2), y + S(2), w - S(4), h - S(4));
    yy = y + S(14) - off;
    badge(cx, yy, src_to_o(it->src), NULL, cw / 2);
    htext(HF_MINI, LT(kind_key(it->kind)), cx + cw / 2, yy, cw / 2, S(20), HC_DIM, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    yy += S(28);
    yy += htextw(HF_H3, it->e.name, cx, yy, cw, HC_TEXT) + S(4);
    item_info(it, t, sizeof t);
    yy += htextw(HF_TINY, t, cx, yy, cw, HC_MUTED) + S(2);
    item_date(it, d, sizeof d);
    switch (it->src) {
    case HG_SRC_GAME: _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_src_game_t"), d); break;
    case HG_SRC_MADE: _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_src_made_t"), d); break;
    case HG_SRC_FILE: _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_src_file_t"), it->e.author[0] ? it->e.author : "-", d); break;
    case HG_SRC_MOD: _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_src_mod_t"), it->e.mod_id, it->e.author[0] ? it->e.author : "-", d); break;
    default: _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_src_incl_t"), it->e.author); break;
    }
    yy += htextw(HF_TINY, t, cx, yy, cw, HC_MUTED) + S(6);
    if (it->e.modified > 0) { /* W922: zuletzt ueberschrieben */
        struct tm tm;
        const time_t tt = (time_t)it->e.modified;
        if (localtime_s(&tm, &tt) == 0) {
            char dd[40];
            _snprintf_s(dd, sizeof dd, _TRUNCATE, "%04d-%02d-%02d %02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
                        tm.tm_min);
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_modified_t"), dd);
            yy += htextw(HF_TINY, t, cx, yy - S(4), cw, HC_MUTED) + S(2);
        }
    }
    if (it->e.desc[0]) yy += htextw(HF_SMALL, it->e.desc, cx, yy, cw, HC_TEXT) + S(6);
    if (it->src == HG_SRC_MOD || it->src == HG_SRC_INCL) yy += htextw(HF_MINI, LT("gui.hg_keepname"), cx, yy, cw, HC_DIM) + S(6);
    if (it->src == HG_SRC_INCL && it->kind == HG_K_WS) { /* W895: neue Community-Version, Piloten behalten ihre Saetze */
        char v[40];
        if (wpx_comm_newer(v, sizeof v)) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_incl_newer"), v);
            yy += htextw(HF_SMALL, t, cx, yy, cw, HC_ACC) + S(6);
        }
    }
    if (it->kind == HG_K_COL) {
        swatch(cx, yy + S(4), cw, S(26), NULL, &it->prev, it->prev_vt >= 0 ? it->prev_vt : H.vt, 0, 0, -1, 0);
        tip_lcs(t, sizeof t, &it->prev, it->e.name);
        hit_add(cx, yy + S(4), cw, S(26), HX_TIP, 0, 1, t);
        yy += S(38);
    } else if (it->kind == HG_K_LIV) {
        for (k = 0; k < HG_NPAT; k++) {
            htext1(HF_MINI, lcs_pat_name(k), cx, yy, cw, S(16), HC_MUTED);
            swatch(cx, yy + S(16), cw, S(22), NULL, &it->prevl[k], it->prev_vt >= 0 ? it->prev_vt : H.vt, k, 0, -1, 0);
            yy += S(44);
        }
    }
    if (it->kind == HG_K_WS) { /* VT-Liste in einem eigenen, hoechstens 220 px hohen Bereich (Aktionen bleiben sichtbar) */
        int vts[32], nv = vt_list(vts), cnt = 0, lh = S(26), bh2, lo, ly;
        for (k = 0; k < nv; k++) cnt += (it->vtmask >> vts[k]) & 1u;
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_vts_in"), it->nvts);
        htext1(HF_MINI, t, cx, yy + S(6), cw, S(18), HC_MUTED);
        yy += S(28);
        bh2 = min(cnt * (lh + 1) + S(4), S(220));
        lo = scroll_begin(SR_VTL, cx + 1, yy, cw - 2, bh2);
        ly = yy + S(2) - lo;
        for (k = 0; k < nv; k++) {
            if (!((it->vtmask >> vts[k]) & 1u)) continue;
            htext1(HF_SMALL, lcs_vt_name(vts[k]), cx + S(8), ly, cw / 2, lh, HC_TEXT);
            {
                const int lw = htw(HF_SMALL, LT("gui.hg_apply_vt"));
                btn(cx + cw - S(14) - lw - S(2), ly, 0, lh, LT("gui.hg_apply_vt"), HX_C_APPLYVT, vts[k], BS_LINK, !H.ro, NULL);
            }
            hline(cx, ly + lh, cw, 1, HC_LINE2);
            ly += lh + 1;
        }
        scroll_end(SR_VTL, cnt * (lh + 1) + S(4));
        hring(cx, yy - S(2), cw, bh2 + S(4), HC_LINE, 255, S(6), 1);
        yy += bh2 + S(10);
    }
    htext1(HF_MINI, LT("gui.hg_where"), cx, yy + S(4), cw, S(18), HC_MUTED);
    yy += S(24);
    used_text(it, t, sizeof t);
    yy += htextw(HF_TINY, t, cx, yy, cw, HC_MUTED) + S(12);
    btn(cx, yy, cw, bh, LT("gui.hg_apply_pilots"), HX_C_APPLY, i, BS_PRIMARY, !H.ro && (it->kind == HG_K_WS || H.rom.ok), NULL);
    yy += bh + S(6);
    btn(cx, yy, cw, bh, LT(sh_has(it->ref) ? "gui.hg_in_pack" : "gui.hg_add_pack"), HX_C_PACK, i, BS_NORMAL, 1, NULL);
    yy += bh + S(6);
    if (own) {
        btn(cx, yy, cw, bh, LT("gui.hg_rename"), HX_C_RENAME, i, BS_NORMAL, 1, NULL);
        yy += bh + S(6);
    }
    /* W922: eigener Eintrag -> Edit (Save ueberschreibt ihn), fremder -> Kopie als Start (Save as new...) */
    if (it->kind != HG_K_WS) {
        btn(cx, yy, cw, bh, LT(own ? "gui.hg_edit_paint_i" : "gui.hg_edit_copy"), HX_C_EDIT, i, BS_NORMAL, 1,
            LT(own ? "gui.hg_edit_paint_own_tip" : "gui.hg_edit_paint_tip"));
        yy += bh + S(6);
    } else { /* 2d */
        btn(cx, yy, cw, bh, LT(own ? "gui.hg_edit_ws_i" : "gui.hg_edit_ws_copy"), HX_C_WEDIT, i, BS_NORMAL, 1,
            LT(own ? "gui.hg_edit_ws_tip" : "gui.hg_edit_ws_copy_tip"));
        yy += bh + S(6);
    }
    if (own && hg_coll_has_prev(H.root, it)) { /* W922: vorige Fassung (eine Stufe) */
        btn(cx, yy, cw, bh, LT("gui.hg_undo_save"), HX_UNDOSAVE, HG_US_COLL, BS_NORMAL, 1, LT("gui.hg_undo_save_tip"));
        yy += bh + S(6);
    }
    if (it->src == HG_SRC_MOD) {
        const int hw = (cw - S(6)) / 2;
        btn(cx, yy, hw, bh, LT("gui.gb_view"), HX_C_VIEWGB, i, BS_NORMAL, 1, NULL);
        btn(cx + hw + S(6), yy, hw, bh, LT("gui.hg_show_lib"), HX_C_SHOWLIB, i, BS_NORMAL, 1, NULL);
        yy += bh + S(6);
    }
    if (hg_coll_removable(it)) { /* W922 N2: abgesetzt unten; Nutzer 17.12.: eigene rote Aktion (Knopf), kein Text-Link */
        const int nh = note_h(LT("gui.hg_remove_note"), cw);
        note(cx, yy, cw, nh, LT("gui.hg_remove_note"), 0);
        yy += nh + S(10);
        btn(cx, yy, cw, bh, LT("gui.hg_remove"), HX_C_REMOVE, i, BS_DANGER, 1, NULL);
        yy += bh + S(8);
    } else { /* W930 (#272): Mitgeliefertes bleibt immer - statt Entfernen ein Hinweis */
        const int nh = note_h(LT("gui.bundled_always"), cw);
        note(cx, yy, cw, nh, LT("gui.bundled_always"), 0);
        yy += nh + S(10);
    }
    scroll_end(SR_CDET, yy - (y + S(14) - off));
}

static void view_coll(int x, int y, int w, int h)
{
    static const char *kKindSeg[4], *kSrcSeg[6];
    const int c3 = S(MulDiv(H.cw, 96, H.dpi) >= 1700 ? 480 : MulDiv(H.cw, 96, H.dpi) >= 1400 ? 420 : 380);
    int hh, ty, sx, i, k, n = 0, cols, cwid, ch = S(158), gx, gy, off, cy, sel = -1, iw; /* 2d: Farbstreifen hoeher */
    kKindSeg[0] = LT("gui.hg_seg_all"), kKindSeg[1] = LT("gui.hg_k_ws_pl"), kKindSeg[2] = LT("gui.hg_k_col_pl"),
    kKindSeg[3] = LT("gui.hg_k_liv_pl");
    kSrcSeg[0] = LT("gui.hg_seg_anyorigin"), kSrcSeg[1] = LT("gui.hg_o_game"), kSrcSeg[2] = LT("gui.hg_o_made"),
    kSrcSeg[3] = LT("gui.hg_o_file"), kSrcSeg[4] = LT("gui.hg_seg_mods"), kSrcSeg[5] = LT("gui.hg_o_incl");
    hh = view_title(x, y, w, LT("gui.hg_tab_coll"), LT("gui.hg_coll_lead"), 1);
    ty = y + hh;
    /* Werkzeugleiste: Suche (fest), Segmente, Import - eine Zeile; passt sie nicht, Segmente in Zeile 2 */
    {
        const int iwb = btn_w(LT("gui.hg_import"), BS_NORMAL), sw = S(240);
        int segw = 0;
        for (i = 0; i < 4; i++) segw += htw(HF_SMALL, kKindSeg[i]) + S(24);
        for (i = 0; i < 6; i++) segw += htw(HF_SMALL, kSrcSeg[i]) + S(24);
        editbox(x, ty, sw, S(32), H.q, LT("gui.hg_search"), H.ed_q, &H.ed_q_r, &H.ed_q_on, 0);
        if (H.q[0]) btn(x + sw - S(30), ty + S(4), S(26), S(24), "\xC3\x97", HX_C_CLEAR, 0, BS_MINI, 1, NULL);
        btn(x + w - iwb, ty, iwb, S(32), LT("gui.hg_import"), HX_C_IMPORT, 0, BS_NORMAL, H.root[0] != 0, NULL);
        /* eine Zeile: passt die Herkunft nicht als Segmente, wird sie ein Auswahlfeld (gleiche Hoehe, kein Umbruch) */
        sx = x + sw + S(12);
        sx += seg(sx, ty, S(32), kKindSeg, 4, H.kind, HX_C_KIND, 1) + S(12);
        if (sw + segw + iwb + S(48) <= w) {
            seg(sx, ty, S(32), kSrcSeg, 6, H.origin, HX_C_ORIGIN, 1);
        } else {
            char t2[120];
            _snprintf_s(t2, sizeof t2, _TRUNCATE, "%s", kSrcSeg[H.origin]);
            dropdown(sx, ty, min(S(200), x + w - iwb - S(12) - sx), S(32), t2, HX_C_ORIGIN_DD, 0, 1);
        }
        ty += S(44);
    }
    { /* W922 N2: Sortierung, Mehrfachauswahl */
        static const char *const kSort[4] = { "gui.hg_sort_new", "gui.hg_sort_name", "gui.hg_sort_changed", "gui.hg_sort_kind" };
        const int lw = htw(HF_SMALL, LT("gui.hg_sort"));
        int n2 = 0, rx = x + w - c3 - S(16);
        char t2[160];
        htext1(HF_SMALL, LT("gui.hg_sort"), x, ty, lw + S(4), S(30), HC_MUTED);
        dropdown(x + lw + S(8), ty, S(200), S(30), LT(kSort[H.csort & 3]), HX_C_SORT, 0, 1);
        for (i = 0; i < H.ni; i++) n2 += csel_has(H.it[i].ref);
        if (n2) {
            const int bw1 = btn_w(LT("gui.hg_sel_clear"), BS_NORMAL), bw2 = btn_w(LT("gui.hg_sel_remove"), BS_NORMAL);
            btn(rx - bw1, ty, bw1, S(30), LT("gui.hg_sel_clear"), HX_C_SELCLR, 0, BS_NORMAL, 1, NULL);
            btn(rx - bw1 - S(8) - bw2, ty, bw2, S(30), LT("gui.hg_sel_remove"), HX_C_RMSEL, 0, BS_DANGER, 1, LT("gui.hg_sel_remove_tip"));
            _snprintf_s(t2, sizeof t2, _TRUNCATE, LT("gui.hg_sel_n"), n2);
            htext(HF_SMALL, t2, rx - bw1 - bw2 - S(220), ty, S(200), S(30), HC_ACC2, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        } else {
            htext1(HF_TINY, LT("gui.hg_sel_hint"), x + lw + S(224), ty, rx - x - lw - S(224), S(30), HC_DIM);
        }
        ty += S(40);
    }
    h -= ty - y;
    /* Karten links (Raster), Detail rechts */
    iw = w - c3 - S(16);
    cols = max(1, (iw + S(12)) / (S(300) + S(12)));
    cwid = (iw - (cols - 1) * S(12)) / cols;
    sel = item_find(H.selref);
    if (sel >= 0 && !coll_vis(&H.it[sel])) sel = -1;
    off = scroll_begin(SR_COLL, x, ty, iw + S(8), h);
    cy = ty - off;
    coll_order();
    for (k = 0; k < H.ni; k++) {
        i = s_cord[k];
        if (!coll_vis(&H.it[i])) continue;
        if (sel < 0) {
            sel = i;
            strcpy_s(H.selref, sizeof H.selref, H.it[i].ref);
        }
        gx = x + (n % cols) * (cwid + S(12));
        gy = cy + (n / cols) * (ch + S(12));
        coll_card(gx, gy, cwid, ch, i);
        n++;
    }
    if (!n) htextw(HF_SMALL, LT(H.ni ? "gui.hg_coll_nomatch" : "gui.hg_coll_empty"), x, cy + S(4), iw, HC_MUTED);
    scroll_end(SR_COLL, n ? ((n + cols - 1) / cols) * (ch + S(12)) : S(40));
    if (sel >= 0) coll_detail(x + w - c3, ty, c3, h, sel);
    else hcard(x + w - c3, ty, c3, h);
}

/* ------------------------------------------------------------------ Paint shop / Share packs (2b/2c) */
/* ------------------------------------------------------------------ Paint shop (2b) */
/* Werte eines Teils, wie das Spiel sie zeigt (Werksteile: Werkswert dieses Patterns am Vorschau-VT) */
static void paint_vals(int pi, int part, int out[3])
{
    const lcs_val *v = &H.P.pat[pi].p[part];
    if (!v->fac) {
        out[0] = v->h, out[1] = v->l, out[2] = v->s;
        return;
    }
    if (H.rom.ok) {
        float f[3];
        memcpy(f, H.rom.fac[H.P.vt][pi] + part * 12, 12);
        out[0] = lcs_f2n(f[0]), out[1] = lcs_f2n(f[1]), out[2] = lcs_f2n(f[2]);
    } else {
        out[0] = out[1] = out[2] = 0;
    }
}

static COLORREF paint_rgb(int pi, int part)
{
    const lcs_val *v = &H.P.pat[pi].p[part];
    float f[3];
    if (v->fac && H.rom.ok) memcpy(f, H.rom.fac[H.P.vt][pi] + part * 12, 12);
    else f[0] = lcs_n2f(v->h), f[1] = lcs_n2f(v->l), f[2] = lcs_n2f(v->s);
    return part_rgb(f);
}

static int paint_has(int part)
{
    return !H.rom.ok || H.rom.parts[H.P.vt][part];
}

/* Werksteil vor dem Bearbeiten in Zahlen umwandeln (die Werte, die das Menue zeigt) */
static void paint_unfac(int pi, int part)
{
    lcs_val *v = &H.P.pat[pi].p[part];
    int n[3];
    if (!v->fac) return;
    paint_vals(pi, part, n);
    v->fac = 0, v->h = (uint8_t)n[0], v->l = (uint8_t)n[1], v->s = (uint8_t)n[2];
}

static void paint_from_factory(void)
{
    int p, k;
    memset(H.P.pat, 0, sizeof H.P.pat);
    for (p = 0; p < HG_NPAT; p++)
        for (k = 0; k < HG_NPART; k++) H.P.pat[p].p[k].fac = 1;
}

/* W922 N2: Stand fuer "ungespeicherte Aenderungen" merken (Start, nach dem Speichern) */
static void paint_mark_base(void)
{
    memcpy(H.P.bpat, H.P.pat, sizeof H.P.bpat);
    strcpy_s(H.P.bname, sizeof H.P.bname, H.P.name);
}

static int paint_from_item(int idx)
{
    static lcs_doc_t cd;
    const hg_item_t *it;
    if (idx < 0 || idx >= H.ni) return 0;
    it = &H.it[idx];
    if (it->lkind != LML_K_COLORS || hg_coll_load_cs(H.root, it, &cd) != 0) return 0;
    paint_from_factory();
    H.P.sel = 0, H.P.skind = 0;
    if (cd.nl > 0 && (cd.ns == 0 || it->kind == HG_K_LIV)) {
        memcpy(H.P.pat, cd.l[0].pat, sizeof H.P.pat);
        if (cd.l[0].vt >= 0) H.P.vt = cd.l[0].vt;
        H.P.sel = cd.ns, H.P.skind = HG_K_LIV; /* W922: geoeffnetes Element (Save ersetzt genau dieses) */
    } else if (cd.ns > 0) {
        H.P.pat[cd.s[0].pattern] = cd.s[0].c;
        H.P.pi = cd.s[0].pattern;
        if (cd.s[0].vt >= 0) H.P.vt = cd.s[0].vt;
        H.P.sel = 0, H.P.skind = HG_K_COL, H.P.spat = cd.s[0].pattern;
    }
    /* W922: eigener Eintrag -> weiterbearbeiten (Save ueberschreibt), fremder (Mod, mitgeliefert) nur als Start */
    if (hg_coll_own(it)) {
        strcpy_s(H.P.name, sizeof H.P.name, it->e.name);
        strcpy_s(H.P.sref, sizeof H.P.sref, it->ref);
    } else {
        _snprintf_s(H.P.name, sizeof H.P.name, _TRUNCATE, LT("gui.hg_p_copy_of"), it->e.name);
        H.P.sref[0] = 0;
    }
    hg_u8_cut(H.P.name, 80);
    _snprintf_s(H.P.start, sizeof H.P.start, _TRUNCATE, "%s", it->e.name);
    paint_mark_base();
    return 1;
}

static void paint_name_to_edit(void)
{
    if (H.ed_pname) {
        wchar_t w[200];
        H.in_edit_sync = 1;
        u8_to_w(H.P.name, w, 200);
        SetWindowTextW(H.ed_pname, w);
        H.in_edit_sync = 0;
    }
}

/* W922: Quelle = eigener Farb-Eintrag, den es noch gibt: Index, sonst -1 */
static int paint_own_item(void)
{
    const int k = H.P.sref[0] ? item_find(H.P.sref) : -1;
    return k >= 0 && hg_coll_own(&H.it[k]) && H.it[k].lkind == LML_K_COLORS ? k : -1;
}

static void paint_open_factory(int vt)
{
    memset(&H.P, 0, sizeof H.P);
    H.P.vt = vt >= 0 && lcs_vt_ok(vt) ? vt : 0;
    H.P.copy_to = 1;
    paint_from_factory();
    strcpy_s(H.P.name, sizeof H.P.name, LT("gui.hg_p_myliv"));
    _snprintf_s(H.P.start, sizeof H.P.start, _TRUNCATE, LT("gui.hg_p_from_fac"), lcs_vt_name(H.P.vt));
    paint_mark_base();
    paint_name_to_edit();
}

/* ---- W925 HANGAR-PILOT-EDIT: Paint shop im Modus "Edit pilot" ----
 * Arbeitsstand aller VTs des Piloten (ppat), Spielstand beim Laden (pbase); pat/bpat sind der gezeigte VT. Ein VT-Wechsel
 * legt den gezeigten VT zurueck (paint_pstash) und zeigt den neuen. */
static int paint_pil(void) /* Index des Piloten (Daten lesbar), -1 = kein Pilot-Modus oder Pilot verschwunden */
{
    const int pi = H.P.pmode ? pilot_by_rel(H.P.prel) : -1;
    return pi >= 0 && H.ctx.p[pi].d ? pi : -1;
}

static void paint_pstash(void)
{
    if (H.P.pmode && H.P.vt >= 0 && H.P.vt < 32) memcpy(H.P.ppat[H.P.vt], H.P.pat, sizeof H.P.pat);
}

static void paint_pshow(int vt)
{
    H.P.vt = vt;
    memcpy(H.P.pat, H.P.ppat[vt], sizeof H.P.pat);
    memcpy(H.P.bpat, H.P.pbase[vt], sizeof H.P.bpat);
}

static void paint_set_vt(int vt) /* Vorschau-VT; im Pilot-Modus der bearbeitete VT */
{
    if (vt < 0 || vt >= 32) return;
    if (!H.P.pmode) {
        H.P.vt = vt;
        return;
    }
    paint_pstash();
    paint_pshow(vt);
}

/* Spielstand des Piloten pi laden (alle VTs), vt zeigen; Zwischenablage eines Teils bleibt */
static void paint_pilot_open(int pi, int vt)
{
    const hg_pilot_t *pl = &H.ctx.p[pi];
    const lcs_val clip = H.P.clip;
    const int has_clip = H.P.has_clip;
    int v, p;
    if (pi < 0 || pi >= H.ctx.np || !pl->d) return;
    memset(&H.P, 0, sizeof H.P);
    H.P.clip = clip, H.P.has_clip = has_clip;
    H.P.pmode = 1;
    wcscpy_s(H.P.prel, 160, pl->rel);
    H.P.pfnv = pl->fnv;
    for (v = 0; v < 32; v++)
        for (p = 0; p < HG_NPAT; p++) {
            hg_pat_to_lcs(&H.rom, hg_patc(pl->d, v, p), v, p, &H.P.ppat[v][p]);
            H.P.phash[v][p] = lwpf_fnv(hg_patc(pl->d, v, p), HG_ENT);
        }
    memcpy(H.P.pbase, H.P.ppat, sizeof H.P.pbase);
    paint_pshow(vt >= 0 && vt < 32 && lcs_vt_ok(vt) ? vt : 0);
    H.P.copy_to = 1;
    pilot_label(pi, H.P.name, sizeof H.P.name);
    strcpy_s(H.P.bname, sizeof H.P.bname, H.P.name);
    strcpy_s(H.P.start, sizeof H.P.start, H.P.name);
}

static int paint_ppat_changed(int v, int p)
{
    return memcmp(&H.P.ppat[v][p], &H.P.pbase[v][p], sizeof(lcs_pat)) != 0;
}

static unsigned paint_pmask(int v, int p) /* geaenderte Teile eines Patterns (Bit k = Teil k) */
{
    unsigned m = 0;
    int k;
    for (k = 0; k < HG_NPART; k++)
        if (memcmp(&H.P.ppat[v][p].p[k], &H.P.pbase[v][p].p[k], sizeof(lcs_val))) m |= 1u << k;
    return m;
}

static int paint_pcount(int *nvt) /* geaenderte Patterns aller VTs; nvt = betroffene VTs */
{
    int v, p, n = 0, m = 0;
    paint_pstash();
    for (v = 0; v < 32; v++) {
        int any = 0;
        for (p = 0; p < HG_NPAT; p++) any += paint_ppat_changed(v, p);
        n += any;
        m += any > 0;
    }
    if (nvt) *nvt = m;
    return n;
}

static int paint_pvt_changed(int v)
{
    int p;
    for (p = 0; p < HG_NPAT; p++)
        if (paint_ppat_changed(v, p)) return 1;
    return 0;
}

/* W922 N2: ungespeicherte Aenderungen (Farben; beim eigenen Eintrag auch der Name) und Verwerfen; W925: im Pilot-Modus
 * alle VTs des Piloten */
static int paint_dirty(void)
{
    if (H.P.pmode) return paint_pcount(NULL) > 0;
    return memcmp(H.P.pat, H.P.bpat, sizeof H.P.pat) != 0 || (paint_own_item() >= 0 && strcmp(H.P.name, H.P.bname) != 0);
}

static int paint_part_changed(int p, int k)
{
    return memcmp(&H.P.pat[p].p[k], &H.P.bpat[p].p[k], sizeof(lcs_val)) != 0;
}

static int paint_pat_changed(int p)
{
    return memcmp(&H.P.pat[p], &H.P.bpat[p], sizeof(lcs_pat)) != 0;
}

static void paint_revert(void)
{
    if (H.P.pmode) { /* W925: alle VTs zurueck auf den Spielstand */
        memcpy(H.P.ppat, H.P.pbase, sizeof H.P.ppat);
        paint_pshow(H.P.vt);
        return;
    }
    memcpy(H.P.pat, H.P.bpat, sizeof H.P.pat);
    strcpy_s(H.P.name, sizeof H.P.name, H.P.bname);
    paint_name_to_edit();
}

/* konvexes Vieleck (ohne Kantenglaettung), im Ausschnitt */
static void hpoly(const POINT *p, int n, COLORREF c, int alpha)
{
    int y, i, ymin = p[0].y, ymax = p[0].y;
    for (i = 1; i < n; i++) ymin = min(ymin, (int)p[i].y), ymax = max(ymax, (int)p[i].y);
    for (y = ymin; y < ymax; y++) {
        double xl = 1e9, xr = -1e9;
        const double yc = y + 0.5;
        for (i = 0; i < n; i++) {
            const POINT a = p[i], b = p[(i + 1) % n];
            if ((yc >= a.y && yc < b.y) || (yc >= b.y && yc < a.y)) {
                const double xx = a.x + (yc - a.y) * (double)(b.x - a.x) / (double)(b.y - a.y);
                if (xx < xl) xl = xx;
                if (xx > xr) xr = xx;
            }
        }
        if (xr > xl) hfill((int)(xl + 0.5), y, (int)(xr + 0.5) - (int)(xl + 0.5), 1, c, alpha, 0);
    }
}

/* Camo-Andeutung je Pattern im Rechteck (nur Andeutung, die echte Textur legt das Spiel darueber) */
static void camo_hint(int x, int y, int w, int h, int pi, int sc)
{
    const RECT keep = H.clip;
    RECT r = { x, y, x + w, y + h };
    int i, k;
    IntersectRect(&H.clip, &keep, &r);
    if (pi == 1) { /* URBAN: Bloecke */
        const int b = max(3, sc * 9 / 100);
        for (k = 0; k * b < h; k++)
            for (i = (k & 1); i * b < w; i += 2) hfill(x + i * b, y + k * b, b, b, (k + i) % 4 ? RGB(0, 0, 0) : RGB(255, 255, 255), 26, 0);
    } else if (pi == 2) { /* WOODLAND: Flecken */
        const int g = max(6, sc * 20 / 100), rr = max(3, sc * 8 / 100);
        for (k = 0; k * g < h + g; k++)
            for (i = 0; i * g < w + g; i++)
                hfill(x + i * g + ((k & 1) ? g / 2 : 0) - rr, y + k * g - rr, 2 * rr, 2 * rr, (i + k) & 1 ? RGB(0, 0, 0) : RGB(255, 255, 255),
                      28, rr);
    } else if (pi == 3) { /* DESERT: Baender */
        const int g = max(4, sc * 12 / 100), bh = max(2, sc * 5 / 100);
        for (k = 0; k * g < h; k++) hfill(x, y + k * g, w, bh, RGB(255, 255, 255), 24, 0);
    }
    H.clip = keep;
}

/* eigene, gezeichnete Silhouette (keine Spielgrafik): 300 x 420 Entwurfseinheiten, 15 Flaechen fuer 11 Teile */
static const struct {
    int part, kind; /* kind 0 = Rechteck, 1 = Vieleck (Oberkoerper) */
    int x, y, w, h;
} kShape[] = {
    { 5, 0, 50, 64, 44, 48 },   { 6, 0, 206, 64, 44, 48 },  { 7, 0, 30, 116, 36, 84 },   { 8, 0, 234, 116, 36, 84 },
    { 0, 1, 90, 62, 120, 108 }, { 9, 0, 128, 18, 44, 38 },  { 4, 0, 108, 174, 84, 46 },  { 1, 0, 104, 224, 38, 82 },
    { 1, 0, 158, 224, 38, 82 }, { 2, 0, 98, 310, 46, 70 },  { 2, 0, 156, 310, 46, 70 },  { 10, 0, 108, 318, 26, 40 },
    { 10, 0, 166, 318, 26, 40 }, { 3, 0, 88, 384, 62, 24 }, { 3, 0, 150, 384, 62, 24 },
};

static void mech_draw(int bx, int by, int bw, int bh, int pi, int interactive)
{
    const int sc = min(bw * 100 / 300, bh * 100 / 420), ox = bx + (bw - 300 * sc / 100) / 2, oy = by + (bh - 420 * sc / 100) / 2;
    int i;
#define MX(v) (ox + (v) * sc / 100)
#define MY(v) (oy + (v) * sc / 100)
    for (i = 0; i < (int)(sizeof kShape / sizeof kShape[0]); i++) {
        const int part = kShape[i].part, miss = !paint_has(part);
        const int x = MX(kShape[i].x), y = MY(kShape[i].y), w = kShape[i].w * sc / 100, h = kShape[i].h * sc / 100;
        const COLORREF c = miss ? RGB(0x26, 0x2a, 0x33) : paint_rgb(pi, part);
        const int sel = interactive && H.P.part == part;
        if (kShape[i].kind == 1) { /* Oberkoerper: Sechseck */
            POINT pt[6] = { { MX(100), MY(62) }, { MX(200), MY(62) }, { MX(210), MY(120) },
                            { MX(190), MY(170) }, { MX(110), MY(170) }, { MX(90), MY(120) } };
            hpoly(pt, 6, c, 255);
            if (!miss && pi > 0) camo_hint(MX(104), MY(66), MX(196) - MX(104), MY(166) - MY(66), pi, sc);
            if (sel) {
                int k;
                for (k = 0; k < 6; k++) { /* Umriss als Punkte entlang der Kanten */
                    const POINT a = pt[k], b = pt[(k + 1) % 6];
                    int s, steps = max(abs(b.x - a.x), abs(b.y - a.y));
                    for (s = 0; s <= steps; s++)
                        hfill(a.x + (b.x - a.x) * s / max(1, steps) - 1, a.y + (b.y - a.y) * s / max(1, steps) - 1, 3, 3, HC_SEL, 255, 0);
                }
            }
        } else {
            hfill(x, y, w, h, c, 255, max(2, sc * 6 / 100));
            if (!miss && pi > 0) camo_hint(x, y, w, h, pi, sc);
            if (miss) hdash(x, y, w, h, RGB(0x4a, 0x50, 0x5c));
            else hring(x, y, w, h, RGB(0, 0, 0), 130, max(2, sc * 6 / 100), 1);
            if (sel) hring(x - S(2), y - S(2), w + S(4), h + S(4), HC_SEL, 255, max(3, sc * 7 / 100), S(2));
        }
        if (interactive) {
            char tip[160];
            _snprintf_s(tip, sizeof tip, _TRUNCATE, miss ? LT("gui.hg_p_part_miss") : "%s", lcs_part_name(part), lcs_vt_name(H.P.vt));
            if (kShape[i].kind == 1) /* Oberkoerper: Trefferflaeche zwischen den Schultern */
                hit_add(MX(96), MY(62), MX(204) - MX(96), MY(170) - MY(62), HX_P_SIL, part, 1, tip);
            else
                hit_add(x, y, w, h, HX_P_SIL, part, 1, tip);
        }
    }
#undef MX
#undef MY
}

/* Regler 0..100 mit Verlauf (Farbton/Helligkeit/Saettigung bei den uebrigen Werten des Teils) */
static void slider(int x, int y, int w, int h, int pi, int part, int ch, int en)
{
    int n[3], i;
    const int seg = 24;
    paint_vals(pi, part, n);
    for (i = 0; i < seg; i++) {
        int m[3];
        float f[3];
        m[0] = n[0], m[1] = n[1], m[2] = n[2];
        m[ch] = i * 100 / (seg - 1);
        f[0] = lcs_n2f(m[0]), f[1] = lcs_n2f(m[1]), f[2] = lcs_n2f(m[2]);
        hfill(x + i * w / seg, y + h / 2 - S(4), (i + 1) * w / seg - i * w / seg, S(8), part_rgb(f), en ? 255 : 120, 0);
    }
    hring(x, y + h / 2 - S(5), w, S(10), RGB(0, 0, 0), 140, S(3), 1);
    {
        const int kx = x + n[ch] * (w - S(10)) / 100;
        hfill(kx, y + h / 2 - S(8), S(10), S(16), HC_SEL, en ? 255 : 120, S(3));
        hring(kx, y + h / 2 - S(8), S(10), S(16), RGB(0, 0, 0), 160, S(3), 1);
    }
    hit_add(x, y, w, h, HX_P_SLIDER, part * 3 + ch, en, NULL);
}

static void paint_set(int part, int ch, int v);

/* Regler an der Mausposition (gezogen) */
static void hangar_slider_at(int mx)
{
    const int w = (int)(H.sl_r.right - H.sl_r.left) - S(10);
    if (H.sl_drag < 0 || w <= 0) return;
    paint_set(H.sl_drag / 3, H.sl_drag % 3, ((mx - (int)H.sl_r.left - S(5)) * 100 + w / 2) / w);
}

static void paint_set(int part, int ch, int v)
{
    lcs_val *p;
    if (part < 0 || part >= HG_NPART || ch < 0 || ch > 2) return;
    paint_unfac(H.P.pi, part);
    p = &H.P.pat[H.P.pi].p[part];
    v = v < 0 ? 0 : v > 100 ? 100 : v;
    if (ch == 0) p->h = (uint8_t)v;
    else if (ch == 1) p->l = (uint8_t)v;
    else p->s = (uint8_t)v;
    H.P.part = part;
}

/* W922 N2: Speicher-Knoepfe beider Shops, rechtsbuendig in fester Reihenfolge [Undo last save] [Save as new...] [Save]
 * [Save & apply...]. Hauptknopf (orange) = Save beim eigenen Eintrag, sonst Save as new...; Save & apply... immer
 * sekundaer; Save immer sichtbar (fremde Quelle: aus, Tooltip). draw = 0: nur Breite. */
typedef struct {
    int own, prev, en_new, en_save, en_apply, hx_new, hx_save, hx_apply, us;
    const char *tip_new, *tip_save, *tip_apply;
} shop_btn_t;

static int shop_buttons(int xr, int y, int bh, int draw, const shop_btn_t *b)
{
    const int wu = b->prev ? btn_w(LT("gui.hg_undo_save"), BS_NORMAL) : 0, wn = btn_w(LT("gui.hg_save_new"), BS_PRIMARY),
              ws = btn_w(LT("gui.hg_save"), BS_PRIMARY), wa = btn_w(LT("gui.hg_p_saveapply"), BS_NORMAL);
    const int tot = (wu ? wu + S(16) : 0) + wn + S(8) + ws + S(8) + wa;
    int x = xr - tot;
    if (!draw) return tot;
    if (wu) {
        btn(x, y, wu, bh, LT("gui.hg_undo_save"), HX_UNDOSAVE, b->us, BS_NORMAL, 1, LT("gui.hg_undo_save_tip"));
        x += wu + S(16);
    }
    btn(x, y, wn, bh, LT("gui.hg_save_new"), b->hx_new, 0, b->own ? BS_NORMAL : BS_PRIMARY, b->en_new, b->tip_new);
    x += wn + S(8);
    btn(x, y, ws, bh, LT("gui.hg_save"), b->hx_save, 0, b->own ? BS_PRIMARY : BS_NORMAL, b->en_save, b->tip_save);
    x += ws + S(8);
    btn(x, y, wa, bh, LT("gui.hg_p_saveapply"), b->hx_apply, 0, BS_NORMAL, b->en_apply, b->tip_apply);
    return tot;
}

/* W922 N2: Zeile 2 beider Shops an gleicher Stelle: Herkunfts-Badge (eigener Eintrag), Satz zur Quelle (bearbeitet /
 * wird umbenannt / nur Start), Zaehler; rechts "* Unsaved changes". Umbrochen statt abgeschnitten. Rueckgabe Hoehe. */
static int shop_src_row(int x, int y, int w, int lx, int k_own, const char *sentence, const char *count, int dirty)
{
    char t[1000];
    int bdw = 0, uw = 0, tw;
    if (dirty) uw = htw(HF_SMALL, LT("gui.hg_unsaved")) + S(20);
    if (k_own >= 0) bdw = badge(lx, y + S(5), src_to_o(H.it[k_own].src), NULL, S(160)) + S(8);
    else if (k_own == -2) { /* W925: Pilot-Modus - "Game save" in Blau */
        const int pw = htw(HF_BADGE, LT("gui.hg_pe_badge")) + S(16);
        hfill(lx, y + S(5), pw, S(20), HC_PILBG, 255, S(10));
        hring(lx, y + S(5), pw, S(20), HC_PIL, 255, S(10), 1);
        htext(HF_BADGE, LT("gui.hg_pe_badge"), lx, y + S(5), pw, S(20), HC_PIL, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        bdw = pw + S(8);
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, "%s%s%s", sentence, count && count[0] ? "  \xC2\xB7  " : "", count ? count : "");
    tw = x + w - uw - lx - bdw;
    if (dirty) htext1(HF_SMALL, LT("gui.hg_unsaved"), x + w - uw + S(20), y, uw - S(20), S(30), HC_ACC2);
    return max(S(30), htextw(HF_SMALL, t, lx + bdw, y + S(5), tw, k_own != -1 ? HC_TEXT : HC_MUTED) + S(10));
}

static void view_paint(int x, int y, int w, int h)
{
    static const char *kPatSeg[HG_NPAT];
    const int lw = MulDiv(H.cw, 96, H.dpi), c2 = S(lw >= 1700 ? 520 : lw >= 1400 ? 420 : 360), bh = S(32);
    int hh, ty, tx, c1, gy, gh, yy, k, off, cy, rh = S(40);
    char t[300];
    for (k = 0; k < HG_NPAT; k++) kPatSeg[k] = lcs_pat_name(k);
    if (H.P.copy_to == H.P.pi || H.P.copy_to < 0 || H.P.copy_to >= HG_NPAT) H.P.copy_to = (H.P.pi + 1) % HG_NPAT;
    hh = shop_title(x, y, w, 1, H.P.pmode, LT(H.P.pmode ? "gui.hg_pe_lead_paint" : H.P.skind == HG_K_COL ? "gui.hg_paint_lead_col" : "gui.hg_paint_lead"));
    ty = y + hh;
    if (H.P.pmode) ty = pe_toolbar(x, ty, w, 1, H.rom.ok, LT("gui.hg_pe_norom")); /* W925: Edit pilot */
    else
    /* Werkzeugleiste: Name, Start from, Speicher-Knoepfe wie im Weapon shop (W922 N2: feste Reihenfolge, Undo last save
     * daneben); Zeile 2 an gleicher Stelle: Quelle, Zaehler, ungespeicherte Aenderungen */
    {
        const int k = paint_own_item(), own = k >= 0, dirty = paint_dirty(), ok = H.root[0] != 0;
        const int lw1 = htw(HF_SMALL, LT("gui.hg_dt_name")), lw2 = htw(HF_SMALL, LT("gui.hg_p_start"));
        int bw, nw, dw, avail, np = 0, nparts = 0, p, q;
        char tip[300], sent[600], cnt[200];
        shop_btn_t b;
        if (own && H.P.skind == HG_K_COL) _snprintf_s(tip, sizeof tip, _TRUNCATE, LT("gui.hg_p_save_col_tip"), lcs_pat_name(H.P.spat));
        else strcpy_s(tip, sizeof tip, LT("gui.hg_p_save_liv_tip"));
        memset(&b, 0, sizeof b);
        b.own = own, b.prev = own && hg_coll_has_prev(H.root, &H.it[k]), b.us = HG_US_PAINT;
        b.en_new = ok, b.en_save = own && ok && dirty, b.en_apply = ok && !H.ro;
        b.hx_new = HX_P_SAVENEW, b.hx_save = HX_P_SAVE, b.hx_apply = HX_P_SAVEAPPLY;
        b.tip_new = LT("gui.hg_p_save_new_tip");
        b.tip_save = !own ? LT("gui.hg_save_ro") : !dirty ? LT("gui.hg_save_nochange") : tip;
        b.tip_apply = LT(own ? "gui.hg_saveapply_own_tip" : "gui.hg_saveapply_tip");
        bw = shop_buttons(x + w, ty, bh, 0, &b);
        avail = w - bw - lw1 - lw2 - S(56);
        nw = min(S(220), max(S(140), avail * 2 / 5));
        dw = max(S(120), min(S(320), avail - nw));
        tx = x;
        htext1(HF_SMALL, LT("gui.hg_dt_name"), tx, ty, lw1 + S(4), bh, HC_MUTED);
        tx += lw1 + S(8);
        editbox(tx, ty, nw, bh, H.P.name, NULL, H.ed_pname, &H.ed_pname_r, &H.ed_pname_on, 0);
        tx += nw + S(16);
        htext1(HF_SMALL, LT("gui.hg_p_start"), tx, ty, lw2 + S(4), bh, HC_MUTED);
        tx += lw2 + S(8);
        dropdown(tx, ty, dw, bh, H.P.start, HX_P_START, 0, 1);
        shop_buttons(x + w, ty, bh, 1, &b);
        ty += bh + S(10);
        if (own && strcmp(H.P.name, H.it[k].e.name))
            _snprintf_s(sent, sizeof sent, _TRUNCATE, LT("gui.hg_src_rename"), H.it[k].e.name, H.P.name);
        else if (own && H.P.skind == HG_K_COL)
            _snprintf_s(sent, sizeof sent, _TRUNCATE, LT("gui.hg_src_own_col"), H.it[k].e.name, lcs_pat_name(H.P.spat));
        else if (own) _snprintf_s(sent, sizeof sent, _TRUNCATE, LT("gui.hg_src_own_liv"), H.it[k].e.name);
        else _snprintf_s(sent, sizeof sent, _TRUNCATE, LT("gui.hg_src_ro"), H.P.start);
        for (p = 0; p < HG_NPAT; p++) {
            int any = 0;
            for (q = 0; q < HG_NPART; q++) any += paint_part_changed(p, q);
            nparts += any;
            np += any > 0;
        }
        cnt[0] = 0;
        if (nparts) _snprintf_s(cnt, sizeof cnt, _TRUNCATE, LT("gui.hg_p_count"), nparts, np);
        { /* W925: wohin gespeichert wird */
            char s2[700];
            _snprintf_s(s2, sizeof s2, _TRUNCATE, LT("gui.hg_ce_dest"), sent);
            ty += shop_src_row(x, ty, w, x, k, s2, cnt, dirty) + S(10);
        }
    }
    gy = ty;
    gh = y + h - gy;
    c1 = w - c2 - S(16);
    /* links: Patterns, Werkzeuge, Teile */
    hcard(x, gy, c1, gh);
    yy = gy + S(12);
    {
        const int segw = (c1 - S(24)) / HG_NPAT;
        for (k = 0; k < HG_NPAT; k++) {
            const int on = H.P.pi == k, hot = is_hot(HX_P_PAT, k), sx = x + S(12) + k * segw;
            const int off_s = H.P.skind == HG_K_COL && k != H.P.spat; /* W922 N2: nicht Teil des Schemas */
            hfill(sx, yy, segw - (k < 3 ? 0 : 0), bh, on ? HC_PANEL2 : hot ? HC_HOVER : HC_INPUT, 255, 0);
            if (on) hline(sx, yy + bh - S(2), segw, S(2), HC_ACC);
            htext(HF_SMALL, kPatSeg[k], sx, yy, segw, bh, off_s ? HC_DIM : on ? HC_TEXT : HC_MUTED, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            if (paint_pat_changed(k)) hdot(sx + segw - S(14), yy + S(5), HC_ACC2, on ? HC_PANEL2 : HC_INPUT);
            if (off_s) {
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_p_notscheme"), lcs_pat_name(H.P.spat));
                hit_add(sx, yy, segw, bh, HX_P_PAT, k, 1, t);
            } else {
                hit_add(sx, yy, segw, bh, HX_P_PAT, k, 1, NULL);
            }
        }
        hring(x + S(12), yy, segw * HG_NPAT, bh, HC_LINE, 255, S(7), 1);
        yy += bh + S(10);
    }
    {
        int bx = x + S(12);
        const int b1 = btn_w(LT("gui.hg_p_all"), BS_NORMAL), b2 = btn_w(LT("gui.hg_p_resetpat"), BS_NORMAL),
                  b4 = btn_w(LT("gui.hg_p_copy"), BS_NORMAL);
        btn(bx, yy, b1, S(30), LT("gui.hg_p_all"), HX_P_ALL, 0, BS_NORMAL, 1, NULL);
        bx += b1 + S(6);
        btn(bx, yy, b2, S(30), LT("gui.hg_p_resetpat"), HX_P_RESETPAT, 0, BS_NORMAL, 1, NULL);
        bx = x + c1 - S(12) - b4;
        btn(bx, yy, b4, S(30), LT("gui.hg_p_copy"), HX_P_COPY, 0, BS_NORMAL, H.P.copy_to != H.P.pi, NULL);
        bx -= S(156);
        dropdown(bx, yy, S(150), S(30), lcs_pat_name(H.P.copy_to), HX_P_COPYTO, 0, 1);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_p_copyfrom"), lcs_pat_short(H.P.pi));
        htext(HF_TINY, t, bx - S(130), yy, S(124), S(30), HC_DIM, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        yy += S(40);
    }
    /* Tabelle: Teil, Farbe, H, L, S, Werkzeuge */
    {
        const int cpart = S(130), csw = S(64), ctool = S(186), csl = (c1 - S(24) - cpart - csw - ctool) / 3, tx0 = x + S(12);
        htext1(HF_MINI, LT("gui.hg_p_th_part"), tx0, yy, cpart, S(20), HC_MUTED);
        htext1(HF_MINI, LT("gui.hg_p_th_color"), tx0 + cpart, yy, csw, S(20), HC_MUTED);
        htext1(HF_MINI, LT("gui.hg_p_th_h"), tx0 + cpart + csw, yy, csl, S(20), HC_MUTED);
        htext1(HF_MINI, LT("gui.hg_p_th_l"), tx0 + cpart + csw + csl, yy, csl, S(20), HC_MUTED);
        htext1(HF_MINI, LT("gui.hg_p_th_s"), tx0 + cpart + csw + 2 * csl, yy, csl, S(20), HC_MUTED);
        htext(HF_MINI, LT("gui.hg_p_th_tools"), tx0 + c1 - S(24) - ctool, yy, ctool, S(20), HC_MUTED, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        yy += S(22);
        hline(tx0, yy, c1 - S(24), 1, HC_LINE);
        {
            const int nh = note_h(LT("gui.hg_p_note"), c1 - S(24));
            const int th = gy + gh - S(12) - nh - S(8) - (yy + S(2));
            off = scroll_begin(SR_PTAB, x + S(4), yy + S(2), c1 - S(8), max(S(60), th));
            cy = yy + S(2) - off;
            for (k = 0; k < HG_NPART; k++) {
                const int ry = cy + k * rh, miss = !paint_has(k), sel = H.P.part == k;
                int n[3], ch;
                char vt[16];
                if (sel) hfill(x + S(6), ry, c1 - S(12), rh, HC_ROWSEL, 255, 0);
                hit_add(x + S(6), ry, cpart - S(4), rh, HX_P_ROW, k, 1, NULL);
                htext1(HF_SEMI, lcs_part_name(k), tx0, ry + (miss ? S(2) : 0), cpart - S(14), miss ? S(20) : rh, miss ? HC_DIM : HC_TEXT);
                if (paint_part_changed(H.P.pi, k)) hdot(tx0 + cpart - S(14), ry + rh / 2 - S(5), HC_ACC2, sel ? HC_ROWSEL : HC_PANEL);
                if (miss) {
                    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_p_noton"), lcs_vt_name(H.P.vt));
                    htext1(HF_MINI, t, tx0, ry + S(20), cpart, S(16), HC_DIM);
                }
                hfill(tx0 + cpart, ry + S(8), csw - S(12), rh - S(16), paint_rgb(H.P.pi, k), miss ? 110 : 255, S(4));
                if (H.P.pat[H.P.pi].p[k].fac) hdash(tx0 + cpart, ry + S(8), csw - S(12), rh - S(16), RGB(0x8a, 0x93, 0xa3));
                else hring(tx0 + cpart, ry + S(8), csw - S(12), rh - S(16), RGB(0, 0, 0), 120, S(4), 1);
                hit_add(tx0 + cpart, ry + S(4), csw - S(12), rh - S(8), HX_P_SWATCH, k, !H.ro, LT("gui.hg_p_swatch_tip"));
                paint_vals(H.P.pi, k, n);
                for (ch = 0; ch < 3; ch++) {
                    const int sx = tx0 + cpart + csw + ch * csl;
                    slider(sx, ry + S(4), csl - S(48), rh - S(8), H.P.pi, k, ch, 1);
                    _snprintf_s(vt, sizeof vt, _TRUNCATE, "%d", n[ch]);
                    hfill(sx + csl - S(44), ry + S(10), S(36), rh - S(20), HC_INPUT, 255, S(4));
                    hring(sx + csl - S(44), ry + S(10), S(36), rh - S(20), HC_LINE, 255, S(4), 1);
                    htext(HF_TINY, vt, sx + csl - S(44), ry + S(10), S(32), rh - S(20), H.P.pat[H.P.pi].p[k].fac ? HC_DIM : HC_MUTED,
                          DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
                }
                {
                    int bx = tx0 + c1 - S(24) - ctool;
                    const int mw = S(58);
                    btn(bx, ry + S(6), mw, rh - S(12), LT("gui.hg_p_cpart"), HX_P_CPART, k, BS_MINI, 1, NULL);
                    btn(bx + mw + S(6), ry + S(6), mw, rh - S(12), LT("gui.hg_p_ppart"), HX_P_PPART, k, BS_MINI, H.P.has_clip, NULL);
                    btn(bx + 2 * (mw + S(6)), ry + S(6), mw, rh - S(12), LT("gui.hg_p_rpart"), HX_P_RPART, k, BS_MINI,
                        !H.P.pat[H.P.pi].p[k].fac, LT("gui.hg_p_rpart_tip"));
                }
                hline(tx0, ry + rh - 1, c1 - S(24), 1, HC_LINE2);
            }
            scroll_end(SR_PTAB, HG_NPART * rh + S(4));
            note(x + S(12), gy + gh - S(12) - nh, c1 - S(24), nh, LT("gui.hg_p_note"), 0);
        }
    }
    /* rechts: Vorschau */
    {
        const int px = x + c1 + S(16);
        int n = 0, bw2, sy, mh;
        hcard(px, gy, c2, gh);
        for (k = 0; k < HG_NPART; k++) n += paint_has(k);
        yy = gy + S(12);
        bw2 = htw(HF_SEMI, LT(H.P.pmode ? "gui.hg_pe_vt" : "gui.hg_p_prevon")); /* W925: Pilot - der bearbeitete VT */
        htext1(HF_SEMI, LT(H.P.pmode ? "gui.hg_pe_vt" : "gui.hg_p_prevon"), px + S(12), yy, bw2 + S(4), S(32), HC_TEXT);
        dropdown(px + S(20) + bw2, yy, S(170), S(32), lcs_vt_name(H.P.vt), HX_P_VT, 0, 1);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_p_nparts"), n);
        if (htw(HF_TINY, t) <= c2 - S(210) - bw2) {
            htext1(HF_TINY, t, px + S(198) + bw2, yy, c2 - S(210) - bw2, S(32), HC_DIM);
            yy += S(42);
        } else { /* W922 N2: schmal (1366, DE) - eigene Zeile statt abgeschnitten */
            htext1(HF_TINY, t, px + S(12), yy + S(34), c2 - S(24), S(20), HC_DIM);
            yy += S(60);
        }
        {
            const int nh = note_h(LT("gui.hg_p_rough"), c2 - S(24)), tw = (c2 - S(24) - 3 * S(6)) / 4, thh = tw * 420 / 300 + S(18);
            mh = gy + gh - S(12) - nh - S(8) - thh - S(10) - yy;
            hfill(px + S(12), yy, c2 - S(24), mh, RGB(0x1d, 0x22, 0x2d), 255, S(8));
            mech_draw(px + S(22), yy + S(10), c2 - S(44), mh - S(20), H.P.pi, 1);
            sy = yy + mh + S(10);
            for (k = 0; k < HG_NPAT; k++) {
                const int tx2 = px + S(12) + k * (tw + S(6));
                hfill(tx2, sy, tw, thh, HC_INPUT, 255, S(6));
                hring(tx2, sy, tw, thh, k == H.P.pi ? HC_SEL : HC_LINE, 255, S(6), k == H.P.pi ? S(2) : 1);
                mech_draw(tx2 + S(4), sy + S(4), tw - S(8), thh - S(22), k, 0);
                htext(HF_MINI, lcs_pat_short(k), tx2, sy + thh - S(17), tw, S(16), HC_DIM, DT_CENTER | DT_SINGLELINE);
                hit_add(tx2, sy, tw, thh, HX_P_THUMB, k, 1, NULL);
            }
            note(px + S(12), gy + gh - S(12) - nh, c2 - S(24), nh, LT("gui.hg_p_rough"), 0);
        }
    }
}

/* Weapon shop (2d): Waffensaetze Platz fuer Platz zusammenstellen - Regel und Pruefung kommen aus loc_wpreset_rule.h
 * (lwp_build, dieselbe Stelle wie der Client); hier nur der Platzhalter */
/* ------------------------------------------------------------------ Weapon shop (2d) */
/* VTs mit Waffensaetzen in Spielreihenfolge */
static int ws_vts(int *out)
{
    int all[32], n = vt_list(all), i, k = 0;
    lwp_vt v;
    for (i = 0; i < n; i++)
        if (hg_ws_vt(all[i], &v)) out[k++] = all[i];
    if (!H.rom.ok) /* ohne Werkstabelle: alle VTs der Regeltabelle */
        for (k = 0, i = 0; i < 32; i++)
            if (hg_ws_vt(i, &v)) out[k++] = i;
    return k;
}

static const char *ws_wname(int slot, uint8_t id)
{
    const char *n;
    if (slot == 6) return LT(id == 0 ? "gui.hg_tank1" : id == 1 ? "gui.hg_tank2" : "gui.hg_tank0");
    if (id == LWP_NONE) return LT("gui.hg_w_empty");
    n = lwj_weapon_name(slot >= 3, id);
    return n ? n : "?";
}

static uint8_t ws_val(const lwp_entry *e, int slot)
{
    return slot < 6 ? e->w[slot] : e->tank;
}

static void ws_setval(lwp_entry *e, int slot, uint8_t v)
{
    if (slot < 6) e->w[slot] = v;
    else e->tank = v;
}

/* Quelle in einen Satz-Speicher: Werk (src 1), Pilot (2+i), Sammlungseintrag (100+i). Ungueltige Saetze -> ok 0. */
static int ws_load(int src, lwp_entry e[32][3], uint8_t ok[32][3], uint8_t has[32][3], char *label, size_t lcap)
{
    int vt, t, i;
    for (vt = 0; vt < 32; vt++)
        for (t = 0; t < 3; t++) hg_ws_factory(vt, t, &e[vt][t]), ok[vt][t] = 1, has[vt][t] = 0; /* W922: Werk = nichts weicht ab */
    if (src == 1) {
        strcpy_s(label, lcap, LT("gui.hg_w_factory"));
        return 1;
    }
    if (src >= 2 && src < 100) {
        const int pi = src - 2;
        if (pi >= H.ctx.np || !H.ctx.p[pi].d) return 0;
        for (vt = 0; vt < 32; vt++) {
            lwp_entry r[3];
            int k[3];
            lwp_vt v;
            if (!hg_ws_vt(vt, &v)) continue;
            hg_sets_read(H.ctx.p[pi].d, vt, r, k);
            for (t = 0; t < 3; t++) {
                if (!k[t]) {
                    ok[vt][t] = 0;
                    continue;
                }
                r[t].vt = (uint8_t)vt, r[t].type = (uint8_t)t;
                has[vt][t] = !hg_ws_same(&r[t], &e[vt][t]); /* e = Werk: nur Abweichungen kommen ins Pack */
                e[vt][t] = r[t];
            }
        }
        _snprintf_s(label, lcap, _TRUNCATE, LT("gui.hg_w_from_pilot"), H.ctx.p[pi].name);
        return 1;
    }
    if (src >= 100 && src - 100 < H.ni) {
        static lwj_doc_t d;
        const hg_item_t *it = &H.it[src - 100];
        if (it->kind != HG_K_WS || hg_coll_load_ws(H.root, H.incl[0] ? H.incl : NULL, it, &d) != 0) return 0;
        for (i = 0; i < d.n; i++) {
            const lwp_entry *x = &d.e[i];
            if (x->vt >= 32 || x->type > 2) continue;
            if (hg_ws_check(x, NULL) != HG_WS_OK) {
                ok[x->vt][x->type] = 0;
                continue;
            }
            e[x->vt][x->type] = *x;
            has[x->vt][x->type] = 1;
        }
        strcpy_s(label, lcap, it->e.name);
        return 1;
    }
    return 0;
}

/* W922: Name im Textfeld der Werkzeugleiste zeigen */
static void ws_name_to_edit(void)
{
    if (H.ed_wname) {
        wchar_t w[200];
        H.in_edit_sync = 1;
        u8_to_w(H.W.name, w, 200);
        SetWindowTextW(H.ed_wname, w);
        H.in_edit_sync = 0;
    }
}

static void ws_start(int src)
{
    static uint8_t ok[32][3];
    int vt, t, own = 0;
    char label[100];
    lwp_vt v;
    if (!ws_load(src, H.W.e, ok, H.W.has, label, sizeof label)) return;
    if (src >= 100) own = hg_coll_own(&H.it[src - 100]);
    /* W922: Quelle = Basis fuer "Only my changes"; eigener Eintrag: seine Saetze bleiben drin (bin), Save ueberschreibt ihn */
    for (vt = 0; vt < 32; vt++)
        for (t = 0; t < 3; t++) {
            H.W.bad[vt][t] = !ok[vt][t];
            H.W.base[vt][t] = H.W.e[vt][t];
            H.W.bsrc[vt][t] = (uint8_t)(src < 100 ? ok[vt][t] && hg_ws_vt(vt, &v) : H.W.has[vt][t]);
            H.W.bin[vt][t] = (uint8_t)(own && H.W.bsrc[vt][t]);
            H.W.drop[vt][t] = 0;
        }
    if (own) strcpy_s(H.W.sref, sizeof H.W.sref, H.it[src - 100].ref);
    else H.W.sref[0] = 0;
    _snprintf_s(H.W.start, sizeof H.W.start, _TRUNCATE, "%s", label);
    if (src >= 100) { /* fremd (Mod, mitgeliefert): nur Startpunkt -> Namensvorschlag "Copy of ..." */
        const hg_item_t *it = &H.it[src - 100];
        if (own) strcpy_s(H.W.name, sizeof H.W.name, it->e.name);
        else _snprintf_s(H.W.name, sizeof H.W.name, _TRUNCATE, LT("gui.hg_p_copy_of"), it->e.name);
    } else if (src >= 2) {
        _snprintf_s(H.W.name, sizeof H.W.name, _TRUNCATE, LT("gui.hg_w_name_pilot"), H.ctx.p[src - 2].name);
    }
    hg_u8_cut(H.W.name, 80);
    memcpy(H.W.hbase, H.W.has, sizeof H.W.hbase);
    strcpy_s(H.W.bname, sizeof H.W.bname, H.W.name);
    ws_name_to_edit();
}

static void ws_open_default(void)
{
    int vts[32];
    memset(&H.W, 0, sizeof H.W);
    ws_start(1); /* Werk: Basis = Werk, alle Typen gehoeren zur Quelle */
    H.W.vt = ws_vts(vts) > 0 ? vts[0] : 0;
    strcpy_s(H.W.name, sizeof H.W.name, LT("gui.hg_w_myname"));
    strcpy_s(H.W.bname, sizeof H.W.bname, H.W.name);
    strcpy_s(H.W.start, sizeof H.W.start, LT("gui.hg_w_factory"));
}

/* ---- W922: was ins Pack kommt ----
 * Only my changes (Standard): VT-Granularitaet - ein VT, an dem etwas gegenueber der Quelle geaendert ist, kommt mit
 * TYPE A/B/C so, wie der Shop sie zeigt; ungeaenderte VTs bleiben draussen, ausser sie gehoeren zum eigenen Eintrag, der
 * gerade bearbeitet wird (bin, dann genau seine Saetze). Zurueckgesetzte Typen (drop) bleiben immer draussen.
 * Whole configuration: wie bisher alles, was vom Werk abweicht bzw. aus dem Eintrag kommt (has). */
static int ws_differs(int vt, int t)
{
    return !hg_ws_same(&H.W.e[vt][t], &H.W.base[vt][t]);
}

static int ws_vt_mine(int vt) /* VT mit eigenen Aenderungen gegenueber der Quelle */
{
    int t;
    for (t = 0; t < 3; t++)
        if (!H.W.drop[vt][t] && ws_differs(vt, t)) return 1;
    return 0;
}

static int ws_vt_kept(int vt) /* VT des eigenen Eintrags, nicht entfernt */
{
    int t;
    for (t = 0; t < 3; t++)
        if (H.W.bin[vt][t] && !H.W.drop[vt][t]) return 1;
    return 0;
}

static int ws_in(int vt, int t)
{
    int mine;
    if (vt < 0 || vt >= 32 || t < 0 || t > 2) return 0;
    if (H.W.whole) return H.W.has[vt][t];
    if (H.W.drop[vt][t]) return 0;
    mine = ws_vt_mine(vt);
    return mine || H.W.bin[vt][t];
}

static int ws_vt_in(int vt)
{
    return ws_in(vt, 0) || ws_in(vt, 1) || ws_in(vt, 2);
}

/* Saetze im Pack; nvt = VTs im Pack, nmine = davon mit eigenen Aenderungen */
static int ws_count(int *nvt, int *nmine)
{
    int vt, t, n = 0, v = 0, m = 0;
    for (vt = 0; vt < 32; vt++) {
        int any = 0;
        for (t = 0; t < 3; t++) any += ws_in(vt, t);
        n += any;
        v += any > 0;
        m += any > 0 && ws_vt_mine(vt);
    }
    if (nvt) *nvt = v;
    if (nmine) *nmine = m;
    return n;
}

/* Quelle = eigener Sammlungs-Eintrag, den es noch gibt: Index, sonst -1 */
static int ws_own_item(void)
{
    const int k = H.W.sref[0] ? item_find(H.W.sref) : -1;
    return k >= 0 && hg_coll_own(&H.it[k]) ? k : -1;
}

/* Pack aus der Werkstatt (nur Saetze "im Pack"); -1 = ein Satz ungueltig (nichts gebaut), 0 = ok */
static int ws_doc(lwj_doc_t *d, int *bad_vt, int *bad_t)
{
    int vt, t;
    memset(d, 0, sizeof *d);
    strcpy_s(d->name, sizeof d->name, H.W.name);
    for (vt = 0; vt < 32; vt++)
        for (t = 0; t < 3; t++) {
            if (!ws_in(vt, t)) continue;
            H.W.e[vt][t].vt = (uint8_t)vt, H.W.e[vt][t].type = (uint8_t)t;
            if (hg_ws_check(&H.W.e[vt][t], NULL) != HG_WS_OK) {
                if (bad_vt) *bad_vt = vt, *bad_t = t;
                return -1;
            }
            if (d->n < LWJ_MAXSETS) d->e[d->n++] = H.W.e[vt][t];
        }
    return 0;
}

/* erster Satz, der gegen die Regeln verstoesst (R1: Speichern gesperrt), 0 = alle gueltig */
static int ws_first_bad(int *bvt, int *bt)
{
    int vt, t;
    for (vt = 0; vt < 32; vt++)
        for (t = 0; t < 3; t++) {
            lwp_entry e;
            if (H.W.pmode ? !ws_differs(vt, t) : !ws_in(vt, t)) continue; /* W925: Pilot - die Saetze, die geschrieben werden */
            e = H.W.e[vt][t];
            e.vt = (uint8_t)vt, e.type = (uint8_t)t;
            if (hg_ws_check(&e, NULL) != HG_WS_OK) {
                *bvt = vt, *bt = t;
                return 1;
            }
        }
    return 0;
}

/* Zeile "was ins Pack kommt" (Weapon shop unten, Speichern-Dialog) */
static void ws_count_text(int npk, int nvt, int nmine, char *t, size_t cap)
{
    if (H.W.whole) _snprintf_s(t, cap, _TRUNCATE, LT("gui.hg_w_count"), npk, nvt);
    else if (ws_own_item() >= 0) { /* W922 N2: geaendert / dazu / entfernt gegenueber dem Eintrag */
        int vt, ch = 0, add = 0, rm = 0;
        (void)nmine;
        for (vt = 0; vt < 32; vt++) {
            const int bin = H.W.bin[vt][0] || H.W.bin[vt][1] || H.W.bin[vt][2], in = ws_vt_in(vt), mine = ws_vt_mine(vt);
            ch += in && mine && bin;
            add += in && mine && !bin;
            rm += bin && !in;
        }
        if (!ch && !add && !rm) _snprintf_s(t, cap, _TRUNCATE, LT("gui.hg_w_count_item"), nvt);
        else _snprintf_s(t, cap, _TRUNCATE, LT("gui.hg_w_count_own"), nvt, ch, add, rm);
    }
    else if (nvt) _snprintf_s(t, cap, _TRUNCATE, LT("gui.hg_w_count_mine"), nvt);
    else strcpy_s(t, cap, LT("gui.hg_w_count_none"));
}

/* Nach dem Speichern: der gespeicherte Eintrag ist die neue Quelle (weitere Saves ueberschreiben ihn). Die Anzeige bleibt. */
static void ws_rebase(const char *ref, const char *label)
{
    static uint8_t in[32][3];
    int vt, t;
    for (vt = 0; vt < 32; vt++)
        for (t = 0; t < 3; t++) in[vt][t] = (uint8_t)ws_in(vt, t);
    for (vt = 0; vt < 32; vt++)
        for (t = 0; t < 3; t++) {
            H.W.base[vt][t] = H.W.e[vt][t];
            H.W.bin[vt][t] = H.W.has[vt][t] = in[vt][t];
            H.W.bsrc[vt][t] = (uint8_t)(H.W.bsrc[vt][t] || in[vt][t]);
            H.W.drop[vt][t] = H.W.bad[vt][t] = 0;
        }
    strcpy_s(H.W.sref, sizeof H.W.sref, ref);
    _snprintf_s(H.W.start, sizeof H.W.start, _TRUNCATE, "%s", label);
    memcpy(H.W.hbase, H.W.has, sizeof H.W.hbase);
    strcpy_s(H.W.bname, sizeof H.W.bname, label);
}

/* W922 N2: ungespeicherte Aenderungen gegenueber Start/letztem Speichern (Saetze, Entfernte, Ganze Konfiguration; beim
 * eigenen Eintrag auch der Name = Umbenennen) */
static int ws_dirty(void)
{
    int vt, t;
    for (vt = 0; vt < 32; vt++)
        for (t = 0; t < 3; t++)
            if (ws_differs(vt, t) || (H.W.drop[vt][t] && H.W.bin[vt][t]) || (H.W.whole && H.W.has[vt][t] != H.W.hbase[vt][t]))
                return 1;
    return ws_own_item() >= 0 && strcmp(H.W.name, H.W.bname) != 0;
}

/* Verwerfen: zurueck auf den Stand beim Start/letzten Speichern */
static void ws_revert(void)
{
    memcpy(H.W.e, H.W.base, sizeof H.W.e);
    memcpy(H.W.has, H.W.hbase, sizeof H.W.has);
    memset(H.W.drop, 0, sizeof H.W.drop);
    strcpy_s(H.W.name, sizeof H.W.name, H.W.bname);
    ws_name_to_edit();
}

/* ---- W925 HANGAR-PILOT-EDIT: Weapon shop im Modus "Edit pilot" ----
 * Quelle (base) = Saetze im Spielstand des Piloten; geschrieben wird jeder Satz, der davon abweicht (auch "Reset type" =
 * Werks-Satz). "Only my changes / Whole configuration" gibt es hier nicht (kein Pack). */
static int ws_pil(void) /* Index des Piloten (Daten lesbar), -1 = kein Pilot-Modus oder Pilot verschwunden */
{
    const int pi = H.W.pmode ? pilot_by_rel(H.W.prel) : -1;
    return pi >= 0 && H.ctx.p[pi].d ? pi : -1;
}

static void ws_pilot_open(int pi, int vt, int type)
{
    const hg_pilot_t *pl = &H.ctx.p[pi];
    int v;
    if (pi < 0 || pi >= H.ctx.np || !pl->d) return;
    H.W.pundo[0] = 0;
    ws_start(2 + pi); /* Saetze des Spielstands = Basis */
    H.W.whole = 0;
    H.W.pmode = 1;
    wcscpy_s(H.W.prel, 160, pl->rel);
    H.W.pfnv = pl->fnv;
    for (v = 0; v < 32; v++) H.W.phash[v] = hg_sets_hash(pl->d, v);
    if (vt >= 0 && vt < 32) H.W.vt = vt;
    H.W.type = type >= 0 && type < 3 ? type : 0;
    pilot_label(pi, H.W.name, sizeof H.W.name);
    strcpy_s(H.W.bname, sizeof H.W.bname, H.W.name);
    strcpy_s(H.W.start, sizeof H.W.start, H.W.name);
    ws_name_to_edit();
}

static int ws_pvt_changed(int vt)
{
    return ws_differs(vt, 0) || ws_differs(vt, 1) || ws_differs(vt, 2);
}

static int ws_pcount(int *nvt) /* geaenderte Saetze; nvt = betroffene VTs */
{
    int vt, t, n = 0, m = 0;
    for (vt = 0; vt < 32; vt++) {
        int any = 0;
        for (t = 0; t < 3; t++) any += ws_differs(vt, t);
        n += any;
        m += any > 0;
    }
    if (nvt) *nvt = m;
    return n;
}

static void ws_reason(const lwp_entry *e, char *t, size_t cap)
{
    int slot;
    const int c = hg_ws_check(e, &slot);
    static const char *const kSlot[HG_WS_SLOTS] = { "gui.hg_w_m1", "gui.hg_w_m2", "gui.hg_w_m3", "gui.hg_w_s1", "gui.hg_w_s2",
                                                    "gui.hg_w_s3", "gui.hg_w_tank" };
    if (c == HG_WS_OK) strcpy_s(t, cap, LT("gui.hg_w_valid"));
    else if (c == HG_WS_FIXED) _snprintf_s(t, cap, _TRUNCATE, LT("gui.hg_w_why_fixed"), LT(kSlot[slot]), lcs_vt_name(e->vt));
    else if (c == HG_WS_EMPTY1) _snprintf_s(t, cap, _TRUNCATE, LT("gui.hg_w_why_empty"), LT(kSlot[slot]));
    else if (c == HG_WS_TANK) _snprintf_s(t, cap, _TRUNCATE, LT("gui.hg_w_why_tank"), lcs_vt_name(e->vt));
    else if (slot >= 0) _snprintf_s(t, cap, _TRUNCATE, LT("gui.hg_w_why_na"), ws_wname(slot, ws_val(e, slot)), lcs_vt_name(e->vt), LT(kSlot[slot]));
    else _snprintf_s(t, cap, _TRUNCATE, LT("gui.hg_w_why_vt"), lcs_vt_name(e->vt));
}

/* Waffen des Spiels, die dieser VT auf keinem freien Platz nehmen kann (Erklaerung "Not allowed on <VT>") */
static void ws_blocked(int vt, int sub, char *t, size_t cap)
{
    uint8_t ids[LWP_LIST_MAX], seen[LWP_LIST_MAX];
    const int nmax = sub ? LWP_NSUB : LWP_NMAIN;
    int s, k, n, any = 0;
    size_t o = 0;
    lwp_vt v;
    memset(seen, 0, sizeof seen);
    t[0] = 0;
    if (!hg_ws_vt(vt, &v)) return;
    for (s = sub ? 3 : 0; s < (sub ? 6 : 3); s++) {
        n = hg_ws_options(vt, s, ids, LWP_LIST_MAX);
        for (k = 0; k < n; k++)
            if (ids[k] < LWP_LIST_MAX) seen[ids[k]] = 1;
    }
    for (k = 0; k < nmax && o < cap; k++) {
        const char *nm = lwj_weapon_name(sub, (uint8_t)k);
        if (seen[k] || !nm || !strcmp(nm, "- - -")) continue;
        o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "%s%s", any ? ", " : "", nm);
        any = 1;
    }
}

static void ws_set_block(int x, int y, int w, const lwp_entry *e, int ok, int *yo)
{
    char t[400];
    ws_line(e, ok, t, sizeof t, 0);
    htext1(HF_TINY, t, x, y, w, S(18), ok ? HC_TEXT : HC_WARN);
    if (ok) {
        ws_line(e, ok, t, sizeof t, 1);
        htext1(HF_TINY, t, x, y + S(18), w, S(18), HC_MUTED);
    }
    *yo = y + S(38);
}

/* ---- W925 HANGAR-PILOT-EDIT: Kopf und Werkzeugleiste der Shops im Modus "Edit pilot" ----
 * Kopf: Titel, direkt daneben der Umschalter "Edit pilot | Make collection item" (Pilot blau, Sammlung orange), rechts
 * ggf. die Farbanzeige; die Einleitung sagt, wohin gespeichert wird. Rueckgabe Hoehe. */
static int shop_title(int x, int y, int w, int shop, int pmode, const char *lead)
{
    static const char *seg_t[2];
    const char *title = LT(shop ? "gui.hg_tab_paint" : "gui.hg_tab_weapon");
    const int id = shop ? HX_P_PMODE : HX_W_PMODE, sh = S(34);
    int lw = 0, tw, sx, cx, tot = 0, i, h, ww;
    seg_t[0] = LT("gui.hg_pe_mode_pilot");
    seg_t[1] = LT("gui.hg_pe_mode_coll");
    if (shop) lw = look_switch(x + w, y - S(2), sh) + S(16);
    tw = htw(HF_H2, title);
    htext1(HF_H2, title, x, y, min(tw + S(4), w - lw), S(28), HC_TEXT);
    /* 17.12. (Nutzer): Auswahl klar als "woran ich arbeite" - Beschriftung davor, gewaehlter Teil voll eingefaerbt
     * (Pilot blau, Sammlung orange), nicht gewaehlter wie ein normaler Knopf */
    ww = htw(HF_SMALL, LT("gui.hg_pe_working"));
    htext1(HF_SMALL, LT("gui.hg_pe_working"), x + tw + S(20), y - S(1), ww + S(4), sh, HC_MUTED);
    sx = x + tw + S(20) + ww + S(10);
    for (i = 0; i < 2; i++) tot += htw(HF_SEMI, seg_t[i]) + S(32);
    hfill(sx, y - S(1), tot, sh, HC_PANEL2, 255, S(7));
    for (cx = sx, i = 0; i < 2; i++) {
        const int sw = htw(HF_SEMI, seg_t[i]) + S(32), on = (i == 0) == (pmode != 0), hot = is_hot(id, i);
        COLORREF tc = HC_MUTED;
        if (on) {
            hfill(cx, y - S(1), sw, sh, i == 0 ? HC_PIL : HC_ACC, 255, S(7));
            tc = i == 0 ? RGB(0xff, 0xff, 0xff) : RGB(0x1a, 0x12, 0x05);
        } else if (hot) {
            hfill(cx, y - S(1), sw, sh, HC_HOVER, 255, S(7));
            tc = HC_TEXT;
        }
        htext(HF_SEMI, seg_t[i], cx, y - S(1), sw, sh, tc, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        hit_add(cx, y - S(1), sw, sh, id, i, 1, LT(i == 0 ? "gui.hg_pe_mode_pilot_tip" : "gui.hg_pe_mode_coll_tip"));
        cx += sw;
    }
    hring(sx, y - S(1), tot, sh, HC_LINE, 255, S(7), 1);
    h = htextw(HF_SMALL, lead, x, y + S(32), w, HC_MUTED);
    return S(32) + h + S(14);
}

/* Knoepfe rechts: [Undo last save] [Export to collection...] [Save to pilot]. Rueckgabe Gesamtbreite */
static int pe_buttons(int xr, int y, int bh, int draw, int shop, int can, const char *why)
{
    const int u = pe_can_undo(shop), dirty = shop_dirty(shop);
    const int wu = u ? btn_w(LT("gui.hg_undo_save"), BS_NORMAL) : 0, we = btn_w(LT("gui.hg_pe_export"), BS_NORMAL),
              ws = btn_w(LT("gui.hg_pe_save"), BS_PRIMARY);
    const int tot = (wu ? wu + S(16) : 0) + we + S(8) + ws;
    const char *tip = H.ro ? LT("gui.hg_ro") : !can ? why : !dirty ? LT("gui.hg_pe_nochange") : LT("gui.hg_pe_save_tip");
    int x = xr - tot;
    if (!draw) return tot;
    if (wu) {
        btn(x, y, wu, bh, LT("gui.hg_undo_save"), HX_PE_UNDO, shop, BS_NORMAL, !H.ro, LT("gui.hg_pe_undo_tip"));
        x += wu + S(16);
    }
    btn(x, y, we, bh, LT("gui.hg_pe_export"), shop ? HX_P_EXPORT : HX_W_EXPORT, 0, BS_NORMAL, H.root[0] != 0, LT("gui.hg_pe_export_tip"));
    x += we + S(8);
    btn(x, y, ws, bh, LT("gui.hg_pe_save"), shop ? HX_P_TOPILOT : HX_W_TOPILOT, 0, BS_PRIMARY, can && dirty && !H.ro, tip);
    return tot;
}

/* Werkzeugleiste "Edit pilot" (blau hinterlegt): Pilot-Auswahl, Knoepfe; Zeile 2: wohin gespeichert wird, Zaehler,
 * ungespeicherte Aenderungen. Rueckgabe y darunter */
static int pe_toolbar(int x, int y, int w, int shop, int can, const char *why)
{
    const int bh = S(32), pi = shop ? paint_pil() : ws_pil(), dirty = shop_dirty(shop);
    const int l1 = htw(HF_SMALL, LT("gui.hg_pe_pilot"));
    int bw, dw, n, nvt;
    char pl[80], sent[400], cnt[200];
    bw = pe_buttons(x + w - S(8), y, bh, 0, shop, can, why);
    hfill(x, y - S(6), w, bh + S(12), HC_PILBG, 255, S(8));
    hfill(x, y - S(6), S(4), bh + S(12), HC_PIL, 255, 0);
    htext1(HF_SMALL, LT("gui.hg_pe_pilot"), x + S(16), y, l1 + S(4), bh, HC_MUTED);
    dw = max(S(160), min(S(320), w - bw - l1 - S(64)));
    pilot_label(pi, pl, sizeof pl);
    dropdown(x + S(24) + l1, y, dw, bh, pi >= 0 ? pl : LT("gui.hg_pe_gone_s"), shop ? HX_P_PILOT : HX_W_PILOT, 0, 1);
    pe_buttons(x + w - S(8), y, bh, 1, shop, can, why);
    y += bh + S(16);
    if (pi >= 0) _snprintf_s(sent, sizeof sent, _TRUNCATE, LT("gui.hg_pe_dest"), H.ctx.p[pi].name, LT(mode_key(H.ctx.p[pi].mode)));
    else strcpy_s(sent, sizeof sent, LT("gui.hg_gone"));
    n = shop ? paint_pcount(&nvt) : ws_pcount(&nvt);
    if (n) _snprintf_s(cnt, sizeof cnt, _TRUNCATE, LT(shop ? "gui.hg_pe_count_paint" : "gui.hg_pe_count_ws"), n, nvt);
    else strcpy_s(cnt, sizeof cnt, LT("gui.hg_pe_count_none"));
    return y + shop_src_row(x, y, w, x, -2, sent, cnt, dirty) + S(10);
}

/* W925: Grund, warum nicht gespeichert werden kann (erster Satz gegen die Regel); 0 = alle gueltig */
static int ws_bad_why(char *why, size_t cap)
{
    static const char *kT3[3] = { "TYPE A", "TYPE B", "TYPE C" };
    int bvt = 0, bt = 0;
    char r[400];
    lwp_entry e;
    why[0] = 0;
    if (!ws_first_bad(&bvt, &bt)) return 0;
    e = H.W.e[bvt][bt];
    e.vt = (uint8_t)bvt, e.type = (uint8_t)bt;
    ws_reason(&e, r, sizeof r);
    _snprintf_s(why, cap, _TRUNCATE, LT("gui.hg_w_save_bad"), lcs_vt_name(bvt), kT3[bt], r);
    return 1;
}

/* W925: Marker der VT-Liste/Typ-Reiter - Pilot: geaendert gegenueber dem Spielstand, Sammlung: im Pack */
static int ws_mark(int vt, int t)
{
    return H.W.pmode ? ws_differs(vt, t) : ws_in(vt, t);
}

static void view_weapon(int x, int y, int w, int h)
{
    static const char *kT[3] = { "TYPE A", "TYPE B", "TYPE C" };
    static const char *const kSlot[HG_WS_SLOTS] = { "gui.hg_w_m1", "gui.hg_w_m2", "gui.hg_w_m3", "gui.hg_w_s1", "gui.hg_w_s2",
                                                    "gui.hg_w_s3", "gui.hg_w_tank" };
    const int hh = shop_title(x, y, w, 0, H.W.pmode, LT(H.W.pmode ? "gui.hg_pe_lead_ws" : "gui.hg_weapon_lead")), bh = S(32);
    int c1, c3, ty, tx, gy, gh, yy, k, off, vts[32], nv = ws_vts(vts), nvt, npk, nmine;
    lwp_entry *cur;
    char t[1200];
    layout_cols(&c1, &c3);
    c1 = S(c1 - 20 > 200 ? c1 - 20 : 200);
    c3 = S(c3);
    if (!H.W.cmp) c3 = min(c3, S(260)); /* W922 N2: ohne Vergleich schmal */
    if (H.W.vt < 0 || H.W.vt >= 32 || !nv) H.W.vt = nv ? vts[0] : 0;
    if (H.W.type < 0 || H.W.type > 2) H.W.type = 0;
    cur = &H.W.e[H.W.vt][H.W.type];
    cur->vt = (uint8_t)H.W.vt, cur->type = (uint8_t)H.W.type;
    npk = ws_count(&nvt, &nmine);
    ty = y + hh;
    /* Werkzeugleiste: Name, Start from, Speicher-Knoepfe (W922 N2: feste Reihenfolge wie im Paint shop, "Compare with"
     * steht im Vergleichs-Panel). Zeile 2: was gespeichert wird, Quelle, Zaehler, ungespeicherte Aenderungen.
     * W925: im Modus "Edit pilot" eigene Werkzeugleiste (Pilot, Save to pilot, Export), ohne Pack-Inhalt */
    if (H.W.pmode) {
        static char pwhy[600];
        const int bad = ws_bad_why(pwhy, sizeof pwhy);
        ty = pe_toolbar(x, ty, w, 0, !bad, pwhy);
        if (bad) {
            htext1(HF_SMALL, pwhy, x, ty - S(4), w, S(20), HC_WARN);
            ty += S(22);
        }
    } else {
        const int k = ws_own_item(), own = k >= 0, dirty = ws_dirty();
        static char why[600];
        int bw, nw, dw, avail;
        const int bad = ws_bad_why(why, sizeof why), can = npk > 0 && H.root[0] && H.W.name[0] && !bad;
        const char *tip = can ? NULL : bad ? why : LT(npk > 0 ? "gui.hg_w_save_tip" : "gui.hg_w_save_empty");
        const int l1 = htw(HF_SMALL, LT("gui.hg_dt_name")), l2 = htw(HF_SMALL, LT("gui.hg_p_start"));
        shop_btn_t b;
        char sent[600], cnt[300];
        /* R1: ungueltiger Satz -> alle Speichern-Knoepfe aus, Grund als Tooltip und Zeile (ws_bad_why) */
        memset(&b, 0, sizeof b);
        b.own = own, b.prev = own && hg_coll_has_prev(H.root, &H.it[k]), b.us = HG_US_WEAPON;
        b.en_new = can, b.en_save = own && can && dirty, b.en_apply = can && !H.ro;
        b.hx_new = HX_W_SAVENEW, b.hx_save = HX_W_SAVE, b.hx_apply = HX_W_SAVEAPPLY;
        b.tip_new = can ? LT("gui.hg_save_new_tip") : tip;
        b.tip_save = !own ? LT("gui.hg_save_ro") : !can ? tip : !dirty ? LT("gui.hg_save_nochange") : LT("gui.hg_save_tip");
        b.tip_apply = can ? LT(own ? "gui.hg_saveapply_own_tip" : "gui.hg_saveapply_tip") : tip;
        bw = shop_buttons(x + w, ty, bh, 0, &b);
        avail = w - bw - l1 - l2 - S(56);
        nw = min(S(220), max(S(140), avail * 2 / 5));
        dw = max(S(120), min(S(320), avail - nw));
        tx = x;
        htext1(HF_SMALL, LT("gui.hg_dt_name"), tx, ty, l1 + S(4), bh, HC_MUTED);
        tx += l1 + S(8);
        editbox(tx, ty, nw, bh, H.W.name, NULL, H.ed_wname, &H.ed_wname_r, &H.ed_wname_on, 0);
        hit_add(tx, ty, nw, bh, HX_W_NAME, 0, 1, NULL);
        tx += nw + S(16);
        htext1(HF_SMALL, LT("gui.hg_p_start"), tx, ty, l2 + S(4), bh, HC_MUTED);
        tx += l2 + S(8);
        dropdown(tx, ty, dw, bh, H.W.start, HX_W_START, 0, 1);
        shop_buttons(x + w, ty, bh, 1, &b);
        ty += bh + S(10);
        { /* Zeile 2 */
            static const char *seg_t[2];
            const int lw = htw(HF_SMALL, LT("gui.hg_w_mode"));
            int sw;
            seg_t[0] = LT("gui.hg_w_mode_mine");
            seg_t[1] = LT("gui.hg_w_mode_whole");
            htext1(HF_SMALL, LT("gui.hg_w_mode"), x, ty, lw + S(4), S(30), HC_MUTED);
            hit_add(x, ty, lw + S(4), S(30), HX_TIP, 1, 1, LT("gui.hg_w_mode_tip"));
            sw = seg(x + lw + S(8), ty, S(30), seg_t, 2, H.W.whole ? 1 : 0, HX_W_MODE, 1);
            if (own && strcmp(H.W.name, H.it[k].e.name))
                _snprintf_s(sent, sizeof sent, _TRUNCATE, LT("gui.hg_src_rename"), H.it[k].e.name, H.W.name);
            else if (own) _snprintf_s(sent, sizeof sent, _TRUNCATE, LT("gui.hg_src_own"), H.it[k].e.name);
            else _snprintf_s(sent, sizeof sent, _TRUNCATE, LT("gui.hg_src_ro"), H.W.start);
            ws_count_text(npk, nvt, nmine, cnt, sizeof cnt);
            { /* W925: wohin gespeichert wird */
                char s2[700];
                _snprintf_s(s2, sizeof s2, _TRUNCATE, LT("gui.hg_ce_dest"), sent);
                ty += shop_src_row(x, ty, w, x + lw + S(8) + sw + S(16), k, s2, cnt, dirty) + S(10);
            }
        }
        if (bad) {
            htext1(HF_SMALL, why, x, ty - S(4), w, S(20), HC_WARN);
            ty += S(22);
        }
    }
    gy = ty;
    gh = y + h - gy;
    /* links: VTs (W922 N2: Marker geaendert / im Eintrag / wird entfernt, Legende, "VTs des Eintrags zuerst") */
    hcard(x, gy, c1, gh);
    htext1(HF_H3, LT("gui.hg_w_vts"), x + S(14), gy + S(10), c1 / 2, S(24), HC_TEXT);
    {
        const int fw = htw(HF_SMALL, LT("gui.hg_w_first")) + S(28);
        check(x + c1 - S(10) - fw, gy + S(9), fw, LT("gui.hg_w_first"), H.ws_first, HX_W_FIRST, 0, 1, 0, HC_MUTED);
    }
    yy = gy + S(40);
    off = scroll_begin(SR_WVT, x + S(4), yy, c1 - S(8), gy + gh - S(62) - yy);
    {
        int ry = yy - off, i, t2, ord[32], no = 0, pass;
        for (pass = 0; pass < 2; pass++) /* Reihenfolge: optional erst die VTs des Eintrags (im Pack oder zu entfernen) */
            for (i = 0; i < nv; i++) {
                const int vt = vts[i], first = ws_vt_in(vt) || H.W.bin[vt][0] || H.W.bin[vt][1] || H.W.bin[vt][2];
                if (!H.ws_first ? pass == 0 : (pass == 0) == (first != 0)) ord[no++] = vt;
            }
        for (i = 0; i < no; i++) {
            const int vt = ord[i], on = vt == H.W.vt;
            int nin = 0, nbad = 0, nbin = 0;
            const int mine = ws_vt_mine(vt);
            int removed;
            for (t2 = 0; t2 < 3; t2++) nin += ws_mark(vt, t2), nbad += H.W.bad[vt][t2], nbin += H.W.bin[vt][t2];
            removed = !H.W.pmode && !H.W.whole && nbin && !nin;
            if (on) hfill(x + S(6), ry, c1 - S(12), S(30), HC_ROWSEL, 255, 0);
            if (on) hline(x + S(6), ry, S(3), S(30), HC_ACC);
            htext1(HF_SMALL, lcs_vt_name(vt), x + S(16), ry, c1 - S(90), S(30), removed ? HC_DIM : on ? HC_TEXT : HC_MUTED);
            if (removed) hline(x + S(16), ry + S(15), htw(HF_SMALL, lcs_vt_name(vt)), 1, HC_ERR);
            if (nin && nin < 3) { /* nur einzelne Typen im Eintrag: welche */
                char ty3[8];
                int o = 0;
                for (t2 = 0; t2 < 3; t2++)
                    if (ws_mark(vt, t2)) ty3[o++] = (char)('A' + t2);
                ty3[o] = 0;
                htext(HF_MINI, ty3, x + c1 - S(80), ry, S(40), S(30), HC_DIM, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
            }
            if (nin && (mine || H.W.whole || H.W.pmode)) hdot(x + c1 - S(34), ry + S(10), HC_ACC2, on ? HC_ROWSEL : HC_PANEL);
            else if (nin) hring(x + c1 - S(34), ry + S(10), S(10), S(10), HC_MUTED, 255, S(5), S(2));
            if (nbad) hdot(x + c1 - S(22), ry + S(11), HC_WARN, HC_PANEL);
            hit_add(x + S(6), ry, c1 - S(12), S(30), HX_W_VT, vt, 1,
                    nbad ? LT("gui.hg_w_bad_tip") : removed ? LT("gui.hg_w_removed_tip")
                    : nin ? LT(H.W.pmode ? "gui.hg_pe_vt_tip" : mine || H.W.whole ? "gui.hg_w_in_tip" : "gui.hg_w_kept_tip") : NULL);
            ry += S(31);
        }
        scroll_end(SR_WVT, nv * S(31) + S(6));
    }
    { /* Legende */
        int ly = gy + gh - S(56), lx = x + S(14);
        hline(x + S(10), ly, c1 - S(20), 1, HC_LINE2);
        hdot(lx, ly + S(12), HC_ACC2, HC_PANEL);
        lx += S(16);
        htext1(HF_MINI, LT("gui.hg_w_leg_changed"), lx, ly + S(4), S(90), S(26), HC_DIM);
        lx += htw(HF_MINI, LT("gui.hg_w_leg_changed")) + S(12);
        if (!H.W.pmode) { /* W925: im Pilot-Modus nur "geaendert" */
            hring(lx, ly + S(12), S(10), S(10), HC_MUTED, 255, S(5), S(2));
            lx += S(16);
            htext1(HF_MINI, LT("gui.hg_w_leg_item"), lx, ly + S(4), S(90), S(26), HC_DIM);
            lx += htw(HF_MINI, LT("gui.hg_w_leg_item")) + S(12);
            if (lx + htw(HF_MINI, LT("gui.hg_w_leg_removed")) > x + c1 - S(10)) lx = x + S(14), ly += S(20); /* schmal: 2. Zeile */
            htext1(HF_MINI, LT("gui.hg_w_leg_removed"), lx, ly + S(4), x + c1 - S(10) - lx, S(26), HC_DIM);
            hline(lx, ly + S(17), min(htw(HF_MINI, LT("gui.hg_w_leg_removed")), x + c1 - S(10) - lx), 1, HC_ERR);
        }
    }
    /* Mitte: TYPE A/B/C Platz fuer Platz */
    {
        const int mx = x + c1 + S(16), mw = w - c1 - c3 - S(32), cx = mx + S(14), cw = mw - S(28);
        const int cl = S(110), cr = max(S(150), cw / 3), cd = cw - cl - cr - S(12);
        int segw = S(96), r, n, two_rows = 0, tbl_top;
        const char *rvt_key = ws_vt_kept(H.W.vt) ? "gui.hg_w_resetvt_own" : "gui.hg_w_resetvt"; /* W922: VT des eigenen Eintrags */
        uint8_t ids[LWP_LIST_MAX];
        lwp_vt v;
        hcard(mx, gy, mw, gh);
        hg_ws_vt(H.W.vt, &v);
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s", lcs_vt_name(H.W.vt));
        htext1(HF_H3, t, cx, gy + S(10), cw / 2, S(26), HC_TEXT);
        yy = gy + S(42);
        { /* Reiter so breit wie moeglich neben den Knoepfen; zu eng -> Knoepfe in eine eigene Zeile */
            const int b1 = btn_w(LT("gui.hg_w_resett"), BS_NORMAL), b2 = btn_w(LT(rvt_key), BS_NORMAL);
            const int fit = (cw - b1 - b2 - S(18)) / 3;
            two_rows = fit < S(64);
            segw = two_rows ? min(S(110), cw / 3) : min(S(96), fit);
        }
        for (k = 0; k < 3; k++) {
            const int on = H.W.type == k, hot = is_hot(HX_W_TYPE, k), sx = cx + k * segw;
            hfill(sx, yy, segw, bh, on ? HC_PANEL2 : hot ? HC_HOVER : HC_INPUT, 255, 0);
            if (on) hline(sx, yy + bh - S(2), segw, S(2), HC_ACC);
            htext(HF_SMALL, kT[k], sx, yy, segw, bh, on ? HC_TEXT : HC_MUTED, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            if (ws_mark(H.W.vt, k)) hdot(sx + segw - S(12), yy + S(5), HC_ACC2, HC_PANEL2);
            hit_add(sx, yy, segw, bh, HX_W_TYPE, k, 1, NULL);
        }
        hring(cx, yy, segw * 3, bh, HC_LINE, 255, S(7), 1);
        {
            const int b1 = btn_w(LT("gui.hg_w_resett"), BS_NORMAL), b2 = btn_w(LT("gui.hg_w_resetvt"), BS_NORMAL);
            if (two_rows) yy += bh + S(8);
            const int vt0 = H.W.vt, t0 = H.W.type;
            btn(cx + cw - b1 - b2 - S(6), yy, b1, bh, LT("gui.hg_w_resett"), HX_W_RESETT, 0, BS_NORMAL,
                ws_in(vt0, t0) || H.W.bad[vt0][t0] || ws_differs(vt0, t0), LT(H.W.pmode ? "gui.hg_pe_resett_tip" : "gui.hg_w_resett_tip"));
            btn(cx + cw - b2, yy, b2, bh, LT(rvt_key), HX_W_RESETVT, 0, BS_NORMAL, 1,
                LT(H.W.pmode ? "gui.hg_pe_resetvt_tip" : ws_vt_kept(vt0) ? "gui.hg_w_resetvt_own_tip" : "gui.hg_w_resetvt_tip"));
        }
        yy += bh + S(14);
        tbl_top = yy;
        off = scroll_begin(SR_WMID, mx + S(4), tbl_top, mw - S(8), gy + gh - S(8) - tbl_top);
        yy = tbl_top - off;
        htext1(HF_MINI, LT("gui.hg_w_th_slot"), cx, yy, cl, S(18), HC_MUTED);
        htext1(HF_MINI, LT("gui.hg_w_th_weapon"), cx + cl, yy, cd, S(18), HC_MUTED);
        htext1(HF_MINI, LT("gui.hg_w_th_rule"), cx + cl + cd + S(12), yy, cr, S(18), HC_MUTED);
        yy += S(22);
        hline(cx, yy, cw, 1, HC_LINE);
        yy += S(4);
        for (r = 0; r < HG_WS_SLOTS; r++) {
            const int fixed = r < 6 && v.fixed[r], ry = yy + r * S(42) + (r >= 3 ? S(8) : 0) + (r == 6 ? S(8) : 0);
            const uint8_t val = ws_val(cur, r);
            n = hg_ws_options(H.W.vt, r, ids, LWP_LIST_MAX);
            htext1(HF_SEMI, LT(kSlot[r]), cx, ry, cl, S(34), HC_TEXT);
            if (fixed) {
                hfill(cx + cl, ry + S(2), cd, S(30), HC_SLOT, 255, S(6));
                hring(cx + cl, ry + S(2), cd, S(30), HC_LINE, 255, S(6), 1);
                htext1(HF_SMALL, ws_wname(r, val), cx + cl + S(12), ry + S(2), cd - S(24), S(30), HC_MUTED);
                htext1(HF_TINY, LT("gui.hg_w_rule_fixed"), cx + cl + cd + S(12), ry, cr, S(34), HC_DIM);
                hit_add(cx + cl, ry + S(2), cd, S(30), HX_TIP, 10 + r, 1, LT("gui.hg_w_rule_fixed_tip"));
            } else {
                dropdown(cx + cl, ry + S(2), cd, S(30), ws_wname(r, val), HX_W_SLOT, r, !H.ro);
                if (r == 0 || r == 3) strcpy_s(t, sizeof t, LT("gui.hg_w_rule_req"));
                else if (r == 6) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_w_rule_tank"), n);
                else _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_w_rule_n"), n);
                htext1(HF_TINY, t, cx + cl + cd + S(12), ry, cr, S(34), HC_DIM);
            }
            if (r == 2 || r == 5) hline(cx, ry + S(42) + S(2), cw, 1, HC_LINE2);
        }
        yy += 7 * S(42) + S(24);
        /* Zustand des gezeigten Satzes */
        {
            const int c = hg_ws_check(cur, NULL);
            if (H.W.bad[H.W.vt][H.W.type]) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_w_bad_n"), lcs_vt_name(H.W.vt), kT[H.W.type]);
            else ws_reason(cur, t, sizeof t);
            {
                const int nh = note_h(t, cw);
                note(cx, yy, cw, nh, t, c != HG_WS_OK || H.W.bad[H.W.vt][H.W.type]);
                yy += nh + S(8);
            }
        }
        {
            char m[700], s2[900];
            ws_blocked(H.W.vt, 0, m, sizeof m);
            ws_blocked(H.W.vt, 1, s2, sizeof s2);
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_w_na"), lcs_vt_name(H.W.vt), m[0] ? m : "\xE2\x80\x93", s2[0] ? s2 : "\xE2\x80\x93");
            yy += htextw(HF_TINY, t, cx, yy, cw, HC_DIM) + S(8);
            yy += htextw(HF_TINY, LT("gui.hg_w_weight_n"), cx, yy, cw, HC_DIM) + S(8);
        }
        scroll_end(SR_WMID, yy + off - tbl_top);
    }
    /* rechts: Vergleich */
    {
        const int px = x + w - c3, cx = px + S(14), cw = c3 - S(28);
        int t2, by;
        hcard(px, gy, c3, gh);
        htext1(HF_H3, LT("gui.hg_w_cmp_title"), cx, gy + S(10), cw, S(24), HC_TEXT);
        yy = gy + S(40);
        dropdown(cx, yy, cw, S(32), H.W.cmp ? H.W.cmp_name : LT("gui.hg_w_cmp_none"), HX_W_CMP, 0, 1); /* N2: hier statt oben */
        yy += S(42);
        if (!H.W.cmp) {
            yy += htextw(HF_SMALL, LT("gui.hg_w_cmp_hint"), cx, yy, cw, HC_MUTED);
        } else {
            _snprintf_s(t, sizeof t, _TRUNCATE, "%s", lcs_vt_name(H.W.vt));
            htext1(HF_SMALL, t, cx, yy, cw, S(22), HC_MUTED);
            yy += S(30);
            off = scroll_begin(SR_WCMP, px + S(4), yy, c3 - S(8), gy + gh - S(8) - yy);
            by = yy - off;
            for (t2 = 0; t2 < 3; t2++) {
                const lwp_entry *ce = &H.W.ce[H.W.vt][t2];
                const int ok = H.W.cok[H.W.vt][t2], same = ok && hg_ws_same(ce, &H.W.e[H.W.vt][t2]);
                const int top = by, bw = btn_w(LT("gui.hg_w_use"), BS_MINI);
                hfill(cx, by, cw, S(96), HC_SLOT, 255, S(7));
                hring(cx, by, cw, S(96), HC_LINE, 255, S(7), 1);
                htext1(HF_SEMI, kT[t2], cx + S(10), by + S(8), cw / 2, S(22), HC_TEXT);
                if (same) htext(HF_MINI, LT("gui.hg_w_same"), cx + cw / 2, by + S(8), cw / 2 - S(10), S(22), HC_DIM, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
                ws_set_block(cx + S(10), by + S(32), cw - S(20), ce, ok, &by);
                if (!ok) {
                    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_w_cmp_bad"), lcs_vt_name(H.W.vt));
                    htext1(HF_MINI, t, cx + S(10), top + S(52), cw - S(20), S(18), HC_WARN);
                }
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_w_use_t"), 'A' + t2);
                btn(cx + cw - S(10) - btn_w(t, BS_MINI), top + S(66), btn_w(t, BS_MINI), S(24), t, HX_W_USE, t2, BS_MINI, ok && !same,
                    ok ? NULL : LT("gui.hg_w_use_bad"));
                (void)bw;
                by = top + S(104);
            }
            scroll_end(SR_WCMP, 3 * S(104) + S(4));
        }
    }
}

/* ------------------------------------------------------------------ Share packs (2c) */
/* Auswahl ueber die Referenz der Eintraege (bleibt beim Neuladen der Sammlung und fuer die Launcher-Sitzung) */
static char s_sh[64][HG_REF];
static int s_nsh;

static int sh_has(const char *ref)
{
    int i;
    for (i = 0; i < s_nsh; i++)
        if (!strcmp(s_sh[i], ref)) return 1;
    return 0;
}

static void sh_toggle(const char *ref, int on)
{
    int i;
    for (i = 0; i < s_nsh; i++)
        if (!strcmp(s_sh[i], ref)) break;
    if (on && i == s_nsh && s_nsh < 64) strcpy_s(s_sh[s_nsh++], HG_REF, ref);
    if (!on && i < s_nsh) {
        memmove(s_sh[i], s_sh[i + 1], (size_t)(s_nsh - i - 1) * HG_REF);
        s_nsh--;
    }
}

/* gewaehlte, vorhandene Eintraege (Indizes in H.it) */
static int sh_sel(int *sel, int cap)
{
    int i, n = 0;
    for (i = 0; i < H.ni && n < cap; i++)
        if (sh_has(H.it[i].ref)) sel[n++] = i;
    return n;
}

static void share_to_edits(void)
{
    wchar_t w[1000];
    H.in_edit_sync = 1;
    if (H.ed_sname) u8_to_w(H.sh_name, w, 1000), SetWindowTextW(H.ed_sname, w);
    if (H.ed_sauth) u8_to_w(H.sh_author, w, 1000), SetWindowTextW(H.ed_sauth, w);
    if (H.ed_sdesc) u8_to_w(H.sh_desc, w, 1000), SetWindowTextW(H.ed_sdesc, w);
    H.in_edit_sync = 0;
}

/* Pack aus der Auswahl: rc wie hg_pack_build */
static int share_build(lwj_doc_t *ws, lcs_doc_t *cs, hg_pack_info_t *inf)
{
    int sel[64];
    const int n = sh_sel(sel, 64);
    return hg_pack_build(H.root, H.incl[0] ? H.incl : NULL, H.it, sel, n, H.sh_name, H.sh_author, H.sh_desc, ws, cs, inf);
}

/* 2c/2d: kompakte Inhaltsliste des Packs (Eintraege mit Art, VT bzw. Pattern, Credits) */
static void share_contents(int px, int cx, int y, int cw, int h, const lwj_doc_t *ws, const lcs_doc_t *cs, const hg_pack_info_t *inf)
{
    int off, yy, i, k;
    char t[400];
    if (h < S(60) || (!ws->n && !cs->ns && !cs->nl)) return;
    hline(cx, y - S(6), cw, 1, HC_LINE2);
    htext1(HF_MINI, LT("gui.hg_sh_list"), cx, y, cw, S(18), HC_MUTED);
    y += S(22);
    off = scroll_begin(SR_SHLIST, px + S(4), y, cw + S(20), h - S(22));
    yy = y - off;
    for (i = 0; i < cs->ns; i++) {
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s \xC2\xB7 %s \xC2\xB7 %s", cs->s[i].name,
                    cs->s[i].vt == LCS_ANY ? LT("gui.hg_any_vt") : lcs_vt_name(cs->s[i].vt), lcs_pat_name(cs->s[i].pattern));
        htext1(HF_TINY, LT("gui.hg_k_col"), cx, yy, S(110), S(20), HC_DIM);
        htext1(HF_TINY, t, cx + S(112), yy, cw - S(112), S(20), HC_TEXT);
        yy += S(21);
    }
    for (i = 0; i < cs->nl; i++) {
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s \xC2\xB7 %s", cs->l[i].name, cs->l[i].vt == LCS_ANY ? LT("gui.hg_any_vt") : lcs_vt_name(cs->l[i].vt));
        htext1(HF_TINY, LT("gui.hg_k_liv"), cx, yy, S(110), S(20), HC_DIM);
        htext1(HF_TINY, t, cx + S(112), yy, cw - S(112), S(20), HC_TEXT);
        yy += S(21);
    }
    for (i = 0; i < ws->n;) { /* Waffensaetze je VT: TYPE A, B, C */
        size_t o = (size_t)_snprintf_s(t, sizeof t, _TRUNCATE, "%s \xC2\xB7 TYPE", lcs_vt_name(ws->e[i].vt));
        for (k = i; k < ws->n && ws->e[k].vt == ws->e[i].vt && o < sizeof t; k++)
            o += (size_t)_snprintf_s(t + o, sizeof t - o, _TRUNCATE, "%s %c", k > i ? "," : "", 'A' + (ws->e[k].type < 3 ? ws->e[k].type : 0));
        htext1(HF_TINY, LT("gui.hg_k_ws"), cx, yy, S(110), S(20), HC_DIM);
        htext1(HF_TINY, t, cx + S(112), yy, cw - S(112), S(20), HC_TEXT);
        yy += S(21);
        i = k;
    }
    if (inf->credits[0]) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_sh_list_cred"), inf->credits);
        yy += S(4) + htextw(HF_TINY, t, cx, yy + S(4), cw, HC_MUTED);
    }
    scroll_end(SR_SHLIST, yy + off - y + S(6));
}

static void view_share(int x, int y, int w, int h)
{
    static lwj_doc_t ws;
    static lcs_doc_t cs;
    hg_pack_info_t inf;
    const int hh = view_title(x, y, w, LT("gui.hg_tab_share"), LT("gui.hg_share_lead"), 0);
    const int gy = y + hh, c1 = (w - S(16)) * 45 / 100, c2 = w - S(16) - c1, imp_h = S(76), gh = h - hh - imp_h - S(14);
    int rc, yy, i, off, lw, fx, fw, ok;
    char t[700];
    rc = share_build(&ws, &cs, &inf);
    ok = rc == 0 && H.sh_name[0] && lwj_head_ok(LWJ_F_NAME, H.sh_name) && lwj_head_ok(LWJ_F_AUTHOR, H.sh_author) &&
         lwj_head_ok(LWJ_F_DESC, H.sh_desc);
    /* links: Eintraege waehlen */
    hcard(x, gy, c1, gh);
    htext1(HF_H3, LT("gui.hg_sh_pick"), x + S(14), gy + S(10), c1 - S(28), S(24), HC_TEXT);
    yy = gy + S(42);
    off = scroll_begin(SR_SHARE, x + S(4), yy, c1 - S(8), gy + gh - S(8) - yy);
    {
        int ry = yy - off, n = 0;
        for (i = 0; i < H.ni; i++) {
            const hg_item_t *it = &H.it[i];
            const int on = sh_has(it->ref);
            if (on) hfill(x + S(6), ry, c1 - S(12), S(36), HC_ROWSEL, 255, 0);
            hfill(x + S(16), ry + S(10), S(16), S(16), on ? HC_ACC : HC_INPUT, 255, S(3));
            hring(x + S(16), ry + S(10), S(16), S(16), on ? HC_ACC : HC_LINE, 255, S(3), 1);
            if (on) htext(HF_TINY, "\xE2\x9C\x93", x + S(16), ry + S(10), S(16), S(16), RGB(0x14, 0x14, 0x14), DT_CENTER | DT_SINGLELINE | DT_VCENTER);
            hdot(x + S(44), ry + S(14), kDot[src_to_o(it->src)], HC_PANEL);
            htext1(HF_SMALL, it->e.name, x + S(60), ry, c1 - S(60) - S(130), S(36), HC_TEXT);
            htext(HF_TINY, LT(kind_key(it->kind)), x + c1 - S(130), ry, S(116), S(36), HC_DIM, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
            hit_add(x + S(6), ry, c1 - S(12), S(36), HX_S_ITEM, i, 1, LT(origin_key(src_to_o(it->src))));
            ry += S(38);
            n++;
        }
        if (!n) ry += htextw(HF_SMALL, LT("gui.hg_sh_empty"), x + S(14), ry, c1 - S(28), HC_MUTED);
        scroll_end(SR_SHARE, ry + off - yy + S(6));
    }
    /* rechts: beschreiben, exportieren, hochladen */
    {
        const int px = x + c1 + S(16), cx = px + S(14), cw = c2 - S(28);
        int nws = 0, ncs = 0;
        hcard(px, gy, c2, gh);
        htext1(HF_H3, LT("gui.hg_sh_describe"), cx, gy + S(10), cw, S(24), HC_TEXT);
        yy = gy + S(44);
        lw = max(htw(HF_SMALL, LT("gui.hg_dt_name")), max(htw(HF_SMALL, LT("gui.hg_sh_author")), htw(HF_SMALL, LT("gui.hg_dt_desc")))) + S(12);
        fx = cx + lw, fw = cw - lw;
        htext1(HF_SMALL, LT("gui.hg_dt_name"), cx, yy, lw, S(32), HC_MUTED);
        editbox(fx, yy, fw, S(32), H.sh_name, LT("gui.hg_sh_name_ph"), H.ed_sname, &H.ed_sname_r, &H.ed_sname_on, 0);
        hit_add(fx, yy, fw, S(32), HX_S_NAME, 0, 1, NULL);
        yy += S(40);
        htext1(HF_SMALL, LT("gui.hg_sh_author"), cx, yy, lw, S(32), HC_MUTED);
        editbox(fx, yy, fw, S(32), H.sh_author, LT("gui.hg_sh_author_ph"), H.ed_sauth, &H.ed_sauth_r, &H.ed_sauth_on, 0);
        hit_add(fx, yy, fw, S(32), HX_S_NAME, 1, 1, NULL);
        yy += S(40);
        htext1(HF_SMALL, LT("gui.hg_dt_desc"), cx, yy, lw, S(32), HC_MUTED);
        editbox(fx, yy, fw, S(32), H.sh_desc, LT("gui.hg_sh_desc_ph"), H.ed_sdesc, &H.ed_sdesc_r, &H.ed_sdesc_on, 0);
        hit_add(fx, yy, fw, S(32), HX_S_NAME, 2, 1, NULL);
        yy += S(46);
        nws = inf.nws, ncs = inf.ncs;
        if (rc == 2) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_sh_contents"), nws + ncs, LT("gui.hg_sh_cat_mixed"));
        else _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_sh_contents"), nws + ncs,
                         nws ? LT("gui.hg_sh_cat_ws") : ncs ? LT("gui.hg_sh_cat_col") : "\xE2\x80\x93");
        {
            const int nh = note_h(t, cw);
            note(cx, yy, cw, nh, t, 0);
            yy += nh + S(8);
        }
        if (rc == 2 || inf.conflict_vt >= 0 || inf.too_many || inf.unreadable) {
            if (rc == 2) strcpy_s(t, sizeof t, LT("gui.hg_sh_mixed"));
            else if (inf.conflict_vt >= 0)
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_sh_conflict"), lcs_vt_name(inf.conflict_vt), 'A' + inf.conflict_type);
            else strcpy_s(t, sizeof t, LT(inf.too_many ? "gui.hg_sh_toomany" : "gui.hg_sh_unreadable"));
            {
                const int nh = note_h(t, cw);
                note(cx, yy, cw, nh, t, 1);
                yy += nh + S(8);
            }
        }
        if (inf.nforeign) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_sh_credits"), inf.credits);
            {
                const int nh = note_h(t, cw);
                note(cx, yy, cw, nh, t, 1);
                yy += nh + S(8);
            }
        }
        {
            const int b1 = btn_w(LT("gui.hg_sh_export"), BS_PRIMARY), b2 = btn_w(LT("gui.hg_sh_upload"), BS_NORMAL);
            btn(cx, yy, b1, S(32), LT("gui.hg_sh_export"), HX_S_EXPORT, 0, BS_PRIMARY, ok, ok ? NULL : LT("gui.hg_sh_export_tip"));
            btn(cx + b1 + S(8), yy, b2, S(32), LT("gui.hg_sh_upload"), HX_S_PACK, 0, BS_NORMAL, rc == 0, NULL);
            yy += S(42);
        }
        yy += htextw(HF_SMALL, LT("gui.hg_sh_upload_n"), cx, yy, cw, HC_MUTED) + S(14);
        share_contents(px, cx, yy, cw, gy + gh - S(8) - yy, &ws, &cs, &inf);
    }
    /* unten: Import */
    {
        const int iy = gy + gh + S(14), bw = btn_w(LT("gui.hg_import"), BS_NORMAL);
        hcard(x, iy, w, imp_h);
        htext1(HF_H3, LT("gui.hg_sh_import"), x + S(14), iy + S(8), w - S(28), S(24), HC_TEXT);
        htextw(HF_SMALL, LT("gui.hg_sh_import_t"), x + S(14), iy + S(36), w - S(42) - bw, HC_MUTED);
        btn(x + w - S(14) - bw, iy + S(22), bw, S(32), LT("gui.hg_import"), HX_S_IMPORT, 0, BS_NORMAL, H.root[0] != 0, NULL);
    }
}

/* Export: Zip fuer GameBanana (README) oder nur die Datei; Test: g_hg_test_save statt Dialog */
static void share_export(void)
{
    static lwj_doc_t ws;
    static lcs_doc_t cs;
    hg_pack_info_t inf;
    wchar_t path[MAX_PATH] = L"";
    char fn[120], msg[700], p8[MAX_PATH * 3];
    const char *v = lupd_version();
    int rc, as_zip, wr;
    size_t l;
    if (share_build(&ws, &cs, &inf) != 0) return;
    lwj_slug(H.sh_name, fn, sizeof fn - 6);
    strcat_s(fn, sizeof fn, ".zip");
    if (g_hg_test_save[0]) {
        wcscpy_s(path, MAX_PATH, g_hg_test_save);
    } else {
        OPENFILENAMEW of;
        wchar_t filt[300];
        if (H.shot || g_in_gui_selftest) return;
        u8_to_w(fn, path, MAX_PATH);
        _snwprintf_s(filt, 300, _TRUNCATE, L"GameBanana (*.zip)%c*.zip%c%s%c%s%c%c", 0, 0,
                     inf.nws ? L"Steelbound (*.sbloadout.json)" : L"Steelbound (*.sbcolors.json)", 0,
                     inf.nws ? L"*.sbloadout.json" : L"*.sbcolors.json", 0, 0);
        memset(&of, 0, sizeof of);
        of.lStructSize = sizeof of;
        of.hwndOwner = H.w;
        of.lpstrFilter = filt;
        of.lpstrFile = path;
        of.nMaxFile = MAX_PATH;
        of.lpstrDefExt = L"zip";
        of.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_OVERWRITEPROMPT;
        if (!GetSaveFileNameW(&of)) return;
    }
    l = wcslen(path);
    as_zip = l > 4 && _wcsicmp(path + l - 4, L".zip") == 0;
    v = v && v[0] ? v : "0.10";
    wr = inf.nws ? lwj_pack_write(&ws, v, as_zip, path) : lcs_pack_write(&cs, v, as_zip, path);
    rc = wr == 0 ? 0 : -1;
    WideCharToMultiByte(CP_UTF8, 0, path, -1, p8, (int)sizeof p8, NULL, NULL);
    {
        const char *b = strrchr(p8, '\\');
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT(rc == 0 ? "gui.hg_sh_exported" : "gui.hg_sh_export_fail"), b ? b + 1 : p8);
    }
    hg_status(msg, rc == 0 ? 1 : 2);
}

static void share_upload(void)
{
    static lwj_doc_t ws;
    static lcs_doc_t cs;
    hg_pack_info_t inf;
    char url[200];
    if (share_build(&ws, &cs, &inf) != 0) return;
    hg_gb_upload_url(inf.nws ? HG_GB_CAT_LOADOUTS : HG_GB_CAT_COLORS, url, sizeof url);
    gbc_open_url(url);
    _snprintf_s(H.last_url, sizeof H.last_url, _TRUNCATE, "%s", url);
    hg_status(LT(inf.nws ? "gui.hg_sh_uploaded_ws" : "gui.hg_sh_uploaded_col"), 1);
}

/* ------------------------------------------------------------------ Dialoge */
/* Dialograhmen; Hoehe = gemessener Inhalt des vorigen Durchgangs (H.dlg_want, hg_render zeichnet bei Aenderung ein
 * zweites Mal), hoechstens *h bzw. 92 % des Fensters */
static void dlg_frame(int *x, int *y, int *w, int *h, const char *title, const char *right)
{
    *w = min(*w, H.cw * 94 / 100);
    if (H.dlg_want > 0) *h = min(*h, H.dlg_want);
    *h = max(min(*h, H.ch * 92 / 100), min(S(260), H.ch));
    H.dlg_used = H.dlg_want;
    *x = (H.cw - *w) / 2;
    *y = (H.ch - *h) / 2;
    hfill(0, 0, H.cw, H.ch, RGB(0, 0, 0), 165, 0);
    hit_add(0, 0, H.cw, H.ch, HX_BLOCK, 0, 1, NULL);
    hfill(*x, *y, *w, *h, HC_PANEL, 255, S(10));
    hring(*x, *y, *w, *h, RGB(0x3b, 0x43, 0x56), 255, S(10), 1);
    htext1(HF_H3, title, *x + S(18), *y, *w - S(36) - S(260), S(52), HC_TEXT);
    if (right) htext(HF_TINY, right, *x + *w - S(18) - S(300), *y, S(300), S(52), HC_DIM, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    hline(*x, *y + S(52), *w, 1, HC_LINE);
    hline(*x, *y + *h - S(58), *w, 1, HC_LINE);
}

static void dlg_foot(int x, int y, int w, int h, const char *ok, int ok_en, int back, const char *ok_tip)
{
    const int by = y + h - S(46), cw = btn_w(LT("gui.btn_cancel"), BS_NORMAL), ow = btn_w(ok, BS_PRIMARY);
    btn(x + S(18), by, cw, S(34), LT("gui.btn_cancel"), HX_D_CANCEL, 0, BS_NORMAL, 1, NULL);
    btn(x + w - S(18) - ow, by, ow, S(34), ok, HX_D_OK, 0, BS_PRIMARY, ok_en, ok_tip);
    if (back) {
        const int bw = btn_w(LT("gui.hg_back"), BS_NORMAL);
        btn(x + w - S(18) - ow - S(8) - bw, by, bw, S(34), LT("gui.hg_back"), HX_D_BACK, 0, BS_NORMAL, 1, NULL);
    }
}

/* ---- Apply ---- */
static int ap_is_liv(void)
{
    const hg_apply_t *a = &H.ap;
    return a->fam != HG_K_WS && a->cd && a->entry >= a->cd->ns;
}

static const lcs_pat *ap_scheme(void)
{
    const hg_apply_t *a = &H.ap;
    return a->cd && a->entry < a->cd->ns ? &a->cd->s[a->entry].c : NULL;
}

static const lcs_livery *ap_livery(void)
{
    const hg_apply_t *a = &H.ap;
    return a->cd && a->entry >= a->cd->ns && a->entry - a->cd->ns < a->cd->nl ? &a->cd->l[a->entry - a->cd->ns] : NULL;
}

static int ap_has(int vt, int type) /* Satz (vt, type) im Paket */
{
    int i;
    for (i = 0; H.ap.wd && i < H.ap.wd->n; i++)
        if (H.ap.wd->e[i].vt == vt && H.ap.wd->e[i].type == type) return i;
    return -1;
}

static int ap_vt_in(int vt)
{
    return ap_has(vt, 0) >= 0 || ap_has(vt, 1) >= 0 || ap_has(vt, 2) >= 0;
}

/* ---- W927 Matrix: Auswahl je VT x Spalte (Waffensaetze TYPE A/B/C, Livery 4 Patterns, Schema 1 Spalte = a->pat) */
static int ap_matrix(void)
{
    const hg_apply_t *a = &H.ap;
    return a->fam == HG_K_WS ? a->wsscope == 2 : a->vtmode == 3;
}

static int ap_mcols(void)
{
    return H.ap.fam == HG_K_WS ? 3 : ap_is_liv() ? HG_NPAT : 1;
}

static int ap_mhas(int vt, int col) /* Zelle vorhanden (Satz im Eintrag bzw. VT mit Farben) */
{
    if (vt < 0 || vt >= 32 || col < 0 || col >= ap_mcols()) return 0;
    return H.ap.fam == HG_K_WS ? ap_has(vt, col) >= 0 : lcs_vt_ok(vt);
}

static int ap_mon(int vt, int col)
{
    return ap_mhas(vt, col) && ((H.ap.msel[col] >> vt) & 1u);
}

static int ap_mrows(int *out) /* Zeilen: VTs des Eintrags (Waffensaetze) bzw. alle 31 VTs (Farben) */
{
    int vts[32], nv = vt_list(vts), i, n = 0;
    for (i = 0; i < nv; i++)
        if (H.ap.fam != HG_K_WS || ap_vt_in(vts[i])) out[n++] = vts[i];
    return n;
}

static int ap_mcount(int *tot) /* angehakte Zellen; *tot = vorhandene */
{
    int vts[32], nv = ap_mrows(vts), i, c, n = 0, m = 0;
    for (i = 0; i < nv; i++)
        for (c = 0; c < ap_mcols(); c++)
            if (ap_mhas(vts[i], c)) {
                m++;
                n += ap_mon(vts[i], c);
            }
    if (tot) *tot = m;
    return n;
}

static void ap_mset(int vt, int col, int on)
{
    if (!ap_mhas(vt, col)) return;
    if (on) H.ap.msel[col] |= 1u << vt;
    else H.ap.msel[col] &= ~(1u << vt);
}

static void ap_msel_init(void) /* alles vorhandene angehakt (alle 4 Spalten - der Eintrag kann wechseln) */
{
    int vts[32], nv, i, c;
    memset(H.ap.msel, 0, sizeof H.ap.msel);
    nv = ap_mrows(vts);
    for (i = 0; i < nv; i++)
        for (c = 0; c < 4; c++)
            if (H.ap.fam == HG_K_WS ? c < 3 && ap_has(vts[i], c) >= 0 : 1) H.ap.msel[c] |= 1u << vts[i];
}

static int ap_mrow_any(int vt) /* mindestens eine Zelle der Zeile angehakt */
{
    int c;
    for (c = 0; c < ap_mcols(); c++)
        if (ap_mon(vt, c)) return 1;
    return 0;
}

/* Zustand einer Zelle gegen die angehakten Piloten: -1 kein Pilot, 0 gleich, 1 neu (dort Werkswerte), 2 geaendert
 * (dort eigene Werte). Mehrere Piloten: gleich nur, wenn bei allen gleich; sonst geaendert, sobald einer eigene hat */
enum { AP_ST_NONE = -1, AP_ST_SAME = 0, AP_ST_NEW, AP_ST_CHG };
static int ap_mstate(int vt, int col)
{
    const hg_apply_t *a = &H.ap;
    int pi, st = AP_ST_NONE;
    if (!ap_mhas(vt, col)) return AP_ST_NONE;
    for (pi = 0; pi < H.ctx.np; pi++) {
        const uint8_t *d = H.ctx.p[pi].d;
        int s = AP_ST_SAME;
        if (!a->pil[pi] || !d) continue;
        if (a->fam == HG_K_WS) {
            lwp_entry ce[3];
            int ok[3];
            hg_sets_read(d, vt, ce, ok);
            if (!ok[col] || !hg_ws_same(&ce[col], &a->wd->e[ap_has(vt, col)]))
                s = ok[col] && hg_set_factory(d, vt, col) ? AP_ST_NEW : AP_ST_CHG;
        } else {
            const lcs_pat *src = ap_is_liv() ? (ap_livery() ? &ap_livery()->pat[col] : NULL) : ap_scheme();
            const int p = ap_is_liv() ? col : a->pat;
            uint8_t tg[HG_ENT];
            int k;
            if (!src || !H.rom.ok) return AP_ST_NONE;
            memcpy(tg, hg_patc(d, vt, p), HG_ENT);
            hg_lcs_to_pat(&H.rom, src, vt, p, tg);
            for (k = 0; k < HG_NPART; k++) /* Teile, die der VT nicht hat, schreibt Apply nicht (hg_tx_pattern) */
                if (!H.rom.parts[vt][k]) memcpy(tg + k * 12, hg_patc(d, vt, p) + k * 12, 12);
            if (memcmp(tg, hg_patc(d, vt, p), HG_ENT)) s = hg_pat_factory(&H.rom, d, vt, p) ? AP_ST_NEW : AP_ST_CHG;
        }
        if (st == AP_ST_NONE || s == AP_ST_CHG || (s == AP_ST_NEW && st == AP_ST_SAME)) st = s;
    }
    return st;
}

/* Ohne VT-Kontext kein "Only <VT>": Waffensaetze -> alle VTs des Eintrags; Farben: Schema/Livery "made for" einem VT
 * -> Matrix mit genau diesem VT angehakt, sonst alle 31 VTs; VT-Liste -> Matrix mit diesen VTs */
static void ap_ctx_fix(void)
{
    hg_apply_t *a = &H.ap;
    int c, bvt = -1;
    if (a->vtctx) return;
    if (a->fam == HG_K_WS) {
        if (a->wsscope == 0) a->wsscope = 1;
        return;
    }
    if (ap_scheme()) bvt = a->cd->s[a->entry].vt;
    else if (ap_livery()) bvt = ap_livery()->vt;
    if (a->vtmode == 3) return;
    if (bvt >= 0 && bvt < 32 && lcs_vt_ok(bvt)) {
        for (c = 0; c < 4; c++) a->msel[c] = 1u << bvt;
        a->vt = bvt;
        a->vtmode = 3;
    } else if (a->vtmode == 2) {
        for (c = 0; c < 4; c++) a->msel[c] = a->pick;
        a->vtmode = 3;
    } else {
        a->vtmode = 1;
    }
}

static void ap_load_item(void)
{
    hg_apply_t *a = &H.ap;
    const hg_item_t *it = &H.it[a->item];
    int t;
    free(a->wd);
    free(a->cd);
    a->wd = NULL;
    a->cd = NULL;
    a->entry = 0;
    if (it->kind == HG_K_WS) {
        a->wd = (lwj_doc_t *)calloc(1, sizeof *a->wd);
        if (a->wd && hg_coll_load_ws(H.root, H.incl, it, a->wd) != 0) a->wd->n = 0;
        a->wsscope = ap_vt_in(a->vt) ? 0 : 1;
        for (t = 0; t < 3; t++) a->wsfrom[t] = ap_has(a->vt, t) >= 0 ? t : -1;
    } else {
        a->cd = (lcs_doc_t *)calloc(1, sizeof *a->cd);
        if (a->cd && hg_coll_load_cs(H.root, it, a->cd) != 0) a->cd->ns = a->cd->nl = 0;
        if (a->cd && a->cd->ns > 0) {
            a->pat = a->cd->s[0].pattern;
            a->vtmode = 0;
        } else {
            a->vtmode = 1;
        }
        if (a->cd && a->cd->ns > 0 && a->cd->s[0].vt >= 0 && a->vtmode == 0) a->vt = a->cd->s[0].vt;
    }
    ap_msel_init();
    ap_ctx_fix();
}

static void ap_open(int item, int newp_only, int fam, int pat)
{
    hg_apply_t *a = &H.ap;
    int i, pick = item;
    free(a->wd);
    free(a->cd);
    memset(a, 0, sizeof *a);
    a->step = 1;
    a->vt = H.vt;
    a->vtctx = !newp_only; /* W927: neue Piloten haben keinen VT-Kontext; aus der Collection: ap_open_coll */
    a->fam = fam ? fam : (item >= 0 ? (H.it[item].kind == HG_K_WS ? HG_K_WS : HG_K_COL) : HG_K_WS);
    if (pick < 0) /* erster passender Eintrag (Liveries bei "Apply livery...") */
        for (i = 0; i < H.ni && pick < 0; i++)
            if (((a->fam == HG_K_WS) == (H.it[i].kind == HG_K_WS)) &&
                (pat != -2 || H.it[i].kind == HG_K_LIV || H.it[i].nl > 0) && (pat != -3 || H.it[i].ns > 0))
                pick = i;
    if (pick < 0) {
        hg_status(LT(a->fam == HG_K_WS ? "gui.hg_none_ws" : "gui.hg_none_col"), 3);
        return;
    }
    a->item = pick;
    ap_load_item();
    if (pat == -2 && a->cd && a->cd->nl > 0) { /* Livery-Eintrag */
        a->entry = a->cd->ns;
        a->vtmode = 1;
    }
    if (pat >= 0) a->pat = pat;
    if (newp_only && a->fam != HG_K_WS) a->vtmode = 1; /* neue Piloten: Farben fuer alle VTs vorgeschlagen */
    if (newp_only) a->newp = 1;
    else if (H.pilot >= 0 && H.pilot < H.ctx.np && H.ctx.p[H.pilot].d) a->pil[H.pilot] = 1;
    a->pick = 1u << H.vt;
    H.so[SR_DLG] = 0;
    H.dlg = DLG_APPLY;
}

/* W927: Apply aus der Collection (kein VT-Kontext): "All VTs" bzw. Matrix statt "Only <VT>" */
static void ap_open_coll(int item, int fam, int pat)
{
    ap_open(item, 0, fam, pat);
    if (H.dlg != DLG_APPLY) return;
    H.ap.vtctx = 0;
    ap_ctx_fix();
}

/* W927: ohne VT-Kontext zeigt die Vorschau einen VT, der wirklich etwas bekommt (erster angehakter bzw. erster des
 * Eintrags), nicht den zuletzt in Pilots gewaehlten */
static void ap_shown_vt(void)
{
    hg_apply_t *a = &H.ap;
    int vts[32], nv = vt_list(vts), i, c, hit = 0, first = -1;
    if (a->vtctx) return;
    for (i = 0; i < nv; i++) {
        const int v = vts[i];
        int on = 0;
        if (a->fam == HG_K_WS) {
            if (a->wsscope == 2)
                for (c = 0; c < 3; c++) on |= ap_mon(v, c);
            else on = ap_vt_in(v);
        } else {
            on = a->vtmode == 1 || (a->vtmode == 3 && ap_mrow_any(v));
        }
        if (on && first < 0) first = v;
        if (on && v == a->vt) hit = 1;
    }
    if (!hit && first >= 0) a->vt = first;
}

static void ap_targets(int pi, int *vts, int *nv)
{
    const hg_apply_t *a = &H.ap;
    int all[32], n = vt_list(all), i;
    (void)pi;
    *nv = 0;
    for (i = 0; i < n; i++) {
        const int v = all[i];
        if (a->vtmode == 1 || (a->vtmode == 0 && v == a->vt) || (a->vtmode == 2 && ((a->pick >> v) & 1u)) ||
            (a->vtmode == 3 && ap_mrow_any(v)))
            vts[(*nv)++] = v;
    }
}

static int ap_npilots(void)
{
    int i, n = H.ap.newp;
    for (i = 0; i < H.ctx.np; i++) n += H.ap.pil[i];
    return n;
}

/* Plan bauen (auch fuer die Vorschau-Zahlen). Rueckgabe 0 = ok. */
static int ap_plan(hg_tx_t *t, int *own_total)
{
    hg_apply_t *a = &H.ap;
    const hg_item_t *it = &H.it[a->item];
    const int o = src_to_o(it->src);
    char lab[120];
    int pi, i, vts[32], nv;
    *own_total = 0;
    if (hg_tx_begin(&H.ctx, t) != 0) return -1;
    for (pi = 0; pi < H.ctx.np; pi++) {
        if (!a->pil[pi] || !H.ctx.p[pi].d) continue;
        if (a->fam == HG_K_WS) {
            if (!a->wd) continue;
            if (a->wsscope == 0) {
                int ty, any = 0;
                for (ty = 0; ty < 3; ty++) {
                    lwp_entry e;
                    const int k = a->wsfrom[ty] >= 0 ? ap_has(a->vt, a->wsfrom[ty]) : -1;
                    if (k < 0) continue;
                    e = a->wd->e[k];
                    e.type = (uint8_t)ty;
                    any |= hg_tx_set(&H.ctx, t, pi, &e) >= 0;
                }
                _snprintf_s(lab, sizeof lab, _TRUNCATE, LT("gui.hg_part_of"), it->e.name);
                if (any) hg_tx_ws_origin(&H.ctx, t, pi, a->vt, o, it->ref, lab);
            } else { /* alle Saetze des Eintrags bzw. (W927 Matrix) die angehakten, jeweils TYPE X -> TYPE X */
                uint32_t done = 0, part = 0;
                for (i = 0; i < a->wd->n; i++) {
                    if (a->wsscope == 2 && !ap_mon(a->wd->e[i].vt, a->wd->e[i].type)) {
                        part |= 1u << a->wd->e[i].vt;
                        continue;
                    }
                    hg_tx_set(&H.ctx, t, pi, &a->wd->e[i]);
                    done |= 1u << a->wd->e[i].vt;
                }
                _snprintf_s(lab, sizeof lab, _TRUNCATE, LT("gui.hg_part_of"), it->e.name);
                for (i = 0; i < 32; i++)
                    if ((done >> i) & 1u) hg_tx_ws_origin(&H.ctx, t, pi, i, o, it->ref, (part >> i) & 1u ? lab : it->e.name);
            }
            continue;
        }
        ap_targets(pi, vts, &nv);
        for (i = 0; i < nv; i++) {
            const int v = vts[i];
            if (ap_is_liv()) {
                const lcs_livery *l = ap_livery();
                int p;
                for (p = 0; p < HG_NPAT && l; p++) {
                    char pl[140];
                    if (a->vtmode == 3 && !ap_mon(v, p)) continue; /* W927 Matrix: nur angehakte Patterns */
                    *own_total += !hg_pat_factory(&H.rom, H.ctx.p[pi].d, v, p);
                    _snprintf_s(pl, sizeof pl, _TRUNCATE, "%s (%s)", l->name, lcs_pat_short(p));
                    hg_tx_pattern(&H.ctx, t, pi, v, p, &l->pat[p], a->ovw, o, it->ref, pl);
                }
            } else if (ap_scheme()) {
                *own_total += !hg_pat_factory(&H.rom, H.ctx.p[pi].d, v, a->pat);
                hg_tx_pattern(&H.ctx, t, pi, v, a->pat, ap_scheme(), a->ovw, o, it->ref, a->cd->s[a->entry].name);
            }
        }
    }
    if (a->newp && a->fam == HG_K_WS && a->wd) {
        static lwj_doc_t cur;
        lwj_doc_t *m = (lwj_doc_t *)calloc(1, sizeof *m);
        const int k = wpx_active(&cur);
        int n;
        if (!m) return -1;
        t->newp = 1;
        if (it->src == HG_SRC_INCL && a->wsscope == 1) { /* Matrix-Teilauswahl (2) = eigene Vorgabe wie "nur dieser VT" */
            t->newp_own = 0;
            free(m);
        } else {
            lwp_entry add[LWJ_MAXSETS];
            int na = 0, ty;
            if (a->wsscope == 0) {
                for (ty = 0; ty < 3; ty++) {
                    const int kk = a->wsfrom[ty] >= 0 ? ap_has(a->vt, a->wsfrom[ty]) : -1;
                    if (kk < 0) continue;
                    add[na] = a->wd->e[kk];
                    add[na++].type = (uint8_t)ty;
                }
            } else {
                for (i = 0; i < a->wd->n && na < LWJ_MAXSETS; i++)
                    if (a->wsscope != 2 || ap_mon(a->wd->e[i].vt, a->wd->e[i].type)) add[na++] = a->wd->e[i];
            }
            *m = *a->wd;
            n = lwj_merge(k >= 0 && g_loc_wpreset ? cur.e : NULL, k >= 0 && g_loc_wpreset ? cur.n : 0, add, na, m->e,
                          LWJ_MAXSETS, NULL);
            if (n <= 0) {
                free(m);
                return -1;
            }
            m->n = n;
            if (k >= 0 && g_loc_wpreset && cur.n > na) { /* gemischt: Name zeigt beides */
                _snprintf_s(m->name, sizeof m->name, _TRUNCATE, "%s + %s", cur.name, it->e.name);
                if (strlen(m->name) > 80) m->name[80] = 0;
            }
            t->newp_own = 1;
            t->newp_doc = m;
        }
    }
    if (a->newp && a->fam != HG_K_WS && a->cd && H.rom.ok) { /* 2b: Farben fuer neue Piloten (Tabelle fuer den Haken) */
        static lcr_entry cur[LCR_MAXE];
        lcr_entry add[LCR_MAXE];
        int nadd = 0, ncur = 0, vts[32], nv, p;
        char nm[96];
        wchar_t w[1200];
        ap_targets(0, vts, &nv);
        for (i = 0; i < nv && nadd < LCR_MAXE - 4; i++) {
            if (ap_is_liv() && ap_livery()) {
                for (p = 0; p < HG_NPAT; p++)
                    if (a->vtmode != 3 || ap_mon(vts[i], p)) hg_lcr_from_lcs(&ap_livery()->pat[p], vts[i], p, &add[nadd++]);
            } else if (ap_scheme()) {
                hg_lcr_from_lcs(ap_scheme(), vts[i], a->pat, &add[nadd++]);
            }
        }
        if (H.ncol_on) { /* bisherige Vorgabe bleibt fuer die uebrigen VTs/Patterns */
            ncol_path(w, 1200);
            ncur = max(0, hg_lcr_load(w, cur, LCR_MAXE, nm, sizeof nm));
        }
        t->ncol = (lcr_entry *)calloc(LCR_MAXE, sizeof *t->ncol);
        if (!t->ncol) return -1;
        memcpy(t->ncol, cur, sizeof *cur * (size_t)ncur);
        t->nncol = hg_lcr_merge(t->ncol, ncur, LCR_MAXE, add, nadd);
        t->newp_col = 1;
        _snprintf_s(t->ncol_name, sizeof t->ncol_name, _TRUNCATE, "%s", ap_is_liv() && ap_livery() ? ap_livery()->name
                                                                       : a->cd->s[a->entry].name);
        hg_u8_cut(t->ncol_name, sizeof t->ncol_name - 1);
        if (ncur > 0 && H.ncol_name[0] && strcmp(H.ncol_name, t->ncol_name)) {
            _snprintf_s(t->ncol_name, sizeof t->ncol_name, _TRUNCATE, "%s + %s", H.ncol_name,
                        ap_is_liv() && ap_livery() ? ap_livery()->name : a->cd->s[a->entry].name);
            hg_u8_cut(t->ncol_name, 80); /* R1: Mischname nur an Zeichengrenzen kuerzen */
        }
    }
    return 0;
}

static void ap_apply(void)
{
    hg_tx_t t;
    int own, rc, i;
    char lab[200], err[200], msg[600];
    const hg_item_t *it;
    if (H.ap.item < 0 || H.ap.item >= H.ni) { /* R1: Eintrag verschwunden - nichts schreiben */
        hg_status(LT("gui.hg_gone"), 2);
        H.dlg = DLG_NONE;
        return;
    }
    for (i = 0; i < HG_MAXP; i++)
        if (H.ap.pil[i] && (i >= H.ctx.np || !H.ctx.p[i].d)) {
            hg_status(LT("gui.hg_gone"), 2);
            H.dlg = DLG_NONE;
            return;
        }
    it = &H.it[H.ap.item];
    if (hg_running()) {
        hg_status(LT("gui.hg_ro_short"), 2);
        H.ro = 1;
        return;
    }
    if (ap_plan(&t, &own) != 0) {
        hg_tx_end(&t);
        hg_status(LT("gui.hg_err_plan"), 2);
        return;
    }
    _snprintf_s(lab, sizeof lab, _TRUNCATE, LT("gui.hg_lab_apply"), ap_is_liv() && ap_livery() ? ap_livery()->name
                                                                    : H.ap.cd && ap_scheme() ? H.ap.cd->s[H.ap.entry].name
                                                                                             : it->e.name);
    rc = hg_commit(&H.ctx, &t, lab, err, sizeof err);
    if (rc == 0 && t.changes == 0 && t.newp_col == 1) /* 2b: nur neue Piloten (Farben) */
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_applied_newp_col"), lab, t.nncol);
    else if (rc == 0) _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_applied"), lab, t.changes, t.skipped);
    else if (rc == 1 || rc == 2) _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_nothing"), t.skipped);
    else _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_fail"), err);
    hg_tx_end(&t);
    hg_status(msg, rc < 0 ? 2 : rc == 0 ? 1 : 3);
    H.dlg = DLG_NONE;
    hg_reload(0);
}

static void ap_item_label(int i, char *t, size_t cap)
{
    const hg_item_t *it = &H.it[i];
    if (it->kind == HG_K_WS)
        _snprintf_s(t, cap, _TRUNCATE, "[%s] %s \xC2\xB7 %d VT", LT(kind_key(it->kind)), it->e.name, it->nvts);
    else
        _snprintf_s(t, cap, _TRUNCATE, "[%s] %s", LT(kind_key(it->kind)), it->e.name);
}

static void ap_entry_label(int e, char *t, size_t cap)
{
    const lcs_doc_t *d = H.ap.cd;
    if (!d) {
        t[0] = 0;
        return;
    }
    if (e < d->ns)
        _snprintf_s(t, cap, _TRUNCATE, "%s \xC2\xB7 %s \xC2\xB7 %s", d->s[e].name,
                    d->s[e].vt >= 0 ? lcs_vt_name(d->s[e].vt) : LT("gui.hg_any_vt"), lcs_pat_name(d->s[e].pattern));
    else
        _snprintf_s(t, cap, _TRUNCATE, "%s \xC2\xB7 %s", LT("gui.hg_k_liv"), d->l[e - d->ns].name);
}

static int vt_pick_box(int x, int y, int w)
{
    int vts[32], nv = vt_list(vts), i, off, cy, cols = 3, rh = S(24), h = S(190);
    off = scroll_begin(SR_PICK, x, y, w, h);
    cy = y + S(6) - off;
    for (i = 0; i < nv; i++) {
        const int cx = x + S(8) + (i % cols) * ((w - S(16)) / cols), yy = cy + (i / cols) * rh;
        check(cx, yy, (w - S(16)) / cols - S(4), lcs_vt_name(vts[i]), (H.ap.pick >> vts[i]) & 1u, HX_AP_VTPICK, vts[i], 1, 0,
              HC_TEXT);
    }
    scroll_end(SR_PICK, ((nv + cols - 1) / cols) * rh + S(12));
    hring(x, y, w, h, HC_LINE, 255, S(6), 1);
    btn(x, y + h + S(6), S(70), S(26), LT("gui.hg_all"), HX_AP_VTALL, 0, BS_MINI, 1, NULL);
    btn(x + S(78), y + h + S(6), S(70), S(26), LT("gui.hg_none"), HX_AP_VTNONE, 0, BS_MINI, 1, NULL);
    return h + S(40);
}

/* W927: Matrix "Choose VTs and types/patterns" - Zeile je VT, Spalten TYPE A/B/C bzw. Patterns (Schema: das eine
 * Pattern), je Zelle Haken + Zustand gegen die angehakten Piloten (Tooltip: Inhalt), Alle / Keine / Changed only,
 * Haken am VT-Namen = ganze Zeile, am Spaltenkopf = ganze Spalte, Zaehler. Rueckgabe Hoehe. */
static const char *ap_st_key(int st)
{
    return st == AP_ST_NEW ? "gui.hg_m_st_new" : st == AP_ST_CHG ? "gui.hg_m_st_chg" : "gui.hg_m_st_same";
}

static const char *ap_tip_key(int ws, int st)
{
    if (st == AP_ST_NEW) return ws ? "gui.hg_m_tip_new_ws" : "gui.hg_m_tip_new_col";
    if (st == AP_ST_CHG) return ws ? "gui.hg_m_tip_chg_ws" : "gui.hg_m_tip_chg_col";
    return "gui.hg_m_tip_same";
}

static int ap_matrix_box(int x, int y, int w)
{
    hg_apply_t *a = &H.ap;
    const int ws = a->fam == HG_K_WS, nc = ap_mcols(), rh = S(28), bw = S(16);
    int vts[32], nv = ap_mrows(vts), i, c, cn = S(110), cw, yy = y, off, cy, vh, tot = 0, n = ap_mcount(&tot), anyp = 0;
    char t[700], ln[300], ln2[300];
    for (i = 0; i < H.ctx.np; i++) anyp |= a->pil[i] && H.ctx.p[i].d;
    /* Spaltenbreiten: VT-Name so breit wie der laengste (Haken + Name), Rest gleich auf die Spalten */
    for (i = 0; i < nv; i++) cn = max(cn, htw(HF_SMALL, lcs_vt_name(vts[i])) + bw + S(30));
    cn = min(cn, (w - S(14)) * 2 / 5);
    cw = min((w - S(14) - cn) / max(1, nc), S(200)); /* kompakt: breite Fenster ziehen die Spalten nicht auseinander */
    w = min(w, cn + nc * cw + S(14));
    /* Knoepfe + Zaehler */
    {
        const char *bl[3] = { LT("gui.hg_all"), LT("gui.hg_none"), LT("gui.hg_m_changed") };
        const int bid[3] = { HX_AP_MALL, HX_AP_MNONE, HX_AP_MCHG };
        int bx = x, k;
        for (k = 0; k < 3; k++) {
            const int b = btn_w(bl[k], BS_MINI);
            btn(bx, yy, b, S(26), bl[k], bid[k], 0, BS_MINI, k < 2 || anyp, k == 2 && !anyp ? LT("gui.hg_m_chg_nop") : NULL);
            bx += b + S(8);
        }
        _snprintf_s(t, sizeof t, _TRUNCATE, LT(ws ? "gui.hg_m_count_ws" : "gui.hg_m_count_col"), n, tot);
        {
            const int tw = htw(HF_SMALL, t) + S(4);
            if (bx + S(8) + tw > x + w) yy += S(30), bx = x; /* schmal: Zaehler in eigene Zeile */
            htext(HF_SMALL, t, x + w - tw, yy, tw, S(26), n ? HC_MUTED : HC_WARN, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
        }
        yy += S(34);
    }
    /* Kopf: Spalten mit Haken (ganze Spalte) */
    htext1(HF_MINI, LT("gui.hg_m_vt"), x + S(8), yy, cn, S(26), HC_MUTED);
    for (c = 0; c < nc; c++) {
        int on = 0, has = 0;
        const char *hd;
        for (i = 0; i < nv; i++) {
            has += ap_mhas(vts[i], c);
            on += ap_mon(vts[i], c);
        }
        if (ws) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_type"), 'A' + c);
        else strcpy_s(t, sizeof t, lcs_pat_name(ap_is_liv() ? c : a->pat));
        hd = htw(HF_MINI, t) + bw + S(14) <= cw ? t : ws ? t : lcs_pat_short(ap_is_liv() ? c : a->pat);
        cbox(x + cn + c * cw, yy + (S(26) - bw) / 2, on == 0 ? 0 : on == has ? 1 : 2, has > 0, is_hot(HX_AP_MCOL, c));
        htext1(HF_MINI, hd, x + cn + c * cw + bw + S(6), yy, cw - bw - S(10), S(26), HC_MUTED);
        hit_add(x + cn + c * cw, yy, cw - S(4), S(26), HX_AP_MCOL, c, has > 0, hd == t ? NULL : t);
    }
    yy += S(28);
    hline(x, yy, w, 1, HC_LINE);
    yy += S(2);
    /* Zeilen (eigener Scrollbereich, wenn viele VTs) */
    vh = min(nv * rh + S(4), max(S(140), H.ch * 38 / 100));
    off = scroll_begin(SR_PICK, x, yy, w, vh);
    cy = yy + S(2) - off;
    for (i = 0; i < nv; i++) {
        const int v = vts[i], ry = cy + i * rh;
        int on = 0, has = 0;
        if (ry + rh < yy || ry > yy + vh) continue;
        if (i & 1) hfill(x, ry, w - S(10), rh, HC_PANEL2, 140, S(4));
        for (c = 0; c < nc; c++) {
            has += ap_mhas(v, c);
            on += ap_mon(v, c);
        }
        cbox(x + S(8), ry + (rh - bw) / 2, on == 0 ? 0 : on == has ? 1 : 2, has > 0, is_hot(HX_AP_MROW, v));
        htext1(HF_SMALL, lcs_vt_name(v), x + S(8) + bw + S(8), ry, cn - bw - S(20), rh, HC_TEXT);
        hit_add(x, ry, cn - S(6), rh, HX_AP_MROW, v, has > 0, NULL);
        for (c = 0; c < nc; c++) {
            const int cx = x + cn + c * cw;
            int st;
            if (!ap_mhas(v, c)) {
                htext1(HF_MINI, "\xE2\x80\x93", cx + S(4), ry, cw - S(8), rh, HC_DIM); /* Satz nicht im Eintrag */
                continue;
            }
            st = ap_mstate(v, c);
            cbox(cx, ry + (rh - bw) / 2, ap_mon(v, c), 1, is_hot(HX_AP_MCELL, v * 4 + c));
            if (st != AP_ST_NONE)
                htext1(HF_MINI, LT(ap_st_key(st)), cx + bw + S(6), ry, cw - bw - S(10), rh,
                       st == AP_ST_NEW ? HC_OK : st == AP_ST_CHG ? HC_ACC2 : HC_DIM);
            /* Tooltip: Inhalt des Satzes bzw. Pattern + Zustand */
            if (ws) {
                const lwp_entry *pe = &a->wd->e[ap_has(v, c)];
                char ty[40];
                _snprintf_s(ty, sizeof ty, _TRUNCATE, LT("gui.hg_type"), 'A' + c);
                ws_line(pe, 1, ln, sizeof ln, 0);
                ws_line(pe, 1, ln2, sizeof ln2, 1);
                _snprintf_s(t, sizeof t, _TRUNCATE, "%s \xC2\xB7 %s\n%s\n%s%s%s", lcs_vt_name(v), ty, ln, ln2,
                            st != AP_ST_NONE ? "\n" : "", st != AP_ST_NONE ? LT(ap_tip_key(1, st)) : "");
            } else {
                _snprintf_s(t, sizeof t, _TRUNCATE, "%s \xC2\xB7 %s%s%s", lcs_vt_name(v), lcs_pat_name(ap_is_liv() ? c : a->pat),
                            st != AP_ST_NONE ? "\n" : "", st != AP_ST_NONE ? LT(ap_tip_key(0, st)) : "");
            }
            hit_add(cx, ry, cw - S(4), rh, HX_AP_MCELL, v * 4 + c, 1, t);
        }
    }
    scroll_end(SR_PICK, nv * rh + S(4));
    hring(x, yy - S(31), w, vh + S(31), HC_LINE, 255, S(6), 1);
    yy += vh + S(8);
    /* Legende bzw. Hinweis */
    if (!n) yy += htextw(HF_SMALL, LT("gui.hg_m_none_sel"), x, yy, w, HC_WARN) + S(4);
    yy += htextw(HF_TINY, LT(!anyp ? "gui.hg_m_leg_nop" : ws ? "gui.hg_m_leg_ws" : "gui.hg_m_leg_col"), x, yy, w, HC_DIM) + S(4);
    return yy - y;
}

static int ap_section(int x, int y, int w, const char *t)
{
    htext1(HF_MINI, t, x, y, w, S(18), HC_MUTED);
    return S(22);
}

static void dlg_apply(void)
{
    hg_apply_t *a = &H.ap;
    const hg_item_t *it = &H.it[a->item];
    int x, y, w = S(1200), h = S(800), yy, off, cy, i, lx, rx, rw;
    char t[600];
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_ap_title"), it->e.name);
    dlg_frame(&x, &y, &w, &h, t, NULL);
    { /* Schritte rechts im Kopf: aktueller Schritt in der Akzentfarbe */
        const int w1 = htw(a->step == 1 ? HF_BADGE : HF_TINY, LT("gui.hg_step1")),
                  w2 = htw(a->step == 2 ? HF_BADGE : HF_TINY, LT("gui.hg_step2")), ws = htw(HF_TINY, "\xC2\xB7");
        int sx = x + w - S(18) - w2;
        htext1(a->step == 2 ? HF_BADGE : HF_TINY, LT("gui.hg_step2"), sx, y, w2 + S(2), S(52), a->step == 2 ? HC_ACC2 : HC_DIM);
        sx -= S(8) + ws;
        htext1(HF_TINY, "\xC2\xB7", sx, y, ws + S(2), S(52), HC_DIM); /* W922 N2 */
        sx -= S(8) + w1;
        htext1(a->step == 1 ? HF_BADGE : HF_TINY, LT("gui.hg_step1"), sx, y, w1 + S(2), S(52), a->step == 1 ? HC_ACC2 : HC_DIM);
    }
    off = scroll_begin(SR_DLG, x + S(2), y + S(53), w - S(4), h - S(53) - S(59));
    cy = y + S(66) - off;
    yy = cy;
    lx = x + S(18);
    if (a->step == 1) {
        int ow = 0;
        /* Eintrag */
        htext1(HF_SMALL, LT("gui.hg_item"), lx, yy, S(90), S(32), HC_MUTED);
        ap_item_label(a->item, t, sizeof t);
        dropdown(lx + S(90), yy, min(S(560), w - S(300)), S(32), t, HX_AP_ITEM, 0, 1);
        badge(lx + S(100) + min(S(560), w - S(300)), yy + S(6), src_to_o(it->src), NULL, 0);
        yy += S(42);
        if (a->fam != HG_K_WS && a->cd && a->cd->ns + a->cd->nl > 1) {
            htext1(HF_SMALL, LT(ap_is_liv() ? "gui.hg_livery" : "gui.hg_scheme"), lx, yy, S(90), S(32), HC_MUTED);
            ap_entry_label(a->entry, t, sizeof t);
            dropdown(lx + S(90), yy, min(S(560), w - S(300)), S(32), t, HX_AP_ENTRY, 0, 1);
            yy += S(42);
        }
        /* Piloten links, Ziel rechts */
        {
            int ly = yy + ap_section(lx, yy, S(150), LT("gui.hg_sec_pilots"));
            if (H.ctx.np > 1) { /* W922: alle Piloten mit einem Klick */
                const int aw = htw(HF_SMALL, LT("gui.hg_ap_all")) + 2;
                btn(lx + S(240) - aw, yy - S(3), aw, S(22), LT("gui.hg_ap_all"), HX_AP_PALL, 0, BS_LINK, 1, NULL);
            }
            for (i = 0; i < H.ctx.np; i++) {
                _snprintf_s(t, sizeof t, _TRUNCATE, "%s  \xC2\xB7  %s", H.ctx.p[i].name, LT(mode_key(H.ctx.p[i].mode)));
                ly += check(lx, ly, S(240), t, a->pil[i], HX_AP_PILOT, i, H.ctx.p[i].d != NULL, 0, HC_TEXT);
            }
            ly += check(lx, ly, S(240), LT("gui.hg_newp"), a->newp, HX_AP_NEWP, 0, a->fam == HG_K_WS || H.rom.ok, 0, HC_ACC2);
            ow = ly;
        }
        rx = lx + S(264);
        rw = x + w - S(18) - rx;
        {
            int ry = yy;
            if (a->fam == HG_K_WS) {
                const int has = ap_vt_in(a->vt);
                ry += ap_section(rx, ry, rw, LT("gui.hg_sec_take"));
                if (a->vtctx) { /* aus Pilots mit gewaehltem VT; aus der Collection (W927) kein "Only <VT>" */
                    _snprintf_s(t, sizeof t, _TRUNCATE, LT(has ? "gui.hg_only_vt" : "gui.hg_only_vt_no"), lcs_vt_name(a->vt));
                    ry += check(rx, ry, rw, t, a->wsscope == 0, HX_AP_WSSCOPE, 0, has, 1, HC_TEXT);
                }
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_all_pack_vts"), it->nvts);
                ry += check(rx, ry, rw, t, a->wsscope == 1, HX_AP_WSSCOPE, 1, 1, 1, HC_TEXT);
                if (!a->vtctx) ry += check(rx, ry, rw, LT("gui.hg_m_choose_ws"), a->wsscope == 2, HX_AP_WSSCOPE, 2, 1, 1, HC_TEXT);
                ry += S(8);
                if (a->wsscope == 2) { /* W927 Matrix */
                    ry += ap_matrix_box(rx, ry, rw) + S(4);
                    {
                        const int nh = note_h(LT("gui.hg_m_note_ws"), rw);
                        note(rx, ry, rw, nh, LT("gui.hg_m_note_ws"), 0);
                        ry += nh;
                    }
                } else if (a->wsscope == 0) {
                    int ty, tp = -1;
                    const int c0 = S(90), c1 = S(200), c3 = S(28), cw2 = (rw - c0 - c1 - c3) / 2;
                    for (i = 0; i < H.ctx.np && tp < 0; i++)
                        if (a->pil[i] && H.ctx.p[i].d) tp = i;
                    htext1(HF_MINI, LT("gui.hg_th_type"), rx, ry, c0, S(22), HC_MUTED);
                    htext1(HF_MINI, LT("gui.hg_th_take"), rx + c0, ry, c1, S(22), HC_MUTED);
                    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_th_now"), tp >= 0 ? H.ctx.p[tp].name : LT("gui.hg_newp"));
                    htext1(HF_MINI, t, rx + c0 + c1 + S(8), ry, cw2, S(22), HC_MUTED);
                    htext1(HF_MINI, LT("gui.hg_th_after"), rx + c0 + c1 + cw2 + c3, ry, cw2, S(22), HC_MUTED);
                    ry += S(24);
                    hline(rx, ry, rw, 1, HC_LINE);
                    ry += S(4);
                    for (ty = 0; ty < 3; ty++) {
                        lwp_entry ce[3];
                        int cok[3];
                        char ln[300];
                        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_type"), 'A' + ty);
                        htext1(HF_SEMI, t, rx, ry, c0, S(40), HC_TEXT);
                        if (a->wsfrom[ty] < 0) strcpy_s(t, sizeof t, LT("gui.hg_keep"));
                        else _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_pack_type"), 'A' + a->wsfrom[ty]);
                        dropdown(rx + c0, ry + S(4), c1 - S(10), S(30), t, HX_AP_WSFROM, ty, 1);
                        if (tp >= 0) {
                            hg_sets_read(H.ctx.p[tp].d, a->vt, ce, cok);
                            ws_line(&ce[ty], cok[ty], ln, sizeof ln, 0);
                            htext1(HF_MINI, ln, rx + c0 + c1 + S(8), ry + S(2), cw2 - S(8), S(18), HC_TEXT);
                            ws_line(&ce[ty], cok[ty], ln, sizeof ln, 1);
                            htext1(HF_MINI, ln, rx + c0 + c1 + S(8), ry + S(19), cw2 - S(8), S(18), HC_MUTED);
                        } else {
                            htext1(HF_MINI, LT("gui.hg_newp_cur"), rx + c0 + c1 + S(8), ry, cw2, S(40), HC_MUTED);
                        }
                        htext1(HF_SMALL, "\xE2\x86\x92", rx + c0 + c1 + cw2, ry, c3, S(40), HC_DIM);
                        if (a->wsfrom[ty] < 0) {
                            htext1(HF_MINI, LT("gui.hg_unchanged"), rx + c0 + c1 + cw2 + c3, ry, cw2, S(40), HC_DIM);
                        } else {
                            const lwp_entry *pe = &a->wd->e[ap_has(a->vt, a->wsfrom[ty])];
                            ws_line(pe, 1, ln, sizeof ln, 0);
                            htext1(HF_MINI, ln, rx + c0 + c1 + cw2 + c3, ry + S(2), cw2, S(18), HC_TEXT);
                            ws_line(pe, 1, ln, sizeof ln, 1);
                            htext1(HF_MINI, ln, rx + c0 + c1 + cw2 + c3, ry + S(19), cw2, S(18), HC_MUTED);
                        }
                        ry += S(42);
                        hline(rx, ry - S(2), rw, 1, HC_LINE2);
                    }
                    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_ws_note_this"), lcs_vt_name(a->vt));
                    ry += S(6);
                    {
                        const int nh = note_h(t, rw);
                        note(rx, ry, rw, nh, t, 0);
                        ry += nh;
                    }
                } else {
                    size_t o = 0;
                    int vts[32], nv = vt_list(vts), cnt = 0;
                    for (i = 0; i < nv && o < sizeof t - 40; i++)
                        if ((it->vtmask >> vts[i]) & 1u)
                            o += (size_t)_snprintf_s(t + o, sizeof t - o, _TRUNCATE, "%s%s", cnt++ ? ", " : "", lcs_vt_name(vts[i]));
                    {
                        char n2[900];
                        _snprintf_s(n2, sizeof n2, _TRUNCATE, LT("gui.hg_ws_note_all"), it->nvts == 31 ? LT("gui.hg_all31") : t);
                        {
                            const int nh = note_h(n2, rw);
                            note(rx, ry, rw, nh, n2, 0);
                            ry += nh;
                        }
                    }
                }
            } else {
                const int liv = ap_is_liv();
                if (!a->vtctx && !liv && ap_scheme()) { /* W927: Pattern zuerst - die Matrix zeigt den Zustand darin */
                    ry += ap_section(rx, ry, rw, LT("gui.hg_sec_into"));
                    dropdown(rx, ry, S(240), S(32), lcs_pat_name(a->pat), HX_AP_PAT, 0, 1);
                    swatch(rx + S(256), ry + S(4), min(S(300), rw - S(260)), S(24), NULL, ap_scheme(), a->vt, a->pat, 0, -1, 0);
                    ry += S(42);
                }
                ry += ap_section(rx, ry, rw, LT("gui.hg_sec_vts"));
                if (!a->vtctx) { /* W927: aus der Collection - alle VTs oder Matrix */
                    ry += check(rx, ry, rw, LT(liv ? "gui.hg_vt_all_rec" : "gui.hg_vt_all"), a->vtmode == 1, HX_AP_VTMODE, 1, 1, 1, HC_TEXT);
                    ry += check(rx, ry, rw, LT(liv ? "gui.hg_m_choose_liv" : "gui.hg_m_choose_col"), a->vtmode == 3, HX_AP_VTMODE, 3, 1, 1,
                                HC_TEXT);
                    if (a->vtmode == 3) ry += S(4) + ap_matrix_box(rx, ry + S(4), rw);
                } else if (liv) {
                    ry += check(rx, ry, rw, LT("gui.hg_vt_all_rec"), a->vtmode == 1, HX_AP_VTMODE, 1, 1, 1, HC_TEXT);
                    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_vt_only"), lcs_vt_name(a->vt));
                    ry += check(rx, ry, rw, t, a->vtmode == 0, HX_AP_VTMODE, 0, 1, 1, HC_TEXT);
                } else {
                    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_vt_only"), lcs_vt_name(a->vt));
                    ry += check(rx, ry, rw, t, a->vtmode == 0, HX_AP_VTMODE, 0, 1, 1, HC_TEXT);
                    ry += check(rx, ry, rw, LT("gui.hg_vt_all"), a->vtmode == 1, HX_AP_VTMODE, 1, 1, 1, HC_TEXT);
                }
                if (a->vtctx) {
                    ry += check(rx, ry, rw, LT("gui.hg_vt_pick"), a->vtmode == 2, HX_AP_VTMODE, 2, 1, 1, HC_TEXT);
                    if (a->vtmode == 2) ry += vt_pick_box(rx, ry + S(4), min(rw, S(560))) + S(6);
                }
                ry += S(8);
                if (liv && ap_livery()) {
                    const char *nk = a->vtmode == 3 ? "gui.hg_m_note_liv" : "gui.hg_liv_note";
                    liv_swatches(rx, ry, min(rw, S(560)), ap_livery()->pat, a->vt);
                    ry += S(46);
                    {
                        const int nh = note_h(LT(nk), rw);
                        note(rx, ry, rw, nh, LT(nk), 0);
                        ry += nh;
                    }
                } else if (ap_scheme() && !a->vtctx) {
                    const int nh = note_h(LT("gui.hg_col_note"), rw);
                    note(rx, ry, rw, nh, LT("gui.hg_col_note"), 0);
                    ry += nh;
                } else if (ap_scheme()) {
                    ry += ap_section(rx, ry, rw, LT("gui.hg_sec_into"));
                    dropdown(rx, ry, S(240), S(32), lcs_pat_name(a->pat), HX_AP_PAT, 0, 1);
                    swatch(rx + S(256), ry + S(4), min(S(300), rw - S(260)), S(24), NULL, ap_scheme(), a->vt, a->pat, 0, -1, 0);
                    ry += S(42);
                    {
                        const int nh = note_h(LT("gui.hg_col_note"), rw);
                        note(rx, ry, rw, nh, LT("gui.hg_col_note"), 0);
                        ry += nh;
                    }
                }
            }
            yy = max(ow, ry) + S(10);
        }
    } else {
        /* Vorschau: je Pilot alt -> neu (gezeigt: der gewaehlte VT) */
        hg_tx_t t2;
        int own = 0, vts[32], nv, pi;
        const int liv = ap_is_liv();
        if (ap_plan(&t2, &own) != 0) memset(&t2, 0, sizeof t2);
        ap_targets(0, vts, &nv);
        if (a->fam == HG_K_WS) {
            if (a->wsscope == 2) {
                int tot = 0;
                const int n = ap_mcount(&tot);
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_pv_ws_sel"), ap_npilots(), lcs_vt_name(a->vt), n, tot, it->e.name);
            } else {
                _snprintf_s(t, sizeof t, _TRUNCATE, LT(a->wsscope == 0 ? "gui.hg_pv_ws_this" : "gui.hg_pv_ws_all"), ap_npilots(),
                            lcs_vt_name(a->vt), it->e.name, it->nvts);
            }
        } else {
            if (liv && a->vtmode == 3) /* W927 Matrix: angehakte Patterns statt "alle 4" */
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_pv_liv_sel"), ap_npilots(), ap_mcount(NULL), nv);
            else
                _snprintf_s(t, sizeof t, _TRUNCATE, LT(liv ? "gui.hg_pv_liv" : "gui.hg_pv_col"), ap_npilots(), nv, lcs_pat_name(a->pat));
        }
        yy += htextw(HF_SMALL, t, lx, yy, w - S(36), HC_TEXT) + S(6);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_pv_counts"), t2.changes, t2.skipped);
        yy += htextw(HF_SMALL, t, lx, yy, w - S(36), t2.skipped ? HC_WARN : HC_MUTED) + S(4);
        if (a->fam != HG_K_WS) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_pv_shown"), lcs_vt_name(a->vt));
            yy += htextw(HF_TINY, t, lx, yy, w - S(36), HC_DIM) + S(8);
        }
        /* Tabelle */
        {
            const int c0 = S(170), ca = (w - S(36) - c0 - S(40)) / 2;
            htext1(HF_MINI, LT("gui.hg_th_pilot"), lx, yy, c0, S(20), HC_MUTED);
            htext1(HF_MINI, LT("gui.hg_th_nowc"), lx + c0, yy, ca, S(20), HC_MUTED);
            htext1(HF_MINI, LT("gui.hg_th_after"), lx + c0 + ca + S(40), yy, ca, S(20), HC_MUTED);
            yy += S(22);
            hline(lx, yy, w - S(36), 1, HC_LINE);
            yy += S(6);
            for (pi = 0; pi < H.ctx.np; pi++) {
                const int rh = liv ? S(48) : a->fam == HG_K_WS && a->wsscope == 0 ? S(130) : S(44);
                if (!a->pil[pi] || !H.ctx.p[pi].d) continue;
                htext1(HF_SEMI, H.ctx.p[pi].name, lx, yy, c0, S(24), HC_TEXT);
                if (a->fam == HG_K_WS) {
                    lwp_entry e0[3], e1[3];
                    int k0[3], k1[3], ty, yo;
                    if (a->wsscope != 0) { /* alle bzw. Matrix (W927): Herkunft des gezeigten VT */
                        char lb[200];
                        const int o0 = ws_chip(pi, a->vt, lb, sizeof lb);
                        badge(lx + c0, yy, o0, o0 == HG_O_FACTORY ? NULL : lb, ca - S(10));
                        badge(lx + c0 + ca + S(40), yy, src_to_o(it->src), it->e.name, ca - S(10));
                    } else {
                        hg_sets_read(H.ctx.p[pi].d, a->vt, e0, k0);
                        hg_sets_read(t2.w[pi] ? t2.w[pi] : H.ctx.p[pi].d, a->vt, e1, k1);
                        for (ty = 0, yo = yy; ty < 3; ty++, yo += S(42)) {
                            char ln[300];
                            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_type"), 'A' + ty);
                            htext1(HF_TINY, t, lx + S(10), yo + S(22), c0, S(18), HC_MUTED);
                            ws_line(&e0[ty], k0[ty], ln, sizeof ln, 0);
                            htext1(HF_MINI, ln, lx + c0, yo, ca - S(10), S(18), HC_TEXT);
                            ws_line(&e0[ty], k0[ty], ln, sizeof ln, 1);
                            htext1(HF_MINI, ln, lx + c0, yo + S(17), ca - S(10), S(18), HC_MUTED);
                            ws_line(&e1[ty], k1[ty], ln, sizeof ln, 0);
                            htext1(HF_MINI, ln, lx + c0 + ca + S(40), yo, ca - S(10), S(18), a->wsfrom[ty] >= 0 ? HC_TEXT : HC_DIM);
                            ws_line(&e1[ty], k1[ty], ln, sizeof ln, 1);
                            htext1(HF_MINI, ln, lx + c0 + ca + S(40), yo + S(17), ca - S(10), S(18), HC_MUTED);
                        }
                    }
                } else if (liv) {
                    int p;
                    const int pw = (ca - S(28)) / 4;
                    for (p = 0; p < HG_NPAT; p++) {
                        const int po = hg_cell_origin(&H.ctx, pi, a->vt, p, NULL);
                        swatch(lx + c0 + p * (pw + S(6)), yy + S(4), pw, S(22), hg_patc(H.ctx.p[pi].d, a->vt, p), NULL, a->vt, p,
                               po == HG_O_FACTORY, po, 0);
                        swatch(lx + c0 + ca + S(40) + p * (pw + S(6)), yy + S(4), pw, S(22),
                               t2.w[pi] ? hg_patc(t2.w[pi], a->vt, p) : hg_patc(H.ctx.p[pi].d, a->vt, p), NULL, a->vt, p, 0, -1, 0);
                    }
                } else {
                    const int po = hg_cell_origin(&H.ctx, pi, a->vt, a->pat, NULL);
                    swatch(lx + c0, yy + S(2), min(ca - S(20), S(260)), S(24), hg_patc(H.ctx.p[pi].d, a->vt, a->pat), NULL, a->vt,
                           a->pat, po == HG_O_FACTORY, po, 0);
                    htext1(HF_MINI, LT(origin_key(po)), lx + c0, yy + S(26), ca, S(16), HC_DIM);
                    swatch(lx + c0 + ca + S(40), yy + S(2), min(ca - S(20), S(260)), S(24),
                           t2.w[pi] ? hg_patc(t2.w[pi], a->vt, a->pat) : hg_patc(H.ctx.p[pi].d, a->vt, a->pat), NULL, a->vt, a->pat, 0,
                           -1, 0);
                    if (po != HG_O_FACTORY && !a->ovw)
                        htext1(HF_MINI, LT("gui.hg_kept_own"), lx + c0 + ca + S(40), yy + S(26), ca, S(16), HC_WARN);
                    else if (ap_scheme())
                        htext1(HF_MINI, a->cd->s[a->entry].name, lx + c0 + ca + S(40), yy + S(26), ca, S(16), HC_DIM);
                }
                htext1(HF_SMALL, "\xE2\x86\x92", lx + c0 + ca + S(8), yy, S(30), S(26), HC_DIM);
                yy += rh;
                hline(lx, yy - S(4), w - S(36), 1, HC_LINE2);
            }
            if (a->newp) {
                htext1(HF_SEMI, LT("gui.hg_newp"), lx, yy, c0, S(24), HC_ACC2);
                if (a->fam == HG_K_WS)
                    badge(lx + c0, yy, g_loc_wpreset ? HG_O_INCL : HG_O_FACTORY, g_loc_wpreset ? NULL : LT("gui.hg_newp_fac"), ca - S(10));
                else
                    badge(lx + c0, yy, H.ncol_on ? HG_O_MADE : HG_O_FACTORY, H.ncol_on ? H.ncol_name : LT("gui.hg_newp_colfac"), ca - S(10));
                htext1(HF_SMALL, "\xE2\x86\x92", lx + c0 + ca + S(8), yy, S(30), S(26), HC_DIM);
                badge(lx + c0 + ca + S(40), yy, src_to_o(it->src), t2.newp_col ? t2.ncol_name : it->e.name, ca - S(10));
                yy += S(30);
                if (a->fam != HG_K_WS) {
                    char tt[200];
                    _snprintf_s(tt, sizeof tt, _TRUNCATE, LT("gui.hg_pv_newp_col"), t2.nncol);
                    yy += htextw(HF_TINY, tt, lx + c0, yy, w - S(36) - c0, HC_DIM) + S(6);
                }
                yy += S(10);
            }
        }
        if (own > 0 && a->fam != HG_K_WS) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_ovw_q"), own);
            yy += S(6);
            yy += check(lx, yy, w - S(36), t, a->ovw, HX_AP_OVW, 0, 1, 0, HC_WARN) + S(4);
        }
        {
            const int nh = note_h(LT("gui.hg_bk_note"), w - S(36));
            note(lx, yy + S(6), w - S(36), nh, LT("gui.hg_bk_note"), 0);
            yy += nh + S(12);
        }
        hg_tx_end(&t2);
    }
    scroll_end(SR_DLG, yy - cy + S(10));
    H.dlg_want = S(66) + (yy - cy) + S(16) + S(59);
    {
        const int mnone = ap_matrix() && ap_mcount(NULL) == 0; /* W927: nichts angehakt */
        const int ok1 = ap_npilots() > 0 && !(a->fam != HG_K_WS && a->vtmode == 2 && !a->pick) && !mnone &&
                        !(a->fam == HG_K_WS && a->wsscope == 0 && a->wsfrom[0] < 0 && a->wsfrom[1] < 0 && a->wsfrom[2] < 0) &&
                        (a->fam == HG_K_WS ? a->wd && a->wd->n > 0 : ap_scheme() || ap_livery());
        dlg_foot(x, y, w, h, LT(a->step == 1 ? "gui.hg_preview" : "gui.hg_apply"), ok1 && !H.ro, a->step == 2,
                 ok1 ? NULL : LT(mnone ? "gui.hg_m_none_sel" : "gui.hg_pick_target"));
    }
    /* 17.12. (Nutzer): kein Farbanzeige-Schalter im Apply-Dialog (verwirrend) - die Vorschau nutzt die Wahl der Seite */
}

/* ---- Reset ---- */
static void rs_count(int *nws, int *npat)
{
    const hg_reset_t *r = &H.rs;
    int vts[32], nv = vt_list(vts), i, k;
    const hg_pilot_t *pl = pil_cur();
    *nws = *npat = 0;
    if (!pl) return;
    if (!pl->d) return;
    for (i = 0; i < nv; i++) {
        const int v = vts[i];
        if (!r->all && v != H.vt) continue;
        if (r->ws && hg_vt_has_sets(v) && !hg_sets_factory(pl->d, v)) (*nws)++;
        for (k = 0; k < HG_NPAT; k++)
            if (r->p[k] && H.rom.ok && !hg_pat_factory(&H.rom, pl->d, v, k)) (*npat)++;
    }
}

static void rs_open(int scope) /* scope: -1 VT, 0..3 Pattern, 4 Waffensaetze, 9 ganzer Pilot */
{
    int k;
    memset(&H.rs, 0, sizeof H.rs);
    H.rs.ws = scope == -1 || scope == HG_SLOT_WS || scope == 9;
    for (k = 0; k < HG_NPAT; k++) H.rs.p[k] = scope == -1 || scope == k || scope == 9;
    H.rs.all = scope == 9;
    H.dlg = DLG_RESET;
}

static void rs_do(void)
{
    hg_tx_t t;
    int vts[32], nv = vt_list(vts), i, k, rc, nws, npat;
    char err[200], lab[200], msg[600];
    if (hg_running()) {
        hg_status(LT("gui.hg_ro_short"), 2);
        return;
    }
    if (!pil_cur()) { /* R1: Pilot verschwunden - nichts schreiben */
        hg_status(LT("gui.hg_gone"), 2);
        H.dlg = DLG_NONE;
        return;
    }
    rs_count(&nws, &npat);
    if (hg_tx_begin(&H.ctx, &t) != 0) return;
    for (i = 0; i < nv; i++) {
        const int v = vts[i];
        if (!H.rs.all && v != H.vt) continue;
        if (H.rs.ws) hg_tx_ws_reset(&H.ctx, &t, H.pilot, v);
        for (k = 0; k < HG_NPAT; k++)
            if (H.rs.p[k]) hg_tx_pattern_reset(&H.ctx, &t, H.pilot, v, k);
    }
    _snprintf_s(lab, sizeof lab, _TRUNCATE, LT("gui.hg_lab_reset"), H.ctx.p[H.pilot].name,
                H.rs.all ? LT("gui.hg_all31") : lcs_vt_name(H.vt));
    rc = hg_commit(&H.ctx, &t, lab, err, sizeof err);
    if (rc == 0) _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_reset_done"), nws, npat);
    else if (rc > 0) strcpy_s(msg, sizeof msg, LT("gui.hg_reset_none"));
    else _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_fail"), err);
    hg_tx_end(&t);
    hg_status(msg, rc < 0 ? 2 : 1);
    H.dlg = DLG_NONE;
    hg_reload(0);
}

static void dlg_reset(void)
{
    int x, y, w = S(820), h = S(470), nws, npat, lx, rx, ly, ry, k;
    char t[400];
    const hg_pilot_t *pl = pil_cur();
    if (!pl) { /* R1 */
        H.dlg = DLG_NONE;
        return;
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_rs_title"), pl->name);
    dlg_frame(&x, &y, &w, &h, t, LT("gui.hg_rs_sub"));
    lx = x + S(18);
    rx = x + w / 2 + S(6);
    ly = ry = y + S(68);
    ly += ap_section(lx, ly, w / 2 - S(30), LT("gui.hg_sec_what"));
    ly += check(lx, ly, w / 2 - S(30), LT("gui.hg_type_abc"), H.rs.ws, HX_RS_WS, 0, 1, 0, HC_TEXT);
    for (k = 0; k < HG_NPAT; k++) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_rs_pat"), lcs_pat_name(k));
        ly += check(lx, ly, w / 2 - S(30), t, H.rs.p[k], HX_RS_PAT, k, H.rom.ok, 0, HC_TEXT);
    }
    ry += ap_section(rx, ry, w / 2 - S(30), LT("gui.hg_sec_where"));
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_vt_only"), lcs_vt_name(H.vt));
    ry += check(rx, ry, w / 2 - S(30), t, !H.rs.all, HX_RS_WHERE, 0, 1, 1, HC_TEXT);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_rs_all"), pl->name);
    ry += check(rx, ry, w / 2 - S(30), t, H.rs.all, HX_RS_WHERE, 1, 1, 1, HC_TEXT);
    rs_count(&nws, &npat);
    if (nws + npat) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_rs_count"), nws, npat);
    else strcpy_s(t, sizeof t, LT("gui.hg_rs_nothing"));
    {
        const int nh = note_h(t, w / 2 - S(30));
        note(rx, ry + S(6), w / 2 - S(30), nh, t, 0);
    }
    {
        const int ny = max(ly, ry + S(80)) + S(12), nh = note_h(LT("gui.hg_rs_note"), w - S(36));
        note(lx, ny, w - S(36), nh, LT("gui.hg_rs_note"), 0);
        H.dlg_want = ny + nh - y + S(16) + S(58);
    }
    dlg_foot(x, y, w, h, LT("gui.hg_rs_btn"), nws + npat > 0 && !H.ro, 0, NULL);
}

/* ---- Details (Save to collection, Rename / edit details) ---- */
static void dt_open(int mode, int kind, const char *name, const char *desc, int pat, int vt, int src_pat, int item)
{
    hg_details_t *d = &H.dt;
    memset(d, 0, sizeof *d);
    d->mode = mode;
    d->kind = kind;
    strncpy_s(d->name, sizeof d->name, name ? name : "", _TRUNCATE);
    strncpy_s(d->desc, sizeof d->desc, desc ? desc : "", _TRUNCATE);
    d->pat = pat;
    d->vt = vt;
    d->src_pat = src_pat;
    d->item = item;
    H.dlg = DLG_DETAILS;
    if (H.ed_name) {
        wchar_t w[200];
        H.in_edit_sync = 1;
        u8_to_w(d->name, w, 200);
        SetWindowTextW(H.ed_name, w);
        u8_to_w(d->desc, w, 200);
        {
            wchar_t wd[700];
            u8_to_w(d->desc, wd, 700);
            SetWindowTextW(H.ed_desc, wd);
        }
        H.in_edit_sync = 0;
    }
}

static void dt_read_edits(void)
{
    wchar_t w[800];
    if (!H.ed_name) return;
    GetWindowTextW(H.ed_name, w, 200);
    w_to_u8(w, H.dt.name, (int)sizeof H.dt.name);
    GetWindowTextW(H.ed_desc, w, 800);
    w_to_u8(w, H.dt.desc, (int)sizeof H.dt.desc);
}

static void clean_text(char *s, size_t lim) /* Zeilenumbrueche -> Leerzeichen, Laenge an UTF-8-Grenze */
{
    size_t i, n;
    for (i = 0; s[i]; i++)
        if ((unsigned char)s[i] < 0x20) s[i] = ' ';
    n = strlen(s);
    if (n > lim) {
        n = lim;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
        s[n] = 0;
    }
    trim_u8(s);
}

/* ---- W925: "Export to collection..." aus "Edit pilot" - Name, Inhalt (Weapon shop: TYPE A/B/C; Paint shop: Livery
 * oder Farbschema eines Patterns), VTs (Vorschlag: geaenderte). Neuer eigener Eintrag (Made in Hangar); der Pilot und die
 * Arbeit im Shop bleiben unveraendert. */
static int pe_export_count(int *nvt, int *bad_vt, int *bad_t);

static void ex_vt_box(int x, int y, int w, int h)
{
    const hg_details_t *d = &H.dt;
    int vts[32], nv = d->shop ? vt_list(vts) : ws_vts(vts), i, off, cy;
    const int cols = w >= S(560) ? 4 : 3, rh = S(28), cw = (w - S(16)) / cols; /* Zeile >= Hoehe eines Kaestchens (26) */
    off = scroll_begin(SR_PICK, x, y, w, h);
    cy = y + S(6) - off;
    for (i = 0; i < nv; i++) {
        const int vt = vts[i], cx = x + S(8) + (i % cols) * cw, yy = cy + (i / cols) * rh;
        const int chg = d->shop ? paint_pvt_changed(vt) : ws_pvt_changed(vt);
        check(cx, yy, cw - S(20), lcs_vt_name(vt), (d->vts >> vt) & 1u, HX_EX_VT, vt, 1, 0, HC_TEXT);
        if (chg) /* direkt hinter dem Namen (Kaestchen 16 + Abstand 8), nicht am Spaltenende */
            hdot(cx + min(cw - S(16), S(30) + htw(HF_SMALL, lcs_vt_name(vt))), yy + S(8), HC_ACC2, HC_PANEL);
    }
    scroll_end(SR_PICK, ((nv + cols - 1) / cols) * rh + S(12));
    hring(x, y, w, h, HC_LINE, 255, S(6), 1);
}

static void dlg_export(void)
{
    static const char *kT3[3] = { "TYPE A", "TYPE B", "TYPE C" };
    hg_details_t *d = &H.dt;
    int x, y, w = S(780), h = S(640), yy, lx, fx, fw, k, n, nvt, bv = -1, bt = 0, boxh, nh, fixed;
    char t[600], nm[100];
    dlg_frame(&x, &y, &w, &h, LT("gui.hg_pe_ex_title"), LT(d->shop ? "gui.hg_tab_paint" : "gui.hg_tab_weapon"));
    lx = x + S(18);
    fx = lx + S(150);
    fw = x + w - S(18) - fx;
    yy = y + S(68);
    htext1(HF_SMALL, LT("gui.hg_dt_name"), lx, yy, S(140), S(32), HC_MUTED);
    editbox(fx, yy, fw, S(32), d->name, NULL, H.ed_name, &H.ed_name_r, &H.ed_name_on, 0);
    yy += S(44);
    if (d->shop) { /* Livery (alle 4 Patterns) oder Farbschema (ein Pattern) */
        const int cw2 = min(htw(HF_SMALL, LT("gui.hg_dt_as_col")) + S(32), fw - S(210));
        htext1(HF_SMALL, LT("gui.hg_dt_as"), lx, yy, S(140), S(26), HC_MUTED);
        check(fx, yy, fw, LT("gui.hg_dt_as_liv"), d->kind == HG_K_LIV, HX_DT_AS, 0, 1, 1, HC_TEXT);
        yy += S(32);
        check(fx, yy, cw2, LT("gui.hg_dt_as_col"), d->kind == HG_K_COL, HX_DT_AS, 1, 1, 1, HC_TEXT);
        dropdown(fx + cw2 + S(8), yy - S(3), S(200), S(32), lcs_pat_name(d->pat), HX_DT_PAT, 0, d->kind == HG_K_COL);
        yy += S(40);
    } else { /* Typen */
        htext1(HF_SMALL, LT("gui.hg_pe_ex_types"), lx, yy, S(140), S(26), HC_MUTED);
        for (k = 0; k < 3; k++) check(fx + k * S(120), yy, S(112), kT3[k], (d->types >> k) & 1, HX_EX_TYPE, k, 1, 0, HC_TEXT);
        yy += S(36);
    }
    htext1(HF_SMALL, LT("gui.hg_pe_ex_vts"), lx, yy, S(140), S(26), HC_MUTED);
    nh = note_h(LT("gui.hg_pe_ex_note"), w - S(36));
    fixed = S(6) + S(34) + S(28) + S(8) + nh + S(16) + S(58); /* unter der Liste: Alle/Keine, Zusammenfassung, Hinweis, Fuss */
    H.dlg_want = yy - y + S(220) + fixed;
    boxh = max(S(84), min(S(220), y + h - fixed - yy));
    ex_vt_box(fx, yy, fw, boxh);
    yy += boxh + S(6);
    btn(fx, yy, S(80), S(26), LT("gui.hg_all"), HX_EX_ALL, 0, BS_MINI, 1, NULL);
    btn(fx + S(88), yy, S(80), S(26), LT("gui.hg_none"), HX_EX_NONE, 0, BS_MINI, 1, NULL);
    yy += S(34);
    n = pe_export_count(&nvt, &bv, &bt);
    if (bv >= 0) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_w_notsaved"), lcs_vt_name(bv), 'A' + bt);
    else if (!n) strcpy_s(t, sizeof t, LT("gui.hg_pe_ex_empty"));
    else _snprintf_s(t, sizeof t, _TRUNCATE, LT(d->shop ? "gui.hg_pe_ex_sum_col" : "gui.hg_pe_ex_sum_ws"), n, nvt);
    htext1(HF_SMALL, t, fx, yy, fw, S(22), bv >= 0 || !n ? HC_WARN : HC_TEXT);
    yy += S(28);
    note(lx, yy + S(8), w - S(36), nh, LT("gui.hg_pe_ex_note"), 0);
    strcpy_s(nm, sizeof nm, d->name);
    clean_text(nm, 80);
    dlg_foot(x, y, w, h, LT("gui.hg_pe_ex_ok"), nm[0] && n > 0 && bv < 0,
             0, !nm[0] ? LT("gui.hg_dt_need") : bv >= 0 || !n ? t : NULL);
}

static void dt_save(void);

static void dlg_details(void)
{
    hg_details_t *d = &H.dt;
    int x, y, w = S(820), h = S(560), yy, lx, fx, fw;
    char t[1400];
    const char *title;
    if (d->mode == DT_PEXPORT) { /* W925 */
        dlg_export();
        return;
    }
    title = LT(d->mode == DT_RENAME                                  ? "gui.hg_dt_edit"
                           : d->mode == DT_SAVE_LIV || d->mode == DT_PAINT_LIV ? "gui.hg_dt_liv"
                           : d->mode == DT_SAVE_WS || d->mode == DT_WSHOP        ? "gui.hg_dt_ws"
                                                                                 : "gui.hg_dt_col");
    if (d->mode == DT_SAVE_WS || d->kind == HG_K_WS) h = S(470);
    dlg_frame(&x, &y, &w, &h, title, LT(kind_key(d->kind)));
    lx = x + S(18);
    fx = lx + S(150);
    fw = x + w - S(18) - fx;
    yy = y + S(68);
    htext1(HF_SMALL, LT("gui.hg_dt_name"), lx, yy, S(140), S(32), HC_MUTED);
    editbox(fx, yy, fw, S(32), d->name, NULL, H.ed_name, &H.ed_name_r, &H.ed_name_on, 0);
    yy += S(42);
    htext1(HF_SMALL, LT("gui.hg_dt_desc"), lx, yy, S(140), S(32), HC_MUTED);
    editbox(fx, yy, fw, S(72), d->desc, LT("gui.hg_dt_desc_ph"), H.ed_desc, &H.ed_desc_r, &H.ed_desc_on, 1);
    yy += S(82);
    if (d->mode == DT_PAINT_LIV || d->mode == DT_PAINT_COL) { /* W922: Save as new... - Livery oder Farbschema */
        htext1(HF_SMALL, LT("gui.hg_dt_as"), lx, yy, S(140), S(26), HC_MUTED);
        check(fx, yy, fw, LT("gui.hg_dt_as_liv"), d->mode == DT_PAINT_LIV, HX_DT_AS, 0, 1, 1, HC_TEXT);
        yy += S(28);
        check(fx, yy, fw, LT("gui.hg_dt_as_col"), d->mode == DT_PAINT_COL, HX_DT_AS, 1, 1, 1, HC_TEXT); /* N2: Pattern steht darunter */
        yy += S(36);
    }
    if (d->kind == HG_K_COL) {
        htext1(HF_SMALL, LT("gui.hg_dt_pat"), lx, yy, S(140), S(32), HC_MUTED);
        dropdown(fx, yy, S(240), S(32), lcs_pat_name(d->pat), HX_DT_PAT, 0, 1);
        htext1(HF_TINY, LT("gui.hg_dt_pat_hint"), fx + S(252), yy, fw - S(252), S(32), HC_DIM);
        yy += S(42);
    }
    if (d->kind != HG_K_WS) {
        htext1(HF_SMALL, LT("gui.hg_dt_for"), lx, yy, S(140), S(32), HC_MUTED);
        dropdown(fx, yy, S(240), S(32), d->vt >= 0 ? lcs_vt_name(d->vt) : LT("gui.hg_any_vt"), HX_DT_VT, 0, 1);
        yy += S(42);
    }
    /* Vorschau (W922 N2: beschriftet) */
    if (d->mode == DT_SAVE_PAT || d->mode == DT_SAVE_LIV || d->mode == DT_PAINT_COL || d->mode == DT_PAINT_LIV)
        htext1(HF_SMALL, LT("gui.hg_dt_preview"), lx, yy, S(140), S(32), HC_MUTED);
    if (d->mode == DT_SAVE_PAT && pil_cur()) {
        swatch(fx, yy + S(4), fw, S(26), hg_patc(H.ctx.p[H.pilot].d, H.vt, d->src_pat), NULL, H.vt, d->src_pat, 0, -1, 0);
        yy += S(40);
    } else if (d->mode == DT_SAVE_LIV && pil_cur()) {
        int k;
        const int pw = (fw - S(18)) / 4;
        for (k = 0; k < HG_NPAT; k++) {
            swatch(fx + k * (pw + S(6)), yy + S(4), pw, S(24), hg_patc(H.ctx.p[H.pilot].d, H.vt, k), NULL, H.vt, k, 0, -1, 0);
            htext(HF_MINI, lcs_pat_short(k), fx + k * (pw + S(6)), yy + S(29), pw, S(14), HC_DIM, DT_CENTER | DT_SINGLELINE);
        }
        yy += S(52);
    } else if (d->mode == DT_PAINT_COL) { /* 2b: Pattern aus dem Paint shop */
        swatch(fx, yy + S(4), fw, S(26), NULL, &H.P.pat[d->src_pat], H.P.vt, d->src_pat, 0, -1, 0);
        yy += S(40);
    } else if (d->mode == DT_PAINT_LIV) {
        liv_swatches(fx, yy + S(4), fw, H.P.pat, H.P.vt);
        yy += S(52);
    } else if (d->mode == DT_WSHOP) { /* 2d: Inhalt der Werkstatt */
        int nvt;
        int nmine;
        const int n = ws_count(&nvt, &nmine);
        ws_count_text(n, nvt, nmine, t, sizeof t);
        yy += htextw(HF_SMALL, t, fx, yy + S(4), fw, HC_TEXT) + S(10);
    } else if (d->mode == DT_SAVE_WS && pil_cur()) {
        lwp_entry e[3];
        int ok[3];
        hg_sets_read(H.ctx.p[H.pilot].d, H.vt, e, ok);
        ws_block(fx, yy, fw, e, ok, &yy);
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, "%s", LT(d->mode == DT_RENAME ? "gui.hg_dt_note_edit" : "gui.hg_dt_note"));
    {
        const int nh = note_h(t, w - S(36));
        note(lx, min(yy + S(6), y + h - S(66) - nh), w - S(36), nh, t, 0);
        H.dlg_want = yy + S(6) + nh - y + S(16) + S(58);
    }
    {
        char nm[100];
        strcpy_s(nm, sizeof nm, d->name);
        clean_text(nm, 80);
        dlg_foot(x, y, w, h, LT(d->mode == DT_RENAME ? "gui.hg_dt_ok_edit" : "gui.hg_dt_ok"), nm[0] != 0, 0, nm[0] ? NULL : LT("gui.hg_dt_need"));
    }
}

/* ---- Farbwahl (2b) ---- */
/* benannte Militaerfarben als Menue-Werte (eigene Auswahl, keine Spielwerte): jede Farbe kann das Spiel genau zeigen;
 * Schwarz/Arktisweiss = dunkelstes/hellstes Grau des Spiels (L 0 bzw. 100, S 0) */
static const struct {
    const char *key;
    uint8_t h, l, s;
} kPal[] = {
    { "gui.hg_c_olive", 8, 25, 67 },  { "gui.hg_c_forest", 94, 0, 65 }, { "gui.hg_c_field", 0, 66, 10 },
    { "gui.hg_c_urban", 67, 100, 11 }, { "gui.hg_c_gunmetal", 63, 8, 16 }, { "gui.hg_c_black", 0, 0, 0 },
    { "gui.hg_c_sand", 11, 100, 62 }, { "gui.hg_c_tan", 16, 89, 81 },    { "gui.hg_c_earth", 17, 15, 64 },
    { "gui.hg_c_rust", 20, 41, 100 }, { "gui.hg_c_red", 24, 60, 100 },   { "gui.hg_c_yellow", 11, 100, 100 },
    { "gui.hg_c_navy", 61, 0, 74 },   { "gui.hg_c_white", 0, 100, 0 },
};
#define HG_NPAL ((int)(sizeof kPal / sizeof kPal[0]))

static void pal_rgb(int i, uint8_t c[3])
{
    hg_menu_rgb(kPal[i].h, kPal[i].l, kPal[i].s, c);
}

static void pick_set(const uint8_t rgb[3])
{
    memcpy(H.PK.want, rgb, 3);
    H.PK.want_menu = 0; /* frei/Hex: so, wie eingegeben */
    hg_nearest(H.PK.want, &H.PK.res);
    if (H.ed_hex) {
        wchar_t w[16];
        H.in_edit_sync = 1;
        _snwprintf_s(w, 16, _TRUNCATE, L"#%02x%02x%02x", rgb[0], rgb[1], rgb[2]);
        SetWindowTextW(H.ed_hex, w);
        H.in_edit_sync = 0;
    }
}

/* Menue-Farbe (Palette, aktuelles Teil, zuletzt benutzt): genau diese H/L/S, Anzeige wie s_look */
static void pick_set_menu(int h, int l, int s)
{
    uint8_t c[3];
    hg_menu_rgb(h, l, s, c);
    pick_set(c);
    H.PK.want_menu = 1;
    H.PK.res.h = h, H.PK.res.l = l, H.PK.res.s = s;
    memcpy(H.PK.res.rgb, c, 3);
    H.PK.res.de10 = 0, H.PK.res.off = 0;
}

/* Anzeige einer Menue-Farbe mit L (0..100) wie s_look */
static COLORREF look_col(const uint8_t menu[3], int l, int look)
{
    uint8_t c[3];
    memcpy(c, menu, 3);
    hg_look_rgb(look, lcs_n2f(l), c);
    return RGB(c[0], c[1], c[2]);
}

static COLORREF want_col(void)
{
    return H.PK.want_menu ? look_col(H.PK.want, H.PK.res.l, s_look) : RGB(H.PK.want[0], H.PK.want[1], H.PK.want[2]);
}

static void pick_open(int part)
{
    int n[3];
    H.PK.part = part;
    H.PK.all = 0;
    paint_vals(H.P.pi, part, n);
    pick_set_menu(n[0], n[1], n[2]);
    H.P.part = part;
    H.dlg = DLG_PICK;
}

static void pick_use(void)
{
    const hg_near_t *r = &H.PK.res;
    int k, i;
    for (k = 0; k < HG_NPART; k++) {
        lcs_val *v = &H.P.pat[H.P.pi].p[k];
        if (!H.PK.all && k != H.PK.part) continue;
        v->fac = 0, v->h = (uint8_t)r->h, v->l = (uint8_t)r->l, v->s = (uint8_t)r->s;
    }
    for (i = 0; i < H.PK.nrecent; i++)
        if (!memcmp(H.PK.recent[i], H.PK.want, 3) && H.PK.recent_menu[i] == (uint8_t)H.PK.want_menu) break;
    if (i == H.PK.nrecent && H.PK.nrecent < 8) H.PK.nrecent++;
    if (i >= H.PK.nrecent) i = H.PK.nrecent - 1;
    memmove(H.PK.recent[1], H.PK.recent[0], (size_t)i * 3);
    memmove(H.PK.recent_l + 1, H.PK.recent_l, (size_t)i);
    memmove(H.PK.recent_menu + 1, H.PK.recent_menu, (size_t)i);
    memcpy(H.PK.recent[0], H.PK.want, 3);
    H.PK.recent_l[0] = (uint8_t)r->l;
    H.PK.recent_menu[0] = (uint8_t)H.PK.want_menu;
    H.dlg = DLG_NONE;
    {
        char t[200];
        _snprintf_s(t, sizeof t, _TRUNCATE, LT(H.PK.all ? "gui.hg_pk_done_all" : "gui.hg_pk_done"),
                    H.PK.all ? lcs_pat_name(H.P.pi) : lcs_part_name(H.PK.part), r->h, r->l, r->s);
        hg_status(t, 1);
    }
}

/* rgb = Farbe zum Vergleich mit der Wahl, col = Anzeige (Model look / Menu colors) */
static void chip(int x, int y, int w, int h, const char *name, const uint8_t rgb[3], int menu, COLORREF col, int id, int arg)
{
    const int on = !memcmp(H.PK.want, rgb, 3) && H.PK.want_menu == menu, hot = is_hot(id, arg);
    hfill(x, y, w, h, HC_PANEL2, 255, S(6));
    hring(x, y, w, h, on ? HC_SEL : hot ? RGB(0x47, 0x50, 0x6a) : HC_LINE, 255, S(6), on ? S(2) : 1);
    hfill(x + S(8), y + (h - S(18)) / 2, S(26), S(18), col, 255, S(3));
    htext1(HF_TINY, name, x + S(42), y, w - S(48), h, HC_TEXT);
    hit_add(x, y, w, h, id, arg, 1, NULL);
}

static void dlg_pick(void)
{
    int x, y, w = S(960), h = S(620), lx, ly, rx, rw, i, cw;
    char t[300];
    const hg_near_t *r = &H.PK.res;
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_pk_title"), lcs_part_name(H.PK.part), lcs_pat_name(H.P.pi));
    dlg_frame(&x, &y, &w, &h, t, LT("gui.hg_pk_sub"));
    lx = x + S(18);
    ly = y + S(66);
    rw = S(300);
    rx = x + w - S(18) - rw;
    cw = (rx - S(24) - lx - 3 * S(6)) / 4;
    ly += ap_section(lx, ly, cw * 4, LT("gui.hg_pk_palette"));
    for (i = 0; i < HG_NPAL; i++) {
        uint8_t c[3];
        pal_rgb(i, c);
        chip(lx + (i % 4) * (cw + S(6)), ly + (i / 4) * S(38), cw, S(32), LT(kPal[i].key), c, 1, look_col(c, kPal[i].l, s_look),
             HX_PK_CHIP, i);
    }
    ly += ((HG_NPAL + 3) / 4) * S(38) + S(10);
    if (H.PK.nrecent > 0) {
        ly += ap_section(lx, ly, cw * 4, LT("gui.hg_pk_recent"));
        for (i = 0; i < H.PK.nrecent; i++) {
            char hx[16];
            _snprintf_s(hx, sizeof hx, _TRUNCATE, "#%02x%02x%02x", H.PK.recent[i][0], H.PK.recent[i][1], H.PK.recent[i][2]);
            chip(lx + (i % 4) * (cw + S(6)), ly + (i / 4) * S(38), cw, S(32), hx, H.PK.recent[i], H.PK.recent_menu[i],
                 H.PK.recent_menu[i] ? look_col(H.PK.recent[i], H.PK.recent_l[i], s_look)
                                     : RGB(H.PK.recent[i][0], H.PK.recent[i][1], H.PK.recent[i][2]),
                 HX_PK_RECENT, i);
        }
        ly += ((H.PK.nrecent + 3) / 4) * S(38) + S(10);
    }
    ly += ap_section(lx, ly, cw * 4, LT("gui.hg_pk_any"));
    {
        char hx[16];
        _snprintf_s(hx, sizeof hx, _TRUNCATE, "#%02x%02x%02x", H.PK.want[0], H.PK.want[1], H.PK.want[2]);
        hfill(lx, ly, S(44), S(32), want_col(), 255, S(5));
        htext1(HF_SMALL, LT("gui.hg_pk_hex"), lx + S(54), ly, S(40), S(32), HC_MUTED);
        editbox(lx + S(96), ly, S(120), S(32), hx, NULL, H.ed_hex, &H.ed_hex_r, &H.ed_hex_on, 0);
        btn(lx + S(228), ly, btn_w(LT("gui.hg_pk_more"), BS_NORMAL), S(32), LT("gui.hg_pk_more"), HX_PK_MORE, 0, BS_NORMAL, H.w && !H.shot, NULL);
        ly += S(44);
    }
    /* Ergebnis rechts */
    {
        int ry = y + S(66);
        const int sw = (rw - S(16)) / 3;
        ry += ap_section(rx, ry, rw, LT("gui.hg_pk_result"));
        htextw(HF_MINI, LT("gui.hg_pk_picked"), rx, ry, sw, HC_DIM);
        htextw(HF_MINI, LT("gui.hg_pk_menu"), rx + sw + S(8), ry, sw, HC_DIM);
        ry += htextw(HF_MINI, LT("gui.hg_pk_model"), rx + 2 * (sw + S(8)), ry, sw, HC_DIM) + S(2);
        hfill(rx, ry, sw, S(72), want_col(), 255, S(6));
        hfill(rx + sw + S(8), ry, sw, S(72), look_col(r->rgb, r->l, HG_LOOK_MENU), 255, S(6));
        hfill(rx + 2 * (sw + S(8)), ry, sw, S(72), look_col(r->rgb, r->l, HG_LOOK_MODEL), 255, S(6));
        hit_add(rx + sw + S(8), ry, sw, S(72), HX_TIP, 1, 1, LT("gui.hg_pk_menu_tip"));
        hit_add(rx + 2 * (sw + S(8)), ry, sw, S(72), HX_TIP, 2, 1, LT("gui.hg_pk_model_tip"));
        ry += S(80);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_pk_hls"), r->h, r->l, r->s);
        htext1(HF_SMALL, t, rx, ry, rw, S(22), HC_TEXT);
        ry += S(24);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_pk_de"), r->de10 / 10, r->de10 % 10);
        htext1(HF_TINY, t, rx, ry, rw, S(18), HC_DIM);
        ry += S(24);
        if (r->off) {
            const int nh = note_h(LT("gui.hg_pk_closest"), rw);
            note(rx, ry, rw, nh, LT("gui.hg_pk_closest"), 1);
            ry += nh;
        } else {
            htextw(HF_TINY, LT("gui.hg_pk_exact"), rx, ry, rw, HC_DIM);
            ry += S(20);
        }
        ly = max(ly, ry + S(8));
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_pk_all"), lcs_pat_name(H.P.pi));
    ly += check(lx, ly, w - S(36), t, H.PK.all, HX_PK_ALL, 0, 1, 0, HC_TEXT);
    H.dlg_want = ly - y + S(16) + S(58);
    dlg_foot(x, y, w, h, LT("gui.hg_pk_use"), 1, 0, NULL);
    look_foot(x, y, h); /* W922 */
}

/* ---- Hilfe ---- */
static void dlg_help(void)
{
    int x, y, w = S(980), h = S(760), bx, bw, i, off, by; /* Hoehe = gemessener Inhalt (dlg_want) */
    static const char *const kB[3] = { "gui.hg_help1", "gui.hg_help2", "gui.hg_help3" };
    static const char *const kT[3] = { "gui.hg_help1t", "gui.hg_help2t", "gui.hg_help3t" };
    dlg_frame(&x, &y, &w, &h, LT("gui.hg_help_title"), NULL);
    /* W936: Inhalt rollt (kleine Fenster, z. B. 1366 x 768 bei 150 %: sonst lief der Text ueber den Rahmen) */
    off = scroll_begin(SR_DLG, x + S(2), y + S(53), w - S(4), h - S(53) - S(59));
    by = y - off;
    bw = (w - S(36) - 2 * S(40)) / 3;
    for (i = 0; i < 3; i++) {
        bx = x + S(18) + i * (bw + S(40));
        hfill(bx, by + S(70), bw, S(160), HC_PANEL2, 255, S(8));
        hring(bx, by + S(70), bw, S(160), HC_LINE, 255, S(8), 1);
        htext1(HF_SEMI, LT(kB[i]), bx + S(12), by + S(78), bw - S(24), S(22), HC_TEXT);
        htextw(HF_SMALL, LT(kT[i]), bx + S(12), by + S(104), bw - S(24), HC_MUTED);
        if (i < 2) htext(HF_H3, i == 0 ? "\xE2\x87\x84" : "\xE2\x86\x92", bx + bw, by + S(70), S(40), S(160), HC_DIM,
                         DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    { /* 2c: die Werkzeuge kurz */
        static const char *const kM[8] = { "gui.hg_help_paint", "gui.hg_help_weapon", "gui.hg_help_edit", "gui.hg_help_newp",
                                           "gui.hg_help_insig", "gui.hg_help_look", "gui.hg_help_mods", "gui.hg_help_ro" }; /* W936: Insignia */
        int yy = by + S(246);
        for (i = 0; i < 8; i++) {
            hfill(x + S(22), yy + S(7), S(6), S(6), HC_ACC, 255, S(3));
            yy += htextw(HF_SMALL, LT(kM[i]), x + S(36), yy, w - S(54), HC_TEXT) + S(6);
        }
        yy += S(6);
        yy += htextw(HF_SMALL, LT("gui.hg_help_foot"), x + S(18), yy, w - S(36), HC_MUTED);
        H.dlg_want = yy - by + S(16) + S(58);
        scroll_end(SR_DLG, yy - by - S(53) + S(16));
    }
    {
        const int ow = btn_w(LT("gui.hg_got_it"), BS_PRIMARY);
        btn(x + w - S(18) - ow, y + h - S(46), ow, S(34), LT("gui.hg_got_it"), HX_D_OK, 0, BS_PRIMARY, 1, NULL);
    }
}

/* ---- Auswahlliste ---- */
static void dd_open(int id, int arg, RECT anchor)
{
    int i, n = 0;
    H.dd_id = id;
    H.dd_arg = arg;
    H.dd_anchor = anchor;
    H.dd_sel = -1;
    memset(H.dd_en, 0, sizeof H.dd_en);
    if (id == HX_AP_ITEM) {
        for (i = 0; i < H.ni && n < HG_DDMAX; i++) {
            if ((H.ap.fam == HG_K_WS) != (H.it[i].kind == HG_K_WS)) continue;
            ap_item_label(i, H.dd_txt[n], sizeof H.dd_txt[n]);
            H.dd_en[n] = i + 1; /* Index + 1 */
            if (i == H.ap.item) H.dd_sel = n;
            n++;
        }
    } else if (id == HX_AP_ENTRY) {
        for (i = 0; H.ap.cd && i < H.ap.cd->ns + H.ap.cd->nl && n < HG_DDMAX; i++) {
            ap_entry_label(i, H.dd_txt[n], sizeof H.dd_txt[n]);
            H.dd_en[n] = i + 1;
            if (i == H.ap.entry) H.dd_sel = n;
            n++;
        }
    } else if (id == HX_AP_PAT || id == HX_DT_PAT) {
        for (i = 0; i < HG_NPAT; i++) {
            strcpy_s(H.dd_txt[n], sizeof H.dd_txt[n], lcs_pat_name(i));
            H.dd_en[n] = i + 1;
            if (i == (id == HX_AP_PAT ? H.ap.pat : H.dt.pat)) H.dd_sel = n;
            n++;
        }
    } else if (id == HX_DT_VT) {
        int vts[32], nv = vt_list(vts);
        strcpy_s(H.dd_txt[n], sizeof H.dd_txt[n], LT("gui.hg_any_vt"));
        H.dd_en[n++] = LCS_ANY + 100;
        for (i = 0; i < nv && n < HG_DDMAX; i++) {
            strcpy_s(H.dd_txt[n], sizeof H.dd_txt[n], lcs_vt_name(vts[i]));
            H.dd_en[n] = vts[i] + 100;
            if (vts[i] == H.dt.vt) H.dd_sel = n;
            n++;
        }
        if (H.dt.vt < 0) H.dd_sel = 0;
    } else if (id == HX_P_START) { /* Start from: Werk des Vorschau-VT, Farb-Eintraege der Sammlung (W925: Spielstaende der
                                     * Piloten nur noch im Modus "Edit pilot") */
        _snprintf_s(H.dd_txt[n], sizeof H.dd_txt[n], _TRUNCATE, LT("gui.hg_p_from_fac"), lcs_vt_name(H.P.vt));
        H.dd_en[n++] = 1000;
        for (i = 0; i < H.ni && n < HG_DDMAX; i++) {
            if (H.it[i].lkind != LML_K_COLORS) continue;
            _snprintf_s(H.dd_txt[n], sizeof H.dd_txt[n], _TRUNCATE, "[%s] %s", LT(kind_key(H.it[i].kind)), H.it[i].e.name);
            H.dd_en[n++] = 2000 + i;
        }
    } else if (id == HX_W_SLOT) { /* 2d: genau die erlaubten Werte dieses Platzes */
        uint8_t ids[LWP_LIST_MAX];
        const int nn = hg_ws_options(H.W.vt, arg, ids, LWP_LIST_MAX);
        const uint8_t cv = ws_val(&H.W.e[H.W.vt][H.W.type], arg);
        for (i = 0; i < nn && n < HG_DDMAX; i++) {
            strcpy_s(H.dd_txt[n], sizeof H.dd_txt[n], ws_wname(arg, ids[i]));
            H.dd_en[n] = ids[i] + 1;
            if (ids[i] == cv) H.dd_sel = n;
            n++;
        }
    } else if (id == HX_W_START || id == HX_W_CMP) { /* 2d: Werk, Piloten (Spielstand), Waffensatz-Eintraege der Sammlung */
        if (id == HX_W_CMP) {
            strcpy_s(H.dd_txt[n], sizeof H.dd_txt[n], LT("gui.hg_w_cmp_none"));
            H.dd_en[n++] = 1000;
        }
        strcpy_s(H.dd_txt[n], sizeof H.dd_txt[n], LT("gui.hg_w_factory"));
        H.dd_en[n++] = 1;
        for (i = 0; id == HX_W_CMP && i < H.ctx.np && n < HG_DDMAX; i++) { /* W925: Spielstaende nur zum Vergleich */
            if (!H.ctx.p[i].d) continue;
            _snprintf_s(H.dd_txt[n], sizeof H.dd_txt[n], _TRUNCATE, LT("gui.hg_w_from_pilot"), H.ctx.p[i].name);
            H.dd_en[n++] = 2 + i;
        }
        for (i = 0; i < H.ni && n < HG_DDMAX; i++) {
            if (H.it[i].kind != HG_K_WS) continue;
            _snprintf_s(H.dd_txt[n], sizeof H.dd_txt[n], _TRUNCATE, "[%s] %s", LT(origin_key(src_to_o(H.it[i].src))), H.it[i].e.name);
            H.dd_en[n++] = 100 + i;
        }
    } else if (id == HX_W_PILOT || id == HX_P_PILOT) { /* W925: Pilot (Spielstand) fuer "Edit pilot" */
        const int cur = id == HX_W_PILOT ? ws_pil() : paint_pil();
        for (i = 0; i < H.ctx.np && n < HG_DDMAX; i++) {
            if (!H.ctx.p[i].d) continue;
            pilot_label(i, H.dd_txt[n], sizeof H.dd_txt[n]);
            if (i == cur) H.dd_sel = n;
            H.dd_en[n++] = 1 + i;
        }
    } else if (id == HX_P_VT) {
        int vts[32], nv = vt_list(vts);
        paint_pstash();
        for (i = 0; i < nv && n < HG_DDMAX; i++) {
            if (H.P.pmode && paint_pvt_changed(vts[i])) /* W925: VTs mit Aenderungen markiert */
                _snprintf_s(H.dd_txt[n], sizeof H.dd_txt[n], _TRUNCATE, LT("gui.hg_pe_vt_mark"), lcs_vt_name(vts[i]));
            else strcpy_s(H.dd_txt[n], sizeof H.dd_txt[n], lcs_vt_name(vts[i]));
            H.dd_en[n] = vts[i] + 100;
            if (vts[i] == H.P.vt) H.dd_sel = n;
            n++;
        }
    } else if (id == HX_P_COPYTO) {
        for (i = 0; i < HG_NPAT; i++) {
            strcpy_s(H.dd_txt[n], sizeof H.dd_txt[n], lcs_pat_name(i));
            H.dd_en[n] = i == H.P.pi ? 0 : i + 1;
            if (i == H.P.copy_to) H.dd_sel = n;
            n++;
        }
    } else if (id == HX_C_SORT) { /* W922 N2 */
        static const char *const kS[4] = { "gui.hg_sort_new", "gui.hg_sort_name", "gui.hg_sort_changed", "gui.hg_sort_kind" };
        for (i = 0; i < 4; i++) {
            strcpy_s(H.dd_txt[n], sizeof H.dd_txt[n], LT(kS[i]));
            H.dd_en[n++] = i + 1;
        }
        H.dd_sel = H.csort;
    } else if (id == HX_C_ORIGIN_DD) {
        static const char *const kK[6] = { "gui.hg_seg_anyorigin", "gui.hg_o_game", "gui.hg_o_made", "gui.hg_o_file",
                                           "gui.hg_seg_mods", "gui.hg_o_incl" };
        for (i = 0; i < 6; i++) {
            strcpy_s(H.dd_txt[n], sizeof H.dd_txt[n], LT(kK[i]));
            H.dd_en[n++] = i + 1;
        }
        H.dd_sel = H.origin;
    } else if (id == HX_AP_WSFROM) {
        strcpy_s(H.dd_txt[n], sizeof H.dd_txt[n], LT("gui.hg_keep"));
        H.dd_en[n++] = -1 + 10;
        for (i = 0; i < 3; i++) {
            const int has = ap_has(H.ap.vt, i) >= 0;
            _snprintf_s(H.dd_txt[n], sizeof H.dd_txt[n], _TRUNCATE, LT(has ? "gui.hg_pack_type" : "gui.hg_pack_type_no"), 'A' + i);
            H.dd_en[n] = has ? i + 10 : 0;
            n++;
        }
        H.dd_sel = H.ap.wsfrom[arg] + 1;
    }
    {
        const int k = ins_dd_fill(id, arg); /* W928: Seite Insignia */
        if (k >= 0) n = k;
    }
    H.dd_n = n;
    H.dd_open = n > 0;
    H.so[SR_DD] = 0;
}

static void dd_pick(int k)
{
    const int v = H.dd_en[k];
    H.dd_open = 0;
    if (!v) return;
    switch (H.dd_id) {
    case HX_AP_ITEM:
        H.ap.item = v - 1;
        ap_load_item();
        break;
    case HX_AP_ENTRY:
        H.ap.entry = v - 1;
        if (H.ap.cd && H.ap.entry < H.ap.cd->ns) {
            H.ap.pat = H.ap.cd->s[H.ap.entry].pattern;
            if (H.ap.cd->s[H.ap.entry].vt >= 0) H.ap.vt = H.ap.cd->s[H.ap.entry].vt;
            H.ap.vtmode = 0;
        } else {
            H.ap.vtmode = 1;
        }
        ap_ctx_fix(); /* W927: aus der Collection kein "Only <VT>" */
        break;
    case HX_AP_PAT: H.ap.pat = v - 1; break;
    case HX_DT_PAT: H.dt.pat = v - 1; break;
    case HX_DT_VT: H.dt.vt = v - 100; break;
    case HX_AP_WSFROM: H.ap.wsfrom[H.dd_arg] = v - 10; break; /* 9 = Behalten (-1), 10..12 = Typ des Pakets */
    case HX_C_ORIGIN_DD: H.origin = v - 1; H.so[SR_COLL] = 0; break;
    case HX_C_SORT: H.csort = v - 1; H.so[SR_COLL] = 0; break;
    case HX_P_VT: paint_set_vt(v - 100); break; /* W925: im Pilot-Modus der bearbeitete VT */
    case HX_W_PILOT: if (v - 1 != ws_pil() && leave_check(0, LV_DD, HX_W_PILOT, v)) start_pick(HX_W_PILOT, v); break;
    case HX_P_PILOT: if (v - 1 != paint_pil() && leave_check(1, LV_DD, HX_P_PILOT, v)) start_pick(HX_P_PILOT, v); break;
    case HX_W_SLOT: /* 2d */
        if (H.dd_arg >= 0 && H.dd_arg < HG_WS_SLOTS) {
            lwp_entry *e = &H.W.e[H.W.vt][H.W.type];
            ws_setval(e, H.dd_arg, (uint8_t)(v - 1));
            e->vt = (uint8_t)H.W.vt, e->type = (uint8_t)H.W.type;
            {
                lwp_entry f;
                hg_ws_factory(H.W.vt, H.W.type, &f);
                H.W.has[H.W.vt][H.W.type] = !hg_ws_same(e, &f) || H.W.has[H.W.vt][H.W.type];
            }
            H.W.bad[H.W.vt][H.W.type] = H.W.drop[H.W.vt][H.W.type] = 0; /* W922: wieder im Pack */
        }
        break;
    case HX_W_START: if (leave_check(0, LV_DD, HX_W_START, v)) start_pick(HX_W_START, v); break; /* W922 N2 */
    case HX_W_CMP:
        if (v == 1000) H.W.cmp = 0;
        else {
            static uint8_t dummy_has[32][3];
            if (ws_load(v, H.W.ce, H.W.cok, dummy_has, H.W.cmp_name, sizeof H.W.cmp_name)) H.W.cmp = v;
        }
        break;
    case HX_P_COPYTO: H.P.copy_to = v - 1; break;
    case HX_P_START: if (leave_check(1, LV_DD, HX_P_START, v)) start_pick(HX_P_START, v); break; /* W922 N2 */
    default: ins_dd_pick(H.dd_id, H.dd_arg, v); break; /* W928 */
    }
}

/* "Start from" ausgewaehlt (nach der Rueckfrage bei ungespeicherten Aenderungen) */
static void start_pick(int id, int v)
{
    if (id == HX_W_START) {
        ws_start(v);
        return;
    }
    if (id == HX_W_PILOT) { /* W925: anderer Pilot */
        ws_pilot_open(v - 1, H.W.vt, H.W.type);
        return;
    }
    if (id == HX_P_PILOT) {
        const int p = H.P.pi;
        paint_pilot_open(v - 1, H.P.vt);
        H.P.pi = p;
        return;
    }
    if (v == 1000) {
        const int vt = H.P.vt;
        char nm[96];
        strcpy_s(nm, sizeof nm, H.P.name);
        paint_open_factory(vt);
        strcpy_s(H.P.name, sizeof H.P.name, nm);
        paint_mark_base();
        paint_name_to_edit();
    } else if (v >= 2000) {
        paint_from_item(v - 2000);
        paint_name_to_edit();
    }
}

static void draw_dd(void)
{
    const int rh = S(28), vis = min(H.dd_n, 12), w = max((int)(H.dd_anchor.right - H.dd_anchor.left), S(260));
    int x = H.dd_anchor.left, y = H.dd_anchor.bottom + S(2), h = vis * rh + S(8), i, off, cy;
    if (y + h > H.ch - S(4)) y = H.dd_anchor.top - S(2) - h;
    if (x + w > H.cw - S(4)) x = H.cw - S(4) - w;
    hit_add(0, 0, H.cw, H.ch, HX_DD_CLOSE, 0, 1, NULL);
    hfill(x + S(3), y + S(4), w, h, RGB(0, 0, 0), 120, S(8));
    hfill(x, y, w, h, HC_PANEL2, 255, S(8));
    hring(x, y, w, h, RGB(0x47, 0x50, 0x6a), 255, S(8), 1);
    off = scroll_begin(SR_DD, x + S(2), y + S(4), w - S(4), h - S(8));
    cy = y + S(4) - off;
    for (i = 0; i < H.dd_n; i++) {
        const int yy = cy + i * rh, hot = is_hot(HX_DD_ITEM, i), en = H.dd_en[i] != 0;
        if (i == H.dd_sel) hfill(x + S(4), yy, w - S(8), rh, HC_ROWSEL, 255, S(5));
        else if (hot && en) hfill(x + S(4), yy, w - S(8), rh, HC_HOVER, 255, S(5));
        htext1(HF_SMALL, H.dd_txt[i], x + S(14), yy, w - S(28), rh, en ? HC_TEXT : HC_DIM);
        hit_add(x + S(4), yy, w - S(8), rh, HX_DD_ITEM, i, en, NULL);
    }
    scroll_end(SR_DD, H.dd_n * rh);
}

/* ------------------------------------------------------------------ Tooltip */
static void draw_tip(void)
{
    const hhit_t *t;
    int w, h, x, y;
    if (H.shot || !H.mouse_in || H.hot_i < 0 || H.hot_i >= H.nhit || !H.hit[H.hot_i].tip || H.dd_open) return;
    t = &H.hit[H.hot_i];
    clip_all();
    w = min(S(360), H.cw - S(20));
    h = hth(HF_TINY, t->tip, w - S(20)) + S(14);
    x = min(H.mx + S(14), H.cw - w - S(6));
    y = H.my + S(18);
    if (y + h > H.ch - S(4)) y = max(S(4), H.my - h - S(8));
    hfill(x, y, w, h, RGB(0x0f, 0x12, 0x17), 245, S(6));
    hring(x, y, w, h, RGB(0x47, 0x50, 0x6a), 255, S(6), 1);
    htext(HF_TINY, t->tip, x + S(10), y + S(7), w - S(20), h - S(10), HC_TEXT, DT_WORDBREAK);
}

#include "launcher_gui_hangar_insig.inc" /* W928 HANGAR-INSIGNIA: Seite Insignia + Insignien-Packs */

/* ------------------------------------------------------------------ Gesamtbild */
static void hg_render_once(void);

static void hg_render(void)
{
    hg_render_once();
    if (H.dlg != DLG_NONE && H.dlg_want != H.dlg_used) hg_render_once(); /* Dialoghoehe an den Inhalt anpassen */
}

static void hg_render_once(void)
{
    const int top = S(52), fh = S(46);
    int bh, mx, my, mw, mh;
    if (!cv_make(&H.cv, H.cw, H.ch)) return;
    fonts_make_h();
    H.nhit = 0;
    H.ntips = 0;
    H.ed_q_on = H.ed_name_on = H.ed_desc_on = H.ed_pname_on = H.ed_hex_on = H.ed_sname_on = H.ed_sauth_on = H.ed_sdesc_on = 0;
    H.ed_wname_on = H.ed_iname_on = H.ed_iauth_on = H.ed_idesc_on = 0;
    memset(H.sr, 0, sizeof H.sr); /* Scrollbereiche gelten nur fuer dieses Bild (nicht gezeichnete fangen kein Rad) */
    clip_all();
    hfill(0, 0, H.cw, H.ch, HC_BG, 255, 0);
    draw_header();
    bh = draw_banner(top);
    draw_nav(top + bh, H.ch - top - bh - fh);
    draw_footer();
    mx = S(210) + S(18);
    my = top + bh + S(16);
    mw = H.cw - mx - S(18);
    mh = H.ch - fh - S(14) - my;
    if (mw > S(200) && mh > S(150)) {
        if (H.tab == TAB_PILOTS) view_pilots(mx, my, mw, mh);
        else if (H.tab == TAB_COLL) view_coll(mx, my, mw, mh);
        else if (H.tab == TAB_PAINT) view_paint(mx, my, mw, mh);
        else if (H.tab == TAB_WEAPON) view_weapon(mx, my, mw, mh);
        else if (H.tab == TAB_INSIG) view_insig(mx, my, mw, mh);
        else view_share(mx, my, mw, mh);
    }
    clip_all();
    if (H.dlg != DLG_NONE) {
        /* Dialog: nur dessen Treffer gelten */
        H.nhit = 0;
        H.ed_q_on = H.ed_pname_on = H.ed_sname_on = H.ed_sauth_on = H.ed_sdesc_on = H.ed_wname_on = 0;
        if (H.dlg == DLG_APPLY) dlg_apply();
        else if (H.dlg == DLG_RESET) dlg_reset();
        else if (H.dlg == DLG_DETAILS) dlg_details();
        else if (H.dlg == DLG_PICK) dlg_pick();
        else if (H.dlg == DLG_LEAVE) dlg_leave();
        else if (H.dlg == DLG_IEXPORT) dlg_iexport();
        else if (H.dlg == DLG_IIMPORT) dlg_iimport();
        else dlg_help();
        clip_all();
    }
    if (H.dd_open) draw_dd();
    clip_all();
    draw_tip();
    GdiFlush();
}

/* ------------------------------------------------------------------ Textfelder (EDIT-Fenster) */
static void edit_place(HWND e, const RECT *r, int on)
{
    RECT cur;
    if (!e) return;
    if (!on) {
        if (IsWindowVisible(e)) ShowWindow(e, SW_HIDE);
        return;
    }
    GetWindowRect(e, &cur);
    MapWindowPoints(HWND_DESKTOP, H.w, (POINT *)&cur, 2);
    if (cur.left != r->left || cur.top != r->top || cur.right != r->right || cur.bottom != r->bottom)
        SetWindowPos(e, HWND_TOP, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOACTIVATE);
    if (!IsWindowVisible(e)) ShowWindow(e, SW_SHOWNA);
}

static void edits_sync(void)
{
    if (!H.w) return;
    edit_place(H.ed_q, &H.ed_q_r, H.ed_q_on && H.dlg == DLG_NONE && !H.dd_open);
    edit_place(H.ed_name, &H.ed_name_r, H.ed_name_on && H.dlg == DLG_DETAILS && !H.dd_open);
    edit_place(H.ed_desc, &H.ed_desc_r, H.ed_desc_on && H.dlg == DLG_DETAILS && !H.dd_open);
    edit_place(H.ed_pname, &H.ed_pname_r, H.ed_pname_on && H.dlg == DLG_NONE && !H.dd_open);
    edit_place(H.ed_sname, &H.ed_sname_r, H.ed_sname_on && H.dlg == DLG_NONE && !H.dd_open);
    edit_place(H.ed_sauth, &H.ed_sauth_r, H.ed_sauth_on && H.dlg == DLG_NONE && !H.dd_open);
    edit_place(H.ed_sdesc, &H.ed_sdesc_r, H.ed_sdesc_on && H.dlg == DLG_NONE && !H.dd_open);
    edit_place(H.ed_wname, &H.ed_wname_r, H.ed_wname_on && H.dlg == DLG_NONE && !H.dd_open);
    edit_place(H.ed_hex, &H.ed_hex_r, H.ed_hex_on && H.dlg == DLG_PICK && !H.dd_open);
    edit_place(H.ed_iname, &H.ed_iname_r, H.ed_iname_on && H.dlg == DLG_IEXPORT && !H.dd_open);
    edit_place(H.ed_iauth, &H.ed_iauth_r, H.ed_iauth_on && H.dlg == DLG_IEXPORT && !H.dd_open);
    edit_place(H.ed_idesc, &H.ed_idesc_r, H.ed_idesc_on && H.dlg == DLG_IEXPORT && !H.dd_open);
}

/* ------------------------------------------------------------------ Aktionen */
static int hg_confirm(const char *text, const char *title)
{
    if (g_hg_test_confirm >= 0) return g_hg_test_confirm;
    return ui_msgbox(H.w ? H.w : g_hwnd, text, title, MB_ICONQUESTION | MB_YESNO) == IDYES;
}

static void save_pattern_open(int p)
{
    char n[200];
    if (!pil_cur()) return;
    _snprintf_s(n, sizeof n, _TRUNCATE, "%s \xC2\xB7 %s \xC2\xB7 %s", H.ctx.p[H.pilot].name, lcs_vt_name(H.vt), lcs_pat_name(p));
    dt_open(DT_SAVE_PAT, HG_K_COL, n, "", p, H.vt, p, -1);
}

static void mark_after_save(int slot, int vtonly, const char *ref, const char *label)
{
    hg_tx_t t;
    char err[200];
    if (hg_tx_begin(&H.ctx, &t) != 0) return;
    if (slot == 9) { /* Livery: alle geaenderten Patterns */
        int p;
        for (p = 0; p < HG_NPAT; p++)
            if (!hg_pat_factory(&H.rom, H.ctx.p[H.pilot].d, vtonly, p)) hg_tx_mark(&H.ctx, &t, H.pilot, vtonly, p, HG_O_GAME, ref, label);
    } else {
        hg_tx_mark(&H.ctx, &t, H.pilot, vtonly, slot, HG_O_GAME, ref, label);
    }
    hg_commit(&H.ctx, &t, NULL, err, sizeof err);
    hg_tx_end(&t);
}

/* ---- W922 HANGAR-EDIT: eigene Eintraege weiterbearbeiten (Weapon shop, Paint shop, Collection - eine Bedienlogik) ---- */
/* Namensvorschlag fuer "Save as new...": heisst der Shop noch wie der eigene Quell-Eintrag, "Copy of ..." (keine zwei
 * gleichnamigen Eintraege aus Versehen); sonst der Name aus der Werkzeugleiste */
static void new_name(const char *cur, const char *sref, char *out, size_t cap)
{
    const int k = sref && sref[0] ? item_find(sref) : -1;
    if (k >= 0 && hg_coll_own(&H.it[k]) && !strcmp(cur, H.it[k].e.name)) _snprintf_s(out, cap, _TRUNCATE, LT("gui.hg_p_copy_of"), cur);
    else strcpy_s(out, cap, cur);
    hg_u8_cut(out, 80);
}

/* Name aus der Werkzeugleiste (bereinigt); 0 = leer (Status gesetzt) */
static int save_name(const char *in, char *nm, size_t cap)
{
    strcpy_s(nm, cap, in);
    clean_text(nm, 80);
    if (!nm[0]) hg_status(LT("gui.hg_dt_need"), 2);
    return nm[0] != 0;
}

/* Weapon shop: Save = Pack in den eigenen Quell-Eintrag schreiben. Rueckgabe Index des Eintrags, -1 = nicht gespeichert */
static int ws_overwrite(void)
{
    static lwj_doc_t wd;
    const int k = ws_own_item();
    char msg[600], ref[HG_REF], nm[100];
    int bv = 0, bt = 0;
    if (k < 0) {
        hg_status(LT("gui.hg_gone"), 2);
        return -1;
    }
    if (ws_doc(&wd, &bv, &bt) != 0) {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_w_notsaved"), lcs_vt_name(bv), 'A' + bt);
        hg_status(msg, 2);
        return -1;
    }
    if (!wd.n) {
        hg_status(LT("gui.hg_w_save_empty"), 3);
        return -1;
    }
    if (!save_name(H.W.name, nm, sizeof nm)) return -1;
    strcpy_s(ref, sizeof ref, H.it[k].ref);
    if (hg_coll_save_ws(H.root, &H.it[k], wd.e, wd.n, nm) != 0) {
        hg_status(LT("gui.hg_details_fail"), 2);
        return -1;
    }
    strcpy_s(H.W.name, sizeof H.W.name, nm);
    ws_rebase(ref, nm);
    hg_reload(1);
    strcpy_s(H.selref, sizeof H.selref, ref);
    _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_saved_over"), nm);
    hg_status(msg, 1);
    return item_find(ref);
}

/* Paint shop: Save = das geoeffnete Element (Schema: gewaehltes Pattern, Livery: alle 4) im eigenen Eintrag ersetzen,
 * die uebrigen Schemata/Liveries des Eintrags bleiben. Rueckgabe Index des Eintrags, -1 = nicht gespeichert */
static int paint_overwrite(void)
{
    static lcs_doc_t cd;
    const int k = paint_own_item();
    char msg[600], ref[HG_REF], nm[100];
    if (k < 0) {
        hg_status(LT("gui.hg_gone"), 2);
        return -1;
    }
    if (!save_name(H.P.name, nm, sizeof nm)) return -1;
    if (hg_coll_load_cs(H.root, &H.it[k], &cd) != 0 || H.P.sel < 0 || H.P.sel >= cd.ns + cd.nl) {
        hg_status(LT("gui.hg_details_fail"), 2);
        return -1;
    }
    if (H.P.sel < cd.ns) {
        lcs_scheme *sc = &cd.s[H.P.sel];
        sc->c = H.P.pat[H.P.spat]; /* Farben des Schema-Reiters (N2: die anderen Reiter sind abgeblendet) */
        if (cd.ns + cd.nl == 1) strcpy_s(sc->name, sizeof sc->name, nm);
    } else {
        lcs_livery *l = &cd.l[H.P.sel - cd.ns];
        memcpy(l->pat, H.P.pat, sizeof l->pat);
        if (cd.ns + cd.nl == 1) strcpy_s(l->name, sizeof l->name, nm);
    }
    strcpy_s(ref, sizeof ref, H.it[k].ref);
    if (hg_coll_save_cs(H.root, &H.it[k], &cd, nm) != 0) {
        hg_status(LT("gui.hg_details_fail"), 2);
        return -1;
    }
    strcpy_s(H.P.name, sizeof H.P.name, nm);
    _snprintf_s(H.P.start, sizeof H.P.start, _TRUNCATE, "%s", nm);
    if (H.P.sel < cd.ns) H.P.skind = HG_K_COL;
    paint_mark_base();
    hg_reload(1);
    strcpy_s(H.selref, sizeof H.selref, ref);
    _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_saved_over"), nm);
    hg_status(msg, 1);
    return item_find(ref);
}

/* Undo last save: vorige Fassung des eigenen Eintrags (eine Stufe). Shops, die ihn offen haben, laden den Stand neu. */
static void undo_save(int us)
{
    const char *src = us == HG_US_WEAPON ? H.W.sref : us == HG_US_PAINT ? H.P.sref : H.selref;
    char ref[HG_REF], t[600];
    int k;
    strcpy_s(ref, sizeof ref, src);
    k = ref[0] ? item_find(ref) : -1;
    if (k < 0 || !hg_coll_has_prev(H.root, &H.it[k])) {
        hg_status(LT("gui.hg_undo_save_none"), 3);
        return;
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_undo_save_q"), H.it[k].e.name);
    if (!hg_confirm(t, LT("gui.hg_undo_save"))) return;
    if (hg_coll_undo_save(H.root, &H.it[k]) != 0) {
        hg_status(LT("gui.hg_details_fail"), 2);
        return;
    }
    hg_reload(1);
    k = item_find(ref);
    if (k < 0) return;
    if (!strcmp(H.W.sref, ref)) {
        const int vt = H.W.vt, ty = H.W.type;
        ws_start(100 + k);
        H.W.vt = vt, H.W.type = ty;
    }
    if (!strcmp(H.P.sref, ref)) {
        const int vt = H.P.vt;
        paint_from_item(k);
        H.P.vt = vt;
        paint_name_to_edit();
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_undo_save_done"), H.it[k].e.name);
    hg_status(t, 1);
}

/* ---- W925 HANGAR-PILOT-EDIT: "Save to pilot", "Undo last save", "Export to collection..." ----
 * Schreiben ueber den vorhandenen sicheren Weg der Apply-Schritte (hg_tx_* + hg_commit: Spiel aus, Dateien seit dem
 * Lesen unveraendert, Sicherung, atomar schreiben + zuruecklesen, Undo-Schritt). Geschrieben werden nur die geaenderten
 * Saetze bzw. Teile; hat sich ein solcher Slot im Spielstand seit dem Laden geaendert (Spiel, Apply, Undo), wird nichts
 * geschrieben. Herkunft danach "Own - in game" (bzw. Werk, wenn es der Werksstand ist). */
static void do_undo(void);
static int shop_dirty(int shop);

/* Rueckgabe 1 = "Undo last save" moeglich: das eigene Speichern ist der juengste nicht rueckgaengig gemachte Schritt */
static int pe_can_undo(int shop)
{
    const wchar_t *u = shop ? H.P.pundo : H.W.pundo;
    return u[0] && H.has_last && !_wcsicmp(H.last.dir, u);
}

/* nach dem Speichern bzw. Undo: Spielstand neu in den Shop, Ansicht (VT, Typ, Pattern, Teil) bleibt */
static void pe_reload_shop(int shop)
{
    if (shop) {
        const int pi = paint_pil(), vt = H.P.vt, p = H.P.pi, part = H.P.part, ct = H.P.copy_to;
        wchar_t u[600];
        if (pi < 0) return;
        wcscpy_s(u, 600, H.P.pundo);
        paint_pilot_open(pi, vt);
        H.P.pi = p, H.P.part = part, H.P.copy_to = ct;
        wcscpy_s(H.P.pundo, 600, u);
    } else {
        const int pi = ws_pil(), vt = H.W.vt, ty = H.W.type;
        wchar_t u[600];
        if (pi < 0) return;
        wcscpy_s(u, 600, H.W.pundo);
        ws_pilot_open(pi, vt, ty);
        wcscpy_s(H.W.pundo, 600, u);
    }
}

/* nach hg_reload: Shop im Pilot-Modus ohne ungespeicherte Aenderungen, dessen Spielstand sich geaendert hat -> neu laden */
static void pe_sync(void)
{
    int pi;
    if (H.W.pmode && (pi = ws_pil()) >= 0 && H.ctx.p[pi].fnv != H.W.pfnv && !ws_dirty()) pe_reload_shop(0);
    if (H.P.pmode && (pi = paint_pil()) >= 0 && H.ctx.p[pi].fnv != H.P.pfnv && !paint_dirty()) pe_reload_shop(1);
}

/* gemeinsamer Schluss: Commit, Meldung, Neuladen, Undo merken. Rueckgabe 0 = geschrieben, 1 = nichts, -1 = Fehler */
static int pe_commit(hg_tx_t *t, int shop, int pi, int n, int nvt)
{
    char lab[200], pl[80], err[200], msg[700];
    int rc;
    pilot_label(pi, pl, sizeof pl);
    _snprintf_s(lab, sizeof lab, _TRUNCATE, LT(shop ? "gui.hg_pe_lab_paint" : "gui.hg_pe_lab_ws"), pl);
    rc = hg_commit(&H.ctx, t, lab, err, sizeof err);
    hg_tx_end(t);
    if (rc < 0) {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_fail"), err);
        hg_status(msg, 2);
        hg_reload(0);
        return -1;
    }
    hg_reload(0);
    if (shop) H.P.pundo[0] = 0;
    else H.W.pundo[0] = 0;
    if (rc == 0 && H.has_last) wcscpy_s(shop ? H.P.pundo : H.W.pundo, 600, H.last.dir);
    pe_reload_shop(shop); /* Basis = neuer Spielstand (keine ungespeicherten Aenderungen mehr) */
    if (rc == 0)
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT(shop ? "gui.hg_pe_saved_paint" : "gui.hg_pe_saved_ws"), pl, n, nvt);
    else strcpy_s(msg, sizeof msg, LT("gui.hg_pe_nothing"));
    hg_status(msg, rc == 0 ? 1 : 3);
    return rc == 0 ? 0 : 1;
}

/* Pruefungen vor dem Schreiben (Pilot da, Spiel aus); Rueckgabe Pilot-Index oder -1 (Status gesetzt) */
static int pe_check(int shop)
{
    const int pi = shop ? paint_pil() : ws_pil();
    if (pi < 0) {
        hg_status(LT("gui.hg_gone"), 2);
        return -1;
    }
    if (hg_running()) {
        hg_status(LT("gui.hg_ro_short"), 2);
        H.ro = 1;
        return -1;
    }
    return pi;
}

/* Weapon shop: geaenderte Saetze in den Spielstand. Rueckgabe wie pe_commit */
static int ws_save_pilot(void)
{
    const int pi = pe_check(0);
    hg_tx_t t;
    int vt, ty, bv = 0, bt = 0, n, nvt;
    char msg[600];
    if (pi < 0) return -1;
    if (ws_first_bad(&bv, &bt)) {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_w_notsaved"), lcs_vt_name(bv), 'A' + bt);
        hg_status(msg, 2);
        return -1;
    }
    n = ws_pcount(&nvt);
    for (vt = 0; vt < 32; vt++)
        if (ws_pvt_changed(vt) && hg_sets_hash(H.ctx.p[pi].d, vt) != H.W.phash[vt]) {
            _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_pe_conflict"), lcs_vt_name(vt));
            hg_status(msg, 2);
            return -1;
        }
    if (hg_tx_begin(&H.ctx, &t) != 0) {
        hg_status(LT("gui.hg_err_plan"), 2);
        return -1;
    }
    for (vt = 0; vt < 32; vt++) {
        if (!ws_pvt_changed(vt)) continue;
        for (ty = 0; ty < 3; ty++) {
            lwp_entry e;
            if (!ws_differs(vt, ty)) continue;
            e = H.W.e[vt][ty];
            e.vt = (uint8_t)vt, e.type = (uint8_t)ty;
            if (hg_tx_set(&H.ctx, &t, pi, &e) < 0) {
                hg_tx_end(&t);
                _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_w_notsaved"), lcs_vt_name(vt), 'A' + ty);
                hg_status(msg, 2);
                return -1;
            }
        }
        hg_tx_ws_origin(&H.ctx, &t, pi, vt, HG_O_OWN, NULL, NULL);
    }
    return pe_commit(&t, 0, pi, n, nvt);
}

/* Paint shop: geaenderte Teile aller VTs in den Spielstand. Rueckgabe wie pe_commit */
static int paint_save_pilot(void)
{
    const int pi = pe_check(1);
    hg_tx_t t;
    int v, p, n, nvt;
    char msg[600];
    if (pi < 0) return -1;
    if (!H.rom.ok) {
        hg_status(LT("gui.hg_pe_norom"), 2);
        return -1;
    }
    n = paint_pcount(&nvt);
    for (v = 0; v < 32; v++)
        for (p = 0; p < HG_NPAT; p++)
            if (paint_ppat_changed(v, p) && lwpf_fnv(hg_patc(H.ctx.p[pi].d, v, p), HG_ENT) != H.P.phash[v][p]) {
                _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_pe_conflict"), lcs_vt_name(v));
                hg_status(msg, 2);
                return -1;
            }
    if (hg_tx_begin(&H.ctx, &t) != 0) {
        hg_status(LT("gui.hg_err_plan"), 2);
        return -1;
    }
    for (v = 0; v < 32; v++)
        for (p = 0; p < HG_NPAT; p++)
            if (paint_ppat_changed(v, p))
                hg_tx_pattern_parts(&H.ctx, &t, pi, v, p, &H.P.ppat[v][p], 1, paint_pmask(v, p), HG_O_OWN, NULL, NULL);
    return pe_commit(&t, 1, pi, n, nvt);
}

/* "Undo last save" im Pilot-Modus = der Undo-Schritt dieses Speicherns (wie "Undo last apply"), danach neu laden */
static void pe_undo(int shop)
{
    const int pi = shop ? paint_pil() : ws_pil();
    char t[700], pl[80];
    if (!pe_can_undo(shop) || pi < 0) {
        hg_status(LT("gui.hg_undo_save_none"), 3);
        return;
    }
    if (hg_running()) { /* nichts zuruecknehmen, Arbeit im Shop bleibt */
        hg_status(LT("gui.hg_ro_short"), 2);
        H.ro = 1;
        return;
    }
    pilot_label(pi, pl, sizeof pl);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT(shop_dirty(shop) ? "gui.hg_pe_undo_q_dirty" : "gui.hg_pe_undo_q"), pl);
    if (!hg_confirm(t, LT("gui.hg_undo_save"))) return;
    do_undo();
    if (shop) H.P.pundo[0] = 0;
    else H.W.pundo[0] = 0;
    pe_reload_shop(shop);
}

/* Export: Auswahl vorschlagen (geaenderte VTs, sonst der gezeigte), Name, Details-Dialog im Modus DT_PEXPORT */
static void pe_export_open(int shop)
{
    const int pi = shop ? paint_pil() : ws_pil();
    char nm[120];
    uint32_t m = 0;
    int vt;
    if (pi < 0) {
        hg_status(LT("gui.hg_gone"), 2);
        return;
    }
    if (shop) paint_pstash();
    for (vt = 0; vt < 32; vt++)
        if (shop ? paint_pvt_changed(vt) : ws_pvt_changed(vt)) m |= 1u << vt;
    if (!m) m = 1u << (shop ? H.P.vt : H.W.vt);
    if (shop) _snprintf_s(nm, sizeof nm, _TRUNCATE, LT("gui.hg_pe_ex_name_col"), H.ctx.p[pi].name);
    else _snprintf_s(nm, sizeof nm, _TRUNCATE, LT("gui.hg_w_name_pilot"), H.ctx.p[pi].name);
    hg_u8_cut(nm, 80);
    dt_open(DT_PEXPORT, shop ? HG_K_LIV : HG_K_WS, nm, "", shop ? H.P.pi : 0, LCS_ANY, shop ? H.P.pi : 0, -1);
    H.dt.shop = shop;
    H.dt.vts = m;
    H.dt.types = 7;
    H.so[SR_PICK] = 0;
}

/* Inhalt des Exports zaehlen: Saetze (Weapon) bzw. Schemata/Liveries (Paint); bad = gewaehlter Satz verstoesst gegen
 * die Regel (VT/Typ), Rueckgabe Zahl */
static int pe_export_count(int *nvt, int *bad_vt, int *bad_t)
{
    const hg_details_t *d = &H.dt;
    int vt, ty, n = 0, m = 0;
    lwp_vt v;
    if (bad_vt) *bad_vt = -1;
    for (vt = 0; vt < 32; vt++) {
        int any = 0;
        if (!((d->vts >> vt) & 1u)) continue;
        if (d->shop) {
            if (!lcs_vt_ok(vt)) continue;
            any = 1;
        } else {
            if (!hg_ws_vt(vt, &v)) continue;
            for (ty = 0; ty < 3; ty++) {
                lwp_entry e;
                if (!((d->types >> ty) & 1) || H.W.bad[vt][ty]) continue;
                e = H.W.e[vt][ty];
                e.vt = (uint8_t)vt, e.type = (uint8_t)ty;
                if (hg_ws_check(&e, NULL) != HG_WS_OK && bad_vt && *bad_vt < 0) *bad_vt = vt, *bad_t = ty;
                any++;
            }
        }
        n += any;
        m += any > 0;
    }
    if (nvt) *nvt = m;
    return n;
}

/* Export ausfuehren: neuer eigener Eintrag (Made in Hangar), der Pilot und die Arbeit im Shop bleiben unveraendert */
static void pe_export_do(void)
{
    hg_details_t *d = &H.dt;
    char id[LML_ID_MAX], msg[600];
    int vt, rc = -1, n, nvt, bv = -1, bt = 0;
    n = pe_export_count(&nvt, &bv, &bt);
    if (!n) {
        hg_status(LT("gui.hg_pe_ex_empty"), 3);
        return;
    }
    if (bv >= 0) {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_w_notsaved"), lcs_vt_name(bv), 'A' + bt);
        hg_status(msg, 2);
        return;
    }
    H.dlg = DLG_NONE;
    if (!d->shop) {
        static lwj_doc_t wd;
        int ty;
        memset(&wd, 0, sizeof wd);
        strcpy_s(wd.name, sizeof wd.name, d->name);
        strcpy_s(wd.desc, sizeof wd.desc, d->desc);
        for (vt = 0; vt < 32; vt++) {
            lwp_vt v;
            if (!((d->vts >> vt) & 1u) || !hg_ws_vt(vt, &v)) continue;
            for (ty = 0; ty < 3 && wd.n < LWJ_MAXSETS; ty++) {
                if (!((d->types >> ty) & 1) || H.W.bad[vt][ty]) continue;
                wd.e[wd.n] = H.W.e[vt][ty];
                wd.e[wd.n].vt = (uint8_t)vt, wd.e[wd.n].type = (uint8_t)ty;
                wd.n++;
            }
        }
        rc = H.root[0] && wd.n && lwj_pack_check(&wd) == LWJ_OK ? hg_coll_add_ws(H.root, &wd, HG_SRC_MADE, d->desc, "", id, sizeof id) : -1;
        if (rc == 0) _snprintf_s(H.selref, sizeof H.selref, _TRUNCATE, "ws:%s", id);
    } else {
        static lcs_doc_t cd;
        const int one = nvt == 1, col = d->kind == HG_K_COL;
        int all[32], na = vt_list(all), i;
        paint_pstash();
        memset(&cd, 0, sizeof cd);
        strcpy_s(cd.name, sizeof cd.name, d->name);
        strcpy_s(cd.desc, sizeof cd.desc, d->desc);
        for (i = 0; i < na; i++) {
            const int v = all[i];
            char nm[120];
            if (!((d->vts >> v) & 1u)) continue;
            if (one) strcpy_s(nm, sizeof nm, d->name);
            else _snprintf_s(nm, sizeof nm, _TRUNCATE, "%s \xC2\xB7 %s", d->name, lcs_vt_name(v));
            hg_u8_cut(nm, 80);
            if (col && cd.ns < LCS_MAXS) {
                lcs_scheme *sc = &cd.s[cd.ns++];
                strcpy_s(sc->name, sizeof sc->name, nm);
                strcpy_s(sc->desc, sizeof sc->desc, d->desc);
                sc->vt = v;
                sc->pattern = d->pat;
                sc->c = H.P.ppat[v][d->pat];
            } else if (!col && cd.nl < LCS_MAXL) {
                lcs_livery *l = &cd.l[cd.nl++];
                strcpy_s(l->name, sizeof l->name, nm);
                strcpy_s(l->desc, sizeof l->desc, d->desc);
                l->vt = v;
                memcpy(l->pat, H.P.ppat[v], sizeof l->pat);
            }
        }
        rc = H.root[0] && cd.ns + cd.nl > 0 ? hg_coll_add_cs(H.root, &cd, HG_SRC_MADE, d->desc, "", id, sizeof id) : -1;
        if (rc == 0) _snprintf_s(H.selref, sizeof H.selref, _TRUNCATE, "col:%s", id);
    }
    hg_reload(1);
    if (rc != 0) {
        hg_status(LT("gui.hg_details_fail"), 2);
        return;
    }
    _snprintf_s(msg, sizeof msg, _TRUNCATE, LT(d->shop ? "gui.hg_pe_ex_done_col" : "gui.hg_pe_ex_done_ws"), d->name, n, nvt);
    hg_status(msg, 1);
}

/* ---- W922 N2: ungespeicherte Aenderungen in Weapon shop (shop 0) / Paint shop (shop 1) ----
 * Wechsel von "Start from", "Edit" aus der Sammlung, Seitenwechsel weg vom Shop und Schliessen fragen nach: Save (eigener
 * Eintrag) bzw. Save as new..., Discard, Cancel. Die Aktion wird gemerkt und nach Save/Discard ausgefuehrt. */
static int shop_dirty(int shop)
{
    return shop == 2 ? ins_dirty() : shop ? paint_dirty() : ws_dirty(); /* 2: W928 Insignia */
}

static int leave_check(int shop, int kind, int id, int arg)
{
    if (!shop_dirty(shop)) return 1;
    if (g_hg_test_leave == 1) { /* Selbsttest: gleich verwerfen */
        if (shop == 2) ins_revert();
        else if (shop) paint_revert();
        else ws_revert();
        return 1;
    }
    if (g_hg_test_leave == 0) return 0;
    H.lv.on = 1, H.lv.shop = shop, H.lv.kind = kind, H.lv.id = id, H.lv.arg = arg;
    H.dd_open = 0;
    H.dlg = DLG_LEAVE;
    H.dlg_want = H.dlg_used = 0;
    return 0;
}

/* Schliessen des Fensters: beide Shops pruefen; 1 = darf schliessen */
static int leave_close_ok(void)
{
    return leave_check(0, LV_CLOSE, 0, 0) && leave_check(1, LV_CLOSE, 0, 0) && leave_check(2, LV_CLOSE, 0, 0);
}

static void start_pick(int id, int v);

static void leave_resume(void)
{
    const int kind = H.lv.kind, id = H.lv.id, arg = H.lv.arg;
    if (!H.lv.on) return;
    H.lv.on = 0;
    if (kind == LV_CLICK) hg_click(id, arg);
    else if (kind == LV_DD) start_pick(id, arg);
    else if (kind == LV_CLOSE && leave_close_ok()) {
        if (H.w && !H.shot) PostMessageW(H.w, WM_CLOSE, 0, 0);
        else H.close_req = 1;
    }
}

/* Dialog-Knoepfe: OK = Save (eigener Eintrag) bzw. Save as new..., Discard */
static void leave_save(void)
{
    const int shop = H.lv.shop, own = shop == 2 ? 0 : shop ? paint_own_item() >= 0 : ws_own_item() >= 0;
    H.dlg = DLG_NONE;
    if (shop == 2) { /* W928: Insignie in ihren Platz speichern, dann weiter */
        if (ins_save_to(ins_cur_slot(), 0) == 0) leave_resume();
        else H.lv.on = 0;
        return;
    }
    if (shop ? H.P.pmode : H.W.pmode) { /* W925: Save to pilot, dann weiter */
        if ((shop ? paint_save_pilot() : ws_save_pilot()) >= 0) leave_resume();
        else H.lv.on = 0;
        return;
    }
    if (own) {
        if ((shop ? paint_overwrite() : ws_overwrite()) >= 0) leave_resume();
        else H.lv.on = 0;
        return;
    }
    hg_click(shop ? HX_P_SAVENEW : HX_W_SAVENEW, 0); /* Details-Dialog; nach dem Speichern geht es weiter (dt_save) */
    if (H.dlg != DLG_DETAILS) H.lv.on = 0;
}

static void leave_discard(void)
{
    if (H.lv.shop == 2) ins_revert();
    else if (H.lv.shop) paint_revert();
    else ws_revert();
    H.dlg = DLG_NONE;
    leave_resume();
}

static void dlg_leave(void)
{
    const int shop = H.lv.shop, ins = shop == 2, own = ins ? 0 : shop ? paint_own_item() >= 0 : ws_own_item() >= 0,
              pm = ins ? 0 : shop ? H.P.pmode : H.W.pmode;
    int x, y, w = S(640), h = S(300), yy, nvt = 0;
    char t[600], iname[80], iok[80];
    const char *ok = LT(pm ? "gui.hg_pe_save" : own ? "gui.hg_save" : "gui.hg_save_new");
    int ok_en = 1;
    if (ins) { /* W928: Insignia - Save to slot NN (nicht mit offener Import-Vorschau) */
        ins_leave_text(iname, sizeof iname);
        _snprintf_s(iok, sizeof iok, _TRUNCATE, LT("gui.ins_save_to"), ins_cur_slot());
        ok = iok;
        ok_en = ins_can_save();
    } else if (pm) { /* W925: Save to pilot */
        int bv, bt;
        ok_en = !H.ro && (shop ? H.rom.ok : !ws_first_bad(&bv, &bt));
    } else if (!shop) {
        int bv, bt;
        ok_en = ws_count(&nvt, NULL) > 0 && !ws_first_bad(&bv, &bt);
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_lv_q"), ins ? iname : shop ? H.P.name : H.W.name);
    dlg_frame(&x, &y, &w, &h, LT("gui.hg_lv_title"), LT(ins ? "gui.hg_tab_insig" : shop ? "gui.hg_tab_paint" : "gui.hg_tab_weapon"));
    yy = y + S(70);
    yy += htextw(HF_BODY, t, x + S(18), yy, w - S(36), HC_TEXT) + S(10);
    yy += htextw(HF_SMALL, LT(ins ? (ok_en ? "gui.ins_lv_note" : "gui.ins_lv_impnote") : pm ? "gui.hg_lv_note_pe" : own ? "gui.hg_lv_note_own"
                                                                                       : "gui.hg_lv_note_new"),
                 x + S(18), yy, w - S(36), HC_MUTED) + S(8);
    H.dlg_want = yy - y + S(16) + S(58);
    {
        const int by = y + h - S(46), cw = btn_w(LT("gui.btn_cancel"), BS_NORMAL), ow = btn_w(ok, BS_PRIMARY),
                  dw = btn_w(LT("gui.hg_lv_discard"), BS_NORMAL);
        btn(x + S(18), by, cw, S(34), LT("gui.btn_cancel"), HX_D_CANCEL, 0, BS_NORMAL, 1, LT("gui.hg_lv_cancel_tip"));
        btn(x + w - S(18) - ow, by, ow, S(34), ok, HX_D_OK, 0, BS_PRIMARY, ok_en,
            ok_en ? NULL : LT(ins ? "gui.ins_lv_impnote" : "gui.hg_w_save_empty"));
        btn(x + w - S(18) - ow - S(8) - dw, by, dw, S(34), LT("gui.hg_lv_discard"), HX_LV_DISCARD, 0, BS_NORMAL, 1,
            LT("gui.hg_lv_discard_tip"));
    }
}

static void dt_save(void)
{
    hg_details_t *d = &H.dt;
    char id[LML_ID_MAX], msg[600], ref[HG_REF];
    int rc = -1;
    dt_read_edits();
    clean_text(d->name, 80);
    clean_text(d->desc, LML_DESC);
    if (!d->name[0]) return;
    if (d->mode == DT_PEXPORT) { /* W925: Export aus "Edit pilot" */
        pe_export_do();
        return;
    }
    if (d->mode == DT_RENAME) {
        if (d->item < 0 || d->item >= H.ni) { /* R1: Eintrag verschwunden */
            hg_status(LT("gui.hg_gone"), 2);
            H.dlg = DLG_NONE;
            return;
        }
        if (d->item >= 0 && d->item < H.ni)
            rc = hg_coll_rename(H.root, &H.it[d->item], d->name, d->desc, d->kind == HG_K_COL ? d->pat : -1, d->kind != HG_K_WS ? d->vt : -2);
        hg_status(LT(rc == 0 ? "gui.hg_details_saved" : "gui.hg_details_fail"), rc == 0 ? 1 : 2);
        H.dlg = DLG_NONE;
        hg_reload(1);
        return;
    }
    if (d->mode == DT_WSHOP) { /* 2d: aus dem Weapon shop, Herkunft "Made in Hangar"; jeder Satz nach der Regel des Clients */
        static lwj_doc_t wd;
        int bv = 0, bt = 0;
        const int apply = d->apply_after;
        H.dlg = DLG_NONE;
        strcpy_s(H.W.name, sizeof H.W.name, d->name);
        if (ws_doc(&wd, &bv, &bt) != 0 || !wd.n) {
            _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_w_notsaved"), lcs_vt_name(bv), 'A' + bt);
            hg_status(msg, 2);
            return;
        }
        strcpy_s(wd.name, sizeof wd.name, d->name);
        strcpy_s(wd.desc, sizeof wd.desc, d->desc);
        rc = H.root[0] && lwj_pack_check(&wd) == LWJ_OK ? hg_coll_add_ws(H.root, &wd, HG_SRC_MADE, d->desc, "", id, sizeof id) : -1;
        hg_reload(1);
        if (rc != 0) {
            hg_status(LT("gui.hg_details_fail"), 2);
            return;
        }
        _snprintf_s(H.selref, sizeof H.selref, _TRUNCATE, "ws:%s", id);
        ws_rebase(H.selref, d->name); /* W922: weitere Saves gehen in den neuen eigenen Eintrag */
        ws_name_to_edit();
        if (H.lv.on) { /* N2: aus der Rueckfrage - aufgeschobene Aktion */
            leave_resume();
            return;
        }
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_saved_made"), d->name);
        hg_status(msg, 1);
        if (apply) {
            const int k = item_find(H.selref);
            if (k >= 0) {
                H.vt = H.W.vt;
                ap_open_coll(k, HG_K_WS, -1);
                H.ap.wsscope = 1; /* W922: alle VTs des neuen Eintrags (W927: ohne "Only <VT>", Matrix waehlbar) */
                H.dlg_want = H.dlg_used = 0;
            }
        }
        return;
    }
    if (d->mode == DT_PAINT_COL || d->mode == DT_PAINT_LIV) { /* 2b: aus dem Paint shop, Herkunft "Made in Hangar" */
        static lcs_doc_t cd;
        const int apply = d->apply_after;
        memset(&cd, 0, sizeof cd);
        strcpy_s(cd.name, sizeof cd.name, d->name);
        strcpy_s(cd.desc, sizeof cd.desc, d->desc);
        if (d->mode == DT_PAINT_COL) {
            cd.ns = 1;
            strcpy_s(cd.s[0].name, sizeof cd.s[0].name, d->name);
            strcpy_s(cd.s[0].desc, sizeof cd.s[0].desc, d->desc);
            cd.s[0].vt = d->vt;
            cd.s[0].pattern = d->pat;
            cd.s[0].c = H.P.pat[d->src_pat];
        } else {
            cd.nl = 1;
            strcpy_s(cd.l[0].name, sizeof cd.l[0].name, d->name);
            strcpy_s(cd.l[0].desc, sizeof cd.l[0].desc, d->desc);
            cd.l[0].vt = d->vt;
            memcpy(cd.l[0].pat, H.P.pat, sizeof cd.l[0].pat);
        }
        rc = H.root[0] ? hg_coll_add_cs(H.root, &cd, HG_SRC_MADE, d->desc, "", id, sizeof id) : -1;
        H.dlg = DLG_NONE;
        hg_reload(1);
        if (rc != 0) {
            hg_status(LT("gui.hg_details_fail"), 2);
            return;
        }
        _snprintf_s(H.selref, sizeof H.selref, _TRUNCATE, "col:%s", id);
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_saved_made"), d->name);
        hg_status(msg, 1);
        /* W922: der neue eigene Eintrag ist die Quelle (Save ueberschreibt ihn) */
        strcpy_s(H.P.name, sizeof H.P.name, d->name);
        strcpy_s(H.P.sref, sizeof H.P.sref, H.selref);
        _snprintf_s(H.P.start, sizeof H.P.start, _TRUNCATE, "%s", d->name);
        H.P.sel = 0;
        H.P.skind = d->mode == DT_PAINT_COL ? HG_K_COL : HG_K_LIV;
        H.P.spat = d->src_pat;
        paint_mark_base();
        if (H.lv.on) {
            paint_name_to_edit();
            leave_resume();
            return;
        }
        paint_name_to_edit();
        if (apply) {
            const int k = item_find(H.selref);
            if (k >= 0) {
                H.vt = H.P.vt; /* "nur dieser VT" = der VT der Vorschau */
                ap_open(k, 0, 0, d->mode == DT_PAINT_COL ? d->pat : -1);
                H.dlg_want = H.dlg_used = 0;
            }
        }
        return;
    }
    if (!pil_cur() || !H.root[0]) {
        hg_status(LT("gui.hg_details_fail"), 2);
        H.dlg = DLG_NONE;
        return;
    }
    if (d->mode == DT_SAVE_WS) {
        static lwj_doc_t wd;
        lwp_entry e[3];
        int ok[3], k;
        memset(&wd, 0, sizeof wd);
        hg_sets_read(H.ctx.p[H.pilot].d, H.vt, e, ok);
        for (k = 0; k < 3; k++)
            if (ok[k]) wd.e[wd.n++] = e[k];
        strcpy_s(wd.name, sizeof wd.name, d->name);
        strcpy_s(wd.desc, sizeof wd.desc, d->desc);
        rc = wd.n > 0 ? hg_coll_add_ws(H.root, &wd, HG_SRC_GAME, d->desc, "", id, sizeof id) : -1;
        if (rc == 0) {
            _snprintf_s(ref, sizeof ref, _TRUNCATE, "ws:%s", id);
            mark_after_save(HG_SLOT_WS, H.vt, ref, d->name);
        }
    } else {
        static lcs_doc_t cd;
        memset(&cd, 0, sizeof cd);
        strcpy_s(cd.name, sizeof cd.name, d->name);
        strcpy_s(cd.desc, sizeof cd.desc, d->desc);
        if (d->mode == DT_SAVE_PAT) {
            cd.ns = 1;
            strcpy_s(cd.s[0].name, sizeof cd.s[0].name, d->name);
            strcpy_s(cd.s[0].desc, sizeof cd.s[0].desc, d->desc);
            cd.s[0].vt = d->vt;
            cd.s[0].pattern = d->pat;
            hg_pat_to_lcs(&H.rom, hg_patc(H.ctx.p[H.pilot].d, H.vt, d->src_pat), H.vt, d->src_pat, &cd.s[0].c);
        } else {
            int p;
            cd.nl = 1;
            strcpy_s(cd.l[0].name, sizeof cd.l[0].name, d->name);
            strcpy_s(cd.l[0].desc, sizeof cd.l[0].desc, d->desc);
            cd.l[0].vt = d->vt;
            for (p = 0; p < HG_NPAT; p++) hg_pat_to_lcs(&H.rom, hg_patc(H.ctx.p[H.pilot].d, H.vt, p), H.vt, p, &cd.l[0].pat[p]);
        }
        rc = hg_coll_add_cs(H.root, &cd, HG_SRC_GAME, d->desc, "", id, sizeof id);
        if (rc == 0) {
            _snprintf_s(ref, sizeof ref, _TRUNCATE, "col:%s", id);
            mark_after_save(d->mode == DT_SAVE_PAT ? d->src_pat : 9, H.vt, ref, d->name);
        }
    }
    if (rc == 0) {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_saved"), d->name);
        hg_status(msg, 1);
        _snprintf_s(H.selref, sizeof H.selref, _TRUNCATE, "%s", ref);
    } else {
        hg_status(LT("gui.hg_details_fail"), 2);
    }
    H.dlg = DLG_NONE;
    hg_reload(1);
}

static void save_all(void)
{
    static lwj_doc_t wd;
    static lcs_doc_t cd;
    const hg_pilot_t *pl = pil_cur();
    int vts[32], nv = vt_list(vts), i, p, nc = 0, items = 0;
    if (!pl) return;
    char id[LML_ID_MAX], msg[600];
    if (!pl->d || !H.root[0]) return;
    memset(&wd, 0, sizeof wd);
    memset(&cd, 0, sizeof cd);
    _snprintf_s(wd.name, sizeof wd.name, _TRUNCATE, LT("gui.hg_all_ws_name"), pl->name);
    for (i = 0; i < nv; i++) {
        lwp_entry e[3];
        int ok[3], k;
        if (!hg_vt_has_sets(vts[i])) continue;
        hg_sets_read(pl->d, vts[i], e, ok);
        for (k = 0; k < 3 && wd.n < LWJ_MAXSETS; k++)
            if (ok[k]) wd.e[wd.n++] = e[k];
    }
    if (wd.n > 0 && hg_coll_add_ws(H.root, &wd, HG_SRC_GAME, NULL, "", id, sizeof id) == 0) items++;
    _snprintf_s(cd.name, sizeof cd.name, _TRUNCATE, LT("gui.hg_all_col_name"), pl->name);
    for (i = 0; i < nv && H.rom.ok; i++)
        for (p = 0; p < HG_NPAT && cd.ns < LCS_MAXS; p++) {
            lcs_scheme *s;
            if (hg_pat_factory(&H.rom, pl->d, vts[i], p)) continue;
            s = &cd.s[cd.ns++];
            _snprintf_s(s->name, sizeof s->name, _TRUNCATE, "%s \xC2\xB7 %s \xC2\xB7 %s", pl->name, lcs_vt_name(vts[i]), lcs_pat_name(p));
            s->vt = vts[i];
            s->pattern = p;
            hg_pat_to_lcs(&H.rom, hg_patc(pl->d, vts[i], p), vts[i], p, &s->c);
            nc++;
        }
    if (cd.ns > 0 && hg_coll_add_cs(H.root, &cd, HG_SRC_GAME, NULL, "", id, sizeof id) == 0) items++;
    _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_saved_all"), pl->name, wd.n, nc, items);
    hg_status(msg, items ? 1 : 3);
    hg_reload(1);
}

static void do_undo(void)
{
    wchar_t hdd[1200];
    hg_step_t st;
    hg_undo_res r;
    char err[200], msg[600];
    int rc;
    if (hg_running()) {
        hg_status(LT("gui.hg_ro_short"), 2);
        return;
    }
    hg_hdd(hdd, 1200);
    rc = hg_undo(hdd, &st, &r, err, sizeof err);
    if (rc == 0 && r.changed == 0) _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_undone"), st.label[0] ? st.label : LT("gui.hg_step_lwpl"), r.written);
    else if (rc == 0) _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_undone_kept"), r.written, r.changed);
    else if (rc == 1) strcpy_s(msg, sizeof msg, LT("gui.hg_undo_none"));
    else _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.hg_fail"), err);
    hg_status(msg, rc < 0 ? 2 : rc == 0 && r.changed == 0 ? 1 : 3);
    hg_reload(0);
}

static void newp_factory(void)
{
    hg_tx_t t;
    char err[200];
    int rc;
    if (hg_running() || hg_tx_begin(&H.ctx, &t) != 0) return;
    t.newp = 1;
    t.newp_off = 1;
    rc = hg_commit(&H.ctx, &t, LT("gui.hg_lab_newp_fac"), err, sizeof err);
    hg_tx_end(&t);
    hg_status(LT(rc == 0 ? "gui.hg_newp_fac_done" : "gui.hg_details_fail"), rc == 0 ? 1 : 2);
    hg_reload(0);
}

/* 2b: neue Piloten bekommen wieder die Werksfarben (Schalter aus, Tabelle bleibt fuer Undo liegen) */
static void newp_colors_factory(void)
{
    hg_tx_t t;
    char err[200];
    int rc;
    if (hg_running() || hg_tx_begin(&H.ctx, &t) != 0) return;
    t.newp_col = 2;
    rc = hg_commit(&H.ctx, &t, LT("gui.hg_lab_newp_colfac"), err, sizeof err);
    hg_tx_end(&t);
    hg_status(LT(rc == 0 ? "gui.hg_newp_colfac_done" : "gui.hg_details_fail"), rc == 0 ? 1 : 2);
    hg_reload(0);
}

static void import_file(void)
{
    wchar_t path[MAX_PATH] = L"";
    char id[LML_ID_MAX], msg[400], st[600];
    int kind = 0;
    if (g_hg_test_open[0]) {
        wcscpy_s(path, MAX_PATH, g_hg_test_open);
    } else {
        OPENFILENAMEW of;
        wchar_t filt[300];
        _snwprintf_s(filt, 300, _TRUNCATE,
                     L"Steelbound (*.sbcolors.json, *.sbloadout.json, *.zip)%c*.sbcolors.json;*.sbloadout.json;*.zip%c*.json%c*.json%c%c", 0, 0,
                     0, 0, 0);
        memset(&of, 0, sizeof of);
        of.lStructSize = sizeof of;
        of.hwndOwner = H.w;
        of.lpstrFilter = filt;
        of.lpstrFile = path;
        of.nMaxFile = MAX_PATH;
        of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (H.shot || g_in_gui_selftest || !GetOpenFileNameW(&of)) return;
    }
    if (hg_coll_import(H.root, path, id, sizeof id, &kind, msg, sizeof msg) == 0) {
        _snprintf_s(H.selref, sizeof H.selref, _TRUNCATE, "%s:%s", kind == HG_K_WS ? "ws" : "col", id);
        H.kind = 0;
        H.origin = 0;
        H.tab = TAB_COLL;
        hg_status(LT("gui.hg_imported"), 1);
    } else {
        _snprintf_s(st, sizeof st, _TRUNCATE, LT("gui.hg_import_fail"), msg);
        hg_status(st, 2);
    }
    hg_reload(1);
}

/* hg_click: Kopf, Verlauf (alle Reiter). 1 = Klick gehoert hierher. */
static int hg_click_main(int id, int arg)
{
    switch (id) {
    case HX_NAV: /* W922 N2: weg vom Shop mit ungespeicherten Aenderungen -> Rueckfrage */
        if (H.tab == TAB_WEAPON && arg != TAB_WEAPON && !leave_check(0, LV_CLICK, id, arg)) break;
        if (H.tab == TAB_PAINT && arg != TAB_PAINT && !leave_check(1, LV_CLICK, id, arg)) break;
        if (H.tab == TAB_INSIG && arg != TAB_INSIG && !leave_check(2, LV_CLICK, id, arg)) break; /* W928 */
        H.tab = arg;
        break;
    case HX_HELP: H.dlg = DLG_HELP; H.so[SR_DLG] = 0; break; /* W936: Hilfe rollt, oben beginnen */
    case HX_LOOK: s_look = arg == 1 ? HG_LOOK_MENU : HG_LOOK_MODEL; break;
    case HX_UNDO: do_undo(); break;
    case HX_PE_UNDO: pe_undo(arg); break;
    case HX_UNDOSAVE: undo_save(arg); break;
    default:
        return 0;
    }
    return 1;
}

/* hg_click: Reiter Pilots (inkl. Neu-Piloten, Sprung in die Shops). 1 = Klick gehoert hierher. */
static int hg_click_pilots(int id, int arg)
{
    const int pil_ok = H.pilot >= 0 && H.pilot < H.ctx.np;
    char t[600];
    switch (id) {
    case HX_PILOT: H.pilot = arg; H.el = -1; break;
    case HX_VTROW: H.vt = arg; H.el = -1; break;
    case HX_CELL: H.vt = arg / 8; H.el = arg % 8; break;
    case HX_DETPAT: H.el = arg; break;
    case HX_A_WS: if (pil_ok) ap_open(-1, 0, HG_K_WS, -1); break;
    case HX_A_LIV: if (pil_ok) ap_open(-1, 0, HG_K_COL, -2); break;
    case HX_A_COL: if (pil_ok) ap_open(-1, 0, HG_K_COL, arg); break;
    case HX_SAVE_LIV:
        if (pil_ok) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_liv_name"), H.ctx.p[H.pilot].name, lcs_vt_name(H.vt));
            dt_open(DT_SAVE_LIV, HG_K_LIV, t, "", 0, LCS_ANY, 0, -1);
        }
        break;
    case HX_SAVE_WS:
        if (pil_ok) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_ws_name"), H.ctx.p[H.pilot].name, lcs_vt_name(H.vt));
            dt_open(DT_SAVE_WS, HG_K_WS, t, "", 0, LCS_ANY, 0, -1);
        }
        break;
    case HX_SAVE_PAT: if (pil_ok) save_pattern_open(arg); break;
    case HX_RESET_VT: if (pil_ok) rs_open(-1); break;
    case HX_RESET_WS: if (pil_ok) rs_open(HG_SLOT_WS); break;
    case HX_RESET_PAT: if (pil_ok) rs_open(arg); break;
    case HX_RESET_ALL: if (pil_ok) rs_open(9); break;
    case HX_SAVE_ALL: if (pil_ok) save_all(); break;
    case HX_NEWP_CHANGE: ap_open(-1, 1, HG_K_WS, -1); break;
    case HX_NEWP_FACTORY: newp_factory(); break;
    /* W897 2b: Farben fuer neue Piloten */
    case HX_NEWP_LIV: ap_open(-1, 1, HG_K_COL, -2); break;
    case HX_NEWP_COL: ap_open(-1, 1, HG_K_COL, -3); break;
    case HX_NEWP_COLFAC: newp_colors_factory(); break;
    /* W897 2b: Paint shop */
    case HX_PAINT: /* aus Pilots: W925 Modus "Edit pilot" mit diesem Piloten und VT, Pattern = angeklicktes */
        if (pil_ok && H.ctx.p[H.pilot].d) {
            const int same = H.P.pmode && !_wcsicmp(H.P.prel, H.ctx.p[H.pilot].rel); /* gleicher Pilot: Arbeit bleibt */
            if (!same && !leave_check(1, LV_CLICK, id, arg)) break;
            if (same) paint_set_vt(H.vt);
            else paint_pilot_open(H.pilot, H.vt);
            H.P.pi = arg >= 0 && arg < HG_NPAT ? arg : H.el >= 0 && H.el < HG_NPAT ? H.el : 0; /* -1: angeklicktes Pattern */
            H.P.part = 0;
            H.tab = TAB_PAINT;
        }
        break;
    case HX_WSHOP: /* W925: aus Pilots in den Weapon shop - Modus "Edit pilot" mit diesem Piloten und VT */
        if (pil_ok && H.ctx.p[H.pilot].d) {
            const int same = H.W.pmode && !_wcsicmp(H.W.prel, H.ctx.p[H.pilot].rel);
            if (!same && !leave_check(0, LV_CLICK, id, arg)) break;
            if (same) H.W.vt = H.vt, H.W.type = 0;
            else ws_pilot_open(H.pilot, H.vt, 0);
            H.so[SR_WCMP] = 0;
            H.tab = TAB_WEAPON;
        }
        break;
    default:
        return 0;
    }
    return 1;
}

/* hg_click: Paint shop und Farbwaehler. 1 = Klick gehoert hierher. */
static int hg_click_paint(int id, int arg)
{
    char t[600];
    switch (id) {
    case HX_P_PMODE:
        if ((arg == 0) == (H.P.pmode != 0) || !leave_check(1, LV_CLICK, id, arg)) break;
        {
            const int p = H.P.pi, pi = arg == 0 ? pe_default_pilot() : -1;
            if (arg == 0 && pi < 0) {
                hg_status(LT("gui.hg_pe_nopilot"), 3);
                break;
            }
            if (arg == 0) paint_pilot_open(pi, H.P.vt);
            else paint_open_factory(H.P.vt);
            H.P.pi = p;
        }
        break;
    case HX_P_TOPILOT: paint_save_pilot(); break;
    case HX_P_EXPORT: pe_export_open(1); break;
    case HX_P_PAT: H.P.pi = arg; if (H.P.copy_to == arg) H.P.copy_to = (arg + 1) % HG_NPAT; break;
    case HX_P_THUMB: H.P.pi = arg; if (H.P.copy_to == arg) H.P.copy_to = (arg + 1) % HG_NPAT; break;
    case HX_P_ROW: case HX_P_SIL: H.P.part = arg; break;
    case HX_P_SWATCH: pick_open(arg); break;
    case HX_P_SLIDER: break; /* Ziehen in WM_LBUTTONDOWN/WM_MOUSEMOVE */
    case HX_P_ALL: {
        int k;
        const lcs_val v = H.P.pat[H.P.pi].p[H.P.part];
        for (k = 0; k < HG_NPART; k++) H.P.pat[H.P.pi].p[k] = v;
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_p_all_done"), lcs_pat_name(H.P.pi), lcs_part_name(H.P.part));
        hg_status(t, 1);
        break;
    }
    case HX_P_RESETPAT: {
        int k;
        for (k = 0; k < HG_NPART; k++) {
            memset(&H.P.pat[H.P.pi].p[k], 0, sizeof(lcs_val));
            H.P.pat[H.P.pi].p[k].fac = 1;
        }
        break;
    }
    case HX_P_COPY:
        if (H.P.copy_to != H.P.pi) {
            H.P.pat[H.P.copy_to] = H.P.pat[H.P.pi];
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_p_copy_done"), lcs_pat_name(H.P.pi), lcs_pat_name(H.P.copy_to));
            hg_status(t, 1);
        }
        break;
    case HX_P_CPART: H.P.clip = H.P.pat[H.P.pi].p[arg]; H.P.has_clip = 1; H.P.part = arg; break;
    case HX_P_PPART: if (H.P.has_clip) H.P.pat[H.P.pi].p[arg] = H.P.clip; H.P.part = arg; break;
    case HX_P_RPART:
        memset(&H.P.pat[H.P.pi].p[arg], 0, sizeof(lcs_val));
        H.P.pat[H.P.pi].p[arg].fac = 1;
        H.P.part = arg;
        break;
    case HX_P_SAVE: paint_overwrite(); break; /* W922: eigenen Eintrag ueberschreiben */
    case HX_P_SAVENEW: case HX_P_SAVEAPPLY: {
        /* W922: Save as new... - Livery (alle 4 Patterns) oder Schema (gewaehltes Pattern) im Dialog; Vorschlag wie die
         * Quelle. Save & apply... mit eigenem Eintrag als Quelle: ueberschreiben, dann anwenden */
        const int col = H.P.skind == HG_K_COL;
        char nm[120];
        if (id == HX_P_SAVEAPPLY && paint_own_item() >= 0) {
            const int k = paint_overwrite();
            if (k >= 0) {
                H.vt = H.P.vt; /* "nur dieser VT" = der VT der Vorschau */
                ap_open(k, 0, 0, H.P.skind == HG_K_COL ? H.P.pi : -1);
                H.dlg_want = H.dlg_used = 0;
            }
            break;
        }
        new_name(H.P.name, H.P.sref, nm, sizeof nm);
        dt_open(col ? DT_PAINT_COL : DT_PAINT_LIV, col ? HG_K_COL : HG_K_LIV, nm, "", H.P.pi, LCS_ANY, H.P.pi, -1);
        H.dt.apply_after = id == HX_P_SAVEAPPLY;
        break;
    }
    case HX_PK_CHIP: pick_set_menu(kPal[arg].h, kPal[arg].l, kPal[arg].s); break; /* genau diese Menue-Werte */
    case HX_PK_RECENT:
        pick_set(H.PK.recent[arg]);
        H.PK.want_menu = H.PK.recent_menu[arg];
        break;
    case HX_PK_ALL: H.PK.all = !H.PK.all; break;
    case HX_PK_MORE: {
        CHOOSECOLORW cc;
        static COLORREF custom[16];
        memset(&cc, 0, sizeof cc);
        cc.lStructSize = sizeof cc;
        cc.hwndOwner = H.w;
        cc.rgbResult = RGB(H.PK.want[0], H.PK.want[1], H.PK.want[2]);
        cc.lpCustColors = custom;
        cc.Flags = CC_RGBINIT | CC_FULLOPEN;
        if (H.w && !H.shot && !g_in_gui_selftest && ChooseColorW(&cc)) {
            const uint8_t c[3] = { GetRValue(cc.rgbResult), GetGValue(cc.rgbResult), GetBValue(cc.rgbResult) };
            pick_set(c);
        }
        break;
    }
    default:
        return 0;
    }
    return 1;
}

/* hg_click: Weapon shop. 1 = Klick gehoert hierher. */
static int hg_click_weapon(int id, int arg)
{
    char t[600];
    switch (id) {
    case HX_W_PMODE: /* W925: Edit pilot (0) / Make collection item (1) - mit Rueckfrage bei ungespeicherten Aenderungen */
        if ((arg == 0) == (H.W.pmode != 0) || !leave_check(0, LV_CLICK, id, arg)) break;
        if (arg == 0) {
            const int pi = pe_default_pilot();
            if (pi < 0) {
                hg_status(LT("gui.hg_pe_nopilot"), 3);
                break;
            }
            ws_pilot_open(pi, H.W.vt, H.W.type);
        } else {
            const int vt = H.W.vt, ty = H.W.type;
            ws_open_default();
            H.W.vt = vt, H.W.type = ty;
            ws_name_to_edit();
        }
        break;
    case HX_W_TOPILOT: ws_save_pilot(); break;
    case HX_W_EXPORT: pe_export_open(0); break;
    /* W897 2d: Weapon shop */
    case HX_W_VT: H.W.vt = arg; H.so[SR_WCMP] = 0; break;
    case HX_W_TYPE: H.W.type = arg; break;
    case HX_W_RESETT: /* Werks-Satz, nicht im Pack (W922: auch nicht im eigenen Eintrag) */
        hg_ws_factory(H.W.vt, H.W.type, &H.W.e[H.W.vt][H.W.type]);
        H.W.has[H.W.vt][H.W.type] = H.W.bad[H.W.vt][H.W.type] = 0;
        H.W.drop[H.W.vt][H.W.type] = 1;
        break;
    case HX_W_RESETVT: {
        int k;
        const int kept = ws_vt_kept(H.W.vt);
        for (k = 0; k < 3; k++) {
            hg_ws_factory(H.W.vt, k, &H.W.e[H.W.vt][k]);
            H.W.has[H.W.vt][k] = H.W.bad[H.W.vt][k] = 0;
            H.W.drop[H.W.vt][k] = 1;
        }
        _snprintf_s(t, sizeof t, _TRUNCATE, LT(H.W.pmode ? "gui.hg_pe_reset_vt_done" : kept ? "gui.hg_w_removed_vt" : "gui.hg_w_reset_vt_done"),
                    lcs_vt_name(H.W.vt));
        hg_status(t, 1);
        break;
    }
    case HX_W_MODE: H.W.whole = arg == 1; break; /* W922: Only my changes / Whole configuration */
    case HX_W_USE: /* Vergleich: einen Typ uebernehmen (nur gueltig) */
        if (arg >= 0 && arg < 3 && H.W.cmp && H.W.cok[H.W.vt][arg] && hg_ws_check(&H.W.ce[H.W.vt][arg], NULL) == HG_WS_OK) {
            H.W.e[H.W.vt][arg] = H.W.ce[H.W.vt][arg];
            H.W.has[H.W.vt][arg] = 1;
            H.W.bad[H.W.vt][arg] = H.W.drop[H.W.vt][arg] = 0;
            H.W.type = arg;
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_w_used"), 'A' + arg, H.W.cmp_name);
            hg_status(t, 1);
        }
        break;
    case HX_W_SAVE: ws_overwrite(); break; /* W922: eigenen Eintrag ueberschreiben */
    case HX_W_SAVENEW: case HX_W_SAVEAPPLY: {
        static lwj_doc_t d;
        int bv = 0, bt = 0;
        char nm[120];
        if (ws_doc(&d, &bv, &bt) != 0) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_w_notsaved"), lcs_vt_name(bv), 'A' + bt);
            hg_status(t, 2);
            break;
        }
        if (!d.n) {
            hg_status(LT("gui.hg_w_save_empty"), 3);
            break;
        }
        if (id == HX_W_SAVEAPPLY && ws_own_item() >= 0) { /* W922: eigener Eintrag: ueberschreiben, dann anwenden */
            const int k = ws_overwrite();
            if (k >= 0) {
                H.vt = H.W.vt;
                ap_open_coll(k, HG_K_WS, -1);
                H.ap.wsscope = 1; /* alle VTs des Eintrags (W927: ohne "Only <VT>", Matrix waehlbar) */
                H.dlg_want = H.dlg_used = 0;
            }
            break;
        }
        new_name(H.W.name, H.W.sref, nm, sizeof nm);
        dt_open(DT_WSHOP, HG_K_WS, nm, "", 0, H.W.vt, 0, -1);
        H.dt.apply_after = id == HX_W_SAVEAPPLY;
        break;
    }
    case HX_W_NAME: break; /* natives EDIT liegt darueber */
    case HX_W_FIRST: H.ws_first = !H.ws_first; H.so[SR_WVT] = 0; break;
    default:
        return 0;
    }
    return 1;
}

/* hg_click: Collection und Share. 1 = Klick gehoert hierher. */
static int hg_click_coll(int id, int arg)
{
    char t[600];
    switch (id) {
    case HX_C_EDIT:
        if (arg >= 0 && arg < H.ni && !strcmp(H.P.sref, H.it[arg].ref) && paint_dirty()) { /* N2: schon offen -> weiter */
            H.tab = TAB_PAINT;
            break;
        }
        if (!leave_check(1, LV_CLICK, id, arg)) break;
        if (paint_from_item(arg)) {
            H.P.part = 0;
            paint_name_to_edit();
            H.tab = TAB_PAINT;
        }
        break;
    case HX_C_WEDIT: { /* Sammlung -> Weapon shop (Kopie bei Mod/mitgeliefert/importiert) */
        int vt;
        if (arg >= 0 && arg < H.ni && !strcmp(H.W.sref, H.it[arg].ref) && ws_dirty()) { /* N2: schon offen -> weiter */
            H.tab = TAB_WEAPON;
            break;
        }
        if (!leave_check(0, LV_CLICK, id, arg)) break;
        ws_start(100 + arg);
        for (vt = 0; vt < 32; vt++) /* erster VT mit Saetzen aus dem Eintrag */
            if (H.W.bsrc[vt][0] || H.W.bsrc[vt][1] || H.W.bsrc[vt][2]) {
                H.W.vt = vt;
                break;
            }
        H.W.type = 0;
        H.tab = TAB_WEAPON;
        break;
    }
    case HX_C_KIND: H.kind = arg; H.so[SR_COLL] = 0; break;
    case HX_C_ORIGIN: H.origin = arg; H.so[SR_COLL] = 0; break;
    case HX_C_ITEM: strcpy_s(H.selref, sizeof H.selref, H.it[arg].ref); H.so[SR_CDET] = H.so[SR_VTL] = 0; break;
    case HX_C_CEDIT: /* W922: "Edit" auf der Karte eines eigenen Eintrags */
        strcpy_s(H.selref, sizeof H.selref, H.it[arg].ref);
        hg_click(H.it[arg].kind == HG_K_WS ? HX_C_WEDIT : HX_C_EDIT, arg);
        break;
    case HX_C_SEL: /* W922 N2; W930: Mitgeliefertes nicht anhakbar */
        if (arg >= 0 && arg < H.ni && hg_coll_removable(&H.it[arg])) csel_toggle(H.it[arg].ref);
        break;
    case HX_C_RMSEL: csel_remove(); break;
    case HX_C_SELCLR: H.ncsel = 0; break;
    case HX_C_IMPORT: import_file(); break;
    case HX_C_CLEAR:
        H.q[0] = 0;
        if (H.ed_q) SetWindowTextW(H.ed_q, L"");
        break;
    case HX_C_APPLY: if (H.pilot < 0 && H.ctx.np) H.pilot = 0; ap_open_coll(arg, 0, -1); break; /* W927: ohne VT-Kontext */
    case HX_C_APPLYVT: {
        const int sel = item_find(H.selref);
        if (sel < 0) break;
        if (H.pilot < 0 && H.ctx.np) H.pilot = 0;
        H.vt = arg;
        ap_open(sel, 0, 0, -1);
        H.ap.wsscope = 0;
        break;
    }
    case HX_C_RENAME: {
        const hg_item_t *it = &H.it[arg];
        int pat = it->kind == HG_K_COL ? (it->ns == 1 ? 0 : -1) : -1, vt = it->prev_vt;
        if (it->kind == HG_K_COL && it->lkind == LML_K_COLORS) {
            static lcs_doc_t cd;
            if (hg_coll_load_cs(H.root, it, &cd) == 0 && cd.ns == 1) pat = cd.s[0].pattern;
        }
        dt_open(DT_RENAME, it->kind, it->e.name, it->e.desc, pat < 0 ? 0 : pat, vt, 0, arg);
        if (it->kind == HG_K_COL && it->ns != 1) H.dt.kind = HG_K_LIV; /* mehrere Schemata: nur Name/Beschreibung + VT nicht */
        break;
    }
    case HX_C_VIEWGB:
        if (H.it[arg].e.mod_id > 0) {
            char u[200];
            lgb_mod_url(H.it[arg].e.mod_id, u, sizeof u);
            gbc_open_url(u);
        }
        break;
    case HX_C_SHOWLIB:
        mods_open(1, H.it[arg].kind == HG_K_WS ? LGB_KIND_LOADOUT : LGB_KIND_COLORS); /* 2c: Segment Color patterns */
        hg_status(LT("gui.hg_showlib_done"), 1);
        break;
    case HX_C_REMOVE: {
        const hg_item_t *it = &H.it[arg];
        if (!hg_coll_removable(it)) { /* W930 (#272): Mitgeliefertes bleibt (kein Knopf; Schutz fuer jeden anderen Weg) */
            hg_status(LT("gui.bundled_always"), 0);
            break;
        }
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.hg_remove_q"), it->e.name);
        if (!hg_confirm(t, LT("gui.hg_remove"))) break;
        if (hg_coll_remove(H.root, it) == 0) {
            hg_status(LT("gui.hg_removed"), 1);
            H.selref[0] = 0;
        } else {
            hg_status(LT("gui.hg_details_fail"), 2);
        }
        hg_reload(1);
        break;
    }
    case HX_S_PACK: share_upload(); break;
    case HX_S_EXPORT: share_export(); break;
    case HX_S_ITEM: sh_toggle(H.it[arg].ref, !sh_has(H.it[arg].ref)); break;
    case HX_S_IMPORT: import_file(); break;
    case HX_S_NAME: break; /* Textfeld (natives EDIT liegt darueber) */
    case HX_C_PACK:
        sh_toggle(H.it[arg].ref, 1);
        H.tab = TAB_SHARE;
        break;
    default:
        return 0;
    }
    return 1;
}

/* hg_click: Dialoge (Apply, Reset, Details/Export, Ungespeichert, Auswahlliste). 1 = Klick gehoert hierher. */
static int hg_click_dlg(int id, int arg)
{
    switch (id) {
    case HX_EX_VT: if (arg >= 0 && arg < 32) H.dt.vts ^= 1u << arg; break;
    case HX_EX_ALL: {
        int vts[32], i;
        const int nv = H.dt.shop ? vt_list(vts) : ws_vts(vts);
        for (i = 0; i < nv; i++) H.dt.vts |= 1u << vts[i];
        break;
    }
    case HX_EX_NONE: H.dt.vts = 0; break;
    case HX_EX_TYPE: if (arg >= 0 && arg < 3) H.dt.types ^= 1 << arg; break;
    case HX_DT_AS: /* W922: Save as new... im Paint shop - Livery (0) oder Farbschema (1); W925 auch im Export */
        if (H.dt.mode == DT_PEXPORT) H.dt.kind = arg ? HG_K_COL : HG_K_LIV;
        else if (H.dt.mode == DT_PAINT_LIV || H.dt.mode == DT_PAINT_COL) {
            H.dt.mode = arg ? DT_PAINT_COL : DT_PAINT_LIV;
            H.dt.kind = arg ? HG_K_COL : HG_K_LIV;
        }
        break;
    case HX_AP_PALL: { /* W922: alle Piloten an bzw. (alle schon an) aus */
        int i, all = 1;
        for (i = 0; i < H.ctx.np; i++)
            if (H.ctx.p[i].d && !H.ap.pil[i]) all = 0;
        for (i = 0; i < H.ctx.np; i++) H.ap.pil[i] = H.ctx.p[i].d && !all;
        break;
    }
    /* Dialoge */
    case HX_D_CANCEL: H.dlg = DLG_NONE; H.lv.on = 0; break; /* N2: aufgeschobene Aktion verworfen */
    case HX_LV_DISCARD: leave_discard(); break;
    case HX_D_BACK: H.ap.step = 1; H.so[SR_DLG] = 0; break;
    case HX_D_OK:
        if (H.dlg == DLG_HELP) H.dlg = DLG_NONE;
        else if (H.dlg == DLG_APPLY && H.ap.step == 1) {
            ap_shown_vt();
            H.ap.step = 2, H.so[SR_DLG] = 0;
        }
        else if (H.dlg == DLG_APPLY) ap_apply();
        else if (H.dlg == DLG_RESET) rs_do();
        else if (H.dlg == DLG_DETAILS) dt_save();
        else if (H.dlg == DLG_PICK) pick_use();
        else if (H.dlg == DLG_LEAVE) leave_save();
        break;
    case HX_AP_PILOT: H.ap.pil[arg] = !H.ap.pil[arg]; break;
    case HX_AP_NEWP: H.ap.newp = !H.ap.newp; break;
    case HX_AP_VTMODE:
        if (arg == 3 && H.ap.vtmode != 3) H.so[SR_PICK] = 0;
        H.ap.vtmode = arg;
        break;
    case HX_AP_VTPICK: H.ap.pick ^= 1u << arg; break;
    case HX_AP_VTALL: {
        int vts[32], nv = vt_list(vts), i;
        for (i = 0; i < nv; i++) H.ap.pick |= 1u << vts[i];
        break;
    }
    case HX_AP_VTNONE: H.ap.pick = 0; break;
    case HX_AP_WSSCOPE:
        if (arg == 2 && H.ap.wsscope != 2) H.so[SR_PICK] = 0;
        H.ap.wsscope = arg;
        break;
    case HX_AP_MCELL: ap_mset(arg / 4, arg % 4, !ap_mon(arg / 4, arg % 4)); break; /* W927 Matrix */
    case HX_AP_MROW:
    case HX_AP_MCOL: { /* ganze Zeile / Spalte: alle an, wenn nicht schon alle an sind, sonst aus */
        int vts[32], nv = ap_mrows(vts), i, c, all = 1;
        for (i = 0; i < nv; i++)
            for (c = 0; c < ap_mcols(); c++)
                if ((id == HX_AP_MROW ? vts[i] == arg : c == arg) && ap_mhas(vts[i], c) && !ap_mon(vts[i], c)) all = 0;
        for (i = 0; i < nv; i++)
            for (c = 0; c < ap_mcols(); c++)
                if (id == HX_AP_MROW ? vts[i] == arg : c == arg) ap_mset(vts[i], c, !all);
        break;
    }
    case HX_AP_MALL:
    case HX_AP_MNONE:
    case HX_AP_MCHG: { /* Changed only: genau die Zellen, die bei den angehakten Piloten etwas aendern */
        int vts[32], nv = ap_mrows(vts), i, c;
        for (i = 0; i < nv; i++)
            for (c = 0; c < ap_mcols(); c++)
                ap_mset(vts[i], c, id == HX_AP_MALL || (id == HX_AP_MCHG && ap_mstate(vts[i], c) != AP_ST_SAME));
        break;
    }
    case HX_AP_OVW: H.ap.ovw = !H.ap.ovw; break;
    case HX_RS_WS: H.rs.ws = !H.rs.ws; break;
    case HX_RS_PAT: H.rs.p[arg] = !H.rs.p[arg]; break;
    case HX_RS_WHERE: H.rs.all = arg; break;
    case HX_DD_ITEM: dd_pick(arg); break;
    case HX_DD_CLOSE: H.dd_open = 0; break;
    default:
        return 0;
    }
    return 1;
}

/* Klick auf ein Hangar-Element (W939 V4: je Reiter in hg_click_*). */
static void hg_click(int id, int arg)
{
    if (ins_click(id, arg)) return; /* W928: Seite Insignia und ihre Dialoge */
    if (hg_click_main(id, arg) || hg_click_pilots(id, arg) || hg_click_paint(id, arg) || hg_click_weapon(id, arg) ||
        hg_click_coll(id, arg))
        return;
    hg_click_dlg(id, arg);
}

/* Treffer mit Rechteck (fuer Auswahllisten) */
static void hg_click_hit(int i)
{
    const hhit_t *h = &H.hit[i];
    if (!h->en) return;
    if (h->id == HX_AP_ITEM || h->id == HX_AP_ENTRY || h->id == HX_AP_PAT || h->id == HX_DT_PAT || h->id == HX_DT_VT ||
        h->id == HX_AP_WSFROM || h->id == HX_C_ORIGIN_DD || h->id == HX_P_START || h->id == HX_P_VT || h->id == HX_P_COPYTO ||
        h->id == HX_W_SLOT || h->id == HX_W_START || h->id == HX_W_CMP || h->id == HX_C_SORT ||
        h->id == HX_W_PILOT || h->id == HX_P_PILOT || /* 17.12.: Pilot-Auswahl "Edit pilot" (W925) fehlte - Liste ging nicht auf */
        h->id == HX_I_RGB || h->id == HX_I_IMPSL || h->id == HX_I_COPY || h->id == HX_I_SWAP || h->id == HX_I_SAVEAS ||
        h->id == HX_II_SLOT) { /* W928 */
        if (H.dlg == DLG_DETAILS) dt_read_edits();
        dd_open(h->id, h->arg, h->r);
        return;
    }
    if (h->id == HX_TIP || h->id == HX_BLOCK || h->id == HX_SCROLLBAR) return;
    if (H.dlg == DLG_DETAILS && h->id != HX_D_OK) dt_read_edits();
    {
        const int d0 = H.dlg;
        hg_click(h->id, h->arg);
        if (H.dlg != d0) H.dlg_want = H.dlg_used = 0; /* neuer Dialog: Hoehe neu messen */
    }
}

/* ------------------------------------------------------------------ Fenster */
#define HG_CLASS L"SteelboundHangar"
#define HG_TIMER 1
#define ID_HG_Q 101
#define ID_HG_NAME 102
#define ID_HG_DESC 103
#define ID_HG_PNAME 104 /* W897 2b: Name im Paint shop */
#define ID_HG_HEX 105   /* W897 2b: Hex-Wert in der Farbwahl */
#define ID_HG_SNAME 106 /* W897 2c: Share packs Name / Autor / Beschreibung */
#define ID_HG_SAUTH 107
#define ID_HG_SDESC 108
#define ID_HG_WNAME 109 /* W897 2d: Name im Weapon shop */
#define ID_HG_INAME 110 /* W928: Insignien-Pack Name / Autor / Beschreibung */
#define ID_HG_IAUTH 111
#define ID_HG_IDESC 112
static HBRUSH s_br_input;

static void hg_invalidate(void)
{
    if (H.w) InvalidateRect(H.w, NULL, FALSE);
}

static int scroll_region_at(int x, int y)
{
    int k;
    const int order[SR_N] = { SR_DD, SR_PICK, SR_DLG, SR_VTT, SR_DET, SR_PLIST, SR_COLL, SR_VTL, SR_CDET, SR_PTAB, SR_SHARE, SR_SHLIST,
                              SR_WVT, SR_WCMP, SR_WMID, SR_ISLOTS, SR_ITOOLS };
    for (k = 0; k < SR_N; k++) {
        const int s = order[k];
        const RECT *r = &H.sr[s];
        if (s == SR_DD && !H.dd_open) continue;
        if ((s == SR_DLG || s == SR_PICK) && H.dlg == DLG_NONE) continue;
        if (H.dlg != DLG_NONE && s != SR_DLG && s != SR_PICK && s != SR_DD) continue;
        if (x >= r->left && x < r->right && y >= r->top && y < r->bottom && H.sh[s] > r->bottom - r->top) return s;
    }
    return -1;
}

static LRESULT CALLBACK hg_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT rc;
        GetClientRect(w, &rc);
        H.cw = rc.right;
        H.ch = rc.bottom;
        hg_render();
        if (H.cv.dc) BitBlt(dc, 0, 0, H.cw, H.ch, H.cv.dc, 0, 0, SRCCOPY);
        EndPaint(w, &ps);
        edits_sync();
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        hg_invalidate();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mi = (MINMAXINFO *)lp;
        mi->ptMinTrackSize.x = S(1000);
        mi->ptMinTrackSize.y = S(640);
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)lp;
        H.dpi = HIWORD(wp);
        fonts_make_h();
        SetWindowPos(w, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        hg_invalidate();
        return 0;
    }
    case WM_MOUSEMOVE: {
        int i;
        H.mx = (short)LOWORD(lp);
        H.my = (short)HIWORD(lp);
        if (!H.mouse_in) {
            TRACKMOUSEEVENT te = { sizeof te, TME_LEAVE, w, 0 };
            TrackMouseEvent(&te);
            H.mouse_in = 1;
        }
        if (H.sl_drag >= 0 && (wp & MK_LBUTTON)) {
            hangar_slider_at(H.mx);
            hg_invalidate();
            return 0;
        }
        if (ins_mouse(WM_MOUSEMOVE, H.mx, H.my)) { /* W928: Strich auf der Zeichenflaeche */
            hg_invalidate();
            return 0;
        }
        if (H.sr_drag >= 0 && (wp & MK_LBUTTON)) {
            const RECT *r = &H.sr[H.sr_drag];
            const int vh = r->bottom - r->top, ch = H.sh[H.sr_drag];
            if (vh > 0 && ch > vh) H.so[H.sr_drag] = H.sr_drag_so + (int)((long long)(H.my - H.sr_drag_y0) * ch / vh);
            hg_invalidate();
            return 0;
        }
        i = hit_at(H.mx, H.my);
        if (i != H.hot_i) {
            H.hot_i = i;
            hg_invalidate();
        } else if (i >= 0 && H.hit[i].tip) {
            hg_invalidate(); /* Tooltip folgt der Maus */
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        H.mouse_in = 0;
        H.hot_i = -1;
        hg_invalidate();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            const int i = H.hot_i;
            SetCursor(LoadCursor(NULL, i >= 0 && i < H.nhit && H.hit[i].en && H.hit[i].id != HX_BLOCK && H.hit[i].id != HX_TIP &&
                                               H.hit[i].id != HX_DD_CLOSE ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN: {
        const int i = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        H.press_i = i;
        if (i >= 0 && H.hit[i].id == HX_SCROLLBAR) {
            H.sr_drag = H.hit[i].arg;
            H.sr_drag_y0 = (short)HIWORD(lp);
            H.sr_drag_so = H.so[H.sr_drag];
            SetCapture(w);
        } else if (i >= 0 && H.hit[i].id == HX_P_SLIDER && H.hit[i].en) { /* 2b: Regler ziehen */
            H.sl_drag = H.hit[i].arg;
            H.sl_r = H.hit[i].r;
            hangar_slider_at((short)LOWORD(lp));
            SetCapture(w);
            hg_invalidate();
        } else if (i >= 0 && H.hit[i].id == HX_I_CANVAS && H.hit[i].en && ins_mouse(WM_LBUTTONDOWN, (short)LOWORD(lp), (short)HIWORD(lp))) {
            H.press_i = -1; /* W928: Zeichnen (links = Farbe) */
            SetCapture(w);
            hg_invalidate();
        }
        return 0;
    }
    case WM_RBUTTONDOWN: { /* W928: rechte Taste auf der Zeichenflaeche = Grund */
        const int i = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        if (i >= 0 && H.hit[i].id == HX_I_CANVAS && H.hit[i].en && H.dlg == DLG_NONE && !H.dd_open &&
            ins_mouse(WM_RBUTTONDOWN, (short)LOWORD(lp), (short)HIWORD(lp))) {
            SetCapture(w);
            hg_invalidate();
        }
        return 0;
    }
    case WM_RBUTTONUP:
        if (ins_mouse(WM_RBUTTONUP, (short)LOWORD(lp), (short)HIWORD(lp))) {
            ReleaseCapture();
            hg_invalidate();
        }
        return 0;
    case WM_CAPTURECHANGED:
        if ((HWND)lp != w && (ins_mouse(WM_LBUTTONUP, 0, 0) || ins_mouse(WM_RBUTTONUP, 0, 0))) hg_invalidate();
        break;
    case WM_LBUTTONUP: {
        const int i = hit_at((short)LOWORD(lp), (short)HIWORD(lp));
        if (H.sr_drag >= 0) {
            H.sr_drag = -1;
            ReleaseCapture();
            return 0;
        }
        if (H.sl_drag >= 0) {
            H.sl_drag = -1;
            ReleaseCapture();
            H.press_i = -1;
            return 0;
        }
        if (ins_mouse(WM_LBUTTONUP, (short)LOWORD(lp), (short)HIWORD(lp))) { /* W928 */
            ReleaseCapture();
            H.press_i = -1;
            hg_invalidate();
            return 0;
        }
        if (i >= 0 && i == H.press_i) {
            hg_click_hit(i);
            H.hot_i = -1;
            hg_invalidate();
        }
        H.press_i = -1;
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT pt = { (short)LOWORD(lp), (short)HIWORD(lp) };
        int s;
        ScreenToClient(w, &pt);
        s = scroll_region_at(pt.x, pt.y);
        if (s >= 0) {
            H.so[s] -= (short)HIWORD(wp) * S(60) / WHEEL_DELTA;
            if (H.so[s] < 0) H.so[s] = 0;
            hg_invalidate();
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            if (H.dd_open) H.dd_open = 0;
            else if (H.dlg != DLG_NONE) H.dlg = DLG_NONE, H.lv.on = 0;
            hg_invalidate();
            return 0;
        }
        break;
    case WM_COMMAND:
        if (!lp && LOWORD(wp) >= IDI_NOTE && LOWORD(wp) < IDI_ACOL0 + 8) { /* W928/W575: Tastenkuerzel der Seite Insignia */
            ins_cmd(LOWORD(wp));
            hg_invalidate();
            return 0;
        }
        if ((LOWORD(wp) == ID_HG_INAME || LOWORD(wp) == ID_HG_IAUTH || LOWORD(wp) == ID_HG_IDESC) && HIWORD(wp) == EN_CHANGE &&
            !H.in_edit_sync) { /* W928: Pack-Export */
            ins_edits_read();
            hg_invalidate();
            return 0;
        }
        if (LOWORD(wp) == ID_HG_Q && HIWORD(wp) == EN_CHANGE && !H.in_edit_sync) {
            wchar_t q[130];
            GetWindowTextW(H.ed_q, q, 130);
            w_to_u8(q, H.q, (int)sizeof H.q);
            H.so[SR_COLL] = 0;
            hg_invalidate();
        } else if ((LOWORD(wp) == ID_HG_NAME || LOWORD(wp) == ID_HG_DESC) && HIWORD(wp) == EN_CHANGE && !H.in_edit_sync) {
            dt_read_edits();
            hg_invalidate();
        } else if ((LOWORD(wp) == ID_HG_SNAME || LOWORD(wp) == ID_HG_SAUTH || LOWORD(wp) == ID_HG_SDESC) && HIWORD(wp) == EN_CHANGE &&
                   !H.in_edit_sync) {
            wchar_t q[1000];
            GetWindowTextW((HWND)lp, q, 1000);
            w_to_u8(q, LOWORD(wp) == ID_HG_SNAME ? H.sh_name : LOWORD(wp) == ID_HG_SAUTH ? H.sh_author : H.sh_desc,
                    LOWORD(wp) == ID_HG_SDESC ? (int)sizeof H.sh_desc : 96);
            hg_invalidate();
        } else if (LOWORD(wp) == ID_HG_WNAME && HIWORD(wp) == EN_CHANGE && !H.in_edit_sync) {
            wchar_t q[100];
            GetWindowTextW(H.ed_wname, q, 100);
            w_to_u8(q, H.W.name, (int)sizeof H.W.name);
            hg_invalidate();
        } else if (LOWORD(wp) == ID_HG_PNAME && HIWORD(wp) == EN_CHANGE && !H.in_edit_sync) {
            wchar_t q[100];
            GetWindowTextW(H.ed_pname, q, 100);
            w_to_u8(q, H.P.name, (int)sizeof H.P.name);
        } else if (LOWORD(wp) == ID_HG_HEX && HIWORD(wp) == EN_CHANGE && !H.in_edit_sync) {
            wchar_t q[20];
            char a[20];
            unsigned v;
            GetWindowTextW(H.ed_hex, q, 20);
            w_to_u8(q, a, (int)sizeof a);
            if (strlen(a + (a[0] == '#')) == 6 && sscanf_s(a + (a[0] == '#'), "%6x", &v) == 1) {
                const uint8_t c[3] = { (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
                memcpy(H.PK.want, c, 3);
                hg_nearest(H.PK.want, &H.PK.res);
                hg_invalidate();
            }
        }
        return 0;
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wp;
        if (!s_br_input) s_br_input = CreateSolidBrush(HC_INPUT);
        SetTextColor(dc, HC_TEXT);
        SetBkColor(dc, HC_INPUT);
        return (LRESULT)s_br_input;
    }
    case WM_TIMER:
        if (wp == HG_TIMER) {
            const int ro = hg_running();
            if (ro != H.ro) {
                H.ro = ro;
                if (!ro) hg_reload(0); /* nach dem Spiel: Pilotdateien neu lesen */
                hg_invalidate();
            }
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE && H.dlg == DLG_NONE) {
            ins_on_activate(); /* W928: Plaetze neu lesen (das Spiel kann sie geaendert haben) */
            hg_reload(1);
            hg_invalidate();
        }
        break;
    case WM_CLOSE:
        if (!leave_close_ok()) { /* W922 N2: ungespeicherte Aenderungen -> Rueckfrage im Fenster */
            hg_invalidate();
            return 0;
        }
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        KillTimer(w, HG_TIMER);
        H.w = NULL;
        H.ed_q = H.ed_name = H.ed_desc = H.ed_pname = H.ed_hex = H.ed_sname = H.ed_sauth = H.ed_sdesc = H.ed_wname = NULL;
        H.ed_iname = H.ed_iauth = H.ed_idesc = NULL;
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

static void state_reset(void)
{
    ins_state_reset(); /* W928 */
    free(H.ap.wd);
    free(H.ap.cd);
    if (H.ctx_ok) hg_ctx_free(&H.ctx);
    cv_free(&H.cv);
    fonts_free_h();
    free(H.it);
    {
        hg_pick_t keep = H.PK; /* zuletzt benutzte Farben bleiben fuer die Launcher-Sitzung */
        memset(&H, 0, sizeof H);
        memcpy(H.PK.recent, keep.recent, sizeof keep.recent);
        memcpy(H.PK.recent_l, keep.recent_l, sizeof keep.recent_l);
        memcpy(H.PK.recent_menu, keep.recent_menu, sizeof keep.recent_menu);
        H.PK.nrecent = keep.nrecent;
    }
    H.pilot = 0;
    H.vt = 0;
    H.el = -1;
    H.hot_i = H.press_i = -1;
    H.sr_drag = -1;
    H.sl_drag = -1;
}

/* Daten fuer ein neues Oeffnen (Fenster oder Bild) */
static void hg_prepare(int tab, const char *ref)
{
    state_reset();
    H.tab = tab;
    rom_load();
    hg_reload(1);
    if (ref && ref[0]) strcpy_s(H.selref, sizeof H.selref, ref);
    paint_open_factory(0); /* Paint shop: Werksfarben von Vitzh, bis etwas anderes geoeffnet wird */
    ws_open_default();     /* 2d: Weapon shop: Werks-Ausruestung */
    strcpy_s(H.sh_name, sizeof H.sh_name, LT("gui.hg_sh_name_def")); /* Share packs */
    if (H.tag[0] && strcmp(H.tag, "-") && lwj_head_ok(LWJ_F_AUTHOR, H.tag)) strcpy_s(H.sh_author, sizeof H.sh_author, H.tag);
}

/* test = 1: Selbsttest - Fenster ausserhalb des Bildschirms, ohne Aktivieren (nie im Vordergrund) */
static void hg_open(int tab, const char *ref, int test)
{
    static int reg;
    RECT wa, rc;
    HMONITOR mon;
    MONITORINFO mi;
    int w, h, minw, minh, x, y;
    UINT dpi = 96;
    wchar_t title[120];
    if (H.w) { /* schon offen: nur Seite/Eintrag wechseln (kein Vordergrund-Zwang) */
        H.tab = tab;
        if (ref && ref[0]) strcpy_s(H.selref, sizeof H.selref, ref);
        hg_reload(1);
        ShowWindow(H.w, SW_SHOWNORMAL);
        hg_invalidate();
        return;
    }
    hg_prepare(tab, ref);
    if (!reg) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.lpfnWndProc = hg_proc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = HG_CLASS;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1));
        RegisterClassW(&wc);
        reg = 1;
    }
    mon = MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST);
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(mon, &mi);
    wa = mi.rcWork;
    {
        HDC dc = GetDC(NULL);
        dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(NULL, dc);
        if (g_hwnd) {
            typedef UINT(WINAPI * gdfw_t)(HWND);
            gdfw_t f = (gdfw_t)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
            if (f) dpi = f(g_hwnd);
        }
    }
    H.dpi = (int)dpi;
    minw = min((int)(wa.right - wa.left), MulDiv(1280, dpi, 96));
    minh = min((int)(wa.bottom - wa.top), MulDiv(800, dpi, 96));
    w = max(minw, (wa.right - wa.left) * 9 / 10);
    h = max(minh, (wa.bottom - wa.top) * 9 / 10);
    u8_to_w(LT("gui.hg_wtitle"), title, 120);
    x = wa.left + ((wa.right - wa.left) - w) / 2;
    y = wa.top + ((wa.bottom - wa.top) - h) / 2;
    if (test) offscreen_pos(&x, &y);
    H.w = CreateWindowExW(test ? (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW) : 0, HG_CLASS, title, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                          x, y, w, h, g_hwnd, NULL, GetModuleHandleW(NULL), NULL);
    if (!H.w) return;
    if (test && !is_offscreen(H.w)) { /* nie auf dem Bildschirm testen */
        DestroyWindow(H.w);
        return;
    }
    {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(H.w, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    }
    {
        typedef UINT(WINAPI * gdfw_t)(HWND);
        gdfw_t f = (gdfw_t)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
        if (f) H.dpi = (int)f(H.w);
    }
    fonts_make_h();
    H.ed_q = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, H.w, (HMENU)(INT_PTR)ID_HG_Q, NULL, NULL);
    H.ed_name = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, H.w, (HMENU)(INT_PTR)ID_HG_NAME, NULL, NULL);
    H.ed_desc = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, 0, 0, 10, 10, H.w,
                                (HMENU)(INT_PTR)ID_HG_DESC, NULL, NULL);
    SendMessageW(H.ed_q, EM_LIMITTEXT, 100, 0);
    SendMessageW(H.ed_name, EM_LIMITTEXT, 80, 0);
    SendMessageW(H.ed_desc, EM_LIMITTEXT, LML_DESC, 0);
    H.ed_pname = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, H.w, (HMENU)(INT_PTR)ID_HG_PNAME,
                                 NULL, NULL);
    H.ed_hex = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, H.w, (HMENU)(INT_PTR)ID_HG_HEX, NULL,
                               NULL);
    SendMessageW(H.ed_pname, EM_LIMITTEXT, 80, 0);
    SendMessageW(H.ed_hex, EM_LIMITTEXT, 7, 0);
    paint_name_to_edit();
    H.ed_sname = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, H.w, (HMENU)(INT_PTR)ID_HG_SNAME,
                                 NULL, NULL);
    H.ed_sauth = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, H.w, (HMENU)(INT_PTR)ID_HG_SAUTH,
                                 NULL, NULL);
    H.ed_sdesc = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, H.w, (HMENU)(INT_PTR)ID_HG_SDESC,
                                 NULL, NULL);
    SendMessageW(H.ed_sname, EM_LIMITTEXT, 80, 0);
    SendMessageW(H.ed_sauth, EM_LIMITTEXT, 80, 0);
    SendMessageW(H.ed_sdesc, EM_LIMITTEXT, 900, 0);
    share_to_edits();
    H.ed_wname = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, H.w, (HMENU)(INT_PTR)ID_HG_WNAME,
                                 NULL, NULL);
    SendMessageW(H.ed_wname, EM_LIMITTEXT, 80, 0);
    H.ed_iname = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, H.w, (HMENU)(INT_PTR)ID_HG_INAME,
                                 NULL, NULL);
    H.ed_iauth = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, H.w, (HMENU)(INT_PTR)ID_HG_IAUTH,
                                 NULL, NULL);
    H.ed_idesc = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, 0, 0, 10, 10, H.w,
                                 (HMENU)(INT_PTR)ID_HG_IDESC, NULL, NULL);
    SendMessageW(H.ed_iname, EM_LIMITTEXT, 80, 0);
    SendMessageW(H.ed_iauth, EM_LIMITTEXT, 80, 0);
    SendMessageW(H.ed_idesc, EM_LIMITTEXT, 900, 0);
    {
        wchar_t w[200];
        H.in_edit_sync = 1;
        u8_to_w(H.W.name, w, 200);
        SetWindowTextW(H.ed_wname, w);
        H.in_edit_sync = 0;
    }
    {
        wchar_t cue[100];
        u8_to_w(LT("gui.hg_search"), cue, 100);
        SendMessageW(H.ed_q, EM_SETCUEBANNER, TRUE, (LPARAM)cue);
    }
    H.fdpi = 0;
    fonts_make_h();
    GetClientRect(H.w, &rc);
    H.cw = rc.right;
    H.ch = rc.bottom;
    SetTimer(H.w, HG_TIMER, 1000, NULL);
    ShowWindow(H.w, test ? SW_SHOWNOACTIVATE : SW_SHOWNORMAL);
    UpdateWindow(H.w);
}

void hangar_open(int tab, const char *ref)
{
    hg_open(tab, ref, gui_offscreen()); /* Selbsttest/Bilder: ausserhalb des Bildschirms, nie aktiv */
}


int hangar_is_open(void)
{
    return H.w != NULL;
}


/* W896 QUESTIONS: Antwort "Yes" auf die Frage nach den Community-Standardbewaffnungen - derselbe Weg wie im Hangar:
 *  1. neue Piloten: Eintrag "Included with Steelbound" (Waffensaetze) fuer "New pilots", alle Saetze (= Community-
 *     Standard, wie die Zeile New pilots) - eigener Schritt mit Sicherung + Undo (hg_commit);
 *  2. vorhandene Piloten: Apply-Dialog desselben Eintrags mit allen Piloten und allen Saetzen (Vorschau, Sicherung,
 *     Undo); Abbrechen dort = nur neue Piloten.
 * Rueckgabe -1 = nicht moeglich (kein Eintrag/Spiel laeuft/Schreibfehler), sonst Zahl der vorhandenen Piloten
 * (0 = kein Dialog). Selbsttest/Bilder: Fenster ausserhalb des Bildschirms, nie aktiv (hangar_open). */
int hangar_q_community(void)
{
    int k, i, np = 0;
    hangar_open(HANGAR_TAB_COLL, NULL);
    if (!H.w) return -1;
    for (k = 0; k < H.ni; k++)
        if (H.it[k].src == HG_SRC_INCL && H.it[k].kind == HG_K_WS) break;
    if (k >= H.ni || hg_running()) return -1;
    ap_open(k, 1, HG_K_WS, -1);
    if (H.dlg != DLG_APPLY) return -1;
    H.ap.wsscope = 1; /* alle Saetze */
    ap_apply();       /* nur New pilots (keine Pilotdatei), schliesst den Dialog */
    if (!wpx_comm_in_use()) {
        hg_invalidate();
        return -1;
    }
    for (i = 0; i < H.ctx.np; i++) np += H.ctx.p[i].d != NULL;
    if (np > 0) {
        ap_open_coll(k, HG_K_WS, -1); /* W927: keine VT-Auswahl im Spiel - kein "Only <VT>" */
        H.ap.wsscope = 1;
        H.ap.newp = 0;
        for (i = 0; i < H.ctx.np && i < HG_MAXP; i++) H.ap.pil[i] = H.ctx.p[i].d != NULL;
    }
    hg_invalidate();
    return np;
}

void hangar_close(void)
{
    if (H.w) DestroyWindow(H.w);
    state_reset();
}

/* ------------------------------------------------------------------ Bilder und Selbsttest (ohne Fenster) */
/* Offscreen: Zustand vorbereiten (tab, ref), Groesse w x h bei dpi, rendern; png = Pfad oder NULL */
int hangar_render_off(int tab, const char *ref, int w, int h, int dpi, const char *png)
{
    hg_prepare(tab, ref);
    H.shot = 1;
    H.dpi = dpi;
    H.cw = w;
    H.ch = h;
    hg_render();
    return png ? png_save(H.cv.px, H.cw, H.ch, png) : 0;
}

/* Nach hangar_render_off: Zustand aendern und neu rendern (ohne Neuladen) */
int hangar_rerender(const char *png)
{
    hg_render();
    return png ? png_save(H.cv.px, H.cw, H.ch, png) : 0;
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_gui_hangar_test.inc"
#endif

/* ------------------------------------------------------------------ Neue Piloten: Haken fuer hg_commit */
static void newp_keep_prev(const wchar_t *bk, const hg_tx_t *t)
{
    wchar_t p[900];
    if (t->newp) { /* Waffensaetze: vorherige W892-Vorgabe + Schalter */
        char prev[1200], v[4];
        wpx_key_value(prev, sizeof prev);
        wpx_keep_prev(bk, prev);
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\wpreset_prev.cfg", bk);
        v[0] = g_loc_wpreset ? '1' : '0';
        v[1] = 0;
        lwj_write_atomic(p, v, 1);
    }
    if (t->newp_col) { /* Farben: vorherige Tabelle + Schluessel */
        char on[8], f[1200], cfg[1300];
        wchar_t src[1200];
        static char buf[LCR_MAXE * (LCR_LINE + 2) + 400];
        FILE *fp = NULL;
        size_t n = 0;
        ncol_key("loc_wpreset_colors", on, sizeof on);
        ncol_key("loc_wpreset_colors_file", f, sizeof f);
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\ncol_prev.cfg", bk);
        _snprintf_s(cfg, sizeof cfg, _TRUNCATE, "%c\n%s\n", on[0] == '1' ? '1' : '0', f);
        lwj_write_atomic(p, cfg, strlen(cfg));
        /* R1 KANN 7: genau die Tabelle sichern, die newp_apply schreibt und newp_undo_after zurueckspielt
         * (eine fremde Datei im Schluessel bleibt unberuehrt, nur der Schluessel geht zurueck) */
        ncol_path(src, 1200);
        if (_wfopen_s(&fp, src, L"rb") == 0 && fp) {
            n = fread(buf, 1, sizeof buf, fp);
            fclose(fp);
            _snwprintf_s(p, 900, _TRUNCATE, L"%s\\ncol_prev.txt", bk);
            lwj_write_atomic(p, buf, n);
        }
    }
}

static int newp_apply(const hg_tx_t *t)
{
    int rc = 0;
    if (t->newp) {
        if (t->newp_off) rc |= wpl_set_on(0);
        else if (wpx_activate(t->newp_doc, t->newp_own) != 0 || wpl_set_on(1) != 0) rc = -1;
    }
    if (t->newp_col == 1) {
        wchar_t w[1200];
        char p8[1200], d8[1200];
        ncol_path(w, 1200);
        w_to_u8(w, p8, (int)sizeof p8);
        strcpy_s(d8, sizeof d8, p8);
        if (strrchr(d8, '\\')) *strrchr(d8, '\\') = 0;
        lcfg_mkdir_p(d8);
        if (hg_lcr_save(w, t->ncol, t->nncol, t->ncol_name) != 0 || ncol_set(1, p8) != 0) rc = -1;
    } else if (t->newp_col == 2) {
        char f[1200];
        ncol_key("loc_wpreset_colors_file", f, sizeof f);
        if (ncol_set(0, f) != 0) rc = -1;
    }
    return rc;
}

static void newp_undo_after(const wchar_t *bk)
{
    wchar_t p[900];
    FILE *f = NULL;
    wpx_undo_after(bk); /* ohne active_prev.cfg in der Sicherung: nichts */
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\wpreset_prev.cfg", bk);
    if (_wfopen_s(&f, p, L"rb") == 0 && f) {
        const int c = fgetc(f);
        fclose(f);
        if (c == '0' || c == '1') wpl_set_on(c == '1');
    }
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\ncol_prev.cfg", bk);
    if (_wfopen_s(&f, p, L"rb") == 0 && f) { /* Farben: Tabelle und Schluessel zurueck */
        char cfg[1300];
        const size_t n = fread(cfg, 1, sizeof cfg - 1, f);
        wchar_t tab[1200], prevt[900];
        static char buf[LCR_MAXE * (LCR_LINE + 2) + 400];
        size_t nb = 0;
        FILE *fp = NULL;
        char *nl;
        fclose(f);
        cfg[n] = 0;
        nl = strchr(cfg, '\n');
        if (nl) {
            char *file = nl + 1;
            file[strcspn(file, "\r\n")] = 0;
            ncol_path(tab, 1200);
            _snwprintf_s(prevt, 900, _TRUNCATE, L"%s\\ncol_prev.txt", bk);
            if (_wfopen_s(&fp, prevt, L"rb") == 0 && fp) {
                nb = fread(buf, 1, sizeof buf, fp);
                fclose(fp);
                lwj_write_atomic(tab, buf, nb);
            } else {
                DeleteFileW(tab);
            }
            ncol_set(cfg[0] == '1', file);
        }
    }
}

void hangar_init(void)
{
    hg_newp_fn f;
    f.keep_prev = newp_keep_prev;
    f.apply = newp_apply;
    f.undo_after = newp_undo_after;
    hg_set_newp_fn(&f);
}
