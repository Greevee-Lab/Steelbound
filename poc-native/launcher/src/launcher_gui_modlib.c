/* launcher_gui_modlib.c - W894 MODS (Nutzer 14.12.): Mods > Library - alles Heruntergeladene bzw. Importierte an einer
 * Stelle, Anwenden bleibt in den Fachbereichen.
 *
 *  - Liste aller Pakete (Filter All / Texture packs / Controls / VT configurations): Texturpakete des Spiels werden aus
 *    packs.json abgebildet (keine Kopie), Steuerungen und VT-Pakete stehen in der Library-Ablage (launcher_modlib.c).
 *    Je Zeile Art, Name, Autor, Version/Datum, Quelle (GameBanana / lokale Datei / lokaler Ordner), Status ("In use":
 *    Pack an, Steuerung = gewaehltes Profil, VT-Paket zuletzt angewendet; "Update available" nach der Pruefung).
 *  - Use...: springt in den Fachbereich und waehlt den Eintrag dort (Packs: Zeile; Controls: Profil; VT configuration:
 *    Auswahl-Dialog wie beim Import). Check for updates (Netz nur auf Knopfdruck), Download update, View on GameBanana,
 *    Remove (Rueckfrage je Art; Steuerung mit zwei Wegen: nur Library / auch das Profil loeschen).
 *  - "Mod manager..." auf Packs (Leiste unter den Karten) und die gleichnamigen Knoepfe in Controls / VT configuration
 *    oeffnen Mods > Browse mit der passenden Art. "Apply from library..." auf der Karte VT configuration.
 *  - Einmalige Uebernahme bestehender Daten (mlib_migrate): vorhandene eigene Profile user_* (Importe und eigene, der
 *    Launcher kann sie nicht unterscheiden) als lokale Steuerungs-Eintraege ohne Kopie, eine eigene aktive
 *    VT-Konfiguration als lokales VT-Paket (in use). Texturpakete brauchen keine Uebernahme. Nichts wird geloescht.
 * Kein Netz in diesem Teil (ausser ueber launcher_gui_gbanana.c auf Knopfdruck). ASCII-Quelltext, Texte gui.ml_*. */
#include "launcher_gui_int.h"
#include "launcher_modlib.h"
#include "launcher_wpjson.h"
#include "launcher_ctrl.h"
#include <ctype.h>
#include <time.h>
#include <shellapi.h>

void wpx_dir(wchar_t *out, size_t cap); /* launcher_gui_wpshare.c */

/* MLS_OWN: eigenes Profil aus der Uebernahme (Nachtrag 1: "Your own layout", Remove nur aus der Library) */
enum { MLS_LOCAL = 0, MLS_GB, MLS_FOLDER, MLS_OWN, MLS_BUNDLED }; /* W895: BUNDLED = mit Steelbound ausgeliefert */
typedef struct {
    int kind;                   /* LGB_KIND_PACK / CONTROLS / LOADOUT */
    char name[128], author[128], version[40];
    long long date;
    int src;                    /* MLS_* */
    int mod_id, file_id;
    char file_name[164];
    int in_use, update, newest; /* newest: neuester Eintrag dieses Mods (nur dort "Update available") */
    int pack_idx;
    char pack_file[300];
    char id[LML_ID_MAX];
    char profile[64];
    int profile_ok, has_payload;
    int changed;                /* Profildatei weicht vom MD5 beim Anlegen ab (eigene Aenderung oder fremdes Profil) */
    long long added;            /* N2: in die Library gekommen (Sortierung "Recently added"; Packs: Installation) */
} ml_row_t;

/* W894 Nachtrag 2: Sortierung der Library (lokal) */
enum { ML_SORT_ADDED = 0, ML_SORT_NAME, ML_SORT_KIND, ML_SORT_INUSE, ML_SORT_UPD, ML_SORT_N };
static const char *const kMlSortKey[ML_SORT_N] = { "gui.ml_sort_added", "gui.ml_sort_name", "gui.ml_sort_kind",
                                                   "gui.ml_sort_inuse", "gui.ml_sort_upd" };

#define ML_MAXROWS (PK_MAXN + 4 * LML_MAX) /* W928: vier Library-Arten */
static struct {
    ml_row_t r[ML_MAXROWS];
    int n;
    int vis[ML_MAXROWS], nvis;
    int filter;                 /* ML_KIND_ALL oder LGB_KIND_* (Segment-Leiste) */
    int sort;                   /* N2: ML_SORT_* */
    char query[128];            /* N2: Suche (Name/Autor, lokal) */
    int sel;                    /* Index in r[] */
    lml_item_t cache[4][LML_MAX]; /* 0 Steuerungen, 1 VT-Pakete, 2 Farben (W897 2c), 3 Insignien (W928) (Library-Ablage) */
    int ncache[4], cached;
    char last_vt[LML_ID_MAX];
    lml_bundled_t bl[LML_BUNDLED_MAX]; /* W895: data/bundled_mods.json */
    int nbl, bsynced;
} M = { .filter = ML_KIND_ALL, .sel = -1 };


/* ------------------------------------------------------------------ Ablage */
int mlib_root(char *out, size_t cap)
{
    char pj[1100], *s;
    out[0] = 0;
    packs_json_path(pj, sizeof pj); /* <Packs-Ordner>/packs.json (auch SB_PACKS_DIR) */
    for (s = pj; *s; s++) {
        if (*s == '\\') *s = '/';
    }
    s = strrchr(pj, '/');
    if (!s) return 1;
    *s = '\0';
    if (_snprintf_s(out, cap, _TRUNCATE, "%s/mods", pj) < 0) { /* Nachtrag 1 (9): nie ein abgeschnittener Ordner */
        out[0] = 0;
        return 1;
    }
    return 0;
}

static void ml_use_label(void);

/* ------------------------------------------------------------------ W895: mitgelieferte Mods */
static void ml_data_dir(char *out, size_t cap)
{
    if (g_mlib_test_data[0]) {
        w_to_u8(g_mlib_test_data, out, (int)cap);
        return;
    }
    _snprintf_s(out, cap, _TRUNCATE, "%s/data", g_client_dir);
}

/* bundled_mods.json lesen (streng, lml_bundled_parse) und MD5 der ausgelieferten Dateien bestimmen. 1 = gelesen (auch
 * leere Liste), 0 = fehlt/ungueltig - R1: dann kein Abgleich, vorhandene bundled-Eintraege (in use) bleiben */
static int ml_bundled_load(void)
{
    static char buf[LML_ENTRY_MAX];
    char d[1200], p[1300];
    FILE *f = NULL;
    size_t n = 0;
    int i, k;
    M.nbl = 0;
    if (g_in_gui_selftest && !g_mlib_test_data[0]) return 0; /* Selbsttests ohne eigene Daten: keine mitgelieferten Mods */
    ml_data_dir(d, sizeof d);
    if (_snprintf_s(p, sizeof p, _TRUNCATE, "%s/bundled_mods.json", d) < 0 || u8_fopen_s(&f, p, "rb") != 0 || !f) {
        fprintf(stderr, "launcher: mods: data/bundled_mods.json missing - bundled entries left as they are\n");
        return 0;
    }
    n = fread(buf, 1, sizeof buf, f);
    k = !feof(f) && fgetc(f) != EOF; /* groesser als erlaubt */
    fclose(f);
    k = k ? -1 : lml_bundled_parse(buf, n, M.bl, LML_BUNDLED_MAX);
    if (k < 0) {
        fprintf(stderr, "launcher: mods: data/bundled_mods.json invalid - bundled entries left as they are\n");
        return 0;
    }
    for (i = 0; i < k; i++) {
        if (_snprintf_s(p, sizeof p, _TRUNCATE, "%s/mods/%s", d, M.bl[i].file) < 0 || !lgb_md5_file(p, M.bl[i].ship_md5))
            M.bl[i].ship_md5[0] = 0; /* Datei fehlt: kein Abgleich (vorhandener Eintrag bleibt) */
    }
    M.nbl = k;
    return 1;
}

/* einmal je Start (bzw. nach mlib_bundled_reset): Ablage an die ausgelieferten Mods angleichen. Nie in Bild-Laeufen mit
 * echter Ablage (wie mlib_prepare); nichts wird auf Piloten angewendet */
static void ml_bundled_sync(const char *root)
{
    char env[16], d[1200];
    M.bsynced = 1;
    if (!ml_bundled_load()) return; /* R1: fehlt/ungueltig != leere Liste - nichts entfernen */
    if (g_o.shot && !g_in_gui_selftest && u8_GetEnv("SB_PACKS_DIR", env, sizeof env) <= 0) return;
    ml_data_dir(d, sizeof d);
    lml_bundled_sync(root, d, M.bl, M.nbl, (long long)time(NULL), lgb_md5_file);
}

void mlib_bundled_reset(void) /* Selbsttest: naechster Zugriff liest bundled_mods.json neu und gleicht ab */
{
    M.bsynced = 0;
    M.cached = 0;
}

static void ml_cache_load(void)
{
    char root[1100];
    int bad;
    M.ncache[0] = M.ncache[1] = M.ncache[2] = M.ncache[3] = 0;
    M.last_vt[0] = 0;
    M.cached = 1;
    if (mlib_root(root, sizeof root)) return;
    if (!M.bsynced) ml_bundled_sync(root);
    M.ncache[0] = lml_scan(root, LML_K_CONTROLS, M.cache[0], LML_MAX, &bad);
    M.ncache[1] = lml_scan(root, LML_K_VTCONFIG, M.cache[1], LML_MAX, &bad);
    M.ncache[2] = lml_scan(root, LML_K_COLORS, M.cache[2], LML_MAX, &bad);
    M.ncache[3] = lml_scan(root, LML_K_INSIG, M.cache[3], LML_MAX, &bad); /* W928 */
    lml_last_get(root, M.last_vt, sizeof M.last_vt);
}

static int ml_profile_path(const char *p, char *pp, size_t cap)
{
    return p[0] && lml_profile_ok(p) && lctrl_input_profile_path(g_client_dir, p, pp, cap) == 0;
}

static int ml_profile_exists(const char *p)
{
    char pp[1200];
    return ml_profile_path(p, pp, sizeof pp) && u8_GetFileAttributes(pp) != INVALID_FILE_ATTRIBUTES;
}

/* MD5 der Profildatei (Nachtrag 1: beim Anlegen in entry.json, vor Use/Delete verglichen); 0 = nicht lesbar */
static int ml_profile_md5(const char *p, char md5[33])
{
    char pp[1200];
    md5[0] = 0;
    if (!ml_profile_path(p, pp, sizeof pp) || !lgb_md5_file(pp, md5)) {
        md5[0] = 0;
        return 0;
    }
    return 1;
}

/* Profil weicht vom Stand beim Anlegen ab (nur wenn beides bekannt) */
static int ml_profile_changed(const lml_entry_t *e)
{
    char md5[33];
    return e->profile[0] && e->profile_md5[0] && ml_profile_md5(e->profile, md5) && strcmp(md5, e->profile_md5) != 0;
}

int mlib_profile_named(const char *profile)
{
    int i;
    if (!profile || !profile[0]) return 0;
    if (!M.cached) ml_cache_load();
    for (i = 0; i < M.ncache[0]; i++) {
        if (_stricmp(M.cache[0][i].e.profile, profile) == 0) return 1; /* Dateinamen: Gross/klein egal */
    }
    return 0;
}

static int ml_cache_find(const char *id) /* Steuerungs-Eintrag im Cache, -1 = fehlt */
{
    int i;
    for (i = 0; i < M.ncache[0]; i++) {
        if (strcmp(M.cache[0][i].id, id) == 0) return i;
    }
    return -1;
}

/* Nachtrag 1 (2): ein geloeschtes Profil nennt kein Eintrag mehr (sonst zeigte ein spaeteres gleichnamiges Profil
 * "in use", Use... waehlte es und Delete layout loeschte es) */
static void ml_profile_forget(const char *profile)
{
    char root[1100];
    int i;
    if (!profile[0] || mlib_root(root, sizeof root)) return;
    ml_cache_load();
    for (i = 0; i < M.ncache[0]; i++) {
        if (_stricmp(M.cache[0][i].e.profile, profile) == 0) {
            lml_entry_t e = M.cache[0][i].e;
            if (e.src == LML_SRC_MIGRATED) { /* nur ein Verweis auf das eigene Profil: ohne Profil kein Eintrag */
                lml_remove(root, LML_K_CONTROLS, M.cache[0][i].id);
                continue;
            }
            e.profile[0] = 0;
            e.profile_md5[0] = 0;
            lml_update(root, LML_K_CONTROLS, M.cache[0][i].id, &e);
        }
    }
    M.cached = 0;
}

int mlib_has_gb(int kind, int mod_id)
{
    int c = kind == LGB_KIND_CONTROLS ? 0 : kind == LGB_KIND_LOADOUT ? 1 : kind == LGB_KIND_COLORS ? 2 : kind == LGB_KIND_INSIG ? 3 : -1, i;
    if (c < 0 || mod_id <= 0) return 0;
    if (!M.cached) ml_cache_load();
    for (i = 0; i < M.ncache[c]; i++) {
        if (M.cache[c][i].e.src == LML_SRC_GB && M.cache[c][i].e.mod_id == mod_id) return 1;
    }
    return 0;
}

/* W895: mitgelieferter Eintrag mit dieser GameBanana-Mod-ID (auch ausgeblendet) */
int mlib_bundled_mod(int kind, int mod_id)
{
    const int c = kind == LGB_KIND_CONTROLS ? LML_K_CONTROLS : kind == LGB_KIND_LOADOUT ? LML_K_VTCONFIG : 0;
    int i;
    if (!c || mod_id <= 0) return 0;
    if (!M.cached) ml_cache_load();
    for (i = 0; i < M.nbl; i++) {
        if (M.bl[i].kind == c && M.bl[i].gb_mod == mod_id) return 1;
    }
    return 0;
}

/* W895: erste mitgelieferte VT-Konfiguration (Community-Standard): Pfad der Library-Kopie (sonst der ausgelieferten
 * Datei), Library-id ("" ohne Eintrag) und Version. 1 = vorhanden */
int mlib_bundled_vt(char *path, size_t cap, char *id, size_t icap, char *ver, size_t vcap)
{
    char root[1100], d[1200], t[LML_ID_MAX];
    int i, k;
    if (!M.cached) ml_cache_load();
    path[0] = 0;
    if (id && icap) id[0] = 0;
    if (ver && vcap) ver[0] = 0;
    for (i = 0; i < M.nbl; i++) {
        if (M.bl[i].kind != LML_K_VTCONFIG) continue;
        if (ver && vcap) strcpy_s(ver, vcap, M.bl[i].mod_version);
        _snprintf_s(t, sizeof t, _TRUNCATE, "bundled-%d", M.bl[i].no);
        for (k = 0; k < M.ncache[1]; k++) {
            if (!strcmp(M.cache[1][k].id, t) && M.cache[1][k].has_payload && !mlib_root(root, sizeof root)) {
                lml_payload_path(root, LML_K_VTCONFIG, t, path, cap);
                if (path[0] && id && icap) strcpy_s(id, icap, t);
            }
        }
        if (!path[0]) { /* Ablage unbrauchbar: die ausgelieferte Datei selbst (nur lesen) */
            ml_data_dir(d, sizeof d);
            if (!M.bl[i].ship_md5[0] || _snprintf_s(path, cap, _TRUNCATE, "%s/mods/%s", d, M.bl[i].file) < 0) path[0] = 0;
        }
        return path[0] != 0;
    }
    return 0;
}

int mlib_gb_profile(int mod_id, int file_id, char *prof, size_t cap)
{
    int i;
    if (!M.cached) ml_cache_load();
    for (i = 0; i < M.ncache[0]; i++) {
        const lml_entry_t *e = &M.cache[0][i].e;
        if (e->src == LML_SRC_GB && e->mod_id == mod_id && e->file_id == file_id && ml_profile_exists(e->profile)) {
            strcpy_s(prof, cap, e->profile);
            return 1;
        }
    }
    return 0;
}

int mlib_gb_origins(lgb_origin_t *out, int cap)
{
    int n = 0, c, i, k;
    if (!M.cached) ml_cache_load();
    for (c = 0; c < 3; c++) {
        if (c >= 1 && g_game != LGAME_LOC) continue; /* VT-Pakete und Farben nur in LoC */
        for (i = 0; i < M.ncache[c]; i++) {
            const lml_entry_t *e = &M.cache[c][i].e;
            int at = -1;
            if (e->src != LML_SRC_GB) continue;
            for (k = 0; k < n; k++) {
                if (out[k].mod_id == e->mod_id) at = k;
            }
            if (at < 0) {
                if (n >= cap) continue;
                at = n++;
                memset(&out[at], 0, sizeof out[at]);
            } else if (out[at].t_file > e->file_date ||
                       (out[at].t_file == e->file_date && out[at].file_id >= e->file_id)) {
                continue; /* schon ein neuerer Eintrag dieses Mods */
            }
            out[at].mod_id = e->mod_id;
            out[at].file_id = e->file_id;
            out[at].t_file = e->file_date;
            strcpy_s(out[at].md5, sizeof out[at].md5, e->md5);
            strcpy_s(out[at].file_name, sizeof out[at].file_name, e->file_name);
        }
    }
    for (i = 0; i < M.nbl; i++) { /* W895: mitgelieferte Mods mit GameBanana-ID (ohne geladene GameBanana-Datei) */
        const lml_bundled_t *b = &M.bl[i];
        int seen = 0;
        if (b->gb_mod <= 0 || (!b->gb_file && !b->gb_md5[0]) || (b->kind == LML_K_VTCONFIG && g_game != LGAME_LOC))
            continue; /* ohne Datei-ID und MD5 ist "neuer" nicht bestimmbar */
        for (k = 0; k < n; k++) seen |= out[k].mod_id == b->gb_mod;
        if (seen || n >= cap) continue;
        memset(&out[n], 0, sizeof out[n]);
        out[n].mod_id = b->gb_mod;
        out[n].file_id = b->gb_file;
        strcpy_s(out[n].md5, sizeof out[n].md5, b->gb_md5);
        strcpy_s(out[n].file_name, sizeof out[n].file_name, b->file);
        n++;
    }
    return n;
}

/* gemeinsamer Teil: Eintrag aus Herkunft/Namen fuellen. Nachtrag 1 (1): Namen aus dem Dateinamen nur ueber
 * lml_file_title (beliebig lange Pfade, Schnitt an UTF-8-Zeichengrenzen) - vorher strcpy_s in einen festen Puffer */
static void ml_fill_entry(lml_entry_t *e, int kind, int loc, const char *src_file, const char *ext, const char *name,
                          const char *author, const char *version, const lgb_origin_t *gb)
{
    int i;
    memset(e, 0, sizeof *e);
    e->kind = kind;
    e->loc = loc;
    if (name && name[0]) lml_name_clean(name, e->name, sizeof e->name, 80);
    else lml_file_title(src_file, ext, e->name, sizeof e->name, 80);
    if (!lwj_head_ok(LWJ_F_NAME, e->name)) strcpy_s(e->name, sizeof e->name, LT(kind == LML_K_CONTROLS ? "gui.ml_kind_ctrl" : "gui.ml_kind_vt"));
    lml_name_clean(author ? author : "", e->author, sizeof e->author, 80);
    for (i = 0; version && version[i] && i < 32; i++) {
        e->mod_version[i] = (unsigned char)version[i] >= 0x20 && (unsigned char)version[i] < 0x7F ? version[i] : '?';
    }
    e->mod_version[i] = 0;
    e->added = (long long)time(NULL);
    if (gb && gb->mod_id > 0 && gb->file_id > 0) {
        e->src = LML_SRC_GB;
        e->mod_id = gb->mod_id;
        e->file_id = gb->file_id;
        e->file_date = gb->t_file > 0 && gb->t_file < 4102444800LL ? gb->t_file : 0;
        for (i = 0; i < 32 && gb->md5[i]; i++) {
            const char ch = (char)tolower((unsigned char)gb->md5[i]);
            e->md5[i] = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ? ch : '0';
        }
        for (; i < 32; i++) e->md5[i] = '0';
        e->md5[32] = 0;
        lml_name_clean(gb->file_name, e->file_name, sizeof e->file_name, 160);
    } else {
        e->src = LML_SRC_LOCAL;
        lml_file_title(src_file, "", e->file_name, sizeof e->file_name, 160);
    }
}

int mlib_add_controls(const char *src_file, const char *profile, const char *name, const char *author,
                      const char *version, const lgb_origin_t *gb, int loc, char *id, size_t cap)
{
    char root[1100];
    lml_entry_t e;
    int rc;
    if (!src_file || !src_file[0]) return 1;
    ml_fill_entry(&e, LML_K_CONTROLS, loc ? 1 : 0, src_file, ".sbcontrols", name, author, version, gb);
    if (profile && lml_profile_ok(profile)) {
        strcpy_s(e.profile, sizeof e.profile, profile);
        ml_profile_md5(profile, e.profile_md5); /* Stand beim Anlegen */
    }
    if (mlib_root(root, sizeof root)) return 1;
    rc = lml_add(root, &e, src_file, id, cap);
    M.cached = 0;
    return rc == LML_OK ? 0 : 1;
}

int mlib_add_vtconfig(const char *src_file, const char *name, const char *author, const lgb_origin_t *gb, char *id,
                      size_t cap)
{
    char root[1100], md5[33], pm[33], pp[1300];
    lml_entry_t e;
    int i, rc;
    if (!src_file || !src_file[0]) return 1;
    if (!M.cached) ml_cache_load();
    if (mlib_root(root, sizeof root)) return 1;
    if (!gb || gb->mod_id <= 0) { /* dieselbe Datei schon lokal in der Library: keine doppelten Daten */
        if (!lgb_md5_file(src_file, md5)) md5[0] = 0;
        for (i = 0; md5[0] && i < M.ncache[1]; i++) {
            if (M.cache[1][i].e.src != LML_SRC_LOCAL || !M.cache[1][i].has_payload) continue;
            lml_payload_path(root, LML_K_VTCONFIG, M.cache[1][i].id, pp, sizeof pp);
            if (pp[0] && lgb_md5_file(pp, pm) && strcmp(pm, md5) == 0) {
                if (id) strcpy_s(id, cap, M.cache[1][i].id);
                return 0;
            }
        }
    }
    ml_fill_entry(&e, LML_K_VTCONFIG, 1, src_file, ".sbloadout.json", name, author, "", gb);
    rc = lml_add(root, &e, src_file, id, cap);
    M.cached = 0;
    return rc == LML_OK ? 0 : 1;
}

/* W897 2c: Farben (.sbcolors.json) aus einem Download in die Library (Pruefung vorher durch den Aufrufer) */
int mlib_add_colors(const char *src_file, const char *name, const char *author, const lgb_origin_t *gb, char *id, size_t cap)
{
    char root[1100];
    lml_entry_t e;
    int rc;
    if (!src_file || !src_file[0]) return 1;
    if (!M.cached) ml_cache_load();
    if (mlib_root(root, sizeof root)) return 1;
    ml_fill_entry(&e, LML_K_COLORS, 1, src_file, ".sbcolors.json", name, author, "", gb);
    rc = lml_add(root, &e, src_file, id, cap);
    M.cached = 0;
    return rc == LML_OK ? 0 : 1;
}

/* W928: Insignien-Pack (Zip) aus einem Download in die Library (Pruefung vorher durch den Aufrufer: ipk_read) */
int mlib_add_insig(const char *src_file, const char *name, const char *author, const lgb_origin_t *gb, char *id, size_t cap)
{
    char root[1100];
    lml_entry_t e;
    int rc;
    if (!src_file || !src_file[0]) return 1;
    if (!M.cached) ml_cache_load();
    if (mlib_root(root, sizeof root)) return 1;
    ml_fill_entry(&e, LML_K_INSIG, 1, src_file, ".zip", name, author, "", gb);
    rc = lml_add(root, &e, src_file, id, cap);
    M.cached = 0;
    return rc == LML_OK ? 0 : 1;
}

/* W928: "Apply..." eines Insignien-Packs: Hangar > Insignia mit dem Import-Dialog (freie Plaetze als Standard) */
int mlib_insig_apply(const char *id)
{
    char root[1100], p8[1300];
    wchar_t w[1300];
    if (!id || !id[0] || mlib_root(root, sizeof root)) return 1;
    lml_payload_path(root, LML_K_INSIG, id, p8, sizeof p8);
    if (!p8[0]) return 1;
    u8_to_w(p8, w, 1300);
    return hangar_insig_pack(w);
}

void mlib_vt_applied(const char *id)
{
    char root[1100];
    if (mlib_root(root, sizeof root)) return;
    lml_last_set(root, id ? id : "");
    M.cached = 0;
}

/* ------------------------------------------------------------------ einmalige Uebernahme */
/* Nachtrag 1 (10): je Art eine Marke, gesetzt erst nach Erfolg. Steuerungen (Profile liegen beim Client, fuer beide
 * Spiele dieselben) im ersten Spiel, in dem die Library geoeffnet/beschrieben wird; die VT-Konfiguration nur in LoC
 * (gleich, in welchem Spiel zuerst). Nachtrag 1 (3): eigene Profile als Quelle "migrated" ("Your own layout"). */
int mlib_migrate(void)
{
    char root[1100], names[64][64];
    int n, i, k, rc = 0;
    if (mlib_root(root, sizeof root)) return 1;
    if (!lml_migrated(root, LML_K_CONTROLS)) {
        int bad = 0;
        ml_cache_load();
        n = lctrl_input_profiles(g_client_dir, names, 64);
        for (i = 0; i < n; i++) { /* eigene Profile (Importe und eigene - nicht unterscheidbar) ohne Kopie */
            lml_entry_t e;
            int seen = 0;
            if (!lml_profile_ok(names[i])) continue;
            for (k = 0; k < M.ncache[0]; k++) seen |= _stricmp(M.cache[0][k].e.profile, names[i]) == 0;
            if (seen) continue;
            memset(&e, 0, sizeof e);
            e.kind = LML_K_CONTROLS;
            e.loc = g_game == LGAME_LOC;
            lml_name_clean(names[i] + 5, e.name, sizeof e.name, 80);
            if (!lwj_head_ok(LWJ_F_NAME, e.name)) strcpy_s(e.name, sizeof e.name, names[i]);
            strcpy_s(e.profile, sizeof e.profile, names[i]);
            ml_profile_md5(names[i], e.profile_md5);
            _snprintf_s(e.file_name, sizeof e.file_name, _TRUNCATE, "%s.ini", names[i]);
            e.added = (long long)time(NULL);
            e.src = LML_SRC_MIGRATED;
            if (lml_add(root, &e, NULL, NULL, 0) != LML_OK) bad++;
        }
        M.cached = 0;
        if (bad || lml_migrated_mark(root, LML_K_CONTROLS) != LML_OK) rc = 1; /* naechstes Mal erneut (ohne Doppel) */
    }
    if (g_game == LGAME_LOC && !lml_migrated(root, LML_K_VTCONFIG)) {
        /* eigene aktive VT-Konfiguration (Import seit W892) -> lokales VT-Paket, in use */
        wchar_t tp[1200], dir[700], js[900];
        char js8[1200], id[LML_ID_MAX];
        int ok = 1;
        lwj_doc_t *d = (lwj_doc_t *)calloc(1, sizeof *d);
        if (!d) {
            ok = 0;
        } else if (wpx_table_path(tp, 1200)) {
            wpx_dir(dir, 700);
            _snwprintf_s(js, 900, _TRUNCATE, L"%s\\active.sbloadout.json", dir);
            if (lwj_read_file(js, d) == LWJ_OK) { /* nicht lesbar = nichts zu uebernehmen */
                w_to_u8(js, js8, (int)sizeof js8);
                ok = mlib_add_vtconfig(js8, d->name, d->author, NULL, id, sizeof id) == 0 && lml_last_set(root, id) == LML_OK;
            }
        }
        free(d);
        M.cached = 0;
        if (!ok || lml_migrated_mark(root, LML_K_VTCONFIG) != LML_OK) rc = 1;
    }
    return rc;
}

/* Uebernahme beim ersten Oeffnen der Library bzw. vor dem ersten Schreiben (Import/Download rufen das VOR dem Anlegen
 * des neuen Profils bzw. dem Anwenden - sonst galte das neue als eigenes); nie in Bild-Laeufen mit echter Ablage */
int mlib_prepare(void)
{
    char env[16];
    if (g_o.shot && !g_in_gui_selftest && u8_GetEnv("SB_PACKS_DIR", env, sizeof env) <= 0) return 0;
    return mlib_migrate();
}

/* ------------------------------------------------------------------ Liste */
static int ml_cur_profile_is(const char *p)
{
    char cur[64];
    ctrl_profile_from_ui(cur, sizeof cur);
    return p[0] && strcmp(cur, p) == 0;
}

static void ml_key(const ml_row_t *r, char *out, size_t cap)
{
    _snprintf_s(out, cap, _TRUNCATE, "%d:%s", r->kind, r->kind == LGB_KIND_PACK ? r->pack_file : r->id);
}

static void ml_add_item(const lml_item_t *it, int kind)
{
    ml_row_t *r;
    if (M.n >= ML_MAXROWS) return;
    /* W897 HANGAR: aus dem Spiel gespeicherte bzw. im Hangar erstellte Eintraege sind keine Mods - nur im Hangar */
    if (it->e.src == LML_SRC_GAME || it->e.src == LML_SRC_MADE) return;
    r = &M.r[M.n++];
    memset(r, 0, sizeof *r);
    r->kind = kind;
    strcpy_s(r->name, sizeof r->name, it->e.name);
    strcpy_s(r->author, sizeof r->author, it->e.author);
    strcpy_s(r->version, sizeof r->version, it->e.mod_version);
    r->date = it->e.src == LML_SRC_GB && it->e.file_date > 0 ? it->e.file_date : it->e.added;
    r->added = it->e.added;
    r->src = it->e.src == LML_SRC_GB ? MLS_GB : it->e.src == LML_SRC_MIGRATED ? MLS_OWN
           : it->e.src == LML_SRC_BUNDLED                               ? MLS_BUNDLED
                                                                        : MLS_LOCAL;
    r->mod_id = it->e.mod_id;
    r->file_id = it->e.file_id;
    strcpy_s(r->file_name, sizeof r->file_name, it->e.file_name);
    strcpy_s(r->id, sizeof r->id, it->id);
    strcpy_s(r->profile, sizeof r->profile, it->e.profile);
    r->has_payload = it->has_payload;
    r->pack_idx = -1;
    if (kind == LGB_KIND_CONTROLS) {
        r->profile_ok = ml_profile_exists(r->profile);
        r->in_use = r->profile_ok && ml_cur_profile_is(r->profile);
        r->changed = r->profile_ok && ml_profile_changed(&it->e);
    } else {
        r->in_use = M.last_vt[0] && strcmp(M.last_vt, it->id) == 0;
    }
}

/* ASCII ohne Gross/klein (UTF-8 bleibt bytegleich) */
static int ml_contains(const char *hay, const char *needle)
{
    size_t i, j, n = strlen(needle);
    if (!n) return 1;
    for (i = 0; hay[i]; i++) {
        for (j = 0; j < n && hay[i + j]; j++) {
            if (tolower((unsigned char)hay[i + j]) != tolower((unsigned char)needle[j])) break;
        }
        if (j == n) return 1;
    }
    return 0;
}

static int ml_row_vis(const ml_row_t *r)
{
    if (M.filter != ML_KIND_ALL && M.filter != r->kind) return 0;
    return !M.query[0] || ml_contains(r->name, M.query) || ml_contains(r->author, M.query); /* N2: Suche lokal */
}

/* N2: Reihenfolge der sichtbaren Zeilen (stabil: bei Gleichstand juengster zuerst, dann Name) */
static int ml_cmp_name(const ml_row_t *a, const ml_row_t *b)
{
    return _stricmp(a->name, b->name);
}

static int ml_cmp(const void *pa, const void *pb)
{
    const ml_row_t *a = &M.r[*(const int *)pa], *b = &M.r[*(const int *)pb];
    int d = 0;
    switch (M.sort) {
    case ML_SORT_NAME: d = ml_cmp_name(a, b); break;
    case ML_SORT_KIND: d = a->kind - b->kind; break;
    case ML_SORT_INUSE: d = b->in_use - a->in_use; break;
    case ML_SORT_UPD: d = b->update - a->update; break;
    default: break;
    }
    if (!d && a->added != b->added) d = a->added > b->added ? -1 : 1;
    if (!d) d = ml_cmp_name(a, b);
    if (!d) d = *(const int *)pa - *(const int *)pb;
    return d;
}

static const ml_row_t *ml_sel(void);
static void ml_labels(void)
{
    ml_use_label(); /* W897: "Use in Hangar..." je Art */
}

void mlib_refresh(void)
{
    char key[400] = "";
    int i, k;
    HWND lb = ctl(ID_ML_LIST);
    if (M.sel >= 0 && M.sel < M.n) ml_key(&M.r[M.sel], key, sizeof key);
    ml_cache_load(); /* Uebernahme nicht hier (Nachtrag 1 (10)): erst beim Oeffnen der Library bzw. vor dem Schreiben */
    M.n = 0;
    for (i = 0; i < g_pk_n && M.n < ML_MAXROWS; i++) { /* Texturpakete des Spiels: abgebildet, nicht kopiert */
        const sb_pack_scan_t *s = packs_scan_at(i);
        ml_row_t *r = &M.r[M.n++];
        lgb_origin_t o;
        memset(r, 0, sizeof *r);
        r->kind = LGB_KIND_PACK;
        lml_name_clean(s && s->name[0] ? s->name : packs_file_at(i), r->name, sizeof r->name, 120);
        if (!r->name[0]) strcpy_s(r->name, sizeof r->name, packs_file_at(i));
        if (s) {
            lml_name_clean(s->author, r->author, sizeof r->author, 120);
            lml_name_clean(s->version, r->version, sizeof r->version, 32);
        }
        r->pack_idx = i;
        strcpy_s(r->pack_file, sizeof r->pack_file, packs_file_at(i));
        r->in_use = packs_enabled_of(i);
        if (packs_gb_origin(i, &o)) {
            r->src = MLS_GB;
            r->mod_id = o.mod_id;
            r->file_id = o.file_id;
            r->date = o.t_file > 0 ? o.t_file : o.installed;
            r->added = o.installed;
            lml_name_clean(o.file_name, r->file_name, sizeof r->file_name, 160);
        } else {
            r->src = packs_is_local_file(i) ? MLS_LOCAL : MLS_FOLDER;
            lml_name_clean(packs_file_at(i), r->file_name, sizeof r->file_name, 160);
        }
    }
    for (k = 0; k < M.ncache[0]; k++) ml_add_item(&M.cache[0][k], LGB_KIND_CONTROLS);
    if (g_game == LGAME_LOC) {
        for (k = 0; k < M.ncache[1]; k++) ml_add_item(&M.cache[1][k], LGB_KIND_LOADOUT);
        for (k = 0; k < M.ncache[2]; k++) ml_add_item(&M.cache[2][k], LGB_KIND_COLORS); /* W897 2c */
        for (k = 0; k < M.ncache[3]; k++) ml_add_item(&M.cache[3][k], LGB_KIND_INSIG); /* W928 */
    }
    for (i = 0; i < M.n; i++) { /* "Update available" nur am neuesten Eintrag eines Mods */
        ml_row_t *r = &M.r[i];
        r->newest = 1;
        for (k = 0; k < M.n && r->src == MLS_GB; k++) {
            const ml_row_t *o = &M.r[k];
            if (k != i && o->src == MLS_GB && o->kind == r->kind && o->mod_id == r->mod_id &&
                (o->date > r->date || (o->date == r->date && o->file_id > r->file_id)))
                r->newest = 0;
        }
        for (k = 0; k < M.n && r->src == MLS_BUNDLED; k++) /* W895: geladene GameBanana-Datei desselben Mods zeigt es */
            if (M.r[k].src == MLS_GB && M.r[k].kind == r->kind && M.r[k].mod_id == r->mod_id) r->newest = 0;
        r->update = (r->src == MLS_GB || (r->src == MLS_BUNDLED && r->mod_id > 0)) && r->newest &&
                    gbc_update_for_mod(r->mod_id);
    }
    M.sel = -1;
    M.nvis = 0;
    for (i = 0; i < M.n; i++) {
        char k2[400];
        if (!ml_row_vis(&M.r[i])) continue;
        M.vis[M.nvis++] = i;
        ml_key(&M.r[i], k2, sizeof k2);
        if (key[0] && strcmp(k2, key) == 0) M.sel = i;
    }
    qsort(M.vis, (size_t)M.nvis, sizeof M.vis[0], ml_cmp); /* N2: Sortierung */
    ml_use_label();
    if (lb) { /* Liste nur neu fuellen, wenn sich die Zeilenzahl aendert (Scrolllage bleibt), sonst neu zeichnen */
        int sel_vis = -1;
        g_updating++;
        if ((int)SendMessageW(lb, LB_GETCOUNT, 0, 0) != M.nvis) {
            ListBox_ResetContent(lb);
            for (i = 0; i < M.nvis; i++) SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)i);
        }
        for (i = 0; i < M.nvis; i++) {
            if (M.vis[i] == M.sel) sel_vis = i;
        }
        ListBox_SetCurSel(lb, sel_vis);
        RedrawWindow(lb, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
        g_updating--;
    }
    ml_labels();
    if (g_page == P_MODS && g_mod_tab == 1) {
        ui_refresh_visibility();
        redraw_all();
    }
}

/* N2: Segment-Leiste (Art) statt Auswahl: gewaehltes Segment markiert, in SB ohne VT-Konfigurationen */
static void ml_filter_fill(void)
{
    const int nseg = MODS_SEG_VIS;
    int i;
    if (LGB_KIND_LOC_ONLY(M.filter) && g_game != LGAME_LOC) M.filter = ML_KIND_ALL;
    mods_seg_layout(ID_ML_SEG0, nseg);
    for (i = 0; i < MODS_SEG_N; i++) ui_set_checked(MODS_SEG_ID(ID_ML_SEG0, i), i == M.filter + 1);
}

void mlib_page_shown(void)
{
    if (g_page != P_MODS || g_mod_tab != 1) return;
    mlib_prepare(); /* erstes Oeffnen: einmalige Uebernahme (Nachtrag 1 (10)) */
    ml_filter_fill();
    mlib_refresh(); /* nie Netz */
}

void mods_open(int tab, int kind)
{
    if (tab == 0) {
        gbc_open_kind(kind);
        return;
    }
    M.filter = kind >= 0 && kind < LGB_KIND_N ? kind : ML_KIND_ALL;
    mod_tab_open(1);
}

static const ml_row_t *ml_sel(void)
{
    return M.sel >= 0 && M.sel < M.n ? &M.r[M.sel] : NULL;
}

/* ------------------------------------------------------------------ Sichtbarkeit */
int mlib_visible(int id, int page)
{
    const ml_row_t *r = ml_sel();
    long long dn, tt;
    int ph;
    if (id == ID_PK_MODMGR) return page == P_PACKS;
    if (!ML_IS(id)) return -1;
    if (page != P_MODS || g_mod_tab != 1) return 0;
    if (mods_seg_id(id) >= 0) return mods_seg_id(id) < MODS_SEG_VIS;
    switch (id) {
    case ID_ML_SORT:
    case ID_ML_SEARCH:
    case ID_ML_UPDCHK:
        return 1;
    case ID_ML_CLEAR:
        return M.query[0] != 0;
    case ID_ML_LIST: /* N2: keine Zeilen -> an ihrer Stelle eine Zeile (leer / keine Treffer) */
        return M.nvis > 0;
    case ID_ML_USE:
        return r != NULL;
    case ID_ML_REMOVE: /* W930 (#272): Mitgeliefertes nie entfernbar - statt des Knopfs ein Hinweis (Detail) */
        return r && r->src != MLS_BUNDLED;
    case ID_ML_VIEW:
        return r && (r->src == MLS_GB || (r->src == MLS_BUNDLED && r->mod_id > 0));
    case ID_ML_UPDATE:
        return r && r->update && !gbc_busy_mod(&dn, &tt, &ph);
    }
    return -1;
}

/* W897 2c: "Use in Hangar..." fuer Waffensaetze und Farben, sonst "Use..." */
static void ml_use_label(void)
{
    const ml_row_t *r = M.sel >= 0 && M.sel < M.n ? &M.r[M.sel] : NULL;
    if (ctl(ID_ML_USE))
        ui_settext(ctl(ID_ML_USE), LT(r && r->kind == LGB_KIND_INSIG ? "gui.ml_use_ins" /* W928: Apply... = Import-Dialog */
                                      : r && LGB_KIND_LOC_ONLY(r->kind) ? "gui.ml_use_hangar" : "gui.ml_use"));
}

/* ------------------------------------------------------------------ Use... */
void mlib_use_controls(const char *profile, int changed)
{
    char t[600];
    ctl_tab_open(0);
    refresh_ctrl_profiles(profile);
    update_ctrl_overview();
    ui_apply_rules();
    redraw_all();
    /* Nachtrag 1 (2): Profil seit dem Anlegen geaendert (eigene Aenderung oder ein anderes gleichnamiges) -> sagen */
    _snprintf_s(t, sizeof t, _TRUNCATE, LT(changed ? "gui.ml_used_changed" : "gui.ml_used_ctrl"), profile);
    set_status_k(t, 1);
}

static void ml_vt_apply(const char *id)
{
    char root[1100], p8[1300];
    wchar_t w[1300];
    if (mlib_root(root, sizeof root)) return;
    lml_payload_path(root, LML_K_VTCONFIG, id, p8, sizeof p8);
    if (!p8[0]) {
        set_status_k(LT("gui.ml_err_store"), 2);
        return;
    }
    u8_to_w(p8, w, 1300);
    wpx_import_lib(w, id); /* derselbe Auswahl-Dialog wie Import... (Apply selected / Cancel, Undo auf der Karte) */
    M.cached = 0;
    mlib_refresh();
}

static void ml_use(const ml_row_t *rr)
{
    ml_row_t r = *rr; /* Kopie: die Liste wird unterwegs neu aufgebaut */
    if (r.kind == LGB_KIND_PACK) {
        g_pk_sel = r.pack_idx;
        show_page(P_PACKS);
        packs_refresh(0);
        return;
    }
    if (r.kind == LGB_KIND_CONTROLS) {
        if (!r.profile_ok) { /* Profil geloescht: aus der geladenen Datei neu anlegen (gleicher Parser) */
            char root[1100], p8[1300] = "", prof[64] = "", msg[900];
            lml_entry_t e;
            if (!mlib_root(root, sizeof root)) lml_payload_path(root, LML_K_CONTROLS, r.id, p8, sizeof p8);
            if (!r.has_payload || !p8[0] || ctrl_add_profile(p8, prof, sizeof prof, msg, sizeof msg) != 0) {
                set_status_k(r.has_payload && p8[0] ? msg : LT("gui.ml_err_noprof"), 2);
                return;
            }
            if (!M.cached) ml_cache_load();
            {
                int i;
                for (i = 0; i < M.ncache[0]; i++) {
                    if (strcmp(M.cache[0][i].id, r.id) == 0) {
                        e = M.cache[0][i].e;
                        strcpy_s(e.profile, sizeof e.profile, prof);
                        ml_profile_md5(prof, e.profile_md5);
                        lml_update(root, LML_K_CONTROLS, r.id, &e);
                    }
                }
            }
            M.cached = 0;
            strcpy_s(r.profile, sizeof r.profile, prof);
            r.changed = 0;
        }
        mlib_use_controls(r.profile, r.changed);
        return;
    }
    if (g_game != LGAME_LOC) return;
    if (r.kind == LGB_KIND_INSIG) { /* W928: Insignien-Pack -> Hangar > Insignia, Import-Dialog */
        if (mlib_insig_apply(r.id) != 0) set_status_k(LT("gui.ml_err_store"), 2);
        return;
    }
    { /* W897 2c: Waffensaetze und Farben werden im Hangar angewendet (Collection, Eintrag gewaehlt) */
        char ref[80];
        _snprintf_s(ref, sizeof ref, _TRUNCATE, "%s:%s", r.kind == LGB_KIND_COLORS ? "col" : "ws", r.id);
        hangar_open(1, ref);
    }
}


/* "Apply from library..." (Karte VT configuration): Liste der VT-Pakete, dann Auswahl-Dialog */
int mlib_vt_from_library(void)
{
    /* Nachtrag 1 (4): Ids vor dem Menue kopieren - TrackPopupMenu verarbeitet Nachrichten, ein Download/Import kann
     * die Liste (M.cache) inzwischen neu laden; die Wahl gilt dann trotzdem dem gezeigten Eintrag */
    static char ids[LML_MAX][LML_ID_MAX];
    int n = 0, pick = -1, i;
    char id[LML_ID_MAX];
    if (!M.cached) ml_cache_load();
    for (i = 0; i < M.ncache[1]; i++) strcpy_s(ids[n++], sizeof ids[0], M.cache[1][i].id);
    if (n <= 0) {
        set_status_k(LT("gui.ml_vt_none"), 2);
        if (!gui_offscreen()) ui_msgbox(g_hwnd, LT("gui.ml_vt_none"), LT("gui.wpx_lib_title"), MB_ICONINFORMATION | MB_OK);
        return 1;
    }
    if (g_mlib_test_pick >= 0) {
        if (g_mlib_test_menu) g_mlib_test_menu(); /* Selbsttest: was waehrend des offenen Menues passieren kann */
        pick = g_mlib_test_pick < n ? g_mlib_test_pick : -1;
    } else if (!gui_offscreen()) {
        HMENU m = CreatePopupMenu();
        RECT rc;
        if (!m) return 1;
        for (i = 0; i < n; i++) {
            char t[400];
            wchar_t w[400];
            const lml_entry_t *e = &M.cache[1][i].e;
            _snprintf_s(t, sizeof t, _TRUNCATE, "%s%s%s  (%s)", e->name, e->author[0] ? " \xE2\x80\x93 " : "", e->author,
                        LT(e->src == LML_SRC_GB ? "gui.ml_src_gb" : e->src == LML_SRC_BUNDLED ? "gui.ml_src_bundled"
                                                                                               : "gui.ml_src_local"));
            u8_to_w(t, w, 400);
            AppendMenuW(m, MF_STRING | (M.last_vt[0] && !strcmp(M.last_vt, ids[i]) ? MF_CHECKED : 0),
                        (UINT_PTR)(i + 1), w);
        }
        GetWindowRect(ctl(ID_LOC_WPLIB), &rc);
        i = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY, rc.left, rc.bottom, 0,
                                g_hwnd, NULL);
        DestroyMenu(m);
        pick = i - 1;
    }
    if (pick < 0 || pick >= n) return 1;
    strcpy_s(id, sizeof id, ids[pick]);
    ml_vt_apply(id);
    return 0;
}

/* ------------------------------------------------------------------ Remove */
static void ml_rm_ctrl_text(const ml_row_t *r, char *q, size_t cap)
{
    _snprintf_s(q, cap, _TRUNCATE, LT("gui.ml_rm_ctrl"), r->name, r->profile, r->profile,
                r->in_use ? LT("gui.ml_rm_ctrl_inuse") : "");
}

int mlib_rm_text(char *q, size_t cap) /* Shot: Rueckfrage zur gewaehlten Steuerung (Profil vorhanden) */
{
    const ml_row_t *r = ml_sel();
    if (!r || r->kind != LGB_KIND_CONTROLS || !r->profile_ok || r->src == MLS_OWN || r->changed) return 1;
    ml_rm_ctrl_text(r, q, cap);
    return 0;
}

/* Nachtrag 1 (3): Delete layout legt die Profildatei in den Papierkorb (wiederherstellbar) statt endgueltig zu
 * loeschen. Selbsttests (g_mlib_test_trash = 0) loeschen ohne Papierkorb, damit Testdateien nie dort landen. 0 = ok */
static int ml_trash(const char *u8)
{
    wchar_t w[1300 + 2];
    SHFILEOPSTRUCTW op;
    int n;
    if (!u8 || !u8[0]) return 1;
    n = MultiByteToWideChar(CP_UTF8, 0, u8, -1, w, 1300);
    if (n <= 1) return 1;
    for (n = 0; w[n]; n++) {
        if (w[n] == L'/') w[n] = L'\\'; /* die Shell will Backslashes */
    }
    w[n + 1] = 0; /* Liste mit doppeltem Abschluss */
    memset(&op, 0, sizeof op);
    op.hwnd = NULL;
    op.wFunc = FO_DELETE;
    op.pFrom = w;
    op.fFlags = (FILEOP_FLAGS)((g_mlib_test_trash ? FOF_ALLOWUNDO : 0) | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI);
    return SHFileOperationW(&op) != 0 || op.fAnyOperationsAborted ? 1 : 0;
}

static void ml_remove(const ml_row_t *rr)
{
    ml_row_t r = *rr;
    char root[1100], q[1600], t[600];
    if (mlib_root(root, sizeof root)) return;
    if (r.src == MLS_BUNDLED) { /* W930 (#272): nie entfernbar (kein Knopf; Schutz fuer jeden anderen Weg) */
        set_status_k(LT("gui.bundled_always"), 0);
        return;
    }
    if (r.kind == LGB_KIND_PACK) { /* wie Packs > Remove (eigene Rueckfrage: Datei loeschen bzw. Ordner nur austragen) */
        if (r.pack_idx < 0 || r.pack_idx >= g_pk_n || strcmp(packs_file_at(r.pack_idx), r.pack_file) != 0) return;
        g_pk_sel = r.pack_idx;
        packs_refresh(0);
        packs_del();
        mlib_refresh();
        return;
    }
    if (r.kind == LGB_KIND_CONTROLS) {
        int ch;
        if (r.profile_ok && r.src != MLS_OWN && !r.changed) { /* zwei Wege: Belegung behalten / auch loeschen */
            ml_rm_ctrl_text(&r, q, sizeof q);
            ch = g_mlib_test_choice >= 0 ? (g_mlib_test_choice == 1 ? IDYES : g_mlib_test_choice == 2 ? IDNO : IDCANCEL)
                                         : ui_choice3(q, LT("gui.ml_rm_title"), LT("gui.ml_rm_keep"), LT("gui.ml_rm_delete"));
        } else { /* nur aus der Library: eigenes Profil (Uebernahme), geaendertes Profil (nie still loeschen), Profil weg */
            if (r.profile_ok && r.src == MLS_OWN) {
                _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.ml_rm_own"), r.name, r.profile);
            } else if (r.profile_ok) {
                _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.ml_rm_changed"), r.name, r.profile);
            } else {
                _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.ml_rm_plain"), r.name);
            }
            ch = g_mlib_test_choice >= 0 ? (g_mlib_test_choice ? IDYES : IDCANCEL)
                                         : (ui_confirm(q, LT("gui.ml_rm_title")) ? IDYES : IDCANCEL);
        }
        if (ch == IDCANCEL) return;
        if (ch == IDNO) { /* auch das Profil: ist es gewaehlt, vorher auf den Standard zurueck */
            char pp[1200];
            int was;
            ml_cache_load();
            {
                const int i = ml_cache_find(r.id);
                /* unmittelbar davor noch einmal: Profil seit der Rueckfrage geaendert -> nie still loeschen */
                if (i < 0 || ml_profile_changed(&M.cache[0][i].e)) {
                    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ml_rm_kept_changed"), r.profile);
                    set_status_k(t, 2);
                    M.cached = 0;
                    mlib_refresh();
                    return;
                }
            }
            was = ml_cur_profile_is(r.profile);
            if (was) {
                refresh_ctrl_profiles(LCFG_PROFILE_DEFAULT);
                update_ctrl_overview();
                ui_apply_rules();
            }
            if (!ml_profile_path(r.profile, pp, sizeof pp) || ml_trash(pp) != 0) {
                refresh_ctrl_profiles(was ? r.profile : NULL);
                set_status_k(LT("gui.ml_err_trash"), 2);
                M.cached = 0;
                mlib_refresh();
                return;
            }
            refresh_ctrl_profiles(NULL);
            lml_remove(root, LML_K_CONTROLS, r.id);
            ml_profile_forget(r.profile); /* Nachtrag 1 (2): kein anderer Eintrag nennt das geloeschte Profil weiter */
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ml_removed_prof"), r.name, r.profile);
            if (was) {
                const size_t o = strlen(t);
                _snprintf_s(t + o, sizeof t - o, _TRUNCATE, " %s", LT("gui.ml_removed_def"));
            }
        } else {
            lml_remove(root, LML_K_CONTROLS, r.id);
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ml_removed"), r.name);
        }
        set_status_k(t, 1);
        M.cached = 0;
        mlib_refresh();
        return;
    }
    _snprintf_s(q, sizeof q, _TRUNCATE, LT(r.kind == LGB_KIND_INSIG ? "gui.ml_rm_ins" : "gui.ml_rm_vt"), r.name);
    if (!(g_mlib_test_choice >= 0 ? g_mlib_test_choice != 0 : ui_confirm(q, LT("gui.ml_rm_title")))) return;
    /* nur die Datei; Piloten, Insignien-Plaetze und Undo bleiben. W928: Art der Zeile (vorher immer VT - Farben fanden
     * so ihren Ordner nicht) */
    lml_remove(root, r.kind == LGB_KIND_INSIG ? LML_K_INSIG : r.kind == LGB_KIND_COLORS ? LML_K_COLORS : LML_K_VTCONFIG, r.id);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ml_removed"), r.name);
    set_status_k(t, 1);
    M.cached = 0;
    mlib_refresh();
}

/* ------------------------------------------------------------------ Befehle */
int mlib_command(int id, int code)
{
    const ml_row_t *r = ml_sel();
    if (id == ID_PK_MODMGR) {
        if (code == BN_CLICKED) gbc_open_kind(LGB_KIND_PACK);
        return 1;
    }
    if (!ML_IS(id)) return 0;
    if (mods_seg_id(id) >= 0) { /* N2: Segment = Art */
        if (code == BN_CLICKED) {
            const int k = mods_seg_id(id) - 1;
            M.filter = k >= 0 && k < LGB_KIND_N ? k : ML_KIND_ALL;
            ml_filter_fill();
            mlib_refresh();
        }
        return 1;
    }
    switch (id) {
    case ID_ML_SORT:
        if (code == CBN_SELCHANGE && !g_updating) {
            const int k = ComboBox_GetCurSel(ctl(ID_ML_SORT));
            M.sort = k >= 0 && k < ML_SORT_N ? k : ML_SORT_ADDED;
            mlib_refresh();
        }
        break;
    case ID_ML_SEARCH: /* N2: lokal beim Tippen (nie Netz) */
        if (code == EN_CHANGE && !g_updating) {
            ui_gettext(ctl(ID_ML_SEARCH), M.query, sizeof M.query);
            trim_u8(M.query);
            mlib_refresh();
            ui_refresh_visibility();
            redraw_all();
        }
        break;
    case ID_ML_CLEAR:
        if (code == BN_CLICKED) {
            ui_settext(ctl(ID_ML_SEARCH), ""); /* EN_CHANGE leert die Suche */
            M.query[0] = 0;
            mlib_refresh();
            ui_refresh_visibility();
            redraw_all();
            if (ctl(ID_ML_SEARCH)) SetFocus(ctl(ID_ML_SEARCH));
        }
        break;
    case ID_ML_LIST:
        if (code == LBN_SELCHANGE && !g_updating) {
            const int k = ListBox_GetCurSel(ctl(ID_ML_LIST));
            M.sel = k >= 0 && k < M.nvis ? M.vis[k] : -1;
            ml_labels();
            ui_refresh_visibility();
            redraw_all();
        }
        break;
    case ID_ML_USE:
        if (code == BN_CLICKED && r) ml_use(r);
        break;
    case ID_ML_REMOVE:
        if (code == BN_CLICKED && r) ml_remove(r);
        break;
    case ID_ML_UPDCHK:
        if (code == BN_CLICKED) gbc_upd_check();
        break;
    case ID_ML_VIEW:
        if (code == BN_CLICKED && r && r->mod_id > 0 && (r->src == MLS_GB || r->src == MLS_BUNDLED)) {
            char u[200];
            lgb_mod_url(r->mod_id, u, sizeof u);
            gbc_open_url(u); /* Allowlist, nie in Tests/Shots */
        }
        break;
    case ID_ML_UPDATE:
        if (code == BN_CLICKED && r && r->update) gbc_lib_update(r->kind, r->mod_id, r->name, r->author);
        break;
    }
    return 1;
}

/* ------------------------------------------------------------------ Anlegen, Texte */
#define ML_LIST_Y MODS_LIST_Y /* N2: gleiche Werkzeugleiste wie Browse */
#define ML_LIST_H GB_LIST_H
#define ML_FOOT_Y GB_FOOT_Y
#define ML_BTN_Y 300
#define PK_MODS_Y (CY0 + 508) /* Leiste "Mod manager..." unter den Karten der Seite Packs */
#define PK_MODS_H 44

void mlib_build(HWND w)
{
    const int y0 = CY0 + PK_BAND_S;
    mk(w, K_BTN, ID_PK_MODMGR, P_PACKS, CX0 + CW - 14 - 170, PK_MODS_Y + 8, 170, 28, LT("gui.mod_mgr"), 0);
    {
        HWND c = mk(w, K_COMBO, ID_ML_SORT, P_MODS, CX0 + PKL_W - 18 - MODS_SORT_W, y0 + 8, MODS_SORT_W, MODS_BAR_H, "",
                    0);
        int i;
        for (i = 0; c && i < ML_SORT_N; i++) combo_add(c, LT(kMlSortKey[i]));
        if (c) ComboBox_SetCurSel(c, M.sort);
        if (mk(w, K_EDIT, ID_ML_SEARCH, P_MODS, CX0 + 18, y0 + MODS_SEARCH_Y, PKL_W - 36, MODS_BAR_H, "", 0)) {
            wchar_t cue[200];
            u8_to_w(LT("gui.ml_search_ph"), cue, 200);
            SendMessageW(ctl(ID_ML_SEARCH), EM_SETCUEBANNER, TRUE, (LPARAM)cue);
            SendMessageW(ctl(ID_ML_SEARCH), EM_LIMITTEXT, 100, 0);
        }
        mk(w, K_BTN, ID_ML_CLEAR, P_MODS, CX0 + PKL_W - 18 - 32, y0 + MODS_SEARCH_Y + 3, 28, MODS_BAR_H - 6,
           LT("gui.mods_clear"), 0);
        for (i = 0; i < MODS_SEG_N; i++) {
            mk(w, K_SEG, MODS_SEG_ID(ID_ML_SEG0, i), P_MODS, CX0 + 18 + i * 92, y0 + MODS_SEG_Y, 88, MODS_BAR_H, LT(g_mods_seg_key[i]),
               0);
        }
    }
    ml_filter_fill();
    mk(w, K_PKLIST, ID_ML_LIST, P_MODS, CX0 + 18, y0 + ML_LIST_Y, PKL_W - 36, ML_LIST_H, "", 0);
    mk(w, K_BTN, ID_ML_UPDCHK, P_MODS, CX0 + 18, y0 + ML_FOOT_Y, 170, 28, LT("gui.ml_updchk"), 0);
    mk(w, K_ACCENT, ID_ML_USE, P_MODS, PKR_X + 18, y0 + ML_BTN_Y, PKR_W - 36, 32, LT("gui.ml_use"), 0);
    mk(w, K_BTN, ID_ML_UPDATE, P_MODS, PKR_X + 18, y0 + ML_BTN_Y + 40, PKR_W - 36, 28, LT("gui.ml_update"), 0);
    mk(w, K_BTN, ID_ML_VIEW, P_MODS, PKR_X + 18, y0 + GB_LINK_Y, PKR_W - 36, 28, LT("gui.gb_view"), 0);
    mk(w, K_BTN, ID_ML_REMOVE, P_MODS, PKR_X + 18, y0 + GB_LINK_Y + 32, PKR_W - 36, 28, LT("gui.ml_remove"), 0);
}

void mlib_lang(void)
{
    ui_settext(ctl(ID_PK_MODMGR), LT("gui.mod_mgr"));
    ui_settext(ctl(ID_ML_UPDCHK), LT("gui.ml_updchk"));
    ml_use_label();
    ui_settext(ctl(ID_ML_UPDATE), LT("gui.ml_update"));
    ui_settext(ctl(ID_ML_VIEW), LT("gui.gb_view"));
    ui_settext(ctl(ID_ML_CLEAR), LT("gui.mods_clear"));
    ml_labels();
    {
        HWND c = ctl(ID_ML_SORT);
        int i;
        for (i = 0; i < MODS_SEG_N; i++) ui_settext(ctl(MODS_SEG_ID(ID_ML_SEG0, i)), LT(g_mods_seg_key[i]));
        if (ctl(ID_ML_SEARCH)) {
            wchar_t cue[200];
            u8_to_w(LT("gui.ml_search_ph"), cue, 200);
            SendMessageW(ctl(ID_ML_SEARCH), EM_SETCUEBANNER, TRUE, (LPARAM)cue);
        }
        if (c) {
            g_updating++;
            ComboBox_ResetContent(c);
            for (i = 0; i < ML_SORT_N; i++) combo_add(c, LT(kMlSortKey[i]));
            ComboBox_SetCurSel(c, M.sort);
            g_updating--;
        }
    }
    ml_filter_fill();
}

/* ------------------------------------------------------------------ Zeichnen */
static const char *ml_kind_key(int kind)
{
    return kind == LGB_KIND_PACK       ? "gui.ml_kind_pack"
           : kind == LGB_KIND_CONTROLS ? "gui.ml_kind_ctrl"
           : kind == LGB_KIND_COLORS   ? "gui.ml_kind_col"
           : kind == LGB_KIND_INSIG    ? "gui.ml_kind_ins" /* W928 */
                                       : "gui.ml_kind_vt";
}

static const char *ml_src_key(int src)
{
    return src == MLS_GB ? "gui.ml_src_gb" : src == MLS_FOLDER ? "gui.ml_src_folder" : src == MLS_OWN ? "gui.ml_src_own"
           : src == MLS_BUNDLED ? "gui.ml_src_bundled"
                                : "gui.ml_src_local";
}

static void ml_date(long long ts, char *out, size_t cap)
{
    struct tm t;
    time_t tt = (time_t)ts;
    if (ts <= 0 || gmtime_s(&t, &tt) != 0) {
        out[0] = 0;
        return;
    }
    strftime(out, cap, "%Y-%m-%d", &t);
}

/* Kurzzeile: Art · von Autor · v1.0 · Datum */
static void ml_meta(const ml_row_t *r, char *t, size_t cap)
{
    char dt[32], by[200] = "";
    size_t o;
    ml_date(r->date, dt, sizeof dt);
    if (r->author[0]) _snprintf_s(by, sizeof by, _TRUNCATE, LT("gui.ml_by"), r->author);
    o = (size_t)_snprintf_s(t, cap, _TRUNCATE, "%s", LT(ml_kind_key(r->kind)));
    if (by[0] && o < cap) o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, " \xC2\xB7 %s", by);
    if (r->version[0] && o < cap) o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, " \xC2\xB7 v%s", r->version);
    if (dt[0] && o < cap) _snprintf_s(t + o, cap - o, _TRUNCATE, " \xC2\xB7 %s", dt);
}

/* N2: Unterzeile der Listenzeile (die Art steht im Chip): von Autor - v1.0 - Datum */
static void ml_meta_sub(const ml_row_t *r, char *t, size_t cap)
{
    char dt[32];
    size_t o = 0;
    t[0] = 0;
    ml_date(r->date, dt, sizeof dt);
    if (r->author[0]) o = (size_t)_snprintf_s(t, cap, _TRUNCATE, LT("gui.ml_by"), r->author);
    if (r->version[0] && o < cap)
        o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "%sv%s", o ? " \xC2\xB7 " : "", r->version);
    if (dt[0] && o < cap) o += (size_t)_snprintf_s(t + o, cap - o, _TRUNCATE, "%s%s", o ? " \xC2\xB7 " : "", dt);
    if (o < cap) _snprintf_s(t + o, cap - o, _TRUNCATE, "%s%s", o ? " \xC2\xB7 " : "", LT(ml_src_key(r->src)));
}

static void ml_state(const ml_row_t *r, char *t, size_t cap, COLORREF *col)
{
    long long dn, tt;
    int ph;
    if (r->src == MLS_GB && gbc_busy_mod(&dn, &tt, &ph) == r->mod_id && r->newest) {
        strcpy_s(t, cap, LT("gui.ml_loading"));
        *col = C_ACCENT_HI;
    } else if (r->update) {
        _snprintf_s(t, cap, _TRUNCATE, "%s \xC2\xB7 %s", LT(ml_src_key(r->src)), LT("gui.gb_upd_avail"));
        *col = C_ACCENT_HI;
    } else if (r->kind == LGB_KIND_CONTROLS && !r->profile_ok) {
        _snprintf_s(t, cap, _TRUNCATE, "%s \xC2\xB7 %s", LT(ml_src_key(r->src)), LT("gui.ml_prof_gone"));
        *col = C_WARN;
    } else {
        _snprintf_s(t, cap, _TRUNCATE, "%s \xC2\xB7 %s", LT(ml_src_key(r->src)),
                    LT(r->in_use ? "gui.ml_in_use" : "gui.ml_not_used"));
        *col = r->in_use ? C_OK : C_FAINT;
    }
}

/* N2: Zeile wie Browse (launcher_gui_mods.c): Bildfeld mit Art-Symbol, Name, "von Autor - v - Datum", Chip,
 * Status rechts (Quelle + In use / Update available / Layout deleted) */
void mlib_draw_row(const DRAWITEMSTRUCT *d)
{
    static const wchar_t kGlyph[3] = { 0xE8B9, 0xE7FC, 0xE90F }; /* Bild, Spielcontroller, Werkzeug */
    canvas_t c;
    int i = (int)d->itemID, w = d->rcItem.right - d->rcItem.left, h = d->rcItem.bottom - d->rcItem.top;
    const ml_row_t *r;
    char sub[400], st[300];
    mods_row_t mr;
    COLORREF col;
    memset(&c, 0, sizeof c);
    if (i < 0 || i >= M.nvis || w <= 0 || h <= 0 || !cv_make(&c, w, h)) return;
    r = &M.r[M.vis[i]];
    ml_meta_sub(r, sub, sizeof sub);
    { /* Status rechts kurz (Quelle steht in der Unterzeile); "nicht in Verwendung" bleibt leer = ruhig */
        long long dn, tt;
        int ph;
        st[0] = 0;
        col = C_FAINT;
        if (r->src == MLS_GB && gbc_busy_mod(&dn, &tt, &ph) == r->mod_id && r->newest) {
            strcpy_s(st, sizeof st, LT("gui.ml_loading"));
            col = C_ACCENT_HI;
        } else if (r->update) {
            strcpy_s(st, sizeof st, LT("gui.gb_upd_avail"));
            col = C_ACCENT_HI;
        } else if (r->kind == LGB_KIND_CONTROLS && !r->profile_ok) {
            strcpy_s(st, sizeof st, LT("gui.ml_prof_gone"));
            col = C_WARN;
        } else if (r->in_use) {
            strcpy_s(st, sizeof st, LT("gui.ml_in_use"));
            col = C_OK;
        }
    }
    memset(&mr, 0, sizeof mr);
    mr.title = r->name;
    mr.sub = sub;
    mr.status = st;
    mr.status_col = col;
    mr.kind = r->kind;
    mr.glyph = kGlyph[r->kind >= 0 && r->kind < 3 ? r->kind : 0];
    GdiFlush();
    mods_paint_row(&c, w, h, (d->itemState & ODS_SELECTED) != 0, &mr, NULL, NULL);
    GdiFlush();
    BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, w, h, c.dc, 0, 0, SRCCOPY);
    cv_free(&c);
}

int mlib_msg_state(void)
{
    return M.nvis > 0 ? 0 : M.n == 0 ? 1 : M.query[0] ? 3 : 2;
}

void paint_mlib(void)
{
    const int y0 = CY0 + PK_BAND_S, x = PKR_X + 18, w = PKR_W - 36;
    const ml_row_t *r = ml_sel();
    char t[900], note[300];
    int y;
    COLORREF col;
    L_fill(CX0, CY0, CW, PK_BAND_H, C_ACCENT, 26, 8);
    L_ring(CX0, CY0, CW, PK_BAND_H, C_ACCENT, 90, 8);
    label(F_TINY, LT("gui.ml_band"), CX0 + 14, CY0 + 3, CW - 28, PK_BAND_H - 4, C_TEXT);
    card(CX0, y0, PKL_W, GB_CARD_H, LT("gui.mod_tab_lib"));
    L_text(F_TINY, LT("gui.mods_sort"), CX0 + PKL_W - 18 - MODS_SORT_W - 64, y0 + 8, 58, MODS_BAR_H, C_DIM,
           DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    if (M.nvis == 0) { /* N2: eine Zeile an der Stelle der Liste */
        const int ms = mlib_msg_state();
        if (ms == 3) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ml_empty_q"), M.query);
        } else {
            strcpy_s(t, sizeof t, LT(ms == 1 ? "gui.ml_empty" : "gui.ml_empty_f"));
        }
        mods_paint_msg(CX0 + 18, y0 + ML_LIST_Y, PKL_W - 36, ML_LIST_H, NULL, t, C_DIM);
    }
    if (gbc_upd_state(note, sizeof note)) strcpy_s(note, sizeof note, LT("gui.ml_checking"));
    if (note[0]) label(F_TINY, note, CX0 + 18 + 178, y0 + ML_FOOT_Y, PKL_W - 36 - 178, 30, C_DIM);
    card(PKR_X, y0, PKR_W, GB_CARD_H, NULL);
    if (!r) {
        label1(F_CARD, LT("gui.ml_detail"), x, y0 + 12, w, 24, C_TEXT);
        label(F_SMALL, LT("gui.ml_select"), x, y0 + 46, w, 120, C_DIM);
        return;
    }
    label1(F_CARD, r->name, x, y0 + 12, w, 24, C_TEXT);
    ml_meta(r, t, sizeof t);
    label(F_TINY, t, x, y0 + 40, w, 32, C_DIM);
    y = y0 + 76;
    if (r->src == MLS_GB) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ml_from_gb"), r->mod_id, r->file_name);
    } else if (r->src == MLS_BUNDLED) { /* W895 */
        if (r->mod_id > 0) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ml_from_bundled_gb"), r->mod_id);
        else _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ml_from_bundled"), r->file_name);
    } else {
        _snprintf_s(t, sizeof t, _TRUNCATE,
                    LT(r->src == MLS_FOLDER ? "gui.ml_from_folder" : r->src == MLS_OWN ? "gui.ml_from_own" : "gui.ml_from_local"),
                    r->file_name);
    }
    label(F_TINY, t, x, y, w, 32, C_DIM);
    y += 38;
    ml_state(r, t, sizeof t, &col);
    label1(F_SMALL, t, x, y, w, 20, col);
    y += 30;
    if (r->kind == LGB_KIND_PACK) {
        strcpy_s(t, sizeof t, LT("gui.ml_where_pack"));
    } else if (r->kind == LGB_KIND_CONTROLS) {
        _snprintf_s(t, sizeof t, _TRUNCATE,
                    LT(!r->profile_ok ? (r->has_payload ? "gui.ml_where_ctrl_gone" : "gui.ml_where_ctrl_none")
                       : r->changed ? "gui.ml_where_ctrl_changed" : "gui.ml_where_ctrl"),
                    r->profile);
    } else {
        strcpy_s(t, sizeof t, LT(r->kind == LGB_KIND_COLORS ? "gui.ml_where_col" : r->kind == LGB_KIND_INSIG ? "gui.ml_where_ins"
                                                                                                         : "gui.ml_where_vt"));
    }
    label(F_SMALL, t, x, y, w, y0 + ML_BTN_Y - 8 - y, C_TEXT);
    if (r->src == MLS_BUNDLED) /* W930 (#272): an der Stelle von Remove */
        label(F_TINY, LT("gui.bundled_always"), x, y0 + GB_LINK_Y + 32, w, 28, C_DIM);
    {
        long long dn, tt;
        int ph;
        if (r->src == MLS_GB && r->newest && gbc_busy_mod(&dn, &tt, &ph) == r->mod_id) { /* Fortschritt Update */
            const int bw = w, fill = tt > 0 ? (int)((long long)bw * (dn > tt ? tt : dn) / tt) : 0, yy = y0 + ML_BTN_Y + 40;
            L_fill(x, yy + 9, bw, 8, RGB(60, 66, 78), 255, 4);
            L_fill(x, yy + 9, fill, 8, C_ACCENT, 255, 4);
            label1(F_TINY, LT(ph == 1 ? "gui.gb_checking" : "gui.ml_loading"), x, yy + 20, w, 16, C_DIM);
        }
    }
}

/* Seite Packs: Leiste unter den Karten mit "Mod manager..." (W894) */
void mlib_paint_packs_bar(void)
{
    L_fill(CX0, PK_MODS_Y, CW, PK_MODS_H, RGB(255, 255, 255), 10, 8);
    L_ring(CX0, PK_MODS_Y, CW, PK_MODS_H, RGB(255, 255, 255), 30, 8);
    label1(F_SMALL, LT("gui.pk_mods_bar"), CX0 + 14, PK_MODS_Y, CW - 14 - 190, PK_MODS_H, C_DIM);
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_gui_modlib_test.inc"
#endif
