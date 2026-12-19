/* launcher_gbanana.h - W650 PACK-MGR: Client fuer den oeffentlichen Katalog auf GameBanana (ohne Fenster).
 *
 * Steelbound hostet, kuratiert und laedt nichts hoch: der Launcher liest nur die oeffentliche API (ohne Konto,
 * ohne Login, ohne personenbezogene Daten; User-Agent Steelbound-Launcher/<Version>) und installiert Pakete, die
 * Nutzer selbst auf GameBanana ablegen. Netz nur auf ausdruecklichen Wunsch (Reiter Community oeffnen, suchen,
 * laden, Update-Pruefung) - nie im Hintergrund.
 *
 * Sicherheit: nur HTTPS, Host-Allowlist (gamebanana.com, files.gamebanana.com, filecacheNN.gamebanana.com,
 * images.gamebanana.com) auch fuer jede Weiterleitung (eigene Weiterleitungs-Schleife, max. 5), nur Status 200
 * wird angenommen, 429/5xx -> bis zu 3 Wiederholungen (2/5/10 s, Retry-After), Groessenlimits je Antwort,
 * Download mit Groessen- und MD5-Pruefung, Entpacken mit Zip-Slip-/Geraete-/Endungs-/Bomben-Schutz, danach die
 * Pack-Pruefung des Launchers (wie "+ Add pack..."). Transport und Pause sind fuer die Selbsttests austauschbar
 * (Attrappen-Antworten, kein Internet). */
#ifndef LAUNCHER_GBANANA_H
#define LAUNCHER_GBANANA_H

#include <windows.h>
#include <stddef.h>
#include <time.h>

/* Fehler-/Ergebniscodes (stabil; Text: lgb_err_code -> gui.gb_err_<code>) */
enum {
    LGB_OK = 0,
    LGB_E_NET,      /* keine Verbindung */
    LGB_E_BUSY,     /* 429/5xx nach allen Wiederholungen */
    LGB_E_HTTP,     /* anderer Status als 200 */
    LGB_E_HOST,     /* Host/URL nicht erlaubt (auch Weiterleitung) */
    LGB_E_REDIR,    /* zu viele Weiterleitungen */
    LGB_E_TOOBIG,   /* Antwort/Datei ueber dem Limit */
    LGB_E_BADJSON,  /* Antwort unlesbar */
    LGB_E_CANCEL,   /* abgebrochen */
    LGB_E_SIZE,     /* Groesse passt nicht zu _nFilesize */
    LGB_E_MD5,      /* MD5 passt nicht zu _sMd5Checksum */
    LGB_E_IO,       /* Datei schreiben/lesen */
    LGB_E_FORMAT,   /* 7z/rar/unbekannt */
    LGB_E_ZIP,      /* ZIP kaputt/verschluesselt/CRC */
    LGB_E_UNSAFE,   /* Pfad unsicher (absolut, .., Laufwerk, ADS, Geraetename) */
    LGB_E_DENY,     /* verbotene Endung (exe, dll, bat, ps1, js ...) */
    LGB_E_BOMB,     /* zu viele Eintraege / zu gross / Verhaeltnis */
    LGB_E_NOPACK,   /* kein Pack im Archiv */
    LGB_E_MULTI,    /* mehr als ein Pack im Archiv */
    LGB_E_CHECK,    /* Pack-Pruefung rot */
    LGB_E_GAME,     /* Pack fuer das andere Spiel */
    LGB_E_UNAVAIL,  /* Datei nicht (mehr) angeboten: trashed/withheld/ungescannt */
    LGB_E_N
};
const char *lgb_err_code(int e); /* "net", "busy", ... */

/* ---------------- Transport ---------------- */
typedef struct {
    int status;          /* HTTP-Status, 0 = keine Antwort */
    char location[1024]; /* Location (Weiterleitung) */
    int retry_after;     /* Sekunden, -1 = fehlt */
    long long length;    /* Content-Length, -1 = fehlt */
    int ranges;          /* 1 = Accept-Ranges: bytes */
    char host[128];      /* Host der Antwort (Bericht/Tests) */
} lgb_resp_t;
/* Datensenke: data == NULL -> neu beginnen (Wiederholung). Rueckgabe 0 = abbrechen (Limit, Schreibfehler). */
typedef int (*lgb_sink_fn)(void *ctx, const void *data, size_t n);
/* Eine Anfrage ohne Weiterleitung. Body nur bei Status 200 an die Senke. head = 1: nur Kopf.
 * Rueckgabe LGB_OK (Antwort gelesen, r->status gesetzt), LGB_E_NET, LGB_E_CANCEL, LGB_E_IO (Senke brach ab). */
typedef int (*lgb_transport_fn)(void *tctx, const char *url, int head, lgb_resp_t *r, lgb_sink_fn sink,
                                void *sctx, volatile LONG *cancel);

typedef struct {
    lgb_transport_fn tr;
    void *tctx;
    void (*sleep_ms)(DWORD ms, volatile LONG *cancel); /* Pause zwischen Wiederholungen (Tests: ohne Warten) */
    volatile LONG *cancel;
    char ua[64];
    int nreq;            /* Transport-Aufrufe dieses Clients */
    int nretry;          /* Wiederholungen */
    DWORD slept_ms;      /* Summe der Pausen (Tests) */
    void *winhttp;       /* WinHTTP-Sitzung (lazy) */
    int no_cache;        /* 1 = Speicher-Cache umgehen (Knopf "Refresh") */
} lgb_client_t;

void lgb_client_init(lgb_client_t *c, const char *version); /* echter Transport (WinHTTP) */
void lgb_client_free(lgb_client_t *c);
extern volatile LONG g_lgb_requests;   /* alle Transport-Aufrufe des Prozesses (Test: Reiter Installiert = 0) */
void lgb_cache_clear(void);            /* 10-min-Speicher-Cache leeren */

/* URL-Pruefung: Art der ersten Anfrage */
enum { LGB_K_API = 0, LGB_K_FILE = 1, LGB_K_IMG = 2 };
int lgb_host_ok(const char *host);              /* Allowlist (ohne Port, klein/gross egal) */
int lgb_url_ok(const char *url, int kind);      /* 1 = erlaubt (kind < 0: nur Host-Allowlist) */
/* GET mit Allowlist, Weiterleitungen, Wiederholungen. final darf NULL sein. */
int lgb_get(lgb_client_t *c, const char *url, int kind, lgb_sink_fn sink, void *sctx, lgb_resp_t *final);
int lgb_head(lgb_client_t *c, const char *url, int kind, lgb_resp_t *final); /* Doku (Accept-Ranges) */
/* GET in den Speicher (max Bytes); *out mit free freigeben; API-Antworten 10 min im Speicher-Cache */
int lgb_get_mem(lgb_client_t *c, const char *url, int kind, size_t max, char **out, size_t *n);

/* ---------------- Katalog ---------------- */
#define LGB_PERPAGE 10
#define LGB_MAXFILES 16
/* W892 Nachtrag 2: Art eines Eintrags (aus der Kategorie des Mod-Eintrags, nicht aus Mod/Categories) */
enum { LGB_KIND_PACK = 0, LGB_KIND_CONTROLS, LGB_KIND_LOADOUT, LGB_KIND_COLORS /* W897 2c */, LGB_KIND_INSIG /* W928 */,
       LGB_KIND_N };
#define LGB_KIND_LOC_ONLY(k) ((k) == LGB_KIND_LOADOUT || (k) == LGB_KIND_COLORS || (k) == LGB_KIND_INSIG) /* nur Line of Contact */
/* W894 MODS: Browse "All" - jede Art (lgb_list_kind ohne Filter); ALL_NOVT = alle ausser VT-Konfigurationen (SB) */
#define LGB_KIND_ALL (-1)
#define LGB_KIND_ALL_NOVT (-2)
#define LGB_SCAN_PERPAGE 50 /* Hoechstwert der API (_nPerpage) */
#define LGB_SCAN_PAGES 8    /* Katalog je Spielseite bis 400 Eintraege, darueber Hinweis (capped) */
#define LGB_GAME_LOC 26692  /* Spielseite "Steel Battalion: Line of Contact" (Suche findet sie nicht) */
/* neutral, kein "Featured"; W894 Nachtrag 2: + Most liked (Generic_MostLiked, live geprueft 14.12.) */
enum { LGB_SORT_UPDATED = 0, LGB_SORT_NEW, LGB_SORT_DOWNLOADS, LGB_SORT_LIKES, LGB_SORT_NAME, LGB_SORT_N };
const char *lgb_sort_api(int sort); /* Generic_LatestModified ... */

typedef struct {
    int id;
    char name[128];
    char submitter[64];
    char version[32];
    char cat_name[64];
    int cat_id;
    long long t_added, t_mod;
    char thumb[300]; /* images.gamebanana.com/... (_sFile220 bzw. _sFile100), "" = keins */
    int kind;        /* LGB_KIND_* aus _aRootCategory/_aCategory (lgb_cat_kind) */
    int likes, views; /* W894 Nachtrag 2: _nLikeCount / _nViewCount (fehlt = 0; Downloads stehen nicht im Katalog) */
} lgb_mod_t;

typedef struct {
    lgb_mod_t mods[LGB_PERPAGE];
    int n;
    int total;    /* _nRecordCount */
    int complete; /* _bIsComplete */
    int capped;   /* lgb_list_kind: Katalog groesser als LGB_SCAN_PAGES * LGB_SCAN_PERPAGE (Liste unvollstaendig) */
} lgb_list_t;

/* Datei eines Mods */
enum { LGB_FS_OK = 0, LGB_FS_SUFFIX, LGB_FS_SCAN, LGB_FS_AV };
typedef struct {
    int id;
    char name[160];
    long long size;
    long long t_added;
    char md5[33];
    char url[160];  /* https://gamebanana.com/dl/<id> */
    char desc[256]; /* _sDescription (falls vorhanden) */
    char version[32]; /* _sVersion der Datei bzw. aus dem Namen <id>-<version>.zip */
    int archived;
    int state;      /* LGB_FS_* (0 = installierbar) */
} lgb_file_t;

typedef struct {
    int id;
    int trashed, withheld;
    char license[256]; /* Text (HTML entfernt) */
    char name[128], submitter[64], version[32];
    long long t_added, t_mod;
    int downloads, likes; /* W894 Nachtrag 2: _nDownloadCount / _nLikeCount der Profilseite (fehlt = 0) */
    char text[4096];    /* Beschreibung (Tags entfernt) */
    char credits[512];
    int nfiles;
    lgb_file_t files[LGB_MAXFILES];
} lgb_detail_t;

int lgb_list(lgb_client_t *c, int game_id, int cat_id, const char *search, int sort, int page, lgb_list_t *out);
/* W892 Nachtrag 2: Liste einer Art ohne Kategorie-ID. Der Katalog der Spielseite (Suche + Sortierung serverseitig) wird
 * in Seiten zu 50 geholt (hoechstens LGB_SCAN_PAGES, 10-min-Cache), jeder Eintrag nach seiner Kategorie eingeordnet
 * (lgb_cat_kind) und clientseitig in Seiten zu LGB_PERPAGE geteilt; total = Eintraege dieser Art. */
int lgb_list_kind(lgb_client_t *c, int game_id, int kind, const char *search, int sort, int page, lgb_list_t *out);
/* Kategoriename -> Art: "Controls" -> CONTROLS, "Loadouts"/"VT configurations"/"VT configs" -> LOADOUT,
 * W897 2c: "Color Pattern(s)"/"VT color schemes"/"VT colors" -> COLORS, sonst PACK
 * (Leerzeichen am Rand, gross/klein egal, nur ASCII) */
int lgb_cat_kind(const char *name);
int lgb_profile(lgb_client_t *c, int mod_id, lgb_detail_t *d);   /* ProfilePage (Detail + Dateien) */
int lgb_files(lgb_client_t *c, int mod_id, lgb_detail_t *d);     /* DownloadPage (Update-Pruefung) */
/* Auswertung ohne Netz (auch fuer die Tests) */
int lgb_parse_list(const char *js, size_t n, int cat_id, lgb_list_t *out);
int lgb_parse_detail(const char *js, size_t n, lgb_detail_t *d); /* ProfilePage oder DownloadPage */
int lgb_file_installable(const lgb_file_t *f);
int lgb_installable_count(const lgb_detail_t *d);  /* 0 -> grau "Kein Steelbound-Pack-Format" */
int lgb_newest_file(const lgb_detail_t *d);        /* Index der neuesten installierbaren Datei, -1 = keine */
void lgb_html_to_text(const char *in, char *out, size_t cap, int one_line);
void lgb_mod_url(int mod_id, char *out, size_t cap);    /* Ansehen */
void lgb_report_url(int mod_id, char *out, size_t cap); /* Melden (Seite auf GameBanana, kein eigenes Formular) */

/* ---------------- Spielseite finden ---------------- */
enum { LGB_GS_NONE = 0, LGB_GS_CFG, LGB_GS_FOUND, LGB_GS_AMBIG, LGB_GS_ERR };
typedef struct {
    int id;        /* Spiel-ID (0 = keine) */
    int state;     /* LGB_GS_* */
    int cached;    /* 1 = aus dem 24-h-Cache (keine Anfrage) */
    int err;       /* bei LGB_GS_ERR */
    int builtin;   /* 1 = eingebaute ID (LoC: LGB_GAME_LOC), ohne Anfrage */
} lgb_game_t;
extern const char *const kLgbTitles[2]; /* 0 SB, 1 LoC */
void lgb_norm_title(const char *in, char *out, size_t cap);
int lgb_parse_game_search(const char *js, size_t n, const char *title, int *id, int *matches);
/* game 0 = SB, 1 = LoC; cfg_id > 0 gewinnt immer; LoC sonst eingebaut LGB_GAME_LOC (state FOUND, builtin, ohne Netz);
 * SB: Suche, cache_path = Datei im Launcher-Datenordner (24 h) */
void lgb_resolve_game(lgb_client_t *c, int game, int cfg_id, const char *cache_path, time_t now, lgb_game_t *out);

/* ---------------- Download + Pruefung ---------------- */
typedef void (*lgb_prog_fn)(void *ctx, long long done, long long total);
int lgb_download(lgb_client_t *c, const lgb_file_t *f, const char *dst_u8, long long max_bytes, lgb_prog_fn prog,
                 void *pctx);
int lgb_md5_file(const char *path_u8, char hex[33]);
void lgb_md5_buf(const void *p, size_t n, char hex[33]);

typedef struct {
    long long max_total;  /* Gesamtgroesse entpackt */
    int max_entries;
    int max_ratio;        /* je Eintrag ab 1 MB */
} lgb_limits_t;
void lgb_limits_default(lgb_limits_t *l, long long max_bytes);
/* W892: Austausch-Zip (eine .sbcontrols/.sbloadout.json + README/LICENSE) - Download und Eintraege eng begrenzt */
#define LGB_SHARE_MAX_DL (4LL * 1024 * 1024)
#define LGB_SHARE_MAX_ENTRIES 32
/* Heruntergeladene Datei (Name auf GameBanana) -> genau ein .sbpack in work_dir (out_pack). .sbpack direkt,
 * .zip (stored/deflate) mit genau einem .sbpack oder einem Ordner mit manifest.json (wird als .sbpack gepackt).
 * detail: Name des betroffenen Eintrags. */
int lgb_prepare(const char *dl_u8, const char *gb_name, const char *work_dir_u8, const lgb_limits_t *lim,
                char *out_pack, size_t cap, char *detail, size_t dcap, volatile LONG *cancel);
int lgb_entry_name_ok(const char *name);     /* 0 = unsicher (Zip-Slip, Geraet, ADS ...) */
/* W892 SHARE: Austausch-Zip (Steuerung .sbcontrols / VT-Konfiguration .sbloadout.json) -> genau eine Datei mit Endung
 * ext (hoechstens max_file Byte) als <work>/candidate<ext>; sonst nur README/LICENSE/.txt/.md im Archiv (werden nicht
 * entpackt), alles andere LGB_E_DENY. Nur .zip. Danach prueft der Aufrufer den Inhalt mit dem Parser des Datei-Imports. */
int lgb_prepare_file(const char *dl_u8, const char *ext, long long max_file, const char *work_dir_u8,
                     const lgb_limits_t *lim, char *out, size_t cap, char *detail, size_t dcap, volatile LONG *cancel);
int lgb_outer_suffix_ok(const char *name);   /* erlaubte Endungen im aeusseren Archiv */
/* W928 Nachtrag 1: Eintragsname (vom Pack-Autor) sicher fuer Statuszeilen - Steuer-/Bidi-/Nullbreite-Zeichen und
 * ungueltiges UTF-8 -> '?', an Zeichengrenze auf hoechstens LGB_DETAIL_MAX Bytes gekuerzt. Alle detail-Ausgaben der
 * Zip-Leser laufen hierueber. d darf NULL sein. */
#define LGB_DETAIL_MAX 120
void lgb_safe_detail(char *d, size_t cap, const char *s);
/* W928 Teil 2: kleines Zip (Insignien-Pack) ganz in den Speicher, Regeln wie lgb_prepare_file (nur .zip, sichere Namen,
 * keine Links, nicht verschluesselt, stored/deflate, Anzahl/Summe nach lim, je Eintrag <= max_entry). cb je Datei
 * (Ordner/Systemreste uebersprungen); Rueckgabe != LGB_OK bricht ab und wird durchgereicht, detail = Eintragsname. */
typedef int (*lgb_zip_cb)(void *ctx, const char *name, const unsigned char *data, size_t n);
int lgb_zip_each(const char *zip_u8, const lgb_limits_t *lim, long long max_entry, lgb_zip_cb cb, void *ctx, char *detail,
                 size_t dcap);

/* ---------------- Herkunft + Updates ---------------- */
typedef struct {
    int mod_id, file_id;
    long long t_file;
    char md5[33];
    char file_name[160];
    char pack_id[128], pack_version[32];
    long long installed;
} lgb_origin_t;
void lgb_origin_path(const char *pack_path_u8, char *out, size_t cap); /* <pack>.gamebanana.json */
int lgb_origin_write(const char *pack_path_u8, const lgb_origin_t *o);
int lgb_origin_read(const char *pack_path_u8, lgb_origin_t *o);       /* 1 = vorhanden */
/* Neuere Datei auf GameBanana als die installierte? Index oder -1 (trashed/withheld/ungescannt zaehlen nicht).
 * W895: file_id 0 (mitgelieferter Mod, Datei-ID unbekannt) -> neueste Datei mit anderer MD5 als o->md5 (sonst -1). */
int lgb_update_file(const lgb_origin_t *o, const lgb_detail_t *d);
int lgb_ver_cmp(const char *a, const char *b); /* <0, 0, >0 (SemVer-artig, Zahlen je Teil) */
enum { LGB_INST_NEW = 0, LGB_INST_UPGRADE, LGB_INST_DOWNGRADE, LGB_INST_SAME, LGB_INST_REINSTALL };
/* Entscheidung ueber die Manifest-id: installiert (version, md5) gegen neu */
int lgb_install_decide(int have, const char *old_ver, const char *old_md5, const char *new_ver, const char *new_md5);

void lgb_selftest(int *pass, int *fail); /* nur Test-/Entwickler-Launcher (launcher_gbanana_test.c) */

#endif
