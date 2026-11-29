/* launcher_gui_iface.c - W573 LAUNCHER-TIDY: Seiten "Interface" (Overlay-Stil, Farbschema, kleine Vorschau) und
 * "Tools" (Werkzeug-Karten, vorerst nur LoC mit dem Abzeichen-Editor).
 *
 * Die Vorschau zeichnet ein Mini-ESC-Menue und einen Hinweis-Toast mit denselben Farb- und Schriftwerten wie der Client:
 * Tabellen, Farbschemata und scheme_apply kommen aus harness/src/overlay_theme_tab.h (gemeinsam mit overlay_theme.c),
 * Masse aus overlay_style.h (OVS_FRAME_MENU-Werte, OVS_FS_MENU, OVS_BORDER, OVS_LP_BAR). Die Spielschriften liest nur der
 * Client von der Disc; hier steht dieselbe Ersatzschrift wie im Client ohne Disc (Arial bzw. Bahnschrift). */
#include "launcher_gui_int.h"
#include "overlay_style.h"
#include "overlay_theme_tab.h"

/* ------------------------------------------------------------------ Interface */

/* Auswahl wie im Client: Skin 0..2, Schema 0..5 (5 Auto: ohne laufendes Spiel = Default) */
static const ovs_theme_t *if_theme(int sk, int loc, int sch, ovs_theme_t *buf)
{
    static const int map[5] = OVS_TAB_SCHEME_MAP;
    const ovs_theme_t *b;
    int gs;
    sk = (sk >= 0 && sk < OVS_SKIN_N) ? sk : OVS_SKIN_STEELBOUND;
    b = sk == OVS_SKIN_SB ? (loc ? &kSbLoc : &kSbSb) : sk == OVS_SKIN_CHROMA ? &kChroma : &kSteelbound;
    gs = (sch >= 0 && sch < 5) ? map[sch] : 0;
    if (gs <= 0) {
        return b;
    }
    scheme_apply(buf, b, &kScheme[gs], sk);
    return buf;
}

/* Schrift einer Rolle wie ovs_face_resolve (Spielschriften -> Ersatz wie gf_fallback im Client) */
static HFONT if_font(const ovs_theme_t *th, int face, int weight, int px)
{
    const ovs_face_def *d = &th->face[face];
    int bold = d->bold && weight >= d->bold_from, w;
    const wchar_t *nm = bold ? d->bold : d->name;
    w = bold ? d->weight_bold : d->weight;
    if (w <= 0) {
        w = weight;
    }
    if (!wcscmp(nm, OVS_GF_NAME_SB)) {
        nm = L"Arial";
        w = FW_BOLD;
    } else if (!wcscmp(nm, OVS_GF_NAME_LOC_HEAD)) {
        nm = L"Bahnschrift SemiCondensed";
        w = FW_BOLD;
    } else if (!wcscmp(nm, OVS_GF_NAME_LOC_BODY)) {
        nm = L"Bahnschrift";
        w = FW_NORMAL;
    }
    return CreateFontW(-px, 0, 0, 0, w, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       ANTIALIASED_QUALITY, d->pitch, nm);
}

static int if_px(float f, float u)
{
    int v = (int)(u * f + 0.5f);
    return v < 1 ? 1 : v;
}

static void if_textw(HFONT f, const wchar_t *t, int x, int y, int w, int h, COLORREF c, UINT fmt)
{
    cv_textw(&g_bb, f, t, -1, x, y, w, h, c, fmt | DT_SINGLELINE | DT_NOPREFIX);
}

static void if_text8(HFONT f, const char *t, int x, int y, int w, int h, COLORREF c, UINT fmt)
{
    cv_text(&g_bb, f, t, x, y, w, h, c, fmt | DT_SINGLELINE | DT_END_ELLIPSIS);
}

/* Deckung des Skins (alpha) und Scanlines (jede zweite Zeile, wie ovs_finish ab Faktor 2) auf ein Rechteck */
static void if_scan(const ovs_theme_t *th, int x, int y, int w, int h)
{
    int yy, a = (int)((1.0f - th->scanline) * 255.0f + 0.5f);
    if (a <= 0) {
        return;
    }
    for (yy = y + 1; yy < y + h; yy += 2) {
        cv_fill(&g_bb, x, yy, w, 1, RGB(0, 0, 0), a, 0);
    }
}

/* Mini-ESC-Menue (Aufbau wie ov_paint_menu/ovs_frame: Rahmen, Kopfbalken, Zeilen, Auswahl, Trennlinie, Hinweis) */
static int if_menu(const ovs_theme_t *th, float f, int x0, int y0)
{
    static const char *const rows[5] = { "ovl.m_continue", "ovl.m_settings", "ovl.m_photo", "ovl.m_feedback",
                                         "ovl.m_quit" };
    int W = if_px(f, 196.0f), b = if_px(f, OVS_BORDER), head = if_px(f, 20.0f), pad = if_px(f, 6.0f);
    int in = if_px(f, 2.0f), i2 = if_px(f, 2.0f), rowh = if_px(f, 12.5f), fpx = if_px(f, OVS_FS_MENU);
    int H, hint_h = if_px(f, 11.0f), y, k, al = (int)(th->alpha * 255.0f);
    HFONT fm = if_font(th, OVS_FACE_MENU, FW_NORMAL, fpx);
    wchar_t wt[64];
    TEXTMETRICW tm;
    SelectObject(g_bb.dc, fm);
    if (GetTextMetricsW(g_bb.dc, &tm) && tm.tmHeight > hint_h) {
        hint_h = tm.tmHeight; /* Ersatzschrift mit hoeherer Zeile (Segoe UI): Hinweiszeile nicht abschneiden */
    }
    H = head + if_px(f, 5.0f) + 5 * rowh + if_px(f, 6.0f) + b + hint_h + if_px(f, 4.0f);
    cv_fill(&g_bb, x0, y0, W, H, th->c_bg, al, 0);
    cv_fill(&g_bb, x0, y0, W, b, th->c_line, al, 0);
    cv_fill(&g_bb, x0, y0 + H - b, W, b, th->c_line, al, 0);
    cv_fill(&g_bb, x0, y0, b, H, th->c_line, al, 0);
    cv_fill(&g_bb, x0 + W - b, y0, b, H, th->c_line, al, 0);
    if (th->brackets == 1) { /* HUD-Eckwinkel oben links / unten rechts */
        int cl = if_px(f, 8.0f);
        cv_fill(&g_bb, x0, y0, cl, 2 * b + 1, th->c_bracket, 255, 0);
        cv_fill(&g_bb, x0, y0, 2 * b + 1, cl, th->c_bracket, 255, 0);
        cv_fill(&g_bb, x0 + W - cl, y0 + H - 2 * b - 1, cl, 2 * b + 1, th->c_bracket, 255, 0);
        cv_fill(&g_bb, x0 + W - 2 * b - 1, y0 + H - cl, 2 * b + 1, cl, th->c_bracket, 255, 0);
    } else if (th->brackets == 2) { /* Steelbound: Akzentlinie links */
        cv_fill(&g_bb, x0, y0, if_px(f, OVS_LP_BAR), H, th->c_bracket, 255, 0);
    }
    cv_fill(&g_bb, x0 + b + i2, y0 + b + i2, W - 2 * (b + i2), head - b - i2, th->c_head, al, 0);
    if_textw(fm, L"\x25A0 SYS-MENU", x0 + pad + in, y0 + b + i2, W - 2 * (pad + in), head - b - i2, th->c_head_txt,
             DT_LEFT | DT_VCENTER);
    if_textw(fm, L"ESC", x0 + pad + in, y0 + b + i2, W - 2 * (pad + in), head - b - i2, th->c_head_txt,
             DT_RIGHT | DT_VCENTER);
    y = y0 + head + if_px(f, 5.0f);
    for (k = 0; k < 5; k++) {
        int sel = k == 1;
        if (sel) {
            cv_fill(&g_bb, x0 + b + if_px(f, 2.0f), y, W - 2 * (b + if_px(f, 2.0f)), rowh, th->c_sel, al, 0);
            cv_fill(&g_bb, x0 + b + if_px(f, 2.0f), y, if_px(f, 2.0f), rowh, th->c_mark, 255, 0);
        }
        if_text8(fm, LT(rows[k]), x0 + pad + if_px(f, 6.0f), y, W - 2 * pad - if_px(f, 30.0f), rowh,
                 sel ? th->c_seltxt : th->c_txt, DT_LEFT | DT_VCENTER);
        if (sel) {
            if_textw(fm, th->ar_l, x0, y, W - pad - if_px(f, 2.0f), rowh, th->c_mark, DT_RIGHT | DT_VCENTER);
        } else if (k == 2) {
            if_textw(fm, L"Shift+F12", x0, y, W - pad - if_px(f, 2.0f), rowh, th->c_dim, DT_RIGHT | DT_VCENTER);
        }
        y += rowh;
    }
    y += if_px(f, 3.0f);
    cv_fill(&g_bb, x0 + pad, y, W - 2 * pad, b, th->c_line, al, 0);
    y += if_px(f, 3.0f);
    u8_to_w(LT("ovl.hint_back"), wt, 64);
    if_textw(fm, wt, x0 + pad + if_px(f, 2.0f), y, W - 2 * pad, hint_h, th->c_dim, DT_LEFT | DT_TOP);
    if_scan(th, x0, y0, W, H);
    DeleteObject(fm);
    return W;
}

/* Hinweis-Toast (wie to_render in sb_origview.c: Titel fett im Akzent, Zeile 2 im Text, Rand im Akzent) */
static void if_toast(const ovs_theme_t *th, float f, int cx, int y0, int maxw)
{
    int p1 = if_px(f, 10.0f), p2 = if_px(f, 7.5f), pad = if_px(f, 5.0f), gap = if_px(f, 2.0f), bd = if_px(f, 1.0f);
    HFONT f1 = if_font(th, OVS_FACE_MENU, FW_BOLD, p1), f2 = if_font(th, OVS_FACE_MENU, FW_NORMAL, p2);
    wchar_t t1[96], t2[96];
    SIZE s1 = { 0, 0 }, s2 = { 0, 0 };
    int w, h, x0, al = (int)(th->alpha * 255.0f);
    u8_to_w(LT("ovl.qs_saved"), t1, 96);
    u8_to_w(LT("gui.if_toast_l"), t2, 96);
    SelectObject(g_bb.dc, f1);
    GetTextExtentPoint32W(g_bb.dc, t1, (int)wcslen(t1), &s1);
    SelectObject(g_bb.dc, f2);
    GetTextExtentPoint32W(g_bb.dc, t2, (int)wcslen(t2), &s2);
    w = (s1.cx > s2.cx ? s1.cx : s2.cx) + 2 * pad + 2 * bd + SX(6); /* etwas Luft: DrawText mit Auslassung misst knapper */
    if (w > maxw) {
        w = maxw;
    }
    h = s1.cy + gap + s2.cy + 2 * pad;
    x0 = cx - w / 2;
    cv_fill(&g_bb, x0, y0, w, h, th->c_bg, al, 0);
    cv_ring(&g_bb, x0, y0, w, h, th->c_accent, al, 0, bd);
    if_textw(f1, t1, x0 + pad + bd, y0 + pad, w - 2 * (pad + bd), s1.cy, th->c_accent, DT_CENTER | DT_END_ELLIPSIS);
    if_textw(f2, t2, x0 + pad + bd, y0 + pad + s1.cy + gap, w - 2 * (pad + bd), s2.cy, th->c_txt,
             DT_CENTER | DT_END_ELLIPSIS);
    DeleteObject(f1);
    DeleteObject(f2);
}

void paint_iface(void)
{
    int sk = ctl(ID_OVLSKIN) ? ComboBox_GetCurSel(ctl(ID_OVLSKIN)) : 0;
    int sch = ctl(ID_OVLSCHEME) ? ComboBox_GetCurSel(ctl(ID_OVLSCHEME)) : 0, py = CY0 + IF_CARD_H + 12;
    static const char *const kDesc[3] = { "gui.if_d_steelbound", "gui.if_d_sb", "gui.if_d_chroma" };
    ovs_theme_t buf;
    const ovs_theme_t *th;
    RECT q;
    float f;
    if (sk < 0 || sk > 2) {
        sk = 0;
    }
    /* Karte Overlays: Stil | Farbschema, Beschreibung, Hinweis aufs ESC-Menue */
    card(CX0, CY0, CW, IF_CARD_H, LT("gui.if_card"));
    label1(F_SMALL, LT("gui.ovlskin"), CX0 + 18, CY0 + 44, 118, 30, C_DIM);
    label1(F_SMALL, LT("gui.ovlscheme"), COL2 + 18, CY0 + 44, 118, 30, C_DIM);
    label1(F_TINY, LT(kDesc[sk]), CX0 + 18, CY0 + 84, CW - 36, 18, C_TEXT);
    if (sch == 5) {
        label1(F_TINY, LT("gui.if_d_auto"), CX0 + 18, CY0 + 103, CW - 36, 18, C_DIM);
    }
    label1(F_TINY, LT("gui.if_ingame"), CX0 + 18, CY0 + 126, CW - 36, 18, C_FAINT);
    /* Karte Vorschau: Spielszene angedeutet, darauf Mini-ESC-Menue und Toast im gewaehlten Stil */
    card(CX0, py, CW, CY0 + 496 - py, LT("gui.if_preview"));
    if (lay_b()) {
        lay_paint_px(CX0 + 18, py + 44, CW - 36, 244, &q);
    } else {
        lay_px(CX0 + 18, py + 44, CW - 36, 244, 0, 0, &q);
    }
    {
        int h = q.bottom - q.top, w = q.right - q.left, k;
        for (k = 0; k < 8; k++) { /* Himmel -> Boden, gedeckt (kein Spielbild) */
            int c = 46 - k * 4;
            cv_fill(&g_bb, q.left, q.top + k * h / 8, w, h / 8 + 1, RGB(c - 6, c, c + 6), 255, 0);
        }
        /* W574: keine Horizontlinie mehr (lief quer hinter dem Menue); Verlauf genuegt */
        cv_ring(&g_bb, q.left, q.top, w, h, RGB(255, 255, 255), 24, 0, 1);
        th = if_theme(sk, g_game == LGAME_LOC, sch, &buf);
        f = (float)h / 150.0f; /* Menue ~110 Einheiten hoch */
        {
            int mw = if_menu(th, f, q.left + SX(28), q.top + (h - if_px(f, 110.0f)) / 2);
            int rx = q.left + SX(28) + mw + SX(16);
            if_toast(th, f, rx + (q.right - rx) / 2, q.top + SX(18), q.right - rx - SX(16));
        }
    }
    if (sk == OVS_SKIN_SB) {
        label1(F_TINY, LT("gui.if_font_note"), CX0 + 18, py + 44 + 244 + 8, CW - 36, 18, C_FAINT);
    }
}

/* ------------------------------------------------------------------ Tools */
/* Werkzeug-Karten untereinander (Tabelle; neue Werkzeuge = neue Zeile + Knopf in build_controls bei
 * CY0 + k * (TL_CARD_H + 12) + 40). loc_only: nur im LoC-Bereich (Seite Tools gibt es bei SB erst mit einem Werkzeug). */
static const struct {
    const char *title, *text;
    int loc_only;
} kTools[] = {
    { "gui.tool_ins", "gui.tool_ins_txt", 1 }, /* W554 Abzeichen-Editor, Knopf ID_LOC_INSIG */
};

void paint_tools(void)
{
    int k, n = 0;
    for (k = 0; k < (int)(sizeof kTools / sizeof kTools[0]); k++) {
        int y = CY0 + n * (TL_CARD_H + 12);
        if (kTools[k].loc_only && g_game != LGAME_LOC) {
            continue;
        }
        card(CX0, y, CW, TL_CARD_H, LT(kTools[k].title));
        label(F_SMALL, LT(kTools[k].text), CX0 + 18, y + 44, CW - 36 - 160, 56, C_DIM);
        n++;
    }
    texc_paint(CY0 + n * (TL_CARD_H + 12));
}

/* ------------------------------------------------------------------ Collect textures (W582) */
/* W582 TEX-DUMP-REAL: Hilfsfunktion fuer eigene Texturpakete (Texture Studio). Der Knopf schaltet tex_dump nur fuer den
 * naechsten Start des gewaehlten Spiels ein (Zusatz-Kette tex_dump=1;tex_dump_dir=<Ordner>, nie user.cfg); beim Start
 * faellt der Merker zurueck, die Sitzung danach sammelt also nicht mehr. Merker nur im Speicher (Launcher zu = aus).
 * Ordner: <Datenordner>\texture_dump (Profil/portabel), sonst <Client>\texture_dump - nie relativ. Der Client legt
 * SB unter dump\, LoC unter loc\dump\ ab (das Texture Studio findet beide, wenn man diesen Ordner waehlt). */
static int g_texc_arm[LGAME_N];

void texc_dir(char *out, size_t cap)
{
    char acp[1024], base[1100];
    if (sb_userdata_path_peek(SB_UD_ROOT, acp, sizeof acp) == 1) {
        u8_from_acp(acp, base, sizeof base);
    } else {
        strcpy_s(base, sizeof base, g_client_dir);
    }
    _snprintf_s(out, cap, _TRUNCATE, "%s\\texture_dump", base);
}

int texc_armed(int game)
{
    return game >= 0 && game < LGAME_N && g_texc_arm[game];
}

/* Zusatz-Kette fuer den Start von game (SB: do_start_ex, LoC: loctab_start); der Merker faellt erst nach erfolgreichem
 * Start (texc_started), Trockenlauf/Shot/Startfehler lassen ihn stehen. Rueckgabe 1 = angehaengt.
 * Pfad: ';' als "\;" (hcfg_apply_set), ACP wie hdd_root. */
int texc_set_append(char *set, size_t cap, int game)
{
    char d[1100], acp[1100];
    size_t n, i;
    if (!texc_armed(game)) {
        return 0;
    }
    texc_dir(d, sizeof d);
    u8_to_acp(d, acp, sizeof acp);
    n = strlen(set);
    _snprintf_s(set + n, cap - n, _TRUNCATE, "%stex_dump=1;tex_dump_dir=", n ? ";" : "");
    n = strlen(set);
    for (i = 0; acp[i] && n + 3 < cap; i++) {
        if (acp[i] == ';') {
            set[n++] = '\\';
        }
        set[n++] = acp[i];
    }
    set[n] = '\0';
    return 1;
}

void texc_arm(int game, int on) /* Shot-Zustaende texc_on / loc_texc_on */
{
    if (game >= 0 && game < LGAME_N) {
        g_texc_arm[game] = on ? 1 : 0;
    }
}

void texc_started(int game)
{
    if (texc_armed(game)) {
        g_texc_arm[game] = 0; /* nur diese Sitzung */
        texc_relabel();
    }
}

/* Knoepfe der Karte: Lage haengt vom Spiel ab (LoC: unter dem Abzeichen-Editor). */
static int texc_card_y(void)
{
    return CY0 + (g_game == LGAME_LOC ? 1 : 0) * (TL_CARD_H + 12);
}

void texc_layout(void)
{
    static const int ids[2] = { ID_TEXC_ARM, ID_TEXC_OPEN };
    int k, y = texc_card_y();
    for (k = 0; k < 2; k++) {
        uictl_t *u = ui_find(ids[k]);
        int want = y + 40 + k * 38;
        if (u && u->y != want) {
            u->y = want;
            ui_place(u);
        }
    }
}

void texc_relabel(void)
{
    ui_settext(ctl(ID_TEXC_ARM), LT(texc_armed(g_game) ? "gui.texc_btn_off" : "gui.texc_btn_on"));
    ui_settext(ctl(ID_TEXC_OPEN), LT("gui.texc_open"));
}

void texc_paint(int y)
{
    char t[1400], d[1100];
    int on = texc_armed(g_game);
    card(CX0, y, CW, TEXC_CARD_H, LT("gui.texc_title"));
    label(F_SMALL, LT("gui.texc_txt"), CX0 + 18, y + 44, CW - 36 - 196, 58, C_DIM);
    if (on) {
        strcpy_s(t, sizeof t, LT("gui.texc_on"));
    } else {
        if (g_o.shot != 0) { /* Shots/Belege: nie der echte Pfad (Benutzername), bereinigtes Beispiel */
            strcpy_s(d, sizeof d, "%LOCALAPPDATA%\\SB-Preservation\\texture_dump");
        } else {
            texc_dir(d, sizeof d);
        }
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.texc_off"), d);
    }
    label1(F_TINY, t, CX0 + 18, y + 108, CW - 36 - 196, 16, on ? C_OK : C_FAINT);
}

int texc_command(int id, int code)
{
    if (id != ID_TEXC_ARM && id != ID_TEXC_OPEN) {
        return 0;
    }
    if (code != BN_CLICKED) {
        return 1;
    }
    if (id == ID_TEXC_ARM) {
        char t[300];
        g_texc_arm[g_game] = !g_texc_arm[g_game];
        _snprintf_s(t, sizeof t, _TRUNCATE, LT(g_texc_arm[g_game] ? "gui.texc_st_on" : "gui.texc_st_off"),
                    g_game == LGAME_LOC ? "Line of Contact" : "Steel Battalion");
        set_status_k(t, 1);
        texc_relabel();
    } else {
        char d[1100];
        wchar_t w[1100];
        texc_dir(d, sizeof d);
        if (g_o.shot != 0) { /* Test/Shot: nie ein Explorer-Fenster, nichts anlegen */
            printf("[open] %s\n", d);
            return 1;
        }
        lcfg_mkdir_p(d);
        u8_to_w(d, w, 1100);
        ShellExecuteW(g_hwnd, L"open", w, NULL, NULL, SW_SHOWNORMAL);
    }
    redraw_all();
    return 1;
}
