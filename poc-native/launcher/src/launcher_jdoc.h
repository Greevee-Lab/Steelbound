#pragma once
/* launcher_jdoc.h - W827 KAMP-K40: JSON-Leser (Token-Liste, nur lesen) als eigenes Modul. Herkunft: W650 PACK-MGR
 * (launcher_gbanana.c, dort unveraendert benutzt), jetzt gemeinsam fuer den GameBanana-Client und den Kampagnen-Tab
 * (launcher_campwar.c). Eigener Code (GPL-3.0-or-later), keine Fremdbibliothek. Hoechstens 64 Ebenen, hoechstens
 * 4 Mio. Token. jd_parse liest genau einen Wert ab Anfang (Rest pruefen die Aufrufer, falls noetig). ASCII. */
#include <stddef.h>

enum { JT_OBJ = 1, JT_ARR, JT_STR, JT_PRIM };
typedef struct {
    int type, start, end, size;
} jt_t;
typedef struct {
    const char *js;
    int len;
    jt_t *t;
    int n, cap;
} jdoc_t;

int jd_parse(jdoc_t *d, const char *js, size_t len); /* 1 = gelesen (danach jd_free), 0 = kaputt */
void jd_free(jdoc_t *d);
int jd_skip(const jdoc_t *d, int i);                 /* Token nach dem Wert i (samt Kindern) */
int jd_get(const jdoc_t *d, int obj, const char *key); /* Wert zum Schluessel, -1 = fehlt/kein Objekt */
int jd_item(const jdoc_t *d, int arr, int idx);      /* Element idx, -1 = fehlt/kein Feld */
void jd_str(const jdoc_t *d, int i, char *out, size_t cap); /* String (Escapes, UTF-8) bzw. Primitiv; null = "" */
long long jd_ll(const jdoc_t *d, int i);
int jd_bool(const jdoc_t *d, int i);
int jd_is(const jdoc_t *d, int i, const char *s);    /* String-Token gleich s */
void jd_utf8(unsigned cp, char *out, size_t cap, size_t *o); /* Codepunkt als UTF-8 an out[*o] (passt er nicht: nichts) */

/* Strenge Lesehilfen der Kampagnen-Antworten (launcher_camppilot.c, launcher_camptrade.c, launcher_campwar.c):
 * Feld fehlt -> Standard, vorhanden aber falsch -> Fehler (0). */
int jd_only_ws(const char *js, size_t from, size_t n);  /* ab from bis n nur Leerraum */
int jd_prim_is(const jdoc_t *d, int i, const char *s); /* Primitiv-Token gleich s (true/false/null/Zahl) */
/* ganze Zahl in [lo, hi]: nur [-]Ziffern, hoechstens 19 Ziffern. fehlt -> dflt (gueltig nur, wenn dflt selbst in
 * [lo, hi] liegt - ein Pflichtfeld bekommt einen Standard ausserhalb), falsch -> 0 */
int jd_get_ll(const jdoc_t *d, int obj, const char *key, long long lo, long long hi, long long dflt, long long *v);
int jd_get_int(const jdoc_t *d, int obj, const char *key, int lo, int hi, int dflt, int *v);
/* Wort aus einer Liste: fehlt -> dflt (Index, -1 = Pflicht), falsch -> 0 */
int jd_get_word(const jdoc_t *d, int obj, const char *key, const char *const *words, int n, int dflt, int *v);
int jd_get_true(const jdoc_t *d, int obj, const char *key); /* Feld ist genau true */
int jd_list_n(const jdoc_t *d, int i); /* Eintraege einer Liste (fehlt/null/kein Feld -> 0) */
int jd_is_obj(const jdoc_t *d, int i);
