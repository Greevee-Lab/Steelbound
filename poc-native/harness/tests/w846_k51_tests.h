/* w846_k51_tests.h - W846 KAMP-K51/K42: Bot-Plaetze je Seite einer Xbox-Live-/Kampagnen-Session.
 * Teil von loc_net_selftest.c (CHECK, lg, locnet/loctun). Reine Regeln (loc_livebots.h), menu_info-Block "b"
 * (lmi_parse) und das Transportmodell: Host meldet live_update {sid, bot_slots} bei Aenderung, hoechstens alle 3 s,
 * nur fuer die eigene Match-Session, Fehler mit ref lb<n> sind keine Lobby-Fehler. */
#include "loc_livebots.h"

static void w846_rule_tests(void)
{
    char b[200];
    int h, o, ok = 1;
    CHECK(lvb_pack(0, 2, 3) == 0 && lvb_pack(1, 2, 3) == (LVB_VALID | 2 | 3 << 8), "W846: packen (ungueltig -> 0)");
    CHECK(lvb_pack(1, 9, 9) == (LVB_VALID | 4 | 5 << 8) && lvb_pack(1, -3, -1) == LVB_VALID,
          "W846: packen kappt auf den Bereich des Dienstes (Hostseite 4, Gegenseite 5, nie negativ)");
    CHECK(lvb_want(0) == 0 && lvb_want(2 | 3 << 8) == 0 && lvb_want(lvb_pack(1, 1, 3)) == (1 | 3 << 8),
          "W846: ohne Gueltig-Bit keine Bots, sonst das Paar");
    CHECK(lvb_want(LVB_VALID | 0xFF | 0xFF << 8) == (4 | 5 << 8), "W846: verfaelschter Kernwert -> gekappt");
    for (h = -2; h < 12; h++)
        for (o = -2; o < 12; o++) {
            long w = lvb_want(lvb_pack(1, h, o));
            if ((w & 0xFF) > LVB_HOST_MAX || ((w >> 8) & 0xFF) > LVB_OTHER_MAX || (w & ~0xFFFFL)) ok = 0;
        }
    CHECK(ok, "W846: jedes Paar landet im Bereich, den steelnet annimmt (Summe <= 9)");
    CHECK(!lvb_step(0, LVB_NONE, 0.0) && lvb_step(1 | 2 << 8, LVB_NONE, 0.0),
          "W846: neue Session - 0/0 nicht melden (Dienst-Stand), Bots sofort");
    CHECK(!lvb_step(1 | 2 << 8, 1 | 2 << 8, 1e9) && !lvb_step(1, 2, 2999.0) && lvb_step(1, 2, 3000.0) &&
              lvb_step(0, 2, 3000.0),
          "W846: nur bei Aenderung, hoechstens alle 3 s; auch zurueck auf 0/0");
    CHECK(lvb_step(0, LVB_NONE - 1, 3000.0), "W846: nach rate_limited (unbekannt) erneut, auch 0/0");
    CHECK(lvb_json("8011223344556677", 2 | 3 << 8, 7, b, (int)sizeof b) &&
              strcmp(b, "{\"t\":\"live_update\",\"lv\":1,\"sid\":\"8011223344556677\",\"bot_slots\":[2,3],\"ref\":\"lb7\"}") == 0,
          "W846: Anfrage live_update mit bot_slots und ref lb<n>");
    CHECK(!lvb_json(NULL, 0, 1, b, (int)sizeof b) && !lvb_json("x", 0, 1, NULL, 10), "W846: Anfrage ohne sid/Puffer -> nein");
}

#define W846_SL0 "\"sl\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}"
#define W846_QM(e, extra) "\"qm\":{\"n\":2,\"open\":1,\"w\":1,\"e\":" e extra "}"
#define W846_E2 "[[\"Hawk\",1,1,10,0,1],[\"Lynx\",2,4,10,2,2]]"
static void w846_menu_tests(void)
{
    static const char *const bad[] = {
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 "," W846_QM(W846_E2, ",\"b\":[[1,3]]") ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}",
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 "," W846_QM(W846_E2, ",\"b\":[[1,3],[0,0],[0,0]]") ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}",
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 "," W846_QM(W846_E2, ",\"b\":[[1,6],[0,0]]") ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}",
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 "," W846_QM(W846_E2, ",\"b\":[[-1,3],[0,0]]") ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}",
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 "," W846_QM(W846_E2, ",\"b\":[[1,3,0],[0,0]]") ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}",
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 "," W846_QM(W846_E2, ",\"b\":[[1],[0,0]]") ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}",
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 "," W846_QM(W846_E2, ",\"b\":{\"x\":1}") ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}",
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 "," W846_QM(W846_E2, ",\"b\":[[true,1],[0,0]]") ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}",
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 "," W846_QM(W846_E2, ",\"b\":[[1,\"3\"],[0,0]]") ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}",
        "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 "," W846_QM(W846_E2, ",\"b\":[1,3]") ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}",
    };
    static const char good[] = "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 ","
                               W846_QM(W846_E2, ",\"b\":[[1,3],[2,2]]") ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}";
    static const char old[] = "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 "," W846_QM(W846_E2, "")
                              ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}";
    static const char seven[] = "{\"t\":\"menu_info\",\"v\":1,\"lobbies\":{" W846_SL0 ","
                                W846_QM("[[\"Hawk\",1,1,10,0,1,4],[\"Lynx\",2,4,10,2,2]]", "")
                                ",\"cr\":{\"n\":0,\"open\":0,\"w\":0,\"e\":[]}}}";
    lmi_info mi;
    int i, ok;
    for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++)
        CHECKF(!lmi_parse(bad[i], bad[i] + strlen(bad[i]), &mi), "W846: kaputter Bot-Block %d -> Antwort verworfen", i);
    ok = lmi_parse(good, good + strlen(good), &mi);
    CHECK(ok && mi.b[1].ne == 2 && mi.b[1].e[0].bh == 1 && mi.b[1].e[0].bo == 3 && lmi_entry_bots(&mi.b[1].e[0]) == 4,
          "W846: Bot-Paare je Eintrag gelesen (Hawk: 1 + 3 Bots)");
    CHECK(ok && mi.b[1].e[1].bh == 2 && lmi_entry_bots(&mi.b[1].e[1]) == 0,
          "W846: laufendes Match zeigt keine Bot-Marke (niemand kann einen Platz nehmen)");
    ok = lmi_parse(old, old + strlen(old), &mi);
    CHECK(ok && mi.b[1].e[0].bh == 0 && mi.b[1].e[0].bo == 0 && lmi_entry_bots(&mi.b[1].e[0]) == 0,
          "W846: alter Dienst ohne \"b\" -> gueltig, keine Bots");
    CHECK(!lmi_parse(seven, seven + strlen(seven), &mi),
          "W846: Eintraege bleiben genau 6 Felder (darum Bots als eigener Block - alte Clients verwerfen 7 Felder)");
    CHECK(lmi_entry_bots(NULL) == 0, "W846: ohne Eintrag 0");
}
#undef W846_SL0
#undef W846_QM
#undef W846_E2

/* Transport: Host einer Match-Session meldet die Bot-Plaetze. */
static void w846_tun_tests(void)
{
    locnet G;
    loctun_cfg c;
    static char out[16384];
    char line[256];
    int id;
    SetEnvironmentVariableA("SB_STEELNET_SPKI", NULL);
    if (!locnet_init(&G, "127.0.0.70", 49710, "none", 10, lg)) {
        CHECK(0, "W846: Instanz startet");
        return;
    }
    loctun_cfg_default(&c);
    c.port = 49846;
    c.proxy_base = 49850;
    c.allow_public = 1;
    c.live = 1;
    strcpy_s(c.lobby, sizeof c.lobby, "127.0.0.1:44995");
    strcpy_s(c.pilot, sizeof c.pilot, "BotHost");
    G.tun = loctun_start(&c, &G, NULL, lg);
    if (!G.tun) {
        CHECK(0, "W846: Transport startet");
        locnet_shutdown(&G);
        return;
    }
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    loctun_live_mode(G.tun, 1);
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    InterlockedExchange(&G.pub_bot_sides, lvb_pack(1, 2, 3));
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    CHECK(!strstr(out, "bot_slots"), "W846: ohne eigene Session keine Meldung");
    id = loctun_live_send(G.tun, "{\"t\":\"live_create\",\"lv\":1,\"kind\":\"match\",\"slots\":[9,1,0,0],\"attrs\":[[1,0]]}", 1);
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE,
                "{\"t\":\"live_session\",\"sid\":\"8011223344556677\",\"key\":\"00112233445566778899aabbccddeeff\","
                "\"lobby_id\":5,\"kind\":\"match\",\"ref\":\"lv%d\"}", id);
    /* wie der Dienst: erst lobby_state (Mitglieder), dann die Antwort live_session */
    loctun_test_line(G.tun, 9, "{\"t\":\"lobby_state\",\"lobby\":{\"id\":5,\"members\":[{\"client_id\":9,\"host\":true}]}}",
                     out, sizeof out);
    loctun_test_line(G.tun, 9, line, out, sizeof out);
    if (!strstr(out, "bot_slots")) loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    CHECK(strstr(out, "{\"t\":\"live_update\",\"lv\":1,\"sid\":\"8011223344556677\",\"bot_slots\":[2,3],\"ref\":\"lb") != NULL,
          "W846: Host der Match-Session meldet bot_slots [Seite des Hosts, Gegenseite]");
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    CHECK(!strstr(out, "bot_slots"), "W846: unveraendert -> keine zweite Meldung");
    InterlockedExchange(&G.pub_bot_sides, lvb_pack(1, 1, 3)); /* Beitritt ersetzt einen Bot der Hostseite */
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    CHECK(!strstr(out, "bot_slots"), "W846: Aenderung binnen 3 s wartet (Ratengrenze)");
    Sleep(3100);
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    CHECK(strstr(out, "\"bot_slots\":[1,3]") != NULL, "W846: nach 3 s die neue Zahl");
    loctun_test_line(G.tun, 9, "{\"t\":\"error\",\"code\":\"rate_limited\",\"msg\":\"m\",\"ref\":\"lb2\"}", out, sizeof out);
    CHECK(!strstr(out, "lobby_leave") && !strstr(out, "bot_slots"),
          "W846: rate_limited (ref lb) ist kein Lobby-Fehler, kein sofortiger neuer Versuch");
    loctun_test_line(G.tun, 9, "{\"t\":\"error\",\"code\":\"bad_request\",\"msg\":\"m\",\"ref\":\"lb3\"}", out, sizeof out);
    InterlockedExchange(&G.pub_bot_sides, lvb_pack(1, 0, 2));
    Sleep(3100);
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    CHECK(!strstr(out, "bot_slots"), "W846: bad_request -> in dieser Session keine Meldung mehr");
    /* neue Session (Chatraum): nie Bot-Plaetze */
    id = loctun_live_send(G.tun, "{\"t\":\"live_create\",\"lv\":1,\"kind\":\"chat\",\"slots\":[9,1,0,0],\"attrs\":[[19,1]]}", 1);
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE,
                "{\"t\":\"live_session\",\"sid\":\"8011223344556688\",\"key\":\"00112233445566778899aabbccddeeff\","
                "\"lobby_id\":5,\"kind\":\"chat\",\"ref\":\"lv%d\"}", id);
    loctun_test_line(G.tun, 9, line, out, sizeof out);
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    CHECK(!strstr(out, "bot_slots"), "W846: Chatraum-Session meldet keine Bot-Plaetze");
    /* neue Match-Session ohne Bots: nichts (Dienst-Stand 0/0) */
    InterlockedExchange(&G.pub_bot_sides, 0);
    id = loctun_live_send(G.tun, "{\"t\":\"live_create\",\"lv\":1,\"kind\":\"match\",\"slots\":[9,1,0,0],\"attrs\":[[1,0]]}", 1);
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    _snprintf_s(line, sizeof line, _TRUNCATE,
                "{\"t\":\"live_session\",\"sid\":\"8011223344556699\",\"key\":\"00112233445566778899aabbccddeeff\","
                "\"lobby_id\":5,\"kind\":\"match\",\"ref\":\"lv%d\"}", id);
    loctun_test_line(G.tun, 9, line, out, sizeof out);
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    CHECK(!strstr(out, "bot_slots"), "W846: neue Session ohne Bots meldet nichts (bad_request der alten Session vergessen)");
    InterlockedExchange(&G.pub_bot_sides, lvb_pack(1, 0, 5));
    loctun_test_line(G.tun, 9, NULL, out, sizeof out);
    CHECK(strstr(out, "\"sid\":\"8011223344556699\",\"bot_slots\":[0,5]") != NULL,
          "W846: neue Session meldet neu (1 Mensch gegen 5 Bots)");
    loctun_live_mode(G.tun, 0);
    locnet_shutdown(&G);
}

/* W907: kein Sammelaufruf mehr - main ruft w846_rule_tests/w846_menu_tests (rein, auch im Notschalter-Bau) und
 * w846_tun_tests ueber TUN_GROUP (braucht den Transport). */
