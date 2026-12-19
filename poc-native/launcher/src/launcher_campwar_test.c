/* launcher_campwar_test.c - W827 KAMP-K40/K42: Selbsttest der Datenschicht des Kampagnen-Tabs ohne Netz (Faelle
 * 78a-78l, optional 78x) und Beispieldaten fuer Bilder/GUI-Selbsttest. Attrappen-Transport (Antworten nach Pfad,
 * Zaehler). Die Beispieldaten sind erfunden und folgen sbcampaign docs/SCHEMA2.md (W822, offener Krieg nach Konzept
 * §11.5): Regionen und Lore-Namen wie im Konzept §11.4, keine Spieler- oder Testerdaten. Nur im Test-/Entwickler-
 * Launcher. ASCII. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_campwar.h"
#include "launcher_u8.h" /* W908: u8_GetEnv */

#define C_OK(name) do { printf("PASS %s\n", name); fflush(stdout); (*pass)++; } while (0)
#define C_FAIL(name, ...) do { printf("FAIL %s: ", name); printf(__VA_ARGS__); printf("\n"); fflush(stdout); \
    (*fail)++; } while (0)
#define C_RES(name, why) do { if ((why)[0]) { C_FAIL(name, "%s", why); } else { C_OK(name); } } while (0)
#define WHY(...) do { if (!why[0]) { _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__); } } while (0)

/* ---------------- Beispieldaten (SCHEMA2.md) ---------------- */
#define FX_CAMP "steelbound-s1"
#define FX_HEAD(kind)                                                                                                \
    "{\"schema\":2,\"kind\":\"" kind "\",\"generated_at\":\"2026-12-14T06:00:00Z\","                               \
    "\"campaign\":{\"id\":\"" FX_CAMP "\",\"name\":\"Steelbound Campaign\"},"
#define FX_MAP                                                                                                       \
    "\"map\":{\"id\":\"hai-shi-dao\",\"name\":\"Hai Shi Dao\",\"regions\":["                                        \
    "{\"id\":\"xin-feng-tian\",\"name\":\"Xin Feng Tian\",\"hq\":\"hsd\",\"start\":\"hsd\","                        \
    "\"neighbours\":[\"wei-gu-pass\",\"jian-da\"]},"                                                               \
    "{\"id\":\"jian-da\",\"name\":\"Jian Da\",\"hq\":null,\"start\":\"hsd\","                                       \
    "\"neighbours\":[\"xin-feng-tian\",\"wei-gu-pass\",\"zhong-huan-plains\",\"hong-shan\"]},"                      \
    "{\"id\":\"wei-gu-pass\",\"name\":\"Wei Gu Pass\",\"hq\":null,\"start\":\"hsd\","                               \
    "\"neighbours\":[\"com-dang\",\"xin-feng-tian\",\"zhong-huan-plains\",\"jian-da\"]},"                           \
    "{\"id\":\"com-dang\",\"name\":\"Com D'Ang\",\"hq\":null,\"start\":\"rb\","                                     \
    "\"neighbours\":[\"er-ting-highlands\",\"wei-gu-pass\",\"ji-feng-basin\",\"zhong-huan-plains\"]},"              \
    "{\"id\":\"zhong-huan-plains\",\"name\":\"Zhong Huan Plains\",\"hq\":null,\"start\":null,"                      \
    "\"neighbours\":[\"ji-feng-basin\",\"com-dang\",\"wei-gu-pass\",\"sha-wan-hills\",\"hong-shan\",\"jian-da\"]}," \
    "{\"id\":\"hong-shan\",\"name\":\"Hong Shan\",\"hq\":null,\"start\":null,"                                      \
    "\"neighbours\":[\"zhong-huan-plains\",\"jian-da\",\"sha-wan-hills\"]},"                                       \
    "{\"id\":\"er-ting-highlands\",\"name\":\"Er Ting Highlands\",\"hq\":\"rb\",\"start\":\"rb\","                  \
    "\"neighbours\":[\"com-dang\",\"tisho-rin\",\"ji-feng-basin\"]},"                                              \
    "{\"id\":\"tisho-rin\",\"name\":\"Tisho Rin\",\"hq\":null,\"start\":\"rb\","                                    \
    "\"neighbours\":[\"er-ting-highlands\",\"ji-feng-basin\",\"lo-gui\"]},"                                        \
    "{\"id\":\"ji-feng-basin\",\"name\":\"Ji Feng Basin\",\"hq\":null,\"start\":\"prf\","                           \
    "\"neighbours\":[\"er-ting-highlands\",\"tisho-rin\",\"com-dang\",\"zhong-huan-plains\",\"lo-gui\","            \
    "\"sha-wan-hills\"]},"                                                                                         \
    "{\"id\":\"sha-wan-hills\",\"name\":\"Sha Wan Hills\",\"hq\":null,\"start\":\"prf\","                           \
    "\"neighbours\":[\"zhong-huan-plains\",\"ji-feng-basin\",\"lo-gui\",\"hong-shan\"]},"                          \
    "{\"id\":\"lo-gui\",\"name\":\"Lo Gui\",\"hq\":\"prf\",\"start\":\"prf\","                                      \
    "\"neighbours\":[\"tisho-rin\",\"ji-feng-basin\",\"sha-wan-hills\"]}]}"
/* ein entschiedener Turn der Chronik */
#define FX_CH(week, round, turn, place, won, poss, ev, change)                                                       \
    "{\"week\":" week ",\"round\":" round ",\"turn\":" turn ",\"placement\":" place ",\"won\":" won                \
    ",\"possible\":" poss ",\"event\":\"" ev "\",\"change\":" change "}"
#define FX_CHG(region, from, to, hq) "{\"region\":\"" region "\",\"from\":" from ",\"to\":\"" to "\",\"hq\":" hq "}"
#define FX_SIDE(id, name, n, hq, in_war, out, wins)                                                                  \
    "{\"id\":\"" id "\",\"name\":\"" name "\",\"regions\":" n ",\"hq\":" hq ",\"in_war\":" in_war                  \
    ",\"out_week\":" out ",\"turn_wins\":" wins "}"

/* Krieg 1, Woche 3 laeuft (Round 1, Turn 3: RB steigt ein) */
#define FX_W0_CHRON                                                                                                  \
    "\"chronicle\":["                                                                                              \
    FX_CH("1", "1", "1", "[\"prf\",\"hsd\"]", "[0,1,0]", "[3,3,0]", "neutral_taken",                               \
          FX_CHG("zhong-huan-plains", "null", "prf", "false")) ","                                                 \
    FX_CH("2", "1", "2", "[\"hsd\",\"prf\"]", "[2,1,0]", "[3,3,0]", "region_taken",                                \
          FX_CHG("zhong-huan-plains", "\"prf\"", "hsd", "false")) "]"
#define FX_W0_OWNERS                                                                                                 \
    "\"owners\":{\"xin-feng-tian\":\"hsd\",\"jian-da\":\"hsd\",\"wei-gu-pass\":\"hsd\",\"com-dang\":\"rb\","        \
    "\"zhong-huan-plains\":\"hsd\",\"hong-shan\":null,\"er-ting-highlands\":\"rb\",\"tisho-rin\":\"rb\","           \
    "\"ji-feng-basin\":\"prf\",\"sha-wan-hills\":\"prf\",\"lo-gui\":\"prf\"}"
static const char kFxWar0[] =
    FX_HEAD("war")
    "\"war\":{\"number\":1,\"status\":\"running\",\"started_at\":\"2026-11-23T06:00:00Z\",\"ended_at\":null,"
    "\"winner\":null,\"weeks\":2,\"first\":{\"season\":1,\"round\":1,\"turn\":1},"
    "\"current\":{\"week\":3,\"round\":1,\"turn\":3}},"
    "\"sides\":[" FX_SIDE("hsd", "HSD", "4", "true", "true", "null", "1") ","
    FX_SIDE("prf", "PRF", "3", "true", "true", "null", "1") "," FX_SIDE("rb", "RB", "3", "true", "true", "null", "0") "],"
    "\"order\":[\"hsd\",\"prf\",\"rb\"]," FX_MAP "," FX_W0_OWNERS ","
    "\"live\":{\"week\":3,\"round\":1,\"turn\":3,\"ends_at\":\"2026-12-14T06:00:00Z\","
    "\"placement\":[\"rb\",\"hsd\",\"prf\"],\"won\":[1,0,1],\"possible\":[3,3,3],\"points\":[140,0,152],"
    "\"change\":" FX_CHG("ji-feng-basin", "\"prf\"", "rb", "false") ",\"war_won\":null,"
    "\"owners\":{},\"options\":[]},"
    "\"rounds\":[{\"season\":1,\"round\":1,\"first_week\":1,\"last_week\":2,"
    "\"archive\":\"rounds/season-1-round-1.json\"}]," FX_W0_CHRON ","
    "\"leaderboards\":{\"overall\":[]},\"vt_mix\":{},\"totals\":{\"battles\":37,\"pilots\":18}}\n";

/* Krieg 2, Woche 14 laeuft: RB ist ausgeschieden (Woche 7), PRF haelt nur noch sein HQ, HSD grenzt daran */
#define FX_NOCH(week, round, turn, place, poss) FX_CH(week, round, turn, place, "[0,0,0]", poss, "no_change", "null")
#define FX_W1_CHRON                                                                                                  \
    "\"chronicle\":["                                                                                              \
    FX_CH("1", "1", "1", "[\"hsd\",\"prf\"]", "[1,0,0]", "[3,3,0]", "neutral_taken",                               \
          FX_CHG("zhong-huan-plains", "null", "hsd", "false")) ","                                                 \
    FX_NOCH("2", "1", "2", "[\"hsd\",\"prf\"]", "[3,3,0]") ","                                                       \
    FX_CH("3", "1", "3", "[\"hsd\",\"prf\",\"rb\"]", "[2,1,0]", "[3,3,3]", "region_taken",                         \
          FX_CHG("com-dang", "\"rb\"", "hsd", "false")) ","                                                        \
    FX_CH("4", "1", "4", "[\"hsd\",\"rb\",\"prf\"]", "[2,1,0]", "[3,3,3]", "region_taken",                         \
          FX_CHG("ji-feng-basin", "\"prf\"", "hsd", "false")) ","                                                  \
    FX_CH("5", "1", "5", "[\"hsd\",\"prf\",\"rb\"]", "[2,1,0]", "[3,3,3]", "region_taken",                         \
          FX_CHG("tisho-rin", "\"rb\"", "hsd", "false")) ","                                                       \
    FX_NOCH("6", "1", "6", "[\"hsd\",\"prf\",\"rb\"]", "[3,3,3]") ","                                                \
    FX_CH("7", "1", "7", "[\"hsd\",\"prf\",\"rb\"]", "[2,1,0]", "[3,3,3]", "hq_fallen",                            \
          FX_CHG("er-ting-highlands", "\"rb\"", "hsd", "true")) ","                                                \
    FX_CH("8", "1", "8", "[\"hsd\",\"prf\"]", "[2,0,0]", "[3,3,3]", "region_taken",                                \
          FX_CHG("sha-wan-hills", "\"prf\"", "hsd", "false")) ","                                                  \
    FX_NOCH("9", "2", "1", "[\"hsd\",\"prf\"]", "[3,3,0]") "," FX_NOCH("10", "2", "2", "[\"hsd\",\"prf\"]", "[3,3,0]") "," \
    FX_NOCH("11", "2", "3", "[\"hsd\",\"prf\"]", "[3,3,3]") "," FX_NOCH("12", "2", "4", "[\"hsd\",\"prf\"]", "[3,3,3]") "," \
    FX_NOCH("13", "2", "5", "[\"hsd\",\"prf\"]", "[3,3,3]")
#define FX_W1_OWNERS                                                                                                 \
    "\"owners\":{\"xin-feng-tian\":\"hsd\",\"jian-da\":\"hsd\",\"wei-gu-pass\":\"hsd\",\"com-dang\":\"hsd\","       \
    "\"zhong-huan-plains\":\"hsd\",\"hong-shan\":null,\"er-ting-highlands\":\"hsd\",\"tisho-rin\":\"hsd\","         \
    "\"ji-feng-basin\":\"hsd\",\"sha-wan-hills\":\"hsd\",\"lo-gui\":\"prf\"}"
static const char kFxWar1[] =
    FX_HEAD("war")
    "\"war\":{\"number\":2,\"status\":\"running\",\"started_at\":\"2026-09-07T06:00:00Z\",\"ended_at\":null,"
    "\"winner\":null,\"weeks\":13,\"first\":{\"season\":1,\"round\":1,\"turn\":1},"
    "\"current\":{\"week\":14,\"round\":2,\"turn\":6}},"
    "\"sides\":[" FX_SIDE("hsd", "HSD", "9", "true", "true", "null", "6") ","
    FX_SIDE("prf", "PRF", "1", "true", "true", "null", "0") "," FX_SIDE("rb", "RB", "0", "false", "false", "7", "0") "],"
    "\"order\":[\"hsd\",\"prf\",\"rb\"]," FX_MAP "," FX_W1_OWNERS ","
    "\"live\":{\"week\":14,\"round\":2,\"turn\":6,\"ends_at\":\"2026-12-14T06:00:00Z\","
    "\"placement\":[\"hsd\",\"prf\"],\"won\":[1,0,0],\"possible\":[3,3,3],\"points\":[158,0,0],"
    "\"change\":" FX_CHG("lo-gui", "\"prf\"", "hsd", "true") ",\"war_won\":null,\"owners\":{},\"options\":[]},"
    "\"rounds\":[]," FX_W1_CHRON "]," "\"totals\":{\"battles\":412,\"pilots\":23}}";

/* Krieg 2 beendet: PRF scheidet in Woche 14 aus, HSD nimmt in Woche 15 die letzte Region */
static const char kFxWar2[] =
    FX_HEAD("war")
    "\"war\":{\"number\":2,\"status\":\"ended\",\"started_at\":\"2026-09-07T06:00:00Z\","
    "\"ended_at\":\"2026-12-21T06:00:00Z\",\"winner\":\"hsd\",\"weeks\":15,\"first\":null,\"current\":null},"
    "\"sides\":[" FX_SIDE("hsd", "HSD", "11", "true", "true", "null", "8") ","
    FX_SIDE("prf", "PRF", "0", "false", "false", "14", "0") "," FX_SIDE("rb", "RB", "0", "false", "false", "7", "0") "],"
    "\"order\":[\"hsd\",\"prf\",\"rb\"]," FX_MAP ","
    "\"owners\":{\"xin-feng-tian\":\"hsd\",\"jian-da\":\"hsd\",\"wei-gu-pass\":\"hsd\",\"com-dang\":\"hsd\","
    "\"zhong-huan-plains\":\"hsd\",\"hong-shan\":\"hsd\",\"er-ting-highlands\":\"hsd\",\"tisho-rin\":\"hsd\","
    "\"ji-feng-basin\":\"hsd\",\"sha-wan-hills\":\"hsd\",\"lo-gui\":\"hsd\"},\"live\":null,\"rounds\":[],"
    FX_W1_CHRON ","
    FX_CH("14", "2", "6", "[\"hsd\",\"prf\"]", "[1,0,0]", "[3,3,3]", "hq_fallen", FX_CHG("lo-gui", "\"prf\"", "hsd", "true")) ","
    FX_CH("15", "2", "7", "[\"hsd\"]", "[2,0,0]", "[3,0,0]", "war_won", FX_CHG("hong-shan", "null", "hsd", "false")) "],"
    "\"totals\":{\"battles\":455,\"pilots\":23}}";
/* W881 Regel b: Krieg 2 entschieden (HSD haelt nach Woche 15 alles), laeuft aber bis zum Ende der Round weiter;
 * laufender Turn = Round 2, Turn 8 mit Operationsnamen (Platzhalter fuer den Export von W880, KRIEG_UND_KAMPAGNE §3.5) */
#define FX_W3_LIVE(op)                                                                                               \
    "\"live\":{\"week\":16,\"round\":2,\"turn\":8,\"operation\":" op ",\"ends_at\":\"2026-12-14T06:00:00Z\","     \
    "\"placement\":[\"hsd\"],\"won\":[1,0,0],\"possible\":[3,0,0],\"points\":[96,0,0],\"change\":null,"            \
    "\"war_won\":null,\"owners\":{},\"options\":[]},"
#define FX_W3(op)                                                                                                    \
    FX_HEAD("war")                                                                                                 \
    "\"war\":{\"number\":2,\"status\":\"running\",\"started_at\":\"2026-09-07T06:00:00Z\",\"ended_at\":null,"      \
    "\"winner\":null,\"weeks\":15,\"first\":{\"season\":1,\"round\":1,\"turn\":1},"                                \
    "\"current\":{\"week\":16,\"round\":2,\"turn\":8}},"                                                           \
    "\"sides\":[" FX_SIDE("hsd", "HSD", "11", "true", "true", "null", "8") ","                                     \
    FX_SIDE("prf", "PRF", "0", "false", "false", "14", "0") "," FX_SIDE("rb", "RB", "0", "false", "false", "7", "0") "]," \
    "\"order\":[\"hsd\",\"prf\",\"rb\"]," FX_MAP ","                                                                \
    "\"owners\":{\"xin-feng-tian\":\"hsd\",\"jian-da\":\"hsd\",\"wei-gu-pass\":\"hsd\",\"com-dang\":\"hsd\","       \
    "\"zhong-huan-plains\":\"hsd\",\"hong-shan\":\"hsd\",\"er-ting-highlands\":\"hsd\",\"tisho-rin\":\"hsd\","      \
    "\"ji-feng-basin\":\"hsd\",\"sha-wan-hills\":\"hsd\",\"lo-gui\":\"hsd\"}," FX_W3_LIVE(op) "\"rounds\":[],"      \
    FX_W1_CHRON ","                                                                                                \
    FX_CH("14", "2", "6", "[\"hsd\",\"prf\"]", "[1,0,0]", "[3,3,3]", "hq_fallen", FX_CHG("lo-gui", "\"prf\"", "hsd", "true")) "," \
    FX_CH("15", "2", "7", "[\"hsd\"]", "[2,0,0]", "[3,0,0]", "war_won", FX_CHG("hong-shan", "null", "hsd", "false")) "]," \
    "\"totals\":{\"battles\":471,\"pilots\":23}}"
static const char kFxWar3[] = FX_W3("\"Cobalt\"");

#define FX_INDEX(cur, w2)                                                                                            \
    FX_HEAD("war_index") "\"current\":" cur ",\"wars\":[{\"war\":1,\"status\":\"ended\","                          \
    "\"started_at\":\"2026-06-01T06:00:00Z\",\"ended_at\":\"2026-09-07T06:00:00Z\",\"weeks\":14,"                   \
    "\"winner\":\"prf\",\"path\":\"1/war.json\"}" w2 "]}"
static const char kFxIndex0[] = FX_INDEX("1", "");
static const char kFxIndex2[] = FX_INDEX("2", ",{\"war\":2,\"status\":\"running\",\"started_at\":\"2026-09-07T06:00:00Z\","
                                              "\"ended_at\":null,\"weeks\":13,\"winner\":null,\"path\":\"2/war.json\"}");

static const char kFxMain[] =
    "{\"schema\":1,\"generated_at\":\"2026-12-11T12:00:00Z\","
    "\"campaign\":{\"id\":\"" FX_CAMP "\",\"name\":\"Steelbound Campaign\",\"season\":\"Season 1\"},"
    "\"period\":{\"round\":2,\"turn\":6,\"turns_per_round\":8},"
    "\"sides\":[{\"id\":\"hsd\",\"name\":\"HSD\",\"active\":19,\"enlisted\":21},"
    "{\"id\":\"prf\",\"name\":\"PRF\",\"active\":17,\"enlisted\":19},"
    "{\"id\":\"rb\",\"name\":\"RB\",\"active\":11,\"enlisted\":14}],"
    "\"pilots\":[{\"pilot\":\"Nightjar\",\"slug\":\"nightjar\",\"side\":\"hsd\","
    "\"round\":{\"sorties\":20,\"wins\":13,\"kills\":50}},"
    "{\"pilot\":\"Kestrel\",\"slug\":\"kestrel\",\"side\":\"rb\","
    "\"round\":{\"sorties\":14,\"wins\":9,\"kills\":31}}],"
    "\"battles\":[]}";

static const char kFxPilot[] =
    "{\"schema\":1,\"campaign\":{\"id\":\"" FX_CAMP "\"},\"period\":{\"round\":2,\"turn\":6},"
    "\"pilot\":\"Kestrel\",\"slug\":\"kestrel\",\"side\":\"rb\","
    "\"round\":{\"sorties\":14,\"wins\":9,\"kills\":31},"
    "\"vts\":[{\"vt\":\"Vitzh\",\"driven\":7,\"lost\":2,\"wins\":5,\"kills\":14,\"points\":900},"
    "{\"vt\":\"Scare Face A1\",\"driven\":4,\"lost\":1,\"wins\":3,\"kills\":9,\"points\":610},"
    "{\"vt\":\"Decider\",\"driven\":3,\"lost\":2,\"wins\":1,\"kills\":8,\"points\":420}],"
    "\"battles\":[],\"awards\":[]}";

/* W903: echte Exportdateien des W880-Zeitraffers (Kampagne "timelapse", Piloten nur "Pilot #NNNN") */
#include "launcher_campwar_w880.inc"
#define W8C "timelapse"

const char *lcw_fixture_w880(const char *name, size_t *n)
{
    int k;
    for (k = 0; k < (int)(sizeof kW880Files / sizeof kW880Files[0]); k++) {
        if (strcmp(kW880Files[k].name, name) == 0) {
            if (n) *n = kW880Files[k].n;
            return kW880Files[k].js;
        }
    }
    if (n) *n = 0;
    return NULL;
}

const char *lcw_fixture_war(int kind)
{
    return kind == 1 ? kFxWar1 : kind == 2 ? kFxWar2 : kind == 3 ? kFxWar3 : kFxWar0;
}

const char *lcw_fixture_index(int kind)
{
    return kind == 0 ? kFxIndex0 : kFxIndex2;
}

const char *lcw_fixture_main(void)
{
    return kFxMain;
}

const char *lcw_fixture_pilot(void)
{
    return kFxPilot;
}

/* ---------------- Attrappen-Transport ---------------- */
static struct {
    const char *index, *war, *main, *pilot; /* NULL = 404 */
    int rc_index;                           /* != LCW_OK: Fehler statt Antwort */
    size_t big;                             /* > 0: index.json mit dieser Laenge (Grenzpruefung) */
    int calls;
    char last_war[160];
} g_mk;

static int mk_tr(const char *path, size_t max, int timeout_ms, char **body, size_t *n, int *http)
{
    const char *src = NULL;
    (void)timeout_ms;
    g_mk.calls++;
    *body = NULL;
    *n = 0;
    *http = 0;
    if (strstr(path, "/war/index.json")) {
        if (g_mk.rc_index != LCW_OK) return g_mk.rc_index;
        if (g_mk.big) { /* Attrappe haelt sich (wie ein fehlerhafter Transport) nicht an die Grenze */
            char *b = (char *)malloc(g_mk.big + 1);
            if (!b) return LCW_E_NET;
            memset(b, ' ', g_mk.big);
            b[0] = '{';
            b[g_mk.big - 1] = '}';
            b[g_mk.big] = '\0';
            *body = b;
            *n = g_mk.big;
            *http = 200;
            return LCW_OK;
        }
        src = g_mk.index;
    } else if (strstr(path, "/war/")) {
        strcpy_s(g_mk.last_war, sizeof g_mk.last_war, path);
        src = g_mk.war;
    } else if (strstr(path, "/pilots/")) {
        src = g_mk.pilot;
    } else {
        src = g_mk.main;
    }
    if (!src) {
        *http = 404;
        return LCW_E_NONE;
    }
    *n = strlen(src);
    if (*n > max) {
        *http = 200;
        return LCW_E_BIG;
    }
    *body = (char *)malloc(*n + 1);
    if (!*body) return LCW_E_NET;
    memcpy(*body, src, *n + 1);
    *http = 200;
    return LCW_OK;
}

static int parse_str(const char *js, lcw_war_t *w)
{
    return lcw_parse_war(js, strlen(js), FX_CAMP, w);
}

/* Text mit einer Ersetzung (erste Fundstelle) */
static char *repl(const char *src, const char *a, const char *b)
{
    const char *p = strstr(src, a);
    size_t n = strlen(src) - strlen(a) + strlen(b) + 1;
    char *o = (char *)malloc(n);
    if (!o) return NULL;
    if (!p) {
        strcpy_s(o, n, src);
        return o;
    }
    memcpy(o, src, (size_t)(p - src));
    strcpy_s(o + (p - src), n - (size_t)(p - src), b);
    strcat_s(o, n, p + strlen(a));
    return o;
}

static int reg_named(const lcw_war_t *w, const char *id)
{
    int k;
    for (k = 0; k < w->nreg; k++) {
        if (strcmp(w->reg[k].id, id) == 0) return k;
    }
    return -1;
}

/* W903: echte Datei auswerten bzw. mit einer Ersetzung (*hit = Ersetzung griff) */
static int pw(const char *name, lcw_war_t *w)
{
    size_t n;
    const char *js = lcw_fixture_w880(name, &n);
    return js ? lcw_parse_war(js, n, W8C, w) : -99;
}

static int pw_repl(const char *name, const char *a, const char *b, lcw_war_t *w, int *hit)
{
    const char *js = lcw_fixture_w880(name, NULL);
    char *t = js ? repl(js, a, b) : NULL;
    int rc = -99;
    *hit = t && strstr(js, a) != NULL;
    if (t) rc = lcw_parse_war(t, strlen(t), W8C, w);
    free(t);
    return rc;
}

/* W903: die ersten drop Chronik-Eintraege entfernen und chronicle_omitted setzen (Krieg von Jahrzehnten) */
static char *cut_chron(const char *js, int drop)
{
    const char *p = strstr(js, "\"chronicle\":["), *q;
    char head[40];
    size_t a, nn;
    char *o;
    int k;
    if (!p) return NULL;
    p += strlen("\"chronicle\":[");
    for (q = p, k = 0; k < drop && q; k++) q = strstr(q + 1, "{\"change\":");
    if (!q) return NULL;
    _snprintf_s(head, sizeof head, _TRUNCATE, "{\"chronicle_omitted\":%d,", drop);
    a = (size_t)(p - js);
    nn = strlen(head) + a + strlen(q) + 1;
    o = (char *)malloc(nn);
    if (!o) return NULL;
    strcpy_s(o, nn, head);
    memcpy(o + strlen(head), js + 1, a - 1); /* ab dem Zeichen nach "{" bis einschliesslich "[" */
    o[strlen(head) + a - 1] = '\0';
    strcat_s(o, nn, q);
    return o;
}

/* W903 R1 Befund 1: Textaufbau unter Last - war1_r1t4_mid (Round 1, Turn 5) mit 40-Byte-Zonennamen (UTF-8, "Zone NN "
 * + 16 x U+00C4), 9 Feldwechseln aus 9 Zonen im laufenden Turn und 6 Befehlen (drei ab einem spaeteren Turn). Mit
 * dem alten takes_text brach das Zeichnen ab (strcat_s auf dem vollen 200-Byte-Puffer, CRT-Abbruch). malloc,
 * Aufrufer gibt frei; NULL = Ersetzung griff nicht. */
#define R1_TK(zone, from) "{\"from\":" from ",\"hq\":false,\"owner_change\":null,\"to\":\"prf\",\"zone\":\"" zone "\"}"
#define R1_OR(from, side, zone) \
    "{\"from_turn\":" from ",\"kind\":\"attack\",\"side\":\"" side "\",\"until_turn\":8,\"zone\":\"" zone "\"}"
char *lcw_fixture_w880_long(void)
{
    static const char *const kZone[11] = { "Capital Command", "Sea Gateway",      "Mountain Passes",
                                           "Strategic Reserve", "Crossroads",     "Southern Approaches",
                                           "Highland Command", "Airlift",         "Supply Lines",
                                           "Field Workshops",  "Beachhead Command" };
    static const char *const kRepl[2][2] = {
        { "\"takes\":[{\"from\":\"rb\",\"hq\":false,\"owner_change\":null,\"to\":\"hsd\",\"zone\":\"tisho-rin\"},"
          "{\"from\":\"rb\",\"hq\":false,\"owner_change\":{\"from\":\"rb\",\"to\":\"hsd\"},\"to\":\"hsd\","
          "\"zone\":\"tisho-rin\"}],\"turn\"",
          "\"takes\":[" R1_TK("com-dang", "\"hsd\"") "," R1_TK("ji-feng-basin", "\"hsd\"") ","
          R1_TK("jian-da", "\"hsd\"") "," R1_TK("sha-wan-hills", "\"hsd\"") "," R1_TK("wei-gu-pass", "\"hsd\"") ","
          R1_TK("xin-feng-tian", "\"hsd\"") "," R1_TK("zhong-huan-plains", "\"hsd\"") ","
          R1_TK("er-ting-highlands", "\"rb\"") "," R1_TK("hong-shan", "null") "],\"turn\"" },
        { "\"orders\":[" R1_OR("1", "hsd", "com-dang") "," R1_OR("1", "prf", "tisho-rin") ","
          R1_OR("3", "rb", "wei-gu-pass") "]",
          "\"orders\":[" R1_OR("1", "hsd", "lo-gui") "," R1_OR("6", "hsd", "er-ting-highlands") ","
          R1_OR("1", "prf", "com-dang") "," R1_OR("7", "prf", "jian-da") "," R1_OR("1", "rb", "hong-shan") ","
          R1_OR("6", "rb", "zhong-huan-plains") "]" },
    };
    const char *js = lcw_fixture_w880("war1_r1t4_mid", NULL);
    char *s, *t;
    int k, j;
    if (!js || !(s = _strdup(js))) return NULL;
    for (k = 0; k < 2 + 11; k++) {
        char a[64], b[96];
        if (k < 2) {
            if (!strstr(s, kRepl[k][0])) break;
            t = repl(s, kRepl[k][0], kRepl[k][1]);
        } else {
            _snprintf_s(a, sizeof a, _TRUNCATE, "\"name\":\"%s\"", kZone[k - 2]);
            _snprintf_s(b, sizeof b, _TRUNCATE, "\"name\":\"Zone %02d ", k - 1);
            for (j = 0; j < 16; j++) strcat_s(b, sizeof b, "\xC3\x84"); /* fest: 17 + 32 + 2 Bytes < 96 */
            strcat_s(b, sizeof b, "\"");
            if (!strstr(s, a)) break;
            t = repl(s, a, b);
        }
        free(s);
        s = t;
        if (!s) return NULL;
    }
    if (k < 2 + 11) {
        free(s);
        return NULL;
    }
    return s;
}

/* W903 R1: gueltiges UTF-8 ohne angeschnittene Folge (Pruefung der Anzeige-Texte) */
static int utf8_clean(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        int len = *p < 0x80 ? 1 : (*p & 0xE0) == 0xC0 ? 2 : (*p & 0xF0) == 0xE0 ? 3 : (*p & 0xF8) == 0xF0 ? 4 : 0, j;
        if (!len) return 0;
        for (j = 1; j < len; j++) {
            if ((p[j] & 0xC0) != 0x80) return 0;
        }
        p += len;
    }
    return 1;
}

static int count_sub(const char *s, const char *sub)
{
    int n = 0;
    for (s = strstr(s, sub); s; s = strstr(s + strlen(sub), sub)) n++;
    return n;
}

static double ms_since(LARGE_INTEGER t0)
{
    LARGE_INTEGER t1, f;
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&f);
    return (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart;
}

/* W903 R1: Befunde der Sicherheitspruefung (Stand f7b729653) - je Befund ein Fall */
static void w903r1_selftest(int *pass, int *fail)
{
    static lcw_war_t w;
    lcw_main_t m;
    lcw_pilot_t p;
    char why[300], list[200], big[2000], ord[400];
    int rc, k, hit, side;

    /* 78y (Befund 1): Textaufbau mit langen Zonennamen, 9 Feldwechseln, 6 Befehlen - gekappt an Zeichengrenzen, kein
     * CRT-Abbruch; lcw_join-Grenzen */
    why[0] = '\0';
    {
        char *t = lcw_fixture_w880_long();
        rc = t ? lcw_parse_war(t, strlen(t), W8C, &w) : -99;
        free(t);
    }
    if (rc != LCW_OK || !w.has_live || w.live.ntake != 9 || w.norder != 6 ||
        strlen(w.reg[reg_named(&w, "tisho-rin")].name) != 40)
        WHY("Belastungsdatei: rc %d takes %d befehle %d", rc, w.live.ntake, w.norder);
    side = lcw_takes_text(&w, &w.live, "%s from %s", "%s (neutral)", list, sizeof list);
    if (!why[0] && (side != LCW_PRF || strlen(list) >= sizeof list || !utf8_clean(list) ||
                    strncmp(list, "Zone 04 ", 8) != 0 || strstr(list, ", , ")))
        WHY("takes 200: Seite %d, %u Bytes, utf8 %d", side, (unsigned)strlen(list), utf8_clean(list));
    lcw_takes_text(&w, &w.live, "%s from %s", "%s (neutral)", big, sizeof big);
    if (!why[0] && (count_sub(big, ", ") != 8 || !strstr(big, "(neutral)") || !strstr(big, " from RB")))
        WHY("takes 2000: %d Trenner", count_sub(big, ", "));
    /* laengeres Format (DE und laenger) und winzige Puffer */
    for (k = 1; k <= 64 && !why[0]; k++) {
        lcw_takes_text(&w, &w.live, "%s wurde eingenommen, vorher gehalten von der Seite %s", "%s (neutral, frei)", list,
                       (size_t)k);
        if (strlen(list) >= (size_t)k || !utf8_clean(list)) WHY("takes cap %d: %u Bytes", k, (unsigned)strlen(list));
    }
    lcw_orders_text(&w, "%s: consolidate", "%s: %s taken", "%s: attack %s (from turn %d)", "%s: attack %s",
                    "  \xC2\xB7  ", ord, sizeof ord);
    if (!why[0] && (strlen(ord) >= sizeof ord || !utf8_clean(ord) || !strstr(ord, "(from turn 6)")))
        WHY("orders 400: %u Bytes", (unsigned)strlen(ord));
    k = lcw_orders_text(&w, "%s: consolidate", "%s: %s taken", "%s: attack %s (from turn %d)", "%s: attack %s",
                        "  \xC2\xB7  ", big, sizeof big);
    if (!why[0] && (k != 6 || count_sub(big, "\xC2\xB7") != 5)) WHY("orders 2000: %d Teile", k);
    for (k = 1; k <= 64 && !why[0]; k++) {
        lcw_orders_text(&w, "%s: konsolidieren", "%s: %s genommen", "%s: Angriff auf %s (ab Turn %d)",
                        "%s: Angriff auf %s", "  \xC2\xB7  ", ord, (size_t)k);
        if (strlen(ord) >= (size_t)k || !utf8_clean(ord)) WHY("orders cap %d", k);
    }
    /* lcw_join: Trenner nur mit Teil, Kuerzen an der Zeichengrenze, voller Puffer, Puffer der Groesse 1 */
    strcpy_s(list, sizeof list, "ab");
    if (!why[0] && (lcw_join(list, 6, ", ", "\xC3\x84\xC3\x84") != 0 || strcmp(list, "ab") != 0))
        WHY("join: Trenner ohne Teil '%s'", list);
    strcpy_s(list, sizeof list, "ab");
    if (!why[0] && (lcw_join(list, 7, ", ", "\xC3\x84\xC3\x84") != 0 || strcmp(list, "ab, \xC3\x84") != 0))
        WHY("join: Zeichengrenze '%s'", list);
    strcpy_s(list, sizeof list, "ab");
    if (!why[0] && (lcw_join(list, 3, ", ", "c") != 0 || strcmp(list, "ab") != 0)) WHY("join: voll");
    list[0] = 'x';
    list[1] = '\0';
    if (!why[0] && (lcw_join(list, 1, NULL, "c") != 0 || list[0] != '\0')) WHY("join: cap 1");
    strcpy_s(list, sizeof list, "ab");
    if (!why[0] && (lcw_join(list, sizeof list, ", ", "") != 1 || strcmp(list, "ab") != 0)) WHY("join: leerer Teil");
    strcpy_s(list, sizeof list, "x\xE2\x80");
    lcw_utf8_trim(list);
    if (!why[0] && strcmp(list, "x") != 0) WHY("trim: angeschnittene Folge");
    strcpy_s(list, sizeof list, "x\xF0\x9F\x98\x80");
    lcw_utf8_trim(list);
    if (!why[0] && strcmp(list, "x\xF0\x9F\x98\x80") != 0) WHY("trim: ganze Folge");
    C_RES("78y W903 R1 Textaufbau: 40-Byte-Zonennamen, 9 Feldwechsel, 6 Befehle - gekappt an Zeichengrenzen ohne "
          "CRT-Abbruch (Puffer 1..64, 200, 400), lcw_join/lcw_utf8_trim", why);

    /* 78z (Befund 2): nicht endliche bzw. ungueltige Zahlen machen die Datei kaputt (vorher rutschte NaN durch jede
     * Bereichspruefung, fields_per_zone 0 wurde 1) */
    why[0] = '\0';
    {
        static const char *const kBad[] = { "-nan", "nan", "inf", "-inf", "1e999", "-1e999", "NaN", "Infinity",
                                            "0x3", "+3", "3.", ".5", "03", "1e", "tru" };
        static const char *const kAt[][2] = {
            { "\"fields_per_zone\":3", "\"fields_per_zone\":%s" },
            { "{\"board\":", "{\"chronicle_omitted\":%s,\"board\":" },
            { "\"won\":[", "\"won\":[%s," }, /* erster von drei Eintraegen */
            { "\"round\":1,\"takes\"", "\"round\":%s,\"takes\"" },
            { "\"from_turn\":3", "\"from_turn\":%s" },
            { "\"weeks\":4", "\"weeks\":%s" },
            { "\"x\":0", "\"x\":%s" }, /* Feld, das der Launcher nicht liest */
        };
        int a, b;
        for (a = 0; a < (int)(sizeof kAt / sizeof kAt[0]) && !why[0]; a++) {
            for (b = 0; b < (int)(sizeof kBad / sizeof kBad[0]) && !why[0]; b++) {
                char to[96];
                const char *from = kAt[a][0];
                if (a == 2) { /* won: erster Eintrag ersetzt (Liste bleibt drei lang) */
                    _snprintf_s(to, sizeof to, _TRUNCATE, "\"won\":[%s,", kBad[b]);
                    from = "\"won\":[0,";
                } else if (a == 6) {
                    from = "{\"board\":";
                    _snprintf_s(to, sizeof to, _TRUNCATE, "{\"future\":{\"x\":%s},\"board\":", kBad[b]);
                } else {
                    _snprintf_s(to, sizeof to, _TRUNCATE, kAt[a][1], kBad[b]);
                }
                rc = pw_repl("war1_r1t4", from, to, &w, &hit);
                if (!hit || rc != LCW_E_BAD || w.nreg != 0)
                    WHY("%s mit %s: hit %d rc %s", kAt[a][0], kBad[b], hit, lcw_err_code(rc));
            }
        }
        /* fields_per_zone ausserhalb 1..9 bzw. kein Ganzwert = kaputt (nicht geklemmt); fehlt = 3 */
        {
            static const char *const kFpz[] = { "0", "-1", "10", "2.5", "\"3\"", "true" };
            for (k = 0; k < (int)(sizeof kFpz / sizeof kFpz[0]) && !why[0]; k++) {
                char to[48];
                _snprintf_s(to, sizeof to, _TRUNCATE, "\"fields_per_zone\":%s", kFpz[k]);
                rc = pw_repl("war1_r1t4", "\"fields_per_zone\":3", to, &w, &hit);
                if (!hit || rc != LCW_E_BAD) WHY("fpz %s: %s", kFpz[k], lcw_err_code(rc));
            }
            rc = pw_repl("war1_r1t4", "\"fields_per_zone\":3,", "", &w, &hit);
            if (!why[0] && (!hit || rc != LCW_OK || w.fpz != 3)) WHY("fpz fehlt: %s", lcw_err_code(rc));
            rc = pw_repl("war1_r1t4", "\"fields_per_zone\":3", "\"fields_per_zone\":3.0", &w, &hit);
            if (!why[0] && (!hit || rc != LCW_OK || w.fpz != 3)) WHY("fpz 3.0: %s", lcw_err_code(rc));
            rc = pw_repl("war1_r1t4", "{\"board\":", "{\"chronicle_omitted\":-1,\"board\":", &w, &hit);
            if (!why[0] && (!hit || rc != LCW_E_BAD)) WHY("omitted -1: %s", lcw_err_code(rc));
            rc = pw_repl("war1_r1t4", "\"won\":[0,", "\"won\":[-1,", &w, &hit);
            if (!why[0] && (!hit || rc != LCW_E_BAD)) WHY("won -1: %s", lcw_err_code(rc));
        }
        /* Hauptdatei und Pilot: dieselbe Regel (Dokument) */
        {
            const char *mj = lcw_fixture_w880("main_r1t4", NULL), *pj = lcw_fixture_w880("pilot_final", NULL);
            char *t = mj ? repl(mj, "{\"campaign\":", "{\"x\":-nan,\"campaign\":") : NULL;
            if (!why[0] && (!t || !strstr(t, "-nan") || lcw_parse_main(t, strlen(t), W8C, "", &m) != LCW_E_BAD))
                WHY("main -nan nicht bad");
            free(t);
            t = pj ? repl(pj, "{\"awards\":", "{\"x\":1e999,\"awards\":") : NULL;
            if (!why[0] && (!t || !strstr(t, "1e999") || lcw_parse_pilot(t, strlen(t), W8C, "pilot-1239", &p) != LCW_E_BAD))
                WHY("pilot 1e999 nicht bad");
            free(t);
        }
    }
    C_RES("78z W903 R1 Zahlen: -nan/nan/inf/-inf/1e999 und ungueltige Zahlformen an jeder Stelle = kaputt, "
          "fields_per_zone/chronicle_omitted/won ausserhalb des Bereichs = kaputt statt geklemmt", why);

    /* 78z1 (Befund 3): Laufzeit linear - 256-KiB-Listen (Piloten, VTs, Nachbarn) unter 50 ms, Nachbarn hoechstens
     * LCW_MAX_NB */
    why[0] = '\0';
    {
        size_t cap = LCW_MAX_BYTES, o;
        char *t = (char *)malloc(cap + 1);
        LARGE_INTEGER t0;
        double ms;
        int np = 0;
        if (!t) WHY("malloc");
        /* Hauptdatei: so viele Piloten, wie in 256 KiB passen; gesuchter Gamertag fehlt (ganze Liste) */
        if (!why[0]) {
            o = (size_t)_snprintf_s(t, cap, _TRUNCATE, "{\"schema\":1,\"campaign\":{\"id\":\"timelapse\"},\"period\":{},"
                                                       "\"pilots\":[");
            while (o + 40 < cap) {
                o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "%s{\"pilot\":\"P%d\"}", np ? "," : "", np);
                np++;
            }
            o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "]}");
            QueryPerformanceCounter(&t0);
            rc = lcw_parse_main(t, o, W8C, "nobody", &m);
            ms = ms_since(t0);
            if (rc != LCW_OK || m.me_found || ms >= 50.0) WHY("Piloten %d: rc %s %.1f ms", np, lcw_err_code(rc), ms);
        }
        /* Pilotenprofil: VT-Liste ohne Namen (jeder Eintrag uebergangen) */
        if (!why[0]) {
            np = 0;
            o = (size_t)_snprintf_s(t, cap, _TRUNCATE, "{\"schema\":1,\"campaign\":{\"id\":\"timelapse\"},"
                                                       "\"slug\":\"pilot-1239\",\"vts\":[");
            while (o + 40 < cap) {
                o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "%s{\"vt\":\"\"}", np ? "," : "");
                np++;
            }
            o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "]}");
            QueryPerformanceCounter(&t0);
            rc = lcw_parse_pilot(t, o, W8C, "pilot-1239", &p);
            ms = ms_since(t0);
            if (rc != LCW_OK || p.nvt != 0 || p.vt_total != np || ms >= 50.0)
                WHY("VTs %d: rc %s %.1f ms", np, lcw_err_code(rc), ms);
        }
        /* Krieg: Nachbarliste mit vielen Nicht-Strings (vorher je Eintrag jd_item) -> kaputt, schnell */
        if (!why[0]) {
            const char *wj = lcw_fixture_w880("war1_r1t4", NULL);
            const char *a = "\"neighbours\":[";
            const char *mp = wj ? strstr(wj, "\"map\":{") : NULL; /* map.regions (board.zones liest der Leser nicht) */
            const char *q = mp ? strstr(mp, a) : NULL;
            if (!q) WHY("Nachbarn: Anker fehlt");
            if (!why[0]) {
                size_t head = (size_t)(q - wj) + strlen(a), rest;
                np = 0;
                memcpy(t, wj, head);
                o = head;
                rest = strlen(q + strlen(a));
                while (o + rest + 8 < cap) {
                    t[o++] = '0';
                    t[o++] = ',';
                    np++;
                }
                memcpy(t + o, q + strlen(a), rest);
                o += rest;
                t[o] = '\0';
                QueryPerformanceCounter(&t0);
                rc = lcw_parse_war(t, o, W8C, &w);
                ms = ms_since(t0);
                if (rc != LCW_E_BAD || ms >= 50.0) WHY("Nachbarn %d: rc %s %.1f ms", np, lcw_err_code(rc), ms);
            }
        }
        /* 13 Nachbarn (gueltige Strings, Duplikate) = mehr als LCW_MAX_NB -> kaputt; 6 wie das Hex-Brett -> ok */
        if (!why[0]) {
            rc = pw_repl("war1_r1t4", "\"name\":\"Xin Feng Tian\",\"neighbours\":[\"wei-gu-pass\",\"jian-da\"]",
                         "\"name\":\"Xin Feng Tian\",\"neighbours\":[\"wei-gu-pass\",\"jian-da\",\"jian-da\",\"jian-da\",\"jian-da\",\"jian-da\","
                         "\"jian-da\",\"jian-da\",\"jian-da\",\"jian-da\",\"jian-da\",\"jian-da\",\"jian-da\"]",
                         &w, &hit);
            if (!hit || rc != LCW_E_BAD) WHY("13 Nachbarn: hit %d rc %s", hit, lcw_err_code(rc));
        }
        free(t);
    }
    C_RES("78z1 W903 R1 Laufzeit: 256-KiB-Listen (Piloten, VTs, Nachbarn) linear unter 50 ms, Nachbarn hoechstens 12",
          why);

    /* 78z2 (Befund 4 und 5): Namen aus Netzdaten - Regionsnamen gefiltert, Richtungsmarken/C1/Trenner, ungueltiges
     * UTF-8 (ueberlang, Surrogate, F5..FF, einzelne Folgebytes) */
    why[0] = '\0';
    {
        static const struct {
            const char *in, *out; /* JSON-Text des Namens, erwarteter Name */
        } kN[] = {
            { "Air\\u200elift\\u200f", "Airlift" },
            { "Air\\u061clift", "Airlift" },
            { "Air\\u2028lift\\u2029x", "Air lift x" },
            { "Air\\u0085lift\\u009f", "Air lift " },
            { "Air\xC2\x80lift", "Air lift" },
            { "Air\xC0\xAFlift", "Airlift" },          /* ueberlang (C0) */
            { "Air\xC1\xBFlift", "Airlift" },          /* ueberlang (C1) */
            { "Air\xE0\x80\xAFlift", "Airlift" },      /* ueberlang (E0 80..9F) */
            { "Air\xF0\x80\x80\xAFlift", "Airlift" },  /* ueberlang (F0 80..8F) */
            { "Air\xED\xA0\x80lift", "Airlift" },      /* Surrogat */
            { "Air\\ud800lift", "Airlift" },           /* Surrogat als Escape */
            { "Air\xF5\x80\x80\x80lift", "Airlift" },  /* F5..FF */
            { "Air\xF4\x90\x80\x80lift", "Airlift" },  /* > U+10FFFF */
            { "Air\xFFlift\x80", "Airlift" },          /* einzelne Bytes */
            { "Air\xE2\x80lift", "Airlift" },          /* angeschnittene Folge */
            { "\xC3\x84ir\xF0\x9F\x98\x80lift", "\xC3\x84ir\xF0\x9F\x98\x80lift" }, /* gueltig bleibt */
            { "\\u200e\\u202e", "Tisho Rin" },        /* nur Marken -> Regionsname */
        };
        for (k = 0; k < (int)(sizeof kN / sizeof kN[0]) && !why[0]; k++) {
            char to[96];
            _snprintf_s(to, sizeof to, _TRUNCATE, "\"name\":\"%s\"", kN[k].in);
            rc = pw_repl("war1_r1t4", "\"name\":\"Airlift\"", to, &w, &hit);
            if (!hit || rc != LCW_OK || strcmp(w.reg[reg_named(&w, "tisho-rin")].name, kN[k].out) != 0)
                WHY("Zonenname %d: rc %s '%s'", k, lcw_err_code(rc), rc == LCW_OK ? w.reg[reg_named(&w, "tisho-rin")].name : "");
        }
        /* Regionsname (map.regions[].name, sichtbar ohne Brett bzw. im Regionenmodell) */
        {
            const char *wj = lcw_fixture_w880("war1_r1t4", NULL);
            char *t1 = wj ? repl(wj, "\"name\":\"Tisho Rin\"", "\"name\":\"Tisho\\u202e Rin\\u0007\\u200f\\u2028\"") : NULL;
            char *t2 = t1 ? repl(t1, "\"board\":{", "\"board_old\":{") : NULL;
            rc = t2 ? lcw_parse_war(t2, strlen(t2), W8C, &w) : -99;
            if (!why[0] && (rc != LCW_OK || strcmp(w.reg[reg_named(&w, "tisho-rin")].name, "Tisho Rin  ") != 0))
                WHY("Regionsname: rc %s '%s'", lcw_err_code(rc), rc == LCW_OK ? w.reg[reg_named(&w, "tisho-rin")].name : "");
            free(t1);
            free(t2);
        }
        /* VT-Name im Pilotenprofil ebenso */
        {
            const char *pj = lcw_fixture_w880("pilot_final", NULL);
            char *t = pj ? repl(pj, "\"vts\":[", "\"vts\":[{\"driven\":9,\"vt\":\"Qua\\u202esar\\u2066\",\"wins\":0},")
                         : NULL;
            rc = t ? lcw_parse_pilot(t, strlen(t), W8C, "pilot-1239", &p) : -99;
            if (!why[0] && (rc != LCW_OK || p.nvt < 1 || strcmp(p.vt[0].vt, "Quasar") != 0))
                WHY("VT-Name: rc %s '%s'", lcw_err_code(rc), p.nvt ? p.vt[0].vt : "");
            free(t);
        }
    }
    C_RES("78z2 W903 R1 Namen: Regions-/Zonen-/VT-Namen ohne Richtungsmarken (U+200E/F, U+061C, U+202A-E, U+2066-9), "
          "C0/C1/U+2028/9 als Leerzeichen, ungueltiges UTF-8 (ueberlang, Surrogat, F5-FF, Folgebytes) verworfen", why);
}

static void w903_selftest(int *pass, int *fail)
{
    lcw_war_t w;
    lcw_index_t ix;
    lcw_main_t m;
    lcw_pilot_t p;
    char why[300];
    size_t n;
    const char *js;
    int rc, k, hit;

    /* 78p: alle echten Dateien des Zeitraffers werden gelesen */
    why[0] = '\0';
    for (k = 0; k < (int)(sizeof kW880Files / sizeof kW880Files[0]) && !why[0]; k++) {
        const char *nm = kW880Files[k].name;
        js = kW880Files[k].js;
        n = kW880Files[k].n;
        if (strncmp(nm, "index_", 6) == 0) rc = lcw_parse_index_ex(js, n, W8C, &ix);
        else if (strncmp(nm, "war", 3) == 0) rc = lcw_parse_war(js, n, W8C, &w);
        else if (strncmp(nm, "main_", 5) == 0) rc = lcw_parse_main(js, n, W8C, "Pilot #1239", &m);
        else rc = lcw_parse_pilot(js, n, W8C, "pilot-1239", &p);
        if (rc != LCW_OK) WHY("%s -> %s", nm, lcw_err_code(rc));
        if (!why[0] && strncmp(nm, "war", 3) == 0 &&
            (!w.fields_model || w.fpz != 3 || w.nreg != 11 || w.fcount[0] + w.fcount[1] + w.fcount[2] + w.fcount[3] != 33))
            WHY("%s: Brett model %d fpz %d nreg %d", nm, w.fields_model, w.fpz, w.nreg);
    }
    C_RES("78p W903 echte W880-Dateien (Zeitraffer: Index, Kriege laufend/entschieden/beendet, Hauptdatei, Pilot) lesbar",
          why);

    /* 78q: laufende Woche (Round 1, Turn 5, Operation Ashfall): Felder, Zonennamen, letzte Woche, Befehle, Prognose */
    why[0] = '\0';
    rc = pw("war1_r1t4", &w);
    if (rc != LCW_OK) WHY("rc %s", lcw_err_code(rc));
    if (!why[0] && (w.number != 1 || w.ended || w.decided || w.weeks != 4 || w.fcount[LCW_HSD] != 21 ||
                    w.fcount[LCW_PRF] != 3 || w.fcount[LCW_RB] != 6 || w.fcount[LCW_NEU] != 3 || w.count[LCW_HSD] != 7 ||
                    w.count[LCW_PRF] != 1 || w.count[LCW_RB] != 2 || w.count[LCW_NEU] != 1))
        WHY("Stand: weeks %d felder %d/%d/%d/%d zonen %d/%d/%d/%d", w.weeks, w.fcount[1], w.fcount[2], w.fcount[3],
            w.fcount[0], w.count[1], w.count[2], w.count[3], w.count[0]);
    if (!why[0] && (strcmp(w.reg[reg_named(&w, "xin-feng-tian")].name, "Capital Command") != 0 ||
                    strcmp(w.reg[reg_named(&w, "tisho-rin")].name, "Airlift") != 0 ||
                    w.reg[reg_named(&w, "lo-gui")].hq != LCW_PRF))
        WHY("Zonennamen: %s / %s", w.reg[0].name, w.reg[reg_named(&w, "tisho-rin")].name);
    if (!why[0] && (w.last.week != 4 || w.last.event != LCW_EV_TAKEN || w.last.k != 3 || w.last.ntake != 3 ||
                    w.last.take[0].zone != reg_named(&w, "sha-wan-hills") || w.last.take[0].from != LCW_PRF ||
                    w.last.take[0].to != LCW_HSD || w.last.take[0].owner_change || !w.last.take[1].owner_change ||
                    w.last.take[2].owner_change))
        WHY("letzte Woche: %d ev %d k %d takes %d", w.last.week, w.last.event, w.last.k, w.last.ntake);
    if (!why[0] && (strcmp(w.op, "Ashfall") != 0 || w.op_number != 1 || w.norder != 3 ||
                    w.order[2].side != LCW_RB || w.order[2].from_turn != 3 || w.order[2].kind != LCW_ORD_ATTACK ||
                    w.order[2].zone != reg_named(&w, "wei-gu-pass") || w.order[0].until_turn != 8))
        WHY("Operation '%s' nr %d befehle %d", w.op, w.op_number, w.norder);
    if (!why[0] && (!w.has_live || w.live.week != 5 || w.live.round != 1 || w.live.turn != 5 ||
                    strcmp(w.live.op, "Ashfall") != 0 || w.live.k != 0 || w.live.ntake != 0 || w.live.frozen))
        WHY("live: %d r%d t%d op '%s' k %d", w.live.week, w.live.round, w.live.turn, w.live.op, w.live.k);
    rc = pw("war1_r1t4_mid", &w);
    if (!why[0] && (rc != LCW_OK || w.live.k != 2 || w.live.ntake != 2 || w.live.nplace != 3 ||
                    w.live.placement[0] != LCW_HSD || w.live.take[0].zone != reg_named(&w, "tisho-rin") ||
                    w.live.take[0].from != LCW_RB || w.live.take[0].owner_change || !w.live.take[1].owner_change ||
                    w.live.war_won))
        WHY("Mitte: rc %s k %d takes %d", lcw_err_code(rc), w.live.k, w.live.ntake);
    rc = pw("war1_r2t1", &w); /* geteilte Zone: Southern Approaches 1 HSD / 2 neutral, Woche "fields_taken" */
    k = reg_named(&w, "hong-shan");
    if (!why[0] && (rc != LCW_OK || k < 0 || w.reg[k].owner != LCW_NEU || w.reg[k].fields[LCW_HSD] != 1 ||
                    w.reg[k].fields[LCW_NEU] != 2 || w.last.event != LCW_EV_FIELDS || w.last.ntake != 1 ||
                    w.last.take[0].owner_change || w.fcount[LCW_HSD] != 31 || strcmp(w.live.op, "Basalt") != 0))
        WHY("geteilte Zone: rc %s ev %d", lcw_err_code(rc), w.last.event);
    C_RES("78q W903 laufende Woche: Felder je Seite, Zonennamen des Bretts, letzte Woche mit Feldwechseln, Operation "
          "und Befehle, Prognose mitten im Turn, geteilte Zone", why);

    /* 78r: Regel b - entschieden (Woche 11), eingefroren, letzte Woche der Round, Konsolidierung */
    why[0] = '\0';
    rc = pw("war1_r2t3", &w);
    if (rc != LCW_OK || w.decided != LCW_HSD || w.dec_week != 11 || w.dec_round != 2 || w.dec_turn != 3 ||
        w.dec_turns_left != 4 || w.last.event != LCW_EV_DECIDED || !w.has_live || !w.live.frozen ||
        w.live.week != 12 || w.fcount[LCW_HSD] != 33 || w.count[LCW_HSD] != 11 || w.ended)
        WHY("entschieden: rc %s dec %d w%d left %d ev %d frozen %d", lcw_err_code(rc), w.decided, w.dec_week,
            w.dec_turns_left, w.last.event, w.live.frozen);
    rc = pw("war1_r2t5", &w);
    if (!why[0] && (rc != LCW_OK || w.last.event != LCW_EV_FROZEN || !w.last.frozen || w.dec_turns_left != 2 ||
                    strcmp(w.live.op, "Basalt") != 0 || w.norder != 2 || w.order[1].kind != LCW_ORD_CONSOL ||
                    w.order[1].zone != -1 || w.order[1].from_turn != 4))
        WHY("eingefroren: rc %s ev %d left %d op '%s' befehle %d", lcw_err_code(rc), w.last.event, w.dec_turns_left,
            w.live.op, w.norder);
    rc = pw("war1_r2t7", &w);
    if (!why[0] && (rc != LCW_OK || !w.live.ends_war || w.live.turn != 8 || w.dec_turns_left != 0))
        WHY("letzter Turn: rc %s ends %d t%d left %d", lcw_err_code(rc), w.live.ends_war, w.live.turn, w.dec_turns_left);
    C_RES("78r W903 Regel b: entschieden (war.decided), Brett eingefroren, Kriegsende mit Turn 8, Befehl Konsolidieren", why);

    /* 78s: Kriegsende - War I beendet (Sieger, entschieden), War II beginnt (Index nennt den Vorgaenger) */
    why[0] = '\0';
    rc = pw("war1_final", &w);
    if (rc != LCW_OK || !w.ended || w.winner != LCW_HSD || w.decided != LCW_HSD || w.has_live || w.weeks != 16 ||
        w.last.week != 16)
        WHY("beendet: rc %s ended %d win %d live %d weeks %d", lcw_err_code(rc), w.ended, w.winner, w.has_live, w.weeks);
    js = lcw_fixture_w880("index_r2t8", &n);
    rc = lcw_parse_index_ex(js, n, W8C, &ix);
    if (!why[0] && (rc != LCW_OK || ix.current != 2 || ix.prev_war != 1 || ix.prev_winner != LCW_HSD || ix.prev_weeks != 16))
        WHY("Index: rc %s cur %d prev %d/%d/%d", lcw_err_code(rc), ix.current, ix.prev_war, ix.prev_winner, ix.prev_weeks);
    js = lcw_fixture_w880("index_r1t4", &n);
    if (!why[0] && (lcw_parse_index_ex(js, n, W8C, &ix) != LCW_OK || ix.current != 1 || ix.prev_war)) WHY("Index r1t4");
    rc = pw("war2_r2t8", &w);
    if (!why[0] && (rc != LCW_OK || w.number != 2 || w.weeks != 0 || w.last.week != 0 || !w.has_live ||
                    w.live.week != 1 || w.live.round != 3 || strcmp(w.live.op, "Cobalt") != 0 || w.decided ||
                    w.fcount[LCW_HSD] != 9 || w.fcount[LCW_NEU] != 6))
        WHY("neuer Krieg: rc %s nr %d weeks %d live %d op '%s'", lcw_err_code(rc), w.number, w.weeks, w.live.week,
            w.live.op);
    rc = pw("war2_final", &w);
    if (!why[0] && (rc != LCW_OK || w.weeks != 1 || w.last.event != LCW_EV_NEUTRAL)) WHY("War II Woche 1");
    C_RES("78s W903 Kriegsende: beendeter Krieg (Sieger, Entscheidung), neuer Krieg auf dem Startbrett, Vorgaenger im Index",
          why);

    /* 78t: Hauptdatei W880 (period.operation, influence) und Pilotenprofil */
    why[0] = '\0';
    js = lcw_fixture_w880("main_final", &n);
    rc = lcw_parse_main(js, n, W8C, "", &m);
    if (rc != LCW_OK || strcmp(m.op, "Cobalt") != 0 || m.round != 3 || m.turn != 2 || m.influence[LCW_HSD] != 55 ||
        m.influence[LCW_PRF] != 45 || m.influence[LCW_RB] != 0 || m.active[LCW_HSD] != 11 || m.active[LCW_RB] != 0)
        WHY("main: rc %s op '%s' r%d t%d infl %d/%d/%d", lcw_err_code(rc), m.op, m.round, m.turn, m.influence[1],
            m.influence[2], m.influence[3]);
    rc = lcw_parse_main(kFxMain, strlen(kFxMain), FX_CAMP, "", &m);
    if (!why[0] && (rc != LCW_OK || m.op[0] || m.influence[LCW_HSD] != -1)) WHY("alte Hauptdatei ohne Einfluss");
    js = lcw_fixture_w880("pilot_final", &n);
    if (!why[0] && lcw_parse_pilot(js, n, W8C, "pilot-1239", &p) != LCW_OK) WHY("Pilot");
    C_RES("78t W903 Hauptdatei: Operation und Einfluss je Seite (alte Datei ohne beides), Pilotenprofil", why);

    /* 78u: kaputte Varianten der echten Dateien -> bad, Ansicht leer */
    why[0] = '\0';
    {
        static const struct {
            const char *file, *a, *b;
        } kBad[] = {
            { "war1_r1t4", "\"event\":\"neutral_taken\"", "\"event\":\"war_won\"" }, /* Ereignis des Regionenmodells */
            { "war1_r1t4", "\"event\":\"neutral_taken\"", "\"event\":\"captured\"" }, /* unbekanntes Ereignis */
            { "war1_r1t4", "[\"zhong-huan-plains\",null,\"hsd\"]", "[\"zhong-huan-plains\",\"rb\",\"hsd\"]" }, /* Feld fehlt */
            { "war1_r1t4", "[\"zhong-huan-plains\",null,\"hsd\"]", "[\"atlantis\",null,\"hsd\"]" },      /* Zone unbekannt */
            { "war1_r1t4", "[\"zhong-huan-plains\",null,\"hsd\"]", "[\"zhong-huan-plains\",null]" },   /* kein Tripel */
            { "war1_r1t4", "[\"zhong-huan-plains\",null,\"hsd\"]", "[\"zhong-huan-plains\",null,null]" }, /* to fehlt */
            { "war1_r1t4", "\"fields\":[12,9,9]", "\"fields\":[12,9,8]" },                              /* Trio falsch */
            { "war1_r1t4", "\"com-dang\":{\"hsd\":3,\"neutral\":0", "\"com-dang\":{\"hsd\":2,\"neutral\":0" }, /* Summe */
            { "war1_r1t4", "\"com-dang\":{\"hsd\":3,\"neutral\":0", "\"com-dang\":{\"hsd\":2,\"neutral\":1" }, /* != Chronik */
            { "war1_r1t4", "\"com-dang\":{\"hsd\":3,\"neutral\":0", "\"com-dang\":{\"hsd\":3.5,\"neutral\":0" }, /* Bruch */
            { "war1_r1t4", "\"com-dang\":{\"hsd\":3,\"neutral\":0", "\"com-dang\":{\"hsd\":\"3\",\"neutral\":0" }, /* Text */
            { "war1_r1t4", "\"fields_per_zone\":3", "\"fields_per_zone\":12" },                           /* zu viele Felder */
            { "war1_r1t4", "\"decided\":null,\"ended_at\"", "\"decided\":{\"side\":\"jar\"},\"ended_at\"" }, /* Seite */
            { "war1_r1t4", "\"decided\":null,\"ended_at\"", "\"decided\":7,\"ended_at\"" },               /* kein Objekt */
            { "war1_r1t4", "\"until_turn\":8,\"zone\":\"com-dang\"}", "\"until_turn\":8,\"zone\":\"atlantis\"}" }, /* Befehl */
            { "war1_r1t4", "\"orders\":[{", "\"orders\":7,\"x\":[{" },                                  /* orders kein Feld */
            { "war1_r1t4", "\"kind\":\"attack\",\"side\":\"hsd\"", "\"kind\":\"attack\",\"side\":\"jar\"" }, /* Seite */
            { "war1_r1t4", "\"weeks\":4,", "\"weeks\":5," },                                             /* != Chronik */
            { "war1_r1t4_mid", "}],\"takes\":[{\"from\":\"rb\",\"hq\":false,\"owner_change\":null,\"to\":\"hsd\",\"zone\":\"tisho-rin\"}",
              "}],\"takes\":[{\"from\":\"rb\",\"hq\":false,\"owner_change\":null,\"to\":\"hsd\",\"zone\":\"atlantis\"}" },
            { "war1_r1t4_mid", "}],\"takes\":[{\"from\":\"rb\",\"hq\":false,\"owner_change\":null,",
              "}],\"takes\":[{\"from\":\"rb\",\"hq\":false,\"owner_change\":5," },                       /* owner_change */
            { "war1_r1t4_mid", "\"war_won\":null,\"week\":5", "\"war_won\":null,\"week\":7" },          /* live-Woche */
            { "war1_r2t3", "\"event\":\"war_decided\"", "\"event\":\"frozen\",\"x\":\"war_decided\"" },   /* bleibt ok */
        };
        for (k = 0; k < (int)(sizeof kBad / sizeof kBad[0]) && !why[0]; k++) {
            int expect_ok = strstr(kBad[k].b, "\"x\":\"war_decided\"") != NULL;
            rc = pw_repl(kBad[k].file, kBad[k].a, kBad[k].b, &w, &hit);
            if (!hit) WHY("Ersetzung %d griff nicht", k);
            else if (expect_ok ? rc != LCW_OK : (rc != LCW_E_BAD || w.nreg || w.weeks || w.has_live || w.norder))
                WHY("Fall %d -> %s", k, lcw_err_code(rc));
        }
        /* abgeschnitten an vielen Stellen: nie halbe Daten */
        js = lcw_fixture_w880("war1_r2t5", &n);
        for (k = 1; k < (int)n - 2 && !why[0]; k += 211) {
            rc = lcw_parse_war(js, (size_t)k, W8C, &w);
            if (rc != LCW_E_BAD || w.nreg) WHY("abgeschnitten bei %d -> %s", k, lcw_err_code(rc));
        }
        /* tief verschachtelt und 100 Feldwechsel in einer Woche */
        {
            char deep[400], *big, *t;
            size_t bn = 64 + 100 * 34;
            memset(deep, '[', 300);
            deep[300] = '\0';
            if (!why[0] && (rc = lcw_parse_war(deep, 300, W8C, &w)) != LCW_E_BAD) WHY("tief -> %s", lcw_err_code(rc));
            big = (char *)malloc(bn);
            if (big) {
                strcpy_s(big, bn, "\"takes\":[");
                for (k = 0; k < 100; k++) strcat_s(big, bn, k ? ",[\"hong-shan\",null,\"hsd\"]" : "[\"hong-shan\",null,\"hsd\"]");
                strcat_s(big, bn, "],\"turn\":1,");
                t = repl(lcw_fixture_w880("war1_r1t4", NULL),
                         "\"takes\":[[\"zhong-huan-plains\",null,\"hsd\"],[\"zhong-huan-plains\",null,\"hsd\"],"
                         "[\"zhong-huan-plains\",null,\"hsd\"]],\"turn\":1,", big);
                if (!why[0] && t && (rc = lcw_parse_war(t, strlen(t), W8C, &w)) != LCW_E_BAD) WHY("100 takes -> %s", lcw_err_code(rc));
                free(t);
                free(big);
            }
        }
    }
    C_RES("78u W903 echte Dateien kaputt (Ereignis, Feldwechsel ohne Feld/Zone/Seite, Trio, Felder je Zone: Summe, "
          "Chronik, Bruch, Text; fields_per_zone, decided, Befehle, weeks, live-takes, live-Woche, abgeschnitten, tief, "
          "100 Feldwechsel) -> bad", why);

    /* 78v: tolerant - fremde Felder, unbekannte Befehlsart, fremde/fehlende Zonen, Namen mit Steuerzeichen */
    why[0] = '\0';
    rc = pw_repl("war1_r1t4", "\"kind\":\"attack\",\"side\":\"rb\"", "\"kind\":\"feint\",\"side\":\"rb\"", &w, &hit);
    if (!hit || rc != LCW_OK || w.norder != 2) WHY("Befehlsart: rc %s befehle %d", lcw_err_code(rc), w.norder);
    rc = pw_repl("war1_r1t4", "{\"board\":", "{\"future\":{\"x\":[1,2,{\"y\":null}]},\"board\":", &w, &hit);
    if (!why[0] && (!hit || rc != LCW_OK)) WHY("fremdes Feld -> %s", lcw_err_code(rc));
    rc = pw_repl("war1_r1t4", "\"name\":\"Airlift\"", "\"name\":\"Air\\u0007lift\\u202e\\u2066\"", &w, &hit);
    if (!why[0] && (!hit || rc != LCW_OK || strcmp(w.reg[reg_named(&w, "tisho-rin")].name, "Air lift") != 0))
        WHY("Steuerzeichen: '%s'", w.reg[reg_named(&w, "tisho-rin")].name);
    rc = pw_repl("war1_r1t4", "\"name\":\"Airlift\"",
                 "\"name\":\"\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4"
                 "\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\\u00c4\"",
                 &w, &hit);
    if (!why[0] && (!hit || rc != LCW_OK || strlen(w.reg[reg_named(&w, "tisho-rin")].name) != 40))
        WHY("lang: %u Bytes", (unsigned)strlen(w.reg[reg_named(&w, "tisho-rin")].name));
    rc = pw_repl("war1_r1t4", "\"name\":\"Airlift\"", "\"name\":\" \"", &w, &hit);
    if (!why[0] && (!hit || rc != LCW_OK || strcmp(w.reg[reg_named(&w, "tisho-rin")].name, "Tisho Rin") != 0))
        WHY("leer: '%s'", w.reg[reg_named(&w, "tisho-rin")].name);
    rc = pw_repl("war1_r1t4", "\"board\":{", "\"board_old\":{", &w, &hit);
    if (!why[0] && (!hit || rc != LCW_OK || strcmp(w.reg[reg_named(&w, "tisho-rin")].name, "Tisho Rin") != 0 || w.fpz != 3))
        WHY("ohne Brett: rc %s '%s'", lcw_err_code(rc), w.reg[reg_named(&w, "tisho-rin")].name);
    rc = pw_repl("war1_r1t4", "\"id\":\"xin-feng-tian\",\"kind\":\"hq\"", "\"id\":\"atlantis\",\"kind\":\"hq\"", &w, &hit);
    if (!why[0] && (!hit || rc != LCW_OK || strcmp(w.reg[reg_named(&w, "xin-feng-tian")].name, "Xin Feng Tian") != 0))
        WHY("fremde Zone: rc %s", lcw_err_code(rc));
    rc = pw_repl("war1_r1t4", "\"name\":\"Ashfall\",\"number\":1", "\"name\":\"<b>\",\"number\":1", &w, &hit);
    if (!why[0] && (!hit || rc != LCW_OK || w.op[0] || strcmp(w.live.op, "Ashfall") != 0)) WHY("Operationsname");
    C_RES("78v W903 tolerant: fremde Felder, unbekannte Befehlsart, Zonenname mit Steuer-/Bidi-Zeichen, zu lang, leer, "
          "ohne Brett, fremde Zone, ungueltiger Operationsname", why);

    /* 78w: Krieg von Jahrzehnten (chronicle_omitted): Stand aus fields/owners; ohne fields bzw. widerspruechlich -> bad;
     * im Regionenmodell nicht erlaubt */
    why[0] = '\0';
    {
        char *t = cut_chron(lcw_fixture_w880("war1_final", NULL), 3), *t2, *t3;
        rc = t ? lcw_parse_war(t, strlen(t), W8C, &w) : -1;
        if (rc != LCW_OK || w.weeks != 16 || w.last.week != 16 || w.fcount[LCW_HSD] != 33)
            WHY("ausgelassen: rc %s weeks %d last %d", lcw_err_code(rc), w.weeks, w.last.week);
        t2 = t ? repl(t, "\"fields\":{\"com-dang\"", "\"fieldz\":{\"com-dang\"") : NULL;
        if (!why[0] && (!t2 || lcw_parse_war(t2, strlen(t2), W8C, &w) != LCW_E_BAD)) WHY("ohne fields nicht bad");
        t3 = t ? repl(t, "\"owners\":{\"com-dang\":\"hsd\"", "\"owners\":{\"com-dang\":\"rb\"") : NULL;
        if (!why[0] && (!t3 || lcw_parse_war(t3, strlen(t3), W8C, &w) != LCW_E_BAD)) WHY("owners gegen fields nicht bad");
        free(t);
        free(t2);
        free(t3);
        t = repl(kFxWar0, "{\"schema\":2,", "{\"chronicle_omitted\":1,\"schema\":2,");
        if (!why[0] && (!t || parse_str(t, &w) != LCW_E_BAD)) WHY("Regionenmodell mit chronicle_omitted nicht bad");
        free(t);
    }
    C_RES("78w W903 lange Kriege: chronicle_omitted (Stand aus fields/owners, ohne bzw. widerspruechlich bad), nicht im "
          "Regionenmodell", why);
}

static void w908_selftest(int *pass, int *fail);

void lcw_selftest(int *pass, int *fail)
{
    lcw_war_t w;
    lcw_main_t m;
    lcw_pilot_t p;
    lcw_bundle_t bu;
    char why[300], path[200], *b, rom[16];
    size_t n;
    int rc, k, cur;
    long req0 = g_lcw_requests;

    /* 78a: laufender Krieg, Woche 3 (RB steigt ein) */
    why[0] = '\0';
    rc = parse_str(kFxWar0, &w);
    if (rc != LCW_OK) WHY("rc %s", lcw_err_code(rc));
    if (!why[0] && (w.nreg != 11 || w.number != 1 || w.ended || w.winner || w.weeks != 2 || !w.has_live ||
                    w.live.week != 3 || w.live.round != 1 || w.live.turn != 3 || w.battles != 37 || w.pilots != 18))
        WHY("Kopf: nreg %d war %d ended %d weeks %d live %d/%d", w.nreg, w.number, w.ended, w.weeks, w.has_live, w.live.week);
    /* Besitz jetzt = Start + Wochen 1..2: HSD 4, PRF 3, RB 3, neutral 1 */
    if (!why[0] && (w.count[LCW_NEU] != 1 || w.count[LCW_HSD] != 4 || w.count[LCW_PRF] != 3 || w.count[LCW_RB] != 3 ||
                    w.reg[reg_named(&w, "zhong-huan-plains")].owner != LCW_HSD))
        WHY("Besitz neu %d hsd %d prf %d rb %d", w.count[0], w.count[1], w.count[2], w.count[3]);
    if (!why[0] && (w.live.change_reg != reg_named(&w, "ji-feng-basin") || w.live.change_from != LCW_PRF ||
                    w.live.change_to != LCW_RB || w.live.change_hq || w.live.war_won || w.live.nplace != 3 ||
                    w.live.placement[0] != LCW_RB || w.live.placement[2] != LCW_PRF || w.live.won[LCW_RB] != 1 ||
                    w.live.possible[LCW_RB] != 3))
        WHY("live: chg %d %d->%d place %d", w.live.change_reg, w.live.change_from, w.live.change_to, w.live.nplace);
    if (!why[0] && (w.last.week != 2 || w.last.event != LCW_EV_TAKEN || w.last.change_from != LCW_PRF ||
                    w.last.change_to != LCW_HSD || w.last.nplace != 2 || w.last.possible[LCW_RB] != 0))
        WHY("letzte Woche: %d ev %d", w.last.week, w.last.event);
    if (!why[0] && (w.reg[0].hq != LCW_HSD || w.reg[reg_named(&w, "lo-gui")].hq != LCW_PRF ||
                    w.reg[reg_named(&w, "jian-da")].hq != 0 || strcmp(w.reg[3].name, "Com D'Ang") != 0 ||
                    !w.in_war[LCW_RB] || w.out_week[LCW_RB]))
        WHY("Regionen/Seiten");
    C_RES("78a W827 war.json Beispiel: laufender Krieg, Besitz aus der Chronik, Turn jetzt (Platzierung, Wechsel)", why);

    /* 78b: drohender HQ-Fall (RB ausgeschieden) und beendeter Krieg */
    why[0] = '\0';
    rc = parse_str(kFxWar1, &w);
    if (rc != LCW_OK || !w.has_live || w.live.week != 14 || !w.live.change_hq ||
        w.live.change_reg != reg_named(&w, "lo-gui") || w.count[LCW_HSD] != 9 || w.count[LCW_PRF] != 1 ||
        w.count[LCW_RB] != 0 || w.in_war[LCW_RB] || w.out_week[LCW_RB] != 7 || !w.in_war[LCW_PRF] ||
        w.last.event != LCW_EV_NOCHANGE || w.last.change_reg != -1 || w.number != 2)
        WHY("HQ: rc %s live %d hq %d hsd %d rb-in %d out %d ev %d", lcw_err_code(rc), w.live.week, w.live.change_hq,
            w.count[1], w.in_war[3], w.out_week[3], w.last.event);
    rc = parse_str(kFxWar2, &w);
    if (!why[0] && (rc != LCW_OK || !w.ended || w.has_live || w.winner != LCW_HSD || w.weeks != 15 ||
                    w.count[LCW_HSD] != 11 || w.last.event != LCW_EV_WON || w.last.change_from != LCW_NEU ||
                    w.out_week[LCW_PRF] != 14 || w.last.nplace != 1))
        WHY("Ende: rc %s ended %d live %d win %d hsd %d ev %d", lcw_err_code(rc), w.ended, w.has_live, w.winner,
            w.count[1], w.last.event);
    lcw_roman(14, rom, sizeof rom);
    if (!why[0] && strcmp(rom, "XIV") != 0) WHY("roman 14 = %s", rom);
    lcw_roman(1, rom, sizeof rom);
    if (!why[0] && strcmp(rom, "I") != 0) WHY("roman 1 = %s", rom);
    C_RES("78b W827 war.json: drohender HQ-Fall (Seite ausgeschieden) und beendeter Krieg, Kriegsnummer roemisch", why);

    /* 78c: leer - leere Antwort, nur Leerraum; Krieg ohne entschiedenen Turn (Startkarte) */
    why[0] = '\0';
    if ((rc = lcw_parse_war("", 0, FX_CAMP, &w)) != LCW_E_EMPTY) WHY("leer -> %s", lcw_err_code(rc));
    if ((rc = lcw_parse_war(" \r\n\t", 4, FX_CAMP, &w)) != LCW_E_EMPTY) WHY("Leerraum -> %s", lcw_err_code(rc));
    if ((rc = lcw_parse_war(NULL, 0, FX_CAMP, &w)) != LCW_E_EMPTY) WHY("NULL -> %s", lcw_err_code(rc));
    if ((rc = lcw_parse_index("", 0, FX_CAMP, &cur)) != LCW_E_EMPTY) WHY("Index leer -> %s", lcw_err_code(rc));
    {
        char *t = repl(kFxWar0, FX_W0_CHRON, "\"chronicle\":[]");
        char *t2 = t ? repl(t, "\"weeks\":2", "\"weeks\":0") : NULL;
        char *t3 = t2 ? repl(t2, FX_W0_OWNERS,
                             "\"owners\":{\"xin-feng-tian\":\"hsd\",\"jian-da\":\"hsd\",\"wei-gu-pass\":\"hsd\","
                             "\"com-dang\":\"rb\",\"zhong-huan-plains\":null,\"hong-shan\":null,\"er-ting-highlands\":\"rb\","
                             "\"tisho-rin\":\"rb\",\"ji-feng-basin\":\"prf\",\"sha-wan-hills\":\"prf\",\"lo-gui\":\"prf\"}")
                        : NULL;
        char *t4 = t3 ? repl(t3, "\"live\":{\"week\":3", "\"live\":{\"week\":1") : NULL;
        rc = t4 ? parse_str(t4, &w) : -1;
        if (!why[0] && (rc != LCW_OK || w.weeks != 0 || w.last.week != 0 || w.count[LCW_HSD] != 3 ||
                        w.count[LCW_NEU] != 2 || !w.has_live || w.live.week != 1))
            WHY("ohne Chronik: rc %s weeks %d hsd %d", lcw_err_code(rc), w.weeks, w.count[1]);
        free(t);
        free(t2);
        free(t3);
        free(t4);
    }
    C_RES("78c W827 leer: 0 Bytes/Leerraum -> Leerzustand, Krieg ohne entschiedenen Turn -> Startkarte", why);

    /* 78d: kaputt bzw. unerwartet -> LCW_E_BAD, Ansicht leer */
    why[0] = '\0';
    {
        static const struct {
            const char *a, *b;
        } kBad[] = {
            { "\"schema\":2", "\"schema\":3" },
            { "\"kind\":\"war\"", "\"kind\":\"season\"" },
            { "\"id\":\"" FX_CAMP "\"", "\"id\":\"steelbound-s2\"" },
            { "{\"week\":2,", "{\"week\":3," },                                  /* Wochen nicht der Reihe nach */
            { "\"event\":\"region_taken\"", "\"event\":\"no_change\"" },         /* Ereignis passt nicht zum Wechsel */
            { "\"event\":\"region_taken\"", "\"event\":\"captured\"" },          /* unbekanntes Ereignis */
            { "[\"hsd\",\"prf\"],\"won\":[2,1,0]", "[\"hsd\",\"hsd\"],\"won\":[2,1,0]" }, /* Platzierung doppelt */
            { "\"won\":[2,1,0],\"possible\":[3,3,0]", "\"won\":[2,1,1],\"possible\":[3,3,0]" }, /* gewonnen > moeglich */
            { "\"won\":[0,1,0]", "\"won\":[0,1]" },                              /* kein Trio */
            { "\"start\":\"prf\"", "\"start\":\"jar\"" },                        /* Besitzer unbekannt */
            { "\"id\":\"jian-da\"", "\"id\":\"xin-feng-tian\"" },                /* Id doppelt */
            { "\"neighbours\":[\"wei-gu-pass\",\"jian-da\"]", "\"neighbours\":[\"wei-gu-pass\",\"lo-gui\"]" }, /* einseitig */
            { "\"ji-feng-basin\":\"prf\",\"sha-wan", "\"ji-feng-basin\":\"rb\",\"sha-wan" }, /* owners != Chronik */
            { "\"weeks\":2", "\"weeks\":3" },                                    /* weeks != Chronik */
            { "\"live\":{\"week\":3", "\"live\":{\"week\":5" },                  /* live-Woche */
            { "FX-NIE-DA", "x" },                                                /* Platzhalter, siehe unten */
            { "{\"id\":\"rb\",\"name\":\"RB\"", "{\"id\":\"jar\",\"name\":\"RB\"" }, /* Seite fehlt */
            { "\"region\":\"ji-feng-basin\"", "\"region\":\"nowhere\"" },        /* Wechsel unbekannte Region */
        };
        for (k = 0; k < (int)(sizeof kBad / sizeof kBad[0]) && !why[0]; k++) {
            char *t;
            if (strcmp(kBad[k].a, "FX-NIE-DA") == 0) continue;
            t = repl(kFxWar0, kBad[k].a, kBad[k].b);
            if (t && !strstr(t, kBad[k].b)) WHY("Ersetzung %d griff nicht", k);
            rc = t ? parse_str(t, &w) : -1;
            if (!why[0] && (rc != LCW_E_BAD || w.nreg != 0 || w.weeks != 0)) WHY("Fall %d -> %s", k, lcw_err_code(rc));
            free(t);
        }
    }
    {
        size_t half = strlen(kFxWar0) / 2;
        if (!why[0] && (rc = lcw_parse_war(kFxWar0, half, FX_CAMP, &w)) != LCW_E_BAD) WHY("abgeschnitten -> %s", lcw_err_code(rc));
        if (!why[0] && (rc = parse_str("{\"schema\":2,\"kind\":\"war\",\"campaign\":{\"id\":\"" FX_CAMP "\"}} x", &w)) != LCW_E_BAD)
            WHY("Rest nach dem Objekt -> %s", lcw_err_code(rc));
        if (!why[0] && (rc = parse_str("[1,2,3]", &w)) != LCW_E_BAD) WHY("Feld statt Objekt -> %s", lcw_err_code(rc));
        if (!why[0] && (rc = parse_str("{\"schema\":2", &w)) != LCW_E_BAD) WHY("offen -> %s", lcw_err_code(rc));
        if (!why[0] && (rc = parse_str("<html>404</html>", &w)) != LCW_E_BAD) WHY("HTML -> %s", lcw_err_code(rc));
    }
    C_RES("78d W827 war.json kaputt/unerwartet (Schema, Art, Kampagne, Wochen, Ereignis, Platzierung, Sektoren, Trio, "
          "Besitzer, Id, Nachbarn, owners/weeks/live gegen die Chronik, Seite, Wechsel, abgeschnitten, Rest, HTML) -> bad", why);

    /* 78e: zu gross - Auswertung und Abruf verwerfen > 256 KiB */
    why[0] = '\0';
    lcw_cache_clear();
    memset(&g_mk, 0, sizeof g_mk);
    lcw_set_transport(mk_tr);
    {
        char *big = (char *)malloc(LCW_MAX_BYTES + 2);
        if (big) {
            memset(big, ' ', LCW_MAX_BYTES + 1);
            memcpy(big, kFxWar0, strlen(kFxWar0));
            big[LCW_MAX_BYTES + 1] = '\0';
            if ((rc = lcw_parse_war(big, LCW_MAX_BYTES + 1, FX_CAMP, &w)) != LCW_E_BIG) WHY("Parser -> %s", lcw_err_code(rc));
            if (!why[0] && (rc = lcw_parse_war(big, LCW_MAX_BYTES, FX_CAMP, &w)) != LCW_OK)
                WHY("genau an der Grenze -> %s", lcw_err_code(rc));
            free(big);
        }
    }
    g_mk.big = LCW_MAX_BYTES + 1;
    lcw_path_index(FX_CAMP, path, sizeof path);
    rc = lcw_fetch(path, 1000, &b, &n);
    if (!why[0] && (rc != LCW_E_BIG || b || n)) WHY("Abruf -> %s (body %p)", lcw_err_code(rc), (void *)b);
    free(b);
    g_mk.big = 0;
    lcw_cache_clear();
    lcw_load_all(FX_CAMP, "", 1000, &bu);
    if (!why[0] && bu.st_war != LCW_E_NONE) WHY("nach Grenzfall: %s", lcw_err_code(bu.st_war));
    C_RES("78e W827 zu gross: > 256 KiB in Auswertung und Abruf -> big, genau 256 KiB ok", why);

    /* 78f: 404 -> Leerzustand; Fehler 60 s im Zwischenspeicher, dann neuer Versuch */
    why[0] = '\0';
    lcw_cache_clear();
    memset(&g_mk, 0, sizeof g_mk);
    lcw_load_all(FX_CAMP, "Kestrel", 1000, &bu);
    if (bu.st_war != LCW_E_NONE || bu.st_main != LCW_E_NONE || bu.st_pilot != -1 || g_mk.calls != 2)
        WHY("404: war %s main %s pilot %d calls %d", lcw_err_code(bu.st_war), lcw_err_code(bu.st_main), bu.st_pilot,
            g_mk.calls);
    lcw_load_all(FX_CAMP, "Kestrel", 1000 + LCW_TTL_ERR_MS - 1, &bu);
    if (!why[0] && (bu.st_war != LCW_E_NONE || g_mk.calls != 2)) WHY("404 nicht zwischengespeichert (calls %d)", g_mk.calls);
    g_mk.index = kFxIndex0; /* Index da, Kriegsdatei noch nicht */
    lcw_load_all(FX_CAMP, "Kestrel", 1000 + LCW_TTL_ERR_MS, &bu);
    if (!why[0] && (bu.st_war != LCW_E_NONE || g_mk.calls != 5 || strcmp(g_mk.last_war, "/v1/campaigns/steelbound-s1/war/1/war.json") != 0))
        WHY("Index ohne Krieg: war %s calls %d (%s)", lcw_err_code(bu.st_war), g_mk.calls, g_mk.last_war);
    C_RES("78f W827 404 -> none (Leerzustand), Fehler 60 s zwischengespeichert, dann neu; Krieg ueber Index-Nummer", why);

    /* 78g: Netzfehler und anderer HTTP-Status werden gemeldet, nicht als Daten gelesen */
    why[0] = '\0';
    lcw_cache_clear();
    memset(&g_mk, 0, sizeof g_mk);
    g_mk.rc_index = LCW_E_NET;
    lcw_load_all(FX_CAMP, "", 5000, &bu);
    if (bu.st_war != LCW_E_NET || bu.war.nreg != 0) WHY("net -> %s", lcw_err_code(bu.st_war));
    lcw_cache_clear();
    g_mk.rc_index = LCW_E_HTTP;
    lcw_load_all(FX_CAMP, "", 5000, &bu);
    if (!why[0] && bu.st_war != LCW_E_HTTP) WHY("http -> %s", lcw_err_code(bu.st_war));
    C_RES("78g W827 Netzfehler/HTTP-Fehler -> net/http ohne Daten", why);

    /* 78h: Index und Hauptdatei */
    why[0] = '\0';
    rc = lcw_parse_index(kFxIndex2, strlen(kFxIndex2), FX_CAMP, &cur);
    if (rc != LCW_OK || cur != 2) WHY("Index: rc %s current %d", lcw_err_code(rc), cur);
    {
        char *t = repl(kFxIndex2, "\"path\":\"2/war.json\"", "\"path\":\"../war.json\"");
        if (!why[0] && t && (rc = lcw_parse_index(t, strlen(t), FX_CAMP, &cur)) != LCW_E_BAD) WHY("Pfad-Trick -> %s", lcw_err_code(rc));
        free(t);
        t = repl(kFxIndex2, "\"current\":2", "\"current\":3");
        if (!why[0] && t && (rc = lcw_parse_index(t, strlen(t), FX_CAMP, &cur)) != LCW_E_BAD) WHY("current fehlt -> %s", lcw_err_code(rc));
        free(t);
        t = repl(kFxIndex2, "{\"war\":2,", "{\"war\":1,");
        if (!why[0] && t && (rc = lcw_parse_index(t, strlen(t), FX_CAMP, &cur)) != LCW_E_BAD) WHY("doppelt -> %s", lcw_err_code(rc));
        free(t);
    }
    rc = lcw_parse_main(kFxMain, strlen(kFxMain), FX_CAMP, "kESTREL", &m);
    if (!why[0] && (rc != LCW_OK || !m.has_sides || m.active[LCW_HSD] != 19 || m.active[LCW_PRF] != 17 ||
                    m.active[LCW_RB] != 11 || m.round != 2 || m.turn != 6 || !m.me_found ||
                    strcmp(m.me_slug, "kestrel") != 0 || m.me_side != LCW_RB || m.me_sorties != 14 || m.me_wins != 9 ||
                    m.me_kills != 31))
        WHY("main: rc %s sides %d act %d/%d/%d found %d slug %s side %d", lcw_err_code(rc), m.has_sides, m.active[1],
            m.active[2], m.active[3], m.me_found, m.me_slug, m.me_side);
    rc = lcw_parse_main(kFxMain, strlen(kFxMain), FX_CAMP, "Kestrel2", &m);
    if (!why[0] && (rc != LCW_OK || m.me_found)) WHY("fremder Name gefunden");
    rc = lcw_parse_main(kFxMain, strlen(kFxMain), FX_CAMP, "", &m);
    if (!why[0] && (rc != LCW_OK || m.me_found || m.active[LCW_RB] != 11)) WHY("ohne Gamertag");
    rc = lcw_parse_main(kFxMain, strlen(kFxMain), "steelbound-test", "Kestrel", &m);
    if (!why[0] && rc != LCW_E_BAD) WHY("andere Kampagne -> %s", lcw_err_code(rc));
    C_RES("78h W827 Index (laufender Krieg, Pfad nur <n>/war.json) und Hauptdatei (aktive Piloten, eigener Pilot)", why);

    /* 78i: Pilotenprofil: VTs (meistgefahrene zuerst), Slug muss passen */
    why[0] = '\0';
    rc = lcw_parse_pilot(kFxPilot, strlen(kFxPilot), FX_CAMP, "kestrel", &p);
    if (rc != LCW_OK || p.side != LCW_RB || p.sorties != 14 || p.nvt != 3 || p.vt_total != 3 ||
        strcmp(p.vt[0].vt, "Vitzh") != 0 || p.vt[0].driven != 7 || p.vt[1].wins != 3)
        WHY("rc %s side %d nvt %d vt0 %s", lcw_err_code(rc), p.side, p.nvt, p.vt[0].vt);
    rc = lcw_parse_pilot(kFxPilot, strlen(kFxPilot), FX_CAMP, "nightjar", &p);
    if (!why[0] && rc != LCW_E_BAD) WHY("fremder Slug -> %s", lcw_err_code(rc));
    C_RES("78i W827 Pilotenprofil: VTs, Seite, Slug-Pruefung", why);

    /* 78j: kompletter Durchlauf mit Attrappe; Erfolg 120 s zwischengespeichert; nie echtes Netz */
    why[0] = '\0';
    lcw_cache_clear();
    memset(&g_mk, 0, sizeof g_mk);
    g_mk.index = kFxIndex2;
    g_mk.war = kFxWar1;
    g_mk.main = kFxMain;
    g_mk.pilot = kFxPilot;
    lcw_load_all(FX_CAMP, "Kestrel", 10000, &bu);
    if (bu.st_war != LCW_OK || bu.war.number != 2 || bu.st_main != LCW_OK || bu.st_pilot != LCW_OK ||
        bu.pilot.nvt != 3 || g_mk.calls != 4 || strcmp(g_mk.last_war, "/v1/campaigns/steelbound-s1/war/2/war.json") != 0)
        WHY("Durchlauf: %s/%s/%d calls %d", lcw_err_code(bu.st_war), lcw_err_code(bu.st_main), bu.st_pilot, g_mk.calls);
    lcw_load_all(FX_CAMP, "Kestrel", 10000 + LCW_TTL_OK_MS - 1, &bu);
    if (!why[0] && (bu.st_pilot != LCW_OK || g_mk.calls != 4)) WHY("Zwischenspeicher: calls %d", g_mk.calls);
    lcw_load_all(FX_CAMP, "Kestrel", 10000 + LCW_TTL_OK_MS, &bu);
    if (!why[0] && g_mk.calls != 8) WHY("nach 120 s nicht neu (calls %d)", g_mk.calls);
    lcw_load_all(FX_CAMP, "Nobody", 10000 + LCW_TTL_OK_MS, &bu);
    if (!why[0] && (bu.st_pilot != -1 || bu.main.me_found)) WHY("unbekannter Pilot abgefragt");
    if (!why[0] && g_lcw_requests != req0) WHY("echter Transport benutzt (%ld)", g_lcw_requests - req0);
    C_RES("78j W827 Durchlauf index/war/main/pilot mit Attrappe, 120 s Zwischenspeicher, kein Netz", why);

    /* 78k: Pfade nur mit gueltiger Id/Slug/Nummer (kein Pfad-Trick) */
    why[0] = '\0';
    if (!lcw_path_index(FX_CAMP, path, sizeof path) || strcmp(path, "/v1/campaigns/steelbound-s1/war/index.json") != 0)
        WHY("index %s", path);
    if (!why[0] && (!lcw_path_war(FX_CAMP, 12, path, sizeof path) ||
                    strcmp(path, "/v1/campaigns/steelbound-s1/war/12/war.json") != 0))
        WHY("war %s", path);
    if (!why[0] && (!lcw_path_main(FX_CAMP, path, sizeof path) || strcmp(path, "/v1/campaigns/steelbound-s1.json") != 0))
        WHY("main %s", path);
    if (!why[0] && (!lcw_path_pilot(FX_CAMP, "kestrel-2", path, sizeof path) ||
                    strcmp(path, "/v1/campaigns/steelbound-s1/pilots/kestrel-2.json") != 0))
        WHY("pilot %s", path);
    if (!why[0] && (lcw_path_index("../x", path, sizeof path) || lcw_path_index("Steelbound", path, sizeof path) ||
                    lcw_path_index("", path, sizeof path) ||
                    lcw_path_index("a23456789012345678901234567890123", path, sizeof path) ||
                    lcw_path_war(FX_CAMP, 0, path, sizeof path) || lcw_path_war(FX_CAMP, 10000, path, sizeof path) ||
                    lcw_path_pilot(FX_CAMP, "a/b", path, sizeof path) || lcw_path_pilot(FX_CAMP, "x?y", path, sizeof path)))
        WHY("ungueltige Id/Slug/Nummer angenommen");
    C_RES("78k W827 Pfade nur fuer gueltige Kampagnen-Id, Kriegsnummer und Slug", why);

    /* 78l: Ansicht beim Fehler leer (keine halben Daten) */
    why[0] = '\0';
    parse_str(kFxWar0, &w);
    rc = parse_str("{\"schema\":2,\"kind\":\"war\",\"campaign\":{\"id\":\"" FX_CAMP "\"},\"war\":{},\"map\":{\"regions\":[]}}", &w);
    if (rc != LCW_E_BAD || w.nreg || w.live.change_reg != -1 || w.battles != -1 || w.has_live)
        WHY("rc %s nreg %d", lcw_err_code(rc), w.nreg);
    C_RES("78l W827 unbrauchbare Datei: Ansicht leer (keine halben Daten)", why);

    /* optional: fremde Beispieldatei (z. B. sbcampaign testdata/schema2/war.json) zum Abgleich mit toView() der
     * Webseite; Pfad aus SB_TEST_CAMP_WAR, Kampagne aus SB_TEST_CAMP_ID (Standard steelbound-s1), nur lesen */
    {
        char fp[600], cid[48];
        DWORD fl = GetEnvironmentVariableA("SB_TEST_CAMP_WAR", fp, sizeof fp);
        DWORD cl = GetEnvironmentVariableA("SB_TEST_CAMP_ID", cid, sizeof cid);
        if (cl == 0 || cl >= sizeof cid) strcpy_s(cid, sizeof cid, FX_CAMP);
        if (fl > 0 && fl < sizeof fp) {
            FILE *f = NULL;
            static char buf[LCW_MAX_BYTES + 1];
            size_t got = 0;
            why[0] = '\0';
            if (fopen_s(&f, fp, "rb") == 0 && f) {
                got = fread(buf, 1, LCW_MAX_BYTES, f);
                fclose(f);
            }
            buf[got] = '\0';
            rc = lcw_parse_war(buf, got, cid, &w);
            if (rc != LCW_OK) {
                WHY("Datei -> %s", lcw_err_code(rc));
            } else {
                lcw_turn_t *t = w.has_live ? &w.live : &w.last;
                printf("     (78x: war %d ended %d winner %d weeks %d | neu %d hsd %d prf %d rb %d | in_war %d%d%d | "
                       "%s week %d place %d %d %d | chg %s %d->%d hq %d won %d)\n", w.number, w.ended, w.winner, w.weeks,
                       w.count[0], w.count[1], w.count[2], w.count[3], w.in_war[1], w.in_war[2], w.in_war[3],
                       w.has_live ? "live" : "last", t->week, t->placement[0], t->nplace > 1 ? t->placement[1] : 0,
                       t->nplace > 2 ? t->placement[2] : 0, t->change_reg >= 0 ? w.reg[t->change_reg].id : "-",
                       t->change_from, t->change_to, t->change_hq, t->war_won);
            }
            C_RES("78x W827 Beispieldatei aus SB_TEST_CAMP_WAR", why);
        }
    }
    /* 78o W881: Operationsname (optional, nur Codewort-Zeichen; sonst leer, Anzeige ohne Namen). W903: "entschieden"
     * kommt nur noch aus war.decided des Servers (W880), nicht mehr aus dem Besitz abgeleitet - das Regionenmodell
     * kennt Regel b nicht (eine Seite mit allem = war_won, Krieg beendet). Regel b mit echten Dateien: 78r. */
    {
        static const char kBad1[] = FX_W3("\"<b>Cobalt</b>\"");
        static const char kBad2[] = FX_W3("\"ThisCodewordIsFarTooLongToShow\"");
        static const char kBad3[] = FX_W3("42");
        static const char kTwo[] = FX_W3("\"Cobalt II\"");
        static const char *const kBad[3] = { kBad1, kBad2, kBad3 };
        why[0] = '\0';
        rc = parse_str(kFxWar3, &w);
        if (rc != LCW_OK) WHY("rc %s", lcw_err_code(rc));
        if (!why[0] && (w.decided || w.ended || !w.has_live || w.live.round != 2 || w.live.turn != 8 ||
                        strcmp(w.live.op, "Cobalt") != 0 || w.live.change_reg >= 0 || w.fields_model))
            WHY("decided %d ended %d live %d r%d t%d op '%s'", w.decided, w.ended, w.has_live, w.live.round,
                w.live.turn, w.live.op);
        if (!why[0] && (parse_str(kTwo, &w) != LCW_OK || strcmp(w.live.op, "Cobalt II") != 0)) WHY("zweiter Durchlauf");
        for (k = 0; k < 3 && !why[0]; k++) {
            if (parse_str(kBad[k], &w) != LCW_OK || w.live.op[0]) WHY("ungueltiger Name %d", k);
        }
        if (!why[0] && (parse_str(kFxWar0, &w) != LCW_OK || w.decided || w.live.op[0])) WHY("laufend: decided %d", w.decided);
        if (!why[0] && (parse_str(kFxWar1, &w) != LCW_OK || w.decided)) WHY("HQ-Fall droht: decided %d", w.decided);
        if (!why[0] && (parse_str(kFxWar2, &w) != LCW_OK || w.decided || !w.ended)) WHY("beendet: decided %d", w.decided);
        C_RES("78o W881 Operationsname im laufenden Turn; Regionenmodell ohne abgeleitetes 'entschieden' (W903)", why);
    }
    w903_selftest(pass, fail); /* W903: echte W880-Dateien (Feldermodell, Regel b, Operation, Befehle, Grenzen) */
    w903r1_selftest(pass, fail); /* W903 R1: Textaufbau, Zahlen, Laufzeit, Namen (Sicherheitspruefung) */
    /* optional: Beispieldaten in einen Ordner schreiben (SB_TEST_CAMP_DUMP), um sie mit toView() der Webseite zu pruefen */
    {
        char dir[600], fp[700];
        DWORD dl = GetEnvironmentVariableA("SB_TEST_CAMP_DUMP", dir, sizeof dir);
        if (dl > 0 && dl < sizeof dir) {
            static const char *const kName[4] = { "war0.json", "war1.json", "war2.json", "index2.json" };
            for (k = 0; k < 4; k++) {
                FILE *f = NULL;
                const char *src = k < 3 ? lcw_fixture_war(k) : kFxIndex2;
                _snprintf_s(fp, sizeof fp, _TRUNCATE, "%s/%s", dir, kName[k]);
                if (fopen_s(&f, fp, "wb") == 0 && f) {
                    fwrite(src, 1, strlen(src), f);
                    fclose(f);
                }
            }
            printf("     (78y: Beispieldaten nach %s geschrieben)\n", dir);
        }
    }
    w908_selftest(pass, fail); /* W908: Testweg der Kriegsanzeige (nur Loopback) */
    lcw_set_transport(NULL);
    lcw_cache_clear();
}

/* ------------------------------------------------------------------ */
/* W908 CAMP-E2E-2: Testweg SB_CAMPWAR_API (nur Loopback, nur Testbau) */
/* ------------------------------------------------------------------ */
static void w908_selftest(int *pass, int *fail)
{
    /* angenommen: genau Loopback mit Port; abgelehnt: alles andere (auch Tarnformen) */
    static const struct {
        const char *v, *host;
        int port;
    } kOk[] = {
        { "127.0.0.1:47100", "127.0.0.1", 47100 },
        { "localhost:1", "localhost", 1 },
        { "[::1]:65535", "[::1]", 65535 },
    };
    static const char *const kBad[] = {
        "api.core.steelbound.dev:443", "10.0.0.5:47100", "192.168.1.2:80", "example.com:80", "127.0.0.2:80",
        "127.0.0.1.evil.example:80", "127.0.0.1@evil.example:80", "evil.example@127.0.0.1:80", "http://127.0.0.1:80",
        "https://127.0.0.1:443", "127.0.0.1:80/v1", "127.0.0.1:80?x", "127.0.0.1:", "127.0.0.1", "127.0.0.1:0",
        "127.0.0.1:65536", "127.0.0.1:099999", "127.0.0.1:-1", "127.0.0.1:+80", "127.0.0.1: 80", " 127.0.0.1:80",
        "127.0.0.1:80 ", "LOCALHOST:80", "localhost.:80", "::1:80", "[::1]", "[::ffff:127.0.0.1]:80", "0.0.0.0:80",
        "2130706433:80", "127.1:80", "", NULL,
    };
    char why[300] = "", host[64], keep[200] = "";
    int k, port, had;
    for (k = 0; k < (int)(sizeof kOk / sizeof kOk[0]) && !why[0]; k++) {
        if (!lcw_parse_test_api(kOk[k].v, host, sizeof host, &port) || strcmp(host, kOk[k].host) != 0 ||
            port != kOk[k].port)
            WHY("Loopback '%s' nicht angenommen (host '%s' port %d)", kOk[k].v, host, port);
    }
    for (k = 0; k < (int)(sizeof kBad / sizeof kBad[0]) && !why[0]; k++) {
        if (lcw_parse_test_api(kBad[k], host, sizeof host, &port) || host[0] || port)
            WHY("fremder Wert '%s' angenommen", kBad[k] ? kBad[k] : "(null)");
    }
    if (!why[0] && lcw_parse_test_api("127.0.0.1:80", host, 8, &port)) WHY("zu kleiner Puffer angenommen");
    C_RES("78z3 W908 Testweg Kriegsanzeige: nur Loopback mit Port, fremde Hosts/Schema/Pfad/Tarnformen abgelehnt", why);

    /* Umgebung: ohne Schalter fester Host, fremder Host -> fester Host, Loopback -> Testweg */
    why[0] = '\0';
    had = GetEnvironmentVariableA(LCW_TEST_ENV_API, keep, sizeof keep) > 0;
    SetEnvironmentVariableA(LCW_TEST_ENV_API, NULL);
    if (lcw_test_api(host, sizeof host, &port) || host[0] || port) WHY("ohne Schalter aktiv");
    SetEnvironmentVariableA(LCW_TEST_ENV_API, "10.0.0.5:47100");
    if (!why[0] && lcw_test_api(host, sizeof host, &port)) WHY("fremder Host in der Umgebung angenommen");
    SetEnvironmentVariableA(LCW_TEST_ENV_API, "api.core.steelbound.dev:80");
    if (!why[0] && lcw_test_api(host, sizeof host, &port)) WHY("fester Host auf anderem Port/ohne TLS angenommen");
    SetEnvironmentVariableA(LCW_TEST_ENV_API, "127.0.0.1:47123");
    if (!why[0] && (!lcw_test_api(host, sizeof host, &port) || strcmp(host, "127.0.0.1") != 0 || port != 47123))
        WHY("Loopback in der Umgebung nicht angenommen");
    SetEnvironmentVariableA(LCW_TEST_ENV_API, had ? keep : NULL);
    if (!why[0] && strcmp(LCW_HOST, "api.core.steelbound.dev") != 0) WHY("fester Host geaendert");
    C_RES("78z4 W908 Testweg Umgebung: ohne Schalter fester Host, fremder Host abgelehnt, Loopback angenommen", why);

    /* R1: Kampagne/Gamertag des Testwegs - zu lange Werte abgelehnt (Standard bzw. kein Gamertag), nie abgeschnitten */
    {
        static const char *const kEnv[2] = { "SB_CAMPWAR_CAMPAIGN", "SB_CAMPWAR_GAMERTAG" };
        char keepv[2][200], camp[48], gt[16], gt64[64];
        int hadv[2], i;
        why[0] = '\0';
        for (i = 0; i < 2; i++) hadv[i] = GetEnvironmentVariableA(kEnv[i], keepv[i], sizeof keepv[i]) > 0;
        SetEnvironmentVariableA(kEnv[0], "w908-camp");
        SetEnvironmentVariableA(kEnv[1], "Kestrel");
        lcw_test_params(camp, sizeof camp, gt, sizeof gt);
        if (strcmp(camp, "w908-camp") != 0 || strcmp(gt, "Kestrel") != 0) WHY("gueltige Werte nicht uebernommen");
        SetEnvironmentVariableA(kEnv[0], "w908-camp-0123456789-0123456789-0123456789-0123456789-0123456789-01234");
        SetEnvironmentVariableA(kEnv[1], "Kestrel-Kestrel-1"); /* 17 Byte: passt nicht in 16 */
        lcw_test_params(camp, sizeof camp, gt, sizeof gt);
        if (!why[0] && (strcmp(camp, "steelbound-s1") != 0 || gt[0]))
            WHY("zu lange Werte abgeschnitten statt abgelehnt (camp '%s' gt '%s')", camp, gt);
        SetEnvironmentVariableA(kEnv[0], "W908 Camp");
        SetEnvironmentVariableA(kEnv[1], "0123456789012345678901234567890123456789x"); /* 41 Byte */
        lcw_test_params(camp, sizeof camp, gt64, sizeof gt64);
        if (!why[0] && (strcmp(camp, "steelbound-s1") != 0 || gt64[0])) WHY("ungueltige Kampagne/Gamertag > 40 Byte");
        for (i = 0; i < 2; i++) SetEnvironmentVariableA(kEnv[i], hadv[i] ? keepv[i] : NULL);
        C_RES("78z5 W908 R1 Testweg-Parameter: zu lange Kampagne/Gamertag abgelehnt statt abgeschnitten", why);
    }
}

/* Kampagne und Gamertag des Testwegs (SB_CAMPWAR_CAMPAIGN, SB_CAMPWAR_GAMERTAG), nur Testbau */
void lcw_test_params(char *camp, size_t ccap, char *gt, size_t gcap)
{
    char p[160], v[64];
    DWORD n;
    strcpy_s(camp, ccap, "steelbound-s1");
    gt[0] = '\0';
    /* W908 R1: Rueckgabe pruefen - 0 = fehlt, >= Puffer = zu lang (Puffer dann nicht beschrieben), nie abschneiden */
    n = GetEnvironmentVariableA("SB_CAMPWAR_CAMPAIGN", v, (DWORD)sizeof v);
    if (n > 0 && n < sizeof v && n < ccap && lcw_path_index(v, p, sizeof p)) {
        strcpy_s(camp, ccap, v);
    }
    /* Gamertag: in 64 Byte lesen, laenger als 40 Byte oder als der Zielpuffer -> keiner (statt abgeschnitten) */
    if (u8_GetEnv("SB_CAMPWAR_GAMERTAG", v, sizeof v) > 0 && strlen(v) <= 40 && strlen(v) < gcap) {
        strcpy_s(gt, gcap, v);
    }
}

/* --camp-war-dump: ein Durchlauf des Tabs gegen den Testweg (nie gegen den festen Host), Ansichtsmodell als Zeilen
 * "schluessel=wert" (keine Namen, keine Adressen). Rueckgabe 0 ok, 1 Abruf/Format-Fehler, 2 kein Testweg. */
int lcw_dump_cli(void)
{
    static const char *const kS[4] = { "-", "HSD", "PRF", "RB" };
    char camp[48], gt[64], host[64];
    int port;
    lcw_bundle_t *b;
    lcw_war_t *w;
    if (!lcw_test_api(host, sizeof host, &port)) {
        printf("error no_test_target (" LCW_TEST_ENV_API "=127.0.0.1:<port> fehlt oder ist kein Loopback)\n");
        return 2;
    }
    lcw_test_params(camp, sizeof camp, gt, sizeof gt);
    b = (lcw_bundle_t *)calloc(1, sizeof *b);
    if (!b) return 1;
    lcw_cache_clear();
    lcw_load_all(camp, gt, GetTickCount64(), b);
    w = &b->war;
    printf("campwar st_war=%s st_main=%s st_pilot=%s gamertag=%d\n", lcw_err_code(b->st_war), lcw_err_code(b->st_main),
           b->st_pilot < 0 ? "-" : lcw_err_code(b->st_pilot), gt[0] != '\0');
    if (b->st_war == LCW_OK) {
        printf("index current=%d prev_war=%d prev_winner=%s prev_weeks=%d\n", b->idx.current, b->idx.prev_war,
               kS[b->idx.prev_winner & 3], b->idx.prev_weeks);
        printf("war number=%d ended=%d winner=%s decided=%s weeks=%d fields=%d fpz=%d zones=%d own=%d/%d/%d/%d "
               "fown=%d/%d/%d/%d battles=%d pilots=%d op=%s\n",
               w->number, w->ended, kS[w->winner & 3], kS[w->decided & 3], w->weeks, w->fields_model, w->fpz, w->nreg,
               w->count[0], w->count[1], w->count[2], w->count[3], w->fcount[0], w->fcount[1], w->fcount[2],
               w->fcount[3], w->battles, w->pilots, w->op[0] ? "1" : "0");
        printf("live has=%d week=%d round=%d turn=%d nplace=%d first=%s k=%d takes=%d frozen=%d ends_war=%d\n",
               w->has_live, w->live.week, w->live.round, w->live.turn, w->live.nplace,
               kS[(w->live.nplace ? w->live.placement[0] : 0) & 3], w->live.k, w->live.ntake, w->live.frozen,
               w->live.ends_war);
        printf("last week=%d round=%d turn=%d event=%d takes=%d\n", w->last.week, w->last.round, w->last.turn,
               w->last.event, w->last.ntake);
    }
    if (b->st_main == LCW_OK) {
        lcw_main_t *m = &b->main;
        printf("main round=%d turn=%d sides=%d active=%d/%d/%d influence=%d/%d/%d me_found=%d me_side=%s "
               "me_sorties=%d me_wins=%d me_kills=%d\n",
               m->round, m->turn, m->has_sides, m->active[1], m->active[2], m->active[3], m->influence[1],
               m->influence[2], m->influence[3], m->me_found, kS[m->me_side & 3], m->me_sorties, m->me_wins,
               m->me_kills);
    }
    if (b->st_pilot == LCW_OK) {
        printf("pilot side=%s sorties=%d wins=%d kills=%d nvt=%d vt_total=%d\n", kS[b->pilot.side & 3],
               b->pilot.sorties, b->pilot.wins, b->pilot.kills, b->pilot.nvt, b->pilot.vt_total);
    }
    {
        int rc = b->st_war == LCW_OK && b->st_main == LCW_OK ? 0 : 1;
        free(b);
        lcw_cache_clear();
        return rc;
    }
}
