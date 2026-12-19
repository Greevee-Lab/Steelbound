/* launcher_update_test.inc - Selbsttest Update-Pruefung (lupd_selftest).
 * W939 V9: mechanisch aus launcher_update.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_update.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

#define printf cli_printf
/* ------------------------------------------------------------------ */
/* Selbsttest (ohne Netz)                                              */
/* ------------------------------------------------------------------ */
void lupd_selftest(int *pass, int *fail)
{
    char why[256] = "";
    int i, c;
    /* a) Versionsvergleich */
    static const struct { const char *a, *b; int want; } kCmp[] = {
        { "0.1.0-alpha.10", "0.1.0-alpha.9", 1 },
        { "0.1.0-alpha.9", "0.1.0-alpha.10", -1 },
        { "0.1.0-alpha.7", "0.1.0-alpha.7", 0 },
        { "v0.1.0-alpha.7", "0.1.0-alpha.7", 0 },
        { "0.1.0-alpha.6", "0.1.0-alpha.7", -1 },
        { "0.1.0-beta.1", "0.1.0-alpha.12", 1 },
        { "0.1.0", "0.1.0-beta.3", 1 },
        { "0.1.0-rc.1", "0.1.0", -1 },
        { "0.2.0-alpha.1", "0.1.9", 1 },
        { "0.1.10", "0.1.9", 1 },
        { "1.0.0", "0.99.99", 1 },
        { "0.1.0-alpha", "0.1.0-alpha.1", -1 },
        { "0.1.0-alpha.1", "0.1.0-alpha.beta", -1 },
        { "0.1.0+build.5", "0.1.0", 0 },
        { "0.1.0-alpha.010", "0.1.0-alpha.9", 1 },
        /* W301 BETA-VERSION: Kette alpha.9 < 0.2.0 < 0.2.1 < 0.3.0 < 1.0.0 */
        { "0.1.0-alpha.9", "0.2.0", -1 },
        { "0.2.0", "0.1.0-alpha.9", 1 },
        { "0.2.0", "0.2.1", -1 },
        { "0.2.1", "0.3.0", -1 },
        { "0.3.0", "1.0.0", -1 },
        { "v0.2.0", "0.2.0", 0 },
        { "0.2.0-rc.1", "0.2.0", -1 },
        { "0.2.10", "0.2.9", 1 },
        /* W389 RELEASE-030: 0.2.2 (letzte Beta ohne LoC) meldet 0.3.0 als neuer, 0.3.0 nicht mehr */
        { "0.2.2", "0.3.0", -1 },
        { "0.3.0", "0.2.2", 1 },
        { "v0.3.0", "0.3.0", 0 },
    };
    static const char *const kBadVer[] = {
        "", "dev", "0.1", "0.1.0.1", "0.1.0-", "0.1.0-alpha..1", "0.1.0 alpha",
        "x0.1.0", "0.1.0-al?ha", "1234567890.0.0",
    };
    for (i = 0; i < (int)(sizeof kCmp / sizeof kCmp[0]) && !why[0]; i++) {
        if (!lupd_ver_cmp(kCmp[i].a, kCmp[i].b, &c) || c != kCmp[i].want) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "%s vs %s", kCmp[i].a, kCmp[i].b);
        }
    }
    for (i = 0; i < (int)(sizeof kBadVer / sizeof kBadVer[0]) && !why[0]; i++) {
        if (lupd_ver_cmp(kBadVer[i], "0.1.0", &c)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "ungueltig gelesen: '%s'", kBadVer[i]);
        }
    }
    if (!why[0]) {
        printf("PASS W250 update: Versionsvergleich (alpha.10 > alpha.9, gleich, aelter, beta > alpha, Release > Prerelease, ungueltige Formen; W301: 0.1.0-alpha.9 < 0.2.0 < 0.2.1 < 0.3.0 < 1.0.0)\n");
        (*pass)++;
    } else {
        printf("FAIL W250 update Versionsvergleich: %s\n", why);
        (*fail)++;
    }

    /* b) JSON-Auswahl: Entwurf ignorieren, Prerelease zaehlt, nur 1. Ebene */
    why[0] = '\0';
    {
        static const char kJs[] =
            "[\n"
            " {\"url\":\"https://api.github.com/x\",\"html_url\":\"https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.1.0-alpha.11\","
            "  \"tag_name\":\"v0.1.0-alpha.11\",\"draft\":true,\"prerelease\":true,"
            "  \"author\":{\"login\":\"x\",\"html_url\":\"https://github.com/x\"},\"assets\":[]},\n"
            " {\"author\":{\"html_url\":\"https://github.com/someone\",\"tag_name\":\"v9.9.9\"},"
            "  \"assets\":[{\"browser_download_url\":\"https://example.invalid/x.zip\",\"tag_name\":\"9.0.0\"}],"
            "  \"tag_name\":\"v0.1.0-alpha.10\",\"html_url\":\"https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.1.0-alpha.10\","
            "  \"draft\":false,\"prerelease\":true,\"body\":\"Fixes \\\"x\\\" \\u00e4 [1] {2}\",\"id\":123,\"x\":null},\n"
            " {\"tag_name\":\"v0.1.0-alpha.9\",\"html_url\":\"https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.1.0-alpha.9\","
            "  \"draft\":false,\"prerelease\":false},\n"
            " {\"tag_name\":\"nightly\",\"draft\":false}\n"
            "]";
        static const char kOnlyDraft[] =
            "[{\"tag_name\":\"v0.2.0\",\"draft\":true,\"html_url\":\"https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.2.0\"}]";
        static const char *const kBadJs[] = { "", "{}", "[{\"tag_name\":\"v1.0.0\"", "[1,2]",
                                              "[{\"tag_name\":v1}]", "<html>rate limit</html>" };
        lupd_rel_t r;
        lupd_res_t res;
        int n = lupd_pick(kJs, sizeof kJs - 1, &r);
        if (n != 2 || strcmp(r.tag, "v0.1.0-alpha.10") != 0 || !r.prerelease ||
            strcmp(r.url, "https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.1.0-alpha.10") != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Auswahl n=%d tag=%s", n, r.tag);
        }
        if (!why[0] && lupd_pick(kOnlyDraft, sizeof kOnlyDraft - 1, &r) != 0) {
            strcpy_s(why, sizeof why, "nur Entwurf -> gezaehlt");
        }
        if (!why[0] && lupd_pick("[]", 2, &r) != 0) {
            strcpy_s(why, sizeof why, "leere Liste");
        }
        for (i = 0; i < (int)(sizeof kBadJs / sizeof kBadJs[0]) && !why[0]; i++) {
            if (lupd_pick(kBadJs[i], strlen(kBadJs[i]), &r) != -1) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "kaputtes JSON akzeptiert: %s", kBadJs[i]);
            }
        }
        /* Bewertung gegen die eigene Version */
        if (!why[0]) {
            memset(&res, 0, sizeof res);
            lupd_eval("0.1.0-alpha.9", kJs, sizeof kJs - 1, &res);
            if (res.result != LUPD_R_NEWER) strcpy_s(why, sizeof why, "alpha.9 -> nicht NEWER");
        }
        if (!why[0]) {
            memset(&res, 0, sizeof res);
            lupd_eval("0.1.0-alpha.10", kJs, sizeof kJs - 1, &res);
            if (res.result != LUPD_R_CURRENT) strcpy_s(why, sizeof why, "alpha.10 -> nicht CURRENT");
        }
        if (!why[0]) {
            memset(&res, 0, sizeof res);
            lupd_eval("0.1.0-alpha.12", kJs, sizeof kJs - 1, &res);
            if (res.result != LUPD_R_CURRENT) strcpy_s(why, sizeof why, "neuer als Releases -> nicht CURRENT");
        }
        if (!why[0]) {
            memset(&res, 0, sizeof res);
            lupd_eval("0.1.0-alpha.9", kOnlyDraft, sizeof kOnlyDraft - 1, &res);
            if (res.result != LUPD_R_BAD) strcpy_s(why, sizeof why, "nur Entwurf -> nicht BAD");
        }
        if (!why[0]) {
            lupd_fetch("", &res); /* ohne Release-Version: kein Netz */
            if (res.result != LUPD_R_NOVER) strcpy_s(why, sizeof why, "ohne Version -> nicht NOVER");
        }
    }
    if (!why[0]) {
        printf("PASS W250 update: JSON-Auswahl (Entwurf ignoriert, Prerelease zaehlt, verschachtelte Schluessel ignoriert, kaputtes JSON abgelehnt, NEWER/CURRENT, ohne Version kein Abruf)\n");
        (*pass)++;
    } else {
        printf("FAIL W250 update JSON-Auswahl: %s\n", why);
        (*fail)++;
    }

    /* b2) W301 BETA-VERSION: normale Releases (prerelease=false) und alte
     * Alpha-Prereleases gemischt - die hoechste Version gewinnt, egal in
     * welcher Reihenfolge GitHub sie liefert und ob sie Prerelease ist. */
    why[0] = '\0';
    {
        static const char kMix[] =
            "[{\"tag_name\":\"v0.2.0\",\"html_url\":\"https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.2.0\","
            "\"draft\":false,\"prerelease\":false},"
            "{\"tag_name\":\"v0.3.0\",\"html_url\":\"https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.3.0\","
            "\"draft\":true,\"prerelease\":false},"
            "{\"tag_name\":\"v0.2.1\",\"html_url\":\"https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.2.1\","
            "\"draft\":false,\"prerelease\":false},"
            "{\"tag_name\":\"v0.1.0-alpha.10\",\"html_url\":\"https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.1.0-alpha.10\","
            "\"draft\":false,\"prerelease\":true},"
            "{\"tag_name\":\"v0.1.0-alpha.9\",\"html_url\":\"https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.1.0-alpha.9\","
            "\"draft\":false,\"prerelease\":true}]";
        static const char kPreNewer[] =
            "[{\"tag_name\":\"v0.2.0\",\"html_url\":\"https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.2.0\","
            "\"draft\":false,\"prerelease\":false},"
            "{\"tag_name\":\"v0.3.0-rc.1\",\"html_url\":\"https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.3.0-rc.1\","
            "\"draft\":false,\"prerelease\":true}]";
        static const struct { const char *v, *stage, *label; } kStage[] = {
            { "0.2.0", "BETA", "Steelbound 0.2.0 \xC2\xB7 BETA" },
            { "0.3.4", "BETA", "Steelbound 0.3.4 \xC2\xB7 BETA" },
            { "0.1.0-alpha.9", "ALPHA", "Steelbound 0.1.0-alpha.9 \xC2\xB7 ALPHA" },
            { "0.2.0-rc.1", "RC", "Steelbound 0.2.0-rc.1 \xC2\xB7 RC" },
            { "1.0.0", "", "Steelbound 1.0.0" },
            { "1.2.0-beta.1", "BETA", "Steelbound 1.2.0-beta.1 \xC2\xB7 BETA" },
            { "0.2.0+build-7", "BETA", "Steelbound 0.2.0+build-7 \xC2\xB7 BETA" },
            { "", "", "Steelbound dev" },
        };
        lupd_rel_t r;
        lupd_res_t res;
        char lb[96];
        int n = lupd_pick(kMix, sizeof kMix - 1, &r);
        if (n != 4 || strcmp(r.tag, "v0.2.1") != 0 || r.prerelease ||
            strcmp(r.url, "https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.2.1") != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "gemischt: n=%d tag=%s", n, r.tag);
        }
        if (!why[0]) {
            memset(&res, 0, sizeof res);
            lupd_eval("0.1.0-alpha.9", kMix, sizeof kMix - 1, &res);
            if (res.result != LUPD_R_NEWER || strcmp(res.rel.tag, "v0.2.1") != 0)
                strcpy_s(why, sizeof why, "alpha.9 -> nicht NEWER 0.2.1");
        }
        if (!why[0]) {
            memset(&res, 0, sizeof res);
            lupd_eval("0.2.0", kMix, sizeof kMix - 1, &res);
            if (res.result != LUPD_R_NEWER) strcpy_s(why, sizeof why, "0.2.0 -> nicht NEWER");
        }
        if (!why[0]) {
            memset(&res, 0, sizeof res);
            lupd_eval("0.2.1", kMix, sizeof kMix - 1, &res);
            if (res.result != LUPD_R_CURRENT) strcpy_s(why, sizeof why, "0.2.1 -> nicht CURRENT (Entwurf 0.3.0 gezaehlt?)");
        }
        if (!why[0]) {
            memset(&res, 0, sizeof res);
            lupd_eval("0.2.0", kPreNewer, sizeof kPreNewer - 1, &res);
            if (res.result != LUPD_R_NEWER || strcmp(res.rel.tag, "v0.3.0-rc.1") != 0 || !res.rel.prerelease)
                strcpy_s(why, sizeof why, "0.2.0 vs 0.3.0-rc.1 -> nicht NEWER");
        }
        if (!why[0]) {
            memset(&res, 0, sizeof res);
            lupd_eval("1.0.0", kPreNewer, sizeof kPreNewer - 1, &res);
            if (res.result != LUPD_R_CURRENT) strcpy_s(why, sizeof why, "1.0.0 -> nicht CURRENT");
        }
        for (i = 0; i < (int)(sizeof kStage / sizeof kStage[0]) && !why[0]; i++) {
            sb_version_label(lb, sizeof lb, kStage[i].v);
            if (strcmp(sb_release_stage(kStage[i].v), kStage[i].stage) != 0 || strcmp(lb, kStage[i].label) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Phase/Text '%s' -> '%s' / '%s'", kStage[i].v,
                            sb_release_stage(kStage[i].v), lb);
            }
        }
    }
    if (!why[0]) {
        printf("PASS W301 update: Beta-Versionen (normale Releases + alte Alpha-Prereleases gemischt -> hoechste, Entwurf nie, rc als Prerelease; Phase/Wasserzeichen-Text 0.2.0 = BETA, alpha = ALPHA, 1.0.0 ohne, dev)\n");
        (*pass)++;
    } else {
        printf("FAIL W301 update Beta-Versionen: %s\n", why);
        (*fail)++;
    }

    /* c) URL-Pruefung: fremde URL -> nichts oeffnen */
    why[0] = '\0';
    {
        static const char *const kOk[] = {
            "https://github.com/Greevee-Lab/Steelbound/releases/tag/v0.1.0-alpha.8",
            "https://github.com/Greevee-Lab/Steelbound/releases/tag/0.1.0-alpha.10",
        };
        static const char *const kNo[] = {
            "https://github.com/someone/Steelbound/releases/tag/v1",
            "https://github.com/Greevee-Lab/Steelbound/releases/",
            "http://github.com/Greevee-Lab/Steelbound/releases/tag/v1",
            "https://github.com.evil.example/Greevee-Lab/Steelbound/releases/tag/v1",
            "https://github.com/Greevee-Lab/Steelbound/releases/../../evil",
            "https://github.com/Greevee-Lab/Steelbound/releases/tag/v1?x=1",
            "https://github.com/Greevee-Lab/Steelbound/releases/tag/v1 \"&calc",
            "https://github.com/Greevee-Lab/Steelbound/releases/tag/v1@evil.example",
            "https://github.com/Greevee-Lab/Steelbound/releases/tag/v1#x",
            "https://github.com/greevee-lab/steelbound/releases/tag/v1",
            "file:///C:/Windows/system32/calc.exe",
            "",
        };
        for (i = 0; i < (int)(sizeof kOk / sizeof kOk[0]) && !why[0]; i++) {
            if (!lupd_url_ok(kOk[i])) _snprintf_s(why, sizeof why, _TRUNCATE, "abgelehnt: %s", kOk[i]);
        }
        for (i = 0; i < (int)(sizeof kNo / sizeof kNo[0]) && !why[0]; i++) {
            if (lupd_url_ok(kNo[i])) _snprintf_s(why, sizeof why, _TRUNCATE, "akzeptiert: %s", kNo[i]);
        }
        if (!why[0] && lupd_url_ok(NULL)) strcpy_s(why, sizeof why, "NULL akzeptiert");
    }
    if (!why[0]) {
        printf("PASS W250 update: URL-Pruefung (nur %s..., fremde/verbogene URLs -> nichts oeffnen)\n", LUPD_PAGE_PREFIX);
        (*pass)++;
    } else {
        printf("FAIL W250 update URL-Pruefung: %s\n", why);
        (*fail)++;
    }

    /* d) Erstabfrage-Zustand (unbeantwortet / ja / nein) in user.cfg */
    why[0] = '\0';
    {
        char p[1024], buf[2048];
        FILE *f = NULL;
        size_t n = 0;
        u8_GetTempPath(p, sizeof p);
        strcat_s(p, sizeof p, "w250_update_cfg_test.cfg");
        u8_DeleteFile(p);
        if (lupd_cfg_get(p) != -1) strcpy_s(why, sizeof why, "fehlende Datei != -1");
        if (!why[0] && (!lupd_should_ask("0.1.0-alpha.7", -1) || lupd_should_ask("0.1.0-alpha.7", 0) ||
                        lupd_should_ask("0.1.0-alpha.7", 1) || lupd_should_ask("", -1)))
            strcpy_s(why, sizeof why, "should_ask");
        if (!why[0] && (lupd_auto_check("0.1.0-alpha.7", -1) || lupd_auto_check("0.1.0-alpha.7", 0) ||
                        !lupd_auto_check("0.1.0-alpha.7", 1) || lupd_auto_check("", 1)))
            strcpy_s(why, sizeof why, "auto_check");
        if (!why[0] && u8_fopen_s(&f, p, "w") == 0 && f) {
            fputs("[display]\nwidth=1280\n# Kommentar\n", f);
            fclose(f);
        }
        if (!why[0] && lupd_cfg_get(p) != -1) strcpy_s(why, sizeof why, "ohne Schluessel != -1");
        if (!why[0] && (lupd_cfg_set(p, 1) != 0 || lupd_cfg_get(p) != 1)) strcpy_s(why, sizeof why, "ja");
        if (!why[0] && (lupd_cfg_set(p, 0) != 0 || lupd_cfg_get(p) != 0)) strcpy_s(why, sizeof why, "nein");
        if (!why[0] && u8_fopen_s(&f, p, "r") == 0 && f) {
            n = fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
        }
        buf[n] = '\0';
        if (!why[0] && (!strstr(buf, "width=1280\n") || !strstr(buf, "# Kommentar\n") ||
                        strstr(buf, "update_check=1") || !strstr(buf, "update_check=0\n") ||
                        strstr(strstr(buf, "update_check=") + 1, "update_check=")))
            _snprintf_s(why, sizeof why, _TRUNCATE, "Inhalt: %s", buf);
        u8_DeleteFile(p);
        if (!why[0] && (lupd_cfg_set(p, 0) != 0 || lupd_cfg_get(p) != 0))
            strcpy_s(why, sizeof why, "neue Datei");
        u8_DeleteFile(p);
    }
    if (!why[0]) {
        printf("PASS W250 update: Erstabfrage-Zustand (unbeantwortet = fragen, ja = Pruefung beim Start, nein = still; user.cfg fremde Zeilen bleiben)\n");
        (*pass)++;
    } else {
        printf("FAIL W250 update Erstabfrage-Zustand: %s\n", why);
        (*fail)++;
    }
}
