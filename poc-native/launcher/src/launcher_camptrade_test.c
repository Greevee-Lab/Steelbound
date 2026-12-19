/* launcher_camptrade_test.c - W850 KAMP-HANDEL: Selbsttest des Handels ohne Netz (Faelle 80a-80g).
 * Beispiele: die Antwort von steelnet fuer die W850-Testdaten (net/steelnet/tests/test_w850_trade.py raw_board durch
 * tradedata.view, mit "ok": true - genau so liefert die Konto-API sie aus), Leerzustaende (tradedata.empty), kaputte
 * Antworten, die Rumpf-Pruefung wie tradedata.parse_offer/_withdraw/_accept, die 30-%-Regel wie der Kampagnenserver
 * (hangar::values_close) und der Konto-Weg ohne Netz. Nur im Test-/Entwickler-Launcher. ASCII. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_camptrade.h"
#include "launcher_acchelp.h"

#define C_OK(name) do { printf("PASS %s\n", name); fflush(stdout); (*pass)++; } while (0)
#define C_FAIL(name, ...) do { printf("FAIL %s: ", name); printf(__VA_ARGS__); printf("\n"); fflush(stdout); \
    (*fail)++; } while (0)
#define C_RES(name, why) do { if ((why)[0]) { C_FAIL(name, "%s", why); } else { C_OK(name); } } while (0)
#define WHY(...) do { if (!why[0]) { _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__); } } while (0)

/* steelnet-Antwort fuer W850 raw_board() (json.dumps(dict(ok=True, **tradedata.view(raw_board())))) */
static const char kW850Ok[] =
    "{\"ok\": true, \"state\": \"ok\", \"round\": 3, \"turn\": 5, \"turn_ends_at\": 1765800000, \"open\": true, "
    "\"side\": \"hsd\", \"used\": 145, \"capacity\": 600, \"max_open\": 5, \"vts\": [{\"type\": 15, \"serial\": 4711, "
    "\"space\": 85, \"sortied\": false, \"offered\": false}, {\"type\": 0, \"serial\": 12, \"space\": 15, \"sortied\": "
    "false, \"offered\": true}], \"offers\": [{\"offer\": \"0123456789abcdef0123456789abcdef\", \"side\": \"hsd\", "
    "\"give_type\": 11, \"give_space\": 60, \"want_type\": 15, \"want_space\": 85, \"from\": \"Alpha Wolf\", \"own\": "
    "false, \"created_at\": 1765500000, \"expires_at\": 1766104800, \"state\": \"open\", \"reason\": \"\"}, {\"offer\": "
    "\"fedcba9876543210fedcba9876543210\", \"side\": \"hsd\", \"give_type\": 11, \"give_space\": 60, \"want_type\": 15, "
    "\"want_space\": 85, \"from\": \"\", \"own\": true, \"created_at\": 1765500000, \"expires_at\": 1766104800, "
    "\"state\": \"failed\", \"reason\": \"hangar_full\"}], \"values\": [[0, 15], [15, 85]]}";

static const char kW850NoPlayer[] =
    "{\"ok\": true, \"state\": \"no_player\", \"round\": 0, \"turn\": 0, \"turn_ends_at\": 0, \"open\": false, "
    "\"side\": \"none\", \"used\": 0, \"capacity\": 0, \"max_open\": 0, \"vts\": [], \"offers\": [], \"values\": []}";

static int parse_str(const char *js, ltr_board_t *b)
{
    return ltr_parse(js, strlen(js), b);
}

/* kW850Ok mit ersetztem Teilstueck (from -> to); 0 = Teilstueck fehlt */
static int variant(const char *from, const char *to, char *out, size_t cap)
{
    const char *p = strstr(kW850Ok, from);
    if (!p) return 0;
    _snprintf_s(out, cap, _TRUNCATE, "%.*s%s%s", (int)(p - kW850Ok), kW850Ok, to, p + strlen(from));
    return 1;
}

void ltr_selftest(int *pass, int *fail)
{
    static ltr_board_t b; /* gross (120 Angebote) */
    char why[300], buf[16384], *big;
    int rc, k, n, w[LCP_VT_TYPES];
    uint32_t s;

    /* 80a: W850-Beispiel, alle Felder wie test_ok_answer */
    why[0] = '\0';
    rc = parse_str(kW850Ok, &b);
    if (rc != 0) WHY("rc %d", rc);
    if (!why[0] && (b.state != LCP_ST_OK || b.round != 3 || b.turn != 5 || b.turn_ends_at != 1765800000LL || !b.open ||
                    b.side != LCP_HSD || b.used != 145 || b.capacity != 600 || b.max_open != 5))
        WHY("Kopf: state %d round %d open %d side %d used %d", b.state, b.round, b.open, b.side, b.used);
    if (!why[0] && (b.nvt != 2 || b.vt[0].type != 15 || b.vt[0].serial != 4711 || b.vt[0].space != 85 || b.vt[0].offered ||
                    !b.vt[1].offered || b.vt[1].sortied))
        WHY("VTs: n %d", b.nvt);
    if (!why[0] && (b.noffer != 2 || strcmp(b.offer[0].handle, "0123456789abcdef0123456789abcdef") != 0 ||
                    strcmp(b.offer[0].from, "Alpha Wolf") != 0 || b.offer[0].own || b.offer[0].give_type != 11 ||
                    b.offer[0].want_space != 85 || b.offer[0].state != LTR_OS_OPEN || b.offer[0].reason != LTR_FR_NONE ||
                    b.offer[0].expires_at != 1766104800LL))
        WHY("fremdes Angebot");
    if (!why[0] && (!b.offer[1].own || b.offer[1].from[0] || b.offer[1].state != LTR_OS_FAILED ||
                    b.offer[1].reason != LTR_FR_HANGAR))
        WHY("eigenes Angebot");
    if (!why[0] && (b.value[0] != 15 || b.value[15] != 85 || b.value[11] != 0)) WHY("Werte");
    C_RES("80a W850 Handelsbrett: steelnet-Antwort (tradedata.view) vollstaendig gelesen", why);

    /* 80b: Leerzustaende und kaputte Antworten */
    why[0] = '\0';
    rc = parse_str(kW850NoPlayer, &b);
    if (rc != 0 || b.state != LCP_ST_NO_PLAYER || b.noffer || b.nvt) WHY("no_player: rc %d state %d", rc, b.state);
    {
        static const char *const kBad[] = {
            "", "[]", "{}", "{\"ok\": false}", "{\"ok\": true}", "{\"ok\": true, \"state\": {}}",
            "{\"ok\": true, \"state\": \"weird\"}", "{\"ok\": true, \"state\": \"ok\", \"round\": -1}",
            "{\"ok\": true, \"state\": \"ok\", \"side\": \"xyz\"}", "{\"ok\": true, \"state\": \"ok\", \"max_open\": 99}",
            "{\"ok\": true, \"state\": \"ok\", \"used\": \"many\"}", "{\"ok\": true, \"state\": \"ok\"} x",
        };
        for (k = 0; !why[0] && k < (int)(sizeof kBad / sizeof kBad[0]); k++) {
            rc = parse_str(kBad[k], &b);
            if (rc == 0 || b.state != LCP_ST_UNAVAILABLE || b.noffer) WHY("kaputt angenommen: %s", kBad[k]);
        }
    }
    for (k = 0; !why[0] && k < 4; k++) { /* off/unavailable/suspended/rules_off: gueltig ohne Daten */
        static const char *const kSt[] = { "off", "unavailable", "suspended", "rules_off" };
        _snprintf_s(buf, sizeof buf, _TRUNCATE, "{\"ok\": true, \"state\": \"%s\"}", kSt[k]);
        if (parse_str(buf, &b) != 0 || b.state == LCP_ST_OK || b.noffer) WHY("%s", kSt[k]);
    }
    C_RES("80b W850 Handelsbrett: Leerzustaende gueltig ohne Daten, kaputte Antworten verworfen", why);

    /* 80c: kaputte Eintraege fallen weg, Namen/Kennzeichen streng, Listen gedeckelt */
    why[0] = '\0';
    {
        static const struct {
            const char *from, *to;
            int offers, ok_from;
        } kVar[] = {
            { "\"0123456789abcdef0123456789abcdef\"", "\"0123456789ABCDEF0123456789abcdef\"", 1, 0 },
            { "\"0123456789abcdef0123456789abcdef\"", "\"0123456789abcdef0123456789abcde\"", 1, 0 },
            { "\"0123456789abcdef0123456789abcdef\"", "12345", 1, 0 },
            { "\"state\": \"open\"", "\"state\": \"weird\"", 1, 0 },
            { "\"reason\": \"\"}, {", "\"reason\": \"nope\"}, {", 1, 0 },
            { "\"give_type\": 11, \"give_space\": 60, \"want_type\": 15, \"want_space\": 85, \"from\": \"Alpha",
              "\"give_type\": 32, \"give_space\": 60, \"want_type\": 15, \"want_space\": 85, \"from\": \"Alpha", 1, 0 },
            { "\"Alpha Wolf\"", "\"x<script>\"", 2, 1 },
            { "\"Alpha Wolf\"", "\"Alpha  Wolf\"", 2, 1 },
            { "\"Alpha Wolf\"", "\"Sixteen Letters1\"", 2, 1 },
            { "\"Alpha Wolf\"", "7", 2, 1 },
        };
        for (k = 0; !why[0] && k < (int)(sizeof kVar / sizeof kVar[0]); k++) {
            if (!variant(kVar[k].from, kVar[k].to, buf, sizeof buf)) {
                WHY("Variante %d fehlt", k);
                break;
            }
            rc = parse_str(buf, &b);
            if (rc != 0 || b.noffer != kVar[k].offers) WHY("Variante %d: rc %d n %d", k, rc, b.noffer);
            if (!why[0] && kVar[k].ok_from && strcmp(b.offer[0].from, "Pilot") != 0)
                WHY("Variante %d: Name %s statt Pilot", k, b.offer[0].from);
        }
    }
    big = (char *)malloc(200000);
    if (big) { /* 150 Angebote -> 120 gelesen; Antwort ueber 64 KiB -> abgelehnt */
        size_t o = (size_t)_snprintf_s(big, 200000, _TRUNCATE, "{\"ok\": true, \"state\": \"ok\", \"offers\": [");
        for (k = 0; k < 150; k++) {
            o += (size_t)_snprintf_s(big + o, 200000 - o, _TRUNCATE,
                                     "%s{\"offer\": \"%032x\", \"side\": \"hsd\", \"give_type\": 1, \"want_type\": 0, "
                                     "\"state\": \"open\"}", k ? ", " : "", k);
        }
        _snprintf_s(big + o, 200000 - o, _TRUNCATE, "]}");
        if (strlen(big) <= LTR_RESP_MAX) {
            rc = ltr_parse(big, strlen(big), &b);
            if (rc != 0 || b.noffer != LTR_MAX_OFFERS) WHY("Deckel: rc %d n %d", rc, b.noffer);
        }
        memset(big, ' ', 70000);
        big[0] = '{';
        big[69998] = '}';
        big[69999] = '\0';
        if (!why[0] && ltr_parse(big, strlen(big), &b) == 0) WHY("ueber 64 KiB angenommen");
        free(big);
    }
    C_RES("80c W850 Handelsbrett: kaputte Eintraege fallen weg, Namen nur Gamertag-Syntax sonst Pilot, Deckel", why);

    /* 80d: Ruempfe wie tradedata.parse_* (Typ 0..31 ohne 4, Serie 1..2^31-1, Kennzeichen 32 Hex klein) */
    why[0] = '\0';
    if (!ltr_offer_body(11, 4711, 15, buf, sizeof buf) || strcmp(buf, ",\"give\":[11,4711],\"want\":15") != 0)
        WHY("Angebot: %s", buf);
    if (!why[0] && (ltr_offer_body(4, 1, 15, buf, sizeof buf) || ltr_offer_body(11, 1, 4, buf, sizeof buf) ||
                    ltr_offer_body(32, 1, 15, buf, sizeof buf) || ltr_offer_body(11, 0, 15, buf, sizeof buf) ||
                    ltr_offer_body(11, 2147483648u, 15, buf, sizeof buf) || ltr_offer_body(-1, 1, 15, buf, sizeof buf)))
        WHY("ungueltiges Angebot gebaut");
    if (!why[0] && (!ltr_withdraw_body("0123456789abcdef0123456789abcdef", buf, sizeof buf) ||
                    strcmp(buf, ",\"offer\":\"0123456789abcdef0123456789abcdef\"") != 0))
        WHY("Zurueckziehen: %s", buf);
    if (!why[0] && (!ltr_accept_body("0123456789abcdef0123456789abcdef", 9, buf, sizeof buf) ||
                    strcmp(buf, ",\"offer\":\"0123456789abcdef0123456789abcdef\",\"serial\":9") != 0))
        WHY("Annehmen: %s", buf);
    {
        static const char *const kBadH[] = { "", "x", "0123456789ABCDEF0123456789abcdef", "0123456789abcdef0123456789abcde",
                                             "0123456789abcdef0123456789abcdef0", "01234567-89ab-cdef-0123-456789abcdef",
                                             "0123456789abcdef0123456789abcdeg", "\"23456789abcdef0123456789abcdef\"" };
        for (k = 0; !why[0] && k < (int)(sizeof kBadH / sizeof kBadH[0]); k++) {
            if (ltr_withdraw_body(kBadH[k], buf, sizeof buf) || ltr_accept_body(kBadH[k], 1, buf, sizeof buf))
                WHY("Kennzeichen angenommen: %s", kBadH[k]);
        }
    }
    if (!why[0] && (ltr_accept_body("0123456789abcdef0123456789abcdef", 0, buf, sizeof buf) ||
                    ltr_withdraw_body(NULL, buf, sizeof buf)))
        WHY("Serie 0 / NULL");
    if (!why[0] && (!ltr_status_known("ok") || !ltr_status_known("no_offer") || !ltr_status_known("failed") ||
                    ltr_status_known("OK") || ltr_status_known("")))
        WHY("Statuswoerter");
    C_RES("80d W850 Ruempfe: Angebot/Zurueckziehen/Annehmen wie tradedata.parse_*, Ungueltiges nie gebaut", why);

    /* 80e: 30-%-Regel wie der Server (Konzept: 60 fuer 60 ja, 85 fuer 10 nein; 60/45 ja, 60/40 nein) */
    why[0] = '\0';
    {
        static const int kT[][3] = { { 60, 60, 1 }, { 85, 10, 0 }, { 100, 70, 1 }, { 70, 100, 1 }, { 100, 69, 0 },
                                     { 60, 45, 1 }, { 60, 40, 0 }, { 0, 10, 0 }, { 10, 0, 0 }, { 85, 60, 1 } };
        for (k = 0; k < (int)(sizeof kT / sizeof kT[0]); k++) {
            if (ltr_values_close(kT[k][0], kT[k][1]) != kT[k][2]) WHY("%d fuer %d", kT[k][0], kT[k][1]);
        }
    }
    parse_str(kW850Ok, &b);
    b.value[1] = 15;
    b.value[11] = 60;
    b.value[19] = 85;
    n = ltr_wants(&b, 15, w, LCP_VT_TYPES); /* 85: 60 (11) und 85 (19) ja, 15 (0, 1) nein, nicht 15 selbst */
    if (!why[0] && (n != 2 || w[0] != 11 || w[1] != 19)) WHY("Wunsch-Typen fuer 85: n %d", n);
    n = ltr_wants(&b, 4, w, LCP_VT_TYPES);
    if (!why[0] && n != 0) WHY("Typ 4");
    C_RES("80e W850 30-%-Regel wie der Kampagnenserver, Wunsch-Typen nur mit bekannten Werten", why);

    /* 80f: eigenes freies VT fuer eine Annahme; Annahme nur wenn moeglich */
    why[0] = '\0';
    parse_str(kW850Ok, &b);
    if (!ltr_give_for(&b, 15, &s) || s != 4711) WHY("freier Quasar");
    if (!why[0] && ltr_give_for(&b, 0, &s)) WHY("angebotener VT gilt als frei");
    if (!why[0] && !ltr_can_accept(&b, &b.offer[0])) WHY("Annahme moeglich");
    if (!why[0] && ltr_can_accept(&b, &b.offer[1])) WHY("eigenes Angebot annehmbar");
    b.used = 590; /* 590 - 85 + 60 = 565: passt */
    if (!why[0] && !ltr_can_accept(&b, &b.offer[0])) WHY("Hangar 565");
    b.offer[0].give_space = 100; /* 590 - 85 + 100 = 605 */
    if (!why[0] && ltr_can_accept(&b, &b.offer[0])) WHY("Hangar 605");
    b.offer[0].give_space = 60;
    b.open = 0;
    if (!why[0] && ltr_can_accept(&b, &b.offer[0])) WHY("Handel zu");
    b.open = 1;
    b.vt[0].sortied = 1;
    if (!why[0] && ltr_can_accept(&b, &b.offer[0])) WHY("VT im Einsatz");
    if (!why[0] && ltr_own_open(&b) != 0) WHY("eigene offene");
    C_RES("80f W850 Annahme: eigenes freies VT des Wunsch-Typs, Hangar, Handel offen, nie das eigene", why);

    /* 80g: Konto-Weg ohne Netz: Ungueltiges -> bad (vor allem anderen), ohne Konto -> no_account */
    why[0] = '\0';
    {
        lach_res_t *res = (lach_res_t *)calloc(1, sizeof *res);
        char tmp[MAX_PATH], dir[MAX_PATH + 64], e[48];
        DWORD tl = GetTempPathA(sizeof tmp, tmp);
        _snprintf_s(dir, sizeof dir, _TRUNCATE, "%ssb_w850_selftest_%lu", tl ? tmp : ".\\", GetCurrentProcessId());
        CreateDirectoryA(dir, NULL); /* leerer Ordner: keine Schluesseldatei */
        if (!res) WHY("Speicher");
        if (!why[0]) {
            rc = lach_run("camp-trade-offer", dir, "4:1", NULL, NULL, 15, 10000, NULL, res, e, sizeof e);
            if (rc != 1 || strcmp(e, "bad") != 0) WHY("Typ 4: rc %d err %s", rc, e);
        }
        if (!why[0]) {
            rc = lach_run("camp-trade-offer", dir, "11:1x", NULL, NULL, 15, 10000, NULL, res, e, sizeof e);
            if (rc != 1 || strcmp(e, "bad") != 0) WHY("Serie mit Anhang: rc %d err %s", rc, e);
        }
        if (!why[0]) {
            rc = lach_run("camp-trade-accept", dir, "0123456789ABCDEF0123456789abcdef", NULL, NULL, 9, 10000, NULL, res,
                          e, sizeof e);
            if (rc != 1 || strcmp(e, "bad") != 0) WHY("Kennzeichen gross: rc %d err %s", rc, e);
        }
        if (!why[0]) {
            rc = lach_run("camp-trade-withdraw", dir, "../x", NULL, NULL, 0, 10000, NULL, res, e, sizeof e);
            if (rc != 1 || strcmp(e, "bad") != 0) WHY("Kennzeichen kaputt: rc %d err %s", rc, e);
        }
        if (!why[0]) {
            rc = lach_run("camp-trade-steal", dir, NULL, NULL, NULL, 0, 10000, NULL, res, e, sizeof e);
            if (rc != 1 || strcmp(e, "bad") != 0) WHY("unbekannter Auftrag: rc %d err %s", rc, e);
        }
        if (!why[0]) {
            rc = lach_run("camp-trade-accept", dir, "0123456789abcdef0123456789abcdef", NULL, NULL, 9, 10000, NULL, res,
                          e, sizeof e);
            if (rc != 1 || (strcmp(e, "no_account") != 0 && strcmp(e, "off") != 0)) WHY("ohne Konto: rc %d err %s", rc, e);
        }
        if (!why[0]) {
            rc = lach_run("camp-trade", dir, NULL, NULL, NULL, 0, 10000, NULL, res, e, sizeof e);
            if (rc != 1 || (strcmp(e, "no_account") != 0 && strcmp(e, "off") != 0) || res->trade.ok)
                WHY("Brett ohne Konto: rc %d err %s", rc, e);
        }
        RemoveDirectoryA(dir);
        free(res);
    }
    C_RES("80g W850 Konto-Weg: Ungueltiges nie ins Netz (bad), ohne Konto kein Netz", why);
}
