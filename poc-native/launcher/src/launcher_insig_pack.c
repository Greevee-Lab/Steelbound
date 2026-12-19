/* launcher_insig_pack.c - W928 Teil 2 (GitHub #271): Insignien-Packs (Zip mit Manifest) schreiben und streng lesen,
 * ohne Fenster. Format und Regeln: launcher_insig_pack.h. Zip-Leser: lgb_zip_each (W913-Regeln), JSON: lwj_sdoc
 * (eine strenge Regel fuer alle eigenen Formate). ASCII-Quelltext. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_insig_pack.h"
#include "launcher_gbanana.h"
#include "launcher_wpjson.h"

/* ---------------------------------------------------------------- kleine Helfer */

static unsigned s_crc_tab[256];

static unsigned crc32_buf(const unsigned char *p, size_t n)
{
    unsigned c = 0xFFFFFFFFu;
    size_t i;
    if (!s_crc_tab[1]) {
        unsigned k, j;
        for (k = 0; k < 256; k++) {
            unsigned v = k;
            for (j = 0; j < 8; j++) v = (v & 1) ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            s_crc_tab[k] = v;
        }
    }
    for (i = 0; i < n; i++) c = s_crc_tab[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static void w_u8(const wchar_t *w, char *out, size_t cap)
{
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL) && cap) out[0] = 0;
}

typedef struct {
    char *p;
    size_t n, cap;
    int over;
} sbuf_t;

static void sb_put(sbuf_t *b, const void *d, size_t n)
{
    if (b->over || n > b->cap - b->n) {
        b->over = 1;
        return;
    }
    memcpy(b->p + b->n, d, n);
    b->n += n;
}

static void sb_s(sbuf_t *b, const char *s)
{
    sb_put(b, s, strlen(s));
}

static void sb_json(sbuf_t *b, const char *s) /* JSON-String (Texte sind vorher nach lwj_text_ok geprueft) */
{
    sb_s(b, "\"");
    for (; *s; s++) {
        const unsigned char c = (unsigned char)*s;
        char t[8];
        if (c == '"' || c == '\\') {
            t[0] = '\\';
            t[1] = (char)c;
            sb_put(b, t, 2);
        } else if (c < 0x20) {
            _snprintf_s(t, sizeof t, _TRUNCATE, "\\u%04x", c);
            sb_s(b, t);
        } else {
            sb_put(b, s, 1);
        }
    }
    sb_s(b, "\"");
}

static void le16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static void le32(unsigned char *p, unsigned v)
{
    le16(p, v & 0xFFFF);
    le16(p + 2, v >> 16);
}

/* ---------------------------------------------------------------- Pruefen / Verteilen */

int ipk_check(const ipk_doc_t *d)
{
    int i, ok = 0;
    if (!lwj_head_ok(LWJ_F_NAME, d->name)) return 1;
    if (d->author[0] && !lwj_head_ok(LWJ_F_AUTHOR, d->author)) return 2;
    if (d->desc[0] && !lwj_head_ok(LWJ_F_DESC, d->desc)) return 3;
    for (i = 0; i < d->n; i++) {
        if (!d->e[i].ok) continue;
        if (!d->e[i].name[0] || !lwj_text_ok(d->e[i].name, IPK_ENAME)) return 4;
        if (!insig_valid(&d->e[i].in)) return 6; /* Nachtrag 1 (W931 KANN 2): nur, was das Spiel einstellen kann */
        ok++;
    }
    return ok ? 0 : 5;
}

int ipk_free_count(const unsigned char present[INSIG_SLOTS])
{
    int s, n = 0;
    for (s = 0; s < INSIG_SLOTS; s++) n += !present[s];
    return n;
}

int ipk_plan_free(const ipk_doc_t *d, const unsigned char *sel, const unsigned char present[INSIG_SLOTS], int *out)
{
    unsigned char used[INSIG_SLOTS];
    int i, s, n = 0;
    memcpy(used, present, INSIG_SLOTS);
    for (i = 0; i < d->n; i++) out[i] = -1;
    for (i = 0; i < d->n; i++) { /* 1. Durchgang: Platz-Hinweis, wenn frei */
        const int h = d->e[i].slot;
        if (!sel[i] || !d->e[i].ok || h < 0 || h >= INSIG_SLOTS || used[h]) continue;
        out[i] = h;
        used[h] = 1;
        n++;
    }
    for (i = 0, s = 0; i < d->n; i++) { /* 2. Durchgang: der Reihe nach in freie Plaetze */
        if (!sel[i] || !d->e[i].ok || out[i] >= 0) continue;
        while (s < INSIG_SLOTS && used[s]) s++;
        if (s >= INSIG_SLOTS) break;
        out[i] = s;
        used[s] = 1;
        n++;
    }
    return n;
}

const char *ipk_err_key(int rc)
{
    static const char *const k[IPK_E_N] = { "gui.ipk_err_ok", "gui.ipk_err_io", "gui.ipk_err_zip", "gui.ipk_err_unsafe",
                                            "gui.ipk_err_deny", "gui.ipk_err_big", "gui.ipk_err_manifest",
                                            "gui.ipk_err_format", "gui.ipk_err_empty" };
    return rc >= 0 && rc < IPK_E_N ? k[rc] : "gui.ipk_err_io";
}

const char *ipk_why_key(int why)
{
    static const char *const k[IPK_W_N] = { "gui.ipk_why_ok", "gui.ipk_why_missing", "gui.ipk_why_size", "gui.ipk_why_sig",
                                            "gui.ipk_why_colors", "gui.ipk_why_name", "gui.ipk_why_dup", "gui.ipk_why_file" };
    return why >= 0 && why < IPK_W_N ? k[why] : "gui.ipk_why_file";
}

/* ---------------------------------------------------------------- Schreiben */

#define IPK_ZMAX (IPK_MAX + 3)

typedef struct {
    char name[40];
    const unsigned char *data;
    size_t n;
    unsigned crc, off;
} zw_ent_t;

/* gespeichertes Zip in den Speicher (feste Zeit 1.1.2026 00:00, gleiche Eingabe = gleiche Bytes). Laenge oder -1 */
static long zip_build(zw_ent_t *e, int ne, unsigned char *out, size_t cap)
{
    const unsigned dtime = 0, ddate = ((2026 - 1980) << 9) | (1 << 5) | 1;
    size_t p = 0, cd0;
    int i;
    for (i = 0; i < ne; i++) {
        const size_t nl = strlen(e[i].name);
        if (p + 30 + nl + e[i].n > cap) return -1;
        e[i].crc = crc32_buf(e[i].data, e[i].n);
        e[i].off = (unsigned)p;
        le32(out + p, 0x04034b50u);
        le16(out + p + 4, 20);
        le16(out + p + 6, 0x0800); /* UTF-8-Namen */
        le16(out + p + 8, 0);
        le16(out + p + 10, dtime);
        le16(out + p + 12, ddate);
        le32(out + p + 14, e[i].crc);
        le32(out + p + 18, (unsigned)e[i].n);
        le32(out + p + 22, (unsigned)e[i].n);
        le16(out + p + 26, (unsigned)nl);
        le16(out + p + 28, 0);
        memcpy(out + p + 30, e[i].name, nl);
        memcpy(out + p + 30 + nl, e[i].data, e[i].n);
        p += 30 + nl + e[i].n;
    }
    cd0 = p;
    for (i = 0; i < ne; i++) {
        const size_t nl = strlen(e[i].name);
        if (p + 46 + nl > cap) return -1;
        le32(out + p, 0x02014b50u);
        le16(out + p + 4, 20);
        le16(out + p + 6, 20);
        le16(out + p + 8, 0x0800);
        le16(out + p + 10, 0);
        le16(out + p + 12, dtime);
        le16(out + p + 14, ddate);
        le32(out + p + 16, e[i].crc);
        le32(out + p + 20, (unsigned)e[i].n);
        le32(out + p + 24, (unsigned)e[i].n);
        le16(out + p + 28, (unsigned)nl);
        le16(out + p + 30, 0);
        le16(out + p + 32, 0);
        le16(out + p + 34, 0);
        le16(out + p + 36, 0);
        le32(out + p + 38, 0);
        le32(out + p + 42, e[i].off);
        memcpy(out + p + 46, e[i].name, nl);
        p += 46 + nl;
    }
    if (p + 22 > cap) return -1;
    le32(out + p, 0x06054b50u);
    le16(out + p + 4, 0);
    le16(out + p + 6, 0);
    le16(out + p + 8, (unsigned)ne);
    le16(out + p + 10, (unsigned)ne);
    le32(out + p + 12, (unsigned)(p - cd0));
    le32(out + p + 16, (unsigned)cd0);
    le16(out + p + 20, 0);
    return (long)(p + 22);
}

static void readme_build(const ipk_doc_t *d, const char *ver, sbuf_t *b)
{
    char t[600];
    int i, k = 0, nok = 0;
    for (i = 0; i < d->n; i++) nok += d->e[i].ok;
    _snprintf_s(t, sizeof t, _TRUNCATE, "%s\r\nby %s\r\n\r\n", d->name, d->author[0] ? d->author : "unknown");
    sb_s(b, t);
    sb_s(b, "Insignia pack for Steelbound (Steel Battalion: Line of Contact).\r\n");
    if (d->desc[0]) {
        sb_s(b, "\r\n");
        sb_s(b, d->desc);
        sb_s(b, "\r\n");
    }
    _snprintf_s(t, sizeof t, _TRUNCATE, "\r\nContents: %d insignia%s (64 x 64 pixels, 16 colours each):\r\n", nok,
                nok == 1 ? "" : "s");
    sb_s(b, t);
    for (i = 0; i < d->n; i++) {
        if (!d->e[i].ok) continue;
        k++;
        if (d->e[i].slot >= 0) _snprintf_s(t, sizeof t, _TRUNCATE, "  %2d. %s (slot %02d)\r\n", k, d->e[i].name, d->e[i].slot);
        else _snprintf_s(t, sizeof t, _TRUNCATE, "  %2d. %s\r\n", k, d->e[i].name);
        sb_s(b, t);
    }
    _snprintf_s(t, sizeof t, _TRUNCATE,
                "\r\nHow to install (Steelbound %s or newer):\r\n"
                "  Steelbound launcher > Line of Contact > Tools > Hangar > Insignia > Import pack...\r\n"
                "  and choose this .zip. Tick the insignias you want; \"Into free slots\" never replaces anything.\r\n"
                "  Occupied slots are only overwritten after you confirm (with a backup and Undo).\r\n"
                "  From GameBanana: Mods > Browse > Install, then \"Apply\" in Mods > Library.\r\n",
                ver && ver[0] ? ver : "0.10");
    sb_s(b, t);
    sb_s(b, "\r\nThe insignia files use the game's own format and limits - no game data, nothing executable.\r\n"
            "Other players see your insignia online.\r\n\r\nSteelbound: https://steelbound.dev\r\n");
}

int ipk_write(const ipk_doc_t *d, const char *ver, const wchar_t *path)
{
    static zw_ent_t ze[IPK_ZMAX];
    static char fnames[IPK_MAX][24];
    unsigned char *files = NULL, *zip = NULL;
    char *man = NULL, *rdm = NULL, cred[400];
    sbuf_t mb, rb;
    wchar_t tmp[1100];
    int i, ne = 0, k = 0, rc = -1;
    long zl;
    if (!d || !path || ipk_check(d) != 0) return -1;
    files = (unsigned char *)malloc((size_t)IPK_MAX * INSIG_FILE);
    man = (char *)malloc(IPK_MANIFEST_MAX);
    rdm = (char *)malloc(32 * 1024);
    zip = (unsigned char *)malloc((size_t)IPK_ZIP_MAX);
    if (!files || !man || !rdm || !zip) goto out;
    memset(&mb, 0, sizeof mb);
    mb.p = man;
    mb.cap = IPK_MANIFEST_MAX;
    sb_s(&mb, "{\r\n  \"format\": \"" IPK_FORMAT "\",\r\n  \"version\": 1,\r\n  \"name\": ");
    sb_json(&mb, d->name);
    sb_s(&mb, ",\r\n  \"author\": ");
    sb_json(&mb, d->author);
    sb_s(&mb, ",\r\n  \"description\": ");
    sb_json(&mb, d->desc);
    sb_s(&mb, ",\r\n  \"steelbound\": ");
    sb_json(&mb, ver && ver[0] ? ver : "0.10");
    sb_s(&mb, ",\r\n  \"insignia\": [");
    for (i = 0; i < d->n; i++) {
        char t[64];
        if (!d->e[i].ok) continue;
        _snprintf_s(fnames[k], sizeof fnames[k], _TRUNCATE, "insignia/%02d.insignia", k + 1);
        insig_build(&d->e[i].in, files + (size_t)k * INSIG_FILE);
        sb_s(&mb, k ? ",\r\n    {\"file\": " : "\r\n    {\"file\": ");
        sb_json(&mb, fnames[k]);
        sb_s(&mb, ", \"name\": ");
        sb_json(&mb, d->e[i].name);
        if (d->e[i].slot >= 0 && d->e[i].slot < INSIG_SLOTS) {
            _snprintf_s(t, sizeof t, _TRUNCATE, ", \"slot\": %d", d->e[i].slot);
            sb_s(&mb, t);
        }
        sb_s(&mb, "}");
        k++;
    }
    sb_s(&mb, "\r\n  ]\r\n}\r\n");
    if (mb.over || k == 0) goto out;
    memset(&rb, 0, sizeof rb);
    rb.p = rdm;
    rb.cap = 32 * 1024;
    readme_build(d, ver, &rb);
    if (rb.over) goto out;
    _snprintf_s(cred, sizeof cred, _TRUNCATE, "Insignia pack \"%s\" by %s.\r\nMade with Steelbound (https://steelbound.dev).\r\n",
                d->name, d->author[0] ? d->author : "unknown");
    strcpy_s(ze[ne].name, sizeof ze[ne].name, "manifest.json");
    ze[ne].data = (const unsigned char *)man;
    ze[ne++].n = mb.n;
    strcpy_s(ze[ne].name, sizeof ze[ne].name, "README.txt");
    ze[ne].data = (const unsigned char *)rdm;
    ze[ne++].n = rb.n;
    strcpy_s(ze[ne].name, sizeof ze[ne].name, "CREDITS.txt");
    ze[ne].data = (const unsigned char *)cred;
    ze[ne++].n = strlen(cred);
    for (i = 0; i < k; i++) {
        strcpy_s(ze[ne].name, sizeof ze[ne].name, fnames[i]);
        ze[ne].data = files + (size_t)i * INSIG_FILE;
        ze[ne++].n = INSIG_FILE;
    }
    zl = zip_build(ze, ne, zip, (size_t)IPK_ZIP_MAX);
    if (zl <= 0) goto out;
    _snwprintf_s(tmp, 1100, _TRUNCATE, L"%s.sbtmp", path);
    {
        HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD put = 0;
        int ok;
        if (h == INVALID_HANDLE_VALUE) goto out;
        ok = WriteFile(h, zip, (DWORD)zl, &put, NULL) && put == (DWORD)zl && FlushFileBuffers(h);
        CloseHandle(h);
        if (!ok || !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(tmp);
            goto out;
        }
    }
    rc = 0;
out:
    free(files);
    free(man);
    free(rdm);
    free(zip);
    return rc;
}

/* ---------------------------------------------------------------- Lesen */

typedef struct {
    char *man;
    size_t mlen;
    int has_man;
    unsigned char *file[IPK_MAX + 1]; /* Index = NN (1..IPK_MAX) */
    size_t flen[IPK_MAX + 1];
} rd_t;

/* "insignia/NN.insignia" (NN = 01..99, auch 100) -> NN, sonst 0 */
static int ins_file_no(const char *n)
{
    int v = 0, d = 0;
    if (_strnicmp(n, "insignia/", 9) != 0) return 0;
    n += 9;
    while (*n >= '0' && *n <= '9' && d < 3) v = v * 10 + (*n++ - '0'), d++;
    if (d < 2 || _stricmp(n, ".insignia") != 0 || v < 1 || v > IPK_MAX) return 0;
    return v;
}

static int is_doc(const char *n) /* README/LICENSE/CREDITS/.txt/.md im Wurzelordner */
{
    static const char *const kBare[] = { "LICENSE", "LICENCE", "README", "COPYING", "CREDITS", "AUTHORS", "NOTICE" };
    size_t i, l = strlen(n);
    if (strchr(n, '/')) return 0;
    if ((l > 4 && _stricmp(n + l - 4, ".txt") == 0) || (l > 3 && _stricmp(n + l - 3, ".md") == 0)) return 1;
    for (i = 0; i < sizeof kBare / sizeof kBare[0]; i++)
        if (_stricmp(n, kBare[i]) == 0) return 1;
    return 0;
}

static int rd_cb(void *ctx, const char *name, const unsigned char *data, size_t n)
{
    rd_t *r = (rd_t *)ctx;
    const int no = ins_file_no(name);
    if (_stricmp(name, "manifest.json") == 0) {
        if (r->has_man || n > IPK_MANIFEST_MAX) return LGB_E_DENY;
        r->man = (char *)malloc(n + 1);
        if (!r->man) return LGB_E_IO;
        memcpy(r->man, data, n);
        r->man[n] = 0;
        r->mlen = n;
        r->has_man = 1;
        return LGB_OK;
    }
    if (no) {
        if (r->file[no]) return LGB_E_DENY; /* doppelt (Gross/klein) */
        r->file[no] = (unsigned char *)malloc(n ? n : 1);
        if (!r->file[no]) return LGB_E_IO;
        memcpy(r->file[no], data, n);
        r->flen[no] = n;
        return LGB_OK;
    }
    if (is_doc(name)) return LGB_OK; /* Text: nicht ausgewertet */
    return LGB_E_DENY;               /* alles andere (Bilder, Programme, Unterordner) */
}

static int map_lgb(int rc)
{
    switch (rc) {
    case LGB_OK: return IPK_OK;
    case LGB_E_IO: return IPK_E_IO;
    case LGB_E_UNSAFE: return IPK_E_UNSAFE;
    case LGB_E_DENY: return IPK_E_DENY;
    case LGB_E_TOOBIG:
    case LGB_E_BOMB: return IPK_E_BIG;
    default: return IPK_E_ZIP;
    }
}

int ipk_read(const wchar_t *path, ipk_doc_t *d, char *detail, size_t dcap)
{
    static const char *const kTop[] = { "format", "version", "name", "author", "description", "steelbound", "insignia" };
    static const char *const kEnt[] = { "file", "name", "slot" };
    char p8[1200];
    rd_t r;
    lgb_limits_t lim;
    lwj_sdoc_t s;
    WIN32_FILE_ATTRIBUTE_DATA fa;
    unsigned char used[IPK_MAX + 1];
    int rc, arr, n, i;
    long long v;
    char t[64];
    memset(d, 0, sizeof *d);
    memset(&r, 0, sizeof r);
    memset(used, 0, sizeof used);
    if (detail && dcap) detail[0] = 0;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fa) || (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return IPK_E_IO;
    if (fa.nFileSizeHigh || (long long)fa.nFileSizeLow > IPK_ZIP_MAX) return IPK_E_BIG;
    w_u8(path, p8, sizeof p8);
    lim.max_total = IPK_ZIP_MAX;
    lim.max_entries = IPK_MAX + 16;
    lim.max_ratio = 200;
    rc = map_lgb(lgb_zip_each(p8, &lim, IPK_MANIFEST_MAX, rd_cb, &r, detail, dcap));
    if (rc == IPK_OK && !r.has_man) rc = IPK_E_MANIFEST;
    if (rc == IPK_OK) {
        memset(&s, 0, sizeof s);
        if (!lwj_sdoc_open(&s, r.man, r.mlen, IPK_MANIFEST_MAX)) {
            rc = IPK_E_MANIFEST;
        } else {
            if (lwj_sdoc_str(&s, lwj_sdoc_get(&s, 0, "format"), t, sizeof t) != 1 || strcmp(t, IPK_FORMAT) != 0 ||
                lwj_sdoc_ll(&s, lwj_sdoc_get(&s, 0, "version"), &v) != 1 || v != IPK_VERSION) {
                rc = IPK_E_FORMAT;
            } else if (lwj_sdoc_head(&s, 0, "name", d->name, sizeof d->name, 80) != 1 ||
                       lwj_sdoc_head(&s, 0, "author", d->author, sizeof d->author, 80) < 0 ||
                       lwj_sdoc_head(&s, 0, "description", d->desc, sizeof d->desc, 1000) < 0 ||
                       lwj_sdoc_head(&s, 0, "steelbound", d->steelbound, sizeof d->steelbound, 32) < 0) {
                rc = IPK_E_MANIFEST;
            } else {
                arr = lwj_sdoc_get(&s, 0, "insignia");
                n = arr >= 0 ? lwj_sdoc_arr(&s, arr) : -1;
                if (n < 0 || n > IPK_MAX) {
                    rc = n > IPK_MAX ? IPK_E_BIG : IPK_E_MANIFEST;
                } else if (n == 0) {
                    rc = IPK_E_EMPTY;
                } else {
                    d->unknown = lwj_sdoc_unknown(&s, 0, kTop, (int)(sizeof kTop / sizeof kTop[0]));
                    for (i = 0; i < n; i++) {
                        ipk_entry_t *e = &d->e[d->n++];
                        const int it = lwj_sdoc_item(&s, arr, i);
                        char fn[64];
                        int no = 0, nm;
                        e->slot = -1;
                        _snprintf_s(e->name, sizeof e->name, _TRUNCATE, "Insignia %d", i + 1);
                        if (it < 0 || !lwj_sdoc_is_obj(&s, it)) {
                            e->why = IPK_W_FILE;
                            continue;
                        }
                        d->unknown += lwj_sdoc_unknown(&s, it, kEnt, 3);
                        if (lwj_sdoc_str(&s, lwj_sdoc_get(&s, it, "file"), fn, sizeof fn) != 1 || !(no = ins_file_no(fn))) {
                            e->why = IPK_W_FILE;
                            continue;
                        }
                        if (used[no]) {
                            e->why = IPK_W_DUP;
                            continue;
                        }
                        used[no] = 1;
                        if (lwj_sdoc_get(&s, it, "slot") >= 0 && lwj_sdoc_ll(&s, lwj_sdoc_get(&s, it, "slot"), &v) == 1 && v >= 0 &&
                            v < INSIG_SLOTS)
                            e->slot = (int)v;
                        nm = lwj_sdoc_head(&s, it, "name", e->name, sizeof e->name, IPK_ENAME);
                        if (nm < 0) {
                            _snprintf_s(e->name, sizeof e->name, _TRUNCATE, "Insignia %d", i + 1);
                            e->why = IPK_W_NAME;
                            continue;
                        }
                        if (nm == 0 || !e->name[0]) _snprintf_s(e->name, sizeof e->name, _TRUNCATE, "Insignia %d", i + 1);
                        if (!r.file[no]) {
                            e->why = IPK_W_MISSING;
                        } else if (r.flen[no] != INSIG_FILE) {
                            e->why = IPK_W_SIZE;
                        } else {
                            const insig_err_t pe = insig_parse(r.file[no], r.flen[no], &e->in, 1);
                            if (pe == INSIG_E_SIG) e->why = IPK_W_SIG;
                            else if (pe == INSIG_E_SIZE) e->why = IPK_W_SIZE;
                            else if (pe != INSIG_OK || !insig_valid(&e->in)) e->why = IPK_W_COLORS;
                            else e->ok = 1;
                        }
                    }
                    for (i = 1; i <= IPK_MAX; i++) d->extra += r.file[i] && !used[i];
                }
            }
            lwj_sdoc_close(&s);
        }
    }
    free(r.man);
    for (i = 0; i <= IPK_MAX; i++) free(r.file[i]);
    if (rc != IPK_OK) d->n = 0; /* Fehler: nichts halb */
    return rc;
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_insig_pack_test.inc"
#endif
