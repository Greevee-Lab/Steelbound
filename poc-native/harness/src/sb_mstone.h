#pragma once
/* sb_mstone.h - W713 PROTON-DIAG: Start-Meilensteine (Windows und Wine identisch, damit vergleichbar).
 *
 * Kette (feste Reihenfolge, Namen sind Teil des Berichtsformats):
 *   Launcher (Steelbound.exe, Datei start_launcher.txt):
 *     launcher  Launcher laeuft (Dauer = seit Prozessstart)
 *     settings  Einstellungsordner/user.cfg beschreibbar
 *     gamedata  Spielabbild gefunden und lesbar (Code: SB_MSG_* Bits - Laufwerk Z:, Gross-/Kleinschreibung, Rechte)
 *     spawn     sb_ldr.exe gestartet (Code: GetLastError bei Fehler)
 *   Spiel (sb_emu.dll, Datei start_game.txt):
 *     loader    sb_emu.dll geladen, Loader auf 0x10000 (Dauer = seit Prozessstart; ldr-Fehler nur als Exitcode 11-16)
 *     config    Konfiguration + Datenordner
 *     d3d11     Fenster + D3D11-Geraet (Code: HRESULT)
 *     shader    d3dcompiler_47 laden + Probe-Uebersetzung (Code: HRESULT)
 *     image     Spielabbild geoeffnet, Fassung geprueft (Code: Exitcode bei Abbruch)
 *     memory    XBE abgebildet, Adressraum-Reservierungen, Kernel bereit
 *     audio     Ausgabe (WASAPI/WinMM) - "skip" ohne Live-Ton, "warn" = still weiter
 *     input     erster Eingabe-Poll des Spiels (Code: SB_MSI_* Pfad)
 *     net       Netz-Sockets (LoC: UDP IPv4/IPv6; SB: "skip", kein Netz)
 *     frame     erstes Bild
 *     menu      Spielschleife laeuft (SB_MS_MENU_FRAMES Bilder nach dem ersten)
 *
 * Datei: klein, je Meilenstein ganz neu geschrieben (WriteFile ohne CRT-Puffer; der Systempuffer ueberlebt Absturz,
 * Einfrieren und Abschuss des Prozesses - FlushFileBuffers waere nur gegen Stromausfall noetig und blockiert). Inhalt nur
 * Namen, Zahlen und Codes, keine Pfade:
 *   SBMS1 role=game pid=1234 ctime=<FILETIME> t0=<Unix-s> last=d3d11 end=0 exit=0 frames=0
 *   ms=loader st=ok t=412 d=412 c=0
 *   ms=d3d11 st=run t=530 d=0 c=0
 * st: ok | fail | skip | warn | run (begonnen, nicht beendet). t = ms seit Prozessstart, d = Dauer des Schritts.
 * Alles Reine (format/parse/eval/cause/chain) ist mit simulierten Zustaenden pruefbar. */
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SB_MS_NONE = 0, SB_MS_LAUNCHER, SB_MS_SETTINGS, SB_MS_GAMEDATA, SB_MS_SPAWN, SB_MS_LOADER, SB_MS_CONFIG,
       SB_MS_D3D11, SB_MS_SHADER, SB_MS_IMAGE, SB_MS_MEMORY, SB_MS_AUDIO, SB_MS_INPUT, SB_MS_NET, SB_MS_FRAME,
       SB_MS_MENU, SB_MS_N };
enum { SB_MSS_NONE = 0, SB_MSS_OK, SB_MSS_FAIL, SB_MSS_SKIP, SB_MSS_WARN, SB_MSS_RUN, SB_MSS_N };
enum { SB_MSR_LAUNCHER = 1, SB_MSR_GAME = 2 };

#define SB_MS_FILE_LAUNCHER "start_launcher.txt"
#define SB_MS_FILE_GAME "start_game.txt"
#define SB_MS_MENU_FRAMES 300u /* "menu": so viele gezeigte Bilder nach dem ersten (SB ~5-10 s, LoC ~10-15 s) */

/* gamedata-Code (Bits) */
#define SB_MSG_DRIVE_Z 0x01u   /* Abbild auf Laufwerk Z: (unter Wine = Unix-Wurzel) */
#define SB_MSG_CASE 0x02u      /* Name auf der Platte weicht nur in Gross-/Kleinschreibung ab */
#define SB_MSG_MISSING 0x04u   /* nicht gefunden */
#define SB_MSG_DENIED 0x08u    /* nicht lesbar (Rechte) */
#define SB_MSG_FOLDER 0x10u    /* entpackter Ordner statt Abbild-Datei */
/* input-Code */
enum { SB_MSI_KBM = 1, SB_MSI_PAD = 2, SB_MSI_SBC_USB = 3, SB_MSI_SBC_BRIDGE = 4 };

typedef struct {
    unsigned t_ms, d_ms, code;
    int st;
} sb_ms_ent;

typedef struct {
    int role;                 /* SB_MSR_* */
    unsigned pid;
    unsigned long long ctime; /* Prozess-Erzeugung (FILETIME, 100 ns) - erkennt wiederverwendete PIDs */
    unsigned t0;              /* Unix-Sekunden beim Oeffnen */
    int last;                 /* zuletzt geschriebener Meilenstein */
    int end;                  /* 0 laeuft, 1 geordnet beendet (Exitcode bekannt), 2 ausgewertet (Launcher) */
    unsigned exit_code;
    unsigned frames;          /* gezeigte Bilder bis "menu" (0 nach "menu" nicht mehr fortgeschrieben) */
    unsigned child_pid;       /* nur Launcher: gestarteter Spielprozess */
    unsigned long long child_ctime;
    int game;                 /* 0 SB, 1 LoC */
    char cmp[21];             /* Spiel: Kurzkennung sb_compat_token ("" = noch keine) */
    int dxvk;                 /* Spiel: 0 unbekannt, 1 nein, 2 ja */
    sb_ms_ent e[SB_MS_N];
} sb_ms_state;

const char *sb_ms_name(int id);        /* NULL = ungueltig */
int sb_ms_from_name(const char *name); /* 0 = unbekannt */
const char *sb_ms_st_name(int st);

/* ---- Zustand (rein) */
void sb_ms_init(sb_ms_state *s, int role);
/* Meilenstein eintragen: now_ms seit Prozessstart. RUN merkt den Beginn (Dauer des Schritts bei OK/FAIL). 1 = geaendert. */
int sb_ms_set(sb_ms_state *s, int id, int st, unsigned code, unsigned now_ms);
int sb_ms_format(const sb_ms_state *s, char *out, int cap); /* Laenge, -1 = zu klein */
int sb_ms_parse(const char *txt, sb_ms_state *s);           /* 1 = gueltig */

/* ---- Auswertung (rein) */
int sb_ms_reached(const sb_ms_state *s, int id);  /* ok/skip/warn */
int sb_ms_failed(const sb_ms_state *s);           /* erster Meilenstein mit fail (0 = keiner) */
int sb_ms_progress(const sb_ms_state *s);         /* hoechster erreichter Meilenstein in Kettenreihenfolge */
/* Schritt, an dem der Start stand: fail > run > erster nicht erreichter nach dem Fortschritt. g darf NULL sein
 * (dann zaehlt nur der Launcher-Teil). 0 = Start vollstaendig (menu erreicht). */
int sb_ms_stop_step(const sb_ms_state *l, const sb_ms_state *g);
/* Frist (s) ohne neuen Meilenstein, nach der der Launcher "Haenger beim Start" annimmt (Tabelle je Schritt). */
unsigned sb_ms_hang_limit_s(int step);
/* Ursache als englischer Kurztext (Bericht/Karte): Schritt, Code, Exitcode (code_known = 0: unbekannt). */
void sb_ms_cause(int step, const sb_ms_state *l, const sb_ms_state *g, unsigned long exit_code, int code_known,
                 char *out, size_t cap);
/* Kette als Textzeilen (CRLF), z. B. fuer info.txt und die Logs. */
int sb_ms_chain_text(const sb_ms_state *l, const sb_ms_state *g, char *out, size_t cap);
/* Exitcode des Spielprozesses: 1 = Startabbruch (vor "menu", kein geordnetes Ende, kein Startfehler mit eigener
 * Meldung), 0 = nichts melden. */
int sb_ms_exit_is_start_fail(const sb_ms_state *l, const sb_ms_state *g, unsigned long exit_code, int code_known);

/* ---- Prozessweiter Schreiber (Client bzw. Launcher) */
/* Datei oeffnen/anlegen (Pfad UTF-16, Ordner muss existieren). role = SB_MSR_*. 1 = ok. */
int sb_ms_open(const wchar_t *path, int role, int game);
void sb_ms_mark(int id, int st, unsigned code); /* schreibt sofort, wenn sich etwas aendert */
void sb_ms_begin(int id);                       /* st=run */
void sb_ms_frame(void);                         /* je gezeigtem Bild: frame beim ersten, menu nach SB_MS_MENU_FRAMES */
void sb_ms_child(unsigned pid, unsigned long long ctime); /* Launcher: gestarteter Prozess */
void sb_ms_compat(const char *tok, int dxvk);   /* Spiel: Kurzkennung + DXVK (0 unbekannt, 1 nein, 2 ja) */
void sb_ms_end(unsigned exit_code, int how);   /* end=how (1 geordnet, 2 ausgewertet) */
void sb_ms_close(void);
typedef void (*sb_ms_log_fn)(const char *line);
void sb_ms_set_log(sb_ms_log_fn fn);            /* je Aenderung eine Zeile "d3d11 ok at 530 ms, took 120 ms, code 0xB000" */
int sb_ms_snapshot(sb_ms_state *out);           /* Kopie des aktuellen Zustands (1 = offen) */
int sb_ms_read(const wchar_t *path, sb_ms_state *s); /* 1 gueltig, 0 keine Datei, -1 verworfen */
int sb_ms_write_file(const wchar_t *path, const sb_ms_state *s); /* ganz neu schreiben (Launcher/Selbsttest) */
unsigned long long sb_ms_proc_ctime(void *process); /* Erzeugungszeit eines Prozesses (0 = unbekannt) */

#ifdef __cplusplus
}
#endif
