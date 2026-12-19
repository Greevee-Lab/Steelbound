#pragma once
/* launcher_insig_pack.h - W928 Teil 2 (GitHub #271): Insignien als Mod-Pack (Zip) exportieren und importieren, ohne
 * Fenster. Bereit fuer GameBanana (gleiche Bausteine wie die Share packs W892/W913: README, Credits, strenger Leser).
 *
 * Zip (gespeichert, feste Zeitstempel - gleiche Eingabe = gleiche Bytes):
 *   manifest.json            {"format": "steelbound-insignia-pack", "version": 1, "name", "author", "description",
 *                             "steelbound": "<Version>", "insignia": [{"file": "insignia/NN.insignia", "name": <= 48 B,
 *                             "slot": 0..99 (Platz-Hinweis, optional)}, ...]}
 *   insignia/NN.insignia     Rohdatei wie im Spielstand (0x5058 Byte, Signatur 0), NN = 01.. (nie aus Texten)
 *   README.txt, CREDITS.txt  EN, CRLF
 * Leser (Zip-Regeln W913 ueber lgb_zip_each): nur .zip <= IPK_ZIP_MAX, <= IPK_MAX + 16 Eintraege, sichere Namen, keine
 * Links, nur manifest.json + insignia/NN.insignia + README/LICENSE/CREDITS/.txt/.md - alles andere lehnt das ganze Pack
 * ab. Manifest streng (lwj_sdoc). Einzelne Eintraege mit falscher Groesse, fremder Signatur, Farben ausserhalb der
 * Spielgrenzen, ARGB nicht aus Palette + Index, Namen mit Steuerzeichen oder fehlender Datei werden als ungueltig
 * markiert (Grund) und beim Import uebersprungen. ASCII-Quelltext. */
#include "launcher_insig.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IPK_FORMAT "steelbound-insignia-pack"
#define IPK_VERSION 1
#define IPK_MAX INSIG_SLOTS               /* Eintraege je Pack */
#define IPK_ZIP_MAX (4LL * 1024 * 1024)   /* Pack-Datei hoechstens 4 MB (wie LGB_SHARE_MAX_DL) */
#define IPK_MANIFEST_MAX (64 * 1024)
#define IPK_ENAME 48                      /* Name je Eintrag (Byte, UTF-8) */
#define IPK_PAYLOAD "content.sbinsignia.zip" /* Nutzdatei in der Mods-Library */

enum { IPK_OK = 0, IPK_E_IO, IPK_E_ZIP, IPK_E_UNSAFE, IPK_E_DENY, IPK_E_BIG, IPK_E_MANIFEST, IPK_E_FORMAT, IPK_E_EMPTY,
       IPK_E_N };
enum { IPK_W_OK = 0, IPK_W_MISSING, IPK_W_SIZE, IPK_W_SIG, IPK_W_COLORS, IPK_W_NAME, IPK_W_DUP, IPK_W_FILE, IPK_W_N };

typedef struct {
    char name[IPK_ENAME + 4];
    int slot;   /* Platz-Hinweis 0..99, -1 = keiner */
    int ok;     /* 1 = gueltig */
    int why;    /* IPK_W_* */
    insig_t in;
} ipk_entry_t;

typedef struct {
    char name[96], author[96], desc[1004], steelbound[40];
    int n;
    ipk_entry_t e[IPK_MAX];
    int extra;   /* Abzeichen-Dateien ohne Manifest-Eintrag (ignoriert) */
    int unknown; /* fremde Schluessel im Manifest (ignoriert) */
} ipk_doc_t;

/* Pack lesen (streng). IPK_OK = Manifest gelesen (Eintraege einzeln ok/ungueltig), sonst IPK_E_*; detail = betroffener
 * Eintrag im Zip. d gross (~420 KB): vom Aufrufer angelegt. */
int ipk_read(const wchar_t *path, ipk_doc_t *d, char *detail, size_t dcap);
/* Pack schreiben (nur gueltige Eintraege, Reihenfolge bleibt): Kopf nach lwj_head_ok, Namen nach lwj_text_ok. temp +
 * MoveFileEx. 0 = ok. */
int ipk_write(const ipk_doc_t *d, const char *ver, const wchar_t *path);
/* Kopf/Namen schreibbar? 0 = ja, sonst 1 Name, 2 Autor, 3 Beschreibung, 4 Eintragsname, 5 keine gueltigen Eintraege,
 * 6 Eintrag mit Farben/Index, die das Spiel nicht einstellen kann (insig_valid) */
int ipk_check(const ipk_doc_t *d);
/* Verteilung in freie Plaetze: sel[i] = Eintrag i gewaehlt (und gueltig); out[i] = Zielplatz oder -1 (nicht gewaehlt bzw.
 * kein freier Platz mehr). Aufsteigend, freie Plaetze zuerst die Hinweise der Eintraege, dann der Reihe nach. Rueckgabe
 * Zahl der verteilten Eintraege. */
int ipk_plan_free(const ipk_doc_t *d, const unsigned char *sel, const unsigned char present[INSIG_SLOTS], int *out);
int ipk_free_count(const unsigned char present[INSIG_SLOTS]);
const char *ipk_err_key(int rc);  /* gui.ipk_err_* */
const char *ipk_why_key(int why); /* gui.ipk_why_* */
/* Selbsttest ohne Fenster (Temp-Ordner): Rundreise bytegleich, Verteilung, boesartige Packs. 0 = ok, msg = Fehler. */
int ipk_selftest(const wchar_t *tmp_dir, char *msg, size_t cap);

#ifdef __cplusplus
}
#endif
