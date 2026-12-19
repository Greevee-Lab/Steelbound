/* launcher_hangar.c - W897 HANGAR 2a: Kern ohne Fenster (Beschreibung launcher_hangar.h). Pfade nur aus dem
 * Spielstandordner + festen Namen + geprueftem Gamertag; Ordner/Dateien mit Reparse Point werden weder gelesen noch
 * beschrieben. ASCII-Quelltext. */
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "launcher_hangar.h"
#include "launcher_wpreset.h"
#include "loc_wpreset_file.h"
#include "launcher_gbanana.h"
#include "launcher_testhooks.h" /* W939 V2: g_hg_test_fail_write (nur Test-Launcher) */

#define HG_TITLE L"TDATA\\43430009"
#define HG_ORIG_DIR L"_hangar"
#define HG_ORIG_FILE L"origins.txt"
#define HG_BKDIR L"_backup"
#define HG_BKPFX L"hangar-"
#define HG_ROM_MAGIC "SBHGFAC1"
#define HG_ROM_FILE_SIZE (8 + HG_NVT * HG_NPAT * HG_ENT + HG_NVT * HG_NPART + 8)

static hg_newp_fn s_newp;

void hg_set_newp_fn(const hg_newp_fn *f)
{
    if (f) s_newp = *f;
    else memset(&s_newp, 0, sizeof s_newp);
}

/* ------------------------------------------------------------------ Dateien */
static int is_reparse_w(const wchar_t *p)
{
    const DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
}

static int rd_file(const wchar_t *p, uint8_t *buf, size_t cap, size_t *got)
{
    FILE *f = NULL;
    *got = 0;
    if (is_reparse_w(p) || _wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    *got = fread(buf, 1, cap, f);
    fclose(f);
    return 1;
}

static int wr_atomic(const wchar_t *p, const void *d, size_t n)
{
    return lwj_write_atomic(p, d, n) == 0;
}

static int exists_w(const wchar_t *p)
{
    return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}

/* ------------------------------------------------------------------ Werkstabelle */
static uint32_t u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* VA -> Dateioffset, nur innerhalb der Rohdaten eines Abschnitts (keine .bss-Nullen) */
static int xbe_off(const uint8_t *x, size_t n, uint32_t va, size_t len, size_t *off)
{
    uint32_t base, ns, sh, i;
    if (n < 0x178 || memcmp(x, "XBEH", 4) != 0) return 0;
    base = u32le(x + 0x104);
    ns = u32le(x + 0x11C);
    sh = u32le(x + 0x120);
    if (sh < base || ns == 0 || ns > 64) return 0;
    for (i = 0; i < ns; i++) {
        const uint64_t ho = (uint64_t)(sh - base) + (uint64_t)i * 56u;
        uint32_t sva, raw, rs;
        if (ho + 56 > n) return 0;
        sva = u32le(x + ho + 4);
        raw = u32le(x + ho + 12);
        rs = u32le(x + ho + 16);
        if (va >= sva && (uint64_t)va + len <= (uint64_t)sva + rs) {
            const uint64_t o = (uint64_t)raw + (va - sva);
            if (o + len > n) return 0;
            *off = (size_t)o;
            return 1;
        }
    }
    return 0;
}

static int rom_plausible(const hg_rom_t *r)
{
    int vt, p, k, withparts = 0, all4 = 1;
    for (vt = 0; vt < HG_NVT; vt++) {
        int any = 0;
        for (k = 0; k < HG_NPART; k++) {
            if (r->parts[vt][k] > 1) return 0;
            any |= r->parts[vt][k];
        }
        withparts += any;
        if (lcs_vt_ok(vt) && vt < 32 && !(r->parts[vt][0] && r->parts[vt][1] && r->parts[vt][2] && r->parts[vt][4]))
            all4 = 0;
        for (p = 0; p < HG_NPAT; p++)
            for (k = 0; k < 33; k++) {
                float f;
                memcpy(&f, r->fac[vt][p] + k * 4, 4);
                if (!(f >= 0.0f && f <= 1.0f)) return 0;
            }
    }
    return withparts == 31 && all4;
}

int hg_rom_from_xbe(const uint8_t *xbe, size_t n, hg_rom_t *r)
{
    size_t of, op;
    int vt, k;
    memset(r, 0, sizeof *r);
    /* LoC 1.0 (World-Disc 43430009): Werksfarben 0x2811D0 (35 x 4 x 0x84), Teile je VT 0x251BD0 (35 x 11 x u32);
     * Fundstellen VT_COLORS.md §1/§3 - die Werte selbst kommen nur aus der Datei des Nutzers */
    if (!xbe_off(xbe, n, 0x2811D0u, HG_NVT * HG_NPAT * HG_ENT, &of) || !xbe_off(xbe, n, 0x251BD0u, HG_NVT * HG_NPART * 4, &op))
        return -1;
    memcpy(r->fac, xbe + of, sizeof r->fac);
    for (vt = 0; vt < HG_NVT; vt++)
        for (k = 0; k < HG_NPART; k++) {
            const uint32_t v = u32le(xbe + op + ((size_t)vt * HG_NPART + (size_t)k) * 4);
            if (v > 1) {
                memset(r, 0, sizeof *r);
                return -1;
            }
            r->parts[vt][k] = (uint8_t)v;
        }
    if (!rom_plausible(r)) {
        memset(r, 0, sizeof *r);
        return -1;
    }
    r->ok = 1;
    return 0;
}

int hg_rom_save(const wchar_t *path, const hg_rom_t *r)
{
    uint8_t *b;
    uint64_t h;
    int rc;
    if (!r->ok) return -1;
    b = (uint8_t *)malloc(HG_ROM_FILE_SIZE);
    if (!b) return -1;
    memcpy(b, HG_ROM_MAGIC, 8);
    memcpy(b + 8, r->fac, sizeof r->fac);
    memcpy(b + 8 + sizeof r->fac, r->parts, sizeof r->parts);
    h = lwpf_fnv(b, HG_ROM_FILE_SIZE - 8);
    memcpy(b + HG_ROM_FILE_SIZE - 8, &h, 8);
    rc = wr_atomic(path, b, HG_ROM_FILE_SIZE) ? 0 : -1;
    free(b);
    return rc;
}

int hg_rom_load(const wchar_t *path, hg_rom_t *r)
{
    uint8_t *b = (uint8_t *)malloc(HG_ROM_FILE_SIZE + 1);
    size_t n = 0;
    uint64_t h;
    int ok = 0;
    memset(r, 0, sizeof *r);
    if (!b) return -1;
    if (rd_file(path, b, HG_ROM_FILE_SIZE + 1, &n) && n == HG_ROM_FILE_SIZE && !memcmp(b, HG_ROM_MAGIC, 8)) {
        memcpy(&h, b + HG_ROM_FILE_SIZE - 8, 8);
        if (h == lwpf_fnv(b, HG_ROM_FILE_SIZE - 8)) {
            memcpy(r->fac, b + 8, sizeof r->fac);
            memcpy(r->parts, b + 8 + sizeof r->fac, sizeof r->parts);
            ok = rom_plausible(r);
        }
    }
    free(b);
    if (!ok) {
        memset(r, 0, sizeof *r);
        return -1;
    }
    r->ok = 1;
    return 0;
}

/* ------------------------------------------------------------------ Piloten */
static int tag_ok(const char *t) /* wie der Client (ll_folder_tag_ok): 1..15 Zeichen A-Z a-z 0-9 Leerzeichen */
{
    size_t i, n = strlen(t);
    if (n < 1 || n > 15 || t[0] == ' ' || t[n - 1] == ' ') return 0;
    for (i = 0; i < n; i++)
        if (!((t[i] >= 'A' && t[i] <= 'Z') || (t[i] >= 'a' && t[i] <= 'z') || (t[i] >= '0' && t[i] <= '9') || t[i] == ' '))
            return 0;
    return 1;
}

int hg_live_tag(const wchar_t *hdd, uint32_t account, char tag[16])
{
    wchar_t p[700];
    uint8_t buf[4097];
    size_t n;
    char want[24], *s, *e;
    tag[0] = 0;
    if (!account) return 0;
    _snwprintf_s(p, 700, _TRUNCATE, L"%s\\steelbound_live.txt", hdd);
    if (!rd_file(p, buf, sizeof buf - 1, &n)) return 0;
    buf[n] = 0;
    _snprintf_s(want, sizeof want, _TRUNCATE, "a%u ", account);
    for (s = (char *)buf; s && *s; s = e ? e + 1 : NULL) {
        e = strchr(s, '\n');
        if (e) *e = 0;
        if (!strncmp(s, want, strlen(want))) {
            char t[64];
            strncpy_s(t, sizeof t, s + strlen(want), _TRUNCATE);
            t[strcspn(t, "\r")] = 0;
            if (tag_ok(t)) {
                strcpy_s(tag, 16, t);
                return 1;
            }
        }
    }
    return 0;
}

static void pilot_name(const uint8_t *d, char out[20])
{
    const uint8_t *s = d + LWPF_HDR + 0x12A44 + 0x28;
    int i, n = 0;
    for (i = 0; i < 16 && s[i]; i++) out[n++] = (s[i] >= 0x20 && s[i] < 0x7F) ? (char)s[i] : '?';
    out[n] = 0;
    while (n > 0 && out[n - 1] == ' ') out[--n] = 0;
}

int hg_pilots_load(const wchar_t *hdd, const char *tag, hg_pilot_t *p, int cap)
{
    static const wchar_t *const kFile[3] = { L"CAMPUSER", L"LIVEUSER", L"LINKUSER" };
    static const char *const kSfx[3] = { "CAMP", "FREE", NULL };
    int m, n = 0;
    memset(p, 0, sizeof *p * (size_t)cap);
    for (m = 0; m < 3 && n < cap; m++) {
        wchar_t dir[160], path[900], dabs[800];
        uint8_t *b;
        size_t got = 0;
        if (kSfx[m]) {
            wchar_t wt[20];
            if (!tag || !tag_ok(tag)) continue;
            MultiByteToWideChar(CP_UTF8, 0, tag, -1, wt, 20);
            _snwprintf_s(dir, 160, _TRUNCATE, HG_TITLE L"\\%s%S", wt, kSfx[m]);
        } else {
            wcscpy_s(dir, 160, HG_TITLE L"\\SYSTEMLINK");
        }
        _snwprintf_s(dabs, 800, _TRUNCATE, L"%s\\%s", hdd, dir);
        _snwprintf_s(path, 900, _TRUNCATE, L"%s\\%s", dabs, kFile[m]);
        if (!exists_w(path)) continue;
        _snwprintf_s(p[n].rel, 160, _TRUNCATE, L"%s\\%s", dir, kFile[m]);
        p[n].mode = m;
        b = (uint8_t *)malloc(LWPF_SIZE + 1);
        if (b && !is_reparse_w(dabs) && rd_file(path, b, LWPF_SIZE + 1, &got) && lwpf_check(b, got) == LWPF_OK) {
            p[n].d = b;
            p[n].fnv = lwpf_fnv(b, LWPF_SIZE);
            pilot_name(b, p[n].name);
        } else {
            free(b);
            p[n].foreign = 1;
        }
        if (!p[n].name[0]) strcpy_s(p[n].name, sizeof p[n].name, "?");
        n++;
    }
    return n;
}

void hg_pilots_free(hg_pilot_t *p, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        free(p[i].d);
        p[i].d = NULL;
    }
}

uint8_t *hg_pat(uint8_t *d, int vt, int pat)
{
    return d + LWPF_HDR + HG_COL_OFF + ((size_t)vt * HG_NPAT + (size_t)pat) * HG_ENT;
}

const uint8_t *hg_patc(const uint8_t *d, int vt, int pat)
{
    return d + LWPF_HDR + HG_COL_OFF + ((size_t)vt * HG_NPAT + (size_t)pat) * HG_ENT;
}

int hg_vt_has_sets(int vt)
{
    lwp_vt v;
    return vt >= 0 && vt < 32 && lwp_vt_from_rom(vt, &v);
}

void hg_sets_read(const uint8_t *d, int vt, lwp_entry e[3], int ok[3])
{
    const uint8_t *blk = d + LWPF_HDR + LWP_OFF + (size_t)vt * LWP_VT_BYTES;
    lwp_vt v;
    int t, s;
    memset(e, 0, sizeof(lwp_entry) * 3);
    ok[0] = ok[1] = ok[2] = 0;
    if (!lwp_vt_from_rom(vt, &v)) return;
    for (t = 0; t < 3; t++) {
        const uint8_t *p = blk + t * LWP_SET_U16 * 2;
        uint16_t idx[6], ti, chk[6], tc;
        int good = 1;
        e[t].vt = (uint8_t)vt;
        e[t].type = (uint8_t)t;
        for (s = 0; s < 6; s++) {
            const int b = s < 3 ? 0 : 1;
            memcpy(&idx[s], p + s * 2, 2);
            if (idx[s] >= v.n[b] || v.list[b][idx[s]] == 0xFE) good = 0;
            else e[t].w[s] = v.list[b][idx[s]];
        }
        memcpy(&ti, p + LWP_TANK_FIELD * 2, 2);
        if (ti >= v.n[2] || v.list[2][ti] == 0xFE) good = 0;
        else e[t].tank = v.list[2][ti];
        if (good && lwp_build(&e[t], &v, chk, &tc, NULL, 0) && !memcmp(chk, idx, sizeof idx) && tc == ti) ok[t] = 1;
    }
}

/* Werks-Ausruestung (FUN_00127050): alle Saetze = 0x2810B0[vt] als Index der Liste, Tank-Index 0 */
int hg_set_factory(const uint8_t *d, int vt, int type)
{
    const uint8_t *p = d + LWPF_HDR + LWP_OFF + (size_t)vt * LWP_VT_BYTES + (size_t)type * LWP_SET_U16 * 2;
    lwp_vt v;
    int s;
    uint16_t x;
    if (type < 0 || type > 2 || !lwp_vt_from_rom(vt, &v)) return 1;
    for (s = 0; s < 6; s++) {
        const int k = lwp_index(v.list[s < 3 ? 0 : 1], v.n[s < 3 ? 0 : 1], v.factory[s]);
        memcpy(&x, p + s * 2, 2);
        if (k < 0 || x != (uint16_t)k) return 0;
    }
    memcpy(&x, p + LWP_TANK_FIELD * 2, 2);
    return x == 0;
}

int hg_sets_factory(const uint8_t *d, int vt)
{
    return hg_set_factory(d, vt, 0) && hg_set_factory(d, vt, 1) && hg_set_factory(d, vt, 2);
}

uint64_t hg_sets_hash(const uint8_t *d, int vt)
{
    return lwpf_fnv(d + LWPF_HDR + LWP_OFF + (size_t)vt * LWP_VT_BYTES, 3 * LWP_SET_U16 * 2);
}

int hg_pat_factory(const hg_rom_t *r, const uint8_t *d, int vt, int pat)
{
    const uint8_t *p = hg_patc(d, vt, pat);
    if (!r || !r->ok) return 0;
    return !memcmp(p, r->fac[vt][0], HG_ENT) || !memcmp(p, r->fac[vt][pat], HG_ENT);
}

void hg_part_hls(const uint8_t *pat, int part, float hls[3])
{
    memcpy(hls, pat + part * 12, 12);
}

void hg_pat_to_lcs(const hg_rom_t *r, const uint8_t *pat, int vt, int p, lcs_pat *out)
{
    int k, i;
    memset(out, 0, sizeof *out);
    for (k = 0; k < HG_NPART; k++) {
        float f[3];
        const int fac = r && r->ok &&
                        (!memcmp(pat + k * 12, r->fac[vt][p] + k * 12, 12) || !memcmp(pat + k * 12, r->fac[vt][0] + k * 12, 12));
        if (fac) {
            out->p[k].fac = 1;
            continue;
        }
        memcpy(f, pat + k * 12, 12);
        for (i = 0; i < 3; i++) (&out->p[k].h)[i] = (uint8_t)lcs_f2n(f[i]);
    }
}

void hg_lcs_to_pat(const hg_rom_t *r, const lcs_pat *in, int vt, int p, uint8_t out[HG_ENT])
{
    int k, i;
    for (k = 0; k < HG_NPART; k++) {
        if (in->p[k].fac) {
            if (r && r->ok) memcpy(out + k * 12, r->fac[vt][p] + k * 12, 12);
            continue; /* ohne Werkstabelle bleibt der bisherige Wert (die Oberflaeche sperrt diesen Fall) */
        }
        for (i = 0; i < 3; i++) {
            const float f = lcs_n2f((&in->p[k].h)[i]);
            memcpy(out + k * 12 + i * 4, &f, 4);
        }
    }
}

/* ------------------------------------------------------------------ Herkunft */
static const char *const kOrig[HG_O_N] = { "factory", "own", "game", "made", "file", "mod", "incl" };

const char *hg_origin_tag(int origin)
{
    return origin >= 0 && origin < HG_O_N ? kOrig[origin] : "own";
}

int hg_origin_from_tag(const char *t)
{
    int i;
    for (i = 0; i < HG_O_N; i++)
        if (!strcmp(t, kOrig[i])) return i;
    return -1;
}

static void orig_path(const wchar_t *hdd, wchar_t *dir, size_t dcap, wchar_t *file, size_t fcap)
{
    _snwprintf_s(dir, dcap, _TRUNCATE, L"%s\\" HG_ORIG_DIR, hdd);
    _snwprintf_s(file, fcap, _TRUNCATE, L"%s\\" HG_ORIG_DIR L"\\" HG_ORIG_FILE, hdd);
}

static int rel_ok(const wchar_t *rel)
{
    return !wcsncmp(rel, HG_TITLE L"\\", wcslen(HG_TITLE) + 1) && !wcsstr(rel, L"..") && !wcschr(rel, L'/') &&
           !wcschr(rel, L':');
}

/* R1 SOLLTE 4: auf hoechstens lim Byte kuerzen, nur an UTF-8-Zeichengrenzen; ein schon abgeschnittenes
 * (unvollstaendiges) Zeichen am Ende faellt weg, vollstaendige bleiben */
void hg_u8_cut(char *s, size_t lim)
{
    size_t n = strlen(s), i;
    if (n > lim) {
        n = lim;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
        s[n] = 0;
    }
    i = n;
    while (i > 0 && n - i < 4 && ((unsigned char)s[i - 1] & 0xC0) == 0x80) i--;
    if (i > 0 && (unsigned char)s[i - 1] >= 0xC0) {
        const unsigned char c = (unsigned char)s[i - 1];
        const size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        if (n - (i - 1) < need) s[i - 1] = 0;
    }
}

static void clean_label(const char *in, char *out, size_t cap)
{
    size_t i, n = 0;
    for (i = 0; in[i] && n + 1 < cap && n < 80; i++) out[n++] = (unsigned char)in[i] < 0x20 ? ' ' : in[i];
    out[n] = 0;
    hg_u8_cut(out, n); /* keine halben UTF-8-Zeichen am Ende */
}

int hg_orig_load(const wchar_t *hdd, hg_orig_t *o, int cap)
{
    wchar_t dir[700], p[760];
    FILE *f = NULL;
    char line[1024];
    int n = 0;
    orig_path(hdd, dir, 700, p, 760);
    if (is_reparse_w(dir) || is_reparse_w(p) || _wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    while (n < cap && fgets(line, sizeof line, f)) {
        char *fld[8], *s = line;
        int k;
        unsigned long long h;
        hg_orig_t *r = &o[n];
        line[strcspn(line, "\r\n")] = 0;
        for (k = 0; k < 8; k++) {
            fld[k] = s;
            s = s ? strchr(s, '\t') : NULL;
            if (s) *s++ = 0;
        }
        if (!fld[7] || strcmp(fld[0], "O1") != 0) continue;
        memset(r, 0, sizeof *r);
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, fld[1], -1, r->rel, 160) || !rel_ok(r->rel)) continue;
        r->vt = atoi(fld[2]);
        r->slot = atoi(fld[3]);
        r->origin = hg_origin_from_tag(fld[4]);
        if (r->vt < 0 || r->vt >= 32 || r->slot < 0 || r->slot > HG_SLOT_WS || r->origin < HG_O_GAME) continue;
        if (strlen(fld[5]) >= HG_REF || sscanf_s(fld[6], "%llx", &h) != 1) continue;
        strcpy_s(r->ref, sizeof r->ref, fld[5]);
        r->h = h;
        if (!lwj_text_ok(fld[7], 80)) continue;
        strcpy_s(r->label, sizeof r->label, fld[7]);
        n++;
    }
    fclose(f);
    return n;
}

int hg_orig_save(const wchar_t *hdd, const hg_orig_t *o, int n)
{
    wchar_t dir[700], p[760];
    char *buf;
    size_t cap = (size_t)n * 600 + 16, len = 0;
    int i, rc;
    orig_path(hdd, dir, 700, p, 760);
    if (is_reparse_w(dir)) return -1;
    CreateDirectoryW(dir, NULL);
    buf = (char *)malloc(cap);
    if (!buf) return -1;
    buf[0] = 0;
    for (i = 0; i < n; i++) {
        char r8[400];
        int w;
        if (!WideCharToMultiByte(CP_UTF8, 0, o[i].rel, -1, r8, (int)sizeof r8, NULL, NULL)) continue;
        w = _snprintf_s(buf + len, cap - len, _TRUNCATE, "O1\t%s\t%d\t%d\t%s\t%s\t%016llx\t%s\n", r8, o[i].vt, o[i].slot,
                        hg_origin_tag(o[i].origin), o[i].ref, (unsigned long long)o[i].h, o[i].label);
        if (w > 0) len += (size_t)w;
    }
    rc = wr_atomic(p, buf, len) ? 0 : -1;
    free(buf);
    return rc;
}

/* ------------------------------------------------------------------ Kontext */
int hg_ctx_load(hg_ctx_t *c, const wchar_t *hdd, const char *tag, hg_rom_t *rom)
{
    memset(c, 0, sizeof *c);
    wcscpy_s(c->hdd, 600, hdd);
    c->rom = rom;
    c->np = hg_pilots_load(hdd, tag, c->p, HG_MAXP);
    c->o = (hg_orig_t *)calloc(HG_MAXO, sizeof *c->o);
    if (!c->o) return -1;
    c->no = hg_orig_load(hdd, c->o, HG_MAXO);
    return 0;
}

void hg_ctx_free(hg_ctx_t *c)
{
    hg_pilots_free(c->p, c->np);
    free(c->o);
    memset(c, 0, sizeof *c);
}

static uint64_t slot_hash(const uint8_t *d, int vt, int slot)
{
    return slot == HG_SLOT_WS ? hg_sets_hash(d, vt) : lwpf_fnv(hg_patc(d, vt, slot), HG_ENT);
}

static int orig_find(const hg_orig_t *o, int no, const wchar_t *rel, int vt, int slot)
{
    int i;
    for (i = 0; i < no; i++)
        if (o[i].vt == vt && o[i].slot == slot && !_wcsicmp(o[i].rel, rel)) return i;
    return -1;
}

int hg_cell_origin(const hg_ctx_t *c, int pi, int vt, int slot, const hg_orig_t **rec)
{
    const hg_pilot_t *p = &c->p[pi];
    int k;
    if (rec) *rec = NULL;
    if (!p->d) return HG_O_FACTORY;
    if (slot == HG_SLOT_WS ? hg_sets_factory(p->d, vt) : hg_pat_factory(c->rom, p->d, vt, slot)) return HG_O_FACTORY;
    k = orig_find(c->o, c->no, p->rel, vt, slot);
    if (k >= 0 && c->o[k].h == slot_hash(p->d, vt, slot)) {
        if (rec) *rec = &c->o[k];
        return c->o[k].origin;
    }
    return HG_O_OWN;
}

/* ------------------------------------------------------------------ Transaktion */
int hg_tx_begin(hg_ctx_t *c, hg_tx_t *t)
{
    int i;
    memset(t, 0, sizeof *t);
    t->o = (hg_orig_t *)calloc(HG_MAXO, sizeof *t->o);
    if (!t->o) return -1;
    memcpy(t->o, c->o, sizeof *t->o * (size_t)c->no);
    t->no = c->no;
    for (i = 0; i < c->np; i++) {
        if (!c->p[i].d) continue;
        t->w[i] = (uint8_t *)malloc(LWPF_SIZE);
        if (!t->w[i]) {
            hg_tx_end(t);
            return -1;
        }
        memcpy(t->w[i], c->p[i].d, LWPF_SIZE);
    }
    return 0;
}

void hg_tx_end(hg_tx_t *t)
{
    int i;
    for (i = 0; i < HG_MAXP; i++) free(t->w[i]);
    free(t->o);
    free(t->newp_doc);
    free(t->ncol);
    memset(t, 0, sizeof *t);
}

static void tx_orig_set(hg_ctx_t *c, hg_tx_t *t, int pi, int vt, int slot, int origin, const char *ref, const char *label)
{
    int k = orig_find(t->o, t->no, c->p[pi].rel, vt, slot);
    hg_orig_t *r;
    if (origin < HG_O_GAME) { /* Werk/eigen: Eintrag weg */
        if (k >= 0) t->o[k] = t->o[--t->no];
        return;
    }
    if (k < 0) {
        if (t->no >= HG_MAXO) return;
        k = t->no++;
    }
    r = &t->o[k];
    memset(r, 0, sizeof *r);
    wcscpy_s(r->rel, 160, c->p[pi].rel);
    r->vt = vt;
    r->slot = slot;
    r->origin = origin;
    strncpy_s(r->ref, sizeof r->ref, ref ? ref : "", _TRUNCATE);
    clean_label(label ? label : "", r->label, sizeof r->label);
    r->h = slot_hash(t->w[pi], vt, slot);
}

int hg_tx_pattern(hg_ctx_t *c, hg_tx_t *t, int pi, int vt, int pat, const lcs_pat *src, int ovw, int origin,
                  const char *ref, const char *label)
{
    return hg_tx_pattern_parts(c, t, pi, vt, pat, src, ovw, 0x7FF, origin, ref, label);
}

int hg_tx_pattern_parts(hg_ctx_t *c, hg_tx_t *t, int pi, int vt, int pat, const lcs_pat *src, int ovw, unsigned mask,
                        int origin, const char *ref, const char *label)
{
    uint8_t *w, before[HG_ENT];
    int k;
    if (pi < 0 || pi >= c->np || !t->w[pi] || vt < 0 || vt >= 32 || pat < 0 || pat >= HG_NPAT) return 0;
    w = hg_pat(t->w[pi], vt, pat);
    if (!ovw && !hg_pat_factory(c->rom, t->w[pi], vt, pat)) {
        t->skipped++;
        return 0;
    }
    memcpy(before, w, HG_ENT);
    hg_lcs_to_pat(c->rom, src, vt, pat, w);
    for (k = 0; k < HG_NPART; k++) /* W925: nicht gewaehlte Teile bleiben Byte fuer Byte */
        if (!((mask >> k) & 1u)) memcpy(w + k * 12, before + k * 12, 12);
    if (c->rom && c->rom->ok) { /* R1 KANN 5: Teile, die der VT nicht hat, bleiben im Spielstand, wie sie sind */
        for (k = 0; k < HG_NPART; k++)
            if (!c->rom->parts[vt][k]) memcpy(w + k * 12, before + k * 12, 12);
    }
    t->dirty[pi] |= memcmp(before, w, HG_ENT) != 0;
    if (memcmp(before, w, HG_ENT) != 0) t->changes++;
    tx_orig_set(c, t, pi, vt, pat, hg_pat_factory(c->rom, t->w[pi], vt, pat) ? HG_O_FACTORY : origin, ref, label);
    return memcmp(before, w, HG_ENT) != 0;
}

int hg_tx_pattern_reset(hg_ctx_t *c, hg_tx_t *t, int pi, int vt, int pat)
{
    uint8_t *w;
    if (pi < 0 || pi >= c->np || !t->w[pi] || !c->rom || !c->rom->ok || vt < 0 || vt >= 32) return 0;
    w = hg_pat(t->w[pi], vt, pat);
    tx_orig_set(c, t, pi, vt, pat, HG_O_FACTORY, NULL, NULL);
    if (hg_pat_factory(c->rom, t->w[pi], vt, pat)) return 0;
    memcpy(w, c->rom->fac[vt][pat], HG_ENT);
    t->dirty[pi] = 1;
    t->changes++;
    return 1;
}

int hg_tx_set(hg_ctx_t *c, hg_tx_t *t, int pi, const lwp_entry *e)
{
    int s, b, ch;
    if (pi < 0 || pi >= c->np || !t->w[pi]) return 0;
    lwpf_apply(t->w[pi], e, 1, NULL, &s, &b, &ch);
    if (b) return -1;
    if (ch) {
        t->dirty[pi] = 1;
        t->changes++;
    }
    return ch != 0;
}

void hg_tx_ws_origin(hg_ctx_t *c, hg_tx_t *t, int pi, int vt, int origin, const char *ref, const char *label)
{
    if (pi < 0 || pi >= c->np || !t->w[pi]) return;
    tx_orig_set(c, t, pi, vt, HG_SLOT_WS, hg_sets_factory(t->w[pi], vt) ? HG_O_FACTORY : origin, ref, label);
}

int hg_tx_ws_reset(hg_ctx_t *c, hg_tx_t *t, int pi, int vt)
{
    lwp_vt v;
    int ty, s;
    uint8_t *blk;
    if (pi < 0 || pi >= c->np || !t->w[pi] || !lwp_vt_from_rom(vt, &v)) return 0;
    tx_orig_set(c, t, pi, vt, HG_SLOT_WS, HG_O_FACTORY, NULL, NULL);
    if (hg_sets_factory(t->w[pi], vt)) return 0;
    blk = t->w[pi] + LWPF_HDR + LWP_OFF + (size_t)vt * LWP_VT_BYTES;
    for (ty = 0; ty < 3; ty++) {
        uint16_t idx[6], tank = 0;
        for (s = 0; s < 6; s++) {
            const int k = lwp_index(v.list[s < 3 ? 0 : 1], v.n[s < 3 ? 0 : 1], v.factory[s]);
            idx[s] = (uint16_t)(k < 0 ? 0 : k);
        }
        lwp_store(blk, ty, idx, tank);
    }
    t->dirty[pi] = 1;
    t->changes++;
    return 1;
}

void hg_tx_mark(hg_ctx_t *c, hg_tx_t *t, int pi, int vt, int slot, int origin, const char *ref, const char *label)
{
    if (pi < 0 || pi >= c->np || !t->w[pi]) return;
    tx_orig_set(c, t, pi, vt, slot, origin, ref, label);
}

/* ------------------------------------------------------------------ Sicherung, Schreiben */
static int bk_create(const wchar_t *hdd, wchar_t *dir, size_t dcap)
{
    wchar_t base[700];
    SYSTEMTIME tm;
    int i;
    _snwprintf_s(base, 700, _TRUNCATE, L"%s\\" HG_BKDIR, hdd);
    if (is_reparse_w(base)) return 0;
    CreateDirectoryW(base, NULL);
    GetLocalTime(&tm);
    for (i = 0; i < 100; i++) {
        _snwprintf_s(dir, dcap, _TRUNCATE, L"%s\\" HG_BKPFX L"%04u%02u%02u-%02u%02u%02u%s%.0d", base, tm.wYear, tm.wMonth,
                     tm.wDay, tm.wHour, tm.wMinute, tm.wSecond, i ? L"-" : L"", i);
        if (CreateDirectoryW(dir, NULL)) return 1;
        if (GetLastError() != ERROR_ALREADY_EXISTS) return 0;
    }
    return 0;
}

/* ---- R1 MUSS 1 / SOLLTE 3: Sicherungsordner ---- */

static int cm_write(const wchar_t *p, const void *b, size_t n)
{
#if SB_LAUNCHER_SELFTEST
    if (g_hg_test_fail_write > 0 && --g_hg_test_fail_write == 0) return 0; /* Selbsttest: n-ter Schreibvorgang scheitert */
#endif
    return wr_atomic(p, b, n);
}

/* eigenen, flachen Sicherungsordner entfernen (nur Dateien darin, kein Abstieg) */
static void bk_discard(const wchar_t *dir)
{
    wchar_t pat[900], p[1000];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    if (is_reparse_w(dir)) return;
    _snwprintf_s(pat, 900, _TRUNCATE, L"%s\\*", dir);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\%s", dir, fd.cFileName);
            DeleteFileW(p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}

/* laufende Nummer aus dem Manifest ("#seq\t<n>"), 0 = keine (aeltere Sicherung) */
static unsigned long long bk_seq(const wchar_t *dir)
{
    wchar_t p[1000];
    FILE *f = NULL;
    char line[200];
    unsigned long long v = 0;
    int k;
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\manifest.txt", dir);
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    for (k = 0; k < 3 && fgets(line, sizeof line, f); k++)
        if (!strncmp(line, "#seq\t", 5)) {
            v = _strtoui64(line + 5, NULL, 10);
            break;
        }
    fclose(f);
    return v;
}

typedef struct {
    hg_step_t st;
    unsigned long long key, seq;
    int undone;
} hist_e;

/* jueger als? Eigene Schritte mit Nummer nach Nummer (Ortszeit im Namen ist nicht monoton), sonst nach Zeit;
 * gleiche Zeit: eigener vor altem */
static int hist_cmp(const hist_e *a, const hist_e *b)
{
    if (!a->st.lwpl && !b->st.lwpl && a->seq && b->seq) return a->seq > b->seq ? 1 : a->seq < b->seq ? -1 : 0;
    if (a->key != b->key) return a->key > b->key ? 1 : -1;
    return (!a->st.lwpl) - (!b->st.lwpl);
}

static int hist_desc(const void *x, const void *y)
{
    return hist_cmp((const hist_e *)y, (const hist_e *)x);
}

static unsigned long long bk_key(const wchar_t *s);

/* alle Sicherungsordner (ohne Grenze), mit_undone 1 = auch rueckgaengig gemachte/fehlgeschlagene; juengster zuerst */
static int hist_scan(const wchar_t *hdd, hist_e **out, int with_undone)
{
    wchar_t pat[800], p[1000];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    hist_e *a = NULL;
    int n = 0, cap = 0;
    *out = NULL;
    _snwprintf_s(pat, 800, _TRUNCATE, L"%s\\" HG_BKDIR L"\\*", hdd);
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\" HG_BKDIR, hdd);
    if (is_reparse_w(p)) return 0;
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        const int lwpl = !wcsncmp(fd.cFileName, LWPL_BKPFX, wcslen(LWPL_BKPFX));
        const int own = !wcsncmp(fd.cFileName, HG_BKPFX, wcslen(HG_BKPFX));
        unsigned long long kk;
        hist_e *e;
        int und;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || (!lwpl && !own))
            continue;
        kk = bk_key(fd.cFileName + (lwpl ? wcslen(LWPL_BKPFX) : wcslen(HG_BKPFX)));
        if (!kk) continue;
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\" HG_BKDIR L"\\%s\\undone.txt", hdd, fd.cFileName);
        und = exists_w(p);
        if (und && !with_undone) continue;
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\" HG_BKDIR L"\\%s\\manifest.txt", hdd, fd.cFileName);
        if (!exists_w(p) && !(with_undone && own)) continue;
        if (n == cap) {
            hist_e *na = (hist_e *)realloc(a, sizeof *a * (size_t)(cap ? cap * 2 : 64));
            if (!na) break;
            a = na, cap = cap ? cap * 2 : 64;
        }
        e = &a[n++];
        memset(e, 0, sizeof *e);
        _snwprintf_s(e->st.dir, 600, _TRUNCATE, L"%s\\" HG_BKDIR L"\\%s", hdd, fd.cFileName);
        e->st.lwpl = lwpl;
        e->key = kk;
        e->undone = und;
        e->seq = lwpl ? 0 : bk_seq(e->st.dir);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (n > 1) qsort(a, (size_t)n, sizeof *a, hist_desc);
    *out = a;
    return n;
}

/* naechste laufende Nummer: groesste vorhandene + 1 */
static unsigned long long bk_next_seq(const wchar_t *hdd)
{
    hist_e *a;
    unsigned long long m = 0;
    const int n = hist_scan(hdd, &a, 1);
    int i;
    for (i = 0; i < n; i++)
        if (a[i].seq > m) m = a[i].seq;
    free(a);
    return m + 1;
}

/* Rotation: hoechstens HG_BK_KEEP eigene Sicherungen, die aeltesten gehen (alte loadouts-* bleiben unberuehrt) */
#define HG_BK_KEEP 200
static void bk_rotate(const wchar_t *hdd)
{
    hist_e *a;
    const int n = hist_scan(hdd, &a, 1);
    int i, own = 0;
    for (i = 0; i < n; i++) {
        if (a[i].st.lwpl) continue;
        if (++own > HG_BK_KEEP) bk_discard(a[i].st.dir);
    }
    free(a);
}

static int orig_same(const hg_orig_t *a, int na, const hg_orig_t *b, int nb)
{
    int i, k;
    if (na != nb) return 0;
    for (i = 0; i < na; i++) {
        k = orig_find(b, nb, a[i].rel, a[i].vt, a[i].slot);
        if (k < 0 || b[k].origin != a[i].origin || b[k].h != a[i].h || strcmp(b[k].ref, a[i].ref) ||
            strcmp(b[k].label, a[i].label))
            return 0;
    }
    return 1;
}

int hg_commit(hg_ctx_t *c, hg_tx_t *t, const char *label, char *err, size_t ecap)
{
    wchar_t bk[800], p[1000], od[700], of[760];
    FILE *mf = NULL;
    int i, nd = 0, done[HG_MAXP];
    char lab[200];
    unsigned long long seq;
    uint8_t *cur = NULL;
    size_t got;
    if (ecap) err[0] = 0;
    if ((t->newp || t->newp_col) && (!s_newp.apply || !s_newp.keep_prev)) /* ohne Haken (hangar_init) nie still "fertig" */
        return _snprintf_s(err, ecap, _TRUNCATE, "new pilot defaults: not available"), -1;
    for (i = 0; i < c->np; i++) nd += t->dirty[i] != 0;
    if (!nd && !t->newp && !t->newp_col) { /* nur Herkunft (z. B. nach "Save to collection"): kein Schritt im Undo-Verlauf */
        if (orig_same(c->o, c->no, t->o, t->no)) return 1;
        if (hg_orig_save(c->hdd, t->o, t->no) != 0) return _snprintf_s(err, ecap, _TRUNCATE, "origins file"), -1;
        memcpy(c->o, t->o, sizeof *c->o * (size_t)t->no);
        c->no = t->no;
        return 2;
    }
    cur = (uint8_t *)malloc(LWPF_SIZE + 1);
    if (!cur) return _snprintf_s(err, ecap, _TRUNCATE, "out of memory"), -1;
    /* seit dem Lesen veraendert (z. B. Spiel gelaufen)? Dann nichts schreiben. */
    for (i = 0; i < c->np; i++) {
        if (!t->dirty[i]) continue;
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\%s", c->hdd, c->p[i].rel);
        if (!rd_file(p, cur, LWPF_SIZE + 1, &got) || got != LWPF_SIZE || lwpf_fnv(cur, LWPF_SIZE) != c->p[i].fnv) {
            free(cur);
            return _snprintf_s(err, ecap, _TRUNCATE, "pilot file changed since it was read"), -1;
        }
    }
    seq = bk_next_seq(c->hdd); /* R1 MUSS 1: Reihenfolge unabhaengig von der Ortszeit */
    if (!bk_create(c->hdd, bk, 800)) {
        free(cur);
        return _snprintf_s(err, ecap, _TRUNCATE, "backup folder"), -1;
    }
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\manifest.txt", bk);
    if (_wfopen_s(&mf, p, L"wb") != 0 || !mf) {
        free(cur);
        bk_discard(bk); /* R1 SOLLTE 3: kein Ordner ohne Manifest (kein Phantom-Undo) */
        return _snprintf_s(err, ecap, _TRUNCATE, "backup manifest"), -1;
    }
    clean_label(label ? label : "", lab, sizeof lab);
    fprintf(mf, "#label\t%s\n#seq\t%llu\n", lab, seq);
    for (i = 0; i < c->np; i++) {
        char r8[400];
        if (!t->dirty[i]) continue;
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\f%02d.bin", bk, i);
        if (!cm_write(p, c->p[i].d, LWPF_SIZE)) {
            fclose(mf);
            free(cur);
            bk_discard(bk);
            return _snprintf_s(err, ecap, _TRUNCATE, "backup copy"), -1;
        }
        WideCharToMultiByte(CP_UTF8, 0, c->p[i].rel, -1, r8, (int)sizeof r8, NULL, NULL);
        fprintf(mf, "f%02d.bin\t%s\t%016llx\n", i, r8, (unsigned long long)lwpf_fnv(t->w[i], LWPF_SIZE));
    }
    if (fclose(mf) != 0) {
        free(cur);
        bk_discard(bk);
        return _snprintf_s(err, ecap, _TRUNCATE, "backup manifest"), -1;
    }
    /* vorherige Herkunft sichern */
    orig_path(c->hdd, od, 700, of, 760);
    {
        uint8_t *ob = (uint8_t *)malloc(HG_MAXO * 640);
        size_t on = 0;
        int okb;
        if (ob && rd_file(of, ob, HG_MAXO * 640, &on)) {
            _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\origins_prev.txt", bk);
            okb = cm_write(p, ob, on);
        } else {
            _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\origins_prev.none", bk);
            okb = cm_write(p, "", 0);
        }
        free(ob);
        if (!okb) {
            free(cur);
            bk_discard(bk);
            return _snprintf_s(err, ecap, _TRUNCATE, "backup origins"), -1;
        }
    }
    if ((t->newp || t->newp_col) && s_newp.keep_prev) s_newp.keep_prev(bk, t);
    /* schreiben + zuruecklesen; bei Fehler bereits geschriebene Dateien aus der Sicherung zurueck */
    memset(done, 0, sizeof done);
    for (i = 0; i < c->np; i++) {
        if (!t->dirty[i]) continue;
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\%s", c->hdd, c->p[i].rel);
        if (!cm_write(p, t->w[i], LWPF_SIZE) || !rd_file(p, cur, LWPF_SIZE + 1, &got) || got != LWPF_SIZE ||
            memcmp(cur, t->w[i], LWPF_SIZE) != 0) {
            int k, rb_ok = 1;
            for (k = 0; k <= i; k++) /* auch die eben gescheiterte Datei (kann halb geschrieben sein) */
                if (done[k] || k == i) {
                    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\%s", c->hdd, c->p[k].rel);
                    if (!wr_atomic(p, c->p[k].d, LWPF_SIZE)) rb_ok = 0;
                }
            free(cur);
            if (rb_ok) { /* R1 SOLLTE 3: alles zurueck -> Schritt erledigt, nicht im Undo-Verlauf */
                _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\undone.txt", bk);
                wr_atomic(p, "failed\n", 7);
                return _snprintf_s(err, ecap, _TRUNCATE, "writing the pilot file failed - nothing changed"), -1;
            }
            return _snprintf_s(err, ecap, _TRUNCATE, "writing the pilot file failed - use Undo last apply to restore"), -1;
        }
        done[i] = 1;
    }
    free(cur);
    bk_rotate(c->hdd);
    if ((t->newp || t->newp_col) && s_newp.apply && s_newp.apply(t) != 0) {
        _snprintf_s(err, ecap, _TRUNCATE, "new pilot defaults not saved");
        /* Pilotdateien sind geschrieben; Undo nimmt sie zurueck */
    }
    hg_orig_save(c->hdd, t->o, t->no);
    for (i = 0; i < c->np; i++) {
        if (!t->dirty[i]) continue;
        memcpy(c->p[i].d, t->w[i], LWPF_SIZE);
        c->p[i].fnv = lwpf_fnv(c->p[i].d, LWPF_SIZE);
    }
    memcpy(c->o, t->o, sizeof *c->o * (size_t)t->no);
    c->no = t->no;
    return err[0] ? -1 : 0;
}

/* ------------------------------------------------------------------ Undo-Verlauf */
/* Zeit aus dem Ordnernamen (nach dem Praefix): JJJJMMTT-hhmmss[-n] -> Sortierschluessel, 0 = ungueltig */
static unsigned long long bk_key(const wchar_t *s)
{
    unsigned long long k = 0;
    int i, n = 0;
    for (i = 0; i < 15; i++) {
        if (i == 8) {
            if (s[i] != L'-') return 0;
            continue;
        }
        if (s[i] < L'0' || s[i] > L'9') return 0;
        k = k * 10 + (unsigned)(s[i] - L'0');
    }
    if (s[15] == L'-') n = _wtoi(s + 16);
    else if (s[15]) return 0;
    return k * 100 + (unsigned)(n < 0 ? 0 : n > 99 ? 99 : n);
}

int hg_hist(const wchar_t *hdd, hg_step_t *s, int cap)
{
    /* R1 MUSS 1: alle Ordner lesen (keine feste Grenze), juengster zuerst nach laufender Nummer */
    hist_e *a;
    const int n = hist_scan(hdd, &a, 0);
    int i;
    for (i = 0; i < n && i < cap; i++) {
        hg_step_t *st = &s[i];
        const unsigned long long t = a[i].key / 100;
        *st = a[i].st;
        _snprintf_s(st->when, sizeof st->when, _TRUNCATE, "%04llu-%02llu-%02llu %02llu:%02llu", t / 10000000000ULL,
                    (t / 100000000ULL) % 100, (t / 1000000ULL) % 100, (t / 10000ULL) % 100, (t / 100ULL) % 100);
        if (!st->lwpl) {
            wchar_t p[1000];
            FILE *f = NULL;
            char line[400];
            _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\manifest.txt", st->dir);
            if (_wfopen_s(&f, p, L"rb") == 0 && f) {
                if (fgets(line, sizeof line, f) && !strncmp(line, "#label\t", 7)) {
                    line[strcspn(line, "\r\n")] = 0;
                    if (lwj_text_ok(line + 7, 159)) strcpy_s(st->label, sizeof st->label, line + 7);
                }
                fclose(f);
            }
        }
    }
    free(a);
    return i;
}

int hg_undo(const wchar_t *hdd, hg_step_t *step, hg_undo_res *r, char *err, size_t ecap)
{
    hg_step_t s[1];
    wchar_t p[1000], od[700], of[760];
    FILE *mf = NULL;
    char line[700];
    uint8_t *cur, *old;
    int bad = 0;
    memset(r, 0, sizeof *r);
    if (ecap) err[0] = 0;
    if (hg_hist(hdd, s, 1) < 1) return 1;
    if (step) *step = s[0];
    if (s[0].lwpl) { /* Sicherung von lwpl_apply (Library/Austausch): deren eigener Weg */
        lwpl_res lr;
        wchar_t bk[MAX_PATH + 100];
        const int rc = lwpl_undo(hdd, bk, MAX_PATH + 100, &lr, err, ecap);
        if (rc == 0 && s_newp.undo_after) s_newp.undo_after(bk);
        r->files = lr.files;
        r->written = lr.written;
        r->changed = lr.changed;
        return rc;
    }
    cur = (uint8_t *)malloc(LWPF_SIZE + 1);
    old = (uint8_t *)malloc(LWPF_SIZE + 1);
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\manifest.txt", s[0].dir);
    if (!cur || !old || _wfopen_s(&mf, p, L"rb") != 0 || !mf) {
        free(cur);
        free(old);
        return _snprintf_s(err, ecap, _TRUNCATE, "backup manifest"), -1;
    }
    while (fgets(line, sizeof line, mf)) {
        char f8[40], r8[400];
        wchar_t fn[40], rel[400];
        unsigned long long after;
        size_t nc, no;
        if (line[0] == '#' || sscanf_s(line, "%39[^\t]\t%399[^\t]\t%llx", f8, (unsigned)sizeof f8, r8, (unsigned)sizeof r8,
                                       &after) != 3)
            continue;
        r->files++;
        MultiByteToWideChar(CP_UTF8, 0, f8, -1, fn, 40);
        MultiByteToWideChar(CP_UTF8, 0, r8, -1, rel, 400);
        if (!rel_ok(rel) || wcschr(fn, L'\\') || wcschr(fn, L'/') || wcsstr(fn, L"..")) {
            bad++;
            continue;
        }
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\%s", s[0].dir, fn);
        if (!rd_file(p, old, LWPF_SIZE + 1, &no) || no != LWPF_SIZE) {
            bad++;
            continue;
        }
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\%s", hdd, rel);
        if (!rd_file(p, cur, LWPF_SIZE + 1, &nc) || nc != LWPF_SIZE || lwpf_fnv(cur, nc) != after) {
            r->changed++; /* seitdem gespielt/geaendert: bleibt */
            continue;
        }
        if (!wr_atomic(p, old, LWPF_SIZE)) {
            bad++;
            continue;
        }
        r->written++;
    }
    fclose(mf);
    free(cur);
    free(old);
    if (bad) return _snprintf_s(err, ecap, _TRUNCATE, "restore failed (backup kept)"), -1;
    /* R1 MUSS 1: Herkunft und Neu-Piloten-Vorgaben nur zurueck, wenn alle Manifestzeilen passen (keine Pilotdatei
     * seitdem geaendert) - sonst gehoerten die gesicherten Staende nicht mehr zum aktuellen Spielstand */
    r->meta = r->changed == 0;
    if (!r->meta) goto mark;
    orig_path(hdd, od, 700, of, 760);
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\origins_prev.txt", s[0].dir);
    if (exists_w(p)) {
        uint8_t *ob = (uint8_t *)malloc(HG_MAXO * 640);
        size_t on = 0;
        if (ob && rd_file(p, ob, HG_MAXO * 640, &on) && !is_reparse_w(od)) {
            CreateDirectoryW(od, NULL);
            wr_atomic(of, ob, on);
        }
        free(ob);
    } else {
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\origins_prev.none", s[0].dir);
        if (exists_w(p) && !is_reparse_w(od)) DeleteFileW(of);
    }
    if (s_newp.undo_after) s_newp.undo_after(s[0].dir);
mark:
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\undone.txt", s[0].dir);
    {
        char t[96];
        const int n = _snprintf_s(t, sizeof t, _TRUNCATE, "undone: %d restored, %d changed since (kept)\n", r->written,
                                  r->changed);
        wr_atomic(p, t, n > 0 ? (size_t)n : 0);
    }
    return 0;
}

/* ------------------------------------------------------------------ Sammlung */
int hg_src_from_entry(const lml_entry_t *e)
{
    /* W895: der mitgelieferte Mod (Library-Eintrag "bundled") ist der Sammlungs-Eintrag "Included with Steelbound" */
    return e->src == LML_SRC_GB        ? HG_SRC_MOD
           : e->src == LML_SRC_BUNDLED ? HG_SRC_INCL
           : e->src == LML_SRC_GAME    ? HG_SRC_GAME
           : e->src == LML_SRC_MADE    ? HG_SRC_MADE
                                       : HG_SRC_FILE;
}

static void ws_summary(const lwj_doc_t *d, hg_item_t *it)
{
    int i;
    it->nsets = d->n;
    it->vtmask = 0;
    for (i = 0; i < d->n; i++) it->vtmask |= 1u << d->e[i].vt;
    for (i = 0, it->nvts = 0; i < 32; i++) it->nvts += (it->vtmask >> i) & 1u;
}

static void cs_summary(const lcs_doc_t *d, hg_item_t *it)
{
    int i;
    it->ns = d->ns;
    it->nl = d->nl;
    it->kind = d->ns == 0 && d->nl > 0 ? HG_K_LIV : HG_K_COL;
    it->vtmask = 0;
    it->prev_vt = LCS_ANY;
    for (i = 0; i < d->ns; i++)
        if (d->s[i].vt >= 0) it->vtmask |= 1u << d->s[i].vt;
    for (i = 0; i < d->nl; i++)
        if (d->l[i].vt >= 0) it->vtmask |= 1u << d->l[i].vt;
    if (d->ns > 0) {
        it->prev = d->s[0].c;
        it->prev_vt = d->s[0].vt;
    }
    if (d->nl > 0) {
        memcpy(it->prevl, d->l[0].pat, sizeof it->prevl);
        if (!d->ns) {
            it->prev = d->l[0].pat[0];
            it->prev_vt = d->l[0].vt;
        }
    }
}

int hg_coll_scan(const char *root, const wchar_t *incl_table, hg_item_t *out, int cap)
{
    static lml_item_t li[LML_MAX];
    static lwj_doc_t wd;
    static lcs_doc_t cd;
    int n = 0, k, i, bad;
    for (k = 0; k < 2; k++) {
        const int lk = k ? LML_K_COLORS : LML_K_VTCONFIG;
        const int m = root && root[0] ? lml_scan(root, lk, li, LML_MAX, &bad) : 0;
        for (i = 0; i < m && n < cap; i++) {
            hg_item_t *it = &out[n];
            char pp[1300];
            wchar_t w[1300];
            if (!li[i].e.loc || !li[i].has_payload) continue;
            memset(it, 0, sizeof *it);
            it->lkind = lk;
            it->src = hg_src_from_entry(&li[i].e);
            strcpy_s(it->id, sizeof it->id, li[i].id);
            _snprintf_s(it->ref, sizeof it->ref, _TRUNCATE, "%s:%s", k ? "col" : "ws", li[i].id);
            it->e = li[i].e;
            lml_payload_path(root, lk, li[i].id, pp, sizeof pp);
            if (!pp[0]) continue;
            MultiByteToWideChar(CP_UTF8, 0, pp, -1, w, 1300);
            if (!k) {
                if (lwj_read_file(w, &wd) != LWJ_OK) continue;
                it->kind = HG_K_WS;
                ws_summary(&wd, it);
            } else {
                if (lcs_read_file(w, &cd) != LCS_OK) continue;
                cs_summary(&cd, it);
            }
            n++; /* W930: kein Ausblenden mehr (W895-Altbestand "hidden" bzw. hangar_hidden.txt wird nicht gelesen) */
        }
    }
    /* neueste zuerst (beide Arten gemischt), Mitgeliefertes (W895: Library-Eintrag "bundled") am Ende */
    for (i = 1; i < n; i++) {
        hg_item_t t = out[i];
        const int ti = t.src == HG_SRC_INCL;
        k = i - 1;
        while (k >= 0 && ((out[k].src == HG_SRC_INCL) > ti ||
                          ((out[k].src == HG_SRC_INCL) == ti && out[k].e.added < t.e.added))) {
            out[k + 1] = out[k];
            k--;
        }
        out[k + 1] = t;
    }
    if (incl_table && incl_table[0] && n < cap) {
        hg_item_t *it = &out[n];
        int b;
        memset(it, 0, sizeof *it);
        wd.n = lwpl_table_load(incl_table, wd.e, LWJ_MAXSETS, &b);
        if (wd.n > 0) {
            it->kind = HG_K_WS;
            it->src = HG_SRC_INCL;
            strcpy_s(it->id, sizeof it->id, "community");
            strcpy_s(it->ref, sizeof it->ref, "incl:community");
            strcpy_s(it->e.name, sizeof it->e.name, LWJ_COMM_NAME);
            strcpy_s(it->e.author, sizeof it->e.author, LWJ_COMM_AUTHOR);
            strcpy_s(it->e.desc, sizeof it->e.desc, LWJ_COMM_DESC);
            it->e.loc = 1;
            ws_summary(&wd, it);
            n++;
        }
    }
    return n;
}

int hg_coll_load_ws(const char *root, const wchar_t *incl_table, const hg_item_t *it, lwj_doc_t *d)
{
    char pp[1300];
    wchar_t w[1300];
    int b;
    memset(d, 0, sizeof *d);
    if (it->kind != HG_K_WS) return -1;
    if (it->src == HG_SRC_INCL && it->e.src != LML_SRC_BUNDLED) { /* Tabelle nur ohne mitgelieferten Mod (W895) */
        if (!incl_table || !incl_table[0]) return -1;
        d->n = lwpl_table_load(incl_table, d->e, LWJ_MAXSETS, &b);
        if (d->n <= 0) return -1;
        lwj_set_community(d);
        d->err_set = -1;
        return 0;
    }
    lml_payload_path(root, LML_K_VTCONFIG, it->id, pp, sizeof pp);
    if (!pp[0]) return -1;
    MultiByteToWideChar(CP_UTF8, 0, pp, -1, w, 1300);
    return lwj_read_file(w, d) == LWJ_OK ? 0 : -1;
}

int hg_coll_load_cs(const char *root, const hg_item_t *it, lcs_doc_t *d)
{
    char pp[1300];
    wchar_t w[1300];
    if (it->lkind != LML_K_COLORS) return -1;
    lml_payload_path(root, LML_K_COLORS, it->id, pp, sizeof pp);
    if (!pp[0]) return -1;
    MultiByteToWideChar(CP_UTF8, 0, pp, -1, w, 1300);
    return lcs_read_file(w, d) == LCS_OK ? 0 : -1;
}

static void entry_fill(lml_entry_t *e, int lkind, int src, const char *name, const char *author, const char *desc,
                       const char *file_name)
{
    memset(e, 0, sizeof *e);
    e->kind = lkind;
    e->loc = 1;
    lml_name_clean(name, e->name, sizeof e->name, 80);
    if (!e->name[0]) strcpy_s(e->name, sizeof e->name, "?");
    lml_name_clean(author ? author : "", e->author, sizeof e->author, 80);
    if (desc && lwj_text_ok(desc, LML_DESC)) strcpy_s(e->desc, sizeof e->desc, desc);
    e->added = (long long)time(NULL);
    e->src = src == HG_SRC_GAME ? LML_SRC_GAME : src == HG_SRC_MADE ? LML_SRC_MADE : LML_SRC_LOCAL;
    lml_name_clean(file_name ? file_name : "", e->file_name, sizeof e->file_name, 160);
}

/* Ordner samt Eltern anlegen (UTF-8, '/' oder '\\'); vorhandene bleiben */
static void mkdirs_u8(const char *u8)
{
    wchar_t w[1200];
    size_t i;
    /* R1 KANN 7: zu lang (passt nicht) oder kuerzer als "C:\x" -> nichts anlegen */
    if (!u8 || strlen(u8) >= 1200 || !MultiByteToWideChar(CP_UTF8, 0, u8, -1, w, 1200) || wcslen(w) < 4) return;
    for (i = 3; w[i]; i++) /* hinter "C:\" */
        if (w[i] == L'/' || w[i] == L'\\') {
            const wchar_t c = w[i];
            w[i] = 0;
            CreateDirectoryW(w, NULL);
            w[i] = c;
        }
    CreateDirectoryW(w, NULL);
}

static int add_payload(const char *root, const lml_entry_t *e, const void *buf, size_t n, char *id, size_t cap)
{
    char tp[1200];
    wchar_t w[1200];
    int rc;
    mkdirs_u8(root); /* W897 2b: erste Ablage in eine neue Sammlung (Ordner "mods" gibt es noch nicht) */
    _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s/hangar_new_%lu.tmp", root, GetCurrentProcessId());
    MultiByteToWideChar(CP_UTF8, 0, tp, -1, w, 1200);
    if (!wr_atomic(w, buf, n)) return -1;
    rc = lml_add(root, e, tp, id, cap);
    DeleteFileW(w);
    return rc == LML_OK ? 0 : -1;
}

int hg_coll_add_ws(const char *root, const lwj_doc_t *d, int src, const char *desc, const char *file_name, char *id,
                   size_t cap)
{
    static char buf[LWJ_MAX_BYTES + 1];
    lml_entry_t e;
    const int n = lwj_build(d, buf, sizeof buf);
    if (n < 0) return -1;
    entry_fill(&e, LML_K_VTCONFIG, src, d->name, d->author, desc ? desc : d->desc, file_name);
    return add_payload(root, &e, buf, (size_t)n, id, cap);
}

int hg_coll_add_cs(const char *root, const lcs_doc_t *d, int src, const char *desc, const char *file_name, char *id,
                   size_t cap)
{
    static char buf[LCS_MAX_BYTES + 1];
    lml_entry_t e;
    const int n = lcs_build(d, buf, sizeof buf);
    if (n < 0) return -1;
    entry_fill(&e, LML_K_COLORS, src, d->name, d->author, desc ? desc : d->desc, file_name);
    return add_payload(root, &e, buf, (size_t)n, id, cap);
}

static int coll_import_one(const char *root, const wchar_t *path, const char *name8, char *id, size_t cap, int *kind, char *msg,
                           size_t mcap);

/* W897 2c: Pack-Zip (Share packs / GameBanana) -> genau eine .sbcolors.json bzw. .sbloadout.json (W892-Regel, Grenzen
 * lgb_prepare_file), Titel aus dem Zip-Namen */
static int coll_import_zip(const char *root, const char *p8, char *id, size_t cap, int *kind, char *msg, size_t mcap)
{
    static const char *const kExt[2] = { ".sbcolors.json", ".sbloadout.json" };
    char work[1200], out[1300], det[300];
    wchar_t ww[1300];
    lgb_limits_t lim;
    int i, rc = -1;
    _snprintf_s(work, sizeof work, _TRUNCATE, "%s/_hangar_import_%lu", root, GetCurrentProcessId());
    mkdirs_u8(work);
    lgb_limits_default(&lim, LGB_SHARE_MAX_DL);
    lim.max_entries = LGB_SHARE_MAX_ENTRIES;
    for (i = 0; i < 2 && rc != 0; i++) {
        if (lgb_prepare_file(p8, kExt[i], i ? LWJ_MAX_BYTES : LCS_MAX_BYTES, work, &lim, out, sizeof out, det, sizeof det, NULL) != LGB_OK)
            continue;
        MultiByteToWideChar(CP_UTF8, 0, out, -1, ww, 1300);
        rc = coll_import_one(root, ww, p8, id, cap, kind, msg, mcap);
        DeleteFileW(ww);
    }
    MultiByteToWideChar(CP_UTF8, 0, work, -1, ww, 1300);
    RemoveDirectoryW(ww);
    if (rc != 0 && mcap && !msg[0]) _snprintf_s(msg, mcap, _TRUNCATE, "no .sbcolors.json or .sbloadout.json in the zip");
    return rc;
}

int hg_coll_import(const char *root, const wchar_t *path, char *id, size_t cap, int *kind, char *msg, size_t mcap)
{
    char p8[1200];
    const size_t l = wcslen(path);
    if (mcap) msg[0] = 0;
    WideCharToMultiByte(CP_UTF8, 0, path, -1, p8, (int)sizeof p8, NULL, NULL);
    if (l > 4 && _wcsicmp(path + l - 4, L".zip") == 0) return coll_import_zip(root, p8, id, cap, kind, msg, mcap);
    return coll_import_one(root, path, p8, id, cap, kind, msg, mcap);
}

static int coll_import_one(const char *root, const wchar_t *path, const char *name8, char *id, size_t cap, int *kind, char *msg,
                           size_t mcap)
{
    static lcs_doc_t cd;
    static lwj_doc_t wd;
    static char buf[LCS_MAX_BYTES + 2];
    char title[170];
    const char *p8 = name8;
    size_t n = 0;
    int rc;
    const int zip = strlen(name8) > 4 && _stricmp(name8 + strlen(name8) - 4, ".zip") == 0;
    if (!rd_file(path, (uint8_t *)buf, LCS_MAX_BYTES + 1, &n)) return _snprintf_s(msg, mcap, _TRUNCATE, "not readable"), -1;
    rc = lcs_parse(buf, n, &cd);
    if (rc == LCS_OK) {
        lml_file_title(p8, zip ? ".zip" : ".sbcolors.json", title, sizeof title, 160);
        *kind = cd.ns == 0 ? HG_K_LIV : HG_K_COL;
        return hg_coll_add_cs(root, &cd, HG_SRC_FILE, NULL, title, id, cap) == 0 ? 0
                                                                                  : (_snprintf_s(msg, mcap, _TRUNCATE, "library"), -1);
    }
    if (rc != LCS_E_NOTCS) return _snprintf_s(msg, mcap, _TRUNCATE, "%s", cd.detail), -1;
    if (lwj_parse(buf, n, &wd) != LWJ_OK) return _snprintf_s(msg, mcap, _TRUNCATE, "%s", wd.detail), -1;
    lml_file_title(p8, zip ? ".zip" : ".sbloadout.json", title, sizeof title, 160);
    *kind = HG_K_WS;
    return hg_coll_add_ws(root, &wd, HG_SRC_FILE, NULL, title, id, cap) == 0 ? 0
                                                                              : (_snprintf_s(msg, mcap, _TRUNCATE, "library"), -1);
}

int hg_coll_rename(const char *root, const hg_item_t *it, const char *name, const char *desc, int pattern, int vt)
{
    static lcs_doc_t cd;
    static lwj_doc_t wd;
    lml_entry_t e = it->e;
    char pp[1300];
    wchar_t w[1300];
    if (it->src != HG_SRC_GAME && it->src != HG_SRC_MADE && it->src != HG_SRC_FILE) return -1;
    if (!lwj_head_ok(LWJ_F_NAME, name) || !lwj_text_ok(desc ? desc : "", LML_DESC)) return -1;
    lml_payload_path(root, it->lkind, it->id, pp, sizeof pp);
    if (!pp[0]) return -1;
    MultiByteToWideChar(CP_UTF8, 0, pp, -1, w, 1300);
    if (it->lkind == LML_K_COLORS) {
        if (lcs_read_file(w, &cd) != LCS_OK) return -1;
        strcpy_s(cd.name, sizeof cd.name, name);
        strcpy_s(cd.desc, sizeof cd.desc, desc ? desc : "");
        if (cd.ns == 1 && cd.nl == 0) {
            strcpy_s(cd.s[0].name, sizeof cd.s[0].name, name);
            strcpy_s(cd.s[0].desc, sizeof cd.s[0].desc, desc ? desc : "");
            if (pattern >= 0 && pattern < LCS_NPAT) cd.s[0].pattern = pattern;
            if (vt != -2 && (vt == LCS_ANY || lcs_vt_ok(vt))) cd.s[0].vt = vt;
        } else if (cd.nl == 1 && cd.ns == 0) {
            strcpy_s(cd.l[0].name, sizeof cd.l[0].name, name);
            strcpy_s(cd.l[0].desc, sizeof cd.l[0].desc, desc ? desc : "");
            if (vt != -2 && (vt == LCS_ANY || lcs_vt_ok(vt))) cd.l[0].vt = vt;
        }
        if (lcs_write_file(w, &cd) != 0) return -1;
    } else {
        if (lwj_read_file(w, &wd) != LWJ_OK) return -1;
        strcpy_s(wd.name, sizeof wd.name, name);
        strcpy_s(wd.desc, sizeof wd.desc, desc ? desc : "");
        if (lwj_write_file(w, &wd) != 0) return -1;
    }
    strcpy_s(e.name, sizeof e.name, name);
    strcpy_s(e.desc, sizeof e.desc, desc ? desc : "");
    return lml_update(root, it->lkind, it->id, &e) == LML_OK ? 0 : -1;
}

int hg_coll_removable(const hg_item_t *it) /* W930 (#272): Mitgeliefertes bleibt immer */
{
    return it && it->lkind && it->src != HG_SRC_INCL && it->e.src != LML_SRC_BUNDLED;
}

int hg_coll_remove(const char *root, const hg_item_t *it)
{
    if (!hg_coll_removable(it)) return -1;
    return lml_remove(root, it->lkind, it->id) == LML_OK ? 0 : -1;
}

/* ------------------------------------------------------------------ W922: eigene Eintraege ueberschreiben */
int hg_coll_own(const hg_item_t *it)
{
    return it && it->lkind && (it->src == HG_SRC_GAME || it->src == HG_SRC_MADE || it->src == HG_SRC_FILE) &&
           (it->e.src == LML_SRC_LOCAL || it->e.src == LML_SRC_GAME || it->e.src == LML_SRC_MADE);
}

/* neue Nutzdatei (Bytes) ueber eine Zwischendatei in den Eintrag; Herkunft/Erstelldatum bleiben, Name + "modified" neu */
static int save_payload(const char *root, const hg_item_t *it, const void *buf, size_t n, const char *name)
{
    char tp[1200];
    wchar_t w[1200];
    lml_entry_t e = it->e;
    int rc;
    if (strlen(name) >= sizeof e.name) return -1;
    strcpy_s(e.name, sizeof e.name, name);
    e.modified = (long long)time(NULL);
    _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s/hangar_save_%lu.tmp", root, GetCurrentProcessId());
    MultiByteToWideChar(CP_UTF8, 0, tp, -1, w, 1200);
    if (!wr_atomic(w, buf, n)) return -1;
    rc = lml_replace(root, it->lkind, it->id, &e, tp);
    DeleteFileW(w);
    return rc == LML_OK ? 0 : -1;
}

int hg_coll_save_ws(const char *root, const hg_item_t *it, const lwp_entry *e, int n, const char *name)
{
    static lwj_doc_t d;
    static char buf[LWJ_MAX_BYTES + 1];
    int len;
    if (!hg_coll_own(it) || it->kind != HG_K_WS || !e || n <= 0 || n > LWJ_MAXSETS || !lwj_head_ok(LWJ_F_NAME, name) ||
        hg_coll_load_ws(root, NULL, it, &d) != 0)
        return -1;
    memcpy(d.e, e, sizeof *e * (size_t)n);
    d.n = n;
    strcpy_s(d.name, sizeof d.name, name);
    if (lwj_pack_check(&d) != LWJ_OK) return -1;
    len = lwj_build(&d, buf, sizeof buf);
    return len < 0 ? -1 : save_payload(root, it, buf, (size_t)len, name);
}

int hg_coll_save_cs(const char *root, const hg_item_t *it, lcs_doc_t *d, const char *name)
{
    static char buf[LCS_MAX_BYTES + 1];
    int len;
    if (!hg_coll_own(it) || it->lkind != LML_K_COLORS || !d || !lwj_head_ok(LWJ_F_NAME, name)) return -1;
    strcpy_s(d->name, sizeof d->name, name);
    if (!lcs_valid(d)) return -1;
    len = lcs_build(d, buf, sizeof buf);
    return len < 0 ? -1 : save_payload(root, it, buf, (size_t)len, name);
}

int hg_coll_has_prev(const char *root, const hg_item_t *it)
{
    return hg_coll_own(it) && lml_prev_exists(root, it->lkind, it->id);
}

int hg_coll_undo_save(const char *root, const hg_item_t *it)
{
    return hg_coll_own(it) && lml_restore_prev(root, it->lkind, it->id) == LML_OK ? 0 : -1;
}

/* ------------------------------------------------------------------ W897 2d: Weapon shop */
int hg_ws_vt(int vt, lwp_vt *v)
{
    return vt >= 0 && vt < 32 && lwp_vt_from_rom(vt, v);
}

int hg_ws_options(int vt, int slot, uint8_t *ids, int cap)
{
    lwp_vt v;
    int i, k, n = 0;
    if (!hg_ws_vt(vt, &v) || slot < 0 || slot >= HG_WS_SLOTS) return 0;
    if (slot < 6 && v.fixed[slot]) {
        if (cap > 0) ids[n++] = v.factory[slot];
        return n;
    }
    {
        const int b = slot < 3 ? 0 : slot < 6 ? 1 : 2;
        for (i = 0; i < v.n[b] && v.list[b][i] != 0xFE && n < cap; i++) {
            const uint8_t w = v.list[b][i];
            if (b < 2 && w == LWP_NONE && (slot == 0 || slot == 3)) continue; /* Platz 1 nie leer */
            if (b < 2 && w != LWP_NONE && (w >= LWP_LIST_MAX || v.filt[b][w])) continue;
            for (k = 0; k < n && ids[k] != w; k++) {
            }
            if (k == n) ids[n++] = w;
        }
    }
    return n;
}

void hg_ws_factory(int vt, int type, lwp_entry *e)
{
    lwp_vt v;
    int s;
    memset(e, 0, sizeof *e);
    e->vt = (uint8_t)vt;
    e->type = (uint8_t)type;
    if (!hg_ws_vt(vt, &v)) return;
    for (s = 0; s < 6; s++) e->w[s] = v.factory[s];
    e->tank = v.list[2][0]; /* Neuanlage: Tank-Index 0 */
}

int hg_ws_same(const lwp_entry *a, const lwp_entry *b)
{
    return !memcmp(a->w, b->w, 6) && a->tank == b->tank;
}

int hg_ws_check(const lwp_entry *e, int *slot)
{
    lwp_vt v;
    uint16_t idx[6], t;
    uint8_t ids[LWP_LIST_MAX];
    int s, n, k, code = HG_WS_NOTALLOWED, at = -1;
    if (slot) *slot = -1;
    if (!hg_ws_vt(e->vt, &v) || e->type > 2) return HG_WS_NOVT;
    if (lwp_build(e, &v, idx, &t, NULL, 0)) return HG_WS_OK; /* die eine Regel */
    for (s = 0; s < HG_WS_SLOTS && at < 0; s++) { /* nur Begruendung: erster Platz, der nicht passt */
        const uint8_t w = s < 6 ? e->w[s] : e->tank;
        n = hg_ws_options(e->vt, s, ids, LWP_LIST_MAX);
        for (k = 0; k < n && ids[k] != w; k++) {
        }
        if (k < n) continue;
        at = s;
        code = s == 6 ? HG_WS_TANK : (v.fixed[s] ? HG_WS_FIXED : ((s == 0 || s == 3) && w == LWP_NONE) ? HG_WS_EMPTY1 : HG_WS_NOTALLOWED);
    }
    if (slot) *slot = at;
    return code;
}

/* ------------------------------------------------------------------ W897 2c: Share packs */
void hg_gb_upload_url(int cat, char *out, size_t cap)
{
    _snprintf_s(out, cap, _TRUNCATE, "https://gamebanana.com/mods/cats/%d", cat);
}

static void credit_add(hg_pack_info_t *inf, const hg_item_t *it)
{
    char t[260];
    const size_t l = strlen(inf->credits);
    _snprintf_s(t, sizeof t, _TRUNCATE, "%s%s by %s", l ? "; " : "", it->e.name, it->e.author[0] ? it->e.author : "unknown author");
    hg_u8_cut(t, sizeof t - 1);
    if (l + strlen(t) < sizeof inf->credits - 4) strcat_s(inf->credits, sizeof inf->credits, t);
    else if (!strstr(inf->credits, "...")) strcat_s(inf->credits, sizeof inf->credits, " ...");
    inf->nforeign++;
}

int hg_pack_build(const char *root, const wchar_t *incl, const hg_item_t *it, const int *sel, int nsel, const char *name,
                  const char *author, const char *desc, lwj_doc_t *ws, lcs_doc_t *cs, hg_pack_info_t *inf)
{
    static lwj_doc_t wd;
    static lcs_doc_t cd;
    int i, k, m;
    memset(inf, 0, sizeof *inf);
    inf->conflict_vt = inf->conflict_type = -1;
    memset(ws, 0, sizeof *ws);
    memset(cs, 0, sizeof *cs);
    for (i = 0; i < nsel; i++) {
        const hg_item_t *e = &it[sel[i]];
        const int foreign = e->src == HG_SRC_MOD || e->src == HG_SRC_INCL || e->src == HG_SRC_FILE;
        if (e->kind == HG_K_WS) {
            if (hg_coll_load_ws(root, incl, e, &wd) != 0) {
                inf->unreadable = 1;
                continue;
            }
            for (k = 0; k < wd.n; k++) {
                for (m = 0; m < ws->n; m++)
                    if (ws->e[m].vt == wd.e[k].vt && ws->e[m].type == wd.e[k].type) break;
                if (m < ws->n) {
                    if (inf->conflict_vt < 0) inf->conflict_vt = wd.e[k].vt, inf->conflict_type = wd.e[k].type;
                    continue;
                }
                if (ws->n >= LWJ_MAXSETS) {
                    inf->too_many = 1;
                    break;
                }
                ws->e[ws->n++] = wd.e[k];
            }
            inf->nws++;
        } else {
            if (hg_coll_load_cs(root, e, &cd) != 0) {
                inf->unreadable = 1;
                continue;
            }
            for (k = 0; k < cd.ns; k++) {
                if (cs->ns >= LCS_MAXS) inf->too_many = 1;
                else cs->s[cs->ns++] = cd.s[k];
            }
            for (k = 0; k < cd.nl; k++) {
                if (cs->nl >= LCS_MAXL) inf->too_many = 1;
                else cs->l[cs->nl++] = cd.l[k];
            }
            inf->ncs++;
        }
        if (foreign) credit_add(inf, e);
    }
    for (m = 0; m < 2; m++) {
        char *nm = m ? cs->name : ws->name, *au = m ? cs->author : ws->author, *de = m ? cs->desc : ws->desc;
        char *cr = m ? cs->credits : ws->credits;
        strcpy_s(nm, 96, name ? name : "");
        strcpy_s(au, 96, author ? author : "");
        strcpy_s(de, 1000, desc ? desc : "");
        /* R1 SOLLTE 4: neutrale Nennung - ob eine Erlaubnis vorliegt, sagt der Hangar nicht (Hinweis bleibt im Fenster) */
        if (inf->credits[0]) {
            _snprintf_s(cr, 500, _TRUNCATE, "Includes %s", inf->credits);
            hg_u8_cut(cr, 499);
        }
    }
    /* Waffensaetze sortiert nach VT, Typ (wie die Packs von W892) */
    for (i = 1; i < ws->n; i++)
        for (k = i; k > 0 && (ws->e[k - 1].vt > ws->e[k].vt || (ws->e[k - 1].vt == ws->e[k].vt && ws->e[k - 1].type > ws->e[k].type)); k--) {
            const lwp_entry t = ws->e[k];
            ws->e[k] = ws->e[k - 1];
            ws->e[k - 1] = t;
        }
    if (!inf->nws && !inf->ncs) return inf->unreadable ? -1 : 1;
    if (inf->conflict_vt >= 0 || inf->too_many || inf->unreadable) return -1;
    return inf->nws && inf->ncs ? 2 : 0;
}

/* ------------------------------------------------------------------ W897 2b: Farben fuer neue Piloten */
void hg_lcr_from_lcs(const lcs_pat *p, int vt, int pat, lcr_entry *e)
{
    int k;
    memset(e, 0, sizeof *e);
    e->vt = (uint8_t)vt;
    e->pat = (uint8_t)pat;
    for (k = 0; k < LCS_NPART; k++) {
        if (p->p[k].fac) {
            e->v[k * 3] = e->v[k * 3 + 1] = e->v[k * 3 + 2] = -1;
        } else {
            e->v[k * 3] = (int8_t)p->p[k].h;
            e->v[k * 3 + 1] = (int8_t)p->p[k].l;
            e->v[k * 3 + 2] = (int8_t)p->p[k].s;
        }
    }
}

int hg_lcr_merge(lcr_entry *tab, int n, int cap, const lcr_entry *add, int na)
{
    int i, k;
    for (i = 0; i < na; i++) {
        for (k = 0; k < n; k++)
            if (tab[k].vt == add[i].vt && tab[k].pat == add[i].pat) break;
        if (k < n) tab[k] = add[i];
        else if (n < cap) tab[n++] = add[i];
    }
    return n;
}

int hg_lcr_load(const wchar_t *path, lcr_entry *e, int cap, char *name, size_t ncap)
{
    FILE *f = NULL;
    char line[LCR_LINE + 8];
    int n = 0;
    if (ncap) name[0] = 0;
    if (!path || !path[0] || is_reparse_w(path) || _wfopen_s(&f, path, L"rb") != 0 || !f) return -1;
    while (fgets(line, sizeof line, f)) {
        lcr_entry x;
        if (!strncmp(line, "# name: ", 8) && ncap) {
            line[strcspn(line, "\r\n")] = 0;
            if (lwj_text_ok(line + 8, 80)) strcpy_s(name, ncap, line + 8);
            continue;
        }
        if (lcr_parse_line(line, &x) == 1 && n < cap) e[n++] = x;
    }
    fclose(f);
    return n;
}

int hg_lcr_save(const wchar_t *path, const lcr_entry *e, int n, const char *name)
{
    char *buf = (char *)malloc((size_t)(n + 4) * (LCR_LINE + 2));
    size_t o = 0, cap = (size_t)(n + 4) * (LCR_LINE + 2);
    int i, rc;
    char nm[100];
    if (!buf) return -1;
    clean_label(name ? name : "", nm, sizeof nm);
    o += (size_t)_snprintf_s(buf, cap, _TRUNCATE, "# Steelbound Hangar: VT colors for new pilots (VT Pattern 11 x H L S, -1 = factory)\n# name: %s\n", nm);
    for (i = 0; i < n; i++) {
        const int w = lcr_format_line(&e[i], buf + o, cap - o - 2);
        if (w < 0) {
            free(buf);
            return -1;
        }
        o += (size_t)w;
        buf[o++] = '\n';
        buf[o] = 0;
    }
    rc = wr_atomic(path, buf, o) ? 0 : -1;
    free(buf);
    return rc;
}

/* ------------------------------------------------------------------ W897 2b: naechste Farbe des Spielmenues */
void hg_menu_rgb(int h, int l, int s, uint8_t rgb[3])
{
    lcs_rgb(lcs_n2f(((h % 100) + 100) % 100), lcs_n2f(l), lcs_n2f(s), 0, rgb);
}

double hg_model_gain(float l)
{
    const double L = (double)l * 100.0, amp = 30.0 + 35.0 * (double)l;
    return (HG_LOOK_T0 + HG_LOOK_TL * L) / (3.0 * amp);
}

void hg_look_rgb(int look, float l, uint8_t rgb[3])
{
    const double g = hg_model_gain(l);
    int k;
    if (look != HG_LOOK_MODEL) return;
    for (k = 0; k < 3; k++) {
        const double v = (double)rgb[k] * g + 0.5;
        rgb[k] = (uint8_t)(v > 255.0 ? 255.0 : v);
    }
}

/* sRGB -> CIELAB (D65), Linearisierung per Tabelle */
static void near_lab(const uint8_t c[3], double lab[3])
{
    static double lut[256];
    static int init;
    double r, g, b, x, y, z;
    int i;
    if (!init) {
        for (i = 0; i < 256; i++) {
            const double v = i / 255.0;
            lut[i] = v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
        }
        init = 1;
    }
    r = lut[c[0]], g = lut[c[1]], b = lut[c[2]];
    x = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047;
    y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    z = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883;
#define NEAR_F(t) ((t) > 216.0 / 24389.0 ? cbrt(t) : (24389.0 / 27.0 * (t) + 16.0) / 116.0)
    x = NEAR_F(x), y = NEAR_F(y), z = NEAR_F(z);
#undef NEAR_F
    lab[0] = 116.0 * y - 16.0;
    lab[1] = 500.0 * (x - y);
    lab[2] = 200.0 * (y - z);
}

static double near_d(const double a[3], const double b[3])
{
    const double d0 = a[0] - b[0], d1 = a[1] - b[1], d2 = a[2] - b[2];
    return d0 * d0 + d1 * d1 + d2 * d2;
}

double hg_delta_e(const uint8_t a[3], const uint8_t b[3])
{
    double la[3], lb[3];
    near_lab(a, la);
    near_lab(b, lb);
    return sqrt(near_d(la, lb));
}

void hg_nearest(const uint8_t want[3], hg_near_t *r)
{
    int h, l, s, bh = 0, bl = 0, bs = 0, h0, l0, s0;
    double best = 1e30, w[3], cl[3], d;
    uint8_t c[3];
    near_lab(want, w);
    /* grob (jeder 2. Farbton/Helligkeitswert, jeder 4. Saettigungswert), dann um den Besten herum fein */
    for (h = 0; h < 100; h += 2)
        for (l = 0; l <= 100; l += 2)
            for (s = 0; s <= 100; s += 4) {
                hg_menu_rgb(h, l, s, c);
                near_lab(c, cl);
                d = near_d(cl, w);
                if (d < best) best = d, bh = h, bl = l, bs = s;
            }
    h0 = bh, l0 = bl, s0 = bs;
    for (h = h0 - 3; h <= h0 + 3; h++)
        for (l = max(0, l0 - 3); l <= min(100, l0 + 3); l++)
            for (s = max(0, s0 - 5); s <= min(100, s0 + 5); s++) {
                hg_menu_rgb(h, l, s, c);
                near_lab(c, cl);
                d = near_d(cl, w);
                if (d < best) best = d, bh = ((h % 100) + 100) % 100, bl = l, bs = s;
            }
    memset(r, 0, sizeof *r);
    r->h = bh, r->l = bl, r->s = bs;
    hg_menu_rgb(bh, bl, bs, r->rgb);
    r->de10 = (int)(hg_delta_e(r->rgb, want) * 10.0 + 0.5);
    /* Menue-Schritt an dieser Stelle: groesste Aenderung bei +-1 in H, L oder S */
    {
        static const int dv[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
        int i, st = 0;
        for (i = 0; i < 6; i++) {
            const int nl = bl + dv[i][1], ns = bs + dv[i][2];
            if (nl < 0 || nl > 100 || ns < 0 || ns > 100) continue;
            hg_menu_rgb(bh + dv[i][0], nl, ns, c);
            st = max(st, (int)(hg_delta_e(c, r->rgb) * 10.0 + 0.5));
        }
        r->step10 = st;
    }
    r->off = r->de10 > max(HG_DE_OFF, r->step10);
}
