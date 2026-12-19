#pragma once
/* sb_crashtel.h - W522 CRASH-TELEMETRY: anonyme Absturzklasse mit Ort fuer den Netzbericht (nur mit Zustimmung).
 *
 * Weg der Daten (der abstuerzende Prozess sendet nie selbst):
 *   1. Absturz/Haenger/Geraeteverlust (sb_crash.c): kleiner fester Datensatz in <Ausgabeordner>\net_crash.txt, nur
 *      mit net_report=1. Nur vorab berechnete Pfade, Stack-Puffer, eine Datei schreiben - keine Allokation, kein
 *      Warten. Fehler hier aendern nichts am bisherigen Bericht (Minidump, info.txt).
 *   2. Launcher (ueberlebt den Absturz): ordnet nach Prozessende den Exitcode ein (sbct_launcher_note) - ergaenzt
 *      einen vorhandenen Datensatz um "xc" bzw. legt ihn an (von aussen beendet, Fenster zu ohne geordnetes Ende,
 *      Absturz ohne Datensatz). Der Launcher sendet nichts.
 *   3. Naechster LoC-Start mit steelnet und Zustimmung (loc_tun_netrep.c nr_start): Datensatz lesen und streng
 *      pruefen, als net_report "crash" einreihen, Datei loeschen. Startet niemand mehr das Spiel, kommt nichts an.
 *
 * Inhalt (nur Codes und Zahlen, steelnet PROTOKOLL.md "W522"): Klasse, Ausnahmecode, Lesen/Schreiben/Ausfuehren,
 * Modul als feste Kennung (Fremdmodule -> "other", Grafiktreiber nur als Hersteller) + RVA im Modul (Gastcode: die
 * Gast-EIP), Bucket = FNV-1a ueber Modul+RVA der obersten Rahmen, Phase, SB/LoC, Laufzeit- und Speicherklasse,
 * DXGI-Grund, Renderer-Bits, GPU-Hersteller (PCI-ID), Version, Fassung, Neustart-Merker. Nie: Pfade, Modulnamen
 * von Fremdprogrammen, Register ausser EIP/RVA, Speicherinhalt, Namen, Eingaben.
 *
 * Datei (nur lokal, eine Zeile): "SBCT1 ts=<Unix-s> cls=av exc=c0000005 acc=w mod=sb_emu rva=0001a2b3 ..." -
 * ts bleibt lokal (nur fuer den Neustart-Merker "rs"). Der Leser verwirft die ganze Zeile bei unbekanntem
 * Schluessel oder Wert. */
#include <windows.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SBCT_FILE "net_crash.txt"
#define SBCT_FILE_TMP "net_crash.txt.tmp" /* W858: Zwischendatei des atomaren Schreibens (sbct_write) */
#define SBCT_MARK "net_report_run.txt" /* Laufmarke von loc_tun_netrep.c (W496) */
#define SBCT_RESTART_S 120              /* Neustart-Merker: naechster Start innerhalb von 2 Minuten */
/* W757 REPORT-FLUSH: Warteschlange des Clients (W496) und Versand-Ablage des Launchers (gehoert nur ihm) */
#define SBCT_QFILE "net_report_q.txt"
#define SBCT_SFILE "net_report_send.txt"
#define SBCT_QLINE 1000 /* hoechste Zeilenlaenge (Dienst: Bericht bis 1024 Byte) */

enum { SBCT_C_NONE = 0, SBCT_C_EXIT_OK, SBCT_C_CLOSED, SBCT_C_KILLED, SBCT_C_HANG, SBCT_C_GPU_LOST, SBCT_C_AV,
       SBCT_C_STACK, SBCT_C_OOM, SBCT_C_ABORT, SBCT_C_OTHER, SBCT_C_N };
enum { SBCT_M_NONE = 0, SBCT_M_SB_EMU, SBCT_M_SB_LDR, SBCT_M_GAME, SBCT_M_D3D11, SBCT_M_DXGI, SBCT_M_D3DCOMP,
       SBCT_M_NTDLL, SBCT_M_KERNEL, SBCT_M_CRT, SBCT_M_AMD, SBCT_M_NVIDIA, SBCT_M_INTEL, SBCT_M_OTHER, SBCT_M_N };
enum { SBCT_P_NONE = 0, SBCT_P_MENU, SBCT_P_LOBBY, SBCT_P_LOADING, SBCT_P_MATCH, SBCT_P_DEBRIEF, SBCT_P_N };
enum { SBCT_D_NONE = 0, SBCT_D_OK, SBCT_D_HUNG, SBCT_D_REMOVED, SBCT_D_RESET, SBCT_D_DRIVER, SBCT_D_INVALID,
       SBCT_D_OOM, SBCT_D_OTHER, SBCT_D_N };
enum { SBCT_G_NONE = 0, SBCT_G_SB, SBCT_G_LOC };
enum { SBCT_A_NONE = 0, SBCT_A_READ, SBCT_A_WRITE, SBCT_A_EXEC };
enum { SBCT_E_NONE = 0, SBCT_E_COMMUNITY, SBCT_E_PRIVATE };

/* Renderer-/Experimental-Bits (feste Bedeutung, PROTOKOLL.md "W522") */
#define SBCT_RB_SHADING 0x01u   /* shading=1 */
#define SBCT_RB_INTERP 0x02u    /* interp_fps > 0 */
#define SBCT_RB_REMASTER 0x04u  /* remaster=1 */
#define SBCT_RB_HDTEX 0x08u     /* hd_textures=1 (mit remaster) */
#define SBCT_RB_AA 0x10u        /* aa_mode > 0 */
#define SBCT_RB_MONFX 0x20u     /* monitor_fx = 1 */
#define SBCT_RB_FULL 0x40u      /* window_mode != 0 (randlos/exklusiv) */
#define SBCT_RB_VR 0x80u        /* vr_enable=1 */
#define SBCT_RB_MASK 0xFFu

typedef struct sbct_rec {
    unsigned ts;    /* Unix-Sekunden des Ereignisses (nur lokal) */
    int cls;        /* SBCT_C_* */
    int xc;         /* Einordnung des Launchers nach dem Exitcode (SBCT_C_*, 0 = keine) */
    unsigned exc;   /* Ausnahmecode (0 = keiner) */
    int acc;        /* SBCT_A_* */
    int mod;        /* SBCT_M_* */
    unsigned rva;   /* Offset im Modul bzw. Gast-EIP (mod = game) */
    unsigned bkt;   /* Bucket (0 = keiner) */
    int ph;         /* SBCT_P_* */
    int game;       /* SBCT_G_* */
    int rt;         /* Laufzeitklasse 1..5 (0 = unbekannt): <1, 1-5, 5-15, 15-60, >60 min */
    int mem;        /* Speicherklasse 1..4 (0 = unbekannt): <1, 1-2, 2-3, >3 GB belegter Adressraum */
    int dxr;        /* SBCT_D_* */
    unsigned rb;    /* SBCT_RB_* */
    unsigned gpu;   /* PCI-Hersteller-ID (0 = unbekannt) */
    int ed;         /* SBCT_E_* */
    char ver[17];   /* [0-9A-Za-z.+-]{1,16} oder leer */
    /* W713 PROTON-DIAG: Laufzeitumgebung und Start-Meilenstein (aeltere Dienste verwerfen unbekannte Felder still) */
    char cmp[21];   /* Kurzkennung sb_compat_token ([a-z0-9.-]{1,20}) oder leer */
    int dxvk;       /* 0 unbekannt, 1 nein, 2 ja (Datei/JSON: 0/1) */
    int ms;         /* SB_MS_* (sb_mstone.h): Schritt, an dem der Start stand; SB_MS_MENU = Start vollstaendig */
    /* W746 INTEL-GPU-CRASH: Adressraum, Grafikspeicher, Treiberstand, Werfer einer C++-Ausnahme (nur Codes/Zahlen) */
    int thr;        /* SBCT_M_*: Modul der Ausnahme-Beschreibung (ThrowInfo) einer C++-Ausnahme (e06d7363) */
    int cxx;        /* SBCT_X_*: Art der C++-Ausnahme */
    int vfb;        /* groesster freier Adressraum-Block 1..4: <64 MB, 64-256 MB, 256 MB-1 GB, >=1 GB (0 = unbekannt) */
    int vram;       /* eigener Grafikspeicher 1..4: <512 MB (Chipsatzgrafik), 512 MB-2 GB, 2-8 GB, >=8 GB */
    int rthr;       /* 0 unbekannt, 1 ohne Render-Thread (keine treibereigenen Command Lists), 2 mit (Datei/JSON: 0/1) */
    char drv[24];   /* Treiberversion der Grafik (UMD) "a.b.c.d", je 0..65535, oder leer */
} sbct_rec;

enum { SBCT_X_NONE = 0, SBCT_X_BAD_ALLOC, SBCT_X_STD, SBCT_X_OTHER, SBCT_X_N };

/* Namen der Codes (NULL = ungueltig/0) */
const char *sbct_cls_name(int c);
const char *sbct_mod_name(int m);
const char *sbct_ph_name(int p);
const char *sbct_dxr_name(int d);
const char *sbct_rt_name(int r);
const char *sbct_mem_name(int m);

/* Einordnung */
int sbct_exc_cls(unsigned code);                    /* Ausnahmecode -> SBCT_C_* */
int sbct_mod_from_name(const char *base);           /* Dateiname eines Moduls (ohne Pfad) -> SBCT_M_* */
int sbct_mod_at(uintptr_t addr, unsigned *rva);     /* Adresse -> Modul + RVA (Gastbereich -> game, rva = EIP) */
unsigned sbct_bucket(int mod, unsigned rva, const CONTEXT *cx); /* FNV-1a ueber Modul+RVA und bis zu 4 Ruecksprungstellen */
unsigned sbct_bucket_frames(const int *mod, const unsigned *rva, int n); /* dasselbe ueber fertige Rahmen (Haenger) */
int sbct_is_sys(int mod);                           /* ntdll/kernel/crt: Wartestellen, fuer den Ort uebersprungen */
int sbct_rt_class(unsigned secs);
int sbct_mem_class(void);                           /* belegter Adressraum des Prozesses */
/* W746: groesster freier Block (VirtualQuery, keine Allokation) bzw. Klasse aus MB; Grafikspeicher-Klasse aus MB */
int sbct_vfb_class(void);
int sbct_vfb_class_mb(unsigned mb);
/* W811: Adressraum des eigenen Prozesses in MB (belegt/frei aus GlobalMemoryStatusEx, groesster freier Block per
 * VirtualQuery, keine Allokation - im Absturz-Handler aufrufbar). 0 = nicht lesbar. sbct_va_line: eine Zeile Text. */
typedef struct { unsigned total_mb, used_mb, free_mb, big_mb; } sbct_va_t;
int sbct_va_stat(sbct_va_t *v);
void sbct_va_line(const sbct_va_t *v, char *o, size_t cap);
int sbct_vram_class(unsigned mb);
/* W746: C++-Ausnahme (e06d7363, x86): Modul der ThrowInfo + Art (bad_alloc/std/other); 0 = keine/unlesbar */
int sbct_cxx_info(const EXCEPTION_RECORD *er, int *thr);
int sbct_drv_ok(const char *s);                     /* "a.b.c.d" je 1..5 Ziffern (<= 65535); 1 = gueltig */
int sbct_dxr_from_hr(long hr);
unsigned sbct_now(void);                            /* Unix-Sekunden */
void sbct_clean_ver(const char *in, char *out, int cap); /* nur [0-9A-Za-z.+-], 1..16, sonst leer */

/* Phase des laufenden Spiels (LoC: loc_tun_netrep.c, SB: sb_crash.c zur Absturzzeit) */
void sbct_set_phase(int ph);
int sbct_phase(void);

/* Datensatz <-> Zeile bzw. JSON-Felder fuer den net_report */
int sbct_format(char *out, int cap, const sbct_rec *r);        /* Zeile mit '\n'; Laenge, -1 = zu klein */
int sbct_parse(const char *line, sbct_rec *r);                 /* 1 = gueltig, 0 = verworfen */
int sbct_json(char *out, int cap, const sbct_rec *r, unsigned now); /* ",\"cls\":..." (ohne ts); Laenge, -1 */
/* W757: ganze Warteschlangen-Zeile des Berichts "crash" ({"t":"net_report","r":{"v":1,"kind":"crash",...}}), gleich fuer
 * Client und Launcher. r = Datensatz (NULL = nur der Code "crash"); ver/gpu/comm gelten, wenn der Datensatz sie nicht
 * traegt (ver wird bereinigt). Laenge (ohne '\n'), -1 = passt nicht (dann keine Zeile). */
int sbct_report_line(char *out, int cap, const sbct_rec *r, const char *ver, unsigned gpu, int comm, unsigned now);
/* W858: wie sbct_report_line; ohne Datensatz (r = NULL) traegt nd den Grund als Feld "nd": SBCT_ND_MARK = nur die
 * Laufmarke lag (Lauf endete ohne Handler und ohne Launcher-Eintrag: hart beendet, Strom/Neustart, Launcher zu),
 * SBCT_ND_BAD = Datensatz lag, war aber unlesbar (leer/abgeschnitten/ungueltig). 0 = kein Feld (wie bisher). */
enum { SBCT_ND_NONE = 0, SBCT_ND_MARK = 1, SBCT_ND_BAD = 2 };
int sbct_report_line_nd(char *out, int cap, const sbct_rec *r, const char *ver, unsigned gpu, int comm, unsigned now,
                        int nd);
/* W757: Zeile der Warteschlange in eigener Form (nur solche werden geladen bzw. weitergesendet): Laenge 1..SBCT_QLINE-1,
 * Anfang {"t":"net_report","r":{"v":1, , Ende }, kein Backslash, nur druckbares ASCII. 1 = ok. */
int sbct_qline_ok(const char *line, size_t len);

/* Datei (UTF-16-Pfad; dir in ACP oder UTF-8) */
int sbct_path(wchar_t *out, int cap, const char *dir, int utf8, const char *name);
int sbct_write(const wchar_t *path, const sbct_rec *r);        /* 1 = geschrieben (keine Allokation; W858: atomar ueber
                                                                * <path>.tmp + Umbenennen, ein Abbruch laesst nie eine
                                                                * leere/halbe Datei zurueck) */
int sbct_read(const wchar_t *path, sbct_rec *r);               /* 1 = gueltig, 0 = keine Datei, -1 = verworfen */

/* Launcher nach Prozessende: Exitcode -> Klasse (0 = nichts festzuhalten). marker = Laufmarke liegt noch. */
int sbct_exit_cls(unsigned long code, int marker);
/* Launcher: Datensatz ergaenzen (2) bzw. anlegen (1), 0 = nichts zu tun, -1 = Fehler. dir_u8 = Ausgabeordner
 * des Clients (UTF-8), game = SBCT_G_*, run_s = Laufzeit in Sekunden (0 = unbekannt). */
int sbct_launcher_note(const char *dir_u8, unsigned long code, int game, unsigned run_s);
/* W713: wie sbct_launcher_note, dazu Start-Meilenstein, Kurzkennung und DXVK; cls < 0 = aus dem Exitcode, sonst fest
 * (SBCT_C_HANG = Launcher erkannte Haenger beim Start, SBCT_C_OTHER = Ende unbekannt). Einen Datensatz des Clients
 * ergaenzt er nur um fehlende W713-Felder. */
int sbct_launcher_note_ex(const char *dir_u8, int cls, unsigned long code, int game, unsigned run_s, int ms,
                          const char *cmp, int dxvk);
/* W713: Kurzkennung pruefen ([a-z0-9.-]{1,20}); 1 = gueltig */
int sbct_cmp_ok(const char *s);

#ifdef __cplusplus
}
#endif
