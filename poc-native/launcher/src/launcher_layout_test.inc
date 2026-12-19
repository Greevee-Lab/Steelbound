/* launcher_layout_test.inc - Selbsttest Layout (llay_selftest).
 * W939 V9: mechanisch aus launcher_layout.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_layout.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* --- Selbsttest -------------------------------------------------------- */
void llay_selftest(llay_rep_fn rep)
{
    char d[256];
    int ok, i, j;
    /* Parser */
    ok = llay_parse("0") == LLAY_0 && llay_parse("a") == LLAY_A && llay_parse("B") == LLAY_B &&
         llay_parse("c") == -1 && llay_parse("") == -1 && llay_parse(NULL) == -1 &&
         llay_size_parse("compact") == LLAY_SZ_COMPACT && llay_size_parse("large") == LLAY_SZ_LARGE &&
         llay_size_parse("x") == -1 && strcmp(llay_name(LLAY_B), "b") == 0;
    rep("W281 layout: Parser 0|a|b, compact|normal|large", ok, "");
    /* Layout 0: unveraendert (960x640, 100 %, Identitaet, kein Einpassen) */
    {
        llay_t L;
        int r[4], w, h;
        llay_init(&L, LLAY_0, LLAY_SZ_LARGE);
        llay_map_rect(&L, 300, 200, 120, 30, 1, 1, r);
        llay_window_px(&L, 96, &w, &h);
        ok = L.geo_pct == 100 && L.font_pct == 100 && w == LLAY_DW && h == LLAY_DH && r[0] == 300 &&
             r[1] == 200 && r[2] == 120 && r[3] == 30 && llay_fit(&L, 144, 1366, 728) == 0 &&
             L.geo_pct == 100;
        rep("W281 layout: 0 bleibt 960x784 ohne Abbildung/Einpassen", ok, "");
    }
    /* Einpassen: kleine Arbeitsflaechen je Variante und Groesse */
    {
        static const int kWork[][3] = {
            { 1366, 728, 96 },   /* 1366x768, 100 %, Taskleiste */
            { 1920, 1032, 120 }, /* 1920x1080, 125 % */
            { 1920, 1032, 144 }, /* 1920x1080, 150 % */
            { 1280, 680, 96 },   /* 1280x720 */
            { 1366, 728, 120 },  /* Laptop 125 % */
            { 2560, 1400, 96 },  /* gross: nichts verkleinern */
            { 1024, 600, 96 },   /* sehr klein: Mindest-Skalierung */
        };
        int bad = 0;
        d[0] = '\0';
        for (i = 0; i < (int)(sizeof kWork / sizeof kWork[0]); i++) {
            int id;
            for (id = LLAY_A; id <= LLAY_B; id++) {
                int sz;
                for (sz = 0; sz < LLAY_SZ_N; sz++) {
                    llay_t L;
                    int w, h;
                    llay_init(&L, id, sz);
                    llay_fit(&L, kWork[i][2], kWork[i][0], kWork[i][1]);
                    llay_window_px(&L, kWork[i][2], &w, &h);
                    if ((w > kWork[i][0] || h > kWork[i][1]) && L.geo_pct > LLAY_MIN_PCT) {
                        bad++;
                        _snprintf_s(d, sizeof d, _TRUNCATE, "%s/%s %dx%d@%d -> %dx%d",
                                    llay_name(id), llay_size_name(sz), kWork[i][0],
                                    kWork[i][1], kWork[i][2], w, h);
                    }
                    if (L.font_pct < LLAY_MIN_PCT || L.tw < LLAY_DW || L.th < LLAY_DH) {
                        bad++;
                    }
                }
            }
        }
        {
            llay_t L;
            int w, h, r1, r2, r3;
            llay_init(&L, LLAY_A, LLAY_SZ_NORMAL); /* 1152x768 -> 1366x728: verkleinert */
            r1 = llay_fit(&L, 96, 1366, 728);
            llay_window_px(&L, 96, &w, &h);
            r1 = r1 == 1 && h <= 728 && L.geo_pct < 120 && L.font_pct < 112;
            llay_init(&L, LLAY_A, LLAY_SZ_NORMAL); /* gross: unveraendert */
            r2 = llay_fit(&L, 96, 2560, 1400) == 0 && L.geo_pct == 120;
            llay_init(&L, LLAY_B, LLAY_SZ_NORMAL); /* b: erst Flaeche (bis zur Mindesthoehe), dann Skalierung */
            llay_fit(&L, 96, 1366, 728);           /* W894: Mindesthoehe 744 > 728 -> etwas kleiner skaliert (W929: 788) */
            llay_window_px(&L, 96, &w, &h);
            r3 = L.geo_pct < 100 && L.geo_pct >= 90 && L.tw == 1280 && L.th == B_MIN_H && h <= 728;
            if (!(r1 && r2 && r3)) {
                bad++;
                _snprintf_s(d, sizeof d, _TRUNCATE, "a1366=%d a2560=%d b1366=%d", r1, r2, r3);
            }
        }
        rep("W281 layout: Fenster passt auf kleine Arbeitsflaechen (a/b, 3 Groessen, 7 Flaechen)",
            bad == 0, d);
    }
    /* Abbildung b: Raender, Anker, Monotonie */
    {
        llay_t L;
        int r[4], prev = -1, mono = 1;
        llay_init(&L, LLAY_B, LLAY_SZ_NORMAL);
        for (i = 0; i <= LLAY_DW; i += 8) {
            int x = llay_mapx(&L, i, 300);
            if (x < prev) {
                mono = 0;
            }
            prev = x;
        }
        llay_map_rect(&L, LLAY_DW - 46, 0, 46, 40, 1, 0, r); /* Schliessen-Knopf */
        ok = mono && r[0] + r[2] == L.tw && r[2] == 46 &&
             llay_mapx(&L, LLAY_DW, 300) == L.tw &&
             llay_mapy(&L, LLAY_DH - LLAY_BOT) == L.th - LLAY_BOT && llay_mapy(&L, 10) == 10 &&
             llay_mapx(&L, LLAY_NAV, 300) == L.nav;
        llay_map_paint(&L, 300, 300, 10, 10, r); /* Punkt behaelt Groesse */
        ok = ok && r[2] == 10 && r[3] == 10;
        llay_map_paint(&L, 300, 300, 200, 40, r); /* Banner: Hoehe bleibt */
        ok = ok && r[3] == 40 && r[2] > 200;
        llay_map_paint(&L, 300, 100, 300, 200, r); /* Karte streckt */
        ok = ok && r[3] > 200 && r[2] > 300;
        rep("W281 layout: Abbildung b (monoton, Titel/Fuss am Rand, Punkte/Banner/Karten)", ok, "");
    }
    /* b-Spielen: Karten/Knoepfe ohne Ueberlappung, innerhalb des Inhalts */
    {
        int c[LLAY_BCARD_N][4], g[LLAY_BCARD_N][4], sa[4], sb[4], sv[4], sh[4];
        int bad = 0;
        llay_b_start_area(sa);
        llay_b_start_big(sb);
        llay_b_start_vr(sv);
        llay_b_start_hint(sh);
        for (i = 0; i < LLAY_BCARD_N; i++) {
            llay_b_card(i, c[i]);
            llay_b_card_go(i, g[i]);
            if (llay_overlap(c[i], sa) || c[i][1] + c[i][3] > LLAY_DH - LLAY_BOT ||
                c[i][0] + c[i][2] > LLAY_DW - 28) {
                bad++;
            }
            if (!(g[i][0] >= c[i][0] && g[i][1] >= c[i][1] &&
                  g[i][0] + g[i][2] <= c[i][0] + c[i][2] && g[i][1] + g[i][3] <= c[i][1] + c[i][3])) {
                bad++;
            }
            for (j = 0; j < i; j++) {
                if (llay_overlap(c[i], c[j])) {
                    bad++;
                }
            }
        }
        if (llay_overlap(sb, sv) || llay_overlap(sv, sh) || llay_overlap(sb, sh) ||
            sh[1] + sh[3] > sa[1] + sa[3]) {
            bad++;
        }
        _snprintf_s(d, sizeof d, _TRUNCATE, "%d Konflikte", bad);
        rep("W281 layout: b-Spielen Karten/Knoepfe ohne Ueberlappung", bad == 0, d);
    }
}
