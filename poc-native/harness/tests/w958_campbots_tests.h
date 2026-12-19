/* w958_campbots_tests.h - W958 HOTFIX-CAMPBOTS: Paarung (Fraktion je Seite) aus dem Spiel statt loc_camp_bots, Rueckfall mit
 * Fraktion, fraktionsreine Bot-Listen in Kampagnen-Sitzungen auf allen Wegen (Auffuellen vor dem Plan, Plan, Rueckfall).
 * Teil von loc_net_selftest.c (nach w863_fraktion_tests.h; CHECK, w824_xbe_sha). Reine Bausteine: lce_pair_from_game,
 * lce_plan_source, lce_fill_factions, lce_roster_faction_pure, lce_fallback/lce_apply, lbr_vt_faction, lbr_camp_fill.
 * Optional: SB_CAMP_SHOP_SQL = sbcampaign sql/fork/base_0100_data.sql (VT-Fraktion gegen den Shop-Katalog),
 * SB_LOC_XBE = loc.xbe (FUN_000514D0 Fall 9 als SHA-256). */

/* Referenz der Paarungsregel (aus der Spezifikation in loc_campext.h, unabhaengig formuliert) */
static int w958_pair_ref(uint64_t a0, uint64_t a1, int own, int shown, int hs, int *ally, int *enemy)
{
    uint64_t at[2];
    at[0] = a0;
    at[1] = a1;
    *ally = *enemy = 0;
    if (hs < 0 || hs > 1 || a0 >= 3u || a1 >= 3u || a0 == a1) return 0;
    if ((uint64_t)(unsigned)shown != at[hs] || shown < 0 || (own != shown && own != 3)) return 0;
    *ally = shown + 1;
    *enemy = (int)at[1 - hs] + 1;
    return 1;
}

static void w958_pair_tests(void)
{
    static const uint64_t k_attr[] = {0, 1, 2, 3, 4, 0xFFFFFFFFFFFFFFFFull, 0x7FFFFFFFFFFFFFFFull, 0x100000000ull, 0x100000002ull};
    static const int k_fac[] = {0, 1, 2, 3, 4, 255, -1};
    static const int k_side[] = {-1, 0, 1, 2};
    int i, j, o, s, h, ok = 1, nok = 0, n = 0, a, e, ra, re;
    for (i = 0; i < (int)(sizeof k_attr / sizeof k_attr[0]); i++)
        for (j = 0; j < (int)(sizeof k_attr / sizeof k_attr[0]); j++)
            for (o = 0; o < (int)(sizeof k_fac / sizeof k_fac[0]); o++)
                for (s = 0; s < (int)(sizeof k_fac / sizeof k_fac[0]); s++)
                    for (h = 0; h < 4; h++) {
                        int r = lce_pair_from_game(k_attr[i], k_attr[j], k_fac[o], k_fac[s], k_side[h], &a, &e);
                        int x = w958_pair_ref(k_attr[i], k_attr[j], k_fac[o], k_fac[s], k_side[h], &ra, &re);
                        n++;
                        if ((r == LCE_PAIR_OK) != x || a != ra || e != re) ok = 0;
                        if (r == LCE_PAIR_OK) {
                            nok++;
                            if (a < 1 || a > 3 || e < 1 || e > 3 || a == e) ok = 0;
                        } else if (a || e || r < LCE_PAIR_SIDE || r > LCE_PAIR_OWN) {
                            ok = 0;
                        }
                    }
    CHECKF(ok && nok == 6 * 2 * 2, "W958: Paarung aus Rohwerten, %d Kombinationen (-1, beliebig, 0..4, gleich, Seite -1..2), %d gueltig", n, nok);
    /* Fall 9 des Spiels: Host legt an, Seite 0 = eigene Fraktion, Pilot+0x24 = 0 */
    CHECK(lce_pair_from_game(0, 1, 0, 0, 0, &a, &e) == LCE_PAIR_OK && a == LCE_F_HSD && e == LCE_F_PRF,
          "W958: HSD-Host (Seite 0 HSD, Seite 1 PRF) -> Seite des Hosts 1, Gegenseite 2");
    CHECK(lce_pair_from_game(2, 0, 2, 2, 0, &a, &e) == LCE_PAIR_OK && a == LCE_F_RB && e == LCE_F_HSD,
          "W958: RB-Host gegen HSD -> 3/1");
    CHECK(lce_pair_from_game(0, 1, 1, 1, 1, &a, &e) == LCE_PAIR_OK && a == LCE_F_PRF && e == LCE_F_HSD,
          "W958: Host auf Spielseite 1 (nach Host-Wechsel) -> Attribut der eigenen Seite gilt");
    CHECK(lce_pair_from_game(0, 1, 3, 0, 0, &a, &e) == LCE_PAIR_OK && a == LCE_F_HSD,
          "W958: JAR-Host kaempft fuer die angezeigte Seite (Fall 9: Pilot+7 = 0)");
    CHECK(lce_pair_from_game(0, 0x7FFFFFFFFFFFFFFFull, 0, 0, 0, &a, &e) == LCE_PAIR_ANY1 && !a && !e,
          "W958: Quick-Match-Suchfilter beim Beitretenden (Seite 1 beliebig) -> keine Paarung");
    CHECK(lce_pair_from_game(0xFFFFFFFFFFFFFFFFull, 1, 1, 1, 1, &a, &e) == LCE_PAIR_ANY0, "W958: Seite 0 -1 -> keine Paarung");
    CHECK(lce_pair_from_game(1, 1, 1, 1, 0, &a, &e) == LCE_PAIR_SAME, "W958: gleiche Fraktion -> keine Paarung");
    CHECK(lce_pair_from_game(4, 1, 1, 1, 1, &a, &e) == LCE_PAIR_ANY0 && lce_pair_from_game(0, 4, 0, 0, 0, &a, &e) == LCE_PAIR_ANY1,
          "W958: neutral (4) -> keine Paarung");
    CHECK(lce_pair_from_game(0, 1, 1, 1, 0, &a, &e) == LCE_PAIR_OWN && lce_pair_from_game(0, 1, 0, 1, 0, &a, &e) == LCE_PAIR_OWN,
          "W958: eigene/angezeigte Fraktion passt nicht zur eigenen Seite -> keine Paarung");
    CHECK(lce_pair_from_game(0, 1, 0, 0, 2, &a, &e) == LCE_PAIR_SIDE && lce_pair_from_game(0, 1, 0, 0, -1, &a, &e) == LCE_PAIR_SIDE,
          "W958: Spielseite ungueltig -> keine Paarung");
    CHECK(strcmp(lce_pair_name(LCE_PAIR_READ), "?") != 0 && strcmp(lce_pair_name(99), "?") == 0, "W958: Gruende benannt");
    /* Quelle: Kampagne immer aus dem Spiel (Nachtrag 3: Labor-Schalter dort ignoriert), Labor nur ausserhalb, sonst keine */
    CHECK(lce_plan_source(0, 1) == LCE_PSRC_GAME && lce_plan_source(1, 0) == LCE_PSRC_LAB && lce_plan_source(0, 0) == LCE_PSRC_NONE,
          "W958: Plan-Anfrage in Kampagnen-Sitzung ohne loc_camp_bots (Spiel), Labor ausserhalb, Free Play/System Link keine");
    CHECK(lce_plan_source(1, 1) == LCE_PSRC_GAME, "W958 Nachtrag 3: loc_camp_bots in der Kampagnen-Sitzung ignoriert (Spiel gilt)");
    CHECK(lbr_session_kind(LBR_MODE_CAMPAIGN, 1) == LBR_SESS_CAMPAIGN && lbr_session_kind(LBR_MODE_LIVEFREE, 1) != LBR_SESS_CAMPAIGN &&
              lbr_session_kind(LBR_MODE_SYSLINK, 0) != LBR_SESS_CAMPAIGN && lbr_session_kind(LBR_MODE_CAMPAIGN, 0) != LBR_SESS_CAMPAIGN,
          "W958: Kampagnen-Sitzung (camp) nur Modus 0 im Xbox-Live-Fluss");
}

static void w958_vtfac_tests(void)
{
    static const char k_exp[] = "HHHH-PPPHHPPPHPP---HHHHRHRRR-RRP"; /* Shop-Katalog base_0100_data.sql */
    int t, ok = 1, cnt[4] = {0, 0, 0, 0};
    char path[512];
    size_t pl = 0;
    for (t = 0; t < 32; t++) {
        int f = lbr_vt_faction(t), x = k_exp[t] == 'H' ? 1 : k_exp[t] == 'P' ? 2 : k_exp[t] == 'R' ? 3 : 0;
        if (f != x) ok = 0;
        cnt[f]++;
    }
    CHECKF(ok && cnt[1] == 12 && cnt[2] == 9 && cnt[3] == 6 && cnt[0] == 5 && lbr_vt_faction(-1) == 0 && lbr_vt_faction(32) == 0 &&
               lbr_vt_faction(255) == 0,
           "W958: VT-Fraktion 32 Typen (HSD %d, PRF %d, RB %d, keine %d: Jaralaccs/Dammy)", cnt[1], cnt[2], cnt[3], cnt[0]);
    CHECK(lbr_vt_faction(lce_gen1_vt(LCE_F_HSD)) == LCE_F_HSD && lbr_vt_faction(lce_gen1_vt(LCE_F_PRF)) == LCE_F_PRF &&
              lbr_vt_faction(lce_gen1_vt(LCE_F_RB)) == LCE_F_RB,
          "W958: Gen-1-VT jeder Seite gehoert zu ihr (Vitzh/Decider/Colt)");
    if (getenv_s(&pl, path, sizeof path, "SB_CAMP_SHOP_SQL") || pl == 0) {
        printf("  W958 gegen den Shop-Katalog: uebersprungen (SB_CAMP_SHOP_SQL nicht gesetzt)\n");
    } else {
        FILE *f = NULL;
        char line[512];
        int rows = 0, bad = 0;
        if (fopen_s(&f, path, "rb") == 0 && f) {
            while (fgets(line, sizeof line, f)) {
                int ty = -1;
                char fac[8] = {0};
                if (sscanf_s(line, " ( %d , '%7[a-z]'", &ty, fac, (unsigned)sizeof fac) == 2 && ty >= 0 && ty < 32) {
                    int x = !strcmp(fac, "hsd") ? 1 : !strcmp(fac, "prf") ? 2 : !strcmp(fac, "rb") ? 3 : 0;
                    rows++;
                    if (lbr_vt_faction(ty) != x) bad++;
                }
            }
            fclose(f);
        }
        CHECKF(rows == 31 && bad == 0, "W958: VT-Fraktion = Shop-Katalog des Kampagnenservers (%d Zeilen, %d Abweichungen)", rows, bad);
    }
}

/* Plan einer Seite mit n VTs */
static void w958_plan(lce_plan *pl, int fa, int fe, int na, int ne, int vta, int vte)
{
    int i;
    memset(pl, 0, sizeof *pl);
    pl->plan_id = 0x958958ull;
    pl->s[0].faction = (uint8_t)fa;
    pl->s[1].faction = (uint8_t)fe;
    pl->s[0].power = 150;
    pl->s[1].power = 120;
    pl->s[0].n = (uint8_t)na;
    pl->s[1].n = (uint8_t)ne;
    for (i = 0; i < na; i++) pl->s[0].vt[i] = (uint16_t)vta;
    for (i = 0; i < ne; i++) pl->s[1].vt[i] = (uint16_t)vte;
}

static void w958_fill_tests(void)
{
    int fa, fe, ha, he, ok = 1, cases = 0, det = 1, sbbt = 1, idem = 1;
    lbr_roster r, r2, p;
    lce_plan pl;
    lce_plan_req q;
    uint8_t pk[64];
    lbr_pkt pk2;
    /* Auffuellen (Start vor dem Plan) - alle Paarungen, Menschen je Seite */
    for (fa = 1; fa <= 3; fa++)
        for (fe = 1; fe <= 3; fe++) {
            if (fa == fe) continue;
            for (ha = 1; ha <= 5; ha++)
                for (he = 0; he <= 5; he++) {
                    int c, i, m;
                    lbr_clear(&r, 0x9580u + (uint32_t)(ha * 7 + he));
                    if (lbr_camp_fill(&r, ha, he, LBR_CAMP_MIN_SIDE) < 0 || (c = lce_fill_factions(&r, fa, fe)) < 0) {
                        ok = 0;
                        continue;
                    }
                    cases++;
                    if (!lce_roster_faction_pure(&r) || (r.n && (r.fac[LBR_SIDE_ALLY] != fa || r.fac[LBR_SIDE_ENEMY] != fe))) ok = 0;
                    for (i = 0; i < r.n; i++) /* was jeder Client im Pilotblock setzt (lbr_game_faction) = Fraktion des VT */
                        if (lbr_game_faction(&r, r.b[i].side, LBR_FS_CAMPAIGN) + 1 != lbr_vt_faction(r.b[i].vtype) ||
                            r.b[i].skill != LBR_SK_VETERAN || r.b[i].vtype != lce_gen1_vt(r.b[i].side == LBR_SIDE_ALLY ? fa : fe))
                            ok = 0;
                    {
                        int tg = lbr_fill_target(ha, he, LBR_CAMP_MIN_SIDE);
                        if (lbr_count_side(&r, LBR_SIDE_ALLY) != tg - ha || lbr_count_side(&r, LBR_SIDE_ENEMY) != tg - he) ok = 0;
                    }
                    lbr_clear(&r2, r.seed);
                    lbr_camp_fill(&r2, ha, he, LBR_CAMP_MIN_SIDE);
                    lce_fill_factions(&r2, fa, fe);
                    if (!lbr_equal(&r, &r2) || lbr_hash(&r) != lbr_hash(&r2)) det = 0;
                    if (lce_fill_factions(&r2, fa, fe) != 0 || !lbr_equal(&r, &r2)) idem = 0;
                    m = lbr_build(pk, (int)sizeof pk, 9u, 0u, &r);
                    if (m <= 0 || !lbr_parse(pk, m, &pk2) || !lbr_equal(&pk2.r, &r) || !lce_roster_faction_pure(&pk2.r)) sbbt = 0;
                    /* Beitritt/Abgang: neu auffuellen, Liste bleibt rein */
                    if (he < 5) {
                        r2 = r;
                        lbr_camp_fill(&r2, ha, he + 1, LBR_CAMP_MIN_SIDE);
                        if (lce_fill_factions(&r2, fa, fe) < 0 || !lce_roster_faction_pure(&r2)) ok = 0;
                    }
                    (void)c;
                }
        }
    CHECKF(ok && cases == 6 * 5 * 6, "W958: Auffuellen in der Kampagne - %d Listen (alle Paarungen, 1..5 + 0..5 Menschen): jeder Bot "
                                      "Veteran, Einzel-VT Gen 1 der Fraktion seiner Seite, Fraktion je Seite gesetzt", cases);
    CHECK(det, "W958: Auffuellen mit Fraktion deterministisch (gleicher Umriss + Seed = gleiche Liste/Pruefsumme)");
    CHECK(idem, "W958: zweites Anwenden aendert nichts");
    CHECK(sbbt, "W958: fraktionsreine Liste uebersteht SBBT (Beitretende rechnen mit derselben Liste/Pruefsumme)");
    /* ungueltige Paarung: Liste unveraendert */
    lbr_clear(&r, 5u);
    lbr_camp_fill(&r, 1, 0, LBR_CAMP_MIN_SIDE);
    r2 = r;
    CHECK(lce_fill_factions(&r2, 1, 1) < 0 && lce_fill_factions(&r2, 0, 2) < 0 && lce_fill_factions(&r2, 1, 4) < 0 &&
              lce_fill_factions(NULL, 1, 2) < 0 && lbr_equal(&r, &r2) && !lce_roster_faction_pure(&r2),
          "W958: ungueltige Paarung -> -1, Liste bleibt (ohne Fraktion nicht rein)");
    /* Plan-Eintraege bleiben, neue Plaetze nach Beitritt werden Gen 1 der Seite */
    w958_plan(&pl, LCE_F_PRF, LCE_F_RB, 2, 3, 10, 30);
    CHECK(lce_apply(&pl, 0x958u, &p) && lce_roster_faction_pure(&p), "W958: Plan (PRF Prominence M1 / RB Yellow Jacket) -> rein");
    r = p;
    CHECK(lce_fill_factions(&r, LCE_F_PRF, LCE_F_RB) == 0 && lbr_equal(&r, &p), "W958: Plan-Liste bleibt beim Auffuellen unveraendert");
    lbr_camp_fill(&r, 1, 1, 4); /* je Seite 4: + 1 Platz Seite des Hosts, Gegenseite 3 Bots = 4 - 1 */
    CHECK(lce_fill_factions(&r, LCE_F_PRF, LCE_F_RB) >= 1 && lce_roster_faction_pure(&r) && r.b[0].vtype == 10 && r.b[0].preset == p.b[0].preset,
          "W958: Beitritt/Abgang nach dem Plan: Plan-VTs bleiben, neue Plaetze Gen 1 der Seite");
    r2 = r;
    CHECK(lce_fill_factions(&r2, LCE_F_HSD, LCE_F_PRF) == r2.n + 1 && lce_roster_faction_pure(&r2) && r2.b[0].vtype == 0,
          "W958: Paarung wechselt -> alle Eintraege neu (Gen 1 der neuen Seiten)");
    /* Plan mit fremden VTs wird nie angewandt (Rueckfall) */
    w958_plan(&pl, LCE_F_PRF, LCE_F_HSD, 1, 1, 0, 0); /* Vitzh (HSD) auf der PRF-Seite */
    CHECK(!lce_apply(&pl, 1u, &p), "W958: Plan mit VT der Gegenfraktion nicht anwendbar");
    w958_plan(&pl, LCE_F_HSD, LCE_F_PRF, 1, 1, 0, 18); /* Jaralaccs N */
    CHECK(!lce_apply(&pl, 1u, &p), "W958: Plan mit Jaralaccs (keiner Seite) nicht anwendbar");
    w958_plan(&pl, LCE_F_NONE, LCE_F_NONE, 1, 1, 0, 18);
    CHECK(lce_apply(&pl, 1u, &p) && !p.fac[0] && !p.fac[1], "W958: Plan v1 ohne Fraktion wie bisher (keine Seitenpruefung)");
    /* Rueckfall mit Fraktion - alle Paarungen */
    ok = 1;
    for (fa = 1; fa <= 3; fa++)
        for (fe = 1; fe <= 3; fe++) {
            if (fa == fe) continue;
            memset(&q, 0, sizeof q);
            q.s[0].faction = (uint8_t)fa;
            q.s[1].faction = (uint8_t)fe;
            q.s[0].nh = 1;
            q.s[0].h[0].vt = (uint16_t)lce_gen1_vt(fa);
            q.s[0].bot_slots = 2;
            q.s[1].bot_slots = 3;
            lce_fallback(&q, &pl);
            if (!lce_apply(&pl, 3u, &p) || !lce_roster_faction_pure(&p) || p.fac[LBR_SIDE_ALLY] != fa || p.fac[LBR_SIDE_ENEMY] != fe ||
                p.n != 5 || pl.plan_id != 0 || pl.s[0].faction != fa || pl.s[1].faction != fe)
                ok = 0;
        }
    CHECK(ok, "W958: Rueckfall (kein Server/keine Antwort) traegt die Paarung, Bots fraktionsrein fuer alle 6 Paarungen");
}

static void w958_xbe_tests(void)
{
    char path[512];
    size_t pl = 0;
    FILE *f = NULL;
    uint8_t *x = NULL;
    size_t n = 0;
    /* FUN_000514D0 Fall 9 (Host legt die Sitzung an), 0x51B7E..0x51C4E: lea esi,[edx+0x6850]; ...; mov edi,[0x72702C];
     * mov al,[edi+0x3B]; cmp al,3; sete cl; dec cl; and ecx,eax; mov [edi+7],cl (angezeigt = eigene, JAR -> 0);
     * mov [edx+0x24],bl (Seite 0); movzx eax,[eax+7]; cdq; mov [esi],eax; mov [esi+4],edx (Seite 0 = angezeigte, hoch 0);
     * angezeigte 0 -> [esi+8] = 1 (PRF), 1/2 -> [esi+8] = 0 (HSD), sonst Abbruch (FUN_000514D0(0x52)); [esi+0xC] = 0 */
    static const char k_case9_sha[] = "8c9e407172beed0b6a47f9b14d727848800ea8c89863a06b3b956abd15c9c540";
    if (getenv_s(&pl, path, sizeof path, "SB_LOC_XBE") || pl == 0) {
        printf("  W958 gegen loc.xbe: uebersprungen (SB_LOC_XBE nicht gesetzt)\n");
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
    CHECK(x && n >= 0x1000 && w824_xbe_sha(x, n, 0x51B7Eu, 0xD0u, k_case9_sha),
          "W958 Spielcode: Host legt an - Seite 0 = eigene Fraktion (Pilot+7), Pilot+0x24 = 0, Seite 1 = Gegner 0..2, hoch 0");
    free(x);
}

/* Nachtrag 2: Beuteliste - Bot-Plaetze nie, Menschen-Plaetze unveraendert */
static void w958_capture_tests(void)
{
    uint8_t tab[LCE_CAP_N * 8], ref[LCE_CAP_N * 8];
    int32_t cnt;
    int i, rm, ok = 1, mask, total = 0, it;
    memset(tab, 0, sizeof tab);
    for (i = 0; i < 40; i++) { /* 4 Eintraege je Platz 0..9, wie FUN_000F3010 (Flags 3) */
        tab[8 * i] = 3;
        tab[8 * i + 1] = (uint8_t)(i % 10);
        tab[8 * i + 2] = (uint8_t)(i % 32);
        tab[8 * i + 4] = (uint8_t)(0x40 + i);
    }
    tab[8 * 40] = 2; /* Bit 0 frei: nicht belegt, bleibt */
    tab[8 * 40 + 1] = 3;
    tab[8 * 41] = 3; /* Platz 12 (ungueltig): bleibt */
    tab[8 * 41 + 1] = 12;
    memcpy(ref, tab, sizeof tab);
    cnt = 40;
    rm = lce_capture_filter(tab, LCE_CAP_N, (1u << 3) | (1u << 7), &cnt);
    for (i = 0; i < LCE_CAP_N; i++) {
        int bot = i < 40 && (i % 10 == 3 || i % 10 == 7);
        static const uint8_t z[8] = {0};
        if (bot ? memcmp(tab + 8 * i, z, 8) != 0 : memcmp(tab + 8 * i, ref + 8 * i, 8) != 0) ok = 0;
    }
    CHECK(ok && rm == 8 && cnt == 32, "W958: Beuteliste - Eintraege der Bot-Plaetze 3/7 entfernt (8), Menschen-Plaetze und freie byte-gleich, Zaehler 40 -> 32");
    memcpy(tab, ref, sizeof tab);
    cnt = 40;
    CHECK(lce_capture_filter(tab, LCE_CAP_N, 0, &cnt) == 0 && cnt == 40 && !memcmp(tab, ref, sizeof tab) &&
              lce_capture_filter(tab, LCE_CAP_N, 1u << 10, &cnt) == 0 && lce_capture_filter(NULL, LCE_CAP_N, 1, &cnt) == 0 &&
              lce_capture_filter(tab, LCE_CAP_N + 1, 1, &cnt) == 0 && !memcmp(tab, ref, sizeof tab),
          "W958: ohne Bots (Free Play/System Link, Mission ohne Bots) bzw. ungueltig - Beuteliste unveraendert");
    cnt = 1;
    CHECK(lce_capture_filter(tab, LCE_CAP_N, 0x3FFu, &cnt) == 40 && cnt == 0, "W958: nur Bots - alles entfernt, Zaehler nie unter 0");
    /* Zufall: jede Maske, jede Belegung - genau die Bot-Eintraege fallen weg */
    for (it = 0; it < 2000 && ok; it++) {
        int want = 0;
        mask = (int)(w824_rand() & 0x3FFu);
        memset(tab, 0, sizeof tab);
        for (i = 0; i < LCE_CAP_N; i++)
            if (w824_rand() % 3u == 0) {
                tab[8 * i] = (uint8_t)(1 + (w824_rand() & 2u));
                tab[8 * i + 1] = (uint8_t)(w824_rand() % 11u);
                tab[8 * i + 2] = (uint8_t)(w824_rand() % 32u);
                if (tab[8 * i + 1] < 10 && (mask >> tab[8 * i + 1] & 1)) want++;
            }
        memcpy(ref, tab, sizeof tab);
        cnt = 300;
        if (lce_capture_filter(tab, LCE_CAP_N, (uint32_t)mask, &cnt) != want || cnt != 300 - want) ok = 0;
        for (i = 0; i < LCE_CAP_N; i++)
            if ((tab[8 * i] & 1) && tab[8 * i + 1] < 10 && (mask >> tab[8 * i + 1] & 1)) ok = 0;
            else if (!(ref[8 * i + 1] < 10 && (mask >> ref[8 * i + 1] & 1) && (ref[8 * i] & 1)) && memcmp(tab + 8 * i, ref + 8 * i, 8))
                ok = 0;
        total += want;
    }
    CHECKF(ok, "W958: Beuteliste Zufall 2000 Masken/Belegungen (%d Bot-Eintraege entfernt, Rest byte-gleich)", total);
}

static void w958_capture_xbe(void)
{
    char path[512];
    size_t pl = 0;
    FILE *f = NULL;
    uint8_t *x = NULL, c1[5], c2[5];
    size_t n = 0;
    /* FUN_000F3010 (0xE1 Byte): nur Modus 0 (FUN_000DE2E0 == 0, Kampagne); je anderem Platz i und VT j mit gesetztem
     * Beute-Bit [0x5C59EC + ...] Eintrag {3, i, Typ, Serie} ab [[0x278BB0]+0x620], Zaehler +0xF80 */
    static const char k_build_sha[] = "e0b6af03f624041b53c8fda17510c78ab5e7b405fcbbe44a8fa40209499a3833";
    /* FUN_001010F0 (0x47 Byte): VtCapture je Platz - 300 Eintraege, Bit 0 und Bit 1, Platz = Parameter */
    static const char k_slot_sha[] = "f88068d4ce0523b813ec59898514d9029026288fe650346380c6a08b46db9f0b";
    if (getenv_s(&pl, path, sizeof path, "SB_LOC_XBE") || pl == 0) return;
    if (fopen_s(&f, path, "rb") == 0 && f) {
        fseek(f, 0, SEEK_END);
        n = (size_t)ftell(f);
        fseek(f, 0, SEEK_SET);
        x = (uint8_t *)malloc(n ? n : 1);
        if (x && fread(x, 1, n, f) != n) n = 0;
        fclose(f);
    }
    CHECK(x && n >= 0x1000 && w824_xbe_sha(x, n, 0xF3010u, 0xE1u, k_build_sha) && w824_xbe_sha(x, n, 0x1010F0u, 0x47u, k_slot_sha),
          "W958 Spielcode: Beuteliste (FUN_000F3010, nur Kampagne) und VtCapture je Platz (FUN_001010F0) wie angenommen");
    CHECK(x && w824_xbe_read(x, n, 0xF3C16u, c1, 5) && w824_xbe_read(x, n, 0x12758Eu, c2, 5) && c1[0] == 0xE8 && c2[0] == 0xE8 &&
              (uint32_t)(0xF3C1Bu + (uint32_t)(c1[1] | c1[2] << 8 | c1[3] << 16 | (uint32_t)c1[4] << 24)) == 0xF3010u &&
              (uint32_t)(0x127593u + (uint32_t)(c2[1] | c2[2] << 8 | c2[3] << 16 | (uint32_t)c2[4] << 24)) == 0xF3010u,
          "W958 Spielcode: beide Aufrufe der Beuteliste (0xF3C16, 0x12758E) = Haken-Stellen");
    free(x);
}

/* Nachtrag 3: abgelehnter Plan -> Rueckfall (lcb_set-Weg), Fraktionsmaske/Gen-1-Rueckfall (lb_choose), Bot-Maske (Beute) */
static void w958_n3_tests(void)
{
    lce_plan pl, fb;
    lce_plan_req q;
    lbr_roster r, keep;
    int fa, fe, ok = 1, t, c[4] = {0, 0, 0, 0};
    static const int k_sl[] = {3, 7, -1, 12, 7, 0};
    memset(&q, 0, sizeof q);
    q.s[0].faction = LCE_F_HSD;
    q.s[1].faction = LCE_F_PRF;
    q.s[0].nh = 1;
    q.s[0].bot_slots = 2;
    q.s[1].bot_slots = 3;
    w958_plan(&pl, LCE_F_HSD, LCE_F_PRF, 2, 3, 2, 5); /* Vortex HSD, Falchion PRF: gueltig */
    CHECK(lce_apply_plan(&pl, &q, 7u, &r, &fb) == LCE_AP_PLAN && lce_roster_faction_pure(&r), "W958 N3: gueltiger Plan wird angewandt");
    w958_plan(&pl, LCE_F_HSD, LCE_F_PRF, 2, 3, 5, 5); /* Falchion (PRF) auf der HSD-Seite */
    lbr_clear(&keep, 1u);
    r = keep;
    CHECK(lce_apply_plan(&pl, &q, 7u, &r, &fb) == LCE_AP_FALLBACK && fb.plan_id == 0 && lce_roster_faction_pure(&r) &&
              r.fac[LBR_SIDE_ALLY] == LCE_F_HSD && r.fac[LBR_SIDE_ENEMY] == LCE_F_PRF && r.n == 5 && r.b[0].vtype == 0,
          "W958 N3: Plan mit fremdem VT -> Rueckfall der Anfrage (Gen 1 der Seite, mit Fraktion)");
    w958_plan(&pl, LCE_F_HSD, LCE_F_PRF, 1, 1, 0, 18); /* Jaralaccs */
    CHECK(lce_apply_plan(&pl, &q, 7u, &r, &fb) == LCE_AP_FALLBACK, "W958 N3: Plan mit Jaralaccs -> Rueckfall");
    r = keep;
    CHECK(lce_apply_plan(&pl, &q, 7u, &r, NULL) == LCE_AP_NONE && lbr_equal(&r, &keep), "W958 N3: Rueckfall selbst nicht anwendbar -> Liste bleibt");
    pl.plan_id = 0;
    CHECK(lce_apply_plan(&pl, &q, 7u, &r, &fb) == LCE_AP_NONE, "W958 N3: kein Rueckfall auf einen Rueckfall (plan_id 0)");
    /* Fraktionsmaske */
    for (fa = 1; fa <= 3; fa++) {
        uint64_t m = lce_vt_mask_faction(0xFFFFFFFFull, 32, fa);
        for (t = 0; t < 64; t++)
            if (m >> t & 1u) {
                c[fa]++;
                if (lbr_vt_faction(t) != fa) ok = 0;
            }
        if (!(m >> lce_gen1_vt(fa) & 1u)) ok = 0;
        if (lce_vt_mask_faction(0, 32, fa) != 0 || lce_vt_mask_faction(1ull << 18, 32, fa) != 0) ok = 0; /* nur Jaralaccs -> leer */
    }
    CHECKF(ok && c[1] == 12 && c[2] == 9 && c[3] == 6 && lce_vt_mask_faction(0xF0ull, 32, 0) == 0xF0ull &&
               lce_vt_mask_faction(0xF0ull, 32, 4) == 0xF0ull && lce_vt_mask_faction(1ull << 40, 64, 1) == 0,
           "W958 N3: Fraktionsmaske lb_choose (HSD %d, PRF %d, RB %d VTs; ohne Fraktion unveraendert; leer -> Gen-1-Rueckfall)", c[1],
           c[2], c[3]);
    CHECK(lce_gen1_vt(1) == 0 && lce_gen1_vt(2) == 7 && lce_gen1_vt(3) == 27, "W958 N3: Gen-1-Rueckfall in lb_choose = lce_gen1_vt(fac + 1)");
    /* Bot-Maske fuer die Beuteliste */
    CHECK(lce_bot_slot_mask(k_sl, 6) == ((1u << 3) | (1u << 7) | 1u) && lce_bot_slot_mask(k_sl, 0) == 0 && lce_bot_slot_mask(NULL, 3) == 0,
          "W958 N3: Bot-Maske (Plaetze 0..9, ungueltige ignoriert, doppelte einmal)");
    (void)fe;
}

static void w958_tests(void)
{
    w958_n3_tests();
    w958_pair_tests();
    w958_vtfac_tests();
    w958_fill_tests();
    w958_xbe_tests();
    w958_capture_tests();
    w958_capture_xbe();
}
