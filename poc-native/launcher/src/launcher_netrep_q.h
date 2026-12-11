#pragma once
/* launcher_netrep_q.h - W757 REPORT-FLUSH: vorgemerkte Netz-/Absturzberichte auch ohne Online-Spiel senden.
 *
 * Problem: Das Spiel schickt seine Warteschlange (net_report_q.txt, W496/W522, nur mit Zustimmung) nur ueber eine
 * stehende steelnet-Anmeldung. Wer nur LAN/System Link (z. B. mit Bots) spielt, hat nie eine - die Berichte blieben
 * liegen. Jetzt schickt der Launcher sie ueber den bestehenden Konto-Dienst (HTTPS 47001, TLS + SPKI-Pin wie 47000,
 * kein neuer Port): je Zeile POST /v1/net_report mit der Zeile selbst als Rumpf (PROTOKOLL.md "W757").
 *
 * Dateien im Ausgabeordner des Clients (dir, UTF-8):
 *   net_report_q.txt    Warteschlange des Spiels (gehoert dem Spiel, solange es laeuft)
 *   net_crash.txt       Absturz-Datensatz (W522), net_report_run.txt Laufmarke (W496)
 *   net_report_send.txt Versand-Ablage des Launchers (gehoert nur dem Launcher), hoechstens LNRQ_MAX Zeilen
 * Uebernommen wird nur, wenn kein Client laeuft (benannter Mutex SBCM_ANY, W575): Datensatz bzw. Laufmarke -> Zeile
 * "crash" (dieselbe Regel wie loc_tun_netrep.c nr_start), Warteschlange -> Versand-Ablage; danach sind die Quellen weg.
 * Gesendet wird von der Ablage aus; angenommene bzw. vom Dienst abgelehnte (400) Zeilen fallen weg, bei Fehler (kein
 * Netz, Pin, aelterer Dienst 404, 429, 5xx) bleibt der Rest still liegen. Nur Zeilen in eigener Form
 * (sbct_qline_ok), nie fremder Inhalt. Ohne Zustimmung: lnrq_forget loescht alles. Quelltext ASCII. */
#ifdef __cplusplus
extern "C" {
#endif

#define LNRQ_MAX 6 /* = Dienst: 6 sofort je Quelle, danach 1 je 20 s */

typedef struct {
    int busy;      /* 1 = Client laeuft, nichts angefasst */
    int taken;     /* aus Warteschlange/Datensatz/Laufmarke uebernommene Zeilen */
    int sent;      /* vom Dienst angenommen */
    int dropped;   /* vom Dienst abgelehnt (400/413) bzw. ueber LNRQ_MAX verdraengt */
    int left;      /* noch in der Versand-Ablage */
    char error[48];/* letzter Fehler des Versands ("" = keiner) */
} lnrq_res_t;

/* Zeile senden: 0 = angenommen, 1 = endgueltig abgelehnt (verwerfen), -1 = jetzt nicht (behalten, Versand beenden).
 * err (optional) bekommt den Fehlercode. */
typedef int (*lnrq_send_fn)(void *ctx, const char *line, char *err, size_t ecap);

/* Uebernehmen (ohne Netz). ver/comm: eigene Version/Fassung fuer eine Zeile ohne Datensatz. Rueckgabe Zeilen in der
 * Ablage, -1 = Client laeuft (o->busy). */
int lnrq_collect(const char *dir_u8, const char *ver, int comm, lnrq_res_t *o);
/* Uebernehmen und senden (blockierend, Hintergrund-Thread). send = NULL: nur uebernehmen. 0 = Ablage leer. */
int lnrq_flush(const char *dir_u8, const char *ver, int comm, lnrq_send_fn send, void *ctx, lnrq_res_t *o);
/* Zustimmung aus: Warteschlange, Ablage, Datensatz und Laufmarke loeschen (Laufmarke nur, wenn kein Client laeuft). */
void lnrq_forget(const char *dir_u8);
/* Liegt etwas (Ablage, Warteschlange, Datensatz oder Laufmarke)? 1 = ja (Marke eines laufenden Spiels zaehlt mit) */
int lnrq_pending(const char *dir_u8);
/* Selbsttest: Client-Erkennung ersetzen (-1 = echt, 0 = keiner, 1 = laeuft) */
void lnrq_test_running(int v);

/* W768 PERF-REPORT: Leistungsberichte (eigene Zustimmung, eigene Dateien perf_report_q.txt / perf_report_send.txt,
 * sb_perfrep_core.h). Gleiche Regeln wie oben: Uebernahme nur ohne laufenden Client (Warteschlange -> Ablage, hoechstens
 * SBPR_Q, aelteste weg), Versand von der Ablage (POST /v1/perf_report), angenommene bzw. abgelehnte Zeilen fallen weg,
 * bei Fehler bleibt der Rest. Nur Zeilen in eigener Form (sbpr_qline_ok). */
int lprq_collect(const char *dir_u8, lnrq_res_t *o);
int lprq_flush(const char *dir_u8, lnrq_send_fn send, void *ctx, lnrq_res_t *o);
/* Zeilen, die gesendet wuerden (Ablage, ohne laufenden Client dazu die Warteschlange), fuer die Vorschau; out[max][SBPR_QLINE] */
int lprq_lines(const char *dir_u8, char (*out)[2200], int max);
void lprq_forget(const char *dir_u8);  /* Zustimmung aus: Warteschlange und Ablage loeschen */
int lprq_pending(const char *dir_u8);  /* 1 = Ablage oder Warteschlange liegt */

#ifdef __cplusplus
}
#endif
