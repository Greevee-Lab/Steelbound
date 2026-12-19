/* launcher_gui_wpshare.c - W892 SHARE (Nutzer 14.12.): Karte "VT configuration" (LoC > Tools, frueher "Community
 * default loadouts", W873) - VT-Konfigurationen austauschen.
 *
 *  - Import...: .sbloadout.json waehlen (launcher_wpjson.c prueft streng), Auswahl (Nachtrag 2, launcher_gui_wpsel.c:
 *    VT x TYPE mit Haekchen, je Zeile neu/geaendert/gleich, Vorgabe alle Saetze der Datei), dann "Apply selected": nur
 *    die gewaehlten Saetze ueberschreiben TYPE A/B/C in den Pilotdateien (W873-Weg: Sicherung, Rueckgaengig) und kommen
 *    in die aktive Konfiguration = bisherige aktive (bzw. Community-Standard) plus die gewaehlten Saetze (auch fuer neue
 *    Piloten, wenn "Use for new pilots" an ist). Derselbe Weg fuer Downloads aus Packs > Community (GameBanana).
 *  - Create VT pack...: Pack-Ersteller (launcher_gui_wpsel.c), Quelle Pilot (nur lesen) oder aktive Konfiguration.
 *  - Export...: aktive Konfiguration oder die Bewaffnung einer Pilotdatei (nur lesen) als .sbloadout.json.
 *  - Community...: Packs > Community mit der Art "VT configurations" (GameBanana, Netz erst dort auf Knopfdruck).
 *  - Default: Community-Standard (mitgelieferte Tabelle, Zeerust_) wieder aktiv + in die Piloten (Sicherung).
 *
 * Aktive Konfiguration: der Client bleibt unveraendert (liest weiter die Textform, loc_wpreset.c). Leer
 * loc_wpreset_file in user_loc.cfg = mitgelieferte Tabelle <Programmordner>\data\loc_loadouts_community.txt; nach einem
 * Import schreibt der Launcher <LoC-Daten>\loadouts\active.txt (Textform, lwj_table_text) + active.sbloadout.json
 * (Name/Autor fuer die Karte) und setzt loc_wpreset_file auf active.txt. Rueckgaengig stellt neben den Pilotdateien
 * auch die vorher aktive Konfiguration wieder her (Ablage in der W873-Sicherung: active_prev.*).
 * ASCII-Quelltext; Texte in lang/*.lang (gui.wpx_*). */
#include "launcher_gui_int.h"
#include "launcher_wpreset.h"
#include "launcher_wpjson.h"
#include "loc_wpreset.h"
#include "loc_wpreset_file.h"
#include "loc_wpreset_names.h" /* W892 N3: VT-Name in der Doppelsatz-Meldung */
#include "launcher_wpjson_v1.inc" /* W895: k_lwj_comm_v1_json (bisherige Community-Tabelle, Bogen v1) */

#define WPX_KEY "loc_wpreset_file"
#define WPX_ACTIVE L"active.txt"
#define WPX_ACTIVE_JSON L"active.sbloadout.json"
#define WPX_PIN_MARK L"community_v2_checked.txt" /* W895 */
#define LWJ_COMM_NAME_V1 "Community Default Loadouts" /* W895: Name der Community-Tabelle bis Bogen v1 */
extern int g_loc_wpreset;

static char s_wpx_pending[1200]; /* Wert fuer loc_wpreset_file, solange user_loc.cfg fehlt */
static int s_wpx_has_pending;

int loc_cfg_setkey(const char *key, const char *val); /* launcher_gui_loc.c */
void wpl_default_path(wchar_t *out, size_t cap);      /* launcher_gui_wpreset.c: mitgelieferte Tabelle */
int wpl_confirm_q(const char *text);                  /* launcher_gui_wpreset.c (Selbsttest-Antwort) */
int wpl_is_running(void);
/* launcher_gui_wpsel.c: sel[i] je Satz von imp (Vorgabe alle); 1 = "Apply selected", 0 = abgebrochen */
int wpx_select(const lwj_doc_t *imp, const lwp_entry *act, int na, unsigned char *sel);

/* ------------------------------------------------------------------ aktive Konfiguration */
void wpx_dir(wchar_t *out, size_t cap)
{
    char d[1200];
    if (g_wpx_test_dir[0]) {
        wcscpy_s(out, cap, g_wpx_test_dir);
        return;
    }
    loctab_data_dir(d, sizeof d);
    strcat_s(d, sizeof d, "\\loadouts");
    u8_to_w(d, out, (int)cap);
}

/* loc_wpreset_file aus user_loc.cfg (letzte Zeile gewinnt; vorgemerkter Wert zuerst) */
static void wpx_key_get(char *out, size_t cap)
{
    char lp[1200], line[1400];
    FILE *f = NULL;
    out[0] = 0;
    if (s_wpx_has_pending) {
        strcpy_s(out, cap, s_wpx_pending);
        return;
    }
    game_cfg_path(LGAME_LOC, lp, sizeof lp);
    if (u8_fopen_s(&f, lp, "r") != 0 || !f) return;
    while (fgets(line, sizeof line, f)) {
        const size_t kl = strlen(WPX_KEY);
        if (strncmp(line, WPX_KEY "=", kl + 1) == 0) {
            strcpy_s(out, cap, line + kl + 1);
            out[strcspn(out, "\r\n")] = 0;
        }
    }
    fclose(f);
}

static int wpx_key_set(const char *val)
{
    const int r = loc_cfg_setkey(WPX_KEY, val);
    s_wpx_has_pending = r == 2;
    if (r == 2) strcpy_s(s_wpx_pending, sizeof s_wpx_pending, val);
    return r < 0 || r == 1 ? -1 : 0;
}

/* nach dem Speichern der LoC-Datei (wpl_flush): vorgemerkten Wert nachtragen */
void wpx_flush(void)
{
    if (s_wpx_has_pending) wpx_key_set(s_wpx_pending);
}

/* Pfad der aktiven Tabelle (eigene Datei aus loc_wpreset_file, sonst mitgeliefert). 1 = eigene. */
void wpx_key_value(char *out, size_t cap)
{
    wpx_key_get(out, cap);
}

int wpx_table_path(wchar_t *out, size_t cap)
{
    char k[1200];
    wpx_key_get(k, sizeof k);
    if (k[0]) {
        u8_to_w(k, out, (int)cap);
        return 1;
    }
    wpl_default_path(out, cap);
    return 0;
}

/* Aktive Konfiguration mit Kopf. Rueckgabe 0 = Community-Standard, 1 = eigene, -1 = nicht lesbar. */
int wpx_active(lwj_doc_t *d)
{
    wchar_t p[1200], j[1300];
    int bad, own = wpx_table_path(p, 1200), n;
    memset(d, 0, sizeof *d);
    d->err_set = -1;
    n = lwpl_table_load(p, d->e, LWJ_MAXSETS, &bad);
    if (n <= 0) {
        d->n = 0;
        return -1;
    }
    d->n = n;
    if (!own) {
        lwj_set_community(d);
        return 0;
    }
    /* Kopf aus der Begleitdatei (nur Name/Autor/Texte; die Saetze kommen aus der Tabelle, die der Client liest) */
    wcscpy_s(j, 1300, p);
    if (wcslen(j) > 4 && _wcsicmp(j + wcslen(j) - 4, L".txt") == 0) {
        static lwj_doc_t m;
        j[wcslen(j) - 4] = 0;
        wcscat_s(j, 1300, L".sbloadout.json");
        if (lwj_read_file(j, &m) == LWJ_OK) {
            strcpy_s(d->name, sizeof d->name, m.name);
            strcpy_s(d->author, sizeof d->author, m.author);
            strcpy_s(d->desc, sizeof d->desc, m.desc);
            strcpy_s(d->credits, sizeof d->credits, m.credits);
            strcpy_s(d->gb, sizeof d->gb, m.gb);
            strcpy_s(d->mod_version, sizeof d->mod_version, m.mod_version); /* W895 */
        }
    }
    if (!d->name[0]) strcpy_s(d->name, sizeof d->name, LT("gui.wpx_custom"));
    return 1;
}

const char *wpx_card_text(char *buf, size_t cap)
{
    static lwj_doc_t a;
    const int k = wpx_active(&a);
    size_t o;
    if (k < 0) {
        wchar_t p[1200];
        char p8[1200];
        if (wpx_table_path(p, 1200)) {
            w_to_u8(p, p8, (int)sizeof p8);
            _snprintf_s(buf, cap, _TRUNCATE, LT("gui.wpx_active_missing"), p8);
        } else {
            _snprintf_s(buf, cap, _TRUNCATE, LT("gui.wpl_missing"), LOC_WPRESET_TABLE_REL);
        }
        return buf;
    }
    o = (size_t)_snprintf_s(buf, cap, _TRUNCATE, LT(a.author[0] ? "gui.wpx_active" : "gui.wpx_active_noauth"), a.name,
                            a.n, a.author);
    {
        char v[40];
        if (o < cap && k == 1 && wpx_comm_newer(v, sizeof v)) /* W895: Hinweis statt Dateihinweis */
            _snprintf_s(buf + o, cap - o, _TRUNCATE, " %s", LT("gui.wpx_comm_new"));
        else if (o < cap)
            _snprintf_s(buf + o, cap - o, _TRUNCATE, " %s", LT(k == 0 ? "gui.wpl_credit" : "gui.wpx_txt"));
    }
    return buf;
}

/* ------------------------------------------------------------------ Vorschau + Uebernehmen */
const char *wpx_preview_text(const lwj_doc_t *imp, char *q, size_t cap)
{
    static lwj_doc_t a;
    lwj_cmp_t c;
    size_t o;
    if (wpx_active(&a) < 0) a.n = 0;
    lwj_compare(imp->e, imp->n, a.e, a.n, &c);
    o = (size_t)_snprintf_s(q, cap, _TRUNCATE, LT("gui.wpx_preview"), imp->name, imp->author[0] ? imp->author : "-",
                            c.sets, c.differ, a.name[0] ? a.name : "-", c.same);
    if (imp->desc[0] && o < cap) o += (size_t)_snprintf_s(q + o, cap - o, _TRUNCATE, "\n\n%s", imp->desc);
    if (imp->credits[0] && o < cap) o += (size_t)_snprintf_s(q + o, cap - o, _TRUNCATE, "\n%s", imp->credits);
    if (c.absent > 0 && o < cap) {
        o += (size_t)_snprintf_s(q + o, cap - o, _TRUNCATE, "\n\n");
        o += (size_t)_snprintf_s(q + o, cap - o, _TRUNCATE, LT("gui.wpx_preview_absent"), c.absent);
    }
    if (imp->unknown > 0 && o < cap) {
        o += (size_t)_snprintf_s(q + o, cap - o, _TRUNCATE, "\n");
        o += (size_t)_snprintf_s(q + o, cap - o, _TRUNCATE, LT("gui.wpx_preview_unknown"), imp->unknown);
    }
    return q;
}

/* Aktive Tabelle, Sicherungskopien: immer atomar (Temp-Datei + ersetzen), nie halb geschriebene active.txt */
static int wr_all(const wchar_t *p, const void *d, size_t n)
{
    return lwj_write_atomic(p, d, n) == 0;
}

static size_t rd_all(const wchar_t *p, char *d, size_t cap)
{
    FILE *f = NULL;
    size_t n;
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    n = fread(d, 1, cap, f);
    fclose(f);
    return n;
}

/* Vorherige aktive Konfiguration in die Sicherung legen (fuer Rueckgaengig): active_prev.cfg = vorheriger Wert von
 * loc_wpreset_file, bei eigener Datei Kopien active_prev.txt/.sbloadout.json. */
void wpx_keep_prev(const wchar_t *bk, const char *prev_key)
{
    static char buf[LWJ_MAX_BYTES];
    wchar_t p[1200], s[1200], dir[700];
    size_t n;
    _snwprintf_s(p, 1200, _TRUNCATE, L"%s\\active_prev.cfg", bk);
    if (!wr_all(p, prev_key, strlen(prev_key))) return;
    if (!prev_key[0]) return;
    wpx_dir(dir, 700);
    _snwprintf_s(s, 1200, _TRUNCATE, L"%s\\" WPX_ACTIVE, dir);
    _snwprintf_s(p, 1200, _TRUNCATE, L"%s\\active_prev.txt", bk);
    if ((n = rd_all(s, buf, sizeof buf)) > 0) wr_all(p, buf, n);
    _snwprintf_s(s, 1200, _TRUNCATE, L"%s\\" WPX_ACTIVE_JSON, dir);
    _snwprintf_s(p, 1200, _TRUNCATE, L"%s\\active_prev.sbloadout.json", bk);
    if ((n = rd_all(s, buf, sizeof buf)) > 0) wr_all(p, buf, n);
}

/* Aktiv setzen: own = 0 Community-Standard (Schluessel leer, eigene Dateien weg), 1 = imp als active.txt/.json */
static int wpx_set_active(const lwj_doc_t *imp, int own)
{
    static char txt[LWJ_MAX_BYTES];
    wchar_t dir[700], p[900];
    char d8[1200];
    int n;
    wpx_dir(dir, 700);
    if (!own) {
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\" WPX_ACTIVE, dir);
        DeleteFileW(p);
        _snwprintf_s(p, 900, _TRUNCATE, L"%s\\" WPX_ACTIVE_JSON, dir);
        DeleteFileW(p);
        return wpx_key_set("");
    }
    w_to_u8(dir, d8, (int)sizeof d8);
    lcfg_mkdir_p(d8);
    n = lwj_table_text(imp, txt, sizeof txt);
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\" WPX_ACTIVE_JSON, dir);
    if (n < 0 || lwj_write_file(p, imp) != 0) return -1;
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\" WPX_ACTIVE, dir);
    if (!wr_all(p, txt, (size_t)n)) return -1;
    w_to_u8(p, d8, (int)sizeof d8);
    return wpx_key_set(d8);
}

/* Uebernehmen ohne Rueckfrage: pil in die Piloten (Sicherung), act aktiv setzen. own wie wpx_set_active. 0 = ok. */
static int wpx_apply_two(const lwj_doc_t *imp, const lwj_doc_t *act, int own, char *msg, size_t cap)
{
    wchar_t hdd[1200], bk[MAX_PATH + 100];
    char err[160], prev[1200], bk8[1200];
    lwpl_res r;
    int rc;
    if (wpl_is_running()) {
        strcpy_s(msg, cap, LT("gui.wpl_running"));
        return 1;
    }
    wpx_key_get(prev, sizeof prev);
    wpl_hdd(hdd, 1200);
    rc = lwpl_apply(hdd, imp->e, imp->n, bk, MAX_PATH + 100, &r, err, sizeof err);
    if (rc < 0) {
        _snprintf_s(msg, cap, _TRUNCATE, LT("gui.wpl_fail"), err);
        return 1;
    }
    /* Vorherigen Zustand immer sichern: auch ohne geaenderte Pilotdatei eine Sicherung (nur Manifest), damit
     * Rueckgaengig die vorher aktive Konfiguration zurueckholt. Ohne Sicherung (kein Spielstandordner) bleibt
     * Rueckgaengig aus (lwpl_undo_find findet nichts). */
    if (rc == 1 && lwpl_bk_mark(hdd, bk, MAX_PATH + 100, err, sizeof err) == 0) rc = 2;
    if (rc == 0 || rc == 2) wpx_keep_prev(bk, prev);
    if (wpx_set_active(act, own) != 0) {
        _snprintf_s(msg, cap, _TRUNCATE, "%s", LT("gui.loc_save_err"));
        return 1;
    }
    w_to_u8(bk, bk8, (int)sizeof bk8);
    if (rc == 0) _snprintf_s(msg, cap, _TRUNCATE, LT("gui.wpx_done"), imp->name, r.written, r.set, bk8);
    else _snprintf_s(msg, cap, _TRUNCATE, LT(r.files ? "gui.wpx_done_same" : "gui.wpx_done_none"), imp->name);
    return 0;
}

int wpx_apply_doc(const lwj_doc_t *imp, int own, char *msg, size_t cap)
{
    return wpx_apply_two(imp, imp, own, msg, cap);
}

/* W897 HANGAR: aktive Konfiguration (Waffensaetze fuer neue Piloten) setzen, ohne Pilotdateien - Sicherung und Undo
 * macht der Hangar (hg_commit: wpx_keep_prev vorher, wpx_undo_after beim Undo). own wie wpx_set_active. 0 = ok. */
int wpx_activate(const lwj_doc_t *d, int own)
{
    return wpx_set_active(d, own);
}

/* Feld auf hoechstens lim Byte an der UTF-8-Grenze kuerzen */
static void wpx_cut(char *s, size_t lim)
{
    size_t n = strlen(s);
    if (n <= lim) return;
    n = lim;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    s[n] = 0;
}

/* Kopf der zusammengefuehrten aktiven Konfiguration: nur Saetze der Datei -> ihr Kopf; sonst "<bisher> + <Datei>"
 * (bzw. "Mixed VT configuration"), Credits beider (Nennungen wie "used with permission" bleiben erhalten). */
static void wpx_mixed_head(const lwj_doc_t *base, const lwj_doc_t *imp, int nsel, lwj_doc_t *m)
{
    char t[1100];
    strcpy_s(m->gb, sizeof m->gb, "");
    _snprintf_s(t, sizeof t, _TRUNCATE, "%s + %s", base->name, imp->name);
    strcpy_s(m->name, sizeof m->name, lwj_head_ok(LWJ_F_NAME, t) ? t : LT("gui.wpx_mixed"));
    if (!lwj_head_ok(LWJ_F_NAME, m->name)) strcpy_s(m->name, sizeof m->name, "Mixed VT configuration");
    if (!base->author[0] || !strcmp(base->author, imp->author)) strcpy_s(t, sizeof t, imp->author);
    else if (!imp->author[0]) strcpy_s(t, sizeof t, base->author);
    else _snprintf_s(t, sizeof t, _TRUNCATE, "%s, %s", base->author, imp->author);
    strcpy_s(m->author, sizeof m->author, lwj_head_ok(LWJ_F_AUTHOR, t) ? t : imp->author);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.wpx_mixed_desc"), base->name, nsel, imp->name);
    wpx_cut(t, 1000);
    strcpy_s(m->desc, sizeof m->desc, lwj_head_ok(LWJ_F_DESC, t) ? t : "");
    if (!base->credits[0] || !strcmp(base->credits, imp->credits)) strcpy_s(t, sizeof t, imp->credits);
    else if (!imp->credits[0]) strcpy_s(t, sizeof t, base->credits);
    else _snprintf_s(t, sizeof t, _TRUNCATE, "%s %s", base->credits, imp->credits);
    wpx_cut(t, 500);
    strcpy_s(m->credits, sizeof m->credits, lwj_head_ok(LWJ_F_CREDITS, t) ? t : "");
}

/* Nachtrag 2: nur die gewaehlten Saetze (sel je Satz der Datei) in die Piloten; aktive Konfiguration = bisherige
 * aktive (oder Community-Standard) plus diese Saetze. 0 = uebernommen, 1 = nichts gewaehlt/Fehler (nichts geaendert). */
typedef struct {
    lwj_doc_t sub, base, m;
} wpx_sel_t;

static int wpx_apply_sel_run(wpx_sel_t *x, const lwj_doc_t *imp, const unsigned char *sel, char *msg, size_t cap)
{
    lwp_entry dup;
    int n;
    if (lwj_pick(imp, sel, &x->sub) <= 0) {
        strcpy_s(msg, cap, LT("gui.wps_none"));
        return 1;
    }
    if (wpx_active(&x->base) < 0) {
        memset(&x->base, 0, sizeof x->base);
    }
    n = lwj_merge(x->base.e, x->base.n, x->sub.e, x->sub.n, x->m.e, LWJ_MAXSETS, &dup);
    if (n == -2) { /* Nachtrag 3: verstaendlich, welcher Satz doppelt ist (handbearbeitete aktive Datei) */
        _snprintf_s(msg, cap, _TRUNCATE, LT("gui.wpx_err_dup"), dup.vt < LWP_NVTN ? k_lwp_vt[dup.vt] : "?",
                    'A' + (dup.type < 3 ? dup.type : 0));
        return 1;
    }
    if (n <= 0) {
        _snprintf_s(msg, cap, _TRUNCATE, LT("gui.wpl_fail"), "merge");
        return 1;
    }
    x->m.n = n;
    x->m.err_set = -1;
    if (n == x->sub.n) {
        strcpy_s(x->m.name, sizeof x->m.name, x->sub.name);
        strcpy_s(x->m.author, sizeof x->m.author, x->sub.author);
        strcpy_s(x->m.desc, sizeof x->m.desc, x->sub.desc);
        strcpy_s(x->m.credits, sizeof x->m.credits, x->sub.credits);
        strcpy_s(x->m.gb, sizeof x->m.gb, x->sub.gb);
        strcpy_s(x->m.mod_version, sizeof x->m.mod_version, x->sub.mod_version); /* W895 */
    } else {
        wpx_mixed_head(&x->base, imp, x->sub.n, &x->m);
    }
    return wpx_apply_two(&x->sub, &x->m, 1, msg, cap);
}

int wpx_apply_sel(const lwj_doc_t *imp, const unsigned char *sel, char *msg, size_t cap)
{
    wpx_sel_t *x = (wpx_sel_t *)calloc(1, sizeof *x); /* Nachtrag 3: kein statischer Zustand */
    int rc;
    if (!x) return 1;
    rc = wpx_apply_sel_run(x, imp, sel, msg, cap);
    free(x);
    return rc;
}

/* Nach "Undo" (W873): vorher aktive Konfiguration aus der Sicherung bk zurueck. */
void wpx_undo_after(const wchar_t *bk)
{
    static char buf[LWJ_MAX_BYTES];
    wchar_t p[1200], dir[700], s[1200];
    char k[1200], d8[1200];
    size_t n;
    _snwprintf_s(p, 1200, _TRUNCATE, L"%s\\active_prev.cfg", bk);
    n = rd_all(p, k, sizeof k - 1);
    if (n == 0 && GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) return; /* Sicherung ohne W892-Angabe (W873) */
    k[n] = 0;
    mlib_vt_applied(""); /* W894: nach Undo ist unklar, welches Library-Paket gilt - Status "in use" aus */
    if (!k[0]) {
        wpx_set_active(NULL, 0);
        return;
    }
    wpx_dir(dir, 700);
    w_to_u8(dir, d8, (int)sizeof d8);
    lcfg_mkdir_p(d8);
    _snwprintf_s(s, 1200, _TRUNCATE, L"%s\\active_prev.txt", bk);
    _snwprintf_s(p, 1200, _TRUNCATE, L"%s\\" WPX_ACTIVE, dir);
    if ((n = rd_all(s, buf, sizeof buf)) > 0) wr_all(p, buf, n);
    _snwprintf_s(s, 1200, _TRUNCATE, L"%s\\active_prev.sbloadout.json", bk);
    _snwprintf_s(p, 1200, _TRUNCATE, L"%s\\" WPX_ACTIVE_JSON, dir);
    if ((n = rd_all(s, buf, sizeof buf)) > 0) wr_all(p, buf, n);
    wpx_key_set(k);
}

/* Datei pruefen, Vorschau, Uebernehmen (Import... und GameBanana). 0 = uebernommen, 1 = abgebrochen/Fehler.
 * W892 Nachtrag 3: Zustand je Aufruf (Heap), Sperre share_enter/share_leave (kein zweiter Dialog waehrenddessen). */
typedef struct {
    lwj_doc_t d, a;
    lwp_entry act[LWJ_MAXSETS];
    unsigned char sel[LWJ_MAXSETS];
    char q[4000], msg[1500];
} wpx_imp_t;

/* lib_id: Eintrag der Library (W894 "Apply from library..." / Use...), NULL = Datei-Import (kommt in die Library) */
static int wpx_import_run(wpx_imp_t *x, const wchar_t *path, const char *lib_id)
{
    int rc, na;
    if (wpl_is_running()) {
        set_status_k(LT("gui.wpl_running"), 2);
        return 1;
    }
    rc = lwj_read_file(path, &x->d);
    if (rc != LWJ_OK) {
        _snprintf_s(x->q, sizeof x->q, _TRUNCATE, "%s%s%s %s", LT(lwj_err_key(rc)), x->d.detail[0] ? " " : "",
                    x->d.detail[0] ? x->d.detail : "", LT("gui.cx_nochange"));
        set_status_k(x->q, 2);
        if (g_wpl_confirm_auto < 0) ui_msgbox(g_hwnd, x->q, LT("gui.wpx_import_title"), MB_ICONWARNING | MB_OK);
        return 1;
    }
    na = wpx_active(&x->a) < 0 ? 0 : x->a.n;
    memcpy(x->act, x->a.e, sizeof(lwp_entry) * (size_t)na);
    if (!wpx_select(&x->d, x->act, na, x->sel)) {
        set_status(LT("gui.cx_cancel"));
        return 1;
    }
    mlib_prepare(); /* W894 Nachtrag 1 (10): Uebernahme der bisherigen eigenen Konfiguration VOR dem Anwenden */
    rc = wpx_apply_sel(&x->d, x->sel, x->msg, sizeof x->msg);
    set_status_k(x->msg, rc == 0 ? 1 : 2);
    if (rc == 0) { /* W894 MODS: Library (Datei-Import = neuer Eintrag "local file"), Status "in use" */
        char id[40] = "", p8[1300];
        if (lib_id) {
            strcpy_s(id, sizeof id, lib_id);
        } else {
            w_to_u8(path, p8, (int)sizeof p8);
            mlib_add_vtconfig(p8, x->d.name, x->d.author, NULL, id, sizeof id);
        }
        mlib_vt_applied(id);
        mlib_refresh();
    }
    wpl_sync_ui();
    redraw_all();
    return rc;
}

int wpx_import_lib(const wchar_t *path, const char *lib_id)
{
    wpx_imp_t *x;
    int rc;
    if (g_share_busy > 0) { /* nie verschachtelt (Aufrufer stellen GameBanana-Dateien zurueck) */
        set_status_k(LT("gui.gb_share_busy"), 2);
        return 1;
    }
    x = (wpx_imp_t *)calloc(1, sizeof *x);
    if (!x) return 1;
    share_enter();
    rc = wpx_import_run(x, path, lib_id);
    free(x);
    share_leave();
    return rc;
}

int wpx_import_file(const wchar_t *path)
{
    return wpx_import_lib(path, NULL);
}

/* ------------------------------------------------------------------ Export */
static const char *wpx_mode_key(const wchar_t *rel)
{
    if (wcsstr(rel, L"LINKUSER")) return "gui.wpx_src_link";
    if (wcsstr(rel, L"LIVEUSER")) return "gui.wpx_src_free";
    return "gui.wpx_src_camp";
}

/* Quelle src: 0 = aktive Konfiguration, k >= 1 = k-te Pilotdatei (lwpl_find, nur lesen). 0 = gelesen. Auch fuer den
 * Pack-Ersteller (launcher_gui_wpsel.c). */
int wpx_source_doc(int src, lwj_doc_t *dd, char *msg, size_t cap)
{
    static uint8_t pil[LWPF_SIZE];
    lwj_doc_t *d = dd;
    wchar_t hdd[1200], rel[32][160], p[1500];
    if (src <= 0) {
        if (wpx_active(d) < 0) {
            strcpy_s(msg, cap, LT("gui.wpx_exp_none"));
            return 1;
        }
    } else {
        int nf, bad, n;
        FILE *f = NULL;
        size_t got = 0;
        wpl_hdd(hdd, 1200);
        nf = lwpl_find(hdd, rel, 32);
        if (src > nf) {
            strcpy_s(msg, cap, LT("gui.wpx_exp_none"));
            return 1;
        }
        _snwprintf_s(p, 1500, _TRUNCATE, L"%s\\%s", hdd, rel[src - 1]);
        if (_wfopen_s(&f, p, L"rb") == 0 && f) {
            got = fread(pil, 1, LWPF_SIZE, f);
            if (fgetc(f) != EOF) got = 0;
            fclose(f);
        }
        memset(d, 0, sizeof *d);
        d->err_set = -1;
        n = got == LWPF_SIZE && lwpf_check(pil, got) == LWPF_OK ? lwpf_read(pil, d->e, LWJ_MAXSETS, &bad) : 0;
        if (n <= 0) {
            strcpy_s(msg, cap, LT("gui.wpx_exp_bad"));
            return 1;
        }
        d->n = n;
        strcpy_s(d->name, sizeof d->name, LT("gui.wpx_exp_name"));
        _snprintf_s(d->desc, sizeof d->desc, _TRUNCATE, LT("gui.wpx_exp_desc"), LT(wpx_mode_key(rel[src - 1])));
    }
    return 0;
}

/* Quellen fuer Export/Pack-Ersteller: Zahl der Pilotdateien und Beschriftung (0 = aktiv, k = k-te Pilotdatei) */
int wpx_source_count(void)
{
    wchar_t hdd[1200], rel[32][160];
    wpl_hdd(hdd, 1200);
    return lwpl_find(hdd, rel, 32);
}

void wpx_source_label(int src, char *out, size_t cap)
{
    wchar_t hdd[1200], rel[32][160], fold[160] = L"";
    char f8[200];
    const wchar_t *s1, *s2;
    int nf;
    if (src <= 0) {
        strcpy_s(out, cap, LT("gui.wpx_src_active"));
        return;
    }
    wpl_hdd(hdd, 1200);
    nf = lwpl_find(hdd, rel, 32);
    if (src > nf) {
        out[0] = 0;
        return;
    }
    s1 = wcschr(rel[src - 1], L'\\');
    s2 = s1 ? wcschr(s1 + 1, L'\\') : NULL; /* TDATA\43430009\<Ordner>\<Datei> */
    if (s2) {
        const wchar_t *s3 = wcschr(s2 + 1, L'\\');
        if (s3) wcsncpy_s(fold, 160, s2 + 1, (size_t)(s3 - s2 - 1));
    }
    w_to_u8(fold, f8, (int)sizeof f8);
    _snprintf_s(out, cap, _TRUNCATE, LT("gui.wpx_src_pilot"), f8, LT(wpx_mode_key(rel[src - 1])));
}

int wpx_export_to(int src, const wchar_t *path, char *msg, size_t cap)
{
    static lwj_doc_t d;
    if (wpx_source_doc(src, &d, msg, cap) != 0) return 1;
    if (lwj_write_file(path, &d) != 0) {
        strcpy_s(msg, cap, LT("gui.cx_nowrite"));
        return 1;
    }
    _snprintf_s(msg, cap, _TRUNCATE, LT("gui.wpx_exported"), d.n);
    return 0;
}

/* Datei-Dialog (Filter *.sbloadout.json). 1 = gewaehlt. Nie in Shots/Selbsttests. */
static int wpx_file_dialog(int save, const wchar_t *defname, wchar_t *out, size_t cap)
{
    OPENFILENAMEW ofn;
    wchar_t filter[200], title[128], flt[160];
    const char *bar;
    size_t n1;
    if (gui_offscreen()) return 0;
    out[0] = 0;
    if (defname) wcscpy_s(out, cap, defname);
    u8_to_w(LT("gui.wpx_filter"), flt, 160); /* "Text|*.sbloadout.json" */
    bar = strchr(LT("gui.wpx_filter"), '|');
    if (!bar) return 0;
    {
        wchar_t *w = wcschr(flt, L'|');
        if (!w) return 0;
        *w = 0;
        wcscpy_s(filter, 200, flt);
        n1 = wcslen(filter) + 1;
        wcscpy_s(filter + n1, 200 - n1 - 1, w + 1);
        filter[n1 + wcslen(w + 1) + 1] = 0;
    }
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFile = out;
    ofn.nMaxFile = (DWORD)cap;
    u8_to_w(LT(save ? "gui.wpx_export_title" : "gui.wpx_import_title"), title, 128);
    ofn.lpstrFilter = filter;
    ofn.lpstrTitle = title;
    ofn.nFilterIndex = 1;
    ofn.lpstrDefExt = L"sbloadout.json";
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return save ? GetSaveFileNameW(&ofn) != 0 : GetOpenFileNameW(&ofn) != 0;
}

/* Quelle waehlen: Menue unter dem Knopf (aktive Konfiguration + je Pilotdatei). -1 = abgebrochen. */
static int wpx_pick_source(void)
{
    wchar_t t[300];
    char lab[400];
    HMENU m;
    RECT rc;
    int nf, i, r;
    if (g_wpx_test_src >= 0) return g_wpx_test_src;
    nf = wpx_source_count();
    m = CreatePopupMenu();
    if (!m) return -1;
    u8_to_w(LT("gui.wpx_src_active"), t, 300);
    AppendMenuW(m, MF_STRING, 1, t);
    if (nf > 0) AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    for (i = 0; i < nf; i++) {
        wpx_source_label(i + 1, lab, sizeof lab);
        u8_to_w(lab, t, 300);
        AppendMenuW(m, MF_STRING, (UINT_PTR)(i + 2), t);
    }
    GetWindowRect(ctl(ID_LOC_WPEXPORT), &rc);
    r = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY, rc.left, rc.bottom, 0, g_hwnd,
                            NULL);
    DestroyMenu(m);
    return r <= 0 ? -1 : r - 1;
}

static void wpx_export_click(void)
{
    wchar_t path[1100], def[160];
    char msg[600];
    int src;
    share_enter(); /* W892 N3: Dialoge ohne Verschachtelung */
    src = wpx_pick_source();
    if (src >= 0) {
        u8_to_w(src == 0 ? "vt_configuration.sbloadout.json" : "my_vt_configuration.sbloadout.json", def, 160);
        if (g_wpx_test_save[0]) wcscpy_s(path, 1100, g_wpx_test_save);
        else if (!wpx_file_dialog(1, def, path, 1100)) src = -1;
        if (src >= 0) set_status_k(msg, wpx_export_to(src, path, msg, sizeof msg) == 0 ? 1 : 2);
    }
    share_leave();
}

static void wpx_import_click(void)
{
    wchar_t path[1100];
    int ok;
    share_enter(); /* W892 N3: Dateidialog ohne Verschachtelung */
    if (g_wpx_test_open[0]) {
        wcscpy_s(path, 1100, g_wpx_test_open);
        ok = 1;
    } else {
        ok = wpx_file_dialog(0, NULL, path, 1100);
    }
    if (ok) {
        wpx_imp_t *x = (wpx_imp_t *)calloc(1, sizeof *x);
        if (x) wpx_import_run(x, path, NULL);
        free(x);
    }
    share_leave();
}

/* W895: Community-Standard = mitgelieferter Mod (Library-Eintrag "Included with Steelbound", eine Datenquelle). Der
 * Client liest fuer neue Piloten weiter die Textform data/loc_loadouts_community.txt; stimmt sie mit dem Mod ueberein
 * (Normalfall, test_loadouts + Selbsttest), wird sie aktiv (Schluessel leer), sonst der Mod als eigene Konfiguration. */
/* R1: Saetze feldweise vergleichen (kein memcmp ueber die Struktur - Fuellbytes gehoeren nicht zum Inhalt) */
int wpx_tab_same(const lwp_entry *a, const lwp_entry *b, int n)
{
    int i, k;
    for (i = 0; i < n; i++) {
        if (a[i].vt != b[i].vt || a[i].type != b[i].type || a[i].tank != b[i].tank) return 0;
        for (k = 0; k < 6; k++)
            if (a[i].w[k] != b[i].w[k]) return 0;
    }
    return 1;
}

static void wpx_default_run(lwj_doc_t *dp)
{
    static lwp_entry tab[LWJ_MAXSETS];
    wchar_t p[1200];
    char msg[1500], b8[1300], bid[40] = "", bver[40];
    int bad, rc, nt, own = 0;
    if (wpl_is_running()) {
        set_status_k(LT("gui.wpl_running"), 2);
        return;
    }
    memset(dp, 0, sizeof *dp);
    wpl_default_path(p, 1200);
    nt = lwpl_table_load(p, tab, LWJ_MAXSETS, &bad);
    if (mlib_bundled_vt(b8, sizeof b8, bid, sizeof bid, bver, sizeof bver)) {
        wchar_t bw[1300];
        u8_to_w(b8, bw, 1300);
        if (lwj_read_file(bw, dp) != LWJ_OK || dp->n <= 0) {
            _snprintf_s(msg, sizeof msg, _TRUNCATE, "%s%s%s", LT("gui.wpx_err_head"), dp->detail[0] ? " " : "",
                        dp->detail);
            set_status_k(msg, 2);
            return;
        }
        own = nt != dp->n || !wpx_tab_same(tab, dp->e, dp->n);
    } else { /* ohne mitgelieferten Mod (Selbsttests, unvollstaendige Installation): die Tabelle wie bisher */
        dp->n = nt;
        if (dp->n <= 0) {
            _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.wpl_missing"), LOC_WPRESET_TABLE_REL);
            set_status_k(msg, 2);
            return;
        }
        memcpy(dp->e, tab, sizeof(lwp_entry) * (size_t)nt);
        lwj_set_community(dp);
    }
    if (!wpl_confirm_q(LT("gui.wpx_default_q"))) return;
    rc = wpx_apply_doc(dp, own, msg, sizeof msg);
    set_status_k(msg, rc == 0 ? 1 : 2);
    if (rc == 0) mlib_vt_applied(bid); /* W894/W895: mitgelieferter Eintrag "in use" ("" ohne Eintrag) */
    wpl_sync_ui();
    redraw_all();
}

/* W895: neuere mitgelieferte Community-Version als die aktive Fassung (bisherige Community-Tabelle bzw. ihr Import, als
 * eigene Konfiguration aktiv)? 1 = ja, ver = neue Version. Piloten bleiben unveraendert, bis der Nutzer auswaehlt. */
int wpx_comm_newer(char *ver, size_t cap)
{
    static lwj_doc_t a;
    char p[1300], bv[40];
    if (cap) ver[0] = 0;
    if (wpx_active(&a) != 1 || strcmp(a.author, LWJ_COMM_AUTHOR) != 0 ||
        (strcmp(a.name, LWJ_COMM_NAME_V1) != 0 && strcmp(a.name, LWJ_COMM_NAME) != 0))
        return 0;
    if (!mlib_bundled_vt(p, sizeof p, NULL, 0, bv, sizeof bv) || !bv[0]) return 0;
    if (lgb_ver_cmp(a.mod_version[0] ? a.mod_version : "1.0", bv) >= 0) return 0;
    strcpy_s(ver, cap, bv);
    return 1;
}

/* W896 QUESTIONS: neue Piloten bekommen schon die Community-Standardbewaffnungen ("Use for new pilots" an und aktiv ist
 * die mitgelieferte Tabelle bzw. eine Community-Fassung v1/v2 als eigene Konfiguration). 1 = ja. */
int wpx_comm_in_use(void)
{
    static lwj_doc_t a;
    const int k = g_loc_wpreset ? wpx_active(&a) : -1;
    if (k == 0) return 1;
    return k == 1 && strcmp(a.author, LWJ_COMM_AUTHOR) == 0 &&
           (strcmp(a.name, LWJ_COMM_NAME_V1) == 0 || strcmp(a.name, LWJ_COMM_NAME) == 0);
}

/* W895: neue Version ansehen = Auswahl-Dialog mit dem mitgelieferten Mod (je Satz neu/geaendert/gleich) */
static void wpx_comm_review(void)
{
    char b8[1300], bid[40];
    wchar_t bw[1300];
    if (!mlib_bundled_vt(b8, sizeof b8, bid, sizeof bid, NULL, 0)) return;
    u8_to_w(b8, bw, 1300);
    wpx_import_lib(bw, bid[0] ? bid : NULL);
}

/* W895: einmalige Uebernahme beim ersten Start mit Bogen v2. War die bisherige Community-Tabelle aktiv und benutzt
 * (Option "Use for new pilots" an oder schon in Piloten geschrieben), bleibt sie als eigene Konfiguration aktiv
 * (k_lwj_comm_v1_json, Version 1.0) - Piloten und neue Piloten unveraendert; die Karte zeigt die neue Version an.
 * Marke <LoC-Daten>\loadouts\community_v2_checked.txt. */
static int s_wpx_pinned;
void wpx_comm_pin_reset(void) { s_wpx_pinned = 0; }
void wpx_comm_pin(void)
{
    wchar_t dir[700], mk[900], hdd[1200];
    char d8[1200], key[1200];
    /* R1: unabhaengig vom gewaehlten Spiel (betrifft nur LoC-Dateien, Werte aus user_loc.cfg sind ab loctab_load da);
     * Aufrufe: Launcher-Start, Wechsel zu LoC, jeder LoC-Start, Karte */
    if (s_wpx_pinned) return;
    if (gui_offscreen() && !g_wpx_test_pin) return;
    s_wpx_pinned = 1;
    wpx_dir(dir, 700);
    _snwprintf_s(mk, 900, _TRUNCATE, L"%s\\" WPX_PIN_MARK, dir);
    if (GetFileAttributesW(mk) != INVALID_FILE_ATTRIBUTES) return;
    wpx_key_get(key, sizeof key);
    wpl_hdd(hdd, 1200);
    if (!key[0] && (g_loc_wpreset || lwpl_undo_find(hdd, NULL, 0))) {
        lwj_doc_t *d = (lwj_doc_t *)calloc(1, sizeof *d);
        int ok = d && lwj_parse(k_lwj_comm_v1_json, strlen(k_lwj_comm_v1_json), d) == LWJ_OK;
        if (ok) {
            strcpy_s(d->mod_version, sizeof d->mod_version, "1.0");
            ok = wpx_set_active(d, 1) == 0;
        }
        free(d);
        if (!ok) return; /* naechster Start versucht es erneut */
    }
    w_to_u8(dir, d8, (int)sizeof d8);
    lcfg_mkdir_p(d8);
    wr_all(mk, "W895 checked\r\n", 14);
}

static void wpx_default_click(void) /* W892 N3: Zustand je Aufruf, Sperre */
{
    lwj_doc_t *d = (lwj_doc_t *)calloc(1, sizeof *d);
    if (!d) return;
    share_enter();
    wpx_default_run(d);
    share_leave();
    free(d);
}

/* ------------------------------------------------------------------ Knoepfe */
static int wpx_id(int id)
{
    return id == ID_LOC_WPIMPORT || id == ID_LOC_WPEXPORT || id == ID_LOC_WPCOMM || id == ID_LOC_WPDEFAULT ||
           id == ID_LOC_WPPACK || id == ID_LOC_WPLIB;
}

int wpx_command(int id, int code)
{
    if (!wpx_id(id)) return 0;
    if (code != BN_CLICKED) return 1;
    if (id == ID_LOC_WPIMPORT) wpx_import_click();
    else if (id == ID_LOC_WPEXPORT) wpx_export_click();
    else if (id == ID_LOC_WPCOMM) gbc_open_kind(LGB_KIND_LOADOUT); /* W894: "Mod manager..." -> Mods > Browse */
    else if (id == ID_LOC_WPLIB) mlib_vt_from_library();           /* W894: "Apply from library..." */
    else if (id == ID_LOC_WPPACK) wpx_pack_open();
    else {
        char v[40];
        if (wpx_comm_newer(v, sizeof v)) wpx_comm_review(); /* W895: neue Version -> Auswahl */
        else wpx_default_click();
    }
    return 1;
}

int wpx_visible(int id, int page)
{
    if (!wpx_id(id)) return -1;
    return g_game == LGAME_LOC && page == P_TOOLS;
}

/* Default grau, wenn der Community-Standard schon aktiv ist (oder die mitgelieferte Tabelle fehlt) */
void wpx_sync_ui(void)
{
    static int s_newer = -1;
    wchar_t p[1200];
    char v[40];
    int own, newer;
    wpx_comm_pin(); /* W895: einmalig (Marke) */
    own = wpx_table_path(p, 1200);
    newer = wpx_comm_newer(v, sizeof v);
    if (ctl(ID_LOC_WPDEFAULT) && !IsWindowEnabled(ctl(ID_LOC_WPDEFAULT)) != !own)
        EnableWindow(ctl(ID_LOC_WPDEFAULT), own ? TRUE : FALSE);
    if (ctl(ID_LOC_WPDEFAULT) && newer != s_newer) { /* W895: "Review new version..." statt "Community default..." */
        s_newer = newer;
        ui_settext(ctl(ID_LOC_WPDEFAULT), LT(newer ? "gui.wpx_comm_review" : "gui.wpx_default"));
    }
}

/* W897: die Knoepfe der Karte (Titelzeile, Default, Create VT pack) gibt es nicht mehr - die Wege sind im Hangar */
void wpx_relabel(void)
{
    if (ctl(ID_LOC_WPCOMM)) ui_settext(ctl(ID_LOC_WPCOMM), LT("gui.mod_mgr"));
    if (ctl(ID_LOC_WPLIB)) ui_settext(ctl(ID_LOC_WPLIB), LT("gui.wpx_lib"));
    if (ctl(ID_LOC_WPEXPORT)) ui_settext(ctl(ID_LOC_WPEXPORT), LT("gui.cx_export"));
    if (ctl(ID_LOC_WPIMPORT)) ui_settext(ctl(ID_LOC_WPIMPORT), LT("gui.cx_import"));
    if (ctl(ID_LOC_WPDEFAULT)) {
        char v[40];
        ui_settext(ctl(ID_LOC_WPDEFAULT), LT(wpx_comm_newer(v, sizeof v) ? "gui.wpx_comm_review" : "gui.wpx_default"));
    }
    if (ctl(ID_LOC_WPPACK)) ui_settext(ctl(ID_LOC_WPPACK), LT("gui.wpp_btn"));
}
