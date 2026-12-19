/* launcher_colors.c - W897 HANGAR: .sbcolors.json und Farbwerte (Beschreibung launcher_colors.h). Ohne Fenster, ohne
 * Netz. Strenge JSON-Regel ueber lwj_sdoc (launcher_wpjson.c). ASCII-Quelltext. */
#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "launcher_colors.h"
#include "launcher_wpjson.h"
#include "loc_wpreset_names.h"

static const char *const kPart[LCS_NPART] = { "UPPER BODY", "LEG A",      "LEG B",      "FOOT",
                                              "LOWER BODY", "R SHOULDER", "L SHOULDER", "R SHIELD",
                                              "L SHIELD",   "HEAD",       "LEG SHIELD" };
static const char *const kPat[LCS_NPAT] = { "STANDARD", "URBAN CAMO", "WOODLAND CAMO", "DESERT CAMO" };
static const char *const kPatShort[LCS_NPAT] = { "STD", "URB", "WDL", "DES" };

const char *lcs_part_name(int part)
{
    return part >= 0 && part < LCS_NPART ? kPart[part] : "";
}

const char *lcs_pat_name(int pat)
{
    return pat >= 0 && pat < LCS_NPAT ? kPat[pat] : "";
}

const char *lcs_pat_short(int pat)
{
    return pat >= 0 && pat < LCS_NPAT ? kPatShort[pat] : "";
}

int lcs_vt_ok(int vt)
{
    return vt >= 0 && vt < LWP_NVTN && k_lwp_vt[vt][0] != 0;
}

const char *lcs_vt_name(int vt)
{
    return lcs_vt_ok(vt) ? k_lwp_vt[vt] : "";
}

const char *lcs_err_key(int rc)
{
    static const char *const k[LCS_E_N] = { "gui.hg_err_ok",   "gui.hg_err_io",    "gui.hg_err_toobig", "gui.hg_err_json",
                                            "gui.hg_err_notcs", "gui.hg_err_newer", "gui.hg_err_game",   "gui.hg_err_head",
                                            "gui.hg_err_empty", "gui.hg_err_item" };
    return rc >= 0 && rc < LCS_E_N ? k[rc] : "gui.hg_err_io";
}

/* ------------------------------------------------------------------ Werte */
float lcs_n2f(int n)
{
    /* wie der Regler des Spiels (0x6317E): n * 0.01f + 0.0001f in hoeherer Genauigkeit, dann float */
    return (float)((double)n * (double)0.01f + (double)0.0001f);
}

int lcs_f2n(float f)
{
    double v = ((double)f + 1e-7) * 100.0;
    if (!(v >= 0.0)) return 0; /* auch NaN */
    if (v > 100.0) return 100;
    return (int)v;
}

void lcs_rgb(float h, float l, float s, int model, uint8_t rgb[3])
{
    const double a = 2.0 * 3.14159265358979323846 * (double)h, amp = 30.0 + 35.0 * (double)l;
    int k;
    for (k = 0; k < 3; k++) {
        double v = amp * (1.0 + 0.5 * (double)s * sin(a + (double)k * 2.0 * 3.14159265358979323846 / 3.0));
        if (model) v *= 2.0;
        if (!(v >= 0.0)) v = 0.0;
        if (v > 255.0) v = 255.0;
        rgb[k] = (uint8_t)v;
    }
}

/* ------------------------------------------------------------------ Lesen */
static int ascii_ieq(const char *a, const char *b)
{
    const unsigned char *s = (const unsigned char *)a;
    for (; *s; s++)
        if (*s >= 0x80) return 0;
    return _stricmp(a, b) == 0;
}

static int vt_from_name(const char *n)
{
    int i;
    for (i = 0; i < LWP_NVTN; i++)
        if (k_lwp_vt[i][0] && ascii_ieq(n, k_lwp_vt[i])) return i;
    return -2;
}

static int pat_from_name(const char *n)
{
    int i;
    for (i = 0; i < LCS_NPAT; i++)
        if (ascii_ieq(n, kPat[i])) return i;
    return -1;
}

static int part_from_name(const char *n)
{
    int i;
    for (i = 0; i < LCS_NPART; i++)
        if (ascii_ieq(n, kPart[i])) return i;
    return -1;
}

static int dfail(lcs_doc_t *d, int rc, const char *fmt, ...)
{
    char det[200];
    va_list ap;
    int i;
    va_start(ap, fmt);
    _vsnprintf_s(det, sizeof det, _TRUNCATE, fmt, ap);
    va_end(ap);
    memset(d, 0, sizeof *d);
    strcpy_s(d->detail, sizeof d->detail, det);
    for (i = 0; d->detail[i]; i++) /* Dateitext im Detail nie als Steuer-/Richtungszeichen */
        if ((unsigned char)d->detail[i] < 0x20 || (unsigned char)d->detail[i] >= 0x7F) d->detail[i] = '?';
    return rc;
}

/* W: [H, L, S] (0..100) oder "factory". 1 = ok */
static int val_parse(lwj_sdoc_t *s, int tok, lcs_val *v)
{
    char t[16];
    int k, i;
    memset(v, 0, sizeof *v);
    if (lwj_sdoc_str(s, tok, t, sizeof t)) {
        if (!ascii_ieq(t, "factory")) return 0;
        v->fac = 1;
        return 1;
    }
    if (lwj_sdoc_arr(s, tok) != 3) return 0;
    for (i = 0, k = lwj_sdoc_first(s, tok); i < 3; i++, k = lwj_sdoc_next(s, k)) {
        long long x;
        if (!lwj_sdoc_ll(s, k, &x) || x < 0 || x > 100) return 0;
        (&v->h)[i] = (uint8_t)x;
    }
    return 1;
}

/* Musterkoerper {"all": W, "parts": {Teil: W}} -> p. 1 = ok */
static int pat_parse(lwj_sdoc_t *s, int obj, lcs_pat *p, int *unknown, char *why, size_t wcap) /* unknown NULL = Koerper
                                                                                         * ist das Schema selbst */
{
    static const char *const kKnown[] = { "all", "parts" };
    lcs_val all;
    int k, a, n, seen[LCS_NPART];
    memset(p, 0, sizeof *p);
    memset(seen, 0, sizeof seen);
    for (a = 0; a < LCS_NPART; a++) p->p[a].fac = 1;
    if (!lwj_sdoc_is_obj(s, obj)) return _snprintf_s(why, wcap, _TRUNCATE, "object expected"), 0;
    k = lwj_sdoc_get(s, obj, "all");
    if (k >= 0) {
        if (!val_parse(s, k, &all)) return _snprintf_s(why, wcap, _TRUNCATE, "all: [H, L, S] 0..100 or \"factory\""), 0;
        for (a = 0; a < LCS_NPART; a++) p->p[a] = all;
    }
    k = lwj_sdoc_get(s, obj, "parts");
    if (k >= 0) {
        int m;
        n = lwj_sdoc_nmem(s, k);
        if (n < 0) return _snprintf_s(why, wcap, _TRUNCATE, "parts: object expected"), 0;
        for (a = 0, m = lwj_sdoc_first(s, k); a < n && m >= 0; a++, m = lwj_sdoc_next(s, m + 1)) {
            char nm[32];
            int pi;
            if (!lwj_sdoc_keystr(s, m, nm, sizeof nm) || (pi = part_from_name(nm)) < 0)
                return _snprintf_s(why, wcap, _TRUNCATE, "unknown part \"%.30s\"", nm), 0;
            if (seen[pi]) return _snprintf_s(why, wcap, _TRUNCATE, "part %s given twice", kPart[pi]), 0;
            seen[pi] = 1;
            if (!val_parse(s, m + 1, &p->p[pi]))
                return _snprintf_s(why, wcap, _TRUNCATE, "%s: [H, L, S] 0..100 or \"factory\"", kPart[pi]), 0;
        }
    }
    if (unknown) *unknown += lwj_sdoc_unknown(s, obj, kKnown, 2);
    return 1;
}

static int item_head(lwj_sdoc_t *s, int obj, char *name, char *desc, int *vt, char *why, size_t wcap)
{
    char vn[64];
    int k, r, sp = 1, i;
    r = lwj_sdoc_head(s, obj, "name", name, 96, 80);
    for (i = 0; r > 0 && name[i]; i++) sp &= name[i] == ' ';
    if (r <= 0 || sp) return _snprintf_s(why, wcap, _TRUNCATE, "name %s", r < 0 ? "invalid" : "missing"), 0;
    if (lwj_sdoc_head(s, obj, "description", desc, LCS_ITEM_DESC + 4, LCS_ITEM_DESC) < 0)
        return _snprintf_s(why, wcap, _TRUNCATE, "description invalid"), 0;
    *vt = LCS_ANY;
    k = lwj_sdoc_get(s, obj, "vt");
    if (k >= 0 && !lwj_sdoc_is_null(s, k)) {
        if (!lwj_sdoc_str(s, k, vn, sizeof vn) || (*vt = vt_from_name(vn)) < 0)
            return _snprintf_s(why, wcap, _TRUNCATE, "unknown VT"), 0;
    }
    k = lwj_sdoc_get(s, obj, "vt_id");
    if (k >= 0) {
        long long x;
        if (lwj_sdoc_is_null(s, k) ? *vt != LCS_ANY : (!lwj_sdoc_ll(s, k, &x) || x != *vt))
            return _snprintf_s(why, wcap, _TRUNCATE, "vt_id does not match the name"), 0;
    }
    return 1;
}

int lcs_parse(const char *buf, size_t len, lcs_doc_t *d)
{
    static const char *const kTop[] = { "format", "version", "game", "name", "author", "description", "credits",
                                        "links", "schemes", "liveries" };
    static const char *const kSch[] = { "name", "description", "vt", "vt_id", "pattern", "pattern_id", "all", "parts" };
    static const char *const kLiv[] = { "name", "description", "vt", "vt_id", "patterns" };
    lwj_sdoc_t s;
    char t[64];
    long long ver;
    int rc = LCS_OK, i, k, a, arr, n, sp = 1;
    memset(d, 0, sizeof *d);
    if (!buf) return dfail(d, LCS_E_IO, "no data");
    if (len > LCS_MAX_BYTES) return dfail(d, LCS_E_TOOBIG, "more than %d bytes", LCS_MAX_BYTES);
    if (!lwj_sdoc_open(&s, buf, len, LCS_MAX_BYTES)) return dfail(d, LCS_E_JSON, "not JSON");
    if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, 0, "format"), t, sizeof t) || strcmp(t, LCS_FORMAT) != 0 ||
        !lwj_sdoc_ll(&s, lwj_sdoc_get(&s, 0, "version"), &ver) || ver < 1) {
        rc = LCS_E_NOTCS;
        strcpy_s(t, sizeof t, "format");
        goto bad;
    }
    if (ver > LCS_VERSION) {
        rc = LCS_E_NEWER;
        _snprintf_s(t, sizeof t, _TRUNCATE, "version %lld", ver);
        goto bad;
    }
    {
        char g[16];
        if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, 0, "game"), g, sizeof g) || strcmp(g, "loc") != 0) {
            rc = LCS_E_GAME;
            strcpy_s(t, sizeof t, "game");
            goto bad;
        }
    }
    {
        int r = lwj_sdoc_head(&s, 0, "name", d->name, sizeof d->name, 80);
        for (i = 0; r > 0 && d->name[i]; i++) sp &= d->name[i] == ' ';
        if (r <= 0 || sp || lwj_sdoc_head(&s, 0, "author", d->author, sizeof d->author, 80) < 0 ||
            lwj_sdoc_head(&s, 0, "description", d->desc, sizeof d->desc, 1000) < 0 ||
            lwj_sdoc_head(&s, 0, "credits", d->credits, sizeof d->credits, 500) < 0) {
            rc = LCS_E_HEAD;
            strcpy_s(t, sizeof t, "name/author/description/credits");
            goto bad;
        }
    }
    d->unknown += lwj_sdoc_links(&s, d->gb, sizeof d->gb);
    d->unknown += lwj_sdoc_unknown(&s, 0, kTop, (int)(sizeof kTop / sizeof kTop[0]));
    /* Schemata */
    arr = lwj_sdoc_get(&s, 0, "schemes");
    n = arr < 0 || lwj_sdoc_is_null(&s, arr) ? 0 : lwj_sdoc_arr(&s, arr);
    if (n < 0 || n > LCS_MAXS) {
        rc = LCS_E_EMPTY;
        strcpy_s(t, sizeof t, n < 0 ? "schemes: list expected" : "too many schemes");
        goto bad;
    }
    for (a = 0, k = lwj_sdoc_first(&s, arr); a < n && k >= 0; a++, k = lwj_sdoc_next(&s, k)) {
        lcs_scheme *sc = &d->s[a];
        char why[160] = "", pn[32];
        int pk;
        if (!lwj_sdoc_is_obj(&s, k)) {
            strcpy_s(why, sizeof why, "object expected");
            goto bad_s;
        }
        if (!item_head(&s, k, sc->name, sc->desc, &sc->vt, why, sizeof why)) goto bad_s;
        sc->pattern = 0;
        pk = lwj_sdoc_get(&s, k, "pattern");
        if (pk >= 0 && !lwj_sdoc_is_null(&s, pk) &&
            (!lwj_sdoc_str(&s, pk, pn, sizeof pn) || (sc->pattern = pat_from_name(pn)) < 0)) {
            strcpy_s(why, sizeof why, "unknown pattern");
            goto bad_s;
        }
        pk = lwj_sdoc_get(&s, k, "pattern_id");
        if (pk >= 0) {
            long long x;
            if (!lwj_sdoc_ll(&s, pk, &x) || x != sc->pattern) {
                strcpy_s(why, sizeof why, "pattern_id does not match the name");
                goto bad_s;
            }
        }
        if (!pat_parse(&s, k, &sc->c, NULL, why, sizeof why)) goto bad_s;
        d->unknown += lwj_sdoc_unknown(&s, k, kSch, (int)(sizeof kSch / sizeof kSch[0]));
        d->ns++;
        continue;
    bad_s:
        rc = LCS_E_ITEM;
        _snprintf_s(t, sizeof t, _TRUNCATE, "scheme %d", a + 1);
        lwj_sdoc_close(&s);
        return dfail(d, rc, "%s: %s", t, why);
    }
    /* Liveries */
    arr = lwj_sdoc_get(&s, 0, "liveries");
    n = arr < 0 || lwj_sdoc_is_null(&s, arr) ? 0 : lwj_sdoc_arr(&s, arr);
    if (n < 0 || n > LCS_MAXL) {
        rc = LCS_E_EMPTY;
        strcpy_s(t, sizeof t, n < 0 ? "liveries: list expected" : "too many liveries");
        goto bad;
    }
    for (a = 0, k = lwj_sdoc_first(&s, arr); a < n && k >= 0; a++, k = lwj_sdoc_next(&s, k)) {
        lcs_livery *lv = &d->l[a];
        char why[160] = "";
        int pk, m, np, b, seen[LCS_NPAT] = { 0, 0, 0, 0 };
        if (!lwj_sdoc_is_obj(&s, k)) {
            strcpy_s(why, sizeof why, "object expected");
            goto bad_l;
        }
        if (!item_head(&s, k, lv->name, lv->desc, &lv->vt, why, sizeof why)) goto bad_l;
        for (b = 0; b < LCS_NPAT; b++)
            for (m = 0; m < LCS_NPART; m++) lv->pat[b].p[m].fac = 1;
        pk = lwj_sdoc_get(&s, k, "patterns");
        np = lwj_sdoc_nmem(&s, pk);
        if (np < 1) {
            strcpy_s(why, sizeof why, "patterns: object with 1 to 4 patterns expected");
            goto bad_l;
        }
        for (b = 0, m = lwj_sdoc_first(&s, pk); b < np && m >= 0; b++, m = lwj_sdoc_next(&s, m + 1)) {
            char pn[32], w2[120] = "";
            int pi;
            if (!lwj_sdoc_keystr(&s, m, pn, sizeof pn) || (pi = pat_from_name(pn)) < 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "unknown pattern \"%.30s\"", pn);
                goto bad_l;
            }
            if (seen[pi]) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "pattern %s given twice", kPat[pi]);
                goto bad_l;
            }
            seen[pi] = 1;
            if (!pat_parse(&s, m + 1, &lv->pat[pi], &d->unknown, w2, sizeof w2)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "%s: %s", kPat[pi], w2);
                goto bad_l;
            }
        }
        d->unknown += lwj_sdoc_unknown(&s, k, kLiv, (int)(sizeof kLiv / sizeof kLiv[0]));
        d->nl++;
        continue;
    bad_l:
        lwj_sdoc_close(&s);
        return dfail(d, LCS_E_ITEM, "livery %d: %s", a + 1, why);
    }
    if (d->ns + d->nl == 0) {
        rc = LCS_E_EMPTY;
        strcpy_s(t, sizeof t, "no schemes or liveries");
        goto bad;
    }
    lwj_sdoc_close(&s);
    return LCS_OK;
bad:
    lwj_sdoc_close(&s);
    return dfail(d, rc, "%s", t);
}

int lcs_read_file(const wchar_t *path, lcs_doc_t *d)
{
    FILE *f = NULL;
    char *buf;
    size_t n;
    int rc;
    if (!path || _wfopen_s(&f, path, L"rb") != 0 || !f) return dfail(d, LCS_E_IO, "not readable");
    buf = (char *)malloc(LCS_MAX_BYTES + 2);
    if (!buf) {
        fclose(f);
        return dfail(d, LCS_E_IO, "out of memory");
    }
    n = fread(buf, 1, LCS_MAX_BYTES + 1, f);
    fclose(f);
    rc = lcs_parse(buf, n, d);
    free(buf);
    return rc;
}

/* ------------------------------------------------------------------ Schreiben */
typedef struct {
    char *p;
    size_t cap, n;
    int over;
} cbuf;

static void cb_s(cbuf *b, const char *s)
{
    const size_t n = strlen(s);
    if (b->over || b->n + n >= b->cap) {
        b->over = 1;
        return;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}

/* JSON-String, nur ASCII: Nicht-ASCII als \uXXXX (Ersatzpaare), " und \ maskiert. Eingabe ist gueltiges UTF-8. */
static void cb_js(cbuf *b, const char *s)
{
    const unsigned char *u = (const unsigned char *)s;
    char t[16];
    cb_s(b, "\"");
    while (*u) {
        unsigned cp;
        int n;
        if (*u < 0x80) {
            if (*u == '"') cb_s(b, "\\\"");
            else if (*u == '\\') cb_s(b, "\\\\");
            else {
                t[0] = (char)*u;
                t[1] = 0;
                cb_s(b, t);
            }
            u++;
            continue;
        }
        if ((*u & 0xE0) == 0xC0) cp = *u & 0x1F, n = 1;
        else if ((*u & 0xF0) == 0xE0) cp = *u & 0x0F, n = 2;
        else cp = *u & 0x07, n = 3;
        u++;
        while (n-- > 0 && *u) cp = (cp << 6) | (*u++ & 0x3F);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            _snprintf_s(t, sizeof t, _TRUNCATE, "\\u%04x\\u%04x", 0xD800 + (cp >> 10), 0xDC00 + (cp & 0x3FF));
        } else {
            _snprintf_s(t, sizeof t, _TRUNCATE, "\\u%04x", cp);
        }
        cb_s(b, t);
    }
    cb_s(b, "\"");
}

static void cb_val(cbuf *b, const lcs_val *v)
{
    char t[40];
    if (v->fac) {
        cb_s(b, "\"factory\"");
        return;
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, "[%u, %u, %u]", v->h, v->l, v->s);
    cb_s(b, t);
}

static void cb_parts(cbuf *b, const lcs_pat *p, const char *ind)
{
    int i;
    cb_s(b, "{");
    for (i = 0; i < LCS_NPART; i++) {
        cb_s(b, i ? ",\n" : "\n");
        cb_s(b, ind);
        cb_s(b, "  \"");
        cb_s(b, kPart[i]);
        cb_s(b, "\": ");
        cb_val(b, &p->p[i]);
    }
    cb_s(b, "\n");
    cb_s(b, ind);
    cb_s(b, "}");
}

static void cb_vt(cbuf *b, int vt)
{
    if (vt == LCS_ANY) cb_s(b, "null");
    else cb_js(b, lcs_vt_name(vt));
}

static int pat_valid(const lcs_pat *p)
{
    int i;
    for (i = 0; i < LCS_NPART; i++) {
        const lcs_val *v = &p->p[i];
        if (v->fac > 1 || (v->fac && (v->h || v->l || v->s)) || v->h > 100 || v->l > 100 || v->s > 100) return 0;
    }
    return 1;
}

static int name_ok(const char *s)
{
    size_t i;
    int sp = 1;
    if (!lwj_text_ok(s, 80) || !s[0]) return 0;
    for (i = 0; s[i]; i++) sp &= s[i] == ' ';
    return !sp;
}

int lcs_valid(const lcs_doc_t *d)
{
    int i, k;
    if (!d || !name_ok(d->name) || !lwj_text_ok(d->author, 80) || !lwj_text_ok(d->desc, 1000) ||
        !lwj_text_ok(d->credits, 500) || d->ns < 0 || d->nl < 0 || d->ns > LCS_MAXS || d->nl > LCS_MAXL ||
        d->ns + d->nl == 0)
        return 0;
    if (d->gb[0]) {
        size_t q, nd;
        if (strncmp(d->gb, "https://gamebanana.com/mods/", 28) != 0) return 0;
        nd = strlen(d->gb + 28);
        if (nd < 1 || nd > 9) return 0;
        for (q = 28; d->gb[q]; q++)
            if (d->gb[q] < '0' || d->gb[q] > '9') return 0;
    }
    for (i = 0; i < d->ns; i++) {
        const lcs_scheme *s = &d->s[i];
        if (!name_ok(s->name) || !lwj_text_ok(s->desc, LCS_ITEM_DESC) || (s->vt != LCS_ANY && !lcs_vt_ok(s->vt)) ||
            s->pattern < 0 || s->pattern >= LCS_NPAT || !pat_valid(&s->c))
            return 0;
    }
    for (i = 0; i < d->nl; i++) {
        const lcs_livery *l = &d->l[i];
        if (!name_ok(l->name) || !lwj_text_ok(l->desc, LCS_ITEM_DESC) || (l->vt != LCS_ANY && !lcs_vt_ok(l->vt)))
            return 0;
        for (k = 0; k < LCS_NPAT; k++)
            if (!pat_valid(&l->pat[k])) return 0;
    }
    return 1;
}

int lcs_build(const lcs_doc_t *d, char *out, size_t cap)
{
    cbuf b;
    int i, k;
    if (!out || cap < 2 || !lcs_valid(d)) return -1;
    b.p = out, b.cap = cap, b.n = 0, b.over = 0;
    out[0] = 0;
    cb_s(&b, "{\n  \"format\": \"" LCS_FORMAT "\",\n  \"version\": 1,\n  \"game\": \"loc\",\n  \"name\": ");
    cb_js(&b, d->name);
    cb_s(&b, ",\n  \"author\": ");
    cb_js(&b, d->author);
    cb_s(&b, ",\n  \"description\": ");
    cb_js(&b, d->desc);
    cb_s(&b, ",\n  \"credits\": ");
    cb_js(&b, d->credits);
    if (d->gb[0]) {
        cb_s(&b, ",\n  \"links\": {\"gamebanana\": ");
        cb_js(&b, d->gb);
        cb_s(&b, "}");
    }
    if (d->ns > 0) {
        cb_s(&b, ",\n  \"schemes\": [");
        for (i = 0; i < d->ns; i++) {
            const lcs_scheme *s = &d->s[i];
            cb_s(&b, i ? ",\n    {\"name\": " : "\n    {\"name\": ");
            cb_js(&b, s->name);
            cb_s(&b, ", \"description\": ");
            cb_js(&b, s->desc);
            cb_s(&b, ", \"vt\": ");
            cb_vt(&b, s->vt);
            cb_s(&b, ", \"pattern\": ");
            cb_js(&b, kPat[s->pattern]);
            cb_s(&b, ",\n     \"parts\": ");
            cb_parts(&b, &s->c, "     ");
            cb_s(&b, "}");
        }
        cb_s(&b, "\n  ]");
    }
    if (d->nl > 0) {
        cb_s(&b, ",\n  \"liveries\": [");
        for (i = 0; i < d->nl; i++) {
            const lcs_livery *l = &d->l[i];
            cb_s(&b, i ? ",\n    {\"name\": " : "\n    {\"name\": ");
            cb_js(&b, l->name);
            cb_s(&b, ", \"description\": ");
            cb_js(&b, l->desc);
            cb_s(&b, ", \"vt\": ");
            cb_vt(&b, l->vt);
            cb_s(&b, ",\n     \"patterns\": {");
            for (k = 0; k < LCS_NPAT; k++) {
                cb_s(&b, k ? ",\n       \"" : "\n       \"");
                cb_s(&b, kPat[k]);
                cb_s(&b, "\": {\"parts\": ");
                cb_parts(&b, &l->pat[k], "       ");
                cb_s(&b, "}");
            }
            cb_s(&b, "\n     }}");
        }
        cb_s(&b, "\n  ]");
    }
    cb_s(&b, "\n}\n");
    return b.over ? -1 : (int)b.n;
}

int lcs_write_file(const wchar_t *path, const lcs_doc_t *d)
{
    char *buf = (char *)malloc(LCS_MAX_BYTES + 1);
    int n, rc;
    if (!buf) return -1;
    n = lcs_build(d, buf, LCS_MAX_BYTES + 1);
    rc = n < 0 ? -1 : lwj_write_atomic(path, buf, (size_t)n);
    free(buf);
    return rc;
}

/* ------------------------------------------------------------------ W897 2c: Pack (Share packs) */
static void rd_cat(char *out, size_t cap, size_t *n, const char *s)
{
    const size_t l = strlen(s);
    if (*n + l + 1 > cap) {
        *n = cap; /* zu klein: als Fehler erkennbar */
        return;
    }
    memcpy(out + *n, s, l + 1);
    *n += l;
}

int lcs_readme(const lcs_doc_t *d, const char *fname, const char *ver, char *out, size_t cap)
{
    char t[600];
    size_t n = 0;
    int i;
    if (!cap) return -1;
    out[0] = 0;
    _snprintf_s(t, sizeof t, _TRUNCATE, "%s\r\nby %s\r\n\r\nVT color pack for Steelbound (Steel Battalion: Line of Contact).\r\n",
                d->name, d->author[0] ? d->author : "unknown");
    rd_cat(out, cap, &n, t);
    if (d->desc[0]) {
        rd_cat(out, cap, &n, "\r\n");
        rd_cat(out, cap, &n, d->desc);
        rd_cat(out, cap, &n, "\r\n");
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, "\r\nContents: %s - %d color scheme%s (one pattern), %d %s (all four patterns):\r\n",
                fname, d->ns, d->ns == 1 ? "" : "s", d->nl, d->nl == 1 ? "livery" : "liveries");
    rd_cat(out, cap, &n, t);
    for (i = 0; i < d->ns; i++) {
        _snprintf_s(t, sizeof t, _TRUNCATE, "  Scheme  %s (%s, %s)\r\n", d->s[i].name, d->s[i].vt == LCS_ANY ? "any VT" : lcs_vt_name(d->s[i].vt),
                    lcs_pat_name(d->s[i].pattern));
        rd_cat(out, cap, &n, t);
    }
    for (i = 0; i < d->nl; i++) {
        _snprintf_s(t, sizeof t, _TRUNCATE, "  Livery  %s (%s)\r\n", d->l[i].name, d->l[i].vt == LCS_ANY ? "any VT" : lcs_vt_name(d->l[i].vt));
        rd_cat(out, cap, &n, t);
    }
    if (d->credits[0]) {
        rd_cat(out, cap, &n, "\r\nCredits: ");
        rd_cat(out, cap, &n, d->credits);
        rd_cat(out, cap, &n, "\r\n");
    }
    _snprintf_s(t, sizeof t, _TRUNCATE,
                "\r\nHow to install (Steelbound %s or newer):\r\n"
                "  Steelbound launcher > Line of Contact > Tools > Hangar > Collection > Import file...\r\n"
                "  choose %s. It lands in your collection, nothing is applied yet.\r\n"
                "  Then \"Apply to pilots...\", check the preview and apply; \"Undo last apply\" restores your pilots.\r\n"
                "  From GameBanana: Mods > Browse > Colors > Install, then \"Use in Hangar...\" in Mods > Library.\r\n",
                ver && ver[0] ? ver : "0.10", fname);
    rd_cat(out, cap, &n, t);
    rd_cat(out, cap, &n, "\r\nThe file contains only names of VTs, parts and patterns and color values (Hue / Lightness /\r\n"
                         "Saturation 0-100 as in the game menu) - no game data, nothing executable.\r\n");
    return n >= cap ? -1 : (int)n;
}

int lcs_pack_write(const lcs_doc_t *d, const char *ver, int as_zip, const wchar_t *path)
{
    static char js[LCS_MAX_BYTES + 1], rd[16384], zip[LCS_MAX_BYTES + 20000];
    static lcs_doc_t chk;
    char fn[100];
    const char *names[2], *data[2];
    size_t len[2];
    int n, r, z;
    if (!lcs_valid(d) || !lwj_head_ok(LWJ_F_NAME, d->name) || !lwj_head_ok(LWJ_F_AUTHOR, d->author) ||
        !lwj_head_ok(LWJ_F_DESC, d->desc) || !lwj_head_ok(LWJ_F_CREDITS, d->credits))
        return -1;
    n = lcs_build(d, js, sizeof js);
    if (n < 0 || lcs_parse(js, (size_t)n, &chk) != LCS_OK || !lcs_same(d, &chk)) return -1; /* was der Leser ablehnt, entsteht nicht */
    if (!as_zip) return lwj_write_atomic(path, js, (size_t)n);
    lwj_slug(d->name, fn, sizeof fn - 20);
    strcat_s(fn, sizeof fn, ".sbcolors.json");
    r = lcs_readme(d, fn, ver, rd, sizeof rd);
    if (r < 0) return -1;
    names[0] = fn, data[0] = js, len[0] = (size_t)n;
    names[1] = "README.txt", data[1] = rd, len[1] = (size_t)r;
    z = lwj_zip_store(names, data, len, 2, zip, sizeof zip);
    return z < 0 ? -1 : lwj_write_atomic(path, zip, (size_t)z);
}

static int pat_same(const lcs_pat *a, const lcs_pat *b)
{
    int i;
    for (i = 0; i < LCS_NPART; i++)
        if (a->p[i].fac != b->p[i].fac || a->p[i].h != b->p[i].h || a->p[i].l != b->p[i].l || a->p[i].s != b->p[i].s)
            return 0;
    return 1;
}

int lcs_same(const lcs_doc_t *a, const lcs_doc_t *b)
{
    int i, k;
    if (strcmp(a->name, b->name) || strcmp(a->author, b->author) || strcmp(a->desc, b->desc) ||
        strcmp(a->credits, b->credits) || strcmp(a->gb, b->gb) || a->ns != b->ns || a->nl != b->nl)
        return 0;
    for (i = 0; i < a->ns; i++)
        if (strcmp(a->s[i].name, b->s[i].name) || strcmp(a->s[i].desc, b->s[i].desc) || a->s[i].vt != b->s[i].vt ||
            a->s[i].pattern != b->s[i].pattern || !pat_same(&a->s[i].c, &b->s[i].c))
            return 0;
    for (i = 0; i < a->nl; i++) {
        if (strcmp(a->l[i].name, b->l[i].name) || strcmp(a->l[i].desc, b->l[i].desc) || a->l[i].vt != b->l[i].vt)
            return 0;
        for (k = 0; k < LCS_NPAT; k++)
            if (!pat_same(&a->l[i].pat[k], &b->l[i].pat[k])) return 0;
    }
    return 1;
}
