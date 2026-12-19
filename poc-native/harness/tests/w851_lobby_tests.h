/* w851_lobby_tests.h - W851 KAMP-LOBBY: Bots ab Lobby-Oeffnung, Menschen ersetzen Bots, 4 gegen 4, Abgang, BEGIN erst mit
 * N je Seite (Bots zaehlen mit). Teil von loc_net_selftest.c, nach w836_k30_tests.h (nutzt w836_cli/w836_step/w836_seats).
 * Reine Bausteine: lbr_camp_fill (Host), SBBT (lbr_build/lbr_rx/lbr_decide_mode) zum Beitretenden, lsolo_begin_min und
 * die Nachbildung der BEGIN-Pruefung lsolo_begin_pass (FUN_000FC4B0 @0xFC555) mit den Zaehlern lsolo_count_bots. */

/* BEGIN aus Sicht des Hosts (Seite 0): Menschen je Seite aus occ, Bots mit Platz aus der Liste (wie loc_bot_seats) */
static int w851_begin(const lbr_roster *r, const int occ[10], int min_side, int bots_ok, int *own, int *other)
{
    int sl[LBR_MAX], sd[LBR_MAX], i, ho = 0, he = 0, bo = 0, be = 0;
    for (i = 0; i < 10; i++)
        if (occ[i] >= 0) (occ[i] & 1) ? he++ : ho++;
    lbr_assign(r, occ, lbr_host_side(occ, 0), 0, sl, sd);
    for (i = 0; i < r->n; i++)
        if (sl[i] >= 0) sd[i] ? be++ : bo++;
    *own = lsolo_count_bots(bots_ok, ho, bo);
    *other = lsolo_count_bots(bots_ok, he, be);
    return lsolo_begin_pass(min_side, *own, *other);
}

static void w851_rule_tests(void)
{
    int ok = 1, f, c, m;
    /* Mindestzahl je Seite */
    CHECK(lsolo_begin_min(1, LBR_MODE_CAMPAIGN, 1, 3) == 3, "W851: Kampagne mit Auffuellen -> BEGIN erst mit 3 je Seite (statt Beta 1)");
    CHECK(lsolo_begin_min(1, LBR_MODE_CAMPAIGN, 1, 0) == 1 && lsolo_begin_min(1, LBR_MODE_CAMPAIGN, 2, 0) == 2,
          "W851: ohne Auffuellen (loc_bots_fill=0 bzw. kein Bot-Kern) bleibt die Beta-Regel loc_camp_min_side");
    CHECK(lsolo_begin_min(1, LBR_MODE_CAMPAIGN, -1, 0) == 3 && lsolo_begin_min(0, LBR_MODE_LIVEFREE, -1, 0) == 1 &&
              lsolo_begin_min(1, LBR_MODE_CAMPAIGN, 0, 0) == 3,
          "W851: loc_camp_min_side=0 (Original) -> Kampagne 3, sonst 1 (FUN_000DE2F0)");
    CHECK(lsolo_begin_min(0, LBR_MODE_SYSLINK, 1, 3) == 1 && lsolo_begin_min(0, LBR_MODE_SYSLINK, -1, 5) == 1,
          "W851: System Link unveraendert - Labor-Auffuellen setzt dort keine Mindestzahl");
    CHECK(lsolo_begin_min(0, LBR_MODE_LIVEFREE, 1, 3) == 3 && lsolo_begin_min(1, LBR_MODE_CAMPAIGN, 1, 5) == 5,
          "W851: Labor loc_bots_fill N in Xbox-Live-Sitzungen -> Mindestzahl N");
    CHECK(lsolo_begin_min(1, LBR_MODE_CAMPAIGN, 1, 6) == 1 && lsolo_begin_min(1, LBR_MODE_CAMPAIGN, 1, -1) == 1 &&
              lsolo_begin_min(1, LBR_MODE_CAMPAIGN, 7, 0) == 3,
          "W851: ungueltige Werte -> naechste Regel (Beta bzw. Original)");
    for (f = -2; f <= 7; f++)
        for (c = -2; c <= 4; c++)
            for (m = 0; m <= 3; m++) {
                int v = lsolo_begin_min(m == 0, (unsigned)m, c, f);
                if (v < 1 || v > LSOLO_SIDE_CAP) ok = 0;
            }
    CHECK(ok, "W851: Mindestzahl immer 1..5 (alle Kombinationen)");
    CHECK(lsolo_begin_pass(3, 3, 3) && !lsolo_begin_pass(3, 2, 3) && !lsolo_begin_pass(3, 3, 2) && lsolo_begin_pass(1, 1, 1) &&
              !lsolo_begin_pass(1, 1, 0),
          "W851: BEGIN-Pruefung wie FUN_000FC4B0 - beide Seiten >= Mindestzahl");
}

/* Ablauf einer Kampagnen-Lobby beim Host (Seite 0) und einem Beitretenden: Liste per SBBT, Belegung beim Start,
 * BEGIN-Pruefung je Schritt. Menschen treten wie per Quick Match auf der Seite des Hosts bei (Lauf), dazu die Gegenseite. */
static void w851_lobby_tests(void)
{
    w836_cli H, J;
    uint32_t now = 900000u, hint = 0;
    lbr_roster before;
    int k, ok, occ[10], own, other, s0, s1, mn = lsolo_begin_min(1, LBR_MODE_CAMPAIGN, 1, 3);
    memset(&H, 0, sizeof H);
    memset(&J, 0, sizeof J);
    lbr_init(&H.t, 0x5151u);
    lbr_init(&J.t, 0x5152u);
    lbr_clear(&H.s.local, 851u);
    lbr_clear(&J.s.local, 852u);
    H.fm = J.fm = 3;
    J.s.host_ip = 0x0A000001u;
    for (k = 0; k < 10; k++) occ[k] = -1;
    occ[0] = 0;
    /* Start-Sperre: Lobby offen, aber noch nicht aufgefuellt (kein frischer Lobby-Stand) -> BEGIN gesperrt */
    CHECK(!w851_begin(&H.s.local, occ, mn, 1, &own, &other) && own == 1 && other == 0,
          "W851: Start-Sperre - Host allein vor dem Auffuellen (1 gegen 0) -> BEGIN gesperrt (3 je Seite)");
    /* Oeffnen: Host + 2 Bots gegen 3 Bots, beim Beitretenden (noch nicht verbunden) nichts */
    H.ha = 1;
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x01, &now, &hint, 0);
    ok = H.s.eff.n == 5 && lbr_count_side(&H.s.eff, LBR_SIDE_ALLY) == 2 && lbr_count_side(&H.s.eff, LBR_SIDE_ENEMY) == 3;
    ok &= w851_begin(&H.s.eff, occ, mn, 1, &own, &other) && own == 3 && other == 3;
    CHECK(ok, "W851: Oeffnen -> sofort Host + 2 Bots gegen 3 Bots, BEGIN frei (3 gegen 3, Bots zaehlen auf beiden Seiten)");
    CHECK(!w851_begin(&H.s.eff, occ, mn, 0, &own, &other) && own == 1,
          "W851: Gegenprobe - zaehlte die eigene Seite ihre Bots nicht (vor W851), bliebe BEGIN bei 3 je Seite gesperrt");
    /* Beitritt auf der Seite des Hosts (Quick Match): ersetzt einen verbuendeten Bot; Beitretender sieht dieselbe Liste */
    J.s.jmark = now;
    H.ha = 2;
    J.ha = 2;
    occ[1] = 0;
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    ok = lbr_count_side(&H.s.eff, LBR_SIDE_ALLY) == 1 && lbr_count_side(&H.s.eff, LBR_SIDE_ENEMY) == 3;
    ok &= J.s.role == LBR_ROLE_JOIN && lbr_equal(&J.s.eff, &H.s.eff) && lbr_hash(&J.s.eff) == lbr_hash(&H.s.eff);
    ok &= w851_begin(&H.s.eff, occ, mn, 1, &own, &other) && own == 3 && other == 3;
    CHECK(ok, "W851: Beitritt ersetzt einen Bot seiner Seite (2 + 1 Bot gegen 3 Bots), Beitretender hat dieselbe Liste");
    /* dritter und vierter Mensch auf der Seite des Hosts -> 4 gegen 4 */
    H.ha = J.ha = 3;
    occ[2] = 0;
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    ok = lbr_count_side(&H.s.eff, LBR_SIDE_ALLY) == 0 && lbr_count_side(&H.s.eff, LBR_SIDE_ENEMY) == 3;
    H.ha = J.ha = 4;
    occ[3] = 0;
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    ok &= lbr_count_side(&H.s.eff, LBR_SIDE_ALLY) == 0 && lbr_count_side(&H.s.eff, LBR_SIDE_ENEMY) == 4 && lbr_equal(&J.s.eff, &H.s.eff);
    w836_seats(&H.s.eff, occ, &s0, &s1);
    ok &= s0 == 4 && s1 == 4 && w851_begin(&H.s.eff, occ, mn, 1, &own, &other) && own == 4 && other == 4;
    CHECK(ok, "W851: 4 Menschen auf einer Seite -> Gegenseite bekommt einen Bot dazu (4 gegen 4), beim Beitretenden gleich");
    /* fuenfter Mensch -> 5 gegen 5 (Hoechstgrenze), Gegenseite-Mensch ersetzt einen Bot */
    H.ha = J.ha = 5;
    occ[4] = 0;
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    ok = lbr_count_side(&H.s.eff, LBR_SIDE_ENEMY) == 5;
    H.he = J.he = 1;
    occ[5] = 1;
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    w836_seats(&H.s.eff, occ, &s0, &s1);
    ok &= lbr_count_side(&H.s.eff, LBR_SIDE_ENEMY) == 4 && s0 == 5 && s1 == 5 && lbr_equal(&J.s.eff, &H.s.eff);
    CHECK(ok, "W851: 5 Menschen -> 5 gegen 5 (hoechstens); Mensch der Gegenseite ersetzt einen gegnerischen Bot");
    /* Abgaenge vor dem Start: Gegenseite-Mensch und zwei Menschen der Host-Seite gehen -> 3 gegen 3 */
    H.he = J.he = 0;
    occ[5] = -1;
    H.ha = J.ha = 3;
    occ[4] = occ[3] = -1;
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    w836_seats(&H.s.eff, occ, &s0, &s1);
    ok = lbr_count_side(&H.s.eff, LBR_SIDE_ALLY) == 0 && lbr_count_side(&H.s.eff, LBR_SIDE_ENEMY) == 3 && s0 == 3 && s1 == 3;
    ok &= lbr_equal(&J.s.eff, &H.s.eff) && w851_begin(&H.s.eff, occ, mn, 1, &own, &other);
    H.ha = J.ha = 2;
    occ[2] = -1;
    for (k = 0; k < 10; k++) w836_step(&H, 0x22, &J, 0x24, &now, &hint, 0);
    ok &= lbr_count_side(&H.s.eff, LBR_SIDE_ALLY) == 1 && lbr_count_side(&H.s.eff, LBR_SIDE_ENEMY) == 3 && lbr_equal(&J.s.eff, &H.s.eff);
    CHECK(ok, "W851: Abgang vor dem Start -> Ziel sinkt (4 gegen 4 -> 3 gegen 3), der Bot der Seite kehrt zurueck");
    /* Start: Liste eingefroren - Beitritt/Abgang danach aendert nichts (beide Clients) */
    before = H.s.eff;
    for (k = 0; k < 5; k++) w836_step(&H, 0x32, &J, 0x32, &now, &hint, 0);
    for (k = 0; k < 10; k++) w836_step(&H, 0x2F, &J, 0x2F, &now, &hint, 0);
    for (k = 0; k < 10; k++) w836_step(&H, 0x4C, &J, 0x4C, &now, &hint, 1);
    H.ha = J.ha = 1;
    H.he = J.he = 2;
    for (k = 0; k < 30; k++) w836_step(&H, 0x4E, &J, 0x4E, &now, &hint, 1);
    CHECK(H.s.c.ph.frozen && J.s.c.ph.frozen && lbr_equal(&H.s.eff, &before) && lbr_equal(&J.s.eff, &before),
          "W851: nach dem Start keine Aenderung mehr (Lobby-Stand aendert sich, Liste bleibt auf beiden Clients)");
    /* Determinismus: gleicher Lobby-Umriss -> gleiche Liste, unabhaengig vom Weg dorthin (nur Rueckfall-Eintraege) */
    {
        lbr_roster a, b;
        lbr_clear(&a, 7u);
        lbr_clear(&b, 7u);
        lbr_camp_fill(&a, 1, 0, 3);
        lbr_camp_fill(&a, 4, 0, 3);
        lbr_camp_fill(&a, 2, 1, 3);
        lbr_camp_fill(&b, 2, 1, 3);
        CHECK(lbr_equal(&a, &b) && lbr_hash(&a) == lbr_hash(&b),
              "W851: deterministisch - gleicher Lobby-Umriss ergibt dieselbe Liste (Weg 1 -> 4 -> 2+1 wie direkt 2+1)");
    }
}

static void w851_tests(void)
{
    w851_rule_tests();
    w851_lobby_tests();
}
