#pragma once
/* launcher_cfg.h - Einstellungen des Launchers (A10, W26/W47).
 * Verwaltet die Nutzer-cfg user.cfg (liegt neben sb_native.cfg im
 * Client-Ordner, ueberschreibt sb_native.cfg; s. hcfg.c) sowie benannte
 * Profile (profiles/<name>.cfg im Client-Ordner). ASCII only. */
#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include "sb_ggif_opts.h" /* W886: Korn-GIF-Regel gemeinsam mit dem Client */

/* W636 INPUT-ONE: Standard-Eingabeprofil. Die feste Legacy-Belegung (input_profile leer, "Classic (built-in)") ist
 * entfernt; lcfg_profile_migrate bildet leer bzw. "(Legacy)" auf das Standardprofil ab, sonst den Wert selbst. */
#define LCFG_PROFILE_DEFAULT "default_full"
const char *lcfg_profile_migrate(const char *v);

typedef struct {
    char xbe_path[512];
    char media_root[512];
    char hdd_root[512];
    char game_image[512];   /* W150 ISO-DIRECT: Spiel-Abbild (Vorrang vor xbe_path/media_root), leer = Ordner-Modus */
    unsigned width, height;
    int present_interval; /* 0 = aus, 1 = VSync */
    int frame_pacing;     /* W468 PERF-PACING: 0 = Timer (alt), 1 = Monitor (Standard), 2 = VRR (Flip + Tearing) */
    int fs_interp_match; /* W207: exclusive refresh matching, default 1 */
    int fps_limit;        /* 0 = aus */
    int audio;            /* 0 = stumm, 1 = an */
    int audio_live;       /* 0 = nur Capture, 1 = Live-Ton */
    /* W303 AUDIO-VOLUME: [audio] volume_master/_music/_sfx/_voice, 0..100 % (Standard 100 = Original), SB und LoC */
    int volume_master, volume_music, volume_sfx, volume_voice;
    int overlay_scheme;   /* W564b: [overlay] overlay_scheme 0 Default, 1 PRF, 2 HSD, 3 RB, 4 JAR, 5 Auto (je Spiel) */
    int overlay_skin;     /* W564 OVERLAY-SKIN: [overlay] overlay_skin 0 = Steelbound (Standard), 1 = Steel Battalion, 2 = Chromatic (je Spiel, wie ESC) */
    int notify_level;     /* W787 NOTIFY: [overlay] notify_level 0 = aus, 1 = nur Warnungen, 2 = alle (Standard; je Spiel, wie ESC > General) */
    int ctrl_light_overlay; /* W789 CTRL-LIGHT-OVERLAY: [overlay] ctrl_light_overlay 1 = Controller-Lampe + belegte Taste unten mittig, 0 = aus (Standard; je Spiel, wie ESC > General) */
    int audio_hrtf;       /* W356 AUDIO-2: [audio] audio_hrtf 1 = Kopfhoerer (3D-Klang/HRTF wie die Konsole), 0 = Lautsprecher */
    int aspect_mode;     /* W47: 1 = Pillarbox + Hor+ (nie strecken, S3.10) */
    char input_profile[64]; /* W78: Eingabe-Profil (profiles/<name>.ini), Standard default_full (W636) */
    int sbc_usb;            /* W78: 1 = Original-Controller per WinUSB lesen */
    int sbc_mouse_off;      /* W128: 1 = Maus-Achsen aus, solange der Controller aktiv ist */
    int aim_assist;         /* W236: Zielhilfe 0 = Original, 1 = Fadenkreuz am Rand dreht die Sicht, 2 = Waffenarm fest (Altwert aim_turn=1 -> 1) */
    int auto_gear;          /* W218: 1 = automatischer Gangwechsel (vereinfachte Steuerung) */
    int ctrl_despike;       /* W439: 1 = Ausreisser-Filter fuer analoge Achsen (Original-Controller, Joystick), Standard 1, 0 = Original */
    int sb_allied_squads;   /* W424: 1 = verbuendete Trupps kaempfen auch fern vom Spieler ([gameplay], nur SB, Standard 1) */
    int monitor_view;       /* W319 MONITOR-VIEW: 1 = Monitoransicht, 2 = + Radar/FRONT VIEW ([render] monitor_view, Standard 0) */
    int cockpit_hide;       /* W268 COCKPIT-HIDE: 1 = Cockpit in der Mission ausblenden ([render] cockpit_hide, Standard 0) */
    int fx_wireframe;       /* W278 ORIG-FLAG: Spass-Effekte (W240, nur ESC-Menue); der Launcher kennt sie fuer Hinweis/Zuruecksetzen */
    int fx_vaporwave;
    int fx_retro;           /* W666 SB-EXTRAS: 0 aus, 1 PS2-Look, 2 Game-Boy-Look (Launcher/ESC Extras; Look = hoechstens einer, retro>0 vor vaporwave) */
    int fx_retro_flicker;   /* W666: 1 = PS2-Halbbild-Flimmern (nur mit fx_retro = 1) */
    int stick_aim;          /* W271: Stick auf dem Zielhebel 0 = Position (Original), 1 = relativ ("wie eine Maus") */
    int stick_aim_sens;     /* W271: Empfindlichkeit relativer Stick 1..16 (Standard 4) */
    int game_tick;          /* W234 PAL50: Spieltakt 30 (Standard) oder 25 (wie EU-Konsole am 50-Hz-TV) */
    int interp_fps;         /* W78: Zwischenbilder 0/60/120 (W223: -1 = Monitor auto) */
    int gfx_preset_rev;     /* W296 PRESET-ORIG: [render] gfx_preset_rev der geladenen Datei (0 = alt); Speichern schreibt immer SB_GP_REV */
    int window_mode;        /* W81: 0 = Fenster, 1 = randloses Vollbild, 2 = exklusives Vollbild */
    int fs_hz;              /* W81: exklusiv: Bildwiederholrate (0 = Desktop) */
    char screen[40];        /* W546 (#138): [display] screen = GDI-Name des Startbildschirms, leer = Hauptbildschirm */
    int gpu_pref;           /* W551 SMALL-FIXES: [display] gpu_pref 0 = Grafikchip waehlt Windows (Standard), 1 = hohe Leistung (DXGI 1.6), je Spiel */
    int mouse_mode;         /* W87: 1 = absolut (Fadenkreuz folgt der Maus), 0 = relativ */
    int mouse_sens;         /* W87: Maus-Empfindlichkeit 1..16 ([input] mouse_sens) */
    /* W107 EDGE-MODE: [render] Bildraender ausserhalb der 4:3-Box (Hor+-Rand) */
    int edge_mode;          /* 0 = aus (volles Hor+), 1 = harter Schnitt, 2 = Abdunklung */
    int edge_fade_width;    /* Verlaufsbreite in % der 4:3-Boxbreite (0..50) */
    int edge_fade_strength; /* Endabdunklung in % (0..100) */
    int cockpit_panini;     /* W191 UW-PERSP: Panini der Cockpit-Ansicht 0 = aus, 1..100 % ([render] cockpit_panini) */
    int cockpit_width;      /* W235 COCKPIT-WIDTH: leichte Breitenanpassung der Cockpit-Ansicht 0 = Original, 1..10 % ([render] cockpit_width) */
    int cockpit_persp;      /* W191 UW-PERSP: Cockpit-Perspektive 0 = Original, 1..100 = Staerke in % ([render] cockpit_persp, nur Desktop) */
    /* W103 REM-FRAME: [remaster] (Client: hcfg.c, Standard alles aus) */
    int remaster;           /* Hauptschalter 0 = Original, 1 = Einzelschalter gelten */
    int hd_textures;        /* HD-Texturen (remaster/textures/x<hd_scale>) */
    int hd_scale;           /* 2 oder 4 (W114: Freigaben gelten immer; alt 0 -> 4) */
    int fx_enhanced;        /* Platzhalter */
    int ultrawide;          /* Platzhalter */
    int postfx;             /* Platzhalter */
    int monitor_quality;    /* W539 MONITOR-Q: Hauptmonitor-Bild 0 = Original, 1 = hochaufgeloest, 2 = + scharf, 3 = + Bildroehre, 4 = klare Bildroehre (W646, nur SB) ([render] monitor_quality, Experimental, je Spiel) */
    int monitor_grain_clock; /* W683 GRAIN-CLOCK: Korn-Takt 0 = je Bild (Standard), 1 = Spieltakt ([render] monitor_grain_clock, Experimental, je Spiel, nicht Teil der Presets; Stufen render_interp_grain.h) */
    int monitor_sharp;      /* W676 MONQ-SHARP: 1 = Fokus-Unschaerfe des Monitorbilds in jeder Stufe aus ([render] monitor_sharp, Experimental, je Spiel, nicht Teil der Presets; Grau-Regel sb_monq_sharp.h) */
    int monitor_grain;      /* W105: Monitor-Korn/Scanlines 0..100 % ([render] monitor_grain, 100 = Original) */
    int monitor_glitch;     /* W105: Monitor-Signalstoerung 0..100 % ([render] monitor_glitch, 100 = Original) */
    int monitor_fx;         /* W252: Monitor-Effekte 1 = Original, 0 = aus ([render] monitor_fx; 2 = DIAG-Altpfad bleibt) */
    /* W131 SHADER-OPT2: Shader-Optionen ([render], Client hcfg.c; ESC-Menue
     * "Shader"/"Shader 2"). Reihenfolge = lcfg_shx_key(); Standard = Original. */
    int shx[26]; /* W153: + LSHX_LABEL; W471: + LSHX_SUN */
    /* W173 LAUNCHER-P4: Effekte [render] fx_* (Client render_fx_rem.c, ESC
     * "Effekte"); gehoeren zum einheitlichen Grafik-Preset. */
    int fx[5];
    /* W134 VR-PROTO: [vr] (Client vr.c, Standard aus) */
    int vr_enable;          /* 0 = aus, 1 = VR (Brille per OpenXR, sonst Desktop-Vorschau) */
    char vr_preview[16];    /* W159: Desktop-Vorschau sbs|left|right|off
                                 * (Standard left = ein Auge); vr_enable
                                 * entscheidet NICHT mehr ueber den Startweg:
                                 * "Spielen" erzwingt aus, "Spielen in VR" an
                                 * (Start-Parameter, user.cfg unveraendert) */
    /* W183 VR-FIX3: VR-Leistung (Client vr.c, nur im VR-Betrieb wirksam). Preset
     * setzt die sechs Werte; Tabelle gespiegelt aus vr.c (kVrPreset). */
    int vr_preset;          /* 0 eigene, 1 Leistung, 2 Ausgewogen (Standard), 3 Qualitaet */
    int vr_render_scale;    /* Render-Aufloesung je Auge in % der Runtime-Empfehlung (Standard 80) */
    int vr_refresh_hz;      /* Bildrate der Brille (0 = Runtime) */
    int vr_mirror_res;      /* Desktop-Spiegel in % der Fenstergroesse */
    int vr_world_tick;      /* 1 = Aussenwelt/Monitore im Spieltakt */
    int vr_shading;         /* 1 = Cockpit-Shading in VR */
    int vr_rt_scale;        /* Welt-/Monitor-RT-Faktor im VR-Betrieb (0 = wie rt_scale) */
    /* W142 L10N-EN: [ui] lang ("en" | "de"). Community: "en"; private
     * Erststart: "de" (lcfg_defaults, SB_EDITION). */
    char lang[8];
    /* W148 PACK-LAUNCHER: [render] Render-Skalierung (Spieler-Standard: Auto dynamisch) */
    int rt_scale;             /* 0 = auto, 1..4 = fester Faktor */
    int rt_scale_dyn;         /* 1 = dynamisch (Regler), 0 = fest */
    /* W190 SAVE-LOCK: [game] save_lock (Client krnl_file.c, Standard 0 = Original) */
    int save_lock;            /* 1 = Spielstaende schuetzen (Testhilfe, Aenderungen beim Beenden verworfen) */
    /* W195 PHOTO-MODE: [photo] (Client render_photo.c) */
    char photo_dir[400];      /* Fotoordner (UTF-8 intern, ANSI in der Datei); leer = Standard (<Nutzerdaten>\Screenshots) */
    int photo_scale;          /* Standard-Aufnahmeaufloesung 1/2/4/8 x Fenster */
    int photo_jpg;            /* 0 = PNG, 1 = JPG */
    int photo_aspect;         /* Bildformat nur Aussenwelt: 0 Ausschnitt (nur cfg), 1 breit (experimentell), 2 4:3 wie Monitor (Standard, W290) */
    /* W290 QUICK-SHOT: eine Aufnahme-Konfiguration fuer Fotomodus und Schnell-Screenshot */
    int photo_view;           /* 0 wie im Spiel, 1 ohne Cockpit (Vollbild-Ansicht), 2 nur Aussenwelt, 3 Cinematic (W428) */
    int photo_size;           /* 1/2/4/8 = x Fenster, -4 = 4K (Standard), -8 = 8K; alte cfg ohne photo_size: photo_scale > 1 */
    int photo_hud;            /* [photo] photo_hud: 1 = HUD im Foto, 0 = HUD des Hauptmonitors weglassen */
    int grain_gif_size;       /* W871 [photo] grain_gif_size: Korn-GIF-Groesse 360/540/720/1080 (Hoehe der 16:9-Box), 0 = volle Aufnahmegroesse; Standard 540 */
    int grain_gif_secs;       /* W871 [photo] grain_gif_secs: Korn-GIF-Dauer 1..3 s (Standard 1) */
    int replay_label;         /* [render] replay_label: 1 = REPLAY-Schriftzug der Wiedergabe zeigen (Original) */
    /* W882 REPLAY-KAMERA (Experimental, Seite Steuerung > Replay camera): freie Live-Kamera und Tiefenschaerfe in Spiel-Replays */
    int replay_freecam;       /* [input] replay_freecam: 1 = verfuegbar (Aktion replay_freecam im Replay), 0 = aus (Standard) */
    int replay_freecam_speed; /* [input] Tempo m/s 1..200 (12) */
    int replay_freecam_damp;  /* [input] Daempfung ms 0..2000 (300) */
    int replay_freecam_fov_min, replay_freecam_fov_max; /* [input] Sichtfeld-Grenzen Grad (10..100) */
    int replay_dof;           /* [render] Tiefenschaerfe beim Einschalten: 0 aus, 1 fest, 2 Auto-Fokus */
    int replay_dof_focus;     /* [render] Schaerfeebene m 1..2000 (30) */
    int replay_dof_strength;  /* [render] Staerke 0..100 (50) */
    int replay_logo;          /* [render] replay_logo: 1 = Spiel-Logo der Wiedergabe zeigen (Original) */
    int watermark_media;      /* [overlay] watermark_media: 1 = Wasserzeichen auch im Video-Export */
    int photo_cine_self;      /* W445 [photo] photo_cine_self: Reichweite eigene VT-Teile im Cinematic-Foto (Zehntel, 0 = aus) */
    int gfx_custom;           /* W476 [render] launcher_gfx_custom: 1 = Grafik-Preset "Custom" ausdruecklich gewaehlt (nur Launcher) */
    int loc_menu_glow;        /* W588 [render] loc_menu_glow (Client W581): 1 = Enhanced-Leuchten auch auf LoC-Menues (Standard), 0 = nur in der Mission */
    int aa_msaa;              /* W592 [render] aa_msaa: MSAA 0 (aus, Original), 2, 4, 8 */
    int aa_ss;                /* W592 [render] aa_ss: interne Aufloesung in Prozent 100 (aus, Original), 150, 200 */
    int boombox_own;          /* W601 [audio] boombox_own: 1 = eigene Musik auf der BOOM BOX (Experimental, je Spiel), Standard 0 */
    int boombox_radio;        /* W601 [audio] boombox_radio: 1 = VT-Funkklang auf eigener Musik, Standard 0 */
    int view_dist;            /* W595 [render] view_dist: Sichtweite in % (100 = Original; SB und LoC bis 150 (W614), LoC nur Arcade) */
    int gx[16];               /* W615 [render] Modern-Schluessel ohne eigenes Feld (Index = Zeile in kSbGpExt, sb_gfxpreset.h;
                               * aa_ss/view_dist/monitor_quality stehen in ihren Feldern); bisher nur im ESC-Menue */
} launcher_settings_t;
/* W646 MONQ-CLEAR: Stufen "Monitor image" (monitor_quality, wie hcfg.h SB_MONQ_*): 0..4, 4 = klare Bildroehre
 * (W664: auch Line of Contact, beide Spiele 5 Stufen) */
#define LCFG_MONQ_CLEAR 4
#define LCFG_MONQ_N_SB 5
#define LCFG_MONQ_N_LOC 5
/* W445 PHOTO-CINE-SELF: Standard und Raster wie der Client (hcfg.c, sb_photo.h SB_CSELF_*): 0 = aus, sonst LO..HI in STEP */
#define LCFG_CSELF_DEF 40
#define LCFG_CSELF_LO 10
#define LCFG_CSELF_HI 120
#define LCFG_CSELF_STEP 5
#define LCFG_CSELF_N (1 + (LCFG_CSELF_HI - LCFG_CSELF_LO) / LCFG_CSELF_STEP + 1)
static __inline int lcfg_cself_clamp(int v)
{
    if (v <= 0) { return 0; }
    if (v < LCFG_CSELF_LO) { v = LCFG_CSELF_LO; }
    if (v > LCFG_CSELF_HI) { v = LCFG_CSELF_HI; }
    return LCFG_CSELF_LO + (v - LCFG_CSELF_LO + LCFG_CSELF_STEP / 2) / LCFG_CSELF_STEP * LCFG_CSELF_STEP;
}
/* Listenindex im Launcher (0 = aus, 1.. = LO, LO+STEP, ...) */
static __inline int lcfg_cself_index(int v)
{
    v = lcfg_cself_clamp(v);
    return v ? 1 + (v - LCFG_CSELF_LO) / LCFG_CSELF_STEP : 0;
}

/* W290: wirksame Aufnahmegroesse (photo_size geprueft, sonst 4K) */
int lcfg_photo_size_eff(const launcher_settings_t *s);
/* W871 GRAIN-GIF-OPTS: Korn-GIF-Stufen (Launcher-Auswahl, Index 0..4 = 360/540/720/1080/Full), Dauer 1..3 s und
 * Dateigroessen-Schaetzung - W886: eine Regel mit dem Client in sb_ggif_opts.h (kSbGgifSize, sb_ggif_*_clamp,
 * sb_ggif_size_index, sb_ggif_estimate[_text]). */

/* W666 SB-EXTRAS: Auswahl "Look" (hoechstens einer) <-> fx_vaporwave/fx_retro. Lesen wie der Client: fx_retro > 0 hat
 * Vorrang (1 PS2, 2 Game Boy), sonst fx_vaporwave = 1 -> Vaporwave, sonst Aus. Schreiben immer exklusiv (die andere
 * Seite 0), damit Datei, ESC-Menue und Launcher dasselbe zeigen. fx_wireframe ist Geometrie und bleibt unabhaengig. */
enum { LCFG_LOOK_OFF, LCFG_LOOK_VAPOR, LCFG_LOOK_PS2, LCFG_LOOK_GB, LCFG_LOOK_N };
static __inline int lcfg_look(const launcher_settings_t *s)
{
    if (s->fx_retro == 1) { return LCFG_LOOK_PS2; }
    if (s->fx_retro == 2) { return LCFG_LOOK_GB; }
    return s->fx_vaporwave ? LCFG_LOOK_VAPOR : LCFG_LOOK_OFF;
}
static __inline void lcfg_look_set(launcher_settings_t *s, int look)
{
    s->fx_vaporwave = look == LCFG_LOOK_VAPOR ? 1 : 0;
    s->fx_retro = look == LCFG_LOOK_PS2 ? 1 : look == LCFG_LOOK_GB ? 2 : 0;
}

/* W131 SHADER-OPT2: Shader-Keys (Index in shx[]) */
enum {
    LSHX_SHADING, LSHX_FOG, LSHX_CON, LSHX_GAM, LSHX_SHARP, LSHX_BLOOM, LSHX_GLOW, LSHX_SPILL,
    LSHX_LIGHT, LSHX_EXPO, LSHX_TONE, LSHX_BTHR, LSHX_LWORLD, LSHX_LCKP, LSHX_FOCUS, LSHX_AA,
    LSHX_SSAO, LSHX_SAT, LSHX_TEMP, LSHX_LIFT, LSHX_CGAM, LSHX_GAIN, LSHX_SHADOW, LSHX_SOFT,
    LSHX_SUN, /* W471: shadow_sun (LoC Sonne/Schatten, Preset-Schluessel) */
    LSHX_LABEL, LSHX_N /* W153 HUD-LABEL-OPT */
};
const char *lcfg_shx_key(int i);
int lcfg_shx_default(int i);
/* W173 LAUNCHER-P4: Effekt-Keys (Index in fx[]) */
enum { LFX_SOFT, LFX_EMBERS, LFX_LIGHT, LFX_LCKP, LFX_INTERP, LFX_N };
const char *lcfg_fx_key(int i);

/* W173 LAUNCHER-P4: EIN Grafik-Preset (UX-Konzept 3.3, PO 7.11.2026); W626 GFX-SIMPLE (Nutzer 30.11., #171):
 * Original / Enhanced / Remastered (+ Vivid-Schalter, nicht bei Original) / Custom in SB und LoC gleich. Werte:
 * harness/src/sb_gfxpreset.h (dieselbe Tabelle wie im Client/ESC-Menue). Ein Preset-Code ist LGP_ORIGINAL..
 * LGP_REMASTERED, bei Enhanced/Remastered optional | LGP_VIVID (sb_gp_code_ok). Es besitzt shading + Shader-Werte +
 * Schatten, fx_*, monitor_fx, Breitbild-Raender, MSAA, Zusatzwerte (kSbGpExt) und in LoC loc_menu_glow. Nicht dabei:
 * Bildrate, Aufloesung/Render-Skalierung, Hz-Anpassung, Texturen (Seite Packs), hud_label_avoid, Cockpit-Ansicht.
 * Abgeleitet (kein eigener Schalter): remaster = hd_textures, fx_enhanced = irgendein Effekt > 0. */
enum { LGP_ORIGINAL = 0, LGP_ENHANCED = 1, LGP_REMASTERED = 2, LGP_CUSTOM = 3, LGP_VIVID = 4 /* Bit */ };
#define LGP_COL(c) ((c) & 3) /* Spalte des Preset-Codes (ohne Vivid-Bit) */
/* Schluessel-Index k (0..LGK_N-1): 0..LSHX_N-1 = shx[] (LSHX_LABEL gehoert nicht dazu), LGK_FX0.. = fx[]. */
#define LGK_FX0 LSHX_N
#define LGK_NOPT (LSHX_N + LFX_N) /* Optik-Schluessel (Shader + Effekte) */
#define LGK_MFX LGK_NOPT           /* W252: monitor_fx */
/* W266 PRESET-EDGE: Breitbild-Raender (Seite Anzeige) gehoeren zum Preset */
#define LGK_EDGE (LGK_NOPT + 1)  /* edge_mode */
#define LGK_EDGEW (LGK_NOPT + 2) /* edge_fade_width */
#define LGK_EDGES (LGK_NOPT + 3) /* edge_fade_strength */
#define LGK_N (LGK_NOPT + 4)
typedef unsigned long long lgp_mask_t; /* Bit k = Schluessel k */
/* W588 LOC-MENU-GLOW-UI: "Menu glow" (loc_menu_glow) gehoert in Line of Contact zur Preset-Erkennung, ist aber kein
 * Tabellen-Schluessel - darum ein Zusatzbit hinter LGK_N. Enhanced/Remastered verlangen 1, in Original ohne Wirkung. */
#define LGK_MGLOW LGK_N
#define LGP_MASK_MGLOW ((lgp_mask_t)1 << LGK_MGLOW)
/* W592 EDGE-AA: MSAA und interne Aufloesung sind ebenfalls Zusatzbits hinter LGK_N: jedes Preset verlangt
 * aa_msaa = sb_gp_msaa(Preset) (Original 0, Enhanced/Remastered 4) und aa_ss laut kSbGpExt. */
#define LGK_AAMS (LGK_N + 1)
#define LGK_AASS (LGK_N + 2)
#define LGP_MASK_AAMS ((lgp_mask_t)1 << LGK_AAMS)
#define LGP_MASK_AASS ((lgp_mask_t)1 << LGK_AASS)
/* W615 PRESET-MODERN: uebrige Zusatzwerte (kSbGpExt ohne aa_ss): Bit LGK_VIEW = Sichtweite, Bit LGK_MONQ = Monitorbild
 * (Seite Anzeige), Bit LGK_GX = Remastered-Feinregler (ohne eigenes Element; ESC-Feinregler, W626 ausgeblendet). */
#define LGK_VIEW (LGK_N + 3)
#define LGK_MONQ (LGK_N + 4)
#define LGK_GX (LGK_N + 5)
#define LGP_MASK_VIEW ((lgp_mask_t)1 << LGK_VIEW)
#define LGP_MASK_MONQ ((lgp_mask_t)1 << LGK_MONQ)
#define LGP_MASK_GX ((lgp_mask_t)1 << LGK_GX)
int *lcfg_gfx_ext_field(launcher_settings_t *s, int row); /* W615: Feld der Zusatzzeile row (kSbGpExt) */
int lcfg_gfx_ext_value(const launcher_settings_t *s, int row);
/* W615: Zahl der Zusatzwerte, die vom Preset p abweichen (Maske: Bits AASS/VIEW/MONQ/GX); *gx_n = davon ESC-only */
int lcfg_gfx_ext_diff(const launcher_settings_t *s, int p, lgp_mask_t lock, lgp_mask_t *mask, int *gx_n);
/* W592: Werte auf die Stufen der Oberflaeche abbilden (unbekannte landen auf der naechsten gueltigen Stufe) */
int lcfg_aa_msaa_clamp(int v);  /* 0, 2, 4, 8 */
int lcfg_aa_ss_clamp(int v);    /* 100, 150, 200 */
int lcfg_view_max(void);         /* W595: Maximum der Sichtweite im aktiven Spiel (SBV_MAX_SB / SBV_MAX_LOC) */
int lcfg_view_clamp(int v);      /* W595: 100..Maximum in 5er-Stufen */
/* W592: Kantenglaettungs-Modus gueltig (0..4, 6)? Sonst 0. */
int lcfg_aa_mode_ok(int v);
/* W592: Combo-Index <-> Wert (nicht Index = Wert): Modus 0,1,2,3,4,6 (6 Eintraege), MSAA 0,2,4,8, interne Aufloesung 100,150,200.
 * *_index: unbekannter Wert -> Eintrag 0 (Modus) bzw. naechste Stufe; *_value: ungueltiger Index -> Standard. */
#define LCFG_AA_N 6
#define LCFG_MSAA_N 4
#define LCFG_AASS_N 3
int lcfg_aa_mode_index(int v);
int lcfg_aa_mode_value(int idx);
int lcfg_aa_msaa_index(int v);
int lcfg_aa_msaa_value(int idx);
int lcfg_aa_ss_index(int v);
int lcfg_aa_ss_value(int idx);
/* Sollwert von loc_menu_glow im Preset-Code c fuer LoC: 1, -1 = egal (Original, ohne Wirkung) */
int lcfg_mglow_want(int c);
const char *lcfg_gfx_key(int k);              /* cfg-Name ("" = keiner) */
int lcfg_gfx_owned(int k);                    /* 1 = gehoert zum Preset */
int lcfg_gfx_value(const launcher_settings_t *s, int k);
int lcfg_gfx_preset_value(int c, int k);      /* Sollwert im Preset-Code c, -1 = nicht im Preset */
int lcfg_gfx_preset_value_loc(int c, int k, int loc); /* W471: dasselbe fuer ein Spiel (LoC-Original = Schatten an) */
/* Effect-Pack-Ausnahme: Maske der Schluessel, die ein aktives Effect Pack setzt (Name wie kSbFxParams). */
void lcfg_gfx_lock_key(lgp_mask_t *m, const char *key);
/* Erkanntes Preset (Code oder LGP_CUSTOM); gesperrte Schluessel zaehlen nicht. W476: LGP_CUSTOM auch, wenn
 * s->gfx_custom (Custom ausdruecklich gewaehlt, cfg launcher_gfx_custom=1; der Client ignoriert "launcher_*").
 * lcfg_gfx_match = Erkennung nur ueber die Werte. lcfg_gfx_apply mit einem Preset loescht die Wahl. */
int lcfg_gfx_preset(const launcher_settings_t *s, lgp_mask_t lock);
#define LCFG_KEY_GFX_CUSTOM "launcher_gfx_custom"
int lcfg_gfx_match(const launcher_settings_t *s, lgp_mask_t lock);
/* Abweichungen vom Preset-Code c (Anzahl bzw. Maske; ohne gesperrte). */
int lcfg_gfx_diff(const launcher_settings_t *s, int c, lgp_mask_t lock, lgp_mask_t *mask);
/* Basis von Custom: Code mit den wenigsten Abweichungen (Gleichstand: erster in kSbGpCode). */
int lcfg_gfx_base(const launcher_settings_t *s, lgp_mask_t lock);
/* W626: Vivid im aktuellen Zustand (erkanntes Preset bzw. Custom-Basis) an? */
int lcfg_gfx_vivid(const launcher_settings_t *s, lgp_mask_t lock);
/* W626: Vivid-Schalter - setzt nur die Vivid-Zeilen (Wert der Basis mit/ohne Vivid); nicht bei Original. 1 = geaendert */
int lcfg_gfx_vivid_set(launcher_settings_t *s, int on, lgp_mask_t lock);
/* Preset-Code c anwenden (alle Schluessel + Ableitungen; hud_label_avoid, hd_scale, Bildrate, Aufloesung bleiben). */
void lcfg_gfx_apply(launcher_settings_t *s, int c);
/* Ableitungen setzen: remaster = hd_textures = (remaster && hd_textures), fx_enhanced = irgendein fx > 0. */
void lcfg_gfx_normalize(launcher_settings_t *s);
/* Alte Dateien: remaster=1 + fx_enhanced=1 ohne fx-Werte -> Effekte des Presets Remastered (bis W626 "dezent"). */
void lcfg_gfx_migrate(launcher_settings_t *s);
/* W296 PRESET-ORIG: alte Datei (gfx_preset_rev < SB_GP_REV) mit dem bisherigen Original (Original-Optik,
 * interp_fps=120, fs_interp_match=1) -> interp_fps auto. Setzt danach gfx_preset_rev = SB_GP_REV. 1 = umgestellt. */
int lcfg_gfx_migrate_fps(launcher_settings_t *s);
/* W465 LOC-ENHANCED: aktives Spiel der Preset-Erkennung. set_loc = fester Wert (loest eine Bindung),
 * bind_game = folgt (*game == loc_value) (Oberflaeche: &g_game, LGAME_LOC). */
void lcfg_gfx_set_loc(int loc);
void lcfg_gfx_bind_game(const int *game, int loc_value);
int lcfg_gfx_loc(void);
/* W465: LoC - Optik-Schluessel (k < LGK_NOPT) auf die Enhanced-Spalte (Einmal-Umstellung alter user_loc.cfg). */
void lcfg_gfx_apply_loc_look(launcher_settings_t *s);
/* Effekt-Stufe = Effekte eines Presets (0 Original, 1 Enhanced, 2 Remastered; LoC nur 0/1, weil LoC-Remastered die
 * Effekte von Enhanced hat), LGP_CUSTOM = eigene Werte; gesperrte zaehlen nicht. */
int lcfg_fx_level(const launcher_settings_t *s, lgp_mask_t lock);
int lcfg_fx_levels(void); /* Zahl der Stufen im aktiven Spiel (SB 3, LoC 2) */
void lcfg_fx_apply_level(launcher_settings_t *s, int level);

void lcfg_defaults(launcher_settings_t *s);void lcfg_defaults(launcher_settings_t *s);
/* Datei parsen (gleiche Semantik wie hcfg: Sections egal, key=value,
 * # Kommentar). Unbekannte Keys ignoriert. 0 = geparst, 1 = fehlt. */
int lcfg_load_file(const char *path, launcher_settings_t *s);
/* W183 VR-FIX3: VR-Leistungs-Preset (1..3) anwenden / erkennen (0 = eigene) */
void lcfg_vr_preset_apply(launcher_settings_t *s, int preset);
int lcfg_vr_preset_match(const launcher_settings_t *s);
int lcfg_vr_preset_value(int preset, int k); /* k: 0 Aufloesung, 1 Bildrate, 2 Spiegel, 3 Aussenwelt, 4 Shading, 5 Monitor-RT */
/* Wie lcfg_load_file, zaehlt zusaetzlich die key=value-Zeilen (*keys,
 * darf NULL sein). Kaputte Zeilen (ohne '=') werden still uebersprungen:
 * eine teilweise lesbare Datei liefert trotzdem ihre gueltigen Keys. */
int lcfg_load_file_count(const char *path, launcher_settings_t *s, int *keys);
/* user.cfg schreiben; vorhandene fremde Zeilen/Kommentare bleiben erhalten.
 * 0 = ok, -1 = Schreibfehler. */
int lcfg_save_user(const char *path, const launcher_settings_t *s);
/* W402 PERGAME: flags LCFG_SAVE_NO_PATHS = SB-Spielpfade weder schreiben noch behalten (user_loc.cfg) */
#define LCFG_SAVE_NO_PATHS 1
int lcfg_save_user_ex(const char *path, const launcher_settings_t *s, int flags);
/* W259 SETTINGS-RESET: 3-Wege-Abgleich vor dem Schreiben. base = Dateistand
 * beim letzten Lesen/Schreiben durch den Launcher, disk = Dateistand jetzt
 * (beide als Einstellungen, fehlende Keys = base). Jeder verwaltete Key, den
 * die Oberflaeche seit base nicht geaendert hat (ui == base), uebernimmt den
 * Wert aus disk (z. B. im ESC-Menue mit "Als Standard speichern" gesichert);
 * geaenderte Keys behalten den Oberflaechenwert (Launcher gewinnt). Pfad-Keys
 * bleiben beim Launcher. Rueckgabe: Anzahl Keys, deren Wert sich in ui
 * dadurch geaendert hat. */
int lcfg_merge_external(launcher_settings_t *ui, const launcher_settings_t *base,
                        const launcher_settings_t *disk);
/* W79 INPUT-REAL: Spielerbetrieb-Block in user.cfg schreiben (ersetzt
 * vorhandene Zeilen dieser Keys, haengt fehlende an; fremde Zeilen bleiben):
 * replay_steps=, replay=, movie_skip=0, turbo_until_mode/frame=0,
 * screenshot_frame/every=0, audio_capture=0, window_hidden=0,
 * mouse_capture=1, input_focus_only=1, key_toggles=1, input_source=1, key_tap_queue=1,
 * input_test_hook=0. Aufruf beim Start
 * (GUI + CLI --start). 0 = ok, -1 = Schreibfehler. */
int lcfg_write_player_block(const char *path);
/* Block-Inhalt (Selbsttest/Anzeige): Anzahl, Key i (+ Wert). */
int lcfg_player_block_n(void);
const char *lcfg_player_block_key(int i, const char **value);
/* "k=v;k=v" anwenden (fuer --set; \; = maskiertes Semikolon).
 * Unbekannte Keys ignoriert. Immer 0. */
int lcfg_apply_set(launcher_settings_t *s, const char *set);
/* Verstaendliche Vorabpruefung: 0 = ok, 1 = Fehler (Text in err, aktive
 * Sprache via sb_lang; Fehlermeldungen sind Spielertexte). */
int lcfg_validate(const launcher_settings_t *s, char *err, size_t errcap);
/* W375 (#50): wie lcfg_validate; LCFG_V_NO_GAME = SB-Spieldaten (Abbild, Ordner, Programmdatei) nicht pruefen
 * (Speichern auf dem LoC-Tab: gemeinsame Grafik-/Anzeige-/Steuerungswerte ohne SB-Abbild). */
#define LCFG_V_NO_GAME 1
int lcfg_validate_ex(const launcher_settings_t *s, char *err, size_t errcap, int flags);
/* W172 LAUNCHER-P6: wirksame Programmdatei (Ordner-Modus mit leerem
 * xbe_path: <media_root>/default.xbe; sonst xbe_path). lcfg_save_user
 * schreibt diesen Pfad, Start/Kommandozeile nutzen ihn. */
void lcfg_xbe_effective(const launcher_settings_t *s, char *out, size_t cap);
/* W150 ISO-DIRECT: Spiel-Abbild pruefen (lesbar, XDVDFS, default.xbe,
 * Spielversion). 0 = ok (msg = "Image OK: <Fassung>"), sonst Fehlertext
 * (Sprachschluessel cfg.image_*) in msg. Pfad UTF-8. */
int lcfg_image_check(const char *image_u8, char *msg, size_t cap);
/* W369 LAUNCHER-XBE-PICK: Steht im Abbild-Feld ein entpackter Spielordner
 * (Ordner mit default.xbe) oder eine .xbe-Datei, gilt das als Ordner-Modus
 * (W172/W217). lcfg_image_check prueft dann die Programmdatei (0/4 wie beim
 * Abbild, 2 = keine gueltige XBE, 5 = Line of Contact -> Tab-Hinweis; 5 auch
 * bei einem LoC-Abbild). lcfg_image_as_folder: 1 = Ordner-Fall, dir =
 * Spielordner, xbe = Programmdatei. lcfg_image_folder_mode: verschiebt so
 * einen Pfad aus game_image nach media_root/xbe_path (1 = umgestellt).
 * lcfg_validate behandelt den Fall ebenso. */
int lcfg_image_as_folder(const char *p, char *dir, size_t dcap, char *xbe, size_t xcap);
int lcfg_image_folder_mode(launcher_settings_t *s);
/* W150: SHA-256 (hex) der default.xbe im Abbild. 1 = ok. */
int lcfg_image_xbe_sha256(const char *image_u8, char hex[65]);
/* W256 PACK-ANYVER: Klartext "Fits your game" zur Passung fit
 * (SB_PACK_FIT_*); made/active = Kurzname "Europe"/"USA" (oder ""/NULL).
 * Rueckgabe 1 = passt, 0 = passt nicht/ungeprueft. */
int lcfg_pack_fit_text(int fit, const char *made, const char *active,
                       char *out, size_t cap);

/* W231 US-LAUNCHER: Fassung des Spiels (aus sb_gamever, gleiche Pruefung wie
 * der Client). EU = unterstuetzte PAL-Fassung; US = bekannte NTSC-U-Fassung
 * (experimental, solange sb_gamever sie nicht als supported fuehrt);
 * US_OTHER = Steel Battalion mit Region NA, aber unbekannter Hash. */
enum { LCFG_ED_NONE = 0, LCFG_ED_EU = 1, LCFG_ED_US = 2, LCFG_ED_US_OTHER = 3,
       LCFG_ED_OTHER = 4 };
typedef struct {
    int edition;      /* LCFG_ED_* (NONE = nicht lesbar/kein Spiel gewaehlt) */
    int startable;    /* 1 = Launcher startet (EU, US) */
    int needs_allow;  /* 1 = Client braucht [expert] allow_ntsc_u=1 (US, nicht supported) */
} lcfg_gameinfo_t;
/* Einordnung eines Pruefergebnisses (rein, testbar). Argument: sb_gamever_t*. */
void lcfg_gameinfo_from(const void *gamever, lcfg_gameinfo_t *gi);
/* Spielertext zum Pruefergebnis (sb_gamever_t*): 1 = startbar (msg =
 * gui.image_ok[_us]), 0 = nicht (msg = cfg.image_version/_us_other). */
int lcfg_gamever_msg(const void *gamever, char *msg, size_t cap);
/* Fassung des eingestellten Spiels (Abbild oder Ordner-Modus) lesen.
 * 1 = gelesen, 0 = kein lesbares Spiel (gi->edition = LCFG_ED_NONE). */
int lcfg_game_info(const launcher_settings_t *s, lcfg_gameinfo_t *gi);
/* Spielstand-Ordner je Fassung: EU = base, US = base\us (getrennt, gleiche
 * Title-ID 43430002 -> sonst vermischt). Rein, testbar. */
void lcfg_hdd_for_edition(const char *hdd_base, int edition, char *out, size_t cap);
/* --set-Zusatz je Fassung an die Kette set (Kapazitaet cap) anhaengen:
 * US: allow_ntsc_u=1 (nur solange needs_allow) und hdd_root_us=<us_hdd_acp>
 * (";" maskiert als "\;"). EU/sonst: nichts. Rein, testbar. 0 = ok,
 * 1 = Kette zu lang (unveraendert). */
int lcfg_edition_set_args(const lcfg_gameinfo_t *gi, const char *us_hdd_acp,
                          char *set, size_t cap);
/* Sprachschluessel fuer einen Client-Exitcode (5 = Fassung unbekannt,
 * 8 = Profilpruefung fehlgeschlagen) je Fassung; NULL = keine Meldung. */
const char *lcfg_exit_msg_key(unsigned long code, int edition);
/* W150 USER-DATA: Pfad der Spieler-cfg (legacy: <client>/user.cfg,
 * Profil/portabel: <Datenordner>/user.cfg). */
void lcfg_user_cfg_path(const char *client_dir, char *out, size_t cap);
/* Verzeichnis anlegen (mit Eltern). 0 = ok, -1 = Fehler. */
int lcfg_mkdir_p(const char *dir);
/* Client-Ordner finden (sb_ldr.exe + sb_native.cfg): override (z. B.
 * --client-dir), sonst SB_HARNESS_DIR, sonst Exe-Ordner, sonst
 * SB_HARNESS_DIR_DEFAULT (Buildzeit). out = bester Ordner, has_ldr = 1
 * wenn sb_ldr.exe dort liegt. Rueckgabe 0 = mit Lader, 1 = ohne. */
/* W713 PROTON-DIAG: Herkunft des Client-Ordners (Kandidat) und Bericht ohne Pfade. */
enum { LCFG_CD_NONE = 0, LCFG_CD_OVERRIDE, LCFG_CD_ENV, LCFG_CD_EXE, LCFG_CD_BUILD, LCFG_CD_N };
int lcfg_client_dir_kind(void);                           /* LCFG_CD_* des zuletzt gewaehlten Ordners */
const char *lcfg_client_kind_name(int kind);              /* "--client-dir", "SB_HARNESS_DIR", "launcher folder", ... */
int lcfg_client_dir_report(char *out, size_t cap);        /* "client folder: ...; candidates: ..." */
int lcfg_build_dir_applicable(const char *dir, int under_wine); /* eingebauter Buildpfad unter Wine nicht (rein) */
int lcfg_find_client_dir(const char *override_dir, char *out, size_t cap,
                         int *has_ldr);

/* --- Profile (W47): benannte Einstellungs-Saetze --------------------- */
/* Profilname-Regel: 1..63 Zeichen aus [A-Za-z0-9_.-]. 1 = ok, 0 = nein. */
int lcfg_profile_name_ok(const char *name);
/* Pfad profiles/<name>.cfg im Client-Ordner (prueft den Namen).
 * 0 = ok, 1 = ungueltiger Name. */
int lcfg_profile_path(const char *client_dir, const char *name, char *out,
                      size_t cap);
/* Alle Profile alphabetisch auflisten (NULL-Eintraege moeglich: names[i]
 * wird nur bei i < Rueckgabe beschrieben). Rueckgabe = Anzahl (0 = keine).
 * Fehlt der Ordner, ist das kein Fehler (0, kein Eintrag). */
int lcfg_profile_list(const char *client_dir, char names[][64], int max);
/* Profil laden: Defaults -> Profil-Datei. 0 = ok, 1 = Fehler (Text in err).
 * Fehlende Datei und ungueltiger Name sind Fehler (anders als user.cfg,
 * die optional ist). */
int lcfg_profile_load(const char *client_dir, const char *name,
                      launcher_settings_t *s, char *err, size_t errcap);
/* Profil speichern (legt profiles/ bei Bedarf an, erhaelt fremde Zeilen
 * wie lcfg_save_user). 0 = ok, 1 = Fehler (Text in err). */
int lcfg_profile_save(const char *client_dir, const char *name,
                      const launcher_settings_t *s, char *err, size_t errcap);
/* Profil loeschen. 0 = ok, 1 = Fehler (Text in err). */
int lcfg_profile_delete(const char *client_dir, const char *name, char *err,
                        size_t errcap);
/* Standard-Profil (Name in profiles/standard.txt). get: 0 = gesetzt
 * (Name in name), 1 = keines. set: 0 = ok (Name muss existieren),
 * 1 = Fehler. set mit name=NULL/"" loescht die Markierung. */
int lcfg_profile_get_default(const char *client_dir, char *name, size_t cap);
int lcfg_profile_set_default(const char *client_dir, const char *name,
                             char *err, size_t errcap);

#ifdef __cplusplus
}
#endif
