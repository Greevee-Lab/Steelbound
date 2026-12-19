/* launcher_orig.c - W278 ORIG-FLAG (Launcher). Beschreibung s.
 * launcher_orig.h, Einordnung s. harness/src/sb_origflag.h. ASCII only. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_orig.h"
#include "launcher_u8.h"
#include "sb_lang.h"
#include "sb_gfxpreset.h"
#include "sb_origflag.h"

/* Feld je Tabellenschluessel (NULL = keins; hd_textures gesondert). */
static int *lorig_field(launcher_settings_t *s, const char *k)
{
    int i;
    for (i = 0; i < LSHX_N; i++) {
        if (strcmp(lcfg_shx_key(i), k) == 0) { return &s->shx[i]; } /* Shader + hud_label_avoid */
    }
    for (i = 0; i < LFX_N; i++) {
        if (strcmp(lcfg_fx_key(i), k) == 0) { return &s->fx[i]; }
    }
    if (strcmp(k, "aa_msaa") == 0) { return &s->aa_msaa; } /* W592 */
    if (strcmp(k, "aa_ss") == 0) { return &s->aa_ss; }
    if (strcmp(k, "view_dist") == 0) { return &s->view_dist; } /* W595 */
    if (strcmp(k, "fx_wireframe") == 0) { return &s->fx_wireframe; }
    if (strcmp(k, "fx_vaporwave") == 0) { return &s->fx_vaporwave; }
    if (strcmp(k, "fx_retro") == 0) { return &s->fx_retro; } /* W666 */
    if (strcmp(k, "fx_retro_flicker") == 0) { return &s->fx_retro_flicker; }
    if (strcmp(k, "monitor_fx") == 0) { return &s->monitor_fx; }
    if (strcmp(k, "monitor_grain") == 0) { return &s->monitor_grain; }
    if (strcmp(k, "monitor_glitch") == 0) { return &s->monitor_glitch; }
    if (strcmp(k, "monitor_quality") == 0) { return &s->monitor_quality; } /* W539 */
    if (strcmp(k, "monitor_sharp") == 0) { return &s->monitor_sharp; } /* W676 */
    if (strcmp(k, "monitor_grain_clock") == 0) { return &s->monitor_grain_clock; } /* W683 */
    if (strcmp(k, "hd_textures") == 0) { return &s->hd_textures; }
    if (strcmp(k, "edge_mode") == 0) { return &s->edge_mode; }
    if (strcmp(k, "edge_fade_width") == 0) { return &s->edge_fade_width; }
    if (strcmp(k, "edge_fade_strength") == 0) { return &s->edge_fade_strength; }
    if (strcmp(k, "cockpit_persp") == 0) { return &s->cockpit_persp; }
    if (strcmp(k, "cockpit_panini") == 0) { return &s->cockpit_panini; }
    if (strcmp(k, "cockpit_width") == 0) { return &s->cockpit_width; }
    if (strcmp(k, "cockpit_hide") == 0) { return &s->cockpit_hide; }
    if (strcmp(k, "monitor_view") == 0) { return &s->monitor_view; } /* W319 */
    if (sb_gp_ext_find(k) >= 0) { return lcfg_gfx_ext_field(s, sb_gp_ext_find(k)); } /* W615: Modern-Schluessel (gx[]) */
    return NULL;
}

int lorig_value(const launcher_settings_t *s, const char *key)
{
    int *p = lorig_field((launcher_settings_t *)s, key);
    if (!p) { return -1; }
    if (strcmp(key, "hd_textures") == 0) { return (s->remaster && s->hd_textures) ? 1 : 0; }
    return *p;
}

/* W626 GFX-SIMPLE (Nutzer 30.11.): Enhanced und Remastered tragen keinen Experimental-Hinweis (vorher W465/W478 nur
 * LoC-Enhanced/Vivid). Ein Wert, den irgendein Preset-Code des Spiels fuer diesen Schluessel setzt (Tabelle, Vivid,
 * Zusatzwerte, MSAA), zaehlt darum nicht; eigene Werte daneben bleiben markiert. */
static int lorig_preset_value(const char *key, int v, int loc)
{
    int r = sb_gp_find(key), x = sb_gp_ext_find(key), i;
    for (i = 0; i < SB_GP_NCODE; i++) {
        int c = kSbGpCode[i];
        if (r >= 0 && v == sb_gp_val(r, c, loc)) { return 1; }
        if (x >= 0 && sb_gp_ext_val(x, c, loc) != SB_GP_FREE && v == sb_gp_ext_val(x, c, loc)) { return 1; }
        if (strcmp(key, "aa_msaa") == 0 && v == sb_gp_msaa(c, loc)) { return 1; }
    }
    return 0;
}

unsigned lorig_mask(const launcher_settings_t *s, int fx_pack)
{
    unsigned m = 0;
    int i;
    int loc = lcfg_gfx_loc();
    for (i = 0; i < SB_OF_NKEY; i++) {
        int v = lorig_value(s, kSbOrigFlag[i].key);
        if (lorig_preset_value(kSbOrigFlag[i].key, v, loc)) { continue; } /* W626: Wert eines Presets = kein Experimental */
        if (v >= 0 && sb_of_dev(i, v, loc)) { m |= 1u << kSbOrigFlag[i].grp; } /* W471: LoC-Original mit Schatten */
    }
    if (fx_pack) { m |= 1u << SB_OFG_PACKS; }
    return m;
}

void lorig_list_sep(unsigned mask, const char *sep, const char *pre, char *out, size_t cap)
{
    int k, n = 0;
    out[0] = '\0';
    for (k = 0; k < SB_OFG_N; k++) {
        int g = kSbOrigGroupOrder[k];
        if (!(mask & (1u << g))) { continue; }
        if (n++) { strncat_s(out, cap, sep, _TRUNCATE); }
        strncat_s(out, cap, pre, _TRUNCATE);
        strncat_s(out, cap, LT(kSbOrigGroupKey[g]), _TRUNCATE);
    }
}

void lorig_list(unsigned mask, char *out, size_t cap)
{
    lorig_list_sep(mask, ", ", "", out, cap);
}

unsigned lorig_preset_mask(int preset)
{
    launcher_settings_t t;
    lcfg_defaults(&t);
    lcfg_gfx_apply(&t, preset);
    return lorig_mask(&t, 0);
}

void lorig_reset(launcher_settings_t *s)
{
    int i, loc = lcfg_gfx_loc();
    for (i = 0; i < SB_OF_NKEY; i++) {
        int *p = lorig_field(s, kSbOrigFlag[i].key);
        if (p) { *p = sb_of_orig(i, loc); } /* W471: LoC "Back to original" = mit den Schatten des Spiels */
    }
    s->remaster = 0;
    s->hd_textures = 0;
    lcfg_gfx_normalize(s);
}

int lorig_once_args(char *out, size_t cap)
{
    int i;
    char t[64];
    out[0] = '\0';
    for (i = 0; i < SB_OF_NKEY; i++) {
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s=%d;", kSbOrigFlag[i].key, sb_of_orig(i, lcfg_gfx_loc())); /* W471 */
        if (strcat_s(out, cap, t) != 0) { out[0] = '\0'; return 1; }
    }
    /* HD aus, keine Packs (leere Liste: weder Texture noch Effect Packs), Einblendung */
    if (strcat_s(out, cap, "remaster=0;fx_enhanced=0;pack_list=;orig_once=1") != 0) { out[0] = '\0'; return 1; }
    return 0;
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_orig_test.inc"
#endif
