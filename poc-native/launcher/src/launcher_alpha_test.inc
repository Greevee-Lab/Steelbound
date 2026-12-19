/* launcher_alpha_test.inc - Selbsttest Alpha-Test-Ordner (la_selftest) und Testzugriffe.
 * W939 V9: mechanisch aus launcher_alpha.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_alpha.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* ------------------------------------------------------------------ */
/* Selbsttest                                                          */
/* ------------------------------------------------------------------ */
#define LT_OK(name)                       \
    do {                                  \
        printf("PASS %s\n", name);        \
        (*pass)++;                        \
    } while (0)
#define LT_FAIL(name, fmt, ...)                          \
    do {                                                 \
        printf("FAIL %s: " fmt "\n", name, __VA_ARGS__); \
        (*fail)++;                                       \
    } while (0)

static void st_write(const char *path, const void *data, size_t n)
{
    FILE *f = NULL;
    if (u8_fopen_s(&f, path, "wb") == 0 && f) {
        fwrite(data, 1, n, f);
        fclose(f);
    }
}

static void st_wstr(const char *path, const char *text)
{
    st_write(path, text, strlen(text));
}

static void st_engdat(const char *dir, int model, unsigned size, uint32_t gen)
{
    uint8_t b[300];
    char p[LA_P];
    memset(b, 0x11 * (model & 7), sizeof b);
    b[0xBC] = (uint8_t)gen;
    b[0xBD] = (uint8_t)(gen >> 8);
    b[0xBE] = (uint8_t)(gen >> 16);
    b[0xBF] = (uint8_t)(gen >> 24);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\ENGDAT%02d.ENG", dir, model);
    st_write(p, b, size);
}

static int st_hash(const char *path, char hex[65])
{
    FILE *f = NULL;
    uint8_t buf[4096], h[32];
    sb_sha256_t c;
    size_t n;
    hex[0] = '\0';
    if (u8_fopen_s(&f, path, "rb") != 0 || !f) {
        return 0;
    }
    sb_sha256_init(&c);
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
        sb_sha256_update(&c, buf, n);
    }
    fclose(f);
    sb_sha256_final(&c, h);
    sb_sha256_hex(h, hex);
    return 1;
}

static int st_exists(const char *u8)
{
    return u8_GetFileAttributes(u8) != INVALID_FILE_ATTRIBUTES;
}

static int st_dir_empty(const char *u8)
{
    char pat[LA_P];
    u8_find_t fd;
    int empty = 1;
    _snprintf_s(pat, sizeof pat, _TRUNCATE, "%s\\*", u8);
    if (u8_find_first(pat, &fd)) {
        do {
            if (strcmp(fd.name, ".") != 0 && strcmp(fd.name, "..") != 0) {
                empty = 0;
            }
        } while (empty && u8_find_next(&fd));
        u8_find_close(&fd);
    }
    return empty && st_exists(u8);
}

/* Verzeichnis-Verknuepfung (Junction) link -> target; 1 = angelegt.
 * W513 DEFENDER: nur Selbsttest. Release-Builds (SB_VERSION gesetzt, ohne SB_TEST_HOOKS) enthalten das
 * Anlegen per FSCTL_SET_REPARSE_POINT nicht (typisches Heuristik-Merkmal); der Fall W272 c meldet dort
 * "uebersprungen", die Schutzpruefung selbst laeuft unveraendert. */
#if defined(SB_TEST_HOOKS) && SB_TEST_HOOKS
typedef struct {
    DWORD tag;
    WORD len, res;
    WORD sub_off, sub_len, prn_off, prn_len;
    WCHAR buf[1];
} st_mp_t;
static int st_junction(const char *link_u8, const char *target_u8)
{
    wchar_t link[LA_P], tgt[LA_P], sub[LA_P + 8];
    BYTE raw[4096];
    st_mp_t *r = (st_mp_t *)raw;
    HANDLE h;
    DWORD ret = 0;
    size_t sl, pl;
    BOOL ok;
    if (!norm_full(link_u8, link, LA_P) || !norm_full(target_u8, tgt, LA_P)) {
        return 0;
    }
    if (!CreateDirectoryW(link, NULL)) {
        return 0;
    }
    h = CreateFileW(link, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        RemoveDirectoryW(link);
        return 0;
    }
    _snwprintf_s(sub, LA_P + 8, _TRUNCATE, L"\\??\\%s", tgt);
    sl = wcslen(sub) * sizeof(WCHAR);
    pl = wcslen(tgt) * sizeof(WCHAR);
    memset(raw, 0, sizeof raw);
    r->tag = IO_REPARSE_TAG_MOUNT_POINT;
    r->sub_off = 0;
    r->sub_len = (WORD)sl;
    r->prn_off = (WORD)(sl + sizeof(WCHAR));
    r->prn_len = (WORD)pl;
    memcpy(r->buf, sub, sl + sizeof(WCHAR));
    memcpy((BYTE *)r->buf + sl + sizeof(WCHAR), tgt, pl + sizeof(WCHAR));
    r->len = (WORD)(8 + sl + sizeof(WCHAR) + pl + sizeof(WCHAR));
    ok = DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, raw, (DWORD)r->len + 8, NULL, 0, &ret, NULL);
    CloseHandle(h);
    if (!ok) {
        RemoveDirectoryW(link);
    }
    return ok ? 1 : 0;
}
#else
static int st_junction(const char *link_u8, const char *target_u8)
{
    (void)link_u8;
    (void)target_u8;
    return 0; /* Release-Build: Junction-Teilfall uebersprungen (W513) */
}
#endif

/* W894 Nachtrag 1: dieselbe Junction fuer den Library-Selbsttest (Reparse-Point-Pruefung); Release ohne (W513) */
int la_test_junction(const char *link_u8, const char *target_u8)
{
    return st_junction(link_u8, target_u8);
}

static void st_rmtree(const char *u8)
{
    wchar_t w[LA_P];
    if (!norm_full(u8, w, LA_P)) {
        return;
    }
    if (GetFileAttributesW(w) & FILE_ATTRIBUTE_REPARSE_POINT) {
        RemoveDirectoryW(w);
        return;
    }
    del_contents(w, 0);
    RemoveDirectoryW(w);
}

void la_selftest(int *pass, int *fail)
{
    char tmp[LA_P], base[LA_P], p[LA_P], q[LA_P], why[300];
    char keep[16];
    unsigned long pid = GetCurrentProcessId();
    u8_GetTempPath(tmp, sizeof tmp);
    strip_sep(tmp);
    _snprintf_s(base, sizeof base, _TRUNCATE, "%s\\w272_alpha_" U8_AE "_%lu", tmp, pid);
    st_rmtree(base);
    lcfg_mkdir_p(base);
    strcpy_s(keep, sizeof keep, sb_lang_code());
    sb_lang_set("en");

    /* (e) VT-Liste aus synthetischen ENGDAT-Dateien (Feld 0xBC) */
    {
        la_vtlist_t l, f;
        launcher_settings_t s;
        int m, ok = 1;
        why[0] = '\0';
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\game\\Media\\EngData", base);
        lcfg_mkdir_p(p);
        st_engdat(p, 0, 240, 0);  /* Platzhalter, nie angeboten */
        st_engdat(p, 1, 268, 0);
        st_engdat(p, 4, 268, 1);
        st_engdat(p, 13, 240, 0); /* reduzierte Daten */
        st_engdat(p, 16, 268, 2);
        st_engdat(p, 22, 100, 2); /* zu kurz: Feld fehlt -> -1 */
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\game", base);
        if (!la_vt_scan_folder(q, &l) || l.n != 5 || l.src != LA_SRC_FOLDER) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Ordner: n=%d", l.n);
        } else if (l.m[0].present || l.m[12].present || l.m[2].present ||
                   l.m[1].gen != 0 || l.m[4].gen != 1 || l.m[16].gen != 2 || l.m[13].gen != 0 ||
                   l.m[13].size != 240 || l.m[1].size != 268 || l.m[22].gen != -1 ||
                   l.m[22].size != 100) {
            ok = 0;
            strcpy_s(why, sizeof why, "Ordner: Werte");
        }
        lcfg_defaults(&s);
        s.game_image[0] = '\0';
        s.xbe_path[0] = '\0';
        strcpy_s(s.media_root, sizeof s.media_root, q);
        la_vt_scan(&s, &l);
        if (ok && (l.src != LA_SRC_FOLDER || l.n != 5)) {
            ok = 0;
            strcpy_s(why, sizeof why, "la_vt_scan Ordner");
        }
        _snprintf_s(s.game_image, sizeof s.game_image, _TRUNCATE, "%s\\fehlt.iso", base);
        la_vt_scan(&s, &l);
        la_vt_fallback(&f);
        if (ok && (l.src != LA_SRC_FALLBACK || l.n != 21 || memcmp(&l, &f, sizeof l) != 0)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Abbild fehlt -> feste Tabelle");
        }
        /* feste Tabelle = gemessene EU-Werte */
        for (m = 1; m <= LA_VT_MAX && ok; m++) {
            static const int g0[] = { 1, 2, 3, 6, 8, 9, 10, 13 }, g1[] = { 4, 5, 7, 11, 14, 15, 17, 18, 19 },
                             g2[] = { 16, 20, 21, 22 };
            int want = -1, k;
            for (k = 0; k < 8; k++) { want = g0[k] == m ? 0 : want; }
            for (k = 0; k < 9; k++) { want = g1[k] == m ? 1 : want; }
            for (k = 0; k < 4; k++) { want = g2[k] == m ? 2 : want; }
            if (f.m[m].gen != want || f.m[m].present != (want >= 0) ||
                (f.m[m].present && f.m[m].size != ((m == 13 || m == 18) ? 240u : 268u))) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "Tabelle Modell %d", m);
            }
        }
        if (ok && (strcmp(la_vt_name(16), "Quasar") != 0 || strcmp(la_vt_name(12), "Prominence M2") != 0 ||
                   la_vt_name(0)[0] || la_vt_name(23)[0])) {
            ok = 0;
            strcpy_s(why, sizeof why, "Namen");
        }
        if (ok) {
            LT_OK("W272 alpha VT list (synthetic ENGDAT, gen field 0xBC, size, model 0/12, fallback table)");
        } else {
            LT_FAIL("W272 alpha VT list", "%s", why);
        }
    }

    /* (d) ungueltige Kombination -> Meldung + Vorschlag, kein Start */
    {
        la_vtlist_t l, syn;
        la_check_t r;
        la_sel_t s;
        char t[2000];
        int ok = 1;
        why[0] = '\0';
        la_vt_fallback(&l);
        s.mission = 5; s.vt = 16; s.diff = -1; s.skip_intro = 1;
        if (la_check(&s, &l, &r) != 0) {
            ok = 0;
            strcpy_s(why, sizeof why, "gueltig abgelehnt");
        }
        s.vt = 12;
        if (ok && (la_check(&s, &l, &r) != 1 || strcmp(r.key, "gui.alpha_err_vt") != 0 ||
                   r.suggest.vt != 11 || r.alt_vt != 13 || r.suggest.mission != 5)) {
            ok = 0;
            strcpy_s(why, sizeof why, "VT 12");
        }
        la_check_text(&s, &r, t, sizeof t);
        if (ok && (!strstr(t, "12 (Prominence M2)") || !strstr(t, "11 Prominence M1 or 13 Prominence M1-WA"))) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Text VT 12: %.120s", t);
        }
        s.vt = 16; s.mission = 24;
        if (ok && (la_check(&s, &l, &r) != 1 || strcmp(r.key, "gui.alpha_err_mission") != 0 ||
                   r.suggest.mission != 23)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Mission 24");
        }
        s.mission = 5; s.diff = 7;
        if (ok && (la_check(&s, &l, &r) != 1 || strcmp(r.key, "gui.alpha_err_diff") != 0 ||
                   r.suggest.diff != 5)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Schwierigkeit 7");
        }
        s.mission = 24; s.vt = 12; s.diff = 7; s.skip_intro = 0;
        if (ok && (la_check(&s, &l, &r) != 1 || strcmp(r.key, "gui.alpha_err_mission") != 0 ||
                   r.suggest.mission != 23 || r.suggest.vt != 11 || r.suggest.diff != 5)) {
            ok = 0;
            strcpy_s(why, sizeof why, "alle drei");
        }
        la_check_text(&s, &r, t, sizeof t);
        if (ok && (!strstr(t, "Mission 24") || !strstr(t, "VT model 12") || !strstr(t, "Difficulty 7") ||
                   !strstr(t, "Mission 23, VT 11 Prominence M1 or 13 Prominence M1-WA, difficulty 5 Armageddon"))) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Text alle: %.160s", t);
        }
        la_suggest_cli(&r, t, sizeof t);
        if (ok && strcmp(t, "--alpha-mission 23 --alpha-vt 11 --alpha-diff 5") != 0) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "CLI-Vorschlag '%s'", t);
        }
        /* Randfaelle */
        s.mission = -1; s.vt = 0; s.diff = -2;
        if (ok && (la_check(&s, &l, &r) != 1 || r.suggest.mission != 0 || r.suggest.vt != 1 ||
                   r.suggest.diff != -1 || r.bad_vt != 2)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Rand -1/0/-2");
        }
        s.mission = 0; s.vt = 23; s.diff = 5;
        if (ok && (la_check(&s, &l, &r) != 1 || strcmp(r.key, "gui.alpha_err_vtrange") != 0 ||
                   r.suggest.vt != 22)) {
            ok = 0;
            strcpy_s(why, sizeof why, "VT 23");
        }
        s.vt = -1;
        if (ok && la_check(&s, &l, &r) != 0) {
            ok = 0;
            strcpy_s(why, sizeof why, "Training + Vorgabe");
        }
        /* Vorschlag folgt den echten Spieldaten (nur 1, 4, 13, 16) */
        memset(&syn, 0, sizeof syn);
        syn.m[1].present = syn.m[4].present = syn.m[13].present = syn.m[16].present = 1;
        s.mission = 3; s.vt = 12; s.diff = 2;
        if (ok && (la_check(&s, &syn, &r) != 1 || r.suggest.vt != 4 || r.alt_vt != 13)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Vorschlag aus Spieldaten");
        }
        /* CLI: ungueltig -> Exit 3, Kette unveraendert (kein Start) */
        if (ok) {
            launcher_settings_t ls;
            char set[400] = "vr_enable=0";
            lcfg_defaults(&ls);
            _snprintf_s(ls.game_image, sizeof ls.game_image, _TRUNCATE, "%s\\fehlt.iso", base);
            s.mission = 24; s.vt = 12; s.diff = 7;
            if (la_cli_apply(base, &ls, &s, 0, set, sizeof set) != 3 || strcmp(set, "vr_enable=0") != 0) {
                ok = 0;
                strcpy_s(why, sizeof why, "CLI startet trotz Fehler");
            }
        }
        if (ok) {
            LT_OK("W272 alpha invalid combination (VT 12, mission 24, difficulty 7 -> message + suggestion, no start)");
        } else {
            LT_FAIL("W272 alpha invalid combination", "%s", why);
        }
    }

    /* (b) Teststart-Argumente (genaue Kette, US-Fall mit hdd_root_us davor) */
    {
        la_sel_t s = { 5, 16, -1, 1 };
        lcfg_gameinfo_t gi;
        char x[1600], set[2000];
        const char *last;
        int ok = 1;
        why[0] = '\0';
        if (la_extra_args(&s, "C:\\Data\\alpha_test\\HDD", "C:\\Data\\alpha_test\\HDD_US", x, sizeof x) != 0 ||
            strcmp(x, "mission_autostart=5;mission_vt=16;mission_difficulty=-1;mission_skip_intro=1;"
                      "hdd_root=C:\\Data\\alpha_test\\HDD;hdd_root_us=C:\\Data\\alpha_test\\HDD_US") != 0) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "EU '%.150s'", x);
        }
        /* US: Startweg wie do_start_ex (Bildschirm + Fassung + Zusatz dahinter) */
        memset(&gi, 0, sizeof gi);
        gi.edition = LCFG_ED_US;
        gi.startable = 1;
        gi.needs_allow = 1;
        app_vr_set_args(0, "", set, sizeof set);
        if (ok && lcfg_edition_set_args(&gi, "C:\\Data\\hdd\\us", set, sizeof set) != 0) {
            ok = 0;
            strcpy_s(why, sizeof why, "Fassung");
        }
        strcat_s(set, sizeof set, ";");
        strcat_s(set, sizeof set, x);
        last = strstr(set, "hdd_root_us=");
        while (last && strstr(last + 1, "hdd_root_us=")) {
            last = strstr(last + 1, "hdd_root_us=");
        }
        if (ok && (strcmp(set, "vr_enable=0;allow_ntsc_u=1;hdd_root_us=C:\\Data\\hdd\\us;"
                               "mission_autostart=5;mission_vt=16;mission_difficulty=-1;mission_skip_intro=1;"
                               "hdd_root=C:\\Data\\alpha_test\\HDD;hdd_root_us=C:\\Data\\alpha_test\\HDD_US") != 0 ||
                   !last || strcmp(last, "hdd_root_us=C:\\Data\\alpha_test\\HDD_US") != 0)) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "US '%.200s'", set);
        }
        s.mission = 0; s.vt = -1; s.diff = 3; s.skip_intro = 0;
        if (ok && (la_extra_args(&s, "C:\\a;b\\alpha_test\\HDD", "C:\\a;b\\alpha_test\\HDD_US", x, sizeof x) != 0 ||
                   strcmp(x, "mission_autostart=0;mission_vt=-1;mission_difficulty=3;mission_skip_intro=0;"
                             "hdd_root=C:\\a\\;b\\alpha_test\\HDD;hdd_root_us=C:\\a\\;b\\alpha_test\\HDD_US") != 0)) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "';' maskiert '%.150s'", x);
        }
        if (ok && la_extra_args(&s, "C:\\a\"b\\HDD", "C:\\x\\HDD_US", x, sizeof x) != 1) {
            ok = 0;
            strcpy_s(why, sizeof why, "'\"' nicht abgelehnt");
        }
        if (ok && u8_acp_is_utf8()) {
            /* W455 UNICODE-PATHS: Launcher und Client laufen mit UTF-8-Codepage -> Japanisch geht 1:1 durch. */
            if (la_extra_args(&s, "C:\\\xE6\x97\xA5\\HDD", "C:\\x\\HDD_US", x, sizeof x) != 0 ||
                !strstr(x, "hdd_root=C:\\\xE6\x97\xA5\\HDD;")) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "UTF-8-Pfad nicht durchgereicht '%.150s'", x);
            }
        } else if (ok && la_extra_args(&s, "C:\\\xE6\x97\xA5\\HDD", "C:\\x\\HDD_US", x, sizeof x) != 1) {
            ok = 0;
            strcpy_s(why, sizeof why, "Zeichen ausserhalb der ANSI-Codepage nicht abgelehnt");
        }
        /* CLI-Trockenlauf: Kette hinter vorhandener Kette, nichts angelegt */
        if (ok) {
            launcher_settings_t ls;
            char data[LA_P], root[LA_P], hd[LA_P];
            char c[2400] = "vr_enable=0;allow_ntsc_u=1;hdd_root_us=C:\\Data\\hdd\\us";
            int existed;
            la_sel_t cs = { 5, 16, -1, 0 };
            lcfg_defaults(&ls);
            _snprintf_s(ls.game_image, sizeof ls.game_image, _TRUNCATE, "%s\\fehlt.iso", base);
            _snprintf_s(hd, sizeof hd, _TRUNCATE, "%s\\realhdd", base);
            strcpy_s(ls.hdd_root, sizeof ls.hdd_root, hd);
            la_data_root(base, data, sizeof data);
            la_test_dirs(data, root, NULL, NULL, sizeof root);
            existed = st_exists(root);
            static const char pre[] = "vr_enable=0;allow_ntsc_u=1;hdd_root_us=C:\\Data\\hdd\\us;mission_autostart=5;"
                                      "mission_vt=16;mission_difficulty=-1;mission_skip_intro=0;hdd_root=";
            static const char suf[] = "\\alpha_test\\HDD_US";
            if (la_cli_apply(base, &ls, &cs, 1, c, sizeof c) != 0 || strncmp(c, pre, sizeof pre - 1) != 0 ||
                strlen(c) < sizeof suf || strcmp(c + strlen(c) - (sizeof suf - 1), suf) != 0 ||
                (!existed && st_exists(root))) {
                ok = 0;
                _snprintf_s(why, sizeof why, _TRUNCATE, "CLI dry '%.160s'", c);
            }
        }
        if (ok) {
            LT_OK("W272 alpha start args (exact set chain, US after edition hdd_root_us, ';' masked, '\"'/non-ANSI rejected, CLI dry-run)");
        } else {
            LT_FAIL("W272 alpha start args", "%s", why);
        }
    }

    /* (c) Testordner isoliert: echter HDD-Ordner unberuehrt (Hash), Testordner
     * frisch, Verknuepfungen nicht verfolgt, Schutz gleich/innen/enthaelt */
    {
        char real[LA_P], rus[LA_P], rf[LA_P], rf2[LA_P], data[LA_P], root[LA_P], eu[LA_P], us[LA_P];
        char h1[65], h2[65], h1b[65], h2b[65];
        const char *reals[2];
        const char *ek = NULL;
        int ok = 1, junc = 0, rc;
        why[0] = '\0';
        _snprintf_s(real, sizeof real, _TRUNCATE, "%s\\real\\HDD", base);
        _snprintf_s(rus, sizeof rus, _TRUNCATE, "%s\\real\\HDD\\us", base);
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\TDATA\\43430002", real);
        lcfg_mkdir_p(p);
        lcfg_mkdir_p(rus);
        _snprintf_s(rf, sizeof rf, _TRUNCATE, "%s\\user00.sav", p);
        st_wstr(rf, "ECHTER SPIELSTAND 1234567890");
        _snprintf_s(rf2, sizeof rf2, _TRUNCATE, "%s\\user00.sav", rus);
        st_wstr(rf2, "ECHTER US-SPIELSTAND");
        st_hash(rf, h1);
        st_hash(rf2, h2);
        reals[0] = real;
        reals[1] = rus;
        _snprintf_s(data, sizeof data, _TRUNCATE, "%s\\daten", base);
        la_test_dirs(data, root, eu, us, sizeof root);
        /* alter Testordner: Dateien, Unterordner, schreibgeschuetzt, Verknuepfung */
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\TDATA\\43430002", eu);
        lcfg_mkdir_p(p);
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\alt.sav", p);
        st_wstr(q, "alt");
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\alt.txt", root);
        st_wstr(q, "alt");
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\nurlesen.txt", root);
        st_wstr(q, "ro");
        {
            wchar_t wq[LA_P];
            u8_to_w(q, wq, LA_P);
            SetFileAttributesW(wq, FILE_ATTRIBUTE_READONLY);
        }
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\link_zum_echten_hdd", root);
        junc = st_junction(q, real);
        /* Trockenlauf aendert nichts */
        rc = la_prepare(root, reals, 2, 1, &ek);
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\alt.txt", root);
        if (rc != 0 || !st_exists(q)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Trockenlauf");
        }
        rc = la_prepare(root, reals, 2, 0, &ek);
        if (ok && (rc != 0 || st_exists(q) || !st_dir_empty(eu) || !st_dir_empty(us))) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "frisch: rc=%d %s", rc, ek ? ek : "");
        }
        _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\link_zum_echten_hdd", root);
        if (ok && st_exists(q)) {
            ok = 0;
            strcpy_s(why, sizeof why, "Verknuepfung nicht entfernt");
        }
        st_hash(rf, h1b);
        st_hash(rf2, h2b);
        if (ok && (!h1[0] || strcmp(h1, h1b) != 0 || strcmp(h2, h2b) != 0)) {
            ok = 0;
            strcpy_s(why, sizeof why, "echter Spielstand veraendert");
        }
        /* Schutz: gleich, innen, enthaelt (auch andere Schreibweise) */
        if (ok) {
            char t1[LA_P], t2[LA_P], t3[LA_P], t4[LA_P];
            const char *e1 = NULL, *e2 = NULL, *e3 = NULL, *e4 = NULL;
            _snprintf_s(t1, sizeof t1, _TRUNCATE, "%s\\REAL/hdd/", base);
            _snprintf_s(t2, sizeof t2, _TRUNCATE, "%s\\alpha_test", real);
            _snprintf_s(t3, sizeof t3, _TRUNCATE, "%s\\real", base);
            _snprintf_s(t4, sizeof t4, _TRUNCATE, "%s\\daten\\alpha_test", base);
            if (la_prepare(t1, reals, 2, 0, &e1) != 1 || la_prepare(t2, reals, 2, 0, &e2) != 1 ||
                la_prepare(t3, reals, 2, 0, &e3) != 1 || !e1 || strcmp(e1, "gui.alpha_err_guard") != 0 ||
                !e2 || strcmp(e2, "gui.alpha_err_guard") != 0 || !e3 || strcmp(e3, "gui.alpha_err_guard") != 0 ||
                st_exists(t2)) {
                ok = 0;
                strcpy_s(why, sizeof why, "Schutz gleich/innen/enthaelt");
            }
            if (ok && (la_path_rel(t1, real) != 1 || la_path_rel(t2, real) != 2 || la_path_rel(t3, real) != 3 ||
                       la_path_rel(t4, real) != 0)) {
                ok = 0;
                strcpy_s(why, sizeof why, "la_path_rel");
            }
            /* Testordner selbst ist eine Verknuepfung ins echte HDD -> Schutz greift ueber
             * den echten Zielpfad, nichts geloescht */
            _snprintf_s(t4, sizeof t4, _TRUNCATE, "%s\\daten2\\alpha_test", base);
            _snprintf_s(q, sizeof q, _TRUNCATE, "%s\\daten2", base);
            lcfg_mkdir_p(q);
            if (ok && st_junction(t4, real)) {
                if (la_prepare(t4, reals, 2, 0, &e4) != 1 || !e4 || strcmp(e4, "gui.alpha_err_guard") != 0) {
                    ok = 0;
                    strcpy_s(why, sizeof why, "Testordner als Verknuepfung ins HDD");
                }
                st_rmtree(t4);
            }
            st_hash(rf, h1b);
            st_hash(rf2, h2b);
            if (ok && (strcmp(h1, h1b) != 0 || strcmp(h2, h2b) != 0)) {
                ok = 0;
                strcpy_s(why, sizeof why, "echter Spielstand nach Schutzfaellen veraendert");
            }
        }
        printf("     (W272 c: Verknuepfung im Testordner %s)\n", junc ? "angelegt + nur entfernt" : "nicht anlegbar (uebersprungen)");
        if (ok) {
            LT_OK("W272 alpha test folder isolated (real HDD hash unchanged, folder fresh, links not followed, guard equal/inside/contains)");
        } else {
            LT_FAIL("W272 alpha test folder", "%s", why);
        }
    }

    /* la_cfg_set (Sprache, launcher_gui_settings.c): erste Zeile ersetzen, Dubletten entfernen, sonst anhaengen */
    {
        char uc[LA_P], buf[600];
        FILE *f = NULL;
        size_t n = 0;
        int ok = 1;
        why[0] = '\0';
        _snprintf_s(uc, sizeof uc, _TRUNCATE, "%s\\user.cfg", base);
        st_wstr(uc, "[display]\nwidth=800\n[render]\ninterp_zcons = 0\ninterp_zcons=2\n");
        if (la_cfg_set(uc, "interp_zcons", "1") != 0 || la_cfg_set(uc, "interp_hlerp", "0") != 0) {
            ok = 0;
            strcpy_s(why, sizeof why, "schreiben");
        }
        if (ok && u8_fopen_s(&f, uc, "r") == 0 && f) {
            n = fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
        }
        buf[n] = '\0';
        if (ok && strcmp(buf, "[display]\nwidth=800\n[render]\ninterp_zcons=1\n[render]\ninterp_hlerp=0\n") != 0) {
            ok = 0;
            _snprintf_s(why, sizeof why, _TRUNCATE, "Datei '%.100s'", buf);
        }
        if (ok) {
            LT_OK("W272 cfg set (replace first line, drop duplicates, append under [render])");
        } else {
            LT_FAIL("W272 cfg set", "%s", why);
        }
    }
    sb_lang_set(keep);
    st_rmtree(base);
}
