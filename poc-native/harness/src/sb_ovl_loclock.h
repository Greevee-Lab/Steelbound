/* sb_ovl_loclock.h - W416 LOC-ESC-MENU: ESC-Einstellungen, die in Line of Contact
 * nichts bewirken (reine Logik, ohne Abhaengigkeiten; auch render_selftest).
 *
 * Schluessel = cfg-Schluessel der ESC-Zeile (erster Eintrag der Heimat-Liste,
 * sb_overlay.c ov_loc_key). Rueckgabe = Sprachschluessel des Grundes
 * (ovl.ll_*) oder NULL = bedienbar. Gleiche Gruende wie der Launcher
 * (launcher_gui.c kLocLock/loc_lock_key, W402): Cockpit, Monitor-Effekte,
 * verbuendete Trupps (W424; Zielhilfe/Automatik seit W440 frei mit Hinweis, sb_ovl_loc_hint), Replay, Texturpakete, VR, Spielstandschutz (Raender bei
 * 16:9 seit W629 frei, sb_ovl_loc_keep169). Dazu ESC-eigen "post": die Endbild-Nachbearbeitung (sb_shfx_post)
 * prueft die SB-Missionsszene (sfx_mission: SBA(0x6B96DC) == 0x2C), die im
 * LoC-Profil auf der Null-Seite liegt - Cockpit-Leuchten/-Licht, Farbe, SSAO
 * laufen dort nie. Tabelle mit Belegen: LOC_BOOT.md "W416".
 *
 * loc = 0 (Steel Battalion): immer NULL, nichts gesperrt. wide169 = LoC mit
 * Bildformat 16:9 bzw. 720p (loc_widescreen != 0). */
#ifndef SB_OVL_LOCLOCK_H
#define SB_OVL_LOCLOCK_H

#include <string.h>

static __inline int sb_ovl_ll_is(const char *key, const char *const *list)
{
    for (; *list; list++) {
        if (strcmp(key, *list) == 0) { return 1; }
    }
    return 0;
}

static __inline const char *sb_ovl_loc_lock(const char *key, int loc, int wide169)
{
    static const char *const kCockpit[] = { "cockpit_persp", "cockpit_panini", "cockpit_width", "cockpit_hide",
                                            "monitor_view", "hud_label_avoid", NULL };
    static const char *const kMonFx[] = { "monitor_fx", "monitor_grain", "monitor_glitch", NULL };
    static const char *const kAssist[] = { "aim_turn", "sb_allied_squads", NULL }; /* + W424; W440: aim_assist/auto_gear frei */
    static const char *const kReplay[] = { "replay_label", "replay_logo", "watermark_media", "replay_fx_live", NULL };
    static const char *const kSave[] = { "save_lock", NULL };
    /* W629: Raender bei LoC 16:9 frei (wie der Launcher seit W627: Fade out mit Breite/Staerke bzw. harte Kante ab
     * der 16:9-Box); wide169 bleibt fuer Aufrufer erhalten, sperrt aber nichts mehr. */
    /* W465 LOC-ENHANCED: Cockpit-Leuchten/-Licht und Farbe laufen in LoC (eigene Szenenerkennung,
     * loc_render_post_scene); nur SSAO bleibt gesperrt (LoC-Tiefe nicht geprueft). */
    static const char *const kPost[] = { "ssao", NULL };
    /* W580/W589 SB-FX: "Modern"-Schluessel gibt es nur fuer Steel Battalion (monitor_quality bleibt frei, W539) */
    static const char *const kModern[] = { "tex_aniso", "world_ao", "fx_glow", "fx_plight", "shadow_hq", "world_rays",
                                           "world_hfog", "fx_haze", "world_detail", "monitor_glass",
                                           "view_fog", "sun_azim", "sun_elev", NULL }; /* W595: nur Sichtweite gilt auch in LoC */
    if (!loc || !key || !key[0]) { return NULL; }
    if (sb_ovl_ll_is(key, kModern)) { return "ovl.ll_modern"; }
    if (sb_ovl_ll_is(key, kCockpit)) { return "ovl.ll_cockpit"; }
    if (sb_ovl_ll_is(key, kMonFx)) { return "ovl.ll_monfx"; }
    if (sb_ovl_ll_is(key, kAssist)) { return "ovl.ll_assist"; }
    if (sb_ovl_ll_is(key, kReplay)) { return "ovl.ll_replay"; }
    /* W539 LOC-TEXPACK: HD-Texturen (remaster/hd_textures/hd_scale) sind in LoC frei (eigene LoC-Pakete) */
    if (strncmp(key, "vr_", 3) == 0) { return "ovl.ll_vr"; }
    if (sb_ovl_ll_is(key, kSave)) { return "ovl.ll_savelock"; }
    if (sb_ovl_ll_is(key, kPost)) { return "ovl.ll_post"; }
    (void)wide169;
    return NULL;
}

/* W629: Bei LoC 16:9 behalten Preset-Wechsel und "Zuruecksetzen" die Raender (bedienbar, aber nicht Teil des Presets;
 * gleiche Regel wie der Launcher gfx_lock_now/W414: die Presets setzen 4:3 mit Balken, das schnitte die 16:9-Box hart
 * ab). 1 = Wert bleibt stehen. */
static __inline int sb_ovl_loc_keep169(const char *key, int loc, int wide169)
{
    static const char *const kEdge[] = { "edge_mode", "edge_fade_width", "edge_fade_strength", NULL };
    return loc && wide169 && key && sb_ovl_ll_is(key, kEdge);
}

/* W440 LOC-LOBBY-MODES: bedienbare Zeilen mit Hinweis in LoC (nicht gesperrt). Zielhilfe und Gang-Automatik wirken
 * nur in Arcade-Lobbys; Sim-Lobbys schalten sie fuer das Match ab (loc_assist.h). NULL = kein Hinweis. */
static __inline const char *sb_ovl_loc_hint(const char *key, int loc)
{
    if (!loc || !key) { return NULL; }
    if (strcmp(key, "aim_assist") == 0 || strcmp(key, "auto_gear") == 0) { return "ovl.ll_arcade"; }
    if (strcmp(key, "view_dist") == 0) { return "ovl.ll_viewarcade"; } /* W595: sonst LoC-Standard */
    return NULL;
}

/* Kurzer Wert in der gesperrten Zeile (statt des Werts): "nur Steel Battalion" bzw. "fest (16:9)". */
static __inline const char *sb_ovl_loc_lock_tag(const char *reason)
{
    if (!reason) { return NULL; }
    return strcmp(reason, "ovl.ll_edge") == 0 ? "ovl.ll_tag169" : "ovl.ll_tag";
}

#endif
