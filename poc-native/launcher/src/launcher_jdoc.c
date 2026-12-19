/* launcher_jdoc.c - W827 KAMP-K40: JSON-Leser (Token-Liste, nur lesen), aus launcher_gbanana.c (W650) hierher
 * verschoben, Verhalten unveraendert (siehe launcher_jdoc.h). */
#include "launcher_jdoc.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* JSON (Token-Liste, nur lesen)                                       */
/* ------------------------------------------------------------------ */
static int jd_push(jdoc_t *d, int type, int start)
{
    if (d->n >= d->cap) {
        int nc = d->cap ? d->cap * 2 : 1024;
        jt_t *nt;
        if (nc > 4000000) {
            return -1;
        }
        nt = (jt_t *)realloc(d->t, sizeof(jt_t) * (size_t)nc);
        if (!nt) {
            return -1;
        }
        d->t = nt;
        d->cap = nc;
    }
    d->t[d->n].type = type;
    d->t[d->n].start = start;
    d->t[d->n].end = start;
    d->t[d->n].size = 0;
    return d->n++;
}

static int jd_ws(jdoc_t *d, int p)
{
    while (p < d->len && (d->js[p] == ' ' || d->js[p] == '\t' || d->js[p] == '\r' || d->js[p] == '\n')) {
        p++;
    }
    return p;
}

/* Wert ab p lesen; Rueckgabe Position danach oder -1. */
static int jd_value(jdoc_t *d, int p, int depth)
{
    char ch;
    int me;
    p = jd_ws(d, p);
    if (p >= d->len || depth > 64) {
        return -1;
    }
    ch = d->js[p];
    if (ch == '{' || ch == '[') {
        char close = ch == '{' ? '}' : ']';
        me = jd_push(d, ch == '{' ? JT_OBJ : JT_ARR, p);
        if (me < 0) {
            return -1;
        }
        p = jd_ws(d, p + 1);
        if (p < d->len && d->js[p] == close) {
            d->t[me].end = p + 1;
            return p + 1;
        }
        for (;;) {
            if (ch == '{') {
                p = jd_ws(d, p);
                if (p >= d->len || d->js[p] != '"') {
                    return -1;
                }
                p = jd_value(d, p, depth + 1);
                if (p < 0) {
                    return -1;
                }
                p = jd_ws(d, p);
                if (p >= d->len || d->js[p] != ':') {
                    return -1;
                }
                p++;
            }
            p = jd_value(d, p, depth + 1);
            if (p < 0) {
                return -1;
            }
            d->t[me].size++;
            p = jd_ws(d, p);
            if (p < d->len && d->js[p] == ',') {
                p++;
                continue;
            }
            if (p < d->len && d->js[p] == close) {
                d->t[me].end = p + 1;
                return p + 1;
            }
            return -1;
        }
    }
    if (ch == '"') {
        me = jd_push(d, JT_STR, p + 1);
        if (me < 0) {
            return -1;
        }
        p++;
        while (p < d->len && d->js[p] != '"') {
            if (d->js[p] == '\\') {
                p++;
            }
            p++;
        }
        if (p >= d->len) {
            return -1;
        }
        d->t[me].end = p;
        return p + 1;
    }
    me = jd_push(d, JT_PRIM, p);
    if (me < 0) {
        return -1;
    }
    while (p < d->len && d->js[p] != ',' && d->js[p] != '}' && d->js[p] != ']' && d->js[p] != ' ' &&
           d->js[p] != '\r' && d->js[p] != '\n' && d->js[p] != '\t') {
        p++;
    }
    d->t[me].end = p;
    if (d->t[me].end == d->t[me].start) {
        return -1;
    }
    return p;
}

int jd_parse(jdoc_t *d, const char *js, size_t len)
{
    memset(d, 0, sizeof *d);
    if (!js || len == 0 || len > 0x7fffff00u) {
        return 0;
    }
    d->js = js;
    d->len = (int)len;
    if (jd_value(d, 0, 0) < 0) {
        free(d->t);
        memset(d, 0, sizeof *d);
        return 0;
    }
    return 1;
}

void jd_free(jdoc_t *d)
{
    free(d->t);
    memset(d, 0, sizeof *d);
}

int jd_skip(const jdoc_t *d, int i)
{
    int j = i + 1;
    if (d->t[i].type == JT_STR || d->t[i].type == JT_PRIM) {
        return j;
    }
    while (j < d->n && d->t[j].start < d->t[i].end) {
        j++;
    }
    return j;
}

int jd_get(const jdoc_t *d, int obj, const char *key)
{
    int k, c;
    size_t kl = strlen(key);
    if (obj < 0 || obj >= d->n || d->t[obj].type != JT_OBJ) {
        return -1;
    }
    for (c = 0, k = obj + 1; c < d->t[obj].size && k + 1 < d->n; c++) {
        int v = k + 1;
        if (d->t[k].type == JT_STR && (size_t)(d->t[k].end - d->t[k].start) == kl &&
            memcmp(d->js + d->t[k].start, key, kl) == 0) {
            return v;
        }
        k = jd_skip(d, v);
    }
    return -1;
}

int jd_item(const jdoc_t *d, int arr, int idx)
{
    int k, c;
    if (arr < 0 || arr >= d->n || d->t[arr].type != JT_ARR || idx >= d->t[arr].size) {
        return -1;
    }
    for (c = 0, k = arr + 1; c < idx && k < d->n; c++) {
        k = jd_skip(d, k);
    }
    return k < d->n ? k : -1;
}

void jd_utf8(unsigned cp, char *out, size_t cap, size_t *o)
{
    unsigned char b[4];
    int n, i;
    if (cp < 0x80) {
        b[0] = (unsigned char)cp;
        n = 1;
    } else if (cp < 0x800) {
        b[0] = (unsigned char)(0xC0 | (cp >> 6));
        b[1] = (unsigned char)(0x80 | (cp & 0x3F));
        n = 2;
    } else if (cp < 0x10000) {
        b[0] = (unsigned char)(0xE0 | (cp >> 12));
        b[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        b[2] = (unsigned char)(0x80 | (cp & 0x3F));
        n = 3;
    } else {
        b[0] = (unsigned char)(0xF0 | (cp >> 18));
        b[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F));
        b[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        b[3] = (unsigned char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    if (*o + (size_t)n >= cap) {
        return;
    }
    for (i = 0; i < n; i++) {
        out[(*o)++] = (char)b[i];
    }
}

static unsigned jd_hex4(const char *s)
{
    unsigned v = 0;
    int i;
    for (i = 0; i < 4; i++) {
        char c = s[i];
        v <<= 4;
        if (c >= '0' && c <= '9') {
            v |= (unsigned)(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            v |= (unsigned)(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            v |= (unsigned)(c - 'A' + 10);
        } else {
            return 0xFFFFFFFFu;
        }
    }
    return v;
}

/* String (mit Escapes) bzw. Primitiv als Text; "" bei fehlendem Wert/null. */
void jd_str(const jdoc_t *d, int i, char *out, size_t cap)
{
    size_t o = 0;
    int p, e;
    if (!cap) {
        return;
    }
    out[0] = '\0';
    if (i < 0 || i >= d->n || (d->t[i].type != JT_STR && d->t[i].type != JT_PRIM)) {
        return;
    }
    p = d->t[i].start;
    e = d->t[i].end;
    if (d->t[i].type == JT_PRIM) {
        if (e - p == 4 && memcmp(d->js + p, "null", 4) == 0) {
            return;
        }
        while (p < e && o + 1 < cap) {
            out[o++] = d->js[p++];
        }
        out[o] = '\0';
        return;
    }
    while (p < e && o + 1 < cap) {
        char ch = d->js[p++];
        if (ch != '\\' || p >= e) {
            if ((unsigned char)ch >= 0x20 || ch == '\t') {
                out[o++] = ch;
            }
            continue;
        }
        ch = d->js[p++];
        switch (ch) {
        case 'n': out[o++] = '\n'; break;
        case 't': out[o++] = '\t'; break;
        case 'r': break;
        case 'b': case 'f': break;
        case 'u':
            if (p + 4 <= e) {
                unsigned cp = jd_hex4(d->js + p);
                p += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && p + 6 <= e && d->js[p] == '\\' && d->js[p + 1] == 'u') {
                    unsigned lo = jd_hex4(d->js + p + 2);
                    if (lo >= 0xDC00 && lo < 0xE000) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        p += 6;
                    }
                }
                if (cp != 0xFFFFFFFFu && cp != 0 && !(cp >= 0xD800 && cp < 0xE000)) {
                    jd_utf8(cp, out, cap, &o);
                }
            }
            break;
        default: out[o++] = ch; break; /* \" \\ \/ */
        }
    }
    out[o] = '\0';
}

long long jd_ll(const jdoc_t *d, int i)
{
    char b[32];
    jd_str(d, i, b, sizeof b);
    return _strtoi64(b, NULL, 10);
}

int jd_bool(const jdoc_t *d, int i)
{
    return i >= 0 && i < d->n && d->t[i].type == JT_PRIM && d->js[d->t[i].start] == 't';
}

int jd_is(const jdoc_t *d, int i, const char *s)
{
    size_t n = strlen(s);
    return i >= 0 && i < d->n && d->t[i].type == JT_STR && (size_t)(d->t[i].end - d->t[i].start) == n &&
           memcmp(d->js + d->t[i].start, s, n) == 0;
}

/* ------------------------------------------------------------------ */
/* Strenge Lesehilfen (Kampagnen-Antworten, frueher je Datei kopiert)   */
/* ------------------------------------------------------------------ */
int jd_only_ws(const char *js, size_t from, size_t n)
{
    for (; from < n; from++) {
        if (js[from] != ' ' && js[from] != '\t' && js[from] != '\r' && js[from] != '\n') return 0;
    }
    return 1;
}

int jd_prim_is(const jdoc_t *d, int i, const char *s)
{
    size_t n = strlen(s);
    return i >= 0 && i < d->n && d->t[i].type == JT_PRIM && (size_t)(d->t[i].end - d->t[i].start) == n &&
           memcmp(d->js + d->t[i].start, s, n) == 0;
}

int jd_get_ll(const jdoc_t *d, int obj, const char *key, long long lo, long long hi, long long dflt, long long *v)
{
    int i = jd_get(d, obj, key), p, e, k;
    char b[24];
    if (i < 0) {
        *v = dflt;
        return dflt >= lo && dflt <= hi;
    }
    if (d->t[i].type != JT_PRIM) return 0;
    p = d->t[i].start;
    e = d->t[i].end;
    if (e - p < 1 || e - p > 20) return 0;
    for (k = p; k < e; k++) {
        char c = d->js[k];
        if (!((c >= '0' && c <= '9') || (c == '-' && k == p && e - p > 1))) return 0;
    }
    memcpy(b, d->js + p, (size_t)(e - p));
    b[e - p] = '\0';
    *v = _strtoi64(b, NULL, 10);
    return *v >= lo && *v <= hi;
}

int jd_get_int(const jdoc_t *d, int obj, const char *key, int lo, int hi, int dflt, int *v)
{
    long long t;
    if (!jd_get_ll(d, obj, key, lo, hi, dflt, &t)) return 0;
    *v = (int)t;
    return 1;
}

int jd_get_word(const jdoc_t *d, int obj, const char *key, const char *const *words, int n, int dflt, int *v)
{
    int i = jd_get(d, obj, key), k;
    if (i < 0) {
        *v = dflt;
        return dflt >= 0;
    }
    for (k = 0; k < n; k++) {
        if (jd_is(d, i, words[k])) {
            *v = k;
            return 1;
        }
    }
    return 0;
}

int jd_get_true(const jdoc_t *d, int obj, const char *key)
{
    return jd_prim_is(d, jd_get(d, obj, key), "true");
}

int jd_list_n(const jdoc_t *d, int i)
{
    return i >= 0 && i < d->n && d->t[i].type == JT_ARR ? d->t[i].size : 0;
}

int jd_is_obj(const jdoc_t *d, int i)
{
    return i >= 0 && i < d->n && d->t[i].type == JT_OBJ;
}
