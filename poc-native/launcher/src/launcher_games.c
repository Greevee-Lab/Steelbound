/* launcher_games.c - W276 LOC-LAUNCH: Spielauswahl Steel Battalion | Line of
 * Contact, LoC-Einstellungen in user.cfg, LoC-Abbild-Pruefung (Title-ID),
 * Startsperre "Coming soon". Reine Logik, keine Oberflaeche (die steht in
 * launcher_gui.c, Block "W276 LOCTAB"). ASCII-Quelltext. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_games.h"
#include "launcher_app.h"
#include "launcher_u8.h"
#include "launcher_cfg.h" /* W369: lcfg_image_check im Selbsttest */
#include "sb_gfxpreset.h" /* W465: SB_GP_LOC_REV(_KEY) */
#include "sb_lang.h"
#include "sb_gamever.h"
#include "iso_vfs.h"


void lgame_defaults(lgame_state_t *st)
{
    memset(st, 0, sizeof *st);
    st->game = LGAME_SB;
    st->loc_widescreen = LGAME_WIDE_169; /* W414: LoC-Standard 16:9 (Spielmodus); fehlender Schluessel = 16:9 */
}

const char *lgame_key(int game)
{
    return game == LGAME_LOC ? "loc" : "sb";
}

int lgame_from_key(const char *v)
{
    return (v && _stricmp(v, "loc") == 0) ? LGAME_LOC : LGAME_SB;
}

/* "key = value" -> Zeiger auf value (ohne Zeilenende-Bereinigung) oder NULL. */
static const char *key_line(const char *line, const char *key)
{
    size_t kl = strlen(key);
    while (*line == ' ' || *line == '\t') {
        line++;
    }
    if (strncmp(line, key, kl) != 0) {
        return NULL;
    }
    line += kl;
    while (*line == ' ' || *line == '\t') {
        line++;
    }
    return *line == '=' ? line + 1 : NULL;
}

static void trim_val(const char *v, char *out, size_t cap)
{
    size_t n;
    while (*v == ' ' || *v == '\t') {
        v++;
    }
    strncpy_s(out, cap, v, _TRUNCATE);
    n = strlen(out);
    while (n && (out[n - 1] == '\n' || out[n - 1] == '\r' || out[n - 1] == ' ' ||
                 out[n - 1] == '\t')) {
        out[--n] = '\0';
    }
}

#define LGAME_NKEYS 6 /* W402: + launcher_pergame (Markierung der Uebernahme); W459: + loc_sblook */
static const char *const kKeys[LGAME_NKEYS] = { LGAME_KEY_GAME, LGAME_KEY_LOC_IMAGE,
                                                LGAME_KEY_LOC_SERVER, LGAME_KEY_LOC_WIDE,
                                                LGAME_KEY_PERGAME, LGAME_KEY_LOC_SBLOOK };

/* W326 LOC-WIDE: Bildformat (Index der Auswahl = Wert) */
int lgame_wide_count(void)
{
    return LGAME_WIDE_N;
}

int lgame_wide_clamp(int v)
{
    return (v >= 0 && v < lgame_wide_count()) ? v : LGAME_WIDE_43;
}

const char *lgame_wide_label_key(int v)
{
    switch (lgame_wide_clamp(v)) {
    case LGAME_WIDE_169: return "gui.loc_wide_169";
    default: return "gui.loc_wide_43";
    }
}

int lgame_cfg_load(const char *path, lgame_state_t *st)
{
    FILE *f = NULL;
    char line[1200], v[1100];
    lgame_defaults(st);
    if (!path || u8_fopen_s(&f, path, "r") != 0 || !f) {
        return 1;
    }
    while (fgets(line, sizeof line, f)) {
        const char *val;
        if ((val = key_line(line, LGAME_KEY_GAME)) != NULL) {
            trim_val(val, v, sizeof v);
            st->game = lgame_from_key(v);
        } else if ((val = key_line(line, LGAME_KEY_LOC_IMAGE)) != NULL) {
            trim_val(val, v, sizeof v);
            u8_from_acp(v, st->loc_image, sizeof st->loc_image); /* ANSI in der Datei */
        } else if ((val = key_line(line, LGAME_KEY_LOC_SERVER)) != NULL) {
            trim_val(val, v, sizeof v);
            strncpy_s(st->loc_server, sizeof st->loc_server, v, _TRUNCATE);
        } else if ((val = key_line(line, LGAME_KEY_LOC_WIDE)) != NULL) {
            trim_val(val, v, sizeof v);
            st->loc_widescreen = lgame_wide_clamp(atoi(v)); /* wie hcfg (atoi), ungueltig -> 0 */
        } else if ((val = key_line(line, LGAME_KEY_LOC_SBLOOK)) != NULL) {
            trim_val(val, v, sizeof v);
            st->loc_sblook = atoi(v) != 0 ? 1 : 0; /* W459: fehlt/ungueltig = 0 */
        }
    }
    fclose(f);
    return 0;
}

int lgame_cfg_save(const char *path, const lgame_state_t *st)
{
    return lgame_cfg_save_ex(path, st, LGAME_K_GAME | LGAME_K_IMAGE | LGAME_K_SERVER | LGAME_K_WIDE, 0);
}

/* W402 PERGAME: nur die Schluessel aus "mask" schreiben, die aus "drop" entfernen (Rest bleibt). */
int lgame_cfg_save_ex(const char *path, const lgame_state_t *st, unsigned mask, unsigned drop)
{
    FILE *f = NULL;
    char line[1200], vals[LGAME_NKEYS][1100], *out;
    size_t n = 0, cap = 1024 * 1024;
    int done[LGAME_NKEYS] = { 0, 0, 0, 0, 0, 0 }, k;
    out = (char *)malloc(cap);
    if (!out || !path) {
        free(out);
        return -1;
    }
    strcpy_s(vals[0], sizeof vals[0], lgame_key(st->game));
    u8_to_acp(st->loc_image, vals[1], sizeof vals[1]); /* Kurzname, falls noetig */
    strncpy_s(vals[2], sizeof vals[2], st->loc_server, _TRUNCATE);
    _snprintf_s(vals[3], sizeof vals[3], _TRUNCATE, "%d", lgame_wide_clamp(st->loc_widescreen));
    strcpy_s(vals[4], sizeof vals[4], "1");
    strcpy_s(vals[5], sizeof vals[5], st->loc_sblook ? "1" : "0");
    for (k = 0; k < LGAME_NKEYS; k++) {
        if (!(mask & (1u << k))) {
            done[k] = 1; /* nicht schreiben: vorhandene Zeile bleibt (oder faellt per drop weg) */
        }
    }
    for (k = 0; k < LGAME_NKEYS; k++) { /* keine Zeilenumbrueche in Werten */
        char *p;
        for (p = vals[k]; *p; p++) {
            if (*p == '\r' || *p == '\n') {
                *p = ' ';
            }
        }
    }
    if (u8_fopen_s(&f, path, "r") == 0 && f) {
        while (fgets(line, sizeof line, f)) {
            size_t l;
            int skip = 0;
            for (k = 0; k < LGAME_NKEYS; k++) {
                if (key_line(line, kKeys[k])) {
                    if (drop & (1u << k)) {
                        skip = 1; /* W402: gehoert nicht in diese Datei */
                    } else if (!(mask & (1u << k))) {
                        /* fremder Schluessel ausserhalb der Maske: unveraendert lassen */
                    } else if (done[k]) {
                        skip = 1; /* doppelte Zeilen entfernen */
                    } else {
                        _snprintf_s(line, sizeof line, _TRUNCATE, "%s=%s\n", kKeys[k], vals[k]);
                        done[k] = 1;
                    }
                    break;
                }
            }
            if (!skip && line[0] == '#' && /* W402: Kommentarzeile des entfernten Schluessels mit entfernen */
                (((drop & LGAME_K_WIDE) && strncmp(line, "# Line of Contact picture format", 32) == 0) ||
                 ((drop & LGAME_K_GAME) && strncmp(line, "# launcher: chosen game", 23) == 0))) {
                skip = 1;
            }
            if (skip) {
                continue;
            }
            l = strlen(line);
            if (n + l + 4096 >= cap) {
                fclose(f);
                free(out);
                return -1; /* user.cfg ist real < 8 KB */
            }
            memcpy(out + n, line, l);
            n += l;
        }
        fclose(f);
        if (n && out[n - 1] != '\n') {
            out[n++] = '\n';
        }
    }
    if (!done[0] || !done[1] || !done[2] || !done[4]) {
        n += (size_t)_snprintf_s(out + n, cap - n, _TRUNCATE,
                                 "# launcher: chosen game (sb = Steel Battalion, loc = Line of Contact)\n");
    }
    if (!done[3]) { /* W326: eigene Kommentarzeile (auch an aeltere user.cfg angehaengt) */
        n += (size_t)_snprintf_s(out + n, cap - n, _TRUNCATE,
                                 "# Line of Contact picture format (0 = 4:3 original, 1 = 16:9, 2 = 720p)\n");
    }
    for (k = 0; k < LGAME_NKEYS; k++) {
        if (!done[k]) {
            n += (size_t)_snprintf_s(out + n, cap - n, _TRUNCATE, "%s=%s\n", kKeys[k], vals[k]);
        }
    }
    if (u8_fopen_s(&f, path, "w") != 0 || !f) {
        free(out);
        return -1;
    }
    k = fwrite(out, 1, n, f) == n;
    fclose(f);
    free(out);
    return k ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* W402 LAUNCHER-PERGAME: eigene Einstellungen je Spiel                 */
/* ------------------------------------------------------------------ */
void lgame_cfg_path(const char *usercfg, int game, char *out, size_t cap)
{
    const char *a, *b, *sep;
    size_t dl;
    if (game != LGAME_LOC || !usercfg) {
        strcpy_s(out, cap, usercfg ? usercfg : "");
        return;
    }
    a = usercfg ? strrchr(usercfg, '\\') : NULL;
    b = usercfg ? strrchr(usercfg, '/') : NULL;
    sep = (a && b) ? (a > b ? a : b) : (a ? a : b);
    dl = sep ? (size_t)(sep - usercfg) + 1 : 0;
    if (_stricmp(usercfg + dl, "user.cfg") == 0 || !usercfg[dl]) {
        _snprintf_s(out, cap, _TRUNCATE, "%.*s%s", (int)dl, usercfg, LGAME_LOC_CFG_NAME);
    } else { /* andere Namen (Selbsttest, SB_USER_CFG): <name>_loc.cfg daneben */
        const char *dot = strrchr(usercfg + dl, '.');
        size_t bl = dot ? (size_t)(dot - usercfg) : strlen(usercfg);
        _snprintf_s(out, cap, _TRUNCATE, "%.*s_loc%s", (int)bl, usercfg, dot ? dot : ".cfg");
    }
}

static int file_exists_u8(const char *p)
{
    FILE *f = NULL;
    if (!p || !p[0] || u8_fopen_s(&f, p, "r") != 0 || !f) {
        return 0;
    }
    fclose(f);
    return 1;
}

int lgame_pergame_marked(const char *usercfg)
{
    FILE *f = NULL;
    char line[1200], v[64];
    int on = 0;
    if (!usercfg || u8_fopen_s(&f, usercfg, "r") != 0 || !f) {
        return 0;
    }
    while (fgets(line, sizeof line, f)) {
        const char *val = key_line(line, LGAME_KEY_PERGAME);
        if (val) {
            trim_val(val, v, sizeof v);
            on = atoi(v) != 0;
        }
    }
    fclose(f);
    return on;
}

/* Gehoert eine user.cfg-Zeile nur dem Launcher bzw. zu Steel Battalion (nicht in die LoC-Datei)? */
static int pergame_sb_only_line(const char *line)
{
    static const char *const kSbOnly[] = { "xbe_path", "media_root", "hdd_root", "game_image", "update_check" };
    const char *p = line;
    size_t i;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (strncmp(p, "launcher_", 9) == 0 || strncmp(p, "# launcher:", 11) == 0 ||
        strncmp(p, "# user.cfg", 10) == 0) {
        return 1;
    }
    for (i = 0; i < sizeof kSbOnly / sizeof kSbOnly[0]; i++) {
        if (key_line(p, kSbOnly[i])) {
            return 1;
        }
    }
    return 0;
}

int lgame_pergame_migrate(const char *usercfg, const char *loccfg)
{
    FILE *f = NULL, *o = NULL;
    char line[4096];
    lgame_state_t st;
    int ok = 1;
    if (!usercfg || !loccfg || !file_exists_u8(usercfg) || lgame_pergame_marked(usercfg)) {
        return 0; /* neu (noch keine Werte) oder schon uebernommen */
    }
    lgame_defaults(&st);
    if (!file_exists_u8(loccfg)) { /* nur kopieren, wenn es noch keine LoC-Datei gibt */
        if (u8_fopen_s(&f, usercfg, "r") != 0 || !f) {
            return -1;
        }
        if (u8_fopen_s(&o, loccfg, "w") != 0 || !o) {
            fclose(f);
            return -1;
        }
        fputs("# " LGAME_LOC_CFG_NAME " - Line of Contact settings (launcher). Steel Battalion uses user.cfg.\n", o);
        while (fgets(line, sizeof line, f)) {
            if (!pergame_sb_only_line(line)) {
                ok &= fputs(line, o) >= 0;
            }
        }
        fclose(f);
        ok &= fclose(o) == 0;
        if (!ok) {
            return -1;
        }
    }
    /* Markierung in user.cfg; loc_widescreen gehoert ab jetzt nur in die LoC-Datei */
    return lgame_cfg_save_ex(usercfg, &st, LGAME_K_PERGAME, LGAME_K_WIDE) == 0 ? 1 : -1;
}

/* ------------------------------------------------------------------ */
/* W414 LOC-DEFAULT-169/-FADE: 16:9 (Spielmodus) + Breitbild-Raender    */
/* "Fade out" 8 %/100 % als LoC-Standard, einmalige Umstellung je       */
/* user_loc.cfg (Markierung launcher_loc169=1; launcher_* liest der     */
/* Client nicht). user.cfg (SB) wird hier nie geschrieben.              */
/* ------------------------------------------------------------------ */
int lgame_loc169_marked(const char *loccfg)
{
    FILE *f = NULL;
    char line[1200], v[64];
    int on = 0;
    if (!loccfg || u8_fopen_s(&f, loccfg, "r") != 0 || !f) {
        return 0;
    }
    while (fgets(line, sizeof line, f)) {
        const char *val = key_line(line, LGAME_KEY_LOC169);
        if (val) {
            trim_val(val, v, sizeof v);
            on = atoi(v) != 0;
        }
    }
    fclose(f);
    return on;
}

/* render-Schluessel (unter "[render]" anhaengen): Raender, W465 gfx_loc_rev und Grafik-Preset-Schluessel.
 * Der Client ignoriert Abschnitte; der Kopf dient nur der Lesbarkeit. */
static int loc_render_key(const char *key)
{
    int k;
    if (strncmp(key, "edge_", 5) == 0 || strcmp(key, SB_GP_LOC_REV_KEY) == 0) {
        return 1;
    }
    for (k = 0; k < LGK_N; k++) {
        if (lcfg_gfx_owned(k) && strcmp(lcfg_gfx_key(k), key) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Schluessel ersetzen (erste Zeile, Doppelte entfernt) bzw. anhaengen; fehlende render-Schluessel mit
 * "[render]"-Kopf. Datei fehlt: nur mit create anlegen. 0 = ok, 1 = fehlt (nicht angelegt), -1 = Fehler. */
static int loc169_set_keys(const char *path, const char *const *keys, const char *const *vals, int n, int create)
{
    FILE *f = NULL;
    char line[1200];
    char *out;
    size_t o = 0, cap = 1024 * 1024;
    int done[48] = { 0 }, k, need_render = 0, ok;
    if (!path || n > 48) { /* W465: bis 48 (Optik-Schluessel der LoC-Umstellung) */
        return -1;
    }
    out = (char *)malloc(cap);
    if (!out) {
        return -1;
    }
    if (u8_fopen_s(&f, path, "r") == 0 && f) {
        while (fgets(line, sizeof line, f)) {
            size_t l;
            int skip = 0;
            for (k = 0; k < n; k++) {
                if (key_line(line, keys[k])) {
                    if (done[k]) {
                        skip = 1;
                    } else {
                        _snprintf_s(line, sizeof line, _TRUNCATE, "%s=%s\n", keys[k], vals[k]);
                        done[k] = 1;
                    }
                    break;
                }
            }
            if (skip) {
                continue;
            }
            l = strlen(line);
            if (o + l + 4096 >= cap) {
                fclose(f);
                free(out);
                return -1;
            }
            memcpy(out + o, line, l);
            o += l;
        }
        fclose(f);
        if (o && out[o - 1] != '\n') {
            out[o++] = '\n';
        }
    } else if (!create) {
        free(out);
        return 1;
    } else {
        o += (size_t)_snprintf_s(out + o, cap - o, _TRUNCATE, "# " LGAME_LOC_CFG_NAME
                                 " - Line of Contact settings (launcher). Steel Battalion uses user.cfg.\n");
    }
    for (k = 0; k < n; k++) {
        if (!done[k] && loc_render_key(keys[k])) {
            need_render = 1;
        }
    }
    if (need_render) {
        o += (size_t)_snprintf_s(out + o, cap - o, _TRUNCATE, "[render]\n");
    }
    for (k = 0; k < n; k++) { /* zuerst die render-Schluessel unter dem Kopf */
        if (!done[k] && loc_render_key(keys[k])) {
            o += (size_t)_snprintf_s(out + o, cap - o, _TRUNCATE, "%s=%s\n", keys[k], vals[k]);
            done[k] = 1;
        }
    }
    for (k = 0; k < n; k++) {
        if (!done[k]) {
            if (strcmp(keys[k], LGAME_KEY_LOC169) == 0) {
                o += (size_t)_snprintf_s(out + o, cap - o, _TRUNCATE,
                                         "# launcher: 16:9 + Fade out as Line of Contact default applied once\n");
            } else if (strcmp(keys[k], LGAME_KEY_CTRL040) == 0) { /* W438 */
                o += (size_t)_snprintf_s(out + o, cap - o, _TRUNCATE,
                                         "# launcher: controls reset to the 0.4.0 default layout once\n");
            } else if (strcmp(keys[k], LGAME_KEY_LOC_WIDE) == 0) {
                o += (size_t)_snprintf_s(out + o, cap - o, _TRUNCATE,
                                         "# Line of Contact picture format (0 = 4:3 original, 1 = 16:9, 2 = 720p)\n");
            }
            o += (size_t)_snprintf_s(out + o, cap - o, _TRUNCATE, "%s=%s\n", keys[k], vals[k]);
        }
    }
    if (u8_fopen_s(&f, path, "w") != 0 || !f) {
        free(out);
        return -1;
    }
    ok = fwrite(out, 1, o, f) == o;
    ok &= fclose(f) == 0;
    free(out);
    return ok ? 0 : -1;
}

int lgame_loc169_migrate(const char *loccfg)
{
    static const char *const kK[5] = { LGAME_KEY_LOC_WIDE, "edge_mode", "edge_fade_width", "edge_fade_strength",
                                       LGAME_KEY_LOC169 };
    char v[5][16];
    const char *pv[5];
    int k;
    if (!loccfg || !file_exists_u8(loccfg) || lgame_loc169_marked(loccfg)) {
        return 0; /* keine LoC-Datei (Standard gilt) oder schon umgestellt */
    }
    _snprintf_s(v[0], sizeof v[0], _TRUNCATE, "%d", LGAME_WIDE_169);
    _snprintf_s(v[1], sizeof v[1], _TRUNCATE, "%d", LGAME_LOC169_EDGE_MODE);
    _snprintf_s(v[2], sizeof v[2], _TRUNCATE, "%d", LGAME_LOC169_EDGE_W);
    _snprintf_s(v[3], sizeof v[3], _TRUNCATE, "%d", LGAME_LOC169_EDGE_S);
    strcpy_s(v[4], sizeof v[4], "1");
    for (k = 0; k < 5; k++) {
        pv[k] = v[k];
    }
    return loc169_set_keys(loccfg, kK, pv, 5, 0) == 0 ? 1 : -1;
}

int lgame_loc169_mark(const char *loccfg, int wide, int with_edges)
{
    static const char *const kK[5] = { LGAME_KEY_LOC_WIDE, LGAME_KEY_LOC169, "edge_mode", "edge_fade_width",
                                       "edge_fade_strength" };
    char v[5][16];
    const char *pv[5];
    int k;
    if (!loccfg) {
        return -1;
    }
    _snprintf_s(v[0], sizeof v[0], _TRUNCATE, "%d", lgame_wide_clamp(wide));
    strcpy_s(v[1], sizeof v[1], "1");
    _snprintf_s(v[2], sizeof v[2], _TRUNCATE, "%d", LGAME_LOC169_EDGE_MODE);
    _snprintf_s(v[3], sizeof v[3], _TRUNCATE, "%d", LGAME_LOC169_EDGE_W);
    _snprintf_s(v[4], sizeof v[4], _TRUNCATE, "%d", LGAME_LOC169_EDGE_S);
    for (k = 0; k < 5; k++) {
        pv[k] = v[k];
    }
    return loc169_set_keys(loccfg, kK, pv, with_edges ? 5 : 2, 1) == 0 ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* W465 LOC-ENHANCED: Grafik-Standard "Enhanced" in Line of Contact,    */
/* einmalige Umstellung je user_loc.cfg (Marke gfx_loc_rev).            */
/* ------------------------------------------------------------------ */
static int cfg_last_str(const char *path, const char *key, char *out, size_t cap);

int lgame_loc_rev(const char *loccfg)
{
    char v[64];
    return cfg_last_str(loccfg, SB_GP_LOC_REV_KEY, v, sizeof v) ? atoi(v) : 0;
}

int lgame_loc_gfx_migrate(const char *loccfg)
{
    const char *keys[48];
    const char *pv[48];
    char v[48][16];
    launcher_settings_t t;
    int k, n = 0, custom;
    int rev = loccfg ? lgame_loc_rev(loccfg) : 0;
    if (!loccfg || !file_exists_u8(loccfg) || rev >= SB_GP_LOC_REV) {
        return 0; /* keine LoC-Datei (Erststart setzt Enhanced) oder schon umgestellt */
    }
    memset(&t, 0, sizeof t);
    lcfg_gfx_apply_loc_look(&t); /* Sollwerte aus der Tabelle (nie hart kodiert) */
    {
        /* W476 LAUNCHER-CUSTOM-PRESET: ausdruecklich gewaehltes Custom (launcher_gfx_custom=1) - keine Umstellung
         * auf Enhanced/Original; Rev 0 nur die Marke, Rev 1/2 wie eigene Werte (shadow_sun + Marke). */
        char cv[16];
        custom = cfg_last_str(loccfg, LCFG_KEY_GFX_CUSTOM, cv, sizeof cv) && atoi(cv) != 0;
    }
    if (custom && rev == 0) {
        return lgame_loc_rev_mark(loccfg) == 0 ? 1 : -1;
    }
    if (rev == 1 || rev == 2) {
        /* W466: Marke 1 = W465-Enhanced ohne Schatten. W471: Marke 1/2 -> genau das alte Enhanced (sb_gp_enh_old)
         * wird das neue Enhanced, genau das alte Original (Spalte 0 ohne Schatten) wird Original mit den Schatten
         * des Spiels; sonst (eigene Werte) nur shadow_sun = 140 (bis W471 wirksam, wenn nicht in der Datei) + Marke. */
        launcher_settings_t c;
        char sv[64];
        int sun_in = cfg_last_str(loccfg, "shadow_sun", sv, sizeof sv);
        int enh = 1, orig = 1, col;
        lcfg_defaults(&c);
        lcfg_load_file(loccfg, &c);
        for (k = 0; k < LGK_NOPT; k++) {
            int r, cv;
            if (!lcfg_gfx_owned(k) || (r = sb_gp_find(lcfg_gfx_key(k))) < 0) {
                continue;
            }
            cv = lcfg_gfx_value(&c, k);
            if (k == LGK_FX0 + LFX_INTERP) {
                if (cv != (kSbGfxPreset[r].v[0] != 0)) { orig = 0; }
                if (cv != (sb_gp_enh_old(r, rev) != 0)) { enh = 0; }
                continue;
            }
            if (k != LSHX_SUN && cv != kSbGfxPreset[r].v[0]) { orig = 0; } /* Sonne ohne Schatten wirkungslos */
            if ((k != LSHX_SUN || (rev == 2 && sun_in)) && cv != sb_gp_enh_old(r, rev)) { enh = 0; }
        }
        if (custom) {
            enh = orig = 0; /* W476: ausdruecklich Custom bleibt Custom */
        }
        if (!enh && !orig) {
            if (sun_in) {
                return lgame_loc_rev_mark(loccfg) == 0 ? 1 : -1;
            }
            keys[n] = lcfg_gfx_key(LSHX_SUN);
            _snprintf_s(v[n], sizeof v[n], _TRUNCATE, "%d", SB_GP_SUN_REV2);
            n++;
        } else {
            col = enh ? SB_GP_ENHANCED : LGP_ORIGINAL;
            for (k = 0; k < LGK_NOPT && n < 46; k++) {
                if (!lcfg_gfx_owned(k)) {
                    continue;
                }
                keys[n] = lcfg_gfx_key(k);
                _snprintf_s(v[n], sizeof v[n], _TRUNCATE, "%d", lcfg_gfx_preset_value_loc(col, k, 1));
                n++;
            }
        }
        keys[n] = SB_GP_LOC_REV_KEY;
        _snprintf_s(v[n], sizeof v[n], _TRUNCATE, "%d", SB_GP_LOC_REV);
        n++;
        for (k = 0; k < n; k++) {
            pv[k] = v[k];
        }
        return loc169_set_keys(loccfg, keys, pv, n, 0) == 0 ? 1 : -1;
    }
    for (k = 0; k < LGK_NOPT && n < 46; k++) {
        if (!lcfg_gfx_owned(k)) {
            continue;
        }
        keys[n] = lcfg_gfx_key(k);
        _snprintf_s(v[n], sizeof v[n], _TRUNCATE, "%d", lcfg_gfx_value(&t, k));
        n++;
    }
    keys[n] = LGAME_KEY_LOC_SBLOOK;
    strcpy_s(v[n], sizeof v[n], "0");
    n++;
    keys[n] = SB_GP_LOC_REV_KEY;
    _snprintf_s(v[n], sizeof v[n], _TRUNCATE, "%d", SB_GP_LOC_REV);
    n++;
    for (k = 0; k < n; k++) {
        pv[k] = v[k];
    }
    return loc169_set_keys(loccfg, keys, pv, n, 0) == 0 ? 1 : -1;
}

int lgame_loc_rev_mark(const char *loccfg)
{
    static const char *const kK[1] = { SB_GP_LOC_REV_KEY };
    char v[16];
    const char *pv[1];
    if (!loccfg || !file_exists_u8(loccfg)) {
        return 1;
    }
    if (lgame_loc_rev(loccfg) == SB_GP_LOC_REV) {
        return 0;
    }
    _snprintf_s(v, sizeof v, _TRUNCATE, "%d", SB_GP_LOC_REV);
    pv[0] = v;
    return loc169_set_keys(loccfg, kK, pv, 1, 0) == 0 ? 0 : -1;
}

/* W599 LOC-ENH-MSAA: Marke gfx_msaa_rev (eigener Schluessel, unabhaengig von gfx_loc_rev). */
static int lgame_loc_msaa_rev(const char *loccfg)
{
    char v[64];
    return cfg_last_str(loccfg, SB_GP_MSAA_REV_KEY, v, sizeof v) ? atoi(v) : 0;
}

int lgame_loc_msaa_mark(const char *loccfg)
{
    static const char *const kK[1] = { SB_GP_MSAA_REV_KEY };
    char v[16];
    const char *pv[1];
    if (!loccfg || !file_exists_u8(loccfg)) {
        return 1;
    }
    if (lgame_loc_msaa_rev(loccfg) >= SB_GP_MSAA_REV) {
        return 0;
    }
    _snprintf_s(v, sizeof v, _TRUNCATE, "%d", SB_GP_MSAA_REV);
    pv[0] = v;
    return loc169_set_keys(loccfg, kK, pv, 1, 0) == 0 ? 0 : -1;
}

/* Einmal-Umstellung: Datei vorhanden, Marke fehlt. Passt die Optik (alle Preset-Werte) genau auf Enhanced oder Enhanced
 * Vivid, steht kein eigener MSAA-Wert in der Datei (aa_msaa fehlt oder 0), ist die interne Aufloesung 100 % und das
 * Preset nicht ausdruecklich Custom -> aa_msaa = 4. Sonst nur die Marke (eigene Werte bleiben). Rueckgabe wie
 * lgame_loc_gfx_migrate: 1 = Datei geaendert, 0 = nichts, -1 = Fehler. */
int lgame_loc_msaa_migrate(const char *loccfg)
{
    launcher_settings_t c;
    const char *keys[2] = { "aa_msaa", SB_GP_MSAA_REV_KEY };
    const char *pv[2];
    char v[2][16];
    char cv[16];
    int p, k, hit = 0;
    if (!loccfg || !file_exists_u8(loccfg) || lgame_loc_msaa_rev(loccfg) >= SB_GP_MSAA_REV) {
        return 0;
    }
    lcfg_defaults(&c);
    lcfg_load_file(loccfg, &c);
    if (lcfg_aa_msaa_clamp(c.aa_msaa) == 0 && lcfg_aa_ss_clamp(c.aa_ss) == 100 &&
        !(cfg_last_str(loccfg, LCFG_KEY_GFX_CUSTOM, cv, sizeof cv) && atoi(cv) != 0)) {
        for (p = SB_GP_ENHANCED; p <= (SB_GP_ENHANCED | SB_GP_V) && !hit; p += SB_GP_V) { /* W626: Enhanced, Enhanced + Vivid */
            int same = 1;
            for (k = 0; k < LGK_NOPT && same; k++) {
                if (lcfg_gfx_owned(k) && sb_gp_find(lcfg_gfx_key(k)) >= 0 &&
                    lcfg_gfx_value(&c, k) != lcfg_gfx_preset_value_loc(p, k, 1)) {
                    same = 0;
                }
            }
            hit = same;
        }
    }
    _snprintf_s(v[0], sizeof v[0], _TRUNCATE, "%d", SB_GP_MSAA_DEFAULT);
    _snprintf_s(v[1], sizeof v[1], _TRUNCATE, "%d", SB_GP_MSAA_REV);
    pv[0] = v[0];
    pv[1] = v[1];
    return loc169_set_keys(loccfg, hit ? keys : keys + 1, hit ? pv : pv + 1, hit ? 2 : 1, 0) == 0 ? hit : -1;
}

/* ------------------------------------------------------------------ */
/* W438 CTRL-RESET-040: einmaliger Steuerungs-Reset auf default_full    */
/* ------------------------------------------------------------------ */
/* Letzter Wert eines Schluessels (wie der Client: spaetere Zeile gewinnt). 1 = gefunden. */
static int cfg_last_str(const char *path, const char *key, char *out, size_t cap)
{
    FILE *f = NULL;
    char line[1200];
    int found = 0;
    out[0] = '\0';
    if (!path || u8_fopen_s(&f, path, "r") != 0 || !f) {
        return 0;
    }
    while (fgets(line, sizeof line, f)) {
        const char *val = key_line(line, key);
        if (val) {
            trim_val(val, out, cap);
            found = 1;
        }
    }
    fclose(f);
    return found;
}

int lgame_ctrl040_marked(const char *usercfg)
{
    char v[64];
    return cfg_last_str(usercfg, LGAME_KEY_CTRL040, v, sizeof v) && atoi(v) != 0;
}

int lgame_ctrl040_mark(const char *usercfg)
{
    static const char *const kK[1] = { LGAME_KEY_CTRL040 };
    static const char *const kV[1] = { "1" };
    int r;
    if (!usercfg || !file_exists_u8(usercfg)) {
        return 1;
    }
    if (lgame_ctrl040_marked(usercfg)) {
        return 0;
    }
    r = loc169_set_keys(usercfg, kK, kV, 1, 0);
    return r == 0 ? 0 : -1;
}

int lgame_ctrl040_reset(const char *usercfg, const char *loccfg, char *prev_sb, size_t cap_sb, char *prev_loc,
                        size_t cap_loc)
{
    static const char *const kP[1] = { "input_profile" };
    static const char *const kV[1] = { LGAME_CTRL040_PROFILE };
    char sb[96], lc[96];
    int r = 0;
    if (prev_sb && cap_sb) {
        prev_sb[0] = '\0';
    }
    if (prev_loc && cap_loc) {
        prev_loc[0] = '\0';
    }
    if (!usercfg || !file_exists_u8(usercfg) || lgame_ctrl040_marked(usercfg)) {
        return 0; /* neue Installation (Standard gilt schon) oder schon zurueckgesetzt */
    }
    (void)cfg_last_str(usercfg, "input_profile", sb, sizeof sb);
    if (_stricmp(sb, LGAME_CTRL040_PROFILE) != 0) {
        if (loc169_set_keys(usercfg, kP, kV, 1, 0) != 0) {
            return -1;
        }
        r |= 1;
    }
    lc[0] = '\0';
    if (loccfg && file_exists_u8(loccfg)) {
        (void)cfg_last_str(loccfg, "input_profile", lc, sizeof lc);
        if (_stricmp(lc, LGAME_CTRL040_PROFILE) != 0) {
            if (loc169_set_keys(loccfg, kP, kV, 1, 0) != 0) {
                return -1;
            }
            r |= 2;
        }
    }
    if (lgame_ctrl040_mark(usercfg) != 0) {
        return -1;
    }
    if (prev_sb && cap_sb && (r & 1)) {
        strncpy_s(prev_sb, cap_sb, sb, _TRUNCATE);
    }
    if (prev_loc && cap_loc && (r & 2)) {
        strncpy_s(prev_loc, cap_loc, lc, _TRUNCATE);
    }
    return r ? r : 0x100;
}

void lgame_loc_dir(const char *base, char *out, size_t cap)
{
    size_t n = base ? strlen(base) : 0;
    int sep = n && (base[n - 1] == '\\' || base[n - 1] == '/');
    _snprintf_s(out, cap, _TRUNCATE, "%s%sloc", base ? base : "", (n && !sep) ? "\\" : "");
}

int lgame_classify(int xbe_ok, uint32_t title_id)
{
    if (!xbe_ok) {
        return LGAME_IMG_UNREADABLE;
    }
    switch (title_id) {
    case LGAME_TID_LOC: return LGAME_IMG_LOC;
    case LGAME_TID_LOC_JP: return LGAME_IMG_LOC_JP;
    case LGAME_TID_SB: return LGAME_IMG_SB;
    default: return LGAME_IMG_OTHER;
    }
}

/* W353 LOC-DURCHSTICH: Freigabe des LoC-Starts je Ausgabe. Interne Ausgabe: frei.
 * Community: mit CMake SB_LOC_PLAY (W389 RELEASE-030: seit 0.3.0 Standard an, LoC fuer alle, Nutzerentscheid
 * 20.11.); -DSB_LOC_PLAY=OFF = Notschalter, LoC-Start grau wie bis 0.2.x. Hinweis: Die Sperre ist Bedienung, keine Sicherheitsgrenze (der
 * Client startet LoC mit loc_boot=1 in jeder Ausgabe). */
#if defined(SB_EDITION_COMMUNITY) && SB_EDITION_COMMUNITY
#if defined(SB_LOC_PLAY) && SB_LOC_PLAY
#define LGAME_LOC_BUILD_READY 1
#else
#define LGAME_LOC_BUILD_READY 0
#endif
#else
#define LGAME_LOC_BUILD_READY 1
#endif

int lgame_loc_build_ready(void)
{
    return LGAME_LOC_BUILD_READY;
}

int lgame_loc_client_ready(void)
{
    char v[8];
    /* Test-Haken (W276): SB_TEST_LOC_READY=1 frei, W353: =0 gesperrt (Sperrtexte in jeder Ausgabe pruefbar) */
    if (u8_GetEnv("SB_TEST_LOC_READY", v, sizeof v) > 0) {
        if (v[0] == '1') {
            return 1;
        }
        if (v[0] == '0') {
            return 0;
        }
    }
    return LGAME_LOC_BUILD_READY;
}

void lgame_check_xbe(const uint8_t *xbe, size_t n, lgame_img_t *out)
{
    sb_gamever_t gv;
    memset(out, 0, sizeof *out);
    memset(&gv, 0, sizeof gv);
    sb_gamever_check(xbe, n, &gv);
    out->kind = lgame_classify(gv.xbe_ok, gv.title_id);
    if (gv.xbe_ok) {
        out->title_id = gv.title_id;
        out->region = gv.region;
        out->version = gv.version;
    }
    strcpy_s(out->sha256, sizeof out->sha256, gv.sha256);
    out->startable = out->kind == LGAME_IMG_LOC && lgame_loc_client_ready();
    /* W384 (GH #52): Client startet nur bekannte LoC-Fassungen (sb_gamever_loc_variant) */
    out->ver_unknown = out->kind == LGAME_IMG_LOC && gv.xbe_ok && !sb_gamever_loc_variant(gv.sha256);
}

static int read_file_u8(const char *path_u8, uint8_t **buf, size_t *n)
{
    FILE *f = NULL;
    long len;
    *buf = NULL;
    *n = 0;
    if (u8_fopen_s(&f, path_u8, "rb") != 0 || !f) {
        return 1;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (len = ftell(f)) <= 0 || len > 256L * 1024 * 1024 ||
        fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return 1;
    }
    *buf = (uint8_t *)malloc((size_t)len);
    if (!*buf || fread(*buf, 1, (size_t)len, f) != (size_t)len) {
        fclose(f);
        free(*buf);
        *buf = NULL;
        return 1;
    }
    fclose(f);
    *n = (size_t)len;
    return 0;
}

/* W897: default.xbe eines Abbilds/Ordners bzw. eine .xbe lesen (nur lesend). 0 = ok (*xb mit free freigeben),
 * -1 (kein Pfad = LGAME_IMG_NONE) bzw. LGAME_IMG_MISSING/UNREADABLE sonst. Ein Weg fuer lgame_loc_check und den Hangar
 * (Werkstabelle). */
int lgame_xbe_bytes(const char *path_u8, uint8_t **xbo, size_t *xno)
{
    unsigned long a;
    uint8_t *xb = NULL;
    size_t xn = 0;
    size_t pl;
    *xbo = NULL;
    *xno = 0;
    if (!path_u8 || !path_u8[0]) return -1;
    a = u8_GetFileAttributes(path_u8);
    if (a == INVALID_FILE_ATTRIBUTES) return LGAME_IMG_MISSING;
    pl = strlen(path_u8);
    if (a & FILE_ATTRIBUTE_DIRECTORY) { /* entpackter Ordner */
        char p[1100];
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s%sdefault.xbe", path_u8,
                    (path_u8[pl - 1] == '\\' || path_u8[pl - 1] == '/') ? "" : "\\");
        if (read_file_u8(p, &xb, &xn) != 0) return LGAME_IMG_UNREADABLE;
    } else if (pl > 4 && _stricmp(path_u8 + pl - 4, ".xbe") == 0) { /* Programmdatei */
        if (read_file_u8(path_u8, &xb, &xn) != 0) return LGAME_IMG_UNREADABLE;
    } else { /* Abbild (ISO/xiso, nur lesend) */
        char acp[1100], e[320];
        uint32_t n32 = 0;
        iso_vfs_t *v;
        u8_to_acp(path_u8, acp, sizeof acp);
        v = iso_vfs_open(acp, e, sizeof e);
        if (!v) return LGAME_IMG_UNREADABLE;
        if (iso_vfs_read_all(v, "default.xbe", &xb, &n32) != 0) {
            iso_vfs_close(v);
            return LGAME_IMG_UNREADABLE;
        }
        iso_vfs_close(v);
        xn = n32;
    }
    *xbo = xb;
    *xno = xn;
    return 0;
}

int lgame_loc_check(const char *path_u8, lgame_img_t *out)
{
    uint8_t *xb = NULL;
    size_t xn = 0;
    int rc;
    memset(out, 0, sizeof *out);
    rc = lgame_xbe_bytes(path_u8, &xb, &xn);
    if (rc != 0) {
        out->kind = rc < 0 ? LGAME_IMG_NONE : rc;
        return out->kind;
    }
    lgame_check_xbe(xb, xn, out);
    free(xb);
    return out->kind;
}

int lgame_img_msg(const lgame_img_t *r, const char *path_u8, char *msg, size_t cap)
{
    const char *p = path_u8 ? path_u8 : "";
    switch (r->kind) {
    case LGAME_IMG_NONE:
        strncpy_s(msg, cap, LT("gui.loc_img_none"), _TRUNCATE);
        return 0;
    case LGAME_IMG_MISSING:
        _snprintf_s(msg, cap, _TRUNCATE, LT("gui.loc_img_missing"), p);
        return 2;
    case LGAME_IMG_UNREADABLE:
        _snprintf_s(msg, cap, _TRUNCATE, LT("gui.loc_img_unreadable"), p);
        return 2;
    case LGAME_IMG_LOC:
        if (r->ver_unknown && r->startable) { /* W384: z. B. Titel-Update eingespielt */
            _snprintf_s(msg, cap, _TRUNCATE, LT("gui.loc_img_ver"), r->title_id);
            return 3;
        }
        _snprintf_s(msg, cap, _TRUNCATE,
                    LT(r->startable ? "gui.loc_img_ok_ready" : "gui.loc_img_ok"), r->title_id);
        return 1;
    case LGAME_IMG_LOC_JP:
        _snprintf_s(msg, cap, _TRUNCATE, LT("gui.loc_img_jp"), r->title_id);
        return 3;
    case LGAME_IMG_SB:
        strncpy_s(msg, cap, LT("gui.loc_img_sb"), _TRUNCATE);
        return 3;
    default:
        _snprintf_s(msg, cap, _TRUNCATE, LT("gui.loc_img_other"), r->title_id);
        return 2;
    }
}

/* ';' im Pfad fuer hcfg_apply_set maskieren (ACP-Text anhaengen). */
static void loc_set_cat_esc(char *set, size_t cap, const char *v)
{
    size_t n = strlen(set);
    for (; *v && n + 3 < cap; v++) {
        if (*v == ';') {
            set[n++] = '\\';
        }
        set[n++] = *v;
    }
    set[n] = '\0';
}

void lgame_loc_image_set(const char *img_u8, char *set, size_t cap, char *xbe_u8, size_t xcap)
{
    char dir[1024], xbe[1100], acp[1200];
    strcpy_s(set, cap, "loc_boot=1;game_image=");
    if (img_u8 && img_u8[0] && lcfg_image_as_folder(img_u8, dir, sizeof dir, xbe, sizeof xbe)) {
        /* Ordner-Modus: game_image leer (ueberschreibt auch das SB-Abbild aus user.cfg) */
        strcat_s(set, cap, ";xbe_path=");
        u8_to_acp(xbe, acp, sizeof acp);
        loc_set_cat_esc(set, cap, acp);
        strcat_s(set, cap, ";media_root=");
        u8_to_acp(dir, acp, sizeof acp);
        loc_set_cat_esc(set, cap, acp);
        strcpy_s(xbe_u8, xcap, xbe);
        return;
    }
    u8_to_acp(img_u8 ? img_u8 : "", acp, sizeof acp);
    loc_set_cat_esc(set, cap, acp);
    strcpy_s(xbe_u8, xcap, img_u8 ? img_u8 : "");
}

int lgame_loc_start_gate(const lgame_img_t *r, char *msg, size_t cap)
{
    if (!lgame_loc_client_ready()) {
        strncpy_s(msg, cap, LT("gui.loc_soon"), _TRUNCATE);
        return 1;
    }
    if (!r || r->kind != LGAME_IMG_LOC) {
        strncpy_s(msg, cap, LT("gui.loc_start_noimg"), _TRUNCATE);
        return 1;
    }
    if (r->ver_unknown) { /* W384 (GH #52): Client wuerde mit "nicht unterstuetzt" abbrechen */
        _snprintf_s(msg, cap, _TRUNCATE, LT("gui.loc_img_ver"), r->title_id);
        return 1;
    }
    msg[0] = '\0';
    return 0;
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_games_test.inc"
#endif
