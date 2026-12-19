/* launcher_gui_test_w892.c - W892 SHARE: Selbsttest Austausch von Steuerungen und VT-Konfigurationen (Fall 74ac).
 *  a Kern: Regel-Paritaet Werkzeug <-> Launcher (Vektoren), Tabelle -> JSON bitgleich mit der veroeffentlichten Datei,
 *    JSON -> Tabelle bitgleich, kaputte Dateien abgelehnt (nichts uebrig), Pilotdatei lesen + Export/Import-Rundweg
 *  b Karte "VT configuration": Import (Vorschau, nein/ja), aktive Konfiguration + user_loc.cfg, Export (aktiv, Pilot),
 *    Rundweg Export -> Import = gleiche Bewaffnung, Undo (Piloten + vorher aktive), Community default, kaputte Datei
 *  c Steuerung: veroeffentlichte .sbcontrols ueber ctrl_import_path als neues Profil (Temp-Client-Ordner)
 *  d Packs > Community mit Attrappe (kein Netz): Art VT configurations/Controls, Kategorie nach Namen, fehlende
 *    Kategorie -> Hinweis, Download -> derselbe Import
 * Nur eigene TEMP-Ordner und Test-Dateien, nie echte Spielstaende. */
#include "launcher_gui_int.h"
#include "launcher_wpreset.h"
#include "launcher_wpjson.h"
#include "launcher_gbanana.h"
#include "loc_wpreset_file.h"
#include "loc_wpreset_names.h"
#include "launcher_wpjson_vec.inc"
#include "launcher_modlib.h" /* W894: Library-Eintraege der Downloads */

extern int g_loc_wpreset;
void gbc_test_transport(lgb_transport_fn fn, void *ctx);
void gbc_test_reset(void);
int gbc_test_state(int *gs, int *nlist, int *sel, int *nf, int *installing);
int gbc_test_kind(int *nocat, int *cat);
void gbc_test_select(int row);
const char *wpx_preview_text(const lwj_doc_t *imp, char *q, size_t cap);
int wpx_apply_doc(const lwj_doc_t *imp, int own, char *msg, size_t cap);
int lgb_t_zip_files(const char *zpath, const char *const *names, const char *const *data, const size_t *len, int n,
                    int deflate);
/* Nachtrag 2 */
int wpx_active(lwj_doc_t *d);
int wpx_pack_from(const lwj_doc_t *s, const unsigned char *sel, const char *name, const char *author,
                  const char *desc, const char *credits, lwj_doc_t *out, char *msg, size_t cap);
int wpx_pack_build(int src, const unsigned char *sel, const char *name, const char *author, const char *desc,
                   const char *credits, lwj_doc_t *out, char *msg, size_t cap);
int wpx_pack_save(const lwj_doc_t *d, int as_zip, const wchar_t *path, char *msg, size_t cap);
int wpx_sel_shot(const lwj_doc_t *imp, const unsigned char *unsel, const char *path);
int wpx_pack_shot(const char *path);

#define WHY(...)                                                                \
    do {                                                                        \
        if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__);     \
    } while (0)

/* ------------------------------------------------------------------ Hilfen */
static int w892_put(const wchar_t *p, const void *d, size_t n)
{
    FILE *f = NULL;
    size_t w;
    if (_wfopen_s(&f, p, L"wb") != 0 || !f) return 0;
    w = fwrite(d, 1, n, f);
    return (fclose(f) == 0) & (w == n);
}

static size_t w892_get(const wchar_t *p, void *d, size_t cap)
{
    FILE *f = NULL;
    size_t n;
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    n = fread(d, 1, cap, f);
    fclose(f);
    return n;
}

static void w892_rm(const wchar_t *d)
{
    wchar_t pat[1300], p[1300];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    _snwprintf_s(pat, 1300, _TRUNCATE, L"%s\\*", d);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            _snwprintf_s(p, 1300, _TRUNCATE, L"%s\\%s", d, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) w892_rm(p);
            else DeleteFileW(p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(d);
}

/* Tabellentext -> Eintraege (wie lwp_parse_line) */
static int w892_tab(const char *t, lwp_entry *e, int cap)
{
    char line[256];
    int n = 0;
    while (*t) {
        size_t k = strcspn(t, "\n");
        lwp_entry x;
        if (k >= sizeof line) k = sizeof line - 1;
        memcpy(line, t, k);
        line[k] = 0;
        if (lwp_parse_line(line, &x) > 0 && n < cap) e[n++] = x;
        t += k + (t[k] == '\n');
    }
    return n;
}

/* nur Datenzeilen (ohne #), fuer bitgleiche Vergleiche */
static void w892_data_lines(const char *t, char *out, size_t cap)
{
    size_t o = 0;
    while (*t) {
        size_t k = strcspn(t, "\n");
        if (t[0] != '#' && k && o + k + 2 < cap) {
            memcpy(out + o, t, k);
            o += k;
            out[o++] = '\n';
        }
        t += k + (t[k] == '\n');
    }
    out[o] = 0;
}

static void w892_pilot(uint8_t *d, unsigned seed)
{
    const uint32_t sz = LWPF_SIZE;
    size_t i;
    memset(d, 0, LWPF_HDR);
    memcpy(d, &sz, 4);
    for (i = LWPF_HDR; i < LWPF_SIZE; i++) d[i] = (uint8_t)(i * 13u + seed);
}

static int w892_same_sets(const lwp_entry *a, int na, const lwp_entry *b, int nb) /* jeder Satz aus a steht gleich in b */
{
    int i, k;
    for (i = 0; i < na; i++) {
        int ok = 0;
        for (k = 0; k < nb; k++)
            ok |= a[i].vt == b[k].vt && a[i].type == b[k].type && !memcmp(a[i].w, b[k].w, 6) && a[i].tank == b[k].tank;
        if (!ok) return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ a Kern */
static void w892_core(int *pass, int *fail)
{
    static lwj_doc_t d, d2;
    static lwp_entry te[LWJ_MAXSETS], re[LWJ_MAXSETS];
    static char out[LWJ_MAX_BYTES], l1[8192], l2[8192];
    static uint8_t pil[LWPF_SIZE], pil2[LWPF_SIZE];
    static char bad[LWJ_MAX_BYTES + 8];
    char why[400] = "";
    int i, nt, n, s, b, c, rc;
    /* Regel-Paritaet */
    for (i = 0; i < (int)(sizeof k_lwj_vec / sizeof k_lwj_vec[0]); i++) {
        lwp_entry e;
        lwp_vt v;
        uint16_t idx[6], t;
        int ok;
        memset(&e, 0, sizeof e);
        e.vt = k_lwj_vec[i][0];
        memcpy(e.w, &k_lwj_vec[i][1], 6);
        e.tank = k_lwj_vec[i][7];
        ok = lwp_vt_from_rom(e.vt, &v) && lwp_build(&e, &v, idx, &t, NULL, 0);
        if (ok != k_lwj_vec[i][8]) {
            WHY("rule parity vector %d (VT %d): launcher %d, tool %d", i, e.vt, ok, k_lwj_vec[i][8]);
            break;
        }
    }
    /* Tabelle -> JSON bitgleich mit der veroeffentlichten Datei; JSON -> Tabelle bitgleich */
    nt = w892_tab(k_lwj_table, te, LWJ_MAXSETS);
    memset(&d, 0, sizeof d);
    memcpy(d.e, te, sizeof(lwp_entry) * (size_t)nt);
    d.n = nt;
    lwj_set_community(&d);
    n = lwj_build(&d, out, sizeof out);
    if (nt != 93 || n !=(int)strlen(k_lwj_fix_json) || memcmp(out, k_lwj_fix_json, (size_t)n) != 0)
        WHY("table -> JSON differs from the published file (%d sets, %d bytes)", nt, n);
    rc = lwj_parse(k_lwj_fix_json, strlen(k_lwj_fix_json), &d2);
    if (rc != LWJ_OK || d2.n != nt || memcmp(d2.e, te, sizeof(lwp_entry) * (size_t)nt) != 0 || d2.unknown ||
        strcmp(d2.author, "Zeerust_") || !strstr(d2.credits, "used with permission"))
        WHY("published file: rc %d, %d sets (%s)", rc, d2.n, d2.detail);
    n = lwj_table_text(&d2, out, sizeof out);
    w892_data_lines(out, l1, sizeof l1);
    w892_data_lines(k_lwj_table, l2, sizeof l2);
    if (n <= 0 || strcmp(l1, l2) != 0) WHY("JSON -> table not bit-identical");
    if (strncmp(out, "# Community default loadouts by Zeerust_ - used with permission.", 64) != 0)
        WHY("table header keeps the credit");
    /* kaputte Dateien: abgelehnt, nichts uebrig */
    {
        static const struct {
            const char *from, *to;
            int want;
        } kBad[] = { { "\"steelbound-loadout\"", "\"steelbound-pack\"", LWJ_E_NOTLO },
                     { "\"version\": 1", "\"version\": 2", LWJ_E_NEWER },
                     { "\"version\": 1", "\"version\": 1.0", LWJ_E_NOTLO },
                     { "\"game\": \"loc\"", "\"game\": \"sb\"", LWJ_E_GAME },
                     { "\"Zeerust_\"", "\"Zee\\u0000\"", LWJ_E_HEAD },
                     { "\"270-ri\", \"140-MG\"", "\"270-ri\", \"Mk34-R\"", LWJ_E_SET },
                     { "\"270-ri\", \"140-MG\"", "\"xyz\", \"140-MG\"", LWJ_E_SET },
                     { "[\"270-ri\", \"140-MG\", null]", "[null, \"140-MG\", null]", LWJ_E_SET },
                     { "\"tank\": \"none\"", "\"tank\": \"subtank3\"", LWJ_E_SET },
                     { "\"type\": \"B\"", "\"type\": \"A\"", LWJ_E_SET },
                     { "\"format\"", "\"format\": 1, \"format\"", LWJ_E_JSON },
                     { "\"version\": 1", "\"version\": NaN", LWJ_E_JSON },
                     { "\"sets\": [", "\"sets\": [,", LWJ_E_JSON },
                     { "\"Vortex\"", "\"Vort\xC3\"", LWJ_E_JSON } };
        for (i = 0; i < (int)(sizeof kBad / sizeof kBad[0]); i++) {
            const char *p = strstr(k_lwj_fix_json, kBad[i].from);
            size_t a, fl = strlen(kBad[i].from), tl = strlen(kBad[i].to);
            if (!p) {
                WHY("bad case %d: anchor", i);
                break;
            }
            a = (size_t)(p - k_lwj_fix_json);
            memcpy(bad, k_lwj_fix_json, a);
            memcpy(bad + a, kBad[i].to, tl);
            strcpy_s(bad + a + tl, sizeof bad - a - tl, p + fl);
            rc = lwj_parse(bad, strlen(bad), &d2);
            if (rc != kBad[i].want || d2.n || d2.name[0]) {
                WHY("bad case %d (%s): rc %d want %d, %d sets left", i, kBad[i].to, rc, kBad[i].want, d2.n);
                break;
            }
        }
        rc = lwj_parse(k_lwj_fix_json, strlen(k_lwj_fix_json) - 10, &d2); /* abgeschnitten */
        if (rc != LWJ_E_JSON || d2.n) WHY("truncated file: rc %d", rc);
        memset(bad, ' ', sizeof bad);
        rc = lwj_parse(bad, LWJ_MAX_BYTES + 1, &d2);
        if (rc != LWJ_E_TOOBIG || d2.n) WHY("too large: rc %d", rc);
    }
    /* Pilotdatei: Tabelle schreiben, lesen = gleiche Saetze; Export -> Import in frische Datei -> gleich */
    w892_pilot(pil, 7);
    lwpf_apply(pil, te, nt, NULL, &s, &b, &c);
    n = lwpf_read(pil, re, LWJ_MAXSETS, &b);
    if (s != nt || n != nt || !w892_same_sets(te, nt, re, n)) WHY("pilot read: %d of %d sets", n, nt);
    memset(&d, 0, sizeof d);
    memcpy(d.e, re, sizeof(lwp_entry) * (size_t)n);
    d.n = n;
    strcpy_s(d.name, sizeof d.name, "Export test");
    if (lwj_build(&d, out, sizeof out) < 0 || lwj_parse(out, strlen(out), &d2) != LWJ_OK) WHY("export -> parse");
    w892_pilot(pil2, 99);
    lwpf_apply(pil2, d2.e, d2.n, NULL, &s, &b, &c);
    n = lwpf_read(pil2, re, LWJ_MAXSETS, &b);
    if (n != nt || !w892_same_sets(te, nt, re, n)) WHY("export -> import round trip: %d sets", n);
    if (!why[0]) {
        GT_OK("74ac W892 core: rule parity tool <-> launcher (vectors), table -> JSON bit-identical with the published "
              "file, JSON -> table bit-identical (credit kept), broken files refused with nothing left, pilot read and "
              "export -> import round trip");
    } else {
        GT_FAIL("74ac W892 core", "%s", why);
    }
}

/* ------------------------------------------------------------------ Nachtrag 1 (Review) */
/* Text als Tabelle in eine Temp-Datei schreiben und wie Client/Launcher lesen (lwp_read_line). */
static int w892_tab_file(const char *txt, size_t n, lwp_entry *e, int cap, int *bad)
{
    char t8[1024];
    wchar_t p[1100];
    int r;
    u8_GetTempPath(t8, sizeof t8);
    u8_to_w(t8, p, 1024);
    _snwprintf_s(p + wcslen(p), 1100 - wcslen(p), _TRUNCATE, L"sb_w892_n1_%lu.txt", GetCurrentProcessId());
    if (!w892_put(p, txt, n)) return -2;
    r = lwpl_table_load(p, e, cap, bad);
    DeleteFileW(p);
    return r;
}

static void w892_n1(int *pass, int *fail)
{
    static lwj_doc_t d, d2;
    static lwp_entry te[LWJ_MAXSETS], re[LWJ_MAXSETS];
    static char out[LWJ_MAX_BYTES], js[LWJ_MAX_BYTES + 64], txt[4096];
    char why[400] = "", hid[64];
    const char *p;
    int i, n, bad, nt, rc, nacc = 0;
    static const char *const kField[4] = { "\"name\": \"", "\"author\": \"", "\"description\": \"", "\"credits\": \"" };
    /* (1) 500 Byte credits mit eingebetteter Satzzeile: Tabellenform hat genau die Saetze der Vorschau */
    nt = w892_tab(k_lwj_table, te, LWJ_MAXSETS);
    memset(&d, 0, sizeof d);
    d.e[0] = te[0], d.e[1] = te[1], d.n = 2;
    strcpy_s(d.name, sizeof d.name, "Hidden set test");
    _snprintf_s(hid, sizeof hid, _TRUNCATE, "%d %c %02X %02X %02X %02X %02X %02X %02X", te[5].vt, 'A' + te[5].type,
                te[5].w[0], te[5].w[1], te[5].w[2], te[5].w[3], te[5].w[4], te[5].w[5], te[5].tank);
    memset(d.credits, 'x', 253);
    strcpy_s(d.credits + 253, sizeof d.credits - 253, hid);
    n = (int)strlen(d.credits);
    memset(d.credits + n, 'y', (size_t)(500 - n));
    d.credits[500] = 0;
    n = lwj_build(&d, js, sizeof js);
    rc = n > 0 ? lwj_parse(js, (size_t)n, &d2) : -99;
    if (rc != LWJ_OK || d2.n != 2 || strlen(d2.credits) != 500) WHY("500-byte credits: rc %d, %d sets", rc, d2.n);
    n = lwj_table_text(&d2, out, sizeof out);
    for (p = out, i = 0; n > 0 && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : p + strlen(p)) {
        const char *e = strchr(p, '\n');
        if ((e ? e - p : (long long)strlen(p)) >= 200) i++;
    }
    if (n <= 0 || i) WHY("table form: %d lines >= 200 bytes", i);
    n = w892_tab_file(out, (size_t)n, re, LWJ_MAXSETS, &bad);
    if (n != 2 || bad || !w892_same_sets(d2.e, 2, re, n) || !w892_same_sets(re, n, d2.e, 2))
        WHY("apply after 500-byte credits: %d sets, %d bad (preview shows 2)", n, bad);
    /* (2) handgemachte Zeile > 255 Byte (alter Weg): ganz ungueltig, Rest nie als Satz; 255 + Satz bleibt Satz */
    n = _snprintf_s(txt, sizeof txt, _TRUNCATE, "# %0*d%s\n%d %c %02X %02X %02X %02X %02X %02X %02X\n#%0254d\n", 253, 0,
                    hid, te[0].vt, 'A' + te[0].type, te[0].w[0], te[0].w[1], te[0].w[2], te[0].w[3], te[0].w[4],
                    te[0].w[5], te[0].tank, 0);
    n = w892_tab_file(txt, (size_t)n, re, LWJ_MAXSETS, &bad);
    if (n != 1 || bad != 1 || !w892_same_sets(te, 1, re, n)) WHY("line > 255 bytes: %d sets, %d bad (want 1, 1)", n, bad);
    n = _snprintf_s(txt, sizeof txt, _TRUNCATE, "%s\r\n%s", hid, hid); /* CRLF + letzte Zeile ohne Zeilenende */
    n = w892_tab_file(txt, (size_t)n, re, LWJ_MAXSETS, &bad);
    if (n != 2 || bad) WHY("CRLF/last line: %d sets, %d bad", n, bad);
    txt[0] = '0', txt[1] = 0, txt[2] = '#';
    if (w892_tab_file(txt, 3, re, LWJ_MAXSETS, &bad) != 0 || bad != 1) WHY("NUL in a line: %d bad", bad);
    /* (3) Kopf-Zeichen: Launcher == Werkzeug (Vektoren aus loadout_json.py) */
    for (i = 0; i < (int)(sizeof k_lwj_headvec / sizeof k_lwj_headvec[0]); i++) {
        const char *a = strstr(k_lwj_fix_json, kField[k_lwj_headvec[i].field]);
        size_t at, il = strlen(k_lwj_headvec[i].ins);
        int ok;
        if (!a) {
            WHY("head vector %d: anchor", i);
            break;
        }
        at = (size_t)(a - k_lwj_fix_json) + strlen(kField[k_lwj_headvec[i].field]);
        memcpy(js, k_lwj_fix_json, at);
        memcpy(js + at, k_lwj_headvec[i].ins, il);
        strcpy_s(js + at + il, sizeof js - at - il, k_lwj_fix_json + at);
        rc = lwj_parse(js, strlen(js), &d2);
        ok = rc == LWJ_OK;
        nacc += ok;
        if (ok != k_lwj_headvec[i].ok || (!ok && (d2.n || d2.name[0]))) {
            WHY("head vector %d (field %d): launcher %d (rc %d), tool %d", i, k_lwj_headvec[i].field, ok, rc,
                k_lwj_headvec[i].ok);
            break;
        }
        for (a = d2.detail; *a; a++)
            if ((unsigned char)*a < 0x20) WHY("head vector %d: control char in the detail", i);
    }
    /* (4) Kuerzen des Kommentars wie das Werkzeug (UTF-8-Grenze) */
    for (i = 0; i < (int)(sizeof k_lwj_ttvec / sizeof k_lwj_ttvec[0]); i++) {
        memset(&d, 0, sizeof d);
        strcpy_s(d.name, sizeof d.name, "N");
        strcpy_s(d.credits, sizeof d.credits, k_lwj_ttvec[i].credits);
        n = lwj_table_text(&d, out, sizeof out);
        p = strchr(out, '\n');
        if (n <= 0 || !p || (size_t)(p - out) != strlen(k_lwj_ttvec[i].line) ||
            memcmp(out, k_lwj_ttvec[i].line, (size_t)(p - out)) != 0) {
            WHY("comment cut vector %d differs from the tool", i);
            break;
        }
    }
    /* (5) Fehlerdetail ohne Steuerzeichen (Waffenname aus der Datei) */
    p = strstr(k_lwj_fix_json, "\"270-ri\"");
    if (p) {
        const size_t at = (size_t)(p - k_lwj_fix_json);
        memcpy(js, k_lwj_fix_json, at);
        strcpy_s(js + at, sizeof js - at, "\"x\\u001b[31my\"");
        strcat_s(js, sizeof js, p + 8);
        rc = lwj_parse(js, strlen(js), &d2);
        if (rc != LWJ_E_SET || !strstr(d2.detail, "x?[31my")) WHY("detail sanitised: rc %d (%s)", rc, d2.detail);
    } else {
        WHY("detail: anchor");
    }
    (void)nt;
    if (!why[0]) {
        char ok[700];
        _snprintf_s(ok, sizeof ok, _TRUNCATE,
                    "74ac W892 review fixes: 500-byte credits with an embedded set line -> table form holds exactly "
                    "the previewed sets (lines < 200 bytes); line > 255 bytes / NUL refused as a whole (shared "
                    "lwp_read_line, client + launcher); head characters C1/bidi/U+2028/zero width equal to the tool "
                    "(%d vectors, %d accepted); comment cut equal to the tool; no control chars in error details",
                    (int)(sizeof k_lwj_headvec / sizeof k_lwj_headvec[0]), nacc);
        GT_OK(ok);
    } else {
        GT_FAIL("74ac W892 review fixes", "%s", why);
    }
}

/* ------------------------------------------------------------------ d Attrappe GameBanana */
typedef struct {
    char zip_lo[1200], zip_cx[1200], md5_lo[33], md5_cx[33];
    long long sz_lo, sz_cx, sz_fake_lo; /* sz_fake_lo > 0: Groesse laut Attrappe (Nachtrag 1: Download-Grenze) */
    int no_ctrl_cat, dl_hits, search_hits;
} w892_fx_t;
static w892_fx_t g_w892;

static int w892_send(lgb_sink_fn sink, void *sctx, const char *body)
{
    return sink(sctx, body, strlen(body)) ? LGB_OK : LGB_E_IO;
}

static int w892_sendf(lgb_sink_fn sink, void *sctx, const char *path)
{
    static char buf[200000];
    FILE *f = NULL;
    size_t n;
    if (u8_fopen_s(&f, path, "rb") != 0 || !f) return LGB_E_NET;
    n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    return sink(sctx, buf, n) ? LGB_OK : LGB_E_IO;
}

static int w892_tr(void *tctx, const char *url, int head, lgb_resp_t *r, lgb_sink_fn sink, void *sctx,
                   volatile LONG *cancel)
{
    static char j[4000];
    (void)tctx;
    (void)cancel;
    r->status = 200;
    if (head || !sink) return LGB_OK;
    /* Nachtrag 2: wie die echte Seite 26692 - Mod/Categories nur "Other/Misc", die Art steht in den Eintraegen */
    if (strstr(url, "/Util/Search/Results")) g_w892.search_hits++;
    if (strstr(url, "/Mod/Categories?")) return w892_send(sink, sctx, "[{\"_idRow\":45570,\"_sName\":\"Other/Misc\"}]");
    if (strstr(url, "/Mod/Index?_nPage=1&_nPerpage=50&_aFilters%5BGeneric_Game%5D=26692&")) {
        _snprintf_s(j, sizeof j, _TRUNCATE,
                    "{\"_aMetadata\":{\"_nRecordCount\":%d,\"_bIsComplete\":true,\"_nPerpage\":50},\"_aRecords\":[%s"
                    "{\"_idRow\":9201,\"_sModelName\":\"Mod\",\"_sName\":\"LoC Community Default Loadouts\","
                    "\"_tsDateAdded\":1765700000,\"_aSubmitter\":{\"_sName\":\"Tester\"},\"_aRootCategory\":{\"_sName\":"
                    "\"Loadouts\",\"_sProfileUrl\":\"https:\\/\\/gamebanana.com\\/mods\\/cats\\/5001\"},\"_sVersion\":"
                    "\"1.0\",\"_nLikeCount\":12,\"_nViewCount\":340},{\"_idRow\":9203,\"_sModelName\":\"Mod\","
                    "\"_sName\":\"LoC High Resolution Pilots\",\"_nViewCount\":41,"
                    "\"_aSubmitter\":{\"_sName\":\"Tester\"},\"_aRootCategory\":{\"_sName\":\"Texture Pack\","
                    "\"_sProfileUrl\":\"https:\\/\\/gamebanana.com\\/mods\\/cats\\/5003\"}}]}",
                    g_w892.no_ctrl_cat ? 2 : 3,
                    g_w892.no_ctrl_cat ? "" : "{\"_idRow\":9202,\"_sModelName\":\"Mod\",\"_sName\":\"Swapped Mouse "
                    "Buttons\",\"_tsDateAdded\":1765700000,\"_nLikeCount\":3,\"_nViewCount\":95,\"_aSubmitter\":"
                    "{\"_sName\":\"Tester\"},\"_aRootCategory\":"
                    "{\"_sName\":\"Controls\",\"_sProfileUrl\":\"https:\\/\\/gamebanana.com\\/mods\\/cats\\/5002\"}},");
        return w892_send(sink, sctx, j);
    }
    if (strstr(url, "/Mod/9201/ProfilePage") || strstr(url, "/Mod/9202/ProfilePage")) {
        const int lo = strstr(url, "9201") != NULL;
        _snprintf_s(j, sizeof j, _TRUNCATE,
                    "{\"_idRow\":%d,\"_sName\":\"%s\",\"_sText\":\"Fixture (W892 selftest).\",\"_aFiles\":[{\"_idRow\":%d,"
                    "\"_sFile\":\"%s\",\"_nFilesize\":%lld,\"_tsDateAdded\":1765700000,\"_sMd5Checksum\":\"%s\","
                    "\"_sAnalysisState\":\"done\",\"_sAnalysisResult\":\"ok\",\"_sAvState\":\"done\",\"_sAvResult\":"
                    "\"clean\"}]}",
                    lo ? 9201 : 9202, lo ? "LoC Community Default Loadouts" : "Swapped Mouse Buttons", lo ? 8201 : 8202,
                    lo ? "LoC_Community_Default_Loadouts_1.0.zip" : "Steelbound_Controls_Swapped_Mouse_Buttons_1.0.zip",
                    lo ? (g_w892.sz_fake_lo > 0 ? g_w892.sz_fake_lo : g_w892.sz_lo) : g_w892.sz_cx,
                    lo ? g_w892.md5_lo : g_w892.md5_cx);
        return w892_send(sink, sctx, j);
    }
    if (strncmp(url, "https://gamebanana.com/dl/", 26) == 0) g_w892.dl_hits++;
    if (strcmp(url, "https://gamebanana.com/dl/8201") == 0) return w892_sendf(sink, sctx, g_w892.zip_lo);
    if (strcmp(url, "https://gamebanana.com/dl/8202") == 0) return w892_sendf(sink, sctx, g_w892.zip_cx);
    r->status = 404;
    return LGB_OK;
}

static long long w892_fsize(const char *p)
{
    FILE *f = NULL;
    long long n = -1;
    if (u8_fopen_s(&f, p, "rb") == 0 && f) {
        _fseeki64(f, 0, SEEK_END);
        n = _ftelli64(f);
        fclose(f);
    }
    return n;
}

/* ------------------------------------------------------------------ Umgebung b-d */
typedef struct {
    wchar_t root[1100], hdd[1200], pilot[1300], fjson[1300], fpart[1300], fbad[1300], fexp[1300], fexp2[1300],
        fctrl[1300], table[1300];
    char lcfg[1200], ucfg[1200], root8[1200], cdir[1200], keepdir[1024], packs[1200], senv[1100];
    int had_env;
} w892_env_t;
static w892_env_t E;

/* Teilkonfiguration (zwei Saetze, anders als der Standard) */
static const char kPart[] = "{\n  \"format\": \"steelbound-loadout\", \"version\": 1, \"game\": \"loc\",\n"
                            "  \"name\": \"W892 test set\", \"author\": \"Selftest\", \"extra\": 1,\n"
                            "  \"sets\": [\n"
                            "    {\"vt\": \"vitzh\", \"type\": \"a\", \"main\": [\"4A-rec\", null, null], \"sub\": "
                            "[\"GND\", null, null], \"tank\": \"subtank2\"},\n"
                            "    {\"vt\": \"Juggernaut\", \"type\": \"C\", \"main\": [\"355-sb\", null, null], \"sub\": "
                            "[\"DP-mis\", \"Rail-G\", null], \"tank\": \"subtank1\", \"vt_id\": 3, \"sub_id\": [0, 26, null]}\n"
                            "  ]\n}\n";

static int w892_env_up(void)
{
    char tmp8[1024];
    wchar_t tmp[1024], p[1300];
    size_t i;
    FILE *f = NULL;
    static uint8_t pil[LWPF_SIZE];
    u8_GetTempPath(tmp8, sizeof tmp8);
    u8_to_w(tmp8, tmp, 1024);
    i = wcslen(tmp);
    if (i && (tmp[i - 1] == L'\\' || tmp[i - 1] == L'/')) tmp[i - 1] = 0;
    _snwprintf_s(E.root, 1100, _TRUNCATE, L"%s\\sb_w892_gui_%lu", tmp, GetCurrentProcessId());
    w892_rm(E.root);
    CreateDirectoryW(E.root, NULL);
    w_to_u8(E.root, E.root8, (int)sizeof E.root8);
    _snwprintf_s(E.table, 1300, _TRUNCATE, L"%s\\loc_loadouts_community.txt", E.root);
    if (!w892_put(E.table, k_lwj_table, strlen(k_lwj_table))) return 0;
    wcscpy_s(g_wpl_test_table, 600, E.table);
    _snwprintf_s(g_wpl_test_hdd, 600, _TRUNCATE, L"%s\\hdd_LOC", E.root);
    _snwprintf_s(g_wpx_test_dir, 600, _TRUNCATE, L"%s\\loadouts", E.root);
    wcscpy_s(E.hdd, 1200, g_wpl_test_hdd);
    _snwprintf_s(p, 1300, _TRUNCATE, L"%s\\TDATA", E.hdd);
    CreateDirectoryW(E.hdd, NULL);
    CreateDirectoryW(p, NULL);
    wcscat_s(p, 1300, L"\\43430009");
    CreateDirectoryW(p, NULL);
    wcscat_s(p, 1300, L"\\SYSTEMLINK");
    CreateDirectoryW(p, NULL);
    _snwprintf_s(E.pilot, 1300, _TRUNCATE, L"%s\\LINKUSER", p);
    w892_pilot(pil, 3);
    if (!w892_put(E.pilot, pil, LWPF_SIZE)) return 0;
    _snwprintf_s(E.fjson, 1300, _TRUNCATE, L"%s\\community_default.sbloadout.json", E.root);
    _snwprintf_s(E.fpart, 1300, _TRUNCATE, L"%s\\part.sbloadout.json", E.root);
    _snwprintf_s(E.fbad, 1300, _TRUNCATE, L"%s\\bad.sbloadout.json", E.root);
    _snwprintf_s(E.fexp, 1300, _TRUNCATE, L"%s\\export_active.sbloadout.json", E.root);
    _snwprintf_s(E.fexp2, 1300, _TRUNCATE, L"%s\\export_pilot.sbloadout.json", E.root);
    _snwprintf_s(E.fctrl, 1300, _TRUNCATE, L"%s\\swapped_mouse_buttons.sbcontrols", E.root);
    w892_put(E.fjson, k_lwj_fix_json, strlen(k_lwj_fix_json));
    w892_put(E.fpart, kPart, sizeof kPart - 1);
    w892_put(E.fbad, k_lwj_fix_json, strlen(k_lwj_fix_json) / 2);
    w892_put(E.fctrl, k_lwj_fix_ctrl, strlen(k_lwj_fix_ctrl));
    _snprintf_s(E.ucfg, sizeof E.ucfg, _TRUNCATE, "%s\\user.cfg", E.root8);
    if (u8_fopen_s(&f, E.ucfg, "wb") == 0 && f) {
        fputs("# w892\r\n", f);
        fclose(f);
    }
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, E.ucfg);
    game_cfg_path(LGAME_LOC, E.lcfg, sizeof E.lcfg);
    if (u8_fopen_s(&f, E.lcfg, "wb") == 0 && f) {
        fputs("loc_widescreen=1\r\n", f);
        fclose(f);
    }
    g_wpl_test_running = 0;
    g_wpl_confirm_auto = 1;
    loctab_set_game(LGAME_LOC);
    wpl_load();
    return 1;
}

static void w892_env_down(void)
{
    g_wpl_test_running = g_wpl_confirm_auto = -1;
    g_wpx_test_src = -1;
    g_wpx_test_sel_on = 0;
    g_wpl_test_table[0] = g_wpl_test_hdd[0] = 0;
    g_wpx_test_dir[0] = g_wpx_test_open[0] = g_wpx_test_save[0] = 0;
    g_cx_confirm_auto = -1;
    g_ucfg_test[0] = '\0';
    u8_DeleteFile(E.lcfg);
    w892_rm(E.root);
}

/* ------------------------------------------------------------------ b Karte */
static void w892_card(int *pass, int *fail)
{
    static uint8_t p0[LWPF_SIZE], cur[LWPF_SIZE + 16], after[LWPF_SIZE];
    static lwj_doc_t d;
    static lwp_entry re[LWJ_MAXSETS];
    char why[400] = "", t[1400], buf[8192], q[4000];
    wchar_t act[1300];
    int n, b, k, nm = 0;
    static const int kIds[] = { ID_LOC_WPIMPORT, ID_LOC_WPEXPORT, ID_LOC_WPCOMM, ID_LOC_WPDEFAULT, ID_LOC_WPPACK,
                                ID_LOC_WPLIB };
    /* W897: die Karte "VT configuration" ist im Hangar aufgegangen - keine eigenen Knoepfe mehr auf LoC > Tools, die
     * Wege bleiben als Befehle (Hangar, Mods > Library, diese Faelle) */
    for (k = 0; k < 6; k++)
        if (ui_find(kIds[k])) WHY("button %d still on LoC > Tools", k);
    if (!ui_visible_on(ui_find(ID_LOC_HANGAR), P_TOOLS)) WHY("Hangar card on LoC > Tools");
    wpl_sync_ui();
    if (!strstr(wpl_card_text(t, sizeof t), "Community Default Loadouts") || !strstr(t, "93")) /* W895: Bogen v2 */
        WHY("active configuration: community (%.80s)", t);
    if (wpl_avail(ID_LOC_WPDEFAULT)) WHY("default unavailable while community is active");
    w892_get(E.pilot, p0, LWPF_SIZE);
    /* Import: Vorschau, "nein" -> nichts */
    if (lwj_read_file(E.fpart, &d) != LWJ_OK) WHY("part file: %s", d.detail);
    wpx_preview_text(&d, q, sizeof q);
    if (!strstr(q, "W892 test set") || !strstr(q, "Selftest") || !strstr(q, "91") || !strstr(q, "Community Default"))
        WHY("preview text (%.120s)", q);
    wcscpy_s(g_wpx_test_open, 600, E.fpart);
    g_wpl_confirm_auto = 0;
    on_command(ID_LOC_WPIMPORT, BN_CLICKED);
    w892_get(E.pilot, cur, LWPF_SIZE);
    if (memcmp(cur, p0, LWPF_SIZE) != 0 || wpx_table_path(act, 1300)) WHY("answer no: nothing changed");
    /* "ja": Piloten (nur die zwei Saetze), aktive Konfiguration, user_loc.cfg */
    g_wpl_confirm_auto = 1;
    on_command(ID_LOC_WPIMPORT, BN_CLICKED);
    w892_get(E.pilot, after, LWPF_SIZE);
    n = lwpf_read(after, re, LWJ_MAXSETS, &b);
    if (memcmp(after, p0, LWPF_SIZE) == 0 || !w892_same_sets(d.e, d.n, re, n)) WHY("import: pilot written (%d)", n);
    gt_read(E.lcfg, buf, sizeof buf);
    if (!strstr(buf, "loc_wpreset_file=") || !strstr(buf, "active.txt") || !strstr(buf, "loc_widescreen=1"))
        WHY("import: loc_wpreset_file in user_loc.cfg");
    if (!wpx_table_path(act, 1300) || !strstr(wpl_card_text(t, sizeof t), "W892 test set") || !strstr(t, "Selftest"))
        WHY("import: card shows the active file (%.80s)", t);
    if (!wpl_avail(ID_LOC_WPDEFAULT) || !wpl_avail(ID_LOC_WPUNDO)) WHY("default/undo available");
    { /* Nachtrag 2: aktive Konfiguration = Community plus die zwei Saetze der Datei */
        static lwp_entry ae[LWJ_MAXSETS], ce[LWJ_MAXSETS], me[LWJ_MAXSETS];
        int bad2, nc = lwpl_table_load(E.table, ce, LWJ_MAXSETS, &bad2);
        nm = lwj_merge(ce, nc, d.e, d.n, me, LWJ_MAXSETS, NULL);
        n = lwpl_table_load(act, ae, LWJ_MAXSETS, &bad2);
        if (n != nm || nm < 91 || bad2 || !w892_same_sets(d.e, d.n, ae, n) || !w892_same_sets(me, nm, ae, n))
            WHY("active.txt (client format): %d sets, expected %d", n, nm);
    }
    /* Export: aktiv + Pilot; Rundweg Export -> Import = gleiche Bewaffnung (keine Aenderung) */
    g_wpx_test_src = 0;
    wcscpy_s(g_wpx_test_save, 600, E.fexp);
    on_command(ID_LOC_WPEXPORT, BN_CLICKED);
    {
        static lwj_doc_t x;
        if (lwj_read_file(E.fexp, &x) != LWJ_OK || x.n != nm || !strstr(x.name, "W892 test set") ||
            !w892_same_sets(d.e, d.n, x.e, x.n))
            WHY("export active (%s)", x.detail);
        g_wpx_test_src = 1;
        wcscpy_s(g_wpx_test_save, 600, E.fexp2);
        on_command(ID_LOC_WPEXPORT, BN_CLICKED);
        if (lwj_read_file(E.fexp2, &x) != LWJ_OK || !w892_same_sets(d.e, d.n, x.e, x.n)) WHY("export pilot (%s)", x.detail);
        wcscpy_s(g_wpx_test_open, 600, E.fexp2);
        on_command(ID_LOC_WPIMPORT, BN_CLICKED); /* eigener Export zurueck: Bewaffnung gleich */
        w892_get(E.pilot, cur, LWPF_SIZE);
        if (memcmp(cur, after, LWPF_SIZE) != 0) WHY("export -> import changed the pilot");
        if (!strstr(wpl_card_text(t, sizeof t), LT("gui.wpx_exp_name"))) WHY("pilot export is now active");
    }
    /* Undo 1 (Nachtrag 1: der Rundweg schrieb keinen Piloten, legte aber eine Sicherung fuer die aktive Konfiguration
     * an): Pilot unveraendert, vorher aktive Teilkonfiguration wieder aktiv. Undo 2 (erster Import): Pilot bitgleich,
     * Community wieder aktiv. */
    on_command(ID_LOC_WPUNDO, BN_CLICKED);
    w892_get(E.pilot, cur, LWPF_SIZE);
    if (memcmp(cur, after, LWPF_SIZE) != 0 || !wpx_table_path(act, 1300) ||
        !strstr(wpl_card_text(t, sizeof t), "W892 test set"))
        WHY("undo 1: previous import active again (%.80s)", t);
    on_command(ID_LOC_WPUNDO, BN_CLICKED);
    w892_get(E.pilot, cur, LWPF_SIZE);
    if (memcmp(cur, p0, LWPF_SIZE) != 0) WHY("undo: pilot bit-identical");
    if (wpx_table_path(act, 1300)) WHY("undo: community active again");
    /* kaputte Datei: nichts */
    wcscpy_s(g_wpx_test_open, 600, E.fbad);
    on_command(ID_LOC_WPIMPORT, BN_CLICKED);
    w892_get(E.pilot, cur, LWPF_SIZE);
    if (memcmp(cur, p0, LWPF_SIZE) != 0 || wpx_table_path(act, 1300)) WHY("broken file: nothing changed");
    /* veroeffentlichte Datei importieren (unveraendert), dann Default */
    wcscpy_s(g_wpx_test_open, 600, E.fjson);
    on_command(ID_LOC_WPIMPORT, BN_CLICKED);
    if (!wpx_table_path(act, 1300) || !strstr(wpl_card_text(t, sizeof t), "Zeerust_")) WHY("published file imported");
    on_command(ID_LOC_WPDEFAULT, BN_CLICKED);
    if (wpx_table_path(act, 1300) || wpl_avail(ID_LOC_WPDEFAULT)) WHY("default: community active");
    gt_read(E.lcfg, buf, sizeof buf);
    if (!strstr(buf, "loc_wpreset_file=\r") && !strstr(buf, "loc_wpreset_file=\n")) WHY("default: key empty");
    if (!why[0]) {
        GT_OK("74ac W892 VT configuration (W897: card replaced by the Hangar, the commands stay): Import/Export/Community/"
              "Default, preview (name, author, "
              "differences, sets not in the file), 'no' -> nothing, 'yes' -> pilots + active table (client format, "
              "loc_wpreset_file), export active + pilot, export -> import = same weapons, Undo restores pilots and the "
              "previous active configuration, broken file refused, published file imports unchanged, Community default");
    } else {
        GT_FAIL("74ac W892 card", "%s", why);
    }
}

/* ------------------------------------------------------------------ c Steuerung */
/* Nachtrag 1: Import ohne geaenderte Pilotdatei (kein Pilot) -> Sicherung nur mit Manifest, Undo holt die vorher
 * aktive Konfiguration (Community) zurueck; active.txt atomar (keine .w892tmp-Reste). */
static void w892_n1_undo(int *pass, int *fail)
{
    static lwj_doc_t d;
    char why[400] = "", msg[1500];
    wchar_t act[1300], keep[1300], bk[MAX_PATH + 100], p[1400];
    int rc;
    _snwprintf_s(keep, 1300, _TRUNCATE, L"%s.keep", E.pilot);
    if (wpx_table_path(act, 1300)) WHY("precondition: community active");
    if (!MoveFileExW(E.pilot, keep, MOVEFILE_REPLACE_EXISTING)) WHY("move pilot away");
    if (lwj_read_file(E.fpart, &d) != LWJ_OK) WHY("part file: %s", d.detail);
    rc = wpx_apply_doc(&d, 1, msg, sizeof msg);
    if (rc != 0 || !wpx_table_path(act, 1300)) WHY("import without pilot: rc %d (%s)", rc, msg);
    _snwprintf_s(p, 1400, _TRUNCATE, L"%s.w892tmp", act);
    if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) WHY("temp file left next to active.txt");
    if (!lwpl_undo_find(E.hdd, bk, MAX_PATH + 100)) WHY("no backup -> undo would be off");
    wpl_sync_ui();
    if (!wpl_avail(ID_LOC_WPUNDO)) WHY("undo unavailable after import without pilot change");
    on_command(ID_LOC_WPUNDO, BN_CLICKED);
    if (wpx_table_path(act, 1300)) WHY("undo: community active again (%s)", g_status);
    {
        wchar_t bk2[MAX_PATH + 100] = L"";
        if (lwpl_undo_find(E.hdd, bk2, MAX_PATH + 100) && wcscmp(bk2, bk) == 0) WHY("undo: manifest-only backup still open");
    }
    MoveFileExW(keep, E.pilot, MOVEFILE_REPLACE_EXISTING);
    if (!why[0]) {
        GT_OK("74ac W892 undo after import without pilot change: backup with manifest only, Undo restores the "
              "previously active configuration (community); active.txt written atomically");
    } else {
        GT_FAIL("74ac W892 undo without pilot change", "%s", why);
    }
}

static void w892_controls(int *pass, int *fail)
{
    static launcher_settings_t keep;
    char why[400] = "", f8[1300], pp[1300];
    uictl_t *im = ui_find(ID_CTRL_IMPORT), *ex = ui_find(ID_CTRL_EXPORT), *cm = ui_find(ID_CTRL_COMM);
    if (!im || !ex || !cm || !ui_visible_on(cm, P_CTRL) || im->x + im->w > ex->x) WHY("controls card buttons");
    keep = g_s;
    strcpy_s(E.keepdir, sizeof E.keepdir, g_client_dir);
    _snprintf_s(E.cdir, sizeof E.cdir, _TRUNCATE, "%s\\client", E.root8);
    CreateDirectoryA(E.cdir, NULL);
    strcpy_s(g_client_dir, sizeof g_client_dir, E.cdir);
    w_to_u8(E.fctrl, f8, (int)sizeof f8);
    g_cx_confirm_auto = 0;
    if (ctrl_import_path(f8) == 0) WHY("answer no: imported");
    g_cx_confirm_auto = 1;
    if (ctrl_import_path(f8) != 0) WHY("published .sbcontrols not imported: %s", g_status);
    _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles\\user_swapped_mouse.ini", E.cdir);
    if (u8_GetFileAttributes(pp) == INVALID_FILE_ATTRIBUTES) WHY("profile user_swapped_mouse.ini missing");
    strcpy_s(g_client_dir, sizeof g_client_dir, E.keepdir);
    g_s = keep;
    ui_from_settings(&g_s);
    if (!why[0]) {
        GT_OK("74ac W892 controls: Import... Export... in the card title, Community... in the button row; published "
              "swapped_mouse_buttons.sbcontrols imports as new layout user_swapped_mouse ('no' -> nothing)");
    } else {
        GT_FAIL("74ac W892 controls", "%s", why);
    }
}

/* ------------------------------------------------------------------ d GameBanana */
/* Downloads der Attrappe: Zip mit genau einer Datei + README (wie die veroeffentlichten Zips) */
static void w892_fx_zips(void)
{
    static const char readme[] = "Fixture for the W892 selftest. used with permission.";
    const char *names[2], *data[2];
    size_t len[2];
    _snprintf_s(g_w892.zip_lo, sizeof g_w892.zip_lo, _TRUNCATE, "%s\\lo.zip", E.root8);
    _snprintf_s(g_w892.zip_cx, sizeof g_w892.zip_cx, _TRUNCATE, "%s\\cx.zip", E.root8);
    names[0] = "community_default.sbloadout.json", data[0] = k_lwj_fix_json, len[0] = strlen(k_lwj_fix_json);
    names[1] = "README.txt", data[1] = readme, len[1] = strlen(readme);
    lgb_t_zip_files(g_w892.zip_lo, names, data, len, 2, 1);
    names[0] = "swapped_mouse_buttons.sbcontrols", data[0] = k_lwj_fix_ctrl, len[0] = strlen(k_lwj_fix_ctrl);
    lgb_t_zip_files(g_w892.zip_cx, names, data, len, 2, 0);
    lgb_md5_file(g_w892.zip_lo, g_w892.md5_lo);
    lgb_md5_file(g_w892.zip_cx, g_w892.md5_cx);
    g_w892.sz_lo = w892_fsize(g_w892.zip_lo);
    g_w892.sz_cx = w892_fsize(g_w892.zip_cx);
}

/* Nachtrag 1: lo.zip neu mit Datei + README + nnotes weiteren .txt (erlaubte Begleitdateien) - Eintragsgrenze */
static void w892_fx_lo_notes(int nnotes)
{
    static char nm[40][24];
    static const char note[] = "note";
    const char *names[40], *data[40];
    size_t len[40];
    int i, n = 0;
    names[n] = "community_default.sbloadout.json", data[n] = k_lwj_fix_json, len[n++] = strlen(k_lwj_fix_json);
    names[n] = "README.txt", data[n] = note, len[n++] = sizeof note - 1;
    for (i = 0; i < nnotes && n < 40; i++) {
        _snprintf_s(nm[i], sizeof nm[i], _TRUNCATE, "note%02d.txt", i);
        names[n] = nm[i], data[n] = note, len[n++] = sizeof note - 1;
    }
    lgb_t_zip_files(g_w892.zip_lo, names, data, len, n, 0);
    lgb_md5_file(g_w892.zip_lo, g_w892.md5_lo);
    g_w892.sz_lo = w892_fsize(g_w892.zip_lo);
}

/* W894: Library-Eintrag des VT-Downloads der Attrappe (Mod 9201, Datei 8201) */
static int w892_lib_vt(int remove)
{
    char root[1100], id[40];
    int have;
    mlib_root(root, sizeof root);
    have = lml_find_gb(root, LML_K_VTCONFIG, 9201, 8201, id, sizeof id);
    if (have && remove) {
        lml_remove(root, LML_K_VTCONFIG, id);
        mlib_refresh();
    }
    return have;
}

/* Nachtrag 1: Austausch-Download eng begrenzt (4 MB vor dem Download, 32 Zip-Eintraege). 1 = ok. W894: ein Download
 * landet in der Library (nicht angewendet) - geprueft wird der Library-Eintrag. */
static int w892_gb_limits(char *why, size_t wcap)
{
    wchar_t act[1300];
    char z[1300];
    int gs, nl, sel, nf, inst, hits;
    on_command(ID_LOC_WPCOMM, BN_CLICKED);
    w892_lib_vt(1);
    /* (1) Datei laut GameBanana > 4 MB: abgelehnt, ohne dass ein Byte geladen wird */
    g_w892.sz_fake_lo = LGB_SHARE_MAX_DL + 1;
    on_command(ID_GB_REFRESH, BN_CLICKED); /* Detailseite neu (Groesse/MD5 der Attrappe geaendert) */
    gbc_test_select(0);
    gbc_test_state(&gs, &nl, &sel, &nf, &inst);
    hits = g_w892.dl_hits;
    on_command(ID_GB_INSTALL, BN_CLICKED);
    if (nf != 1 || g_w892.dl_hits != hits || w892_lib_vt(0))
        return _snprintf_s(why, wcap, _TRUNCATE, "4 MB limit: files %d, downloads %d->%d, library %d (%s)", nf, hits,
                           g_w892.dl_hits, w892_lib_vt(0), g_status), 0;
    g_w892.sz_fake_lo = 0;
    /* (2) 33 Eintraege (Datei + README + 31 .txt): abgelehnt; (3) 32 Eintraege: angenommen */
    w892_fx_lo_notes(31);
    on_command(ID_GB_REFRESH, BN_CLICKED);
    gbc_test_select(0);
    on_command(ID_GB_INSTALL, BN_CLICKED);
    _snprintf_s(z, sizeof z, _TRUNCATE, "%s\\gamebanana\\tmp\\candidate.sbloadout.json", E.packs);
    if (w892_lib_vt(0) || u8_GetFileAttributes(z) != INVALID_FILE_ATTRIBUTES)
        return _snprintf_s(why, wcap, _TRUNCATE, "33 zip entries accepted (%s)", g_status), 0;
    w892_fx_lo_notes(30);
    on_command(ID_GB_REFRESH, BN_CLICKED);
    gbc_test_select(0);
    on_command(ID_GB_INSTALL, BN_CLICKED);
    if (!w892_lib_vt(0) || wpx_table_path(act, 1300))
        return _snprintf_s(why, wcap, _TRUNCATE, "32 zip entries: library %d, applied %d (%s)", w892_lib_vt(0),
                           wpx_table_path(act, 1300), g_status), 0;
    w892_lib_vt(1);
    w892_fx_zips();
    on_command(ID_GB_REFRESH, BN_CLICKED);
    return 1;
}

static void w892_gb(int *pass, int *fail)
{
    static uint8_t p0[LWPF_SIZE], cur[LWPF_SIZE];
    char why[400] = "", z[1300];
    int gs, nl, sel, nf, inst, nocat, cat, kind;
    wchar_t act[1300];
    const int keep_page = g_page, keep_sync = g_gbc_sync;
    const lr_env_t *keep_fix = g_env_fix;
    w892_fx_zips();
    g_w892.no_ctrl_cat = 1;
    E.had_env = u8_GetEnv("SB_PACKS_DIR", E.senv, sizeof E.senv) > 0;
    _snprintf_s(E.packs, sizeof E.packs, _TRUNCATE, "%s\\packs", E.root8);
    CreateDirectoryA(E.packs, NULL);
    gt_setenv("SB_PACKS_DIR", E.packs);
    packs_refresh(1);
    g_env_fix = NULL;
    g_gbc_sync = 1;
    gbc_test_transport(w892_tr, NULL);
    gbc_test_reset();
    /* Karte VT configuration > Community...: Art VT configurations, Kategorie Loadouts gefunden, Liste */
    on_command(ID_LOC_WPCOMM, BN_CLICKED);
    gbc_test_state(&gs, &nl, &sel, &nf, &inst);
    kind = gbc_test_kind(&nocat, &cat);
    if (g_page != P_MODS || g_mod_tab != 0 || kind != LGB_KIND_LOADOUT || cat != LGB_GAME_LOC || nocat || nl != 1 ||
        g_w892.search_hits)
        WHY("VT Mod manager...: page %d tab %d kind %d game %d nocat %d list %d search %d", g_page, g_mod_tab, kind, cat,
            nocat, nl, g_w892.search_hits);
    w892_pilot(p0, 5); /* frischer Testpilot (nach Teil b hat er schon die Community-Saetze) */
    if (!w892_put(E.pilot, p0, LWPF_SIZE)) WHY("fresh pilot");
    gbc_test_select(0);
    gbc_test_state(&gs, &nl, &sel, &nf, &inst);
    if (nf != 1) WHY("detail: %d files", nf);
    g_wpl_confirm_auto = 1;
    on_command(ID_GB_INSTALL, BN_CLICKED);
    w892_get(E.pilot, cur, LWPF_SIZE);
    /* W894: Download -> Library, NICHT angewendet (Pilot und aktive Konfiguration unveraendert) */
    if (wpx_table_path(act, 1300) || memcmp(cur, p0, LWPF_SIZE) != 0 || !w892_lib_vt(0))
        WHY("download -> library only: applied %d, pilot changed %d, library %d (%s)", wpx_table_path(act, 1300),
            memcmp(cur, p0, LWPF_SIZE) != 0, w892_lib_vt(0), g_status);
    _snprintf_s(z, sizeof z, _TRUNCATE, "%s\\gamebanana\\tmp\\candidate.sbloadout.json", E.packs);
    if (u8_GetFileAttributes(z) != INVALID_FILE_ATTRIBUTES) WHY("candidate left behind");
    /* W894: Apply from library... -> derselbe Auswahl-Dialog wie der Import (alle Saetze), Pilot + aktive Konfiguration */
    g_mlib_test_pick = 0;
    on_command(ID_LOC_WPLIB, BN_CLICKED);
    g_mlib_test_pick = -1;
    w892_get(E.pilot, cur, LWPF_SIZE);
    if (!wpx_table_path(act, 1300) || memcmp(cur, p0, LWPF_SIZE) == 0) WHY("apply from library: %s", g_status);
    on_command(ID_LOC_WPUNDO, BN_CLICKED);
    w892_get(E.pilot, cur, LWPF_SIZE);
    if (wpx_table_path(act, 1300) || memcmp(cur, p0, LWPF_SIZE) != 0) WHY("apply from library: undo");
    w892_lib_vt(1);
    /* W892 Nachtrag 3: Download fertig, waehrend ein Austausch-Dialog offen ist -> kein zweiter Dialog, nichts
     * angewendet; Datei wartet und wird nach dem Schliessen angeboten; ein zweiter Download wird verworfen; ein
     * direkter Import waehrend des Dialogs wird abgelehnt. W894: "angeboten" = in die Library (nicht angewendet). */
    if (!why[0]) {
        uint8_t *p1 = (uint8_t *)malloc(LWPF_SIZE);
        wchar_t wz[1300];
        if (!p1) WHY("oom");
        else {
            w892_get(E.pilot, p1, LWPF_SIZE);
            share_enter();
            gbc_test_select(0);
            on_command(ID_GB_INSTALL, BN_CLICKED);
            w892_get(E.pilot, cur, LWPF_SIZE);
            if (memcmp(cur, p1, LWPF_SIZE) != 0) WHY("N3: applied while a dialog was open");
            if (!gbc_share_pending() || !strstr(g_status, LT("gui.gb_share_later"))) WHY("N3: not deferred: %s", g_status);
            gbc_test_select(0);
            on_command(ID_GB_INSTALL, BN_CLICKED);
            if (!gbc_share_pending() || !strstr(g_status, LT("gui.gb_share_busy"))) WHY("N3: second not refused: %s", g_status);
            _snprintf_s(z, sizeof z, _TRUNCATE, "%s\\gamebanana\\tmp\\candidate.sbloadout.json", E.packs);
            if (u8_GetFileAttributes(z) != INVALID_FILE_ATTRIBUTES) WHY("N3: second candidate left behind");
            u8_to_w(z, wz, 1300);
            if (wpx_import_file(wz) != 1 || !strstr(g_status, LT("gui.gb_share_busy"))) WHY("N3: nested import not refused");
            gbc_msg(2, 0); /* noch offen: weiter warten */
            if (!gbc_share_pending() || w892_lib_vt(0)) WHY("N3: offered while the dialog is still open");
            w892_get(E.pilot, cur, LWPF_SIZE);
            if (memcmp(cur, p1, LWPF_SIZE) != 0) WHY("N3: applied while still open");
            share_leave();
            gbc_msg(2, 0); /* was share_leave gepostet hat */
            w892_get(E.pilot, cur, LWPF_SIZE);
            if (gbc_share_pending() || !w892_lib_vt(0) || memcmp(cur, p1, LWPF_SIZE) != 0)
                WHY("N3: not stored after close (or applied): %s", g_status);
            if (g_share_busy != 0) WHY("N3: busy %d", g_share_busy);
            w892_lib_vt(1);
            free(p1);
        }
    }
    if (!why[0]) w892_gb_limits(why, sizeof why);
    /* Controls: Kategorie fehlt -> Hinweis, ohne Liste; nach Refresh mit Kategorie -> Import als Profil */
    loctab_set_game(LGAME_LOC);
    on_command(ID_CTRL_COMM, BN_CLICKED);
    gbc_test_state(&gs, &nl, &sel, &nf, &inst);
    kind = gbc_test_kind(&nocat, &cat);
    if (kind != LGB_KIND_CONTROLS || !nocat || nl != 0) WHY("controls without entries: kind %d nocat %d list %d", kind, nocat, nl);
    g_w892.no_ctrl_cat = 0;
    on_command(ID_GB_REFRESH, BN_CLICKED);
    gbc_test_state(&gs, &nl, &sel, &nf, &inst);
    kind = gbc_test_kind(&nocat, &cat);
    if (kind != LGB_KIND_CONTROLS || nocat || nl != 1) WHY("controls after refresh: nocat %d list %d", nocat, nl);
    { /* Texturpakete: nur der Eintrag "Texture Pack" (Controls/Loadouts nicht) */
        int kp = 0;
        gbc_open_kind(LGB_KIND_PACK);
        gbc_test_state(&gs, &nl, &sel, &nf, &inst);
        kp = gbc_test_kind(&nocat, &cat);
        if (kp != LGB_KIND_PACK || nl != 1) WHY("texture packs: kind %d list %d", kp, nl);
        on_command(ID_CTRL_COMM, BN_CLICKED);
    }
    {
        static launcher_settings_t keep;
        char pp[1300];
        keep = g_s;
        strcpy_s(E.keepdir, sizeof E.keepdir, g_client_dir);
        _snprintf_s(E.cdir, sizeof E.cdir, _TRUNCATE, "%s\\client2", E.root8);
        CreateDirectoryA(E.cdir, NULL);
        strcpy_s(g_client_dir, sizeof g_client_dir, E.cdir);
        g_cx_confirm_auto = 1;
        gbc_test_select(0);
        on_command(ID_GB_INSTALL, BN_CLICKED);
        _snprintf_s(pp, sizeof pp, _TRUNCATE, "%s\\profiles\\user_swapped_mouse.ini", E.cdir);
        if (u8_GetFileAttributes(pp) == INVALID_FILE_ATTRIBUTES) WHY("GameBanana controls not imported: %s", g_status);
        { /* W894: neues Profil, aber nicht gewaehlt (nicht angewendet) */
            char cur[64];
            ctrl_profile_from_ui(cur, sizeof cur);
            if (strcmp(cur, "user_swapped_mouse") == 0) WHY("downloaded layout was selected (W894: not applied)");
        }
        strcpy_s(g_client_dir, sizeof g_client_dir, E.keepdir);
        g_s = keep;
        ui_from_settings(&g_s);
    }
    gbc_test_transport(NULL, NULL);
    gbc_test_reset();
    g_gbc_sync = keep_sync;
    if (E.had_env) gt_setenv("SB_PACKS_DIR", E.senv);
    else SetEnvironmentVariableA("SB_PACKS_DIR", NULL);
    g_env_fix = keep_fix;
    g_mod_tab = 0;
    packs_refresh(1);
    show_page(keep_page);
    if (!why[0]) {
        GT_OK("74ac W892/W894 Mods > Browse: VT configuration > Mod manager... opens kind 'VT configurations' on built-in "
              "page 26692 (no game search), kind from the entries' category (Categories only 'Other/Misc'), download (zip "
              "with .sbloadout.json + README) -> library only (pilot + active unchanged), Apply from library... -> same "
              "selection/apply (pilot + active), undo; limits 4 MB (no download) and 32 zip entries (33 rejected, 32 ok); "
              "no Controls entries -> hint, after Refresh listed, Texture packs only 'Texture Pack', download -> new layout, "
              "not selected (mock, no network); N3: download while a share dialog is open -> deferred (nothing stored, no "
              "2nd dialog), 2nd download refused, nested import refused, stored after close (not applied)");
    } else {
        GT_FAIL("74ac W892 Mods > Browse", "%s", why);
    }
}

/* ------------------------------------------------------------------ e Nachtrag 2: Auswahl + Pack-Ersteller */
static int w892_set_eq(const lwp_entry *a, const lwp_entry *b)
{
    return a->vt == b->vt && a->type == b->type && !memcmp(a->w, b->w, 6) && a->tank == b->tank;
}

/* a Kern: Zusammenfuehren, Status, Auswahl, Feldregeln */
static void w892_n2_core(int *pass, int *fail)
{
    static lwp_entry base[4], add[3], out[8];
    static lwj_doc_t d, p;
    static unsigned char sel[LWJ_MAXSETS];
    char why[400] = "", big[1100];
    int n, i;
    static const struct {
        int f;
        const char *s;
        int ok;
    } kF[] = { { LWJ_F_NAME, "", 0 }, { LWJ_F_NAME, "   ", 0 }, { LWJ_F_NAME, "Desert \xC3\x84 set", 1 },
               { LWJ_F_NAME, "a\tb", 0 }, { LWJ_F_AUTHOR, "", 1 }, { LWJ_F_AUTHOR, "x\xE2\x80\xAEy", 0 },
               { LWJ_F_AUTHOR, "x\xC2\x85y", 0 }, { LWJ_F_DESC, "zero\xE2\x80\x8Bwidth", 0 },
               { LWJ_F_DESC, "iso\xE2\x81\xA6late", 0 }, { LWJ_F_CREDITS, "line\xE2\x80\xA8sep", 0 },
               { LWJ_F_CREDITS, "bad \xC3", 0 }, { LWJ_F_CREDITS, "used with permission", 1 } };
    for (i = 0; i < 4; i++) {
        memset(&base[i], 0xFF, sizeof base[i]);
        base[i].vt = (uint8_t)(2 + i / 2), base[i].type = (uint8_t)(i % 2), base[i].w[0] = (uint8_t)i, base[i].tank = 0;
    }
    add[0] = base[3], add[0].w[0] = 9;  /* ersetzt 3/B */
    add[1] = base[0], add[1].type = 2;  /* neu 2/C */
    add[2] = base[1];                   /* gleich 2/B */
    if (lwj_set_state(&add[0], base, 4) != LWJ_ST_CHANGED || lwj_set_state(&add[1], base, 4) != LWJ_ST_NEW ||
        lwj_set_state(&add[2], base, 4) != LWJ_ST_SAME)
        WHY("set state");
    n = lwj_merge(base, 4, add, 3, out, 8, NULL);
    if (n != 5 || !w892_set_eq(&out[2], &add[1]) || !w892_set_eq(&out[4], &add[0]) || !w892_set_eq(&out[0], &base[0]))
        WHY("merge: %d", n);
    for (i = 1; i < n; i++)
        if (out[i - 1].vt * 4 + out[i - 1].type >= out[i].vt * 4 + out[i].type) WHY("merge not sorted");
    if (lwj_merge(base, 4, add, 3, out, 4, NULL) != -1) WHY("merge over cap");
    add[2] = add[1];
    {
        lwp_entry dp;
        memset(&dp, 0, sizeof dp);
        if (lwj_merge(base, 4, add, 3, out, 8, &dp) != -2 || dp.vt != add[1].vt || dp.type != add[1].type)
            WHY("merge with duplicate set: which one");
    }
    if (lwj_read_file(E.fpart, &d) != LWJ_OK) WHY("part: %s", d.detail);
    memset(sel, 0, sizeof sel);
    sel[1] = 1;
    if (lwj_pick(&d, sel, &p) != 1 || !w892_set_eq(&p.e[0], &d.e[1]) || strcmp(p.name, d.name)) WHY("pick");
    memset(sel, 0, sizeof sel);
    if (lwj_pick(&d, sel, &p) != 0) WHY("pick none");
    /* Nachtrag 3: Auswahl an Ort und Stelle (out == src) */
    p = d;
    memset(sel, 0, sizeof sel);
    sel[1] = 1;
    if (lwj_pick(&p, sel, &p) != 1 || p.n != 1 || !w892_set_eq(&p.e[0], &d.e[1])) WHY("pick in place");
    /* Nachtrag 3: Fehlerdetail mit Waffenname aus der Datei nur ASCII (Bidi/UTF-8 -> '?', nie halbes Zeichen) */
    {
        static const char kBad[] = "{\"format\":\"steelbound-loadout\",\"version\":1,\"game\":\"loc\",\"name\":\"x\","
                                   "\"sets\":[{\"vt\":\"Vitzh\",\"type\":\"A\",\"main\":[\"\xE2\x80\xAE" "evil\xC3\xA9\","
                                   "null,null],\"sub\":[null,null,null],\"tank\":\"none\"}]}";
        static lwj_doc_t bd;
        int k2;
        if (lwj_parse(kBad, sizeof kBad - 1, &bd) == LWJ_OK || !bd.detail[0]) WHY("bad weapon name accepted");
        for (k2 = 0; bd.detail[k2]; k2++)
            if ((unsigned char)bd.detail[k2] < 0x20 || (unsigned char)bd.detail[k2] >= 0x7F) WHY("detail byte 0x%02X", (unsigned char)bd.detail[k2]);
        if (!strstr(bd.detail, "???evil??")) WHY("detail '%s'", bd.detail);
    }
    for (i = 0; i < (int)(sizeof kF / sizeof kF[0]); i++)
        if (lwj_head_ok(kF[i].f, kF[i].s) != kF[i].ok) WHY("field rule %d ('%s')", i, kF[i].s);
    memset(big, 'a', sizeof big);
    big[80] = 0;
    if (!lwj_head_ok(LWJ_F_NAME, big)) WHY("name 80 bytes");
    big[80] = 'a', big[81] = 0;
    if (lwj_head_ok(LWJ_F_NAME, big)) WHY("name 81 bytes");
    big[1000] = 0;
    memset(big, 'a', 1000);
    if (!lwj_head_ok(LWJ_F_DESC, big)) WHY("description 1000 bytes");
    big[1000] = 'a', big[1001] = 0;
    if (lwj_head_ok(LWJ_F_DESC, big)) WHY("description 1001 bytes");
    p = d;
    strcpy_s(p.author, sizeof p.author, "x\xE2\x80\xAEy");
    if (lwj_pack_check(&p) == LWJ_OK) WHY("pack check took a bidi author");
    if (!why[0]) {
        GT_OK("74ac W892 N2 core: set state new/changed/same, merge (replace, add, sorted, cap, duplicate refused), "
              "pick subset/none, header field rules = reader (empty name, 80/81, 1000/1001, control, C1, bidi, "
              "zero-width, separators, broken UTF-8); N3: pick in place, duplicate merge names the set, error detail "
              "ASCII only (bidi/UTF-8 weapon name -> '?')");
    } else {
        GT_FAIL("74ac W892 N2 core", "%s", why);
    }
}

/* b Auswahl beim Anwenden (Datei-Import): Teilmenge, nichts gewaehlt, Abbruch, Undo */
static void w892_n2_select(int *pass, int *fail)
{
    static uint8_t p0[LWPF_SIZE], cur[LWPF_SIZE];
    static lwj_doc_t d, a, a0;
    static lwp_entry pe[LWJ_MAXSETS], pe0[LWJ_MAXSETS];
    char why[400] = "", t[1400];
    wchar_t act[1300], bk0[MAX_PATH + 100] = L"", bk1[MAX_PATH + 100] = L"";
    int n, n0, b, i, k;
    if (wpx_table_path(act, 1300)) WHY("precondition: community active");
    w892_pilot(p0, 7);
    if (!w892_put(E.pilot, p0, LWPF_SIZE)) WHY("pilot");
    wpx_active(&a0);
    if (wpx_apply_doc(&a0, 0, t, sizeof t) != 0) WHY("pilot with community sets: %s", t); /* gueltiger Pilot */
    w892_get(E.pilot, p0, LWPF_SIZE);
    n0 = lwpf_read(p0, pe0, LWJ_MAXSETS, &b);
    if (n0 < 90) WHY("pilot fixture: %d sets", n0);
    if (lwj_read_file(E.fpart, &d) != LWJ_OK || d.n != 2) WHY("part file");
    wcscpy_s(g_wpx_test_open, 600, E.fpart);
    g_wpl_confirm_auto = 1;
    g_wpx_test_sel_on = 1;
    lwpl_undo_find(E.hdd, bk0, MAX_PATH + 100);
    /* nichts gewaehlt -> nichts geaendert, keine Sicherung */
    memset(g_wpx_test_sel, 0, sizeof g_wpx_test_sel);
    on_command(ID_LOC_WPIMPORT, BN_CLICKED);
    w892_get(E.pilot, cur, LWPF_SIZE);
    lwpl_undo_find(E.hdd, bk1, MAX_PATH + 100);
    if (memcmp(cur, p0, LWPF_SIZE) || wpx_table_path(act, 1300) || wcscmp(bk0, bk1) || !strstr(g_status, LT("gui.wps_none")))
        WHY("nothing selected changed something (%s)", g_status);
    /* Abbruch */
    g_wpl_confirm_auto = 0;
    g_wpx_test_sel[0] = g_wpx_test_sel[1] = 1;
    on_command(ID_LOC_WPIMPORT, BN_CLICKED);
    w892_get(E.pilot, cur, LWPF_SIZE);
    if (memcmp(cur, p0, LWPF_SIZE) || wpx_table_path(act, 1300)) WHY("cancel changed something");
    /* nur Satz 2 (Juggernaut C): Pilot nur dort anders, aktive = Community + dieser Satz */
    g_wpl_confirm_auto = 1;
    g_wpx_test_sel[0] = 0;
    on_command(ID_LOC_WPIMPORT, BN_CLICKED);
    w892_get(E.pilot, cur, LWPF_SIZE);
    n = lwpf_read(cur, pe, LWJ_MAXSETS, &b);
    if (n != n0) WHY("pilot sets %d/%d", n, n0);
    for (i = 0; i < n && !why[0]; i++) {
        const int is1 = pe[i].vt == d.e[1].vt && pe[i].type == d.e[1].type;
        const int is0 = pe[i].vt == d.e[0].vt && pe[i].type == d.e[0].type;
        if (is1 && !w892_set_eq(&pe[i], &d.e[1])) WHY("selected set not written");
        for (k = 0; k < n0 && !is1; k++)
            if (pe0[k].vt == pe[i].vt && pe0[k].type == pe[i].type && !w892_set_eq(&pe0[k], &pe[i]))
                WHY("unselected set %d/%d changed%s", pe[i].vt, pe[i].type, is0 ? " (deselected set of the file)" : "");
    }
    if (wpx_active(&a) != 1 || a.n != a0.n + (lwj_set_state(&d.e[1], a0.e, a0.n) == LWJ_ST_NEW) ||
        !w892_same_sets(&d.e[1], 1, a.e, a.n))
        WHY("active: %d sets (community %d)", a.n, a0.n);
    for (i = 0; i < a.n && !why[0]; i++) /* alle uebrigen Saetze wie Community */
        if (!(a.e[i].vt == d.e[1].vt && a.e[i].type == d.e[1].type) && !w892_same_sets(&a.e[i], 1, a0.e, a0.n))
            WHY("active set %d/%d not from community", a.e[i].vt, a.e[i].type);
    if (!strstr(wpl_card_text(t, sizeof t), "W892 test set") || !strstr(t, "Community Default Loadouts"))
        WHY("card name (%.100s)", t);
    if (!strstr(a.credits, "Zeerust_") || !strstr(a.credits, "used with permission")) WHY("credits lost: %s", a.credits);
    /* Undo: Pilot bitgleich, Community aktiv */
    on_command(ID_LOC_WPUNDO, BN_CLICKED);
    w892_get(E.pilot, cur, LWPF_SIZE);
    if (memcmp(cur, p0, LWPF_SIZE) || wpx_table_path(act, 1300)) WHY("undo (%s)", g_status);
    /* Nachtrag 3: handbearbeitete aktive Tabelle mit doppeltem Satz -> Meldung nennt VT/TYPE, nichts geaendert */
    if (!why[0]) {
        static char tb[LWJ_MAX_BYTES + 512];
        char line[256], want[300];
        const size_t tn = w892_get(E.table, tb, LWJ_MAX_BYTES);
        const char *ln = tb;
        size_t l = 0;
        lwp_entry de;
        int found = 0;
        tb[tn] = 0;
        while (*ln && !found) { /* erste Datenzeile, deren VT/TYPE die Datei nicht enthaelt (sonst ersetzt) */
            l = strcspn(ln, "\r\n");
            if (l && l < sizeof line) {
                memcpy(line, ln, l);
                line[l] = 0;
                found = lwp_parse_line(line, &de) > 0 && !(de.vt == d.e[0].vt && de.type == d.e[0].type) &&
                        !(de.vt == d.e[1].vt && de.type == d.e[1].type);
            }
            ln += l;
            while (*ln == '\r' || *ln == '\n') ln++;
        }
        if (!tn || !found) WHY("dup: table");
        else {
            _snprintf_s(tb + tn, sizeof tb - tn, _TRUNCATE, "\n%s\n", line);
            w892_put(E.table, tb, strlen(tb));
            g_wpx_test_sel[0] = g_wpx_test_sel[1] = 1;
            on_command(ID_LOC_WPIMPORT, BN_CLICKED);
            w892_get(E.pilot, cur, LWPF_SIZE);
            _snprintf_s(want, sizeof want, _TRUNCATE, LT("gui.wpx_err_dup"), k_lwp_vt[de.vt], 'A' + de.type);
            if (memcmp(cur, p0, LWPF_SIZE) || wpx_table_path(act, 1300)) {
                WHY("dup: changed something (%.120s)", g_status);
                on_command(ID_LOC_WPUNDO, BN_CLICKED); /* Folgefaelle nicht mitreissen */
            }
            if (!strstr(g_status, want)) WHY("dup: message '%.120s' (want '%.80s')", g_status, want);
            w892_put(E.table, tb, tn); /* zurueck */
        }
    }
    /* GameBanana-Download geht denselben Weg (wpx_import_file) - Teil d */
    g_wpx_test_sel_on = 0;
    g_wpx_test_open[0] = 0;
    if (!why[0]) {
        GT_OK("74ac W892 N2 apply with selection: nothing selected -> nothing changed (no backup), cancel -> nothing, "
              "1 of 2 sets -> only this TYPE slot in the pilot, active = community + this set (credits kept, card "
              "'Community Default Loadouts + W892 test set'), Undo -> pilot bit-identical + community active; N3: "
              "duplicate set in the active table -> message names VT/TYPE, nothing changed");
    } else {
        GT_FAIL("74ac W892 N2 apply with selection", "%s", why);
    }
}

/* c Pack-Ersteller: Rundweg erstellen -> importieren, Zip besteht lgb_prepare_file, README, Feldregeln */
static void w892_n2_pack(int *pass, int *fail)
{
    static lwj_doc_t a, pk, back, pil;
    static unsigned char sel[LWJ_MAXSETS];
    static char rd[8192];
    char why[400] = "", msg[600], zip8[1300], work[1300], cand[1300], det[300], fn[80];
    wchar_t zip[1300], js[1300], cw[1300];
    lgb_limits_t lim;
    int i, rc;
    wpx_active(&a);
    memset(sel, 0, sizeof sel);
    for (i = 0; i < a.n; i += 7) sel[i] = 1; /* jede 7. Zeile */
    if (wpx_pack_build(0, sel, "W892 pack", "Selftest", "Pack creator round trip.", a.credits, &pk, msg, sizeof msg))
        WHY("build: %s", msg);
    if (pk.n != (a.n + 6) / 7) WHY("pack sets %d", pk.n);
    _snwprintf_s(zip, 1300, _TRUNCATE, L"%s\\w892_pack.zip", E.root);
    _snwprintf_s(js, 1300, _TRUNCATE, L"%s\\w892_pack.sbloadout.json", E.root);
    if (!why[0] && wpx_pack_save(&pk, 1, zip, msg, sizeof msg)) WHY("save zip: %s", msg);
    if (!why[0] && wpx_pack_save(&pk, 0, js, msg, sizeof msg)) WHY("save json: %s", msg);
    w_to_u8(zip, zip8, (int)sizeof zip8);
    _snprintf_s(work, sizeof work, _TRUNCATE, "%s\\packwork", E.root8);
    CreateDirectoryA(work, NULL);
    lgb_limits_default(&lim, LGB_SHARE_MAX_DL);
    lim.max_entries = LGB_SHARE_MAX_ENTRIES;
    rc = lgb_prepare_file(zip8, ".sbloadout.json", LWJ_MAX_BYTES, work, &lim, cand, sizeof cand, det, sizeof det, NULL);
    if (!why[0] && rc != LGB_OK) WHY("zip fails lgb_prepare_file: %d %s", rc, det);
    u8_to_w(cand, cw, 1300);
    if (!why[0] && (lwj_read_file(cw, &back) != LWJ_OK || back.n != pk.n || !w892_same_sets(pk.e, pk.n, back.e, back.n) ||
                    strcmp(back.name, "W892 pack") || strcmp(back.author, "Selftest") || strcmp(back.credits, a.credits)))
        WHY("zip content differs (%s)", back.detail);
    if (!why[0] && (lwj_read_file(js, &back) != LWJ_OK || !w892_same_sets(pk.e, pk.n, back.e, back.n)))
        WHY("json differs");
    lwj_slug(pk.name, fn, sizeof fn);
    strcat_s(fn, sizeof fn, ".sbloadout.json");
    if (lwj_readme(&pk, fn, "0.9.2", rd, sizeof rd) < 0 || !strstr(rd, "Line of Contact > Tools > Hangar > Collection > Import file...") ||
        !strstr(rd, "Apply to pilots") || !strstr(rd, "used with permission") || !strstr(rd, "w892_pack.sbloadout.json") ||
        !strstr(rd, "Steelbound 0.9.2"))
        WHY("README text");
    /* Rundweg: erstelltes Pack importieren (alle Saetze) -> gleiche Saetze aktiv, Undo */
    wcscpy_s(g_wpx_test_open, 600, js);
    g_wpl_confirm_auto = 1;
    on_command(ID_LOC_WPIMPORT, BN_CLICKED);
    wpx_active(&back);
    if (!why[0] && !w892_same_sets(pk.e, pk.n, back.e, back.n)) WHY("import of the created pack");
    on_command(ID_LOC_WPUNDO, BN_CLICKED);
    g_wpx_test_open[0] = 0;
    /* Quelle Pilot (nur lesen): gleiche Saetze wie die Pilotdatei, Datei unveraendert */
    {
        static uint8_t p1[LWPF_SIZE], p2[LWPF_SIZE];
        static lwp_entry pe[LWJ_MAXSETS];
        int b, n;
        w892_get(E.pilot, p1, LWPF_SIZE);
        n = lwpf_read(p1, pe, LWJ_MAXSETS, &b);
        if (wpx_pack_build(1, NULL, "From pilot", "", "", "", &pil, msg, sizeof msg)) WHY("pilot source: %s", msg);
        w892_get(E.pilot, p2, LWPF_SIZE);
        if (!why[0] && (pil.n != n || !w892_same_sets(pe, n, pil.e, pil.n) || memcmp(p1, p2, LWPF_SIZE)))
            WHY("pilot source: %d/%d sets or file changed", pil.n, n);
    }
    /* Nachtrag 3: Pack aus dem angezeigten Stand (wpx_pack_from), nicht aus der neu geladenen Quelle */
    {
        static lwj_doc_t shown;
        static unsigned char s2[LWJ_MAXSETS];
        shown = a;
        shown.n = 3; /* andere Zeilen als die Quelle an Position 0..2 */
        shown.e[0] = a.e[10 % a.n], shown.e[1] = a.e[20 % a.n], shown.e[2] = a.e[30 % a.n];
        memset(s2, 0, sizeof s2);
        s2[0] = s2[2] = 1;
        s2[5] = 1; /* hinter shown.n: darf nicht zaehlen */
        if (wpx_pack_from(&shown, s2, "Shown", "", "", "", &pil, msg, sizeof msg)) WHY("pack_from: %s", msg);
        else if (pil.n != 2 || !w892_set_eq(&pil.e[0], &shown.e[0]) || !w892_set_eq(&pil.e[1], &shown.e[2]))
            WHY("pack_from: %d sets, not the shown ones", pil.n);
    }
    /* Feldregeln wie der Leser: nichts entsteht */
    if (!wpx_pack_build(0, NULL, "", "a", "", "", &pil, msg, sizeof msg) || !strstr(msg, LT("gui.wpp_need_name")))
        WHY("empty name accepted");
    if (!wpx_pack_build(0, NULL, "ok", "x\xE2\x80\xAEy", "", "", &pil, msg, sizeof msg)) WHY("bidi author accepted");
    if (!wpx_pack_build(0, NULL, "ok", "", "a\x01" "b", "", &pil, msg, sizeof msg)) WHY("control char accepted");
    memset(sel, 0, sizeof sel);
    if (!wpx_pack_build(0, sel, "ok", "", "", "", &pil, msg, sizeof msg) || !strstr(msg, LT("gui.wps_none")))
        WHY("empty selection accepted");
    if (!why[0]) {
        GT_OK("74ac W892 N2 pack creator: active config, every 7th set -> .zip (json + README.txt) passes "
              "lgb_prepare_file, same sets/header back, json-only same, README with menu path + version + credits; "
              "import of the created pack -> same sets; pilot source read-only; empty name, bidi, control char, "
              "empty selection refused; N3: pack built from the shown rows (wpx_pack_from), selection beyond the rows ignored");
    } else {
        GT_FAIL("74ac W892 N2 pack creator", "%s", why);
    }
}

__declspec(noinline) void w892_gui_selftest(int *pass, int *fail)
{
    const int g0 = g_game, wp0 = g_loc_wpreset;
    w892_core(pass, fail);
    w892_n1(pass, fail);
    if (!w892_env_up()) {
        GT_FAIL("74ac W892", "%s", "test folder");
        w892_env_down();
        return;
    }
    { /* W894 Nachtrag 1: eigene Library-Ablage fuer die Import-Faelle (Importe landen seit W894 in der Library; sonst
       * blieben Eintraege im festen TEMP-Ordner des Falls W172 von Lauf zu Lauf stehen und reservierten Profilnamen) */
        char senv[1100], pk[1300];
        const int had = u8_GetEnv("SB_PACKS_DIR", senv, sizeof senv) > 0;
        _snprintf_s(pk, sizeof pk, _TRUNCATE, "%s\\packs_lib", E.root8);
        CreateDirectoryA(pk, NULL);
        gt_setenv("SB_PACKS_DIR", pk);
        w892_card(pass, fail);
        w892_n1_undo(pass, fail);
        w892_n2_core(pass, fail);   /* Nachtrag 2 */
        w892_n2_select(pass, fail);
        w892_n2_pack(pass, fail);
        w892_controls(pass, fail);
        if (had) gt_setenv("SB_PACKS_DIR", senv);
        else SetEnvironmentVariableA("SB_PACKS_DIR", NULL);
    }
    w892_gb(pass, fail);
    w894_gui_selftest(pass, fail); /* W894 MODS: gleiche Umgebung (Test-Ordner, Pilot, Attrappe) */
    w895_gui_selftest(pass, fail); /* W895 LOADOUTS-V2: mitgelieferter Mod, Upgrade von der bisherigen Tabelle */
    w892_env_down();
    g_loc_wpreset = wp0;
    loctab_set_game(g0);
    wpl_sync_ui();
}

/* ------------------------------------------------------------------ Bilder (--ui-shot tools|controls|packs --state) */
/* w892_vt: Karte mit importierter Konfiguration; loc_w892_preview: dazu die Vorschau (_dialog.png); loc_w892_gb: Packs >
 * Community, Art VT configurations (Attrappe). Test-Ordner bleiben bis Prozessende (Shot-Lauf). */
void w892_shot_state(const char *st)
{
    static lwj_doc_t d;
    char msg[600];
    if (!E.root[0] && !w892_env_up()) return;
    if (!strcmp(st, "loc_w892_vt") && lwj_read_file(E.fpart, &d) == LWJ_OK) wpx_apply_doc(&d, 1, msg, sizeof msg);
    if (!strcmp(st, "loc_w892_preview") && wpx_active(&d) >= 0 && d.n > 3) { /* aktive ohne die ersten drei Saetze */
        memmove(d.e, d.e + 3, sizeof(lwp_entry) * (size_t)(d.n - 3));
        d.n -= 3;
        strcpy_s(d.name, sizeof d.name, "My VT configuration");
        strcpy_s(d.author, sizeof d.author, "Selftest");
        wpx_apply_doc(&d, 1, msg, sizeof msg);
    }
    if (strcmp(st, "loc_w892_gb") == 0) {
        w892_fx_zips();
        g_gbc_sync = 1;
        gbc_test_transport(w892_tr, NULL);
        gbc_open_kind(LGB_KIND_LOADOUT);
        gbc_test_select(0);
    }
    wpl_sync_ui();
    show_page(g_page); /* Kartentext/Hintergrund mit dem neuen Zustand neu zeichnen */
}

/* Nachtrag 2: Auswahl-Dialog (veroeffentlichte Datei gegen eine aktive Konfiguration ohne die ersten drei Saetze ->
 * neu/geaendert/gleich, drei Zeilen ohne Haekchen) bzw. Pack-Ersteller (Quelle aktive Konfiguration) */
int w892_dialog_shot(const char *st, const char *path)
{
    static lwj_doc_t imp;
    static unsigned char un[LWJ_MAXSETS];
    if (!E.root[0]) w892_env_up();
    if (strcmp(st, "loc_w892_pack") == 0) return wpx_pack_shot(path);
    if (lwj_read_file(E.fjson, &imp) != LWJ_OK || imp.n < 10) return 1;
    imp.e[5].tank = imp.e[5].tank == 0 ? 1 : 0;
    imp.e[6].tank = imp.e[6].tank == 0 ? 1 : 0;
    memset(un, 0, sizeof un);
    un[3] = un[8] = un[9] = 1;
    return wpx_sel_shot(&imp, un, path);
}

/* ------------------------------------------------------------------ W894: Zugriff fuer launcher_gui_test_w894.c */
/* Pfade der Umgebung: 0 Wurzel, 1 Pilot, 2 veroeffentlichte .sbloadout.json, 3 Teilkonfiguration, 4 .sbcontrols, 5 HDD */
const wchar_t *w892_t_path(int k)
{
    return k == 1 ? E.pilot : k == 2 ? E.fjson : k == 3 ? E.fpart : k == 4 ? E.fctrl : k == 5 ? E.hdd : E.root;
}

const char *w892_t_root8(void)
{
    return E.root8;
}

/* Attrappe GameBanana an (Packs-Ordner packs_dir, Auftraege sofort) bzw. aus */
void w892_t_mock(int on, const char *packs_dir)
{
    static char senv[1100];
    static int had;
    if (on) {
        w892_fx_zips();
        g_w892.no_ctrl_cat = 0;
        g_w892.sz_fake_lo = 0;
        had = u8_GetEnv("SB_PACKS_DIR", senv, sizeof senv) > 0;
        CreateDirectoryA(packs_dir, NULL);
        gt_setenv("SB_PACKS_DIR", packs_dir);
        packs_refresh(1);
        g_gbc_sync = 1;
        gbc_test_transport(w892_tr, NULL);
        gbc_test_reset();
        return;
    }
    gbc_test_transport(NULL, NULL);
    gbc_test_reset();
    g_gbc_sync = 0;
    if (had) gt_setenv("SB_PACKS_DIR", senv);
    else SetEnvironmentVariableA("SB_PACKS_DIR", NULL);
    packs_refresh(1);
}

int w892_t_env(void) /* Shots: Umgebung anlegen (bleibt bis Prozessende) */
{
    return E.root[0] || w892_env_up();
}

int w892_t_tr(void *tctx, const char *url, int head, lgb_resp_t *r, lgb_sink_fn sink, void *sctx, volatile LONG *cancel)
{
    return w892_tr(tctx, url, head, r, sink, sctx, cancel);
}

/* Steuerungs-Zip der Attrappe (Pfad, MD5, Groesse) - fuer eine zweite Datei desselben Mods (Update) */
void w892_t_cx(char *path, size_t cap, char md5[33], long long *sz)
{
    strcpy_s(path, cap, g_w892.zip_cx);
    strcpy_s(md5, 33, g_w892.md5_cx);
    *sz = g_w892.sz_cx;
}

void w892_t_fresh_pilot(unsigned seed) /* W894: frischer Testpilot (ohne Saetze aus frueheren Schritten) */
{
    static uint8_t p[LWPF_SIZE];
    w892_pilot(p, seed);
    w892_put(E.pilot, p, LWPF_SIZE);
}
