/* launcher_gui_int.h - gemeinsamer interner Zustand der Launcher-Oberflaeche (W462 LAUNCHER-SPLIT).
 * Nur fuer launcher_gui*.c. Enthaelt die Includes, Layout-Makros, Typen und die extern-
 * Deklarationen der moduluebergreifend genutzten Funktionen/Variablen (Definition je im Modul,
 * Kommentar dort). Modulkarte: BERICHT_M2 Abschnitt W462. */
#ifndef LAUNCHER_GUI_INT_H
#define LAUNCHER_GUI_INT_H
#include "launcher_saves.h"
/* launcher_gui.c - Oberflaeche des Launchers (W82 LAUNCHER-UI2).
 * Randloses Fenster (WS_POPUP, eigene Titelleiste, DWM-Schatten),
 * Per-Monitor-DPI v2, W-API/UTF-16 an der Fenstergrenze (intern UTF-8),
 * eigene Zeichnung (dunkle Palette, halbtransparente Karten ueber einem
 * ausgeblichenen Hintergrundbild aus der Ressource, WIC). Funktionen wie
 * W26/W47/W78/W79: Grafik, Ton, Steuerung (Belegungs-Dialog), Profile,
 * Pfade, Start (user.cfg + Spielerbetrieb-Block + sb_ldr.exe).
 * Quelltext ASCII, Nutzertexte UTF-8 (Makros U8_* aus launcher_u8.h). */
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#define COBJMACROS
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <wincodec.h>
#include <math.h>
#include <stdint.h>
#include <stdarg.h>
#include "launcher_testhooks.h" /* W939 V2: reine Testhaken (nur Test-Launcher) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h> /* W328: Ablauf des Spielschluessels */
#include "launcher_app.h"
#include "launcher_cfg.h"
#include "launcher_ctrl.h"
#include "launcher_u8.h"
#include "sb_lang.h"
#include "launcher_res.h"
#include "sb_edition.h" /* W116 EDITIONS: Badge, Hintergrund, Remaster-Paket */
#include "sb_version.h" /* W301 BETA-VERSION: Phase-Badge, Fenstertitel */
#include "launcher_assist.h" /* W143 CTRL-ASSIST: Controller-Test-Dialog */
#include "sb_pack.h" /* W148 PACK-LAUNCHER: Seite "Packs" (Scan/Pruefen/packs.json) */
#include "launcher_gbanana.h" /* W650 PACK-MGR: GameBanana-Client */
#include "sb_gamever.h"
#include "iso_vfs.h"
#include "sb_sha256.h" /* W148: XBE-Hash fuer V2 */
#include "sb_userdata.h" /* W150 USER-DATA */
#include "sb_savecheck.h" /* W187 KIA-LOAD: Spielstaende zuruecksetzen */
#include "sb_fpsrate.h" /* W223 FPS-RATES: Bildraten-Liste (wie ESC-Menue) */
#include "sb_client_mutex.h" /* W575 AV-070: "Spiel laeuft" ueber den Mutex des Clients (statt tlhelp32) */
#include "launcher_rules.h" /* W171 LAUNCHER-P2P3: Regelwerk R1-R30 */
#include <shellapi.h> /* W148: ShellExecuteW (Ordner oeffnen) */
#include "input_sbc_usb.h"
#include "sbc_test.h"
#include "launcher_update.h" /* W250 UPDATE-CHECK */
#include "launcher_alpha.h" /* W272 ALPHA-TEST: Seite "Alpha Test" (launcher_alpha.inc) */
#include "sb_crashtel.h" /* W522 CRASH-TELEMETRY: SBCT_G_* */
#include "launcher_diag.h" /* W279 DIAG-CRASH: Absturz-Karte + Diagnosepaket (launcher_diag.inc) */
#include "launcher_games.h" /* W276 LOC-LAUNCH */
#include "launcher_account.h" /* W328 STEELNET-ACCOUNT: Pilotenkonto */
#include "launcher_acchelp.h" /* W537 LAUNCHER-SLIM: Konto-Auftraege ueber sb_account.exe */
#if defined(SB_HAVE_LOCTP) && SB_HAVE_LOCTP
#include "launcher_loctp.h" /* W336 LOC-TESTPARTNER (nur interne Ausgabe) */
#endif
#include "steelnet_pins.h" /* W334 LOC-SEC: SB_STEELNET_HOST/PORT/SPKI1/2 (Online-Karte LoC) */
#include "launcher_orig.h" /* W278 ORIG-FLAG */
#include "sb_origflag.h" /* W278: SB_OFG_* */
#include "launcher_layout.h" /* W281 LAUNCHER-SIZE: Layout 0/a/b (Entwurf) */

#define printf cli_printf
#define WIN_W 960
#define WIN_H 784                  /* W929 LAUNCHER-PHOTOS-PAGE: 740 -> 784 (Hauptpunkt Photos, LoC 13 Punkte bei vollem Abstand); W894 MODS: 696 -> 740 (Hauptpunkt Mods, Leiste nie gequetscht wie W665); W401 LAUNCHER-HEADER-POLISH: 640 -> 656 (Kopf +16, Inhalt gleich hoch); W665: 656 -> 696
                                    * (Seitenleiste LoC mit offenem Multiplayer bei vollem Abstand, gleich fuer SB/LoC) */
#define TITLE_H 72                 /* W397: 48 -> 56; W401: 56 -> 72 (Untertitel, Wortmarken, Balken mit Luft) */
#define NAV_W 208
#define NAVSUB_H 27                /* W399: Unterpunkt der Seitenleiste (Multiplayer > ...); W629: 30 -> 27 (vier Unterpunkte) */
#define BOT_H 64
#define HDR_GAME_X 22                                  /* Wortmarke SB (Text bei x = 26 = Symbolspalte der Navigation) */
#define HDR_GAME_Y 30
#define HDR_GAME_W 214
#define HDR_GAME_H 36                                  /* Text 26 + Luft 5 + Balken 3 + Rand 2 */
#define HDR_GAME_GAP 20
#define HDR_GAME_PAD 4                                 /* Text-/Balkeneinzug im Tab */
#define HDR_GAME_END (HDR_GAME_X + 2 * HDR_GAME_W + HDR_GAME_GAP) /* 470: rechts davon die Gruppe */
#define HDR_SUB_Y 11                                   /* Projektzeile (+ Edition/Beta) */
#define HDR_SUB_H 16
#define HDR_WB_W 40                                    /* Fenster-Knoepfe _ x (Ecke oben rechts) */
#define HDR_WB_H 30                                    /* W403: 32 -> 30 (Zahnrad darunter, keine Ueberlappung) */
#define HDR_WB_X (WIN_W - 2 * HDR_WB_W)                /* 880 */
#define HDR_CHIP_Y 31                                  /* Gruppe: mittig zur Wortmarkenzeile (Text 30..56) */
#define HDR_CHIP_H 28
#define HDR_GEAR_W 36
#define HDR_GEAR_X (WIN_W - 28 - HDR_GEAR_W)           /* 896 */
#define HDR_CHIP_R (HDR_GEAR_X - 10)                    /* rechte Kante des Status-Chips */
#define CX0 (NAV_W + 28)           /* Inhalt links */
#define CW (WIN_W - CX0 - 28)      /* Inhalt Breite (696) */
#define CY0 (TITLE_H + 16)         /* Inhalt oben (W397: bleibt 72, Abstand zum Kopf 24 -> 16) */
#define COLW ((CW - 16) / 2)       /* Spalte (340) */
#define COL2 (CX0 + COLW + 16)
#define PKL_W 400                  /* linke Karten (Liste, Texturdetail) */
#define PKR_X (CX0 + PKL_W + 16)   /* rechte Karte (gewaehltes Pack) */
#define PKR_W (CW - PKL_W - 16)    /* 280 */
#define PK_ROW_H 38                /* Listenzeile (zwei Textzeilen) */
enum { P_PLAY, P_DISPLAY, P_GFX, P_PACKS, P_CTRL, P_AUDIO, P_ADV, P_ALPHA, P_LMP, P_IFACE, P_TOOLS, P_MUSIC, P_EXTRAS, P_MODS, P_PHOTOS, P_N }; /* W929: + Photos (Fotos & Screenshots, vorher auf Audio) */ /* W894: + Mods (Browse / Library) */ /* W272: + Alpha Test; W572: + LoC Multiplayer; W573: + Interface, Tools; W601: + Music; W666: + Extras (nur SB) */
/* W392 LAUNCHER-NETTAB: LoC-Seite Netzwerk (W397: Multiplayer). W572 LOC-PACKS-PAGE: eigene Seitennummer (vorher der
 * Packs-Platz), Packs ist jetzt in beiden Spielen die Seite P_PACKS. */
#define P_LNET P_LMP
#define P_LSET P_N
/* W470 LAUNCHER-HUB: Bereiche Spiel / Optionen (P_LSET) / steelnet (P_NETI). Optionen und steelnet stehen ausserhalb
 * der Spiel-Navigation und haben eigene Reiter (Tabelle je Bereich in launcher_gui_hub.c). */
#define P_NETI (P_N + 1)  /* steelnet > Info */
/* W827 KAMP-K40: steelnet > Campaign (launcher_gui_camp.c): Situation, My pilot, Trade, Transfer */
#define P_CWAR (P_N + 2)
#define P_CPILOT (P_N + 3)
#define P_CTRADE (P_N + 4)
#define P_CXFER (P_N + 5)
#define P_HUB_LAST P_CXFER /* hoechste Seitennummer (Schleifen ueber alle Seiten) */
enum { HUB_GAME, HUB_OPTS, HUB_NET, HUB_N };
#define ID_HUBNAV0 2960   /* Reiter der Bereiche Optionen/steelnet (2960..2979, Lage = Tabelle) */
#define ID_HUBNAV_END 2980
#define ID_HUB_GOOPT 2980 /* steelnet > Info ohne Stufe steelnet: "Open options" */
/* 2982 frei (bis W683 Auswahl "Monitor image"; seitdem Optionsfelder ID_MONQ_R0 unter den Kacheln) */
#define ID_GPUPREF 2983 /* W551 SMALL-FIXES: Grafikchip (Seite Grafik, Karte Voreinstellung unten, je Spiel), [display] gpu_pref */
/* W626 GFX-SIMPLE: Seite Grafik mit drei Teilen (Voreinstellung / Erweitert / Monitorbild). W627 GFX-NAV: die Teile
 * sind Unterpunkte der Seitenleiste (keine Reiterzeile mehr), Karten beginnen oben. Voreinstellung: drei Bildkacheln
 * (eigenes Testbild, launcher_gui_monq.c) mit dem Optionsfeld darunter, dann Custom (Zeile) und Vivid. */
#define GFX_Y0 CY0                   /* erste Kartenzeile */
#define GPV_W ((CW - 36 - 2 * 16) / 3) /* Preset-Kachel (209) */
#define GPV_H 116
#define GPV_Y (GFX_Y0 + 62)          /* Kacheln unter Titel + Hinweis "Testbild" */
#define GP_TILE_H 62                 /* Optionsfeld unter einer Kachel (Titel + zwei Hilfezeilen) */
#define GP_Y0 (GPV_Y + GPV_H + 6)    /* Optionsfelder Original/Enhanced/Remastered */
/* W629 (Nutzer 30.11.: "Toggle sieht verloren aus, alles buendig"): Vivid als schmale Leiste direkt unter den Kacheln,
 * so breit wie das Kachelraster (Schalter links, Erklaerung rechts in derselben Zeile), darunter Custom; Zuruecksetzen
 * an der rechten Rasterkante. */
#define GP_GRID_W (3 * GPV_W + 2 * 16)          /* Breite des Kachelrasters */
#define GP_VIVID_Y (GP_Y0 + GP_TILE_H + 6)      /* Leiste Vivid */
#define GP_VIVID_H 40
#define GP_VIVID_TW 132                          /* Schalter "Vivid" in der Leiste */
#define GP_CUSTOM_Y (GP_VIVID_Y + GP_VIVID_H + 12) /* Zeile Custom (Zuruecksetzen rechts am Raster) */
#define GFX_PRESET_CARD_H (GP_CUSTOM_Y + 48 + 10 - GFX_Y0)
#define GFXSUB_H 28                  /* W627: Unterpunkt Graphics (3 Stueck, passt unter LoC-Leiste; Multiplayer 30) */
#define GFXSUB_PITCH 29
#define GFXSUB_OPEN_H (GFX_NTAB * GFXSUB_PITCH) /* so weit ruecken die Punkte unter Graphics bei offener Seite */
#define ID_HUB_GOACC 2981 /* W472: steelnet > Info ohne (gueltige) Anmeldung: Weg zur Konto-Seite */
#define PG_ALL (-1)
#define PG_NOTPLAY (-2)
#define PG_DIALOG (-3)
/* --- IDs ---------------------------------------------------------- */
#define ID_NAV0 1000
#define ID_NAVSUB_MATCH 2870 /* W399: Multiplayer > Match & network (Unterpunkt der Leiste, nur LoC auf Multiplayer) */
#define ID_NAVSUB_ACC 2871   /* W399: Multiplayer > Account */
#define ID_NAVSUB_NET 2872   /* W629: Multiplayer > Network (Lockstep, Online & Lobby; W887 ohne Rollback) */
#define ID_NAVSUB_LOBBY 2873 /* W629: Multiplayer > Lobby & chat */
/* W629 (Nutzer 30.11.): Unterseiten von Multiplayer statt Reiterleiste: Match (Verbindung, Konto, eigene Lobbys),
 * Network, Lobby & chat, Account (Verwaltungsansicht g_acc_view) */
enum { MPS_MATCH = 0, MPS_NET = 1, MPS_LOBBY = 2, MPS_ACC = 3 };
extern int g_mp_sub;
void mp_nav_sub(int sub);    /* W629: Unterpunkt waehlen (MPS_*) */
int mp_sub_cur(void);        /* W629: gewaehlte Unterseite inkl. Account */
void lnet_sub_layout(void);  /* W629: Knopf "Restore defaults" je Unterseite */
void lnet_sub_bounds(int sub, int *content_bottom, int *limit); /* W629: Selbsttest Ueberlauf (W658: knappste Zeile, Grenze) */
int lnet_ctl_sub(int id);    /* W629: Unterseite eines Elements (-1 alle, 99 nie) */
const char *gfx_adv_layout_check(void); /* W629: Graphics > Advanced, Elemente in ihren Karten (NULL = ok) */
int acc_view_active(void);
#define MPSUB_PITCH 28       /* W629: Abstand der vier Unterpunkte (W665: Hauptpunkte behalten NAV_PITCH, Fenster hoeher) */
#define NAV_PITCH 44
#define ID_MIN 1018   /* W573: 1010 -> 1018 (Navigation ID_NAV0 + P_N reicht jetzt bis 1010) */
#define ID_CLOSE 1019 /* W573: 1011 -> 1019 */
#define ID_START_BIG 1020
#define ID_START 1021
#define ID_START_VR 1038   /* W159: Spielen in VR (nur mit OpenXR-Runtime) */
#define ID_START_MENU 1039 /* W171: Fussleiste "Launch v" (Bildschirm / VR) */
#define ID_UNDO 1040       /* W171: Rueckgaengig (Muster C, Strg+Z) */
#define ID_DIAG 1041       /* W171: Diagnose ein-/ausklappen (Erweitert) */
#define ID_SAVE 1022
#define ID_BG 1023
#define ID_PRESET 101
#define ID_W 102
#define ID_H 103
#define ID_VSYNC 104
#define ID_FPS 105
#define ID_PACING 109 /* W468 PERF-PACING: Bildtakt Monitor/Timer/VRR (Erweitert > Feinabstimmung) */
#define ID_WINMODE 106
#define ID_ASPECT 107
#define ID_IPFPS 108
#define ID_MONFX 1024 /* W105: Monitor-Effekte */
#define ID_AAMODE 1032   /* W131: Kantenglaettung */
#define ID_VR 1033       /* W134 VR-PROTO, W159: VR-Vorschau (sbs / links / rechts / nur Brille) */
#define ID_LANG 1034     /* W142: Sprache (Sidebar, alle Seiten) */
#define ID_LANG_LBL 1035 /* W142: Beschriftung dazu */
#define ID_CTRL_ASSIST 1036 /* W143: Controller-Assistent oeffnen */
#define ID_REM_LABEL 1037 /* W153: HUD-Etikett weicht aus (W173: eigene Option Grafik > HUD, nicht im Preset) */
#define ID_FSHZ 110 /* W81: Bildwiederholrate (exklusiv) */
#define ID_REM_SCALE 112 /* W172: unsichtbarer Traeger fuer hd_scale (Texturdetail auf Packs) */
#define ID_EDGE 117   /* W107 EDGE-MODE: Bildraender */
#define ID_EDGE_W 118 /* W107: Verlaufsbreite */
#define ID_EDGE_S 119 /* W107: Abdunklung */
#define ID_AUDIO 120
#define ID_LIVE 121
#define ID_RTSCALE 123     /* W148: Render-Skalierung (Grafik) */
#define ID_PK_LIST 300     /* W148: Packs-Seite */
#define ID_PK_UP 301
#define ID_PK_DOWN 302
#define ID_PK_TOGGLE 303
#define ID_PK_ADD 304
#define ID_PK_DEL 305
#define ID_PK_CHECK 306
#define ID_PK_FOLDER 307
#define ID_PK_CAPRESET 311
#define ID_CTRL_PROF 140
#define ID_CTRL_REFRESH 141
#define ID_CTRL_BIND 142
#define ID_CTRL_SBC 143
#define ID_CTRL_SBCCHK 144
#define ID_CTRL_MOUSEOFF 1030 /* W128: Maus aus bei aktivem Controller */
#define ID_KEYS 145
#define ID_MOUSE_MODE 146
#define ID_MOUSE_SENS 147
#define ID_PROF_COMBO 160
#define ID_PROF_LOAD 161
#define ID_PROF_SAVE 162
#define ID_PROF_DEL 163
#define ID_PROF_DFLT 164
#define ID_XBE 180
#define ID_XBE_B 181
#define ID_MEDIA 182
#define ID_MEDIA_B 183
#define ID_HDD 184
#define ID_IMAGE 185   /* W150 ISO-DIRECT: Spiel-Abbild */
#define ID_IMAGE_B 186
#define ID_IMAGE_C 187
#define ID_SUM_GO0 1050    /* Spielen: "Aendern" je Bereitschaftszeile (5) */
#define SUM_GO_N 5
/* 1055 frei: ID_PLAY_FOLDER (Sprung "Ordner verwenden -> Erweitert"), W635 entfernt */
#define ID_HDD_OPEN 1056   /* Erweitert: Spielstaende oeffnen */
#define ID_DATA_OPEN 1057  /* Erweitert: Datenort oeffnen */
#define ID_PK_LVL2 1058    /* Packs: Texturdetail 2x (Segment) */
#define ID_PK_LVL4 1059    /* Packs: Texturdetail 4x (Segment) */
#define ID_PK_CAT0 1060    /* Packs: Grenze je Kategorie (SB_PACK_NCAT Kombis) */
#define ID_PK_CREATOR 1069 /* Packs: Pack Creator oeffnen */
#define ID_PK_CHECKALL 1070
/* 1071: bis W626 ID_GFX_PACKS (Grafik: Sprung zur Seite Packs), entfallen */
#define ID_GP0 1180        /* W626: Original/Enhanced/Remastered/Custom (1180..1183) */
#define ID_GP_RESET 1084   /* Benutzerdefiniert: auf die Basis zuruecksetzen */
#define ID_GFX_LIGHT 1085  /* Weltbeleuchtung (shading) */
#define ID_GFX_SHADOW 1086 /* Schatten (shade_shadow) */
#define ID_GFX_SOFT 1087   /* Weiche Schatten (shadow_soft) */
#define ID_GFX_FX 1088     /* Effekte (Stufe der fx_*) */
#define ID_GFX_TEX 1089    /* Texturen: Original / HD aus Packs */
#define ID_CTRL_BROWSER 1090 /* W179: Tastenuebersicht als HTML im Browser */
#define ID_VRPRESET 1091   /* W183 VR-FIX3: VR-Leistung (Leistung/Ausgewogen/Qualitaet/Eigene) */
#define ID_VRRES 1092      /* W183 VR-FIX3: VR-Render-Aufloesung (% der Runtime-Empfehlung) */
#define ID_CTRL_ZADIG 1093 /* W185: Einrichtungsanleitung als HTML im Browser */
#define ID_SAVES_IMPORT 1198
#define ID_SAVES_EXPORT 1199
#define ID_SAVES_REPLAYS 1197 /* W254 REPLAY-LAUNCHER: Replays abspielen (experimentell) */
#define ID_SAVES_RESET 1094 /* W187 KIA-LOAD: Spielstaende zuruecksetzen (mit Sicherung) */
#define ID_SAVE_LOCK 1095  /* W190 SAVE-LOCK: Spielstaende schuetzen (Testhilfe) */
#define ID_LOGWIN 3690     /* W639 LAUNCHER-POLISH2: Erweitert > Diagnose "Log-Fenster anzeigen" (launcher_ui.cfg) */
#define ID_PH_DIR 1096     /* W195 PHOTO-MODE: Extras - Fotoordner (Feld) */
#define ID_PH_BROWSE 1097  /* W195: Fotoordner durchsuchen */
#define ID_PH_OPEN 1098    /* W195: Fotoordner oeffnen */
#define ID_PH_RES 1099     /* W195: Standard-Aufnahmeaufloesung */
#define ID_PH_FMT 1100     /* W195: Format PNG/JPG */
#define ID_PH_ASP 1101     /* W195: Bildformat ohne Cockpit */
#define ID_CPERSP 1102 /* W191 UW-PERSP: Cockpit-Perspektive (Anzeige > Seitenverhaeltnis) */
#define ID_CPANINI 1103 /* W191 UW-PERSP: Panini der Cockpit-Ansicht */
#define ID_CTRL_AIMASSIST 1104 /* W236 AIM-ASSIST: Zielhilfe (Original / Rand dreht Sicht / Waffenarm fest) */
#define ID_CWIDTH 1107 /* W235 COCKPIT-WIDTH: leichte Breitenanpassung der Cockpit-Ansicht */
#define ID_CTRL_AUTOGEAR 1105 /* W218 SIMPLE-CONTROLS: automatischer Gangwechsel */
#define ID_CTRL_JOY 1106 /* W221 HOTAS (experimentell): Joystick-Dialog */
#define ID_CTRL_EXPORT 2930 /* W419 CTRL-EXPORT: Steuerung als .sbcontrols exportieren */
#define ID_CTRL_IMPORT 2931 /* W419: .sbcontrols importieren (als neues Profil) */
#define ID_CTRL_DESPIKE 2932 /* W439 LOC-RETICLE-JUMP: Ausreisser-Filter analoger Achsen (Standard an) */
#define ID_PAL50 1108 /* W234 PAL50: Spieltakt 25 (wie EU-Konsole am 50-Hz-TV) */
/* W629: Lautstaerke-Regler in einer Reihe (Karte Ton ueber die volle Breite): je Regler Beschriftung + Liste 72 */
#define AUD_VOL_SLOT ((CW - 36) / 4)
#define AUD_VOL_X(k) (CX0 + 18 + (k) * AUD_VOL_SLOT)
#define AUD_VOL_Y (CY0 + 96)
#define AUD_VOL_LW (AUD_VOL_SLOT - 72 - 14)
#define PAL50_UI 0 /* W629 (Nutzer 30.11.): Schalter 50-Hz-Tempo ausgeblendet, Wert immer Standard 30; Code bleibt (1 = wieder zeigen) */
#define ID_CHIDE 1109 /* W268 COCKPIT-HIDE: Cockpit ausblenden (Grafik > HUD & Cockpit); W319: Auswahl Cockpit / Vollbild-Ansicht / Monitoransicht (+ Felder) */
#define ID_STICK_AIM 1111  /* W271 (Merge: 1109 belegt durch W268) STICK-RELATIVE: Stick-Zielen Position / wie eine Maus */
#define ID_STICK_SENS 1112 /* W271: Empfindlichkeit relativer Stick 1..16 */
#define ID_PH_VIEW 1113    /* W290 QUICK-SHOT: Ansicht der Aufnahme (wie im Spiel / ohne Cockpit / nur Aussenwelt) */
#define ID_RP_LABEL 1114   /* W290: REPLAY-Schriftzug der Wiedergabe zeigen */
#define ID_RP_LOGO 1115    /* W290: Spiel-Logo der Wiedergabe zeigen */
#define ID_WM_MEDIA 1116   /* W290: Wasserzeichen im Video-Export */
#define ID_PH_HUD 1117     /* W290: HUD im Foto */
#define ID_VOL_VOICE 1121
#define ID_CTRL_ALLY 1123  /* W424 SB-ALLIED-SQUADS: verbuendete Trupps kaempfen auch fern vom Spieler (nur SB) */
#define ID_HRTF 1122       /* W356 AUDIO-2: Kopfhoerer (3D-Klang/HRTF wie die Konsole) */
#define ID_PH_CSELF 1125   /* W445 PHOTO-CINE-SELF: Reichweite eigene VT-Teile (Cinematic) */
#define ID_SCREEN 1126     /* W546 (#138) SCREEN-SELECT: Bildschirm (Anzeige), [display] screen */
/* W929 LAUNCHER-PHOTOS-PAGE: Karte "Fotos & Screenshots" auf der eigenen Seite Photos (vorher unter Ton auf Audio,
 * Kartenoberkante CY0 + 152 + EXY). Zeilen jetzt relativ zur Kartenoberkante PHY_TOP, Abstaende unveraendert. */
#define PHY_TOP CY0        /* Kartenoberkante (Seite Photos) */
#define PHY_DIRL 38        /* Ueberschrift Fotoordner */
#define PHY_DIR 56         /* Fotoordner | Browse | Open folder */
#define PHY_VIEW 98        /* Ansicht | Groesse */
#define PHY_FMT 136        /* Format | Bildformat (vorher 290) */
#define PHY_CS 174         /* W445: Cinematic-Reichweite */
#define PHY_GG 226         /* W871 GRAIN-GIF-OPTS: Zeile Korn-GIF (Groesse, Dauer, Dateigroesse); W929: PHY_CS + 52 */
#define PHY_RP 278         /* Ueberschrift Replays & Video-Export (W929: PHY_GG + 52) */
#define PHY_T1 296         /* Schalter Zeile 1 */
#define PHY_T2 326         /* Schalter Zeile 2 */
#define PHY_TXT 356        /* Hinweis/Fotoordner */
#define PHY_CARD_H 394     /* Kartenhoehe */
/* W929: Hinweise rechts neben Cinematic und Grain GIF - drei Zeilen Platz (vorher 34 hoch: der Cinematic-Hinweis wurde
 * DE bei 100 % und EN/DE bei 150 % nach zwei Zeilen abgeschnitten, gemessen in Fall 74br) */
#define PHY_HINT_X (CX0 + 362)
#define PHY_HINT_W (CW - 18 - 362)
#define PHY_HINT_H 50
#define ID_GG_SIZE 3872    /* W871 (vorher 3854, kollidierte mit ID_CTR_ROW0 3852..3857 aus W850): Korn-GIF-Groesse (360/540/720/1080/Full) */
#define ID_GG_SECS 3873    /* W871 (vorher 3855): Korn-GIF-Dauer (1/2/3 s) */
#define PHY_TXTH 34
#define VOL_N 21          /* Listen 100 %, 95 %, ... 0 % (5er-Schritte, wie ESC) */
#define EXY 18             /* W303: Ton-Karte 18 hoeher (Platz fuer die Lautstaerke; W929: Fotokarte auf eigener Seite) */
/* W250 UPDATE-CHECK: Hinweis (Spielen), Einstellung (Erweitert). Die Erstabfrage (frueher ID_UPD_YES/NO 1150/1151)
 * ist seit W896 Frage 1 des Abfragesystems (launcher_questions.c); die IDs bleiben frei. */
#define ID_UPD_OPEN 1152
#define ID_UPD_AUTO 1153
#define ID_UPD_NOW 1154
#define ID_LSET_OPEN 2900  /* Zahnrad (Kopf, rechts): Launcher-Einstellungen */
#define ID_NETM0 2901      /* ... 2903: Auswahl steelnet / Nur Version / Offline (Seite P_LSET) */
/* 2904..2906 frei (bis W896 Knoepfe der Erstabfrage-Karte auf Spielen; jetzt Frage im Abfragesystem) */
/* 2908 frei: ID_MP_GOSET (Sprung Multiplayer -> Launcher-Einstellungen), W635 entfernt */
/* 2909 frei: ID_LOC_MP_GO (Sprung Karte Multiplayer -> Seite Multiplayer), W635 entfernt */
#define ID_LOC_START_MENU 2912 /* W555c: LoC > Spielen, Pfeil rechts am grossen Start (Menue Spielen / Solo practice) */
#define ID_LOC_SOLO 2913       /* W629: LoC > Tools, Werkzeug-Karte "Solo test": Knopf "Start solo test" */
#define ID_SBCQ_YES 2914       /* W629: Ersteinrichtung "Original-Controller einrichten?" -> Anleitung */
#define ID_SBCQ_NO 2915        /* W629: ... "Not now" (gemerkt) */
#define FOOT_START_W 118       /* Fussleiste: Launch (SB, daneben der Pfeil 30 + 2) */
#define LOC_FOOT_START_W 150   /* W629: LoC ohne Launch-Menue - Launch ueber die ganze Breite */
#define ID_LSET_RELPAGE 2910 /* Seite P_LSET: Release-Seite oeffnen (nur bei neuerer Version) */
#define LSET_LANG_Y CY0    /* Seite P_LSET: Karte Sprache & Fenster (rechts oben) */
#define LSET_R_X COL2
enum { NETM_STEEL, NETM_VER, NETM_OFF, NETM_N };
/* --- Farben ------------------------------------------------------- */
#define C_BASE RGB(11, 13, 17)
#define C_PANEL RGB(21, 24, 30)
#define C_TEXT RGB(234, 237, 242)
#define C_DIM RGB(152, 160, 172)
#define C_FAINT RGB(108, 116, 128)
#define C_ACCENT RGB(226, 150, 58)
#define C_ACCENT_HI RGB(242, 168, 78)
#define C_ACCENT_LO RGB(196, 126, 42)
#define C_ON_ACCENT RGB(24, 18, 10)
#define C_INPUT RGB(30, 34, 42)
#define C_INPUT_BRD RGB(62, 69, 82)
#define C_BTN RGB(44, 49, 60)
#define C_BTN_HI RGB(58, 64, 77)
#define C_OK RGB(92, 196, 124)
#define C_WARN RGB(232, 176, 64)
#define C_ERR RGB(236, 96, 84)
#define C_DANGER RGB(206, 112, 102) /* W399/W418: gedaempftes Rot (Konto loeschen) */
#define C_DIALOG RGB(24, 27, 33)
/* --- Steuerelement-Register ---------------------------------------- */
enum {
    K_BTN = 1, K_ACCENT, K_BIG, K_NAV, K_TOGGLE, K_TBMIN, K_TBCLOSE,
    K_SEG, /* W172: Segment-Knopf (gewaehlt = Akzent) */
    K_RADIO, /* W173: Optionsfeld mit Erklaerung ("Titel\nHilfe") */
    K_EDIT = 10, K_COMBO, K_COMBOEDIT, K_MEMO, K_STATIC, K_LIST,
    K_TRACK = 17, /* W143: Schieberegler (Totzonen) */
    K_PKLIST = 18, /* W172: Packs-Liste (eigene Zeichnung, Ziehen) */
    K_ICON = 19 /* W287: Symbol mit Tooltip (Static, eigene Zeichnung, Text = zugaenglicher Name) */
};
typedef struct {
    HWND h;
    HWND parent;
    int id;
    int page;
    int kind;
    int x, y, w, h_; /* logisch */
    int checked;
    int hover;
    int ph; /* W641: Combobox - zuletzt per ui_place gesetzte Fensterhoehe (inkl. Liste), 0 = noch nie */
    int cut; /* W665: oben verdeckter Teil (logisch) beim Aus-/Einfahren eines Unterpunkts der Seitenleiste, 0 = ganz */
} uictl_t;
#define UI_MAX 512 /* W839: 448 hatte mit Transfer (12 Elemente) weniger als 24 frei (Fall 74w); W650: 384 war voll (16 Elemente Packs > Community, Testpartner-Dialog verlor sein Profilfeld); W287: + Symbole; W373: 240 war voll (letzter Knopf des Belegungsdialogs fehlte); W487: 288 voll (+4 Gamertag); W546: 320 voll (Ganghebel-Dialog ueber dem Belegungsdialog) */
#define EDGE_W1 88
/* W278 ORIG-FLAG: Hinweis "nicht die Original-Optik" (Block "W278 ORIGFLAG" vor build_controls) */
#define ID_ORIG_RESET 2780     /* Spielen: "Back to original" (nur Grafik) */
#define ID_ORIG_ONCE 2781      /* Spielen: Einmal-Start im Original-Modus */
#define ID_ORIG_RESET_LOC 2782 /* LoC-Spielen: "Back to original" (W293: im Band unten) */
#define ID_XEXP_DISP 2783  /* Anzeige: Seitenverhaeltnis */
#define ID_XEXP_IMAGE 2784 /* Grafik: Bild */
#define ID_XEXP_WORLD 2785 /* Grafik: Welt */
#define ID_XEXP_HUD 2786   /* Grafik: HUD & Cockpit */
#define ID_XEXP_PACKS 2787 /* Packs: installierte Packs */
#define ID_XWARN_SB 2788   /* Spielen (SB): Hinweisband */
#define ID_XWARN_LOC 2789  /* Spielen (LoC): Hinweisband (W293: unten wie SB) */
#define ID_XEXP_FIRST ID_XEXP_DISP
#define ID_XEXP_LAST ID_XEXP_PACKS
#define ID_LAYOUT_LBL 2790 /* W287: Beschriftung "Groesse" vor der Layout-Kombi */
#define ID_XEXP_PHOTO 2791 /* W290: Kolben an der Karte "Fotos & Screenshots" (breit, REPLAY/Logo aus) */
/* 2792 frei: W291 ID_SHOWADV ("Erweiterte Einstellungen zeigen"), W635 entfernt */
#define HDR_TIP_ID0 0x7F40              /* W403: Tooltip-Werkzeuge der Kopf-Chips (+ HDR_CHIP_ST/UPD) */
/* Schriften */
enum { F_BODY, F_SMALL, F_SEMI, F_CARD, F_BRAND, F_HERO, F_BIG, F_ICON,
       F_MONO, F_TINY, F_ICONSM, F_GAME, F_N }; /* W398: F_GAME = Wortmarken-Tabs im Kopf */
#define SX(v) (MulDiv((v), g_dpi, 96))
typedef struct {
    HDC dc;
    HBITMAP bmp;
    HGDIOBJ old;
    uint32_t *px;
    int w, h;
} canvas_t;
/* Pixel-Helfer der Software-Zeichnung (launcher_gui_draw.c cv_*, Hangar hfill/hframe): Abdeckung 0..1 des
 * Pixelmittelpunkts (px, py) durch ein abgerundetes Rechteck (Abstandsfeld, Kantenglaettung 1 px) und Mischen
 * einer Farbe mit Deckkraft a256 (0..256) in ein 0x00RRGGBB-Pixel. Inline: laeuft je Pixel. */
static __inline float rr_cov(float px, float py, float x, float y, float w, float h, float r)
{
    float hw = w * 0.5f, hh = h * 0.5f, qx, qy, ox, oy, d, m;
    if (w <= 0 || h <= 0) return 0.f;
    if (r > hw) r = hw;
    if (r > hh) r = hh;
    qx = fabsf(px - (x + hw)) - (hw - r);
    qy = fabsf(py - (y + hh)) - (hh - r);
    ox = qx > 0 ? qx : 0;
    oy = qy > 0 ? qy : 0;
    m = qx > qy ? qx : qy;
    d = sqrtf(ox * ox + oy * oy) + (m < 0 ? m : 0) - r;
    d = 0.5f - d;
    return d < 0 ? 0.f : d > 1 ? 1.f : d;
}
static __inline void px_blend(uint32_t *p, int r, int g, int b, int a256)
{
    const uint32_t d = *p;
    int dr = (int)((d >> 16) & 255), dg = (int)((d >> 8) & 255), db = (int)(d & 255);
    dr += ((r - dr) * a256) >> 8;
    dg += ((g - dg) * a256) >> 8;
    db += ((b - db) * a256) >> 8;
    *p = ((uint32_t)dr << 16) | ((uint32_t)dg << 8) | (uint32_t)db;
}
static const struct {
    const char *label; /* NULL = lkey uebersetzen */
    unsigned w, h;
    const char *lkey;
} kPresets[] = {
    { "640 " U8_TIMES " 480 (4:3)", 640, 480, NULL },
    { "1280 " U8_TIMES " 720 (16:9)", 1280, 720, NULL },
    { "1600 " U8_TIMES " 900 (16:9)", 1600, 900, NULL },
    { "1920 " U8_TIMES " 1080 (16:9)", 1920, 1080, NULL },
    { "2560 " U8_TIMES " 1440 (16:9)", 2560, 1440, NULL },
    { "2560 " U8_TIMES " 1080 (21:9)", 2560, 1080, NULL },
    { "3440 " U8_TIMES " 1440 (21:9)", 3440, 1440, NULL },
    { NULL, 0, 0, "gui.preset_custom" },
};
#define KPRESETS_N ((int)(sizeof kPresets / sizeof kPresets[0]))
/* W81: Bildwiederholrate im exklusiven Vollbild (0 = Desktop-Rate). */
static const struct {
    int hz;
    const char *label; /* NULL = lkey uebersetzen */
    const char *lkey;
} kFsHz[] = {
    { 0, NULL, "gui.fshz_desktop" }, { 60, "60 Hz", NULL },   { 75, "75 Hz", NULL },   { 100, "100 Hz", NULL },
    { 120, "120 Hz", NULL }, { 144, "144 Hz", NULL }, { 165, "165 Hz", NULL }, { 240, "240 Hz", NULL },
};
#define KFSHZ_N ((int)(sizeof kFsHz / sizeof kFsHz[0]))
static const int kEdgeW[] = { 5, 8, 10, 12, 18, 25 };
#define KEDGEW_N ((int)(sizeof kEdgeW / sizeof kEdgeW[0]))
static const int kEdgeS[] = { 60, 80, 90, 100 };
#define KEDGES_N ((int)(sizeof kEdgeS / sizeof kEdgeS[0]))
#define ID_LAYOUT 1290 /* W281: Layout-Vorschau (Navigation unten, nur a/b) */
#define XI_W 30 /* W287: Experimentell-Symbol in der Kartenkopfzeile (wie unten) */
/* Seite Spielen: Kurzstatus (Zeilen) */
typedef struct {
    const char *label;
    char value[400];
    COLORREF col;
} sumrow_t;
#define SUM_N 5
enum { PSR_TXT, PSR_MSG, PSR_DISC, PSR_N }; /* W635: PSR_FOLDERQ entfaellt */
#define PLAY_SETUP_H 196 /* W635: Einrichtungskarte ohne Ordner-Zeile (vorher 232) */
typedef struct {
    const char *text;
    int font, x, y, w, h, single, reason;
    COLORREF col;
} psrow_t;
#define UPD_X (CX0 + 340)
#define UPD_Y (CY0 + 78)
#define UPD_W (CW - 340)
/* W183 VR-FIX3: Stufen der VR-Render-Aufloesung (Kombi ID_VRRES) */
static const int kVrRes[] = { 50, 60, 65, 70, 80, 85, 90, 100, 120 };
#define KVRRES_N ((int)(sizeof kVrRes / sizeof kVrRes[0]))
/* W178 COMM-BG: beide Editionen haben die Launcher-Karte (Hintergrundbild). */
#define ADV_DIAG_Y CY0 /* W468: +24 (Zeile Bildtakt); W250: +32 (Launcher-Karte mit Update-Schalter); W397: Karte weg, -120;
                        * W632: Karte Feinabstimmung -> Display > Advanced, Diagnose oben (vorher CY0 + 160) */
#define ADV_DIAG_DY 34 /* W190: Diagnose-Zeilen unter dem Schalter "Spielstaende schuetzen" */
#define ADV_PLAY_Y (ADV_DIAG_Y + (g_diag_open ? 292 : 260)) /* W546 (#136): Karte "Spielablauf" unter Diagnose (SB,
                                                          * Erweitert); W632: folgt ihr; W639: aufgeklappt +32 (Zeile
                                                          * "Log-Fenster anzeigen"), eingeklappt wie bisher */
#define ADV_PLAY_H 76                  /* W632: fest (vorher bis CY0 + 496) */
/* Eingebaute Ersatzbelegung (ohne Profil/Datei) = keyboard_default (input_map.c eingebaut, W636). */
static const char ks_legacy_text[] =
    "[buttons]\n"
    "bi0 = KEY:SPACE, MOUSE:LEFT\n"
    "bi1 = KEY:F, MOUSE:RIGHT\n"
    "bi2 = KEY:L, MOUSE:MIDDLE\n"
    "bi3 = KEY:SHIFT+KEY:DELETE\n" /* W403: Eject (Standard, Akkord gegen Versehen) */
    "bi4 = KEY:H\n"
    "bi5 = KEY:I\n"
    "bi6 = KEY:ENTER\n"
    "bi8 = KEY:M\n"
    "bi9 = KEY:TAB\n"
    "bi11 = KEY:Z\n"
    "bi12 = KEY:X\n"
    "bi13 = KEY:V\n"
    "bi18 = KEY:C\n"
    "bi20 = KEY:O\n"
    "bi21 = KEY:N\n"
    "bi27 = KEY:R\n"
    "[axes]\n"
    "aim_x.neg = KEY:LEFT:cond=!SHIFT\n"
    "aim_x.pos = KEY:RIGHT:cond=!SHIFT\n"
    "aim_x = MOUSE:X:mode=aim\n"
    "aim_y.neg = KEY:UP:cond=!SHIFT\n"
    "aim_y.pos = KEY:DOWN:cond=!SHIFT\n"
    "aim_y = MOUSE:Y:mode=aim\n"
    "rot.neg = KEY:A\n"
    "rot.pos = KEY:D\n"
    "sight_x.neg = KEY:LEFT\n"
    "sight_x.pos = KEY:RIGHT\n"
    "sight_x = MOUSE:X:mode=sight\n"
    "sight_y.neg = KEY:UP\n"
    "sight_y.pos = KEY:DOWN\n"
    "sight_y = MOUSE:Y:mode=sight\n"
    "pedal_l = KEY:LCTRL, MOUSE:X1, MOUSE:X2\n"
    "pedal_m = KEY:S\n"
    "pedal_r = KEY:W\n"
    "[gear]\n"
    "gear.up = KEY:E\n"
    "gear.down = KEY:Q\n"
    "tuner.up = KEY:T\n"
    "tuner.down = KEY:G\n"
    "[vr]\n"
    "vr_recenter = KEY:F8\n"
    "[client]\n"
    "pause = KEY:PAUSE\n"
    "feedback_shot = KEY:F11\n"
    "feedback_clip = KEY:F9\n"
    "photo = KEY:SHIFT+KEY:F12\n"
    "quick_shot = KEY:F12\n"
    "orig_view = KEY:SHIFT+KEY:F8\n"
    "replay_exit = KEY:BACKSPACE\n"
    "net_hud = KEY:F3\n"; /* W283; W290 photo/quick_shot; W299 replay_exit; W374 net_hud */
enum { KS_BTN, KS_TOG, KS_EJECT, KS_DIAL, KS_GEAR, KS_LEVER, KS_TRIG,
       KS_KNOB, KS_SIGHT, KS_SBTN, KS_PEDAL, KS_ROT, KS_LEDR, KS_LEDG,
       KS_LEDB };
enum { KS_G_LEFT, KS_G_CENTER, KS_G_RIGHT, KS_G_PEDALS, KS_G_N };
typedef struct {
    const char *id;    /* CSS-Kennung: el-<id>, co-<id>, e-<id> */
    const char *lkey;  /* Name (Tabelle, Tooltip) */
    const char *skey;  /* Kurzname in der Zeichnung (NULL = lkey) */
    const char *elems; /* Profil-Elemente, je ein Leerzeichen getrennt */
    unsigned char shape, grp;
    short x, y, w, h;  /* Form (Knopf/Hebel: Rechteck; Kreis: Mitte+r) */
    short lx, ly, lw;  /* Callout-Kasten; lw = 0: Zeilen unter der Kappe */
    short ax, ay;      /* Leader-Start (0 = keiner) */
} ks_elem_t;
#define KS_C(id, lk, sk, el, sh, g, x, y, w, h) \
    { id, lk, sk, el, sh, g, x, y, w, h, 0, 0, 0, 0, 0 }
#define KS_COM(id, c) \
    KS_C(id, "bind." id, NULL, id, KS_BTN, KS_G_CENTER, 428 + (c) * 46, 76, \
         40, 30)
#define KS_LED(id, sk, sh, c, r) \
    KS_C(id, "bind." id, sk, id, sh, KS_G_CENTER, 668 + (c) * 78, \
         76 + (r) * 80, 72, 26)
#define KS_ROW(id, c, y) \
    KS_C(id, "bind." id, NULL, id, KS_BTN, KS_G_CENTER, 434 + (c) * 152, y, \
         140, 24)
#define KS_MM(id, sk, c, r) \
    KS_C(id, "bind." id, sk, id, KS_BTN, KS_G_RIGHT, 936 + (c) * 116, \
         384 + (r) * 80, 108, 24)
#define KS_TG(id, sk, x, y) \
    KS_C(id, "bind." id, sk, id, KS_TOG, KS_G_LEFT, x, y, 88, 24)
static const ks_elem_t ks_elems[] = {
    /* Linker Block */
    { "gear", "gui.svg_gear", NULL,
      "gear.up gear.down gear.r gear.n gear.1 gear.2 gear.3 gear.4 gear.5",
      KS_GEAR, KS_G_LEFT, 26, 92, 116, 360, 24, 470, 120, 84, 452 },
    { "rot", "gui.svg_rot", NULL, "rot rot.neg rot.pos",
      KS_ROT, KS_G_LEFT, 176, 196, 204, 16, 160, 68, 114, 252, 182 },
    { "sight", "gui.svg_sight", NULL,
      "sight_x sight_y sight_x.neg sight_x.pos sight_y.neg sight_y.pos",
      KS_SIGHT, KS_G_LEFT, 278, 204, 14, 0, 282, 250, 114, 284, 217 },
    { "bi33", "bind.bi33", NULL, "bi33",
      KS_SBTN, KS_G_LEFT, 278, 204, 6, 0, 282, 68, 114, 281, 199 },
    KS_TG("bi34", "gui.svg_t_filter", 158, 552),
    KS_TG("bi35", "gui.svg_t_oxygen", 194, 472),
    KS_TG("bi36", "gui.svg_t_fuel", 254, 552),
    KS_TG("bi37", "gui.svg_t_buffer", 288, 472),
    KS_TG("bi38", "gui.svg_t_vtloc", 310, 392),
    /* Mittelblock */
    KS_COM("bi28", 0), KS_COM("bi29", 1), KS_COM("bi30", 2),
    KS_COM("bi31", 3), KS_COM("bi32", 4),
    { "tuner", "gui.svg_tuner", NULL, "tuner.up tuner.down",
      KS_DIAL, KS_G_CENTER, 540, 250, 58, 0, 480, 344, 120, 540, 312 },
    KS_LED("bi16", NULL, KS_LEDR, 0, 0),
    KS_LED("bi17", "gui.svg_s_ext", KS_LEDR, 1, 0),
    KS_LED("bi18", NULL, KS_LEDR, 2, 0),
    KS_LED("bi19", NULL, KS_LEDG, 0, 1),
    KS_LED("bi20", NULL, KS_LEDG, 1, 1),
    KS_LED("bi21", NULL, KS_LEDG, 2, 1),
    KS_LED("bi22", NULL, KS_LEDB, 0, 2),
    KS_LED("bi23", NULL, KS_LEDB, 1, 2),
    KS_LED("bi24", NULL, KS_LEDB, 2, 2),
    KS_ROW("bi13", 0, 456), KS_ROW("bi14", 1, 456), KS_ROW("bi15", 2, 456),
    KS_ROW("bi25", 0, 540), KS_ROW("bi26", 1, 540), KS_ROW("bi27", 2, 540),
    /* Rechter Block: Zielhebel. bi0 (Report "MainWeapon") = grosse
     * Daumentaste oben, bi1 ("Fire", Sub-Waffe) = Abzug vorn, bi2 =
     * Lock-On oben (Quellen uneinig, s. BERICHT_M2 W184). */
    { "aim", "gui.svg_aim", NULL,
      "aim_x aim_y aim_x.neg aim_x.pos aim_y.neg aim_y.pos",
      KS_LEVER, KS_G_RIGHT, 1046, 104, 66, 220, 926, 236, 96, 1046, 200 },
    { "bi0", "bind.bi0", NULL, "bi0",
      KS_TRIG, KS_G_RIGHT, 1080, 112, 22, 18, 1124, 76, 96, 1102, 121 },
    { "bi1", "bind.bi1", NULL, "bi1",
      KS_TRIG, KS_G_RIGHT, 1030, 146, 16, 44, 926, 150, 96, 1030, 168 },
    { "bi2", "bind.bi2", NULL, "bi2",
      KS_KNOB, KS_G_RIGHT, 1062, 121, 8, 0, 926, 76, 96, 1054, 121 },
    { "bi3", "bind.bi3", "gui.svg_eject", "bi3",
      KS_EJECT, KS_G_RIGHT, 1250, 84, 36, 40, 1206, 152, 94, 1268, 136 },
    KS_MM("bi7", "gui.svg_s_open", 0, 0), KS_MM("bi8", NULL, 1, 0),
    KS_MM("bi9", NULL, 0, 1), KS_MM("bi10", NULL, 1, 1),
    KS_MM("bi11", NULL, 0, 2), KS_MM("bi12", NULL, 1, 2),
    KS_C("bi4", "bind.bi4", NULL, "bi4", KS_BTN, KS_G_RIGHT, 1192, 380, 100,
         34),
    KS_C("bi5", "bind.bi5", NULL, "bi5", KS_BTN, KS_G_RIGHT, 1192, 464, 100,
         34),
    KS_C("bi6", "bind.bi6", NULL, "bi6", KS_BTN, KS_G_RIGHT, 1192, 548, 100,
         34),
    /* Pedale: Slide-Step links, Bremse Mitte, Gas rechts */
    { "pedal_l", "gui.svg_pedal_l", NULL, "pedal_l",
      KS_PEDAL, KS_G_PEDALS, 452, 716, 84, 124, 420, 868, 150, 0, 0 },
    { "pedal_m", "gui.svg_pedal_m", NULL, "pedal_m",
      KS_PEDAL, KS_G_PEDALS, 590, 738, 140, 102, 586, 868, 150, 0, 0 },
    { "pedal_r", "gui.svg_pedal_r", NULL, "pedal_r",
      KS_PEDAL, KS_G_PEDALS, 780, 704, 84, 136, 752, 868, 150, 0, 0 },
};
enum { KS_SRC_KEY, KS_SRC_MOUSE, KS_SRC_PAD, KS_SRC_N };
static const char ks_fixture_text[] =
    "# W182 Fixture (keine Spieldaten)\n"
    "[buttons]\n"
    "bi0 = KEY:SPACE, MOUSE:LEFT, PAD:RB\n"
    "bi1 = KEY:F, MOUSE:RIGHT, PAD:B\n"
    "bi2 = KEY:L, MOUSE:MIDDLE, PAD:LB\n"
    "bi3 = PAD:BACK+PAD:Y\n"
    "bi4 = KEY:H, PAD:BACK+PAD:X\n"
    "bi5 = KEY:I, PAD:BACK+PAD:A\n"
    "bi6 = KEY:ENTER, PAD:START\n"
    "bi8 = KEY:M\n"
    "bi9 = KEY:TAB\n"
    "bi10 = PAD:DL, PAD:DR\n"
    "bi11 = KEY:Z\n"
    "bi12 = KEY:X\n"
    "bi13 = KEY:V\n"
    "bi17 = PAD:L3\n"
    "bi18 = KEY:C, PAD:A\n"
    "bi20 = KEY:O, PAD:BACK+PAD:B\n"
    "bi21 = KEY:N\n"
    "bi25 = PAD:Y\n"
    "bi26 = PAD:X\n"
    "bi27 = KEY:R, PAD:LB+PAD:RB\n"
    "bi28 = KEY:F5\n"
    "bi33 = PAD:R3\n"
    "bi34 = PAD:BACK+PAD:DL\n"
    "bi35 = PAD:BACK+PAD:DR\n"
    "[axes]\n"
    "aim_x.neg = KEY:LEFT:cond=!SHIFT\n"
    "aim_x.pos = KEY:RIGHT:cond=!SHIFT\n"
    "aim_y.neg = KEY:UP:cond=!SHIFT\n"
    "aim_y.pos = KEY:DOWN:cond=!SHIFT\n"
    "aim_x = MOUSE:X:mode=aim, PAD:LX:dz=0.15:curve=1.5\n"
    "aim_y = MOUSE:Y:mode=aim, PAD:LY:dz=0.15:inv=1\n"
    "rot.neg = KEY:A\n"
    "rot.pos = KEY:D\n"
    "rot = PAD:RX:dz=0.12\n"
    "sight_x.neg = KEY:LEFT:cond=SHIFT\n"
    "sight_x.pos = KEY:RIGHT:cond=SHIFT\n"
    "sight_y = PAD:RY:inv=1\n"
    "pedal_l = KEY:LCTRL, MOUSE:X1, PAD:BACK+PAD:LT\n"
    "pedal_m = KEY:S, PAD:LT:dz=0.05\n"
    "pedal_r = KEY:W, PAD:RT:dz=0.05\n"
    "[gear]\n"
    "gear.up = KEY:E, PAD:BACK+PAD:RB\n"
    "gear.down = KEY:Q, PAD:BACK+PAD:LB\n"
    "gear.n = KEY:0\n"
    "tuner.up = KEY:T, PAD:DU\n"
    "tuner.down = KEY:G, PAD:DD\n";
#define ZADIG_URL "https://zadig.akeo.ie/"
/* W748: Linux-Anleitung der SBC-Bridge im oeffentlichen Repo (liegt auch im Paket unter linux/README.md) */
#define LX_README_URL "https://github.com/Greevee-Lab/Steelbound/blob/main/poc-native/tools/linux/README.md"
#define KRC_MAX 13
static const struct {
    int rule;
    int ids[KRC_MAX];
} kRuleCtl[] = {
    { 1, { ID_MEDIA, ID_MEDIA_B, ID_XBE, ID_XBE_B, 0 } },
    { 3, { ID_START_BIG, ID_START_VR, ID_START, ID_START_MENU, 0 } },
    { 4, { ID_START_BIG, ID_START_VR, ID_START, ID_START_MENU, 0 } },
    { 5, { ID_START_VR, 0 } },
    { 7, { ID_PRESET, ID_W, ID_H, 0 } },
    { 8, { ID_FSHZ, 0 } },
    { 11, { ID_EDGE, ID_EDGE_W, ID_EDGE_S, 0 } },
    { 12, { ID_EDGE_W, ID_EDGE_S, 0 } },
    { 15, { ID_GFX_SHADOW, ID_GFX_SOFT, 0 } }, /* W173: Schatten brauchen Weltbeleuchtung */
    { 16, { ID_GFX_SOFT, 0 } },
    { 18, { ID_PK_LVL2, ID_PK_LVL4, ID_PK_CAT0, ID_PK_CAT0 + 1, ID_PK_CAT0 + 2,
            ID_PK_CAT0 + 3, ID_PK_CAT0 + 4, ID_PK_CAT0 + 5, ID_PK_CAT0 + 6,
            ID_PK_CAT0 + 7, ID_PK_CAT0 + 8, ID_PK_CAPRESET, 0 } },
    { 19, { ID_PK_CAT0, ID_PK_CAT0 + 1, ID_PK_CAT0 + 2, ID_PK_CAT0 + 3,
            ID_PK_CAT0 + 4, ID_PK_CAT0 + 5, ID_PK_CAT0 + 6, ID_PK_CAT0 + 7,
            ID_PK_CAT0 + 8, ID_PK_CAPRESET, 0 } },
    { 20, { ID_GFX_FX, 0 } }, /* W173: Effekt-Stufe (Muster D) */
    { 21, { ID_PK_TOGGLE, 0 } },
    { 23, { ID_CTRL_MOUSEOFF, 0 } },
    { 24, { ID_MOUSE_MODE, ID_MOUSE_SENS, 0 } },
    { 27, { ID_LIVE, 0 } },
    { 31, { ID_PK_ADD, 0 } },
};
#define KRULECTL_N ((int)(sizeof kRuleCtl / sizeof kRuleCtl[0]))
#define IDB_LIST 501
#define IDB_NAME 511
#define IDB_RESULT 514
#define IDB_CLEAR 533  /* W282 ISSUE6: leeres Layout (alle Spiel-Elemente leeren) */
static const char kCxFixture[] =
    "# Steelbound controls: key bindings and control settings.\n"
    "[steelbound_controls]\nformat = 1\nlauncher = 0.3.2\ngame = sb\nprofile = user_hotas\n"
    "future_key = 1\n"
    "\n[settings]\nmouse_mode = relative\nmouse_sens = 6\nstick_aim = relative\nstick_aim_sens = 5\n"
    "aim_assist = 0\nauto_gear = 0\nsbc_usb = 0\nsbc_mouse_off = 0\nmouse_invert_y = 1\npad_dz_stick = 12\n"
    "joy_cal0 = 044F:B10A,X,-30000,200,31000,4,0\nfuture_setting = 3\n"
    "\n[profile]\njoy0 = T.16000M\njoy1 = TWCS Throttle\n"
    "bi0 = KEY:SPACE, MOUSE:LEFT, JOY0:B1\nbi1 = KEY:F, MOUSE:RIGHT, JOY0:B2\n"
    "aim_x = MOUSE:X:mode=aim, JOY0:X:dz=0.05:mode=position\naim_y = MOUSE:Y:mode=aim, JOY0:Y:dz=0.05:inv=1\n"
    "rot = JOY0:RZ:dz=0.1:curve=1.5\npedal_r = KEY:W, JOY1:Z:inv=1\npedal_m = KEY:S\npedal_l = KEY:LCTRL\n"
    "gear.up = KEY:E, JOY1:B1\ngear.down = KEY:Q, JOY1:B2\ntuner.up = KEY:T, JOY0:POV1U\n"
    "tuner.down = KEY:G, JOY0:POV1D\nchaff = KEY:C, PAD:LB+PAD:X\npause = KEY:P\n"
    "orig_view = KEY:SHIFT+KEY:F8\n"
    "\n[end]\n";
#define PK_MAXN 32
#define NAV_ORDER_N 13 /* W929: + Photos (LoC 13, SB 12); W894: + Mods (LoC 12, SB 11);  W573: hoechstens (LoC 10: + Interface, Tools; SB 8: + Interface), Laenge je Spiel = nav_order_n(); W601: + Music (LoC 11, SB 9); W666: + Extras (SB 10) */
#define ID_GAME_SB 2760
#define ID_GAME_LOC 2761
#define ID_LOC_START 2762
#define ID_LOC_IMAGE 2763
#define ID_LOC_CHECK 2764
#define ID_LOC_BROWSE 2765
#define ID_LOC_FOLDER 2766
#define ID_LOC_GO0 2767 /* W293: "Change" je Bereitschaftszeile (LOC_SUM_N) */
#define LOC_SUM_N 5
#define ID_LOC_SBLOOK 2779  /* W459: Schalter "SB look (Experimental)" (LoC > Erweitert, unter Bildformat) */
#define ID_LOC_WIDE 2772   /* W326 LOC-WIDE: Auswahl Bildformat (LoC > Erweitert) */
/* 2773 frei: W326 ID_LOC_WIDE_XI (Experimentell-Symbol nur fuer 720p), W939 entfernt */
#define ID_LOC_ONL 2774       /* W334 LOC-SEC: Schalter "Online-Spiel" (Karte "Online (steelnet)", LoC-Spielen) */
#define ID_LOC_CODE 2775      /* W334: Raumcode zum Beitreten (leer = eigene Lobby mit Raumcode) */
#define ID_LOC_CODE_COPY 2776 /* W334: Raumcode der eigenen Lobby kopieren (nur sichtbar mit Code) */
#define ID_LOC_VIS 2777       /* W373 LOC-PUBLIC-LOBBY: Auswahl Oeffentlich (Standard) / Privat (mit Raumcode) */
/* W887: 2778 (Gegner glaetten), 2793..2795 (Netzmodus, eigene Bewegung, niedrigere Verzoegerung) und 2826 (Reiter
 * Rollback) frei - mit dem Rollback ausgebaut */
#define ID_LNET_RESET 2796 /* Knopf Standard wiederherstellen (alles an, Gegner glaetten Auto) */
#define ID_LNET_CLIP 2797  /* W420 LOC-CLIPDUMP: Schalter "Clip dumping unterbinden (Host-Regel)" */
#define ID_LNET_VERPAGE 2798 /* W420: Knopf Release-Seite bei Versionsablehnung (steelnet, nur dann sichtbar) */
#define ID_LNET_CHAT 2799  /* W437 LOC-CHAT: Schalter "Chat" (loc_chat, Standard an) */
#define ID_LNET_MODE 2800  /* W440 LOC-LOBBY-MODES: Auswahl Lobby-Modus beim Hosten (Sim = Standard / Arcade) */
#define ID_LNET_SNCHAT 2801 /* W446 STEELNET-CHAT: Schalter "steelnet chat" (loc_snchat, Standard an) */
#define ID_LNET_PRIV 2802 /* W450 LAUNCHER-PRIVACY-INFO: Knopf "Chat privacy" (kleines Fenster mit dem Datenschutz-Hinweis) */
#define ID_LNET_KIND 2803    /* W454 LOC-LAN-MODE: Auswahl Online (steelnet) / LAN (Karte Match, Kopf) */
#define ID_LNET_LANROOM 2804 /* W454: Raumname im LAN (leer = "LAN") */
#define ID_LNET_LANPASS 2805 /* W454: Raumpasswort im LAN (optional, nie gespeichert) */
#define ID_LNET_TAB0 2806   /* W473 MPPOLISH: Reiter "Network" der Netzwerk-Karte (Segment) */
#define ID_LNET_TAB1 2807   /* W473: Reiter "Lobby & chat" */
#define ID_LNET_MSN 2808    /* W473: Schalter steelnet-Chat im Spiel erlauben (user_loc.cfg loc_chat_mission_sn, Standard 0) */
#define ID_LNET_MLOBBY 2809 /* W473: Schalter Lobby-Chat im Spiel erlauben (loc_chat_mission_lobby, Standard 1) */
#define ID_LNET_MTEAM 2810  /* W473: Schalter Team-Chat im Spiel erlauben (loc_chat_mission_team, Standard 1) */
#define ID_LNET_CAMP 2812   /* W491 CAMP-CLIENT: nur intern - Auswahl Kampagne Saison / Testkampagne (Lobby & Chat) */
#define ID_NRQ_YES 2813     /* W496 NET-TELEMETRY: Dialog "anonyme Netzwerkstatistik" - Ja (Standard-Knopf) */
#define ID_NRQ_NO 2814      /* W496: ... Nein danke */
#define ID_LNET_NETREP 2815 /* W496: Schalter "Anonyme Netzwerkstatistik" (LoC > Netzwerk, Reiter Network) */
#define ID_LNET_HOSTMIG 2817 /* W520 HOSTMIG: Schalter "Experimental: host migration & auto host" (loc_host_migration, Standard an) */
#define ID_LNET_AUTOHOST 2818 /* W520: Schalter "Auto host" (loc_auto_host, Standard aus; braucht HOSTMIG) */
#define ID_LNET_MENUBG 2819 /* W518b MENUBG: Schalter "Menu background layer" (loc_menu_bg, Standard an) */
#define ID_LNET_MENUOV 2820 /* W541 MENU-WIDGET: Schalter "Main menu overview" (loc_menu_overview, Standard an) */
#define ID_LNET_CHATBAR 2816 /* W508 CHATBAR: Schalter "Chat in den Seitenbalken" (loc_chat_pos, Standard an = auto) */
#define ID_LNET_TAB2 2821   /* W577 NET-JITTER: Reiter "Lockstep" der Netzwerk-Karte (Segment) */
#define ID_LNET_LSCU 2822   /* W577: Schalter "Smooth catch-up" (loc_ls_catchup: an = Standard 125, aus = 200 = Original x2) */
#define ID_LNET_LSCALM 2823 /* W577: Schalter "Calm buffer" (loc_ls_calm, Standard an) */
#define ID_LNET_LSHOLD 2824 /* W577: Schalter "Ride out short dropouts" (loc_stall_hold: an = Standard 60 s, aus = 0) */
#define ID_LNET_LSIL 2825   /* W613: Schalter "Experimental: instant look & aim" (loc_ls_instant_look, Standard aus) */
#define ID_LNET_NETWARN 2827 /* W726 NET-INDICATOR: Schalter "Network warnings in game" (loc_net_warn in user_loc.cfg, Standard an) */
/* W496 (launcher_gui_netrep.c) */
extern int g_nrq_cfg, g_nrq_dismiss, g_nrq_open, g_nrq_asked_now;
int nrq_should_ask(int cfg, int dismiss, int steel, int upd_ask);
int nrq_consent(void);
void nrq_set_append(char *set, size_t cap); /* W757: net_report genau mit Zustimmung (auch LAN) */
__declspec(noinline) void w496_gui_selftest(int *pass, int *fail);
void nrq_load(void);
void nrq_eval(void);
/* W629 SBC-ASK: Ersteinrichtung "Original-Controller einrichten?" (launcher_gui_netrep.c) */
extern int g_sbcq_cfg, g_sbcq_open, g_sbcq_asked_now;
int sbcq_should_ask(int answered, int sbc_on, int upd_ask, int nrq_open);
void sbcq_load(void);
void sbcq_eval(void);
void sbcq_answer(int guide);
void nrq_set(int yes);
void nrq_dismiss(void);
void nrq_build(HWND w);
void nrq_relabel(void);
int nrq_visible(int id);
int nrq_command(int id);
void nrq_paint(void);
/* W522 CRASH-TELEMETRY Stufe 2 (launcher_gui_netrep.c): Exitcode des Spiels einordnen, Datensatz ergaenzen/anlegen */
#define NRQ_CT_TIMER 522 /* Ende des LoC-Spiels beobachten (1 s) */
int nrq_crash_note_dir(const char *dir_u8, unsigned long code, int game, unsigned run_s);
void nrq_crash_after_exit(unsigned long code, int game, ULONGLONG t0);
void nrq_ct_watch(void *proc);
void nrq_ct_tick(void);
int nrq_sb_set_append(char *set, size_t cap);
extern ULONGLONG g_client_t0;
/* W757 REPORT-FLUSH (launcher_gui_netrep.c, Logik launcher_netrep_q.c): vorgemerkte Berichte ueber den Konto-Dienst
 * senden - beim Launcher-Start und nach jedem Spielende, nur mit Zustimmung und Stufe steelnet (auch nach LAN-Spielen) */
#define WM_APP_NRQ (WM_APP + 53) /* Ergebnis des Versands (l = Auftrag) */
/* W768 PERF-REPORT: Frage "anonyme Leistungsberichte" (eigene Zustimmung), Schalter + Vorschau (launcher_gui_perfrep.c) */
#define WM_APP_PRQ (WM_APP + 54) /* Start: Vorschau vor dem ersten Senden zeigen */
#define ID_PRQ_YES 3790     /* W768: Frage Leistungsberichte - Ja (Standard-Knopf) */
#define ID_PRQ_NO 3791      /* W768: ... Nein danke */
#define ID_LSET_PERF 3792   /* W768: Optionen > Datenordner: Schalter "Anonymous performance reports" */
#define ID_LSET_PERFPV 3793 /* W768: ... Knopf "Preview" (zeigt genau, was gesendet wuerde) */
/* W859 SLOW-PC (#259): wegklickbare Warnung nach einem Online-Match, in dem der eigene PC gebremst hat
 * (launcher_gui_slowpc.c, Datei slow_pc.txt des Spiels, Regeln harness/src/loc_slowpc_core.h) */
#define ID_SPQ_APPLY 3870   /* W859 (vorher 3852, kollidierte mit ID_CTR_ROW0 aus W850): "Apply recommended settings" (mit Rueckfrage, nur Grafik, Undo) */
#define ID_SPQ_CLOSE 3871   /* W859 (vorher 3853): "Dismiss" (bis zum naechsten Auftreten) */
extern int g_spq_open;
extern unsigned long long g_spq_dismissed;
struct lspc_rec;
void spq_load(void);
void spq_eval(void);       /* zeigen, wenn eine neue Datei liegt (LoC-Reiter, keine andere Frage offen) */
void spq_dismiss(void);    /* Esc / "Dismiss" */
void spq_after_exit(void); /* Ende des LoC-Spiels */
void spq_build(HWND w);
void spq_relabel(void);
int spq_visible(int id);   /* -1 = keine Aussage */
void spq_paint(void);
int spq_command(int id);
int spq_plan(int cause, int bneck, int cur_original, int cur_ipf, int *set_orig, int *ipf_off); /* rein */
void spq_text(const struct lspc_rec *r, char *out, size_t cap);                                 /* rein */
void spq_test_plan(int *orig, int *ipf);
extern int g_prq_cfg, g_prq_dismiss, g_prq_seen, g_prq_open, g_prq_asked_now;
extern unsigned g_prq_boot_ms;
int prq_should_ask(int cfg, int dismiss, int steel, int upd_ask, int nrq_open);
int prq_consent(void);
int prq_level(void);                  /* 0 aus, 1 sammeln (Vorschau fehlt), 2 sammeln und senden */
int prq_logs(char *logs, size_t cap);
void prq_set_append(char *set, size_t cap); /* ";perf_report=N[;perf_lboot=ms]" (SB und LoC) */
void prq_note_boot(void);
void prq_load(void);
void prq_set(int yes);
void prq_eval(void);
void prq_dismiss(void);
void prq_build(HWND w);
void prq_build_lset(HWND w, int x, int y, int cw);
void prq_relabel(void);
int prq_visible(int id);
void prq_paint(void);
int prq_command(int id);
int prq_preview_text(char *out, size_t cap, int *n_out);
int prq_preview_modal(int mode, int gate);
void prq_preview_run(int gate);
void prq_gate_eval(void);
void prq_gate_msg(void);
void prq_after_exit(void);
int nrq_flush_kick(void);       /* 1 = gestartet (Selbsttest g_nrq_fl_dry: nur gezaehlt) */
void nrq_flush_msg(LPARAM lp);  /* WM_APP_NRQ */
int nrq_flush_sent(void);       /* 1 = letzter Versand hat alles abgegeben (Karte: "Report sent") */
/* W644 EXIT-WATCH (launcher_gui_netrep.c, Logik launcher_diag.c): gestartetes Spiel beobachten (game 0 = SB,
 * 1 = LoC); ungeordnetes Ende ohne Client-Bericht -> Launcher-Bericht im Absturz-Ordner, Karte sofort. */
void xw_begin(int game, void *proc);
void xw_tick(int game);
int xw_end(int game, unsigned long code); /* W720: Rueckgabe wie xw_finish */
int xw_finish(int game, unsigned long code, ld_exit_t *x, const char *since, int lst); /* W720 */
/* W713 PROTON-DIAG: Start-Meilensteine des Launchers, Rueckfall beim naechsten Start, opt-in-Datensatz per Knopf */
void xw_launch_begin(int game, const char *image_u8);
int xw_shader_gate(void);                              /* W857: Wine-Shader-Compiler zu alt? 1 = starten */
int xw_shader_text(char *out, size_t cap, int full);   /* W857: Hinweistext (1 = Compiler zu alt) */
void xw_launch_spawned(int ok, unsigned gle, void *proc);
void xw_fallback(void);
void xw_fallback_note(void);
void xw_ct_pending_flush(void);
int xw_ct_pending(void);
void nrq_ask_now(void);
void dg_after_exit(void); /* launcher_diag.inc: Absturz-Karte neu pruefen */
void dg_wine_status(const char *step); /* W866 (#262): Statuszeile nach Startabbruch unter Wine/Proton */
__declspec(noinline) void w522_gui_selftest(int *pass, int *fail);
__declspec(noinline) void w757_gui_selftest(int *pass, int *fail); /* W757 REPORT-FLUSH (Fall 77j) */
__declspec(noinline) void w768_gui_selftest(int *pass, int *fail); /* W768 PERF-REPORT (Fall 77k) */
__declspec(noinline) void w859_gui_selftest(int *pass, int *fail); /* W859 SLOW-PC (Fall 77m, #259) */
#define LOC_SUM_Y (CY0 + 216) /* Karte "Ready to play" (wie SB) */
#define LOC_SUM_H 220         /* 8 px Luft bis zum Band (OB_Y_LOC) */
#define LOC_DISC_Y CY0        /* Erweitert: Disc-Karte */
#define LOC_DISC_H 220
#define LOC_DATA_X COL2         /* W635 LAUNCHER-CLEAN2: Spielstaende & Daten rechts neben der Disc (rechte Spalte war leer) */
#define LOC_DATA_Y CY0
#define LOC_DATA_H 118
#define LOC_ONL_Y CY0 /* W397: Karte Account auf LoC > Multiplayer rechts oben (frueher Erweitert unten links) */
#define LOC_ONL_H 184 /* W473: +34 (Match: Zeile Verbindung; Konto: Zustand + Erklaerung) */
#define ACC_X COL2    /* W397: x der Karte Account */
#define LOC_WIDE_Y (CY0 + 160) /* W397: Launcher-Karte weg; 28.11.: 136 -> 160, unter der seit W468 hoeheren Karte Feinabstimmung (endet 148) */
#define LOC_WIDE_H 204
#define LOC_SBL_Y (LOC_WIDE_Y + LOC_WIDE_H + 8) /* W459: Karte "SB look" unter Bildformat (endet 8 px ueber dem Band) */
#define LOC_SBL_H 88
#define LOC_NET_X UPD_X
#define LOC_NET_Y UPD_Y
#define LOC_NET_W UPD_W
#define LOC_NET_H 104 /* W629: kompakt - Kopf mit Knopf, Punktzeile, optional eine Zeile (Raumcode/Warnung); vorher 138 */
#define MP_CARD_L1 44 /* W629: Punktzeile (Kontostand bzw. LAN) */
#define MP_CARD_L2 66 /* W629: zweite Zeile nur bei Raumcode/LAN-Stand/Warnung (2 Zeilen klein) */
#define MP_CARD_BTN_W 150 /* W629: ein Knopf rechts im Kopf (Create account ... bzw. Multiplayer ...) */
#define ONL_TIMER 26 /* W334: loc_net_status.txt nachlesen (2 s, nur LoC-Spielen) */
#define LOC_ISO "D:\\Games\\Line of Contact.iso"
#define LOC_SB_ISO "D:\\Games\\Steel Battalion (Europe).iso"
#define ID_LOCTP_OPEN 2880
#define ID_LOCTP_STOP 2881
#define LNET_MODE_KEY "launcher_loc_play_mode"
/* W353 LOC-DURCHSTICH: err= (Fehlergrund des Clients, loc_tun.c tl_write_status) -> Meldung de/en */
static const char *const kOnlErr[][2] = {
    { "dns", "gui.loc_onl_err_dns" },         /* kein Netz bzw. Treffpunkt-Name nicht aufloesbar */
    { "connect", "gui.loc_onl_err_connect" }, /* Aufbau zum Treffpunkt gescheitert (Netz/Firewall/Dienst aus) */
    { "lost", "gui.loc_onl_err_lost" },       /* Verbindung zum Treffpunkt verloren, neuer Versuch */
    { "code", "gui.loc_onl_err_code" },       /* Raumcode nicht gefunden */
    { "full", "gui.loc_onl_err_full" },       /* Lobby voll */
    { "rate", "gui.loc_onl_err_rate" },       /* zu viele Versuche */
    { "path", "gui.loc_onl_err_path" },       /* Mitspieler weder direkt noch ueber Relay erreichbar */
    { "closed", "gui.loc_onl_err_closed" },   /* W366: Host hat die Lobby geschlossen (Spiel beendet) */
    { "replaced", "gui.loc_onl_err_replaced" }, /* W545: Konto an anderer Stelle angemeldet (zweite Instanz) */
};
#define ONL_ERR_N ((int)(sizeof kOnlErr / sizeof kOnlErr[0]))
/* 2920 frei: ID_LOC_GATE_GO (Sprung "steelnet waehlen"), W635 entfernt - Zeile Online "Change" fuehrt dorthin */
/* 2921 frei: ID_LOC_IMG_GO (Sprung "Disc-Abbild waehlen"), W635 entfernt - Zeile Spiel "Change" fuehrt dorthin */
#ifndef SB_NET_VERSION
#define SB_NET_VERSION ""
#endif
#define ID_LOC_WPRESET 2916 /* W873 LOADOUT-DEFAULTS: LoC > Tools, Schalter "Use for new pilots" (loc_wpreset in user_loc.cfg) */
#define ID_LOC_WPAPPLY 2917 /* W873: "Apply now" (Tabelle in vorhandene Piloten, Sicherung vorher) */
#define ID_LOC_WPUNDO 2918  /* W873: "Undo" (juengste Sicherung zurueck) */
#define WPL_CARD 2          /* W873: Index der Werkzeug-Karte (kTools, launcher_gui_iface.c; Testpartner danach) */
/* W882 REPLAY-KAMERA (Nachtrag 13.12.: Steuerung statt Tools): Seite Steuerung mit zwei Unterpunkten in der Leiste
 * (Controller = bisherige Seite, Replay camera = launcher_gui_rcam.c), beide Spiele. Links Karte "Freie Replay-Kamera
 * (Experimental)" mit Schalter und Einstellungen, rechts die aktuelle Belegung der Kamera-Aktionen aus dem Profil
 * (Gruppe Replay camera der Belegungsliste) und "Belegen...". IDs 3880..3890. */
#define ID_RCAM_ON 3880     /* Schalter replay_freecam */
#define ID_RCAM_SPEED 3881  /* Tempo */
#define ID_RCAM_DAMP 3882   /* Daempfung */
#define ID_RCAM_FOV 3883    /* Sichtfeld-Grenzen */
#define ID_RCAM_DOF 3884    /* Tiefenschaerfe beim Einschalten */
#define ID_RCAM_FOCUS 3885  /* Fokus */
#define ID_RCAM_STR 3886    /* Staerke */
#define ID_RCAM_XEXP 3887   /* Experimentell-Symbol (Kolben, W287) im Kartenkopf */
#define ID_NAVSUB_CTL0 3888 /* Unterpunkte von Steuerung: 3888 Controller, 3889 Replay camera (nur auf Steuerung) */
#define CTL_NTAB 2
#define ID_RCAM_BIND 3890   /* "Belegen..." - Belegungsdialog auf der Gruppe Replay camera */
#define BIND_GRP_RCAM 6     /* Gruppe der Belegungsliste (lctrl_elem_group) */
extern int g_ctl_tab;            /* 0 Controller, 1 Replay camera */
extern int g_bind_start_grp;     /* launcher_gui_bind.c: beim Oeffnen gewaehlte Gruppe (-1 = erste Aktion) */
void ctl_tab_open(int tab);      /* Unterpunkt waehlen (wie mod_tab_open) */
int rcam_command(int id, int code); /* 1 = behandelt (Unterpunkte, Belegen...) */
void rcam_build(HWND w);
int rcam_visible(int id, int page); /* -1 = nicht eigenes Element */
void rcam_paint(void);              /* Seite Steuerung > Replay camera */
void rcam_keys_refresh(void);       /* Belegung aus dem gewaehlten Profil neu lesen (update_ctrl_overview) */
const char *rcam_keys_of(const char *action); /* lesbare Belegung einer Aktion (Kartentext, Selbsttest) */
void rcam_keys_from_text(const char *text);   /* Selbsttest: Belegung aus Profiltext */
void rcam_card_text(char *t, size_t cap);     /* Kurztext der Karte (aktuelle Taste an/aus) */
__declspec(noinline) void w882_gui_selftest(int *pass, int *fail); /* W882 REPLAY-KAMERA (Fall 74ab) */
void bind_row_keys(const lctrl_bind_t *b, int idx, char *keys, size_t cap); /* launcher_gui_bind.c */
void rcam_from_settings(const launcher_settings_t *s);
void rcam_to_settings(launcher_settings_t *s);
void rcam_relabel(void);
void wpl_build(HWND w);                    /* W873 launcher_gui_wpreset.c */
int wpl_command(int id, int code);
int wpl_visible(int id, int page);         /* -1 = nicht eigenes Element */
void wpl_load(void);
void wpl_flush(void);
void wpl_sync_ui(void);
void wpl_relabel(void);
const char *wpl_card_text(char *buf, size_t cap);
/* W892 SHARE: Karte "VT configuration" - Import/Export/Community/Default (launcher_gui_wpshare.c) */
#define ID_LOC_WPIMPORT 2919  /* W892: Import... (.sbloadout.json, Vorschau, Uebernehmen) */
#define ID_LOC_WPEXPORT 2934  /* W892: Export... (aktive Konfiguration oder Pilotdatei) */
#define ID_LOC_WPCOMM 2935    /* W892: Community... (Packs > Community, Art VT configurations) */
#define ID_LOC_WPDEFAULT 2936 /* W892: Community-Standard wiederherstellen */
#define ID_LOC_WPPACK 2937    /* W892 Nachtrag 2: Create VT pack... (Pack-Ersteller, launcher_gui_wpsel.c) */
#define WPX_BTN_W 84          /* Titelzeilen-Knoepfe Import.../Export... (wie Key bindings) */
#define WPX_BTN_C 120         /* Community... (W894: Mod manager...) */
#define WPX_BTN_L 168         /* W894: Apply from library... (links neben Import...) */
#define WPX_BTN_P 170         /* Nachtrag 2: Create VT pack... (links neben Community default...) */
void wpl_hdd(wchar_t *out, size_t cap);
int wpx_command(int id, int code);
int wpx_visible(int id, int page);
void wpx_relabel(void);
void wpx_sync_ui(void);
void wpx_flush(void);
int wpx_table_path(wchar_t *out, size_t cap); /* 1 = eigene (Import), 0 = mitgelieferte Tabelle */
const char *wpx_card_text(char *buf, size_t cap);
void wpx_key_value(char *out, size_t cap);    /* loc_wpreset_file aus user_loc.cfg */
void wpx_keep_prev(const wchar_t *bk, const char *prev_key);
void wpx_undo_after(const wchar_t *bk);
int wpx_import_file(const wchar_t *path);     /* Pruefen, Vorschau, Uebernehmen (auch GameBanana) */
int wpx_export_to(int src, const wchar_t *path, char *msg, size_t cap);
/* W892 Nachtrag 2: Auswahl (VT x TYPE) beim Anwenden, Pack-Ersteller (launcher_gui_wpsel.c) */
struct lwj_doc_s;
int wpx_apply_sel(const struct lwj_doc_s *imp, const unsigned char *sel, char *msg, size_t cap);
void wpx_pack_open(void);
/* W892: GameBanana-Arten (Packs > Community): LGB_KIND_* aus launcher_gbanana.h */
#include "launcher_gbanana.h"
void gbc_open_kind(int kind);                 /* Packs > Community mit dieser Art oeffnen */
/* W897 HANGAR (launcher_gui_hangar.c): eigenes Fenster fuer Piloten, Waffensaetze und VT-Farben */
enum { HANGAR_TAB_PILOTS = 0, HANGAR_TAB_COLL = 1, HANGAR_TAB_INSIG = 5 }; /* INSIG: W928 Seite Insignia */
void hangar_open(int tab, const char *ref);   /* ref = Sammlungs-Eintrag ("ws:<id>", "col:<id>") oder NULL */
int hangar_is_open(void);
void hangar_close(void);
int hangar_q_community(void);                 /* W896: Frage Community-Loadouts, Antwort Yes (Rueckgabe: Piloten, -1) */
int wpx_comm_in_use(void);                    /* W896: neue Piloten nutzen schon die Community-Standardbewaffnungen */
void hangar_init(void);                       /* Haken fuer "New pilots" (einmal beim Start) */
void hangar_cfg_flush(void);                  /* W897 2b: vorgemerkte loc_wpreset_colors[_file] nachtragen */
int hangar_key(MSG *m);                       /* W928: Tastenkuerzel der Seite Insignia (Nachrichtenschleife), 1 = verarbeitet */
int hangar_insig_pack(const wchar_t *path);   /* W928 Teil 2: Hangar > Insignia, Import-Dialog fuer dieses Pack (0 = offen) */
int wpl_avail(int id);                        /* W897: frueherer Kartenknopf ID_LOC_WP* wuerde etwas tun (ohne Knopf) */
#define ID_LOC_HANGAR 3740                    /* LoC > Tools > Karte "Hangar": Open Hangar... */
int ctrl_import_path(const char *path);       /* launcher_gui_content.c: .sbcontrols pruefen, fragen, als Profil */
#define ID_CTRL_COMM 2933                     /* W892: Controls > Key bindings > Community... */
/* 2923 frei: W571 ID_LOC_VR (grauer VR-Knopf bei LoC), W914 entfernt - an seiner Stelle ID_LOC_HANGAR_PLAY */
#define ID_LOC_HANGAR_PLAY 2926 /* W914: LoC > Spielen: Knopf "Hangar" unter "Play Line of Contact" (oeffnet den Hangar wie Tools) */
#define ID_LOC_VER_GO 2922/* LoC > Spielen: "Release-Seite oeffnen" bei Versionssperre */
#define WM_APP_ACC (WM_APP + 22) /* Ergebnis eines Konto-Auftrags (l = acc_job_t*) */
#define ID_ACC_NAME 2850       /* Karte/Seite: Kontoname */
#define ID_ACC_CREATE 2851     /* Karte/Seite: Konto erstellen */
#define ID_ACC_X_LOGIN 2852    /* W418: Login und Passwort (W502: Knopf, oeffnet das Formular in der Karte) */
#define ID_ACC_SIGNIN 2853     /* Karte: Ich habe schon ein Konto (-> Kontoseite) */
#define ID_ACC_DISCORD 2854    /* Karte: Mit Discord verbinden */
#define ID_ACC_MANAGE 2855     /* Karte: Konto verwalten (-> Kontoseite) */
#define ID_LOC_MP_ACC 2856     /* W418: LoC > Spielen, Karte Multiplayer -> Kontoseite */
#define ID_ACC_V_DISCORD 2857  /* Seite: Discord anmelden / sichern / verbinden */
#define ID_ACC_V_LOGIN 2858    /* Seite: Login-Name */
#define ID_ACC_V_PASS 2859     /* Seite: Passwort (maskiert) */
#define ID_ACC_V_LOGINBTN 2860 /* Seite: anmelden / sichern / speichern */
#define ID_ACC_V_CODE 2861     /* Seite: ein Codefeld (Wiederherstellungs- oder Uebertragungscode, Format entscheidet) */
#define ID_ACC_V_CODEBTN 2862
#define ID_ACC_X_CODE 2863     /* W418: "Mit einem Code" (W502: Knopf, oeffnet das Codeformular in der Karte) */
/* 2864: frueher Aufklapper "Verwalten" (W502: Karte "Kontoeinstellungen", immer sichtbar) */
#define ID_ACC_V_RECSHOW 2865  /* Seite (mit Konto): Code anzeigen */
#define ID_ACC_V_RECCOPY 2866  /* Seite (mit Konto): Code kopieren */
#define ID_ACC_V_DELETE 2867   /* Seite: Konto loeschen (Rueckfrage) */
#define ID_ACC_V_FORGET 2868   /* Seite: auf diesem PC abmelden */
#define ACC_PRIV_Y (WIN_H - BOT_H - 46) /* Datenschutzzeile (zwei Zeilen, ueber der Fussleiste) */
#define ACC_TIMER 418        /* W418: Namenspruefung beim Tippen (entprellt) */
/* W487 LIVE-GAMERTAG: Gamertag-Felder (ausserhalb ID_ACC_FIRST..LAST, dort liegen ID_NAVSUB_*) */
#define ID_ACC_GT 2874       /* Kontoseite, kein Konto: Gamertag beim Erstellen (Vorschlag vom Dienst) */
#define ID_ACC_X_GT 2875     /* Kontoseite, Gamertag-Karte mit Gamertag: "Aendern ..." (W502: Knopf statt Aufklapper im Kopf) */
#define ID_ACC_V_GT 2876     /* Kontoseite, Gamertag-Karte: neuer Gamertag */
#define ID_ACC_V_GTBTN 2877  /* Kontoseite, Gamertag-Karte: setzen/aendern */
#define ACC_GT_TIMER 487     /* W487: Gamertag-Pruefung beim Tippen (entprellt) */
/* W502 ACCOUNT-PAGE: Uebersicht "Was du spielen kannst" (je Zeile ein Knopf zur naechsten Aktion) und Abbrechen der
 * eingebetteten Formulare (Gamertag aendern, Login, Code) */
#define ID_ACC_O_ONLINE 2882   /* Zeile Online: Konto erstellen (kein Konto) bzw. Erneut versuchen (Status unbekannt) */
#define ID_ACC_O_LIVE 2883     /* Zeile Xbox Live & Kampagne: Gamertag waehlen (springt zur Gamertag-Karte) */
#define ID_ACC_O_SEC 2884      /* Zeile Gesichert: Konto sichern (springt zur Karte Sichern) */
#define ID_ACC_V_GTCANCEL 2885
#define ID_ACC_V_LGCANCEL 2886
#define ID_ACC_V_CDCANCEL 2887
#define ACC_W502_ID(id) ((id) >= ID_ACC_O_ONLINE && (id) <= ID_ACC_V_CDCANCEL)
#define ACC_HL_TIMER 502       /* Hervorhebung der Zielkarte nach einem Sprung */
enum { ACC_CARD_NONE, ACC_CARD_OV, ACC_CARD_GT, ACC_CARD_SEC, ACC_CARD_SET, ACC_CARD_NEW, ACC_CARD_HAVE, ACC_CARD_OFF };
enum { ACC_OP_STATUS = 1, ACC_OP_CHECK, ACC_OP_CREATE, ACC_OP_DISCORD_LINK, ACC_OP_DISCORD_LOGIN,
       ACC_OP_LOGIN_SET, ACC_OP_LOGIN, ACC_OP_TRANSFER, ACC_OP_RECOVERY, ACC_OP_DELETE,
       ACC_OP_GT_CHECK, ACC_OP_GT_SET };
typedef struct {
    HWND h;
    int op, gen;
    char a[64];          /* Name / Login / Code / W487: Gamertag */
    char b[300];         /* Passwort (wird geloescht) */
    char c[64];          /* W487: Gamertag beim Erstellen bzw. Vorschlagsbasis (gamertag_check suggest) */
    int fid;             /* W487: Feld der Gamertag-Pruefung (ID_ACC_GT / ID_ACC_V_GT) */
    char dir[1200];
    lacc_srv_t srv;
    lacc_store_t st;     /* Eingang: aktuelles Konto; Ausgang: neues Konto */
    lacc_status_t status;
    lacc_gtcheck_t gtc;  /* W487 */
    lacc_gtset_t gts;    /* W487 */
    int avail, rc;
    char err[64];
} acc_job_t;
/* W418: Zustand der Kontoseite (ein Zustand, ein naechster Schritt) */
enum { ACCS_OFF, ACCS_NONE, ACCS_UNSEC, ACCS_SEC, ACCS_UNK };
/* W502 ACCOUNT-PAGE: eine Rechnung fuer Steuerelemente und Zeichnen (logisch). Mit Konto: Uebersicht, Gamertag,
 * darunter Sichern (links) | Kontoeinstellungen (rechts). Kein Konto: Uebersicht, darunter Erstellen | Schon ein Konto.
 * -1 = Teil nicht da. */
typedef struct {
    int st;
    int ov_y, ov_h;          /* Uebersicht "Was du spielen kannst" */
    int gt_y, gt_h;          /* Gamertag-Karte (mit Konto) */
    int lo_y, lo_h;          /* untere Reihe */
    int lx, lw, rx, rw;      /* linke / rechte Karte der unteren Reihe */
    int r_dc, r_lg, r_rec;   /* Zeilen der Karte Sichern (y) */
} acc_geo_t;
typedef struct {
    const char *label;
    char value[400];
    COLORREF col;
} loc_sumrow_t;
#define OB_Y_LOC (CY0 + 444)
#define OB_H_LOC 52
#define XI_W 30 /* W287: Experimentell-Symbol in der Kartenkopfzeile */
#define XI_H 24 /* W666: vorher nur in launcher_gui_settings.c (jetzt auch Seite Extras) */
#define SNP_FAST_MS (60 * 1000)      /* Fenster sichtbar: Timertakt und Abstand */
#define SNP_SLOW_MS (5 * 60 * 1000)  /* minimiert/verborgen */
#define HDR_SUB_SEP " \xC2\xB7 "
enum { HDR_CHIP_ST, HDR_CHIP_UPD };
typedef struct {
    int n;
    int kind[2], x[2], w[2], shortened;
    char txt[2][96];
    COLORREF col[2], dot[2];
} hdr_lay_t;
#define W220_ISO "D:\\Games\\Steel Battalion (Europe).iso"
#define W220_ISO_US "D:\\Games\\Steel Battalion (USA).iso"
#define W220_ISO_JP "D:\\Games\\Steel Battalion (Japan).iso" /* W231: nicht unterstuetzt */
#define W220_DIR "D:\\Games\\Steel Battalion"
#define GT_OK(name)                    \
    do {                               \
        printf("PASS %s\n", name);     \
        (*pass)++;                     \
    } while (0)
#define GT_FAIL(name, fmt, ...)                          \
    do {                                                 \
        printf("FAIL %s: " fmt "\n", name, __VA_ARGS__); \
        (*fail)++;                                       \
    } while (0)

#if defined(SB_HAVE_LOCTP) && SB_HAVE_LOCTP
#define LOCTP_TIMER 336 /* W336: Haupt-Timer des Testpartners (launcher_loctp_gui.inc) */
#endif

/* ---- moduluebergreifend genutzte Funktionen und Variablen (W462) ---- */
extern const char *const kPageKey[P_N];
extern const wchar_t kPageIcon[P_N];
extern int g_alpha_tools;
extern int g_gfx_tab; /* W626: Teil der Seite Grafik (0 Voreinstellung, 1 Erweitert, 2 Monitorbild; Sitzung) */
void gfx_tab_open(int tab); /* W627 GFX-NAV: Unterpunkt der Leiste unter Graphics waehlen (oeffnet die Seite) */
/* launcher_gui_monq.c: eigene Testbilder (keine Spielbilder) fuer Monitorbild-Stufen (W626) und Preset-Kacheln (W627) */
void monq_preview_paint(canvas_t *c, int w, int h, int level, int sel, int dis);
int monq_preview_diff(int a, int b); /* W626: Selbsttest - mittlere Abweichung zweier Vorschaustufen */
void monq_preview_set_sharp(int sharp); /* W676: Vorschau mit/ohne Fokus-Unschaerfe (Schalter Sharp monitor image) */
void monq_sharp_sync(void);          /* W676: Schalter grau bei Stufen, die schon scharf sind (sb_monq_sharp.h) */
void gclock_fill_combo(HWND c);      /* W683: Auswahl "Grain timing" (Reihenfolge = monitor_grain_clock) fuellen, Auswahl bleibt */
int monq_preview_sharp_diff(int level, int w, int h); /* W676: Selbsttest - Vorschau ohne/mit Schalter */
const char *monq_key(int level);     /* W646: Sprachschluessel der Stufe (gui.monq_0..4) */
int monq_count(void);                /* W646: angebotene Stufen im aktuellen Spiel (SB 5, LoC 4) */
int monq_sel(void);                  /* W683: gewaehlte Stufe (Optionsfelder ID_MONQ_R0.., monitor_quality) */
void monq_set(int level);            /* W683: Stufe waehlen (genau ein Optionsfeld, ungueltig -> Original) */
void monq_pick(int level);           /* W683: Wahl durch Kachel/Optionsfeld: setzen, Grau-Regel, Preset-Erkennung, Status */
/* W627: Kachel des Presets p (LGP_ORIGINAL..LGP_REMASTERED), sel 0 = nein, 1 = gewaehlt, 2 = Basis von Custom;
 * vivid = Vivid-Schalter (wirkt live, nicht bei Original) */
void gfx_preview_paint(canvas_t *c, int w, int h, int p, int sel, int dis, int vivid);
int pv_px_diff(const uint32_t *a, int astride, const uint32_t *b, int bstride, int w, int h); /* mittlere Abw. 0..255 */
extern int g_loctp_mode_cfg;
int gui_page_count(void);
const char *gui_page_key(int p);
int gui_page_from_name(const char *v);
extern const int kVolId[4];
extern const char *const kVolKey[4];
extern int g_vol_raw[4];
extern const char *g_upd_ver;
extern int g_upd_cfg;
extern int g_upd_ask;
extern int g_upd_busy;
extern int g_upd_gen;
extern int g_upd_manual;
extern lupd_res_t g_upd_res;
extern char g_img_msg[600];
extern int g_img_ok;
extern uictl_t g_ui[UI_MAX];
extern int g_ui_n;
extern gui_opts_t g_o;
extern HWND g_hwnd;
extern int g_dpi;
extern int g_dpi_font;
extern llay_t g_lay;
extern int g_page;
extern int g_updating;
extern char g_client_dir[1024];
extern char g_client_disp[1024];
extern int g_has_ldr;
extern char g_note[256];
extern int g_note_kind;
extern char g_status[1024];
extern int g_status_kind;
extern char g_aspect_info[512];
extern char g_sbc_txt[512];
extern char g_pad_txt[160];
extern char g_padlive_txt[512];
extern char g_prof_info[256];
extern char g_profile_line[256];
extern int g_focus_id;
extern unsigned g_prev_h;
extern unsigned g_prev_w;
extern int g_prev_edge;
extern int g_prev_es;
extern int g_prev_ew;
extern int g_bg_on;
extern lr_res_t g_rr[LR_N];
extern int g_diag_open;
extern int g_log_window; /* W639: Log-Fenster (Konsole) beim Spielstart zeigen (launcher_ui.cfg log_window, Standard 0) */
extern int g_sbc_rc;
extern int g_disp_hz;
extern int g_disp_hz_max;
extern int g_mon_alt_hz;
extern unsigned g_mon_h;
extern unsigned g_mon_w;
extern char g_dflt_setup[64];
extern launcher_settings_t g_undo_s;
extern int g_undo_on;
extern int g_setup_force;
extern int g_bb_setup;
extern int g_data_ok;
extern int g_edition;
extern void *g_client_proc;
extern int g_client_ed;
extern char g_data_err[300];
extern HWND g_tip;
extern int g_creator;
extern launcher_settings_t g_gfx;
extern int g_tex_src;
extern int g_game;
const char *page_name_key(int p);
extern unsigned g_orig_mask;
extern int g_orig_ext; /* W666: Bit 0 = Extras-Look/Wireframe aktiv (SB), Bit 1 = Effekte-Gruppe nur durch Extras */
extern int g_rem_pkg;
int cfg_read_key(const char *path, const char *key, char *out,
                        size_t cap);
int is_dir_u8(const char *p);
int rem_pkg_detect(const char *client_dir, char *dir, size_t cap);
extern launcher_settings_t g_s;
extern launcher_settings_t g_cur;
extern HFONT g_f[F_N];
extern int g_has_icons;
extern int g_icon_fluent;
extern wchar_t g_face_body[64];
void ui_settext(HWND h, const char *u8);
void ui_gettext(HWND h, char *out, size_t cap);
void trim_u8(char *s);
uictl_t *ui_find(int id);
uictl_t *ui_by_hwnd(HWND h);
HWND ctl(int id);
int ui_checked(int id);
void ui_set_checked(int id, int on);
int ui_msgbox(HWND owner, const char *text, const char *title,
                     UINT flags);
/* W632 LAUNCHER-DIALOG: eigener Dialog im Launcher-Stil statt MessageBox (launcher_gui_msg.c) */
#define SBDLG_MAXB 4          /* W896: bis zu drei Antworten + "Ask me later" */
#define SBDLG_CHOICE0 0x5100  /* W896: Rueckgabe eigener Knoepfe = SBDLG_CHOICE0 + Index */
typedef struct {
    const char *text, *title;
    const char *lbl[SBDLG_MAXB]; /* Knopftexte (gui.dlg_* bzw. sbdlg_set_choices) */
    int id[SBDLG_MAXB];          /* IDYES/IDNO/IDOK/IDCANCEL bzw. SBDLG_CHOICE0 + i */
    int n, def, focus, hot, down, esc, icon, clipped;
    int w, h;           /* Pixel */
    int tx, ty, tw, th; /* Textflaeche */
    int bx[SBDLG_MAXB], bw[SBDLG_MAXB], by, btn_w_sum;
    int noaccel;  /* W896 R1: keine Buchstaben-Kuerzel (Fragen des Abfragesystems) */
    int guard_ms; /* W896 R1: so lange nach dem Erscheinen Tasten/Klicks ignorieren (0 = nie) */
} sbdlg_t;
#define SBDLG_GUARD_MS 500 /* W896 R1: Sperrzeit der Frage-Dialoge (oeffnen per Takt, nie per Klick) */
/* W896 QUESTIONS: eigene Antwortknoepfe (hoechstens SBDLG_MAXB; der letzte Knopf = Esc) fuer GENAU den naechsten
 * Dialogaufbau: sbdlg_layout uebernimmt sie und loescht sie sofort (R1: kein anderer Dialog erbt sie, auch kein
 * verschachtelter waehrend der Modal-Schleife). def = Index des Standardknopfs. Solche Dialoge sind Fragen: ohne
 * Buchstaben-Kuerzel und mit Sperrzeit SBDLG_GUARD_MS. sbdlg_set_choices(NULL, 0, 0) verwirft sie. */
void sbdlg_set_choices(const char *const *lbl, int n, int def);
int sbdlg_layout(sbdlg_t *d, const char *text, const char *title, UINT flags, int max_h);
int sbdlg_hit(const sbdlg_t *d, int x, int y);
int sbdlg_key(sbdlg_t *d, int vk, int shift);
/* W896 R1: Eingabe jetzt ignorieren? shown/now = GetTickCount beim Zeigen/jetzt, repeat = Auto-Wiederholung einer
 * gehaltenen Taste (lParam Bit 30). 1 = ignorieren (Sperrzeit laeuft bzw. Taste wurde schon vor dem Dialog gehalten). */
int sbdlg_guarded(const sbdlg_t *d, DWORD shown, DWORD now, int repeat);
void sbdlg_paint(canvas_t *c, const sbdlg_t *d, int ox, int oy);
int sbdlg_modal(HWND owner, const char *text, const char *title, UINT flags);
extern int g_dlg_count;
extern UINT g_dlg_last_flags;
extern char g_dlg_last_title[160];
extern canvas_t g_base;
extern canvas_t g_bb;
void cv_free(canvas_t *c);
int cv_make(canvas_t *c, int w, int h);
void cv_fill(canvas_t *c, int x, int y, int w, int h, COLORREF col,
                    int alpha, int rad);
void cv_ring(canvas_t *c, int x, int y, int w, int h, COLORREF col,
                    int alpha, int rad, int t);
void cv_text(canvas_t *c, HFONT f, const char *u8, int x, int y,
                    int w, int h, COLORREF col, UINT fmt);
void cv_textw(canvas_t *c, HFONT f, const wchar_t *wt, int n, int x,
                     int y, int w, int h, COLORREF col, UINT fmt);
int lay_b(void);
int lay_tw(void);
int lay_th(void);
void lay_px(int x, int y, int w, int h, int sw, int sh, RECT *r);
void lay_paint_px(int x, int y, int w, int h, RECT *r);
void L_fill(int x, int y, int w, int h, COLORREF c, int a, int r);
void L_ring(int x, int y, int w, int h, COLORREF c, int a, int r);
void L_text(int font, const char *u8, int x, int y, int w, int h,
                   COLORREF c, UINT fmt);
/* W565 LAUNCH-MENU: eigenes Pfeilmenue im Steelbound-Look statt TrackPopupMenu (launcher_gui_draw.c) */
typedef struct {
    int id;           /* Rueckgabe von lmenu_track; 0 = Trennlinie */
    const char *text; /* UTF-8 */
    const char *sub;  /* optionale Zweitzeile (klein, gedaempft), NULL/"" = keine */
    int gray;         /* ausgegraut: fokussierbar, Auswahl liefert -id */
} lmenu_item_t;
#define LMENU_MAX 8
void lmenu_layout(const lmenu_item_t *it, int n, int *w, int *h, int *ys);
void lmenu_paint(canvas_t *c, const lmenu_item_t *it, int n, int x, int y, int hot, int shadow);
int lmenu_step(const lmenu_item_t *it, int n, int hot, int dir);
int lmenu_hit(const lmenu_item_t *it, int n, int px, int py);
void lmenu_place(const RECT *anchor, int below, int w, int h, RECT *out);
int lmenu_track(const lmenu_item_t *it, int n, HWND anchor, int below);
extern int g_lmenu_shown;   /* echte Menues gezeigt (Selbsttest) */
extern int g_lmenu_refused; /* Selbsttest: Menue waere auf dem Bildschirm gelandet -> nicht gezeigt */
extern RECT g_lmenu_last;   /* Bildschirmlage des zuletzt gezeigten Menues */
extern int g_lmenu_pick;    /* nur Selbsttest/Shot: Testauswahl im SB-Pfeilmenue (launch_menu) */
int sb_menu_items(lmenu_item_t *it);
int loc_menu_items(lmenu_item_t *it);
void fonts_free(void);
void fonts_make(void);
extern uint32_t *g_img;
extern int g_img_h;
extern int g_img_w;
extern uint32_t *g_bgs;
int bg_load(void);
/* W535 AVVT: Tastenkuerzel des Hauptfensters (TranslateAccelerator statt GetKeyState) */
#define ACC_NAV_NEXT 0xEF01 /* Strg+Tab: naechste Seite */
#define ACC_NAV_PREV 0xEF02 /* Strg+Umschalt+Tab: vorige Seite */
HACCEL kbacc_create(void);
int bg_load_file(const wchar_t *path); /* W535: PNG-Datei (NULL = res/launcher_bg.png neben der Exe) */
int bg_default_path(wchar_t *out, size_t cap);
void bg_cover_rect(int sw, int sh, int dw, int dh, WICRect *out);
int bg_scaled(int dw, int dh);
int png_save(const uint32_t *px, int w, int h, const char *path);
void ui_cfg_path(const char *client_dir, char *out, size_t cap);
int ui_cfg_load_key(const char *client_dir, const char *key, int dflt);
void ui_cfg_load_str(const char *client_dir, const char *key, char *out, size_t cap);
extern int g_lay_cfg_id;
extern int g_lay_cfg_size;
int ui_cfg_load_tools(const char *client_dir);
int ui_cfg_load_bg(const char *client_dir);
int ui_cfg_save_bg(const char *client_dir, int bg);
HWND mk(HWND parent, int kind, int id, int page, int x, int y, int w,
               int h, const char *text, DWORD extra);
void ui_px_rect(const uictl_t *u, RECT *r);
void ui_place(uictl_t *u);
/* W687 NAV-GHOST: Flags fuer jedes Verschieben eines Elements - an der neuen Lage neu zeichnen statt den alten Inhalt
 * mitzukopieren (kein WS_CLIPSIBLINGS, Grund der owner-drawn Elemente haengt an der Lage; s. ui_setpos) */
#define UI_MOVE_FLAGS (SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS)
void combo_heights_fix(void); /* W629: alle Auswahllisten des Hauptfensters gleich hoch */
int combo_field_h(HWND c);    /* W629: Hoehe des Auswahlfelds (Selbsttest) */
int disp_preview_y(void);
void lay_gfx_apply(void);
void gfx_preset_layout(void); /* W465: sichtbare Preset-Optionsfelder ohne Luecken */
int ui_visible_on(const uictl_t *u, int page);
void keys_tabstops(void);
void ui_relayout(void);
void base_build(void);
void card(int x, int y, int w, int h, const char *title);
void label(int font, const char *t, int x, int y, int w, int h,
                  COLORREF c);
void label1(int font, const char *t, int x, int y, int w, int h,
                   COLORREF c);
void dot(int x, int y, COLORREF c);
void aspect_box_for(unsigned w, unsigned h, unsigned *bw, unsigned *bh);
extern sumrow_t g_sum[SUM_N];
extern const int kSumPage[SUM_N];
extern char g_vr_hint[256];
extern int g_vr_present;
int paint_reason(int rule, int x, int y, int w, int h);
int first_rule(const int *rules, int n);
int launch_blocked(void);
extern char g_img_path[1024];
extern char g_imgfix_path[1024];
extern int g_imgfix_rc;
extern char g_imgfix_msg[600];
extern int g_imgfix_ed;
int img_check(const char *path, char *msg, size_t cap);
int img_check_cached(const char *path, char *msg, size_t cap); /* W641: unveraenderte Datei nicht erneut lesen */
void imgfix_set(const char *path, int rc, const char *msg);
void play_setup_rows(psrow_t *rw);
void upd_tag_disp(const char *tag, char *out, size_t cap);
void vrres_fill(HWND c);
int vrres_index(int pct);
void extras_default_dir(char *out, size_t cap);
int extras_dir_ok(const char *d);
void extras_dir(char *out, size_t cap);
void adv_data_loc(char *path, size_t cap, const char **mode);
void adv_hdd_path(char *out, size_t cap);
void saves_edition_hint(const char *src_u8, int edition, char *out, size_t cap);
extern int g_app_active; /* W575: WM_ACTIVATEAPP des Hauptfensters (statt GetForegroundWindow) */
int client_running(void);
int client_running_exe(const wchar_t *own); /* W573: nur sb_ldr.exe mit genau diesem Pfad (NULL/"" = jedes) */
int adv_saves_reset_at(const char *hdd_u8, int check_running);
void adv_saves_transfer(int exporting);
void paint_adv_shared(void);
void redraw_all(void);
void redraw_rect(int x, int y, int w, int h);
void set_status_k(const char *msg, int kind);
void set_status_undo(const char *msg, const launcher_settings_t *before);
void set_status(const char *msg);
unsigned xwarn_page_mask(int page);
int xexp_preset(int p);
void xexp_sfx(char *out, size_t cap);
int xexp_title_len(int id, const wchar_t *txt, int n1);
void draw_item(const DRAWITEMSTRUCT *d);
HBRUSH dialog_brush(void); /* Dialoghintergrund C_DIALOG */
LRESULT ctlcolor(HDC dc, HWND child);
void set_num(int id, unsigned v);
unsigned get_num(int id);
void lay_combo_fill(HWND c);
void combo_add(HWND cb, const char *u8);
void cself_fill(HWND cb);
int mon_sim_apply(const char *spec);
void mon_detect_rates(void);
/* W546 (#138) SCREEN-SELECT: Auswahl "Bildschirm" (0 = Hauptbildschirm, 1..n = Monitore, n+1 = gespeicherter,
 * nicht angeschlossener Monitor). scr_fill liest die Monitore neu (bzw. nimmt die Testliste), scr_from_ui
 * uebernimmt die Wahl (Hz-Hinweise folgen), scr_value liefert den cfg-Wert. */
void scr_fill(const char *saved);
void scr_from_ui(void);
const char *scr_value(void);
int scr_test_set(const void *list, int n); /* Selbsttest: Liste vorgeben (n < 0 = echte Monitore) */
extern int g_ip_keep;
int ip_sel_of(int v);
int ip_val(int sel, int dflt);
void ip_fill(HWND c);
void ip_set(int v);
void ip_status(void);
void sync_preset(void);
void cpersp_fill(HWND c);
void cwidth_fill(HWND c);
void edge_ui_set(int mode, int width, int strength);
void edge_from_settings(const launcher_settings_t *s);
void edge_to_settings(launcher_settings_t *s);
void update_aspect_info(void);
void refresh_ctrl_profiles(const char *keep);
void ctrl_profile_from_ui(char *out, size_t cap);
const char *ctrl_prof_disp(const char *id, char *buf, size_t cap); /* W632: lesbarer Profilname (lokalisiert) */
const char *ctrl_prof_id_at(int i);                                  /* W632: interne ID des Auswahl-Eintrags i */
void update_ctrl_overview(void);
int ctrl_profile_pretty(const char *prof, const char *u8text, char *out, size_t cap); /* W629: Belegung als Nutzertext */
int ctrl_profile_load(const char *prof, char *buf, size_t cap,
                             size_t *n_out);
void keyshtml_escape(const char *s, char *out, size_t cap);
void ks_atom(const char *a, char *out, size_t cap, int *src);
int ks_selfcheck(const char *html, int prof, char *why, size_t cap);
int ks_layoutcheck(char *why, size_t cap);
const char *ks_uncovered(void);
void keyshtml_build(const char *memo, const char *profile,
                           const char *prof_text, const char *prof_missing,
                           const char *mouse_lbl, int mouse_sens,
                           const char *pad_txt, const char *pad_live,
                           const char *sbc_txt, char *out, size_t cap);
void keyshtml_open(void);
void zadig_build(char *out, size_t cap);
void zadig_open(void); /* W748: unter Wine -> linux_setup_open */
void update_sbc_status(void);
/* W748 LINUX-SBC: Original-Controller unter Wine/Proton ueber die SBC-Bridge (tools/linux, im Paket linux/) */
extern char g_lx_clip[1200];         /* Selbsttest/Shot: Text, der in die Zwischenablage gegangen waere */
int lx_under_wine(void);             /* Launcher laeuft unter Wine/Proton (wine_get_version) */
const char *sbc_guide_btn_label(void); /* Knopf in der Geraete-Karte: "Setup guide" bzw. unter Wine "Linux setup" */
int lx_bridge_unix_path(char *out, size_t cap); /* 1 = linux/sbc-bridge.py neben dem Launcher, Unix-Pfad in out */
void linux_setup_build(char *out, size_t cap, const char *bridge_unix);
void linux_setup_open(void);
int lx_clip_put(const char *u8);     /* W755: Text in die Zwischenablage (Test/Shot: nur g_lx_clip). 1 = ok */
/* W755 LINUX-SETUP: Einrichtungsassistent (launcher_gui_lxsetup.c) */
enum { LXS_RUNTIME = 0, LXS_FILE, LXS_PYTHON, LXS_LIBUSB, LXS_ACCESS, LXS_DEVICE, LXS_BRIDGE, LXS_N };
enum { LXS_GREY = 0, LXS_OK, LXS_WARN, LXS_BAD }; /* Ampel: nicht pruefbar / gruen / gelb / rot */
typedef struct {
    int st[LXS_N];           /* LXS_GREY.. */
    const char *key[LXS_N];  /* Sprachschluessel des Detailtexts */
    int proton, container;   /* Proton (Steam/umu) / im Steam-Laufzeit-Container (Host unter /run/host) */
    int file;                /* mitgelieferte Bridge: 0 fehlt, 1 geprueft, 2 veraendert */
    wchar_t bridge_win[MAX_PATH + 32];
    char bridge_unix[1100];
    char python[48];         /* Host-Pfad von python3 ("" = keiner) */
    int libusb, rule, pkexec, sysfs;
    int dev_found, dev_access, xpad; /* Controller am USB, Knoten ohne root offen (1/0/-1), an xpad gebunden */
    int br_rc, br_state, running;    /* Bridge-Antwort (SBC_*, SBC_BST_*), laeuft */
    int can_start;           /* reines Wine, Datei geprueft, Python da, keine Bridge */
} lxs_t;
enum { LXW_K_NONE = 0, LXW_K_BTN, LXW_K_ACCENT, LXW_K_HELP, LXW_K_CHECK };
enum { LXW_ACT0 = 100, LXW_HELP0 = 200, LXW_CHECK = 300, LXW_RECHECK, LXW_GUIDE, LXW_CLOSE };
#define LXW_MAXI 24
typedef struct {
    int id, kind, x, y, w, h;
    const char *label;
} lxw_item_t;
typedef struct {
    lxs_t s;
    int w, h, intro_h, clipped, fits;
    int row_y[LXS_N], row_h[LXS_N], det_w[LXS_N];
    const char *lbl[LXS_N];
    int opt_y, opt_on;
    const char *opt_lbl;
    int msg_y, msg_h, msg_kind, foot_y;
    char msg[400];
    lxw_item_t it[LXW_MAXI];
    int n, focus, hot, down, refresh;
} lxw_t;
extern const char *g_lxs_expect_sha;
extern long g_lxs_expect_size;
extern char g_lxs_last_exec[2400];
extern int g_lxs_exec_count;
extern char g_lxs_last_url[300];
extern int g_lx_autostart;          /* launcher_ui.cfg lx_bridge_start (Standard 0) */
extern char g_lxs_dlg_text[1600];
int lxs_map(const char *unix_path, wchar_t *out, size_t cap);
int lxs_file_check(const wchar_t *path, const char *want_hex, long want_size);
void lxs_probe(lxs_t *r);
void lxs_summary(const lxs_t *r, char *out, size_t cap);
const char *lxs_help_anchor(int row);
int lxs_win_quote(const char *in, char *out, size_t cap);
int lxs_build_cmd(const char *prog, const char *const *argv, int argc, char *win, size_t wcap, char *sh, size_t scap);
int lxs_start_bridge(void);
void lxs_autostart(void);
int lxw_layout(lxw_t *d, int max_h);
int lxw_find(const lxw_t *d, int id);
int lxw_hit(const lxw_t *d, int x, int y);
int lxw_key(lxw_t *d, int vk, int shift);
void lxw_detail(const lxs_t *r, int row, char *out, size_t cap);
void lxw_paint(canvas_t *c, const lxw_t *d, int ox, int oy);
int lxw_activate(lxw_t *d, HWND owner, int id);
void lxw_open(void);
void update_vr_button(void);
void joy_card_scan(void);
int update_pad_status(void);
void refresh_profiles(void);
void profile_name_from_ui(char *out, size_t cap);
void gfx_name(int p, const launcher_settings_t *s, char *out, size_t cap);
void gfx_state_name(const launcher_settings_t *s, char *out, size_t cap);
void ui_settext_if(HWND h, const char *u8);
extern const int kMonFx[4][2];
extern int g_monfx_glitch;
extern int g_monfx_grain;
void gfx_sync_ui(void);
int mglow_free(void); /* W588: "Menu glow" bedienbar (LoC und Preset mit Cockpit-Leuchten) */
void ui_from_settings(const launcher_settings_t *s);
void ui_to_settings(launcher_settings_t *s);
void update_summary(void);
int path_eq(const char *a, const char *b);
void xbe_derived(const launcher_settings_t *s, char *out, size_t cap);
#if !SB_EDITION_COMMUNITY
int creator_path(char *out, size_t cap);
#endif
int rem_avail(void);
int play_setup_shown(void);
int ui_refresh_visibility(void);
int ui_apply_visibility(int p); /* W641: Sichtbarkeit fuer Seite p, nur Aenderungen, gesammelt */
/* W641: Auswahlliste nur bei geaenderten Eintraegen neu fuellen (launcher_gui_settings.c) */
#define CFILL_MAX 24
typedef struct {
    HWND c;
    int n;
    char t[CFILL_MAX][200];
} cfill_t;
void cfill_begin(cfill_t *nw, HWND c);
void cfill_add(cfill_t *nw, const char *t);
int cfill_apply(cfill_t *last, const cfill_t *nw); /* 1 = Liste schon richtig (Auswahl per cfill_sel), 0 = neu gefuellt */
void cfill_sel(HWND c, int sel);
void combo_sel(HWND c, int i); /* W641: CB_SETCURSEL nur bei Aenderung */
void ui_batch_begin(void); /* W641: Neuzeichnen sammeln (verschachtelbar) */
void ui_batch_end(void);   /* W641: am Ende einmal zusammensetzen/zeichnen */
void ui_batch_paint(void); /* W641: vor jedem Zeichnen waehrend des Sammelns */
int ui_batch_busy(void);   /* W792: Sammeln laeuft (Seitenbild evtl. veraltet) */
const char *loc_lock_key(int id) /* NULL = nicht gesperrt */;
void tip_text(int id, char *out, size_t cap);
void tips_place(void);
void tips_build(void);
void tips_dispinfo(NMTTDISPINFOW *di);
void ui_apply_rules(void);
int ui_confirm(const char *text, const char *title);
int ui_choice3(const char *text, const char *title, const char *first, const char *second); /* W894: IDYES/IDNO/IDCANCEL */
void user_cfg_path(char *out, size_t cap);
void game_cfg_path(int game, char *out, size_t cap);
extern launcher_settings_t g_disk_base;
extern int g_disk_base_ok;
void disk_base_sync(const launcher_settings_t *s);
int disk_merge(launcher_settings_t *s);
int save_user_merged(const char *upath);
int disk_refresh(void);
int do_save(int complain);
extern char g_start_args[1600];
void game_info_ui(const launcher_settings_t *s, lcfg_gameinfo_t *gi);
int client_exit_report(unsigned long code, int edition, int show_box);
extern int g_vx_pending;
void client_exit_poll(void);
int do_start_ex(int dry, int vr, const char *extra);
int do_start(int dry, int vr);
void browse_xbe(void);
void check_image_ex(int status);
void check_image(void);
void image_chosen(const wchar_t *file);
void browse_image(void);
void xbe_cue_update(void);
void setup_auto_sync(int from_list);
int media_drop_bad_image(void);
void browse_media(void);
extern lctrl_bind_t g_bind;
extern lctrl_bind_t g_bind_base;
extern int g_bind_lb_prev;
extern void (*g_bind_testfn)(HWND hd);
extern int g_bind_sel;
extern int g_cap_mode;
extern lctrl_pad_t g_cap_prev;
extern lctrl_pad_learner_t g_cap_plrn;
HWND bctl(HWND hd, int id);
const char *bind_wheel_src(UINT msg, WPARAM wp);
void bind_src_disp(const char *alt, char *out, size_t cap);
void list_add(HWND lb, const char *u8, LPARAM data, int with_data);
void bind_end_capture(HWND hd, const char *prompt);
void bind_cap_joy_init(void);
void bind_start_capture(HWND hd, int mode);
void bind_cap_key(HWND hd, int vk, LPARAM lp);
int bind_cap_keyup(HWND hd, int vk);
void bind_cap_mouse(HWND hd, UINT msg, WPARAM wp);
void bind_cap_pad_state(HWND hd, const lctrl_pad_t *curp);
void bind_cap_joy(HWND hd);
int bind_save(HWND hd);
void offscreen_pos(int *x, int *y);
void firstrun_work_area(int *ww, int *wh); /* W217/W745: Arbeitsflaeche (96 dpi) fuer den Erststart, --sim-work */
int is_offscreen(HWND h);
void bind_dialog_modal(const char *base_name, const char *base_path);
/* W546 (#124) GEAR-ZONES: Ganghebel aus Achsen-Zonen (launcher_gui_gearz.c); 0 = abgebrochen, 1 = uebernommen,
 * 2 = entfernt. */
int gearz_dialog_modal(HWND owner, lctrl_bind_t *b);
/* W554 INSIGNIA-EDITOR: Dialog Abzeichen (launcher_gui_insig.c); W573: Knopf "Open..." der Werkzeug-Karte auf LoC > Tools */
#define ID_LOC_INSIG 3554
/* W564 OVERLAY-SKIN / W573: Liste "Overlay style" auf der Seite Interface (beide Spiele, eine Liste), Wert overlay_skin je
 * Spiel (user.cfg bzw. user_loc.cfg, wie das ESC-Menue) */
#define ID_OVLSKIN 3555
/* W564b / W573: Farbschema (Default, PRF, HSD, RB, JAR, Auto) unter dem Overlay-Stil, Wert overlay_scheme je Spiel */
#define ID_OVLSCHEME 3557
/* W573 LAUNCHER-TIDY: Packs-Seite bei Texturen = Original: Hinweisband mit Knopf "Use texture packs" */
#define ID_PK_USEHD 3559
/* W588 LOC-MENU-GLOW-UI: Grafik > Effekte "Menu glow" (loc_menu_glow, nur LoC; frei nur mit Cockpit-Leuchten im Preset) */
#define ID_GFX_MGLOW 3566
/* W592 EDGE-AA: Grafik > Effekte, Abschnitt Kantenglaettung: MSAA (aa_msaa) und interne Aufloesung (aa_ss) neben/unter dem Modus (ID_AAMODE) */
#define ID_AAMSAA 3567
#define ID_AASS 3568
#define ID_GFX_VIEW 3569 /* W595 VIEW-DIST: Grafik, eigene Karte "Sichtweite (Experimental)" links unter Texturen */
#define PK_BAND_H 36  /* Hoehe des Hinweisbands */
#define PK_BAND_S 44  /* Versatz der Karten darunter (Band + Abstand) */
/* W629: Karte Texturdetail 10 hoeher und 10 hoeher (286..496), Kategorie-Listen in Einheitshoehe 30, Abstand 42 */
#define PK_LIST_CARD_H 274 /* Karte "Installierte Packs" (vorher 284) */
#define PK_TD_Y (CY0 + 286)
#define PK_TD_H 210
#define PK_CAT_LBL_Y(i) (PK_TD_Y + 74 + ((i) / 3) * 42)
#define PK_CAT_Y(i) (PK_CAT_LBL_Y(i) + 14)
int packs_inactive(void);       /* 1 = Grafik > Texturen = Original (Packs verwaltbar, aber ohne Wirkung) */
/* W650 PACK-MGR: Packs-Seite mit Unterpunkten in der Leiste (wie Graphics/Display): 0 Installed (bisherige Seite),
 * 1 Community (GameBanana, launcher_gui_gbanana.c). Netz nur im Reiter Community bzw. auf Knopfdruck.
 * W894 MODS (Nutzer 14.12.): eigener Hauptpunkt "Mods" mit den Unterpunkten 0 Browse (GameBanana, bisher Packs >
 * Community, alle Arten) und 1 Library (alles Heruntergeladene/Importierte, launcher_gui_modlib.c). Packs hat keine
 * Unterpunkte mehr, sondern einen Knopf "Mod manager..."; Anwenden bleibt in Packs / Controls / VT configuration. */
#define ID_NAVSUB_MOD0 3696
#define MOD_NTAB 2
#define ID_PK_MODMGR 3716  /* W894: Packs > "Mod manager..." (Mods > Browse, Art Texture packs) */
#define ID_LOC_WPLIB 3717  /* W894: LoC > Tools > VT configuration > "Apply from library..." */
#define ID_ML_FIRST 3719   /* W894: Mods > Library (W895: ab 3719) */
/* 3719 frei: frueher ID_ML_HIDDEN (W895 Show hidden), W930 entfernt - Mitgeliefertes ist nie ausgeblendet */
#define ID_ML_SORT 3720    /* N2: Sortierung (Recently added / Name / Kind / In use first / Updates first); vorher Art */
#define ID_ML_LIST 3721
#define ID_ML_USE 3722     /* Use... (springt in den Fachbereich und waehlt den Eintrag) */
#define ID_ML_UPDCHK 3723  /* Check for updates (alle Eintraege mit GameBanana-Quelle) */
#define ID_ML_VIEW 3724    /* View on GameBanana */
#define ID_ML_REMOVE 3725  /* Remove (Rueckfrage je Art) */
#define ID_ML_UPDATE 3726  /* Download update (nur wenn die Pruefung eine neuere Datei fand) */
#define ID_ML_SEARCH 3727  /* N2: Suche (lokal, Name/Autor, beim Tippen) */
#define ID_ML_CLEAR 3728   /* N2: "x" leert die Suche */
#define ID_ML_SEG0 3729    /* N2: Segment-Leiste Art 3729..3732 (All / Textures / Controls / VT configs) */
#define ID_ML_LAST 3732
/* W894 Nachtrag 2: ruhige Werkzeugleiste fuer Browse und Library (gleiche Raster): Titelzeile mit "Sort" + Auswahl (+
 * Refresh-Symbol in Browse), Suchfeld volle Breite (Lupe, Platzhalter, "x"), Segment-Leiste der Arten, darunter die
 * Liste; Laden/leer/Fehler/offline als eine Zeile an der Stelle der Liste. Lagen relativ zur Kartenoberkante. */
#define MODS_SEG_N 6 /* W897 2c: + Color patterns (nur LoC); W928: + Insignia (nur LoC) */
#define ID_GB_SEG4 3737 /* W897 2c: 5. Segment Browse (Color patterns) - die ersten vier liegen ab ID_GB_SEG0 */
#define ID_ML_SEG4 3738 /* W897 2c: 5. Segment Library */
#define ID_GB_SEG5 3739 /* W928: 6. Segment Browse (Insignia) */
#define ID_ML_SEG5 3752 /* W928: 6. Segment Library */
#define MODS_SEG_ID(first, i) ((i) < 4 ? (first) + (i) : (i) == 4 ? ((first) == ID_GB_SEG0 ? ID_GB_SEG4 : ID_ML_SEG4) \
                                                    : ((first) == ID_GB_SEG0 ? ID_GB_SEG5 : ID_ML_SEG5))
#define MODS_SEG_VIS (g_game == LGAME_LOC ? MODS_SEG_N : MODS_SEG_N - 3) /* SB: ohne VT configs, Color patterns, Insignia */
#define ML_IS(id) (((id) >= ID_ML_FIRST && (id) <= ID_ML_LAST) || (id) == ID_ML_SEG4 || (id) == ID_ML_SEG5)
#define MODS_BAR_H 30
#define MODS_SEARCH_Y 46
#define MODS_SEG_Y 84
#define MODS_LIST_Y 122
#define MODS_SORT_W 132
void mods_seg_layout(int first_id, int n_vis);       /* Segmente gleich breit ueber die Kartenbreite */
void mods_layout_game(void);                         /* beide Segment-Leisten fuer das aktuelle Spiel */
int mods_seg_id(int id);                             /* Index 0..3 eines Segments (Browse/Library), -1 = keins */
int mods_search_id(int id);                          /* 1 = Suchfeld mit Lupe/"x" (Einzug im Feld) */
void mods_paint_seg(canvas_t *c, const uictl_t *u, int w, int h, const wchar_t *txt, int n);
/* Listenzeile Browse/Library: Bildfeld (Bild oder ruhiger Platzhalter mit Symbol), Titel, Unterzeile, Art-Chip,
 * Zaehler (Likes/Aufrufe, 0 = keine), Status rechtsbuendig in eigener Farbe */
typedef struct {
    const char *title, *sub, *status;
    int kind;            /* LGB_KIND_* fuer den Chip, -1 = kein Chip */
    int likes, views;
    COLORREF status_col;
    int gray;            /* nicht installierbar: abgeblendet */
    wchar_t glyph;       /* Platzhalter-Symbol (0 = keins) */
} mods_row_t;
void mods_paint_row(canvas_t *c, int w, int h, int sel, const mods_row_t *r, void (*thumb)(canvas_t *, int, int, int, int, void *),
                    void *tctx);
void mods_paint_msg(int x, int y, int w, int h, const char *head, const char *text, COLORREF col); /* Zeile statt Liste */
void mods_search_enter(int id);                      /* Enter im Suchfeld (Hauptschleife) */
extern const char *const g_mods_seg_key[MODS_SEG_N]; /* Texte der Segmente (All / Textures / Controls / VT configs) */
enum { GBC_MSG_NONE = 0, GBC_MSG_LOADING, GBC_MSG_NOPAGE, GBC_MSG_ERROR, GBC_MSG_NOCAT, GBC_MSG_EMPTY };
int gbc_msg_state(void);                             /* Browse: was statt der Liste steht (GBC_MSG_*) */
void gbc_search_submit(void);                        /* Browse: Suche aus dem Feld uebernehmen (Enter) */
int mlib_msg_state(void);                            /* Library: 0 Liste, 1 leer, 2 nichts dieser Art, 3 keine Treffer */
#define ML_KIND_ALL (-1)
int mlib_visible(int id, int page);     /* -1 = keine Vorgabe */
void mlib_build(HWND w);
void mlib_lang(void);
void mlib_page_shown(void);
int mlib_command(int id, int code);     /* 1 = behandelt */
void paint_mlib(void);
void mlib_draw_row(const DRAWITEMSTRUCT *d);
void mlib_paint_packs_bar(void);        /* Seite Packs: Leiste mit "Mod manager..." unter den Karten */
void mlib_refresh(void);                /* Liste neu aufbauen (nach Download/Import/Entfernen) */
void mods_open(int tab, int kind);      /* Mods > Browse (tab 0, Art kind) bzw. Library (tab 1, Filter kind) */
int mlib_root(char *out, size_t cap);   /* <Packs-Ordner>/mods; 0 = ok, 1 = Pfad passt nicht (dann nichts tun) */
/* einmalige Uebernahme je Art (Profile user_* in beiden Spielen, eigene aktive VT-Konfiguration nur in LoC), beim
 * ersten Oeffnen der Library bzw. ersten Schreiben in die Library; Marke erst nach Erfolg. 0 = alles erledigt */
int mlib_migrate(void);
int mlib_prepare(void); /* vor jedem Schreiben in die Library (Import/Download: VOR dem Anlegen/Anwenden): Uebernahme */
int mlib_profile_named(const char *profile); /* 1 = ein Library-Eintrag nennt dieses Profil (Name nicht neu vergeben) */
/* Library-Eintraege anlegen (Import/Download). src_file = gepruefte Datei; gb = Herkunft (NULL = lokal). */
int mlib_add_controls(const char *src_file, const char *profile, const char *name, const char *author,
                      const char *version, const lgb_origin_t *gb, int loc, char *id, size_t cap);
int mlib_add_vtconfig(const char *src_file, const char *name, const char *author, const lgb_origin_t *gb, char *id,
                      size_t cap);
void mlib_vt_applied(const char *id);
int mlib_add_insig(const char *src_file, const char *name, const char *author, const lgb_origin_t *gb, char *id,
                   size_t cap); /* W928: Insignien-Pack (Zip, vorher mit ipk_read geprueft) in die Library */
int mlib_insig_apply(const char *id); /* W928: Library "Apply..." - Hangar > Insignia mit Import-Dialog (0 = offen) */
int mlib_add_colors(const char *src_file, const char *name, const char *author, const lgb_origin_t *gb, char *id,
                    size_t cap); /* W897 2c: Farben aus einem Download in die Library */   /* Status "in use": zuletzt angewendetes VT-Paket ("" = keins) */
int mlib_vt_from_library(void);         /* "Apply from library...": Liste -> Auswahl-Dialog. 0 = angewendet */
int mlib_has_gb(int kind, int mod_id);  /* 1 = Steuerung/VT-Paket dieses GameBanana-Mods in der Library */
int mlib_bundled_mod(int kind, int mod_id); /* W895: mitgelieferter Mod mit dieser GameBanana-ID */
int mlib_bundled_vt(char *path, size_t cap, char *id, size_t icap, char *ver, size_t vcap); /* W895: Community-Standard */
void mlib_bundled_reset(void);            /* W895 Selbsttest: bundled_mods.json neu lesen und abgleichen */
int mlib_gb_profile(int mod_id, int file_id, char *prof, size_t cap); /* 1 = Datei schon geladen + Profil vorhanden */
int mlib_gb_origins(lgb_origin_t *out, int cap); /* Library-Eintraege mit GameBanana-Quelle (je Mod die neueste) */
void mlib_use_controls(const char *profile, int changed); /* Controls oeffnen, Profil waehlen (changed: Hinweis) */
int ctrl_add_profile(const char *path, char *prof, size_t pcap, char *msg, size_t mcap); /* .sbcontrols -> Profil */
int wpx_import_lib(const wchar_t *path, const char *lib_id); /* Auswahl-Dialog fuer einen Library-Eintrag */
int wpx_comm_newer(char *ver, size_t cap); /* W895: neuere mitgelieferte Community-Version als die aktive Fassung */
void wpx_comm_pin(void);                   /* W895: einmalige Uebernahme der bisherigen Community-Tabelle (Marke) */
void wpx_comm_pin_reset(void);             /* W895 Selbsttest */
void gbc_upd_check(void);               /* Library > Check for updates */
int gbc_upd_state(char *note, size_t cap); /* 1 = Pruefung laeuft */
int gbc_lib_update(int kind, int mod_id, const char *name, const char *author); /* 1 = Download gestartet */
int gbc_busy_mod(long long *done, long long *total, int *phase); /* laufender Download: Mod-ID */
int gbc_kind(void);
void gbc_open_url(const char *url);     /* Seite auf GameBanana im Browser (Allowlist; Tests/Shots: nur Ausgabe) */
#define ID_GB_FIRST 3700
#define ID_GB_REFRESH 3700
#define ID_GB_SEARCH 3701
#define ID_GB_CLEAR 3702  /* N2: "x" im Suchfeld (vorher Knopf "Search"; Enter sucht) */
#define ID_GB_SORT 3703
#define ID_GB_LIST 3704
#define ID_GB_PREV 3705
#define ID_GB_NEXT 3706
/* 3707 frei (bis W894 "Check for updates" in Browse; jetzt ID_ML_UPDCHK in der Library, alle Arten) */
#define ID_GB_FILE 3708
#define ID_GB_INSTALL 3709
#define ID_GB_CANCEL 3710
#define ID_GB_VIEW 3711
#define ID_GB_REPORT 3712
#define ID_GB_HOWTO 3713
/* 3714 frei (bis N2 Art-Auswahl; jetzt Segment-Leiste ID_GB_SEG0) */
#define ID_GB_LAST 3713
#define ID_GB_SEG0 3733 /* N2: Segment-Leiste Art 3733..3736 (All / Textures / Controls / VT configs) */
#define GB_IS(id) (((id) >= ID_GB_FIRST && (id) <= ID_GB_LAST) || ((id) >= ID_GB_SEG0 && (id) < ID_GB_SEG0 + 4) || (id) == ID_GB_SEG4 || \
                   (id) == ID_GB_SEG5)
/* GB_KIND_W entfiel mit N2 (Art-Auswahl -> Segment-Leiste) */
#define WM_APP_GB (WM_APP + 51)  /* Ergebnis eines GameBanana-Auftrags (l = Auftrag, w = 1: Fortschritt) */
#define GB_ROW_H 52              /* Listenzeile Community (Vorschaubild + drei Textzeilen) */
#define GB_THUMB_W 64
#define GB_LIST_H (5 * GB_ROW_H + 12) /* N2: unter Werkzeugleiste + Segmenten (MODS_LIST_Y), bis GB_FOOT_Y - 12 */
#define GB_CARD_H 460            /* Karten unter dem Band (bis zur Fussleiste) */
#define GB_FOOT_Y 404            /* Seitenknoepfe unter der Liste (relativ zur Kartenoberkante) */
#define GB_FILE_Y 246            /* Dateiauswahl im Detail */
#define GB_LINK_Y 394            /* Ansehen, darunter Melden (volle Breite) */
extern int g_mod_tab;                    /* W894: 0 Browse, 1 Library */
void mod_tab_open(int tab);
int mod_tab_of(int id);                  /* W894: 0 = Element von Browse, 1 = Library, -1 = keins */
int gbc_visible(const uictl_t *u, int page); /* -1 = keine Vorgabe */
void gbc_build(HWND w);
void gbc_page_shown(void);
int gbc_command(int id, int code);      /* 1 = behandelt */
void gbc_msg(WPARAM wp, LPARAM lp);     /* WM_APP_GB */
/* W892 Nachtrag 3: Austausch-Dialoge (Import/Export/Auswahl/Pack) nicht verschachteln; Downloads warten solange */
extern int g_share_busy;
int share_dialog_open(void);            /* 1 = Austausch-Dialog oder modale Rueckfrage offen */
void share_enter(void);
void share_leave(void);                 /* bei 0: zurueckgestellten Download anbieten */
void gbc_share_kick(void);              /* WM_ENABLE des Hauptfensters */
int gbc_share_pending(void);
void paint_gbc(void);
void gbc_draw_row(const DRAWITEMSTRUCT *d);
void gbc_lang(void);
int gbc_update_for_mod(int mod_id);     /* 1 = Update bekannt (nur nach Pruefung im Reiter Community) */
void gbhelp_open(void);                 /* Hilfe: Packs auf GameBanana teilen / Community-Seite anlegen */
uint32_t *img_decode_mem(const void *p, size_t n, int *w, int *h, int maxdim); /* WIC, 32bpp BGR, free() */
/* Packs-Seite (launcher_gui_content.c) fuer den Pack-Manager */
const sb_pack_scan_t *packs_scan_at(int i);
const char *packs_file_at(int i);
void packs_dir_u8(char *out, size_t cap);
void packs_full_path(int i, char *out, size_t cap);
int packs_is_local_file(int i);         /* 1 = Datei im Packs-Ordner (nicht verknuepfter Ordner) */
int packs_put_file(const char *name, int replace_idx); /* eintragen bzw. ersetzen (Position/Aktiv bleiben) */
int packs_gb_mod(int i);                /* GameBanana-Mod-ID aus der Herkunftsdatei, 0 = keine */
int packs_gb_origin(int i, lgb_origin_t *o); /* 1 = Herkunftsdatei vorhanden */
int packs_effect_ctl(int id);   /* Bedienung, die nur mit aktiven Packs wirkt (Texturdetail, Grenzen) */
void packs_layout(void);        /* Lage der Packs-Elemente zum Band (in show_page/ui_apply_rules) */
/* W573: Seiten Interface (Vorschau) und Tools (Werkzeug-Karten), launcher_gui_iface.c */
void paint_iface(void);
void paint_tools(void);
#define IF_CARD_H 226 /* Karte "Overlays" (oben, volle Breite); W787: + Zeile "Notifications" (vorher 156); W789: + Zeile "Controller light overlay" (vorher 192) */
#define IF_NOTIFY_Y (CY0 + 150) /* W787: Zeile Benachrichtigungen (Auswahl links bei CX0 + 140, Hinweis rechts) */
#define IF_CTRLLIGHT_Y (CY0 + 188) /* W789: Zeile Controller-Lampen-Anzeige (Schalter links ab CX0 + 18, Hinweis rechts) */
/* W648: Karte "Launcher" (unten, volle Breite, Schalter "Start sound" in der Kopfzeile); die Vorschau-Karte endet davor */
#define IF_LCARD_H 56
#define IF_LCARD_Y (CY0 + 496 - IF_LCARD_H)
#define IF_PV_H 124 /* Vorschaubild (vorher 244, W787: 176 -> 140 fuer die Zeile Benachrichtigungen, W789: 140 -> 124 fuer die Zeile Controller-Lampen; Hinweiszeile darunter wie bisher) */
#define TL_CARD_H 112 /* Hoehe einer Werkzeug-Karte */
#define WPL_CARD_EXTRA 0 /* W897: Karte "Hangar" (WPL_CARD) normal hoch (W892: 44 fuer die Knoepfe der VT-Karte) */
#define TL_CARD_Y(k) (CY0 + (k) * (TL_CARD_H + 12) + ((k) > WPL_CARD ? WPL_CARD_EXTRA : 0))
/* W666 SB-EXTRAS: Seite "Extras" (nur SB, launcher_gui_iface.c). W681 EXTRAS-PAGE: eine Karte "Look (Experimental)" -
 * vier Bildkacheln (eigene Testszene, keine Spielbilder) mit Optionsfeld darunter wie die Grafik-Presets (Kachel oder
 * Optionsfeld waehlt den Look), darunter eine Leiste mit den Schaltern Wireframe und PS2-Flimmern. Schluessel [render]
 * fx_wireframe/fx_vaporwave/fx_retro/fx_retro_flicker (gleiche Datei wie ESC > Extras). */
/* 3740: seit W897 ID_LOC_HANGAR (bis W681 Auswahl "Look") */
#define ID_EXT_WIRE 3741   /* Schalter Wireframe ([render] fx_wireframe) */
#define ID_EXT_FLICK 3742  /* Schalter PS2: Halbbild-Flimmern ([render] fx_retro_flicker, nur bei PS2 frei) */
#define ID_XEXP_EXTRAS 3743 /* Experimentell-Symbol in der Kopfzeile der Karte */
#define ID_EXT_PV0 3744    /* Vorschaubilder 3744..3747 (Index = LCFG_LOOK_*), Klick waehlt den Look */
#define ID_EXT_R0 3748     /* W681: Optionsfelder unter den Kacheln 3748..3751 (Index = LCFG_LOOK_*) */
#define ID_EXT_FIRST ID_EXT_WIRE
#define ID_EXT_LAST (ID_EXT_R0 + EXT_PV_N - 1)
#define EXT_PV_N 4         /* LCFG_LOOK_N */
#define EXT_PV_W ((CW - 36 - (EXT_PV_N - 1) * 16) / EXT_PV_N) /* 153 */
#define EXT_PV_H (EXT_PV_W * 3 / 4) /* 4:3 wie das Spielbild */
#define EXT_PV_X(i) (CX0 + 18 + (i) * (EXT_PV_W + 16))
#define EXT_PS2_COLS 64    /* Vorschau: Rasterspalten PS2 (Zellen, Nearest) */
#define EXT_GB_COLS 40     /* Vorschau: Rasterspalten Game Boy */
#define EXT_PV_Y (CY0 + 62)        /* Kacheln unter Titel + Hinweis "Testszene" (wie GPV_Y) */
#define EXT_R_Y (EXT_PV_Y + EXT_PV_H + 6) /* Optionsfelder (Titel + kurze Hilfe, wie GP_Y0) */
#define EXT_R_H 62
#define EXT_GRID_W (EXT_PV_N * EXT_PV_W + (EXT_PV_N - 1) * 16) /* Breite des Kachelrasters */
#define EXT_BAR_Y (EXT_R_Y + EXT_R_H + 6) /* Leiste mit den beiden Schaltern (wie die Vivid-Leiste) */
#define EXT_BAR_H 40
#define EXT_HINT_Y (EXT_BAR_Y + EXT_BAR_H + 10) /* eine Zeile Hinweis (Missionen, Esc > Extras, VR) */
#define EXT_CARD_H (EXT_HINT_Y + 18 + 14 - CY0) /* Karte Look */
void paint_extras(void);
void extras_build_controls(HWND w);
int extras_command(int id, int code);
void extras_relabel(void);
int extras_visible(const uictl_t *u, int page); /* -1 = keine Regel */
void extras_from_settings(const launcher_settings_t *s);
void extras_to_settings(launcher_settings_t *s);
void extras_sync_enable(void);  /* Flimmern nur bei PS2 frei */
const char *ext_look_key(int look); /* Sprachschluessel des Looks (Optionsfeld, Tooltip) */
int ext_look_sel(void);     /* W681: gewaehlter Look (Optionsfelder ID_EXT_R0.., LCFG_LOOK_*) */
void ext_look_set(int look); /* W681: Look waehlen (genau ein Optionsfeld) */
const uint32_t *pv_motif_px(int w, int h); /* W681: Testszene mit HUD-Linien fuer die Extras-Kacheln (monq.c) */
int extras_on(const launcher_settings_t *s); /* 1 = ein Extras-Look/Wireframe aktiv (nur SB) */
void ext_preview_paint(canvas_t *c, int w, int h, int look, int sel);
const uint32_t *ext_preview_px(int look, int w, int h); /* Selbsttest: berechnetes Vorschaubild (0x00RRGGBB) */
__declspec(noinline) void w666_gui_selftest(int *pass, int *fail); /* W666 SB-EXTRAS (Fall 74x) */
__declspec(noinline) void w929_gui_selftest(int *pass, int *fail); /* W929 LAUNCHER-PHOTOS-PAGE (Fall 74br) */
int gui_dpi_mon(void); /* W929: Monitor-DPI ohne Layout-Skalierung */
/* W601 BOOMBOX-OWN (#159): Seite "Music" (eigene Musik auf der BOOM BOX, beide Spiele), launcher_gui_music.c */
#define ID_MUS_ON 3601      /* Schalter "Own music on the BOOM BOX (Experimental)" ([audio] boombox_own, je Spiel) */
#define ID_MUS_RADIO 3602   /* Schalter "VT radio sound" ([audio] boombox_radio, je Spiel) */
#define ID_MUS_STLIST 3603  /* Liste Soundtracks */
#define ID_MUS_NAME 3604    /* Name des gewaehlten Soundtracks */
#define ID_MUS_STNEW 3605
#define ID_MUS_STREN 3606
#define ID_MUS_STDEL 3607
#define ID_MUS_STUP 3608
#define ID_MUS_STDN 3609
#define ID_MUS_TAPE 3610    /* SB: Soundtrack fuer die 8 Kassetten */
#define ID_MUS_TRLIST 3611  /* Liste Lieder */
#define ID_MUS_ADDF 3612
#define ID_MUS_ADDD 3613
#define ID_MUS_TRDEL 3614
#define ID_MUS_TRUP 3615
#define ID_MUS_TRDN 3616
#define ID_MUS_RENOK 3630   /* W629: Umbenennen bestaetigen (Save) - Namensfeld nur beim Umbenennen sichtbar */
#define ID_MUS_RENCANCEL 3631 /* W629: Umbenennen abbrechen */
#define ID_GFX_VIVID 3617  /* W626 GFX-SIMPLE: Schalter Vivid (Seite Grafik, Reiter Voreinstellung) */
#define ID_NAVSUB_GFX0 3618 /* W627 GFX-NAV: Unterpunkte von Graphics in der Leiste 3618 Preset, 3619 Advanced, 3620 Monitor
                             * image (vorher Reiterleiste W626; nur solange die Seite Grafik offen ist, beide Spiele) */
#define GFX_NTAB 3
/* W632 LAUNCHER-POLISH: Unterpunkte von Display in der Leiste (3632 Display, 3633 Advanced; beide Spiele, nur solange
 * die Seite Anzeige offen ist). Advanced = Karte "Display fine-tuning" (VSync, Menue-Bildgrenze, Bildtakt), vorher auf
 * der Seite Erweitert. */
#define ID_NAVSUB_DISP0 3632
#define DISP_NTAB 2
extern int g_disp_tab;          /* 0 Display, 1 Advanced */
void disp_tab_open(int tab);    /* Unterpunkt waehlen (wie gfx_tab_open) */
int disp_tab_of(int id);        /* Teil der Seite Anzeige je Element (0/1, -1 = kein Element der Seite) */
void lay_disp_apply(void);
const char *disp_layout_check(void); /* W632: Selbsttest Lage Karte Breitbild (NULL = ok) */      /* W632: Lage der Karte Breitbild je Spiel (LoC: Zeile Bildformat oben) */
#define DISP_WIDE_H (g_game == LGAME_LOC ? 496 : 488) /* W632: Karte Breitbild (LoC 8 hoeher, bis zur Kartenunterkante links) */
#define DISP_LOC_DY 32         /* W632: LoC - so weit ruecken die Breitbild-Zeilen unter die Zeile Bildformat */
#define DISP_FT_LBL_W 180       /* W632: Display > Advanced, Beschriftungsspalte */
#define DISP_FT_CW 300          /* W632: Display > Advanced, Breite der Auswahlfelder ("Monitor sync (recommended)") */
#define DISP_FT_X (CX0 + 30 + DISP_FT_LBL_W) /* W635: Auswahlfelder auf Display > Advanced (wie ID_VSYNC) */
#define DISP_CAM_Y (CY0 + 160)  /* W635: Display > Advanced, Karte Cockpit-Ansicht (vorher "Show advanced settings") */
#define DISP_CAM_H 172          /* W635: drei Zeilen + Sperrzeile R34 */
#define ID_GPV0 3621       /* W627: Preset-Kacheln Original/Enhanced/Remastered 3621..3623 (Klick waehlt das Preset) */
/* W626/W646 Karte Graphics > Monitor image. W683 (Nutzer 2.12.): ohne Auswahlliste - die Stufe (monitor_quality) waehlen nur
 * noch die Kacheln, mit Optionsfeld (Name) darunter wie die Grafik-Presets/Extras W681 (Kachel oder Optionsfeld waehlt,
 * genau eins gewaehlt). Raster 3 x 2: 5 Kacheln, im 6. Feld die Erklaerung der Stufen. Darunter eine Leiste (wie Vivid)
 * mit dem Schalter "Sharp monitor image" (W676) links und der Auswahl "Grain timing" (W683) rechts, darunter je eine
 * kurze Erklaerung. */
#define ID_MONQ_PV0 3625   /* Vorschaubilder 3625..3629 (Index = monitor_quality, Klick waehlt die Stufe) */
#define ID_MONQ_R0 3652    /* W683: Optionsfelder unter den Kacheln 3652..3656 (Index = monitor_quality) */
#define MONQ_PV_N LCFG_MONQ_N_SB /* W646: Anzahl Vorschaubilder (W664: in beiden Spielen alle 5) */
#define MONQ_PV_W GPV_W    /* W646: Vorschau 3 Spalten x 2 Zeilen, Breite wie die Preset-Kacheln */
#define MONQ_PV_H 130
#define MONQ_R_H 26        /* W683: Optionsfeld (Name der Stufe) unter der Kachel */
#define MONQ_PV_X(i) (CX0 + 18 + ((i) % 3) * (MONQ_PV_W + 16)) /* W646: Lage des Vorschaubilds i */
#define MONQ_PV_Y(i) (GFX_Y0 + 62 + ((i) / 3) * (MONQ_PV_H + 4 + MONQ_R_H + 10)) /* W683: wie GPV_Y (ohne Auswahlzeile) */
#define MONQ_R_Y(i) (MONQ_PV_Y(i) + MONQ_PV_H + 4)
#define MONQ_BAR_Y (MONQ_R_Y(3) + MONQ_R_H + 10) /* W683: Leiste Sharp monitor image | Grain timing */
#define MONQ_BAR_H 40
#define MONQ_BAR_HALF (GP_GRID_W / 2) /* Breite einer Haelfte der Leiste */
#define MONQ_HINT_Y (MONQ_BAR_Y + MONQ_BAR_H + 6) /* Erklaerungen unter der Leiste (je Haelfte) */
#define MONQ_HINT_H 34
#define MONQ_CARD_H (MONQ_HINT_Y + MONQ_HINT_H + 10 - GFX_Y0)
/* W676 MONQ-SHARP: Schalter "Sharp monitor image" (W683: linke Haelfte der Leiste) */
#define ID_MONQ_SHARP 3650 /* W676; 3650 statt 3649 (3649 = ID_IF_ANIM aus W665, Merge-Kollision) */
#define MONQ_SHARP_X (CX0 + 18 + 12)
#define MONQ_SHARP_Y (MONQ_BAR_Y + (MONQ_BAR_H - MONQ_SHARP_H) / 2)
#define MONQ_SHARP_W (MONQ_BAR_HALF - 24)
#define MONQ_SHARP_H 28
/* W683 GRAIN-CLOCK: Auswahl "Grain timing" (cfg monitor_grain_clock, Experimental), rechte Haelfte der Leiste:
 * Beschriftung (gemalt) + Auswahl */
#define ID_GCLOCK 3651
#define GCLOCK_LBL_X (CX0 + 18 + MONQ_BAR_HALF + 12)
#define GCLOCK_LBL_W 104
#define GCLOCK_X (GCLOCK_LBL_X + GCLOCK_LBL_W + 6)
#define GCLOCK_W (CX0 + 18 + GP_GRID_W - 12 - GCLOCK_X)
#define GCLOCK_Y (MONQ_BAR_Y + (MONQ_BAR_H - 30) / 2)
void paint_music(void);
void music_build_controls(HWND w);
int music_command(int id, int code);
int music_key(HWND focus, WPARAM vk); /* W629: Enter/Esc beim Umbenennen, F2 in der Soundtrack-Liste (1 = verbraucht) */
int music_renaming(void);             /* W629: Umbenennen laeuft (Selbsttest) */
void music_shot_rename(int on);       /* W629: --state music_rename */
__declspec(noinline) void w629_gui_selftest(int *pass, int *fail); /* W629 LAUNCHER-REVIEW (Fall 74o) */
__declspec(noinline) void w632_gui_selftest(int *pass, int *fail); /* W632 LAUNCHER-POLISH (Fall 74p) */
__declspec(noinline) void w633_gui_selftest(int *pass, int *fail); /* W633 ESC-SIMPLE (Fall 74q) */
__declspec(noinline) void w635_gui_selftest(int *pass, int *fail); /* W635 LAUNCHER-CLEAN2 (Fall 74r) */
const char *w635_page_check(void); /* W635: Seitenpruefung des Layout-Pruefers (74o), NULL = ok */
__declspec(noinline) void w639_gui_selftest(int *pass, int *fail); /* W639 LAUNCHER-POLISH2 (Fall 74s) */
/* W641 LAUNCHER-SPEED: Messzaehler der Oberflaeche (nur Test-Launcher: --ui-shot play --state perf, Fall 74t).
 * Zaehlen/Zeit nur, keine Wirkung auf Ablauf oder Bild; im ausgelieferten Launcher leer. */
typedef struct {
    long compose_n, draw_n, show_n;
    LONGLONG compose_t, draw_t;
} lperf_t;
#if SB_LAUNCHER_SELFTEST
extern lperf_t g_lperf;
#define LPERF_T0(v) LARGE_INTEGER v; QueryPerformanceCounter(&v)
#define LPERF_ADD(n, t, v) do { LARGE_INTEGER e_; QueryPerformanceCounter(&e_); g_lperf.n++; \
                                g_lperf.t += e_.QuadPart - (v).QuadPart; } while (0)
#define LPERF_INC(n) (g_lperf.n++)
int w641_perf_bench(double t_build_ms);
__declspec(noinline) void w641_gui_selftest(int *pass, int *fail); /* W641 LAUNCHER-SPEED (Fall 74t) */
__declspec(noinline) void w646_gui_selftest(int *pass, int *fail); /* W646 MONQ-CLEAR (Fall 74u) */
__declspec(noinline) void w650_gui_selftest(int *pass, int *fail); /* W650 PACK-MGR (Fall 74w) */
void w650_shot_state(const char *st); /* W650: Belege --ui-shot packs --state gb_* (nur Test-Launcher) */
__declspec(noinline) void w648_gui_selftest(int *pass, int *fail); /* W648 INTRO-PLUS (Fall 74v) */
__declspec(noinline) void w665_gui_selftest(int *pass, int *fail); /* W665 LAUNCHER-MOTION (Fall 74z) */
#else
#define LPERF_T0(v) (void)0
#define LPERF_ADD(n, t, v) (void)0
#define LPERF_INC(n) (void)0
#endif
/* W639 LAUNCHER-POLISH2: Startanimation (launcher_intro.c). ~0,5 s, eigene GDI-Zeichnung ueber dem fertig
 * aufgebauten Fenster (eigenes Popup oben, schrumpfende Fensterregion gibt die Oberflaeche frei). */
#define INTRO_MS 500
#define INTRO_REAL_MS 1500 /* Nutzer 1.12.: echte Laufzeit 1,5 s (Zeichnung in Entwurfszeit 0..INTRO_MS) */
int intro_wanted(void);              /* 1 = abspielen (kein --no-intro/SB_NO_INTRO, Windows-Animationen an) */
int intro_reduced_motion(void);      /* 1 = Windows "Animationseffekte" aus (SPI_GETCLIENTAREAANIMATION) */
int intro_begin(HWND parent);        /* startet (1) oder nicht (0, z. B. abgeschaltet) */
int intro_active(void);              /* laeuft gerade */
void intro_skip(void);               /* sofort beenden (Klick/Taste, Ende, Fenster zu) */
int intro_door_gap(int h, int t_ms); /* rein: halbe Oeffnung der Schotttueren in Pixeln bei t (0..h/2) */
void intro_render(HDC dc, int w, int h, int t_ms); /* rein: Bild bei t (geschlossene Flaeche, ohne Region) */
int intro_compose(canvas_t *ui, int t_ms); /* Bild bei t ueber ein Fensterbild legen (Shot), 0 = ok */
HWND intro_hwnd(void);                     /* Fenster der laufenden Animation (Selbsttest), sonst NULL */
/* W648 INTRO-PLUS: Vorspann vor der Startanimation (echte Zeit 0..INTRO_PRE_MS): aus dem Nichts spannt sich das
 * Launcher-Rechteck auf (Punkt -> Linie -> Flaeche, CRT-Einschalten); das Launcher-Fenster ist so lange per DWM
 * verborgen (DWMWA_CLOAK). Gesamtdauer INTRO_PRE_MS + INTRO_REAL_MS. */
#define INTRO_PRE_MS 500
#define INTRO_PRE_DOT 90   /* Ende "Punkt" (Vorspann-Zeit) */
#define INTRO_PRE_LINE 250 /* Ende "Linie", danach oeffnet sich die Flaeche */
int intro_pre_shape(int w, int h, int p_ms, RECT *r); /* rein: 0 = nichts, 1 = Ellipse (Punkt/Linie), 2 = Rechteck */
void intro_pre_render(canvas_t *cv, int p_ms);       /* rein: Bild des Vorspanns bei p (sichtbar nur in der Form) */
int intro_pre_compose(canvas_t *ui, int p_ms);       /* Shot: Vorspann ueber Platzhalter-Desktop, 0 = ok */
int intro_in_pre(void);                              /* laeuft gerade der Vorspann (Launcher noch verborgen) */
int intro_owner_cloaked(void);                       /* Selbsttest: Launcher-Fenster gerade per DWM verborgen */
/* W665 LAUNCHER-MOTION (launcher_motion.c): Unterpunkte der Seitenleiste fahren aus/ein (Fenster je Bild an der
 * Zwischenlage, oben abgeschnitten), Seiten-/Bereichs-/Spielwechsel mit Amber-Scanlinie ueber einem mausdurchlaessigen
 * Popup mit dem alten Bild (Balken unter dem Spielnamen gleitet). Aus mit Windows "Animationseffekte" oder dem
 * Launcher-Schalter "Animations" (launcher_ui.cfg animations, gilt auch fuer die Startanimation); Shots/Selbsttest ohne. */
#define MOTION_NAV_MS 200
#define MOTION_PAGE_MS 220
#define MOTION_GAME_MS 300
enum { NG_DISP, NG_GFX, NG_MOD, NG_MP, NG_CTL, NG_N }; /* W882: + NG_CTL (Steuerung) */ /* Gruppen von Unterpunkten */
enum { MW_NONE = 0, MW_PAGE, MW_AREA, MW_GAME }; /* Wechsel: Seite, Bereich (Optionen/steelnet), Spiel */
extern int g_motion_on;    /* launcher_ui.cfg animations (Standard 1) */
extern int g_motion_force; /* Selbsttest: -1 = normal, 0/1 = Animationen erzwingen */
int motion_enabled(void);
double motion_nav_frac(int g, int target); /* offener Anteil der Gruppe (0..1), startet bei Zielwechsel die Fahrt */
int motion_nav_glow(int g);                /* 0..255 Aufleuchten der Fuehrungslinie beim Ausfahren */
int motion_nav_visible(int g);             /* Gruppe faehrt noch (Unterpunkte sichtbar lassen) */
int motion_nav_running(int g);             /* Gruppe faehrt gerade (auf oder zu) */
void motion_nav_snap(int on);              /* 1 = Zielwechsel ohne Fahrt (Spielwechsel) */
int motion_nav_group(int id);              /* NG_* eines Unterpunkts, sonst -1 */
int motion_cmd_begin(int id, int code);    /* vor on_command: Navigation -> altes Bild oben (Rueckgabe Merker) */
void motion_cmd_end(int tok);              /* nach on_command: gewechselt -> Wischen, sonst Popup weg */
int motion_switch_active(void);            /* Wechsel laeuft (Popup sichtbar) */
int motion_active(void);                   /* irgendeine Animation laeuft */
void motion_cancel(void);                  /* sofort Endzustand (Fenster bewegt, zu, DPI) */
int motion_timer(WPARAM id);               /* WM_TIMER, 1 = eigener Takt */
HWND motion_hwnd(void);                    /* Popup des laufenden Wechsels (Selbsttest), sonst NULL */
void motion_frame(int kind, double u);
int motion_compose(const canvas_t *old_img, int kind, int dir, const RECT *wr, double u, canvas_t *out); /* Beleg */
void motion_shutdown(void);
int motion_shot(const char *out_dir); /* --ui-shot <seite> --state motion: Bildfolgen motion_*_tNNN.png */
extern double g_motion_clock;        /* Bildfolge/Selbsttest: feste Uhr (> 0) */
/* W648: Startsound (launcher_intro_snd.c) - zur Laufzeit synthetisiert (tiefes Hochfahren, Einrasten der
 * Verriegelung, Schotttueren), leise, PlaySound aus dem Speicher (asynchron). Launcher-Einstellung "Start sound"
 * (Seite Interface, launcher_ui.cfg start_sound, Standard an). */
#define ID_IF_SNDSTART 3648 /* W648: Interface > Karte Launcher, Schalter "Start sound" */
#define ID_IF_ANIM 3649     /* W665: Interface > Karte Launcher, Schalter "Animations" (Start + Menues) */
#define ID_NOTIFY 3787      /* W787 NOTIFY: Interface > Karte Overlays, Auswahl "Notifications" Aus/Nur Warnungen/Alle (je Spiel, [overlay] notify_level) */
#define ID_CTRLLIGHT 3789   /* W789 CTRL-LIGHT-OVERLAY: Interface > Karte Overlays, Schalter "Controller light overlay" (je Spiel, [overlay] ctrl_light_overlay) */
#define ID_CAMP_WEB 3827    /* W827 KAMP-K40: steelnet > Campaign > Situation, "Open war map" (Browser, fester URL) */
#define ID_CAMP_GOOPT 3828  /* W827: Kampagnen-Datenseiten ohne Stufe steelnet: Weg in die Einstellungen */
#define ID_CAMP_GOACC 3829  /* W827: My pilot ohne Gamertag: Weg zur Konto-Seite */
#define ID_CXF_ROW0 3840    /* W839 KAMP-K40b: Transfer, Schalter je Kandidat (8 je Seite, 3840..3847) */
#define ID_CXF_PREV 3848    /* W839: Transfer, vorige Seite der Kandidaten */
#define ID_CXF_NEXT 3849    /* W839: Transfer, naechste Seite */
#define ID_CXF_SEND 3850    /* W839: Transfer, Auswahl uebertragen (mit Rueckfrage) */
#define ID_CXF_NONE 3851    /* W839: Transfer, nichts uebertragen (ausdrueckliche Rueckfrage) */
#define ID_CTR_ROW0 3852    /* W850 KAMP-HANDEL: Trade, Schalter je fremdem Angebot (6 je Seite, 3852..3857) */
#define ID_CTR_PREV 3858    /* W850: Trade, vorige Seite der Angebote */
#define ID_CTR_NEXT 3859    /* W850: Trade, naechste Seite */
#define ID_CTR_ACCEPT 3860  /* W850: Trade, gewaehltes Angebot annehmen (mit Rueckfrage) */
#define ID_CTR_OWN0 3861    /* W850: Trade, Schalter je eigenem Angebot (5, 3861..3865) */
#define ID_CTR_WITHDRAW 3866 /* W850: Trade, eigenes Angebot zurueckziehen (mit Rueckfrage) */
#define ID_CTR_GIVE 3867    /* W850: Trade, neues Angebot: eigenes freies VT */
#define ID_CTR_WANT 3868    /* W850: Trade, neues Angebot: Wunsch-Typ (hoechstens 30 % Abstand) */
#define ID_CTR_OFFER 3869   /* W850: Trade, Angebot abgeben (mit Rueckfrage) */
extern int g_start_sound;      /* 1 = Startsound (launcher_ui.cfg start_sound, Standard 1) */
/* W792 LAUNCHER-XMAS (launcher_xmas.c): dezenter Weihnachts-Skin 10.-24.12. (lokales Datum, beim Start bestimmt) -
 * Lichterkette an der Kopfkante, leiser Schnee auf freiem Hintergrund, Gruss in der Projektzeile. Reine Ueberlagerung
 * beim Ausgeben von g_bb (xmas_blit), g_bb bleibt unveraendert. Schalter Optionen > Launcher "Seasonal theme"
 * (launcher_ui.cfg seasonal, Standard an = Zeile fehlt). */
#define ID_XMAS 3794 /* W792 (3792 = ID_LSET_PERF): Optionen > Karte Launcher, Schalter "Seasonal theme" (unter Background image) */
extern int g_xmas_on;   /* Schalter (Standard 1) */
extern int g_xmas_sim;  /* --sim-date JJJJMMTT (nur Test-Launcher), 0 = echtes Datum */
int xmas_in_season(int month, int day); /* 10.-24.12. */
int xmas_parse_date(const char *s);     /* "JJJJ-MM-TT" -> JJJJMMTT, 0 = ungueltig */
int xmas_season_for(int ymd);
void xmas_init(void);                   /* einmal beim Start (Shots/Selbsttest nur mit --sim-date) */
int xmas_season(void);
int xmas_active(void);                  /* Zeitraum und Schalter an */
void xmas_blit(HDC dc, int x, int y, int w, int h); /* WM_PAINT/WM_PRINTCLIENT: Seitenbild (+ Skin) ausgeben */
int xmas_render_full(uint32_t *out);    /* Selbsttest: ganzes Bild mit Skin, 1 = Skin gezeichnet */
int xmas_greet_rect(RECT *r);           /* logisches Rechteck des Grusses, 0 = passt nicht */
int xmas_anim_ok(void);
void xmas_step(double dt);
void xmas_sync_timer(void);
int xmas_timer(WPARAM id);              /* WM_TIMER, 1 = eigener Takt */
void xmas_set(int on);                  /* Schalter, sofort wirksam */
void xmas_free(void);
int xmas_test_flakes(void);
void xmas_test_flake(int i, float *x, float *y);
void xmas_test_area(RECT *r);
void xmas_cards_reset(void);            /* compose_body: Kartenliste leeren */
void xmas_card_note(const RECT *px);    /* card(): Karte (Pixel) fuer die Schneekante */
double xmas_test_ticks(int n);          /* Selbsttest: n Takt-Bilder, mittlere Zeit je Bild (us) */
#define INTRO_SND_RATE 22050
#define INTRO_SND_MS 1450      /* Laenge des Tons (endet vor dem Ende der Hauptanimation) */
#define INTRO_SND_PEAK 0.053   /* Spitzenpegel (Anteil Vollaussteuerung, ~ -25,5 dBFS): seit dem Wegfall des Einrastens (war die Spitze, -16,5 dBFS) so gewaehlt, dass Hochfahren/Woosh/Anschlag gleich laut bleiben wie vorher (RMS je Abschnitt +-0,1 dB) */
int intro_snd_wanted(void);    /* Schalter an, Startanimation gewollt, kein Selbsttest/Shot */
int intro_snd_make(unsigned char **wav, size_t *len); /* rein: WAV (RIFF, PCM 16 bit mono) erzeugen, 0 = ok, free() */
int intro_snd_prepare(void);   /* Ton fuer diesen Start erzeugen (1 = bereit) */
void intro_snd_start(void);    /* Wiedergabe starten (zu Beginn der Hauptanimation) */
void intro_snd_stop(void);     /* Wiedergabe sofort beenden (Ueberspringen; natuerliches Ende: Ton klingt aus) */
int intro_snd_playing(void);   /* laeuft (bzw. im Testbetrieb: simuliert laufend) */
int intro_snd_write(const char *path); /* Test-Haken: WAV-Datei schreiben, 0 = ok */
int loc_void_ctl(int id); /* W635: Element einer Karte, die es in LoC nicht gibt (bei LoC ausgeblendet) */
void music_relabel(void);
void music_page_shown(void);
void music_drop(HDROP hd);
int music_visible(const uictl_t *u, int page); /* -1 = keine Regel */
void music_from_settings(const launcher_settings_t *s);
void music_to_settings(launcher_settings_t *s);
void music_lib_path(char *out, size_t cap); /* <Datenordner>/music/boombox.txt (UTF-8) */
int music_add_paths_u8(const char *const *paths, int n); /* Dateien/Ordner zum gewaehlten Soundtrack, Anzahl */
void music_shot_fixture(int on); /* Shots: bereinigte Beispielbibliothek statt der echten */
__declspec(noinline) void w601_music_gui_selftest(int *pass, int *fail); /* W601: Seite Music (launcher_gui_music.c) */
int insig_shot(const char *state, const char *out_dir, const char *lang, int dpi); /* W928: --insig-shot (Hangar-Seite) */
void insig_hdd_dir(wchar_t *out, size_t cap);
void insig_gui_selftest(int *pass, int *fail);
void w873_gui_selftest(int *pass, int *fail); /* W873 LOADOUT-DEFAULTS (launcher_gui_test_w873.c) */
__declspec(noinline) void w892_gui_selftest(int *pass, int *fail); /* W892 SHARE (launcher_gui_test_w892.c) */
__declspec(noinline) void w897_gui_selftest(int *pass, int *fail); /* W897 HANGAR (launcher_gui_test_w897.c) */
void w897_shot_state(const char *st);                              /* --ui-shot tools --state loc_w897_* */
int w897_hangar_shot(const char *st, const char *path);            /* Hangar-Bilder 1366/1920/2560 neben path */
void w922_gui_selftest(int *pass, int *fail); /* W922 HANGAR-EDIT (launcher_gui_test_w922.c, in der W897-Umgebung) */
void w922_shot_steps(const char *st);         /* W922: Ablaeufe fuer loc_w897_x922* */
void w925_gui_selftest(int *pass, int *fail); /* W925 HANGAR-PILOT-EDIT (launcher_gui_test_w925.c, W897-Umgebung) */
void w936_gui_selftest(int *pass, int *fail); /* W936 HANGAR-INSIGNIA-UX (launcher_gui_test_w936.c, W897-Umgebung) */
void w925_shot_steps(const char *st);         /* W925: Ablaeufe fuer loc_w897_x925* */
void w927_gui_selftest(int *pass, int *fail); /* W927 HANGAR-APPLY-MATRIX (launcher_gui_test_w927.c, W897-Umgebung) */
void w927_shot_steps(const char *st);         /* W927: Ablaeufe fuer loc_w897_x927* */
__declspec(noinline) void w894_gui_selftest(int *pass, int *fail); /* W894 MODS (launcher_gui_test_w894.c) */
__declspec(noinline) void w895_gui_selftest(int *pass, int *fail); /* W895 LOADOUTS-V2 (launcher_gui_test_w895.c) */
void w895_shot_prep(const char *cdir); /* W895: Bild-Zustand mitgelieferter Mod */
__declspec(noinline) void w896_gui_selftest(int *pass, int *fail); /* W896 QUESTIONS: Speicher, Ablauf, Migration */
void w896_loc_selftest(int *pass, int *fail);   /* W896: LoC-Frage (in der W897-Umgebung mit Piloten) */
void w897_t_pilots(int on);                     /* W897-Test: Piloten an (1) / weg (0) */
void w897_t_pilot_path(wchar_t *out, size_t cap, int mode);
int hangar_test_q(int op, int *npil, int *newp, int *wsscope); /* W896: Apply-Dialog (0 -, 1 OK, 2 Cancel, 3 Undo) */
int hangar_test_incl_remove(void);              /* W930: "Included" (Waffensaetze) entfernen versuchen: -1 abgelehnt, -2 keiner */
int w894_shot_page(const char *st);             /* W894: Seite eines --state w894_* bzw. loc_w894_* (-1 = keine) */
void w894_shot_state(const char *st);           /* W894: Zustand fuer --ui-shot (Test-Ordner, Attrappe) */
int mlib_rm_text(char *q, size_t cap);          /* W894: Text der Remove-Rueckfrage zur gewaehlten Zeile (Shot) */
void sbdlg_set_labels(const char *first, const char *second); /* W894: Knopftexte NUR des naechsten Dialogs (R1: sbdlg_layout verbraucht sie) */
void w892_shot_state(const char *st);            /* W892: --ui-shot tools|controls|packs --state loc_w892_* */
int w892_dialog_shot(const char *st, const char *path); /* W892 N2: Auswahl bzw. Pack-Ersteller als _dialog.png */
extern const char *const kBtnShort[39];
void assist_dialog_modal(const char *fixture);
void open_assist_dialog(void);
extern int g_joy_demo;
extern int g_joy_done;
extern int g_joy_have;
extern int g_joy_n;
extern int g_joy_ok;
extern ijoy_info_t g_joy_list[IJOY_MAX_DEV];
extern char g_joy_xi[8][96];
extern int g_joy_nxi;
void joy_cal_load(void);
int joy_devinfo_all(char *out, int cap, int only);
void joy_dialog_modal(void);
extern char g_rp_args[1000];
extern char g_vx_dir[700];
extern char g_vx_dir_open[700];
extern char g_vx_id[40];
void rp_video_default_dir(char *out, size_t cap);
void rp_export_done(unsigned long code);
int replay_dialog_modal(int shot);
void replay_dialog_open(void);
void open_bind_dialog(void);
extern char g_cx_name[64];
int cx_export_to(const char *path, char *msg, size_t cap);
int cx_import_check(const char *path, const ijoy_info_t *list, int nlist, int sbc_present, char *q,
                           size_t qcap);
int cx_import_apply(int cfg, char *msg, size_t cap);
void ctrl_export(void);
void ctrl_import(void);
int cx_put_text(const char *path, const char *text, size_t n);
void cx_shot_state(const char *state);
extern sb_pack_order_t g_pk_ord[PK_MAXN];
extern int g_pk_n;
extern char g_pk_level[8];
extern int g_pk_ncaps;
extern int g_pk_chk[PK_MAXN];
extern sb_pack_cov_t g_pk_cov[PK_MAXN];
extern int g_pk_covby[PK_MAXN * PK_MAXN];
extern int g_pk_fx_hit[SB_FXN];
extern int g_pk_fx_val[SB_FXN];
extern int g_pk_sel;
void packs_json_path(char *out, size_t cap);
void loc_packs_json_path(char *out, size_t cap); /* W571: LoC-Liste wie der Client (Legacy: remaster/loc/packs/packs.json) */
int loc_tex_sources(void); /* W539 LOC-TEXPACK: LoC-Texturquellen (<packs>/loc/packs.json + remaster/loc/textures) */
int lpk_visible(const uictl_t *u, int page); /* W556/W572: LoC-Seite Packs (kein Pack Creator); -1 = keine Vorgabe */
int packs_count(void);
int packs_status_of(int i);
int packs_enabled_of(int i);
int packs_is_fx(int i);
const char *packs_level_word(void);
int packs_cap_stored(int c);
int packs_cap_of(int c);
void packs_cap_set(int c, int v);
void packs_load(void);
void packs_save(void);
void packs_draw_row(const DRAWITEMSTRUCT *d);
void packs_refresh(int load);
int packs_sel(void);
int packs_add_path(const char *src_u8, int is_dir);
void packs_add_menu(void);
void packs_drop(HDROP hd);
void packs_del(void);
void packs_move_to(int from, int to);
void packs_move(int dir);
void packs_toggle_idx(int i);
void packs_toggle(void);
void packs_check(void);
void packs_check_all(void);
void packs_folder(void);
#if !SB_EDITION_COMMUNITY
void packs_creator_open(void);
#endif
void packs_set_level(int lv);
void packs_cap_reset(void);
lgp_mask_t gfx_lock_now(void);
void packs_env(lr_env_t *e);
LRESULT CALLBACK pklist_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                                    UINT_PTR sid, DWORD_PTR ref);
void paint_packs(void);
void show_page(int p);
void adv_diag_layout(void); /* W639: Karte Spielablauf folgt der auf-/zugeklappten Diagnose */
const int *nav_order(void);
int nav_order_n(void); /* W572: Zahl der Navigationspunkte des aktiven Spiels */
int nav_next(int page, int dir);
void ui_apply_language(void);
int gametab_id(int id) /* W398: Wortmarken-Tabs im Kopf */;
extern lgame_state_t g_loc;
extern lgame_img_t g_loc_res;
extern char g_loc_res_path[512];
extern int g_loc_checked;
extern char g_locfix_path[512];
extern lgame_img_t g_locfix;
extern char g_loc_last_cmd[1600];
extern char g_loc_last_cfg[1200];
int loctab_may_write(void);
extern int g_loc169_migrated;
void loctab_load(void);
extern int g_pg_base_ok[LGAME_N];
extern int g_pg_ok[LGAME_N];
void pergame_mark(void);
void pergame_load(int game, launcher_settings_t *s);
void pergame_init(void);
extern int g_loc_online;
extern int g_loc_public;
extern int g_loc_clip;
extern int g_loc_chat;
extern int g_loc_snchat;
extern int g_loc_chatbar; /* W508 */
extern int g_loc_menubg; /* W518b MENUBG */
extern int g_loc_menuov; /* W541 MENU-WIDGET */
extern int g_loc_hostmig, g_loc_autohost; /* W520 */
extern int g_loc_ls_cu, g_loc_ls_calm, g_loc_ls_hold; /* W577 NET-JITTER: Lockstep-Schalter */
extern int g_loc_ls_il; /* W613 LS-INSTANT-LOOK: Vorgriff Sicht/Zielen im Lockstep (Experimental, Standard an) */
extern int g_loc_arcade;
extern int g_loc_lan;        /* W454 LOC-LAN-MODE: 1 = Multiplayer nur im LAN (ohne steelnet) */
extern char g_loc_lan_room[17];
void lan_kind_pick(void);
void lan_kind_set(int v);
void lan_field_changed(int id);
int lan_room_valid(const char *r);
int lan_set_append(char *set, size_t cap);
/* W487 LIVE-GAMERTAG / W501 ONLINE-BOTH: Verbindung der Karte Match nur noch Online/LAN. Online mit steelnet-Konto und
 * Gamertag (lnet_live_on) startet mit loc_live=1 per --set (im Spiel System Link oder Xbox Live waehlbar), ohne
 * Gamertag nur System Link, LAN nie. launcher_loc_live=1 (alt) wird beim Laden einmalig zu Online (onl_load).
 * W485 MERGEFIX: einziger Weg ist dieses Dropdown (der W485-Schalter unter Lobby & Chat entfiel). */
void lnet_kind_set(int k);   /* 0 = Online (steelnet), 1 = LAN */
int lnet_kind_get(void);
int lnet_live_ok(void);      /* W485/W487: Live startbar = nicht LAN, steelnet-Konto mit Gamertag (acc_live_state OK) */
int lnet_live_on(void);      /* W501: Online mit Gamertag = Stufe steelnet + lnet_live_ok */
int live_set_append(char *set, size_t cap, int onl); /* ";loc_live=1" nur bei onl + lnet_live_ok; 1 = angehaengt */
enum { ACC_LIVE_OK, ACC_LIVE_OFF, ACC_LIVE_NOACC, ACC_LIVE_UNK, ACC_LIVE_NOGT, ACC_LIVE_GTOFF };
int acc_live_state(void);    /* Startbarkeit Live aus dem letzten status (kein Netz) */
const char *acc_live_text(int st); /* Hinweis (aktive Sprache), NULL bei ACC_LIVE_OK */
int acc_live_prestart(void);  /* W501: 1 = jetzt starten; 0 = Gamertag-Stand unbekannt, Status laeuft, Start folgt */
void acc_gt_tick(void);      /* W487: entprellte Gamertag-Pruefung (ACC_GT_TIMER) */
void acc_gt_status_text(const char *status, long long next_at, const char *name, char *out, size_t cap);
const char *acc_card_gt(char *buf, size_t cap, COLORREF *c);   /* Karte Match & network (gesichert) */
const char *acc_gt_line1(char *buf, size_t cap, COLORREF *c);  /* Gamertag-Karte Zeile 1 */
const char *acc_gt_limit(char *buf, size_t cap);               /* Gamertag-Karte Grenze */
int live_info(char *out, size_t cap, COLORREF *col);           /* Infozeile der Karte Match (Online, W501) */
/* W491 CAMP-CLIENT: Kampagnenstatus fuer Online mit Gamertag (W501; launcher_camp.h). Verfuegbar = Konto + Gamertag (acc_live_state)
 * + aktuelle Version (loc_ver_gate) + Zugang erreichbar (camp_kick: einmalige TLS-Pruefung mit Pin im Hintergrund,
 * Ergebnis 5 min gecacht, Fehler nach 60 s erneut). Start mit loc_live=1: loc_camp=1, intern mit Testkampagne
 * zusaetzlich loc_camp_id=test (Community nie). */
#define WM_APP_CAMP (WM_APP + 49)
extern int g_camp_test;              /* intern: 1 = Testkampagne (user.cfg launcher_loc_camp_test); Community immer 0 */
extern int g_camp_reach[2];          /* LCAMP_R_* je Kampagne (0 Saison, 1 Test) */
extern int g_camp_busy, g_camp_gen;
int camp_sel(void);                  /* 0 Saison, 1 Testkampagne (Community immer 0) */
int camp_status(void);               /* LCAMP_* */
const char *camp_text(int st, char *buf, size_t cap); /* Hinweis (aktive Sprache), eine Zeile */
int camp_kick(void);                 /* Pruefung anstossen, wenn faellig; 1 = gestartet (Selbsttest: gezaehlt) */
void camp_apply(int k, int reach);   /* Ergebnis uebernehmen (UI-Thread; Selbsttest direkt) */
void camp_msg(LPARAM lp, WPARAM wp); /* WM_APP_CAMP */
void camp_fixture(int reach);        /* Shots/Selbsttest: beide Kampagnen mit diesem Ergebnis, nie Netz */
int camp_set_append(char *set, size_t cap); /* ";loc_camp=1" (+ intern ";loc_camp_id=test"); nur nach live_set_append */
void camp_pick(void);                /* intern: Auswahl Saison/Testkampagne (ID_LNET_CAMP) */
int camp_info2(char *l1, size_t c1, char *l2, size_t c2, COLORREF *col2); /* Live bereit: Zeile 1 + Kampagne; sonst 0 */
const char *camp_texts_fit(void);    /* Selbsttest: NULL = alle Kampagnenzeilen passen einzeilig, sonst der Text */
extern int g_acc_x_gt;
extern int g_acc_gt_user;
extern char g_acc_gtmsg[200];
extern int g_acc_gtmsg_id;
extern int g_acc_live_pending;
int loc_tip_id(int id) /* W387: Tooltip am Element (tips_build, Text in xtip_text) */;
extern int g_onl_fix_srv;
extern int g_onl_fixture;
extern char g_onl_sec[24];
extern char g_onl_code[16];
extern ULONGLONG g_onl_since;
extern char g_onl_err[12];
extern int g_onl_dblk; /* W856 */
int onl_srv_on(void);
ULONGLONG onl_now_ft(void);
int onl_code_norm(const char *in, char *out, size_t cap);
int onl_set_append(char *set, size_t cap, int on, int srv, const char *raw, int pub);
int lnet_bool_parse(const char *v);
int lnet_set_last(const char *set, const char *key, char *out, size_t cap);
void loc_rule_set_append(char *set, size_t cap);
int lnet_is_default(void);
int onl_status_parse(const char *path, char *sec, size_t sc, char *code, size_t cc);
void onl_status_err(const char *path, char *err, size_t cap);
int onl_status_dblk(const char *path); /* W856 */
int onl_status_refresh(void);
int onl_info(char *out, size_t cap, COLORREF *col);
void onl_load(void);
int onl_save_key(const char *key, int val);
int onl_save(void);
void onl_sync_ui(void);
void onl_redraw(void);
void onl_copy(void);
void onl_vis_pick(void);
void lnet_mode_pick(void);
void lnet_toggle(int id);
void lnet_reset(void);
void lnet_tab_pick(int tab);     /* W473 */
int lnet_tab_hidden(int id);     /* W473 */
void lnet_mission_flush(void);   /* W473 */
void lnet_mission_load(void);    /* W473/W726: Schluessel des Clients aus user_loc.cfg */
int lnet_hint_rect(int i, RECT *rc, const char **txt, int *id); /* W473: Selbsttest */
void lnet_net_card(int k, RECT *rc);    /* W658: Karte k der Unterseite Network (0 Lockstep, 1 Online & Lobby) */
__declspec(noinline) void w658_gui_selftest(int *pass, int *fail); /* W658 LNET-LAYOUT (Fall 74y) */
__declspec(noinline) void w748_gui_selftest(int *pass, int *fail); /* W748 LINUX-SBC (Fall 75h) */
__declspec(noinline) void w755_gui_selftest(int *pass, int *fail); /* W755 LINUX-SETUP (Fall 75i) */
__declspec(noinline) void w787_gui_selftest(int *pass, int *fail); /* W787 NOTIFY (Fall 75j) */
__declspec(noinline) void w789_gui_selftest(int *pass, int *fail); /* W789 CTRL-LIGHT-OVERLAY (Fall 75k) */
__declspec(noinline) void w792_gui_selftest(int *pass, int *fail); /* W792 LAUNCHER-XMAS (Fall 75l) */
__declspec(noinline) void w676_gui_selftest(int *pass, int *fail); /* W676 MONQ-SHARP (Fall 75a) */
__declspec(noinline) void w683_gui_selftest(int *pass, int *fail); /* W683 GRAIN-CLOCK (Fall 75f) */
__declspec(noinline) void w687_gui_selftest(int *pass, int *fail); /* W687 NAV-GHOST (Fall 75g) */
int lnet_label_rect(int i, RECT *rc, char *txt, size_t cap);    /* W473: Selbsttest */
int lnet_row_count(void);        /* W473 */
int hub_acc_value(char *t, size_t cap, COLORREF *c); /* W473 */
int hub_acc_fits(const char *t); /* W473: Selbsttest */
int acc_card_fits(char *why, size_t cap, const char *tag); /* W473: Selbsttest */
const char *mp_labels_fit(void); /* W473: Selbsttest */
int acc_card_state(void);        /* W473 */
const char *acc_card_why(int st); /* W473 */
int ui_text_need(int font, const char *u8, int x, int y, int w, int h, int single, int *need, int *have); /* W473 */
int ui_text_fits(int font, const char *u8, int x, int y, int w, int h, int single); /* W473 */
extern int g_lnet_tab, g_loc_msn, g_loc_mlobby, g_loc_mteam, g_lnet_m_pending; /* W473 */
extern int g_loc_netwarn; /* W726 */
void paint_lnet(void);
extern int g_pv_done;
extern int g_pv_mode;
int privacy_texts(char *out, int cap);
int privacy_dialog_modal(int mode);
void onl_tick(void);
void onl_paint(void);
void onl_build(HWND w);
void onl_relabel(void);
void loctab_wide_fill(void);
void loctab_wide_sync(void);
int loctab_wide_val(void);
int pergame_box_169(void) /* W402: Bildformat des aktiven Spiels ist 16:9 (nur LoC) */;
void loctab_wide_pick(void);
void loctab_sblook_sync(void);   /* W459 */
int loctab_sblook_reset(void);   /* W459: Back to original (LoC) */
void loctab_data_dir(char *out, size_t cap);
/* Bilder (--shot) oder GUI-Selbsttest: Fenster ausserhalb des Bildschirms, keine echten Dialoge, kein echtes
 * Konto, keine Netz- oder Nutzerdatei-Wege (Shots/Tests sehen nur Fixtures) */
static __inline int gui_offscreen(void)
{
    return g_o.shot != 0 || g_in_gui_selftest;
}
int loc_net_ok(void);
int loc_gate_shown(void);
int loc_img_gate(char *m, size_t cap);
extern char g_locver_min[16];
extern const char *g_locver_own_fix;
extern int g_ver_open_n;
const char *locver_own(void);
int loc_ver_gate(void);
void locver_fixture(const char *min_ver);
int loc_launch_ok(void);
int loc_solo_ok(void);      /* W555b: Solo practice moeglich (ohne steelnet-Sperre) */
int loc_menu_ok(void);      /* W555b: Pfeil der Fussleiste frei (Spielen oder Solo) */
unsigned loc_menu_gray(void);
void loc_gate_msg(char *m, size_t cap);
void loc_gate_sync(void);
int loctab_visible(const uictl_t *u, int page);
void nav_sub_layout(void);
void loctab_nav_layout(void);
void loctab_set_game(int game);
void loctab_check(void);
void loctab_browse(void);
void loctab_open_folder(void);
void loctab_start(void);
void loctab_start_solo(void); /* W555 SOLO-MODE: einmaliger LAN-Start allein (loc_solo_start=1) */
void loctab_start_menu(int anchor); /* W555b/c: Pfeilmenue (anchor ID_START_MENU Fussleiste bzw. ID_LOC_START_MENU Spielen) */
extern int g_loc_menu_pick;  /* nur Selbsttest/Shot: Testauswahl statt TrackPopupMenu */
extern unsigned g_loc_menu_gray;
extern int g_loc_menu_n;
extern lacc_store_t g_acc;
extern int g_acc_loaded;
extern lacc_status_t g_acc_st;
extern int g_acc_st_ok;
extern int g_acc_view;
extern int g_acc_busy;
extern int g_acc_gen;
extern int g_acc_fixture;
extern int g_acc_fix_srv;
extern char g_acc_rec[48];
extern int g_acc_last_op;
extern int g_acc_last_rc;
extern int g_acc_try_op;
extern char g_acc_last_err[64];
extern int g_acc_x_code;
extern int g_acc_x_login;
extern char g_acc_st_err[24];
extern char g_acc_fmsg[200];
extern int g_acc_fmsg_id;
extern COLORREF g_acc_fmsg_col;
void mp_card_dot(char *t, size_t cap, COLORREF *col); /* W571: "● Signed in as ..." */
int mp_card_acc_btn(void); /* W629: Karte Multiplayer zeigt den Kontoknopf (kein Konto) statt "Multiplayer ..." */
void mp_card_acc_line(char *t, size_t cap);
int acc_state(void);
void acc_geo(acc_geo_t *g);
void acc_x_reset(void);
int acc_code_kind(const char *s);
void acc_refresh(void);
void acc_done(acc_job_t *j);
void acc_page_shown(void);
void acc_play_shown(void);
int acc_danger_id(int id);
int acc_visible(int id, int page);
/* W502 ACCOUNT-PAGE: Einsprung fuer andere Seiten (z. B. W501 Match ohne Gamertag): Kontoseite oeffnen, Gamertag-Karte
 * zeigen, Feld fokussieren (mit Gamertag: Knopf "Aendern"), Karte kurz hervorheben. Nur im eigenen Fenster, kein
 * Vordergrund. */
void acc_open_gamertag(void);
void acc_hl_tick(void);          /* ACC_HL_TIMER: Hervorhebung nach einem Sprung beenden */
extern int g_acc_focus_id;       /* Selbsttest: zuletzt angeforderter Fokus der Kontoseite (ID) */
extern int g_acc_hl;             /* hervorgehobene Karte (ACC_CARD_*, 0 = keine) */
int acc_page_cards(RECT *r, int *kind, int cap); /* Selbsttest: gezeichnete Karten der Kontoseite (logisch) */
int acc_page_texts_fit(char *why, size_t cap);   /* Selbsttest: alle Texte der Seite passen (Zustand, Sprache) */
int acc_view_active(void);
int acc_sub_active(void);
void acc_layout(void);
void acc_nav_sub(int acc);
void acc_ensure_loaded(void); /* W472: gespeichertes Konto einmal laden (steelnet > Info) */
void acc_dir_get(char *out, size_t cap); /* W537: Ordner der Schluesseldatei (Hilfsprogramm-Auftraege) */
void acc_name_tick(void);
wchar_t *acc_launch_env(char *set, size_t cap);
int acc_sum_row(char *val, size_t cap, COLORREF *col);
int acc_paint_card(void);
const char *acc_unk_text(COLORREF *c);
void acc_paint_view(void);
int loctab_command(int id, int code);
void loctab_result(char *msg, size_t cap, COLORREF *col);
void loctab_display_value(const launcher_settings_t *s, char *out, size_t cap);
void loctab_sum_rows(loc_sumrow_t *r);
void paint_loc_play(void);
void paint_loc_adv(void);
#if defined(SB_HAVE_LOCTP) && SB_HAVE_LOCTP
void loctp_mode_from_cfg(void);
int loctp_visible_id(int id, int page);
int loctp_cfg_from_ui(loctp_cfg_t *c, char *err, size_t cap);
void loctp_tick(void);
int loctp_command(int id, int code);
void loctp_gui_selftest(int *pass, int *fail);
void loctp_mode_selftest(int *pass, int *fail);
int loctp_err_shot(const char *out_dir);
#endif
void loctab_build(HWND w);
void loctab_relabel(void);
void loctab_fill_done(void);
int loctab_apply_state(const char *name);
void acc_fixture(int srv, int have, int discord, int login, int view);
void acc_apply_state(const char *name);
void loctab_state_after(const char *name);
int orig_banner_on(void);
int orig_visible(int id, int page);
void xtip_text(int id, char *out, size_t cap);
void xicon_texts(void);
void orig_paint_play(int loc);
void orig_relabel(void);
void orig_reset_now(void);
int orig_once_start(int dry);
int orig_command(int id, int code);
void build_controls(void);
void snap_settings(launcher_settings_t *out);
void upd_open_page(void);
void ver_open_page(void);
int netq_should_ask(const char *ver, int upd_cfg, int online);
int netm_get(void);
void netm_sync_ui(void);
extern int g_snp_state;
extern int g_snp_busy;
extern int g_snp_gen;
extern int g_snp_live;
extern int g_snp_gam;
extern int g_snp_has;
extern int g_snp_lob;
extern int g_snp_pl;
int snp_kick(void);
int snp_due(int shown, ULONGLONG since_ms);
void snp_apply(const lacc_probe_t *r);
int hdr_text_w(int font, const char *u8, int extra) /* logische Breite (96 dpi) */;
int hdr_sub_parts(const char *txt[3], COLORREF col[3], int w[3]);
void hdr_paint_sub(void);
void hdr_chip_text(int kind, int brief, char *out, size_t cap, COLORREF *col, COLORREF *dot);
void hdr_layout(hdr_lay_t *L);
extern RECT g_hdr_hit[2];
extern int g_hdr_hit_kind[2];
extern int g_hdr_hit_n;
int hdr_hit(POINT p);
void hdr_tip_text(int kind, char *out, size_t cap);
void hdr_click(int kind);
int gametab_tw(HWND hw, int *font) /* Breite des Namens in Pixeln im Tab (Selbsttest) */;
void gametab_paint(canvas_t *c, const uictl_t *u, int w, int h, const wchar_t *txt, int n, int focus);
void hdr_paint_status(void);
void netm_set(int m); /* W397: Stufe Online & updates setzen (Seite bzw. W896-Frage) */
void lset_open(void);
void paint_lset(void);
void lset_build(HWND w);
void lset_relabel(void);
int lset_visible(int id, int page);
void on_command(int id, int code);
void on_command_nomotion(int id, int code); /* W665: Befehl ohne Wechselanimation (Bildfolge) */
extern int g_lay_work_h;
extern int g_lay_work_w;
void lay_switch(int id, int size);
extern char g_lay_ovr[4];
extern char g_lay_ovr_size[12];
int lay_cfg_id(void);
int lay_cfg_size(void);
int gui_init(const char *client_override);
HWND gui_create(int offscreen);
void w220_fixture(const char *path, int rc);
int w220_state(const char *name);
extern char g_ctrl040_msg[512];
extern int g_ctrl040_rc;
void ctrl040_reset(void);
void gui_teardown(void);
int shot_window(HWND w, const char *path, int png);
int bind_shot_save(HWND hd);
void pump(void);
void alpha_page_shown(void);
void paint_alpha(void);
void alpha_build_controls(HWND w);
void alpha_relabel(void);
int dg_ctl_visible(int id);
void alpha_game_layout(void); /* W632: Lage Problem reports (Test tools) je Spiel */
int dg_paint_play(void);
int dg_card_ctl(int id);  /* W720: Knopf der Absturz-Karte (beide Tabs) */
int dg_card_shown(void); /* W720: Absturz-Karte sichtbar */
void dg_build_controls(HWND w);
void dg_relabel(void);
void write_file(const char *path, const char *text);
void gt_read(const char *path, char *buf, size_t cap);
void gt_cfg_set(const char *path, const char *key, const char *val);
void gt_setenv(const char *name, const char *v);
void loctab_gui_selftest(int *pass, int *fail);
void gameswitch_gui_selftest(int *pass, int *fail);
void header_polish_selftest(int *pass, int *fail);
void loc_gate_gui_selftest(int *pass, int *fail);
void lmenu_gui_selftest(int *pass, int *fail); /* W565 LAUNCH-MENU (Fall 65j) */
void loc_lan_gui_selftest(int *pass, int *fail); /* W454 */
void loc_live_gui_selftest(int *pass, int *fail); /* W487 */
void camp_gui_selftest(int *pass, int *fail);     /* W491 */
void r1_polish_gui_selftest(int *pass, int *fail);
__declspec(noinline) void locver_gui_selftest(int *pass, int *fail);
void pergame_gui_selftest(int *pass, int *fail);
void gpu_pref_gui_selftest(int *pass, int *fail); /* W551 */
void loc_save_gui_selftest(int *pass, int *fail);
void orig_gui_selftest(int *pass, int *fail);
void xicon_gui_selftest(int *pass, int *fail);
void lay_gui_selftest(int *pass, int *fail);
void adv_gui_selftest(int *pass, int *fail);
__declspec(noinline) void locip_gui_selftest(int *pass, int *fail);
__declspec(noinline) void acc_gui_selftest(int *pass, int *fail);
__declspec(noinline) void accpage_gui_selftest(int *pass, int *fail);
__declspec(noinline) void accux_gui_selftest(int *pass, int *fail);
__declspec(noinline) void w487_gt_gui_selftest(int *pass, int *fail); /* W487 */
__declspec(noinline) void w502_accpage_gui_selftest(int *pass, int *fail); /* W502 ACCOUNT-PAGE (Fall 75e) */
__declspec(noinline) void onl_gui_selftest(int *pass, int *fail);
__declspec(noinline) void lnet_gui_selftest(int *pass, int *fail);
__declspec(noinline) void privacy_gui_selftest(int *pass, int *fail);
__declspec(noinline) void locwide_gui_selftest(int *pass, int *fail);
__declspec(noinline) void locsblook_gui_selftest(int *pass, int *fail); /* W459 */
__declspec(noinline) void w465_gui_selftest(int *pass, int *fail); /* W465 */
__declspec(noinline) void w476_gui_selftest(int *pass, int *fail); /* W476 */
__declspec(noinline) void w478_gui_selftest(int *pass, int *fail); /* W478 */
__declspec(noinline) void w588_gui_selftest(int *pass, int *fail); /* W588 LOC-MENU-GLOW-UI */
__declspec(noinline) void w486_gui_selftest(int *pass, int *fail); /* W486 */
__declspec(noinline) void w556_lpk_gui_selftest(int *pass, int *fail); /* W556 LTX: LoC-Packs (launcher_gui_test_lpk.c) */
__declspec(noinline) void loc169_gui_selftest(int *pass, int *fail);
__declspec(noinline) void fpsmon_gui_selftest(int *pass, int *fail);
void porig_gui_selftest(int *pass, int *fail);
void locl_gui_selftest(int *pass, int *fail);

/* --- W470 LAUNCHER-HUB (launcher_gui_hub.c) ------------------------ */
typedef struct {
    int state;        /* hdr_steel_state: 1 online, 0 offline, -1 unbekannt */
    int own;          /* eigene Pruefung: -1 keine, 0 offline, 1 online */
    int ms;           /* Antwortzeit */
    const char *ver;  /* Serverversion ("" = keine) */
    int hh, mm;       /* Zeitpunkt der letzten Pruefung */
    int has;          /* Live-Zahlen vorhanden */
    int players, lobbies, games;
    int today, peak;  /* -1 = nicht geliefert */
} snp_view_t;
void snp_view(snp_view_t *v);
int hdr_steel_state(void);
int hub_area_of(int page);
int gametab_active(const uictl_t *u); /* W473: Spiel-Reiter gewaehlt UND Spielbereich offen */
int hub_visible(int id, int page);  /* -1 = keine Vorgabe */
int hub_command(int id, int code);  /* 1 = erledigt */
int hub_wndproc(UINT msg, WPARAM wp, LPARAM lp); /* 1 = erledigt */
void hub_build(HWND w);
void hub_relabel(void);
void hub_page_shown(int page);      /* aus show_page (merkt Spielseite, Timer der Lobbyliste) */
int hub_game_page(void);            /* zuletzt offene Seite im Spielbereich */
int hub_tab_page(int id);           /* Reiter-Id -> Seite, sonst -1 */
wchar_t hub_tab_icon(int id);
void hub_paint_nav(void);
void paint_neti(void);
void hub_net_changed(void);
void hub_lobby_fixture(int n);      /* Bilder/Selbsttest: n Lobbys (-1 = Server ohne Liste, -2 = wartet, -3 = Fehler,
                                     * W472: -4 ohne Konto, -5 Anmeldung abgelehnt, -6 zu viele Anfragen) */
void hub_lobby_result(const lacc_lobbies_t *r); /* W472 Selbsttest: Ergebnis wie aus dem Abruf uebernehmen */
extern ULONGLONG g_hubl_wait;       /* W472: Abstand bis zum naechsten Abruf (ms) */
extern ULONGLONG g_hubl_t0;
extern int g_hubl_state;
extern lacc_lobbies_t g_hubl;
int hub_lobby_due(ULONGLONG since_ms);
int hub_lobby_kick(void);
void hub_tick(void);
int hub_net_ready(void);            /* W827: Stufe steelnet und Dienst eingerichtet */
__declspec(noinline) void hub_gui_selftest(int *pass, int *fail);
/* W827 KAMP-K40/K42: Kampagnen-Tab (launcher_gui_camp.c; Daten launcher_campwar.h). Aufrufe aus launcher_gui_hub.c. */
int camp_page(int p);              /* P_CWAR..P_CXFER */
int camp_visible(int id, int page); /* -1 = keine Vorgabe */
int camp_command(int id, int code); /* 1 = erledigt */
int camp_wndproc(UINT msg, WPARAM wp, LPARAM lp);
void camp_build(HWND w);
void camp_relabel(void);
void camp_page_shown(int page);
void camp_net_changed(void);
int campw_kick(void);
void campw_reset(void);
void camp_open_web(void);
COLORREF camp_side_color(int side);
int camp_layout_rows(void);
int campw_view(int *nreg, int *stale); /* Selbsttest: Zustand season.json (-2 = noch nichts) */
void paint_camp_war(void);
void paint_camp_pilot(void);
/* W850 KAMP-HANDEL: Handel der eigenen Seite (launcher_gui_camptrade.c; Daten launcher_camptrade.h) */
#include "launcher_camptrade.h"
int ctrade_visible(int id, int page);
int ctrade_command(int id, int code);
int ctrade_wndproc(UINT msg, WPARAM wp, LPARAM lp);
void ctrade_build(HWND w);
void ctrade_relabel(void);
void ctrade_page_shown(int page);
void ctrade_reset(void);
int ctrade_kick(int force);
void ctrade_set(const ltr_res_t *r, int hh, int mm); /* Ergebnis campaign_trade (auch Selbsttest/Bilder) */
void ctrade_result(const ltr_res_t *r);             /* Ergebnis einer Handelsaktion (auch Selbsttest) */
void paint_camp_trade(void);
int ctrade_view(int *stale, int *state);
ULONGLONG ctrade_wait_ms(void);
const char *ctrade_msg(void);
int ctrade_check_kind(void);
void ctrade_select(int market, int own);
void ctrade_busy_clear(void);
extern int g_tr_sent_n, g_tr_sent_k;
extern char g_tr_sent_op[24], g_tr_sent_a[64];
__declspec(noinline) void w850_gui_selftest(int *pass, int *fail); /* W850 (Fall 80h) */
void w850_shot_state(const char *name); /* W850: Handels-Attrappen zu --state camp_trade* (nie Netz) */
void camp_paint_off(const char *title); /* W839: Hinweis ohne Stufe steelnet (auch Transfer) */
/* W839 KAMP-K40b: eigene Kampagnendaten (launcher_gui_campme.c; Daten launcher_camppilot.h) */
int campme_page(int p);             /* My pilot / Transfer */
int campme_visible(int id, int page);
int campme_command(int id, int code);
int campme_wndproc(UINT msg, WPARAM wp, LPARAM lp);
void campme_build(HWND w);
void campme_relabel(void);
void campme_page_shown(int page);
void campme_reset(void);
int campme_kick(int force);
void campme_set(const lcp_res_t *r, int hh, int mm); /* Ergebnis campaign_pilot (auch Selbsttest/Bilder) */
void campx_result(const lcp_res_t *r);              /* Ergebnis campaign_carryover (auch Selbsttest) */
int campme_turn_text(char *out, size_t cap);
void camp_count(char *buf, size_t size, const char *many, const char *one, int n); /* W877: "1 win" / "2 wins" */
int camp_tab_badge(int page);       /* Hinweis-Symbol am Reiter (My pilot: neuer Schein, Transfer: Uebertrag offen) */
void paint_campme_assets(void);
void paint_camp_xfer(void);
int campme_view(int *stale, int *state, int *nsel); /* Selbsttest: Anzeige-Zustand (CPK_*) */
ULONGLONG campme_wait_ms(void);
int campme_check_flag(void);
const char *campme_msg(void);
void campme_select(const int *idx, int n);
void campme_busy_clear(void);
extern int g_cx_sent_n, g_cx_sent_none;
extern char g_cx_sent_picks[80];
__declspec(noinline) void w839_gui_selftest(int *pass, int *fail); /* W839 (Fall 79i) */
void w839_shot_state(const char *name); /* W839: Pilot-/Uebertrag-Attrappen zu --state camp_* (nie Netz) */
extern int g_cw_open_n;
__declspec(noinline) void w827_gui_selftest(int *pass, int *fail); /* W827 (Fall 78m) */
void w827_shot_state(const char *name); /* W827: --state camp_* (Attrappen, nie Netz) */
__declspec(noinline) void mppolish_gui_selftest(int *pass, int *fail); /* W473 */

#endif /* LAUNCHER_GUI_INT_H */
