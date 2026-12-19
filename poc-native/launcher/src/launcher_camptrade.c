/* launcher_camptrade.c - W850 KAMP-HANDEL: Handel der eigenen Seite (siehe launcher_camptrade.h). Rein, ohne Netz.
 * Gleiche Leseregeln wie steelnet tradedata.view: Kopf kaputt -> ganze Antwort ungueltig, kaputter Listeneintrag
 * faellt weg, Listen gedeckelt, state != ok -> keine Daten. ASCII. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_camptrade.h"
#include "launcher_jdoc.h"

static const char *const kSides[LCP_SIDES] = { "none", "hsd", "prf", "rb", "jar" };
static const char *const kStates[] = { "ok", "no_player", "suspended", "rules_off", "off", "unavailable" };
static const char *const kOStates[] = { "open", "accepted", "cancelled", "expired", "failed" };
static const char *const kReasons[] = { "", "vt_not_owned", "values_apart", "hangar_full" };
static const char *const kStatus[] = { "ok",           "no_player",       "suspended",      "rules_off",
                                       "no_turn",      "wrong_side",      "vt_not_owned",   "vt_busy",
                                       "value_unknown", "values_apart",   "hangar_full",    "too_many_offers",
                                       "already_offered", "no_offer",     "offer_expired",  "own_offer",
                                       "not_wanted",   "failed" };

/* Primitiv aus 1..4 Ziffern, Wert 0..hi */
static int prim_uint(const jdoc_t *d, int i, int hi, int *v)
{
    int k, x = 0;
    if (i < 0 || i >= d->n || d->t[i].type != JT_PRIM) return 0;
    if (d->t[i].end - d->t[i].start < 1 || d->t[i].end - d->t[i].start > 4) return 0;
    for (k = d->t[i].start; k < d->t[i].end; k++) {
        if (d->js[k] < '0' || d->js[k] > '9') return 0;
        x = x * 10 + (d->js[k] - '0');
    }
    *v = x;
    return x <= hi;
}

/* Gamertag-Syntax (steelnet gamertag.syntax): 1..15 Zeichen A-Z a-z 0-9 und einzelne Leerzeichen, Anfang Buchstabe,
 * kein Leerzeichen am Ende */
static int name_ok(const char *s)
{
    size_t n = strlen(s), k;
    if (n < 1 || n > 15) return 0;
    if (!((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z')) || s[n - 1] == ' ') return 0;
    for (k = 0; k < n; k++) {
        char c = s[k];
        int al = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (!al && c != ' ') return 0;
        if (c == ' ' && s[k + 1] == ' ') return 0;
    }
    return 1;
}

int ltr_handle_ok(const char *h)
{
    int k;
    if (!h) return 0;
    for (k = 0; k < LTR_HANDLE_LEN; k++) {
        char c = h[k];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return h[LTR_HANDLE_LEN] == '\0';
}

int ltr_status_known(const char *s)
{
    size_t k;
    for (k = 0; s && k < sizeof kStatus / sizeof kStatus[0]; k++) {
        if (strcmp(s, kStatus[k]) == 0) return 1;
    }
    return 0;
}

int ltr_values_close(int a, int b)
{
    int d = a > b ? a - b : b - a, m = a > b ? a : b;
    return a > 0 && b > 0 && 10 * d <= 3 * m;
}

static int type_ok(int t)
{
    return t >= 0 && t < LCP_VT_TYPES && t != 4;
}

/* ------------------------------------------------------------------ */
/* Eintraege                                                           */
/* ------------------------------------------------------------------ */
static int rd_vt(const jdoc_t *d, int o, ltr_vt_t *v)
{
    long long s;
    if (!jd_is_obj(d, o)) return 0;
    if (!jd_get_int(d, o, "type", 0, LCP_VT_TYPES - 1, -1, &v->type) || !jd_get_ll(d, o, "serial", 1, LCP_MAX_SERIAL, -1, &s) ||
        !jd_get_int(d, o, "space", 0, 1000, 0, &v->space))
        return 0;
    v->serial = (uint32_t)s;
    v->sortied = jd_get_true(d, o, "sortied");
    v->offered = jd_get_true(d, o, "offered");
    return 1;
}

static int rd_offer(const jdoc_t *d, int o, ltr_offer_t *x)
{
    int i;
    char name[64];
    memset(x, 0, sizeof *x);
    if (!jd_is_obj(d, o)) return 0;
    i = jd_get(d, o, "offer");
    if (i < 0 || d->t[i].type != JT_STR || d->t[i].end - d->t[i].start != LTR_HANDLE_LEN) return 0;
    memcpy(x->handle, d->js + d->t[i].start, LTR_HANDLE_LEN);
    x->handle[LTR_HANDLE_LEN] = '\0';
    if (!ltr_handle_ok(x->handle)) return 0;
    if (!jd_get_word(d, o, "side", kSides, LCP_SIDES, -1, &x->side) || x->side == LCP_NONE ||
        !jd_get_int(d, o, "give_type", 0, LCP_VT_TYPES - 1, -1, &x->give_type) ||
        !jd_get_int(d, o, "give_space", 0, 1000, 0, &x->give_space) ||
        !jd_get_int(d, o, "want_type", 0, LCP_VT_TYPES - 1, -1, &x->want_type) ||
        !jd_get_int(d, o, "want_space", 0, 1000, 0, &x->want_space) ||
        !jd_get_ll(d, o, "created_at", 0, LCP_MAX_TIME, 0, &x->created_at) ||
        !jd_get_ll(d, o, "expires_at", 0, LCP_MAX_TIME, 0, &x->expires_at) ||
        !jd_get_word(d, o, "state", kOStates, 5, -1, &x->state) || !jd_get_word(d, o, "reason", kReasons, 4, 0, &x->reason))
        return 0;
    x->own = jd_get_true(d, o, "own");
    if (!x->own) {
        i = jd_get(d, o, "from");
        name[0] = '\0';
        if (i >= 0 && d->t[i].type == JT_STR && d->t[i].end - d->t[i].start < (int)sizeof name)
            jd_str(d, i, name, sizeof name);
        strcpy_s(x->from, sizeof x->from, name_ok(name) ? name : "Pilot"); /* sonst Platzhalter */
    }
    return 1;
}

int ltr_parse(const char *js, size_t n, ltr_board_t *out)
{
    jdoc_t d;
    int ok = 0, i, cnt, k;
    memset(out, 0, sizeof *out);
    out->state = LCP_ST_UNAVAILABLE;
    if (!js || n == 0 || n > LTR_RESP_MAX || !jd_parse(&d, js, n)) return -1;
    if (d.n < 1 || d.t[0].type != JT_OBJ || !jd_only_ws(js, (size_t)d.t[0].end, n)) goto done;
    if (!jd_prim_is(&d, jd_get(&d, 0, "ok"), "true")) goto done;
    if (!jd_get_word(&d, 0, "state", kStates, 6, -1, &out->state)) goto done;
    if (out->state != LCP_ST_OK) {
        ok = 1;
        goto done;
    }
    if (!jd_get_int(&d, 0, "round", 0, LCP_MAX_ROUND, 0, &out->round) || !jd_get_int(&d, 0, "turn", 0, 8, 0, &out->turn) ||
        !jd_get_ll(&d, 0, "turn_ends_at", 0, LCP_MAX_TIME, 0, &out->turn_ends_at) ||
        !jd_get_word(&d, 0, "side", kSides, LCP_SIDES, LCP_NONE, &out->side) ||
        !jd_get_int(&d, 0, "used", 0, 100000, 0, &out->used) || !jd_get_int(&d, 0, "capacity", 0, 100000, 0, &out->capacity) ||
        !jd_get_int(&d, 0, "max_open", 0, LTR_MAX_OPEN, 0, &out->max_open))
        goto done;
    out->open = jd_get_true(&d, 0, "open");
    i = jd_get(&d, 0, "vts");
    cnt = jd_list_n(&d, i);
    for (k = 0; k < cnt && k < LTR_MAX_VTS; k++) {
        if (rd_vt(&d, jd_item(&d, i, k), &out->vt[out->nvt])) out->nvt++;
    }
    i = jd_get(&d, 0, "offers");
    cnt = jd_list_n(&d, i);
    for (k = 0; k < cnt && k < LTR_MAX_OFFERS; k++) {
        if (rd_offer(&d, jd_item(&d, i, k), &out->offer[out->noffer])) out->noffer++;
    }
    i = jd_get(&d, 0, "values"); /* [[Typ, Wert], ...] */
    cnt = jd_list_n(&d, i);
    for (k = 0; k < cnt && k < LCP_VT_TYPES; k++) {
        int e = jd_item(&d, i, k), t, v;
        if (jd_list_n(&d, e) != 2 || !prim_uint(&d, jd_item(&d, e, 0), LCP_VT_TYPES - 1, &t) ||
            !prim_uint(&d, jd_item(&d, e, 1), 1000, &v))
            continue;
        if (type_ok(t) && v >= 1 && out->value[t] == 0) out->value[t] = v;
    }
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
/* Ruempfe                                                             */
/* ------------------------------------------------------------------ */
int ltr_offer_body(int give_type, uint32_t give_serial, int want_type, char *out, size_t cap)
{
    if (!out || cap < 64) return 0;
    out[0] = '\0';
    if (!type_ok(give_type) || !type_ok(want_type) || give_serial < 1 || give_serial > LCP_MAX_SERIAL) return 0;
    _snprintf_s(out, cap, _TRUNCATE, ",\"give\":[%d,%u],\"want\":%d", give_type, give_serial, want_type);
    return 1;
}

int ltr_withdraw_body(const char *handle, char *out, size_t cap)
{
    if (!out || cap < 64) return 0;
    out[0] = '\0';
    if (!ltr_handle_ok(handle)) return 0;
    _snprintf_s(out, cap, _TRUNCATE, ",\"offer\":\"%s\"", handle);
    return 1;
}

int ltr_accept_body(const char *handle, uint32_t serial, char *out, size_t cap)
{
    if (!out || cap < 80) return 0;
    out[0] = '\0';
    if (!ltr_handle_ok(handle) || serial < 1 || serial > LCP_MAX_SERIAL) return 0;
    _snprintf_s(out, cap, _TRUNCATE, ",\"offer\":\"%s\",\"serial\":%u", handle, serial);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Hilfen fuer die Seite                                               */
/* ------------------------------------------------------------------ */
int ltr_wants(const ltr_board_t *b, int give_type, int *out, int cap)
{
    int t, n = 0, gv;
    if (!b || !type_ok(give_type)) return 0;
    gv = b->value[give_type];
    for (t = 0; t < LCP_VT_TYPES && n < cap; t++) {
        if (t != give_type && type_ok(t) && ltr_values_close(gv, b->value[t])) out[n++] = t;
    }
    return n;
}

int ltr_give_for(const ltr_board_t *b, int want_type, uint32_t *serial)
{
    int k;
    for (k = 0; b && k < b->nvt; k++) {
        const ltr_vt_t *v = &b->vt[k];
        if (v->type == want_type && !v->sortied && !v->offered) {
            if (serial) *serial = v->serial;
            return 1;
        }
    }
    return 0;
}

int ltr_own_open(const ltr_board_t *b)
{
    int k, n = 0;
    for (k = 0; b && k < b->noffer; k++) n += b->offer[k].own && b->offer[k].state == LTR_OS_OPEN;
    return n;
}

int ltr_can_accept(const ltr_board_t *b, const ltr_offer_t *o)
{
    int give = o ? o->want_space : 0, take = o ? o->give_space : 0;
    if (!b || !o || !b->open || o->own || o->state != LTR_OS_OPEN || o->side != b->side) return 0;
    if (!ltr_give_for(b, o->want_type, NULL)) return 0;
    return b->capacity <= 0 || b->used - give + take <= b->capacity;
}

/* Beispielantworten fuer Selbsttest/Bilder (wie steelnet tests/test_w850_trade.py raw_board durch tradedata.view):
 * 0 = laufender Turn mit fremden und eigenen Angeboten, 1 = Turn vorbei (Handel zu), 2 = no_player, 3 = keine Seite */
void ltr_fixture(int kind, long long now, char *out, size_t cap)
{
    if (kind == 2) {
        _snprintf_s(out, cap, _TRUNCATE, "{\"ok\":true,\"state\":\"no_player\",\"round\":0,\"turn\":0,\"turn_ends_at\":0,"
                                         "\"open\":false,\"side\":\"none\",\"used\":0,\"capacity\":0,\"max_open\":0,"
                                         "\"vts\":[],\"offers\":[],\"values\":[]}");
        return;
    }
    _snprintf_s(
        out, cap, _TRUNCATE,
        "{\"ok\":true,\"state\":\"ok\",\"round\":3,\"turn\":5,\"turn_ends_at\":%lld,\"open\":%s,\"side\":\"%s\","
        "\"used\":145,\"capacity\":600,\"max_open\":5,"
        "\"vts\":[{\"type\":15,\"serial\":4711,\"space\":85,\"sortied\":false,\"offered\":false},"
        "{\"type\":11,\"serial\":812,\"space\":60,\"sortied\":false,\"offered\":true},"
        "{\"type\":0,\"serial\":12,\"space\":15,\"sortied\":true,\"offered\":false}],"
        "\"offers\":["
        "{\"offer\":\"0123456789abcdef0123456789abcdef\",\"side\":\"hsd\",\"give_type\":12,\"give_space\":60,"
        "\"want_type\":15,\"want_space\":85,\"from\":\"Alpha Wolf\",\"own\":false,\"created_at\":%lld,"
        "\"expires_at\":%lld,\"state\":\"open\",\"reason\":\"\"},"
        "{\"offer\":\"1123456789abcdef0123456789abcdef\",\"side\":\"hsd\",\"give_type\":21,\"give_space\":60,"
        "\"want_type\":19,\"want_space\":85,\"from\":\"Pilot\",\"own\":false,\"created_at\":%lld,"
        "\"expires_at\":%lld,\"state\":\"open\",\"reason\":\"\"},"
        "{\"offer\":\"2123456789abcdef0123456789abcdef\",\"side\":\"hsd\",\"give_type\":1,\"give_space\":15,"
        "\"want_type\":0,\"want_space\":15,\"from\":\"Night Owl\",\"own\":false,\"created_at\":%lld,"
        "\"expires_at\":%lld,\"state\":\"open\",\"reason\":\"\"},"
        "{\"offer\":\"fedcba9876543210fedcba9876543210\",\"side\":\"hsd\",\"give_type\":11,\"give_space\":60,"
        "\"want_type\":25,\"want_space\":60,\"from\":\"\",\"own\":true,\"created_at\":%lld,\"expires_at\":%lld,"
        "\"state\":\"open\",\"reason\":\"\"},"
        "{\"offer\":\"eedcba9876543210fedcba9876543210\",\"side\":\"hsd\",\"give_type\":0,\"give_space\":15,"
        "\"want_type\":1,\"want_space\":15,\"from\":\"\",\"own\":true,\"created_at\":%lld,\"expires_at\":%lld,"
        "\"state\":\"failed\",\"reason\":\"hangar_full\"}],"
        "\"values\":[[0,15],[1,15],[11,60],[12,60],[15,85],[19,85],[21,60],[25,60]]}",
        now + 3 * 86400LL, kind == 1 ? "false" : "true", kind == 3 ? "none" : "hsd", now - 7200, now + 6 * 86400LL,
        now - 3600, now + 20 * 3600LL, now - 600, now + 6 * 86400LL + 3000, now - 86400, now + 5 * 86400LL,
        now - 2 * 86400LL, now + 4 * 86400LL);
}
