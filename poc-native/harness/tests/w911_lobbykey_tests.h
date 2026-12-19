/* w911_lobbykey_tests.h - W911 CAMP-LOBBYKEY: Selbsttest Lobby-Schluessel (loc_rule.c lmk_*, loc_campext.c lce_key_build).
 * Eingebunden in loc_net_selftest.c (nutzt dessen CHECK/CHECKF). Rahmen byte-gleich mit dem Server
 * (sbcampaign src/campaign_core/w911_tests.rs: w911_lobby_key_frame). */
#pragma once
#include "loc_rule.h"
#include "loc_campext.h"
#include "loc_camp.h" /* W920: LOCCAMP_ST_* */

static void w911_key(uint8_t k[LMK_KEY_LEN], uint8_t seed)
{
    int i;
    for (i = 0; i < LMK_KEY_LEN; i++) k[i] = (uint8_t)(seed + 17 * i);
}

static void w911_lobbykey_tests(void)
{
    uint8_t a[LMK_KEY_LEN], b[LMK_KEY_LEN], z[LMK_KEY_LEN], got[LMK_KEY_LEN], pkt[LMK_PKT_LEN + 4], bad[LMK_PKT_LEN];
    uint8_t pay[LCE_KEY_LEN + 4], fr[LCE_FRAME_MAX];
    const uint32_t host = 0x0A000001u, other = 0x0A000002u;
    lmk_t t;
    lmk_mission m, h;
    int i, n, ty = 0, pl = 0, ok;
    uint32_t id = 0;
    const uint8_t *p = NULL;

    w911_key(a, 1);
    w911_key(b, 99);
    memset(z, 0, sizeof z);

    /* Paket: Aufbau, strenge Pruefung */
    n = lmk_build(pkt, (int)sizeof pkt, a);
    CHECK(n == LMK_PKT_LEN && memcmp(pkt, "SBMK", 4) == 0 && pkt[4] == 1 && !pkt[5] && !pkt[6] && !pkt[7] &&
              memcmp(pkt + 8, a, LMK_KEY_LEN) == 0,
          "W911 SBMK: 24 Byte, Magie, Version 1, Reserve 0, Schluessel");
    CHECK(lmk_parse(pkt, LMK_PKT_LEN, got) == 1 && memcmp(got, a, LMK_KEY_LEN) == 0, "W911 SBMK: Rundweg");
    CHECK(lmk_build(pkt, (int)sizeof pkt, z) == 0 && lmk_build(pkt, LMK_PKT_LEN - 1, a) == 0,
          "W911 SBMK: Null-Schluessel bzw. zu kleiner Puffer -> 0");
    n = lmk_build(pkt, (int)sizeof pkt, a);
    ok = 1;
    for (i = 0; i < 8; i++) { /* jedes Kopfbyte verfaelscht -> verworfen */
        memcpy(bad, pkt, LMK_PKT_LEN);
        bad[i] ^= 0x40u;
        if (lmk_parse(bad, LMK_PKT_LEN, got)) ok = 0;
    }
    memcpy(bad, pkt, LMK_PKT_LEN);
    memset(bad + 8, 0, LMK_KEY_LEN);
    CHECK(ok && !lmk_parse(bad, LMK_PKT_LEN, got) && !lmk_parse(pkt, LMK_PKT_LEN - 1, got) &&
              !lmk_parse(pkt, LMK_PKT_LEN + 1, got) && !lmk_parse(NULL, LMK_PKT_LEN, got),
          "W911 SBMK: Kopf/Reserve, Null-Schluessel und Laenge != 24 verworfen");

    /* Empfang: ein Eintrag je Adresse, ungueltig gezaehlt */
    memset(&t, 0, sizeof t);
    CHECK(lmk_rx(&t, 1000, other, pkt, LMK_PKT_LEN) == 1 && lmk_rx(&t, 1000, host, bad, LMK_PKT_LEN) == -1 &&
              lmk_rx(&t, 1000, 0, pkt, LMK_PKT_LEN) == -1 && t.rx_ok == 1 && t.rx_bad == 2,
          "W911 SBMK: Empfang zaehlt gueltig/ungueltig, Adresse 0 verworfen");

    /* Beitretender: nur die Host-Adresse, nur frisch, einmal je Mission */
    memset(&m, 0, sizeof m);
    CHECK(lmk_mission_join(&m, &t, 1000, host) == 0 && !m.have, "W911: Schluessel eines anderen Mitspielers nie uebernommen");
    n = lmk_build(pkt, (int)sizeof pkt, b);
    (void)lmk_rx(&t, 1000, host, pkt, n);
    CHECK(lmk_mission_join(&m, &t, 1000 + LMK_FRESH_MS + 1, host) == 0 && !m.have, "W911: veraltetes SBMK des Hosts nicht");
    CHECK(lmk_mission_join(&m, &t, 1200, host) == 1 && m.have && memcmp(m.key, b, LMK_KEY_LEN) == 0,
          "W911: frisches SBMK des Hosts uebernommen");
    n = lmk_build(pkt, (int)sizeof pkt, a);
    (void)lmk_rx(&t, 1400, host, pkt, n);
    CHECK(lmk_mission_join(&m, &t, 1400, host) == 0 && memcmp(m.key, b, LMK_KEY_LEN) == 0,
          "W911: in der Mission bleibt der erste Schluessel");

    /* Missionsende: naechste Mission nimmt nie den Schluessel der vorigen (verspaetetes Paket) */
    lmk_mission_end(&m, &t, host);
    CHECK(!m.have && m.prev_ok && memcmp(m.prev, b, LMK_KEY_LEN) == 0, "W911: Missionsende merkt den vorigen Schluessel");
    n = lmk_build(pkt, (int)sizeof pkt, b);
    (void)lmk_rx(&t, 5000, host, pkt, n);
    CHECK(lmk_mission_join(&m, &t, 5000, host) == 0 && !m.have, "W911: Revanche - alter Schluessel des Hosts abgelehnt");
    n = lmk_build(pkt, (int)sizeof pkt, a);
    (void)lmk_rx(&t, 5200, host, pkt, n);
    CHECK(lmk_mission_join(&m, &t, 5200, host) == 1 && memcmp(m.key, a, LMK_KEY_LEN) == 0,
          "W911: Revanche - neuer Schluessel des Hosts");

    /* Host: Zufall wird Schluessel; Null bzw. gleich dem vorigen -> veraendert */
    memset(&h, 0, sizeof h);
    lmk_mission_host(&h, b);
    CHECK(h.have && memcmp(h.key, b, LMK_KEY_LEN) == 0, "W911: Host nimmt den Zufall als Schluessel");
    lmk_mission_end(&h, NULL, 0);
    lmk_mission_host(&h, b);
    CHECK(h.have && lmk_key_ok(h.key) && memcmp(h.key, b, LMK_KEY_LEN) != 0, "W911: Host nie zweimal derselbe Schluessel");
    lmk_mission_end(&h, NULL, 0);
    lmk_mission_host(&h, z);
    CHECK(h.have && lmk_key_ok(h.key), "W911: Host nie Null-Schluessel");

    /* Tabelle voll: alte Eintraege werden ersetzt, frische nicht verdraengt */
    memset(&t, 0, sizeof t);
    n = lmk_build(pkt, (int)sizeof pkt, a);
    for (i = 0; i < LRU_MAXPEER; i++) (void)lmk_rx(&t, 100, 0x0B000000u + (uint32_t)i, pkt, n);
    CHECK(lmk_rx(&t, 200, host, pkt, n) == -1 && t.rx_full == 1, "W911 SBMK: volle Tabelle frischer Absender -> verworfen");
    CHECK(lmk_rx(&t, 100 + LMK_FRESH_MS + 1, host, pkt, n) == 1, "W911 SBMK: veralteter Eintrag wird ersetzt");

    /* Erweiterungsrahmen lobby_key (Typ 0x04, 16 Byte) und Bestaetigung 0x84 */
    n = lce_key_build(a, pay, (int)sizeof pay);
    CHECK(n == LCE_KEY_LEN && memcmp(pay, a, LCE_KEY_LEN) == 0, "W911 lobby_key: Nutzlast = Schluessel");
    CHECK(lce_key_build(z, pay, (int)sizeof pay) == -1 && lce_key_build(a, pay, LCE_KEY_LEN - 1) == -1,
          "W911 lobby_key: Null-Schluessel bzw. Puffer zu klein -> -1");
    n = lce_frame_build(LCE_T_KEY, 7, a, LCE_KEY_LEN, fr, (int)sizeof fr);
    CHECK(n == LCE_HEAD + LCE_KEY_LEN && fr[4] == 1 && fr[5] == 0x04 && fr[10] == 0 && fr[11] == 16 &&
              lce_frame_parse(fr, n, &ty, &id, &p, &pl) == n && ty == LCE_T_KEY && id == 7 && pl == LCE_KEY_LEN,
          "W911 lobby_key: Rahmen Typ 0x04, Laenge 16");
    {
        uint8_t ack0[1] = {0}, ack1[1] = {1}, ack2[1] = {2};
        n = lce_frame_build(LCE_T_KEY_ACK, 7, ack0, 1, fr, (int)sizeof fr);
        CHECK(n > 0 && lce_frame_parse(fr, n, &ty, &id, &p, &pl) == n && ty == LCE_T_KEY_ACK && lce_ack_parse(p, pl) == 0 &&
                  lce_ack_parse(ack1, 1) == 1 && lce_ack_parse(ack2, 1) == -1,
              "W911 lobby_key_ack: 0 gespeichert, 1 nicht genutzt, sonst kaputt");
    }
}

/* W920 LOBBYKEY-HARDEN: Modell der Meldung (wie loc_campbots.c lcb_key_tick, nur mit den reinen Entscheidungen):
 * Antworten der Reihe nach (resp[i] = Rahmentyp, err[i] = Fehlercode), Bruecke immer bereit. Rueckgabe: Zahl der
 * abgeschickten Versuche bis "gemeldet" (> 0), -Versuche bei Aufgeben; *span = Zeit vom ersten bis zum letzten Versuch. */
static int w920_model(const int *resp, const int *err, int nresp, uint32_t *span)
{
    int tries = 0, rate = 0, i = 0;
    uint32_t now = 1000u, t_try = 0, first = 0;
    for (;;) {
        int v;
        uint8_t pay[1];
        if (tries && now - t_try < lce_key_delay(tries, rate)) {
            now += 100u;
            continue;
        }
        if (tries >= LCE_KEY_TRIES) break;
        tries++;
        t_try = now;
        if (!first) first = now;
        if (span) *span = now - first;
        if (i >= nresp) return -tries;
        pay[0] = (uint8_t)err[i];
        v = lce_key_verdict(resp[i], pay, 1);
        i++;
        if (v == LCE_KV_DONE) return tries;
        if (v == LCE_KV_GIVEUP) return -tries;
        rate = v == LCE_KV_RATE;
    }
    return -tries;
}

/* W920 Nachtrag 1: Modell Schluessel <-> Mission (wie lcb_key_tick/loc_campbots_mission_start). Schluessel in Mission 1
 * gezogen, Bruecke nicht bereit; Mission 1 endet bei t_end, Mission 2 beginnt bei t_next ohne neuen Schluessel (kein SBMK);
 * die Bruecke wird bei t_ready bereit. Rueckgabe: Mission, in der der Schluessel gemeldet wurde (0 = nie). */
static int w920_mission_model(uint32_t t_end, uint32_t t_next, uint32_t t_ready)
{
    uint32_t now, cur = 1u, key_mis = 1u, t_set = 1000u;
    int pending = 1;
    (void)t_end; /* Missionsende allein aendert nichts (Ergebnis faellt dorthin) */
    for (now = 1000u; now < 1000u + 2u * LCE_KEY_BRIDGE_MS && pending; now += 500u) {
        int go;
        if (now >= t_next) cur = 2u;
        if (lce_key_stale(key_mis, cur)) return 0; /* lcb_key_drop_stale */
        go = lce_key_bridge(now >= t_ready ? LOCCAMP_ST_READY : LOCCAMP_ST_PENDING, 1, now - t_set);
        if (go < 0) return 0;
        if (go > 0) return (int)cur;
    }
    return 0;
}

static void w920_lobbykey_tests(void)
{
    uint8_t a[LMK_KEY_LEN], b[LMK_KEY_LEN], pkt[LMK_PKT_LEN];
    const uint32_t host = 0x0A000001u;
    lmk_t t;
    lmk_mission m;
    int n, ok, i;
    uint32_t span = 0;

    w911_key(a, 3);
    w911_key(b, 77);

    /* SOLL 1: Einordnung der Antworten (Codes aus dem Protokoll: 1 malformed, 2 unknown_type, 3 rate_limited,
     * 4 unavailable, 5 refused) */
    {
        uint8_t c[1];
        c[0] = 0;
        ok = lce_key_verdict(LCE_T_KEY_ACK, c, 1) == LCE_KV_DONE;
        c[0] = 1;
        ok = ok && lce_key_verdict(LCE_T_KEY_ACK, c, 1) == LCE_KV_DONE;
        c[0] = 2;
        ok = ok && lce_key_verdict(LCE_T_KEY_ACK, c, 1) == LCE_KV_RETRY;
        CHECK(ok, "W920 lobby_key: Bestaetigung 0/1 = gemeldet, kaputte Bestaetigung = nochmal");
        c[0] = LCE_E_RATE;
        ok = lce_key_verdict(LCE_T_ERROR, c, 1) == LCE_KV_RATE;
        c[0] = LCE_E_UNAVAIL;
        ok = ok && lce_key_verdict(LCE_T_ERROR, c, 1) == LCE_KV_RETRY;
        CHECK(ok, "W920 lobby_key: rate_limited (3) und unavailable (4) sind voruebergehend");
        c[0] = LCE_E_MALFORMED;
        ok = lce_key_verdict(LCE_T_ERROR, c, 1) == LCE_KV_GIVEUP;
        c[0] = LCE_E_UNKNOWN;
        ok = ok && lce_key_verdict(LCE_T_ERROR, c, 1) == LCE_KV_GIVEUP;
        c[0] = LCE_E_REFUSED;
        ok = ok && lce_key_verdict(LCE_T_ERROR, c, 1) == LCE_KV_GIVEUP;
        CHECK(ok && LCE_E_MALFORMED == 1 && LCE_E_UNKNOWN == 2 && LCE_E_REFUSED == 5,
              "W920 lobby_key: malformed (1), unknown_type (2), refused (5) sind endgueltig");
        c[0] = 9;
        ok = lce_key_verdict(LCE_T_ERROR, c, 1) == LCE_KV_RETRY && lce_key_verdict(LCE_T_ERROR, NULL, 0) == LCE_KV_RETRY &&
             lce_key_verdict(LCE_T_COUNTS_RESP, c, 1) == LCE_KV_RETRY;
        CHECK(ok, "W920 lobby_key: kaputter Fehlerrahmen bzw. fremder Typ = nochmal (endlich)");
    }

    /* Backoff: verdoppelt, gedeckelt, nach rate_limited mindestens das Server-Nachfuellen */
    ok = lce_key_delay(1, 0) == LCE_KEY_RETRY_MS && lce_key_delay(2, 0) == 2u * LCE_KEY_RETRY_MS &&
         lce_key_delay(1000, 0) == LCE_KEY_BACKOFF_MAX_MS && lce_key_delay(0, 0) == LCE_KEY_RETRY_MS;
    for (i = 1; i < 64; i++)
        if (lce_key_delay(i + 1, 0) < lce_key_delay(i, 0) || lce_key_delay(i, 1) < LCE_KEY_RATE_MS) ok = 0;
    CHECK(ok, "W920 lobby_key: Backoff verdoppelt, Deckel 60 s, nach rate_limited >= 60 s");

    /* Modell: voruebergehend -> wiederholen bis gemeldet; endgueltig -> sofort aufgeben; nie endlos */
    {
        const int r1[] = {LCE_T_ERROR, LCE_T_ERROR, LCE_T_KEY_ACK}, e1[] = {LCE_E_RATE, LCE_E_UNAVAIL, 0};
        const int r2[] = {LCE_T_ERROR, LCE_T_KEY_ACK}, e2[] = {LCE_E_REFUSED, 0};
        const int r3[] = {LCE_T_ERROR, LCE_T_ERROR, LCE_T_ERROR, LCE_T_ERROR, LCE_T_ERROR, LCE_T_ERROR, LCE_T_ERROR, LCE_T_ERROR};
        const int e3[] = {LCE_E_UNAVAIL, LCE_E_RATE, LCE_E_UNAVAIL, LCE_E_RATE, LCE_E_UNAVAIL, LCE_E_RATE, LCE_E_UNAVAIL, LCE_E_RATE};
        const int r4[] = {LCE_T_ERROR, LCE_T_ERROR}, e4[] = {LCE_E_UNAVAIL, LCE_E_MALFORMED};
        n = w920_model(r1, e1, 3, &span);
        CHECK(n == 3 && span >= LCE_KEY_RATE_MS, "W920 lobby_key: rate_limited + unavailable -> neuer Versuch, gemeldet im 3.");
        n = w920_model(r2, e2, 2, NULL);
        CHECK(n == -1, "W920 lobby_key: refused -> sofort aufgegeben, kein zweiter Versuch");
        n = w920_model(r4, e4, 2, NULL);
        CHECK(n == -2, "W920 lobby_key: unavailable, dann malformed -> nach dem 2. Versuch aufgegeben");
        n = w920_model(r3, e3, 8, &span);
        CHECK(n == -LCE_KEY_TRIES && span < 10u * 60000u,
              "W920 lobby_key: dauernd voruebergehend -> endlich (LCE_KEY_TRIES Versuche, unter 10 min)");
    }

    /* SOLL 2: Bruecke anfangs nicht bereit -> warten (Frist), aufgeben nur ohne Kampagnenkanal */
    ok = lce_key_bridge(LOCCAMP_ST_READY, 1, 0) == 1 && lce_key_bridge(LOCCAMP_ST_READY, 0, 0) == 1 &&
         lce_key_bridge(LOCCAMP_ST_PENDING, 1, 0) == 0 && lce_key_bridge(LOCCAMP_ST_DOWN, 1, 0) == 0 &&
         lce_key_bridge(LOCCAMP_ST_DOWN, 1, LCE_KEY_BRIDGE_MS - 1u) == 0 &&
         lce_key_bridge(LOCCAMP_ST_PENDING, 1, LCE_KEY_BRIDGE_MS - 1u) == 0;
    CHECK(ok, "W920 lobby_key: Bruecke PENDING/DOWN in der Kampagne -> warten statt verwerfen, bereit -> schicken");
    ok = lce_key_bridge(LOCCAMP_ST_OFF, 1, 0) == -1 && lce_key_bridge(LOCCAMP_ST_PENDING, 0, 0) == -1 &&
         lce_key_bridge(LOCCAMP_ST_DOWN, 0, 0) == -1 && lce_key_bridge(LOCCAMP_ST_DOWN, 1, LCE_KEY_BRIDGE_MS) == -1;
    CHECK(ok, "W920 lobby_key: Bruecke aus bzw. System Link/Free Play -> sofort aufgeben; Frist abgelaufen -> aufgeben");
    CHECK(LCE_KEY_BRIDGE_MS >= 2u * 60000u, "W920 lobby_key: Frist deckt mindestens zwei Neupruefungen der Bruecke (60 s)");

    /* Nachtrag 1: Schluessel gehoert zu seiner Mission */
    CHECK(!lce_key_stale(1u, 1u) && lce_key_stale(1u, 2u) && lce_key_stale(0xFFFFFFFFu, 0u),
          "W920 Nachtrag 1: Schluessel gilt nur in seiner Mission (auch ueber den Zaehlerueberlauf)");
    CHECK(w920_mission_model(200000u, 400000u, 600000u) == 0,
          "W920 Nachtrag 1: Bruecke in Mission N nicht bereit, Missionswechsel ohne SBMK -> Schluessel N nicht in N+1 gemeldet");
    CHECK(w920_mission_model(200000u, 400000u, 100000u) == 1,
          "W920 Nachtrag 1: Bruecke in der Mission bereit -> in Mission N gemeldet");
    CHECK(w920_mission_model(200000u, 400000u, 250000u) == 1,
          "W920 Nachtrag 1: Bruecke erst nach dem Missionsende bereit -> noch gemeldet (vor dem naechsten Start)");

    /* KANN 1: Mission ohne Uebernahme merkt den zuletzt gesehenen Host-Schluessel als "vorig" */
    memset(&t, 0, sizeof t);
    memset(&m, 0, sizeof m);
    n = lmk_build(pkt, (int)sizeof pkt, a);
    (void)lmk_rx(&t, 1000, host, pkt, n);
    lmk_mission_end(&m, &t, host); /* Mission endet, bevor der Beitretende den Schluessel uebernahm */
    CHECK(!m.have && m.prev_ok && memcmp(m.prev, a, LMK_KEY_LEN) == 0,
          "W920: Missionsende ohne Uebernahme merkt den gesehenen Host-Schluessel");
    memset(t.p, 0, sizeof t.p);    /* wie lrn_key_end */
    (void)lmk_rx(&t, 1500, host, pkt, n); /* verspaetetes SBMK der vorigen Mission */
    CHECK(lmk_mission_join(&m, &t, 1500, host) == 0 && !m.have, "W920: verspaetetes SBMK rutscht nicht in die naechste Mission");
    n = lmk_build(pkt, (int)sizeof pkt, b);
    (void)lmk_rx(&t, 1700, host, pkt, n);
    CHECK(lmk_mission_join(&m, &t, 1700, host) == 1 && memcmp(m.key, b, LMK_KEY_LEN) == 0,
          "W920: neuer Schluessel des Hosts wird danach uebernommen");
    lmk_mission_end(&m, &t, host);
    CHECK(m.prev_ok && memcmp(m.prev, b, LMK_KEY_LEN) == 0, "W920: mit Uebernahme bleibt der uebernommene Schluessel vorig");
    memset(&m, 0, sizeof m);
    memset(&t, 0, sizeof t);
    lmk_mission_end(&m, &t, host);
    lmk_mission_end(&m, NULL, 0);
    CHECK(!m.prev_ok && !m.have, "W920: ohne gesehenen Host-Schluessel bleibt vorig leer");
}
