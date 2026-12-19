/* w924_itemroll_tests.h - W924 CAMP-ITEM-DROPS (K22) Block 3: item_roll (loc_campext.c lce_item_*). Eingebunden in
 * loc_net_selftest.c (nutzt dessen CHECK). Rahmen byte-gleich mit dem Server (sbcampaign src/gateway_steelbound/ext_tests.rs:
 * w924_item_roll_frames). */
#pragma once
#include "loc_campext.h"

static void w924_itemroll_tests(void)
{
    uint8_t k[LCE_KEY_LEN], pay[LCE_KEY_LEN], fr[LCE_FRAME_MAX];
    int i, n, t = 0, pl = 0, it = 7, tier = 0;
    uint32_t id = 0;
    const uint8_t *p = NULL;
    static const uint8_t hit[] = {1, 0x00, 0x1D, 9}, miss[] = {0, 0xFF, 0xFF, 3};
    static const uint8_t err_unavail[] = {LCE_E_UNAVAIL}, err_ref[] = {LCE_E_REFUSED}, err_rate[] = {LCE_E_RATE};

    /* Anfrage: Typ 0x05, Nutzlast = der Schluessel (wie lobby_key); Server-Rahmen gleich */
    for (i = 0; i < LCE_KEY_LEN; i++) k[i] = 9;
    n = lce_key_build(k, pay, sizeof pay);
    n = n > 0 ? lce_frame_build(LCE_T_ITEM, 42, pay, n, fr, sizeof fr) : -1;
    CHECK(n == 12 + LCE_KEY_LEN && memcmp(fr, "SBXF", 4) == 0 && fr[4] == 1 && fr[5] == 0x05 && fr[9] == 42 && fr[11] == 16,
          "W924: item_roll-Rahmen (Typ 0x05, Schluessel als Nutzlast)");
    CHECK(lce_frame_parse(fr, n, &t, &id, &p, &pl) > 0 && t == LCE_T_ITEM && id == 42 && pl == LCE_KEY_LEN,
          "W924: item_roll-Rahmen lesbar");
    /* Antwort lesen */
    CHECK(lce_item_resp_parse(hit, 4, &it, &tier) == 1 && it == 0x1D && tier == 9, "W924: Antwort Treffer Item 29 Stufe 9");
    CHECK(lce_item_resp_parse(miss, 4, &it, &tier) == 1 && it == -1 && tier == 3, "W924: Antwort kein Treffer");
    {
        static const uint8_t b1[] = {1, 0, 30, 1}, b2[] = {1, 0xFF, 0xFF, 1}, b3[] = {0, 0, 1, 1}, b4[] = {2, 0, 1, 1},
                             b5[] = {1, 0, 1, 1, 0};
        CHECK(!lce_item_resp_parse(b1, 4, &it, &tier) && !lce_item_resp_parse(b2, 4, &it, &tier) &&
                  !lce_item_resp_parse(b3, 4, &it, &tier) && !lce_item_resp_parse(b4, 4, &it, &tier) &&
                  !lce_item_resp_parse(b5, 5, &it, &tier) && !lce_item_resp_parse(b5, 3, &it, &tier) &&
                  !lce_item_resp_parse(NULL, 4, &it, &tier),
              "W924: kaputte Antworten abgelehnt (Item 30, Treffer ohne Item, Item ohne Treffer, Flag 2, Laenge)");
    }
    /* Urteil: Antwort fertig, Fehler endgueltig/nochmal */
    CHECK(lce_item_verdict(LCE_T_ITEM_RESP, hit, 4) == LCE_KV_DONE && lce_item_verdict(LCE_T_ITEM_RESP, hit, 3) == LCE_KV_RETRY &&
              lce_item_verdict(LCE_T_KEY_ACK, hit, 1) == LCE_KV_RETRY,
          "W924: item_roll_resp fertig, fremde/kaputte Antwort nochmal");
    CHECK(lce_item_verdict(LCE_T_ERROR, err_unavail, 1) == LCE_KV_GIVEUP && lce_item_verdict(LCE_T_ERROR, err_ref, 1) == LCE_KV_GIVEUP &&
              lce_item_verdict(LCE_T_ERROR, err_rate, 1) == LCE_KV_RATE,
          "W924: unavailable (Server ohne Item-Drops) und refused endgueltig, rate_limited mit Abstand");
    {   /* Nachtrag 5 (Review W932 M1): Wurf erst am Missionsende (Flag nach 0 gesetzt) oder wenn die Abrechnung wartet */
        int seen = 0;
        CHECK(!lce_item_end_go(0, &seen, 1, 1) && !lce_item_end_go(1, NULL, 1, 1), "W924 N5: ohne angenommenen Schluessel nie");
        CHECK(!lce_item_end_go(1, &seen, 7, 0) && !seen, "W924 N5: Flag der vorigen Mission noch gesetzt -> warten");
        CHECK(!lce_item_end_go(1, &seen, 0, 0) && seen, "W924 N5: in der Mission (Flag 0) -> gemerkt, noch nicht");
        CHECK(lce_item_end_go(1, &seen, 1, 0), "W924 N5: Missionsende (Flag gesetzt nach 0) -> anfragen");
        seen = 0;
        CHECK(lce_item_end_go(1, &seen, 3, 1), "W924 N5: Abrechnung wartet -> sofort anfragen (Flag nie 0 gesehen)");
        CHECK(LCE_ITEM_WAIT_MS >= 1000u && LCE_ITEM_WAIT_MS <= 3000u, "W924 N5: Wartegrenze der Abrechnung 1..3 s");
    }
    /* Buchung: nur Server-Treffer + eigener Sieg (Code 0/1) */
    CHECK(lce_item_own(1, 15, 1) == 15 && lce_item_own(1, 0, 0) == 0, "W924: Treffer + Sieg -> Server-Item");
    CHECK(lce_item_own(1, 15, 3) == -1 && lce_item_own(1, 15, 9) == -1 && lce_item_own(1, 15, 2) == -1,
          "W924: Treffer ohne Sieg (Niederlage, ungueltig, Unentschieden) -> nichts");
    CHECK(lce_item_own(0, -1, 1) == -1 && lce_item_own(-1, 15, 1) == -1 && lce_item_own(1, 30, 1) == -1 && lce_item_own(1, -1, 1) == -1,
          "W924: kein Treffer / kein Serverentscheid / Item ausserhalb -> nichts");
    /* I8: Namen fuer die Drop-Meldung (wie docs/loc/LOC_ITEMS.tsv und Launcher lcp_item_name) */
    CHECK(strcmp(lce_item_name(0), "Adv. Balancer Lv1") == 0 && strcmp(lce_item_name(15), "Supply Battalion Lv1") == 0 &&
              strcmp(lce_item_name(26), "Goddess of War") == 0 && strcmp(lce_item_name(29), "Surveillance System") == 0,
          "W924 I8: Item-Namen nach Index");
    CHECK(lce_item_name(-1)[0] == 0 && lce_item_name(30)[0] == 0, "W924 I8: Index ausserhalb -> leerer Name");
    {
        int all = 1;
        for (i = 0; i < LCE_ITEMS; i++) all &= lce_item_name(i)[0] != 0 && strlen(lce_item_name(i)) < 39;
        CHECK(all, "W924 I8: alle 30 Namen vorhanden und kuerzer als der Meldungspuffer");
    }
    {   /* Meldungszeilen: Wide-%s = Name, %d = Bestand (Formate wie en.lang/de.lang loc.item_drop_t/_d) */
        wchar_t t1[200], t2[400], s1[8], s2[8];
        CHECK(lce_item_note(15, 2, L"Item drop: %s", L"Original campaign drop - you now hold %d. It stays.", t1, 200, t2, 400) &&
                  wcscmp(t1, L"Item drop: Supply Battalion Lv1") == 0 &&
                  wcscmp(t2, L"Original campaign drop - you now hold 2. It stays.") == 0,
              "W924 I8: Drop-Meldung EN (Name, Bestand)");
        CHECK(lce_item_note(25, 1, L"Item-Drop: %s",
                            L"Originaler Kampagnen-Drop \x2013 du hast jetzt %d. Bleibt \xFC" L"ber Runden hinweg beim Piloten und "
                            L"ist innerhalb deiner Seite handelbar.", t1, 200, t2, 400) &&
                  wcscmp(t1, L"Item-Drop: General's Inspection") == 0 && wcsstr(t2, L"jetzt 1.") && wcsstr(t2, L"handelbar."),
              "W924 I8: Drop-Meldung DE (lange Zeile ungekuerzt)");
        CHECK(lce_item_note(0, 1, L"Item drop: %s", NULL, s1, 8, s2, 8) && wcslen(s1) == 7 && s2[0] == 0,
              "W924 I8: Kuerzung auf den Puffer, ohne zweite Zeile");
        CHECK(!lce_item_note(30, 1, L"%s", L"%d", t1, 200, t2, 400) && !lce_item_note(3, 1, L"", L"%d", t1, 200, t2, 400) &&
                  t1[0] == 0,
              "W924 I8: unbekanntes Item / fehlendes Format -> keine Meldung");
    }
}
