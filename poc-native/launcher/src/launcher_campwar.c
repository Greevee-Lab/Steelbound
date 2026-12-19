/* launcher_campwar.c - W827 KAMP-K40/K42: Datenschicht des Kampagnen-Tabs (siehe launcher_campwar.h).
 * Einzige Stelle, die das Exportformat kennt: war/index.json und war/<n>/war.json (Schema 2, sbcampaign
 * docs/SCHEMA2.md, Pruefungen wie steelcore-web assets/war-model.js toIndex()/toView()), Hauptdatei und
 * Pilotenprofil (Schema 1). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_campwar.h"
#include "launcher_jdoc.h"
#include "launcher_update.h" /* lupd_version (Kennung im User-Agent) */

volatile long g_lcw_requests;

const char *lcw_err_code(int e)
{
    static const char *const k[LCW_E_N] = { "ok", "net", "none", "big", "bad", "empty", "http" };
    return e >= 0 && e < LCW_E_N ? k[e] : "?";
}

const char *lcw_side_short(int side)
{
    return side == LCW_HSD ? "HSD" : side == LCW_PRF ? "PRF" : side == LCW_RB ? "RB" : "";
}

/* ------------------------------------------------------------------ */
/* Lesehilfen                                                          */
/* ------------------------------------------------------------------ */
static int is_null(const jdoc_t *d, int i)
{
    return i >= 0 && i < d->n && d->t[i].type == JT_PRIM && d->t[i].end - d->t[i].start == 4 &&
           memcmp(d->js + d->t[i].start, "null", 4) == 0;
}

static int is_false(const jdoc_t *d, int i)
{
    return i >= 0 && i < d->n && d->t[i].type == JT_PRIM && d->t[i].end - d->t[i].start == 5 &&
           memcmp(d->js + d->t[i].start, "false", 5) == 0;
}

static int is_digit(char c)
{
    return c >= '0' && c <= '9';
}

/* W903 R1: Zahlwert nach der JSON-Grammatik (RFC 8259: -?(0|[1-9][0-9]*)(.[0-9]+)?([eE][+-]?[0-9]+)?), hoechstens
 * 39 Zeichen und endlich. "-nan", "nan", "inf", "-inf", "1e999" (Ueberlauf), "0x10", "1.", "+1" sind keine Zahlen
 * (vorher: strtod nahm "-nan"/"-inf" an, NaN rutschte durch jede Bereichspruefung). 1 = Zahl (*v, darf NULL sein). */
static int num_tok(const jdoc_t *d, int i, double *v)
{
    char b[40];
    const char *p = b;
    int len;
    double x;
    if (i < 0 || i >= d->n || d->t[i].type != JT_PRIM) {
        return 0;
    }
    len = d->t[i].end - d->t[i].start;
    if (len < 1 || len >= (int)sizeof b) {
        return 0;
    }
    memcpy(b, d->js + d->t[i].start, (size_t)len);
    b[len] = '\0';
    if (*p == '-') p++;
    if (*p == '0') {
        p++;
    } else if (*p >= '1' && *p <= '9') {
        while (is_digit(*p)) p++;
    } else {
        return 0;
    }
    if (*p == '.') {
        p++;
        if (!is_digit(*p)) return 0;
        while (is_digit(*p)) p++;
    }
    if (*p == 'e' || *p == 'E') {
        p++;
        if (*p == '+' || *p == '-') p++;
        if (!is_digit(*p)) return 0;
        while (is_digit(*p)) p++;
    }
    if (*p) {
        return 0;
    }
    x = strtod(b, NULL);
    if (!isfinite(x)) {
        return 0;
    }
    if (v) *v = x;
    return 1;
}

static int is_num(const jdoc_t *d, int i)
{
    return num_tok(d, i, NULL);
}

/* Zahl (ganzzahlig gerundet) in [lo, hi]; fehlt/kein Zahlwert -> dflt */
static int num_in(const jdoc_t *d, int i, int lo, int hi, int dflt)
{
    double v;
    if (!num_tok(d, i, &v)) {
        return dflt;
    }
    v = v < 0 ? v - 0.5 : v + 0.5;
    if (v < (double)lo) return lo;
    if (v > (double)hi) return hi;
    return (int)v;
}

/* W903 R1: Pflichtgrenze statt Kappen: ganze Zahl in [lo, hi]. 1 = gueltig (*out), 0 = fehlt bzw. null (*out = dflt),
 * -1 = vorhanden, aber keine ganze Zahl in [lo, hi] (Aufrufer: Datei kaputt) */
static int int_strict(const jdoc_t *d, int i, int lo, int hi, int dflt, int *out)
{
    double v;
    *out = dflt;
    if (i < 0 || is_null(d, i)) {
        return 0;
    }
    if (!num_tok(d, i, &v) || v < (double)lo || v > (double)hi || v != floor(v)) {
        return -1;
    }
    *out = (int)v;
    return 1;
}

/* W903 R1: jedes Primitiv des Dokuments ist null, true, false oder eine endliche JSON-Zahl (wie JSON.parse der
 * Webseite; NaN/Infinity/"-nan"/"1e999" und Bruchstuecke wie "tru" machen die Datei kaputt). Linear. */
static int prims_ok(const jdoc_t *d)
{
    int k;
    for (k = 0; k < d->n; k++) {
        const jt_t *t = &d->t[k];
        int len = t->end - t->start;
        const char *s = d->js + t->start;
        if (t->type != JT_PRIM) continue;
        if ((len == 4 && (memcmp(s, "null", 4) == 0 || memcmp(s, "true", 4) == 0)) ||
            (len == 5 && memcmp(s, "false", 5) == 0)) {
            continue;
        }
        if (!num_tok(d, k, NULL)) return 0;
    }
    return 1;
}

static int side_of(const jdoc_t *d, int i)
{
    if (jd_is(d, i, "hsd")) return LCW_HSD;
    if (jd_is(d, i, "prf")) return LCW_PRF;
    if (jd_is(d, i, "rb")) return LCW_RB;
    return -1;
}

/* Besitzer: Seite oder neutral (null); -1 = ungueltig */
static int owner_of(const jdoc_t *d, int i)
{
    if (is_null(d, i)) {
        return LCW_NEU;
    }
    return side_of(d, i);
}

static int is_type(const jdoc_t *d, int i, int type)
{
    return i >= 0 && i < d->n && d->t[i].type == type;
}

static int arr_n(const jdoc_t *d, int i)
{
    return is_type(d, i, JT_ARR) ? d->t[i].size : -1;
}

/* Kampagnen-Id bzw. Slug: [a-z0-9-], Laenge 1..maxn */
static int slug_ok(const char *s, size_t maxn)
{
    size_t n = s ? strlen(s) : 0, k;
    if (n < 1 || n > maxn) {
        return 0;
    }
    for (k = 0; k < n; k++) {
        char c = s[k];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
            return 0;
        }
    }
    return 1;
}

/* Dokument lesen: Wurzel = Objekt, danach nur Leerraum, Schema und Kampagne passen. */
static int open_doc(jdoc_t *d, const char *js, size_t n, int schema, const char *campaign)
{
    int c;
    char id[LCW_ID_CAP + 8];
    if (!js || jd_only_ws(js, 0, n)) {
        return LCW_E_EMPTY;
    }
    if (n > LCW_MAX_BYTES) {
        return LCW_E_BIG;
    }
    if (!jd_parse(d, js, n)) {
        return LCW_E_BAD;
    }
    if (d->t[0].type != JT_OBJ || !jd_only_ws(js, (size_t)d->t[0].end, n) || !prims_ok(d) ||
        num_in(d, jd_get(d, 0, "schema"), -1, 1000, -1) != schema) {
        jd_free(d);
        return LCW_E_BAD;
    }
    c = jd_get(d, 0, "campaign");
    jd_str(d, jd_get(d, c, "id"), id, sizeof id);
    if (!is_type(d, c, JT_OBJ) || !campaign || strcmp(id, campaign) != 0) {
        jd_free(d);
        return LCW_E_BAD;
    }
    return LCW_OK;
}

/* ------------------------------------------------------------------ */
/* war/index.json und war/<n>/war.json (Schema 2, offener Krieg)       */
/* ------------------------------------------------------------------ */
void lcw_roman(int n, char *out, size_t cap)
{
    static const int kV[13] = { 1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1 };
    static const char *const kS[13] = { "M", "CM", "D", "CD", "C", "XC", "L", "XL", "X", "IX", "V", "IV", "I" };
    size_t o = 0;
    int k;
    if (!cap) return;
    out[0] = '\0';
    for (k = 0; k < 13 && n > 0; k++) {
        while (n >= kV[k] && o + strlen(kS[k]) < cap) {
            strcpy_s(out + o, cap - o, kS[k]);
            o += strlen(kS[k]);
            n -= kV[k];
        }
    }
}

/* Kopf eines Schema-2-Dokuments: Wurzel Objekt, schema 2, kind, Kampagne */
static int open_doc2(jdoc_t *d, const char *js, size_t n, const char *kind, const char *campaign)
{
    int rc = open_doc(d, js, n, 2, campaign);
    if (rc != LCW_OK) {
        return rc;
    }
    if (!jd_is(d, jd_get(d, 0, "kind"), kind)) {
        jd_free(d);
        return LCW_E_BAD;
    }
    return LCW_OK;
}

/* W903: Felder der Reihe nach durchlaufen (jd_item je Index waere bei langen Listen quadratisch) */
static int arr_first(const jdoc_t *d, int a)
{
    return is_type(d, a, JT_ARR) && d->t[a].size > 0 ? a + 1 : -1;
}

static int arr_next(const jdoc_t *d, int e)
{
    return jd_skip(d, e);
}

int lcw_parse_index_ex(const char *js, size_t n, const char *campaign, lcw_index_t *out)
{
    jdoc_t d;
    int rc, wars, nw, k, cur, found = 0, e;
    int seen_local[500], nseen = 0; /* Kriegsnummern (hoechstens 500 Eintraege) */
    memset(out, 0, sizeof *out);
    rc = open_doc2(&d, js, n, "war_index", campaign);
    if (rc != LCW_OK) {
        return rc;
    }
    wars = jd_get(&d, 0, "wars");
    nw = arr_n(&d, wars);
    cur = num_in(&d, jd_get(&d, 0, "current"), 0, 9999, 0);
    rc = LCW_E_BAD;
    if (nw < 1 || nw > 500 || cur < 1) goto out;
    for (k = 0, e = arr_first(&d, wars); k < nw; k++, e = arr_next(&d, e)) {
        /* wie toIndex: Pfad "<n>/war.json", Nummer eindeutig, current gelistet */
        int j, wn = num_in(&d, jd_get(&d, e, "war"), 1, 9999, 1);
        char path[32], want[32];
        if (!is_type(&d, e, JT_OBJ)) goto out;
        jd_str(&d, jd_get(&d, e, "path"), path, sizeof path);
        _snprintf_s(want, sizeof want, _TRUNCATE, "%d/war.json", wn);
        if (strcmp(path, want) != 0) goto out;
        for (j = 0; j < nseen; j++) {
            if (seen_local[j] == wn) goto out;
        }
        seen_local[nseen++] = wn;
        found |= wn == cur;
        /* W903: zuletzt beendeter Krieg vor dem laufenden (Sieger fuer "War I won by HSD" zu Beginn von War II) */
        if (wn < cur && wn > out->prev_war && jd_is(&d, jd_get(&d, e, "status"), "ended")) {
            int win = side_of(&d, jd_get(&d, e, "winner"));
            if (win > 0) {
                out->prev_war = wn;
                out->prev_winner = win;
                out->prev_weeks = num_in(&d, jd_get(&d, e, "weeks"), 0, LCW_MAX_WEEKS, 0);
            }
        }
    }
    if (!found) goto out;
    out->current = cur;
    rc = LCW_OK;
out:
    jd_free(&d);
    if (rc != LCW_OK) memset(out, 0, sizeof *out);
    return rc;
}

int lcw_parse_index(const char *js, size_t n, const char *campaign, int *current)
{
    lcw_index_t ix;
    int rc = lcw_parse_index_ex(js, n, campaign, &ix);
    *current = ix.current;
    return rc;
}

static int region_index(const lcw_war_t *w, const char *id)
{
    int k;
    for (k = 0; k < w->nreg; k++) {
        if (strcmp(w->reg[k].id, id) == 0) {
            return k;
        }
    }
    return -1;
}

static int region_index_tok(const jdoc_t *d, int i, const lcw_war_t *w)
{
    char id[64];
    if (!is_type(d, i, JT_STR)) {
        return -1;
    }
    jd_str(d, i, id, sizeof id);
    return region_index(w, id);
}

/* change: null -> 0 (kein Wechsel), gueltig -> 1, sonst -1 (wie changeOf: Region bekannt, to Seite, from Besitzer
 * mit null = neutral) */
static int change_of(const jdoc_t *d, int c, const lcw_war_t *w, lcw_turn_t *t)
{
    int ri, to, from;
    t->change_reg = -1;
    t->change_from = t->change_to = t->change_hq = 0;
    if (c < 0 || is_null(d, c)) {
        return 0;
    }
    if (!is_type(d, c, JT_OBJ)) return -1;
    ri = region_index_tok(d, jd_get(d, c, "region"), w);
    to = side_of(d, jd_get(d, c, "to"));
    from = jd_get(d, c, "from") >= 0 ? owner_of(d, jd_get(d, c, "from")) : -1;
    if (ri < 0 || to <= 0 || from < 0) return -1;
    t->change_reg = ri;
    t->change_to = to;
    t->change_from = from;
    t->change_hq = jd_bool(d, jd_get(d, c, "hq"));
    return 1;
}

/* placement: 0..3 verschiedene Seiten */
static int placement_of(const jdoc_t *d, int p, lcw_turn_t *t)
{
    int k, np = arr_n(d, p);
    t->nplace = 0;
    if (p < 0 || is_null(d, p)) return 0;
    if (np < 0 || np > 3) return -1;
    for (k = 0; k < np; k++) {
        int f = side_of(d, jd_item(d, p, k)), j;
        if (f <= 0) return -1;
        for (j = 0; j < k; j++) {
            if (t->placement[j] == f) return -1;
        }
        t->placement[k] = f;
    }
    t->nplace = np;
    return 0;
}

/* trio [hsd, prf, rb] in out[1..3]; genau 3 Eintraege. W903 R1: jeder Eintrag eine ganze Zahl 0..hi (vorher
 * gekappt, fehlend/kein Zahlwert = 0) */
static int trio_of(const jdoc_t *d, int a, int hi, int *out)
{
    int k, e;
    if (arr_n(d, a) != 3) return -1;
    for (k = 0, e = arr_first(d, a); k < 3; k++, e = arr_next(d, e)) {
        if (int_strict(d, e, 0, hi, 0, &out[k + 1]) <= 0) return -1;
    }
    return 0;
}

/* won/possible/placement/change eines Turns (Chronik bzw. live) */
static int turn_of(const jdoc_t *d, int e, const lcw_war_t *w, lcw_turn_t *t)
{
    int f;
    if (!is_type(d, e, JT_OBJ) || placement_of(d, jd_get(d, e, "placement"), t) < 0 ||
        trio_of(d, jd_get(d, e, "won"), 3, t->won) < 0 || trio_of(d, jd_get(d, e, "possible"), 3, t->possible) < 0 ||
        change_of(d, jd_get(d, e, "change"), w, t) < 0) {
        return -1;
    }
    for (f = LCW_HSD; f <= LCW_RB; f++) {
        if (t->won[f] > t->possible[f]) return -1;
    }
    t->round = num_in(d, jd_get(d, e, "round"), 1, 999, 1);
    t->turn = num_in(d, jd_get(d, e, "turn"), 1, 8, 1);
    return 0;
}

/* W881: Operationsname (optional, Vorschlag KRIEG_UND_KAMPAGNE §3.5): Codewort wie "Cobalt" bzw. "Cobalt II",
 * 1..24 Zeichen, Buchstabe vorn, sonst nur Buchstaben, Ziffern, Leerzeichen, Bindestrich. Alles andere = leer
 * (die Oberflaeche zeigt dann nur die Round-Nummer). */
static void op_of(const jdoc_t *d, int i, char *out)
{
    char b[64];
    size_t n, k;
    out[0] = 0;
    if (!is_type(d, i, JT_STR)) return;
    jd_str(d, i, b, sizeof b);
    n = strlen(b);
    if (n < 1 || n > LCW_OP_CAP - 1 || !((b[0] >= 'A' && b[0] <= 'Z') || (b[0] >= 'a' && b[0] <= 'z'))) return;
    for (k = 0; k < n; k++) {
        char c = b[k];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '-')) {
            return;
        }
    }
    strcpy_s(out, LCW_OP_CAP, b);
}

/* Ereignis einer Woche: Regionenmodell wie EVENTS, Feldermodell (W880) wie EVENTS_F der Webseite; -1 = unbekannt */
static int event_of(const jdoc_t *d, int i, int fields_model)
{
    static const struct {
        const char *s;
        int ev, models; /* 1 = Regionenmodell, 2 = Feldermodell */
    } kEv[8] = {
        { "region_taken", LCW_EV_TAKEN, 3 }, { "neutral_taken", LCW_EV_NEUTRAL, 3 }, { "hq_fallen", LCW_EV_HQ, 3 },
        { "war_won", LCW_EV_WON, 1 },        { "no_change", LCW_EV_NOCHANGE, 3 },    { "fields_taken", LCW_EV_FIELDS, 2 },
        { "war_decided", LCW_EV_DECIDED, 2 }, { "frozen", LCW_EV_FROZEN, 2 },
    };
    int k;
    for (k = 0; k < 8; k++) {
        if ((kEv[k].models & (fields_model ? 2 : 1)) && jd_is(d, i, kEv[k].s)) return kEv[k].ev;
    }
    return -1;
}

/* W903 R1: eine UTF-8-Folge an s (NUL-terminiert) nach Unicode Tabelle 3-7: keine ueberlangen Formen (C0/C1,
 * E0 80..9F, F0 80..8F), keine Surrogate (ED A0..BF), hoechstens U+10FFFF (F4 90.., F5..FF), keine einzelnen bzw.
 * angeschnittenen Folgebytes. Rueckgabe Laenge 1..4 (*cp = Codepunkt) bzw. 0 = ungueltig */
static size_t utf8_seq(const unsigned char *s, unsigned *cp)
{
    unsigned c = s[0], lo = 0x80, hi = 0xBF, v;
    size_t len, j;
    if (c < 0x80) {
        *cp = c;
        return 1;
    }
    if (c >= 0xC2 && c <= 0xDF) {
        len = 2;
        v = c & 0x1F;
    } else if (c >= 0xE0 && c <= 0xEF) {
        len = 3;
        v = c & 0x0F;
        if (c == 0xE0) lo = 0xA0;
        if (c == 0xED) hi = 0x9F;
    } else if (c >= 0xF0 && c <= 0xF4) {
        len = 4;
        v = c & 0x07;
        if (c == 0xF0) lo = 0x90;
        if (c == 0xF4) hi = 0x8F;
    } else {
        return 0;
    }
    for (j = 1; j < len; j++) { /* liest nie hinter das NUL: 0 liegt ausserhalb jedes Bereichs */
        unsigned b = s[j];
        if (b < (j == 1 ? lo : 0x80u) || b > (j == 1 ? hi : 0xBFu)) return 0;
        v = (v << 6) | (b & 0x3F);
    }
    *cp = v;
    return len;
}

/* W903: Anzeigename aus Netzdaten (Zonen-/Regions-/VT-Name): gueltiges UTF-8 bis cap-1 Bytes ohne angeschnittene
 * Folge. Ungueltige Bytes (utf8_seq) fallen weg; Steuerzeichen C0/DEL/C1 und Zeilen-/Absatztrenner (U+2028/U+2029)
 * werden Leerzeichen; Richtungszeichen fallen weg (U+061C, U+200E/U+200F, U+202A..U+202E, U+2066..U+2069). Leer bzw.
 * nur Leerraum -> dflt (W903 R1: vollstaendiger UTF-8-Pruefer, Marken und C1 dazu) */
static void name_of(const jdoc_t *d, int i, char *out, size_t cap, const char *dflt)
{
    char b[256];
    size_t k = 0, o = 0, vis = 0;
    b[0] = '\0';
    if (is_type(d, i, JT_STR)) jd_str(d, i, b, sizeof b);
    while (b[k]) {
        unsigned cp = 0;
        size_t len = utf8_seq((const unsigned char *)b + k, &cp);
        if (!len) { /* ungueltiges bzw. angeschnittenes Byte */
            k++;
            continue;
        }
        if (cp == 0x061C || cp == 0x200E || cp == 0x200F || (cp >= 0x202A && cp <= 0x202E) ||
            (cp >= 0x2066 && cp <= 0x2069)) {
            k += len;
            continue;
        }
        if (cp < 0x20 || (cp >= 0x7F && cp <= 0x9F) || cp == 0x2028 || cp == 0x2029) {
            if (o + 1 >= cap) break;
            out[o++] = ' ';
            k += len;
            continue;
        }
        if (o + len >= cap) break;
        memcpy(out + o, b + k, len);
        o += len;
        k += len;
        vis += cp != 0x20;
    }
    out[o] = '\0';
    if (!vis) strcpy_s(out, cap, dflt);
}

/* W903: Besitzer einer Zone nach einem Feldwechsel: meiste Felder, bei Gleichstand bleibt der alte (wie lead()) */
static int lead_of(const int f[4], int old)
{
    static const int kOrd[4] = { LCW_HSD, LCW_PRF, LCW_RB, LCW_NEU };
    int best = old, bv = f[old], k;
    for (k = 0; k < 4; k++) {
        if (f[kOrd[k]] > bv) {
            best = kOrd[k];
            bv = f[kOrd[k]];
        }
    }
    return best;
}

/* W903: Felder einer Zone {"hsd":n,"prf":n,"rb":n,"neutral":n}, je 0..fpz, Summe = fpz; 0 = gueltig */
static int zone_fields_of(const jdoc_t *d, int o, int fpz, int out[4])
{
    static const char *const kKey[4] = { "neutral", "hsd", "prf", "rb" };
    int k, sum = 0;
    if (!is_type(d, o, JT_OBJ)) return -1;
    for (k = 0; k < 4; k++) {
        int v = jd_get(d, o, kKey[k]);
        if (v >= 0 && is_null(d, v)) return -1;               /* fehlt = 0, null = kaputt */
        if (int_strict(d, v, 0, fpz, 0, &out[k]) < 0) return -1; /* W903 R1: nur ganze Zahlen 0..fpz */
        sum += out[k];
    }
    return sum == fpz ? 0 : -1;
}

/* W903: ein Feldwechsel, verbose {"zone","from","to","hq","owner_change"} (live, last_week); 0 = gueltig */
static int take_verbose(const jdoc_t *d, int e, const lcw_war_t *w, lcw_take_t *t)
{
    int f, oc;
    if (!is_type(d, e, JT_OBJ)) return -1;
    t->zone = region_index_tok(d, jd_get(d, e, "zone"), w);
    f = jd_get(d, e, "from");
    t->from = f >= 0 ? owner_of(d, f) : -1;
    t->to = side_of(d, jd_get(d, e, "to"));
    t->hq = jd_bool(d, jd_get(d, e, "hq"));
    oc = jd_get(d, e, "owner_change");
    if (oc >= 0 && !is_null(d, oc) && !is_type(d, oc, JT_OBJ)) return -1;
    t->owner_change = is_type(d, oc, JT_OBJ);
    return t->zone < 0 || t->from < 0 || t->to <= 0 || t->from == t->to ? -1 : 0;
}

/* W903: Befehle einer Operation (operation.orders[]); unbekannte Befehlsarten werden uebergangen (spaetere
 * Erweiterung), unbekannte Seite/Zone = kaputt. 0 = gueltig */
static int orders_of(const jdoc_t *d, int a, lcw_war_t *w)
{
    int n = arr_n(d, a), k, e;
    w->norder = 0;
    if (a < 0 || is_null(d, a)) return 0;
    if (n < 0 || n > 2 * LCW_MAX_ORDERS) return -1;
    for (k = 0, e = arr_first(d, a); k < n; k++, e = arr_next(d, e)) {
        lcw_order_t o;
        int z;
        if (!is_type(d, e, JT_OBJ)) return -1;
        memset(&o, 0, sizeof o);
        o.side = side_of(d, jd_get(d, e, "side"));
        if (o.side <= 0) return -1;
        o.kind = jd_is(d, jd_get(d, e, "kind"), "attack") ? LCW_ORD_ATTACK
                 : jd_is(d, jd_get(d, e, "kind"), "consolidate") ? LCW_ORD_CONSOL : 0;
        if (!o.kind) continue;
        z = jd_get(d, e, "zone");
        o.zone = z >= 0 && !is_null(d, z) ? region_index_tok(d, z, w) : -1;
        if (o.kind == LCW_ORD_ATTACK && o.zone < 0) return -1;
        if (o.kind == LCW_ORD_CONSOL) o.zone = -1;
        o.from_turn = num_in(d, jd_get(d, e, "from_turn"), 1, 8, 1);
        o.until_turn = num_in(d, jd_get(d, e, "until_turn"), o.from_turn, 8, 8);
        if (w->norder < LCW_MAX_ORDERS) w->order[w->norder++] = o;
    }
    return 0;
}

int lcw_parse_war(const char *js, size_t n, const char *campaign, lcw_war_t *w)
{
    jdoc_t d;
    int rc, wo, map, regs, nr, own, chr, nch, sides, live, tot, k, j, f, board, omitted, ce, fa, g;
    int start[LCW_MAX_REG], cur[LCW_MAX_REG];
    int fld[LCW_MAX_REG][4]; /* W903: Felder je Zone und Besitzer (Nachrechnen der Chronik) */
    int nb[LCW_MAX_REG][LCW_MAX_NB + 1]; /* Nachbarn (Index), [0] = Anzahl */
    char b[64];
    memset(w, 0, sizeof *w);
    w->last.change_reg = w->live.change_reg = -1;
    w->battles = w->pilots = -1;
    rc = open_doc2(&d, js, n, "war", campaign);
    if (rc != LCW_OK) {
        return rc;
    }
    rc = LCW_E_BAD;
    strcpy_s(w->campaign, sizeof w->campaign, campaign);
    wo = jd_get(&d, 0, "war");
    map = jd_get(&d, 0, "map");
    regs = jd_get(&d, map, "regions");
    nr = arr_n(&d, regs);
    if (!is_type(&d, wo, JT_OBJ) || !is_type(&d, map, JT_OBJ) || nr < 3 || nr > LCW_MAX_REG) goto out;
    w->number = num_in(&d, jd_get(&d, wo, "number"), 1, 9999, 1);
    w->ended = jd_is(&d, jd_get(&d, wo, "status"), "ended");
    w->winner = side_of(&d, jd_get(&d, wo, "winner"));
    if (w->winner < 0) w->winner = 0;
    /* Regionen: Id [a-z0-9-]{1,40} eindeutig, Startbesitzer gueltig, Nachbarn bekannt und beidseitig */
    for (k = 0, g = arr_first(&d, regs); k < nr; k++, g = arr_next(&d, g)) {
        int hq;
        lcw_region_t *r = &w->reg[k];
        if (!is_type(&d, g, JT_OBJ)) goto out;
        jd_str(&d, jd_get(&d, g, "id"), b, sizeof b);
        if (!slug_ok(b, 40) || region_index(w, b) >= 0) goto out;
        strcpy_s(r->id, sizeof r->id, b);
        /* W903 R1: Regionsname wie der Zonenname durch name_of (gueltiges UTF-8, ohne Steuer-/Richtungszeichen) */
        name_of(&d, jd_get(&d, g, "name"), r->name, sizeof r->name, r->id);
        start[k] = jd_get(&d, g, "start") >= 0 ? owner_of(&d, jd_get(&d, g, "start")) : -1;
        if (start[k] < 0) goto out;
        hq = side_of(&d, jd_get(&d, g, "hq"));
        r->hq = hq > 0 ? hq : 0;
        w->nreg = k + 1;
    }
    /* W903 R1: Nachbarn der Reihe nach (jd_item je Index war quadratisch), hoechstens LCW_MAX_NB Eintraege je Region
     * (das Hex-Brett hat 6; mehr = kaputt statt still abgeschnitten) */
    for (k = 0, g = arr_first(&d, regs); k < nr; k++, g = arr_next(&d, g)) {
        int a = jd_get(&d, g, "neighbours"), na = arr_n(&d, a), m = 0, x;
        if (na > LCW_MAX_NB) goto out;
        for (j = 0, x = arr_first(&d, a); j < na; j++, x = arr_next(&d, x)) {
            int ri;
            if (!is_type(&d, x, JT_STR)) continue; /* wie arr(...).filter(string) */
            ri = region_index_tok(&d, x, w);
            if (ri < 0 || ri == k) goto out;
            nb[k][1 + m++] = ri;
        }
        nb[k][0] = m;
    }
    for (k = 0; k < nr; k++) {
        for (j = 1; j <= nb[k][0]; j++) {
            int o = nb[k][j], back = 0, i;
            for (i = 1; i <= nb[o][0]; i++) back |= nb[o][i] == k;
            if (!back) goto out;
        }
    }
    /* W903: Lagebrett (W880): Felder je Zone und Zonennamen aus board.zones[] (Id = Region-Id); ohne Brett bzw. im
     * Regionenmodell bleiben die Regionsnamen, eine Region = ein Platz (fpz 1) */
    w->fields_model = jd_is(&d, jd_get(&d, wo, "model"), "fields");
    w->fpz = 1;
    board = jd_get(&d, 0, "board");
    if (w->fields_model) {
        int zs = jd_get(&d, board, "zones"), nz = arr_n(&d, zs), e;
        if (board >= 0 && !is_null(&d, board) && !is_type(&d, board, JT_OBJ)) goto out;
        /* W903 R1: fehlt = 3 (SCHEMA2), sonst ganze Zahl 1..LCW_FPZ_MAX - 0, negativ, zu gross, Bruch = kaputt
         * (vorher auf 1 geklemmt) */
        if (int_strict(&d, jd_get(&d, board, "fields_per_zone"), 1, LCW_FPZ_MAX, 3, &w->fpz) < 0) goto out;
        if (zs >= 0 && (nz < 0 || nz > 2 * LCW_MAX_REG)) goto out;
        for (k = 0, e = arr_first(&d, zs); k < nz; k++, e = arr_next(&d, e)) {
            int ri = is_type(&d, e, JT_OBJ) ? region_index_tok(&d, jd_get(&d, e, "id"), w) : -1;
            if (ri < 0) continue; /* fremde Zone: nur Anzeige, wird uebergangen */
            name_of(&d, jd_get(&d, e, "name"), b, LCW_NAME_CAP, w->reg[ri].name);
            strcpy_s(w->reg[ri].name, sizeof w->reg[ri].name, b);
        }
    }
    /* Chronik: Wochen der Reihe nach, Besitz = Start + Wechsel. Regionenmodell: Ereignis passt zum Wechsel. Feldermodell
     * (wie toView): ein change bewegt die ganze Zone, jeder take ein Feld; danach gehoert die Zone der Seite mit den
     * meisten Feldern (Gleichstand: alter Besitzer). chronicle_omitted (Krieg von Jahrzehnten): fruehe Wochen fehlen,
     * dann gilt der Stand aus owners/fields ohne Nachrechnen. */
    for (k = 0; k < nr; k++) {
        memset(fld[k], 0, sizeof fld[k]);
        fld[k][start[k]] = w->fpz;
        cur[k] = start[k];
    }
    if (int_strict(&d, jd_get(&d, 0, "chronicle_omitted"), 0, LCW_MAX_WEEKS, 0, &omitted) < 0 ||
        (omitted && !w->fields_model)) {
        goto out; /* W903 R1: ganze Zahl 0..LCW_MAX_WEEKS (vorher: negativ/NaN wurde 0 bzw. INT_MIN) */
    }
    chr = jd_get(&d, 0, "chronicle");
    nch = chr >= 0 && !is_null(&d, chr) ? arr_n(&d, chr) : 0;
    if (nch < 0 || nch + omitted > LCW_MAX_WEEKS) goto out;
    for (k = 0, ce = arr_first(&d, chr); k < nch; k++, ce = arr_next(&d, ce)) {
        int ev, tk, nt, te, i;
        lcw_turn_t t;
        memset(&t, 0, sizeof t);
        if (turn_of(&d, ce, w, &t) < 0 || num_in(&d, jd_get(&d, ce, "week"), 1, LCW_MAX_WEEKS, 0) != omitted + k + 1) {
            goto out;
        }
        ev = event_of(&d, jd_get(&d, ce, "event"), w->fields_model);
        if (ev < 0) goto out;
        t.event = ev;
        t.week = omitted + k + 1;
        t.frozen = ev == LCW_EV_FROZEN;
        if (!w->fields_model) {
            if ((ev == LCW_EV_NOCHANGE) != (t.change_reg < 0)) goto out;
            if (t.change_reg >= 0) cur[t.change_reg] = t.change_to;
        } else {
            if (t.change_reg >= 0) { /* Woche des Regionenmodells im fortgesetzten Krieg: ganze Zone */
                memset(fld[t.change_reg], 0, sizeof fld[t.change_reg]);
                fld[t.change_reg][t.change_to] = w->fpz;
                cur[t.change_reg] = t.change_to;
            }
            t.k = num_in(&d, jd_get(&d, ce, "k"), 0, LCW_MAX_TAKES_IN, 0);
            tk = jd_get(&d, ce, "takes");
            nt = tk >= 0 && !is_null(&d, tk) ? arr_n(&d, tk) : 0;
            if (nt < 0 || nt > LCW_MAX_TAKES_IN) goto out;
            for (i = 0, te = arr_first(&d, tk); i < nt; i++, te = arr_next(&d, te)) { /* kompakt [zone, from, to] */
                lcw_take_t x;
                int old;
                memset(&x, 0, sizeof x);
                if (arr_n(&d, te) < 3) goto out;
                x.zone = region_index_tok(&d, jd_item(&d, te, 0), w);
                x.from = owner_of(&d, jd_item(&d, te, 1));
                x.to = side_of(&d, jd_item(&d, te, 2));
                if (x.zone < 0 || x.from < 0 || x.to <= 0 || x.from == x.to) goto out;
                x.hq = x.from > 0 && w->reg[x.zone].hq == x.from;
                if (!omitted) {
                    if (fld[x.zone][x.from] <= 0) goto out; /* Feld, das es nicht gibt */
                    fld[x.zone][x.from]--;
                    fld[x.zone][x.to]++;
                    old = cur[x.zone];
                    cur[x.zone] = lead_of(fld[x.zone], old);
                    x.owner_change = cur[x.zone] != old;
                }
                if (t.ntake < LCW_MAX_TAKES) t.take[t.ntake++] = x;
            }
            fa = jd_get(&d, ce, "fields"); /* Felder je Seite nach der Woche (Trio), muss zum Nachrechnen passen */
            if (fa >= 0 && !is_null(&d, fa) && !omitted) {
                int tri[4], sum[4] = { 0, 0, 0, 0 }, s;
                if (trio_of(&d, fa, nr * w->fpz, tri) < 0) goto out;
                for (i = 0; i < nr; i++) {
                    for (s = LCW_HSD; s <= LCW_RB; s++) sum[s] += fld[i][s];
                }
                for (s = LCW_HSD; s <= LCW_RB; s++) {
                    if (tri[s] != sum[s]) goto out;
                }
            }
        }
        if (k == nch - 1) w->last = t;
    }
    /* Felder jetzt (Feldermodell): fields{} Pflicht, wenn Wochen fehlen; sonst muss es zum Nachrechnen passen */
    if (w->fields_model) {
        int fo = jd_get(&d, 0, "fields");
        if (fo >= 0 && !is_null(&d, fo)) {
            if (!is_type(&d, fo, JT_OBJ)) goto out;
            for (k = 0; k < nr; k++) {
                int f4[4], s;
                if (zone_fields_of(&d, jd_get(&d, fo, w->reg[k].id), w->fpz, f4) < 0) goto out;
                for (s = 0; s < 4 && !omitted; s++) {
                    if (f4[s] != fld[k][s]) goto out;
                }
                memcpy(fld[k], f4, sizeof f4);
            }
        } else if (omitted) {
            goto out;
        }
    }
    own = jd_get(&d, 0, "owners");
    if (!is_type(&d, own, JT_OBJ)) goto out;
    for (k = 0; k < nr; k++) {
        int v = jd_get(&d, own, w->reg[k].id), s;
        int o = v >= 0 ? owner_of(&d, v) : LCW_NEU; /* fehlt = neutral (wie toView) */
        if (o < 0) goto out;
        if (!omitted && o != cur[k]) goto out; /* owners muessen zur Chronik passen */
        for (s = 0; s < 4 && omitted; s++) {   /* ohne Nachrechnen: Besitzer hat die meisten Felder */
            if (fld[k][s] > fld[k][o]) goto out;
        }
        w->reg[k].owner = o;
        w->count[o]++;
        if (w->fields_model) {
            memcpy(w->reg[k].fields, fld[k], sizeof fld[k]);
        } else {
            w->reg[k].fields[o] = 1;
        }
        for (s = 0; s < 4; s++) w->fcount[s] += w->reg[k].fields[s];
    }
    w->weeks = num_in(&d, jd_get(&d, wo, "weeks"), 0, LCW_MAX_WEEKS, -1);
    if (w->weeks != omitted + nch) goto out;
    /* Seiten: alle drei vorhanden */
    sides = jd_get(&d, 0, "sides");
    for (f = LCW_HSD; f <= LCW_RB; f++) {
        int found = 0;
        for (k = 0; k < arr_n(&d, sides) && k < 3; k++) {
            int e = jd_item(&d, sides, k);
            if (side_of(&d, jd_get(&d, e, "id")) != f) continue;
            found = 1;
            w->in_war[f] = !is_false(&d, jd_get(&d, e, "in_war")); /* wie toView: nur false = ausgeschieden */
            w->out_week[f] = num_in(&d, jd_get(&d, e, "out_week"), 1, LCW_MAX_WEEKS, 0);
        }
        if (!found) goto out;
    }
    /* W903 Regel b (W880): war.decided {side, week, round, turn, turns_left, ...} oder null */
    {
        int dc = jd_get(&d, wo, "decided");
        if (dc >= 0 && !is_null(&d, dc)) {
            if (!is_type(&d, dc, JT_OBJ)) goto out;
            w->decided = side_of(&d, jd_get(&d, dc, "side"));
            if (w->decided <= 0) goto out;
            w->dec_week = num_in(&d, jd_get(&d, dc, "week"), 0, LCW_MAX_WEEKS, 0);
            w->dec_round = num_in(&d, jd_get(&d, dc, "round"), 0, 999, 0);
            w->dec_turn = num_in(&d, jd_get(&d, dc, "turn"), 0, 8, 0);
            w->dec_turns_left = is_num(&d, jd_get(&d, dc, "turns_left")) ? num_in(&d, jd_get(&d, dc, "turns_left"), 0, 8, 0)
                                                                         : -1;
        }
    }
    /* W903: laufende Operation (operation {name, number, round, orders[]}) */
    {
        int op = jd_get(&d, 0, "operation");
        if (op >= 0 && !is_null(&d, op)) {
            if (!is_type(&d, op, JT_OBJ)) goto out;
            op_of(&d, jd_get(&d, op, "name"), w->op);
            w->op_number = num_in(&d, jd_get(&d, op, "number"), 0, 99999, 0);
            w->op_round = num_in(&d, jd_get(&d, op, "round"), 0, 999, 0);
            if (orders_of(&d, jd_get(&d, op, "orders"), w) < 0) goto out;
        }
    }
    /* Laufender Turn nur, solange der Krieg laeuft; Woche = entschiedene + 1 */
    live = jd_get(&d, 0, "live");
    if (!w->ended && live >= 0 && !is_null(&d, live)) {
        lcw_turn_t *t = &w->live;
        int tk, nt, te, i, cop = jd_get(&d, jd_get(&d, wo, "current"), "operation");
        if (turn_of(&d, live, w, t) < 0 ||
            num_in(&d, jd_get(&d, live, "week"), 1, LCW_MAX_WEEKS + 1, 0) != omitted + nch + 1) {
            goto out;
        }
        t->week = omitted + nch + 1;
        t->war_won = side_of(&d, jd_get(&d, live, "decides")); /* W880; "war_won" ist derselbe Wert (alter Name) */
        if (t->war_won <= 0) t->war_won = side_of(&d, jd_get(&d, live, "war_won"));
        if (t->war_won < 0) t->war_won = 0;
        op_of(&d, jd_get(&d, live, "operation"), t->op);
        if (!t->op[0]) op_of(&d, cop, t->op); /* war.current.operation */
        if (!t->op[0] && w->op[0] && w->op_round == t->round) strcpy_s(t->op, sizeof t->op, w->op);
        if (w->fields_model) {
            t->k = num_in(&d, jd_get(&d, live, "k"), 0, LCW_MAX_TAKES_IN, 0);
            t->frozen = jd_bool(&d, jd_get(&d, live, "frozen"));
            t->ends_war = jd_bool(&d, jd_get(&d, live, "ends_war"));
            tk = jd_get(&d, live, "takes");
            nt = tk >= 0 && !is_null(&d, tk) ? arr_n(&d, tk) : 0;
            if (nt < 0 || nt > LCW_MAX_TAKES_IN) goto out;
            for (i = 0, te = arr_first(&d, tk); i < nt; i++, te = arr_next(&d, te)) {
                lcw_take_t x;
                memset(&x, 0, sizeof x);
                if (take_verbose(&d, te, w, &x) < 0) goto out;
                if (t->ntake < LCW_MAX_TAKES) t->take[t->ntake++] = x;
            }
        }
        w->has_live = 1;
    }
    tot = jd_get(&d, 0, "totals");
    if (is_type(&d, tot, JT_OBJ)) {
        w->battles = num_in(&d, jd_get(&d, tot, "battles"), 0, 1000000000, 0);
        w->pilots = num_in(&d, jd_get(&d, tot, "pilots"), 0, 10000000, 0);
    }
    rc = LCW_OK;
out:
    jd_free(&d);
    if (rc != LCW_OK) {
        memset(w, 0, sizeof *w);
        w->last.change_reg = w->live.change_reg = -1;
        w->battles = w->pilots = -1;
    }
    return rc;
}

/* ------------------------------------------------------------------ */
/* Hauptdatei und Pilotenprofil (Schema 1)                             */
/* ------------------------------------------------------------------ */
static void stat3(const jdoc_t *d, int blk, int *sorties, int *wins, int *kills)
{
    *sorties = num_in(d, jd_get(d, blk, "sorties"), 0, 1000000, 0);
    *wins = num_in(d, jd_get(d, blk, "wins"), 0, 1000000, 0);
    *kills = num_in(d, jd_get(d, blk, "kills"), 0, 10000000, 0);
}

int lcw_parse_main(const char *js, size_t n, const char *campaign, const char *gamertag, lcw_main_t *m)
{
    jdoc_t d;
    int rc, per, sides, pilots, k, np, e;
    memset(m, 0, sizeof *m);
    m->active[0] = m->active[1] = m->active[2] = m->active[3] = -1;
    m->influence[0] = m->influence[1] = m->influence[2] = m->influence[3] = -1;
    rc = open_doc(&d, js, n, 1, campaign);
    if (rc != LCW_OK) {
        return rc;
    }
    per = jd_get(&d, 0, "period");
    sides = jd_get(&d, 0, "sides");
    pilots = jd_get(&d, 0, "pilots");
    if (!is_type(&d, per, JT_OBJ) || (sides >= 0 && arr_n(&d, sides) < 0) || (pilots >= 0 && arr_n(&d, pilots) < 0)) {
        jd_free(&d);
        memset(m, 0, sizeof *m);
        m->active[0] = m->active[1] = m->active[2] = m->active[3] = -1;
        m->influence[0] = m->influence[1] = m->influence[2] = m->influence[3] = -1;
        return LCW_E_BAD;
    }
    m->round = num_in(&d, jd_get(&d, per, "round"), 0, 99, 0);
    m->turn = num_in(&d, jd_get(&d, per, "turn"), 0, 99, 0);
    op_of(&d, jd_get(&d, per, "operation"), m->op); /* W903 (W880): Codewort der laufenden Operation */
    for (k = 0; k < arr_n(&d, sides) && k < 3; k++) {
        int e = jd_item(&d, sides, k), f = side_of(&d, jd_get(&d, e, "id"));
        if (f > 0 && is_num(&d, jd_get(&d, e, "active"))) {
            m->active[f] = num_in(&d, jd_get(&d, e, "active"), 0, 1000000, 0);
            m->has_sides = 1;
        }
        if (f > 0 && is_num(&d, jd_get(&d, e, "influence"))) { /* W903: Einfluss des Turns in Prozent */
            m->influence[f] = num_in(&d, jd_get(&d, e, "influence"), 0, 100, 0);
        }
    }
    np = arr_n(&d, pilots);
    if (np > 20000) np = 20000;
    /* W903 R1: Liste der Reihe nach (jd_item je Index war quadratisch: 256 KiB Piloten = Sekunden je Durchlauf) */
    for (k = 0, e = arr_first(&d, pilots); gamertag && gamertag[0] && k < np; k++, e = arr_next(&d, e)) {
        char name[64], slug[64];
        jd_str(&d, jd_get(&d, e, "pilot"), name, sizeof name);
        if (!name[0] || _stricmp(name, gamertag) != 0) {
            continue;
        }
        jd_str(&d, jd_get(&d, e, "slug"), slug, sizeof slug);
        if (!slug_ok(slug, 40)) {
            continue;
        }
        m->me_found = 1;
        strcpy_s(m->me_slug, sizeof m->me_slug, slug);
        m->me_side = side_of(&d, jd_get(&d, e, "side"));
        if (m->me_side < 0) m->me_side = 0;
        stat3(&d, jd_get(&d, e, "round"), &m->me_sorties, &m->me_wins, &m->me_kills);
        break;
    }
    jd_free(&d);
    return LCW_OK;
}

int lcw_parse_pilot(const char *js, size_t n, const char *campaign, const char *slug, lcw_pilot_t *p)
{
    jdoc_t d;
    int rc, vts, k, nv;
    char s[64];
    memset(p, 0, sizeof *p);
    rc = open_doc(&d, js, n, 1, campaign);
    if (rc != LCW_OK) {
        return rc;
    }
    jd_str(&d, jd_get(&d, 0, "slug"), s, sizeof s);
    if (!slug || strcmp(s, slug) != 0) {
        jd_free(&d);
        return LCW_E_BAD;
    }
    p->side = side_of(&d, jd_get(&d, 0, "side"));
    if (p->side < 0) p->side = 0;
    stat3(&d, jd_get(&d, 0, "round"), &p->sorties, &p->wins, &p->kills);
    vts = jd_get(&d, 0, "vts");
    nv = arr_n(&d, vts);
    if (nv >= 0) { /* Liste {vt, driven, lost, wins, kills, points}, meistgefahrene zuerst (Server sortiert) */
        int e;
        p->vt_total = nv;
        for (k = 0, e = arr_first(&d, vts); k < nv && p->nvt < LCW_VT_MAX; k++, e = arr_next(&d, e)) { /* W903 R1 */
            char vt[LCW_NAME_CAP];
            name_of(&d, jd_get(&d, e, "vt"), vt, sizeof vt, ""); /* W903 R1: Anzeige wie Zonennamen gefiltert */
            if (!vt[0]) continue;
            strcpy_s(p->vt[p->nvt].vt, sizeof p->vt[p->nvt].vt, vt);
            p->vt[p->nvt].driven = num_in(&d, jd_get(&d, e, "driven"), 0, 1000000, 0);
            p->vt[p->nvt].wins = num_in(&d, jd_get(&d, e, "wins"), 0, 1000000, 0);
            p->nvt++;
        }
    }
    jd_free(&d);
    return LCW_OK;
}

/* ------------------------------------------------------------------ */
/* W903 R1: Anzeige-Texte aus dem Ansichtsmodell (rein, ohne Fenster)  */
/* ------------------------------------------------------------------ */
void lcw_utf8_trim(char *s)
{
    size_t n = strlen(s), p = n, need;
    unsigned char c;
    while (p > 0 && n - p < 3 && ((unsigned char)s[p - 1] & 0xC0) == 0x80) p--;
    if (p == 0) return;
    c = (unsigned char)s[p - 1];
    need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    if (n - (p - 1) < need) s[p - 1] = '\0';
}

/* Laenge des Anfangs von s (n Bytes), der in room Bytes passt, ohne eine UTF-8-Folge anzuschneiden */
static size_t utf8_fit(const char *s, size_t n, size_t room)
{
    if (n <= room) return n;
    while (room > 0 && ((unsigned char)s[room] & 0xC0) == 0x80) room--;
    return room;
}

int lcw_join(char *dst, size_t cap, const char *sep, const char *part)
{
    size_t o, room, ns, np, a;
    if (!dst || !cap) return 0;
    o = strnlen(dst, cap);
    if (o >= cap) { /* nicht terminiert: nie hinter den Puffer schreiben */
        dst[cap - 1] = '\0';
        return 0;
    }
    room = cap - 1 - o;
    ns = o && sep ? strlen(sep) : 0;
    np = part ? strlen(part) : 0;
    if (!np) return 1;       /* leerer Teil: nichts anhaengen, auch keinen Trenner */
    if (ns > room) return 0; /* Trenner passt nicht mehr: Liste endet hier */
    a = utf8_fit(part, np, room - ns);
    if (!a) return 0; /* vom Teil passt nichts: kein Trenner ohne Teil */
    if (ns) memcpy(dst + o, sep, ns);
    memcpy(dst + o + ns, part, a);
    dst[o + ns + a] = '\0';
    return a == np;
}

int lcw_takes_text(const lcw_war_t *w, const lcw_turn_t *t, const char *fmt_from, const char *fmt_neu, char *list,
                   size_t cap)
{
    int k, j, n;
    if (!list || !cap) return 0;
    list[0] = '\0';
    if (!w || !t || t->ntake <= 0) return 0;
    n = t->ntake < LCW_MAX_TAKES ? t->ntake : LCW_MAX_TAKES;
    for (k = 0; k < n; k++) {
        const lcw_take_t *x = &t->take[k];
        char part[160];
        int seen = 0;
        if (x->zone < 0 || x->zone >= w->nreg) continue;
        for (j = 0; j < k; j++) seen |= t->take[j].zone == x->zone && t->take[j].from == x->from;
        if (seen) continue;
        if (x->from > 0) {
            _snprintf_s(part, sizeof part, _TRUNCATE, fmt_from, w->reg[x->zone].name, lcw_side_short(x->from));
        } else {
            _snprintf_s(part, sizeof part, _TRUNCATE, fmt_neu, w->reg[x->zone].name);
        }
        lcw_utf8_trim(part);
        if (!lcw_join(list, cap, ", ", part)) break; /* Puffer voll: Rest verworfen (Anzeige endet mit ...) */
    }
    return t->take[0].to;
}

int lcw_orders_text(const lcw_war_t *w, const char *fmt_cons, const char *fmt_done, const char *fmt_from,
                    const char *fmt_att, const char *sep, char *out, size_t cap)
{
    int k, n = 0;
    if (!out || !cap) return 0;
    out[0] = '\0';
    if (!w || !w->fields_model || !w->has_live || w->norder <= 0) return 0;
    for (k = 0; k < w->norder && k < LCW_MAX_ORDERS; k++) {
        const lcw_order_t *o = &w->order[k];
        char part[160];
        if (o->until_turn < w->live.turn) continue;
        if (o->kind == LCW_ORD_CONSOL) {
            _snprintf_s(part, sizeof part, _TRUNCATE, fmt_cons, lcw_side_short(o->side));
        } else if (o->zone < 0 || o->zone >= w->nreg || o->side < 0 || o->side > 3) {
            continue;
        } else if (w->reg[o->zone].fields[o->side] == w->fpz) { /* Ziel schon ganz gehalten (gilt ab Round-Start) */
            _snprintf_s(part, sizeof part, _TRUNCATE, fmt_done, lcw_side_short(o->side), w->reg[o->zone].name);
        } else if (o->from_turn > w->live.turn) {
            _snprintf_s(part, sizeof part, _TRUNCATE, fmt_from, lcw_side_short(o->side), w->reg[o->zone].name,
                        o->from_turn);
        } else {
            _snprintf_s(part, sizeof part, _TRUNCATE, fmt_att, lcw_side_short(o->side), w->reg[o->zone].name);
        }
        lcw_utf8_trim(part);
        if (!lcw_join(out, cap, sep, part)) break;
        n++;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Pfade                                                               */
/* ------------------------------------------------------------------ */
int lcw_path_index(const char *campaign, char *out, size_t cap)
{
    out[0] = '\0';
    if (!slug_ok(campaign, 32)) return 0;
    _snprintf_s(out, cap, _TRUNCATE, LCW_PATH_BASE "%s/war/index.json", campaign);
    return 1;
}

int lcw_path_war(const char *campaign, int war, char *out, size_t cap)
{
    out[0] = '\0';
    if (!slug_ok(campaign, 32) || war < 1 || war > 9999) return 0;
    _snprintf_s(out, cap, _TRUNCATE, LCW_PATH_BASE "%s/war/%d/war.json", campaign, war);
    return 1;
}

int lcw_path_main(const char *campaign, char *out, size_t cap)
{
    out[0] = '\0';
    if (!slug_ok(campaign, 32)) return 0;
    _snprintf_s(out, cap, _TRUNCATE, LCW_PATH_BASE "%s.json", campaign);
    return 1;
}

int lcw_path_pilot(const char *campaign, const char *slug, char *out, size_t cap)
{
    out[0] = '\0';
    if (!slug_ok(campaign, 32) || !slug_ok(slug, 40)) return 0;
    _snprintf_s(out, cap, _TRUNCATE, LCW_PATH_BASE "%s/pilots/%s.json", campaign, slug);
    return 1;
}

/* ------------------------------------------------------------------ */
/* W908: Testweg (nur Loopback, nur Test-/Entwickler-Launcher)          */
/* ------------------------------------------------------------------ */
#if (defined(SB_TEST_HOOKS) && SB_TEST_HOOKS) || (defined(SB_LAUNCHER_SELFTEST) && SB_LAUNCHER_SELFTEST)
#define LCW_TEST_ENV 1
#else
#define LCW_TEST_ENV 0
#endif

#if LCW_TEST_ENV /* W908 R1: auch der Parser nur im Test-/Entwickler-Launcher (Selbsttest 78z3 laeuft nur dort) */
int lcw_parse_test_api(const char *v, char *host, size_t cap, int *port)
{
    /* genau "<loopback>:<port>" - kein Schema, kein Pfad, keine Anmeldung, kein Leerraum; IPv6 mit Klammern */
    static const char *const kPre[3] = { "127.0.0.1:", "localhost:", "[::1]:" };
    const char *p = NULL;
    long val = 0;
    int k, nd = 0;
    if (host && cap) host[0] = '\0';
    if (port) *port = 0;
    if (!v || !host || !port || cap < 16) return 0;
    for (k = 0; k < 3 && !p; k++) {
        size_t l = strlen(kPre[k]);
        if (strncmp(v, kPre[k], l) == 0) p = v + l;
    }
    if (!p) return 0;
    for (; *p >= '0' && *p <= '9' && nd < 6; p++, nd++) val = val * 10 + (*p - '0');
    if (*p || nd == 0 || nd > 5 || val < 1 || val > 65535) return 0;
    k--;
    memcpy(host, kPre[k], strlen(kPre[k]) - 1); /* ohne den Doppelpunkt; IPv6 behaelt die Klammern (WinHTTP) */
    host[strlen(kPre[k]) - 1] = '\0';
    *port = (int)val;
    return 1;
}
#endif

int lcw_test_api(char *host, size_t cap, int *port)
{
#if LCW_TEST_ENV
    char v[64];
    DWORD n = GetEnvironmentVariableA(LCW_TEST_ENV_API, v, sizeof v);
    if (n > 0 && n < sizeof v) return lcw_parse_test_api(v, host, cap, port);
#endif
    if (host && cap) host[0] = '\0';
    if (port) *port = 0;
    return 0;
}

/* Ziel eines Abrufs: 1 = fester Host per HTTPS (immer im ausgelieferten Launcher), 0 = Testweg (Loopback, HTTP) */
static int lcw_target(char *host, size_t cap, int *port)
{
    if (lcw_test_api(host, cap, port)) return 0;
    strcpy_s(host, cap, LCW_HOST);
    *port = INTERNET_DEFAULT_HTTPS_PORT;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Transport (WinHTTP) und Zwischenspeicher                            */
/* ------------------------------------------------------------------ */
static int lcw_winhttp(const char *path, size_t max, int timeout_ms, char **body, size_t *n, int *http)
{
    HINTERNET ses, con = NULL, req = NULL;
    wchar_t ua[96], wpath[300], buf[64], whost[64];
    char host[64];
    DWORD opt, sz, status = 0;
    int rc = LCW_E_NET, port = 0, secure;
    char *b = NULL;
    size_t len = 0;
    *body = NULL;
    *n = 0;
    *http = 0;
    InterlockedIncrement(&g_lcw_requests);
    secure = lcw_target(host, sizeof host, &port); /* W908: 0 nur mit Testweg (Loopback, Testbau) */
    MultiByteToWideChar(CP_UTF8, 0, host, -1, whost, 64);
    _snwprintf_s(ua, 96, _TRUNCATE, L"Steelbound-Launcher/%S", lupd_version()[0] ? lupd_version() : "dev");
    ses = WinHttpOpen(ua, secure ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY,
                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses && secure) {
        ses = WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!ses) {
        return LCW_E_NET;
    }
    WinHttpSetTimeouts(ses, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    opt = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(ses, WINHTTP_OPTION_SECURE_PROTOCOLS, &opt, sizeof opt)) {
        opt = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(ses, WINHTTP_OPTION_SECURE_PROTOCOLS, &opt, sizeof opt);
    }
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 300);
    con = WinHttpConnect(ses, whost, (INTERNET_PORT)port, 0);
    if (con) {
        req = WinHttpOpenRequest(con, L"GET", wpath, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 secure ? WINHTTP_FLAG_SECURE : 0);
    }
    if (req) {
        opt = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
        WinHttpSetOption(req, WINHTTP_OPTION_DISABLE_FEATURE, &opt, sizeof opt);
        opt = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH; /* nie Windows-Anmeldedaten senden */
        WinHttpSetOption(req, WINHTTP_OPTION_AUTOLOGON_POLICY, &opt, sizeof opt);
        opt = WINHTTP_OPTION_REDIRECT_POLICY_NEVER; /* fester Host, keine Weiterleitung */
        WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &opt, sizeof opt);
    }
    if (req && WinHttpSendRequest(req, L"Accept: application/json\r\n", (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(req, NULL)) {
        sz = sizeof status;
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &sz, WINHTTP_NO_HEADER_INDEX);
        *http = (int)status;
        rc = status == 404 ? LCW_E_NONE : status == 200 ? LCW_OK : LCW_E_HTTP;
        sz = sizeof buf;
        if (rc == LCW_OK && WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, buf,
                                                &sz, WINHTTP_NO_HEADER_INDEX) &&
            _wtoi64(buf) > (long long)max) {
            rc = LCW_E_BIG; /* gar nicht erst lesen */
        }
        if (rc == LCW_OK) {
            b = (char *)malloc(max + 1);
            if (!b) rc = LCW_E_NET;
        }
        while (rc == LCW_OK) {
            DWORD got = 0;
            if (len >= max) { /* Grenze erreicht: noch ein Byte mehr = zu gross */
                char extra;
                if (WinHttpReadData(req, &extra, 1, &got) && got > 0) rc = LCW_E_BIG;
                break;
            }
            if (!WinHttpReadData(req, b + len, (DWORD)(max - len), &got)) {
                rc = LCW_E_NET;
                break;
            }
            if (got == 0) break;
            len += got;
        }
    }
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    if (rc != LCW_OK) {
        free(b);
        return rc;
    }
    b[len] = '\0';
    *body = b;
    *n = len;
    return LCW_OK;
}

static lcw_transport_fn g_lcw_tr;
static SRWLOCK g_lcw_lock = SRWLOCK_INIT;
#define LCW_CACHE_N 6
static struct {
    char path[160];
    int rc;
    char *body;
    size_t n;
    unsigned long long at;
} g_lcw_cache[LCW_CACHE_N];

void lcw_set_transport(lcw_transport_fn fn)
{
    g_lcw_tr = fn;
}

void lcw_cache_clear(void)
{
    int k;
    AcquireSRWLockExclusive(&g_lcw_lock);
    for (k = 0; k < LCW_CACHE_N; k++) {
        free(g_lcw_cache[k].body);
        memset(&g_lcw_cache[k], 0, sizeof g_lcw_cache[k]);
    }
    ReleaseSRWLockExclusive(&g_lcw_lock);
}

static char *dup_body(const char *b, size_t n)
{
    char *c = (char *)malloc(n + 1);
    if (c) {
        if (n) memcpy(c, b, n);
        c[n] = '\0';
    }
    return c;
}

int lcw_fetch(const char *path, unsigned long long now_ms, char **body, size_t *n)
{
    int k, rc, http = 0, slot = 0;
    char *b = NULL;
    size_t len = 0;
    *body = NULL;
    *n = 0;
    if (!path || strlen(path) >= sizeof g_lcw_cache[0].path) {
        return LCW_E_BAD;
    }
    AcquireSRWLockExclusive(&g_lcw_lock);
    for (k = 0; k < LCW_CACHE_N; k++) {
        if (g_lcw_cache[k].path[0] && strcmp(g_lcw_cache[k].path, path) == 0) {
            unsigned long long ttl = g_lcw_cache[k].rc == LCW_OK ? LCW_TTL_OK_MS : LCW_TTL_ERR_MS;
            if (now_ms >= g_lcw_cache[k].at && now_ms - g_lcw_cache[k].at < ttl) {
                rc = g_lcw_cache[k].rc;
                if (rc == LCW_OK) {
                    *body = dup_body(g_lcw_cache[k].body, g_lcw_cache[k].n);
                    *n = g_lcw_cache[k].n;
                    if (!*body) rc = LCW_E_NET;
                }
                ReleaseSRWLockExclusive(&g_lcw_lock);
                return rc;
            }
        }
    }
    ReleaseSRWLockExclusive(&g_lcw_lock);
    rc = (g_lcw_tr ? g_lcw_tr : lcw_winhttp)(path, LCW_MAX_BYTES, LCW_TIMEOUT_MS, &b, &len, &http);
    if (rc == LCW_OK && (!b || len > LCW_MAX_BYTES)) { /* Attrappe/Transport haelt die Grenze nicht ein */
        rc = b ? LCW_E_BIG : LCW_E_NET;
        free(b);
        b = NULL;
        len = 0;
    }
    AcquireSRWLockExclusive(&g_lcw_lock);
    for (k = 0; k < LCW_CACHE_N; k++) { /* gleicher Pfad, sonst freier bzw. aeltester Platz */
        if (strcmp(g_lcw_cache[k].path, path) == 0 || !g_lcw_cache[k].path[0]) {
            slot = k;
            break;
        }
        if (g_lcw_cache[k].at < g_lcw_cache[slot].at) slot = k;
    }
    free(g_lcw_cache[slot].body);
    memset(&g_lcw_cache[slot], 0, sizeof g_lcw_cache[slot]);
    strcpy_s(g_lcw_cache[slot].path, sizeof g_lcw_cache[slot].path, path);
    g_lcw_cache[slot].rc = rc;
    g_lcw_cache[slot].at = now_ms;
    if (rc == LCW_OK) {
        g_lcw_cache[slot].body = dup_body(b, len);
        g_lcw_cache[slot].n = len;
        if (!g_lcw_cache[slot].body) g_lcw_cache[slot].path[0] = '\0';
    }
    ReleaseSRWLockExclusive(&g_lcw_lock);
    *body = b;
    *n = len;
    return rc;
}

void lcw_load_all(const char *campaign, const char *gamertag, unsigned long long now_ms, lcw_bundle_t *bu)
{
    char path[160], *b = NULL;
    size_t n = 0;
    int rc;
    memset(bu, 0, sizeof *bu);
    bu->st_pilot = -1;
    bu->war.last.change_reg = bu->war.live.change_reg = -1;
    bu->war.battles = bu->war.pilots = -1;
    rc = lcw_path_index(campaign, path, sizeof path) ? lcw_fetch(path, now_ms, &b, &n) : LCW_E_BAD;
    if (rc == LCW_OK) {
        rc = lcw_parse_index_ex(b, n, campaign, &bu->idx);
        free(b);
        b = NULL;
        if (rc == LCW_OK) {
            rc = lcw_path_war(campaign, bu->idx.current, path, sizeof path) ? lcw_fetch(path, now_ms, &b, &n) : LCW_E_BAD;
            if (rc == LCW_OK) rc = lcw_parse_war(b, n, campaign, &bu->war);
        }
    }
    bu->st_war = rc;
    free(b);
    b = NULL;
    rc = lcw_path_main(campaign, path, sizeof path) ? lcw_fetch(path, now_ms, &b, &n) : LCW_E_BAD;
    bu->st_main = rc == LCW_OK ? lcw_parse_main(b, n, campaign, gamertag, &bu->main) : rc;
    free(b);
    b = NULL;
    if (bu->st_main == LCW_OK && bu->main.me_found && lcw_path_pilot(campaign, bu->main.me_slug, path, sizeof path)) {
        rc = lcw_fetch(path, now_ms, &b, &n);
        bu->st_pilot = rc == LCW_OK ? lcw_parse_pilot(b, n, campaign, bu->main.me_slug, &bu->pilot) : rc;
        free(b);
    }
}
