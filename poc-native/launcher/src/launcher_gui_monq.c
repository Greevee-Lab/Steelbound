/* launcher_gui_monq.c - W626 GFX-SIMPLE: Vorschaubilder der Option "Monitor image" (Seite Grafik, Reiter Monitor).
 *
 * Nutzerwunsch 30.11.: vier Beispielbilder neben der Auswahl, Klick auf ein Bild waehlt die Stufe. Harte Regel: keine
 * Spielbilder im Repo/Paket. Die Vorschau ist darum eine eigene, neutrale Testgrafik (Raster, Fadenkreuz, Linien,
 * Schrift), die zur Laufzeit gezeichnet und mit vereinfachten Filtern wie im Spiel bearbeitet wird:
 *  0 Original     - in niedriger Aufloesung gerendert und weich hochskaliert, Korn;
 *  1 High res     - volle Aufloesung, Korn;
 *  2 + sharp      - volle Aufloesung, nachgeschaerft, halbes Korn;
 *  3 + CRT        - volle Aufloesung, Zeilenstruktur, Schattenmaske, Randabdunklung, Korn;
 *  4 Clear CRT    - W646 (W664 auch LoC): volle Aufloesung, sehr feines Muster wie im Spiel (jede 2. Pixelzeile leicht
 *                   dunkler, Lochmaske je 3 Spalten, Helligkeit ausgeglichen, Staerken wie render_monq_crt.h),
 *                   Korn auf 30 %, keine Randabdunklung.
 * W676 MONQ-SHARP: Original und High res zeigen die Fokus-Unschaerfe des Spiels (Rand weich, Mitte scharf - wie die
 * Maske world_focus); der Schalter "Sharp monitor image" nimmt sie heraus (Stufen 2..4 sind ohnehin scharf).
 * Nur Veranschaulichung (Text unter den Bildern), keine Messung des Spielbilds. ASCII only.
 *
 * W627 GFX-NAV: dieselbe Grundlage zeichnet die Kacheln der Grafik-Presets (Seite Grafik > Preset), eine eigene kleine
 * Testszene (Himmel, Bodenraster, Kloetze, Lampe, Sonne, ferne Huegel), keine Spielbilder:
 *  Original   - niedrige Aufloesung weich hochskaliert, flaches neutrales Licht, dichter Nebel (Ferne verschwindet);
 *  Enhanced   - volle Aufloesung geglaettet, Licht je Flaeche, Lichtkegel und Leuchten an Lampe und Sonne;
 *  Remastered - wie Enhanced + Schlagschatten und Kontaktschatten (nur SB) + weite Sicht im leichten Dunst.
 * Vivid (kraeftigere Farben, mehr Kontrast) wirkt beim Zeichnen auf Enhanced/Remastered, also sofort. */
#include "launcher_gui_int.h"
#include "sb_monq_sharp.h" /* W676: Regel des Schalters (wie Client) */

#define MQ_N MONQ_PV_N
#define MQ_CLEAR_SCAN 14  /* W646: Prozent, wie MONQ_CRT_SCAN (render_monq_crt.h) */
#define MQ_CLEAR_MASK 5   /* W646: Prozent, wie MONQ_CRT_MASK */
#define MQ_CLEAR_GRAIN 30 /* W646: Korn in Prozent, wie MONQ_CLEAR_GRAIN (render_monq.c) */
static uint32_t *g_mq_px[MQ_N];
static int g_mq_w, g_mq_h;
static int g_mq_sharp = -1; /* W676: Stand des Schalters, mit dem die Bilder berechnet sind (-1 = noch keine) */
static int g_mq_sharp_want; /* W676: gewuenschter Stand (monq_preview_set_sharp) */

/* W646: Sprachschluessel je Stufe (Auswahl, Bildunterschrift, Tooltip) */
const char *monq_key(int level)
{
    static const char *const k[MQ_N] = { "gui.monq_0", "gui.monq_1", "gui.monq_2", "gui.monq_3", "gui.monq_4" };
    return k[level < 0 ? 0 : level >= MQ_N ? MQ_N - 1 : level];
}

/* W646: angebotene Stufen je Spiel (W664: beide 5, die klare Bildroehre gibt es auch in Line of Contact) */
int monq_count(void)
{
    return g_game == LGAME_LOC ? LCFG_MONQ_N_LOC : LCFG_MONQ_N_SB;
}

/* W683 (Nutzer 2.12.): die Stufe waehlen die Optionsfelder unter den Kacheln (keine Auswahlliste mehr); genau eins
 * ist gewaehlt - ohne gesetztes Feld gilt Original (0). */
int monq_sel(void)
{
    int i;
    for (i = 0; i < MONQ_PV_N && i < monq_count(); i++) {
        if (ui_checked(ID_MONQ_R0 + i)) {
            return i;
        }
    }
    return 0;
}

void monq_set(int level)
{
    int i;
    level = level >= 0 && level < monq_count() ? level : 0;
    for (i = 0; i < MONQ_PV_N; i++) {
        if (ui_checked(ID_MONQ_R0 + i) != (i == level)) {
            ui_set_checked(ID_MONQ_R0 + i, i == level);
            if (ctl(ID_MONQ_PV0 + i)) { InvalidateRect(ctl(ID_MONQ_PV0 + i), NULL, FALSE); } /* Rahmen der Kachel */
        }
    }
}

/* W683: Klick auf Kachel oder Optionsfeld (frueher CBN_SELCHANGE der Auswahl): Schalter-Grau, Preset-Erkennung (das
 * Monitorbild gehoert zum Preset Remastered), Statuszeile; dieselbe Stufe erneut = nichts */
void monq_pick(int level)
{
    if (g_updating || level < 0 || level >= monq_count() || !ctl(ID_MONQ_R0 + level) ||
        !IsWindowEnabled(ctl(ID_MONQ_R0 + level)) || level == monq_sel()) {
        return;
    }
    monq_set(level);
    monq_sharp_sync(); /* W676: grau bei Stufen 2..4 */
    gfx_sync_ui();
    set_status(LT(level > 0 ? "gui.monq_st_on" : "gui.monq_st_orig"));
    redraw_all();
}

/* W683 GRAIN-CLOCK: Auswahl "Grain timing" in der aktiven Sprache fuellen (Reihenfolge = monitor_grain_clock: 0 Je Bild,
 * 1 Spieltakt); die Auswahl bleibt (Sprachwechsel) */
void gclock_fill_combo(HWND c)
{
    int cur;
    if (!c) {
        return;
    }
    cur = ComboBox_GetCurSel(c);
    ComboBox_ResetContent(c);
    combo_add(c, LT("gui.grain_clock_0"));
    combo_add(c, LT("gui.grain_clock_1"));
    ComboBox_SetCurSel(c, cur == 1 ? 1 : 0);
}

static int mq_ch(uint32_t p, int s) { return (int)((p >> s) & 255u); }
static uint32_t mq_rgb(int r, int g, int b)
{
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    g = g < 0 ? 0 : g > 255 ? 255 : g;
    b = b < 0 ? 0 : b > 255 ? 255 : b;
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

/* Gemeinsam: 2x-ueberabgetastete Leinwand (sw = 2w) per 2x2-Mittel auf w x h (Kantenglaettung) */
static void pv_down2(const uint32_t *s, int sw, uint32_t *out, int w, int h)
{
    int x, y;
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            uint32_t a = s[(2 * y) * sw + 2 * x], b = s[(2 * y) * sw + 2 * x + 1];
            uint32_t c = s[(2 * y + 1) * sw + 2 * x], d = s[(2 * y + 1) * sw + 2 * x + 1];
            out[y * w + x] = mq_rgb((mq_ch(a, 16) + mq_ch(b, 16) + mq_ch(c, 16) + mq_ch(d, 16)) / 4,
                                    (mq_ch(a, 8) + mq_ch(b, 8) + mq_ch(c, 8) + mq_ch(d, 8)) / 4,
                                    (mq_ch(a, 0) + mq_ch(b, 0) + mq_ch(c, 0) + mq_ch(d, 0)) / 4);
        }
    }
}

/* Gemeinsam ("Original"): Leinwand sw x sh als Kastenmittel auf ein Drittel, dann bilinear auf w x h (weich) */
static void pv_soft(const uint32_t *s, int sw, int sh, uint32_t *out, int w, int h)
{
    int x, y, lw = w / 3 > 1 ? w / 3 : 1, lh = h / 3 > 1 ? h / 3 : 1;
    uint32_t *lo = (uint32_t *)malloc((size_t)lw * lh * 4);
    if (!lo) {
        memset(out, 0, (size_t)w * h * 4);
        return;
    }
    for (y = 0; y < lh; y++) {
        for (x = 0; x < lw; x++) {
            int x0 = x * sw / lw, x1 = (x + 1) * sw / lw, y0 = y * sh / lh, y1 = (y + 1) * sh / lh, xx, yy, n = 0;
            int r = 0, g = 0, b = 0;
            for (yy = y0; yy < y1; yy++) {
                for (xx = x0; xx < x1; xx++) {
                    uint32_t p = s[yy * sw + xx];
                    r += mq_ch(p, 16); g += mq_ch(p, 8); b += mq_ch(p, 0); n++;
                }
            }
            lo[y * lw + x] = n ? mq_rgb(r / n, g / n, b / n) : 0;
        }
    }
    for (y = 0; y < h; y++) {
        float fy = (y + 0.5f) * lh / h - 0.5f;
        int y0 = (int)fy < 0 ? 0 : (int)fy, y1 = y0 + 1 < lh ? y0 + 1 : lh - 1;
        float ty = fy - (float)y0;
        if (ty < 0) { ty = 0; }
        for (x = 0; x < w; x++) {
            float fx = (x + 0.5f) * lw / w - 0.5f;
            int x0 = (int)fx < 0 ? 0 : (int)fx, x1 = x0 + 1 < lw ? x0 + 1 : lw - 1, c, v[3];
            float tx = fx - (float)x0;
            if (tx < 0) { tx = 0; }
            for (c = 0; c < 3; c++) {
                int sh2 = 16 - c * 8;
                float a = mq_ch(lo[y0 * lw + x0], sh2) * (1 - tx) + mq_ch(lo[y0 * lw + x1], sh2) * tx;
                float b = mq_ch(lo[y1 * lw + x0], sh2) * (1 - tx) + mq_ch(lo[y1 * lw + x1], sh2) * tx;
                v[c] = (int)(a * (1 - ty) + b * ty);
            }
            out[y * w + x] = mq_rgb(v[0], v[1], v[2]);
        }
    }
    free(lo);
}

/* Gemeinsam: fertiges Vorschaubild src (w x h) in die Leinwand c, optional Vivid (Saettigung/Kontrast) und grau
 * (gesperrt), dazu Rahmen: sel 1 = gewaehlt (Akzent, breit), 2 = Basis von Custom (Akzent, schmal), 0 = neutral */
static void pv_blit(canvas_t *c, const uint32_t *src, int w, int h, int sel, int dis, int vivid)
{
    int x, y;
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            uint32_t p = src[y * w + x];
            int r = mq_ch(p, 16), g = mq_ch(p, 8), b = mq_ch(p, 0);
            if (vivid) { /* wie Vivid im Spiel vereinfacht: Saettigung +40 %, Kontrast +15 %, etwas waermer */
                int l = (r * 77 + g * 150 + b * 29) >> 8;
                r = l + (r - l) * 140 / 100;
                g = l + (g - l) * 140 / 100;
                b = l + (b - l) * 140 / 100;
                r = 128 + (r - 128) * 115 / 100 + 6;
                g = 128 + (g - 128) * 115 / 100;
                b = 128 + (b - 128) * 115 / 100 - 4;
            }
            if (dis) { r /= 2; g /= 2; b /= 2; }
            c->px[y * c->w + x] = mq_rgb(r, g, b);
        }
    }
    cv_ring(c, 0, 0, w, h, sel ? C_ACCENT : RGB(70, 77, 90), 255, SX(4), sel == 1 ? SX(3) : SX(1));
}

int pv_px_diff(const uint32_t *a, int astride, const uint32_t *b, int bstride, int w, int h)
{
    long long sum = 0;
    int x, y;
    if (!a || !b || w <= 0 || h <= 0) {
        return 0;
    }
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            uint32_t p = a[y * astride + x], q = b[y * bstride + x];
            sum += abs(mq_ch(p, 16) - mq_ch(q, 16)) + abs(mq_ch(p, 8) - mq_ch(q, 8)) + abs(mq_ch(p, 0) - mq_ch(q, 0));
        }
    }
    return (int)(sum / (3LL * w * h));
}

/* Testgrafik in Groesse w x h (Faktor 2 ueberabgetastet) auf eine eigene Leinwand zeichnen */
static int mq_pattern(canvas_t *s, int w, int h)
{
    int x, y, step;
    HPEN pen, old;
    HFONT f, of;
    if (!cv_make(s, w, h)) {
        return 0;
    }
    for (y = 0; y < h; y++) { /* dunkles Monitorgruen mit leichtem Verlauf */
        for (x = 0; x < w; x++) {
            s->px[y * w + x] = mq_rgb(8 + 10 * y / h, 26 + 22 * y / h, 20 + 12 * y / h);
        }
    }
    step = w / 10 > 4 ? w / 10 : 4;
    for (x = step / 2; x < w; x += step) { cv_fill(s, x, 0, w / 300 + 1, h, RGB(40, 110, 80), 255, 0); }
    for (y = step / 2; y < h; y += step) { cv_fill(s, 0, y, w, w / 300 + 1, RGB(40, 110, 80), 255, 0); }
    pen = CreatePen(PS_SOLID, w / 160 + 1, RGB(150, 255, 190));
    old = SelectObject(s->dc, pen);
    SelectObject(s->dc, GetStockObject(NULL_BRUSH));
    Ellipse(s->dc, w / 2 - h / 4, h / 2 - h / 4, w / 2 + h / 4, h / 2 + h / 4);
    MoveToEx(s->dc, w / 2 - h / 3, h / 2, NULL);
    LineTo(s->dc, w / 2 - h / 12, h / 2);
    MoveToEx(s->dc, w / 2 + h / 12, h / 2, NULL);
    LineTo(s->dc, w / 2 + h / 3, h / 2);
    MoveToEx(s->dc, w / 2, h / 2 - h / 3, NULL);
    LineTo(s->dc, w / 2, h / 2 - h / 12);
    MoveToEx(s->dc, w / 14, h - h / 10, NULL); /* schraege Linien: Treppchen zeigen die Aufloesung */
    LineTo(s->dc, w / 3, h / 2 + h / 6);
    MoveToEx(s->dc, w - w / 14, h - h / 10, NULL);
    LineTo(s->dc, w - w / 3, h / 2 + h / 6);
    SelectObject(s->dc, old);
    DeleteObject(pen);
    f = CreateFontW(-(h / 7), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, NONANTIALIASED_QUALITY, FIXED_PITCH,
                    L"Consolas");
    of = SelectObject(s->dc, f);
    cv_textw(s, f, L"RANGE 0420", -1, w / 20, h / 14, w, h / 5, RGB(170, 255, 200), DT_LEFT | DT_SINGLELINE);
    cv_textw(s, f, L"LOCK", -1, 0, h / 14, w - w / 20, h / 5, RGB(255, 200, 90), DT_RIGHT | DT_SINGLELINE);
    SelectObject(s->dc, of);
    DeleteObject(f);
    return 1;
}

/* W676: Fokus-Unschaerfe wie die Maske world_focus der Monitor-Komposition: zum Rand hin in ein weiches Bild (Kastenmittel
 * 5x5) ueberblenden, Mitte bleibt scharf. */
static void mq_focus_blur(uint32_t *out, int w, int h)
{
    uint32_t *t = (uint32_t *)malloc((size_t)w * h * 4);
    int x, y;
    if (!t) { return; }
    memcpy(t, out, (size_t)w * h * 4);
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            long long dx = 2 * x - w, dy = 2 * y - h;
            int v = (int)(dx * dx * 256 / ((long long)w * w) + dy * dy * 256 / ((long long)h * h)); /* 0 Mitte .. 512 Ecke */
            int a = v <= 40 ? 0 : v >= 300 ? 230 : (v - 40) * 230 / 260, c, m[3] = { 0, 0, 0 }, n = 0, i, j;
            uint32_t p = t[y * w + x];
            if (!a) { continue; }
            for (j = -2; j <= 2; j++) {
                for (i = -2; i <= 2; i++) {
                    int xx = x + i < 0 ? 0 : x + i >= w ? w - 1 : x + i, yy = y + j < 0 ? 0 : y + j >= h ? h - 1 : y + j;
                    uint32_t q = t[yy * w + xx];
                    m[0] += mq_ch(q, 16); m[1] += mq_ch(q, 8); m[2] += mq_ch(q, 0);
                    n++;
                }
            }
            for (c = 0; c < 3; c++) {
                int pv = mq_ch(p, 16 - c * 8);
                m[c] = pv + (m[c] / n - pv) * a / 256;
            }
            out[y * w + x] = mq_rgb(m[0], m[1], m[2]);
        }
    }
    free(t);
}

/* Stufe level (0..MQ_N-1) als w x h Pixel berechnen; sharp = Schalter Sharp monitor image (W676) */
static void mq_render(uint32_t *out, int w, int h, int level, int sharp)
{
    canvas_t s;
    int x, y, sw = w * 2, sh = h * 2;
    unsigned seed = 12345u;
    memset(&s, 0, sizeof s);
    if (!mq_pattern(&s, sw, sh)) {
        memset(out, 0, (size_t)w * h * 4);
        return;
    }
    GdiFlush();
    if (level == 0) { /* niedrige Aufloesung (Kastenmittel), dann bilinear hoch */
        pv_soft(s.px, sw, sh, out, w, h);
    } else { /* volle Aufloesung: 2x2-Mittel */
        pv_down2(s.px, sw, out, w, h);
    }
    cv_free(&s);
    if (sb_monq_focus_eff(sb_monq_stage_focus(level, 100), sharp) > 0) { /* W676: Fokus-Unschaerfe (Original, High res) */
        mq_focus_blur(out, w, h);
    }
    if (level == 2) { /* Nachschaerfen: Bild + 0,9 * (Bild - 3x3-Mittel) */
        uint32_t *t = (uint32_t *)malloc((size_t)w * h * 4);
        if (t) {
            memcpy(t, out, (size_t)w * h * 4);
            for (y = 1; y < h - 1; y++) {
                for (x = 1; x < w - 1; x++) {
                    int c, v[3];
                    for (c = 0; c < 3; c++) {
                        int sh2 = 16 - c * 8, dx, dy, m = 0, p = mq_ch(t[y * w + x], sh2);
                        for (dy = -1; dy <= 1; dy++) {
                            for (dx = -1; dx <= 1; dx++) { m += mq_ch(t[(y + dy) * w + x + dx], sh2); }
                        }
                        v[c] = p + (p - m / 9) * 9 / 10;
                    }
                    out[y * w + x] = mq_rgb(v[0], v[1], v[2]);
                }
            }
            free(t);
        }
    }
    for (y = 0; y < h; y++) { /* Korn, CRT: Zeilen, Maske, Randabdunklung */
        for (x = 0; x < w; x++) {
            uint32_t p = out[y * w + x];
            int r = mq_ch(p, 16), g = mq_ch(p, 8), b = mq_ch(p, 0), n, k = 256;
            seed = seed * 1103515245u + 12345u;
            n = (int)((seed >> 16) & 15u) - 8;
            if (level == 2) { n /= 2; }
            if (level == 4) { n = n * MQ_CLEAR_GRAIN / 100; }
            r += n; g += n; b += n;
            if (level == 4) { /* W646 Clear CRT: wie rq_crt (render_psgen.c) - Zeile y ungerade dunkler, Maske je 3 Spalten */
                int sl = ((y & 1) ? 100 - MQ_CLEAR_SCAN : 100) * 200 / (200 - MQ_CLEAR_SCAN); /* Prozent, Mittel 100 */
                int mo = 1000 - MQ_CLEAR_MASK * 5, mb = 1000 + MQ_CLEAR_MASK * 10; /* Promille: andere Kanaele / Kanal der Spalte */
                r = r * sl / 100 * (x % 3 == 0 ? mb : mo) / 1000;
                g = g * sl / 100 * (x % 3 == 1 ? mb : mo) / 1000;
                b = b * sl / 100 * (x % 3 == 2 ? mb : mo) / 1000;
            }
            if (level == 3) {
                int dx = 2 * x - w, dy = 2 * y - h;
                k = (y % 3 == 2) ? 150 : 256;
                int v = (int)((long long)dx * dx * 256 / ((long long)w * w) + (long long)dy * dy * 256 / ((long long)h * h));
                k = k * (256 - v * 80 / 512) / 256;
                if (x % 3 == 0) { r = r * 5 / 4; } else if (x % 3 == 1) { g = g * 5 / 4; } else { b = b * 5 / 4; }
            }
            out[y * w + x] = mq_rgb(r * k / 256, g * k / 256, b * k / 256);
        }
    }
}

/* Vorschau der Stufe level in die Leinwand c (Steuerelement-Groesse w x h), sel = gewaehlte Stufe (Rahmen) */
void monq_preview_paint(canvas_t *c, int w, int h, int level, int sel, int dis)
{
    int i;
    if (level < 0 || level >= MQ_N || w < 8 || h < 8) {
        return;
    }
    if (g_mq_w != w || g_mq_h != h || g_mq_sharp != g_mq_sharp_want) {
        for (i = 0; i < MQ_N; i++) {
            free(g_mq_px[i]);
            g_mq_px[i] = (uint32_t *)malloc((size_t)w * h * 4);
            if (g_mq_px[i]) { mq_render(g_mq_px[i], w, h, i, g_mq_sharp_want); }
        }
        g_mq_w = w;
        g_mq_h = h;
        g_mq_sharp = g_mq_sharp_want;
    }
    if (!g_mq_px[level] || !c->px || c->w < w || c->h < h) {
        return;
    }
    pv_blit(c, g_mq_px[level], w, h, sel != 0, dis, 0);
}

/* W676 MONQ-SHARP: Schalter grau, wenn die gewaehlte Stufe die Fokus-Unschaerfe schon herausnimmt (2..4) oder die
 * Auswahl gesperrt ist; der Wert bleibt gemerkt (wie im Client: wirkt dort ohnehin nicht mehr). */
void monq_sharp_sync(void)
{
    HWND t = ctl(ID_MONQ_SHARP), q = ctl(ID_MONQ_R0);
    int en;
    if (!t || !q) { return; }
    en = IsWindowEnabled(q) && !sb_monq_focus_fixed(monq_sel()); /* W683: Optionsfelder statt Auswahlliste */
    if ((IsWindowEnabled(t) != FALSE) != en) {
        EnableWindow(t, en ? TRUE : FALSE);
        InvalidateRect(t, NULL, FALSE);
    }
}

/* W676: Stand des Schalters fuer die naechsten Vorschaubilder (rechnet neu, wenn er sich aendert) */
void monq_preview_set_sharp(int sharp)
{
    g_mq_sharp_want = sharp ? 1 : 0;
}

/* W676 Selbsttest-Hilfe: Stufe level ohne/mit Schalter Sharp monitor image in w x h (eigene Puffer, Cache bleibt);
 * mittlere Abweichung je Kanal (0..255) in der linken oberen Ecke (w/4 x h/4, dort wirkt die Fokus-Unschaerfe voll;
 * die Mitte bleibt scharf), -1 = kein Speicher */
int monq_preview_sharp_diff(int level, int w, int h)
{
    uint32_t *a = (uint32_t *)malloc((size_t)w * h * 4), *b = (uint32_t *)malloc((size_t)w * h * 4);
    int d = -1;
    if (a && b && level >= 0 && level < MQ_N) {
        mq_render(a, w, h, level, 0);
        mq_render(b, w, h, level, 1);
        d = pv_px_diff(a, w, b, w, w / 4, h / 4);
    }
    free(a);
    free(b);
    return d;
}

/* Selbsttest-Hilfe: Stufen unterscheiden sich sichtbar (mittlere Abweichung je Kanal, 0..255) */
int monq_preview_diff(int a, int b)
{
    if (a < 0 || b < 0 || a >= MQ_N || b >= MQ_N || a == b) {
        return 0;
    }
    return pv_px_diff(g_mq_px[a], g_mq_w, g_mq_px[b], g_mq_w, g_mq_w, g_mq_h);
}

/* ---- W627 GFX-NAV: Preset-Kacheln (Testszene) ---- */
enum { PVF_SOFT = 1, PVF_LIGHT = 2, PVF_SHADOW = 4, PVF_FAR = 8, PVF_HUD = 16 }; /* W681: HUD-Linien (Extras-Kacheln) */
typedef struct { float x, z, w, d, h; int r, g, b; } pv_box_t;
/* Kloetze (Mitte x, vordere Tiefe z, Breite, Tiefe, Hoehe, Farbe); die letzten vier stehen weit hinten */
static const pv_box_t kPvBox[] = {
    { -2.7f, 4.6f, 1.6f, 1.6f, 2.3f, 120, 124, 132 }, { 0.5f, 3.4f, 0.9f, 0.9f, 0.8f, 150, 118, 70 },
    { 2.4f, 7.0f, 2.0f, 2.0f, 3.3f, 112, 118, 108 },  { -1.2f, 12.0f, 1.4f, 1.4f, 2.6f, 128, 120, 112 },
    { 4.8f, 16.0f, 2.6f, 2.6f, 5.2f, 104, 112, 122 }, { -7.0f, 30.0f, 4.0f, 3.0f, 7.5f, 110, 114, 118 },
    { 1.0f, 40.0f, 3.0f, 3.0f, 9.5f, 118, 116, 108 }, { 10.0f, 46.0f, 5.0f, 4.0f, 6.0f, 106, 112, 116 },
    { -15.0f, 54.0f, 6.0f, 5.0f, 11.0f, 114, 112, 104 },
};
#define PV_NBOX ((int)(sizeof kPvBox / sizeof kPvBox[0]))
#define PV_CH 1.6f      /* Augenhoehe */
#define PV_SUNX (-0.62f) /* Schattenversatz je Hoeheneinheit (Sonne rechts hinten) */
#define PV_SUNZ (-0.34f)
#define PV_LAMPX (-0.6f)
#define PV_LAMPZ 6.0f
#define PV_LAMPH 2.7f

typedef struct { int w, h, hy, cx; float f; int fl; } pv_cam_t;

static float pv_fog(const pv_cam_t *k, float z)
{
    float t;
    if (k->fl & PVF_FAR) { /* weite Sicht: leichter Dunst */
        t = (z - 8.0f) / 110.0f;
        t = t < 0 ? 0 : t > 0.82f ? 0.82f : t;
    } else { /* Original/Enhanced: dichter Nebel, hinten Schluss */
        t = (z - 5.0f) / 19.0f;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
    }
    return t;
}

static void pv_fogcol(const pv_cam_t *k, int *r, int *g, int *b)
{
    if (k->fl & PVF_SOFT) { *r = 150; *g = 154; *b = 158; } /* neutral grau */
    else { *r = 158; *g = 168; *b = 180; }                 /* kuehler Dunst */
}

/* Farbe c * Licht (Prozent), dann Nebel nach Tiefe z */
static COLORREF pv_shade(const pv_cam_t *k, int r, int g, int b, int light, float z)
{
    int fr, fg, fb;
    float t = pv_fog(k, z);
    pv_fogcol(k, &fr, &fg, &fb);
    r = r * light / 100;
    g = g * light / 100;
    b = b * light / 100;
    r = (int)(r + (fr - r) * t);
    g = (int)(g + (fg - g) * t);
    b = (int)(b + (fb - b) * t);
    r = r > 255 ? 255 : r;
    g = g > 255 ? 255 : g;
    b = b > 255 ? 255 : b;
    return RGB(r, g, b);
}

static POINT pv_proj(const pv_cam_t *k, float x, float y, float z)
{
    POINT p;
    p.x = k->cx + (int)(k->f * x / z);
    p.y = k->hy + (int)(k->f * (PV_CH - y) / z);
    return p;
}

static void pv_poly(HDC dc, const POINT *pt, int n, COLORREF col)
{
    HBRUSH br = CreateSolidBrush(col), ob = (HBRUSH)SelectObject(dc, br);
    Polygon(dc, pt, n);
    SelectObject(dc, ob);
    DeleteObject(br);
}

/* Bodenpunkt (x, z) im Schatten eines Klotzes? 0 = Licht, sonst Abdunklung in Prozent (Schatten + Kontaktschatten) */
static int pv_ground_shadow(float x, float z)
{
    int i, dark = 0;
    for (i = 0; i < PV_NBOX; i++) {
        const pv_box_t *b = &kPvBox[i];
        float x0 = b->x - b->w / 2, x1 = b->x + b->w / 2, z0 = b->z, z1 = b->z + b->d;
        float t0 = 0, t1 = b->h, a, c, dx, dz, dd;
        /* Punkt - t * Sonne im Grundriss fuer ein t in [0, h]? (Grundriss als Rechteck, Sonne als Strecke) */
        a = (x - x1) / PV_SUNX; c = (x - x0) / PV_SUNX; /* PV_SUNX < 0: t steigt mit x0 -> x1 vertauscht */
        if (a > c) { float s = a; a = c; c = s; }
        t0 = a > t0 ? a : t0; t1 = c < t1 ? c : t1;
        a = (z - z1) / PV_SUNZ; c = (z - z0) / PV_SUNZ;
        if (a > c) { float s = a; a = c; c = s; }
        t0 = a > t0 ? a : t0; t1 = c < t1 ? c : t1;
        if (t0 <= t1) {
            dark = dark > 42 ? dark : 42;
        }
        dx = x < x0 ? x0 - x : x > x1 ? x - x1 : 0; /* Kontaktschatten: dunkler dicht am Fuss */
        dz = z < z0 ? z0 - z : z > z1 ? z - z1 : 0;
        dd = dx * dx + dz * dz;
        if (dd < 0.36f) {
            int ao = (int)(30.0f * (1.0f - dd / 0.36f));
            dark = dark > ao ? dark : ao;
        }
    }
    return dark;
}

/* W681 EXTRAS-PAGE: einfache HUD-Linien ueber der Szene (eigene Grafik, keine Spielbilder): Fadenkreuz mit Kreis,
 * Nickleiter, Kompassband oben, Zahlen, drei Farbbalken unten links und eine rote Warnlampe - schraege und duenne Linien,
 * Schrift und reine Farben zeigen Raster, Dithering und Palette der Extras-Looks. */
static void pv_hud_line(HDC dc, int x0, int y0, int x1, int y1)
{
    MoveToEx(dc, x0, y0, NULL);
    LineTo(dc, x1, y1);
}

static void pv_hud(canvas_t *s, int w, int h)
{
    COLORREF hc = RGB(120, 255, 150);
    int lw = w / 80 + 1, cx = w / 2, cy = h * 50 / 100, r = h / 9, i, fh = h / 10; /* Linien ~ eine PS2-Rasterzelle breit */
    HPEN pen = CreatePen(PS_SOLID, lw, hc), op = (HPEN)SelectObject(s->dc, pen);
    HBRUSH ob = (HBRUSH)SelectObject(s->dc, GetStockObject(NULL_BRUSH));
    HFONT f = CreateFontW(-fh, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          ANTIALIASED_QUALITY, FF_MODERN, L"Consolas");
    HFONT of = (HFONT)SelectObject(s->dc, f);
    Ellipse(s->dc, cx - r, cy - r, cx + r, cy + r); /* Fadenkreuz */
    pv_hud_line(s->dc, cx - r * 2, cy, cx - r / 2, cy);
    pv_hud_line(s->dc, cx + r / 2, cy, cx + r * 2, cy);
    pv_hud_line(s->dc, cx, cy - r * 3 / 2, cx, cy - r / 2);
    for (i = -1; i <= 1; i += 2) { /* Nickleiter, leicht gekippt (Treppchen im groben Raster) */
        int y = cy + i * h * 16 / 100, dy = h / 60;
        pv_hud_line(s->dc, cx - w * 26 / 100, y + dy, cx - w * 14 / 100, y - dy);
        pv_hud_line(s->dc, cx + w * 14 / 100, y + dy, cx + w * 26 / 100, y - dy);
    }
    pv_hud_line(s->dc, w * 38 / 100, h * 9 / 100, w * 84 / 100, h * 9 / 100); /* Kompassband (rechts von SPD) */
    for (i = 0; i <= 10; i++) {
        int x = w * 38 / 100 + (w * 46 / 100) * i / 10;
        pv_hud_line(s->dc, x, h * 9 / 100, x, h * (i % 3 == 0 ? 14 : 11) / 100);
    }
    SetBkMode(s->dc, TRANSPARENT);
    SetTextColor(s->dc, hc);
    TextOutW(s->dc, w * 4 / 100, h * 4 / 100, L"SPD 042", 7);
    {
        SIZE ts;
        GetTextExtentPoint32W(s->dc, L"ALT 118", 7, &ts);
        TextOutW(s->dc, w * 96 / 100 - ts.cx, h * 82 / 100, L"ALT 118", 7); /* rechtsbuendig */
    }
    {
        static const COLORREF kBar[3] = { RGB(60, 220, 90), RGB(250, 190, 40), RGB(235, 50, 40) };
        static const int kLen[3] = { 100, 70, 40 };
        int bx = w * 4 / 100, by = h * 80 / 100, bh = h / 26 + 1, bw = w * 22 / 100;
        SelectObject(s->dc, GetStockObject(NULL_PEN));
        for (i = 0; i < 3; i++) { /* Farbbalken (reine Farben: PS2-Farbtiefe, Game-Boy-Palette, Vaporwave-Verlauf) */
            HBRUSH br = CreateSolidBrush(kBar[i]);
            SelectObject(s->dc, br);
            Rectangle(s->dc, bx, by + i * (bh + bh / 2), bx + bw * kLen[i] / 100, by + i * (bh + bh / 2) + bh);
            SelectObject(s->dc, GetStockObject(NULL_BRUSH));
            DeleteObject(br);
        }
        { /* Warnlampe rechts oben */
            HBRUSH br = CreateSolidBrush(RGB(255, 40, 30));
            int lr = h / 28 + 1, lx = w * 92 / 100, ly = h * 7 / 100;
            SelectObject(s->dc, br);
            Ellipse(s->dc, lx - lr, ly - lr, lx + lr, ly + lr);
            SelectObject(s->dc, GetStockObject(NULL_BRUSH));
            DeleteObject(br);
        }
    }
    SelectObject(s->dc, of);
    DeleteObject(f);
    SelectObject(s->dc, ob);
    SelectObject(s->dc, op);
    DeleteObject(pen);
}

/* Szene auf eine 2x-Leinwand (w x h) zeichnen */
static int pv_scene(canvas_t *s, int w, int h, int fl)
{
    pv_cam_t k;
    int x, y, i, fr, fg, fb, order[PV_NBOX];
    HPEN op;
    if (!cv_make(s, w, h)) {
        return 0;
    }
    k.w = w; k.h = h; k.hy = h * 42 / 100; k.cx = w / 2; k.f = (float)w * 0.62f; k.fl = fl;
    pv_fogcol(&k, &fr, &fg, &fb);
    for (y = 0; y < h; y++) { /* Himmel (oben dunkler) und Boden mit Raster, Lichtkegel der Lampe, Schatten */
        for (x = 0; x < w; x++) {
            int r, g, b;
            if (y <= k.hy) {
                float t = (float)y / (float)(k.hy > 0 ? k.hy : 1);
                r = (int)(64 + (fr - 64) * t); g = (int)(78 + (fg - 78) * t); b = (int)(102 + (fb - 102) * t);
            } else {
                float z = k.f * PV_CH / (float)(y - k.hy), wx = (x - k.cx) * z / k.f, gx, gz, lw;
                COLORREF c;
                int lit = (fl & PVF_SOFT) ? 92 : 100;
                gx = wx / 2.0f - (float)floor(wx / 2.0f);
                gz = z / 2.0f - (float)floor(z / 2.0f);
                lw = 0.03f * (z > 4 ? z / 4 : 1);
                r = 86; g = 90; b = 76;
                if (gx < lw || gz < lw) { r = 112; g = 118; b = 100; }
                if (fl & PVF_SHADOW) {
                    lit -= pv_ground_shadow(wx, z);
                }
                if (fl & PVF_LIGHT) { /* warmer Lichtkegel unter der Lampe */
                    float dx = wx - PV_LAMPX, dz = z - PV_LAMPZ, e = (float)exp(-(dx * dx + dz * dz) / 3.0f);
                    r += (int)(90 * e); g += (int)(62 * e); b += (int)(22 * e);
                    lit += (int)(10 * e);
                }
                c = pv_shade(&k, r, g, b, lit, z);
                r = GetRValue(c); g = GetGValue(c); b = GetBValue(c);
            }
            s->px[y * w + x] = mq_rgb(r, g, b);
        }
    }
    op = (HPEN)SelectObject(s->dc, GetStockObject(NULL_PEN));
    { /* ferne Huegel am Horizont (bei dichtem Nebel fast unsichtbar) */
        POINT hp[12];
        int n = 0;
        COLORREF hc = pv_shade(&k, 70, 80, 74, 100, 75.0f);
        hp[n].x = 0; hp[n++].y = k.hy + 2;
        for (i = 0; i <= 8; i++) {
            hp[n].x = w * i / 8;
            hp[n++].y = k.hy - (h * (i % 3 == 1 ? 9 : i % 3 == 2 ? 5 : 3)) / 100;
        }
        hp[n].x = w; hp[n++].y = k.hy + 2;
        pv_poly(s->dc, hp, n, hc);
    }
    for (i = 0; i < PV_NBOX; i++) {
        order[i] = i;
    }
    for (i = 1; i < PV_NBOX; i++) { /* von hinten nach vorn */
        int j = i, t = order[i];
        while (j > 0 && kPvBox[order[j - 1]].z < kPvBox[t].z) { order[j] = order[j - 1]; j--; }
        order[j] = t;
    }
    for (i = 0; i < PV_NBOX; i++) {
        const pv_box_t *b = &kPvBox[order[i]];
        float x0 = b->x - b->w / 2, x1 = b->x + b->w / 2, z0 = b->z, z1 = b->z + b->d;
        int lf = (fl & PVF_LIGHT) ? 70 : 88, ll = (fl & PVF_LIGHT) ? 46 : 80, lr = (fl & PVF_LIGHT) ? 112 : 92;
        int lt = (fl & PVF_LIGHT) ? 118 : 98;
        POINT q[4];
        if (b->x > 0) { /* linke Seite sichtbar */
            q[0] = pv_proj(&k, x0, 0, z0); q[1] = pv_proj(&k, x0, 0, z1); q[2] = pv_proj(&k, x0, b->h, z1); q[3] = pv_proj(&k, x0, b->h, z0);
            pv_poly(s->dc, q, 4, pv_shade(&k, b->r, b->g, b->b, ll, z0 + b->d / 2));
        } else { /* rechte Seite (Sonnenseite) */
            q[0] = pv_proj(&k, x1, 0, z0); q[1] = pv_proj(&k, x1, 0, z1); q[2] = pv_proj(&k, x1, b->h, z1); q[3] = pv_proj(&k, x1, b->h, z0);
            pv_poly(s->dc, q, 4, pv_shade(&k, b->r, b->g, b->b, lr, z0 + b->d / 2));
        }
        if (b->h < PV_CH) { /* Deckel von oben sichtbar */
            q[0] = pv_proj(&k, x0, b->h, z0); q[1] = pv_proj(&k, x1, b->h, z0); q[2] = pv_proj(&k, x1, b->h, z1); q[3] = pv_proj(&k, x0, b->h, z1);
            pv_poly(s->dc, q, 4, pv_shade(&k, b->r, b->g, b->b, lt, z0 + b->d / 2));
        }
        q[0] = pv_proj(&k, x0, 0, z0); q[1] = pv_proj(&k, x1, 0, z0); q[2] = pv_proj(&k, x1, b->h, z0); q[3] = pv_proj(&k, x0, b->h, z0);
        pv_poly(s->dc, q, 4, pv_shade(&k, b->r, b->g, b->b, lf, z0));
        if ((fl & PVF_SHADOW) && b->h >= PV_CH) { /* Kontaktschatten am Fuss der Vorderseite */
            POINT a0 = pv_proj(&k, x0, 0, z0), a1 = pv_proj(&k, x1, 0, z0), a2 = pv_proj(&k, x0, 0.35f, z0);
            q[0] = a0; q[1] = a1; q[2].x = a1.x; q[2].y = a2.y; q[3] = a2;
            pv_poly(s->dc, q, 4, pv_shade(&k, b->r, b->g, b->b, lf * 70 / 100, z0));
        }
    }
    { /* Lampe: Mast + Kopf */
        POINT m0 = pv_proj(&k, PV_LAMPX, 0, PV_LAMPZ), m1 = pv_proj(&k, PV_LAMPX, PV_LAMPH, PV_LAMPZ), q[4];
        int mw = w / 220 + 1, rr = w / 90 + 2;
        COLORREF bc = (fl & PVF_LIGHT) ? RGB(255, 236, 190) : RGB(214, 206, 176);
        HBRUSH br = CreateSolidBrush(bc), ob;
        q[0].x = m0.x - mw; q[0].y = m0.y; q[1].x = m0.x + mw; q[1].y = m0.y;
        q[2].x = m1.x + mw; q[2].y = m1.y; q[3].x = m1.x - mw; q[3].y = m1.y;
        pv_poly(s->dc, q, 4, pv_shade(&k, 50, 52, 56, 100, PV_LAMPZ));
        ob = (HBRUSH)SelectObject(s->dc, br);
        Ellipse(s->dc, m1.x - rr, m1.y - rr, m1.x + rr, m1.y + rr);
        SelectObject(s->dc, ob);
        DeleteObject(br);
    }
    { /* Sonne tief rechts */
        int sx = w * 80 / 100, sy = k.hy - h * 14 / 100, rr = h / 16 + 1;
        COLORREF sc = (fl & PVF_LIGHT) ? RGB(255, 244, 214) : RGB(214, 214, 206);
        HBRUSH br = CreateSolidBrush(sc), ob = (HBRUSH)SelectObject(s->dc, br);
        Ellipse(s->dc, sx - rr, sy - rr, sx + rr, sy + rr);
        SelectObject(s->dc, ob);
        DeleteObject(br);
    }
    SelectObject(s->dc, op);
    if (fl & PVF_HUD) {
        pv_hud(s, w, h);
    }
    GdiFlush();
    return 1;
}

/* Leuchten (additiv, Gauss) um den Punkt (px, py) im fertigen Bild w x h */
static void pv_glow(uint32_t *out, int w, int h, int px, int py, float sig, int ar, int ag, int ab)
{
    int x, y, r0 = (int)(sig * 3);
    for (y = py - r0; y <= py + r0; y++) {
        if (y < 0 || y >= h) { continue; }
        for (x = px - r0; x <= px + r0; x++) {
            float d2, e;
            uint32_t p;
            if (x < 0 || x >= w) { continue; }
            d2 = (float)((x - px) * (x - px) + (y - py) * (y - py));
            e = (float)exp(-d2 / (2 * sig * sig));
            p = out[y * w + x];
            out[y * w + x] = mq_rgb(mq_ch(p, 16) + (int)(ar * e), mq_ch(p, 8) + (int)(ag * e), mq_ch(p, 0) + (int)(ab * e));
        }
    }
}

static void pv_render(uint32_t *out, int w, int h, int fl)
{
    canvas_t s;
    int x, y;
    memset(&s, 0, sizeof s);
    if (!pv_scene(&s, w * 2, h * 2, fl)) {
        memset(out, 0, (size_t)w * h * 4);
        return;
    }
    if (fl & PVF_SOFT) {
        pv_soft(s.px, w * 2, h * 2, out, w, h);
        for (y = 0; y < h; y++) { /* neutral: etwas weniger Farbe */
            for (x = 0; x < w; x++) {
                uint32_t p = out[y * w + x];
                int r = mq_ch(p, 16), g = mq_ch(p, 8), b = mq_ch(p, 0), l = (r * 77 + g * 150 + b * 29) >> 8;
                out[y * w + x] = mq_rgb(l + (r - l) * 80 / 100, l + (g - l) * 80 / 100, l + (b - l) * 80 / 100);
            }
        }
    } else {
        pv_down2(s.px, w * 2, out, w, h);
    }
    cv_free(&s);
    if (fl & PVF_LIGHT) { /* Leuchten an Lampe und Sonne (Bloom) */
        pv_cam_t k;
        POINT m;
        k.w = w; k.h = h; k.hy = h * 42 / 100; k.cx = w / 2; k.f = (float)w * 0.62f; k.fl = fl;
        m = pv_proj(&k, PV_LAMPX, PV_LAMPH, PV_LAMPZ);
        pv_glow(out, w, h, m.x, m.y, (float)w / 40.0f, 120, 90, 40);
        pv_glow(out, w, h, w * 80 / 100, k.hy - h * 14 / 100, (float)w / 18.0f, 90, 80, 55);
    }
}

#define PV_NC 4 /* Original, Enhanced, Remastered SB, Remastered LoC */
static uint32_t *g_pv_px[PV_NC];
static int g_pv_w[PV_NC], g_pv_h[PV_NC];

void gfx_preview_paint(canvas_t *c, int w, int h, int p, int sel, int dis, int vivid)
{
    static const int kFl[PV_NC] = { PVF_SOFT, PVF_LIGHT, PVF_LIGHT | PVF_SHADOW | PVF_FAR, PVF_LIGHT | PVF_FAR };
    int k;
    if (p < LGP_ORIGINAL || p > LGP_REMASTERED || w < 8 || h < 8) {
        return;
    }
    k = p == LGP_REMASTERED && g_game == LGAME_LOC ? 3 : p; /* LoC-Remastered: Enhanced + weite Sicht (ohne Schatten) */
    if (!g_pv_px[k] || g_pv_w[k] != w || g_pv_h[k] != h) {
        free(g_pv_px[k]);
        g_pv_px[k] = (uint32_t *)malloc((size_t)w * h * 4);
        g_pv_w[k] = w;
        g_pv_h[k] = h;
        if (g_pv_px[k]) { pv_render(g_pv_px[k], w, h, kFl[k]); }
    }
    if (!g_pv_px[k] || !c->px || c->w < w || c->h < h) {
        return;
    }
    pv_blit(c, g_pv_px[k], w, h, sel, dis, vivid && p != LGP_ORIGINAL);
}

/* W681 EXTRAS-PAGE: Motiv der Extras-Kacheln (Seite Extras, launcher_gui_iface.c) - Testszene wie Remastered SB (Licht,
 * Schatten, weite Sicht) mit HUD-Linien, w x h, zwischengespeichert (keine Spielbilder) */
static uint32_t *g_motif_px;
static int g_motif_w, g_motif_h;

const uint32_t *pv_motif_px(int w, int h)
{
    if (w < 8 || h < 8) {
        return NULL;
    }
    if (!g_motif_px || g_motif_w != w || g_motif_h != h) {
        free(g_motif_px);
        g_motif_px = (uint32_t *)malloc((size_t)w * h * 4);
        g_motif_w = w;
        g_motif_h = h;
        if (g_motif_px) {
            pv_render(g_motif_px, w, h, PVF_LIGHT | PVF_SHADOW | PVF_FAR | PVF_HUD);
        }
    }
    return g_motif_px;
}
