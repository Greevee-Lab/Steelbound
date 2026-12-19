/* sb_overlay.c - W118 REM-OVERLAY: Einstellungs-Overlay zur Laufzeit (ESC).
 * Beschreibung s. sb_overlay.h.
 *
 * Threads: Fenster-Nachrichten kommen auf dem UI-Thread an (sb_ovl_wndproc):
 * ESC schaltet g_ov_open sofort (Eingabesperre greift ab dem naechsten
 * XInput-Poll), alle anderen Overlay-Tasten wandern in einen kleinen Ring.
 * Der Render-Thread (sb_ovl_present_begin, Anfang jedes Presents) arbeitet
 * den Ring ab und setzt die Werte in g_cfg - zwischen zwei Bildern, wie die
 * bestehenden Laufzeit-Umschalter (shade_ab, fs_interp_match). Gezeichnet
 * wird nur bei offenem Overlay: ohne FPS-INTERP direkt vor dem Screenshot
 * auf den Spiel-Backbuffer (Bereich wird gesichert und nach dem Present
 * zurueckgelegt), mit FPS-INTERP auf den Swapchain-BB nach jeder Kopie
 * (sb_render_blit) - Aufzeichnung/interp_verify bleiben unberuehrt.
 *
 * Panel: GDI zeichnet Text (Windows-Systemschrift Consolas, eigene Farben)
 * in eine 32-Bit-DIB in Zielpixeln (Faktor = Hoehe der 4:3-Box / 540) ->
 * dynamische Textur -> Quad 1:1 per Texel-Load (kein Resampling, nie
 * gestreckt). Lage: oben links in der 4:3-Box (sb_aspect_box), also auch
 * im Ultrawide eingepasst. */
#include "render_int.h"
#include "sb_profile.h" /* W229 SBA() */
#include "sb_gfxpreset.h"
#include "sb_fpsrate.h" /* W223 FPS-RATES */
#include "render_qa.h"
#include "sb_lang.h" /* W142 L10N */
#include "sb_watermark.h" /* PO: sb_version_str fuer W222 */
#include "sb_overlay.h"
#include "sb_cfgline.h" /* W664: Zeilenregel der cfg-Schreiber */
#include "overlay_style.h" /* W461 OVERLAY-CORE */
#include "overlay_authentic.h" /* W612 SKIN-AUTHENTIC: Stil "Original game" */
#include "ovs_gameart.h"       /* W612: Menueton-Arten */
#include "sb_perfhud.h" /* W122: Test-Aktion PHUDPOS */
#include "sb_nethud.h" /* W374: Test-Aktionen NHUD/NHUDPOS */
#include "sb_remaster.h"
#include "input_mouse.h"
#include "sbc_wire.h" /* W128: Statuszeile Original-Controller */
#include "render_fx_rem.h" /* W133 REM-FX: Seite "Effekte" */
#include "vr.h" /* W134 VR-PROTO: Seite "VR" */
#include "sb_pause.h" /* W188 GAME-MENU: Pause */
#include "render_clip.h"
#include "sb_feedback.h" /* W188 GAME-MENU: Feedback-Paket */
#include "input_map.h" /* W188 GAME-MENU: Gamepad im Menue (imap_pad_poll) */
#include "kernel_hle.h" /* W190 SAVE-LOCK: krnl_savelock_* */
#include "sb_photo.h" /* W195 PHOTO-MODE */
#include "sb_grain_gif.h" /* W756 GRAIN-GIF */
#include "sb_ggif_opts.h" /* W886 KORN-GIF-INGAME: Stufen/Dauer im Foto-Panel, eine Regel mit dem Launcher */
#include "sb_rauto.h" /* W290: Test-Anker pN */
#include "sb_origview.h" /* W278 ORIG-FLAG: Umschalttaste, EXP-Markierung */
#include "notify.h" /* W787 NOTIFY: Benachrichtigungen (Screenshot, Korn-GIF, Controller, Shader-Vorbereitung) */
#include "sb_origflag.h"
#include "sb_ovl_loclock.h" /* W416 LOC-ESC-MENU: in LoC wirkungslose Zeilen */
#include "sb_monq_sharp.h" /* W676 MONQ-SHARP: Grau-Regel des Schalters (wie der Launcher) */
#include "render_interp_grain.h" /* W683 GRAIN-CLOCK: Stufen des Korn-Takts (IP_GRAIN_CLOCK_*) */
#include "sb_view.h" /* W595 VIEW-DIST */
#include <stdlib.h>
#include <ctype.h> /* W195: toupper (Test-Hook KDN=/KUP=) */
#include <wchar.h>
#include <time.h> /* W222: Build-Datum */
#include "sb_state.h" /* W232: sb_in_mission */
#include "sb_quick.h" /* W590 SB-QUICKSTART: Return to main menu / Quick start */
#include "sb_mauto.h" /* W590: Test-Anker qN */

/* ---- Modulgrenzen (andere Dateien) ---- */
int sb_render_offscreen(void);                 /* d3d11_render.c: 1 = FPS-INTERP-Offscreen-BB */
int sb_render_views_rebuild(const char *why);  /* d3d11_render.c: Views neu (interp_fps-Wechsel) */
HWND sb_render_hwnd(void);                     /* d3d11_render.c */
int imouse_subclassed(void);                   /* input_mouse.c */
void imouse_release_keys(void);                /* input_mouse.c (UI-Thread) */
int sb_render_pause_jpg(const char *path, unsigned *ow, unsigned *oh); /* d3d11_render.c (W188, unter ctx_lock) */
#include "sb_pausenet.h" /* W357 LOC-PAUSE-NET */
#include "loc_chatnet.h" /* W437 LOC-CHAT */
#include "loc_botui.h" /* W668 BOT-NEXT: Bot-Overlay */
#include "loc_botpanel_rule.h" /* W715 BOT-OVERLAY-UX: Zeilen des Bot-Panels */
#include "loc_bot.h"          /* W715: Menschen je Seite (Lobby) */
#include "loc_rulenet.h"      /* W715: Seiten aus eigener Sicht */
int loc_net_peer_live(void);                                     /* loc_net.c (W357, nur lesend) */
int loc_net_match_live(void);                                    /* loc_net.c (W711, nur lesend) */
int loc_mouse_mission(void);                                     /* loc_pad.c (W357: Missionsanker der Testfolge) */
int sb_render_snap_async(const char *path, int utf8, int fx);    /* d3d11_render.c (W357): Bild ohne Pause; W559 fx = wie gezeigt */
int sb_render_snap_poll(unsigned *w, unsigned *h, double *ms);   /* d3d11_render.c (W357): 1 ok, -1 Fehler */

/* ------------------------------------------------------------------ */
/* Zustand                                                             */
/* ------------------------------------------------------------------ */
enum {
    OI_FPS, OI_SHADING, OI_MFX, OI_GRAIN, OI_GLITCH, OI_EDGE, OI_EDGEW, OI_EDGES,
    OI_MMODE, OI_MSENS, OI_HD, OI_HDSCALE, OI_WINMODE, OI_RES, OI_SAVE, OI_CLOSE, OI_N0,
    /* W121 SHADE-FX: Seite "Shader" (TAB) */
    OI_FOG = OI_N0, OI_WCON, OI_WGAM, OI_WSHARP, OI_BLOOM, OI_CGLOW, OI_CSPILL, OI_CLIGHT, OI_ABCMP,
    /* W121 Teil 2: Belichtung, Tonemapping, Bloom-Schwelle, Licht Welt/Cockpit, Welt-Aufloesung */
    OI_EXPO, OI_TONE, OI_BTHR, OI_LWORLD, OI_LCKP, OI_RTS, OI_FOCUS,
    /* W128: Maus bei Original-Controller (nur mit sbc_usb=1 sichtbar) */
    OI_SBCMOUSE,
    /* W131 SHADER-OPT2: Seite "Shader 2" (TAB von "Shader") */
    OI_PRESET, OI_AA, OI_SSAO, OI_CSAT, OI_CTEMP, OI_CLIFT, OI_CGAM, OI_CGAIN, OI_SHADOW, OI_SHSOFT, OI_VQASYNC,
    OI_LABEL, /* W153 HUD-LABEL-OPT (Seite "Shader 2") */
    OI_CPERSP, /* W191 UW-PERSP: Cockpit-Perspektive (Seite "Shader 2") */
    OI_CPANINI, /* W191 UW-PERSP: Panini der Cockpit-Ansicht (Seite "Shader 2") */
    OI_CWIDTH, /* W235 COCKPIT-WIDTH: Breite der Cockpit-Ansicht (Seite "Shader 2") */
    /* W133 REM-FX: Seite "Effekte" (OV_PAGE_FX) */
    OI_FXPRESET, OI_FXSOFT, OI_FXEMB, OI_FXLIGHT, OI_FXLCKP, OI_FXIP, OI_FXCMP,
    /* W134 VR-PROTO: Seite "VR" (OV_PAGE_VR) */
    OI_VRON, OI_VRREC, OI_VRSEAT, OI_VRSCALE, OI_VRIPD, OI_VRPREV,
    /* W183 VR-FIX3: Sitz vor/zurueck, Leistung (Preset, Aufloesung, Bildrate, Spiegel, Aussenwelt, Shading) */
    OI_VRFWD, OI_VRPRESET, OI_VRRES, OI_VRHZ, OI_VRMIRROR, OI_VRWORLD, OI_VRSHADE,
    /* W188 GAME-MENU: Seite 0 "ESC-Menue pausiert" */
    OI_MPAUSE,
    /* W190 SAVE-LOCK: Seite 0 "Spielstaende schuetzen" + "Geschuetzte Aenderungen uebernehmen" */
    OI_SAVELOCK, OI_SLCOMMIT,
    /* W218 SIMPLE-CONTROLS: Seite 0 Ziel-Kopplung + Gang-Automatik */
    OI_ASSIST, OI_AUTOGEAR,
    /* W271 STICK-RELATIVE: Seite 0 Stick-Zielen + Empfindlichkeit */
    OI_STICKAIM, OI_STICKSENS,
    /* W242 VR-SHELL: Seite "VR" dunkle Huelle + Rand-Vignette */
    OI_VRSHELL, OI_VRVIG,
    /* W240 FX-EXPERIMENTAL (W666: Gruppe "Extras"): Drahtgitter + Look (Aus/Vaporwave/PS2/Game Boy, vorher Vaporwave-Schalter) */
    OI_XWIRE, OI_XLOOK,
    OI_CHIDE, /* W268 COCKPIT-HIDE: Cockpit ausblenden (Seite "Shader 2", nach Breite) */
    /* W291 ESC-REWORK: Sammelregler (setzen vorhandene Schluessel gemeinsam), Klappzeile, Aktionen, Info */
    OI_SMON, OI_STEX, OI_SLIGHT, OI_SSHADOW, OI_SBLOOM, OI_SGLOW, OI_SLOOK,
    OI_ADV, OI_RESET, OI_TEXINFO,
    OI_RPLABEL, OI_RPLOGO, OI_WMMEDIA, /* W290-Schalter (REPLAY-Hinweis, Logo, Wasserzeichen im Video) */
    OI_VOLM, OI_VOLMU, OI_VOLSFX, OI_VOLVOX, /* W303 AUDIO-VOLUME: Gesamt, Musik, Effekte, Sprache/Funk */
    OI_RPFX, /* W299 REPLAY-FX: Replay-Bildfilter live (Vollbild-Ansicht, experimentell) */
    OI_MONVIEW, /* W319 MONITOR-VIEW: Monitoransicht (Gruppe Cockpit, nach "Cockpit") */
    OI_ALLY, /* W424 SB-ALLIED-SQUADS: verbuendete Trupps fern vom Spieler (Gruppe Spiel, ab naechster Mission) */
    OI_NETPANEL, /* W453 LOC-LOBBY-INFO: Lobby-Infopanel unten rechts an/aus (Gruppe Spiel, nur LoC, wirkt sofort) */
    OI_LOBBYWIDGET, /* W460 LOC-LOBBY-WIDGET: Widget offene Lobbys im Hauptmenue/MatchMaking an/aus (Gruppe Spiel, nur LoC) */
    OI_SHSUN, /* W466 LOC-ENHANCED-2: Sonnen-/Schattenkontrast (Gruppe Welt, Erweitert, nur LoC, wirkt sofort) */
    OI_OVLSCHEME, /* W564b: Farbschema Default/PRF/HSD/RB/JAR/Auto (Gruppe Anzeige, nach Overlay-Stil, wirkt sofort) */
    OI_OVLSKIN, /* W564 OVERLAY-SKIN: Overlay-Stil Steelbound / Steel Battalion / Chromatic (Gruppe Anzeige, wirkt sofort) */
    /* W580/W589 SB-FX (Gruppe "Modern (Experimental)", nur Steel Battalion; Reihenfolge = Label-Tabelle) */
    OI_MGLASS, OI_ANISO, OI_WAO, OI_FXGLOW, OI_FXPLIGHT, OI_SHQ, OI_WRAYS, OI_WHFOG, OI_FXHAZE, OI_WDETAIL,
    OI_MGLOW, /* W588 LOC-MENU-GLOW-UI: Menue-Leuchten loc_menu_glow (Gruppe Welt, Erweitert, nur LoC, wirkt sofort) */
    OI_MSAA, /* W592 EDGE-AA: MSAA aus/2x/4x/8x (Gruppe Effekte, nach Kantenglaettung, wirkt sofort) */
    OI_AASS, /* W592 EDGE-AA: interne Aufloesung 100/150/200 % (Gruppe Effekte, wirkt nach Neustart) */
    OI_MONQ, /* W596 MONQ-ESC: Monitor image monitor_quality (Gruppe Anzeige, nach Render scaling, wirkt nach Neustart) */
    OI_VIEWD, OI_VIEWFOG, OI_SUNAZ, OI_SUNEL, /* W595 VIEW-DIST: Sichtweite (SB + LoC-Arcade), Nebel-Ende, Sonne (Gruppe Modern, wirkt sofort) */
    OI_VIVID, /* W626 GFX-SIMPLE: Vivid-Schalter (Schnell, unter dem Preset; kein eigener Schluessel, wie der Launcher) */
    /* W633 ESC-SIMPLE: wie die Launcher-Karte "Sound & volume" bzw. die Auswahl "Control layout" (gleiche Schluessel) */
    OI_SOUND,   /* audio: Ton an/aus (aus = sofort stumm, ab dem naechsten Start ganz aus; an nach Start ohne Ton: nach Neustart) */
    OI_HRTF,    /* audio_hrtf: Kopfhoerer (wie im Launcher nach Neustart) */
    OI_PROFILE, /* input_profile: Steuerungsprofil mit lesbarem Namen (nach Neustart) */
    OI_XFLICK,  /* W666 SB-EXTRAS: PS2-Halbbild-Flimmern (fx_retro_flicker, Gruppe Extras, nur bei PS2) */
    OI_MSHARP,  /* W676 MONQ-SHARP: Sharp monitor image monitor_sharp (Gruppe Anzeige, unter Monitor image, wirkt sofort) */
    OI_GCLOCK,  /* W683 GRAIN-CLOCK: Grain timing monitor_grain_clock (Gruppe Anzeige, unter Sharp monitor image, wirkt sofort) */
    OI_NETWARN, /* W726 NET-INDICATOR: Netz-Hinweis im Spiel loc_net_warn (Heimat Spiel & Steuerung, schlank: General oben, nur LoC, wirkt sofort) */
    OI_NOTIFY,  /* W787 NOTIFY: Benachrichtigungen notify_level Aus/Nur Warnungen/Alle (Heimat Spiel & Steuerung, schlank: General oben, beide Spiele, wirkt sofort) */
    OI_CTRLLIGHT, /* W789 CTRL-LIGHT-OVERLAY: Controller-Lampen-Anzeige ctrl_light_overlay an/aus (Heimat Spiel & Steuerung, schlank: General unter Notifications, beide Spiele, wirkt sofort) */
    OI_N
};
/* W291 ESC-REWORK: Gruppen statt Seiten (Namen und Reihenfolge wie die
 * Launcher-Grafikseiten). Je Gruppe Hauptzeilen und eingeklappte Feinregler
 * ("Erweitert"); darunter "Auf Original" (wo es Tabellen-Schluessel gibt) und
 * "Als Standard speichern". Die Schnellseite enthaelt nur Verknuepfungen auf
 * Zeilen anderer Gruppen (Ausnahme: Preset). VR nur bei VR, Debug nur mit
 * Alpha-Tools (esc_debug) oder aktivem Spass-Effekt. */
/* W633 ESC-SIMPLE (#164, Nutzer 30.11.): Standard ist ein schlankes Menue mit vier Gruppen hinter den bisherigen
 * (OG_S_*, Begriffe wie die Launcher-Seiten): Grafik (Preset + Vivid), Anzeige (Bildrate, Breitbild-Raender), Ton
 * (wie die Karte "Sound & volume") und Steuerung (Profil, Maus-Empfindlichkeit); VR bleibt sichtbar, solange VR laeuft.
 * Die Zeilen sind Verknuepfungen wie "Schnell" (Heimat in den bisherigen Gruppen). Alle bisherigen Gruppen samt
 * Feinreglern, Debug/Spass-Effekten und "Als Standard speichern" zeigt nur der versteckte Schalter esc_advanced=1. */
enum { OG_QUICK, OG_GAME, OG_DISP, OG_CKP, OG_WORLD, OG_FX, OG_COLOR, OG_TEX, OG_AUDIO, OG_MODERN, OG_VR, OG_DEBUG,
       OG_S_GEN, OG_S_GFX, OG_S_DISP, OG_S_AUDIO, OG_S_CTRL, OG_EXTRAS, OG_N };
/* W726: schlanke Gruppe "General" vor Grafik (nur mit Zeilen sichtbar); W787: Benachrichtigungen oben (beide Spiele), darunter
 * der Netz-Hinweis (nur LoC) */
#define OG_S_BEGIN OG_S_GEN
/* W666 SB-EXTRAS: Gruppe "Extras" (nur Steel Battalion, in beiden Ansichten, Heimat ihrer Zeilen; wie die Launcher-Seite) */
#define OG_S_END OG_EXTRAS /* schlanke Gruppen: OG_S_BEGIN .. OG_S_END - 1 */
#define OV_GRP_SIMPLE(g) ((g) >= OG_S_BEGIN && (g) < OG_S_END)
#define OG_NADV OG_S_BEGIN /* Gruppen der Ansicht esc_advanced=1 (Reihenfolge und Masse wie vor W633) */
#define OV_NPAGES OG_N
static const short kOgQuick[] = { OI_PRESET, OI_VIVID, OI_FPS, OI_WINMODE, OI_CHIDE, OI_SMON, OI_STEX }; /* W626: + Vivid */
static const short kOgGame[] = { OI_NETPANEL, OI_NETWARN, OI_LOBBYWIDGET, OI_ALLY, OI_ASSIST, OI_AUTOGEAR, OI_PROFILE, OI_MMODE, OI_MSENS, OI_STICKAIM, OI_STICKSENS, OI_NOTIFY, OI_CTRLLIGHT }; /* W789: Controller-Lampen-Anzeige ganz am Ende; + W424, W447, W453, W460; W546 (#136): Spiel-Optionen (Netz, Verbuendete) vor der Steuerung; W633: Profil; W787: Benachrichtigungen am Ende (Zeilen-Indizes der Test-Haken bleiben) */
static const short kOgGameA[] = { OI_SBCMOUSE, OI_MPAUSE, OI_SAVELOCK, OI_SLCOMMIT };
static const short kOgDisp[] = { OI_FPS, OI_WINMODE, OI_RES, OI_RTS, OI_MONQ, OI_MSHARP, OI_GCLOCK, OI_EDGE, OI_OVLSKIN, OI_OVLSCHEME }; /* + W564, W564b; W676; W683 */
static const short kOgDispA[] = { OI_EDGEW, OI_EDGES, OI_CPERSP, OI_CPANINI, OI_CWIDTH, OI_VRON }; /* Breitbild wie Launcher */
static const short kOgCkp[] = { OI_CHIDE, OI_MONVIEW, OI_SMON }; /* + W319 */
static const short kOgCkpA[] = { OI_GRAIN, OI_GLITCH, OI_LABEL, OI_RPLABEL, OI_RPLOGO, OI_WMMEDIA }; /* Korn/Stoerung unter Monitor-Effekt; + W290 */
static const short kOgWorld[] = { OI_SHADING, OI_SLIGHT, OI_SSHADOW, OI_VIEWD, OI_FOG, OI_SBLOOM, OI_SGLOW }; /* W626: Sichtweite (wie Launcher) */
static const short kOgWorldA[] = { OI_EXPO, OI_TONE, OI_WGAM, OI_WCON, OI_LWORLD, OI_LCKP, OI_CLIGHT, OI_CGLOW, OI_CSPILL,
                                   OI_BLOOM, OI_BTHR, OI_SHSUN, OI_MGLOW }; /* Schatten: Sammelregler ist die Einstellung (wie Launcher); W466; W588 */
static const short kOgFx[] = { OI_FXPRESET, OI_AA, OI_MSAA, OI_AASS, OI_SSAO, OI_WSHARP }; /* W592 */
static const short kOgFxA[] = { OI_FXSOFT, OI_FXEMB, OI_FXLIGHT, OI_FXLCKP, OI_FXIP, OI_RPFX }; /* + W299; W595: OI_FOCUS -> Modern */
static const short kOgColor[] = { OI_SLOOK };
static const short kOgColorA[] = { OI_CSAT, OI_CTEMP, OI_CLIFT, OI_CGAM, OI_CGAIN };
static const short kOgTex[] = { OI_STEX, OI_TEXINFO };
/* W303 AUDIO-VOLUME: Gruppe "Ton" (Launcher "Ton & Extras"); hinter Texturen, damit die Seitenleisten-
 * Indizes der Test-Hooks (MTAB2 = Anzeige) gleich bleiben. Lautstaerke ist neutral (kein Kolben). */
static const short kOgAudio[] = { OI_SOUND, OI_HRTF, OI_VOLM, OI_VOLMU, OI_VOLSFX, OI_VOLVOX }; /* W633: + Ton an, Kopfhoerer */
/* W580/W589 SB-FX: Gruppe "Modern (Experimental)" (nur Steel Battalion, in LoC ausgeblendet); hinter Ton und vor VR/Debug.
 * Die Seitenleisten-Indizes der Test-Hooks (MTAB2 = Anzeige) bleiben gleich; nur VR/Debug ruecken um 1 (kein Hook nutzt sie). */
/* W595: Sichtweite + Nebel-Ende + Sonne vorn; Original-Weichheit (world_focus, bisher Effekte > Erweitert) als Gegenstueck
 * zur Schaerfe der Modern-Optionen (Nutzer 29.11.). In LoC bleibt nur die Sichtweite (Arcade-Lobbys), Rest ausgeblendet. */
static const short kOgModern[] = { OI_VIEWFOG, OI_SUNAZ, OI_FOCUS, OI_MGLASS, OI_ANISO, OI_WAO, OI_FXGLOW,
                                   OI_FXPLIGHT, OI_SHQ, OI_WRAYS, OI_WHFOG, OI_FXHAZE, OI_WDETAIL };
static const short kOgModernA[] = { OI_SUNEL };
static const short kOgVr[] = { OI_VRPRESET, OI_VRREC, OI_VRSEAT, OI_VRFWD, OI_VRSCALE, OI_VRMIRROR };
static const short kOgVrA[] = { OI_VRIPD, OI_VRPREV, OI_VRRES, OI_VRHZ, OI_VRWORLD, OI_VRSHADE, OI_VRSHELL, OI_VRVIG };
static const short kOgDebug[] = { OI_VQASYNC, OI_ABCMP, OI_FXCMP }; /* W666: Spass-Effekte -> Extras */
static const short kOgExtras[] = { OI_XWIRE, OI_XLOOK, OI_XFLICK }; /* W666 SB-EXTRAS */
/* W633 ESC-SIMPLE: schlanke Gruppen (Verknuepfungen; Raender-Verlauf erscheint bei "Fade out" wie in Anzeige) */
static const short kOgSGen[] = { OI_NOTIFY, OI_CTRLLIGHT, OI_NETWARN }; /* W726: General; W787: Benachrichtigungen (beide Spiele) oben, W789: Controller-Lampen-Anzeige (beide), Netz-Hinweis (LoC) */
static const short kOgSGfx[] = { OI_PRESET, OI_VIVID, OI_MONQ, OI_MSHARP, OI_GCLOCK }; /* Nutzer 2.12.: Monitorbild (5 Stufen) + Sharp wie Launcher Graphics; W683: + Grain timing */
static const short kOgSDisp[] = { OI_FPS, OI_EDGE };
static const short kOgSDispA[] = { OI_EDGEW, OI_EDGES }; /* nur nach oben geholt (Fade out), nie als "Erweitert" */
static const short kOgSAudio[] = { OI_SOUND, OI_HRTF, OI_VOLM, OI_VOLMU, OI_VOLSFX, OI_VOLVOX };
static const short kOgSCtrl[] = { OI_PROFILE, OI_MSENS };
#define OG_ROWS(a) a, (int)(sizeof a / sizeof a[0])
typedef struct {
    const char *key, *log; /* Sprachschluessel, Logname */
    const short *main; int nmain;
    const short *adv; int nadv;
    int reset;             /* 1 = Zeile "Auf Original" (bzw. Schnell: alles, Debug: alles aus) */
} ov_grp_t;
static const ov_grp_t kOvGrp[OG_N] = {
    { "ovl.grp_quick", "Schnell", OG_ROWS(kOgQuick), NULL, 0, 1 },
    { "ovl.grp_game", "Spiel & Steuerung", OG_ROWS(kOgGame), OG_ROWS(kOgGameA), 0 },
    { "ovl.grp_display", "Anzeige", OG_ROWS(kOgDisp), OG_ROWS(kOgDispA), 1 },
    { "ovl.grp_cockpit", "Cockpit & Monitor", OG_ROWS(kOgCkp), OG_ROWS(kOgCkpA), 1 },
    { "ovl.grp_world", "Welt & Licht", OG_ROWS(kOgWorld), OG_ROWS(kOgWorldA), 1 },
    { "ovl.grp_fx", "Effekte", OG_ROWS(kOgFx), OG_ROWS(kOgFxA), 1 },
    { "ovl.grp_color", "Farbe", OG_ROWS(kOgColor), OG_ROWS(kOgColorA), 1 },
    { "ovl.grp_tex", "Texturen", OG_ROWS(kOgTex), NULL, 0, 1 },
    { "ovl.grp_audio", "Ton", OG_ROWS(kOgAudio), NULL, 0, 1 }, /* W303: "Auf Original" = alle 100 % */
    { "ovl.grp_modern", "Modern", OG_ROWS(kOgModern), OG_ROWS(kOgModernA), 1 }, /* W580/W589 */
    { "ovl.grp_vr", "VR", OG_ROWS(kOgVr), OG_ROWS(kOgVrA), 0 },
    { "ovl.grp_debug", "Debug", OG_ROWS(kOgDebug), NULL, 0, 1 },
    /* W633: Namen wie die Launcher-Seiten bzw. die Tonkarte (gemeinsame Sprachschluessel) */
    { "ovl.grp_general", "Allgemein (einfach)", OG_ROWS(kOgSGen), NULL, 0, 0 }, /* W726 */
    { "gui.page_graphics", "Grafik (einfach)", OG_ROWS(kOgSGfx), NULL, 0, 0 },
    { "gui.page_display", "Anzeige (einfach)", OG_ROWS(kOgSDisp), OG_ROWS(kOgSDispA), 0 },
    { "gui.audio_card", "Ton (einfach)", OG_ROWS(kOgSAudio), NULL, 0, 0 },
    { "gui.page_controls", "Steuerung (einfach)", OG_ROWS(kOgSCtrl), NULL, 0, 0 },
    { "ovl.grp_extras", "Extras", OG_ROWS(kOgExtras), NULL, 0, 1 }, /* W666: Zeile "Alles aus" */
};
static int g_ov_adv[OG_N];              /* W291: "Erweitert" je Gruppe aufgeklappt (Sitzung) */
#define OV_MAXROWS 40
static short g_ov_rv[OV_MAXROWS];       /* W291: sichtbare Zeilen der aktuellen Gruppe */
static int g_ov_nrv;
/* W183: Stufen der Render-Aufloesung (% der Runtime-Empfehlung) und Bildraten der Brille (0 = Runtime) */
static const int kOvVrRes[] = { 50, 60, 65, 70, 80, 85, 90, 100, 110, 120 };
static const int kOvVrHz[] = { 0, 72, 80, 90, 120 };
#define OV_NVRRES ((int)(sizeof kOvVrRes / sizeof kOvVrRes[0]))
#define OV_NVRHZ ((int)(sizeof kOvVrHz / sizeof kOvVrHz[0]))
static int g_ov_vr = -1;                /* W134: gewaehltes vr_enable (wirkt nach Neustart), -1 = noch nicht gelesen */
static int g_ov_vrprev = -1;            /* W134: gewaehlte Vorschau 0 sbs, 1 left, 2 right, 3 off (nach Neustart) */
extern int g_shfx_bypass; /* render_shfx.c: 1 = A/B "Original" */

static volatile LONG g_ov_open;         /* 1 = offen (UI-Thread schreibt) */
static volatile LONG g_ov_q[64];        /* Tasten-Ring UI -> Render */
static volatile LONG g_ov_qh, g_ov_qt;
static volatile LONG g_ov_swallow_k, g_ov_swallow_m; /* verschluckte Spiel-Tasten/Maustasten */
static volatile LONG g_ov_blocked_q;    /* gesperrte echte Tasten-Abfragen (key_down) */
static int g_ov_was_open;               /* Render-Thread: letzter gesehener Zustand */
static const char *volatile g_ov_why_req; /* W423: Grund der naechsten Oeffnung (Geraet/Tastenart, nie Eingabefolgen) */
static const char *g_ov_why = "-";       /* W423: Grund der letzten Oeffnung (F11-Bericht) */
const char *sb_ovl_open_why(void) { return g_ov_why; }
static int g_ov_sel;                    /* gewaehlte Zeile (Index in der Seite) */
static int g_ov_page;                   /* W121: 0 = Allgemein, 1 = Shader (W131: 2 = Shader 2) */
static int g_ov_rts = -1;               /* W121/2: gewaehlte Welt-Aufloesung (rt_scale, wirkt nach Neustart) */
static int g_ov_dyn = -1;               /* W148: gewaehlte Dynamik (rt_scale_dyn, wirkt sofort) */
static int g_ov_init;
static int g_ov_fps;                    /* gewaehlte Bildrate (0 = 30, sonst Bilder/s; bei auto die aufgeloeste Rate) */
static int g_ov_auto;                   /* W223: 1 = Monitor (auto) gewaehlt */
static int g_ov_fps_pend;               /* 1 = Wechsel am Present-Ende faellig */
static volatile LONG g_ov_mon_hz;       /* W309: letzte bekannte Rate des Spielmonitors (0 = unbekannt) */
static int g_ov_winmode;                /* Darstellung (nach Neustart) */
static int g_ov_mq0 = 0;                 /* W596: monitor_quality beim Start (Marke nach Neustart) */
static int g_ov_ss0 = 100;               /* W592: aa_ss beim Start (Marke "nach Neustart") */
static int g_ov_label0;                /* W153: hud_label_avoid beim Start ("*" bei Abweichung) */
static int g_ov_avail;                  /* HD-Paket: 1 = x2, 2 = x4 */
static int g_ov_dirty = 1;              /* Panel neu zeichnen */
static ULONGLONG g_ov_sl_arm;           /* W190: "Uebernehmen" scharf bis (zweites ENTER bestaetigt) */
/* ---- W188 GAME-MENU: Bildschirme ----
 * SC_SET = Einstellungen (W118-Seiten), SC_MENU = Spielmenue (erste Ebene),
 * SC_QUIT = Rueckfrage Beenden, SC_PAUSED = Pause-Taste, SC_FB* = Feedback. */
enum { SC_SET = 0, SC_MENU, SC_QUIT, SC_PAUSED, SC_FBKIND, SC_FBTEXT, SC_FBREVIEW, SC_PHOTO /* W195 */,
       SC_WELCOME /* W222: Alpha-Hinweis beim Start */, SC_GAMEQ /* W590: Return to main menu? */,
       SC_QUICK /* W590: Quick start */, SC_BOTS /* W668 Bot-Liste, W715 Bot-Panel */ };
/* breite Menue-Bildschirme (Hinweistexte) */
#define OV_MROWS 12 /* W668: hoechstens so viele Zeilen je Menue-Bildschirm (Bot-Liste) */
#define OV_WIDE(sc) (OV_IS_FB(sc) || (sc) == SC_WELCOME || (sc) == SC_GAMEQ || (sc) == SC_QUICK || (sc) == SC_BOTS)
#define OV_IS_FB(sc) ((sc) >= SC_FBKIND && (sc) <= SC_FBREVIEW)
enum { MI_CONTINUE = 0, MI_SETTINGS, MI_PHOTO, MI_FEEDBACK, MI_QUIT, MI_N };
/* W590 SB-QUICKSTART: kontextabhaengiger Eintrag vor "Beenden" (Mission: Return to main menu, Titel/Hauptmenue:
 * Quick start), sonst ausgeblendet. Zeile <-> Eintrag ueber ov_mi_at/ov_mi_row. */
#define MI_GAME 100
#define MI_BOTS 101                      /* W668: "Bots" (LoC System Link), vor dem Spiel-Eintrag */
static int g_ov_mgame;                   /* SBQ_CTX_* beim Oeffnen des Spielmenues */
static int g_ov_mbots;                   /* W668: Eintrag "Bots" sichtbar */
static int g_ov_mrow[MI_N + 2] = { MI_CONTINUE, MI_SETTINGS, MI_PHOTO, MI_FEEDBACK, MI_QUIT }; /* Zeile -> Eintrag */
static int g_ov_mrows = MI_N;
/* W668: Zeilen des Spielmenues aus den sichtbaren Eintraegen (feste Eintraege, optional Bots und Spiel, Beenden) */
static void ov_mrows_build(void)
{
    int i, n = 0;
    for (i = 0; i < MI_QUIT; i++) { g_ov_mrow[n++] = i; }
    if (g_ov_mbots) { g_ov_mrow[n++] = MI_BOTS; }
    if (g_ov_mgame) { g_ov_mrow[n++] = MI_GAME; }
    g_ov_mrow[n++] = MI_QUIT;
    g_ov_mrows = n;
}
static int ov_mi_at(int row)
{
    return row >= 0 && row < g_ov_mrows ? g_ov_mrow[row] : row;
}
static int ov_mi_row(int mi)
{
    int i;
    for (i = 0; i < g_ov_mrows; i++) {
        if (g_ov_mrow[i] == mi) { return i; }
    }
    return MI_CONTINUE;
}
/* W668 BOT-NEXT: Bot-Overlay (Bildschirm SC_BOTS, Modell loc_botui.c; W715: Panel s. ov_paint_bots) */
static int g_bt_from_menu;               /* 1 = aus dem Spielmenue geoeffnet (ESC fuehrt zurueck), 0 = Taste */
static volatile LONG g_bt_req_edit = -1;  /* W710: Eintrag, der beim Oeffnen aufgeklappt wird (A auf einer Bot-Zeile der Lobby) */
static volatile LONG g_bt_vk[4], g_bt_mod[4]; /* Tasten der Aktion "bot_menu" (Standard Umschalt+F6) */
static volatile LONG g_gg_vk[4], g_gg_mod[4]; /* W756 GRAIN-GIF: Tasten der Aktion "grain_gif" (Standard keine) */
/* interne Tasten im Ring (ueber dem VK-Bereich) */
#define OK_BTAB    0x1001  /* Umschalt+Tab / LB: Seite zurueck */
#define OK_PAUSE   0x1002  /* Pause-Taste (Belegung) */
#define OK_WUP     0x1003  /* Mausrad */
#define OK_WDN     0x1004
#define OK_PSTART  0x1005  /* Pad START */
#define OK_PHOTO   0x1006  /* W195: Foto-Taste (Belegung "photo") bei offenem Menue */
#define OK_PSHOT   0x1007  /* W195: Pad Y im Fotomodus = Foto aufnehmen */
#define OK_BOTS    0x1008  /* W668: Taste "bot_menu" bei offenem Menue (Bot-Overlay schliessen) */
#define OK_CHAR    0x20000 /* | Zeichen (UTF-16), Texteingabe */
#define OK_CLICK   0x40000000 /* | x << 15 | y (Backbuffer-Pixel) */
#define OV_MSG_TEST   (WM_APP + 0x1A8) /* TEST(W188): wp = interne Taste (UI-Thread schiebt sie in den Ring) */
#define OV_MSG_CLOSED (WM_APP + 0x1A9) /* W188: Overlay zu -> UI-Thread faengt die Maus wieder */
#define OV_MSG_OPENED (WM_APP + 0x1AA) /* W222: Overlay vom Render-Thread geoeffnet -> UI-Thread gibt Maus/Tasten frei */
static volatile LONG g_ov_welcome_on;    /* W222: Alpha-Hinweis offen (UI-Thread liest: beliebige Taste schliesst) */
static int g_ov_welcome_done;            /* W222: einmal je Programmstart (Render-Thread) */
static unsigned g_ov_welcome_f0;         /* W222: erstes Bild (Wartezeit auf die Profil-Belegung) */
static volatile LONG g_fb_bind_known;    /* W222: Feedback-Belegung aus dem Profil uebernommen */
static volatile LONG g_ov_notice_req;    /* W254: Hinweis angefordert (beliebiger Thread) */
static int g_ov_notice_on;               /* W254: Hinweis-Bildschirm zeigt g_ov_notice statt Alpha-Hinweis */
static char g_ov_notice[6][160];         /* W254: Zeilen (UTF-8, schon uebersetzt) */
static const char *g_ov_notice_tkey = "ovl.ra_title", *g_ov_notice_gkey = "ovl.ra_tag"; /* W272: Titel/Kennzeichen */
static int g_ov_scr = SC_SET;            /* Render-Thread */
static volatile LONG g_ov_req = -1;      /* UI-Thread: Bildschirm beim Oeffnen */
static volatile LONG g_ov_textmode;      /* 1 = Texteingabe (WM_CHAR ans Overlay) */
static int g_ov_msel;                    /* Auswahl in den Menue-Bildschirmen */
static volatile LONG g_ov_pause_vk[4] = { VK_PAUSE, 0, 0, 0 }; /* Pause-Tasten (Profil-Aktion "pause") */
static volatile LONG g_ov_pause_pad;     /* Pad-Tasten der Aktion "pause" (Bits IMAP_PAD_*) */
static volatile LONG g_ov_photo_vk[4] = { VK_F12, 0, 0, 0 }; /* W195: Foto-Tasten (Profil-Aktion "photo") */
static volatile LONG g_ov_photo_mod[4] = { 1, 0, 0, 0 };      /* W290: Zusatztasten je Foto-Taste (Bit 0 Shift, 1 Strg, 2 Alt); Standard Shift+F12 */
static volatile LONG g_ov_photo_pad;     /* W195: Pad-Tasten der Aktion "photo" */
/* W290 QUICK-SHOT: Tasten der Aktion "quick_shot" (Standard F12) und Ablauf des Schnell-Screenshots */
static volatile LONG g_ov_qs_vk[4] = { VK_F12, 0, 0, 0 };
static volatile LONG g_ov_qs_mod[4] = { 0, 0, 0, 0 };
static volatile LONG g_ov_qs_pad;        /* Pad-Tasten der Aktion "quick_shot" (bei offenem Fotomodus = Foto) */
static volatile LONG g_qs_req;           /* 1 = Schnell-Screenshot angefordert (Fenster/Hook/Test) */
enum { QS_IDLE, QS_FLAT, QS_PAUSE, QS_REC }; /* ISSUE-PHOTO: QS_REC = Tick-Aufzeichnung bei Bedarf (interp_fps=0) */
static int g_qs_state, g_qs_notes;
static unsigned g_qs_t0;                 /* Present-Nr. beim Start (Zeitgrenze Vollbild-Ansicht) */
static ULONGLONG g_qs_ms0;
/* W195 PHOTO-MODE: Foto-Panel (Bildschirm SC_PHOTO) */
static int g_ph_tab, g_ph_sel, g_ph_from_menu;
static volatile LONG g_ph_keys;          /* gehaltene Kamera-Tasten (Bits PK_*, UI-Thread) */
static volatile LONG g_ph_mdx, g_ph_mdy; /* Maus-Ziehen (Client-Pixel, aufsummiert, UI-Thread) */
static volatile LONG g_ph_drag;          /* 1 = Ziehen laeuft (Start ausserhalb des Panels) */
static LONG g_ph_lx, g_ph_ly;            /* letzte Zieh-Position (UI-Thread) */
static ULONGLONG g_ph_t;                 /* letzter Kamera-Schritt (ms) */
static int g_ph_last_shown;              /* zuletzt gemeldete Aufnahme (Status) */
static int g_ph_pad_rx, g_ph_pad_ry, g_ph_pad_lx, g_ph_pad_ly, g_ph_pad_tr; /* Pad-Achsen (Fotomodus) */
enum { PK_W = 1, PK_S = 2, PK_A = 4, PK_D = 8, PK_Q = 16, PK_E = 32, PK_J = 64, PK_L = 128, PK_I = 256, PK_K = 512 };
static unsigned g_ov_vframes;            /* Pausenbilder (Test-Hook-Takt laeuft in der Pause weiter) */
static wchar_t g_fb_text[161];
static wchar_t g_fb_high; /* W192: noch nicht vollstaendiges UTF-16-Paar */
static int g_fb_len, g_fb_kind, g_fb_have, g_fb_pending;
/* W211: UI publishes a request; only the render thread owns the package. */
static volatile LONG g_fb_hot_request;
static volatile LONG g_fb_vk[2][4] = {{ VK_F11, 0, 0, 0 }, { VK_F9, 0, 0, 0 }};
static int g_fb_hot, g_fb_capture, g_fb_clip_prompt;
/* W357 LOC-PAUSE-NET: Netzspiel (je Bild in ov_frame), Hinweis-Wunsch (1 Pause-Taste, 2 Fotomodus; auch vom
 * UI-Thread), Bild ohne Pause (Besitzer 1 = Feedback, 2 = Schnell-Screenshot). */
static volatile LONG g_pn_net, g_pn_hint;
static int g_pn_snap_owner;
static char g_pn_qs_name[160];
static void ov_close(const char *why); /* W357 */
static void ov_qs_net(unsigned n);     /* W357 */
static sb_fb_pkg_t g_fb_pkg;
/* Trefferflaechen (Backbuffer-Pixel, Render-Thread schreibt beim Zeichnen) */
static int g_hit_x0, g_hit_y0, g_hit_w, g_hit_h, g_hit_rows_y, g_hit_rowh, g_hit_nrows, g_hit_valx;
static int g_hit_tab_y0, g_hit_tab_y1, g_hit_tab_x[OV_NPAGES + 1];
static int g_hit_side_h, g_hit_rows_x0, g_hit_head_y1; /* W291: Seitenleiste (Eintragshoehe), Listenbeginn, Kopf (Zurueck) */
static volatile LONG g_ov_mx = -1, g_ov_my = -1, g_ov_mgen; /* letzte Mausposition (UI-Thread) */
static LONG g_ov_mgen_seen;
static unsigned g_pad_inject;            /* TEST(W188): Pad-Tasten fuer den naechsten Poll */
static wchar_t g_ov_status[96];
static ULONGLONG g_ov_status_until;
static char g_ov_save_path[600];

/* ---- Test-Hook (overlay_test) ---- */
typedef struct { unsigned at; int rel; int mi; int act; int vk; char txt[28]; } ov_step_t;
enum { OA_KEY, OA_SHOT, OA_FOCUS1, OA_FOCUS0, OA_LOG, OA_PHUDPOS, OA_TOAST, /* W467 TEST: Probe-Einblendung */
       OA_TKEY, OA_TXT, OA_MROW, OA_MTAB, OA_PAD, OA_STATE, /* W188 */
       OA_PEEK, /* W193: Taste "Menue ausblenden" druecken (vk 1) / loslassen (vk 0) */
       OA_PHOTO, OA_KDN, OA_KUP, OA_MDRAG, OA_CHAR, /* W192 OA_CHAR, W195: Foto-Taste, Taste halten/loslassen, Ziehen dx_dy */
       OA_QSHOT, /* W290: Schnell-Screenshot (Taste der Belegung bzw. mit Ansicht/Groesse direkt) */
       OA_MHOV, /* W197: Maus nur ueber Zeile N bewegen (VR-Zeiger) */
       OA_WMSG, /* W261: Fenster-Nachrichtenfolge Alt-Tab/Minimieren (vk = Art) */
       OA_CHECK, /* W291: Struktur-Selbsttest der ESC-Gruppen (Log "OVERLAY check:") */
       OA_NHUD, OA_NHUDPOS, /* W374: Netz-Overlay an/aus bzw. Ecke (wie F3 / Shift+F3) */
       OA_BOTS, /* W668: Bot-Overlay oeffnen/schliessen (wie bot_menu) */
       OA_GGIF, /* W756: Korn-GIF (Taste der Belegung als PostMessage, ohne Belegung direkt) */
       OA_BOTTRY, /* W736 TEST: Bot-Liste aendern wie das Panel (Staerke Bot 1 eine Stufe weiter), Ergebnis ins Log */
       OA_MODS, /* W559: Zusatztasten fuer den Tastenabgleich vorgeben (SHIFT1/SHIFT0) */
       OA_SCHEME, /* W564b TEST: Farbschema setzen (SCHEME=0..5) */
       OA_SKIN }; /* W564 TEST: Overlay-Stil setzen (SKIN=0|1|2, Bildbelege aller Skins in einem Lauf) */
static ov_step_t g_ov_steps[640]; /* W193: 96 -> 160 (Pause-Live-Belege); W631: -> 640 (100 Preset-Wechsel je Lauf) */
static int g_ov_nsteps, g_ov_step, g_ov_test_parsed;
static unsigned g_ov_mission_f[8];      /* Startbild der k-ten Mission (fuer mN / mK.N) */
static int g_ov_nmission, g_ov_in_mission;
static unsigned g_ov_prev_f;            /* Bild des letzten Schritts (fuer +N) */
static int g_ov_shot_due;
static unsigned g_ov_shot_n;

/* ---- D3D ---- */
static ID3D11VertexShader *ov_vs;
static ID3D11PixelShader *ov_ps;
static ID3D11InputLayout *ov_lay;
static ID3D11Buffer *ov_vb;
static ID3D11BlendState *ov_bs;
static ID3D11RasterizerState *ov_rs;
static ID3D11DepthStencilState *ov_ds;
static ovs_tex_t ov_tx;                  /* W461: Panel-Textur (overlay_style) */
#define ov_srv (ov_tx.srv)
#define ov_tw (ov_tx.w)
#define ov_th (ov_tx.h)
static int ov_state;                     /* 0 = noch nicht, 1 = bereit, -1 = gescheitert */
static sb_ovl_save_t ov_bbsave;          /* gesicherter BB-Bereich (W122: gemeinsame API) */

/* ---- GDI (W461: Zeichenflaeche + Hauptschrift aus overlay_style; f = Faktor g_ovf) ---- */
static ovs_canvas_t ov_cv = { .f = 1.0f };
#define ov_dc (ov_cv.dc)
#define ov_bits (ov_cv.bits)
#define ov_bw (ov_cv.w)
#define ov_bh (ov_cv.h)
#define ov_font_px (ov_cv.font_px)

/* ------------------------------------------------------------------ */
/* Hilfen                                                              */
/* ------------------------------------------------------------------ */
static void ov_status(const wchar_t *s)
{
    wcsncpy_s(g_ov_status, sizeof g_ov_status / sizeof g_ov_status[0], s, _TRUNCATE);
    g_ov_status_until = GetTickCount64() + 4000u;
    g_ov_dirty = 1;
}

/* W142: Schluessel-Text (UTF-8) nach wchar wandeln. */
static void ov_wkey(wchar_t *o, size_t cap, const char *key)
{
    sb_lang_w(key, o, (int)cap);
}

static void ov_wu8(wchar_t *o, size_t cap, const char *u8)
{
    if (!u8 || MultiByteToWideChar(CP_UTF8, 0, u8, -1, o, (int)cap) <= 0) {
        o[0] = 0;
    }
}

static void ov_status_key(const char *key)
{
    wchar_t b[96];
    ov_wkey(b, 96, key);
    ov_status(b);
}

/* W357: gesperrte Aktion im Netzspiel melden (beliebiger Thread; angezeigt im naechsten ov_frame) */
static void ov_pn_hint(int k)
{
    InterlockedExchange(&g_pn_hint, k);
}

static int ov_clamp(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* W592: Index des Tabellenwerts, der v am naechsten liegt (unbekannte cfg-Werte landen auf einer gueltigen Stufe) */
static int ov_idx_of(const int *tab, int n, int v)
{
    int k, best = 0, bd = 1 << 30;
    for (k = 0; k < n; k++) {
        int d = tab[k] > v ? tab[k] - v : v - tab[k];
        if (d < bd) { bd = d; best = k; }
    }
    return best;
}

/* ---- W416 LOC-ESC-MENU: Zeilen ohne Wirkung in Line of Contact ----
 * Grund je cfg-Schluessel in sb_ovl_loclock.h (gleiche Gruende wie der Launcher, W402). Gesperrte Zeilen sind
 * grau und nicht bedienbar (ov_enabled), zeigen "nur Steel Battalion" statt des Werts und den Grund in der
 * Hinweiszeile; Gruppen, in denen jede Zeile gesperrt ist, sind ausgeblendet. Werte bleiben unveraendert:
 * "Auf Original" und "Als Standard speichern" lassen gesperrte Schluessel aus. Steel Battalion: loc = 0, nichts. */
static const char *ov_oi_home(int i);

/* cfg-Schluessel der Zeile fuer die Sperre: erster Heimat-Schluessel; Sammel-, Aktions- und Info-Zeilen eigens */
static void ov_loc_key(int i, char *o, size_t cap)
{
    const char *h;
    size_t n;
    switch (i) {
    case OI_SLIGHT: h = "light_world"; break;
    case OI_SBLOOM: h = "bloom_strength"; break;
    case OI_SGLOW: h = "cockpit_glow"; break;
    case OI_SLOOK: h = "color_sat"; break;
    case OI_SLCOMMIT: h = "save_lock"; break;
    case OI_HD: case OI_HDSCALE: case OI_TEXINFO: h = "hd_textures"; break;
    case OI_VRREC: h = "vr_enable"; break;
    default: h = ov_oi_home(i); break;
    }
    n = strcspn(h, ",");
    if (n >= cap) { n = cap - 1; }
    memcpy(o, h, n);
    o[n] = 0;
}

static const char *ov_loc_lock_ex(int i, int loc, int wide)
{
    char k[40];
    if (!loc) { return NULL; }
    ov_loc_key(i, k, sizeof k);
    return sb_ovl_loc_lock(k, loc, wide);
}

static int ov_loc_wide(void)
{
    return g_cfg.loc_widescreen != 0; /* wie Launcher pergame_box_169: Bildformat 16:9 bzw. 720p */
}

/* Grund (Sprachschluessel) oder NULL = bedienbar */
static const char *ov_loc_lock(int i)
{
    return g_sba_loc ? ov_loc_lock_ex(i, 1, ov_loc_wide()) : NULL;
}

/* W440 LOC-LOBBY-MODES: Hinweis einer bedienbaren Zeile in LoC (Zielhilfe/Automatik nur in Arcade-Lobbys) oder NULL */
static const char *ov_loc_hint(int i)
{
    char k[40];
    if (!g_sba_loc) { return NULL; }
    ov_loc_key(i, k, sizeof k);
    return sb_ovl_loc_hint(k, 1);
}

/* Gruppe in LoC ohne jede wirksame Zeile? (Zeilen ohne Schluessel, z. B. Presets, zaehlen nicht) */
static int ov_grp_loc_hidden_ex(int g, int loc, int wide)
{
    const ov_grp_t *gp = &kOvGrp[g];
    int k, nl = 0;
    if (!loc || g == OG_QUICK || g == OG_DEBUG || OV_GRP_SIMPLE(g)) { return 0; } /* W633: schlanke Gruppen gelten in beiden Spielen */
    if (g == OG_EXTRAS) { return 1; } /* W666: Extras nur Steel Battalion */
    for (k = 0; k < gp->nmain + gp->nadv; k++) {
        int i = k < gp->nmain ? gp->main[k] : gp->adv[k - gp->nmain];
        char key[40];
        if (ov_loc_lock_ex(i, loc, wide)) { nl++; continue; }
        ov_loc_key(i, key, sizeof key);
        if (key[0]) { return 0; }
    }
    return nl > 0;
}

static int ov_row_avail(int i);
/* W291 ESC-REWORK: Gruppe sichtbar? VR nur bei VR (oder ausstehendem VR-Start),
 * Debug nur mit Alpha-Tools (Launcher -> esc_debug) oder solange ein
 * Spass-Effekt an ist (sonst waere er unsichtbar eingeschaltet). */
/* W633 ESC-SIMPLE: 1 = schlankes Menue (Standard), 0 = alle bisherigen Gruppen (esc_advanced=1) */
static int ov_simple(void)
{
    return !g_cfg.esc_advanced;
}

/* W666 SB-EXTRAS: Look der Zeile "Look" (0 Aus, 1 Vaporwave, 2 PS2, 3 Game Boy); fx_retro hat Vorrang (wie render_post.c) */
static int ov_xlook(void)
{
    return g_cfg.fx_retro > 0 ? (g_cfg.fx_retro >= 2 ? 3 : 2) : (g_cfg.fx_vaporwave ? 1 : 0);
}

static int ov_grp_vis(int g)
{
    if (g_sba_loc && g >= 0 && g < OG_N && ov_grp_loc_hidden_ex(g, 1, ov_loc_wide())) { return 0; } /* W416 */
    if (g == OG_VR) { return g_cfg.vr_enable || g_ov_vr == 1; } /* W633: auch im schlanken Menue (Brille auf, kein Launcher) */
    if (g == OG_EXTRAS) { /* W666: beide Ansichten (nur SB, s. oben); ohne verfuegbare Zeile (VR) unsichtbar */
    } else if (OV_GRP_SIMPLE(g)) { /* W633: schlanke Gruppen nur ohne esc_advanced */
        if (!ov_simple()) { return 0; }
    } else if (ov_simple()) {
        return 0; /* W633: bisherige Gruppen (auch Debug und Spass-Effekte) nur mit esc_advanced=1 */
    }
    if (g == OG_DEBUG) { return g_cfg.esc_debug; } /* W666: Spass-Effekte stehen in Extras (immer erreichbar) */
    if (g > OG_QUICK && g < OG_N) { /* W626: Gruppe ohne verfuegbare Zeile (nur ausgeblendete Feinregler) -> unsichtbar */
        const ov_grp_t *gp = &kOvGrp[g];
        int k, n = 0;
        for (k = 0; k < gp->nmain + gp->nadv; k++) { n += ov_row_avail(k < gp->nmain ? gp->main[k] : gp->adv[k - gp->nmain]); }
        if (!n) { return 0; }
    }
    return g >= 0 && g < OG_N;
}

/* W626 GFX-SIMPLE (Nutzer 30.11., #171): Das ESC-Menue zeigt nur, was der Launcher bietet. Die Feinregler ohne
 * Gegenstueck im Launcher (Gruppen Modern und Farbe, Licht-/Bloom-/Leuchten-/Nebel-Sammelregler, Welt-Feinregler,
 * SSAO, Nachschaerfen, Einzel-Effekte) sind ausgeblendet - Code, Heimat (OVERLAY check) und Werte bleiben, sichtbar
 * erst wieder, wenn diese Liste kuerzer wird. Gruppen ohne sichtbare Zeile verschwinden (ov_grp_vis).
 * W633: Seit dem schlanken Menue gilt die Liste nur dort; esc_advanced=1 (Tester) zeigt alle Feinregler wieder. */
static int ov_row_fine(int i)
{
    switch (i) {
    case OI_SLIGHT: case OI_FOG: case OI_SBLOOM: case OI_SGLOW:
    case OI_EXPO: case OI_TONE: case OI_WGAM: case OI_WCON: case OI_LWORLD: case OI_LCKP: case OI_CLIGHT: case OI_CGLOW:
    case OI_CSPILL: case OI_BLOOM: case OI_BTHR: case OI_SHSUN:
    case OI_SSAO: case OI_WSHARP: case OI_FXSOFT: case OI_FXEMB: case OI_FXLIGHT: case OI_FXLCKP: case OI_FXIP: case OI_RPFX:
    case OI_SLOOK: case OI_CSAT: case OI_CTEMP: case OI_CLIFT: case OI_CGAM: case OI_CGAIN:
    case OI_VIEWFOG: case OI_SUNAZ: case OI_SUNEL: case OI_FOCUS:
        return 1;
    default:
        return i >= OI_MGLASS && i <= OI_WDETAIL;
    }
}

/* W291: Zeile unter den gegebenen Umstaenden vorhanden (Controller-Zeile nur mit sbc_usb). */
static int ov_row_avail(int i)
{
    if (ov_row_fine(i) && ov_simple()) { return 0; } /* W626; W633: mit esc_advanced=1 wieder alle Feinregler */
    if (i == OI_NETPANEL || i == OI_NETWARN || i == OI_LOBBYWIDGET || i == OI_SHSUN || i == OI_MGLOW) { return g_sba_loc; } /* W447/W453/W460/W466/W588: nur in Line of Contact */
    if ((i >= OI_MGLASS && i <= OI_WDETAIL) || i == OI_VIEWFOG || i == OI_SUNAZ || i == OI_SUNEL) { return !g_sba_loc; } /* + W595 */ /* W580/W589: nur Steel Battalion (Gruppe in LoC ohnehin ausgeblendet) */
    return i != OI_SBCMOUSE || g_cfg.sbc_usb;
}

/* W296 PRESET-ORIG: Verlaufsbreite/Abdunklung stehen bei "Fade out" (edge_mode=2)
 * sichtbar direkt unter der Breitbild-Zeile (wie im Launcher), sonst gedimmt
 * unter "Erweitert". Heimat bleibt kOgDispA (OVERLAY check). */
static int ov_row_promoted(int i)
{
    return (i == OI_EDGEW || i == OI_EDGES) && g_cfg.edge_mode == 2;
}

/* W291: sichtbare Feinregler der Gruppe (W296: ohne die nach oben geholten) */
static int ov_grp_nadv(int g)
{
    int k, n = 0;
    for (k = 0; k < kOvGrp[g].nadv; k++) { n += ov_row_avail(kOvGrp[g].adv[k]) && !ov_row_promoted(kOvGrp[g].adv[k]); }
    return n;
}

/* W291: sichtbare Zeilen der aktuellen Gruppe neu aufbauen (billig, je Aufruf):
 * Hauptzeilen, "Erweitert" (+ Feinregler, wenn aufgeklappt), Aktionen. */
/* W633: erste sichtbare Gruppe (Rueckfall, wenn die gewaehlte verschwindet; schlank: Grafik, sonst Schnell) */
static int ov_grp_first(void)
{
    int g;
    for (g = 0; g < OG_N; g++) {
        if (ov_grp_vis(g)) { return g; }
    }
    return OG_QUICK;
}

static void ov_rows_build(void)
{
    static int s_page = -1;
    const ov_grp_t *gp;
    int k, n = 0, prev, simple_grp;
    if (g_ov_page < 0 || g_ov_page >= OG_N || !ov_grp_vis(g_ov_page)) { g_ov_page = ov_grp_first(); }
    simple_grp = OV_GRP_SIMPLE(g_ov_page); /* W633: ohne "Erweitert", "Auf Original" und "Als Standard speichern" */
    /* W296: gewaehlte Zeile derselben Gruppe merken (Verlauf erscheint/verschwindet mit "Fade out") */
    prev = (g_ov_page == s_page && g_ov_sel >= 0 && g_ov_sel < g_ov_nrv) ? g_ov_rv[g_ov_sel] : -1;
    s_page = g_ov_page;
    gp = &kOvGrp[g_ov_page];
    for (k = 0; k < gp->nmain && n < OV_MAXROWS; k++) {
        if (ov_row_avail(gp->main[k])) { g_ov_rv[n++] = gp->main[k]; }
        if (gp->main[k] == OI_EDGE && g_ov_page != OG_QUICK) { /* W296: Verlauf bei "Fade out" sichtbar */
            int j;
            for (j = 0; j < gp->nadv && n < OV_MAXROWS; j++) {
                if (ov_row_promoted(gp->adv[j]) && ov_row_avail(gp->adv[j])) { g_ov_rv[n++] = gp->adv[j]; }
            }
        }
    }
    if (!simple_grp && ov_grp_nadv(g_ov_page) > 0) {
        g_ov_rv[n++] = OI_ADV;
        if (g_ov_adv[g_ov_page]) {
            for (k = 0; k < gp->nadv && n < OV_MAXROWS; k++) {
                if (ov_row_avail(gp->adv[k]) && !ov_row_promoted(gp->adv[k])) { g_ov_rv[n++] = gp->adv[k]; }
            }
        }
    }
    if (gp->reset && n < OV_MAXROWS) { g_ov_rv[n++] = OI_RESET; }
    if (!ov_simple() && n < OV_MAXROWS) { g_ov_rv[n++] = OI_SAVE; } /* W633: schlank speichert beim Verlassen selbst */
    g_ov_nrv = n;
    if (prev >= 0 && (g_ov_sel >= n || g_ov_rv[g_ov_sel] != prev)) { /* W296: Auswahl folgt der Zeile */
        for (k = 0; k < n; k++) {
            if (g_ov_rv[k] == prev) { g_ov_sel = k; break; }
        }
    }
    if (g_ov_sel >= n) { g_ov_sel = n - 1; } /* zugeklappt oder Gruppe verschwunden (VR aus) */
}

static int ov_nrows(void)
{
    ov_rows_build();
    return g_ov_nrv;
}

static int ov_row(int k)
{
    ov_rows_build();
    return (k >= 0 && k < g_ov_nrv) ? g_ov_rv[k] : OI_SAVE;
}

/* W291: Zeile ist nur Information (nicht waehlbar) */
static int ov_row_info(int i)
{
    return i == OI_RES || i == OI_TEXINFO;
}

static int ov_hd_on(void)
{
    return g_cfg.remaster && g_cfg.hd_textures;
}

static int ov_hd_scale(void)
{
    return g_cfg.hd_scale == 2 ? 2 : 4;
}

/* ---- W633 ESC-SIMPLE: Ton, Kopfhoerer, Steuerungsprofil (gleiche Schluessel und Begriffe wie der Launcher) ----
 * Ton: Start mit Ton -> "Aus" schaltet sofort stumm (Mischer, g_au_user_mute) und speichert audio=0, damit der
 * naechste Start ganz ohne Ton laeuft; "An" hebt das auf. Start ohne Ton -> "An" wirkt nach Neustart.
 * Kopfhoerer und Profil wirken wie im Launcher erst beim naechsten Start (Ausgabegeraet bzw. Belegung entstehen beim
 * Start; ein Profilwechsel mitten im Spiel gaebe haengende Tasten/Gaenge). */
extern volatile long g_au_user_mute;     /* audio_mix.c */
static int g_ov_snd = -1, g_ov_snd0 = 1; /* gewaehlter Ton (-1 = noch nicht gelesen) / Ton beim Start */
static int g_ov_hrtf = -1;               /* gewaehlte Kopfhoerer (-1 = noch nicht gelesen) */
static char g_ov_prof[64];               /* gewaehltes Profil (nur gueltig mit g_ov_prof_set) */
static int g_ov_prof_set;

static void ov_snd_init(void)
{
    if (g_ov_snd >= 0) { return; }
    g_ov_snd0 = g_cfg.audio ? 1 : 0;
    g_ov_snd = g_ov_snd0;
    g_ov_hrtf = g_cfg.audio_hrtf ? 1 : 0;
}

static const char *ov_prof_cur(void)
{
    return g_ov_prof_set ? g_ov_prof : g_cfg.input_profile;
}

/* Profile wie der Launcher (lctrl_input_profiles: <Client>/profiles/*.ini) - hier CWD und Exe-Ordner wie
 * imap_profile_load -, dazu die auch ohne Datei ladbaren Namen; alphabetisch, ohne Doppelte. W636: keine eingebaute
 * Legacy-Belegung mehr (leer/"(Legacy)" ist schon beim cfg-Lesen default_full). */
static int ov_prof_list(char names[][64], int max)
{
    static const char *const kBuiltin[] = { "keyboard_default", "xbox_pad_default" }; /* imap_profile_builtin (ohne Datei) */
    char dirs[2][400], pat[440], exe[400], *sep;
    const char *cur = ov_prof_cur();
    int n = 0, d, i, j, have_cur = 0;
    WIN32_FIND_DATAA fd;
    strcpy_s(dirs[0], sizeof dirs[0], "profiles");
    dirs[1][0] = 0;
    if (GetModuleFileNameA(NULL, exe, sizeof exe) && ((sep = strrchr(exe, '\\')) != NULL || (sep = strrchr(exe, '/')) != NULL)) {
        *sep = 0;
        _snprintf_s(dirs[1], sizeof dirs[1], _TRUNCATE, "%s\\profiles", exe);
    }
    for (d = 0; d < 2; d++) {
        HANDLE h;
        if (!dirs[d][0]) { continue; }
        _snprintf_s(pat, sizeof pat, _TRUNCATE, "%s\\*.ini", dirs[d]);
        h = FindFirstFileA(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) { continue; }
        do {
            size_t len = strlen(fd.cFileName);
            int dup = 0;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || len <= 4 || len - 4 >= 64 || n >= max) { continue; }
            fd.cFileName[len - 4] = 0;
            for (j = 0; j < n; j++) { dup |= _stricmp(names[j], fd.cFileName) == 0; }
            if (!dup) { strcpy_s(names[n++], 64, fd.cFileName); }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    for (i = 0; i < (int)(sizeof kBuiltin / sizeof kBuiltin[0]) && n < max; i++) {
        int dup = 0;
        for (j = 0; j < n; j++) { dup |= _stricmp(names[j], kBuiltin[i]) == 0; }
        if (!dup) { strcpy_s(names[n++], 64, kBuiltin[i]); }
    }
    for (i = 0; i < n; i++) { have_cur |= _stricmp(names[i], cur) == 0; }
    if (!have_cur && n < max) { strcpy_s(names[n++], 64, cur); } /* unbekannter Wert bleibt waehlbar */
    for (i = 1; i < n; i++) { /* sortieren */
        for (j = i; j > 0 && _stricmp(names[j - 1], names[j]) > 0; j--) {
            char t[64];
            strcpy_s(t, sizeof t, names[j]);
            strcpy_s(names[j], 64, names[j - 1]);
            strcpy_s(names[j - 1], 64, t);
        }
    }
    return n;
}

/* Lesbarer Name wie im Launcher (ctrl_prof_disp, W632): mitgelieferte Profile uebersetzt, eigene "<Name> (own)",
 * leer = Standardprofil (W636), unbekannt roh. */
static void ov_prof_disp(const char *id, char *o, size_t cap)
{
    static const struct { const char *id, *key; } kN[] = {
        { "default_full", "gui.prof_n_default_full" },
        { "keyboard_default", "gui.prof_n_keyboard_default" },
        { "xbox_pad_default", "gui.prof_n_xbox_pad_default" },
    };
    int i;
    if (!id || !id[0]) { id = "default_full"; }
    for (i = 0; i < (int)(sizeof kN / sizeof kN[0]); i++) {
        if (_stricmp(id, kN[i].id) == 0) { strcpy_s(o, cap, LT(kN[i].key)); return; }
    }
    if (strncmp(id, "user_", 5) == 0 && id[5]) { _snprintf_s(o, cap, _TRUNCATE, LT("gui.prof_n_user"), id + 5); return; }
    strcpy_s(o, cap, id);
}

static void ov_prof_change(int dir)
{
    char names[40][64];
    int n = ov_prof_list(names, 40), k, k0 = 0;
    const char *cur = ov_prof_cur();
    char disp[160];
    if (n <= 1) { return; }
    for (k = 0; k < n; k++) {
        if (_stricmp(names[k], cur) == 0) { k0 = k; break; }
    }
    k = (k0 + (dir > 0 ? 1 : n - 1)) % n;
    strcpy_s(g_ov_prof, sizeof g_ov_prof, names[k]);
    g_ov_prof_set = _stricmp(g_ov_prof, g_cfg.input_profile) != 0;
    ov_prof_disp(names[k], disp, sizeof disp);
    HLOG_I("OVERLAY: input_profile -> %s (%s, %s, f=%u)", names[k], disp,
           g_ov_prof_set ? "nach Neustart" : "wie beim Start", g_present_no);
}

/* Zeile bedienbar? (gedimmte Zeilen ueberspringt die Auswahl nicht, aendern
 * sich aber nicht) */
static int ov_enabled(int i)
{
    if (ov_loc_lock(i)) { return 0; } /* W416: in LoC ohne Wirkung */
    switch (i) {
    case OI_GRAIN: case OI_GLITCH: return g_cfg.monitor_fx != 0;
    case OI_EDGEW: case OI_EDGES: return g_cfg.edge_mode == 2;
    case OI_MSENS: return 1;
    case OI_HD: return g_ov_avail != 0;
    case OI_HDSCALE: return g_ov_avail != 0 && ov_hd_on();
    case OI_RES: case OI_TEXINFO: return 0;
    case OI_STEX: return g_ov_avail != 0; /* W291: Texturen (Sammel) nur mit Paket */
    case OI_SLCOMMIT: return krnl_savelock_active(); /* W190: nur mit aktivem Schutz */
    case OI_XWIRE: case OI_XLOOK: return !g_cfg.vr_enable; /* W240: in VR gesperrt */
    case OI_XFLICK: return !g_cfg.vr_enable && g_cfg.fx_retro == 1; /* W666: nur beim PS2-Look */
    case OI_MSHARP: return !sb_monq_focus_fixed(g_cfg.monitor_quality); /* W676: Stufen 2..4 sind schon scharf (wie Launcher) */
    case OI_CHIDE: return !g_cfg.vr_enable; /* W268: in VR gesperrt (flache Leinwand statt Cockpit) */
    case OI_MONVIEW: return !g_cfg.vr_enable; /* W319: in VR gesperrt */
    case OI_FPS: return !(g_sba_loc && !g_cfg.loc_interp); /* W323: LoC ohne Zwischenbilder -> fest 20 Hz (Original) */
    case OI_VIVID: { /* W626: nicht bei Original (auch nicht bei Custom auf Basis Original) */
        int q = sb_gfx_preset_match();
        return sb_gp_col(q >= 0 ? q : sb_gfx_preset_base()) != SB_GP_ORIGINAL;
    }
    default: return 1;
    }
}

/* W121: Zeile wirkt gerade (Welt-Optionen nur mit Shading) - sonst gedimmt */
static int ov_effective(int i)
{
    if (ov_loc_lock(i)) { return 0; } /* W416 */
    switch (i) {
    case OI_FOG: case OI_WCON: case OI_WGAM: case OI_WSHARP: case OI_BLOOM:
    case OI_EXPO: case OI_TONE: case OI_BTHR: case OI_LWORLD: case OI_LCKP: return g_cfg.shading != 0;
    case OI_FOCUS: return g_cfg.shading != 0 && !g_cfg.monitor_sharp; /* W676: Sharp monitor image ueberstimmt den Regler */
    case OI_MSHARP: return g_cfg.shading != 0; /* W676: wie alle Monitor-Optionen nur mit Shading (W121) */
    case OI_GCLOCK: /* W683: nur mit Zwischenbildern (sonst ist jedes Bild ein Spielbild) und Korn (SB: Monitor-Effekt + Korn > 0) */
        return g_cfg.interp_fps != 0 && !(g_sba_loc && !g_cfg.loc_interp) &&
               (g_sba_loc || (g_cfg.monitor_fx != 0 && g_cfg.monitor_grain > 0));
    case OI_SHADOW: case OI_VQASYNC: return g_cfg.shading != 0; /* W131 */
    case OI_SLIGHT: case OI_SBLOOM: case OI_SSHADOW: return g_cfg.shading != 0; /* W291: Sammel wie die Einzelwerte */
    case OI_SHSOFT: case OI_SHSUN: return g_cfg.shading != 0 && g_cfg.shade_shadow != 0; /* W466: Sonne nur mit Schatten */
    case OI_SHQ: return g_cfg.shading != 0 && (g_cfg.shade_shadow != 0 || !g_cfg.shadow_hq); /* W589: Einschalten setzt shade_shadow mit */
    case OI_VIEWD: return sb_view_allowed(NULL); /* W595: LoC ausserhalb von Arcade-Lobbys gedimmt (LoC-Standard) */
    case OI_MGLOW: return shfx_cockpit_on(); /* W588: nur mit Cockpit-Leuchten (Enhanced/Vivid/eigene Werte), wie render_shfx */
    case OI_CPERSP: case OI_CPANINI: case OI_CWIDTH: return !g_cfg.vr_enable; /* W191/W235: nur Desktop, in VR ohne Wirkung (gedimmt) */
    case OI_RPFX: return g_cfg.cockpit_hide && !g_cfg.vr_enable && g_cfg.monitor_view <= 0; /* W299: wirkt nur in der Vollbild-Ansicht */
    case OI_CHIDE: return !g_cfg.vr_enable && g_cfg.monitor_view <= 0; /* W319: Monitoransicht hat Vorrang (gedimmt) */
    case OI_VOLM: case OI_VOLMU: case OI_VOLSFX: case OI_VOLVOX: case OI_HRTF: /* W633: ohne Ton gedimmt (bedienbar) */
        ov_snd_init();
        return g_ov_snd0 && g_ov_snd;
    default: return ov_enabled(i);
    }
}

static void ov_log_values(const char *why)
{
    HLOG_I("OVERLAY werte (%s): fps=%d shading=%d monitor_fx=%d grain=%d glitch=%d edge=%d/%d/%d "
           "maus=%s/%d hd=%d x%d darstellung=%d f=%u", why, g_cfg.interp_fps, g_cfg.shading,
           g_cfg.monitor_fx, g_cfg.monitor_grain, g_cfg.monitor_glitch, g_cfg.edge_mode,
           g_cfg.edge_fade_width, g_cfg.edge_fade_strength, g_cfg.mouse_mode ? "absolut" : "relativ",
           g_cfg.mouse_sens, ov_hd_on(), ov_hd_scale(), g_ov_winmode, g_present_no);
}

static void ov_log_shader(const char *why)
{
    HLOG_I("OVERLAY shader (%s): nebel=%d kontrast=%d gamma=%d schaerfe=%d bloom=%d glow=%d spill=%d "
           "licht=%d vergleich=%s belichtung=%d tonemap=%d bloom_schwelle=%d licht_welt=%d licht_cockpit=%d "
           "rt_scale=%d randunschaerfe=%d f=%u", why, g_cfg.world_fog, g_cfg.world_contrast, g_cfg.world_gamma,
           g_cfg.world_sharpen, g_cfg.bloom_strength, g_cfg.cockpit_glow, g_cfg.cockpit_spill,
           g_cfg.cockpit_light, g_shfx_bypass ? "original" : "optionen", g_cfg.world_exposure, g_cfg.tonemap,
           g_cfg.bloom_threshold, g_cfg.light_world, g_cfg.light_cockpit, g_ov_rts >= 0 ? g_ov_rts : g_cfg.rt_scale,
           g_cfg.world_focus, g_present_no);
}

/* W131 SHADER-OPT2: eigene Zeile (OVERLAY shader bleibt unveraendert) */
static void ov_log_shader2(const char *why)
{
    int pm = shfx_preset_match();
    HLOG_I("OVERLAY shader2 (%s): preset=%s aa=%d ssao=%d saettigung=%d temperatur=%d lift=%d farbgamma=%d gain=%d "
           "schatten=%d schatten_weich=%d visq_async=%d f=%u", why, shfx_preset_name(pm), g_cfg.aa_mode, g_cfg.ssao,
           g_cfg.color_sat, g_cfg.color_temp, g_cfg.color_lift, g_cfg.color_gamma, g_cfg.color_gain,
           g_cfg.shade_shadow, g_cfg.shadow_soft, g_cfg.vis_query_async, g_present_no);
}

/* W133 REM-FX: eigene Zeile (OVERLAY werte/shader/shader2 bleiben unveraendert) */
static void ov_log_fx(const char *why)
{
    HLOG_I("OVERLAY effekte (%s): preset=%d soft=%d glut=%d licht=%d licht_cockpit=%d interp=%d vergleich=%s f=%u", why,
           fxr_preset_match(), g_cfg.fx_soft, g_cfg.fx_embers, g_cfg.fx_light, g_cfg.fx_light_cockpit, g_cfg.fx_interp,
           g_fxr_bypass ? "original" : "optionen", g_present_no);
}

/* ------------------------------------------------------------------ */
/* Werte aendern (Render-Thread)                                       */
/* ------------------------------------------------------------------ */
static void ov_hd_apply(int on, int scale, const char *why)
{
    int r = sb_rem_live_set(on, scale);
    if (r < 0) {
        ov_status_key("ovl.st_hd_none");
        HLOG_W("OVERLAY: HD %s x%d nicht moeglich (kein Paket) f=%u", on ? "an" : "aus", scale, g_present_no);
        return;
    }
    sb_tex_relive_all(); /* Texturen neu hochladen (Original bzw. Ersatz) */
    HLOG_I("OVERLAY: %s HD-Texturen %s x%d (Textur-Cache neu, f=%u)", why, on ? "an" : "aus", scale,
           g_present_no);
    ov_status_key(on ? (scale == 2 ? "ovl.st_hd2" : "ovl.st_hd4") : "ovl.st_hd_off");
}

/* W190 SAVE-LOCK: "Geschuetzte Aenderungen uebernehmen" - erstes ENTER macht
 * scharf (Hinweis), zweites innerhalb von 4 s uebernimmt (alter Stand wird
 * vorher unter <hdd>\_backup\savelock-<zeit>\ gesichert). */
static void ov_sl_commit(void)
{
    ULONGLONG now = GetTickCount64();
    int rc;
    if (ov_loc_lock(OI_SLCOMMIT)) { return; } /* W416: Spielstandschutz gilt nur fuer SB (Grund in der Hinweiszeile) */
    if (!krnl_savelock_active()) {
        ov_status_key("ovl.st_sl_none");
        return;
    }
    if (!g_ov_sl_arm || now > g_ov_sl_arm) {
        g_ov_sl_arm = now + 4000u;
        ov_status_key("ovl.st_sl_confirm");
        return;
    }
    g_ov_sl_arm = 0;
    rc = krnl_savelock_commit();
    HLOG_I("OVERLAY: Spielstaende uebernehmen -> %d (f=%u)", rc, g_present_no);
    ov_status_key(rc == 0 ? "ovl.st_sl_done" : rc == 1 ? "ovl.st_sl_busy" : "ovl.st_sl_cfail");
}

/* ---- W291 ESC-REWORK: Sammelregler --------------------------------------
 * Setzen nur vorhandene Schluessel gemeinsam (kein neuer Render-Pfad, kein
 * neuer Schluessel). Anzeige = Stufe, deren Werte exakt passen, sonst
 * "Benutzerdefiniert"; von dort springt der erste Druck aufs Original. */
typedef struct {
    const char *log;            /* Logname (OVERLAY: sammel <log> -> <stufe>) */
    int nk;
    const char *key[5];         /* cfg-Schluessel (Log, EXP-Zustand) */
    int *f[5];
    int ns;
    short v[6][5];
    const char *lbl[6];         /* Sprachschluessel je Stufe; NULL = "<erster Wert> %" */
    int orig;                   /* Stufe des Originals */
} ov_sum_t;
enum { SM_LIGHT, SM_SHADOW, SM_BLOOM, SM_GLOW, SM_LOOK, SM_N };
static const ov_sum_t kOvSum[SM_N] = {
    { "licht", 2, { "light_world", "light_cockpit" }, { &g_cfg.light_world, &g_cfg.light_cockpit }, 5,
      { { 60, 60 }, { 80, 80 }, { 100, 100 }, { 120, 120 }, { 140, 140 } }, { NULL, NULL, "ovl.v_orig", NULL, NULL }, 2 },
    { "schatten", 2, { "shade_shadow", "shadow_soft" }, { &g_cfg.shade_shadow, &g_cfg.shadow_soft }, 3,
      { { 0, 0 }, { 1, 0 }, { 1, 1 } }, { "ovl.v_offorig", "ovl.v_hard", "ovl.v_softsh" }, 0 },
    { "bloom", 2, { "bloom_strength", "bloom_threshold" }, { &g_cfg.bloom_strength, &g_cfg.bloom_threshold }, 3,
      { { 0, 0 }, { 100, 0 }, { 120, 20 } }, { "ovl.v_off", "ovl.v_orig", "ovl.v_look_strong" }, 1 },
    { "cockpit_leuchten", 2, { "cockpit_glow", "cockpit_spill" }, { &g_cfg.cockpit_glow, &g_cfg.cockpit_spill }, 3,
      { { 0, 0 }, { 30, 20 }, { 60, 40 } }, { "ovl.v_offorig", "ovl.v_look_subtle", "ovl.v_look_strong" }, 0 },
    { "look", 5, { "color_sat", "color_temp", "color_lift", "color_gamma", "color_gain" },
      { &g_cfg.color_sat, &g_cfg.color_temp, &g_cfg.color_lift, &g_cfg.color_gamma, &g_cfg.color_gain }, 6,
      { { 100, 0, 0, 100, 100 }, { 105, 0, 0, 100, 103 }, { 115, 10, 0, 100, 110 }, { 105, 30, 0, 100, 100 },
        { 95, -30, 0, 100, 100 }, { 90, 10, -5, 95, 110 } },
      { "ovl.v_orig", "ovl.v_look_subtle", "ovl.v_look_strong", "ovl.v_look_warm", "ovl.v_look_cold",
        "ovl.v_look_cinema" }, 0 },
};
/* Launcher kMonFx: Original, nur Korn, nur Stoerung (Korn %, Stoerung %); Stufe 3 = Aus (monitor_fx 0) */
static const int kOvMonFx[3][2] = { { 100, 100 }, { 100, 0 }, { 0, 100 } };

static int ov_sum_idx(int i)
{
    switch (i) {
    case OI_SLIGHT: return SM_LIGHT;
    case OI_SSHADOW: return SM_SHADOW;
    case OI_SBLOOM: return SM_BLOOM;
    case OI_SGLOW: return SM_GLOW;
    case OI_SLOOK: return SM_LOOK;
    default: return -1;
    }
}

static int ov_sum_match(int sm)
{
    const ov_sum_t *m = &kOvSum[sm];
    int q, k;
    for (q = 0; q < m->ns; q++) {
        for (k = 0; k < m->nk && *m->f[k] == m->v[q][k]; k++) {}
        if (k == m->nk) { return q; }
    }
    return -1;
}

static void ov_sum_change(int sm, int dir)
{
    const ov_sum_t *m = &kOvSum[sm];
    int q0 = ov_sum_match(sm), q, k;
    q = q0 < 0 ? (sm == SM_SHADOW && g_sba_loc ? 1 : m->orig) : ov_clamp(q0 + dir, 0, m->ns - 1); /* W471: LoC-Original = Hart */
    if (q == q0) { return; }
    for (k = 0; k < m->nk; k++) {
        if (*m->f[k] != m->v[q][k]) {
            *m->f[k] = m->v[q][k];
            HLOG_I("OVERLAY: %s -> %d (f=%u)", m->key[k], *m->f[k], g_present_no);
        }
    }
    HLOG_I("OVERLAY: sammel %s -> %d (f=%u)", m->log, q, g_present_no);
}

/* Monitor-Effekt: 0 Original, 1 nur Korn, 2 nur Stoerung, 3 Aus, -1 Zwischenwerte, -2 Altpfad A/B */
static int ov_mon_stage(void)
{
    int q;
    if (g_cfg.monitor_fx == 0) { return 3; }
    if (g_cfg.monitor_fx != 1) { return -2; }
    for (q = 0; q < 3; q++) {
        if (g_cfg.monitor_grain == kOvMonFx[q][0] && g_cfg.monitor_glitch == kOvMonFx[q][1]) { return q; }
    }
    return -1;
}

static void ov_mon_change(int dir)
{
    int q0 = ov_mon_stage(), q = q0 < 0 ? 0 : ov_clamp(q0 + dir, 0, 3);
    if (q == q0) { return; }
    g_cfg.monitor_fx = q == 3 ? 0 : 1;
    HLOG_I("OVERLAY: monitor_fx -> %d (f=%u)", g_cfg.monitor_fx, g_present_no);
    if (q < 3) { /* Aus laesst Korn/Stoerung stehen (wie Launcher W252) */
        g_cfg.monitor_grain = kOvMonFx[q][0];
        g_cfg.monitor_glitch = kOvMonFx[q][1];
        HLOG_I("OVERLAY: monitor_grain -> %d (f=%u)", g_cfg.monitor_grain, g_present_no);
        HLOG_I("OVERLAY: monitor_glitch -> %d (f=%u)", g_cfg.monitor_glitch, g_present_no);
    }
    HLOG_I("OVERLAY: sammel monitor -> %d (f=%u)", q, g_present_no);
}

/* Texturen: 0 Original, 1 HD 2x, 2 HD 4x (nur vorhandene Stufen, g_ov_avail Bit 0 = x2, Bit 1 = x4) */
static int ov_tex_stage(void)
{
    return !ov_hd_on() ? 0 : (ov_hd_scale() == 2 ? 1 : 2);
}

static void ov_tex_change(int dir)
{
    int q = ov_tex_stage();
    for (;;) {
        q += dir;
        if (q < 0 || q > 2) { return; }
        if (q == 0 || (g_ov_avail & (q == 1 ? 1 : 2))) { break; }
    }
    ov_hd_apply(q != 0, q == 1 ? 2 : (q == 2 ? 4 : ov_hd_scale()), "Texturen:");
    HLOG_I("OVERLAY: sammel texturen -> %d (f=%u)", q, g_present_no);
}

/* ---- W291: "Auf Original" je Gruppe / "Zurueck zum Original" (Schnell) ----
 * Nur Tabellen-Schluessel aus sb_origflag.h (wie Launcher lorig_reset und die
 * Umschalttaste). Packs, Bildrate, Fenster, Steuerung, VR bleiben. Wirkt live,
 * gespeichert wird erst mit "Als Standard speichern". */
static const struct { const char *key; unsigned char og; } kOvKeyGrp[] = {
    { "edge_mode", OG_DISP }, { "edge_fade_width", OG_DISP }, { "edge_fade_strength", OG_DISP },
    { "cockpit_hide", OG_CKP }, { "monitor_view", OG_CKP }, { "monitor_fx", OG_CKP }, { "monitor_grain", OG_CKP }, { "monitor_glitch", OG_CKP },
    { "cockpit_persp", OG_DISP }, { "cockpit_panini", OG_DISP }, { "cockpit_width", OG_DISP },
    { "hud_label_avoid", OG_CKP }, { "replay_label", OG_CKP }, { "replay_logo", OG_CKP },
    { "shading", OG_WORLD }, { "world_fog", OG_WORLD }, { "world_contrast", OG_WORLD }, { "world_gamma", OG_WORLD },
    { "bloom_strength", OG_WORLD }, { "cockpit_glow", OG_WORLD }, { "cockpit_spill", OG_WORLD },
    { "cockpit_light", OG_WORLD }, { "world_exposure", OG_WORLD }, { "tonemap", OG_WORLD },
    { "bloom_threshold", OG_WORLD }, { "light_world", OG_WORLD }, { "light_cockpit", OG_WORLD },
    { "shade_shadow", OG_WORLD }, { "shadow_soft", OG_WORLD }, { "shadow_sun", OG_WORLD }, /* W471 */
    { "loc_menu_glow", OG_WORLD }, /* W588 */
    { "fx_soft", OG_FX }, { "fx_embers", OG_FX }, { "fx_light", OG_FX }, { "fx_light_cockpit", OG_FX },
    { "fx_interp", OG_FX }, { "aa_mode", OG_FX }, { "aa_msaa", OG_FX }, { "aa_ss", OG_FX }, { "monitor_quality", OG_DISP }, /* W596 */ { "monitor_sharp", OG_DISP }, /* W676 */ { "monitor_grain_clock", OG_DISP }, /* W683 */ { "ssao", OG_FX }, { "world_sharpen", OG_FX },
    { "color_sat", OG_COLOR }, { "color_temp", OG_COLOR }, { "color_lift", OG_COLOR }, { "color_gamma", OG_COLOR },
    { "color_gain", OG_COLOR },
    { "hd_textures", OG_TEX },
    { "monitor_glass", OG_MODERN }, { "tex_aniso", OG_MODERN }, { "world_ao", OG_MODERN }, /* W595: monitor_quality nur OG_DISP (W596) */
    { "view_dist", OG_WORLD }, { "view_fog", OG_MODERN }, /* W626: Sichtweite in Welt & Licht */ { "sun_azim", OG_MODERN }, { "sun_elev", OG_MODERN }, /* W595 */
    { "world_focus", OG_MODERN }, /* W595: Original-Weichheit (vorher Effekte) */
    { "fx_glow", OG_MODERN }, { "fx_plight", OG_MODERN }, { "shadow_hq", OG_MODERN }, { "world_rays", OG_MODERN },
    { "world_hfog", OG_MODERN }, { "fx_haze", OG_MODERN }, { "world_detail", OG_MODERN }, /* W580/W589 */
    { "fx_wireframe", OG_EXTRAS }, { "fx_vaporwave", OG_EXTRAS }, /* W666 */
    { "fx_retro", OG_EXTRAS }, { "fx_retro_flicker", OG_EXTRAS }, /* W666 */
};
static int g_ov_undo;                    /* 1 = "Zurueck zum Original" lief, Zeile heisst "Rueckgaengig" */
static int g_ov_usnap[SB_OF_NKEY], g_ov_usnap_rem, g_ov_usnap_hd;
static int g_ov_usnap_rpfx; /* W299: replay_fx_live (kein Tabellen-Schluessel) */

static int ov_key_grp(const char *key)
{
    int k;
    for (k = 0; k < (int)(sizeof kOvKeyGrp / sizeof kOvKeyGrp[0]); k++) {
        if (strcmp(kOvKeyGrp[k].key, key) == 0) { return kOvKeyGrp[k].og; }
    }
    return -1;
}

static void ov_reset(int og)
{
    int i, n = 0, hd = 0;
    if (og == OG_QUICK) { /* Schnappschuss fuer "Rueckgaengig" */
        for (i = 0; i < SB_OF_NKEY; i++) {
            int *p = sb_ov_field(kSbOrigFlag[i].key);
            g_ov_usnap[i] = p ? *p : sb_of_orig(i, g_sba_loc);
        }
        g_ov_usnap_rem = g_cfg.remaster;
        g_ov_usnap_hd = g_cfg.hd_textures;
        g_ov_usnap_rpfx = g_cfg.replay_fx_live;
    }
    if ((og == OG_QUICK || og == OG_FX) && g_cfg.replay_fx_live &&
        !sb_ovl_loc_lock("replay_fx_live", g_sba_loc, ov_loc_wide())) { /* W299: Replay-Filter live ist nicht original; W416: LoC laesst ihn */
        g_cfg.replay_fx_live = 0;
        HLOG_I("OVERLAY: replay_fx_live -> 0 (f=%u)", g_present_no);
        n++;
    }
    for (i = 0; i < SB_OF_NKEY; i++) {
        const char *k = kSbOrigFlag[i].key;
        int *p;
        if (og != OG_QUICK && ov_key_grp(k) != og) { continue; }
        if (sb_ovl_loc_lock(k, g_sba_loc, ov_loc_wide())) { continue; } /* W416: in LoC gesperrt -> Wert bleibt */
        if (sb_ovl_loc_keep169(k, g_sba_loc, ov_loc_wide())) { continue; } /* W629: 16:9-Raender bleiben (wie Launcher) */
        if (strcmp(k, "hd_textures") == 0) { hd = 1; continue; }
        p = sb_ov_field(k);
        if (p && *p != sb_of_orig(i, g_sba_loc)) { /* W471: LoC-Original mit den Schatten des Spiels */
            *p = sb_of_orig(i, g_sba_loc);
            HLOG_I("OVERLAY: %s -> %d (f=%u)", k, *p, g_present_no);
            n++;
        }
    }
    if (hd && ov_hd_on()) {
        if (g_ov_avail) { ov_hd_apply(0, ov_hd_scale(), "Original:"); }
        else { g_cfg.hd_textures = 0; }
        n++;
    }
    if (og == OG_AUDIO) { /* W303: Lautstaerke (nicht in kSbOrigFlag, neutral) -> 100 % */
        int *vp[4] = { &g_cfg.volume_master, &g_cfg.volume_music, &g_cfg.volume_sfx, &g_cfg.volume_voice };
        for (i = 0; i < 4; i++) {
            if (*vp[i] != 100) { *vp[i] = 100; n++; }
        }
    }
    if (og == OG_QUICK || og == OG_DEBUG) { /* Vergleich (B) gehoert zum Debug */
        g_shfx_bypass = 0;
        g_fxr_bypass = 0;
    }
    sb_render_pause_dirty();
    HLOG_I("OVERLAY: auf Original (%s): %d Werte (f=%u)", kOvGrp[og].log, n, g_present_no);
    if (og == OG_QUICK) { g_ov_undo = 1; }
    ov_status_key(og == OG_QUICK ? "ovl.st_reset_all" : (og == OG_DEBUG || og == OG_EXTRAS) ? "ovl.st_alloff" : "ovl.st_reset_grp");
}

static void ov_undo(void)
{
    int i, hd_want = (g_ov_usnap_rem && g_ov_usnap_hd) ? 1 : 0;
    for (i = 0; i < SB_OF_NKEY; i++) {
        int *p;
        if (strcmp(kSbOrigFlag[i].key, "hd_textures") == 0) { continue; }
        p = sb_ov_field(kSbOrigFlag[i].key);
        if (p) { *p = g_ov_usnap[i]; }
    }
    if (hd_want && !ov_hd_on() && g_ov_avail) { ov_hd_apply(1, ov_hd_scale(), "Rueckgaengig:"); }
    g_cfg.remaster = g_ov_usnap_rem;
    g_cfg.hd_textures = g_ov_usnap_hd;
    g_cfg.replay_fx_live = g_ov_usnap_rpfx; /* W299 */
    g_ov_undo = 0;
    sb_render_pause_dirty();
    HLOG_I("OVERLAY: Rueckgaengig (eigene Werte zurueck, f=%u)", g_present_no);
    ov_status_key("ovl.st_undo");
}

/* W223 FPS-RATES: Auswahl fuer cfg/Preset-Erkennung (auto = SB_FPS_AUTO). */
static int ov_fps_sel(void)
{
    return g_ov_auto ? SB_FPS_AUTO : g_ov_fps;
}

/* W223: Wiederholrate des Monitors mit dem Spielfenster (0 = unbekannt). */
static int ov_monitor_hz(void)
{
    HWND h = sb_render_hwnd();
    int hz = sb_fps_monitor_hz(h ? MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY) : NULL);
    InterlockedExchange(&g_ov_mon_hz, hz); /* W309: Kennzeichen in der Anzeige */
    return hz;
}

/* W309 FPS-MONITOR: Rate des Spielmonitors aus sb_winmode_tick (feste Rate,
 * Monitorwechsel); nur gemerkt fuer das Kennzeichen in der Anzeige. */
void sb_ovl_monitor_hz(int hz)
{
    InterlockedExchange(&g_ov_mon_hz, hz);
}

static void ov_change(int i, int dir)
{
    int k;
    if (!ov_enabled(i)) { return; } /* W416: Grund einer LoC-Sperre steht in der Hinweiszeile (gewaehlte Zeile) */
    switch (i) {
    case OI_FPS: { /* W223 FPS-RATES: Monitor (auto), 30, 60 ... 240; W309: nur bis zur Monitorrate */
        SbFpsItem fl[SB_FPS_LIST_MAX];
        int hz0 = ov_monitor_hz(), nl = sb_fps_list(hz0, ov_fps_sel(), fl, SB_FPS_LIST_MAX);
        int k0 = sb_fps_list_idx(fl, nl, ov_fps_sel());
        if (k0 < 0) { /* alter Sonderwert (z. B. aus der cfg): naechster Listenwert darueber */
            for (k0 = 1; k0 < nl - 1 && fl[k0].v < g_ov_fps; k0++) {}
        }
        k = ov_clamp(k0 + dir, 0, nl - 1);
        if (k == k0) { return; }
        if (fl[k].v == SB_FPS_AUTO) {
            int hz = ov_monitor_hz();
            g_ov_auto = 1;
            g_ov_fps = sb_fps_auto_from_hz(hz);
            HLOG_I("OVERLAY: Bildrate auto -> %d (Monitor %d Hz, f=%u)", g_ov_fps, hz, g_present_no);
        } else {
            g_ov_auto = 0;
            g_ov_fps = fl[k].v;
        }
        g_ov_fps_pend = 1;
        HLOG_I("OVERLAY: Bildrate -> %d (interp_fps, f=%u)", g_ov_fps ? g_ov_fps : 30, g_present_no);
        /* W309: Statuszeile nennt, warum ein Wert ruckeln kann (ueber Monitor / kein Teiler) */
        ov_status_key((fl[k].flags & SB_FPS_F_ABOVE) ? "ovl.st_fps_above" :
                      (fl[k].flags & SB_FPS_F_JUDDER) ? "ovl.st_fps_judder" : "ovl.st_fps");
        break;
    }
    case OI_SHADING:
        g_cfg.shading = !g_cfg.shading;
        HLOG_I("OVERLAY: shading -> %d (f=%u)", g_cfg.shading, g_present_no);
        break;
    case OI_MFX:
        g_cfg.monitor_fx = g_cfg.monitor_fx ? 0 : 1;
        HLOG_I("OVERLAY: monitor_fx -> %d (f=%u)", g_cfg.monitor_fx, g_present_no);
        break;
    case OI_GRAIN:
        g_cfg.monitor_grain = ov_clamp(g_cfg.monitor_grain + dir * 10, 0, 100);
        HLOG_I("OVERLAY: monitor_grain -> %d (f=%u)", g_cfg.monitor_grain, g_present_no);
        break;
    case OI_GLITCH:
        g_cfg.monitor_glitch = ov_clamp(g_cfg.monitor_glitch + dir * 10, 0, 100);
        HLOG_I("OVERLAY: monitor_glitch -> %d (f=%u)", g_cfg.monitor_glitch, g_present_no);
        break;
    case OI_EDGE:
        g_cfg.edge_mode = (g_cfg.edge_mode + (dir > 0 ? 1 : 2)) % 3;
        HLOG_I("OVERLAY: edge_mode -> %d (f=%u)", g_cfg.edge_mode, g_present_no);
        break;
    case OI_EDGEW:
        g_cfg.edge_fade_width = ov_clamp(g_cfg.edge_fade_width + dir * 2, 0, 50);
        HLOG_I("OVERLAY: edge_fade_width -> %d (f=%u)", g_cfg.edge_fade_width, g_present_no);
        break;
    case OI_EDGES:
        g_cfg.edge_fade_strength = ov_clamp(g_cfg.edge_fade_strength + dir * 10, 0, 100);
        HLOG_I("OVERLAY: edge_fade_strength -> %d (f=%u)", g_cfg.edge_fade_strength, g_present_no);
        break;
    case OI_MMODE:
        g_cfg.mouse_mode = !g_cfg.mouse_mode;
        HLOG_I("OVERLAY: mouse_mode -> %s (f=%u)", g_cfg.mouse_mode ? "absolute" : "relative", g_present_no);
        break;
    case OI_MSENS:
        g_cfg.mouse_sens = ov_clamp(g_cfg.mouse_sens + dir, 1, 16);
        HLOG_I("OVERLAY: mouse_sens -> %d (f=%u)", g_cfg.mouse_sens, g_present_no);
        break;
    case OI_ASSIST: /* W236: 3 Stufen, wirkt sofort (Hook liest g_cfg je Poll) */
        g_cfg.aim_assist = (g_cfg.aim_assist + (dir > 0 ? 1 : 2)) % 3;
        HLOG_I("OVERLAY: aim_assist -> %d (f=%u)", g_cfg.aim_assist, g_present_no);
        ov_status_key(g_cfg.aim_assist == 2 ? "ovl.st_assist2" :
                      g_cfg.aim_assist == 1 ? "ovl.st_assist1" : "ovl.st_assist0");
        break;
    case OI_AUTOGEAR: /* W218 */
        g_cfg.auto_gear = !g_cfg.auto_gear;
        HLOG_I("OVERLAY: auto_gear -> %d (f=%u)", g_cfg.auto_gear, g_present_no);
        break;
    case OI_MGLOW: /* W588: Menue-Leuchten an/aus, wirkt sofort (render_shfx liest g_cfg je Bild); Enhanced/Vivid verlangen an */
        g_cfg.loc_menu_glow = !g_cfg.loc_menu_glow;
        HLOG_I("OVERLAY: loc_menu_glow -> %d (f=%u)", g_cfg.loc_menu_glow, g_present_no);
        break;
    case OI_SHSUN: /* W466: Sonnen-/Schattenkontrast 0..200 %, wirkt sofort (Shader-Konstante je Draw) */
        g_cfg.shadow_sun = ov_clamp(g_cfg.shadow_sun + dir * 10, 0, 200);
        HLOG_I("OVERLAY: shadow_sun -> %d (f=%u)", g_cfg.shadow_sun, g_present_no);
        break;
    /* ---- W580/W589 SB-FX: Gruppe "Modern (Experimental)", alles wirkt sofort; monitor_quality hat seine Heimat in OI_MONQ (W596, Anzeige) ---- */
    case OI_MGLASS:
        g_cfg.monitor_glass = ov_clamp(g_cfg.monitor_glass + dir * 10, 0, 100);
        HLOG_I("OVERLAY: monitor_glass -> %d (f=%u)", g_cfg.monitor_glass, g_present_no);
        break;
    case OI_ANISO: { /* 0 -> 2 -> 4 -> 8 -> 16 (0 = Original) */
        static const int st[5] = { 0, 2, 4, 8, 16 };
        int s = 0;
        while (s < 4 && st[s] < g_cfg.tex_aniso) { s++; }
        g_cfg.tex_aniso = st[ov_clamp(s + dir, 0, 4)];
        HLOG_I("OVERLAY: tex_aniso -> %d (f=%u)", g_cfg.tex_aniso, g_present_no);
        break;
    }
    case OI_WAO:
        g_cfg.world_ao = ov_clamp(g_cfg.world_ao + dir * 20, 0, 200);
        HLOG_I("OVERLAY: world_ao -> %d (f=%u)", g_cfg.world_ao, g_present_no);
        break;
    case OI_FXGLOW:
        g_cfg.fx_glow = ov_clamp(g_cfg.fx_glow + dir * 20, 0, 200);
        HLOG_I("OVERLAY: fx_glow -> %d (f=%u)", g_cfg.fx_glow, g_present_no);
        break;
    case OI_FXPLIGHT:
        g_cfg.fx_plight = ov_clamp(g_cfg.fx_plight + dir * 20, 0, 200);
        HLOG_I("OVERLAY: fx_plight -> %d (f=%u)", g_cfg.fx_plight, g_present_no);
        break;
    case OI_SHQ:
        g_cfg.shadow_hq = !g_cfg.shadow_hq;
        if (g_cfg.shadow_hq && !g_cfg.shade_shadow) { /* wirkt nur mit Spielschatten */
            g_cfg.shade_shadow = 1;
            HLOG_I("OVERLAY: shade_shadow -> 1 (fuer shadow_hq, f=%u)", g_present_no);
        }
        HLOG_I("OVERLAY: shadow_hq -> %d (f=%u)", g_cfg.shadow_hq, g_present_no);
        if (g_cfg.shadow_hq && !g_cfg.shading) { ov_status_key("ovl.st_shq"); }
        break;
    case OI_WRAYS:
        g_cfg.world_rays = ov_clamp(g_cfg.world_rays + dir * 20, 0, 200);
        HLOG_I("OVERLAY: world_rays -> %d (f=%u)", g_cfg.world_rays, g_present_no);
        break;
    case OI_VIEWD: { /* W595: 100 % (Original) .. Maximum je Spiel in 5er-Schritten, wirkt sofort */
        const char *why = NULL;
        g_cfg.view_dist = ov_clamp(g_cfg.view_dist + dir * 5, 100, sb_view_max_pct());
        HLOG_I("OVERLAY: view_dist -> %d (f=%u)", g_cfg.view_dist, g_present_no);
        if (!sb_view_allowed(&why) && why) { ov_status_key(why); }
        break;
    }
    case OI_VIEWFOG: /* W595: Auto (0) <-> 30..200 % der Sichtweite */
        if (g_cfg.view_fog <= 0) { g_cfg.view_fog = dir > 0 ? 30 : 0; }
        else if (g_cfg.view_fog <= 30 && dir < 0) { g_cfg.view_fog = 0; }
        else { g_cfg.view_fog = ov_clamp(g_cfg.view_fog + dir * 10, 30, 200); }
        HLOG_I("OVERLAY: view_fog -> %d (f=%u)", g_cfg.view_fog, g_present_no);
        break;
    case OI_SUNAZ:
        g_cfg.sun_azim = ov_clamp(g_cfg.sun_azim + dir * 15, -180, 180);
        HLOG_I("OVERLAY: sun_azim -> %d (f=%u)", g_cfg.sun_azim, g_present_no);
        break;
    case OI_SUNEL:
        g_cfg.sun_elev = ov_clamp(g_cfg.sun_elev + dir * 10, 50, 150);
        HLOG_I("OVERLAY: sun_elev -> %d (f=%u)", g_cfg.sun_elev, g_present_no);
        break;
    case OI_WHFOG:
        g_cfg.world_hfog = ov_clamp(g_cfg.world_hfog + dir * 20, 0, 200);
        HLOG_I("OVERLAY: world_hfog -> %d (f=%u)", g_cfg.world_hfog, g_present_no);
        break;
    case OI_FXHAZE:
        g_cfg.fx_haze = ov_clamp(g_cfg.fx_haze + dir * 20, 0, 200);
        HLOG_I("OVERLAY: fx_haze -> %d (f=%u)", g_cfg.fx_haze, g_present_no);
        break;
    case OI_WDETAIL:
        g_cfg.world_detail = ov_clamp(g_cfg.world_detail + dir * 20, 0, 200);
        HLOG_I("OVERLAY: world_detail -> %d (f=%u)", g_cfg.world_detail, g_present_no);
        break;
    case OI_NETPANEL: /* W453: Lobby-Infopanel, wirkt sofort (Panel liest g_cfg je Abtastung); dauerhaft ueber "Als Standard speichern" */
        g_cfg.loc_net_panel = !g_cfg.loc_net_panel;
        HLOG_I("OVERLAY: loc_net_panel -> %d (f=%u)", g_cfg.loc_net_panel, g_present_no);
        break;
    case OI_OVLSCHEME: /* W564b: Farbschema, wirkt sofort (Auto folgt der Menuefarbe des Spiels) */
        g_cfg.overlay_scheme = (ovs_scheme_clamp(g_cfg.overlay_scheme) + (dir < 0 ? OVS_SCHEME_AUTO : 1)) % (OVS_SCHEME_AUTO + 1);
        ovs_theme_sync();
        HLOG_I("OVERLAY: overlay_scheme -> %d (f=%u)", g_cfg.overlay_scheme, g_present_no);
        break;
    case OI_OVLSKIN: /* W564: Overlay-Stil, wirkt sofort (ovs_theme_sync); dauerhaft ueber "Als Standard speichern" */
        g_cfg.overlay_skin = (ovs_skin_clamp(g_cfg.overlay_skin) + (dir < 0 ? OVS_SKIN_N - 1 : 1)) % OVS_SKIN_N;
        ovs_theme_sync();
        HLOG_I("OVERLAY: overlay_skin -> %d (f=%u)", g_cfg.overlay_skin, g_present_no);
        break;
    case OI_NOTIFY: /* W787: Benachrichtigungen Aus/Nur Warnungen/Alle, wirkt sofort (notify liest g_cfg je Bild); schlank beim Verlassen gespeichert */
        g_cfg.notify_level = (ov_clamp(g_cfg.notify_level, 0, NF_LEVEL_N - 1) + (dir < 0 ? NF_LEVEL_N - 1 : 1)) % NF_LEVEL_N;
        HLOG_I("OVERLAY: notify_level -> %d (f=%u)", g_cfg.notify_level, g_present_no);
        break;
    case OI_CTRLLIGHT: /* W789: Controller-Lampen-Anzeige, wirkt sofort (ctrl_light liest g_cfg je Bild); schlank beim Verlassen gespeichert */
        g_cfg.ctrl_light_overlay = !g_cfg.ctrl_light_overlay;
        HLOG_I("OVERLAY: ctrl_light_overlay -> %d (f=%u)", g_cfg.ctrl_light_overlay, g_present_no);
        break;
    case OI_NETWARN: /* W726: Netz-Hinweis, wirkt sofort (Abtastung liest g_cfg); schlank beim Verlassen gespeichert */
        g_cfg.loc_net_warn = !g_cfg.loc_net_warn;
        HLOG_I("OVERLAY: loc_net_warn -> %d (f=%u)", g_cfg.loc_net_warn, g_present_no);
        break;
    case OI_LOBBYWIDGET: /* W460: Widget offene Lobbys, wirkt sofort (Widget liest g_cfg je Abtastung) */
        g_cfg.loc_lobby_widget = !g_cfg.loc_lobby_widget;
        HLOG_I("OVERLAY: loc_lobby_widget -> %d (f=%u)", g_cfg.loc_lobby_widget, g_present_no);
        break;
    case OI_ALLY: /* W424: Einstellung gilt je Mission ab ihrem ersten Bild (laufende Mission bleibt wie gestartet) */
        g_cfg.sb_allied_squads = !g_cfg.sb_allied_squads;
        HLOG_I("OVERLAY: sb_allied_squads -> %d (ab naechster Mission, f=%u)", g_cfg.sb_allied_squads, g_present_no);
        ov_status_key("ovl.st_ally");
        break;
    case OI_STICKAIM: /* W271: wirkt sofort (Hook liest g_cfg je Poll) */
        g_cfg.stick_aim = !g_cfg.stick_aim;
        HLOG_I("OVERLAY: stick_aim -> %s (f=%u)", g_cfg.stick_aim ? "relative" : "position", g_present_no);
        ov_status_key(g_cfg.stick_aim ? "ovl.st_stick1" : "ovl.st_stick0");
        break;
    case OI_STICKSENS: /* W271 */
        g_cfg.stick_aim_sens = ov_clamp(g_cfg.stick_aim_sens + dir, 1, 16);
        HLOG_I("OVERLAY: stick_aim_sens -> %d (f=%u)", g_cfg.stick_aim_sens, g_present_no);
        break;
    case OI_SBCMOUSE: /* W128: wirkt sofort (Hook liest g_cfg je Poll) */
        g_cfg.sbc_mouse_off = !g_cfg.sbc_mouse_off;
        HLOG_I("OVERLAY: sbc_mouse_off -> %d (f=%u)", g_cfg.sbc_mouse_off, g_present_no);
        break;
    case OI_HD:
        ov_hd_apply(!ov_hd_on(), ov_hd_scale(), "Schalter:");
        break;
    case OI_HDSCALE:
        if (!(g_ov_avail & (ov_hd_scale() == 4 ? 1 : 2))) {
            ov_status_key("ovl.st_hd_stage");
            return;
        }
        ov_hd_apply(1, ov_hd_scale() == 4 ? 2 : 4, "Stufe:");
        break;
    case OI_FOG: { /* Original 100 / Reduziert 50 / Aus 0 (Zwischenwerte von Hand bleiben bis zum Wechsel) */
        static const int fv[3] = { 100, 50, 0 };
        int q = g_cfg.world_fog >= 75 ? 0 : (g_cfg.world_fog >= 25 ? 1 : 2);
        q = ov_clamp(q + dir, 0, 2);
        if (fv[q] == g_cfg.world_fog) { return; }
        g_cfg.world_fog = fv[q];
        HLOG_I("OVERLAY: world_fog -> %d (f=%u)", g_cfg.world_fog, g_present_no);
        break;
    }
    case OI_WCON:
        g_cfg.world_contrast = ov_clamp(g_cfg.world_contrast + dir * 10, 50, 200);
        HLOG_I("OVERLAY: world_contrast -> %d (f=%u)", g_cfg.world_contrast, g_present_no);
        break;
    case OI_WGAM:
        g_cfg.world_gamma = ov_clamp(g_cfg.world_gamma + dir * 10, 50, 200);
        HLOG_I("OVERLAY: world_gamma -> %d (f=%u)", g_cfg.world_gamma, g_present_no);
        break;
    case OI_WSHARP:
        g_cfg.world_sharpen = ov_clamp(g_cfg.world_sharpen + dir * 10, 0, 100);
        HLOG_I("OVERLAY: world_sharpen -> %d (f=%u)", g_cfg.world_sharpen, g_present_no);
        break;
    case OI_BLOOM:
        g_cfg.bloom_strength = ov_clamp(g_cfg.bloom_strength + dir * 10, 0, 200);
        HLOG_I("OVERLAY: bloom_strength -> %d (f=%u)", g_cfg.bloom_strength, g_present_no);
        break;
    case OI_CGLOW:
        g_cfg.cockpit_glow = ov_clamp(g_cfg.cockpit_glow + dir * 10, 0, 100);
        HLOG_I("OVERLAY: cockpit_glow -> %d (f=%u)", g_cfg.cockpit_glow, g_present_no);
        break;
    case OI_CSPILL:
        g_cfg.cockpit_spill = ov_clamp(g_cfg.cockpit_spill + dir * 10, 0, 100);
        HLOG_I("OVERLAY: cockpit_spill -> %d (f=%u)", g_cfg.cockpit_spill, g_present_no);
        break;
    case OI_CLIGHT:
        g_cfg.cockpit_light = ov_clamp(g_cfg.cockpit_light + dir * 10, 30, 100);
        HLOG_I("OVERLAY: cockpit_light -> %d (f=%u)", g_cfg.cockpit_light, g_present_no);
        break;
    case OI_EXPO: { /* Belichtung in Viertel-Blenden-Naehe: 25..400 % */
        static const int ev[] = { 25, 35, 50, 60, 70, 80, 90, 100, 110, 125, 150, 175, 200, 250, 300, 400 };
        int q, nq = (int)(sizeof ev / sizeof ev[0]);
        for (q = 0; q < nq - 1 && ev[q] < g_cfg.world_exposure; q++) {}
        q = ov_clamp(q + dir, 0, nq - 1);
        if (ev[q] == g_cfg.world_exposure) { return; }
        g_cfg.world_exposure = ev[q];
        HLOG_I("OVERLAY: world_exposure -> %d (f=%u)", g_cfg.world_exposure, g_present_no);
        break;
    }
    case OI_TONE:
        g_cfg.tonemap = (g_cfg.tonemap + (dir > 0 ? 1 : 2)) % 3;
        HLOG_I("OVERLAY: tonemap -> %d (f=%u)", g_cfg.tonemap, g_present_no);
        break;
    case OI_BTHR:
        g_cfg.bloom_threshold = ov_clamp(g_cfg.bloom_threshold + dir * 10, 0, 90);
        HLOG_I("OVERLAY: bloom_threshold -> %d (f=%u)", g_cfg.bloom_threshold, g_present_no);
        break;
    case OI_LWORLD:
        g_cfg.light_world = ov_clamp(g_cfg.light_world + dir * 10, 0, 200);
        HLOG_I("OVERLAY: light_world -> %d (f=%u)", g_cfg.light_world, g_present_no);
        break;
    case OI_FOCUS:
        g_cfg.world_focus = ov_clamp(g_cfg.world_focus + dir * 10, 0, 200); /* W595: > 100 = weicher als das Original */
        HLOG_I("OVERLAY: world_focus -> %d (f=%u)", g_cfg.world_focus, g_present_no);
        break;
    case OI_LCKP:
        g_cfg.light_cockpit = ov_clamp(g_cfg.light_cockpit + dir * 10, 0, 200);
        HLOG_I("OVERLAY: light_cockpit -> %d (f=%u)", g_cfg.light_cockpit, g_present_no);
        break;
    case OI_RTS: { /* W148: Auto-dyn, Auto-fest, 1..4 (Skala wirkt nach Neustart, dyn sofort) */
        static const int rv[6] = { -2, 0, 1, 2, 3, 4 }; /* -2 = Auto (dynamisch) */
        int q, cur;
        if (g_ov_rts < 0) { g_ov_rts = g_cfg.rt_scale; }
        if (g_ov_dyn < 0) { g_ov_dyn = g_cfg.rt_scale_dyn ? 1 : 0; }
        cur = g_ov_dyn ? -2 : g_ov_rts;
        for (q = 0; q < 6 && rv[q] != cur; q++) {}
        if (q >= 6) { q = 0; }
        q = ov_clamp(q + dir, 0, 5);
        if (rv[q] < 0) { /* Auto (dynamisch): dyn sofort, Skala 1 -> auto */
            g_ov_dyn = 1;
            g_cfg.rt_scale_dyn = 1;
            if (g_ov_rts == 1) { g_ov_rts = 0; }
        } else {
            g_ov_dyn = 0;
            g_cfg.rt_scale_dyn = 0;
            g_ov_rts = rv[q];
        }
        HLOG_I("OVERLAY: rt_scale -> %d dyn=%d (Skala wirkt nach Neustart, f=%u)", g_ov_rts, g_ov_dyn, g_present_no);
        ov_status_key("ovl.st_rt");
        break;
    }
    case OI_PRESET: { /* W131, W173 LAUNCHER-P4; W626 GFX-SIMPLE: Original -> Enhanced -> Remastered (wie der Launcher;
                       * Vivid bleibt, wie er war; Bildrate, Aufloesung und Texturen gehoeren nicht zum Preset) */
        int m = sb_gfx_preset_match(), c0 = m >= 0 ? m : sb_gfx_preset_base(), q = sb_gp_col(c0), c;
        int viv = (c0 & SB_GP_V) != 0, mq_was = g_cfg.monitor_quality;
        if (m >= 0) { q = ov_clamp(q + dir, 0, SB_GP_NPRE - 1); } /* Custom: erster Druck setzt die Basis (wie "Zuruecksetzen") */
        c = q == SB_GP_ORIGINAL ? q : (q | (viv ? SB_GP_V : 0));
        if (c == m) { return; }
        sb_gfx_preset_apply(c);
        ov_status_key(g_cfg.monitor_quality != mq_was ? "ovl.st_preset_mq" : /* W664: Preset aendert die Monitorstufe -> sagen */
                      q == SB_GP_REMASTERED ? (g_sba_loc ? "ovl.st_remastered_loc" : "ovl.st_remastered") :
                      (g_cfg.aa_ss != g_ov_ss0 || g_cfg.monitor_quality != g_ov_mq0) ? "ovl.st_preset_rs" : /* W631 */
                      q == SB_GP_ENHANCED ? "ovl.st_enhanced" : "ovl.st_original");
        HLOG_I("OVERLAY: preset -> %s%s (f=%u)", shfx_preset_name(q), (c & SB_GP_V) ? "+vivid" : "", g_present_no);
        HLOG_I("OVERLAY: edge (preset): mode=%d breite=%d staerke=%d", g_cfg.edge_mode, g_cfg.edge_fade_width,
               g_cfg.edge_fade_strength); /* W266 */
        ov_log_shader2("preset");
        ov_log_fx("preset");
        break;
    }
    case OI_VIVID: { /* W626: Vivid an/aus (nicht bei Original) */
        int m = sb_gfx_preset_match(), c0 = m >= 0 ? m : sb_gfx_preset_base(), on = (c0 & SB_GP_V) == 0;
        if (sb_gp_col(c0) == SB_GP_ORIGINAL || !sb_gfx_vivid_set(on)) { return; }
        ov_status_key(on ? "ovl.st_vivid" : "ovl.st_vivid_off");
        HLOG_I("OVERLAY: vivid -> %d (f=%u)", on, g_present_no);
        ov_log_shader2("vivid");
        break;
    }
    case OI_AA: { /* W592: 0 aus, 1 FXAA Endbild, 2 FXAA Welt, 3 beides, 4 SMAA Endbild, 6 SMAA + FXAA Welt */
        static const int kAa[6] = { 0, 1, 2, 3, 4, 6 };
        int q = ov_idx_of(kAa, 6, g_cfg.aa_mode);
        g_cfg.aa_mode = kAa[(q + (dir > 0 ? 1 : 5)) % 6];
        HLOG_I("OVERLAY: aa_mode -> %d (f=%u)", g_cfg.aa_mode, g_present_no);
        break;
    }
    case OI_MSAA: { /* W592: wirkt sofort */
        static const int kMs[4] = { 0, 2, 4, 8 };
        int q = ov_idx_of(kMs, 4, g_cfg.aa_msaa);
        g_cfg.aa_msaa = kMs[(q + (dir > 0 ? 1 : 3)) % 4];
        HLOG_I("OVERLAY: aa_msaa -> %d (f=%u)", g_cfg.aa_msaa, g_present_no);
        break;
    }
    case OI_AASS: { /* W592: Renderziele werden beim Neuanlegen (Neustart) in der Groesse angepasst */
        static const int kSs[3] = { 100, 150, 200 };
        int q = ov_idx_of(kSs, 3, g_cfg.aa_ss);
        g_cfg.aa_ss = kSs[(q + (dir > 0 ? 1 : 2)) % 3];
        HLOG_I("OVERLAY: aa_ss -> %d (wirkt nach Neustart, f=%u)", g_cfg.aa_ss, g_present_no);
        break;
    }
    case OI_MONQ: { /* W596: 0 Original, 1 hochaufgeloest, 2 + scharf, 3 + Bildroehre, 4 klare Bildroehre (W646, nur SB);
                     * gilt nach Neustart (render_monq.c) */
        g_cfg.monitor_quality = ov_clamp(g_cfg.monitor_quality + dir, 0, SB_MONQ_MAX /* W664: beide Spiele bis Clear CRT */);
        HLOG_I("OVERLAY: monitor_quality -> %d (wirkt nach Neustart, f=%u)", g_cfg.monitor_quality, g_present_no);
        ov_status_key("ovl.st_monq"); /* W596 */
        break;
    }
    case OI_SSAO:
        g_cfg.ssao = ov_clamp(g_cfg.ssao + dir * 10, 0, 100);
        HLOG_I("OVERLAY: ssao -> %d (BB-Tiefe %s, f=%u)", g_cfg.ssao, g_bb_dsrv ? "da" : "fehlt: nach Neustart", g_present_no);
        if (g_cfg.ssao > 0 && !g_bb_dsrv) { ov_status_key("ovl.st_ssao"); }
        break;
    case OI_CSAT:
        g_cfg.color_sat = ov_clamp(g_cfg.color_sat + dir * 5, 0, 200);
        HLOG_I("OVERLAY: color_sat -> %d (f=%u)", g_cfg.color_sat, g_present_no);
        break;
    case OI_CTEMP:
        g_cfg.color_temp = ov_clamp(g_cfg.color_temp + dir * 10, -100, 100);
        HLOG_I("OVERLAY: color_temp -> %d (f=%u)", g_cfg.color_temp, g_present_no);
        break;
    case OI_CLIFT:
        g_cfg.color_lift = ov_clamp(g_cfg.color_lift + dir * 5, -50, 50);
        HLOG_I("OVERLAY: color_lift -> %d (f=%u)", g_cfg.color_lift, g_present_no);
        break;
    case OI_CGAM:
        g_cfg.color_gamma = ov_clamp(g_cfg.color_gamma + dir * 5, 50, 200);
        HLOG_I("OVERLAY: color_gamma -> %d (f=%u)", g_cfg.color_gamma, g_present_no);
        break;
    case OI_CGAIN:
        g_cfg.color_gain = ov_clamp(g_cfg.color_gain + dir * 5, 50, 200);
        HLOG_I("OVERLAY: color_gain -> %d (f=%u)", g_cfg.color_gain, g_present_no);
        break;
    case OI_SHADOW: /* W127 Schattenpuffer: wirkt ab dem naechsten Tiefenpass */
        g_cfg.shade_shadow = g_cfg.shade_shadow ? 0 : 1;
        HLOG_I("OVERLAY: shade_shadow -> %d (f=%u)", g_cfg.shade_shadow, g_present_no);
        break;
    case OI_SHSOFT:
        g_cfg.shadow_soft = !g_cfg.shadow_soft;
        HLOG_I("OVERLAY: shadow_soft -> %d (f=%u)", g_cfg.shadow_soft, g_present_no);
        break;
    case OI_VQASYNC:
        g_cfg.vis_query_async = !g_cfg.vis_query_async;
        HLOG_I("OVERLAY: vis_query_async -> %d (f=%u)", g_cfg.vis_query_async, g_present_no);
        break;
    case OI_CPERSP: /* W191 UW-PERSP: 0 (Original) .. 100 % in 10er-Schritten, wirkt sofort (je Bild gelesen) */
        g_cfg.cockpit_persp = ov_clamp((g_cfg.cockpit_persp / 10) * 10 + dir * 10, 0, 100);
        HLOG_I("OVERLAY: cockpit_persp -> %d (f=%u)", g_cfg.cockpit_persp, g_present_no);
        sb_render_pause_dirty(); /* W193 PAUSE-LIVE: Standbild mit der neuen Perspektive neu zeichnen */
        ov_status_key(g_cfg.vr_enable ? "ovl.st_cpersp_vr" : "ovl.st_cpersp");
        break;
    case OI_CPANINI: /* W191 UW-PERSP: Panini 0..100 % in 10er-Schritten, live (Nachbearbeitung je gezeigtem Bild) */
        g_cfg.cockpit_panini = ov_clamp((g_cfg.cockpit_panini / 10) * 10 + dir * 10, 0, 100);
        HLOG_I("OVERLAY: cockpit_panini -> %d (f=%u)", g_cfg.cockpit_panini, g_present_no);
        sb_render_pause_dirty(); /* W209: redraw on either camera slider */
        ov_status_key(g_cfg.vr_enable ? "ovl.st_cpersp_vr" : "ovl.st_cpanini");
        break;
    case OI_CWIDTH: /* W235 COCKPIT-WIDTH: 0 (Original) .. 10 % in 1er-Schritten, live (Nachbearbeitung je gezeigtem Bild) */
        g_cfg.cockpit_width = ov_clamp(g_cfg.cockpit_width + dir, 0, 10);
        HLOG_I("OVERLAY: cockpit_width -> %d (f=%u)", g_cfg.cockpit_width, g_present_no);
        sb_render_pause_dirty(); /* wie W209: Standbild-Abgleich der Cockpit-Ansicht */
        ov_status_key(g_cfg.vr_enable ? "ovl.st_cpersp_vr" : "ovl.st_cwidth");
        break;
    case OI_CHIDE: /* W268 COCKPIT-HIDE: wirkt im laufenden Spiel ab dem naechsten Bild (Swap-Hook), nicht im Pause-Standbild */
        g_cfg.cockpit_hide = !g_cfg.cockpit_hide;
        HLOG_I("OVERLAY: cockpit_hide -> %d (f=%u)", g_cfg.cockpit_hide, g_present_no);
        ov_status_key(g_cfg.cockpit_hide ? "ovl.st_chide_on" : "ovl.st_chide_off");
        break;
    case OI_MONVIEW: /* W319 MONITOR-VIEW: Aus / Hauptmonitor / + Radar und FRONT VIEW (Umlauf), wirkt ab dem naechsten Spielbild */
        g_cfg.monitor_view = (g_cfg.monitor_view + dir + 3) % 3;
        HLOG_I("OVERLAY: monitor_view -> %d (f=%u)", g_cfg.monitor_view, g_present_no);
        ov_status_key(g_cfg.vr_enable ? "ovl.st_mview_vr" : g_cfg.monitor_view == 2 ? "ovl.st_mview_2" :
                      g_cfg.monitor_view == 1 ? "ovl.st_mview_1" : "ovl.st_mview_0");
        break;
    case OI_LABEL: /* W153: wirkt ab Neustart (Patch beim Start) */
        g_cfg.hud_label_avoid = !g_cfg.hud_label_avoid;
        HLOG_I("OVERLAY: hud_label_avoid -> %d (wirkt nach Neustart, f=%u)", g_cfg.hud_label_avoid, g_present_no);
        ov_status_key("ovl.st_label");
        break;
    case OI_FXPRESET: { /* W133: setzt die Einzelwerte; W626: Effekte von Original -> Enhanced -> Remastered (LoC: Remastered
                         * hat die Effekte von Enhanced, darum dort nur zwei Stufen) */
        int q = fxr_preset_match(), q0 = q, qmax = g_sba_loc ? 1 : 2;
        if (q < 0) { q = dir > 0 ? -1 : qmax + 1; }
        q = ov_clamp(q + dir, 0, qmax);
        if (q == q0) { return; }
        fxr_preset_apply(q);
        HLOG_I("OVERLAY: effekt-preset -> %d (f=%u)", q, g_present_no);
        ov_log_fx("preset");
        break;
    }
    case OI_FXSOFT:
        g_cfg.fx_soft = ov_clamp(g_cfg.fx_soft + dir * 20, 0, 200);
        HLOG_I("OVERLAY: fx_soft -> %d (f=%u)", g_cfg.fx_soft, g_present_no);
        break;
    case OI_FXEMB:
        g_cfg.fx_embers = ov_clamp(g_cfg.fx_embers + dir * 20, 0, 200);
        HLOG_I("OVERLAY: fx_embers -> %d (f=%u)", g_cfg.fx_embers, g_present_no);
        break;
    case OI_FXLIGHT:
        g_cfg.fx_light = ov_clamp(g_cfg.fx_light + dir * 20, 0, 200);
        HLOG_I("OVERLAY: fx_light -> %d (f=%u)", g_cfg.fx_light, g_present_no);
        break;
    case OI_FXLCKP:
        g_cfg.fx_light_cockpit = ov_clamp(g_cfg.fx_light_cockpit + dir * 20, 0, 200);
        HLOG_I("OVERLAY: fx_light_cockpit -> %d (f=%u)", g_cfg.fx_light_cockpit, g_present_no);
        break;
    case OI_FXIP:
        g_cfg.fx_interp = !g_cfg.fx_interp;
        HLOG_I("OVERLAY: fx_interp -> %d (f=%u)", g_cfg.fx_interp, g_present_no);
        break;
    case OI_FXCMP:
        g_fxr_bypass = !g_fxr_bypass;
        HLOG_I("OVERLAY: Effekt-Vergleich -> %s (f=%u)", g_fxr_bypass ? "Original" : "Optionen", g_present_no);
        ov_status_key(g_fxr_bypass ? "ovl.st_cmp_orig" : "ovl.st_cmp_opt");
        break;
    case OI_ABCMP:
        g_shfx_bypass = !g_shfx_bypass;
        HLOG_I("OVERLAY: Vergleich -> %s (Shader-Optionen %s, f=%u)", g_shfx_bypass ? "Original" : "Optionen",
               g_shfx_bypass ? "aus" : "an", g_present_no);
        ov_status_key(g_shfx_bypass ? "ovl.st_cmp_orig" : "ovl.st_cmp_opt");
        break;
    case OI_XWIRE: /* W240 FX-EXPERIMENTAL: sofort ab dem naechsten Spielbild (FPS-INTERP zeichnet mit) */
        g_cfg.fx_wireframe = !g_cfg.fx_wireframe;
        HLOG_I("OVERLAY: fx_wireframe -> %d (f=%u)", g_cfg.fx_wireframe, g_present_no);
        ov_status_key(!g_cfg.fx_wireframe ? "ovl.st_xp_off" : g_sb_paused ? "ovl.st_xwire_pause" : "ovl.st_xwire");
        break;
    case OI_XLOOK: { /* W666 SB-EXTRAS: Look Aus/Vaporwave/PS2/Game Boy (hoechstens einer; Nachbearbeitung, sofort) */
        static const char *const st[4] = { "ovl.st_xp_off", "ovl.st_xvapor", "ovl.st_xps2", "ovl.st_xgb" };
        int lk = (ov_xlook() + (dir < 0 ? 3 : 1)) % 4;
        g_cfg.fx_vaporwave = lk == 1;
        g_cfg.fx_retro = lk >= 2 ? lk - 1 : 0;
        HLOG_I("OVERLAY: Look -> %d (fx_vaporwave=%d fx_retro=%d, f=%u)", lk, g_cfg.fx_vaporwave, g_cfg.fx_retro, g_present_no);
        ov_status_key(st[lk]);
        break;
    }
    case OI_XFLICK: /* W666: PS2-Halbbild-Flimmern, sofort */
        g_cfg.fx_retro_flicker = !g_cfg.fx_retro_flicker;
        HLOG_I("OVERLAY: fx_retro_flicker -> %d (f=%u)", g_cfg.fx_retro_flicker, g_present_no);
        break;
    case OI_MSHARP: /* W676: Fokus-Unschaerfe des Monitorbilds aus (render_monq.c sb_monq_focus liest je Bild), sofort */
        g_cfg.monitor_sharp = !g_cfg.monitor_sharp;
        HLOG_I("OVERLAY: monitor_sharp -> %d (Fokus wirksam %d, world_focus=%d, f=%u)", g_cfg.monitor_sharp, sb_monq_focus(),
               g_cfg.world_focus, g_present_no);
        break;
    case OI_GCLOCK: /* W683: Korn-Takt je Bild / Spieltakt (render_interp_shadow.c ip_grain_b0 liest je Draw), sofort */
        g_cfg.monitor_grain_clock = (ov_clamp(g_cfg.monitor_grain_clock, 0, IP_GRAIN_CLOCK_N - 1) + (dir < 0 ? IP_GRAIN_CLOCK_N - 1 : 1)) %
                                    IP_GRAIN_CLOCK_N;
        HLOG_I("OVERLAY: monitor_grain_clock -> %d (f=%u)", g_cfg.monitor_grain_clock, g_present_no);
        break;
    case OI_VRON: /* W134 VR-PROTO: wirkt nach Neustart */
        if (g_ov_vr < 0) { g_ov_vr = g_cfg.vr_enable ? 1 : 0; }
        g_ov_vr = !g_ov_vr;
        HLOG_I("OVERLAY: vr_enable -> %d (wirkt nach Neustart, f=%u)", g_ov_vr, g_present_no);
        ov_status_key("ovl.st_vr_restart");
        break;
    case OI_VRREC:
        sb_vr_recenter("ESC-Menue");
        HLOG_I("OVERLAY: VR Recentering (f=%u)", g_present_no);
        ov_status_key(g_cfg.vr_enable ? "ovl.st_vr_center" : "ovl.st_vr_off");
        break;
    case OI_VRSEAT:
        g_cfg.vr_seat_height = ov_clamp(g_cfg.vr_seat_height + dir * 10, -500, 500);
        HLOG_I("OVERLAY: vr_seat_height -> %d (f=%u)", g_cfg.vr_seat_height, g_present_no);
        break;
    case OI_VRSCALE:
        g_cfg.vr_world_scale = ov_clamp(g_cfg.vr_world_scale + dir * 5, 25, 400);
        HLOG_I("OVERLAY: vr_world_scale -> %d (f=%u)", g_cfg.vr_world_scale, g_present_no);
        break;
    case OI_VRIPD:
        g_cfg.vr_ipd = ov_clamp(g_cfg.vr_ipd + dir * 5, 500, 800);
        HLOG_I("OVERLAY: vr_ipd -> %d (f=%u)", g_cfg.vr_ipd, g_present_no);
        break;
    case OI_VRPREV: {
        static const char *const pv[4] = { "sbs", "left", "right", "off" };
        if (g_ov_vrprev < 0) {
            g_ov_vrprev = _stricmp(g_cfg.vr_preview, "left") == 0 ? 1 : _stricmp(g_cfg.vr_preview, "right") == 0 ? 2 :
                          (_stricmp(g_cfg.vr_preview, "off") == 0 || _stricmp(g_cfg.vr_preview, "xr") == 0) ? 3 : 0;
        }
        g_ov_vrprev = (g_ov_vrprev + (dir > 0 ? 1 : 3)) % 4;
        HLOG_I("OVERLAY: vr_preview -> %s (wirkt nach Neustart, f=%u)", pv[g_ov_vrprev], g_present_no);
        ov_status_key("ovl.st_prev_restart");
        break;
    }
    case OI_VRFWD: /* W183: Sitz vor/zurueck, wirkt sofort */
        g_cfg.vr_seat_forward = ov_clamp(g_cfg.vr_seat_forward + dir * 10, -500, 800);
        HLOG_I("OVERLAY: vr_seat_forward -> %d (f=%u)", g_cfg.vr_seat_forward, g_present_no);
        break;
    case OI_VRPRESET: { /* W183: Leistung -> Ausgewogen -> Qualitaet (setzt die Einzelwerte) */
        int q = sb_vr_preset_match(), rt0 = g_cfg.vr_rt_scale;
        if (q <= 0) { q = dir > 0 ? 0 : 4; }
        q = ov_clamp(q + dir, 1, 3);
        sb_vr_preset_apply(q);
        HLOG_I("OVERLAY: vr_preset -> %d (aufloesung %d%%, bildrate %d, spiegel %d%%, aussenwelt %s, shading %d, monitor-rt %d; f=%u)", q,
               g_cfg.vr_render_scale, g_cfg.vr_refresh_hz, g_cfg.vr_mirror_res, g_cfg.vr_world_tick ? "spieltakt" : "je-bild",
               g_cfg.vr_shading, g_cfg.vr_rt_scale, g_present_no);
        if (g_cfg.vr_rt_scale != rt0) { ov_status_key("ovl.st_vrrt_restart"); }
        break;
    }
    case OI_VRRES: {
        int k, cur = -1;
        for (k = 0; k < OV_NVRRES; k++) { if (kOvVrRes[k] <= g_cfg.vr_render_scale) { cur = k; } }
        if (cur >= 0 && kOvVrRes[cur] == g_cfg.vr_render_scale) { cur += dir; }
        else if (dir > 0) { cur++; } /* Zwischenwert: rechts = naechste Stufe darueber, links = darunter */
        cur = ov_clamp(cur, 0, OV_NVRRES - 1);
        g_cfg.vr_render_scale = kOvVrRes[cur];
        g_cfg.vr_preset = sb_vr_preset_match();
        HLOG_I("OVERLAY: vr_render_scale -> %d (f=%u)", g_cfg.vr_render_scale, g_present_no);
        break;
    }
    case OI_VRHZ: {
        int k, cur = 0;
        for (k = 0; k < OV_NVRHZ; k++) { if (kOvVrHz[k] == g_cfg.vr_refresh_hz) { cur = k; } }
        cur = (cur + (dir > 0 ? 1 : OV_NVRHZ - 1)) % OV_NVRHZ;
        g_cfg.vr_refresh_hz = kOvVrHz[cur];
        g_cfg.vr_preset = sb_vr_preset_match();
        HLOG_I("OVERLAY: vr_refresh_hz -> %d (f=%u)", g_cfg.vr_refresh_hz, g_present_no);
        break;
    }
    case OI_VRMIRROR: { /* W183: fensterfuellend -> Balken -> halbe Aufloesung -> aus */
        int m = !g_cfg.vr_mirror ? 3 : (g_cfg.vr_mirror_res < 100 ? 2 : (g_cfg.vr_mirror_fit ? 1 : 0));
        m = (m + (dir > 0 ? 1 : 3)) % 4;
        g_cfg.vr_mirror = m != 3;
        g_cfg.vr_mirror_fit = m == 1 ? 1 : 0;
        g_cfg.vr_mirror_res = m == 2 ? 50 : 100;
        g_cfg.vr_preset = sb_vr_preset_match();
        HLOG_I("OVERLAY: vr_mirror -> %d fit=%d res=%d (f=%u)", g_cfg.vr_mirror, g_cfg.vr_mirror_fit, g_cfg.vr_mirror_res, g_present_no);
        break;
    }
    case OI_VRWORLD:
        g_cfg.vr_world_tick = !g_cfg.vr_world_tick;
        g_cfg.vr_preset = sb_vr_preset_match();
        HLOG_I("OVERLAY: vr_world_tick -> %d (f=%u)", g_cfg.vr_world_tick, g_present_no);
        break;
    case OI_VRSHADE:
        g_cfg.vr_shading = !g_cfg.vr_shading;
        g_cfg.vr_preset = sb_vr_preset_match();
        HLOG_I("OVERLAY: vr_shading -> %d (f=%u)", g_cfg.vr_shading, g_present_no);
        break;
    case OI_VRSHELL: /* W242 VR-SHELL: wirkt sofort (naechstes VR-Bild) */
        g_cfg.vr_shell = !g_cfg.vr_shell;
        HLOG_I("OVERLAY: vr_shell -> %d (f=%u)", g_cfg.vr_shell, g_present_no);
        break;
    case OI_VRVIG:
        g_cfg.vr_vignette = ov_clamp((g_cfg.vr_vignette + 5) / 10 * 10 + dir * 10, 0, 100);
        HLOG_I("OVERLAY: vr_vignette -> %d (f=%u)", g_cfg.vr_vignette, g_present_no);
        break;
    case OI_MPAUSE: /* W188 GAME-MENU: wirkt sofort (Wunsch je Bild) */
        g_cfg.menu_pause = !g_cfg.menu_pause;
        HLOG_I("OVERLAY: menu_pause -> %d (f=%u)", g_cfg.menu_pause, g_present_no);
        break;
    case OI_SAVELOCK: /* W190 SAVE-LOCK: Einschalten wirkt sofort, Ausschalten erst beim Beenden */
        g_cfg.save_lock = !g_cfg.save_lock;
        if (g_cfg.save_lock && !krnl_savelock_active()) {
            if (krnl_savelock_begin("ESC-Menue") == 0) {
                ov_status_key("ovl.st_sl_on");
            } else {
                g_cfg.save_lock = 0;
                ov_status_key("ovl.st_sl_fail");
            }
        } else if (krnl_savelock_active()) {
            ov_status_key(g_cfg.save_lock ? "ovl.st_sl_on" : "ovl.st_sl_pending");
        } else {
            ov_status_key("ovl.st_sl_off");
        }
        g_ov_sl_arm = 0;
        HLOG_I("OVERLAY: save_lock -> %d (Schutz aktiv=%d, f=%u)", g_cfg.save_lock, krnl_savelock_active(),
               g_present_no);
        break;
    case OI_SMON: ov_mon_change(dir); break; /* W291 */
    case OI_RPLABEL: /* W290-Schalter: wirken ab dem naechsten Bild (Draw-Filter) bzw. beim naechsten Video-Export */
        g_cfg.replay_label = !g_cfg.replay_label;
        HLOG_I("OVERLAY: replay_label -> %d (f=%u)", g_cfg.replay_label, g_present_no);
        break;
    case OI_RPLOGO:
        g_cfg.replay_logo = !g_cfg.replay_logo;
        HLOG_I("OVERLAY: replay_logo -> %d (f=%u)", g_cfg.replay_logo, g_present_no);
        break;
    case OI_WMMEDIA:
        g_cfg.watermark_media = !g_cfg.watermark_media;
        HLOG_I("OVERLAY: watermark_media -> %d (f=%u)", g_cfg.watermark_media, g_present_no);
        break;
    case OI_VOLM: case OI_VOLMU: case OI_VOLSFX: case OI_VOLVOX: { /* W303: 5er-Schritte, Mischer liest laufend */
        int *vp = i == OI_VOLM ? &g_cfg.volume_master : i == OI_VOLMU ? &g_cfg.volume_music :
                  i == OI_VOLSFX ? &g_cfg.volume_sfx : &g_cfg.volume_voice;
        *vp = ov_clamp((*vp + dir * 5) / 5 * 5, 0, 100);
        HLOG_I("OVERLAY: %s -> %d (f=%u)", i == OI_VOLM ? "volume_master" : i == OI_VOLMU ? "volume_music" :
               i == OI_VOLSFX ? "volume_sfx" : "volume_voice", *vp, g_present_no);
        break;
    }
    case OI_SOUND: /* W633: an/aus; mit Ton gestartet -> sofort stumm bzw. wieder hoerbar, sonst nach Neustart */
        ov_snd_init();
        g_ov_snd = !g_ov_snd;
        InterlockedExchange((volatile LONG *)&g_au_user_mute, (g_ov_snd0 && !g_ov_snd) ? 1 : 0);
        HLOG_I("OVERLAY: audio -> %d (%s, f=%u)", g_ov_snd, g_ov_snd0 ? (g_ov_snd ? "hoerbar" : "stumm, naechster Start ohne Ton")
                                                                     : (g_ov_snd ? "nach Neustart" : "wie beim Start"), g_present_no);
        ov_status_key(g_ov_snd0 ? (g_ov_snd ? "ovl.st_sound_on" : "ovl.st_sound_off") : (g_ov_snd ? "ovl.st_sound_rs" : "ovl.st_sound_off"));
        break;
    case OI_HRTF: /* W633: Kopfhoerer wie im Launcher ab dem naechsten Start */
        ov_snd_init();
        g_ov_hrtf = !g_ov_hrtf;
        HLOG_I("OVERLAY: audio_hrtf -> %d (%s, f=%u)", g_ov_hrtf, g_ov_hrtf != (g_cfg.audio_hrtf ? 1 : 0) ? "nach Neustart" : "wie beim Start",
               g_present_no);
        ov_status_key(g_ov_hrtf ? "ovl.st_hrtf_on" : "ovl.st_hrtf_off");
        break;
    case OI_PROFILE: /* W633: Steuerungsprofil (lesbarer Name), ab dem naechsten Start */
        ov_prof_change(dir);
        ov_status_key("ovl.st_prof");
        break;
    case OI_RPFX: /* W299 REPLAY-FX: Aus, EFFECT #1..#8 (Umlauf), wirkt ab dem naechsten Bild */
        g_cfg.replay_fx_live = (g_cfg.replay_fx_live + dir + 9) % 9;
        HLOG_I("OVERLAY: replay_fx_live -> %d (f=%u)", g_cfg.replay_fx_live, g_present_no);
        break;
    case OI_STEX: ov_tex_change(dir); break; /* W291 */
    case OI_SLIGHT: case OI_SSHADOW: case OI_SBLOOM: case OI_SGLOW: case OI_SLOOK: /* W291 */
        ov_sum_change(ov_sum_idx(i), dir);
        break;
    case OI_ADV: /* W291: rechts auf, links zu */
        if ((dir > 0) == (g_ov_adv[g_ov_page] != 0)) { return; }
        g_ov_adv[g_ov_page] = dir > 0;
        HLOG_I("OVERLAY: Erweitert %s (%s, f=%u)", dir > 0 ? "auf" : "zu", kOvGrp[g_ov_page].log, g_present_no);
        break;
    case OI_WINMODE:
        g_ov_winmode = (g_ov_winmode + (dir > 0 ? 1 : 2)) % 3;
        HLOG_I("OVERLAY: window_mode -> %d (wirkt nach Neustart, f=%u)", g_ov_winmode, g_present_no);
        ov_status_key("ovl.st_win_restart");
        break;
    default:
        return;
    }
    g_ov_dirty = 1;
}

/* ------------------------------------------------------------------ */
/* Speichern: user.cfg wie der Launcher (launcher_cfg.c lcfg_save_user):  */
/* erste Zeile je verwaltetem Key ersetzen, Dubletten verwerfen (W664), */
/* Rest unveraendert, fehlende Keys unter ihrer Section anhaengen.      */
/* Je Schluessel genau EINE Tabellenzeile (ov_struct_check prueft das): */
/* zwei Zeilen schrieben ihn zweimal (W664-Befund monitor_quality).     */
/* ------------------------------------------------------------------ */
typedef struct { const char *key, *sec; } ov_key_t;
static const ov_key_t kOvKeys[] = {
    { "fs_interp_match", "render" },
    { "interp_fps", "render" },     { "shading", "render" },
    { SB_GP_REV_KEY, "render" }, /* W296 PRESET-ORIG: Stand der Preset-Tabelle (immer SB_GP_REV) */
    { SB_GP_LOC_REV_KEY, "render" }, /* W465: LoC-Marke (nur LoC geschrieben): bewusste Wahl bleibt */
    { SB_GP_MSAA_REV_KEY, "render" }, /* W599: LoC-Marke der MSAA-Umstellung (nur LoC geschrieben) */
    { "monitor_fx", "render" },     { "monitor_grain", "render" },
    { "monitor_glitch", "render" }, { "edge_mode", "render" },
    { "edge_fade_width", "render" }, { "edge_fade_strength", "render" },
    /* W121 SHADE-FX (vor [input]: neue Datei -> unter [render]) */
    { "world_fog", "render" },      { "world_contrast", "render" },
    { "world_gamma", "render" },    { "world_sharpen", "render" },
    { "bloom_strength", "render" }, { "cockpit_glow", "render" },
    { "cockpit_spill", "render" },  { "cockpit_light", "render" },
    { "loc_menu_glow", "render" }, /* W588 (nur LoC geschrieben) */
    /* W121 Teil 2 */
    { "world_exposure", "render" }, { "tonemap", "render" },
    { "bloom_threshold", "render" }, { "light_world", "render" },
    { "light_cockpit", "render" },  { "rt_scale", "render" },
    { "rt_scale_dyn", "render" }, /* W148 */
    { "world_focus", "render" },
    /* W131 SHADER-OPT2 */
    { "aa_mode", "render" },        { "ssao", "render" },
    { "aa_msaa", "render" },        { "aa_ss", "render" }, /* W592 */
    { "monitor_quality", "render" }, /* W596 */
    { "monitor_sharp", "render" }, /* W676 (eine Zeile, wie der Launcher) */
    { "monitor_grain_clock", "render" }, /* W683 (eine Zeile, wie der Launcher) */
    { "color_sat", "render" },      { "color_temp", "render" },
    { "color_lift", "render" },     { "color_gamma", "render" },
    { "color_gain", "render" },     { "shade_shadow", "render" },
    { "shadow_soft", "render" },    { "vis_query_async", "render" },
    { "shadow_sun", "render" }, /* W466: LoC Sonne/Schatten (nur user_loc.cfg) */
    { "monitor_glass", "render" }, /* W589 (LoC gesperrt); monitor_quality steht oben (W596) - je Schluessel genau eine Zeile (W664) */
    { "tex_aniso", "render" },      { "world_ao", "render" },       /* W580 */
    { "fx_glow", "render" },        { "fx_plight", "render" },      { "shadow_hq", "render" },   /* W580/W589 */
    { "world_rays", "render" },     { "world_hfog", "render" },     { "fx_haze", "render" },
    { "view_dist", "render" },      { "view_fog", "render" },       { "sun_azim", "render" }, /* W595 */
    { "sun_elev", "render" },
    { "world_detail", "render" },
    { "hud_label_avoid", "render" }, /* W153 */
    { "replay_label", "render" },   { "replay_logo", "render" }, /* W290-Schalter (Abschnitte wie launcher_cfg.c) */
    { "watermark_media", "overlay" },
    { "replay_fx_live", "render" }, /* W299 */
    { "cockpit_persp", "render" }, /* W191 */
    { "cockpit_panini", "render" }, /* W191 */
    { "cockpit_width", "render" }, /* W235 */
    { "cockpit_hide", "render" }, /* W268 */
    { "monitor_view", "render" }, /* W319 */
    /* W133 REM-FX */
    { "fx_soft", "render" },        { "fx_embers", "render" },
    { "fx_light", "render" },       { "fx_light_cockpit", "render" },
    { "fx_interp", "render" },
    { "fx_wireframe", "render" },   { "fx_vaporwave", "render" }, /* W240 */
    { "fx_retro", "render" },       { "fx_retro_flicker", "render" }, /* W666 */
    { "mouse_mode", "input" },      { "mouse_sens", "input" },
    { "sbc_mouse_off", "input" }, /* W128 */
    { "aim_assist", "input" },      { "auto_gear", "input" }, /* W218, W236 */
    { "aim_turn", "input" }, /* W236: Altwert neutralisieren (immer 0) */
    { "sb_allied_squads", "gameplay" }, /* W424 */
    { "loc_net_panel", "overlay" }, /* W453: Lobby-Infopanel (nur LoC wirksam) */
    { "loc_lobby_widget", "overlay" }, /* W460: Widget offene Lobbys (nur LoC wirksam) */
    { "loc_net_warn", "overlay" }, /* W726: Netz-Hinweis im Spiel (nur LoC wirksam; Launcher liest/schreibt denselben Schluessel) */
    { "notify_level", "overlay" }, /* W787: Benachrichtigungen (beide Spiele; Launcher Interface liest/schreibt denselben Schluessel) */
    { "ctrl_light_overlay", "overlay" }, /* W789: Controller-Lampen-Anzeige (beide Spiele; Launcher Interface liest/schreibt denselben Schluessel) */
    { "overlay_skin", "overlay" }, /* W564: Overlay-Stil */
    { "overlay_scheme", "overlay" }, /* W564b: Farbschema */
    { "stick_aim", "input" },       { "stick_aim_sens", "input" }, /* W271 */
    { "remaster", "remaster" },     { "hd_textures", "remaster" },
    { "hd_scale", "remaster" },     { "window_mode", "display" },
    /* W134 VR-PROTO */
    { "vr_enable", "vr" },          { "vr_preview", "vr" },
    { "vr_seat_height", "vr" },     { "vr_world_scale", "vr" },
    { "vr_ipd", "vr" },
    /* W183 VR-FIX3 */
    { "vr_seat_forward", "vr" },    { "vr_preset", "vr" },
    { "vr_render_scale", "vr" },    { "vr_refresh_hz", "vr" },
    { "vr_mirror", "vr" },          { "vr_mirror_fit", "vr" },
    { "vr_mirror_res", "vr" },      { "vr_world_tick", "vr" },
    { "vr_shading", "vr" },         { "vr_rt_scale", "vr" },
    { "vr_shell", "vr" },           { "vr_vignette", "vr" }, /* W242 */
    { "menu_pause", "overlay" }, /* W188 */
    { "save_lock", "game" }, /* W190 */
    { "volume_master", "audio" },   { "volume_music", "audio" }, /* W303 AUDIO-VOLUME */
    { "volume_sfx", "audio" },      { "volume_voice", "audio" },
    { "audio", "audio" },           { "audio_hrtf", "audio" }, /* W633 ESC-SIMPLE: wie die Launcher-Karte "Sound & volume" */
    { "input_profile", "input" }, /* W633: Steuerungsprofil (Launcher "Control layout") */
};
#define OV_NKEYS (sizeof kOvKeys / sizeof kOvKeys[0])

static void ov_key_value(const char *k, char *out, size_t cap)
{
    int v = 0;
    if (strcmp(k, "mouse_mode") == 0) {
        strcpy_s(out, cap, g_cfg.mouse_mode ? "absolute" : "relative");
        return;
    }
    if (strcmp(k, "input_profile") == 0) { /* W633: gewaehltes Profil (wie der Launcher) */
        strcpy_s(out, cap, ov_prof_cur());
        return;
    }
    if (strcmp(k, "audio") == 0 || strcmp(k, "audio_hrtf") == 0) { /* W633: gewaehlte Werte (wirken ggf. nach Neustart) */
        ov_snd_init();
        _snprintf_s(out, cap, _TRUNCATE, "%d", k[5] ? g_ov_hrtf : g_ov_snd);
        return;
    }
    if (strcmp(k, "stick_aim") == 0) { /* W271 */
        strcpy_s(out, cap, g_cfg.stick_aim ? "relative" : "position");
        return;
    }
    if (strcmp(k, "vr_preview") == 0) { /* W134 */
        static const char *const pv[4] = { "sbs", "left", "right", "off" };
        if (g_ov_vrprev >= 0) { strcpy_s(out, cap, pv[g_ov_vrprev]); } else { strcpy_s(out, cap, g_cfg.vr_preview); }
        return;
    }
    if (strcmp(k, "rt_scale") == 0) { /* W121/2: wie der Launcher ("auto" oder Faktor) */
        v = g_ov_rts >= 0 ? g_ov_rts : g_cfg.rt_scale;
        if (v == 0) { strcpy_s(out, cap, "auto"); } else { _snprintf_s(out, cap, _TRUNCATE, "%d", v); }
        return;
    }
    if (strcmp(k, "rt_scale_dyn") == 0) { v = g_cfg.rt_scale_dyn ? 1 : 0; } /* W148 */
    if (strcmp(k, "fs_interp_match") == 0) { v = g_cfg.fs_interp_match; }
    else if (strcmp(k, "interp_fps") == 0) { v = ov_fps_sel(); } /* W223: auto -> -1 */
    else if (strcmp(k, SB_GP_REV_KEY) == 0) { v = SB_GP_REV; } /* W296: wer speichert, kennt Original = auto */
    else if (strcmp(k, SB_GP_LOC_REV_KEY) == 0) { v = SB_GP_LOC_REV; } /* W465 */
    else if (strcmp(k, SB_GP_MSAA_REV_KEY) == 0) { v = SB_GP_MSAA_REV; } /* W599 */
    else if (strcmp(k, "shading") == 0) { v = g_cfg.shading; }
    else if (strcmp(k, "monitor_fx") == 0) { v = g_cfg.monitor_fx; }
    else if (strcmp(k, "monitor_grain") == 0) { v = g_cfg.monitor_grain; }
    else if (strcmp(k, "monitor_glitch") == 0) { v = g_cfg.monitor_glitch; }
    else if (strcmp(k, "edge_mode") == 0) { v = g_cfg.edge_mode; }
    else if (strcmp(k, "cockpit_persp") == 0) { v = g_cfg.cockpit_persp; } /* W191 */
    else if (strcmp(k, "cockpit_panini") == 0) { v = g_cfg.cockpit_panini; } /* W191 */
    else if (strcmp(k, "cockpit_width") == 0) { v = g_cfg.cockpit_width; } /* W235 */
    else if (strcmp(k, "cockpit_hide") == 0) { v = g_cfg.cockpit_hide ? 1 : 0; } /* W268 */
    else if (strcmp(k, "monitor_view") == 0) { v = g_cfg.monitor_view; } /* W319 */
    else if (strcmp(k, "edge_fade_width") == 0) { v = g_cfg.edge_fade_width; }
    else if (strcmp(k, "edge_fade_strength") == 0) { v = g_cfg.edge_fade_strength; }
    else if (strcmp(k, "mouse_sens") == 0) { v = g_cfg.mouse_sens; }
    else if (strcmp(k, "sbc_mouse_off") == 0) { v = g_cfg.sbc_mouse_off; }
    else if (strcmp(k, "aim_assist") == 0) { v = g_cfg.aim_assist; } /* W236 */
    else if (strcmp(k, "aim_turn") == 0) { v = 0; } /* W236: Altwert (W218) neutral */
    else if (strcmp(k, "auto_gear") == 0) { v = g_cfg.auto_gear; }
    else if (strcmp(k, "sb_allied_squads") == 0) { v = g_cfg.sb_allied_squads; } /* W424 */
    else if (strcmp(k, "loc_net_panel") == 0) { v = g_cfg.loc_net_panel; } /* W453 */
    else if (strcmp(k, "loc_lobby_widget") == 0) { v = g_cfg.loc_lobby_widget; } /* W460 */
    else if (strcmp(k, "loc_net_warn") == 0) { v = g_cfg.loc_net_warn; } /* W726 */
    else if (strcmp(k, "notify_level") == 0) { v = ov_clamp(g_cfg.notify_level, 0, NF_LEVEL_N - 1); } /* W787 */
    else if (strcmp(k, "ctrl_light_overlay") == 0) { v = g_cfg.ctrl_light_overlay ? 1 : 0; } /* W789 */
    else if (strcmp(k, "overlay_skin") == 0) { v = ovs_skin_clamp(g_cfg.overlay_skin); } /* W564 */
    else if (strcmp(k, "overlay_scheme") == 0) { v = ovs_scheme_clamp(g_cfg.overlay_scheme); } /* W564b */
    else if (strcmp(k, "stick_aim_sens") == 0) { v = g_cfg.stick_aim_sens; } /* W271 */
    else if (strcmp(k, "remaster") == 0) { v = g_cfg.remaster; }
    else if (strcmp(k, "hd_textures") == 0) { v = g_cfg.hd_textures; }
    else if (strcmp(k, "hd_scale") == 0) { v = ov_hd_scale(); }
    else if (strcmp(k, "window_mode") == 0) { v = g_ov_winmode; }
    else if (strcmp(k, "vr_enable") == 0) { v = g_ov_vr >= 0 ? g_ov_vr : g_cfg.vr_enable; } /* W134 */
    else if (strcmp(k, "vr_seat_height") == 0) { v = g_cfg.vr_seat_height; }
    else if (strcmp(k, "vr_world_scale") == 0) { v = g_cfg.vr_world_scale; }
    else if (strcmp(k, "vr_ipd") == 0) { v = g_cfg.vr_ipd; }
    else if (strcmp(k, "vr_seat_forward") == 0) { v = g_cfg.vr_seat_forward; } /* W183 */
    else if (strcmp(k, "vr_preset") == 0) { v = g_cfg.vr_preset; }
    else if (strcmp(k, "vr_render_scale") == 0) { v = g_cfg.vr_render_scale; }
    else if (strcmp(k, "vr_refresh_hz") == 0) { v = g_cfg.vr_refresh_hz; }
    else if (strcmp(k, "vr_mirror") == 0) { v = g_cfg.vr_mirror; }
    else if (strcmp(k, "vr_mirror_fit") == 0) { v = g_cfg.vr_mirror_fit; }
    else if (strcmp(k, "vr_mirror_res") == 0) { v = g_cfg.vr_mirror_res; }
    else if (strcmp(k, "vr_world_tick") == 0) { v = g_cfg.vr_world_tick; }
    else if (strcmp(k, "vr_shading") == 0) { v = g_cfg.vr_shading; }
    else if (strcmp(k, "vr_rt_scale") == 0) { v = g_cfg.vr_rt_scale; }
    else if (strcmp(k, "vr_shell") == 0) { v = g_cfg.vr_shell; } /* W242 */
    else if (strcmp(k, "vr_vignette") == 0) { v = g_cfg.vr_vignette; }
    else if (strcmp(k, "world_fog") == 0) { v = g_cfg.world_fog; }
    else if (strcmp(k, "world_contrast") == 0) { v = g_cfg.world_contrast; }
    else if (strcmp(k, "world_gamma") == 0) { v = g_cfg.world_gamma; }
    else if (strcmp(k, "world_sharpen") == 0) { v = g_cfg.world_sharpen; }
    else if (strcmp(k, "bloom_strength") == 0) { v = g_cfg.bloom_strength; }
    else if (strcmp(k, "cockpit_glow") == 0) { v = g_cfg.cockpit_glow; }
    else if (strcmp(k, "loc_menu_glow") == 0) { v = g_cfg.loc_menu_glow; } /* W588 */
    else if (strcmp(k, "cockpit_spill") == 0) { v = g_cfg.cockpit_spill; }
    else if (strcmp(k, "cockpit_light") == 0) { v = g_cfg.cockpit_light; }
    else if (strcmp(k, "world_exposure") == 0) { v = g_cfg.world_exposure; }
    else if (strcmp(k, "tonemap") == 0) { v = g_cfg.tonemap; }
    else if (strcmp(k, "bloom_threshold") == 0) { v = g_cfg.bloom_threshold; }
    else if (strcmp(k, "light_world") == 0) { v = g_cfg.light_world; }
    else if (strcmp(k, "light_cockpit") == 0) { v = g_cfg.light_cockpit; }
    else if (strcmp(k, "world_focus") == 0) { v = g_cfg.world_focus; }
    else if (strcmp(k, "aa_mode") == 0) { v = g_cfg.aa_mode; } /* W131 */
    else if (strcmp(k, "aa_msaa") == 0) { v = g_cfg.aa_msaa; } /* W592 */
    else if (strcmp(k, "aa_ss") == 0) { v = g_cfg.aa_ss; }
    else if (strcmp(k, "monitor_quality") == 0) { v = g_cfg.monitor_quality; } /* W596 */
    else if (strcmp(k, "monitor_sharp") == 0) { v = g_cfg.monitor_sharp; } /* W676 */
    else if (strcmp(k, "monitor_grain_clock") == 0) { v = g_cfg.monitor_grain_clock; } /* W683 */
    else if (strcmp(k, "ssao") == 0) { v = g_cfg.ssao; }
    else if (strcmp(k, "color_sat") == 0) { v = g_cfg.color_sat; }
    else if (strcmp(k, "color_temp") == 0) { v = g_cfg.color_temp; }
    else if (strcmp(k, "color_lift") == 0) { v = g_cfg.color_lift; }
    else if (strcmp(k, "color_gamma") == 0) { v = g_cfg.color_gamma; }
    else if (strcmp(k, "color_gain") == 0) { v = g_cfg.color_gain; }
    else if (strcmp(k, "shade_shadow") == 0) { v = g_cfg.shade_shadow; }
    else if (strcmp(k, "shadow_soft") == 0) { v = g_cfg.shadow_soft; }
    else if (strcmp(k, "shadow_sun") == 0) { v = g_cfg.shadow_sun; } /* W466 */
    else if (strcmp(k, "monitor_glass") == 0) { v = g_cfg.monitor_glass; }
    else if (strcmp(k, "tex_aniso") == 0) { v = g_cfg.tex_aniso; }
    else if (strcmp(k, "world_ao") == 0) { v = g_cfg.world_ao; }
    else if (strcmp(k, "fx_glow") == 0) { v = g_cfg.fx_glow; }
    else if (strcmp(k, "fx_plight") == 0) { v = g_cfg.fx_plight; }
    else if (strcmp(k, "shadow_hq") == 0) { v = g_cfg.shadow_hq; }
    else if (strcmp(k, "world_rays") == 0) { v = g_cfg.world_rays; }
    else if (strcmp(k, "world_hfog") == 0) { v = g_cfg.world_hfog; }
    else if (strcmp(k, "view_dist") == 0) { v = g_cfg.view_dist; } /* W595 */
    else if (strcmp(k, "view_fog") == 0) { v = g_cfg.view_fog; }
    else if (strcmp(k, "sun_azim") == 0) { v = g_cfg.sun_azim; }
    else if (strcmp(k, "sun_elev") == 0) { v = g_cfg.sun_elev; }
    else if (strcmp(k, "fx_haze") == 0) { v = g_cfg.fx_haze; }
    else if (strcmp(k, "world_detail") == 0) { v = g_cfg.world_detail; } /* W580/W589 */
    else if (strcmp(k, "hud_label_avoid") == 0) { v = g_cfg.hud_label_avoid; } /* W153 */
    else if (strcmp(k, "replay_label") == 0) { v = g_cfg.replay_label ? 1 : 0; } /* W290-Schalter */
    else if (strcmp(k, "replay_logo") == 0) { v = g_cfg.replay_logo ? 1 : 0; }
    else if (strcmp(k, "watermark_media") == 0) { v = g_cfg.watermark_media ? 1 : 0; }
    else if (strcmp(k, "replay_fx_live") == 0) { v = g_cfg.replay_fx_live; } /* W299 */
    else if (strcmp(k, "vis_query_async") == 0) { v = g_cfg.vis_query_async; }
    else if (strcmp(k, "fx_soft") == 0) { v = g_cfg.fx_soft; } /* W133 */
    else if (strcmp(k, "fx_embers") == 0) { v = g_cfg.fx_embers; }
    else if (strcmp(k, "fx_light") == 0) { v = g_cfg.fx_light; }
    else if (strcmp(k, "fx_light_cockpit") == 0) { v = g_cfg.fx_light_cockpit; }
    else if (strcmp(k, "fx_interp") == 0) { v = g_cfg.fx_interp; }
    else if (strcmp(k, "fx_wireframe") == 0) { v = g_cfg.fx_wireframe; } /* W240 */
    else if (strcmp(k, "fx_vaporwave") == 0) { v = g_cfg.fx_vaporwave; } /* W240 */
    else if (strcmp(k, "fx_retro") == 0) { v = g_cfg.fx_retro; } /* W666 */
    else if (strcmp(k, "fx_retro_flicker") == 0) { v = g_cfg.fx_retro_flicker; } /* W666 */
    else if (strcmp(k, "menu_pause") == 0) { v = g_cfg.menu_pause; } /* W188 */
    else if (strcmp(k, "save_lock") == 0) { v = g_cfg.save_lock; } /* W190 */
    else if (strcmp(k, "volume_master") == 0) { v = g_cfg.volume_master; } /* W303 */
    else if (strcmp(k, "volume_music") == 0) { v = g_cfg.volume_music; }
    else if (strcmp(k, "volume_sfx") == 0) { v = g_cfg.volume_sfx; }
    else if (strcmp(k, "volume_voice") == 0) { v = g_cfg.volume_voice; }
    v = sb_monq_cfg_save(k, v); /* W596: Vorgabe der Stufe 2/3 nicht als eigenen Wert speichern */
    _snprintf_s(out, cap, _TRUNCATE, "%d", v);
}

/* W122: gemeinsamer Schreiber (sb_overlay.h): n Keys (key/sec/val) in die
 * cfg-Datei path - erste Zeile je Key ersetzen, weitere Zeilen desselben Keys
 * verwerfen (W664, sb_cfgline.h), Rest unveraendert, fehlende Keys unter [sec]
 * anhaengen. Rueckgabe: Anzahl geschriebener Keys, -1 = Fehler. */
int sb_ovl_cfg_write(const char *path, int nk, const char *const *keys, const char *const *secs,
                     const char *const *vals)
{
    FILE *f = NULL;
    char *txt, line[4096];
    size_t len = 0, cap;
    long sz = 0;
    int done[128], n = 0; /* W188: 64 -> 96 (Overlay schreibt 63 Keys); W589: 96 -> 128 (SB modern) */
    int i;
    if (nk > 128) { nk = 128; }
    memset(done, 0, sizeof done);
    if (!path || !path[0] || nk <= 0) { return -1; }
    if (fopen_s(&f, path, "r") == 0 && f) {
        fseek(f, 0, SEEK_END);
        sz = ftell(f);
        fseek(f, 0, SEEK_SET);
    }
    if (sz < 0 || sz > 1024 * 1024) {
        if (f) { fclose(f); }
        return -1;
    }
    cap = (size_t)sz + 8192;
    txt = (char *)malloc(cap);
    if (!txt) {
        if (f) { fclose(f); }
        return -1;
    }
    txt[0] = '\0';
    if (!f) {
        len += (size_t)_snprintf_s(txt + len, cap - len, _TRUNCATE,
                                   "# user.cfg - Spieler-Einstellungen (Launcher/Overlay), ueberschreibt sb_native.cfg\n");
    } else {
        while (fgets(line, sizeof line, f)) {
            char *nl = line + strcspn(line, "\r\n");
            int act;
            *nl = '\0';
            i = sb_cfg_line_act(line, keys, nk, done, &act); /* W664: erste Zeile ersetzen, Dubletten verwerfen */
            if (act == 1) {
                len += (size_t)_snprintf_s(txt + len, cap - len, _TRUNCATE, "%s=%s\n", keys[i], vals[i]);
                n++;
            } else if (act == 0) {
                len += (size_t)_snprintf_s(txt + len, cap - len, _TRUNCATE, "%s\n", line);
            }
        }
        fclose(f);
        f = NULL;
    }
    for (i = 0; i < nk; i++) {
        char hdr[48];
        if (done[i]) { continue; }
        _snprintf_s(hdr, sizeof hdr, _TRUNCATE, "[%s]", secs[i]);
        if (!strstr(txt, hdr)) { len += (size_t)_snprintf_s(txt + len, cap - len, _TRUNCATE, "%s\n", hdr); }
        len += (size_t)_snprintf_s(txt + len, cap - len, _TRUNCATE, "%s=%s\n", keys[i], vals[i]);
        n++;
    }
    if (fopen_s(&f, path, "w") != 0 || !f) {
        free(txt);
        return -1;
    }
    fwrite(txt, 1, len, f);
    fclose(f);
    free(txt);
    return n;
}

static int ov_save(void)
{
    const char *keys[OV_NKEYS], *secs[OV_NKEYS], *vals[OV_NKEYS];
    char vbuf[OV_NKEYS][64];
    size_t i;
    int n = 0;
    for (i = 0; i < OV_NKEYS; i++) {
        if (sb_ovl_loc_lock(kOvKeys[i].key, g_sba_loc, ov_loc_wide())) { continue; } /* W416: LoC-gesperrt -> Zeile der Datei bleibt */
        if (!g_sba_loc && strcmp(kOvKeys[i].key, SB_GP_LOC_REV_KEY) == 0) { continue; } /* W465: nur user_loc.cfg */
        if (!g_sba_loc && strcmp(kOvKeys[i].key, SB_GP_MSAA_REV_KEY) == 0) { continue; } /* W599: nur user_loc.cfg */
        if (!g_sba_loc && strcmp(kOvKeys[i].key, "shadow_sun") == 0) { continue; } /* W466: nur user_loc.cfg */
        if (!g_sba_loc && strcmp(kOvKeys[i].key, "loc_menu_glow") == 0) { continue; } /* W588: nur user_loc.cfg */
        keys[n] = kOvKeys[i].key;
        secs[n] = kOvKeys[i].sec;
        ov_key_value(kOvKeys[i].key, vbuf[n], sizeof vbuf[n]);
        vals[n] = vbuf[n];
        n++;
    }
    return sb_ovl_cfg_write(g_ov_save_path, n, keys, secs, vals);
}

/* ---- W633 ESC-SIMPLE: schlankes Menue speichert selbst ----
 * Beim Betreten der Einstellungen werden alle verwalteten Werte gemerkt; beim Verlassen (zurueck ins Spielmenue oder
 * Menue zu) wird bei einer Aenderung wie "Als Standard speichern" in dieselbe Datei geschrieben (user.cfg bzw.
 * user_loc.cfg), die der Launcher beim naechsten Oeffnen bzw. nach dem Spielende liest (W259 disk_refresh).
 * Testlaeufe ohne Spieler-cfg (SB_NO_USERCFG ohne SB_USER_CFG/overlay_save_path) schreiben nie. esc_advanced=1
 * behaelt das bisherige Verhalten (nur die Zeile "Als Standard speichern"). */
static char g_ov_snap[OV_NKEYS][64];
static int g_ov_snap_ok;

static void ov_snap_take(void)
{
    size_t k;
    for (k = 0; k < OV_NKEYS; k++) { ov_key_value(kOvKeys[k].key, g_ov_snap[k], sizeof g_ov_snap[k]); }
    g_ov_snap_ok = 1;
}

static int ov_autosave_path_ok(void)
{
    char ev[8];
    if (!g_ov_save_path[0]) { return 0; }
    if (g_cfg.overlay_save_path[0]) { return 1; }
    if (GetEnvironmentVariableA("SB_USER_CFG", ev, sizeof ev) > 0) { return 1; } /* run_once -usercfg */
    return GetEnvironmentVariableA("SB_NO_USERCFG", NULL, 0) == 0;
}

static void ov_autosave(const char *why)
{
    char now[64], chg[240];
    size_t k, cl = 0;
    int n = 0, ns;
    if (!g_ov_snap_ok) { return; }
    g_ov_snap_ok = 0;
    if (!ov_simple()) { return; }
    chg[0] = 0;
    for (k = 0; k < OV_NKEYS; k++) {
        ov_key_value(kOvKeys[k].key, now, sizeof now);
        if (strcmp(now, g_ov_snap[k]) == 0) { continue; }
        n++;
        if (cl + strlen(kOvKeys[k].key) + 2 < sizeof chg) {
            cl += (size_t)_snprintf_s(chg + cl, sizeof chg - cl, _TRUNCATE, "%s%s", cl ? " " : "", kOvKeys[k].key);
        }
    }
    if (!n) { return; }
    if (!ov_autosave_path_ok()) {
        HLOG_I("OVERLAY: %d Aenderung(en) nicht gespeichert (%s; Testlauf ohne Spieler-cfg: %s)", n, why, chg);
        return;
    }
    ns = ov_save();
    if (ns >= 0) {
        HLOG_I("OVERLAY: automatisch gespeichert -> %s (%s; %d Keys, geaendert %d: %s, f=%u)", g_ov_save_path, why, ns, n,
               chg, g_present_no);
    } else {
        HLOG_W("OVERLAY: automatisch speichern nach %s fehlgeschlagen (%s)", g_ov_save_path, why);
    }
}

/* ------------------------------------------------------------------ */
/* Tasten (Render-Thread)                                              */
/* ------------------------------------------------------------------ */
/* W291: Gruppe direkt waehlen (Seitenleiste, Test-Hook). tabrow=1: Fokus bleibt in der Seitenleiste. */
static void ov_page_set(int pg, int tabrow)
{
    if (pg < 0 || pg >= OG_N || !ov_grp_vis(pg)) { pg = ov_grp_first(); } /* W633: schlank ohne Schnell */
    g_ov_page = pg;
    g_ov_sel = tabrow ? -1 : 0;
    g_ov_dirty = 1;
    HLOG_I("OVERLAY: Seite -> %s (f=%u)", kOvGrp[g_ov_page].log, g_present_no);
}

/* W291: naechste/vorige sichtbare Gruppe (TAB, LB/RB, Seitenleiste hoch/runter) */
static void ov_page_step(int dir, int tabrow)
{
    int g = g_ov_page, k;
    for (k = 0; k < OG_N; k++) {
        g = (g + dir + OG_N) % OG_N;
        if (ov_grp_vis(g)) { break; }
    }
    ov_page_set(g, tabrow);
}

/* W291: n-te sichtbare Gruppe (Seitenleiste von oben), -1 = keine */
static int ov_grp_at(int n)
{
    int g;
    for (g = 0; g < OG_N; g++) {
        if (ov_grp_vis(g) && n-- == 0) { return g; }
    }
    return -1;
}

/* W188: Bildschirm wechseln (Render-Thread) */
/* W290 QUICK-SHOT: Aufnahme-Einstellungen des Fotomodus (eine Konfiguration mit dem Schnell-Screenshot) beim
 * Verlassen in user.cfg merken, wenn sie sich geaendert haben (Verfahren wie "Als Standard speichern"). */
static int g_ph_cfg0[9];
static void ov_ph_cfg_snap(int *v)
{
    v[6] = g_cfg.photo_fx; /* W559 */
    v[7] = sb_ggif_size_clamp(g_cfg.grain_gif_size); /* W886 KORN-GIF-INGAME: wie der Launcher ([photo]) */
    v[8] = sb_ggif_secs_clamp(g_cfg.grain_gif_secs);
    v[0] = g_cfg.photo_view;
    v[1] = sb_photo_size_eff();
    v[2] = g_cfg.photo_jpg;
    v[3] = g_cfg.photo_aspect;
    v[4] = g_cfg.photo_hud;
    v[5] = g_cfg.photo_cine_self; /* W445 */
}

static void ov_ph_persist(void)
{
    static const char *const keys[9] = { "photo_view", "photo_size", "photo_format", "photo_aspect", "photo_hud", "photo_cine_self",
                                         "photo_fx" /* W559 */, "grain_gif_size", "grain_gif_secs" /* W886 */ };
    static const char *const secs[9] = { "photo", "photo", "photo", "photo", "photo", "photo", "photo", "photo", "photo" };
    char b0[8], b1[8], b3[8], b5[12], b7[12], b8[12];
    const char *vals[9];
    int now[9], n;
    ov_ph_cfg_snap(now);
    if (memcmp(now, g_ph_cfg0, sizeof now) == 0) { return; }
    memcpy(g_ph_cfg0, now, sizeof now);
    if (!g_ov_save_path[0]) {
        HLOG_I("PHOTO: Einstellungen geaendert, kein Speicherpfad (user.cfg) - gelten bis zum Ende");
        return;
    }
    _snprintf_s(b0, sizeof b0, _TRUNCATE, "%d", now[0]);
    if (now[1] < 0) { _snprintf_s(b1, sizeof b1, _TRUNCATE, "%dk", -now[1]); }
    else { _snprintf_s(b1, sizeof b1, _TRUNCATE, "%d", now[1]); }
    _snprintf_s(b3, sizeof b3, _TRUNCATE, "%d", now[3]);
    vals[0] = b0;
    vals[1] = b1;
    vals[2] = now[2] ? "jpg" : "png";
    vals[3] = b3;
    vals[4] = now[4] ? "1" : "0";
    _snprintf_s(b5, sizeof b5, _TRUNCATE, "%d", now[5]);
    vals[5] = b5;
    vals[6] = now[6] ? "1" : "0"; /* W559 */
    _snprintf_s(b7, sizeof b7, _TRUNCATE, "%d", now[7]); /* W886 */
    _snprintf_s(b8, sizeof b8, _TRUNCATE, "%d", now[8]);
    vals[7] = b7;
    vals[8] = b8;
    n = sb_ovl_cfg_write(g_ov_save_path, 9, keys, secs, vals);
    if (n >= 0) { HLOG_I("PHOTO: Einstellungen gemerkt (photo_view=%s photo_size=%s photo_format=%s photo_aspect=%s photo_hud=%s photo_cine_self=%s)", b0, b1, vals[2], b3, vals[4], b5); }
    if (n >= 0) { HLOG_I("PHOTO: Effekte gemerkt (photo_fx=%s)", vals[6]); } /* W559: eigene Zeile, die obere bleibt gleich */
    if (n >= 0) { HLOG_I("PHOTO: Korn-GIF gemerkt (grain_gif_size=%s grain_gif_secs=%s)", b7, b8); } /* W886 */
    else { HLOG_W("PHOTO: Einstellungen merken fehlgeschlagen"); }
}

/* W715 Bot-Panel (Definitionen weiter unten) */
static int g_bt_exp, g_bt_hot;
static ULONGLONG g_bt_clear_until;
static int ov_bt_default_sel(void);

static void ov_screen(int sc, int sel)
{
    static const char *const nm[] = { "Einstellungen", "Spielmenue", "Beenden?", "Pause", "Feedback-Art",
                                      "Feedback-Text", "Feedback-Paket", "Fotomodus", "Alpha-Hinweis",
                                      "Return to main menu?", "Quick start", /* W590 */
                                      "Bots" }; /* W668 */
    if (g_pn_net && (sc == SC_PAUSED || sc == SC_PHOTO)) { /* W357: im Netzspiel gesperrt (haelt den Takt an) */
        ov_pn_hint(sc == SC_PHOTO ? 2 : 1);
        if (g_ov_scr == SC_PAUSED || g_ov_scr == SC_PHOTO) { ov_close("Netzspiel"); }
        return;
    }
    if (g_ov_scr != sc) {
        HLOG_I("MENU: Bildschirm -> %s (f=%u)", nm[sc], g_present_no);
        if (g_ov_scr == SC_PHOTO) { sb_photo_leave(); ov_ph_persist(); InterlockedExchange(&g_ph_keys, 0); } /* W195, W290 */
    }
    if (sc == SC_PHOTO && (g_ov_scr != sc || !sb_photo_active())) { /* W195: auch beim Wiederoeffnen (Bildschirm blieb SC_PHOTO) */
        sb_photo_ui_t pu;
        ov_ph_cfg_snap(g_ph_cfg0); /* W290 */
        sb_photo_enter();
        sb_photo_get(&pu);
        g_ph_tab = 0;
        g_ph_sel = 0;
        g_ph_last_shown = (int)pu.nshot; /* keine alte Statuszeile aus der vorigen Sitzung */
        g_ph_t = 0;
    }
    if (g_ov_scr == SC_SET && sc != SC_SET) { ov_autosave("Einstellungen verlassen"); } /* W633 */
    if (sc == SC_SET && !g_ov_snap_ok) { ov_snap_take(); }                              /* W633: Stand beim Betreten */
    if (sc != SC_WELCOME) { InterlockedExchange(&g_ov_welcome_on, 0); } /* W222 */
    if (sc == SC_MENU) { /* W590: Eintrag je Spielzustand (Spiel steht im Menue, Zustand bleibt) */
        int c = g_pn_net ? SBQ_CTX_NONE : sb_quick_ctx();
        if (c == SBQ_CTX_QUICK && !g_cfg.sb_quickstart) { c = SBQ_CTX_NONE; } /* W600: Quick start vorerst aus (sb_quickstart=1 zeigt ihn) */
        if (c != g_ov_mgame) { HLOG_I("MENU: Spielmenue-Eintrag %s (f=%u)", c == SBQ_CTX_RETURN ? "Return to main menu" :
                                       c == SBQ_CTX_QUICK ? "Quick start" : "aus", g_present_no); }
        g_ov_mgame = c;
        g_ov_mbots = loc_botui_avail(); /* W668: Bot-Overlay nur in LoC-System-Link-Lobbys/-Missionen */
        ov_mrows_build();
        sel = ov_mi_row(sel);
    }
    if (sc == SC_BOTS && g_ov_scr != SC_BOTS) { /* W715: Bot-Panel - Auswahl auf + Bot bzw. den aufgeklappten Bot */
        g_ov_scr = sc;
        g_bt_hot = 0;
        g_bt_clear_until = 0;
        sel = ov_bt_default_sel();
    }
    g_ov_scr = sc;
    g_ov_msel = sel;
    g_ov_status[0] = 0; /* Statuszeile gehoert zum Bildschirm */
    g_ov_status_until = 0;
    if (sc == SC_SET) {
        g_ov_sel = 0;
    }
    InterlockedExchange(&g_ov_textmode, sc == SC_FBTEXT);
    g_ov_dirty = 1;
}

/* W193 PAUSE-LIVE: "Menue kurz ausblenden" - gehaltene Taste (menu_peek_key) blendet das
 * Panel aus, das Menue bleibt offen (Eingabesperre, Pause). UI-Thread setzt, Zeichnen liest. */
static volatile LONG g_ov_peek;
static int g_ov_peek_vk = -2; /* -2 = noch nicht gelesen, 0 = aus */
static int ov_is_pause_vk(int vk);
static int ov_peek_vk(void)
{
    if (g_ov_peek_vk == -2) {
        const char *k = g_cfg.menu_peek_key;
        int vk = (!k[0] || _stricmp(k, "OFF") == 0 || strcmp(k, "0") == 0) ? 0 : imap_key_name(k);
        if (vk < 0) {
            HLOG_W("MENU: menu_peek_key '%s' unbekannt - Ausblenden aus", k);
            vk = 0;
        }
        if (vk == VK_ESCAPE || vk == VK_RETURN || vk == VK_SPACE || vk == VK_TAB || vk == VK_UP || vk == VK_DOWN ||
            vk == VK_LEFT || vk == VK_RIGHT || vk == VK_BACK || vk == 'B' || ov_is_pause_vk(vk)) {
            HLOG_W("MENU: menu_peek_key '%s' ist eine Menue-Taste - Ausblenden aus", k);
            vk = 0;
        }
        g_ov_peek_vk = vk;
    }
    return g_ov_peek_vk;
}

static void ov_close(const char *why)
{
    HLOG_I("MENU: zu (%s, f=%u)", why, g_present_no);
    if (g_ov_scr == SC_PHOTO) { sb_photo_leave(); ov_ph_persist(); InterlockedExchange(&g_ph_keys, 0); InterlockedExchange(&g_ph_drag, 0); } /* W195, W290 */
    InterlockedExchange(&g_ov_textmode, 0);
    InterlockedExchange(&g_ov_peek, 0); /* W193 */
    InterlockedExchange(&g_ov_welcome_on, 0); /* W222 */
    g_ov_notice_on = 0; /* W254 */
    g_ov_undo = 0; /* W291: "Rueckgaengig" gilt nur, solange das Menue offen ist */
    InterlockedExchange(&g_ov_open, 0);
}

/* W291: Zeile k waehlbar? (Info-Zeilen ueberspringt die Auswahl) */
static int ov_sel_ok(int k)
{
    return k >= 0 && k < ov_nrows() && !ov_row_info(ov_row(k));
}

/* W291: Speichern (wie bisher OI_SAVE) */
static void ov_do_save(void)
{
    int ns = ov_save();
    if (ns >= 0) {
        HLOG_I("OVERLAY: gespeichert -> %s (%d Keys, f=%u)", g_ov_save_path, ns, g_present_no);
        ov_log_values("gespeichert");
        ov_log_shader("gespeichert");
        ov_log_shader2("gespeichert");
        ov_log_fx("gespeichert");
        ov_status_key("ovl.st_saved");
    } else {
        HLOG_W("OVERLAY: Speichern nach %s fehlgeschlagen", g_ov_save_path);
        ov_status_key("ovl.st_savefail");
    }
}

/* W291: zurueck ins Spielmenue (game_menu=0: zu wie W118) */
static void ov_set_back(const char *why)
{
    if (g_cfg.game_menu) { ov_screen(SC_MENU, MI_SETTINGS); }
    else { ov_close(why); }
}

/* Einstellungen (W291: Seitenleiste + Gruppen). g_ov_sel = -1: Fokus in der Seitenleiste. */
static void ov_key_set(int vk)
{
    int n = ov_nrows(), k;
    switch (vk) {
    case VK_UP:
        if (g_ov_sel < 0) { ov_page_step(-1, 1); break; }
        for (k = g_ov_sel - 1; k >= 0 && !ov_sel_ok(k); k--) {}
        g_ov_sel = k; /* ueber der ersten Zeile: Seitenleiste */
        g_ov_dirty = 1;
        break;
    case VK_DOWN:
        if (g_ov_sel < 0) { ov_page_step(+1, 1); break; }
        for (k = g_ov_sel + 1; k < n && !ov_sel_ok(k); k++) {}
        if (k >= n) { for (k = 0; k < n && !ov_sel_ok(k); k++) {} } /* Umlauf in der Liste */
        g_ov_sel = k < n ? k : 0;
        g_ov_dirty = 1;
        break;
    case VK_LEFT:
        if (g_ov_sel >= 0) { ov_change(ov_row(g_ov_sel), -1); }
        break;
    case VK_RIGHT:
        if (g_ov_sel < 0) { g_ov_sel = 0; g_ov_dirty = 1; } /* Seitenleiste -> Liste */
        else { ov_change(ov_row(g_ov_sel), +1); }
        break;
    case VK_TAB: /* W291: naechste sichtbare Gruppe */
        ov_page_step(+1, g_ov_sel < 0);
        break;
    case OK_BTAB: /* W188: Umschalt+TAB / Pad LB */
        ov_page_step(-1, g_ov_sel < 0);
        break;
    case VK_ESCAPE:
        ov_set_back("ESC");
        break;
    case VK_RETURN:
    case VK_SPACE: {
        int it = g_ov_sel < 0 ? -1 : ov_row(g_ov_sel);
        if (it < 0) { /* Seitenleiste: in die Liste */
            g_ov_sel = 0;
            g_ov_dirty = 1;
        } else if (it == OI_SAVE) {
            ov_do_save();
        } else if (it == OI_CLOSE) {
            ov_set_back("Schliessen");
        } else if (it == OI_RESET) { /* W291: Auf Original / Zurueck zum Original / Rueckgaengig / Alles aus */
            if (g_ov_page == OG_QUICK && g_ov_undo) { ov_undo(); }
            else { ov_reset(g_ov_page); }
            g_ov_dirty = 1;
        } else if (it == OI_ADV) { /* W291: auf-/zuklappen */
            ov_change(OI_ADV, g_ov_adv[g_ov_page] ? -1 : +1);
        } else if (it == OI_SLCOMMIT) { /* W190: bewusste Aktion, zweites ENTER bestaetigt */
            ov_sl_commit();
        } else {
            ov_change(it, +1);
        }
        break;
    }
    case 'B': /* W291: Vergleich (B) nur mit sichtbarer Debug-Gruppe */
        if (ov_grp_vis(OG_DEBUG)) {
            ov_change(OI_ABCMP, +1);
            g_ov_dirty = 1;
        }
        break;
    default:
        break;
    }
}

/* W668 BOT-NEXT: Zeilen der Bot-Liste - je Bot eine Zeile, dann "Bot hinzufuegen" (nur bearbeitbar und Platz frei), dann
 * "Zurueck". *r = Liste des Matches (darf NULL sein); *add_row/*back_row = Zeile oder -1. Rueckgabe: Zeilenzahl. */
/* W715 BOT-OVERLAY-UX: Bot-Panel (SC_BOTS) - kompakte Liste am linken Rand, je Bot eine Zeile mit Zahnrad (klappt die
 * Einstellungen auf) und Entfernen, Gruppen je Seite mit "+", unten + Bot / Auffuellen / Alle entfernen / Schliessen.
 * Zeilen: loc_botpanel_rule.h (rein), Liste: loc_botui.c, Zeichnen: ov_paint_bots. */
static int g_bt_exp = -1;              /* aufgeklappter Eintrag (-1 = keiner) */
static int g_bt_last_sk = -1;          /* zuletzt gewaehlte Staerke (-1 = letzter Bot bzw. Veteran) */
static int g_bt_fill_sk = -1;          /* Staerke fuer "Auffuellen" (-1 = wie g_bt_last_sk) */
static ULONGLONG g_bt_clear_until;     /* "Alle entfernen": zweiter Druck bis dahin bestaetigt */
static int g_bt_hot;                   /* Maus-Zone der gewaehlten Zeile (BTZ_*) */
static int g_rel_bt_z1, g_rel_bt_z2, g_rel_bt_val; /* Panel-x: Zahnrad/Plus-Zone, Entfernen-Zone, Wertspalte */
enum { BTZ_TEXT = 0, BTZ_GEAR, BTZ_DEL, BTZ_VLEFT, BTZ_VRIGHT };

typedef struct {
    lbr_roster r;
    int st, edit, br, flip, fresh, ha, he; /* ha/he: Menschen auf der Seite des Hosts / Gegenseite */
    int vside[LBR_MAX];                    /* Seite je Bot aus eigener Sicht (0 Gegner, 1 Verbuendet) */
    int n;
    lbp_row row[LBP_MAXROWS];
} ov_bt_view;

static void ov_bt_view_get(ov_bt_view *v)
{
    int k, hb = 0;
    loc_botui_get(&v->r, NULL);
    v->st = loc_botui_status();
    v->edit = v->st == LBU_EDIT;
    v->fresh = loc_bot_lobby_humans(&v->ha, &v->he, &hb);
    loc_botui_view(&v->flip, &v->br);
    for (k = 0; k < v->r.n; k++) {
        v->vside[k] = loc_rule_bots_view_side(v->r.b[k].side, v->flip, v->br) == LBR_SIDE_ALLY;
    }
    if (g_bt_exp >= v->r.n) { g_bt_exp = -1; }
    v->n = lbp_rows(v->r.n, v->vside, v->br, g_bt_exp, v->edit, v->row, LBP_MAXROWS);
}

static int ov_bt_skill_now(const lbr_roster *r)
{
    if (g_bt_last_sk >= 0 && g_bt_last_sk < LBR_SK_N) { return g_bt_last_sk; }
    return r->n > 0 ? r->b[r->n - 1].skill : LBR_SK_VETERAN; /* Nutzer: zuletzt gewaehlt bzw. Veteran */
}

static int ov_bt_fill_skill(const lbr_roster *r)
{
    return g_bt_fill_sk >= 0 && g_bt_fill_sk < LBR_SK_N ? g_bt_fill_sk : ov_bt_skill_now(r);
}

/* Liste aendern (nur bearbeitbar); sonst Statuszeile mit dem Grund */
static int ov_bt_apply(const lbr_roster *r)
{
    int st = loc_botui_status();
    if (st != LBU_EDIT || !loc_botui_set(r)) {
        ov_status_key(loc_botui_status_key(st == LBU_EDIT ? LBU_MISSION : st));
        return 0;
    }
    g_ov_dirty = 1;
    return 1;
}

/* Auswahl nach einer Aenderung auf (kind, bot, sub) setzen */
static void ov_bt_select(int kind, int bot, int sub)
{
    ov_bt_view v;
    int old = g_ov_msel;
    ov_bt_view_get(&v);
    g_ov_msel = lbp_keep(v.row, v.n, kind, bot, sub, old);
    g_ov_dirty = 1;
}

static void ov_status_u8(const char *u8)
{
    wchar_t b[160];
    ov_wu8(b, 160, u8);
    ov_status(b);
}

static void ov_bt_status_added(const lbr_bot *b, int flip, int br)
{
    char nb[160], vl[64];
    lbr_vt_label(b, sb_lang, vl, (int)sizeof vl);
    _snprintf_s(nb, sizeof nb, _TRUNCATE, LT("ovl.bt_added"), LT(lbr_side_key(loc_rule_bots_view_side(b->side, flip, br))),
                LT(lbr_skill_key(b->skill)), vl);
    ov_status_u8(nb);
}

/* + in einer Gruppe (Seite aus eigener Sicht = Seite der Liste, nur der Host bearbeitet) */
static void ov_bt_add_side(const ov_bt_view *v, int vside)
{
    lbr_roster r = v->r;
    int side = vside ? LBR_SIDE_ALLY : LBR_SIDE_ENEMY;
    if (!v->edit) { ov_status_key(loc_botui_status_key(v->st)); return; }
    if (v->br) { side = LBR_SIDE_ENEMY; }
    if (lbr_free(&r, v->ha, v->he, v->br, side) <= 0 || !lbr_add(&r, side, LBR_VT_RANDOM, ov_bt_skill_now(&r))) {
        ov_status_key(r.n >= LBR_MAX ? "ovl.bt_full" : "ovl.bt_full_side");
        return;
    }
    if (ov_bt_apply(&r)) {
        HLOG_I("MENU: Bot hinzugefuegt (Seite %s, %d, f=%u)", side == LBR_SIDE_ALLY ? "Verbuendet" : "Gegner", r.n, g_present_no);
        ov_bt_status_added(&r.b[r.n - 1], v->flip, v->br);
        ov_bt_select(LBP_R_BOT, r.n - 1, -1);
    }
}

/* + Bot: Seite mit weniger VTs, Staerke zuletzt gewaehlt, VT zufaellig; open = gleich aufklappen */
static void ov_bt_add_smart(const ov_bt_view *v, int open)
{
    lbr_roster r = v->r;
    int i;
    if (!v->edit) { ov_status_key(loc_botui_status_key(v->st)); return; }
    i = lbr_add_smart(&r, v->ha, v->he, v->br, ov_bt_skill_now(&r));
    if (i < 0) { ov_status_key("ovl.bt_full"); return; }
    if (!ov_bt_apply(&r)) { return; }
    HLOG_I("MENU: Bot hinzugefuegt (+ Bot, Seite %s, Menschen %d/%d, %d Bots, f=%u)",
           r.b[i].side == LBR_SIDE_ALLY ? "Verbuendet" : "Gegner", v->ha, v->he, r.n, g_present_no);
    ov_bt_status_added(&r.b[i], v->flip, v->br);
    if (open) {
        g_bt_exp = i;
        ov_bt_select(LBP_R_SUB, i, v->br ? LBP_S_SKILL : LBP_S_SIDE);
    } else {
        ov_bt_select(LBP_R_ADD, -1, -1);
    }
}

static void ov_bt_fill(const ov_bt_view *v)
{
    lbr_roster r = v->r;
    int n;
    char nb[96];
    if (!v->edit) { ov_status_key(loc_botui_status_key(v->st)); return; }
    n = lbr_fill(&r, v->ha, v->he, v->br, ov_bt_fill_skill(&r));
    if (n <= 0) { ov_status_key("ovl.bt_full"); return; }
    if (!ov_bt_apply(&r)) { return; }
    HLOG_I("MENU: Bots aufgefuellt (+%d, Staerke %d, Menschen %d/%d, BR %d, f=%u)", n, ov_bt_fill_skill(&r), v->ha, v->he,
           v->br, g_present_no);
    _snprintf_s(nb, sizeof nb, _TRUNCATE, LT("ovl.bt_filled"), n);
    ov_status_u8(nb);
    ov_bt_select(LBP_R_FILL, -1, -1);
}

static void ov_bt_clear(const ov_bt_view *v)
{
    lbr_roster r = v->r;
    ULONGLONG now = GetTickCount64();
    if (!v->edit) { ov_status_key(loc_botui_status_key(v->st)); return; }
    if (now >= g_bt_clear_until) { /* erster Druck: nachfragen */
        g_bt_clear_until = now + 3000u;
        ov_status_key("ovl.bt_clear_q");
        return;
    }
    g_bt_clear_until = 0;
    lbr_clear(&r, v->r.seed);
    if (!ov_bt_apply(&r)) { return; }
    HLOG_I("MENU: alle Bots entfernt (f=%u)", g_present_no);
    g_bt_exp = -1;
    ov_status_key("ovl.bt_cleared");
    ov_bt_select(LBP_R_ADD, -1, -1);
}

static void ov_bt_remove(const ov_bt_view *v, int i)
{
    lbr_roster r = v->r;
    int old = g_ov_msel;
    if (!v->edit) { ov_status_key(loc_botui_status_key(v->st)); return; }
    if (i < 0 || i >= r.n || !lbr_remove(&r, i) || !ov_bt_apply(&r)) { return; }
    HLOG_I("MENU: Bot %d entfernt (f=%u)", i + 1, g_present_no);
    if (g_bt_exp == i) { g_bt_exp = -1; }
    else if (g_bt_exp > i) { g_bt_exp--; }
    { /* naechster Bot an derselben Stelle, sonst die Zeile davor */
        ov_bt_view w;
        ov_bt_view_get(&w);
        g_ov_msel = old < w.n ? old : w.n - 1;
        if (w.row[g_ov_msel].kind != LBP_R_BOT && g_ov_msel > 0 && w.row[g_ov_msel - 1].kind == LBP_R_BOT) { g_ov_msel--; }
    }
    g_ov_dirty = 1;
}

/* Unterzeile sub des Eintrags i um dir weiterschalten */
static void ov_bt_change(const ov_bt_view *v, int i, int sub, int dir)
{
    static const int fmap[LBP_S_N] = { LBR_F_SIDE, LBR_F_SKILL, LBR_F_VT, LBR_F_ONE, LBR_F_PRESET, -1 };
    lbr_roster r = v->r;
    if (i < 0 || i >= r.n || sub < 0 || sub >= LBP_S_N || fmap[sub] < 0) { return; }
    if (!v->edit) { ov_status_key(loc_botui_status_key(v->st)); return; }
    if (sub == LBP_S_PRESET && r.b[i].vt != LBR_VT_SINGLE) { ov_status_key("ovl.bt_ld_need_one"); return; }
    if (sub == LBP_S_SIDE && !v->br && r.b[i].side == LBR_SIDE_ENEMY && lbr_free(&r, v->ha, v->he, 0, LBR_SIDE_ALLY) <= 0 &&
        v->fresh) { ov_status_key("ovl.bt_full_side"); return; }
    if (sub == LBP_S_SIDE && !v->br && r.b[i].side == LBR_SIDE_ALLY && lbr_free(&r, v->ha, v->he, 0, LBR_SIDE_ENEMY) <= 0 &&
        v->fresh) { ov_status_key("ovl.bt_full_side"); return; }
    lbr_cycle(&r.b[i], fmap[sub], dir);
    if (sub == LBP_S_SKILL) { g_bt_last_sk = r.b[i].skill; } /* + Bot nimmt die zuletzt gewaehlte Staerke */
    if (ov_bt_apply(&r)) { ov_bt_select(LBP_R_SUB, i, sub); } /* Seitenwechsel: Bot wandert in die andere Gruppe */
}

static void ov_bt_toggle(int i)
{
    g_bt_exp = g_bt_exp == i ? -1 : i;
    HLOG_I("MENU: Bot %d %s (f=%u)", i + 1, g_bt_exp == i ? "aufgeklappt" : "zugeklappt", g_present_no);
    ov_bt_select(LBP_R_BOT, i, -1);
}

static void ov_bt_close(void)
{
    g_bt_clear_until = 0;
    if (g_bt_from_menu) { ov_screen(SC_MENU, MI_BOTS); } else { ov_close("Bots"); }
}

/* Enter/A bzw. Klick auf eine Zeile (zone = BTZ_*) */
static void ov_bt_activate(int k, int zone)
{
    ov_bt_view v;
    const lbp_row *rw;
    ov_bt_view_get(&v);
    if (k < 0 || k >= v.n) { return; }
    rw = &v.row[k];
    if (rw->kind != LBP_R_CLEAR) { g_bt_clear_until = 0; }
    switch (rw->kind) {
    case LBP_R_HEAD: ov_bt_add_side(&v, rw->bot); break;
    case LBP_R_BOT:
        if (zone == BTZ_DEL && v.edit) { ov_bt_remove(&v, rw->bot); }
        else { ov_bt_toggle(rw->bot); }
        break;
    case LBP_R_SUB:
        if (rw->sub == LBP_S_REMOVE) { ov_bt_remove(&v, rw->bot); }
        else { ov_bt_change(&v, rw->bot, rw->sub, zone == BTZ_VLEFT ? -1 : +1); }
        break;
    case LBP_R_ADD: ov_bt_add_smart(&v, zone == BTZ_GEAR || zone == BTZ_DEL); break;
    case LBP_R_FILL:
        if (zone == BTZ_VLEFT || zone == BTZ_VRIGHT) {
            g_bt_fill_sk = (ov_bt_fill_skill(&v.r) + (zone == BTZ_VLEFT ? LBR_SK_N - 1 : 1)) % LBR_SK_N;
            g_ov_dirty = 1;
        } else {
            ov_bt_fill(&v);
        }
        break;
    case LBP_R_CLEAR: ov_bt_clear(&v); break;
    default: ov_bt_close(); break;
    }
}

/* Links/Rechts (bzw. Mausrad ueber einem Wert): dir -1/+1 */
static void ov_bt_side_key(int k, int dir)
{
    ov_bt_view v;
    const lbp_row *rw;
    ov_bt_view_get(&v);
    if (k < 0 || k >= v.n) { return; }
    rw = &v.row[k];
    switch (rw->kind) {
    case LBP_R_BOT: /* rechts = aufklappen (in die erste Unterzeile), links = zuklappen */
        if (dir > 0 && g_bt_exp != rw->bot) { g_bt_exp = rw->bot; ov_bt_select(LBP_R_SUB, rw->bot, v.br ? LBP_S_SKILL : LBP_S_SIDE); }
        else if (dir < 0 && g_bt_exp == rw->bot) { ov_bt_toggle(rw->bot); }
        break;
    case LBP_R_SUB:
        if (rw->sub != LBP_S_REMOVE) { ov_bt_change(&v, rw->bot, rw->sub, dir); }
        break;
    case LBP_R_HEAD: if (dir > 0) { ov_bt_add_side(&v, rw->bot); } break;
    case LBP_R_ADD: if (dir > 0) { ov_bt_add_smart(&v, 1); } break;
    case LBP_R_FILL: ov_bt_activate(k, dir < 0 ? BTZ_VLEFT : BTZ_VRIGHT); break;
    default: break;
    }
}

/* Mauszeiger (Backbuffer) -> Zone in der Zeile k */
static int ov_hit_row(int x, int y);
static int ov_bt_zone(const ov_bt_view *v, int k, int x)
{
    int rx = x - g_hit_x0, kind;
    if (k < 0 || k >= v->n) { return BTZ_TEXT; }
    kind = v->row[k].kind;
    if ((kind == LBP_R_SUB && v->row[k].sub != LBP_S_REMOVE) || kind == LBP_R_FILL) {
        if (rx >= g_rel_bt_val) { return rx < g_rel_bt_val + (g_hit_w - g_rel_bt_val) / 2 ? BTZ_VLEFT : BTZ_VRIGHT; }
        return BTZ_TEXT;
    }
    if (kind == LBP_R_BOT && v->edit && rx >= g_rel_bt_z2) { return BTZ_DEL; }
    if ((kind == LBP_R_BOT || kind == LBP_R_ADD || (kind == LBP_R_HEAD && v->edit)) && rx >= g_rel_bt_z1) { return BTZ_GEAR; }
    return BTZ_TEXT;
}

/* Tasten im Bot-Panel; 1 = verarbeitet */
static int ov_key_bots(int vk)
{
    ov_bt_view v;
    int n;
    ov_bt_view_get(&v);
    n = v.n;
    if (g_ov_msel >= n) { g_ov_msel = n - 1; }
    if (g_ov_msel < 0) { g_ov_msel = 0; }
    if (vk != VK_RETURN && vk != VK_SPACE) { g_bt_clear_until = 0; }
    if (vk == OK_WUP || vk == OK_WDN) { /* Mausrad: ueber einem Wert aendern, sonst Zeile wechseln */
        int r = ov_hit_row((int)g_ov_mx, (int)g_ov_my);
        if (r >= 0 && r < n && ((v.row[r].kind == LBP_R_SUB && v.row[r].sub != LBP_S_REMOVE) || v.row[r].kind == LBP_R_FILL)) {
            g_ov_msel = r;
            ov_bt_side_key(r, vk == OK_WDN ? +1 : -1);
            return 1;
        }
        vk = vk == OK_WUP ? VK_UP : VK_DOWN;
    }
    g_bt_hot = 0;
    switch (vk) {
    case VK_UP: g_ov_msel = (g_ov_msel + n - 1) % n; g_ov_dirty = 1; return 1;
    case VK_DOWN: g_ov_msel = (g_ov_msel + 1) % n; g_ov_dirty = 1; return 1;
    case VK_HOME: g_ov_msel = 0; g_ov_dirty = 1; return 1;
    case VK_END: g_ov_msel = n - 1; g_ov_dirty = 1; return 1;
    case VK_TAB: case OK_BTAB: g_ov_msel = lbp_tab(v.row, n, g_ov_msel, vk == VK_TAB ? +1 : -1); g_ov_dirty = 1; return 1;
    case VK_LEFT: case VK_RIGHT: ov_bt_side_key(g_ov_msel, vk == VK_LEFT ? -1 : +1); return 1;
    case VK_RETURN: case VK_SPACE: ov_bt_activate(g_ov_msel, BTZ_TEXT); return 1;
    case VK_DELETE: { /* Entfernen auf Bot-/Unterzeile */
        const lbp_row *rw = &v.row[g_ov_msel];
        if (rw->kind == LBP_R_BOT || rw->kind == LBP_R_SUB) { ov_bt_remove(&v, rw->bot); }
        return 1;
    }
    case VK_ESCAPE: /* aufgeklappt: erst zuklappen */
        if (g_bt_exp >= 0) { int e = g_bt_exp; g_bt_exp = -1; ov_bt_select(LBP_R_BOT, e, -1); }
        else { ov_bt_close(); }
        return 1;
    case OK_PSTART: ov_bt_close(); return 1;
    case OK_BOTS: ov_close("Bot-Taste"); return 1;
    default: return 0;
    }
}

/* Auswahl beim Oeffnen: aufgeklappter Bot (A auf der Lobby-Zeile), sonst "+ Bot" (Host) bzw. erster Bot */
static int ov_bt_default_sel(void)
{
    ov_bt_view v;
    int k;
    ov_bt_view_get(&v);
    if (g_bt_exp >= 0 && (k = lbp_find(v.row, v.n, LBP_R_BOT, g_bt_exp, -2)) >= 0) { return k; }
    if (v.edit && (k = lbp_find(v.row, v.n, LBP_R_ADD, -2, -2)) >= 0) { return k; }
    if ((k = lbp_find(v.row, v.n, LBP_R_BOT, -2, -2)) >= 0) { return k; }
    return v.n - 1;
}

static int ov_ph_nrows(void); /* W195 */
/* W188: Zeilenzahl der Menue-Bildschirme */
static int ov_scr_rows(void)
{
    switch (g_ov_scr) {
    case SC_MENU: return g_ov_mrows; /* W590, W668 */
    case SC_BOTS: { ov_bt_view v; ov_bt_view_get(&v); return v.n; } /* W715: Zeilen des Bot-Panels */
    case SC_QUIT: return 2;
    case SC_GAMEQ: return 2; /* W590: No / Yes */
    case SC_QUICK: return 3; /* W590: Training / Mission 01 / Back */
    case SC_PAUSED: return 2;
    case SC_FBKIND: return 3;
    case SC_FBTEXT: return 1;
    case SC_FBREVIEW: return 5;
    case SC_PHOTO: return ov_ph_nrows(); /* W195 */
    case SC_WELCOME: return 1; /* W222: "Weiter" */
    default: return ov_nrows();
    }
}

/* W188: Feedback-Paket anlegen (Render-Thread in der Pause: Spielbild liegt als Kopie vor) */
static void ov_fb_shot(void)
{
    char shot[700];
    _snprintf_s(shot, sizeof shot, _TRUNCATE, "%s\\screenshot.jpg", g_fb_pkg.dir);
    if (!g_sb_paused && g_pn_net) { /* W357: Netzspiel - Bild ohne Pause (Datei folgt asynchron) */
        g_fb_pkg.shot_ok = 0;
        g_fb_pkg.shot_w = g_fb_pkg.shot_h = 0;
        if (sb_render_snap_async(shot, 0, 0)) {
            g_pn_snap_owner = 1;
            HLOG_I("FEEDBACK: Netzspiel - Bild ohne Pause angefordert (f=%u)", g_present_no);
        } else {
            HLOG_W("FEEDBACK: Netzspiel - Bild nicht moeglich (Aufnahme belegt)");
        }
        return;
    }
    sb_ctx_enter();
    g_fb_pkg.shot_ok = sb_render_pause_jpg(shot, &g_fb_pkg.shot_w, &g_fb_pkg.shot_h);
    sb_ctx_leave();
}

static void ov_fb_create(void)
{
    g_fb_pending = 0;
    g_fb_text[g_fb_len] = 0;
    if (!g_fb_hot && !sb_feedback_begin(&g_fb_pkg, g_fb_kind)) {
        ov_status_key("ovl.st_fb_fail");
        return;
    }
    if (!g_fb_hot) { ov_fb_shot(); }
    g_fb_pkg.kind = g_fb_kind;
    if (!sb_feedback_finish(&g_fb_pkg, g_fb_text)) {
        ov_status_key("ovl.st_fb_fail");
        return;
    }
    if (g_cfg.overlay_test[0] && ov_dc) {
        static const wchar_t probe[] = L"\x00E4\x00F6\x00FC\x00DF\x00E9";
        WORD glyphs[5];
        unsigned i, have = 0;
        if (GetGlyphIndicesW(ov_dc, probe, 5, glyphs, GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR) {
            for (i = 0; i < 5; ++i) { if (glyphs[i] != 0xFFFF) { ++have; } }
        }
        HLOG_I("FEEDBACK test: Unicode-Fenster=%d lateinische_Glyphen=%u/5 UTF16-Einheiten=%u",
               IsWindowUnicode(sb_render_hwnd()), have, (unsigned)g_fb_len);
    }
    g_fb_have = 1;
    ov_screen(SC_FBREVIEW, 0);
}

/* W188: Auswahl in einem Menue-Bildschirm ausloesen */
static void ov_activate(int k)
{
    switch (g_ov_scr) {
    case SC_MENU:
        switch (ov_mi_at(k)) { /* W590: Zeile -> Eintrag */
        case MI_CONTINUE: ov_close("Weiter"); break;
        case MI_SETTINGS: ov_screen(SC_SET, 0); break;
        case MI_PHOTO: /* W195 PHOTO-MODE */
            if (!g_cfg.photo_mode || g_cfg.vr_enable || g_pn_net) { /* W357 */
                HLOG_I("MENU: Fotomodus nicht verfuegbar (%s, f=%u)", g_cfg.vr_enable ? "VR" : "photo_mode=0", g_present_no);
                ov_status_key(g_pn_net ? "ovl.pn_photo" : g_cfg.vr_enable ? "ovl.ph_st_vr" : "ovl.ph_st_off");
            } else {
                g_ph_from_menu = 1;
                ov_screen(SC_PHOTO, 0);
            }
            break;
        case MI_FEEDBACK: g_fb_hot = 0; ov_screen(SC_FBKIND, 0); break;
        case MI_QUIT: ov_screen(SC_QUIT, 0); break;
        case MI_GAME: ov_screen(g_ov_mgame == SBQ_CTX_RETURN ? SC_GAMEQ : SC_QUICK, 0); break; /* W590 */
        case MI_BOTS: g_bt_from_menu = 1; g_bt_exp = -1; ov_screen(SC_BOTS, 0); break; /* W668 */
        default: break;
        }
        break;
    case SC_BOTS: ov_bt_activate(k, BTZ_TEXT); break; /* W715 */
    case SC_GAMEQ: /* W590: Mission verlassen -> Neustart zum Titel, Fuehrung ins Hauptmenue */
        if (k == 1) {
            sb_quick_request(SBQ_REQ_RETURN);
            ov_close("Return to main menu");
        } else {
            ov_screen(SC_MENU, MI_GAME);
        }
        break;
    case SC_QUICK: /* W590: neuer Pilot im letzten Platz, Training oder Mission 01 */
        if (k == 0 || k == 1) {
            sb_quick_request(k == 0 ? SBQ_REQ_TRAINING : SBQ_REQ_MISSION1);
            ov_close("Quick start");
        } else {
            ov_screen(SC_MENU, MI_GAME);
        }
        break;
    case SC_QUIT:
        if (k == 1) {
            HWND h = sb_render_hwnd();
            HLOG_I("MENU: Beenden bestaetigt (f=%u) -> Fenster schliessen", g_present_no);
            if (h) { PostMessageA(h, WM_CLOSE, 0, 0); } /* gleicher Weg wie das Fenster-X (sb_wndproc) */
        } else {
            ov_screen(SC_MENU, MI_QUIT);
        }
        break;
    case SC_PAUSED:
        if (k == 0) { ov_close("Weiter (Pause)"); }
        else { ov_screen(SC_MENU, MI_CONTINUE); }
        break;
    case SC_FBKIND:
        if (k == 2) { ov_screen(SC_MENU, MI_FEEDBACK); break; }
        g_fb_kind = k;
        g_fb_len = 0;
        g_fb_text[0] = 0;
        g_fb_high = 0;
        HLOG_I("FEEDBACK: Art %s (f=%u)", k ? "Idee" : "Bug", g_present_no);
        ov_screen(SC_FBTEXT, 0);
        break;
    case SC_FBTEXT:
        if (g_sb_paused || g_pn_net) { ov_fb_create(); } /* W357: Netzspiel ohne Pause */
        else { g_fb_pending = 1; } /* Pause greift erst am Ende dieses Bildes */
        break;
    case SC_FBREVIEW:
        if (k == 0 || k == 1) {
            sb_feedback_open(&g_fb_pkg, sb_render_hwnd(), k == 0 ? 1 : 2, g_cfg.overlay_test[0] != 0);
            ov_status_key(k == 0 ? "ovl.st_fb_opened" : "ovl.st_fb_folder");
        } else if (k == 3) {
            sb_ctx_enter();
            if (sb_clip_start(g_fb_pkg.dir)) {
                g_fb_pkg.clip = 0;
                g_fb_pkg.clip_bytes = g_fb_pkg.clip_w = g_fb_pkg.clip_h = 0;
                ov_close("Clip aufnehmen");
                sb_pause_request(0, "Clip aufnehmen");
            } else { ov_status_key(sb_clip_lowmem() ? "ovl.clip_lowmem" : "ovl.clip_fail"); } /* W817 */
            sb_ctx_leave();
        } else if (k == 4) {
            sb_clip_remove(g_fb_pkg.dir);
            g_fb_pkg.clip = 0; g_fb_pkg.clip_bytes = g_fb_pkg.clip_w = g_fb_pkg.clip_h = 0;
            sb_feedback_finish(&g_fb_pkg, g_fb_text);
            HLOG_I("CLIP: removed");
        } else {
            ov_screen(SC_MENU, MI_FEEDBACK);
        }
        break;
    default:
        break;
    }
    g_ov_dirty = 1;
}

/* W188: Menue-Bildschirme (alles ausser Einstellungen) */
static void ov_key_menu(int vk)
{
    int n = ov_scr_rows();
    if (g_ov_scr == SC_FBTEXT) {
        if (vk & OK_CHAR) {
            wchar_t c = (wchar_t)(vk & 0xFFFF);
            if (c >= 0xD800 && c <= 0xDBFF) {
                g_fb_high = c; /* erst komplette Codepoints ins Textfeld */
            } else {
                if (c >= 0xDC00 && c <= 0xDFFF) {
                    if (g_fb_high && g_fb_len <= 158) {
                        g_fb_text[g_fb_len++] = g_fb_high;
                        g_fb_text[g_fb_len++] = c;
                    }
                } else if (c >= 32 && c != 127 && g_fb_len < 160) {
                    g_fb_text[g_fb_len++] = c;
                }
                g_fb_high = 0; /* isolierte Surrogate verwerfen */
                g_fb_text[g_fb_len] = 0;
            }
            g_ov_dirty = 1;
            return;
        }
        if (vk == VK_BACK) {
            g_fb_high = 0;
            if (g_fb_len > 0) {
                wchar_t last = g_fb_text[--g_fb_len];
                if (last >= 0xDC00 && last <= 0xDFFF && g_fb_len > 0) { --g_fb_len; }
                g_fb_text[g_fb_len] = 0;
            }
            g_ov_dirty = 1;
            return;
        }
    } else if (vk & OK_CHAR) {
        return;
    }
    if (g_ov_scr == SC_BOTS && ov_key_bots(vk)) { return; } /* W715: Bot-Panel */
    switch (vk) {
    case VK_UP: case OK_WUP:
        g_ov_msel = (g_ov_msel + n - 1) % n;
        g_ov_dirty = 1;
        break;
    case VK_DOWN: case OK_WDN:
        g_ov_msel = (g_ov_msel + 1) % n;
        g_ov_dirty = 1;
        break;
    case VK_LEFT: case VK_RIGHT:
        if (g_ov_scr == SC_QUIT || g_ov_scr == SC_GAMEQ) { g_ov_msel = !g_ov_msel; g_ov_dirty = 1; } /* W590 */
        break;
    case VK_RETURN: case VK_SPACE:
        ov_activate(g_ov_msel);
        break;
    case VK_ESCAPE:
        switch (g_ov_scr) {
        case SC_MENU: ov_close("ESC"); break;
        case SC_QUIT: ov_screen(SC_MENU, MI_QUIT); break;
        case SC_GAMEQ: case SC_QUICK: ov_screen(SC_MENU, MI_GAME); break; /* W590 */
        case SC_PAUSED:
            if (g_cfg.game_menu) { ov_screen(SC_MENU, MI_CONTINUE); } else { ov_close("ESC (Pause)"); }
            break;
        case SC_FBKIND: ov_screen(SC_MENU, MI_FEEDBACK); break;
        case SC_FBTEXT: g_fb_pending = 0; ov_screen(SC_FBKIND, g_fb_kind); break;
        case SC_FBREVIEW: ov_screen(SC_MENU, MI_FEEDBACK); break;
        default: break;
        }
        break;
    case OK_PSTART: /* Pad START: im Menue/Pause = weiter, sonst zurueck */
        if (g_ov_scr == SC_MENU || g_ov_scr == SC_PAUSED) { ov_close("START"); }
        else { ov_key_menu(VK_ESCAPE); }
        break;
    case OK_PAUSE:
        if (g_ov_scr == SC_PAUSED) { ov_close("Pause-Taste"); }
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ */
/* W195 PHOTO-MODE: Foto-Panel (Bildschirm SC_PHOTO, Render-Thread)     */
/* ------------------------------------------------------------------ */
/* W290: PR_VIEW (vorher PR_COCKPIT) = Ansicht wie im Spiel / ohne Cockpit / nur Aussenwelt; PR_MECH und PR_SHADER
 * stehen nicht mehr im Panel (tote Zeile bzw. Grafik-Einstellung des ESC-Menues). */
enum { PR_VIEW, PR_FREECAM, PR_MECH, PR_RES, PR_FMT, PR_SHOT, PR_BACK, PR_YAW, PR_PITCH, PR_DIST, PR_RESET, PR_ASPECT, PR_MFX, PR_SHADER,
       PR_HUD /* W290: HUD im Foto an/aus (Monitor-Effekt bleibt) */,
       PR_CSELF /* W445: Reichweite eigene VT-Teile (nur Cinematic) */,
       PR_FX /* W559 SHOT-POSTFX: Effekte wie auf dem Bildschirm / sauber */,
       PR_GG_SIZE, PR_GG_SECS /* W886 KORN-GIF-INGAME: Korn-GIF Groesse / Dauer ([photo] grain_gif_size/_secs, wie Launcher) */ };
static const int kPhRows0[] = { PR_VIEW, PR_ASPECT, PR_MFX, PR_HUD, PR_CSELF, PR_FREECAM, PR_RES, PR_FMT, PR_FX, PR_GG_SIZE,
                                PR_GG_SECS, PR_SHOT, PR_BACK };
static const int kPhRows1[] = { PR_FREECAM, PR_YAW, PR_PITCH, PR_DIST, PR_RESET, PR_SHOT, PR_BACK };
#define PH_NR0 ((int)(sizeof kPhRows0 / sizeof kPhRows0[0]))
#define PH_NR1 ((int)(sizeof kPhRows1 / sizeof kPhRows1[0]))
#define PH_NTABS 2

static int ov_ph_nrows(void)
{
    return g_ph_tab ? PH_NR1 : PH_NR0;
}

static int ov_ph_row(int k)
{
    return g_ph_tab ? kPhRows1[k] : kPhRows0[k];
}

static int ov_ph_enabled(int it, const sb_photo_ui_t *u)
{
    switch (it) {
    case PR_FREECAM: return u->rec;
    case PR_MECH: return 0; /* Studie Stufe 3: nicht umgesetzt (BERICHT W195) */
    case PR_ASPECT: return u->rec && u->world; /* W290: Bildformat nur bei "nur Aussenwelt" (W428: und Cinematic) */
    case PR_MFX: return !u->world && u->view != SB_PV_CINE; /* W290: Aussenwelt hat keinen Monitor; W428: Cinematic schaltet ihn ab */
    case PR_HUD: return !u->world && u->view != SB_PV_CINE && u->rec; /* W290: HUD aus braucht die Aufzeichnung */
    case PR_CSELF: return u->view == SB_PV_CINE && u->cine_ok; /* W445: nur Cinematic */
    case PR_FX: return !u->world; /* W559: "nur Aussenwelt" ist immer ohne Endbild-Nachbearbeitung */
    case PR_YAW: case PR_PITCH: case PR_DIST: case PR_RESET: return u->freecam;
    default: return 1;
    }
}

static int ov_photo_allowed(void)
{
    return g_cfg.photo_mode && !g_cfg.vr_enable && !g_pn_net; /* W357: nicht im Netzspiel */
}

static void ov_ph_back(const char *why)
{
    if (g_ph_from_menu && g_cfg.game_menu) { ov_screen(SC_MENU, MI_PHOTO); }
    else { ov_close(why); }
}

static void ov_ph_shot(void)
{
    if (sb_photo_stepping()) { ov_status_key("ovl.ph_st_step"); return; } /* W290 */
    if (sb_photo_request()) { ov_status_key("ovl.ph_st_busy"); }
    else { ov_status_key("ovl.ph_st_vr"); }
}

static void ov_ph_tab_set(int t)
{
    g_ph_tab = (t + PH_NTABS) % PH_NTABS;
    if (g_ph_sel >= ov_ph_nrows()) { g_ph_sel = ov_ph_nrows() - 1; }
    HLOG_I("PHOTO: Seite -> %s (f=%u)", g_ph_tab ? "Kamera" : "Foto", g_present_no);
    g_ov_dirty = 1;
}

static void ov_ph_change(int it, int dir)
{
    sb_photo_ui_t u;
    sb_photo_get(&u);
    switch (it) {
    case PR_VIEW: { /* W290: wie im Spiel -> ohne Cockpit -> nur Aussenwelt (ohne Aufzeichnung nicht); W428: -> Cinematic (nur SB) */
        int nv = u.cine_ok ? SB_PV_N : SB_PV_CINE;
        int v = (u.view + (dir < 0 ? nv - 1 : 1)) % nv;
        if (v >= SB_PV_WORLD && !u.rec) { v = dir < 0 ? SB_PV_FLAT : SB_PV_GAME; ov_status_key("ovl.ph_st_norec"); }
        sb_photo_set_view(v);
        if (sb_photo_stepping()) { ov_status_key("ovl.ph_st_step"); }
        else if (v == SB_PV_CINE) { ov_status_key("ovl.ph_st_cine"); } /* W428: was Cinematic tut */
        break;
    }
    case PR_FREECAM:
        if (!u.rec) { ov_status_key("ovl.ph_st_norec"); break; }
        sb_photo_set_freecam(!u.freecam);
        break;
    case PR_MFX: /* W290: die Live-Einstellung Monitor-Effekt (gilt weiter wie im ESC-Menue) */
        if (u.world || u.view == SB_PV_CINE) { ov_status_key(u.view == SB_PV_CINE ? "ovl.ph_st_cine" : "ovl.ph_st_mfx_world"); break; }
        sb_photo_set_effect(0, !u.monitor_fx);
        break;
    case PR_FX: /* W559 SHOT-POSTFX: wie auf dem Bildschirm <-> sauber (gilt fuer Fotomodus und Schnell-Screenshot) */
        if (u.world) { ov_status_key("ovl.ph_st_fx_world"); break; }
        g_cfg.photo_fx = g_cfg.photo_fx ? 0 : 1;
        HLOG_I("PHOTO: Effekte -> %s (f=%u)", g_cfg.photo_fx ? "wie gezeigt" : "sauber", g_present_no);
        ov_status_key(!g_cfg.photo_fx ? "ovl.ph_st_fx_clean" : kSbPhotoSize[u.size] != 1 ? "ovl.ph_st_fx_hi" : "ovl.ph_st_fx_screen");
        break;
    case PR_SHADER: sb_photo_set_effect(1, !u.shading); break;
    case PR_GG_SIZE: case PR_GG_SECS: { /* W886 KORN-GIF-INGAME: Stufen wie die Launcher-Listen (sb_ggif_opts.h), im Kreis */
        char t[400];
        wchar_t w[200];
        if (it == PR_GG_SIZE) { g_cfg.grain_gif_size = sb_ggif_size_step(g_cfg.grain_gif_size, dir); }
        else { g_cfg.grain_gif_secs = sb_ggif_secs_step(g_cfg.grain_gif_secs, dir); }
        HLOG_I("PHOTO: Korn-GIF -> Groesse %d, Dauer %d s (f=%u)", g_cfg.grain_gif_size, g_cfg.grain_gif_secs, g_present_no);
        sb_ggif_estimate_text(sb_ggif_size_index(g_cfg.grain_gif_size), g_cfg.grain_gif_secs, LT("gui.gg_est"),
                              LT("gui.gg_est_full"), LT("gui.gg_est_mem"), LT("gui.gg_dec")[0], t, sizeof t);
        ov_wu8(w, 200, t);
        ov_status(w); /* Satz zur Dateigroesse wie im Launcher */
        break;
    }
    case PR_HUD: /* W290 */
        if (u.world || u.view == SB_PV_CINE) { ov_status_key(u.view == SB_PV_CINE ? "ovl.ph_st_cine" : "ovl.ph_st_mfx_world"); break; }
        if (!u.rec) { ov_status_key("ovl.ph_st_norec"); break; }
        g_cfg.photo_hud = g_cfg.photo_hud ? 0 : 1;
        HLOG_I("PHOTO: HUD %s (f=%u)", g_cfg.photo_hud ? "an" : "aus", g_present_no);
        break;
    case PR_MECH: ov_status_key("ovl.ph_st_mech"); break;
    case PR_CSELF: { /* W445: Reichweite eigene VT-Teile (aus, 1,0 .. 12,0 in 0,5) */
        int v = g_cfg.photo_cine_self;
        if (u.view != SB_PV_CINE || !u.cine_ok) { ov_status_key("ovl.ph_st_cself"); break; }
        if (dir > 0) { v = v < SB_CSELF_LO ? SB_CSELF_LO : v + SB_CSELF_STEP; if (v > SB_CSELF_HI) { v = 0; } }
        else { v = v <= 0 ? SB_CSELF_HI : (v <= SB_CSELF_LO ? 0 : v - SB_CSELF_STEP); }
        if (v > 0) { v = SB_CSELF_LO + (v - SB_CSELF_LO + SB_CSELF_STEP / 2) / SB_CSELF_STEP * SB_CSELF_STEP; } /* auf das Raster */
        g_cfg.photo_cine_self = v;
        ov_status_key("ovl.ph_st_cself");
        HLOG_I("PHOTO: Reichweite eigene VT-Teile -> %d (f=%u)", v, g_present_no);
        break;
    }
    case PR_ASPECT: /* W290: 4:3 (wie Monitor) <-> breit (experimentell); "Ausschnitt" nur per cfg */
        if (!u.rec || !u.world) { ov_status_key("ovl.ph_st_aspect"); break; }
        sb_photo_set_aspect(u.aspect == 2 ? 1 : 2);
        break;
    case PR_RES: { /* W290: Fenster, 4K, 8K, x2, x4, x8 */
        int k, i = u.size;
        for (k = 0; k < SB_PHOTO_NSIZE; k++) {
            i = (i + (dir < 0 ? SB_PHOTO_NSIZE - 1 : 1)) % SB_PHOTO_NSIZE;
            if (u.savail[i]) { break; }
        }
        if (!u.savail[i]) { i = 0; }
        sb_photo_set_size(i);
        HLOG_I("PHOTO: Groesse -> %d (%ux%u, f=%u)", kSbPhotoSize[i], u.sw[i], u.sh[i], g_present_no);
        if (!u.rec) { ov_status_key("ovl.ph_st_norec"); }
        break;
    }
    case PR_FMT:
        sb_photo_set_jpg(!u.jpg);
        HLOG_I("PHOTO: Format -> %s (f=%u)", !u.jpg ? "JPG" : "PNG", g_present_no);
        break;
    case PR_YAW: if (u.freecam) { sb_photo_cam_move(-(float)dir * 5.0f, 0.0f, 0.0f, 0.0f, 0.0f); } break; /* rechts = +, Gieren positiv = links */
    case PR_PITCH: if (u.freecam) { sb_photo_cam_move(0.0f, (float)dir * 5.0f, 0.0f, 0.0f, 0.0f); } break;
    case PR_DIST: if (u.freecam) { sb_photo_cam_move(0.0f, 0.0f, (float)dir * 0.5f, 0.0f, 0.0f); } break;
    default: break;
    }
    g_ov_dirty = 1;
}

static void ov_ph_activate(int it)
{
    switch (it) {
    case PR_SHOT: ov_ph_shot(); break;
    case PR_BACK: ov_ph_back("Zurueck"); break;
    case PR_RESET: sb_photo_cam_reset(); break;
    default: ov_ph_change(it, +1); break;
    }
    g_ov_dirty = 1;
}

static void ov_key_photo(int vk)
{
    int n = ov_ph_nrows();
    if (vk & OK_CHAR) { return; }
    switch (vk) {
    case VK_UP: case OK_WUP: g_ph_sel = g_ph_sel < 0 ? n - 1 : g_ph_sel - 1; break;
    case VK_DOWN: case OK_WDN: g_ph_sel = g_ph_sel + 1 >= n ? -1 : g_ph_sel + 1; break;
    case VK_LEFT:
        if (g_ph_sel < 0) { ov_ph_tab_set(g_ph_tab - 1); } else { ov_ph_change(ov_ph_row(g_ph_sel), -1); }
        break;
    case VK_RIGHT:
        if (g_ph_sel < 0) { ov_ph_tab_set(g_ph_tab + 1); } else { ov_ph_change(ov_ph_row(g_ph_sel), +1); }
        break;
    case VK_TAB: ov_ph_tab_set(g_ph_tab + 1); break;
    case OK_BTAB: ov_ph_tab_set(g_ph_tab - 1); break;
    case VK_RETURN: case VK_SPACE:
        if (g_ph_sel < 0) { ov_ph_tab_set(g_ph_tab + 1); } else { ov_ph_activate(ov_ph_row(g_ph_sel)); }
        break;
    case VK_ESCAPE: ov_ph_back("ESC"); return;
    case OK_PSTART: ov_close("START"); return;
    case OK_PAUSE: ov_close("Pause-Taste"); return;
    case OK_PHOTO: case OK_PSHOT: ov_ph_shot(); break;
    default: break;
    }
    g_ov_dirty = 1;
}

/* Kamera-Schritt je Bild (Tasten, Maus-Ziehen, Pad) + Status der letzten Aufnahme */
static void ov_ph_tick(void)
{
    ULONGLONG now = GetTickCount64();
    float dt = g_ph_t ? (float)(now - g_ph_t) / 1000.0f : 0.0f;
    LONG k = g_ph_keys, mx = InterlockedExchange(&g_ph_mdx, 0), my = InterlockedExchange(&g_ph_mdy, 0);
    float yaw = 0.0f, pitch = 0.0f, f = 0.0f, r = 0.0f, up = 0.0f;
    sb_photo_ui_t u;
    g_ph_t = now;
    if (dt > 0.1f) { dt = 0.1f; }
    {
        int was = sb_photo_stepping();
        sb_photo_step_tick(); /* W290: Ansicht umschalten (Spiel laeuft kurz) */
        if (was && !sb_photo_stepping()) {
            sb_photo_ui_t u0;
            sb_photo_get(&u0);
            g_ov_status[0] = 0;
            if (u0.view == SB_PV_CINE) { ov_status_key("ovl.ph_st_cine"); } /* W428: nach dem Umschalten erklaeren */
            g_ov_dirty = 1;
        }
    }
    sb_photo_get(&u);
    { /* Zensus (Aufzeichnung ja/nein) kommt mit dem ersten Pausenbild: Panel dann neu zeichnen */
        static int last_rec = -1;
        if (u.rec != last_rec) { last_rec = u.rec; g_ov_dirty = 1; }
    }
    if (u.nshot != (unsigned)g_ph_last_shown) {
        wchar_t w[96];
        g_ph_last_shown = (int)u.nshot;
        if (u.last_ok > 0) {
            char nb[200];
            const char *sn = u.last_name; /* Anzeige ohne "Steelbound_JJJJ-MM-TT_" (Zeile bleibt kurz) */
            if (strncmp(sn, "Steelbound_", 11) == 0 && strlen(sn) > 22) { sn += 22; }
            _snprintf_s(nb, sizeof nb, _TRUNCATE, LT("ovl.ph_st_saved"), sn, u.last_w, u.last_h);
            ov_wu8(w, 96, nb);
            ov_status(w);
        } else {
            ov_status_key("ovl.ph_st_fail");
        }
    }
    if (!u.freecam) { return; }
    yaw = -(float)mx * 0.15f; /* nach rechts ziehen = nach rechts drehen (Gieren positiv = links) */
    pitch = -(float)my * 0.15f;
    if (k & PK_J) { yaw += 45.0f * dt; }
    if (k & PK_L) { yaw -= 45.0f * dt; }
    if (k & PK_I) { pitch += 45.0f * dt; }
    if (k & PK_K) { pitch -= 45.0f * dt; }
    if (k & PK_W) { f += 2.0f * dt; }
    if (k & PK_S) { f -= 2.0f * dt; }
    if (k & PK_D) { r += 2.0f * dt; }
    if (k & PK_A) { r -= 2.0f * dt; }
    if (k & PK_E) { up += 2.0f * dt; }
    if (k & PK_Q) { up -= 2.0f * dt; }
    { /* Pad: rechter Stick drehen, linker Stick fahren, Trigger hoch/runter (Totzone 25 %) */
        const int dz = 8192;
        if (g_ph_pad_rx > dz || g_ph_pad_rx < -dz) { yaw -= (float)g_ph_pad_rx / 32767.0f * 90.0f * dt; }
        if (g_ph_pad_ry > dz || g_ph_pad_ry < -dz) { pitch += (float)g_ph_pad_ry / 32767.0f * 60.0f * dt; }
        if (g_ph_pad_ly > dz || g_ph_pad_ly < -dz) { f += (float)g_ph_pad_ly / 32767.0f * 3.0f * dt; }
        if (g_ph_pad_lx > dz || g_ph_pad_lx < -dz) { r += (float)g_ph_pad_lx / 32767.0f * 3.0f * dt; }
        if (g_ph_pad_tr > 40 || g_ph_pad_tr < -40) { up += (float)g_ph_pad_tr / 255.0f * 2.0f * dt; }
    }
    if (yaw != 0.0f || pitch != 0.0f || f != 0.0f || r != 0.0f || up != 0.0f) {
        sb_photo_cam_move(yaw, pitch, f, r, up);
        g_ov_dirty = 1;
    }
}

/* ---- W291: Struktur-Selbsttest (Test-Hook CHECK) ---------------------------
 * Heimat-Schluessel je Zeile: die Zeile ist DIE Einstellung dieses Schluessels.
 * Sammelregler ohne eigene Heimat (ihre Einzelregler stehen unter Erweitert);
 * Monitor-Effekt und Texturen ersetzen ihre alten Zeilen und sind Heimat. */
static const char *ov_oi_home(int i)
{
    switch (i) {
    case OI_FPS: return "interp_fps";
    case OI_SHADING: return "shading";
    case OI_GRAIN: return "monitor_grain";
    case OI_GLITCH: return "monitor_glitch";
    case OI_EDGE: return "edge_mode";
    case OI_EDGEW: return "edge_fade_width";
    case OI_EDGES: return "edge_fade_strength";
    case OI_MMODE: return "mouse_mode";
    case OI_MSENS: return "mouse_sens";
    case OI_WINMODE: return "window_mode";
    case OI_FOG: return "world_fog";
    case OI_WCON: return "world_contrast";
    case OI_WGAM: return "world_gamma";
    case OI_WSHARP: return "world_sharpen";
    case OI_BLOOM: return "bloom_strength";
    case OI_CGLOW: return "cockpit_glow";
    case OI_CSPILL: return "cockpit_spill";
    case OI_CLIGHT: return "cockpit_light";
    case OI_EXPO: return "world_exposure";
    case OI_TONE: return "tonemap";
    case OI_BTHR: return "bloom_threshold";
    case OI_LWORLD: return "light_world";
    case OI_LCKP: return "light_cockpit";
    case OI_RTS: return "rt_scale,rt_scale_dyn";
    case OI_FOCUS: return "world_focus";
    case OI_SBCMOUSE: return "sbc_mouse_off";
    case OI_AA: return "aa_mode";
    case OI_MSAA: return "aa_msaa"; /* W592 */
    case OI_AASS: return "aa_ss";
    case OI_MONQ: return "monitor_quality"; /* W596 */
    case OI_SSAO: return "ssao";
    case OI_CSAT: return "color_sat";
    case OI_CTEMP: return "color_temp";
    case OI_CLIFT: return "color_lift";
    case OI_CGAM: return "color_gamma";
    case OI_CGAIN: return "color_gain";
    case OI_SSHADOW: return "shade_shadow,shadow_soft"; /* W291: einzige Schatten-Zeile */
    case OI_VQASYNC: return "vis_query_async";
    case OI_LABEL: return "hud_label_avoid";
    case OI_CPERSP: return "cockpit_persp";
    case OI_CPANINI: return "cockpit_panini";
    case OI_CWIDTH: return "cockpit_width";
    case OI_FXSOFT: return "fx_soft";
    case OI_FXEMB: return "fx_embers";
    case OI_FXLIGHT: return "fx_light";
    case OI_FXLCKP: return "fx_light_cockpit";
    case OI_FXIP: return "fx_interp";
    case OI_VRON: return "vr_enable";
    case OI_VRSEAT: return "vr_seat_height";
    case OI_VRSCALE: return "vr_world_scale";
    case OI_VRIPD: return "vr_ipd";
    case OI_VRPREV: return "vr_preview";
    case OI_VRFWD: return "vr_seat_forward";
    case OI_VRPRESET: return "vr_preset,vr_rt_scale";
    case OI_VRRES: return "vr_render_scale";
    case OI_VRHZ: return "vr_refresh_hz";
    case OI_VRMIRROR: return "vr_mirror,vr_mirror_fit,vr_mirror_res";
    case OI_VRWORLD: return "vr_world_tick";
    case OI_VRSHADE: return "vr_shading";
    case OI_MPAUSE: return "menu_pause";
    case OI_SAVELOCK: return "save_lock";
    case OI_ASSIST: return "aim_assist";
    case OI_AUTOGEAR: return "auto_gear";
    case OI_ALLY: return "sb_allied_squads"; /* W424 */
    case OI_NETPANEL: return "loc_net_panel"; /* W453 */
    case OI_LOBBYWIDGET: return "loc_lobby_widget"; /* W460 */
    case OI_NETWARN: return "loc_net_warn"; /* W726 */
    case OI_NOTIFY: return "notify_level"; /* W787 */
    case OI_CTRLLIGHT: return "ctrl_light_overlay"; /* W789 */
    case OI_OVLSKIN: return "overlay_skin"; /* W564 */
    case OI_OVLSCHEME: return "overlay_scheme"; /* W564b */
    case OI_SHSUN: return "shadow_sun"; /* W466 */
    case OI_MGLASS: return "monitor_glass";
    case OI_ANISO: return "tex_aniso";
    case OI_WAO: return "world_ao";
    case OI_FXGLOW: return "fx_glow";
    case OI_FXPLIGHT: return "fx_plight";
    case OI_SHQ: return "shadow_hq";
    case OI_WRAYS: return "world_rays";
    case OI_WHFOG: return "world_hfog";
    case OI_VIEWD: return "view_dist"; /* W595 */
    case OI_VIEWFOG: return "view_fog";
    case OI_SUNAZ: return "sun_azim";
    case OI_SUNEL: return "sun_elev";
    case OI_FXHAZE: return "fx_haze";
    case OI_WDETAIL: return "world_detail";
    case OI_MGLOW: return "loc_menu_glow"; /* W588 */
    case OI_STICKAIM: return "stick_aim";
    case OI_STICKSENS: return "stick_aim_sens";
    case OI_VRSHELL: return "vr_shell";
    case OI_VRVIG: return "vr_vignette";
    case OI_XWIRE: return "fx_wireframe";
    case OI_XLOOK: return "fx_vaporwave,fx_retro"; /* W666: eine Zeile, zwei Schluessel */
    case OI_XFLICK: return "fx_retro_flicker";
    case OI_MSHARP: return "monitor_sharp"; /* W676 */
    case OI_GCLOCK: return "monitor_grain_clock"; /* W683 */
    case OI_CHIDE: return "cockpit_hide";
    case OI_MONVIEW: return "monitor_view"; /* W319 */
    case OI_SMON: return "monitor_fx";
    case OI_RPLABEL: return "replay_label";
    case OI_RPLOGO: return "replay_logo";
    case OI_WMMEDIA: return "watermark_media";
    case OI_VOLM: return "volume_master"; /* W303 */
    case OI_VOLMU: return "volume_music";
    case OI_VOLSFX: return "volume_sfx";
    case OI_VOLVOX: return "volume_voice";
    case OI_RPFX: return "replay_fx_live"; /* W299 */
    case OI_STEX: return "remaster,hd_textures,hd_scale";
    case OI_SOUND: return "audio"; /* W633 */
    case OI_HRTF: return "audio_hrtf";
    case OI_PROFILE: return "input_profile";
    default: return "";
    }
}

static int ov_list_has(const char *list, const char *key)
{
    size_t n = strlen(key);
    const char *p = list;
    while (*p) {
        if (strncmp(p, key, n) == 0 && (p[n] == ',' || p[n] == 0)) { return 1; }
        p = strchr(p, ',');
        if (!p) { break; }
        p++;
    }
    return 0;
}

static void ov_struct_check(void)
{
    static const char *const exempt[] = { "fs_interp_match", "aim_turn", SB_GP_REV_KEY, SB_GP_LOC_REV_KEY, SB_GP_MSAA_REV_KEY }; /* setzt das Preset bzw. Altwert; W296 Dateistand */
    unsigned char seen[OI_N];
    int g, k, j, nfail = 0, nrows = 0, nkey = 0, page0 = g_ov_page, d0, d1, dv, esc0 = g_cfg.esc_debug;
    int adv0[OG_N], mode, adv_cfg0 = g_cfg.esc_advanced;
    memset(seen, 0, sizeof seen);
    for (g = 0; g < OG_N; g++) {
        const ov_grp_t *gp = &kOvGrp[g];
        for (k = 0; k < gp->nmain + gp->nadv; k++) {
            int i = k < gp->nmain ? gp->main[k] : gp->adv[k - gp->nmain];
            if (g == OG_QUICK || OV_GRP_SIMPLE(g)) { continue; } /* W633: schlanke Gruppen sind Verknuepfungen wie Schnell */
            if (seen[i]) { HLOG_W("OVERLAY check: Zeile %d doppelt (Gruppe %s)", i, gp->log); nfail++; }
            seen[i] = 1;
            nrows++;
        }
    }
    for (k = 0; k < kOvGrp[OG_QUICK].nmain; k++) { /* Schnell = Verknuepfungen (Preset hat dort seine Heimat) */
        int i = kOvGrp[OG_QUICK].main[k];
        if (i != OI_PRESET && i != OI_VIVID && !seen[i]) { HLOG_W("OVERLAY check: Schnell-Zeile %d ohne Heimat", i); nfail++; } /* W626: Vivid wie Preset */
    }
    for (g = OG_S_BEGIN; g < OG_S_END; g++) { /* W633: jede Zeile der schlanken Gruppen hat ihre Heimat in den bisherigen */
        const ov_grp_t *gp = &kOvGrp[g];
        for (k = 0; k < gp->nmain + gp->nadv; k++) {
            int i = k < gp->nmain ? gp->main[k] : gp->adv[k - gp->nmain];
            if (i != OI_PRESET && i != OI_VIVID && !seen[i]) { HLOG_W("OVERLAY check: Zeile %d in %s ohne Heimat", i, gp->log); nfail++; }
        }
    }
    for (j = 0; j < (int)OV_NKEYS; j++) { /* W664: je Schluessel eine Zeile (sonst zwei Zeilen in user.cfg) */
        for (k = 0; k < j; k++) {
            if (strcmp(kOvKeys[k].key, kOvKeys[j].key) == 0) { HLOG_W("OVERLAY check: Schluessel %s doppelt in kOvKeys", kOvKeys[j].key); nfail++; }
        }
    }
    for (j = 0; j < (int)OV_NKEYS; j++) {
        const char *key = kOvKeys[j].key;
        int cnt = 0, x;
        for (x = 0; x < (int)(sizeof exempt / sizeof exempt[0]); x++) { if (strcmp(exempt[x], key) == 0) { cnt = -1; } }
        if (cnt < 0) { continue; }
        for (k = 0; k < OI_N; k++) { if (seen[k] && ov_list_has(ov_oi_home(k), key)) { cnt++; } }
        nkey++;
        if (cnt != 1) { HLOG_W("OVERLAY check: Schluessel %s hat %d Heimat-Zeilen (erwartet 1)", key, cnt); nfail++; }
    }
    for (g = 0; g < OG_N; g++) { adv0[g] = g_ov_adv[g]; }
    for (mode = 0; mode < 2; mode++) { /* W633: beide Ansichten (schlank, esc_advanced=1) im selben Lauf */
        g_cfg.esc_advanced = mode;
        for (g = 0; g < OG_N; g++) { /* erreichbar: aufgeklappt steht jede verfuegbare Zeile in der Liste */
            const ov_grp_t *gp = &kOvGrp[g];
            int closed, open;
            g_ov_page = g;
            g_ov_adv[g] = 0;
            closed = ov_nrows();
            g_ov_adv[g] = 1;
            open = ov_nrows();
            if (g_ov_page != g) { continue; } /* unsichtbare Gruppe (VR/Debug, W633: andere Ansicht) */
            for (k = 0; k < gp->nmain + gp->nadv; k++) {
                int i = k < gp->nmain ? gp->main[k] : gp->adv[k - gp->nmain], hit = 0, r;
                if (!ov_row_avail(i)) { continue; }
                if (OV_GRP_SIMPLE(g) && k >= gp->nmain && !ov_row_promoted(i)) { continue; } /* W633: Verlauf nur bei Fade out */
                for (r = 0; r < g_ov_nrv; r++) { hit |= g_ov_rv[r] == i; }
                if (!hit) { HLOG_W("OVERLAY check: Zeile %d in %s nicht erreichbar", i, gp->log); nfail++; }
            }
            if (!OV_GRP_SIMPLE(g) && ov_grp_nadv(g) && open != closed + ov_grp_nadv(g)) {
                HLOG_W("OVERLAY check: Erweitert in %s klappt nicht (%d -> %d)", gp->log, closed, open);
                nfail++;
            }
            HLOG_I("OVERLAY check: Gruppe %s sichtbar %d Zeilen, aufgeklappt %d", gp->log, closed, open);
        }
    }
    g_cfg.esc_advanced = adv_cfg0;
    for (g = 0; g < OG_N; g++) { g_ov_adv[g] = adv0[g]; }
    g_ov_page = page0;
    { /* W633 ESC-SIMPLE: schlank genau die vier Gruppen (+ VR bei VR) ohne Feinregler/Aktionen, Debug und Spass-Effekte
       * nur mit esc_advanced=1; erweitert keine schlanke Gruppe, Feinregler (W626-Liste) wieder erreichbar */
        static const short kWant[5][7] = { { OI_NOTIFY, OI_CTRLLIGHT, OI_NETWARN, -1 }, /* W726 General; W787: + Benachrichtigungen (beide Spiele); W789: + Controller-Lampen */
                                           { OI_PRESET, OI_VIVID, OI_MONQ, OI_MSHARP, OI_GCLOCK, -1 }, { OI_FPS, OI_EDGE, -1 },
                                           { OI_SOUND, OI_HRTF, OI_VOLM, OI_VOLMU, OI_VOLSFX, OI_VOLVOX, -1 },
                                           { OI_PROFILE, OI_MSENS, -1 } };
        int sf = 0, sg = 0, sr = 0, ag = 0, nr[5] = { 0, 0, 0, 0, 0 }, dbg[3], dbga[2], fine_s = 0, fine_a = 0;
        int wf0 = g_cfg.fx_wireframe, edge0 = g_cfg.edge_mode;
        g_cfg.esc_advanced = 0;
        g_cfg.edge_mode = edge0 == 2 ? 0 : edge0; /* Grundzustand ohne nach oben geholten Verlauf */
        for (g = 0; g < OG_N; g++) {
            if (!ov_grp_vis(g)) { continue; }
            sg++;
            if (g == OG_VR || g == OG_EXTRAS) { continue; } /* W666: Extras eigene Pruefung (W666-Zeile) */
            if (g < OG_S_BEGIN) { HLOG_W("OVERLAY check: W633 schlank zeigt Gruppe %s", kOvGrp[g].log); sf++; continue; }
            g_ov_page = g;
            g_ov_adv[g] = 1;
            nr[g - OG_S_BEGIN] = ov_nrows();
            for (k = 0; k < g_ov_nrv; k++) {
                int i = g_ov_rv[k], w, ok = 0;
                for (w = 0; kWant[g - OG_S_BEGIN][w] >= 0; w++) { ok |= kWant[g - OG_S_BEGIN][w] == i; }
                if (!ok) { HLOG_W("OVERLAY check: W633 Zeile %d in %s nicht vorgesehen", i, kOvGrp[g].log); sf++; }
                sr++;
            }
            for (k = 0; kWant[g - OG_S_BEGIN][k] >= 0; k++) {
                int r, hit = 0;
                for (r = 0; r < g_ov_nrv; r++) { hit |= g_ov_rv[r] == kWant[g - OG_S_BEGIN][k]; }
                if (!hit && ov_row_avail(kWant[g - OG_S_BEGIN][k])) { /* W787: nur verfuegbare (Netz-Hinweis nur LoC) */
                    HLOG_W("OVERLAY check: W633 Zeile %d fehlt in %s", kWant[g - OG_S_BEGIN][k], kOvGrp[g].log);
                    sf++;
                }
            }
        }
        if (sg - (ov_grp_vis(OG_VR) ? 1 : 0) - (ov_grp_vis(OG_EXTRAS) ? 1 : 0) != 5) { /* W726: + General; W787: in beiden Spielen */
            HLOG_W("OVERLAY check: W633 schlank %d Gruppen (erwartet 5)", sg);
            sf++;
        }
        g_cfg.edge_mode = 2; /* Fade out: Verlauf direkt unter "Widescreen sides" */
        g_ov_page = OG_S_DISP;
        if (ov_nrows() != 4 || g_ov_rv[2] != OI_EDGEW || g_ov_rv[3] != OI_EDGES) { HLOG_W("OVERLAY check: W633 Verlauf bei Fade out fehlt"); sf++; }
        g_cfg.edge_mode = edge0;
        for (k = 0; k < 3; k++) { /* Debug schlank: esc_debug 0/1 und mit Spass-Effekt nie */
            g_cfg.esc_debug = k == 1;
            g_cfg.fx_wireframe = k == 2 ? 1 : wf0;
            dbg[k] = ov_grp_vis(OG_DEBUG);
        }
        fine_s = ov_row_avail(OI_SLIGHT) + ov_row_avail(OI_CSAT) + ov_row_avail(OI_SSAO);
        g_cfg.esc_advanced = 1;
        for (k = 0; k < 2; k++) {
            g_cfg.esc_debug = k;
            g_cfg.fx_wireframe = wf0;
            dbga[k] = ov_grp_vis(OG_DEBUG);
        }
        for (g = OG_S_BEGIN; g < OG_S_END; g++) { ag += ov_grp_vis(g); }
        fine_a = ov_row_avail(OI_SLIGHT) + ov_row_avail(OI_CSAT) + ov_row_avail(OI_SSAO);
        g_cfg.esc_debug = esc0;
        g_cfg.fx_wireframe = wf0;
        g_cfg.esc_advanced = adv_cfg0;
        for (g = 0; g < OG_N; g++) { g_ov_adv[g] = adv0[g]; }
        g_ov_page = page0;
        if (dbg[0] || dbg[1] || dbg[2]) { HLOG_W("OVERLAY check: W633 Debug im schlanken Menue sichtbar"); sf++; }
        if (!dbga[1] || dbga[0]) { HLOG_W("OVERLAY check: W633 Debug mit esc_advanced falsch"); sf++; } /* W666: nur esc_debug */
        if (ag) { HLOG_W("OVERLAY check: W633 schlanke Gruppe mit esc_advanced sichtbar"); sf++; }
        if (fine_s || fine_a != 3) { HLOG_W("OVERLAY check: W633 Feinregler schlank %d / erweitert %d (erwartet 0/3)", fine_s, fine_a); sf++; }
        nfail += sf;
        HLOG_I("OVERLAY check: W633 schlank %s (esc_advanced=%d; %d Gruppen, %d Zeilen: Allgemein %d, Grafik %d, Anzeige %d, "
               "Ton %d, Steuerung %d; Debug schlank %d/%d/%d, erweitert %d/%d; Feinregler %d/%d; %d Fehler)", sf ? "FAIL" : "OK",
               adv_cfg0, sg, sr, nr[0], nr[1], nr[2], nr[3], nr[4], dbg[0], dbg[1], dbg[2], dbga[0], dbga[1], fine_s, fine_a, sf); /* W726: + Allgemein */
    }
    dv = ov_grp_vis(OG_DEBUG);
    g_cfg.esc_advanced = 1; /* W633: Regel der Debug-Gruppe gilt in der Ansicht esc_advanced=1 (schlank: nie, s. oben) */
    g_cfg.esc_debug = 0;
    d0 = ov_grp_vis(OG_DEBUG);
    g_cfg.esc_debug = 1;
    d1 = ov_grp_vis(OG_DEBUG);
    g_cfg.esc_debug = esc0;
    g_cfg.esc_advanced = adv_cfg0;
    if (!d1 || d0) { nfail++; } /* W666: Spass-Effekte in Extras, Debug nur mit esc_debug */
    { /* W666 SB-EXTRAS: Gruppe Extras in beiden Ansichten (nur SB), Zeilen Drahtgitter/Look/Flimmern (bedienbar nur bei PS2,
       * wie im Launcher), Look-Zyklus Aus -> Vaporwave -> PS2 -> Game Boy -> Aus schreibt fx_vaporwave/fx_retro exklusiv,
       * "Alles aus" */
        int xf = 0, xv[2], m, lk, wv0 = g_cfg.fx_vaporwave, rt0 = g_cfg.fx_retro, fl0 = g_cfg.fx_retro_flicker,
            wf1 = g_cfg.fx_wireframe;
        static const int kLk[4][2] = { { 1, 0 }, { 0, 1 }, { 0, 2 }, { 0, 0 } }; /* nach je einem Schritt: vapor, retro */
        for (m = 0; m < 2; m++) { g_cfg.esc_advanced = m; xv[m] = ov_grp_vis(OG_EXTRAS); }
        g_cfg.esc_advanced = adv_cfg0;
        if (xv[0] != !g_sba_loc || xv[1] != !g_sba_loc) { HLOG_W("OVERLAY check: W666 Extras sichtbar %d/%d", xv[0], xv[1]); xf++; }
        if (!g_sba_loc && !g_cfg.vr_enable) {
            g_ov_page = OG_EXTRAS;
            g_cfg.fx_vaporwave = 0; g_cfg.fx_retro = 0;
            if (ov_nrows() < 4 || g_ov_rv[0] != OI_XWIRE || g_ov_rv[1] != OI_XLOOK || g_ov_rv[2] != OI_XFLICK || g_ov_rv[3] != OI_RESET) {
                HLOG_W("OVERLAY check: W666 Zeilen Extras (%d: %d %d %d %d)", g_ov_nrv, g_ov_rv[0], g_ov_rv[1], g_ov_rv[2], g_ov_rv[3]); xf++;
            }
            for (lk = 0; lk < 4; lk++) {
                ov_change(OI_XLOOK, 1);
                if (g_cfg.fx_vaporwave != kLk[lk][0] || g_cfg.fx_retro != kLk[lk][1]) {
                    HLOG_W("OVERLAY check: W666 Look-Schritt %d -> vapor=%d retro=%d", lk, g_cfg.fx_vaporwave, g_cfg.fx_retro); xf++;
                }
                if (ov_enabled(OI_XFLICK) != (lk == 1)) { HLOG_W("OVERLAY check: W666 Flimmern bedienbar=%d bei Schritt %d", ov_enabled(OI_XFLICK), lk); xf++; }
            }
            ov_change(OI_XLOOK, -1); /* rueckwaerts: Aus -> Game Boy */
            if (g_cfg.fx_retro != 2 || g_cfg.fx_vaporwave) { HLOG_W("OVERLAY check: W666 Look rueckwaerts"); xf++; }
            g_cfg.fx_wireframe = 1; g_cfg.fx_retro = 1; g_cfg.fx_retro_flicker = 1; g_cfg.fx_vaporwave = 0;
            ov_reset(OG_EXTRAS);
            if (g_cfg.fx_wireframe || g_cfg.fx_retro || g_cfg.fx_retro_flicker || g_cfg.fx_vaporwave) { HLOG_W("OVERLAY check: W666 Alles aus"); xf++; }
            g_cfg.fx_vaporwave = wv0; g_cfg.fx_retro = rt0; g_cfg.fx_retro_flicker = fl0; g_cfg.fx_wireframe = wf1;
            g_ov_page = page0;
            sb_render_pause_dirty();
        }
        nfail += xf;
        HLOG_I("OVERLAY check: W666 Extras %s (sichtbar schlank %d / erweitert %d, %d Fehler)", xf ? "FAIL" : "OK", xv[0], xv[1], xf);
    }
    { /* W683 GRAIN-CLOCK: Zeile Grain timing in Anzeige (beide Spiele, nicht gesperrt), beide Richtungen schalten
       * Je Bild <-> Spieltakt, Wert ausserhalb 0..1 faellt auf eine gueltige Stufe, Heimat/Schreibweg monitor_grain_clock */
        int gf = 0, gc0 = g_cfg.monitor_grain_clock, d, inrow = 0;
        for (k = 0; k < (int)(sizeof kOgDisp / sizeof kOgDisp[0]); k++) { inrow += kOgDisp[k] == OI_GCLOCK; }
        if (inrow != 1 || ov_loc_lock(OI_GCLOCK) || !ov_enabled(OI_GCLOCK)) { HLOG_W("OVERLAY check: W683 Zeile (Anzeige %d, gesperrt %d)", inrow, ov_loc_lock(OI_GCLOCK) != 0); gf++; }
        if (strcmp(ov_oi_home(OI_GCLOCK), "monitor_grain_clock") != 0) { HLOG_W("OVERLAY check: W683 Heimat"); gf++; }
        for (d = -1; d <= 1; d += 2) {
            g_cfg.monitor_grain_clock = IP_GRAIN_CLOCK_FRAME;
            ov_change(OI_GCLOCK, d);
            if (g_cfg.monitor_grain_clock != IP_GRAIN_CLOCK_TICK) { HLOG_W("OVERLAY check: W683 dir %d: 0 -> %d", d, g_cfg.monitor_grain_clock); gf++; }
            ov_change(OI_GCLOCK, d);
            if (g_cfg.monitor_grain_clock != IP_GRAIN_CLOCK_FRAME) { HLOG_W("OVERLAY check: W683 dir %d: 1 -> %d", d, g_cfg.monitor_grain_clock); gf++; }
        }
        g_cfg.monitor_grain_clock = 7;
        ov_change(OI_GCLOCK, 1);
        if (g_cfg.monitor_grain_clock < 0 || g_cfg.monitor_grain_clock >= IP_GRAIN_CLOCK_N) { HLOG_W("OVERLAY check: W683 ungueltiger Wert bleibt"); gf++; }
        g_cfg.monitor_grain_clock = gc0;
        nfail += gf;
        HLOG_I("OVERLAY check: W683 Grain timing %s (%d Fehler)", gf ? "FAIL" : "OK", gf);
    }
    { /* W787 NOTIFY: Zeile "Notifications" in beiden Spielen oben in General (schlank) und am Ende von Spiel & Steuerung,
       * Stufen 2 -> 0 -> 1 -> 2 (vor), rueckwaerts umgekehrt, ungueltiger Wert faellt auf eine gueltige Stufe, Heimat notify_level */
        int nf = 0, n0 = g_cfg.notify_level, ing = 0, k2;
        for (k2 = 0; k2 < (int)(sizeof kOgGame / sizeof kOgGame[0]); k2++) { ing += kOgGame[k2] == OI_NOTIFY; }
        if (kOgSGen[0] != OI_NOTIFY || ing != 1 || ov_loc_lock(OI_NOTIFY) || !ov_enabled(OI_NOTIFY)) {
            HLOG_W("OVERLAY check: W787 Zeile (General %d, Spiel %d, gesperrt %d)", kOgSGen[0] == OI_NOTIFY, ing, ov_loc_lock(OI_NOTIFY) != 0);
            nf++;
        }
        if (strcmp(ov_oi_home(OI_NOTIFY), "notify_level") != 0) { HLOG_W("OVERLAY check: W787 Heimat"); nf++; }
        g_cfg.notify_level = 2;
        ov_change(OI_NOTIFY, 1);
        if (g_cfg.notify_level != 0) { HLOG_W("OVERLAY check: W787 vor 2 -> %d", g_cfg.notify_level); nf++; }
        ov_change(OI_NOTIFY, 1);
        if (g_cfg.notify_level != 1) { HLOG_W("OVERLAY check: W787 vor 0 -> %d", g_cfg.notify_level); nf++; }
        ov_change(OI_NOTIFY, -1);
        ov_change(OI_NOTIFY, -1);
        if (g_cfg.notify_level != 2) { HLOG_W("OVERLAY check: W787 zurueck 1 -> 0 -> %d", g_cfg.notify_level); nf++; }
        g_cfg.notify_level = 9;
        ov_change(OI_NOTIFY, 1);
        if (g_cfg.notify_level < 0 || g_cfg.notify_level >= NF_LEVEL_N) { HLOG_W("OVERLAY check: W787 ungueltiger Wert bleibt"); nf++; }
        g_cfg.notify_level = n0;
        nfail += nf;
        HLOG_I("OVERLAY check: W787 Notifications %s (%d Fehler)", nf ? "FAIL" : "OK", nf);
    }
    { /* W789 CTRL-LIGHT-OVERLAY: Zeile in beiden Spielen in General (schlank, unter Notifications) und am Ende von Spiel &
       * Steuerung, Schalter an/aus/an, Heimat ctrl_light_overlay */
        int cf = 0, c0 = g_cfg.ctrl_light_overlay, ing = 0, k2;
        for (k2 = 0; k2 < (int)(sizeof kOgGame / sizeof kOgGame[0]); k2++) { ing += kOgGame[k2] == OI_CTRLLIGHT; }
        if (kOgSGen[1] != OI_CTRLLIGHT || ing != 1 || ov_loc_lock(OI_CTRLLIGHT) || !ov_enabled(OI_CTRLLIGHT)) {
            HLOG_W("OVERLAY check: W789 Zeile (General %d, Spiel %d, gesperrt %d)", kOgSGen[1] == OI_CTRLLIGHT, ing,
                   ov_loc_lock(OI_CTRLLIGHT) != 0);
            cf++;
        }
        if (strcmp(ov_oi_home(OI_CTRLLIGHT), "ctrl_light_overlay") != 0) { HLOG_W("OVERLAY check: W789 Heimat"); cf++; }
        g_cfg.ctrl_light_overlay = 0;
        ov_change(OI_CTRLLIGHT, 1);
        if (g_cfg.ctrl_light_overlay != 1) { HLOG_W("OVERLAY check: W789 aus -> %d", g_cfg.ctrl_light_overlay); cf++; }
        ov_change(OI_CTRLLIGHT, -1);
        if (g_cfg.ctrl_light_overlay != 0) { HLOG_W("OVERLAY check: W789 an -> %d", g_cfg.ctrl_light_overlay); cf++; }
        g_cfg.ctrl_light_overlay = c0;
        nfail += cf;
        HLOG_I("OVERLAY check: W789 Controller light overlay %s (%d Fehler)", cf ? "FAIL" : "OK", cf);
    }
    HLOG_I("OVERLAY check: Debug sichtbar=%d (esc_debug=%d; mit 0: %d, mit 1: %d), VR sichtbar=%d", dv, esc0, d0, d1,
           ov_grp_vis(OG_VR));
    { /* W416 LOC-ESC-MENU: SB nichts gesperrt; LoC: erwartete Sperren/Ausblendungen; im LoC-Lauf Wertprobe */
        /* W633: Liste nachgezogen (meldete seit W440/W465/W539 immer FAIL): Zielhilfe (W440, Hinweis statt Sperre),
         * Cockpit-Leuchten/-Licht und Farbe (W465) sowie Texturen (W539) sind in LoC frei -> kMustFree */
        static const short kMustLock[] = { OI_SMON, OI_GRAIN, OI_CHIDE, OI_MONVIEW, OI_CPERSP,
                                           OI_ALLY, OI_SAVELOCK, OI_SLCOMMIT, OI_VRON, OI_RPLABEL, OI_RPFX,
                                           OI_SSAO, OI_LABEL };
        static const short kMustFree[] = { OI_FPS, OI_WINMODE, OI_RTS, OI_MMODE, OI_MSENS, OI_STICKAIM, OI_MPAUSE,
                                           OI_SHADING, OI_PRESET, OI_SSHADOW, OI_FOG, OI_LCKP, OI_AA, OI_WSHARP,
                                           OI_FXPRESET, OI_FXSOFT, OI_VOLM, OI_VOLVOX, OI_SBCMOUSE,
                                           OI_AUTOGEAR /* W441 */, OI_ASSIST, OI_SGLOW, OI_CLIGHT, OI_SLOOK, OI_CSAT, OI_STEX,
                                           OI_SOUND, OI_HRTF, OI_PROFILE, OI_VOLMU /* W633 */ };
        int nsb = 0, nloc43 = 0, nloc169 = 0, lf = 0, w, hid = 0, hidsb = 0, probe = -1;
        for (k = 0; k < OI_N; k++) {
            nsb += ov_loc_lock_ex(k, 0, 1) != NULL;
            nloc43 += ov_loc_lock_ex(k, 1, 0) != NULL;
            nloc169 += ov_loc_lock_ex(k, 1, 1) != NULL;
        }
        for (k = 0; k < (int)(sizeof kMustLock / sizeof kMustLock[0]); k++) {
            for (w = 0; w < 2; w++) { if (!ov_loc_lock_ex(kMustLock[k], 1, w)) { HLOG_W("OVERLAY check: LoC-Zeile %d nicht gesperrt", kMustLock[k]); lf++; } }
        }
        for (k = 0; k < (int)(sizeof kMustFree / sizeof kMustFree[0]); k++) {
            for (w = 0; w < 2; w++) { if (ov_loc_lock_ex(kMustFree[k], 1, w)) { HLOG_W("OVERLAY check: LoC-Zeile %d gesperrt", kMustFree[k]); lf++; } }
        }
        /* Raender: seit W629 in beiden Formaten frei, bei 16:9 von Preset/Original unberuehrt (W633: Pruefung nachgezogen,
         * sie erwartete noch die alte 16:9-Sperre und meldete seit W629 immer FAIL) */
        if (ov_loc_lock_ex(OI_EDGE, 1, 0) || ov_loc_lock_ex(OI_EDGE, 1, 1) || ov_loc_lock_ex(OI_EDGEW, 1, 1) ||
            !sb_ovl_loc_keep169("edge_mode", 1, 1) || sb_ovl_loc_keep169("edge_mode", 1, 0)) {
            HLOG_W("OVERLAY check: LoC-Raender gesperrt bzw. 16:9-Regel falsch");
            lf++;
        }
        for (g = 0; g < OG_N; g++) {
            int want = g == OG_CKP || g == OG_VR || g == OG_EXTRAS; /* W666: Extras nur SB; W595: Modern bleibt in LoC (Sichtweite); W633: Farbe (W465), Texturen (W539) frei */
            if (ov_grp_loc_hidden_ex(g, 1, 0) != want || ov_grp_loc_hidden_ex(g, 1, 1) != want) {
                HLOG_W("OVERLAY check: LoC-Gruppe %s ausgeblendet %d/%d (erwartet %d)", kOvGrp[g].log,
                       ov_grp_loc_hidden_ex(g, 1, 0), ov_grp_loc_hidden_ex(g, 1, 1), want);
                lf++;
            }
            hid += ov_grp_loc_hidden_ex(g, g_sba_loc, ov_loc_wide()); /* tatsaechlich ausgeblendet (SB: 0) */
            hidsb += ov_grp_loc_hidden_ex(g, 0, 1);
        }
        if (nsb || hidsb) { lf++; }
        if (g_sba_loc) { /* echter LoC-Lauf: Bedienen gesperrter Zeilen aendert keinen Wert (kOvKeys + Laufzeitwahl) */
            char before[OV_NKEYS][64], after[64];
            int r, dirty = 0, page1 = g_ov_page, sel1 = g_ov_sel;
            for (j = 0; j < (int)OV_NKEYS; j++) { ov_key_value(kOvKeys[j].key, before[j], sizeof before[j]); }
            for (k = 0; k < OI_N; k++) {
                if (!ov_loc_lock(k)) { continue; }
                if (ov_enabled(k) || ov_effective(k)) { lf++; }
                for (r = 0; r < 3; r++) { ov_change(k, r == 1 ? -1 : +1); }
            }
            for (j = 0; j < (int)OV_NKEYS; j++) {
                ov_key_value(kOvKeys[j].key, after, sizeof after);
                if (strcmp(after, before[j]) != 0) { HLOG_W("OVERLAY check: LoC-Wert %s geaendert (%s -> %s)", kOvKeys[j].key, before[j], after); dirty++; }
            }
            g_ov_page = page1;
            g_ov_sel = sel1;
            lf += dirty;
            probe = dirty;
        }
        nfail += lf;
        HLOG_I("OVERLAY check: LoC-Sperren %s (SB %d gesperrt, LoC %d bei 4:3 / %d bei 16:9, LoC-Profil=%d, ausgeblendet %d, "
               "Wertprobe %s, %d Fehler)", lf ? "FAIL" : "OK", nsb, nloc43, nloc169, g_sba_loc, hid,
               probe < 0 ? "-" : probe ? "FAIL" : "OK", lf);
    }
    HLOG_I("OVERLAY check: %s (%d Gruppen, %d Zeilen, %d Schluessel, %d Fehler)", nfail ? "FAIL" : "OK", OG_N, nrows, nkey,
           nfail);
    g_ov_dirty = 1;
}

/* W188: Mausklick/Bewegung (Backbuffer-Pixel) auf die zuletzt gezeichneten Flaechen */
static int ov_hit_row(int x, int y)
{
    if (x < g_hit_x0 || x >= g_hit_x0 + g_hit_w || y < g_hit_rows_y || g_hit_rowh <= 0) { return -2; }
    if ((y - g_hit_rows_y) / g_hit_rowh >= g_hit_nrows) { return -2; }
    return (y - g_hit_rows_y) / g_hit_rowh;
}

static void ov_mouse_bots(int x, int y, int click)
{
    ov_bt_view v;
    int r = ov_hit_row(x, y), z;
    if (r < 0) {
        if (g_bt_hot) { g_bt_hot = 0; g_ov_dirty = 1; }
        return;
    }
    ov_bt_view_get(&v);
    if (r >= v.n) { return; }
    z = ov_bt_zone(&v, r, x);
    if (g_ov_msel != r || g_bt_hot != z) { g_ov_msel = r; g_bt_hot = z; g_ov_dirty = 1; }
    if (click) {
        HLOG_I("MENU: Bot-Panel Klick Zeile %d Zone %d (f=%u)", r, z, g_present_no);
        if (v.row[r].kind == LBP_R_HEAD && z != BTZ_GEAR) { return; } /* Kopf: nur das + fuegt hinzu */
        ov_bt_activate(r, z);
    }
}

static void ov_mouse(int x, int y, int click)
{
    int r;
    if (g_ov_scr == SC_BOTS) { ov_mouse_bots(x, y, click); return; } /* W715 */
    if (g_ov_scr == SC_PHOTO) { /* W195: Tab-Zeile und Zeilen des Foto-Panels */
        if (y >= g_hit_tab_y0 && y < g_hit_tab_y1 && x >= g_hit_x0 && x < g_hit_x0 + g_hit_w) {
            int t;
            if (!click) { return; }
            for (t = 0; t < PH_NTABS; t++) {
                if (x >= g_hit_tab_x[t] && x < g_hit_tab_x[t + 1]) {
                    if (t != g_ph_tab) { ov_ph_tab_set(t); }
                    g_ph_sel = -1;
                    g_ov_dirty = 1;
                    break;
                }
            }
            return;
        }
        r = ov_hit_row(x, y);
        if (r < 0) { return; }
        if (g_ph_sel != r) { g_ph_sel = r; g_ov_dirty = 1; }
        if (click) {
            int it = ov_ph_row(r);
            HLOG_I("PHOTO: Klick Zeile %d (f=%u)", r, g_present_no);
            if (it == PR_SHOT || it == PR_BACK || it == PR_RESET || x < g_hit_valx) { ov_ph_activate(it); }
            else { ov_ph_change(it, x < g_hit_valx + (g_hit_x0 + g_hit_w - g_hit_valx) / 2 ? -1 : +1); }
        }
        return;
    }
    if (g_ov_scr == SC_SET) { /* W291: Kopf rechts = Zurueck, Seitenleiste = Gruppe, rechts davon die Zeilen */
        if (y >= g_hit_y0 && y < g_hit_head_y1 && x >= g_hit_x0 + g_hit_w / 2 && x < g_hit_x0 + g_hit_w) {
            if (click) { ov_set_back("Klick"); }
            return;
        }
        if (y >= g_hit_tab_y0 && y < g_hit_tab_y1 && x >= g_hit_tab_x[0] && x < g_hit_tab_x[1] && g_hit_side_h > 0) {
            int g;
            if (!click) { return; }
            g = ov_grp_at((y - g_hit_tab_y0) / g_hit_side_h);
            if (g >= 0) {
                if (g != g_ov_page) { ov_page_set(g, 1); }
                g_ov_sel = -1;
                g_ov_dirty = 1;
            }
            return;
        }
        if (x < g_hit_rows_x0) { return; }
        r = ov_hit_row(x, y);
        if (r < 0 || ov_row_info(ov_row(r))) { return; }
        if (g_ov_sel != r) { g_ov_sel = r; g_ov_dirty = 1; }
        if (click) {
            int it = ov_row(r);
            if (it == OI_SAVE || it == OI_CLOSE || it == OI_SLCOMMIT || it == OI_RESET || it == OI_ADV || x < g_hit_valx) {
                ov_key_set(VK_RETURN);
            } else {
                ov_change(it, x < g_hit_valx + (g_hit_x0 + g_hit_w - g_hit_valx) / 2 ? -1 : +1);
            }
        }
        return;
    }
    r = ov_hit_row(x, y);
    if (r < 0) { return; }
    if (g_ov_msel != r) { g_ov_msel = r; g_ov_dirty = 1; }
    if (click) {
        HLOG_I("MENU: Klick Zeile %d (f=%u)", r, g_present_no);
        ov_activate(r);
    }
}

static void ov_key(int vk)
{
    if (g_ov_scr == SC_WELCOME) { /* W222: beliebige Taste, Klick oder Pad-Taste schliesst den Alpha-Hinweis */
        if ((vk & OK_CHAR) && !(vk & OK_CLICK)) { return; } /* Klick-Code traegt x ab Bit 15 (kann Bit 17 setzen) */
        HLOG_I("WELCOME: geschlossen (%s 0x%X, f=%u)", (vk & OK_CLICK) ? "Klick" : "Taste", (vk & OK_CLICK) ? 0u : (unsigned)vk,
               g_present_no);
        ov_close("Alpha-Hinweis");
        return;
    }
    if (vk & OK_CLICK) {
        ov_mouse((vk >> 15) & 0x7FFF, vk & 0x7FFF, 1);
        return;
    }
    if (vk == OK_PHOTO && g_ov_scr != SC_PHOTO) { /* W195: Foto-Taste bei offenem Menue -> Fotomodus */
        if (!ov_photo_allowed()) { ov_status_key(g_pn_net ? "ovl.pn_photo" : g_cfg.vr_enable ? "ovl.ph_st_vr" : "ovl.ph_st_off"); return; }
        if (g_ov_scr == SC_FBTEXT) { return; }
        g_ph_from_menu = g_cfg.game_menu != 0;
        ov_screen(SC_PHOTO, 0);
        return;
    }
    if (g_ov_scr == SC_PHOTO) { /* W195 */
        ov_key_photo(vk);
        return;
    }
    if (g_ov_scr == SC_SET) {
        if (vk == OK_WUP) { vk = VK_UP; }
        else if (vk == OK_WDN) { vk = VK_DOWN; }
        else if (vk == OK_PSTART) { vk = VK_ESCAPE; }
        else if (vk == OK_PAUSE || (vk & OK_CHAR)) { return; }
        ov_key_set(vk);
    } else {
        ov_key_menu(vk);
    }
}

/* W680 INPUT-MENUSND: einziger Eingang fuer Tasten ins offene Overlay (Render-Thread) - Tastatur/Mausrad aus dem Ring
 * (ov_qpush) und Pad-Tasten (ov_pad_tick) laufen hier zusammen, damit jedes Geraet dieselben Menue-Ereignisse und
 * damit dieselben Menuetoene (W612, Stil "Original game") ausloest. Vorher spielte nur der Ring die Toene; das Pad
 * rief ov_key direkt auf und blieb stumm. */
static void ov_input(int vk)
{
    int sk = -1;
    if (OVS_TH->authentic && g_ov_scr != SC_WELCOME && !(vk & OK_CLICK) && (!(vk & OK_CHAR) || vk == OK_WUP || vk == OK_WDN ||
        vk == OK_PSTART || vk == OK_BTAB)) /* W612: Menuetoene der Disc (Bewegen/Wert/Bestaetigen/Zurueck) */
        sk = ovs_sfx_kind(vk, g_ov_scr == SC_FBTEXT, OK_WUP, OK_WDN, OK_PSTART, OK_BTAB);
    ov_key(vk);
    if (sk >= 0) { ovs_au_sfx(sk); }
}

/* ------------------------------------------------------------------ */
/* Fenster-Nachrichten (UI-Thread)                                     */
/* ------------------------------------------------------------------ */
static void ov_qpush(int vk)
{
    LONG h = g_ov_qh;
    if (h - g_ov_qt >= 64) { return; } /* voll: Taste verwerfen */
    g_ov_q[h & 63] = vk;
    MemoryBarrier();
    InterlockedExchange(&g_ov_qh, h + 1);
}

/* W188: Pause-Tasten (Profil-Aktion "pause", hooks_input.c); leer -> Standard PAUSE */
void sb_ovl_set_pause_binding(const int *vks, int n, unsigned padmask)
{
    int i;
    for (i = 0; i < 4; i++) { InterlockedExchange(&g_ov_pause_vk[i], i < n ? vks[i] : 0); }
    if (n <= 0) { InterlockedExchange(&g_ov_pause_vk[0], VK_PAUSE); }
    InterlockedExchange(&g_ov_pause_pad, (LONG)padmask);
    HLOG_I("MENU: Pause-Belegung: Tasten %s0x%02X 0x%02X 0x%02X 0x%02X, Pad-Maske 0x%04X", n <= 0 ? "(Standard) " : "",
           (unsigned)g_ov_pause_vk[0], (unsigned)g_ov_pause_vk[1], (unsigned)g_ov_pause_vk[2], (unsigned)g_ov_pause_vk[3],
           padmask);
}

/* W195 PHOTO-MODE: Foto-Tasten (Profil-Aktion "photo", hooks_input.c); leer -> Standard Shift+F12 (W290).
 * W290: mit Zusatztasten (mods wie imap_bind_key_combos; NULL = keine). */
void sb_ovl_set_photo_binding(const int *vks, const int *mods, int n, unsigned padmask)
{
    int i;
    for (i = 0; i < 4; i++) {
        InterlockedExchange(&g_ov_photo_vk[i], i < n ? vks[i] : 0);
        InterlockedExchange(&g_ov_photo_mod[i], i < n && mods ? mods[i] : 0);
    }
    if (n <= 0) { InterlockedExchange(&g_ov_photo_vk[0], VK_F12); InterlockedExchange(&g_ov_photo_mod[0], 1); }
    InterlockedExchange(&g_ov_photo_pad, (LONG)padmask);
    HLOG_I("MENU: Foto-Belegung: Tasten %s0x%02X 0x%02X 0x%02X 0x%02X, Pad-Maske 0x%04X", n <= 0 ? "(Standard) " : "",
           (unsigned)g_ov_photo_vk[0], (unsigned)g_ov_photo_vk[1], (unsigned)g_ov_photo_vk[2], (unsigned)g_ov_photo_vk[3],
           padmask);
}

/* W290 QUICK-SHOT: Tasten der Aktion "quick_shot" (hooks_input.c). n = 0: Taste aus (Profilzeile leer). */
void sb_ovl_set_qshot_binding(const int *vks, const int *mods, int n, unsigned padmask)
{
    int i;
    for (i = 0; i < 4; i++) {
        InterlockedExchange(&g_ov_qs_vk[i], i < n ? vks[i] : 0);
        InterlockedExchange(&g_ov_qs_mod[i], i < n && mods ? mods[i] : 0);
    }
    InterlockedExchange(&g_ov_qs_pad, (LONG)padmask);
    HLOG_I("MENU: Schnell-Screenshot-Belegung: Tasten 0x%02X/%u 0x%02X/%u, Pad-Maske 0x%04X", (unsigned)g_ov_qs_vk[0],
           (unsigned)g_ov_qs_mod[0], (unsigned)g_ov_qs_vk[1], (unsigned)g_ov_qs_mod[1], padmask);
}

/* W756 GRAIN-GIF: Tasten der Aktion "grain_gif" (hooks_input.c). n = 0: Taste aus (Standard). */
void sb_ovl_set_ggif_binding(const int *vks, const int *mods, int n)
{
    int i;
    for (i = 0; i < 4; i++) {
        InterlockedExchange(&g_gg_vk[i], i < n ? vks[i] : 0);
        InterlockedExchange(&g_gg_mod[i], i < n && mods ? mods[i] : 0);
    }
    HLOG_I("MENU: Korn-GIF-Belegung: Tasten 0x%02X/%u 0x%02X/%u", (unsigned)g_gg_vk[0], (unsigned)g_gg_mod[0],
           (unsigned)g_gg_vk[1], (unsigned)g_gg_mod[1]);
}

/* W668 BOT-NEXT: Tasten der Aktion "bot_menu" (hooks_input.c). n = 0: Taste aus (Profilzeile leer). */
void sb_ovl_set_bots_binding(const int *vks, const int *mods, int n)
{
    int i;
    for (i = 0; i < 4; i++) {
        InterlockedExchange(&g_bt_vk[i], i < n ? vks[i] : 0);
        InterlockedExchange(&g_bt_mod[i], i < n && mods ? mods[i] : 0);
    }
    HLOG_I("MENU: Bot-Overlay-Belegung: Tasten 0x%02X/%u 0x%02X/%u", (unsigned)g_bt_vk[0], (unsigned)g_bt_mod[0],
           (unsigned)g_bt_vk[1], (unsigned)g_bt_mod[1]);
}

/* W710 BOT-LOBBYLIST: A auf einer Bot-Zeile der Lobby-Liste (Spiel-Thread) - Bot-Overlay direkt auf Eintrag idx
 * (Bearbeiten/Entfernen). Nur bei geschlossenem Overlay und bearbeitbarer Liste (Host bzw. offline); 1 = angefordert. */
int sb_ovl_request_bot_edit(int idx, const char *why)
{
    if (!g_cfg.overlay || g_ov_open || idx < 0 || idx >= LBR_MAX || loc_botui_status() != LBU_EDIT) { return 0; }
    HLOG_I("MENU: Bot-Overlay angefordert (%s, Eintrag %d)", why ? why : "", idx + 1);
    g_bt_from_menu = 0;
    g_ov_why_req = "bot row"; /* W423 */
    InterlockedExchange(&g_bt_req_edit, idx);
    InterlockedExchange(&g_ov_req, SC_BOTS);
    InterlockedExchange(&g_ov_open, 1);
    return 1;
}

/* W668: Bot-Overlay oeffnen bzw. schliessen (Pad-Flanke im Hook; Taste: Fenster). Nur ausserhalb der Mission in einer LoC-
 * System-Link-Lobby; sonst ohne Wirkung (die Taste gehoert dann dem Spiel). 1 = verarbeitet. */
int sb_ovl_request_bots(const char *why)
{
    HWND h = sb_render_hwnd();
    if (!g_cfg.overlay || !loc_botui_avail() || loc_botui_status() == LBU_MISSION) { return 0; }
    if (g_ov_open) { /* Ring gehoert dem UI-Thread */
        if (h) { PostMessageA(h, OV_MSG_TEST, (WPARAM)OK_BOTS, 0); }
        return 1;
    }
    HLOG_I("MENU: Bot-Overlay angefordert (%s)", why ? why : "");
    g_bt_from_menu = 0;
    g_ov_why_req = "bot_menu binding"; /* W423 */
    InterlockedExchange(&g_ov_req, SC_BOTS);
    InterlockedExchange(&g_ov_open, 1);
    return 1;
}

static int ov_mods_now(void);
static int ov_is_bots_vk(int vk)
{
    int i, m = ov_mods_now();
    for (i = 0; i < 4; i++) {
        if (g_bt_vk[i] && g_bt_vk[i] == vk && g_bt_mod[i] == m) { return 1; }
    }
    return 0;
}

/* W290: Schnell-Screenshot anfordern (Fenster, Pad-Flanke im Hook, Test-Hook). Laufende Aufnahme: ignoriert. */
void sb_ovl_request_qshot(const char *why)
{
    if (!g_cfg.overlay || !g_cfg.photo_mode) { return; }
    if (g_qs_state != QS_IDLE || g_qs_req) { HLOG_I("QUICKSHOT: Druck ignoriert (Aufnahme laeuft)"); return; }
    InterlockedExchange(&g_qs_req, 1);
    HLOG_I("QUICKSHOT: angefordert (%s, f=%u)", why ? why : "", g_present_no);
}

/* W290: Zusatztasten jetzt (Bit 0 Shift, 1 Strg, 2 Alt) */
static volatile LONG g_ov_test_mods = -1; /* TEST(W559): Zusatztasten aus dem Test-Hook (-1 = echte Tastatur) */
static int ov_mods_now(void)
{
    if (g_ov_test_mods >= 0) { return (int)g_ov_test_mods; }
    return ((GetKeyState(VK_SHIFT) & 0x8000) ? 1 : 0) | ((GetKeyState(VK_CONTROL) & 0x8000) ? 2 : 0) |
           ((GetKeyState(VK_MENU) & 0x8000) ? 4 : 0);
}

/* W290: Tastenname "Shift+F12" der ersten Belegung (leer = keine F-/Buchstabentaste) */
static void ov_key_label(const volatile LONG *vk, const volatile LONG *mod, wchar_t *out, int cap)
{
    wchar_t k[16];
    int v = (int)vk[0], m = (int)mod[0];
    out[0] = 0;
    if (v >= VK_F1 && v <= VK_F24) { _snwprintf_s(k, 16, _TRUNCATE, L"F%d", v - VK_F1 + 1); }
    else if ((v >= 'A' && v <= 'Z') || (v >= '0' && v <= '9')) { _snwprintf_s(k, 16, _TRUNCATE, L"%c", (wchar_t)v); }
    else if (v == VK_SNAPSHOT) { wcscpy_s(k, 16, L"PrtSc"); }
    else { return; }
    _snwprintf_s(out, cap, _TRUNCATE, L"%s%s%s%s", (m & 2) ? L"Ctrl+" : L"", (m & 4) ? L"Alt+" : L"", (m & 1) ? L"Shift+" : L"", k);
}

/* W211: no fallback after loading a profile: empty bindings stay disabled. */
void sb_ovl_set_feedback_binding(int clip, const int *vks, int n)
{
    int i;
    for (i = 0; i < 4; ++i) { InterlockedExchange(&g_fb_vk[clip != 0][i], i < n ? vks[i] : 0); }
    InterlockedOr(&g_fb_bind_known, clip ? 2 : 1); /* W222: Alpha-Hinweis zeigt die echte Belegung */
    g_ov_dirty = 1;
}

void sb_ovl_request_feedback(int clip)
{
    if (!g_cfg.overlay || g_ov_open || sb_clip_active()) { return; }
    if (InterlockedCompareExchange(&g_fb_hot_request, clip ? 2 : 1, 0)) { return; }
    if (!clip) {
        g_ov_why_req = "feedback key"; /* W423 */
        InterlockedExchange(&g_ov_req, SC_FBKIND);
        InterlockedExchange(&g_ov_open, 1);
        if (!g_pn_net) { sb_pause_request(1, "Feedback hotkey"); } /* W357: im Netzspiel laeuft das Spiel weiter */
    }
}

/* W195: Foto-Aktion vom Spiel-Thread (Pad/Controller-Bindung, Flanke) */
void sb_ovl_request_photo(const char *why)
{
    if (!g_cfg.overlay || !g_cfg.photo_mode || g_cfg.vr_enable) { return; }
    if (g_pn_net) { ov_pn_hint(2); return; } /* W357 */
    if (g_ov_open) { /* Ring gehoert dem UI-Thread: ueber dessen Nachricht */
        HWND h = sb_render_hwnd();
        if (h) { PostMessageA(h, OV_MSG_TEST, (WPARAM)OK_PHOTO, 0); }
        return;
    }
    HLOG_I("MENU: Fotomodus angefordert (%s)", why ? why : "");
    g_ph_from_menu = 0;
    g_ov_why_req = "controller binding photo"; /* W423 */
    InterlockedExchange(&g_ov_req, SC_PHOTO);
    InterlockedExchange(&g_ov_open, 1);
}

static int ov_is_photo_vk(int vk)
{
    int i, m = ov_mods_now();
    for (i = 0; i < 4; i++) {
        if (g_ov_photo_vk[i] && g_ov_photo_vk[i] == vk && g_ov_photo_mod[i] == m) { return 1; } /* W290: Zusatztasten exakt */
    }
    return 0;
}

static int ov_is_ggif_vk(int vk) /* W756 */
{
    int i, m = ov_mods_now();
    for (i = 0; i < 4; i++) {
        if (g_gg_vk[i] && g_gg_vk[i] == vk && g_gg_mod[i] == m) { return 1; }
    }
    return 0;
}

static int ov_is_qshot_vk(int vk) /* W290 */
{
    int i, m = ov_mods_now();
    for (i = 0; i < 4; i++) {
        if (g_ov_qs_vk[i] && g_ov_qs_vk[i] == vk && g_ov_qs_mod[i] == m) { return 1; }
    }
    return 0;
}

/* W195: Kamera-Taste -> Bit (Fotomodus, gehalten) */
static LONG ov_ph_keybit(int vk)
{
    switch (vk) {
    case 'W': return PK_W;
    case 'S': return PK_S;
    case 'A': return PK_A;
    case 'D': return PK_D;
    case 'Q': return PK_Q;
    case 'E': return PK_E;
    case 'J': return PK_J;
    case 'L': return PK_L;
    case 'I': return PK_I;
    case 'K': return PK_K;
    default: return 0;
    }
}

/* W188: Pause-Aktion vom Spiel-Thread (Pad/Controller-Bindung, Flanke) */
void sb_ovl_request_pause(const char *why)
{
    if (!g_cfg.overlay || g_ov_open) { return; }
    if (g_pn_net) { ov_pn_hint(1); return; } /* W357 */
    HLOG_I("MENU: Pause angefordert (%s)", why ? why : "");
    g_ov_why_req = "controller/joystick binding pause"; /* W423 */
    InterlockedExchange(&g_ov_req, SC_PAUSED);
    InterlockedExchange(&g_ov_open, 1);
}

static int ov_is_pause_vk(int vk)
{
    int i;
    for (i = 0; i < 4; i++) {
        if (g_ov_pause_vk[i] && g_ov_pause_vk[i] == vk) { return 1; }
    }
    return 0;
}

/* UI-Thread: Overlay mit Bildschirm sc oeffnen */
static void ov_open_ui(int sc)
{
    if (g_pn_net && (sc == SC_PAUSED || sc == SC_PHOTO)) { /* W357 LOC-PAUSE-NET */
        ov_pn_hint(sc == SC_PHOTO ? 2 : 1);
        return;
    }
    InterlockedExchange(&g_ov_swallow_k, 0);
    InterlockedExchange(&g_ov_swallow_m, 0);
    InterlockedExchange(&g_ov_req, sc);
    InterlockedExchange(&g_ov_open, 1);
    imouse_release_keys(); /* gehaltene Spiel-Tasten loesen */
    imouse_menu_capture(1); /* W188: Maus frei (Zeiger sichtbar) */
}

/* Client-Koordinaten (lParam) -> Backbuffer-Pixel */
static LONG ov_click_code(HWND w, LPARAM lp)
{
    RECT rc;
    int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    if (GetClientRect(w, &rc) && rc.right > 0 && rc.bottom > 0) {
        x = (int)((long long)x * (long long)g_bb_w / rc.right);
        y = (int)((long long)y * (long long)g_bb_h / rc.bottom);
    }
    x = ov_clamp(x, 0, 0x7FFF);
    y = ov_clamp(y, 0, 0x7FFF);
    return OK_CLICK | ((LONG)x << 15) | (LONG)y;
}

int sb_ovl_wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (!g_cfg.overlay) { return 0; }
    loc_chat_ime_tick(w); /* W452: IME nur bei offener Chatzeile (auch wenn das Menue die Zeile geschlossen hat) */
    if (!g_ov_open && loc_chat_wndproc(w, msg, wp, lp)) { return 1; } /* W437: Chatzeile (nur LoC online) vor dem Menue */
    switch (msg) {
    case OV_MSG_TEST: /* TEST(W188): interne Taste (z. B. Umschalt+TAB, Mausrad) ueber den Ring */
        if (g_ov_open) { ov_qpush((int)wp); }
        return 1;
    case OV_MSG_CLOSED: /* W203: queued close may arrive after another open. */
        imouse_menu_capture(sb_ovl_open());
        return 1;
    case OV_MSG_OPENED: /* W222: wie ov_open_ui, aber vom Render-Thread angestossen */
        if (sb_ovl_open()) {
            imouse_release_keys();
            imouse_menu_capture(1);
        }
        return 1;
    case WM_KEYDOWN:
        if (g_ov_open && g_ov_welcome_on && wp != VK_F10) { /* W222: beliebige Taste schliesst den Alpha-Hinweis */
            if (!(lp & 0x40000000)) { ov_qpush(VK_RETURN); }
            return 1;
        }
        if (wp == VK_ESCAPE) {
            if (!(lp & 0x40000000)) { /* keine Autowiederholung */
                if (!g_ov_open) { g_ov_why_req = "keyboard Esc"; ov_open_ui(g_cfg.game_menu ? SC_MENU : SC_SET); } /* W188: zuerst das Spielmenue; W423: Grund */
                else { ov_qpush(VK_ESCAPE); } /* zurueck/zu entscheidet der Render-Thread je Bildschirm */
            }
            return 1;
        }
        if (!g_ov_textmode) {
            int c, i;
            for (c = 0; c < 2; ++c) for (i = 0; i < 4; ++i) {
                if (g_fb_vk[c][i] && wp == (WPARAM)g_fb_vk[c][i]) {
                    if (!(lp & 0x40000000)) {
                        sb_ovl_request_feedback(c);
                        if (g_ov_open) { imouse_release_keys(); imouse_menu_capture(1); }
                    }
                    return 1;
                }
            }
        }
        if (!g_ov_textmode && !g_ov_open && sb_ov_key((unsigned)wp, (lp & 0x40000000) != 0)) { return 1; } /* W278: Original <-> eigene */
        if (!g_ov_textmode && wp != VK_F10 && ov_is_pause_vk((int)wp)) { /* W188: Pause-Taste */
            if (!(lp & 0x40000000)) {
                if (!g_ov_open) { g_ov_why_req = "keyboard pause key"; ov_open_ui(SC_PAUSED); }
                else { ov_qpush(OK_PAUSE); }
            }
            return 1;
        }
        if (!g_ov_textmode && wp != VK_F10 && ov_is_bots_vk((int)wp)) { /* W668: Bot-Overlay (nur LoC-System-Link-Lobby) */
            if (lp & 0x40000000) { return g_ov_open && g_ov_scr == SC_BOTS; }
            if (g_ov_open && g_ov_scr != SC_BOTS) { /* anderes Menue offen: Taste ohne Wirkung */ }
            else if (!g_ov_open && loc_botui_avail() && loc_botui_status() != LBU_MISSION) {
                g_bt_from_menu = 0;
                g_ov_why_req = "keyboard bot_menu";
                ov_open_ui(SC_BOTS);
                return 1;
            } else if (g_ov_open) {
                ov_qpush(OK_BOTS);
                return 1;
            }
        }
        if (!g_ov_textmode && wp != VK_F10 && ov_is_ggif_vk((int)wp)) { /* W756: Korn-GIF (auch bei offenem Menue/Pause) */
            if (!(lp & 0x40000000)) { sb_ovl_request_ggif("Taste"); }
            return 1;
        }
        if (!g_ov_textmode && wp != VK_F10 && ov_is_qshot_vk((int)wp) && g_cfg.photo_mode) { /* W290: Schnell-Screenshot */
            if (!(lp & 0x40000000)) {
                if (!g_ov_open) { sb_ovl_request_qshot("Taste"); }
                else { ov_qpush(OK_PSHOT); } /* im Fotomodus = Foto, in anderen Menues ohne Wirkung */
            }
            return 1;
        }
        if (!g_ov_textmode && wp != VK_F10 && ov_is_photo_vk((int)wp) && g_cfg.photo_mode) { /* W195: Foto-Taste */
            if (!(lp & 0x40000000)) {
                if (!g_ov_open) {
                    if (g_cfg.vr_enable) { HLOG_I("MENU: Foto-Taste im VR-Betrieb ohne Wirkung (Fotomodus aus)"); }
                    else { g_ph_from_menu = 0; ov_open_ui(SC_PHOTO); }
                } else {
                    ov_qpush(OK_PHOTO);
                }
            }
            return 1;
        }
        if (!g_ov_open || wp == VK_F10) { return 0; }
        if (!g_ov_textmode && ov_peek_vk() > 0 && (int)wp == ov_peek_vk()) { /* W193: Menue ausblenden, solange gehalten */
            if (!InterlockedExchange(&g_ov_peek, 1)) { HLOG_I("MENU: ausgeblendet (Taste gehalten, f=%u)", g_present_no); }
            return 1;
        }
        if (g_ov_textmode) { /* W188: Feedback-Text - Zeichen kommen als WM_CHAR */
            if (wp == VK_BACK || ((wp == VK_RETURN) && !(lp & 0x40000000))) { ov_qpush((int)wp); }
            return 1;
        }
        if (g_ov_scr == SC_PHOTO && ov_ph_keybit((int)wp)) { /* W195: Kamera-Tasten (gehalten) */
            InterlockedOr(&g_ph_keys, ov_ph_keybit((int)wp));
            return 1;
        }
        if (wp == VK_UP || wp == VK_DOWN || wp == VK_LEFT || wp == VK_RIGHT) {
            ov_qpush((int)wp); /* Autowiederholung erlaubt */
        } else if (wp == VK_TAB && !(lp & 0x40000000)) {
            ov_qpush((GetKeyState(VK_SHIFT) & 0x8000) ? OK_BTAB : VK_TAB); /* W188: Umschalt+TAB = Seite zurueck */
        } else if ((wp == VK_RETURN || wp == VK_SPACE || wp == 'B') && !(lp & 0x40000000)) {
            ov_qpush((int)wp);
        } else if (g_ov_scr == SC_BOTS && (wp == VK_DELETE || wp == VK_HOME || wp == VK_END)) {
            ov_qpush((int)wp); /* W715: Bot-Panel - Entf entfernt, Pos1/Ende springen */
        } else {
            InterlockedIncrement(&g_ov_swallow_k);
        }
        return 1;
    case WM_SYSKEYDOWN: /* W283: Alt+Taste als Vergleichstaste (sonst unveraendert durchgereicht) */
        if (!g_ov_textmode && !g_ov_open && sb_ov_key((unsigned)wp, (lp & 0x40000000) != 0)) { return 1; }
        if (!g_ov_textmode && ov_is_ggif_vk((int)wp)) { /* W756: Alt+Taste */
            if (!(lp & 0x40000000)) { sb_ovl_request_ggif("Taste"); }
            return 1;
        }
        if (!g_ov_textmode && !g_ov_open && g_cfg.photo_mode && ov_is_qshot_vk((int)wp)) { /* W290: Alt+Taste */
            if (!(lp & 0x40000000)) { sb_ovl_request_qshot("Taste"); }
            return 1;
        }
        if (!g_ov_textmode && !g_ov_open && g_cfg.photo_mode && !g_cfg.vr_enable && ov_is_photo_vk((int)wp)) {
            if (!(lp & 0x40000000)) { g_ph_from_menu = 0; ov_open_ui(SC_PHOTO); }
            return 1;
        }
        return 0;
    case WM_KEYUP:
        if (wp == VK_ESCAPE) { return 1; }
        /* W290: Druck-Taste meldet Windows nur als WM_KEYUP (falls belegt; Windows 11 oeffnet sonst das Snipping Tool) */
        if (wp == VK_SNAPSHOT && !g_ov_textmode && g_cfg.photo_mode && ov_is_qshot_vk(VK_SNAPSHOT)) {
            if (!g_ov_open) { sb_ovl_request_qshot("Taste"); } else { ov_qpush(OK_PSHOT); }
            return 1;
        }
        if (ov_ph_keybit((int)wp) && (g_ph_keys & ov_ph_keybit((int)wp))) { /* W195: Kamera-Taste los */
            InterlockedAnd(&g_ph_keys, ~ov_ph_keybit((int)wp));
            return g_ov_open ? 1 : 0;
        }
        if (g_ov_peek && ov_peek_vk() > 0 && (int)wp == ov_peek_vk()) { /* W193 */
            InterlockedExchange(&g_ov_peek, 0);
            HLOG_I("MENU: wieder eingeblendet (f=%u)", g_present_no);
            return g_ov_open ? 1 : 0;
        }
        if (!g_ov_open || wp == VK_F10) { return 0; }
        return 1;
    case WM_CHAR:
        if (g_ov_open && g_ov_textmode && wp >= 32 && wp != 127 && wp <= 0xFFFF) {
            ov_qpush(OK_CHAR | (int)wp); /* W192: Unicode-Fenster liefert UTF-16 */
        }
        return g_ov_open ? 1 : (wp == 0x1B);
    case WM_MOUSEMOVE: /* W188: Zeiger ueber den Zeilen waehlt (Render-Thread), Spiel-Eingabe bleibt gesperrt */
        if (g_ov_open && g_ph_drag) { /* W195: Ziehen im Fotomodus dreht die Kamera */
            LONG x = (short)LOWORD(lp), y = (short)HIWORD(lp);
            if (!(wp & MK_LBUTTON)) {
                InterlockedExchange(&g_ph_drag, 0);
            } else {
                InterlockedExchangeAdd(&g_ph_mdx, x - g_ph_lx);
                InterlockedExchangeAdd(&g_ph_mdy, y - g_ph_ly);
                g_ph_lx = x;
                g_ph_ly = y;
            }
            return 0;
        }
        if (g_ov_open) {
            LONG c = ov_click_code(w, lp);
            InterlockedExchange(&g_ov_mx, (c >> 15) & 0x7FFF);
            InterlockedExchange(&g_ov_my, c & 0x7FFF);
            InterlockedIncrement(&g_ov_mgen);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (!g_ov_open) { return 0; }
        ov_qpush(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? OK_WUP : OK_WDN);
        return 1;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        if (!g_ov_open) { return 0; }
        InterlockedIncrement(&g_ov_swallow_m);
        if (g_ov_scr == SC_PHOTO) { /* W195: Klick ausserhalb des Panels (oder Panel ausgeblendet) = Kamera ziehen */
            LONG c = ov_click_code(w, lp);
            int bx = (int)((c >> 15) & 0x7FFF), by = (int)(c & 0x7FFF);
            if (g_ov_peek || bx < g_hit_x0 || bx >= g_hit_x0 + g_hit_w || by < g_hit_y0 || by >= g_hit_y0 + g_hit_h) {
                g_ph_lx = (short)LOWORD(lp);
                g_ph_ly = (short)HIWORD(lp);
                InterlockedExchange(&g_ph_drag, 1);
                if (msg == WM_LBUTTONDOWN && !g_cfg.overlay_test[0]) { SetCapture(w); }
                return 1;
            }
        }
        ov_qpush((int)ov_click_code(w, lp)); /* W188: Klick waehlt/loest aus */
        return 1;
    case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN:
    case WM_RBUTTONDBLCLK: case WM_MBUTTONDBLCLK: case WM_XBUTTONDBLCLK:
        if (!g_ov_open) { return 0; }
        InterlockedIncrement(&g_ov_swallow_m);
        if (msg == WM_RBUTTONDOWN || g_ov_welcome_on) { ov_qpush(VK_ESCAPE); } /* W188: rechte Maustaste = zurueck; W222: jede Taste schliesst den Hinweis */
        return 1;
    case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP: case WM_XBUTTONUP:
        if (msg == WM_LBUTTONUP && g_ph_drag) { /* W195 */
            InterlockedExchange(&g_ph_drag, 0);
            if (GetCapture() == w) { ReleaseCapture(); }
        }
        return g_ov_open ? 1 : 0;
    default:
        return 0;
    }
}

int sb_ovl_input_blocked(void)
{
    if (g_ov_open) {
        InterlockedIncrement(&g_ov_blocked_q);
        return 1;
    }
    return 0;
}

int sb_ovl_open(void)
{
    return g_ov_open != 0;
}

/* ------------------------------------------------------------------ */
/* Test-Hook overlay_test: "<bild>:<aktion>,..." (Bild = Present-Nr.,   */
/* mN = N Bilder nach Missionsbeginn, +N = N nach dem vorigen Schritt).  */
/* (mK.N = N Bilder nach Beginn der K-ten Mission, Modus 4).               */
/* Aktionen: ESC UP DOWN LEFT RIGHT ENTER SPACE B, einzelne Buchstaben/  */
/* Ziffern, VK<hex>, SHOT, FOCUS1/FOCUS0 (input_test_hook), LOG.        */
/* W261: ALTTAB0/ALTTAB1 (Nachrichtenfolge Alt-Tab weg/zurueck),       */
/* SIZEMIN/SIZERES (WM_SIZE), ICONIC/UNICONIC (nur window_hidden=1).   */
/* Tasten gehen per PostMessage an das EIGENE Fenster (fokusneutral).   */
/* ------------------------------------------------------------------ */
static void ov_test_parse(void)
{
    const char *p = g_cfg.overlay_test;
    g_ov_test_parsed = 1;
    while (*p && g_ov_nsteps < (int)(sizeof g_ov_steps / sizeof g_ov_steps[0])) {
        ov_step_t *s = &g_ov_steps[g_ov_nsteps];
        char act[32];
        int n = 0;
        memset(s, 0, sizeof *s);
        while (*p == ' ' || *p == ',') { p++; }
        if (!*p) { break; }
        if (*p == 'm' || *p == 'M') {
            s->rel = 1;
            p++;
            s->mi = 0;
            { /* mK.N = K-te Mission (1-basiert) */
                const char *q = p;
                unsigned k = (unsigned)strtoul(q, (char **)&q, 10);
                if (*q == '.' && k >= 1u && k <= 8u) { s->mi = (int)k - 1; p = q + 1; }
            }
        }
        else if (*p == '+') { s->rel = 2; p++; }
        else if (*p == 'b') { s->rel = 3; p++; } /* W192: Bink-Bildnummer */
        else if (*p == 'p') { s->rel = 4; p++; } /* W290: Bilder nach Beginn der Replay-Wiedergabe (REPLAY-AUTO PLAY) */
        else if (*p == 'q') { s->rel = 5; p++; } /* W590: Bilder nach Ende der Menuefuehrung (MISSION-AUTO DONE) */
        s->at = (unsigned)strtoul(p, (char **)&p, 10);
        if (*p != ':') { HLOG_W("OVERLAY test: Syntaxfehler bei '%s'", p); break; }
        p++;
        while (*p && *p != ',' && n < 31) { act[n++] = *p++; }
        act[n] = '\0';
        s->act = OA_KEY;
        if (_stricmp(act, "SHOT") == 0) { s->act = OA_SHOT; }
        else if (_stricmp(act, "FOCUS1") == 0) { s->act = OA_FOCUS1; }
        else if (_stricmp(act, "FOCUS0") == 0) { s->act = OA_FOCUS0; }
        else if (_stricmp(act, "LOG") == 0) { s->act = OA_LOG; }
        else if (_stricmp(act, "TOAST") == 0) { s->act = OA_TOAST; } /* W467 TEST: Einblendung (Bildbeleg Overlays) */
        else if (_strnicmp(act, "SKIN=", 5) == 0) { s->act = OA_SKIN; s->vk = atoi(act + 5); } /* W564 TEST */
        else if (_strnicmp(act, "SCHEME=", 7) == 0) { s->act = OA_SCHEME; s->vk = atoi(act + 7); } /* W564b TEST */
        else if (_stricmp(act, "PHUDPOS") == 0) { s->act = OA_PHUDPOS; } /* W122: Leistungs-Overlay Ecke (wie Shift+F2) */
        else if (_stricmp(act, "NHUD") == 0) { s->act = OA_NHUD; }       /* W374: Netz-Overlay an/aus (wie F3) */
        else if (_stricmp(act, "NHUDPOS") == 0) { s->act = OA_NHUDPOS; } /* W374: Netz-Overlay Ecke (wie Shift+F3) */
        else if (_stricmp(act, "BOTS") == 0) { s->act = OA_BOTS; }       /* W668: Bot-Overlay (wie bot_menu) */
        else if (_stricmp(act, "GGIF") == 0) { s->act = OA_GGIF; }       /* W756: Korn-GIF (wie grain_gif) */
        else if (_stricmp(act, "BOTTRY") == 0) { s->act = OA_BOTTRY; }   /* W736 TEST: Liste aendern, Ergebnis loggen */
        else if (_stricmp(act, "F2") == 0) { s->vk = VK_F2; }            /* W374: echte Taste ans Fenster */
        else if (_stricmp(act, "F3") == 0) { s->vk = VK_F3; }            /* W374 */
        else if (_stricmp(act, "ESC") == 0) { s->vk = VK_ESCAPE; }
        else if (_stricmp(act, "UP") == 0) { s->vk = VK_UP; }
        else if (_stricmp(act, "DOWN") == 0) { s->vk = VK_DOWN; }
        else if (_stricmp(act, "LEFT") == 0) { s->vk = VK_LEFT; }
        else if (_stricmp(act, "RIGHT") == 0) { s->vk = VK_RIGHT; }
        else if (_stricmp(act, "ENTER") == 0) { s->vk = VK_RETURN; }
        else if (_stricmp(act, "SPACE") == 0) { s->vk = VK_SPACE; }
        else if (_stricmp(act, "LCLICK") == 0) { s->vk = VK_LBUTTON; }
        /* W188 GAME-MENU: Umschalt+TAB, Mausrad, Texteingabe, Mausklick auf Zeile/Tab, Pad-Tasten, Zustand */
        else if (_stricmp(act, "TAB") == 0) { s->vk = VK_TAB; }
        else if (_stricmp(act, "BTAB") == 0) { s->act = OA_TKEY; s->vk = OK_BTAB; }
        else if (_stricmp(act, "WHEELU") == 0) { s->act = OA_TKEY; s->vk = OK_WUP; }
        else if (_stricmp(act, "WHEELD") == 0) { s->act = OA_TKEY; s->vk = OK_WDN; }
        else if (_stricmp(act, "BACK") == 0) { s->vk = VK_BACK; }
        else if (_stricmp(act, "PAUSE") == 0) { s->vk = VK_PAUSE; }
        else if (_stricmp(act, "STATE") == 0) { s->act = OA_STATE; }
        else if (_stricmp(act, "CHECK") == 0) { s->act = OA_CHECK; } /* W291 */
        else if (_stricmp(act, "PEEKDN") == 0) { s->act = OA_PEEK; s->vk = 1; } /* W193 */
        else if (_stricmp(act, "PEEKUP") == 0) { s->act = OA_PEEK; s->vk = 0; }
        else if (_stricmp(act, "F11") == 0) { s->vk = VK_F11; }
        else if (_stricmp(act, "F9") == 0) { s->vk = VK_F9; }
        else if (_stricmp(act, "PHOTO") == 0) { s->act = OA_PHOTO; } /* W195 */
        else if (_stricmp(act, "QSHOT") == 0) { s->act = OA_QSHOT; s->vk = -1; } /* W290: Schnell-Screenshot (Taste der Belegung) */
        else if (_stricmp(act, "SHIFT1") == 0) { s->act = OA_MODS; s->vk = 1; } /* W559: Umschalt gilt als gehalten (Tastenabgleich) */
        else if (_stricmp(act, "SHIFT0") == 0) { s->act = OA_MODS; s->vk = -1; } /* W559: wieder echte Tastatur */
        else if (_strnicmp(act, "QSHOT=", 6) == 0) { /* W290: QSHOT=<ansicht>.<groesse>, z. B. QSHOT=1.4k */
            const char *q = act + 6;
            s->act = OA_QSHOT;
            s->vk = (int)strtol(q, (char **)&q, 10);
            s->txt[0] = 0;
            if (*q == '.') { strcpy_s(s->txt, sizeof s->txt, q + 1); }
        }
        /* W261 FILM-ALTTAB: echte Nachrichtenfolge eines Alt-Tab an das EIGENE Fenster (kein Fokuswechsel) */
        else if (_stricmp(act, "ALTTAB0") == 0) { s->act = OA_WMSG; s->vk = 0; }
        else if (_stricmp(act, "ALTTAB1") == 0) { s->act = OA_WMSG; s->vk = 1; }
        else if (_stricmp(act, "SIZEMIN") == 0) { s->act = OA_WMSG; s->vk = 2; }
        else if (_stricmp(act, "SIZERES") == 0) { s->act = OA_WMSG; s->vk = 3; }
        else if (_stricmp(act, "ICONIC") == 0) { s->act = OA_WMSG; s->vk = 4; }
        else if (_stricmp(act, "UNICONIC") == 0) { s->act = OA_WMSG; s->vk = 5; }
        else if (_stricmp(act, "CLICKACT") == 0) { s->act = OA_WMSG; s->vk = 6; } /* W299: Fenster per Linksklick aktivieren (Fokus-Klick) */
        else if (_strnicmp(act, "KDN=", 4) == 0 && act[4]) { s->act = OA_KDN; s->vk = toupper((unsigned char)act[4]); }
        else if (_strnicmp(act, "KUP=", 4) == 0 && act[4]) { s->act = OA_KUP; s->vk = toupper((unsigned char)act[4]); }
        else if (_strnicmp(act, "MDRAG", 5) == 0 && act[5]) { s->act = OA_MDRAG; strcpy_s(s->txt, sizeof s->txt, act + 5); }
        else if (_strnicmp(act, "U+", 2) == 0) { s->act = OA_CHAR; s->vk = (int)strtoul(act + 2, NULL, 16); }
        else if (_strnicmp(act, "TXT=", 4) == 0) { s->act = OA_TXT; strcpy_s(s->txt, sizeof s->txt, act + 4); }
        else if ((_strnicmp(act, "MROW", 4) == 0 || _strnicmp(act, "MHOV", 4) == 0) && act[4]) { /* W197; W715: MROWk.z Zone */
            const char *q = strchr(act + 4, '.');
            s->act = (act[1] == 'R' || act[1] == 'r') ? OA_MROW : OA_MHOV;
            s->vk = atoi(act + 4);
            s->txt[0] = q && q[1] ? q[1] : 0; /* Bot-Panel: g Zahnrad/Plus, x Entfernen, l/r Wert links/rechts */
            s->txt[1] = 0;
        }
        else if (_stricmp(act, "DEL") == 0) { s->vk = VK_DELETE; }       /* W715: Bot-Panel */
        else if (_stricmp(act, "HOME") == 0) { s->vk = VK_HOME; }
        else if (_stricmp(act, "END") == 0) { s->vk = VK_END; }
        else if (_strnicmp(act, "MTAB", 4) == 0 && act[4]) { s->act = OA_MTAB; s->vk = atoi(act + 4); }
        else if (_strnicmp(act, "PAD", 3) == 0 && act[3]) {
            static const struct { const char *n; unsigned b; } pb[] = {
                { "A", IMAP_PAD_A }, { "B", IMAP_PAD_B }, { "X", IMAP_PAD_X }, { "Y", IMAP_PAD_Y },
                { "UP", IMAP_PAD_DU }, { "DOWN", IMAP_PAD_DD }, { "LEFT", IMAP_PAD_DL }, { "RIGHT", IMAP_PAD_DR },
                { "LB", IMAP_PAD_LB }, { "RB", IMAP_PAD_RB }, { "START", IMAP_PAD_START }, { "BACK", IMAP_PAD_BACK } };
            size_t q;
            s->act = OA_PAD;
            for (q = 0; q < sizeof pb / sizeof pb[0]; q++) {
                if (_stricmp(act + 3, pb[q].n) == 0) { s->vk = (int)pb[q].b; }
            }
            if (!s->vk) { HLOG_W("OVERLAY test: unbekannte Pad-Taste '%s'", act); continue; }
        }
        else if (_strnicmp(act, "VK", 2) == 0 && act[2]) { s->vk = (int)strtoul(act + 2, NULL, 16); }
        else if (n == 1 && ((act[0] >= 'A' && act[0] <= 'Z') || (act[0] >= '0' && act[0] <= '9'))) { s->vk = act[0]; }
        else if (n == 1 && act[0] >= 'a' && act[0] <= 'z') { s->vk = act[0] - 32; }
        else { HLOG_W("OVERLAY test: unbekannte Aktion '%s'", act); continue; }
        g_ov_nsteps++;
    }
    HLOG_I("OVERLAY test: %d Schritte aus overlay_test", g_ov_nsteps);
}

static void ov_post_key(HWND h, int vk)
{
    if (vk == VK_LBUTTON) {
        PostMessageA(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(100, 100));
        PostMessageA(h, WM_LBUTTONUP, 0, MAKELPARAM(100, 100));
        return;
    }
    {
        LPARAM sc = (LPARAM)MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_VSC) << 16;
        PostMessageA(h, WM_KEYDOWN, (WPARAM)vk, 1 | sc);
        PostMessageA(h, WM_KEYUP, (WPARAM)vk, (LPARAM)(1 | sc | 0xC0000000u));
    }
}

/* W631 ESC-PRESET-FREEZE: Hinweis, solange die Pause nach dem Schliessen fuer die Vorab-Uebersetzung weiterlaeuft
 * (Einblendung wie Schnell-Screenshot; nur bei neuem Fortschritt bzw. einmal je Sekunde erneuert). */
static void ov_pw_hint(void)
{
    static int last_d = -1;
    static ULONGLONG last_t;
    int d = 0, t = 0;
    ULONGLONG now = GetTickCount64();
    wchar_t t1[160], fmt[200], t2[200];
    rq_ps_prewarm_progress(&d, &t);
    if (d == last_d && now - last_t < 250u) { return; } /* Ladeanzeige: Punkte laufen alle 250 ms weiter */
    if (last_d < 0 || d < last_d) { HLOG_I("OVERLAY: Pause bleibt, Shader der neuen Schatten-Variante werden vorbereitet (%d/%d, f=%u)", d, t, g_present_no); }
    last_d = d;
    last_t = now;
    sb_lang_w("ovl.pw_title", t1, 160);
    { static const wchar_t *const kDots[4] = { L"", L" .", L" . .", L" . . ." }; /* Nutzer 30.11.: "Ladekringel oder so" */
      wcsncat_s(t1, 160, kDots[(now / 250u) & 3u], _TRUNCATE); }
    sb_lang_w("ovl.pw_text", fmt, 200);
    if (wcsstr(fmt, L"%d")) { _snwprintf_s(t2, 200, _TRUNCATE, fmt, d, t); }
    else { wcsncpy_s(t2, 200, fmt, _TRUNCATE); }
    notify_post(NF_INFO, "prewarm", t1, t2, 1500u, 0); /* W787: Fortschritt ersetzt sich an Ort und Stelle */
}

static unsigned g_ov_play_f; /* W290: Present-Nr. beim Beginn der Replay-Wiedergabe (Test-Anker pN) */
static unsigned g_ov_mdone_f; /* W590: Present-Nr. beim Ende der Menuefuehrung (Test-Anker qN) */
static void ov_test_tick(unsigned n)
{
    HWND h;
    if (!g_cfg.overlay_test[0]) { return; }
    if (!g_ov_test_parsed) { ov_test_parse(); }
    { /* W232: Mission = sb_in_mission (Szene 0x2C + mloop 1 ohne Titel-Demo;
       * rq_in_mission allein trifft auch die Demo, der Ladezaehler [0x2EEA34]
       * war nur in der ersten Mission der Testkette 4) */
        int in = g_sba_loc ? loc_mouse_mission() : sb_in_mission(); /* W357: LoC-Anker (Lockstep + eigener VT, nur Testfolge) */
        if (in && !g_ov_in_mission && g_ov_nmission < 8) {
            g_ov_mission_f[g_ov_nmission++] = n;
            HLOG_I("OVERLAY test: Missionsbeginn #%d f=%u", g_ov_nmission, n);
        }
        g_ov_in_mission = in;
    }
    if (!g_ov_play_f && sb_rauto_phase(NULL) == RA_PLAY) { /* W290: Anker fuer pN */
        g_ov_play_f = n;
        HLOG_I("OVERLAY test: Replay-Wiedergabe ab f=%u", n);
    }
    if (!g_ov_mdone_f && sb_mauto_phase() == MA_DONE) { /* W590: Anker fuer qN */
        g_ov_mdone_f = n;
        HLOG_I("OVERLAY test: Menuefuehrung fertig ab f=%u", n);
    }
    h = sb_render_hwnd();
    while (g_ov_step < g_ov_nsteps && h) {
        ov_step_t *s = &g_ov_steps[g_ov_step];
        unsigned due;
        if (s->rel == 3) {
            if (sb_pause_movie_frame() < s->at) { return; }
            due = n;
        } else if (s->rel == 1) {
            if (s->mi >= g_ov_nmission) { return; }
            due = g_ov_mission_f[s->mi] + s->at;
        } else if (s->rel == 2) {
            due = g_ov_prev_f + s->at;
        } else if (s->rel == 4) { /* W290 */
            if (!g_ov_play_f) { return; }
            due = g_ov_play_f + s->at;
        } else if (s->rel == 5) { /* W590 */
            if (!g_ov_mdone_f) { return; }
            due = g_ov_mdone_f + s->at;
        } else {
            due = s->at;
        }
        if (n < due) { return; }
        g_ov_prev_f = n;
        g_ov_step++;
        switch (s->act) {
        case OA_SHOT: g_ov_shot_due = 1; break;
        case OA_SCHEME: /* W564b TEST */
            g_cfg.overlay_scheme = ovs_scheme_clamp(s->vk);
            ovs_theme_sync();
            g_ov_dirty = 1;
            break;
        case OA_SKIN: /* W564 TEST */
            g_cfg.overlay_skin = ovs_skin_clamp(s->vk);
            ovs_theme_sync();
            g_ov_dirty = 1;
            break;
        case OA_TOAST: notify_post(NF_INFO, "test.overlay", L"OVERLAY TEST", L"Toast sample \x00B7 shown together with the other overlays", 8000u, 0); break; /* W467 TEST */
        case OA_FOCUS1: PostMessageA(h, IMOUSE_MSG_TEST_FOCUS, 1, 0); break;
        case OA_FOCUS0: PostMessageA(h, IMOUSE_MSG_TEST_FOCUS, 0, 0); break;
        case OA_LOG: sb_phud_test_log(); sb_nhud_test_log(); PostMessageA(h, IMOUSE_MSG_TEST_STATE, 0, 0); ov_log_values("test"); ov_log_shader("test"); ov_log_shader2("test"); ov_log_fx("test"); break;
        case OA_PHUDPOS: sb_phud_cycle_pos(); break;
        case OA_NHUD: sb_nhud_toggle(); break;       /* W374 */
        case OA_NHUDPOS: sb_nhud_cycle_pos(); break; /* W374 */
        case OA_BOTS: (void)sb_ovl_request_bots("Test"); break; /* W668 */
        case OA_GGIF: /* W756: Taste der Belegung als PostMessage (wie ein echter Druck), ohne Belegung direkt */
            if (g_gg_vk[0] && g_gg_mod[0] == 0) { ov_post_key(h, (int)g_gg_vk[0]); }
            else { sb_ovl_request_ggif("Test"); }
            break;
        case OA_BOTTRY: /* W736 TEST: derselbe Weg wie eine Aenderung im Panel (Status pruefen, loc_botui_set) */
        {
            lbr_roster r;
            int st = loc_botui_status(), ok = 0;
            loc_botui_get(&r, NULL);
            if (r.n > 0) {
                r.b[0].skill = (uint8_t)((r.b[0].skill + 1u) % LBR_SK_N);
                ok = st == LBU_EDIT && loc_botui_set(&r);
            }
            HLOG_I("OVERLAY test: Bot-Liste aendern %s (Status %s, %d Bots, f=%u)", ok ? "uebernommen" : "abgelehnt",
                   loc_botui_status_key(st), r.n, n);
        }
            break;
        case OA_TKEY: PostMessageA(h, OV_MSG_TEST, (WPARAM)s->vk, 0); break; /* W188 */
        case OA_CHAR: PostMessageW(h, WM_CHAR, (WPARAM)s->vk, 1); break;
        case OA_TXT: { /* W192: Testtext ist UTF-8, WM_CHAR liefert UTF-16 */
            wchar_t text[32], *q;
            if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s->txt, -1, text, 32)) {
                for (q = text; *q; q++) { PostMessageW(h, WM_CHAR, *q == L'_' ? L' ' : *q, 1); }
            }
            break;
        }
        case OA_MROW: case OA_MTAB: case OA_MHOV: { /* W188: Klick auf die Mitte von Zeile/Tab (Backbuffer -> Client) */
            RECT rc;
            int bx, by;
            if (s->act == OA_MROW || s->act == OA_MHOV) {
                bx = g_ov_scr == SC_SET ? g_hit_rows_x0 + (g_hit_x0 + g_hit_w - g_hit_rows_x0) / 4 /* W291: rechts der Seitenleiste */
                                        : g_hit_x0 + g_hit_w / 3;
                if (g_ov_scr == SC_BOTS && s->txt[0]) { /* W715: Zone der Zeile im Bot-Panel */
                    int vm = g_rel_bt_val + (g_hit_w - g_rel_bt_val) / 2;
                    switch (s->txt[0]) {
                    case 'g': bx = g_hit_x0 + (g_rel_bt_z1 + g_rel_bt_z2) / 2; break;
                    case 'x': bx = g_hit_x0 + (g_rel_bt_z2 + g_hit_w) / 2 - 2; break;
                    case 'l': bx = g_hit_x0 + (g_rel_bt_val + vm) / 2; break;
                    case 'r': bx = g_hit_x0 + (vm + g_hit_w) / 2 - 2; break;
                    default: break;
                    }
                }
                by = g_hit_rows_y + s->vk * g_hit_rowh + g_hit_rowh / 2;
            } else {
                int t = ov_clamp(s->vk, 0, OV_NPAGES - 1);
                if (g_ov_scr == SC_SET) { /* W291: t-ter sichtbarer Eintrag der Seitenleiste */
                    bx = (g_hit_tab_x[0] + g_hit_tab_x[1]) / 2;
                    by = g_hit_tab_y0 + t * g_hit_side_h + g_hit_side_h / 2;
                } else {
                    bx = (g_hit_tab_x[t] + g_hit_tab_x[t + 1]) / 2;
                    by = (g_hit_tab_y0 + g_hit_tab_y1) / 2;
                }
            }
            if (GetClientRect(h, &rc) && g_bb_w && g_bb_h) {
                bx = (int)((long long)bx * rc.right / (long long)g_bb_w);
                by = (int)((long long)by * rc.bottom / (long long)g_bb_h);
            }
            PostMessageA(h, WM_MOUSEMOVE, 0, MAKELPARAM(bx, by));
            if (s->act == OA_MHOV) { break; } /* W197: nur zeigen (Zeile wird gewaehlt, kein Klick) */
            PostMessageA(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(bx, by));
            PostMessageA(h, WM_LBUTTONUP, 0, MAKELPARAM(bx, by));
            break;
        }
        case OA_PAD: g_pad_inject |= (unsigned)s->vk; break; /* W188: naechster Pad-Poll */
        case OA_MODS: /* W559: nur der Abgleich der Fenster-Tasten (ov_mods_now), keine Eingabe an das Spiel */
            InterlockedExchange(&g_ov_test_mods, (LONG)s->vk);
            HLOG_I("OVERLAY test: Zusatztasten %s", s->vk >= 0 ? "Umschalt" : "echt");
            break;
        case OA_PEEK: /* W193: Taste "Menue ausblenden" einzeln druecken bzw. loslassen (gehalten) */
            if (ov_peek_vk() > 0) {
                LPARAM sc = (LPARAM)MapVirtualKeyA((UINT)ov_peek_vk(), MAPVK_VK_TO_VSC) << 16;
                if (s->vk) { PostMessageA(h, WM_KEYDOWN, (WPARAM)ov_peek_vk(), 1 | sc); }
                else { PostMessageA(h, WM_KEYUP, (WPARAM)ov_peek_vk(), (LPARAM)(1 | sc | 0xC0000000u)); }
            }
            break;
        case OA_PHOTO: /* W195; W290: Belegung mit Zusatztaste (Shift+F12) ist per PostMessage nicht darstellbar */
            if (g_ov_photo_mod[0] == 0) { ov_post_key(h, g_ov_photo_vk[0] ? (int)g_ov_photo_vk[0] : VK_F12); }
            else { sb_ovl_request_photo("Test"); }
            break;
        case OA_QSHOT: /* W290 */
            if (s->vk < 0) { /* Taste der Belegung als PostMessage (wie ein echter Druck, ohne Zusatztaste) */
                if (g_ov_qs_vk[0] && g_ov_qs_mod[0] == 0) { ov_post_key(h, (int)g_ov_qs_vk[0]); }
                else { sb_ovl_request_qshot("Test"); }
            } else {
                g_cfg.photo_view = s->vk;
                if (s->txt[0]) {
                    char sz[16];
                    const char *dot = strchr(s->txt, '.');
                    strncpy_s(sz, sizeof sz, s->txt, dot ? (size_t)(dot - s->txt) : _TRUNCATE);
                    g_cfg.photo_size = (_stricmp(sz, "4k") == 0) ? -4 : (_stricmp(sz, "8k") == 0) ? -8 : atoi(sz);
                    if (dot) { g_cfg.photo_hud = atoi(dot + 1) ? 1 : 0; } /* QSHOT=<ansicht>.<groesse>.<hud> */
                }
                HLOG_I("OVERLAY test: Schnell-Screenshot mit Ansicht %d, Groesse %d, HUD %d", g_cfg.photo_view, g_cfg.photo_size,
                       g_cfg.photo_hud);
                sb_ovl_request_qshot("Test");
            }
            break;
        case OA_WMSG: { /* W261: Alt-Tab weg/zurueck bzw. Minimieren/Wiederherstellen nachstellen */
            RECT rc = { 0, 0, 0, 0 };
            GetClientRect(h, &rc);
            if (s->vk == 0) { /* Reihenfolge wie Windows beim Wegwechseln */
                PostMessageA(h, WM_ACTIVATE, WA_INACTIVE, 0);
                PostMessageA(h, WM_KILLFOCUS, 0, 0);
                PostMessageA(h, WM_ACTIVATEAPP, FALSE, 0);
            } else if (s->vk == 1) {
                PostMessageA(h, WM_ACTIVATEAPP, TRUE, 0);
                PostMessageA(h, WM_ACTIVATE, WA_ACTIVE, 0);
                PostMessageA(h, WM_SETFOCUS, 0, 0);
            } else if (s->vk == 2) {
                PostMessageA(h, WM_SIZE, SIZE_MINIMIZED, 0);
            } else if (s->vk == 3) {
                PostMessageA(h, WM_SIZE, SIZE_RESTORED, MAKELPARAM(rc.right, rc.bottom));
            } else if (s->vk == 6) { /* W299: Reihenfolge wie Windows bei Klick in das inaktive Fenster */
                PostMessageA(h, WM_MOUSEACTIVATE, (WPARAM)h, MAKELPARAM(HTCLIENT, WM_LBUTTONDOWN));
                PostMessageA(h, WM_ACTIVATEAPP, TRUE, 0);
                PostMessageA(h, WM_ACTIVATE, WA_CLICKACTIVE, 0);
                PostMessageA(h, WM_SETFOCUS, 0, 0);
                PostMessageA(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(rc.right / 2, rc.bottom / 2));
                PostMessageA(h, WM_LBUTTONUP, 0, MAKELPARAM(rc.right / 2, rc.bottom / 2));
            } else if (g_cfg.window_hidden) { /* echtes Minimieren nur am unsichtbaren Testfenster, nie aktivierend */
                ShowWindow(h, s->vk == 4 ? SW_SHOWMINNOACTIVE : SW_SHOWNOACTIVATE);
            } else {
                HLOG_W("OVERLAY test: ICONIC/UNICONIC nur mit window_hidden=1");
            }
            HLOG_I("OVERLAY test: Fenster-Folge %d (Client %ldx%ld, iconic=%d)", s->vk, rc.right, rc.bottom,
                   IsIconic(h) ? 1 : 0);
            break;
        }
        case OA_KDN: case OA_KUP: { /* W195: Taste einzeln druecken bzw. loslassen (gehalten) */
            LPARAM sc = (LPARAM)MapVirtualKeyA((UINT)s->vk, MAPVK_VK_TO_VSC) << 16;
            if (s->act == OA_KDN) { PostMessageA(h, WM_KEYDOWN, (WPARAM)s->vk, 1 | sc); }
            else { PostMessageA(h, WM_KEYUP, (WPARAM)s->vk, (LPARAM)(1 | sc | 0xC0000000u)); }
            break;
        }
        case OA_MDRAG: { /* W195: Linke Taste rechts in der 4:3-Box druecken, um dx_dy (Client-Pixel) ziehen, loslassen */
            RECT rc;
            unsigned abx, aby, abw, abh;
            int x0, y0, dx = 0, dy = 0, q;
            const char *pp = s->txt;
            dx = (int)strtol(pp, (char **)&pp, 10);
            if (*pp == '_') { dy = (int)strtol(pp + 1, NULL, 10); }
            sb_aspect_box(&abx, &aby, &abw, &abh);
            x0 = (int)(abx + abw * 3u / 4u);
            y0 = (int)(aby + abh / 2u);
            if (GetClientRect(h, &rc) && g_bb_w && g_bb_h) {
                x0 = (int)((long long)x0 * rc.right / (long long)g_bb_w);
                y0 = (int)((long long)y0 * rc.bottom / (long long)g_bb_h);
            }
            PostMessageA(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x0, y0));
            for (q = 1; q <= 4; q++) {
                PostMessageA(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x0 + dx * q / 4, y0 + dy * q / 4));
            }
            PostMessageA(h, WM_LBUTTONUP, 0, MAKELPARAM(x0 + dx, y0 + dy));
            break;
        }
        case OA_CHECK: ov_struct_check(); break; /* W291 */
        case OA_STATE: /* W188: Beleg-Zeile Spielzustand */
        {
            unsigned tmr = 0;
            __try { tmr = *(volatile unsigned *)(uintptr_t)SBA(0x3563F0u); }
            __except (EXCEPTION_EXECUTE_HANDLER) { tmr = 0; }
            sb_pause_movie_log("test");
            HLOG_I("MENU test: Zustand f=%u feld=%u tmr=%u pausiert=%d bildschirm=%d offen=%d", g_present_no,
                   sb_timing_field(), tmr, (int)g_sb_paused, g_ov_scr, (int)g_ov_open);
        }
            break;
        default: ov_post_key(h, s->vk); break;
        }
        HLOG_I("OVERLAY test: Schritt %d/%d f=%u %s vk=0x%02X", g_ov_step, g_ov_nsteps, n,
               s->act == OA_SHOT ? "SHOT" : s->act == OA_LOG ? "LOG" : s->act == OA_KEY ? "Taste" :
               s->act >= OA_TKEY ? "Aktion" : "Fokus",
               s->vk);
    }
}

int sb_ovl_shot_due(char *name, unsigned cap)
{
    if (!g_ov_shot_due) { return 0; }
    g_ov_shot_due = 0;
    g_ov_shot_n++;
    _snprintf_s(name, cap, _TRUNCATE, "ovl_%02u_f%06u", g_ov_shot_n, g_present_no);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Present (Render-Thread)                                             */
/* ------------------------------------------------------------------ */
static void ov_init_state(void)
{
    const char *u;
    g_ov_init = 1;
    g_ov_fps = g_cfg.interp_fps > 0 ? g_cfg.interp_fps : 0;
    g_ov_auto = g_cfg.interp_auto ? 1 : 0; /* W223 */
    g_ov_winmode = ov_clamp(g_cfg.window_mode, 0, 2);
    g_ov_label0 = g_cfg.hud_label_avoid ? 1 : 0; /* W153 */
    g_ov_ss0 = g_cfg.aa_ss; /* W592 */
    g_ov_mq0 = g_cfg.monitor_quality; /* W596 */
    ov_snd_init(); /* W633: Ton/Kopfhoerer beim Start */
    g_ov_avail = sb_rem_live_avail();
    if (g_cfg.overlay_save_path[0]) {
        strcpy_s(g_ov_save_path, sizeof g_ov_save_path, g_cfg.overlay_save_path);
    } else if ((u = hcfg_user_cfg_path()) != NULL && u[0]) {
        strcpy_s(g_ov_save_path, sizeof g_ov_save_path, u);
    }
    HLOG_I("OVERLAY: bereit (ESC oeffnet/schliesst; speichern nach %s; HD-Paket x2=%d x4=%d)",
           g_ov_save_path[0] ? g_ov_save_path : "(kein Pfad)", (g_ov_avail & 1) != 0, (g_ov_avail & 2) != 0);
    HLOG_I("OVERLAY: ESC-Menue %s (esc_advanced=%d, automatisch speichern %s)", ov_simple() ? "schlank" : "mit allen Feinreglern",
           g_cfg.esc_advanced, ov_simple() ? (ov_autosave_path_ok() ? "an" : "aus (Testlauf ohne Spieler-cfg)") : "aus"); /* W633 */
    ov_log_values("start");
    ov_log_shader("start");
    ov_log_shader2("start");
    ov_log_fx("start");
}

/* W188: Gamepad im Menue (Render-Thread). Steuerkreuz/linker Stick = Pfeile
 * (Wiederholung), A = Enter, B = zurueck, START = weiter, LB/RB = Seite,
 * X = Vergleich (B-Taste), Pad-Tasten der Aktion "pause" = Pause-Taste. */
static unsigned short g_pad_prev = 0xFFFF;
static void ov_pad_tick(void)
{
    static ULONGLONG next_poll, rep_t;
    static int rep_vk, seen;
    static unsigned seq;
    static const struct { unsigned short bit; int vk; } map[] = {
        { IMAP_PAD_DU, VK_UP }, { IMAP_PAD_DD, VK_DOWN }, { IMAP_PAD_DL, VK_LEFT }, { IMAP_PAD_DR, VK_RIGHT },
        { IMAP_PAD_A, VK_RETURN }, { IMAP_PAD_B, VK_ESCAPE }, { IMAP_PAD_START, OK_PSTART },
        { IMAP_PAD_LB, OK_BTAB }, { IMAP_PAD_RB, VK_TAB }, { IMAP_PAD_X, 'B' }, { IMAP_PAD_Y, OK_PSHOT } };
    ULONGLONG now = GetTickCount64();
    unsigned short cur, edge;
    size_t k;
    if (g_pad_inject) { /* TEST(W188): eingespeiste Tasten statt XInput */
        cur = (unsigned short)g_pad_inject;
        g_pad_inject = 0;
        if (g_pad_prev == 0xFFFF) { g_pad_prev = 0; }
        HLOG_I("MENU test: Pad-Tasten 0x%04X", cur);
    } else {
        imap_pad_state_t ps;
        if (now < next_poll) {
            cur = g_pad_prev == 0xFFFF ? 0 : g_pad_prev;
            goto repeat;
        }
        next_poll = now + (seen ? 16u : 500u);
        seen = imap_pad_poll(0x80000000u | ++seq, &ps);
        cur = 0;
        g_ph_pad_lx = g_ph_pad_ly = g_ph_pad_rx = g_ph_pad_ry = g_ph_pad_tr = 0;
        if (seen) {
            int camsticks = 0;
            cur = ps.buttons;
            if (g_ov_scr == SC_PHOTO) { /* W195: freie Kamera - Sticks/Trigger steuern die Kamera, Steuerkreuz das Panel */
                sb_photo_ui_t pu;
                sb_photo_get(&pu);
                camsticks = pu.freecam;
                if (camsticks) {
                    g_ph_pad_lx = ps.lx; g_ph_pad_ly = ps.ly; g_ph_pad_rx = ps.rx; g_ph_pad_ry = ps.ry;
                    g_ph_pad_tr = (int)ps.rt - (int)ps.lt;
                }
            }
            if (!camsticks) {
                if (ps.ly > 16000) { cur |= IMAP_PAD_DU; }
                if (ps.ly < -16000) { cur |= IMAP_PAD_DD; }
                if (ps.lx < -16000) { cur |= IMAP_PAD_DL; }
                if (ps.lx > 16000) { cur |= IMAP_PAD_DR; }
            }
        }
    }
    edge = g_pad_prev == 0xFFFF ? 0 : (unsigned short)(cur & ~g_pad_prev);
    g_pad_prev = cur;
    if (edge & (unsigned short)g_ov_pause_pad) { ov_input(OK_PAUSE); edge &= (unsigned short)~g_ov_pause_pad; }
    if (edge & (unsigned short)g_ov_photo_pad) { ov_input(OK_PHOTO); edge &= (unsigned short)~g_ov_photo_pad; } /* W195 */
    if (edge & (unsigned short)g_ov_qs_pad) { ov_input(OK_PSHOT); edge &= (unsigned short)~g_ov_qs_pad; } /* W290: im Fotomodus = Foto */
    for (k = 0; k < sizeof map / sizeof map[0]; k++) {
        if (edge & map[k].bit) {
            ov_input(map[k].vk);
            if (map[k].bit & (IMAP_PAD_DU | IMAP_PAD_DD | IMAP_PAD_DL | IMAP_PAD_DR)) {
                rep_vk = map[k].vk;
                rep_t = now + 400u;
            }
        }
    }
repeat:
    if (rep_vk && (cur & (IMAP_PAD_DU | IMAP_PAD_DD | IMAP_PAD_DL | IMAP_PAD_DR))) {
        if (now >= rep_t) {
            ov_input(rep_vk);
            rep_t = now + 110u;
        }
    } else {
        rep_vk = 0;
    }
}

/* W290 QUICK-SHOT: Ablauf eines Schnell-Screenshots (Render-Thread, je Bild auch in der Pause).
 * Anforderung -> (ohne Cockpit: Vollbild-Ansicht anfordern, bis das Spiel sie gezeichnet hat) -> kurze Pause
 * ohne Menue (Aufnahme im ersten Pausenbild, sb_photo_quick_run) -> weiter, Einblendung "Screenshot saved". */
static void ov_qs_toast(const sb_photo_qres_t *r)
{
    wchar_t t1[160], t2[200], nb[200];
    t2[0] = 0;
    if (r->ok) {
        const char *sn = r->name;
        if (strncmp(sn, "Steelbound_", 11) == 0 && strlen(sn) > 22) { sn += 22; }
        sb_lang_w("ovl.qs_saved", t1, 160);
        MultiByteToWideChar(CP_UTF8, 0, sn, -1, nb, 200);
        _snwprintf_s(t2, 200, _TRUNCATE, L"%s  \x00B7  %u\x00D7%u", nb, r->w, r->h);
        if (r->notes) {
            wchar_t nt[120];
            sb_lang_w((r->notes & SB_QS_NOTE_NET) ? "ovl.qs_n_net" : (r->notes & SB_QS_NOTE_NOFLAT) ? "ovl.qs_n_noflat" : (r->notes & SB_QS_NOTE_NOREC) ? "ovl.qs_n_norec"
                      : (r->notes & SB_QS_NOTE_NOFX) ? "ovl.qs_n_nofx" /* W559 */ : "ovl.qs_n_smaller", nt, 120);
            wcsncat_s(t2, 200, L"  \x00B7  ", _TRUNCATE);
            wcsncat_s(t2, 200, nt, _TRUNCATE);
        }
    } else {
        sb_lang_w("ovl.qs_fail", t1, 160);
    }
    notify_post(r->ok ? NF_INFO : NF_WARN, "shot", t1, t2, r->notes ? 3500u : 2200u, r->ok ? NF_F_GOOD : 0u); /* W787 */
}

/* W756 GRAIN-GIF: Korn-GIF anfordern (Fenster-Taste, Pad-Flanke, Test). Auch bei offenem Menue/Pause; nicht waehrend
 * Fotomodus bzw. Schnell-Screenshot (dieselbe Bedarfs-Aufzeichnung). */
void sb_ovl_request_ggif(const char *why)
{
    if (!g_cfg.overlay) { return; }
    if (g_qs_state != QS_IDLE || g_qs_req || sb_photo_active()) {
        HLOG_I("GRAINGIF: Druck ignoriert (Fotomodus/Schnell-Screenshot aktiv, f=%u)", g_present_no);
        return;
    }
    sb_ggif_request(why);
}

/* W756: Ergebnis einblenden ("Grain GIF saved" + Dateiname ohne Praefix, Groesse) bzw. Hinweis; bei offenem Menue
 * (Pause) in der Statuszeile. */
static void ov_gg_tick(void)
{
    sb_ggif_res_t r;
    wchar_t t1[160], t2[200], nb[200];
    if (!sb_ggif_result(&r)) { return; }
    t2[0] = 0;
    if (r.ok) {
        const char *sn = r.name;
        if (strncmp(sn, "Steelbound_", 11) == 0 && strlen(sn) > 22) { sn += 22; }
        wchar_t red[80];
        sb_lang_w("ovl.gg_saved", t1, 160);
        MultiByteToWideChar(CP_UTF8, 0, sn, -1, nb, 200);
        red[0] = 0;
        if (r.reduced) { /* W871: wegen der Speichergrenze kleiner als die Stufe */
            wchar_t rr[64];
            sb_lang_w("ovl.gg_reduced", rr, 64);
            _snwprintf_s(red, 80, _TRUNCATE, L"  \x00B7  %s", rr);
        }
        if (r.kb >= 10240u) { /* W871: grosse GIFs in MB */
            _snwprintf_s(t2, 200, _TRUNCATE, L"%s  \x00B7  %u\x00D7%u  \x00B7  %u s  \x00B7  %.1f MB%s", nb, r.w, r.h,
                         r.frames / SB_GG_FRAMES, (double)r.kb / 1024.0, red);
        } else {
            _snwprintf_s(t2, 200, _TRUNCATE, L"%s  \x00B7  %u\x00D7%u  \x00B7  %u s  \x00B7  %u KB%s", nb, r.w, r.h,
                         r.frames / SB_GG_FRAMES, r.kb, red);
        }
    } else {
        sb_lang_w(r.err == SB_GG_E_NOGRAIN ? "ovl.gg_nograin" : r.err == SB_GG_E_NOREC ? "ovl.gg_norec"
                  : r.err == SB_GG_E_VR ? "ovl.gg_vr" : r.err == SB_GG_E_MEM ? "ovl.gg_mem"
                  : r.err == SB_GG_E_LOST ? "ovl.gg_lost" : "ovl.gg_fail", t1, 160);
    }
    if (g_ov_open) { ov_status(t1); }
    else { notify_post(r.ok ? NF_INFO : NF_WARN, "ggif", t1, t2, r.ok ? 2600u : 3500u, r.ok ? NF_F_GOOD : 0u); } /* W787 */
}

/* ISSUE-PHOTO: vor der Pause ggf. einen Tick aufzeichnen (interp_fps=0), sonst gleich pausieren */
static void ov_qs_to_pause(void)
{
    if (sb_photo_quick_rec_begin()) { g_qs_state = QS_REC; return; }
    g_qs_state = QS_PAUSE;
    sb_photo_quick_arm();
}

static void ov_qs_tick(unsigned n)
{
    if (g_qs_req && g_qs_state == QS_IDLE) {
        InterlockedExchange(&g_qs_req, 0);
        if (g_ov_open || sb_clip_active()) {
            HLOG_I("QUICKSHOT: Menue/Clip offen - ignoriert (f=%u)", n);
        } else if (g_cfg.vr_enable) {
            wchar_t t1[160];
            sb_lang_w("ovl.qs_vr", t1, 160);
            notify_post(NF_INFO, "shot", t1, NULL, 2500u, 0); /* W787 */
            HLOG_I("QUICKSHOT: im VR-Betrieb ohne Wirkung");
        } else if (sb_pn_policy(SB_PN_QSHOT, g_pn_net, g_cfg.menu_pause) == SB_PN_ASYNC) { /* W357: Netzspiel */
            ov_qs_net(n);
        } else {
            g_qs_notes = 0;
            g_qs_t0 = n;
            g_qs_ms0 = GetTickCount64();
            if ((g_cfg.photo_view == SB_PV_FLAT || (g_cfg.photo_view == SB_PV_CINE && !g_sba_loc)) && !sb_flat_now()) { /* W428: Cinematic nutzt die Vollbild-Ansicht */
                sb_flat_request(1);
                g_qs_state = QS_FLAT;
            } else {
                ov_qs_to_pause();
            }
        }
    }
    if (g_qs_state == QS_FLAT) {
        int st = sb_flat_state();
        if (st == 1) {
            HLOG_I("QUICKSHOT: Vollbild-Ansicht bereit nach %u ms", (unsigned)(GetTickCount64() - g_qs_ms0));
            ov_qs_to_pause();
        } else if (st < 0 || GetTickCount64() - g_qs_ms0 > 3000u) {
            sb_flat_request(0);
            g_qs_notes |= SB_QS_NOTE_NOFLAT;
            ov_qs_to_pause();
        }
    }
    if (g_qs_state == QS_REC && sb_photo_quick_rec_wait()) { /* ISSUE-PHOTO: Pause am Ende des aufgezeichneten Ticks */
        g_qs_state = QS_PAUSE;
        sb_photo_quick_arm();
    }
    if (g_qs_state == QS_PAUSE) {
        sb_photo_qres_t r;
        if (sb_photo_quick_result(&r)) {
            sb_flat_request(0);
            sb_photo_quick_rec_free(); /* ISSUE-PHOTO */
            g_qs_state = QS_IDLE;
            r.notes |= g_qs_notes;
            if (r.ok) {
                HLOG_I("QUICKSHOT: fertig (%ux%u, Hinweise 0x%X, %.0f ms Aufnahme, %u ms gesamt)", r.w, r.h, (unsigned)r.notes, r.ms,
                       (unsigned)(GetTickCount64() - g_qs_ms0));
            } else {
                HLOG_W("QUICKSHOT: fehlgeschlagen (Hinweise 0x%X)", (unsigned)r.notes);
            }
            ov_qs_toast(&r);
        }
    }
}

/* W357 LOC-PAUSE-NET (sb_pausenet.h): Netzspiel-Zustand, Hinweise, Bild ohne Pause abholen. Je Bild (Spiel-Thread). */
static void ov_pn_tick(unsigned n)
{
    LONG net, k;
    int live = 0, match = 0, r;
    unsigned w = 0, h = 0;
    double ms = 0.0;
    if (g_cfg.pause_net == 1 && g_cfg.loc_boot) {
        live = loc_net_peer_live();
        match = loc_net_match_live(); /* W711: LoC-Mission haelt nie an (auch allein bzw. allein mit Bots) */
    }
    net = sb_pn_net(g_cfg.pause_net, g_cfg.loc_boot, live, match);
    if (net != g_pn_net) {
        InterlockedExchange(&g_pn_net, net);
        HLOG_I("PAUSENET: Netzspiel %s (pause_net=%d, Mitspieler %d, Mission %d, f=%u) -> Overlays %s", net ? "an" : "aus",
               g_cfg.pause_net, live, match, n, net ? "ohne Pause, Pause-Taste/Fotomodus gesperrt" : "wie bisher");
    }
    k = InterlockedExchange(&g_pn_hint, 0);
    if (k) {
        const char *key = k == 2 ? "ovl.pn_photo" : "ovl.pn_pause";
        HLOG_I("PAUSENET: %s im Netzspiel gesperrt (f=%u)", k == 2 ? "Fotomodus" : "Pause", n);
        if (g_ov_open) {
            ov_status_key(key);
        } else {
            wchar_t t1[160], t2[200];
            sb_lang_w(key, t1, 160);
            sb_lang_w("ovl.pn_sub", t2, 200);
            notify_post(NF_INFO, "pausenet", t1, t2, 2500u, 0); /* W787 */
        }
    }
    if (!g_pn_snap_owner) { return; }
    r = sb_render_snap_poll(&w, &h, &ms);
    if (!r) { return; }
    if (g_pn_snap_owner == 1) {
        g_fb_pkg.shot_ok = r > 0;
        g_fb_pkg.shot_w = w;
        g_fb_pkg.shot_h = h;
        HLOG_I("FEEDBACK: Netzspiel-Bild %s (%ux%u, Spiel-Thread %.1f ms, f=%u)", r > 0 ? "fertig" : "FEHLER", w, h, ms, n);
    } else {
        sb_photo_qres_t q;
        memset(&q, 0, sizeof q);
        q.ok = r > 0;
        q.notes = SB_QS_NOTE_NET;
        q.w = w;
        q.h = h;
        q.ms = ms;
        strcpy_s(q.name, sizeof q.name, g_pn_qs_name);
        HLOG_I("QUICKSHOT: Netzspiel %s (%ux%u, ohne Pause, Spiel-Thread %.1f ms, f=%u)", r > 0 ? "fertig" : "FEHLER", w, h, ms, n);
        ov_qs_toast(&q);
    }
    g_pn_snap_owner = 0;
}

/* W357: Schnell-Screenshot im Netzspiel - Fenstergroesse, ohne Pause, Datei asynchron (Fotoordner). */
static void ov_qs_net(unsigned n)
{
    char dir[700], path[900];
    WCHAR wdir[700], wpath[900];
    SYSTEMTIME lt;
    int k;
    if (g_pn_snap_owner || !sb_photo_dir(dir, sizeof dir) || !MultiByteToWideChar(CP_UTF8, 0, dir, -1, wdir, 700)) {
        HLOG_W("QUICKSHOT: Netzspiel - nicht moeglich (%s, f=%u)", g_pn_snap_owner ? "Aufnahme belegt" : "kein Fotoordner", n);
        return;
    }
    CreateDirectoryW(wdir, NULL);
    GetLocalTime(&lt);
    for (k = 1; k < 100; k++) {
        char sfx[8];
        sfx[0] = 0;
        if (k > 1) { _snprintf_s(sfx, sizeof sfx, _TRUNCATE, "_%d", k); }
        _snprintf_s(g_pn_qs_name, sizeof g_pn_qs_name, _TRUNCATE, "Steelbound_%04u-%02u-%02u_%02u-%02u-%02u_LoC%s.jpg", lt.wYear,
                    lt.wMonth, lt.wDay, lt.wHour, lt.wMinute, lt.wSecond, sfx);
        _snprintf_s(path, sizeof path, _TRUNCATE, "%s\\%s", dir, g_pn_qs_name);
        MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 900);
        if (GetFileAttributesW(wpath) == INVALID_FILE_ATTRIBUTES) { break; }
    }
    if (sb_render_snap_async(path, 1, g_cfg.photo_fx)) { /* W559: Schnell-Screenshot wie gezeigt */
        g_pn_snap_owner = 2;
        HLOG_I("QUICKSHOT: Netzspiel - ohne Pause (Fenstergroesse, f=%u)", n);
    } else {
        HLOG_W("QUICKSHOT: Netzspiel - Aufnahme belegt (f=%u)", n);
    }
}

/* Ein Overlay-Schritt (Render-Thread): Test-Hook, Oeffnen/Schliessen, Tasten, Pad, Maus, Pause-Wunsch. */
static void ov_frame(unsigned n)
{
    int open;
    ov_test_tick(n);
    ov_pn_tick(n); /* W357 LOC-PAUSE-NET */
    {
        LONG request = InterlockedExchange(&g_fb_hot_request, 0);
        if (request) {
            g_fb_hot = 1;
            g_fb_capture = g_fb_clip_prompt = 0;
            g_fb_kind = g_fb_len = g_fb_high = g_fb_have = 0;
            g_fb_text[0] = 0;
            if (sb_feedback_begin(&g_fb_pkg, 0)) {
                g_fb_have = 1;
                g_fb_capture = request == 1;
                g_fb_clip_prompt = request == 2;
                if (request == 2) {
                    int started;
                    sb_ctx_enter();
                    started = sb_clip_start(g_fb_pkg.dir);
                    sb_ctx_leave();
                    if (!started) {
                        g_fb_clip_prompt = 0;
                        g_fb_pkg.clip = -1;
                        InterlockedExchange(&g_ov_req, SC_FBKIND);
                        InterlockedExchange(&g_ov_open, 1);
                        ov_status_key(sb_clip_lowmem() ? "ovl.clip_lowmem" : "ovl.clip_fail"); /* W817 */
                    }
                }
                HLOG_I("FEEDBACK hotkey: %s", request == 1 ? "screenshot" : "clip");
            } else {
                g_fb_hot = 0;
                InterlockedExchange(&g_ov_req, SC_FBKIND);
                InterlockedExchange(&g_ov_open, 1);
                ov_status_key("ovl.st_fb_fail");
            }
        }
    }
    ov_qs_tick(n); /* W290 QUICK-SHOT */
    ov_gg_tick(); /* W756 GRAIN-GIF */
    if (sb_clip_active()) {
        int result;
        sb_ctx_enter();
        result = sb_clip_poll(&g_fb_pkg.clip_bytes, &g_fb_pkg.clip_w, &g_fb_pkg.clip_h);
        sb_ctx_leave();
        if (result) {
            g_fb_pkg.clip = result;
            sb_feedback_finish(&g_fb_pkg, g_fb_text);
            InterlockedExchange(&g_ov_req, g_fb_clip_prompt ? SC_FBKIND : SC_FBREVIEW);
            InterlockedExchange(&g_ov_open, 1);
            g_ov_was_open = 0;
            g_fb_clip_prompt = 0;
            HLOG_I("CLIP: return feedback result=%d", result);
        } else if (g_ov_open) { ov_close("Clip laeuft"); }
    }
    if (g_ov_notice_req && !g_ov_open && !sb_clip_active()) { /* W254: Hinweis (Replay-Start) */
        HWND h = sb_render_hwnd();
        InterlockedExchange(&g_ov_notice_req, 0);
        g_ov_notice_on = 1;
        HLOG_I("NOTICE: Hinweis offen (f=%u)", g_present_no);
        InterlockedExchange(&g_ov_welcome_on, 1);
        g_ov_why_req = "notice (automatic)"; /* W423 */
        InterlockedExchange(&g_ov_req, SC_WELCOME);
        InterlockedExchange(&g_ov_open, 1);
        if (h) { PostMessageA(h, OV_MSG_OPENED, 0, 0); }
    }
    if (g_cfg.alpha_welcome && !g_ov_welcome_done) { /* W222: Alpha-Hinweis einmal je Programmstart, sobald Bilder laufen */
        if (!g_ov_welcome_f0) { g_ov_welcome_f0 = n ? n : 1; }
        if (g_ov_open || sb_clip_active()) {
            g_ov_welcome_done = 1; /* Spieler war schneller (ESC/Taste) - nicht mehr nachreichen */
            HLOG_I("WELCOME: uebersprungen (Overlay schon offen, f=%u)", g_present_no);
        } else if ((g_fb_bind_known & 3) == 3 || n - g_ov_welcome_f0 >= 120u) {
            HWND h = sb_render_hwnd();
            g_ov_welcome_done = 1;
            HLOG_I("WELCOME: Alpha-Hinweis offen (f=%u, Belegung %s)", g_present_no,
                   (g_fb_bind_known & 3) == 3 ? "aus Profil" : "Standard");
            InterlockedExchange(&g_ov_welcome_on, 1);
            g_ov_why_req = "alpha notice (automatic, once per start)"; /* W423 */
            InterlockedExchange(&g_ov_req, SC_WELCOME);
            InterlockedExchange(&g_ov_open, 1);
            if (h) { PostMessageA(h, OV_MSG_OPENED, 0, 0); } /* Maus frei, gehaltene Spiel-Tasten los (UI-Thread) */
        }
    }
    open = g_ov_open != 0;
    if (open != g_ov_was_open) {
        g_ov_was_open = open;
        g_ov_dirty = 1;
        if (open) {
            LONG rq = InterlockedExchange(&g_ov_req, -1);
            if (g_pn_net && (rq == SC_PAUSED || rq == SC_PHOTO)) { /* W357: im Netzspiel gesperrt */
                ov_pn_hint(rq == SC_PHOTO ? 2 : 1);
                ov_close("Netzspiel");
            } else {
                if (rq == SC_BOTS) { /* W710/W715: A auf einer Bot-Zeile der Lobby - diesen Bot aufgeklappt (Liste kann sich geaendert haben) */
                    lbr_roster br;
                    LONG e = InterlockedExchange(&g_bt_req_edit, -1);
                    loc_botui_get(&br, NULL);
                    g_bt_exp = (e >= 0 && e < br.n && loc_botui_status() == LBU_EDIT) ? (int)e : -1;
                }
                ov_screen(rq >= 0 ? (int)rq : (g_cfg.game_menu ? SC_MENU : SC_SET), 0);
            }
            g_pad_prev = 0xFFFF; /* gehaltene Pad-Tasten loesen nichts aus */
            g_ov_mgen_seen = g_ov_mgen;
            InterlockedExchange(&g_ov_blocked_q, 0);
            HLOG_I("OVERLAY: offen (f=%u) -> echte Eingaben gehen ans Overlay", g_present_no);
            { /* W423: Grund der Oeffnung (Geraet/Tastenart, keine Eingabefolgen) */
                extern int krnl_loc_copy_done(void);
                const char *w = g_ov_why_req;
                g_ov_why_req = NULL;
                g_ov_why = w ? w : (rq == SC_PHOTO ? "photo key" : "other");
                HLOG_I("OVERLAY: Grund: %s (Bildschirm %ld, menu_pause=%d%s)", g_ov_why, (long)rq, g_cfg.menu_pause,
                       g_sba_loc ? (krnl_loc_copy_done() ? ", LoC-Start fertig" : ", LoC-Start laeuft noch") : "");
            }
        } else {
            HWND h = sb_render_hwnd();
            HLOG_I("OVERLAY: zu (f=%u; verschluckt: tasten=%ld maustasten=%ld, gesperrte Abfragen=%ld)", g_present_no,
                   (long)g_ov_swallow_k, (long)g_ov_swallow_m, (long)g_ov_blocked_q);
            if (g_ov_scr == SC_SET) { ov_autosave("Menue zu"); } /* W633 */
            ov_log_values("zu");
            ov_log_shader("zu");
            ov_log_shader2("zu");
            ov_log_fx("zu");
            g_fb_pending = g_fb_capture = 0;
            InterlockedExchange(&g_ov_textmode, 0);
            if (h) { PostMessageA(h, OV_MSG_CLOSED, 0, 0); } /* W188: Maus wieder fangen (UI-Thread) */
        }
    }
    while (g_ov_qt != g_ov_qh) {
        int vk = (int)g_ov_q[g_ov_qt & 63];
        InterlockedIncrement(&g_ov_qt);
        if (g_ov_open) { ov_input(vk); } /* W680: gemeinsamer Eingang (Ton + Taste) */
    }
    if (g_ov_open && ovs_au_pulse_due()) { g_ov_dirty = 1; } /* W612: Auswahlrahmen der LoC-Menues blinkt */
    { /* W612: LoC-Menues bauen sich zeilenweise auf (je Zeile Ton SNK_004), bei jedem neuen Menue-Bildschirm */
        static int au_scr = -1;
        int scr = g_ov_open ? g_ov_scr : -1;
        if (scr != au_scr) {
            au_scr = scr;
            if (scr >= 0 && scr != SC_SET && scr != SC_PHOTO && OVS_TH->authentic) { ovs_au_menu_open(ov_scr_rows()); }
        }
        if (g_ov_open && ovs_au_reveal_tick()) { g_ov_dirty = 1; }
    }
    if (g_ov_open) {
        LONG mg = g_ov_mgen;
        ov_pad_tick();
        if (mg != g_ov_mgen_seen) { /* W188: Zeiger waehlt die Zeile darunter */
            g_ov_mgen_seen = mg;
            ov_mouse((int)g_ov_mx, (int)g_ov_my, 0);
        }
        if (g_fb_capture && (g_sb_paused || g_pn_net)) { /* W357: Netzspiel ohne Pause */
            g_fb_capture = 0;
            ov_fb_shot();
            g_ov_dirty = 1;
            sb_feedback_finish(&g_fb_pkg, g_fb_text);
            HLOG_I("FEEDBACK hotkey: screenshot ready=%d paused=%d size=%ux%u",
                   g_fb_pkg.shot_ok, g_sb_paused, g_fb_pkg.shot_w, g_fb_pkg.shot_h);
        }
        if (g_fb_pending && (g_sb_paused || g_pn_net)) { ov_fb_create(); }
        if (g_ov_scr == SC_PHOTO) { ov_ph_tick(); } /* W195 */
    }
    if (g_ov_status_until && GetTickCount64() > g_ov_status_until) {
        g_ov_status_until = 0;
        g_ov_status[0] = 0;
        g_ov_dirty = 1;
    }
    { /* W188: Pause-Wunsch (Spiel steht am Ende des naechsten Presents) */
        int want = 0;
        const char *why = "Menue zu";
        if (g_ov_open && g_pn_net && (g_ov_scr == SC_PAUSED || g_ov_scr == SC_PHOTO)) { /* W357: Netz kam dazu */
            ov_pn_hint(g_ov_scr == SC_PHOTO ? 2 : 1);
            if (g_ov_scr == SC_PHOTO) { ov_ph_back("Netzspiel"); }
            else { ov_close("Netzspiel"); }
        }
        if (g_ov_open) {
            if (g_ov_scr == SC_PAUSED) { want = 1; why = "Pause-Taste"; }
            else if (OV_IS_FB(g_ov_scr)) {
                want = sb_pn_policy(SB_PN_FEEDBACK, g_pn_net, g_cfg.menu_pause) == SB_PN_PAUSE; /* W357 */
                why = want ? "Feedback" : "Netzspiel: Feedback ohne Pause";
            }
            else if (g_ov_scr == SC_PHOTO) { want = !sb_photo_stepping(); why = want ? "Fotomodus" : "Fotomodus: Ansicht"; } /* W195, W290 */
            else if (g_ov_scr == SC_BOTS) { /* W668: Lobby laeuft weiter (Mitspieler, Regelkanal) */
                why = "Bot-Overlay ohne Pause";
                if ((n % 15u) == 0u) { g_ov_dirty = 1; } /* Liste des Hosts / Missionsstart nachfuehren */
            }
            else if (g_ov_scr == SC_WELCOME) { /* W222 */
                want = sb_pn_policy(SB_PN_WELCOME, g_pn_net, g_cfg.menu_pause) == SB_PN_PAUSE; /* W357 */
                why = want ? "Alpha-Hinweis" : "Netzspiel: Alpha-Hinweis ohne Pause";
            }
            else if (g_cfg.menu_pause) {
                want = sb_pn_policy(SB_PN_ESC, g_pn_net, g_cfg.menu_pause) == SB_PN_PAUSE; /* W357 */
                why = want ? "ESC-Menue" : "Netzspiel: ESC-Menue ohne Pause";
            }
            else { why = "menu_pause=0"; }
            if (want && g_sba_loc && !OV_IS_FB(g_ov_scr) && g_ov_scr != SC_PHOTO) {
                /* W423 LOC-XSB-LOOP: im LoC-Start (Kopie media\sndeff -> Z:, Logos) haelt das Menue das Spiel nicht an */
                extern int krnl_loc_copy_done(void);
                if (!krnl_loc_copy_done()) {
                    want = 0;
                    why = "LoC-Start laeuft (Kopie nach Z:), ohne Pause";
                }
            }
        }
        if (!want && g_qs_state == QS_PAUSE) { want = 1; why = "Schnell-Screenshot"; } /* W290 */
        if (!want && g_sb_paused && rq_ps_prewarm_busy()) { /* W631 ESC-PRESET-FREEZE: Pause halten, bis die Programme */
            want = 1;                                         /* der neuen Schatten-Variante im Cache liegen (statt */
            why = "Grafik-Preset: Shader werden vorbereitet"; /* stehendem Bild bei laufendem Ton), hoechstens 15 s */
            ov_pw_hint();
        }
        sb_pause_request(want, why);
    }
}

void sb_ovl_present_begin(unsigned n)
{
    ovs_theme_sync(); /* W564 OVERLAY-SKIN: Skin je Present (auch ohne ESC-Overlay: Toasts, Panels) */
    if (!g_cfg.overlay) { return; }
    if (!g_ov_init) { ov_init_state(); }
    if (g_cfg.input_hold_test[0] && g_cfg.input_test_hook) { /* TEST(W423): Taste ab Bild 0 gehalten (Wiederholmeldungen) */
        int vk = _stricmp(g_cfg.input_hold_test, "esc") == 0 ? VK_ESCAPE :
                 _stricmp(g_cfg.input_hold_test, "pause") == 0 ? VK_PAUSE : 0;
        HWND h = sb_render_hwnd();
        static int said;
        if (vk && h) {
            /* Bit 30 = Taste war schon unten: so meldet Windows eine vor dem Fensterstart gehaltene Taste */
            PostMessageA(h, WM_KEYDOWN, (WPARAM)vk, (LPARAM)(0x40000001u | (MapVirtualKeyA((UINT)vk, 0) << 16)));
            if (!said) { said = 1; HLOG_I("TEST: Taste 0x%02X gehalten ab f=%u (synthetisch, input_hold_test)", vk, n); }
        }
    }
    sb_ov_tick(n); /* W278 ORIG-FLAG: Umschalten (Taste), Start-Hinweis; vor dem Menue-Takt */
    if (g_cfg.sbc_usb) { /* W305 JOY-HOTPLUG: Original-Controller getrennt/verbunden */
        int sev = sbc_wire_take_event();
        if (sev) {
            wchar_t t1[160], t2[200];
            sb_lang_w(sev == 1 ? "ovl.sbc_lost" : "ovl.sbc_back", t1, 160);
            sb_lang_w(sev == 1 ? "ovl.sbc_lost2" : "ovl.sbc_back2", t2, 200);
            notify_post(sev == 1 ? NF_WARN : NF_INFO, "sbc", t1, t2, sev == 1 ? 6000u : 3000u, sev == 1 ? 0u : NF_F_GOOD); /* W787 */
        }
    }
    ov_frame(n + g_ov_vframes); /* W188: Test-Takt zaehlt die Pausenbilder mit */
}

/* W188: ein Pausenbild (Spiel-Thread in sb_pause_point) */
void sb_ovl_pause_tick(void)
{
    if (!g_cfg.overlay) {
        sb_pause_request(0, "kein Overlay");
        return;
    }
    if (!g_ov_init) { ov_init_state(); }
    g_ov_vframes++;
    sb_ctx_enter(); /* VR-/Render-Pfade zeichnen das Overlay unter ctx_lock */
    ov_frame(g_present_no + g_ov_vframes);
    sb_ctx_leave();
}

/* W223 FPS-RATES: Monitor (auto) folgt dem Monitor des Fensters (Fenster/
 * randlos; Aufruf aus sb_winmode_tick bei Monitor- bzw. Moduswechsel).
 * Wechsel ueber denselben Weg wie die ESC-Auswahl (Present-Ende, Context-
 * Sperre). 0 = Overlay noch nicht bereit (spaeter erneut versuchen). */
int sb_ovl_fps_monitor(int hz)
{
    int v;
    if (!g_ov_init) { return 0; }
    InterlockedExchange(&g_ov_mon_hz, hz); /* W309 */
    if (!g_ov_auto) { return 1; }
    v = sb_fps_auto_from_hz(hz);
    if (v != g_ov_fps) {
        HLOG_I("OVERLAY: Bildrate auto -> %d (Monitor %d Hz, Fenster, f=%u)", v, hz, g_present_no);
        g_ov_fps = v;
        g_ov_fps_pend = 1;
        g_ov_dirty = 1;
    }
    return 1;
}

/* TEST(PERF-BENCH,W137): Bildratenwechsel wie aus dem Overlay anfordern
 * (rt_from_film + rt_interp_fps), wirkt am naechsten Present-Ende. */
void sb_ovl_request_fps(int fps)
{
    g_ov_fps = fps > 0 ? fps : 0;
    g_ov_auto = 0; /* W223 */
    g_ov_fps_pend = 1;
    HLOG_I("OVERLAY: Bildrate -> %d angefordert (Test, f=%u)", g_ov_fps, g_present_no);
}

/* W200: pause presentation follows the selection without discarding the
 * recorded still image. Apply render resources when leaving the pause. */
int sb_ovl_pause_fps(void)
{
    return g_ov_fps > 0 ? g_ov_fps : 30;
}

void sb_ovl_present_end(void)
{
    if (!g_ov_fps_pend) { return; }
    g_ov_fps_pend = 0;
    g_cfg.interp_auto = g_ov_auto; /* W223: Auswahl auto/fest (Rate selbst folgt unten) */
    if (g_sba_loc && !g_cfg.loc_interp && g_ov_fps > 0) { /* W323: ohne loc_interp kaemen nur Wiederhol-Presents (W320) */
        HLOG_I("OVERLAY: Bildrate %d im LoC-Profil ohne loc_interp -> 20 Hz (Original)", g_ov_fps);
        g_ov_fps = 0;
        g_ov_auto = 0;
        g_cfg.interp_auto = 0;
    }
    if (g_ov_fps == g_cfg.interp_fps) { return; }
    if (g_ov_fps > 0 && !sb_render_offscreen()) {
        g_cfg.interp_fps = g_ov_fps;
        if (!sb_render_views_rebuild("Overlay: Bildrate")) {
            HLOG_W("OVERLAY: Bildrate %d: Views nicht neu -> zurueck auf 30", g_ov_fps);
            g_cfg.interp_fps = 0;
            g_ov_fps = 0;
        }
    } else {
        sb_ctx_enter();
        sb_interp_reset("Overlay: Bildrate");
        g_cfg.interp_fps = g_ov_fps;
        sb_ctx_leave();
    }
    HLOG_I("OVERLAY: Bildrate aktiv: interp_fps=%d (%s, f=%u)", g_cfg.interp_fps,
           g_cfg.interp_fps ? "Zwischenbilder" : "30 Hz Original", g_present_no);
    g_ov_dirty = 1;
}

/* ------------------------------------------------------------------ */
/* Panel (GDI)                                                         */
/* ------------------------------------------------------------------ */
#define OV_C_BG     OVS_C_BG
#define OV_C_TXT    OVS_C_TXT
#define OV_C_DIM    OVS_C_DIM
#define OV_C_LINE   OVS_C_LINE
#define OV_C_HEAD   OVS_C_HEAD
#define OV_C_SEL    OVS_C_SEL
#define OV_C_EXP    OVS_C_ACCENT /* W278 ORIG-FLAG: experimentell und aktiv */
#define OV_ALPHA    OVS_ALPHA

#define g_ovf (ov_cv.f)
static int S(float x) { return ovs_px(g_ovf, x); }
#define ov_fill(x0, y0, x1, y1, c) ovs_fill(ov_dc, x0, y0, x1, y1, c)
#define ov_text(x, y, s, c, right) ovs_text(ov_dc, x, y, s, c, right)

/* W287 EXP-ICON: Kolben (Segoe Fluent Icons U+F196) statt "EXP", wenn die
 * Schrift das Zeichen hat (Windows 11). Sonst bleibt der Text "EXP"
 * (Windows 10 mit MDL2 ohne Kolben, Wine/Proton ohne Symbolschrift).
 * Zwei Groessen im Speicher (Desktop- und VR-Panel wechseln sich ab). */
#define OV_EXP_GLYPH L"\xF196"
static HFONT ov_exp_font(void)
{
    static ovs_font_t fs[2]; /* W461: Halter im gemeinsamen Font-Cache */
    static int px[2], ok[2], next;
    HFONT f;
    int i;
    for (i = 0; i < 2; ++i) {
        if (fs[i].f && px[i] == ov_font_px) { return ok[i] ? fs[i].f : NULL; }
    }
    if (!ov_dc) { return NULL; }
    i = next;
    next ^= 1;
    px[i] = ov_font_px;
    ok[i] = 0;
    f = ovs_font_get(&fs[i], OVS_FACE_ICON, FW_NORMAL, ov_font_px);
    if (f) {
        wchar_t face[64] = L"";
        WORD g = 0xFFFF;
        HFONT o = (HFONT)SelectObject(ov_dc, f);
        GetTextFaceW(ov_dc, 64, face);
        if (_wcsicmp(face, L"Segoe Fluent Icons") == 0 &&
            GetGlyphIndicesW(ov_dc, OV_EXP_GLYPH, 1, &g, GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR && g != 0xFFFF) {
            ok[i] = 1;
        }
        SelectObject(ov_dc, o);
        HLOG_I("ORIGFLAG: ESC-Markierung %s (%d px)", ok[i] ? "Symbol" : "Text EXP", ov_font_px);
    }
    return ok[i] ? f : NULL;
}

/* Symbol an x/y (TA_TOP wie ov_text), Rueckgabe = Breite in Pixeln. Ohne
 * Symbolschrift steht der Ersatztext da (W291: auch fuer die Neustart-Marke). */
static int ov_icon_mark(int x, int y, const wchar_t *glyph, const wchar_t *alt, COLORREF c)
{
    HFONT fi = ov_exp_font();
    SIZE sz = { 0, 0 };
    if (fi) {
        HFONT o = (HFONT)SelectObject(ov_dc, fi);
        GetTextExtentPoint32W(ov_dc, glyph, 1, &sz);
        ov_text(x, y + (ov_font_px - sz.cy) / 2, glyph, c, 0);
        SelectObject(ov_dc, o);
    } else {
        GetTextExtentPoint32W(ov_dc, alt, (int)wcslen(alt), &sz);
        ov_text(x, y, alt, c, 0);
    }
    return sz.cx;
}

/* Markierung an x/y (TA_TOP wie ov_text), Rueckgabe = Breite in Pixeln. */
static int ov_exp_mark(int x, int y, COLORREF c)
{
    wchar_t tg[16];
    ov_wkey(tg, 16, "ovl.of_tag");
    return ov_icon_mark(x, y, OV_EXP_GLYPH, tg, c);
}

/* W291: Neustart-Marke (Segoe Fluent Icons "Refresh" E72C, sonst "*") */
#define OV_RS_GLYPH L"\xE72C"
static int ov_rs_mark(int x, int y, COLORREF c)
{
    return ov_icon_mark(x, y, OV_RS_GLYPH, L"*", c);
}

/* W291: 0 = wirkt sofort, 1 = wirkt nach Neustart, 2 = gewaehlter Wert wartet auf den Neustart */
static int ov_rs_state(int i)
{
    if (ov_loc_lock(i)) { return 0; } /* W416: gesperrt -> keine Marke */
    switch (i) {
    case OI_WINMODE: return g_ov_winmode != ov_clamp(g_cfg.window_mode, 0, 2) ? 2 : 1;
    case OI_RES: return 1;
    case OI_RTS: return (g_ov_rts >= 0 && g_ov_rts != g_cfg.rt_scale) ? 2 : 1;
    case OI_LABEL: return g_cfg.hud_label_avoid != g_ov_label0 ? 2 : 1;
    case OI_AASS: return g_cfg.aa_ss != g_ov_ss0 ? 2 : 1; /* W592: Renderziele entstehen beim Start */
    case OI_PRESET: return (g_cfg.aa_ss != g_ov_ss0 || g_cfg.monitor_quality != g_ov_mq0) ? 2 : 0; /* W631: Teile des Presets (interne Aufloesung, Monitorbild) warten auf den Neustart */
    case OI_MONQ: return g_cfg.monitor_quality != g_ov_mq0 ? 2 : 1; /* W596: Renderziele/Vorgaben gelten ab dem Start */
    case OI_VRON: return (g_ov_vr >= 0 && g_ov_vr != (g_cfg.vr_enable ? 1 : 0)) ? 2 : 1;
    case OI_VRPREV: return g_ov_vrprev >= 0 ? 2 : 1;
    case OI_SSAO: return g_bb_dsrv ? 0 : (g_cfg.ssao > 0 ? 2 : 1); /* nur ohne BB-Tiefe vom Start */
    case OI_SAVELOCK: return (krnl_savelock_active() && !g_cfg.save_lock) ? 2 : 0; /* Ausschalten wirkt beim Beenden */
    case OI_SOUND: ov_snd_init(); return g_ov_snd0 ? 0 : (g_ov_snd ? 2 : 1); /* W633: ohne Ton gestartet -> "An" nach Neustart */
    case OI_HRTF: ov_snd_init(); return g_ov_hrtf != (g_cfg.audio_hrtf ? 1 : 0) ? 2 : 1;
    case OI_PROFILE: return g_ov_prof_set ? 2 : 1;
    default: return 0;
    }
}

/* W278 ORIG-FLAG: Markierung "EXP" je Zeile (0 = neutral, 1 = experimentell
 * und original, 2 = weicht gerade vom Original ab). Einordnung: sb_origflag.h. */
static int ov_exp_state(int i)
{
    static const struct { int oi; const char *key; } kx[] = {
        { OI_SHADING, "shading" }, { OI_MFX, "monitor_fx" }, { OI_GRAIN, "monitor_grain" },
        { OI_GLITCH, "monitor_glitch" }, { OI_EDGE, "edge_mode" }, { OI_EDGEW, "edge_fade_width" },
        { OI_EDGES, "edge_fade_strength" }, { OI_HD, "hd_textures" }, { OI_HDSCALE, "hd_textures" },
        { OI_FOG, "world_fog" }, { OI_WCON, "world_contrast" }, { OI_WGAM, "world_gamma" },
        { OI_WSHARP, "world_sharpen" }, { OI_BLOOM, "bloom_strength" }, { OI_CGLOW, "cockpit_glow" },
        { OI_CSPILL, "cockpit_spill" }, { OI_CLIGHT, "cockpit_light" }, { OI_EXPO, "world_exposure" },
        { OI_TONE, "tonemap" }, { OI_BTHR, "bloom_threshold" }, { OI_LWORLD, "light_world" },
        { OI_LCKP, "light_cockpit" }, { OI_FOCUS, "world_focus" }, { OI_AA, "aa_mode" }, { OI_MSAA, "aa_msaa" }, { OI_AASS, "aa_ss" }, { OI_MONQ, "monitor_quality" }, { OI_SSAO, "ssao" },
        { OI_CSAT, "color_sat" }, { OI_CTEMP, "color_temp" }, { OI_CLIFT, "color_lift" },
        { OI_CGAM, "color_gamma" }, { OI_CGAIN, "color_gain" }, { OI_SHADOW, "shade_shadow" },
        { OI_SHSOFT, "shadow_soft" }, { OI_LABEL, "hud_label_avoid" }, { OI_CPERSP, "cockpit_persp" },
        { OI_CPANINI, "cockpit_panini" }, { OI_CWIDTH, "cockpit_width" }, { OI_CHIDE, "cockpit_hide" }, { OI_MONVIEW, "monitor_view" },
        { OI_FXSOFT, "fx_soft" }, { OI_FXEMB, "fx_embers" }, { OI_FXLIGHT, "fx_light" },
        { OI_FXLCKP, "fx_light_cockpit" }, { OI_FXIP, "fx_interp" }, { OI_XWIRE, "fx_wireframe" },
        { OI_XFLICK, "fx_retro_flicker" }, /* W666 (OI_XLOOK: zwei Schluessel, s. unten) */
        { OI_MSHARP, "monitor_sharp" }, /* W676 */
        { OI_GCLOCK, "monitor_grain_clock" }, /* W683 */
        { OI_MGLASS, "monitor_glass" }, { OI_ANISO, "tex_aniso" }, { OI_WAO, "world_ao" }, { OI_FXGLOW, "fx_glow" }, /* W580/W589 */
        { OI_FXPLIGHT, "fx_plight" }, { OI_SHQ, "shadow_hq" }, { OI_WRAYS, "world_rays" }, { OI_WHFOG, "world_hfog" },
        { OI_VIEWD, "view_dist" }, { OI_VIEWFOG, "view_fog" }, { OI_SUNAZ, "sun_azim" }, { OI_SUNEL, "sun_elev" }, /* W595 */
        { OI_FXHAZE, "fx_haze" }, { OI_WDETAIL, "world_detail" },
    };
    int k;
    if (ov_loc_lock(i)) { return 0; } /* W416: in LoC ohne Wirkung -> kein Kolben */
    if (i == OI_PRESET) { /* Preset: Licht, Nachbearbeitung, Effekte, Monitor, HD, Effect Packs */
        return sb_ov_group_state((1u << SB_OFG_LIGHT) | (1u << SB_OFG_POST) | (1u << SB_OFG_FX) |
                                 (1u << SB_OFG_MONITOR) | (1u << SB_OFG_HD) | (1u << SB_OFG_PACKS));
    }
    if (i == OI_FXPRESET) { return sb_ov_group_state((1u << SB_OFG_FX) | (1u << SB_OFG_PACKS)); }
    if (i == OI_VIVID) { return 0; } /* W626: Teil des Presets, kein eigener Kolben (wie der Launcher) */
    if (ov_sum_idx(i) >= 0) { /* W291: Sammelregler = staerkster Zustand seiner Schluessel */
        const ov_sum_t *m = &kOvSum[ov_sum_idx(i)];
        int st = 0, q;
        for (k = 0; k < m->nk; k++) { q = sb_ov_key_state(m->key[k]); if (q > st) { st = q; } }
        return st;
    }
    if (i == OI_SMON) {
        int a = sb_ov_key_state("monitor_fx"), b2 = sb_ov_key_state("monitor_grain"), c2 = sb_ov_key_state("monitor_glitch");
        return a > b2 ? (a > c2 ? a : c2) : (b2 > c2 ? b2 : c2);
    }
    if (i == OI_STEX) { return sb_ov_key_state("hd_textures"); }
    if (i == OI_XLOOK) { /* W666: Look = Vaporwave oder Retro */
        int a = sb_ov_key_state("fx_vaporwave"), b2 = sb_ov_key_state("fx_retro");
        return a > b2 ? a : b2;
    }
    if (i == OI_RPFX) { return g_cfg.replay_fx_live ? 2 : 1; } /* W299: experimentell (Kolben, bernstein wenn an) */
    if (i == OI_ADV) { /* W291: Feinregler der Gruppe zusammengefasst */
        const ov_grp_t *gp = &kOvGrp[g_ov_page];
        int st = 0, q;
        for (k = 0; k < gp->nadv; k++) {
            if (!ov_row_avail(gp->adv[k]) || ov_row_promoted(gp->adv[k])) { continue; } /* W296: oben sichtbar */
            q = ov_exp_state(gp->adv[k]);
            if (q > st) { st = q; }
        }
        return st;
    }
    for (k = 0; k < (int)(sizeof kx / sizeof kx[0]); k++) {
        if (kx[k].oi == i) { return sb_ov_key_state(kx[k].key); }
    }
    return 0;
}

static void ov_label(int i, wchar_t *o, size_t cap)
{
    /* W142: Sprachschluessel in OI-Reihenfolge (Anzeige via sb_lang_w). */
    static const char *const lb[OI_N] = {
        "ovl.lb_fps", "ovl.lb_shading", "ovl.lb_monfx", "ovl.lb_grain", "ovl.lb_glitch",
        "ovl.lb_edge", "ovl.lb_edgew", "ovl.lb_edges", "ovl.lb_mmode", "ovl.lb_msens",
        "ovl.lb_hd", "ovl.lb_hdscale", "ovl.lb_winmode", "ovl.lb_res",
        "ovl.lb_save", "ovl.lb_close",
        /* W121 Seite Shader */
        "ovl.lb_fog", "ovl.lb_wcon", "ovl.lb_wgam", "ovl.lb_wsharp", "ovl.lb_bloom",
        "ovl.lb_cglow", "ovl.lb_cspill", "ovl.lb_clight", "ovl.lb_cmp",
        /* W121 Teil 2 */
        "ovl.lb_expo", "ovl.lb_tone", "ovl.lb_bthr", "ovl.lb_lworld", "ovl.lb_lckp",
        "ovl.lb_rts", "ovl.lb_focus",
        /* W128 */
        "ovl.lb_sbcmouse",
        /* W131 */
        "ovl.lb_preset", "ovl.lb_aa", "ovl.lb_ssao", "ovl.lb_csat", "ovl.lb_ctemp",
        "ovl.lb_clift", "ovl.lb_cgam", "ovl.lb_cgain", "ovl.lb_shadow",
        "ovl.lb_shsoft", "ovl.lb_vqasync", "ovl.lb_label",
        /* W191 */
        "ovl.lb_cpersp", "ovl.lb_cpanini",
        /* W235 */
        "ovl.lb_cwidth",
        /* W133 Seite Effekte (W173: Effekt-Stufe, Teil des Grafik-Presets) */
        "ovl.lb_fxlevel", "ovl.lb_fxsoft", "ovl.lb_fxemb", "ovl.lb_fxlight", "ovl.lb_fxlightckp",
        "ovl.lb_fxip", "ovl.lb_cmp",
        /* W134 Seite VR */
        "ovl.lb_vron", "ovl.lb_vrrec", "ovl.lb_vrseat", "ovl.lb_vrscale", "ovl.lb_vripd",
        "ovl.lb_vrprev",
        /* W183 */
        "ovl.lb_vrfwd", "ovl.lb_vrpreset", "ovl.lb_vrres", "ovl.lb_vrhz", "ovl.lb_vrmirror", "ovl.lb_vrworld",
        "ovl.lb_vrshade",
        /* W188 */
        "ovl.lb_mpause",
        /* W190 */
        "ovl.lb_savelock", "ovl.lb_slcommit",
        /* W218 */
        "ovl.lb_assist", "ovl.lb_autogear",
        /* W271 */
        "ovl.lb_stickaim", "ovl.lb_sticksens",
        /* W242 */
        "ovl.lb_vrshell", "ovl.lb_vrvig",
        /* W240 */
        "ovl.lb_xwire", "ovl.lb_xlook",
        /* W268 */
        "ovl.lb_chide",
        /* W291 */
        "ovl.lb_smon", "ovl.lb_hd", "ovl.lb_slight", "ovl.lb_shadow", "ovl.lb_sbloom", "ovl.lb_sglow", "ovl.lb_slook",
        "ovl.lb_adv", "ovl.lb_reset_grp", "ovl.lb_texinfo",
        /* W290-Schalter (Namen wie im Launcher, Karte "Fotos & Screenshots") */
        "ovl.lb_rplabel", "ovl.lb_rplogo", "ovl.lb_wmmedia",
        /* W303 AUDIO-VOLUME */
        "ovl.lb_volm", "ovl.lb_volmu", "ovl.lb_volsfx", "ovl.lb_volvox",
        /* W299 */
        "ovl.lb_rpfx",
        /* W319 */
        "ovl.lb_monview",
        /* W424 */
        "ovl.lb_ally",
        /* W453 */
        "ovl.lb_netpanel",
        /* W460 */
        "ovl.lb_lobbywidget",
        /* W466 */
        "ovl.lb_shsun",
        "ovl.lb_ovlscheme", /* W564b (OI-Reihenfolge: vor OI_OVLSKIN) */
        "ovl.lb_ovlskin", /* W564 */
        /* W580/W589 SB-FX (Reihenfolge = OI_MGLASS ... OI_WDETAIL) */
        "ovl.lb_mglass", "ovl.lb_aniso", "ovl.lb_wao", "ovl.lb_fxglow", "ovl.lb_fxplight", "ovl.lb_shq",
        "ovl.lb_wrays", "ovl.lb_whfog", "ovl.lb_fxhaze", "ovl.lb_wdetail",
        "ovl.lb_mglow", /* W588 */
        "ovl.lb_msaa", "ovl.lb_aass", /* W592 */
        "ovl.lb_monq", /* W596 */
        "ovl.lb_viewd", "ovl.lb_viewfog", "ovl.lb_sunaz", "ovl.lb_sunel", /* W595 */
        "ovl.lb_vivid", /* W626 */
        "ovl.lb_sound", "gui.hrtf", "gui.ctl_profile", /* W633: Kopfhoerer und Profil mit den Launcher-Begriffen */
        "ovl.lb_xflick", /* W666 */
        "gui.monq_sharp", /* W676: Begriff wie der Launcher */
        "gui.grain_clock", /* W683: Begriff wie der Launcher */
        "ovl.lb_netwarn", /* W726 */
        "ovl.lb_notify", /* W787 */
        "ovl.lb_ctrllight" }; /* W789 */
    if (i == OI_MSENS && OV_GRP_SIMPLE(g_ov_page)) { ov_wkey(o, cap, "ovl.lb_msens_s"); return; } /* W633: ohne Zeile "Mauszielen" darueber */
    ov_wkey(o, cap, lb[i]);
}

static void ov_value(int i, wchar_t *o, size_t cap)
{
    /* W142: Sprachschluessel; Zahlen-/Einheitenformate bleiben. */
    static const char *const em[3] = { "ovl.v_fullw", "ovl.v_cut", "ovl.v_dim" }; /* W173: Glossar Breitbild-Raender */
    static const char *const wm[3] = { "ovl.v_win", "ovl.v_borderless", "ovl.v_excl" };
    o[0] = 0;
    switch (i) {
    case OI_FPS:
        if (g_ov_auto) { /* W223: "Monitor (auto, <n>)" */
            char nb[64];
            _snprintf_s(nb, sizeof nb, _TRUNCATE, LT("ovl.v_fps_auto"), g_ov_fps > 0 ? g_ov_fps : g_cfg.game_tick);
            ov_wu8(o, cap, nb);
        } else if (g_ov_fps == 0) { /* W234; W323: LoC-Mission taktet mit 20 Hz */
            ov_wkey(o, cap, g_sba_loc ? "ovl.v_20orig" : g_cfg.game_tick == 25 ? "ovl.v_25orig" : "ovl.v_30orig");
        }
        else { /* W309: "120 (kann ruckeln)" / "240 (ueber Monitor)" nach der Rate des Spielmonitors */
            int f = sb_fps_flags((int)g_ov_mon_hz, g_ov_fps);
            char nb[64];
            if (f) {
                _snprintf_s(nb, sizeof nb, _TRUNCATE, LT((f & SB_FPS_F_ABOVE) ? "ovl.v_fps_above" : "ovl.v_fps_judder"),
                            g_ov_fps);
                ov_wu8(o, cap, nb);
            } else { _snwprintf_s(o, cap, _TRUNCATE, L"%d", g_ov_fps); }
        }
        break;
    case OI_SHADING: ov_wkey(o, cap, g_cfg.shading ? "ovl.v_on" : "ovl.v_off"); break;
    case OI_MPAUSE: ov_wkey(o, cap, g_cfg.menu_pause ? "ovl.v_on" : "ovl.v_off"); break; /* W188 */
    case OI_SAVELOCK: /* W190: Zustand der Sitzung; "an bis Beenden" = ausgeschaltet, wirkt beim Beenden */
        ov_wkey(o, cap, !krnl_savelock_active() ? "ovl.v_off" : g_cfg.save_lock ? "ovl.v_on" : "ovl.v_sl_until_exit");
        break;
    case OI_MFX:
        ov_wkey(o, cap, g_cfg.monitor_fx == 0 ? "ovl.v_off" : (g_cfg.monitor_fx == 2 ? "ovl.v_altab" : "ovl.v_orig"));
        break;
    case OI_GRAIN: _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.monitor_grain); break;
    case OI_GLITCH: _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.monitor_glitch); break;
    case OI_EDGE: ov_wkey(o, cap, em[ov_clamp(g_cfg.edge_mode, 0, 2)]); break;
    case OI_EDGEW: _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.edge_fade_width); break;
    case OI_EDGES: _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.edge_fade_strength); break;
    case OI_MMODE: ov_wkey(o, cap, g_cfg.mouse_mode ? "ovl.v_abs" : "ovl.v_rel"); break;
    case OI_MSENS: _snwprintf_s(o, cap, _TRUNCATE, L"%d", g_cfg.mouse_sens); break;
    case OI_SOUND: ov_snd_init(); ov_wkey(o, cap, g_ov_snd ? "ovl.v_on" : "ovl.v_off"); break; /* W633 */
    case OI_HRTF: ov_snd_init(); ov_wkey(o, cap, g_ov_hrtf ? "ovl.v_on" : "ovl.v_off"); break;
    case OI_PROFILE: { /* W633: lesbarer Name wie im Launcher */
        char pd[160];
        ov_prof_disp(ov_prof_cur(), pd, sizeof pd);
        ov_wu8(o, cap, pd);
        break;
    }
    case OI_SBCMOUSE: ov_wkey(o, cap, g_cfg.sbc_mouse_off ? "ovl.v_mouseoff" : "ovl.v_parallel"); break;
    case OI_ASSIST: /* W236 */
        ov_wkey(o, cap, g_cfg.aim_assist == 2 ? "ovl.v_assist2" :
                        g_cfg.aim_assist == 1 ? "ovl.v_assist1" : "ovl.v_offorig");
        break;
    case OI_AUTOGEAR: ov_wkey(o, cap, g_cfg.auto_gear ? "ovl.v_on" : "ovl.v_off"); break;
    case OI_ALLY: ov_wkey(o, cap, g_cfg.sb_allied_squads ? "ovl.v_on" : "ovl.v_offorig"); break; /* W424 */
    case OI_NETPANEL: ov_wkey(o, cap, g_cfg.loc_net_panel ? "ovl.v_on" : "ovl.v_off"); break; /* W453 */
    case OI_LOBBYWIDGET: ov_wkey(o, cap, g_cfg.loc_lobby_widget ? "ovl.v_on" : "ovl.v_off"); break; /* W460 */
    case OI_NETWARN: ov_wkey(o, cap, g_cfg.loc_net_warn ? "ovl.v_on" : "ovl.v_off"); break; /* W726 */
    case OI_CTRLLIGHT: ov_wkey(o, cap, g_cfg.ctrl_light_overlay ? "ovl.v_on" : "ovl.v_off"); break; /* W789 */
    case OI_NOTIFY: { /* W787: Begriffe wie der Launcher */
        static const char *const kNf[NF_LEVEL_N] = { "gui.notify_0", "gui.notify_1", "gui.notify_2" };
        ov_wkey(o, cap, kNf[ov_clamp(g_cfg.notify_level, 0, NF_LEVEL_N - 1)]);
        break;
    }
    case OI_OVLSCHEME: { /* W564b */
        static const char *const sk[6] = { "ovl.v_sch_default", "ovl.v_sch_prf", "ovl.v_sch_hsd", "ovl.v_sch_rb", "ovl.v_sch_jar", "ovl.v_sch_auto" };
        ov_wkey(o, cap, sk[ovs_scheme_clamp(g_cfg.overlay_scheme)]);
        break;
    }
    case OI_OVLSKIN: /* W564 */
        ov_wkey(o, cap, ovs_skin_clamp(g_cfg.overlay_skin) == OVS_SKIN_SB ? "ovl.v_skin_sb" :
                        ovs_skin_clamp(g_cfg.overlay_skin) == OVS_SKIN_CHROMA ? "ovl.v_skin_chroma" : "ovl.v_skin_steelbound");
        break;
    case OI_MGLOW: /* W588: grau (ohne Cockpit-Leuchten) = wirksam aus */
        ov_wkey(o, cap, g_cfg.loc_menu_glow && shfx_cockpit_on() ? "ovl.v_on" : "ovl.v_off");
        break;
    case OI_SHSUN: /* W466 */
        if (g_cfg.shadow_sun <= 0) { ov_wkey(o, cap, "ovl.v_off"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.shadow_sun); }
        break;
    case OI_ANISO:
        if (g_cfg.tex_aniso <= 0) { ov_wkey(o, cap, "ovl.v_offorig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d×", g_cfg.tex_aniso); }
        break;
    case OI_SHQ: ov_wkey(o, cap, g_cfg.shadow_hq ? "ovl.v_on" : "ovl.v_offorig"); break;
    case OI_VIEWD: { /* W595: Prozent (+ Weite in SB-Einheiten), LoC ausserhalb Arcade: Standard */
        int pv = g_cfg.view_dist < 100 ? 100 : g_cfg.view_dist > sb_view_max_pct() ? sb_view_max_pct() : g_cfg.view_dist;
        if (pv == 100) { ov_wkey(o, cap, "ovl.v_offorig"); }
        else if (g_sba_loc) { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%%s", pv, sb_view_allowed(NULL) ? L"" : L" (Arcade)"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %% (%du)", pv, (230 * pv + 50) / 100); }
        break;
    }
    case OI_VIEWFOG:
        if (g_cfg.view_fog <= 0) { ov_wkey(o, cap, "ovl.v_fogauto"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.view_fog); }
        break;
    case OI_SUNAZ:
        if (g_cfg.sun_azim == 0) { ov_wkey(o, cap, "ovl.v_offorig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%+d\u00B0", g_cfg.sun_azim); }
        break;
    case OI_SUNEL:
        if (g_cfg.sun_elev == 100) { ov_wkey(o, cap, "ovl.v_offorig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.sun_elev); }
        break;
    case OI_MGLASS: case OI_WAO: case OI_FXGLOW: case OI_FXPLIGHT: case OI_WRAYS: case OI_WHFOG: case OI_FXHAZE:
    case OI_WDETAIL: { /* W580/W589: 0 = Aus (Original), sonst Prozent */
        int v = i == OI_MGLASS ? g_cfg.monitor_glass : i == OI_WAO ? g_cfg.world_ao : i == OI_FXGLOW ? g_cfg.fx_glow :
                i == OI_FXPLIGHT ? g_cfg.fx_plight : i == OI_WRAYS ? g_cfg.world_rays : i == OI_WHFOG ? g_cfg.world_hfog :
                i == OI_FXHAZE ? g_cfg.fx_haze : g_cfg.world_detail;
        if (v <= 0) { ov_wkey(o, cap, "ovl.v_offorig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", v); }
        break;
    }
    case OI_STICKAIM: ov_wkey(o, cap, g_cfg.stick_aim ? "ovl.v_stickrel" : "ovl.v_stickpos"); break; /* W271 */
    case OI_STICKSENS: _snwprintf_s(o, cap, _TRUNCATE, L"%d", g_cfg.stick_aim_sens); break;
    case OI_HD:
        if (!g_ov_avail) { ov_wkey(o, cap, "ovl.v_nopkg"); }
        else { ov_wkey(o, cap, ov_hd_on() ? "ovl.v_tex_hd" : "ovl.v_orig"); } /* W173: wie Launcher "Texturen" */
        break;
    case OI_HDSCALE: wcsncpy_s(o, cap, ov_hd_scale() == 2 ? L"2\u00D7" : L"4\u00D7", _TRUNCATE); break;
    case OI_WINMODE: {
        char nb[64];
        _snprintf_s(nb, sizeof nb, _TRUNCATE, "%s", LT(wm[g_ov_winmode])); /* W291: Neustart = Marke am Text */
        ov_wu8(o, cap, nb);
        break;
    }
    case OI_RES: _snwprintf_s(o, cap, _TRUNCATE, L"%u\u00D7%u", g_bb_w, g_bb_h); break;
    case OI_FOG:
        if (g_cfg.world_fog == 100) { ov_wkey(o, cap, "ovl.v_orig"); }
        else if (g_cfg.world_fog == 50) { ov_wkey(o, cap, "ovl.v_reduced"); }
        else if (g_cfg.world_fog == 0) { ov_wkey(o, cap, "ovl.v_off"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.world_fog); }
        break;
    case OI_WCON: case OI_WGAM: case OI_BLOOM: case OI_CLIGHT: {
        int v = i == OI_WCON ? g_cfg.world_contrast : i == OI_WGAM ? g_cfg.world_gamma :
                i == OI_BLOOM ? g_cfg.bloom_strength : g_cfg.cockpit_light;
        if (v == 100) { ov_wkey(o, cap, "ovl.v_orig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", v); }
        break;
    }
    case OI_WSHARP: case OI_CGLOW: case OI_CSPILL: {
        int v = i == OI_WSHARP ? g_cfg.world_sharpen : i == OI_CGLOW ? g_cfg.cockpit_glow : g_cfg.cockpit_spill;
        if (v <= 0) { ov_wkey(o, cap, "ovl.v_offorig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", v); }
        break;
    }
    case OI_ABCMP: ov_wkey(o, cap, g_shfx_bypass ? "ovl.v_orig" : "ovl.v_opt"); break;
    case OI_FXPRESET: ov_wkey(o, cap, fxr_preset_key(fxr_preset_match())); break; /* W133 */
    case OI_FXSOFT: case OI_FXEMB: case OI_FXLIGHT: case OI_FXLCKP: {
        int v = i == OI_FXSOFT ? g_cfg.fx_soft : i == OI_FXEMB ? g_cfg.fx_embers : i == OI_FXLIGHT ? g_cfg.fx_light :
                g_cfg.fx_light_cockpit;
        if (v <= 0) { ov_wkey(o, cap, "ovl.v_offorig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", v); }
        break;
    }
    case OI_FXIP: ov_wkey(o, cap, g_cfg.fx_interp ? "ovl.v_interp" : "ovl.v_offorig"); break;
    case OI_CHIDE: /* W268; W291: "Cockpit: An (Original) / Aus (Vollbild-Ansicht)" wie W290 */
        ov_wkey(o, cap, g_cfg.vr_enable ? "ovl.v_xp_vr" : g_cfg.cockpit_hide ? "ovl.v_ckp_off" : "ovl.v_ckp_on");
        break;
    case OI_MONVIEW: /* W319 */
        ov_wkey(o, cap, g_cfg.vr_enable ? "ovl.v_xp_vr" : g_cfg.monitor_view == 2 ? "ovl.v_mview_2" :
                        g_cfg.monitor_view == 1 ? "ovl.v_mview_1" : "ovl.v_offorig");
        break;
    case OI_RPLABEL: ov_wkey(o, cap, g_cfg.replay_label ? "ovl.v_onorig" : "ovl.v_off"); break; /* W290-Schalter */
    case OI_RPLOGO: ov_wkey(o, cap, g_cfg.replay_logo ? "ovl.v_onorig" : "ovl.v_off"); break;
    case OI_WMMEDIA: ov_wkey(o, cap, g_cfg.watermark_media ? "ovl.v_on" : "ovl.v_off"); break;
    case OI_VOLM: _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.volume_master); break; /* W303 */
    case OI_VOLMU: _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.volume_music); break;
    case OI_VOLSFX: _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.volume_sfx); break;
    case OI_VOLVOX: _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.volume_voice); break;
    case OI_RPFX: { /* W299: Namen der Spiel-Filter ("EFFECT #n") mit Beschreibung */
        static const char *const fk[9] = { "ovl.v_offorig", "ovl.v_rpfx1", "ovl.v_rpfx2", "ovl.v_rpfx3", "ovl.v_rpfx4",
                                           "ovl.v_rpfx5", "ovl.v_rpfx6", "ovl.v_rpfx7", "ovl.v_rpfx8" };
        int k = g_cfg.replay_fx_live;
        ov_wkey(o, cap, fk[k >= 0 && k <= 8 ? k : 0]);
        break;
    }
    case OI_SMON: { /* W291 */
        static const char *const mk[4] = { "ovl.v_orig", "ovl.v_mon_grain", "ovl.v_mon_glitch", "ovl.v_off" };
        int q = ov_mon_stage();
        ov_wkey(o, cap, q >= 0 ? mk[q] : q == -2 ? "ovl.v_altab" : "ovl.v_custom");
        break;
    }
    case OI_STEX: { /* W291 */
        static const char *const tk[3] = { "ovl.v_orig", "ovl.v_hd2", "ovl.v_hd4" };
        ov_wkey(o, cap, !g_ov_avail ? "ovl.v_nopkg" : tk[ov_tex_stage()]);
        break;
    }
    case OI_SLIGHT: case OI_SSHADOW: case OI_SBLOOM: case OI_SGLOW: case OI_SLOOK: { /* W291 */
        const ov_sum_t *m = &kOvSum[ov_sum_idx(i)];
        int q = ov_sum_match(ov_sum_idx(i));
        if (q < 0) { ov_wkey(o, cap, "ovl.v_custom"); }
        else if (i == OI_SSHADOW && g_sba_loc && q < 2) { ov_wkey(o, cap, q ? "ovl.v_hardorig" : "ovl.v_off"); } /* W471: LoC-Original = Schatten des Spiels */
        else if (m->lbl[q]) { ov_wkey(o, cap, m->lbl[q]); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", m->v[q][0]); }
        break;
    }
    case OI_GCLOCK: /* W683: Beschriftung wie der Launcher */
        ov_wkey(o, cap, g_cfg.monitor_grain_clock == IP_GRAIN_CLOCK_TICK ? "gui.grain_clock_1" : "gui.grain_clock_0");
        break;
    case OI_MSHARP: /* W676: grau bei Stufen 2..4 -> "in der Stufe enthalten" */
        ov_wkey(o, cap, sb_monq_focus_fixed(g_cfg.monitor_quality) ? "ovl.v_msharp_lvl" :
                        g_cfg.monitor_sharp ? "ovl.v_on" : "ovl.v_offorig");
        break;
    case OI_XWIRE: case OI_XFLICK: /* W240, W666 */
        ov_wkey(o, cap, g_cfg.vr_enable ? "ovl.v_xp_vr" : (i == OI_XWIRE ? g_cfg.fx_wireframe : g_cfg.fx_retro_flicker) ?
                        "ovl.v_on" : "ovl.v_offorig");
        break;
    case OI_XLOOK: { /* W666 */
        static const char *const lv[4] = { "ovl.v_offorig", "ovl.v_xvapor", "ovl.v_xps2", "ovl.v_xgb" };
        ov_wkey(o, cap, g_cfg.vr_enable ? "ovl.v_xp_vr" : lv[ov_xlook()]);
        break;
    }
    case OI_VRON: { /* W134 VR-PROTO */
        int v = g_ov_vr >= 0 ? g_ov_vr : g_cfg.vr_enable;
        char nb[64];
        _snprintf_s(nb, sizeof nb, _TRUNCATE, "%s", LT(v ? "ovl.v_on" : "ovl.v_off"));
        ov_wu8(o, cap, nb);
        break;
    }
    case OI_VRREC: {
        const char *st = sb_vr_state_text();
        _snwprintf_s(o, cap, _TRUNCATE, L"%S", st);
        break;
    }
    case OI_VRSEAT: _snwprintf_s(o, cap, _TRUNCATE, L"%+d mm", g_cfg.vr_seat_height); break;
    case OI_VRSCALE: _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.vr_world_scale); break;
    case OI_VRIPD: _snwprintf_s(o, cap, _TRUNCATE, L"%d.%d mm", g_cfg.vr_ipd / 10, g_cfg.vr_ipd % 10); break;
    case OI_VRPREV: {
        static const char *const pv[4] = { "ovl.v_eye_both", "ovl.v_eye_left", "ovl.v_eye_right", "ovl.v_off" };
        int k = g_ov_vrprev;
        char nb[64];
        if (k < 0) {
            k = _stricmp(g_cfg.vr_preview, "left") == 0 ? 1 : _stricmp(g_cfg.vr_preview, "right") == 0 ? 2 :
                (_stricmp(g_cfg.vr_preview, "off") == 0 || _stricmp(g_cfg.vr_preview, "xr") == 0) ? 3 : 0;
        }
        _snprintf_s(nb, sizeof nb, _TRUNCATE, "%s", LT(pv[k]));
        ov_wu8(o, cap, nb);
        break;
    }
    case OI_VRFWD: _snwprintf_s(o, cap, _TRUNCATE, L"%+d mm", g_cfg.vr_seat_forward); break; /* W183 */
    case OI_VRPRESET: {
        static const char *const pk[4] = { "ovl.v_vrp_custom", "ovl.v_vrp_perf", "ovl.v_vrp_bal", "ovl.v_vrp_qual" };
        ov_wkey(o, cap, pk[ov_clamp(sb_vr_preset_match(), 0, 3)]);
        break;
    }
    case OI_VRRES: _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.vr_render_scale); break;
    case OI_VRHZ:
        if (g_cfg.vr_refresh_hz <= 0) { ov_wkey(o, cap, "ovl.v_vrhz_rt"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d Hz", g_cfg.vr_refresh_hz); }
        break;
    case OI_VRMIRROR:
        ov_wkey(o, cap, !g_cfg.vr_mirror ? "ovl.v_vrm_off" : (g_cfg.vr_mirror_res < 100 ? "ovl.v_vrm_half" :
                        (g_cfg.vr_mirror_fit ? "ovl.v_vrm_bars" : "ovl.v_vrm_fill")));
        break;
    case OI_VRWORLD: ov_wkey(o, cap, g_cfg.vr_world_tick ? "ovl.v_vrw_tick" : "ovl.v_vrw_frame"); break;
    case OI_VRSHADE: ov_wkey(o, cap, g_cfg.vr_shading ? "ovl.v_on" : "ovl.v_off"); break;
    case OI_VRSHELL: ov_wkey(o, cap, g_cfg.vr_shell ? "ovl.v_on" : "ovl.v_off"); break; /* W242 */
    case OI_VRVIG:
        if (g_cfg.vr_vignette <= 0) { ov_wkey(o, cap, "ovl.v_off"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.vr_vignette > 100 ? 100 : g_cfg.vr_vignette); }
        break;
    case OI_FXCMP: ov_wkey(o, cap, g_fxr_bypass ? "ovl.v_orig" : "ovl.v_opt"); break;
    case OI_EXPO: case OI_LWORLD: case OI_LCKP: case OI_FOCUS: {
        int v = i == OI_EXPO ? g_cfg.world_exposure : i == OI_LWORLD ? g_cfg.light_world :
                i == OI_FOCUS ? g_cfg.world_focus : g_cfg.light_cockpit;
        if (v == 100) { ov_wkey(o, cap, "ovl.v_orig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", v); }
        break;
    }
    case OI_TONE: {
        static const char *const tm[3] = { "ovl.v_offorig", "ovl.v_reinhard", "ovl.v_aces" };
        ov_wkey(o, cap, tm[ov_clamp(g_cfg.tonemap, 0, 2)]);
        break;
    }
    case OI_BTHR:
        if (g_cfg.bloom_threshold <= 0) { ov_wkey(o, cap, "ovl.v_offorig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.bloom_threshold); }
        break;
    case OI_RTS: {
        int dyn = g_ov_dyn >= 0 ? g_ov_dyn : (g_cfg.rt_scale_dyn ? 1 : 0);
        int v = g_ov_rts >= 0 ? g_ov_rts : g_cfg.rt_scale;
        const char *mark = ""; /* W291: Neustart = Marke am Text */
        char nb[64];
        if (dyn) { _snprintf_s(nb, sizeof nb, _TRUNCATE, LT("ovl.v_rtdyn"), sb_rtt_dyn_factor(), mark); }
        else if (v == 1) { _snprintf_s(nb, sizeof nb, _TRUNCATE, LT("ovl.v_origmark"), mark); }
        else if (v == 0) { _snprintf_s(nb, sizeof nb, _TRUNCATE, LT("ovl.v_auto"), (g_bb_h + 639u) / 640u > 4u ? 4u : (g_bb_h + 639u) / 640u, mark); }
        else { _snprintf_s(nb, sizeof nb, _TRUNCATE, "%d\xC3\x97%s", v, mark); }
        ov_wu8(o, cap, nb);
        break;
    }
    case OI_PRESET: { /* W131, W143; W173 LAUNCHER-P4; W626: Original / Enhanced / Remastered / Custom (wie der Launcher) */
        static const char *const pn[SB_GP_NPRE] = { "ovl.v_orig_hd", "ovl.v_enhanced", "ovl.v_remastered" };
        int q = sb_gfx_preset_match();
        ov_wkey(o, cap, q >= 0 ? pn[sb_gp_col(q)] : "ovl.v_custom");
        break;
    }
    case OI_VIVID: { /* W626: an/aus (bei Custom: die Basis) */
        int q = sb_gfx_preset_match();
        if (q < 0) { q = sb_gfx_preset_base(); }
        ov_wkey(o, cap, (q & SB_GP_V) ? "ovl.v_on" : "ovl.v_off");
        break;
    }
    case OI_AA: {
        static const char *const am[7] = { "ovl.v_offorig", "ovl.v_fxaa_final", "ovl.v_fxaa_world", "ovl.v_fxaa_both",
                                           "ovl.v_smaa_final", "ovl.v_smaa_final", "ovl.v_smaa_world" }; /* W592: 5 gibt es nicht (wie 4) */
        ov_wkey(o, cap, am[ov_clamp(g_cfg.aa_mode, 0, 6)]);
        break;
    }
    case OI_MSAA: /* W592 */
        if (g_cfg.aa_msaa < 2) { ov_wkey(o, cap, "ovl.v_offorig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d\x00D7", g_cfg.aa_msaa >= 8 ? 8 : g_cfg.aa_msaa >= 4 ? 4 : 2); }
        break;
    case OI_AASS: /* W592 */
        if (g_cfg.aa_ss <= 100) { ov_wkey(o, cap, "ovl.v_offorig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.aa_ss >= 200 ? 200 : 150); }
        break;
    case OI_MONQ: { /* W596: Beschriftung wie der Launcher */
        static const char *const mq[SB_MONQ_MAX + 1] = { "gui.monq_0", "gui.monq_1", "gui.monq_2", "gui.monq_3",
                                                         "gui.monq_4" /* W646 */ };
        ov_wkey(o, cap, mq[ov_clamp(g_cfg.monitor_quality, 0, SB_MONQ_MAX)]);
        break;
    }
    case OI_SSAO: /* W131: ohne BB-Tiefen-SRV (Start mit ssao=0) erst nach Neustart -> "*" */
        if (g_cfg.ssao <= 0) { ov_wkey(o, cap, "ovl.v_offorig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.ssao); }
        break;
    case OI_CSAT: case OI_CGAM: case OI_CGAIN: {
        int v = i == OI_CSAT ? g_cfg.color_sat : i == OI_CGAM ? g_cfg.color_gamma : g_cfg.color_gain;
        if (v == 100) { ov_wkey(o, cap, "ovl.v_orig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", v); }
        break;
    }
    case OI_CTEMP:
        if (g_cfg.color_temp == 0) { ov_wkey(o, cap, "ovl.v_orig"); }
        else {
            char nb[64];
            _snprintf_s(nb, sizeof nb, _TRUNCATE, "%+d (%s)", g_cfg.color_temp,
                        LT(g_cfg.color_temp > 0 ? "ovl.v_warmer" : "ovl.v_colder"));
            ov_wu8(o, cap, nb);
        }
        break;
    case OI_CLIFT:
        if (g_cfg.color_lift == 0) { ov_wkey(o, cap, "ovl.v_orig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%+d", g_cfg.color_lift); }
        break;
    case OI_SHADOW: ov_wkey(o, cap, g_cfg.shade_shadow ? "ovl.v_on" : "ovl.v_offprev"); break;
    case OI_SHSOFT: ov_wkey(o, cap, g_cfg.shadow_soft ? "ovl.v_soft33" : "ovl.v_prev22"); break;
    case OI_VQASYNC: ov_wkey(o, cap, g_cfg.vis_query_async ? "ovl.v_lat1" : "ovl.v_block"); break;
    case OI_CPERSP: /* W191 */
        if (g_cfg.cockpit_persp <= 0) { ov_wkey(o, cap, "ovl.v_orig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.cockpit_persp); }
        break;
    case OI_CPANINI: /* W191 */
        if (g_cfg.cockpit_panini <= 0) { ov_wkey(o, cap, "ovl.v_orig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"%d %%", g_cfg.cockpit_panini); }
        break;
    case OI_CWIDTH: /* W235 */
        if (g_cfg.cockpit_width <= 0) { ov_wkey(o, cap, "ovl.v_orig"); }
        else { _snwprintf_s(o, cap, _TRUNCATE, L"+%d %%", g_cfg.cockpit_width); }
        break;
    case OI_LABEL: { /* W153: "*" bei Abweichung vom Startwert (Neustart) */
        char nb[64];
        _snprintf_s(nb, sizeof nb, _TRUNCATE, "%s", LT(g_cfg.hud_label_avoid ? "ovl.v_avoid" : "ovl.v_orig"));
        ov_wu8(o, cap, nb);
        break;
    }
    default: break;
    }
}

/* Panel-Groesse in Zielpixeln (Faktor aus der 4:3-Box) */
#define OV_TABH 13.0f /* W188: Tab-Zeile der Einstellungen */
static int g_rel_rows_y, g_rel_rowh, g_rel_nrows, g_rel_valx, g_rel_tab_y0, g_rel_tab_y1, g_rel_tab_x[OV_NPAGES + 1];
static int g_rel_side_h, g_rel_rows_x0, g_rel_head; /* W291: Seitenleiste, Listenbeginn, Kopfhoehe */

/* W188: Textzeilen ueber den Auswahlzeilen je Menue-Bildschirm */
#define OV_LINES 10 /* W938: max. Textzeilen eines Menue-Bildschirms (Beta-Hinweis) */
static int ov_scr_lines(void)
{
    switch (g_ov_scr) {
    case SC_MENU: return krnl_savelock_active() ? 1 : 0; /* W190: Hinweis "Spielstaende geschuetzt" */
    case SC_QUIT: return 1;
    case SC_GAMEQ: return 2; /* W590 */
    case SC_QUICK: return 3; /* W590 */
    case SC_PAUSED: return 1;
    case SC_FBKIND: return 2;
    case SC_FBTEXT: return 3;
    case SC_FBREVIEW: return 8;
    case SC_WELCOME: return OV_LINES; /* W222: mit zwei Leerzeilen; W938: + Wipe-Hinweis */
    default: return 0;
    }
}

/* W291: Masse der Einstellungen (Einheiten der 540er-Box) */
#define OV_SET_W 380.0f
#define OV_SIDE_W 112.0f
#define OV_SIDE_H 13.0f
/* Zeilen einer Gruppe mit aufgeklappten Feinreglern (inkl. Aktionen) */
static int ov_grp_rows_max(int g)
{
    const ov_grp_t *gp = &kOvGrp[g];
    int k, n = 0, na = 0;
    for (k = 0; k < gp->nadv; k++) { na += ov_row_avail(gp->adv[k]); } /* W296: unabhaengig von "Fade out" (nach oben geholt) */
    for (k = 0; k < gp->nmain; k++) { n += ov_row_avail(gp->main[k]); }
    if (OV_GRP_SIMPLE(g)) { return n + na + gp->reset; } /* W633: schlank ohne "Erweitert"/Speichern (Verlauf nach oben geholt) */
    return n + (na ? 1 + na : 0) + gp->reset + (ov_simple() ? 0 : 1); /* W633: schlank (VR) ohne "Als Standard speichern" */
}

static int ov_set_body_h(void)
{
    int g, m = 0, rows, side = (OG_NADV + (g_sba_loc ? 0 : 1)) * S(OV_SIDE_H); /* W666: + Extras (SB) */
    if (ov_simple()) { /* W633: schlank nur so hoch wie die sichtbaren Gruppen (fest je Sitzung bis auf VR) */
        int nv = 0;
        for (g = 0; g < OG_N; g++) {
            if (!ov_grp_vis(g)) { continue; }
            nv++;
            if (ov_grp_rows_max(g) > m) { m = ov_grp_rows_max(g); }
        }
        rows = m * S(12.5f);
        side = nv * S(OV_SIDE_H);
        return rows > side ? rows : side;
    }
    for (g = 0; g < OG_NADV; g++) { if (ov_grp_rows_max(g) > m) { m = ov_grp_rows_max(g); } }
    if (ov_grp_rows_max(OG_EXTRAS) > m) { m = ov_grp_rows_max(OG_EXTRAS); } /* W666 */
    rows = m * S(12.5f);
    return rows > side ? rows : side;
}

static void ov_bt_layout(unsigned *w, unsigned *h); /* W715 */
static void ov_layout(unsigned boxh, unsigned *w, unsigned *h)
{
    g_ovf = (float)boxh / 540.0f;
    if (g_ovf < 1.0f) { g_ovf = 1.0f; }
    if (g_ov_scr == SC_PHOTO) { /* W195: Foto-Panel (Kopf, Tab-Zeile, 7 Zeilen, 4 Fusszeilen) */
        int nr = PH_NR0 > PH_NR1 ? PH_NR0 : PH_NR1;
        *w = (unsigned)S(272.0f);
        *h = (unsigned)(S(20.0f) + S(3.0f) + S(OV_TABH) + S(4.0f) + nr * S(12.5f) + S(6.0f) + 4 * S(11.0f) + S(6.0f));
        return;
    }
    if (g_ov_scr == SC_BOTS) { /* W715: kompaktes Bot-Panel (gleicher Rahmen in allen Stilen) */
        ov_bt_layout(w, h);
        return;
    }
    if (g_ov_scr != SC_SET && OVS_TH->authentic) { /* W612: Aufbau der Spielmenues (overlay_authentic.c) */
        ovs_au_menu_size(g_ovf, ov_scr_lines(), ov_scr_rows(),
                         OV_WIDE(g_ov_scr), w, h);
        return;
    }
    if (g_ov_scr != SC_SET) { /* W188: Menue-Bildschirme */
        int nl = ov_scr_lines();
        *w = (unsigned)S((OV_WIDE(g_ov_scr)) ? 300.0f : 210.0f); /* W222: Hinweis breit; W590 */
        *h = (unsigned)(S(20.0f) + S(5.0f) + nl * S(11.0f) + (nl ? S(5.0f) : 0) + ov_scr_rows() * S(12.5f) + S(6.0f) +
                        2 * S(11.0f) + S(6.0f));
        return;
    }
    /* W291: Seitenleiste + Zeilen; Hoehe fest fuer die laengste aufgeklappte Gruppe (kein Springen beim Aufklappen) */
    *w = (unsigned)S(OV_SET_W);
    *h = (unsigned)(S(20.0f) + S(3.0f) + ov_set_body_h() + S(6.0f) + 3 * S(11.0f) + S(6.0f));
    if (g_cfg.sbc_usb) {
        *h += (unsigned)S(11.0f); /* W128: Zeile "Controller: ..." (nur sbc_usb=1) */
    }
}

static int ov_gdi_size(unsigned w, unsigned h)
{
    if (!ovs_canvas_size(&ov_cv, w, h)) { return 0; }
    if (!ov_font_px) { ovs_canvas_font(&ov_cv, OVS_FACE_MENU, FW_NORMAL, S(OVS_FS_MENU)); } /* W564: Schrift des Skins */
    return 1;
}

/* Rahmen + Eckwinkel (HUD-Klammern) + Kopfzeile - gemeinsam fuer alle Bildschirme (W188) */
static int ov_frame_head(int W, int H, const wchar_t *title, const wchar_t *tag)
{
    return ovs_frame(ov_dc, g_ovf, W, H, ov_font_px, &OVS_FRAME_MENU, title, tag); /* W461: gemeinsamer Rahmen */
}

/* W222: Tastenname einer Belegung fuer den Alpha-Hinweis (0 = nicht belegt) */
static void ov_vk_wname(int vk, wchar_t *o, size_t cap)
{
    UINT sc;
    if (vk <= 0) { wcscpy_s(o, cap, L"--"); return; }
    if (vk >= VK_F1 && vk <= VK_F24) { _snwprintf_s(o, cap, _TRUNCATE, L"F%d", vk - VK_F1 + 1); return; }
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { _snwprintf_s(o, cap, _TRUNCATE, L"%c", vk); return; }
    if (vk == VK_ESCAPE) { wcscpy_s(o, cap, L"Esc"); return; }
    sc = MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC);
    if (!sc || GetKeyNameTextW((LONG)(sc << 16), o, (int)cap) <= 0) { _snwprintf_s(o, cap, _TRUNCATE, L"0x%02X", vk); }
}

/* W222: Build-Datum von sb_emu.dll (PE-Zeitstempel, wie das Feedback-Paket) */
static void ov_build_date(char *o, size_t cap)
{
    HMODULE m = GetModuleHandleA("sb_emu.dll");
    strcpy_s(o, cap, "?");
    if (m) {
        const IMAGE_DOS_HEADER *dh = (const IMAGE_DOS_HEADER *)m;
        const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)((const char *)m + dh->e_lfanew);
        time_t t = (time_t)nt->FileHeader.TimeDateStamp;
        struct tm g;
        if (gmtime_s(&g, &t) == 0) { _snprintf_s(o, cap, _TRUNCATE, "%04d-%02d-%02d", g.tm_year + 1900, g.tm_mon + 1, g.tm_mday); }
    }
}

/* W188: Menue-Bildschirme (Spielmenue, Beenden?, Pause, Feedback) im Look der Einstellungen */
static void ov_paint_menu(void)
{
    int W = (int)ov_bw, H = (int)ov_bh, rowh = S(12.5f), pad = S(6.0f), b = S(1.0f), y, k, nl = ov_scr_lines();
    int nr = ov_scr_rows();
    wchar_t title[32], tag[48], ln[OV_LINES][128], lb[64], vb[64], hint[96], rst[8]; /* W222: Beta-Hinweis (W938: 10 Zeilen) */
    COLORREF lc[OV_LINES];
    static const char *const rk[][MI_N] = {
        { NULL },
        { "ovl.m_continue", "ovl.m_settings", "ovl.m_photo", "ovl.m_feedback", "ovl.m_quit" },
        { "ovl.q_no", "ovl.q_yes" },
        { "ovl.m_continue", "ovl.p_menu" },
        { "ovl.fb_bug", "ovl.fb_idea", "ovl.fb_back" },
        { "ovl.fb_create" },
        { "ovl.fb_open", "ovl.fb_folder", "ovl.fb_done", "ovl.clip_record", "ovl.clip_remove" },
        { NULL }, /* SC_PHOTO: eigenes Panel */
        { "ovl.m_continue" }, /* W222 SC_WELCOME */
        { "ovl.q_no", "ovl.qk_ret_yes" }, /* W590 SC_GAMEQ */
        { "ovl.qk_training", "ovl.qk_mission1", "ovl.qk_back" }, /* W590 SC_QUICK */
        { NULL }, /* W668 SC_BOTS: eigenes Panel (W715 ov_paint_bots) */
    };
    tag[0] = 0;
    for (k = 0; k < OV_LINES; k++) { ln[k][0] = 0; lc[k] = OV_C_TXT; }
    wcscpy_s(title, 32, OV_IS_FB(g_ov_scr) ? L"\x25A0 FEEDBACK" : L"\x25A0 SYS-MENU");
    switch (g_ov_scr) {
    case SC_WELCOME: { /* W222 ALPHA-WELCOME: Dank, Feedback-Tasten (echte Belegung), GitHub-Hinweis */
        char nb[160], bd[16];
        wchar_t kn[24], ds[96];
        static const char *const dk[3] = { "ovl.w_k_shot", "ovl.w_k_clip", "ovl.w_k_menu" };
        int j;
        if (g_ov_notice_on) { /* W254: Hinweis (z. B. Replay-Start) im selben Bildschirm */
            wcscpy_s(title, 32, L"\x25A0 ");
            ov_wkey(title + 2, 30, g_ov_notice_tkey); /* W272: Titel je Hinweis (Standard Replay-Start) */
            ov_wkey(tag, 48, g_ov_notice_gkey);
            for (j = 0; j < 6; j++) { ov_wu8(ln[j], 128, g_ov_notice[j]); }
            lc[0] = OVS_C_TITLE;
            ov_wkey(hint, 96, "ovl.hint_welcome");
            break;
        }
        wcscpy_s(title, 32, L"\x25A0 ");
        ov_wkey(title + 2, 30, "ovl.w_title");
        if (sb_version_str()[0]) { /* PO: echte Release-Version (W219 SB_VERSION) statt Build-Datum */
            _snprintf_s(nb, sizeof nb, _TRUNCATE, LT("ovl.w_version"), sb_version_str());
        } else {
            ov_build_date(bd, sizeof bd);
            _snprintf_s(nb, sizeof nb, _TRUNCATE, LT("ovl.w_build"), bd);
        }
        ov_wu8(tag, 48, nb);
        ov_wkey(ln[0], 128, "ovl.w_thanks");
        lc[0] = OVS_C_TITLE;
        ov_wkey(ln[1], 128, "ovl.w_break");
        ov_wkey(ln[2], 128, "ovl.w_wipe"); /* W938: Beta - bis 1.0 koennen Kampagne/Online-Daten zurueckgesetzt werden */
        lc[2] = OVS_C_TITLE;
        for (j = 0; j < 3; j++) {
            ov_vk_wname(j == 2 ? VK_ESCAPE : (int)g_fb_vk[j][0], kn, 24);
            ov_wkey(ds, 96, dk[j]);
            _snwprintf_s(ln[4 + j], 128, _TRUNCATE, L"%-5s %s", kn, ds);
        }
        ov_wkey(ln[8], 128, "ovl.w_reports");
        ov_wkey(ln[9], 128, "ovl.w_helps");
        lc[9] = OV_C_DIM;
        ov_wkey(hint, 96, "ovl.hint_welcome");
        break;
    }
    case SC_MENU:
        if (sb_pause_requested()) { ov_wkey(tag, 48, "ovl.hdr_paused"); }
        else if (g_pn_net) { ov_wkey(tag, 48, "ovl.hdr_netrun"); } /* W357: Netzspiel laeuft weiter */
        if (krnl_savelock_active()) { /* W190 SAVE-LOCK: sichtbarer Hinweis, solange der Schutz aktiv ist */
            ov_wkey(ln[0], 128, "ovl.sl_note");
            lc[0] = OVS_C_TITLE;
        }
        ov_wkey(hint, 96, "ovl.hint_menu");
        break;
    case SC_QUIT:
        ov_wkey(ln[0], 128, "ovl.q_quit");
        ov_wkey(hint, 96, "ovl.hint_quit");
        break;
    case SC_GAMEQ: /* W590 */
        ov_wkey(ln[0], 128, "ovl.qk_ret_q");
        ov_wkey(ln[1], 128, "ovl.qk_ret_info");
        lc[1] = OV_C_DIM;
        ov_wkey(hint, 96, "ovl.hint_quit");
        break;
    case SC_QUICK: /* W590: Warnung + Zustand des letzten Platzes */
        ov_wkey(tag, 48, "ovl.qk_tag");
        ov_wkey(ln[0], 128, "ovl.qk_info");
        ov_wkey(ln[1], 128, "ovl.qk_warn");
        lc[1] = OVS_C_TITLE;
        ov_wkey(ln[2], 128, sb_quick_last_slot_used() ? "ovl.qk_slot_used" : "ovl.qk_slot_empty");
        lc[2] = OV_C_DIM;
        ov_wkey(hint, 96, "ovl.hint_quit");
        break;
    case SC_PAUSED:
        ov_wkey(tag, 48, "ovl.hdr_paused");
        ov_wkey(ln[0], 128, "ovl.p_info");
        lc[0] = OV_C_DIM;
        ov_wkey(hint, 96, "ovl.hint_paused");
        break;
    case SC_FBKIND:
        ov_wkey(ln[0], 128, "ovl.fb_kind_q");
        ov_wkey(ln[1], 128, "ovl.fb_nosend");
        if (g_fb_hot && g_fb_have) {
            if (g_fb_pkg.clip > 0) {
                char nb[160];
                _snprintf_s(nb, sizeof nb, _TRUNCATE, LT(g_fb_pkg.clip == 1 ? "ovl.clip_attached" : "ovl.clip_jpg"),
                            (double)g_fb_pkg.clip_bytes / 1000000.0);
                ov_wu8(ln[1], 128, nb);
            } else {
                ov_wkey(ln[1], 128, g_fb_pkg.clip < 0 ? (sb_clip_lowmem() ? "ovl.clip_lowmem" : "ovl.clip_fail") :
                        g_fb_pkg.shot_ok ? "ovl.fb_c_shot" : "ovl.fb_c_noshot");
            }
        }
        lc[1] = OV_C_DIM;
        ov_wkey(hint, 96, "ovl.hint_back");
        break;
    case SC_FBTEXT: {
        size_t L = (size_t)g_fb_len, maxc = 44;
        ov_wkey(tag, 48, g_fb_kind ? "ovl.fb_idea" : "ovl.fb_bug");
        ov_wkey(ln[0], 128, "ovl.fb_text_q");
        lc[0] = OV_C_DIM;
        {
            int start = L > maxc ? L - maxc : 0;
            if (g_fb_text[start] >= 0xDC00 && g_fb_text[start] <= 0xDFFF) { ++start; }
            _snwprintf_s(ln[1], 128, _TRUNCATE, L"> %s_", g_fb_text + start);
        }
        _snwprintf_s(ln[2], 128, _TRUNCATE, L"%d/160", g_fb_len);
        lc[2] = OV_C_DIM;
        ov_wkey(hint, 96, "ovl.hint_text");
        break;
    }
    case SC_FBREVIEW: {
        char nb[160];
        size_t dl = strlen(g_fb_pkg.dir_show);
        ov_wkey(tag, 48, g_fb_pkg.kind ? "ovl.fb_idea" : "ovl.fb_bug");
        ov_wkey(ln[0], 128, "ovl.fb_created");
        _snprintf_s(nb, sizeof nb, _TRUNCATE, "%s%s", dl > 46 ? "..." : "", g_fb_pkg.dir_show + (dl > 46 ? dl - 43 : 0));
        ov_wu8(ln[1], 128, nb);
        lc[1] = OV_C_DIM;
        ov_wkey(ln[2], 128, g_fb_pkg.shot_ok ? "ovl.fb_c_shot" : "ovl.fb_c_noshot");
        _snprintf_s(nb, sizeof nb, _TRUNCATE, LT("ovl.fb_c_log"), g_fb_pkg.log_lines);
        ov_wu8(ln[3], 128, nb);
        ov_wkey(ln[4], 128, "ovl.fb_c_info");
        ov_wkey(ln[5], 128, "ovl.fb_c_text");
        ov_wkey(ln[6], 128, "ovl.fb_c_not");
        lc[6] = OV_C_DIM;
        if (g_fb_pkg.clip > 0) {
            _snprintf_s(nb, sizeof nb, _TRUNCATE, LT(g_fb_pkg.clip == 1 ? "ovl.clip_attached" : "ovl.clip_jpg"),
                        (double)g_fb_pkg.clip_bytes / 1000000.0);
            ov_wu8(ln[7], 128, nb);
        } else { ov_wkey(ln[7], 128, g_fb_pkg.clip < 0 ? (sb_clip_lowmem() ? "ovl.clip_lowmem" : "ovl.clip_fail") : "ovl.clip_none"); }
        ov_wkey(hint, 96, "ovl.hint_back");
        break;
    }
    default:
        hint[0] = 0;
        break;
    }
    if (OVS_TH->authentic) { /* W612 SKIN-AUTHENTIC: gleicher Inhalt im Aufbau der Spielmenues */
        static wchar_t rl[OV_MROWS][64], rv[OV_MROWS][64]; /* W668: 8 -> 12 Zeilen (Bot-Liste: 9 Bots + Hinzufuegen + Zurueck) */
        const wchar_t *lp[OV_LINES], *rp[OV_MROWS], *vp[OV_MROWS];
        wchar_t h1[48], h2[48];
        int dz[OV_MROWS], ry = 0, rh = 1;
        ovs_au_menu_t am;
        memset(&am, 0, sizeof am);
        for (k = 0; k < nl && k < OV_LINES; k++) { lp[k] = ln[k]; }
        for (k = 0; k < nr && k < OV_MROWS; k++) {
            int mi = g_ov_scr == SC_MENU ? ov_mi_at(k) : k;
            dz[k] = g_ov_scr == SC_MENU && mi == MI_PHOTO && !ov_photo_allowed();
            rv[k][0] = 0;
            { ov_wkey(rl[k], 64, mi == MI_GAME ? (g_ov_mgame == SBQ_CTX_RETURN ? "ovl.m_return" : "ovl.m_quick") : mi == MI_BOTS ? "ovl.m_bots" : rk[g_ov_scr][mi]); }
            if (dz[k]) { ov_wkey(rv[k], 64, g_cfg.vr_enable ? "ovl.ph_m_vr" : "ovl.v_off"); }
            else if (g_ov_scr == SC_MENU && mi == MI_PHOTO) { ov_key_label(g_ov_photo_vk, g_ov_photo_mod, rv[k], 64); }
            else if (g_ov_scr == SC_MENU && mi == MI_BOTS) { ov_key_label(g_bt_vk, g_bt_mod, rv[k], 64); } /* W668: Taste */
            rp[k] = rl[k];
            vp[k] = rv[k];
        }
        ov_wkey(h1, 48, OVS_TH->authentic == 1 ? "ovl.au_sb_back" : "ovl.au_back");
        ov_wkey(h2, 48, OVS_TH->authentic == 1 ? "ovl.au_sb_ok" : "ovl.au_select");
        am.title = title;
        am.tag = tag;
        am.nl = nl < OV_LINES ? nl : OV_LINES;
        am.ln = lp;
        am.lc = lc;
        am.input_line = g_ov_scr == SC_FBTEXT ? 1 : -1;
        am.nr = nr < OV_MROWS ? nr : OV_MROWS;
        am.row = rp;
        am.val = vp;
        am.dis = dz;
        am.sel = g_ov_msel;
        am.help1 = h1;
        am.help2 = h2;
        am.foot = g_ov_status[0] ? g_ov_status : hint;
        am.wide = OV_WIDE(g_ov_scr);
        ovs_au_menu_paint(ov_dc, g_ovf, W, H, &am, &ry, &rh);
        g_rel_rows_y = ry;
        g_rel_rowh = rh;
        g_rel_nrows = am.nr;
        g_rel_valx = W;
        GdiFlush();
        ovs_finish(ov_bits, ov_bw, ov_bh, g_ovf);
        return;
    }
    y = ov_frame_head(W, H, title, tag) + S(5.0f);
    for (k = 0; k < nl; k++) {
        if (g_ov_scr == SC_FBTEXT && k == 1) { /* Eingabefeld */
            ov_fill(pad, y - S(1.0f), W - pad, y + S(11.0f), OV_C_SEL);
            ov_fill(pad, y + S(11.0f) - b, W - pad, y + S(11.0f), OVS_C_MARK);
        }
        ov_text(pad + S(2.0f), y, ln[k], lc[k], 0);
        y += S(11.0f);
    }
    if (nl) { y += S(5.0f); }
    g_rel_rows_y = y;
    g_rel_rowh = rowh;
    g_rel_nrows = nr;
    g_rel_valx = W;
    for (k = 0; k < nr; k++) {
        int mi = g_ov_scr == SC_MENU ? ov_mi_at(k) : k; /* W590: Zeile -> Eintrag */
        int sel = k == g_ov_msel, dis = g_ov_scr == SC_MENU && mi == MI_PHOTO && !ov_photo_allowed(); /* W195 */
        int yt = y + (rowh - ov_font_px) / 2 - S(0.5f);
        if (sel) {
            ov_fill(b + S(2.0f), y, W - b - S(2.0f), y + rowh, OV_C_SEL);
            ov_fill(b + S(2.0f), y, b + S(4.0f), y + rowh, OVS_C_MARK);
        }
        vb[0] = 0;
        { ov_wkey(lb, 64, mi == MI_GAME ? (g_ov_mgame == SBQ_CTX_RETURN ? "ovl.m_return" : "ovl.m_quick") : mi == MI_BOTS ? "ovl.m_bots" : rk[g_ov_scr][mi]); }
        ov_text(pad + S(6.0f), yt, lb, dis ? OV_C_DIM : (sel ? OVS_C_SELTXT : OV_C_TXT), 0);
        if (vb[0]) { /* W668: Wert der Bot-Zeile */
            ov_text(W - pad - S(12.0f), yt, vb, sel ? OVS_C_SELTXT : OV_C_DIM, 1);
            if (sel) { ov_text(W - pad - S(2.0f), yt, OVS_AR_L, OVS_C_MARK, 1); }
        } else if (dis) { /* W195: Fotomodus ausgegraut (VR bzw. photo_mode=0) */
            ov_wkey(vb, 64, g_cfg.vr_enable ? "ovl.ph_m_vr" : "ovl.v_off");
            ov_text(W - pad - S(2.0f), yt, vb, OV_C_DIM, 1);
        } else if (g_ov_scr == SC_MENU && mi == MI_PHOTO && !sel && (ov_key_label(g_ov_photo_vk, g_ov_photo_mod, vb, 64), vb[0])) {
            ov_text(W - pad - S(2.0f), yt, vb, OV_C_DIM, 1); /* W195: Taste (W290: Shift+F12) */
        } else if (sel) {
            ov_text(W - pad - S(2.0f), yt, OVS_AR_L, OVS_C_MARK, 1); /* W564: Pfeil des Skins */
        }
        y += rowh;
    }
    y += S(3.0f);
    ov_fill(pad, y, W - pad, y + b, OV_C_LINE);
    y += S(3.0f);
    ov_text(pad + S(2.0f), y, hint, OV_C_DIM, 0);
    y += S(11.0f);
    rst[0] = 0;
    ov_text(pad + S(2.0f), y, g_ov_status[0] ? g_ov_status : rst, OV_C_TXT, 0);
    GdiFlush();
    ovs_finish(ov_bits, ov_bw, ov_bh, g_ovf);
}

/* W715 BOT-OVERLAY-UX: Masse des Bot-Panels (Einheiten der 540er-Box) */
#define OV_BT_W 228.0f   /* passt links neben die Spielerliste der Session-Lobby (x 6..234 von 640) */
#define OV_BT_ROWH 13.0f
static int ov_bt_rowh(void) { return S(OV_BT_ROWH); }

/* Text bis zur Breite maxw, sonst gekuerzt mit "..." (right = rechtsbuendig an x) */
static void ov_text_fit(int x, int y, const wchar_t *s, COLORREF c, int maxw, int right)
{
    wchar_t b[128];
    SIZE sz;
    int n = (int)wcslen(s);
    if (maxw <= 0) { return; }
    if (GetTextExtentPoint32W(ov_dc, s, n, &sz) && sz.cx <= maxw) { ov_text(x, y, s, c, right); return; }
    if (n > 120) { n = 120; }
    while (n > 0) {
        wmemcpy(b, s, (size_t)n);
        b[n] = L'\x2026';
        b[n + 1] = 0;
        if (GetTextExtentPoint32W(ov_dc, b, n + 1, &sz) && sz.cx <= maxw) { break; }
        n--;
    }
    if (n <= 0) { wcscpy_s(b, 128, L"\x2026"); }
    ov_text(x, y, b, c, right);
}

/* Breite eines Symbols (Symbolschrift) bzw. seines Ersatztexts - wie ov_icon_mark zeichnet */
static int ov_icon_w(const wchar_t *glyph, const wchar_t *alt)
{
    HFONT fi = ov_exp_font();
    SIZE sz = { 0, 0 };
    if (fi) {
        HFONT o = (HFONT)SelectObject(ov_dc, fi);
        GetTextExtentPoint32W(ov_dc, glyph, 1, &sz);
        SelectObject(ov_dc, o);
    } else {
        GetTextExtentPoint32W(ov_dc, alt, (int)wcslen(alt), &sz);
    }
    return sz.cx;
}

/* Symbol (Segoe Fluent/MDL2) mittig in die Zone x0..x1 */
static void ov_bt_icon(int x0, int x1, int y, const wchar_t *glyph, const wchar_t *alt, COLORREF c)
{
    HFONT fi = ov_exp_font();
    SIZE sz = { 0, 0 };
    if (fi) {
        HFONT o = (HFONT)SelectObject(ov_dc, fi);
        GetTextExtentPoint32W(ov_dc, glyph, 1, &sz);
        ov_text(x0 + (x1 - x0 - sz.cx) / 2, y + (ov_font_px - sz.cy) / 2, glyph, c, 0);
        SelectObject(ov_dc, o);
    } else {
        GetTextExtentPoint32W(ov_dc, alt, (int)wcslen(alt), &sz);
        ov_text(x0 + (x1 - x0 - sz.cx) / 2, y, alt, c, 0);
    }
}
#define OV_GL_GEAR L"\xE713"  /* Settings */
#define OV_GL_DEL L"\xE711"   /* Cancel */
#define OV_GL_ADD L"\xE710"   /* Add */
#define OV_C_BT_ENEMY RGB(226, 92, 72) /* Seitenstreifen (dezent, wie die Lobby-Seiten) */
#define OV_C_BT_ALLY RGB(86, 150, 236)

static void ov_bt_layout(unsigned *w, unsigned *h)
{
    ov_bt_view v;
    ov_bt_view_get(&v);
    *w = (unsigned)S(OV_BT_W);
    *h = (unsigned)(S(20.0f) + S(4.0f) + v.n * ov_bt_rowh() + S(4.0f) + 2 * S(11.0f) + S(6.0f));
}

/* Hilfezeile zur gewaehlten Zeile (einzeilig) */
static void ov_bt_help(const ov_bt_view *v, const lbp_row *rw, wchar_t *o, int cap)
{
    const char *k = "ovl.bt_h_close";
    if (!rw) { o[0] = 0; return; }
    switch (rw->kind) {
    case LBP_R_HEAD: k = v->edit ? "ovl.bt_h_head" : "ovl.bt_h_view"; break;
    case LBP_R_BOT: k = v->edit ? "ovl.bt_h_bot" : "ovl.bt_h_view"; break;
    case LBP_R_SUB:
        if (rw->sub == LBP_S_PRESET && v->r.b[rw->bot].vt == LBR_VT_SINGLE) { /* Waffen des Presets */
            char b[128];
            lbr_preset_label(&v->r.b[rw->bot], sb_lang, 1, b, (int)sizeof b);
            ov_wu8(o, (size_t)cap, b);
            return;
        }
        k = rw->sub == LBP_S_REMOVE ? "ovl.bt_h_remove" : v->edit ? "ovl.bt_h_sub" : "ovl.bt_h_view";
        break;
    case LBP_R_ADD: k = "ovl.bt_h_add"; break;
    case LBP_R_FILL: k = v->br ? "ovl.bt_h_fill_br" : "ovl.bt_h_fill"; break;
    case LBP_R_CLEAR: k = "ovl.bt_h_clear"; break;
    default: break;
    }
    ov_wkey(o, (size_t)cap, k);
}

static void ov_paint_bots(void)
{
    ov_bt_view v;
    int W = (int)ov_bw, H = (int)ov_bh, rowh = ov_bt_rowh(), pad = S(6.0f), b = S(1.0f), y, k, ty;
    int iz = S(14.0f), x_del, x_gear, x_val, cnt[2] = { 0, 0 }, hum[2] = { 0, 0 };
    wchar_t title[32], tag[48], lb[96], vb[96], hint[160];
    ov_bt_view_get(&v);
    if (g_ov_msel >= v.n) { g_ov_msel = v.n - 1; }
    x_del = W - pad - iz;
    x_gear = x_del - iz;
    x_val = S(82.0f);
    g_rel_bt_z1 = x_gear;
    g_rel_bt_z2 = x_del;
    g_rel_bt_val = x_val;
    for (k = 0; k < v.r.n; k++) { cnt[v.vside[k] & 1]++; }
    hum[1] = v.flip ? v.he : v.ha; /* Menschen aus eigener Sicht */
    hum[0] = v.flip ? v.ha : v.he;
    wcscpy_s(title, 32, L"\x25A0 BOTS");
    ov_wkey(tag, 48, loc_botui_tag_key()); /* W864: SYSTEM LINK / XBOX LIVE / CAMPAIGN */
    y = ov_frame_head(W, H, title, tag);
    y += S(4.0f);
    g_rel_rows_y = y;
    g_rel_rowh = rowh;
    g_rel_nrows = v.n;
    g_rel_valx = x_val;
    for (k = 0; k < v.n; k++) {
        const lbp_row *rw = &v.row[k];
        int sel = k == g_ov_msel, x0 = b + S(2.0f), x1 = W - b - S(2.0f);
        COLORREF ct = sel ? OVS_C_SELTXT : OV_C_TXT, cd = sel ? OVS_C_SELTXT : OV_C_DIM;
        ty = y + (rowh - ov_font_px) / 2 - S(0.5f);
        if (rw->kind == LBP_R_HEAD || rw->kind == LBP_R_ADD) { /* Trennlinie ueber Gruppen und Aktionen */
            if (k > 0) { ov_fill(pad, y, W - pad, y + b, OV_C_LINE); }
        }
        if (sel) {
            if (OVS_TH->authentic == 2) { ovs_au_sel(ov_dc, g_ovf, x0, y + b, x1, y + rowh); }
            else {
                ov_fill(x0, y + b, x1, y + rowh, OV_C_SEL);
                ov_fill(x0, y + b, x0 + S(2.0f), y + rowh, OVS_C_MARK);
            }
        }
        switch (rw->kind) {
        case LBP_R_HEAD: { /* "GEGNER 3/5  [+]" */
            int side = rw->bot & 1;
            char nb[96];
            ov_wkey(lb, 96, v.br ? "ovl.bt_g_br" : side ? "ovl.bt_g_ally" : "ovl.bt_g_enemy");
            ov_text(pad + S(4.0f), ty, lb, sel ? OVS_C_SELTXT : OVS_C_TITLE, 0);
            if (v.fresh && v.br) { _snprintf_s(nb, sizeof nb, _TRUNCATE, "%d/10", cnt[0] + cnt[1] + v.ha + v.he); }
            else if (v.fresh) { _snprintf_s(nb, sizeof nb, _TRUNCATE, "%d/%d", cnt[side] + hum[side], LBR_SIDE_CAP); }
            else { _snprintf_s(nb, sizeof nb, _TRUNCATE, "%d", v.br ? cnt[0] + cnt[1] : cnt[side]); }
            ov_wu8(vb, 96, nb);
            ov_text(x_gear - S(4.0f), ty, vb, cd, 1);
            if (v.edit) { /* volle Seite: + gedimmt */
                int full = v.fresh && lbr_free(&v.r, v.ha, v.he, v.br, v.br ? LBR_SIDE_ENEMY : side ? LBR_SIDE_ALLY : LBR_SIDE_ENEMY) <= 0;
                ov_bt_icon(x_gear, x_del + iz, ty, OV_GL_ADD, L"+", full ? OV_C_LINE : sel && g_bt_hot == BTZ_GEAR ? OVS_C_MARK : cd);
            }
            break;
        }
        case LBP_R_BOT: { /* Seitenstreifen, "Veteran · Gen 2", Zahnrad, Entfernen */
            const lbr_bot *e = &v.r.b[rw->bot];
            char nb[128], vl[64];
            int open = g_bt_exp == rw->bot, xe = v.edit ? x_gear : x_del + iz;
            ov_fill(pad + S(2.0f), y + S(3.0f), pad + S(4.5f), y + rowh - S(2.0f), (v.vside[rw->bot] && !v.br) ? OV_C_BT_ALLY : OV_C_BT_ENEMY);
            lbr_vt_label(e, sb_lang, vl, (int)sizeof vl);
            _snprintf_s(nb, sizeof nb, _TRUNCATE, "%s \xC2\xB7 %s", LT(lbr_skill_key(e->skill)), vl);
            ov_wu8(lb, 96, nb);
            ov_text_fit(pad + S(8.0f), ty, lb, ct, xe - pad - S(10.0f), 0);
            ov_bt_icon(x_gear, x_del, ty, OV_GL_GEAR, L"...", open || (sel && g_bt_hot == BTZ_GEAR) ? OVS_C_MARK : cd);
            if (v.edit) { ov_bt_icon(x_del, x_del + iz, ty, OV_GL_DEL, L"x", sel && g_bt_hot == BTZ_DEL ? OVS_C_MARK : cd); }
            break;
        }
        case LBP_R_SUB: { /* eingerueckt: Bezeichnung links, Wert rechts mit Pfeilen */
            static const char *const lk[LBP_S_N] = { "ovl.bt_l_side", "ovl.bt_l_sk", "ovl.bt_l_vt", "ovl.bt_l_one", "ovl.bt_l_ld",
                                                     "ovl.bt_remove" };
            const lbr_bot *e = &v.r.b[rw->bot];
            char nb[128];
            int dis = rw->sub == LBP_S_PRESET && e->vt != LBR_VT_SINGLE, xi = pad + S(12.0f);
            ov_fill(pad + S(2.0f), y, pad + S(4.5f), y + rowh, OV_C_LINE); /* Fuehrungslinie des aufgeklappten Bots */
            ov_wkey(lb, 96, lk[rw->sub]);
            if (rw->sub == LBP_S_REMOVE) {
                ov_bt_icon(xi - S(2.0f), xi + S(10.0f), ty, OV_GL_DEL, L"x", sel ? OVS_C_SELTXT : OVS_C_WARN);
                ov_text(xi + S(12.0f), ty, lb, sel ? OVS_C_SELTXT : OVS_C_WARN, 0);
                break;
            }
            ov_text_fit(xi, ty, lb, dis ? OV_C_DIM : ct, x_val - xi - S(2.0f), 0);
            nb[0] = 0;
            switch (rw->sub) {
            case LBP_S_SIDE: strcpy_s(nb, sizeof nb, LT(lbr_side_key(loc_rule_bots_view_side(e->side, v.flip, v.br)))); break;
            case LBP_S_SKILL: strcpy_s(nb, sizeof nb, LT(lbr_skill_key(e->skill))); break;
            case LBP_S_VT: strcpy_s(nb, sizeof nb, LT(lbr_vt_key(e->vt == LBR_VT_SINGLE ? LBR_VT_SINGLE : e->vt))); break;
            case LBP_S_ONE:
                if (e->vt != LBR_VT_SINGLE) { strcpy_s(nb, sizeof nb, LT("ovl.bt_one_off")); }
                else { lbr_vt_label(e, sb_lang, nb, (int)sizeof nb); }
                break;
            case LBP_S_PRESET: lbr_preset_label(e, sb_lang, 0, nb, (int)sizeof nb); break;
            default: break;
            }
            ov_wu8(vb, 96, nb);
            if (sel && v.edit && !dis) {
                ov_text(x_val, ty, OVS_AR_L, g_bt_hot == BTZ_VLEFT ? OVS_C_MARK : cd, 0);
                ov_text(W - pad - S(2.0f), ty, OVS_AR_R, g_bt_hot == BTZ_VRIGHT ? OVS_C_MARK : cd, 1);
            }
            ov_text_fit(W - pad - S(12.0f), ty, vb, dis ? OV_C_DIM : (sel ? OVS_C_SELTXT : OV_C_DIM), W - pad - S(12.0f) - x_val - S(10.0f), 1);
            break;
        }
        case LBP_R_ADD: { /* alles voll: gedimmt */
            int full = v.fresh && lbr_free(&v.r, v.ha, v.he, v.br, LBR_SIDE_ENEMY) <= 0 &&
                       (v.br || lbr_free(&v.r, v.ha, v.he, v.br, LBR_SIDE_ALLY) <= 0);
            ov_bt_icon(pad + S(2.0f), pad + S(14.0f), ty, OV_GL_ADD, L"+", full ? OV_C_DIM : sel ? OVS_C_MARK : ct);
            ov_wkey(lb, 96, "ovl.bt_add");
            ov_text(pad + S(16.0f), ty, lb, full ? OV_C_DIM : ct, 0);
            ov_bt_icon(x_gear, x_del + iz, ty, OV_GL_GEAR, L"...", full ? OV_C_DIM : sel && g_bt_hot == BTZ_GEAR ? OVS_C_MARK : cd);
            break;
        }
        case LBP_R_FILL:
            ov_wkey(lb, 96, v.br ? "ovl.bt_fill_br" : "ovl.bt_fill");
            ov_text_fit(pad + S(16.0f), ty, lb, ct, x_val - pad - S(18.0f), 0);
            ov_wkey(vb, 96, lbr_skill_key(ov_bt_fill_skill(&v.r)));
            ov_text(x_val, ty, OVS_AR_L, sel && g_bt_hot == BTZ_VLEFT ? OVS_C_MARK : cd, 0);
            ov_text(W - pad - S(2.0f), ty, OVS_AR_R, sel && g_bt_hot == BTZ_VRIGHT ? OVS_C_MARK : cd, 1);
            ov_text(W - pad - S(12.0f), ty, vb, sel ? OVS_C_SELTXT : OV_C_TXT, 1);
            break;
        case LBP_R_CLEAR:
            ov_wkey(lb, 96, GetTickCount64() < g_bt_clear_until ? "ovl.bt_clear_q" : "ovl.bt_clear");
            ov_text_fit(pad + S(16.0f), ty, lb, GetTickCount64() < g_bt_clear_until ? OVS_C_WARN : ct, W - pad * 2 - S(16.0f), 0);
            break;
        default:
            ov_wkey(lb, 96, g_bt_from_menu ? "ovl.qk_back" : "ovl.bt_close");
            ov_text(pad + S(16.0f), ty, lb, ct, 0);
            break;
        }
        y += rowh;
    }
    y += S(3.0f);
    ov_fill(pad, y, W - pad, y + b, OV_C_LINE);
    y += S(3.0f);
    if (g_ov_status[0]) { /* Rueckmeldung (4 s), sonst Hilfe zur gewaehlten Zeile */
        ov_text_fit(pad + S(2.0f), y, g_ov_status, OV_C_TXT, W - pad * 2 - S(2.0f), 0);
    } else {
        ov_bt_help(&v, v.n > 0 ? &v.row[g_ov_msel] : NULL, hint, 160);
        ov_text_fit(pad + S(2.0f), y, hint, OV_C_DIM, W - pad * 2 - S(2.0f), 0);
    }
    y += S(11.0f);
    ov_wkey(hint, 160, loc_botui_status_key(v.st)); /* wer darf aendern */
    ov_text_fit(pad + S(2.0f), y, hint, v.edit ? OV_C_DIM : OVS_C_TITLE, W - pad * 2 - S(18.0f), 0);
    { /* dezente Experimental-Marke rechts unten (Bots gehoeren nicht zum Originalspiel) */
        wchar_t tg[16];
        ov_wkey(tg, 16, "ovl.of_tag");
        ov_exp_mark(W - pad - S(2.0f) - ov_icon_w(OV_EXP_GLYPH, tg), y, OV_C_EXP);
    }
    GdiFlush();
    ovs_finish_alpha(ov_bits, ov_bw, ov_bh, g_ovf, 1.0f); /* deckend ueber der Menuespalte der Lobby (Text darunter stoert) */
}

/* W195 PHOTO-MODE: Foto-Panel (Look der Einstellungen: Kopf, Tab-Zeile, Zeilen Bezeichnung/Wert, Fusszeilen) */
static void ov_paint_photo(void)
{
    static const char *const tk[PH_NTABS] = { "ovl.ph_tab_photo", "ovl.ph_tab_cam" };
    static const char *const lk[] = { "ovl.ph_view", "ovl.ph_freecam", "ovl.ph_mech", "ovl.ph_res", "ovl.ph_fmt",
                                      "ovl.ph_shot", "ovl.lb_back", "ovl.ph_yaw", "ovl.ph_pitch", "ovl.ph_dist",
                                      "ovl.ph_reset", "ovl.ph_aspect", "ovl.ph_monitor_fx", "ovl.ph_shader", "ovl.ph_hud",
                                      "ovl.ph_cself" /* W445 */, "ovl.ph_fx" /* W559 */,
                                      "ovl.ph_gg_size", "ovl.ph_gg_secs" /* W886 */ };
    int W = (int)ov_bw, H = (int)ov_bh, rowh = S(12.5f), pad = S(6.0f), b = S(1.0f), th = S(OV_TABH), gap = S(3.0f);
    int y, k, t, x, tw[PH_NTABS], sum = 0, foc = g_ph_sel < 0;
    wchar_t lb[80], vb[80], nm[PH_NTABS][32], tag[48];
    sb_photo_ui_t u;
    (void)H;
    sb_photo_get(&u);
    tag[0] = 0;
    ov_wkey(tag, 48, "ovl.hdr_paused");
    y = ov_frame_head(W, H, L"\x25A0 PHOTO", tag) + gap;
    /* Tab-Zeile */
    for (t = 0; t < PH_NTABS; t++) {
        SIZE sz;
        ov_wkey(nm[t], 32, tk[t]);
        GetTextExtentPoint32W(ov_dc, nm[t], (int)wcslen(nm[t]), &sz);
        tw[t] = sz.cx + 2 * S(4.0f);
        sum += tw[t];
    }
    {
        int avail = W - 2 * pad - (PH_NTABS - 1) * gap;
        if (avail > sum) { for (t = 0; t < PH_NTABS; t++) { tw[t] += (avail - sum) / PH_NTABS; } }
    }
    x = pad;
    g_rel_tab_y0 = y;
    g_rel_tab_y1 = y + th;
    for (t = 0; t < PH_NTABS; t++) {
        int act = t == g_ph_tab, ty = y + (th - ov_font_px) / 2 - S(0.5f);
        g_rel_tab_x[t] = x;
        if (act) {
            ov_fill(x, y, x + tw[t], y + th, foc ? OV_C_HEAD : OV_C_SEL);
            ov_fill(x, y + th - S(1.0f), x + tw[t], y + th, OVS_C_MARK);
        } else {
            ov_fill(x, y + th - S(1.0f), x + tw[t], y + th, OV_C_DIM);
        }
        SetTextAlign(ov_dc, TA_CENTER | TA_TOP);
        SetTextColor(ov_dc, act ? (foc ? OVS_C_HEAD_TXT : OVS_C_SELTXT) : OV_C_DIM);
        TextOutW(ov_dc, x + tw[t] / 2, ty, nm[t], (int)wcslen(nm[t]));
        x += tw[t] + gap;
    }
    g_rel_tab_x[PH_NTABS] = x - gap;
    y += th + S(4.0f);
    g_rel_rows_y = y;
    g_rel_rowh = rowh;
    g_rel_nrows = ov_ph_nrows();
    g_rel_valx = W * 9 / 20;
    for (k = 0; k < ov_ph_nrows(); k++) {
        int it = ov_ph_row(k), sel = k == g_ph_sel, en = ov_ph_enabled(it, &u), act = it == PR_SHOT || it == PR_BACK || it == PR_RESET;
        int yt = y + (rowh - ov_font_px) / 2 - S(0.5f);
        COLORREF c = en ? OV_C_TXT : OV_C_DIM;
        if (sel && OVS_TH->authentic) {
            ovs_au_sel(ov_dc, g_ovf, b + S(2.0f), y, W - b - S(2.0f), y + rowh); /* W612 */
        } else if (sel) {
            ov_fill(b + S(2.0f), y, W - b - S(2.0f), y + rowh, OV_C_SEL);
            ov_fill(b + S(2.0f), y, b + S(4.0f), y + rowh, OVS_C_MARK);
        }
        ov_wkey(lb, 80, lk[it]);
        if (it == PR_SHOT) { /* Taste anzeigen (W290: Schnell-Screenshot-Taste, im Fotomodus = Foto) */
            wchar_t kl[32];
            ov_key_label(g_ov_qs_vk, g_ov_qs_mod, kl, 32);
            if (!kl[0]) { ov_key_label(g_ov_photo_vk, g_ov_photo_mod, kl, 32); }
            if (kl[0]) {
                size_t L = wcslen(lb);
                _snwprintf_s(lb + L, 80 - L, _TRUNCATE, L" (%s)", kl);
            }
        }
        ov_text(pad + S(6.0f), yt, lb, sel && en ? OVS_C_SELTXT : (act ? (en ? OV_C_TXT : OV_C_DIM) : c), 0); /* W564 */
        if (it == PR_ASPECT) { /* W290: breit ist experimentell (Kolben, bernstein wenn gewaehlt) */
            SIZE lsz;
            GetTextExtentPoint32W(ov_dc, lb, (int)wcslen(lb), &lsz);
            ov_exp_mark(pad + S(6.0f) + lsz.cx + S(4.0f), yt, u.aspect == 1 && en ? OV_C_EXP : OV_C_DIM);
        }
        vb[0] = 0;
        switch (it) {
        case PR_MFX: ov_wkey(vb, 80, (u.monitor_fx && u.view != SB_PV_CINE) ? "ovl.v_on" : "ovl.v_off"); break;
        case PR_HUD: ov_wkey(vb, 80, (g_cfg.photo_hud && u.view != SB_PV_CINE) ? "ovl.v_on" : "ovl.v_off"); break; /* W290; W428: Cinematic = aus */
        case PR_FX: ov_wkey(vb, 80, (g_cfg.photo_fx && !u.world) ? "ovl.ph_fx_screen" : "ovl.ph_fx_clean"); break; /* W559 */
        case PR_SHADER: ov_wkey(vb, 80, u.shading ? "ovl.ph_original" : "ovl.v_off"); break;
        case PR_GG_SIZE: /* W886: Werte wie die Launcher-Liste (360p .. 1080p, Volle Groesse) */
            if (sb_ggif_size_clamp(g_cfg.grain_gif_size) == 0) { ov_wkey(vb, 80, "gui.gg_full"); }
            else { _snwprintf_s(vb, 80, _TRUNCATE, L"%dp", sb_ggif_size_clamp(g_cfg.grain_gif_size)); }
            break;
        case PR_GG_SECS: _snwprintf_s(vb, 80, _TRUNCATE, L"%d s", sb_ggif_secs_clamp(g_cfg.grain_gif_secs)); break; /* W886 */
        case PR_CSELF: /* W445: Reichweite in m (Zehntel), 0 = aus */
            if (g_cfg.photo_cine_self > 0) { _snwprintf_s(vb, 80, _TRUNCATE, L"%.1f m", (double)g_cfg.photo_cine_self * 0.1); }
            else { ov_wkey(vb, 80, "ovl.v_off"); }
            break;
        case PR_VIEW: {
            static const char *const vk3[SB_PV_N] = { "ovl.ph_v_game", "ovl.ph_v_flat", "ovl.ph_v_world", "ovl.ph_v_cine" }; /* W428 */
            ov_wkey(vb, 80, u.stepping ? "ovl.ph_v_step" : vk3[u.view >= 0 && u.view < SB_PV_N ? u.view : 0]);
            break;
        }
        case PR_ASPECT: {
            static const char *const ak[3] = { "ovl.ph_asp_crop", "ovl.ph_asp_wide", "ovl.ph_asp_square" };
            ov_wkey(vb, 80, ak[u.aspect >= 0 && u.aspect <= 2 ? u.aspect : 2]);
            break;
        }
        case PR_FREECAM: ov_wkey(vb, 80, u.freecam ? "ovl.v_on" : "ovl.v_off"); break;
        case PR_MECH: ov_wkey(vb, 80, "ovl.ph_v_na"); break;
        case PR_RES: { /* W290: Fenster / 4K / 8K / xN mit Pixeln */
            unsigned w = u.sw[u.size], hh = u.sh[u.size];
            int sv = kSbPhotoSize[u.size];
            wchar_t nmv[32];
            if (sv == 1) { ov_wkey(nmv, 32, "ovl.ph_sz_window"); }
            else if (sv < 0) { _snwprintf_s(nmv, 32, _TRUNCATE, L"%dK", -sv); }
            else { _snwprintf_s(nmv, 32, _TRUNCATE, L"\u00D7%d", sv); }
            _snwprintf_s(vb, 80, _TRUNCATE, L"%s  %u\u00D7%u", nmv, w, hh);
            break;
        }
        case PR_FMT: wcscpy_s(vb, 80, u.jpg ? L"JPG" : L"PNG"); break;
        case PR_YAW: _snwprintf_s(vb, 80, _TRUNCATE, L"%+.0f\u00B0 / \u00B1%.0f\u00B0", (double)-u.yaw, (double)u.max_yaw); break;
        case PR_PITCH: _snwprintf_s(vb, 80, _TRUNCATE, L"%+.0f\u00B0 / \u00B1%.0f\u00B0", (double)u.pitch, (double)u.max_pitch); break;
        case PR_DIST: _snwprintf_s(vb, 80, _TRUNCATE, L"%.1f / %.0f", (double)u.dist, (double)u.max_dist); break;
        default: break;
        }
        if (vb[0]) {
            if (sel && en && it != PR_MECH) {
                wchar_t tt[96];
                _snwprintf_s(tt, 96, _TRUNCATE, L"%s %s %s", OVS_AR_L, vb, OVS_AR_R); /* W564: Pfeile des Skins */
                ov_text(W - pad - S(2.0f), yt, tt, OV_C_TXT, 1);
            } else {
                ov_text(W - pad - S(2.0f), yt, vb, c, 1);
            }
        }
        y += rowh;
        if (it == PR_ASPECT) { ov_fill(pad, y - b / 2, W - pad, y - b / 2 + b, OV_C_DIM); }
        if (it == PR_FMT || it == PR_RESET || it == PR_FX || it == PR_GG_SECS) { ov_fill(pad, y - b / 2, W - pad, y - b / 2 + b, OV_C_DIM); } /* W886: Korn-GIF als eigener Block */
    }
    y += S(3.0f);
    ov_fill(pad, y, W - pad, y + b, OV_C_LINE);
    y += S(3.0f);
    {
        wchar_t l1[96], l2[96], l3[128], st[96];
        char nb[256], dshow[200];
        ov_wkey(l1, 96, "ovl.ph_hint1");
        ov_wkey(l2, 96, u.effect_pending ? "ovl.ph_effect_pending" : u.freecam ? "ovl.ph_hint_cam" : (u.rec ? "ovl.ph_hint_quick" : "ovl.ph_st_norec"));
        if (!g_ph_tab && g_ph_sel >= 0 && g_ph_sel < PH_NR0 && (kPhRows0[g_ph_sel] == PR_GG_SIZE || kPhRows0[g_ph_sel] == PR_GG_SECS)) {
            wchar_t kl[32], f[64]; /* W886: Belegung der Aktion grain_gif (Profil), wie die Taste beim Foto */
            ov_key_label(g_gg_vk, g_gg_mod, kl, 32);
            if (kl[0]) {
                ov_wkey(f, 64, "ovl.ph_gg_key");
                _snwprintf_s(l2, 96, _TRUNCATE, f, kl);
            } else {
                ov_wkey(l2, 96, "ovl.ph_gg_nokey");
            }
        }
        sb_photo_dir_show(dshow, sizeof dshow);
        _snprintf_s(nb, sizeof nb, _TRUNCATE, LT("ovl.ph_dir"), dshow);
        ov_wu8(l3, 128, nb);
        ov_text(pad + S(2.0f), y, l1, OV_C_DIM, 0);
        y += S(11.0f);
        ov_text(pad + S(2.0f), y, l2, OV_C_DIM, 0);
        y += S(11.0f);
        ov_text(pad + S(2.0f), y, l3, OV_C_DIM, 0);
        y += S(11.0f);
        st[0] = 0;
        if (u.busy) { ov_wkey(st, 96, "ovl.ph_st_busy"); }
        else if (u.stepping) { ov_wkey(st, 96, "ovl.ph_st_step"); } /* W290 */
        ov_text(pad + S(2.0f), y, g_ov_status[0] ? g_ov_status : st, OV_C_TXT, 0);
    }
    GdiFlush();
    ovs_finish(ov_bits, ov_bw, ov_bh, g_ovf);
}

static void ov_paint(void)
{
    int W = (int)ov_bw, H = (int)ov_bh, i, k, y, rowh = S(12.5f), pad = S(6.0f), b = S(1.0f), cl = S(8.0f);
    int head = S(20.0f), ty;
    wchar_t lb[64], vb[64];
    if (g_ov_scr == SC_PHOTO) { /* W195 */
        ov_paint_photo();
        return;
    }
    if (g_ov_scr == SC_BOTS) { /* W715: Bot-Panel */
        ov_paint_bots();
        return;
    }
    if (g_ov_scr != SC_SET) { /* W188: Menue-Bildschirme */
        ov_paint_menu();
        return;
    }
    (void)cl;
    (void)ty;
    { /* W291: Kopf rechts "Zurueck (ESC)" (Mausklick dort = zurueck) */
        wchar_t bk[48];
        ov_wkey(bk, 48, g_cfg.game_menu ? "ovl.lb_back" : "ovl.lb_close");
        head = ov_frame_head(W, H, L"\u25A0 SYS-CONFIG", bk);
    }
    g_rel_head = head;
    y = head + S(3.0f);
    { /* W291: Seitenleiste (sichtbare Gruppen, Kolben bei Abweichung in der Gruppe) */
        int sx0 = pad, sx1 = pad + S(OV_SIDE_W), sh = S(OV_SIDE_H), g, n = 0, foc = g_ov_sel < 0;
        g_rel_tab_x[0] = sx0;
        g_rel_tab_x[1] = sx1;
        g_rel_tab_y0 = y;
        g_rel_side_h = sh;
        for (g = 0; g < OG_N; g++) {
            int act = g == g_ov_page, yy = y + n * sh, yt2 = yy + (sh - ov_font_px) / 2 - S(0.5f), st = 0, k2;
            wchar_t nm[40];
            if (!ov_grp_vis(g)) { continue; }
            if (act && OVS_TH->authentic) {
                ovs_au_sel(ov_dc, g_ovf, sx0, yy, sx1 - S(3.0f), yy + sh); /* W612 */
            } else if (act) {
                ov_fill(sx0, yy, sx1 - S(3.0f), yy + sh, foc ? OV_C_HEAD : OV_C_SEL);
                ov_fill(sx0, yy, sx0 + S(2.0f), yy + sh, OVS_C_MARK);
            }
            ov_wkey(nm, 40, kOvGrp[g].key);
            ov_text(sx0 + S(5.0f), yt2, nm, act ? (foc ? OVS_C_HEAD_TXT : OVS_C_SELTXT) : OV_C_DIM, 0);
            for (k2 = 0; k2 < kOvGrp[g].nmain && st < 2; k2++) {
                if (ov_row_avail(kOvGrp[g].main[k2]) && ov_exp_state(kOvGrp[g].main[k2]) == 2) { st = 2; }
            }
            for (k2 = 0; k2 < kOvGrp[g].nadv && st < 2; k2++) {
                if (ov_row_avail(kOvGrp[g].adv[k2]) && ov_exp_state(kOvGrp[g].adv[k2]) == 2) { st = 2; }
            }
            if (st == 2 && g != OG_QUICK && g != OG_S_GFX) { ov_exp_mark(sx1 - S(16.0f), yt2, OV_C_EXP); } /* W633: wie Schnell */
            n++;
        }
        g_rel_tab_y1 = y + n * sh;
        ov_fill(sx1 - b, y, sx1, y + ov_set_body_h(), OV_C_DIM);
        g_rel_rows_x0 = sx1 + S(4.0f);
    }
    g_rel_rows_y = y;
    g_rel_rowh = rowh;
    g_rel_nrows = ov_nrows();
    g_rel_valx = g_rel_rows_x0 + (W - g_rel_rows_x0) / 2;
    {
        int rx = g_rel_rows_x0, ybody = y, sepdone = 0;
        for (k = 0; k < ov_nrows(); k++) {
            int en, sel = (k == g_ov_sel), act;
            COLORREF c;
            int yt;
            i = ov_row(k);
            act = i == OI_SAVE || i == OI_CLOSE || i == OI_RESET || i == OI_SLCOMMIT;
            en = ov_effective(i);
            c = en ? OV_C_TXT : OV_C_DIM;
            yt = y + (rowh - ov_font_px) / 2 - S(0.5f);
            if (i == OI_ADV || ((i == OI_RESET || i == OI_SAVE) && !sepdone)) { /* Trennlinie ueber Erweitert und den Aktionen */
                ov_fill(rx, y - b / 2, W - pad, y - b / 2 + b, OV_C_DIM);
                if (i != OI_ADV) { sepdone = 1; }
            }
            if (sel && OVS_TH->authentic) {
                ovs_au_sel(ov_dc, g_ovf, rx, y, W - b - S(2.0f), y + rowh); /* W612 */
            } else if (sel) {
                ov_fill(rx, y, W - b - S(2.0f), y + rowh, OV_C_SEL);
                ov_fill(rx, y, rx + S(2.0f), y + rowh, OVS_C_MARK);
            }
            if (i == OI_ADV) { /* W291: "Erweitert > (n)" */
                wchar_t ad[40];
                ov_wkey(ad, 40, "ovl.lb_adv");
                _snwprintf_s(lb, 64, _TRUNCATE, L"%s %s (%d)", ad, g_ov_adv[g_ov_page] ? OVS_AR_D : OVS_AR_R, /* W564 */
                             ov_grp_nadv(g_ov_page));
            } else if (i == OI_RESET) {
                ov_wkey(lb, 64, g_ov_page == OG_QUICK ? (g_ov_undo ? "ovl.lb_undo" : "ovl.lb_reset_all") :
                                (g_ov_page == OG_DEBUG || g_ov_page == OG_EXTRAS) ? "ovl.lb_alloff" : "ovl.lb_reset_grp");
            } else if (i == OI_CLOSE && g_cfg.game_menu) { ov_wkey(lb, 64, "ovl.lb_back"); } /* W188: zurueck ins Spielmenue */
            else { ov_label(i, lb, 64); }
            ov_text(rx + S(4.0f), yt, lb, sel && en ? OVS_C_SELTXT : ((act || i == OI_ADV) ? OV_C_TXT : c), 0); /* W564 */
            { /* W278/W287 Kolben, W291 Neustart-Marke hinter dem Text */
                int xs = ov_exp_state(i), rs = ov_rs_state(i), mx;
                SIZE lsz;
                GetTextExtentPoint32W(ov_dc, lb, (int)wcslen(lb), &lsz);
                mx = rx + S(4.0f) + lsz.cx + S(4.0f);
                if (xs) { mx += ov_exp_mark(mx, yt, xs == 2 ? OV_C_EXP : OV_C_DIM) + S(3.0f); }
                if (rs) { ov_rs_mark(mx, yt, rs == 2 ? OV_C_TXT : OV_C_DIM); }
            }
            if (!act && i != OI_ADV && i != OI_TEXINFO) { /* Aktionen und Info ohne Wert */
                if (ov_loc_lock(i)) { /* W416: "nur Steel Battalion"; bei langem Namen kurz "nur SB" */
                    SIZE l1, v1;
                    ov_wkey(vb, 64, sb_ovl_loc_lock_tag(ov_loc_lock(i)));
                    GetTextExtentPoint32W(ov_dc, lb, (int)wcslen(lb), &l1);
                    GetTextExtentPoint32W(ov_dc, vb, (int)wcslen(vb), &v1);
                    if (rx + S(4.0f) + l1.cx + S(6.0f) > W - pad - S(2.0f) - v1.cx) { ov_wkey(vb, 64, "ovl.ll_tag_short"); }
                }
                else { ov_value(i, vb, 64); }
                if (sel && ov_enabled(i) && !ov_row_info(i)) {
                    wchar_t t[80];
                    _snwprintf_s(t, 80, _TRUNCATE, L"%s %s %s", OVS_AR_L, vb, OVS_AR_R); /* W564: Pfeile des Skins */
                    ov_text(W - pad - S(2.0f), yt, t, OV_C_TXT, 1);
                } else {
                    ov_text(W - pad - S(2.0f), yt, vb, c, 1);
                }
            }
            y += rowh;
        }
        y = ybody + ov_set_body_h();
    }
    y += S(3.0f);
    ov_fill(pad, y, W - pad, y + b, OV_C_LINE);
    y += S(3.0f);
    {
        wchar_t foot[80], ctl[64], leg[64];
        ov_wkey(foot, 80, "ovl.foot_set");
        ov_text(pad + S(2.0f), y, foot, OV_C_DIM, 0);
        y += S(11.0f);
        if (g_ov_status[0]) { ov_text(pad + S(2.0f), y, g_ov_status, OV_C_TXT, 0); }
        y += S(11.0f);
        if (g_ov_sel >= 0 && g_ov_sel < ov_nrows() && ov_loc_lock(ov_row(g_ov_sel))) { /* W416: Grund der LoC-Sperre */
            wchar_t ll[96];
            ov_wkey(ll, 96, ov_loc_lock(ov_row(g_ov_sel)));
            ov_text(pad + S(2.0f), y, ll, OV_C_TXT, 0);
        } else if (g_ov_sel >= 0 && g_ov_sel < ov_nrows() && ov_loc_hint(ov_row(g_ov_sel))) { /* W440: nur Arcade */
            wchar_t ll[96];
            ov_wkey(ll, 96, ov_loc_hint(ov_row(g_ov_sel)));
            ov_text(pad + S(2.0f), y, ll, OV_C_TXT, 0);
        } else if (g_ov_page == OG_EXTRAS) { /* W240/W666: Hinweis "experimental, just for fun" */
            ov_wkey(leg, 64, g_cfg.vr_enable ? "ovl.xp_note_vr" : "ovl.xp_note");
            ov_text(pad + S(2.0f), y, leg, OV_C_DIM, 0);
        } else if (g_sb_paused && g_cfg.pause_live && ov_peek_vk() > 0) { /* W193: in der Pause Hinweis aufs Ausblenden */
            char pn[96];
            _snprintf_s(pn, sizeof pn, _TRUNCATE, LT("ovl.peek_note"), g_cfg.menu_peek_key);
            ov_wu8(leg, 64, pn);
            ov_text(pad + S(2.0f), y, leg, OV_C_DIM, 0);
        } else if (ov_exp_font()) { /* W287/W291: "<Kolben> experimentell ... <Neustart> nach Neustart" */
            int x = pad + S(2.0f);
            SIZE lsz;
            x += ov_exp_mark(x, y, OV_C_DIM) + S(2.0f);
            ov_wkey(leg, 64, "ovl.leg_exp");
            ov_text(x, y, leg, OV_C_DIM, 0);
            GetTextExtentPoint32W(ov_dc, leg, (int)wcslen(leg), &lsz);
            x += lsz.cx + S(8.0f);
            x += ov_rs_mark(x, y, OV_C_DIM) + S(2.0f);
            ov_wkey(leg, 64, "ovl.leg_rs");
            ov_text(x, y, leg, OV_C_DIM, 0);
        } else {
            ov_wkey(leg, 64, "ovl.leg_txt");
            ov_text(pad + S(2.0f), y, leg, OV_C_DIM, 0);
        }
        if (g_cfg.sbc_usb) {
            /* W128: Original-Controller-Zustand (sbc_usb=0: Zeile fehlt, Layout wie bisher) */
            int st = sbc_wire_status();
            y += S(11.0f);
            ov_wkey(ctl, 64, st == SBC_WIRE_USB_OK ? "ovl.ctl_usb" : st == SBC_WIRE_FIXTURE ? "ovl.ctl_fixture" :
                              st == SBC_WIRE_PENDING ? "ovl.ctl_search" :
                              st == SBC_WIRE_LOST ? "ovl.ctl_lost" : "ovl.ctl_none"); /* W305 */
            ov_text(pad + S(2.0f), y, ctl,
                    st == SBC_WIRE_USB_OK || st == SBC_WIRE_FIXTURE ? OV_C_TXT : OV_C_DIM, 0);
        }
    }
    GdiFlush();
    ovs_finish(ov_bits, ov_bw, ov_bh, g_ovf);
}

/* ------------------------------------------------------------------ */
/* D3D11                                                               */
/* ------------------------------------------------------------------ */
typedef struct { float pos[2]; float org[2]; } ov_vtx;

static const char kOV_VS[] =
    "struct I { float2 p : POSITION; float2 o : TEXCOORD0; };\n"
    "struct O { float4 p : SV_Position; nointerpolation float2 o : TEXCOORD0; };\n"
    "O main(I i) { O r; r.p = float4(i.p, 0.0, 1.0); r.o = i.o; return r; }\n";
/* 1:1 Texel-Load ab der Panel-Ecke (kein Filter, nie gestreckt); Textur
 * ist vormultipliziert. */
static const char kOV_PS[] =
    "Texture2D t : register(t0);\n"
    "struct O { float4 p : SV_Position; nointerpolation float2 o : TEXCOORD0; };\n"
    "float4 main(O i) : SV_Target { return t.Load(int3(int2(i.p.xy - i.o), 0)); }\n";

static int ov_d3d_init(void)
{
    ID3DBlob *vsb = NULL, *psb = NULL;
    D3D11_INPUT_ELEMENT_DESC ly[2];
    D3D11_BUFFER_DESC bd;
    D3D11_BLEND_DESC bld;
    D3D11_RASTERIZER_DESC rd;
    D3D11_DEPTH_STENCIL_DESC dsd;
    HRESULT hr;
    if (ov_state) { return ov_state > 0; }
    ov_state = -1;
    if (!g_dev) { return 0; }
    if (!sb_im_compile(kOV_VS, "vs_4_0", &vsb) || !sb_im_compile(kOV_PS, "ps_4_0", &psb)) {
        HLOG_E("OVERLAY: Shader-Uebersetzung gescheitert -> Overlay unsichtbar");
        if (vsb) { vsb->lpVtbl->Release(vsb); }
        return 0;
    }
    hr = ID3D11Device_CreateVertexShader(g_dev, vsb->lpVtbl->GetBufferPointer(vsb),
                                         vsb->lpVtbl->GetBufferSize(vsb), NULL, &ov_vs);
    memset(ly, 0, sizeof ly);
    ly[0].SemanticName = "POSITION";
    ly[0].Format = DXGI_FORMAT_R32G32_FLOAT;
    ly[1].SemanticName = "TEXCOORD";
    ly[1].Format = DXGI_FORMAT_R32G32_FLOAT;
    ly[1].AlignedByteOffset = 8;
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreateInputLayout(g_dev, ly, 2, vsb->lpVtbl->GetBufferPointer(vsb),
                                            vsb->lpVtbl->GetBufferSize(vsb), &ov_lay);
    }
    vsb->lpVtbl->Release(vsb);
    if (SUCCEEDED(hr)) {
        hr = ID3D11Device_CreatePixelShader(g_dev, psb->lpVtbl->GetBufferPointer(psb),
                                            psb->lpVtbl->GetBufferSize(psb), NULL, &ov_ps);
    }
    psb->lpVtbl->Release(psb);
    if (SUCCEEDED(hr)) {
        memset(&bd, 0, sizeof bd);
        bd.ByteWidth = sizeof(ov_vtx) * 6;
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        hr = ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &ov_vb);
    }
    if (SUCCEEDED(hr)) {
        memset(&bld, 0, sizeof bld);
        bld.RenderTarget[0].BlendEnable = TRUE;
        bld.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        bld.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bld.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bld.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
        bld.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        bld.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bld.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED |
            D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
        hr = ID3D11Device_CreateBlendState(g_dev, &bld, &ov_bs);
    }
    if (SUCCEEDED(hr)) {
        memset(&rd, 0, sizeof rd);
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        rd.DepthClipEnable = TRUE;
        hr = ID3D11Device_CreateRasterizerState(g_dev, &rd, &ov_rs);
    }
    if (SUCCEEDED(hr)) {
        memset(&dsd, 0, sizeof dsd);
        dsd.DepthEnable = FALSE;
        dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        dsd.DepthFunc = D3D11_COMPARISON_ALWAYS;
        hr = ID3D11Device_CreateDepthStencilState(g_dev, &dsd, &ov_ds);
    }
    if (FAILED(hr)) {
        HLOG_E("OVERLAY: D3D-Ressourcen gescheitert (hr=0x%08lX) -> Overlay unsichtbar", (unsigned long)hr);
        return 0;
    }
    ov_state = 1;
    return 1;
}

static int ov_tex_upload(void)
{
    if (!ovs_tex_ensure(&ov_tx, ov_bw, ov_bh)) {
        HLOG_W("OVERLAY: Panel-Textur %ux%u gescheitert", ov_bw, ov_bh);
        return 0;
    }
    return ovs_tex_write(&ov_tx, ov_bits);
}

/* Bereich (x,y,w,h) des Ziels sichern (nur Spiel-Backbuffer ohne Interp).
 * W122: gemeinsame API (sb_overlay.h), auch fuer das Leistungs-Overlay. */
void sb_ovl_save_take(sb_ovl_save_t *s, ID3D11RenderTargetView *rtv, unsigned x, unsigned y, unsigned w,
                      unsigned h)
{
    ID3D11Resource *res = NULL;
    D3D11_TEXTURE2D_DESC dd;
    D3D11_BOX bx;
    s->saved = 0;
    ID3D11RenderTargetView_GetResource(rtv, &res);
    if (!res) { return; }
    ID3D11Texture2D_GetDesc((ID3D11Texture2D *)res, &dd);
    if (!s->tex || s->w != w || s->h != h || s->fmt != (int)dd.Format) {
        if (s->tex) { ID3D11Texture2D_Release(s->tex); s->tex = NULL; }
        dd.Width = w;
        dd.Height = h;
        dd.MipLevels = 1;
        dd.ArraySize = 1;
        dd.SampleDesc.Count = 1;
        dd.SampleDesc.Quality = 0;
        dd.BindFlags = 0;
        dd.CPUAccessFlags = 0;
        dd.MiscFlags = 0;
        dd.Usage = D3D11_USAGE_DEFAULT;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &dd, NULL, &s->tex))) {
            s->tex = NULL;
            ID3D11Resource_Release(res);
            return;
        }
        s->w = w;
        s->h = h;
        s->fmt = (int)dd.Format;
    }
    bx.left = x; bx.top = y; bx.front = 0;
    bx.right = x + w; bx.bottom = y + h; bx.back = 1;
    ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)s->tex, 0, 0, 0, 0, res, 0, &bx);
    if (s->dst) { ID3D11Resource_Release(s->dst); }
    s->dst = res; /* behaelt die GetResource-Referenz */
    s->x = x;
    s->y = y;
    s->saved = 1;
}

void sb_ovl_save_put(sb_ovl_save_t *s)
{
    if (!s->saved) { return; }
    s->saved = 0;
    if (s->dst && s->tex) {
        ID3D11DeviceContext_CopySubresourceRegion(g_ctx, s->dst, 0, s->x, s->y, 0, (ID3D11Resource *)s->tex, 0,
                                                  NULL);
    }
    if (s->dst) { ID3D11Resource_Release(s->dst); s->dst = NULL; }
}

void sb_ovl_restore(void)
{
    sb_ovl_save_put(&ov_bbsave);
}

/* W122: vormultiplizierte BGRA-Textur srv (w x h) 1:1 bei (x0,y0) auf rtv
 * zeichnen (Texel-Load, nie gestreckt), Kontextzustand gesichert/zurueck.
 * Unter ctx_lock. 1 = gezeichnet. Gemeinsame API (sb_overlay.h). */
int sb_ovl_quad(ID3D11RenderTargetView *rtv, ID3D11ShaderResourceView *srv, unsigned x0, unsigned y0,
                unsigned pw, unsigned ph)
{
    unsigned r;
    ov_vtx v[6];
    D3D11_MAPPED_SUBRESOURCE map;
    D3D11_VIEWPORT vp;
    UINT stride = sizeof(ov_vtx), off = 0;
    ID3D11RenderTargetView *s_rtv = NULL;
    ID3D11DepthStencilView *s_dsv = NULL;
    ID3D11BlendState *s_bs = NULL;
    FLOAT s_bf[4];
    UINT s_mask = 0, s_sref = 0, s_nvp = 1, s_vbs = 0, s_vbo = 0;
    ID3D11DepthStencilState *s_ds = NULL;
    ID3D11RasterizerState *s_rs = NULL;
    D3D11_VIEWPORT s_vp;
    ID3D11InputLayout *s_lay = NULL;
    ID3D11Buffer *s_vb = NULL;
    D3D11_PRIMITIVE_TOPOLOGY s_topo;
    ID3D11VertexShader *s_vs = NULL;
    ID3D11PixelShader *s_ps = NULL;
    ID3D11ShaderResourceView *s_srv = NULL;
    if (!rtv || !srv || !g_ctx || !ov_d3d_init()) { return 0; }
    for (r = 0; r < 6; r++) {
        static const int cx[6] = { 0, 1, 1, 0, 1, 0 };
        static const int cy[6] = { 0, 0, 1, 0, 1, 1 };
        float px = (float)(x0 + (cx[r] ? pw : 0)), py = (float)(y0 + (cy[r] ? ph : 0));
        v[r].pos[0] = px / (float)g_bb_w * 2.0f - 1.0f;
        v[r].pos[1] = 1.0f - py / (float)g_bb_h * 2.0f;
        v[r].org[0] = (float)x0;
        v[r].org[1] = (float)y0;
    }
    if (FAILED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)ov_vb, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) {
        return 0;
    }
    memcpy(map.pData, v, sizeof v);
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)ov_vb, 0);

    ID3D11DeviceContext_OMGetRenderTargets(g_ctx, 1, &s_rtv, &s_dsv);
    ID3D11DeviceContext_OMGetBlendState(g_ctx, &s_bs, s_bf, &s_mask);
    ID3D11DeviceContext_OMGetDepthStencilState(g_ctx, &s_ds, &s_sref);
    ID3D11DeviceContext_RSGetState(g_ctx, &s_rs);
    ID3D11DeviceContext_RSGetViewports(g_ctx, &s_nvp, &s_vp);
    ID3D11DeviceContext_IAGetInputLayout(g_ctx, &s_lay);
    ID3D11DeviceContext_IAGetVertexBuffers(g_ctx, 0, 1, &s_vb, &s_vbs, &s_vbo);
    ID3D11DeviceContext_IAGetPrimitiveTopology(g_ctx, &s_topo);
    ID3D11DeviceContext_VSGetShader(g_ctx, &s_vs, NULL, NULL);
    ID3D11DeviceContext_PSGetShader(g_ctx, &s_ps, NULL, NULL);
    ID3D11DeviceContext_PSGetShaderResources(g_ctx, 0, 1, &s_srv);

    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = (float)g_bb_w;
    vp.Height = (float)g_bb_h;
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &rtv, NULL);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, ov_bs, NULL, 0xFFFFFFFFu);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, ov_ds, 0);
    ID3D11DeviceContext_RSSetState(g_ctx, ov_rs);
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, ov_lay);
    ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, &ov_vb, &stride, &off);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(g_ctx, ov_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, ov_ps, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &srv);
    ID3D11DeviceContext_Draw(g_ctx, 6, 0);

    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &s_srv);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &s_rtv, s_dsv);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, s_bs, s_bf, s_mask);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, s_ds, s_sref);
    ID3D11DeviceContext_RSSetState(g_ctx, s_rs);
    if (s_nvp) { ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &s_vp); }
    ID3D11DeviceContext_IASetInputLayout(g_ctx, s_lay);
    ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, &s_vb, &s_vbs, &s_vbo);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, s_topo);
    ID3D11DeviceContext_VSSetShader(g_ctx, s_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, s_ps, NULL, 0);
    if (s_srv) { ID3D11ShaderResourceView_Release(s_srv); }
    if (s_rtv) { ID3D11RenderTargetView_Release(s_rtv); }
    if (s_dsv) { ID3D11DepthStencilView_Release(s_dsv); }
    if (s_bs) { ID3D11BlendState_Release(s_bs); }
    if (s_ds) { ID3D11DepthStencilState_Release(s_ds); }
    if (s_rs) { ID3D11RasterizerState_Release(s_rs); }
    if (s_lay) { ID3D11InputLayout_Release(s_lay); }
    if (s_vb) { ID3D11Buffer_Release(s_vb); }
    if (s_vs) { ID3D11VertexShader_Release(s_vs); }
    if (s_ps) { ID3D11PixelShader_Release(s_ps); }
    return 1;
}

/* ------------------------------------------------------------------ */
/* W197 VR-MENU: Panel in eigener Aufloesung fuer die VR-Flaeche        */
/* ------------------------------------------------------------------ */
/* Gemeinsame Textur fuer VR-Panels (auch sb_perfhud.c): DYNAMIC hochladen,
 * in eine DEFAULT-Textur mit Mip-Kette kopieren, Mips bilden (vormultipliziert
 * -> Box-Filter korrekt). Unter ctx_lock. */
int sb_ovl_vrtex_upload(sb_ovl_vrtex_t *t, const unsigned *bits, unsigned w, unsigned h)
{
    D3D11_MAPPED_SUBRESOURCE map;
    unsigned y;
    if (!g_dev || !g_ctx || !t || !bits || !w || !h) { return 0; }
    if (!t->tex || !t->up || !t->srv || t->w != w || t->h != h) {
        D3D11_TEXTURE2D_DESC td;
        if (t->srv) { ID3D11ShaderResourceView_Release(t->srv); t->srv = NULL; }
        if (t->tex) { ID3D11Texture2D_Release(t->tex); t->tex = NULL; }
        if (t->up) { ID3D11Texture2D_Release(t->up); t->up = NULL; }
        t->w = t->h = 0;
        memset(&td, 0, sizeof td);
        td.Width = w;
        td.Height = h;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DYNAMIC;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &t->up))) { t->up = NULL; return 0; }
        td.MipLevels = 0; /* volle Kette */
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        td.CPUAccessFlags = 0;
        td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &t->tex)) ||
            FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)t->tex, NULL, &t->srv))) {
            static unsigned nw;
            if (nw++ < 2u) { HLOG_W("VR-MENU: Panel-Textur %ux%u gescheitert", w, h); }
            if (t->tex) { ID3D11Texture2D_Release(t->tex); t->tex = NULL; }
            ID3D11Texture2D_Release(t->up); t->up = NULL;
            t->srv = NULL;
            return 0;
        }
        t->w = w;
        t->h = h;
    }
    if (FAILED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)t->up, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) { return 0; }
    for (y = 0; y < h; y++) {
        memcpy((unsigned char *)map.pData + (size_t)y * map.RowPitch, bits + (size_t)y * w, w * 4u);
    }
    ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)t->up, 0);
    ID3D11DeviceContext_CopySubresourceRegion(g_ctx, (ID3D11Resource *)t->tex, 0, 0, 0, 0, (ID3D11Resource *)t->up, 0, NULL);
    ID3D11DeviceContext_GenerateMips(g_ctx, t->srv);
    return 1;
}

/* Zweiter GDI-Zeichenkontext (VR-Aufloesung): Tausch mit den Desktop-Globalen,
 * damit ov_layout/ov_gdi_size/ov_paint unveraendert in beiden Groessen zeichnen. */
static ovs_canvas_t ov_vrg = { .f = 1.0f };
static sb_ovl_vrtex_t ov_vrt;
static int ov_vr_scr = -1, ov_vr_rows_y, ov_vr_rowh, ov_vr_nrows;
static float ov_vr_f;
static long long ov_vr_q;

static void ov_gdi_swap(ovs_canvas_t *o)
{
    ovs_canvas_t t = ov_cv;
    ov_cv = *o;
    *o = t;
}

/* Render-Thread (sb_ovl_draw, unter ctx_lock): VR-Panel neu zeichnen, wenn sich
 * das Menue aenderte (force = g_ov_dirty), der Bildschirm wechselte oder spaetestens
 * alle 500 ms. Trefferflaechen (g_rel_*) des Desktop-Panels bleiben unberuehrt. */
static void ov_vr_paint(int force)
{
    int rel[12], rtx[OV_NPAGES + 1], t;
    unsigned pw, ph, boxh = (unsigned)(g_cfg.vr_menu_px > 0 ? g_cfg.vr_menu_px : 1620);
    long long now = rq_qpc();
    LARGE_INTEGER qf;
    QueryPerformanceFrequency(&qf);
    if (boxh < 540u) { boxh = 540u; } else if (boxh > 4320u) { boxh = 4320u; }
    if (!force && ov_vrt.srv && ov_vr_scr == g_ov_scr && now - ov_vr_q < qf.QuadPart / 2) { return; }
    rel[0] = g_rel_rows_y; rel[1] = g_rel_rowh; rel[2] = g_rel_nrows; rel[3] = g_rel_valx; rel[4] = g_rel_tab_y0; rel[5] = g_rel_tab_y1;
    rel[6] = g_rel_side_h; rel[7] = g_rel_rows_x0; rel[8] = g_rel_head; /* W291 */
    rel[9] = g_rel_bt_z1; rel[10] = g_rel_bt_z2; rel[11] = g_rel_bt_val; /* W715 */
    for (t = 0; t <= OV_NPAGES; t++) { rtx[t] = g_rel_tab_x[t]; }
    ov_gdi_swap(&ov_vrg);
    ov_layout(boxh, &pw, &ph);
    if (ov_gdi_size(pw, ph)) {
        ov_paint();
        if (sb_ovl_vrtex_upload(&ov_vrt, ov_bits, ov_bw, ov_bh)) {
            if (ov_vr_scr != g_ov_scr) {
                static unsigned nlog;
                if (nlog++ < 40u) {
                    HLOG_I("VR-MENU: Panel Bildschirm %d %ux%u Texel (Faktor %.2f, Schrift %d px)", g_ov_scr, ov_bw, ov_bh,
                           (double)g_ovf, ov_font_px);
                }
            }
            ov_vr_scr = g_ov_scr;
            ov_vr_rows_y = g_rel_rows_y;
            ov_vr_rowh = g_rel_rowh;
            ov_vr_nrows = g_rel_nrows;
            ov_vr_f = g_ovf;
        }
    }
    ov_gdi_swap(&ov_vrg);
    g_rel_rows_y = rel[0]; g_rel_rowh = rel[1]; g_rel_nrows = rel[2]; g_rel_valx = rel[3]; g_rel_tab_y0 = rel[4]; g_rel_tab_y1 = rel[5];
    g_rel_side_h = rel[6]; g_rel_rows_x0 = rel[7]; g_rel_head = rel[8]; /* W291 */
    g_rel_bt_z1 = rel[9]; g_rel_bt_z2 = rel[10]; g_rel_bt_val = rel[11]; /* W715 */
    for (t = 0; t <= OV_NPAGES; t++) { g_rel_tab_x[t] = rtx[t]; }
    ov_vr_q = now;
}

/* VR-Thread (unter ctx_lock): Panel + Mausposition auf dem Panel. Die Maus bedient
 * weiter die Desktop-Trefferflaechen (Fenster); ihre Lage relativ zum Desktop-Panel
 * wird abschnittsweise (Kopf, Zeilen, Fuss) auf das VR-Panel abgebildet, so dass der
 * Zeiger in der Brille genau auf der Zeile steht, die ein Klick trifft. */
int sb_ovl_vr_panel(sb_ovl_vr_t *o)
{
    int mx = g_ov_mx, my = g_ov_my;
    memset(o, 0, sizeof *o);
    o->open = (g_cfg.overlay && g_ov_open) ? 1 : 0;
    o->screen = g_ov_scr;
    if (!o->open || g_ov_peek || g_ov_req >= 0 || !ov_vrt.srv || ov_vr_scr != g_ov_scr || ov_vr_f <= 0.0f) { return 0; } /* g_ov_req: Bildschirm beim Oeffnen noch nicht gesetzt */
    o->srv = ov_vrt.srv;
    o->tw = ov_vrt.w;
    o->th = ov_vrt.h;
    o->uw = (float)ov_vrt.w / ov_vr_f;
    o->uh = (float)ov_vrt.h / ov_vr_f;
    if (mx >= 0 && my >= 0 && g_hit_w > 0 && g_hit_h > 0 && (unsigned)mx < g_bb_w && (unsigned)my < g_bb_h) {
        float dx = (float)(mx - g_hit_x0), dy = (float)(my - g_hit_y0), yv;
        float ryd = (float)(g_hit_rows_y - g_hit_y0), red = ryd + (float)(g_hit_nrows * g_hit_rowh), hd = (float)g_hit_h;
        float ryv = (float)ov_vr_rows_y, rev = ryv + (float)(ov_vr_nrows * ov_vr_rowh), hv = (float)ov_vrt.h;
        if (g_hit_rowh > 0 && ov_vr_rowh > 0 && ryd > 0.0f && hd > red && hv > rev && g_hit_nrows == ov_vr_nrows) {
            if (dy < ryd) { yv = dy * ryv / ryd; }
            else if (dy < red) { yv = ryv + (dy - ryd) * (float)ov_vr_rowh / (float)g_hit_rowh; }
            else { yv = rev + (dy - red) * (hv - rev) / (hd - red); }
        } else {
            yv = dy * hv / hd;
        }
        o->cu = dx / (float)g_hit_w;
        o->cv = yv / hv;
        o->cursor = 1;
    }
    return 1;
}

void sb_ovl_draw(ID3D11RenderTargetView *rtv, int save)
{
    unsigned bx, by, bw, bh, pw, ph, x0, y0;
    static unsigned lk[4];
    if (sb_clip_active() && rtv && g_ctx) {
        wchar_t rec[64];
        g_ovf = 1.5f;
        if (!ov_d3d_init() || !ov_gdi_size(152, 32)) { return; }
        ov_fill(0, 0, 152, 32, OVS_C_REC_BG); /* W467: Tokens */
        if (sb_clip_seconds()) { _snwprintf_s(rec, 64, _TRUNCATE, L"\x25CF REC %d", sb_clip_seconds()); }
        else { ov_wkey(rec, 64, "ovl.clip_finishing"); }
        ov_text(8, 5, rec, OVS_C_REC, 0);
        ovs_finish(ov_bits, 152, 32, 1.5f);
        if (ov_tex_upload()) {
            if (save) { sb_ovl_save_take(&ov_bbsave, rtv, 16, 16, 152, 32); }
            sb_ovl_quad(rtv, ov_srv, 16, 16, 152, 32);
        }
        g_ov_dirty = 1;
        return;
    }
    if (!g_cfg.overlay || !g_ov_open || !rtv || !g_ctx) { return; }
    if (g_ov_peek) { return; } /* W193: Menue ausgeblendet (Taste gehalten), bleibt offen */
    if (!ov_d3d_init()) { return; }
    if (sb_vr_panels_on()) { ov_vr_paint(g_ov_dirty); } /* W197 VR-MENU: eigene Textur fuer die Flaeche in der Brille */
    sb_aspect_box(&bx, &by, &bw, &bh);
    ov_layout(bh, &pw, &ph);
    if (pw + 8u > bw || ph + 8u > bh) { /* winziges Fenster: auf die Box begrenzen (Faktor 1) */
        if (pw > bw || ph > bh) { return; }
    }
    { /* W564: Skin gewechselt -> Schrift neu waehlen, neu zeichnen */
        static unsigned ser;
        if (ser != ovs_theme_serial()) { ser = ovs_theme_serial(); ov_font_px = 0; g_ov_dirty = 1; }
    }
    if (!ov_gdi_size(pw, ph)) { return; }
    if (g_ov_dirty || ov_tw != pw || ov_th != ph) {
        ov_paint();
        if (!ov_tex_upload()) { return; }
        g_ov_dirty = 0;
    }
    if (g_ov_scr == SC_BOTS) { /* W715: Bot-Panel links ueber der Menuespalte der Session-Lobby (x 6, y 72 von 640x480),
                                * Spielerliste bleibt frei; zu hoch -> nach oben schieben */
        x0 = bx + bw * 6u / 640u;
        y0 = by + bh * 72u / 480u;
        if (y0 + ph + (unsigned)S(4.0f) > by + bh) { y0 = by + bh > ph + (unsigned)S(4.0f) ? by + bh - ph - (unsigned)S(4.0f) : by; }
    } else if (g_ov_scr != SC_SET && g_ov_scr != SC_PHOTO) { /* W188: Menue-Bildschirme mittig in der 4:3-Box */
        x0 = bx + (bw - pw) / 2;
        y0 = by + (bh - ph) / 2;
    } else { /* Einstellungen, W195 Foto-Panel: oben links (Bild bleibt frei) */
        x0 = bx + (unsigned)S(10.0f);
        y0 = by + (unsigned)S(10.0f);
    }
    if (x0 + pw > bx + bw) { x0 = bx; }
    if (y0 + ph > by + bh) { y0 = by; }
    { /* W188: Trefferflaechen fuer die Maus (Backbuffer-Pixel) */
        int t;
        g_hit_x0 = (int)x0;
        g_hit_y0 = (int)y0;
        g_hit_w = (int)pw;
        g_hit_h = (int)ph;
        g_hit_rows_y = (int)y0 + g_rel_rows_y;
        g_hit_rowh = g_rel_rowh;
        g_hit_nrows = g_rel_nrows;
        g_hit_valx = (int)x0 + g_rel_valx;
        g_hit_tab_y0 = (g_ov_scr == SC_SET || g_ov_scr == SC_PHOTO) ? (int)y0 + g_rel_tab_y0 : -1;
        g_hit_tab_y1 = (g_ov_scr == SC_SET || g_ov_scr == SC_PHOTO) ? (int)y0 + g_rel_tab_y1 : -1;
        for (t = 0; t <= OV_NPAGES; t++) { g_hit_tab_x[t] = (int)x0 + g_rel_tab_x[t]; }
        g_hit_side_h = g_ov_scr == SC_SET ? g_rel_side_h : 0; /* W291 */
        g_hit_rows_x0 = (int)x0 + (g_ov_scr == SC_SET ? g_rel_rows_x0 : 0);
        g_hit_head_y1 = g_ov_scr == SC_SET ? (int)y0 + g_rel_head : -1;
    }
    if (lk[0] != x0 || lk[1] != y0 || lk[2] != pw || lk[3] != ph) {
        lk[0] = x0; lk[1] = y0; lk[2] = pw; lk[3] = ph;
        HLOG_I("OVERLAY panel %ux%u @%u,%u in Box %ux%u@%u,%u (bb %ux%u, Faktor %.2f, Schrift %d px)", pw, ph, x0,
               y0, bw, bh, bx, by, g_bb_w, g_bb_h, (double)g_ovf, ov_font_px);
    }
    if (save) { sb_ovl_save_take(&ov_bbsave, rtv, x0, y0, pw, ph); }
    sb_ovl_quad(rtv, ov_srv, x0, y0, pw, ph);
}

/* W254 REPLAY-LAUNCHER: Hinweis mit bis zu 6 Zeilen (UTF-8, uebersetzt) im
 * Stil des Alpha-Hinweises (beliebige Taste schliesst, Spiel pausiert). Oeffnet
 * beim naechsten Bild, sobald kein anderes Menue offen ist. */
void sb_ovl_notice(const char *const *lines, int n)
{
    sb_ovl_notice_ex("ovl.ra_title", "ovl.ra_tag", lines, n);
}

/* W272 ALPHA-TEST: wie sb_ovl_notice, mit eigenem Titel/Kennzeichen (Sprachschluessel). */
void sb_ovl_notice_ex(const char *title_key, const char *tag_key, const char *const *lines, int n)
{
    int j;
    if (!g_cfg.overlay) {
        return;
    }
    g_ov_notice_tkey = title_key ? title_key : "ovl.ra_title";
    g_ov_notice_gkey = tag_key ? tag_key : "ovl.ra_tag";
    for (j = 0; j < 6; j++) {
        strcpy_s(g_ov_notice[j], sizeof g_ov_notice[j], (j < n && lines[j]) ? lines[j] : "");
    }
    InterlockedExchange(&g_ov_notice_req, 1);
}
