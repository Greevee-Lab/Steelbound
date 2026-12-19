/* launcher_gui_mods.c - W894 MODS Nachtrag 2 (Nutzer 14.12.: "Filter und Suchleiste grafisch angenehmer, ist etwas
 * unruhig", sortierbar): gemeinsame, ruhige Bausteine fuer Mods > Browse und Mods > Library.
 *
 *  - Werkzeugleiste in einem Raster: Titelzeile der Karte mit "Sort" + Auswahl (Browse zusaetzlich Refresh als Symbol),
 *    darunter das Suchfeld ueber die volle Kartenbreite (Lupe links, Platzhalter, "x" rechts), darunter die Segment-Leiste
 *    der Arten (All / Textures / Controls / VT configs; in SB ohne VT). Alle Elemente MODS_BAR_H hoch, linke und rechte
 *    Kante gleich (Karteninnenrand).
 *  - Segmente: ruhig gezeichnet (gewaehlt = heller Grund + Akzentstrich unten, sonst nur gedimmter Text), kein
 *    Akzent-Vollton wie bei Aktionsknoepfen.
 *  - Listenzeilen beider Seiten (mods_paint_row): Bildfeld (Vorschaubild oder ruhiger Platzhalter mit Symbol), Titel,
 *    Unterzeile, Art-Chip, Zaehler (Likes/Aufrufe, nur wenn vorhanden), Status rechtsbuendig in eigener Farbe.
 *  - Laden / leer / Fehler / offline: eine Zeile an der Stelle der Liste (mods_paint_msg), die Leiste springt nicht.
 * Kein Netz in diesem Teil. ASCII-Quelltext. */
#include "launcher_gui_int.h"
#include "launcher_gbanana.h"

/* ------------------------------------------------------------------ Segmente */
int mods_seg_id(int id)
{
    if (id >= ID_GB_SEG0 && id < ID_GB_SEG0 + 4) return id - ID_GB_SEG0;
    if (id >= ID_ML_SEG0 && id < ID_ML_SEG0 + 4) return id - ID_ML_SEG0;
    if (id == ID_GB_SEG4 || id == ID_ML_SEG4) return 4; /* W897 2c: Color patterns */
    if (id == ID_GB_SEG5 || id == ID_ML_SEG5) return 5; /* W928: Insignia */
    return -1;
}

int mods_search_id(int id)
{
    return id == ID_GB_SEARCH || id == ID_ML_SEARCH;
}

/* n_vis Segmente gleich breit ueber die Kartenbreite (Rest der Teilung am letzten), uebrige ausserhalb (unsichtbar
 * ueber die Sichtbarkeitsregeln); Lage logisch, ui_place setzt die Pixel. */
void mods_seg_layout(int first_id, int n_vis)
{
    const int x0 = CX0 + 18, wall = PKL_W - 36, gap = 4;
    int i, x = x0;
    if (n_vis < 1) n_vis = 1;
    for (i = 0; i < MODS_SEG_N; i++) {
        uictl_t *u = ui_find(MODS_SEG_ID(first_id, i));
        int w = (wall - gap * (n_vis - 1)) / n_vis;
        if (!u) continue;
        if (i == n_vis - 1) w = x0 + wall - x;
        if (i >= n_vis) { /* unsichtbar (SB: VT): hinter der Kartenkante, nie ueber einem sichtbaren Segment */
            w = 40;
            x = CX0 + PKL_W + 2;
        }
        if (u->x != x || u->w != w) {
            u->x = x;
            u->w = w;
            ui_place(u);
        }
        x += w + gap;
    }
}

void mods_layout_game(void)
{
    const int n = MODS_SEG_VIS;
    mods_seg_layout(ID_GB_SEG0, n);
    mods_seg_layout(ID_ML_SEG0, n);
}

void mods_paint_seg(canvas_t *c, const uictl_t *u, int w, int h, const wchar_t *txt, int n)
{
    const int on = u->checked, rad = SX(6);
    COLORREF fg = on ? C_TEXT : C_DIM;
    cv_fill(c, 0, 0, w, h, C_INPUT, 255, rad);
    if (on) {
        cv_fill(c, 0, 0, w, h, RGB(255, 255, 255), 20, rad);
        cv_fill(c, SX(10), h - SX(3), w - SX(20), SX(2) < 2 ? 2 : SX(2), C_ACCENT, 255, SX(1));
    } else if (u->hover) {
        cv_fill(c, 0, 0, w, h, RGB(255, 255, 255), 10, rad);
        fg = C_TEXT;
    }
    cv_ring(c, 0, 0, w, h, RGB(255, 255, 255), on ? 30 : 14, rad, 1);
    cv_textw(c, g_f[F_SMALL], txt, n, SX(4), 0, w - SX(8), h - SX(1), fg,
             DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

/* Enter im Suchfeld: Browse sucht (Netz auf Tastendruck), die Library filtert ohnehin beim Tippen */
void gbc_search_submit(void);
void mods_search_enter(int id)
{
    if (id == ID_GB_SEARCH) gbc_search_submit();
}

/* ------------------------------------------------------------------ Zeilen */
static int text_w(canvas_t *c, HFONT f, const char *u8)
{
    wchar_t *wt = u8 && *u8 ? u8_wdup(u8) : NULL;
    SIZE s;
    int r = 0;
    if (!wt) return 0;
    SelectObject(c->dc, f);
    if (GetTextExtentPoint32W(c->dc, wt, (int)wcslen(wt), &s)) r = s.cx;
    free(wt);
    return r;
}

static const COLORREF kKindCol[] = { RGB(92, 132, 196), RGB(196, 150, 72), RGB(120, 168, 110), RGB(168, 116, 170),
                                     RGB(196, 96, 88) /* W928 Insignia */ };
static const char *const kKindTag[] = { "gui.ml_tag_pack", "gui.ml_tag_ctrl", "gui.ml_tag_vt", "gui.ml_tag_col", "gui.ml_tag_ins" };
/* je Art genau ein Eintrag (Farben fehlten bis 16.12. -> leeres Etikett in Browse) */
typedef char kind_tab_check[(sizeof kKindCol / sizeof kKindCol[0] == LGB_KIND_N && sizeof kKindTag / sizeof kKindTag[0] == LGB_KIND_N) ? 1 : -1];

/* Zaehler mit Symbol (Fluent/MDL2: Like E8E1, Ansicht E890; ohne Symbolschrift als Text); Rueckgabe neues x */
static int stat_draw(canvas_t *c, int x, int y, int h, int maxx, wchar_t glyph, const char *word, int v)
{
    char n[48];
    int tw;
    if (v <= 0 || x >= maxx) return x;
    if (g_has_icons) {
        _snprintf_s(n, sizeof n, _TRUNCATE, "%d", v);
        if (x + SX(14) >= maxx) return x;
        cv_textw(c, g_f[F_ICONSM], &glyph, 1, x, y, SX(14), h, C_FAINT, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        x += SX(16);
    } else {
        _snprintf_s(n, sizeof n, _TRUNCATE, LT(word), v);
    }
    tw = text_w(c, g_f[F_TINY], n);
    if (x + tw > maxx) return x;
    cv_text(c, g_f[F_TINY], n, x, y, tw + SX(2), h, C_FAINT, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    return x + tw + SX(10);
}

void mods_paint_row(canvas_t *c, int w, int h, int sel, const mods_row_t *r,
                    void (*thumb)(canvas_t *, int, int, int, int, void *), void *tctx)
{
    const int tx = SX(10), ty = SX(6), tw = SX(GB_THUMB_W), th = h - SX(12);
    const int nx = tx + tw + SX(10), nw = w - nx - SX(10);
    int stw = 0, cx = nx;
    cv_fill(c, 0, 0, w, h, C_INPUT, 255, 0);
    if (sel) {
        cv_fill(c, 0, 0, w, h, RGB(255, 255, 255), 18, SX(5));
        cv_fill(c, 0, SX(6), SX(3), h - SX(12), C_ACCENT, 255, SX(1));
    }
    /* Bildfeld: ruhiger, einheitlicher Platzhalter (Symbol gedimmt), darueber ggf. das Vorschaubild */
    cv_fill(c, tx, ty, tw, th, RGB(40, 45, 54), 255, SX(4));
    if (r->glyph && g_has_icons) {
        cv_textw(c, g_f[F_ICON], &r->glyph, 1, tx, ty, tw, th, RGB(88, 96, 110), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    if (thumb) {
        GdiFlush();
        thumb(c, tx, ty, tw, th, tctx);
    }
    /* Zeile 1: Titel; Zeile 2: Autor/Datum (bzw. Quelle); Zeile 3: Chip, Zaehler, Status rechts */
    cv_text(c, g_f[F_SMALL], r->title, nx, SX(3), nw, SX(18), r->gray ? C_FAINT : C_TEXT,
            DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    cv_text(c, g_f[F_TINY], r->sub, nx, SX(20), nw, SX(14), C_DIM,
            DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (r->status && r->status[0]) {
        stw = text_w(c, g_f[F_TINY], r->status);
        if (stw > nw / 2) stw = nw / 2;
        cv_text(c, g_f[F_TINY], r->status, nx + nw - stw, SX(34), stw, SX(16), r->status_col,
                DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if (r->kind >= 0 && r->kind < LGB_KIND_N) {
        const char *t = LT(kKindTag[r->kind]);
        const int cw = text_w(c, g_f[F_TINY], t) + SX(12), chh = SX(15);
        if (cx + cw < nx + nw - stw - SX(8)) {
            cv_fill(c, cx, SX(35), cw, chh, kKindCol[r->kind], 70, SX(7));
            cv_text(c, g_f[F_TINY], t, cx, SX(35), cw, chh, C_TEXT, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
            cx += cw + SX(10);
        }
    }
    cx = stat_draw(c, cx, SX(34), SX(16), nx + nw - stw - SX(8), 0xE8E1, "gui.gb_likes", r->likes);
    stat_draw(c, cx, SX(34), SX(16), nx + nw - stw - SX(8), 0xE890, "gui.gb_views", r->views);
    if (r->gray) cv_fill(c, 0, 0, w, h, C_INPUT, 90, 0);
    cv_fill(c, SX(8), h - 1, w - SX(16), 1, RGB(255, 255, 255), 12, 0);
}

/* Zeile an der Stelle der (leeren) Liste: gleicher Grund wie die Liste, Kopf (optional) + Text */
void mods_paint_msg(int x, int y, int w, int h, const char *head, const char *text, COLORREF col)
{
    L_fill(x, y, w, h, C_INPUT, 255, 0);
    if (head && head[0]) {
        label1(F_SEMI, head, x + 14, y + 14, w - 28, 22, C_TEXT);
        label(F_SMALL, text, x + 14, y + 40, w - 28, h - 52, col);
    } else {
        label(F_SMALL, text, x + 14, y + 16, w - 28, h - 28, col);
    }
}
