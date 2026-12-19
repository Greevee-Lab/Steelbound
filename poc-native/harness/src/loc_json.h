/* loc_json.h - W907 OFF-SELFTEST: Mini-JSON-Leser mit Grenzpruefung (Werte m..e, nie hinter e gelesen).
 * Rein (loc_json.c), in beiden Bauarten; vorher Teil von loc_tun_lobby.c. */
#ifndef LOC_JSON_H
#define LOC_JSON_H

/* Ende des Wertes ab p (Leerraum davor wird uebersprungen), NULL = ungueltig bzw. Verschachtelung > 16. */
const char *js_skip(const char *p, const char *e, int depth);
/* Wert zu key im Objekt ab obj ('{'); *ve = Ende des Wertes. NULL = fehlt bzw. ungueltig. */
const char *js_get(const char *obj, const char *e, const char *key, const char **ve);
int js_num(const char *v, const char *ve, double *out);
int js_str(const char *v, const char *ve, char *out, int cap);
const char *js_arr_first(const char *v, const char *ve);
const char *js_arr_next(const char *el, const char *ve, const char **elend);

#endif
