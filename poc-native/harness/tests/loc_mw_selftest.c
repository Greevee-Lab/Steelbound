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
static int g_w860_mode; /* W860: Netzweg-Filter (loc_boot.c im Spiel) */
int loc_netmenu_mode(void) { return g_w860_mode; }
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
    if (!strcmp(key, "ovl.mw_sl")) s = g_de ? L"OFFENE LOBBYS" : L"OPEN LOBBIES"; /* W870: Bildbeleg Lobbyliste */
    if (!strcmp(key, "ovl.mw_qm")) s = L"QUICK MATCHES";
    if (!strcmp(key, "ovl.mw_cr")) s = g_de ? L"KAMPAGNENRÄUME" : L"CAMPAIGN ROOMS";
    if (!strcmp(key, "ovl.mw_waiting")) s = g_de ? L"%d warten" : L"%d waiting";
    if (!strcmp(key, "ovl.mw_s_online")) s = g_de ? L"JETZT ONLINE" : L"ONLINE NOW";           /* W947 */
    if (!strcmp(key, "ovl.mw_s_waiting")) s = g_de ? L"Spieler warten" : L"Players waiting"; /* W947 */
    if (!strcmp(key, "ovl.mw_s_sl")) s = g_de ? L"Offene Lobbys" : L"Open lobbies";         /* W947 */
    if (!strcmp(key, "ovl.mw_s_qm")) s = L"Quick matches";                                    /* W947 */
    if (!strcmp(key, "ovl.mw_s_cr")) s = g_de ? L"Kampagnenr\u00E4ume" : L"Campaign rooms";   /* W947 */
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

/* zusammengesetzte Flaeche (P->pm, w x h) als BMP auf dunklem Grund */
static void write_panel_bmp(const mw_panel *P, const char *path, unsigned w, unsigned h)
{
    unsigned i, *buf;
    BITMAPFILEHEADER fh;
    BITMAPINFOHEADER ih;
    FILE *f;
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

/* Kopfzeile als BMP (auf dunklem Grund), fy = Skalierung */
static void write_bmp(const char *path, int old, const char *name, float fy)
{
    mw_panel *P = &s_cp;
    lmi_camp c;
    float x0 = OVS_LP_PAD + OVS_LP_INSET, x1 = CW - OVS_LP_PAD, y;
    unsigned w = (unsigned)ovs_px(fy, CW), h = (unsigned)ovs_px(fy, 34.0f);
    memset(&c, 0, sizeof c);
    snprintf(c.name, sizeof c.name, "%s", name);
    c.round = 1; c.turn = 2; c.turns = 8;
    P->ni = 0;
    y = old ? old_title(P, fy, &c, x0, x1, OVS_LP_PAD) : mw_left_title(P, fy, &c, x0, x1, OVS_LP_PAD);
    (void)y;
    if (!mw_compose(P, fy, w, h)) return;
    write_panel_bmp(P, path, w, h);
}

/* W870 LOBBY-NAMES: Lobbyliste des Menue-Widgets - normale Lobbys ohne Marke, Lobbys mit Hilfen "ASSISTS"
 * (ganz lesbar), Live-Bloecke (Quick Match, Kampagnenraeume) ohne Marke. bmp != NULL: Bildbeleg. */
static void w870_case(float fy, const char *bmp)
{
    static const struct { const char *host; int mode, pl; } sl[3] = {
        { "Falcon", LMI_MODE_SIM, 2 }, { "Kestrel", LMI_MODE_ARCADE, 3 }, { "Guest-Owl", LMI_MODE_SIM, 1 } };
    mw_snap sn;
    mw_panel *P = &s_rp;
    int i, k, tags = 0, old = 0;
    memset(&sn, 0, sizeof sn);
    sn.content = LW_C_SL | LW_C_QM | LW_C_CR;
    sn.mi.b[0].n = sn.mi.b[0].open = sn.mi.b[0].ne = 3;
    sn.mi.b[0].wait = 6;
    for (k = 0; k < 3; k++) {
        lmi_entry *e = &sn.mi.b[0].e[k];
        strcpy_s(e->host, sizeof e->host, sl[k].host);
        e->mode = (uint8_t)sl[k].mode;
        e->players = (uint8_t)sl[k].pl;
        e->maxp = 4;
        e->pc = (uint8_t)(1 + k);
    }
    sn.mi.b[1].n = sn.mi.b[1].open = sn.mi.b[1].ne = 1; /* Live: lmi_parse liefert dort nie arcade (W870) */
    strcpy_s(sn.mi.b[1].e[0].host, sizeof sn.mi.b[1].e[0].host, "Harrier");
    sn.mi.b[1].e[0].mode = LMI_MODE_SIM;
    sn.mi.b[1].e[0].players = 1;
    sn.mi.b[1].e[0].maxp = 10;
    sn.mi.b[1].e[0].pc = 1;
    sn.mi.b[2].n = sn.mi.b[2].open = sn.mi.b[2].ne = 1;
    strcpy_s(sn.mi.b[2].e[0].host, sizeof sn.mi.b[2].e[0].host, "Osprey");
    sn.mi.b[2].e[0].players = 2;
    sn.mi.b[2].e[0].pc = 2;
    CHECK(mw_render_right(&sn, fy), "W870 fy=%.2f: Lobbyliste gerendert", fy);
    for (i = 0; i < P->ni; i++) {
        mw_item *it = &P->it[i];
        if (it->kind) continue;
        if (!wcscmp(it->txt, L"SIM") || !wcscmp(it->txt, L"ARCADE")) old++;
        if (!wcscmp(it->txt, L"ASSISTS")) {
            tags++;
            CHECK(it->bg == OVS_RGB_ARCADE_BG && it->bga > 0.0f, "W870 fy=%.2f: Marke ASSISTS in der bisherigen Arcade-Farbe (0x%06X/0x%06X, %.2f)", fy, it->bg, OVS_RGB_ARCADE_BG, it->bga);
            CHECK(mw_text_w(P, fy, 2, it->txt) * fy <= (float)(it->r.right - it->r.left) + 0.5f,
                  "W870 fy=%.2f: Marke ASSISTS abgeschnitten (%.1f > %ld)", fy, mw_text_w(P, fy, 2, it->txt) * fy,
                  it->r.right - it->r.left);
        }
    }
    CHECK(tags == 1 && old == 0, "W870 fy=%.2f: genau eine Marke ASSISTS (%d), keine SIM/ARCADE (%d)", fy, tags, old);
    if (bmp) write_panel_bmp(P, bmp, P->w, P->h);
}

/* W860 ISSUE-260: online (steelnet + Xbox Live) ohne System-Link-Block, CONNECTION TYPE mit 2 Zeilen; LAN nur 2 Zeilen */
static void w860_case(void)
{
    lmi_info mi;
    mw_snap a, b, c;
    int na, nb;
    memset(&mi, 0, sizeof mi);
    g_w860_mode = LNM_ALL;
    lmw_update(1, LW_SCR_CONNECT, &mi, 0u);
    a = s_snap;
    g_w860_mode = LNM_ONLINE;
    lmw_update(1, LW_SCR_CONNECT, &mi, 0u);
    b = s_snap;
    g_w860_mode = LNM_LAN;
    lmw_update(1, LW_SCR_CONNECT, &mi, 0u);
    c = s_snap;
    g_w860_mode = LNM_ALL;
    CHECK((a.content & LW_C_SL) && !(b.content & LW_C_SL) && (a.content & ~LW_C_SL) == b.content,
          "W860: online ohne System-Link-Block, sonst gleich (0x%X / 0x%X)", a.content, b.content);
    CHECK(c.content == (a.content & ~(LW_C_QM | LW_C_CR)), "W860/W947: LAN nur System Link (Xbox-Live-Bloecke aus)");
    CHECK(a.crows == 3 && b.crows == 2 && c.crows == 2, "W860: Zeilen CONNECTION TYPE %d/%d/%d", a.crows, b.crows, c.crows);
    CHECK(fabsf(mw_sum_h(&a) - mw_sum_h(&b) - OVS_LP_LH) < 0.01f, "W860: Zusammenfassung eine Zeile niedriger");
    mw_render_sum(&a, 1.0f, 300u, 0u, NULL);
    na = s_sp.ni;
    mw_render_sum(&b, 1.0f, 300u, 0u, NULL);
    nb = s_sp.ni;
    CHECK(na - nb == 2, "W860: Zusammenfassung ohne Zeile 'Open lobbies' (Elemente %d -> %d)", na, nb);
    printf("W860: Netzweg-Filter im Widget geprueft\n");
}

/* W947 LOBBY-WIDGET-MODE (#273): Widget nur mit Lobbys des Netzwegs (online mit Gamertag: Xbox Live; ohne Gamertag
 * und LAN: System Link; Filter aus: alles). Zaehler ("Players waiting", Zahlen je Block) und Leerzustand passen zur
 * gefilterten Liste. Schalter wie im Spiel (g_cfg + loc_netmenu_mode). */
static void w947_set(int filter, int live, int lan)
{
    g_cfg.loc_menu_net_filter = filter;
    g_cfg.loc_boot = 1;
    g_cfg.loc_live = live;
    g_cfg.loc_lan = lan;
    g_w860_mode = lnm_mode(filter, 1, live, lan, 0); /* wie loc_netmenu_install */
}

static int w947_find(const mw_panel *P, const wchar_t *t) /* Index des Elements mit Text t, -1 = fehlt */
{
    int i;
    for (i = 0; i < P->ni; i++)
        if (P->it[i].kind == 0 && wcscmp(P->it[i].txt, t) == 0) return i;
    return -1;
}

static int w947_has_prefix(const mw_panel *P, const wchar_t *t)
{
    int i;
    for (i = 0; i < P->ni; i++)
        if (P->it[i].kind == 0 && wcsncmp(P->it[i].txt, t, wcslen(t)) == 0) return 1;
    return 0;
}

static const wchar_t *w947_val(const mw_panel *P, const wchar_t *lab) /* Wert der Zeile lab der Zusammenfassung */
{
    int i = w947_find(P, lab);
    return i >= 0 && i + 1 < P->ni ? P->it[i + 1].txt : L"?";
}

static void w947_case(const char *bmp)
{
    static const char *const host[3] = { "Falcon", "Harrier", "Osprey" };
    static const char *const nm[4] = { "alle", "online", "ohne_gamertag", "lan" };
    static const int cfg[4][3] = { { 0, 1, 0 }, { 1, 1, 0 }, { 1, 0, 0 }, { 1, 0, 1 } }; /* filter, live, lan */
    lmi_info mi;
    mw_snap sn[4];
    int m, k;
    char path[512];
    memset(&mi, 0, sizeof mi);
    for (k = 0; k < LMI_BLOCKS; k++) { /* je Block eine offene Lobby, wartend 2 / 3 / 4 */
        mi.b[k].n = mi.b[k].open = mi.b[k].ne = 1;
        mi.b[k].wait = 2 + k;
        strcpy_s(mi.b[k].e[0].host, sizeof mi.b[k].e[0].host, host[k]);
        mi.b[k].e[0].players = (uint8_t)(1 + k);
        mi.b[k].e[0].maxp = 8;
        mi.b[k].e[0].pc = 1;
    }
    for (m = 0; m < 4; m++) {
        w947_set(cfg[m][0], cfg[m][1], cfg[m][2]);
        lmw_update(1, LW_SCR_CONNECT, &mi, 0u);
        sn[m] = s_snap;
    }
    CHECK(lmw_net() == LW_NET_SL, "W947: LAN -> Netzweg System Link (%d)", lmw_net());
    CHECK(sn[0].show && sn[0].content == lw_screen_content(LW_SCR_CONNECT), "W947: Filter aus -> alle Bloecke wie bisher");
    CHECK(sn[1].show && !(sn[1].content & LW_C_SL) && (sn[1].content & LW_C_QM) && (sn[1].content & LW_C_CR),
          "W947: online mit Gamertag -> ohne System Link (0x%X)", sn[1].content);
    CHECK(sn[2].show && (sn[2].content & LW_C_SL) && !(sn[2].content & (LW_C_QM | LW_C_CR)),
          "W947: online ohne Gamertag -> nur System Link (0x%X)", sn[2].content);
    CHECK(sn[3].content == sn[2].content, "W947: LAN wie ohne Gamertag (nur System Link)");
    for (m = 0; m < 4; m++) {
        static const wchar_t *const want_wait[4] = { L"9", L"7", L"2", L"2" };
        const int sl = m != 1, live = m <= 1;
        g_de = 0;
        CHECK(mw_render_right(&sn[m], 1.0f), "W947 %s: Lobbyliste gerendert", nm[m]);
        CHECK(w947_has_prefix(&s_rp, L"OPEN LOBBIES") == sl && w947_has_prefix(&s_rp, L"QUICK MATCHES") == live &&
                  w947_has_prefix(&s_rp, L"CAMPAIGN ROOMS") == live,
              "W947 %s: Bloecke der Lobbyliste (sl %d, live %d)", nm[m], sl, live);
        CHECK((w947_find(&s_rp, L"Falcon") >= 0) == sl && (w947_find(&s_rp, L"Harrier") >= 0) == live &&
                  (w947_find(&s_rp, L"Osprey") >= 0) == live,
              "W947 %s: nur Eintraege des Netzwegs", nm[m]);
        CHECK(mw_render_sum(&sn[m], 1.0f, 300u, 0u, NULL), "W947 %s: Zusammenfassung gerendert", nm[m]);
        CHECK(wcscmp(w947_val(&s_sp, L"Players waiting"), want_wait[m]) == 0,
              "W947 %s: 'Players waiting' zaehlt nur Bloecke des Netzwegs (%ls, erwartet %ls)", nm[m],
              w947_val(&s_sp, L"Players waiting"), want_wait[m]);
        CHECK((w947_find(&s_sp, L"Open lobbies") >= 0) == sl && (w947_find(&s_sp, L"Quick matches") >= 0) == live &&
                  (w947_find(&s_sp, L"Campaign rooms") >= 0) == live,
              "W947 %s: Zeilen der Zusammenfassung", nm[m]);
        CHECK(fabsf(mw_sum_h(&sn[m]) - (OVS_LP_PAD + OVS_LP_HEAD + (float)(1 + sl + 2 * live) * OVS_LP_LH + OVS_LP_PAD)) < 0.01f,
              "W947 %s: Hoehe der Zusammenfassung passt zu den Zeilen", nm[m]);
        if (bmp) {
            for (k = 0; k < 2; k++) {
                g_de = k;
                mw_render_right(&sn[m], 3.0f);
                snprintf(path, sizeof path, "%s_rechts_%s_%s.bmp", bmp, nm[m], k ? "de" : "en");
                write_panel_bmp(&s_rp, path, s_rp.w, s_rp.h);
                mw_render_sum(&sn[m], 3.0f, 900u, 0u, NULL);
                snprintf(path, sizeof path, "%s_summe_%s_%s.bmp", bmp, nm[m], k ? "de" : "en");
                write_panel_bmp(&s_sp, path, s_sp.w, s_sp.h);
            }
            g_de = 0;
        }
    }
    /* Leerzustand: im System-Link-Weg ohne offene System-Link-Lobby "OPEN LOBBIES  0", keine fremden Lobbys */
    w947_set(1, 0, 0);
    mi.b[0].n = mi.b[0].open = mi.b[0].ne = mi.b[0].wait = 0;
    lmw_update(1, LW_SCR_CONNECT, &mi, 0u);
    CHECK(s_snap.show && mw_render_right(&s_snap, 1.0f), "W947: Leerzustand gerendert");
    CHECK(w947_find(&s_rp, L"OPEN LOBBIES  0") >= 0 && !w947_has_prefix(&s_rp, L"QUICK") && w947_find(&s_rp, L"Harrier") < 0,
          "W947: Leerzustand 'OPEN LOBBIES  0' ohne Xbox-Live-Lobbys");
    mw_render_sum(&s_snap, 1.0f, 300u, 0u, NULL);
    CHECK(wcscmp(w947_val(&s_sp, L"Players waiting"), L"0") == 0 && wcscmp(w947_val(&s_sp, L"Open lobbies"), L"0") == 0,
          "W947: Leerzustand Zusammenfassung 0 / 0 (Xbox-Live-Wartende nicht gezaehlt)");
    if (bmp) {
        for (k = 0; k < 2; k++) {
            g_de = k;
            mw_render_right(&s_snap, 3.0f);
            snprintf(path, sizeof path, "%s_rechts_leer_%s.bmp", bmp, k ? "de" : "en");
            write_panel_bmp(&s_rp, path, s_rp.w, s_rp.h);
        }
        g_de = 0;
    }
    /* Seiten ohne Block des Netzwegs: kein Widget (vorher Inhalt 0 -> Verteilung aller drei Bloecke) */
    w947_set(1, 1, 0);
    lmw_update(1, 1, &mi, 0u);
    CHECK(!s_snap.show && s_snap.content == 0u, "W947: System-Link-Seite online mit Gamertag -> kein Widget");
    w947_set(1, 0, 1);
    lmw_update(1, LW_SCR_MP, &mi, 0u);
    CHECK(!s_snap.show, "W947: Mission-Play-Seite im LAN -> kein Widget");
    w947_set(0, 1, 0);
    lmw_update(1, 1, &mi, 0u);
    CHECK(s_snap.show && s_snap.content == LW_C_SL, "W947: Filter aus -> System-Link-Seite wie bisher");
    memset(&g_cfg, 0, sizeof g_cfg);
    g_w860_mode = LNM_ALL;
    printf("W947: Netzweg im Widget geprueft\n");
}

int main(int argc, char **argv)
{
    static const char *const names[] = { "Season 1", "S1", "Season 12", "Neutral Zone Season 123", "Winter Offensive Season 1234", "Saison 1" };
    static const float fys[] = { 0.6f, 1.0f, 1.5f, 2.0f, 3.0f };
    int style, de, ni, fi;
    if (argc >= 3 && !strcmp(argv[1], "--bmp947")) { /* W947: Bildbelege Lobbyliste + Zusammenfassung je Netzweg, EN/DE */
        w947_case(argv[2]);
        printf("loc_mw_selftest --bmp947: %d Pruefungen, %d Fehler\n", g_n, g_fail);
        return g_fail ? 1 : 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "--bmp870")) { /* W870: Bildbelege Lobbyliste des Menue-Widgets, EN und DE, je Stil */
        char path[512];
        for (style = 0; style < 3; style++) {
            const ovs_theme_t *prev = ovs_theme_scope(style);
            for (de = 0; de < 2; de++) {
                g_de = de;
                snprintf(path, sizeof path, "%s_menuwidget_s%d_%s.bmp", argv[2], style, de ? "de" : "en");
                w870_case(3.0f, path);
            }
            ovs_theme_unscope(prev);
        }
        return g_fail ? 1 : 0;
    }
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
    w860_case(); /* W860 ISSUE-260 */
    w947_case(NULL); /* W947 LOBBY-WIDGET-MODE (#273) */
    for (style = 0; style < 3; style++) { /* W870 LOBBY-NAMES: alle Stile und Skalierungen */
        const ovs_theme_t *prev = ovs_theme_scope(style);
        for (fi = 0; fi < (int)(sizeof fys / sizeof *fys); fi++) w870_case(fys[fi], NULL);
        ovs_theme_unscope(prev);
    }
    printf("loc_mw_selftest: %d Pruefungen, %d Fehler\n", g_n, g_fail);
    return g_fail ? 1 : 0;
}
