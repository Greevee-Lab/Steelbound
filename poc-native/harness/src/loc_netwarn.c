/* loc_netwarn.c - W726 NET-INDICATOR: Netz-Hinweis im Spiel (Beschreibung in loc_netwarn.h, Regeln in
 * loc_netwarn_rule.h). Zeichnung wie das Lobby-Infopanel (W453/W467): GDI-Text in eine kleine Textur im LoC-Panel-Look,
 * ein Quad nach Clip/Video/F11-Bild, Bereich gesichert. Keine Eingriffe ins Spiel, keine Eingaben. */
#include "render_int.h"
#include "sb_overlay.h"
#include "overlay_style.h"
#include "sb_lang.h"
#include "loc_net.h"
#include "loc_rollback.h"
#include "loc_netpanel.h"
#include "loc_netwarn.h"
#include "loc_netwarn_rule.h"
#include "hlog.h"
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef uint32_t u32;

#define NW_COLS 96
#define NW_SAMPLE_MS 250u    /* Abtastung 4x/s (Ein-/Ausblenden in ~4 Stufen) */
#define NW_MATCH_ALPHA 0.88f /* im Match etwas durchscheinend (unaufdringlich) */
#define NW_TOP_F 0.022f      /* Match: Oberkante knapp unter dem oberen Rand des Spielbilds (Anteil der Bildhoehe) */

/* ------------------------------------------------------------------ Zeilen (Spiel-Thread -> Render-Thread) */
typedef struct nw_snap {
    int n;
    wchar_t row[LNW_LINES][NW_COLS];
    unsigned col[LNW_LINES];
    int bars[LNW_LINES];           /* Symbol: gefuellte Balken 0..3 */
    unsigned char a[LNW_LINES];    /* Deckung 0..255 (Ein-/Ausblenden) */
    int match;                     /* Platz: 1 = Match (oben mittig im Spielbild), 0 = Lobby/Menue (unten rechts) */
    u32 t, gen;
} nw_snap;

static SRWLOCK s_lock = SRWLOCK_INIT;
static nw_snap s_snap;
static volatile LONG s_shot_req, s_shot_n;

static void nw_lw(const char *key, wchar_t *o, int cap)
{
    if (sb_lang_w(key, o, cap) != 0) o[0] = 0;
}

/* Pilotname der Zeile (Form wie Infopanel), leer = unbekannt */
static void nw_pilot(const lnw_msg *m, const lnw_in *in, char names[][24], wchar_t *o, int cap)
{
    int i;
    o[0] = 0;
    for (i = 0; i < in->npeer; i++)
        if (in->p[i].id == m->id && names[i][0]) loc_netpanel_name(names[i], o, cap);
}

/* Zeile bauen. Drei Formen je Art: "<Pilot>: ...", eigene Verbindung ("Your connection: ..."/eigener Satz) und neutral
 * ohne Namen (nicht zuordenbar oder kein Name bekannt - nie geraten). */
static void nw_line(nw_snap *s, const lnw_msg *m, const lnw_in *in, char names[][24])
{
    static const struct { const char *peer, *self, *anon; int sub_self; } kKey[LNW_K_N] = {
        { NULL, NULL, NULL, 0 },
        { "ovl.nw_ping", "ovl.nw_ping", "ovl.nw_a_ping", 1 },     /* Ping: "Your connection: high ping (..)" */
        { "ovl.nw_unst", "ovl.nw_unst_you", "ovl.nw_a_unst", 0 },
        { "ovl.nw_loss", "ovl.nw_loss", "ovl.nw_a_loss", 1 },
        { "ovl.nw_slow", "ovl.nw_slow", "ovl.nw_a_slow", 1 },
        { "ovl.nw_lost", "ovl.nw_lost_you", "ovl.nw_a_lost", 0 },
        { "ovl.nw_back", "ovl.nw_back_you", "ovl.nw_a_back", 0 },
    };
    wchar_t fmt[NW_COLS], subj[48];
    int i = s->n, form;
    if (i >= LNW_LINES || m->kind <= LNW_K_NONE || m->kind >= LNW_K_N) return;
    subj[0] = 0;
    if (m->who == LNW_WHO_PEER) nw_pilot(m, in, names, subj, 48);
    form = m->who == LNW_WHO_SELF ? 1 : subj[0] ? 0 : 2; /* 0 Pilot, 1 eigene Verbindung, 2 neutral */
    switch (m->kind) {
    case LNW_K_PING: s->col[i] = OVS_RGB_TEXT; s->bars[i] = 2; break;
    case LNW_K_UNSTABLE: s->col[i] = OVS_RGB_MID; s->bars[i] = 2; break;
    case LNW_K_LOSS: s->col[i] = OVS_RGB_MID; s->bars[i] = 1; break;
    case LNW_K_SLOW: s->col[i] = OVS_RGB_BAD; s->bars[i] = 1; break;
    case LNW_K_LOST: s->col[i] = OVS_RGB_BAD; s->bars[i] = 0; break;
    default: s->col[i] = OVS_RGB_OK; s->bars[i] = 3; break; /* LNW_K_BACK */
    }
    nw_lw(form == 0 ? kKey[m->kind].peer : form == 1 ? kKey[m->kind].self : kKey[m->kind].anon, fmt, NW_COLS);
    if (form == 1 && kKey[m->kind].sub_self) nw_lw("ovl.nw_you", subj, 48);
    if (form == 0 || (form == 1 && kKey[m->kind].sub_self))
        _snwprintf_s(s->row[i], NW_COLS, _TRUNCATE, fmt, subj, m->value);
    else
        _snwprintf_s(s->row[i], NW_COLS, _TRUNCATE, fmt, m->value); /* eigener Satz bzw. neutral: nur der Wert */
    s->a[i] = (unsigned char)(m->alpha <= 0.0f ? 0 : m->alpha >= 1.0f ? 255 : (int)(m->alpha * 255.0f + 0.5f));
    s->n++;
}

/* TEST (loc_net_warn_test >= 2): feste Probezeilen ohne Netz - Lage in Lobby und Match pruefen */
static void nw_test_lines(nw_snap *s, lnw_in *in, char names[][24])
{
    static const lnw_msg km[3] = {
        { LNW_K_LOST, LNW_WHO_PEER, 0x0A00007Fu, 42, 0, 1.0f, 9999 },
        { LNW_K_SLOW, LNW_WHO_PEER, 0x0B00007Fu, 0, 0, 1.0f, 9999 },
        { LNW_K_UNSTABLE, LNW_WHO_SELF, 0, 0, 0, 1.0f, 9999 }, /* eigener Satz: "Your connection is unstable" */
    };
    int k;
    memset(in, 0, sizeof *in);
    in->npeer = 2;
    in->p[0].id = km[0].id;
    in->p[1].id = km[1].id;
    strcpy_s(names[0], 24, "Pilot-Alpha");
    strcpy_s(names[1], 24, "Guest-Bravo");
    for (k = 0; k < 3; k++) nw_line(s, &km[k], in, names);
}

void loc_netwarn_frame(unsigned f)
{
    static lnw_state st;
    static int have;
    static DWORD last;
    static int s_log[1 + 3 * LNW_LINES];
    lnw_in in;
    lnw_msg m[LNW_LINES];
    char names[LNW_MAXP][24];
    nw_snap n;
    DWORD now = GetTickCount();
    int k, cnt = 0, ok;
    const ovs_theme_t *sc;
    (void)f;
    if (!g_sba_loc) return;
    if (have && now - last < NW_SAMPLE_MS) return;
    last = now;
    if (!have) {
        lnw_reset(&st);
        have = 1;
    }
    sc = ovs_theme_scope(OVS_SKIN_STEELBOUND); /* Farben wie das Lobby-Infopanel (bleibt immer im Steelbound-Look) */
    memset(&n, 0, sizeof n);
    memset(names, 0, sizeof names);
    if (g_cfg.loc_net_warn_test >= 2) {
        nw_test_lines(&n, &in, names);
        n.match = loc_net_match_live() || loc_rb_in_mission();
    } else {
        ok = loc_net_warn_sample(&in, names, LNW_MAXP);
        if (!ok) {
            lnw_reset(&st); /* ohne eigenen Transport keine Zuordnung - nichts zeigen */
        } else {
            in.now_ms = now;
            cnt = lnw_step(&st, &in, m, LNW_LINES);
            { /* Stand alle 30 s (nur Zahlen): Werte fliessen, auch wenn nichts sichtbar ist (Gegenprobe/Schwellen) */
                static DWORD s_st_t;
                static unsigned s_slow0, s_self0;
                unsigned slow = 0;
                int rtt = -1, loss = -1, age = -1, up = 0;
                for (k = 0; k < in.npeer; k++) {
                    up += in.p[k].up != 0;
                    slow += in.p[k].slow_ms;
                    if (in.p[k].rtt_ms > rtt) rtt = in.p[k].rtt_ms;
                    if (in.p[k].loss_pm > loss) loss = in.p[k].loss_pm;
                    if (in.p[k].rx_age_ms > age) age = in.p[k].rx_age_ms;
                }
                if (in.npeer > 0 && (!s_st_t || now - s_st_t >= 30000u)) {
                    HLOG_I("LOCNETWARN: Stand Mitspieler %d (verbunden %d), RTT max %d ms, Verlust max %d.%d %%, letztes Paket "
                           "max vor %d ms, Wartezeit +%u ms (alle +%u ms), match=%d, gehalten %d/%d",
                           in.npeer, up, rtt, loss < 0 ? 0 : loss / 10, loss < 0 ? 0 : loss % 10, age, slow - s_slow0,
                           in.self_slow_ms - s_self0, in.in_match, in.hold_active, in.hold_tracked);
                    s_st_t = now | 1u;
                    s_slow0 = slow;
                    s_self0 = in.self_slow_ms;
                }
            }
            for (k = 0; k < cnt; k++) {
                if (!g_cfg.loc_net_warn && m[k].kind != LNW_K_LOST && m[k].kind != LNW_K_BACK)
                    continue; /* Schalter aus: nur noch "Verbindung weg - warte" (W519) */
                nw_line(&n, &m[k], &in, names);
            }
            n.match = in.in_match;
        }
    }
    ovs_theme_unscope(sc);
    { /* Log nur bei Aenderung der Arten/Gegenstaende (Restzeit zaehlt nicht), keine Namen */
        int cur[1 + 3 * LNW_LINES];
        memset(cur, 0, sizeof cur);
        cur[0] = g_cfg.loc_net_warn_test >= 2 ? -1 : cnt;
        for (k = 0; k < cnt && g_cfg.loc_net_warn_test < 2; k++) {
            int j;
            cur[1 + 3 * k] = m[k].kind;
            cur[2 + 3 * k] = m[k].who;
            for (j = 0, cur[3 + 3 * k] = -1; j < in.npeer; j++)
                if (in.p[j].id == m[k].id) cur[3 + 3 * k] = j;
        }
        if (memcmp(cur, s_log, sizeof cur) != 0) {
            memcpy(s_log, cur, sizeof cur);
            if (g_cfg.loc_net_warn_test >= 2) {
                HLOG_I("LOCNETWARN: Probezeilen (TEST loc_net_warn_test=%d), match=%d", g_cfg.loc_net_warn_test, n.match);
            } else {
                static const char *const kk[LNW_K_N] = { "-", "ping", "unstable", "loss", "slow", "lost", "back" };
                static const char *const kw[3] = { "peer", "self", "anon" };
                char b[200];
                int o = 0;
                b[0] = 0;
                for (k = 0; k < cnt && o < (int)sizeof b - 48; k++)
                    o += _snprintf_s(b + o, sizeof b - (size_t)o, _TRUNCATE, " [%s %s%d v=%d]",
                                     kk[m[k].kind >= 0 && m[k].kind < LNW_K_N ? m[k].kind : 0],
                                     kw[m[k].who >= 0 && m[k].who < 3 ? m[k].who : 2], cur[3 + 3 * k], m[k].value);
                HLOG_I("LOCNETWARN: %d Meldung(en)%s, sichtbar %d, match=%d, Schalter %d, f=%u", cnt, b, n.n, n.match,
                       g_cfg.loc_net_warn, f);
            }
        }
    }
    AcquireSRWLockExclusive(&s_lock);
    n.gen = s_snap.gen;
    n.t = s_snap.t;
    if (memcmp(&n, &s_snap, sizeof n) != 0) n.gen++;
    n.t = now;
    s_snap = n;
    ReleaseSRWLockExclusive(&s_lock);
}

/* ------------------------------------------------------------------ Anzeige (Render-Thread) */
static ovs_canvas_t s_cv;
static ovs_font_t s_fn;
static ovs_tex_t s_tx;
static unsigned *s_pm;
static unsigned s_w, s_h, s_pmcap;
static sb_ovl_save_t s_save;
static u32 s_drawn_gen, s_drawn_box, s_shot_t;
static int s_shot_ctx[2]; /* TEST: Bilder je Lobby/Match */
static int s_tex_dirty, s_have;
static unsigned s_ox, s_oy;

int loc_netwarn_visible(void)
{
    int a;
    u32 t;
    if (!g_sba_loc || g_cfg.vr_enable || sb_ovl_open()) return 0; /* ESC-Menue offen: es deckt die Mitte ab */
    AcquireSRWLockShared(&s_lock);
    a = s_snap.n > 0;
    t = s_snap.t;
    ReleaseSRWLockShared(&s_lock);
    return a && (u32)(GetTickCount() - t) < 2000u; /* Spiel-Thread steht: nicht stehen lassen */
}

/* Netz-Symbol (drei Balken wie eine Empfangsanzeige) als Abdeckung: Balken der Stufe weiss (volle Deckung), die uebrigen
 * grau (gedimmt) - auch bei kleinen Aufloesungen (Balken 2-3 Pixel) unterscheidbar */
static void nw_icon(HDC dc, int x, int top, int bot, int bars)
{
    int h = bot - top, ih = (h * 7) / 10, bw = h / 5 < 2 ? 2 : h / 5, gap = bw / 2 < 1 ? 1 : bw / 2, k;
    int y1 = top + (h + ih) / 2;
    HBRUSH br = (HBRUSH)GetStockObject(WHITE_BRUSH), dim = (HBRUSH)GetStockObject(DKGRAY_BRUSH);
    for (k = 0; k < 3; k++) {
        RECT r;
        int bh = (ih * (k + 2)) / 4;
        r.left = x + k * (bw + gap);
        r.right = r.left + bw;
        r.top = y1 - bh;
        r.bottom = y1;
        FillRect(dc, &r, k < bars ? br : dim);
    }
}

static int nw_icon_w(float fy)
{
    int h = ovs_px(fy, OVS_LP_LH), bw = h / 5 < 2 ? 2 : h / 5, gap = bw / 2 < 1 ? 1 : bw / 2;
    return 3 * bw + 2 * gap;
}

/* Inhalt (s_w x s_h, vormultipliziertes BGRA) im LoC-Panel-Look ohne Kopfzeile; je Zeile Symbol + Text, Deckung je Zeile.
 * fy = Spielbild-Hoehe / 480. 1 = ok. */
static int nw_render(const nw_snap *sn, float fy, float alpha)
{
    unsigned w, h, tx, x, y, amax = 0;
    int i, iw = nw_icon_w(fy);
    HFONT fn, fold;
    HDC dc;
    SIZE sz;
    if (sn->n <= 0) return 0;
    dc = ovs_canvas_dc(&s_cv);
    if (!dc) return 0;
    fn = ovs_font_get(&s_fn, OVS_FACE_COND, FW_SEMIBOLD, ovs_px(fy, OVS_LP_FS_ROW));
    if (!fn) return 0;
    tx = (unsigned)(ovs_px(fy, OVS_LP_PAD + OVS_LP_INSET) + iw + ovs_px(fy, OVS_LP_PAD));
    fold = (HFONT)SelectObject(dc, fn);
    w = (unsigned)ovs_px(fy, OVS_LP_W_HINT);
    for (i = 0; i < sn->n; i++) {
        if (GetTextExtentPoint32W(dc, sn->row[i], (int)wcslen(sn->row[i]), &sz) &&
            (unsigned)sz.cx + tx + (unsigned)ovs_px(fy, OVS_LP_PAD) > w)
            w = (unsigned)sz.cx + tx + (unsigned)ovs_px(fy, OVS_LP_PAD);
    }
    if (w > (unsigned)ovs_px(fy, OVS_LP_W_MAX)) w = (unsigned)ovs_px(fy, OVS_LP_W_MAX); /* lange Namen: DT_END_ELLIPSIS */
    h = ovs_lp_height(fy, 0, sn->n);
    SelectObject(dc, fold);
    if (w < 8u || h < 8u) return 0;
    if (!ovs_canvas_size(&s_cv, w, h) || !ovs_buf(&s_pm, &s_pmcap, w * h)) return 0;
    memset(s_cv.bits, 0, (size_t)w * h * 4u);
    fold = (HFONT)SelectObject(dc, fn);
    SetTextColor(dc, RGB(255, 255, 255)); /* weisse Abdeckung, Farbe je Zeile in ovs_lp_finish */
    for (i = 0; i < sn->n; i++) {
        RECT r;
        int bot, top = ovs_lp_row_top(fy, 0, i, &bot);
        nw_icon(dc, ovs_px(fy, OVS_LP_PAD + OVS_LP_INSET), top, bot, sn->bars[i]);
        r.left = (LONG)tx;
        r.right = (LONG)(w - (unsigned)ovs_px(fy, OVS_LP_PAD));
        r.top = (LONG)top;
        r.bottom = (LONG)bot;
        DrawTextW(dc, sn->row[i], -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        if (sn->a[i] > amax) amax = sn->a[i];
    }
    GdiFlush();
    SelectObject(dc, fold);
    ovs_lp_finish(s_pm, s_cv.bits, w, h, fy, 0, sn->col, sn->n);
    /* Deckung: je Zeile ihre (Ein-/Ausblenden), Rand des Panels die groesste; dazu die Grunddeckung (Match) */
    for (y = 0; y < h; y++) {
        unsigned a = amax;
        for (i = 0; i < sn->n; i++) {
            int bot, top = ovs_lp_row_top(fy, 0, i, &bot);
            if ((int)y >= top && (int)y < bot) a = sn->a[i];
        }
        a = (unsigned)((float)a * alpha + 0.5f);
        if (a >= 255u) continue;
        for (x = 0; x < w; x++) {
            unsigned p = s_pm[y * w + x];
            unsigned b = ((p & 0xFFu) * a) / 255u, g = (((p >> 8) & 0xFFu) * a) / 255u;
            unsigned rr = (((p >> 16) & 0xFFu) * a) / 255u, aa = ((p >> 24) * a) / 255u;
            s_pm[y * w + x] = b | (g << 8) | (rr << 16) | (aa << 24);
        }
    }
    s_w = w;
    s_h = h;
    s_tex_dirty = 1;
    return 1;
}

/* TEST: alle Zeilen voll eingeblendet (Bild nicht mitten im Ein-/Ausblenden) */
static int nw_full(const nw_snap *sn)
{
    int i;
    for (i = 0; i < sn->n; i++)
        if (sn->a[i] < 255) return 0;
    return sn->n > 0;
}

static int nw_upload(void)
{
    int r = ovs_tex_ensure(&s_tx, s_w, s_h);
    if (!r) return 0;
    if (r == 2) s_tex_dirty = 1;
    if (!s_tex_dirty) return 1;
    if (!ovs_tex_write(&s_tx, s_pm)) return 0;
    s_tex_dirty = 0;
    return 1;
}

/* Platz (getrennt von den Netzregeln; spaeter Aufgabe des allgemeinen Hinweis-Systems #226):
 *  - Match: waagerecht mittig im Spielbild (4:3 bzw. 16:9, nie im schwarzen Rand), Oberkante knapp unter dem oberen
 *    Bildrand - Zielkreuz und Bildmitte bleiben frei; liegt dort schon etwas (z. B. Original-Vergleich-Hinweis), rueckt
 *    die Leiste darunter (ovs_layout_place_at).
 *  - Lobby/Menue: unten rechts, von der Ecke weg hinter allem gestapelt, was dort schon angemeldet ist (Lobby-Infopanel,
 *    Wasserzeichen) - ovs_layout_place; Chat (unten links), F2/F3 (oben) und Widget (rechts Mitte) liegen anderswo bzw.
 *    werden ebenfalls umgangen. 1 = Platz gefunden. */
static int nw_place(int match, unsigned w, unsigned h, unsigned *x, unsigned *y)
{
    unsigned bx, by, bw, bh;
    float fu;
    ovs_loc_box(&bx, &by, &bw, &bh);
    fu = ovs_scale_ui(bh);
    if (match) {
        if (w + 4u > bw) return 0;
        *x = bx + (bw - w) / 2u;
        return ovs_layout_place_at(OVS_SLOT_NETWARN, *x, by + (unsigned)((float)bh * NW_TOP_F + 0.5f), w, h,
                                   (unsigned)ovs_px(fu, OVS_LP_GAP), by + bh / 3u, y); /* nie bis zur Bildmitte */
    }
    return ovs_layout_place(OVS_SLOT_NETWARN, OVS_BOTTOM_RIGHT, w, h, (unsigned)ovs_px(fu, OVS_MARGIN),
                            (unsigned)ovs_px(fu, OVS_LP_GAP), x, y);
}

static void loc_netwarn_draw_sc(ID3D11RenderTargetView *rtv, int save);
void loc_netwarn_draw(ID3D11RenderTargetView *rtv, int save)
{
    const ovs_theme_t *sc = ovs_theme_scope(OVS_SKIN_STEELBOUND); /* wie das Lobby-Infopanel (W564) */
    loc_netwarn_draw_sc(rtv, save);
    ovs_theme_unscope(sc);
}
static void loc_netwarn_draw_sc(ID3D11RenderTargetView *rtv, int save)
{
    unsigned bx, by, bw, bh;
    float fy, alpha;
    nw_snap sn;
    u32 box;
    if (!loc_netwarn_visible() || !rtv || !g_dev || !g_ctx || !g_bb_w || !g_bb_h) return;
    ovs_loc_box(&bx, &by, &bw, &bh);
    if (bw < 64u || bh < 48u) return;
    fy = (float)bh / 480.0f;
    AcquireSRWLockShared(&s_lock);
    sn = s_snap;
    ReleaseSRWLockShared(&s_lock);
    alpha = sn.match ? NW_MATCH_ALPHA : 1.0f;
    box = (u32)bw * 7919u + (u32)bh * 31u + (u32)bx * 3u + (u32)by + (u32)sn.match * 104729u;
    if (sn.gen != s_drawn_gen || box != s_drawn_box || !s_pm) {
        s_have = nw_render(&sn, fy, alpha);
        s_drawn_gen = sn.gen;
        s_drawn_box = box;
    }
    if (!s_have || !nw_upload()) return;
    if (!nw_place(sn.match, s_w, s_h, &s_ox, &s_oy)) return; /* passt nicht (Fenster zu klein) */
    if (s_ox + s_w > g_bb_w || s_oy + s_h > g_bb_h) return;
    if (g_cfg.loc_net_warn_test) { /* TEST: Lage-Regel pruefen - frei von allen in diesem Bild angemeldeten Flaechen */
        static unsigned s_lg[5];
        unsigned cur[5] = { s_ox, s_oy, s_w, s_h, (unsigned)sn.match };
        static int s_lg_shots;
        if (memcmp(cur, s_lg, sizeof cur) != 0) {
            memcpy(s_lg, cur, sizeof cur);
            if (g_cfg.loc_net_warn_test != 3 && s_lg_shots < 8 && nw_full(&sn)) { /* je neue Lage ein Bild (Beleg) */
                s_lg_shots++;
                InterlockedExchange(&s_shot_req, 1);
            }
            HLOG_I("LOCNETWARN: Lage %u,%u %ux%u im Bild %ux%u (Spielbild %u,%u %ux%u), %s, %s", s_ox, s_oy, s_w, s_h, g_bb_w,
                   g_bb_h, bx, by, bw, bh, sn.match ? "Match: oben mittig" : "Lobby/Menue: unten rechts",
                   ovs_layout_hits(OVS_SLOT_NETWARN, s_ox, s_oy, s_w, s_h) ? "UEBERSCHNEIDUNG" : "frei");
        }
    }
    if (g_cfg.loc_net_warn_test && g_cfg.loc_net_warn_test != 3 && s_shot_ctx[sn.match ? 1 : 0] < 4 &&
        (!s_shot_t || GetTickCount() - s_shot_t > 8000u) && nw_full(&sn)) {
        s_shot_t = GetTickCount() | 1u; /* TEST: je Lobby und Match hoechstens 4 Bilder, alle 8 s solange voll sichtbar */
        s_shot_ctx[sn.match ? 1 : 0]++;
        InterlockedExchange(&s_shot_req, 1);
    }
    if (save) sb_ovl_save_take(&s_save, rtv, s_ox, s_oy, s_w, s_h);
    sb_ovl_quad(rtv, s_tx.srv, s_ox, s_oy, s_w, s_h);
}

void loc_netwarn_restore(void)
{
    if (!s_save.saved) return;
    sb_ctx_enter();
    sb_ovl_save_put(&s_save);
    sb_ctx_leave();
}

int loc_netwarn_shot_due(char *name, unsigned cap)
{
    if (!s_shot_req || !name || cap < 16u) return 0;
    InterlockedExchange(&s_shot_req, 0);
    _snprintf_s(name, cap, _TRUNCATE, "w726_netwarn_%02ld", InterlockedIncrement(&s_shot_n));
    return 1;
}
