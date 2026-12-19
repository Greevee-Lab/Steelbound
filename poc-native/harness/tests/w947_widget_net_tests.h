/* w947_widget_net_tests.h - W947 LOBBY-WIDGET-MODE (#273): Offene-Lobbys-Widget zeigt nur Lobbys des aktuellen Netzwegs
 * (loc_lobbywidget.h lw_net_from / lw_net_keep / lw_screen_content_net). Gleiche Regel wie CONNECTION TYPE (W860).
 * Eingebunden in loc_net_selftest.c (CHECK). Rein, ohne Spiel. */

static void w947_widget_net_tests(void)
{
    static const int scr[] = { LW_SCR_CONNECT, 1, 2, LW_SCR_LIVE, LW_SCR_MP, LW_SCR_CAMP };
    const unsigned lob = LW_C_SL | LW_C_QM | LW_C_CR;
    int n0 = s_n, k0 = s_ok, i, bad;
    /* Regel: dieselben Eingaben wie lnm_mode (filter, boot, live, lan, solo) */
#define W947_NET(f, b, l, n, s) lw_net_from(lnm_mode(f, b, l, n, s), f, b, l, n)
    CHECK(W947_NET(1, 1, 1, 0, 0) == LW_NET_LIVE, "W947: online mit Gamertag -> Xbox-Live-Bloecke");
    CHECK(W947_NET(1, 1, 0, 1, 0) == LW_NET_SL && W947_NET(1, 1, 1, 1, 0) == LW_NET_SL,
          "W947: LAN -> nur System Link (LAN gewinnt wie W860)");
    CHECK(W947_NET(1, 1, 0, 0, 0) == LW_NET_SL, "W947: online ohne Gamertag (steelnet nur System Link) -> nur System Link");
    CHECK(W947_NET(1, 1, 0, 1, 1) == LW_NET_ALL && W947_NET(1, 1, 1, 1, 1) == LW_NET_ALL, "W947: Solo unveraendert");
    CHECK(W947_NET(0, 1, 1, 0, 0) == LW_NET_ALL && W947_NET(0, 1, 0, 1, 0) == LW_NET_ALL && W947_NET(0, 1, 0, 0, 0) == LW_NET_ALL &&
              W947_NET(1, 0, 1, 0, 0) == LW_NET_ALL && W947_NET(1, 0, 0, 0, 0) == LW_NET_ALL,
          "W947: loc_menu_net_filter=0 bzw. ohne loc_boot -> alles wie bisher");
    /* Muster des eingebauten Patches (loc_netmenu_mode) gewinnt: online-Patch -> Xbox Live, LAN-Patch -> System Link */
    CHECK(lw_net_from(LNM_ONLINE, 1, 1, 1, 0) == LW_NET_LIVE && lw_net_from(LNM_LAN, 1, 1, 0, 1) == LW_NET_SL,
          "W947: Netzweg folgt dem CONNECTION-TYPE-Patch");
#undef W947_NET
    /* Blockmasken */
    CHECK(lw_net_keep(LW_NET_ALL) == ~0u && (lw_net_keep(LW_NET_LIVE) & lob) == (LW_C_QM | LW_C_CR) &&
              (lw_net_keep(LW_NET_SL) & lob) == LW_C_SL,
          "W947: Bloecke je Netzweg (alle / qm+cr / sl)");
    CHECK((lw_net_keep(LW_NET_LIVE) & (LW_C_MAP | LW_C_BIG)) == (LW_C_MAP | LW_C_BIG) &&
              (lw_net_keep(LW_NET_SL) & (LW_C_MAP | LW_C_BIG)) == (LW_C_MAP | LW_C_BIG),
          "W947: Karte und grosse Ansicht bleiben");
    /* Seiteninhalte: Filter aus = bisher; nie ein fremder Block; nie "Seite ohne Block, aber Widget" */
    for (i = 0, bad = 0; i < (int)(sizeof scr / sizeof *scr); i++)
        bad += lw_screen_content_net(scr[i], LW_NET_ALL) != lw_screen_content(scr[i]);
    CHECK(bad == 0, "W947: Netzweg 'alle' -> Inhalte aller Seiten unveraendert");
    for (i = 0, bad = 0; i < (int)(sizeof scr / sizeof *scr); i++) {
        unsigned l = lw_screen_content_net(scr[i], LW_NET_LIVE), s = lw_screen_content_net(scr[i], LW_NET_SL);
        bad += (l & LW_C_SL) != 0u || (s & (LW_C_QM | LW_C_CR)) != 0u;
        bad += (l != 0u && !(l & lob)) || (s != 0u && !(s & lob)); /* Widget nur mit mindestens einem Lobby-Block */
    }
    CHECK(bad == 0, "W947: online nie System Link, System-Link-Weg nie Xbox-Live-Bloecke, nie ein leeres Widget");
    CHECK(lw_screen_content_net(LW_SCR_CONNECT, LW_NET_LIVE) == (LW_C_QM | LW_C_CR | LW_C_MAP | LW_C_BIG) &&
              lw_screen_content_net(LW_SCR_CONNECT, LW_NET_LIVE) == lw_screen_content_f(LW_SCR_CONNECT, 1),
          "W947: CONNECTION TYPE online wie W860 (ohne System-Link-Block)");
    CHECK(lw_screen_content_net(LW_SCR_CONNECT, LW_NET_SL) == (LW_C_SL | LW_C_MAP | LW_C_BIG),
          "W947: CONNECTION TYPE ohne Gamertag/LAN nur OPEN LOBBIES (+ Karte)");
    CHECK(lw_screen_content_net(1, LW_NET_LIVE) == 0u && lw_screen_content_net(2, LW_NET_LIVE) == 0u &&
              lw_screen_content_net(1, LW_NET_SL) == LW_C_SL,
          "W947: System-Link-Seiten online ohne Widget (vorher Inhalt 0 -> alle drei Bloecke)");
    CHECK(lw_screen_content_net(LW_SCR_LIVE, LW_NET_SL) == 0u && lw_screen_content_net(LW_SCR_MP, LW_NET_SL) == 0u &&
              lw_screen_content_net(LW_SCR_CAMP, LW_NET_SL) == 0u,
          "W947: Xbox-Live-Seiten im System-Link-Weg ohne Widget");
    CHECK(lw_screen_content_net(LW_SCR_LIVE, LW_NET_LIVE) == lw_screen_content(LW_SCR_LIVE) &&
              lw_screen_content_net(LW_SCR_MP, LW_NET_LIVE) == LW_C_QM &&
              lw_screen_content_net(LW_SCR_CAMP, LW_NET_LIVE) == (LW_C_CR | LW_C_MAP),
          "W947: Xbox-Live-Seiten online unveraendert");
    CHECK(lw_screen_content_net(0, LW_NET_LIVE) == 0u && lw_screen_content_net(0, LW_NET_SL) == 0u &&
              lw_screen_content_net(0, LW_NET_ALL) == 0u,
          "W947: keine Seite -> kein Inhalt");
    printf("W947 widget net: %d/%d OK\n", s_ok - k0, s_n - n0);
}
