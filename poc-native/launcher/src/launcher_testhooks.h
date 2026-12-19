/* launcher_testhooks.h - W939 V2: reine Testhaken des Launchers an EINER Stelle.
 *
 * Diese Variablen setzt nur der Selbsttest (--selftest, launcher_gui_test*.c): Dateien statt Dialogen, Antworten
 * auf Rueckfragen, vorgetaeuschte Zustaende (Spiel laeuft, Wine/Proton, Version). Der Produktcode liest sie nur.
 *   Test-/Entwickler-Launcher (SB_LAUNCHER_SELFTEST=1): echte Variablen, Definition in launcher_testhooks.c
 *     (nur in SB_LAUNCHER_SELFTEST_SOURCES gebaut).
 *   Ausgelieferter Launcher und Fuzz-Builds (SB_LAUNCHER_SELFTEST=0 bzw. undefiniert): feste Werte "kein Test" -
 *     die Abfragen fallen beim Uebersetzen weg, keine Testvariable in der Exe. Verhalten wie vorher (die Variablen
 *     hatten dort immer ihren Startwert).
 * Shot-Vorgaben (--ui-shot u. a., auch im ausgelieferten Launcher: g_acc_fixture, g_onl_fixture, g_imgfix_*,
 * g_locfix_*, g_locver_own_fix, g_xmas_sim) sind keine reinen Testhaken und bleiben bei ihren Modulen.
 * W939 V8: ebenso bleiben Beobachtungspunkte, die der Produktcode nur schreibt und nie liest (z. B. g_dlg_count,
 * g_acc_last_op, g_*_sent_*, g_cw_open_n) - sie aendern kein Verhalten. Trockenlauf-Schalter g_*_dry samt Zaehler
 * g_*_dry_n sind hier; der Zaehlblock im Produktcode steht unter #if SB_LAUNCHER_SELFTEST.
 * Neue Testhaken nur hier eintragen (beide Zweige) und in launcher_testhooks.c definieren. Quelltext ASCII. */
#ifndef LAUNCHER_TESTHOOKS_H
#define LAUNCHER_TESTHOOKS_H
#include <wchar.h>

#if defined(SB_LAUNCHER_SELFTEST) && SB_LAUNCHER_SELFTEST
#include "launcher_wpjson.h" /* LWJ_MAXSETS */
#include "launcher_rules.h"  /* lr_env_t */
/* allgemein */
extern int g_in_gui_selftest;          /* GUI-Selbsttest laeuft (nie das echte Konto lesen, Hangar nie aktiv) */
extern int g_confirm_auto;             /* ui_confirm im Shot-/Testbetrieb: 1 ja, 0 nein */
extern char g_ucfg_test[1200];         /* W259: Ziel statt der echten user.cfg */
/* Konto / Online */
extern char g_acc_dir_test[1200];      /* eigener Profilordner */
extern char g_onl_status_test[1200];   /* Statusdatei statt Lauf-Ordner */
/* Fragen und Karten (W629/W768/W859/W896) */
extern int g_sbcq_test;                /* W629: Frage Original-Controller im Selbsttest zulassen */
extern int g_spq_test;                 /* W859: Karte langsamer PC im Selbsttest zulassen */
extern char g_spq_test_logs[1200];     /* W859: Ausgabeordner (UTF-8) */
extern int g_prq_test;                 /* W768: Frage Leistungsbericht im Selbsttest zulassen */
extern int g_prq_test_dir;             /* W768: prq_logs liefert g_prq_test_logs */
extern char g_prq_test_logs[1200];
extern const char *g_lq_test_ver;      /* W896: aktuelle Version statt SB_NET_VERSION (NULL = echt) */
extern int g_lq_test_pick[8];          /* W896: Antwort je gestellter Frage (Index; LQ_PICK_LATER = Ask me later) */
extern int g_lq_test_npick;
extern char g_lq_test_log[2048];       /* W896: gestellte Fragen "<kopf>|<id>|<text>\n" */
extern int g_lq_test_loc_ready;        /* W896: LoC startklar (1/0) statt loc_img_gate, -1 = echt */
extern int g_lq_test_busy;             /* W896 R1: Spiel/Download laeuft (1/0), -1 = echt */
extern int g_intro_snd_test;           /* W648: -1 normal, 0/1 gewuenscht erzwingen, Wiedergabe nur simuliert */
extern int g_xmas_test;                /* W792: Zeitraum erzwingen 1/0, -1 = wie bestimmt */
/* Linux/Wine (W748/W755) */
extern int g_lx_sim_wine;              /* Wine vortaeuschen */
extern const char *g_lx_test_unix;     /* Unix-Pfad statt wine_get_unix_file_name (NULL = echt) */
extern const wchar_t *g_lxs_sim_root;  /* Ordner, der "/" vertritt (NULL = echte Wine-Abbildung) */
extern int g_lxs_sim_proton;           /* -1 echte Erkennung, 0 reines Wine, 1 Proton/Container */
extern const wchar_t *g_lxs_sim_bridge;      /* DOS-Pfad der Bridge-Datei (NULL = linux\sbc-bridge.py neben der Exe) */
extern const char *g_lxs_sim_bridge_unix;    /* Unix-Pfad dazu */
extern int g_lxs_sim_br_rc;            /* 99 = echt pruefen, sonst SBC_OK/Fehler */
extern int g_lxs_sim_br_state;         /* SBC_BST_* zu g_lxs_sim_br_rc */
/* Library / VT-Konfiguration / Austausch (W873/W892/W894/W895) */
extern wchar_t g_wpl_test_table[600];  /* Tabelle (sonst Programmordner) */
extern wchar_t g_wpl_test_hdd[600];    /* LoC-HDD (sonst Datenordner, W434-Ersatzordner beachtet) */
extern int g_wpl_test_running;         /* Spiel laeuft 1/0, -1 = echt pruefen */
extern int g_wpl_confirm_auto;         /* Rueckfrage 1 ja, 0 nein, -1 = Dialog */
extern wchar_t g_wpx_test_dir[600];    /* Ordner der aktiven Konfiguration (sonst <LoC-Daten>\loadouts) */
extern wchar_t g_wpx_test_open[600];   /* Datei statt Dialog "Import..." */
extern wchar_t g_wpx_test_save[600];   /* Ziel statt Dialog "Export..." */
extern int g_wpx_test_src;             /* Quelle fuer Export (0 = aktiv, 1.. = Pilotdatei), -1 = Menue */
extern int g_wpx_test_pin;             /* W895: Uebernahme auch im Selbsttest ausfuehren */
extern int g_wpx_test_sel_on;          /* Auswahl aus g_wpx_test_sel statt "alle" */
extern unsigned char g_wpx_test_sel[LWJ_MAXSETS];
extern int g_mlib_test_pick;           /* Eintrag fuer "Apply from library..." (-1 = Menue) */
extern int g_mlib_test_choice;         /* Remove Steuerung 1 = nur Library, 2 = auch Profil, 0 = Abbruch, -1 = Dialog */
extern wchar_t g_mlib_test_data[600];  /* W895: Ordner statt <Programmordner>\data (bundled_mods.json, mods\) */
/* Hangar (W897-W936) */
extern wchar_t g_hg_test_open[600];    /* Datei statt "Import file..."-Dialog */
extern wchar_t g_hg_test_save[600];    /* Export ohne Dialog in diese Datei (.zip = Zip mit README) */
extern wchar_t g_hg_test_rom[600];     /* Werkstabelle aus dieser Datei (vt_factory.bin-Format) statt aus dem Spiel */
extern char g_hg_test_tag[16];         /* Gamertag statt Konto/steelbound_live.txt ("-" = keiner) */
extern int g_hg_test_running;          /* LoC laeuft 1/0, -1 = echt pruefen */
extern int g_hg_test_confirm;          /* Rueckfragen 1 ja, 0 nein, -1 = Dialog */
extern int g_hg_test_leave;            /* "ungespeicherte Aenderungen": 1 verwerfen, 0 abbrechen, -1 = Dialog */
extern int g_hg_test_fail_write;       /* n > 0 = der n-te Schreibvorgang eines Commits scheitert */
extern wchar_t g_ins_test_pack[600];   /* Insignia: Datei statt "Import pack..."-Dialog bzw. Export-Ziel */
extern wchar_t g_ins_test_hdd[1024];   /* Insignia: HDD-Ordner statt <Datenordner>\loc\hdd_LOC */
/* W939 V8: weitere Schalter, die nur der Selbsttest setzt */
extern const lr_env_t *g_env_fix;      /* Regeln: feste Umgebung statt Messung (NULL = messen) */
extern int g_dlg_auto;                 /* Rueckfrage im Test-/Shot-Betrieb: IDYES/IDNO/IDOK/IDCANCEL, 0 = Voreinstellung */
extern int g_intro_force_reduced;      /* Startanimation: -1 = Windows fragen, 0/1 = "Animationen reduzieren" */
extern int g_save_test_busy;           /* Spiel laeuft 1/0 (Spielstaende, Alpha Test), -1 = echt pruefen */
extern int g_dg_test;                  /* Absturz-Karte: Erkennung auch im Offscreen-Betrieb (Test-Ordner) */
extern int g_lnrq_test_running;        /* W757: Client-Erkennung der Berichts-Warteschlange, -1 = echt, 0/1 */
extern int g_lst_rt_sim;               /* W866: Laufzeit-Art vorgeben (LST_RT_*), -1 = echte Erkennung */
extern int g_cx_confirm_auto;          /* Steuerung importieren: Rueckfrage 1 ja, 0 nein, -1 = Dialog */
extern int g_gbc_sync;                 /* GameBanana: Auftraege sofort im Fenster-Thread */
extern int g_mlib_test_trash;          /* Library "Delete layout": 1 Papierkorb, 0 ohne (Tests fuellen ihn nie) */
extern void (*g_mlib_test_menu)(void); /* laeuft an der Stelle des Menues "Apply from library..." */
extern long long g_cp_now_fix;         /* Kampagne Pilot: feste Uhrzeit (Unix s), 0 = jetzt */
extern long long g_tr_now_fix;         /* Kampagne Handel: feste Uhrzeit, 0 = jetzt */
/* Trockenlauf ohne Netz (Abruf nur gezaehlt): Kampagne Krieg/Pilot/Handel/Status, Lobby-Hub, Live-Info, Berichts-Versand */
extern int g_cw_dry, g_cw_dry_n, g_cp_dry, g_cp_dry_n, g_tr_dry, g_tr_dry_n;
extern int g_hubl_dry, g_hubl_dry_n, g_nrq_fl_dry, g_nrq_fl_dry_n, g_camp_dry, g_camp_dry_n, g_snp_dry, g_snp_dry_n;
#else
#define g_in_gui_selftest 0
#define g_confirm_auto 0
#define g_ucfg_test ""
#define g_acc_dir_test ""
#define g_onl_status_test ""
#define g_sbcq_test 0
#define g_spq_test 0
#define g_spq_test_logs ""
#define g_prq_test 0
#define g_prq_test_dir 0
#define g_prq_test_logs ""
#define g_lq_test_ver ((const char *)0)
#define g_lq_test_loc_ready (-1)
#define g_lq_test_busy (-1)
#define g_intro_snd_test (-1)
#define g_xmas_test (-1)
#define g_lx_sim_wine 0
#define g_lx_test_unix ((const char *)0)
#define g_lxs_sim_root ((const wchar_t *)0)
#define g_lxs_sim_proton (-1)
#define g_lxs_sim_bridge ((const wchar_t *)0)
#define g_lxs_sim_bridge_unix ((const char *)0)
#define g_lxs_sim_br_rc 99
#define g_lxs_sim_br_state 0
#define g_wpl_test_table L""
#define g_wpl_test_hdd L""
#define g_wpl_test_running (-1)
#define g_wpl_confirm_auto (-1)
#define g_wpx_test_dir L""
#define g_wpx_test_open L""
#define g_wpx_test_save L""
#define g_wpx_test_src (-1)
#define g_wpx_test_pin 0
#define g_mlib_test_pick (-1)
#define g_mlib_test_choice (-1)
#define g_mlib_test_data L""
#define g_hg_test_open L""
#define g_hg_test_save L""
#define g_hg_test_rom L""
#define g_hg_test_tag ""
#define g_hg_test_running (-1)
#define g_hg_test_confirm (-1)
#define g_hg_test_leave (-1)
#define g_ins_test_pack L""
#define g_ins_test_hdd L""
#define g_env_fix ((const lr_env_t *)0)
#define g_dlg_auto 0
#define g_intro_force_reduced (-1)
#define g_save_test_busy (-1)
#define g_dg_test 0
#define g_lnrq_test_running (-1)
#define g_lst_rt_sim (-1)
#define g_cx_confirm_auto (-1)
#define g_gbc_sync 0
#define g_mlib_test_trash 1
#define g_mlib_test_menu ((void (*)(void))0)
#define g_cp_now_fix 0LL
#define g_tr_now_fix 0LL
#define g_cw_dry 0
#define g_cp_dry 0
#define g_tr_dry 0
#define g_hubl_dry 0
#define g_nrq_fl_dry 0
#define g_camp_dry 0
#define g_snp_dry 0
/* ohne Ersatzwert (Stellen im Produktcode unter #if SB_LAUNCHER_SELFTEST): g_lq_test_pick/g_lq_test_npick/g_lq_test_log,
 * g_wpx_test_sel/g_wpx_test_sel_on, g_hg_test_fail_write, die Trockenlauf-Zaehler g_*_dry_n (W939 V8) */
#endif

#endif /* LAUNCHER_TESTHOOKS_H */
