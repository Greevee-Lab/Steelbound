/* w863_fraktion_tests.h - W863 KAMP-FRAKTION-CLIENT: Bot-Plan Rahmen-Version 2 (Fraktion je Seite) und Uebernahme in die
 * Bot-Liste. Teil von loc_net_selftest.c, nach w824_campext_tests.h (w824_lobby, w824_xbe_read) und w851_lobby_tests.h
 * (w836_cli/w836_step: zwei Clients mit SBBT). Reine Bausteine: lce_frame_*_v, lce_plan_*_v, lce_psm_resp,
 * lce_apply, lbr_set_factions/lbr_game_faction/lbr_fac_session, SBBT Byte 25. Mit SB_LOC_XBE: Kodierung der
 * Fraktion im Pilotblock gegen den Spielcode (FUN_0011FC60, FUN_000DFE90, FUN_000F4E70). */

/* Gegenprobe Server: sbcampaign src/gateway_steelbound/ext_tests.rs bot_plan_response_round_trip_and_match (W852):
 * Plan-Id 42, Tabelle 3, Seite 0 PRF Staerke 120 VTs 7/18, Seite 1 HSD Staerke 300 VTs 0/0/1; Anfrage = lobby() des
 * Servers = w824_lobby (Vektor vectors_shared_with_the_client). v2 = encode_bot_plan_resp(&plan, VERSION_2). */
static const uint8_t k_w863_v2[] = {0, 0, 0, 0, 0, 0, 0, 42, 0, 3, /* Seite 0 */ 2, 0, 120, 2, 0, 7, 0, 18,
                                    /* Seite 1 */ 1, 1, 44, 3, 0, 0, 0, 0, 0, 1};
/* dieselbe Antwort in Version 1 (encode_bot_plan_resp(&plan, VERSION): ohne die zwei Fraktionsbytes) */
static const uint8_t k_w863_v1[] = {0, 0, 0, 0, 0, 0, 0, 42, 0, 3, 0, 120, 2, 0, 7, 0, 18, 1, 44, 3, 0, 0, 0, 0, 0, 1};

static void w863_frame_tests(void)
{
    uint8_t b[LCE_FRAME_MAX], two[2 * LCE_FRAME_MAX], e[1] = {LCE_E_MALFORMED};
    const uint8_t *pp = NULL;
    int n, ver = 0, t = 0, plen = 0, used = 0, ok, v;
    uint32_t id = 0;
    n = lce_frame_build_v(LCE_VER2, LCE_T_PLAN_RESP, 9, k_w863_v2, (int)sizeof k_w863_v2, b, sizeof b);
    CHECK(n == LCE_HEAD + (int)sizeof k_w863_v2 && b[4] == 2 &&
              lce_frame_parse_v(b, n, &ver, &t, &id, &pp, &plen) == n && ver == LCE_VER2 && t == LCE_T_PLAN_RESP && id == 9 &&
              plen == (int)sizeof k_w863_v2 && memcmp(pp, k_w863_v2, sizeof k_w863_v2) == 0,
          "W863: Rahmen Version 2 bauen und lesen (Version wird gemeldet)");
    CHECK(lce_frame_parse(b, n, &t, NULL, NULL, NULL) == n && lce_frame_build(LCE_T_ERROR, 0, e, 1, b, sizeof b) > 0 && b[4] == 1,
          "W863: lce_frame_parse liest auch v2, lce_frame_build bleibt Version 1");
    ok = 1;
    for (v = 0; v < 256; v++) {
        n = lce_frame_build_v(LCE_VER2, LCE_T_PLAN_RESP, 9, k_w863_v2, (int)sizeof k_w863_v2, b, sizeof b);
        b[4] = (uint8_t)v;
        if ((lce_frame_parse_v(b, n, NULL, NULL, NULL, NULL, NULL) > 0) != (v == 1 || v == 2)) ok = 0;
        if (lce_frame_parse_v(b, 5, NULL, NULL, NULL, NULL, NULL) != ((v == 1 || v == 2) ? 0 : -1)) ok = 0;
        if ((lce_frame_build_v(v, LCE_T_PLAN_RESP, 9, k_w863_v2, 4, b, sizeof b) > 0) != (v == 1 || v == 2)) ok = 0;
    }
    CHECK(ok, "W863: nur Versionen 1 und 2 (am fuenften Byte abgelehnt), Bauen ebenso");
    /* Bruecke (lce_ext_frames): eine Antwort in Version 2 ist ein ganzer Rahmen */
    n = lce_frame_build_v(LCE_VER2, LCE_T_PLAN_RESP, 3, k_w863_v2, (int)sizeof k_w863_v2, two, sizeof two);
    CHECK(lce_ext_frames(two, n, 1, &used) == 1 && used == n && lce_ext_frames(two, n - 1, 1, &used) == 0,
          "W863: Bruecke nimmt den Antwortrahmen v2 an (ganz 1, angeschnitten 0)");
    two[4] = 3;
    CHECK(lce_ext_frames(two, n, 1, &used) == -1, "W863: Bruecke verwirft Version 3 am Kopf");
}

static void w863_plan_tests(void)
{
    lce_plan_req q, q2;
    lce_plan pl, pl2;
    lbr_roster ros, ros1;
    uint8_t p[LCE_MAX_PAYLOAD], x[LCE_MAX_PAYLOAD];
    int n, i;
    w824_lobby(&q);
    /* Server-Vektor v2 */
    CHECK(lce_plan_parse_v(k_w863_v2, (int)sizeof k_w863_v2, LCE_VER2, &q, &pl) && pl.plan_id == 42 && pl.table_version == 3 &&
              pl.s[0].faction == LCE_F_PRF && pl.s[0].power == 120 && pl.s[0].n == 2 && pl.s[0].vt[1] == 18 &&
              pl.s[1].faction == LCE_F_HSD && pl.s[1].power == 300 && pl.s[1].n == 3 && pl.s[1].vt[2] == 1,
          "W863 Server: bot_plan_resp v2 (ext_tests.rs W852) gelesen - Seite 0 PRF, Seite 1 HSD");
    n = lce_plan_build_v(&pl, LCE_VER2, p, sizeof p);
    CHECK(n == (int)sizeof k_w863_v2 && memcmp(p, k_w863_v2, sizeof k_w863_v2) == 0, "W863 Server: v2 byte-gleich zurueck gebaut");
    CHECK(lce_plan_parse_v(k_w863_v1, (int)sizeof k_w863_v1, LCE_VER1, &q, &pl2) && pl2.s[0].faction == LCE_F_NONE &&
              pl2.s[1].faction == LCE_F_NONE && pl2.s[0].power == 120 && pl2.s[1].power == 300 &&
              lce_plan_parse(k_w863_v1, (int)sizeof k_w863_v1, &q, &pl2) &&
              lce_plan_build_v(&pl2, LCE_VER1, p, sizeof p) == (int)sizeof k_w863_v1 && memcmp(p, k_w863_v1, sizeof k_w863_v1) == 0,
          "W863 Server: dieselbe Antwort in v1 (aelterer Server) wie bisher, ohne Fraktion");
    CHECK(!lce_plan_parse_v(k_w863_v1, (int)sizeof k_w863_v1, LCE_VER2, &q, &pl2) &&
              !lce_plan_parse_v(k_w863_v2, (int)sizeof k_w863_v2, LCE_VER1, &q, &pl2) &&
              !lce_plan_parse_v(k_w863_v2, (int)sizeof k_w863_v2, 3, &q, &pl2) &&
              !lce_plan_parse_v(k_w863_v2, (int)sizeof k_w863_v2, 0, &q, &pl2),
          "W863: v1-Nutzlast ist keine v2 und umgekehrt, Version 0/3 abgelehnt");
    /* Fraktion: Wertebereich und genau die angefragte */
    {
        static const struct { int off; uint8_t v; const char *what; } k_bad[] = {
            {10, 0, "Seite 0 Fraktion 0"}, {10, 4, "Seite 0 JAR (4)"}, {10, 1, "Seite 0 HSD statt PRF"},
            {10, 3, "Seite 0 RB statt PRF"}, {10, 0xFF, "Seite 0 Fraktion 255"}, {18, 2, "Seite 1 PRF (= Seite 0)"},
            {18, 0, "Seite 1 Fraktion 0"}, {18, 4, "Seite 1 JAR"}, {18, 3, "Seite 1 RB statt HSD"}};
        int bad = 0;
        for (i = 0; i < (int)(sizeof k_bad / sizeof k_bad[0]); i++) {
            memcpy(x, k_w863_v2, sizeof k_w863_v2);
            x[k_bad[i].off] = k_bad[i].v;
            if (lce_plan_parse_v(x, (int)sizeof k_w863_v2, LCE_VER2, &q, &pl2)) {
                printf("  W863: angenommen trotz %s\n", k_bad[i].what);
                bad++;
            }
        }
        CHECK(bad == 0, "W863: Fraktion 0/4/255, andere als angefragt, beide Seiten gleich -> verworfen");
    }
    memcpy(x, k_w863_v2, sizeof k_w863_v2);
    CHECK(!lce_plan_parse_v(x, (int)sizeof k_w863_v2 - 1, LCE_VER2, &q, &pl2) &&
              !lce_plan_parse_v(x, (int)sizeof k_w863_v2 + 1, LCE_VER2, &q, &pl2) &&
              !lce_plan_parse_v(x, 11, LCE_VER2, &q, &pl2) && !lce_plan_parse_v(NULL, 0, LCE_VER2, &q, &pl2),
          "W863: v2 abgeschnitten (auch nach der Fraktion), mit Restbyte, NULL -> verworfen");
    x[13] = 6; /* n_bots 6 > 5 */
    CHECK(!lce_plan_parse_v(x, (int)sizeof k_w863_v2, LCE_VER2, &q, &pl2), "W863: n_bots 6 in v2 verworfen");
    memcpy(x, k_w863_v2, sizeof k_w863_v2);
    x[13] = 1; /* Seite 0 nur 1 VT statt 2 angefragter */
    CHECK(!lce_plan_parse_v(x, (int)sizeof k_w863_v2, LCE_VER2, &q, &pl2), "W863: n_bots != angefragte Plaetze in v2 verworfen");
    q2 = q;
    q2.s[0].faction = LCE_F_RB;
    CHECK(!lce_plan_parse_v(k_w863_v2, (int)sizeof k_w863_v2, LCE_VER2, &q2, &pl2),
          "W863: Antwort fuer eine andere Paarung (Anfrage RB gegen HSD) verworfen");
    pl2 = pl;
    pl2.s[1].faction = LCE_F_NONE;
    CHECK(lce_plan_build_v(&pl2, LCE_VER2, p, sizeof p) == -1 && lce_plan_build_v(&pl, 3, p, sizeof p) == -1,
          "W863: v2 ohne Fraktion bzw. Version 3 nicht baubar");
    /* W958: der Server-Vektor (ext_tests.rs) traegt auf der PRF-Seite Jaralaccs N (18, keiner Seite) - das echte
     * candidates() waehlt nur VTs der Seitenfraktion; der Client wendet so einen Plan nicht an (Rueckfall) */
    CHECK(!lce_apply(&pl, 0x863u, &ros), "W958: Server-Vektor mit Jaralaccs auf der PRF-Seite nicht anwendbar");
    pl.s[0].vt[1] = 10; /* ab hier Prominence M1 (PRF) */
    /* Uebernahme in die Liste: Seite 0 = Seite des Hosts (core_api/ext.rs), Seite 1 = Gegenseite */
    CHECK(lce_apply(&pl, 0x863u, &ros) && ros.n == 5 && ros.fac[LBR_SIDE_ALLY] == LCE_F_PRF && ros.fac[LBR_SIDE_ENEMY] == LCE_F_HSD &&
              lbr_valid(&ros),
          "W863: Plan v2 -> Liste mit Fraktion je Seite (Seite des Hosts PRF, Gegenseite HSD)");
    CHECK(lbr_game_faction(&ros, LBR_SIDE_ALLY, 1) == 1 && lbr_game_faction(&ros, LBR_SIDE_ENEMY, 1) == 0,
          "W863: Pilotblock intern PRF = 1, HSD = 0 (Kampagne)");
    CHECK(lbr_game_faction(&ros, LBR_SIDE_ALLY, 0) == -1 && lbr_game_faction(&ros, LBR_SIDE_ENEMY, 0) == -1 &&
              lbr_game_faction(&ros, 2, 1) == -1 && lbr_game_faction(&ros, -1, 1) == -1 && lbr_game_faction(NULL, 0, 1) == -1,
          "W863: ohne Kampagnen-Sitzung (Free Play/System Link) bzw. ungueltige Seite -> Pilotblock bleibt");
    lce_plan_parse_v(k_w863_v1, (int)sizeof k_w863_v1, LCE_VER1, &q, &pl2);
    CHECK(lce_apply(&pl2, 0x863u, &ros1) && !ros1.fac[0] && !ros1.fac[1] && lbr_game_faction(&ros1, LBR_SIDE_ALLY, 1) == -1 &&
              lbr_hash(&ros1) != lbr_hash(&ros) && !lbr_equal(&ros1, &ros),
          "W863: Plan v1 -> keine Fraktion (bisheriges Verhalten); Fraktion aendert Pruefsumme und Vergleich");
    lce_fallback(&q, &pl2);
    CHECK(lce_apply(&pl2, 1u, &ros1) && ros1.fac[LBR_SIDE_ALLY] == q.s[0].faction && ros1.fac[LBR_SIDE_ENEMY] == q.s[1].faction &&
              lce_roster_faction_pure(&ros1),
          "W958: Rueckfall Veteran/Gen 1 traegt die Fraktion der Anfrage (vorher W863 ohne)");
    pl2 = pl;
    pl2.s[1].faction = LCE_F_NONE;
    CHECK(!lce_apply(&pl2, 1u, &ros1), "W863: Plan mit nur einer Fraktion nicht anwendbar");
    pl2.s[1].faction = LCE_F_PRF;
    CHECK(!lce_apply(&pl2, 1u, &ros1), "W863: Plan mit zweimal derselben Fraktion nicht anwendbar");
    /* Fuzz: Zufallsrahmen und Mutationen der v1/v2-Antwort; was gelesen wird, muss byte-gleich neu entstehen, die Fraktion
     * der angefragten entsprechen und die Liste gueltig sein */
    {
        uint8_t b[LCE_FRAME_MAX], s2[LCE_FRAME_MAX], s1[LCE_FRAME_MAX], qq[LCE_FRAME_MAX];
        int l2 = lce_frame_build_v(LCE_VER2, LCE_T_PLAN_RESP, 7, k_w863_v2, (int)sizeof k_w863_v2, s2, sizeof s2);
        int l1 = lce_frame_build_v(LCE_VER1, LCE_T_PLAN_RESP, 7, k_w863_v1, (int)sizeof k_w863_v1, s1, sizeof s1);
        int it, ok = 1, frames = 0, plans2 = 0, plans1 = 0;
        for (it = 0; it < 4000 && ok; it++) {
            int len, used, ver = 0, ty, pn, k;
            uint32_t rid;
            const uint8_t *pay = NULL;
            if (it % 4 == 0) {
                len = (int)(w824_rand() % 64u);
                for (i = 0; i < len; i++) b[i] = (uint8_t)w824_rand();
                if (it % 8 == 0 && len >= 12) { memcpy(b, "SBXF", 4); b[4] = (uint8_t)(1 + w824_rand() % 2u); b[5] = 0x81; }
            } else {
                int mu = 1 + (int)(w824_rand() % 3u);
                if (w824_rand() & 1u) { len = l2; memcpy(b, s2, (size_t)l2); }
                else { len = l1; memcpy(b, s1, (size_t)l1); }
                while (mu--) {
                    unsigned op = w824_rand() % 4u;
                    if (op == 0 && len) b[w824_rand() % (unsigned)len] = (uint8_t)w824_rand();
                    else if (op == 1 && len) b[w824_rand() % (unsigned)len] ^= (uint8_t)(1u << (w824_rand() % 8u));
                    else if (op == 2) len = (int)(w824_rand() % (unsigned)(len + 1));
                    else if (len < (int)sizeof b) b[len++] = (uint8_t)w824_rand();
                }
            }
            used = lce_frame_parse_v(b, len, &ver, &ty, &rid, &pay, &pn);
            if (used <= 0) continue;
            frames++;
            k = lce_frame_build_v(ver, ty, rid, pay, pn, qq, sizeof qq);
            if (k != used || memcmp(qq, b, (size_t)used) != 0 || (ver != 1 && ver != 2)) ok = 0;
            if (ty != LCE_T_PLAN_RESP || !lce_plan_parse_v(pay, pn, ver, &q, &pl2)) continue;
            if (ver == 2) plans2++;
            else plans1++;
            k = lce_plan_build_v(&pl2, ver, qq, sizeof qq);
            if (k != pn || memcmp(qq, pay, (size_t)pn) != 0) ok = 0;
            if (ver == 2 ? (pl2.s[0].faction != q.s[0].faction || pl2.s[1].faction != q.s[1].faction)
                         : (pl2.s[0].faction || pl2.s[1].faction))
                ok = 0;
            { /* W958: v2 nur anwendbar, wenn jeder VT zur Fraktion seiner Seite gehoert */
                int s2i, v2i, pure = 1;
                for (s2i = 0; s2i < 2; s2i++)
                    for (v2i = 0; v2i < pl2.s[s2i].n; v2i++)
                        if (pl2.s[s2i].faction && lbr_vt_faction(pl2.s[s2i].vt[v2i]) != pl2.s[s2i].faction) pure = 0;
                if (!pure) {
                    if (lce_apply(&pl2, 5u, &ros1)) ok = 0;
                    if (!ok) printf("  W863 Fuzz: Fall %d (Version %d)\n", it, ver);
                    continue;
                }
            }
            if (!lce_apply(&pl2, 5u, &ros1) || !lbr_valid(&ros1) ||
                lbr_game_faction(&ros1, LBR_SIDE_ALLY, 1) != (ver == 2 ? (int)q.s[0].faction - 1 : -1) ||
                lbr_game_faction(&ros1, LBR_SIDE_ENEMY, 1) != (ver == 2 ? (int)q.s[1].faction - 1 : -1))
                ok = 0;
            if (!ok) printf("  W863 Fuzz: Fall %d (Version %d)\n", it, ver);
        }
        CHECKF(ok && frames > 1000 && plans2 > 50 && plans1 > 50,
               "W863: Fuzz 4000 Rahmen v1/v2 (ganze Rahmen %d, Plaene v2 %d / v1 %d) - byte-gleich, Fraktion = Anfrage", frames,
               plans2, plans1);
    }
}

/* SBBT Byte 25, Pruefsumme, Auffuellen, Sitzungsregel */
static void w863_roster_tests(void)
{
    lbr_roster r, r2;
    lbr_pkt k;
    uint8_t b[LBR_PKT_MAXLEN], c[LBR_PKT_MAXLEN];
    int n, ok, i, a = 0, e = 0;
    uint32_t h0;
    CHECK(lbr_parse_text("e1r,e1r,a1r", &r, 863u) && (n = lbr_build(b, sizeof b, 5u, 0, &r)) == LBR_PKT_LEN && b[25] == 0,
          "W863: Liste ohne Fraktion - SBBT Byte 25 = 0 (byte-gleich wie vor W863)");
    h0 = lbr_hash(&r);
    CHECK(lbr_set_factions(&r, LCE_F_RB, LCE_F_PRF) && r.fac[LBR_SIDE_ALLY] == 3 && r.fac[LBR_SIDE_ENEMY] == 2 &&
              lbr_hash(&r) != h0,
          "W863: Fraktion setzen (Seite des Hosts RB, Gegenseite PRF) aendert die Pruefsumme");
    r2 = r;
    CHECK(!lbr_set_factions(&r2, 1, 1) && !lbr_set_factions(&r2, 1, 0) && !lbr_set_factions(&r2, 0, 2) &&
              !lbr_set_factions(&r2, 4, 1) && !lbr_set_factions(&r2, -1, 2) && !lbr_set_factions(NULL, 1, 2) &&
              r2.fac[LBR_SIDE_ALLY] == 3 && lbr_set_factions(&r2, 0, 0) && lbr_hash(&r2) == h0,
          "W863: nur beide oder keine, verschieden, 1..3; zurueck auf 0 = Pruefsumme wie vorher");
    n = lbr_build(b, sizeof b, 5u, LBR_FL_READY, &r);
    CHECK(n == LBR_PKT_LEN && b[25] == (3 | 2 << 2) && lbr_parse(b, n, &k) && k.r.fac[LBR_SIDE_ALLY] == 3 &&
              k.r.fac[LBR_SIDE_ENEMY] == 2 && lbr_equal(&k.r, &r) && lbr_hash(&k.r) == lbr_hash(&r),
          "W863: SBBT traegt die Fraktion (Byte 25 = Host | Gegner << 2), gleich zurueck gelesen");
    ok = 1;
    for (i = 0; i < 256; i++) {
        int fa = i & 3, fe = (i >> 2) & 3, want = !(i & 0xE0) && ((!fa && !fe && !(i & 0x10)) || (fa && fe && fa != fe));
        memcpy(c, b, (size_t)n);
        c[25] = (uint8_t)i;
        if (lbr_parse(c, n, &k) != want) ok = 0;
    }
    CHECK(ok, "W863: SBBT Byte 25 streng - obere Bits, eine Seite allein, gleiche Fraktion verworfen (alle 256 Werte)");
    lbr_clear(&r2, 0u);
    lbr_set_factions(&r2, 1, 2);
    n = lbr_build(c, sizeof c, 5u, 0, &r2);
    CHECK(n == LBR_PKT_LEN && c[25] == 0 && (c[25] = 6, !lbr_parse(c, n, &k)), "W863: ohne Bots keine Fraktion im SBBT");
    /* alle Fassungen: v2 (Einzel-VT), v3 (Feinstaerke) */
    CHECK(lbr_parse_text("e2v151,a1r+40", &r2, 9u) && lbr_set_factions(&r2, 2, 1) &&
              (n = lbr_build(c, sizeof c, 5u, 0, &r2)) == LBR_PKT_LEN3 && lbr_parse(c, n, &k) && lbr_equal(&k.r, &r2) &&
              k.r.fac[LBR_SIDE_ALLY] == 2 && k.r.fac[LBR_SIDE_ENEMY] == 1,
          "W863: Fraktion auch in SBBT v3 (Einzel-VT + Feinstaerke)");
    /* Auffuellen behaelt die Fraktion (Mensch ersetzt Bot / Abgang fuellt nach) */
    r2 = r; /* 2 Gegner, 1 Verbuendeter, RB/PRF */
    CHECK(lbr_camp_fill(&r2, 2, 0, 3) >= 0 && lbr_count_side(&r2, LBR_SIDE_ALLY) == 1 && lbr_count_side(&r2, LBR_SIDE_ENEMY) == 3 &&
              r2.fac[LBR_SIDE_ALLY] == 3 && r2.fac[LBR_SIDE_ENEMY] == 2 && lbr_camp_fill(&r2, 3, 0, 3) >= 0 &&
              lbr_count_side(&r2, LBR_SIDE_ALLY) == 0 && r2.fac[LBR_SIDE_ALLY] == 3,
          "W863: Auffuellen (W836/W851) behaelt die Fraktion je Seite");
    /* Sitzungsregel: nur Kampagne im Live-Fluss; Labor-Ersatz nur Live Free Mission; System Link nie */
    ok = lbr_fac_session(LBR_MODE_CAMPAIGN, 1) == LBR_FS_CAMPAIGN && lbr_fac_session(LBR_MODE_CAMPAIGN, 0) == LBR_FS_OFF;
    ok &= lbr_fac_session(LBR_MODE_LIVEFREE, 1) == LBR_FS_LIVEFREE && lbr_fac_session(LBR_MODE_LIVEFREE, 0) == LBR_FS_OFF &&
          lbr_fac_session(LBR_MODE_SYSLINK, 1) == LBR_FS_OFF && lbr_fac_session(LBR_MODE_SYSLINK, 0) == LBR_FS_OFF &&
          lbr_fac_session(0xFF, 1) == LBR_FS_OFF;
    CHECK(ok, "W863: Sitzungsart - Kampagne nur im Live-Fluss, Live Free Mission eigene Art, System Link aus");
    /* Nachtrag Sicherheitspruefung: ob Fraktionen gelten, folgt nur aus Liste + Sitzungsart (kein lokaler Schalter) */
    r2 = r; /* Fraktion aus Plan (ohne Labor-Kennung) */
    ok = lbr_game_faction(&r2, LBR_SIDE_ALLY, LBR_FS_CAMPAIGN) == 2 && lbr_game_faction(&r2, LBR_SIDE_ALLY, LBR_FS_LIVEFREE) == -1 &&
         lbr_game_faction(&r2, LBR_SIDE_ALLY, LBR_FS_OFF) == -1;
    ok &= lbr_set_factions_lab(&r2, 3, 2) && r2.fac_lab == 1 && lbr_valid(&r2) && !lbr_equal(&r2, &r) && lbr_hash(&r2) != lbr_hash(&r);
    ok &= lbr_game_faction(&r2, LBR_SIDE_ALLY, LBR_FS_LIVEFREE) == 2 && lbr_game_faction(&r2, LBR_SIDE_ENEMY, LBR_FS_LIVEFREE) == 1 &&
          lbr_game_faction(&r2, LBR_SIDE_ALLY, LBR_FS_CAMPAIGN) == 2 && lbr_game_faction(&r2, LBR_SIDE_ALLY, LBR_FS_OFF) == -1;
    ok &= !lbr_set_factions_lab(&r2, 0, 0) && r2.fac_lab == 1 && lbr_set_factions(&r2, 3, 2) && r2.fac_lab == 0 && lbr_equal(&r2, &r);
    CHECK(ok, "W863 Nachtrag: Labor-Kennung in der Liste - Live Free Mission nur damit, System Link nie, Plan-Liste ohne Kennung");
    lbr_set_factions_lab(&r2, 3, 2);
    n = lbr_build(c, sizeof c, 5u, LBR_FL_READY, &r2);
    ok = n == LBR_PKT_LEN && c[25] == (0x10 | 3 | 2 << 2) && lbr_parse(c, n, &k) && k.r.fac_lab == 1 && lbr_equal(&k.r, &r2) &&
         lbr_hash(&k.r) == lbr_hash(&r2) && lbr_game_faction(&k.r, LBR_SIDE_ALLY, LBR_FS_LIVEFREE) == 2;
    c[25] = 0x10; /* Kennung ohne Fraktion */
    ok &= !lbr_parse(c, n, &k);
    c[25] = (uint8_t)(0x20 | 3 | 2 << 2);
    ok &= !lbr_parse(c, n, &k);
    r2.fac_lab = 2;
    ok &= !lbr_valid(&r2);
    CHECK(ok, "W863 Nachtrag: SBBT Byte 25 b4 = Labor-Kennung (Host -> Mitspieler gleich), nur mit Fraktion, b5-7 0");
    ok = lbr_fac_text("21", &a, &e) && a == 2 && e == 1 && lbr_fac_text("13", &a, &e) && a == 1 && e == 3;
    ok &= !lbr_fac_text("", NULL, NULL) && !lbr_fac_text("11", NULL, NULL) && !lbr_fac_text("14", NULL, NULL) &&
          !lbr_fac_text("01", NULL, NULL) && !lbr_fac_text("2", NULL, NULL) && !lbr_fac_text("212", NULL, NULL) &&
          !lbr_fac_text(NULL, NULL, NULL);
    CHECK(ok, "W863: Labor-Schalter loc_bots_fac_lab streng (zwei verschiedene Ziffern 1..3)");
}

/* Zwei Clients (Modell W836): Host bekommt den Plan v2, Beitretender uebernimmt die Liste per SBBT samt Fraktion; nach
 * dem Beitritt (Bot ersetzt) bleibt sie; beide rechnen dieselbe Fraktion je Bot (Lockstep) */
static void w863_two_client_tests(void)
{
    w836_cli H, J;
    uint32_t now = 1200000u, hint = 0;
    lce_plan_req q;
    lce_plan pl;
    int k, ok, i, same = 1;
    memset(&H, 0, sizeof H);
    memset(&J, 0, sizeof J);
    lbr_init(&H.t, 0x8631u);
    lbr_init(&J.t, 0x8632u);
    lbr_clear(&H.s.local, 863u);
    lbr_clear(&J.s.local, 864u);
    H.fm = J.fm = 3;
    H.ha = 1;
    J.s.host_ip = 0x0A000001u;
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x01, &now, &hint, 0);
    /* Plan v2 fuer 1 Mensch + 2 Bots gegen 3 Bots (Paarung RB gegen HSD) */
    memset(&q, 0, sizeof q);
    q.s[0].faction = LCE_F_RB;
    q.s[0].nh = 1;
    q.s[0].h[0].vt = 27;
    q.s[0].bot_slots = 2;
    q.s[1].faction = LCE_F_HSD;
    q.s[1].bot_slots = 3;
    memset(&pl, 0, sizeof pl);
    pl.plan_id = 0x863;
    pl.s[0].faction = LCE_F_RB;
    pl.s[0].power = 150;
    pl.s[0].n = 2;
    pl.s[0].vt[0] = pl.s[0].vt[1] = 27;
    pl.s[1].faction = LCE_F_HSD;
    pl.s[1].power = 100;
    pl.s[1].n = 3;
    {
        uint8_t p[LCE_MAX_PAYLOAD];
        int n = lce_plan_build_v(&pl, LCE_VER2, p, sizeof p);
        lce_plan pl2;
        ok = n > 0 && lce_plan_parse_v(p, n, LCE_VER2, &q, &pl2) && lce_apply(&pl2, H.s.local.seed, &H.s.local);
    }
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x01, &now, &hint, 0);
    J.s.jmark = now;
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    ok &= J.s.role == LBR_ROLE_JOIN && lbr_equal(&J.s.eff, &H.s.eff) && lbr_hash(&J.s.eff) == lbr_hash(&H.s.eff) &&
          J.s.eff.fac[LBR_SIDE_ALLY] == LCE_F_RB && J.s.eff.fac[LBR_SIDE_ENEMY] == LCE_F_HSD;
    CHECK(ok, "W863: Plan v2 beim Host -> Beitretender hat dieselbe Liste samt Fraktion je Seite (SBBT, gleiche Pruefsumme)");
    /* Beitritt auf der Seite des Hosts ersetzt einen Bot; die Fraktion bleibt auf beiden Clients */
    H.ha = J.ha = 2;
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    ok = lbr_count_side(&H.s.eff, LBR_SIDE_ALLY) == 1 && lbr_equal(&J.s.eff, &H.s.eff) && H.s.eff.fac[LBR_SIDE_ALLY] == LCE_F_RB &&
         J.s.eff.fac[LBR_SIDE_ENEMY] == LCE_F_HSD;
    CHECK(ok, "W863: Beitritt ersetzt einen Bot - Fraktion je Seite bleibt (Host = Beitretender)");
    /* Missionsstart: jeder Client leitet je Bot dieselbe Fraktion ab (Seite der Liste relativ zum Host) */
    for (i = 0; i < H.s.eff.n; i++) {
        int fh = lbr_game_faction(&H.s.eff, H.s.eff.b[i].side, 1), fj = lbr_game_faction(&J.s.eff, J.s.eff.b[i].side, 1);
        if (fh != fj || fh != (H.s.eff.b[i].side == LBR_SIDE_ALLY ? 2 : 0)) same = 0;
    }
    CHECK(same && H.s.eff.n == 4, "W863: Lockstep - Host und Beitretender setzen je Bot dieselbe Fraktion (RB 2 / HSD 0)");
    /* Free Play (Live Free Mission ohne Labor) bzw. System Link: dieselbe Liste aendert keinen Pilotblock */
    same = 1;
    for (i = 0; i < J.s.eff.n; i++)
        if (lbr_game_faction(&J.s.eff, J.s.eff.b[i].side, lbr_fac_session(LBR_MODE_LIVEFREE, 1)) != -1 ||
            lbr_game_faction(&J.s.eff, J.s.eff.b[i].side, lbr_fac_session(LBR_MODE_SYSLINK, 0)) != -1)
            same = 0;
    CHECK(same, "W863: Free Play/System Link - Bots behalten den Pilotblock des Hosts (unberuehrt)");
}

/* Kodierung im Spielcode: intern 0 HSD, 1 PRF, 2 RB, 3 JAR, 4 neutral; Pilot+7 = Fraktion der Seite */
static void w863_xbe_tests(void)
{
    char path[512];
    size_t pl = 0;
    FILE *f = NULL;
    uint8_t *x = NULL;
    size_t n = 0;
    /* W885 LOC-XBE-CLEAN: erwarteter Spielcode nur als SHA-256 (w824_xbe_sha)
     * FUN_0011FC60 (0x38 Byte): movzx eax,[esp+4]; cmp eax,4; ja; jmp [eax*4+0x11FC84]; 0->1, 1->2, 2->3, 3->4, 4->0,
     *   sonst 0xFF (mit Sprungtabelle) */
    static const char k_map_sha[] = "494e3908ba8e68011c0f98d244686eb0754db22d618a392fe4fd62fe59c48b50";
    /* FUN_000DFE90: mov eax,[0x7279A0]; mov al,[eax+0x3B]; ret (eigene Fraktion) */
    static const char k_own_sha[] = "6cb8197fc774a4b39ffad0141c9ffa9ccfe959614ceebe9198be2067d4905a52";
    /* FUN_000F4E70 (System Link): Seite 0 -> mov cl,[0x366D34]; mov [esi+7],cl / Seite 1 -> mov dl,[0x366D35]; mov [esi+7],dl */
    static const char k_shown_sha[] = "bcd6922e3750629607814c59bcc68a532f7cea42393c23a90c7620ff49ddb26d";
    if (getenv_s(&pl, path, sizeof path, "SB_LOC_XBE") || pl == 0) {
        printf("  W863 gegen loc.xbe: uebersprungen (SB_LOC_XBE nicht gesetzt)\n");
        return;
    }
    if (fopen_s(&f, path, "rb") == 0 && f) {
        fseek(f, 0, SEEK_END);
        n = (size_t)ftell(f);
        fseek(f, 0, SEEK_SET);
        x = (uint8_t *)malloc(n ? n : 1);
        if (x && fread(x, 1, n, f) != n) n = 0;
        fclose(f);
    }
    CHECK(x && n >= 0x1000, "W863: loc.xbe lesbar");
    if (x && n >= 0x1000) {
        CHECK(w824_xbe_sha(x, n, 0x11FC60u, 0x38, k_map_sha),
              "W863 Spielcode: FUN_0011FC60 intern -> Protokoll 0->1 HSD, 1->2 PRF, 2->3 RB (Pilot = Protokoll - 1)");
        CHECK(w824_xbe_sha(x, n, 0xDFE90u, 9, k_own_sha), "W863 Spielcode: eigene Fraktion = Pilot+0x3B");
        CHECK(w824_xbe_sha(x, n, 0xF4EB0u, 0x18, k_shown_sha),
              "W863 Spielcode: Lobby-Fraktion Pilot+7 = Fraktion der Seite (gleiche Kodierung wie +0x3B)");
    }
    free(x);
}

/* Nachtrag Sicherheitspruefung: Auswertung der Plan-Antwort (lce_psm_resp, wie loc_campbots_tick). W938: Anfrage immer
 * in LCE_PLAN_VER, kein v1-Rueckfall mehr - jede Ablehnung (auch das fruehere Muster alter Server: Fehler v1, Id 0,
 * malformed) ist ein Rueckfall, eine Plan-Antwort in v1 wird verworfen. */
static void w863_psm_tests(void)
{
    static const uint8_t mal[1] = {LCE_E_MALFORMED};
    lce_psm m;
    lce_plan pl;
    lce_plan_req q;
    uint8_t fr[LCE_FRAME_MAX];
    int a, err = 0, n, i, ok;
    w824_lobby(&q);
    m.req_id = 7;
    n = lce_frame_build_v(LCE_PLAN_VER, LCE_T_PLAN_RESP, 7, k_w863_v2, (int)sizeof k_w863_v2, fr, sizeof fr);
    a = lce_psm_resp(&m, fr, n, &q, &pl, &err);
    CHECK(LCE_PLAN_VER == LCE_VER2 && a == LCE_PR_PLAN && pl.s[0].faction == LCE_F_PRF && pl.s[1].faction == LCE_F_HSD,
          "W863 Modell: Plan-Antwort v2 zur Anfrage - Plan mit Fraktion je Seite");
    n = lce_frame_build_v(LCE_VER1, LCE_T_PLAN_RESP, 7, k_w863_v1, (int)sizeof k_w863_v1, fr, sizeof fr);
    CHECK(lce_psm_resp(&m, fr, n, &q, &pl, &err) == LCE_PR_BAD, "W863 Modell: Plan-Antwort v1 verworfen (Version == Anfrage v2)");
    n = lce_frame_build(LCE_T_ERROR, 0, mal, 1, fr, sizeof fr);
    a = lce_psm_resp(&m, fr, n, &q, &pl, &err);
    CHECK(a == LCE_PR_ERROR && err == LCE_E_MALFORMED && lce_plan_outcome(a, err, 0) == LCE_OUT_FALLBACK,
          "W938: Ablehnung des Kopfes (Fehler v1, Id 0, malformed) = Rueckfall Veteran, keine zweite Anfrage");
    ok = 1;
    for (i = 0; i < 4; i++) {
        static const uint8_t codes[4] = {LCE_E_MALFORMED, LCE_E_RATE, LCE_E_UNAVAIL, LCE_E_REFUSED};
        uint8_t e1[1];
        e1[0] = codes[i];
        n = lce_frame_build_v(LCE_PLAN_VER, LCE_T_ERROR, 7, e1, 1, fr, sizeof fr);
        a = lce_psm_resp(&m, fr, n, &q, &pl, &err);
        if (a != LCE_PR_ERROR || err != codes[i] || lce_plan_outcome(a, err, 0) != LCE_OUT_FALLBACK) ok = 0;
    }
    CHECK(ok, "W863 Modell: Fehlerrahmen (malformed/Rate/unavail/refused) -> Rueckfall Veteran");
    /* fremde Id / kaputt / falsche Art */
    n = lce_frame_build_v(LCE_PLAN_VER, LCE_T_PLAN_RESP, 6, k_w863_v2, (int)sizeof k_w863_v2, fr, sizeof fr);
    ok = lce_psm_resp(&m, fr, n, &q, &pl, &err) == LCE_PR_BAD;
    ok &= lce_psm_resp(&m, fr, n - 1, &q, &pl, &err) == LCE_PR_BAD && lce_psm_resp(&m, NULL, 0, &q, &pl, &err) == LCE_PR_BAD;
    ok &= lce_psm_resp(NULL, fr, n, &q, &pl, &err) == LCE_PR_BAD;
    CHECK(ok, "W863 Modell: fremde Id, angeschnitten, leer -> Rueckfall Veteran");
}

static void w863_tests(void)
{
    w863_frame_tests();
    w863_psm_tests();
    w863_plan_tests();
    w863_roster_tests();
    w863_two_client_tests();
    w863_xbe_tests();
}
