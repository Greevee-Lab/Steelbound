/* launcher_modlib.c - W894 MODS: Library-Ablage und entry.json (Beschreibung launcher_modlib.h). Ohne Fenster, ohne Netz;
 * Pfade nur aus root + festen Namen + gepruefter id. ASCII-Quelltext. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "launcher_modlib.h"
#include "launcher_wpjson.h"

#define LML_T_MAX 4102444800LL /* 2100-01-01: Zeitstempel darueber gelten als ungueltig */

/* ------------------------------------------------------------------ Regeln */
const char *lml_kind_dir(int kind)
{
    return kind == LML_K_CONTROLS ? "controls" : kind == LML_K_VTCONFIG ? "vtconfigs" : kind == LML_K_COLORS ? "colors"
           : kind == LML_K_INSIG ? "insignia" : NULL;
}

const char *lml_payload_name(int kind)
{
    return kind == LML_K_CONTROLS   ? "content.sbcontrols"
           : kind == LML_K_VTCONFIG ? "content.sbloadout.json"
           : kind == LML_K_COLORS   ? "content.sbcolors.json"
           : kind == LML_K_INSIG    ? "content.sbinsignia.zip" /* W928 (= IPK_PAYLOAD) */
                                    : NULL;
}

static int digits(const char *s, int maxd) /* 1..maxd Ziffern, keine fuehrende 0; Rueckgabe Laenge, 0 = nein */
{
    int n = 0;
    if (!s || s[0] < '1' || s[0] > '9') return 0;
    while (s[n] >= '0' && s[n] <= '9') n++;
    return n <= maxd ? n : 0;
}

int lml_id_ok(const char *id)
{
    int a, b;
    if (!id) return 0;
    if (!strncmp(id, "gb", 2)) {
        a = digits(id + 2, 9);
        if (!a || id[2 + a] != '-') return 0;
        b = digits(id + 3 + a, 9);
        return b && id[3 + a + b] == 0;
    }
    if (!strncmp(id, "local-", 6)) {
        a = digits(id + 6, 4);
        return a && id[6 + a] == 0;
    }
    if (!strncmp(id, "bundled-", 8)) { /* W895: mitgelieferter Mod */
        a = digits(id + 8, 4);
        return a && id[8 + a] == 0;
    }
    return 0;
}

int lml_profile_ok(const char *p)
{
    size_t i, n;
    if (!p || strncmp(p, "user_", 5) != 0) return 0;
    n = strlen(p);
    if (n < 6 || n > 63) return 0;
    for (i = 0; i < n; i++) {
        const char c = p[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
              c == '.'))
            return 0;
    }
    return p[n - 1] != '.';
}

static int ascii_ok(const char *s, size_t limit)
{
    size_t i, n = strlen(s);
    if (n > limit) return 0;
    for (i = 0; i < n; i++)
        if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] > 0x7E) return 0;
    return 1;
}

static int md5_ok(const char *s)
{
    int i;
    for (i = 0; i < 32; i++)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return s[32] == 0;
}

int lml_entry_valid(const lml_entry_t *e)
{
    if (!e || (e->kind != LML_K_CONTROLS && e->kind != LML_K_VTCONFIG && e->kind != LML_K_COLORS && e->kind != LML_K_INSIG) ||
        (e->loc != 0 && e->loc != 1))
        return 0;
    if ((e->kind == LML_K_VTCONFIG || e->kind == LML_K_COLORS || e->kind == LML_K_INSIG) && (!e->loc || e->profile[0])) return 0;
    if (!lwj_text_ok(e->desc, LML_DESC)) return 0;
    if (e->modified < 0 || e->modified > LML_T_MAX) return 0; /* W922 */
    /* W897: aus dem Spiel gespeichert / im Hangar erstellt - nur VT-Konfigurationen und Farben, ohne GameBanana-Felder */
    if (e->src == LML_SRC_GAME || e->src == LML_SRC_MADE)
        return e->kind != LML_K_CONTROLS && !e->mod_id && !e->file_id && !e->md5[0] && !e->file_date && !e->bundled &&
               !e->hidden && lwj_head_ok(LWJ_F_NAME, e->name) && lwj_text_ok(e->author, 80) && ascii_ok(e->mod_version, 32) &&
               e->added >= 0 && e->added <= LML_T_MAX && lwj_text_ok(e->file_name, 160);
    if (!lwj_head_ok(LWJ_F_NAME, e->name) || !lwj_text_ok(e->author, 80) || !ascii_ok(e->mod_version, 32)) return 0;
    if (e->added < 0 || e->added > LML_T_MAX) return 0;
    if (e->profile[0] && !lml_profile_ok(e->profile)) return 0;
    if (e->profile_md5[0] && (!e->profile[0] || !md5_ok(e->profile_md5))) return 0;
    if (e->src == LML_SRC_MIGRATED && (e->kind != LML_K_CONTROLS || !e->profile[0])) return 0; /* nur eigene Profile */
    if (!lwj_text_ok(e->file_name, 160)) return 0;
    if (e->hidden && (e->hidden != 1 || e->src != LML_SRC_BUNDLED)) return 0; /* W895-Altbestand, nur bundled (W930) */
    if (e->src == LML_SRC_BUNDLED) /* W895 */
        return e->bundled >= 1 && e->bundled <= 9999 && md5_ok(e->md5) && e->mod_id >= 0 && e->mod_id <= 999999999 &&
               e->file_id >= 0 && e->file_id <= 999999999 && (!e->file_id || e->mod_id) && !e->file_date &&
               !e->profile[0];
    if (e->bundled) return 0;
    if (e->src == LML_SRC_GB)
        return e->mod_id > 0 && e->mod_id <= 999999999 && e->file_id > 0 && e->file_id <= 999999999 && md5_ok(e->md5) &&
               e->file_date >= 0 && e->file_date <= LML_T_MAX;
    return (e->src == LML_SRC_LOCAL || e->src == LML_SRC_MIGRATED) && !e->mod_id && !e->file_id && !e->md5[0] &&
           !e->file_date;
}

/* fremden Text (GameBanana-Name, Dateiname) fuer die Library zuschneiden: nur gueltige Zeichen, <= limit Byte; liest
 * hoechstens len Byte von in (Nachtrag 1: auch Teile beliebig langer Pfade, ohne Zwischenpuffer) */
static void name_clean_n(const char *in, size_t len, char *out, size_t cap, size_t limit)
{
    size_t o = 0, i = 0;
    if (!cap) return;
    out[0] = 0;
    if (!in) return;
    if (limit > cap - 1) limit = cap - 1;
    while (i < len && in[i]) {
        const unsigned char c = (unsigned char)in[i];
        size_t k = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
        char cp[8];
        size_t j;
        for (j = 1; j < k; j++)
            if (i + j >= len || !in[i + j]) k = j;
        memcpy(cp, in + i, k);
        cp[k] = 0;
        i += k;
        if (!lwj_text_ok(cp, 4)) continue; /* ungueltiges UTF-8, Steuer-/Bidi-/Nullbreite-Zeichen: weg */
        if (o + k > limit) break;
        memcpy(out + o, cp, k);
        o += k;
    }
    out[o] = 0;
    while (o > 0 && out[o - 1] == ' ') out[--o] = 0; /* Leerzeichen am Rand */
    for (i = 0; out[i] == ' '; i++) {
    }
    if (i) memmove(out, out + i, o - i + 1);
}

void lml_name_clean(const char *in, char *out, size_t cap, size_t limit)
{
    name_clean_n(in, in ? strlen(in) : 0, out, cap, limit);
}

void lml_file_title(const char *path, const char *ext, char *out, size_t cap, size_t limit)
{
    const char *b;
    size_t n, el = ext ? strlen(ext) : 0;
    if (!cap) return;
    out[0] = 0;
    if (!path) return;
    b = path + strlen(path);
    while (b > path && b[-1] != '/' && b[-1] != '\\') b--;
    n = strlen(b);
    if (el && n > el && _stricmp(b + n - el, ext) == 0) n -= el;
    name_clean_n(b, n, out, cap, limit);
}

/* ------------------------------------------------------------------ Lesen */
static int fail(lml_entry_t *e, int rc)
{
    memset(e, 0, sizeof *e);
    return rc;
}

int lml_entry_parse(const char *buf, size_t len, lml_entry_t *e)
{
    static const char *const kTop[] = { "format", "version", "kind", "game", "name", "author", "mod_version", "added",
                                        "profile", "profile_md5", "source", "hidden", "description", "modified" };
    static const char *const kSrc[] = { "type", "mod", "file", "md5", "file_name", "file_date", "bundled" };
    lwj_sdoc_t s;
    char t[64];
    long long v;
    int src, k, rc = LML_OK;
    memset(e, 0, sizeof *e);
    if (!buf) return LML_E_IO;
    if (len > LML_ENTRY_MAX) return LML_E_BIG;
    if (!lwj_sdoc_open(&s, buf, len, LML_ENTRY_MAX)) return LML_E_JSON;
    if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, 0, "format"), t, sizeof t) || strcmp(t, LML_FORMAT) != 0 ||
        !lwj_sdoc_ll(&s, lwj_sdoc_get(&s, 0, "version"), &v) || v < 1 || v > LML_VERSION) {
        rc = LML_E_FORMAT;
        goto out;
    }
    if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, 0, "kind"), t, sizeof t)) goto field;
    e->kind = !strcmp(t, "controls")   ? LML_K_CONTROLS
              : !strcmp(t, "vtconfig") ? LML_K_VTCONFIG
              : !strcmp(t, "colors")   ? LML_K_COLORS
              : !strcmp(t, "insignia") ? LML_K_INSIG /* W928 */
                                       : 0;
    if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, 0, "game"), t, sizeof t) || (strcmp(t, "sb") && strcmp(t, "loc"))) goto field;
    e->loc = !strcmp(t, "loc");
    if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, 0, "name"), e->name, sizeof e->name)) goto field;
    k = lwj_sdoc_get(&s, 0, "author");
    if (k >= 0 && !lwj_sdoc_str(&s, k, e->author, sizeof e->author)) goto field;
    k = lwj_sdoc_get(&s, 0, "mod_version");
    if (k >= 0 && !lwj_sdoc_str(&s, k, e->mod_version, sizeof e->mod_version)) goto field;
    if (!lwj_sdoc_ll(&s, lwj_sdoc_get(&s, 0, "added"), &e->added)) goto field;
    k = lwj_sdoc_get(&s, 0, "profile");
    if (k >= 0 && !lwj_sdoc_str(&s, k, e->profile, sizeof e->profile)) goto field;
    k = lwj_sdoc_get(&s, 0, "profile_md5");
    if (k >= 0 && !lwj_sdoc_str(&s, k, e->profile_md5, sizeof e->profile_md5)) goto field;
    k = lwj_sdoc_get(&s, 0, "hidden"); /* W895-Altbestand: nur gelesen, nie geschrieben (W930) */
    if (k >= 0 && !lwj_sdoc_bool(&s, k, &e->hidden)) goto field;
    k = lwj_sdoc_get(&s, 0, "description"); /* W897 */
    if (k >= 0 && !lwj_sdoc_str(&s, k, e->desc, sizeof e->desc)) goto field;
    k = lwj_sdoc_get(&s, 0, "modified"); /* W922 */
    if (k >= 0 && !lwj_sdoc_ll(&s, k, &e->modified)) goto field;
    src =lwj_sdoc_get(&s, 0, "source");
    if (!lwj_sdoc_is_obj(&s, src) || !lwj_sdoc_str(&s, lwj_sdoc_get(&s, src, "type"), t, sizeof t)) goto field;
    k = lwj_sdoc_get(&s, src, "file_name");
    if (k >= 0 && !lwj_sdoc_str(&s, k, e->file_name, sizeof e->file_name)) goto field;
    if (!strcmp(t, "gamebanana")) {
        long long m, f;
        e->src = LML_SRC_GB;
        if (!lwj_sdoc_ll(&s, lwj_sdoc_get(&s, src, "mod"), &m) || !lwj_sdoc_ll(&s, lwj_sdoc_get(&s, src, "file"), &f) ||
            m < 1 || m > 999999999 || f < 1 || f > 999999999 ||
            !lwj_sdoc_str(&s, lwj_sdoc_get(&s, src, "md5"), e->md5, sizeof e->md5))
            goto field;
        e->mod_id = (int)m;
        e->file_id = (int)f;
        k = lwj_sdoc_get(&s, src, "file_date");
        if (k >= 0 && !lwj_sdoc_ll(&s, k, &e->file_date)) goto field;
    } else if (!strcmp(t, "bundled")) { /* W895 */
        long long m = 0, f = 0, no;
        e->src = LML_SRC_BUNDLED;
        if (!lwj_sdoc_ll(&s, lwj_sdoc_get(&s, src, "bundled"), &no) || no < 1 || no > 9999 ||
            !lwj_sdoc_str(&s, lwj_sdoc_get(&s, src, "md5"), e->md5, sizeof e->md5))
            goto field;
        k = lwj_sdoc_get(&s, src, "mod");
        if (k >= 0 && (!lwj_sdoc_ll(&s, k, &m) || m < 0 || m > 999999999)) goto field;
        k = lwj_sdoc_get(&s, src, "file");
        if (k >= 0 && (!lwj_sdoc_ll(&s, k, &f) || f < 0 || f > 999999999)) goto field;
        if (lwj_sdoc_get(&s, src, "file_date") >= 0) goto field;
        e->bundled = (int)no;
        e->mod_id = (int)m;
        e->file_id = (int)f;
    } else if (!strcmp(t, "local") || !strcmp(t, "migrated") || !strcmp(t, "game") || !strcmp(t, "made")) {
        e->src = !strcmp(t, "local")      ? LML_SRC_LOCAL
                 : !strcmp(t, "migrated") ? LML_SRC_MIGRATED
                 : !strcmp(t, "game")     ? LML_SRC_GAME
                                          : LML_SRC_MADE;
        if (lwj_sdoc_get(&s, src, "bundled") >= 0) goto field;
        if (lwj_sdoc_get(&s, src, "mod") >= 0 || lwj_sdoc_get(&s, src, "file") >= 0 || lwj_sdoc_get(&s, src, "md5") >= 0)
            goto field;
    } else {
        goto field;
    }
    e->unknown = lwj_sdoc_unknown(&s, 0, kTop, (int)(sizeof kTop / sizeof kTop[0])) +
                 lwj_sdoc_unknown(&s, src, kSrc, (int)(sizeof kSrc / sizeof kSrc[0]));
    if (!lml_entry_valid(e)) goto field;
    goto out;
field:
    rc = LML_E_FIELD;
out:
    lwj_sdoc_close(&s);
    return rc == LML_OK ? LML_OK : fail(e, rc);
}

/* ------------------------------------------------------------------ Schreiben */
typedef struct {
    char *p;
    size_t cap, n;
    int over;
} lbuf;

static void lb_s(lbuf *b, const char *s)
{
    const size_t n = strlen(s);
    if (b->n + n >= b->cap) {
        b->over = 1;
        return;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}

static void lb_f(lbuf *b, const char *fmt, long long a, long long c)
{
    char t[96];
    _snprintf_s(t, sizeof t, _TRUNCATE, fmt, a, c);
    lb_s(b, t);
}

static void lb_js(lbuf *b, const char *s) /* gueltiger Text (keine Steuerzeichen): nur " und \ maskieren */
{
    char one[2] = { 0, 0 };
    lb_s(b, "\"");
    for (; *s; s++) {
        if (*s == '"') lb_s(b, "\\\"");
        else if (*s == '\\') lb_s(b, "\\\\");
        else {
            one[0] = *s;
            lb_s(b, one);
        }
    }
    lb_s(b, "\"");
}

int lml_entry_build(const lml_entry_t *e, char *out, size_t cap)
{
    lbuf b;
    if (!out || cap < 2 || !lml_entry_valid(e)) return -1;
    b.p = out, b.cap = cap, b.n = 0, b.over = 0;
    out[0] = 0;
    lb_s(&b, "{\n  \"format\": \"" LML_FORMAT "\",\n  \"version\": 1,\n  \"kind\": ");
    lb_s(&b, e->kind == LML_K_CONTROLS ? "\"controls\"" : e->kind == LML_K_COLORS ? "\"colors\""
             : e->kind == LML_K_INSIG ? "\"insignia\"" : "\"vtconfig\"");
    lb_s(&b, ",\n  \"game\": ");
    lb_s(&b, e->loc ? "\"loc\"" : "\"sb\"");
    lb_s(&b, ",\n  \"name\": ");
    lb_js(&b, e->name);
    lb_s(&b, ",\n  \"author\": ");
    lb_js(&b, e->author);
    lb_s(&b, ",\n  \"mod_version\": ");
    lb_js(&b, e->mod_version);
    lb_f(&b, ",\n  \"added\": %lld", e->added, 0);
    if (e->modified > 0) lb_f(&b, ",\n  \"modified\": %lld", e->modified, 0); /* W922 */
    if (e->profile[0]) {
        lb_s(&b, ",\n  \"profile\": ");
        lb_js(&b, e->profile);
    }
    if (e->profile_md5[0]) {
        lb_s(&b, ",\n  \"profile_md5\": ");
        lb_js(&b, e->profile_md5);
    }
    if (e->desc[0]) { /* W897 */
        lb_s(&b, ",\n  \"description\": ");
        lb_js(&b, e->desc);
    }
    if (e->src == LML_SRC_BUNDLED) { /* W895 */
        lb_f(&b, ",\n  \"source\": {\"type\": \"bundled\", \"bundled\": %lld, \"md5\": ", e->bundled, 0);
        lb_js(&b, e->md5);
        lb_s(&b, ", \"file_name\": ");
        lb_js(&b, e->file_name);
        lb_f(&b, ", \"mod\": %lld, \"file\": %lld}\n}\n", e->mod_id, e->file_id);
    } else if (e->src == LML_SRC_GB) {
        lb_f(&b, ",\n  \"source\": {\"type\": \"gamebanana\", \"mod\": %lld, \"file\": %lld, \"md5\": ", e->mod_id,
             e->file_id);
        lb_js(&b, e->md5);
        lb_s(&b, ", \"file_name\": ");
        lb_js(&b, e->file_name);
        lb_f(&b, ", \"file_date\": %lld}\n}\n", e->file_date, 0);
    } else {
        lb_s(&b, e->src == LML_SRC_MIGRATED ? ",\n  \"source\": {\"type\": \"migrated\", \"file_name\": "
                 : e->src == LML_SRC_GAME   ? ",\n  \"source\": {\"type\": \"game\", \"file_name\": "
                 : e->src == LML_SRC_MADE   ? ",\n  \"source\": {\"type\": \"made\", \"file_name\": "
                                            : ",\n  \"source\": {\"type\": \"local\", \"file_name\": ");
        lb_js(&b, e->file_name);
        lb_s(&b, "}\n}\n");
    }
    return b.over ? -1 : (int)b.n;
}

/* ------------------------------------------------------------------ Ablage */
static void wpath(const char *u8, wchar_t *w, int cap)
{
    if (!MultiByteToWideChar(CP_UTF8, 0, u8, -1, w, cap)) w[0] = 0;
}

static int kind_dir(const char *root, int kind, char *out, size_t cap)
{
    const char *kd = lml_kind_dir(kind);
    if (!root || !root[0] || !kd) return 0;
    return _snprintf_s(out, cap, _TRUNCATE, "%s/%s", root, kd) > 0;
}

static int entry_dir(const char *root, int kind, const char *id, char *out, size_t cap)
{
    char kd[1100];
    if (!lml_id_ok(id) || !kind_dir(root, kind, kd, sizeof kd)) return 0;
    return _snprintf_s(out, cap, _TRUNCATE, "%s/%s", kd, id) > 0;
}

/* Nachtrag 1 (7): Pfad mit Reparse Point (Verbindung, symbolische Verknuepfung)? Dann wird dort nichts gelesen,
 * geschrieben oder geloescht - die Ablage koennte sonst ausserhalb der Launcher-Daten landen. Fehlt der Pfad: 0.
 * Nicht darstellbarer Pfad: wie gesperrt. Hinweis ohne Pfad (keine Benutzernamen im Log). */
static int is_reparse(const char *u8, const char *what)
{
    wchar_t w[1200];
    DWORD a;
    wpath(u8, w, 1200);
    if (!w[0]) return 1;
    a = GetFileAttributesW(w);
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT)) {
        fprintf(stderr, "launcher: mods: %s is a reparse point (junction/link) - not read, written or deleted\n", what);
        return 1;
    }
    return 0;
}

/* mods/, Art-Ordner (kind != 0) und Eintragsordner (id != NULL) ohne Reparse Point und mit darstellbarem Pfad: 1 = ok */
static int chain_ok(const char *root, int kind, const char *id)
{
    char p[1200];
    if (!root || !root[0] || is_reparse(root, "mods folder")) return 0;
    if (kind && (!kind_dir(root, kind, p, sizeof p) || is_reparse(p, lml_kind_dir(kind)))) return 0;
    if (id && (!entry_dir(root, kind, id, p, sizeof p) || is_reparse(p, "library entry"))) return 0;
    return 1;
}

static void mkdirs(const char *u8)
{
    wchar_t w[1200];
    size_t i;
    wpath(u8, w, 1200);
    if (wcslen(w) < 3) return; /* nicht darstellbar (zu lang): nichts anlegen */
    for (i = 3; w[i]; i++) {
        if (w[i] == L'/' || w[i] == L'\\') {
            const wchar_t c = w[i];
            w[i] = 0;
            CreateDirectoryW(w, NULL);
            w[i] = c;
        }
    }
    CreateDirectoryW(w, NULL);
}

static int read_small(const char *u8, char *buf, size_t cap, size_t *got)
{
    wchar_t w[1200];
    HANDLE h;
    LARGE_INTEGER sz;
    DWORD r = 0;
    *got = 0;
    sz.QuadPart = 0;
    if (is_reparse(u8, "library file")) return LML_E_IO;
    wpath(u8, w, 1200);
    h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return LML_E_IO;
    if (!GetFileSizeEx(h, &sz)) { /* Nachtrag 1 (8): Fehler nie als Groesse lesen */
        CloseHandle(h);
        return LML_E_IO;
    }
    if (sz.QuadPart < 0 || (unsigned long long)sz.QuadPart > cap) {
        CloseHandle(h);
        return LML_E_BIG;
    }
    if (!ReadFile(h, buf, (DWORD)sz.QuadPart, &r, NULL) || r != (DWORD)sz.QuadPart) {
        CloseHandle(h);
        return LML_E_IO;
    }
    CloseHandle(h);
    *got = r;
    return LML_OK;
}

static int file_exists(const char *u8)
{
    wchar_t w[1200];
    DWORD a;
    wpath(u8, w, 1200);
    a = GetFileAttributesW(w);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static void del_file(const char *u8)
{
    wchar_t w[1200];
    wpath(u8, w, 1200);
    DeleteFileW(w);
}

void lml_payload_path(const char *root, int kind, const char *id, char *out, size_t cap)
{
    char d[1200];
    if (!cap) return;
    out[0] = 0;
    if (!chain_ok(root, kind, id) || !entry_dir(root, kind, id, d, sizeof d) || !lml_payload_name(kind)) return;
    if (_snprintf_s(out, cap, _TRUNCATE, "%s/%s", d, lml_payload_name(kind)) < 0) out[0] = 0; /* nie abgeschnitten */
}

static int read_entry(const char *root, int kind, const char *id, lml_entry_t *e)
{
    static char buf[LML_ENTRY_MAX];
    char d[1200], p[1300];
    size_t n;
    int rc;
    memset(e, 0, sizeof *e);
    if (!chain_ok(root, kind, id) || !entry_dir(root, kind, id, d, sizeof d)) return LML_E_IO;
    if (_snprintf_s(p, sizeof p, _TRUNCATE, "%s/entry.json", d) < 0) return LML_E_IO;
    rc = read_small(p, buf, sizeof buf, &n);
    if (rc != LML_OK) return rc;
    rc = lml_entry_parse(buf, n, e);
    if (rc == LML_OK && e->kind != kind) return fail(e, LML_E_FIELD);
    return rc;
}

static int item_cmp(const void *a, const void *b)
{
    const lml_item_t *x = (const lml_item_t *)a, *y = (const lml_item_t *)b;
    if (x->e.added != y->e.added) return x->e.added > y->e.added ? -1 : 1;
    return strcmp(x->id, y->id);
}

int lml_scan(const char *root, int kind, lml_item_t *out, int cap, int *bad)
{
    char kd[1100], pat[1200], pp[1300];
    wchar_t w[1200];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = 0;
    if (bad) *bad = 0;
    if (!chain_ok(root, kind, NULL) || !kind_dir(root, kind, kd, sizeof kd)) return 0;
    if (_snprintf_s(pat, sizeof pat, _TRUNCATE, "%s/*", kd) < 0) return 0;
    wpath(pat, w, 1200);
    if (!w[0]) return 0;
    h = FindFirstFileW(w, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        char id[64];
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { /* Eintrag als Verbindung: nie lesen */
            if (bad) (*bad)++;
            fprintf(stderr, "launcher: mods: library entry is a reparse point (junction/link) - skipped\n");
            continue;
        }
        if (!WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, id, sizeof id, NULL, NULL) || !lml_id_ok(id)) continue;
        if (n >= cap) break;
        memset(&out[n], 0, sizeof out[n]);
        if (read_entry(root, kind, id, &out[n].e) != LML_OK) {
            if (bad) (*bad)++;
            continue;
        }
        strcpy_s(out[n].id, sizeof out[n].id, id);
        lml_payload_path(root, kind, id, pp, sizeof pp);
        out[n].has_payload = file_exists(pp);
        n++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    qsort(out, (size_t)n, sizeof *out, item_cmp);
    return n;
}

int lml_find_gb(const char *root, int kind, int mod_id, int file_id, char *id, size_t cap)
{
    char t[LML_ID_MAX];
    lml_entry_t e;
    _snprintf_s(t, sizeof t, _TRUNCATE, "gb%d-%d", mod_id, file_id);
    if (!lml_id_ok(t) || read_entry(root, kind, t, &e) != LML_OK) return 0;
    if (id) strcpy_s(id, cap, t);
    return 1;
}

static int write_entry(const char *dir, const lml_entry_t *e)
{
    static char buf[LML_ENTRY_MAX];
    char p[1300];
    wchar_t w[1300];
    const int n = lml_entry_build(e, buf, sizeof buf);
    if (n < 0) return LML_E_FIELD;
    if (_snprintf_s(p, sizeof p, _TRUNCATE, "%s/entry.json", dir) < 0) return LML_E_IO;
    wpath(p, w, 1300);
    if (!w[0]) return LML_E_IO;
    return lwj_write_atomic(w, buf, (size_t)n) == 0 ? LML_OK : LML_E_IO;
}

/* Datei dir/name loeschen; Pfad zu lang = nichts (nie eine abgeschnittene Datei) */
static void del_in(const char *dir, const char *name, const char *sfx)
{
    char p[1300];
    if (_snprintf_s(p, sizeof p, _TRUNCATE, "%s/%s%s", dir, name, sfx) >= 0) del_file(p);
}

static void rm_entry_dir(const char *dir, int kind)
{
    wchar_t w[1300];
    if (is_reparse(dir, "library entry")) return;
    del_in(dir, "entry.json", "");
    del_in(dir, "entry.json", ".w892tmp");
    del_in(dir, lml_payload_name(kind), "");
    del_in(dir, lml_payload_name(kind), ".tmp");
    del_in(dir, "entry.json", ".prev"); /* W922: Sicherung der vorigen Fassung */
    del_in(dir, "entry.json", ".prevnew");
    del_in(dir, lml_payload_name(kind), ".prev");
    del_in(dir, lml_payload_name(kind), ".prevnew");
    wpath(dir, w, 1300);
    if (w[0]) RemoveDirectoryW(w); /* nur leer; fremde Dateien bleiben (ohne entry.json kein Eintrag mehr) */
}

int lml_add(const char *root, const lml_entry_t *e, const char *payload_u8, char *id, size_t cap)
{
    char t[LML_ID_MAX], d[1200], p[1300], tp[1300];
    wchar_t ws[1300], wt[1300], wd[1300];
    int k, isnew, rc;
    if (!lml_entry_valid(e) || !lml_kind_dir(e->kind)) return LML_E_FIELD;
    if (!chain_ok(root, e->kind, NULL)) return LML_E_IO;
    if (e->src == LML_SRC_GB) {
        _snprintf_s(t, sizeof t, _TRUNCATE, "gb%d-%d", e->mod_id, e->file_id);
    } else if (e->src == LML_SRC_BUNDLED) { /* W895: feste id, vorhandener Eintrag wird ersetzt */
        _snprintf_s(t, sizeof t, _TRUNCATE, "bundled-%d", e->bundled);
    } else {
        t[0] = 0;
        for (k = 1; k <= 9999 && !t[0]; k++) {
            char c[LML_ID_MAX];
            wchar_t w[1200];
            _snprintf_s(c, sizeof c, _TRUNCATE, "local-%d", k);
            if (!entry_dir(root, e->kind, c, d, sizeof d)) return LML_E_IO;
            wpath(d, w, 1200);
            if (!w[0]) return LML_E_IO;
            if (GetFileAttributesW(w) == INVALID_FILE_ATTRIBUTES) strcpy_s(t, sizeof t, c);
        }
        if (!t[0]) return LML_E_IO;
    }
    /* Nachtrag 1 (9): Pfade, die nicht passen, brechen ab (nie ein abgeschnittener, also falscher Ordner) */
    if (!entry_dir(root, e->kind, t, d, sizeof d) || is_reparse(d, "library entry")) return LML_E_IO;
    if (_snprintf_s(p, sizeof p, _TRUNCATE, "%s/%s", d, lml_payload_name(e->kind)) < 0 ||
        _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s.tmp", p) < 0)
        return LML_E_IO;
    wpath(d, wd, 1300);
    wpath(tp, wt, 1300);
    if (!wd[0] || !wt[0]) return LML_E_IO;
    isnew = GetFileAttributesW(wd) == INVALID_FILE_ATTRIBUTES;
    mkdirs(d);
    if (payload_u8) { /* Kopie unter Temp-Namen, dann ersetzen (nie halbe Nutzdatei) */
        wpath(payload_u8, ws, 1300);
        /* R1: ein vorab gelegter .tmp (auch Datei-Link) wird entfernt, nicht verfolgt; die Kopie legt neu an */
        DeleteFileW(wt);
        if (!ws[0] || !CopyFileW(ws, wt, TRUE)) {
            rc = LML_E_IO;
            goto bad;
        }
        wpath(p, ws, 1300);
        if (!MoveFileExW(wt, ws, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(wt);
            rc = LML_E_IO;
            goto bad;
        }
    } else {
        del_file(p);
    }
    rc = write_entry(d, e);
    if (rc != LML_OK) goto bad;
    if (id) strcpy_s(id, cap, t);
    return LML_OK;
bad:
    if (isnew) rm_entry_dir(d, e->kind);
    return rc;
}

int lml_update(const char *root, int kind, const char *id, const lml_entry_t *e)
{
    char d[1200];
    lml_entry_t old;
    if (!e || e->kind != kind || read_entry(root, kind, id, &old) != LML_OK || !entry_dir(root, kind, id, d, sizeof d))
        return LML_E_IO;
    return write_entry(d, e);
}

int lml_remove(const char *root, int kind, const char *id)
{
    char d[1200], last[LML_ID_MAX];
    if (!chain_ok(root, kind, id) || !entry_dir(root, kind, id, d, sizeof d) || !lml_payload_name(kind)) return LML_E_IO;
    rm_entry_dir(d, kind);
    if (kind == LML_K_VTCONFIG) {
        lml_last_get(root, last, sizeof last);
        if (!strcmp(last, id)) lml_last_set(root, "");
    }
    return LML_OK;
}

/* ------------------------------------------------------------------ W922: eigenen Eintrag ueberschreiben */
static int own_src(int src)
{
    return src == LML_SRC_LOCAL || src == LML_SRC_GAME || src == LML_SRC_MADE;
}

/* Datei a nach b kopieren (ein vorhandenes b wird ersetzt); Pfade mit Reparse Point werden weder gelesen noch beschrieben */
static int copy_in(const char *a, const char *b)
{
    wchar_t wa[1300], wb[1300];
    if (is_reparse(a, "library file") || is_reparse(b, "library file")) return 0;
    wpath(a, wa, 1300);
    wpath(b, wb, 1300);
    if (!wa[0] || !wb[0]) return 0;
    DeleteFileW(wb);
    return CopyFileW(wa, wb, TRUE) != 0;
}

static int move_in(const char *a, const char *b)
{
    wchar_t wa[1300], wb[1300];
    if (is_reparse(b, "library file")) return 0;
    wpath(a, wa, 1300);
    wpath(b, wb, 1300);
    return wa[0] && wb[0] && MoveFileExW(wa, wb, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

typedef struct {
    char p[1300], pp[1300], pn[1300], tmp[1300], e[1300], ep[1300], en[1300];
} rp_paths_t;

/* Nutzdatei, Sicherung, Zwischennamen; Pfad zu lang = 0 (nie abgeschnitten) */
static int rp_paths(const char *d, int kind, rp_paths_t *r)
{
    const char *pl = lml_payload_name(kind);
    return pl && _snprintf_s(r->p, sizeof r->p, _TRUNCATE, "%s/%s", d, pl) >= 0 &&
           _snprintf_s(r->pp, sizeof r->pp, _TRUNCATE, "%s/%s.prev", d, pl) >= 0 &&
           _snprintf_s(r->pn, sizeof r->pn, _TRUNCATE, "%s/%s.prevnew", d, pl) >= 0 &&
           _snprintf_s(r->tmp, sizeof r->tmp, _TRUNCATE, "%s/%s.tmp", d, pl) >= 0 &&
           _snprintf_s(r->e, sizeof r->e, _TRUNCATE, "%s/entry.json", d) >= 0 &&
           _snprintf_s(r->ep, sizeof r->ep, _TRUNCATE, "%s/entry.json.prev", d) >= 0 &&
           _snprintf_s(r->en, sizeof r->en, _TRUNCATE, "%s/entry.json.prevnew", d) >= 0;
}

int lml_replace(const char *root, int kind, const char *id, const lml_entry_t *e, const char *payload_u8)
{
    static rp_paths_t r;
    char d[1200];
    lml_entry_t old;
    if (!e || e->kind != kind || !payload_u8 || !own_src(e->src) || !lml_entry_valid(e)) return LML_E_FIELD;
    if (read_entry(root, kind, id, &old) != LML_OK || !entry_dir(root, kind, id, d, sizeof d) || !rp_paths(d, kind, &r))
        return LML_E_IO;
    if (!own_src(old.src) || old.src != e->src || old.added != e->added) return LML_E_FIELD; /* Herkunft/Anlage bleiben */
    /* 1. bisherige Fassung unter Zwischennamen sichern (die alte Sicherung bleibt, bis der neue Stand steht) */
    if (!copy_in(r.p, r.pn) || !copy_in(r.e, r.en)) {
        del_file(r.pn);
        del_file(r.en);
        return LML_E_IO;
    }
    /* 2. neue Nutzdatei (Kopie unter .tmp, dann ersetzen) */
    if (!copy_in(payload_u8, r.tmp) || !move_in(r.tmp, r.p)) {
        del_file(r.tmp);
        del_file(r.pn);
        del_file(r.en);
        return LML_E_IO;
    }
    /* 3. entry.json atomar; scheitert das, kommt die alte Nutzdatei zurueck */
    if (write_entry(d, e) != LML_OK) {
        move_in(r.pn, r.p);
        del_file(r.en);
        return LML_E_IO;
    }
    /* 4. Sicherung gilt; halb umbenannt -> keine Sicherung (nie eine gemischte) */
    if (!move_in(r.pn, r.pp) || !move_in(r.en, r.ep)) {
        del_file(r.pp);
        del_file(r.ep);
        del_file(r.pn);
        del_file(r.en);
    }
    return LML_OK;
}

int lml_prev_exists(const char *root, int kind, const char *id)
{
    static rp_paths_t r;
    char d[1200];
    if (!chain_ok(root, kind, id) || !entry_dir(root, kind, id, d, sizeof d) || !rp_paths(d, kind, &r)) return 0;
    return file_exists(r.pp) && file_exists(r.ep);
}

int lml_restore_prev(const char *root, int kind, const char *id)
{
    static rp_paths_t r;
    static char buf[LML_ENTRY_MAX];
    char d[1200];
    size_t n;
    lml_entry_t cur, prev;
    if (read_entry(root, kind, id, &cur) != LML_OK || !entry_dir(root, kind, id, d, sizeof d) || !rp_paths(d, kind, &r) ||
        !file_exists(r.pp))
        return LML_E_IO;
    if (read_small(r.ep, buf, sizeof buf, &n) != LML_OK) return LML_E_IO;
    if (lml_entry_parse(buf, n, &prev) != LML_OK || prev.kind != kind || !own_src(prev.src) || prev.src != cur.src)
        return LML_E_FIELD;
    if (!move_in(r.pp, r.p)) return LML_E_IO;
    if (write_entry(d, &prev) != LML_OK) return LML_E_IO;
    del_file(r.ep);
    return LML_OK;
}

void lml_last_get(const char *root, char *id, size_t cap)
{
    char kd[1100], p[1200], buf[64];
    size_t n;
    if (!cap) return;
    id[0] = 0;
    if (!chain_ok(root, LML_K_VTCONFIG, NULL) || !kind_dir(root, LML_K_VTCONFIG, kd, sizeof kd) ||
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/last_applied.txt", kd) < 0)
        return;
    if (read_small(p, buf, sizeof buf - 1, &n) != LML_OK) return;
    buf[n] = 0;
    buf[strcspn(buf, "\r\n")] = 0;
    if (lml_id_ok(buf)) strcpy_s(id, cap, buf);
}

int lml_last_set(const char *root, const char *id)
{
    char kd[1100], p[1200];
    wchar_t w[1200];
    if (!id || (id[0] && !lml_id_ok(id))) return LML_E_FIELD;
    if (!chain_ok(root, LML_K_VTCONFIG, NULL) || !kind_dir(root, LML_K_VTCONFIG, kd, sizeof kd) ||
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/last_applied.txt", kd) < 0)
        return LML_E_IO;
    if (!id[0]) {
        del_file(p);
        return LML_OK;
    }
    mkdirs(kd);
    wpath(p, w, 1200);
    if (!w[0]) return LML_E_IO;
    return lwj_write_atomic(w, id, strlen(id)) == 0 ? LML_OK : LML_E_IO;
}

/* Marke der Uebernahme je Art (Nachtrag 1 (10): Steuerungen und VT-Konfigurationen getrennt, VT nur in LoC) */
static int mig_path(const char *root, int kind, char *p, size_t cap)
{
    return lml_kind_dir(kind) && root && root[0] &&
           _snprintf_s(p, cap, _TRUNCATE, "%s/migrated_v1_%s.txt", root, lml_kind_dir(kind)) >= 0;
}

int lml_migrated(const char *root, int kind)
{
    char p[1200];
    if (!mig_path(root, kind, p, sizeof p) || !chain_ok(root, 0, NULL)) return 1; /* Ablage unbrauchbar: nie versuchen */
    return file_exists(p);
}

int lml_migrated_mark(const char *root, int kind)
{
    static const char kTxt[] = "W894: existing data of this kind was taken over into the library once.\n";
    char p[1200];
    wchar_t w[1200];
    if (!mig_path(root, kind, p, sizeof p) || !chain_ok(root, 0, NULL)) return LML_E_IO;
    mkdirs(root);
    wpath(p, w, 1200);
    if (!w[0]) return LML_E_IO;
    return lwj_write_atomic(w, kTxt, sizeof kTxt - 1) == 0 ? LML_OK : LML_E_IO;
}

/* ------------------------------------------------------------------ W895: mitgelieferte Mods */
static int bundled_file_ok(const char *f, int kind)
{
    const char *ext = kind == LML_K_VTCONFIG ? ".sbloadout.json" : kind == LML_K_CONTROLS ? ".sbcontrols" : NULL;
    size_t i, n = strlen(f), el;
    if (!ext) return 0;
    el = strlen(ext);
    if (n <= el || n > 80 || f[0] == '.' || strstr(f, "..")) return 0;
    for (i = 0; i < n; i++) {
        const char c = f[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
              c == '.'))
            return 0;
    }
    return _stricmp(f + n - el, ext) == 0;
}

int lml_bundled_parse(const char *buf, size_t len, lml_bundled_t *out, int cap)
{
    lwj_sdoc_t s;
    char t[64];
    long long v;
    int arr, n, i, k, ok = 1;
    if (!out || cap <= 0) return -1;
    memset(out, 0, sizeof *out * (size_t)cap); /* bei Fehler leer (nichts halb, Fuzz-Ziel) */
    if (!buf || len > LML_ENTRY_MAX) return -1;
    if (!lwj_sdoc_open(&s, buf, len, LML_ENTRY_MAX)) return -1;
    if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, 0, "format"), t, sizeof t) || strcmp(t, LML_BUNDLED_FORMAT) != 0 ||
        !lwj_sdoc_ll(&s, lwj_sdoc_get(&s, 0, "version"), &v) || v != 1) {
        lwj_sdoc_close(&s);
        return -1;
    }
    arr = lwj_sdoc_get(&s, 0, "mods");
    n = lwj_sdoc_arr(&s, arr);
    if (n < 0 || n > LML_BUNDLED_MAX || n > cap) ok = 0;
    for (i = 0; ok && i < n; i++) {
        lml_bundled_t *b = &out[i];
        const int it = lwj_sdoc_item(&s, arr, i);
        memset(b, 0, sizeof *b);
        if (!lwj_sdoc_is_obj(&s, it) || !lwj_sdoc_ll(&s, lwj_sdoc_get(&s, it, "id"), &v) || v < 1 || v > 9999) {
            ok = 0;
            break;
        }
        b->no = (int)v;
        if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, it, "kind"), t, sizeof t)) ok = 0;
        b->kind = !strcmp(t, "vtconfig") ? LML_K_VTCONFIG : !strcmp(t, "controls") ? LML_K_CONTROLS : 0;
        if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, it, "game"), t, sizeof t) || (strcmp(t, "loc") && strcmp(t, "sb"))) ok = 0;
        b->loc = !strcmp(t, "loc");
        if (!b->kind || (b->kind == LML_K_VTCONFIG && !b->loc)) ok = 0;
        if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, it, "file"), b->file, sizeof b->file) || !bundled_file_ok(b->file, b->kind))
            ok = 0;
        if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, it, "title"), b->title, sizeof b->title) ||
            !lwj_head_ok(LWJ_F_NAME, b->title))
            ok = 0;
        if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, it, "author"), b->author, sizeof b->author) ||
            !lwj_text_ok(b->author, 80))
            ok = 0;
        if (!lwj_sdoc_str(&s, lwj_sdoc_get(&s, it, "mod_version"), b->mod_version, sizeof b->mod_version) ||
            !ascii_ok(b->mod_version, 32))
            ok = 0;
        if (!lwj_sdoc_ll(&s, lwj_sdoc_get(&s, it, "gamebanana_mod_id"), &v) || v < 0 || v > 999999999) ok = 0;
        b->gb_mod = (int)v;
        k = lwj_sdoc_get(&s, it, "gamebanana_file_id");
        v = 0;
        if (k >= 0 && (!lwj_sdoc_ll(&s, k, &v) || v < 0 || v > 999999999 || (v && !b->gb_mod))) ok = 0;
        b->gb_file = (int)v;
        k = lwj_sdoc_get(&s, it, "gamebanana_md5");
        if (k >= 0 && (!lwj_sdoc_str(&s, k, b->gb_md5, sizeof b->gb_md5) || !md5_ok(b->gb_md5))) ok = 0;
        for (k = 0; ok && k < i; k++) /* id und Datei je einmal */
            if (out[k].no == b->no || !_stricmp(out[k].file, b->file)) ok = 0;
    }
    lwj_sdoc_close(&s);
    if (!ok) {
        memset(out, 0, sizeof *out * (size_t)cap);
        return -1;
    }
    return n;
}

int lml_bundled_sync(const char *root, const char *data_dir_u8, const lml_bundled_t *b, int n, long long now,
                     lml_md5_fn md5)
{
    lml_item_t *items;
    int i, k, c, ni, changed = 0;
    if (!root || !root[0] || !data_dir_u8 || n < 0 || !md5 || !chain_ok(root, 0, NULL)) return -1;
    for (i = 0; i < n; i++) {
        char id[LML_ID_MAX], src[1300], pp[1300];
        lml_entry_t old, want;
        int have;
        if (!lml_kind_dir(b[i].kind) || !md5_ok(b[i].ship_md5) || !bundled_file_ok(b[i].file, b[i].kind)) continue;
        if (_snprintf_s(src, sizeof src, _TRUNCATE, "%s/mods/%s", data_dir_u8, b[i].file) < 0 || !file_exists(src))
            continue; /* ausgelieferte Datei fehlt: vorhandenen Eintrag (Kopie) stehen lassen */
        _snprintf_s(id, sizeof id, _TRUNCATE, "bundled-%d", b[i].no);
        have = read_entry(root, b[i].kind, id, &old) == LML_OK && old.src == LML_SRC_BUNDLED;
        memset(&want, 0, sizeof want);
        want.kind = b[i].kind;
        want.loc = b[i].loc;
        lml_name_clean(b[i].title, want.name, sizeof want.name, 80);
        lml_name_clean(b[i].author, want.author, sizeof want.author, 80);
        strcpy_s(want.mod_version, sizeof want.mod_version, b[i].mod_version);
        want.added = have ? old.added : now;
        want.src = LML_SRC_BUNDLED;
        want.bundled = b[i].no;
        strcpy_s(want.md5, sizeof want.md5, b[i].ship_md5);
        strcpy_s(want.file_name, sizeof want.file_name, b[i].file);
        want.mod_id = b[i].gb_mod;
        want.file_id = b[i].gb_file;
        /* W930: nie ausgeblendet - ein frueher ausgeblendeter Eintrag (W895-Altbestand) wird hier einmalig neu geschrieben */
        if (have) {
            char cm[33];
            lml_payload_path(root, b[i].kind, id, pp, sizeof pp);
            /* R1: Kopfdaten allein reichen nicht - der Inhalt der Kopie muss der ausgelieferten Datei gleichen */
            if (pp[0] && file_exists(pp) && md5(pp, cm) && !strcmp(cm, want.md5) && old.loc == want.loc && !strcmp(old.name, want.name) &&
                !strcmp(old.author, want.author) && !strcmp(old.mod_version, want.mod_version) &&
                !strcmp(old.md5, want.md5) && !strcmp(old.file_name, want.file_name) && old.mod_id == want.mod_id &&
                old.file_id == want.file_id && !old.hidden && !old.unknown)
                continue; /* aktuell */
        }
        if (lml_add(root, &want, src, NULL, 0) == LML_OK) changed++;
    }
    items = (lml_item_t *)calloc(LML_MAX, sizeof *items);
    if (!items) return changed;
    for (c = LML_K_CONTROLS; c <= LML_K_VTCONFIG; c++) { /* bundled-<n> ohne Gegenstueck: nicht mehr ausgeliefert */
        ni = lml_scan(root, c, items, LML_MAX, NULL);
        for (i = 0; i < ni; i++) {
            int keep = items[i].e.src != LML_SRC_BUNDLED;
            for (k = 0; k < n && !keep; k++) keep = b[k].kind == c && b[k].no == items[i].e.bundled;
            if (!keep && lml_remove(root, c, items[i].id) == LML_OK) changed++;
        }
    }
    free(items);
    return changed;
}
