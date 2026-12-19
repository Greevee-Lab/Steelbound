/* launcher_wpjson.c - W892 SHARE: .sbloadout.json lesen/schreiben (Beschreibung launcher_wpjson.h). ASCII-Quelltext. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stddef.h>
#include <string.h>

#include "launcher_wpjson.h"
#include "launcher_jdoc.h"
#include "loc_wpreset_file.h"
#include "loc_wpreset_names.h"

#define LWJ_MAXKEYS 64

static const char *const kErrKey[LWJ_E_N] = { "",
                                              "gui.wpx_err_io",
                                              "gui.wpx_err_big",
                                              "gui.wpx_err_json",
                                              "gui.wpx_err_notlo",
                                              "gui.wpx_err_newer",
                                              "gui.wpx_err_game",
                                              "gui.wpx_err_head",
                                              "gui.wpx_err_sets",
                                              "gui.wpx_err_set" };

const char *lwj_err_key(int rc)
{
    return rc > 0 && rc < LWJ_E_N ? kErrKey[rc] : kErrKey[LWJ_E_JSON];
}

const char *lwj_vt_name(int vt)
{
    return vt >= 0 && vt < LWP_NVTN ? k_lwp_vt[vt] : "";
}

const char *lwj_weapon_name(int sub, int id)
{
    if (id < 0 || id == LWP_NONE) return NULL;
    if (!sub) return id < LWP_NMAIN ? k_lwp_main[id] : NULL;
    return id < LWP_NSUB ? k_lwp_sub[id] : NULL;
}

/* ------------------------------------------------------------------ strenge Pruefung */
/* UTF-8 streng (keine Ueberlangen, keine Surrogate, <= U+10FFFF), wie Python bytes.decode("utf-8") */
static int utf8_ok(const unsigned char *s, size_t n)
{
    size_t i = 0;
    while (i < n) {
        const unsigned c = s[i];
        unsigned cp;
        int k, j;
        if (c < 0x80) {
            i++;
            continue;
        }
        if (c >= 0xC2 && c <= 0xDF) k = 1, cp = c & 0x1F;
        else if (c >= 0xE0 && c <= 0xEF) k = 2, cp = c & 0x0F;
        else if (c >= 0xF0 && c <= 0xF4) k = 3, cp = c & 0x07;
        else return 0;
        if (i + (size_t)k >= n) return 0;
        for (j = 1; j <= k; j++) {
            if ((s[i + j] & 0xC0) != 0x80) return 0;
            cp = (cp << 6) | (s[i + j] & 0x3Fu);
        }
        if ((k == 2 && cp < 0x800) || (k == 3 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            return 0;
        i += (size_t)k + 1;
    }
    return 1;
}

static int hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int hex4(const char *p, unsigned *v)
{
    int i;
    *v = 0;
    for (i = 0; i < 4; i++) {
        const int h = hexv(p[i]);
        if (h < 0) return 0;
        *v = (*v << 4) | (unsigned)h;
    }
    return 1;
}

static size_t put_cp(unsigned cp, char *out, size_t cap, size_t o) /* WTF-8 (einzelne Surrogate 3 Byte) */
{
    unsigned char b[4];
    int n, i;
    if (cp < 0x80) b[0] = (unsigned char)cp, n = 1;
    else if (cp < 0x800) b[0] = (unsigned char)(0xC0 | (cp >> 6)), b[1] = (unsigned char)(0x80 | (cp & 0x3F)), n = 2;
    else if (cp < 0x10000) {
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
    for (i = 0; i < n; i++, o++)
        if (out && o < cap) out[o] = (char)b[i];
    return o;
}

/* String-Token dekodieren (Rohtext zwischen den Anfuehrungszeichen). Rueckgabe Laenge, -1 = ungueltig (rohes
 * Steuerzeichen, falsches Escape). out darf NULL sein (nur pruefen); passt es nicht, wird abgeschnitten (Laenge
 * stimmt trotzdem). *sur = 1, wenn ein einzelnes Surrogat vorkommt. */
static long sdec(const jdoc_t *j, int tok, char *out, size_t cap, int *sur)
{
    const char *p = j->js + j->t[tok].start, *e = j->js + j->t[tok].end;
    size_t o = 0;
    if (sur) *sur = 0;
    while (p < e) {
        const unsigned char c = (unsigned char)*p;
        if (c < 0x20) return -1;
        if (c != '\\') {
            if (out && o < cap) out[o] = (char)c;
            o++;
            p++;
            continue;
        }
        if (p + 1 >= e) return -1;
        switch (p[1]) {
        case '"': case '\\': case '/':
            o = put_cp((unsigned char)p[1], out, cap, o);
            p += 2;
            break;
        case 'b': o = put_cp(8, out, cap, o), p += 2; break;
        case 'f': o = put_cp(12, out, cap, o), p += 2; break;
        case 'n': o = put_cp(10, out, cap, o), p += 2; break;
        case 'r': o = put_cp(13, out, cap, o), p += 2; break;
        case 't': o = put_cp(9, out, cap, o), p += 2; break;
        case 'u': {
            unsigned v, w;
            if (e - p < 6 || !hex4(p + 2, &v)) return -1;
            p += 6;
            if (v >= 0xD800 && v <= 0xDBFF && e - p >= 6 && p[0] == '\\' && p[1] == 'u' && hex4(p + 2, &w) &&
                w >= 0xDC00 && w <= 0xDFFF) {
                v = 0x10000 + ((v - 0xD800) << 10) + (w - 0xDC00);
                p += 6;
            } else if (v >= 0xD800 && v <= 0xDFFF && sur) {
                *sur = 1;
            }
            o = put_cp(v, out, cap, o);
            break;
        }
        default:
            return -1;
        }
    }
    if (out && cap) out[o < cap ? o : cap - 1] = 0;
    return (long)o;
}

/* Primitiv: null, true, false oder JSON-Zahl. *isint = Ganzzahl ohne Bruch/Exponent. */
static int prim_ok(const jdoc_t *j, int tok, int *isint)
{
    const char *p = j->js + j->t[tok].start, *e = j->js + j->t[tok].end;
    const size_t n = (size_t)(e - p);
    *isint = 0;
    if ((n == 4 && !memcmp(p, "null", 4)) || (n == 4 && !memcmp(p, "true", 4)) || (n == 5 && !memcmp(p, "false", 5)))
        return 1;
    if (p < e && *p == '-') p++;
    if (p >= e) return 0;
    if (*p == '0') p++;
    else if (*p >= '1' && *p <= '9') {
        while (p < e && *p >= '0' && *p <= '9') p++;
    } else return 0;
    *isint = p == e;
    if (p < e && *p == '.') {
        p++;
        if (p >= e || *p < '0' || *p > '9') return 0;
        while (p < e && *p >= '0' && *p <= '9') p++;
    }
    if (p < e && (*p == 'e' || *p == 'E')) {
        p++;
        if (p < e && (*p == '+' || *p == '-')) p++;
        if (p >= e || *p < '0' || *p > '9') return 0;
        while (p < e && *p >= '0' && *p <= '9') p++;
    }
    return p == e;
}

typedef struct {
    const jdoc_t *j;
    char *scratch; /* Rohlaenge + 1 */
    size_t scap;
} lwj_ctx;

/* Alle Token pruefen: Strings, Primitive, Objekte (<= 64 Schluessel, keine doppelten nach dem Dekodieren). */
static int doc_ok(lwj_ctx *c)
{
    const jdoc_t *j = c->j;
    int i;
    for (i = 0; i < j->n; i++) {
        int isint;
        if (j->t[i].type == JT_STR && sdec(j, i, NULL, 0, NULL) < 0) return 0;
        if (j->t[i].type == JT_PRIM && !prim_ok(j, i, &isint)) return 0;
        if (j->t[i].type == JT_OBJ) {
            int keys[LWJ_MAXKEYS], nk = 0, k, a, b;
            if (j->t[i].size > LWJ_MAXKEYS) return 0;
            for (k = i + 1, a = 0; a < j->t[i].size && k + 1 < j->n; a++) {
                keys[nk++] = k;
                k = jd_skip(j, k + 1);
            }
            /* Schluessel dekodiert vergleichen (Haelften des Puffers: zwei gleich lange Schluessel sind zusammen
             * hoechstens so lang wie die Datei, passen also je in eine Haelfte) */
            for (a = 0; a < nk; a++)
                for (b = a + 1; b < nk; b++) {
                    char *x = c->scratch, *y;
                    const size_t half = c->scap / 2;
                    long la = sdec(j, keys[a], x, half, NULL), lb;
                    y = c->scratch + half;
                    lb = sdec(j, keys[b], y, half, NULL);
                    if (la == lb && la >= 0 && memcmp(x, y, (size_t)la) == 0) return 0;
                }
        }
    }
    return 1;
}

/* Schluessel im Objekt (dekodiert verglichen), -1 = fehlt */
static int jget(lwj_ctx *c, int obj, const char *key)
{
    const jdoc_t *j = c->j;
    const size_t kl = strlen(key);
    int k, a;
    if (obj < 0 || obj >= j->n || j->t[obj].type != JT_OBJ) return -1;
    for (k = obj + 1, a = 0; a < j->t[obj].size && k + 1 < j->n; a++) {
        if (sdec(j, k, c->scratch, c->scap, NULL) == (long)kl && memcmp(c->scratch, key, kl) == 0) return k + 1;
        k = jd_skip(j, k + 1);
    }
    return -1;
}

/* String-Wert in out (dekodiert, ohne eingebettete NUL). 1 = String und passt, 0 = sonst. */
static int jstr(lwj_ctx *c, int tok, char *out, size_t cap, int *sur)
{
    long n;
    if (tok < 0 || c->j->t[tok].type != JT_STR) return 0;
    n = sdec(c->j, tok, out, cap, sur);
    return n >= 0 && (size_t)n < cap && memchr(out, 0, (size_t)n) == NULL;
}

static int jnull(lwj_ctx *c, int tok)
{
    return tok >= 0 && c->j->t[tok].type == JT_PRIM && c->j->t[tok].end - c->j->t[tok].start == 4 &&
           !memcmp(c->j->js + c->j->t[tok].start, "null", 4);
}

/* Ganzzahl (hoechstens 9 Ziffern). 1 = ja. */
static int jint(lwj_ctx *c, int tok, long *v)
{
    int isint;
    const char *p;
    int n;
    if (tok < 0 || c->j->t[tok].type != JT_PRIM || !prim_ok(c->j, tok, &isint) || !isint) return 0;
    p = c->j->js + c->j->t[tok].start;
    n = c->j->t[tok].end - c->j->t[tok].start;
    if (n > 10 || (n == 10 && *p != '-')) {
        *v = 0x7FFFFFFF; /* grosse Zahl: passt zu nichts */
        return 1;
    }
    *v = strtol(p, NULL, 10);
    return 1;
}

static int alow_eq(const char *a, const char *b) /* nur ASCII, gross/klein egal */
{
    const unsigned char *s = (const unsigned char *)a;
    for (; *s; s++)
        if (*s >= 0x80) return 0;
    return _stricmp(a, b) == 0;
}

static int fail(lwj_doc_t *d, int rc, int set, const char *fmt, ...)
{
    char det[200];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf_s(det, sizeof det, _TRUNCATE, fmt, ap);
    va_end(ap);
    memset(d, 0, sizeof *d);
    d->err_set = set;
    strcpy_s(d->detail, sizeof d->detail, det);
    /* Dateitext (Namen im Detail) nie als Steuer-/Richtungszeichen anzeigen: alle Programmtexte und Spielnamen sind
     * ASCII, also kommt jedes Byte >= 0x80 aus der Datei -> '?' (auch kein halbes UTF-8-Zeichen nach %.40s) */
    for (set = 0; d->detail[set]; set++)
        if ((unsigned char)d->detail[set] < 0x20 || (unsigned char)d->detail[set] >= 0x7F) d->detail[set] = '?';
    return rc;
}

static const char *const kSlot[6] = { "M1", "M2", "M3", "S1", "S2", "S3" };

/* Waffenname -> ID innerhalb der Liste des VT. 1 = ok, sonst Grund in why. */
static int resolve(const lwp_vt *v, int slot, lwj_ctx *c, int tok, uint8_t *w, char *why, size_t wcap)
{
    char nm[64];
    const int b = slot < 3 ? 0 : 1;
    const int nl = b ? LWP_NSUB : LWP_NMAIN;
    int i, cand = -1, nin = 0, known = 0;
    if (jnull(c, tok)) {
        *w = LWP_NONE;
        return 1;
    }
    if (!jstr(c, tok, nm, sizeof nm, NULL)) {
        _snprintf_s(why, wcap, _TRUNCATE, "%s: name expected", kSlot[slot]);
        return 0;
    }
    for (i = 0; i < nl; i++) {
        if (!alow_eq(nm, b ? k_lwp_sub[i] : k_lwp_main[i])) continue;
        known = 1;
        if (lwp_index(v->list[b], v->n[b], (uint8_t)i) >= 0) {
            nin++;
            cand = i;
        }
    }
    if (!known) _snprintf_s(why, wcap, _TRUNCATE, "%s: unknown weapon \"%.40s\"", kSlot[slot], nm);
    else if (nin == 0) _snprintf_s(why, wcap, _TRUNCATE, "%s: %s is not available for this VT", kSlot[slot], nm);
    else if (nin > 1) _snprintf_s(why, wcap, _TRUNCATE, "%s: %s is ambiguous", kSlot[slot], nm);
    else {
        *w = (uint8_t)cand;
        return 1;
    }
    return 0;
}

/* *_id-Liste gegen die aufgeloesten IDs (null = leer = 0xFF) */
static int ids_match(lwj_ctx *c, int arr, const uint8_t *w)
{
    int k, i;
    if (arr < 0 || c->j->t[arr].type != JT_ARR || c->j->t[arr].size != 3) return 0;
    for (i = 0, k = arr + 1; i < 3; i++, k = jd_skip(c->j, k)) {
        long v;
        if (jnull(c, k)) v = LWP_NONE;
        else if (!jint(c, k, &v)) return 0;
        if (v != w[i]) return 0;
    }
    return 1;
}

/* Kopf-String: fehlt/null -> 0 (leer), ungueltig -> -1 */
/* Zeichenregel der Kopf-Felder (gueltiges UTF-8 vorausgesetzt; 0xC2/0xE2 stehen nur am Zeichenanfang). Abgelehnt: C0,
 * DEL nicht (wie Werkzeug), C1 U+0080-009F, U+200B-200F (Nullbreite/Richtung), U+2028-202E (Zeilen-/Absatztrenner,
 * Bidi), U+2066-2069 (Bidi-Isolate); Nachtrag 3 zusaetzlich U+00AD (weiches Trennzeichen), U+061C (arabische
 * Richtungsmarke), U+2060-2064 (Wortverbinder/unsichtbare Operatoren), U+FEFF (BOM/Nullbreite) - sonst taeuscht ein
 * Name in Vorschau/Karte etwas anderes vor. Gilt auch fuer den Pack-Ersteller (lwj_head_ok). */
static int head_chars_ok(const char *s)
{
    int i;
    for (i = 0; s[i]; i++) {
        const unsigned char *u = (const unsigned char *)s + i;
        if (u[0] < 0x20) return 0;
        if (u[0] == 0xC2 && u[1] >= 0x80 && u[1] <= 0x9F) return 0;
        if (u[0] == 0xE2 && u[1] == 0x80 && ((u[2] >= 0x8B && u[2] <= 0x8F) || (u[2] >= 0xA8 && u[2] <= 0xAE))) return 0;
        if (u[0] == 0xE2 && u[1] == 0x81 && ((u[2] >= 0xA0 && u[2] <= 0xA4) || (u[2] >= 0xA6 && u[2] <= 0xA9))) return 0;
        if (u[0] == 0xC2 && u[1] == 0xAD) return 0;
        if (u[0] == 0xD8 && u[1] == 0x9C) return 0;
        if (u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF) return 0;
    }
    return 1;
}

static int head_str(lwj_ctx *c, int obj, const char *key, char *out, size_t cap, size_t limit)
{
    const int t = jget(c, obj, key);
    int sur;
    out[0] = 0;
    if (t < 0 || jnull(c, t)) return 0;
    if (!jstr(c, t, out, cap, &sur) || sur || strlen(out) > limit) return -1;
    return head_chars_ok(out) ? 1 : -1;
}

static int set_parse(lwj_ctx *c, int s, lwp_entry *e, int *unknown, char *why, size_t wcap)
{
    static const char *const kKnown[] = { "vt", "type", "main", "sub", "tank", "vt_id", "main_id", "sub_id" };
    const jdoc_t *j = c->j;
    char vn[64], tn[16], ty[8];
    lwp_vt v;
    int vt = -1, i, k, a, t;
    uint16_t idx[6], ti;
    if (j->t[s].type != JT_OBJ) return _snprintf_s(why, wcap, _TRUNCATE, "object expected"), 0;
    if (jstr(c, jget(c, s, "vt"), vn, sizeof vn, NULL))
        for (i = 0; i < LWP_NVTN; i++)
            if (k_lwp_vt[i][0] && alow_eq(vn, k_lwp_vt[i])) vt = i;
    if (vt < 0) return _snprintf_s(why, wcap, _TRUNCATE, "unknown VT"), 0;
    e->vt = (uint8_t)vt;
    if (!lwp_vt_from_rom(vt, &v)) return _snprintf_s(why, wcap, _TRUNCATE, "%s has no weapon lists", k_lwp_vt[vt]), 0;
    if (!jstr(c, jget(c, s, "type"), ty, sizeof ty, NULL) || strlen(ty) != 1 ||
        !((ty[0] >= 'A' && ty[0] <= 'C') || (ty[0] >= 'a' && ty[0] <= 'c')))
        return _snprintf_s(why, wcap, _TRUNCATE, "%s: type must be A, B or C", k_lwp_vt[vt]), 0;
    e->type = (uint8_t)((ty[0] | 0x20) - 'a');
    for (a = 0; a < 2; a++) {
        const int arr = jget(c, s, a ? "sub" : "main");
        if (arr < 0 || j->t[arr].type != JT_ARR || j->t[arr].size != 3)
            return _snprintf_s(why, wcap, _TRUNCATE, "%s TYPE %c: %s: list of 3 expected", k_lwp_vt[vt], 'A' + e->type,
                               a ? "sub" : "main"), 0;
        for (i = 0, k = arr + 1; i < 3; i++, k = jd_skip(j, k)) {
            char r[120];
            if (!resolve(&v, a * 3 + i, c, k, &e->w[a * 3 + i], r, sizeof r))
                return _snprintf_s(why, wcap, _TRUNCATE, "%s TYPE %c: %s", k_lwp_vt[vt], 'A' + e->type, r), 0;
        }
    }
    t = -1;
    if (jstr(c, jget(c, s, "tank"), tn, sizeof tn, NULL))
        for (i = 0; i < 3; i++)
            if (alow_eq(tn, k_lwp_tank[i])) t = i;
    if (t < 0)
        return _snprintf_s(why, wcap, _TRUNCATE, "%s TYPE %c: tank must be subtank1, subtank2 or none", k_lwp_vt[vt],
                           'A' + e->type), 0;
    e->tank = k_lwp_tank_val[t];
    if ((k = jget(c, s, "vt_id")) >= 0) {
        long x;
        if (!jint(c, k, &x) || x != vt)
            return _snprintf_s(why, wcap, _TRUNCATE, "%s TYPE %c: vt_id does not match the name", k_lwp_vt[vt],
                               'A' + e->type), 0;
    }
    for (a = 0; a < 2; a++)
        if ((k = jget(c, s, a ? "sub_id" : "main_id")) >= 0 && !ids_match(c, k, e->w + a * 3))
            return _snprintf_s(why, wcap, _TRUNCATE, "%s TYPE %c: %s does not match the names", k_lwp_vt[vt],
                               'A' + e->type, a ? "sub_id" : "main_id"), 0;
    for (a = 0, k = s + 1; a < j->t[s].size && k + 1 < j->n; a++, k = jd_skip(j, k + 1)) {
        int known = 0;
        for (i = 0; i < (int)(sizeof kKnown / sizeof kKnown[0]); i++) {
            const size_t kl = strlen(kKnown[i]);
            if (sdec(j, k, c->scratch, c->scap, NULL) == (long)kl && !memcmp(c->scratch, kKnown[i], kl)) known = 1;
        }
        *unknown += !known;
    }
    if (!lwp_build(e, &v, idx, &ti, NULL, 0)) {
        /* Grund wie das Werkzeug (check_set) */
        for (i = 0; i < 6; i++) {
            const int b = i < 3 ? 0 : 1;
            if (v.fixed[i] && e->w[i] != v.factory[i])
                return _snprintf_s(why, wcap, _TRUNCATE, "%s TYPE %c: %s is fixed to %s", k_lwp_vt[vt], 'A' + e->type,
                                   kSlot[i], lwj_weapon_name(b, v.factory[i]) ? lwj_weapon_name(b, v.factory[i])
                                                                              : "(empty)"), 0;
            if ((i == 0 || i == 3) && e->w[i] == LWP_NONE)
                return _snprintf_s(why, wcap, _TRUNCATE, "%s TYPE %c: %s empty (slot 1 is required)", k_lwp_vt[vt],
                                   'A' + e->type, kSlot[i]), 0;
        }
        return _snprintf_s(why, wcap, _TRUNCATE, "%s TYPE %c: set not allowed by the game", k_lwp_vt[vt],
                           'A' + e->type), 0;
    }
    return 1;
}

int lwj_parse(const char *buf, size_t len, lwj_doc_t *d)
{
    static const char *const kTop[] = { "format", "version", "game", "name", "author", "mod_version", "description",
                                        "credits", "links", "sets" };
    jdoc_t j;
    lwj_ctx c;
    char tmp[64];
    int rc = LWJ_OK, i, k, a, sets, links;
    long ver;
    size_t p = 0;
    memset(d, 0, sizeof *d);
    d->err_set = -1;
    if (!buf) return fail(d, LWJ_E_IO, -1, "no data");
    if (len > LWJ_MAX_BYTES) return fail(d, LWJ_E_TOOBIG, -1, "more than %d bytes", LWJ_MAX_BYTES);
    if (len >= 3 && !memcmp(buf, "\xEF\xBB\xBF", 3)) p = 3;
    if (!utf8_ok((const unsigned char *)buf + p, len - p)) return fail(d, LWJ_E_JSON, -1, "not UTF-8");
    if (!jd_parse(&j, buf + p, len - p)) return fail(d, LWJ_E_JSON, -1, "not JSON");
    for (k = j.t[0].end; k < j.len; k++)
        if (j.js[k] != ' ' && j.js[k] != '\t' && j.js[k] != '\r' && j.js[k] != '\n') break;
    c.j = &j;
    c.scap = len - p + 2;
    c.scratch = (char *)malloc(c.scap);
    if (!c.scratch) {
        jd_free(&j);
        return fail(d, LWJ_E_IO, -1, "out of memory");
    }
    if (k < j.len || !doc_ok(&c)) {
        rc = fail(d, LWJ_E_JSON, -1, "not JSON");
        goto out;
    }
    if (j.t[0].type != JT_OBJ || !jstr(&c, jget(&c, 0, "format"), tmp, sizeof tmp, NULL) || strcmp(tmp, LWJ_FORMAT)) {
        rc = fail(d, LWJ_E_NOTLO, -1, "format");
        goto out;
    }
    if (!jint(&c, jget(&c, 0, "version"), &ver) || ver < 1) {
        rc = fail(d, LWJ_E_NOTLO, -1, "version missing");
        goto out;
    }
    if (ver > LWJ_VERSION) {
        rc = fail(d, LWJ_E_NEWER, -1, "version %ld", ver);
        goto out;
    }
    if (!jstr(&c, jget(&c, 0, "game"), tmp, sizeof tmp, NULL) || strcmp(tmp, "loc")) {
        rc = fail(d, LWJ_E_GAME, -1, "game");
        goto out;
    }
    {
        static const struct {
            const char *key;
            size_t off, cap, limit;
        } kHead[] = { { "name", offsetof(lwj_doc_t, name), 96, 80 }, { "author", offsetof(lwj_doc_t, author), 96, 80 },
                      { "description", offsetof(lwj_doc_t, desc), 1024, 1000 },
                      { "credits", offsetof(lwj_doc_t, credits), 512, 500 } };
        for (i = 0; i < 4; i++) {
            char *o = (char *)d + kHead[i].off;
            const int r = head_str(&c, 0, kHead[i].key, o, kHead[i].cap, kHead[i].limit);
            int sp = 1;
            for (a = 0; i == 0 && r > 0 && o[a]; a++) sp &= o[a] == ' ';
            if (r < 0 || (i == 0 && (r == 0 || sp))) {
                rc = fail(d, LWJ_E_HEAD, -1, "%s %s", kHead[i].key, r < 0 ? "invalid" : "missing");
                goto out;
            }
        }
    }
    { /* W895: optional "mod_version" (Version des Mods), <= 32 Byte druckbares ASCII - wie das Werkzeug */
        const int mv = jget(&c, 0, "mod_version");
        int sur = 0;
        if (mv >= 0 && !jnull(&c, mv)) {
            int ok = jstr(&c, mv, d->mod_version, sizeof d->mod_version, &sur) && !sur &&
                     strlen(d->mod_version) <= LWJ_MODVER_MAX;
            for (a = 0; ok && d->mod_version[a]; a++)
                ok = (unsigned char)d->mod_version[a] >= 0x20 && (unsigned char)d->mod_version[a] < 0x7F;
            if (!ok) {
                rc = fail(d, LWJ_E_HEAD, -1, "mod_version invalid");
                goto out;
            }
        }
    }
    links = jget(&c, 0, "links");
    if (links >= 0 && jnull(&c, links)) {
        /* null = keine Links (wie das Werkzeug) */
    } else if (links >= 0 && j.t[links].type != JT_OBJ) {
        d->unknown++;
    } else if (links >= 0) {
        for (a = 0, k = links + 1; a < j.t[links].size && k + 1 < j.n; a++, k = jd_skip(&j, k + 1)) {
            char u[64];
            int ok = sdec(&j, k, c.scratch, c.scap, NULL) == 10 && !memcmp(c.scratch, "gamebanana", 10) &&
                     jstr(&c, k + 1, u, sizeof u, NULL) && !strncmp(u, "https://gamebanana.com/mods/", 28);
            if (ok) {
                const size_t nd = strlen(u + 28);
                size_t q;
                ok = nd >= 1 && nd <= 9;
                for (q = 28; ok && u[q]; q++) ok = u[q] >= '0' && u[q] <= '9';
            }
            if (ok) strcpy_s(d->gb, sizeof d->gb, u);
            else d->unknown++;
        }
    }
    for (a = 0, k = 1; a < j.t[0].size && k + 1 < j.n; a++, k = jd_skip(&j, k + 1)) {
        int known = 0;
        for (i = 0; i < (int)(sizeof kTop / sizeof kTop[0]); i++) {
            const size_t kl = strlen(kTop[i]);
            if (sdec(&j, k, c.scratch, c.scap, NULL) == (long)kl && !memcmp(c.scratch, kTop[i], kl)) known = 1;
        }
        d->unknown += !known;
    }
    sets = jget(&c, 0, "sets");
    if (sets < 0 || j.t[sets].type != JT_ARR || j.t[sets].size == 0 || j.t[sets].size > LWJ_MAXSETS) {
        rc = fail(d, LWJ_E_SETS, -1, sets >= 0 && j.t[sets].type == JT_ARR && j.t[sets].size ? "too many sets"
                                                                                                : "no sets");
        goto out;
    }
    for (a = 0, k = sets + 1; a < j.t[sets].size; a++, k = jd_skip(&j, k)) {
        char why[160];
        lwp_entry e;
        memset(&e, 0, sizeof e);
        if (!set_parse(&c, k, &e, &d->unknown, why, sizeof why)) {
            rc = fail(d, LWJ_E_SET, a, "set %d: %s", a + 1, why);
            goto out;
        }
        for (i = 0; i < d->n; i++)
            if (d->e[i].vt == e.vt && d->e[i].type == e.type) {
                rc = fail(d, LWJ_E_SET, a, "set %d: %s TYPE %c twice", a + 1, k_lwp_vt[e.vt], 'A' + e.type);
                goto out;
            }
        d->e[d->n++] = e;
    }
out:
    free(c.scratch);
    jd_free(&j);
    return rc;
}

int lwj_read_file(const wchar_t *path, lwj_doc_t *d)
{
    HANDLE h;
    LARGE_INTEGER sz;
    DWORD got = 0;
    char *buf;
    int rc;
    memset(d, 0, sizeof *d);
    d->err_set = -1;
    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return fail(d, LWJ_E_IO, -1, "cannot open");
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0) {
        CloseHandle(h);
        return fail(d, LWJ_E_IO, -1, "cannot read");
    }
    if (sz.QuadPart > LWJ_MAX_BYTES) {
        CloseHandle(h);
        return fail(d, LWJ_E_TOOBIG, -1, "more than %d bytes", LWJ_MAX_BYTES);
    }
    buf = (char *)malloc((size_t)sz.QuadPart + 1);
    if (!buf || !ReadFile(h, buf, (DWORD)sz.QuadPart, &got, NULL) || got != (DWORD)sz.QuadPart) {
        CloseHandle(h);
        free(buf);
        return fail(d, LWJ_E_IO, -1, "cannot read");
    }
    CloseHandle(h);
    rc = lwj_parse(buf, got, d);
    free(buf);
    return rc;
}

/* ------------------------------------------------------------------ Schreiben */
typedef struct {
    char *p;
    size_t cap, n;
    int over;
} wbuf;

static void wb_put(wbuf *b, const char *s, size_t n)
{
    if (b->n + n >= b->cap) {
        b->over = 1;
        return;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}

static void wb_s(wbuf *b, const char *s)
{
    wb_put(b, s, strlen(s));
}

/* JSON-String wie Python json.dumps(ensure_ascii=True): \" \\ \n \r \t \b \f, sonst ausserhalb 0x20..0x7E \u00xx
 * (Kleinbuchstaben), Nicht-ASCII als \uXXXX bzw. Surrogatpaar. Eingabe: gueltiges UTF-8. */
static void wb_js(wbuf *b, const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    char t[16];
    wb_s(b, "\"");
    while (*p) {
        unsigned cp = *p;
        int k = 0, i;
        if (cp >= 0xF0) k = 3, cp &= 0x07;
        else if (cp >= 0xE0) k = 2, cp &= 0x0F;
        else if (cp >= 0xC0) k = 1, cp &= 0x1F;
        for (i = 1; i <= k && p[i]; i++) cp = (cp << 6) | (p[i] & 0x3Fu);
        p += i;
        if (cp == '"') wb_s(b, "\\\"");
        else if (cp == '\\') wb_s(b, "\\\\");
        else if (cp == '\n') wb_s(b, "\\n");
        else if (cp == '\r') wb_s(b, "\\r");
        else if (cp == '\t') wb_s(b, "\\t");
        else if (cp == 8) wb_s(b, "\\b");
        else if (cp == 12) wb_s(b, "\\f");
        else if (cp >= 0x20 && cp < 0x7F) {
            t[0] = (char)cp;
            wb_put(b, t, 1);
        } else if (cp < 0x10000) {
            _snprintf_s(t, sizeof t, _TRUNCATE, "\\u%04x", cp);
            wb_s(b, t);
        } else {
            cp -= 0x10000;
            _snprintf_s(t, sizeof t, _TRUNCATE, "\\u%04x\\u%04x", 0xD800 + (cp >> 10), 0xDC00 + (cp & 0x3FF));
            wb_s(b, t);
        }
    }
    wb_s(b, "\"");
}

static void wb_names(wbuf *b, const uint8_t *w, int sub)
{
    int i;
    wb_s(b, "[");
    for (i = 0; i < 3; i++) {
        const char *n = lwj_weapon_name(sub, w[i]);
        if (i) wb_s(b, ", ");
        if (n) wb_js(b, n);
        else wb_s(b, "null");
    }
    wb_s(b, "]");
}

int lwj_build(const lwj_doc_t *d, char *out, size_t cap)
{
    wbuf b;
    int i, t;
    if (!out || cap < 2 || !d->name[0] || d->n <= 0 || d->n > LWJ_MAXSETS) return -1;
    b.p = out;
    b.cap = cap;
    b.n = 0;
    b.over = 0;
    out[0] = 0;
    wb_s(&b, "{\n  \"format\": \"" LWJ_FORMAT "\",\n  \"version\": 1,\n  \"game\": \"loc\",\n  \"name\": ");
    wb_js(&b, d->name);
    wb_s(&b, ",\n  \"author\": ");
    wb_js(&b, d->author);
    if (d->mod_version[0]) { /* W895 */
        wb_s(&b, ",\n  \"mod_version\": ");
        wb_js(&b, d->mod_version);
    }
    if (d->desc[0]) {
        wb_s(&b, ",\n  \"description\": ");
        wb_js(&b, d->desc);
    }
    if (d->credits[0]) {
        wb_s(&b, ",\n  \"credits\": ");
        wb_js(&b, d->credits);
    }
    if (d->gb[0]) {
        wb_s(&b, ",\n  \"links\": {\"gamebanana\": ");
        wb_js(&b, d->gb);
        wb_s(&b, "}");
    }
    wb_s(&b, ",\n  \"sets\": [\n");
    for (i = 0; i < d->n; i++) {
        const lwp_entry *e = &d->e[i];
        char ty[2] = { (char)('A' + (e->type < 3 ? e->type : 0)), 0 };
        if (e->vt >= LWP_NVTN || !k_lwp_vt[e->vt][0] || e->type > 2) return -1;
        wb_s(&b, "    {\"vt\": ");
        wb_js(&b, k_lwp_vt[e->vt]);
        wb_s(&b, ", \"type\": ");
        wb_js(&b, ty);
        wb_s(&b, ", \"main\": ");
        wb_names(&b, e->w, 0);
        wb_s(&b, ", \"sub\": ");
        wb_names(&b, e->w + 3, 1);
        wb_s(&b, ", \"tank\": ");
        for (t = 0; t < 3 && k_lwp_tank_val[t] != e->tank; t++) {
        }
        if (t >= 3) return -1;
        wb_js(&b, k_lwp_tank[t]);
        wb_s(&b, i + 1 < d->n ? "},\n" : "}\n");
    }
    wb_s(&b, "  ]\n}\n");
    return b.over ? -1 : (int)b.n;
}

int lwj_write_atomic(const wchar_t *path, const void *buf, size_t n)
{
    wchar_t t[1100];
    HANDLE h;
    DWORD put = 0;
    int ok;
    if (n > 0x7FFFFFFF || _snwprintf_s(t, 1100, _TRUNCATE, L"%s.w892tmp", path) < 0) return -1;
    h = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    ok = WriteFile(h, buf, (DWORD)n, &put, NULL) && put == (DWORD)n && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok || !MoveFileExW(t, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(t);
        return -1;
    }
    return 0;
}

int lwj_write_file(const wchar_t *path, const lwj_doc_t *d)
{
    static char buf[LWJ_MAX_BYTES];
    const int n = lwj_build(d, buf, sizeof buf);
    return n < 0 ? -1 : lwj_write_atomic(path, buf, (size_t)n);
}

void lwj_set_community(lwj_doc_t *d)
{
    strcpy_s(d->name, sizeof d->name, LWJ_COMM_NAME);
    strcpy_s(d->author, sizeof d->author, LWJ_COMM_AUTHOR);
    strcpy_s(d->desc, sizeof d->desc, LWJ_COMM_DESC);
    strcpy_s(d->credits, sizeof d->credits, LWJ_COMM_CREDITS);
    strcpy_s(d->mod_version, sizeof d->mod_version, LWJ_COMM_VERSION);
    d->gb[0] = 0;
}

/* Kopfkommentar ohne Zeilenumbrueche/Steuerzeichen (Namen sind geprueft, trotzdem absichern) */
static void tt_clean(char *s)
{
    for (; *s; s++)
        if ((unsigned char)*s < 0x20) *s = ' ';
}

/* Kommentar-Inhalt auf LWJ_TT_HEAD Byte kuerzen (UTF-8-Grenze), wie loadout_json.py table_text: jede Zeile der
 * aktiven Tabelle bleibt weit unter den 255 Byte, die Client/Launcher je Zeile lesen (lwp_read_line). */
static void tt_cut(char *s)
{
    size_t n = strlen(s);
    if (n <= LWJ_TT_HEAD) return;
    n = LWJ_TT_HEAD;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    s[n] = 0;
}

int lwj_table_text(const lwj_doc_t *d, char *out, size_t cap)
{
    char h1[700], h2[200];
    size_t o;
    int i, n;
    if (d->credits[0]) strcpy_s(h1, sizeof h1, d->credits);
    else _snprintf_s(h1, sizeof h1, _TRUNCATE, "%s by %s", d->name, d->author[0] ? d->author : "unknown");
    _snprintf_s(h2, sizeof h2, _TRUNCATE, "%s", d->name);
    tt_clean(h1);
    tt_clean(h2);
    tt_cut(h1);
    tt_cut(h2);
    n = _snprintf_s(out, cap, _TRUNCATE,
                    "# %s\n# Format: VT Type M1 M2 M3 S1 S2 S3 Tank (weapon IDs hex, FF = empty; tank 0 = 1 subtank, "
                    "1 = 2, FF = none).\n# Converted from %s by the Steelbound launcher (W892).\n",
                    h1, h2);
    if (n < 0) return -1;
    o = (size_t)n;
    for (i = 0; i < d->n; i++) {
        const lwp_entry *e = &d->e[i];
        n = _snprintf_s(out + o, cap - o, _TRUNCATE, "%d %c %02X %02X %02X %02X %02X %02X %02X\n", e->vt, 'A' + e->type,
                        e->w[0], e->w[1], e->w[2], e->w[3], e->w[4], e->w[5], e->tank);
        if (n < 0) return -1;
        o += (size_t)n;
    }
    return (int)o;
}

void lwj_compare(const lwp_entry *imp, int ni, const lwp_entry *act, int na, lwj_cmp_t *c)
{
    int i, k, vt, t;
    memset(c, 0, sizeof *c);
    c->sets = ni;
    for (i = 0; i < ni; i++) {
        int same = 0;
        for (k = 0; k < na; k++)
            if (act[k].vt == imp[i].vt && act[k].type == imp[i].type)
                same = !memcmp(act[k].w, imp[i].w, 6) && act[k].tank == imp[i].tank;
        if (same) c->same++;
        else c->differ++;
    }
    for (vt = 0; vt < 32; vt++) {
        lwp_vt v;
        if (!lwp_vt_from_rom(vt, &v)) continue;
        for (t = 0; t < 3; t++) {
            int in = 0;
            for (i = 0; i < ni; i++) in |= imp[i].vt == vt && imp[i].type == t;
            c->absent += !in;
        }
    }
}

/* ------------------------------------------------------------------ Nachtrag 2: Auswahl, Zusammenfuehren, Pack */
/* ------------------------------------------------------------------ W894: strenger Leser fuer eigene kleine Dateien */
int lwj_sdoc_open(lwj_sdoc_t *s, const char *buf, size_t len, size_t max)
{
    jdoc_t *j;
    lwj_ctx c;
    size_t p = 0;
    int k;
    memset(s, 0, sizeof *s);
    if (!buf || len > max || len > LWJ_MAX_BYTES) return 0;
    if (len >= 3 && !memcmp(buf, "\xEF\xBB\xBF", 3)) p = 3;
    if (!utf8_ok((const unsigned char *)buf + p, len - p)) return 0;
    j = (jdoc_t *)calloc(1, sizeof *j);
    if (!j) return 0;
    if (!jd_parse(j, buf + p, len - p)) {
        free(j);
        return 0;
    }
    for (k = j->t[0].end; k < j->len; k++)
        if (j->js[k] != ' ' && j->js[k] != '\t' && j->js[k] != '\r' && j->js[k] != '\n') break;
    c.j = j;
    c.scap = len - p + 2;
    c.scratch = (char *)malloc(c.scap);
    if (!c.scratch || k < j->len || j->t[0].type != JT_OBJ || !doc_ok(&c)) {
        free(c.scratch);
        jd_free(j);
        free(j);
        return 0;
    }
    s->j = j;
    s->scratch = c.scratch;
    s->scap = c.scap;
    return 1;
}

void lwj_sdoc_close(lwj_sdoc_t *s)
{
    if (s->j) {
        jd_free((jdoc_t *)s->j);
        free(s->j);
    }
    free(s->scratch);
    memset(s, 0, sizeof *s);
}

static lwj_ctx sdoc_ctx(lwj_sdoc_t *s)
{
    lwj_ctx c;
    c.j = (const jdoc_t *)s->j;
    c.scratch = s->scratch;
    c.scap = s->scap;
    return c;
}

int lwj_sdoc_get(lwj_sdoc_t *s, int obj, const char *key)
{
    lwj_ctx c;
    if (!s->j) return -1;
    c = sdoc_ctx(s);
    return jget(&c, obj, key);
}

int lwj_sdoc_is_obj(lwj_sdoc_t *s, int tok)
{
    const jdoc_t *j = (const jdoc_t *)s->j;
    return j && tok >= 0 && tok < j->n && j->t[tok].type == JT_OBJ;
}

int lwj_sdoc_str(lwj_sdoc_t *s, int tok, char *out, size_t cap)
{
    lwj_ctx c;
    int sur = 0;
    if (!s->j || !cap) return 0;
    out[0] = 0;
    c = sdoc_ctx(s);
    if (!jstr(&c, tok, out, cap, &sur) || sur) {
        out[0] = 0;
        return 0;
    }
    return 1;
}

int lwj_sdoc_ll(lwj_sdoc_t *s, int tok, long long *v)
{
    const jdoc_t *j = (const jdoc_t *)s->j;
    int isint, n;
    char t[24];
    *v = 0;
    if (!j || tok < 0 || tok >= j->n || j->t[tok].type != JT_PRIM || !prim_ok(j, tok, &isint) || !isint) return 0;
    n = j->t[tok].end - j->t[tok].start;
    if (n <= 0 || n > 15) return 0;
    memcpy(t, j->js + j->t[tok].start, (size_t)n);
    t[n] = 0;
    *v = _strtoi64(t, NULL, 10);
    return 1;
}

int lwj_sdoc_unknown(lwj_sdoc_t *s, int obj, const char *const *known, int nknown)
{
    const jdoc_t *j = (const jdoc_t *)s->j;
    int a, k, i, u = 0;
    if (!j || obj < 0 || obj >= j->n || j->t[obj].type != JT_OBJ) return 0;
    for (a = 0, k = obj + 1; a < j->t[obj].size && k + 1 < j->n; a++, k = jd_skip(j, k + 1)) {
        int hit = 0;
        const long l = sdec(j, k, s->scratch, s->scap, NULL);
        for (i = 0; i < nknown && !hit; i++)
            hit = l == (long)strlen(known[i]) && !memcmp(s->scratch, known[i], (size_t)l);
        u += !hit;
    }
    return u;
}

int lwj_sdoc_bool(lwj_sdoc_t *s, int tok, int *v)
{
    const jdoc_t *j = (const jdoc_t *)s->j;
    int n;
    *v = 0;
    if (!j || tok < 0 || tok >= j->n || j->t[tok].type != JT_PRIM) return 0;
    n = j->t[tok].end - j->t[tok].start;
    if (n == 4 && !memcmp(j->js + j->t[tok].start, "true", 4)) {
        *v = 1;
        return 1;
    }
    return n == 5 && !memcmp(j->js + j->t[tok].start, "false", 5);
}

int lwj_sdoc_item(lwj_sdoc_t *s, int arr, int idx)
{
    return s->j && idx >= 0 ? jd_item((const jdoc_t *)s->j, arr, idx) : -1;
}

int lwj_text_ok(const char *s, size_t limit)
{
    size_t n;
    if (!s) return 0;
    n = strlen(s);
    return n <= limit && utf8_ok((const unsigned char *)s, n) && head_chars_ok(s);
}

/* ------------------------------------------------------------------ W897 HANGAR: weitere Zugriffe (.sbcolors.json) */
int lwj_sdoc_arr(lwj_sdoc_t *s, int tok)
{
    const jdoc_t *j = (const jdoc_t *)s->j;
    return j && tok >= 0 && tok < j->n && j->t[tok].type == JT_ARR ? j->t[tok].size : -1;
}

int lwj_sdoc_first(lwj_sdoc_t *s, int tok)
{
    const jdoc_t *j = (const jdoc_t *)s->j;
    if (!j || tok < 0 || tok >= j->n || (j->t[tok].type != JT_ARR && j->t[tok].type != JT_OBJ) || j->t[tok].size < 1 ||
        tok + 1 >= j->n)
        return -1;
    return tok + 1;
}

int lwj_sdoc_next(lwj_sdoc_t *s, int tok)
{
    const jdoc_t *j = (const jdoc_t *)s->j;
    if (!j || tok < 0 || tok >= j->n) return -1;
    return jd_skip(j, tok);
}

int lwj_sdoc_nmem(lwj_sdoc_t *s, int obj)
{
    const jdoc_t *j = (const jdoc_t *)s->j;
    return j && obj >= 0 && obj < j->n && j->t[obj].type == JT_OBJ ? j->t[obj].size : -1;
}

int lwj_sdoc_is_null(lwj_sdoc_t *s, int tok)
{
    lwj_ctx c;
    if (!s->j || tok < 0 || tok >= ((const jdoc_t *)s->j)->n) return 0;
    c = sdoc_ctx(s);
    return jnull(&c, tok);
}

int lwj_sdoc_keystr(lwj_sdoc_t *s, int k, char *out, size_t cap)
{
    return lwj_sdoc_str(s, k, out, cap);
}

int lwj_sdoc_head(lwj_sdoc_t *s, int obj, const char *key, char *out, size_t cap, size_t limit)
{
    lwj_ctx c;
    if (!s->j || !cap) return -1;
    c = sdoc_ctx(s);
    return head_str(&c, obj, key, out, cap, limit);
}

int lwj_sdoc_links(lwj_sdoc_t *s, char *gb, size_t cap)
{
    const jdoc_t *j = (const jdoc_t *)s->j;
    lwj_ctx c;
    int links, a, k, unknown = 0;
    if (cap) gb[0] = 0;
    if (!j) return 0;
    c = sdoc_ctx(s);
    links = jget(&c, 0, "links");
    if (links < 0 || jnull(&c, links)) return 0;
    if (j->t[links].type != JT_OBJ) return 1;
    for (a = 0, k = links + 1; a < j->t[links].size && k + 1 < j->n; a++, k = jd_skip(j, k + 1)) {
        char u[64];
        int ok = sdec(j, k, c.scratch, c.scap, NULL) == 10 && !memcmp(c.scratch, "gamebanana", 10) &&
                 jstr(&c, k + 1, u, sizeof u, NULL) && !strncmp(u, "https://gamebanana.com/mods/", 28);
        if (ok) {
            const size_t nd = strlen(u + 28);
            size_t q;
            ok = nd >= 1 && nd <= 9;
            for (q = 28; ok && u[q]; q++) ok = u[q] >= '0' && u[q] <= '9';
        }
        if (ok && cap) strcpy_s(gb, cap, u);
        else unknown++;
    }
    return unknown;
}

static const size_t kHeadLimit[LWJ_F_N] = { 80, 80, 1000, 500 };

int lwj_head_ok(int field, const char *s)
{
    size_t n, i;
    int sp = 1;
    if (field < 0 || field >= LWJ_F_N || !s) return 0;
    n = strlen(s);
    if (n > kHeadLimit[field] || !utf8_ok((const unsigned char *)s, n) || !head_chars_ok(s)) return 0;
    for (i = 0; i < n; i++) sp &= s[i] == ' ';
    return field != LWJ_F_NAME || (n > 0 && !sp);
}

int lwj_set_state(const lwp_entry *e, const lwp_entry *act, int na)
{
    int k;
    for (k = 0; k < na; k++)
        if (act[k].vt == e->vt && act[k].type == e->type)
            return !memcmp(act[k].w, e->w, 6) && act[k].tank == e->tank ? LWJ_ST_SAME : LWJ_ST_CHANGED;
    return LWJ_ST_NEW;
}

static int ent_cmp(const void *a, const void *b)
{
    const lwp_entry *x = (const lwp_entry *)a, *y = (const lwp_entry *)b;
    return x->vt != y->vt ? (int)x->vt - (int)y->vt : (int)x->type - (int)y->type;
}

int lwj_merge(const lwp_entry *base, int nb, const lwp_entry *add, int na, lwp_entry *out, int cap, lwp_entry *dup)
{
    int i, k, n = 0;
    for (i = 0; i < nb; i++) {
        int rep = 0;
        for (k = 0; k < na && !rep; k++) rep = add[k].vt == base[i].vt && add[k].type == base[i].type;
        if (rep) continue;
        if (n >= cap) return -1;
        out[n++] = base[i];
    }
    for (k = 0; k < na; k++) {
        if (n >= cap) return -1;
        out[n++] = add[k];
    }
    qsort(out, (size_t)n, sizeof *out, ent_cmp);
    for (i = 1; i < n; i++)
        if (!ent_cmp(&out[i - 1], &out[i])) { /* doppelter Satz in einer Eingabe (z. B. handbearbeitete active.txt) */
            if (dup) *dup = out[i];
            return -2;
        }
    return n;
}

int lwj_pick(const lwj_doc_t *src, const unsigned char *sel, lwj_doc_t *out)
{
    const int n = src->n; /* vor dem Nullsetzen merken: out darf src sein (Nachtrag 3) */
    int i, o = 0;
    if (out != src) {
        memcpy(out, src, sizeof *out);
    }
    for (i = 0; i < n; i++)
        if (sel[i]) out->e[o++] = src->e[i]; /* o <= i: bei out == src nur schon gelesene Eintraege ueberschrieben */
    out->n = o;
    return o;
}

/* Dateiname im Pack: Name klein, [a-z0-9] und '_' (andere Zeichen -> '_', zusammengefasst), hoechstens 48 Zeichen */
void lwj_slug(const char *name, char *out, size_t cap)
{
    size_t o = 0;
    const unsigned char *p = (const unsigned char *)name;
    for (; *p && o + 1 < cap && o < 48; p++) {
        char ch = (char)*p;
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) out[o++] = ch;
        else if (o > 0 && out[o - 1] != '_') out[o++] = '_';
    }
    while (o > 0 && out[o - 1] == '_') o--;
    out[o] = 0;
    if (!o) strcpy_s(out, cap, "vt_configuration");
}

int lwj_readme(const lwj_doc_t *d, const char *fname, const char *ver, char *out, size_t cap)
{
    wbuf b;
    int i;
    char t[400];
    b.p = out;
    b.cap = cap;
    b.n = 0;
    b.over = 0;
    if (cap) out[0] = 0;
    _snprintf_s(t, sizeof t, _TRUNCATE, "%s\r\nby %s\r\n\r\n", d->name, d->author[0] ? d->author : "unknown");
    wb_s(&b, t);
    wb_s(&b, "VT configuration pack for Steelbound (Steel Battalion: Line of Contact).\r\n");
    if (d->desc[0]) {
        wb_s(&b, "\r\n");
        wb_s(&b, d->desc);
        wb_s(&b, "\r\n");
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, "\r\nContents: %s - %d weapon set%s (TYPE A/B/C per VT):\r\n", fname, d->n,
                d->n == 1 ? "" : "s");
    wb_s(&b, t);
    for (i = 0; i < d->n;) {
        int k = i;
        _snprintf_s(t, sizeof t, _TRUNCATE, "  %s: TYPE", lwj_vt_name(d->e[i].vt));
        wb_s(&b, t);
        for (; k < d->n && d->e[k].vt == d->e[i].vt; k++) {
            _snprintf_s(t, sizeof t, _TRUNCATE, "%s %c", k > i ? "," : "", 'A' + (d->e[k].type < 3 ? d->e[k].type : 0));
            wb_s(&b, t);
        }
        wb_s(&b, "\r\n");
        i = k;
    }
    if (d->credits[0]) {
        wb_s(&b, "\r\nCredits: ");
        wb_s(&b, d->credits);
        wb_s(&b, "\r\n");
    }
    _snprintf_s(t, sizeof t, _TRUNCATE,
                "\r\nHow to install (Steelbound %s or newer):\r\n"
                "  Steelbound launcher > Line of Contact > Tools > Hangar > Collection > Import file...\r\n"
                "  choose %s. It lands in your collection, nothing is applied yet.\r\n"
                "  Then \"Apply to pilots...\", check the preview and apply; \"Undo last apply\" restores your pilots.\r\n"
                "  From GameBanana: Mods > Browse > Install, then \"Use in Hangar...\" in Mods > Library.\r\n",
                ver && ver[0] ? ver : "0.9", fname);
    wb_s(&b, t);
    wb_s(&b, "\r\nThe file contains only names of weapons and VTs - no game data, nothing executable.\r\n");
    return b.over ? -1 : (int)b.n;
}

static unsigned zcrc(const unsigned char *d, size_t n)
{
    unsigned c = 0xFFFFFFFFu, k;
    size_t i;
    for (i = 0; i < n; i++) {
        c ^= d[i];
        for (k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    }
    return c ^ 0xFFFFFFFFu;
}

static void zle(wbuf *b, unsigned v, int n)
{
    char t[4];
    int i;
    for (i = 0; i < n; i++) t[i] = (char)((v >> (8 * i)) & 255);
    wb_put(b, t, (size_t)n);
}

/* Zip im Speicher (gespeichert, ohne Kompression, UTF-8-Namen), Eintraege names/data */
int lwj_zip_store(const char *const *names, const char *const *data, const size_t *len, int n, char *out, size_t cap);
static int zip_mem(const char *const *names, const char *const *data, const size_t *len, int n, char *out, size_t cap)
{
    wbuf b;
    unsigned off[4], crc[4], cdir, cdsz;
    int i;
    b.p = out;
    b.cap = cap;
    b.n = 0;
    b.over = 0;
    for (i = 0; i < n && i < 4; i++) {
        const unsigned nl = (unsigned)strlen(names[i]);
        off[i] = (unsigned)b.n;
        crc[i] = zcrc((const unsigned char *)data[i], len[i]);
        zle(&b, 0x04034b50u, 4), zle(&b, 20, 2), zle(&b, 0x0800, 2), zle(&b, 0, 2), zle(&b, 0, 2), zle(&b, 0x21, 2);
        zle(&b, crc[i], 4), zle(&b, (unsigned)len[i], 4), zle(&b, (unsigned)len[i], 4), zle(&b, nl, 2), zle(&b, 0, 2);
        wb_put(&b, names[i], nl);
        wb_put(&b, data[i], len[i]);
    }
    cdir = (unsigned)b.n;
    for (i = 0; i < n && i < 4; i++) {
        const unsigned nl = (unsigned)strlen(names[i]);
        zle(&b, 0x02014b50u, 4), zle(&b, 20, 2), zle(&b, 20, 2), zle(&b, 0x0800, 2), zle(&b, 0, 2), zle(&b, 0, 2);
        zle(&b, 0x21, 2), zle(&b, crc[i], 4), zle(&b, (unsigned)len[i], 4), zle(&b, (unsigned)len[i], 4);
        zle(&b, nl, 2), zle(&b, 0, 2), zle(&b, 0, 2), zle(&b, 0, 2), zle(&b, 0, 2), zle(&b, 0, 4), zle(&b, off[i], 4);
        wb_put(&b, names[i], nl);
    }
    /* W913: Groesse des Zentralverzeichnisses vor dem Endsatz festhalten (vorher b.n - cdir nach 12 B Endsatz = 12 zu
     * gross; der eigene Leser nahm das hin, Python zipfile/Info-ZIP nicht - Share packs-Zips fuer GameBanana) */
    cdsz = (unsigned)b.n - cdir;
    zle(&b, 0x06054b50u, 4), zle(&b, 0, 2), zle(&b, 0, 2), zle(&b, (unsigned)n, 2), zle(&b, (unsigned)n, 2);
    zle(&b, cdsz, 4), zle(&b, cdir, 4), zle(&b, 0, 2);
    return b.over || n > 4 ? -1 : (int)b.n;
}

int lwj_zip_store(const char *const *names, const char *const *data, const size_t *len, int n, char *out, size_t cap)
{
    return zip_mem(names, data, len, n, out, cap);
}

int lwj_pack_check(const lwj_doc_t *d)
{
    static lwj_doc_t chk;
    static char js[LWJ_MAX_BYTES];
    int n;
    if (!lwj_head_ok(LWJ_F_NAME, d->name) || !lwj_head_ok(LWJ_F_AUTHOR, d->author) ||
        !lwj_head_ok(LWJ_F_DESC, d->desc) || !lwj_head_ok(LWJ_F_CREDITS, d->credits))
        return LWJ_E_HEAD;
    if (d->n <= 0 || d->n > LWJ_MAXSETS) return LWJ_E_SETS;
    n = lwj_build(d, js, sizeof js);
    if (n < 0) return LWJ_E_TOOBIG;
    return lwj_parse(js, (size_t)n, &chk); /* was der Leser ablehnt, entsteht nicht */
}

int lwj_pack_write(const lwj_doc_t *d, const char *ver, int as_zip, const wchar_t *path)
{
    static char js[LWJ_MAX_BYTES], rd[8192], zip[LWJ_MAX_BYTES + 12000];
    char fn[80];
    const char *names[2], *data[2];
    size_t len[2];
    int n, r, z;
    if (lwj_pack_check(d) != LWJ_OK) return -1;
    n = lwj_build(d, js, sizeof js);
    if (n < 0) return -1;
    if (!as_zip) return lwj_write_atomic(path, js, (size_t)n);
    lwj_slug(d->name, fn, sizeof fn - 16);
    strcat_s(fn, sizeof fn, ".sbloadout.json");
    r = lwj_readme(d, fn, ver, rd, sizeof rd);
    if (r < 0) return -1;
    names[0] = fn, data[0] = js, len[0] = (size_t)n;
    names[1] = "README.txt", data[1] = rd, len[1] = (size_t)r;
    z = zip_mem(names, data, len, 2, zip, sizeof zip);
    return z < 0 ? -1 : lwj_write_atomic(path, zip, (size_t)z);
}
