/* loc_json.c - W907 OFF-SELFTEST: Mini-JSON-Leser (nur fuer die Antworten unseres eigenen Dienstes, mit Grenzpruefung).
 * Aus loc_tun_lobby.c verschoben (W324/W464), unveraendert. Rein: keine Abhaengigkeit von Netz, Transport oder Zeichnung,
 * daher in beiden Bauarten (SB_LOC_PLAY ON/OFF) gebaut; Nutzer: Transport (loc_tun_*.c), lmi_parse (loc_menuinfo.c). */
#include "loc_json.h"
#include <stdlib.h>
#include <string.h>

static const char *js_ws(const char *p, const char *e)
{
    while (p < e && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return p;
}

const char *js_skip(const char *p, const char *e, int depth)
{
    p = js_ws(p, e);
    if (p >= e || depth > 16) return NULL;
    if (*p == '"') {
        for (p++; p < e; p++) {
            if (*p == '\\') { p++; continue; }
            if (*p == '"') return p + 1;
        }
        return NULL;
    }
    if (*p == '{' || *p == '[') {
        char close = *p == '{' ? '}' : ']';
        p = js_ws(p + 1, e);
        if (p < e && *p == close) return p + 1;
        for (;;) {
            if (close == '}') {
                p = js_skip(p, e, depth + 1); /* Schluessel */
                if (!p) return NULL;
                p = js_ws(p, e);
                if (p >= e || *p != ':') return NULL;
                p++;
            }
            p = js_skip(p, e, depth + 1);
            if (!p) return NULL;
            p = js_ws(p, e);
            if (p >= e) return NULL;
            if (*p == ',') { p = js_ws(p + 1, e); continue; }
            if (*p == close) return p + 1;
            return NULL;
        }
    }
    while (p < e && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\r' && *p != '\n') p++;
    return p;
}

/* Wert zu key im Objekt ab obj ('{'); *ve = Ende des Wertes. */
const char *js_get(const char *obj, const char *e, const char *key, const char **ve)
{
    const char *p = js_ws(obj, e);
    size_t kl = strlen(key);
    if (p >= e || *p != '{') return NULL;
    p = js_ws(p + 1, e);
    while (p < e && *p == '"') {
        const char *ks = p + 1, *kend = js_skip(p, e, 0), *v, *vend;
        if (!kend) return NULL;
        p = js_ws(kend, e);
        if (p >= e || *p != ':') return NULL;
        v = js_ws(p + 1, e);
        vend = js_skip(v, e, 0);
        if (!vend) return NULL;
        if ((size_t)(kend - 1 - ks) == kl && memcmp(ks, key, kl) == 0) {
            if (ve) *ve = vend;
            return v;
        }
        p = js_ws(vend, e);
        if (p < e && *p == ',') p = js_ws(p + 1, e);
    }
    return NULL;
}

int js_num(const char *v, const char *ve, double *out)
{
    char b[48];
    size_t l;
    if (!v || v >= ve) return 0;
    l = (size_t)(ve - v);
    if (l >= sizeof b || *v == '"' || *v == 'n' || *v == '{' || *v == '[') return 0;
    memcpy(b, v, l);
    b[l] = 0;
    *out = atof(b);
    return 1;
}

int js_str(const char *v, const char *ve, char *out, int cap)
{
    int o = 0;
    if (!v || v >= ve || *v != '"') return 0;
    for (v++; v < ve - 1 && o < cap - 1; v++) {
        if (*v == '\\' && v + 1 < ve - 1) {
            v++;
            out[o++] = *v == 'n' ? '\n' : *v;
            continue;
        }
        out[o++] = *v;
    }
    out[o] = 0;
    return 1;
}
const char *js_arr_first(const char *v, const char *ve)
{
    const char *p;
    if (!v || v >= ve || *v != '[') return NULL;
    p = js_ws(v + 1, ve);
    return (p < ve && *p != ']') ? p : NULL;
}

const char *js_arr_next(const char *el, const char *ve, const char **elend)
{
    const char *p = js_skip(el, ve, 0);
    if (elend) *elend = p;
    if (!p) return NULL;
    p = js_ws(p, ve);
    if (p < ve && *p == ',') return js_ws(p + 1, ve);
    return NULL;
}