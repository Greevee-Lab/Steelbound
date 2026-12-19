/* loc_menuwidget.c - W541 MENU-WIDGET: Hauptmenue-Uebersicht (Erweiterung des Lobby-Widgets W460, GitHub #126).
 *
 * Zwei Flaechen im gemeinsamen LoC-Panel-Look (overlay_style.h), Daten aus steelnet "menu_info" (loc_menuinfo.h):
 *  - rechts: Lobby-Uebersicht in drei Bloecken - offene Lobbys (System Link, oeffentlich), Quick Matches (Xbox Live),
 *    Kampagnenraeume (Xbox-Live-Chatraeume). Je Eintrag Host, Modus SIM/ARCADE (Marken wie die Suchliste W443),
 *    Spieler x/y (wartende Spieler in Akzentfarbe), Ping-Klasse als Farbpunkt; volle/laufende Spiele gedimmt.
 *  - links unten bzw. im linken Seitenbalken (W508): Kampagnenkarte im Stil von core.steelbound.dev - Kopf mit Saison,
 *    Runde/Zug, Countdown bis Zugende und Kriegseinfluss je Seite als Balken, darunter die Hex-Karte (Kueste, Fluesse,
 *    Hafen, Einflussfelder je Seite, Basisfelder, Frontlinie, die Sektoren des laufenden Zugs mit Anteilsring).
 *    Geometrie aus loc_theatre_geo.h (generiert aus der Seite, nur Zahlen, keine Spielgrafik).
 * Zeichnung: GDI in eine DIB (Karte 2-3-fach ueberabgetastet, nur bei geaenderten Daten/Groesse), daraus
 * vormultipliziertes BGRA, ein Quad je Flaeche nach Clip/Video/F11-Bild, Bereich gesichert (wie W453/W460).
 * Nur lesend, keine Eingaben (die Taste zum Ausblenden wertet loc_lobbywidget.c nur in den Menues aus). */
#include "render_int.h"
#include "sb_overlay.h"
#include "overlay_style.h"
#include "sb_lang.h"
#include "loc_menuinfo.h"
#include "loc_assist.h" /* W870: Marke ASSISTS */
#include "loc_theatre_geo.h"
#include "loc_menuwidget.h"
#include "loc_lobbywidget.h" /* W557: Inhalte je Seite (lw_screen_content) */
#include "loc_netmenu.h"     /* W860: Netzweg-Filter von CONNECTION TYPE */
#include "hlog.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef uint32_t u32;

/* Farben der steelcore-Seite (assets/style.css, dunkles Thema) */
#define MW_SEA 0x0F1418u
#define MW_LAND 0x222A31u
#define MW_LANDLINE 0x3B4650u
#define MW_RIVER 0x34495Au
#define MW_CITY 0x2B343Cu
#define MW_HEX 0x45515Cu
#define MW_STAGE 0x12161Au
#define MW_FAINT 0x5F6B75u
#define MW_TEXT 0xE6E9ECu
#define MW_AMBER 0xFFB23Eu
#define MW_FRONT 0xFFF3D9u
#define MW_FRONT_CASE 0x0B0D0Fu
static const unsigned kSide[3] = { 0xCC4A40u, 0x3B8CE0u, 0x4FB36Eu };
static const wchar_t *const kSideName[3] = { L"HSD", L"PRF", L"RB" };

static unsigned mw_mix(unsigned a, unsigned b, float t) /* t = Anteil a */
{
    unsigned r = (unsigned)(((a >> 16) & 255u) * t + ((b >> 16) & 255u) * (1.0f - t) + 0.5f);
    unsigned g = (unsigned)(((a >> 8) & 255u) * t + ((b >> 8) & 255u) * (1.0f - t) + 0.5f);
    unsigned bl = (unsigned)((a & 255u) * t + (b & 255u) * (1.0f - t) + 0.5f);
    return (r << 16) | (g << 8) | bl;
}

/* ------------------------------------------------------------------ Schnappschuss (Spiel-Thread -> Render-Thread) */
typedef struct mw_snap {
    int show, scr;
    unsigned content; /* W557: LW_C_* der Seite */
    int crows;        /* W860: Zeilen von CONNECTION TYPE (3 Original, 2 mit Netzweg-Filter) */
    lmi_info mi;
    int secs;   /* Sekunden bis Zugende jetzt, -1 unbekannt */
    u32 t, gen;
} mw_snap;

static SRWLOCK s_lock = SRWLOCK_INIT;
static mw_snap s_snap;
static volatile LONG s_shot_req, s_shot_n;

/* W947 LOBBY-WIDGET-MODE (#273): Netzweg des Widgets, Regel wie CONNECTION TYPE (loc_lobbywidget.h lw_net_from) */
int lmw_net(void)
{
    return lw_net_from(loc_netmenu_mode(), g_cfg.loc_menu_net_filter, g_cfg.loc_boot, g_cfg.loc_live, g_cfg.loc_lan);
}

void lmw_update(int show, int scr, const lmi_info *mi, unsigned camp_age_ms)
{
    mw_snap n;
    memset(&n, 0, sizeof n);
    n.scr = scr;
    n.content = lw_screen_content_net(scr, lmw_net()); /* W860/W947: nur Bloecke des Netzwegs */
    n.show = show && mi != NULL && n.content != 0u;   /* W947: Seite ohne passenden Block -> kein Widget */
    n.crows = lnm_rows(loc_netmenu_mode());
    n.secs = -1;
    if (n.show) {
        n.mi = *mi;
        if (mi->camp_state > 0 && mi->camp.end >= 0) {
            int el = (int)(camp_age_ms / 1000u);
            n.secs = mi->camp.end > el ? mi->camp.end - el : 0;
        }
    }
    AcquireSRWLockExclusive(&s_lock);
    n.gen = s_snap.gen;
    n.t = s_snap.t;
    if (memcmp(&n, &s_snap, sizeof n) != 0) n.gen++;
    n.t = GetTickCount();
    s_snap = n;
    ReleaseSRWLockExclusive(&s_lock);
}

int lmw_visible(void)
{
    int a;
    u32 t;
    if (!g_sba_loc || g_cfg.vr_enable || sb_ovl_open()) return 0;
    AcquireSRWLockShared(&s_lock);
    a = s_snap.show;
    t = s_snap.t;
    ReleaseSRWLockShared(&s_lock);
    return a && (u32)(GetTickCount() - t) < 2000u; /* Spiel-Thread steht (Ladebild): nicht stehen lassen */
}

/* ------------------------------------------------------------------ gemeinsamer Panel-Aufbau */
typedef struct mw_item {
    RECT r;
    int kind;       /* 0 Text, 1 Flaeche */
    unsigned col, bg;
    float bga;
    int font;       /* 0 Kopf, 1 Zeile, 2 Marke, 3 klein fett */
    UINT fmt;
    wchar_t txt[48];
} mw_item;

#define MW_MAXIT 160
typedef struct mw_panel {
    ovs_canvas_t cv;
    ovs_font_t fn[4];
    ovs_tex_t tx;
    unsigned *pm, pmcap, w, h;
    sb_ovl_save_t save;
    int have, dirty;
    u32 gen, box;
    unsigned ox, oy;
    mw_item it[MW_MAXIT];
    int ni;
} mw_panel;

static mw_panel s_rp, s_cp, s_sp; /* rechts (Lobbys), links (Kampagne), W557: Zusammenfassung (CONNECTION TYPE) */

static mw_item *mw_add(mw_panel *P, int kind, float fy, float x0, float x1, float y0, float y1, unsigned col, int font,
                       UINT fmt)
{
    mw_item *p;
    if (P->ni >= MW_MAXIT) return NULL;
    p = &P->it[P->ni++];
    memset(p, 0, sizeof *p);
    p->kind = kind;
    p->r.left = ovs_px(fy, x0);
    p->r.right = ovs_px(fy, x1);
    p->r.top = ovs_px(fy, y0);
    p->r.bottom = ovs_px(fy, y1);
    p->col = col;
    p->bg = OVS_RGB_PANEL;
    p->bga = OVS_LP_ALPHA;
    p->font = font;
    p->fmt = fmt | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
    return p;
}

static void mw_lang(const char *key, wchar_t *o, int cap)
{
    if (sb_lang_w(key, o, cap) != 0) o[0] = 0;
}

/* Schrift k des Panels (0 Kopf, 1 Zeile, 2 Marke, 3 klein fett) in der Groesse fy */
static HFONT mw_font(mw_panel *P, float fy, int k)
{
    switch (k) {
    case 0: return ovs_font_get(&P->fn[0], OVS_FACE_COND, FW_SEMIBOLD, ovs_px(fy, OVS_LP_FS_HEAD));
    case 1: return ovs_font_get(&P->fn[1], OVS_FACE_COND, FW_NORMAL, ovs_px(fy, OVS_LP_FS_ROW));
    case 2: return ovs_font_get(&P->fn[2], OVS_FACE_COND, FW_BOLD, ovs_px(fy, OVS_LP_FS_TAG));
    default: return ovs_font_get(&P->fn[3], OVS_FACE_COND, FW_SEMIBOLD, ovs_px(fy, OVS_LP_FS_TAG + 0.5f));
    }
}

/* W557b: Textbreite in Einheiten (gemessen mit der Schrift des Panels) */
static float mw_text_w(mw_panel *P, float fy, int k, const wchar_t *s)
{
    HDC dc = ovs_canvas_dc(&P->cv);
    HFONT f, old;
    SIZE sz;
    if (!dc || !s || !s[0] || fy <= 0.0f) return 0.0f;
    f = mw_font(P, fy, k);
    if (!f) return 0.0f;
    old = (HFONT)SelectObject(dc, f);
    if (!GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz)) sz.cx = 0;
    SelectObject(dc, old);
    return (float)sz.cx / fy;
}

/* Text und Flaechen der Liste in P->pm zeichnen (Flaeche, Akzentlinie links). 1 = ok. */
static int mw_compose(mw_panel *P, float fy, unsigned w, unsigned h)
{
    HFONT fn[4], fold;
    HDC dc;
    unsigned x, y, lw, bar, panel;
    int k;
    if (w < 8u || h < 8u) return 0;
    dc = ovs_canvas_dc(&P->cv);
    if (!dc) return 0;
    for (k = 0; k < 4; k++) fn[k] = mw_font(P, fy, k);
    if (!fn[0] || !fn[1] || !fn[2] || !fn[3]) return 0;
    if (!ovs_canvas_size(&P->cv, w, h) || !ovs_buf(&P->pm, &P->pmcap, w * h)) return 0;
    memset(P->cv.bits, 0, (size_t)w * h * 4u);
    fold = (HFONT)SelectObject(dc, fn[0]);
    SetTextColor(dc, RGB(255, 255, 255));
    for (k = 0; k < P->ni; k++) {
        if (P->it[k].kind != 0) continue;
        SelectObject(dc, fn[P->it[k].font]);
        DrawTextW(dc, P->it[k].txt, -1, &P->it[k].r, P->it[k].fmt);
    }
    GdiFlush();
    SelectObject(dc, fold);
    lw = (unsigned)ovs_px(fy, OVS_LP_BAR);
    if (lw > w) lw = w;
    if (OVS_TH->authentic == 2) { /* W612 Stil "Original game": wie die Infokaesten der LoC-Menues (DETAILS): Rahmen statt
                                   * Akzentlinie, Kopfzeile (Titel + Trennlinie darunter) als gefuellter gelber Balken */
        lw = 0;
        for (k = 1; k < P->ni; k++) {
            mw_item *q = &P->it[k];
            int j, top = q->r.top;
            /* W870: nur breite Trennlinien unter Koepfen; kleine Flaechen (Ping-Punkt einer Zeile) nie - sonst wurden bei
             * kleiner Skalierung (Rundung <= 2 px) Marke und Spielerzahl der Zeile davor als Kopfbalken umgefaerbt */
            if (q->kind != 1 || 2 * (q->r.right - q->r.left) < (int)w) continue;
            for (j = k - 1; j >= 0 && j >= k - 2; j--) {
                mw_item *hd = &P->it[j];
                if (hd->kind != 0 || hd->r.bottom < q->r.top - 2 || hd->r.bottom > q->r.bottom + 2) continue;
                hd->col = OVS_TH->rgb_headtxt;
                hd->bg = OVS_TH->rgb_headbar;
                hd->bga = OVS_TAG_ALPHA;
                if (hd->r.top < top) top = hd->r.top;
            }
            if (top < q->r.top) { /* Balken ueber die volle Breite; als Flaeche gezeichnet (kind 1, vor dem Text) */
                q->r.top = top;
                q->r.left = 0;
                q->r.right = (int)w;
                q->col = OVS_TH->rgb_headbar;
                q->bga = 1.0f;
                q->kind = 2;
            }
        }
    }
    bar = ovs_pm_px(OVS_RGB_ACCENT, OVS_LP_BAR_ALPHA);
    panel = ovs_pm_px(OVS_RGB_PANEL, OVS_LP_ALPHA);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) P->pm[y * w + x] = x < lw ? bar : panel;
    for (k = 0; k < P->ni; k++) { /* W612: Kopfbalken (kind 2) zuerst, Text der Koepfe liegt darueber */
        const mw_item *q = &P->it[k];
        int yy, xx;
        unsigned px;
        if (q->kind != 2) continue;
        px = ovs_pm_px(q->col, OVS_TAG_ALPHA);
        for (yy = q->r.top < 0 ? 0 : q->r.top; yy < q->r.bottom && yy < (int)h; yy++)
            for (xx = 0; xx < (int)w; xx++) P->pm[(unsigned)yy * w + (unsigned)xx] = px;
    }
    for (k = 0; k < P->ni; k++) {
        const mw_item *q = &P->it[k];
        int yy, x0 = q->r.left < (int)lw ? (int)lw : q->r.left, x1 = q->r.right < (int)w ? q->r.right : (int)w;
        if (x1 <= x0 || q->kind == 2) continue;
        for (yy = q->r.top < 0 ? 0 : q->r.top; yy < q->r.bottom && yy < (int)h; yy++) {
            if (q->kind == 1) {
                unsigned px = ovs_pm_px(mw_mix(q->col, OVS_RGB_PANEL, q->bga), OVS_LP_ALPHA);
                int xx;
                for (xx = x0; xx < x1; xx++) P->pm[(unsigned)yy * w + (unsigned)xx] = px;
            } else {
                ovs_pm_span(P->pm + (unsigned)yy * w + (unsigned)x0, P->cv.bits + (unsigned)yy * w + (unsigned)x0, x1 - x0,
                            q->col, q->bg, q->bga);
            }
        }
    }
    if (OVS_TH->authentic == 2) { /* W612: 1-px-Rahmen in der Rahmenfarbe */
        unsigned fp = ovs_pm_px(OVS_RGB_ACCENT, 1.0f), t = (unsigned)ovs_px(fy, OVS_BORDER), q;
        for (q = 0; q < t && q < h; q++)
            for (x = 0; x < w; x++) P->pm[q * w + x] = P->pm[(h - 1 - q) * w + x] = fp;
        for (y = 0; y < h; y++)
            for (q = 0; q < t && q < w; q++) P->pm[y * w + q] = P->pm[y * w + (w - 1 - q)] = fp;
    }
    P->w = w;
    P->h = h;
    P->dirty = 1;
    return 1;
}

static int mw_upload(mw_panel *P)
{
    int r = ovs_tex_ensure(&P->tx, P->w, P->h);
    if (!r) return 0;
    if (r == 2) P->dirty = 1;
    if (!P->dirty) return 1;
    if (!ovs_tex_write(&P->tx, P->pm)) return 0;
    P->dirty = 0;
    return 1;
}

/* ------------------------------------------------------------------ rechts: Lobby-Uebersicht */
#define RW 196.0f
#define R_HEAD 13.0f
#define R_GAP 3.0f
#define R_ROWS_MAX 10
#define RX_TAG 96.0f
#define RX_PL 140.0f
#define RX_DOT 172.0f
#define RX_BOTW 34.0f /* W846: Breite der Marke "+n BOT" vor der Modus-Marke */

static unsigned mw_ping_col(int pc)
{
    return pc == 1 ? OVS_RGB_OK : pc == 2 ? OVS_RGB_MID : pc == 3 ? OVS_RGB_BAD : 0x5A6066u;
}

/* W557: Zeilen je Block - nur die Bloecke der Seite (content), jeder vollstaendig (hoechstens LMI_ROWS Eintraege je
 * Block vom Dienst); ohne Seiteninhalt alle drei verteilt auf R_ROWS_MAX Zeilen wie W541. */
static void mw_rows_alloc(const lmi_info *mi, unsigned content, int rows[LMI_BLOCKS])
{
    static const unsigned kBit[LMI_BLOCKS] = { LW_C_SL, LW_C_QM, LW_C_CR };
    int i, total = 0, more = 1;
    if (content & (LW_C_SL | LW_C_QM | LW_C_CR)) {
        for (i = 0; i < LMI_BLOCKS; i++) rows[i] = (content & kBit[i]) ? mi->b[i].ne : -1;
        return;
    }
    for (i = 0; i < LMI_BLOCKS; i++) {
        rows[i] = mi->b[i].ne < 3 ? mi->b[i].ne : 3;
        total += rows[i];
    }
    while (more && total < R_ROWS_MAX) {
        more = 0;
        for (i = 0; i < LMI_BLOCKS && total < R_ROWS_MAX; i++)
            if (rows[i] < mi->b[i].ne) {
                rows[i]++;
                total++;
                more = 1;
            }
    }
}

static int mw_render_right(const mw_snap *sn, float fy)
{
    static const char *const kTitle[LMI_BLOCKS] = { "ovl.mw_sl", "ovl.mw_qm", "ovl.mw_cr" };
    mw_panel *P = &s_rp;
    int rows[LMI_BLOCKS], i, k, nb = 0;
    float y = OVS_LP_PAD;
    wchar_t t[48], fmt[48];
    mw_item *p;
    P->ni = 0;
    mw_rows_alloc(&sn->mi, sn->content, rows);
    if ((sn->content & (LW_C_CR | LW_C_MAP)) && sn->mi.avail_state == 1) {
        /* W790 CAMP-AVAILABLE (#209): Kampagnenpiloten jetzt - Kopf mit der Zahl freier Piloten, je Seite frei / im
         * Gefecht; niemand da: ein knapper Satz. Nur Zahlen vom Dienst, der eigene Pilot zaehlt nie. */
        const lmi_avail *a = &sn->mi.avail;
        int fr = a->n[LMI_AV_FREE][0], s;
        mw_lang("ovl.mw_av", t, 48);
        p = mw_add(P, 0, fy, OVS_LP_PAD + OVS_LP_INSET, RW - 70.0f, y, y + R_HEAD - 1.0f, OVS_RGB_ACCENT, 0,
                   DT_LEFT | DT_END_ELLIPSIS);
        if (p) wcscpy_s(p->txt, 48, t);
        if (fr > 0) {
            mw_lang("ovl.mw_av_free", fmt, 48);
            p = mw_add(P, 0, fy, RW - 70.0f, RW - OVS_LP_PAD, y, y + R_HEAD - 1.0f, OVS_RGB_ACCENT, 3, DT_RIGHT);
            if (p) _snwprintf_s(p->txt, 48, _TRUNCATE, fmt, fr);
        }
        mw_add(P, 1, fy, OVS_LP_PAD + OVS_LP_INSET, RW - OVS_LP_PAD, y + R_HEAD - 1.0f, y + R_HEAD - 0.5f, OVS_RGB_ACCENT, 0, 0)
            ->bga = lmi_avail_total(&sn->mi) ? 0.35f : 0.12f;
        y += R_HEAD;
        if (lmi_avail_total(&sn->mi) == 0) {
            p = mw_add(P, 0, fy, OVS_LP_PAD + OVS_LP_INSET, RW - OVS_LP_PAD, y, y + OVS_LP_LH, 0x8A9096u, 1,
                       DT_LEFT | DT_END_ELLIPSIS);
            if (p) mw_lang("ovl.mw_av_none", p->txt, 48);
            y += OVS_LP_LH;
        } else {
            mw_lang("ovl.mw_av_row", fmt, 48);
            for (s = 1; s <= 3; s++) {
                int f1 = a->n[LMI_AV_FREE][s], b1 = a->n[LMI_AV_BATTLE][s];
                p = mw_add(P, 0, fy, OVS_LP_PAD + OVS_LP_INSET, OVS_LP_PAD + OVS_LP_INSET + 30.0f, y, y + OVS_LP_LH,
                           kSide[s - 1], 3, DT_LEFT);
                if (p) wcscpy_s(p->txt, 48, kSideName[s - 1]);
                p = mw_add(P, 0, fy, OVS_LP_PAD + OVS_LP_INSET + 32.0f, RW - OVS_LP_PAD, y, y + OVS_LP_LH,
                           f1 > 0 ? OVS_RGB_TEXT : 0x8A9096u, 1, DT_LEFT | DT_END_ELLIPSIS);
                if (p) _snwprintf_s(p->txt, 48, _TRUNCATE, fmt, f1, b1);
                y += OVS_LP_LH;
            }
        }
        nb++;
    }
    for (i = 0; i < LMI_BLOCKS; i++) {
        const lmi_block *b = &sn->mi.b[i];
        int empty = b->n == 0;
        if (rows[i] < 0) continue; /* W557: Block gehoert nicht zu dieser Seite */
        if (nb++) y += R_GAP;
        /* Kopf: Titel + Zahl, rechts wartende Spieler */
        mw_lang(kTitle[i], t, 48);
        p = mw_add(P, 0, fy, OVS_LP_PAD + OVS_LP_INSET, RW - 70.0f, y, y + R_HEAD - 1.0f, empty ? 0x7A8088u : OVS_RGB_ACCENT, 0,
                   DT_LEFT | DT_END_ELLIPSIS);
        if (p) _snwprintf_s(p->txt, 48, _TRUNCATE, L"%s  %d", t, b->n);
        if (b->wait > 0) {
            mw_lang("ovl.mw_waiting", fmt, 48);
            p = mw_add(P, 0, fy, RW - 70.0f, RW - OVS_LP_PAD, y, y + R_HEAD - 1.0f, OVS_RGB_ACCENT, 3, DT_RIGHT);
            if (p) _snwprintf_s(p->txt, 48, _TRUNCATE, fmt, b->wait);
        }
        mw_add(P, 1, fy, OVS_LP_PAD + OVS_LP_INSET, RW - OVS_LP_PAD, y + R_HEAD - 1.0f, y + R_HEAD - 0.5f, OVS_RGB_ACCENT, 0, 0)
            ->bga = empty ? 0.12f : 0.35f;
        y += R_HEAD;
        for (k = 0; k < rows[i]; k++) {
            const lmi_entry *e = &b->e[k];
            int dim = e->state != LMI_ST_OPEN;
            unsigned tc = dim ? 0x8A9096u : OVS_RGB_TEXT;
            float y0 = y, y1 = y + OVS_LP_LH;
            wchar_t nm[LMI_NAME];
            int c, nbot;
            for (c = 0; c < LMI_NAME - 1 && e->host[c]; c++) nm[c] = (wchar_t)(unsigned char)e->host[c];
            nm[c] = 0;
            if (wcsncmp(nm, L"Guest-", 6) == 0 && nm[6]) { /* Gast wie in der Suchliste: "~Name" */
                memmove(nm + 1, nm + 6, (wcslen(nm + 6) + 1) * sizeof(wchar_t));
                nm[0] = L'~';
            }
            nbot = lmi_entry_bots(e); /* W846 KAMP-K51: Plaetze, die Bots halten (Kampagnen-Lobby, Quick Match) */
            p = mw_add(P, 0, fy, OVS_LP_PAD + OVS_LP_INSET, RX_TAG - (nbot ? RX_BOTW + 5.0f : 3.0f), y0, y1, tc, 1,
                       DT_LEFT | DT_END_ELLIPSIS);
            if (p) wcscpy_s(p->txt, 48, nm);
            if (nbot) {
                mw_lang("ovl.mw_bots", fmt, 48);
                p = mw_add(P, 0, fy, RX_TAG - RX_BOTW - 3.0f, RX_TAG - 3.0f, y0 + 1.0f, y1 - 1.0f, 0xB4BAC0u, 2, DT_CENTER);
                if (p) {
                    _snwprintf_s(p->txt, 48, _TRUNCATE, fmt, nbot);
                    p->bg = 0x2A3036u;
                    p->bga = OVS_TAG_ALPHA;
                }
            }
            if (e->state == LMI_ST_STARTED || e->state == LMI_ST_FULL) {
                p = mw_add(P, 0, fy, RX_TAG, RX_PL - 4.0f, y0 + 1.0f, y1 - 1.0f, 0xB4BAC0u, 2, DT_CENTER);
                if (p) {
                    mw_lang(e->state == LMI_ST_STARTED ? "ovl.mw_ingame" : "ovl.mw_full", p->txt, 48);
                    p->bg = 0x2A3036u;
                    p->bga = OVS_TAG_ALPHA;
                }
            } else if (e->mode == LMI_MODE_ARCADE) { /* W870: Marke nur bei Lobbys mit Hilfen, normale ohne */
                p = mw_add(P, 0, fy, RX_TAG, RX_PL - 4.0f, y0 + 1.0f, y1 - 1.0f, OVS_RGB_TAG_TXT, 2, DT_CENTER);
                if (p) {
                    wcscpy_s(p->txt, 48, LAS_TAG_ASSISTS_W);
                    p->bg = OVS_RGB_ARCADE_BG;
                    p->bga = OVS_TAG_ALPHA;
                }
            }
            p = mw_add(P, 0, fy, RX_PL, RX_DOT - 4.0f, y0, y1, dim ? tc : (e->players > 0 ? OVS_RGB_ACCENT : OVS_RGB_TEXT),
                       dim ? 1 : 3, DT_CENTER);
            if (p) {
                if (e->maxp > 0) _snwprintf_s(p->txt, 48, _TRUNCATE, L"%d/%d", e->players, e->maxp);
                else _snwprintf_s(p->txt, 48, _TRUNCATE, L"%d", e->players);
            }
            /* Ping-Klasse: Punkt */
            mw_add(P, 1, fy, RX_DOT + 6.0f, RX_DOT + 11.0f, y0 + 3.5f, y1 - 3.5f, mw_ping_col(e->pc), 0, 0)->bga =
                dim ? 0.5f : 1.0f;
            y += OVS_LP_LH;
        }
    }
    y += OVS_LP_PAD;
    return mw_compose(P, fy, (unsigned)ovs_px(fy, RW), (unsigned)ovs_px(fy, y));
}

/* ------------------------------------------------------------------ links: Kampagnenkarte */
#define CW 162.0f
#define C_L1 12.0f
#define C_L2 10.0f
#define C_BAR 9.0f
#define C_MAPW 154.0f

static ovs_canvas_t s_mcv, s_mask;
static unsigned *s_map;
static unsigned s_mapcap, s_mapw, s_maph;
static u32 s_map_sig;

typedef struct { float x, y; } mw_pt;

static void mw_cell_center(int i, float *cx, float *cy)
{
    const int16_t *c = &ltg_cell_xy[i * 12];
    *cx = (c[0] + c[4]) * 0.05f; /* (Ecke 0 + Ecke 2) / 2, Zehntel -> Einheiten */
    *cy = (c[3] + c[9]) * 0.05f; /* (Ecke 1 + Ecke 4) / 2 */
}

static HPEN mw_pen(unsigned rgb, float wpx, int dash)
{
    LOGBRUSH lb;
    DWORD w = (DWORD)(wpx < 1.0f ? 1.0f : wpx + 0.5f);
    lb.lbStyle = BS_SOLID;
    lb.lbColor = OVS_CREF(rgb);
    lb.lbHatch = 0;
    return ExtCreatePen(PS_GEOMETRIC | (dash ? PS_DASH : PS_SOLID) | PS_ENDCAP_ROUND | PS_JOIN_ROUND, w, &lb, 0, NULL);
}

/* Maske (weiss) mit Farbe col und Deckung a ueber das Bild legen */
static void mw_blend_mask(unsigned *img, const unsigned *mask, unsigned n, unsigned col, float a)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        unsigned m = mask[i] & 255u;
        if (m) img[i] = mw_mix(col, img[i] & 0xFFFFFFu, a * (float)m / 255.0f);
    }
}

/* Karte in s_map (W x H, vormultipliziert mit OVS_LP_ALPHA). 1 = ok. */
static int mw_render_map(const lmi_camp *c, unsigned W, unsigned H)
{
    int8_t own[LTG_NCELL];
    uint16_t front[LTG_NEDGE];
    POINT pts[1200];
    INT cnt[16];
    unsigned SS = W > 420u ? 2u : 3u, SW = W * SS, SH = H * SS, i, k, nf;
    float s, ox, oy, hx[6], hy[6];
    HDC dc, md;
    HGDIOBJ old_pen, old_br;
    HBRUSH br;
    HPEN pen;
    mw_pt sp[LMI_SECTORS], sp0[LMI_SECTORS];
    float sr;
    int ns = 0;
    if (W < 16u || H < 16u) return 0;
    if (!ovs_canvas_size(&s_mcv, SW, SH) || !ovs_canvas_size(&s_mask, SW, SH)) return 0;
    if (!ovs_buf(&s_map, &s_mapcap, W * H)) return 0;
    dc = s_mcv.dc;
    md = s_mask.dc;
    if (!dc || !md) return 0;
    lmi_owners(c, own); /* W885: Vergabe-Tabellen kopiert loc_boot.c beim Start aus dem Spiel (lmi_tabs_set) */
    s = (float)SW / (float)LTG_VB_W;
    if ((float)SH / (float)LTG_VB_H < s) s = (float)SH / (float)LTG_VB_H;
    ox = ((float)SW - s * LTG_VB_W) * 0.5f - s * LTG_VB_X;
    oy = ((float)SH - s * LTG_VB_H) * 0.5f - s * LTG_VB_Y;
#define MX(v) ((int)((v) * 0.1f * s + ox + 0.5f))
#define MY(v) ((int)((v) * 0.1f * s + oy + 0.5f))
    for (i = 0; i < SW * SH; i++) s_mcv.bits[i] = MW_SEA;
    old_pen = SelectObject(dc, GetStockObject(NULL_PEN));
    old_br = SelectObject(dc, GetStockObject(NULL_BRUSH));
    { /* Sechseck-Form aus Feld 0 (alle Felder gleich gross) */
        float cx, cy;
        mw_cell_center(0, &cx, &cy);
        for (k = 0; k < 6; k++) {
            hx[k] = ltg_cell_xy[k * 2] * 0.1f - cx;
            hy[k] = ltg_cell_xy[k * 2 + 1] * 0.1f - cy;
        }
    }
    /* Meeresraster */
    pen = mw_pen(mw_mix(MW_HEX, MW_SEA, 0.28f), 0.5f * s < 1.0f ? 1.0f : 0.5f * s, 0);
    SelectObject(dc, pen);
    for (i = 0; i < LTG_NSEA; i++) {
        float cx = ltg_sea_c[i * 2] * 0.1f, cy = ltg_sea_c[i * 2 + 1] * 0.1f;
        for (k = 0; k < 6; k++) {
            pts[k].x = (int)((cx + hx[k]) * s + ox + 0.5f);
            pts[k].y = (int)((cy + hy[k]) * s + oy + 0.5f);
        }
        pts[6] = pts[0];
        Polyline(dc, pts, 7);
    }
    SelectObject(dc, GetStockObject(NULL_PEN));
    DeleteObject(pen);
    /* Land (gerade-ungerade: See = Loch), Hafen, Fluesse */
    {
        unsigned np = 0, nr = 0;
        for (i = 0; i < LTG_NLAND && nr < 16; i++) {
            unsigned a = ltg_land_start[i], b = ltg_land_start[i + 1];
            if (np + (b - a) > 1200u) break;
            for (k = a; k < b; k++) {
                pts[np].x = MX(ltg_land_xy[k * 2]);
                pts[np].y = MY(ltg_land_xy[k * 2 + 1]);
                np++;
            }
            cnt[nr++] = (INT)(b - a);
        }
        SetPolyFillMode(dc, ALTERNATE);
        br = CreateSolidBrush(OVS_CREF(MW_LAND));
        pen = mw_pen(MW_LANDLINE, 1.2f * s, 0);
        SelectObject(dc, br);
        SelectObject(dc, pen);
        PolyPolygon(dc, pts, cnt, (int)nr);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        SelectObject(dc, GetStockObject(NULL_PEN));
        DeleteObject(br);
        DeleteObject(pen);
    }
    {
        unsigned a = ltg_city_start[0], b = ltg_city_start[1], np = 0;
        for (k = a; k < b && np < 1200u; k++) {
            pts[np].x = MX(ltg_city_xy[k * 2]);
            pts[np].y = MY(ltg_city_xy[k * 2 + 1]);
            np++;
        }
        br = CreateSolidBrush(OVS_CREF(MW_CITY));
        pen = mw_pen(MW_LANDLINE, 0.6f * s, 1);
        SelectObject(dc, br);
        SelectObject(dc, pen);
        Polygon(dc, pts, (int)np);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        SelectObject(dc, GetStockObject(NULL_PEN));
        DeleteObject(br);
        DeleteObject(pen);
    }
    pen = mw_pen(MW_RIVER, 2.4f * s, 0);
    SelectObject(dc, pen);
    for (i = 0; i < LTG_NRIVER; i++) {
        unsigned a = ltg_river_start[i], b = ltg_river_start[i + 1], np = 0;
        for (k = a; k < b && np < 1200u; k++) {
            pts[np].x = MX(ltg_river_xy[k * 2]);
            pts[np].y = MY(ltg_river_xy[k * 2 + 1]);
            np++;
        }
        if (np >= 2) Polyline(dc, pts, (int)np);
    }
    SelectObject(dc, GetStockObject(NULL_PEN));
    DeleteObject(pen);
    /* Einflussfelder: Deckung nach Abstand zur Basis (d1 .62, d2 .44, d3 .28), freie Felder nur als Umriss */
    for (i = 0; i < LTG_NCELL; i++) {
        static const float kOp[4] = { 0.62f, 0.62f, 0.44f, 0.28f };
        int o = own[i], d;
        if (i == LTG_BASE_HSD || i == LTG_BASE_PRF || i == LTG_BASE_RB) continue;
        for (k = 0; k < 6; k++) {
            pts[k].x = MX(ltg_cell_xy[i * 12 + k * 2]);
            pts[k].y = MY(ltg_cell_xy[i * 12 + k * 2 + 1]);
        }
        if (o < 0) {
            pen = mw_pen(mw_mix(MW_HEX, MW_LAND, 0.5f), 0.8f * s, 0);
            SelectObject(dc, pen);
            pts[6] = pts[0];
            Polyline(dc, pts, 7);
            SelectObject(dc, GetStockObject(NULL_PEN));
            DeleteObject(pen);
            continue;
        }
        d = ltg_cell_dist[i * 3 + o];
        d = d < 1 ? 1 : d > 3 ? 3 : d;
        br = CreateSolidBrush(OVS_CREF(mw_mix(kSide[o], MW_LAND, kOp[d])));
        pen = mw_pen(kSide[o], 0.8f * s, 0);
        SelectObject(dc, br);
        SelectObject(dc, pen);
        Polygon(dc, pts, 6);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        SelectObject(dc, GetStockObject(NULL_PEN));
        DeleteObject(br);
        DeleteObject(pen);
    }
    /* Basisfelder */
    {
        static const int base[3] = { LTG_BASE_HSD, LTG_BASE_PRF, LTG_BASE_RB };
        for (k = 0; k < 3; k++) {
            int b = base[k], w = lmi_in_war(c, k), q;
            unsigned fill = MW_STAGE;
            for (q = 0; q < 6; q++) {
                pts[q].x = MX(ltg_cell_xy[b * 12 + q * 2]);
                pts[q].y = MY(ltg_cell_xy[b * 12 + q * 2 + 1]);
            }
            if (!w && own[b] >= 0) fill = mw_mix(kSide[own[b]], MW_LAND, 0.44f); /* vor dem Kriegseintritt: Nachbarfarbe */
            br = CreateSolidBrush(OVS_CREF(fill));
            pen = w ? mw_pen(kSide[k], 2.4f * s, 0) : mw_pen(MW_FAINT, 1.4f * s, 1);
            SelectObject(dc, br);
            SelectObject(dc, pen);
            Polygon(dc, pts, 6);
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            SelectObject(dc, GetStockObject(NULL_PEN));
            DeleteObject(br);
            DeleteObject(pen);
        }
    }
    GdiFlush();
    /* Frontlinie: Schein (Bernstein .32), Rand (dunkel .85), Kern - Breiten in Bildpunkten wie die Seite (verkleinert) */
    nf = (unsigned)lmi_front(own, front, LTG_NEDGE);
    if (nf) {
        static const unsigned kc[3] = { MW_AMBER, MW_FRONT_CASE, MW_FRONT };
        static const float ka[3] = { 0.32f, 0.85f, 1.0f }, kw[3] = { 5.0f, 3.0f, 1.5f };
        int layer;
        for (layer = 0; layer < 3; layer++) {
            memset(s_mask.bits, 0, (size_t)SW * SH * 4u);
            pen = mw_pen(0xFFFFFFu, kw[layer] * (float)SS, 0);
            old_pen = SelectObject(md, pen);
            for (i = 0; i < nf; i++) {
                const int16_t *e = &ltg_edges[front[i] * 6];
                MoveToEx(md, MX(e[2]), MY(e[3]), NULL);
                LineTo(md, MX(e[4]), MY(e[5]));
            }
            GdiFlush();
            SelectObject(md, old_pen);
            DeleteObject(pen);
            mw_blend_mask(s_mcv.bits, s_mask.bits, SW * SH, kc[layer], ka[layer]);
        }
    }
    /* Basis-Beschriftung */
    {
        static const int base[3] = { LTG_BASE_HSD, LTG_BASE_PRF, LTG_BASE_RB };
        ovs_font_t tmp;
        HFONT f, fo;
        int fpx = (int)(9.0f * (float)SS);
        memset(&tmp, 0, sizeof tmp);
        f = ovs_font_get(&tmp, OVS_FACE_MONO, FW_BOLD, fpx);
        if (f) {
            fo = (HFONT)SelectObject(dc, f);
            SetBkMode(dc, TRANSPARENT);
            for (k = 0; k < 3; k++) {
                float cx, cy;
                RECT r;
                mw_cell_center(base[k], &cx, &cy);
                r.left = (int)(cx * s + ox) - fpx * 2;
                r.right = (int)(cx * s + ox) + fpx * 2;
                r.top = (int)(cy * s + oy) - fpx;
                r.bottom = (int)(cy * s + oy) + fpx;
                SetTextColor(dc, OVS_CREF(lmi_in_war(c, k) ? MW_TEXT : MW_FAINT));
                DrawTextW(dc, kSideName[k], -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            GdiFlush();
            SelectObject(dc, fo);
            ovs_font_put(&tmp);
        }
    }
    /* Sektoren des laufenden Zugs: an ihren Orten, auseinandergeschoben (wie die Seite), Fuehrungslinie wenn verschoben */
    sr = (float)W * 0.034f;
    if (sr < 6.0f) sr = 6.0f;
    if (sr > 14.0f) sr = 14.0f;
    sr *= (float)SS;
    for (i = 0; i < (unsigned)c->nsec && ns < LMI_SECTORS; i++) {
        int m = lmi_mission(c->turn, c->sec[i].slot);
        if (!m) continue;
        sp0[ns].x = sp[ns].x = ltg_sector_xy[(m - 1) * 2] * 0.1f * s + ox;
        sp0[ns].y = sp[ns].y = ltg_sector_xy[(m - 1) * 2 + 1] * 0.1f * s + oy;
        ns++;
    }
    {
        int it, a, b;
        float need = 2.0f * sr + 3.0f * (float)SS + 2.0f * 3.0f * (float)SS;
        for (it = 0; it < 120; it++) {
            for (a = 0; a < ns; a++)
                for (b = a + 1; b < ns; b++) {
                    float dx = sp[b].x - sp[a].x, dy = sp[b].y - sp[a].y, d = sqrtf(dx * dx + dy * dy), push;
                    if (d >= need) continue;
                    if (d < 0.01f) {
                        dx = cosf((float)(a * 2.399 + b * 0.7));
                        dy = sinf((float)(a * 2.399 + b * 0.7));
                        d = 1.0f;
                    }
                    push = (need - d) * 0.5f;
                    sp[a].x -= dx / d * push;
                    sp[a].y -= dy / d * push;
                    sp[b].x += dx / d * push;
                    sp[b].y += dy / d * push;
                }
            for (a = 0; a < ns; a++) {
                sp[a].x += (sp0[a].x - sp[a].x) * 0.04f;
                sp[a].y += (sp0[a].y - sp[a].y) * 0.04f;
                if (sp[a].x < sr + 4.0f) sp[a].x = sr + 4.0f;
                if (sp[a].y < sr + 4.0f) sp[a].y = sr + 4.0f;
                if (sp[a].x > (float)SW - sr - 4.0f) sp[a].x = (float)SW - sr - 4.0f;
                if (sp[a].y > (float)SH - sr - 4.0f) sp[a].y = (float)SH - sr - 4.0f;
            }
        }
    }
    {
        ovs_font_t tmp;
        HFONT f, fo = NULL;
        int fpx = (int)(sr * 0.95f);
        memset(&tmp, 0, sizeof tmp);
        f = ovs_font_get(&tmp, OVS_FACE_MONO, FW_BOLD, fpx);
        if (f) fo = (HFONT)SelectObject(dc, f);
        SetBkMode(dc, TRANSPARENT);
        for (k = 0, i = 0; i < (unsigned)c->nsec && k < (unsigned)ns; i++) {
            const lmi_sector *q = &c->sec[i];
            int lead = q->lead >= 1 && q->lead <= 3 ? q->lead - 1 : -1, hot = q->kind == LMI_K_CONTESTED;
            int cx, cy, r = (int)sr, tot = q->sh[0] + q->sh[1] + q->sh[2];
            float dx, dy, dd;
            RECT rc;
            wchar_t code[4];
            if (!lmi_mission(c->turn, q->slot)) continue;
            cx = (int)sp[k].x;
            cy = (int)sp[k].y;
            dx = sp[k].x - sp0[k].x;
            dy = sp[k].y - sp0[k].y;
            dd = sqrtf(dx * dx + dy * dy);
            if (dd > 3.0f * (float)SS) { /* Fuehrungslinie zum echten Ort */
                pen = mw_pen(0x93A0ABu, 1.0f * (float)SS, 0);
                SelectObject(dc, pen);
                MoveToEx(dc, (int)sp0[k].x, (int)sp0[k].y, NULL);
                LineTo(dc, (int)(sp[k].x - dx / dd * sr), (int)(sp[k].y - dy / dd * sr));
                SelectObject(dc, GetStockObject(NULL_PEN));
                DeleteObject(pen);
                br = CreateSolidBrush(OVS_CREF(0x93A0ABu));
                SelectObject(dc, br);
                Ellipse(dc, (int)sp0[k].x - 2 * (int)SS, (int)sp0[k].y - 2 * (int)SS, (int)sp0[k].x + 2 * (int)SS,
                        (int)sp0[k].y + 2 * (int)SS);
                SelectObject(dc, GetStockObject(NULL_BRUSH));
                DeleteObject(br);
            }
            /* Anteilsring (je Seite ein Bogen) */
            if (tot > 0 && q->kind != LMI_K_EMPTY) {
                float a0 = 0.0f;
                int rr = r + (int)(2.5f * (float)SS), j;
                for (j = 0; j < 3; j++) {
                    float span;
                    if (q->sh[j] <= 0) continue;
                    span = 6.2831853f * (float)q->sh[j] / (float)tot;
                    pen = CreatePen(PS_SOLID, (int)(2.0f * (float)SS), OVS_CREF(kSide[j]));
                    SelectObject(dc, pen);
                    if (span > 6.28f) Arc(dc, cx - rr, cy - rr, cx + rr, cy + rr, cx + rr, cy, cx + rr, cy);
                    else /* Bogen gegen den Uhrzeigersinn in GDI: von a1 nach a0 im Uhrzeigersinn ab 12 Uhr zeichnen */
                        Arc(dc, cx - rr, cy - rr, cx + rr, cy + rr, cx + (int)(rr * sinf(a0 + span)), cy - (int)(rr * cosf(a0 + span)),
                            cx + (int)(rr * sinf(a0)), cy - (int)(rr * cosf(a0)));
                    SelectObject(dc, GetStockObject(NULL_PEN));
                    DeleteObject(pen);
                    a0 += span;
                }
            }
            /* Kern: Fuehrender (Farbe .30 ueber dunklem Grund), umkaempft = zwei Haelften der beiden Besten, Rand Bernstein */
            SelectObject(dc, GetStockObject(NULL_PEN));
            if (hot && tot > 0) {
                int best[2] = { -1, -1 }, j;
                for (j = 0; j < 3; j++) {
                    if (best[0] < 0 || q->sh[j] > q->sh[best[0]]) {
                        best[1] = best[0];
                        best[0] = j;
                    } else if (best[1] < 0 || q->sh[j] > q->sh[best[1]]) best[1] = j;
                }
                br = CreateSolidBrush(OVS_CREF(mw_mix(kSide[best[0]], MW_STAGE, 0.45f)));
                SelectObject(dc, br);
                Pie(dc, cx - r, cy - r, cx + r, cy + r, cx + r, cy - r, cx - r, cy + r);
                SelectObject(dc, GetStockObject(NULL_BRUSH));
                DeleteObject(br);
                br = CreateSolidBrush(OVS_CREF(mw_mix(kSide[best[1]], MW_STAGE, 0.45f)));
                SelectObject(dc, br);
                Pie(dc, cx - r, cy - r, cx + r, cy + r, cx - r, cy + r, cx + r, cy - r);
                SelectObject(dc, GetStockObject(NULL_BRUSH));
                DeleteObject(br);
            } else {
                br = CreateSolidBrush(OVS_CREF(lead >= 0 ? mw_mix(kSide[lead], MW_STAGE, 0.35f) : 0x232B33u));
                SelectObject(dc, br);
                Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
                SelectObject(dc, GetStockObject(NULL_BRUSH));
                DeleteObject(br);
            }
            pen = mw_pen(hot || q->kind == LMI_K_EMPTY ? MW_AMBER : lead >= 0 ? kSide[lead] : 0x93A0ABu,
                         (hot ? 2.2f : 1.8f) * (float)SS, q->kind == LMI_K_EMPTY);
            SelectObject(dc, pen);
            Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
            SelectObject(dc, GetStockObject(NULL_PEN));
            DeleteObject(pen);
            _snwprintf_s(code, 4, _TRUNCATE, L"%d%c", c->turn, (wchar_t)(L'A' + q->slot - 1));
            rc.left = cx - r * 2;
            rc.right = cx + r * 2;
            rc.top = cy - r;
            rc.bottom = cy + r;
            SetTextColor(dc, OVS_CREF(MW_TEXT));
            if (f) DrawTextW(dc, code, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            k++;
        }
        GdiFlush();
        if (f) {
            SelectObject(dc, fo);
            ovs_font_put(&tmp);
        }
    }
    SelectObject(dc, old_pen);
    SelectObject(dc, old_br);
#undef MX
#undef MY
    /* herunterrechnen (Kastenfilter SS x SS), vormultipliziert mit der Panel-Deckung */
    {
        unsigned y, x, a = (unsigned)(OVS_LP_ALPHA * 255.0f + 0.5f), n = SS * SS;
        for (y = 0; y < H; y++)
            for (x = 0; x < W; x++) {
                unsigned r = 0, g = 0, b = 0, yy, xx;
                for (yy = 0; yy < SS; yy++) {
                    const unsigned *row = s_mcv.bits + (y * SS + yy) * SW + x * SS;
                    for (xx = 0; xx < SS; xx++) {
                        r += (row[xx] >> 16) & 255u;
                        g += (row[xx] >> 8) & 255u;
                        b += row[xx] & 255u;
                    }
                }
                r = r / n * a / 255u;
                g = g / n * a / 255u;
                b = b / n * a / 255u;
                s_map[y * W + x] = (a << 24) | (r << 16) | (g << 8) | b;
            }
    }
    s_mapw = W;
    s_maph = H;
    return 1;
}

static u32 mw_camp_sig(const lmi_camp *c, unsigned W, unsigned H)
{
    const unsigned char *p = (const unsigned char *)c;
    u32 h = 2166136261u ^ W ^ (H << 16);
    size_t i, n = (size_t)((const char *)&c->end - (const char *)c); /* bis vor "end": Countdown aendert die Karte nicht */
    for (i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    p = (const unsigned char *)c->inf;
    n = sizeof(lmi_camp) - (size_t)((const char *)c->inf - (const char *)c);
    for (i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h | 1u;
}

/* W776: Kopfzeile Saison + Runde/Zug mit gemessenen Breiten statt fester Spalte (76 Einheiten): "ROUND 1 · TURN 2/8" ist
 * breiter und wurde vom Namensrechteck ueberdeckt ("...UND 1 · TURN 2/8"). Passen Name und Runde nebeneinander, steht
 * die Runde in ihrer gemessenen Breite rechts und der Name endet davor (Rechtecke ueberlappen nie, Spaltenregel); sonst
 * steht die Runde in einer eigenen Zeile unter dem Namen. Zu langer Name: Auslassung, nie die Runde. Liefert das neue y. */
static float mw_left_title(mw_panel *P, float fy, const lmi_camp *c, float x0, float x1, float y)
{
    wchar_t fmt[64], nm[48], rd[48];
    float nw, rw;
    mw_item *p;
    MultiByteToWideChar(CP_UTF8, 0, c->name, -1, nm, 48);
    mw_lang("ovl.mw_round", fmt, 64);
    _snwprintf_s(rd, 48, _TRUNCATE, fmt, c->round, c->turn, c->turns);
    nw = mw_text_w(P, fy, 0, nm);
    rw = mw_text_w(P, fy, 3, rd) + 2.0f;
    if (x0 + nw + 8.0f + rw <= x1) {
        p = mw_add(P, 0, fy, x0, x1 - rw - 4.0f, y, y + C_L1, OVS_RGB_ACCENT, 0, DT_LEFT | DT_END_ELLIPSIS);
        if (p) wcscpy_s(p->txt, 48, nm);
        p = mw_add(P, 0, fy, x1 - rw, x1, y, y + C_L1, OVS_RGB_DIM, 3, DT_RIGHT);
        if (p) wcscpy_s(p->txt, 48, rd);
        return y + C_L1;
    }
    p = mw_add(P, 0, fy, x0, x1, y, y + C_L1, OVS_RGB_ACCENT, 0, DT_LEFT | DT_END_ELLIPSIS);
    if (p) wcscpy_s(p->txt, 48, nm);
    y += C_L1;
    p = mw_add(P, 0, fy, x0, x1, y, y + C_L2, OVS_RGB_DIM, 3, DT_LEFT | DT_END_ELLIPSIS);
    if (p) wcscpy_s(p->txt, 48, rd);
    return y + C_L2;
}

/* cw = Breite der Flaeche in Einheiten (W557: CW normal, groesser in der grossen Ansicht; Karte = cw - 8), hdr = Kopf
 * mit Saison, Countdown und Einflussbalken (0 = nur die Karte), hpx = feste Panelhoehe in Pixeln (W557b, nur ohne
 * Kopf: Karte senkrecht mittig, gleich hoch wie die Infospalte daneben; 0 = nach Inhalt) */
static int mw_render_left(const mw_snap *sn, float fy, float cw, int hdr, unsigned hpx)
{
    mw_panel *P = &s_cp;
    const lmi_camp *c = &sn->mi.camp;
    wchar_t fmt[64], cd[32];
    char cda[32];
    mw_item *p;
    float y = OVS_LP_PAD, x0 = OVS_LP_PAD + OVS_LP_INSET, x1 = cw - OVS_LP_PAD, bx, mapw = cw - (CW - C_MAPW);
    unsigned mw, mh, w, h, mx, my, yy;
    int k, tot = 0, wars = 0;
    P->ni = 0;
    if (hdr) { /* W557: grosse Ansicht ohne Kopf (Angaben stehen in der Zusammenfassung daneben) */
    /* Zeile 1: Saison, Runde/Zug */
    /* W557b: Name endet vor der Spalte Runde/Zug (x1 - 76), sonst faerbt deren Rechteck das Namensende (Spaltenregel) */
    y = mw_left_title(P, fy, c, x0, x1, y);
    /* Zeile 2: Countdown */
    if (sn->secs >= 0) {
        lmi_countdown(sn->secs, cda, (int)sizeof cda);
        MultiByteToWideChar(CP_UTF8, 0, cda, -1, cd, 32);
        p = mw_add(P, 0, fy, x0, x1, y, y + C_L2, sn->secs > 0 && sn->secs < 3600 ? OVS_RGB_MID : OVS_RGB_TEXT, 1, DT_LEFT);
        if (p) {
            if (sn->secs == 0) mw_lang("ovl.mw_due", p->txt, 48);
            else {
                mw_lang("ovl.mw_ends", fmt, 64);
                _snwprintf_s(p->txt, 48, _TRUNCATE, fmt, cd);
            }
        }
        y += C_L2;
    }
    /* Einflussbalken (Seiten im Krieg; spaetere Seiten nur als graue Marke "RB · T3") */
    for (k = 0; k < 3; k++)
        if (lmi_in_war(c, k)) {
            tot += c->inf[k] > 0 ? c->inf[k] : 0;
            wars++;
        }
    bx = x0;
    for (k = 0; k < 3; k++) {
        float ww;
        if (!lmi_in_war(c, k)) continue;
        ww = tot > 0 ? (x1 - x0 - (float)(3 - wars) * 24.0f) * (float)(c->inf[k] > 0 ? c->inf[k] : 0) / (float)tot : 0.0f;
        if (ww < 0.5f) continue;
        p = mw_add(P, 1, fy, bx, bx + ww - 0.5f, y + 1.0f, y + C_BAR, kSide[k], 0, 0);
        if (p) p->bga = 0.55f;
        p = mw_add(P, 0, fy, bx, bx + ww - 0.5f, y + 1.0f, y + C_BAR, OVS_RGB_TAG_TXT, 2, DT_CENTER);
        if (p) {
            p->bg = mw_mix(kSide[k], OVS_RGB_PANEL, 0.55f);
            p->bga = OVS_LP_ALPHA;
            if (ww >= 34.0f) _snwprintf_s(p->txt, 48, _TRUNCATE, L"%s %d%%", kSideName[k], c->inf[k]);
            else if (ww >= 16.0f) _snwprintf_s(p->txt, 48, _TRUNCATE, L"%d%%", c->inf[k]);
        }
        bx += ww;
    }
    for (k = 0; k < 3; k++) {
        if (lmi_in_war(c, k)) continue;
        p = mw_add(P, 0, fy, bx + 1.0f, bx + 23.0f, y + 1.0f, y + C_BAR, 0x8A9096u, 2, DT_CENTER);
        if (p) {
            _snwprintf_s(p->txt, 48, _TRUNCATE, L"%s T%d", kSideName[k], c->join[k]);
            p->bg = 0x2A3036u;
        }
        bx += 24.0f;
    }
    y += C_BAR + 2.0f;
    }
    w = (unsigned)ovs_px(fy, cw);
    mw = (unsigned)ovs_px(fy, mapw);
    mh = (unsigned)((float)mw * (float)LTG_VB_H / (float)LTG_VB_W + 0.5f);
    mx = (unsigned)ovs_px(fy, (cw - mapw) * 0.5f + 1.0f);
    my = (unsigned)ovs_px(fy, y);
    h = my + mh + (unsigned)ovs_px(fy, OVS_LP_PAD);
    if (!hdr && hpx >= mh + 2u) { /* W557b: feste Hoehe, Karte mittig */
        my = (hpx - mh) / 2u;
        h = hpx;
    }
    if (!mw_compose(P, fy, w, h)) return 0;
    {
        u32 sig = mw_camp_sig(c, mw, mh);
        if (sig != s_map_sig || !s_map || s_mapw != mw || s_maph != mh) {
            DWORD t0 = GetTickCount();
            if (!mw_render_map(c, mw, mh)) return 0;
            s_map_sig = sig;
            HLOG_I("LOCMENU: Kampagnenkarte gezeichnet %ux%u in %lu ms (Zug %d)", mw, mh, GetTickCount() - t0, c->turn);
        }
    }
    if (mx + mw > w) return 0;
    for (yy = 0; yy < mh && my + yy < h; yy++) memcpy(P->pm + (my + yy) * w + mx, s_map + yy * mw, (size_t)mw * 4u);
    return 1;
}

/* ------------------------------------------------------------------ W557: Zusammenfassung (nur CONNECTION TYPE) */
#define SUM_W_MAX 240.0f /* W557b: hoechstens so breit (breiter endet die Gruppe frueher statt die Spalte zu dehnen);
                          * W557c: 240, damit der kleinere Block in 4:3 wieder buendig mit der Hilfezeile endet */
#define SUM_COLGAP 6.0f  /* W557b: Abstand Beschriftung - Wertespalte (Einheiten) */

typedef struct mw_srow {
    wchar_t lab[48], val[24];
    unsigned lcol, vcol;
    int side;  /* 1..3 = Farbmarke der Seite vor der Beschriftung (Einfluss), 0 = keine */
    float ma;  /* Deckung der Farbmarke */
} mw_srow;

/* W557b: Zeile mit Beschriftung links und Wert rechts in getrennten Rechtecken. Die Farbe gilt je Rechteck - vorher
 * ueberlappten Beschriftungs- und Wertespalte (SUM_XV - 30 .. SUM_XV - 2), "Contested sectors" lief hinein und wurde
 * dort in der Wertefarbe gezeichnet. Jetzt endet die Beschriftung SUM_COLGAP vor der gemessenen Wertespalte; was
 * nicht passt, kuerzt DT_END_ELLIPSIS. */
static void mw_sum_row(mw_panel *P, float fy, float y, float lh, float x0, float xv, float x1, const mw_srow *r)
{
    float xl = x0;
    mw_item *p;
    if (r->side > 0) {
        p = mw_add(P, 1, fy, x0, x0 + 6.0f, y + lh * 0.5f - 3.0f, y + lh * 0.5f + 3.0f, kSide[r->side - 1], 0, 0);
        if (p) p->bga = r->ma;
        xl = x0 + 10.0f;
    }
    p = mw_add(P, 0, fy, xl, xv - SUM_COLGAP, y, y + lh, r->lcol, 1, DT_LEFT | DT_END_ELLIPSIS);
    if (p) wcscpy_s(p->txt, 48, r->lab);
    p = mw_add(P, 0, fy, xv, x1, y, y + lh, r->vcol, 3, DT_RIGHT);
    if (p) wcscpy_s(p->txt, 48, r->val);
}

/* Kampagne (Saison, Runde/Zug, Zugende, Einfluss, umkaempfte Sektoren, Gefechte im Zug) und Lage online (wartende
 * Spieler, Zahl der offenen Lobbys, Quick Matches, Kampagnenraeume) - nur Werte aus der menu_info-Antwort.
 * W557b: wpx/hpx = Panelgroesse in Pixeln (hpx 0 = nach Inhalt; mit hpx steht "Jetzt online" unten buendig, damit
 * die Spalte gleich hoch wie die Karte ist). wpx 0 = nur messen: *natw = noetige Breite in Einheiten (Beschriftung +
 * Abstand + Wertespalte, Runde/Zug, Zugende, Kopf), nichts zeichnen. */
static int mw_render_sum(const mw_snap *sn, float fy, unsigned wpx, unsigned hpx, float *natw)
{
    static const char *const kBk[LMI_BLOCKS] = { "ovl.mw_s_sl", "ovl.mw_s_qm", "ovl.mw_s_cr" };
    static const unsigned kBit[LMI_BLOCKS] = { LW_C_SL, LW_C_QM, LW_C_CR };
    mw_panel *P = &s_sp;
    const lmi_camp *c = &sn->mi.camp;
    const int camp = sn->mi.camp_state > 0;
    mw_srow cr[5], orow[1 + LMI_BLOCKS];
    wchar_t name[48], round[48], cdl[48], onl[48], fmt[64], cd[32];
    char cda[32];
    unsigned cdcol = OVS_RGB_TEXT, h;
    float x0 = OVS_LP_PAD + OVS_LP_INSET, x1, xv, labw = 0.0f, valw = 0.0f, need, y, ho, yon, t, lh;
    int k, nc = 0, no = 1, wait = 0, cont = 0, bat = 0;
    mw_item *p;
    memset(cr, 0, sizeof cr);
    memset(orow, 0, sizeof orow);
    name[0] = round[0] = cdl[0] = 0;
    P->ni = 0;
    if (camp) {
        MultiByteToWideChar(CP_UTF8, 0, c->name, -1, name, 48);
        mw_lang("ovl.mw_round", fmt, 64);
        _snwprintf_s(round, 48, _TRUNCATE, fmt, c->round, c->turn, c->turns);
        if (sn->secs >= 0) {
            lmi_countdown(sn->secs, cda, (int)sizeof cda);
            MultiByteToWideChar(CP_UTF8, 0, cda, -1, cd, 32);
            cdcol = sn->secs > 0 && sn->secs < 3600 ? OVS_RGB_MID : OVS_RGB_TEXT;
            if (sn->secs == 0) mw_lang("ovl.mw_due", cdl, 48);
            else {
                mw_lang("ovl.mw_ends", fmt, 64);
                _snwprintf_s(cdl, 48, _TRUNCATE, fmt, cd);
            }
        }
        for (k = 0; k < 3; k++) { /* Einfluss je Seite: Farbmarke, Name, Prozent bzw. Eintrittszug */
            int war = lmi_in_war(c, k);
            mw_srow *r = &cr[nc++];
            wcscpy_s(r->lab, 48, kSideName[k]);
            if (war) _snwprintf_s(r->val, 24, _TRUNCATE, L"%d%%", c->inf[k]);
            else _snwprintf_s(r->val, 24, _TRUNCATE, L"T%d", c->join[k]);
            r->lcol = r->vcol = war ? OVS_RGB_TEXT : 0x8A9096u;
            r->side = k + 1;
            r->ma = war ? 0.9f : 0.35f;
        }
        for (k = 0; k < c->nsec && k < LMI_SECTORS; k++) {
            cont += c->sec[k].kind == LMI_K_CONTESTED;
            bat += c->sec[k].battles > 0 ? c->sec[k].battles : 0;
        }
        mw_lang("ovl.mw_s_contested", cr[nc].lab, 48);
        _snwprintf_s(cr[nc].val, 24, _TRUNCATE, L"%d/%d", cont, c->nsec);
        cr[nc].lcol = OVS_RGB_DIM;
        cr[nc++].vcol = cont > 0 ? MW_AMBER : OVS_RGB_TEXT;
        mw_lang("ovl.mw_s_battles", cr[nc].lab, 48);
        _snwprintf_s(cr[nc].val, 24, _TRUNCATE, L"%d", bat);
        cr[nc].lcol = OVS_RGB_DIM;
        cr[nc++].vcol = OVS_RGB_TEXT;
    }
    mw_lang("ovl.mw_s_online", onl, 48);
    for (k = 0; k < LMI_BLOCKS; k++) /* W860: nur Bloecke der Seite (online ohne System Link) */
        if (sn->content & kBit[k]) wait += sn->mi.b[k].wait;
    mw_lang("ovl.mw_s_waiting", orow[0].lab, 48);
    _snwprintf_s(orow[0].val, 24, _TRUNCATE, L"%d", wait);
    orow[0].lcol = OVS_RGB_DIM;
    orow[0].vcol = wait > 0 ? OVS_RGB_ACCENT : OVS_RGB_TEXT;
    for (k = 0; k < LMI_BLOCKS; k++) {
        if (!(sn->content & kBit[k])) continue; /* W860 */
        mw_lang(kBk[k], orow[no].lab, 48);
        _snwprintf_s(orow[no].val, 24, _TRUNCATE, L"%d", sn->mi.b[k].n);
        orow[no].lcol = OVS_RGB_DIM;
        orow[no].vcol = sn->mi.b[k].n > 0 ? OVS_RGB_TEXT : 0x7A8088u;
        no++;
    }
    /* W557b: Spalten messen (Beschriftung mit Zeilenschrift, Werte mit der kleinen fetten Schrift) */
    for (k = 0; k < nc + no; k++) {
        const mw_srow *r = k < nc ? &cr[k] : &orow[k - nc];
        t = mw_text_w(P, fy, 1, r->lab) + (r->side > 0 ? 10.0f : 0.0f);
        if (t > labw) labw = t;
        t = mw_text_w(P, fy, 3, r->val);
        if (t > valw) valw = t;
    }
    valw += 1.0f;
    need = labw + SUM_COLGAP + valw;
    t = mw_text_w(P, fy, 3, round);
    if (t > need) need = t;
    t = mw_text_w(P, fy, 1, cdl);
    if (t > need) need = t;
    t = mw_text_w(P, fy, 0, onl);
    if (t > need) need = t;
    need += x0 + OVS_LP_PAD + 1.0f;
    if (natw) *natw = need;
    if (!wpx) return 1;
    x1 = (float)wpx / fy - OVS_LP_PAD;
    /* mit fester Hoehe: Zeilen gleichmaessig etwas hoeher (hoechstens 1,5-fach), Rest unten */
    lh = OVS_LP_LH;
    if (hpx) {
        int rows = (camp ? 1 + (cdl[0] ? 1 : 0) + nc : 0) + no;
        float nat = 2.0f * OVS_LP_PAD + (camp ? 2.0f : 1.0f) * OVS_LP_HEAD + (float)rows * OVS_LP_LH +
                    (camp ? R_GAP + 2.0f : 0.0f);
        float ex = (float)hpx / fy - nat;
        if (ex > 0.0f) lh += ex / (float)rows;
        if (lh > 1.5f * OVS_LP_LH) lh = 1.5f * OVS_LP_LH;
    }
    ho = OVS_LP_HEAD + (float)no * lh;
    xv = x1 - valw;
    y = OVS_LP_PAD;
    if (camp) {
        p = mw_add(P, 0, fy, x0, x1, y, y + OVS_LP_HEAD - 1.0f, OVS_RGB_ACCENT, 0, DT_LEFT | DT_END_ELLIPSIS);
        if (p) wcscpy_s(p->txt, 48, name);
        p = mw_add(P, 1, fy, x0, x1, y + OVS_LP_HEAD - 1.5f, y + OVS_LP_HEAD - 1.0f, OVS_RGB_ACCENT, 0, 0);
        if (p) p->bga = 0.35f;
        y += OVS_LP_HEAD;
        p = mw_add(P, 0, fy, x0, x1, y, y + lh, OVS_RGB_TEXT, 3, DT_LEFT | DT_END_ELLIPSIS);
        if (p) wcscpy_s(p->txt, 48, round);
        y += lh;
        if (cdl[0]) {
            p = mw_add(P, 0, fy, x0, x1, y, y + lh, cdcol, 1, DT_LEFT | DT_END_ELLIPSIS);
            if (p) wcscpy_s(p->txt, 48, cdl);
            y += lh;
        }
        for (k = 0; k < nc; k++) {
            mw_sum_row(P, fy, y, lh, x0, xv, x1, &cr[k]);
            y += lh;
        }
        y += R_GAP + 2.0f;
    }
    /* mit fester Hoehe: "Jetzt online" unten buendig (Spalte so hoch wie die Karte) */
    yon = hpx ? (float)hpx / fy - OVS_LP_PAD - ho : y;
    if (yon > y) y = yon;
    p = mw_add(P, 0, fy, x0, x1, y, y + OVS_LP_HEAD - 1.0f, OVS_RGB_ACCENT, 0, DT_LEFT | DT_END_ELLIPSIS);
    if (p) wcscpy_s(p->txt, 48, onl);
    p = mw_add(P, 1, fy, x0, x1, y + OVS_LP_HEAD - 1.5f, y + OVS_LP_HEAD - 1.0f, OVS_RGB_ACCENT, 0, 0);
    if (p) p->bga = 0.35f;
    y += OVS_LP_HEAD;
    for (k = 0; k < no; k++) {
        mw_sum_row(P, fy, y, lh, x0, xv, x1, &orow[k]);
        y += lh;
    }
    y += OVS_LP_PAD;
    h = (unsigned)ovs_px(fy, y);
    if (hpx > h) h = hpx;
    return mw_compose(P, fy, wpx, h);
}

/* W557b: noetige Hoehe der Zusammenfassung in Einheiten (ohne festes Mass) */
static float mw_sum_h(const mw_snap *sn)
{
    int k, no = 1;
    float h;
    for (k = 0; k < LMI_BLOCKS; k++) no += (sn->content & (LW_C_SL << k)) != 0u; /* W860: Zeilen wie mw_render_sum */
    h = OVS_LP_PAD + OVS_LP_HEAD + (float)no * OVS_LP_LH + OVS_LP_PAD;
    if (sn->mi.camp_state > 0)
        h += OVS_LP_HEAD + OVS_LP_LH + (sn->secs >= 0 ? OVS_LP_LH : 0.0f) + 5.0f * OVS_LP_LH + R_GAP + 2.0f;
    return h;
}

/* ------------------------------------------------------------------ Zeichnen (Render-Thread, unter ctx_lock) */
static u32 s_shot_t;

/* W557: Menuerahmen des Spiels, vermessen in eigenen Bildern (Laeufe s169 16:9 1920x1080 und k1 4:3 640x480, mit
 * loc_ui2d_xform W546): x als Anteil der Spielbox-Breite (in 4:3 und 16:9 gleich: Linien 50/640 bzw. 152/1920 und
 * 589/640 bzw. 1768/1920), y in 480 Einheiten der Box-Hoehe. Rahmen unten y 407, BACK/SELECT-Hinweis bis y 88,
 * Menuezeilen ab y 87 im Abstand 28 (CONNECTION TYPE: 3 Zeilen bis y 171), Hilfezeile y 410..440 unter dem Rahmen.
 * W557b: nachgemessen in den W557-Bildern (16:9 1920x1080, 4:3 1440x1080): Menuepunkte und Hilfezeile beginnen links
 * vor der Rahmenlinie bei 86/1920 bzw. 65/1440 der Box-Breite (beide 0,0448) und die Hilfezeile endet gespiegelt bei
 * 1834/1920 bzw. 1375/1440 (0,9552). Menuezeilen oben y 86,7 (195/2,25), Abstand 28, Zeile 22,2 hoch, Luecke 5,8
 * (dritte Zeile endet bei y 164,9 = 371 px); BACK/SELECT endet bei y 85,8; Rahmenlinie unten y 407,6 (917 px). */
#define MF_Y1 407.6f
#define MI_X0 0.0448f       /* W557b: linke Kante der Menuepunkte (= Hilfezeile), ueberlappt die Rahmenlinie */
#define MI_X1 0.9552f       /* W557b: rechte Kante der Hilfezeile (gespiegelt), rechte Kante der Lobby-Liste */
#define MI_TOP 86.7f        /* W557b: Oberkante der ersten Menuezeile (direkt unter BACK/SELECT) */
#define MI_PITCH 28.0f      /* Zeilenabstand der Menuepunkte */
#define MI_ROW_H 22.2f      /* Hoehe einer Menuezeile */
#define MI_GAP (MI_PITCH - MI_ROW_H) /* Luecke zwischen zwei Menuezeilen: auch Abstand der Flaechen untereinander */
#define C_BIG_MAX 400.0f    /* W557b: Karte bis zur vollen Hoehe der freien Flaeche */
/* W557c (Nutzer 28.11.: "etwas kleiner die Mitte, etwas Abstand zum Menue, ist schon sehr gedrungen"): Luft um den
 * Kartenblock - oben eine volle Menuezeile unter LOAD REPLAY (statt einer Luecke), unten eine halbe Menuezeile ueber
 * der Rahmenlinie, rechts dieselbe halbe Zeile zur Lobby-Liste. Block 200,7 statt 231 Einheiten hoch, Karte ~337. */
#define BLK_TOP_GAP MI_PITCH        /* Abstand LOAD REPLAY -> Kartenblock */
#define BLK_BOT_GAP (MI_PITCH / 2.0f) /* Abstand Kartenblock -> Rahmenlinie unten */
#define BLK_LIST_GAP (MI_PITCH / 2.0f) /* Abstand Infospalte -> Lobby-Liste (beide im Rahmen) */

/* Anteil der Box-Breite (+ Einheiten nach innen, fy Pixel je Einheit) -> Backbuffer-Pixel; y in 480 Einheiten */
static float mw_ux(unsigned bx, unsigned bw, float frac, float units, float fy)
{
    return (float)bx + (float)bw * frac + units * fy;
}

static float mw_uy(unsigned by, unsigned bh, float y)
{
    return (float)by + (float)bh * y / 480.0f;
}

static void mw_place_draw(mw_panel *P, ID3D11RenderTargetView *rtv, int save)
{
    if (save) sb_ovl_save_take(&P->save, rtv, P->ox, P->oy, P->w, P->h);
    sb_ovl_quad(rtv, P->tx.srv, P->ox, P->oy, P->w, P->h);
}

/* W557 (Nutzer 28.11., Skizze): CONNECTION TYPE - die freie Flaeche links unten unter den drei Menuepunkten traegt
 * eine grosse Kampagnenkarte (nur Karte), rechts daneben die Zusammenfassung (Kampagne + Lage online).
 * W557b (Nutzer 28.11.: "buendiger", Karte darf ueber die weisse Linie lappen wie die Menuepunkte, nichts ueberdecken):
 * - Kartenblock (Karte + Infospalte) beginnt an der linken Kante der Menuepunkte (MI_X0), oben BLK_TOP_GAP unter
 *   LOAD REPLAY, unten BLK_BOT_GAP ueber der Rahmenlinie (W557c); Karte und Infospalte gleich hoch, dazwischen
 *   dieselbe Luecke. Die Karte nutzt die volle Hoehe, die Infospalte fuellt die Breite bis zur Lobby-Liste bzw. bis
 *   MI_X1 (hoechstens SUM_W_MAX).
 * - Lobby-Liste im Rahmen rechts buendig mit MI_X1 (wie die Hilfezeile, ueber die rechte Rahmenlinie), oben buendig
 *   mit der ersten Menuezeile (direkt unter BACK/SELECT), aber nur, wenn die Karte daneben in voller Hoehe bleibt
 *   (16:9). Sonst (4:3) im rechten Seitenbalken (W508), sonst entfaellt sie (Zahlen stehen in der Infospalte).
 * Titelbalken, BACK/SELECT, Menuepunkte, Rahmenecken und Hilfezeile bleiben frei. */
static void mw_draw_big(const mw_snap *sn, ID3D11RenderTargetView *rtv, int save, unsigned bx, unsigned by, unsigned bw,
                        unsigned bh, float fy, float fyr, unsigned margin, unsigned step, int rbar, u32 box)
{
    unsigned lx0 = (unsigned)(mw_ux(bx, bw, MI_X0, 0.0f, fy) + 0.5f), rx1 = (unsigned)(mw_ux(bx, bw, MI_X1, 0.0f, fy) + 0.5f);
    /* W557c; W860: unter der letzten Menuezeile (2 Zeilen mit Netzweg-Filter) */
    float yrow = MI_TOP + (float)((sn->crows > 0 ? sn->crows : LNM_ROWS) - 1) * MI_PITCH + MI_ROW_H;
    unsigned ytop = (unsigned)(mw_uy(by, bh, yrow + BLK_TOP_GAP) + 0.5f);
    unsigned ybot = (unsigned)(mw_uy(by, bh, MF_Y1 - BLK_BOT_GAP) + 0.5f);                              /* W557c */
    unsigned gap = (unsigned)((float)bh * MI_GAP / 480.0f + 0.5f), gh, rlim = rx1, sx, sw, smin, smax, cpw_full = 0, lw;
    unsigned lgap = (unsigned)((float)bh * BLK_LIST_GAP / 480.0f + 0.5f); /* W557c: Luft zur Lobby-Liste */
    int list = 0, have_map = 0, camp = sn->mi.camp_state > 0;
    float natw = 0.0f, mapw = 0.0f, fl = fy;
    u32 key;
    if (ybot <= ytop + 32u || rx1 <= lx0 + 64u) return;
    gh = ybot - ytop;
    if ((float)gh < mw_sum_h(sn) * fy) return; /* Infospalte passt nicht in die freie Flaeche */
    mw_render_sum(sn, fy, 0u, 0u, &natw); /* nur messen */
    smin = (unsigned)ovs_px(fy, natw);
    smax = (unsigned)ovs_px(fy, SUM_W_MAX);
    if (smax < smin) smax = smin;
    if (camp) { /* Karte in voller Hoehe der Flaeche */
        mapw = ((float)gh / fy - 2.0f * OVS_LP_PAD) * (float)LTG_VB_W / (float)LTG_VB_H;
        if (mapw > C_BIG_MAX) mapw = C_BIG_MAX;
        mapw = (float)(int)mapw;
        cpw_full = (unsigned)ovs_px(fy, mapw + (CW - C_MAPW)) + gap;
    }
    /* Lobby-Liste: im Rahmen nur, wenn die Karte daneben in voller Hoehe und die Infospalte mit ihrer Mindestbreite
     * bleiben; sonst im rechten Seitenbalken (Lage W541) */
    lw = (unsigned)ovs_px(fy, RW);
    if (rx1 > lx0 + lw + lgap && lx0 + cpw_full + smin <= rx1 - lw - lgap) {
        list = 2;
        fl = fy;
    } else if (rbar) {
        list = 1;
        fl = fyr;
    }
    if (list) {
        key = box ^ (u32)(fl * 1000.0f) << 8 ^ (list == 2 ? 0xF2u : 0xB1u);
        if (sn->gen != s_rp.gen || key != s_rp.box || !s_rp.pm) {
            s_rp.have = mw_render_right(sn, fl);
            s_rp.gen = sn->gen;
            s_rp.box = key;
        }
        if (!s_rp.have || !mw_upload(&s_rp) || s_rp.w + margin > g_bb_w || s_rp.h + 2u * margin > g_bb_h) list = 0;
    }
    if (list == 2) rlim = rx1 - s_rp.w - lgap;
    if (camp) { /* Breite bis zur Infospalte mit Mindestbreite, hoechstens volle Hoehe */
        float aw = rlim > lx0 + gap + smin ? (float)(rlim - lx0 - gap - smin) / fy - (CW - C_MAPW) : 0.0f;
        if (aw < mapw) mapw = (float)(int)aw;
        if (mapw >= C_MAPW) {
            u32 boxl = box ^ (u32)(mapw * 10.0f) << 16 ^ gh << 4 ^ 0xB16u;
            if (sn->gen != s_cp.gen || boxl != s_cp.box || !s_cp.pm) {
                s_cp.have = mw_render_left(sn, fy, mapw + (CW - C_MAPW), 0, gh);
                s_cp.gen = sn->gen;
                s_cp.box = boxl;
            }
            have_map = s_cp.have && mw_upload(&s_cp);
        }
    }
    if (!have_map) {
        s_cp.have = 0;
        s_cp.box = 0;
    }
    /* Infospalte: rechts neben der Karte bis zur Grenze (Lobby-Liste bzw. MI_X1), gleich hoch wie die Karte */
    sx = have_map ? lx0 + s_cp.w + gap : lx0;
    if (rlim <= sx + smin) return;
    sw = rlim - sx;
    if (sw > smax) sw = smax;
    key = box ^ sw << 12 ^ gh ^ 0x5A5u;
    if (!s_sp.pm || sn->gen != s_sp.gen || key != s_sp.box) {
        s_sp.have = mw_render_sum(sn, fy, sw, gh, NULL);
        s_sp.gen = sn->gen;
        s_sp.box = key;
    }
    if (!s_sp.have || !mw_upload(&s_sp)) return;
    /* Gruppe als eine Flaeche anmelden (ein Eintrag je Slot im Belegungsplan) */
    {
        unsigned gw = sx + s_sp.w - lx0, hh = have_map && s_cp.h > s_sp.h ? s_cp.h : s_sp.h;
        if (sx + s_sp.w <= rlim && ytop + hh <= ybot + 1u && !ovs_layout_hits(OVS_SLOT_CAMPMAP, lx0, ytop, gw, hh)) {
            ovs_layout_claim(OVS_SLOT_CAMPMAP, lx0, ytop, gw, hh);
            if (have_map) {
                s_cp.ox = lx0;
                s_cp.oy = ytop;
                mw_place_draw(&s_cp, rtv, save);
            }
            s_sp.ox = sx;
            s_sp.oy = ytop;
            mw_place_draw(&s_sp, rtv, save);
        }
    }
    if (list) { /* Lobby-Liste: Balken (Lage W541) bzw. im Rahmen oben rechts */
        unsigned ylim;
        if (list == 1) {
            s_rp.ox = g_bb_w - margin - s_rp.w;
            s_rp.oy = g_bb_h * 2u / 5u > s_rp.h / 2u ? g_bb_h * 2u / 5u - s_rp.h / 2u : margin;
            if (s_rp.oy < margin) s_rp.oy = margin;
            if (s_rp.oy + s_rp.h + margin > g_bb_h) s_rp.oy = g_bb_h - margin - s_rp.h;
            ylim = g_bb_h - margin;
        } else {
            s_rp.ox = rx1 - s_rp.w;
            s_rp.oy = (unsigned)(mw_uy(by, bh, MI_TOP) + 0.5f);
            ylim = ybot;
        }
        while (ovs_layout_hits(OVS_SLOT_LOBBYWIDGET, s_rp.ox, s_rp.oy, s_rp.w, s_rp.h) && s_rp.oy + s_rp.h + step <= ylim)
            s_rp.oy += step;
        if (s_rp.oy + s_rp.h <= ylim && !ovs_layout_hits(OVS_SLOT_LOBBYWIDGET, s_rp.ox, s_rp.oy, s_rp.w, s_rp.h)) {
            ovs_layout_claim(OVS_SLOT_LOBBYWIDGET, s_rp.ox, s_rp.oy, s_rp.w, s_rp.h);
            mw_place_draw(&s_rp, rtv, save);
        }
    }
}

void lmw_draw(ID3D11RenderTargetView *rtv, int save)
{
    unsigned bx, by, bw, bh, margin, step;
    float fy, fu, fyl, fyr;
    mw_snap sn;
    u32 box, boxl, boxr;
    int changed = 0, lbar = 0, rbar = 0, big;
    if (!lmw_visible() || !rtv || !g_dev || !g_ctx || !g_bb_w || !g_bb_h) return;
    ovs_loc_box(&bx, &by, &bw, &bh);
    if (bw < 64u || bh < 48u) return;
    fy = fyl = fyr = (float)bh / 480.0f;
    fu = ovs_scale_ui(bh);
    margin = (unsigned)ovs_px(fu, OVS_MARGIN);
    step = (unsigned)ovs_px(fu, OVS_LP_GAP);
    if (sb_aspect_side_bars()) {
        /* W508-Regel: Seitenbalken breit genug -> Flaeche in den Balken; bei knappem Balken darf die Schrift bis auf die
         * Standardgroesse (Faktor 2 = 1080p) schrumpfen, nie darunter */
        float fmin = fy < 2.0f ? fy : 2.0f;
        unsigned lw = bx, rw = g_bb_w > bx + bw ? g_bb_w - bx - bw : 0u;
        if ((float)lw >= CW * fy + 2.0f * (float)margin) lbar = 1;
        else if (lw > 2u * margin && (float)(lw - 2u * margin) / CW >= fmin) {
            fyl = (float)(lw - 2u * margin) / CW;
            lbar = 1;
        }
        if ((float)rw >= RW * fy + 2.0f * (float)margin) rbar = 1;
        else if (rw > 2u * margin && (float)(rw - 2u * margin) / RW >= fmin) {
            fyr = (float)(rw - 2u * margin) / RW;
            rbar = 1;
        }
    }
    box = (u32)bw * 7919u + (u32)bh * 31u + (u32)bx * 3u + (u32)by + (u32)g_bb_w * 131u + ovs_theme_serial() * 0x9E3779B1u; /* W564: Skin-Wechsel -> neu zeichnen */
    boxl = box ^ (u32)(fyl * 1000.0f) << 8;
    boxr = box ^ (u32)(fyr * 1000.0f) << 8;
    AcquireSRWLockShared(&s_lock);
    sn = s_snap;
    ReleaseSRWLockShared(&s_lock);
    if ((g_cfg.loc_menu_overview_test == 1 || g_cfg.loc_menu_overview_test == 3) && s_shot_n < 12) { /* W790: 3 */ /* TEST: je Seite 2 s nach dem Wechsel, sonst alle 12 s */
        static int s_shot_scr = -1;
        static u32 s_scr_t;
        (void)changed;
        if (sn.scr != s_shot_scr) {
            s_shot_scr = sn.scr;
            s_scr_t = GetTickCount() | 1u;
        }
        if ((s_scr_t && GetTickCount() - s_scr_t > 2000u) || (s_shot_t && GetTickCount() - s_shot_t > 12000u)) {
            s_scr_t = 0;
            s_shot_t = GetTickCount() | 1u;
            InterlockedExchange(&s_shot_req, 1);
        }
    }
    big = (sn.content & LW_C_BIG) != 0u;
    if (big) { /* W557: CONNECTION TYPE - grosse Karte, Zusammenfassung, Lobby-Liste nur mit Platz */
        mw_draw_big(&sn, rtv, save, bx, by, bw, bh, fy, fyr, margin, step, rbar, box);
        return;
    }
    s_sp.have = 0;
    if (sn.gen != s_rp.gen || boxr != s_rp.box || !s_rp.pm) { /* W557b: erst hier (CONNECTION TYPE waehlt selbst) */
        s_rp.have = mw_render_right(&sn, fyr);
        s_rp.gen = sn.gen;
        s_rp.box = boxr;
        changed = 1;
    }
    /* rechts: Lobby-Uebersicht wie das Widget W460 (Mitte bei 2/5 der Hoehe, weicht Anmeldungen nach unten aus);
     * W557: nur die Bloecke der Seite (System Link sl, Mission Play qm, Kampagne cr) */
    if (s_rp.have && mw_upload(&s_rp) && s_rp.w + margin <= g_bb_w && s_rp.h + 2u * margin <= g_bb_h) {
        s_rp.ox = g_bb_w - margin - s_rp.w;
        s_rp.oy = g_bb_h * 2u / 5u > s_rp.h / 2u ? g_bb_h * 2u / 5u - s_rp.h / 2u : margin;
        if (s_rp.oy < margin) s_rp.oy = margin;
        if (s_rp.oy + s_rp.h + margin > g_bb_h) s_rp.oy = g_bb_h - margin - s_rp.h;
        while (ovs_layout_hits(OVS_SLOT_LOBBYWIDGET, s_rp.ox, s_rp.oy, s_rp.w, s_rp.h) && s_rp.oy + s_rp.h + margin + step <= g_bb_h)
            s_rp.oy += step;
        if (s_rp.oy + s_rp.h <= g_bb_h && !ovs_layout_hits(OVS_SLOT_LOBBYWIDGET, s_rp.ox, s_rp.oy, s_rp.w, s_rp.h)) {
            ovs_layout_claim(OVS_SLOT_LOBBYWIDGET, s_rp.ox, s_rp.oy, s_rp.w, s_rp.h);
            mw_place_draw(&s_rp, rtv, save);
        }
    }
    /* links: Kampagnenkarte (nur Seiten mit LW_C_MAP) - im linken Seitenbalken (W508), sonst unten links in der
     * Spielbox ueber der Hilfezeile (Lage W541) */
    if ((sn.content & LW_C_MAP) && sn.mi.camp_state > 0) {
        boxl = box ^ (u32)(fyl * 1000.0f) << 8 ^ 0x51u;
        if (sn.gen != s_cp.gen || boxl != s_cp.box || !s_cp.pm) {
            s_cp.have = mw_render_left(&sn, fyl, CW, 1, 0u);
            s_cp.gen = sn.gen;
            s_cp.box = boxl;
        }
    } else {
        s_cp.have = 0;
        s_cp.box = 0;
    }
    if (s_cp.have && mw_upload(&s_cp)) {
        int ok = 0;
        unsigned y = 0;
        if (lbar && bx >= s_cp.w + 2u * margin)
            ok = ovs_layout_place_col(OVS_SLOT_CAMPMAP, bx - margin - s_cp.w, s_cp.w, s_cp.h, margin, step, &y);
        if (ok) {
            s_cp.ox = bx - margin - s_cp.w; /* im linken Balken, an der Bildkante */
            s_cp.oy = y;
        } else {
            unsigned bot = by + (unsigned)((float)bh * 408.0f / 480.0f);
            /* W546 (#137): Menuerahmen links bei x = 24 im 640er-Menue; er liegt wie auf der Xbox bei
             * (24 * 2,0475 + 64,8) / 2 = 57 von 720 Einheiten */
            s_cp.ox = bx + (unsigned)((float)bw * (57.0f / 720.0f));
            s_cp.oy = bot > s_cp.h ? bot - s_cp.h : 0u;
            ok = s_cp.ox + s_cp.w <= g_bb_w && s_cp.oy + s_cp.h <= g_bb_h &&
                 !ovs_layout_hits(OVS_SLOT_CAMPMAP, s_cp.ox, s_cp.oy, s_cp.w, s_cp.h);
            if (ok) ovs_layout_claim(OVS_SLOT_CAMPMAP, s_cp.ox, s_cp.oy, s_cp.w, s_cp.h);
        }
        if (ok) mw_place_draw(&s_cp, rtv, save);
    }
}

void lmw_restore(void)
{
    if (!s_rp.save.saved && !s_cp.save.saved && !s_sp.save.saved) return;
    sb_ctx_enter();
    if (s_rp.save.saved) sb_ovl_save_put(&s_rp.save);
    if (s_cp.save.saved) sb_ovl_save_put(&s_cp.save);
    if (s_sp.save.saved) sb_ovl_save_put(&s_sp.save);
    sb_ctx_leave();
}

int lmw_shot_due(char *name, unsigned cap)
{
    if (!s_shot_req || !name || cap < 16u) return 0;
    InterlockedExchange(&s_shot_req, 0);
    _snprintf_s(name, cap, _TRUNCATE, "w541_overview_%02ld", InterlockedIncrement(&s_shot_n));
    return 1;
}
