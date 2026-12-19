/* launcher_alpha.c - W272 ALPHA-TEST: Testwerkzeuge der Alpha (siehe
 * launcher_alpha.h). Rein bzw. nur Dateisystem; die Seite selbst steht in
 * launcher_alpha.inc (in launcher_gui.c eingebunden). */
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <winioctl.h>
#include "sb_client_mutex.h" /* W575 AV-070 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "launcher_alpha.h"
#include "launcher_app.h"
#include "launcher_cfg.h"
#include "launcher_u8.h"
#include "sb_lang.h"
#include "sb_userdata.h"
#include "sb_sha256.h"
#include "iso_vfs.h"

#define printf cli_printf
#define LA_P 1100 /* Pfadpuffer (Zeichen) */

/* ------------------------------------------------------------------ */
/* VT-Tabelle                                                          */
/* ------------------------------------------------------------------ */
static const char *const kVtName[LA_VT_MAX + 1] = {
    "",              "Vitzh",         "M-Vitzh",          "Vortex",        "Juggernaut",
    "D3EYE",         "Falchion",      "Blade",            "Decider",       "Scare Face",
    "Scare Face A1", "Prominence M1", "Prominence M2",    "Prominence M1-WA",
    "Scare Face II", "Rapier",        "Quasar",           "Jaralaccs C",   "Jaralaccs NS",
    "Jaralaccs N",   "Regal Dress N", "Regal Dress A",    "Behemoth",
};
/* Gemessene EU-Werte (Feld 0xBC; -1 = Datei fehlt im Spiel). */
static const signed char kVtGen[LA_VT_MAX + 1] = {
    -1, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, 1, -1, 0, 1, 1, 2, 1, 1, 1, 2, 2, 2,
};
static const char *const kDiffName[LA_DIFF_MAX + 1] = {
    "Rookie", "Normal", "Veteran", "Desperado", "Magnum Force", "Armageddon",
};

const char *la_vt_name(int model)
{
    return (model >= 1 && model <= LA_VT_MAX) ? kVtName[model] : "";
}

const char *la_diff_name(int diff)
{
    return (diff >= 0 && diff <= LA_DIFF_MAX) ? kDiffName[diff] : NULL;
}

static void vt_count(la_vtlist_t *l)
{
    int m;
    l->n = 0;
    l->m[0].present = 0; /* Platzhalter, nie angeboten */
    for (m = 1; m <= LA_VT_MAX; m++) {
        l->n += l->m[m].present ? 1 : 0;
    }
}

void la_vt_fallback(la_vtlist_t *l)
{
    int m;
    memset(l, 0, sizeof *l);
    for (m = 1; m <= LA_VT_MAX; m++) {
        l->m[m].present = kVtGen[m] >= 0;
        l->m[m].gen = kVtGen[m];
        l->m[m].size = (m == 13 || m == 18) ? 240u : LA_VT_FULL_SIZE;
    }
    l->src = LA_SRC_FALLBACK;
    vt_count(l);
}

void la_vt_parse(const uint8_t *data, uint32_t n, la_vt_t *out)
{
    memset(out, 0, sizeof *out);
    out->present = 1;
    out->size = n;
    out->gen = -1;
    if (data && n >= 0xC0) {
        out->gen = (int)((uint32_t)data[0xBC] | ((uint32_t)data[0xBD] << 8) |
                         ((uint32_t)data[0xBE] << 16) | ((uint32_t)data[0xBF] << 24));
    }
}

int la_vt_scan_folder(const char *game_root_u8, la_vtlist_t *l)
{
    int m;
    memset(l, 0, sizeof *l);
    l->src = LA_SRC_FOLDER;
    if (!game_root_u8 || !game_root_u8[0]) {
        return 0;
    }
    for (m = 1; m <= LA_VT_MAX; m++) {
        char p[LA_P];
        FILE *f = NULL;
        uint8_t b[0x100];
        size_t got;
        long sz;
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\Media\\EngData\\ENGDAT%02d.ENG", game_root_u8, m);
        if (u8_fopen_s(&f, p, "rb") != 0 || !f) {
            continue;
        }
        got = fread(b, 1, sizeof b, f);
        fseek(f, 0, SEEK_END);
        sz = ftell(f);
        fclose(f);
        la_vt_parse(b, (uint32_t)got, &l->m[m]);
        l->m[m].size = sz > 0 ? (unsigned)sz : (unsigned)got;
    }
    vt_count(l);
    return l->n > 0;
}

int la_vt_scan_image(const char *image_u8, la_vtlist_t *l)
{
    char acp[LA_P], e[320];
    iso_vfs_t *v;
    int m;
    DWORD a;
    memset(l, 0, sizeof *l);
    l->src = LA_SRC_IMAGE;
    if (!image_u8 || !image_u8[0]) {
        return 0;
    }
    a = u8_GetFileAttributes(image_u8);
    if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) {
        return 0;
    }
    if (u8_to_acp(image_u8, acp, sizeof acp) == 2) {
        return 0;
    }
    v = iso_vfs_open(acp, e, sizeof e);
    if (!v) {
        return 0;
    }
    for (m = 1; m <= LA_VT_MAX; m++) {
        char rel[64];
        uint8_t b[0x100];
        uint32_t got = 0;
        iso_vfs_stat_t st;
        int node;
        _snprintf_s(rel, sizeof rel, _TRUNCATE, "Media\\EngData\\ENGDAT%02d.ENG", m);
        node = iso_vfs_lookup(v, rel, NULL);
        if (node < 0 || iso_vfs_stat(v, node, &st) != 0 || st.is_dir) {
            continue;
        }
        if (iso_vfs_read(v, node, 0, b, sizeof b, &got) != 0) {
            continue;
        }
        la_vt_parse(b, got, &l->m[m]);
        l->m[m].size = st.size;
    }
    iso_vfs_close(v);
    vt_count(l);
    return l->n > 0;
}

void la_vt_scan(const launcher_settings_t *s, la_vtlist_t *l)
{
    if (s && s->game_image[0]) {
        if (la_vt_scan_image(s->game_image, l)) {
            return;
        }
    } else if (s && s->media_root[0]) {
        if (la_vt_scan_folder(s->media_root, l)) {
            return;
        }
    }
    la_vt_fallback(l);
}

/* ------------------------------------------------------------------ */
/* Pruefung                                                            */
/* ------------------------------------------------------------------ */
int la_check(const la_sel_t *sel, const la_vtlist_t *l, la_check_t *res)
{
    int v = sel->vt, m;
    memset(res, 0, sizeof *res);
    res->suggest = *sel;
    res->suggest.skip_intro = sel->skip_intro ? 1 : 0;
    if (sel->mission < 0 || sel->mission > LA_MISSION_MAX) {
        res->bad_mission = 1;
        res->suggest.mission = sel->mission < 0 ? 0 : LA_MISSION_MAX;
        res->key = "gui.alpha_err_mission";
    }
    if (v != -1) {
        int lo = 0, hi = 0;
        if (v < 1 || v > LA_VT_MAX) {
            res->bad_vt = 2;
            if (!res->key) {
                res->key = "gui.alpha_err_vtrange";
            }
            if (v > LA_VT_MAX) {
                for (m = LA_VT_MAX; m >= 1 && !lo; m--) {
                    lo = l->m[m].present ? m : 0;
                }
            } else if (v == 0) { /* Platzhalter: naechstes echtes Modell */
                for (m = 1; m <= LA_VT_MAX && !hi; m++) {
                    hi = l->m[m].present ? m : 0;
                }
            }
            res->suggest.vt = lo ? lo : hi ? hi : -1;
        } else if (!l->m[v].present) {
            res->bad_vt = 1;
            if (!res->key) {
                res->key = "gui.alpha_err_vt";
            }
            for (m = v - 1; m >= 1 && !lo; m--) {
                lo = l->m[m].present ? m : 0;
            }
            for (m = v + 1; m <= LA_VT_MAX && !hi; m++) {
                hi = l->m[m].present ? m : 0;
            }
            res->suggest.vt = lo ? lo : hi ? hi : -1;
            res->alt_vt = (lo && hi) ? hi : 0;
        }
    }
    if (sel->diff < -1 || sel->diff > LA_DIFF_MAX) {
        res->bad_diff = 1;
        res->suggest.diff = sel->diff < -1 ? -1 : LA_DIFF_MAX;
        if (!res->key) {
            res->key = "gui.alpha_err_diff";
        }
    }
    return res->key != NULL;
}

static void mis_label(int m, char *out, size_t cap)
{
    if (m == 0) {
        strncpy_s(out, cap, LT("gui.alpha_mis_training"), _TRUNCATE);
    } else {
        _snprintf_s(out, cap, _TRUNCATE, LT("gui.alpha_mis_n"), m);
    }
}

static void vt_label(int v, char *out, size_t cap)
{
    if (v < 1) {
        strncpy_s(out, cap, LT("gui.alpha_vt_default"), _TRUNCATE);
    } else {
        _snprintf_s(out, cap, _TRUNCATE, "%d %s", v, la_vt_name(v));
    }
}

static void diff_label(int d, char *out, size_t cap)
{
    if (d < 0) {
        strncpy_s(out, cap, LT("gui.alpha_diff_default"), _TRUNCATE);
    } else {
        _snprintf_s(out, cap, _TRUNCATE, "%d %s", d, la_diff_name(d));
    }
}

void la_check_text(const la_sel_t *sel, const la_check_t *res, char *out, size_t cap)
{
    char a[160], b[160], c[400], d[160], line[600];
    strncpy_s(out, cap, LT("gui.alpha_inv_head"), _TRUNCATE);
    if (res->bad_mission) {
        _snprintf_s(line, sizeof line, _TRUNCATE, LT("gui.alpha_err_mission"), sel->mission);
        strcat_s(out, cap, "\n");
        strcat_s(out, cap, line);
    }
    if (res->bad_vt == 1) {
        _snprintf_s(line, sizeof line, _TRUNCATE, LT("gui.alpha_err_vt"), sel->vt, la_vt_name(sel->vt));
        strcat_s(out, cap, "\n");
        strcat_s(out, cap, line);
    } else if (res->bad_vt == 2) {
        _snprintf_s(line, sizeof line, _TRUNCATE, LT("gui.alpha_err_vtrange"), sel->vt);
        strcat_s(out, cap, "\n");
        strcat_s(out, cap, line);
    }
    if (res->bad_diff) {
        _snprintf_s(line, sizeof line, _TRUNCATE, LT("gui.alpha_err_diff"), sel->diff);
        strcat_s(out, cap, "\n");
        strcat_s(out, cap, line);
    }
    mis_label(res->suggest.mission, a, sizeof a);
    vt_label(res->suggest.vt, b, sizeof b);
    if (res->alt_vt) {
        vt_label(res->alt_vt, d, sizeof d);
        _snprintf_s(c, sizeof c, _TRUNCATE, LT("gui.alpha_suggest_or"), b, d);
    } else {
        strcpy_s(c, sizeof c, b);
    }
    diff_label(res->suggest.diff, d, sizeof d);
    _snprintf_s(line, sizeof line, _TRUNCATE, LT("gui.alpha_suggest"), a, c, d);
    strcat_s(out, cap, "\n");
    strcat_s(out, cap, line);
}

void la_suggest_cli(const la_check_t *res, char *out, size_t cap)
{
    _snprintf_s(out, cap, _TRUNCATE, "--alpha-mission %d --alpha-vt %d --alpha-diff %d%s",
                res->suggest.mission, res->suggest.vt, res->suggest.diff,
                res->suggest.skip_intro ? " --alpha-skip-intro" : "");
}

/* ------------------------------------------------------------------ */
/* Start-Kette                                                         */
/* ------------------------------------------------------------------ */
/* Pfad fuer die --set-Kette: muss in der aktiven Codepage darstellbar sein
 * (Client liest per GetCommandLineA; seit W455 UTF-8, also jeder Pfad),
 * kein '"', ';' -> "\;". */
static int chain_path(const char *u8, char *out, size_t cap)
{
    char acp[LA_P], back[LA_P * 2];
    size_t i, j = 0;
    if (!u8 || !u8[0] || strchr(u8, '"')) {
        return 1;
    }
    if (u8_to_acp(u8, acp, sizeof acp) == 2) {
        return 1;
    }
    u8_from_acp(acp, back, sizeof back);
    for (i = 0; back[i]; i++) {
        if (j + 3 >= cap) {
            return 2;
        }
        if (back[i] == ';') {
            out[j++] = '\\';
        }
        out[j++] = back[i];
    }
    out[j] = '\0';
    return 0;
}

int la_extra_args(const la_sel_t *sel, const char *hdd_eu_u8, const char *hdd_us_u8,
                  char *out, size_t cap)
{
    char eu[LA_P * 2], us[LA_P * 2];
    int rc, n;
    out[0] = '\0';
    if ((rc = chain_path(hdd_eu_u8, eu, sizeof eu)) != 0 ||
        (rc = chain_path(hdd_us_u8, us, sizeof us)) != 0) {
        return rc;
    }
    n = _snprintf_s(out, cap, _TRUNCATE,
                    "mission_autostart=%d;mission_vt=%d;mission_difficulty=%d;"
                    "mission_skip_intro=%d;hdd_root=%s;hdd_root_us=%s",
                    sel->mission, sel->vt, sel->diff, sel->skip_intro ? 1 : 0, eu, us);
    if (n < 0) {
        out[0] = '\0';
        return 2;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Testordner                                                          */
/* ------------------------------------------------------------------ */
static void strip_sep(char *p)
{
    size_t n = strlen(p);
    while (n > 3 && (p[n - 1] == '\\' || p[n - 1] == '/')) {
        p[--n] = '\0';
    }
}

void la_data_root(const char *client_dir, char *out, size_t cap)
{
    char p[1024];
    if (sb_userdata_path_peek(SB_UD_ROOT, p, sizeof p) == 1) {
        u8_from_acp(p, out, cap);
    } else {
        wchar_t a[LA_P], b[LA_P];
        u8_to_w(client_dir ? client_dir : ".", a, LA_P);
        if (GetFullPathNameW(a, LA_P, b, NULL) > 0) {
            w_to_u8(b, out, (int)cap);
        } else {
            strcpy_s(out, cap, client_dir ? client_dir : ".");
        }
    }
    strip_sep(out);
}

void la_test_dirs(const char *data_root, char *root, char *eu, char *us, size_t cap)
{
    char r[LA_P];
    strcpy_s(r, sizeof r, data_root ? data_root : "");
    strip_sep(r);
    if (root) {
        _snprintf_s(root, cap, _TRUNCATE, "%s\\alpha_test", r);
    }
    if (eu) {
        _snprintf_s(eu, cap, _TRUNCATE, "%s\\alpha_test\\HDD", r);
    }
    if (us) {
        _snprintf_s(us, cap, _TRUNCATE, "%s\\alpha_test\\HDD_US", r);
    }
}

static int norm_full(const char *u8, wchar_t *out, DWORD cap)
{
    wchar_t w[LA_P];
    DWORD n;
    size_t L;
    if (!u8 || !u8[0]) {
        return 0;
    }
    u8_to_w(u8, w, LA_P);
    n = GetFullPathNameW(w, cap, out, NULL);
    if (n == 0 || n >= cap) {
        return 0;
    }
    L = wcslen(out);
    while (L > 3 && out[L - 1] == L'\\') {
        out[--L] = L'\0';
    }
    return 1;
}

/* Echter Zielpfad (Verknuepfungen aufgeloest), nur fuer vorhandene Ordner.
 * Oeffnet nur den Ordner selbst (kein Zugriff auf Inhalte). */
static int final_path(const wchar_t *p, wchar_t *out, DWORD cap)
{
    HANDLE h = CreateFileW(p, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    DWORD n;
    size_t L;
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    n = GetFinalPathNameByHandleW(h, out, cap, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(h);
    if (n == 0 || n >= cap) {
        return 0;
    }
    if (wcsncmp(out, L"\\\\?\\UNC\\", 8) == 0) {
        memmove(out + 1, out + 7, (wcslen(out + 7) + 1) * sizeof(wchar_t));
        out[0] = L'\\';
    } else if (wcsncmp(out, L"\\\\?\\", 4) == 0) {
        memmove(out, out + 4, (wcslen(out + 4) + 1) * sizeof(wchar_t));
    }
    L = wcslen(out);
    while (L > 3 && out[L - 1] == L'\\') {
        out[--L] = L'\0';
    }
    return 1;
}

static int rel_w(const wchar_t *a, const wchar_t *b)
{
    size_t la = wcslen(a), lb = wcslen(b);
    if (!la || !lb) {
        return 0;
    }
    if (la == lb && _wcsicmp(a, b) == 0) {
        return 1;
    }
    if (la > lb && _wcsnicmp(a, b, lb) == 0 && (a[lb] == L'\\' || b[lb - 1] == L'\\')) {
        return 2;
    }
    if (lb > la && _wcsnicmp(a, b, la) == 0 && (b[la] == L'\\' || a[la - 1] == L'\\')) {
        return 3;
    }
    return 0;
}

int la_path_rel(const char *a_u8, const char *b_u8)
{
    wchar_t a[LA_P], b[LA_P], fa[LA_P], fb[LA_P];
    int r;
    if (!norm_full(a_u8, a, LA_P) || !norm_full(b_u8, b, LA_P)) {
        return 0;
    }
    r = rel_w(a, b);
    if (r) {
        return r;
    }
    if (final_path(a, fa, LA_P) && final_path(b, fb, LA_P)) {
        return rel_w(fa, fb);
    }
    return 0;
}

/* Inhalt eines Ordners loeschen, ohne Reparse-Points zu folgen
 * (Verknuepfung selbst wird entfernt, ihr Ziel bleibt). 0 = ok. */
static int del_contents(const wchar_t *dir, int depth)
{
    wchar_t pat[LA_P + 4], full[LA_P + 270];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int bad = 0;
    if (depth > 32) {
        return 1;
    }
    _snwprintf_s(pat, LA_P + 4, _TRUNCATE, L"%s\\*", dir);
    h = FindFirstFileExW(pat, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, 0);
    if (h == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : 1;
    }
    do {
        DWORD a = fd.dwFileAttributes;
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
            continue;
        }
        if (_snwprintf_s(full, LA_P + 270, _TRUNCATE, L"%s\\%s", dir, fd.cFileName) < 0) {
            bad = 1;
            continue;
        }
        if ((a & FILE_ATTRIBUTE_READONLY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT)) {
            SetFileAttributesW(full, a & ~FILE_ATTRIBUTE_READONLY);
        }
        if (a & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(a & FILE_ATTRIBUTE_REPARSE_POINT)) {
                bad |= del_contents(full, depth + 1);
            }
            if (!RemoveDirectoryW(full)) {
                bad = 1;
            }
        } else if (!DeleteFileW(full)) {
            bad = 1;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return bad;
}

static int guard_hit(const char *test_root, const char *const *real, int nreal)
{
    int i;
    for (i = 0; i < nreal; i++) {
        if (real[i] && real[i][0] && la_path_rel(test_root, real[i]) != 0) {
            return 1;
        }
    }
    return 0;
}

int la_prepare(const char *test_root_u8, const char *const *real_u8, int nreal, int dry,
               const char **err_key)
{
    wchar_t wr[LA_P], we[LA_P + 16], wu[LA_P + 16];
    DWORD a;
    *err_key = NULL;
    if (!norm_full(test_root_u8, wr, LA_P)) {
        *err_key = "gui.alpha_err_mkdir";
        return 1;
    }
    if (guard_hit(test_root_u8, real_u8, nreal)) {
        *err_key = "gui.alpha_err_guard";
        return 1;
    }
    if (dry) {
        return 0;
    }
    a = GetFileAttributesW(wr);
    if (a != INVALID_FILE_ATTRIBUTES) {
        if (!(a & FILE_ATTRIBUTE_DIRECTORY)) {
            *err_key = "gui.alpha_err_clean";
            return 1;
        }
        if (a & FILE_ATTRIBUTE_REPARSE_POINT) { /* nur die Verknuepfung entfernen */
            if (!RemoveDirectoryW(wr)) {
                *err_key = "gui.alpha_err_clean";
                return 1;
            }
        } else if (del_contents(wr, 0) != 0) {
            *err_key = "gui.alpha_err_clean";
            return 1;
        }
    }
    {
        char r8[LA_P * 3];
        w_to_u8(wr, r8, (int)sizeof r8);
        lcfg_mkdir_p(r8);
    }
    _snwprintf_s(we, LA_P + 16, _TRUNCATE, L"%s\\HDD", wr);
    _snwprintf_s(wu, LA_P + 16, _TRUNCATE, L"%s\\HDD_US", wr);
    CreateDirectoryW(we, NULL);
    CreateDirectoryW(wu, NULL);
    a = GetFileAttributesW(we);
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY) ||
        (a = GetFileAttributesW(wu)) == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) {
        *err_key = "gui.alpha_err_mkdir";
        return 1;
    }
    /* Zweite Pruefung mit echten Zielpfaden (Ordner existiert jetzt):
     * liegt der Datenordner hinter einer Verknuepfung im echten HDD,
     * die eben angelegten leeren Ordner wieder entfernen. */
    if (guard_hit(test_root_u8, real_u8, nreal)) {
        RemoveDirectoryW(wu);
        RemoveDirectoryW(we);
        RemoveDirectoryW(wr);
        *err_key = "gui.alpha_err_guard";
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* A/B-Schalter (user.cfg)                                             */
/* ------------------------------------------------------------------ */
static int line_key(const char *ln, const char *key, const char **val)
{
    size_t kl = strlen(key);
    while (*ln == ' ' || *ln == '\t') {
        ln++;
    }
    if (strncmp(ln, key, kl) != 0) {
        return 0;
    }
    ln += kl;
    while (*ln == ' ' || *ln == '\t') {
        ln++;
    }
    if (*ln != '=') {
        return 0;
    }
    if (val) {
        *val = ln + 1;
    }
    return 1;
}

int la_cfg_set(const char *path, const char *key, const char *val)
{
    FILE *f = NULL;
    char *out, ln[4096];
    size_t cap = 64 * 1024, len = 0;
    int done = 0;
    if (u8_fopen_s(&f, path, "r") == 0 && f) {
        fseek(f, 0, SEEK_END);
        cap = (size_t)ftell(f) + 4096;
        fseek(f, 0, SEEK_SET);
        if (cap > 1024 * 1024 + 4096) {
            fclose(f);
            return 1;
        }
    } else {
        f = NULL;
    }
    out = (char *)malloc(cap);
    if (!out) {
        if (f) {
            fclose(f);
        }
        return 1;
    }
    out[0] = '\0';
    if (f) {
        while (fgets(ln, sizeof ln, f)) {
            char *nl = ln + strcspn(ln, "\r\n");
            *nl = '\0';
            if (line_key(ln, key, NULL)) {
                if (!done) {
                    len += (size_t)_snprintf_s(out + len, cap - len, _TRUNCATE, "%s=%s\n", key, val);
                    done = 1;
                }
                continue; /* Dubletten fallen weg */
            }
            len += (size_t)_snprintf_s(out + len, cap - len, _TRUNCATE, "%s\n", ln);
        }
        fclose(f);
    }
    if (!done) {
        len += (size_t)_snprintf_s(out + len, cap - len, _TRUNCATE, "[render]\n%s=%s\n", key, val);
    }
    if (u8_fopen_s(&f, path, "w") != 0 || !f) {
        free(out);
        return 1;
    }
    fwrite(out, 1, len, f);
    fclose(f);
    free(out);
    return 0;
}

/* ------------------------------------------------------------------ */
/* CLI                                                                 */
/* ------------------------------------------------------------------ */
/* W575 AV-070: irgendein Client dieser Sitzung (Rueckfall-Mutex des Clients, sb_client_mutex.h) - gleiche Bedeutung
 * wie bisher "irgendein sb_ldr.exe", aber ohne Prozessliste. */
static int la_client_running(void)
{
    return sbcm_exists_or_denied(SBCM_ANY);
}

static int cli_check_list(const la_vtlist_t *l, const la_sel_t *sel)
{
    la_check_t r;
    char msg[2000];
    if (!la_check(sel, l, &r)) {
        return 0;
    }
    la_check_text(sel, &r, msg, sizeof msg);
    printf("FEHLER: %s\n", msg);
    la_suggest_cli(&r, msg, sizeof msg);
    printf("Vorschlag: %s\n", msg);
    return 3;
}

int la_cli_check(const launcher_settings_t *s, const la_sel_t *sel)
{
    la_vtlist_t l;
    la_vt_scan(s, &l);
    return cli_check_list(&l, sel);
}

int la_cli_apply(const char *client_dir, const launcher_settings_t *s, const la_sel_t *sel,
                 int dry, char *set_args, size_t cap)
{
    la_vtlist_t l;
    char msg[2000], data[LA_P], root[LA_P], eu[LA_P], us[LA_P], base[LA_P], rus[LA_P + 8];
    char extra[1600], a[160], b[160], d[160];
    const char *reals[2];
    const char *ek = NULL;
    la_vt_scan(s, &l);
    if (cli_check_list(&l, sel) != 0) {
        return 3;
    }
    mis_label(sel->mission, a, sizeof a);
    vt_label(sel->vt, b, sizeof b);
    diff_label(sel->diff, d, sizeof d);
    printf("alpha: %s, VT %s, %s, skip_intro=%d (VT-Liste: %s, %d Modelle)\n", a, b, d,
           sel->skip_intro ? 1 : 0,
           l.src == LA_SRC_IMAGE ? "Abbild" : l.src == LA_SRC_FOLDER ? "Spielordner" : "feste Tabelle",
           l.n);
    if (sel->vt >= 1 && l.m[sel->vt].size && l.m[sel->vt].size < LA_VT_FULL_SIZE) {
        _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.alpha_vt_reduced"), l.m[sel->vt].size);
        printf("alpha: %s\n", msg);
    }
    if (!dry && la_client_running()) {
        printf("FEHLER: %s\n", LT("gui.alpha_running"));
        return 1;
    }
    la_data_root(client_dir, data, sizeof data);
    la_test_dirs(data, root, eu, us, sizeof root);
    app_hdd_base(client_dir, s->hdd_root, base, sizeof base);
    lcfg_hdd_for_edition(base, LCFG_ED_US, rus, sizeof rus);
    reals[0] = base;
    reals[1] = rus;
    if (la_prepare(root, reals, 2, dry, &ek) != 0) {
        printf("FEHLER: %s\n", LT(ek));
        return 1;
    }
    printf(dry ? "alpha: Testordner %s (dry-run: nicht angelegt/geleert)\n"
               : "alpha: Testordner %s frisch angelegt (HDD, HDD_US leer)\n", root);
    if (la_extra_args(sel, eu, us, extra, sizeof extra) != 0) {
        printf("FEHLER: %s\n", LT("gui.alpha_err_path"));
        return 1;
    }
    if (strlen(set_args) + 1 + strlen(extra) + 1 > cap) {
        printf("FEHLER: --set-Kette zu lang\n");
        return 1;
    }
    if (set_args[0]) {
        strcat_s(set_args, cap, ";");
    }
    strcat_s(set_args, cap, extra);
    printf("alpha: %s (nur dieser Start, user.cfg bleibt)\n", extra);
    return 0;
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_alpha_test.inc"
#endif
