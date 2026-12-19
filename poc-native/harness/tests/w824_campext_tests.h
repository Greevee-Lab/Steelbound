/* w824_campext_tests.h - W824 KAMP-K04/K31/K32/K33: Selbsttest des Erweiterungskanals im Client (loc_campext.c).
 * Eingebunden in loc_net_selftest.c (nutzt dessen CHECK/CHECKF). Vektoren byte-gleich mit dem Server
 * (sbcampaign src/gateway_steelbound/ext_tests.rs: frame_round_trip_and_layout). */
#pragma once
#include "loc_campext.h"
#include "loc_botload.h"

static void w824_lobby(lce_plan_req *r)
{
    memset(r, 0, sizeof *r);
    r->turn = 6;
    r->map = 2;
    r->s[0].faction = LCE_F_PRF;
    r->s[0].bot_slots = 2;
    r->s[0].nh = 1;
    r->s[0].h[0].account = 13500001u;
    r->s[0].h[0].vt = 18;
    r->s[1].faction = LCE_F_HSD;
    r->s[1].bot_slots = 3;
}

static uint32_t s_w824_rng = 0x5EED0824u;
static uint32_t w824_rand(void)
{
    s_w824_rng ^= s_w824_rng << 13;
    s_w824_rng ^= s_w824_rng >> 17;
    s_w824_rng ^= s_w824_rng << 5;
    return s_w824_rng;
}

static void w824_campext_tests(void)
{
    uint8_t b[LCE_FRAME_MAX + 64], p[LCE_MAX_PAYLOAD + 64], q[LCE_MAX_PAYLOAD + 64];
    lce_plan_req r, r2;
    lce_plan pl, pl2;
    lce_result res, res2;
    lce_counts c, c2;
    lbr_roster ros;
    const uint8_t *pp;
    int n, m, t, plen, i, k, ok;
    uint32_t id;
    char txt[64];

    /* Rahmen: Layout byte-gleich mit dem Server */
    n = lce_frame_build(LCE_T_COUNTS_REQ, 0xA1B2C3D4u, NULL, 0, b, sizeof b);
    CHECK(n == 12 && memcmp(b, "SBXF\x01\x03\xA1\xB2\xC3\xD4\x00\x00", 12) == 0, "W824: Rahmen-Layout wie der Server");
    p[0] = 1;
    n = lce_frame_build(LCE_T_RESULT_ACK, 7, p, 1, b, sizeof b);
    CHECK(lce_frame_parse(b, n, &t, &id, &pp, &plen) == n && t == LCE_T_RESULT_ACK && id == 7 && plen == 1 && pp[0] == 1,
          "W824: Rahmen hin und zurueck");
    CHECK(lce_frame_parse(b, 11, &t, &id, &pp, &plen) == 0 && lce_frame_parse(b, 12, &t, &id, &pp, &plen) == 0,
          "W824: unvollstaendiger Kopf/Nutzlast = 0");
    memcpy(q, b, (size_t)n);
    q[0] = 'X';
    CHECK(lce_frame_parse(q, 1, NULL, NULL, NULL, NULL) == -1, "W824: falsche Magie schon am ersten Byte");
    /* K32: Missionsende-Code -> Sieger relativ zum Host (LOC_BOOT §105), Abbruch/eigener Abgang ohne Meldung */
    CHECK(lce_winner_of_code(1, 0, 0, 0) == LCE_WIN_SIDE0 && lce_winner_of_code(3, 0, 0, 0) == LCE_WIN_SIDE0 &&
              lce_winner_of_code(2, 0, 0, 0) == LCE_WIN_SIDE1 && lce_winner_of_code(4, 0, 0, 0) == LCE_WIN_SIDE1,
          "W824 K32: Host auf Spielseite 0 - Codes 1/3 Sieg, 2/4 Niederlage");
    CHECK(lce_winner_of_code(1, 1, 0, 0) == LCE_WIN_SIDE1 && lce_winner_of_code(3, 1, 0, 0) == LCE_WIN_SIDE1 &&
              lce_winner_of_code(2, 1, 0, 0) == LCE_WIN_SIDE0 && lce_winner_of_code(4, 1, 0, 0) == LCE_WIN_SIDE0,
          "W824 K32: Host auf Spielseite 1 - Seiten getauscht");
    CHECK(lce_winner_of_code(1, 0, 0, 900) == LCE_WIN_SIDE0 && lce_winner_of_code(2, 1, 900, 0) == LCE_WIN_SIDE0 &&
              lce_winner_of_code(5, 0, 900, 0) == LCE_WIN_DRAW,
          "W849 K32: Codes 1-5 ohne Punkte (Ende durch Zerstoerung/Unentschieden entscheidet)");
    /* W849 (RE W848 §1.1, FUN_000F3200): Zeitende (Code 6) nach Seitenpunkten [0x306A30]/[0x306A34] */
    CHECK(lce_winner_of_code(6, 0, 300, 200) == LCE_WIN_SIDE0 && lce_winner_of_code(6, 0, 200, 300) == LCE_WIN_SIDE1 &&
              lce_winner_of_code(6, 0, 250, 250) == LCE_WIN_DRAW && lce_winner_of_code(6, 0, 0, 0) == LCE_WIN_DRAW,
          "W849 K32: Zeitende, Host Seite 0 - mehr Punkte Sieg, weniger Niederlage, gleich unentschieden");
    CHECK(lce_winner_of_code(6, 1, 300, 200) == LCE_WIN_SIDE1 && lce_winner_of_code(6, 1, 200, 300) == LCE_WIN_SIDE0 &&
              lce_winner_of_code(6, 1, 250, 250) == LCE_WIN_DRAW,
          "W849 K32: Zeitende, Host Seite 1 - Seiten getauscht");
    CHECK(lce_winner_of_code(6, 0, 1, 0) == LCE_WIN_SIDE0 && lce_winner_of_code(6, 0, -5, 3) == LCE_WIN_SIDE1 &&
              lce_winner_of_code(6, 1, 101, 0) == LCE_WIN_SIDE1,
          "W849 K32: Zeitende - 1 Punkt Vorsprung genuegt (Ergebniscode 1), Vorzeichen wie im Spiel (int)");
    CHECK(lce_winner_of_code(0, 0, 0, 0) < 0 && lce_winner_of_code(7, 0, 0, 0) < 0 && lce_winner_of_code(8, 1, 0, 0) < 0 &&
              lce_winner_of_code(9, 0, 0, 0) < 0 && lce_winner_of_code(10, 1, 0, 0) < 0 &&
              lce_winner_of_code(11, 0, 0, 0) < 0 && lce_winner_of_code(1, 2, 0, 0) < 0 &&
              lce_winner_of_code(6, 2, 5, 0) < 0 && lce_winner_of_code(-1, 0, 0, 0) < 0,
          "W824 K32: Abbruch/eigener Abgang/Rauswurf (7-10), unbekannte Codes und Seiten - keine Meldung");
    memcpy(q, b, (size_t)n);
    q[4] = 3; /* W863: Version 2 ist seit dem Plan v2 gueltig (Fall w863_*) */
    CHECK(lce_frame_parse(q, 5, NULL, NULL, NULL, NULL) == -1, "W824: falsche Version");
    ok = 1;
    for (k = 0; k < 256; k++) {
        int known = k == 1 || k == 2 || k == 3 || k == 4 || k == 5 || k == 0x81 || k == 0x82 || k == 0x83 || k == 0x84 ||
                    k == 0x85 || k == 0xFF; /* W911: 4/0x84, W924: 5/0x85 */
        memcpy(q, b, (size_t)n);
        q[5] = (uint8_t)k;
        if ((lce_frame_parse(q, n, NULL, NULL, NULL, NULL) > 0) != known) ok = 0;
    }
    CHECK(ok, "W824: nur die 11 bekannten Typen (W911: lobby_key 0x04/0x84, W924: item_roll 0x05/0x85)");
    memcpy(q, b, 12);
    q[10] = 0x01;
    q[11] = 0x01; /* 257 */
    CHECK(lce_frame_parse(q, 12, NULL, NULL, NULL, NULL) == -1, "W824: Laenge > 256 schon am Kopf abgelehnt");
    q[10] = 0xFF;
    q[11] = 0xFF;
    CHECK(lce_frame_parse(q, 12, NULL, NULL, NULL, NULL) == -1, "W824: Laenge 65535 abgelehnt");
    CHECK(lce_frame_build(LCE_T_RESULT, 1, p, LCE_MAX_PAYLOAD + 1, b, sizeof b) == -1 &&
              lce_frame_build(0x06, 1, NULL, 0, b, sizeof b) == -1 && lce_frame_build(LCE_T_RESULT, 1, p, 4, b, 15) == -1,
          "W824: Bauen lehnt zu gross/unbekannt/zu kleinen Puffer ab");
    /* nicht verwechselbar: SBXF als Original-Rahmen = Laenge 0x4253 > 0x1400, Original-Rahmen als SBXF = Magie falsch */
    n = lce_frame_build(LCE_T_PLAN_REQ, 0, NULL, 0, b, sizeof b);
    CHECK(loccamp_frame(b, n) == -1, "W824: SBXF-Rahmen ist fuer die Original-Pruefung kaputt (Trennung)");
    {
        static const uint8_t pong[12] = {0, 0, 0x10, 0x20, 0, 0, 0, 0, 0, 0, 0, 0};
        CHECK(lce_frame_parse(pong, 12, NULL, NULL, NULL, NULL) == -1, "W824: Original-Rahmen ist kein SBXF");
    }
    /* Vorspann mit Flag */
    {
        uint8_t tk[200], pre[LOCCAMP_PRE_MAX];
        memset(tk, 0x5A, sizeof tk);
        n = lce_prelude(tk, 200, pre, sizeof pre);
        CHECK(n == 208 && memcmp(pre, "SBGW\x01\x01\x00\xC8", 8) == 0, "W824: Vorspann mit Flag 0x01");
        CHECK(lce_prelude(tk, 10, pre, sizeof pre) == -1, "W824: Vorspann mit zu kurzem Ticket abgelehnt");
    }

    /* bot_plan_req */
    w824_lobby(&r);
    n = lce_plan_req_build(&r, p, sizeof p);
    {
        static const uint8_t v[] = {0, 6, 2, 0, 2, 2, 1, 0x00, 0xCD, 0xFE, 0x61, 0, 18, 1, 3, 0};
        CHECK(n == (int)sizeof v && memcmp(p, v, sizeof v) == 0, "W824: bot_plan_req byte-genau");
    }
    r2 = r;
    r2.s[1].faction = LCE_F_PRF;
    CHECK(!lce_plan_req_valid(&r2), "W824: gleiche Seite zweimal abgelehnt");
    r2 = r;
    r2.s[0].bot_slots = 5;
    CHECK(!lce_plan_req_valid(&r2), "W824: 1 Mensch + 5 Bots > 5 abgelehnt");
    r2 = r;
    r2.s[0].h[0].vt = 32;
    CHECK(!lce_plan_req_valid(&r2), "W824: VT 32 abgelehnt");
    r2 = r;
    r2.s[0].nh = 0;
    CHECK(!lce_plan_req_valid(&r2), "W824: Lobby ohne Menschen abgelehnt");
    r2 = r;
    r2.s[1].nh = 1;
    r2.s[1].h[0].account = 13500001u;
    CHECK(!lce_plan_req_valid(&r2), "W824: gleiches Konto doppelt abgelehnt");
    r2.s[1].h[0].account = 0;
    r2.s[0].nh = 2;
    r2.s[0].bot_slots = 1;
    r2.s[0].h[1].account = 0;
    CHECK(lce_plan_req_valid(&r2), "W824: mehrere Menschen ohne Konto (0) erlaubt");
    r2 = r;
    r2.s[0].faction = 4;
    CHECK(!lce_plan_req_valid(&r2) && lce_plan_req_build(&r2, p, sizeof p) == -1, "W824: JAR ist keine Seite");

    /* bot_plan_resp: streng und gegen die Anfrage */
    memset(&pl, 0, sizeof pl);
    pl.plan_id = 42;
    pl.table_version = 3;
    pl.s[0].power = 120;
    pl.s[0].n = 2;
    pl.s[0].vt[0] = 7;
    pl.s[0].vt[1] = 18;
    pl.s[1].power = 300;
    pl.s[1].n = 3;
    pl.s[1].vt[0] = 0;
    pl.s[1].vt[1] = 0;
    pl.s[1].vt[2] = 1;
    n = lce_plan_build(&pl, p, sizeof p);
    CHECK(n == 10 + 3 + 4 + 3 + 6 && lce_plan_parse(p, n, &r, &pl2) && memcmp(&pl, &pl2, sizeof pl) == 0,
          "W824: Plan hin und zurueck");
    CHECK(!lce_plan_parse(p, n - 1, &r, &pl2), "W824: Plan abgeschnitten abgelehnt");
    p[n] = 0;
    CHECK(!lce_plan_parse(p, n + 1, &r, &pl2), "W824: Plan mit Restbyte abgelehnt");
    r2 = r;
    r2.s[1].bot_slots = 2;
    CHECK(!lce_plan_parse(p, n, &r2, &pl2), "W824: Plan mit anderer Bot-Zahl als angefragt abgelehnt");
    pl2 = pl;
    pl2.s[1].power = 301;
    m = lce_plan_build(&pl2, q, sizeof q);
    CHECK(!lce_plan_parse(q, m, &r, &pl2), "W824: Staerke 301 abgelehnt");
    pl2 = pl;
    pl2.plan_id = 0;
    m = lce_plan_build(&pl2, q, sizeof q);
    CHECK(!lce_plan_parse(q, m, &r, &pl2), "W824: Plan-Id 0 abgelehnt");
    pl2 = pl;
    pl2.s[0].vt[1] = 40;
    m = lce_plan_build(&pl2, q, sizeof q);
    CHECK(!lce_plan_parse(q, m, &r, &pl2), "W824: VT 40 im Plan abgelehnt");

    /* K31: Plan -> SBBT-Liste (v3: Einzel-VT + Feinstaerke) */
    CHECK(lce_apply(&pl, 0x1234u, &ros) && ros.n == 5 && ros.seed == 0x1234u, "W824: Plan -> 5 Bots, Seed bleibt");
    ok = ros.n == 5;
    for (i = 0; i < ros.n && ok; i++) {
        const lbr_bot *bb = &ros.b[i];
        int want_side = i < 2 ? LBR_SIDE_ALLY : LBR_SIDE_ENEMY, want_vt = i < 2 ? pl.s[0].vt[i] : pl.s[1].vt[i - 2];
        int want_pw = i < 2 ? 120 : 300;
        if (bb->side != want_side || bb->vt != LBR_VT_SINGLE || bb->vtype != want_vt || lbr_power(bb) != want_pw ||
            bb->preset >= lbl_npresets(want_vt))
            ok = 0;
    }
    CHECK(ok, "W824: Seite 0 = Verbuendete, Seite 1 = Gegner, Einzel-VT, Staerke 120/300, Preset gueltig");
    {
        uint8_t pk[LBR_PKT_MAXLEN];
        lbr_pkt pk2;
        lbr_roster ros2;
        m = lbr_build(pk, (int)sizeof pk, 77u, 0u, &ros);
        CHECK(m == LBR_PKT_LEN3 && lbr_parse(pk, m, &pk2) && lbr_equal(&pk2.r, &ros),
              "W824: angewandter Plan passt in SBBT v3 (Verteilung wie heute)");
        CHECK(lce_apply(&pl, 0x1234u, &ros2) && lbr_hash(&ros2) == lbr_hash(&ros), "W824: gleicher Plan = gleiche Liste");
    }
    /* Rueckfall "Veteran, Gen 1 der Seite" */
    lce_fallback(&r, &pl2);
    CHECK(pl2.plan_id == 0 && pl2.s[0].n == 2 && pl2.s[1].n == 3 && pl2.s[0].power == 100 && pl2.s[1].power == 100 &&
              pl2.s[0].vt[0] == 7 && pl2.s[0].vt[1] == 7 && pl2.s[1].vt[2] == 0,
          "W824: Rueckfall Veteran, PRF Decider / HSD Vitzh");
    CHECK(lce_gen1_vt(LCE_F_RB) == 27 && lce_gen1_vt(0) == -1 && lce_gen1_vt(4) == -1, "W824: Gen-1-Tabelle");
    CHECK(lce_apply(&pl2, 9u, &ros) && ros.n == 5 && ros.b[0].skill == LBR_SK_VETERAN && ros.b[0].fine == 0 &&
              lbr_power(&ros.b[4]) == 100,
          "W824: Rueckfall -> Veteran (Stufe 1, Fein 0)");

    /* bot_result */
    memset(&res, 0, sizeof res);
    res.plan_id = 0x0102030405060708ull;
    res.winner = LCE_WIN_SIDE1;
    res.turn = 6;
    res.map = 2;
    res.faction[0] = LCE_F_PRF;
    res.faction[1] = LCE_F_HSD;
    res.n = 2;
    res.b[0].side = 0;
    res.b[0].vt = 7;
    res.b[0].kills = 2;
    res.b[0].losses = 1;
    res.b[0].bases = 1;
    res.b[1].side = 1;
    res.b[1].vt = 0;
    res.b[1].losses = 3;
    n = lce_result_build(&res, p, sizeof p);
    {
        static const uint8_t v[] = {1, 2, 3, 4, 5, 6, 7, 8, 0, 2, 0, 6, 2, 2, 1, 2, 0, 0, 7, 0, 2, 0, 1, 1, 1, 0, 0, 0, 0, 0, 3, 0};
        CHECK(n == (int)sizeof v && memcmp(p, v, sizeof v) == 0, "W824: bot_result byte-genau (wie Server-Test)");
    }
    CHECK(lce_result_parse(p, n, &res2) && memcmp(&res, &res2, sizeof res) == 0, "W824: bot_result hin und zurueck");
    res2 = res;
    res2.fallback = 1;
    CHECK(!lce_result_valid(&res2), "W824: Rueckfall nur mit Plan-Id 0");
    res2.plan_id = 0;
    CHECK(lce_result_valid(&res2), "W824: Rueckfall-Kennzeichen mit Plan-Id 0 gueltig");
    res2 = res;
    res2.b[0].kills = LCE_MAX_KILLS + 1;
    CHECK(!lce_result_valid(&res2), "W824: Abschuesse > 200 abgelehnt");
    res2 = res;
    res2.n = 6;
    for (i = 0; i < 6; i++) res2.b[i] = res.b[0];
    CHECK(!lce_result_valid(&res2), "W824: 6 Bots auf einer Seite abgelehnt");
    CHECK(lce_ack_parse((const uint8_t *)"\x00", 1) == 0 && lce_ack_parse((const uint8_t *)"\x01", 1) == 1 &&
              lce_ack_parse((const uint8_t *)"\x02", 1) == -1 && lce_ack_parse((const uint8_t *)"\x00\x00", 2) == -1,
          "W824: Bestaetigung streng");
    CHECK(lce_error_parse((const uint8_t *)"\x04", 1) == LCE_E_UNAVAIL && lce_error_parse((const uint8_t *)"\x07", 1) == -1 &&
              lce_error_parse((const uint8_t *)"\x00", 1) == -1 && lce_error_parse((const uint8_t *)"\x06\x00", 2) == -1,
          "W824: Fehlercode streng (W923: 1..6)");
    { /* W923 CAMP-ADMIN: Fehler 6 = Kampagne ohne Bot-Auffuellung -> leere Liste, nie Rueckfall-Bots */
        lce_psm m6;
        lce_plan p6;
        lce_plan_req q6;
        lbr_roster r6;
        uint8_t f6[LCE_FRAME_MAX];
        int n6, e6 = 0, a6, i6, ok6 = 1;
        CHECK(lce_error_parse((const uint8_t *)"\x06", 1) == LCE_E_NOBOTS && !strcmp(lce_error_name(LCE_E_NOBOTS), "no_bots"),
              "W923: Fehler 6 no_bots gelesen");
        w824_lobby(&q6);
        memset(&m6, 0, sizeof m6);
        m6.req_id = 5;
        n6 = lce_frame_build_v(LCE_PLAN_VER, LCE_T_ERROR, 5, (const uint8_t *)"\x06", 1, f6, sizeof f6);
        a6 = lce_psm_resp(&m6, f6, n6, &q6, &p6, &e6);
        CHECK(a6 == LCE_PR_ERROR && e6 == LCE_E_NOBOTS && lce_plan_outcome(a6, e6, 0) == LCE_OUT_NOBOTS,
              "W923: Antwort 'keine Bots' -> leere Liste");
        /* Entscheidungstafel: Plan gewinnt immer; nach "keine Bots" setzt kein Rueckfallgrund Bots */
        for (i6 = 0; i6 <= LCE_E_NOBOTS; i6++) {
            int want = i6 == LCE_E_NOBOTS ? LCE_OUT_NOBOTS : LCE_OUT_FALLBACK;
            if (lce_plan_outcome(LCE_PR_ERROR, i6, 0) != want) ok6 = 0;
            if (lce_plan_outcome(LCE_PR_ERROR, i6, 1) != LCE_OUT_NOBOTS) ok6 = 0;
        }
        if (lce_plan_outcome(LCE_PR_PLAN, -1, 1) != LCE_OUT_PLAN || lce_plan_outcome(LCE_PR_PLAN, LCE_E_NOBOTS, 0) != LCE_OUT_PLAN)
            ok6 = 0;
        if (lce_plan_outcome(-1, -1, 0) != LCE_OUT_FALLBACK || lce_plan_outcome(-1, -1, 1) != LCE_OUT_NOBOTS) ok6 = 0;
        if (lce_plan_outcome(LCE_PR_BAD, -1, 0) != LCE_OUT_FALLBACK || lce_plan_outcome(LCE_PR_BAD, -1, 1) != LCE_OUT_NOBOTS)
            ok6 = 0;
        CHECK(ok6, "W923: Entscheidung Plan/Rueckfall/keine Bots (Zeit, Kanal, Ratenlimit nach 'keine Bots' = keine Bots)");
        /* ein Fehler 6 mit anderer Anfrage-Id oder in anderer Rahmen-Version als die Anfrage (v2) ist keine Antwort */
        n6 = lce_frame_build_v(LCE_PLAN_VER, LCE_T_ERROR, 4, (const uint8_t *)"\x06", 1, f6, sizeof f6);
        a6 = lce_psm_resp(&m6, f6, n6, &q6, &p6, &e6);
        CHECK(a6 == LCE_PR_BAD && lce_plan_outcome(a6, -1, 0) == LCE_OUT_FALLBACK, "W923: Fehler 6 einer anderen Anfrage-Id gilt nicht");
        n6 = lce_frame_build_v(LCE_VER1, LCE_T_ERROR, 5, (const uint8_t *)"\x06", 1, f6, sizeof f6);
        a6 = lce_psm_resp(&m6, f6, n6, &q6, &p6, &e6);
        CHECK(a6 == LCE_PR_BAD, "W923: Fehler 6 in anderer Rahmen-Version als die Anfrage gilt nicht");
        /* die leere Liste ist gueltig (lbr_clear wie lcb_nobots) und hat 0 Bots */
        lbr_clear(&r6, 0x923u);
        CHECK(lbr_valid(&r6) && r6.n == 0 && lbr_count_side(&r6, LBR_SIDE_ALLY) == 0 && lbr_count_side(&r6, LBR_SIDE_ENEMY) == 0,
              "W923: leere Bot-Liste gueltig");
    }

    /* side_counts + K33 Kopfzeile */
    memset(&c, 0, sizeof c);
    c.round = 1;
    c.turn = 8;
    c.side[0].recent = 1;
    c.side[0].today = 4;
    c.side[0].turn = 9;
    c.side[2].turn = 3;
    n = lce_counts_build(&c, p, sizeof p);
    CHECK(n == 24 && lce_counts_parse(p, n, &c2) && memcmp(&c, &c2, sizeof c) == 0, "W824: side_counts hin und zurueck");
    CHECK(!lce_counts_parse(p, 23, &c2) && !lce_counts_parse(p, 25, &c2), "W824: side_counts nur genau 24 Byte");
    lce_clock_text(&c, txt, sizeof txt);
    CHECK(strcmp(txt, "ROUND 1 \xC2\xB7 TURN 8") == 0, "W824: Kopfzeile ohne Season");
    c.season = 2;
    lce_clock_text(&c, txt, sizeof txt);
    CHECK(strcmp(txt, "SEASON 2 \xC2\xB7 ROUND 1 \xC2\xB7 TURN 8") == 0, "W824: Kopfzeile mit Season");

    /* Fuzz: Zufall und Mutationen gueltiger Rahmen durch alle Leser; was gelesen wird, muss byte-gleich neu entstehen */
    {
        uint8_t seeds[4][LCE_FRAME_MAX];
        int sl[4], frames = 0, parsed = 0, it;
        w824_lobby(&r);
        m = lce_plan_req_build(&r, q, sizeof q);
        sl[0] = lce_frame_build(LCE_T_PLAN_REQ, 1, q, m, seeds[0], LCE_FRAME_MAX);
        m = lce_result_build(&res, q, sizeof q);
        sl[1] = lce_frame_build(LCE_T_RESULT, 2, q, m, seeds[1], LCE_FRAME_MAX);
        m = lce_plan_build(&pl, q, sizeof q);
        sl[2] = lce_frame_build(LCE_T_PLAN_RESP, 3, q, m, seeds[2], LCE_FRAME_MAX);
        m = lce_counts_build(&c, q, sizeof q);
        sl[3] = lce_frame_build(LCE_T_COUNTS_RESP, 4, q, m, seeds[3], LCE_FRAME_MAX);
        ok = 1;
        for (it = 0; it < 200000 && ok; it++) {
            int len, used, ty, pn, ver = 0;
            uint32_t rid;
            const uint8_t *pay;
            if (it % 4 == 0) {
                len = (int)(w824_rand() % 64u);
                for (i = 0; i < len; i++) b[i] = (uint8_t)w824_rand();
            } else {
                int s = (int)(w824_rand() % 4u), mu = 1 + (int)(w824_rand() % 4u);
                len = sl[s];
                memcpy(b, seeds[s], (size_t)len);
                while (mu--) {
                    unsigned op = w824_rand() % 4u;
                    if (op == 0 && len) b[w824_rand() % (unsigned)len] = (uint8_t)w824_rand();
                    else if (op == 1 && len) b[w824_rand() % (unsigned)len] ^= (uint8_t)(1u << (w824_rand() % 8u));
                    else if (op == 2) len = (int)(w824_rand() % (unsigned)(len + 1));
                    else if (len < (int)sizeof b) b[len++] = (uint8_t)w824_rand();
                }
            }
            used = lce_frame_parse_v(b, len, &ver, &ty, &rid, &pay, &pn);
            if (used > 0) {
                frames++;
                if (used > len || pn > LCE_MAX_PAYLOAD) ok = 0;
                k = lce_frame_build_v(ver, ty, rid, pay, pn, q, sizeof q); /* W863: Version 1 oder 2 */
                if (k != used || memcmp(q, b, (size_t)used) != 0) {
                    printf("W824 Fuzz: Rahmen %d\n", it);
                    ok = 0;
                }
                memmove(b, pay, (size_t)pn);
                len = pn;
            } else if (it % 2 == 0 && len > LCE_HEAD) {
                memmove(b, b + LCE_HEAD, (size_t)(len - LCE_HEAD));
                len -= LCE_HEAD;
            }
            if (lce_plan_parse(b, len, &r, &pl2)) {
                parsed++;
                k = lce_plan_build(&pl2, q, sizeof q);
                if (k != len || memcmp(q, b, (size_t)len) != 0 || !lce_apply(&pl2, 1u, &ros)) {
                    printf("W824 Fuzz: Plan %d (k %d len %d)\n", it, k, len);
                    ok = 0;
                }
            }
            if (lce_result_parse(b, len, &res2)) {
                parsed++;
                k = lce_result_build(&res2, q, sizeof q);
                if (k != len || memcmp(q, b, (size_t)len) != 0) {
                    printf("W824 Fuzz: Ergebnis %d\n", it);
                    ok = 0;
                }
            }
            if (lce_counts_parse(b, len, &c2)) {
                parsed++;
                k = lce_counts_build(&c2, q, sizeof q);
                if (k != len || memcmp(q, b, (size_t)len) != 0) {
                    printf("W824 Fuzz: Zahlen %d\n", it);
                    ok = 0;
                }
            }
        }
        CHECKF(ok && frames > 10000 && parsed > 1000, "W824: Fuzz 200000 Faelle ohne Fehler (Rahmen %d, gelesen %d)", frames,
               parsed);
    }
}

/* ---- W824 Nachbesserung (Pruefung N3/N4/N5, Karte) ---- */

/* Karte aus der Missionsnummer wie FUN_000F3140; mit SB_LOC_XBE zusaetzlich gegen den Code und die Tabelle im Spiel. */
static int w824_xbe_read(const uint8_t *x, size_t n, uint32_t va, void *out, uint32_t len)
{
    uint32_t base, ns, sh, i;
    if (n < 0x124) return 0;
    memcpy(&base, x + 0x104, 4);
    memcpy(&ns, x + 0x11C, 4);
    memcpy(&sh, x + 0x120, 4);
    if (sh < base || ns > 64) return 0;
    sh -= base;
    for (i = 0; i < ns; i++) {
        uint32_t h[5];
        if ((size_t)sh + (size_t)i * 0x38u + 20u > n) return 0;
        memcpy(h, x + sh + i * 0x38u, 20); /* Flags, VA, VGroesse, Dateiadresse, Dateigroesse */
        if (va >= h[1] && va - h[1] + len <= h[4] && (size_t)h[3] + (va - h[1]) + len <= n) {
            memcpy(out, x + h[3] + (va - h[1]), len);
            return 1;
        }
    }
    return 0;
}

/* W885 LOC-XBE-CLEAN: len Bytes ab va lesen und mit der SHA-256 vergleichen (im Quelltext nur Adresse, Laenge, Pruefsumme). */
static int w824_xbe_sha(const uint8_t *x, size_t n, uint32_t va, uint32_t len, const char *sha)
{
    uint8_t *b = (uint8_t *)malloc(len ? len : 1u);
    int ok = b && w824_xbe_read(x, n, va, b, len) && sb_sha256_eq_hex(b, len, sha);
    free(b);
    return ok;
}

static void w824_map_tests(void)
{
    static const int k_doc[27] = {1, 22, 16, 7, 17, 13, 4, 0, 14, 2, 18, 10, 19, 23, 11, 3, 15, 12, 8, 20, 5, 21, 9, 24, -1, 6, -1};
    /* W885 LOC-XBE-CLEAN: erwarteter Spielcode nur als SHA-256 (w824_xbe_sha) */
    /* FUN_000F3140 +0x13: dec eax; cdq; mov ecx, 3; idiv ecx (Rest in dl, danach inc dl) */
#define K_DIV_SHA "e7ccc68ef944772c019232beb0503b2d193fc89757b648718dbc2c4968ef35e0"
    /* FUN_000F2260: Listenart 2 -> Byte +5 der Sitzung, sonst Byte +0x90 */
#define K_SEL_SHA "e5b77eb063afd96e83366cf78b22b8630c4dfee85c0ab0df428bcb1f9dd91b28"
    /* FUN_000F1EB0: N = [0x361708], [N+0x18], (s8)[N+0x55E5] * 0x58 + 0x5624 */
#define K_SES_SHA "269125727b1121fe968b00f07fd1cb6b8bcdbc7d7537fea95ef3aeb8c9bed726"
    /* FUN_000DE2E0: [[0x278850]+0x14]; FUN_000DE1A0: Index < 0x1B -> [0x278858 + 4 * Index] */
#define K_KIND_SHA "efe83d55e254a603fd31e68ec60bff1ae060706cee8b0fa7dc1d3c6c8420d37b"
#define K_TAB_SHA "517c580fd4aac60a1776c3e964785497865f63c5864603d8d5923343d4890ab9"
    char path[512];
    size_t pl = 0;
    int i, ok = 1;
    CHECK(lce_map_of_mission(1) == 1 && lce_map_of_mission(2) == 2 && lce_map_of_mission(3) == 3 &&
              lce_map_of_mission(4) == 1 && lce_map_of_mission(23) == 2 && lce_map_of_mission(24) == 3,
          "W824 Karte: Mission 1..24 -> ((m-1)%3)+1 (Zug t: Missionen 3t-2..3t = Karten 1..3)");
    CHECK(lce_map_of_mission(0) == 0 && lce_map_of_mission(-1) == 0 && lce_map_of_mission(256) == 0,
          "W824 Karte: Training (0), Tabellenluecke (-1), unbekannt -> 0 (jede Karte, nie > 3)");
    for (i = -5; i < 300; i++)
        if (lce_map_of_mission(i) < 0 || lce_map_of_mission(i) > 3) ok = 0;
    CHECK(ok, "W824 Karte: immer 0..3 (Server max_map 3)");
    if (getenv_s(&pl, path, sizeof path, "SB_LOC_XBE") || pl == 0) {
        printf("  W824 Karte gegen loc.xbe: uebersprungen (SB_LOC_XBE nicht gesetzt)\n");
        return;
    }
    {
        FILE *f = NULL;
        uint8_t *x = NULL, b[27 * 4];
        size_t n = 0;
        int tab_ok = 1;
        if (fopen_s(&f, path, "rb") == 0 && f) {
            fseek(f, 0, SEEK_END);
            n = (size_t)ftell(f);
            fseek(f, 0, SEEK_SET);
            x = (uint8_t *)malloc(n ? n : 1);
            if (x && fread(x, 1, n, f) != n) n = 0;
            fclose(f);
        }
        if (!x || n < 0x1000) {
            CHECK(0, "W824 Karte: loc.xbe nicht lesbar");
            free(x);
            return;
        }
        CHECK(w824_xbe_read(x, n, 0x278858u, b, sizeof b), "W824 Karte: Tabelle 0x278858 lesbar");
        for (i = 0; i < 27; i++) {
            int32_t v;
            memcpy(&v, b + 4 * i, 4);
            if (v != k_doc[i]) tab_ok = 0;
        }
        CHECK(tab_ok, "W824 Karte: Missionstabelle im Spiel = LOC_RE1 4.1 (1,22,16,...,24,-1,6,-1)");
        CHECK(w824_xbe_sha(x, n, 0xF3153u, 9, K_DIV_SHA), "W824 Karte: FUN_000F3140 rechnet (m-1)/3 mit Vorzeichen (Rest + 1)");
        CHECK(w824_xbe_sha(x, n, 0xF2282u, 16, K_SEL_SHA), "W824 Karte: FUN_000F2260 Listenart 2 -> Sitzung +5, sonst +0x90");
        CHECK(w824_xbe_sha(x, n, 0xF1ECEu, 21, K_SES_SHA), "W824 Karte: FUN_000F1EB0 Sitzung N+0x5624+0x58*(s8)[N+0x55E5]");
        CHECK(w824_xbe_sha(x, n, 0xDE2E0u, 12, K_KIND_SHA) && w824_xbe_sha(x, n, 0xDE1A4u, 13, K_TAB_SHA),
              "W824 Karte: Listenart [[0x278850]+0x14], Tabelle nur fuer Index < 27");
        free(x);
    }
}

/* N3: Antwortrahmen je Lesen neu gezaehlt - ein Rahmen ergibt nie zwei, egal wie oft gelesen wird */
static void w824_frames_tests(void)
{
    uint8_t b[3 * LCE_FRAME_MAX], one = 0;
    int n1, n2, n3, used = -1, k, ok = 1;
    n1 = lce_frame_build(LCE_T_COUNTS_RESP, 1, b + 0, 0, b, sizeof b); /* leere Nutzlast reicht fuer das Zaehlen */
    n2 = lce_frame_build(LCE_T_RESULT_ACK, 2, &one, 1, b + n1, (int)sizeof b - n1);
    CHECK(n1 == 12 && n2 == 13, "W824 N3: Testrahmen gebaut");
    for (k = 0; k < 5; k++) /* dieselben Bytes mehrfach "gelesen" (Bruecke ruft je TLS-Lesen neu auf) */
        if (lce_ext_frames(b, n1, 2, &used) != 0 || used != 0) ok = 0;
    CHECK(ok, "W824 N3: ein ganzer Rahmen bei want 2 bleibt unvollstaendig, auch nach fuenf Lesevorgaengen");
    for (k = 0; k < n1 + n2; k++) { /* Byte fuer Byte ankommend */
        int d = lce_ext_frames(b, k, 2, &used);
        if (d != 0) ok = 0;
    }
    CHECK(ok && lce_ext_frames(b, n1 + n2, 2, &used) == 1 && used == n1 + n2,
          "W824 N3: Byte fuer Byte: fertig genau mit dem Ende des zweiten Rahmens");
    CHECK(lce_ext_frames(b, n1, 1, &used) == 1 && used == n1, "W824 N3: want 1 - ein Rahmen genuegt");
    n3 = lce_frame_build(LCE_T_ERROR, 3, (const uint8_t *)"\x04", 1, b, sizeof b);
    CHECK(n3 == 13 && lce_ext_frames(b, n3, 2, &used) == 1 && used == n3, "W824 N3: Fehlerrahmen beendet den Auftrag sofort");
    b[0] = 'X';
    CHECK(lce_ext_frames(b, n3, 1, &used) == -1, "W824 N3: kaputter Kopf = -1");
    CHECK(lce_ext_frames(b, 0, 0, &used) == -1 && lce_ext_frames(b, 0, 3, &used) == -1, "W824 N3: want nur 1..2");
}

/* N4: Auftragsplatz - abgebrochene Auftraege geben den Platz sofort frei, die alte Verbindung schreibt nie hinein */
static void w824_job_tests(void)
{
    lce_job j;
    uint8_t fr[LCE_FRAME_MAX], out[LCE_JOB_BUF];
    unsigned g1 = 0, g2 = 0;
    int n = lce_frame_build(LCE_T_COUNTS_REQ, 1, NULL, 0, fr, sizeof fr), len = -1;
    memset(&j, 0, sizeof j);
    CHECK(lce_job_poll(&j, out, sizeof out, &len) == LCX_IDLE && !lce_job_start(&j, &g1), "W824 N4: leerer Platz");
    CHECK(lce_job_submit(&j, fr, n, 1) && !lce_job_submit(&j, fr, n, 1), "W824 N4: ein Auftrag je Platz");
    CHECK(lce_job_poll(&j, out, sizeof out, &len) == LCX_BUSY && lce_job_start(&j, &g1) && lce_job_live(&j, g1),
          "W824 N4: gestartet, Verbindung gehoert zum Platz");
    lce_job_cancel(&j);
    CHECK(!lce_job_live(&j, g1) && lce_job_poll(&j, out, sizeof out, &len) == LCX_IDLE,
          "W824 N4: Abbruch eines laufenden Auftrags - Platz sofort frei, alte Verbindung nicht mehr dabei (wird geschlossen)");
    CHECK(lce_job_submit(&j, fr, n, 1) && lce_job_start(&j, &g2) && g2 != g1, "W824 N4: neuer Auftrag sofort moeglich");
    lce_job_finish(&j, g1, LCX_DONE, fr, n); /* spaete Antwort der alten Verbindung */
    CHECK(lce_job_live(&j, g2) && lce_job_poll(&j, out, sizeof out, &len) == LCX_BUSY,
          "W824 N4: Antwort der alten Verbindung landet nie im neuen Auftrag");
    lce_job_finish(&j, g2, LCX_DONE, fr, n);
    CHECK(!lce_job_live(&j, g2) && lce_job_poll(&j, out, sizeof out, &len) == LCX_DONE && len == n && memcmp(out, fr, (size_t)n) == 0,
          "W824 N4: eigene Antwort einmal abholbar");
    CHECK(lce_job_poll(&j, out, sizeof out, &len) == LCX_IDLE && len == 0, "W824 N4: danach frei");
    CHECK(lce_job_submit(&j, fr, n, 1) && lce_job_start(&j, &g1), "W824 N4: dritter Auftrag");
    lce_job_finish(&j, g1, LCX_OLD, NULL, 0);
    lce_job_finish(&j, g1, LCX_FAIL, NULL, 0); /* Schliessen nach "alter Server" aendert nichts mehr */
    CHECK(lce_job_poll(&j, out, sizeof out, &len) == LCX_OLD, "W824 N4: Status 3 (alter Server) bleibt beim Schliessen");
    CHECK(lce_job_submit(&j, fr, n, 1) && lce_job_start(&j, &g1), "W824 N4: vierter Auftrag");
    lce_job_finish(&j, g1, LCX_DONE, fr, n);
    CHECK(lce_job_poll(&j, out, 5, &len) == LCX_FAIL && len == 0, "W824 N4: zu kleiner Abholpuffer = FAIL, Platz frei");
    CHECK(!lce_job_submit(&j, fr, LCE_JOB_BUF + 1, 1) && !lce_job_submit(&j, fr, n, 3) && !lce_job_submit(&j, NULL, n, 1),
          "W824 N4: Auftrag zu gross / want 3 / ohne Rahmen abgelehnt");
}

/* Gegenprobe zum Server sbcampaign master 08d9690 (src/gateway_steelbound/ext.rs): Ergebnis- und Plan-Layout byte-genau,
 * Plan-Id 64 Bit (untere 64 Bit einer v4-UUID: alle Bits moeglich), Tabellen-Tag 16 Bit. */
static void w824_server_vectors(void)
{
    lce_result r;
    lce_plan pl, pl2;
    lce_plan_req q;
    uint8_t p[LCE_MAX_PAYLOAD];
    int n;
    /* ext_tests.rs result(): Plan-Id 0x0102030405060708, Sieger Seite 1, Zug 6, Karte 2, PRF gegen HSD, zwei Bots;
     * Bytes nach encode_bot_result (Big-Endian, SideFaction HSD 1 / PRF 2 / RB 3) */
    static const uint8_t k_res[] = {1, 2, 3, 4, 5, 6, 7, 8, 0, 2, 0, 6, 2, 2, 1, 2,
                                    0, 0, 7, 0, 2, 0, 1, 1, 1, 0, 0, 0, 0, 0, 3, 0};
    memset(&r, 0, sizeof r);
    r.plan_id = 0x0102030405060708ull;
    r.winner = LCE_WIN_SIDE1;
    r.turn = 6;
    r.map = 2;
    r.faction[0] = LCE_F_PRF;
    r.faction[1] = LCE_F_HSD;
    r.n = 2;
    r.b[0].side = 0;
    r.b[0].vt = 7;
    r.b[0].kills = 2;
    r.b[0].losses = 1;
    r.b[0].bases = 1;
    r.b[1].side = 1;
    r.b[1].vt = 0;
    r.b[1].kills = 0;
    r.b[1].losses = 3;
    r.b[1].bases = 0;
    n = lce_result_build(&r, p, sizeof p);
    CHECK(n == (int)sizeof k_res && memcmp(p, k_res, sizeof k_res) == 0,
          "W824 Server: bot_result Layout (u64 Plan-Id, Flags, Sieger, u16 Zug, Karte, Seiten, n, je Bot 8 B)");
    r.plan_id = 0;
    CHECK(lce_result_build(&r, p, sizeof p) == -1, "W824 Server: Plan-Id 0 ohne Rueckfall-Kennzeichen abgelehnt");
    r.fallback = 1;
    CHECK(lce_result_build(&r, p, sizeof p) == (int)sizeof k_res && p[8] == 1, "W824 Server: Rueckfall = Plan-Id 0 + Flag 1");
    w824_lobby(&q);
    memset(&pl, 0, sizeof pl);
    pl.plan_id = 0xFEDCBA9876543210ull; /* hohe Bits gesetzt (v4-UUID, untere 64 Bit) */
    pl.table_version = 0xBEEF;
    pl.s[0].power = 0;
    pl.s[0].n = q.s[0].bot_slots;
    pl.s[1].power = 300;
    pl.s[1].n = q.s[1].bot_slots;
    for (n = 0; n < pl.s[0].n; n++) pl.s[0].vt[n] = 7;
    for (n = 0; n < pl.s[1].n; n++) pl.s[1].vt[n] = 0;
    n = lce_plan_build(&pl, p, sizeof p);
    CHECK(n > 10 && p[0] == 0xFE && p[7] == 0x10 && p[8] == 0xBE && p[9] == 0xEF && lce_plan_parse(p, n, &q, &pl2) &&
              pl2.plan_id == pl.plan_id && pl2.table_version == 0xBEEF,
          "W824 Server: bot_plan_resp mit 64-Bit-Plan-Id (hohe Bits) und 16-Bit-Tabellen-Tag");
}
