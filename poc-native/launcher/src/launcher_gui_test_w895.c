/* launcher_gui_test_w895.c - W895 LOADOUTS-V2: Selbsttest mitgelieferter Mod (Fall 74ao). Laeuft innerhalb des
 * W892-Tests nach W894 (gleiche Umgebung: Test-Ordner, Testpilot, Test-Tabelle = Bogen v2, kein Netz) und nur in
 * eigenen TEMP-Ordnern:
 *  a Kern: data/bundled_mods.json (echte Datei, eingebettet) lesen, Ablehnungen; entry.json "bundled" + "hidden"
 *    Rundweg und Regeln; id "bundled-<n>"; Update-Erkennung ohne Datei-ID ueber die MD5 der Zip
 *  b Abgleich: anlegen, unveraendert, W930: alter ausgeblendeter Eintrag wird einmal neu geschrieben (sichtbar), neue
 *    Version ersetzt (added bleibt),
 *    fehlende ausgelieferte Datei laesst den Eintrag stehen, nicht mehr ausgeliefert -> entfernt; die ausgelieferte
 *    Datei wird nie angefasst
 *  c Library: Eintrag "Included with Steelbound" vorhanden, W930: ohne Remove (Hinweis), Browse erkennt
 *    die Mod-ID, Update-Pruefung bekommt den Mod; "Community default..." nimmt den mitgelieferten Eintrag (in use)
 *  d Upgrade: bisherige Community-Tabelle aktiv und benutzt -> bleibt aktiv (v1, Piloten unveraendert), Hinweis neue
 *    Version, "Review new version..." = Auswahl, danach kein Hinweis; nie benutzt -> nichts angepasst. */
#include "launcher_gui_int.h"
#include "launcher_modlib.h"
#include "launcher_hangar.h"
#include "launcher_wpjson.h"
#include "launcher_wpreset.h"
#include "loc_wpreset_file.h"
#include "launcher_wpjson_vec.inc"
#include "launcher_wpjson_v1.inc"

extern int g_loc_wpreset;
int mlib_test_find(int kind, const char *id);
int mlib_test_row(int i, int *kind, int *src, int *in_use, int *update, char *id, size_t cap, char *prof, size_t pcap);
void mlib_test_select(int i);
int wpx_apply_doc(const lwj_doc_t *imp, int own, char *msg, size_t cap);
int wpx_active(lwj_doc_t *d);
int wpx_tab_same(const lwp_entry *a, const lwp_entry *b, int n);
const char *w892_t_root8(void);

#define WHY(...)                                                                \
    do {                                                                        \
        if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__);     \
    } while (0)

#define W895_MLS_BUNDLED 4 /* MLS_BUNDLED (launcher_gui_modlib.c) */

static int w895_put(const char *p, const char *s, size_t n)
{
    FILE *f = NULL;
    if (u8_fopen_s(&f, p, "wb") != 0 || !f) return 0;
    fwrite(s, 1, n, f);
    fclose(f);
    return 1;
}

static int w895_exists(const char *p)
{
    return u8_GetFileAttributes(p) != INVALID_FILE_ATTRIBUTES;
}

static int w895_wexists(const wchar_t *p)
{
    return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}

static size_t w895_get(const wchar_t *p, void *buf, size_t cap)
{
    FILE *f = NULL;
    size_t n;
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    n = fread(buf, 1, cap, f);
    fclose(f);
    return n;
}

/* Manifest-Text: das echte (k_lwj_bundled) mit ersetztem Teil (from -> to), "" = unveraendert */
static void w895_manifest(char *out, size_t cap, const char *from, const char *to)
{
    const char *p = from[0] ? strstr(k_lwj_bundled, from) : NULL;
    if (!p) {
        strcpy_s(out, cap, k_lwj_bundled);
        return;
    }
    _snprintf_s(out, cap, _TRUNCATE, "%.*s%s%s", (int)(p - k_lwj_bundled), k_lwj_bundled, to, p + strlen(from));
}

/* ------------------------------------------------------------------ a Kern */
static void w895_core(int *pass, int *fail)
{
    static const struct { const char *from, *to; } kBad[] = {
        { "\"game\": \"loc\"", "\"game\": \"sb\"" },                                       /* VT-Konfiguration nur LoC */
        { "\"file\": \"community_default.sbloadout.json\"", "\"file\": \"../x.sbloadout.json\"" },
        { "\"file\": \"community_default.sbloadout.json\"", "\"file\": \"x.sbcontrols\"" },  /* Endung passt nicht */
        { "\"file\": \"community_default.sbloadout.json\"", "\"file\": \"a\\\\b.sbloadout.json\"" },
        { "\"gamebanana_mod_id\": 758219", "\"gamebanana_mod_id\": 0" },                  /* Datei ohne Mod */
        { "\"gamebanana_md5\": \"", "\"gamebanana_md5\": \"X" },
        { "\"id\": 1", "\"id\": 0" },
        { "\"steelbound-bundled-mods\"", "\"steelbound-bundled\"" },
        { "\"version\": 1", "\"version\": 2" },
        { "\"title\": \"LoC Community Default Loadouts\"", "\"title\": \"\"" },
        { "\"mod_version\": \"2.0\"", "\"mod_version\": \"2.0\\u00e4\"" },
        { "\"kind\": \"vtconfig\"", "\"kind\": \"texture\"" },
    };
    char why[600] = "", t[4096], buf[LML_ENTRY_MAX];
    lml_bundled_t b[LML_BUNDLED_MAX];
    lml_entry_t e, e2;
    lgb_origin_t o;
    static lgb_detail_t d;
    int n, i;
    n = lml_bundled_parse(k_lwj_bundled, strlen(k_lwj_bundled), b, LML_BUNDLED_MAX);
    if (n != 1 || b[0].no != 1 || b[0].kind != LML_K_VTCONFIG || !b[0].loc ||
        strcmp(b[0].file, "community_default.sbloadout.json") || strcmp(b[0].title, LWJ_COMM_NAME) ||
        strcmp(b[0].author, LWJ_COMM_AUTHOR) || strcmp(b[0].mod_version, LWJ_COMM_VERSION) || b[0].gb_mod < 0 ||
        strlen(b[0].gb_md5) != 32)
        WHY("shipped bundled_mods.json: n %d", n);
    for (i = 0; i < (int)(sizeof kBad / sizeof kBad[0]); i++) {
        w895_manifest(t, sizeof t, kBad[i].from, kBad[i].to);
        if (!strcmp(t, k_lwj_bundled)) WHY("bad %d: pattern not found", i);
        else if (lml_bundled_parse(t, strlen(t), b, LML_BUNDLED_MAX) != -1) WHY("bad %d accepted", i);
    }
    { /* zweimal dieselbe id bzw. Datei */
        const char *m = strstr(k_lwj_bundled, "{\n      \"id\"");
        const char *z = strstr(k_lwj_bundled, "}\n  ]");
        if (!m || !z) WHY("manifest layout");
        else {
            _snprintf_s(t, sizeof t, _TRUNCATE, "%.*s}, %.*s}\n  ]\n}\n", (int)(z - k_lwj_bundled), k_lwj_bundled,
                        (int)(z - m), m);
            if (lml_bundled_parse(t, strlen(t), b, LML_BUNDLED_MAX) != -1) WHY("duplicate id accepted");
        }
    }
    if (lml_bundled_parse("{}", 2, b, LML_BUNDLED_MAX) != -1 || lml_bundled_parse("[", 1, b, LML_BUNDLED_MAX) != -1)
        WHY("empty/broken manifest accepted");
    /* entry.json "bundled" + "hidden" */
    memset(&e, 0, sizeof e);
    e.kind = LML_K_VTCONFIG;
    e.loc = 1;
    strcpy_s(e.name, sizeof e.name, LWJ_COMM_NAME);
    strcpy_s(e.author, sizeof e.author, "Zeerust_");
    strcpy_s(e.mod_version, sizeof e.mod_version, "2.0");
    e.added = 1765800000;
    e.src = LML_SRC_BUNDLED;
    e.bundled = 1;
    strcpy_s(e.md5, sizeof e.md5, "00112233445566778899aabbccddeeff");
    strcpy_s(e.file_name, sizeof e.file_name, "community_default.sbloadout.json");
    e.mod_id = 9295;
    e.hidden = 1; /* W930: "hidden" wird nie mehr geschrieben, ein alter Eintrag mit "hidden": true wird noch gelesen */
    n = lml_entry_build(&e, buf, sizeof buf);
    if (n < 0 || lml_entry_parse(buf, (size_t)n, &e2) != LML_OK || e2.src != LML_SRC_BUNDLED || e2.bundled != 1 ||
        e2.hidden || e2.mod_id != 9295 || e2.file_id || strcmp(e2.md5, e.md5) || strcmp(e2.file_name, e.file_name) ||
        !strstr(buf, "\"type\": \"bundled\"") || strstr(buf, "hidden"))
        WHY("bundled entry round trip (%d)", n);
    else {
        char old[LML_ENTRY_MAX + 64];
        const char *nl = strchr(buf, '\n');
        _snprintf_s(old, sizeof old, _TRUNCATE, "{\n  \"hidden\": true,%s", nl ? nl : "");
        if (lml_entry_parse(old, strlen(old), &e2) != LML_OK || !e2.hidden || e2.src != LML_SRC_BUNDLED)
            WHY("legacy bundled entry with \"hidden\": true not read");
    }
    e2 = e;
    e2.src = LML_SRC_LOCAL;
    e2.bundled = 0;
    e2.mod_id = 0;
    e2.md5[0] = 0;
    if (lml_entry_valid(&e2)) WHY("hidden local entry valid (only bundled can be hidden)");
    e2 = e;
    e2.bundled = 0;
    if (lml_entry_valid(&e2)) WHY("bundled 0 valid");
    e2 = e;
    e2.mod_id = 0;
    e2.file_id = 7;
    if (lml_entry_valid(&e2)) WHY("bundled file id without mod valid");
    {
        const char *kDoc = "{\"format\": \"steelbound-mod-entry\", \"version\": 1, \"kind\": \"vtconfig\", \"game\": \"loc\", "
                           "\"name\": \"x\", \"author\": \"\", \"mod_version\": \"\", \"added\": 1, \"hidden\": 1, "
                           "\"source\": {\"type\": \"bundled\", \"bundled\": 1, \"md5\": "
                           "\"00112233445566778899aabbccddeeff\"}}";
        if (lml_entry_parse(kDoc, strlen(kDoc), &e2) == LML_OK) WHY("hidden as number accepted");
    }
    if (!lml_id_ok("bundled-1") || !lml_id_ok("bundled-9999") || lml_id_ok("bundled-0") || lml_id_ok("bundled-10000") ||
        lml_id_ok("bundled-") || lml_id_ok("bundled-01"))
        WHY("id bundled-<n>");
    /* Update ohne Datei-ID: MD5 der Zip */
    memset(&o, 0, sizeof o);
    memset(&d, 0, sizeof d);
    o.mod_id = 9295;
    strcpy_s(o.md5, sizeof o.md5, "00112233445566778899aabbccddeeff");
    d.id = 9295;
    d.nfiles = 1;
    d.files[0].id = 8295;
    d.files[0].t_added = 1765800000;
    d.files[0].size = 2504;
    strcpy_s(d.files[0].name, sizeof d.files[0].name, "loc_community_default_loadouts_2.0.zip");
    strcpy_s(d.files[0].md5, sizeof d.files[0].md5, "00112233445566778899AABBCCDDEEFF");
    if (lgb_update_file(&o, &d) != -1) WHY("same zip (md5) reported as update");
    strcpy_s(d.files[0].md5, sizeof d.files[0].md5, "ffeeddccbbaa99887766554433221100");
    if (lgb_update_file(&o, &d) != 0) WHY("other zip not reported as update");
    o.md5[0] = 0;
    if (lgb_update_file(&o, &d) != -1) WHY("no file id and no md5 -> update");
    o.file_id = 8295; /* Datei-ID bekannt: wie bisher */
    if (lgb_update_file(&o, &d) != -1) WHY("known file id = newest -> update");
    if (!why[0]) {
        GT_OK("74ao W895 core: shipped bundled_mods.json read (1 mod, head = file/launcher), 13 broken manifests refused "
              "(game, path, suffix, ids, md5, format, text), entry.json bundled round trip (W930: legacy hidden "
              "read, never written), hidden only for bundled, id bundled-<n>, update without file id by zip md5");
    } else {
        GT_FAIL("74ao W895 core", "%s", why);
    }
}

/* ------------------------------------------------------------------ b Abgleich */
static int w895_scan1(const char *root, lml_item_t *it) /* VT-Eintraege, Rueckgabe Zahl; it = erster */
{
    static lml_item_t items[LML_MAX];
    const int n = lml_scan(root, LML_K_VTCONFIG, items, LML_MAX, NULL);
    if (n > 0) *it = items[0];
    return n;
}

/* W930: alten Stand (W895) nachbilden - entry.json eines mitgelieferten Eintrags mit "hidden": true. 1 = ok */
static int w895_legacy_hide(const char *root, const char *id)
{
    char buf[LML_ENTRY_MAX], old[LML_ENTRY_MAX + 64], p[1300];
    lml_item_t it;
    const char *nl;
    int n;
    if (w895_scan1(root, &it) != 1 || strcmp(it.id, id)) return 0;
    n = lml_entry_build(&it.e, buf, sizeof buf);
    nl = n > 0 ? strchr(buf, '\n') : NULL;
    if (!nl) return 0;
    _snprintf_s(old, sizeof old, _TRUNCATE, "{\n  \"hidden\": true,%s", nl);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/vtconfigs/%s/entry.json", root, id);
    if (!w895_put(p, old, strlen(old))) return 0;
    return w895_scan1(root, &it) == 1 && it.e.hidden;
}

static void w895_sync(int *pass, int *fail, const char *base)
{
    char why[600] = "", root[1200], data[1200], mods[1300], ship[1300], pp[1300], md5[33], m2[33], t[4096];
    lml_bundled_t b[LML_BUNDLED_MAX];
    lml_item_t it;
    long long added;
    int n, c;
    _snprintf_s(root, sizeof root, _TRUNCATE, "%s/sync/mods", base);
    _snprintf_s(data, sizeof data, _TRUNCATE, "%s/sync/data", base);
    _snprintf_s(mods, sizeof mods, _TRUNCATE, "%s/mods", data);
    lcfg_mkdir_p(mods);
    _snprintf_s(ship, sizeof ship, _TRUNCATE, "%s/community_default.sbloadout.json", mods);
    w895_put(ship, k_lwj_fix_json, strlen(k_lwj_fix_json));
    n = lml_bundled_parse(k_lwj_bundled, strlen(k_lwj_bundled), b, LML_BUNDLED_MAX);
    if (n != 1 || !lgb_md5_file(ship, b[0].ship_md5)) WHY("setup");
    c = lml_bundled_sync(root, data, b, n, 1765800000, lgb_md5_file);
    if (c != 1 || w895_scan1(root, &it) != 1 || strcmp(it.id, "bundled-1") || it.e.src != LML_SRC_BUNDLED ||
        !it.has_payload || it.e.hidden || strcmp(it.e.mod_version, "2.0") || it.e.added != 1765800000)
        WHY("first sync: %d changed", c);
    lml_payload_path(root, LML_K_VTCONFIG, "bundled-1", pp, sizeof pp);
    if (!lgb_md5_file(pp, md5) || strcmp(md5, b[0].ship_md5)) WHY("payload differs from the shipped file");
    if ((c = lml_bundled_sync(root, data, b, n, 1765900000, lgb_md5_file)) != 0) WHY("second sync changed %d", c);
    /* R1 (2)+(4): Kopie mit fremdem Inhalt (Kopfdaten gleich) -> neu kopiert; ein vorab gelegter content.*.tmp als
     * harter Link auf eine fremde Datei wird entfernt, nicht beschrieben (fremde Datei bleibt unveraendert) */
    {
        char tp[1400], victim[1300], vm[33], vm2[33];
        wchar_t wtp[1400], wv[1300];
        static const char kV[] = "victim - must stay unchanged\r\n";
        _snprintf_s(victim, sizeof victim, _TRUNCATE, "%s/sync/victim.txt", base);
        _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s.tmp", pp);
        w895_put(victim, kV, sizeof kV - 1);
        lgb_md5_file(victim, vm);
        w895_put(pp, "{\"tampered\": 1}", 15);
        u8_to_w(tp, wtp, 1400);
        u8_to_w(victim, wv, 1300);
        DeleteFileW(wtp);
        if (!CreateHardLinkW(wtp, wv, NULL)) WHY("setup: hard link .tmp (%lu)", GetLastError());
        if ((c = lml_bundled_sync(root, data, b, n, 1765900000, lgb_md5_file)) != 1) WHY("tampered copy: %d changed", c);
        if (!lgb_md5_file(pp, md5) || strcmp(md5, b[0].ship_md5)) WHY("tampered copy not replaced");
        if (!lgb_md5_file(victim, vm2) || strcmp(vm, vm2)) WHY(".tmp link followed: foreign file overwritten");
        if (w895_exists(tp)) WHY(".tmp left behind");
        if (w895_scan1(root, &it) != 1 || strcmp(it.e.md5, b[0].ship_md5)) WHY("entry after re-copy");
        DeleteFileW(wv);
    }
    /* W930 (#272): ein frueher ausgeblendeter Eintrag (W895-Altbestand) wird beim naechsten Abgleich still wieder
     * sichtbar - einmal (danach unveraendert), added bleibt */
    added = it.e.added;
    if (!w895_legacy_hide(root, "bundled-1")) WHY("setup: legacy hidden entry");
    if ((c = lml_bundled_sync(root, data, b, n, 1765900000, lgb_md5_file)) != 1 || w895_scan1(root, &it) != 1 ||
        it.e.hidden || it.e.added != added || !it.has_payload)
        WHY("legacy hidden entry after sync: %d changed, hidden %d", c, it.e.hidden);
    if ((c = lml_bundled_sync(root, data, b, n, 1765900000, lgb_md5_file)) != 0) WHY("restore not once: %d changed", c);
    /* neue Steelbound-Version mit neuer Fassung: Datei + Version ersetzt, added bleibt */
    _snprintf_s(t, sizeof t, _TRUNCATE, "%s\n", k_lwj_fix_json);
    w895_put(ship, t, strlen(t));
    strcpy_s(b[0].mod_version, sizeof b[0].mod_version, "2.1");
    lgb_md5_file(ship, b[0].ship_md5);
    added = it.e.added;
    c = lml_bundled_sync(root, data, b, n, 1766000000, lgb_md5_file);
    if (c != 1 || w895_scan1(root, &it) != 1 || strcmp(it.e.mod_version, "2.1") || it.e.hidden || it.e.added != added ||
        strcmp(it.e.md5, b[0].ship_md5) || !lgb_md5_file(pp, m2) || strcmp(m2, b[0].ship_md5))
        WHY("update sync: %d changed, version %s, hidden %d", c, it.e.mod_version, it.e.hidden);
    if (lml_remove(root, LML_K_VTCONFIG, "bundled-1") == LML_OK && w895_exists(ship) == 0) WHY("shipped file deleted");
    if ((c = lml_bundled_sync(root, data, b, n, 1766000000, lgb_md5_file)) != 1) WHY("re-create after removal: %d", c);
    /* ausgelieferte Datei fehlt: Eintrag bleibt (Kopie) */
    _snprintf_s(t, sizeof t, _TRUNCATE, "%s.away", ship);
    MoveFileExA(ship, t, MOVEFILE_REPLACE_EXISTING);
    if ((c = lml_bundled_sync(root, data, b, n, 1766000000, lgb_md5_file)) != 0 || w895_scan1(root, &it) != 1) WHY("missing file: %d", c);
    MoveFileExA(t, ship, MOVEFILE_REPLACE_EXISTING);
    /* nicht mehr ausgeliefert: entfernt, die ausgelieferte Datei bleibt */
    if ((c = lml_bundled_sync(root, data, b, 0, 1766000000, lgb_md5_file)) != 1 || w895_scan1(root, &it) != 0 || !w895_exists(ship))
        WHY("no longer shipped: %d changed", c);
    if (lml_bundled_sync("", data, b, n, 1, lgb_md5_file) != -1) WHY("empty root accepted");
    if (!why[0]) {
        GT_OK("74ao W895 sync: bundled entry created (copy, md5 = shipped), unchanged on the next start, a copy with "
              "other content is replaced (R1), a planted .tmp link is removed, not followed (R1), a legacy "
              "hidden entry is shown again once (W930), a new shipped version replaces file + version (added kept), missing shipped file keeps the "
              "entry, entry removed when no longer shipped, the shipped file is never touched");
    } else {
        GT_FAIL("74ao W895 sync", "%s", why);
    }
}

/* ------------------------------------------------------------------ b2 Hangar (W897): Included = Bundled-Eintrag */
static void w895_hangar(int *pass, int *fail, const char *base)
{
    char why[600] = "", root[1200], data[1200], mods[1300], ship[1300];
    lml_bundled_t b[LML_BUNDLED_MAX];
    hg_item_t *it = (hg_item_t *)calloc(8, sizeof *it);
    lwj_doc_t *d = (lwj_doc_t *)calloc(1, sizeof *d);
    int n, k;
    _snprintf_s(root, sizeof root, _TRUNCATE, "%s/hangar/mods", base);
    _snprintf_s(data, sizeof data, _TRUNCATE, "%s/hangar/data", base);
    _snprintf_s(mods, sizeof mods, _TRUNCATE, "%s/mods", data);
    lcfg_mkdir_p(mods);
    _snprintf_s(ship, sizeof ship, _TRUNCATE, "%s/community_default.sbloadout.json", mods);
    if (!it || !d) WHY("memory");
    w895_put(ship, k_lwj_fix_json, strlen(k_lwj_fix_json));
    n = lml_bundled_parse(k_lwj_bundled, strlen(k_lwj_bundled), b, LML_BUNDLED_MAX);
    if (!why[0] && (n != 1 || !lgb_md5_file(ship, b[0].ship_md5) || lml_bundled_sync(root, data, b, n, 1765800000, lgb_md5_file) != 1))
        WHY("setup");
    if (!why[0]) {
        /* ohne Tabelle (Aufrufer laesst sie bei vorhandenem Eintrag weg): genau ein "Included", aus dem Library-Eintrag */
        k = hg_coll_scan(root, NULL, it, 8);
        if (k != 1 || it[0].src != HG_SRC_INCL || it[0].e.src != LML_SRC_BUNDLED || strcmp(it[0].id, "bundled-1") ||
            it[0].kind != HG_K_WS || it[0].nsets <= 0)
            WHY("scan: %d items, src %d/%d", k, k > 0 ? it[0].src : -1, k > 0 ? it[0].e.src : -1);
        else if (hg_coll_load_ws(root, NULL, &it[0], d) != 0 || d->n != it[0].nsets)
            WHY("load: %d sets", d->n);
        /* W930 (#272): im Hangar nicht entfernbar (Kern lehnt ab), Library-Eintrag und Datei bleiben */
        else if (hg_coll_removable(&it[0]) || hg_coll_remove(root, &it[0]) != -1 || hg_coll_scan(root, NULL, it, 8) != 1 ||
                 !w895_exists(ship))
            WHY("Included removable in the Hangar");
        else {
            lml_item_t li;
            if (w895_scan1(root, &li) != 1 || li.e.hidden || !li.has_payload) WHY("Library entry changed by remove");
            /* alter Stand (W895 ausgeblendet): der Hangar zeigt den Eintrag trotzdem, der Abgleich schreibt ihn neu */
            else if (!w895_legacy_hide(root, "bundled-1") || hg_coll_scan(root, NULL, it, 8) != 1)
                WHY("legacy hidden entry not shown in the Hangar");
            else if (lml_bundled_sync(root, data, b, n, 1765800000, lgb_md5_file) != 1 || w895_scan1(root, &li) != 1 ||
                     li.e.hidden)
                WHY("legacy hidden flag not cleared by the sync");
        }
    }
    if (!why[0]) {
        GT_OK("74ao W895 hangar: the bundled Library entry is the Hangar item 'Included with Steelbound' (one source, "
              "sets load from the Library copy); W930: it cannot be removed (core refuses, entry and file stay), a legacy "
              "hidden entry is shown and the sync clears the flag");
    } else {
        GT_FAIL("74ao W895 hangar", "%s", why);
    }
    free(it);
    free(d);
}

/* ------------------------------------------------------------------ c Library, Browse, Community default */
static void w895_library(int *pass, int *fail, const char *base)
{
    char why[600] = "", data[1200], mods[1300], ship[1300], packs[1300], senv[1100], t[4096], id[40], pp[1300];
    wchar_t wd[1300];
    lgb_origin_t org[16];
    int i, k, src, use, upd, kind, n, had, conf0 = g_wpl_confirm_auto;
    lwj_doc_t *a = (lwj_doc_t *)calloc(1, sizeof *a);
    if (!a) return;
    _snprintf_s(data, sizeof data, _TRUNCATE, "%s\\data", base);
    _snprintf_s(mods, sizeof mods, _TRUNCATE, "%s\\mods", data);
    lcfg_mkdir_p(mods);
    _snprintf_s(ship, sizeof ship, _TRUNCATE, "%s\\community_default.sbloadout.json", mods);
    w895_put(ship, k_lwj_fix_json, strlen(k_lwj_fix_json));
    w895_manifest(t, sizeof t, "\"gamebanana_mod_id\": 758219", "\"gamebanana_mod_id\": 9295");
    _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\bundled_mods.json", data);
    w895_put(pp, t, strlen(t));
    _snprintf_s(packs, sizeof packs, _TRUNCATE, "%s\\packs", base);
    lcfg_mkdir_p(packs);
    had = u8_GetEnv("SB_PACKS_DIR", senv, sizeof senv) > 0;
    gt_setenv("SB_PACKS_DIR", packs);
    u8_to_w(data, wd, 1300);
    wcscpy_s(g_mlib_test_data, 600, wd);
    mlib_bundled_reset();
    loctab_set_game(LGAME_LOC);
    mlib_refresh();
    i = mlib_test_find(LGB_KIND_LOADOUT, "bundled-1");
    if (i < 0 || mlib_test_row(i, &kind, &src, &use, &upd, NULL, 0, NULL, 0) || src != W895_MLS_BUNDLED)
        WHY("bundled row missing (%d)", i);
    if (!mlib_bundled_mod(LGB_KIND_LOADOUT, 9295) || mlib_bundled_mod(LGB_KIND_LOADOUT, 9296) ||
        mlib_bundled_mod(LGB_KIND_CONTROLS, 9295))
        WHY("Browse: bundled mod id");
    n = mlib_gb_origins(org, 16);
    for (k = 0, i = -1; k < n; k++)
        if (org[k].mod_id == 9295) i = k;
    if (i < 0 || org[i].file_id != 1939093 || strlen(org[i].md5) != 32) WHY("update check: bundled mod not asked (%d)", n);
    if (strcmp(LT("gui.gb_bundled"), "Included with Steelbound") && strcmp(LT("gui.gb_bundled"), "In Steelbound enthalten"))
        WHY("text gui.gb_bundled");
    /* W930 (#272): mitgeliefert -> kein Remove (Knopf weg, Hinweis statt dessen; der Befehl aendert nichts), Eintrag und
     * Datei bleiben; ein frueher ausgeblendeter Eintrag (W895-Altbestand) ist nach dem naechsten Start wieder da */
    mod_tab_open(1); /* Mods > Library */
    i = mlib_test_find(LGB_KIND_LOADOUT, "bundled-1");
    mlib_test_select(i);
    if (i < 0 || mlib_visible(ID_ML_USE, P_MODS) != 1 || mlib_visible(ID_ML_REMOVE, P_MODS) != 0)
        WHY("bundled: Remove offered (row %d, use %d, remove %d)", i, mlib_visible(ID_ML_USE, P_MODS),
            mlib_visible(ID_ML_REMOVE, P_MODS));
    mlib_command(ID_ML_REMOVE, BN_CLICKED);
    mlib_refresh();
    if (mlib_test_find(LGB_KIND_LOADOUT, "bundled-1") < 0 || !w895_exists(ship)) WHY("bundled: removed or file gone");
    {
        char mr[1100];
        lml_item_t li;
        if (mlib_root(mr, sizeof mr) || !w895_legacy_hide(mr, "bundled-1")) {
            WHY("setup: legacy hidden Library entry");
        } else {
            mlib_bundled_reset(); /* = naechster Start */
            mlib_refresh();
            if (mlib_test_find(LGB_KIND_LOADOUT, "bundled-1") < 0 || w895_scan1(mr, &li) != 1 || li.e.hidden)
                WHY("legacy hidden entry not shown again after start");
        }
    }
    /* "Community default..." = mitgelieferter Eintrag (in use), Textform passt -> Community aktiv (Schluessel leer) */
    g_wpl_confirm_auto = 1;
    wpx_command(ID_LOC_WPDEFAULT, BN_CLICKED);
    mlib_refresh();
    i = mlib_test_find(LGB_KIND_LOADOUT, "bundled-1");
    if (i < 0 || mlib_test_row(i, &kind, &src, &use, &upd, id, sizeof id, NULL, 0) || !use)
        WHY("Community default: bundled entry not in use");
    if (wpx_active(a) != 0 || a->n != 93) WHY("Community default: active %d sets, not the community table", a->n);
    /* R1 (3): bundled_mods.json fehlt bzw. ist ungueltig -> kein Abgleich, der Eintrag bleibt (in use);
     * erst eine gelesene Liste ohne ihn entfernt ihn (Fall sync) */
    {
        static const char *const kBad[2] = { NULL, "{\"format\": " };
        char away[1400];
        _snprintf_s(away, sizeof away, _TRUNCATE, "%s.away", pp);
        for (k = 0; k < 2; k++) {
            if (!kBad[k]) MoveFileExA(pp, away, MOVEFILE_REPLACE_EXISTING);
            else w895_put(pp, kBad[k], strlen(kBad[k]));
            mlib_bundled_reset();
            mlib_refresh();
            i = mlib_test_find(LGB_KIND_LOADOUT, "bundled-1");
            if (i < 0 || mlib_test_row(i, &kind, &src, &use, &upd, NULL, 0, NULL, 0) || src != W895_MLS_BUNDLED || !use)
                WHY("bundled_mods.json %s: bundled entry dropped (%d)", k ? "invalid" : "missing", i);
        }
        DeleteFileA(pp);
        MoveFileExA(away, pp, MOVEFILE_REPLACE_EXISTING);
        mlib_bundled_reset();
        mlib_refresh();
        if (mlib_test_find(LGB_KIND_LOADOUT, "bundled-1") < 0) WHY("bundled entry after restoring the manifest");
    }
    g_wpl_confirm_auto = conf0;
    if (!why[0]) {
        GT_OK("74ao W895 library: bundled entry present (Included with Steelbound), W930: no Remove for it (entry and file "
              "stay), a legacy hidden entry is back after the next start, Browse knows the mod id, update check asks GameBanana for it, Community "
              "default applies the bundled entry (in use, community table active, 93 sets), missing/invalid "
              "bundled_mods.json keeps the entry (R1)");
    } else {
        GT_FAIL("74ao W895 library", "%s", why);
    }
    if (had) gt_setenv("SB_PACKS_DIR", senv);
    else SetEnvironmentVariableA("SB_PACKS_DIR", NULL);
    free(a);
}

/* ------------------------------------------------------------------ d Upgrade von der bisherigen Tabelle */
static void w895_upgrade(int *pass, int *fail, const char *base)
{
    static uint8_t p0[LWPF_SIZE], p1[LWPF_SIZE];
    char why[600] = "", v[40] = "", t[1600] = "", senv[1100], packs[1300];
    wchar_t pil[1300], mk[1300], hdd0[600];
    const int wp0 = g_loc_wpreset, conf0 = g_wpl_confirm_auto;
    int had, k;
    lwj_doc_t *a = (lwj_doc_t *)calloc(1, sizeof *a);
    if (!a) return;
    _snprintf_s(packs, sizeof packs, _TRUNCATE, "%s\\packs", base);
    had = u8_GetEnv("SB_PACKS_DIR", senv, sizeof senv) > 0;
    gt_setenv("SB_PACKS_DIR", packs);
    _snwprintf_s(pil, 1300, _TRUNCATE, L"%s\\TDATA\\43430009\\SYSTEMLINK\\LINKUSER", g_wpl_test_hdd);
    _snwprintf_s(mk, 1300, _TRUNCATE, L"%s\\community_v2_checked.txt", g_wpx_test_dir);
    /* Ausgangslage vor dem Update: bisherige Community-Tabelle (v1) in den Piloten und aktiv (Schluessel leer), Option an */
    if (lwj_parse(k_lwj_comm_v1_json, strlen(k_lwj_comm_v1_json), a) != LWJ_OK || a->n != 91 ||
        wpx_apply_doc(a, 0, t, sizeof t) != 0)
        WHY("setup v1: %s", t);
    g_loc_wpreset = 1;
    DeleteFileW(mk);
    if (w895_get(pil, p0, LWPF_SIZE) != LWPF_SIZE) WHY("pilot");
    g_wpx_test_pin = 1;
    wpx_comm_pin_reset();
    wpx_comm_pin();
    w895_get(pil, p1, LWPF_SIZE);
    if (wpx_active(a) != 1 || strcmp(a->name, "Community Default Loadouts") || a->n != 91 || strcmp(a->mod_version, "1.0"))
        WHY("old table not kept: %s %d sets v%s", a->name, a->n, a->mod_version);
    if (memcmp(p0, p1, LWPF_SIZE) != 0) WHY("pilot changed by the update");
    if (!w895_wexists(mk)) WHY("marker missing");
    if (!wpx_comm_newer(v, sizeof v) || strcmp(v, LWJ_COMM_VERSION)) WHY("no new-version hint (%s)", v);
    if (!strstr(wpx_card_text(t, sizeof t), LT("gui.wpx_comm_new"))) WHY("card text without hint");
    wpx_comm_pin_reset(); /* zweiter Start: Marke -> nichts */
    wpx_comm_pin();
    if (wpx_active(a) != 1 || a->n != 91) WHY("second start changed the active configuration");
    /* "Review new version..." = Auswahl (Selbsttest: alle Saetze), danach v2 aktiv und kein Hinweis */
    g_wpl_confirm_auto = 1;
    wpx_command(ID_LOC_WPDEFAULT, BN_CLICKED);
    w895_get(pil, p1, LWPF_SIZE);
    if (wpx_comm_newer(v, sizeof v)) WHY("hint after applying the new version");
    if (wpx_active(a) < 0 || a->n != 93 || strcmp(a->mod_version, LWJ_COMM_VERSION)) WHY("after review: %d sets", a->n);
    if (!memcmp(p0, p1, LWPF_SIZE)) WHY("review: pilot not written");
    /* nie benutzt (Option aus, keine Sicherung): nichts angepasst, nur die Marke */
    wpx_apply_doc(a, 0, t, sizeof t); /* Community aktiv (Schluessel leer) */
    g_loc_wpreset = 0;
    wcscpy_s(hdd0, 600, g_wpl_test_hdd);
    _snwprintf_s(g_wpl_test_hdd, 600, _TRUNCATE, L"%S\\hdd_empty", base);
    CreateDirectoryW(g_wpl_test_hdd, NULL);
    DeleteFileW(mk);
    wpx_comm_pin_reset();
    wpx_comm_pin();
    if (wpx_active(a) != 0 || !w895_wexists(mk) || wpx_comm_newer(v, sizeof v)) WHY("unused community table pinned");
    wcscpy_s(g_wpl_test_hdd, 600, hdd0);
    /* R1 (1): Launcher-Start auf dem SB-Tab (Uebernahme beim Start) bzw. Wechsel SB -> LoC: die bisherige Tabelle bleibt
     * fuer neue Piloten aktiv (v1), nie still v2 */
    for (k = 0; k < 2; k++) {
        if (lwj_parse(k_lwj_comm_v1_json, strlen(k_lwj_comm_v1_json), a) != LWJ_OK || wpx_apply_doc(a, 0, t, sizeof t))
            WHY("setup v1 (%d): %s", k, t);
        g_loc_wpreset = 1;
        DeleteFileW(mk);
        loctab_set_game(LGAME_SB);
        wpx_comm_pin_reset();
        if (k == 0) wpx_comm_pin(); /* gui_fill: unabhaengig vom Tab */
        else loctab_set_game(LGAME_LOC);
        if (wpx_active(a) != 1 || a->n != 91 || strcmp(a->mod_version, "1.0") || !w895_wexists(mk))
            WHY("%s: new pilots get %d sets v%s (want the kept v1 table)", k ? "switch SB->LoC" : "start on SB", a->n,
                a->mod_version);
    }
    loctab_set_game(LGAME_LOC);
    /* R1 (5): Saetze feldweise verglichen */
    {
        lwp_entry x[2], y[2];
        memset(x, 0x11, sizeof x);
        memset(y, 0x22, sizeof y);
        for (k = 0; k < 2; k++) {
            x[k].vt = y[k].vt = (uint8_t)k;
            x[k].type = y[k].type = 1;
            x[k].tank = y[k].tank = 0;
            memset(x[k].w, 5, sizeof x[k].w);
            memset(y[k].w, 5, sizeof y[k].w);
        }
        if (!wpx_tab_same(x, y, 2)) WHY("field compare: equal sets differ");
        y[1].w[5] = 6;
        if (wpx_tab_same(x, y, 2)) WHY("field compare: weapon change not seen");
    }
    g_wpx_test_pin = 0;
    g_loc_wpreset = wp0;
    g_wpl_confirm_auto = conf0;
    if (!why[0]) {
        GT_OK("74ao W895 upgrade: old community table active + used -> kept as the active configuration (91 sets, v1.0), "
              "pilots unchanged, card shows the new version, second start changes nothing, Review new version... = "
              "selection (then v2 active, no hint); never used -> nothing pinned; start on the SB tab and switch SB->LoC "
              "keep v1 for new pilots (R1); sets compared field by field (R1)");
    } else {
        GT_FAIL("74ao W895 upgrade", "%s", why);
    }
    if (had) gt_setenv("SB_PACKS_DIR", senv);
    else SetEnvironmentVariableA("SB_PACKS_DIR", NULL);
    free(a);
}

__declspec(noinline) void w895_gui_selftest(int *pass, int *fail)
{
    char base[1200];
    const int g0 = g_game;
    w895_core(pass, fail);
    _snprintf_s(base, sizeof base, _TRUNCATE, "%s\\w895", w892_t_root8());
    lcfg_mkdir_p(base);
    w895_sync(pass, fail, base);
    w895_hangar(pass, fail, base);
    w895_library(pass, fail, base);
    w895_upgrade(pass, fail, base);
    g_mlib_test_data[0] = 0;
    mlib_bundled_reset();
    loctab_set_game(g0);
}

/* ------------------------------------------------------------------ Bilder */
/* --ui-shot mods --state loc_w894_lib_w895 / loc_w894_browse_w895 (ueber w894_shot_state): Test-Client-Ordner mit
 * data/bundled_mods.json (GameBanana-ID = VT-Paket der Attrappe 9201) + data/mods/community_default.sbloadout.json */
void w895_shot_prep(const char *cdir)
{
    char p[1300], t[4096];
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/data/mods", cdir);
    lcfg_mkdir_p(p);
    strcat_s(p, sizeof p, "/community_default.sbloadout.json");
    w895_put(p, k_lwj_fix_json, strlen(k_lwj_fix_json));
    w895_manifest(t, sizeof t, "\"gamebanana_mod_id\": 758219", "\"gamebanana_mod_id\": 9201");
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/data/bundled_mods.json", cdir);
    w895_put(p, t, strlen(t));
    g_mlib_test_data[0] = 0;
    mlib_bundled_reset();
}
