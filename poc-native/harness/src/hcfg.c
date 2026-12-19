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
#include "sb_ggif_opts.h" /* W886: Korn-GIF-Stufen/Dauer - eine Regel mit dem Launcher */
#include <stddef.h> /* offsetof (W637 Tabelle) */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <windows.h>

hcfg_t g_cfg;

/* W637 CFG-TABLE: Schluessel der cfg als Tabelle (Schluessel, Typ, Ziel, Bereich, Standard) statt der frueheren
 * else-if-Ketten set_key_wNNN (MSVC C1026). Alphabetisch sortiert (Suche per bsearch). Typen:
 *   HK_I int = atoi | HK_B int 0/1 | HK_C int geklemmt [lo, hi] | HK_U unsigned = atoi | HK_X unsigned = strtoul(v, 0)
 *   HK_S Zeichenkette (strcpy_s) | HK_T Zeichenkette, gekuerzt | HK_IGN nur fuer den Launcher (ohne Wirkung)
 *   HK_RET fruehere Schalter ohne Wirkung (W637: feste FIX-Schalter, W218-Altwerte aim_turn_*, W371 loc_rb_fastq;
 *          W887: alle Rollback-Schluessel loc_rb*, loc_net_auto/_mode, loc_auto_ls_rtt, loc_own_predict*, loc_smooth_opp*,
 *          loc_sndloop*, loc_pd_spec; W938: Bot-Laborschalter loc_bots_ab_strafe/strafeb/strafec);
 *          ein alter Wert bleibt ohne Wirkung und ohne Warnung.
 * Standard: Zahl bzw. Zeichenkette (NULL = leer); 0 bleibt vom memset. Schluessel mit eigener Wertlogik (Textwerte,
 * mehrere Felder, Rueckmeldungen, Praefixe) stehen in set_key_special. Doku je Feld: hcfg.h. */
enum { HK_INT, HK_BOOL, HK_CLAMP, HK_UINT, HK_HEX, HK_STR, HK_STRT, HK_IGNORE, HK_RETIRED };
typedef struct {
    const char *key;
    unsigned char type;
    unsigned off, size; /* Ziel in g_cfg */
    int lo, hi;         /* HK_C */
    int def;            /* Zahlen: Standard */
    const char *sdef;   /* Zeichenketten: Standard (NULL = leer) */
} hcfg_key_t;
#define HCF(f) (unsigned)offsetof(hcfg_t, f), (unsigned)sizeof(((hcfg_t *)0)->f)
#define HK_I(k, f, d) { k, HK_INT, HCF(f), 0, 0, (d), NULL }
#define HK_B(k, f, d) { k, HK_BOOL, HCF(f), 0, 1, (d), NULL }
#define HK_C(k, f, lo, hi, d) { k, HK_CLAMP, HCF(f), (lo), (hi), (d), NULL }
#define HK_U(k, f, d) { k, HK_UINT, HCF(f), 0, 0, (int)(d), NULL }
#define HK_X(k, f, d) { k, HK_HEX, HCF(f), 0, 0, (int)(d), NULL }
#define HK_S(k, f, d) { k, HK_STR, HCF(f), 0, 0, 0, (d) }
#define HK_T(k, f, d) { k, HK_STRT, HCF(f), 0, 0, 0, (d) }
#define HK_IGN(k) { k, HK_IGNORE, 0, 0, 0, 0, 0, NULL }
#define HK_RET(k) { k, HK_RETIRED, 0, 0, 0, 0, 0, NULL }

static const hcfg_key_t g_cfg_keys[] = {
    HK_B("aa_a2c", aa_a2c, 1),
    HK_I("aa_ab", aa_ab, 0),
    HK_I("aa_bbsync", aa_bbsync, 1),
    HK_B("aa_centroid", aa_centroid, 1), /* FIX(W779) */
    HK_I("aa_diag", aa_diag, 0),
    HK_I("aim_diag", aim_diag, 0),
    HK_RET("aim_turn_gain"),
    HK_RET("aim_turn_thresh"),
    HK_I("aimat_antiwindup", aimat_antiwindup, 1),
    HK_IGN("allow_ntsc_u"),
    HK_I("alpha_welcome", alpha_welcome, SB_EDITION_COMMUNITY),
    HK_I("alt_enter", alt_enter, 1),
    HK_I("alt_enter_mode", alt_enter_mode, 1),
    HK_I("aspect_mode", aspect_mode, 1),
    HK_I("audio", audio, 1),
    HK_RET("audio_3d"),
    HK_RET("audio_adpcm_lerp"),
    HK_I("audio_api_diag", audio_api_diag, 0),
    HK_I("audio_bink_delay", audio_bink_delay, 1),
    HK_I("audio_bink_sync", audio_bink_sync, 1),
    HK_RET("audio_buflen"),
    HK_RET("audio_caps_clamp"),
    HK_I("audio_capture", audio_capture, 1),
    HK_I("audio_decode_par", audio_decode_par, 4),
    HK_I("audio_doppler", audio_doppler, 1),
    HK_RET("audio_downmix"),
    HK_RET("audio_eg"),
    HK_I("audio_filter", audio_filter, 1),
    HK_RET("audio_freq"),
    HK_RET("audio_freq_xdk"),
    HK_RET("audio_headroom_xdk"),
    HK_I("audio_hrtf", audio_hrtf, 0),
    HK_RET("audio_ithis_fix"),
    HK_RET("audio_lat_ctl"),
    HK_B("audio_lat_diag", audio_lat_diag, 0),
    HK_I("audio_level_diag", audio_level_diag, 0),
    HK_RET("audio_limiter"),
    HK_I("audio_live", audio_live, 1),
    HK_I("audio_lock_diag", audio_lock_diag, 0),
    HK_RET("audio_loop_fix"),
    HK_I("audio_low_latency", audio_low_latency, 1),
    HK_I("audio_menu_sfx", audio_menu_sfx, 1),
    HK_I("audio_mix_yield", audio_mix_yield, 0),
    HK_B("audio_null_out", audio_null_out, 0),
    HK_C("audio_null_ppm", audio_null_ppm, -20000, 20000, 0),
    HK_RET("audio_occlusion"),
    HK_RET("audio_oneshot_fix"),
    HK_RET("audio_pan"),
    HK_I("audio_pitch_diag", audio_pitch_diag, 0),
    HK_RET("audio_pitch_range"),
    HK_RET("audio_process_async"),
    HK_RET("audio_reverb"),
    HK_RET("audio_reverb_dist"),
    HK_I("audio_reverb_test", audio_reverb_test, -1),
    HK_RET("audio_ring_clip"),
    HK_RET("audio_ring_overwrite"),
    HK_RET("audio_ring_underrun"),
    HK_I("audio_setbuf_fast", audio_setbuf_fast, 1),
    HK_RET("audio_setbuf_len"),
    HK_I("audio_sfx_diag", audio_sfx_diag, 0),
    HK_I("audio_surround", audio_surround, 1),
    HK_I("audio_sync_diag", audio_sync_diag, 0),
    HK_C("audio_test_bgsim", audio_test_bgsim, 0, 3600, 0),
    HK_B("audio_test_bgsim_hr", audio_test_bgsim_hr, 0),
    HK_I("audio_test_stall_at", audio_test_stall_at, 900),
    HK_I("audio_test_stall_ms", audio_test_stall_ms, 0),
    HK_I("audio_voice_diag", audio_voice_diag, 0),
    HK_I("audio_wrap_diag", audio_wrap_diag, 0),
    HK_I("audio_xact_sends", audio_xact_sends, 1),
    HK_B("auto_gear", auto_gear, 0),
    HK_I("bb_depth_srv", bb_depth_srv, 0),
    HK_I("bink_pause", bink_pause, 1),
    HK_RET("blend_alpha"),
    HK_RET("blend_obj_cache"),
    HK_I("bloom_diag", bloom_diag, 0),
    HK_I("bloom_every", bloom_every, 0),
    HK_I("bloom_frame", bloom_frame, 0),
    HK_I("bloom_max", bloom_max, 4),
    HK_I("bloom_strength", bloom_strength, 100),
    HK_I("bloom_threshold", bloom_threshold, 0),
    HK_I("bloom_vsc", bloom_vsc, 0),
    HK_S("boombox_cache", boombox_cache, NULL),
    HK_S("boombox_lib", boombox_lib, NULL),
    HK_B("boombox_own", boombox_own, 0),
    HK_B("boombox_radio", boombox_radio, 0),
    HK_I("boombox_test", boombox_test, 0),
    HK_I("cam_diag", cam_diag, 0),
    HK_I("campaign_chain", campaign_chain, 0),
    HK_I("campaign_chain_branch", campaign_chain_branch, 0),
    HK_I("campaign_chain_chapter", campaign_chain_chapter, 0),
    HK_I("campaign_chain_exit", campaign_chain_exit, 10),
    HK_I("campaign_chain_hold", campaign_chain_hold, 150),
    HK_I("campaign_chain_load", campaign_chain_load, 0),
    HK_I("campaign_chain_shots", campaign_chain_shots, 1),
    HK_I("campaign_diag", campaign_diag, 0),
    HK_RET("chat_kbd_only"),
    HK_I("clear_xbflags", clear_xbflags, 1),
    HK_I("cockpit_glow", cockpit_glow, 0),
    HK_B("cockpit_hide", cockpit_hide, 0),
    HK_I("cockpit_light", cockpit_light, 100),
    HK_I("cockpit_panini", cockpit_panini, 0),
    HK_I("cockpit_panini_d", cockpit_panini_d, 200),
    HK_I("cockpit_panini_frame", cockpit_panini_frame, 1),
    HK_I("cockpit_persp", cockpit_persp, 0),
    HK_T("cockpit_persp_cycle", cockpit_persp_cycle, NULL),
    HK_I("cockpit_persp_diag", cockpit_persp_diag, 0),
    HK_I("cockpit_persp_dist", cockpit_persp_dist, 3000),
    HK_I("cockpit_persp_pause", cockpit_persp_pause, 1),
    HK_I("cockpit_persp_ref", cockpit_persp_ref, 750),
    HK_T("cockpit_persp_shots", cockpit_persp_shots, NULL),
    HK_I("cockpit_spill", cockpit_spill, 0),
    HK_I("cockpit_width", cockpit_width, 0),
    HK_I("cockpit_zoom", cockpit_zoom, 100),
    HK_I("color_gain", color_gain, 100),
    HK_I("color_gamma", color_gamma, 100),
    HK_I("color_lift", color_lift, 0),
    HK_I("color_sat", color_sat, 100),
    HK_I("color_temp", color_temp, 0),
    HK_I("combat_diag", combat_diag, 0),
    HK_I("contig_diag", contig_diag, 0),
    HK_I("contig_fast", contig_fast, 1),
    HK_RET("contig_free"),
    HK_RET("contig_hi_place"),
    HK_I("contig_hi_test", contig_hi_test, 0),
    HK_RET("contig_img0_guard"),
    HK_I("contig_lowq_test", contig_lowq_test, 0),
    HK_RET("contig_noalias"),
    HK_I("contig_reuse", contig_reuse, 1),
    HK_I("contig_reuse_ms", contig_reuse_ms, 2000),
    HK_B("ctrl_despike", ctrl_despike, 1),
    HK_B("ctrl_light_overlay", ctrl_light_overlay, 0), /* W789 CTRL-LIGHT-OVERLAY (#244): Controller-Lampe + belegte Taste unten mittig */
    HK_I("ctrl_light_test", ctrl_light_test, 0), /* W789 TEST: 1 Log + Bilder, 2 + Probelampen */
    HK_C("ctrl_light_test_dev", ctrl_light_test_dev, 0, 4, 0), /* W789 TEST: Geraeteklasse erzwingen */
    HK_I("ctx_lock", ctx_lock, 1),
    HK_I("ctx_wait_diag", ctx_wait_diag, 0),
    HK_I("d3d_debug", d3d_debug, 0),
    HK_I("d3d_no_threadopt", d3d_no_threadopt, 0),
    HK_I("d3d_warp", d3d_warp, 0),
    HK_I("d3d_warp_core", d3d_warp_core, 26),
    HK_I("demo_shot_from", demo_shot_from, 0),
    HK_I("demo_shot_step", demo_shot_step, 0),
    HK_I("demo_shot_to", demo_shot_to, 0),
    HK_I("diag_lock_inject", diag_lock_inject, 0),
    HK_I("diag_lock_model", diag_lock_model, 0),
    HK_I("diag_states", diag_states, 0),
    HK_I("directory_selftest", directory_selftest, 0),
    HK_I("dlg_diag", dlg_diag, 0),
    HK_RET("dlg_text_clear"),
    HK_RET("dlg_text_raster"),
    HK_RET("dlg_text_rtsel"),
    HK_RET("dlg_text_upload"),
    HK_I("dpi_aware", dpi_aware, -1),
    HK_I("draw_state_cache", draw_state_cache, 1),
    HK_I("draw_tick_diag", draw_tick_diag, 0),
    HK_I("drawdrop_diag", drawdrop_diag, 0),
    HK_I("edge_ab", edge_ab, 0),
    HK_I("edge_fade_strength", edge_fade_strength, 100),
    HK_I("edge_fade_width", edge_fade_width, 12),
    HK_I("edge_mode", edge_mode, 0),
    HK_I("ent_dump", ent_dump, 0),
    HK_B("esc_advanced", esc_advanced, 0),
    HK_B("esc_debug", esc_debug, 0),
    HK_RET("eye_clip_all"), /* W742: Augenebene fuer jeden P2-RT-Draw (render_p2eye.h), ohne Schalter */
    HK_I("eyeclip_diag", eyeclip_diag, 0),
    HK_I("fair_cs", fair_cs, 1),
    HK_I("fatx_stale_extend", fatx_stale_extend, 1),
    HK_I("film_diag", film_diag, 0),
    HK_RET("film_tex_keep"),
    HK_I("flash_diag", flash_diag, 0),
    HK_I("flash_pixel", flash_pixel, 0),
    HK_I("focus_click_eat", focus_click_eat, 1),
    HK_I("fps_limit", fps_limit, 120),
    HK_I("frame_pace_diag", pace_diag, 0),
    HK_U("fs_height", fs_height, 0),
    HK_I("fs_hz", fs_hz, 0),
    HK_I("fs_interp_match", fs_interp_match, 1),
    HK_I("fs_monitor", fs_monitor, 0),
    HK_U("fs_width", fs_width, 0),
    HK_I("fx_alphakill", fx_alphakill, 1),
    HK_RET("fx_alphatest"),
    HK_C("fx_ao_view", fx_ao_view, 0, 5, 0),
    HK_RET("fx_blend_eq"),
    HK_I("fx_census", fx_census, 0),
    HK_I("fx_diag", fx_diag, 0),
    HK_I("fx_embers", fx_embers, 0),
    HK_I("fx_enhanced", fx_enhanced, 0),
    HK_C("fx_glow", fx_glow, 0, 200, 0),
    HK_C("fx_haze", fx_haze, 0, 200, 0),
    HK_RET("fx_im_uv"),
    HK_I("fx_interp", fx_interp, 0),
    HK_I("fx_light", fx_light, 0),
    HK_I("fx_light_cockpit", fx_light_cockpit, 0),
    HK_C("fx_plight", fx_plight, 0, 200, 0),
    HK_RET("fx_ps_c0"),
    HK_C("fx_retro", fx_retro, 0, 2, 0),
    HK_B("fx_retro_flicker", fx_retro_flicker, 0),
    HK_I("fx_shot_gap", fx_shot_gap, 0),
    HK_I("fx_shots", fx_shots, 0),
    HK_I("fx_soft", fx_soft, 0),
    HK_B("fx_vaporwave", fx_vaporwave, 0),
    HK_B("fx_wireframe", fx_wireframe, 0),
    HK_RET("fx_zfunc"),
    HK_I("fxr_ab", fxr_ab, 0),
    HK_I("fxr_diag", fxr_diag, 0),
    HK_S("game_image", game_image, NULL),
    HK_I("game_menu", game_menu, 1),
    HK_I("gear_diag", gear_diag, 0),
    HK_RET("getstate_fix"),
    HK_I("gfx_loc_rev", gfx_loc_rev, 0),
    HK_I("gpu_burn", gpu_burn, 0),
    HK_I("gpu_burn_menu", gpu_burn_menu, 0),
    HK_I("gpu_pref", gpu_pref, 0),
    HK_I("guest_wx", guest_wx, -1),
    HK_I("hd_cache_mb", hd_cache_mb, 1024),
    HK_RET("hd_cpu_nohash"),
    HK_I("hd_manual", hd_manual, 1),
    HK_I("hd_mark", hd_mark, 0),
    HK_I("hd_textures", hd_textures, 0),
    HK_I("hd_zero_skip", hd_zero_skip, 1),
    HK_S("hdd_root", hdd_root, "HDD"),
    HK_S("hdd_root_loc", hdd_root_loc, NULL),
    HK_S("hdd_root_us", hdd_root_us, NULL),
    HK_RET("hdr_hybrid"),
    HK_I("hdr_race_test", hdr_race_test, 0),
    HK_U("height", height, 1080),
    HK_I("heli_call", heli_call, 0),
    HK_I("heli_shots", heli_shots, 0),
    HK_I("hle_arity_check", hle_arity_check, 0),
    HK_I("hlock_spin", hlock_spin, 64),
    HK_I("hlog_async", hlog_async, 1),
    HK_RET("hlog_keep"),
    HK_RET("host_dir_enum"),
    HK_RET("host_hi_addr"),
    HK_I("hrtf_ptr", hrtf_ptr, 0),
    HK_I("hud_label_avoid", hud_label_avoid, 0),
    HK_I("ign_toggle_fix", ign_toggle_fix, 0),
    HK_I("im_cb_ring", im_cb_ring, 1),
    HK_RET("im_end_reset"),
    HK_I("im_fast", im_fast, 1),
    HK_RET("im_lock_split"),
    HK_I("im_ring", im_ring, 1),
    HK_I("im_strip_ib", im_strip_ib, 3),
    HK_RET("im_uv_ot0"),
    HK_RET("im_zero_explicit"),
    HK_I("imlock_diag", imlock_diag, 0),
    HK_I("input_diag", input_diag, 0),
    HK_I("input_focus_only", input_focus_only, 0),
    HK_S("input_hold_test", input_hold_test, NULL),
    HK_I("input_rec_log", input_rec_log, 0),
    HK_I("input_source", input_source, 0),
    HK_I("input_test_hook", input_test_hook, 0),
    HK_B("interp_alerp", interp_alerp, 1),
    HK_I("interp_audit", interp_audit, 0),
    HK_I("interp_bsets", interp_bsets, 2),
    HK_I("interp_bsets_imm", interp_bsets_imm, 4),
    HK_I("interp_bsets_nod", interp_bsets_nod, 1),
    HK_B("interp_clerp", interp_clerp, 1),
    HK_T("interp_ddfile", interp_ddfile, NULL),
    HK_C("interp_ddop", interp_ddop, 0, 65536, 0),
    HK_C("interp_ddreg", interp_ddreg, -1, 65535, -1),
    HK_I("interp_ddrel", interp_ddrel, 0),
    HK_C("interp_ddsteps", interp_ddsteps, 0, 32, 0),
    HK_C("interp_ddtgt", interp_ddtgt, -2, 63, -1),
    HK_I("interp_diag", interp_diag, 0),
    HK_I("interp_eyediag", interp_eyediag, 0),
    HK_RET("interp_eyefix"),
    HK_I("interp_gpu_q", interp_gpu_q, 2),
    HK_I("interp_gpu_tight", interp_gpu_tight, 0),
    HK_I("interp_gpu_tight_imm", interp_gpu_tight_imm, 30),
    HK_RET("interp_inst"),
    HK_RET("interp_p2hom"),
    HK_I("interp_pace_clock", interp_pace_clock, 1),
    HK_I("interp_rc_test", interp_rc_test, 0),
    HK_I("interp_rhash", interp_rhash, 0),
    HK_I("interp_shot_every", interp_shot_every, 0),
    HK_I("interp_shot_max", interp_shot_max, 8),
    HK_I("interp_shot_ticks", interp_shot_ticks, 6),
    HK_I("interp_shots", interp_shots, 0),
    HK_I("interp_shots_mrel", interp_shots_mrel, 0),
    HK_I("interp_shots_sdelay", interp_shots_sdelay, 45),
    HK_I("interp_vb_kv", interp_vb_kv, 0), /* W746: 0 = IP_VERTS_INIT (512 K), waechst nach Bedarf */
    HK_I("interp_verify", interp_verify, 0),
    HK_I("ip_cb_ring", ip_cb_ring, 1),
    HK_I("ip_gdiag", ip_gdiag, 0),
    HK_I("ip_match_compact", ip_match_compact, 1),
    HK_I("ip_va_floor_mb", ip_va_floor_mb, 768), /* W746: Tick-Puffer nur mit so viel freiem Adressraum danach */
    HK_I("ip_vb_gpu", ip_vb_gpu, 3),
    HK_I("iso_selftest", iso_selftest, 0),
    HK_B("keep_display_on", keep_display_on, 1),
    HK_I("key_tap_queue", key_tap_queue, 0),
    HK_I("key_toggles", key_toggles, 0),
    HK_I("krnl_reg_cache", krnl_reg_cache, 1),
    HK_I("label_diag", label_diag, 0),
    HK_I("level", level, HLOG_INFO),
    HK_I("light_cockpit", light_cockpit, 100),
    HK_I("light_world", light_world, 100),
    HK_I("lin_rhw_range", lin_rhw_range, 1),
    HK_I("lin_tex_rect", lin_tex_rect, 1),
    HK_I("line_diag", line_diag, 0),
    HK_RET("line_scale"),
    HK_I("loc_aa_diag", loc_aa_diag, 0),
    HK_I("loc_aim_diag", loc_aim_diag, 0),
    HK_I("loc_aim_diag_from", loc_aim_diag_from, 0),
    HK_I("loc_aim_diag_n", loc_aim_diag_n, 0),
    HK_I("loc_audio", loc_audio, 1),
    HK_RET("loc_audio_3d_xsb"),
    HK_RET("loc_audio_eg"),
    HK_RET("loc_audio_fpos"),
    HK_RET("loc_audio_loopcount"),
    HK_B("loc_auto_host", loc_auto_host, 0),
    HK_RET("loc_auto_ls_rtt"),
    HK_I("loc_avail_test", loc_avail_test, 0), /* W790 TEST */
    HK_RET("loc_bbtex"),
    HK_I("loc_bloom_diag", loc_bloom_diag, 0),
    HK_C("loc_bloom_fast", loc_bloom_fast, 0, 16, 4),
    HK_I("loc_boot", loc_boot, 0),
    HK_I("loc_boot_diag", loc_boot_diag, 0),
    HK_RET("loc_boot_nopause"),
    /* W662 BOT-SOLO / W663 BOT-ITER: Bots (Standard aus); loc_bot_spike* = W660-Alias bzw. ohne Wirkung; DIAG = Labor */
    HK_B("loc_bot_spike", loc_bots, 0),
    HK_RET("loc_bot_spike_prog"),
    HK_X("loc_bot_spike_seed", loc_bots_seed, 0),
    HK_RET("loc_bot_spike_side"),
    HK_RET("loc_bot_spike_slot"),
    HK_I("loc_bot_spike_view", loc_bots_view, 0),
    HK_RET("loc_bot_spike_vt"),
    HK_B("loc_bots", loc_bots, 0),
    HK_X("loc_bots_ab_escmode", loc_bots_ab_escmode, 0), /* W918 Block 6 DIAG */
    HK_I("loc_bots_ab_escort", loc_bots_ab_escort, -1), /* W918 Block 3 DIAG */
    HK_I("loc_bots_ab_evtime", loc_bots_ab_evtime, -1), /* W918 Block 12 DIAG */
    HK_X("loc_bots_ab_fields", loc_bots_ab_fields, 0),
    HK_X("loc_bots_ab_off", loc_bots_ab_off, 0),
    HK_X("loc_bots_ab_on", loc_bots_ab_on, 0),
    HK_I("loc_bots_ab_prof", loc_bots_ab_prof, -1),
    HK_I("loc_bots_ab_side", loc_bots_ab_side, 1),
    HK_RET("loc_bots_ab_strafe"), /* W918 DIAG, in W938 mit w_strafe entfernt */
    HK_RET("loc_bots_ab_strafeb"), /* W918 DIAG, in W938 mit w_strafe_base entfernt */
    HK_RET("loc_bots_ab_strafec"), /* W918 DIAG, in W938 mit w_strafe_cov entfernt */
    HK_X("loc_bots_ab_w918", loc_bots_ab_w918, 0),
    HK_X("loc_bots_ab_w921", loc_bots_ab_w921, 0), /* W921 DIAG (Tabelle sortiert: bsearch) */
    HK_I("loc_bots_ab_wpos", loc_bots_ab_wpos, -1),
    HK_I("loc_bots_allies", loc_bots_allies, 0),
    HK_I("loc_bots_climb_pct", loc_bots_climb_pct, 0),
    HK_S("loc_bots_comm_test", loc_bots_comm_test, NULL), /* W731 TEST */
    HK_I("loc_bots_ctc_swap", loc_bots_ctc_swap, 0), /* W890 TEST */
    HK_I("loc_bots_diag", loc_bots_diag, 0),
    HK_I("loc_bots_dodgeprobe", loc_bots_dodgeprobe, 0),
    HK_I("loc_bots_duel", loc_bots_duel, 0), /* W918 Block 9 DIAG Gefechtslabor (Tabelle sortiert: bsearch) */
    HK_I("loc_bots_duel_cq", loc_bots_duel_cq, 0),
    HK_I("loc_bots_duel_t", loc_bots_duel_t, 90),
    HK_I("loc_bots_enemies", loc_bots_enemies, 3),
    HK_T("loc_bots_fac_lab", loc_bots_fac_lab, NULL), /* DIAG W863 */
    HK_I("loc_bots_fill", loc_bots_fill, -1), /* W836 KAMP-K30 */
    HK_I("loc_bots_ford_cm", loc_bots_ford_cm, 0),
    HK_I("loc_bots_gearprobe", loc_bots_gearprobe, 0),
    HK_B("loc_bots_human_lock", loc_bots_human_lock, 1),
    HK_I("loc_bots_human_m", loc_bots_human_m, 180),
    HK_I("loc_bots_mirror", loc_bots_mirror, 0),
    HK_B("loc_bots_name", loc_bots_name, 1),
    HK_I("loc_bots_nolock", loc_bots_nolock, 0),
    HK_I("loc_bots_player", loc_bots_player, 0),
    HK_I("loc_bots_power_side0", loc_bots_power_side0, -1),
    HK_I("loc_bots_power_side1", loc_bots_power_side1, -1),
    HK_S("loc_bots_probe", loc_bots_probe, NULL),
    HK_I("loc_bots_projdiag", loc_bots_projdiag, 0),
    HK_S("loc_bots_roster", loc_bots_roster, NULL),
    HK_I("loc_bots_scan", loc_bots_scan, 1),
    HK_T("loc_bots_scan_dump", loc_bots_scan_dump, NULL),
    HK_X("loc_bots_seed", loc_bots_seed, 0),
    HK_I("loc_bots_skill", loc_bots_skill, 1),
    HK_I("loc_bots_skill_side1", loc_bots_skill_side1, -1),
    HK_B("loc_bots_tag", loc_bots_tag, 0),
    HK_I("loc_bots_trace", loc_bots_trace, 0),
    HK_I("loc_bots_view", loc_bots_view, 0),
    HK_I("loc_bots_view_slot", loc_bots_view_slot, 0),
    HK_S("loc_bots_vt", loc_bots_vt, NULL),
    HK_I("loc_bots_waterstat", loc_bots_waterstat, 0),
    HK_I("loc_bumpenv", loc_bumpenv, 1),
    HK_B("loc_camp", loc_camp, 1),
    HK_T("loc_camp_bots", loc_camp_bots, NULL),
    HK_B("loc_camp_faction_swap", loc_camp_faction_swap, 1),
    HK_T("loc_camp_host", loc_camp_host, NULL),
    HK_T("loc_camp_id", loc_camp_id, NULL),
    HK_T("loc_camp_spki", loc_camp_spki, NULL),
    HK_I("loc_census_draws", loc_census_draws, 300),
    HK_I("loc_census_from", loc_census_from, 0),
    HK_T("loc_census_ticks", loc_census_ticks, NULL),
    HK_B("loc_chat", loc_chat, 1),
    HK_B("loc_chat_direct", loc_chat_direct, 0),
    HK_B("loc_chat_mission_lobby", loc_chat_mission_lobby, 1),
    HK_B("loc_chat_mission_sn", loc_chat_mission_sn, 0),
    HK_B("loc_chat_mission_team", loc_chat_mission_team, 1),
    HK_T("loc_chat_test", loc_chat_test, NULL),
    HK_I("loc_clip_diag", loc_clip_diag, 0),
    HK_B("loc_col_diag", loc_col_diag, 0),
    HK_B("loc_comm_team_guard", loc_comm_team_guard, 1),
    HK_I("loc_crash_test", loc_crash_test, 0),
    HK_I("loc_crash_test_mode", loc_crash_test_mode, 0),
    HK_RET("loc_cull"),
    HK_RET("loc_dash_relaunch"),
    HK_I("loc_dbg_skip", loc_dbg_skip, 0),
    HK_X("loc_dbg_xp", loc_dbg_xp, 0),
    HK_I("loc_delay_diag", loc_delay_diag, 0),
    HK_I("loc_direct_present", loc_direct_present, 1),
    HK_I("loc_dodge_diag", loc_dodge_diag, 0),
    HK_I("loc_fields", loc_fields, 0),
    HK_RET("loc_fx_zadd"),
    HK_RET("loc_glow"),
    HK_C("loc_gnd_diag", loc_gnd_diag, 0, 2, 0),
    HK_B("loc_gnd_guard", loc_gnd_guard, 1),
    HK_I("loc_gnd_test", loc_gnd_test, 0),
    HK_I("loc_hatch_lights", loc_hatch_lights, 1),
    HK_B("loc_hatch_parentmove", loc_hatch_parentmove, 1),
    HK_I("loc_horp_comp", loc_horp_comp, 1),
    HK_B("loc_host_migration", loc_host_migration, 1),
    HK_S("loc_hostmig_cont_host", loc_hostmig_cont_host, NULL),
    HK_S("loc_hostmig_cont_join", loc_hostmig_cont_join, NULL),
    HK_B("loc_hostmig_mem", loc_hostmig_mem, 1),
    HK_S("loc_hostmig_prog_host", loc_hostmig_prog_host, NULL),
    HK_S("loc_hostmig_prog_join", loc_hostmig_prog_join, NULL),
    HK_B("loc_hostmig_rebuild", loc_hostmig_rebuild, 0),
    HK_B("loc_hostmig_test", loc_hostmig_test, 0),
    HK_I("loc_hud_diag", loc_hud_diag, 0),
    HK_I("loc_hud_predict", loc_hud_predict, 1),
    HK_I("loc_ins_diag", loc_ins_diag, 0),
    HK_RET("loc_insignia_rt"),
    HK_I("loc_interp", loc_interp, 1),
    HK_I("loc_interp_dbg", loc_interp_dbg, 0),
    HK_RET("loc_interp_eyeblind"),
    HK_B("loc_ipv6", loc_ipv6, 1),
    HK_I("loc_lampdiag", loc_lampdiag, 0),
    HK_B("loc_lan", loc_lan, 0),
    HK_T("loc_lan_pass", loc_lan_pass, NULL),
    HK_T("loc_lan_room", loc_lan_room, NULL),
    HK_T("loc_lan_targets", loc_lan_targets, NULL),
    HK_RET("loc_line_bb"),
    HK_RET("loc_lintexel"),
    HK_B("loc_live", loc_live, 0),
    HK_T("loc_lobby", loc_lobby, NULL),
    HK_T("loc_lobby_code", loc_lobby_code, NULL),
    HK_C("loc_lobby_cut", loc_lobby_cut, 0, 3600, 0),
    HK_C("loc_lobby_join_delay", loc_lobby_join_delay, 0, 600000, 0),
    HK_B("loc_lobby_list", loc_lobby_list, 1),
    HK_B("loc_lobby_list_test", loc_lobby_list_test, 0),
    HK_T("loc_lobby_pilot", loc_lobby_pilot, "Pilot"),
    HK_RET("loc_lobby_resume"),
    HK_T("loc_lobby_role", loc_lobby_role, "auto"),
    HK_T("loc_lobby_room", loc_lobby_room, "loc"),
    HK_T("loc_lobby_spki", loc_lobby_spki, NULL),
    HK_T("loc_lobby_vis", loc_lobby_vis, NULL),
    HK_B("loc_lobby_widget", loc_lobby_widget, 1),
    HK_I("loc_lobby_widget_diag", loc_lobby_widget_diag, 0),
    HK_I("loc_lobby_widget_test", loc_lobby_widget_test, 0),
    HK_I("loc_local_aim", loc_local_aim, !SB_EDITION_COMMUNITY || SB_LOC_PLAY),
    HK_I("loc_lookstat", loc_lookstat, 0),
    HK_I("loc_ls_arbiter", loc_ls_arbiter, 1),
    HK_B("loc_ls_calm", loc_ls_calm, 1),
    HK_C("loc_ls_catchup", loc_ls_catchup, 110, 200, 125),
    HK_C("loc_ls_il_settle", loc_ls_il_settle, 0, 90, 60),
    HK_B("loc_ls_instant_look", loc_ls_instant_look, 1),
    HK_S("loc_ls_opts", loc_ls_opts, NULL),
    HK_C("loc_mem_quar", loc_mem_quar, 0, 100000, 300),
    HK_RET("loc_mem_reclaim"),
    HK_B("loc_menu_bg", loc_menu_bg, 1),
    HK_I("loc_menu_diag", loc_menu_diag, 0),
    HK_B("loc_menu_glow", loc_menu_glow, 1),
    HK_RET("loc_menu_hz"),
    HK_B("loc_menu_net_filter", loc_menu_net_filter, 1),
    HK_B("loc_menu_overview", loc_menu_overview, 1),
    HK_T("loc_menu_overview_key", loc_menu_overview_key, "F1"),
    HK_I("loc_menu_overview_test", loc_menu_overview_test, 0),
    HK_RET("loc_mouse"),
    HK_I("loc_mouse_test", loc_mouse_test, 0),
    HK_I("loc_net", loc_net, 1),
    HK_S("loc_net_addr", loc_net_addr, "auto"),
    HK_RET("loc_net_auto"),
    HK_I("loc_net_diag", loc_net_diag, 0),
    HK_I("loc_net_leave_reset", loc_net_leave_reset, 1),
    HK_RET("loc_net_mode"),
    HK_I("loc_net_nodelay", loc_net_nodelay, 1),
    HK_B("loc_net_pairs", loc_net_pairs, 1), /* W788 */
    HK_B("loc_net_panel", loc_net_panel, 1),
    HK_I("loc_net_panel_test", loc_net_panel_test, 0),
    HK_S("loc_net_peers", loc_net_peers, "auto"),
    HK_I("loc_net_pilots_test", loc_net_pilots_test, 0), /* W788 TEST */
    HK_I("loc_net_port", loc_net_port, 1000),
    HK_I("loc_net_rtt", loc_net_rtt, 10),
    HK_B("loc_net_warn", loc_net_warn, 1), /* W726 */
    HK_I("loc_net_warn_test", loc_net_warn_test, 0), /* W726 TEST */
    HK_S("loc_netsim", loc_netsim, NULL),
    HK_RET("loc_nodummy"),
    HK_RET("loc_nv_bloom"),
    HK_RET("loc_own_predict"),
    HK_RET("loc_own_predict_diag"),
    HK_RET("loc_own_predict_max_ms"),
    HK_RET("loc_own_predict_prep"),
    HK_RET("loc_own_predict_ticks"),
    HK_I("loc_pace_diag", loc_pace_diag, 0),
    HK_I("loc_pad_keys", loc_pad_keys, 1),
    HK_RET("loc_pd_spec"),
    HK_I("loc_proj_diag", loc_proj_diag, 0),
    HK_I("loc_psdump", loc_psdump, 0),
    HK_B("loc_punch_legacy", loc_punch_legacy, 0),
    HK_I("loc_raindiag", loc_raindiag, 0),
    HK_B("loc_ray_selftest", loc_ray_selftest, 0),
    HK_RET("loc_rb"),
    HK_RET("loc_rb_delay"),
    HK_RET("loc_rb_fastq"),
    HK_RET("loc_rb_input"),
    HK_RET("loc_rb_opts"),
    HK_RET("loc_rb_smooth"),
    HK_RET("loc_rb_smooth_diag"),
    HK_RET("loc_rb_smooth_max"),
    HK_RET("loc_rb_smooth_ms"),
    HK_RET("loc_rb_smooth_r"),
    HK_RET("loc_rb_spike"),
    HK_RET("loc_rb_test"),
    HK_T("loc_relays", loc_relays, NULL),
    HK_S("loc_replay", loc_replay, NULL),
    HK_I("loc_replay_ctrl_test", loc_replay_ctrl_test, 0),
    HK_B("loc_replay_help", loc_replay_help, 1),
    HK_S("loc_replay_tick", loc_replay_tick, NULL),
    HK_I("loc_replay_ticklen", loc_replay_ticklen, 0),
    HK_I("loc_ret_diag", loc_ret_diag, 0),
    HK_RET("loc_ret_fix"),
    HK_RET("loc_ret_mark"),
    HK_B("loc_route", loc_route, 1),
    HK_S("loc_route_sim", loc_route_sim, NULL),
    HK_I("loc_rtuv", loc_rtuv, 1),
    HK_B("loc_rule_clipdump_block", loc_rule_clipdump_block, 1),
    HK_RET("loc_save_alt"),
    HK_I("loc_save_selftest", loc_save_selftest, 0),
    HK_I("loc_sblook", loc_sblook, 0),
    HK_I("loc_sblook_bloom", loc_sblook_bloom, 150),
    HK_I("loc_sblook_mask", loc_sblook_mask, 7),
    HK_RET("loc_shading"),
    HK_I("loc_shadow_bias_test", loc_shadow_bias_test, 0),
    HK_RET("loc_shadow_border"),
    HK_RET("loc_shadow_dedupe"),
    HK_I("loc_shadow_diag", loc_shadow_diag, 0),
    HK_I("loc_shadow_dump", loc_shadow_dump, 0),
    HK_I("loc_shadow_dump_n", loc_shadow_dump_n, 0),
    HK_I("loc_shadow_dup_test", loc_shadow_dup_test, 0),
    HK_RET("loc_shadow_eyeclip"), /* W742: in der einen Augenebenen-Regel aufgegangen */
    HK_I("loc_shadow_sel", loc_shadow_sel, 3),
    HK_I("loc_shadow_trace", loc_shadow_trace, 0),
    HK_RET("loc_short3"),
    HK_I("loc_shot_tick_every", loc_shot_tick_every, 0),
    HK_I("loc_shot_tick_from", loc_shot_tick_from, 0),
    HK_B("loc_slowpc_warn", loc_slowpc_warn, 1), /* W859 SLOW-PC (#259) */
    HK_RET("loc_smooth_opp"),
    HK_RET("loc_smooth_opp_max"),
    HK_RET("loc_smooth_opp_vis"),
    HK_B("loc_snchat", loc_snchat, 1),
    HK_T("loc_snchat_test", loc_snchat_test, NULL),
    HK_RET("loc_sndloop_diag"),
    HK_RET("loc_sndloop_fix"),
    HK_RET("loc_sndloop_grace"),
    HK_B("loc_solo_start", loc_solo_start, 0),
    HK_S("loc_steps", loc_steps, NULL),
    HK_RET("loc_swznorm"),
    HK_I("loc_sync", loc_sync, 0),
    HK_I("loc_sync_every", loc_sync_every, 150),
    HK_B("loc_test_capture_bot", loc_test_capture_bot, 0),
    HK_B("loc_test_item_drop", loc_test_item_drop, 0),
    HK_C("loc_test_mission_s", loc_test_mission_s, 0, 3600, 0),
    HK_S("loc_test_netcut", loc_test_netcut, NULL),
    HK_I("loc_test_open_refuse", loc_test_open_refuse, 0),
    HK_I("loc_texdump_from", loc_texdump_from, 0),
    HK_X("loc_texdump_xp", loc_texdump_xp, 0),
    HK_I("loc_texfilt", loc_texfilt, 3),
    HK_I("loc_texfilt_gate", loc_texfilt_gate, 0),
    HK_RET("loc_text_cache"),
    HK_RET("loc_text_clear"),
    HK_I("loc_thr_diag", loc_thr_diag, 0),
    HK_T("loc_transport", loc_transport, "tcp"),
    HK_I("loc_transport_gap", loc_transport_gap, 15),
    HK_I("loc_transport_hold", loc_transport_hold, 0),
    HK_I("loc_transport_nodirect", loc_transport_nodirect, 0),
    HK_I("loc_transport_open_hold", loc_transport_open_hold, 3000),
    HK_I("loc_transport_open_hold_start", loc_transport_open_hold_start, 10000),
    HK_T("loc_transport_peers", loc_transport_peers, NULL),
    HK_I("loc_transport_port", loc_transport_port, 0),
    HK_I("loc_transport_proxy", loc_transport_proxy, 21000),
    HK_I("loc_transport_qos", loc_transport_qos, 100),
    HK_I("loc_transport_red", loc_transport_red, 0),
    HK_RET("loc_tree_fix"),
    HK_I("loc_trs_diag", loc_trs_diag, 0),
    HK_X("loc_trs_tex", loc_trs_tex, 0),
    HK_RET("loc_ui2d"),
    HK_RET("loc_ui2d_bbtex"),
    HK_RET("loc_ui2d_xform"),
    HK_I("loc_ui_diag", loc_ui_diag, 0),
    HK_RET("loc_vdata_s"),
    HK_I("loc_view_perframe", loc_view_perframe, 1),
    HK_C("loc_vis_diag", loc_vis_diag, 0, 3, 0),
    HK_B("loc_vis_guard", loc_vis_guard, 1),
    HK_RET("loc_vismap"),
    HK_I("loc_visq", loc_visq, 0),
    HK_I("loc_vpf_test", loc_vpf_test, 0),
    HK_I("loc_vpf_test_tick", loc_vpf_test_tick, 0),
    HK_RET("loc_vpreset"),
    HK_I("loc_vq_cache", loc_vq_cache, 1),
    HK_RET("loc_vsod0"),
    HK_I("loc_wma", loc_wma, 1),
    HK_I("loc_wma_demo", loc_wma_demo, 0),
    HK_I("loc_wma_fail_test", loc_wma_fail_test, 0),
    HK_B("loc_wpreset", loc_wpreset, 0),
    HK_B("loc_wpreset_colors", loc_wpreset_colors, 0),
    HK_S("loc_wpreset_colors_file", loc_wpreset_colors_file, NULL),
    HK_S("loc_wpreset_file", loc_wpreset_file, NULL),
    HK_C("loc_wsel_diag", loc_wsel_diag, 0, 2, 0),
    HK_B("loc_wsel_guard", loc_wsel_guard, 1),
    HK_I("loc_xact_rpc", loc_xact_rpc, 1),
    HK_I("loc_xb_prio", loc_xb_prio, 1),
    HK_C("loc_xnaddr_wait_ms", loc_xnaddr_wait_ms, 0, 15000, 6000),
    HK_I("loc_yield_sleep", loc_yield_sleep, 0),
    HK_RET("loc_zcache_alt"),
    HK_RET("loc_zenable"),
    HK_I("loc_zft_diag", loc_zft_diag, 0),
    HK_I("m3d_census", m3d_census, 0),
    HK_I("m3d_census_gate", m3d_census_gate, 0),
    HK_I("m3d_census_skip", m3d_census_skip, 0),
    HK_I("m3d_vs_mvp", m3d_vs_mvp, 1),
    HK_S("media_root", media_root, SB_DEFAULT_MEDIA_ROOT),
    HK_RET("mem_wc_strip"),
    HK_I("memreg_diag", memreg_diag, 0),
    HK_RET("memreg_keep"),
    HK_I("memscan_every", memscan_every, 0),
    HK_I("menu_pause", menu_pause, 1),
    HK_T("menu_peek_key", menu_peek_key, "H"),
    HK_I("mfx_ab", mfx_ab, 0),
    HK_I("mfx_diag", mfx_diag, 0),
    HK_I("mfx_shots", mfx_shots, 0),
    HK_I("mission_autostart_shots", mission_autostart_shots, 0),
    HK_I("mission_autostart_steps", mission_autostart_steps, 0),
    HK_T("mission_nav_name", mission_nav_name, NULL),
    HK_I("mission_skip_intro", mission_skip_intro, 0),
    HK_RET("mon_color_default"),
    HK_RET("mon_dummy_nodepth"),
    HK_I("monitor_fx", monitor_fx, 1),
    HK_C("monitor_glass", monitor_glass, 0, 100, 0),
    HK_I("monitor_glitch", monitor_glitch, 100),
    HK_I("monitor_grain", monitor_grain, 100),
    HK_C("monitor_grain_clock", monitor_grain_clock, 0, 1, 0), /* W683 GRAIN-CLOCK (render_interp_grain.h IP_GRAIN_CLOCK_*) */
    HK_B("monitor_sharp", monitor_sharp, 0), /* W676 MONQ-SHARP */
    HK_I("monitor_view_diag", monitor_view_diag, 0),
    HK_I("mouse_aim", mouse_aim, 1),
    HK_I("mouse_buttons", mouse_buttons, 1),
    HK_I("mouse_capture", mouse_capture, 0),
    HK_B("mouse_capture_outside_mission", mouse_capture_outside_mission, 0),
    HK_I("mouse_invert_x", mouse_invert_x, 0),
    HK_I("mouse_invert_y", mouse_invert_y, 0),
    HK_I("mouse_sens", mouse_sens, 4),
    HK_I("mouse_sight", mouse_sight, 0),
    HK_I("movie_skip", movie_skip, 0),
    HK_I("movie_skip_delay", movie_skip_delay, 0),
    HK_I("net_hud", net_hud, 0),
    HK_I("net_hud_pos", net_hud_pos, 1),
    HK_C("notify_level", notify_level, 0, 2, 2), /* W787 NOTIFY (#226): 0 aus, 1 nur Warnungen/Probleme, 2 alle */
    HK_I("notify_test", notify_test, 0), /* W787 TEST */
    HK_I("ntsc_u", ntsc_u, 1),
    HK_RET("nullcall_diag"),
    HK_I("orig_hint", orig_hint, 0),
    HK_T("orig_key", orig_key, "SHIFT+F8"),
    HK_I("orig_once", orig_once, 0),
    HK_I("outwrite", outwrite, 0),
    HK_I("outwrite_frame", outwrite_frame, 80000),
    HK_I("overlay", overlay, 1),
    HK_S("overlay_save_path", overlay_save_path, NULL),
    HK_B("overlay_sfx", overlay_sfx, 1),
    HK_S("overlay_test", overlay_test, NULL),
    HK_S("overlay_test_child", overlay_test_child, NULL),
    HK_RET("p2_ztest"),
    HK_I("p2rt_skip", p2rt_skip, 0),
    HK_I("p2z_diag", p2z_diag, 0),
    HK_I("pace_log", pace_log, 0),
    HK_I("pace_vsync", pace_vsync, 1),
    HK_I("pack_fx", pack_fx, 1),
    HK_S("pack_list", pack_list, "packs/packs.json"),
    HK_I("pack_loader", pack_loader, 1),
    HK_I("pack_texfilt", pack_texfilt, 1),
    HK_I("pad_arb_dead", pad_arb_dead, 8),
    HK_RET("pad_axis_arb"),
    HK_I("pad_mouse_off", pad_mouse_off, 0),
    HK_I("pad_mouse_wake", pad_mouse_wake, 3),
    HK_I("pad_replay_gate", pad_replay_gate, 0),
    HK_I("pause_diag", pause_diag, 0),
    HK_I("pause_live", pause_live, 1),
    HK_I("pause_net", pause_net, 1),
    HK_I("pd_diag", pd_diag, 0),
    HK_I("pd_diag_ms", pd_diag_ms, 0),
    HK_I("pd_gpu_wait", pd_gpu_wait, 50),
    HK_I("pd_gw_nopri", pd_gw_nopri, 1),
    HK_IGN("per_call"),
    HK_I("perf_blk", perf_blk, 0),
    HK_I("perf_gpass", perf_gpass, 0),
    HK_I("perf_gsplit", perf_gsplit, 0),
    HK_I("perf_hud", perf_hud, 0),
    HK_T("perf_hud_key", perf_hud_key, "F2"),
    HK_I("perf_hud_pos", perf_hud_pos, 0),
    HK_I("perf_log", perf_log, 0),
    HK_I("perf_prof", perf_prof, 0),
    HK_I("perf_prof_follow", perf_prof_follow, 0),
    HK_I("perf_prof_heavy", perf_prof_heavy, 0),
    HK_I("perf_prof_stack", perf_prof_stack, 0),
    HK_I("perf_spike_ms", perf_spike_ms, 0),
    HK_I("perf_trace", perf_trace, 0),
    HK_I("pf_every", pf_every, 0),
    HK_I("pf_from", pf_from, 0),
    HK_I("pf_max", pf_max, 1),
    HK_I("pf_mode", pf_mode, 0),
    HK_I("pf_ring", pf_ring, 0),
    HK_I("photo_aa", photo_aa, 2),
    HK_I("photo_aspect", photo_aspect, 2),
    HK_I("photo_cam_dist", photo_cam_dist, 4),
    HK_I("photo_cam_pitch", photo_cam_pitch, 25),
    HK_I("photo_cam_yaw", photo_cam_yaw, 35),
    HK_I("photo_cine_diag", photo_cine_diag, 0),
    HK_I("photo_cine_self", photo_cine_self, 40),
    HK_I("photo_diag", photo_diag, 0),
    HK_T("photo_dir", photo_dir, NULL),
    HK_B("photo_fx", photo_fx, 1),
    HK_B("photo_hud", photo_hud, 1),
    HK_I("photo_mode", photo_mode, 1),
    HK_I("photo_rt_fail_test", photo_rt_fail_test, 0),
    HK_I("photo_rt_max", photo_rt_max, 8192),
    HK_I("photo_scale", photo_scale, 1),
    HK_B("photo_test_ref", photo_test_ref, 0),
    HK_I("photo_view", photo_view, 0),
    HK_RET("phys_exact"),
    HK_I("poll_census", poll_census, 0),
    HK_RET("post_sanitize"),
    HK_I("postfx", postfx, 0),
    HK_I("present_core", present_core, -1),
    HK_I("present_decouple", present_decouple, 1),
    HK_I("present_interval", present_interval, 0),
    HK_I("proj_diag", proj_diag, 0),
    HK_RET("ps_mul_c0"),
    HK_RET("ps_texmode"),
    HK_I("psconst_ab", psconst_ab, 0),
    HK_RET("psconst_store"),
    HK_I("remaster", remaster, 0),
    HK_S("remaster_dir", remaster_dir, NULL),
    HK_I("render_thread", render_thread, 1),
    HK_I("render_thread_core", render_thread_core, -1),
    HK_RET("render_thread_emul"),
    HK_T("replay", replay, NULL),
    HK_T("replay_autoplay", replay_autoplay, NULL),
    HK_I("replay_autoplay_shots", replay_autoplay_shots, 0),
    HK_I("replay_camera", replay_camera, -1),
    HK_I("replay_dof", replay_dof, 0),
    HK_I("replay_dof_focus", replay_dof_focus, 30),
    HK_I("replay_dof_strength", replay_dof_strength, 50),
    HK_I("replay_freecam", replay_freecam, 0),
    HK_I("replay_freecam_damp", replay_freecam_damp, 300),
    HK_I("replay_freecam_fov_max", replay_freecam_fov_max, 100),
    HK_I("replay_freecam_fov_min", replay_freecam_fov_min, 10),
    HK_I("replay_freecam_mouse", replay_freecam_mouse, 100),
    HK_I("replay_freecam_speed", replay_freecam_speed, 12),
    HK_I("replay_freecam_test", replay_freecam_test, 0),
    HK_I("replay_freecam_turn", replay_freecam_turn, 60),
    HK_I("replay_label", replay_label, 1),
    HK_I("replay_logo", replay_logo, 1),
    HK_I("replay_mouse_exit", replay_mouse_exit, 0),
    HK_T("replay_steps", replay_steps, NULL),
    HK_I("res_refcount", res_refcount, 1),
    HK_I("resume_yield_ms", resume_yield_ms, 2),
    HK_RET("rhw_fbclip"),
    HK_I("rq_diag", rq_diag, 0),
    HK_I("rq_every", rq_every, 3000),
    HK_I("rq_perf", rq_perf, 0),
    HK_I("rs_colormask", rs_colormask, 1),
    HK_RET("rs_stencil"),
    HK_I("rt_delay", rt_delay, 0),
    HK_I("rt_fps_limit", rt_fps_limit, 0),
    HK_I("rt_from_film", rt_from_film, 0),
    HK_I("rt_from_mission", rt_from_mission, 0),
    HK_RET("rt_hazard_unbind"),
    HK_I("rt_init_clear", rt_init_clear, 1),
    HK_I("rt_interp_fps", rt_interp_fps, 0),
    HK_I("rt_mission_any", rt_mission_any, 0),
    HK_I("rt_scale_dyn", rt_scale_dyn, 0),
    HK_I("rt_scale_dyn_hi", rt_scale_dyn_hi, 70),
    HK_I("rt_scale_dyn_keep", rt_scale_dyn_keep, 0),
    HK_I("rt_scale_dyn_lo", rt_scale_dyn_lo, 45),
    HK_I("rt_scale_dyn_min", rt_scale_dyn_min, 2),
    HK_I("rt_scale_min", rt_scale_min, 256),
    HK_RET("rt_vp_clip"),
    HK_I("rtt", rtt, 1),
    HK_I("rtt_dump", rtt_dump, 0),
    HK_RET("rtt_lock_stale"),
    HK_I("rtt_lookup_filter", rtt_lookup_filter, 1),
    HK_I("rtt_rb_cpu_ofs", rtt_rb_cpu_ofs, 0),
    HK_I("rtt_rb_diag", rtt_rb_diag, 0),
    HK_I("rtt_rb_sync", rtt_rb_sync, 2),
    HK_I("rtt_readback", rtt_readback, 1),
    HK_RET("rtt_selfclip"),
    HK_RET("rtt_selfcopy"),
    HK_RET("rtt_selfcopy_seq"),
    HK_RET("rtt_stale"),
    HK_I("safe_suspend", safe_suspend, 1),
    HK_I("safe_suspend_sync", safe_suspend_sync, 2),
    HK_I("save_check", save_check, 1),
    HK_RET("save_delete_fix"),
    HK_I("save_delete_selftest", save_delete_selftest, 0),
    HK_I("save_lock", save_lock, 0),
    HK_I("savelock_selftest", savelock_selftest, 0),
    HK_B("sb_allied_squads", sb_allied_squads, 1),
    HK_I("sb_ally_diag", sb_ally_diag, 0),
    HK_B("sb_quickstart", sb_quickstart, 0),
    HK_I("sbar_diag", sbar_diag, 0),
    HK_X("sbar_skip_xp", sbar_skip_xp, 0),
    HK_I("sbc_arb_dead", sbc_arb_dead, 8),
    HK_RET("sbc_axis_arb"),
    HK_I("sbc_axis_dead", sbc_axis_dead, 6),
    HK_I("sbc_cal", sbc_autocal, 1),
    HK_S("sbc_fixture", sbc_fixture, NULL),
    HK_C("sbc_gap_hold", sbc_gap_hold, 0, 10000, 2000),
    HK_RET("sbc_momentary"),
    HK_I("sbc_mouse_buttons", sbc_mouse_buttons, 1),
    HK_I("sbc_mouse_off", sbc_mouse_off, 1),
    HK_I("sbc_mouse_wake", sbc_mouse_wake, 3),
    HK_I("sbc_pedal_dead", sbc_pedal_dead, 16),
    HK_I("sbc_usb", sbc_usb, 0),
    HK_C("sbfx_ab", sbfx_ab, 0, 2, 0),
    HK_T("screen", screen, NULL),
    HK_I("screenshot_every", screenshot_every, 0),
    HK_I("screenshot_frame", screenshot_frame, 0),
    HK_I("screenshot_jpg", screenshot_jpg, 1),
    HK_I("screenshot_max", screenshot_max, 400),
    HK_I("seam_diag", seam_diag, 0),
    HK_RET("seek_cache"),
    HK_I("shade_ab", shade_ab, 0),
    HK_I("shade_cache", shade_cache, 1),
    HK_I("shade_cfix", shade_cfix, 1),
    HK_I("shade_dbg", shade_dbg, 0),
    HK_I("shade_fast_first", shade_fast_first, 1),
    HK_I("shade_fast_level", shade_fast_level, 0),
    HK_I("shade_gpuvb", shade_gpuvb, 1),
    HK_RET("shade_live_reset"),
    HK_I("shade_mask", shade_mask, 31),
    HK_RET("shade_mfx"),
    HK_I("shade_par_compile", shade_par_compile, 1),
    HK_I("shade_pbconst", shade_pbconst, 0),
    HK_B("shade_prewarm", shade_prewarm, 1),
    HK_I("shade_psconst", shade_psconst, 1),
    HK_I("shade_scope", shade_scope, 0),
    HK_I("shade_shadow", shade_shadow, 0),
    HK_RET("shade_texskip"),
    HK_I("shader_nan_mark", shader_nan_mark, 0),
    HK_I("shading", shading, 1),
    HK_I("shadow_ab", shadow_ab, 0),
    HK_I("shadow_diag", shadow_diag, 0),
    HK_I("shadow_soft", shadow_soft, 0),
    HK_I("shadow_sun", shadow_sun, -1),
    HK_I("shfx_ab", shfx_ab, 0),
    HK_I("shfx_diag", shfx_diag, 0),
    HK_I("shfx_flash_diag", shfx_flash_diag, 0),
    HK_I("shfx_flash_gain", shfx_flash_gain, 150),
    HK_I("shfx_gpu_diag", shfx_gpu_diag, 0),
    HK_I("shfx_loc_lc", shfx_loc_lc, 130),
    HK_I("shfx_loc_th", shfx_loc_th, 60),
    HK_S("shfx_var", shfx_var, NULL),
    HK_RET("short2_raw"),
    HK_I("shot_mission", shot_mission, 0),
    HK_I("specmat_diag", specmat_diag, 0),
    HK_B("speed_guard", speed_guard, 1),
    HK_I("speed_test_qpc", speed_test_qpc, 0),
    HK_I("ssao", ssao, 0),
    HK_I("ssao_view", ssao_view, 0),
    HK_T("stage_ab", stage_ab, NULL),
    HK_T("stage_dir", stage_dir, NULL),
    HK_RET("stall_loadpause"),
    HK_I("startseq_shots", startseq_shots, 0),
    HK_I("startup_diag", startup_diag, 0),
    HK_I("state_diag", state_diag, 0),
    HK_I("state_every", state_every, 1000),
    HK_C("sun_azim", sun_azim, -180, 180, 0),
    HK_C("sun_elev", sun_elev, 50, 150, 100),
    HK_B("swap_flip", swap_flip, 0),
    HK_I("swap_match_unlock", swap_match_unlock, 1),
    HK_I("syscall_trace", syscall_trace, 0),
    HK_X("test_cpu_mask", test_cpu_mask, 0),
    HK_I("test_god", test_god, 0),
    HK_I("test_render_slow_ms", test_render_slow_ms, 0),
    HK_I("test_tick_slow_ms", test_tick_slow_ms, 0), /* W859 TEST */
    HK_I("tex_addr", tex_addr, 0),
    HK_RET("tex_cache_lru"),
    HK_I("tex_cache_max", tex_cache_max, 2048),
    HK_I("tex_dump", tex_dump, 0),
    HK_S("tex_dump_dir", tex_dump_dir, NULL),
    HK_I("tex_evict", tex_evict, 1),
    HK_RET("tex_fmt_first"),
    HK_RET("tex_hash_fast"),
    HK_RET("tex_hdr_check"),
    HK_RET("tex_hud_guard"),
    HK_RET("tex_inline_data"),
    HK_RET("tex_lock_guard"),
    HK_RET("tex_lockwatch"),
    HK_I("tex_lw_drop_test", tex_lw_drop_test, 0),
    HK_RET("tex_mips"),
    HK_I("tex_missing_mark", tex_missing_mark, 0),
    HK_RET("tex_reuse_inval"),
    HK_I("tex_size_header", tex_size_header, 1),
    HK_I("tex_swz06", tex_swz06, 1),
    HK_RET("tex_throttle_retry"),
    HK_I("tex_up_budget", tex_up_budget, 12),
    HK_I("tex_upload_guard", tex_upload_guard, 1),
    HK_I("thread_priorities", thread_priorities, 1),
    HK_I("toggle_assist", toggle_assist, 1),
    HK_RET("toggle_dev_hold"),
    HK_B("toggle_test", toggle_test, 0),
    HK_RET("tsc_freq"),
    HK_I("turbo_until_frame", turbo_until_frame, 0),
    HK_I("turbo_until_mode", turbo_until_mode, 0),
    HK_RET("ui_thread"),
    HK_I("ultrawide", rem_ultrawide, 0),
    HK_IGN("update_check"),
    HK_I("vblank_hz", vblank_hz, 60),
    HK_I("vblank_qpc", vblank_qpc, 1),
    HK_RET("veh_oob_cmp"),
    HK_I("version_check", version_check, 1),
    HK_I("video_audio", video_audio, 1),
    HK_T("video_export", video_export, NULL),
    HK_I("video_fps", video_fps, 30),
    HK_U("video_height", video_height, 1080),
    HK_I("video_hw", video_hw, 1),
    HK_I("video_interp", video_interp, 1),
    HK_I("video_kbps", video_kbps, 0),
    HK_U("video_width", video_width, 1920),
    HK_T("view_ab", view_ab, NULL),
    HK_C("view_dist", view_dist, 100, 200, 100),
    HK_C("view_map_force", view_map_force, 0, 2, 0),
    HK_I("vis_diag", vis_diag, 0),
    HK_I("vis_query", vis_query, 1),
    HK_I("vis_query_all", vis_query_all, 2),
    HK_I("vis_query_async", vis_query_async, 1),
    HK_RET("vis_query_fresh"),
    HK_RET("vis_query_live"),
    HK_I("vis_zfar", vis_zfar, 1),
    HK_RET("vis_ztest"),
    HK_I("vr_canvas", vr_canvas, 1),
    HK_I("vr_canvas_dist", vr_canvas_dist, 2500),
    HK_I("vr_canvas_size", vr_canvas_size, 1500),
    HK_I("vr_diag", vr_diag, 0),
    HK_I("vr_diag_skip", vr_diag_skip, 0),
    HK_I("vr_due_ahead", vr_due_ahead, 0),
    HK_I("vr_enable", vr_enable, 0),
    HK_I("vr_fov", vr_fov, 0),
    HK_I("vr_frame_log", vr_frame_log, 0),
    HK_I("vr_hud_dist", vr_hud_dist, 1000),
    HK_I("vr_hud_pitch", vr_hud_pitch, 19),
    HK_I("vr_hud_size", vr_hud_size, 340),
    HK_I("vr_hud_yaw", vr_hud_yaw, 26),
    HK_I("vr_idle_unfocused", vr_idle_unfocused, 1),
    HK_I("vr_inst_depth", vr_inst_depth, 1),
    HK_I("vr_ipd", vr_ipd, 640),
    HK_I("vr_menu", vr_menu, 1),
    HK_I("vr_menu_dim", vr_menu_dim, 35),
    HK_I("vr_menu_dist", vr_menu_dist, 1750),
    HK_I("vr_menu_px", vr_menu_px, 1620),
    HK_I("vr_menu_shots", vr_menu_shots, 0),
    HK_I("vr_menu_size", vr_menu_size, 1800),
    HK_I("vr_mirror", vr_mirror, 1),
    HK_I("vr_mirror_res", vr_mirror_res, 100),
    HK_I("vr_monitor_depth", vr_monitor_depth, 0),
    HK_I("vr_pose_shots", vr_pose_shots, 0),
    HK_T("vr_preview", vr_preview, "sbs"),
    HK_I("vr_preview_clean", vr_preview_clean, 0),
    HK_T("vr_recenter_key", vr_recenter_key, "F8"),
    HK_I("vr_recenter_start", vr_recenter_start, 1),
    HK_I("vr_refresh_hz", vr_refresh_hz, 0),
    HK_I("vr_relief", vr_relief, 150),
    HK_I("vr_render_scale", vr_render_scale, 80),
    HK_I("vr_rt_scale", vr_rt_scale, 2),
    HK_T("vr_runtime_json", vr_runtime_json, NULL),
    HK_I("vr_seat_forward", vr_seat_forward, 300),
    HK_I("vr_seat_height", vr_seat_height, 0),
    HK_I("vr_shading", vr_shading, 1),
    HK_I("vr_shell", vr_shell, 1),
    HK_I("vr_shell_diag", vr_shell_diag, 0),
    HK_I("vr_shots", vr_shots, 0),
    HK_T("vr_sim", vr_sim, "keys"),
    HK_I("vr_vignette", vr_vignette, 80),
    HK_I("vr_world_depth", vr_world_depth, 1),
    HK_I("vr_world_scale", vr_world_scale, 100),
    HK_I("vr_world_tick", vr_world_tick, 1),
    HK_I("vsconst_mirror", vsconst_mirror, 1),
    HK_RET("vsh_color"),
    HK_I("vsh_dump", vsh_dump, 0),
    HK_RET("vsh_emul"),
    HK_I("warm_diag", warm_diag, 0),
    HK_I("warm_diag_ms", warm_diag_ms, 0),
    HK_I("warm_gpu", warm_gpu, 16),
    HK_I("warm_gpu_delay", warm_gpu_delay, 100),
    HK_I("warm_gpu_mem", warm_gpu_mem, 2),
    HK_I("warm_gpu_pct", warm_gpu_pct, 85),
    HK_I("warm_gpu_soft", warm_gpu_soft, 1),
    HK_I("warm_shaders", warm_shaders, 1),
    HK_I("warm_vb", warm_vb, 0),
    HK_I("warm_vbpre", warm_vbpre, 1),
    HK_T("watch", watch, NULL),
    HK_I("watermark", watermark, 0),
    HK_I("watermark_media", watermark_media, 1),
    HK_U("width", width, 2560),
    HK_I("win_resize", win_resize, 1),
    HK_I("window_hidden", window_hidden, 0),
    HK_I("window_mode", window_mode, 0),
    HK_I("winmode_alt_every", winmode_alt_every, 0),
    HK_I("winmode_alt_from", winmode_alt_from, 0),
    HK_I("winmode_alt_max", winmode_alt_max, 8),
    HK_I("winmode_test", winmode_test, 0),
    HK_C("world_ao", world_ao, 0, 200, 0),
    HK_I("world_contrast", world_contrast, 100),
    HK_C("world_detail", world_detail, 0, 200, 0),
    HK_I("world_exposure", world_exposure, 100),
    HK_C("world_focus", world_focus, 0, 200, 100),
    HK_I("world_fog", world_fog, 100),
    HK_I("world_gamma", world_gamma, 100),
    HK_C("world_hfog", world_hfog, 0, 200, 0),
    HK_C("world_rays", world_rays, 0, 200, 0),
    HK_I("world_sharpen", world_sharpen, 0),
    HK_I("wv_diag", wv_diag, 0),
    HK_S("xbe_path", xbe_path, SB_DEFAULT_XBE_PATH),
    HK_I("xbox_blend", xbox_blend, 1),
    HK_I("xbox_transform", xbox_transform, 1),
    HK_I("xlaunch_replay", xlaunch_replay, 0),
    HK_I("xlaunch_self", xlaunch_self, 1),
};
#define HCFG_NKEYS (sizeof g_cfg_keys / sizeof g_cfg_keys[0])

static int hcfg_key_cmp(const void *a, const void *b)
{
    return strcmp((const char *)a, ((const hcfg_key_t *)b)->key);
}

static const hcfg_key_t *hcfg_key_find(const char *k)
{
    return (const hcfg_key_t *)bsearch(k, g_cfg_keys, HCFG_NKEYS, sizeof g_cfg_keys[0], hcfg_key_cmp);
}

static void hcfg_key_set(const hcfg_key_t *e, const char *v)
{
    char *p = (char *)&g_cfg + e->off;
    int x;
    switch (e->type) {
    case HK_INT: *(int *)p = atoi(v); break;
    case HK_BOOL: *(int *)p = atoi(v) ? 1 : 0; break;
    case HK_CLAMP: x = atoi(v); *(int *)p = x < e->lo ? e->lo : x > e->hi ? e->hi : x; break;
    case HK_UINT: *(unsigned *)p = (unsigned)atoi(v); break;
    case HK_HEX: *(unsigned *)p = (unsigned)strtoul(v, NULL, 0); break;
    case HK_STR: strcpy_s(p, e->size, v); break;
    case HK_STRT: strncpy_s(p, e->size, v, _TRUNCATE); break;
    default: break; /* HK_IGNORE, HK_RETIRED */
    }
}

/* Standardwerte der Tabelle (nach dem memset in hcfg_defaults) */
static void hcfg_key_defaults(void)
{
    size_t i;
    for (i = 0; i < HCFG_NKEYS; i++) {
        const hcfg_key_t *e = &g_cfg_keys[i];
        char *p = (char *)&g_cfg + e->off;
        if (e->type == HK_STR || e->type == HK_STRT) {
            if (e->sdef) { strcpy_s(p, e->size, e->sdef); }
        } else if (e->def && e->type <= HK_HEX) {
            *(int *)p = e->def;
        }
    }
}

void hcfg_defaults(void)
{
    memset(&g_cfg, 0, sizeof g_cfg);
    hcfg_key_defaults(); /* W637: Standardwerte aus der Tabelle g_cfg_keys */
    /* Standardwerte der Schluessel mit eigener Wertlogik (set_key_special) */
    g_cfg.volume_master = g_cfg.volume_music = g_cfg.volume_sfx = g_cfg.volume_voice = 100; /* W303 AUDIO-VOLUME */
    g_cfg.frame_pacing = 1; /* W468: Monitor-Raster (SB Fenster/randlos, ganzzahliges Verhaeltnis) */
    g_cfg.grain_gif_size = SB_GGIF_SIZE_DEF; /* W871: 540 = <= 960x540 wie W756; W886: Regel sb_ggif_opts.h */
    g_cfg.grain_gif_secs = SB_GGIF_SECS_DEF; /* W871: 1 s (20 Bilder/s) */
    g_cfg.loc_stall_hold = 60; /* W519 STALLHOLD (#122): Stillstand im Spielstrom bis 60 s halten (Nachweis W519) */
    g_cfg.loc_play_mode = 1;      /* W440 LOC-LOBBY-MODES: eigene Lobbys Sim (Nutzerentscheid 23.11.) */
    g_cfg.rt_scale = 1; /* W88 RENDER-RES: 1 = Xbox-Groesse (alt), 0 = auto, 2..4 = Faktor */
    g_cfg.interp_fps = 120; /* W73 FPS-INTERP-2: Spieler-Standard 120 Bilder/s in der Mission (Tests: run_once.ps1 setzt 0) */
    g_cfg.interp_maxjump = 0.5f;
    g_cfg.hd_scale = 4;
    strcpy_s(g_cfg.feedback_repo, sizeof g_cfg.feedback_repo, SB_FEEDBACK_REPO_DEFAULT); /* W188 */
    strcpy_s(g_cfg.lang, sizeof g_cfg.lang, "en"); /* W142: [ui] lang */
    g_cfg.vr_preset = 2;
    g_cfg.view_skyfix = 1; /* W595: Himmelskuppel mitskalieren (nur bei Sichtweite > 100 %) */
    g_cfg.aa_msaa_scope = 3; g_cfg.aa_ss = 100; /* W592 EDGE-AA */
    g_cfg.slide_assist = 8;     /* W380 LOC-DODGE: Ausweich-Hilfe, Polls (0 = aus, Original-Tastenverhalten) */
    g_cfg.aim_assist_edge = 80;
    g_cfg.stick_aim_sens = 4;
    strcpy_s(g_cfg.input_profile, sizeof g_cfg.input_profile, "default_full"); /* W636: Standardprofil */
    g_cfg.mission_autostart = -1; /* W272 ALPHA-TEST */
    g_cfg.mission_vt = -1;
    g_cfg.mission_difficulty = -1;
    g_cfg.game_tick = 30; /* W234 PAL50: Standard 30 Ticks/s */
}

/* Schluessel mit eigener Wertlogik (Textwerte, mehrere Felder, Rueckmeldungen, Praefixe), Reihenfolge wie
 * bisher. Flache if-Folge (keine else-if-Kette, kein C1026). 1 = behandelt. */
static int set_key_special(const char *k, const char *v)
{
    if (strcmp(k, "tex_aniso") == 0) {
        int x = atoi(v);
        g_cfg.tex_aniso = x <= 1 ? 0 : x >= 16 ? 16 : x >= 8 ? 8 : x >= 4 ? 4 : 2;
        return 1;
    }
    if (strcmp(k, "shadow_hq") == 0) {
        int x = atoi(v);
        g_cfg.shadow_hq = x <= 0 ? 0 : 1;
        return 1;
    }
    if (strcmp(k, "view_fog") == 0) {
        int x = atoi(v);
        g_cfg.view_fog = x <= 0 ? 0 : x < 30 ? 30 : x > 200 ? 200 : x;
        return 1;
    }
    if (strcmp(k, "view_census") == 0) {
        int x = atoi(v);
        g_cfg.view_census = x ? 1 : 0;
        return 1;
    }
    if (strcmp(k, "view_skyfix") == 0) {
        int x = atoi(v);
        g_cfg.view_skyfix = x ? 1 : 0;
        return 1;
    }
    if (strcmp(k, "bh_diag") == 0) {
        g_cfg.bh_diag = atoi(v) < 0 ? 0 : atoi(v);
        return 1;
    }
    if (strcmp(k, "frame_pacing") == 0) {
        if (_stricmp(v, "timer") == 0) { g_cfg.frame_pacing = 0; }
        else if (_stricmp(v, "monitor") == 0) { g_cfg.frame_pacing = 1; }
        else if (_stricmp(v, "vrr") == 0) { g_cfg.frame_pacing = 2; }
        else { int n = atoi(v); g_cfg.frame_pacing = n < 0 ? 0 : (n > 2 ? 2 : n); }
        return 1;
    }
    if (strcmp(k, "pace_sim_hz") == 0) {
        g_cfg.pace_sim_mhz = (int)(atof(v) * 1000.0 + 0.5);
        return 1;
    }
    if (strcmp(k, "overlay_skin") == 0) {
        int n = atoi(v);
        g_cfg.overlay_skin = (n >= 0 && n <= 2) ? n : 0;
        return 1;
    }
    if (strcmp(k, "overlay_scheme") == 0) {
        /* W564b */
        int n = atoi(v);
        g_cfg.overlay_scheme = (n >= 0 && n <= 5) ? n : 0;
        return 1;
    }
    if (strcmp(k, SB_GP_MSAA_REV_KEY) == 0) {
        g_cfg.gfx_msaa_rev = atoi(v);
        return 1;
    }
    if (strcmp(k, "loc_chat_pos") == 0) {
        g_cfg.loc_chat_pos = atoi(v) == 1 ? 1 : 0;
        return 1;
    }
    if (strcmp(k, "loc_play_mode") == 0) {
        g_cfg.loc_play_mode = strcmp(v, "arcade") == 0 ? 2 : 1;
        return 1;
    }
    if (strcmp(k, "loc_play_mode_test") == 0) {
        /* TEST */
        g_cfg.loc_play_mode_test = strcmp(v, "arcade") == 0 ? 2 : strcmp(v, "sim") == 0 ? 1 : 0;
        return 1;
    }
    if (strcmp(k, "loc_lobby_cut_mode") == 0) {
        g_cfg.loc_lobby_cut_mode = atoi(v) == 1 ? 1 : 0;
        return 1;
    }
    if (strcmp(k, "loc_lan_port") == 0) {
        int p = atoi(v);
        g_cfg.loc_lan_port = p > 0 && p < 65536 ? p : 0;
        return 1;
    }
    if (strcmp(k, "loc_camp_port") == 0) {
        int p = atoi(v);
        g_cfg.loc_camp_port = p > 0 && p < 65536 ? p : 0;
        return 1;
    }
    if (strcmp(k, "loc_camp_min_side") == 0) {
        /* W492; Beta 0.6.0: ohne Schluessel 1 (loc_boot.c), 0 = Original */
        int n = atoi(v);
        g_cfg.loc_camp_min_side = n >= 1 && n <= 3 ? n : -1;
        return 1;
    }
    if (strcmp(k, "net_report") == 0) {
        g_cfg.net_report = atoi(v) == 1 ? 1 : 0;
        return 1;
    }
    if (strcmp(k, "perf_report") == 0) { /* W768 */
        int n = atoi(v); /* 0 aus, 1 sammeln (Vorschau im Launcher fehlt: nicht senden), 2 sammeln und senden */
        g_cfg.perf_report = n == 1 || n == 2 ? n : 0;
        return 1;
    }
    if (strcmp(k, "perf_lboot") == 0) { /* W768: ms, 0..600000 */
        int n = atoi(v);
        g_cfg.perf_lboot = n < 0 ? 0 : n > 600000 ? 600000 : n;
        return 1;
    }
    if (strcmp(k, "loc_stall_hold") == 0) {
        /* FIX: 0 = aus, sonst 15..120 s */
        int n = atoi(v);
        g_cfg.loc_stall_hold = n <= 0 ? 0 : n < 15 ? 15 : n > 120 ? 120 : n;
        return 1;
    }
    if (strcmp(k, "hd_scale") == 0) {
        /* 2 oder 4; 0 = alt (W111 Auswahl) -> wirkt wie 4 mit Freigaben (W114) */
        g_cfg.hd_scale = (v[0] == '0' && atoi(v) == 0) ? 0 : ((atoi(v) == 2) ? 2 : 4);
        return 1;
    }
    if (strcmp(k, "lang") == 0) {
        /* W142: [ui] lang (nur en/de) */
        strcpy_s(g_cfg.lang, sizeof g_cfg.lang, _stricmp(v, "de") == 0 ? "de" : "en");
        return 1;
    }
    if (strcmp(k, "photo_format") == 0) {
        g_cfg.photo_jpg = (_stricmp(v, "jpg") == 0 || _stricmp(v, "jpeg") == 0);
        return 1;
    }
    if (strcmp(k, "grain_gif_size") == 0) {
        /* W871 Korn-GIF-Groesse (Hoehe der 16:9-Box 360/540/720/1080, 0 = volle Aufnahmegroesse); W886: dieselbe Regel
         * wie Launcher und Foto-Panel (sb_ggif_opts.h) - jeder andere Wert -> 540 */
        g_cfg.grain_gif_size = sb_ggif_size_clamp(atoi(v));
        return 1;
    }
    if (strcmp(k, "grain_gif_secs") == 0) {
        /* W871 Korn-GIF-Dauer 1..3 s; W886: ausserhalb -> 1 (wie Launcher) */
        g_cfg.grain_gif_secs = sb_ggif_secs_clamp(atoi(v));
        return 1;
    }
    if (strcmp(k, "photo_size") == 0) {
        g_cfg.photo_size = (_stricmp(v, "4k") == 0) ? -4 : (_stricmp(v, "8k") == 0) ? -8 : atoi(v);
        if (g_cfg.photo_size != 1 && g_cfg.photo_size != 2 && g_cfg.photo_size != 4 && g_cfg.photo_size != 8 &&
            g_cfg.photo_size != -4 && g_cfg.photo_size != -8) { g_cfg.photo_size = 0; }
        return 1;
    }
    if (strcmp(k, "repo") == 0 || strcmp(k, "feedback_repo") == 0) {
        /* W188 [feedback] repo */
        strncpy_s(g_cfg.feedback_repo, sizeof g_cfg.feedback_repo, v, _TRUNCATE);
        return 1;
    }
    if (strcmp(k, "vr_mirror_fit") == 0) {
        g_cfg.vr_mirror_fit = (_stricmp(v, "bars") == 0 || _stricmp(v, "balken") == 0) ? 1 :
                              (_stricmp(v, "crop") == 0 || _stricmp(v, "fill") == 0) ? 0 : atoi(v);
        return 1;
    }
    if (strcmp(k, "vr_preset") == 0) {
        g_cfg.vr_preset = _stricmp(v, "performance") == 0 ? 1 : _stricmp(v, "balanced") == 0 ? 2 :
                          _stricmp(v, "quality") == 0 ? 3 : _stricmp(v, "custom") == 0 ? 0 : atoi(v);
        return 1;
    }
    if (strcmp(k, "loc_widescreen") == 0) {
        /* W326 LOC-WIDE */
        g_cfg.loc_widescreen = atoi(v);
        if (g_cfg.loc_widescreen < 0 || g_cfg.loc_widescreen > 2) { g_cfg.loc_widescreen = 0; }
        return 1;
    }
    if (strcmp(k, "fog_scale") == 0 || strcmp(k, "draw_distance_scale") == 0) {
        /* W461: nie verdrahtet (nur geloggt) - in Nutzer-cfgs vorhanden, daher gelesen und ignoriert */
        return 1;
    }
    if (strcmp(k, "pad_dz_stick") == 0) {
        g_cfg.pad_dz_stick = atoi(v);
        if (g_cfg.pad_dz_stick < 0) g_cfg.pad_dz_stick = 0;
        if (g_cfg.pad_dz_stick > 90) g_cfg.pad_dz_stick = 90;
        return 1;
    }
    if (strcmp(k, "aim_assist") == 0) {
        /* W236 */
        g_cfg.aim_assist = atoi(v);
        if (g_cfg.aim_assist < 0 || g_cfg.aim_assist > 2) g_cfg.aim_assist = 0;
        return 1;
    }
    if (strcmp(k, "aim_assist_edge") == 0) {
        g_cfg.aim_assist_edge = atoi(v);
        if (g_cfg.aim_assist_edge < 30) g_cfg.aim_assist_edge = 30;
        if (g_cfg.aim_assist_edge > 100) g_cfg.aim_assist_edge = 100;
        return 1;
    }
    if (strcmp(k, "stick_aim") == 0) {
        /* W271: position|relative */
        g_cfg.stick_aim = (_stricmp(v, "relative") == 0 || _stricmp(v, "rate") == 0 ||
                           _stricmp(v, "relativ") == 0 || atoi(v) == 1) ? 1 : 0;
        return 1;
    }
    if (strcmp(k, "stick_aim_sens") == 0) {
        g_cfg.stick_aim_sens = atoi(v);
        if (g_cfg.stick_aim_sens < 1) g_cfg.stick_aim_sens = 1;
        if (g_cfg.stick_aim_sens > 16) g_cfg.stick_aim_sens = 16;
        return 1;
    }
    if (strcmp(k, "stick_aim_accel") == 0) {
        g_cfg.stick_aim_accel = atoi(v);
        if (g_cfg.stick_aim_accel < 0) g_cfg.stick_aim_accel = 0;
        if (g_cfg.stick_aim_accel > 4) g_cfg.stick_aim_accel = 4;
        return 1;
    }
    if (strcmp(k, "aim_turn") == 0) {
        /* W218-Altwert (alpha.6): "Fadenkreuz am Rand dreht den Mech" ist
         * entfallen (Nutzer 14.11.); gemeint war die gekoppelte Ziel-/
         * Blicksteuerung -> Stufe 1. aim_turn=0 laesst aim_assist unberuehrt. */
        if (atoi(v)) g_cfg.aim_assist = 1;
        return 1;
    }
    if (strcmp(k, "pad_dz_trig") == 0) {
        g_cfg.pad_dz_trig = atoi(v);
        if (g_cfg.pad_dz_trig < 0) g_cfg.pad_dz_trig = 0;
        if (g_cfg.pad_dz_trig > 90) g_cfg.pad_dz_trig = 90;
        return 1;
    }
    if (strcmp(k, "volume_master") == 0 || strcmp(k, "volume_music") == 0 || /* W303 AUDIO-VOLUME */ strcmp(k, "volume_sfx") == 0 || strcmp(k, "volume_voice") == 0) {
        int vol = atoi(v); /* 0..100 klemmen */
        vol = vol < 0 ? 0 : (vol > 100 ? 100 : vol);
        if (strcmp(k, "volume_master") == 0) { g_cfg.volume_master = vol; }
        else if (strcmp(k, "volume_music") == 0) { g_cfg.volume_music = vol; }
        else if (strcmp(k, "volume_sfx") == 0) { g_cfg.volume_sfx = vol; }
        else { g_cfg.volume_voice = vol; }
        return 1;
    }
    if (strcmp(k, "contig_alias_test") == 0) {
        g_cfg.contig_alias_test = (int)strtoul(v, NULL, 0);
        return 1;
    }
    if (strcmp(k, "interp_shots_scene") == 0) {
        /* DIAG(W315): Liste "0x1B,0x2F" */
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
        return 1;
    }
    if (strcmp(k, "replay_fx_live") == 0) {
        /* W299 REPLAY-FX */
        g_cfg.replay_fx_live = atoi(v);
        if (g_cfg.replay_fx_live < 0 || g_cfg.replay_fx_live > 8) { g_cfg.replay_fx_live = 0; }
        return 1;
    }
    if (strcmp(k, "monitor_view") == 0) {
        /* W319 MONITOR-VIEW */
        g_cfg.monitor_view = atoi(v);
        if (g_cfg.monitor_view < 0 || g_cfg.monitor_view > 2) { g_cfg.monitor_view = 0; }
        return 1;
    }
    if (strcmp(k, "sbar_probe") == 0) {
        sscanf_s(v, "%d:%d:%d:%d", &g_cfg.sbar_probe[0], &g_cfg.sbar_probe[1], &g_cfg.sbar_probe[2], &g_cfg.sbar_probe[3]);
        return 1;
    }
    if (strcmp(k, "rt_scale") == 0) {
        g_cfg.rt_scale = (_stricmp(v, "auto") == 0) ? 0 : atoi(v);
        if (g_cfg.rt_scale < 0) { g_cfg.rt_scale = 0; }
        if (g_cfg.rt_scale > 4) { g_cfg.rt_scale = 4; }
        return 1;
    }
    if (strcmp(k, "interp_fps") == 0) {
        g_cfg.interp_fps = atoi(v);
        g_cfg.interp_auto = 0;
        if (g_cfg.interp_fps == SB_FPS_AUTO) { /* W223: Monitor (auto), Hauptmonitor; Fenster-Monitor folgt live */
            int hz = sb_fps_monitor_hz(NULL);
            g_cfg.interp_auto = 1;
            g_cfg.interp_fps = sb_fps_auto_from_hz(hz);
            HLOG_I("cfg: interp_fps=auto -> %d (Hauptmonitor %d Hz)", g_cfg.interp_fps, hz);
        }
        return 1;
    }
    if (strcmp(k, SB_GP_REV_KEY) == 0) {
        /* W296 PRESET-ORIG */
        g_cfg.gfx_preset_rev = atoi(v);
        return 1;
    }
    if (strcmp(k, "dlg_scene_diag") == 0) {
        /* DIAG(DLG-TEXTOUT,W316) */
        g_cfg.dlg_scene_diag = (int)strtol(v, NULL, 0);
        return 1;
    }
    if (strcmp(k, "interp_maxjump") == 0) {
        g_cfg.interp_maxjump = (float)atof(v);
        return 1;
    }
    if (strcmp(k, "monitor_quality") == 0) {
        /* W539 MONITOR-Q: 0..4 oder Name (W646: 4 = klare Bildroehre) */
        g_cfg.monitor_quality = _stricmp(v, "original") == 0 ? 0 : _stricmp(v, "hires") == 0 ? 1 :
                                _stricmp(v, "sharp") == 0 ? 2 : _stricmp(v, "crt") == 0 ? 3 :
                                _stricmp(v, "clear") == 0 ? SB_MONQ_CLEAR : atoi(v);
        if (g_cfg.monitor_quality < 0 || g_cfg.monitor_quality > SB_MONQ_MAX) { g_cfg.monitor_quality = 0; }
        return 1;
    }
    if (strcmp(k, "tonemap") == 0) {
        g_cfg.tonemap = (_stricmp(v, "reinhard") == 0) ? 1 : (_stricmp(v, "aces") == 0) ? 2 : atoi(v);
        return 1;
    }
    if (strcmp(k, "aa_mode") == 0) {
        /* SHADER-OPT2 (W131) */
        g_cfg.aa_mode = (_stricmp(v, "fxaa") == 0) ? 1 : (_stricmp(v, "smaa") == 0) ? 4 : atoi(v); /* W592: 4 = SMAA Endbild */
        return 1;
    }
    if (strcmp(k, "aa_msaa") == 0) {
        /* W592 EDGE-AA */
        g_cfg.aa_msaa = atoi(v);
        g_cfg.aa_msaa = g_cfg.aa_msaa >= 8 ? 8 : g_cfg.aa_msaa >= 4 ? 4 : g_cfg.aa_msaa >= 2 ? 2 : 0;
        return 1;
    }
    if (strcmp(k, "aa_msaa_scope") == 0) {
        g_cfg.aa_msaa_scope = atoi(v) & 3;
        return 1;
    }
    if (strcmp(k, "aa_ss") == 0) {
        g_cfg.aa_ss = atoi(v);
        if (g_cfg.aa_ss < 100) { g_cfg.aa_ss = 100; }
        if (g_cfg.aa_ss > 200) { g_cfg.aa_ss = 200; }
        return 1;
    }
    if (strcmp(k, "mission_autostart") == 0) {
        /* W272 ALPHA-TEST */
        g_cfg.mission_autostart = v[0] ? atoi(v) : -1;
        return 1;
    }
    if (strcmp(k, "mission_vt") == 0) {
        g_cfg.mission_vt = v[0] ? atoi(v) : -1;
        return 1;
    }
    if (strcmp(k, "mission_difficulty") == 0) {
        g_cfg.mission_difficulty = v[0] ? atoi(v) : -1;
        return 1;
    }
    if (strcmp(k, "mouse_mode") == 0) {
        /* W87: absolute|relative (auch 1/0) */
        g_cfg.mouse_mode = (_stricmp(v, "absolute") == 0 ||
                            _stricmp(v, "absolut") == 0 || atoi(v) == 1) ? 1 : 0;
        return 1;
    }
    if (strcmp(k, "slide_assist") == 0) {
        /* W380 */
        g_cfg.slide_assist = atoi(v);
        if (g_cfg.slide_assist < 0) g_cfg.slide_assist = 0;
        if (g_cfg.slide_assist > 60) g_cfg.slide_assist = 60;
        return 1;
    }
    if (strncmp(k, "sbc_cal_", 8) == 0 || strncmp(k, "sbc_dead_", 9) == 0 || strcmp(k, "sbc_gear_map") == 0) {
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
        return 1;
    }
    if (strcmp(k, "input_profile") == 0) {
        /* W636 INPUT-ONE: die feste Legacy-Belegung gibt es nicht mehr - leer bzw. "(Legacy)" -> default_full */
        strncpy_s(g_cfg.input_profile, sizeof g_cfg.input_profile,
                  (!v[0] || _stricmp(v, "(Legacy)") == 0) ? "default_full" : v, sizeof g_cfg.input_profile - 1);
        return 1;
    }
    if (strcmp(k, "game_tick") == 0) {
        /* W234 PAL50: nur 25 oder 30 */
        g_cfg.game_tick = atoi(v) == 25 ? 25 : 30;
        return 1;
    }
    if (sb_crash_cfg_key(k, v)) {
        /* W279 DIAG-CRASH: crash_dump, hang_report, hang_secs, crash_test, hang_test (sb_crash.c) */
        return 1;
    }
    if (strncmp(k, "joy_cal", 7) == 0) {
        /* W312 JOY-CALIB: Achsen-Kalibrierung je Geraet (Launcher, HOTAS-Dialog) */
        unsigned short jv, jp;
        int jax;
        ijoy_cal_t jc;
        if (ijoy_cal_parse(v, &jv, &jp, &jax, &jc) && ijoy_cal_set(jv, jp, jax, &jc) == 0)
            HLOG_I("cfg: %s: Kalibrierung %04X:%04X %s", k, jv, jp, ijoy_axis_name(jax));
        else
            HLOG_W("cfg: %s ungueltig - ignoriert", k);
        return 1;
    }
    if (strncmp(k, "launcher_", 9) == 0) {
        /* W276 LOC-LAUNCH: Spielauswahl/LoC-Einstellungen nur fuer den Launcher */
        return 1;
    }
    return 0;
}

static void set_key(const char *k, const char *v)
{
    const hcfg_key_t *e = hcfg_key_find(k);
    if (e) {
        hcfg_key_set(e, v);
    } else if (!set_key_special(k, v)) {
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
int sb_gfx_preset_match(void);                /* render_shfx.c (W626: Bildrate gehoert nicht mehr zum Preset) */
void sb_gfx_loc_default(void);                /* render_shfx.c (W465) */
void sb_gfx_loc_msaa_default(void);           /* render_shfx.c (W599) */
static void hcfg_migrate_fps(void)
{
    int hz;
    if (g_cfg.gfx_preset_rev >= SB_GP_REV || g_cfg.interp_auto || g_cfg.interp_fps != SB_GP_LEGACY_ORIG_FPS ||
        g_cfg.fs_interp_match != 1 || sb_gfx_preset_match() != SB_GP_ORIGINAL) {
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
    if (user_path[0] && g_cfg.loc_boot && g_cfg.gfx_msaa_rev < SB_GP_MSAA_REV) {
        sb_gfx_loc_msaa_default(); /* W599: Enhanced/Vivid ohne eigenen MSAA-Wert -> 4x (Datei unberuehrt, Launcher schreibt die Marke) */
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
