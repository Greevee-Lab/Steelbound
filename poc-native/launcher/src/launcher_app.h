#pragma once
/* launcher_app.h - Schnittstelle CLI (launcher.c) <-> Oberflaeche
 * (launcher_gui.c), W82 LAUNCHER-UI2. Zeichenketten UTF-8. */
#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <windows.h> /* W217: HMODULE */
#include "launcher_cfg.h"

/* Konsolen-Ausgabe (UTF-8 -> WriteConsoleW bzw. UTF-8-Bytes in Pipes). */
int cli_printf(const char *fmt, ...);

/* Effektive Einstellungen: Defaults -> sb_native.cfg -> user.cfg ->
 * Standard-Profil. user_info (darf NULL sein) beschreibt die Lage.
 * kind_out (darf NULL sein): 0 = Standardwerte (keine user.cfg),
 * 1 = user.cfg, 2 = Standard-Profil. lang_override (darf NULL sein):
 * "en"/"de" gewinnt ueber die cfg (CLI --lang, Shots). Stellt zugleich
 * die aktive sb_lang-Sprache (fuer user_info/Fehltexte). */
void app_load_effective(const char *client_dir, launcher_settings_t *s,
                        char *user_info, size_t user_cap, int *kind_out,
                        const char *lang_override);
/* Client starten (CWD = Client-Ordner). 0 = ok (msg = "Client gestartet
 * (PID n)."), 1 = Fehler (msg = Text). */
int app_launch_client(const char *client_dir, const char *xbe_path,
                      char *msg, size_t cap);
/* W159: Start mit --set-Kette des Startwegs (Einzelstart-Override,
 * user.cfg bleibt unveraendert). set_args darf NULL/leer sein. */
int app_launch_client_set(const char *client_dir, const char *xbe_path,
                          const char *set_args, char *msg, size_t cap);
/* W328: wie app_launch_client_set, mit eigenem Unicode-Umgebungsblock (env_w,
 * lacc_env_block; NULL = geerbt). */
int app_launch_client_env(const char *client_dir, const char *xbe_path, const char *set_args,
                          const void *env_w, char *msg, size_t cap);
/* W522: wie app_launch_client_env, liefert zusaetzlich den Prozess-Handle (proc != NULL: Aufrufer schliesst ihn). */
int app_launch_client_env_proc(const char *client_dir, const char *xbe_path, const char *set_args,
                               const void *env_w, char *msg, size_t cap, void **proc);
/* W231: wie app_launch_client_set, liefert zusaetzlich den Prozess-Handle
 * (proc != NULL; Aufrufer schliesst ihn) fuer die Exitcode-Auswertung. */
int app_launch_client_proc(const char *client_dir, const char *xbe_path,
                           const char *set_args, char *msg, size_t cap,
                           void **proc);
/* W639 LAUNCHER-POLISH2: Spiel ohne sichtbares Konsolenfenster. g_app_show_console = 1: Konsolenfenster wie bis
 * 0.7.x (Launcher > Advanced > Diagnostics "Show log window", launcher_ui.cfg log_window=1, Standard 0). Die Logs
 * gehen immer nach sb_harness.log. app_client_spawn_flags (rein, testbar): CreateProcess-Flags fuer das Spiel -
 * CREATE_NO_WINDOW, ausser das Log-Fenster ist gewuenscht oder der Launcher hat selbst eine Konsole (CLI aus
 * einem Terminal: das Spiel teilt sie wie bisher, es entsteht kein neues Fenster). */
extern int g_app_show_console;
unsigned long app_client_spawn_flags(int show_console, int has_console);
unsigned long app_client_flags(void); /* mit g_app_show_console und GetConsoleWindow() */
/* W172/P7 + W231: Spielstand-Grundordner wie der Client (UTF-8). */
void app_hdd_base(const char *client_dir, const char *hdd_root, char *out, size_t cap);
/* W231 US-LAUNCHER: --set-Zusatz der Spielfassung (US: allow_ntsc_u=1 solange
 * experimental, hdd_root=<Saves>\us). 0 = ok, 1 = Fehler (Text in err). */
int app_edition_start_args(const char *client_dir, const launcher_settings_t *s,
                           const lcfg_gameinfo_t *gi, char *set_args, size_t cap,
                           char *err, size_t errcap);
/* W159: Start-Kommandozeile bauen (rein, testbar). */
void app_client_cmdline(const char *client_dir, const char *xbe_path,
                        const char *set_args, char *out, size_t cap);
/* W159: --set-Kette je Startweg (rein, testbar): vr=0 -> "vr_enable=0",
 * vr=1 -> "vr_enable=1;vr_preview=<vorschau>" (leer -> "left"). */
void app_vr_set_args(int vr, const char *vr_preview, char *out, size_t cap);
/* W159: OpenXR-Runtime vorhanden? 1 = ja (Manifest-Pfad in path_out),
 * 0 = nein. Nur Registry lesen + Datei-Existenz, nichts laden/aendern.
 * SB_TEST_XR_ABSENT=1 erzwingt 0 (Test-Haken). */
int app_xr_runtime_present(char *path_out, size_t cap);

/* W217 FIRST-RUN: Standardwerte beim allerersten Start (keine user.cfg,
 * kein Standard-Profil; rein, testbar). langid = GetUserDefaultUILanguage()
 * (Community: Deutsch -> "de", sonst bleibt "en"); work_w/work_h = Arbeits-
 * flaeche des Hauptmonitors (0 = unbekannt): passt das Fenster samt Rahmen
 * nicht hinein, wird "randlos" gewaehlt (window_mode=1). Rueckgabe: Bitmaske
 * 1 = Sprache gesetzt, 2 = randlos gewaehlt. */
int app_firstrun_defaults(launcher_settings_t *s, unsigned langid, int work_w,
                          int work_h);
/* W217: Importiert das Modul (Datei oder geladenes Modul) die DLL `dll`?
 * 1 = ja, 0 = nein, -1 = nicht lesbar. Liest nur die Importtabelle. */
int app_pe_imports(const wchar_t *file, HMODULE mod, const char *dll);
/* W217: Fehlt eine Laufzeit-DLL, die sb_emu.dll im Client-Ordner braucht?
 * Prueft die VC++-Laufzeit (VCRUNTIME140.dll) nur, wenn sb_emu.dll sie
 * importiert. 0 = alles da; 1 = fehlt (Name in missing). probe_name (darf
 * NULL sein) ersetzt den gesuchten DLL-Namen (Selbsttest). */
int app_client_runtime_missing(const char *client_dir, const char *probe_name,
                               char *missing, size_t cap);

/* Oberflaeche. shot: 0 = normal, 1 = --shot (BMP, alt), 2 = --ui-shot (PNG),
 * 3 = --bind-shot, 4 = --gui-start-dry (GUI-Startpfad ohne Clientstart),
 * 5 = --assist-shot (W143, Assistent offscreen), 6 = --joy-shot (W221,
 * Joystick/HOTAS-Dialog offscreen mit Beispieldaten). */
typedef struct {
    int shot;
    int page;          /* -1 = alle, sonst Seite */
    char out_dir[1024];
    int force_dpi;     /* 0 = Monitor, sonst z. B. 144 (150 %) */
    int bg;            /* -1 = Einstellung, 0 = aus, 1 = an */
    int bg_both;       /* --ui-shot: je Seite mit und ohne Hintergrund */
    char lang[8];      /* W142: --lang en|de (leer = aus cfg) */
    char assist_mode[16];      /* W143: shot=5 Modus */
    char assist_fixture[1024]; /* W143: shot=5 Fixture (leer = Geraet/keine) */
    int bind_joydemo;          /* W226: --bind-shot=joy (Beispiel-HOTAS) */
    int bind_learn;            /* W228: --bind-learn (Lernmodus im Bild) */
    int joy_cal;               /* W312: --joy-shot --joy-cal (Kalibrierung im Bild) */
    int bind_wheeldemo;        /* W260: --bind-shot=wheel (Mausrad-Beispiel) */
    int bind_combodemo;        /* W365: --bind-shot=combo (Kombination + Tastenname) */
    int bind_gearzdemo;        /* W546 (#124): --bind-shot=gearz (Ganghebel aus Achsen-Zonen, Beispielgeraet) */
    int bind_togdemo;          /* W552 (#127): --bind-shot=togstate (Kippschalter als Schalter mit Zustand) */
    int bind_stickdemo;        /* W271: --bind-shot=stick (Stick wie eine Maus) */
    int bind_vrdemo;           /* W560: --bind-shot=vrdev (VR-Zentrieren auf Pad/Joystick/Original-Controller) */
    int bind_sel;              /* W159: shot=3 Element-Index vorwaehlen + in
                                * Sicht scrollen (-1 = Standard: erstes) */
    char state[32];            /* W171: --ui-shot --state NAME (Regelzustand,
                                * nur im Speicher; leer = keiner) */
    char replay[40];           /* W254: --gui-start-dry --replay ID (Replay-Startweg) */
    int replay_cam;            /* W254: --replay-camera N (-1 = wie aufgezeichnet) */
    char video[16];            /* W255: --video 1080p30|1440p60|2160p30 (Export-Startweg, nur mit --replay) */
    int alpha_on;              /* W272: --gui-start-dry --alpha-mission N (Teststart-Weg) */
    int alpha_mission, alpha_vt, alpha_diff, alpha_skip; /* W272: Wahl wie auf der Seite Alpha Test */
    char layout[4];            /* W281: --layout 0|a|b (leer = launcher_ui.cfg) */
    char sim_mon[64];          /* W309: --sim-monitors "165" | "60/144,165" | W745 "60@1024x768" (Selbsttest/Shots; leer = echt) */
    int font_classic;          /* W745: --ui-font classic = ohne Segoe UI Variable (wie Windows 10/Server) */
    int sim_work_w, sim_work_h; /* W745: --sim-work WxH = Arbeitsflaeche fuer den Erststart (Pixel; 0 = echt) */
    char ui_size[12];          /* W281: --ui-size compact|normal|large */
    int lay_work_w, lay_work_h; /* W281: --work WxH (Einpassen testen, Pixel) */
    int no_intro;              /* W639: --no-intro (Fenster ohne Startanimation; Shots/Selbsttest haben nie eine) */
} gui_opts_t;

/* W745 CI-TAG-GREEN (nur Test-Build): Umgebung des Selbsttests nachstellen (--dpi, --sim-monitors, --sim-work,
 * --ui-font aus der CLI). gui_opts_test() = leere Optionen + diese Felder; jeder GUI-Fall, der g_o neu aufsetzt, nimmt
 * sie mit. */
extern gui_opts_t g_o_sim;
void gui_opts_test(gui_opts_t *o);

int gui_main(const char *client_override, const gui_opts_t *o);
int xmas_parse_date(const char *s); /* W792: "JJJJ-MM-TT" -> JJJJMMTT, 0 = ungueltig (launcher_xmas.c) */
/* W281 LAUNCHER-SIZE: Layout-Vorgabe aus der CLI (auch fuer --selftest). */
void gui_layout_override(const char *layout, const char *size);
/* W171 LAUNCHER-P2P3: Seiten (8, W272: + alpha) fuer CLI/Tests. gui_page_from_name kennt
 * die neuen Namen (play|display|graphics|packs|controls|audio|advanced|alpha),
 * die alten --ui-shot-Namen als Aliase (start, grafik, remaster, ton,
 * steuerung, profile, pfade) und Ziffern 0..7. -1 = unbekannt. */
int gui_page_count(void);
const char *gui_page_key(int p);
int gui_page_from_name(const char *v);
/* W171: --state-Name bekannt? 1 = ja. */
int gui_state_known(const char *name);

/* Selbsttest-Faelle der Oberflaeche (Fenster unsichtbar, nie gezeigt).
 * Meldet PASS/FAIL per cli_printf, zaehlt in *pass/*fail. */
void gui_selftest(const char *client_override, int *pass, int *fail);
/* W148 PACK-LAUNCHER: Selbsttest Packs-Seite + Render-Skalierung (launcher_packtest.c). */
void packs_selftest(int *pass, int *fail);
/* W272 ALPHA-TEST: Selbsttest der Seite "Alpha Test" (launcher_alpha.inc). */
void alpha_gui_selftest(const char *client_override, int *pass, int *fail);
/* W279 DIAG-CRASH (launcher_diag.inc) */
void dg_gui_selftest(const char *client_override, int *pass, int *fail);
void dg_start_gui_selftest(const char *client_override, int *pass, int *fail); /* W713 */
void sc_gate_gui_selftest(const char *client_override, int *pass, int *fail); /* W857 (launcher_gui_netrep.c) */
void w866_gui_selftest(const char *client_override, int *pass, int *fail); /* W866 (launcher_gui_netrep.c) */
void dg_w720_gui_selftest(const char *client_override, int *pass, int *fail); /* W720 */
int gui_diag_package_cli(const char *client_override);
/* W755 LINUX-SETUP: Pruefung des Einrichtungsassistenten ohne Fenster (Zeile "LXS ...", nie Pfade); start = 1:
 * mitgelieferte Bridge starten, wenn das ginge (reines Wine, Datei geprueft, keine Bridge). Exit 0 = ok */
int gui_lx_probe_cli(int start);
int gui_intro_wav(const char *path); /* W648: Startsound als WAV schreiben (Test-Haken --intro-wav), 0 = ok */
/* W282 ISSUE6: Faelle zu GitHub-Issue #6 (SBC-Kurznamen, ISO-Fehler/Ordner,
 * Layoutname, leeres Layout, Mehrgeraete-Achsen) - Ende von launcher_gui.c. */
void w282_gui_selftest(const char *client_override, int *pass, int *fail);
/* W283 ORIG-KEY-BIND: Vergleichstaste im Belegungsdialog (Ende von launcher_gui.c). */
void w283_gui_selftest(const char *client_override, int *pass, int *fail);
void w290_gui_selftest(const char *client_override, int *pass, int *fail); /* W290 QUICK-SHOT */
void w303_gui_selftest(const char *client_override, int *pass, int *fail); /* W303 AUDIO-VOLUME */
void w365_gui_selftest(const char *client_override, int *pass, int *fail); /* W365 BIND-COMBO */
/* W939 V7: CLI-Selbsttest (--selftest), launcher_cli_selftest.c - nur im Test-/Entwickler-Launcher gebaut. */
int cli_selftest(const char *client_override);
/* W432 HOTAS-AXES: Fake-Geraete WingMan (0) + Arduino (1) aus launcher_cli_selftest.c, Belegungsdialog-Fall in
 * launcher_gui_test.c. Nur Selbsttest (ijoy_test_*), nie im Spielerpfad. */
int w432_fixture_plug(int acc, int thr_unk);
void w432_fixture_tick(int t, int dev, int obj, long peak, int btn, long noise);
void w432_gui_selftest(const char *client_override, int *pass, int *fail);
void w560_gui_selftest(const char *client_override, int *pass, int *fail); /* W560: vr_recenter auf Geraeten */
void w419_gui_selftest(const char *client_override, int *pass, int *fail); /* W419 CTRL-EXPORT */
void w438_gui_selftest(const char *client_override, int *pass, int *fail); /* W438 CTRL-RESET-040 */
void w430_selftest(int *pass, int *fail); /* W430 CTRL-IMPORT-FUZZ */
int w430_ctrl_fuzz(long n, unsigned seed, char *why, size_t wc, long *stat);
void w299_bind_selftest(int *pass, int *fail); /* W299 REPLAY: Zeile "Replay beenden" */

#ifdef __cplusplus
}
#endif
