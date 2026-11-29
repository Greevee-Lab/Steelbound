/* hcfg.c - Mini-INI-Parser (key=value, # Kommentar, [section] egal). */
#include "sb_crash.h" /* W279: sb_crash_cfg_key */
#include "hcfg.h"
#include "input_joy.h" /* W312: joy_calN */
#include "hlog.h"
#include "sb_edition.h"
#include "sb_userdata.h" /* W150 USER-DATA */
#include "sb_feedback.h" /* W188: SB_FEEDBACK_REPO_DEFAULT */
#include "sb_fpsrate.h" /* W223 FPS-RATES */
#include "sb_gfxpreset.h" /* W296 PRESET-ORIG: SB_GP_REV, altes Original */
#include "loc_rbn.h" /* W570: RBN_AUTO_LS_RTT_DEFAULT */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <windows.h>

hcfg_t g_cfg;

void hcfg_defaults(void)
{
    memset(&g_cfg, 0, sizeof g_cfg);
    /* W116: Standardpfade je Edition (sb_edition.h; private unveraendert) */
    strcpy_s(g_cfg.xbe_path, sizeof g_cfg.xbe_path, SB_DEFAULT_XBE_PATH);
    strcpy_s(g_cfg.media_root, sizeof g_cfg.media_root, SB_DEFAULT_MEDIA_ROOT);
    strcpy_s(g_cfg.hdd_root, sizeof g_cfg.hdd_root, "HDD");
    g_cfg.ntsc_u = 1; /* W230: USA-Fassung experimentell freigegeben */
    g_cfg.game_image[0] = 0;   /* W150: leer = Ordner-Modus (bisher) */
    g_cfg.version_check = 1;     /* W150: unbekannte Spielversion -> kein Start */
    g_cfg.loc_net = 1;           /* W286: System-Link-Netz-HLE (wirkt nur mit loc_boot=1) */
    g_cfg.loc_camp = 1;          /* W491: Kampagne im Xbox-Live-Modus (wirkt nur mit loc_live=1) */
    g_cfg.loc_camp_faction_swap = 1; /* W515 (#110): Seitenwechsel jederzeit (Enlistment Office immer offen) */
    strcpy_s(g_cfg.loc_net_addr, sizeof g_cfg.loc_net_addr, "auto");
    g_cfg.loc_net_port = 1000;
    strcpy_s(g_cfg.loc_net_peers, sizeof g_cfg.loc_net_peers, "auto");
    g_cfg.loc_net_rtt = 10;
    g_cfg.loc_net_nodelay = 1;   /* W322: TCP_NODELAY (nur LoC-Netz-HLE) */
    g_cfg.loc_net_leave_reset = 1; /* W350: Stromende eines Mitspielers = Verbindungsreset (Abgang wie XNet) */
    g_cfg.loc_route = 1;        /* W395 LOC-ROUTE: kuerzester Weg je Mitspieler, Wechsel im Spiel */
    g_cfg.loc_transport_open_hold = 3000; /* W409 LOC-MESH-KICK: OPEN halten, bis das eigene Spiel TCP 1000 annimmt */
    g_cfg.guest_wx = -1;         /* W339: W^X automatisch (LoC an, SB aus) */
    strcpy_s(g_cfg.loc_transport, sizeof g_cfg.loc_transport, "tcp"); /* W324: Original, bis abgenommen */
    g_cfg.loc_transport_proxy = 21000;
    g_cfg.loc_transport_gap = 15;
    g_cfg.loc_transport_qos = 100;
    strcpy_s(g_cfg.loc_lobby_room, sizeof g_cfg.loc_lobby_room, "loc");
    strcpy_s(g_cfg.loc_lobby_pilot, sizeof g_cfg.loc_lobby_pilot, "Pilot");
    strcpy_s(g_cfg.loc_lobby_role, sizeof g_cfg.loc_lobby_role, "auto");
    g_cfg.loc_sync_every = 150;  /* W297: LOCSYNC alle 150 Rahmen (nur mit loc_sync=1) */
    g_cfg.loc_ls_arbiter = 1;    /* LOC-LOCKSTEP-ARBITER: neuer Pufferregler im Lockstep-Rueckfall */
    g_cfg.im_lock_split = 1;     /* LOC-IM-LOCK: Snap-Einordnung und Textur-Hashes ohne ctx_lock */
    g_cfg.loc_rb_delay = 0;      /* W346: Eingabeverzoegerung mit loc_rb_input: 0 = adaptiv nach Umlaufzeit (2..3) */
    g_cfg.loc_menu_hz = 1; /* W377 LOC-MENU-FPS: LoC-Menues mit der Bildrate (Wiederholbild, phasenrichtig, nur bei freier GPU) */
    g_cfg.loc_vq_cache = 1; /* W377: VirtualQuery-Zwischenspeicher je Spielbild (Texturauffrischung, nur LoC) */
    g_cfg.loc_xb_prio = 1;  /* W391: Xbox-Threads ueber normal (nur LoC; fremde Last weicht vom Xbox-Kern aus) */
    g_cfg.loc_text_cache = 1; /* W377: LoC-Textebene nur bei geaendertem Inhalt neu hochladen, in die vorhandene Textur */
    g_cfg.loc_rb_input = !SB_EDITION_COMMUNITY || SB_LOC_PLAY; /* W346: Rollback intern standardmaessig an (je Mission ausgehandelt), Community mit SB_LOC_PLAY (W389: seit 0.3.0 Standard an, LoC fuer alle) */
    g_cfg.loc_pad_keys = 1;      /* W286: Ziffernblock/SPACE/Backspace/Enter auch an das Menue-Gamepad */
    g_cfg.loc_mouse = 1;         /* W341: Maus zielt in der LoC-Mission */
    g_cfg.save_check = 1;        /* W187 KIA-LOAD: Spielstaende pruefen/reparieren */
    g_cfg.host_dir_enum = 1;     /* W241 REPLAY-LIST: Host-Ordner auflisten (0 = alt, immer leer) */
    g_cfg.xlaunch_self = 1;      /* W186 RESET-TITLE: "Zurueck zum Titel" = Client-Neustart */
    g_cfg.xlaunch_replay = 0;    /* W186: Neustart-Kind ohne Replay-Kette */
    g_cfg.width = 2560;
    g_cfg.height = 1080;
    g_cfg.present_interval = 0;
    g_cfg.fps_limit = 120;
    g_cfg.window_hidden = 0;
    g_cfg.ui_thread = 1;
    g_cfg.window_mode = 0;      /* W81 WINMODE: Fenster (bisher) */
    g_cfg.alt_enter = 1;        /* W81: Alt+Enter = eigene Umschaltung */
    g_cfg.alt_enter_mode = 1;   /* W81: Alt+Enter aus dem Fenster -> randlos */
    g_cfg.win_resize = 1;       /* W81: Backbuffer folgt der Fenstergroesse */
    g_cfg.dpi_aware = -1;       /* W81: auto */
    g_cfg.fs_interp_match = 1;  /* W81: exklusiv Interp-Takt = Hz */
    g_cfg.winmode_alt_max = 8;  /* W81 Test */
    g_cfg.level = HLOG_INFO;
    g_cfg.syscall_trace = 0;
    g_cfg.hle_arity_check = 0; /* W162: Arity-Selbsttest + Zaehler aus */
    g_cfg.hlog_keep = 1;
    g_cfg.diag_states = 0;
    g_cfg.state_diag = 0;
    g_cfg.state_every = 1000;
    g_cfg.startup_diag = 0;
    g_cfg.combat_diag = 0;
    g_cfg.campaign_diag = 0; /* W63: DIAG(CAMPAIGN) aus */
    g_cfg.aimat_antiwindup = 1; /* W63: aimat-Anti-Windup an */
    g_cfg.poll_census = 0;
    g_cfg.nullcall_diag = 1;
    g_cfg.contig_diag = 0; /* W86: Blockliste aus (DIAG nur mit =1) */
    g_cfg.watch[0] = '\0'; /* WATCHDR aus (W41) */
    g_cfg.fair_cs = 1;
    g_cfg.thread_priorities = 1;
    g_cfg.resume_yield_ms = 2;
    g_cfg.safe_suspend = 1;
    g_cfg.safe_suspend_sync = 2; /* W119 LOADLOCK: SUSPMARK */
    g_cfg.diag_lock_model = 0;
    g_cfg.diag_lock_inject = 0;
    g_cfg.hlock_spin = 64;
    g_cfg.audio_setbuf_len = 1; /* W22: A/B-belegt (GetPos 621M->205K, Sil 88->0%) */
    g_cfg.seek_cache = 1; /* W22: A/B-belegt (t2 60->1%, Film 23->29/s) */
    g_cfg.bink_pause = 1;
    g_cfg.pause_diag = 0;
    g_cfg.tsc_freq = 1; /* W22: A/B-belegt (Film 45->182 s, e1 8/9) */
    g_cfg.audio_ring_clip = 1; /* W22: A/B-belegt (Feed 1,06x->1x, g2) */
    g_cfg.audio_bink_sync = 1; /* W205: initial ring overwrite and track start */
    g_cfg.audio_ring_underrun = 1; /* ISSUE-10: Doppelton nach Film-Stocken */
    g_cfg.audio_test_stall_at = 900; /* ISSUE-10 TEST: ~10 s Film (3 Stimmen) */
    g_cfg.audio_low_latency = 1; /* W205: bounded WASAPI queue */
    g_cfg.audio_bink_delay = 1; /* W205: movie epoch follows measured output */
    g_cfg.audio_ring_overwrite = 1; /* W83: A/B-belegt (Film-Stotterstellen, s. BERICHT W83) */
    g_cfg.audio_process_async = 1; /* W34: A/B-belegt (Lade-Pause 5,1 s -> <0,2 s, Ton per Orakel unveraendert) */
    g_cfg.tex_size_header = 1;
    g_cfg.im_ring = 1;
    g_cfg.res_refcount = 1;
    g_cfg.fatx_stale_extend = 1; /* W63 FATXSTALE */
    g_cfg.contig_alias_test = 0; /* TEST(W177) */
    g_cfg.host_hi_addr = 1; g_cfg.contig_hi_test = 0; /* W315 TEX-WHITE-AMD (Fix / Test) */
    g_cfg.contig_hi_place = 1; g_cfg.contig_lowq_test = 0; g_cfg.contig_img0_guard = 1; /* ISSUE-TEX (Fix / Test) */
    g_cfg.contig_noalias = 1; /* W177 FILM-WHITE: Contig ohne Low28-Ueberlappung (Fix, 0 = alt) */
    g_cfg.contig_free = 1; /* W214 SEQ-RENDER: Low28-Bild bei MmFreeContiguousMemory frei (Fix, 0 = alt) */
    g_cfg.contig_reuse = 1; /* W214 SEQ-RENDER: freigegebene Bloecke wiederverwenden (Fix, 0 = alt) */
    g_cfg.contig_reuse_ms = 2000; /* W214: Quarantaene */
    g_cfg.phys_exact = 1; /* W73 PHYSALIAS: Phys->Virt exakter Blockanfang zuerst (Fix) */
    g_cfg.hdr_hybrid = 1; /* W94 HDRSWAP: Hybrid-Header statt Tausch (Fix Absturz XCalculateSignatureBegin) */
    g_cfg.hdr_race_test = 0;
    g_cfg.xbox_blend = 1;
    g_cfg.ctx_lock = 1;
    g_cfg.tex_evict = 1;
    g_cfg.tex_cache_max = 2048; /* W63 TEXCACHE */
    g_cfg.tex_cache_lru = 1;    /* W63 TEXCACHE */
    g_cfg.tex_hdr_check = 1;    /* W63 TEXCACHE */
    g_cfg.tex_reuse_inval = 1;  /* W244 WASH-TEX (Fix, 0 = alt) */
    g_cfg.tex_throttle_retry = 1; /* W307 TEX-WHITE-UI (Fix, 0 = alt) */
    g_cfg.tex_fmt_first = 1; /* W383 LOC-GH-DATA (#60, Fix, 0 = alt) */
    g_cfg.tex_hud_guard = 1;      /* W345 HUDFREEZE (Fix, 0 = alt) */
    g_cfg.tex_up_budget = 12;     /* W307 DIAG: Upload-Drossel je Bild */
    g_cfg.tex_missing_mark = 0; g_cfg.interp_shots_sdelay = 45; /* W315 DIAG */
    g_cfg.rt_init_clear = 1;    /* W262 HD-PACK-ART (Fix, 0 = alt, 2 = DIAG magenta) */
    g_cfg.d3d_debug = 0; g_cfg.d3d_warp = 0; g_cfg.d3d_warp_core = 26; g_cfg.shader_nan_mark = 0; g_cfg.hd_mark = 0; /* W302 DIAG */
    g_cfg.post_sanitize = 1; /* W302 AMD-ARTIFACTS (Fix, 0 = alt) */
    g_cfg.rt_hazard_unbind = 1; /* W302 AMD-ARTIFACTS (Fix, 0 = alt) */
    g_cfg.tex_upload_guard = 1;
    g_cfg.screenshot_jpg = 1;
    g_cfg.memscan_every = 0;
    g_cfg.audio = 1; /* A7B: Standard an (s. BERICHT W12) */
    g_cfg.audio_capture = 1;
    g_cfg.hrtf_ptr = 0; /* W13: 0 = aus (A/B-belegt: 1 entfernt Nullcalls,
     * legt aber 0x2250C4-MMIO-Faults frei; erst mit MMIO-Audio (W12) -> 1) */
    g_cfg.audio_live = 1;
    g_cfg.audio_pan = 1;
    g_cfg.audio_freq = 1;
    g_cfg.audio_buflen = 1;
    g_cfg.sbc_momentary = 1; /* Master: Luke/Zuendung als Taster (Fix Missionsende nach Mech-Start) */
    g_cfg.ign_toggle_fix = 0; /* W404: 0 = Original (Kniff IGNITION+START erst nach Freischaltung); 1 = W52 Gate Bit 2 in jeder Mission */
    g_cfg.audio_caps_clamp = 1; /* W24: Fix Missionsende-Nullcall (Standard an) */
    g_cfg.audio_ithis_fix = 1; /* W89: Puffer-Stop/GetStatus am I-Wrapper (Standard an) */
    g_cfg.audio_loop_fix = 1; /* W89: Loop nur mit Play(LOOPING) (Standard an) */
    g_cfg.audio_pitch_range = 1; /* W89: weite Pitch-Klemme (Standard an) */
    g_cfg.audio_freq_xdk = 1; /* W343 ISSUE-46: Frequenz nach XDK-Grenzen (Standard an) */
    g_cfg.audio_eg = 1; /* W348: Huellkurven (SetEG, Multi-EG-Tonhoehe) wie MCPX (Standard an) */
    g_cfg.audio_reverb = 1; /* W348: I3DL2-Hall (Standard an) */
    g_cfg.audio_doppler = 1; /* W348: Doppler aus DS3D-Geschwindigkeiten (Standard an) */
    g_cfg.audio_headroom_xdk = 1; /* W348: Grundheadroom 2D-Stimmen -6 dB wie XDK (Standard an) */
    g_cfg.audio_limiter = 1; /* W348: Spitzenbegrenzer statt Hart-Clip (Standard an) */
    g_cfg.audio_reverb_test = -1; /* W348 TEST */
    g_cfg.audio_occlusion = 1; /* W356: I3DL2-Quelle Direktpfad + Obstruction/Occlusion (Standard an) */
    g_cfg.audio_hrtf = 0; /* W356: Kopfhoerer-HRTF (Launcher-Option "Kopfhoerer") */
    g_cfg.audio_surround = 1; /* W356: 5.1/7.1-Ausgabe, wenn das Geraet >= 4 Kanaele hat */
    g_cfg.audio_downmix = 1; /* W356: 5.1-Faltung ITU, normiert */
    g_cfg.audio_xact_sends = 1; /* W356: LoC-XACT Hall-Send/LFE/Lautstaerke je Cue wie die Bibliothek */
    g_cfg.audio_adpcm_lerp = 1; /* W89: ADPCM linear resamplen (Standard an) */
    g_cfg.audio_3d = 1; /* W89: DS3D-Distanzdaempfung (Standard an) */
    g_cfg.loc_audio = 1; /* W298 LOC-AUDIO: XACT-HLE (wirkt nur im LoC-Profil) */
    g_cfg.loc_wma = 1; /* W367 LOC-WMA: WMA-Soundtrack-Playlist ueber Media Foundation */
    g_cfg.volume_master = g_cfg.volume_music = g_cfg.volume_sfx = g_cfg.volume_voice = 100; /* W303 AUDIO-VOLUME */
    g_cfg.audio_menu_sfx = 1; /* W258: Menuetoene (snk_*.wav) per HLE statt stummem DirectMusic */
    g_cfg.audio_oneshot_fix = 1; /* W95: Einmal-Toene enden am Datenende (Standard an) */
    g_cfg.audio_filter = 1; /* W102: DLS2-Voice-Filter (Standard an, A/B W102_d1/W102_f1) */
    g_cfg.movie_skip = 0;
    g_cfg.tex_swz06 = 1;
    g_cfg.lin_tex_rect = 1;
    g_cfg.lin_rhw_range = 1;
    g_cfg.film_tex_keep = 1; /* W261 FILM-ALTTAB */
    g_cfg.rtt = 1; /* W23: RTT-Umleitung (Menue sichtbar, belegt W23_menu0/rtt1b) */
    g_cfg.rtt_readback = 1; /* W59 COMBAT: RT-Rueckschrieb (Zellenkarte -> Lock-On) */
    g_cfg.rtt_rb_sync = 2; /* W215 CULL-POPIN: Zellenkarte im selben Bild (2 = CPU-Raster, 1 = GPU-Rueckschrieb mit Warten) */
    g_cfg.rtt_rb_diag = 0; /* W215 CULL-POPIN: DIAG aus */
    g_cfg.rtt_rb_cpu_ofs = 0; /* W215: CPU-Raster-Versatz (1/256 px) */
    g_cfg.rtt_lock_stale = 1; /* W310 CAMPAIGN-END: CPU-gesperrte Textur auf alter RT-Datenadresse -> RT veraltet */
    g_cfg.rtt_stale = 1; /* W124 MAP-RETRY: veraltete RT-Eintraege nach Missions-Neustart nicht mehr sampeln */
    g_cfg.rtt_selfcopy = 1; /* W106 FX-HOLE: Selbst-Sampling liest RT-Kopie, Ziel bleibt das RT (Rauch-Hitzeflimmern stanzte sonst Loecher ins Cockpit) */
    g_cfg.rtt_selfclip = 1; /* W45 SIDESMEAR: Selbst-Sampling-Clip an (Seiten schwarz, Mitte unveraendert) */
    g_cfg.aspect_mode = 1; /* W18: 2D-Pillarbox + 3D-Hor+ (Regel S3.10, nie strecken) */
    g_cfg.edge_mode = 0; /* W107 EDGE-MODE: aus (volles Hor+) bis zum Nutzerentscheid */
    g_cfg.edge_fade_width = 12; /* W107: % der 4:3-Boxbreite */
    g_cfg.edge_fade_strength = 100; /* W107: % */
    g_cfg.cockpit_persp = 0; /* W191 UW-PERSP: Original */
    g_cfg.cockpit_persp_dist = 3000; /* W191: mm, Kamera 3 m zurueck bei 100 % (Tele; Near-Ebene am alten Auge) */
    g_cfg.cockpit_panini = 0; /* W191: Panini aus */
    g_cfg.cockpit_panini_d = 200; /* W191: d hoechstens 2,0 */
    g_cfg.cockpit_panini_frame = 1; /* W191: Rahmen halten */
    g_cfg.fx_wireframe = 0; /* W240 FX-EXPERIMENTAL: aus */
    g_cfg.fx_vaporwave = 0; /* W240 FX-EXPERIMENTAL: aus */
    g_cfg.cockpit_width = 0; /* W235 COCKPIT-WIDTH: Original (nicht gestreckt) */
    g_cfg.monitor_view = 0; /* W319 MONITOR-VIEW: aus (Original) */
    g_cfg.monitor_view_diag = 0;
    g_cfg.heli_call = 0; /* DIAG(ISSUE-GEO) */
    g_cfg.ent_dump = 0; /* DIAG(ISSUE-GEO) */
    g_cfg.heli_shots = 0; /* DIAG(ISSUE-GEO) */
    g_cfg.cockpit_hide = 0; /* W268 COCKPIT-HIDE: Original (Cockpit sichtbar) */
    g_cfg.replay_fx_live = 0; /* W299 REPLAY-FX: aus */
    g_cfg.cockpit_persp_pause = 1; /* W209: coherent pause replay */
    g_cfg.cockpit_persp_ref = 750; /* W191: mm, feste Ebene zwischen Radar (0,80 m) und Frontview (0,71 m) */
    g_cfg.cockpit_zoom = 100; /* W191: aus */
    g_cfg.m3d_census = 0; /* W25 MISSION3D: Missions-Zensus aus (DIAG) */
    g_cfg.sbar_diag = 0; /* W98 DIAG aus */
    g_cfg.sbar_skip_xp = 0; /* W98 DIAG aus */
    g_cfg.m3d_census_skip = 0; /* W98: Zensus-Draws ueberspringen (DIAG) */
    g_cfg.m3d_census_gate = 0; /* W36 MONITORVIEW: Zensus-Gate aus (DIAG) */
    g_cfg.loc_bbtex = 1; /* W285 LOC-RENDER: Backbuffer als Textur (nur LoC) */
    g_cfg.loc_bumpenv = 1; /* W285 LOC-RENDER: BUMPENVMAP-Naeherung (nur LoC) */
    g_cfg.loc_hatch_lights = 1; /* W495 HATCH-LIGHTS (#102): Monitorlichter fahren mit der Luke (nur LoC) */
    g_cfg.loc_fx_zadd = 1; /* W563 LOC-LIGHTS (#147): Effekt-Sprites mit z-Versatz c.x als P2 (Cockpit-Lampen, nur LoC) */
    g_cfg.loc_hatch_parentmove = 1; /* W567 LOC-MONFX (#146): W495-Korrektur nur bei bewegtem Elternteil (Lampen am Multimonitor, nur LoC) */
    g_cfg.loc_visq = 0; /* W297 LOC-MISSION: Sichtbarkeitstests wie bisher (1 Pixel); 1 = echt, 2 = alles sichtbar (DIAG, nur LoC) */
    g_cfg.loc_text_clear = 1; /* W297 LOC-MISSION: Textebene beim Clear leeren (nur LoC) */
    g_cfg.loc_vpreset = 1; /* W297 LOC-MISSION: Viewport-Reset bei SetRenderTarget (nur LoC) */
    g_cfg.loc_vismap = 1; /* W311 LOC-MISSION-RENDER: Sichtkarte synchron zurueckschreiben (nur LoC) */
    g_cfg.loc_short3 = 1; /* W311 LOC-MISSION-RENDER: SHORT3-Positionen (nur LoC) */
    g_cfg.loc_direct_present = 1; /* W320 LOC-PERF: LoC ohne Wiederhol-Presents (nur LoC) */
    g_cfg.loc_interp = 1; /* W323 LOC-INTERP: Zwischenbilder in der LoC-Mission (nur LoC) */
    g_cfg.loc_interp_anchor = 1; /* W340 LOC-FRAMES: Zustandszeit = Feld des Tick-Anfangs (nur LoC) */
    g_cfg.loc_interp_copy = 1; /* W340 LOC-FRAMES: BB-Kopie der Glow-Kette als Interp-Op (nur LoC) */
    g_cfg.loc_interp_dbg = 0; /* DIAG(W349) */
    g_cfg.loc_local_aim = !SB_EDITION_COMMUNITY || SB_LOC_PLAY; /* W376 LOC-LOCAL-AIM; 20.11.: intern an (Empfehlung W376); Community mit SB_LOC_PLAY (W389: seit 0.3.0 Standard) */
    g_cfg.loc_aim_diag = 0; /* DIAG(W376) */
    g_cfg.loc_dodge_diag = 0; /* DIAG(W380) */
    g_cfg.loc_rb_smooth = 1; /* W385 LOC-SMOOTH: Standard 1 nach Nachweis (Messreihe W385 K3-K6, Ruck der Korrektur ~E/3, synchron) */
    g_cfg.loc_rb_smooth_ms = 150;
    g_cfg.loc_rb_smooth_r = 7000; /* W385: Spieleinheiten ~ mm (Startabstand ~447 000, Ausweichen ~3000) */
    g_cfg.loc_rb_smooth_max = 20000;
    g_cfg.loc_rb_smooth_diag = 0; /* DIAG(W385) */
    g_cfg.loc_smooth_opp = 1; /* W387 LOC-SMOOTH-OPP: auto (Nutzerwunsch 20.11. "Standard an") */
    g_cfg.loc_smooth_opp_max = 2;
    g_cfg.loc_smooth_opp_vis = 20;
    g_cfg.loc_own_predict = 1; /* W390 LOC-OWN-PREDICT: eigene Lage D+1 Ticks voraus (Nachweis W390, Standard an) */
    g_cfg.loc_own_predict_ticks = 0;
    g_cfg.loc_own_predict_max_ms = 5;
    g_cfg.loc_own_predict_diag = 0;
    g_cfg.loc_own_predict_prep = 0;
    g_cfg.loc_pd_spec = 1; /* W393 LOC-PACING: Present-Takt wartet nie auf den Vorlauf (0 = alt: Ruhe abwarten/auslassen) */
    g_cfg.interp_pace_clock = 1; /* W393: stetige Bilduhr (Latenz weich nachgefuehrt), 1 = LoC, 2 = auch SB, 0 = alt */
    g_cfg.pace_vsync = 1; /* W393: mit present_interval=1 Bildtakt an den VBlank koppeln (LoC) */
    g_cfg.pace_diag = 0;
    g_cfg.frame_pacing = 1; /* W468: Monitor-Raster (SB Fenster/randlos, ganzzahliges Verhaeltnis) */
    g_cfg.pace_log = 0;
    g_cfg.pace_sim_mhz = 0;
    g_cfg.swap_flip = 0;
    g_cfg.interp_pace_up = 200; /* W393 TEST: Bilduhr hoechstens 20 % langsamer, wenn L steigt */
    g_cfg.interp_pace_hold = 0; /* W393 TEST: elastisches Halten (gemessen schlechter: 2,5-4x mehr gehaltene Bilder) */
    g_cfg.interp_pace_dn = 20;  /* W393 TEST: hoechstens 2 % schneller, wenn L faellt */
    g_cfg.loc_hud_predict = 1; /* W394 LOC-HUD-VIEW */
    g_cfg.loc_view_perframe = 1; /* W394 LOC-VIEW-PERFRAME (Nachweis W394 C3/C4, Standard an) */
    g_cfg.loc_vpf_repeat = 1;    /* W505 ISSUE-106: mit Eingabeprofil Zusatz-Schritt mit dem letzten Satz (sonst Sicht in Tick-Stufen) */
    g_cfg.loc_nv_bloom = 1;      /* W542 ISSUE-100: Nachtsicht in Enhanced mit Original-Bloom */
    g_cfg.loc_menu_glow = 1;     /* W581 LOC-MENU-BLOOM: Enhanced-Leuchten auch auf Menues (Original setzt keins) */
    g_cfg.toggle_dev_hold = 1;   /* W552 ISSUE-127: Geraete-Kippschalter ueber Fokusverlust halten */
    g_cfg.chat_kbd_only = 1;     /* W558 SBC-TOGGLES: Chatzeile pausiert nur die Tastatur */
    g_cfg.sbc_gap_hold = 2000;   /* W558 SBC-TOGGLES: Report-Aussetzer des Original-Controllers ueberbruecken (ms) */
    g_cfg.loc_hud_diag = 0; /* DIAG(W394) */
    g_cfg.loc_vpf_test = 0; /* TEST(W394) */
    g_cfg.loc_vpf_test_alt = 0; /* TEST(W394) */
    g_cfg.loc_aim_diag_from = 0;
    g_cfg.loc_aim_diag_n = 0;
    g_cfg.loc_ui_diag = 0; /* DIAG(W349) */
    g_cfg.loc_interp_rzalt = 1; /* W349 LOC-FRAMES-2: rawchg-Partner per Kamera-Pruefung (nur LoC) */
    g_cfg.loc_wlag_fix = 1; /* W412 LOC-WORLD-LAG: Himmel mit derselben vorhergesagten Kamera wie die Welt (Nachweis W412) */
    g_cfg.loc_tree_fix = 1; /* W506 ISSUE-105: Baeume in Zwischenbildern mit der Kamera der Welt (GitHub #105) */
    g_cfg.loc_stat_fix = 1; /* W415 LOC-STATIC-LAG: Gelaende in Zwischenbildern mit der Kamera der Welt bewegen (Nachweis W415) */
    g_cfg.ctrl_despike = 1; /* W439 (#78, Nutzerentscheid 22.11.): Ausreisser-Filter analoger Achsen (SBC, Joystick) an, 0 = Original */
    g_cfg.loc_ret_fix = 1; /* W439 LOC-RETICLE-JUMP (#78): exakt gezeichnete Fadenkreuz-Draws gegen B verschieben (Nachweis W439) */
    g_cfg.loc_mem_reclaim = 1; /* W493 LOC-MEMLEAK (#101): VB/IB-Daten bei Release zurueck an LOCMEM (Nachweis W493) */
    g_cfg.loc_mem_quar = 300; /* W493: Quarantaene freigegebener LOCMEM-Bloecke (Bilder) */
    g_cfg.loc_bloom_fast = 4; /* W507 LOC-BLOOM-LAG (#107): Bloom-Nachlauf mit Enhanced-Bloom 4x schneller (Nachweis W507) */
    g_cfg.loc_shadow_border = 1; /* W512 ISSUE-109: Schattenvergleich ausserhalb der Karte mit der Randfarbe (NV2A BORDER) */
    g_cfg.loc_shadow_dedupe = 1; /* W553 GROUND-FLICKER: kein eingefrorener Schattenpuffer einer frueheren Szene */    g_cfg.loc_shadow_dup_test = 0; /* W553 TEST */
    g_cfg.loc_shadow_eyeclip = 1; /* W553 GROUND-FLICKER: Schattenpass-Draws an der Augenebene homogen (kein Falten ueber den Puffer) */
    g_cfg.loc_bloom_frac = 1; /* W583 LOC-HIFPS-FX (#157): Enhanced-Bloom im Zwischenbild mit dem Bruchteil des Abkling-Schritts */
    g_cfg.interp_audit = 0; /* W594 INTERP-ALL DIAG */
    g_cfg.interp_clerp = 1; /* W594 INTERP-ALL: Shader-Konstanten zur Phase t */
    g_cfg.interp_alerp = 1; /* W594 INTERP-ALL: IM-Farbe/UV zur Phase t */
    g_cfg.loc_zft_fix = 1; /* W569 LOC-ZFIGHT (#150): Teile gleicher Tick-N-Matrix im Zwischenbild gleich zeichnen */
    g_cfg.loc_menu_bg = 1; /* W518b MENUBG: bildfuellende Menue-Hintergrundebene sichtbar (0 = wie vor W518 unsichtbar) */
    g_cfg.loc_ui2d_xform = 1; /* W546 (#137) FIX: LoC-Menue im 720er-Raum wie die Xbox (0 = Rohposition, bis 0.6.4) */
    g_cfg.loc_zenable = 1; /* FIX(ISSUE131,W549): ZENABLE = FALSE ohne Tiefentest (Kampagnenkarte) */
    g_cfg.loc_ui2d_bbtex = 1; /* FIX(ISSUE99,W549): ui2d-Draws nie im 1440er-Kompositionsraum */
    g_cfg.loc_audio_fpos = 1; /* FIX(ISSUE145,W568): Mischer-Abspielkopf in double (nur LoC) */
    g_cfg.loc_ui2d = 1; /* W518 ISSUE-111: LoC-UI-Programme (oPos = v0*cS+cO) immer 2D (gezoomte Einsatzkarte) */
    g_cfg.loc_stall_hold = 60; /* W519 STALLHOLD (#122): Stillstand im Spielstrom bis 60 s halten (Nachweis W519) */
    g_cfg.loc_ls_catchup = 125; /* W577 NET-JITTER (#155): Aufholen mit x1,25 statt x2 (nur lokales Tempo, Nachweis W577) */
    g_cfg.loc_ls_calm = 1; /* W577 NET-JITTER (#155): Stau-Zusatzrahmen erst ab zwei Stau-Phasen in 30 s (Nachweis W577) */
    g_cfg.loc_ret_mark = 1; /* W444 LOC-RETICLE-MARK (#78): Fadenkreuz-Teile ueber Form-Identitaet erkennen (Nachweis W444) */
    g_cfg.loc_sky_fix = 1; /* W435 LOC-SKY-LAG-REG (#74): Himmel auch mit der Sicht-Korrektur je Bild (Nachweis W435) */
    g_cfg.loc_sndloop_fix = 1; /* W413 LOC-SOUND-LOOP (#65): Ton nach dem Neurechnen mit der korrigierten Zeitlinie abgleichen */
    g_cfg.loc_sndloop_grace = 30; /* W413: Sicherheitsnetz, Ticks ohne Besitzer bis zum Stopp */
    g_cfg.loc_audio_loopcount = 1; /* W413: Schleifenzahl der XSB (direkte Eintraege einmal, Sound-Spuren 0/n/endlos) */
    g_cfg.loc_audio_3d_xsb = 1; /* W456: 3D-Abstaende aus Bank.xsb */
    g_cfg.loc_audio_eg = 1; /* W456: Huellkurven (Attack/Release) der Bank.xsb wie die XACT-Bibliothek */
    g_cfg.loc_interp_rawrzb = 1; /* W410 LOC-GFX-JITTER: rawlerp ruhender Welt-Draws per Matrix-Lerp (1 = LoC, 2 = auch SB, 0 = aus) */
    g_cfg.loc_interp_eyeblind = 1; /* W448 LOC-CHAFF-LOOK (#83): Netze mit allen Bezuegen hinter der Kamera im Zwischenbild exakt (nur LoC, Nachweis W448) */
    g_cfg.loc_interp_rejcam = 1; /* W340 LOC-FRAMES: unplausible Spruenge mit Kamera-Pruefung lerpen (nur LoC) */
    g_cfg.loc_widescreen = 0; /* W326 LOC-WIDE: 4:3 wie bisher (nur LoC) */
    g_cfg.loc_vdata_s = 1; /* W342 LOC-DISPLAY: UI-Grundformen per SetVertexData2s/4s (nur LoC) */
    g_cfg.loc_nodummy = 1; /* W297 LOC-MISSION: Schatten-Tiefenpass nicht in den Backbuffer (nur LoC) */
    g_cfg.loc_shading = 1; /* W285 LOC-RENDER: Shading-Pfad im LoC-Profil (nur LoC) */
    g_cfg.loc_rtuv = 1; /* W285 LOC-RENDER: RT-UV normiert/texel nach Bereich (nur LoC) */
    g_cfg.loc_lookstat = 0; /* DIAG(W358 LOC-LOOK) */
    g_cfg.loc_texfilt = 3; /* W358 LOC-LOOK, W363: Texturfilter/LOD-Bias des Spiels wie die NV2A (nur LoC) */
    g_cfg.loc_xact_rpc = 1; /* W363 LOC-ORIGINAL: RPC aus Bank.xsb */
    g_cfg.loc_swznorm = 1; /* W363 LOC-ORIGINAL: swizzled Texturen normiert (NV2A) */
    g_cfg.loc_lintexel = 1; /* W368 LOC-COCKPIT: Linear-Texturen mit Programm-UV texeladressiert (NV2A) */
    g_cfg.loc_vsod0 = 1; /* W358 LOC-LOOK: Vertex-Licht der P2-Programme (nur LoC; Nachweis L1) */
    g_cfg.loc_glow = 1; /* W285 LOC-RENDER: Glow-Komposition; W459: Standard 1 (Original: Replay/Demo mit Glow+Bloom+Korn) */
    g_cfg.loc_sblook = 0; /* W459: SB look (Experimental), nur LoC */
    g_cfg.loc_sblook_mask = 7; /* W459: Unterschalter Bit1 Bloom Hauptbild, Bit2 Bloom Lock-On-Kamera, Bit4 Bloom-Verstaerkung */
    g_cfg.loc_sblook_bloom = 150; /* W459: Bloom-Staerke bei SB look (%, wie bloom_strength; 200 waescht den Himmel aus) */
    g_cfg.gfx_loc_rev = 0; /* W465: fehlt = LoC-Spieler-cfg vor Enhanced (Client wendet Enhanced an) */
    g_cfg.shfx_flash_diag = 0; /* DIAG(W465) */
    g_cfg.loc_horp_comp = 1; /* W465: LoC 4:3 + Hor+: Komposition auf volle Breite */
    g_cfg.shadow_sun = -1; /* W466: LoC Sonnen-/Schattenkontrast in %, wirkt nur mit shade_shadow. W471: Preset-Schluessel,
                            * Standard 0 (= Original, Spalte 0); -1 = "fehlt in der cfg" bis zum Ende des Ladens (Migration
                            * eigener Werte: bis W471 galt ohne Eintrag 140), dann 0 */
    g_cfg.loc_shadow_sel = 3; /* W466: LoC-Schattenpuffer, Bit 1 gross (>=1024), Bit 2 klein */
    g_cfg.shfx_loc_lc = 130; /* W465: LoC-Leuchten nur ueber lokalem Mittel x 1,3 (Himmel leuchtet nicht) */
    g_cfg.shfx_loc_th = 60;  /* W465: LoC-Leuchten Schwelle max(R,G,B) 0,6 */
    g_cfg.shfx_flash_gain = 150; /* W465: LoC-Blitzlicht Verstaerkung */
    g_cfg.loc_census_draws = 300; /* W285 LOC-RENDER: Zensus nur in 3D-Bildern (DIAG, nur LoC) */
    g_cfg.vsh_color = 1; /* W50 WASH: oD0-Farbquelle an (Fix) */
    g_cfg.im_zero_explicit = 1; /* W54 TITLEBG2: explizites Null-Alpha transparent (Fix) */
    g_cfg.blend_alpha = 1; /* W56 RADAR: Alpha mitblenden (Xbox), nicht ersetzen */
    g_cfg.short2_raw = 1; /* W60 COCKPIT: SHORT2-UV roh (Texel), Monitor-Faces zeigen RT-Inhalt (Fix) */
    g_cfg.getstate_fix = 1; /* W60 COCKPIT: Get*-Shader-Stand aus den Set-Hooks (Fix) */
    g_cfg.rt_vp_clip = 1; /* W65 WORLDVIEW: Clip-Raum-Draws in RTs auf Spiel-Viewport (Fix, Gelaende im Hauptmonitor) */
    g_cfg.ps_texmode = 1; /* W65 WORLDVIEW: PS-Texturmodus Stufe 0 beachten (Fix, Zellenkarte/Gelaende) */
    g_cfg.tex_hash_fast = 1; /* W168 PERF-TICK */
    g_cfg.audio_setbuf_fast = 1; /* W168 PERF-TICK */
    g_cfg.pd_gw_nopri = 1; /* W168 PERF-TICK */
    g_cfg.swap_match_unlock = 1; /* W168 PERF-TICK */
    g_cfg.ip_cb_ring = 1; /* W174 PERF-M2: Standard 1 (W174_g1 dicht 1,29 -> 1,04 ms je Wiedergabe mit GPU-VB; verify W174_g2 510/510 diff=0) */
    g_cfg.ip_vb_gpu = 3; /* W174 PERF-M2: Standard 3 (W174_g1 M2 dicht 8,34 -> 1,29 ms GPU je Wiedergabe; verify W174_g2 510/510 diff=0) */
    g_cfg.ip_gdiag = 0; /* W174 DIAG */
    g_cfg.ip_match_compact = 1; /* W174 PERF-M2: Standard 1 (Selbstpruefung W174_m2: 25,4 Mio. Vergleiche abweichend=0; Zuordnung am Swap im dichten M2 schneller) */
    g_cfg.krnl_reg_cache = 1; /* W174 PERF-M2: Standard 1 (W174_c0b/c1 Testtakt M2 dicht: Tick-Last 27,4 -> 24,7 ms, Kern 16) */
    g_cfg.memreg_keep = 1; /* W417 SB-BRIEF-BLACK (#66): verdraengte Register-Eintraege behalten (wirkt erst nach Ring-Ueberlauf) */
    g_cfg.loc_rule_clipdump_block = 1; /* W420 LOC-CLIPDUMP: Nutzerentscheid 22.11., Standard an (Host-Regel) */
    g_cfg.loc_clip_diag = 0; /* W420 DIAG */
    g_cfg.loc_chat = 1;        /* W437 LOC-CHAT: Nutzerwunsch 22.11., Standard an (nur LoC online) */
    g_cfg.loc_chat_pos = 0;    /* W508 CHATBAR: auto (Seitenbalken, wenn vorhanden) */
    g_cfg.loc_chat_direct = 0; /* W437 TEST */
    g_cfg.loc_chat_test[0] = 0; /* W437 TEST */
    g_cfg.loc_play_mode = 1;      /* W440 LOC-LOBBY-MODES: eigene Lobbys Sim (Nutzerentscheid 23.11.) */
    g_cfg.loc_play_mode_test = 0; /* W440 TEST */
    g_cfg.loc_lobby_list = 1;      /* W443 LOC-LOBBY-LIST: Anzeige in der Suchliste (nur LoC online, oeffentlich) */
    g_cfg.loc_lobby_list_test = 0; /* W443 TEST */
    g_cfg.loc_aa_diag = 0;        /* W442 DIAG */
    g_cfg.loc_snchat = 1;            /* W446 STEELNET-CHAT: Nutzerwunsch 23.11., Standard an */
    g_cfg.loc_snchat_test[0] = 0;    /* W446 TEST */
    g_cfg.loc_chat_mission_sn = 0;   /* W474 CHATTABS: Nutzer 24.11. - steelnet-Chat im Match aus */
    g_cfg.loc_chat_mission_lobby = 1; /* W474 */
    g_cfg.loc_chat_mission_team = 1;  /* W474 (Team-Reiter noch nicht umgesetzt) */
    g_cfg.loc_lobby_join_delay = 0;  /* W446 TEST */
    g_cfg.loc_lobby_resume = 1;      /* W500 */
    g_cfg.loc_xnaddr_wait_ms = 6000; /* W548 */
    g_cfg.loc_dash_relaunch = 1;     /* W548 */
    g_cfg.loc_ipv6 = 1;              /* W521 */
    g_cfg.loc_host_migration = 1;    /* W520 (Experimental, Standard an) */
    g_cfg.loc_hostmig_rebuild = 0;   /* W523: Menue-Neuaufbau/Auto-Host aus (0.6.3; TEST/0.7.0) */
    g_cfg.loc_hostmig_mem = 1;       /* W540 HOSTMIG-MEM: Wechsel im Spielspeicher (unter loc_host_migration) */
    g_cfg.loc_lobby_cut = 0;         /* W500 TEST */
    g_cfg.loc_lobby_cut_mode = 0;
    g_cfg.loc_net_auto = 1;       /* W447 LOC-NET-AUTO: Netzmodus Auto (Nutzerentscheid 23.11.: Standard) */
    g_cfg.loc_auto_ls_rtt = RBN_AUTO_LS_RTT_DEFAULT;  /* W562 NET-DEFAULT: Auto = Lockstep, darueber Rollback; W570: Schwelle 500 ms (Steuerer-Entscheid 28.11., vorher 400) */
    g_cfg.loc_net_panel = 1;      /* W447/W453: Lobby-Infopanel unten rechts (Netzmodus, Verzoegerung, Ping, Modus, Regel) */
    g_cfg.loc_net_panel_test = 0; /* W447 TEST */
    g_cfg.loc_replay_help = 1;      /* W457: Bedienhilfe im LoC-Replay */
    g_cfg.loc_replay_ctrl_test = 0; /* W457 TEST */
    g_cfg.loc_lobby_widget = 1;      /* W460: Widget offene Lobbys (Hauptmenue/MatchMaking) */
    g_cfg.loc_lobby_widget_test = 0; /* W460 TEST */
    g_cfg.loc_lobby_widget_diag = 0; /* W460 DIAG */
    g_cfg.loc_menu_overview = 1;      /* W541 MENU-WIDGET */
    strcpy_s(g_cfg.loc_menu_overview_key, sizeof g_cfg.loc_menu_overview_key, "F1"); /* W541 */
    g_cfg.loc_menu_overview_test = 0; /* W541 TEST */
    g_cfg.loc_insignia_rt = 1; /* W422 LOC-INSIGNIA-PEN (Fix, nur LoC) */
    g_cfg.loc_ins_diag = 0; /* W422 DIAG */
    g_cfg.loc_zcache_alt = 1; /* W423 LOC-XSB-LOOP (Fix, nur LoC) */
    g_cfg.loc_boot_nopause = 1; /* W423 LOC-XSB-LOOP (Fix, nur LoC) */
    g_cfg.loc_boot_diag = 0; /* W423 DIAG */
    g_cfg.loc_save_alt = 1; /* W434 LOC-PILOT-LOST (Fix, nur LoC) */
    g_cfg.loc_save_selftest = 0; /* W434 DIAG */
    g_cfg.input_hold_test[0] = '\0'; /* W423 TEST */
    g_cfg.sb_allied_squads = 1; /* W424 SB-ALLIED-SQUADS (Gameplay, nur SB, Nutzerentscheid 22.11.: Standard an) */
    g_cfg.sb_ally_diag = 0; /* W424 DIAG */
    g_cfg.ip_ablate = 0; /* W174 DIAG */
    g_cfg.hlog_async = 1; /* W168 PERF-TICK */
    g_cfg.audio_decode_par = 4; /* W168 PERF-TICK */
    g_cfg.tex_inline_data = 1; /* W65 WORLDVIEW: Inline-XPR-Daten im Header-Block (Fix, Hangar-Texturen) */
    g_cfg.rt_scale = 1; /* W88 RENDER-RES: 1 = Xbox-Groesse (alt), 0 = auto, 2..4 = Faktor */
    g_cfg.rt_scale_min = 256; /* W88 RENDER-RES */
    g_cfg.rt_scale_dyn = 0;     /* Steuer 6.11. (V_C25p): aus - Umschalten legt RTs neu an (Spitzen, Pendeln); W146 hatte 1 (wirkt nur bei skalierten RTs, rt_scale != 1) */
    g_cfg.rt_scale_dyn_min = 2;
    g_cfg.rt_scale_dyn_hi = 70;
    g_cfg.rt_scale_dyn_lo = 45;
    g_cfg.rt_scale_dyn_keep = 0; /* PO: Standard aus bis gemessen; W165 GPU-COST2: Wechsel ohne Neuanlage (wirkt nur mit rt_scale_dyn=1) */
    g_cfg.tex_lock_guard = 1; /* W86 PHYSALIAS: Lock-Schreibbarkeitspruefung an (Fix) */
    g_cfg.wv_diag = 0; /* W65 WORLDVIEW: RT-Dumps der Welt aus (DIAG) */
    g_cfg.interp_fps = 120; /* W73 FPS-INTERP-2: Spieler-Standard 120 Bilder/s in der Mission (Tests: run_once.ps1 setzt 0) */
    g_cfg.interp_diag = 0;
    g_cfg.interp_verify = 0;
    g_cfg.interp_bsets = 2;  /* W125 TICK-PERF: 2 Reserve-Saetze (0 = alt) */
    g_cfg.interp_cockpit_cache = 0;     /* W146 GPU-COST: Cockpit-Cache aus bis Abnahme */
    g_cfg.interp_cockpit_cache_min = 16;
    g_cfg.interp_vb_kv = 1536;  /* W138: Standard (W137 §5, kein Neuanlegen beim Hangar-Oeffnen) */
    g_cfg.interp_gpu_q = 2;  /* W125 TICK-PERF: Grenze 2 Bilder (0 = alt) */
    g_cfg.interp_gpu_tight = 0; /* W125 TICK-PERF: 0 = aus */
    g_cfg.interp_bsets_nod = 1; /* W125 TICK-PERF: wirkt nur mit interp_bsets>0 */
    g_cfg.render_thread = 1; /* W126 RENDER-THREAD; W168 PERF-TICK: Standard 1 (ctx_lock-Warten des Spiel-Threads, verify 47/47 diff=0) */
    g_cfg.render_thread_core = -1; /* W126: frei */
    g_cfg.render_thread_emul = 1; /* W302 AMD-ARTIFACTS (Fix, 0 = alt) */
    g_cfg.present_decouple = 1; /* W138 PERF-FIX: Present-Takt-Thread (nur Echtzeit mit interp_fps>0) */
    g_cfg.present_core = -1; /* W138: frei */
    g_cfg.warm_gpu = 16;     /* W139 PERF-WARM: GPU-Takt in der Ladephase halten (0 = aus) */
    g_cfg.warm_gpu_mem = 2;  /* W139: Speicheranteil je Einheit */
    g_cfg.warm_gpu_pct = 85; /* W139: Ziel-GPU-Anteil je Bildperiode (60: Treiber bleibt in P8, W139_w6) */
    g_cfg.pd_gpu_wait = 50;     /* PO: bisheriger Wert bis gemessen; W165 GPU-COST2: Wartefenster bei GPU-Rueckstau in % der Bildperiode (W138: 50) */
    g_cfg.warm_gpu_soft = 1;    /* PO 7.11.: A/B P_W165s0/s1 (3440+4K): Retry-Spitzen 2->0, sonst gleich; W165 GPU-COST2: Bits 1 Entprellung (Retry-Blips ohne Last), 2 Start 1/8, 4 Last nach dem Bild */
    g_cfg.warm_gpu_delay = 100; /* W165: ms Ladephase vor der ersten Last */
    g_cfg.gpu_burn = 0; /* DIAG(PERF-SPIKE,W318) */
    g_cfg.interp_gpu_tight_imm = 30; /* W318 PERF-SPIKE: render_thread=0 (AMD-Weg) Grenze 1 ab 30-ms-Tick (0 = aus) */
    g_cfg.interp_bsets_imm = 4; /* W318 PERF-SPIKE: render_thread=0 (AMD-Weg) mit 4 Reserve-Saetzen (0 = wie interp_bsets) */
    g_cfg.shade_fast_first = 1; /* W371 LOC-PERF: kalter Shader-Cache -> schnell uebersetzen, voll im Hilfs-Thread (1 = nur LoC, 2 = immer, 0 = aus) */
    g_cfg.shade_fast_level = 0; /* W371: Stufe der schnellen Fassung (0 SKIP_OPTIMIZATION = Standard, 2,7x schneller als LEVEL3; 1 LEVEL0, 2 LEVEL1 - kaum schneller) */
    g_cfg.shade_par_compile = 1; /* W318 PERF-SPIKE: VS-Variantenpaar parallel uebersetzen (0 = alt) */
    g_cfg.warm_shaders = 1;  /* W139: Shader-Cache vorab laden/anlegen */
    g_cfg.warm_vbpre = 1;    /* W139: Tick-Puffer beim Start anlegen */
    g_cfg.shading = 1; /* W77 RENDER-QA: Shading-Pfad; Standard 1 seit 5.11. (Master, nach W112/W117/W121, Golden mission neu) */
    g_cfg.shade_mask = 31; /* W100: mit shade_psconst alle Ketten/2D korrekt (frueher 7, W77: Bit 8 (Ketten >= 5 Stufen) aus - Konstanten der Monitor-Komposition fehlen (Ueberbelichtung) */
    g_cfg.shade_scope = 0;
    g_cfg.shade_gpuvb = 1; /* W80 SHADE-PERF: nur bei shading=1 wirksam */
    g_cfg.shade_psconst = 1; /* W84 PSCONST, W100: Standard 1 (wirkt nur mit shading=1) */
    g_cfg.shade_dbg = 0; /* W100: DIAG */
    g_cfg.shade_ab = 0; /* W100: DIAG */
    g_cfg.shade_texskip = 1; /* W112: FIX(SHADE-BLOOM), wirkt nur mit shading=1 */
    g_cfg.vis_query = 1; /* W117: FIX(SHADE-M2), 1 = nur mit shading=1 */
    g_cfg.vis_query_all = 2; /* W304: FIX(FLARE-OCCL), Sonne + Licht-Flares echt */
    g_cfg.vis_zfar = 1; /* W477 SB-SUN-WHITEOUT: Testpunkt hinter der hinteren Ebene besteht den Tiefentest nicht (NV2A); 2 = TEST AMD-Klemmung */
    g_cfg.vis_ztest = 1; /* W304/W337: Testpunkte mit Tiefentest wie NV2A (W337: Sonne im Bild + frei belegt, M6) */
    g_cfg.p2_ztest = 1; /* W313 P2-ZTEST: FIX, P2-Draws in Spiel-RTs mit Tiefentest des Spiels wie NV2A (Feuer/Lichter nicht mehr durch Waende) */
    g_cfg.p2z_diag = 0; /* W313: DIAG(P2-ZTEST) */
    g_cfg.line_diag = 0; /* W352: DIAG(ISSUE-EMP) */
    g_cfg.proj_diag = 0; /* DIAG(ISSUE49) */
    g_cfg.specmat_diag = 0; /* DIAG(ISSUE36) */
    g_cfg.line_scale = 1; /* W352: FIX(ISSUE-EMP) Linien in skalierten Spiel-RTs 1 Xbox-Pixel breit */
    g_cfg.loc_line_bb = 1; /* W381: FIX(#59) LoC-Linien im Backbuffer 1 Xbox-Pixel breit */
    g_cfg.bloom_diag = 0; g_cfg.bloom_frame = 0; g_cfg.bloom_max = 4; g_cfg.bloom_every = 0; /* W112: DIAG(SHADE-BLOOM) */
    g_cfg.shade_shadow = 0; /* W100 RENDER-QA3: Schattenpuffer (nur shading=1); 0 bis die 120-FPS-Paarung mit dem Tiefenpass geklaert ist (W100_oni2: pairs=0) */
    g_cfg.shadow_diag = 0; g_cfg.shadow_ab = 0; /* W127: DIAG(SHADOWBUF) */
    g_cfg.shade_pbconst = 0; /* W80: Befund-Schalter, Standard aus */
    g_cfg.shade_cache = 1; /* W80 SHADE-PERF: Shader-Cache im Client-Ordner (nur bei shading=1) */
    g_cfg.shade_cfix = 1;
    g_cfg.im_uv_ot0 = 1; /* W84 TERRAIN-UV: Master 4.11. Standard 1 (Abnahme V_C3) */
    g_cfg.tex_mips = 1; /* W84 TEXMIP: Master 4.11. Standard 1 (Abnahme V_C3) */
    g_cfg.tex_addr = 0; /* W84 TEXADDR: Vorschlag 1 nach Master-Pruefung */
    g_cfg.dlg_text_upload = 1; /* W77 DLGTEXT, Standard 1 seit W85 (mit dlg_text_raster: Text sichtbar) */
    g_cfg.dlg_diag = 0; /* W85 DLGTEXT: Diagnose aus */
    g_cfg.dlg_text_raster = 1; /* FIX(DLGTEXT3,W85): rep stosd 0x196033 bleibt (mit dlg_text_upload=1) */
    g_cfg.dlg_text_clear = 1; /* FIX(DLGTEXT2,W97): Xbox-Clear loescht auch den CPU-Speicher der Textebene */
    g_cfg.dlg_text_rtsel = 1; /* FIX(DLG-TEXTOUT,W316): Text-Upload in den gesampelten RT-Slot */
    g_cfg.dlg_scene_diag = 0; /* DIAG(DLG-TEXTOUT,W316) */
    g_cfg.rq_perf = 0; /* W80 SHADE-PERF: Messung aus (DIAG) */
    g_cfg.rq_diag = 0; /* W77 RENDER-QA: Zensus aus (DIAG) */
    g_cfg.rq_every = 3000;
    g_cfg.flash_diag = 0;
    g_cfg.flash_pixel = 0;
    g_cfg.eye_clip_all = 0; /* W224: Option (H1), Standard aus - Tick-Bilder bitgleich */
    g_cfg.eyeclip_diag = 0;
    g_cfg.interp_shots = 0;
    g_cfg.interp_shot_ticks = 6;
    g_cfg.interp_shot_every = 0;
    g_cfg.interp_shot_max = 8;
    g_cfg.interp_maxjump = 0.5f;
    g_cfg.interp_eyefix = 1; /* FIX(W224 LINE-FLICKER) */
    g_cfg.interp_eyediag = 0;
    g_cfg.interp_hlerp = 0; /* W237 LINE-FLICKER2: Option, Standard aus (Nutzer-Gegenprobe offen) */
    g_cfg.interp_p2hom = 1; /* FIX(W429 M3-ROAD-FIX): P2 homogen lerpen (hlerp-Modus 3) + reject-Lockerung, nur SB */
    g_cfg.pf_max = 1; /* DIAG(POPIN,W91) */
    g_cfg.interp_inst = 1; /* FIX(POPIN,W91): Instanz-Zuordnung (A/B W91_r6 vs W91_r7) */
    g_cfg.interp_pass = 1; /* FIX(POPIN,W91): Mehrpass-Konsistenz */
    g_cfg.interp_guard = 0; /* W265 LINE-GUARD: Option (Dreieck-Waechter; in M1 netto neutral, Risse an Nachbarn - Nutzer-Gegenprobe offen) */
    g_cfg.interp_guard_ka = 4;
    g_cfg.interp_guard_ke = 20;
    g_cfg.interp_guard_diag = 0;
    g_cfg.interp_rhash = 0; /* W273 DIAG */
    g_cfg.interp_pass_exact = 1; /* FIX(W273 INTERP-RACE): zeigerunabhaengige Mehrpass-Konsistenz */
    g_cfg.interp_zcons = 1; /* FIX(W251 INTERP-GROUND): Tiefen-Konsistenz exakt/gelerpt je Ziel */
    g_cfg.interp_mode = 0; /* W295 WORLD-REPROJ: Standard Neuzeichnen (reproj nur experimentell) */
    g_cfg.reproj_tear = 2.0f; /* W295 */
    g_cfg.reproj_maxobj = 0.0f; /* W295: Pruefung verschlechterte das Vorhersagemass (0,53 -> 0,60), daher aus */
    g_cfg.interp_rawzc = 2; /* FIX(W284 INTERP-RAWCHG): rawchg/nomatch-Welt-Draws mit Kamera-Pruefung lerpen (2 = rawchg + nomatch) */
    g_cfg.interp_streak = 7; /* FIX(W294 LINE-STREAK): Kachel-/Gitter-Naehte in Zwischenbildern (Bits 1/2/4; M2 60 -> 4 Streifen, M4 7 -> 2) */
    g_cfg.interp_pair = 0; /* W317 INTERP-PAIR */
    g_cfg.interp_selfcopy = 1; /* FIX(W347 GHOST): RT-Selbstkopie als Interp-Op (Stoerzeilen im Zwischenbild-Stand) */
    g_cfg.interp_bbcam = 1; /* FIX(W347 GHOST): Billboards (Baeume) per Kamera-Drehpunkt lerpen (Doppelkanten beim Drehen, Steelbound#45) */
    g_cfg.interp_pair_diag = 0;
    g_cfg.interp_pair_thr = 0.004f;
    g_cfg.interp_pair_mov = 0.1f;
    g_cfg.im_fast = 1; /* W99 IM-PERF: schneller VB-Pfad (A/B W99_rt0s0/rt1s0b, L0a/L1a, Selbstpruefung W99_chk1) */
    g_cfg.draw_state_cache = 1; /* W253 DRAW-OPT: redundante Set-Aufrufe entfallen (Bild bitgleich, BERICHT_M2 W253) */
    g_cfg.im_strip_ib = 3; /* W264 DRAW-OPT2: Strips/Fans/Quads ueber festen Indexpuffer statt CPU-Expansion (Bit 0 ohne, Bit 1 mit Shading-Pfad) */
    g_cfg.im_cb_ring = 1; /* W253 DRAW-OPT: Draw-Konstanten im Ring statt Map(DISCARD) je Draw */
    g_cfg.blend_obj_cache = 1; /* W253 DRAW-OPT: Blend-Objekt-Tabelle */
    g_cfg.rtt_lookup_filter = 1; /* W204/W253 DRAW-OPT: RT-Adressfilter */
    g_cfg.im_end_reset = 1; /* W64 EDGE: IM-Batch nach End geschlossen (Fix, kein Geister-Quad im Hor+-Rand) */
    g_cfg.fx_blend_eq = 1; /* W90 FX-ORIG: Blend-Gleichung/-Farbe (Fix) */
    g_cfg.clear_xbflags = 1; /* W101/W177 CLEAR-XB: Xbox-Clear-Flags an (Nacht 8.11. P_N1cf: keine Kosten, Hilfetext korrekt) */
    g_cfg.fx_zfunc = 1; /* W90 FX-ORIG / W101 FRONT-HANGAR: Tiefenfunktion an - Front-Fenster-Quad (RT31-Welt) liegt LEQUAL auf gleicher Tiefe wie sein Tiefen-Quad: Hangar statt Schwarz bei offener Luke */
    g_cfg.tex_lockwatch = 1; /* W98 STARTSEQ-BARS: Fix (A/B W98_a1/a3) */
    g_cfg.remaster = 0; /* W103 REM-FRAME: [remaster] Standard AUS */
    g_cfg.hd_textures = 0;
    g_cfg.hd_scale = 4;
    g_cfg.fx_enhanced = 0;
    g_cfg.rem_ultrawide = 0;
    g_cfg.postfx = 0;
    g_cfg.hd_cache_mb = 1024;
    g_cfg.hd_cpu_nohash = 1; /* W123 FILM-FPS: Film-Uploads ohne Remaster-Hash */
    g_cfg.hd_zero_skip = 1; /* W288 PACK-ZERO-TEX: Null-Texturen nie ersetzen/dumpen */
    g_cfg.hd_manual = 1; /* W113 REM-TEXT: wirkt nur mit remaster=1 + hd_textures=1 */
    g_cfg.tex_dump = 0;
    g_cfg.remaster_dir[0] = '\0';
    g_cfg.tex_dump_dir[0] = '\0'; /* W582: leer = remaster_dir */
    g_cfg.pack_loader = 1; /* W148 PACK-LAUNCHER: Standard = Paket-Lader (ohne packs.json: Original) */
    strcpy_s(g_cfg.pack_list, sizeof g_cfg.pack_list, "packs/packs.json"); /* W148: relativ zu remaster_dir */
    g_cfg.pack_fx = 1; /* W151 EFFECT-PACK: Effect-Pack-Parameter anwenden */
    g_cfg.overlay = 1;                  /* W118: ESC-Overlay an (geschlossen zeichnet es nichts) */
    g_cfg.overlay_test[0] = '\0';       /* W118: Test-Hook aus */
    g_cfg.overlay_test_child[0] = '\0'; /* TEST(W590) */
    g_cfg.overlay_save_path[0] = '\0';  /* W118: leer = user.cfg */
    g_cfg.game_menu = 1;                /* W188: ESC = Spielmenue */
    g_cfg.pause_net = 1;                /* W357 LOC-PAUSE-NET */
    g_cfg.menu_pause = 1;               /* W188: ESC-Menue pausiert */
    g_cfg.keep_display_on = 1;          /* #113: Bildschirm bleibt waehrend des Spiels an */
    g_cfg.pause_live = 1;               /* W193: Standbild der Pause live neu zeichnen */
    strcpy_s(g_cfg.menu_peek_key, sizeof g_cfg.menu_peek_key, "H"); /* W193: H halten = Menue ausblenden */
    g_cfg.orig_hint = 0;                /* W278 ORIG-FLAG: Start-Hinweis aus (Spieler-cfg/Launcher setzen 1) */
    g_cfg.orig_once = 0;                /* W278 */
    strcpy_s(g_cfg.orig_key, sizeof g_cfg.orig_key, "SHIFT+F8"); /* W278: Live-Umschalttaste */
    g_cfg.alpha_welcome = SB_EDITION_COMMUNITY; /* W222: Alpha-Hinweis beim Start (Community 1, Private/Tests 0) */
    g_cfg.photo_mode = 1;               /* W195 PHOTO-MODE */
    g_cfg.photo_scale = 1;
    g_cfg.photo_aspect = 2;             /* W290: 4:3 wie Monitor (vorher 1 = weit, W195) */
    g_cfg.photo_cam_yaw = 35;
    g_cfg.photo_cam_pitch = 25;
    g_cfg.photo_cam_dist = 4;
    g_cfg.photo_rt_max = 8192;          /* W233 SHOT-8K-MONITOR */
    g_cfg.photo_aa = 2;                 /* W249 PHOTO-PIXEL: Kantenglaettung 2x2 */
    g_cfg.photo_view = 0;               /* W290 QUICK-SHOT: wie im Spiel */
    g_cfg.photo_cine_self = 40;         /* W428 PHOTO-CINEMATIC: eigene VT-Teile = Modell-Ursprung naeher als 4,0 m an der Kamera */
    g_cfg.save_delete_fix = 1;          /* W433 REPLAY-DELETE (Fix): RootDirectory-relative Oeffnungen, Ordner loeschen */
    g_cfg.save_delete_selftest = 0;     /* W433 DIAG */
    g_cfg.photo_size = 0;               /* W290: nicht gesetzt -> photo_scale > 1 bzw. 4K */
    g_cfg.photo_hud = 1;                /* W290: HUD im Foto */
    g_cfg.photo_fx = 1;                 /* W559 SHOT-POSTFX: Aufnahmen wie auf dem Bildschirm */
    g_cfg.replay_label = 1;            /* W290: Original */
    g_cfg.replay_logo = 1;
    g_cfg.watermark_media = 1;
    strcpy_s(g_cfg.feedback_repo, sizeof g_cfg.feedback_repo, SB_FEEDBACK_REPO_DEFAULT); /* W188 */
    strcpy_s(g_cfg.lang, sizeof g_cfg.lang, "en"); /* W142: [ui] lang */
    g_cfg.perf_hud = 0;                 /* W122: Leistungs-Overlay aus (Taste aktiv) */
    g_cfg.perf_hud_pos = 0;             /* W122: oben rechts */
    strcpy_s(g_cfg.perf_hud_key, sizeof g_cfg.perf_hud_key, "F2"); /* W122 */
    g_cfg.net_hud = 0;                  /* W374: Netz-Overlay aus (Taste aktiv) */
    g_cfg.net_hud_pos = 1;              /* W374: oben links */
    g_cfg.perf_log = 0;                 /* W122: DIAG aus */
    g_cfg.watermark = 0;                /* W219: aus (Spieler-cfg sb_player.cfg setzt 1) */
    g_cfg.perf_spike_ms = 0;            /* W122: 0 = 2x Zielbildzeit */
    g_cfg.perf_prof = 0;                /* W122: DIAG Profiler aus */
    g_cfg.perf_prof_heavy = 0;          /* W168: DIAG Schwelle schwerer Tick (0 = 28 ms) */
    g_cfg.perf_blk = 0;                 /* W125: DIAG Blockier-Zeitmesser aus */
    g_cfg.perf_gpass = 0;               /* W146: DIAG GPU je Pass aus */
    g_cfg.perf_gsplit = 0;              /* W125: DIAG GPU-Aufteilung aus */
    g_cfg.vr_enable = 0;                /* W134 VR-PROTO: Standard aus (bitgleich) */
    strcpy_s(g_cfg.vr_preview, sizeof g_cfg.vr_preview, "sbs");
    g_cfg.vr_runtime_json[0] = '\0';     /* leer = XR_RUNTIME_JSON / Registry */
    g_cfg.vr_seat_height = 0;
    g_cfg.vr_world_scale = 100;
    g_cfg.vr_ipd = 640;
    g_cfg.vr_fov = 0;
    g_cfg.vr_monitor_depth = 0;
    g_cfg.vr_relief = 150;
    strcpy_s(g_cfg.vr_sim, sizeof g_cfg.vr_sim, "keys");
    strcpy_s(g_cfg.vr_recenter_key, sizeof g_cfg.vr_recenter_key, "F8");
    g_cfg.vr_diag = 0;
    g_cfg.vr_shots = 0;
    g_cfg.vr_canvas = 1;                /* W164 VR-FIX2 (wirkt nur mit vr_enable=1) */
    g_cfg.vr_canvas_dist = 2500;
    g_cfg.vr_canvas_size = 1500;
    g_cfg.vr_preview_clean = 0;         /* W197: F2 auch im Spiegel-Fenster (wie am Desktop) */
    g_cfg.vr_pose_shots = 0;
    g_cfg.vr_diag_skip = 0;
    g_cfg.vr_world_depth = 1;
    g_cfg.vr_inst_depth = 1;
    g_cfg.vr_render_scale = 80;          /* W183 VR-FIX3 (Beleg BERICHT W183) */
    g_cfg.vr_refresh_hz = 0;
    g_cfg.vr_seat_forward = 300;
    g_cfg.vr_recenter_start = 1;
    g_cfg.vr_mirror = 1;
    g_cfg.vr_mirror_fit = 0;
    g_cfg.vr_mirror_res = 100;
    g_cfg.vr_world_tick = 1;
    g_cfg.vr_shading = 1;
    g_cfg.vr_due_ahead = 0;
    g_cfg.vr_idle_unfocused = 1;
    g_cfg.vr_rt_scale = 2;              /* = Preset Ausgewogen */
    g_cfg.vr_preset = 2;
    g_cfg.vr_frame_log = 0;
    g_cfg.vr_menu = 1;                  /* W197 VR-MENU (wirkt nur mit vr_enable=1) */
    g_cfg.vr_menu_dist = 1750;
    g_cfg.vr_menu_size = 1800;
    g_cfg.vr_menu_px = 1620;
    g_cfg.vr_menu_dim = 35;
    g_cfg.vr_hud_dist = 1000;
    g_cfg.vr_hud_size = 340;
    g_cfg.vr_hud_yaw = 26;
    g_cfg.vr_hud_pitch = 19;
    g_cfg.vr_menu_shots = 0;
    g_cfg.vr_shell = 1;                 /* W242 VR-SHELL (wirkt nur mit vr_enable=1) */
    g_cfg.vr_vignette = 80;
    g_cfg.vr_shell_diag = 0;
    g_cfg.perf_trace = 0;               /* W137: DIAG Bild-/Tick-Spur aus */
    g_cfg.contig_fast = 1;              /* W122: low_alloc mit Merkpunkt (0 = alt) */
    g_cfg.veh_oob_cmp = 1;              /* W321: FIX(OOB-CMP) (0 = alt) */
    g_cfg.mem_wc_strip = 1;             /* W123: WC/NOCACHE nicht ins Host-Mapping (0 = alt) */
    g_cfg.fx_alphakill = 1; /* W98 STARTSEQ-BARS: ALPHAKILL in der Mission (Fix) */
    g_cfg.fx_alphatest = 1; /* W90 FX-ORIG: Alpha-Test (Fix) */
    g_cfg.fx_ps_c0 = 1; /* W90 FX-ORIG: Effekt-PS (V0+C0)*T0 (Fix) */
    g_cfg.psconst_store = 1; /* ISSUE-LIGHT: Get/SetPixelShaderConstant wie XDK (Umgebungslicht nach Sonder-Material) */
    g_cfg.ps_mul_c0 = 1; /* W257 LOAD-VT-COLOR: PS V0*C0 (Drahtgitter-VT-Farbe, Fix) */
    g_cfg.fx_im_uv = 1; /* W90 FX-ORIG: IM-UV aus oT0-Quelle (Fix) */
    g_cfg.fx_soft = 0; /* W133 REM-FX: Effekt-Optionen = Original */
    g_cfg.fx_embers = 0;
    g_cfg.fx_light = 0;
    g_cfg.fx_light_cockpit = 0;
    g_cfg.fx_interp = 0;
    g_cfg.fxr_ab = 0;
    g_cfg.fxr_diag = 0;
    g_cfg.monitor_fx = 1; /* W105 MONITOR-FX: Original-Monitoreffekte */
    g_cfg.monitor_grain = 100;
    g_cfg.monitor_quality = 0; /* W539 MONITOR-Q: Original */
    g_cfg.monitor_glitch = 100;
    g_cfg.shade_mfx = 1; /* W121 SHADE-FX: Korn-Wash im Shading-Pfad (Fix, nur shading=1) */
    g_cfg.world_fog = 100; /* W121 SHADE-FX: Optionen = Original */
    g_cfg.world_contrast = 100;
    g_cfg.world_gamma = 100;
    g_cfg.world_sharpen = 0;
    g_cfg.bloom_strength = 100;
    g_cfg.cockpit_glow = 0;
    g_cfg.cockpit_spill = 0;
    g_cfg.cockpit_light = 100;
    g_cfg.vis_query_live = 1; /* W121/2 FIX: Sichtbarkeitstest auch bei Shading per ESC-Menue */
    g_cfg.shade_live_reset = 1; /* W121/2 FIX: Bloom-Akkumulatoren beim Pfadwechsel leeren */
    g_cfg.world_focus = 100; /* W121/2: Fokus-Unschaerfe Original */
    g_cfg.world_exposure = 100; /* W121/2: Optionen = Original */
    g_cfg.tonemap = 0;
    g_cfg.bloom_threshold = 0;
    g_cfg.light_world = 100;
    g_cfg.light_cockpit = 100;
    g_cfg.aa_mode = 0; /* W131 SHADER-OPT2: alles Original/aus */
    g_cfg.ssao = 0;
    g_cfg.color_sat = 100;
    g_cfg.color_temp = 0;
    g_cfg.color_lift = 0;
    g_cfg.color_gamma = 100;
    g_cfg.color_gain = 100;
    g_cfg.shadow_soft = 0;
    g_cfg.hud_label_avoid = 0; /* W153 HUD-LABEL-OPT: Standard Original (kein Patch) */
    g_cfg.vis_query_async = 1; /* W138: Standard (W137 §4: Kampf p99 10,44 -> 9,63; 1 Bild Latenz der Blendung) */
    g_cfg.vis_query_fresh = 1; /* W511 SB-SUN-WHITEOUT */
    g_cfg.bb_depth_srv = 0;
    g_cfg.ssao_view = 0;
    g_cfg.shfx_ab = 0;
    g_cfg.shot_mission = 0;
    g_cfg.shfx_diag = 0;
    g_cfg.fx_diag = 0; /* W90 FX-ORIG: Effekt-Zensus aus (DIAG) */
    g_cfg.fx_shots = 0; /* W90 FX-ORIG: Effekt-Bilder aus (DIAG) */
    g_cfg.drawdrop_diag = 0; /* W60 COCKPIT: Draw-Verwurf-DIAG aus (DIAG) */
    g_cfg.label_diag = 0; /* W153 HUD-LABEL: Etikett-DIAG aus */
    g_cfg.mon_dummy_nodepth = 1; /* W36 MONITORVIEW: Dummy-Tiefenpass ohne BB-Depth (Fix an) */
    g_cfg.mon_color_default = 1; /* W36 MONITORVIEW: Roh-Farbwerte -> Weiss (Fix an) */
    g_cfg.vsh_dump = 0; /* W38 VSH2D: VS-Mikrocode-Dump aus (DIAG) */
    g_cfg.vsh_emul = 1; /* W38 VSH2D: VSH-Emulation an (exakte oPos) */
    g_cfg.xbox_transform = 1; /* W25: Xbox-SetTransform-States (belegt: Spiel nutzt 0/1) */
    g_cfg.vsconst_mirror = 1; /* W25: VS-Konstanten-Spiegel (Original schreibt ihn, Fast nicht) */
    g_cfg.m3d_vs_mvp = 1; /* W25: MVP aus VS-Konstanten c98-c101 (Master-Prüfung V_W25a/b 8/9: Cockpit sichtbar, Titel/Menü/Film unverändert) */
    g_cfg.stall_loadpause = 1; /* W32: bekannte Lade-Pause als LOAD-PAUSE statt STALL */
    g_cfg.rs_colormask = 1; /* W33: COLOR_MASK abbilden (A/B-geprüft, s. BERICHT W33) */
    g_cfg.rs_stencil = 1; /* W33: Stencil-States abbilden (A/B-geprüft, s. BERICHT W33) */
    g_cfg.outwrite = 0; /* A8: Mapper allein (A/B C/D/F); 1 = alter Pfad */
    g_cfg.outwrite_frame = 80000;
    g_cfg.mouse_aim = 1;
    g_cfg.mouse_sight = 0;
    g_cfg.mouse_sens = 4;
    g_cfg.mouse_invert_x = 0;
    g_cfg.mouse_invert_y = 0;
    g_cfg.mouse_buttons = 1;
    g_cfg.input_diag = 0;
    g_cfg.mouse_capture_outside_mission = 0;
    g_cfg.mouse_capture = 0;    /* W79: Spieler-Standard per Launcher (user.cfg) */
    g_cfg.input_focus_only = 0; /* W79 */
    g_cfg.input_rec_log = 0; /* keine Eingaben loggen (Nutzerregel) */
    g_cfg.key_toggles = 0;      /* W79 */
    g_cfg.mouse_mode = 0;       /* W87: 0 = relativ (alt); Launcher schreibt absolute */
    g_cfg.aim_diag = 0;         /* W87: DIAG(AIMSTEP) aus */
    g_cfg.slide_assist = 8;     /* W380 LOC-DODGE: Ausweich-Hilfe, Polls (0 = aus, Original-Tastenverhalten) */
    g_cfg.toggle_assist = 1;    /* W87: wirkt nur mit key_toggles=1 (Spielerbetrieb) */
    g_cfg.startseq_shots = 0;   /* W87: DIAG(STARTSEQ)-Bilder aus */
    g_cfg.input_source = 0;     /* W79: 0 = GetAsyncKeyState (alt) */
    g_cfg.input_test_hook = 0;  /* W79: Test-Hook aus */
    g_cfg.key_tap_queue = 0;    /* W92: 0 = alt (Tipper verschmelzen); Launcher schreibt 1 */
    g_cfg.sbc_usb = 0; /* W75: USB-Controller/Fixture aus (Default = Tastatur) */
    g_cfg.sbc_axis_arb = 1;      /* W128: zuletzt aktives Geraet gewinnt (nur sbc_usb=1) */
    g_cfg.sbc_mouse_off = 1;     /* W128: Maus-Achsen aus bei aktivem Controller */
    g_cfg.sbc_mouse_buttons = 1; /* W128: Maustasten bleiben */
    g_cfg.sbc_arb_dead = 8;
    g_cfg.sbc_mouse_wake = 3;
    g_cfg.pad_axis_arb = 1;   /* W132: Pad gegen Maus "zuletzt aktives Geraet gewinnt" */
    g_cfg.pad_mouse_off = 0;  /* W132: Maus bleibt parallel (Arbitrierung) */
    g_cfg.pad_arb_dead = 8;
    g_cfg.pad_mouse_wake = 3;
    g_cfg.pad_dz_stick = 0;  /* W143: 0 = Profil-Totzonen unveraendert */
    g_cfg.pad_dz_trig = 0;
    g_cfg.aim_assist = 0;       /* W236 AIM-ASSIST: Standard Original */
    g_cfg.aim_assist_edge = 80;
    g_cfg.stick_aim = 0;        /* W271 STICK-RELATIVE: Standard Position */
    g_cfg.stick_aim_sens = 4;
    g_cfg.stick_aim_accel = 0;
    g_cfg.auto_gear = 0;
    g_cfg.sbc_autocal = 1;     /* W128 (Key sbc_cal): Ruhelage beim Start erfassen */
    g_cfg.sbc_axis_dead = 6;
    g_cfg.sbc_pedal_dead = 16;
    g_cfg.sbc_fixture[0] = '\0';
    g_cfg.input_profile[0] = '\0'; /* W76: leer = Legacy-Belegung */
    g_cfg.screenshot_frame = 0;
    g_cfg.screenshot_every = 0;
    g_cfg.screenshot_max = 400;
    g_cfg.replay[0] = '\0';
    g_cfg.replay_steps[0] = '\0';
    g_cfg.replay_autoplay[0] = '\0'; /* W254 REPLAY-LAUNCHER */
    g_cfg.replay_camera = -1;
    g_cfg.replay_mouse_exit = 0; /* W299 REPLAY */
    g_cfg.focus_click_eat = 1;   /* W299 REPLAY */
    g_cfg.replay_autoplay_shots = 0;
    g_cfg.mission_autostart = -1; /* W272 ALPHA-TEST */
    g_cfg.mission_vt = -1;
    g_cfg.mission_difficulty = -1;
    g_cfg.mission_skip_intro = 0;
    g_cfg.mission_nav_name[0] = 0;
    g_cfg.mission_autostart_shots = 0;
    g_cfg.campaign_chain = 0; /* W303 CAMPAIGN-CHAIN */
    g_cfg.campaign_chain_branch = 0;
    g_cfg.campaign_chain_hold = 150;
    g_cfg.campaign_chain_load = 0;
    g_cfg.campaign_chain_exit = 10;
    g_cfg.campaign_chain_shots = 1;
    g_cfg.campaign_chain_chapter = 0;
    g_cfg.video_export[0] = '\0'; /* W255 VIDEO-EXPORT */
    g_cfg.video_width = 1920;
    g_cfg.video_height = 1080;
    g_cfg.video_fps = 30;
    g_cfg.video_kbps = 0;
    g_cfg.video_audio = 1;
    g_cfg.video_hw = 1;
    g_cfg.video_interp = 1;
    g_cfg.turbo_until_frame = 0;
    g_cfg.turbo_until_mode = 0;
    g_cfg.vblank_qpc = 1; /* W73: QPC-Zeitbasis (gleichmaessige 33,3-ms-Fenster, Spieler-Standard; wirkt nur mit vblank_hz>0) */
    g_cfg.game_tick = 30; /* W234 PAL50: Standard 30 Ticks/s */
    g_cfg.film_diag = 0; /* TEST(PAL50,W234) */
    g_cfg.vblank_hz = 60; /* W48 REALTIME: Spieler-Standard = Xbox-Echtzeit; Tests via run_once.ps1 (vblank_hz=0) */
    g_cfg.speed_guard = 1; /* W550 (#97): Spieltempo/Zeitbasis pruefen */
}

/* W103 REM-FRAME: [remaster]-Keys (eigene Funktion, set_key-Kette ist lang). */
static int set_key_remaster(const char *k, const char *v)
{
    if (strcmp(k, "remaster") == 0) { g_cfg.remaster = atoi(v); }
    else if (strcmp(k, "hd_textures") == 0) { g_cfg.hd_textures = atoi(v); }
    else if (strcmp(k, "hd_scale") == 0) { /* 2 oder 4; 0 = alt (W111 Auswahl) -> wirkt wie 4 mit Freigaben (W114) */
        g_cfg.hd_scale = (v[0] == '0' && atoi(v) == 0) ? 0 : ((atoi(v) == 2) ? 2 : 4);
    }
    else if (strcmp(k, "fx_enhanced") == 0) { g_cfg.fx_enhanced = atoi(v); }
    else if (strcmp(k, "ultrawide") == 0) { g_cfg.rem_ultrawide = atoi(v); }
    else if (strcmp(k, "postfx") == 0) { g_cfg.postfx = atoi(v); }
    else if (strcmp(k, "hd_cache_mb") == 0) { g_cfg.hd_cache_mb = atoi(v); }
    else if (strcmp(k, "hd_cpu_nohash") == 0) { g_cfg.hd_cpu_nohash = atoi(v); }
    else if (strcmp(k, "hd_zero_skip") == 0) { g_cfg.hd_zero_skip = atoi(v); }
    else if (strcmp(k, "hd_manual") == 0) { g_cfg.hd_manual = atoi(v); }
    else if (strcmp(k, "tex_dump") == 0) { g_cfg.tex_dump = atoi(v); }
    else if (strcmp(k, "remaster_dir") == 0) { strcpy_s(g_cfg.remaster_dir, sizeof g_cfg.remaster_dir, v); }
    else if (strcmp(k, "pack_loader") == 0) { g_cfg.pack_loader = atoi(v); }
    else if (strcmp(k, "pack_list") == 0) { strcpy_s(g_cfg.pack_list, sizeof g_cfg.pack_list, v); }
    else if (strcmp(k, "pack_fx") == 0) { g_cfg.pack_fx = atoi(v); }
    else { return 0; }
    return 1;
}

/* W134 VR-PROTO: [vr]-Keys (flach, Praefix vr_). */
static int set_key_vr(const char *k, const char *v)
{
    if (strncmp(k, "vr_", 3) != 0) { return 0; }
    if (strcmp(k, "vr_enable") == 0) { g_cfg.vr_enable = atoi(v); }
    else if (strcmp(k, "vr_preview") == 0) { strncpy_s(g_cfg.vr_preview, sizeof g_cfg.vr_preview, v, _TRUNCATE); }
    else if (strcmp(k, "vr_runtime_json") == 0) { strncpy_s(g_cfg.vr_runtime_json, sizeof g_cfg.vr_runtime_json, v, _TRUNCATE); }
    else if (strcmp(k, "vr_seat_height") == 0) { g_cfg.vr_seat_height = atoi(v); }
    else if (strcmp(k, "vr_world_scale") == 0) { g_cfg.vr_world_scale = atoi(v); }
    else if (strcmp(k, "vr_ipd") == 0) { g_cfg.vr_ipd = atoi(v); }
    else if (strcmp(k, "vr_fov") == 0) { g_cfg.vr_fov = atoi(v); }
    else if (strcmp(k, "vr_monitor_depth") == 0) { g_cfg.vr_monitor_depth = atoi(v); }
    else if (strcmp(k, "vr_relief") == 0) { g_cfg.vr_relief = atoi(v); }
    else if (strcmp(k, "vr_sim") == 0) { strncpy_s(g_cfg.vr_sim, sizeof g_cfg.vr_sim, v, _TRUNCATE); }
    else if (strcmp(k, "vr_recenter_key") == 0) { strncpy_s(g_cfg.vr_recenter_key, sizeof g_cfg.vr_recenter_key, v, _TRUNCATE); }
    else if (strcmp(k, "vr_diag") == 0) { g_cfg.vr_diag = atoi(v); }
    else if (strcmp(k, "vr_shots") == 0) { g_cfg.vr_shots = atoi(v); }
    else if (strcmp(k, "vr_canvas") == 0) { g_cfg.vr_canvas = atoi(v); } /* W164 */
    else if (strcmp(k, "vr_canvas_dist") == 0) { g_cfg.vr_canvas_dist = atoi(v); }
    else if (strcmp(k, "vr_canvas_size") == 0) { g_cfg.vr_canvas_size = atoi(v); }
    else if (strcmp(k, "vr_preview_clean") == 0) { g_cfg.vr_preview_clean = atoi(v); }
    else if (strcmp(k, "vr_pose_shots") == 0) { g_cfg.vr_pose_shots = atoi(v); }
    else if (strcmp(k, "vr_diag_skip") == 0) { g_cfg.vr_diag_skip = atoi(v); }
    else if (strcmp(k, "vr_world_depth") == 0) { g_cfg.vr_world_depth = atoi(v); }
    else if (strcmp(k, "vr_inst_depth") == 0) { g_cfg.vr_inst_depth = atoi(v); }
    else if (strcmp(k, "vr_render_scale") == 0) { g_cfg.vr_render_scale = atoi(v); } /* W183 VR-FIX3 */
    else if (strcmp(k, "vr_refresh_hz") == 0) { g_cfg.vr_refresh_hz = atoi(v); }
    else if (strcmp(k, "vr_seat_forward") == 0) { g_cfg.vr_seat_forward = atoi(v); }
    else if (strcmp(k, "vr_recenter_start") == 0) { g_cfg.vr_recenter_start = atoi(v); }
    else if (strcmp(k, "vr_mirror") == 0) { g_cfg.vr_mirror = atoi(v); }
    else if (strcmp(k, "vr_mirror_fit") == 0) {
        g_cfg.vr_mirror_fit = (_stricmp(v, "bars") == 0 || _stricmp(v, "balken") == 0) ? 1 :
                              (_stricmp(v, "crop") == 0 || _stricmp(v, "fill") == 0) ? 0 : atoi(v);
    }
    else if (strcmp(k, "vr_mirror_res") == 0) { g_cfg.vr_mirror_res = atoi(v); }
    else if (strcmp(k, "vr_world_tick") == 0) { g_cfg.vr_world_tick = atoi(v); }
    else if (strcmp(k, "vr_shading") == 0) { g_cfg.vr_shading = atoi(v); }
    else if (strcmp(k, "vr_due_ahead") == 0) { g_cfg.vr_due_ahead = atoi(v); }
    else if (strcmp(k, "vr_idle_unfocused") == 0) { g_cfg.vr_idle_unfocused = atoi(v); }
    else if (strcmp(k, "vr_rt_scale") == 0) { g_cfg.vr_rt_scale = atoi(v); }
    else if (strcmp(k, "vr_preset") == 0) {
        g_cfg.vr_preset = _stricmp(v, "performance") == 0 ? 1 : _stricmp(v, "balanced") == 0 ? 2 :
                          _stricmp(v, "quality") == 0 ? 3 : _stricmp(v, "custom") == 0 ? 0 : atoi(v);
    }
    else if (strcmp(k, "vr_frame_log") == 0) { g_cfg.vr_frame_log = atoi(v); }
    else if (strcmp(k, "vr_menu") == 0) { g_cfg.vr_menu = atoi(v); } /* W197 VR-MENU */
    else if (strcmp(k, "vr_menu_dist") == 0) { g_cfg.vr_menu_dist = atoi(v); }
    else if (strcmp(k, "vr_menu_size") == 0) { g_cfg.vr_menu_size = atoi(v); }
    else if (strcmp(k, "vr_menu_px") == 0) { g_cfg.vr_menu_px = atoi(v); }
    else if (strcmp(k, "vr_menu_dim") == 0) { g_cfg.vr_menu_dim = atoi(v); }
    else if (strcmp(k, "vr_hud_dist") == 0) { g_cfg.vr_hud_dist = atoi(v); }
    else if (strcmp(k, "vr_hud_size") == 0) { g_cfg.vr_hud_size = atoi(v); }
    else if (strcmp(k, "vr_hud_yaw") == 0) { g_cfg.vr_hud_yaw = atoi(v); }
    else if (strcmp(k, "vr_hud_pitch") == 0) { g_cfg.vr_hud_pitch = atoi(v); }
    else if (strcmp(k, "vr_menu_shots") == 0) { g_cfg.vr_menu_shots = atoi(v); }
    else if (strcmp(k, "vr_shell") == 0) { g_cfg.vr_shell = atoi(v); } /* W242 VR-SHELL */
    else if (strcmp(k, "vr_vignette") == 0) { g_cfg.vr_vignette = atoi(v); }
    else if (strcmp(k, "vr_shell_diag") == 0) { g_cfg.vr_shell_diag = atoi(v); }
    else { return 0; }
    return 1;
}

/* W118 REM-OVERLAY: [overlay]-Keys. */
static int set_key_overlay(const char *k, const char *v)
{
    if (strcmp(k, "overlay") == 0) { g_cfg.overlay = atoi(v); }
    else if (strcmp(k, "perf_hud") == 0) { g_cfg.perf_hud = atoi(v); }
    else if (strcmp(k, "perf_hud_pos") == 0) { g_cfg.perf_hud_pos = atoi(v); }
    else if (strcmp(k, "net_hud") == 0) { g_cfg.net_hud = atoi(v); }         /* W374 */
    else if (strcmp(k, "net_hud_pos") == 0) { g_cfg.net_hud_pos = atoi(v); } /* W374 */
    else if (strcmp(k, "perf_hud_key") == 0) { strncpy_s(g_cfg.perf_hud_key, sizeof g_cfg.perf_hud_key, v, _TRUNCATE); }
    else if (strcmp(k, "perf_log") == 0) { g_cfg.perf_log = atoi(v); }
    else if (strcmp(k, "watermark") == 0) { g_cfg.watermark = atoi(v); } /* W219 */
    else if (strcmp(k, "perf_spike_ms") == 0) { g_cfg.perf_spike_ms = atoi(v); }
    else if (strcmp(k, "perf_prof") == 0) { g_cfg.perf_prof = atoi(v); }
    else if (strcmp(k, "test_cpu_mask") == 0) { g_cfg.test_cpu_mask = (unsigned)strtoul(v, NULL, 0); } /* TEST(W391) */
    else if (strcmp(k, "loc_delay_diag") == 0) { g_cfg.loc_delay_diag = atoi(v); } /* DIAG(W391) */
    else if (strcmp(k, "perf_prof_stack") == 0) { g_cfg.perf_prof_stack = atoi(v); } /* DIAG(W391) */
    else if (strcmp(k, "test_render_slow_ms") == 0) { g_cfg.test_render_slow_ms = atoi(v); } /* TEST(W391) */
    else if (strcmp(k, "loc_yield_sleep") == 0) { g_cfg.loc_yield_sleep = atoi(v); } /* PERF(W391) */
    else if (strcmp(k, "loc_shot_tick_every") == 0) { g_cfg.loc_shot_tick_every = atoi(v); } /* TEST(W391) */
    else if (strcmp(k, "loc_xb_prio") == 0) { g_cfg.loc_xb_prio = atoi(v); } /* PERF(W391) */
    else if (strcmp(k, "loc_thr_diag") == 0) { g_cfg.loc_thr_diag = atoi(v); } /* DIAG(W391) */
    else if (strcmp(k, "perf_prof_follow") == 0) { g_cfg.perf_prof_follow = atoi(v); } /* DIAG(W391) */
    else if (strcmp(k, "perf_prof_heavy") == 0) { g_cfg.perf_prof_heavy = atoi(v); } /* DIAG(PERF-TICK,W168) */
    else if (strcmp(k, "ctx_wait_diag") == 0) { g_cfg.ctx_wait_diag = atoi(v); } /* DIAG(PERF-TICK,W168) */
    else if (strcmp(k, "pd_gw_nopri") == 0) { g_cfg.pd_gw_nopri = atoi(v); } /* PERF(PERF-TICK,W168) */
    else if (strcmp(k, "swap_match_unlock") == 0) { g_cfg.swap_match_unlock = atoi(v); } /* PERF(PERF-TICK,W168) */
    else if (strcmp(k, "ip_cb_ring") == 0) { g_cfg.ip_cb_ring = atoi(v); } /* PERF(PERF-M2,W174) */
    else if (strcmp(k, "ip_vb_gpu") == 0) { g_cfg.ip_vb_gpu = atoi(v); } /* PERF(PERF-M2,W174) */
    else if (strcmp(k, "krnl_reg_cache") == 0) { g_cfg.krnl_reg_cache = atoi(v); } /* PERF(PERF-M2,W174) */
    else if (strcmp(k, "ip_match_compact") == 0) { g_cfg.ip_match_compact = atoi(v); } /* PERF(PERF-M2,W174) */
    else if (strcmp(k, "ip_gdiag") == 0) { g_cfg.ip_gdiag = atoi(v); } /* DIAG(PERF-M2,W174) */
    else if (strcmp(k, "ip_ablate") == 0) { g_cfg.ip_ablate = atoi(v); } /* DIAG(PERF-M2,W174) */
    else if (strcmp(k, "perf_blk") == 0) { g_cfg.perf_blk = atoi(v); }
    else if (strcmp(k, "perf_gsplit") == 0) { g_cfg.perf_gsplit = atoi(v); }
    else if (strcmp(k, "perf_gpass") == 0) { g_cfg.perf_gpass = atoi(v); } /* W146 */
    else if (strcmp(k, "perf_trace") == 0) { g_cfg.perf_trace = atoi(v); }
    else if (strcmp(k, "contig_fast") == 0) { g_cfg.contig_fast = atoi(v); }
    else if (strcmp(k, "veh_oob_cmp") == 0) { g_cfg.veh_oob_cmp = atoi(v); } /* W321 */
    else if (strcmp(k, "mem_wc_strip") == 0) { g_cfg.mem_wc_strip = atoi(v); }
    else if (strcmp(k, "lang") == 0) { /* W142: [ui] lang (nur en/de) */
        strcpy_s(g_cfg.lang, sizeof g_cfg.lang, _stricmp(v, "de") == 0 ? "de" : "en");
    }
    else if (strcmp(k, "game_menu") == 0) { g_cfg.game_menu = atoi(v); } /* W188 */
    else if (strcmp(k, "bink_pause") == 0) { g_cfg.bink_pause = atoi(v); }
    else if (strcmp(k, "pause_diag") == 0) { g_cfg.pause_diag = atoi(v); }
    else if (strcmp(k, "menu_pause") == 0) { g_cfg.menu_pause = atoi(v); } /* W188 */
    else if (strcmp(k, "keep_display_on") == 0) { g_cfg.keep_display_on = atoi(v) ? 1 : 0; } /* #113 */
    else if (strcmp(k, "pause_net") == 0) { g_cfg.pause_net = atoi(v); } /* W357 */
    else if (strcmp(k, "esc_debug") == 0) { g_cfg.esc_debug = atoi(v) != 0; } /* W291 */
    else if (strcmp(k, "pause_live") == 0) { g_cfg.pause_live = atoi(v); } /* W193 */
    else if (strcmp(k, "menu_peek_key") == 0) { strncpy_s(g_cfg.menu_peek_key, sizeof g_cfg.menu_peek_key, v, _TRUNCATE); } /* W193 */
    else if (strcmp(k, "orig_hint") == 0) { g_cfg.orig_hint = atoi(v); } /* W278 ORIG-FLAG */
    else if (strcmp(k, "orig_once") == 0) { g_cfg.orig_once = atoi(v); }
    else if (strcmp(k, "orig_key") == 0) { strncpy_s(g_cfg.orig_key, sizeof g_cfg.orig_key, v, _TRUNCATE); }
    else if (strcmp(k, "alpha_welcome") == 0) { g_cfg.alpha_welcome = atoi(v); } /* W222 ALPHA-WELCOME */
    else if (strcmp(k, "photo_mode") == 0) { g_cfg.photo_mode = atoi(v); } /* W195 PHOTO-MODE */
    else if (strcmp(k, "photo_dir") == 0) { strncpy_s(g_cfg.photo_dir, sizeof g_cfg.photo_dir, v, _TRUNCATE); }
    else if (strcmp(k, "photo_scale") == 0) { g_cfg.photo_scale = atoi(v); }
    else if (strcmp(k, "photo_aspect") == 0) { g_cfg.photo_aspect = atoi(v); }
    else if (strcmp(k, "photo_format") == 0) { g_cfg.photo_jpg = (_stricmp(v, "jpg") == 0 || _stricmp(v, "jpeg") == 0); }
    else if (strcmp(k, "photo_cam_yaw") == 0) { g_cfg.photo_cam_yaw = atoi(v); }
    else if (strcmp(k, "photo_cam_pitch") == 0) { g_cfg.photo_cam_pitch = atoi(v); }
    else if (strcmp(k, "photo_cam_dist") == 0) { g_cfg.photo_cam_dist = atoi(v); }
    else if (strcmp(k, "photo_rt_max") == 0) { g_cfg.photo_rt_max = atoi(v); } /* W233 */
    else if (strcmp(k, "photo_rt_fail_test") == 0) { g_cfg.photo_rt_fail_test = atoi(v); } /* TEST(W233) */
    else if (strcmp(k, "photo_aa") == 0) { g_cfg.photo_aa = atoi(v); } /* W249 */
    else if (strcmp(k, "photo_diag") == 0) { g_cfg.photo_diag = atoi(v); } /* DIAG(W249) */
    else if (strcmp(k, "photo_view") == 0) { g_cfg.photo_view = atoi(v); } /* W290 QUICK-SHOT */
    else if (strcmp(k, "photo_size") == 0) {
        g_cfg.photo_size = (_stricmp(v, "4k") == 0) ? -4 : (_stricmp(v, "8k") == 0) ? -8 : atoi(v);
        if (g_cfg.photo_size != 1 && g_cfg.photo_size != 2 && g_cfg.photo_size != 4 && g_cfg.photo_size != 8 &&
            g_cfg.photo_size != -4 && g_cfg.photo_size != -8) { g_cfg.photo_size = 0; }
    }
    else if (strcmp(k, "photo_hud") == 0) { g_cfg.photo_hud = atoi(v) ? 1 : 0; } /* W290 */
    else if (strcmp(k, "replay_label") == 0) { g_cfg.replay_label = atoi(v); } /* W290 */
    else if (strcmp(k, "replay_logo") == 0) { g_cfg.replay_logo = atoi(v); } /* W290 */
    else if (strcmp(k, "watermark_media") == 0) { g_cfg.watermark_media = atoi(v); } /* W290 */
    else if (strcmp(k, "repo") == 0 || strcmp(k, "feedback_repo") == 0) { /* W188 [feedback] repo */
        strncpy_s(g_cfg.feedback_repo, sizeof g_cfg.feedback_repo, v, _TRUNCATE);
    }
    else if (strcmp(k, "overlay_test") == 0) { strcpy_s(g_cfg.overlay_test, sizeof g_cfg.overlay_test, v); }
    else if (strcmp(k, "overlay_test_child") == 0) { strcpy_s(g_cfg.overlay_test_child, sizeof g_cfg.overlay_test_child, v); } /* TEST(W590) */
    else if (strcmp(k, "overlay_save_path") == 0) {
        strcpy_s(g_cfg.overlay_save_path, sizeof g_cfg.overlay_save_path, v);
    }
    else { return 0; }
    return 1;
}

/* W371 LOC-PERF: eigene Schluessel (die else-if-Kette in set_key ist am Parser-Limit von MSVC, C1026) */
static int set_key_w371(const char *k, const char *v)
{
    if (strcmp(k, "shade_fast_first") == 0) { g_cfg.shade_fast_first = atoi(v); }
    else if (strcmp(k, "shade_fast_level") == 0) { g_cfg.shade_fast_level = atoi(v); }
    else if (strcmp(k, "loc_rb_fastq") == 0) { (void)v; } /* W461: ohne Leser seit W372 - nur noch gelesen, ignoriert */
    else if (strcmp(k, "loc_menu_hz") == 0) { g_cfg.loc_menu_hz = atoi(v); }
    else if (strcmp(k, "loc_menu_diag") == 0) { g_cfg.loc_menu_diag = atoi(v); }
    else if (strcmp(k, "gpu_burn_menu") == 0) { g_cfg.gpu_burn_menu = atoi(v); }
    else if (strcmp(k, "loc_text_cache") == 0) { g_cfg.loc_text_cache = atoi(v); }
    else if (strcmp(k, "loc_vq_cache") == 0) { g_cfg.loc_vq_cache = atoi(v); }
    else { return 0; }
    return 1;
}

/* W376 LOC-LOCAL-AIM: eigene Schluessel (C1026 wie W371) */
static int set_key_w376(const char *k, const char *v)
{
    if (strcmp(k, "loc_local_aim") == 0) { g_cfg.loc_local_aim = atoi(v); }
    else if (strcmp(k, "loc_aim_diag") == 0) { g_cfg.loc_aim_diag = atoi(v); } /* DIAG(W376) */
    else if (strcmp(k, "loc_dodge_diag") == 0) { g_cfg.loc_dodge_diag = atoi(v); } /* DIAG(W380) */
    else if (strcmp(k, "loc_rb_smooth") == 0) { g_cfg.loc_rb_smooth = atoi(v); } /* W385 */
    else if (strcmp(k, "loc_rb_smooth_ms") == 0) { g_cfg.loc_rb_smooth_ms = atoi(v); }
    else if (strcmp(k, "loc_rb_smooth_r") == 0) { g_cfg.loc_rb_smooth_r = atoi(v); }
    else if (strcmp(k, "loc_rb_smooth_max") == 0) { g_cfg.loc_rb_smooth_max = atoi(v); }
    else if (strcmp(k, "loc_rb_smooth_diag") == 0) { g_cfg.loc_rb_smooth_diag = atoi(v); } /* DIAG(W385) */
    else if (strcmp(k, "loc_smooth_opp") == 0) { g_cfg.loc_smooth_opp = atoi(v); } /* W387 */
    else if (strcmp(k, "loc_smooth_opp_max") == 0) { g_cfg.loc_smooth_opp_max = atoi(v); }
    else if (strcmp(k, "loc_smooth_opp_vis") == 0) { g_cfg.loc_smooth_opp_vis = atoi(v); }
    else if (strcmp(k, "loc_own_predict") == 0) { g_cfg.loc_own_predict = atoi(v); } /* W390 */
    else if (strcmp(k, "loc_own_predict_ticks") == 0) { g_cfg.loc_own_predict_ticks = atoi(v); }
    else if (strcmp(k, "loc_own_predict_max_ms") == 0) { g_cfg.loc_own_predict_max_ms = atoi(v); }
    else if (strcmp(k, "loc_own_predict_diag") == 0) { g_cfg.loc_own_predict_diag = atoi(v); }
    else if (strcmp(k, "loc_own_predict_prep") == 0) { g_cfg.loc_own_predict_prep = atoi(v); }
    else if (strcmp(k, "loc_pd_spec") == 0) { g_cfg.loc_pd_spec = atoi(v); } /* W393 */
    else if (strcmp(k, "interp_pace_clock") == 0) { g_cfg.interp_pace_clock = atoi(v); } /* W393 */
    else if (strcmp(k, "pace_vsync") == 0) { g_cfg.pace_vsync = atoi(v); } /* W393 */
    else if (strcmp(k, "frame_pace_diag") == 0) { g_cfg.pace_diag = atoi(v); } /* W393 DIAG (nicht loc_pace_diag!) */
    else if (strcmp(k, "interp_pace_up") == 0) { g_cfg.interp_pace_up = atoi(v); } /* W393 TEST */
    else if (strcmp(k, "interp_pace_dn") == 0) { g_cfg.interp_pace_dn = atoi(v); } /* W393 TEST */
    else if (strcmp(k, "interp_pace_hold") == 0) { g_cfg.interp_pace_hold = atoi(v); } /* W393 TEST */
    else if (strcmp(k, "loc_hud_predict") == 0) { g_cfg.loc_hud_predict = atoi(v); } /* W394 */
    else if (strcmp(k, "loc_view_perframe") == 0) { g_cfg.loc_view_perframe = atoi(v); } /* W394 */
    else if (strcmp(k, "loc_hud_diag") == 0) { g_cfg.loc_hud_diag = atoi(v); } /* DIAG(W394) */
    else if (strcmp(k, "loc_vpf_test") == 0) { g_cfg.loc_vpf_test = atoi(v); } /* TEST(W394) */
    else if (strcmp(k, "loc_vpf_test_alt") == 0) { g_cfg.loc_vpf_test_alt = atoi(v); } /* TEST(W394) */
    else if (strcmp(k, "loc_aim_diag_from") == 0) { g_cfg.loc_aim_diag_from = atoi(v); }
    else if (strcmp(k, "loc_aim_diag_n") == 0) { g_cfg.loc_aim_diag_n = atoi(v); }
    else if (strcmp(k, "tex_fmt_first") == 0) { g_cfg.tex_fmt_first = atoi(v); } /* FIX(LOC-GH-DATA,W383) */
    else { return 0; }
    return 1;
}

/* W395 LOC-ROUTE: eigene Schluessel (C1026 wie W371) */
static int set_key_w395(const char *k, const char *v)
{
    if (strcmp(k, "loc_route") == 0) { g_cfg.loc_route = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_route_sim") == 0) { strcpy_s(g_cfg.loc_route_sim, sizeof g_cfg.loc_route_sim, v); } /* TEST */
    else if (strcmp(k, "loc_transport_open_hold") == 0) { g_cfg.loc_transport_open_hold = atoi(v); } /* W409 */
    else if (strcmp(k, "loc_test_open_refuse") == 0) { g_cfg.loc_test_open_refuse = atoi(v); }        /* W409 TEST */
    else { return 0; }
    return 1;
}

/* LOC-LOCKSTEP-ARBITER: eigene Schluessel (C1026 wie W371) */
static int set_key_lsarb(const char *k, const char *v)
{
    if (strcmp(k, "loc_ls_arbiter") == 0) { g_cfg.loc_ls_arbiter = atoi(v); }
    else if (strcmp(k, "loc_ls_opts") == 0) { strcpy_s(g_cfg.loc_ls_opts, sizeof g_cfg.loc_ls_opts, v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* LOC-IM-LOCK: eigene Schluessel (C1026) */
static int set_key_imlock(const char *k, const char *v)
{
    if (strcmp(k, "im_lock_split") == 0) { g_cfg.im_lock_split = atoi(v); }
    else if (strcmp(k, "imlock_diag") == 0) { g_cfg.imlock_diag = atoi(v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W405 LOC-LAMPS: eigene Schluessel (C1026) */
static int set_key_w405(const char *k, const char *v)
{
    if (strcmp(k, "loc_lampdiag") == 0) { g_cfg.loc_lampdiag = atoi(v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W459 LOC-FX-LIGHT: eigene Schluessel (C1026) */
static int set_key_w459(const char *k, const char *v)
{
    if (strcmp(k, "loc_sblook") == 0) { g_cfg.loc_sblook = atoi(v); } /* Experimental */
    else if (strcmp(k, "loc_sblook_mask") == 0) { g_cfg.loc_sblook_mask = atoi(v); }
    else if (strcmp(k, "loc_sblook_bloom") == 0) { g_cfg.loc_sblook_bloom = atoi(v); }
    else if (strcmp(k, "gfx_loc_rev") == 0) { g_cfg.gfx_loc_rev = atoi(v); } /* W465: Marke Enhanced-Umstellung */
    else if (strcmp(k, "shfx_flash_diag") == 0) { g_cfg.shfx_flash_diag = atoi(v); } /* DIAG(W465) */
    else if (strcmp(k, "shfx_gpu_diag") == 0) { g_cfg.shfx_gpu_diag = atoi(v); } /* DIAG(W465) */
    else if (strcmp(k, "loc_horp_comp") == 0) { g_cfg.loc_horp_comp = atoi(v); } /* W465 */
    else if (strcmp(k, "shfx_loc_lc") == 0) { g_cfg.shfx_loc_lc = atoi(v); } /* W465 */
    else if (strcmp(k, "shfx_loc_th") == 0) { g_cfg.shfx_loc_th = atoi(v); } /* W465 */
    else if (strcmp(k, "shfx_flash_gain") == 0) { g_cfg.shfx_flash_gain = atoi(v); } /* W465 */
    else if (strcmp(k, "shfx_var") == 0) { strcpy_s(g_cfg.shfx_var, sizeof g_cfg.shfx_var, v); } /* TEST(W465) */
    else { return 0; }
    return 1;
}

/* W466 LOC-ENHANCED-2: eigene Schluessel (C1026) */
static int set_key_w466(const char *k, const char *v)
{
    if (strcmp(k, "loc_shadow_sel") == 0) { g_cfg.loc_shadow_sel = atoi(v); } /* W466 */
    else if (strcmp(k, "shadow_sun") == 0) { g_cfg.shadow_sun = atoi(v); } /* W466 */
    else if (strcmp(k, "loc_shadow_diag") == 0) { g_cfg.loc_shadow_diag = atoi(v); } /* DIAG(W466) */
    else { return 0; }
    return 1;
}

/* W406 M3-ROAD-JITTER: eigene Schluessel (C1026) */
static int set_key_w406(const char *k, const char *v)
{
    if (strcmp(k, "seam_diag") == 0) { g_cfg.seam_diag = atoi(v); } /* DIAG */
    else if (strcmp(k, "interp_p2rej") == 0) { g_cfg.interp_p2rej = atoi(v); } /* OPTION */
    else { return 0; }
    return 1;
}

static int set_key_w410(const char *k, const char *v)
{
    if (strcmp(k, "loc_interp_rawrzb") == 0) { g_cfg.loc_interp_rawrzb = atoi(v); } /* W410 LOC-GFX-JITTER */
    else { return 0; }
    return 1;
}

/* W412 LOC-WORLD-LAG: eigene Schluessel (C1026) */
static int set_key_w412(const char *k, const char *v)
{
    if (strcmp(k, "loc_wlag_diag") == 0) { g_cfg.loc_wlag_diag = atoi(v); } /* DIAG */
    else if (strcmp(k, "loc_wlag_fix") == 0) { g_cfg.loc_wlag_fix = atoi(v); } /* FIX */
    else { return 0; }
    return 1;
}

/* W413 LOC-SOUND-LOOP: eigene Schluessel (C1026) */
static int set_key_w413(const char *k, const char *v)
{
    if (strcmp(k, "loc_sndloop_fix") == 0) { g_cfg.loc_sndloop_fix = atoi(v); } /* FIX */
    else if (strcmp(k, "loc_sndloop_grace") == 0) { g_cfg.loc_sndloop_grace = atoi(v); } /* FIX */
    else if (strcmp(k, "loc_sndloop_diag") == 0) { g_cfg.loc_sndloop_diag = atoi(v); } /* DIAG */
    else if (strcmp(k, "loc_audio_loopcount") == 0) { g_cfg.loc_audio_loopcount = atoi(v); } /* FIX */
    else if (strcmp(k, "loc_audio_3d_xsb") == 0) { g_cfg.loc_audio_3d_xsb = atoi(v); } /* FIX W456 */
    else if (strcmp(k, "loc_audio_eg") == 0) { g_cfg.loc_audio_eg = atoi(v); } /* FIX W456 */
    else { return 0; }
    return 1;
}

/* W415 LOC-STATIC-LAG: eigene Schluessel (C1026) */
static int set_key_w415(const char *k, const char *v)
{
    if (strcmp(k, "loc_stat_diag") == 0) { g_cfg.loc_stat_diag = atoi(v); } /* DIAG */
    else if (strcmp(k, "loc_stat_fix") == 0) { g_cfg.loc_stat_fix = atoi(v); } /* FIX */
    else if (strcmp(k, "loc_tree_fix") == 0) { g_cfg.loc_tree_fix = atoi(v); } /* FIX(W506 ISSUE-105) */
    else { return 0; }
    return 1;
}
/* W417 SB-BRIEF-BLACK: eigene Schluessel (C1026) */
static int set_key_w417(const char *k, const char *v)
{
    if (strcmp(k, "memreg_diag") == 0) { g_cfg.memreg_diag = atoi(v); } /* DIAG */
    else if (strcmp(k, "memreg_keep") == 0) { g_cfg.memreg_keep = atoi(v); } /* FIX */
    else { return 0; }
    return 1;
}

/* W420 LOC-CLIPDUMP: eigene Schluessel (C1026) */
static int set_key_w420(const char *k, const char *v)
{
    if (strcmp(k, "loc_rule_clipdump_block") == 0) { g_cfg.loc_rule_clipdump_block = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_clip_diag") == 0) { g_cfg.loc_clip_diag = atoi(v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W422 LOC-INSIGNIA-PEN: eigene Schluessel (C1026) */
static int set_key_w422(const char *k, const char *v)
{
    if (strcmp(k, "loc_insignia_rt") == 0) { g_cfg.loc_insignia_rt = atoi(v) ? 1 : 0; } /* FIX */
    else if (strcmp(k, "loc_ins_diag") == 0) { g_cfg.loc_ins_diag = atoi(v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W423 LOC-XSB-LOOP: eigene Schluessel (C1026) */
static int set_key_w423(const char *k, const char *v)
{
    if (strcmp(k, "loc_zcache_alt") == 0) { g_cfg.loc_zcache_alt = atoi(v) ? 1 : 0; } /* FIX */
    else if (strcmp(k, "loc_boot_nopause") == 0) { g_cfg.loc_boot_nopause = atoi(v) ? 1 : 0; } /* FIX */
    else if (strcmp(k, "loc_boot_diag") == 0) { g_cfg.loc_boot_diag = atoi(v); } /* DIAG */
    else if (strcmp(k, "input_hold_test") == 0) { strcpy_s(g_cfg.input_hold_test, sizeof g_cfg.input_hold_test, v); } /* TEST */
    else { return 0; }
    return 1;
}

/* W424 SB-ALLIED-SQUADS: eigene Schluessel (C1026) */
static int set_key_w424(const char *k, const char *v)
{
    if (strcmp(k, "sb_allied_squads") == 0) { g_cfg.sb_allied_squads = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "sb_ally_diag") == 0) { g_cfg.sb_ally_diag = atoi(v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W428 PHOTO-CINEMATIC: eigene Schluessel (C1026) */
static int set_key_w428(const char *k, const char *v)
{
    if (strcmp(k, "photo_cine_self") == 0) { g_cfg.photo_cine_self = atoi(v); }
    else if (strcmp(k, "photo_cine_diag") == 0) { g_cfg.photo_cine_diag = atoi(v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W433 REPLAY-DELETE: eigene Schluessel (C1026) */
static int set_key_w433(const char *k, const char *v)
{
    if (strcmp(k, "save_delete_fix") == 0) { g_cfg.save_delete_fix = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "save_delete_selftest") == 0) { g_cfg.save_delete_selftest = atoi(v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W429 M3-ROAD-FIX: eigene Schluessel (C1026) */
static int set_key_w429(const char *k, const char *v)
{
    if (strcmp(k, "interp_p2hom") == 0) { g_cfg.interp_p2hom = atoi(v); } /* FIX */
    else { return 0; }
    return 1;
}

/* W434 LOC-PILOT-LOST: eigene Schluessel (C1026) */
static int set_key_w434(const char *k, const char *v)
{
    if (strcmp(k, "loc_save_alt") == 0) { g_cfg.loc_save_alt = atoi(v) ? 1 : 0; } /* FIX */
    else if (strcmp(k, "loc_save_selftest") == 0) { g_cfg.loc_save_selftest = atoi(v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W435 LOC-SKY-LAG-REG: eigene Schluessel (C1026) */
static int set_key_w435(const char *k, const char *v)
{
    if (strcmp(k, "loc_sky_fix") == 0) { g_cfg.loc_sky_fix = atoi(v) ? 1 : 0; } /* FIX */
    else { return 0; }
    return 1;
}

/* W437 LOC-CHAT: eigene Schluessel (C1026) */
static int set_key_w437(const char *k, const char *v)
{
    if (strcmp(k, "loc_chat") == 0) { g_cfg.loc_chat = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_chat_pos") == 0) { g_cfg.loc_chat_pos = atoi(v) == 1 ? 1 : 0; } /* W508 */
    else if (strcmp(k, "loc_chat_direct") == 0) { g_cfg.loc_chat_direct = atoi(v) ? 1 : 0; } /* TEST */
    else if (strcmp(k, "loc_chat_test") == 0) { strncpy_s(g_cfg.loc_chat_test, sizeof g_cfg.loc_chat_test, v, _TRUNCATE); } /* TEST */
    else { return 0; }
    return 1;
}

/* W439 LOC-RETICLE-JUMP: eigene Schluessel (C1026) */
static int set_key_w439(const char *k, const char *v)
{
    if (strcmp(k, "loc_ret_diag") == 0) { g_cfg.loc_ret_diag = atoi(v); } /* DIAG */
    else if (strcmp(k, "loc_ret_fix") == 0) { g_cfg.loc_ret_fix = atoi(v) ? 1 : 0; } /* FIX */
    else if (strcmp(k, "ctrl_despike") == 0) { g_cfg.ctrl_despike = atoi(v) ? 1 : 0; } /* Standard 1 (Nutzerentscheid), 0 = Original */
    else { return 0; }
    return 1;
}

/* W440 LOC-LOBBY-MODES: eigene Schluessel (C1026). Werte exakt "sim"/"arcade" (wie der Dienst), sonst Sim. */
static int set_key_w440(const char *k, const char *v)
{
    if (strcmp(k, "loc_play_mode") == 0) { g_cfg.loc_play_mode = strcmp(v, "arcade") == 0 ? 2 : 1; }
    else if (strcmp(k, "loc_play_mode_test") == 0) { /* TEST */
        g_cfg.loc_play_mode_test = strcmp(v, "arcade") == 0 ? 2 : strcmp(v, "sim") == 0 ? 1 : 0;
    }
    else { return 0; }
    return 1;
}

/* W474 CHATTABS: Chat im Match je Reiter (C1026) */
static int set_key_w474(const char *k, const char *v)
{
    if (strcmp(k, "loc_chat_mission_sn") == 0) { g_cfg.loc_chat_mission_sn = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_chat_mission_lobby") == 0) { g_cfg.loc_chat_mission_lobby = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_chat_mission_team") == 0) { g_cfg.loc_chat_mission_team = atoi(v) ? 1 : 0; }
    else { return 0; }
    return 1;
}

/* W446 STEELNET-CHAT: eigene Schluessel (C1026) */
static int set_key_w446(const char *k, const char *v)
{
    if (strcmp(k, "loc_snchat") == 0) { g_cfg.loc_snchat = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_snchat_test") == 0) { strncpy_s(g_cfg.loc_snchat_test, sizeof g_cfg.loc_snchat_test, v, _TRUNCATE); } /* TEST */
    else if (strcmp(k, "loc_lobby_join_delay") == 0) { /* TEST */
        int d = atoi(v);
        g_cfg.loc_lobby_join_delay = d < 0 ? 0 : d > 600000 ? 600000 : d;
    }
    else if (strcmp(k, "loc_lobby_resume") == 0) { g_cfg.loc_lobby_resume = atoi(v) ? 1 : 0; } /* W500 */
    else if (strcmp(k, "loc_dash_relaunch") == 0) { g_cfg.loc_dash_relaunch = atoi(v) ? 1 : 0; } /* W548 */
    else if (strcmp(k, "loc_xnaddr_wait_ms") == 0) { int w = atoi(v); g_cfg.loc_xnaddr_wait_ms = w < 0 ? 0 : (w > 15000 ? 15000 : w); } /* W548 */
    else if (strcmp(k, "loc_ipv6") == 0) { g_cfg.loc_ipv6 = atoi(v) ? 1 : 0; } /* W521 */
    else if (strcmp(k, "loc_punch_legacy") == 0) { g_cfg.loc_punch_legacy = atoi(v) ? 1 : 0; } /* W521 TEST */
    else if (strcmp(k, "loc_lobby_cut") == 0) { /* W500 TEST */
        int d = atoi(v);
        g_cfg.loc_lobby_cut = d < 0 ? 0 : d > 3600 ? 3600 : d;
    }
    else if (strcmp(k, "loc_lobby_cut_mode") == 0) { g_cfg.loc_lobby_cut_mode = atoi(v) == 1 ? 1 : 0; } /* W500 TEST */
    else { return 0; }
    return 1;
}

/* W448 LOC-CHAFF-LOOK: eigene Schluessel (C1026). */
/* W454 LOC-LAN-MODE: eigene Schluessel (C1026) */
static int set_key_w454(const char *k, const char *v)
{
    if (strcmp(k, "loc_solo_start") == 0) { g_cfg.loc_solo_start = atoi(v) ? 1 : 0; } /* W555 */
    if (strcmp(k, "loc_lan") == 0) { g_cfg.loc_lan = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_lan_room") == 0) { strncpy_s(g_cfg.loc_lan_room, sizeof g_cfg.loc_lan_room, v, _TRUNCATE); }
    else if (strcmp(k, "loc_lan_pass") == 0) { strncpy_s(g_cfg.loc_lan_pass, sizeof g_cfg.loc_lan_pass, v, _TRUNCATE); }
    else if (strcmp(k, "loc_lan_port") == 0) {
        int p = atoi(v);
        g_cfg.loc_lan_port = p > 0 && p < 65536 ? p : 0;
    }
    else if (strcmp(k, "loc_lan_targets") == 0) { strncpy_s(g_cfg.loc_lan_targets, sizeof g_cfg.loc_lan_targets, v, _TRUNCATE); } /* TEST */
    else { return 0; }
    return 1;
}

/* W493 LOC-MEMLEAK: eigene Schluessel (C1026) */
static int set_key_w493(const char *k, const char *v)
{
    if (strcmp(k, "loc_mem_reclaim") == 0) { g_cfg.loc_mem_reclaim = atoi(v) ? 1 : 0; } /* FIX */
    else if (strcmp(k, "loc_mem_quar") == 0) { int q = atoi(v); g_cfg.loc_mem_quar = q < 0 ? 0 : q > 100000 ? 100000 : q; }
    else { return 0; }
    return 1;
}

/* W496 NET-TELEMETRY: eigene Schluessel (C1026) */
static int set_key_w496(const char *k, const char *v)
{
    if (strcmp(k, "net_report") == 0) { g_cfg.net_report = atoi(v) == 1 ? 1 : 0; } /* nur genau 1 = Zustimmung */
    else { return 0; }
    return 1;
}

/* W507 LOC-BLOOM-LAG (#107): eigene Schluessel (C1026) */
static int set_key_w507(const char *k, const char *v)
{
    if (strcmp(k, "loc_bloom_diag") == 0) { g_cfg.loc_bloom_diag = atoi(v); } /* DIAG */
    else if (strcmp(k, "loc_bloom_fast") == 0) { int f = atoi(v); g_cfg.loc_bloom_fast = f < 0 ? 0 : f > 16 ? 16 : f; } /* FIX */
    else { return 0; }
    return 1;
}

/* W512 ISSUE-109: eigene Schluessel (C1026) */
static int set_key_w512(const char *k, const char *v)
{
    if (strcmp(k, "loc_shadow_border") == 0) { g_cfg.loc_shadow_border = atoi(v); } /* FIX */
    else { return 0; }
    return 1;
}

/* W518b MENUBG: eigener Schluessel */
static int set_key_w518b(const char *k, const char *v)
{
    if (strcmp(k, "loc_menu_bg") == 0) { g_cfg.loc_menu_bg = atoi(v) ? 1 : 0; } /* FIX */
    else { return 0; }
    return 1;
}

/* W549 LOC-UI-BUGS: eigene Schluessel (C1026) */
static int set_key_w549(const char *k, const char *v)
{
    if (strcmp(k, "loc_ui2d_bbtex") == 0) { g_cfg.loc_ui2d_bbtex = atoi(v) ? 1 : 0; } /* FIX */
    else if (strcmp(k, "loc_zenable") == 0) { g_cfg.loc_zenable = atoi(v) ? 1 : 0; } /* FIX(ISSUE131) */
    else { return 0; }
    return 1;
}

/* W568 LOC-SHEEPDOG-BUZZ (#145): eigene Schluessel (C1026) */
static int set_key_w568(const char *k, const char *v)
{
    if (strcmp(k, "loc_audio_fpos") == 0) { g_cfg.loc_audio_fpos = atoi(v) ? 1 : 0; } /* FIX(ISSUE145) */
    else { return 0; }
    return 1;
}

/* W581 LOC-MENU-BLOOM: eigene Schluessel (C1026) */
static int set_key_w581(const char *k, const char *v)
{
    if (strcmp(k, "loc_menu_glow") == 0) { g_cfg.loc_menu_glow = atoi(v) ? 1 : 0; }
    else { return 0; }
    return 1;
}

/* W582 TEX-DUMP-REAL: eigene Schluessel (C1026) */
static int set_key_w582(const char *k, const char *v)
{
    if (strcmp(k, "tex_dump_dir") == 0) { strcpy_s(g_cfg.tex_dump_dir, sizeof g_cfg.tex_dump_dir, v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W564 OVERLAY-SKIN: eigene Schluessel (C1026) */
static int set_key_w564(const char *k, const char *v)
{
    if (strcmp(k, "overlay_skin") == 0) {
        int n = atoi(v);
        g_cfg.overlay_skin = (n >= 0 && n <= 2) ? n : 0;
    } else if (strcmp(k, "overlay_scheme") == 0) { /* W564b */
        int n = atoi(v);
        g_cfg.overlay_scheme = (n >= 0 && n <= 5) ? n : 0;
    } else {
        return 0;
    }
    return 1;
}

/* W518 ISSUE-111: eigene Schluessel (C1026) */
static int set_key_w518(const char *k, const char *v)
{
    if (strcmp(k, "loc_ui2d") == 0) { g_cfg.loc_ui2d = atoi(v) ? 1 : 0; } /* FIX */
    else { return 0; }
    return 1;
}

/* W519 STALLHOLD (#122): eigene Schluessel (C1026) */
static int set_key_w519(const char *k, const char *v)
{
    if (strcmp(k, "loc_stall_hold") == 0) { /* FIX: 0 = aus, sonst 15..120 s */
        int n = atoi(v);
        g_cfg.loc_stall_hold = n <= 0 ? 0 : n < 15 ? 15 : n > 120 ? 120 : n;
    } else { return 0; }
    return 1;
}

/* W577 NET-JITTER (#155): eigene Schluessel (C1026) */
static int set_key_w577(const char *k, const char *v)
{
    if (strcmp(k, "loc_ls_catchup") == 0) { /* FIX: Prozent 110..200 (200 = Original x2) */
        int n = atoi(v);
        g_cfg.loc_ls_catchup = n < 110 ? 110 : n > 200 ? 200 : n;
    } else if (strcmp(k, "loc_ls_calm") == 0) { /* FIX */
        g_cfg.loc_ls_calm = atoi(v) ? 1 : 0;
    } else { return 0; }
    return 1;
}

static int set_key_w515(const char *k, const char *v) /* W515 FACTIONSWAP (#110) */
{
    if (strcmp(k, "loc_camp_faction_swap") == 0) { g_cfg.loc_camp_faction_swap = atoi(v) ? 1 : 0; }
    else { return 0; }
    return 1;
}

static int set_key_w479(const char *k, const char *v) /* W479 LIVE-LOGON */
{
    if (strcmp(k, "loc_live") == 0) { g_cfg.loc_live = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_camp") == 0) { g_cfg.loc_camp = atoi(v) ? 1 : 0; } /* W491 CAMP-CLIENT */
    else if (strcmp(k, "loc_camp_id") == 0) { strncpy_s(g_cfg.loc_camp_id, sizeof g_cfg.loc_camp_id, v, _TRUNCATE); }
    else if (strcmp(k, "loc_camp_host") == 0) { strncpy_s(g_cfg.loc_camp_host, sizeof g_cfg.loc_camp_host, v, _TRUNCATE); }
    else if (strcmp(k, "loc_camp_port") == 0) {
        int p = atoi(v);
        g_cfg.loc_camp_port = p > 0 && p < 65536 ? p : 0;
    }
    else if (strcmp(k, "loc_camp_spki") == 0) { strncpy_s(g_cfg.loc_camp_spki, sizeof g_cfg.loc_camp_spki, v, _TRUNCATE); }
    else if (strcmp(k, "loc_camp_min_side") == 0) { /* W492; Beta 0.6.0: ohne Schluessel 1 (loc_boot.c), 0 = Original */
        int n = atoi(v);
        g_cfg.loc_camp_min_side = n >= 1 && n <= 3 ? n : -1;
    }
    else { return 0; }
    return 1;
}

static int set_key_w451(const char *k, const char *v)
{
    if (strcmp(k, "toggle_test") == 0) { g_cfg.toggle_test = atoi(v) ? 1 : 0; } /* TEST */
    else { return 0; }
    return 1;
}

static int set_key_w448(const char *k, const char *v)
{
    if (strcmp(k, "loc_census_ticks") == 0) { strncpy_s(g_cfg.loc_census_ticks, sizeof g_cfg.loc_census_ticks, v, _TRUNCATE); } /* DIAG */
    else if (strcmp(k, "loc_shot_tick_from") == 0) { g_cfg.loc_shot_tick_from = atoi(v); } /* TEST */
    else if (strcmp(k, "loc_interp_eyeblind") == 0) { g_cfg.loc_interp_eyeblind = atoi(v) ? 1 : 0; } /* FIX */
    else { return 0; }
    return 1;
}

static int set_key_w444(const char *k, const char *v)
{
    if (strcmp(k, "loc_ret_mark") == 0) { g_cfg.loc_ret_mark = atoi(v) ? 1 : 0; } /* FIX */
    else { return 0; }
    return 1;
}

/* W520 HOSTMIG: eigene Schluessel (C1026). */
static int set_key_w520(const char *k, const char *v)
{
    if (strcmp(k, "loc_host_migration") == 0) { g_cfg.loc_host_migration = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_auto_host") == 0) { g_cfg.loc_auto_host = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_hostmig_test") == 0) { g_cfg.loc_hostmig_test = atoi(v) ? 1 : 0; } /* TEST */
    else if (strcmp(k, "loc_hostmig_prog_host") == 0) { strcpy_s(g_cfg.loc_hostmig_prog_host, sizeof g_cfg.loc_hostmig_prog_host, v); } /* TEST */
    else if (strcmp(k, "loc_hostmig_prog_join") == 0) { strcpy_s(g_cfg.loc_hostmig_prog_join, sizeof g_cfg.loc_hostmig_prog_join, v); } /* TEST */
    else if (strcmp(k, "loc_hostmig_cont_host") == 0) { strcpy_s(g_cfg.loc_hostmig_cont_host, sizeof g_cfg.loc_hostmig_cont_host, v); } /* TEST */
    else if (strcmp(k, "loc_hostmig_cont_join") == 0) { strcpy_s(g_cfg.loc_hostmig_cont_join, sizeof g_cfg.loc_hostmig_cont_join, v); } /* TEST */
    else { return 0; }
    return 1;
}

/* W523 HOSTMIG-SCOPE: eigene Schluessel (C1026). */
static int set_key_w523(const char *k, const char *v)
{
    if (strcmp(k, "loc_hostmig_rebuild") == 0) { g_cfg.loc_hostmig_rebuild = atoi(v) ? 1 : 0; } /* TEST/0.7.0 */
    else { return 0; }
    return 1;
}

/* W550 SB-BUGS: eigene Schluessel (C1026). */
static int set_key_w550(const char *k, const char *v)
{
    if (strcmp(k, "speed_guard") == 0) { g_cfg.speed_guard = atoi(v) ? 1 : 0; } /* DIAG/FIX (#97) */
    else if (strcmp(k, "speed_test_qpc") == 0) { g_cfg.speed_test_qpc = atoi(v); } /* TEST */
    else { return 0; }
    return 1;
}

/* W562 NET-DEFAULT: eigene Schluessel (C1026). */
static int set_key_w562(const char *k, const char *v)
{
    if (strcmp(k, "loc_auto_ls_rtt") == 0) {
        int x = atoi(v);
        g_cfg.loc_auto_ls_rtt = x < 0 ? 0 : (x > 5000 ? 5000 : x);
    } else {
        return 0;
    }
    return 1;
}

/* W540 HOSTMIG-MEM: eigene Schluessel (C1026). */
static int set_key_w540(const char *k, const char *v)
{
    if (strcmp(k, "loc_hostmig_mem") == 0) { g_cfg.loc_hostmig_mem = atoi(v) ? 1 : 0; }
    else { return 0; }
    return 1;
}

static int set_key_w443(const char *k, const char *v)
{
    if (strcmp(k, "loc_lobby_list") == 0) { g_cfg.loc_lobby_list = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_lobby_list_test") == 0) { g_cfg.loc_lobby_list_test = atoi(v) ? 1 : 0; } /* TEST */
    else { return 0; }
    return 1;
}

/* W442 LOC-AIMASSIST: eigene Schluessel (C1026). */
static int set_key_w442(const char *k, const char *v)
{
    if (strcmp(k, "loc_aa_diag") == 0) { g_cfg.loc_aa_diag = atoi(v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W447 LOC-NET-AUTO: eigene Schluessel (C1026). loc_net_mode = Kurzform fuer Launcher/Hand (auto|rollback|lockstep). */
static int set_key_w447(const char *k, const char *v)
{
    if (strcmp(k, "loc_net_auto") == 0) { g_cfg.loc_net_auto = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_net_mode") == 0) {
        if (_stricmp(v, "lockstep") == 0 || strcmp(v, "2") == 0) { g_cfg.loc_rb_input = 0; g_cfg.loc_net_auto = 0; }
        else if (_stricmp(v, "rollback") == 0 || strcmp(v, "1") == 0) { g_cfg.loc_rb_input = 1; g_cfg.loc_net_auto = 0; }
        else { g_cfg.loc_rb_input = 1; g_cfg.loc_net_auto = 1; } /* auto (Standard) */
    }
    else if (strcmp(k, "loc_net_panel") == 0) { g_cfg.loc_net_panel = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_net_panel_test") == 0) { g_cfg.loc_net_panel_test = atoi(v); } /* TEST */
    else if (strcmp(k, "loc_replay_help") == 0) { g_cfg.loc_replay_help = atoi(v) ? 1 : 0; } /* W457 */
    else if (strcmp(k, "loc_replay_ctrl_test") == 0) { g_cfg.loc_replay_ctrl_test = atoi(v); } /* W457 TEST */
    else if (strcmp(k, "loc_lobby_widget") == 0) { g_cfg.loc_lobby_widget = atoi(v) ? 1 : 0; } /* W460 */
    else if (strcmp(k, "loc_lobby_widget_test") == 0) { g_cfg.loc_lobby_widget_test = atoi(v); } /* W460 TEST */
    else if (strcmp(k, "loc_lobby_widget_diag") == 0) { g_cfg.loc_lobby_widget_diag = atoi(v); } /* W460 DIAG */
    else { return 0; }
    return 1;
}

static int set_key_w468(const char *k, const char *v) /* W468 PERF-PACING */
{
    if (strcmp(k, "frame_pacing") == 0) {
        if (_stricmp(v, "timer") == 0) { g_cfg.frame_pacing = 0; }
        else if (_stricmp(v, "monitor") == 0) { g_cfg.frame_pacing = 1; }
        else if (_stricmp(v, "vrr") == 0) { g_cfg.frame_pacing = 2; }
        else { int n = atoi(v); g_cfg.frame_pacing = n < 0 ? 0 : (n > 2 ? 2 : n); }
    }
    else if (strcmp(k, "pace_log") == 0) { g_cfg.pace_log = atoi(v); } /* DIAG */
    else if (strcmp(k, "pace_sim_hz") == 0) { g_cfg.pace_sim_mhz = (int)(atof(v) * 1000.0 + 0.5); } /* TEST */
    else if (strcmp(k, "swap_flip") == 0) { g_cfg.swap_flip = atoi(v) ? 1 : 0; }
    else { return 0; }
    return 1;
}

/* W541 MENU-WIDGET: eigene Schluessel (C1026). */
static int set_key_w541(const char *k, const char *v)
{
    if (strcmp(k, "loc_menu_overview") == 0) { g_cfg.loc_menu_overview = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_menu_overview_key") == 0) {
        strncpy_s(g_cfg.loc_menu_overview_key, sizeof g_cfg.loc_menu_overview_key, v, _TRUNCATE);
    }
    else if (strcmp(k, "loc_menu_overview_test") == 0) { g_cfg.loc_menu_overview_test = atoi(v); } /* TEST */
    else { return 0; }
    return 1;
}

/* W505 ISSUE-106: eigene Schluessel (C1026). */
static int set_key_w505(const char *k, const char *v)
{
    if (strcmp(k, "loc_vpf_repeat") == 0) { g_cfg.loc_vpf_repeat = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "loc_vpf_test_profile") == 0) { g_cfg.loc_vpf_test_profile = atoi(v) ? 1 : 0; } /* TEST */
    else { return 0; }
    return 1;
}

/* W542 BUGS-070: eigene Schluessel (C1026). */
/* W553 GROUND-FLICKER: eigene Schluessel (C1026) */
static int set_key_w553(const char *k, const char *v)
{
    if (strcmp(k, "loc_shadow_dedupe") == 0) { g_cfg.loc_shadow_dedupe = atoi(v) ? 1 : 0; } /* FIX */
    else if (strcmp(k, "loc_shadow_dup_test") == 0) { g_cfg.loc_shadow_dup_test = atoi(v); } /* TEST */
    else if (strcmp(k, "loc_shadow_trace") == 0) { g_cfg.loc_shadow_trace = atoi(v); } /* DIAG */
    else if (strcmp(k, "loc_shadow_eyeclip") == 0) { g_cfg.loc_shadow_eyeclip = atoi(v) ? 1 : 0; } /* FIX */
    else if (strcmp(k, "loc_shadow_bias_test") == 0) { g_cfg.loc_shadow_bias_test = atoi(v); } /* TEST */
    else if (strcmp(k, "loc_shadow_dump") == 0) { g_cfg.loc_shadow_dump = atoi(v); } /* DIAG */
    else if (strcmp(k, "loc_shadow_dump_n") == 0) { g_cfg.loc_shadow_dump_n = atoi(v); } /* DIAG */    else { return 0; }
    return 1;
}

static int set_key_w542(const char *k, const char *v)
{
    if (strcmp(k, "loc_nv_bloom") == 0) { g_cfg.loc_nv_bloom = atoi(v) ? 1 : 0; } /* FIX */
    else { return 0; }
    return 1;
}

/* W561 TREES-SKY: eigene Schluessel (C1026). */
static int set_key_w561(const char *k, const char *v)
{
    if (strcmp(k, "loc_trs_diag") == 0) { g_cfg.loc_trs_diag = atoi(v); } /* DIAG */
    else if (strcmp(k, "loc_trs_delay") == 0) { g_cfg.loc_trs_delay = atoi(v); } /* TEST */
    else if (strcmp(k, "loc_trs_tex") == 0) { g_cfg.loc_trs_tex = (unsigned)strtoul(v, NULL, 0); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W583 LOC-HIFPS-FX (#156/#157): eigene Schluessel (C1026). */
static int set_key_w583(const char *k, const char *v)
{
    if (strcmp(k, "loc_bloom_frac") == 0) { int f = atoi(v); g_cfg.loc_bloom_frac = f < 0 ? 0 : f > 2 ? 2 : f; } /* FIX, 2 = TEST */
    else if (strcmp(k, "loc_hifps_diag") == 0) { g_cfg.loc_hifps_diag = atoi(v); } /* DIAG */
    else { return 0; }
    return 1;
}

/* W594 INTERP-ALL: eigene Schluessel (C1026). */
static int set_key_w594(const char *k, const char *v)
{
    if (strcmp(k, "interp_audit") == 0) { g_cfg.interp_audit = atoi(v); } /* DIAG */
    else if (strcmp(k, "interp_clerp") == 0) { int f = atoi(v); g_cfg.interp_clerp = f < 0 ? 0 : f > 2 ? 2 : f; } /* FIX, 2 = TEST */
    else if (strcmp(k, "interp_alerp") == 0) { int f = atoi(v); g_cfg.interp_alerp = f < 0 ? 0 : f > 2 ? 2 : f; } /* FIX, 2 = TEST */
    else { return 0; }
    return 1;
}

/* W569 LOC-ZFIGHT (#150): eigene Schluessel (C1026). */
static int set_key_w569(const char *k, const char *v)
{
    if (strcmp(k, "loc_zft_diag") == 0) { g_cfg.loc_zft_diag = atoi(v); } /* DIAG */
    else if (strcmp(k, "loc_zft_fix") == 0) { g_cfg.loc_zft_fix = atoi(v) ? 1 : 0; } /* FIX */
    else { return 0; }
    return 1;
}

/* W546 ISSUES-070: eigene Schluessel (C1026). screen = Startbildschirm (#138), leer = Hauptbildschirm. */
static int set_key_w546(const char *k, const char *v)
{
    if (strcmp(k, "screen") == 0) { strncpy_s(g_cfg.screen, sizeof g_cfg.screen, v, _TRUNCATE); }
    else if (strcmp(k, "loc_ui2d_xform") == 0) { g_cfg.loc_ui2d_xform = atoi(v) ? 1 : 0; } /* #137 FIX */
    else { return 0; }
    return 1;
}

/* W552 TOGGLE-FOCUS: eigene Schluessel (C1026). */
static int set_key_w552(const char *k, const char *v)
{
    if (strcmp(k, "toggle_dev_hold") == 0) { g_cfg.toggle_dev_hold = atoi(v) ? 1 : 0; } /* FIX */
    else { return 0; }
    return 1;
}

/* W558 SBC-TOGGLES: eigene Schluessel (C1026). */
static int set_key_w558(const char *k, const char *v)
{
    if (strcmp(k, "chat_kbd_only") == 0) { g_cfg.chat_kbd_only = atoi(v) ? 1 : 0; } /* FIX */
    else if (strcmp(k, "sbc_gap_hold") == 0) { int ms = atoi(v); g_cfg.sbc_gap_hold = ms < 0 ? 0 : ms > 10000 ? 10000 : ms; } /* FIX */
    else { return 0; }
    return 1;
}

/* W559 SHOT-POSTFX: eigene Schluessel (C1026). */
static int set_key_w559(const char *k, const char *v)
{
    if (strcmp(k, "photo_fx") == 0) { g_cfg.photo_fx = atoi(v) ? 1 : 0; }
    else if (strcmp(k, "photo_test_ref") == 0) { g_cfg.photo_test_ref = atoi(v) ? 1 : 0; } /* TEST */
    else { return 0; }
    return 1;
}

/* W563 LOC-LIGHTS: eigene Schluessel (C1026). */
static int set_key_w563(const char *k, const char *v)
{
    if (strcmp(k, "loc_fx_zadd") == 0) { g_cfg.loc_fx_zadd = atoi(v) ? 1 : 0; } /* FIX */
    else { return 0; }
    return 1;
}
static int set_key_w567(const char *k, const char *v)
{
    if (strcmp(k, "loc_hatch_parentmove") == 0) { g_cfg.loc_hatch_parentmove = atoi(v) ? 1 : 0; } /* FIX */
    else { return 0; }
    return 1;
}

static void set_key_b(const char *k, const char *v);
static void set_key(const char *k, const char *v)
{
    if (set_key_w505(k, v) || set_key_w541(k, v) || set_key_w542(k, v) || set_key_w546(k, v) || set_key_w552(k, v) ||
        set_key_w553(k, v) || set_key_w558(k, v) || set_key_w559(k, v) || set_key_w563(k, v) || set_key_w567(k, v)) {
        return;
    }
    if (set_key_w561(k, v)) { /* W561 TREES-SKY */
        return;
    }
    if (set_key_w569(k, v)) { /* W569 LOC-ZFIGHT */
        return;
    }
    if (set_key_w583(k, v)) { /* W583 LOC-HIFPS-FX */
        return;
    }
    if (set_key_w594(k, v)) { /* W594 INTERP-ALL */
        return;
    }
    if (set_key_w468(k, v)) {
        return;
    }
    if (set_key_w447(k, v)) {
        return;
    }
    if (set_key_w443(k, v)) {
        return;
    }
    if (set_key_w520(k, v) || set_key_w523(k, v) || set_key_w540(k, v) || set_key_w550(k, v) || set_key_w562(k, v)) {
        return;
    }
    if (set_key_w564(k, v) || set_key_w568(k, v) || set_key_w581(k, v) || set_key_w577(k, v)) { /* W564, W568, W581, W577 */
        return;
    }
    if (set_key_w582(k, v)) { /* W582 TEX-DUMP-REAL */
        return;
    }
    if (set_key_w433(k, v) || set_key_w434(k, v)) {
        return;
    }
    if (set_key_w435(k, v) || set_key_w437(k, v) || set_key_w439(k, v) || set_key_w440(k, v) || set_key_w444(k, v) || set_key_w442(k, v) ||
        set_key_w446(k, v) || set_key_w474(k, v) || set_key_w448(k, v) || set_key_w451(k, v) || set_key_w454(k, v) ||
        set_key_w479(k, v) || set_key_w493(k, v) || set_key_w496(k, v) || set_key_w507(k, v) || set_key_w512(k, v) ||
        set_key_w515(k, v) || set_key_w518(k, v) || set_key_w518b(k, v) || set_key_w549(k, v) || set_key_w519(k, v)) {
        return;
    }
    if (set_key_remaster(k, v) || set_key_overlay(k, v) || set_key_vr(k, v) || set_key_w371(k, v) || set_key_w376(k, v) ||
        set_key_w395(k, v) || set_key_lsarb(k, v) || set_key_imlock(k, v) || set_key_w405(k, v) || set_key_w406(k, v) || set_key_w459(k, v) || set_key_w466(k, v) ||
        set_key_w410(k, v) || set_key_w412(k, v) || set_key_w413(k, v) || set_key_w415(k, v) || set_key_w417(k, v) ||
        set_key_w420(k, v) || set_key_w422(k, v) || set_key_w423(k, v) || set_key_w424(k, v) || set_key_w428(k, v) ||
        set_key_w429(k, v)) {
        return;
    }
    if (strcmp(k, "xbe_path") == 0) {
        strcpy_s(g_cfg.xbe_path, sizeof g_cfg.xbe_path, v);
    } else if (strcmp(k, "media_root") == 0) {
        strcpy_s(g_cfg.media_root, sizeof g_cfg.media_root, v);
    } else if (strcmp(k, "hdd_root") == 0) {
        strcpy_s(g_cfg.hdd_root, sizeof g_cfg.hdd_root, v);
    } else if (strcmp(k, "game_image") == 0) {
        strcpy_s(g_cfg.game_image, sizeof g_cfg.game_image, v);
    } else if (strcmp(k, "version_check") == 0) {
        g_cfg.version_check = atoi(v);
    } else if (strcmp(k, "allow_ntsc_u") == 0) { /* W229 US-PROFILE: seit W230 ohne Wirkung (Launcher/Skripte setzen es noch) - W461: ignoriert */
    } else if (strcmp(k, "ntsc_u") == 0) { /* W230 US-PLAY: Notbremse */
        g_cfg.ntsc_u = atoi(v);
    } else if (strcmp(k, "hdd_root_us") == 0) { /* W230 US-PLAY */
        strcpy_s(g_cfg.hdd_root_us, sizeof g_cfg.hdd_root_us, v);
    } else if (strcmp(k, "loc_boot") == 0) { /* W275 LOC-BOOT */
        g_cfg.loc_boot = atoi(v);
    } else if (strcmp(k, "hdd_root_loc") == 0) { /* W275 LOC-BOOT */
        strcpy_s(g_cfg.hdd_root_loc, sizeof g_cfg.hdd_root_loc, v);
    } else if (strcmp(k, "loc_replay") == 0) { /* W277 LOC-DISC (Test) */
        strcpy_s(g_cfg.loc_replay, sizeof g_cfg.loc_replay, v);
    } else if (strcmp(k, "loc_net") == 0) { /* W286 LOC-SYSLINK */
        g_cfg.loc_net = atoi(v);
    } else if (strcmp(k, "loc_net_addr") == 0) { /* W286 LOC-SYSLINK */
        strcpy_s(g_cfg.loc_net_addr, sizeof g_cfg.loc_net_addr, v);
    } else if (strcmp(k, "loc_net_port") == 0) { /* W286 LOC-SYSLINK */
        g_cfg.loc_net_port = atoi(v);
    } else if (strcmp(k, "loc_net_peers") == 0) { /* W286 LOC-SYSLINK */
        strcpy_s(g_cfg.loc_net_peers, sizeof g_cfg.loc_net_peers, v);
    } else if (strcmp(k, "loc_net_rtt") == 0) { /* W286 LOC-SYSLINK */
        g_cfg.loc_net_rtt = atoi(v);
    } else if (strcmp(k, "loc_net_nodelay") == 0) { /* W322 LOC-NETLAT */
        g_cfg.loc_net_nodelay = atoi(v);
    } else if (strcmp(k, "gpu_pref") == 0) { /* W370 LOC-RB-FALLBACK-US */
        g_cfg.gpu_pref = atoi(v);
    } else if (strcmp(k, "loc_net_leave_reset") == 0) { /* W350 LOC-REJOIN */
        g_cfg.loc_net_leave_reset = atoi(v);
    } else if (strcmp(k, "loc_netsim") == 0) { /* W322 LOC-NETLAT */
        strcpy_s(g_cfg.loc_netsim, sizeof g_cfg.loc_netsim, v);
    } else if (strcmp(k, "loc_transport") == 0) { /* W324 LOC-NETPLAY */
        strncpy_s(g_cfg.loc_transport, sizeof g_cfg.loc_transport, v, _TRUNCATE);
    } else if (strcmp(k, "loc_transport_port") == 0) { /* W324 */
        g_cfg.loc_transport_port = atoi(v);
    } else if (strcmp(k, "loc_transport_peers") == 0) { /* W324 TEST */
        strncpy_s(g_cfg.loc_transport_peers, sizeof g_cfg.loc_transport_peers, v, _TRUNCATE);
    } else if (strcmp(k, "loc_transport_proxy") == 0) { /* W324 */
        g_cfg.loc_transport_proxy = atoi(v);
    } else if (strcmp(k, "loc_test_netcut") == 0) { /* W366 TEST */
        strcpy_s(g_cfg.loc_test_netcut, sizeof g_cfg.loc_test_netcut, v);
    } else if (strcmp(k, "loc_transport_red") == 0) { /* W324 */
        g_cfg.loc_transport_red = atoi(v);
    } else if (strcmp(k, "loc_transport_gap") == 0) { /* W324 */
        g_cfg.loc_transport_gap = atoi(v);
    } else if (strcmp(k, "loc_transport_hold") == 0) { /* W324 */
        g_cfg.loc_transport_hold = atoi(v);
    } else if (strcmp(k, "loc_transport_qos") == 0) { /* W324 */
        g_cfg.loc_transport_qos = atoi(v);
    } else if (strcmp(k, "loc_transport_nodirect") == 0) { /* W324 TEST */
        g_cfg.loc_transport_nodirect = atoi(v);
    } else if (strcmp(k, "guest_wx") == 0) { /* W339 SEC-A3 */
        g_cfg.guest_wx = atoi(v);
    } else if (strcmp(k, "loc_crash_test") == 0) { /* W339 TEST */
        g_cfg.loc_crash_test = atoi(v);
    } else if (strcmp(k, "loc_crash_test_mode") == 0) { /* W339 TEST */
        g_cfg.loc_crash_test_mode = atoi(v);
    } else if (strcmp(k, "loc_lobby") == 0) { /* W324 */
        strncpy_s(g_cfg.loc_lobby, sizeof g_cfg.loc_lobby, v, _TRUNCATE);
    } else if (strcmp(k, "loc_lobby_room") == 0) { /* W324 */
        strncpy_s(g_cfg.loc_lobby_room, sizeof g_cfg.loc_lobby_room, v, _TRUNCATE);
    } else if (strcmp(k, "loc_lobby_pilot") == 0) { /* W324 */
        strncpy_s(g_cfg.loc_lobby_pilot, sizeof g_cfg.loc_lobby_pilot, v, _TRUNCATE);
    } else if (strcmp(k, "loc_lobby_role") == 0) { /* W324 */
        strncpy_s(g_cfg.loc_lobby_role, sizeof g_cfg.loc_lobby_role, v, _TRUNCATE);
    } else if (strcmp(k, "loc_lobby_code") == 0) { /* W334: Raumcode (leer = eigene Lobby anlegen) */
        strncpy_s(g_cfg.loc_lobby_code, sizeof g_cfg.loc_lobby_code, v, _TRUNCATE);
    } else if (strcmp(k, "loc_lobby_spki") == 0) { /* W334: Pin eines anderen Treffpunkts (SECURITY.md 3.6) */
        strncpy_s(g_cfg.loc_lobby_spki, sizeof g_cfg.loc_lobby_spki, v, _TRUNCATE);
    } else if (strcmp(k, "loc_relays") == 0) { /* W324 */
        strncpy_s(g_cfg.loc_relays, sizeof g_cfg.loc_relays, v, _TRUNCATE);
    } else if (strcmp(k, "loc_net_diag") == 0) { /* W286 DIAG */
        g_cfg.loc_net_diag = atoi(v);
    } else if (strcmp(k, "loc_sync") == 0) { /* W297 DIAG */
        g_cfg.loc_sync = atoi(v);
    } else if (strcmp(k, "loc_steps") == 0) { /* W297 TEST */
        strcpy_s(g_cfg.loc_steps, sizeof g_cfg.loc_steps, v);
    } else if (strcmp(k, "loc_replay_tick") == 0) { /* W297 TEST */
        strcpy_s(g_cfg.loc_replay_tick, sizeof g_cfg.loc_replay_tick, v);
    } else if (strcmp(k, "loc_sync_every") == 0) { /* W297 */
        g_cfg.loc_sync_every = atoi(v);
    } else if (strcmp(k, "loc_pace_diag") == 0) { /* W320 DIAG */
        g_cfg.loc_pace_diag = atoi(v);
    } else if (strcmp(k, "loc_direct_present") == 0) { /* W320 LOC-PERF */
        g_cfg.loc_direct_present = atoi(v);
    } else if (strcmp(k, "loc_interp") == 0) { /* W323 LOC-INTERP */
        g_cfg.loc_interp = atoi(v);
    } else if (strcmp(k, "loc_interp_anchor") == 0) { /* W340 LOC-FRAMES */
        g_cfg.loc_interp_anchor = atoi(v);
    } else if (strcmp(k, "loc_interp_copy") == 0) { /* W340 LOC-FRAMES */
        g_cfg.loc_interp_copy = atoi(v);
    } else if (strcmp(k, "loc_interp_rzalt") == 0) { /* W349 LOC-FRAMES-2 */
        g_cfg.loc_interp_rzalt = atoi(v);
    } else if (strcmp(k, "loc_ui_diag") == 0) { /* DIAG(W349) */
        g_cfg.loc_ui_diag = atoi(v);
    } else if (strcmp(k, "loc_interp_dbg") == 0) { /* DIAG(W349 LOC-FRAMES-2) */
        g_cfg.loc_interp_dbg = atoi(v);
    } else if (strcmp(k, "loc_interp_rejcam") == 0) { /* W340 LOC-FRAMES */
        g_cfg.loc_interp_rejcam = atoi(v);
    } else if (strcmp(k, "loc_widescreen") == 0) { /* W326 LOC-WIDE */
        g_cfg.loc_widescreen = atoi(v);
        if (g_cfg.loc_widescreen < 0 || g_cfg.loc_widescreen > 2) { g_cfg.loc_widescreen = 0; }
    } else if (strcmp(k, "loc_rb_spike") == 0) { /* W325 DIAG */
        g_cfg.loc_rb_spike = atoi(v);
    } else if (strcmp(k, "loc_rb_opts") == 0) { /* W325 DIAG */
        strcpy_s(g_cfg.loc_rb_opts, sizeof g_cfg.loc_rb_opts, v);
    } else if (strcmp(k, "loc_rb") == 0) { /* W330 LOC-ROLLBACK-R1 */
        g_cfg.loc_rb = atoi(v);
    } else if (strcmp(k, "loc_rb_input") == 0) { /* W338 LOC-ROLLBACK-R2 */
        g_cfg.loc_rb_input = atoi(v);
    } else if (strcmp(k, "loc_rb_delay") == 0) { /* W338 */
        g_cfg.loc_rb_delay = atoi(v);
    } else if (strcmp(k, "loc_fields") == 0) { /* W320 TEST */
        g_cfg.loc_fields = atoi(v);
    } else if (strcmp(k, "loc_pad_keys") == 0) { /* W286 LOC-SYSLINK */
        g_cfg.loc_pad_keys = atoi(v);
    } else if (strcmp(k, "loc_mouse") == 0) { /* W341 LOC-MOUSE */
        g_cfg.loc_mouse = atoi(v);
    } else if (strcmp(k, "loc_mouse_test") == 0) { /* W341 TEST */
        g_cfg.loc_mouse_test = atoi(v);
    } else if (strcmp(k, "save_check") == 0) {
        g_cfg.save_check = atoi(v);
    } else if (strcmp(k, "save_lock") == 0) { /* W190 SAVE-LOCK */
        g_cfg.save_lock = atoi(v);
    } else if (strcmp(k, "savelock_selftest") == 0) {
        g_cfg.savelock_selftest = atoi(v);
    } else if (strcmp(k, "host_dir_enum") == 0) {
        g_cfg.host_dir_enum = atoi(v);
    } else if (strcmp(k, "directory_selftest") == 0) {
        g_cfg.directory_selftest = atoi(v);
    } else if (strcmp(k, "xlaunch_self") == 0) {
        g_cfg.xlaunch_self = atoi(v);
    } else if (strcmp(k, "xlaunch_replay") == 0) {
        g_cfg.xlaunch_replay = atoi(v);
    } else if (strcmp(k, "iso_selftest") == 0) {
        g_cfg.iso_selftest = atoi(v);
    } else if (strcmp(k, "width") == 0) {
        g_cfg.width = (unsigned)atoi(v);
    } else if (strcmp(k, "height") == 0) {
        g_cfg.height = (unsigned)atoi(v);
    } else if (strcmp(k, "present_interval") == 0) {
        g_cfg.present_interval = atoi(v);
    } else if (strcmp(k, "fps_limit") == 0) {
        g_cfg.fps_limit = atoi(v);
    } else if (strcmp(k, "window_hidden") == 0) {
        g_cfg.window_hidden = atoi(v);
    } else if (strcmp(k, "ui_thread") == 0) {
        g_cfg.ui_thread = atoi(v);
    } else if (strcmp(k, "window_mode") == 0) {
        g_cfg.window_mode = atoi(v);
    } else if (strcmp(k, "fs_width") == 0) {
        g_cfg.fs_width = (unsigned)atoi(v);
    } else if (strcmp(k, "fs_height") == 0) {
        g_cfg.fs_height = (unsigned)atoi(v);
    } else if (strcmp(k, "fs_hz") == 0) {
        g_cfg.fs_hz = atoi(v);
    } else if (strcmp(k, "fs_monitor") == 0) {
        g_cfg.fs_monitor = atoi(v);
    } else if (strcmp(k, "alt_enter") == 0) {
        g_cfg.alt_enter = atoi(v);
    } else if (strcmp(k, "alt_enter_mode") == 0) {
        g_cfg.alt_enter_mode = atoi(v);
    } else if (strcmp(k, "win_resize") == 0) {
        g_cfg.win_resize = atoi(v);
    } else if (strcmp(k, "dpi_aware") == 0) {
        g_cfg.dpi_aware = atoi(v);
    } else if (strcmp(k, "fs_interp_match") == 0) {
        g_cfg.fs_interp_match = atoi(v);
    } else if (strcmp(k, "winmode_test") == 0) {
        g_cfg.winmode_test = atoi(v);
    } else if (strcmp(k, "winmode_alt_every") == 0) {
        g_cfg.winmode_alt_every = atoi(v);
    } else if (strcmp(k, "winmode_alt_from") == 0) {
        g_cfg.winmode_alt_from = atoi(v);
    } else if (strcmp(k, "winmode_alt_max") == 0) {
        g_cfg.winmode_alt_max = atoi(v);
    } else if (strcmp(k, "fog_scale") == 0 || strcmp(k, "draw_distance_scale") == 0) {
        /* W461: nie verdrahtet (nur geloggt) - in Nutzer-cfgs vorhanden, daher gelesen und ignoriert */
    } else if (strcmp(k, "level") == 0) {
        g_cfg.level = atoi(v);
    } else if (strcmp(k, "per_call") == 0) {
        /* W461: ohne Leser - in Nutzer-cfgs vorhanden, daher gelesen und ignoriert */
    } else if (strcmp(k, "syscall_trace") == 0) {
        g_cfg.syscall_trace = atoi(v);
    } else if (strcmp(k, "hle_arity_check") == 0) {
        g_cfg.hle_arity_check = atoi(v);
    } else if (strcmp(k, "hlog_keep") == 0) {
        g_cfg.hlog_keep = atoi(v);
    } else if (strcmp(k, "diag_states") == 0) {
        g_cfg.diag_states = atoi(v);
    } else if (strcmp(k, "state_diag") == 0) {
        g_cfg.state_diag = atoi(v);
    } else if (strcmp(k, "state_every") == 0) {
        g_cfg.state_every = atoi(v);
    } else if (strcmp(k, "startup_diag") == 0) {
        g_cfg.startup_diag = atoi(v);
    } else if (strcmp(k, "combat_diag") == 0) {
        g_cfg.combat_diag = atoi(v);
    } else if (strcmp(k, "cam_diag") == 0) {
        g_cfg.cam_diag = atoi(v);
    } else if (strcmp(k, "campaign_diag") == 0) {
        g_cfg.campaign_diag = atoi(v);
    } else if (strcmp(k, "gear_diag") == 0) {
        g_cfg.gear_diag = atoi(v);
    } else if (strcmp(k, "aimat_antiwindup") == 0) {
        g_cfg.aimat_antiwindup = atoi(v);
    } else if (strcmp(k, "poll_census") == 0) {
        g_cfg.poll_census = atoi(v);
    } else if (strcmp(k, "nullcall_diag") == 0) {
        g_cfg.nullcall_diag = atoi(v);
    } else if (strcmp(k, "contig_diag") == 0) {
        g_cfg.contig_diag = atoi(v);
    } else if (strcmp(k, "watch") == 0) {
        strncpy_s(g_cfg.watch, sizeof g_cfg.watch, v,
                  sizeof g_cfg.watch - 1);
    } else if (strcmp(k, "fair_cs") == 0) {
        g_cfg.fair_cs = atoi(v);
    } else if (strcmp(k, "thread_priorities") == 0) {
        g_cfg.thread_priorities = atoi(v);
    } else if (strcmp(k, "resume_yield_ms") == 0) {
        g_cfg.resume_yield_ms = atoi(v);
    } else if (strcmp(k, "safe_suspend") == 0) {
        g_cfg.safe_suspend = atoi(v);
    } else if (strcmp(k, "safe_suspend_sync") == 0) {
        g_cfg.safe_suspend_sync = atoi(v);
    } else if (strcmp(k, "diag_lock_model") == 0) {
        g_cfg.diag_lock_model = atoi(v);
    } else if (strcmp(k, "diag_lock_inject") == 0) {
        g_cfg.diag_lock_inject = atoi(v);
    } else if (strcmp(k, "hlock_spin") == 0) {
        g_cfg.hlock_spin = atoi(v);
    } else if (strcmp(k, "hlog_async") == 0) { /* PERF(PERF-TICK,W168) */
        g_cfg.hlog_async = atoi(v);
    } else if (strcmp(k, "audio_decode_par") == 0) { /* PERF(PERF-TICK,W168) */
        g_cfg.audio_decode_par = atoi(v);
    } else if (strcmp(k, "audio_mix_yield") == 0) { /* PERF(PERF-TICK,W168) */
        g_cfg.audio_mix_yield = atoi(v);
    } else if (strcmp(k, "audio_lock_diag") == 0) { /* DIAG(PERF-TICK,W168) */
        g_cfg.audio_lock_diag = atoi(v);
    } else if (strcmp(k, "audio_setbuf_fast") == 0) { /* PERF(PERF-TICK,W168) */
        g_cfg.audio_setbuf_fast = atoi(v);
    } else if (strcmp(k, "audio_setbuf_len") == 0) {
        g_cfg.audio_setbuf_len = atoi(v);
    } else if (strcmp(k, "seek_cache") == 0) {
        g_cfg.seek_cache = atoi(v);
    } else if (strcmp(k, "tsc_freq") == 0) {
        g_cfg.tsc_freq = atoi(v);
    } else if (strcmp(k, "audio_ring_clip") == 0) {
        g_cfg.audio_ring_clip = atoi(v);
    } else if (strcmp(k, "pad_replay_gate") == 0) {
        g_cfg.pad_replay_gate = atoi(v);
    } else if (strcmp(k, "pad_axis_arb") == 0) {
        g_cfg.pad_axis_arb = atoi(v);
    } else if (strcmp(k, "pad_arb_dead") == 0) {
        g_cfg.pad_arb_dead = atoi(v);
    } else if (strcmp(k, "pad_mouse_wake") == 0) {
        g_cfg.pad_mouse_wake = atoi(v);
    } else if (strcmp(k, "pad_mouse_off") == 0) {
        g_cfg.pad_mouse_off = atoi(v);
    } else if (strcmp(k, "pad_dz_stick") == 0) {
        g_cfg.pad_dz_stick = atoi(v);
        if (g_cfg.pad_dz_stick < 0) g_cfg.pad_dz_stick = 0;
        if (g_cfg.pad_dz_stick > 90) g_cfg.pad_dz_stick = 90;
    } else if (strcmp(k, "aim_assist") == 0) { /* W236 */
        g_cfg.aim_assist = atoi(v);
        if (g_cfg.aim_assist < 0 || g_cfg.aim_assist > 2) g_cfg.aim_assist = 0;
    } else if (strcmp(k, "aim_assist_edge") == 0) {
        g_cfg.aim_assist_edge = atoi(v);
        if (g_cfg.aim_assist_edge < 30) g_cfg.aim_assist_edge = 30;
        if (g_cfg.aim_assist_edge > 100) g_cfg.aim_assist_edge = 100;
    } else if (strcmp(k, "stick_aim") == 0) { /* W271: position|relative */
        g_cfg.stick_aim = (_stricmp(v, "relative") == 0 || _stricmp(v, "rate") == 0 ||
                           _stricmp(v, "relativ") == 0 || atoi(v) == 1) ? 1 : 0;
    } else if (strcmp(k, "stick_aim_sens") == 0) {
        g_cfg.stick_aim_sens = atoi(v);
        if (g_cfg.stick_aim_sens < 1) g_cfg.stick_aim_sens = 1;
        if (g_cfg.stick_aim_sens > 16) g_cfg.stick_aim_sens = 16;
    } else if (strcmp(k, "stick_aim_accel") == 0) {
        g_cfg.stick_aim_accel = atoi(v);
        if (g_cfg.stick_aim_accel < 0) g_cfg.stick_aim_accel = 0;
        if (g_cfg.stick_aim_accel > 4) g_cfg.stick_aim_accel = 4;
    } else if (strcmp(k, "aim_turn") == 0) {
        /* W218-Altwert (alpha.6): "Fadenkreuz am Rand dreht den Mech" ist
         * entfallen (Nutzer 14.11.); gemeint war die gekoppelte Ziel-/
         * Blicksteuerung -> Stufe 1. aim_turn=0 laesst aim_assist unberuehrt. */
        if (atoi(v)) g_cfg.aim_assist = 1;
    } else if (strcmp(k, "aim_turn_thresh") == 0 ||
               strcmp(k, "aim_turn_gain") == 0) {
        /* W218-Altwerte ohne Wirkung (still ignoriert) */
    } else if (strcmp(k, "auto_gear") == 0) {
        g_cfg.auto_gear = atoi(v) ? 1 : 0;
    } else if (strcmp(k, "pad_dz_trig") == 0) {
        g_cfg.pad_dz_trig = atoi(v);
        if (g_cfg.pad_dz_trig < 0) g_cfg.pad_dz_trig = 0;
        if (g_cfg.pad_dz_trig > 90) g_cfg.pad_dz_trig = 90;
    } else if (strcmp(k, "audio_ring_overwrite") == 0) {
        g_cfg.audio_ring_overwrite = atoi(v);
    } else if (strcmp(k, "audio_sync_diag") == 0) {
        g_cfg.audio_sync_diag = atoi(v);
    } else if (strcmp(k, "audio_bink_sync") == 0) {
        g_cfg.audio_bink_sync = atoi(v);
    } else if (strcmp(k, "audio_ring_underrun") == 0) {
        g_cfg.audio_ring_underrun = atoi(v);
    } else if (strcmp(k, "audio_test_stall_ms") == 0) {
        g_cfg.audio_test_stall_ms = atoi(v);
    } else if (strcmp(k, "audio_test_stall_at") == 0) {
        g_cfg.audio_test_stall_at = atoi(v);
    } else if (strcmp(k, "audio_bink_delay") == 0) {
        g_cfg.audio_bink_delay = atoi(v);
    } else if (strcmp(k, "audio_low_latency") == 0) {
        g_cfg.audio_low_latency = atoi(v);
    } else if (strcmp(k, "audio_wrap_diag") == 0) {
        g_cfg.audio_wrap_diag = atoi(v);
    } else if (strcmp(k, "audio_ithis_fix") == 0) {
        g_cfg.audio_ithis_fix = atoi(v);
    } else if (strcmp(k, "audio_sfx_diag") == 0) {
        g_cfg.audio_sfx_diag = atoi(v);
    } else if (strcmp(k, "audio_oneshot_fix") == 0) {
        g_cfg.audio_oneshot_fix = atoi(v);
    } else if (strcmp(k, "audio_filter") == 0) {
        g_cfg.audio_filter = atoi(v);
    } else if (strcmp(k, "audio_level_diag") == 0) {
        g_cfg.audio_level_diag = atoi(v);
    } else if (strcmp(k, "loc_audio") == 0) { /* W298 LOC-AUDIO */
        g_cfg.loc_audio = atoi(v);
    } else if (strcmp(k, "volume_master") == 0 || strcmp(k, "volume_music") == 0 || /* W303 AUDIO-VOLUME */
               strcmp(k, "volume_sfx") == 0 || strcmp(k, "volume_voice") == 0) {
        int vol = atoi(v); /* 0..100 klemmen */
        vol = vol < 0 ? 0 : (vol > 100 ? 100 : vol);
        if (strcmp(k, "volume_master") == 0) { g_cfg.volume_master = vol; }
        else if (strcmp(k, "volume_music") == 0) { g_cfg.volume_music = vol; }
        else if (strcmp(k, "volume_sfx") == 0) { g_cfg.volume_sfx = vol; }
        else { g_cfg.volume_voice = vol; }
    } else if (strcmp(k, "audio_menu_sfx") == 0) {
        g_cfg.audio_menu_sfx = atoi(v);
    } else if (strcmp(k, "audio_voice_diag") == 0) {
        g_cfg.audio_voice_diag = atoi(v);
    } else if (strcmp(k, "audio_loop_fix") == 0) {
        g_cfg.audio_loop_fix = atoi(v);
    } else if (strcmp(k, "audio_pitch_range") == 0) {
        g_cfg.audio_pitch_range = atoi(v);
    } else if (strcmp(k, "audio_freq_xdk") == 0) {
        g_cfg.audio_freq_xdk = atoi(v);
    } else if (strcmp(k, "audio_pitch_diag") == 0) {
        g_cfg.audio_pitch_diag = atoi(v);
    } else if (strcmp(k, "audio_adpcm_lerp") == 0) {
        g_cfg.audio_adpcm_lerp = atoi(v);
    } else if (strcmp(k, "audio_3d") == 0) {
        g_cfg.audio_3d = atoi(v);
    } else if (strcmp(k, "audio_process_async") == 0) {
        g_cfg.audio_process_async = atoi(v);
    } else if (strcmp(k, "tex_size_header") == 0) {
        g_cfg.tex_size_header = atoi(v);
    } else if (strcmp(k, "im_ring") == 0) {
        g_cfg.im_ring = atoi(v);
    } else if (strcmp(k, "res_refcount") == 0) {
        g_cfg.res_refcount = atoi(v);
    } else if (strcmp(k, "host_hi_addr") == 0) { /* FIX(TEX-WHITE-AMD,W315) */
        g_cfg.host_hi_addr = atoi(v);
    } else if (strcmp(k, "contig_hi_place") == 0) { /* FIX(ISSUE-TEX) */
        g_cfg.contig_hi_place = atoi(v);
    } else if (strcmp(k, "contig_img0_guard") == 0) { /* FIX(ISSUE-TEX) */
        g_cfg.contig_img0_guard = atoi(v);
    } else if (strcmp(k, "contig_lowq_test") == 0) { /* TEST(ISSUE-TEX) */
        g_cfg.contig_lowq_test = atoi(v);
    } else if (strcmp(k, "contig_hi_test") == 0) { /* TEST(W315) */
        g_cfg.contig_hi_test = atoi(v);
    } else if (strcmp(k, "contig_alias_test") == 0) {
        g_cfg.contig_alias_test = (int)strtoul(v, NULL, 0);
    } else if (strcmp(k, "contig_noalias") == 0) {
        g_cfg.contig_noalias = atoi(v);
    } else if (strcmp(k, "contig_free") == 0) {
        g_cfg.contig_free = atoi(v);
    } else if (strcmp(k, "contig_reuse") == 0) {
        g_cfg.contig_reuse = atoi(v);
    } else if (strcmp(k, "contig_reuse_ms") == 0) {
        g_cfg.contig_reuse_ms = atoi(v);
    } else if (strcmp(k, "phys_exact") == 0) {
        g_cfg.phys_exact = atoi(v);
    } else if (strcmp(k, "hdr_hybrid") == 0) {
        g_cfg.hdr_hybrid = atoi(v);
    } else if (strcmp(k, "hdr_race_test") == 0) {
        g_cfg.hdr_race_test = atoi(v);
    } else if (strcmp(k, "fatx_stale_extend") == 0) {
        g_cfg.fatx_stale_extend = atoi(v);
    } else if (strcmp(k, "xbox_blend") == 0) {
        g_cfg.xbox_blend = atoi(v);
    } else if (strcmp(k, "ctx_lock") == 0) {
        g_cfg.ctx_lock = atoi(v);
    } else if (strcmp(k, "tex_evict") == 0) {
        g_cfg.tex_evict = atoi(v);
    } else if (strcmp(k, "tex_cache_max") == 0) {
        g_cfg.tex_cache_max = atoi(v);
    } else if (strcmp(k, "tex_cache_lru") == 0) {
        g_cfg.tex_cache_lru = atoi(v);
    } else if (strcmp(k, "tex_hdr_check") == 0) {
        g_cfg.tex_hdr_check = atoi(v);
    } else if (strcmp(k, "rt_init_clear") == 0) {
        g_cfg.rt_init_clear = atoi(v);
    } else if (strcmp(k, "tex_throttle_retry") == 0) { /* FIX(TEX-WHITE-UI,W307) */
        g_cfg.tex_throttle_retry = atoi(v);
    } else if (strcmp(k, "tex_hud_guard") == 0) { /* FIX(HUDFREEZE,W345) */
        g_cfg.tex_hud_guard = atoi(v);
    } else if (strcmp(k, "tex_lw_drop_test") == 0) { /* TEST(HUDFREEZE,W345) */
        g_cfg.tex_lw_drop_test = atoi(v);
    } else if (strcmp(k, "tex_up_budget") == 0) { /* DIAG(TEX-WHITE-UI,W307) */
        g_cfg.tex_up_budget = atoi(v);
    } else if (strcmp(k, "d3d_debug") == 0) { /* DIAG(AMD-ARTIFACTS,W302) */
        g_cfg.d3d_debug = atoi(v);
    } else if (strcmp(k, "d3d_warp") == 0) {
        g_cfg.d3d_warp = atoi(v);
    } else if (strcmp(k, "interp_shots_mrel") == 0) { /* DIAG(W302) */
        g_cfg.interp_shots_mrel = atoi(v);
    } else if (strcmp(k, "interp_shots_scene") == 0) { /* DIAG(W315): Liste "0x1B,0x2F" */
        const char *q = v;
        int i;
        for (i = 0; i < 4; i++) {
            char *e = NULL;
            g_cfg.interp_shots_scene[i] = (unsigned)strtoul(q, &e, 0);
            if (!e || e == q) { g_cfg.interp_shots_scene[i] = 0; break; }
            q = e;
            while (*q == ',' || *q == ' ') { q++; }
        }
        for (; i < 4; i++) { g_cfg.interp_shots_scene[i] = 0; }
    } else if (strcmp(k, "interp_shots_sdelay") == 0) { /* DIAG(W315) */
        g_cfg.interp_shots_sdelay = atoi(v);
    } else if (strcmp(k, "bloom_vsc") == 0) { /* DIAG(ISSUE-LIGHT) */
        g_cfg.bloom_vsc = atoi(v);
    } else if (strcmp(k, "test_god") == 0) { /* TEST(ISSUE-LIGHT) */
        g_cfg.test_god = atoi(v);
    } else if (strcmp(k, "mission_autostart_steps") == 0) { /* TEST(W315) */
        g_cfg.mission_autostart_steps = atoi(v);
    } else if (strcmp(k, "tex_missing_mark") == 0) { /* DIAG(TEX-WHITE-AMD,W315) */
        g_cfg.tex_missing_mark = atoi(v);
    } else if (strcmp(k, "d3d_no_threadopt") == 0) { /* DIAG(W302) */
        g_cfg.d3d_no_threadopt = atoi(v);
    } else if (strcmp(k, "d3d_warp_core") == 0) {
        g_cfg.d3d_warp_core = atoi(v);
    } else if (strcmp(k, "shader_nan_mark") == 0) {
        g_cfg.shader_nan_mark = atoi(v);
    } else if (strcmp(k, "hd_mark") == 0) {
        g_cfg.hd_mark = atoi(v);
    } else if (strcmp(k, "post_sanitize") == 0) { /* FIX(AMD-ARTIFACTS,W302) */
        g_cfg.post_sanitize = atoi(v);
    } else if (strcmp(k, "rt_hazard_unbind") == 0) { /* FIX(AMD-ARTIFACTS,W302) */
        g_cfg.rt_hazard_unbind = atoi(v);
    } else if (strcmp(k, "tex_reuse_inval") == 0) {
        g_cfg.tex_reuse_inval = atoi(v);
    } else if (strcmp(k, "tex_upload_guard") == 0) {
        g_cfg.tex_upload_guard = atoi(v);
    } else if (strcmp(k, "screenshot_jpg") == 0) {
        g_cfg.screenshot_jpg = atoi(v);
    } else if (strcmp(k, "memscan_every") == 0) {
        g_cfg.memscan_every = atoi(v);
    } else if (strcmp(k, "tex_swz06") == 0) {
        g_cfg.tex_swz06 = atoi(v);
    } else if (strcmp(k, "lin_tex_rect") == 0) {
        g_cfg.lin_tex_rect = atoi(v);
    } else if (strcmp(k, "lin_rhw_range") == 0) {
        g_cfg.lin_rhw_range = atoi(v);
    } else if (strcmp(k, "film_tex_keep") == 0) { /* W261 */
        g_cfg.film_tex_keep = atoi(v);
    } else if (strcmp(k, "rtt") == 0) {
        g_cfg.rtt = atoi(v);
    } else if (strcmp(k, "rtt_readback") == 0) {
        g_cfg.rtt_readback = atoi(v);
    } else if (strcmp(k, "rtt_rb_sync") == 0) {
        g_cfg.rtt_rb_sync = atoi(v);
    } else if (strcmp(k, "rtt_rb_cpu_ofs") == 0) {
        g_cfg.rtt_rb_cpu_ofs = atoi(v);
    } else if (strcmp(k, "rtt_rb_diag") == 0) {
        g_cfg.rtt_rb_diag = atoi(v);
    } else if (strcmp(k, "rtt_lock_stale") == 0) { /* W310 */
        g_cfg.rtt_lock_stale = atoi(v);
    } else if (strcmp(k, "rtt_stale") == 0) {
        g_cfg.rtt_stale = atoi(v);
    } else if (strcmp(k, "rtt_selfcopy") == 0) {
        g_cfg.rtt_selfcopy = atoi(v);
    } else if (strcmp(k, "rtt_selfclip") == 0) {
        g_cfg.rtt_selfclip = atoi(v);
    } else if (strcmp(k, "aspect_mode") == 0) {
        g_cfg.aspect_mode = atoi(v);
    } else if (strcmp(k, "edge_mode") == 0) { /* W107 */
        g_cfg.edge_mode = atoi(v);
    } else if (strcmp(k, "edge_fade_width") == 0) {
        g_cfg.edge_fade_width = atoi(v);
    } else if (strcmp(k, "edge_fade_strength") == 0) {
        g_cfg.edge_fade_strength = atoi(v);
    } else if (strcmp(k, "cockpit_persp") == 0) { /* W191 UW-PERSP */
        g_cfg.cockpit_persp = atoi(v);
    } else if (strcmp(k, "cockpit_panini") == 0) {
        g_cfg.cockpit_panini = atoi(v);
    } else if (strcmp(k, "cockpit_panini_d") == 0) {
        g_cfg.cockpit_panini_d = atoi(v);
    } else if (strcmp(k, "cockpit_panini_frame") == 0) {
        g_cfg.cockpit_panini_frame = atoi(v);
    } else if (strcmp(k, "fx_wireframe") == 0) { /* W240 FX-EXPERIMENTAL */
        g_cfg.fx_wireframe = atoi(v) ? 1 : 0;
    } else if (strcmp(k, "fx_vaporwave") == 0) { /* W240 FX-EXPERIMENTAL */
        g_cfg.fx_vaporwave = atoi(v) ? 1 : 0;
    } else if (strcmp(k, "cockpit_width") == 0) { /* W235 COCKPIT-WIDTH */
        g_cfg.cockpit_width = atoi(v);
    } else if (strcmp(k, "replay_fx_live") == 0) { /* W299 REPLAY-FX */
        g_cfg.replay_fx_live = atoi(v);
        if (g_cfg.replay_fx_live < 0 || g_cfg.replay_fx_live > 8) { g_cfg.replay_fx_live = 0; }
    } else if (strcmp(k, "monitor_view") == 0) { /* W319 MONITOR-VIEW */
        g_cfg.monitor_view = atoi(v);
        if (g_cfg.monitor_view < 0 || g_cfg.monitor_view > 2) { g_cfg.monitor_view = 0; }
    } else if (strcmp(k, "monitor_view_diag") == 0) { /* DIAG(W319) */
        g_cfg.monitor_view_diag = atoi(v);
    } else if (strcmp(k, "ent_dump") == 0) { /* DIAG(ISSUE-GEO) */
        g_cfg.ent_dump = atoi(v);
    } else if (strcmp(k, "heli_shots") == 0) { /* DIAG(ISSUE-GEO) */
        g_cfg.heli_shots = atoi(v);
    } else if (strcmp(k, "heli_call") == 0) { /* DIAG(ISSUE-GEO) */
        g_cfg.heli_call = atoi(v);
    } else if (strcmp(k, "cockpit_hide") == 0) { /* W268 COCKPIT-HIDE */
        g_cfg.cockpit_hide = atoi(v) ? 1 : 0;
    } else if (strcmp(k, "cockpit_persp_pause") == 0) {
        g_cfg.cockpit_persp_pause = atoi(v);
    } else if (strcmp(k, "cockpit_persp_dist") == 0) {
        g_cfg.cockpit_persp_dist = atoi(v);
    } else if (strcmp(k, "cockpit_persp_ref") == 0) {
        g_cfg.cockpit_persp_ref = atoi(v);
    } else if (strcmp(k, "cockpit_zoom") == 0) {
        g_cfg.cockpit_zoom = atoi(v);
    } else if (strcmp(k, "cockpit_persp_cycle") == 0) {
        strncpy_s(g_cfg.cockpit_persp_cycle, sizeof g_cfg.cockpit_persp_cycle, v, _TRUNCATE);
    } else if (strcmp(k, "cockpit_persp_shots") == 0) {
        strncpy_s(g_cfg.cockpit_persp_shots, sizeof g_cfg.cockpit_persp_shots, v, _TRUNCATE);
    } else if (strcmp(k, "cockpit_persp_diag") == 0) {
        g_cfg.cockpit_persp_diag = atoi(v);
    } else if (strcmp(k, "edge_ab") == 0) {
        g_cfg.edge_ab = atoi(v);
    } else if (strcmp(k, "m3d_census") == 0) {
        g_cfg.m3d_census = atoi(v);
    } else if (strcmp(k, "sbar_diag") == 0) {
        g_cfg.sbar_diag = atoi(v);
    } else if (strcmp(k, "sbar_skip_xp") == 0) {
        g_cfg.sbar_skip_xp = (unsigned)strtoul(v, NULL, 0);
    } else if (strcmp(k, "sbar_probe") == 0) {
        sscanf_s(v, "%d:%d:%d:%d", &g_cfg.sbar_probe[0], &g_cfg.sbar_probe[1], &g_cfg.sbar_probe[2], &g_cfg.sbar_probe[3]);
    } else if (strcmp(k, "m3d_census_skip") == 0) {
        g_cfg.m3d_census_skip = atoi(v);
    } else if (strcmp(k, "m3d_census_gate") == 0) {
        g_cfg.m3d_census_gate = atoi(v);
    } else if (strcmp(k, "loc_census_from") == 0) { /* W285 LOC-RENDER (DIAG) */
        g_cfg.loc_census_from = atoi(v);
    } else if (strcmp(k, "loc_bbtex") == 0) { /* W285 LOC-RENDER */
        g_cfg.loc_bbtex = atoi(v);
    } else if (strcmp(k, "loc_hatch_lights") == 0) { /* W495 HATCH-LIGHTS */
        g_cfg.loc_hatch_lights = atoi(v);
    } else if (strcmp(k, "loc_visq") == 0) { /* W297 LOC-MISSION */
        g_cfg.loc_visq = atoi(v);
    } else if (strcmp(k, "loc_text_clear") == 0) { /* W297 LOC-MISSION */
        g_cfg.loc_text_clear = atoi(v);
    } else if (strcmp(k, "loc_vpreset") == 0) { /* W297 LOC-MISSION */
        g_cfg.loc_vpreset = atoi(v);
    } else if (strcmp(k, "loc_vismap") == 0) { /* W311 LOC-MISSION-RENDER */
        g_cfg.loc_vismap = atoi(v);
    } else if (strcmp(k, "loc_short3") == 0) { /* W311 LOC-MISSION-RENDER */
        g_cfg.loc_short3 = atoi(v);
    } else if (strcmp(k, "loc_vdata_s") == 0) { /* W342 LOC-DISPLAY */
        g_cfg.loc_vdata_s = atoi(v);
    } else if (strcmp(k, "loc_nodummy") == 0) { /* W297 LOC-MISSION */
        g_cfg.loc_nodummy = atoi(v);
    } else if (strcmp(k, "loc_bumpenv") == 0) { /* W285 LOC-RENDER */
        g_cfg.loc_bumpenv = atoi(v);
    } else if (strcmp(k, "loc_psdump") == 0) { /* W285 LOC-RENDER (DIAG) */
        g_cfg.loc_psdump = atoi(v);
    } else if (strcmp(k, "loc_shading") == 0) { /* W285 LOC-RENDER */
        g_cfg.loc_shading = atoi(v);
    } else if (strcmp(k, "loc_rtuv") == 0) { /* W285 LOC-RENDER */
        g_cfg.loc_rtuv = atoi(v);
    } else if (strcmp(k, "loc_glow") == 0) { /* W285 LOC-RENDER */
        g_cfg.loc_glow = atoi(v);
    } else if (strcmp(k, "loc_census_draws") == 0) { /* W285 LOC-RENDER (DIAG) */
        g_cfg.loc_census_draws = atoi(v);
    } else if (strcmp(k, "vsh_color") == 0) {
        g_cfg.vsh_color = atoi(v);
    } else if (strcmp(k, "im_zero_explicit") == 0) {
        g_cfg.im_zero_explicit = atoi(v);
    } else if (strcmp(k, "blend_alpha") == 0) {
        g_cfg.blend_alpha = atoi(v);
    } else if (strcmp(k, "short2_raw") == 0) {
        g_cfg.short2_raw = atoi(v);
    } else if (strcmp(k, "getstate_fix") == 0) {
        g_cfg.getstate_fix = atoi(v);
    } else if (strcmp(k, "rt_vp_clip") == 0) {
        g_cfg.rt_vp_clip = atoi(v);
    } else if (strcmp(k, "ps_texmode") == 0) {
        g_cfg.ps_texmode = atoi(v);
    } else if (strcmp(k, "tex_hash_fast") == 0) { /* PERF(PERF-TICK,W168) */
        g_cfg.tex_hash_fast = atoi(v);
    } else if (strcmp(k, "tex_inline_data") == 0) {
        g_cfg.tex_inline_data = atoi(v);
    } else if (strcmp(k, "rt_scale") == 0) {
        g_cfg.rt_scale = (_stricmp(v, "auto") == 0) ? 0 : atoi(v);
        if (g_cfg.rt_scale < 0) { g_cfg.rt_scale = 0; }
        if (g_cfg.rt_scale > 4) { g_cfg.rt_scale = 4; }
    } else if (strcmp(k, "rt_scale_dyn") == 0) { g_cfg.rt_scale_dyn = atoi(v); /* W146 */
    } else if (strcmp(k, "rt_scale_dyn_min") == 0) { g_cfg.rt_scale_dyn_min = atoi(v);
    } else if (strcmp(k, "rt_scale_dyn_hi") == 0) { g_cfg.rt_scale_dyn_hi = atoi(v);
    } else if (strcmp(k, "rt_scale_dyn_lo") == 0) { g_cfg.rt_scale_dyn_lo = atoi(v);
    } else if (strcmp(k, "rt_scale_dyn_keep") == 0) { g_cfg.rt_scale_dyn_keep = atoi(v); /* W165 */
    } else if (strcmp(k, "rt_scale_min") == 0) {
        g_cfg.rt_scale_min = atoi(v);
    } else if (strcmp(k, "tex_lock_guard") == 0) {
        g_cfg.tex_lock_guard = atoi(v);
    } else if (strcmp(k, "wv_diag") == 0) {
        g_cfg.wv_diag = atoi(v);
    } else if (strcmp(k, "interp_fps") == 0) {
        g_cfg.interp_fps = atoi(v);
        g_cfg.interp_auto = 0;
        if (g_cfg.interp_fps == SB_FPS_AUTO) { /* W223: Monitor (auto), Hauptmonitor; Fenster-Monitor folgt live */
            int hz = sb_fps_monitor_hz(NULL);
            g_cfg.interp_auto = 1;
            g_cfg.interp_fps = sb_fps_auto_from_hz(hz);
            HLOG_I("cfg: interp_fps=auto -> %d (Hauptmonitor %d Hz)", g_cfg.interp_fps, hz);
        }
    } else if (strcmp(k, SB_GP_REV_KEY) == 0) { /* W296 PRESET-ORIG */
        g_cfg.gfx_preset_rev = atoi(v);
    } else if (strcmp(k, "interp_diag") == 0) {
        g_cfg.interp_diag = atoi(v);
    } else if (strcmp(k, "shading") == 0) {
        g_cfg.shading = atoi(v);
    } else if (strcmp(k, "shade_mask") == 0) {
        g_cfg.shade_mask = atoi(v);
    } else if (strcmp(k, "im_uv_ot0") == 0) {
        g_cfg.im_uv_ot0 = atoi(v);
    } else if (strcmp(k, "tex_mips") == 0) {
        g_cfg.tex_mips = atoi(v);
    } else if (strcmp(k, "tex_addr") == 0) {
        g_cfg.tex_addr = atoi(v);
    } else if (strcmp(k, "shade_cfix") == 0) {
        g_cfg.shade_cfix = atoi(v);
    } else if (strcmp(k, "shade_psconst") == 0) {
        g_cfg.shade_psconst = atoi(v);
    } else if (strcmp(k, "shade_shadow") == 0) {
        g_cfg.shade_shadow = atoi(v);
    } else if (strcmp(k, "shadow_diag") == 0) { /* DIAG(SHADOWBUF,W127) */
        g_cfg.shadow_diag = atoi(v);
    } else if (strcmp(k, "shadow_ab") == 0) {
        g_cfg.shadow_ab = atoi(v);
    } else if (strcmp(k, "shade_ab") == 0) {
        g_cfg.shade_ab = atoi(v);
    } else if (strcmp(k, "shade_dbg") == 0) {
        g_cfg.shade_dbg = atoi(v);
    } else if (strcmp(k, "shade_pbconst") == 0) {
        g_cfg.shade_pbconst = atoi(v);
    } else if (strcmp(k, "shade_cache") == 0) {
        g_cfg.shade_cache = atoi(v);
    } else if (strcmp(k, "shade_gpuvb") == 0) {
        g_cfg.shade_gpuvb = atoi(v);
    } else if (strcmp(k, "shade_scope") == 0) {
        g_cfg.shade_scope = atoi(v);
    } else if (strcmp(k, "dlg_text_upload") == 0) {
        g_cfg.dlg_text_upload = atoi(v);
    } else if (strcmp(k, "dlg_diag") == 0) {
        g_cfg.dlg_diag = atoi(v);
    } else if (strcmp(k, "dlg_text_raster") == 0) {
        g_cfg.dlg_text_raster = atoi(v);
    } else if (strcmp(k, "dlg_text_clear") == 0) {
        g_cfg.dlg_text_clear = atoi(v);
    } else if (strcmp(k, "dlg_text_rtsel") == 0) { /* W316 DLG-TEXTOUT */
        g_cfg.dlg_text_rtsel = atoi(v);
    } else if (strcmp(k, "dlg_scene_diag") == 0) { /* DIAG(DLG-TEXTOUT,W316) */
        g_cfg.dlg_scene_diag = (int)strtol(v, NULL, 0);
    } else if (strcmp(k, "rq_perf") == 0) {
        g_cfg.rq_perf = atoi(v);
    } else if (strcmp(k, "rq_diag") == 0) {
        g_cfg.rq_diag = atoi(v);
    } else if (strcmp(k, "rq_every") == 0) {
        g_cfg.rq_every = atoi(v);
    } else if (strcmp(k, "flash_diag") == 0) {
        g_cfg.flash_diag = atoi(v);
    } else if (strcmp(k, "eye_clip_all") == 0) {
        g_cfg.eye_clip_all = atoi(v);
    } else if (strcmp(k, "eyeclip_diag") == 0) {
        g_cfg.eyeclip_diag = atoi(v);
    } else if (strcmp(k, "flash_pixel") == 0) {
        g_cfg.flash_pixel = atoi(v);
    } else if (strcmp(k, "interp_bsets") == 0) {
        g_cfg.interp_bsets = atoi(v);
    } else if (strcmp(k, "interp_bsets_nod") == 0) {
        g_cfg.interp_bsets_nod = atoi(v);
    } else if (strcmp(k, "interp_gpu_tight") == 0) {
        g_cfg.interp_gpu_tight = atoi(v);
    } else if (strcmp(k, "render_thread") == 0) {
        g_cfg.render_thread = atoi(v);
    } else if (strcmp(k, "render_thread_emul") == 0) { /* FIX(AMD-ARTIFACTS,W302) */
        g_cfg.render_thread_emul = atoi(v);
    } else if (strcmp(k, "render_thread_core") == 0) {
        g_cfg.render_thread_core = atoi(v);
    } else if (strcmp(k, "present_decouple") == 0) {
        g_cfg.present_decouple = atoi(v);
    } else if (strcmp(k, "present_core") == 0) {
        g_cfg.present_core = atoi(v);
    } else if (strcmp(k, "pd_diag") == 0) {
        g_cfg.pd_diag = atoi(v);
    } else if (strcmp(k, "pd_diag_ms") == 0) {
        g_cfg.pd_diag_ms = atoi(v);
    } else if (strcmp(k, "rtt_dump") == 0) {
        g_cfg.rtt_dump = atoi(v);
    } else if (strcmp(k, "warm_shaders") == 0) {
        g_cfg.warm_shaders = atoi(v);
    } else if (strcmp(k, "warm_vb") == 0) {
        g_cfg.warm_vb = atoi(v);
    } else if (strcmp(k, "warm_gpu") == 0) {
        g_cfg.warm_gpu = atoi(v);
    } else if (strcmp(k, "warm_gpu_mem") == 0) {
        g_cfg.warm_gpu_mem = atoi(v);
    } else if (strcmp(k, "warm_gpu_pct") == 0) {
        g_cfg.warm_gpu_pct = atoi(v);
    } else if (strcmp(k, "pd_gpu_wait") == 0) {
        g_cfg.pd_gpu_wait = atoi(v);
    } else if (strcmp(k, "warm_gpu_soft") == 0) {
        g_cfg.warm_gpu_soft = atoi(v);
    } else if (strcmp(k, "warm_gpu_delay") == 0) {
        g_cfg.warm_gpu_delay = atoi(v);
    } else if (strcmp(k, "gpu_burn") == 0) { /* DIAG(PERF-SPIKE,W318) */
        g_cfg.gpu_burn = atoi(v);
    } else if (strcmp(k, "interp_gpu_tight_imm") == 0) { /* PERF(PERF-SPIKE,W318) */
        g_cfg.interp_gpu_tight_imm = atoi(v);
    } else if (strcmp(k, "interp_bsets_imm") == 0) { /* PERF(PERF-SPIKE,W318) */
        g_cfg.interp_bsets_imm = atoi(v);
    } else if (strcmp(k, "shade_par_compile") == 0) { /* PERF(PERF-SPIKE,W318) */
        g_cfg.shade_par_compile = atoi(v);
    } else if (strcmp(k, "warm_vbpre") == 0) {
        g_cfg.warm_vbpre = atoi(v);
    } else if (strcmp(k, "warm_diag") == 0) {
        g_cfg.warm_diag = atoi(v);
    } else if (strcmp(k, "warm_diag_ms") == 0) {
        g_cfg.warm_diag_ms = atoi(v);
    } else if (strcmp(k, "interp_cockpit_cache") == 0) { /* W146 */
        g_cfg.interp_cockpit_cache = atoi(v);
    } else if (strcmp(k, "interp_cockpit_cache_min") == 0) {
        g_cfg.interp_cockpit_cache_min = atoi(v);
    } else if (strcmp(k, "interp_vb_kv") == 0) {
        g_cfg.interp_vb_kv = atoi(v);
    } else if (strcmp(k, "interp_gpu_q") == 0) {
        g_cfg.interp_gpu_q = atoi(v);
    } else if (strcmp(k, "interp_verify") == 0) {
        g_cfg.interp_verify = atoi(v);
    } else if (strcmp(k, "interp_shots") == 0) {
        g_cfg.interp_shots = atoi(v);
    } else if (strcmp(k, "interp_shot_ticks") == 0) {
        g_cfg.interp_shot_ticks = atoi(v);
    } else if (strcmp(k, "interp_shot_every") == 0) {
        g_cfg.interp_shot_every = atoi(v);
    } else if (strcmp(k, "interp_shot_max") == 0) {
        g_cfg.interp_shot_max = atoi(v);
    } else if (strcmp(k, "interp_inst") == 0) {
        g_cfg.interp_inst = atoi(v);
    } else if (strcmp(k, "interp_guard") == 0) {
        g_cfg.interp_guard = atoi(v);
    } else if (strcmp(k, "interp_guard_ka") == 0) {
        g_cfg.interp_guard_ka = atoi(v);
    } else if (strcmp(k, "interp_guard_ke") == 0) {
        g_cfg.interp_guard_ke = atoi(v);
    } else if (strcmp(k, "interp_pass_exact") == 0) { /* W273 */
        g_cfg.interp_pass_exact = atoi(v);
    } else if (strcmp(k, "interp_rhash") == 0) { /* W273 DIAG */
        g_cfg.interp_rhash = atoi(v);
    } else if (strcmp(k, "interp_guard_diag") == 0) {
        g_cfg.interp_guard_diag = atoi(v);
    } else if (strcmp(k, "interp_zcons") == 0) {
        g_cfg.interp_zcons = atoi(v);
    } else if (strcmp(k, "interp_mode") == 0) { /* W295 WORLD-REPROJ */
        g_cfg.interp_mode = _stricmp(v, "reproj") == 0 ? 1 : (_stricmp(v, "redraw") == 0 ? 0 : atoi(v));
    } else if (strcmp(k, "reproj_maxobj") == 0) { /* W295 */
        g_cfg.reproj_maxobj = (float)atof(v);
    } else if (strcmp(k, "reproj_tear") == 0) { /* W295 */
        g_cfg.reproj_tear = (float)atof(v);
    } else if (strcmp(k, "reproj_opt") == 0) { /* W295 DIAG */
        g_cfg.reproj_opt = atoi(v);
    } else if (strcmp(k, "reproj_dframe") == 0) { /* W295 DIAG */
        g_cfg.reproj_dframe = atoi(v);
    } else if (strcmp(k, "reproj_diag") == 0) { /* W295 DIAG */
        g_cfg.reproj_diag = atoi(v);
    } else if (strcmp(k, "interp_rawzc") == 0) { /* W284 */
        g_cfg.interp_rawzc = atoi(v);
    } else if (strcmp(k, "interp_streak") == 0) { /* W294 */
        g_cfg.interp_streak = atoi(v);
    } else if (strcmp(k, "interp_pair") == 0) { /* W317 */
        g_cfg.interp_pair = atoi(v);
    } else if (strcmp(k, "interp_selfcopy") == 0) { /* W347 GHOST */
        g_cfg.interp_selfcopy = atoi(v);
    } else if (strcmp(k, "interp_bbcam") == 0) { /* W347 GHOST */
        g_cfg.interp_bbcam = atoi(v);
    } else if (strcmp(k, "interp_pair_diag") == 0) {
        g_cfg.interp_pair_diag = atoi(v);
    } else if (strcmp(k, "interp_pair_thr") == 0) {
        g_cfg.interp_pair_thr = (float)atof(v);
    } else if (strcmp(k, "interp_pair_mov") == 0) {
        g_cfg.interp_pair_mov = (float)atof(v);
    } else if (strcmp(k, "interp_pass") == 0) {
        g_cfg.interp_pass = atoi(v);
    } else if (strcmp(k, "pf_ring") == 0) {
        g_cfg.pf_ring = atoi(v);
    } else if (strcmp(k, "pf_mode") == 0) {
        g_cfg.pf_mode = atoi(v);
    } else if (strcmp(k, "pf_from") == 0) {
        g_cfg.pf_from = atoi(v);
    } else if (strcmp(k, "pf_every") == 0) {
        g_cfg.pf_every = atoi(v);
    } else if (strcmp(k, "pf_max") == 0) {
        g_cfg.pf_max = atoi(v);
    } else if (strcmp(k, "rt_from_mission") == 0) {
        g_cfg.rt_from_mission = atoi(v);
    } else if (strcmp(k, "rt_delay") == 0) {
        g_cfg.rt_delay = atoi(v);
    } else if (strcmp(k, "rt_fps_limit") == 0) {
        g_cfg.rt_fps_limit = atoi(v);
    } else if (strcmp(k, "rt_from_film") == 0) {
        g_cfg.rt_from_film = atoi(v);
    } else if (strcmp(k, "rt_mission_any") == 0) {
        g_cfg.rt_mission_any = atoi(v);
    } else if (strcmp(k, "rt_interp_fps") == 0) {
        g_cfg.rt_interp_fps = atoi(v);
    } else if (strcmp(k, "movie_skip_delay") == 0) {
        g_cfg.movie_skip_delay = atoi(v);
    } else if (strcmp(k, "interp_eyefix") == 0) {
        g_cfg.interp_eyefix = atoi(v);
    } else if (strcmp(k, "interp_hlerp") == 0) {
        g_cfg.interp_hlerp = atoi(v);
    } else if (strcmp(k, "interp_ddrel") == 0) {
        g_cfg.interp_ddrel = atoi(v);
    } else if (strcmp(k, "interp_ddfile") == 0) { /* W284 DIAG */
        strncpy_s(g_cfg.interp_ddfile, sizeof g_cfg.interp_ddfile, v, _TRUNCATE);
    } else if (strcmp(k, "interp_eyediag") == 0) {
        g_cfg.interp_eyediag = atoi(v);
    } else if (strcmp(k, "interp_maxjump") == 0) {
        g_cfg.interp_maxjump = (float)atof(v);
    } else if (strcmp(k, "im_fast") == 0) {
        g_cfg.im_fast = atoi(v);
    } else if (strcmp(k, "rtt_lookup_filter") == 0) {
        g_cfg.rtt_lookup_filter = atoi(v);
    } else if (strcmp(k, "draw_tick_diag") == 0) {
        g_cfg.draw_tick_diag = atoi(v);
    } else if (strcmp(k, "draw_state_cache") == 0) {
        g_cfg.draw_state_cache = atoi(v);
    } else if (strcmp(k, "im_strip_ib") == 0) {
        g_cfg.im_strip_ib = atoi(v);
    } else if (strcmp(k, "im_cb_ring") == 0) {
        g_cfg.im_cb_ring = atoi(v);
    } else if (strcmp(k, "blend_obj_cache") == 0) {
        g_cfg.blend_obj_cache = atoi(v);
    } else if (strcmp(k, "im_end_reset") == 0) {
        g_cfg.im_end_reset = atoi(v);
    } else if (strcmp(k, "fx_blend_eq") == 0) {
        g_cfg.fx_blend_eq = atoi(v);
    } else if (strcmp(k, "clear_xbflags") == 0) {
        g_cfg.clear_xbflags = atoi(v);
    } else if (strcmp(k, "fx_shot_gap") == 0) {
        g_cfg.fx_shot_gap = atoi(v);
    } else if (strcmp(k, "fx_census") == 0) {
        g_cfg.fx_census = atoi(v);
    } else if (strcmp(k, "fx_zfunc") == 0) {
        g_cfg.fx_zfunc = atoi(v);
    } else if (strcmp(k, "tex_lockwatch") == 0) {
        g_cfg.tex_lockwatch = atoi(v);
    } else if (strcmp(k, "fx_alphakill") == 0) {
        g_cfg.fx_alphakill = atoi(v);
    } else if (strcmp(k, "fx_alphatest") == 0) {
        g_cfg.fx_alphatest = atoi(v);
    } else if (strcmp(k, "fx_ps_c0") == 0) {
        g_cfg.fx_ps_c0 = atoi(v);
    } else if (strcmp(k, "psconst_ab") == 0) { /* DIAG(ISSUE-LIGHT) */
        g_cfg.psconst_ab = atoi(v);
    } else if (strcmp(k, "psconst_store") == 0) { /* FIX(ISSUE-LIGHT) */
        g_cfg.psconst_store = atoi(v);
    } else if (strcmp(k, "ps_mul_c0") == 0) {
        g_cfg.ps_mul_c0 = atoi(v);
    } else if (strcmp(k, "fx_shots") == 0) {
        g_cfg.fx_shots = atoi(v);
    } else if (strcmp(k, "fx_im_uv") == 0) {
        g_cfg.fx_im_uv = atoi(v);
    } else if (strcmp(k, "fx_soft") == 0) { /* W133 REM-FX */
        g_cfg.fx_soft = atoi(v);
    } else {
        set_key_b(k, v);
    }
}

/* Merge W272: zweite Haelfte der Schluesselkette (MSVC C1026, Parser-Stapel
 * bei zu langer else-if-Kette) */
static void set_key_b(const char *k, const char *v)
{
    if (strcmp(k, "loc_lobby_vis") == 0) { /* W373: public | code (Standard code) */
        strncpy_s(g_cfg.loc_lobby_vis, sizeof g_cfg.loc_lobby_vis, v, _TRUNCATE);
    } else if (strcmp(k, "loc_texdump_xp") == 0) { /* DIAG(W368 LOC-COCKPIT) */
        g_cfg.loc_texdump_xp = (unsigned)strtoul(v, NULL, 0);
    } else if (strcmp(k, "loc_dbg_skip") == 0) { /* DIAG(W368 LOC-COCKPIT) */
        g_cfg.loc_dbg_skip = atoi(v);
    } else if (strcmp(k, "loc_dbg_xp") == 0) { /* DIAG(W368 LOC-COCKPIT) */
        g_cfg.loc_dbg_xp = (unsigned)strtoul(v, NULL, 0);
    } else if (strcmp(k, "loc_texdump_from") == 0) { /* DIAG(W368 LOC-COCKPIT) */
        g_cfg.loc_texdump_from = atoi(v);
    } else if (strcmp(k, "loc_wma") == 0) { /* W367 LOC-WMA */
        g_cfg.loc_wma = atoi(v);
    } else if (strcmp(k, "loc_wma_demo") == 0) { /* W367 LOC-WMA (Test/Experimental) */
        g_cfg.loc_wma_demo = atoi(v);
    } else if (strcmp(k, "loc_wma_fail_test") == 0) { /* W367 DIAG */
        g_cfg.loc_wma_fail_test = atoi(v);
    } else if (strcmp(k, "loc_lookstat") == 0) { /* DIAG(W358 LOC-LOOK) */
        g_cfg.loc_lookstat = atoi(v);
    } else if (strcmp(k, "loc_texfilt") == 0) { /* W358 LOC-LOOK */
        g_cfg.loc_texfilt = atoi(v);
    } else if (strcmp(k, "loc_xact_rpc") == 0) { /* W363 LOC-ORIGINAL */
        g_cfg.loc_xact_rpc = atoi(v);
    } else if (strcmp(k, "loc_lintexel") == 0) { /* W368 LOC-COCKPIT */
        g_cfg.loc_lintexel = atoi(v);
    } else if (strcmp(k, "loc_swznorm") == 0) { /* W363 LOC-ORIGINAL */
        g_cfg.loc_swznorm = atoi(v);
    } else if (strcmp(k, "loc_texfilt_gate") == 0) { /* DIAG(LOC-ORIGINAL,W363) */
        g_cfg.loc_texfilt_gate = atoi(v);
    } else if (strcmp(k, "loc_vsod0") == 0) { /* W358 LOC-LOOK */
        g_cfg.loc_vsod0 = atoi(v);
    } else if (strcmp(k, "audio_api_diag") == 0) { /* W348 AUDIO-DSP */
        g_cfg.audio_api_diag = atoi(v);
    } else if (strcmp(k, "audio_eg") == 0) {
        g_cfg.audio_eg = atoi(v);
    } else if (strcmp(k, "audio_reverb") == 0) {
        g_cfg.audio_reverb = atoi(v);
    } else if (strcmp(k, "audio_doppler") == 0) {
        g_cfg.audio_doppler = atoi(v);
    } else if (strcmp(k, "audio_headroom_xdk") == 0) {
        g_cfg.audio_headroom_xdk = atoi(v);
    } else if (strcmp(k, "audio_reverb_test") == 0) { /* TEST */
        g_cfg.audio_reverb_test = atoi(v);
    } else if (strcmp(k, "audio_limiter") == 0) {
        g_cfg.audio_limiter = atoi(v);
    } else if (strcmp(k, "audio_occlusion") == 0) { /* W356 AUDIO-2 */
        g_cfg.audio_occlusion = atoi(v);
    } else if (strcmp(k, "audio_hrtf") == 0) {
        g_cfg.audio_hrtf = atoi(v);
    } else if (strcmp(k, "audio_surround") == 0) {
        g_cfg.audio_surround = atoi(v);
    } else if (strcmp(k, "audio_downmix") == 0) {
        g_cfg.audio_downmix = atoi(v);
    } else if (strcmp(k, "audio_xact_sends") == 0) {
        g_cfg.audio_xact_sends = atoi(v);
    } else if (strcmp(k, "fx_embers") == 0) {

        g_cfg.fx_embers = atoi(v);
    } else if (strcmp(k, "fx_light") == 0) {
        g_cfg.fx_light = atoi(v);
    } else if (strcmp(k, "fx_light_cockpit") == 0) {
        g_cfg.fx_light_cockpit = atoi(v);
    } else if (strcmp(k, "fx_interp") == 0) {
        g_cfg.fx_interp = atoi(v);
    } else if (strcmp(k, "fxr_ab") == 0) {
        g_cfg.fxr_ab = atoi(v);
    } else if (strcmp(k, "fxr_diag") == 0) {
        g_cfg.fxr_diag = atoi(v);
    } else if (strcmp(k, "monitor_fx") == 0) {
        g_cfg.monitor_fx = atoi(v);
    } else if (strcmp(k, "monitor_quality") == 0) { /* W539 MONITOR-Q: 0..3 oder Name */
        g_cfg.monitor_quality = _stricmp(v, "original") == 0 ? 0 : _stricmp(v, "hires") == 0 ? 1 :
                                _stricmp(v, "sharp") == 0 ? 2 : _stricmp(v, "crt") == 0 ? 3 : atoi(v);
        if (g_cfg.monitor_quality < 0 || g_cfg.monitor_quality > 3) { g_cfg.monitor_quality = 0; }
    } else if (strcmp(k, "monitor_grain") == 0) {
        g_cfg.monitor_grain = atoi(v);
    } else if (strcmp(k, "monitor_glitch") == 0) {
        g_cfg.monitor_glitch = atoi(v);
    } else if (strcmp(k, "shade_mfx") == 0) { /* FIX(SHADE-FX,W121) */
        g_cfg.shade_mfx = atoi(v);
    } else if (strcmp(k, "world_fog") == 0) { /* SHADE-FX (W121) */
        g_cfg.world_fog = atoi(v);
    } else if (strcmp(k, "world_contrast") == 0) {
        g_cfg.world_contrast = atoi(v);
    } else if (strcmp(k, "world_gamma") == 0) {
        g_cfg.world_gamma = atoi(v);
    } else if (strcmp(k, "world_sharpen") == 0) {
        g_cfg.world_sharpen = atoi(v);
    } else if (strcmp(k, "bloom_strength") == 0) {
        g_cfg.bloom_strength = atoi(v);
    } else if (strcmp(k, "cockpit_glow") == 0) {
        g_cfg.cockpit_glow = atoi(v);
    } else if (strcmp(k, "cockpit_spill") == 0) {
        g_cfg.cockpit_spill = atoi(v);
    } else if (strcmp(k, "cockpit_light") == 0) {
        g_cfg.cockpit_light = atoi(v);
    } else if (strcmp(k, "shade_live_reset") == 0) { /* FIX(SHADE-FX,W121) */
        g_cfg.shade_live_reset = atoi(v);
    } else if (strcmp(k, "vis_query_live") == 0) { /* FIX(SHADE-FX,W121) */
        g_cfg.vis_query_live = atoi(v);
    } else if (strcmp(k, "world_focus") == 0) { /* SHADE-FX (W121/2) */
        g_cfg.world_focus = atoi(v);
    } else if (strcmp(k, "world_exposure") == 0) { /* SHADE-FX (W121/2) */
        g_cfg.world_exposure = atoi(v);
    } else if (strcmp(k, "tonemap") == 0) {
        g_cfg.tonemap = (_stricmp(v, "reinhard") == 0) ? 1 : (_stricmp(v, "aces") == 0) ? 2 : atoi(v);
    } else if (strcmp(k, "bloom_threshold") == 0) {
        g_cfg.bloom_threshold = atoi(v);
    } else if (strcmp(k, "light_world") == 0) {
        g_cfg.light_world = atoi(v);
    } else if (strcmp(k, "light_cockpit") == 0) {
        g_cfg.light_cockpit = atoi(v);
    } else if (strcmp(k, "aa_mode") == 0) { /* SHADER-OPT2 (W131) */
        g_cfg.aa_mode = (_stricmp(v, "fxaa") == 0) ? 1 : atoi(v);
    } else if (strcmp(k, "ssao") == 0) {
        g_cfg.ssao = atoi(v);
    } else if (strcmp(k, "color_sat") == 0) {
        g_cfg.color_sat = atoi(v);
    } else if (strcmp(k, "color_temp") == 0) {
        g_cfg.color_temp = atoi(v);
    } else if (strcmp(k, "color_lift") == 0) {
        g_cfg.color_lift = atoi(v);
    } else if (strcmp(k, "color_gamma") == 0) {
        g_cfg.color_gamma = atoi(v);
    } else if (strcmp(k, "color_gain") == 0) {
        g_cfg.color_gain = atoi(v);
    } else if (strcmp(k, "shadow_soft") == 0) {
        g_cfg.shadow_soft = atoi(v);
    } else if (strcmp(k, "hud_label_avoid") == 0) { /* HUD-LABEL-OPT (W153) */
        g_cfg.hud_label_avoid = atoi(v);
    } else if (strcmp(k, "vis_query_fresh") == 0) { /* FIX(SB-SUN-WHITEOUT,W511) */
        g_cfg.vis_query_fresh = atoi(v);
    } else if (strcmp(k, "vis_query_async") == 0) {
        g_cfg.vis_query_async = atoi(v);
    } else if (strcmp(k, "bb_depth_srv") == 0) {
        g_cfg.bb_depth_srv = atoi(v);
    } else if (strcmp(k, "ssao_view") == 0) { /* DIAG(SHADER-OPT2,W131) */
        g_cfg.ssao_view = atoi(v);
    } else if (strcmp(k, "shfx_ab") == 0) { /* DIAG(SHADE-FX,W121) */
        g_cfg.shfx_ab = atoi(v);
    } else if (strcmp(k, "shot_mission") == 0) {
        g_cfg.shot_mission = atoi(v);
    } else if (strcmp(k, "shfx_diag") == 0) {
        g_cfg.shfx_diag = atoi(v);
    } else if (strcmp(k, "shade_texskip") == 0) { /* FIX(SHADE-BLOOM,W112) */
        g_cfg.shade_texskip = atoi(v);
    } else if (strcmp(k, "vis_query") == 0) { /* FIX(SHADE-M2,W117) */
        g_cfg.vis_query = atoi(v);
    } else if (strcmp(k, "vis_query_all") == 0) { /* W117 */
        g_cfg.vis_query_all = atoi(v);
    } else if (strcmp(k, "vis_zfar") == 0) { /* FIX(SB-SUN-WHITEOUT,W477) */
        g_cfg.vis_zfar = atoi(v);
    } else if (strcmp(k, "vis_ztest") == 0) { /* W304 FLARE-OCCL */
        g_cfg.vis_ztest = atoi(v);
    } else if (strcmp(k, "p2_ztest") == 0) { /* W313 P2-ZTEST */
        g_cfg.p2_ztest = atoi(v);
    } else if (strcmp(k, "p2z_diag") == 0) { /* DIAG(P2-ZTEST,W313) */
        g_cfg.p2z_diag = atoi(v);
    } else if (strcmp(k, "line_scale") == 0) { /* FIX(ISSUE-EMP,W352) */
        g_cfg.line_scale = atoi(v);
    } else if (strcmp(k, "loc_line_bb") == 0) { /* FIX(W381,#59) */
        g_cfg.loc_line_bb = atoi(v);
    } else if (strcmp(k, "specmat_diag") == 0) { /* DIAG(ISSUE36) */
        g_cfg.specmat_diag = atoi(v);
    } else if (strcmp(k, "proj_diag") == 0) { /* DIAG(ISSUE49) */
        g_cfg.proj_diag = atoi(v);
    } else if (strcmp(k, "line_diag") == 0) { /* DIAG(ISSUE-EMP,W352) */
        g_cfg.line_diag = atoi(v);
    } else if (strcmp(k, "vis_diag") == 0) { /* DIAG(SHADE-M2,W117) */
        g_cfg.vis_diag = atoi(v);
    } else if (strcmp(k, "bloom_diag") == 0) { /* DIAG(SHADE-BLOOM,W112) */
        g_cfg.bloom_diag = atoi(v);
    } else if (strcmp(k, "bloom_frame") == 0) {
        g_cfg.bloom_frame = atoi(v);
    } else if (strcmp(k, "bloom_max") == 0) {
        g_cfg.bloom_max = atoi(v);
    } else if (strcmp(k, "bloom_every") == 0) {
        g_cfg.bloom_every = atoi(v);
    } else if (strcmp(k, "mfx_diag") == 0) {
        g_cfg.mfx_diag = atoi(v);
    } else if (strcmp(k, "mfx_ab") == 0) {
        g_cfg.mfx_ab = atoi(v);
    } else if (strcmp(k, "mfx_shots") == 0) {
        g_cfg.mfx_shots = atoi(v);
    } else if (strcmp(k, "fx_diag") == 0) {
        g_cfg.fx_diag = atoi(v);
    } else if (strcmp(k, "drawdrop_diag") == 0) {
        g_cfg.drawdrop_diag = atoi(v);
    } else if (strcmp(k, "label_diag") == 0) { /* DIAG(HUD-LABEL,W153) */
        g_cfg.label_diag = atoi(v);
    } else if (strcmp(k, "mon_dummy_nodepth") == 0) {
        g_cfg.mon_dummy_nodepth = atoi(v);
    } else if (strcmp(k, "mon_color_default") == 0) {
        g_cfg.mon_color_default = atoi(v);
    } else if (strcmp(k, "vsh_dump") == 0) {
        g_cfg.vsh_dump = atoi(v);
    } else if (strcmp(k, "vsh_emul") == 0) {
        g_cfg.vsh_emul = atoi(v);
    } else if (strcmp(k, "xbox_transform") == 0) {
        g_cfg.xbox_transform = atoi(v);
    } else if (strcmp(k, "vsconst_mirror") == 0) {
        g_cfg.vsconst_mirror = atoi(v);
    } else if (strcmp(k, "m3d_vs_mvp") == 0) {
        g_cfg.m3d_vs_mvp = atoi(v);
    } else if (strcmp(k, "stall_loadpause") == 0) {
        g_cfg.stall_loadpause = atoi(v);
    } else if (strcmp(k, "rs_colormask") == 0) {
        g_cfg.rs_colormask = atoi(v);
    } else if (strcmp(k, "rs_stencil") == 0) {
        g_cfg.rs_stencil = atoi(v);
    } else if (strcmp(k, "screenshot_frame") == 0) {
        g_cfg.screenshot_frame = atoi(v);
    } else if (strcmp(k, "screenshot_every") == 0) {
        g_cfg.screenshot_every = atoi(v);
    } else if (strcmp(k, "demo_shot_from") == 0) { /* DIAG(W511) */
        g_cfg.demo_shot_from = atoi(v);
    } else if (strcmp(k, "demo_shot_to") == 0) {
        g_cfg.demo_shot_to = atoi(v);
    } else if (strcmp(k, "demo_shot_step") == 0) {
        g_cfg.demo_shot_step = atoi(v);
    } else if (strcmp(k, "screenshot_max") == 0) {
        g_cfg.screenshot_max = atoi(v);
    } else if (strcmp(k, "replay_autoplay") == 0) { /* W254 REPLAY-LAUNCHER */
        strncpy_s(g_cfg.replay_autoplay, sizeof g_cfg.replay_autoplay, v, _TRUNCATE);
    } else if (strcmp(k, "replay_camera") == 0) {
        g_cfg.replay_camera = atoi(v);
    } else if (strcmp(k, "replay_mouse_exit") == 0) { /* W299 REPLAY */
        g_cfg.replay_mouse_exit = atoi(v);
    } else if (strcmp(k, "focus_click_eat") == 0) { /* W299 REPLAY */
        g_cfg.focus_click_eat = atoi(v);
    } else if (strcmp(k, "replay_autoplay_shots") == 0) {
        g_cfg.replay_autoplay_shots = atoi(v);
    } else if (strcmp(k, "mission_autostart") == 0) { /* W272 ALPHA-TEST */
        g_cfg.mission_autostart = v[0] ? atoi(v) : -1;
    } else if (strcmp(k, "mission_vt") == 0) {
        g_cfg.mission_vt = v[0] ? atoi(v) : -1;
    } else if (strcmp(k, "mission_difficulty") == 0) {
        g_cfg.mission_difficulty = v[0] ? atoi(v) : -1;
    } else if (strcmp(k, "mission_skip_intro") == 0) {
        g_cfg.mission_skip_intro = atoi(v);
    } else if (strcmp(k, "mission_nav_name") == 0) {
        strncpy_s(g_cfg.mission_nav_name, sizeof g_cfg.mission_nav_name, v, _TRUNCATE);
    } else if (strcmp(k, "mission_autostart_shots") == 0) {
        g_cfg.mission_autostart_shots = atoi(v);
    } else if (strcmp(k, "campaign_chain") == 0) { /* W303 CAMPAIGN-CHAIN (Testwerkzeug) */
        g_cfg.campaign_chain = atoi(v);
    } else if (strcmp(k, "campaign_chain_branch") == 0) {
        g_cfg.campaign_chain_branch = atoi(v);
    } else if (strcmp(k, "campaign_chain_hold") == 0) {
        g_cfg.campaign_chain_hold = atoi(v);
    } else if (strcmp(k, "campaign_chain_load") == 0) {
        g_cfg.campaign_chain_load = atoi(v);
    } else if (strcmp(k, "campaign_chain_chapter") == 0) {
        g_cfg.campaign_chain_chapter = atoi(v);
    } else if (strcmp(k, "campaign_chain_shots") == 0) {
        g_cfg.campaign_chain_shots = atoi(v);
    } else if (strcmp(k, "campaign_chain_exit") == 0) {
        g_cfg.campaign_chain_exit = atoi(v);
    } else if (strcmp(k, "video_export") == 0) { /* W255 VIDEO-EXPORT */
        strncpy_s(g_cfg.video_export, sizeof g_cfg.video_export, v, _TRUNCATE);
    } else if (strcmp(k, "video_width") == 0) {
        g_cfg.video_width = (unsigned)atoi(v);
    } else if (strcmp(k, "video_height") == 0) {
        g_cfg.video_height = (unsigned)atoi(v);
    } else if (strcmp(k, "video_fps") == 0) {
        g_cfg.video_fps = atoi(v);
    } else if (strcmp(k, "video_kbps") == 0) {
        g_cfg.video_kbps = atoi(v);
    } else if (strcmp(k, "video_audio") == 0) {
        g_cfg.video_audio = atoi(v);
    } else if (strcmp(k, "video_hw") == 0) {
        g_cfg.video_hw = atoi(v);
    } else if (strcmp(k, "video_interp") == 0) {
        g_cfg.video_interp = atoi(v);
    } else if (strcmp(k, "replay_steps") == 0) {
        strncpy_s(g_cfg.replay_steps, sizeof g_cfg.replay_steps, v,
                  sizeof g_cfg.replay_steps - 1);
    } else if (strcmp(k, "turbo_until_frame") == 0) {
        g_cfg.turbo_until_frame = atoi(v);
    } else if (strcmp(k, "turbo_until_mode") == 0) {
        g_cfg.turbo_until_mode = atoi(v);
    } else if (strcmp(k, "audio") == 0) {
        g_cfg.audio = atoi(v);
    } else if (strcmp(k, "audio_capture") == 0) {
        g_cfg.audio_capture = atoi(v);
    } else if (strcmp(k, "hrtf_ptr") == 0) {
        g_cfg.hrtf_ptr = atoi(v);
    } else if (strcmp(k, "outwrite") == 0) {
        g_cfg.outwrite = atoi(v);
    } else if (strcmp(k, "outwrite_frame") == 0) {
        g_cfg.outwrite_frame = atoi(v);
    } else if (strcmp(k, "mouse_aim") == 0) {
        g_cfg.mouse_aim = atoi(v);
    } else if (strcmp(k, "mouse_sight") == 0) {
        g_cfg.mouse_sight = atoi(v);
    } else if (strcmp(k, "mouse_sens") == 0) {
        g_cfg.mouse_sens = atoi(v);
    } else if (strcmp(k, "mouse_invert_x") == 0) {
        g_cfg.mouse_invert_x = atoi(v);
    } else if (strcmp(k, "mouse_invert_y") == 0) {
        g_cfg.mouse_invert_y = atoi(v);
    } else if (strcmp(k, "mouse_buttons") == 0) {
        g_cfg.mouse_buttons = atoi(v);
    } else if (strcmp(k, "input_diag") == 0) {
        g_cfg.input_diag = atoi(v);
    } else if (strcmp(k, "mouse_capture_outside_mission") == 0) {
        g_cfg.mouse_capture_outside_mission = atoi(v) != 0;
    } else if (strcmp(k, "mouse_capture") == 0) {
        g_cfg.mouse_capture = atoi(v);
    } else if (strcmp(k, "input_rec_log") == 0) { /* nur Entwickler */
        g_cfg.input_rec_log = atoi(v);
    } else if (strcmp(k, "input_focus_only") == 0) {
        g_cfg.input_focus_only = atoi(v);
    } else if (strcmp(k, "input_source") == 0) {
        g_cfg.input_source = atoi(v);
    } else if (strcmp(k, "input_test_hook") == 0) {
        g_cfg.input_test_hook = atoi(v);
    } else if (strcmp(k, "key_toggles") == 0) {
        g_cfg.key_toggles = atoi(v);
    } else if (strcmp(k, "key_tap_queue") == 0) {
        g_cfg.key_tap_queue = atoi(v);
    } else if (strcmp(k, "mouse_mode") == 0) {
        /* W87: absolute|relative (auch 1/0) */
        g_cfg.mouse_mode = (_stricmp(v, "absolute") == 0 ||
                            _stricmp(v, "absolut") == 0 || atoi(v) == 1) ? 1 : 0;
    } else if (strcmp(k, "slide_assist") == 0) { /* W380 */
        g_cfg.slide_assist = atoi(v);
        if (g_cfg.slide_assist < 0) g_cfg.slide_assist = 0;
        if (g_cfg.slide_assist > 60) g_cfg.slide_assist = 60;
    } else if (strcmp(k, "toggle_assist") == 0) {
        g_cfg.toggle_assist = atoi(v);
    } else if (strcmp(k, "aim_diag") == 0) {
        g_cfg.aim_diag = atoi(v);
    } else if (strcmp(k, "startseq_shots") == 0) {
        g_cfg.startseq_shots = atoi(v);
    } else if (strcmp(k, "sbc_fixture") == 0) {
        strcpy_s(g_cfg.sbc_fixture, sizeof g_cfg.sbc_fixture, v);
    } else if (strcmp(k, "sbc_usb") == 0) {
        g_cfg.sbc_usb = atoi(v);
    } else if (strcmp(k, "sbc_axis_arb") == 0) {
        g_cfg.sbc_axis_arb = atoi(v);
    } else if (strcmp(k, "sbc_mouse_off") == 0) {
        g_cfg.sbc_mouse_off = atoi(v);
    } else if (strcmp(k, "sbc_mouse_buttons") == 0) {
        g_cfg.sbc_mouse_buttons = atoi(v);
    } else if (strcmp(k, "sbc_arb_dead") == 0) {
        g_cfg.sbc_arb_dead = atoi(v);
    } else if (strcmp(k, "sbc_mouse_wake") == 0) {
        g_cfg.sbc_mouse_wake = atoi(v);
    } else if (strcmp(k, "sbc_cal") == 0) {
        g_cfg.sbc_autocal = atoi(v);
    } else if (strcmp(k, "sbc_axis_dead") == 0) {
        g_cfg.sbc_axis_dead = atoi(v);
    } else if (strcmp(k, "sbc_pedal_dead") == 0) {
        g_cfg.sbc_pedal_dead = atoi(v);
    } else if (strncmp(k, "sbc_cal_", 8) == 0 || strncmp(k, "sbc_dead_", 9) == 0 ||
               strcmp(k, "sbc_gear_map") == 0) {
        /* W128: Kalibrierung Original-Controller (input_sbc_usb.h) */
        {
            int scr = sbc_usb_cal_set(&g_cfg.sbc_cal, k, v);
            if (scr == SBC_CAL_NOTE) {
                /* W141: Zielhebel absolut - Mitte/Totzone ignoriert. */
                if (strncmp(k, "sbc_dead_aim_", 13) == 0) {
                    HLOG_I("cfg: %s=%s ignoriert (Zielhebel absolut: keine Totzone)", k, v);
                } else {
                    HLOG_I("cfg: %s=%s: Mitte ignoriert (Zielhebel absolut: linear lo..hi)", k, v);
                }
            } else if (scr != 1) {
                HLOG_W("cfg: %s=%s ungueltig - ignoriert", k, v);
            }
        }
    } else if (strcmp(k, "input_profile") == 0) {
        strncpy_s(g_cfg.input_profile, sizeof g_cfg.input_profile, v,
                  sizeof g_cfg.input_profile - 1);
    } else if (strcmp(k, "audio_live") == 0) {
        g_cfg.audio_live = atoi(v);
    } else if (strcmp(k, "audio_pan") == 0) {
        g_cfg.audio_pan = atoi(v);
    } else if (strcmp(k, "audio_freq") == 0) {
        g_cfg.audio_freq = atoi(v);
    } else if (strcmp(k, "audio_buflen") == 0) {
        g_cfg.audio_buflen = atoi(v);
    } else if (strcmp(k, "sbc_momentary") == 0) {
        g_cfg.sbc_momentary = atoi(v);
    } else if (strcmp(k, "ign_toggle_fix") == 0) {
        g_cfg.ign_toggle_fix = atoi(v);
    } else if (strcmp(k, "audio_caps_clamp") == 0) {
        g_cfg.audio_caps_clamp = atoi(v);
    } else if (strcmp(k, "vblank_qpc") == 0) {
        g_cfg.vblank_qpc = atoi(v);
    } else if (strcmp(k, "vblank_hz") == 0) {
        g_cfg.vblank_hz = atoi(v);
    } else if (strcmp(k, "film_diag") == 0) { /* TEST(PAL50,W234) */
        g_cfg.film_diag = atoi(v);
    } else if (strcmp(k, "game_tick") == 0) { /* W234 PAL50: nur 25 oder 30 */
        g_cfg.game_tick = atoi(v) == 25 ? 25 : 30;
    } else if (strcmp(k, "movie_skip") == 0) {
        g_cfg.movie_skip = atoi(v);
    } else if (strcmp(k, "replay") == 0) {
        strncpy_s(g_cfg.replay, sizeof g_cfg.replay, v,
                  sizeof g_cfg.replay - 1);
    } else if (strcmp(k, "update_check") == 0) {
        /* W250 UPDATE-CHECK: Einstellung nur fuer den Launcher (user.cfg) */
    } else if (sb_crash_cfg_key(k, v)) {
        /* W279 DIAG-CRASH: crash_dump, hang_report, hang_secs, crash_test, hang_test (sb_crash.c) */
    } else if (strncmp(k, "joy_cal", 7) == 0) {
        /* W312 JOY-CALIB: Achsen-Kalibrierung je Geraet (Launcher, HOTAS-Dialog) */
        unsigned short jv, jp;
        int jax;
        ijoy_cal_t jc;
        if (ijoy_cal_parse(v, &jv, &jp, &jax, &jc) && ijoy_cal_set(jv, jp, jax, &jc) == 0)
            HLOG_I("cfg: %s: Kalibrierung %04X:%04X %s", k, jv, jp, ijoy_axis_name(jax));
        else
            HLOG_W("cfg: %s ungueltig - ignoriert", k);
    } else if (strncmp(k, "launcher_", 9) == 0) {
        /* W276 LOC-LAUNCH: Spielauswahl/LoC-Einstellungen nur fuer den Launcher */
    } else {
        HLOG_W("cfg: unbekannter Key '%s'", k);
    }
}

/* PARALLEL (31.10.): Overrides aus der Umgebung, damit mehrere Instanzen
 * mit derselben sb_native.cfg parallel laufen koennen (run_parallel.ps1):
 *   SB_CFG_SET  = "key=wert;key=wert" (beliebige cfg-Keys)
 *   SB_HDD_ROOT = eigener HDD-Ordner (Spielstand/ZCACHE pro Lauf)
 * SB_CORE (Xbox-Thread-Kern) wertet kernel_hle.c aus. */

/* Eine "key=wert;..."-Kette auf die cfg legen (W159: SB_CFG_SET und der
 * Start-Parameter --set teilen sich Parser + "\;"-Maskierung).
 * tag = Log-Herkunft ("SB_CFG_SET" bzw. "cmdline"). */
void hcfg_apply_set(const char *set, const char *tag)
{
    static char buf[8192];
    char *p, *ctx = NULL;
    if (!set || !*set) return;
    strncpy_s(buf, sizeof buf, set, sizeof buf - 1); /* Kette > 8K: kappen */
    /* A1: "\;" = maskiertes Semikolon fuer lange replay_steps-Ketten.
     * Einzelne Backslashes (Windows-Pfade) bleiben unveraendert. */
    for (p = buf; *p; p++) {
        if (p[0] == '\\' && p[1] == ';') {
            *p = '\x01';
            memmove(p + 1, p + 2, strlen(p + 2) + 1);
        }
    }
    for (p = strtok_s(buf, ";", &ctx); p; p = strtok_s(NULL, ";", &ctx)) {
        char *eq = strchr(p, '=');
        char *q;
        for (q = p; *q; q++) {
            if (*q == '\x01') *q = ';';
        }
        if (!eq) continue;
        *eq = '\0';
        set_key(p, eq + 1);
        /* W334 (SECURITY.md §3.5): der Raumcode erscheint nie im Log */
        HLOG_I("cfg: Override %s=%s (%s)", p,
               (strcmp(p, "loc_lobby_code") == 0 || strcmp(p, "loc_chat_test") == 0 || strcmp(p, "loc_snchat_test") == 0) && eq[1]
                   ? "***" : eq + 1, /* W437/W446: Chattext nie im Log */
               tag ? tag : "?");
    }
    SecureZeroMemory(buf, sizeof buf);
}

static void hcfg_apply_env(void)
{
    static char buf[8192];
    DWORD n = GetEnvironmentVariableA("SB_HDD_ROOT", g_cfg.hdd_root,
                                      sizeof g_cfg.hdd_root);
    if (n == 0 || n >= sizeof g_cfg.hdd_root) {
        if (n >= sizeof g_cfg.hdd_root) strcpy_s(g_cfg.hdd_root, sizeof g_cfg.hdd_root, "HDD");
    } else {
        HLOG_I("cfg: hdd_root aus SB_HDD_ROOT = %s", g_cfg.hdd_root);
    }
    n = GetEnvironmentVariableA("SB_CFG_SET", buf, sizeof buf);
    if (n == 0 || n >= sizeof buf) return;
    hcfg_apply_set(buf, "SB_CFG_SET");
    SecureZeroMemory(buf, sizeof buf); /* W334: enthaelt ggf. den Raumcode */
}

/* W455 UNICODE-PATHS: sb_ldr laeuft mit UTF-8 als aktiver Codepage (sb_utf8.manifest), cfg-Dateien
 * sind damit UTF-8. Eine Zeile mit ungueltigem UTF-8 stammt aus einer alten ANSI-cfg (Launcher vor
 * W455, Nutzer-cfg vom Overlay): aus der System-ANSI-Codepage nach UTF-8 heben, sonst waere z. B. ein
 * Pfad mit Umlaut nicht mehr zu oeffnen. Ohne UTF-8-Codepage (altes Windows) unveraendert. */
static int g_cfg_legacy_lines;

static void hcfg_line_legacy(char *line, size_t cap)
{
    static wchar_t w[4096];
    static char u8[4096];
    const unsigned char *q = (const unsigned char *)line;
    DWORD cp = 0;
    while (*q && *q < 0x80) q++;
    if (!*q || GetACP() != CP_UTF8) return;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, line, -1, NULL, 0) > 0) return;
    if (GetLocaleInfoEx(LOCALE_NAME_SYSTEM_DEFAULT, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
                        (LPWSTR)&cp, (int)(sizeof cp / sizeof(wchar_t))) <= 0 || cp == 0 || cp == CP_UTF8) {
        cp = 1252;
    }
    if (MultiByteToWideChar(cp, 0, line, -1, w, 4096) <= 0) return;
    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, u8, (int)sizeof u8, NULL, NULL) <= 0 || strlen(u8) >= cap) return;
    strcpy_s(line, cap, u8);
    g_cfg_legacy_lines++;
}

/* W26 (Launcher, A10): eine INI-Datei parsen. missing_ok=1 -> fehlende
 * Datei ist kein Fehler (die Nutzer-cfg user.cfg ist optional).
 * Rueckgabe: 0 = geparst, 1 = fehlt. */
static int hcfg_parse_file(const char *path, int missing_ok)
{
    FILE *f;
    char line[4096];

    if (fopen_s(&f, path, "r") != 0 || !f) {
        if (!missing_ok) {
            HLOG_W("cfg: %s fehlt, nutze Defaults", path);
        }
        return 1;
    }
    while (fgets(line, sizeof line, f)) {
        char *eq, *k, *v, *end;
        hcfg_line_legacy(line, sizeof line); /* W455: alte ANSI-Zeile -> UTF-8 */
        k = line + strspn(line, " \t");
        if (*k == '#' || *k == ';' || *k == '[' || *k == '\n' || *k == '\0') {
            continue;
        }
        eq = strchr(k, '=');
        if (!eq) {
            continue;
        }
        *eq = '\0';
        v = eq + 1 + strspn(eq + 1, " \t");
        end = v + strcspn(v, "\r\n");
        while (end > v && (end[-1] == ' ' || end[-1] == '\t')) {
            end--;
        }
        *end = '\0';
        end = k + strlen(k);
        while (end > k && (end[-1] == ' ' || end[-1] == '\t')) {
            end--;
        }
        *end = '\0';
        set_key(k, v);
    }
    fclose(f);
    if (g_cfg_legacy_lines) {
        HLOG_I("cfg: %s: %d Zeile(n) aus alter ANSI-Codepage nach UTF-8 gelesen (W455)", path, g_cfg_legacy_lines);
        g_cfg_legacy_lines = 0;
    }
    return 0;
}

static char g_user_cfg_path[1024]; /* W118: Spieler-cfg (Overlay-Speichern) */

const char *hcfg_user_cfg_path(void)
{
    return g_user_cfg_path;
}

/* W296 PRESET-ORIG: eine user.cfg von vor W296 (ohne gfx_preset_rev) mit dem
 * bisherigen Original (alle Preset-Werte Original, interp_fps=120,
 * fs_interp_match=1) bekommt die Monitor-Rate wie das neue Original
 * (gleiche Regel wie Launcher lcfg_gfx_migrate_fps). Jede andere Rate
 * bleibt; nach dem ersten Speichern steht gfx_preset_rev=1 in der Datei. */
int sb_gfx_preset_match_for(int fps, int rt); /* render_shfx.c */
void sb_gfx_loc_default(void);                /* render_shfx.c (W465) */
static void hcfg_migrate_fps(void)
{
    int hz;
    if (g_cfg.gfx_preset_rev >= SB_GP_REV || g_cfg.interp_auto || g_cfg.interp_fps != SB_GP_LEGACY_ORIG_FPS ||
        g_cfg.fs_interp_match != 1 || sb_gfx_preset_match_for(SB_FPS_AUTO, g_cfg.rt_scale) != 0) {
        return;
    }
    hz = sb_fps_monitor_hz(NULL);
    g_cfg.interp_auto = 1;
    g_cfg.interp_fps = sb_fps_auto_from_hz(hz);
    g_cfg.gfx_preset_rev = SB_GP_REV;
    HLOG_I("cfg: altes Original 120 FPS -> Original (Monitor auto) -> %d (Hauptmonitor %d Hz, W296)", g_cfg.interp_fps, hz);
}

int hcfg_load(const char *path)
{
    /* W26 (Launcher, A10): Ladereihenfolge sb_native.cfg -> user.cfg
     * (gleicher Ordner, optional, ueberschreibt) -> SB_CFG_SET/Umgebung.
     * Ohne user.cfg aendert sich nichts. */
    char user_path[1024];
    const char *sep1, *sep2;
    int user_loaded = 0;
    hcfg_parse_file(path, 0);
    sep1 = strrchr(path, '/');
    sep2 = strrchr(path, '\\');
    if (sep1 && sep2) {
        sep1 = (sep1 > sep2) ? sep1 : sep2;
    } else if (sep2) {
        sep1 = sep2;
    }
    if (sep1) {
        size_t dirlen = (size_t)(sep1 - path) + 1;
        if (dirlen + 8 < sizeof user_path) {
            memcpy(user_path, path, dirlen);
            strcpy_s(user_path + dirlen, sizeof user_path - dirlen, "user.cfg");
        } else {
            user_path[0] = '\0';
        }
    } else {
        strcpy_s(user_path, sizeof user_path, "user.cfg");
    }
    /* W150 USER-DATA: Profil/portabel -> user.cfg im Datenordner (legacy:
     * unveraendert neben sb_native.cfg). */
    {
        char ud[1024];
        if (sb_userdata_path(SB_UD_USERCFG, ud, sizeof ud) == 1) {
            strcpy_s(user_path, sizeof user_path, ud);
        }
        sb_userdata_path_peek(SB_UD_ROOT, ud, sizeof ud);
        HLOG_I("USERDATA: Modus %s (Quelle %s)%s%s",
               sb_userdata_mode_name(sb_userdata_mode()), sb_userdata_mode_source(),
               ud[0] ? ", Wurzel " : " (bisherige Orte)", ud);
    }
    /* W118 (Test): SB_USER_CFG = andere Spieler-cfg (run_once.ps1 -usercfg,
     * Overlay-Speichern -> naechster Start uebernimmt). */
    { /* W332 SEC (/sdl C4996): eigene Kopie statt getenv-Zeiger, zu lang -> abgeschnitten statt Abbruch */
        char ev[1024];
        DWORD en = GetEnvironmentVariableA("SB_USER_CFG", ev, sizeof ev);
        if (en > 0 && en < sizeof ev)
            strcpy_s(user_path, sizeof user_path, ev);
    }
    strcpy_s(g_user_cfg_path, sizeof g_user_cfg_path, user_path);
    /* Testlaeufe (run_once.ps1) setzen SB_NO_USERCFG=1: Spieler-Einstellungen
     * duerfen Tests nicht beeinflussen. */
    if (GetEnvironmentVariableA("SB_NO_USERCFG", NULL, 0) > 0) /* W332 SEC: statt getenv (/sdl) */
        user_path[0] = '\0';
    if (user_path[0] && hcfg_parse_file(user_path, 1) == 0) {
        HLOG_I("cfg: %s geladen (Nutzer-cfg, ueberschreibt)", user_path);
        user_loaded = 1;
    }
    { /* W150 USER-DATA: Standardorte (nicht explizit gesetzte) in den
       * Datenordner; SB_HDD_ROOT/SB_CFG_SET (unten) gewinnen weiter. */
        char ud[1024];
        if (strcmp(g_cfg.hdd_root, "HDD") == 0 &&
            sb_userdata_path(SB_UD_HDD, ud, sizeof ud) == 1) {
            strcpy_s(g_cfg.hdd_root, sizeof g_cfg.hdd_root, ud);
            HLOG_I("USERDATA: hdd_root=%s", g_cfg.hdd_root);
        }
        if (strcmp(g_cfg.pack_list, "packs/packs.json") == 0 &&
            sb_userdata_path(SB_UD_PACKS, ud, sizeof ud) == 1) {
            _snprintf_s(g_cfg.pack_list, sizeof g_cfg.pack_list, _TRUNCATE, "%s\\packs.json", ud);
            HLOG_I("USERDATA: pack_list=%s", g_cfg.pack_list);
        }
    }
    hcfg_apply_env();
    if (user_loaded) { /* W296: nur Spieler-cfg (Tests laufen ohne user.cfg) */
        hcfg_migrate_fps();
    }
    if (user_path[0] && g_cfg.loc_boot && g_cfg.gfx_loc_rev < SB_GP_LOC_REV) {
        sb_gfx_loc_default(); /* W465: LoC-Spieler ohne Marke -> Enhanced (Tests ohne Spieler-cfg bleiben Original) */
    }
    if (g_cfg.shadow_sun < 0) { g_cfg.shadow_sun = 0; } /* W471: fehlt = 0 (Original) */
    if (g_cfg.game_tick == 25) { /* W234 PAL50: Echtzeit 60 -> 50 VBlanks/s (Testtakt 0 bleibt) */
        if (g_cfg.vblank_hz == 60) { g_cfg.vblank_hz = 50; }
        HLOG_I("cfg: game_tick=25 (PAL50, vblank_hz=%d, PAL-EEPROM)", g_cfg.vblank_hz);
    }
    HLOG_I("cfg: %s geladen (%ux%u, fps_limit=%d, vblank_hz=%d)",
           path, g_cfg.width, g_cfg.height, g_cfg.fps_limit, g_cfg.vblank_hz);
    HLOG_I("cfg: fair_cs=%d thread_priorities=%d resume_yield_ms=%d "
           "tex_size_header=%d im_ring=%d safe_suspend=%d out=%s",
           g_cfg.fair_cs, g_cfg.thread_priorities,
           g_cfg.resume_yield_ms,
           g_cfg.tex_size_header, g_cfg.im_ring, g_cfg.safe_suspend,
           hcfg_out_dir());
    HLOG_I("cfg: LOADLOCK safe_suspend_sync=%d diag_lock_model=%d diag_lock_inject=%d hlock_spin=%d",
           g_cfg.safe_suspend_sync, g_cfg.diag_lock_model,
           g_cfg.diag_lock_inject, g_cfg.hlock_spin);
    HLOG_I("cfg: lang=%s", g_cfg.lang); /* W142: Spielertexte */
    return 0;
}

const char *hcfg_out_dir(void)
{
    static char dir[512];
    if (!dir[0]) {
        char shots[600];
        char *s;
        DWORD n = GetEnvironmentVariableA("SB_OUT_DIR", dir, sizeof dir);
        if (n == 0 || n >= sizeof dir) {
            /* W150 USER-DATA: Profil/portabel -> <Datenordner>\logs */
            if (sb_userdata_path(SB_UD_LOGS, dir, sizeof dir) != 1) {
                strcpy_s(dir, sizeof dir, "out");
            }
        }
        /* mkdir -p (runs/<tag> hat 2 Ebenen) */
        for (s = dir; *s; s++) {
            if (*s == '/' || *s == '\\') {
                char c = *s;
                *s = '\0';
                CreateDirectoryA(dir, NULL);
                *s = c;
            }
        }
        CreateDirectoryA(dir, NULL);
        _snprintf_s(shots, sizeof shots, _TRUNCATE, "%s/shots", dir);
        CreateDirectoryA(shots, NULL);
    }
    return dir;
}
