#pragma once
/* launcher_account.h - W328 STEELNET-ACCOUNT: Pilotenkonto im Launcher
 * (reine Logik + Netz, ohne Oberflaeche). Vertrag: net/steelnet/PROTOKOLL.md,
 * Abschnitt "W328: Pilotenkonten".
 *
 * - Geraeteschluessel K (32 Byte) liegt nur DPAPI-geschuetzt im Datenordner
 *   (<Datenordner>\loc\steelnet_account.dat, Test: SB_ACCOUNT_DIR), nie in
 *   user.cfg, nie im Log, nie auf der Leitung (Beweise per HMAC).
 * - Der Spiel-Client bekommt nur den kurzlebigen Spielschluessel G ueber die
 *   Umgebung des Kindprozesses (SB_LOC_AUTH=<account>:<exp>:<G hex>).
 * - Netz: nur HTTPS zur Konto-API mit festem Zertifikats-Fingerabdruck
 *   (Pinning, vor dem Senden des Rumpfs geprueft).
 * Alle Netzfunktionen blockieren (Hintergrund-Thread). ASCII-Quelltext. */
#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>
#include "launcher_camppilot.h" /* W839: lcp_res_t (eigene Kampagnendaten) */
#include "launcher_camptrade.h" /* W850: ltr_res_t (Handel der eigenen Seite) */

#define LACC_ENV_AUTH "SB_LOC_AUTH"
#define LACC_FILE "steelnet_account.dat"
#define LACC_DPAPI_ENTROPY "steelbound-steelnet-account-v1" /* zusaetzliche DPAPI-Entropie (Lesen + Schreiben) */
#define LACC_GAME_TTL (24 * 3600) /* Spielschluessel: jetzt + 24 h */

typedef struct {
    int have;            /* 1 = Konto gespeichert */
    uint32_t account;
    int gen;
    char name[40];       /* Pilotname (oeffentlich) */
    uint8_t key[32];     /* Geraeteschluessel K - nie ausgeben */
    char host[160];      /* Konto-API "host:port", bei der das Konto liegt */
} lacc_store_t;

typedef struct {
    char host[128];
    int port;            /* Konto-API */
    int lobby_port;      /* Treffpunkt */
    char pin1[65], pin2[65];
    int test;            /* 1 = Test-Ueberschreibung (Loopback) aktiv */
} lacc_srv_t;

/* W487 LIVE-GAMERTAG: Xbox-Live-Gamertag als eigenes Merkmal des Kontos (Regeln/Eindeutigkeit im steelcore-Kern,
 * steelnet reicht durch). Lokale Vorpruefung lacc_valid_gamertag: 1-15 Zeichen [A-Za-z0-9 ], erstes Zeichen ein
 * Buchstabe, kein Leerzeichen am Ende, keine zwei Leerzeichen hintereinander. */
#define LACC_GT_CAP 16       /* 15 Zeichen + Null */
typedef struct {
    int discord;
    int login;
    char login_name[40];
    long long created;
    int gen;
    /* W487: "gamertag" (leer = keiner bzw. aelterer Server), "gamertag_next_change" (Unix-s, 0 = jetzt erlaubt),
     * "gamertag_change_days" (Standard 7), "gamertag_state" ok|off|unavailable ("" = aelterer Server) */
    char gamertag[LACC_GT_CAP];
    long long gt_next;
    int gt_days;
    char gt_state[16];
} lacc_status_t;

/* W487: Antwort von gamertag_check (rein geparst, lacc_gtcheck_parse). */
typedef struct {
    int has_name;                 /* Antwort enthielt "gamertag" (Pruefung eines Namens) */
    char gamertag[LACC_GT_CAP];
    int valid, available;
    char status[24];              /* ok|taken|similar|reserved|blocked|invalid_length|invalid_characters */
    char suggestion[LACC_GT_CAP]; /* freier Vorschlag ("" = keiner) */
} lacc_gtcheck_t;

/* W487: Ergebnis von gamertag_set bzw. des Gamertag-Teils von create. Erfolg: gamertag/next_at gesetzt, bei create
 * ggf. status = "gamertag_error" (off|unavailable|<status>: Konto angelegt, Gamertag nicht gesetzt). Fehler
 * gamertag_refused: status = taken|similar|reserved|blocked|invalid_length|invalid_characters|change_limit|unchanged,
 * next_at bei change_limit. */
typedef struct {
    char gamertag[LACC_GT_CAP];
    long long next_at;
    char status[24];
} lacc_gtset_t;

/* ---------------- Krypto (rein) ---------------- */
void lacc_hmac(const uint8_t *key, size_t klen, const void *msg, size_t n, uint8_t out[32]);
void lacc_hex(const uint8_t *b, size_t n, char *out); /* out: 2n+1 */
int lacc_unhex(const char *s, uint8_t *out, size_t n); /* 1 = genau 2n Hex-Zeichen */
/* G = HMAC(K, "steelnet-game-v1|<account>|<exp>") */
void lacc_game_key(const uint8_t K[32], uint32_t account, long long exp, uint8_t G[32]);
/* proof = hex(HMAC(K, "steelnet-api-v1|<action>|<nonce>|<account>")) */
void lacc_api_proof(const uint8_t K[32], const char *action, const char *nonce, uint32_t account,
                    char hex[65]);
/* proof = hex(HMAC(G, "steelnet-auth-v1|<nonce>|<client_id>")) (Spiel-Client; Selbsttest) */
void lacc_auth_proof(const uint8_t G[32], const char *nonce, uint32_t client_id, char hex[65]);
/* Base32 RFC 4648 (A-Z2-7, ohne '='). enc: out mind. ceil(8n/5)+1. dec: tolerant
 * (Kleinbuchstaben, '-', Leerzeichen), Rueckgabe Bytes oder -1. */
void lacc_b32_enc(const uint8_t *in, size_t n, char *out);
int lacc_b32_dec(const char *in, uint8_t *out, size_t cap);
/* Wiederherstellungscode: account(u32 BE) || K[0:16] -> "ABCD-EFGH-..." (39 Zeichen). */
void lacc_recovery_code(uint32_t account, const uint8_t K[32], char *out, size_t cap);
int lacc_recovery_parse(const char *code, uint32_t *account, uint8_t k16[16]); /* 1 = ok */
/* "<account>:<exp>:<G hex>[:<PC-Hash hex>]" fuer den Spiel-Client (W826: PC-Hash, wenn ermittelbar; cap >= 160). */
void lacc_game_auth(const lacc_store_t *st, long long now, char *out, size_t cap);
/* W826: ,"hw":"<64 hex klein>" vor die schliessende Klammer eines JSON-Rumpfs; hw leer = unveraendert (1).
 * 0 = kein Rumpf "{..}", hw kein 64-Hex-Wert oder Puffer zu klein (Rumpf unveraendert). */
int lacc_body_add_hw(char *body, size_t cap, const char *hw);
int lacc_random(void *buf, size_t n); /* 1 = ok (BCryptGenRandom) */

/* ---------------- Namen/Eingaben (rein) ---------------- */
int lacc_valid_name(const char *s);   /* Pilotname: 1-16 [A-Za-z0-9 _-], kein Guest-/Gast-Praefix */
int lacc_valid_login(const char *s);  /* Login: 3-32 [A-Za-z0-9 _-] */
int lacc_valid_password(const char *s); /* 10-256 Bytes */
int lacc_valid_gamertag(const char *s); /* W487: Regel wie steelcore (siehe oben) */
/* W487: Gamertag-Statuscode in die Regel-Kurzform (1 = bekannter Code). */
int lacc_gt_status_known(const char *status);

/* ---------------- Konfiguration ---------------- */
/* 1 = eingerichtet (Pin gesetzt), 0 = aus. Test-Ueberschreibung nur fuer Loopback. */
int lacc_server(lacc_srv_t *s);
int lacc_is_loopback(const char *host);
/* sha = SHA-256 des DER-Zertifikats; 1 = passt zu pin1/pin2 (leere Pins passen nie). */
int lacc_pin_match(const lacc_srv_t *s, const uint8_t sha[32]);

/* ---------------- Speicher (DPAPI) ---------------- */
/* dir = Ordner der Schluesseldatei (UTF-8). Rueckgabe load: 1 = Konto, 0 = keins, -1 = unlesbar. */
int lacc_store_load(const char *dir, lacc_store_t *st);
int lacc_store_save(const char *dir, const lacc_store_t *st); /* 0 = ok */
int lacc_store_forget(const char *dir);                      /* 0 = weg/nie da */
void lacc_store_path(const char *dir, char *out, size_t cap);
/* Standardordner: SB_ACCOUNT_DIR oder <Datenordner>\loc (sb_userdata), sonst base\loc. */
void lacc_default_dir(const char *client_dir, char *out, size_t cap);

/* ---------------- JSON (flache Antworten) ---------------- */
int lacc_js_str(const char *json, const char *key, char *out, size_t cap); /* 1 = gefunden */
int lacc_js_int(const char *json, const char *key, long long *v);
int lacc_js_bool(const char *json, const char *key, int *v);
void lacc_js_esc(const char *in, char *out, size_t cap); /* JSON-String-Inhalt ohne Anfuehrungszeichen */

/* ---------------- HTTPS ---------------- */
typedef struct {
    int http;            /* HTTP-Status (0 = keine Antwort) */
    int pin_fail;        /* 1 = Zertifikat passt nicht (abgebrochen vor dem Rumpf) */
    int ok;              /* "ok":true */
    char error[48];      /* "error" der Antwort bzw. net/pin/off/bad */
    long long retry_after;
    char body[4096];
} lacc_resp_t;
/* method "GET"/"POST", path z. B. "/v1/check". 0 = Antwort gelesen (r->ok sagt, ob ok). */
int lacc_http(const lacc_srv_t *s, const char *method, const char *path, const char *body,
              lacc_resp_t *r);

/* W403 LAUNCHER-R1-POLISH: leichte Erreichbarkeitspruefung fuer den Kopf-Chip = bestehende Abfrage
 * GET /v1/info (kein neues Protokoll), nur zum eingerichteten Dienst (lacc_server: steelnet_pins.h bzw.
 * Loopback-Test), TLS + SPKI-Pin wie lacc_http. Blockiert (Thread). Keine Adresse im Ergebnis. */
typedef struct {
    int ok;              /* 1 = Antwort ok:true */
    int ms;              /* Antwortzeit (ms), auch bei Fehler */
    char version[32];    /* "version" der Antwort (Serverversion), sonst "" */
    char error[48];      /* Fehlercode (net/pin/off/...), sonst "" */
    /* Live-Zahlen: Objekt "online" der Antwort (players/lobbies/games). Aeltere Server ohne das Objekt
     * -> has_counts 0, Zahlen 0 (Anzeige wie vorher). */
    int has_counts;
    int players;         /* verbundene Piloten */
    int lobbies;         /* offene Lobbys (warten auf Spieler) */
    int games;           /* laufende Spiele */
    /* W421 LOC-VERSION-GATE: "min_client_version" der Antwort, nur strikt X.Y.Z (sb_netver_strict), sonst ""
     * (aelterer Server, leer, kaputt, zu lang -> keine Sperre). */
    char min_ver[16];
    /* W470 LAUNCHER-HUB: weitere oeffentliche Zahlen aus "online" (games_today, peak_7d); -1 = nicht geliefert */
    int games_today;
    int peak_7d;
} lacc_probe_t;
int lacc_probe(lacc_probe_t *o); /* 0 = erreichbar */

/* W470 LAUNCHER-HUB: oeffentliche Lobbys fuer steelnet > Info. W472 LOBBIES-AUTH: nur mit eigenem steelnet-Konto,
 * angemeldete Aktion "lobbies" (Challenge + HMAC-Nachweis wie status, post_auth); ohne Konto kein Netz, Fehler
 * "no_account". Server ohne die Aktion -> http 404 / not_found, Seite zeigt dann einen Hinweis. Gleicher
 * Dienst/TLS/SPKI-Pin wie lacc_probe, keine Adresse im Ergebnis. Namen nur druckbares ASCII (sonst '?'),
 * hoechstens LACC_LOB_NAME-1 Zeichen. */
#define LACC_LOB_MAX 12
#define LACC_LOB_NAME 24
typedef struct {
    char host[LACC_LOB_NAME]; /* Host-Pilot wie in der Lobbyliste im Spiel */
    int arcade;               /* 1 = ARCADE, 0 = SIM */
    int players, max_players;
    int started;              /* 1 = Spiel laeuft (nicht mehr offen) */
    int chat;                 /* W485: Live-Session ist ein Chatraum (sonst Match) */
    int bots;                 /* W689: Bots des Hosts auf freien Plaetzen (0..9; Dienst kappt; aeltere Dienste: 0) */
    int bot_side[2];          /* W846 KAMP-K51/K42: Xbox Live: Plaetze, die Bots halten [Seite des Hosts, Gegenseite]
                               * ("bot_slots", je 0..5, nie mehr als freie Plaetze; fehlt/kaputt/Chatraum/laeuft: 0) */
} lacc_lobby_t;
#define LACC_LIVE_MAX 6 /* W485 LIVE-QOS: Xbox-Live-Sessions (Gruppe "live" der Aktion lobbies, Server: hoechstens 6) */
typedef struct {
    int ok;      /* 1 = Liste gelesen */
    int http;    /* HTTP-Status (404 = Server ohne Aktion, 401 = Anmeldung abgelehnt, 429 = zu viele Anfragen) */
    int retry_after; /* W472: Sekunden aus rate_limited (0 = keine Angabe) */
    int ms;
    int n;       /* Eintraege in l */
    int more;    /* weitere Lobbys, die nicht in der Antwort stehen */
    lacc_lobby_t l[LACC_LOB_MAX];
    int nlive;      /* W485: Eintraege in lv (eigener, markierter Abschnitt "Xbox Live"; nie mit l gemischt) */
    int live_more;  /* W485: weitere Live-Sessions */
    lacc_lobby_t lv[LACC_LIVE_MAX];
    char error[48];
} lacc_lobbies_t;
int lacc_lobbies(const lacc_store_t *st, lacc_lobbies_t *o); /* blockierend (Thread); 0 = ok */
int lacc_lobbies_parse(const char *body, lacc_lobbies_t *o); /* rein (Selbsttest); 0 = gueltig */

/* W839 KAMP-K40b: eigene Kampagnendaten (PROTOKOLL.md "W838"), angemeldet wie lobbies (Challenge + HMAC, PC-Hash).
 * Blockierend (Thread); 0 = ok (o->ok). campaign_pilot: o->p (lcp_parse). campaign_carryover: o->status; n = 0 nur mit
 * confirm_none (endgueltig "nichts uebertragen"). Keine Wiederholung (nach 503 campaign_pilot neu laden). */
int lacc_camp_pilot(const lacc_store_t *st, lcp_res_t *o);
int lacc_camp_carry(const lacc_store_t *st, int round, const int *type, const uint32_t *serial, int n,
                    int confirm_none, lcp_res_t *o);
/* W850 KAMP-HANDEL: Handel der eigenen Seite (PROTOKOLL.md "W850"), angemeldet wie oben. campaign_trade: o->b
 * (ltr_parse). Schreiben (what 'o' = Angebot: a = "Typ:Serie", k = Wunsch-Typ; 'w' = zurueckziehen: a = Kennzeichen;
 * 'a' = annehmen: a = Kennzeichen, k = eigene Seriennummer): o->status (+ o->handle bei neuem Angebot). Ungueltige
 * Eingabe -> "bad" ohne Netz. Keine Wiederholung (nach 503 campaign_trade neu laden). */
int lacc_camp_trade(const lacc_store_t *st, ltr_res_t *o);
int lacc_camp_trade_write(const lacc_store_t *st, char what, const char *a, int k, ltr_res_t *o);

/* ---------------- Aktionen (blockierend) ----------------
 * Rueckgabe 0 = ok, sonst Fehler mit Code in err (API-Code oder net/pin/off/
 * bad/timeout/state/denied/no_account). Gespeichertes Konto wird bei Erfolg
 * im Ordner dir aktualisiert (create/login/discord_login/transfer/recovery),
 * bei delete/forget entfernt. */
int lacc_op_check(const lacc_srv_t *s, const char *name, int *available, char *err, size_t ecap);
int lacc_op_create(const lacc_srv_t *s, const char *dir, const char *name, lacc_store_t *st,
                   char *err, size_t ecap);
/* W487: create mit optionalem Gamertag (NULL/"" = ohne). gt (darf NULL sein) bekommt gesetzten Gamertag bzw.
 * gamertag_error; Fehler "gamertag_refused" (kein Konto angelegt) mit gt->status. Ungueltiger Gamertag lokal:
 * "invalid_gamertag" (kein Netz). */
int lacc_op_create_gt(const lacc_srv_t *s, const char *dir, const char *name, const char *gamertag, lacc_store_t *st,
                      lacc_gtset_t *gt, char *err, size_t ecap);
/* W487: Rumpf von create (rein, Selbsttest): {"name":"..."[,"gamertag":"..."]} mit JSON-Maskierung. */
void lacc_create_body(const char *name, const char *gamertag, char *out, size_t cap);
int lacc_op_status(const lacc_srv_t *s, const lacc_store_t *st, lacc_status_t *o, char *err,
                   size_t ecap);
/* W487: Antwort von status -> o (rein, Selbsttest/Fuzzer). Gamertag nur, wenn lacc_valid_gamertag. */
void lacc_status_parse(const char *body, lacc_status_t *o);
/* W487: gamertag_check (offen, ohne Anmeldung). name und/oder suggest (NULL/"" = weglassen). */
int lacc_op_gamertag_check(const lacc_srv_t *s, const char *name, const char *suggest, lacc_gtcheck_t *o,
                           char *err, size_t ecap);
int lacc_gtcheck_parse(const char *body, lacc_gtcheck_t *o); /* rein; 0 = gueltig */
void lacc_gtcheck_body(const char *name, const char *suggest, char *out, size_t cap); /* rein */
/* W487: gamertag_set (angemeldet, Nonce + HMAC wie login_set). o (darf NULL sein): Ergebnis bzw. Ablehnung. */
int lacc_op_gamertag_set(const lacc_srv_t *s, const lacc_store_t *st, const char *name, lacc_gtset_t *o,
                         char *err, size_t ecap);
/* W487: Antwort (Erfolg oder gamertag_refused) -> o (rein). */
void lacc_gtset_parse(const char *body, lacc_gtset_t *o);
int lacc_op_login_set(const lacc_srv_t *s, const lacc_store_t *st, const char *login,
                      const char *password, char *err, size_t ecap);
int lacc_op_login(const lacc_srv_t *s, const char *dir, const char *login, const char *password,
                  lacc_store_t *st, char *err, size_t ecap);
int lacc_op_transfer(const lacc_srv_t *s, const char *dir, const char *code, lacc_store_t *st,
                     char *err, size_t ecap);
int lacc_op_recovery(const lacc_srv_t *s, const char *dir, const char *code, lacc_store_t *st,
                     char *err, size_t ecap);
int lacc_op_logout_all(const lacc_srv_t *s, const char *dir, lacc_store_t *st, char *err, size_t ecap);
int lacc_op_delete(const lacc_srv_t *s, const char *dir, lacc_store_t *st, char *err, size_t ecap);
/* Discord: login_mode 0 = verknuepfen (Konto st noetig), 1 = auf diesem PC anmelden.
 * Oeffnet den Standardbrowser (Testmodus SB_TEST_NO_BROWSER=1: URL auf stdout als
 * "[discord-url] ..."), wartet auf die Loopback-Rueckleitung (timeout_ms), schickt
 * Code + verifier an die Konto-API. cancel (darf NULL sein): != 0 bricht ab. */
int lacc_op_discord(const lacc_srv_t *s, const char *dir, int login_mode, lacc_store_t *st,
                    int timeout_ms, volatile long *cancel, char *err, size_t ecap);

/* W537 LAUNCHER-SLIM: Browser-Oeffnen ersetzen. Im Hilfsprogramm sb_account.exe gesetzt: die Autorisierungs-URL geht
 * an den Launcher, der den Browser selbst oeffnet (wie bisher aus dem Vordergrund-Prozess). NULL = ShellExecute bzw.
 * Testausgabe "[discord-url]". Rueckgabe 0 = geoeffnet. */
typedef int (*lacc_url_fn)(const char *url);
extern lacc_url_fn g_lacc_open_url;

/* ---------------- Loopback-Empfaenger (Discord-Rueckleitung) ---------------- */
/* Oeffnet 127.0.0.1:port (0 = frei; *actual = Port). Rueckgabe Socket oder -1. */
long long lacc_loop_open(int port, int *actual);
/* Wartet auf GET <path>?code=..&state=..; falscher state -> err "state".
 * 0 = Code erhalten. Antwortet mit kurzer Bestaetigungsseite (DE/EN). */
int lacc_loop_wait(long long sock, const char *state, int timeout_ms, volatile long *cancel,
                   char *code, size_t ccap, char *err, size_t ecap);
void lacc_loop_close(long long sock);

/* ---------------- Kindprozess-Umgebung ---------------- */
/* Neuer Unicode-Umgebungsblock = eigene Umgebung (ohne alte name=) + name=value,
 * sortiert. free() durch den Aufrufer. Die eigene Prozessumgebung bleibt unveraendert. */
wchar_t *lacc_env_block(const char *name, const char *value);
/* W344: Laenge eines Umgebungsblocks in Zeichen bis einschliesslich des doppelten Nullzeichens (NULL -> 0). */
size_t lacc_env_len(const wchar_t *env);
/* W344: ganzen Block (alle Eintraege, nicht nur den ersten) mit Nullen ueberschreiben bzw. zusaetzlich freigeben. */
void lacc_env_wipe(wchar_t *env);
void lacc_env_free(wchar_t *env);

/* ---------------- CLI + Selbsttest ---------------- */
/* Steelbound --steelnet <aktion> [args]; argv ab der Aktion. Rueckgabe Exitcode. */
int lacc_cli(const char *client_dir, int argc, char **argv);
void lacc_selftest(int *pass, int *fail);

#ifdef __cplusplus
}
#endif
