/* launcher_camppilot.c - W839 KAMP-K40b: eigene Kampagnendaten (siehe launcher_camppilot.h). Rein, ohne Netz.
 * Einzige Stelle, die die Antwort von campaign_pilot und den Rumpf von campaign_carryover kennt (steelnet
 * net/steelnet/campdata.py view/parse_choice, PROTOKOLL.md "W838"). ASCII. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_camppilot.h"
#include "launcher_jdoc.h"

static const char *const kSides[LCP_SIDES] = { "none", "hsd", "prf", "rb", "jar" };
static const char *const kTiers[] = { "gen2_strong", "gen3" };
static const char *const kSources[] = { "convoy", "time_of_death" };
static const char *const kClasses[LCP_CL_N] = { "gen1", "gen2_weak", "gen2_strong", "gen3", "jar_n", "jar_claim" };
static const char *const kPStates[] = { "open", "limit", "locked", "voucher", "no_voucher" };
static const char *const kDecided[] = { "", "pilot", "auto" };
static const char *const kSupply[] = { "carryover_sp", "winner_side" };
static const char *const kStates[] = { "ok", "no_player", "suspended", "rules_off", "off", "unavailable" };

/* LoC-VT nach Typ (Reihenfolge wie harness/src/loc_botload.c k_vt und der Kampagnen-Kern; Typ 4 gibt es nicht) */
static const char *const kVtName[LCP_VT_TYPES] = {
    "Vitzh",           "m-Vitzh",        "Vortex",        "Juggernaut",    "",               "Falchion",
    "Blade",           "Decider",        "Scare Face",    "Scare Face A1", "Prominence M1",  "Prominence M2",
    "Prominence M3",   "Scare Face II",  "Rapier",        "Quasar",        "Jaralaccs C",    "Jaralaccs NS-R",
    "Jaralaccs N",     "Regal Dress N",  "Regal Dress A", "Behemoth",      "Maelstrom",      "Sheepdog",
    "Garpike",         "Siegeszug",      "Colt Executive", "Colt",         "Jaralaccs Macabre", "Earth Shaker",
    "Yellow Jacket",   "Decider Volcanic",
};

/* W924 (K22): Item-Namen des Spiels nach Index (Reihenfolge docs/loc/LOC_ITEMS.tsv, harness loc_items.c k_item_name);
 * Eigennamen wie die VT-Namen, nicht uebersetzt */
static const char *const kItemName[LCP_ITEMS] = {
    "Adv. Balancer Lv1",    "Adv. Balancer Lv2",    "Adv. Balancer Lv3",    "Additional Mount Lv1", "Additional Mount Lv2",
    "Additional Mount Lv3", "Advanced Mount Lv1",   "Advanced Mount Lv2",   "Advanced Mount Lv3",   "Tactician Lv1",
    "Tactician Lv2",        "Tactician Lv3",        "Strategic Unit Lv1",   "Strategic Unit Lv2",   "Strategic Unit Lv3",
    "Supply Battalion Lv1", "Supply Battalion Lv2", "Supply Battalion Lv3", "Power Cell Lv1",       "Power Cell Lv2",
    "Power Cell Lv3",       "Mechanic Unit Lv1",    "Mechanic Unit Lv2",    "Mechanic Unit Lv3",    "Anti-Shock Body",
    "General's Inspection", "Goddess of War",       "Advanced Radar",       "Advanced Armor",       "Surveillance System",
};

const char *lcp_item_name(int item)
{
    return item >= 0 && item < LCP_ITEMS ? kItemName[item] : "";
}

const char *lcp_vt_name(int type)
{
    return type >= 0 && type < LCP_VT_TYPES ? kVtName[type] : "";
}

const char *lcp_side_short(int side)
{
    static const char *const k[LCP_SIDES] = { "", "HSD", "PRF", "RB", "JAR" };
    return side > 0 && side < LCP_SIDES ? k[side] : "";
}

const char *lcp_state_code(int state)
{
    return state >= 0 && state <= LCP_ST_UNAVAILABLE ? kStates[state] : "?";
}

/* ------------------------------------------------------------------ */
/* Seite ohne "none" (Listeneintraege) */
static int get_side(const jdoc_t *d, int obj, const char *key, int *v)
{
    return jd_get_word(d, obj, key, kSides, LCP_SIDES, -1, v) && *v != LCP_NONE;
}

/* ------------------------------------------------------------------ */
/* Eintraege (kaputt -> 0, faellt weg)                                 */
/* ------------------------------------------------------------------ */
static int rd_claim(const jdoc_t *d, int o, lcp_claim_t *c)
{
    int i = jd_get(d, o, "value"), k;
    char b[40];
    double v = 0.0;
    if (!jd_is_obj(d, o) || !get_side(d, o, "side", &c->side) || !jd_get_word(d, o, "tier", kTiers, 2, -1, &c->tier) ||
        !jd_get_int(d, o, "place", 0, 100000, 0, &c->place) || !jd_get_int(d, o, "of", 0, 100000, 0, &c->of) ||
        c->place > c->of)
        return 0;
    if (i >= 0) { /* Zahl (auch mit Nachkommastellen), endlich, 0..1e6 */
        if (d->t[i].type != JT_PRIM || d->t[i].end - d->t[i].start > 32) return 0;
        for (k = d->t[i].start; k < d->t[i].end; k++) {
            if (!strchr("0123456789.eE+-", d->js[k])) return 0;
        }
        jd_str(d, i, b, sizeof b);
        v = strtod(b, NULL);
        if (!isfinite(v) || v < 0.0 || v > 1e6) return 0;
    }
    c->value100 = (int)floor(v * 100.0 + 0.5);
    return 1;
}

static int rd_voucher(const jdoc_t *d, int o, lcp_voucher_t *v)
{
    return jd_is_obj(d, o) && get_side(d, o, "side", &v->side) && jd_get_word(d, o, "tier", kTiers, 2, -1, &v->tier) &&
           jd_get_word(d, o, "source", kSources, 2, -1, &v->source) &&
           jd_get_ll(d, o, "held_since", 0, LCP_MAX_TIME, 0, &v->held_since) &&
           jd_get_ll(d, o, "expires_at", 0, LCP_MAX_TIME, 0, &v->expires_at);
}

static int rd_serial(const jdoc_t *d, int o, uint32_t *s)
{
    long long t;
    if (!jd_get_ll(d, o, "serial", 0, LCP_MAX_SERIAL, 0, &t)) return 0;
    *s = (uint32_t)t;
    return 1;
}

static int rd_hangar(const jdoc_t *d, int o, lcp_hangar_t *h)
{
    int vts, n, k;
    if (!jd_is_obj(d, o) || !get_side(d, o, "side", &h->side) || !jd_get_int(d, o, "used", 0, 100000, 0, &h->used) ||
        !jd_get_int(d, o, "capacity", 0, 100000, 0, &h->capacity) || !jd_get_int(d, o, "count", 0, 100000, 0, &h->count))
        return 0;
    vts = jd_get(d, o, "vts");
    n = jd_list_n(d, vts);
    h->nvt = 0;
    for (k = 0; k < n && k < LCP_MAX_VTS; k++) {
        int e = jd_item(d, vts, k);
        lcp_vt_t *v = &h->vt[h->nvt];
        if (jd_is_obj(d, e) && jd_get_int(d, e, "type", 0, LCP_VT_TYPES - 1, 0, &v->type) && rd_serial(d, e, &v->serial) &&
            jd_get_int(d, e, "space", 0, 1000, 0, &v->space))
            h->nvt++;
    }
    if (h->count < h->nvt) h->count = h->nvt;
    return 1;
}

static int rd_cand(const jdoc_t *d, int o, lcp_cand_t *c)
{
    if (!jd_is_obj(d, o) || !jd_get_int(d, o, "type", 0, LCP_VT_TYPES - 1, 0, &c->type) || !rd_serial(d, o, &c->serial) ||
        !get_side(d, o, "side", &c->side) || !jd_get_int(d, o, "gen", 1, 2, -1, &c->gen) ||
        !jd_get_int(d, o, "space", 0, 1000, 0, &c->space))
        return 0;
    c->chosen = jd_get_true(d, o, "chosen");
    return 1;
}

static int rd_carry(const jdoc_t *d, int o, lcp_carry_t *c)
{
    int i, n, k;
    long long dl;
    memset(c, 0, sizeof *c);
    if (!jd_is_obj(d, o)) return 0;
    if (!jd_get_int(d, o, "round", 1, LCP_MAX_ROUND, -1, &c->round) || !jd_get_ll(d, o, "deadline", 0, LCP_MAX_TIME, 0, &dl) ||
        !jd_get_word(d, o, "decided", kDecided, 3, 0, &c->decided) || !jd_get_int(d, o, "max_gen1", 0, 3, 0, &c->max_gen1) ||
        !jd_get_int(d, o, "max_gen2", 0, 1, 0, &c->max_gen2)) {
        memset(c, 0, sizeof *c);
        return 0;
    }
    c->deadline = dl;
    c->ranked = jd_get_true(d, o, "ranked");
    c->winner_side = jd_get_true(d, o, "winner_side");
    i = jd_get(d, o, "candidates");
    n = jd_list_n(d, i);
    for (k = 0; k < n && k < LCP_MAX_CAND; k++) {
        if (rd_cand(d, jd_item(d, i, k), &c->cand[c->ncand])) c->ncand++;
    }
    i = jd_get(d, o, "prize");
    if (jd_is_obj(d, i) && jd_get_int(d, i, "type", 0, LCP_VT_TYPES - 1, -1, &c->prize_type) &&
        rd_serial(d, i, &c->prize_serial) && get_side(d, i, "side", &c->prize_side)) {
        c->has_prize = 1;
    } else {
        c->prize_type = c->prize_side = 0;
        c->prize_serial = 0;
    }
    i = jd_get(d, o, "supply");
    n = jd_list_n(d, i);
    for (k = 0; k < n && k < LCP_MAX_SUPPLY; k++) {
        int e = jd_item(d, i, k);
        if (jd_is_obj(d, e) && jd_get_word(d, e, "reason", kSupply, 2, -1, &c->supply[c->nsupply].reason) &&
            jd_get_int(d, e, "amount", 0, 10000000, 0, &c->supply[c->nsupply].amount))
            c->nsupply++;
    }
    c->have = 1;
    return 1;
}

static int rd_purchase(const jdoc_t *d, int o, lcp_purchase_t *p)
{
    return jd_is_obj(d, o) && get_side(d, o, "side", &p->side) && jd_get_word(d, o, "class", kClasses, LCP_CL_N, -1, &p->cls) &&
           jd_get_word(d, o, "state", kPStates, 5, -1, &p->state) && jd_get_int(d, o, "from_turn", 0, 8, 0, &p->from_turn) &&
           jd_get_int(d, o, "left", -1, 10000, 0, &p->left);
}

/* W924: Items wie campdata._items - Index 0..29 einmal, Anzahl 1..99, kaputte Eintraege fallen weg; sortiert */
static void rd_items(const jdoc_t *d, int i, lcp_pilot_t *out)
{
    int cnt = jd_list_n(d, i), k, have[LCP_ITEMS], n;
    memset(have, 0, sizeof have);
    for (k = 0; k < cnt && k < LCP_ITEMS; k++) {
        int o = jd_item(d, i, k), it, c;
        if (!jd_is_obj(d, o) || !jd_get_int(d, o, "item", 0, LCP_ITEMS - 1, -1, &it) || it < 0 ||
            !jd_get_int(d, o, "count", 1, LCP_ITEM_MAX, 0, &c) || c < 1 || have[it])
            continue;
        have[it] = c;
    }
    for (n = 0, k = 0; k < LCP_ITEMS; k++) {
        if (!have[k]) continue;
        out->item[n].item = k;
        out->item[n].count = have[k];
        n++;
    }
    out->nitem = n;
}

int lcp_parse(const char *js, size_t n, lcp_pilot_t *out)
{
    jdoc_t d;
    int ok = 0, i, cnt, k;
    long long t;
    memset(out, 0, sizeof *out);
    out->state = LCP_ST_UNAVAILABLE;
    if (!js || n == 0 || n > LCP_RESP_MAX || !jd_parse(&d, js, n)) return -1;
    if (d.n < 1 || d.t[0].type != JT_OBJ || !jd_only_ws(js, (size_t)d.t[0].end, n)) goto done;
    if (!jd_prim_is(&d, jd_get(&d, 0, "ok"), "true")) goto done;
    if (!jd_get_word(&d, 0, "state", kStates, 6, -1, &out->state)) goto done;
    if (out->state != LCP_ST_OK) { /* ohne Daten (Listen leer, carryover null) */
        ok = 1;
        goto done;
    }
    if (!jd_get_int(&d, 0, "round", 0, LCP_MAX_ROUND, 0, &out->round) || !jd_get_int(&d, 0, "turn", 0, 8, 0, &out->turn) ||
        !jd_get_ll(&d, 0, "turn_ends_at", 0, LCP_MAX_TIME, 0, &t) ||
        !jd_get_word(&d, 0, "side", kSides, LCP_SIDES, LCP_NONE, &out->side))
        goto done;
    out->turn_ends_at = t;
    i = jd_get(&d, 0, "claims");
    cnt = jd_list_n(&d, i);
    for (k = 0; k < cnt && k < LCP_MAX_CLAIMS; k++) {
        if (rd_claim(&d, jd_item(&d, i, k), &out->claim[out->nclaim])) out->nclaim++;
    }
    i = jd_get(&d, 0, "vouchers");
    cnt = jd_list_n(&d, i);
    for (k = 0; k < cnt && k < LCP_MAX_VOUCHERS; k++) {
        if (rd_voucher(&d, jd_item(&d, i, k), &out->voucher[out->nvoucher])) out->nvoucher++;
    }
    i = jd_get(&d, 0, "hangars");
    cnt = jd_list_n(&d, i);
    for (k = 0; k < cnt && k < LCP_MAX_HANGARS; k++) {
        if (rd_hangar(&d, jd_item(&d, i, k), &out->hangar[out->nhangar])) out->nhangar++;
    }
    i = jd_get(&d, 0, "carryover");
    if (i >= 0 && !jd_prim_is(&d, i, "null")) rd_carry(&d, i, &out->carry); /* kaputt -> kein Uebertrag (wie campdata) */
    i = jd_get(&d, 0, "purchases");
    cnt = jd_list_n(&d, i);
    for (k = 0; k < cnt && k < LCP_MAX_PURCH; k++) {
        if (rd_purchase(&d, jd_item(&d, i, k), &out->purch[out->npurch])) out->npurch++;
    }
    rd_items(&d, jd_get(&d, 0, "items"), out);
    ok = 1;
done:
    jd_free(&d);
    if (!ok) {
        memset(out, 0, sizeof *out);
        out->state = LCP_ST_UNAVAILABLE;
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Auswahl                                                             */
/* ------------------------------------------------------------------ */
static int pick_ok(int type, uint32_t serial)
{
    return type >= 0 && type < LCP_VT_TYPES && type != 4 && serial >= 1 && serial <= LCP_MAX_SERIAL;
}

int lcp_carry_body(int round, const int *type, const uint32_t *serial, int n, int confirm_none, char *out, size_t cap)
{
    size_t o;
    int k, j;
    if (!out || cap < 32) return 0;
    out[0] = '\0';
    if (round < 1 || round > LCP_MAX_ROUND || n < 0 || n > LCP_MAX_PICKS || (n == 0 && !confirm_none)) return 0;
    for (k = 0; k < n; k++) {
        if (!pick_ok(type[k], serial[k])) return 0;
        for (j = 0; j < k; j++) {
            if (type[j] == type[k] && serial[j] == serial[k]) return 0;
        }
    }
    o = (size_t)_snprintf_s(out, cap, _TRUNCATE, ",\"round\":%d,\"vts\":[", round);
    for (k = 0; k < n; k++) {
        int w = _snprintf_s(out + o, cap - o, _TRUNCATE, "%s[%d,%lu]", k ? "," : "", type[k], (unsigned long)serial[k]);
        if (w < 0) {
            out[0] = '\0';
            return 0;
        }
        o += (size_t)w;
    }
    if (o + 2 > cap) {
        out[0] = '\0';
        return 0;
    }
    out[o++] = ']';
    out[o] = '\0';
    return 1;
}

void lcp_picks_fmt(const int *type, const uint32_t *serial, int n, char *out, size_t cap)
{
    size_t o = 0;
    int k;
    if (!cap) return;
    out[0] = '\0';
    for (k = 0; k < n; k++) {
        int w = _snprintf_s(out + o, cap - o, _TRUNCATE, "%s%d:%lu", k ? "," : "", type[k], (unsigned long)serial[k]);
        if (w < 0) {
            out[0] = '\0';
            return;
        }
        o += (size_t)w;
    }
}

int lcp_picks_parse(const char *s, int *type, uint32_t *serial, int cap)
{
    int n = 0;
    const char *p = s;
    if (!s) return -1;
    if (!*s) return 0;
    for (;;) {
        char *e;
        unsigned long t, sr;
        if (*p < '0' || *p > '9') return -1;
        t = strtoul(p, &e, 10);
        if (*e != ':' || e - p > 2) return -1;
        p = e + 1;
        if (*p < '0' || *p > '9') return -1;
        sr = strtoul(p, &e, 10);
        if (e - p > 10 || sr > LCP_MAX_SERIAL || n >= cap || !pick_ok((int)t, (uint32_t)sr)) return -1;
        type[n] = (int)t;
        serial[n] = (uint32_t)sr;
        n++;
        if (*e == '\0') return n;
        if (*e != ',') return -1;
        p = e + 1;
    }
}

int lcp_pick_check(const lcp_carry_t *c, const int *sel, int n, int *gen1, int *gen2)
{
    int k, j, g1 = 0, g2 = 0;
    if (gen1) *gen1 = 0;
    if (gen2) *gen2 = 0;
    if (!c || !c->have) return LCP_PICK_BAD;
    if (n <= 0) return LCP_PICK_EMPTY;
    if (n > LCP_MAX_PICKS) return LCP_PICK_MANY;
    for (k = 0; k < n; k++) {
        if (sel[k] < 0 || sel[k] >= c->ncand) return LCP_PICK_BAD;
        for (j = 0; j < k; j++) {
            if (sel[j] == sel[k]) return LCP_PICK_BAD;
        }
        if (c->cand[sel[k]].gen == 1) g1++;
        else g2++;
    }
    if (gen1) *gen1 = g1;
    if (gen2) *gen2 = g2;
    if (g1 > c->max_gen1) return LCP_PICK_GEN1;
    if (g2 > c->max_gen2) return LCP_PICK_GEN2;
    return LCP_PICK_OK;
}

int lcp_carry_open(const lcp_carry_t *c, long long now)
{
    return c && c->have && c->decided == LCP_DEC_NONE && now < c->deadline;
}

long long lcp_voucher_newest(const lcp_pilot_t *p)
{
    long long m = 0;
    int k;
    if (!p || p->state != LCP_ST_OK) return 0;
    for (k = 0; k < p->nvoucher; k++) {
        long long h = p->voucher[k].held_since > 0 ? p->voucher[k].held_since : 1;
        if (h > m) m = h;
    }
    return m;
}

/* ------------------------------------------------------------------ */
/* Beispieldaten (erfunden, Form wie campdata.view)                    */
/* ------------------------------------------------------------------ */
void lcp_fixture(int kind, long long now, char *out, size_t cap)
{
    /* Pilot jetzt bei RB (wie das Beispielprofil "Kestrel" von W827), Hangar auch bei HSD (frueher dort geflogen) */
    char carry[2048];
    const char *ch = kind == 2 ? "true" : "false", *ca = kind == 3 ? "true" : "false";
    if (kind <= 0) {
        strcpy_s(carry, sizeof carry, "null");
    } else {
        _snprintf_s(carry, sizeof carry, _TRUNCATE,
                    "{\"round\": 3, \"ranked\": true, \"winner_side\": true, \"deadline\": %lld, \"decided\": \"%s\", "
                    "\"max_gen1\": 3, \"max_gen2\": 1, \"candidates\": ["
                    "{\"type\": 27, \"serial\": 12, \"side\": \"rb\", \"gen\": 1, \"space\": 14, \"chosen\": %s}, "
                    "{\"type\": 26, \"serial\": 31, \"side\": \"rb\", \"gen\": 1, \"space\": 16, \"chosen\": %s}, "
                    "{\"type\": 31, \"serial\": 8, \"side\": \"rb\", \"gen\": 1, \"space\": 15, \"chosen\": %s}, "
                    "{\"type\": 27, \"serial\": 44, \"side\": \"rb\", \"gen\": 1, \"space\": 14, \"chosen\": false}, "
                    "{\"type\": 23, \"serial\": 3, \"side\": \"rb\", \"gen\": 2, \"space\": 45, \"chosen\": %s}, "
                    "{\"type\": 30, \"serial\": 5, \"side\": \"rb\", \"gen\": 2, \"space\": 30, \"chosen\": %s}, "
                    "{\"type\": 0, \"serial\": 9, \"side\": \"hsd\", \"gen\": 1, \"space\": 10, \"chosen\": false}, "
                    "{\"type\": 5, \"serial\": 21, \"side\": \"hsd\", \"gen\": 1, \"space\": 20, \"chosen\": false}, "
                    "{\"type\": 6, \"serial\": 2, \"side\": \"hsd\", \"gen\": 2, \"space\": 35, \"chosen\": false}], "
                    "\"prize\": {\"type\": 29, \"serial\": 1, \"side\": \"rb\"}, "
                    "\"supply\": [{\"reason\": \"carryover_sp\", \"amount\": 12400}, "
                    "{\"reason\": \"winner_side\", \"amount\": 5000}]}",
                    kind == 3 ? now - 7200 : now + 30 * 3600 + 1500,
                    kind == 2 ? "pilot" : kind == 3 ? "auto" : "", kind >= 2 ? "true" : "false", ch, ca, ch, ca);
    }
    _snprintf_s(out, cap, _TRUNCATE,
                "{\"ok\": true, \"state\": \"ok\", \"round\": %d, \"turn\": %d, \"turn_ends_at\": %lld, "
                "\"side\": \"rb\", "
                "\"claims\": [{\"side\": \"rb\", \"tier\": \"gen2_strong\", \"value\": 6.5, \"place\": 1, \"of\": 4}, "
                "{\"side\": \"hsd\", \"tier\": \"gen3\", \"value\": 4.25, \"place\": 2, \"of\": 7}], "
                "\"vouchers\": [{\"side\": \"rb\", \"tier\": \"gen2_strong\", \"source\": \"convoy\", "
                "\"held_since\": %lld, \"expires_at\": %lld}], "
                "\"hangars\": [{\"side\": \"rb\", \"used\": 134, \"capacity\": 600, \"count\": 6, \"vts\": ["
                "{\"type\": 27, \"serial\": 12, \"space\": 14}, {\"type\": 26, \"serial\": 31, \"space\": 16}, "
                "{\"type\": 31, \"serial\": 8, \"space\": 15}, {\"type\": 27, \"serial\": 44, \"space\": 14}, "
                "{\"type\": 23, \"serial\": 3, \"space\": 45}, {\"type\": 30, \"serial\": 5, \"space\": 30}]}, "
                "{\"side\": \"hsd\", \"used\": 65, \"capacity\": 600, \"count\": 3, \"vts\": ["
                "{\"type\": 0, \"serial\": 9, \"space\": 10}, {\"type\": 5, \"serial\": 21, \"space\": 20}, "
                "{\"type\": 6, \"serial\": 2, \"space\": 35}]}], "
                "\"carryover\": %s, "
                "\"purchases\": [{\"side\": \"rb\", \"class\": \"gen1\", \"state\": \"open\", \"from_turn\": 1, "
                "\"left\": -1}, "
                "{\"side\": \"rb\", \"class\": \"gen2_weak\", \"state\": \"%s\", \"from_turn\": 4, \"left\": 0}, "
                "{\"side\": \"rb\", \"class\": \"gen2_strong\", \"state\": \"%s\", \"from_turn\": 5, \"left\": 0}, "
                "{\"side\": \"hsd\", \"class\": \"gen3\", \"state\": \"locked\", \"from_turn\": 7, \"left\": 0}, "
                "{\"side\": \"hsd\", \"class\": \"gen1\", \"state\": \"open\", \"from_turn\": 1, \"left\": -1}], "
                "\"items\": %s}",
                kind <= 0 ? 3 : 4, kind <= 0 ? 5 : 1, now + 2 * 86400 + 5 * 3600 + 1200, now - 3 * 3600,
                now + 93 * 3600 + 600, carry, kind <= 0 ? "limit" : "locked", kind <= 0 ? "voucher" : "locked",
                kind == 0 ? "[{\"item\": 0, \"count\": 2}, {\"item\": 15, \"count\": 1}, {\"item\": 26, \"count\": 1}, "
                            "{\"item\": 3, \"count\": 4}, {\"item\": 21, \"count\": 1}]"
                          : "[]");
}
