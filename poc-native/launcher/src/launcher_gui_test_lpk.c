/* launcher_gui_test_lpk.c - W556 LTX / W572 LPP: GUI-Selbsttest LoC-Packs (Fall 74i).
 * Synthetische Pakete im Temp-Ordner (keine Spieldaten): SB-Liste <dir>/packs.json, LoC-Liste
 * <dir>/loc/packs.json. Prueft: SB-Seite unveraendert (eigene Liste, kein Multiplayer in der Leiste), LoC hat eine
 * eigene Seite Packs in der Navigation (nach Grafik, vor Steuerung; Multiplayer bleibt), "Packs ->" auf Grafik
 * springt dorthin, kein Pack Creator, keine Multiplayer-Elemente; V2 gegen die LoC-Disc (LoC-Paket gruen, SB-Paket
 * rot "anderes Spiel", LoC-Paket gegen SB rot), An/Aus, Reihenfolge, Stufe (hd_scale), Esc/Navigation;
 * W572: .sbpack hinzufuegen (Kopie in den LoC-Ordner, Eintrag in loc/packs.json, sofort geprueft), SB-.sbpack bei
 * LoC rot, LoC-.sbpack gegen SB rot, Ablegen einer .sbpack auf Grafik oeffnet die Seite Packs, Hinweis bei leerer
 * Liste EN/DE. Laeuft im offenen Test-Fenster (ausserhalb des Bildschirms, ohne Fokus). */
#include "launcher_gui_int.h"

int packs_fixture_green(const char *dir, const char *id, const char *hash, const char *game_json);
int packs_fixture_zip(const char *dir, const char *zpath);
void packs_fixture_rm(const char *dir);

static int lpk_order_ids(const char *pj, char *out, size_t cap, char *lv, size_t lcap)
{
    sb_pack_order_t o[8];
    int n, i;
    out[0] = '\0';
    memset(o, 0, sizeof o);
    n = sb_pack_read_cfg(pj, o, 8, lv, lcap, NULL, 0, NULL, 0);
    for (i = 0; i < n && i < 8; i++) {
        strncat_s(out, cap, o[i].id, _TRUNCATE);
        strncat_s(out, cap, o[i].enabled ? "+" : "-", _TRUNCATE);
        strncat_s(out, cap, " ", _TRUNCATE);
    }
    return n;
}

/* Ablegen einer Datei wie aus dem Explorer (DROPFILES, Breitzeichen), packs_drop gibt den Speicher frei. */
static HDROP lpk_hdrop(const char *path_u8)
{
    wchar_t w[1100];
    size_t L, sz;
    HGLOBAL g;
    DROPFILES *df;
    u8_to_w(path_u8, w, 1100);
    L = wcslen(w);
    sz = sizeof(DROPFILES) + (L + 2) * sizeof(wchar_t);
    g = GlobalAlloc(GHND, sz);
    if (!g) {
        return NULL;
    }
    df = (DROPFILES *)GlobalLock(g);
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;
    memcpy((char *)df + sizeof(DROPFILES), w, (L + 1) * sizeof(wchar_t));
    GlobalUnlock(g);
    return (HDROP)g;
}

__declspec(noinline) void w556_lpk_gui_selftest(int *pass, int *fail)
{
    static const char kFamLoc[] = "{ \"family\": \"line-of-contact\" }";
    static const char kFamSb[] = "{ \"family\": \"steel-battalion\" }";
    char why[300] = "", tmp[1024], base[1100], p[1300], ids[200], lv[8], senv[1100], cfg[1200];
    char keep_ucfg[1200], keep_rpath[512];
    int had_env = u8_GetEnv("SB_PACKS_DIR", senv, sizeof senv) > 0;
    int keep_game = g_game, keep_page = g_page, keep_chk = g_loc_checked;
    lgame_img_t keep_res = g_loc_res;
    lgame_state_t keep_loc = g_loc;
    const lr_env_t *keep_fix = g_env_fix;
    g_env_fix = NULL; /* echte Packs-Umgebung (R21 aus dem Pruefstand) */
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(base, sizeof base, _TRUNCATE, "%sw556_lpk_%lu", tmp, GetCurrentProcessId());
    packs_fixture_rm(base);
    CreateDirectoryA(base, NULL);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/loc", base);
    CreateDirectoryA(p, NULL);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/src", base); /* W572: Quelle der .sbpack-Dateien ("von Freunden") */
    CreateDirectoryA(p, NULL);
    strcpy_s(keep_ucfg, sizeof keep_ucfg, g_ucfg_test);
    strcpy_s(keep_rpath, sizeof keep_rpath, g_loc_res_path);
    _snprintf_s(cfg, sizeof cfg, _TRUNCATE, "%s/user.cfg", base);
    write_file(cfg, "[display]\nwidth=1280\n");
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, cfg);
    { /* Pakete: LoC-Liste = LoC-Paket + SB-Paket, SB-Liste = SB-Paket + LoC-Paket */
        int ok = 1;
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/loc/lochd", base);
        ok = ok && packs_fixture_green(p, "t.lochd", "c1c1c1c1c1c1c1c1", kFamLoc);
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/loc/sbin", base);
        ok = ok && packs_fixture_green(p, "t.sbin", "c2c2c2c2c2c2c2c2", kFamSb);
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/sbhd", base);
        ok = ok && packs_fixture_green(p, "t.sbhd", "c3c3c3c3c3c3c3c3", kFamSb);
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/locin", base);
        ok = ok && packs_fixture_green(p, "t.locin", "c4c4c4c4c4c4c4c4", kFamLoc);
        { /* W572: .sbpack-Dateien (stored ZIP) aus eigenen Fixture-Ordnern */
            char d[1300];
            _snprintf_s(d, sizeof d, _TRUNCATE, "%s/src/locf", base);
            ok = ok && packs_fixture_green(d, "t.locfriend", "c5c5c5c5c5c5c5c5", kFamLoc);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s/src/loc-friend.sbpack", base);
            ok = ok && packs_fixture_zip(d, p);
            _snprintf_s(d, sizeof d, _TRUNCATE, "%s/src/sbf", base);
            ok = ok && packs_fixture_green(d, "t.sbfriend", "c6c6c6c6c6c6c6c6", kFamSb);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s/src/sb-friend.sbpack", base);
            ok = ok && packs_fixture_zip(d, p);
            _snprintf_s(d, sizeof d, _TRUNCATE, "%s/src/locd", base);
            ok = ok && packs_fixture_green(d, "t.locdrop", "c7c7c7c7c7c7c7c7", kFamLoc);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s/src/loc-drop.sbpack", base);
            ok = ok && packs_fixture_zip(d, p);
        }
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/loc/packs.json", base);
        write_file(p, "{ \"version\": 1, \"order\": [\n"
                      "  { \"id\": \"t.lochd\", \"file\": \"lochd\", \"enabled\": true },\n"
                      "  { \"id\": \"t.sbin\", \"file\": \"sbin\", \"enabled\": true } ],\n"
                      "  \"level\": \"x4\" }");
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/packs.json", base);
        write_file(p, "{ \"version\": 1, \"order\": [\n"
                      "  { \"id\": \"t.sbhd\", \"file\": \"sbhd\", \"enabled\": true } ],\n"
                      "  \"level\": \"x4\" }");
        if (!ok) {
            strcpy_s(why, sizeof why, "Fixture-Pakete nicht angelegt");
        }
    }
    gt_setenv("SB_PACKS_DIR", base);
    /* 1: SB - Seite Packs zeigt nur die SB-Liste, "Packs ->" springt wie bisher zur Seite Packs; kein Multiplayer */
    if (!why[0]) {
        loctab_set_game(LGAME_SB);
        show_page(P_GFX);
        on_command(ID_GFX_PACKS, BN_CLICKED);
        pump();
        if (g_page != P_PACKS || g_pk_n != 1 || strcmp(g_pk_ord[0].id, "t.sbhd") != 0 ||
            !ui_visible_on(ui_find(ID_PK_LIST), P_PACKS))
            _snprintf_s(why, sizeof why, _TRUNCATE, "SB: Seite %d, n=%d (%s)", g_page, g_pk_n,
                        g_pk_n > 0 ? g_pk_ord[0].id : "-");
        else if (IsWindowVisible(ctl(ID_NAV0 + P_LNET)) || !IsWindowVisible(ctl(ID_NAV0 + P_PACKS)) ||
                 nav_order_n() != 9) /* W573: + Interface; W582: + Tools */
            strcpy_s(why, sizeof why, "SB: Leiste (Multiplayer sichtbar oder Packs fehlt)");
        if (!why[0]) { /* SB kennt keine Seite Multiplayer: Sprung dorthin landet auf Packs (Platz wie bisher) */
            show_page(P_LNET);
            if (g_page != P_PACKS)
                _snprintf_s(why, sizeof why, _TRUNCATE, "SB: Seite Multiplayer -> %d", g_page);
        }
    }
    /* 2: LoC - eigene Seite Packs in der Leiste (nach Grafik), "Packs ->" auf Grafik springt dorthin */
    if (!why[0]) {
        loctab_set_game(LGAME_LOC);
        show_page(P_GFX);
        pump();
        if (!ui_visible_on(ui_find(ID_GFX_PACKS), P_GFX) || loc_lock_key(ID_GFX_PACKS) != NULL ||
            ui_visible_on(ui_find(ID_REM_SCALE), P_GFX)) /* W573: Stufe nur noch auf Packs */
            strcpy_s(why, sizeof why, "LoC Grafik: Packs -> unsichtbar/gesperrt oder Stufe noch auf Grafik");
        else if (!IsWindowVisible(ctl(ID_NAV0 + P_PACKS)) || !IsWindowVisible(ctl(ID_NAV0 + P_LNET)) ||
                 nav_order_n() != 10 || nav_order()[3] != P_PACKS || nav_order()[7] != P_LNET) /* W573 */
            strcpy_s(why, sizeof why, "LoC: Leiste ohne Packs/Multiplayer bzw. Reihenfolge");
        else {
            uictl_t *g = ui_find(ID_NAV0 + P_GFX), *pk = ui_find(ID_NAV0 + P_PACKS), *c = ui_find(ID_NAV0 + P_IFACE);
            if (!g || !pk || !c || pk->y != g->y + 44 || c->y != pk->y + 44) /* W573: danach Interface */
                strcpy_s(why, sizeof why, "LoC: Packs nicht zwischen Grafik und Interface");
        }
    }
    if (!why[0]) {
        on_command(ID_GFX_PACKS, BN_CLICKED);
        pump();
        if (g_page != P_PACKS || g_pk_n != 2 || strcmp(g_pk_ord[0].id, "t.lochd") != 0 ||
            (int)SendMessageW(ctl(ID_PK_LIST), LB_GETCOUNT, 0, 0) != 2)
            _snprintf_s(why, sizeof why, _TRUNCATE, "LoC-Packs: Seite=%d n=%d", g_page, g_pk_n);
        else if (!ui_visible_on(ui_find(ID_PK_LIST), P_PACKS) || !ui_visible_on(ui_find(ID_PK_ADD), P_PACKS) ||
                 !ui_visible_on(ui_find(ID_XEXP_PACKS), P_PACKS) || ui_visible_on(ui_find(ID_PK_CREATOR), P_PACKS) ||
                 ui_visible_on(ui_find(ID_GFX_TEX), P_PACKS) || !IsWindowVisible(ctl(ID_PK_LIST)) ||
                 IsWindowVisible(ctl(ID_GFX_TEX)) || IsWindowVisible(ctl(ID_LNET_RB)))
            strcpy_s(why, sizeof why, "LoC-Packs: Sichtbarkeit (Liste/Hinzufuegen/Experimental an, Grafik/Creator/Netz aus)");
        if (!why[0]) { /* keine Multiplayer-/Konto-Elemente auf der Seite Packs */
            int i;
            for (i = 0; i < g_ui_n && !why[0]; i++) {
                const uictl_t *u = &g_ui[i];
                if (u->parent == g_hwnd && u->page == P_LNET && IsWindowVisible(u->h))
                    _snprintf_s(why, sizeof why, _TRUNCATE, "LoC-Packs: Multiplayer-Element %d sichtbar", u->id);
            }
        }
        if (!why[0]) { /* Navigation: Klick auf Packs, Strg+Tab Grafik -> Packs -> Interface (W573) */
            show_page(P_DISPLAY);
            on_command(ID_NAV0 + P_PACKS, BN_CLICKED);
            if (g_page != P_PACKS || nav_next(P_GFX, 1) != P_PACKS || nav_next(P_PACKS, 1) != P_IFACE ||
                nav_next(P_PACKS, -1) != P_GFX)
                _snprintf_s(why, sizeof why, _TRUNCATE, "LoC-Packs: Navigation Seite %d", g_page);
        }
    }
    /* 3: V2 gegen die LoC-Disc: LoC-Paket gruen, SB-Paket rot (anderes Spiel, Klartext); LoC-Paket gegen SB rot */
    if (!why[0]) {
        memset(&g_loc_res, 0, sizeof g_loc_res);
        g_loc_res.kind = LGAME_IMG_LOC;
        strcpy_s(g_loc_res.sha256, sizeof g_loc_res.sha256, SB_GAMEVER_LOC_SHA_STOCK);
        strcpy_s(g_loc_res_path, sizeof g_loc_res_path, g_loc.loc_image);
        g_loc_checked = 1;
        packs_check_all();
        ListBox_SetCurSel(ctl(ID_PK_LIST), 1);
        on_command(ID_PK_LIST, LBN_SELCHANGE);
        if (packs_status_of(0) != 2 || packs_status_of(1) != 0 || !g_rr[21].active ||
            !strstr(g_rr[21].text, LT("gui.pkv_game")))
            _snprintf_s(why, sizeof why, _TRUNCATE, "V2 LoC: st=%d/%d r21=%d '%.80s'", packs_status_of(0),
                        packs_status_of(1), g_rr[21].active, g_rr[21].text);
    }
    if (!why[0]) {
        char r[64], d[300], made[16];
        int fit = -9, st;
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/locin", base);
        st = sb_pack_check_fit(p, sb_gamever_family_sha(0), r, sizeof r, d, sizeof d, &fit, made, sizeof made);
        if (st != 0 || fit != SB_PACK_FIT_NO || strcmp(r, "game_mismatch") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "LoC-Paket gegen SB: st=%d fit=%d %s", st, fit, r);
    }
    /* 4: An/Aus (abgelehntes SB-Paket: aus ja, an nein) und Reihenfolge schreiben nur loc/packs.json */
    if (!why[0]) {
        int refused;
        packs_toggle_idx(1); /* aus */
        packs_toggle_idx(1); /* an -> verweigert (R21) */
        refused = g_pk_ord[1].enabled == 0 && g_status_kind == 2;
        packs_toggle_idx(0); /* LoC-Paket aus */
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/loc/packs.json", base);
        lpk_order_ids(p, ids, sizeof ids, lv, sizeof lv);
        if (strcmp(ids, "t.lochd- t.sbin- ") != 0 || !refused || g_page != P_PACKS)
            _snprintf_s(why, sizeof why, _TRUNCATE, "An/Aus: '%s' verweigert=%d", ids, refused);
        packs_toggle_idx(0); /* wieder an */
        packs_move_to(1, 0);
        lpk_order_ids(p, ids, sizeof ids, lv, sizeof lv);
        if (!why[0] && (strcmp(ids, "t.sbin- t.lochd+ ") != 0 || g_page != P_PACKS))
            _snprintf_s(why, sizeof why, _TRUNCATE, "Reihenfolge: '%s' Seite=%d", ids, g_page);
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/packs.json", base);
        lpk_order_ids(p, ids, sizeof ids, lv, sizeof lv);
        if (!why[0] && strcmp(ids, "t.sbhd+ ") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "SB-Liste veraendert: '%s'", ids);
    }
    /* 5: Stufe 2x/4x = LoC-Auswahl auf Grafik (hd_scale) */
    if (!why[0]) {
        launcher_settings_t b;
        on_command(ID_PK_LVL2, BN_CLICKED);
        lcfg_defaults(&b);
        ui_to_settings(&b);
        if (b.hd_scale != 2 || ComboBox_GetCurSel(ctl(ID_REM_SCALE)) != 0 || strcmp(g_pk_level, "x2") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "Stufe 2x: hd_scale=%d", b.hd_scale);
        on_command(ID_PK_LVL4, BN_CLICKED);
        ui_to_settings(&b);
        if (!why[0] && (b.hd_scale != 4 || ComboBox_GetCurSel(ctl(ID_REM_SCALE)) != 1))
            _snprintf_s(why, sizeof why, _TRUNCATE, "Stufe 4x: hd_scale=%d", b.hd_scale);
    }
    /* 6 (W572): .sbpack hinzufuegen - LoC-Datei wird in den LoC-Ordner kopiert, steht in loc/packs.json und ist
     * gegen die LoC-Disc gruen; eine SB-.sbpack wird bei LoC rot ("fuer ein anderes Spiel") */
    if (!why[0]) {
        char dst[1300];
        int r;
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/src/loc-friend.sbpack", base);
        r = packs_add_path(p, 0);
        _snprintf_s(dst, sizeof dst, _TRUNCATE, "%s/loc/loc-friend.sbpack", base);
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/loc/packs.json", base);
        lpk_order_ids(p, ids, sizeof ids, lv, sizeof lv);
        if (r != 0 || GetFileAttributesA(dst) == INVALID_FILE_ATTRIBUTES || g_pk_n != 3 ||
            strcmp(g_pk_ord[2].id, "t.locfriend") != 0 || strcmp(g_pk_ord[2].file, "loc-friend.sbpack") != 0 ||
            !strstr(ids, "t.locfriend+") || packs_status_of(2) != 2)
            _snprintf_s(why, sizeof why, _TRUNCATE, "LoC-.sbpack: r=%d n=%d '%s' st=%d", r, g_pk_n, ids,
                        packs_status_of(g_pk_n - 1));
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/packs.json", base);
        lpk_order_ids(p, ids, sizeof ids, lv, sizeof lv);
        if (!why[0] && strcmp(ids, "t.sbhd+ ") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "LoC-.sbpack landet in der SB-Liste: '%s'", ids);
    }
    if (!why[0]) {
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/src/sb-friend.sbpack", base);
        packs_add_path(p, 0);
        on_command(ID_PK_LIST, LBN_SELCHANGE);
        if (g_pk_n != 4 || strcmp(g_pk_ord[3].id, "t.sbfriend") != 0 || packs_status_of(3) != 0 ||
            !g_rr[21].active || !strstr(g_rr[21].text, LT("gui.pkv_game")))
            _snprintf_s(why, sizeof why, _TRUNCATE, "SB-.sbpack bei LoC: n=%d st=%d r21=%d", g_pk_n,
                        packs_status_of(g_pk_n - 1), g_rr[21].active);
    }
    if (!why[0]) { /* LoC-.sbpack gegen SB rot (gleiche Regel wie Ordner) */
        char r[64], d[300], made[16];
        int fit = -9, st;
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/loc/loc-friend.sbpack", base);
        st = sb_pack_check_fit(p, sb_gamever_family_sha(0), r, sizeof r, d, sizeof d, &fit, made, sizeof made);
        if (st != 0 || fit != SB_PACK_FIT_NO || strcmp(r, "game_mismatch") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "LoC-.sbpack gegen SB: st=%d fit=%d %s", st, fit, r);
    }
    /* 7 (W572): Ablegen einer .sbpack auf Grafik oeffnet bei LoC die Seite Packs (wie SB) */
    if (!why[0]) {
        HDROP hd;
        show_page(P_GFX);
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/src/loc-drop.sbpack", base);
        hd = lpk_hdrop(p);
        if (!hd) {
            strcpy_s(why, sizeof why, "Ablegen: kein Speicher");
        } else {
            packs_drop(hd);
            pump();
            if (g_page != P_PACKS || g_pk_n != 5 || strcmp(g_pk_ord[4].id, "t.locdrop") != 0 || packs_status_of(4) != 2)
                _snprintf_s(why, sizeof why, _TRUNCATE, "Ablegen: Seite %d n=%d", g_page, g_pk_n);
        }
    }
    /* 8: Esc und Navigation verlassen die Seite (wie SB: Esc -> Spielen) */
    if (!why[0]) {
        on_command(IDCANCEL, BN_CLICKED);
        pump();
        if (g_page != P_PLAY || IsWindowVisible(ctl(ID_PK_LIST)))
            strcpy_s(why, sizeof why, "Esc: nicht zurueck zu Spielen");
        on_command(ID_GFX_PACKS, BN_CLICKED);
        on_command(ID_NAV0 + P_DISPLAY, BN_CLICKED);
        pump();
        if (!why[0] && (g_page != P_DISPLAY || IsWindowVisible(ctl(ID_PK_LIST))))
            strcpy_s(why, sizeof why, "Navigation: Packs bleibt offen");
    }
    /* 9 (W572): leere LoC-Liste - Hinweis auf eine eigene bzw. von Freunden erhaltene .sbpack (EN/DE), Hinzufuegen
     * sichtbar, Liste/Creator aus */
    if (!why[0]) {
        char keep[16];
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/loc/packs.json", base);
        write_file(p, "{ \"version\": 1, \"order\": [ ], \"level\": \"x4\" }");
        packs_load();
        show_page(P_PACKS);
        pump();
        if (g_pk_n != 0 || !IsWindowVisible(ctl(ID_PK_ADD)) || IsWindowVisible(ctl(ID_PK_LIST)) ||
            IsWindowVisible(ctl(ID_PK_CREATOR)))
            _snprintf_s(why, sizeof why, _TRUNCATE, "Leere LoC-Liste: n=%d Sichtbarkeit", g_pk_n);
        if (!why[0] && strcmp(LT("gui.pk_loc_friends"), "Add a pack file (.sbpack) you made or got from friends.") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "Hinweis EN '%.80s'", LT("gui.pk_loc_friends"));
        strcpy_s(keep, sizeof keep, sb_lang_code());
        sb_lang_set("de");
        if (!why[0] && strcmp(LT("gui.pk_loc_friends"), "F\xC3\xBCge eine Pack-Datei (.sbpack) hinzu, die du selbst "
                                                          "erstellt oder von Freunden bekommen hast.") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "Hinweis DE '%.80s'", LT("gui.pk_loc_friends"));
        sb_lang_set(keep);
    }
    /* 10: zurueck zu SB - SB-Liste, "Packs ->" (W573: in beiden Spielen im Kartenkopf) */
    if (!why[0]) {
        uictl_t *gp;
        loctab_set_game(LGAME_SB);
        show_page(P_PACKS);
        gp = ui_find(ID_GFX_PACKS);
        if (g_pk_n != 1 || strcmp(g_pk_ord[0].id, "t.sbhd") != 0 || !gp || gp->y != LAY_TEX_Y + 9)
            _snprintf_s(why, sizeof why, _TRUNCATE, "zurueck zu SB: n=%d", g_pk_n);
    }
    /* 11 (W571): Legacy-Layout (kein SB_PACKS_DIR, kein Datenordner) - LoC-Liste wie der Client:
     * <remaster>/loc/packs/packs.json; SB bleibt <remaster>/packs/packs.json. Nur wenn der Lauf Legacy ist. */
    if (!why[0]) {
        char acp[1024], keep_cd[1024], exp[1300], got[1300], *q;
        if (sb_userdata_path(SB_UD_PACKS, acp, sizeof acp) != 1) {
            strcpy_s(keep_cd, sizeof keep_cd, g_client_disp);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s/rem", base);
            CreateDirectoryA(p, NULL);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s/rem/loc", base);
            CreateDirectoryA(p, NULL);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s/rem/loc/packs", base);
            CreateDirectoryA(p, NULL);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s/rem/loc/packs/lochd", base);
            if (!packs_fixture_green(p, "t.lochd", "c1c1c1c1c1c1c1c1", kFamLoc))
                strcpy_s(why, sizeof why, "Legacy: Fixture nicht angelegt");
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s/rem/loc/packs/packs.json", base);
            write_file(p, "{ \"version\": 1, \"order\": [\n"
                          "  { \"id\": \"t.lochd\", \"file\": \"lochd\", \"enabled\": true } ],\n"
                          "  \"level\": \"x4\" }");
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s/user.cfg", base);
            _snprintf_s(exp, sizeof exp, _TRUNCATE, "[display]\nwidth=1280\nremaster_dir=%s/rem\n", base);
            write_file(p, exp);
            SetEnvironmentVariableA("SB_PACKS_DIR", NULL);
            strcpy_s(g_client_disp, sizeof g_client_disp, base);
            for (q = g_client_disp; *q; q++) { if (*q == '\\') { *q = '/'; } }
            loctab_set_game(LGAME_LOC);
            packs_load();
            loc_packs_json_path(got, sizeof got);
            _snprintf_s(exp, sizeof exp, _TRUNCATE, "%s/rem/loc/packs/packs.json", g_client_disp);
            if (!why[0] && (_stricmp(got, exp) != 0 || g_pk_n != 1 || strcmp(g_pk_ord[0].id, "t.lochd") != 0))
                _snprintf_s(why, sizeof why, _TRUNCATE, "Legacy LoC: n=%d pfad '%.200s'", g_pk_n, got);
            if (!why[0]) { /* W572: .sbpack landet im Legacy-Layout neben dem Ordner-Paket (remaster/loc/packs) */
                char dst[1300];
                _snprintf_s(p, sizeof p, _TRUNCATE, "%s/src/loc-friend.sbpack", base);
                packs_add_path(p, 0);
                _snprintf_s(dst, sizeof dst, _TRUNCATE, "%s/rem/loc/packs/loc-friend.sbpack", base);
                if (GetFileAttributesA(dst) == INVALID_FILE_ATTRIBUTES || g_pk_n != 2)
                    _snprintf_s(why, sizeof why, _TRUNCATE, "Legacy LoC-.sbpack: n=%d", g_pk_n);
            }
            loctab_set_game(LGAME_SB);
            packs_json_path(got, sizeof got);
            _snprintf_s(exp, sizeof exp, _TRUNCATE, "%s/rem/packs/packs.json", g_client_disp);
            if (!why[0] && _stricmp(got, exp) != 0)
                _snprintf_s(why, sizeof why, _TRUNCATE, "Legacy SB-Pfad geaendert: '%.200s'", got);
            strcpy_s(g_client_disp, sizeof g_client_disp, keep_cd);
        }
    }
    /* W573 LAUNCHER-TIDY (Fall 74j): Texturen "Original | Packs" in beiden Spielen, Packs-Seite bei Original grau mit Band,
     * Migration HD an + 2x ohne Verlust, Seiten Interface/Tools, Karte Extras ohne Overlay/Editor, Leiste passt */
    {
        char w573[240] = "", tip[400];
        int g, sel0 = ctl(ID_GFX_TEX) ? ComboBox_GetCurSel(ctl(ID_GFX_TEX)) : 0;
        for (g = 0; g < 2 && !w573[0]; g++) {
            const char *gn = g ? "LoC" : "SB";
            uictl_t *pl, *gp = ui_find(ID_GFX_PACKS);
            launcher_settings_t a;
            loctab_set_game(g ? LGAME_LOC : LGAME_SB);
            show_page(P_GFX);
            pump();
            if (ComboBox_GetCount(ctl(ID_GFX_TEX)) != 2 || ui_visible_on(ui_find(ID_REM_SCALE), P_GFX) || !gp ||
                gp->y != LAY_TEX_Y + 9 || !ui_visible_on(gp, P_GFX)) {
                _snprintf_s(w573, sizeof w573, _TRUNCATE, "%s Grafik: Auswahl/Stufe/Packs-Knopf", gn);
                break;
            }
            /* Original: Packs-Seite verwaltbar, Wirkung aus */
            ComboBox_SetCurSel(ctl(ID_GFX_TEX), 0);
            on_command(ID_GFX_TEX, CBN_SELCHANGE);
            on_command(ID_GFX_PACKS, BN_CLICKED);
            pump();
            pl = ui_find(ID_PK_LIST);
            tip[0] = 0;
            tip_text(ID_PK_LVL2, tip, sizeof tip);
            if (g_page != P_PACKS || !packs_inactive() || !ui_visible_on(ui_find(ID_PK_USEHD), P_PACKS) ||
                IsWindowEnabled(ctl(ID_PK_LVL2)) || IsWindowEnabled(ctl(ID_PK_LVL4)) ||
                IsWindowEnabled(ctl(ID_PK_CAT0)) || IsWindowEnabled(ctl(ID_PK_CAPRESET)) ||
                !IsWindowEnabled(ctl(ID_PK_ADD)) || (g_pk_n > 0 && !IsWindowVisible(ctl(ID_PK_LIST))) ||
                !IsWindowEnabled(ctl(ID_PK_LIST)) || /* Liste bedienbar (Auswahl fuer Pruefen/Entfernen) */
                !pl || pl->y != CY0 + 58 + PK_BAND_S || pl->y + pl->h_ != CY0 + 238 ||
                strcmp(tip, LT("gui.pk_inactive_tip")) != 0) {
                _snprintf_s(w573, sizeof w573, _TRUNCATE,
                            "%s Packs inaktiv: Band/grau/Verwaltung (Seite %d inaktiv %d Band %d lv %d/%d cat %d add %d "
                            "liste %d/%d y=%d tip '%.60s')", gn, g_page, packs_inactive(),
                            ui_visible_on(ui_find(ID_PK_USEHD), P_PACKS), IsWindowEnabled(ctl(ID_PK_LVL2)),
                            IsWindowEnabled(ctl(ID_PK_LVL4)), IsWindowEnabled(ctl(ID_PK_CAT0)),
                            IsWindowEnabled(ctl(ID_PK_ADD)), IsWindowVisible(ctl(ID_PK_LIST)),
                            IsWindowEnabled(ctl(ID_PK_LIST)), pl ? pl->y : -1, tip);
                break;
            }
            /* Knopf im Band: Texturen = Packs */
            on_command(ID_PK_USEHD, BN_CLICKED);
            pump();
            lcfg_defaults(&a);
            ui_to_settings(&a);
            if (packs_inactive() || ComboBox_GetCurSel(ctl(ID_GFX_TEX)) != 1 || !a.hd_textures || !a.remaster ||
                ui_visible_on(ui_find(ID_PK_USEHD), P_PACKS) || pl->y != CY0 + 58 || pl->y + pl->h_ != CY0 + 238) {
                _snprintf_s(w573, sizeof w573, _TRUNCATE, "%s Use texture packs: hd=%d sel=%d", gn, a.hd_textures,
                            ComboBox_GetCurSel(ctl(ID_GFX_TEX)));
                break;
            }
            /* Migration: alter Stand HD an + 2x bleibt erhalten (gleiche Schluessel hd_textures/hd_scale) */
            lcfg_defaults(&a);
            a.remaster = a.hd_textures = 1;
            a.hd_scale = 2;
            ui_from_settings(&a);
            lcfg_defaults(&a);
            ui_to_settings(&a);
            if (ComboBox_GetCurSel(ctl(ID_GFX_TEX)) != 1 || !a.hd_textures || a.hd_scale != 2) {
                _snprintf_s(w573, sizeof w573, _TRUNCATE, "%s Migration HD+2x: hd=%d scale=%d", gn, a.hd_textures,
                            a.hd_scale);
                break;
            }
            /* Interface (beide), Tools (beide seit W582, Abzeichen-Editor nur LoC), Ton & Extras ohne Overlay/Editor */
            show_page(P_TOOLS);
            if (g_page != P_TOOLS || !IsWindowVisible(ctl(ID_NAV0 + P_TOOLS)) || /* W582: Tools in beiden Spielen */
                !IsWindowVisible(ctl(ID_NAV0 + P_IFACE)) || ui_visible_on(ui_find(ID_LOC_INSIG), P_TOOLS) != g) {
                _snprintf_s(w573, sizeof w573, _TRUNCATE, "%s Tools/Interface in der Leiste (Seite %d)", gn, g_page);
                break;
            }
            if (ui_visible_on(ui_find(ID_OVLSKIN), P_AUDIO) || ui_visible_on(ui_find(ID_OVLSCHEME), P_AUDIO) ||
                ui_visible_on(ui_find(ID_LOC_INSIG), P_AUDIO) || !ui_visible_on(ui_find(ID_PAL50), P_AUDIO)) {
                _snprintf_s(w573, sizeof w573, _TRUNCATE, "%s Karte Extras: Overlay/Editor noch da", gn);
                break;
            }
            if (g) { /* LoC: zehn Punkte passen auch mit aufgeklappten Multiplayer-Unterpunkten */
                uictl_t *ad;
                on_command(ID_NAV0 + P_LNET, BN_CLICKED);
                pump();
                ad = ui_find(ID_NAV0 + P_ADV);
                if (!ad || !IsWindowVisible(ctl(ID_NAVSUB_ACC)) || ad->y + ad->h_ > WIN_H - 4) {
                    _snprintf_s(w573, sizeof w573, _TRUNCATE, "LoC-Leiste passt nicht (Erweitert bis %d)",
                                ad ? ad->y + ad->h_ : -1);
                }
            }
        }
        if (!w573[0] && (gui_page_from_name("interface") != P_IFACE || gui_page_from_name("tools") != P_TOOLS ||
                         gui_page_from_name("testtools") != P_ALPHA || gui_page_from_name("alpha") != P_ALPHA)) {
            strcpy_s(w573, sizeof w573, "Shot-Namen interface/tools/testtools");
        }
        ComboBox_SetCurSel(ctl(ID_GFX_TEX), sel0);
        on_command(ID_GFX_TEX, CBN_SELCHANGE);
        if (!w573[0]) {
            GT_OK("74j W573 LAUNCHER-TIDY (Texturen Original|Packs SB+LoC, keine Stufe auf Grafik, Packs-Seite bei Original "
                  "grau mit Band + Knopf, Verwaltung frei, Migration HD+2x, Interface beide/Tools beide (W582), Extras ohne "
                  "Overlay/Editor, Leiste passt, Shot-Namen)");
        } else {
            GT_FAIL("74j W573 LAUNCHER-TIDY", "%s", w573);
        }
    }
    /* Aufraeumen: Zustand wie vorher */
    g_loc_res = keep_res;
    g_loc_checked = keep_chk;
    strcpy_s(g_loc_res_path, sizeof g_loc_res_path, keep_rpath);
    if (had_env) {
        gt_setenv("SB_PACKS_DIR", senv);
    } else {
        SetEnvironmentVariableA("SB_PACKS_DIR", NULL);
    }
    loctab_set_game(keep_game);
    g_loc = keep_loc;
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, keep_ucfg);
    packs_load();
    g_env_fix = keep_fix;
    show_page(keep_page);
    packs_fixture_rm(base);
    if (!why[0]) {
        GT_OK("74i W556/W572 LOC-PACKS (LoC: eigene Seite Packs in der Leiste nach Grafik, Packs -> springt dorthin, "
              "loc/packs.json, .sbpack hinzufuegen/ablegen -> LoC-Ordner + gruen, SB-Pakete rot gegen LoC und "
              "umgekehrt, An/Aus/Reihenfolge/Stufe, Hinweis leere Liste EN/DE, SB ohne Multiplayer, SB-Liste unveraendert)");
    } else {
        GT_FAIL("74i W556/W572 LOC-PACKS", "%s", why);
    }
}

/* W582 TEX-DUMP-REAL (Fall 74k): Tools > Collect textures in beiden Spielen. Knopf schaltet nur den naechsten Start des
 * gewaehlten Spiels (Merker je Spiel), Kette tex_dump=1;tex_dump_dir=<absoluter Datenordner>\texture_dump, Merker faellt
 * erst mit texc_started; ohne Merker keine Zusatzwerte; Knoepfe unter dem Abzeichen-Editor (LoC) bzw. oben (SB). */
__declspec(noinline) void w582_texc_gui_selftest(int *pass, int *fail)
{
    char why[400] = "", tmp[1024], base[1100], cfg[1200], keep_ucfg[1200], set[1600], d[1100], t[300];
    int keep_game = g_game, keep_page = g_page, g;
    strcpy_s(keep_ucfg, sizeof keep_ucfg, g_ucfg_test);
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(base, sizeof base, _TRUNCATE, "%sw582_texc_%lu", tmp, GetCurrentProcessId());
    CreateDirectoryA(base, NULL);
    _snprintf_s(cfg, sizeof cfg, _TRUNCATE, "%s/user.cfg", base);
    write_file(cfg, "[display]\nwidth=1280\n");
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, cfg);
    texc_started(LGAME_SB);
    texc_started(LGAME_LOC);
    texc_dir(d, sizeof d);
    if (strlen(d) <= 13 || strcmp(d + strlen(d) - 13, "\\texture_dump") != 0 ||
        !((d[1] == ':' && (d[2] == '\\' || d[2] == '/')) || (d[0] == '\\' && d[1] == '\\'))) {
        _snprintf_s(why, sizeof why, _TRUNCATE, "Ordner nicht absolut/texture_dump: '%s'", d);
    }
    for (g = 0; g < 2 && !why[0]; g++) {
        uictl_t *ua, *uo;
        int y0 = CY0 + (g ? TL_CARD_H + 12 : 0);
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        show_page(P_TOOLS);
        pump();
        ua = ui_find(ID_TEXC_ARM);
        uo = ui_find(ID_TEXC_OPEN);
        if (g_page != P_TOOLS || !IsWindowVisible(ctl(ID_NAV0 + P_TOOLS)) || !ui_visible_on(ua, P_TOOLS) ||
            !ui_visible_on(uo, P_TOOLS) || ui_visible_on(ua, P_PACKS) || ui_visible_on(ui_find(ID_LOC_INSIG), P_TOOLS) != g ||
            !ua || !uo || ua->y != y0 + 40 || uo->y != y0 + 78) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Seite %d, Knoepfe sichtbar %d/%d, y %d/%d (soll %d)", g ? "LoC" : "SB",
                        g_page, ui_visible_on(ua, P_TOOLS), ui_visible_on(uo, P_TOOLS), ua ? ua->y : -1,
                        uo ? uo->y : -1, y0 + 40);
            break;
        }
        strcpy_s(set, sizeof set, "a=1");
        if (texc_set_append(set, sizeof set, g ? LGAME_LOC : LGAME_SB) || strcmp(set, "a=1") != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "%s: ohne Merker Zusatzkette '%.80s'", g ? "LoC" : "SB", set);
            break;
        }
        on_command(ID_TEXC_ARM, BN_CLICKED);
        pump();
        ui_gettext(ctl(ID_TEXC_ARM), t, sizeof t);
        if (!texc_armed(g ? LGAME_LOC : LGAME_SB) || texc_armed(g ? LGAME_SB : LGAME_LOC) ||
            strcmp(t, LT("gui.texc_btn_off")) != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Merker/Knopf nach Klick (%d '%s')", g ? "LoC" : "SB",
                        texc_armed(g ? LGAME_LOC : LGAME_SB), t);
            break;
        }
        {
            char want[1300], acp[1100];
            u8_to_acp(d, acp, sizeof acp);
            _snprintf_s(want, sizeof want, _TRUNCATE, "a=1;tex_dump=1;tex_dump_dir=%s", acp);
            texc_set_append(set, sizeof set, g ? LGAME_LOC : LGAME_SB);
            if (!strchr(acp, ';') && strcmp(set, want) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Kette '%.160s'", g ? "LoC" : "SB", set);
                break;
            }
        }
        if (!texc_armed(g ? LGAME_LOC : LGAME_SB)) { /* Trockenlauf laesst den Merker stehen */
            _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Merker nach Kette weg", g ? "LoC" : "SB");
            break;
        }
        texc_started(g ? LGAME_LOC : LGAME_SB);
        ui_gettext(ctl(ID_TEXC_ARM), t, sizeof t);
        if (texc_armed(g ? LGAME_LOC : LGAME_SB) || strcmp(t, LT("gui.texc_btn_on")) != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "%s: nach dem Start nicht aus ('%s')", g ? "LoC" : "SB", t);
            break;
        }
        on_command(ID_TEXC_ARM, BN_CLICKED); /* an + wieder aus per Knopf */
        on_command(ID_TEXC_ARM, BN_CLICKED);
        if (texc_armed(g ? LGAME_LOC : LGAME_SB)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Knopf schaltet nicht aus", g ? "LoC" : "SB");
            break;
        }
    }
    if (!why[0]) { /* Texte EN/DE vorhanden, Hinweis auf Texture Studio ohne Link */
        const char *tx = LT("gui.texc_txt");
        if (!strstr(tx, "Texture Studio") || strstr(tx, "http") || strstr(tx, "github")) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Text '%.80s'", tx);
        }
    }
    texc_started(LGAME_SB);
    texc_started(LGAME_LOC);
    loctab_set_game(keep_game);
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, keep_ucfg);
    show_page(keep_page);
    DeleteFileA(cfg);
    RemoveDirectoryA(base);
    if (!why[0]) {
        GT_OK("74k W582 TEX-DUMP-REAL (Tools > Collect textures in SB und LoC, Merker je Spiel nur naechster Start, Kette "
              "tex_dump=1;tex_dump_dir=<absolut>\\texture_dump, aus nach Start, ohne Merker nichts, Knopf-Lage je Spiel, "
              "Text ohne Link)");
    } else {
        GT_FAIL("74k W582 TEX-DUMP-REAL", "%s", why);
    }
}
