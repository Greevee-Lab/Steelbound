/* launcher_gbanana_test.c - W650 PACK-MGR: Selbsttest des GameBanana-Clients ohne Internet (Fall 50a-50p).
 * Attrappen-Transport (Antworten nach URL, Reihenfolge, Zaehler), Pausen ohne Warten. Fixture-JSON in der Form der
 * echten Antworten vom 1.12. (Mod/Index, ProfilePage, DownloadPage, Util/Search), Namen anonymisiert. Packs aus
 * packs_fixture_green (launcher_packtest.c), aeussere ZIPs hier gebaut (stored + deflate). Nur im Test-Launcher. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "launcher_gbanana.h"
#include "launcher_u8.h"
#include "sb_pack.h"

int packs_fixture_green(const char *dir, const char *id, const char *hash, const char *game_json);
int packs_fixture_zip(const char *dir, const char *zpath);
void packs_fixture_rm(const char *dir);
int lgb_t_inflate(const char *path_u8, long long csize, long long usize, unsigned *crc, long long *outn,
                  unsigned char *out, size_t cap);
unsigned lgb_t_crc(const void *p, size_t n);

#define G_OK(name) do { printf("PASS %s\n", name); fflush(stdout); (*pass)++; } while (0)
#define G_FAIL(name, ...) do { printf("FAIL %s: ", name); printf(__VA_ARGS__); printf("\n"); fflush(stdout); \
    (*fail)++; } while (0)
#define G_RES(name, why) do { if ((why)[0]) { G_FAIL(name, "%s", why); } else { G_OK(name); } } while (0)
#define WHY(...) do { if (!why[0]) { _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__); } } while (0)

/* ---------------- Attrappen-Transport ---------------- */
typedef struct {
    char url[300];
    int status;
    char loc[300];
    const char *body;
    size_t blen;
    char file[600]; /* Body aus Datei */
    int retry_after;
    int times;      /* 0 = beliebig oft, sonst so oft (danach naechster Eintrag gleicher URL) */
    int used;
} mk_r_t;
typedef struct {
    mk_r_t r[32];
    int n;
    char log[64][300];
    int nlog;
} mock_t;

static mock_t g_mk;

static void mk_reset(void)
{
    memset(&g_mk, 0, sizeof g_mk);
}

static mk_r_t *mk_add(const char *url, int status, const char *body, int times)
{
    mk_r_t *r = &g_mk.r[g_mk.n++];
    memset(r, 0, sizeof *r);
    strcpy_s(r->url, sizeof r->url, url);
    r->status = status;
    r->body = body;
    r->blen = body ? strlen(body) : 0;
    r->retry_after = -1;
    r->times = times;
    return r;
}

static int mk_hits(const char *prefix)
{
    int i, n = 0;
    for (i = 0; i < g_mk.nlog; i++) {
        n += strncmp(g_mk.log[i], prefix, strlen(prefix)) == 0;
    }
    return n;
}

static int mk_transport(void *tctx, const char *url, int head, lgb_resp_t *r, lgb_sink_fn sink, void *sctx,
                        volatile LONG *cancel)
{
    int i;
    (void)tctx;
    (void)cancel;
    if (g_mk.nlog < 64) {
        strcpy_s(g_mk.log[g_mk.nlog++], 300, url);
    }
    for (i = 0; i < g_mk.n; i++) {
        mk_r_t *m = &g_mk.r[i];
        if (strcmp(m->url, url) != 0 || (m->times && m->used >= m->times)) {
            continue;
        }
        m->used++;
        r->status = m->status;
        r->retry_after = m->retry_after;
        strcpy_s(r->location, sizeof r->location, m->loc);
        if (m->status == 200 && !head && sink) {
            if (m->file[0]) {
                FILE *f = NULL;
                unsigned char b[4096];
                size_t got;
                if (u8_fopen_s(&f, m->file, "rb") != 0 || !f) {
                    return LGB_E_NET;
                }
                while ((got = fread(b, 1, sizeof b, f)) > 0) {
                    if (!sink(sctx, b, got)) {
                        fclose(f);
                        return LGB_E_IO;
                    }
                }
                fclose(f);
            } else if (m->blen && !sink(sctx, m->body, m->blen)) {
                return LGB_E_IO;
            }
        }
        return LGB_OK;
    }
    r->status = 404;
    return LGB_OK;
}

static void mk_sleep(DWORD ms, volatile LONG *cancel)
{
    (void)ms;
    (void)cancel;
}

static void mk_client(lgb_client_t *c)
{
    lgb_client_init(c, "0.0.0-test");
    c->tr = mk_transport;
    c->tctx = NULL;
    c->sleep_ms = mk_sleep;
    lgb_cache_clear();
}

/* ---------------- Fixtures (Form wie apiv11, anonymisiert) ---------------- */
static const char kListJson[] =
    "{\"_aMetadata\":{\"_nRecordCount\":3,\"_nPerpage\":10,\"_bIsComplete\":true},\"_aRecords\":["
    "{\"_idRow\":9001,\"_sModelName\":\"Mod\",\"_sName\":\"Desert Camo \\u00c4 Pack\",\"_tsDateAdded\":1730000000,"
    "\"_tsDateModified\":1730100000,\"_aPreviewMedia\":{\"_aImages\":[{\"_sType\":\"screenshot\","
    "\"_sBaseUrl\":\"https://images.gamebanana.com/img/ss/mods\",\"_sFile\":\"aa.jpg\",\"_sFile220\":\"220-90_aa.jpg\","
    "\"_sFile100\":\"100-90_aa.jpg\"}]},\"_aSubmitter\":{\"_idRow\":1,\"_sName\":\"Uploader A\"},"
    "\"_aRootCategory\":{\"_sName\":\"Texture Packs\",\"_sProfileUrl\":\"https://gamebanana.com/mods/cats/777\"},"
    "\"_sVersion\":\"1.2\",\"_aTags\":[]},"
    "{\"_idRow\":9002,\"_sModelName\":\"Tool\",\"_sName\":\"Some Tool\",\"_aSubmitter\":{\"_sName\":\"B\"}},"
    "{\"_idRow\":9003,\"_sModelName\":\"Mod\",\"_sName\":\"Other Cat\",\"_aSubmitter\":{\"_sName\":\"C\"},"
    "\"_aRootCategory\":{\"_sName\":\"Other\",\"_sProfileUrl\":\"https://gamebanana.com/mods/cats/778\"},"
    "\"_aPreviewMedia\":{\"_aImages\":[{\"_sBaseUrl\":\"https://evil.example/img\",\"_sFile220\":\"x.jpg\"}]}}"
    "]}";

/* ProfilePage: zwei installierbare Dateien (neueste = 7002), eine .rar, eine ungescannte */
static const char kProfileJson[] =
    "{\"_idRow\":9001,\"_nStatus\":\"0\",\"_bIsPrivate\":false,\"_tsDateModified\":1730100000,\"_tsDateAdded\":1730000000,"
    "\"_sProfileUrl\":\"https://gamebanana.com/mods/9001\",\"_sName\":\"Desert Camo Pack\",\"_sVersion\":\"1.2\","
    "\"_sText\":\"Line one<br>Line &amp; two<br><br><b>Bold</b>&nbsp;text<ul><li>first</li><li>second</li></ul>"
    "<script>alert(1)</script>end\","
    "\"_bIsTrashed\":false,\"_bIsWithheld\":false,"
    "\"_sLicense\":\"<a rel=\\\"license\\\" href=\\\"http://creativecommons.org/licenses/by/4.0/\\\"><img alt=\\\"CC\\\" "
    "src=\\\"x.png\\\" /></a><br />This work is licensed under a <a href=\\\"#\\\">Creative Commons Attribution 4.0</a>.\","
    "\"_aSubmitter\":{\"_idRow\":1,\"_sName\":\"Uploader A\"},"
    "\"_aCredits\":[{\"_sGroupName\":\"Key Authors\",\"_aAuthors\":[{\"_sRole\":\"Textures\",\"_sName\":\"Uploader A\"},"
    "{\"_sRole\":\"\",\"_sName\":\"Helper B\"}]}],"
    "\"_aFiles\":["
    "{\"_idRow\":7001,\"_sFile\":\"desert.camo-1.1.0.zip\",\"_nFilesize\":1000,\"_tsDateAdded\":1730000000,"
    "\"_sDownloadUrl\":\"https://gamebanana.com/dl/7001\",\"_sMd5Checksum\":\"0123456789abcdef0123456789abcdef\","
    "\"_sAnalysisState\":\"done\",\"_sAnalysisResult\":\"ok\",\"_sAvState\":\"done\",\"_sAvResult\":\"clean\","
    "\"_bIsArchived\":false},"
    "{\"_idRow\":7002,\"_sFile\":\"desert.camo-1.2.0.sbpack\",\"_nFilesize\":2000,\"_tsDateAdded\":1730100000,"
    "\"_sDescription\":\"4x full\",\"_sMd5Checksum\":\"fedcba9876543210fedcba9876543210\","
    "\"_sAnalysisState\":\"done\",\"_sAnalysisResult\":\"ok\"},"
    "{\"_idRow\":7003,\"_sFile\":\"desert.rar\",\"_nFilesize\":3000,\"_tsDateAdded\":1730200000,"
    "\"_sMd5Checksum\":\"00000000000000000000000000000000\",\"_sAnalysisState\":\"done\",\"_sAnalysisResult\":\"ok\"},"
    "{\"_idRow\":7004,\"_sFile\":\"desert-new.zip\",\"_nFilesize\":3000,\"_tsDateAdded\":1730300000,"
    "\"_sMd5Checksum\":\"11111111111111111111111111111111\",\"_sAnalysisState\":\"pending\",\"_sAnalysisResult\":\"\"}"
    "]}";

static const char kSearchNone[] =
    "{\"_aMetadata\":{\"_nRecordCount\":2},\"_aRecords\":[{\"_idRow\":16306,\"_sModelName\":\"Game\","
    "\"_sName\":\"Battalion Wars\"},{\"_idRow\":5412,\"_sModelName\":\"Game\",\"_sName\":\"18 Wheels of Steel\"}]}";
static const char kSearchOne[] =
    "{\"_aMetadata\":{\"_nRecordCount\":3},\"_aRecords\":[{\"_idRow\":16306,\"_sModelName\":\"Game\","
    "\"_sName\":\"Battalion Wars\"},{\"_idRow\":44001,\"_sModelName\":\"Game\",\"_sName\":\"Steel Battalion\"},"
    "{\"_idRow\":44002,\"_sModelName\":\"Game\",\"_sName\":\"Steel Battalion - Line of Contact\"}]}";
static const char kSearchAmbig[] =
    "{\"_aMetadata\":{\"_nRecordCount\":2},\"_aRecords\":[{\"_idRow\":44001,\"_sModelName\":\"Game\","
    "\"_sName\":\"Steel Battalion\"},{\"_idRow\":44009,\"_sModelName\":\"Game\",\"_sName\":\"STEEL BATTALION!\"}]}";

#define URL_SEARCH_SB "https://gamebanana.com/apiv11/Util/Search/Results?_sModelName=Game&_sSearchString=Steel%20Battalion"
#define URL_SEARCH_LOC \
    "https://gamebanana.com/apiv11/Util/Search/Results?_sModelName=Game&_sSearchString=Steel%20Battalion%3A%20Line%20of%20Contact"

/* Deflate-Vektoren (Python zlib, raw, Stufe 9): 1 = dynamische Bloecke, 4714 Byte; 2 = 196000 Byte (Fenster-Umlauf) */
#define VEC1_LEN 4714
#define VEC1_CRC 0x386d28c3u
#define VEC2_LEN 196000
#define VEC2_CRC 0xd7512287u
#include "launcher_gbanana_vec.inc"

/* ---------------- Mini-ZIP-Bauer (stored, deflate fixed/stored) ---------------- */
typedef struct {
    unsigned char *o;
    size_t n;
    unsigned bb;
    int bn;
} bw_t;

static void bw_put(bw_t *w, unsigned v, int n)
{
    while (n--) {
        w->bb |= (v & 1u) << w->bn;
        v >>= 1;
        if (++w->bn == 8) {
            w->o[w->n++] = (unsigned char)w->bb;
            w->bb = 0;
            w->bn = 0;
        }
    }
}

static void bw_code(bw_t *w, unsigned code, int len)
{
    int i;
    for (i = len - 1; i >= 0; i--) {
        bw_put(w, (code >> i) & 1u, 1);
    }
}

static void bw_align(bw_t *w)
{
    if (w->bn) {
        w->o[w->n++] = (unsigned char)w->bb;
        w->bb = 0;
        w->bn = 0;
    }
}

static void bw_lits(bw_t *w, const unsigned char *in, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        if (in[i] < 144) {
            bw_code(w, 0x30u + in[i], 8);
        } else {
            bw_code(w, 0x190u + (in[i] - 144u), 9);
        }
    }
    bw_code(w, 0, 7); /* Blockende */
}

/* mode 1: ein fester Huffman-Block; mode 2: fester Block (Haelfte) + stored-Block (Rest) */
static size_t defl(const unsigned char *in, size_t n, unsigned char *out, int mode)
{
    bw_t w;
    memset(&w, 0, sizeof w);
    w.o = out;
    if (mode == 1) {
        bw_put(&w, 1, 1);
        bw_put(&w, 1, 2);
        bw_lits(&w, in, n);
        bw_align(&w);
        return w.n;
    }
    {
        size_t h = n / 2, k;
        bw_put(&w, 0, 1);
        bw_put(&w, 1, 2);
        bw_lits(&w, in, h);
        bw_put(&w, 1, 1);
        bw_put(&w, 0, 2);
        bw_align(&w);
        out[w.n++] = (unsigned char)((n - h) & 255);
        out[w.n++] = (unsigned char)((n - h) >> 8);
        out[w.n++] = (unsigned char)(~(n - h) & 255);
        out[w.n++] = (unsigned char)((~(n - h) >> 8) & 255);
        for (k = h; k < n; k++) {
            out[w.n++] = in[k];
        }
        return w.n;
    }
}

typedef struct {
    FILE *f;
    unsigned char cd[32768];
    size_t cdn;
    int cnt;
    long pos;
} zb_t;

static void zb_le(unsigned char *p, unsigned v, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        p[i] = (unsigned char)(v >> (8 * i));
    }
}

/* Eintrag roh: Daten cdat/clen, Kopfwerte method/crc/usize frei (fuer kaputte/Bomben-Faelle) */
static void zb_raw(zb_t *z, const char *name, int method, unsigned crc, const void *cdat, size_t clen, unsigned usize,
                   unsigned ext_attr, int unix_host)
{
    unsigned char lh[30], *c = z->cd + z->cdn;
    size_t nl = strlen(name);
    memset(lh, 0, sizeof lh);
    zb_le(lh, 0x04034b50u, 4);
    zb_le(lh + 4, 20, 2);
    zb_le(lh + 8, (unsigned)method, 2);
    zb_le(lh + 14, crc, 4);
    zb_le(lh + 18, (unsigned)clen, 4);
    zb_le(lh + 22, usize, 4);
    zb_le(lh + 26, (unsigned)nl, 2);
    memset(c, 0, 46);
    zb_le(c, 0x02014b50u, 4);
    zb_le(c + 4, unix_host ? (3u << 8) | 20u : 20u, 2);
    zb_le(c + 6, 20, 2);
    zb_le(c + 10, (unsigned)method, 2);
    zb_le(c + 16, crc, 4);
    zb_le(c + 20, (unsigned)clen, 4);
    zb_le(c + 24, usize, 4);
    zb_le(c + 28, (unsigned)nl, 2);
    zb_le(c + 38, ext_attr, 4);
    zb_le(c + 42, (unsigned)z->pos, 4);
    memcpy(c + 46, name, nl);
    z->cdn += 46 + nl;
    fwrite(lh, 1, 30, z->f);
    fwrite(name, 1, nl, z->f);
    if (clen) {
        fwrite(cdat, 1, clen, z->f);
    }
    z->pos += (long)(30 + nl + clen);
    z->cnt++;
}

/* mode 0 stored, 1 deflate fest, 2 deflate fest+stored */
static void zb_add(zb_t *z, const char *name, const void *data, size_t n, int mode)
{
    unsigned crc = lgb_t_crc(data, n);
    if (mode == 0) {
        zb_raw(z, name, 0, crc, data, n, (unsigned)n, 0, 0);
    } else {
        unsigned char *o = (unsigned char *)malloc(n * 2 + 64);
        size_t cn;
        if (!o) {
            return;
        }
        cn = defl((const unsigned char *)data, n, o, mode);
        zb_raw(z, name, 8, crc, o, cn, (unsigned)n, 0, 0);
        free(o);
    }
}

static void zb_add_file(zb_t *z, const char *name, const char *path, int mode)
{
    FILE *f = NULL;
    long n;
    unsigned char *b;
    if (u8_fopen_s(&f, path, "rb") != 0 || !f) {
        return;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = (unsigned char *)malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) == (size_t)n) {
        zb_add(z, name, b, (size_t)n, mode);
    }
    free(b);
    fclose(f);
}

static int zb_open(zb_t *z, const char *path)
{
    memset(z, 0, sizeof *z);
    return u8_fopen_s(&z->f, path, "wb") == 0 && z->f;
}

static void zb_close(zb_t *z)
{
    unsigned char eo[22];
    memset(eo, 0, sizeof eo);
    zb_le(eo, 0x06054b50u, 4);
    zb_le(eo + 8, (unsigned)z->cnt, 2);
    zb_le(eo + 10, (unsigned)z->cnt, 2);
    zb_le(eo + 12, (unsigned)z->cdn, 4);
    zb_le(eo + 16, (unsigned)z->pos, 4);
    fwrite(z->cd, 1, z->cdn, z->f);
    fwrite(eo, 1, 22, z->f);
    fclose(z->f);
}

static int put_bytes(const char *path, const void *p, size_t n)
{
    FILE *f = NULL;
    if (u8_fopen_s(&f, path, "wb") != 0 || !f) {
        return 0;
    }
    fwrite(p, 1, n, f);
    fclose(f);
    return 1;
}

static long long file_size(const char *path)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    wchar_t w[1200];
    u8_to_w(path, w, 1200);
    if (!GetFileAttributesExW(w, GetFileExInfoStandard, &a)) {
        return -1;
    }
    return ((long long)a.nFileSizeHigh << 32) | a.nFileSizeLow;
}

static char g_gt[900];

/* ---------------- Faelle ---------------- */
static void t_hosts(int *pass, int *fail)
{
    char why[300] = "";
    static const char *const good[] = { "gamebanana.com", "FILES.gamebanana.com", "images.gamebanana.com",
                                        "filecache38.gamebanana.com", "filecache1.gamebanana.com" };
    static const char *const bad[] = { "evil.com", "gamebanana.com.evil.com", "filecache.gamebanana.com",
                                       "filecache1234.gamebanana.com", "filecache3x.gamebanana.com",
                                       "xgamebanana.com", "cdn.gamebanana.com", "" };
    size_t i;
    for (i = 0; i < sizeof good / sizeof good[0]; i++) {
        if (!lgb_host_ok(good[i])) WHY("Host %s abgelehnt", good[i]);
    }
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        if (lgb_host_ok(bad[i])) WHY("Host '%s' erlaubt", bad[i]);
    }
    if (!lgb_url_ok("https://gamebanana.com/apiv11/Mod/1/ProfilePage", LGB_K_API)) WHY("API-URL abgelehnt");
    if (lgb_url_ok("http://gamebanana.com/apiv11/Mod/1/ProfilePage", LGB_K_API)) WHY("http erlaubt");
    if (lgb_url_ok("https://gamebanana.com:8443/apiv11/x", LGB_K_API)) WHY("Port erlaubt");
    if (lgb_url_ok("https://user@gamebanana.com/apiv11/x", LGB_K_API)) WHY("Anmeldedaten erlaubt");
    if (lgb_url_ok("https://files.gamebanana.com/apiv11/x", LGB_K_API)) WHY("API auf Dateihost erlaubt");
    if (!lgb_url_ok("https://gamebanana.com/dl/1309417", LGB_K_FILE)) WHY("dl abgelehnt");
    if (lgb_url_ok("https://gamebanana.com/dl/13x", LGB_K_FILE)) WHY("dl mit Buchstaben erlaubt");
    if (lgb_url_ok("https://evil.com/dl/1", LGB_K_FILE)) WHY("fremder dl-Host erlaubt");
    if (!lgb_url_ok("https://images.gamebanana.com/img/ss/mods/220-90_a.jpg", LGB_K_IMG)) WHY("Bild abgelehnt");
    if (lgb_url_ok("https://gamebanana.com/img/ss/a.jpg", LGB_K_IMG)) WHY("Bild auf Haupthost erlaubt");
    if (lgb_url_ok("https://gamebanana.com/apiv11/../x", LGB_K_API)) WHY(".. erlaubt");
    G_RES("50a gbanana-host-allowlist", why);
}

static void t_redirect(int *pass, int *fail)
{
    char why[300] = "", dst[1000];
    lgb_client_t c;
    lgb_file_t f;
    static const char body[] = "PKfake-pack-bytes-0123456789";
    mk_r_t *r;
    int rc;
    mk_reset();
    mk_client(&c);
    memset(&f, 0, sizeof f);
    f.id = 1309417;
    strcpy_s(f.name, sizeof f.name, "x.zip");
    strcpy_s(f.url, sizeof f.url, "https://gamebanana.com/dl/1309417");
    f.size = (long long)strlen(body);
    lgb_md5_buf(body, strlen(body), f.md5);
    r = mk_add("https://gamebanana.com/dl/1309417", 302, NULL, 0);
    strcpy_s(r->loc, sizeof r->loc, "https://files.gamebanana.com/mods/x.zip");
    r = mk_add("https://files.gamebanana.com/mods/x.zip", 302, NULL, 0);
    strcpy_s(r->loc, sizeof r->loc, "https://filecache38.gamebanana.com/mods/x.zip");
    mk_add("https://filecache38.gamebanana.com/mods/x.zip", 200, body, 0);
    _snprintf_s(dst, sizeof dst, _TRUNCATE, "%s/dl_redirect.bin", g_gt);
    rc = lgb_download(&c, &f, dst, 1 << 20, NULL, NULL);
    if (rc != LGB_OK) WHY("Kette: rc=%s", lgb_err_code(rc));
    if (file_size(dst) != (long long)strlen(body)) WHY("Kette: Groesse %lld", file_size(dst));
    if (c.nreq != 3) WHY("Kette: %d Anfragen statt 3", c.nreq);
    /* fremder Host in der Kette -> abgelehnt, keine Anfrage dorthin */
    mk_reset();
    r = mk_add("https://gamebanana.com/dl/1309417", 302, NULL, 0);
    strcpy_s(r->loc, sizeof r->loc, "https://files.gamebanana.com/mods/x.zip");
    r = mk_add("https://files.gamebanana.com/mods/x.zip", 302, NULL, 0);
    strcpy_s(r->loc, sizeof r->loc, "https://mirror.evil.example/mods/x.zip");
    mk_add("https://mirror.evil.example/mods/x.zip", 200, body, 0);
    rc = lgb_download(&c, &f, dst, 1 << 20, NULL, NULL);
    if (rc != LGB_E_HOST) WHY("fremder Host: rc=%s", lgb_err_code(rc));
    if (mk_hits("https://mirror.evil.example") != 0) WHY("fremder Host wurde angefragt");
    if (u8_GetFileAttributes(dst) != INVALID_FILE_ATTRIBUTES) WHY("Teildatei blieb liegen");
    /* http-Weiterleitung und Endlosschleife */
    mk_reset();
    r = mk_add("https://gamebanana.com/dl/1309417", 302, NULL, 0);
    strcpy_s(r->loc, sizeof r->loc, "http://files.gamebanana.com/mods/x.zip");
    rc = lgb_download(&c, &f, dst, 1 << 20, NULL, NULL);
    if (rc != LGB_E_HOST) WHY("http-Weiterleitung: rc=%s", lgb_err_code(rc));
    mk_reset();
    r = mk_add("https://gamebanana.com/dl/1309417", 302, NULL, 0);
    strcpy_s(r->loc, sizeof r->loc, "/dl/1309417");
    rc = lgb_download(&c, &f, dst, 1 << 20, NULL, NULL);
    if (rc != LGB_E_REDIR) WHY("Schleife: rc=%s", lgb_err_code(rc));
    lgb_client_free(&c);
    G_RES("50b gbanana-redirect-chain", why);
}

static void t_retry(int *pass, int *fail)
{
    char why[300] = "", *body = NULL;
    static const char html[] = "<html><head><title>503</title></head><body>Service Temporarily Unavailable</body></html>";
    static const char ok[] = "{\"_aMetadata\":{\"_nRecordCount\":0},\"_aRecords\":[]}";
    const char *u = "https://gamebanana.com/apiv11/Mod/Index?x=1";
    lgb_client_t c;
    size_t n = 0;
    int rc;
    mk_r_t *r;
    mk_reset();
    mk_client(&c);
    mk_add(u, 503, html, 1);
    mk_add(u, 504, html, 1);
    mk_add(u, 200, ok, 0);
    rc = lgb_get_mem(&c, u, LGB_K_API, 65536, &body, &n);
    if (rc != LGB_OK || !body || strcmp(body, ok) != 0)
        WHY("503/504 -> 200: rc=%s body=%.30s", lgb_err_code(rc), body ? body : "-");
    if (c.nretry != 2 || c.slept_ms != 7000)
        WHY("Wiederholungen %d, Pause %lu ms (erwartet 2, 7000)", c.nretry, (unsigned long)c.slept_ms);
    free(body);
    body = NULL;
    /* immer 503 -> nach 3 Wiederholungen "busy" (4 Anfragen, 2+5+10 s) */
    mk_reset();
    mk_client(&c);
    mk_add(u, 503, html, 0);
    rc = lgb_get_mem(&c, u, LGB_K_API, 65536, &body, &n);
    if (rc != LGB_E_BUSY || body) WHY("Dauer-503: rc=%s", lgb_err_code(rc));
    if (c.nreq != 4 || c.slept_ms != 17000) WHY("Dauer-503: %d Anfragen, %lu ms", c.nreq, (unsigned long)c.slept_ms);
    /* 429 mit Retry-After 20 -> 20 s Pause */
    mk_reset();
    mk_client(&c);
    r = mk_add(u, 429, NULL, 1);
    r->retry_after = 20;
    mk_add(u, 200, ok, 0);
    rc = lgb_get_mem(&c, u, LGB_K_API, 65536, &body, &n);
    if (rc != LGB_OK || c.slept_ms != 20000) WHY("429: rc=%s Pause %lu", lgb_err_code(rc), (unsigned long)c.slept_ms);
    free(body);
    body = NULL;
    /* 404 -> keine Wiederholung */
    mk_reset();
    mk_client(&c);
    rc = lgb_get_mem(&c, u, LGB_K_API, 65536, &body, &n);
    if (rc != LGB_E_HTTP || c.nreq != 1) WHY("404: rc=%s, %d Anfragen", lgb_err_code(rc), c.nreq);
    /* Groessenlimit */
    mk_reset();
    mk_client(&c);
    mk_add(u, 200, html, 0);
    rc = lgb_get_mem(&c, u, LGB_K_API, 10, &body, &n);
    if (rc != LGB_E_TOOBIG) WHY("Limit: rc=%s", lgb_err_code(rc));
    /* 10-min-Cache: zweiter Abruf ohne Anfrage, Refresh umgeht ihn */
    mk_reset();
    mk_client(&c);
    mk_add(u, 200, ok, 0);
    rc = lgb_get_mem(&c, u, LGB_K_API, 65536, &body, &n);
    free(body);
    body = NULL;
    rc |= lgb_get_mem(&c, u, LGB_K_API, 65536, &body, &n);
    free(body);
    body = NULL;
    if (rc != LGB_OK || c.nreq != 1) WHY("Cache: %d Anfragen statt 1", c.nreq);
    c.no_cache = 1;
    rc = lgb_get_mem(&c, u, LGB_K_API, 65536, &body, &n);
    free(body);
    if (rc != LGB_OK || c.nreq != 2) WHY("Refresh: %d Anfragen statt 2", c.nreq);
    lgb_client_free(&c);
    G_RES("50c gbanana-retry-503", why);
}

static void t_list(int *pass, int *fail)
{
    char why[300] = "";
    static lgb_list_t l;
    lgb_client_t c;
    int rc = lgb_parse_list(kListJson, strlen(kListJson), 0, &l);
    if (rc != LGB_OK || l.n != 2 || l.total != 3) WHY("Liste: rc=%d n=%d total=%d (Tool muss fehlen)", rc, l.n, l.total);
    if (!why[0]) {
        if (l.mods[0].id != 9001 || strcmp(l.mods[0].submitter, "Uploader A") != 0 || l.mods[0].cat_id != 777 ||
            strcmp(l.mods[0].name, "Desert Camo \xC3\x84 Pack") != 0 || l.mods[0].t_mod != 1730100000)
            WHY("Felder Mod 1 (%d, %s, %d, %s)", l.mods[0].id, l.mods[0].submitter, l.mods[0].cat_id, l.mods[0].name);
        if (strcmp(l.mods[0].thumb, "https://images.gamebanana.com/img/ss/mods/220-90_aa.jpg") != 0)
            WHY("Vorschaubild %s", l.mods[0].thumb);
        if (l.mods[1].thumb[0]) WHY("Vorschaubild fremder Host uebernommen");
    }
    rc = lgb_parse_list(kListJson, strlen(kListJson), 777, &l);
    if (rc != LGB_OK || l.n != 1 || l.mods[0].id != 9001) WHY("Kategorie-Filter: n=%d", l.n);
    if (lgb_parse_list("{\"_aRecords\":[", 14, 0, &l) != LGB_E_BADJSON) WHY("kaputtes JSON angenommen");
    /* Abfrage-URL: Spiel, Kategorie, Suche, neutrale Sortierung */
    mk_reset();
    mk_client(&c);
    mk_add("https://gamebanana.com/apiv11/Mod/Index?_nPage=2&_nPerpage=10&_aFilters%5BGeneric_Game%5D=44001"
           "&_aFilters%5BGeneric_Category%5D=777&_aFilters%5BGeneric_Name%5D=contains,desert%20camo"
           "&_sSort=Generic_LatestModified", 200, kListJson, 0);
    rc = lgb_list(&c, 44001, 777, "desert camo", LGB_SORT_UPDATED, 2, &l);
    if (rc != LGB_OK || l.n != 2) WHY("lgb_list: rc=%s n=%d url=%s", lgb_err_code(rc), l.n, g_mk.log[0]);
    if (strcmp(lgb_sort_api(LGB_SORT_DOWNLOADS), "Generic_MostDownloaded") != 0 ||
        strcmp(lgb_sort_api(LGB_SORT_NAME), "Generic_Alphabetically") != 0 ||
        strcmp(lgb_sort_api(LGB_SORT_NEW), "Generic_Newest") != 0) WHY("Sortierschluessel");
    lgb_client_free(&c);
    G_RES("50d gbanana-list", why);
}

static void t_detail(int *pass, int *fail)
{
    char why[300] = "";
    static lgb_detail_t d;
    int rc = lgb_parse_detail(kProfileJson, strlen(kProfileJson), &d), k;
    if (rc != LGB_OK || d.nfiles != 4) WHY("Detail: rc=%d nfiles=%d", rc, d.nfiles);
    if (!why[0]) {
        if (d.files[0].state != LGB_FS_OK || d.files[1].state != LGB_FS_OK) WHY("zip/sbpack nicht installierbar");
        if (d.files[2].state != LGB_FS_SUFFIX) WHY(".rar nicht grau (state %d)", d.files[2].state);
        if (d.files[3].state != LGB_FS_SCAN) WHY("ungescannte Datei angeboten");
        if (lgb_installable_count(&d) != 2) WHY("installierbar %d statt 2", lgb_installable_count(&d));
        k = lgb_newest_file(&d);
        if (k != 1) WHY("Vorauswahl %d statt 1 (neueste installierbare)", k);
        if (strcmp(d.files[0].version, "1.1.0") != 0 || strcmp(d.files[1].version, "1.2.0") != 0)
            WHY("Version aus Namen: %s/%s", d.files[0].version, d.files[1].version);
        if (strcmp(d.files[1].desc, "4x full") != 0) WHY("Dateibeschreibung");
        if (strcmp(d.files[0].url, "https://gamebanana.com/dl/7001") != 0) WHY("Download-URL %s", d.files[0].url);
        if (strcmp(d.license, "This work is licensed under a Creative Commons Attribution 4.0.") != 0)
            WHY("Lizenz '%s'", d.license);
        if (strcmp(d.credits, "Key Authors: Uploader A (Textures), Helper B") != 0) WHY("Credits '%s'", d.credits);
        if (strcmp(d.text, "Line one\nLine & two\n\nBold text\n- first\n- second\nend") != 0)
            WHY("Text '%s'", d.text);
    }
    d.trashed = 1;
    if (lgb_installable_count(&d) != 0 || lgb_newest_file(&d) != -1) WHY("trashed angeboten");
    d.trashed = 0;
    d.withheld = 1;
    if (lgb_installable_count(&d) != 0) WHY("withheld angeboten");
    /* Mod ohne zip/sbpack -> grau */
    {
        static const char j[] = "{\"_idRow\":5,\"_aFiles\":[{\"_idRow\":1,\"_sFile\":\"a.7z\",\"_nFilesize\":5,"
                                "\"_sMd5Checksum\":\"0123456789abcdef0123456789abcdef\",\"_sAnalysisState\":\"done\","
                                "\"_sAnalysisResult\":\"ok\"}]}";
        if (lgb_parse_detail(j, strlen(j), &d) != LGB_OK || lgb_installable_count(&d) != 0) WHY("7z-Mod nicht grau");
    }
    G_RES("50e gbanana-detail-files", why);
}

static void t_game(int *pass, int *fail)
{
    char why[300] = "", cache[1000];
    lgb_client_t c;
    lgb_game_t g;
    time_t now = 1764547200; /* fest */
    int id, m;
    _snprintf_s(cache, sizeof cache, _TRUNCATE, "%s/gb_games.cache", g_gt);
    u8_DeleteFile(cache);
    if (lgb_parse_game_search(kSearchNone, strlen(kSearchNone), kLgbTitles[0], &id, &m) != LGB_OK || m != 0)
        WHY("leer: m=%d", m);
    if (lgb_parse_game_search(kSearchOne, strlen(kSearchOne), kLgbTitles[0], &id, &m) != LGB_OK || m != 1 ||
        id != 44001) WHY("eindeutig SB: m=%d id=%d", m, id);
    if (lgb_parse_game_search(kSearchOne, strlen(kSearchOne), kLgbTitles[1], &id, &m) != LGB_OK || m != 1 ||
        id != 44002) WHY("eindeutig LoC (Satzzeichen): m=%d id=%d", m, id);
    if (lgb_parse_game_search(kSearchAmbig, strlen(kSearchAmbig), kLgbTitles[0], &id, &m) != LGB_OK || m != 2 ||
        id != 0) WHY("mehrdeutig: m=%d id=%d", m, id);
    /* nichts gefunden -> Hinweis, 24 h gecacht */
    mk_reset();
    mk_client(&c);
    mk_add(URL_SEARCH_SB, 200, kSearchNone, 0);
    lgb_resolve_game(&c, 0, 0, cache, now, &g);
    if (g.state != LGB_GS_NONE || g.id != 0 || g.cached || c.nreq != 1) WHY("none: st=%d req=%d", g.state, c.nreq);
    lgb_cache_clear();
    lgb_resolve_game(&c, 0, 0, cache, now + 3600, &g);
    if (g.state != LGB_GS_NONE || !g.cached || c.nreq != 1) WHY("none 2. Oeffnen: cached=%d req=%d", g.cached, c.nreq);
    /* nach 25 h neu suchen -> jetzt eindeutig */
    mk_reset();
    mk_add(URL_SEARCH_SB, 200, kSearchOne, 0);
    lgb_cache_clear();
    lgb_resolve_game(&c, 0, 0, cache, now + 25 * 3600, &g);
    if (g.state != LGB_GS_FOUND || g.id != 44001 || g.cached) WHY("nach 24 h: st=%d id=%d", g.state, g.id);
    lgb_cache_clear();
    lgb_resolve_game(&c, 0, 0, cache, now + 26 * 3600, &g);
    if (g.state != LGB_GS_FOUND || g.id != 44001 || !g.cached || mk_hits(URL_SEARCH_SB) != 1)
        WHY("gefunden 2. Oeffnen: cached=%d anfragen=%d", g.cached, mk_hits(URL_SEARCH_SB));
    /* LoC getrennt (eigene Zeile), mehrdeutig */
    mk_reset();
    mk_add(URL_SEARCH_LOC, 200, kSearchAmbig, 0);
    lgb_resolve_game(&c, 1, 0, cache, now + 26 * 3600, &g);
    if (g.state != LGB_GS_NONE) WHY("LoC (kein exakter Titel): st=%d", g.state);
    if (g.id != 0) WHY("LoC mit ID %d", g.id);
    lgb_cache_clear();
    lgb_resolve_game(&c, 0, 0, cache, now + 27 * 3600, &g);
    if (g.state != LGB_GS_FOUND || !g.cached) WHY("SB-Zeile nach LoC-Schreiben verloren");
    /* mehrdeutig (zwei Spielseiten mit gleichem Titel) -> Hinweis, keine Auswahl */
    u8_DeleteFile(cache);
    mk_reset();
    mk_add(URL_SEARCH_SB, 200, kSearchAmbig, 0);
    lgb_cache_clear();
    lgb_resolve_game(&c, 0, 0, cache, now, &g);
    if (g.state != LGB_GS_AMBIG || g.id != 0) WHY("mehrdeutig: st=%d id=%d", g.state, g.id);
    /* Konfig-ID schlaegt Suche (keine Anfrage) */
    mk_reset();
    c.nreq = 0;
    lgb_resolve_game(&c, 0, 12345, cache, now, &g);
    if (g.state != LGB_GS_CFG || g.id != 12345 || c.nreq != 0) WHY("Konfig-ID: st=%d req=%d", g.state, c.nreq);
    /* Fehler wird nicht gecacht */
    u8_DeleteFile(cache);
    mk_reset();
    mk_add(URL_SEARCH_SB, 503, "x", 0);
    lgb_cache_clear();
    lgb_resolve_game(&c, 0, 0, cache, now, &g);
    if (g.state != LGB_GS_ERR || g.err != LGB_E_BUSY) WHY("Fehler: st=%d err=%d", g.state, g.err);
    if (u8_GetFileAttributes(cache) != INVALID_FILE_ATTRIBUTES) WHY("Fehler gecacht");
    lgb_client_free(&c);
    G_RES("50f gbanana-game-resolve", why);
}

static void t_download(int *pass, int *fail)
{
    char why[300] = "", dst[1000];
    static const char body[] = "0123456789abcdefghij";
    lgb_client_t c;
    lgb_file_t f;
    int rc;
    mk_reset();
    mk_client(&c);
    memset(&f, 0, sizeof f);
    f.id = 42;
    strcpy_s(f.name, sizeof f.name, "a.zip");
    strcpy_s(f.url, sizeof f.url, "https://gamebanana.com/dl/42");
    f.size = 20;
    strcpy_s(f.md5, sizeof f.md5, "00000000000000000000000000000000");
    _snprintf_s(dst, sizeof dst, _TRUNCATE, "%s/dl_test.bin", g_gt);
    mk_add("https://gamebanana.com/dl/42", 200, body, 0);
    rc = lgb_download(&c, &f, dst, 1 << 20, NULL, NULL);
    if (rc != LGB_E_MD5) WHY("MD5-Fehler: rc=%s", lgb_err_code(rc));
    if (u8_GetFileAttributes(dst) != INVALID_FILE_ATTRIBUTES) WHY("Datei nach MD5-Fehler da");
    lgb_md5_buf(body, 20, f.md5);
    f.size = 19;
    rc = lgb_download(&c, &f, dst, 1 << 20, NULL, NULL);
    if (rc != LGB_E_SIZE) WHY("zu gross: rc=%s", lgb_err_code(rc));
    f.size = 21;
    rc = lgb_download(&c, &f, dst, 1 << 20, NULL, NULL);
    if (rc != LGB_E_SIZE) WHY("zu klein: rc=%s", lgb_err_code(rc));
    f.size = 20;
    c.nreq = 0;
    rc = lgb_download(&c, &f, dst, 10, NULL, NULL);
    if (rc != LGB_E_TOOBIG || c.nreq != 0) WHY("Obergrenze: rc=%s req=%d", lgb_err_code(rc), c.nreq);
    rc = lgb_download(&c, &f, dst, 1 << 20, NULL, NULL);
    if (rc != LGB_OK || file_size(dst) != 20) WHY("ok: rc=%s", lgb_err_code(rc));
    f.state = LGB_FS_SCAN;
    c.nreq = 0;
    if (lgb_download(&c, &f, dst, 1 << 20, NULL, NULL) != LGB_E_UNAVAIL || c.nreq) WHY("ungescannt geladen");
    /* MD5-Vektoren (RFC 1321) */
    {
        char h[33];
        lgb_md5_buf("", 0, h);
        if (strcmp(h, "d41d8cd98f00b204e9800998ecf8427e") != 0) WHY("md5('')=%s", h);
        lgb_md5_buf("The quick brown fox jumps over the lazy dog", 43, h);
        if (strcmp(h, "9e107d9d372bb6826bd81d3542a419d6") != 0) WHY("md5(fox)=%s", h);
        lgb_md5_buf("12345678901234567890123456789012345678901234567890123456789012345678901234567890", 80, h);
        if (strcmp(h, "57edf4a22be3c955ac49da2e2107b67a") != 0) WHY("md5(80)=%s", h);
    }
    lgb_client_free(&c);
    G_RES("50g gbanana-download-md5-size", why);
}

static void t_inflate(int *pass, int *fail)
{
    char why[300] = "", p[1000];
    unsigned crc = 0;
    long long n = 0;
    int rc;
    unsigned char *out = (unsigned char *)malloc(VEC2_LEN + 16);
    if (!out) {
        G_FAIL("50h gbanana-inflate", "malloc");
        return;
    }
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/vec1.bin", g_gt);
    put_bytes(p, kVec1, sizeof kVec1);
    rc = lgb_t_inflate(p, (long long)sizeof kVec1, VEC1_LEN, &crc, &n, NULL, 0);
    if (rc != LGB_OK || n != VEC1_LEN || crc != VEC1_CRC) WHY("dynamisch: rc=%d n=%lld crc=%08x", rc, n, crc);
    rc = lgb_t_inflate(p, (long long)sizeof kVec1, VEC1_LEN - 1, &crc, &n, NULL, 0);
    if (rc != LGB_E_BOMB) WHY("mehr als angegeben nicht erkannt (rc=%d)", rc);
    rc = lgb_t_inflate(p, (long long)sizeof kVec1 / 2, VEC1_LEN, &crc, &n, NULL, 0);
    if (rc == LGB_OK && crc == VEC1_CRC) WHY("abgeschnittener Strom angenommen");
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/vec2.bin", g_gt);
    put_bytes(p, kVec2, sizeof kVec2);
    rc = lgb_t_inflate(p, (long long)sizeof kVec2, VEC2_LEN, &crc, &n, out, VEC2_LEN + 16);
    if (rc != LGB_OK || n != VEC2_LEN || crc != VEC2_CRC || lgb_t_crc(out, VEC2_LEN) != VEC2_CRC)
        WHY("Fenster-Umlauf: rc=%d n=%lld crc=%08x", rc, n, crc);
    /* fester Block + stored-Block (Bytegrenze mit vorgelesenen Bits) */
    {
        static const char txt[] = "manifest.json { \"id\": \"t.pack\" } \xC3\xA4\xC3\xB6 0123456789 the end";
        unsigned char enc[512];
        size_t cn;
        int mode;
        for (mode = 1; mode <= 2; mode++) {
            cn = defl((const unsigned char *)txt, strlen(txt), enc, mode);
            put_bytes(p, enc, cn);
            rc = lgb_t_inflate(p, (long long)cn, (long long)strlen(txt), &crc, &n, out, 512);
            if (rc != LGB_OK || n != (long long)strlen(txt) || memcmp(out, txt, strlen(txt)) != 0)
                WHY("fest/stored mode %d: rc=%d n=%lld", mode, rc, n);
        }
    }
    free(out);
    G_RES("50h gbanana-inflate", why);
}

static void t_names(int *pass, int *fail)
{
    char why[300] = "";
    static const char *const bad[] = { "../evil.dds", "/abs.dds", "C:/x.dds", "a/../../b.dds", "x.dds:ads",
                                       "CON.txt", "pack/aux.json", "a\\b.dds", "pack/nul", "lpt1.md", "x./y.dds",
                                       "a//b.dds", "com3", "dir /x.dds" };
    static const char *const good[] = { "pack.sbpack", "my pack/manifest.json", "a/b/c.dds", "README", "con2.txt",
                                        "\xC3\xA4/x.png" };
    static const char *const deny[] = { "run.exe", "x.dll", "a.bat", "s.ps1", "j.js", "v.vbs", "x.cmd", "l.lnk",
                                        "x.scr", "a.zip", "b.7z", "README.html", "x.sbpack.exe", "noext" };
    size_t i;
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        if (lgb_entry_name_ok(bad[i])) WHY("unsicher erlaubt: %s", bad[i]);
    }
    for (i = 0; i < sizeof good / sizeof good[0]; i++) {
        if (!lgb_entry_name_ok(good[i])) WHY("sicher abgelehnt: %s", good[i]);
    }
    for (i = 0; i < sizeof deny / sizeof deny[0]; i++) {
        if (lgb_outer_suffix_ok(deny[i])) WHY("Endung erlaubt: %s", deny[i]);
    }
    if (!lgb_outer_suffix_ok("a/LICENSE") || !lgb_outer_suffix_ok("x.SBPACK") || !lgb_outer_suffix_ok("p/t.dds"))
        WHY("erlaubte Endung abgelehnt");
    G_RES("50i gbanana-entry-rules", why);
}

/* Fixture-Pack (Ordner) mit Version ver und Spiel game_json */
int lgb_t_mk_pack(const char *base, const char *name, const char *id, const char *ver, const char *game_json,
                  char *dir, size_t cap)
{
    char mp[1100], buf[8192], *v;
    FILE *f = NULL;
    size_t n;
    _snprintf_s(dir, cap, _TRUNCATE, "%s/%s", base, name);
    packs_fixture_rm(dir);
    if (!packs_fixture_green(dir, id, "00112233445566aa", game_json)) {
        return 0;
    }
    if (strcmp(ver, "1.0.0") == 0) {
        return 1;
    }
    _snprintf_s(mp, sizeof mp, _TRUNCATE, "%s/manifest.json", dir);
    if (u8_fopen_s(&f, mp, "rb") != 0 || !f) {
        return 0;
    }
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    v = strstr(buf, "\"1.0.0\"");
    if (!v) {
        return 0;
    }
    {
        static char out[8300];
        _snprintf_s(out, sizeof out, _TRUNCATE, "%.*s\"%s\"%s", (int)(v - buf), buf, ver, v + 7);
        return put_bytes(mp, out, strlen(out));
    }
}

/* .zip mit einem .sbpack (fuer den GUI-Test: Download-Fixture) */
int lgb_t_zip_sbpack(const char *zpath, const char *inner_name, const char *sbpack, int deflate)
{
    zb_t zb;
    if (!zb_open(&zb, zpath)) {
        return 0;
    }
    zb_add(&zb, "README.txt", "Fixture pack (W650 selftest)", 28, deflate ? 1 : 0);
    zb_add_file(&zb, inner_name, sbpack, deflate ? 2 : 0);
    zb_close(&zb);
    return 1;
}

static void t_prepare(int *pass, int *fail)
{
    char why[300] = "", dir[1000], sb[1100], z[1100], work[1000], out[1200], det[600], mf[1100], dds[1100];
    char h1[33], h2[33];
    lgb_limits_t lim;
    zb_t zb;
    int rc;
    sb_pack_info_t inf;
    char reason[64], detail[300];
    lgb_limits_default(&lim, 0);
    _snprintf_s(work, sizeof work, _TRUNCATE, "%s/work", g_gt);
    CreateDirectoryA(work, NULL);
    if (!lgb_t_mk_pack(g_gt, "pk_a", "test.alpha", "1.0.0", "{ \"family\": \"steel-battalion\" }", dir, sizeof dir)) {
        G_FAIL("50j gbanana-prepare", "Fixture");
        return;
    }
    _snprintf_s(sb, sizeof sb, _TRUNCATE, "%s/alpha.sbpack", g_gt);
    packs_fixture_zip(dir, sb);
    _snprintf_s(mf, sizeof mf, _TRUNCATE, "%s/manifest.json", dir);
    _snprintf_s(dds, sizeof dds, _TRUNCATE, "%s/t.dds", dir);
    /* 1 .sbpack direkt */
    rc = lgb_prepare(sb, "alpha-1.0.0.sbpack", work, &lim, out, sizeof out, det, sizeof det, NULL);
    if (rc != LGB_OK || strcmp(out, sb) != 0) WHY("sbpack direkt: rc=%s", lgb_err_code(rc));
    /* 2 .zip mit einem .sbpack (+ README, Systemreste), deflate fest+stored */
    _snprintf_s(z, sizeof z, _TRUNCATE, "%s/outer1.zip", g_gt);
    zb_open(&zb, z);
    zb_add(&zb, "README.txt", "readme", 6, 1);
    zb_add(&zb, "__MACOSX/._alpha.sbpack", "junk", 4, 0);
    zb_add_file(&zb, "alpha/alpha.sbpack", sb, 2);
    zb_close(&zb);
    rc = lgb_prepare(z, "alpha-1.0.0.zip", work, &lim, out, sizeof out, det, sizeof det, NULL);
    lgb_md5_file(sb, h1);
    lgb_md5_file(out, h2);
    if (rc != LGB_OK || strcmp(h1, h2) != 0) WHY("zip+sbpack: rc=%s %s", lgb_err_code(rc), det);
    /* 3 .zip mit Ordner-Pack (manifest deflate, dds stored) -> gepacktes .sbpack, gruen */
    _snprintf_s(z, sizeof z, _TRUNCATE, "%s/outer2.zip", g_gt);
    zb_open(&zb, z);
    zb_add(&zb, "LICENSE", "CC0", 3, 0);
    zb_add_file(&zb, "Alpha Pack/manifest.json", mf, 1);
    zb_add_file(&zb, "Alpha Pack/t.dds", dds, 0);
    zb_close(&zb);
    rc = lgb_prepare(z, "alpha.zip", work, &lim, out, sizeof out, det, sizeof det, NULL);
    if (rc != LGB_OK) {
        WHY("Ordner-Pack: rc=%s %s", lgb_err_code(rc), det);
    } else {
        char acp[1200];
        u8_to_acp(out, acp, sizeof acp);
        if (sb_pack_check(acp, NULL, reason, sizeof reason, detail, sizeof detail) != 2)
            WHY("Ordner-Pack nicht gruen: %s %s", reason, detail);
        if (!sb_pack_info(acp, &inf) || strcmp(inf.id, "test.alpha") != 0 || strcmp(inf.version, "1.0.0") != 0 ||
            strcmp(inf.family, "steel-battalion") != 0) WHY("Info: %s %s %s", inf.id, inf.version, inf.family);
    }
    /* 4 Zip-Slip */
    zb_open(&zb, z);
    zb_add(&zb, "../evil/manifest.json", "{}", 2, 0);
    zb_close(&zb);
    rc = lgb_prepare(z, "x.zip", work, &lim, out, sizeof out, det, sizeof det, NULL);
    if (rc != LGB_E_UNSAFE) WHY("Zip-Slip: rc=%s", lgb_err_code(rc));
    /* 5 verbotene Endung */
    zb_open(&zb, z);
    zb_add_file(&zb, "p/manifest.json", mf, 0);
    zb_add(&zb, "p/setup.exe", "MZ", 2, 0);
    zb_close(&zb);
    rc = lgb_prepare(z, "x.zip", work, &lim, out, sizeof out, det, sizeof det, NULL);
    if (rc != LGB_E_DENY || strcmp(det, "p/setup.exe") != 0) WHY("exe: rc=%s det=%s", lgb_err_code(rc), det);
    /* 6 ZIP-Bombe: Verhaeltnis, Eintragszahl, Gesamtgroesse */
    zb_open(&zb, z);
    zb_raw(&zb, "p/t.dds", 8, 0, "\x03\x00", 2, 200u * 1024u * 1024u, 0, 0);
    zb_add_file(&zb, "p/manifest.json", mf, 0);
    zb_close(&zb);
    rc = lgb_prepare(z, "x.zip", work, &lim, out, sizeof out, det, sizeof det, NULL);
    if (rc != LGB_E_BOMB) WHY("Bombe Verhaeltnis: rc=%s", lgb_err_code(rc));
    {
        lgb_limits_t l2 = lim;
        int i;
        l2.max_entries = 3;
        zb_open(&zb, z);
        for (i = 0; i < 5; i++) {
            char nm[32];
            _snprintf_s(nm, sizeof nm, _TRUNCATE, "r%d.txt", i);
            zb_add(&zb, nm, "x", 1, 0);
        }
        zb_close(&zb);
        rc = lgb_prepare(z, "x.zip", work, &l2, out, sizeof out, det, sizeof det, NULL);
        if (rc != LGB_E_BOMB) WHY("Bombe Eintraege: rc=%s", lgb_err_code(rc));
        l2 = lim;
        l2.max_total = 100;
        zb_open(&zb, z);
        zb_add_file(&zb, "p/manifest.json", mf, 0);
        zb_close(&zb);
        rc = lgb_prepare(z, "x.zip", work, &l2, out, sizeof out, det, sizeof det, NULL);
        if (rc != LGB_E_BOMB) WHY("Bombe Gesamtgroesse: rc=%s", lgb_err_code(rc));
    }
    /* 7 7z / rar */
    put_bytes(z, "7z\xBC\xAF\x27\x1C\x00\x04xxxxxxxx", 16);
    rc = lgb_prepare(z, "x.zip", work, &lim, out, sizeof out, det, sizeof det, NULL);
    if (rc != LGB_E_FORMAT) WHY("7z: rc=%s", lgb_err_code(rc));
    put_bytes(z, "Rar!\x1A\x07\x01\x00xxxxxxxx", 16);
    rc = lgb_prepare(z, "x.zip", work, &lim, out, sizeof out, det, sizeof det, NULL);
    if (rc != LGB_E_FORMAT) WHY("rar: rc=%s", lgb_err_code(rc));
    /* 8 zwei Packs / kein Pack */
    zb_open(&zb, z);
    zb_add_file(&zb, "a.sbpack", sb, 0);
    zb_add_file(&zb, "b/manifest.json", mf, 0);
    zb_close(&zb);
    rc = lgb_prepare(z, "x.zip", work, &lim, out, sizeof out, det, sizeof det, NULL);
    if (rc != LGB_E_MULTI) WHY("zwei Packs: rc=%s", lgb_err_code(rc));
    zb_open(&zb, z);
    zb_add(&zb, "README.md", "hi", 2, 0);
    zb_close(&zb);
    rc = lgb_prepare(z, "x.zip", work, &lim, out, sizeof out, det, sizeof det, NULL);
    if (rc != LGB_E_NOPACK) WHY("kein Pack: rc=%s", lgb_err_code(rc));
    /* 9 CRC falsch */
    zb_open(&zb, z);
    zb_raw(&zb, "p/manifest.json", 0, 0x12345678u, "{}", 2, 2, 0, 0);
    zb_close(&zb);
    rc = lgb_prepare(z, "x.zip", work, &lim, out, sizeof out, det, sizeof det, NULL);
    if (rc != LGB_E_ZIP) WHY("CRC: rc=%s", lgb_err_code(rc));
    /* 10 Symlink wird ignoriert (Ziel nicht entpackt), Rest ok */
    zb_open(&zb, z);
    zb_raw(&zb, "link.sbpack", 0, lgb_t_crc("/etc/passwd", 11), "/etc/passwd", 11, 11, 0120777u << 16, 1);
    zb_add_file(&zb, "alpha.sbpack", sb, 0);
    zb_close(&zb);
    rc = lgb_prepare(z, "x.zip", work, &lim, out, sizeof out, det, sizeof det, NULL);
    if (rc != LGB_OK) WHY("Symlink: rc=%s (Link haette ignoriert werden muessen)", lgb_err_code(rc));
    G_RES("50j gbanana-prepare", why);
}

static void t_origin(int *pass, int *fail)
{
    char why[300] = "", p[1000];
    lgb_origin_t o, r;
    static lgb_detail_t d;
    memset(&o, 0, sizeof o);
    o.mod_id = 9001;
    o.file_id = 7001;
    o.t_file = 1730000000;
    strcpy_s(o.md5, sizeof o.md5, "0123456789abcdef0123456789abcdef");
    strcpy_s(o.file_name, sizeof o.file_name, "desert \"camo\".zip");
    strcpy_s(o.pack_id, sizeof o.pack_id, "desert.camo");
    strcpy_s(o.pack_version, sizeof o.pack_version, "1.1.0");
    o.installed = 1764547200;
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/desert.camo.sbpack", g_gt);
    if (!lgb_origin_write(p, &o) || !lgb_origin_read(p, &r)) {
        WHY("Herkunft schreiben/lesen");
    } else if (memcmp(&o, &r, sizeof o) != 0) {
        WHY("Herkunft Rundlauf (%s/%s)", r.file_name, r.pack_version);
    }
    lgb_parse_detail(kProfileJson, strlen(kProfileJson), &d);
    if (lgb_update_file(&o, &d) != 1) WHY("Update nicht erkannt (%d)", lgb_update_file(&o, &d));
    o.file_id = 7002;
    o.t_file = 1730100000;
    if (lgb_update_file(&o, &d) != -1) WHY("aktuelle Datei als Update");
    o.file_id = 7001;
    o.t_file = 1730000000;
    d.trashed = 1;
    if (lgb_update_file(&o, &d) != -1) WHY("Update aus trashed");
    d.trashed = 0;
    d.files[1].state = LGB_FS_SCAN;
    if (lgb_update_file(&o, &d) != -1) WHY("Update aus ungescannter Datei");
    if (lgb_ver_cmp("1.2.0", "1.10.0") >= 0 || lgb_ver_cmp("1.0", "1.0.0") != 0 || lgb_ver_cmp("2.0.0", "1.9.9") <= 0 ||
        lgb_ver_cmp("1.0.0-beta", "1.0.0") >= 0 || lgb_ver_cmp("v1.2", "1.2") != 0 || lgb_ver_cmp("1.0.1", "1.0") <= 0)
        WHY("Versionsvergleich");
    if (lgb_install_decide(0, NULL, NULL, "1.0.0", "a") != LGB_INST_NEW ||
        lgb_install_decide(1, "1.0.0", "a", "1.1.0", "b") != LGB_INST_UPGRADE ||
        lgb_install_decide(1, "1.1.0", "a", "1.0.0", "b") != LGB_INST_DOWNGRADE ||
        lgb_install_decide(1, "1.0.0", "abc", "1.0.0", "ABC") != LGB_INST_SAME ||
        lgb_install_decide(1, "1.0.0", "abc", "1.0.0", "def") != LGB_INST_REINSTALL) WHY("Entscheidung id/Version");
    G_RES("50k gbanana-origin-update", why);
}

void lgb_selftest(int *pass, int *fail)
{
    char tmp[700];
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(g_gt, sizeof g_gt, _TRUNCATE, "%ssb_w650_gb%lu", tmp, GetCurrentProcessId());
    packs_fixture_rm(g_gt);
    CreateDirectoryA(g_gt, NULL);
    t_hosts(pass, fail);
    t_redirect(pass, fail);
    t_retry(pass, fail);
    t_list(pass, fail);
    t_detail(pass, fail);
    t_game(pass, fail);
    t_download(pass, fail);
    t_inflate(pass, fail);
    t_names(pass, fail);
    t_prepare(pass, fail);
    t_origin(pass, fail);
    lgb_cache_clear();
    packs_fixture_rm(g_gt);
}
