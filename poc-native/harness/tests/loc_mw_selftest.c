/* loc_mw_selftest.c - W776 LOC-MW-ROUND: Kopfzeile Saison + Runde/Zug im Kampagnenfeld des Menue-Widgets.
 * Bindet loc_menuwidget.c direkt ein (statische Funktion mw_left_title) und prueft mit den echten Schriftmassen:
 * enge und breite Faelle, EN und DE, alle Overlay-Stile, mehrere Skalierungen. Regeln: die Rechtecke der Kopfzeile
 * ueberlappen nie, die Runde-Zeile ist nie abgeschnitten (gemessene Breite <= Rechteck), nur der Name darf
 * gekuerzt werden. Kein Spielstart, keine Spieldaten, synthetische Namen. */
#include "../src/loc_menuwidget.c"
#include "ovs_ttf.h"
#include "sb_overlay.h"
#include "render_dsc.h"

static int g_fail, g_n;
static int g_de;

#define CHECK(c, ...) do { g_n++; if (!(c)) { g_fail++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* Stubs fuer alles, was loc_menuwidget.c sonst aus dem Spiel zieht */
unsigned g_bb_w = 1280, g_bb_h = 720;
hcfg_t g_cfg;
int g_sba_loc = 1;
int g_loc_wide = 1;
unsigned g_present_no;
ID3D11Device *g_dev;
ID3D11DeviceContext *g_ctx;
sb_dsc_t g_dsc;
void sb_ctx_enter(void) {}
void sb_ctx_leave(void) {}
int sb_aspect_side_bars(void) { return 0; }
int sb_ovl_open(void) { return 0; }
void sb_ovl_save_take(sb_ovl_save_t *s, struct ID3D11RenderTargetView *rtv, unsigned x, unsigned y, unsigned w, unsigned h)
{ (void)s; (void)rtv; (void)x; (void)y; (void)w; (void)h; }
void sb_ovl_save_put(sb_ovl_save_t *s) { (void)s; }
int ovs_gamefont_ensure(int which) { (void)which; return 0; }
void audio_ui_play(unsigned slot, const void *wfx, const void *data, unsigned len, int db100)
{ (void)slot; (void)wfx; (void)data; (void)len; (void)db100; }
int loc_audio_ui_wave(const char *name, unsigned char wfx[20], unsigned char **data, unsigned *len, int *db100)
{ (void)name; (void)wfx; (void)data; (void)len; (void)db100; return 0; }
int sb_ovl_quad(struct ID3D11RenderTargetView *rtv, struct ID3D11ShaderResourceView *srv, unsigned x0, unsigned y0,
                unsigned w, unsigned h)
{ (void)rtv; (void)srv; (void)x0; (void)y0; (void)w; (void)h; return 0; }
void ovs_bmf_free(ovs_bmf_t *f) { (void)f; }
int krnl_read_d(void) { return 0; }
int krnl_read_d_range(void) { return 0; }
void hlog_msg(int level, const char *fmt, ...) { (void)level; (void)fmt; }
int sb_lang_w(const char *key, wchar_t *out, int cap)
{
    const wchar_t *s = NULL;
    if (!strcmp(key, "ovl.mw_round")) s = g_de ? L"RUNDE %d \u00B7 ZUG %d/%d" : L"ROUND %d \u00B7 TURN %d/%d";
    if (!s) return -1;
    wcsncpy_s(out, (size_t)cap, s, _TRUNCATE);
    return 0;
}

static void run_case(const char *name, int round, int turn, int turns, float fy)
{
    mw_panel *P = &s_cp;
    lmi_camp c;
    wchar_t rd[48], nm[48];
    float x0 = OVS_LP_PAD + OVS_LP_INSET, x1 = CW - OVS_LP_PAD, yend;
    int i, j, round_item = -1;
    memset(&c, 0, sizeof c);
    snprintf(c.name, sizeof c.name, "%s", name);
    c.round = round;
    c.turn = turn;
    c.turns = turns;
    P->ni = 0;
    yend = mw_left_title(P, fy, &c, x0, x1, OVS_LP_PAD);
    CHECK(P->ni == 2, "%s fy=%.2f: 2 Rechtecke erwartet, %d", name, fy, P->ni);
    CHECK(yend > OVS_LP_PAD, "%s: y nicht weitergerueckt", name);
    if (P->ni != 2) return;
    /* keine Ueberlappung der Rechtecke zweier Texte (gleiche Zeile), alles innerhalb der Flaeche */
    for (i = 0; i < P->ni; i++) {
        CHECK(P->it[i].r.left >= ovs_px(fy, x0) && P->it[i].r.right <= ovs_px(fy, x1), "%s: Rechteck %d ausserhalb", name, i);
        for (j = i + 1; j < P->ni; j++) {
            int same_row = P->it[i].r.top < P->it[j].r.bottom && P->it[j].r.top < P->it[i].r.bottom;
            int cross = P->it[i].r.left < P->it[j].r.right && P->it[j].r.left < P->it[i].r.right;
            CHECK(!(same_row && cross), "%s fy=%.2f: Rechtecke %d und %d ueberlappen", name, fy, i, j);
        }
    }
    for (i = 0; i < P->ni; i++)
        if (P->it[i].font == 3) round_item = i;
    CHECK(round_item >= 0, "Runde-Element fehlt");
    if (round_item < 0) return;
    mw_lang("ovl.mw_round", rd, 48);
    _snwprintf_s(rd, 48, _TRUNCATE, g_de ? L"RUNDE %d \u00B7 ZUG %d/%d" : L"ROUND %d \u00B7 TURN %d/%d", round, turn, turns);
    CHECK(wcscmp(P->it[round_item].txt, rd) == 0, "%s: Runde-Text verfaelscht", name);
    /* die Runde ist nie abgeschnitten: gemessene Breite passt ins Rechteck */
    CHECK(mw_text_w(P, fy, 3, rd) * fy <= (float)(P->it[round_item].r.right - P->it[round_item].r.left) + 0.5f,
          "%s fy=%.2f de=%d: Runde abgeschnitten (%.1f > %ld)", name, fy, g_de, mw_text_w(P, fy, 3, rd) * fy,
          P->it[round_item].r.right - P->it[round_item].r.left);
    /* der Name steht unveraendert (Kuerzen macht nur die Ausgabe mit DT_END_ELLIPSIS) */
    MultiByteToWideChar(CP_UTF8, 0, name, -1, nm, 48);
    CHECK(wcscmp(P->it[1 - round_item].txt, nm) == 0, "%s: Name verfaelscht", name);
    CHECK((P->it[1 - round_item].fmt & DT_END_ELLIPSIS) != 0, "%s: Name ohne Auslassung", name);
}

/* nur fuer den Bildbeleg (--bmp): die Kopfzeile wie vor W776 (feste Spalte 76 Einheiten) */
static float old_title(mw_panel *P, float fy, const lmi_camp *c, float x0, float x1, float y)
{
    wchar_t fmt[64];
    mw_item *p = mw_add(P, 0, fy, x0, x1 - 78.0f, y, y + C_L1, OVS_RGB_ACCENT, 0, DT_LEFT | DT_END_ELLIPSIS);
    if (p) MultiByteToWideChar(CP_UTF8, 0, c->name, -1, p->txt, 48);
    mw_lang("ovl.mw_round", fmt, 64);
    p = mw_add(P, 0, fy, x1 - 76.0f, x1, y, y + C_L1, OVS_RGB_DIM, 3, DT_RIGHT);
    if (p) _snwprintf_s(p->txt, 48, _TRUNCATE, fmt, c->round, c->turn, c->turns);
    return y + C_L1;
}

/* Kopfzeile als BMP (auf dunklem Grund), fy = Skalierung */
static void write_bmp(const char *path, int old, const char *name, float fy)
{
    mw_panel *P = &s_cp;
    lmi_camp c;
    float x0 = OVS_LP_PAD + OVS_LP_INSET, x1 = CW - OVS_LP_PAD, y;
    unsigned w = (unsigned)ovs_px(fy, CW), h = (unsigned)ovs_px(fy, 34.0f), i;
    unsigned *buf;
    BITMAPFILEHEADER fh;
    BITMAPINFOHEADER ih;
    FILE *f;
    memset(&c, 0, sizeof c);
    snprintf(c.name, sizeof c.name, "%s", name);
    c.round = 1; c.turn = 2; c.turns = 8;
    P->ni = 0;
    y = old ? old_title(P, fy, &c, x0, x1, OVS_LP_PAD) : mw_left_title(P, fy, &c, x0, x1, OVS_LP_PAD);
    (void)y;
    if (!mw_compose(P, fy, w, h)) return;
    buf = (unsigned *)malloc((size_t)w * h * 4u);
    if (!buf) return;
    for (i = 0; i < w * h; i++) { /* vormultipliziert ueber 0x30383F */
        unsigned px = P->pm[i], a = px >> 24, bg = 0x30383Fu, ch;
        unsigned out = 0;
        for (ch = 0; ch < 24; ch += 8) out |= (((px >> ch) & 255u) + (((bg >> ch) & 255u) * (255u - a)) / 255u) << ch;
        buf[i] = out;
    }
    memset(&fh, 0, sizeof fh); memset(&ih, 0, sizeof ih);
    fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + w * h * 4u;
    ih.biSize = sizeof ih; ih.biWidth = (LONG)w; ih.biHeight = -(LONG)h; ih.biPlanes = 1; ih.biBitCount = 32;
    f = fopen(path, "wb");
    if (f) { fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f); fwrite(buf, 4, (size_t)w * h, f); fclose(f); }
    free(buf);
}

int main(int argc, char **argv)
{
    static const char *const names[] = { "Season 1", "S1", "Season 12", "Neutral Zone Season 123", "Winter Offensive Season 1234", "Saison 1" };
    static const float fys[] = { 0.6f, 1.0f, 1.5f, 2.0f, 3.0f };
    int style, de, ni, fi;
    if (argc >= 3 && !strcmp(argv[1], "--bmp")) { /* Bildbelege: vorher/nachher, EN und DE, je Stil */
        char path[512];
        for (style = 0; style < 3; style++) {
            const ovs_theme_t *prev = ovs_theme_scope(style);
            for (de = 0; de < 2; de++) {
                g_de = de;
                snprintf(path, sizeof path, "%s_s%d_%s_vorher.bmp", argv[2], style, de ? "de" : "en");
                write_bmp(path, 1, "Season 1", 3.0f);
                snprintf(path, sizeof path, "%s_s%d_%s_nachher.bmp", argv[2], style, de ? "de" : "en");
                write_bmp(path, 0, "Season 1", 3.0f);
                snprintf(path, sizeof path, "%s_s%d_%s_lang_nachher.bmp", argv[2], style, de ? "de" : "en");
                write_bmp(path, 0, "Winter Offensive Season 1234", 3.0f);
            }
            ovs_theme_unscope(prev);
        }
        return 0;
    }
    for (style = 0; style < 3; style++) {
        const ovs_theme_t *prev = ovs_theme_scope(style);
        for (de = 0; de < 2; de++) {
            g_de = de;
            for (ni = 0; ni < (int)(sizeof names / sizeof *names); ni++)
                for (fi = 0; fi < (int)(sizeof fys / sizeof *fys); fi++) {
                    run_case(names[ni], 1, 2, 8, fys[fi]);
                    run_case(names[ni], 12, 10, 12, fys[fi]);
                }
        }
        ovs_theme_unscope(prev);
    }
    printf("loc_mw_selftest: %d Pruefungen, %d Fehler\n", g_n, g_fail);
    return g_fail ? 1 : 0;
}
