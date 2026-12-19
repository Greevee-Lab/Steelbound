/* launcher_gui_test_w894.c - W894 MODS: Selbsttest Mods > Browse / Library (Fall 74ad) und Beleg-Zustaende fuer
 * --ui-shot mods|packs|controls|tools --state w894_* bzw. loc_w894_*. Laeuft innerhalb des W892-Tests (gleiche
 * Umgebung: Test-Ordner, Testpilot, GameBanana-Attrappe, kein Netz) und nur in eigenen TEMP-Ordnern:
 *  a Kern: entry.json lesen/schreiben (Rundweg, Ablehnungen, unbekannte Schluessel), Ordnernamen nur aus Mustern,
 *    Ablage anlegen/ersetzen/entfernen, kaputte Eintraege uebersprungen, zuletzt angewendet, Uebernahme-Marke
 *  b Aufbau: Hauptpunkt Mods nach Packs (SB/LoC), Unterpunkte nur auf Mods, Packs ohne Unterpunkte mit "Mod
 *    manager...", Library ohne Netz, Spruenge "Mod manager..." aus Packs/Controls/VT configuration, Arten in Browse
 *  c Library: Uebernahme (Profile user_*, aktive VT-Konfiguration), Download -> Library (nicht angewendet), Use... je
 *    Art, Status "in use", Filter, lokale Importe, Update-Pruefung + Download update, Remove je Art (Steuerung mit
 *    beiden Wegen, auch in Verwendung), Apply from library (auch leer).
 *  Nachtrag 1: N1 library (Uebernahme je Art/Spiel, eigenes Profil "migrated", kein verwaistes Profil, veralteter
 *    Profilverweis + MD5, lange Dateinamen, Apply from library waehrend die Liste neu laedt), N1 drawing (gezeigtes Bild
 *    der Listen direkt nach dem Unterseitenwechsel, ohne nachgezeichnete Zeilen). */
#include "launcher_gui_int.h"
#include "launcher_modlib.h"
#include "launcher_wpjson.h"
#include "launcher_wpreset.h"
#include "loc_wpreset_file.h"

void gbc_test_transport(lgb_transport_fn fn, void *ctx);
void gbc_test_reset(void);
int gbc_test_state(int *gs, int *nlist, int *sel, int *nf, int *installing);
int gbc_test_kind(int *nocat, int *gid);
void gbc_test_select(int row);
const wchar_t *w892_t_path(int k);
const char *w892_t_root8(void);
void w892_t_mock(int on, const char *packs_dir);
int w892_t_env(void);
int w892_t_tr(void *tctx, const char *url, int head, lgb_resp_t *r, lgb_sink_fn sink, void *sctx, volatile LONG *cancel);
void w892_t_cx(char *path, size_t cap, char md5[33], long long *sz);
void w892_t_fresh_pilot(unsigned seed);
int mlib_test_rows(void);
void mlib_test_vt_apply(const char *id);
void *hangar_test_state(int what);
int hangar_is_open(void);
int mlib_test_row(int i, int *kind, int *src, int *in_use, int *update, char *id, size_t cap, char *prof, size_t pcap);
int mlib_test_find(int kind, const char *id);
void mlib_test_select(int i);
void mlib_test_filter(int kind);
int mlib_test_filter_n(void);
int lgb_t_mk_pack(const char *base, const char *name, const char *id, const char *ver, const char *game_json,
                  char *dir, size_t cap);
int packs_fixture_zip(const char *dir, const char *zpath);
void packs_fixture_rm(const char *dir);
int wpx_apply_doc(const lwj_doc_t *imp, int own, char *msg, size_t cap);
int wpx_active(lwj_doc_t *d);

#define WHY(...)                                                                \
    do {                                                                        \
        if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__);     \
    } while (0)

static int w894_exists(const char *p)
{
    return u8_GetFileAttributes(p) != INVALID_FILE_ATTRIBUTES;
}

static int w894_put(const char *p, const char *s)
{
    FILE *f = NULL;
    if (u8_fopen_s(&f, p, "wb") != 0 || !f) return 0;
    fwrite(s, 1, strlen(s), f);
    fclose(f);
    return 1;
}

static void w894_rm(const char *d) /* eigener Test-Ordner, rekursiv */
{
    wchar_t w[1300], pat[1300], p[1300];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    u8_to_w(d, w, 1300);
    if (GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES && (GetFileAttributesW(w) & FILE_ATTRIBUTE_REPARSE_POINT)) {
        RemoveDirectoryW(w);
        return;
    }
    _snwprintf_s(pat, 1300, _TRUNCATE, L"%s\\*", w);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            char p8[1300];
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            _snwprintf_s(p, 1300, _TRUNCATE, L"%s\\%s", w, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { /* Junction: nur die Verbindung, nie das Ziel */
                if (!RemoveDirectoryW(p)) DeleteFileW(p);
            } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                w_to_u8(p, p8, (int)sizeof p8);
                w894_rm(p8);
            } else {
                DeleteFileW(p);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(w);
}

static void w894_entry(lml_entry_t *e, int kind, int gb)
{
    memset(e, 0, sizeof *e);
    e->kind = kind;
    e->loc = 1;
    strcpy_s(e->name, sizeof e->name, kind == LML_K_CONTROLS ? "Swapped \"Mouse\" \\ Buttons \xC3\xA4" : "Desert Patrol");
    strcpy_s(e->author, sizeof e->author, "Tester");
    strcpy_s(e->mod_version, sizeof e->mod_version, "1.0");
    e->added = 1765700000;
    if (kind == LML_K_CONTROLS) strcpy_s(e->profile, sizeof e->profile, "user_swapped_mouse");
    if (gb) {
        e->src = LML_SRC_GB;
        e->mod_id = 9202;
        e->file_id = 8202;
        strcpy_s(e->md5, sizeof e->md5, "0123456789abcdef0123456789abcdef");
        strcpy_s(e->file_name, sizeof e->file_name, "Steelbound_Controls_1.0.zip");
        e->file_date = 1765700000;
    } else {
        strcpy_s(e->file_name, sizeof e->file_name, "my.sbcontrols");
    }
}

/* ------------------------------------------------------------------ a Kern */
static void w894_core(int *pass, int *fail)
{
    static char buf[LML_ENTRY_MAX * 2], b2[LML_ENTRY_MAX], big[LML_ENTRY_MAX + 64];
    static lml_item_t it[16];
    static const struct {
        const char *from, *to;
        int want;
    } kBad[] = {
        { "\"version\": 1", "\"version\": 2", LML_E_FORMAT },
        { "steelbound-mod-entry", "steelbound-loadout", LML_E_FORMAT },
        { "\"kind\": \"controls\"", "\"kind\": \"texture\"", LML_E_FIELD },
        { "\"game\": \"loc\"", "\"game\": \"xbox\"", LML_E_FIELD },
        { "\"name\": \"Swapped", "\"name\": \"\", \"x\": \"", LML_E_FIELD },
        { "\"author\": \"Tester\"", "\"author\": \"Tes\\u202eter\"", LML_E_FIELD },
        { "\"author\": \"Tester\"", "\"author\": \"Tes\\u0001ter\"", LML_E_FIELD },
        { "\"author\": \"Tester\"", "\"author\": \"Tes\\ud800ter\"", LML_E_FIELD },
        { "\"profile\": \"user_swapped_mouse\"", "\"profile\": \"default_full\"", LML_E_FIELD },
        { "\"profile\": \"user_swapped_mouse\"", "\"profile\": \"user_../x\"", LML_E_FIELD },
        { "\"md5\": \"0123456789abcdef0123456789abcdef\"", "\"md5\": \"XYZ\"", LML_E_FIELD },
        { "\"mod\": 9202", "\"mod\": 0", LML_E_FIELD },
        { "\"mod\": 9202", "\"mod\": 1e3", LML_E_FIELD },
        { "\"type\": \"gamebanana\"", "\"type\": \"http\"", LML_E_FIELD },
        { "\"format\"", "\"format\": \"x\", \"format\"", LML_E_JSON },
        { "\"added\": 1765700000", "\"added\": NaN", LML_E_JSON },
        { "\"added\": 1765700000", "\"added\": -5", LML_E_FIELD },
        { "\"mod_version\": \"1.0\"", "\"mod_version\": \"1.0\\u00e4\"", LML_E_FIELD },
    };
    static const char *const kIdOk[] = { "gb1-2", "gb999999999-999999999", "local-1", "local-9999" };
    static const char *const kIdBad[] = { "gb0-1", "gb01-2", "gb1-2/..", "..", "local-0", "local-10000", "GB1-2",
                                          "gb1-", "local-", "gb1-2 ", "con", "gb1-2\\x", "", "local-1.", "gb1234567890-1" };
    lml_entry_t e, d;
    char why[400] = "", root[1100], id[40], id2[40], p[1300], s8[1300], c[200];
    int n, rc, i, bad;
    w894_entry(&e, LML_K_CONTROLS, 1);
    n = lml_entry_build(&e, buf, sizeof buf);
    rc = n > 0 ? lml_entry_parse(buf, (size_t)n, &d) : -1;
    if (rc != LML_OK || lml_entry_build(&d, b2, sizeof b2) != n || memcmp(buf, b2, (size_t)n) != 0 || d.unknown)
        WHY("round trip gamebanana: rc %d", rc);
    for (i = 0; i < (int)(sizeof kBad / sizeof kBad[0]); i++) {
        const char *a = strstr(buf, kBad[i].from);
        size_t at, fl = strlen(kBad[i].from), tl = strlen(kBad[i].to);
        if (!a) {
            WHY("bad %d: anchor", i);
            break;
        }
        at = (size_t)(a - buf);
        memcpy(b2, buf, at);
        memcpy(b2 + at, kBad[i].to, tl);
        strcpy_s(b2 + at + tl, sizeof b2 - at - tl, a + fl);
        rc = lml_entry_parse(b2, strlen(b2), &d);
        if (rc != kBad[i].want || d.kind || d.name[0] || d.profile[0]) {
            WHY("bad %d (%s): rc %d want %d, fields left", i, kBad[i].to, rc, kBad[i].want);
            break;
        }
    }
    rc = lml_entry_parse(buf, (size_t)n - 3, &d); /* abgeschnitten */
    if (rc != LML_E_JSON || d.kind) WHY("truncated: rc %d", rc);
    memset(big, ' ', sizeof big);
    memcpy(big, buf, (size_t)n);
    if (lml_entry_parse(big, LML_ENTRY_MAX + 1, &d) != LML_E_BIG) WHY("too big accepted");
    if (lml_entry_parse("[1,2]", 5, &d) != LML_E_JSON) WHY("array accepted");
    /* unbekannte Schluessel: gezaehlt, ignoriert */
    strcpy_s(b2, sizeof b2, buf);
    {
        char *q = strstr(b2, "\"source\": {");
        if (q) {
            memmove(q + 11 + 9, q + 11, strlen(q + 11) + 1);
            memcpy(q + 11, "\"x\": 2, ", 8);
            q[11 + 8] = ' ';
        }
        q = strchr(b2, '{');
        if (q) {
            memmove(q + 1 + 12, q + 1, strlen(q + 1) + 1);
            memcpy(q + 1, "\"extra\": 1, ", 12);
        }
    }
    rc = lml_entry_parse(b2, strlen(b2), &d);
    if (rc != LML_OK || d.unknown != 2 || d.mod_id != 9202) WHY("unknown keys: rc %d unknown %d", rc, d.unknown);
    /* lokal: Rundweg; VT mit Profil / VT in SB abgelehnt (Schreiber baut es gar nicht erst) */
    w894_entry(&e, LML_K_CONTROLS, 0);
    n = lml_entry_build(&e, buf, sizeof buf);
    if (n <= 0 || lml_entry_parse(buf, (size_t)n, &d) != LML_OK || d.src != LML_SRC_LOCAL || strcmp(d.file_name, "my.sbcontrols"))
        WHY("round trip local");
    w894_entry(&e, LML_K_VTCONFIG, 0);
    strcpy_s(e.profile, sizeof e.profile, "user_x");
    if (lml_entry_build(&e, buf, sizeof buf) >= 0) WHY("vt with profile built");
    e.profile[0] = 0;
    e.loc = 0;
    if (lml_entry_build(&e, buf, sizeof buf) >= 0) WHY("vt for SB built");
    /* Ordnernamen */
    for (i = 0; i < (int)(sizeof kIdOk / sizeof kIdOk[0]); i++)
        if (!lml_id_ok(kIdOk[i])) WHY("id refused: %s", kIdOk[i]);
    for (i = 0; i < (int)(sizeof kIdBad / sizeof kIdBad[0]); i++)
        if (lml_id_ok(kIdBad[i])) WHY("id accepted: %s", kIdBad[i]);
    /* Netztext zuschneiden */
    lml_name_clean("a\xE2\x80\xAE" "b\x01" "c \xC3\xA4 ", c, sizeof c, 80);
    if (strcmp(c, "abc \xC3\xA4")) WHY("name clean: '%s'", c);
    memset(big, 0, sizeof big);
    for (i = 0; i < 100; i++) memcpy(big + i * 2, "\xC3\xA4", 2);
    lml_name_clean(big, c, sizeof c, 81);
    if (strlen(c) != 80) WHY("name cut: %u bytes", (unsigned)strlen(c));
    /* Ablage */
    _snprintf_s(root, sizeof root, _TRUNCATE, "%s/w894_core/mods", w892_t_root8());
    w_to_u8(w892_t_path(4), s8, (int)sizeof s8);
    w894_entry(&e, LML_K_CONTROLS, 0);
    if (lml_add(root, &e, s8, id, sizeof id) != LML_OK || strcmp(id, "local-1")) WHY("add local: %s", id);
    if (lml_add(root, &e, s8, id, sizeof id) != LML_OK || strcmp(id, "local-2")) WHY("add local 2: %s", id);
    w894_entry(&e, LML_K_CONTROLS, 1);
    if (lml_add(root, &e, s8, id, sizeof id) != LML_OK || strcmp(id, "gb9202-8202")) WHY("add gb: %s", id);
    strcpy_s(e.name, sizeof e.name, "Replaced");
    if (lml_add(root, &e, NULL, id2, sizeof id2) != LML_OK || strcmp(id2, id)) WHY("replace gb: %s", id2);
    n = lml_scan(root, LML_K_CONTROLS, it, 16, &bad);
    if (n != 3 || bad) WHY("scan: %d entries, %d bad", n, bad);
    for (i = 0; i < n; i++) {
        if (!strcmp(it[i].id, "gb9202-8202") && (it[i].has_payload || strcmp(it[i].e.name, "Replaced")))
            WHY("replaced entry: payload %d name %s", it[i].has_payload, it[i].e.name);
        if (!strncmp(it[i].id, "local-", 6) && !it[i].has_payload) WHY("local payload missing");
    }
    if (!lml_find_gb(root, LML_K_CONTROLS, 9202, 8202, id2, sizeof id2) || lml_find_gb(root, LML_K_CONTROLS, 9202, 1, NULL, 0))
        WHY("find gb");
    lml_remove(root, LML_K_CONTROLS, "local-1");
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/controls/local-1", root);
    if (w894_exists(p) || lml_scan(root, LML_K_CONTROLS, it, 16, &bad) != 2) WHY("remove: dir left");
    if (lml_remove(root, LML_K_CONTROLS, "../controls") == LML_OK) WHY("remove with path accepted");
    /* kaputte/fremde Ordner: uebersprungen */
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/controls/local-7", root);
    lcfg_mkdir_p(p);
    strcat_s(p, sizeof p, "/entry.json");
    w894_put(p, "{\"format\": \"steelbound-mod-entry\", \"version\": 1, \"kind\": \"controls\"");
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/controls/evil..x", root);
    lcfg_mkdir_p(p);
    n = lml_entry_build(&e, buf, sizeof buf);
    strcat_s(p, sizeof p, "/entry.json");
    w894_put(p, buf);
    n = lml_scan(root, LML_K_CONTROLS, it, 16, &bad);
    if (n != 2 || bad != 1) WHY("broken/foreign dirs: %d entries, %d bad", n, bad);
    /* VT: zuletzt angewendet, beim Entfernen weg */
    w894_entry(&e, LML_K_VTCONFIG, 0);
    w_to_u8(w892_t_path(3), s8, (int)sizeof s8);
    if (lml_add(root, &e, s8, id, sizeof id) != LML_OK || strcmp(id, "local-1")) WHY("vt add: %s", id);
    lml_last_set(root, id);
    lml_last_get(root, id2, sizeof id2);
    if (strcmp(id2, id)) WHY("last applied: %s", id2);
    if (lml_last_set(root, "../x") == LML_OK) WHY("last applied with path accepted");
    lml_remove(root, LML_K_VTCONFIG, id);
    lml_last_get(root, id2, sizeof id2);
    if (id2[0]) WHY("last applied after remove: %s", id2);
    if (lml_migrated(root, LML_K_CONTROLS) || lml_migrated_mark(root, LML_K_CONTROLS) != LML_OK ||
        !lml_migrated(root, LML_K_CONTROLS) || lml_migrated(root, LML_K_VTCONFIG))
        WHY("migration mark per kind");
    /* Nachtrag 1 (2/3): profile_md5 und Quelle "migrated" - Rundweg und Regeln */
    w894_entry(&e, LML_K_CONTROLS, 0);
    e.src = LML_SRC_MIGRATED;
    strcpy_s(e.profile_md5, sizeof e.profile_md5, "00112233445566778899aabbccddeeff");
    n = lml_entry_build(&e, buf, sizeof buf);
    if (n <= 0 || lml_entry_parse(buf, (size_t)n, &d) != LML_OK || d.src != LML_SRC_MIGRATED ||
        strcmp(d.profile_md5, e.profile_md5) || !strstr(buf, "\"migrated\""))
        WHY("round trip migrated + profile_md5");
    e.profile[0] = 0;
    if (lml_entry_build(&e, buf, sizeof buf) >= 0) WHY("migrated without profile built");
    w894_entry(&e, LML_K_CONTROLS, 1);
    strcpy_s(e.profile_md5, sizeof e.profile_md5, "0123456789ABCDEF0123456789ABCDEF");
    if (lml_entry_build(&e, buf, sizeof buf) >= 0) WHY("bad profile_md5 built");
    w894_entry(&e, LML_K_VTCONFIG, 0);
    e.src = LML_SRC_MIGRATED;
    if (lml_entry_build(&e, buf, sizeof buf) >= 0) WHY("migrated VT built");
    /* Nachtrag 1 (1): Anzeigename aus langen Dateinamen (250 Zeichen ASCII, 110 CJK-Zeichen = 330 Byte) */
    {
        char lp[1400];
        size_t o = (size_t)_snprintf_s(lp, sizeof lp, _TRUNCATE, "C:\\x\\");
        for (i = 0; i < 250; i++) lp[o++] = (char)('a' + i % 26);
        strcpy_s(lp + o, sizeof lp - o, ".SBCONTROLS");
        lml_file_title(lp, ".sbcontrols", c, sizeof c, 80);
        if (strlen(c) != 80 || strncmp(c, "abcdefghij", 10)) WHY("title ascii: %u", (unsigned)strlen(c));
        o = (size_t)_snprintf_s(lp, sizeof lp, _TRUNCATE, "C:/x/");
        for (i = 0; i < 110; i++, o += 3) memcpy(lp + o, "\xE6\xBC\xA2", 3);
        strcpy_s(lp + o, sizeof lp - o, ".sbloadout.json");
        lml_file_title(lp, ".sbloadout.json", c, sizeof c, 80);
        if (strlen(c) != 78 || !lwj_text_ok(c, 80)) WHY("title cjk: %u bytes", (unsigned)strlen(c)); /* 26 ganze Zeichen */
        lml_file_title(lp, "", c, 10, 160); /* Puffer kleiner als die Grenze */
        if (strlen(c) != 9 || !lwj_text_ok(c, 10)) WHY("title small buffer: %u", (unsigned)strlen(c));
    }
    /* Nachtrag 1 (9): zu langer Ablagepfad -> Abbruch ohne Ordner, nie ein abgeschnittener */
    {
        char lr[1100];
        size_t o = (size_t)_snprintf_s(lr, sizeof lr, _TRUNCATE, "%s/w894_core/", w892_t_root8());
        while (o < sizeof lr - 2) lr[o++] = 'r';
        lr[o] = 0;
        w894_entry(&e, LML_K_CONTROLS, 1);
        if (lml_add(lr, &e, NULL, id, sizeof id) == LML_OK) WHY("add with too long root accepted");
        lml_payload_path(lr, LML_K_CONTROLS, "gb9202-8202", p, sizeof p);
        if (p[0] || lml_scan(lr, LML_K_CONTROLS, it, 16, &bad) != 0 || lml_last_set(lr, "local-1") == LML_OK)
            WHY("too long root: payload path / scan / last applied");
    }
    /* Nachtrag 1 (7): Reparse Points (Junction) als mods/, Art-Ordner und Eintrag: nichts gelesen/geschrieben/geloescht */
    {
        int la_test_junction(const char *link_u8, const char *target_u8);
        char tgt[1300], jr[1300], jt[1300], kd[1300];
        _snprintf_s(tgt, sizeof tgt, _TRUNCATE, "%s\\w894_core\\target", w892_t_root8());
        lcfg_mkdir_p(tgt);
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\keep.txt", tgt);
        w894_put(p, "x");
        _snprintf_s(jr, sizeof jr, _TRUNCATE, "%s\\w894_core\\jmods", w892_t_root8());
        if (la_test_junction(jr, tgt)) {
            w894_entry(&e, LML_K_CONTROLS, 1);
            if (lml_add(jr, &e, NULL, id, sizeof id) == LML_OK || lml_scan(jr, LML_K_CONTROLS, it, 16, &bad) != 0 ||
                lml_migrated_mark(jr, LML_K_CONTROLS) == LML_OK || !lml_migrated(jr, LML_K_CONTROLS))
                WHY("junction mods/: used");
            /* Art-Ordner als Junction (in einer echten Ablage) */
            _snprintf_s(jt, sizeof jt, _TRUNCATE, "%s\\w894_core\\mods2", w892_t_root8());
            lcfg_mkdir_p(jt);
            _snprintf_s(kd, sizeof kd, _TRUNCATE, "%s\\controls", jt);
            if (la_test_junction(kd, tgt)) {
                if (lml_add(jt, &e, NULL, id, sizeof id) == LML_OK || lml_scan(jt, LML_K_CONTROLS, it, 16, &bad) != 0 ||
                    lml_remove(jt, LML_K_CONTROLS, "gb9202-8202") == LML_OK)
                    WHY("junction kind dir: used");
            } else {
                WHY("junction kind dir: not created");
            }
            /* Eintrag als Junction auf einen gueltigen Eintrag: uebersprungen, Remove loescht nichts */
            _snprintf_s(jt, sizeof jt, _TRUNCATE, "%s\\w894_core\\mods3", w892_t_root8());
            lcfg_mkdir_p(jt);
            if (lml_add(jt, &e, NULL, id, sizeof id) != LML_OK) WHY("junction entry: setup");
            _snprintf_s(kd, sizeof kd, _TRUNCATE, "%s\\controls\\gb9202-8202", jt);
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\controls\\gb9202-8203", jt);
            if (la_test_junction(p, kd)) {
                if (lml_scan(jt, LML_K_CONTROLS, it, 16, &bad) != 1 || bad != 1 ||
                    lml_remove(jt, LML_K_CONTROLS, "gb9202-8203") == LML_OK)
                    WHY("junction entry: %d bad, removed", bad);
                _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\entry.json", kd);
                if (!w894_exists(p)) WHY("junction entry: target deleted");
            } else {
                WHY("junction entry: not created");
            }
            _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\keep.txt", tgt);
            if (!w894_exists(p)) WHY("junction target touched");
        } else {
            printf("    (74ad W894 junction part skipped: no junction in this build)\n");
        }
    }
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/w894_core", w892_t_root8());
    w894_rm(p);
    if (!why[0]) {
        GT_OK("74ad W894 core: entry.json round trip (GameBanana + local), 18 broken/forbidden variants refused with "
              "nothing left (format/version, kind/game, bidi/control/lone surrogate, profile not user_*, md5, ids, "
              "duplicate key, NaN), unknown keys counted, too big/truncated/array refused; folder names only from "
              "patterns; store add/replace/scan/remove, broken and foreign folders skipped, last applied cleared on "
              "remove, migration mark");
    } else {
        GT_FAIL("74ad W894 core", "%s", why);
    }
}

/* ------------------------------------------------------------------ b Aufbau, Spruenge */
static int w894_vis(int id)
{
    return ui_visible_on(ui_find(id), g_page);
}

static int w894_nav_pos(int p)
{
    int i;
    for (i = 0; i < nav_order_n(); i++)
        if (nav_order()[i] == p) return i;
    return -1;
}

static void w894_nav(int *pass, int *fail, const char *packs)
{
    char why[400] = "";
    int g, nocat, gid, kind;
    LONG r0;
    for (g = 0; g < 2; g++) {
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        if (w894_nav_pos(P_MODS) != w894_nav_pos(P_PACKS) + 1 || nav_order_n() != (g ? 13 : 12)) /* W929: + Photos */
            WHY("%s: Mods at %d (Packs %d), %d items", g ? "LoC" : "SB", w894_nav_pos(P_MODS), w894_nav_pos(P_PACKS),
                nav_order_n());
        show_page(P_PACKS);
        {
            const uictl_t *u = ui_find(ID_PK_MODMGR);
            if (w894_vis(ID_NAVSUB_MOD0) || !w894_vis(ID_PK_MODMGR) || w894_vis(ID_GB_LIST) || w894_vis(ID_ML_LIST) ||
                !u || u->x < CX0 || u->x + u->w > CX0 + CW || u->y + u->h_ > WIN_H - BOT_H - 8)
                WHY("%s Packs: subitems %d, Mod manager %d", g ? "LoC" : "SB", w894_vis(ID_NAVSUB_MOD0), w894_vis(ID_PK_MODMGR));
        }
        r0 = g_lgb_requests;
        mod_tab_open(1);
        if (g_page != P_MODS || g_mod_tab != 1 || (!w894_vis(ID_ML_LIST) && !mlib_msg_state()) || !w894_vis(ID_ML_SEG0) ||
            !w894_vis(ID_ML_UPDCHK) || w894_vis(ID_GB_LIST) || !w894_vis(ID_NAVSUB_MOD0) || !w894_vis(ID_NAVSUB_MOD0 + 1))
            WHY("%s Library: page %d tab %d", g ? "LoC" : "SB", g_page, g_mod_tab);
        if (g_lgb_requests != r0) WHY("Library asked the network (%ld)", (long)(g_lgb_requests - r0));
        if (mlib_test_filter_n() != (g ? 6 : 3)) WHY("%s: filter has %d kinds", g ? "LoC" : "SB", mlib_test_filter_n()); /* W897 2c: + Color patterns; W928: + Insignia */
        { /* Library-Elemente in ihren Karten */
            const int ids[] = { ID_ML_SORT, ID_ML_LIST, ID_ML_UPDCHK, ID_ML_USE, ID_ML_UPDATE, ID_ML_VIEW, ID_ML_REMOVE };
            int k;
            for (k = 0; k < 7; k++) {
                const uictl_t *u = ui_find(ids[k]);
                const int left = k < 3;
                if (!u || u->x < (left ? CX0 : PKR_X) || u->x + u->w > (left ? CX0 + PKL_W : PKR_X + PKR_W) ||
                    u->y < CY0 + PK_BAND_S || u->y + u->h_ > CY0 + PK_BAND_S + GB_CARD_H)
                    WHY("library element %d outside its card", k);
            }
        }
        w894_nav_pos(0);
        on_command(ID_NAV0 + P_MODS, BN_CLICKED); /* Elternpunkt = erster Unterpunkt (Browse) */
        if (g_page != P_MODS || g_mod_tab != 0) WHY("parent click: tab %d", g_mod_tab);
        if (w894_vis(ID_GB_SEG4) != g) WHY("%s: Browse kind Color patterns %d", g ? "LoC" : "SB", w894_vis(ID_GB_SEG4)); /* W897 2c */
        if (w894_vis(ID_GB_SEG0 + 3) != g || !w894_vis(ID_GB_SEG0 + 2)) WHY("%s: Browse kinds (VT segment %d)",
                                                                           g ? "LoC" : "SB", w894_vis(ID_GB_SEG0 + 3));
        /* Spruenge "Mod manager..." */
        show_page(P_PACKS);
        on_command(ID_PK_MODMGR, BN_CLICKED);
        kind = gbc_test_kind(&nocat, &gid);
        if (g_page != P_MODS || g_mod_tab != 0 || kind != LGB_KIND_PACK) WHY("Packs > Mod manager: page %d kind %d", g_page, kind);
        ctl_tab_open(0);
        on_command(ID_CTRL_COMM, BN_CLICKED);
        kind = gbc_test_kind(&nocat, &gid);
        if (g_page != P_MODS || g_mod_tab != 0 || kind != LGB_KIND_CONTROLS) WHY("Controls > Mod manager: kind %d", kind);
        if (g) {
            show_page(P_TOOLS);
            on_command(ID_LOC_WPCOMM, BN_CLICKED);
            kind = gbc_test_kind(&nocat, &gid);
            if (g_page != P_MODS || kind != LGB_KIND_LOADOUT) WHY("VT > Mod manager: kind %d", kind);
            /* All: jede Art der Seite 26692 (Attrappe: VT-Konfiguration, Steuerung, Texturpaket) */
            on_command(ID_GB_SEG0, BN_CLICKED); /* N2: Segment "All" */
            {
                int gs, nl, sel, nf, inst;
                gbc_test_state(&gs, &nl, &sel, &nf, &inst);
                kind = gbc_test_kind(&nocat, &gid);
                if (kind != LGB_KIND_ALL || nl != 3 || nocat) WHY("Browse All: kind %d, %d entries", kind, nl);
            }
        }
    }
    (void)packs;
    if (!why[0]) {
        GT_OK("74ad W894 layout: main item Mods right after Packs (SB 11 / LoC 12 items), Browse/Library sub-items only "
              "on Mods, Packs without sub-items but with Mod manager..., Library without network, library elements "
              "inside their cards, parent click = Browse, kinds All + Texture packs + Controls (+ VT configurations "
              "in LoC), Mod manager... from Packs/Controls/VT configuration opens Browse with its kind, All lists every "
              "kind (mock)");
    } else {
        GT_FAIL("74ad W894 layout", "%s", why);
    }
}

/* ------------------------------------------------------------------ c Library */
static struct {
    int upd;              /* 1 = DownloadPage von 9202 hat eine neuere Datei 8299 */
    int dl8299;
    char last_index[900]; /* N2: letzte Katalogabfrage (Sortierung, Suche) */
    int index_empty;      /* N2: Katalog ohne Eintraege */
    int index_fail;       /* N2: Katalogabfrage scheitert (Liste: Fehlerzeile) */
} T;

static int w894_send(lgb_sink_fn sink, void *sctx, const char *body)
{
    return sink(sctx, body, strlen(body)) ? LGB_OK : LGB_E_IO;
}

static int w894_tr(void *tctx, const char *url, int head, lgb_resp_t *r, lgb_sink_fn sink, void *sctx, volatile LONG *cancel)
{
    static char j[2000], buf[200000];
    char zp[1200], md5[33];
    long long sz;
    if (!head && sink && strstr(url, "/Mod/Index?")) { /* N2 */
        strcpy_s(T.last_index, sizeof T.last_index, url);
        if (T.index_fail) return LGB_E_NET;
        if (T.index_empty) {
            r->status = 200;
            return w894_send(sink, sctx, "{\"_aMetadata\":{\"_nRecordCount\":0,\"_bIsComplete\":true,\"_nPerpage\":50},"
                                         "\"_aRecords\":[]}");
        }
    }
    if (!head && sink && strstr(url, "/Mod/9202/DownloadPage")) {
        w892_t_cx(zp, sizeof zp, md5, &sz);
        r->status = 200;
        _snprintf_s(j, sizeof j, _TRUNCATE,
                    "{\"_aFiles\":[{\"_idRow\":8202,\"_sFile\":\"Steelbound_Controls_Swapped_Mouse_Buttons_1.0.zip\","
                    "\"_nFilesize\":%lld,\"_tsDateAdded\":1765700000,\"_sMd5Checksum\":\"%s\",\"_sAnalysisState\":\"done\","
                    "\"_sAnalysisResult\":\"ok\",\"_sAvState\":\"done\",\"_sAvResult\":\"clean\"}%s]}",
                    sz, md5, T.upd ? "" : "");
        if (T.upd) {
            size_t o = strlen(j) - 2;
            _snprintf_s(j + o, sizeof j - o, _TRUNCATE,
                        ",{\"_idRow\":8299,\"_sFile\":\"Steelbound_Controls_Swapped_Mouse_Buttons_1.1.zip\","
                        "\"_nFilesize\":%lld,\"_tsDateAdded\":1765800000,\"_sMd5Checksum\":\"%s\",\"_sAnalysisState\":"
                        "\"done\",\"_sAnalysisResult\":\"ok\",\"_sAvState\":\"done\",\"_sAvResult\":\"clean\"}]}",
                        sz, md5);
        }
        return w894_send(sink, sctx, j);
    }
    if (!head && sink && strstr(url, "/Mod/9203/DownloadPage")) { /* Texturpaket der Bilder: aktuell (kein Update) */
        r->status = 200;
        return w894_send(sink, sctx,
                         "{\"_aFiles\":[{\"_idRow\":8203,\"_sFile\":\"loc_high_resolution_pilots_100.zip\",\"_nFilesize\":"
                         "4096,\"_tsDateAdded\":1765700000,\"_sMd5Checksum\":\"00112233445566778899aabbccddeeff\","
                         "\"_sAnalysisState\":\"done\",\"_sAnalysisResult\":\"ok\",\"_sAvState\":\"done\",\"_sAvResult\":"
                         "\"clean\"}]}");
    }
    if (!head && sink && strstr(url, "/Mod/9201/DownloadPage")) { /* VT-Paket: dieselben Dateien wie die Profilseite */
        return w892_t_tr(tctx, "https://gamebanana.com/apiv11/Mod/9201/ProfilePage", head, r, sink, sctx, cancel);
    }
    if (!head && sink && strcmp(url, "https://gamebanana.com/dl/8299") == 0) {
        FILE *f = NULL;
        size_t n;
        w892_t_cx(zp, sizeof zp, md5, &sz);
        T.dl8299++;
        r->status = 200;
        if (u8_fopen_s(&f, zp, "rb") != 0 || !f) return LGB_E_NET;
        n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        return sink(sctx, buf, n) ? LGB_OK : LGB_E_IO;
    }
    return w892_t_tr(tctx, url, head, r, sink, sctx, cancel);
}

static int w894_row(int kind, const char *id, int *src, int *in_use, int *update) /* Index oder -1 */
{
    int i = mlib_test_find(kind, id), k;
    if (i >= 0) mlib_test_row(i, &k, src, in_use, update, NULL, 0, NULL, 0);
    return i;
}

static void w894_library(int *pass, int *fail, const char *packs)
{
    static launcher_settings_t keep;
    static uint8_t p0[LWPF_SIZE], cur[LWPF_SIZE];
    char why[500] = "", root[1100], cdir[1200], pp[1300], keepdir[1024], cur8[64], id[40], dir[1300], zp[1300];
    int src, use, upd, i, n0;
    wchar_t act[1300];
    FILE *f = NULL;
    lwj_doc_t *d = (lwj_doc_t *)calloc(1, sizeof *d);
    if (!d) {
        GT_FAIL("74ad W894 library", "%s", "oom");
        return;
    }
    keep = g_s;
    strcpy_s(keepdir, sizeof keepdir, g_client_dir);
    _snprintf_s(cdir, sizeof cdir, _TRUNCATE, "%s\\client894", w892_t_root8());
    _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles", cdir);
    lcfg_mkdir_p(pp);
    strcpy_s(g_client_dir, sizeof g_client_dir, cdir);
    /* vorhandene Daten (vor dem Update): eigenes Profil, mitgeliefertes Profil, eigene aktive VT-Konfiguration */
    _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles\\user_mine.ini", cdir);
    w894_put(pp, "# W894 test layout\n[keyboard]\n");
    _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles\\default_full.ini", cdir);
    w894_put(pp, "# shipped\n");
    refresh_ctrl_profiles(LCFG_PROFILE_DEFAULT);
    loctab_set_game(LGAME_LOC);
    {
        char msg[1500];
        if (lwj_read_file(w892_t_path(3), d) != LWJ_OK || wpx_apply_doc(d, 1, msg, sizeof msg) != 0) WHY("own active: %s", msg);
    }
    w892_t_mock(1, packs);
    gbc_test_transport(w894_tr, NULL);
    mlib_root(root, sizeof root);
    /* Uebernahme beim ersten Oeffnen: user_mine (nicht default_full), aktive VT-Konfiguration (in use) */
    mod_tab_open(1);
    {
        int n = mlib_test_rows(), k, nc = 0, nv = 0, vin = 0;
        for (i = 0; i < n; i++) {
            char pr[64];
            mlib_test_row(i, &k, &src, &use, &upd, id, sizeof id, pr, sizeof pr);
            if (k == LGB_KIND_CONTROLS) nc += !strcmp(pr, "user_mine") ? 1 : 100;
            if (k == LGB_KIND_LOADOUT) nv++, vin += use;
        }
        if (nc != 1 || nv != 1 || vin != 1 || !lml_migrated(root, LML_K_CONTROLS) || !lml_migrated(root, LML_K_VTCONFIG))
            WHY("migration: controls %d, vt %d (in use %d)", nc, nv, vin);
        mlib_refresh();
        if (mlib_test_rows() != n) WHY("migration ran twice (%d -> %d)", n, mlib_test_rows());
    }
    on_command(ID_LOC_WPDEFAULT, BN_CLICKED); /* Community-Standard: kein Library-Paket mehr in use */
    /* Texturpaket in Packs (LoC): Library bildet es ab, in use = an */
    if (!why[0]) {
        char ldir[1300];
        _snprintf_s(ldir, sizeof ldir, _TRUNCATE, "%s\\src894", w892_t_root8());
        lcfg_mkdir_p(ldir);
        if (!lgb_t_mk_pack(ldir, "pilots", "test.pilots", "1.0.0", "{ \"family\": \"line-of-contact\" }", dir, sizeof dir))
            WHY("pack fixture");
        packs_dir_u8(zp, sizeof zp);
        lcfg_mkdir_p(zp);
        strcat_s(zp, sizeof zp, "/test_pilots.sbpack");
        packs_fixture_zip(dir, zp);
        packs_put_file("test_pilots.sbpack", -1);
        mlib_refresh();
        if (w894_row(LGB_KIND_PACK, "test_pilots.sbpack", &src, &use, &upd) < 0 || src != 0 || !use)
            WHY("pack row: src %d in use %d", src, use);
        g_pk_ord[g_pk_n - 1].enabled = 0;
        packs_save();
        packs_refresh(1);
        mlib_refresh();
        w894_row(LGB_KIND_PACK, "test_pilots.sbpack", &src, &use, &upd);
        if (use) WHY("pack off still in use");
        mlib_test_select(mlib_test_find(LGB_KIND_PACK, "test_pilots.sbpack"));
        on_command(ID_ML_USE, BN_CLICKED);
        if (g_page != P_PACKS || g_pk_sel != g_pk_n - 1) WHY("Use pack: page %d sel %d", g_page, g_pk_sel);
    }
    /* Download Steuerung (Browse, Attrappe): Profil angelegt, NICHT gewaehlt, Eintrag gb9202-8202 */
    if (!why[0]) {
        g_confirm_auto = 0;
        gbc_open_kind(LGB_KIND_CONTROLS);
        gbc_test_select(0);
        on_command(ID_GB_INSTALL, BN_CLICKED);
        _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles\\user_swapped_mouse.ini", cdir);
        ctrl_profile_from_ui(cur8, sizeof cur8);
        if (!w894_exists(pp) || !strcmp(cur8, "user_swapped_mouse")) WHY("controls download: profile %d, selected %s", w894_exists(pp), cur8);
        mod_tab_open(1);
        if (w894_row(LGB_KIND_CONTROLS, "gb9202-8202", &src, &use, &upd) < 0 || src != 1 || use)
            WHY("controls row: src %d in use %d (%s)", src, use, g_status);
        /* gleiche Datei noch einmal: kein zweites Profil */
        gbc_open_kind(LGB_KIND_CONTROLS);
        gbc_test_select(0);
        on_command(ID_GB_INSTALL, BN_CLICKED);
        _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles\\user_swapped_mouse-2.ini", cdir);
        if (w894_exists(pp)) WHY("download again created a second layout");
        /* Use... -> Controls, Profil gewaehlt, in use */
        mod_tab_open(1);
        mlib_test_select(mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8202"));
        on_command(ID_ML_USE, BN_CLICKED);
        ctrl_profile_from_ui(cur8, sizeof cur8);
        if (g_page != P_CTRL || strcmp(cur8, "user_swapped_mouse")) WHY("Use controls: page %d profile %s", g_page, cur8);
        mod_tab_open(1);
        w894_row(LGB_KIND_CONTROLS, "gb9202-8202", &src, &use, &upd);
        if (!use) WHY("controls not in use after Use...");
    }
    /* Download VT-Konfiguration: Eintrag, Pilot und aktive Konfiguration unveraendert; Use... wendet an (in use) */
    if (!why[0]) {
        w892_t_fresh_pilot(11); /* Pilot ohne die Community-Saetze (die die Attrappe auch liefert) */
        {
            FILE *pf = NULL;
            char p8[1300];
            w_to_u8(w892_t_path(1), p8, (int)sizeof p8);
            if (u8_fopen_s(&pf, p8, "rb") == 0 && pf) {
                fread(p0, 1, LWPF_SIZE, pf);
                fclose(pf);
            }
        }
        gbc_open_kind(LGB_KIND_LOADOUT);
        gbc_test_select(0);
        on_command(ID_GB_INSTALL, BN_CLICKED);
        mod_tab_open(1);
        if (w894_row(LGB_KIND_LOADOUT, "gb9201-8201", &src, &use, &upd) < 0 || src != 1 || use || wpx_table_path(act, 1300))
            WHY("vt download: row %d use %d applied %d", w894_row(LGB_KIND_LOADOUT, "gb9201-8201", &src, &use, &upd), use,
                wpx_table_path(act, 1300));
        g_wpl_confirm_auto = 1;
        mlib_test_select(mlib_test_find(LGB_KIND_LOADOUT, "gb9201-8201"));
        on_command(ID_ML_USE, BN_CLICKED); /* W897 2c: "Use in Hangar..." -> Hangar > Collection mit dem Eintrag, nichts angewendet */
        if (!hangar_is_open() || *(int *)hangar_test_state(12) != 1 || strcmp((const char *)hangar_test_state(14), "ws:gb9201-8201"))
            WHY("Use in Hangar: open %d", hangar_is_open());
        hangar_close();
        {
            FILE *pf = NULL;
            char p8[1300];
            w_to_u8(w892_t_path(1), p8, (int)sizeof p8);
            if (u8_fopen_s(&pf, p8, "rb") == 0 && pf) {
                fread(cur, 1, LWPF_SIZE, pf);
                fclose(pf);
            }
            if (memcmp(cur, p0, LWPF_SIZE) != 0) WHY("Use in Hangar changed the pilot");
        }
        mlib_test_vt_apply("gb9201-8201"); /* Anwenden ueber den bisherigen Weg (Karte, Auswahl-Dialog) */
        {
            FILE *pf = NULL;
            char p8[1300];
            w_to_u8(w892_t_path(1), p8, (int)sizeof p8);
            if (u8_fopen_s(&pf, p8, "rb") == 0 && pf) {
                fread(cur, 1, LWPF_SIZE, pf);
                fclose(pf);
            }
        }
        if (g_page != P_TOOLS || !wpx_table_path(act, 1300) || memcmp(cur, p0, LWPF_SIZE) == 0)
            WHY("Use vt: page %d, active %d, pilot changed %d (%s)", g_page, wpx_table_path(act, 1300),
                memcmp(cur, p0, LWPF_SIZE) != 0, g_status);
        mod_tab_open(1);
        w894_row(LGB_KIND_LOADOUT, "gb9201-8201", &src, &use, &upd);
        if (!use) WHY("vt not in use after Use...");
        on_command(ID_LOC_WPUNDO, BN_CLICKED);
    }
    /* Lokale Importe erscheinen in der Library: VT (zweimal dieselbe Datei = ein Eintrag), Steuerung (neues Profil) */
    if (!why[0]) {
        int nv0, nv1, k;
        mlib_test_filter(LGB_KIND_LOADOUT);
        nv0 = mlib_test_rows();
        wcscpy_s(g_wpx_test_open, 600, w892_t_path(2));
        on_command(ID_LOC_WPIMPORT, BN_CLICKED);
        on_command(ID_LOC_WPIMPORT, BN_CLICKED);
        g_wpx_test_open[0] = 0;
        mlib_test_filter(LGB_KIND_LOADOUT);
        nv1 = mlib_test_rows();
        for (i = 0, use = 0; i < nv1; i++) {
            int u2;
            mlib_test_row(i, &k, &src, &u2, &upd, id, sizeof id, NULL, 0);
            if (src == 0 && u2) use++;
        }
        if (nv1 != nv0 + 1 || use != 1) WHY("local vt import: %d -> %d rows, %d local in use", nv0, nv1, use);
        on_command(ID_LOC_WPUNDO, BN_CLICKED);
        on_command(ID_LOC_WPUNDO, BN_CLICKED);
        mlib_test_filter(LGB_KIND_CONTROLS);
        n0 = mlib_test_rows();
        g_cx_confirm_auto = 1;
        {
            char f8[1300];
            w_to_u8(w892_t_path(4), f8, (int)sizeof f8);
            ctrl_import_path(f8);
        }
        mlib_test_filter(LGB_KIND_CONTROLS);
        if (mlib_test_rows() != n0 + 1) WHY("local controls import: %d -> %d rows", n0, mlib_test_rows());
        for (i = 0, k = 0; i < mlib_test_rows(); i++) {
            int kk, s2, u2, d2;
            char pr[64];
            mlib_test_row(i, &kk, &s2, &u2, &d2, id, sizeof id, pr, sizeof pr);
            if (s2 == 0 && !strcmp(pr, "user_swapped_mouse-2")) k = 1;
        }
        if (!k) WHY("local controls import: no entry for user_swapped_mouse-2");
        /* Filter: nur die Art */
        for (i = 0; i < mlib_test_rows(); i++) {
            int kk, s2, u2, d2;
            mlib_test_row(i, &kk, &s2, &u2, &d2, NULL, 0, NULL, 0);
            if (kk != LGB_KIND_CONTROLS) WHY("filter controls shows kind %d", kk);
        }
        mlib_test_filter(ML_KIND_ALL);
        refresh_ctrl_profiles("user_swapped_mouse");
    }
    /* Update-Pruefung (Knopf, alle Arten mit GameBanana-Quelle) -> "Update available" -> Download update = neuer Eintrag */
    if (!why[0]) {
        T.upd = 1;
        mod_tab_open(1);
        on_command(ID_ML_UPDCHK, BN_CLICKED);
        i = w894_row(LGB_KIND_CONTROLS, "gb9202-8202", &src, &use, &upd);
        if (i < 0 || !upd) WHY("update not shown (%d, %s)", upd, g_status);
        mlib_test_select(i);
        if (!w894_vis(ID_ML_UPDATE) || !w894_vis(ID_ML_VIEW)) WHY("update/view buttons hidden");
        on_command(ID_ML_UPDATE, BN_CLICKED);
        if (T.dl8299 != 1 || w894_row(LGB_KIND_CONTROLS, "gb9202-8299", &src, &use, &upd) < 0)
            WHY("download update: %d downloads (%s)", T.dl8299, g_status);
        w894_row(LGB_KIND_CONTROLS, "gb9202-8202", &src, &use, &upd);
        if (upd) WHY("older entry still shows the update");
        T.upd = 0;
    }
    /* Remove Steuerung: Abbrechen -> nichts; nur Library -> Profil bleibt; auch Profil (in Verwendung) -> Standard */
    if (!why[0]) {
        char p2[1300];
        mod_tab_open(1);
        i = mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8299");
        mlib_test_select(i);
        g_mlib_test_choice = 0;
        on_command(ID_ML_REMOVE, BN_CLICKED);
        if (mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8299") < 0) WHY("remove cancel removed the entry");
        mlib_test_select(mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8299"));
        g_mlib_test_choice = 1;
        _snprintf_s(p2, sizeof p2, _TRUNCATE, "%s\\profiles\\user_swapped_mouse-3.ini", cdir);
        on_command(ID_ML_REMOVE, BN_CLICKED);
        if (mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8299") >= 0 || !w894_exists(p2))
            WHY("remove keep layout: entry %d, profile %d", mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8299"), w894_exists(p2));
        ctrl_profile_from_ui(cur8, sizeof cur8);
        if (strcmp(cur8, "user_swapped_mouse")) WHY("precondition: in use %s", cur8);
        mlib_test_select(mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8202"));
        {
            char q[1600];
            if (mlib_rm_text(q, sizeof q) || !strstr(q, LT("gui.ml_rm_ctrl_inuse") + 4)) WHY("in-use question: %.80s", q);
        }
        g_mlib_test_choice = 2;
        on_command(ID_ML_REMOVE, BN_CLICKED);
        _snprintf_s(p2, sizeof p2, _TRUNCATE, "%s\\profiles\\user_swapped_mouse.ini", cdir);
        ctrl_profile_from_ui(cur8, sizeof cur8);
        if (mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8202") >= 0 || w894_exists(p2) || strcmp(cur8, LCFG_PROFILE_DEFAULT))
            WHY("remove delete layout: profile %d, selected %s", w894_exists(p2), cur8);
        g_mlib_test_choice = -1;
    }
    /* Remove VT: nur die Datei, Pilot bleibt, Undo bleibt frei */
    if (!why[0]) {
        wchar_t bk[MAX_PATH + 100];
        char p8[1300];
        FILE *pf = NULL;
        mlib_test_filter(ML_KIND_ALL);
        mlib_test_select(mlib_test_find(LGB_KIND_LOADOUT, "gb9201-8201"));
        mlib_test_vt_apply("gb9201-8201"); /* angewendet, in use (W897 2c: Use in Hangar wendet nicht mehr direkt an) */
        w_to_u8(w892_t_path(1), p8, (int)sizeof p8);
        if (u8_fopen_s(&pf, p8, "rb") == 0 && pf) {
            fread(p0, 1, LWPF_SIZE, pf);
            fclose(pf);
        }
        mod_tab_open(1);
        mlib_test_select(mlib_test_find(LGB_KIND_LOADOUT, "gb9201-8201"));
        g_mlib_test_choice = 1;
        on_command(ID_ML_REMOVE, BN_CLICKED);
        g_mlib_test_choice = -1;
        pf = NULL;
        if (u8_fopen_s(&pf, p8, "rb") == 0 && pf) {
            fread(cur, 1, LWPF_SIZE, pf);
            fclose(pf);
        }
        if (mlib_test_find(LGB_KIND_LOADOUT, "gb9201-8201") >= 0 || memcmp(cur, p0, LWPF_SIZE) != 0 ||
            !lwpl_undo_find(w892_t_path(5), bk, MAX_PATH + 100) || !wpx_table_path(act, 1300))
            WHY("remove vt: entry left / pilot changed / undo gone / active gone");
        on_command(ID_LOC_WPUNDO, BN_CLICKED);
    }
    /* Remove Texturpaket: wie Packs > Remove (Rueckfrage, Datei weg) */
    if (!why[0]) {
        mod_tab_open(1);
        mlib_test_select(mlib_test_find(LGB_KIND_PACK, "test_pilots.sbpack"));
        g_confirm_auto = 1;
        on_command(ID_ML_REMOVE, BN_CLICKED);
        if (mlib_test_find(LGB_KIND_PACK, "test_pilots.sbpack") >= 0 || w894_exists(zp)) WHY("remove pack");
    }
    /* Apply from library ohne VT-Pakete: Hinweis, nichts geaendert */
    if (!why[0]) {
        int k, rows = 0;
        mlib_test_filter(LGB_KIND_LOADOUT);
        for (i = mlib_test_rows() - 1; i >= 0; i--) { /* alle VT-Eintraege entfernen */
            mlib_test_row(i, &k, &src, &use, &upd, id, sizeof id, NULL, 0);
            lml_remove(root, LML_K_VTCONFIG, id);
            rows++;
        }
        mlib_test_filter(ML_KIND_ALL);
        g_mlib_test_pick = 0;
        on_command(ID_LOC_WPLIB, BN_CLICKED);
        g_mlib_test_pick = -1;
        if (!strstr(g_status, LT("gui.ml_vt_none")) || wpx_table_path(act, 1300)) WHY("empty library: %s", g_status);
        (void)rows;
    }
    gbc_test_transport(w894_tr, NULL);
    w892_t_mock(0, packs);
    strcpy_s(g_client_dir, sizeof g_client_dir, keepdir);
    g_s = keep;
    ui_from_settings(&g_s);
    refresh_ctrl_profiles(NULL);
    g_cx_confirm_auto = -1;
    (void)f;
    free(d);
    if (!why[0]) {
        GT_OK("74ad W894 library: one-time migration (own layout user_*, not shipped ones; own active VT configuration "
              "in use; not twice), texture pack mapped (in use = on, Use... -> Packs row), controls download -> new "
              "layout not selected + entry, same file again -> no second layout, Use... -> Controls with the layout "
              "(in use), VT download -> entry only, Use... -> selection/apply (in use), local imports listed (same VT "
              "file once, controls as new layout), filter by kind, Check for updates -> Update available on the newest "
              "entry -> Download update = new entry, Remove controls cancel/keep layout/delete layout in use -> default, "
              "Remove VT keeps pilots + Undo, Remove pack, Apply from library with empty library -> hint");
    } else {
        GT_FAIL("74ad W894 library", "%s", why);
    }
}

/* ------------------------------------------------------------------ Nachtrag 1 */
int gbc_test_busy(void);
int ui_test_cloak_on(void);
void ui_test_cloak_off(void);

static void w894_wait_gb(void) /* Hintergrund-Auftraege von Browse fertig (hoechstens ~6 s), Nachrichten verarbeitet */
{
    int t;
    for (t = 0; t < 600 && gbc_test_busy(); t++) {
        pump();
        Sleep(10);
    }
    pump();
}

/* Browse oeffnen (Liste laedt im Hintergrund wie im Betrieb) und sofort zur Library - auch fuer das Bild */
static void w894_browse_then_lib(void)
{
    const int keep = g_gbc_sync;
    g_gbc_sync = 0;
    gbc_test_transport(w894_tr, NULL); /* Attrappe inkl. Update-Pruefung beim ersten Oeffnen von Browse */
    gbc_test_reset();
    gbc_open_kind(LGB_KIND_ALL);
    mod_tab_open(1);
    w894_wait_gb();
    g_gbc_sync = keep;
}

/* Zeile 0 der Liste id ist so zu sehen, wie sie gezeichnet wird: kein Element einer anderen Unterseite sichtbar,
 * kein anderes Kindfenster ueber der Zeile, gezeigtes Bild (GDI aus der Fensterflaeche, ohne Neuzeichnen) gleich dem Bild
 * derselben Zeichenfunktion. Ohne nachgezeichnete Zeilen (shot_paste_child entfiel mit Nachtrag 1). */
static void w894_row_check(int id, char *why, size_t cap, const char *tag)
{
    HWND lb = ctl(id), hit;
    RECT ir;
    canvas_t a, b;
    DRAWITEMSTRUCT d;
    HDC dc;
    int w, h, k, n, diff = 0, lit = 0, i;
    if (why[0]) return;
    for (k = 0; k < 5; k++) {
        pump();
        Sleep(10);
    }
    if (!lb || !IsWindowVisible(lb) || SendMessageW(lb, LB_GETCOUNT, 0, 0) < 1 ||
        SendMessageW(lb, LB_GETITEMRECT, 0, (LPARAM)&ir) == LB_ERR) {
        _snprintf_s(why, cap, _TRUNCATE, "%s: list hidden or empty", tag);
        return;
    }
    for (i = 0; i < g_ui_n; i++) {
        const uictl_t *u = &g_ui[i];
        if (u->h && u->parent == g_hwnd && (GetWindowLongW(u->h, GWL_STYLE) & WS_VISIBLE) && !ui_visible_on(u, g_page)) {
            _snprintf_s(why, cap, _TRUNCATE, "%s: element %d visible but not on this page", tag, u->id);
            return;
        }
    }
    { /* kein anderes sichtbares Kindfenster ueber der Zeile (ohne WS_CLIPSIBLINGS malte es sie ueber) - alle
       * Geschwister in Z-Reihenfolge, auch solche ausserhalb von g_ui */
        RECT rs = ir, x;
        MapWindowPoints(lb, NULL, (POINT *)&rs, 2);
        for (hit = GetWindow(g_hwnd, GW_CHILD); hit; hit = GetWindow(hit, GW_HWNDNEXT)) {
            RECT hr;
            if (hit == lb || !IsWindowVisible(hit)) continue;
            GetWindowRect(hit, &hr);
            if (IntersectRect(&x, &hr, &rs)) {
                const uictl_t *u = ui_by_hwnd(hit);
                wchar_t cls[64] = L"";
                char c8[64];
                GetClassNameW(hit, cls, 64);
                w_to_u8(cls, c8, (int)sizeof c8);
                _snprintf_s(why, cap, _TRUNCATE, "%s: row 0 overlapped by element %d (%s)", tag, u ? u->id : -1, c8);
                return;
            }
        }
    }
    w = ir.right - ir.left;
    h = ir.bottom - ir.top;
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    if (w <= 0 || h <= 0 || !cv_make(&a, w, h) || !cv_make(&b, w, h)) {
        cv_free(&a);
        _snprintf_s(why, cap, _TRUNCATE, "%s: canvas", tag);
        return;
    }
    GdiFlush();
    dc = GetDC(lb);
    if (dc) {
        BitBlt(a.dc, 0, 0, w, h, dc, ir.left, ir.top, SRCCOPY);
        ReleaseDC(lb, dc);
    }
    memset(&d, 0, sizeof d);
    d.CtlType = ODT_LISTBOX;
    d.CtlID = (UINT)id;
    d.itemID = 0;
    d.itemAction = ODA_DRAWENTIRE;
    d.itemState = (int)SendMessageW(lb, LB_GETCURSEL, 0, 0) == 0 ? ODS_SELECTED : 0;
    d.hwndItem = lb;
    d.hDC = b.dc;
    SetRect(&d.rcItem, 0, 0, w, h);
    draw_item(&d);
    GdiFlush();
    n = w * h;
    for (k = 0; k < n; k++) {
        if ((a.px[k] & 0xFFFFFFu) != (b.px[k] & 0xFFFFFFu)) diff++;
        if ((b.px[k] & 0xC0C0C0u) != 0) lit++;
    }
    if (lit < n / 100) _snprintf_s(why, cap, _TRUNCATE, "%s: expected row image empty", tag);
    else if (diff > n / 200)
        _snprintf_s(why, cap, _TRUNCATE, "%s: row 0 on screen differs from its drawing (%d of %d px)", tag, diff, n);
    cv_free(&a);
    cv_free(&b);
}

/* (5) Library direkt nach Browse (Liste laedt noch) und andersherum: echtes Zeichnen, mehrfach */
static void w894_draw(int *pass, int *fail, const char *packs)
{
    char why[400] = "", root[1100];
    HWND fg = GetForegroundWindow();
    int k;
    lml_entry_t e;
    loctab_set_game(LGAME_LOC);
    w892_t_mock(1, packs);
    if (mlib_root(root, sizeof root) == 0) { /* eine Zeile in der Library */
        w894_entry(&e, LML_K_CONTROLS, 0);
        e.profile[0] = 0;
        lml_add(root, &e, NULL, NULL, 0);
    }
    for (k = 0; k < 3 && !ui_test_cloak_on(); k++) { /* kurz kein sichtbarer Bereich (z. B. Bildschirmwechsel): erneut */
        RECT wr, cb;
        POINT pc;
        HWND hp;
        HDC dc = GetDC(g_hwnd);
        int clip = dc ? GetClipBox(dc, &cb) : -1;
        wchar_t cls[64] = L"";
        char c8[64];
        if (dc) ReleaseDC(g_hwnd, dc);
        GetWindowRect(g_hwnd, &wr);
        pc.x = (wr.left + wr.right) / 2;
        pc.y = (wr.top + wr.bottom) / 2;
        hp = WindowFromPoint(pc);
        if (hp) GetClassNameW(hp, cls, 64);
        w_to_u8(cls, c8, (int)sizeof c8);
        printf("    (74ad N1 drawing: no visible area, try %d: rect %ld,%ld-%ld,%ld clip %d iconic %d vis %d enabled %d, "
               "center hits %s%s)\n", k, wr.left, wr.top, wr.right, wr.bottom, clip, IsIconic(g_hwnd), IsWindowVisible(g_hwnd),
               IsWindowEnabled(g_hwnd), c8, hp == g_hwnd || (hp && IsChild(g_hwnd, hp)) ? " (launcher)" : "");
        ui_test_cloak_off();
        Sleep(500);
    }
    if (k == 3) WHY("window without visible area (cloaked in the work area)");
    for (k = 0; k < 3 && !why[0]; k++) {
        w894_browse_then_lib();
        w894_row_check(ID_ML_LIST, why, sizeof why, "library right after browse");
        if (why[0]) break;
        g_gbc_sync = 0; /* andersherum: Library offen, Browse oeffnen (Liste laedt im Hintergrund) */
        gbc_test_transport(w894_tr, NULL);
        gbc_test_reset();
        gbc_open_kind(LGB_KIND_ALL);
        w894_wait_gb();
        g_gbc_sync = 1;
        w894_row_check(ID_GB_LIST, why, sizeof why, "browse right after library");
        mod_tab_open(1);
        w894_row_check(ID_ML_LIST, why, sizeof why, "library again");
    }
    g_gbc_sync = 1;
    ui_test_cloak_off();
    {
        HWND f = GetForegroundWindow();
        DWORD pid = 0;
        if (f) GetWindowThreadProcessId(f, &pid);
        if (f != fg && pid == GetCurrentProcessId()) WHY("foreground changed to the test window");
    }
    if (!is_offscreen(g_hwnd)) WHY("window not back off screen");
    w892_t_mock(0, packs);
    if (!why[0]) {
        GT_OK("74ad W894 N1 drawing: Library right after Browse (list still loading) and the other way round, 3x - "
              "no element of the other sub-page visible, no other child window over row 0, shown pixels = row drawing "
              "(window cloaked in the work area, no repaint, no pasted rows)");
    } else {
        GT_FAIL("74ad W894 N1 drawing", "%s", why);
    }
}

static int w894_kind_rows(int kind)
{
    int i, k, s, u, d, n = 0;
    for (i = 0; i < mlib_test_rows(); i++) {
        mlib_test_row(i, &k, &s, &u, &d, NULL, 0, NULL, 0);
        n += k == kind;
    }
    return n;
}

static int w894_prof_row(const char *prof, int nth) /* nth-te Steuerungszeile mit diesem Profil, -1 = keine */
{
    int i, k, s, u, d;
    char pr[64];
    for (i = 0; i < mlib_test_rows(); i++) {
        mlib_test_row(i, &k, &s, &u, &d, NULL, 0, pr, sizeof pr);
        if (k == LGB_KIND_CONTROLS && !strcmp(pr, prof) && nth-- == 0) return i;
    }
    return -1;
}

static char s_hook_id[40];
static void w894_menu_hook(void) /* (4): waehrend des Menues kommt ein neueres VT-Paket dazu, die Liste laedt neu */
{
    char root[1100], s8[1300];
    lml_entry_t e;
    if (mlib_root(root, sizeof root)) return;
    w894_entry(&e, LML_K_VTCONFIG, 0);
    strcpy_s(e.name, sizeof e.name, "Arrived meanwhile");
    e.added = 4000000000LL; /* sortiert zuerst */
    w_to_u8(w892_t_path(2), s8, (int)sizeof s8);
    lml_add(root, &e, s8, s_hook_id, sizeof s_hook_id);
    mlib_refresh();
}

/* Kopie einer Testdatei unter langem Namen (\\?\-Pfad: der Name allein ist schon 250 Zeichen bzw. > 299 Byte) */
static int w894_long_copy(const wchar_t *src, const char *name8, char *out8, size_t cap, wchar_t *outw, size_t wcap)
{
    wchar_t nm[400], full[700];
    DWORD n;
    if (!MultiByteToWideChar(CP_UTF8, 0, name8, -1, nm, 400)) return 0;
    n = GetFullPathNameW(w892_t_path(0), 700, full, NULL); /* \\?\ verlangt einen sauberen Pfad (keine doppelten \) */
    if (n == 0 || n >= 700) return 0;
    while (n > 0 && full[n - 1] == L'\\') full[--n] = 0;
    if (_snwprintf_s(outw, wcap, _TRUNCATE, L"\\\\?\\%s\\%s", full, nm) < 0) return 0;
    w_to_u8(outw, out8, (int)cap);
    return CopyFileW(src, outw, FALSE) != 0;
}

static void w894_n1(int *pass, int *fail, const char *packs)
{
    static launcher_settings_t keep;
    char why[400] = "", root[1100], cdir[1200], pp[1300], keepdir[1024], cur8[64], q[1600], blk[1300];
    char prof[64], pidA[40] = "";
    int i, k, src, use, upd;
    lwj_doc_t *d = (lwj_doc_t *)calloc(1, sizeof *d);
    if (!d) {
        GT_FAIL("74ad W894 N1 library", "%s", "oom");
        return;
    }
    keep = g_s;
    strcpy_s(keepdir, sizeof keepdir, g_client_dir);
    _snprintf_s(cdir, sizeof cdir, _TRUNCATE, "%s\\client894n1", w892_t_root8());
    _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles", cdir);
    lcfg_mkdir_p(pp);
    strcpy_s(g_client_dir, sizeof g_client_dir, cdir);
    _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles\\user_own.ini", cdir);
    w894_put(pp, "# W894 N1 own layout\n[keyboard]\n");
    refresh_ctrl_profiles(LCFG_PROFILE_DEFAULT);
    loctab_set_game(LGAME_LOC);
    {
        char msg[1500];
        if (lwj_read_file(w892_t_path(3), d) != LWJ_OK || wpx_apply_doc(d, 1, msg, sizeof msg) != 0) WHY("own active: %s", msg);
    }
    w892_t_mock(1, packs);
    g_confirm_auto = 0;
    g_cx_confirm_auto = 1;
    g_wpl_confirm_auto = 1;
    if (mlib_root(root, sizeof root)) WHY("root");
    _snprintf_s(blk, sizeof blk, _TRUNCATE, "%s/controls", root);
    /* (10) Uebernahme: zuerst in SB, Steuerungs-Ablage blockiert -> keine Marke; dann frei -> Marke; VT erst in LoC */
    if (!why[0]) {
        lcfg_mkdir_p(root);
        w894_put(blk, "blocks the controls folder");
        loctab_set_game(LGAME_SB);
        mod_tab_open(1);
        if (lml_migrated(root, LML_K_CONTROLS)) WHY("controls mark set although storing failed");
        if (lml_migrated(root, LML_K_VTCONFIG)) WHY("VT part ran in SB");
        u8_DeleteFile(blk);
        mod_tab_open(1);
        i = w894_prof_row("user_own", 0);
        if (!lml_migrated(root, LML_K_CONTROLS) || lml_migrated(root, LML_K_VTCONFIG) || i < 0)
            WHY("SB second open: controls %d vt %d row %d", lml_migrated(root, LML_K_CONTROLS),
                lml_migrated(root, LML_K_VTCONFIG), i);
        if (i >= 0) {
            mlib_test_row(i, &k, &src, &use, &upd, NULL, 0, NULL, 0);
            if (src != 3) WHY("own layout source %d (want migrated/own)", src);
        }
        loctab_set_game(LGAME_LOC);
        mod_tab_open(1);
        if (!lml_migrated(root, LML_K_VTCONFIG) || w894_kind_rows(LGB_KIND_LOADOUT) != 1 || w894_prof_row("user_own", 1) >= 0)
            WHY("LoC open: vt mark %d, vt rows %d, own twice %d", lml_migrated(root, LML_K_VTCONFIG),
                w894_kind_rows(LGB_KIND_LOADOUT), w894_prof_row("user_own", 1));
    }
    /* (3) eigenes Profil: nur "aus der Library entfernen", das Profil bleibt */
    if (!why[0]) {
        mlib_test_select(w894_prof_row("user_own", 0));
        if (mlib_rm_text(q, sizeof q) == 0) WHY("own layout offers Delete layout");
        g_mlib_test_choice = 2;
        on_command(ID_ML_REMOVE, BN_CLICKED);
        g_mlib_test_choice = -1;
        if (w894_prof_row("user_own", 0) >= 0 || !w894_exists(pp))
            WHY("own layout: entry %d, file %d", w894_prof_row("user_own", 0), w894_exists(pp));
    }
    /* (11) Download, Library nicht beschreibbar: das eben angelegte Profil wird wieder entfernt */
    if (!why[0]) { /* Eintragsordner gb9202-8202 als Datei: der Eintrag laesst sich nicht ablegen */
        _snprintf_s(blk, sizeof blk, _TRUNCATE, "%s/controls/gb9202-8202", root);
        if (!w894_put(blk, "blocks the entry folder")) WHY("block entry");
        gbc_open_kind(LGB_KIND_CONTROLS);
        gbc_test_select(0);
        on_command(ID_GB_INSTALL, BN_CLICKED);
        _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles\\user_swapped_mouse.ini", cdir);
        if (w894_exists(pp) || !strstr(g_status, LT("gui.ml_err_store"))) WHY("orphan layout %d (%s)", w894_exists(pp), g_status);
        u8_DeleteFile(blk);
    }
    /* (2) veralteter Verweis: Profil ausserhalb geloescht, Import vergibt den Namen nicht neu, Use... legt neu an */
    if (!why[0]) {
        gbc_open_kind(LGB_KIND_CONTROLS);
        gbc_test_select(0);
        on_command(ID_GB_INSTALL, BN_CLICKED);
        if (!w894_exists(pp)) WHY("download: no layout");
        u8_DeleteFile(pp); /* Nutzer loescht die Datei selbst */
        {
            char f8[1300];
            w_to_u8(w892_t_path(4), f8, (int)sizeof f8);
            ctrl_import_path(f8);
        }
        ctrl_profile_from_ui(cur8, sizeof cur8);
        if (!strcmp(cur8, "user_swapped_mouse") || w894_exists(pp)) WHY("import took the name of a library entry: %s", cur8);
        strcpy_s(prof, sizeof prof, cur8); /* user_swapped_mouse-2 */
        mod_tab_open(1);
        if (w894_row(LGB_KIND_CONTROLS, "gb9202-8202", &src, &use, &upd) < 0 || use) WHY("stale entry in use");
        mlib_test_select(mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8202"));
        on_command(ID_ML_USE, BN_CLICKED); /* legt die Belegung aus der Datei neu an - nie das fremde Profil */
        ctrl_profile_from_ui(cur8, sizeof cur8);
        if (!strcmp(cur8, prof) || strncmp(cur8, "user_swapped_mouse", 18) != 0) WHY("Use picked %s", cur8);
    }
    /* MD5: Profil nach dem Anlegen geaendert -> Use sagt es, Remove bietet nur Behalten, Profil bleibt */
    if (!why[0]) {
        char gbp[64], exp[600];
        mod_tab_open(1);
        i = mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8202");
        mlib_test_row(i, &k, &src, &use, &upd, NULL, 0, gbp, sizeof gbp);
        _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles\\%s.ini", cdir, gbp);
        {
            FILE *f = NULL;
            if (u8_fopen_s(&f, pp, "ab") == 0 && f) {
                fputs("# changed by the player\n", f);
                fclose(f);
            }
        }
        mlib_refresh();
        mlib_test_select(mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8202"));
        if (mlib_rm_text(q, sizeof q) == 0) WHY("changed layout offers Delete layout");
        on_command(ID_ML_USE, BN_CLICKED);
        _snprintf_s(exp, sizeof exp, _TRUNCATE, LT("gui.ml_used_changed"), gbp);
        if (!strstr(g_status, exp)) WHY("Use on changed layout: %s", g_status);
        mod_tab_open(1);
        mlib_test_select(mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8202"));
        g_mlib_test_choice = 2;
        on_command(ID_ML_REMOVE, BN_CLICKED);
        g_mlib_test_choice = -1;
        if (mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8202") >= 0 || !w894_exists(pp)) WHY("changed layout deleted");
    }
    /* Delete layout (Papierkorb-Weg, im Test ohne Papierkorb): kein anderer Eintrag nennt das Profil weiter */
    if (!why[0]) {
        lml_entry_t e;
        char idB[40] = "";
        i = w894_prof_row(prof, 0);
        if (i >= 0) mlib_test_row(i, &k, &src, &use, &upd, pidA, sizeof pidA, NULL, 0);
        w894_entry(&e, LML_K_CONTROLS, 0);
        strcpy_s(e.profile, sizeof e.profile, prof);
        lml_add(root, &e, NULL, idB, sizeof idB);
        mlib_refresh();
        mlib_test_select(mlib_test_find(LGB_KIND_CONTROLS, pidA));
        g_mlib_test_choice = 2;
        on_command(ID_ML_REMOVE, BN_CLICKED);
        g_mlib_test_choice = -1;
        _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles\\%s.ini", cdir, prof);
        i = mlib_test_find(LGB_KIND_CONTROLS, idB);
        cur8[0] = 0;
        if (i >= 0) mlib_test_row(i, &k, &src, &use, &upd, NULL, 0, cur8, sizeof cur8);
        if (!pidA[0] || w894_exists(pp) || mlib_test_find(LGB_KIND_CONTROLS, pidA) >= 0 || i < 0 || cur8[0])
            WHY("delete layout: file %d, other entry %d still names '%s'", w894_exists(pp), i, cur8);
    }
    /* (1) lange Dateinamen: Steuerung und VT, 250 Zeichen ASCII (ganzer Name) und 110 CJK-Zeichen (330 Byte) */
    if (!why[0]) {
        char n8[1400], l8[1400], ascii[300];
        wchar_t lw[700];
        int nc0, nc1, nv;
        for (i = 0; i < 250; i++) ascii[i] = (char)('a' + i % 26);
        ascii[250] = 0;
        mod_tab_open(1);
        nc0 = w894_kind_rows(LGB_KIND_CONTROLS);
        for (k = 0; k < 2 && !why[0]; k++) {
            size_t o = 0;
            if (k == 0) { /* ganzer Dateiname 250 Zeichen (NTFS erlaubt 255 je Name) */
                o = (size_t)_snprintf_s(n8, sizeof n8, _TRUNCATE, "%.239s", ascii);
            } else {
                for (i = 0; i < 110; i++, o += 3) memcpy(n8 + o, "\xE6\xBC\xA2", 3);
                n8[o] = 0;
            }
            _snprintf_s(n8 + o, sizeof n8 - o, _TRUNCATE, ".sbcontrols");
            if (!w894_long_copy(w892_t_path(4), n8, l8, sizeof l8, lw, 700)) {
                WHY("long name %d: copy", k);
                break;
            }
            if (ctrl_import_path(l8) != 0) WHY("long name %d: controls import failed (%s)", k, g_status);
            DeleteFileW(lw);
            if (k == 0) o = 235; /* 235 + ".sbloadout.json" = 250 Zeichen */
            n8[o] = 0;
            _snprintf_s(n8 + o, sizeof n8 - o, _TRUNCATE, ".sbloadout.json");
            if (!w894_long_copy(w892_t_path(k == 0 ? 2 : 3), n8, l8, sizeof l8, lw, 700)) {
                WHY("long name %d: copy vt", k);
                break;
            }
            wcscpy_s(g_wpx_test_open, 600, lw);
            on_command(ID_LOC_WPIMPORT, BN_CLICKED);
            g_wpx_test_open[0] = 0;
            DeleteFileW(lw);
            mod_tab_open(1);
            for (i = 0, nv = 0; i < mlib_test_rows(); i++) {
                int kk;
                mlib_test_row(i, &kk, &src, &use, &upd, NULL, 0, NULL, 0);
                if (kk == LGB_KIND_LOADOUT && use) nv++;
            }
            if (nv != 1) WHY("long name %d: vt import not in use (%s)", k, g_status);
            on_command(ID_LOC_WPUNDO, BN_CLICKED);
        }
        nc1 = w894_kind_rows(LGB_KIND_CONTROLS);
        if (!why[0] && nc1 != nc0 + 2) WHY("long names: controls rows %d -> %d", nc0, nc1);
        if (!why[0]) { /* Namen der Eintraege: Grenze, gueltiger Text */
            lml_item_t *it = (lml_item_t *)calloc(LML_MAX, sizeof *it);
            int bad = 0, nn = it ? lml_scan(root, LML_K_CONTROLS, it, LML_MAX, &bad) : 0;
            for (i = 0; i < nn; i++) {
                if (strlen(it[i].e.name) > 80 || strlen(it[i].e.file_name) > 160)
                    WHY("long name entry: %u bytes", (unsigned)strlen(it[i].e.name));
            }
            if (bad) WHY("long names: %d broken entries", bad);
            free(it);
        }
    }
    /* (4) Apply from library: waehrend des Menues laedt die Liste neu (neues Paket zuerst) -> gilt dem gezeigten */
    if (!why[0]) {
        lml_item_t *it = (lml_item_t *)calloc(LML_MAX, sizeof *it);
        int bad = 0, nn = it ? lml_scan(root, LML_K_VTCONFIG, it, LML_MAX, &bad) : 0;
        char shown[40] = "", got[40] = "";
        if (nn > 0) strcpy_s(shown, sizeof shown, it[0].id);
        free(it);
        s_hook_id[0] = 0;
        g_mlib_test_menu = w894_menu_hook;
        g_mlib_test_pick = 0;
        on_command(ID_LOC_WPLIB, BN_CLICKED);
        g_mlib_test_pick = -1;
        g_mlib_test_menu = NULL;
        lml_last_get(root, got, sizeof got);
        if (!shown[0] || !s_hook_id[0] || strcmp(got, shown) != 0)
            WHY("apply from library during reload: applied '%s', shown '%s', new '%s'", got, shown, s_hook_id);
        on_command(ID_LOC_WPUNDO, BN_CLICKED);
    }
    w892_t_mock(0, packs);
    strcpy_s(g_client_dir, sizeof g_client_dir, keepdir);
    g_s = keep;
    ui_from_settings(&g_s);
    refresh_ctrl_profiles(NULL);
    g_cx_confirm_auto = -1;
    free(d);
    if (!why[0]) {
        GT_OK("74ad W894 N1 library: migration per kind (SB first, controls mark only after success, VT only in LoC), "
              "own layout = source migrated, Remove keeps it; download with unwritable library leaves no orphan "
              "layout; deleted layout name not reused by an import, Use... recreates it under a new name; changed "
              "layout (MD5) -> hint on Use, Remove only keeps it; Delete layout clears other entries; 250-char and "
              "330-byte CJK file names for controls/VT import; Apply from library picks the shown entry while the "
              "list reloads");
    } else {
        GT_FAIL("74ad W894 N1 library", "%s", why);
    }
}

/* ------------------------------------------------------------------ Nachtrag 2 */
int gbc_test_mod(int i, int *id, int *likes, int *views);
int gbc_test_sort(void);

/* Werkzeugleiste einer Unterseite: alle Elemente MODS_BAR_H hoch, Suchfeld und Segment-Leiste ueber die volle
 * Kartenbreite (gleiche Kanten wie Sortierung/Refresh), Segmente gleich hoch in einer Zeile ohne Ueberlappung */
static void w894_bar_check(char *why, size_t cap, const char *tag, int sort_id, int right_id, int search_id, int seg0,
                           int nseg)
{
    const int left = CX0 + 18, right = CX0 + PKL_W - 18;
    const uictl_t *so = ui_find(sort_id), *rt = ui_find(right_id), *se = ui_find(search_id);
    int k, x = left;
    if (why[0]) return;
    if (!so || !rt || !se || so->h_ != MODS_BAR_H || rt->h_ != MODS_BAR_H || se->h_ != MODS_BAR_H || so->y != rt->y ||
        rt->x + rt->w != right || se->x != left || se->x + se->w != right) {
        _snprintf_s(why, cap, _TRUNCATE, "%s: bar edges/heights", tag);
        return;
    }
    for (k = 0; k < MODS_SEG_N; k++) {
        const uictl_t *u = ui_find(MODS_SEG_ID(seg0, k));
        const int vis = u && ui_visible_on(u, g_page);
        if (!u || vis != (k < nseg)) {
            _snprintf_s(why, cap, _TRUNCATE, "%s: segment %d visible %d", tag, k, vis);
            return;
        }
        if (!vis) continue;
        if (u->h_ != MODS_BAR_H || u->y != ui_find(seg0)->y || u->x < x || u->y < se->y + se->h_) {
            _snprintf_s(why, cap, _TRUNCATE, "%s: segment %d place", tag, k);
            return;
        }
        x = u->x + u->w;
    }
    if (x != right) _snprintf_s(why, cap, _TRUNCATE, "%s: segments end at %d, card edge %d", tag, x, right);
}

static int w894_checked_seg(int seg0) /* gewaehltes Segment, -1 = keins oder mehrere */
{
    int k, at = -1;
    for (k = 0; k < MODS_SEG_N; k++) {
        const uictl_t *u = ui_find(MODS_SEG_ID(seg0, k));
        if (u && u->checked) {
            if (at >= 0) return -1;
            at = k;
        }
    }
    return at;
}

static void w894_n2(int *pass, int *fail, const char *packs)
{
    static const char *const kApi[LGB_SORT_N] = { "_sSort=Generic_LatestModified", "_sSort=Generic_Newest",
                                                  "_sSort=Generic_MostDownloaded", "_sSort=Generic_MostLiked",
                                                  "_sSort=Generic_Alphabetically" };
    char why[400] = "", root[1100], ida[40] = "", idz[40] = "", idb[40] = "", keepdir[1024], cdir[1200];
    int i, k, n, id, likes, views;
    LONG r0;
    strcpy_s(keepdir, sizeof keepdir, g_client_dir); /* eigener Client-Ordner: keine fremden user_*-Profile uebernehmen */
    _snprintf_s(cdir, sizeof cdir, _TRUNCATE, "%s\\client894n2\\profiles", w892_t_root8());
    lcfg_mkdir_p(cdir);
    _snprintf_s(cdir, sizeof cdir, _TRUNCATE, "%s\\client894n2", w892_t_root8());
    strcpy_s(g_client_dir, sizeof g_client_dir, cdir);
    loctab_set_game(LGAME_LOC);
    w892_t_mock(1, packs);
    gbc_test_transport(w894_tr, NULL);
    T.index_empty = T.index_fail = 0;
    gbc_test_reset();
    gbc_open_kind(LGB_KIND_ALL);
    /* Browse: Werkzeugleiste, alte Elemente weg (Search-Knopf, Art-Auswahl), "x" nur mit Text */
    w894_bar_check(why, sizeof why, "browse LoC", ID_GB_SORT, ID_GB_REFRESH, ID_GB_SEARCH, ID_GB_SEG0, MODS_SEG_N);
    if (!why[0] && w894_vis(ID_GB_CLEAR)) WHY("clear button without text");
    /* Zeilen: Likes/Aufrufe aus dem Katalog */
    for (i = 0, n = 0; gbc_test_mod(i, &id, &likes, &views); i++) {
        if (id == 9201 && likes == 12 && views == 340) n++;
        if (id == 9202 && likes == 3 && views == 95) n++;
    }
    if (!why[0] && n != 2) WHY("rows: likes/views not taken over (%d)", n);
    /* Sortierungen: jede schickt ihren Schluessel (Most liked eingeschlossen) */
    for (i = 0; i < LGB_SORT_N && !why[0]; i++) {
        T.last_index[0] = 0;
        lgb_cache_clear(); /* sonst kaeme die Seite aus dem 10-min-Zwischenspeicher (keine Abfrage) */
        ComboBox_SetCurSel(ctl(ID_GB_SORT), i);
        on_command(ID_GB_SORT, CBN_SELCHANGE);
        if (gbc_test_sort() != i || !strstr(T.last_index, kApi[i])) WHY("sort %d: %s", i, T.last_index);
    }
    ComboBox_SetCurSel(ctl(ID_GB_SORT), 0);
    on_command(ID_GB_SORT, CBN_SELCHANGE);
    /* Segmente: Klick = Art, genau eines gewaehlt */
    for (k = MODS_SEG_N - 1; k >= 0 && !why[0]; k--) {
        on_command(MODS_SEG_ID(ID_GB_SEG0, k), BN_CLICKED);
        if (gbc_kind() != (k == 0 ? LGB_KIND_ALL : k - 1) || w894_checked_seg(ID_GB_SEG0) != k)
            WHY("segment %d: kind %d checked %d", k, gbc_kind(), w894_checked_seg(ID_GB_SEG0));
    }
    /* Suche: Enter sucht, "x" leert und laedt ungefiltert */
    if (!why[0]) {
        ui_settext(ctl(ID_GB_SEARCH), "mouse");
        on_command(ID_GB_SEARCH, EN_CHANGE);
        if (!w894_vis(ID_GB_CLEAR)) WHY("clear button hidden with text");
        T.last_index[0] = 0;
        lgb_cache_clear();
        mods_search_enter(ID_GB_SEARCH);
        if (!strstr(T.last_index, "Generic_Name%5D=contains,mouse")) WHY("enter: %s", T.last_index);
        T.last_index[0] = 0;
        lgb_cache_clear();
        on_command(ID_GB_CLEAR, BN_CLICKED);
        ui_gettext(ctl(ID_GB_SEARCH), root, sizeof root);
        if (root[0] || strstr(T.last_index, "Generic_Name") || !T.last_index[0] || w894_vis(ID_GB_CLEAR))
            WHY("clear: '%s' %s", root, T.last_index);
    }
    /* Zustaende statt Liste: leer, Fehler, Laden, offline - Liste weg, Leiste bleibt */
    if (!why[0]) {
        T.index_empty = 1;
        on_command(ID_GB_REFRESH, BN_CLICKED);
        if (gbc_msg_state() != GBC_MSG_EMPTY || w894_vis(ID_GB_LIST) || !w894_vis(ID_GB_SEARCH) || !w894_vis(ID_GB_SEG0))
            WHY("empty: state %d list %d", gbc_msg_state(), w894_vis(ID_GB_LIST));
        T.index_empty = 0;
        T.index_fail = 1;
        on_command(ID_GB_REFRESH, BN_CLICKED);
        if (gbc_msg_state() != GBC_MSG_ERROR || w894_vis(ID_GB_LIST) || !w894_vis(ID_GB_SORT))
            WHY("error: state %d list %d", gbc_msg_state(), w894_vis(ID_GB_LIST));
        T.index_fail = 0;
        g_gbc_sync = 0;
        on_command(ID_GB_REFRESH, BN_CLICKED);
        k = gbc_msg_state();
        w894_wait_gb();
        g_gbc_sync = 1;
        if (k != GBC_MSG_LOADING || gbc_msg_state() != GBC_MSG_NONE || !w894_vis(ID_GB_LIST))
            WHY("loading: %d then %d", k, gbc_msg_state());
        gbc_test_transport(NULL, NULL); /* ohne Attrappe in Tests: "nicht erreichbar" (offline) */
        gbc_test_reset();
        gbc_open_kind(LGB_KIND_ALL);
        if (gbc_msg_state() != GBC_MSG_NOPAGE || w894_vis(ID_GB_LIST) || !w894_vis(ID_GB_SEARCH))
            WHY("offline: state %d", gbc_msg_state());
        gbc_test_transport(w894_tr, NULL);
        gbc_test_reset();
    }
    /* SB: drei Segmente ueber die volle Breite */
    if (!why[0]) {
        loctab_set_game(LGAME_SB);
        gbc_open_kind(LGB_KIND_ALL);
        w894_bar_check(why, sizeof why, "browse SB", ID_GB_SORT, ID_GB_REFRESH, ID_GB_SEARCH, ID_GB_SEG0, 3);
        loctab_set_game(LGAME_LOC);
        gbc_test_reset();
    }
    /* Library: leer -> Zeile; dann Eintraege, lokale Suche (Name/Autor), Sortierungen, Segmente, ohne Netz */
    r0 = g_lgb_requests;
    if (!why[0] && mlib_root(root, sizeof root) == 0) {
        lml_entry_t e;
        on_command(ID_LOC_WPDEFAULT, BN_CLICKED); /* keine eigene aktive VT-Konfiguration (sonst Uebernahme) */
        refresh_ctrl_profiles(LCFG_PROFILE_DEFAULT);
        mod_tab_open(1);
        w894_bar_check(why, sizeof why, "library", ID_ML_SORT, ID_ML_SORT, ID_ML_SEARCH, ID_ML_SEG0, MODS_SEG_N);
        if (!why[0] && (mlib_msg_state() != 1 || w894_vis(ID_ML_LIST))) WHY("library empty: %d", mlib_msg_state());
        w894_entry(&e, LML_K_CONTROLS, 0);
        e.profile[0] = 0;
        strcpy_s(e.name, sizeof e.name, "Alpha Layout");
        e.added = 100;
        lml_add(root, &e, NULL, ida, sizeof ida);
        strcpy_s(e.name, sizeof e.name, "zeta controls");
        strcpy_s(e.author, sizeof e.author, "Other");
        e.added = 300;
        lml_add(root, &e, NULL, idz, sizeof idz);
        w894_entry(&e, LML_K_VTCONFIG, 0);
        strcpy_s(e.name, sizeof e.name, "Beta Pack");
        e.added = 200;
        lml_add(root, &e, NULL, idb, sizeof idb);
        mlib_refresh();
        {
            static const int kSorts[5][3] = { { 1, 2, 0 }, { 0, 2, 1 }, { 1, 0, 2 }, { 2, 1, 0 }, { 1, 2, 0 } };
            const char *ids[3] = { ida, idz, idb }; /* Alpha (100, Steuerung), zeta (300, Steuerung), Beta (200, VT) */
            int kinds[3] = { LGB_KIND_CONTROLS, LGB_KIND_CONTROLS, LGB_KIND_LOADOUT };
            lml_last_set(root, idb); /* Beta in Verwendung */
            for (i = 0; i < 5 && !why[0]; i++) {
                ComboBox_SetCurSel(ctl(ID_ML_SORT), i);
                on_command(ID_ML_SORT, CBN_SELCHANGE);
                if (i == 3) { /* In use first: Beta zuerst, dann neueste */
                    if (mlib_test_find(kinds[2], ids[2]) != 0 || mlib_test_find(kinds[1], ids[1]) != 1) WHY("sort in use");
                    continue;
                }
                for (k = 0; k < 3; k++) {
                    const int want = kSorts[i][k];
                    if (mlib_test_find(kinds[want], ids[want]) != k) WHY("library sort %d: row %d", i, k);
                }
            }
            ComboBox_SetCurSel(ctl(ID_ML_SORT), 0);
            on_command(ID_ML_SORT, CBN_SELCHANGE);
            lml_last_set(root, "");
        }
        if (!why[0]) {
            ui_settext(ctl(ID_ML_SEARCH), "ALP"); /* Name, ohne Gross/klein */
            on_command(ID_ML_SEARCH, EN_CHANGE);
            if (mlib_test_rows() != 1 || mlib_test_find(LGB_KIND_CONTROLS, ida) != 0 || !w894_vis(ID_ML_CLEAR))
                WHY("search name: %d rows", mlib_test_rows());
            ui_settext(ctl(ID_ML_SEARCH), "other"); /* Autor */
            on_command(ID_ML_SEARCH, EN_CHANGE);
            if (mlib_test_rows() != 1 || mlib_test_find(LGB_KIND_CONTROLS, idz) != 0) WHY("search author: %d rows", mlib_test_rows());
            ui_settext(ctl(ID_ML_SEARCH), "nomatch");
            on_command(ID_ML_SEARCH, EN_CHANGE);
            if (mlib_test_rows() != 0 || mlib_msg_state() != 3 || w894_vis(ID_ML_LIST) || !w894_vis(ID_ML_SEG0))
                WHY("search none: %d rows state %d", mlib_test_rows(), mlib_msg_state());
            on_command(ID_ML_CLEAR, BN_CLICKED);
            if (mlib_test_rows() != 3 || w894_vis(ID_ML_CLEAR)) WHY("search clear: %d rows", mlib_test_rows());
        }
        for (k = 0; k < MODS_SEG_N && !why[0]; k++) { /* Segmente: All 3, Textures 0 (Zeile "nichts dieser Art"), 2, 1 */
            static const int kWant[MODS_SEG_N] = { 3, 0, 2, 1, 0 }; /* W897 2c: Color patterns */
            on_command(MODS_SEG_ID(ID_ML_SEG0, k), BN_CLICKED);
            if (mlib_test_rows() != kWant[k] || w894_checked_seg(ID_ML_SEG0) != k || (k == 1 && mlib_msg_state() != 2))
                WHY("library segment %d: %d rows", k, mlib_test_rows());
        }
        on_command(ID_ML_SEG0, BN_CLICKED);
        lml_remove(root, LML_K_CONTROLS, ida);
        lml_remove(root, LML_K_CONTROLS, idz);
        lml_remove(root, LML_K_VTCONFIG, idb);
        mlib_refresh();
    }
    if (!why[0] && g_lgb_requests != r0) WHY("library asked the network (%ld)", (long)(g_lgb_requests - r0));
    gbc_test_transport(NULL, NULL);
    w892_t_mock(0, packs);
    strcpy_s(g_client_dir, sizeof g_client_dir, keepdir);
    if (!why[0]) {
        GT_OK("74ad W894 N2 toolbar: Browse/Library bar in one grid (height 30, search and segments full card width, LoC "
              "4 / SB 3 segments), clear 'x' only with text; sorts send Updated/Newest/Most downloaded/Most liked/Name "
              "keys; segments = kind with one checked; Enter searches, 'x' reloads unfiltered; likes/views from the "
              "catalog; empty/error/loading/offline as a row instead of the list (bar stays); Library local search "
              "(name/author, case-insensitive, no match row), 5 sorts, segments, no network");
    } else {
        GT_FAIL("74ad W894 N2 toolbar", "%s", why);
    }
}

__declspec(noinline) void w894_gui_selftest(int *pass, int *fail)
{
    char packs[1300];
    const int g0 = g_game, conf0 = g_confirm_auto, trash0 = g_mlib_test_trash;
    g_mlib_test_trash = 0; /* Delete layout im Test ohne Papierkorb (Testdateien nie dort) */
    w894_core(pass, fail);
    { /* Selbsttests/Bilder ohne Attrappe gehen nie ins Netz (Browse ist die erste Unterseite von Mods) */
        const LONG r0 = g_lgb_requests;
        int gs, nl, sel, nf, inst;
        gbc_test_transport(NULL, NULL);
        gbc_test_reset();
        loctab_set_game(LGAME_LOC);
        on_command(ID_NAV0 + P_MODS, BN_CLICKED);
        gbc_test_state(&gs, &nl, &sel, &nf, &inst);
        if (g_lgb_requests != r0 || gs != LGB_GS_ERR || g_page != P_MODS || g_mod_tab != 0) {
            GT_FAIL("74ad W894 no network in tests", "requests %ld, state %d, page %d tab %d", (long)(g_lgb_requests - r0),
                    gs, g_page, g_mod_tab);
        } else {
            GT_OK("74ad W894 no network in tests: Mods opens Browse, without the mock it reports GameBanana unreachable "
                  "and sends no request");
        }
        gbc_test_reset();
    }
    _snprintf_s(packs, sizeof packs, _TRUNCATE, "%s\\packs894", w892_t_root8());
    w892_t_mock(1, packs);
    w894_nav(pass, fail, packs);
    w892_t_mock(0, packs);
    _snprintf_s(packs, sizeof packs, _TRUNCATE, "%s\\packs894b", w892_t_root8());
    w894_library(pass, fail, packs);
    _snprintf_s(packs, sizeof packs, _TRUNCATE, "%s\\packs894n1", w892_t_root8());
    w894_n1(pass, fail, packs);
    _snprintf_s(packs, sizeof packs, _TRUNCATE, "%s\\packs894d", w892_t_root8());
    w894_draw(pass, fail, packs);
    _snprintf_s(packs, sizeof packs, _TRUNCATE, "%s\\packs894n2", w892_t_root8());
    w894_n2(pass, fail, packs);
    g_mlib_test_trash = trash0;
    g_confirm_auto = conf0;
    loctab_set_game(g0);
    show_page(P_PLAY);
}

/* ------------------------------------------------------------------ Bilder */
/* --state w894_browse (mods: Browse All, LoC-Attrappe), w894_lib (mods: Library mit je einem Eintrag jeder Art),
 * w894_rm (mods: Library, Steuerung gewaehlt -> _dialog.png = Remove-Rueckfrage), w894_packs (packs), w894_ctrl
 * (controls), w894_vt (tools), w894_lib_after_browse (Nachtrag 1: Browse laedt im Hintergrund, sofort Library - echtes
 * Zeichnen, ohne nachgezeichnete Zeilen). Spiel: loc_ vorangestellt = Line of Contact. Test-Ordner bleiben bis
 * Prozessende. */
int w894_shot_page(const char *st)
{
    if (strstr(st, "w894_browse") || strstr(st, "w894_lib") || strstr(st, "w894_rm")) return P_MODS;
    if (strstr(st, "w894_packs")) return P_PACKS;
    if (strstr(st, "w894_ctrl")) return P_CTRL;
    if (strstr(st, "w894_vt")) return P_TOOLS;
    return -1;
}

void w894_shot_state(const char *st)
{
    static int done;
    char packs[1300], cdir[1200], pp[1300], dir[1300], zp[1300], ldir[1300];
    lgb_origin_t o;
    if (!w892_t_env()) return;
    if (!done) {
        done = 1;
        _snprintf_s(cdir, sizeof cdir, _TRUNCATE, "%s\\clientshot", w892_t_root8());
        _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles", cdir);
        lcfg_mkdir_p(pp);
        strcpy_s(g_client_dir, sizeof g_client_dir, cdir);
        if (strstr(st, "w895")) w895_shot_prep(cdir); /* W895: mitgelieferter Mod (Mod-ID 9201 der Attrappe) */
        refresh_ctrl_profiles(LCFG_PROFILE_DEFAULT);
        _snprintf_s(packs, sizeof packs, _TRUNCATE, "%s\\packsshot", w892_t_root8());
        w892_t_mock(1, packs);
        g_confirm_auto = 0;
        g_wpl_confirm_auto = 1;
        /* je eine Art: Texturpaket (Herkunft GameBanana), Steuerung + VT-Paket aus der Attrappe */
        _snprintf_s(ldir, sizeof ldir, _TRUNCATE, "%s\\srcshot", w892_t_root8());
        lcfg_mkdir_p(ldir);
        if (lgb_t_mk_pack(ldir, "pilots", "test.pilots", "1.0.0",
                          strncmp(st, "loc_", 4) ? "{ \"family\": \"steel-battalion\" }" : "{ \"family\": \"line-of-contact\" }",
                          dir, sizeof dir)) {
            packs_dir_u8(zp, sizeof zp);
            lcfg_mkdir_p(zp);
            strcat_s(zp, sizeof zp, "/test_pilots.sbpack");
            packs_fixture_zip(dir, zp);
            memset(&o, 0, sizeof o);
            o.mod_id = 9203;
            o.file_id = 8203;
            o.t_file = 1765700000;
            strcpy_s(o.md5, sizeof o.md5, "00112233445566778899aabbccddeeff");
            strcpy_s(o.file_name, sizeof o.file_name, "loc_high_resolution_pilots_100.zip");
            strcpy_s(o.pack_id, sizeof o.pack_id, "test.pilots");
            strcpy_s(o.pack_version, sizeof o.pack_version, "1.0.0");
            o.installed = 1765700000;
            lgb_origin_write(zp, &o);
            packs_put_file("test_pilots.sbpack", -1);
        }
        gbc_open_kind(LGB_KIND_CONTROLS);
        gbc_test_select(0);
        on_command(ID_GB_INSTALL, BN_CLICKED);
        if (g_game == LGAME_LOC && !strstr(st, "w895")) {
            gbc_open_kind(LGB_KIND_LOADOUT);
            gbc_test_select(0);
            on_command(ID_GB_INSTALL, BN_CLICKED);
        }
    }
    if (strstr(st, "w894_lib_after_browse")) { /* Nachtrag 1 (5): Browse laedt im Hintergrund, sofort Library */
        w894_browse_then_lib();
    } else if (strstr(st, "w894_browse") && strstr(st, "w895")) { /* W895: VT-Paket = mitgelieferter Mod */
        gbc_open_kind(LGB_KIND_LOADOUT);
        gbc_test_select(0);
    } else if (strstr(st, "w894_browse")) {
        gbc_open_kind(LGB_KIND_ALL);
        gbc_test_select(1);
    } else if (strstr(st, "w894_lib") || strstr(st, "w894_rm")) {
        int i;
        mod_tab_open(1);
        mlib_test_filter(ML_KIND_ALL);
        i = mlib_test_find(LGB_KIND_CONTROLS, "gb9202-8202");
        if (strstr(st, "w894_rm")) refresh_ctrl_profiles("user_swapped_mouse"); /* in Verwendung: Rueckfrage nennt es */
        mlib_refresh();
        if (strstr(st, "w895")) i = mlib_test_find(LGB_KIND_LOADOUT, "bundled-1"); /* W895 */
        mlib_test_select(strstr(st, "w894_rm") || strstr(st, "w895") ? i : mlib_test_find(LGB_KIND_LOADOUT, "gb9201-8201") >= 0
                                                       ? mlib_test_find(LGB_KIND_LOADOUT, "gb9201-8201") : i);
    } else if (strstr(st, "w894_packs")) {
        show_page(P_PACKS);
    } else if (strstr(st, "w894_ctrl")) {
        ctl_tab_open(0);
    } else if (strstr(st, "w894_vt")) {
        show_page(P_TOOLS);
    }
    ui_refresh_visibility();
    redraw_all();
    pump();
    printf("w894 state %s: library %d rows (list %d, visible %d)\n", st, mlib_test_rows(),
           ctl(ID_ML_LIST) ? (int)SendMessageW(ctl(ID_ML_LIST), LB_GETCOUNT, 0, 0) : -1,
           ctl(ID_ML_LIST) ? IsWindowVisible(ctl(ID_ML_LIST)) : -1);
}
