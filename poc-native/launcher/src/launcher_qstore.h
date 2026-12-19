/* launcher_qstore.h - W896 QUESTIONS: Kern des Abfragesystems ohne Fenster (Antwortspeicher, Warteschlange).
 *
 * Jede einmalige Opt-in-/Einstellungsfrage des Launchers steht im Fragenregister (launcher_questions.c). Dieser Kern
 * kennt nur Daten: Zeilen der Antworten lesen/schreiben und entscheiden, welche Frage dran ist. Kein Netz, keine
 * Uebertragung von Antworten, keine Eingaben im Log.
 *
 * Speicher: eigener Abschnitt in den Launcher-Einstellungen (user.cfg), eine Zeile je Frage:
 *     # launcher: questions (W896) ...          <- Kopfzeile des Abschnitts (einmal)
 *     launcher_q.<id>=<wert>;<zeit>;<launcher-version>
 * Der Client ueberspringt alle launcher_*-Schluessel (hcfg.c). Zeilen fremder bzw. unbekannter IDs bleiben beim
 * Schreiben unveraendert stehen (Downgrade-sicher); geschrieben wird atomar (Temp-Datei + MoveFileEx).
 *
 * Zeichen/Laengen (sonst ist die Zeile ungueltig und zaehlt nicht als Antwort):
 *     id       1..LQ_ID_MAX      a-z 0-9 . _ -  (beginnt mit a-z)
 *     wert     1..LQ_VAL_MAX     a-z 0-9 _ -    ("later-N" = N-mal "Ask me later", N 1..9)
 *     zeit     1..12 Ziffern     Unix-Sekunden
 *     version  0..LQ_VER_MAX     A-Z a-z 0-9 . + -
 * ASCII only. */
#ifndef LAUNCHER_QSTORE_H
#define LAUNCHER_QSTORE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LQ_ID_MAX 48
#define LQ_VAL_MAX 24
#define LQ_VER_MAX 24
#define LQ_KEY_PREFIX "launcher_q."
#define LQ_SECTION_HEAD "# launcher: questions (W896) - answers to one-time launcher questions; change them in the launcher"
#define LQ_LATER_MAX 3          /* "Ask me later" hoechstens so oft, danach gilt der Standardwert der Frage */
#define LQ_FILE_MAX (1024 * 1024) /* user.cfg ist real < 8 KB; groessere Dateien fasst der Speicher nicht an */
#define LQ_MAX_ANS 64           /* gelesene Antworten (Rest bleibt in der Datei, zaehlt aber nicht) */

typedef struct {
    char id[LQ_ID_MAX + 1];
    char val[LQ_VAL_MAX + 1];
    long long ts;
    char ver[LQ_VER_MAX + 1];
} lq_ans_t;

/* Pruefungen (1 = gueltig) */
int lq_id_ok(const char *id);
int lq_val_ok(const char *val);
int lq_ver_ok(const char *ver);

/* Eine Zeile (ohne/mit Zeilenende) lesen. 1 = gueltige Antwortzeile (a gefuellt), 0 = keine bzw. ungueltig. */
int lq_parse_line(const char *line, size_t len, lq_ans_t *a);
/* Zeile bauen (ohne Zeilenende). 0 = ok, -1 = ungueltige Felder/zu klein. */
int lq_format_line(const lq_ans_t *a, char *out, size_t cap);

/* Alle Antworten aus einem Puffer (letzte Zeile je ID gewinnt). Rueckgabe Anzahl (<= cap). */
int lq_parse_buf(const char *buf, size_t n, lq_ans_t *out, int cap);
/* Datei lesen (UTF-8-Pfad). Fehlende Datei = 0 Antworten. -1 = nicht lesbar/zu gross. */
int lq_load(const char *path, lq_ans_t *out, int cap);

/* Neuen Dateiinhalt bauen: Zeile fuer a->id ersetzen (erste Fundstelle, weitere Zeilen dieser ID entfallen) bzw. am
 * Ende anhaengen (mit Kopfzeile, falls sie fehlt). Alles andere bleibt byte-gleich. out wird mit malloc angelegt
 * (Aufrufer gibt frei). 0 = ok, -1 = Fehler. */
int lq_rewrite(const char *in, size_t n, const lq_ans_t *a, char **out, size_t *on);
/* Antwort atomar in die Datei schreiben (fehlt sie, wird sie angelegt). 0 = ok, -1 = Fehler (Datei unveraendert). */
int lq_store(const char *path, const lq_ans_t *a);

/* Antwort zu id in der Liste, NULL = keine */
const lq_ans_t *lq_find(const lq_ans_t *a, int n, const char *id);
/* "later-N" -> N (1..9), sonst 0 */
int lq_later_count(const char *val);
/* Erledigt = gueltige Antwort, die kein "later-N" ist */
int lq_answered(const lq_ans_t *a, int n, const char *id);

/* Warteschlange: welche Fragen sind jetzt dran? Eingabe je Frage (Reihenfolge = Register):
 *   since  - Launcher-Version, ab der sie gestellt wird ("" = immer)
 *   cond   - Ergebnis der Bedingung (LQC_*)
 * Ausgabe: Indizes der zu stellenden Fragen in Registerreihenfolge. Beantwortete Fragen fallen weg; "later-N" bleibt
 * drin (N < LQ_LATER_MAX). Rueckgabe Anzahl. */
enum { LQC_NOT_NOW = 0, LQC_ASK = 1, LQC_SETTLED = 2 };
typedef struct {
    const char *id;
    const char *since;
    int cond;
} lq_qstate_t;
int lq_queue(const lq_qstate_t *q, int nq, const lq_ans_t *a, int na, const char *cur_ver, int *out, int cap);

/* Versionen vergleichen (Punkt-Teile numerisch, wie sb_netver_cmp). <0, 0, >0 */
int lq_ver_cmp(const char *a, const char *b);

/* W896 R1: ist eine Frage mit "since" bei dieser Version dran? since "" = immer. Bewusst streng: ohne gueltige
 * eigene Version (leer bzw. nicht lq_ver_ok, z. B. ein Build ohne poc-native/VERSION) wird eine versionierte Frage
 * NIE gestellt - lieber eine Frage zu spaet als ein Opt-in in einem Build, fuer den es nicht gedacht ist. 1 = dran */
int lq_since_due(const char *since, const char *cur_ver);

/* "Ask me later" auswerten: neuer Wert fuer die Antwortzeile. Bei Erreichen von LQ_LATER_MAX der Standardwert dflt
 * (*final = 1), sonst "later-N" (*final = 0). 0 = ok. */
int lq_later_next(const char *prev_val, const char *dflt, char *out, size_t cap, int *final);

#ifdef __cplusplus
}
#endif

#endif
