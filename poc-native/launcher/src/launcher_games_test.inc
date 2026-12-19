/* launcher_games_test.inc - Selbsttest Spieleverwaltung (lgame_selftest).
 * W939 V9: mechanisch aus launcher_games.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_games.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

#define printf cli_printf
/* ------------------------------------------------------------------ */
/* Selbsttest (reine Logik)                                            */
/* ------------------------------------------------------------------ */
static void st_xbe(uint8_t *xb, size_t n, uint32_t tid)
{
    uint32_t v;
    memset(xb, 0, n);
#define ST_PUT(off, val) do { v = (val); memcpy(xb + (off), &v, 4); } while (0)
    ST_PUT(0, 0x48454258u); /* "XBEH" */
    ST_PUT(0x104, 0x10000u);
    ST_PUT(0x118, 0x10200u);
    ST_PUT(0x208, tid);
    ST_PUT(0x2A0, 7u);
    ST_PUT(0x2AC, 1u);
#undef ST_PUT
}

static int st_write(const char *p, const void *b, size_t n)
{
    FILE *f = NULL;
    int ok;
    if (u8_fopen_s(&f, p, "wb") != 0 || !f) {
        return 0;
    }
    ok = fwrite(b, 1, n, f) == n;
    fclose(f);
    return ok;
}

static int st_read(const char *p, char *b, size_t cap)
{
    FILE *f = NULL;
    size_t n = 0;
    b[0] = '\0';
    if (u8_fopen_s(&f, p, "r") != 0 || !f) {
        return 0;
    }
    n = fread(b, 1, cap - 1, f);
    fclose(f);
    b[n] = '\0';
    return 1;
}

void lgame_selftest(int *pass, int *fail)
{
    char tmp[1024], dir[1100], cfg[1200], buf[8192], why[300] = "", keep[16];
    lgame_state_t a, b;
    lgame_img_t r;
    uint8_t xb[0x300];
    u8_GetTempPath(tmp, sizeof tmp);
    /* Ordner mit Umlaut (Pfade UTF-8 intern, ANSI in user.cfg) */
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw276_l" U8_OE "c", tmp);
    u8_CreateDirectory(dir);
    _snprintf_s(cfg, sizeof cfg, _TRUNCATE, "%s\\user.cfg", dir);

    /* --- 1: user.cfg-Rundweg, fremde Zeilen bleiben, Doppelte weg --- */
    u8_DeleteFile(cfg);
    if (lgame_cfg_load(cfg, &a) != 1 || a.game != LGAME_SB || a.loc_image[0]) {
        strcpy_s(why, sizeof why, "fehlende Datei != Standard (sb)");
    }
    if (!why[0]) {
        static const char kIn[] = "[display]\nwidth=1280\n# mein Kommentar\nlauncher_game=loc\n"
                                  "launcher_game=sb\nhdd_root=HDD\n";
        st_write(cfg, kIn, sizeof kIn - 1);
        if (lgame_cfg_load(cfg, &a) != 0 || a.game != LGAME_SB) {
            strcpy_s(why, sizeof why, "letzte Zeile gewinnt nicht");
        }
    }
    if (!why[0]) {
        lgame_defaults(&a);
        a.game = LGAME_LOC;
        _snprintf_s(a.loc_image, sizeof a.loc_image, _TRUNCATE, "%s\\Line of Contact.iso", dir);
        strcpy_s(a.loc_server, sizeof a.loc_server, "play.example.net:3074");
        if (lgame_cfg_save(cfg, &a) != 0 || lgame_cfg_load(cfg, &b) != 0) {
            strcpy_s(why, sizeof why, "Speichern/Laden");
        } else if (b.game != LGAME_LOC || strcmp(a.loc_image, b.loc_image) != 0 ||
                   strcmp(a.loc_server, b.loc_server) != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Rundweg: %d '%s' '%s'", b.game, b.loc_image,
                        b.loc_server);
        }
    }
    if (!why[0]) {
        const char *g1;
        st_read(cfg, buf, sizeof buf);
        g1 = strstr(buf, "launcher_game=");
        if (!strstr(buf, "width=1280\n") || !strstr(buf, "# mein Kommentar\n") ||
            !strstr(buf, "hdd_root=HDD\n") || !g1 || strstr(g1 + 1, "launcher_game=") ||
            !strstr(buf, "launcher_game=loc\n") || !strstr(buf, "launcher_loc_server=play.example.net:3074\n")) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Inhalt: %.80s", buf); /* ohne Temp-Pfad */
        }
    }
    if (!why[0]) { /* Umschalten zurueck: Pfad bleibt (je Spiel eigener Abbild-Pfad) */
        a.game = LGAME_SB;
        if (lgame_cfg_save(cfg, &a) != 0 || lgame_cfg_load(cfg, &b) != 0 || b.game != LGAME_SB ||
            strcmp(b.loc_image, a.loc_image) != 0) {
            strcpy_s(why, sizeof why, "zurueck auf sb: LoC-Pfad verloren");
        }
    }
    if (!why[0]) {
        printf("PASS W276 loctab: user.cfg (Spielwahl merken, LoC-Abbild/Server eigen, fremde Zeilen bleiben, Doppelte weg, Umlaut)\n");
        (*pass)++;
    } else {
        printf("FAIL W276 loctab user.cfg: %s\n", why);
        (*fail)++;
    }

    /* --- 2: getrennte Datenordner + Erkennung (Ordner/xbe/ISO) --- */
    why[0] = '\0';
    {
        char o[1200];
        lgame_loc_dir("C:\\Data\\Steelbound", o, sizeof o);
        if (strcmp(o, "C:\\Data\\Steelbound\\loc") != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "loc_dir '%s'", o);
        }
        lgame_loc_dir("C:\\Data\\Steelbound\\", o, sizeof o);
        if (!why[0] && strcmp(o, "C:\\Data\\Steelbound\\loc") != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "loc_dir mit Trenner '%s'", o);
        }
    }
    if (!why[0]) {
        static const struct { uint32_t tid; int kind; } k[] = {
            { LGAME_TID_LOC, LGAME_IMG_LOC }, { LGAME_TID_LOC_JP, LGAME_IMG_LOC_JP },
            { LGAME_TID_SB, LGAME_IMG_SB }, { 0x4D530004u, LGAME_IMG_OTHER },
        };
        int i;
        for (i = 0; i < 4 && !why[0]; i++) {
            char p[1200], acp[1200];
            st_xbe(xb, sizeof xb, k[i].tid);
            /* Ordner mit default.xbe */
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\default.xbe", dir);
            st_write(p, xb, sizeof xb);
            if (lgame_loc_check(dir, &r) != k[i].kind || r.title_id != k[i].tid) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Ordner %08X -> %d", k[i].tid, r.kind);
            }
            /* direkte .xbe */
            if (!why[0] && (lgame_loc_check(p, &r) != k[i].kind || strlen(r.sha256) != 64)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "xbe %08X -> %d", k[i].tid, r.kind);
            }
            u8_DeleteFile(p);
            /* Abbild */
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\t.iso", dir);
            u8_to_acp(p, acp, sizeof acp);
            if (!why[0] && (iso_vfs_make_test_image(acp, xb, sizeof xb) != 0 ||
                            lgame_loc_check(p, &r) != k[i].kind ||
                            r.startable != (k[i].kind == LGAME_IMG_LOC && lgame_loc_client_ready()))) { /* W353 */
                _snprintf_s(why, sizeof why, _TRUNCATE, "ISO %08X -> %d", k[i].tid, r.kind);
            }
            u8_DeleteFile(p);
        }
        if (!why[0]) {
            char p[1200];
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\fehlt.iso", dir);
            if (lgame_loc_check(p, &r) != LGAME_IMG_MISSING || lgame_loc_check("", &r) != LGAME_IMG_NONE) {
                strcpy_s(why, sizeof why, "fehlend/leer");
            }
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\kaputt.iso", dir);
            st_write(p, "kein Abbild", 11);
            if (!why[0] && lgame_loc_check(p, &r) != LGAME_IMG_UNREADABLE) {
                strcpy_s(why, sizeof why, "kaputtes Abbild");
            }
            u8_DeleteFile(p);
            if (!why[0] && lgame_loc_check(dir, &r) != LGAME_IMG_UNREADABLE) {
                strcpy_s(why, sizeof why, "Ordner ohne default.xbe");
            }
        }
    }
    if (!why[0]) { /* optional: echte LoC-XBE (nur Erkennung, nichts gespeichert) */
        char real[1100];
        if (u8_GetEnv("SB_TEST_LOC_XBE", real, sizeof real) > 0) {
            lgame_loc_check(real, &r);
            printf("     (W276: echte LoC-XBE: Art %d, Title-ID %08X, Region %u)\n", r.kind,
                   r.title_id, r.region);
            if (r.kind != LGAME_IMG_LOC) {
                strcpy_s(why, sizeof why, "echte LoC-XBE nicht erkannt");
            }
        }
    }
    if (!why[0]) {
        printf("PASS W276 loctab: getrennte Datenordner (<Daten>\\loc) + Erkennung per Title-ID (LoC/LoC-JP/SB/fremd; Ordner, .xbe, ISO; fehlend, kaputt)\n");
        (*pass)++;
    } else {
        printf("FAIL W276 loctab Erkennung: %s\n", why);
        (*fail)++;
    }

    /* --- 2a: W378 LOC-IMAGE-VARIANT: Client-Erkennung beider 1.0-XBEs (Media-Patch
     * und unveraendert) per SHA-256; optional echte XBEs (SB_TEST_LOC_XBES, Dateien mit ";" getrennt) --- */
    why[0] = '\0';
    {
        static const char k_up[] = "B75FAAF36947F967C33435EC64FA792F9F99B9BC40254CF91484FA13347E4117";
        char sh[66];
        if (sb_gamever_loc_variant(SB_GAMEVER_LOC_SHA) != 1 ||
            sb_gamever_loc_variant(SB_GAMEVER_LOC_SHA_STOCK) != 2 || sb_gamever_loc_variant(k_up) != 2) {
            strcpy_s(why, sizeof why, "bekannte LoC-SHA nicht zugeordnet");
        }
        strcpy_s(sh, sizeof sh, SB_GAMEVER_LOC_SHA_STOCK);
        sh[63] = sh[63] == '7' ? '8' : '7'; /* ein Zeichen anders */
        if (!why[0] && (sb_gamever_loc_variant(sh) != 0 || sb_gamever_loc_variant("") != 0 ||
                        sb_gamever_loc_variant(NULL) != 0 ||
                        sb_gamever_loc_variant("a8285ca55dee8e770ef180f22665981101b3818e7e00858e60daa766b8b2e8f7") != 0)) {
            strcpy_s(why, sizeof why, "fremde SHA als LoC erkannt");
        }
        strcpy_s(sh, sizeof sh, SB_GAMEVER_LOC_SHA);
        strcat_s(sh, sizeof sh, "0"); /* 65 Zeichen */
        if (!why[0] && sb_gamever_loc_variant(sh) != 0) {
            strcpy_s(why, sizeof why, "zu lange SHA als LoC erkannt");
        }
    }
    if (!why[0]) {
        char list[2200], *ctx = NULL, *tok;
        if (u8_GetEnv("SB_TEST_LOC_XBES", list, sizeof list) > 0) {
            for (tok = strtok_s(list, ";", &ctx); tok && !why[0]; tok = strtok_s(NULL, ";", &ctx)) {
                uint8_t *xb2 = NULL;
                size_t n2 = 0;
                sb_gamever_t gv;
                memset(&gv, 0, sizeof gv);
                if (read_file_u8(tok, &xb2, &n2) != 0) {
                    continue; /* Ordner/ISO prueft W276 oben */
                }
                sb_gamever_check(xb2, n2, &gv);
                free(xb2);
                printf("     (W378: echte LoC-XBE: loc=%d, Version %u, sha256 %.16s...)\n", gv.loc, gv.version,
                       gv.sha256);
                if (!gv.loc || gv.title_id != SB_GAMEVER_LOC_TITLE) {
                    strcpy_s(why, sizeof why, "echte LoC-XBE vom Client nicht erkannt");
                }
            }
        }
    }
    if (!why[0]) {
        printf("PASS W378 locvariant: Client erkennt LoC 1.0 mit Media-Patch (loc=1) und unveraendert (loc=2), fremde/kaputte SHA nicht\n");
        (*pass)++;
    } else {
        printf("FAIL W378 locvariant: %s\n", why);
        (*fail)++;
    }

    /* --- 2a2: W384 (GH #52): LoC-Start mit .xbe/Ordner = Ordner-Modus (game_image leer, sonst
     * liest der Client die XBE als ISO bzw. nimmt das SB-Abbild aus user.cfg); ISO bleibt game_image;
     * ';' maskiert; unbekannte LoC-Fassung (z. B. Titel-Update) -> klare Meldung + Start gesperrt --- */
    why[0] = '\0';
    {
        char p[1200], d2[1200], iso[1200], pacp[1200], dacp[1200], set[4096], xu[1200], want[4096], m[600];
        lgame_img_t f;
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\default.xbe", dir);
        _snprintf_s(d2, sizeof d2, _TRUNCATE, "%s\\", dir);
        _snprintf_s(iso, sizeof iso, _TRUNCATE, "%s\\L;oc.iso", dir);
        st_xbe(xb, sizeof xb, LGAME_TID_LOC);
        st_write(p, xb, sizeof xb);
        u8_to_acp(p, pacp, sizeof pacp);
        u8_to_acp(dir, dacp, sizeof dacp);
        _snprintf_s(want, sizeof want, _TRUNCATE, "loc_boot=1;game_image=;xbe_path=%s;media_root=%s", pacp, dacp);
        lgame_loc_image_set(p, set, sizeof set, xu, sizeof xu);
        if (strcmp(set, want) != 0 || strcmp(xu, p) != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, ".xbe -> '%.200s'", set);
        }
        lgame_loc_image_set(dir, set, sizeof set, xu, sizeof xu);
        if (!why[0] && (strcmp(set, want) != 0 || strcmp(xu, p) != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Ordner -> '%.200s'", set);
        }
        lgame_loc_image_set(d2, set, sizeof set, xu, sizeof xu);
        if (!why[0] && strcmp(set, want) != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Ordner mit Trenner -> '%.200s'", set);
        }
        lgame_loc_image_set(iso, set, sizeof set, xu, sizeof xu); /* ISO (auch fehlend): game_image */
        u8_to_acp(iso, pacp, sizeof pacp);
        if (!why[0] && (strncmp(set, "loc_boot=1;game_image=", 22) != 0 || strstr(set, "xbe_path") ||
                        !strstr(set, "L\\;oc.iso") || strcmp(xu, iso) != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "ISO -> '%.200s'", set);
        }
        /* Fassung: synthetische LoC-XBE (unbekannte SHA) = ver_unknown, Start gesperrt mit Meldung */
        if (!why[0] && (lgame_loc_check(p, &f) != LGAME_IMG_LOC || !f.ver_unknown)) {
            strcpy_s(why, sizeof why, "unbekannte LoC-Fassung nicht markiert");
        }
        if (!why[0] && lgame_loc_client_ready() &&
            (lgame_loc_start_gate(&f, m, sizeof m) != 1 || !strstr(m, "4343000"))) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Startsperre '%.200s'", m);
        }
        if (!why[0] && lgame_loc_client_ready() && (lgame_img_msg(&f, p, m, sizeof m) != 3 || !strstr(m, "4343000"))) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Meldung '%.200s'", m);
        }
        memset(&f, 0, sizeof f); /* bekannte Fassung: ver_unknown 0 -> Start frei */
        f.kind = LGAME_IMG_LOC;
        f.startable = lgame_loc_client_ready();
        if (!why[0] && lgame_loc_client_ready() && lgame_loc_start_gate(&f, m, sizeof m) != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "bekannte Fassung gesperrt '%.200s'", m);
        }
        u8_DeleteFile(p);
    }
    if (!why[0]) {
        printf("PASS W384 loc-folder: LoC-Start mit .xbe/Ordner im Ordner-Modus (game_image leer), ISO als game_image, ';' maskiert, unbekannte LoC-Fassung gesperrt mit Meldung\n");
        (*pass)++;
    } else {
        printf("FAIL W384 loc-folder: %s\n", why);
        (*fail)++;
    }

    /* --- 2b: W369 LAUNCHER-XBE-PICK: .xbe/Spielordner in der SB-Karte =
     * Ordner-Modus; falsches Spiel -> Hinweis auf den anderen Tab (EN/DE) --- */
    why[0] = '\0';
    strcpy_s(keep, sizeof keep, sb_lang_code());
    {
        char p[1200], d2[1200], iso[1200], acp[1200], m[1200], m2[1200];
        launcher_settings_t s;
        int li, rc;
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\default.xbe", dir);
        _snprintf_s(d2, sizeof d2, _TRUNCATE, "%s\\", dir);
        _snprintf_s(iso, sizeof iso, _TRUNCATE, "%s\\w369.iso", dir);
        for (li = 0; li < 2 && !why[0]; li++) {
            sb_lang_set(li ? "de" : "en");
            /* SB-xbe (Datei, Ordner, Ordner mit Trenner): angenommen, Fassung geprueft */
            st_xbe(xb, sizeof xb, LGAME_TID_SB);
            st_write(p, xb, sizeof xb);
            rc = lcfg_image_check(p, m, sizeof m);
            if ((rc != 0 && rc != 4) || !strstr(m, "43430002")) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "SB-xbe rc %d '%.120s'", rc, m);
            } else if (lcfg_image_check(dir, m2, sizeof m2) != rc || strcmp(m, m2) != 0 ||
                       lcfg_image_check(d2, m2, sizeof m2) != rc) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "SB-Ordner '%.120s'", m2);
            }
            lcfg_defaults(&s);
            strcpy_s(s.game_image, sizeof s.game_image, p);
            if (!why[0] && (!lcfg_image_folder_mode(&s) || s.game_image[0] ||
                            strcmp(s.media_root, dir) != 0 || strcmp(s.xbe_path, p) != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Ordner-Modus aus xbe: '%.60s'", s.media_root);
            }
            lcfg_defaults(&s);
            strcpy_s(s.game_image, sizeof s.game_image, d2);
            if (!why[0] && (!lcfg_image_folder_mode(&s) || strcmp(s.media_root, dir) != 0 ||
                            strcmp(s.xbe_path, p) != 0)) {
                strcpy_s(why, sizeof why, "Ordner-Modus aus Ordner");
            }
            lcfg_defaults(&s);
            strcpy_s(s.game_image, sizeof s.game_image, p);
            if (!why[0] && (lcfg_validate(&s, m2, sizeof m2) == 0 ? rc != 0 : strcmp(m, m2) != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "validate xbe '%.120s'", m2);
            }
            /* SB-xbe in der LoC-Karte -> Hinweis auf den SB-Tab */
            if (!why[0] && (lgame_loc_check(p, &r) != LGAME_IMG_SB || lgame_img_msg(&r, p, m, sizeof m) != 3 ||
                            strcmp(m, LT("gui.loc_img_sb")) != 0 || !strstr(m, "Steel Battalion") ||
                            !strstr(m, li ? "Tab" : "tab"))) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "SB in LoC-Karte '%.120s'", m);
            }
            /* LoC-xbe (Datei, Ordner, ISO, Erweitert) in der SB-Karte -> Hinweis auf den LoC-Tab */
            st_xbe(xb, sizeof xb, LGAME_TID_LOC);
            st_write(p, xb, sizeof xb);
            if (!why[0] && (lcfg_image_check(p, m, sizeof m) != 5 || strcmp(m, LT("cfg.image_is_loc")) != 0 ||
                            !strstr(m, "Line of Contact") || !strstr(m, li ? "Tab" : "tab") ||
                            lcfg_image_check(dir, m2, sizeof m2) != 5)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "LoC in SB-Karte '%.120s'", m);
            }
            u8_to_acp(iso, acp, sizeof acp);
            if (!why[0] && (iso_vfs_make_test_image(acp, xb, sizeof xb) != 0 ||
                            lcfg_image_check(iso, m2, sizeof m2) != 5 || strcmp(m, m2) != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "LoC-ISO in SB-Karte '%.120s'", m2);
            }
            u8_DeleteFile(iso);
            lcfg_defaults(&s);
            s.game_image[0] = '\0';
            strcpy_s(s.media_root, sizeof s.media_root, dir);
            strcpy_s(s.xbe_path, sizeof s.xbe_path, p);
            if (!why[0] && (lcfg_validate(&s, m2, sizeof m2) == 0 || strcmp(m, m2) != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "LoC Erweitert '%.120s'", m2);
            }
            /* kaputte .xbe: eigener Text statt "kein Xbox-Abbild (XDVDFS)" */
            st_write(p, "kein XBE", 8);
            if (!why[0] && (lcfg_image_check(p, m, sizeof m) != 2 || !strstr(m, "default.xbe") ||
                            strstr(m, "XDVDFS"))) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "kaputte xbe '%.120s'", m);
            }
            u8_DeleteFile(p);
            /* Ordner ohne default.xbe: unveraendert Ordner-Hinweis, kein Ordner-Modus */
            lcfg_defaults(&s);
            strcpy_s(s.game_image, sizeof s.game_image, dir);
            if (!why[0] && (lcfg_image_check(dir, m, sizeof m) != 1 || lcfg_image_folder_mode(&s) ||
                            strcmp(s.game_image, dir) != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Ordner ohne xbe '%.120s'", m);
            }
        }
    }
    sb_lang_set(keep);
    if (!why[0]) {
        printf("PASS W369 xbe-pick: .xbe/Spielordner in der SB-Karte = Ordner-Modus (Datei, Ordner, Trenner, validate); LoC in SB-Karte (xbe/Ordner/ISO/Erweitert) und SB in LoC-Karte -> Tab-Hinweis EN/DE; kaputte xbe, Ordner ohne xbe\n");
        (*pass)++;
    } else {
        printf("FAIL W369 xbe-pick: %s\n", why);
        (*fail)++;
    }

    /* --- 3: Startsperre + Texte EN/DE --- */
    why[0] = '\0';
    strcpy_s(keep, sizeof keep, sb_lang_code());
    {
        int li;
        for (li = 0; li < 2 && !why[0]; li++) {
            char m[600];
            lgame_img_t ok;
            memset(&ok, 0, sizeof ok);
            ok.kind = LGAME_IMG_LOC;
            ok.title_id = LGAME_TID_LOC;
            sb_lang_set(li ? "de" : "en");
            SetEnvironmentVariableA("SB_TEST_LOC_READY", "0"); /* W353: Sperre erzwingen (intern sonst frei) */
            if (lgame_loc_start_gate(&ok, m, sizeof m) != 1 || strcmp(m, LT("gui.loc_soon")) != 0 ||
                !strstr(m, li ? "abgeschaltet" : "switched off")) { /* W635: Notschalter-Text statt "Coming soon" */
                _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Sperre '%s'", li ? "de" : "en", m);
            } else if (lgame_loc_start_gate(NULL, m, sizeof m) != 1) {
                strcpy_s(why, sizeof why, "Sperre ohne Abbild");
            }
            if (!why[0] && (lgame_img_msg(&ok, "", m, sizeof m) != 1 || !strstr(m, "43430009"))) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Text ok '%s'", m);
            }
            ok.kind = LGAME_IMG_SB;
            if (!why[0] && (lgame_img_msg(&ok, "", m, sizeof m) != 3 || !strstr(m, "Steel Battalion"))) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Text SB '%s'", m);
            }
            ok.kind = LGAME_IMG_UNREADABLE;
            if (!why[0] && (lgame_img_msg(&ok, "X:\\a.iso", m, sizeof m) != 2 || !strstr(m, "X:\\a.iso"))) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Text kaputt '%s'", m);
            }
            /* spaeterer Weg: Client bereit -> LoC startbar, anderes Abbild nicht */
            SetEnvironmentVariableA("SB_TEST_LOC_READY", "1");
            ok.kind = LGAME_IMG_LOC;
            if (!why[0] && lgame_loc_start_gate(&ok, m, sizeof m) != 0) {
                strcpy_s(why, sizeof why, "bereit: LoC gesperrt");
            }
            ok.kind = LGAME_IMG_SB;
            if (!why[0] && (lgame_loc_start_gate(&ok, m, sizeof m) != 1 ||
                            strcmp(m, LT("gui.loc_start_noimg")) != 0)) {
                strcpy_s(why, sizeof why, "bereit: SB-Abbild nicht gesperrt");
            }
            SetEnvironmentVariableA("SB_TEST_LOC_READY", NULL);
        }
    }
    sb_lang_set(keep);
    if (!why[0]) {
        printf("PASS W276 loctab: LoC-Start gesperrt mit Meldung (EN/DE), spaeterer Freigabeweg, Texte je Erkennung\n");
        (*pass)++;
    } else {
        printf("FAIL W276 loctab Startsperre: %s\n", why);
        (*fail)++;
    }

    /* --- 4: W292 LOC-COMM: Community-Fassung -> LoC-Start grau (Nutzer 15.11.) ---
     * Der Client enthaelt die LoC-Netz-HLE in beiden Fassungen; gesperrt bleibt
     * nur der Launcher-Start. Ohne Test-Freigabe: nie startbar, Sperrmeldung,
     * erkanntes LoC-Abbild bleibt "nicht startbar"; Tab/Erkennung laufen weiter. */
    why[0] = '\0';
    {
        char m[600];
        lgame_img_t ok;

        char p[1200];
        /* W353/W389: Community mit SB_LOC_PLAY (Standard seit 0.3.0) und intern frei; nur Notschalter OFF grau */
#if defined(SB_EDITION_COMMUNITY) && SB_EDITION_COMMUNITY && !(defined(SB_LOC_PLAY) && SB_LOC_PLAY)
        const int want = 0;
#else
        const int want = 1;
#endif
        SetEnvironmentVariableA("SB_TEST_LOC_READY", NULL);
        memset(&ok, 0, sizeof ok);
        ok.kind = LGAME_IMG_LOC;
        ok.title_id = LGAME_TID_LOC;
        if (lgame_loc_build_ready() != want || lgame_loc_client_ready() != want) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Freigabe der Ausgabe != %d", want);
        } else if (lgame_loc_start_gate(&ok, m, sizeof m) != !want ||
                   (!want && strcmp(m, LT("gui.loc_soon")) != 0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Startsperre falsch '%s'", m);
        }
        if (!why[0]) { /* echtes (synthetisches) LoC-Abbild: erkannt, startbar nur mit Freigabe */
            st_xbe(xb, sizeof xb, LGAME_TID_LOC);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\default.xbe", dir);
            st_write(p, xb, sizeof xb);
            if (lgame_loc_check(dir, &r) != LGAME_IMG_LOC || r.startable != want) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "LoC-Abbild Art %d startbar %d", r.kind, r.startable);
            }
            u8_DeleteFile(p);
        }
    }
    if (!why[0]) {
#if defined(SB_EDITION_COMMUNITY) && SB_EDITION_COMMUNITY && !(defined(SB_LOC_PLAY) && SB_LOC_PLAY)
        printf("PASS W292 loctab: Community-Fassung (Notschalter SB_LOC_PLAY=OFF) - LoC-Start grau (gesperrt, Meldung, LoC-Abbild erkannt aber nicht startbar)\n");
#elif defined(SB_EDITION_COMMUNITY) && SB_EDITION_COMMUNITY
        printf("PASS W389 loctab: Community-Fassung (SB_LOC_PLAY, Standard seit 0.3.0) - LoC-Start frei, LoC-Abbild startbar\n");
#else
        printf("PASS W353 loctab: interne Ausgabe - LoC-Start frei, LoC-Abbild startbar\n");
#endif
        (*pass)++;
    } else {
        printf("FAIL W292 loctab Community-LoC-Start grau: %s\n", why);
        (*fail)++;
    }
    /* --- W402 LAUNCHER-PERGAME: einmalige Uebernahme der gemeinsamen Werte in beide Spiele --- */
    {
        char lcf[1200], lb[8192];
        why[0] = '\0';
        lgame_cfg_path(cfg, LGAME_LOC, lcf, sizeof lcf);
        u8_DeleteFile(cfg);
        u8_DeleteFile(lcf);
        if (strcmp(lcf + strlen(lcf) - 12, "user_loc.cfg") != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Pfad '%s'", lcf);
        } else if (lgame_pergame_migrate(cfg, lcf) != 0 || st_read(lcf, lb, sizeof lb)) {
            strcpy_s(why, sizeof why, "neu (ohne user.cfg): etwas uebernommen/angelegt");
        }
        if (!why[0]) {
            static const char kOld[] = "# user.cfg - vom Launcher geschrieben\n[xbe]\nxbe_path=C:\\sb\\default.xbe\n"
                                       "[game]\ngame_image=D:\\sb.iso\nhdd_root=HDD\n[display]\nwidth=2560\nheight=1080\n"
                                       "[game]\ngame_tick=30\n[audio]\nvolume_music=30\n[render]\nshading=1\nlight_world=0.8\n"
                                       "update_check=1\n# launcher: chosen game (sb = Steel Battalion, loc = Line of Contact)\n"
                                       "launcher_game=loc\nlauncher_loc_image=D:\\loc.iso\nlauncher_loc_online=1\n"
                                       "# Line of Contact picture format (0 = 4:3 original, 1 = 16:9, 2 = 720p)\nloc_widescreen=1\n";
            st_write(cfg, kOld, sizeof kOld - 1);
            if (lgame_pergame_migrate(cfg, lcf) != 1) {
                strcpy_s(why, sizeof why, "alte user.cfg nicht uebernommen");
            } else if (!st_read(lcf, lb, sizeof lb) || !strstr(lb, "width=2560\n") || !strstr(lb, "volume_music=30\n") ||
                       !strstr(lb, "light_world=0.8\n") || !strstr(lb, "loc_widescreen=1\n")) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "LoC-Kopie unvollstaendig: %.120s", lb);
            } else if (strstr(lb, "xbe_path") || strstr(lb, "game_image") || strstr(lb, "hdd_root") ||
                       strstr(lb, "launcher_") || strstr(lb, "update_check") || strstr(lb, "# launcher:")) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "LoC-Kopie mit SB-/Launcher-Zeilen: %.160s", lb);
            } else if (!st_read(cfg, buf, sizeof buf) || !strstr(buf, "launcher_pergame=1\n") ||
                       !strstr(buf, "width=2560\n") || !strstr(buf, "xbe_path=") || !strstr(buf, "launcher_loc_online=1\n") ||
                       strstr(buf, "loc_widescreen") || strstr(buf, "# Line of Contact picture")) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "user.cfg nach Uebernahme: %.160s", buf);
            }
        }
        if (!why[0]) { /* idempotent: zweiter Lauf aendert nichts, auch nicht nach Aenderung in LoC */
            st_write(lcf, "width=1111\n", 11);
            if (lgame_pergame_migrate(cfg, lcf) != 0 || !st_read(lcf, lb, sizeof lb) || strcmp(lb, "width=1111\n") != 0) {
                strcpy_s(why, sizeof why, "zweiter Lauf hat erneut kopiert");
            }
            u8_DeleteFile(lcf); /* geloescht (Nutzer) -> Markierung gilt, keine neue Kopie */
            if (!why[0] && (lgame_pergame_migrate(cfg, lcf) != 0 || st_read(lcf, lb, sizeof lb))) {
                strcpy_s(why, sizeof why, "markiert, aber erneut kopiert");
            }
        }
        if (!why[0]) { /* vorhandene LoC-Datei ohne Markierung: nur markieren, nichts ueberschreiben */
            st_write(cfg, "width=800\n", 10);
            st_write(lcf, "width=1234\n", 11);
            if (lgame_pergame_migrate(cfg, lcf) != 1 || !st_read(lcf, lb, sizeof lb) || strcmp(lb, "width=1234\n") != 0 ||
                !lgame_pergame_marked(cfg)) {
                strcpy_s(why, sizeof why, "vorhandene user_loc.cfg ueberschrieben bzw. nicht markiert");
            }
        }
        if (!why[0]) {
            char o2[300];
            lgame_cfg_path("C:\\x\\w402_t.cfg", LGAME_LOC, o2, sizeof o2);
            if (strcmp(o2, "C:\\x\\w402_t_loc.cfg") != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Testname '%s'", o2);
            }
            lgame_cfg_path("C:\\x\\user.cfg", LGAME_SB, o2, sizeof o2);
            if (!why[0] && strcmp(o2, "C:\\x\\user.cfg") != 0) {
                strcpy_s(why, sizeof why, "SB-Pfad veraendert");
            }
        }
        if (!why[0]) {
            printf("PASS W402 pergame: Uebernahme alter gemeinsamer Werte einmalig in beide Spiele (Kopie ohne SB-Pfade/launcher_*/"
                   "Update, Markierung launcher_pergame=1, Bildformat nur LoC), idempotent, vorhandene LoC-Datei bleibt, "
                   "neu ohne Kopie\n");
            (*pass)++;
        } else {
            printf("FAIL W402 pergame: %s\n", why);
            (*fail)++;
        }
        u8_DeleteFile(lcf);
    }
    u8_DeleteFile(cfg);
    {
        wchar_t w[1200];
        u8_to_w(dir, w, 1200);
        RemoveDirectoryW(w);
    }
}
