/* launcher_gui_test_w650.c - W650 PACK-MGR: GUI-Selbsttest Packs > Community (GameBanana) (Fall 74w) und Beleg-
 * Zustaende fuer --ui-shot packs --state gb_*. Laeuft im offenen Test-Fenster (ausserhalb des Bildschirms, ohne Fokus),
 * ohne Internet: Attrappen-Transport mit Antworten in der Form der echten API, synthetische Packs im Temp-Ordner
 * (SB_PACKS_DIR), Auftraege sofort im Fenster-Thread (g_gbc_sync). Prueft:
 *  1 Seite Packs auf "Installed": keine einzige Netzanfrage; Unterpunkte sichtbar; Community-Elemente unsichtbar
 *  2 Community ohne Spielseite: Hinweis + "Wie legt man eine an", 24-h-Cache (zweites Oeffnen ohne Anfrage)
 *  3 Spielseite gefunden: Liste, Vorschaubilder nur von images.gamebanana.com
 *  4 Mod ohne .zip/.sbpack: grau, kein Installieren
 *  5 Mod mit zwei Dateien: Vorauswahl neueste; manuell installiertes Pack gleicher id (aelter, aus, Platz 1) wird nach
 *    Rueckfrage ersetzt - Platz, Aus-Zustand und Dateiname bleiben, Herkunftsdatei kommt dazu; Sprung nach Installed
 *  6 gleiche Version + Inhalt: "bereits installiert"; aeltere Datei: Rueckfrage, bei Nein bleibt alles
 *  7 LoC-Pack im SB-Reiter: Meldung, nichts installiert
 *  8 Update-Pruefung (Knopf): neuere Datei -> "Update verfuegbar" (auch im Reiter Installed)
 *  9 Entfernen: Herkunftsdatei geht mit */
#include "launcher_gui_int.h"

#define WHYF(fmt, ...) do { if (!why[0]) { _snprintf_s(why, sizeof why, _TRUNCATE, fmt, __VA_ARGS__); } } while (0)

int packs_fixture_zip(const char *dir, const char *zpath);
void packs_fixture_rm(const char *dir);
int lgb_t_mk_pack(const char *base, const char *name, const char *id, const char *ver, const char *game_json,
                  char *dir, size_t cap);
int lgb_t_zip_sbpack(const char *zpath, const char *inner_name, const char *sbpack, int deflate);
void gbc_test_transport(lgb_transport_fn fn, void *ctx);
void gbc_test_reset(void);
int gbc_test_state(int *gs, int *nlist, int *sel, int *nf, int *installing);
void gbc_test_select(int row);
int gbc_test_rowfmt(int row);
int gbc_test_update_known(int mod);
void gbc_test_progress(int on, long long done, long long total);

/* ---------------- Attrappe ---------------- */
typedef struct {
    char url[400];
    int status;
    char *body;  /* eigener Speicher */
    char file[1200];
} w650_route_t;
static w650_route_t g_rt[24];
static int g_nrt, g_rt_img;

static void w650_routes_clear(void)
{
    int i;
    for (i = 0; i < g_nrt; i++) {
        free(g_rt[i].body);
    }
    memset(g_rt, 0, sizeof g_rt);
    g_nrt = 0;
    g_rt_img = 0;
}

static void w650_route(const char *url, int status, const char *body, const char *file)
{
    w650_route_t *r;
    int i;
    for (i = 0; i < g_nrt; i++) { /* gleiche URL ersetzen */
        if (strcmp(g_rt[i].url, url) == 0) {
            free(g_rt[i].body);
            memset(&g_rt[i], 0, sizeof g_rt[i]);
            break;
        }
    }
    if (i == g_nrt) {
        if (g_nrt >= 24) {
            return;
        }
        g_nrt++;
    }
    r = &g_rt[i];
    strcpy_s(r->url, sizeof r->url, url);
    r->status = status;
    if (body) {
        size_t n = strlen(body) + 1;
        r->body = (char *)malloc(n);
        if (r->body) {
            memcpy(r->body, body, n);
        }
    }
    if (file) {
        strcpy_s(r->file, sizeof r->file, file);
    }
}

static int w650_tr(void *tctx, const char *url, int head, lgb_resp_t *r, lgb_sink_fn sink, void *sctx,
                   volatile LONG *cancel)
{
    int i;
    (void)tctx;
    (void)cancel;
    if (strncmp(url, "https://images.gamebanana.com/", 30) == 0) {
        g_rt_img++;
    }
    for (i = 0; i < g_nrt; i++) {
        if (strcmp(g_rt[i].url, url) != 0) {
            continue;
        }
        r->status = g_rt[i].status;
        if (r->status == 200 && !head && sink) {
            if (g_rt[i].file[0]) {
                FILE *f = NULL;
                unsigned char b[8192];
                size_t got;
                if (u8_fopen_s(&f, g_rt[i].file, "rb") != 0 || !f) {
                    return LGB_E_NET;
                }
                while ((got = fread(b, 1, sizeof b, f)) > 0) {
                    if (!sink(sctx, b, got)) {
                        fclose(f);
                        return LGB_E_IO;
                    }
                }
                fclose(f);
            } else if (g_rt[i].body && g_rt[i].body[0] && !sink(sctx, g_rt[i].body, strlen(g_rt[i].body))) {
                return LGB_E_IO;
            }
        }
        return LGB_OK;
    }
    r->status = 404;
    return LGB_OK;
}

/* ---------------- Fixtures ---------------- */
#define W650_SEARCH_SB "https://gamebanana.com/apiv11/Util/Search/Results?_sModelName=Game&_sSearchString=Steel%20Battalion"
#define W650_LIST "https://gamebanana.com/apiv11/Mod/Index?_nPage=1&_nPerpage=50&_aFilters%5BGeneric_Game%5D=44001" \
                  "&_sSort=Generic_LatestModified"
#define W650_THUMB "https://images.gamebanana.com/img/ss/mods/220-90_w650a.png"

static const char kW650SearchNone[] =
    "{\"_aMetadata\":{\"_nRecordCount\":1,\"_bIsComplete\":true},\"_aRecords\":[{\"_idRow\":16306,"
    "\"_sModelName\":\"Game\",\"_sName\":\"Battalion Wars\"}]}";
static const char kW650SearchOne[] =
    "{\"_aMetadata\":{\"_nRecordCount\":1,\"_bIsComplete\":true},\"_aRecords\":[{\"_idRow\":44001,"
    "\"_sModelName\":\"Game\",\"_sName\":\"Steel Battalion\"}]}";
static const char kW650List[] =
    "{\"_aMetadata\":{\"_nRecordCount\":3,\"_nPerpage\":10,\"_bIsComplete\":true},\"_aRecords\":["
    "{\"_idRow\":9101,\"_sModelName\":\"Mod\",\"_sName\":\"Desert Camo HD\",\"_tsDateAdded\":1764000000,"
    "\"_tsDateModified\":1764400000,\"_aSubmitter\":{\"_sName\":\"Uploader A\"},\"_aRootCategory\":{\"_sName\":"
    "\"Texture Packs\",\"_sProfileUrl\":\"https://gamebanana.com/mods/cats/777\"},\"_sVersion\":\"1.1.0\","
    "\"_aPreviewMedia\":{\"_aImages\":[{\"_sBaseUrl\":\"https://images.gamebanana.com/img/ss/mods\","
    "\"_sFile220\":\"220-90_w650a.png\"}]}},"
    "{\"_idRow\":9102,\"_sModelName\":\"Mod\",\"_sName\":\"Cockpit Glow (RAR)\",\"_tsDateAdded\":1763000000,"
    "\"_tsDateModified\":1763000000,\"_aSubmitter\":{\"_sName\":\"Uploader B\"},\"_aRootCategory\":{\"_sName\":"
    "\"Texture Packs\",\"_sProfileUrl\":\"https://gamebanana.com/mods/cats/777\"}},"
    "{\"_idRow\":9103,\"_sModelName\":\"Mod\",\"_sName\":\"Line of Contact Night Skies\",\"_tsDateAdded\":1762000000,"
    "\"_tsDateModified\":1762500000,\"_aSubmitter\":{\"_sName\":\"Uploader C\"},\"_aRootCategory\":{\"_sName\":"
    "\"Texture Packs\",\"_sProfileUrl\":\"https://gamebanana.com/mods/cats/777\"}}"
    "]}";

typedef struct {
    char base[1100];
    char zip100[1200], zip110[1200], ziploc[1200];
    char md5_100[33], md5_110[33], md5_loc[33];
    long long sz100, sz110, szloc;
} w650_fx_t;
static w650_fx_t g_fx;

static long long w650_fsize(const char *p)
{
    FILE *f = NULL;
    long long n = -1;
    if (u8_fopen_s(&f, p, "rb") == 0 && f) {
        _fseeki64(f, 0, SEEK_END);
        n = _ftelli64(f);
        fclose(f);
    }
    return n;
}

/* Profil von 9101: Dateien 8100 (1.0.0) und 8101 (1.1.0, neuer); extra = weitere neuere Datei (Update) */
static void w650_profile_9101(int with_8102)
{
    static char j[6000];
    _snprintf_s(j, sizeof j, _TRUNCATE,
        "{\"_idRow\":9101,\"_sName\":\"Desert Camo HD\",\"_sVersion\":\"1.1.0\",\"_tsDateAdded\":1764000000,"
        "\"_tsDateModified\":1764400000,\"_bIsTrashed\":false,\"_bIsWithheld\":false,"
        "\"_sText\":\"Sand-coloured camouflage for the VT hulls and a sharper desert ground.<br><br>Made from my own "
        "photos and hand-painted details. Works with 2&times; and 4&times; texture detail.<ul><li>Hull camo</li>"
        "<li>Ground</li></ul>\","
        "\"_sLicense\":\"<a rel=\\\"license\\\" href=\\\"http://creativecommons.org/licenses/by/4.0/\\\">CC</a><br />This "
        "work is licensed under a Creative Commons Attribution 4.0 International License.\","
        "\"_aSubmitter\":{\"_sName\":\"Uploader A\"},\"_aCredits\":[{\"_sGroupName\":\"Authors\",\"_aAuthors\":["
        "{\"_sRole\":\"Textures\",\"_sName\":\"Uploader A\"},{\"_sRole\":\"Testing\",\"_sName\":\"Helper B\"}]}],"
        "\"_aFiles\":["
        "{\"_idRow\":8100,\"_sFile\":\"test.desert-1.0.0.zip\",\"_nFilesize\":%lld,\"_tsDateAdded\":1764000000,"
        "\"_sMd5Checksum\":\"%s\",\"_sAnalysisState\":\"done\",\"_sAnalysisResult\":\"ok\",\"_sAvState\":\"done\","
        "\"_sAvResult\":\"clean\"},"
        "{\"_idRow\":8101,\"_sFile\":\"test.desert-1.1.0.zip\",\"_nFilesize\":%lld,\"_tsDateAdded\":1764400000,"
        "\"_sDescription\":\"2x and 4x\",\"_sMd5Checksum\":\"%s\",\"_sAnalysisState\":\"done\","
        "\"_sAnalysisResult\":\"ok\",\"_sAvState\":\"done\",\"_sAvResult\":\"clean\"}%s"
        "]}",
        g_fx.sz100, g_fx.md5_100, g_fx.sz110, g_fx.md5_110,
        with_8102 ? ",{\"_idRow\":8102,\"_sFile\":\"test.desert-1.2.0.zip\",\"_nFilesize\":10,\"_tsDateAdded\":"
                    "1764900000,\"_sMd5Checksum\":\"0123456789abcdef0123456789abcdef\",\"_sAnalysisState\":\"done\","
                    "\"_sAnalysisResult\":\"ok\"}" : "");
    w650_route("https://gamebanana.com/apiv11/Mod/9101/ProfilePage", 200, j, NULL);
    w650_route("https://gamebanana.com/apiv11/Mod/9101/DownloadPage", 200, j, NULL);
}

static int w650_fixtures(void)
{
    char tmp[700], dir[1100], sb[1200], png[1200];
    static uint32_t px[64 * 40];
    int x, y;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(g_fx.base, sizeof g_fx.base, _TRUNCATE, "%sw650_gui_%lu", tmp, GetCurrentProcessId());
    packs_fixture_rm(g_fx.base);
    CreateDirectoryA(g_fx.base, NULL);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%s/src", g_fx.base);
    CreateDirectoryA(dir, NULL);
    /* Packs: test.desert 1.0.0/1.1.0 (SB), test.night 1.0.0 (LoC) */
    if (!lgb_t_mk_pack(dir, "d100", "test.desert", "1.0.0", "{ \"family\": \"steel-battalion\" }", sb, sizeof sb)) {
        return 0;
    }
    _snprintf_s(png, sizeof png, _TRUNCATE, "%s/src/d100.sbpack", g_fx.base);
    packs_fixture_zip(sb, png);
    _snprintf_s(g_fx.zip100, sizeof g_fx.zip100, _TRUNCATE, "%s/src/test.desert-1.0.0.zip", g_fx.base);
    lgb_t_zip_sbpack(g_fx.zip100, "test.desert-1.0.0.sbpack", png, 0);
    if (!lgb_t_mk_pack(dir, "d110", "test.desert", "1.1.0", "{ \"family\": \"steel-battalion\" }", sb, sizeof sb)) {
        return 0;
    }
    _snprintf_s(png, sizeof png, _TRUNCATE, "%s/src/d110.sbpack", g_fx.base);
    packs_fixture_zip(sb, png);
    _snprintf_s(g_fx.zip110, sizeof g_fx.zip110, _TRUNCATE, "%s/src/test.desert-1.1.0.zip", g_fx.base);
    lgb_t_zip_sbpack(g_fx.zip110, "Desert Camo/test.desert-1.1.0.sbpack", png, 1);
    if (!lgb_t_mk_pack(dir, "night", "test.night", "1.0.0", "{ \"family\": \"line-of-contact\" }", sb, sizeof sb)) {
        return 0;
    }
    _snprintf_s(png, sizeof png, _TRUNCATE, "%s/src/night.sbpack", g_fx.base);
    packs_fixture_zip(sb, png);
    _snprintf_s(g_fx.ziploc, sizeof g_fx.ziploc, _TRUNCATE, "%s/src/test.night.zip", g_fx.base);
    lgb_t_zip_sbpack(g_fx.ziploc, "test.night.sbpack", png, 0);
    lgb_md5_file(g_fx.zip100, g_fx.md5_100);
    lgb_md5_file(g_fx.zip110, g_fx.md5_110);
    lgb_md5_file(g_fx.ziploc, g_fx.md5_loc);
    g_fx.sz100 = w650_fsize(g_fx.zip100);
    g_fx.sz110 = w650_fsize(g_fx.zip110);
    g_fx.szloc = w650_fsize(g_fx.ziploc);
    /* Vorschaubild (eigene Testgrafik) */
    for (y = 0; y < 40; y++) {
        for (x = 0; x < 64; x++) {
            px[y * 64 + x] = 0xFF000000u | ((unsigned)(150 + x) << 16) | ((unsigned)(110 + y * 2) << 8) | 60u;
        }
    }
    _snprintf_s(png, sizeof png, _TRUNCATE, "%s/src/thumb.png", g_fx.base);
    png_save(px, 64, 40, png);
    w650_routes_clear();
    w650_route(W650_SEARCH_SB, 200, kW650SearchOne, NULL);
    w650_route(W650_LIST, 200, kW650List, NULL);
    w650_route(W650_THUMB, 200, NULL, png);
    w650_profile_9101(0);
    {
        static char j[2000];
        _snprintf_s(j, sizeof j, _TRUNCATE,
            "{\"_idRow\":9102,\"_sName\":\"Cockpit Glow (RAR)\",\"_sText\":\"Glowing cockpit buttons.\","
            "\"_aFiles\":[{\"_idRow\":8200,\"_sFile\":\"glow.rar\",\"_nFilesize\":5000,\"_tsDateAdded\":1763000000,"
            "\"_sMd5Checksum\":\"0123456789abcdef0123456789abcdef\",\"_sAnalysisState\":\"done\","
            "\"_sAnalysisResult\":\"ok\"}]}");
        w650_route("https://gamebanana.com/apiv11/Mod/9102/ProfilePage", 200, j, NULL);
        _snprintf_s(j, sizeof j, _TRUNCATE,
            "{\"_idRow\":9103,\"_sName\":\"Line of Contact Night Skies\",\"_sText\":\"Darker skies for LoC.\","
            "\"_aFiles\":[{\"_idRow\":8300,\"_sFile\":\"test.night.zip\",\"_nFilesize\":%lld,\"_tsDateAdded\":"
            "1762500000,\"_sMd5Checksum\":\"%s\",\"_sAnalysisState\":\"done\",\"_sAnalysisResult\":\"ok\"}]}",
            g_fx.szloc, g_fx.md5_loc);
        w650_route("https://gamebanana.com/apiv11/Mod/9103/ProfilePage", 200, j, NULL);
    }
    w650_route("https://gamebanana.com/dl/8100", 200, NULL, g_fx.zip100);
    w650_route("https://gamebanana.com/dl/8101", 200, NULL, g_fx.zip110);
    w650_route("https://gamebanana.com/dl/8300", 200, NULL, g_fx.ziploc);
    return 1;
}

/* Packs-Ordner: manuell installiertes test.desert 1.0.0 (aus, Platz 1) */
static void w650_packs_dir(int with_manual)
{
    char p[1300], src[1300];
    wchar_t w1[1300], w2[1300];
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/packs", g_fx.base);
    packs_fixture_rm(p);
    CreateDirectoryA(p, NULL);
    gt_setenv("SB_PACKS_DIR", p);
    packs_refresh(1);
    if (!with_manual) {
        return;
    }
    _snprintf_s(src, sizeof src, _TRUNCATE, "%s/src/d100.sbpack", g_fx.base);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/packs/manual.sbpack", g_fx.base);
    u8_to_w(src, w1, 1300);
    u8_to_w(p, w2, 1300);
    CopyFileW(w1, w2, FALSE);
    packs_put_file("manual.sbpack", -1);
    g_pk_ord[0].enabled = 0;
    packs_save();
    packs_refresh(1);
}

static int w650_vis(int id)
{
    return ui_visible_on(ui_find(id), g_page);
}

static int w650_file_index(int file_id) /* Kombi-Eintrag der Datei file_id (Text enthaelt den Namen) */
{
    HWND cb = ctl(ID_GB_FILE);
    int i, n = cb ? ComboBox_GetCount(cb) : 0;
    char want[32];
    _snprintf_s(want, sizeof want, _TRUNCATE, file_id == 8100 ? "1.0.0.zip" : file_id == 8101 ? "1.1.0.zip" : "#");
    for (i = 0; i < n; i++) {
        wchar_t w[300];
        char u[600];
        SendMessageW(cb, CB_GETLBTEXT, (WPARAM)i, (LPARAM)w);
        w_to_u8(w, u, sizeof u);
        if (strstr(u, want)) {
            return i;
        }
    }
    return -1;
}

__declspec(noinline) void w650_gui_selftest(int *pass, int *fail)
{
    char why[400] = "", senv[1100], p[1300];
    int had_env = u8_GetEnv("SB_PACKS_DIR", senv, sizeof senv) > 0;
    int keep_game = g_game, keep_page = g_page, keep_conf = g_confirm_auto;
    int gs, nl, sel, nf, inst;
    LONG r0;
    const lr_env_t *keep_fix = g_env_fix;
    g_env_fix = NULL;
    if (!w650_fixtures()) {
        GT_FAIL("74w W650 PACK-MGR", "%s", "Fixtures");
        return;
    }
    g_game = LGAME_SB;
    gbc_test_transport(w650_tr, NULL);
    g_gbc_sync = 1;
    gbc_test_reset();
    w650_packs_dir(1);

    /* 1: Installed fragt nie etwas ab */
    g_mod_tab = 0;
    r0 = g_lgb_requests;
    show_page(P_PACKS);
    show_page(P_GFX);
    show_page(P_PACKS);
    if (g_lgb_requests != r0) WHYF("1: Seite Packs (Installed) stellte %ld Netzanfrage(n)", (long)(g_lgb_requests - r0));
    if (w650_vis(ID_NAVSUB_MOD0) || !w650_vis(ID_PK_MODMGR)) WHYF("1: %s", "Packs: Unterpunkte sichtbar bzw. Mod manager... fehlt"); /* W894 */
    if (w650_vis(ID_GB_LIST) || w650_vis(ID_GB_REFRESH) || !w650_vis(ID_PK_ADD)) WHYF("1: %s", "falsche Elemente auf Installed");
    if (g_ui_n > UI_MAX - 24) WHYF("1: Steuerelement-Register fast voll (%d von %d, Dialoge brauchen Platz)", g_ui_n, UI_MAX);

    /* 2: keine Spielseite -> Hinweis, 24-h-Cache */
    if (!why[0]) {
        w650_route(W650_SEARCH_SB, 200, kW650SearchNone, NULL);
        r0 = g_lgb_requests;
        mod_tab_open(0); /* W894: Mods > Browse */
        gbc_test_state(&gs, &nl, &sel, &nf, &inst);
        if (gs != LGB_GS_NONE || g_lgb_requests - r0 != 1) WHYF("2: Zustand %d, %ld Anfragen", gs, (long)(g_lgb_requests - r0));
        if (!w650_vis(ID_GB_HOWTO) || w650_vis(ID_GB_LIST) || w650_vis(ID_PK_ADD) || w650_vis(ID_PK_USEHD))
            WHYF("2: %s", "Sichtbarkeit (Hinweis/Liste/Installed-Elemente)");
        gbc_test_reset();
        r0 = g_lgb_requests;
        mod_tab_open(0);
        gbc_test_state(&gs, &nl, &sel, &nf, &inst);
        if (gs != LGB_GS_NONE || g_lgb_requests != r0) WHYF("2: zweites Oeffnen %ld Anfragen (Cache)", (long)(g_lgb_requests - r0));
        gbhelp_open(); /* Hilfe schreiben (Test: nicht oeffnen) */
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/gamebanana/games.cache", g_fx.base);
        u8_DeleteFile(p);
        {
            char root[1300];
            _snprintf_s(root, sizeof root, _TRUNCATE, "%s/packs/gamebanana/games.cache", g_fx.base);
            u8_DeleteFile(root);
        }
    }

    /* 3: Spielseite gefunden -> Liste + Vorschaubild */
    if (!why[0]) {
        w650_route(W650_SEARCH_SB, 200, kW650SearchOne, NULL);
        gbc_test_reset();
        g_rt_img = 0;
        mod_tab_open(0);
        gbc_test_state(&gs, &nl, &sel, &nf, &inst);
        if (gs != LGB_GS_FOUND || nl != 3) WHYF("3: Zustand %d, %d Eintraege", gs, nl);
        if (g_rt_img != 1) WHYF("3: %d Bildabrufe statt 1", g_rt_img);
        if (!w650_vis(ID_GB_LIST) || w650_vis(ID_GB_HOWTO) || w650_vis(ID_GB_INSTALL)) WHYF("3: %s", "Sichtbarkeit Liste");
    }

    /* 4: Mod ohne .zip/.sbpack -> grau, kein Installieren */
    if (!why[0]) {
        gbc_test_select(1);
        gbc_test_state(&gs, &nl, &sel, &nf, &inst);
        if (nf != 0 || gbc_test_rowfmt(1) != 0 || w650_vis(ID_GB_INSTALL) || !w650_vis(ID_GB_VIEW))
            WHYF("4: nf=%d rowfmt=%d", nf, gbc_test_rowfmt(1));
    }

    /* 5: zwei Dateien, Vorauswahl neueste; manuelles Pack gleicher id wird nach Rueckfrage ersetzt */
    if (!why[0]) {
        lgb_origin_t o;
        int n0 = g_pk_n;
        gbc_test_select(0);
        gbc_test_state(&gs, &nl, &sel, &nf, &inst);
        if (nf != 2 || ComboBox_GetCurSel(ctl(ID_GB_FILE)) != w650_file_index(8101) || !w650_vis(ID_GB_INSTALL))
            WHYF("5: nf=%d Vorauswahl %d", nf, ComboBox_GetCurSel(ctl(ID_GB_FILE)));
        g_confirm_auto = 1;
        on_command(ID_GB_INSTALL, BN_CLICKED);
        {
            const sb_pack_scan_t *s = packs_scan_at(0);
            if (g_pk_n != n0 || !s || strcmp(s->id, "test.desert") != 0 || strcmp(s->version, "1.1.0") != 0)
                WHYF("5: n=%d (vorher %d), Platz 1 = %s %s", g_pk_n, n0, s ? s->id : "-", s ? s->version : "-");
            if (strcmp(packs_file_at(0), "manual.sbpack") != 0 || g_pk_ord[0].enabled != 0)
                WHYF("5: Datei %s, aktiv %d (Platz/Aus muessen bleiben)", packs_file_at(0), g_pk_ord[0].enabled);
            if (!packs_gb_origin(0, &o) || o.mod_id != 9101 || o.file_id != 8101 || strcmp(o.pack_version, "1.1.0") != 0)
                WHYF("5: Herkunft mod=%d file=%d", o.mod_id, o.file_id);
            if (g_page != P_PACKS) WHYF("5: %s", "kein Sprung nach Installed");
            if (packs_gb_mod(0) != 9101) WHYF("5: %s", "Herkunftszeichen fehlt");
        }
    }

    /* 6: gleiche Version -> bereits installiert; aeltere Datei -> Rueckfrage (Nein) */
    if (!why[0]) {
        int n0 = g_pk_n;
        mod_tab_open(0);
        gbc_test_select(0);
        on_command(ID_GB_INSTALL, BN_CLICKED);
        if (g_pk_n != n0 || !strstr(g_status, "1.1.0")) WHYF("6: gleich: n=%d Status '%.80s'", g_pk_n, g_status);
        ComboBox_SetCurSel(ctl(ID_GB_FILE), w650_file_index(8100));
        g_confirm_auto = 0;
        on_command(ID_GB_INSTALL, BN_CLICKED);
        {
            const sb_pack_scan_t *s = packs_scan_at(0);
            if (g_pk_n != n0 || !s || strcmp(s->version, "1.1.0") != 0) WHYF("6: aelter trotz Nein installiert (%s)", s ? s->version : "-");
        }
        g_confirm_auto = 1;
    }

    /* 7: LoC-Pack im SB-Reiter -> Meldung, nichts installiert */
    if (!why[0]) {
        int n0 = g_pk_n;
        gbc_test_select(2);
        on_command(ID_GB_INSTALL, BN_CLICKED);
        if (g_pk_n != n0 || !strstr(g_status, LT("gui.gb_game_loc"))) WHYF("7: n=%d Status '%.80s'", g_pk_n, g_status);
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/packs/gamebanana/tmp/candidate.sbpack", g_fx.base);
        if (u8_GetFileAttributes(p) != INVALID_FILE_ATTRIBUTES) WHYF("7: %s", "Kandidat blieb liegen");
    }

    /* 8: Update-Pruefung per Knopf */
    if (!why[0]) {
        w650_profile_9101(1);
        lgb_cache_clear();
        on_command(ID_ML_UPDCHK, BN_CLICKED);
        if (!gbc_test_update_known(9101)) WHYF("8: %s", "Update nicht erkannt");
        if (!gbc_update_for_mod(packs_gb_mod(0))) WHYF("8: %s", "Zeichen in Installed");
    }

    /* 9: Entfernen nimmt die Herkunftsdatei mit */
    if (!why[0]) {
        char org[1500];
        show_page(P_PACKS); /* W894: Packs (Installed) */
        packs_full_path(0, p, sizeof p);
        lgb_origin_path(p, org, sizeof org);
        g_pk_sel = 0;
        ListBox_SetCurSel(ctl(ID_PK_LIST), 0);
        packs_del();
        if (u8_GetFileAttributes(org) != INVALID_FILE_ATTRIBUTES || u8_GetFileAttributes(p) != INVALID_FILE_ATTRIBUTES)
            WHYF("9: %s", "Pack/Herkunft nach Entfernen noch da");
    }

    /* aufraeumen */
    g_confirm_auto = keep_conf;
    gbc_test_transport(NULL, NULL);
    g_gbc_sync = 0;
    gbc_test_reset();
    w650_routes_clear();
    g_mod_tab = 0;
    if (had_env) {
        gt_setenv("SB_PACKS_DIR", senv);
    } else {
        SetEnvironmentVariableA("SB_PACKS_DIR", NULL);
    }
    g_env_fix = keep_fix;
    g_game = keep_game;
    packs_refresh(1);
    show_page(keep_page);
    packs_fixture_rm(g_fx.base);
    if (why[0]) {
        GT_FAIL("74w W650 PACK-MGR", "%s", why);
    } else {
        GT_OK("74w W650 PACK-MGR (Installed ohne Netz, Spielseite fehlt/Cache, Liste+Bild, grau ohne Pack-Format, "
              "Dateiwahl neueste, Ersetzen manuell gleicher id mit Platz/Aus, gleich/aelter, LoC-Pack abgelehnt, "
              "Update-Pruefung, Entfernen mit Herkunft)");
    }
}

/* ---------------- Belege: --ui-shot packs --state gb_* ---------------- */
void w650_shot_state(const char *st)
{
    int gs, nl, sel, nf, inst;
    if (strncmp(st, "gb_", 3) != 0 || !w650_fixtures()) {
        return;
    }
    gbc_test_transport(w650_tr, NULL);
    g_gbc_sync = 1;
    g_confirm_auto = 1;
    gbc_test_reset();
    w650_packs_dir(1);
    if (strcmp(st, "gb_nopage") == 0) {
        w650_route(W650_SEARCH_SB, 200, kW650SearchNone, NULL);
        mod_tab_open(0);
        return;
    }
    mod_tab_open(0);
    if (strcmp(st, "gb_list") == 0) {
        return;
    }
    if (strcmp(st, "gb_nofmt") == 0) {
        gbc_test_select(1);
        redraw_all();
        return;
    }
    gbc_test_select(0);
    if (strcmp(st, "gb_inst") == 0 || strcmp(st, "gb_upd") == 0) { /* installieren, dann Update-Pruefung */
        on_command(ID_GB_INSTALL, BN_CLICKED); /* Ersetzen (manuelles 1.0.0) -> Ja, springt nach Installed */
        w650_profile_9101(1);
        lgb_cache_clear();
        on_command(ID_ML_UPDCHK, BN_CLICKED);
        if (strcmp(st, "gb_inst") == 0) {
            show_page(P_PACKS);
            g_pk_sel = 0;
            ListBox_SetCurSel(ctl(ID_PK_LIST), 0);
            packs_refresh(0);
        } else {
            mod_tab_open(0);
            gbc_test_select(0);
        }
        redraw_all();
        return;
    }
    if (strcmp(st, "gb_dl") == 0) {
        gbc_test_progress(1, 7340032, 18874368);
        ui_refresh_visibility();
        redraw_all();
        return;
    }
    if (strcmp(st, "gb_err") == 0) { /* Download beschaedigt: gleiche Groesse, ein Byte anders -> MD5 */
        char bad[1300];
        FILE *f = NULL;
        unsigned char *b = (unsigned char *)malloc((size_t)g_fx.sz110 + 1);
        _snprintf_s(bad, sizeof bad, _TRUNCATE, "%s/src/broken.zip", g_fx.base);
        if (b && u8_fopen_s(&f, g_fx.zip110, "rb") == 0 && f) {
            size_t n = fread(b, 1, (size_t)g_fx.sz110, f);
            fclose(f);
            f = NULL;
            if (n > 40) {
                b[n / 2] ^= 0x5A;
            }
            if (u8_fopen_s(&f, bad, "wb") == 0 && f) {
                fwrite(b, 1, n, f);
                fclose(f);
            }
        }
        free(b);
        w650_route("https://gamebanana.com/dl/8101", 200, NULL, bad);
        on_command(ID_GB_INSTALL, BN_CLICKED);
        redraw_all();
        return;
    }
    gbc_test_state(&gs, &nl, &sel, &nf, &inst);
    redraw_all();
}
