#pragma once
/* sb_gfxpreset.h - einheitliches Grafik-Preset (W173, W626 GFX-SIMPLE).
 *
 * Einzige Quelle der Preset-Werte fuer den Client (render_shfx.c, ESC-Menue sb_overlay.c) und den Launcher
 * (launcher_cfg.c). Das Preset BESITZT genau diese Schluessel: weicht einer davon ab, heisst der Zustand
 * "Custom" (Benutzerdefiniert).
 *
 * W626 GFX-SIMPLE (Nutzer 30.11., GitHub #171): in Steel Battalion und Line of Contact dieselben drei Presets
 *  - Original   (Spalte 0) = Client-Standard, Original-Optik (shading=1 ist die NV2A-getreue Darstellung);
 *  - Enhanced   (Spalte 1) = bisheriges Enhanced (W465/W471: SB-Effekte, gedeckt, Schatten, FXAA, MSAA 4x);
 *  - Remastered (Spalte 2) = bisheriges "Modern (Experimental)" (W615) ohne Experimental-Hinweis;
 *    Line of Contact: Enhanced-Spalte + Zusatzwerte (Sichtweite 150 %, wirkt nur in Arcade-Lobbys, W595);
 *  - dazu der Schalter Vivid (Bit SB_GP_V im Preset-Code, nicht bei Original): kraeftigere Farben und mehr
 *    Kontrast mit genau den Werten des bisherigen "Enhanced Vivid" (W478, kSbGpVivid). LoC "Remastered + Vivid"
 *    = bisheriges LoC-Modern (Vivid-Basis), "Remastered" ohne Vivid = Remastered auf Enhanced-Basis.
 *  - Custom entsteht automatisch, sobald ein vom Preset gesetzter Wert abweicht.
 * Ein Preset-Code c ist Spalte (c & 3) plus Vivid-Bit; gueltig sind 0, 1, 2, 1|V, 2|V (kSbGpCode).
 * Vivid ist kein eigener cfg-Schluessel: Launcher und ESC erkennen ihn wie das Preset an den Werten (dieselbe
 * Erkennung, dieselben Schluessel). Darum funktionieren alte Dateien ohne Umstellung:
 *   Enhanced Vivid -> Enhanced + Vivid, Modern -> Remastered (LoC: Remastered + Vivid),
 *   Performance -> Original (Bildrate/Aufloesung gehoeren nicht mehr zum Preset, die Optik war Original),
 *   Klare Sicht -> Custom mit ihren Werten (shading 0, monitor_fx 0 sind keine Original-Optik).
 *
 * Nicht im Preset: Bildrate (interp_fps), Aufloesung/Render-Skalierung (rt_scale, rt_scale_dyn), Hz-Anpassung
 * (fs_interp_match) - "Original: nur Aufloesung und Bildrate einstellbar" (W626, vorher W207/W296); Texturen
 * (hd_textures, nur noch Seite Packs; W626); hud_label_avoid (PO 7.11.); Ausgabeformat, Cockpit-Ansicht, hd_scale.
 *
 * W252/W266/W278: monitor_fx (nur 0/1; 2 = DIAG-Altpfad ist Custom) und die Breitbild-Raender gehoeren zum Preset,
 * in allen Spalten 1 bzw. edge_mode 1 (4:3 mit Balken), 8 %, 100 % - ein Presetwechsel aendert nie den
 * Bildausschnitt. Test-cfg (sb_native.cfg) und hcfg.c behalten edge 0/12/100 (Golden), ein Testlauf zeigt im
 * ESC-Menue daher "Custom".
 *
 * W471 LOC-SHADOW-ORIG: Line of Contact zeichnet auf der Xbox Schlagschatten -> LoC-Original = Spalte 0 plus
 * shade_shadow 1 (sb_gp_val). Steel Battalion bleibt Spalte 0 (Golden).
 *
 * Effect-Pack-Ausnahme (PACK_FORMAT 9.3): Schluessel, die ein aktives Effect Pack setzt, gelten im Spiel vor dem
 * Preset und zaehlen bei der Erkennung nicht (Launcher: lcfg_gfx_match, Client: sb_gfx_preset_match).
 * ASCII only. */

#define SB_GP_NPRE 3       /* Spalten */
#define SB_GP_ORIGINAL 0
#define SB_GP_ENHANCED 1
#define SB_GP_REMASTERED 2
#define SB_GP_V 4          /* Vivid-Bit im Preset-Code */
#define SB_GP_NCODE 5
/* Gueltige Preset-Codes in Erkennungsreihenfolge (alle Kombinationen sind in beiden Spielen verschieden; die
 * Custom-Basis nimmt bei Gleichstand den ersten Code). */
static const int kSbGpCode[SB_GP_NCODE] = { SB_GP_ORIGINAL, SB_GP_ENHANCED, SB_GP_ENHANCED | SB_GP_V,
                                            SB_GP_REMASTERED, SB_GP_REMASTERED | SB_GP_V };
static int sb_gp_col(int c) { return (c & 3) < SB_GP_NPRE ? (c & 3) : 0; }
static int sb_gp_code_ok(int c)
{
    return c == 0 || c == 1 || c == 2 || c == (1 | SB_GP_V) || c == (2 | SB_GP_V);
}

/* W465/W471: Stand der LoC-Optik in user_loc.cfg ([render] gfx_loc_rev) - nur fuer die Einmal-Umstellung sehr alter
 * Dateien (Launcher lgame_loc_gfx_migrate, Client sb_gfx_loc_default). */
#define SB_GP_LOC_REV 3
#define SB_GP_LOC_REV_KEY "gfx_loc_rev"
#define SB_GP_SUN_REV2 140 /* W471: shadow_sun bis W471 (= Vivid) */

typedef struct {
    const char *key; /* cfg-Schluessel (hcfg.c / user.cfg) */
    int v[SB_GP_NPRE];
} sb_gp_key_t;

static const sb_gp_key_t kSbGfxPreset[] = {
    /* Shader (W121/W131, Reihenfolge wie launcher_cfg.c kShxKey)   Original Enhanced Remastered(SB) */
    { "shading",          {   1,    1,   1 } },
    { "world_fog",        { 100,  100, 100 } },
    { "world_contrast",   { 100,  100, 100 } }, /* W471: Enhanced 100; W615: Remastered gedeckt */
    { "world_gamma",      { 100,  100, 100 } },
    { "world_sharpen",    {   0,   40,   0 } }, /* W615: Remastered ohne Nachschaerfen */
    { "bloom_strength",   { 100,  130, 100 } },
    { "cockpit_glow",     {   0,  100,   0 } },
    { "cockpit_spill",    {   0,   70,   0 } },
    { "cockpit_light",    { 100,   80, 100 } },
    { "world_exposure",   { 100,  100, 100 } },
    { "tonemap",          {   0,    0,   0 } },
    { "bloom_threshold",  {   0,   20,   0 } },
    { "light_world",      { 100,  100, 100 } },
    { "light_cockpit",    { 100,  100, 100 } },
    { "world_focus",      { 100,  100, 100 } },
    { "aa_mode",          {   0,    1,   0 } }, /* Enhanced FXAA Endbild; Remastered MSAA statt FXAA */
    { "ssao",             {   0,    0,  60 } }, /* W615: Remastered Cockpit-SSAO */
    { "color_sat",        { 100,   95, 100 } },
    { "color_temp",       {   0,    0,   0 } },
    { "color_lift",       {   0,    0,   0 } },
    { "color_gamma",      { 100,  100, 100 } },
    { "color_gain",       { 100,  100, 100 } },
    { "shade_shadow",     {   0,    1,   1 } }, /* LoC-Original 1 (sb_gp_val) */
    { "shadow_soft",      {   0,    1,   1 } },
    { "shadow_sun",       {   0,  115,   0 } }, /* W471: Sonne/Schatten (wirkt nur in LoC mit Schatten) */
    /* Effekte (W133, fx_interp: 0/1) */
    { "fx_soft",          {   0,    0,   0 } }, /* W615: Remastered 0 (blendet flache Licht-Decals aus) */
    { "fx_embers",        {   0,    0,  80 } },
    { "fx_light",         {   0,    0,  60 } },
    { "fx_light_cockpit", {   0,  150,  60 } },
    { "fx_interp",        {   0,    0,   1 } },
    /* W252: Monitor-Effekte */
    { "monitor_fx",       {   1,    1,   1 } },
    /* W266/W278: Breitbild-Raender (Modus 1 = 4:3 mit Balken; Breite/Staerke fuer Modus 2) */
    { "edge_mode",          {   1,   1,   1 } },
    { "edge_fade_width",    {   8,   8,   8 } },
    { "edge_fade_strength", { 100, 100, 100 } },
};
#define SB_GP_NKEY ((int)(sizeof kSbGfxPreset / sizeof kSbGfxPreset[0]))
#define SB_GP_FX0 25   /* erster Effekt-Schluessel (fx_soft) */
#define SB_GP_NFX 5
#define SB_GP_NOPT 30  /* Optik-Schluessel 0..29 (Shader + Effekte) */
#define SB_GP_MFX 30   /* monitor_fx */
#define SB_GP_EDGE 31  /* edge_mode, edge_fade_width, edge_fade_strength (31..33) */
#define SB_GP_NEDGE 3
#define SB_GP_SHADOW 22 /* Zeile shade_shadow */
#define SB_GP_SUN 24    /* Zeile shadow_sun */

/* W296 PRESET-ORIG: Stand der Preset-Tabelle in user.cfg ([render] gfx_preset_rev). 0/fehlt = vor W296 (Original =
 * 120 FPS): Dateien mit Original-Optik und 120 + fs_interp_match=1 werden beim Laden einmal auf auto umgestellt
 * (Launcher lcfg_gfx_migrate_fps, Client sb_gfx_migrate_fps). */
#define SB_GP_REV 1
#define SB_GP_REV_KEY "gfx_preset_rev"
#define SB_GP_LEGACY_ORIG_FPS 120

static int sb_gp_streq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

/* Index des Schluessels, -1 = nicht im Preset. */
static int sb_gp_find(const char *key)
{
    int i;
    for (i = 0; i < SB_GP_NKEY; i++) {
        if (sb_gp_streq(kSbGfxPreset[i].key, key)) { return i; }
    }
    return -1;
}

#define SB_GP_FREE (-32768) /* Schluessel gehoert nicht zu diesem Preset (zaehlt nicht, bleibt beim Waehlen) */

/* W626: Vivid = Werte des bisherigen "Enhanced Vivid" (W478, = Enhanced bis W471): Kontrast 110, Saettigung 110,
 * Farbtemperatur 6, Gain 105, Bloom 150, Sonne 140. Gilt fuer Enhanced und Remastered (nicht Original). */
typedef struct { const char *key; int v; } sb_gp_kv_t;
static const sb_gp_kv_t kSbGpVivid[] = {
    { "world_contrast", 110 }, { "color_sat", 110 }, { "color_temp", 6 }, { "color_gain", 105 },
    { "bloom_strength", 150 }, { "shadow_sun", SB_GP_SUN_REV2 },
};
#define SB_GP_NVIVID ((int)(sizeof kSbGpVivid / sizeof kSbGpVivid[0]))
/* Vivid-Wert der Zeile row, SB_GP_FREE = Vivid aendert sie nicht */
static int sb_gp_vivid_val(int row)
{
    int i;
    if (row < 0 || row >= SB_GP_NKEY) { return SB_GP_FREE; }
    for (i = 0; i < SB_GP_NVIVID; i++) {
        if (sb_gp_streq(kSbGpVivid[i].key, kSbGfxPreset[row].key)) { return kSbGpVivid[i].v; }
    }
    return SB_GP_FREE;
}

/* Wert der Zeile row im Preset-Code c fuer das Spiel (loc = Line of Contact). */
static int sb_gp_val(int row, int c, int loc)
{
    int q = sb_gp_col(c);
    if (loc && q == SB_GP_ORIGINAL && row == SB_GP_SHADOW) { return 1; } /* W471 */
    if ((c & SB_GP_V) && q != SB_GP_ORIGINAL) {
        int v = sb_gp_vivid_val(row);
        if (v != SB_GP_FREE) { return v; }
    }
    if (loc && q == SB_GP_REMASTERED) { q = SB_GP_ENHANCED; } /* LoC-Remastered = Enhanced-Basis + Zusatzwerte */
    return kSbGfxPreset[row].v[q];
}

/* W471: Enhanced bis W471 (gfx_loc_rev 2 = heutiges Enhanced + Vivid; Rev 1 = dasselbe mit shade_shadow/shadow_soft
 * 0). Nur fuer die Einmal-Umstellung sehr alter user_loc.cfg (Client sb_gfx_loc_default, Launcher
 * lgame_loc_gfx_migrate). */
static int sb_gp_enh_old(int row, int rev)
{
    if (rev == 1 && (row == SB_GP_SHADOW || row == SB_GP_SHADOW + 1)) { return 0; }
    return sb_gp_val(row, SB_GP_ENHANCED | SB_GP_V, 1);
}

/* W592/W599: MSAA-Stufe je Preset (eigene Tabelle, kein Zeilenschluessel): Original aus, Enhanced/Remastered 4x
 * (beide Spiele). Erkennung (Launcher + ESC) verlangt genau diesen Wert, jedes Preset setzt ihn beim Waehlen. */
static const int kSbGpMsaa[SB_GP_NPRE] = { 0, 4, 4 };
static int sb_gp_msaa(int c, int loc)
{
    (void)loc;
    return sb_gp_code_ok(c) ? kSbGpMsaa[sb_gp_col(c)] : 0;
}

/* W588: loc_menu_glow im Preset (nur LoC): Enhanced/Remastered 1, Original -1 (ohne Wirkung, zaehlt nicht) */
static int sb_gp_mglow(int c)
{
    return sb_gp_col(c) != SB_GP_ORIGINAL ? 1 : -1;
}

/* W615 PRESET-MODERN: Zusatzwerte (nicht in kSbGfxPreset). Je Zeile Werte je Spalte fuer Steel Battalion (v) und
 * Line of Contact (l); SB_GP_FREE = gehoert nicht zum Preset. SB: alle Presets besitzen die Schluessel
 * (Original/Enhanced = Standardwert, Abweichung = Custom); monitor_quality (eigene Einstellung seit W539) legt nur
 * Remastered fest. LoC: aa_ss 100 in jedem Preset, Sichtweite 100 % (Remastered 150 %), Rest in LoC gesperrt.
 * Werte SB-Remastered (Bewertung 29.11., SHOWCASE_FEEDBACK): interne Aufloesung 150 %, Aniso 4, Kontaktschatten/
 * Leuchten/Punktlicht 100, PCSS an, Strahlen/Hoehennebel 50, Sichtweite 150 % (W614), Monitorbild 1. */
typedef struct {
    const char *key;
    int v[SB_GP_NPRE]; /* Steel Battalion */
    int l[SB_GP_NPRE]; /* Line of Contact */
} sb_gp_ext_t;
#define SB_GP_F SB_GP_FREE
static const sb_gp_ext_t kSbGpExt[] = {
    { "aa_ss",           { 100, 100, 150 }, { 100, 100, 100 } },
    { "tex_aniso",       {   0,   0,   4 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "world_ao",        {   0,   0, 100 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "fx_glow",         {   0,   0, 100 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "fx_plight",       {   0,   0, 100 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "shadow_hq",       {   0,   0,   1 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "world_rays",      {   0,   0,  50 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "world_hfog",      {   0,   0,  50 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "fx_haze",         {   0,   0,   0 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "world_detail",    {   0,   0,   0 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "monitor_glass",   {   0,   0,   0 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "view_dist",       { 100, 100, 150 }, { 100, 100, 150 } },
    { "view_fog",        {   0,   0,   0 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "sun_azim",        {   0,   0,   0 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "sun_elev",        { 100, 100, 100 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
    { "monitor_quality", { SB_GP_F, SB_GP_F, 1 }, { SB_GP_F, SB_GP_F, SB_GP_F } },
};
#undef SB_GP_F
#define SB_GP_NEXT ((int)(sizeof kSbGpExt / sizeof kSbGpExt[0]))
#define SB_GP_EXT_AASS 0  /* Zeile aa_ss */
#define SB_GP_EXT_VIEW 11 /* Zeile view_dist */
#define SB_GP_EXT_MONQ 15 /* Zeile monitor_quality */
/* Wert der Zusatzzeile row im Preset-Code c (SB_GP_FREE = nicht im Preset) */
static int sb_gp_ext_val(int row, int c, int loc)
{
    int q = sb_gp_col(c);
    if (row < 0 || row >= SB_GP_NEXT || !sb_gp_code_ok(c)) { return SB_GP_FREE; }
    return loc ? kSbGpExt[row].l[q] : kSbGpExt[row].v[q];
}
/* Zeile des Zusatzschluessels, -1 = keiner */
static int sb_gp_ext_find(const char *key)
{
    int i;
    for (i = 0; i < SB_GP_NEXT; i++) {
        if (sb_gp_streq(kSbGpExt[i].key, key)) { return i; }
    }
    return -1;
}
/* W599: Einmal-Umstellung bestehender user_loc.cfg: Enhanced (+Vivid) ohne eigenen MSAA-Wert bekommen einmal 4x; die
 * Marke wird bei jedem Speichern der LoC-Datei mitgeschrieben (Launcher + ESC). */
#define SB_GP_MSAA_REV 1
#define SB_GP_MSAA_REV_KEY "gfx_msaa_rev"
#define SB_GP_MSAA_DEFAULT 4
