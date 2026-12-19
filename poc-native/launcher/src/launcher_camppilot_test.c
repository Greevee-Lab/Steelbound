/* launcher_camppilot_test.c - W839 KAMP-K40b: Selbsttest der eigenen Kampagnendaten ohne Netz (Faelle 79a-79h).
 * Beispiele: die Antwort von steelnet fuer die W838-Testdaten (net/steelnet/tests/test_w838_campdata.py raw_ok,
 * durch campdata.view, mit "ok": true - genau so liefert die Konto-API sie aus), die Leerzustaende (campdata.empty),
 * kaputte Antworten (u. a. der W838-Fuzzfund "state" als Objekt) und die Rumpf-Pruefung wie parse_choice. Nur im
 * Test-/Entwickler-Launcher. ASCII. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_camppilot.h"
#include "launcher_acchelp.h"

#define C_OK(name) do { printf("PASS %s\n", name); fflush(stdout); (*pass)++; } while (0)
#define C_FAIL(name, ...) do { printf("FAIL %s: ", name); printf(__VA_ARGS__); printf("\n"); fflush(stdout); \
    (*fail)++; } while (0)
#define C_RES(name, why) do { if ((why)[0]) { C_FAIL(name, "%s", why); } else { C_OK(name); } } while (0)
#define WHY(...) do { if (!why[0]) { _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__); } } while (0)

/* steelnet-Antwort fuer W838 raw_ok() (json.dumps(dict(ok=True, **campdata.view(raw_ok())))) */
static const char kW838Ok[] =
    "{\"ok\": true, \"state\": \"ok\", \"round\": 3, \"turn\": 5, \"turn_ends_at\": 1800000000, \"side\": \"hsd\", "
    "\"claims\": [{\"side\": \"hsd\", \"tier\": \"gen3\", \"value\": 1.23, \"place\": 2, \"of\": 7}], "
    "\"vouchers\": [{\"side\": \"hsd\", \"tier\": \"gen2_strong\", \"source\": \"convoy\", \"held_since\": 1799990000, "
    "\"expires_at\": 1800259200}], "
    "\"hangars\": [{\"side\": \"hsd\", \"used\": 55, \"capacity\": 600, \"count\": 2, \"vts\": [{\"type\": 0, "
    "\"serial\": 12, \"space\": 15}, {\"type\": 6, \"serial\": 3, \"space\": 40}]}], "
    "\"carryover\": {\"round\": 3, \"ranked\": true, \"winner_side\": false, \"deadline\": 1799600000, \"decided\": \"\", "
    "\"max_gen1\": 3, \"max_gen2\": 1, \"candidates\": [{\"type\": 1, \"serial\": 17, \"side\": \"hsd\", \"gen\": 1, "
    "\"space\": 15, \"chosen\": false}], \"prize\": {\"type\": 3, \"serial\": 1, \"side\": \"hsd\"}, "
    "\"supply\": [{\"reason\": \"carryover_sp\", \"amount\": 1234}]}, "
    "\"purchases\": [{\"side\": \"hsd\", \"class\": \"gen1\", \"state\": \"open\", \"from_turn\": 1, \"left\": -1}, "
    "{\"side\": \"hsd\", \"class\": \"gen3\", \"state\": \"locked\", \"from_turn\": 7, \"left\": 0}]}";

#define EMPTY_TAIL ", \"round\": 0, \"turn\": 0, \"turn_ends_at\": 0, \"side\": \"none\", \"claims\": [], " \
                   "\"vouchers\": [], \"hangars\": [], \"carryover\": null, \"purchases\": []}"

static int parse_str(const char *js, lcp_pilot_t *p)
{
    return lcp_parse(js, strlen(js), p);
}

static int pilot_empty(const lcp_pilot_t *p)
{
    return p->nclaim == 0 && p->nvoucher == 0 && p->nhangar == 0 && p->npurch == 0 && !p->carry.have && p->round == 0;
}

void lcp_selftest(int *pass, int *fail)
{
    static lcp_pilot_t p; /* gross (Hangar 4 x 64) */
    char why[300], buf[16384], *big;
    int rc, k, n, type[8];
    uint32_t serial[8];

    /* 79a: W838-Beispiel, alle Felder wie test_ok_answer */
    why[0] = '\0';
    rc = parse_str(kW838Ok, &p);
    if (rc != 0) WHY("rc %d", rc);
    if (!why[0] && (p.state != LCP_ST_OK || p.round != 3 || p.turn != 5 || p.turn_ends_at != 1800000000LL ||
                    p.side != LCP_HSD))
        WHY("Kopf: state %d round %d turn %d ends %lld side %d", p.state, p.round, p.turn, p.turn_ends_at, p.side);
    if (!why[0] && (p.nclaim != 1 || p.claim[0].tier != LCP_T_GEN3 || p.claim[0].value100 != 123 ||
                    p.claim[0].place != 2 || p.claim[0].of != 7))
        WHY("Claim: n %d place %d of %d value %d", p.nclaim, p.claim[0].place, p.claim[0].of, p.claim[0].value100);
    if (!why[0] && (p.nvoucher != 1 || p.voucher[0].expires_at != 1800259200LL || p.voucher[0].held_since != 1799990000LL ||
                    p.voucher[0].tier != LCP_T_GEN2S || p.voucher[0].source != LCP_SRC_CONVOY))
        WHY("Schein");
    if (!why[0] && (p.nhangar != 1 || p.hangar[0].used != 55 || p.hangar[0].capacity != 600 || p.hangar[0].count != 2 ||
                    p.hangar[0].nvt != 2 || p.hangar[0].vt[1].type != 6 || p.hangar[0].vt[1].serial != 3 ||
                    p.hangar[0].vt[1].space != 40))
        WHY("Hangar");
    if (!why[0] && (!p.carry.have || p.carry.round != 3 || !p.carry.ranked || p.carry.winner_side ||
                    p.carry.decided != LCP_DEC_NONE || p.carry.max_gen1 != 3 || p.carry.max_gen2 != 1 ||
                    p.carry.deadline != 1799600000LL || p.carry.ncand != 1 || p.carry.cand[0].type != 1 ||
                    p.carry.cand[0].serial != 17 || p.carry.cand[0].gen != 1 || p.carry.cand[0].space != 15 ||
                    p.carry.cand[0].chosen || !p.carry.has_prize || p.carry.prize_type != 3 || p.carry.prize_serial != 1 ||
                    p.carry.nsupply != 1 || p.carry.supply[0].reason != LCP_SUP_SP || p.carry.supply[0].amount != 1234))
        WHY("Uebertrag");
    if (!why[0] && (p.npurch != 2 || p.purch[0].cls != LCP_CL_GEN1 || p.purch[0].state != LCP_PS_OPEN ||
                    p.purch[0].left != -1 || p.purch[1].cls != LCP_CL_GEN3 || p.purch[1].state != LCP_PS_LOCKED ||
                    p.purch[1].from_turn != 7 || p.purch[1].left != 0))
        WHY("Kaufstand");
    if (!why[0] && (strcmp(lcp_vt_name(1), "m-Vitzh") != 0 || strcmp(lcp_vt_name(3), "Juggernaut") != 0 ||
                    lcp_vt_name(4)[0] || strcmp(lcp_vt_name(27), "Colt") != 0 || lcp_vt_name(32)[0]))
        WHY("VT-Namen");
    C_RES("79a W839 campaign_pilot: W838-Beispiel (Claims mit Platz, Schein, Hangar, Uebertrag, Kaufstand)", why);

    /* 79b: Leerzustaende ohne Daten (campdata.empty) */
    why[0] = '\0';
    {
        static const char *const kSt[] = { "off", "unavailable", "no_player", "suspended", "rules_off" };
        static const int kWant[] = { LCP_ST_OFF, LCP_ST_UNAVAILABLE, LCP_ST_NO_PLAYER, LCP_ST_SUSPENDED, LCP_ST_RULES_OFF };
        for (k = 0; k < 5 && !why[0]; k++) {
            _snprintf_s(buf, sizeof buf, _TRUNCATE, "{\"ok\": true, \"state\": \"%s\"" EMPTY_TAIL, kSt[k]);
            rc = parse_str(buf, &p);
            if (rc != 0 || p.state != kWant[k] || !pilot_empty(&p) || strcmp(lcp_state_code(p.state), kSt[k]) != 0)
                WHY("%s: rc %d state %d", kSt[k], rc, p.state);
        }
        /* auch wenn ein (fehlerhafter) Dienst bei state != ok doch Listen schickt: keine Daten */
        rc = parse_str("{\"ok\": true, \"state\": \"off\", \"claims\": [{\"side\": \"hsd\", \"tier\": \"gen3\", "
                       "\"place\": 1, \"of\": 1}], \"carryover\": {\"round\": 2}}", &p);
        if (!why[0] && (rc != 0 || p.state != LCP_ST_OFF || !pilot_empty(&p))) WHY("off mit Listen");
    }
    C_RES("79b W839 campaign_pilot: Leerzustaende off/unavailable/no_player/suspended/rules_off ohne Daten", why);

    /* 79c: kaputte Antworten -> ganz ungueltig (keine halben Daten) */
    why[0] = '\0';
    {
        static const char *const kBad[] = {
            "", "   ", "nicht json", "[]", "{\"ok\": false, \"error\": \"x\"}", "{\"state\": \"ok\"}",
            "{\"ok\": true}", "{\"ok\": true, \"state\": \"bald\"}", "{\"ok\": true, \"state\": {\"x\": 1}}",
            "{\"ok\": true, \"state\": 3}", "{\"ok\": \"true\", \"state\": \"ok\"}",
            "{\"ok\": true, \"state\": \"ok\"} x", "{\"ok\": true, \"state\": \"ok\", \"round\": 40000}",
            "{\"ok\": true, \"state\": \"ok\", \"round\": 1.5}", "{\"ok\": true, \"state\": \"ok\", \"turn\": 9}",
            "{\"ok\": true, \"state\": \"ok\", \"side\": \"usa\"}", "{\"ok\": true, \"state\": \"ok\", \"round\": \"3\"}",
            "{\"ok\": true, \"state\": \"ok\", \"turn_ends_at\": -1}",
            "{\"ok\": true, \"state\": \"ok\", \"turn_ends_at\": 99999999999999999999}",
        };
        for (k = 0; k < (int)(sizeof kBad / sizeof kBad[0]) && !why[0]; k++) {
            memset(&p, 0x5A, sizeof p);
            rc = lcp_parse(kBad[k], strlen(kBad[k]), &p);
            if (rc != -1 || p.state != LCP_ST_UNAVAILABLE || !pilot_empty(&p)) WHY("Fall %d angenommen (rc %d)", k, rc);
        }
        big = (char *)malloc(LCP_RESP_MAX + 64);
        if (big && !why[0]) { /* groesser als der Antwortpuffer */
            memset(big, ' ', LCP_RESP_MAX + 32);
            memcpy(big, kW838Ok, strlen(kW838Ok));
            if (lcp_parse(big, LCP_RESP_MAX + 32, &p) != -1) WHY("zu gross angenommen");
            if (!why[0] && lcp_parse(big, strlen(kW838Ok) + 100, &p) != 0) WHY("Leerraum am Ende abgelehnt");
        }
        free(big);
    }
    C_RES("79c W839 campaign_pilot: kaputte Antworten (Form, Zustand, Bereiche, Groesse) ganz abgelehnt", why);

    /* 79d: kaputte Eintraege fallen weg, Listen gedeckelt, fremde Felder ohne Wirkung */
    why[0] = '\0';
    {
        size_t o;
        rc = parse_str("{\"ok\": true, \"state\": \"ok\", \"round\": 2, \"turn\": 3, \"side\": \"jar\", \"playerId\": \"p\", "
                       "\"elo\": 1500, \"claims\": [{\"side\": \"hsd\", \"tier\": \"gen3\", \"place\": 3, \"of\": 2}, "
                       "{\"side\": \"hsd\", \"tier\": \"gen1\", \"place\": 1, \"of\": 2}, "
                       "{\"side\": \"none\", \"tier\": \"gen3\", \"place\": 1, \"of\": 2}, "
                       "{\"side\": \"rb\", \"tier\": \"gen2_strong\", \"value\": \"x\", \"place\": 1, \"of\": 2}, "
                       "{\"side\": \"prf\", \"tier\": \"gen3\", \"value\": 2, \"place\": 1, \"of\": 2, \"others\": [1]}], "
                       "\"vouchers\": [{\"side\": \"hsd\", \"tier\": \"gen3\", \"held_since\": 1, \"expires_at\": 2}], "
                       "\"hangars\": [{\"side\": \"hsd\", \"used\": 10, \"capacity\": 600, \"count\": 0, \"vts\": ["
                       "{\"type\": 99, \"serial\": 1, \"space\": 10}, {\"type\": 0, \"serial\": 5, \"space\": 10}]}], "
                       "\"carryover\": {\"round\": 2, \"decided\": \"maybe\"}, "
                       "\"purchases\": [{\"side\": \"jar\", \"class\": \"jar_n\", \"state\": \"limit\", \"left\": 0}, "
                       "{\"side\": \"jar\", \"class\": \"gen9\", \"state\": \"open\"}, "
                       "{\"side\": \"jar\", \"class\": \"jar_claim\", \"state\": \"no_voucher\", \"from_turn\": 5}]}",
                       &p);
        if (rc != 0 || p.side != LCP_JAR || p.nclaim != 1 || p.claim[0].side != LCP_PRF || p.claim[0].value100 != 200)
            WHY("Claims: rc %d n %d", rc, p.nclaim);
        if (!why[0] && p.nvoucher != 0) WHY("Schein ohne Herkunft angenommen");
        if (!why[0] && (p.nhangar != 1 || p.hangar[0].nvt != 1 || p.hangar[0].count != 1 || p.hangar[0].vt[0].serial != 5))
            WHY("Hangar: vts %d count %d", p.hangar[0].nvt, p.hangar[0].count);
        if (!why[0] && p.carry.have) WHY("kaputter Uebertrag angenommen");
        if (!why[0] && (p.npurch != 2 || p.purch[0].cls != LCP_CL_JARN || p.purch[1].state != LCP_PS_NOVOUCHER ||
                        p.purch[1].from_turn != 5))
            WHY("Kaufstand: n %d", p.npurch);
        /* Deckel: 10 Claims -> 8, 70 VTs -> 64, 70 Kandidaten -> 64 */
        o = (size_t)_snprintf_s(buf, sizeof buf, _TRUNCATE, "{\"ok\": true, \"state\": \"ok\", \"claims\": [");
        for (k = 0; k < 10; k++)
            o += (size_t)_snprintf_s(buf + o, sizeof buf - o, _TRUNCATE, "%s{\"side\": \"rb\", \"tier\": \"gen3\", "
                                     "\"place\": 1, \"of\": 9}", k ? "," : "");
        o += (size_t)_snprintf_s(buf + o, sizeof buf - o, _TRUNCATE, "], \"hangars\": [{\"side\": \"rb\", \"used\": 1, "
                                 "\"capacity\": 600, \"count\": 70, \"vts\": [");
        for (k = 0; k < 70; k++)
            o += (size_t)_snprintf_s(buf + o, sizeof buf - o, _TRUNCATE, "%s{\"type\": 27, \"serial\": %d, \"space\": 14}",
                                     k ? "," : "", k + 1);
        o += (size_t)_snprintf_s(buf + o, sizeof buf - o, _TRUNCATE, "]}], \"carryover\": {\"round\": 4, \"deadline\": 9, "
                                 "\"candidates\": [");
        for (k = 0; k < 70; k++)
            o += (size_t)_snprintf_s(buf + o, sizeof buf - o, _TRUNCATE, "%s{\"type\": 27, \"serial\": %d, \"side\": \"rb\", "
                                     "\"gen\": 1, \"space\": 14}", k ? "," : "", k + 1);
        _snprintf_s(buf + o, sizeof buf - o, _TRUNCATE, "]}}");
        rc = parse_str(buf, &p);
        if (!why[0] && (rc != 0 || p.nclaim != 8 || p.hangar[0].nvt != 64 || p.hangar[0].count != 70 || p.carry.ncand != 64))
            WHY("Deckel: rc %d claims %d vts %d cand %d", rc, p.nclaim, p.hangar[0].nvt, p.carry.ncand);
    }
    C_RES("79d W839 campaign_pilot: kaputte Eintraege fallen weg, Listen gedeckelt, fremde Felder ohne Wirkung", why);

    /* 79e: Rumpf der Auswahl (wie steelnet parse_choice), leere Auswahl nur bestaetigt */
    why[0] = '\0';
    type[0] = 0, serial[0] = 12, type[1] = 6, serial[1] = 3;
    if (!lcp_carry_body(3, type, serial, 2, 0, buf, sizeof buf) || strcmp(buf, ",\"round\":3,\"vts\":[[0,12],[6,3]]") != 0)
        WHY("zwei VTs: %s", buf);
    if (!why[0] && lcp_carry_body(3, type, serial, 0, 0, buf, sizeof buf)) WHY("leere Auswahl ohne Bestaetigung gebaut");
    if (!why[0] && (!lcp_carry_body(3, type, serial, 0, 1, buf, sizeof buf) || strcmp(buf, ",\"round\":3,\"vts\":[]") != 0))
        WHY("bestaetigt leer: %s", buf);
    for (k = 0; k < 5; k++) type[k] = 0, serial[k] = (uint32_t)(k + 1);
    if (!why[0] && lcp_carry_body(3, type, serial, 5, 0, buf, sizeof buf)) WHY("5 VTs gebaut");
    serial[1] = 1;
    if (!why[0] && lcp_carry_body(3, type, serial, 2, 0, buf, sizeof buf)) WHY("VT doppelt gebaut");
    type[0] = 4, serial[0] = 1;
    if (!why[0] && lcp_carry_body(3, type, serial, 1, 0, buf, sizeof buf)) WHY("Typ 4 gebaut");
    type[0] = 32;
    if (!why[0] && lcp_carry_body(3, type, serial, 1, 0, buf, sizeof buf)) WHY("Typ 32 gebaut");
    type[0] = 0, serial[0] = 0;
    if (!why[0] && lcp_carry_body(3, type, serial, 1, 0, buf, sizeof buf)) WHY("Seriennummer 0 gebaut");
    serial[0] = 7;
    if (!why[0] && (lcp_carry_body(0, type, serial, 1, 0, buf, sizeof buf) || lcp_carry_body(32768, type, serial, 1, 0, buf,
                                                                                               sizeof buf)))
        WHY("Round ausserhalb gebaut");
    /* Uebergabe an den Auftrag: "t:s,t:s" */
    type[0] = 0, serial[0] = 12, type[1] = 31, serial[1] = 2147483647u;
    lcp_picks_fmt(type, serial, 2, buf, sizeof buf);
    n = lcp_picks_parse(buf, type + 4, serial + 4, 4);
    if (!why[0] && (strcmp(buf, "0:12,31:2147483647") != 0 || n != 2 || type[5] != 31 || serial[5] != 2147483647u))
        WHY("Uebergabe %s -> %d", buf, n);
    {
        static const char *const kBadP[] = { "4:1", "0:0", "a:1", "1:2,", "1:2:3", ":1", "1:", "0:2147483648",
                                             "100:1", "1:1,1:2,1:3,1:4,1:5", " 1:2", "1:2 " };
        for (k = 0; k < (int)(sizeof kBadP / sizeof kBadP[0]) && !why[0]; k++) {
            if (lcp_picks_parse(kBadP[k], type, serial, 4) >= 0) WHY("Uebergabe \"%s\" angenommen", kBadP[k]);
        }
        if (!why[0] && lcp_picks_parse("", type, serial, 4) != 0) WHY("leere Uebergabe");
    }
    C_RES("79e W839 campaign_carryover: Rumpf wie parse_choice, leere Auswahl nur ausdruecklich bestaetigt", why);

    /* 79f: Auswahl gegen die Grenzen (Gen 1 / Gen 2), Beispiel Uebertrag offen */
    why[0] = '\0';
    lcp_fixture(1, 1800000000LL, buf, sizeof buf);
    rc = parse_str(buf, &p);
    if (rc != 0 || !p.carry.have || p.carry.ncand != 9) WHY("Beispiel: rc %d ncand %d", rc, p.carry.ncand);
    if (!why[0]) {
        int s1[] = { 0, 1, 2, 4 }, s2[] = { 0, 1, 2, 3 }, s3[] = { 4, 5 }, s4[] = { 0, 1, 2, 3, 4 }, s5[] = { 0, 0 };
        int g1, g2;
        if (lcp_pick_check(&p.carry, s1, 4, &g1, &g2) != LCP_PICK_OK || g1 != 3 || g2 != 1) WHY("3+1");
        if (!why[0] && lcp_pick_check(&p.carry, s2, 4, &g1, &g2) != LCP_PICK_GEN1) WHY("4 Gen 1");
        if (!why[0] && lcp_pick_check(&p.carry, s3, 2, &g1, &g2) != LCP_PICK_GEN2) WHY("2 Gen 2");
        if (!why[0] && lcp_pick_check(&p.carry, s3, 0, &g1, &g2) != LCP_PICK_EMPTY) WHY("leer");
        if (!why[0] && lcp_pick_check(&p.carry, s4, 5, &g1, &g2) != LCP_PICK_MANY) WHY("5");
        if (!why[0] && lcp_pick_check(&p.carry, s5, 2, &g1, &g2) != LCP_PICK_BAD) WHY("doppelt");
        p.carry.max_gen2 = 0; /* ohne Rang: kein Gen 2 */
        if (!why[0] && lcp_pick_check(&p.carry, s3, 1, &g1, &g2) != LCP_PICK_GEN2) WHY("ohne Rang Gen 2");
    }
    C_RES("79f W839 Uebertrag: Auswahl gegen die Grenzen (3 Gen 1 + 1 Gen 2, ohne Rang kein Gen 2)", why);

    /* 79g: Frist/Entscheidung, Hinweis-Daten, alle Beispiele lesbar */
    why[0] = '\0';
    for (k = 0; k < 4 && !why[0]; k++) {
        lcp_fixture(k, 1800000000LL, buf, sizeof buf);
        if (parse_str(buf, &p) != 0 || p.state != LCP_ST_OK || p.nclaim != 2 || p.nhangar != 2 || p.npurch != 5 ||
            p.carry.have != (k > 0))
            WHY("Beispiel %d", k);
        if (!why[0] && k > 0 && p.carry.decided != (k == 2 ? LCP_DEC_PILOT : k == 3 ? LCP_DEC_AUTO : LCP_DEC_NONE))
            WHY("Beispiel %d: decided %d", k, p.carry.decided);
        if (!why[0] && lcp_carry_open(&p.carry, 1800000000LL) != (k == 1)) WHY("Beispiel %d: offen", k);
        if (!why[0] && lcp_voucher_newest(&p) != 1800000000LL - 3 * 3600) WHY("neuester Schein");
    }
    lcp_fixture(1, 1800000000LL, buf, sizeof buf);
    parse_str(buf, &p);
    if (!why[0] && (lcp_carry_open(&p.carry, p.carry.deadline) || !lcp_carry_open(&p.carry, p.carry.deadline - 1)))
        WHY("Frist genau");
    p.state = LCP_ST_OFF;
    if (!why[0] && lcp_voucher_newest(&p) != 0) WHY("Schein ohne Daten");
    C_RES("79g W839 Uebertrag: Frist, eigene Wahl/Automatik, Hinweis-Daten (neuer Schein), Beispiele", why);

    /* 79h: Konto-Weg ohne Netz: kein Konto -> no_account, ungueltige/leere unbestaetigte Auswahl -> bad */
    why[0] = '\0';
    {
        lach_res_t *res = (lach_res_t *)calloc(1, sizeof *res);
        char tmp[MAX_PATH], dir[MAX_PATH + 64], e[48];
        DWORD tl = GetTempPathA(sizeof tmp, tmp);
        _snprintf_s(dir, sizeof dir, _TRUNCATE, "%ssb_w839_selftest_%lu", tl ? tmp : ".\\", GetCurrentProcessId());
        CreateDirectoryA(dir, NULL); /* leerer Ordner: keine Schluesseldatei */
        if (!res) WHY("Speicher");
        if (!why[0]) {
            rc = lach_run("camp-carry", dir, NULL, "", "", 3, 10000, NULL, res, e, sizeof e);
            if (rc != 1 || strcmp(e, "bad") != 0) WHY("leer ohne Bestaetigung: rc %d err %s", rc, e);
        }
        if (!why[0]) {
            rc = lach_run("camp-carry", dir, NULL, "4:1", "", 3, 10000, NULL, res, e, sizeof e);
            if (rc != 1 || strcmp(e, "bad") != 0) WHY("Typ 4: rc %d err %s", rc, e);
        }
        if (!why[0]) {
            rc = lach_run("camp-carry", dir, NULL, "0:1", "none", 3, 10000, NULL, res, e, sizeof e);
            if (rc != 1 || strcmp(e, "bad") != 0) WHY("Auswahl + none: rc %d err %s", rc, e);
        }
        if (!why[0]) {
            rc = lach_run("camp-carry", dir, NULL, "", "none", 3, 10000, NULL, res, e, sizeof e);
            if (rc != 1 || (strcmp(e, "no_account") != 0 && strcmp(e, "off") != 0)) WHY("ohne Konto: rc %d err %s", rc, e);
        }
        if (!why[0]) {
            rc = lach_run("camp-pilot", dir, NULL, NULL, NULL, 0, 10000, NULL, res, e, sizeof e);
            if (rc != 1 || (strcmp(e, "no_account") != 0 && strcmp(e, "off") != 0) || res->camp.ok)
                WHY("Pilot ohne Konto: rc %d err %s", rc, e);
        }
        RemoveDirectoryA(dir);
        free(res);
    }
    C_RES("79h W839 Konto-Weg: ohne Konto kein Netz, unbestaetigte leere/ungueltige Auswahl abgelehnt", why);

    /* 79k: W924 (K22) Items: Index 0..29 einmal, Anzahl 1..99, kaputte Eintraege fallen weg, sortiert; Namen */
    why[0] = '\0';
    {
        static const char kItems[] =
            "{\"ok\": true, \"state\": \"ok\", \"round\": 1, \"turn\": 2, \"side\": \"hsd\", \"items\": ["
            "{\"item\": 29, \"count\": 99}, {\"item\": 30, \"count\": 1}, {\"item\": -1, \"count\": 1}, "
            "{\"item\": 3, \"count\": 100}, {\"item\": 4, \"count\": 0}, {\"item\": 5}, {\"count\": 2}, "
            "{\"item\": \"6\", \"count\": 1}, {\"item\": true, \"count\": 1}, {\"item\": 7, \"count\": 1.5}, 7, null, "
            "{\"item\": 15, \"count\": 3}, {\"item\": 15, \"count\": 9}]}";
        rc = parse_str(kItems, &p);
        /* steelnet schreibt "item" immer (campdata._items); ohne "item" faellt der Eintrag weg */
        if (rc != 0 || p.nitem != 2) WHY("rc %d nitem %d", rc, p.nitem);
        if (!why[0] && (p.item[0].item != 15 || p.item[0].count != 3 || p.item[1].item != 29 || p.item[1].count != 99))
            WHY("Eintraege %d:%d %d:%d", p.item[0].item, p.item[0].count, p.item[1].item, p.item[1].count);
        if (!why[0] && (parse_str("{\"ok\": true, \"state\": \"ok\", \"items\": \"x\"}", &p) != 0 || p.nitem != 0))
            WHY("items kein Feld");
        if (!why[0] && (parse_str("{\"ok\": true, \"state\": \"ok\"}", &p) != 0 || p.nitem != 0)) WHY("ohne items");
        lcp_fixture(0, 1800000000LL, buf, sizeof buf);
        if (!why[0] && (parse_str(buf, &p) != 0 || p.nitem != 5 || p.item[0].item != 0 || p.item[4].item != 26))
            WHY("Beispiel 0: nitem %d", p.nitem);
        lcp_fixture(1, 1800000000LL, buf, sizeof buf);
        if (!why[0] && (parse_str(buf, &p) != 0 || p.nitem != 0)) WHY("Beispiel 1 ohne Items");
        if (!why[0] && (strcmp(lcp_item_name(0), "Adv. Balancer Lv1") != 0 || strcmp(lcp_item_name(15), "Supply Battalion Lv1") != 0 ||
                        strcmp(lcp_item_name(29), "Surveillance System") != 0 || lcp_item_name(30)[0] || lcp_item_name(-1)[0]))
            WHY("Namen");
    }
    C_RES("79k W924 Items: Index 0..29 einmal, Anzahl 1..99, kaputte Eintraege weg, sortiert, Namen", why);
}
