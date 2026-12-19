/* launcher_gui_test_w897.c - W897 HANGAR (Teil 2a): Selbsttest (Fall 74ae) und Bilder (--ui-shot tools --state
 * loc_w897_*). Nur synthetische Daten in eigenen TEMP-Ordnern: erfundene Werkstabelle (keine Spielwerte), erfundene
 * Testpiloten (AAA/BRAVO/CHARLIE, Gamertag TESTER), erfundene Sammlungs-Eintraege; kein Netz, kein Fenster auf dem
 * Bildschirm (der Hangar wird offscreen gezeichnet, Klicks ueber die Trefferliste).
 *  a Format .sbcolors.json: Rundweg, Ablehnungen, Werksteile, unbekannte Schluessel; Menue-Schreibweise bitgleich
 *  b Werkstabelle aus einer (synthetischen) XBE, Kopie lesen/schreiben, Ablehnungen
 *  c Piloten/Herkunft: Gamertag, Dateien je Modus, fremde Datei, Werk/eigen/gemerkt
 *  d Schreiben: Schema/Livery/Waffensaetze (nur dieser VT mit Typ-Zuordnung, alle VTs), Pick VTs, mehrere Piloten,
 *    Overwrite, Reset (Pattern/VT/Pilot), Sicherung + Undo-Verlauf (12 Schritte), geaendert seit dem Lesen, Spiel laeuft
 *  e Sammlung: Arten/Herkunft, entry.json-Erweiterung, Import, Umbenennen je Herkunft, Entfernen/Ausblenden, Pfadregeln
 *  f Fenster: Ansichten in 3 Groessen x 3 DPI (Treffer im Bild, keine Ueberlappung), Klickwege, Nur-lesen, Tools-Karte */
#include "launcher_gui_int.h"
#include <objbase.h>
#include <math.h>
#include "launcher_hangar.h"
#include "launcher_gui_hangar_hx.h" /* W922: neue Treffer-IDs (HX_*) */
#include "launcher_wpreset.h"
#include "loc_wpreset_file.h"
#include "loc_wpreset_names.h"
#include "launcher_wpjson_vec.inc"

extern int g_loc_wpreset;
int hangar_render_off(int tab, const char *ref, int w, int h, int dpi, const char *png);
int hangar_rerender(const char *png);
int hangar_test_click(int id, int arg);
int hangar_test_hit(int id, int arg, RECT *r, int *en);
int hangar_test_nhit(void);
const RECT *hangar_test_hitr(int i, int *id);
void *hangar_test_state(int what);
void hangar_test_reload(void);
void hangar_test_dd_pick(int k);
int hangar_test_dd_n(void);
void hangar_test_click_direct(int id, int arg); /* W927 */
HWND hangar_test_window(int tab);
int wpx_active(lwj_doc_t *d);
int hangar_test_ws_in(int vt, int type);

/* Treffer-IDs wie launcher_gui_hangar.c (Reihenfolge der enum dort) */
enum {
    T_NONE = 0, T_NAV, T_HELP, T_UNDO, T_PILOT, T_VTROW, T_CELL, T_DETPAT, T_A_WS, T_A_LIV, T_SAVE_LIV, T_PAINT,
    T_RESET_VT, T_SAVE_WS, T_RESET_WS, T_SAVE_PAT, T_A_COL, T_RESET_PAT, T_SAVE_ALL, T_RESET_ALL, T_NEWP_CHANGE,
    T_NEWP_FACTORY, T_C_KIND, T_C_ORIGIN, T_C_ITEM, T_C_IMPORT, T_C_APPLY, T_C_APPLYVT, T_C_PACK, T_C_RENAME, T_C_EDIT,
    T_C_VIEWGB, T_C_SHOWLIB, T_C_REMOVE, T_C_CLEAR, T_C_SEARCH, T_S_EXPORT, T_S_PACK, T_D_CANCEL, T_D_OK,
    T_D_BACK, T_AP_ITEM, T_AP_ENTRY, T_AP_PILOT, T_AP_NEWP, T_AP_VTMODE, T_AP_VTPICK, T_AP_VTALL, T_AP_VTNONE, T_AP_PAT,
    T_AP_WSSCOPE, T_AP_WSFROM, T_AP_OVW, T_RS_WS, T_RS_PAT, T_RS_WHERE, T_DT_NAME, T_DT_DESC, T_DT_PAT, T_DT_VT, T_DD_ITEM,
    T_DD_CLOSE, T_SCROLLBAR, T_TIP, T_BLOCK, T_C_ORIGIN_DD,
    /* W897 2b */
    T_P_START, T_P_PAT, T_P_ALL, T_P_RESETPAT, T_P_COPYTO, T_P_COPY, T_P_SWATCH, T_P_SLIDER, T_P_CPART, T_P_PPART, T_P_RPART,
    T_P_ROW, T_P_SIL, T_P_THUMB, T_P_VT, T_P_SAVECOL, T_P_SAVELIV, T_P_SAVEAPPLY, T_PK_CHIP, T_PK_RECENT, T_PK_ALL, T_PK_MORE,
    T_NEWP_LIV, T_NEWP_COL, T_NEWP_COLFAC, T_P_NAME,
    /* W897 2c */
    T_LOOK, T_S_ITEM, T_S_IMPORT, T_S_NAME,
    /* W897 2d */
    T_W_VT, T_W_TYPE, T_W_SLOT, T_W_START, T_W_CMP, T_W_RESETT, T_W_RESETVT, T_W_USE, T_W_SAVE, T_W_SAVEAPPLY, T_W_NAME, T_C_WEDIT
};

#define WHY(...)                                                                \
    do {                                                                        \
        if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__);     \
    } while (0)

static struct {
    wchar_t root[700], hdd[800], rom[800], table[800];
    char root8[900], packs8[900], ucfg[1000], ucfg0[1200], lcfg[1200];
    int up;
} E;

/* ------------------------------------------------------------------ Hilfen */
static int t_put(const wchar_t *p, const void *d, size_t n)
{
    FILE *f = NULL;
    if (_wfopen_s(&f, p, L"wb") != 0 || !f) return 0;
    fwrite(d, 1, n, f);
    fclose(f);
    return 1;
}

static size_t t_get(const wchar_t *p, void *d, size_t cap)
{
    FILE *f = NULL;
    size_t n;
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    n = fread(d, 1, cap, f);
    fclose(f);
    return n;
}

static void t_rm(const wchar_t *d) /* eigener Test-Ordner, rekursiv (Verzeichnis-Links nur entfernen, nie hinein) */
{
    wchar_t pat[1300], p[1300];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    const DWORD a = GetFileAttributesW(d);
    if (a == INVALID_FILE_ATTRIBUTES) return;
    if (a & FILE_ATTRIBUTE_REPARSE_POINT) {
        RemoveDirectoryW(d);
        return;
    }
    _snwprintf_s(pat, 1300, _TRUNCATE, L"%s\\*", d);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            _snwprintf_s(p, 1300, _TRUNCATE, L"%s\\%s", d, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) t_rm(p);
            else DeleteFileW(p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(d);
}

/* Erfundene Werkstabelle: 31 VTs mit Teilen (wie das Spiel: UPPER BODY, LEG A, LEG B, LOWER BODY immer), VT 4 und
 * 32..34 ohne; Werte frei erfunden, nur im gueltigen Bereich. VT 9 hat je Pattern eigene Werte. */
static void t_rom(hg_rom_t *r)
{
    int vt, p, k;
    memset(r, 0, sizeof *r);
    for (vt = 0; vt < HG_NVT; vt++) {
        const int has = vt != 4 && vt < 32;
        for (k = 0; k < HG_NPART; k++)
            r->parts[vt][k] = (uint8_t)(has && (k == 0 || k == 1 || k == 2 || k == 4 || ((vt * 7 + k) % 3) != 0));
        for (p = 0; p < HG_NPAT; p++)
            for (k = 0; k < HG_NPART; k++) {
                const int q = vt == 9 ? p : 0;
                const float h = (float)((vt * 13 + k * 3 + q * 20) % 100) / 100.0f + 0.003f;
                const float l = 0.25f + 0.05f * (float)((k + q) % 7);
                const float s = 0.15f + 0.06f * (float)((vt + k) % 9);
                memcpy(r->fac[vt][p] + k * 12, &h, 4);
                memcpy(r->fac[vt][p] + k * 12 + 4, &l, 4);
                memcpy(r->fac[vt][p] + k * 12 + 8, &s, 4);
            }
    }
    r->ok = 1;
}

/* Erfundener Pilot: Kopf (Groesse, Null-Signatur), Werksfarben (Pattern-0-Wert in allen 4 wie eine Neuanlage),
 * Werks-Waffensaetze, Name */
static void t_pilot(uint8_t *d, const hg_rom_t *r, const char *name)
{
    const uint32_t sz = LWPF_SIZE;
    int vt, p, t, s;
    memset(d, 0, LWPF_SIZE);
    memcpy(d, &sz, 4);
    for (vt = 0; vt < HG_NVT; vt++)
        for (p = 0; p < HG_NPAT; p++) memcpy(hg_pat(d, vt, p), r->fac[vt][0], HG_ENT);
    for (vt = 0; vt < 32; vt++) {
        lwp_vt v;
        uint8_t *blk = d + LWPF_HDR + LWP_OFF + (size_t)vt * LWP_VT_BYTES;
        if (!lwp_vt_from_rom(vt, &v)) continue;
        for (t = 0; t < 4; t++) {
            uint16_t idx[6];
            for (s = 0; s < 6; s++) {
                const int k = lwp_index(v.list[s < 3 ? 0 : 1], v.n[s < 3 ? 0 : 1], v.factory[s]);
                idx[s] = (uint16_t)(k < 0 ? 0 : k);
            }
            lwp_store(blk, t, idx, 0);
        }
    }
    memcpy(d + LWPF_HDR + 0x12A44 + 0x28, name, strlen(name));
}

static void t_own(uint8_t *d, int vt, int p, int h, int l, int s) /* eigenes Pattern wie das Menue schreibt */
{
    int k;
    for (k = 0; k < HG_NPART; k++) {
        const float f[3] = { lcs_n2f(h), lcs_n2f(l), lcs_n2f((s + k) % 101) };
        memcpy(hg_pat(d, vt, p) + k * 12, f, 12);
    }
}

static int t_set_from_table(uint8_t *d, int vt) /* Waffensaetze eines VT aus der Community-Testtabelle */
{
    lwp_entry e[LWJ_MAXSETS];
    int n = 0, i, s, b, c, cnt = 0;
    const char *p = k_lwj_table;
    while (*p && n < LWJ_MAXSETS) {
        char line[256];
        size_t l = strcspn(p, "\n");
        if (l >= sizeof line) l = sizeof line - 1;
        memcpy(line, p, l);
        line[l] = 0;
        if (lwp_parse_line(line, &e[n]) == 1) n++;
        p += l + (p[l] ? 1 : 0);
    }
    for (i = 0; i < n; i++)
        if (e[i].vt == vt) {
            lwpf_apply(d, &e[i], 1, NULL, &s, &b, &c);
            cnt += s;
        }
    return cnt;
}

static void t_pilot_path(wchar_t *out, size_t cap, int mode)
{
    static const wchar_t *const kDir[3] = { L"TESTERCAMP\\CAMPUSER", L"TESTERFREE\\LIVEUSER", L"SYSTEMLINK\\LINKUSER" };
    _snwprintf_s(out, cap, _TRUNCATE, L"%s\\TDATA\\43430009\\%s", E.hdd, kDir[mode]);
}

static void t_mkpilots(const hg_rom_t *r, int variant)
{
    static uint8_t d[LWPF_SIZE];
    static const char *const kName[3] = { "CHARLIE", "BRAVO", "AAA" };
    static const wchar_t *const kDir[3] = { L"TESTERCAMP", L"TESTERFREE", L"SYSTEMLINK" };
    wchar_t p[1000];
    int m;
    for (m = 0; m < 3; m++) {
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\TDATA", E.hdd);
        CreateDirectoryW(E.hdd, NULL);
        CreateDirectoryW(p, NULL);
        wcscat_s(p, 1000, L"\\43430009");
        CreateDirectoryW(p, NULL);
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\TDATA\\43430009\\%s", E.hdd, kDir[m]);
        CreateDirectoryW(p, NULL);
        t_pilot(d, r, kName[m]);
        if (variant == 1 && m == 1) { /* BRAVO: eigene Farben + eigene Waffensaetze */
            t_own(d, 0, 3, 98, 40, 45);
            t_own(d, 0, 1, 58, 55, 8);
            t_set_from_table(d, 0);
            t_set_from_table(d, 6);
            t_set_from_table(d, 13);
            t_set_from_table(d, 14);
        }
        if (variant == 1 && m == 2) t_set_from_table(d, 3); /* AAA: Juggernaut eigen */
        t_pilot_path(p, 1000, m);
        t_put(p, d, LWPF_SIZE);
    }
}

static int t_env_up(void)
{
    char tmp8[1024];
    wchar_t tmp[1024];
    static hg_rom_t r;
    size_t i;
    if (E.up) return 1;
    u8_GetTempPath(tmp8, sizeof tmp8);
    u8_to_w(tmp8, tmp, 1024);
    i = wcslen(tmp);
    if (i && (tmp[i - 1] == L'\\' || tmp[i - 1] == L'/')) tmp[i - 1] = 0;
    _snwprintf_s(E.root, 700, _TRUNCATE, L"%s\\sb_w897_gui_%lu", tmp, GetCurrentProcessId());
    t_rm(E.root);
    CreateDirectoryW(E.root, NULL);
    w_to_u8(E.root, E.root8, (int)sizeof E.root8);
    _snwprintf_s(E.hdd, 800, _TRUNCATE, L"%s\\hdd_LOC", E.root);
    _snwprintf_s(E.rom, 800, _TRUNCATE, L"%s\\vt_factory.bin", E.root);
    _snwprintf_s(E.table, 800, _TRUNCATE, L"%s\\loc_loadouts_community.txt", E.root);
    _snprintf_s(E.packs8, sizeof E.packs8, _TRUNCATE, "%s\\packs897", E.root8);
    CreateDirectoryA(E.packs8, NULL);
    t_rom(&r);
    if (hg_rom_save(E.rom, &r) != 0 || !t_put(E.table, k_lwj_table, strlen(k_lwj_table))) return 0;
    t_mkpilots(&r, 1);
    wcscpy_s(g_wpl_test_hdd, 600, E.hdd);
    wcscpy_s(g_wpl_test_table, 600, E.table);
    _snwprintf_s(g_wpx_test_dir, 600, _TRUNCATE, L"%s\\loadouts", E.root);
    { /* eigene user.cfg/user_loc.cfg im Test-Ordner (wie W892): "New pilots" schreibt loc_wpreset[_file] nur dort */
        FILE *f = NULL;
        _snprintf_s(E.ucfg, sizeof E.ucfg, _TRUNCATE, "%s\\user.cfg", E.root8);
        if (u8_fopen_s(&f, E.ucfg, "wb") == 0 && f) {
            fputs("# w897\r\n", f);
            fclose(f);
        }
        strcpy_s(E.ucfg0, sizeof E.ucfg0, g_ucfg_test);
        strcpy_s(g_ucfg_test, sizeof g_ucfg_test, E.ucfg);
        game_cfg_path(LGAME_LOC, E.lcfg, sizeof E.lcfg);
        if (u8_fopen_s(&f, E.lcfg, "wb") == 0 && f) {
            fputs("loc_widescreen=1\r\n", f);
            fclose(f);
        }
        wpl_load();
    }
    wcscpy_s(g_hg_test_rom, 600, E.rom);
    strcpy_s(g_hg_test_tag, sizeof g_hg_test_tag, "TESTER");
    g_hg_test_running = 0;
    g_hg_test_confirm = 1;
    g_hg_test_leave = 1; /* W922 N2: ungespeicherte Aenderungen ohne Rueckfrage verwerfen (eigene Faelle stellen -1) */
    gt_setenv("SB_PACKS_DIR", E.packs8);
    E.up = 1;
    return 1;
}

static void t_env_down(void)
{
    if (!E.up) return;
    hangar_close();
    g_wpl_test_hdd[0] = g_wpl_test_table[0] = g_wpx_test_dir[0] = g_hg_test_rom[0] = g_hg_test_open[0] = 0;
    g_hg_test_tag[0] = 0;
    g_hg_test_running = -1;
    g_hg_test_confirm = -1;
    g_hg_test_leave = -1;
    SetEnvironmentVariableA("SB_PACKS_DIR", NULL);
    u8_DeleteFile(E.lcfg);
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, E.ucfg0);
    t_rm(E.root);
    memset(&E, 0, sizeof E);
}

/* Sammlung fuer Bilder/Faelle: erfundene Eintraege jeder Herkunft */
static void t_lcs_scheme(lcs_scheme *s, const char *name, int vt, int pat, int h, int l, int sat)
{
    int k;
    memset(s, 0, sizeof *s);
    strcpy_s(s->name, sizeof s->name, name);
    s->vt = vt;
    s->pattern = pat;
    for (k = 0; k < LCS_NPART; k++) {
        s->c.p[k].h = (uint8_t)((h + k * 3) % 101);
        s->c.p[k].l = (uint8_t)l;
        s->c.p[k].s = (uint8_t)((sat + k * 2) % 101);
    }
}

static void t_coll(const char *root)
{
    static lcs_doc_t cd;
    static lwj_doc_t wd;
    lml_entry_t e;
    char id[LML_ID_MAX], tp[1200];
    wchar_t w[1200];
    int k, i;
    /* Mod: Schema (Desert Fox) */
    memset(&cd, 0, sizeof cd);
    strcpy_s(cd.name, sizeof cd.name, "Desert Fox");
    strcpy_s(cd.author, sizeof cd.author, "Tester");
    cd.ns = 1;
    t_lcs_scheme(&cd.s[0], "Desert Fox", LCS_ANY, 3, 22, 62, 40);
    cd.s[0].c.p[9].fac = 1, cd.s[0].c.p[9].h = cd.s[0].c.p[9].l = cd.s[0].c.p[9].s = 0;
    _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s\\t897_mod.json", E.root8); /* Nutzdateien ausserhalb der Ablage */
    u8_to_w(tp, w, 1200);
    lcs_write_file(w, &cd);
    memset(&e, 0, sizeof e);
    e.kind = LML_K_COLORS, e.loc = 1, e.src = LML_SRC_GB, e.mod_id = 9203, e.file_id = 8201, e.added = 1797200000;
    strcpy_s(e.name, sizeof e.name, "Desert Fox");
    strcpy_s(e.author, sizeof e.author, "Tester");
    strcpy_s(e.md5, sizeof e.md5, "0123456789abcdef0123456789abcdef");
    strcpy_s(e.file_name, sizeof e.file_name, "desert_fox.sbcolors.json");
    lml_add(root, &e, tp, id, sizeof id);
    /* Mod: Livery */
    memset(&cd, 0, sizeof cd);
    strcpy_s(cd.name, sizeof cd.name, "Steel Wolves livery");
    strcpy_s(cd.author, sizeof cd.author, "Tester");
    cd.nl = 1;
    strcpy_s(cd.l[0].name, sizeof cd.l[0].name, "Steel Wolves");
    cd.l[0].vt = LCS_ANY;
    for (k = 0; k < 4; k++) {
        lcs_scheme s;
        t_lcs_scheme(&s, "x", LCS_ANY, k, 55 + k * 12, 35 + k * 8, 10 + k * 15);
        cd.l[0].pat[k] = s.c;
    }
    lcs_write_file(w, &cd);
    e.mod_id = 9206, e.file_id = 8206, e.added = 1797210000;
    strcpy_s(e.name, sizeof e.name, "Steel Wolves livery");
    strcpy_s(e.file_name, sizeof e.file_name, "steel_wolves.sbcolors.json");
    lml_add(root, &e, tp, id, sizeof id);
    /* Importiert: Schema-Paket (3 Schemata) */
    memset(&cd, 0, sizeof cd);
    strcpy_s(cd.name, sizeof cd.name, "Arctic Wolf pack");
    strcpy_s(cd.author, sizeof cd.author, "Friend");
    cd.ns = 3;
    t_lcs_scheme(&cd.s[0], "Arctic Wolf (Vitzh)", 0, 1, 58, 80, 6);
    t_lcs_scheme(&cd.s[1], "Arctic Wolf (Decider)", 7, 1, 60, 78, 8);
    t_lcs_scheme(&cd.s[2], "Arctic Wolf (Rapier)", 14, 1, 56, 82, 4);
    _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s\\arctic_wolf.sbcolors.json", E.root8);
    u8_to_w(tp, w, 1200);
    lcs_write_file(w, &cd);
    hg_coll_import(root, w, id, sizeof id, &k, tp, sizeof tp);
    /* Mod: Waffensaetze eines VT (Juggernaut, aus der Testtabelle) */
    memset(&wd, 0, sizeof wd);
    {
        const char *p = k_lwj_table;
        while (*p && wd.n < LWJ_MAXSETS) {
            char line[256];
            size_t l = strcspn(p, "\n");
            lwp_entry x;
            if (l >= sizeof line) l = sizeof line - 1;
            memcpy(line, p, l);
            line[l] = 0;
            if (lwp_parse_line(line, &x) == 1 && x.vt == 3) wd.e[wd.n++] = x;
            p += l + (p[l] ? 1 : 0);
        }
    }
    strcpy_s(wd.name, sizeof wd.name, "Brawler sets (Juggernaut)");
    strcpy_s(wd.author, sizeof wd.author, "Tester");
    _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s\\t897_ws.json", E.root8);
    u8_to_w(tp, w, 1200);
    lwj_write_file(w, &wd);
    memset(&e, 0, sizeof e);
    e.kind = LML_K_VTCONFIG, e.loc = 1, e.src = LML_SRC_GB, e.mod_id = 9205, e.file_id = 8205, e.added = 1797190000;
    strcpy_s(e.name, sizeof e.name, wd.name);
    strcpy_s(e.author, sizeof e.author, "Tester");
    strcpy_s(e.md5, sizeof e.md5, "0123456789abcdef0123456789abcdef");
    strcpy_s(e.file_name, sizeof e.file_name, "brawler.sbloadout.json");
    lml_add(root, &e, tp, id, sizeof id);
    /* Aus dem Spiel: Waffensaetze */
    for (i = 0; i < 1; i++) {
        lwj_doc_t *g = &wd;
        int vt;
        g->n = 0;
        for (vt = 0; vt < 32 && g->n < LWJ_MAXSETS; vt++) {
            const char *p = k_lwj_table;
            if (vt != 0 && vt != 6 && vt != 13 && vt != 14) continue;
            while (*p && g->n < LWJ_MAXSETS) {
                char line[256];
                size_t l = strcspn(p, "\n");
                lwp_entry x;
                if (l >= sizeof line) l = sizeof line - 1;
                memcpy(line, p, l);
                line[l] = 0;
                if (lwp_parse_line(line, &x) == 1 && x.vt == vt) g->e[g->n++] = x;
                p += l + (p[l] ? 1 : 0);
            }
        }
        strcpy_s(g->name, sizeof g->name, "BRAVO \xC2\xB7 my sniper sets");
        g->author[0] = 0;
        hg_coll_add_ws(root, g, HG_SRC_GAME, "Long-range sets for open maps.", "", id, sizeof id);
    }
    /* Im Hangar erstellt (2b erzeugt solche Eintraege; hier fuer die Herkunftsfarbe) */
    memset(&cd, 0, sizeof cd);
    strcpy_s(cd.name, sizeof cd.name, "Night ops");
    cd.ns = 1;
    t_lcs_scheme(&cd.s[0], "Night ops", LCS_ANY, 0, 62, 18, 20);
    hg_coll_add_cs(root, &cd, HG_SRC_MADE, "Dark blue for night maps.", "", id, sizeof id);
    DeleteFileA(tp);
    _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s\\t897_mod.json", E.root8);
    DeleteFileA(tp);
    _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s\\arctic_wolf.sbcolors.json", E.root8);
    DeleteFileA(tp);
}

static void t_mods_root(char *out, size_t cap)
{
    if (mlib_root(out, cap) != 0) out[0] = 0;
}

/* ------------------------------------------------------------------ a Format */
static const char kValid[] =
    "{\"format\": \"steelbound-colors\", \"version\": 1, \"game\": \"loc\", \"name\": \"Desert Fox\", \"author\": \"T\",\n"
    " \"links\": {\"gamebanana\": \"https://gamebanana.com/mods/123456\"},\n"
    " \"schemes\": [{\"name\": \"Desert Fox\", \"vt\": \"Vitzh\", \"pattern\": \"DESERT CAMO\", \"all\": [22, 80, 45],\n"
    "   \"parts\": {\"leg b\": [20, 65, 40], \"FOOT\": \"factory\"}, \"extra\": 1},\n"
    "  {\"name\": \"Night\", \"vt\": null, \"pattern\": \"STANDARD\", \"all\": [58, 20, 30]}],\n"
    " \"liveries\": [{\"name\": \"Wolves\", \"vt\": null, \"patterns\": {\"STANDARD\": {\"all\": [1, 2, 3]},\n"
    "   \"urban camo\": {\"parts\": {\"HEAD\": [100, 0, 100]}}}}], \"x\": true}";

static int t_variant(const char *from, const char *to) /* kValid mit Ersetzung parsen; Rueckgabe rc */
{
    static char b[4096];
    static lcs_doc_t d;
    const char *p = strstr(kValid, from);
    size_t o;
    if (!p) return -99;
    o = (size_t)(p - kValid);
    memcpy(b, kValid, o);
    strcpy_s(b + o, sizeof b - o, to);
    strcat_s(b, sizeof b, p + strlen(from));
    return lcs_parse(b, strlen(b), &d);
}

static void w897_format(int *pass, int *fail)
{
    static lcs_doc_t d, d2;
    static char out[LCS_MAX_BYTES + 1], out2[LCS_MAX_BYTES + 1], big[LCS_MAX_BYTES + 64];
    char why[300] = "";
    int n, n2, i, bad = 0;
    static const struct {
        const char *from, *to;
        int rc;
    } kBad[] = {
        { "\"steelbound-colors\"", "\"steelbound-loadout\"", LCS_E_NOTCS },
        { "\"version\": 1", "\"version\": 2", LCS_E_NEWER },
        { "\"game\": \"loc\"", "\"game\": \"sb\"", LCS_E_GAME },
        { "\"name\": \"Desert Fox\", \"author\"", "\"name\": \"   \", \"author\"", LCS_E_HEAD },
        { "\"author\": \"T\"", "\"author\": \"T\xE2\x80\xAE\"", LCS_E_HEAD },                 /* Bidi */
        { "\"leg b\": [20, 65, 40]", "\"legb\": [20, 65, 40]", LCS_E_ITEM },                 /* Teilname */
        { "\"FOOT\": \"factory\"", "\"FOOT\": \"factory\", \"Leg B\": [1, 1, 1]", LCS_E_ITEM }, /* doppelt (gross/klein) */
        { "[22, 80, 45]", "[22, 101, 45]", LCS_E_ITEM },
        { "[22, 80, 45]", "[22, -1, 45]", LCS_E_ITEM },
        { "[22, 80, 45]", "[22, 8.5, 45]", LCS_E_ITEM },
        { "[22, 80, 45]", "[22, 80]", LCS_E_ITEM },
        { "\"vt\": \"Vitzh\"", "\"vt\": \"Vitzh X\"", LCS_E_ITEM },
        { "\"vt\": \"Vitzh\"", "\"vt\": \"Vitzh\", \"vt_id\": 2", LCS_E_ITEM },
        { "\"pattern\": \"DESERT CAMO\"", "\"pattern\": \"DESERT CAMO\", \"pattern_id\": 1", LCS_E_ITEM },
        { "\"pattern\": \"DESERT CAMO\"", "\"pattern\": \"SNOW\"", LCS_E_ITEM },
        { "\"urban camo\"", "\"STANDARD\"", LCS_E_JSON },                                    /* doppelter Schluessel */
        { "\"urban camo\"", "\"Standard\"", LCS_E_ITEM },                                     /* doppeltes Pattern */
        { "\"FOOT\": \"factory\"", "\"FOOT\": \"werk\"", LCS_E_ITEM },
        { "\"x\": true}", "\"x\": true", LCS_E_JSON },
        { "\"schemes\": [", "\"schemes\": {", LCS_E_JSON },
        { "\"vt\": \"Vitzh\"", "\"vt\": \"\"", LCS_E_ITEM },
    };
    /* Menue-Schreibweise bitgleich (Formel VT_COLORS.md §2, Werte aus der Formel, keine Spieldaten) */
    {
        static const struct {
            int n;
            uint32_t bits;
        } kF[] = { { 0, 0x38d1b717u }, { 12, 0x3df5f6fdu }, { 22, 0x3e6161e5u }, { 50, 0x3f00068eu }, { 87, 0x3f5ebedfu },
                   { 100, 0x3f800347u } };
        for (i = 0; i < (int)(sizeof kF / sizeof kF[0]); i++) {
            const float f = lcs_n2f(kF[i].n);
            uint32_t b;
            memcpy(&b, &f, 4);
            if (b != kF[i].bits) WHY("n2f(%d) = %08x, expected %08x", kF[i].n, b, kF[i].bits);
        }
        for (i = 0; i <= 100; i++)
            if (lcs_f2n(lcs_n2f(i)) != i) WHY("round trip n=%d", i);
    }
    n = lcs_parse(kValid, sizeof kValid - 1, &d);
    if (n != LCS_OK) WHY("valid file refused: %s", d.detail);
    if (!why[0]) {
        if (d.ns != 2 || d.nl != 1 || d.s[0].vt != 0 || d.s[0].pattern != 3 || d.s[1].vt != LCS_ANY || d.s[1].pattern != 0 ||
            strcmp(d.gb, "https://gamebanana.com/mods/123456") != 0)
            WHY("fields: ns %d nl %d vt %d pat %d", d.ns, d.nl, d.s[0].vt, d.s[0].pattern);
        if (d.s[0].c.p[2].h != 20 || d.s[0].c.p[2].l != 65 || d.s[0].c.p[0].h != 22 || !d.s[0].c.p[3].fac || d.s[0].c.p[3].h)
            WHY("all/parts/factory per part");
        if (!d.l[0].pat[2].p[0].fac || !d.l[0].pat[1].p[0].fac || d.l[0].pat[1].p[9].h != 100 || d.l[0].pat[0].p[5].l != 2)
            WHY("livery: missing pattern/part = factory");
        if (d.unknown != 2) WHY("unknown keys counted: %d (expected 2)", d.unknown);
    }
    n = lcs_build(&d, out, sizeof out);
    if (n <= 0 || lcs_parse(out, (size_t)n, &d2) != LCS_OK || !lcs_same(&d, &d2)) WHY("round trip");
    n2 = lcs_build(&d2, out2, sizeof out2);
    if (n2 != n || memcmp(out, out2, (size_t)n)) WHY("build not byte-identical after re-reading");
    for (i = 0; i < n; i++)
        if ((unsigned char)out[i] >= 0x80) WHY("non-ASCII byte in written file");
    for (i = 0; i < (int)(sizeof kBad / sizeof kBad[0]); i++) {
        const int rc = t_variant(kBad[i].from, kBad[i].to);
        if (rc != kBad[i].rc) {
            WHY("variant %d (%s): rc %d, expected %d", i, kBad[i].to, rc, kBad[i].rc);
            bad++;
        }
    }
    /* leer, zu gross, zu viele Schemata, Fehler = alles leer */
    {
        static const char kEmpty[] = "{\"format\": \"steelbound-colors\", \"version\": 1, \"game\": \"loc\", \"name\": \"x\"}";
        if (lcs_parse(kEmpty, sizeof kEmpty - 1, &d) != LCS_E_EMPTY) WHY("no items refused");
    }
    memset(big, ' ', sizeof big);
    if (lcs_parse(big, LCS_MAX_BYTES + 1, &d) != LCS_E_TOOBIG || d.ns || d.name[0]) WHY("too big refused, doc empty");
    {
        size_t o = (size_t)_snprintf_s(big, sizeof big, _TRUNCATE,
                                       "{\"format\": \"steelbound-colors\", \"version\": 1, \"game\": \"loc\", \"name\": \"x\", \"schemes\": [");
        for (i = 0; i <= LCS_MAXS; i++)
            o += (size_t)_snprintf_s(big + o, sizeof big - o, _TRUNCATE, "%s{\"name\": \"s\"}", i ? "," : "");
        _snprintf_s(big + o, sizeof big - o, _TRUNCATE, "]}");
        if (lcs_parse(big, strlen(big), &d) != LCS_E_EMPTY) WHY("more than %d schemes refused", LCS_MAXS);
    }
    /* Schema ohne Teile = alles Werk */
    {
        static const char kFac[] =
            "{\"format\": \"steelbound-colors\", \"version\": 1, \"game\": \"loc\", \"name\": \"x\", \"schemes\": [{\"name\": \"s\"}]}";
        if (lcs_parse(kFac, sizeof kFac - 1, &d) != LCS_OK || !d.s[0].c.p[0].fac || !d.s[0].c.p[10].fac || d.s[0].vt != LCS_ANY)
            WHY("scheme without parts = factory everywhere (%s)", d.detail);
    }
    /* Rueckweisung: alles leer */
    if (t_variant("[22, 80, 45]", "[22, 101, 45]") == LCS_E_ITEM) {
        static char b2[4096];
        const char *p = strstr(kValid, "[22, 80, 45]");
        const size_t o = (size_t)(p - kValid);
        memcpy(b2, kValid, o);
        strcpy_s(b2 + o, sizeof b2 - o, "[22, 101, 45]");
        strcat_s(b2, sizeof b2, p + 12);
        lcs_parse(b2, strlen(b2), &d);
        if (d.ns || d.nl || d.name[0] || !strstr(d.detail, "scheme 1")) WHY("error leaves nothing behind (%s)", d.detail);
    }
    if (!why[0])
        GT_OK("74ae W897 format .sbcolors.json: menu write formula bit-identical (6 vectors) + round trip 0..100, valid file "
              "(all/parts/factory, livery with missing pattern = factory, unknown keys counted), byte-identical rebuild, ASCII "
              "only, 21 broken variants + empty/too big/too many refused with nothing left");
    else GT_FAIL("74ae W897 format", "%s", why);
}

/* ------------------------------------------------------------------ b Werkstabelle */
static void w897_rom(int *pass, int *fail)
{
    static uint8_t x[0x1000 + 0x40000];
    static hg_rom_t r, a, b;
    char why[300] = "";
    const uint32_t base = 0x10000, va = 0x251000, sz = 0x40000;
    wchar_t p[900];
    int vt, k;
    t_rom(&r);
    memset(x, 0, sizeof x);
    memcpy(x, "XBEH", 4);
    memcpy(x + 0x104, &base, 4);
    {
        const uint32_t ns = 1, sh = base + 0x200, raw = 0x1000;
        memcpy(x + 0x11C, &ns, 4);
        memcpy(x + 0x120, &sh, 4);
        memcpy(x + 0x200 + 4, &va, 4);
        memcpy(x + 0x200 + 8, &sz, 4);
        memcpy(x + 0x200 + 12, &raw, 4);
        memcpy(x + 0x200 + 16, &sz, 4);
    }
    memcpy(x + 0x1000 + (0x2811D0 - va), r.fac, sizeof r.fac);
    for (vt = 0; vt < HG_NVT; vt++)
        for (k = 0; k < HG_NPART; k++) {
            const uint32_t v = r.parts[vt][k];
            memcpy(x + 0x1000 + (0x251BD0 - va) + ((size_t)vt * HG_NPART + (size_t)k) * 4, &v, 4);
        }
    if (hg_rom_from_xbe(x, sizeof x, &a) != 0 || memcmp(a.fac, r.fac, sizeof r.fac) || memcmp(a.parts, r.parts, sizeof r.parts))
        WHY("table from XBE");
    {
        const uint32_t rsmall = 0x1000; /* Tabellen jenseits der Rohdaten (.bss) */
        memcpy(x + 0x200 + 16, &rsmall, 4);
        if (hg_rom_from_xbe(x, sizeof x, &b) == 0 || b.ok) WHY("table outside raw data accepted");
        memcpy(x + 0x200 + 16, &sz, 4);
    }
    {
        const float bad = 1.5f;
        memcpy(x + 0x1000 + (0x2811D0 - va) + 4, &bad, 4);
        if (hg_rom_from_xbe(x, sizeof x, &b) == 0) WHY("implausible value accepted");
        memcpy(x + 0x1000 + (0x2811D0 - va) + 4, r.fac[0][0] + 4, 4);
    }
    {
        const uint32_t two = 2;
        memcpy(x + 0x1000 + (0x251BD0 - va), &two, 4);
        if (hg_rom_from_xbe(x, sizeof x, &b) == 0) WHY("part flag 2 accepted");
    }
    if (hg_rom_from_xbe(x, 0x100, &b) == 0) WHY("short file accepted");
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\rom_test.bin", E.root);
    if (hg_rom_save(p, &a) != 0 || hg_rom_load(p, &b) != 0 || memcmp(a.fac, b.fac, sizeof a.fac)) WHY("cache round trip");
    {
        static uint8_t f[32000];
        const size_t n = t_get(p, f, sizeof f);
        f[100] ^= 1;
        t_put(p, f, n);
        if (hg_rom_load(p, &b) == 0) WHY("damaged cache accepted");
        DeleteFileW(p);
    }
    if (!why[0])
        GT_OK("74ae W897 factory table: read from a (synthetic) XBE via the section table, same bytes; refused outside raw "
              "data (.bss), implausible values, part flag 2, short file; local copy round trip, damaged copy refused");
    else GT_FAIL("74ae W897 factory table", "%s", why);
}

/* ------------------------------------------------------------------ c Piloten, Herkunft */
static void w897_pilots(int *pass, int *fail)
{
    static hg_rom_t r;
    static hg_ctx_t c;
    char why[300] = "", tag[16];
    wchar_t p[1000];
    int i;
    t_rom(&r);
    t_mkpilots(&r, 1);
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\steelbound_live.txt", E.hdd);
    t_put(p, "a17 Other Tag\r\na42 TESTER\r\na43 bad/tag\r\n", 39);
    if (!hg_live_tag(E.hdd, 42, tag) || strcmp(tag, "TESTER")) WHY("gamertag of account 42");
    if (hg_live_tag(E.hdd, 43, tag) || hg_live_tag(E.hdd, 99, tag) || hg_live_tag(E.hdd, 0, tag)) WHY("bad/missing tag refused");
    DeleteFileW(p);
    hg_ctx_load(&c, E.hdd, "TESTER", &r);
    if (c.np != 3 || c.p[0].mode != HG_MODE_CAMP || c.p[1].mode != HG_MODE_FREE || c.p[2].mode != HG_MODE_LINK ||
        strcmp(c.p[1].name, "BRAVO"))
        WHY("3 pilots (campaign, free, link): %d", c.np);
    hg_ctx_free(&c);
    hg_ctx_load(&c, E.hdd, "", &r);
    if (c.np != 1 || c.p[0].mode != HG_MODE_LINK) WHY("no gamertag: only System Link");
    hg_ctx_free(&c);
    hg_ctx_load(&c, E.hdd, "OTHER", &r);
    if (c.np != 1) WHY("other gamertag: only System Link (1 PC = 1 gamertag)");
    hg_ctx_free(&c);
    /* fremde Datei (Signatur) */
    {
        static uint8_t d[LWPF_SIZE];
        t_pilot_path(p, 1000, HG_MODE_CAMP);
        t_get(p, d, LWPF_SIZE);
        d[8] = 0x55;
        t_put(p, d, LWPF_SIZE);
        hg_ctx_load(&c, E.hdd, "TESTER", &r);
        if (c.np != 3 || !c.p[0].foreign || c.p[0].d) WHY("foreign file: listed, not loaded");
        hg_ctx_free(&c);
        d[8] = 0;
        t_put(p, d, LWPF_SIZE);
    }
    hg_ctx_load(&c, E.hdd, "TESTER", &r);
    /* Werk/eigen */
    if (hg_cell_origin(&c, 1, 0, 0, NULL) != HG_O_FACTORY || hg_cell_origin(&c, 1, 0, 3, NULL) != HG_O_OWN ||
        hg_cell_origin(&c, 1, 0, HG_SLOT_WS, NULL) != HG_O_OWN || hg_cell_origin(&c, 1, 1, HG_SLOT_WS, NULL) != HG_O_FACTORY)
        WHY("factory/own classification");
    /* Werkswert des eigenen Patterns (Scareface A1-Fall: Pattern-Wert statt Pattern 0) zaehlt auch als Werk */
    memcpy(hg_pat(c.p[2].d, 9, 2), r.fac[9][2], HG_ENT);
    if (!hg_pat_factory(&r, c.p[2].d, 9, 2) || hg_pat_factory(&r, c.p[1].d, 0, 1)) WHY("factory = pattern 0 or own pattern value");
    for (i = 0; i < 32; i++)
        if (hg_vt_has_sets(i) && !hg_sets_factory(c.p[0].d, i)) WHY("factory sets VT %d", i);
    hg_ctx_free(&c);
    if (!why[0])
        GT_OK("74ae W897 pilots: gamertag from steelbound_live.txt per account (bad/missing refused), campaign/free/link "
              "files of the current gamertag only, foreign signature listed but never loaded, factory = pattern-0 or own "
              "pattern value, own colors/sets detected, factory sets of all VTs");
    else GT_FAIL("74ae W897 pilots", "%s", why);
}

/* ------------------------------------------------------------------ d Schreiben, Undo */
static int t_diff_outside(const uint8_t *a, const uint8_t *b, size_t lo, size_t hi) /* Bytes ausserhalb [lo,hi) */
{
    size_t i;
    int n = 0;
    for (i = 0; i < LWPF_SIZE; i++)
        if ((i < lo || i >= hi) && a[i] != b[i]) n++;
    return n;
}

static void w897_write(int *pass, int *fail)
{
    static hg_rom_t r;
    static hg_ctx_t c;
    static uint8_t org[3][LWPF_SIZE], cur[LWPF_SIZE];
    static lcs_doc_t cd;
    hg_tx_t t;
    hg_step_t st[16];
    hg_undo_res ur;
    char why[300] = "", err[200];
    wchar_t p[1000];
    int i, k, rc, ns;
    lcs_pat sch;
    t_rom(&r);
    t_mkpilots(&r, 1);
    for (i = 0; i < 3; i++) {
        t_pilot_path(p, 1000, i);
        t_get(p, org[i], LWPF_SIZE);
    }
    hg_ctx_load(&c, E.hdd, "TESTER", &r);
    memset(&sch, 0, sizeof sch);
    for (k = 0; k < HG_NPART; k++) sch.p[k].h = 22, sch.p[k].l = 87, sch.p[k].s = (uint8_t)(12 + k);
    sch.p[3].fac = 1, sch.p[3].h = sch.p[3].l = sch.p[3].s = 0;
    /* Schema in Pattern 3 (DESERT) von 2 Piloten, VTs 0/7/14 (Pick): BRAVO VT 0 hat eigene Farben -> bleibt */
    hg_tx_begin(&c, &t);
    for (i = 1; i < 3; i++) {
        const int vts[3] = { 0, 7, 14 };
        for (k = 0; k < 3; k++) hg_tx_pattern(&c, &t, i, vts[k], 3, &sch, 0, HG_O_MOD, "col:gb1-2", "Desert Fox");
    }
    if (t.changes != 5 || t.skipped != 1) WHY("pick VTs x 2 pilots: changes %d skipped %d (5/1)", t.changes, t.skipped);
    rc = hg_commit(&c, &t, "step 1", err, sizeof err);
    hg_tx_end(&t);
    if (rc != 0) WHY("commit 1: %d %s", rc, err);
    t_pilot_path(p, 1000, HG_MODE_LINK);
    t_get(p, cur, LWPF_SIZE);
    {
        const size_t lo = LWPF_HDR + HG_COL_OFF, hi = LWPF_HDR + HG_COL_OFF + HG_NVT * HG_NPAT * HG_ENT;
        float f[3];
        uint32_t bits;
        if (t_diff_outside(org[2], cur, lo, hi)) WHY("bytes outside the color table changed");
        if (memcmp(cur, org[2], LWPF_HDR)) WHY("header changed");
        memcpy(f, hg_patc(cur, 7, 3) + 2 * 12, 12);
        memcpy(&bits, &f[0], 4);
        if (bits != 0x3e6161e5u) WHY("H 22 not written like the menu (%08x)", bits);
        if (memcmp(hg_patc(cur, 7, 3) + 3 * 12, r.fac[7][3] + 3 * 12, 12)) WHY("factory part = factory value of VT/pattern");
        if (memcmp(hg_patc(cur, 7, 2), org[2] + (hg_patc(cur, 7, 2) - cur), HG_ENT) || memcmp(hg_patc(cur, 8, 3), org[2] + (hg_patc(cur, 8, 3) - cur), HG_ENT))
            WHY("other patterns/VTs unchanged");
    }
    if (hg_cell_origin(&c, 2, 7, 3, NULL) != HG_O_MOD || hg_cell_origin(&c, 1, 0, 3, NULL) != HG_O_OWN)
        WHY("origin after apply: mod / own kept");
    /* Overwrite */
    hg_tx_begin(&c, &t);
    hg_tx_pattern(&c, &t, 1, 0, 3, &sch, 1, HG_O_MOD, "col:gb1-2", "Desert Fox");
    if (t.changes != 1 || t.skipped) WHY("overwrite own colors with the tick");
    hg_commit(&c, &t, "step 2", err, sizeof err);
    hg_tx_end(&t);
    /* Livery (4 Patterns) auf VT 5 */
    memset(&cd, 0, sizeof cd);
    hg_tx_begin(&c, &t);
    for (k = 0; k < HG_NPAT; k++) {
        lcs_pat lp = sch;
        lp.p[0].h = (uint8_t)(10 * k);
        hg_tx_pattern(&c, &t, 2, 5, k, &lp, 0, HG_O_GAME, "col:local-1", "Livery");
    }
    if (t.changes != 4) WHY("livery: 4 patterns (%d)", t.changes);
    hg_commit(&c, &t, "step 3", err, sizeof err);
    hg_tx_end(&t);
    /* Waffensaetze: nur VT 3 mit Zuordnung (Typ B des Pakets -> eigener A, C behalten) */
    {
        lwp_entry e[3], b;
        int ok[3];
        hg_sets_read(org[1], 6, e, ok); /* BRAVO VT 6 aus der Testtabelle = gueltig */
        b = e[1];
        b.vt = 6;
        b.type = 0;
        hg_tx_begin(&c, &t);
        if (hg_tx_set(&c, &t, 2, &b) != 1) WHY("set B -> own A");
        hg_tx_ws_origin(&c, &t, 2, 6, HG_O_MOD, "ws:gb3-4", "Pack (part)");
        hg_commit(&c, &t, "step 4", err, sizeof err);
        hg_tx_end(&t);
        hg_sets_read(c.p[2].d, 6, e, ok);
        if (!ok[0] || memcmp(e[0].w, b.w, 6) || hg_cell_origin(&c, 2, 6, HG_SLOT_WS, NULL) != HG_O_MOD) WHY("type mapping B -> A");
        {
            lwp_entry f0[3];
            int fk[3];
            hg_sets_read(org[2], 6, f0, fk);
            if (memcmp(e[2].w, f0[2].w, 6)) WHY("type C kept");
        }
        t_pilot_path(p, 1000, HG_MODE_LINK);
        t_get(p, cur, LWPF_SIZE);
        if (t_diff_outside(org[2], cur, LWPF_HDR + HG_COL_OFF, LWPF_HDR + LWP_OFF + 32 * LWP_VT_BYTES)) WHY("bytes outside colors/sets");
        if (memcmp(cur + LWPF_HDR + LWP_OFF + 6 * LWP_VT_BYTES + 3 * 24, org[2] + LWPF_HDR + LWP_OFF + 6 * LWP_VT_BYTES + 3 * 24, 24))
            WHY("CUSTOM set unchanged");
    }
    /* Reset: VT 7 (alle Patterns + Saetze), dann ganzer Pilot */
    hg_tx_begin(&c, &t);
    for (k = 0; k < HG_NPAT; k++) hg_tx_pattern_reset(&c, &t, 2, 7, k);
    hg_tx_ws_reset(&c, &t, 2, 7);
    if (t.changes != 1) WHY("reset VT 7: 1 change (%d)", t.changes);
    hg_commit(&c, &t, "step 5", err, sizeof err);
    hg_tx_end(&t);
    if (!hg_pat_factory(&r, c.p[2].d, 7, 3) || hg_cell_origin(&c, 2, 7, 3, NULL) != HG_O_FACTORY) WHY("reset to factory");
    /* geaendert seit dem Lesen -> nichts schreiben */
    {
        t_pilot_path(p, 1000, HG_MODE_LINK);
        t_get(p, cur, LWPF_SIZE);
        cur[LWPF_HDR + 0x8000] ^= 1;
        t_put(p, cur, LWPF_SIZE);
        hg_tx_begin(&c, &t);
        hg_tx_pattern(&c, &t, 2, 10, 0, &sch, 1, HG_O_MOD, "x", "x");
        rc = hg_commit(&c, &t, "step x", err, sizeof err);
        hg_tx_end(&t);
        if (rc != -1) WHY("file changed since reading: not written (%d)", rc);
        cur[LWPF_HDR + 0x8000] ^= 1;
        t_put(p, cur, LWPF_SIZE);
    }
    /* 7 weitere Schritte -> 12 Schritte im Verlauf */
    for (i = 0; i < 7; i++) {
        lcs_pat lp = sch;
        lp.p[1].l = (uint8_t)(20 + i);
        hg_tx_begin(&c, &t);
        hg_tx_pattern(&c, &t, 0, 20 + i, 0, &lp, 1, HG_O_FILE, "col:local-9", "Step");
        {
            char lab[40];
            _snprintf_s(lab, sizeof lab, _TRUNCATE, "extra %d", i);
            hg_commit(&c, &t, lab, err, sizeof err);
        }
        hg_tx_end(&t);
        Sleep(i == 6 ? 0 : 0);
    }
    ns = hg_hist(E.hdd, st, 16);
    if (ns != 12 || strcmp(st[0].label, "extra 6") != 0) WHY("history: %d steps, newest '%s'", ns, ns ? st[0].label : "");
    /* einmal "seitdem gespielt": Datei aendern -> Undo laesst sie */
    for (i = 0; i < 12; i++) {
        rc = hg_undo(E.hdd, NULL, &ur, err, sizeof err);
        if (rc != 0) {
            WHY("undo %d: %d %s", i, rc, err);
            break;
        }
    }
    for (i = 0; i < 3; i++) {
        t_pilot_path(p, 1000, i);
        t_get(p, cur, LWPF_SIZE);
        if (memcmp(cur, org[i], LWPF_SIZE)) WHY("after 12 undos pilot %d bit-identical to the start", i);
    }
    if (hg_undo(E.hdd, NULL, &ur, err, sizeof err) != 1) WHY("13th undo: nothing left");
    {
        hg_orig_t o[8];
        if (hg_orig_load(E.hdd, o, 8) != 0) WHY("origins back to empty");
    }
    hg_ctx_free(&c);
    /* Undo laesst eine seitdem gespielte Datei */
    hg_ctx_load(&c, E.hdd, "TESTER", &r);
    hg_tx_begin(&c, &t);
    hg_tx_pattern(&c, &t, 2, 0, 0, &sch, 1, HG_O_MOD, "x", "x");
    hg_commit(&c, &t, "played after", err, sizeof err);
    hg_tx_end(&t);
    t_pilot_path(p, 1000, HG_MODE_LINK);
    t_get(p, cur, LWPF_SIZE);
    cur[LWPF_HDR + 0x9000] ^= 1;
    t_put(p, cur, LWPF_SIZE);
    rc = hg_undo(E.hdd, NULL, &ur, err, sizeof err);
    {
        static uint8_t c2[LWPF_SIZE];
        t_get(p, c2, LWPF_SIZE);
        if (rc != 0 || ur.changed != 1 || ur.written != 0 || memcmp(c2, cur, LWPF_SIZE)) WHY("undo keeps a file played since");
    }
    hg_ctx_free(&c);
    if (!why[0])
        GT_OK("74ae W897 write: scheme into DESERT of 2 pilots x 3 picked VTs (5 written, own colors kept), only color bytes "
              "change (header, sets, other patterns/VTs same), H 22 bit-identical to the menu, factory part = factory value; "
              "overwrite with tick; livery = 4 patterns; pack type B -> own A (C kept, CUSTOM unchanged); reset VT; file "
              "changed since reading not written; 12-step history undone one by one back to bit-identical files; undo keeps a "
              "file played since");
    else GT_FAIL("74ae W897 write/undo", "%s", why);
}

/* ------------------------------------------------------------------ e Sammlung */
static void w897_coll(int *pass, int *fail)
{
    static hg_item_t it[64];
    static lcs_doc_t cd;
    static lml_entry_t e, e2;
    static char buf[LML_ENTRY_MAX];
    char why[300] = "", root[1100], id[LML_ID_MAX], msg[300];
    wchar_t p[1000];
    int n, i, kind, kinds = 0, srcs = 0, inc = -1;
    t_mods_root(root, sizeof root);
    if (!root[0]) {
        GT_FAIL("74ae W897 collection", "%s", "no mods root");
        return;
    }
    t_coll(root);
    n = hg_coll_scan(root, E.table, it, 64);
    for (i = 0; i < n; i++) {
        kinds |= 1 << it[i].kind;
        srcs |= 1 << it[i].src;
        if (it[i].src == HG_SRC_INCL) inc = i;
    }
    if (n != 7 || kinds != ((1 << HG_K_WS) | (1 << HG_K_COL) | (1 << HG_K_LIV)) || srcs != 0x1F || inc != n - 1)
        WHY("scan: %d items, kinds %x, origins %x, included last %d", n, kinds, srcs, inc);
    /* entry.json: neue Art/Herkunft/Beschreibung, verbotene Kombinationen */
    memset(&e, 0, sizeof e);
    e.kind = LML_K_COLORS, e.loc = 1, e.src = LML_SRC_GAME, e.added = 1765000000;
    strcpy_s(e.name, sizeof e.name, "BRAVO \xC2\xB7 Vitzh");
    strcpy_s(e.desc, sizeof e.desc, "Sand tones.");
    if (lml_entry_build(&e, buf, sizeof buf) < 0 || lml_entry_parse(buf, strlen(buf), &e2) != LML_OK || strcmp(e2.desc, e.desc) ||
        e2.src != LML_SRC_GAME || e2.kind != LML_K_COLORS)
        WHY("entry.json colors/game/description round trip");
    e.kind = LML_K_CONTROLS;
    if (lml_entry_valid(&e)) WHY("controls saved from game refused");
    e.kind = LML_K_COLORS, e.mod_id = 5;
    if (lml_entry_valid(&e)) WHY("game entry with GameBanana id refused");
    e.mod_id = 0;
    strcpy_s(e.desc, sizeof e.desc, "bad\x01");
    if (lml_entry_valid(&e)) WHY("control char in description refused");
    /* Umbenennen je Herkunft */
    for (i = 0; i < n; i++) {
        const int r = hg_coll_rename(root, &it[i], "Renamed", "New text", 2, 7);
        const int want = it[i].src == HG_SRC_GAME || it[i].src == HG_SRC_MADE || it[i].src == HG_SRC_FILE;
        if ((r == 0) != want) WHY("rename %s (src %d): %d", it[i].e.name, it[i].src, r);
    }
    n = hg_coll_scan(root, E.table, it, 64);
    for (i = 0; i < n; i++) {
        if (it[i].src == HG_SRC_MADE) {
            if (strcmp(it[i].e.name, "Renamed") || strcmp(it[i].e.desc, "New text") || hg_coll_load_cs(root, &it[i], &cd) ||
                cd.s[0].pattern != 2 || cd.s[0].vt != 7 || strcmp(cd.s[0].name, "Renamed"))
                WHY("rename made: name/description/pattern/VT in entry and file");
        }
        if (it[i].src == HG_SRC_MOD && !strcmp(it[i].e.name, "Renamed")) WHY("mod renamed");
    }
    /* Import: Farben + Waffensaetze, kaputte Datei */
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\imp.sbcolors.json", E.root);
    t_put(p, kValid, sizeof kValid - 1);
    if (hg_coll_import(root, p, id, sizeof id, &kind, msg, sizeof msg) != 0 || kind != HG_K_COL) WHY("import colors: %s", msg);
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\imp.sbloadout.json", E.root);
    t_put(p, k_lwj_fix_json, strlen(k_lwj_fix_json));
    if (hg_coll_import(root, p, id, sizeof id, &kind, msg, sizeof msg) != 0 || kind != HG_K_WS) WHY("import weapon sets: %s", msg);
    t_put(p, kValid, 40);
    if (hg_coll_import(root, p, id, sizeof id, &kind, msg, sizeof msg) == 0) WHY("broken file imported");
    n = hg_coll_scan(root, E.table, it, 64);
    if (n != 9) WHY("after import: %d items (9)", n);
    /* Entfernen; W930 (#272): Mitgeliefertes ist nicht entfernbar, eine alte Ausblend-Liste (W895 hangar_hidden.txt)
     * wird nicht mehr gelesen - der fruehere ausgeblendete Eintrag ist wieder da */
    for (i = 0; i < n; i++)
        if (it[i].src == HG_SRC_INCL && (hg_coll_removable(&it[i]) || hg_coll_remove(root, &it[i]) != -1))
            WHY("included removable");
    _snwprintf_s(p, 1000, _TRUNCATE, L"%S/hangar_hidden.txt", root);
    t_put(p, "incl:community\n", 15);
    if (hg_coll_scan(root, E.table, it, 64) != 9) WHY("legacy hidden list hides included");
    DeleteFileW(p);
    for (i = 0; i < n; i++)
        if (it[i].src == HG_SRC_FILE && it[i].kind == HG_K_WS) hg_coll_remove(root, &it[i]);
    if (hg_coll_scan(root, E.table, it, 64) != 8) WHY("remove");
    /* Pfadregel: Art-Ordner als Verzeichnis-Link wird nicht gelesen */
    {
        char cdir[1200], tgt[1200];
        wchar_t wc[1200], wt[1200];
        _snprintf_s(cdir, sizeof cdir, _TRUNCATE, "%s\\colors", root);
        _snprintf_s(tgt, sizeof tgt, _TRUNCATE, "%s\\colors_moved", root);
        u8_to_w(cdir, wc, 1200);
        u8_to_w(tgt, wt, 1200);
        if (MoveFileW(wc, wt)) {
            wchar_t cmd[2600];
            STARTUPINFOW si;
            PROCESS_INFORMATION pi;
            memset(&si, 0, sizeof si);
            si.cb = sizeof si;
            _snwprintf_s(cmd, 2600, _TRUNCATE, L"cmd.exe /c mklink /J \"%s\" \"%s\"", wc, wt);
            if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
                WaitForSingleObject(pi.hProcess, 10000);
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
            }
            if (GetFileAttributesW(wc) != INVALID_FILE_ATTRIBUTES && (GetFileAttributesW(wc) & FILE_ATTRIBUTE_REPARSE_POINT)) {
                int nc = 0;
                n = hg_coll_scan(root, E.table, it, 64);
                for (i = 0; i < n; i++) nc += it[i].lkind == LML_K_COLORS;
                if (nc) WHY("colors behind a junction read (%d)", nc);
                RemoveDirectoryW(wc);
            } else {
                printf("    (74ae W897 junction part skipped: no junction in this build)\n");
            }
            MoveFileW(wt, wc);
        }
    }
    if (!why[0])
        GT_OK("74ae W897 collection: 3 kinds x 5 origins (included last), entry.json kind colors + origin game/made + "
              "description round trip, forbidden combinations refused; rename only game/made/imported (name, description, "
              "pattern, VT in entry and file); import colors/weapon sets as Imported, broken file refused; included not removable "
              "(W930, legacy hidden list ignored); remove; kind folder behind a junction not read");
    else GT_FAIL("74ae W897 collection", "%s", why);
}

/* ------------------------------------------------------------------ f Fenster (offscreen) */
static int t_layout_ok(char *why, size_t cap, const char *what)
{
    const int n = hangar_test_nhit();
    int i, k;
    for (i = 0; i < n; i++) {
        int id, id2;
        const RECT *a = hangar_test_hitr(i, &id);
        if (id == T_BLOCK || id == T_DD_CLOSE || id == T_TIP || id == T_SCROLLBAR) continue;
        if (a->left < 0 || a->top < 0 || a->right > 4000 || a->bottom > 3000 || a->right <= a->left || a->bottom <= a->top) {
            _snprintf_s(why, cap, _TRUNCATE, "%s: hit %d (id %d) outside", what, i, id);
            return 0;
        }
        for (k = i + 1; k < n; k++) {
            const RECT *b = hangar_test_hitr(k, &id2);
            RECT x;
            if (id2 == T_BLOCK || id2 == T_DD_CLOSE || id2 == T_TIP || id2 == T_SCROLLBAR) continue;
            /* verschachtelte Treffer (Zeile + Zelle darin) sind erlaubt, Ueberlappung nebeneinander nicht */
            if (IntersectRect(&x, a, b) && !EqualRect(&x, a) && !EqualRect(&x, b) && (x.right - x.left) > 2 && (x.bottom - x.top) > 2) {
                _snprintf_s(why, cap, _TRUNCATE, "%s: hits %d (id %d) and %d (id %d) overlap", what, i, id, k, id2);
                return 0;
            }
        }
    }
    return 1;
}

static void w897_window(int *pass, int *fail)
{
    static const int kSz[3][2] = { { 1366, 768 }, { 1920, 1080 }, { 2560, 1440 } };
    static const int kDpi[3] = { 96, 120, 144 };
    char why[400] = "", root[1100];
    int s, d, v, en;
    RECT r, r2;
    t_mods_root(root, sizeof root);
    /* Ansichten in drei Groessen und drei DPI (Groesse mit DPI skaliert wie ein echtes Fenster) */
    for (s = 0; s < 3 && !why[0]; s++)
        for (d = 0; d < 3 && !why[0]; d++)
            for (v = 0; v < 6 && !why[0]; v++) { /* Pilots, Collection, Paint shop, Weapon shop, Share packs, W928 Insignia */
                char w[80];
                const int W = MulDiv(kSz[s][0], kDpi[d], 96), Hh = MulDiv(kSz[s][1], kDpi[d], 96);
                hangar_render_off(v, NULL, W, Hh, kDpi[d], NULL);
                if (v == 0) hangar_test_click(T_CELL, 0 * 8 + 3);
                _snprintf_s(w, sizeof w, _TRUNCATE, "view %d %dx%d @%d", v, W, Hh, kDpi[d]);
                if (!t_layout_ok(why, sizeof why, w)) break;
                if (!hangar_test_hit(T_UNDO, 0, &r, NULL) || r.right > W || r.bottom > Hh) WHY("%s: undo in footer", w);
                if (!hangar_test_hit(T_NAV, 4, NULL, NULL) || !hangar_test_hit(T_HELP, 0, NULL, NULL)) WHY("%s: nav/help", w);
            }
    /* Klickweg: Pattern waehlen -> Apply color scheme -> Pilot -> Preview -> Apply -> Undo */
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    hangar_test_click(T_PILOT, 2); /* AAA (System Link) */
    hangar_test_click(T_CELL, 0 * 8 + 2);
    if (*(int *)hangar_test_state(11) != 2 || *(int *)hangar_test_state(10) != 0) WHY("cell selects VT/pattern");
    if (!hangar_test_hit(T_A_COL, 2, NULL, &en) || !en) WHY("apply color scheme offered");
    hangar_test_click(T_A_COL, 2);
    if (*(int *)hangar_test_state(6) != 1) WHY("apply dialog open (%d)", *(int *)hangar_test_state(6));
    hangar_test_click(T_D_OK, 0); /* Preview */
    {
        wchar_t p[1000];
        static uint8_t before[LWPF_SIZE], after[LWPF_SIZE];
        t_pilot_path(p, 1000, HG_MODE_LINK);
        t_get(p, before, LWPF_SIZE);
        hangar_test_click(T_D_OK, 0); /* Apply */
        t_get(p, after, LWPF_SIZE);
        if (!memcmp(before, after, LWPF_SIZE)) WHY("apply wrote nothing (%s)", (char *)hangar_test_state(5));
        if (*(int *)hangar_test_state(6) != 0 || !*(int *)hangar_test_state(18)) WHY("dialog closed, undo offered");
        hangar_test_click(T_UNDO, 0);
        t_get(p, after, LWPF_SIZE);
        if (memcmp(before, after, LWPF_SIZE)) WHY("undo button restores the file");
    }
    /* Waffensaetze: Apply weapon sets... (nur dieser VT, Typ-Zuordnung ueber die Auswahlliste) */
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    hangar_test_click(T_PILOT, 2); /* AAA: Vitzh ab Werk */
    hangar_test_click(T_VTROW, 0);
    hangar_test_click(T_A_WS, 0); /* erster Waffensatz-Eintrag (BRAVO-Saetze, enthaelt Vitzh) */
    if (*(int *)hangar_test_state(6) != 1) WHY("ws apply dialog");
    {
        const hg_ctx_t *c = (const hg_ctx_t *)hangar_test_state(3);
        lwp_entry e0[3], e1[3], pk[3];
        int k0[3], k1[3], kp[3];
        wchar_t p[1000];
        static uint8_t f0[LWPF_SIZE], fb[LWPF_SIZE];
        hg_sets_read(c->p[2].d, 0, e0, k0);
        t_pilot_path(p, 1000, HG_MODE_FREE); /* BRAVO-Datei = Quelle der Saetze */
        t_get(p, fb, LWPF_SIZE);
        hg_sets_read(fb, 0, pk, kp);
        t_pilot_path(p, 1000, HG_MODE_LINK);
        t_get(p, f0, LWPF_SIZE);
        /* Keep/Pack-Typ: eigener Typ A behaelt, eigener C bekommt den Typ A des Pakets */
        hangar_test_click(T_AP_WSFROM, 0);
        if (!*(int *)hangar_test_state(19) || hangar_test_dd_n() != 4) WHY("type list: keep + 3 pack types");
        hangar_test_dd_pick(0);
        hangar_test_click(T_AP_WSFROM, 2);
        hangar_test_dd_pick(1);
        hangar_test_click(T_D_OK, 0);
        hangar_test_click(T_D_OK, 0);
        c = (const hg_ctx_t *)hangar_test_state(3);
        hg_sets_read(c->p[2].d, 0, e1, k1);
        if (memcmp(e1[0].w, e0[0].w, 6) || e1[0].tank != e0[0].tank) WHY("keep current: own type A unchanged");
        if (!k1[2] || memcmp(e1[2].w, pk[0].w, 6) || memcmp(e1[1].w, pk[1].w, 6)) WHY("pack type A -> own C, B -> B");
        if (hg_cell_origin(c, 2, 0, HG_SLOT_WS, NULL) != HG_O_GAME) WHY("weapon sets marked with the item origin");
        hangar_test_click(T_UNDO, 0);
        {
            static uint8_t f1[LWPF_SIZE];
            t_get(p, f1, LWPF_SIZE);
            if (memcmp(f0, f1, LWPF_SIZE)) WHY("undo weapon sets bit-identical");
        }
    }
    /* Reset VT to factory (Dialog): BRAVO Vitzh hat eigene Farben und Saetze -> alles Werk, Undo bitgleich */
    {
        wchar_t p[1000];
        static uint8_t f0[LWPF_SIZE], f1[LWPF_SIZE];
        const hg_ctx_t *c;
        t_pilot_path(p, 1000, HG_MODE_FREE);
        t_get(p, f0, LWPF_SIZE);
        hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
        hangar_test_click(T_PILOT, 1);
        hangar_test_click(T_VTROW, 0);
        hangar_test_click(T_RESET_VT, 0);
        if (*(int *)hangar_test_state(6) != 2) WHY("reset dialog");
        hangar_test_click(T_D_OK, 0);
        c = (const hg_ctx_t *)hangar_test_state(3);
        if (hg_cell_origin(c, 1, 0, 1, NULL) != HG_O_FACTORY || hg_cell_origin(c, 1, 0, 3, NULL) != HG_O_FACTORY ||
            hg_cell_origin(c, 1, 0, HG_SLOT_WS, NULL) != HG_O_FACTORY || hg_cell_origin(c, 1, 6, HG_SLOT_WS, NULL) != HG_O_OWN)
            WHY("reset VT: Vitzh factory, other VTs unchanged");
        hangar_test_click(T_UNDO, 0);
        t_get(p, f1, LWPF_SIZE);
        if (memcmp(f0, f1, LWPF_SIZE)) WHY("undo reset bit-identical");
    }
    /* New pilots: Waffensaetze aus der Sammlung fuer neue Piloten (W892-Konfiguration + loc_wpreset), Undo stellt zurueck */
    {
        static lwj_doc_t a0, a1;
        const int on0 = g_loc_wpreset, k0 = wpx_active(&a0);
        int k1;
        hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
        hangar_test_click(T_PILOT, -1);
        if (!hangar_test_hit(T_NEWP_CHANGE, 0, NULL, &en) || !en) WHY("new pilots: Change... offered");
        hangar_test_click(T_NEWP_CHANGE, 0);
        hangar_test_click(T_AP_WSSCOPE, 1); /* alle VTs des Eintrags */
        hangar_test_click(T_D_OK, 0);
        hangar_test_click(T_D_OK, 0);
        k1 = wpx_active(&a1);
        if (!g_loc_wpreset || k1 != 1 || a1.n < 3)
            WHY("new pilots: own default active (%d, %d sets, on %d: %.120s)", k1, a1.n, g_loc_wpreset, (char *)hangar_test_state(5));
        hangar_test_click(T_UNDO, 0);
        k1 = wpx_active(&a1);
        if (g_loc_wpreset != on0 || k1 != k0 || a1.n != a0.n) WHY("new pilots: undo restores the previous default");
    }
    /* Nur lesen, solange LoC laeuft */
    g_hg_test_running = 1;
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    hangar_test_click(T_PILOT, 1);
    hangar_test_click(T_VTROW, 0);
    if (!*(int *)hangar_test_state(13)) WHY("read-only flag");
    if (!hangar_test_hit(T_A_WS, 0, NULL, &en) || en) WHY("apply grey while LoC runs");
    if (!hangar_test_hit(T_UNDO, 0, NULL, &en) || en) WHY("undo grey while LoC runs");
    if (!hangar_test_hit(T_SAVE_LIV, 0, NULL, &en) || !en) WHY("save to collection still allowed (reads only)");
    g_hg_test_running = 0;
    /* Details: Pattern speichern -> Sammlung (Saved from game), Zelle bekommt die Herkunft */
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    hangar_test_click(T_PILOT, 1);
    hangar_test_click(T_CELL, 0 * 8 + 1);
    hangar_test_click(T_SAVE_PAT, 1);
    if (*(int *)hangar_test_state(6) != 3) WHY("details dialog");
    hangar_test_click(T_D_OK, 0);
    {
        const hg_ctx_t *c = (const hg_ctx_t *)hangar_test_state(3);
        if (hg_cell_origin(c, 1, 0, 1, NULL) != HG_O_GAME) WHY("saved pattern marked 'saved from game'");
        if (strncmp((char *)hangar_test_state(14), "col:", 4)) WHY("new item selected");
    }
    /* Collection: Segmente, Suche, Detail */
    hangar_render_off(1, NULL, 1920, 1080, 96, NULL);
    hangar_test_click(T_C_KIND, 3);
    {
        const int ni = *(int *)hangar_test_state(7);
        const hg_item_t *it = (const hg_item_t *)hangar_test_state(8);
        int i, vis = 0;
        for (i = 0; i < ni; i++) vis += hangar_test_hit(T_C_ITEM, i, NULL, NULL) ? (it[i].kind == HG_K_LIV ? 1 : 100) : 0;
        if (vis < 1 || vis >= 100) WHY("segment liveries shows only liveries (%d)", vis);
    }
    hangar_test_click(T_C_KIND, 0);
    hangar_test_click(T_C_ORIGIN, 5);
    /* W930 (#272): Detail eines mitgelieferten Eintrags ohne Entfernen/Ausblenden */
    if (!hangar_test_hit(T_C_APPLY, -999, &r2, NULL) || hangar_test_hit(T_C_REMOVE, -999, NULL, NULL))
        WHY("included: detail %d, Remove offered %d (items %d)", hangar_test_hit(T_C_APPLY, -999, NULL, NULL),
            hangar_test_hit(T_C_REMOVE, -999, NULL, NULL), hangar_test_hit(T_C_ITEM, -999, NULL, NULL));
    /* echtes Fenster (ausserhalb des Bildschirms, ohne Aktivieren): Zeichnen, Klick, DPI-Wechsel, Suchfeld */
    {
        HWND hw = hangar_test_window(1), e;
        if (!hw) {
            WHY("window offscreen");
        } else {
            RECT a, b;
            RedrawWindow(hw, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            e = GetDlgItem(hw, 101);
            if (!e || !IsWindowVisible(e)) WHY("search field placed in the collection toolbar");
            SetWindowTextW(e, L"desert");
            if (strcmp((char *)hangar_test_state(17), "desert")) WHY("search field -> filter");
            SetWindowTextW(e, L"");
            hangar_test_hit(T_NAV, 0, &a, NULL);
            SendMessageW(hw, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM((a.left + a.right) / 2, (a.top + a.bottom) / 2));
            SendMessageW(hw, WM_LBUTTONUP, 0, MAKELPARAM((a.left + a.right) / 2, (a.top + a.bottom) / 2));
            RedrawWindow(hw, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            if (*(int *)hangar_test_state(12) != 0 || IsWindowVisible(e)) WHY("click on Pilots in the real window");
            hangar_test_hit(T_UNDO, 0, &a, NULL);
            GetWindowRect(hw, &b);
            SendMessageW(hw, WM_DPICHANGED, MAKEWPARAM(144, 144), (LPARAM)&b);
            RedrawWindow(hw, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            hangar_test_hit(T_UNDO, 0, &b, NULL);
            if ((b.bottom - b.top) * 2 != (a.bottom - a.top) * 3) WHY("DPI change 96 -> 144 scales the layout (%ld -> %ld)", a.bottom - a.top, b.bottom - b.top);
            if (!is_offscreen(hw)) WHY("test window stays off screen");
            hangar_close();
            if (IsWindow(hw)) WHY("window closed");
        }
    }
    /* Tools-Karte: nur der Hangar-Knopf, alte VT-Knoepfe weg */
    loctab_set_game(LGAME_LOC);
    if (!ui_visible_on(ui_find(ID_LOC_HANGAR), P_TOOLS) || ui_find(ID_LOC_WPAPPLY) || ui_find(ID_LOC_WPIMPORT) || ui_find(ID_LOC_WPPACK))
        WHY("tools: Hangar card replaces the VT configuration card");
    loctab_set_game(LGAME_SB);
    if (ui_visible_on(ui_find(ID_LOC_HANGAR), P_TOOLS)) WHY("Hangar hidden in SB");
    loctab_set_game(LGAME_LOC);
    hangar_close();
    (void)root;
    if (!why[0])
        GT_OK("74ae W897 window: 5 views x 1366/1920/2560 x 100/125/150 % - hits inside, no overlapping controls, undo in the "
              "footer; cell -> Apply color scheme -> Preview -> Apply writes, Undo last apply restores bit-identically; weapon "
              "sets Keep/Pack type list; read-only while LoC runs (apply/undo grey, saving allowed); Save to collection marks "
              "'saved from game'; collection segments; included = Hide; Tools shows only the Hangar card (not in SB)");
    else GT_FAIL("74ae W897 window", "%s", why);
}

/* ------------------------------------------------------------------ 74af: Teil 2b */
#define GT_PASS(name, ...)                                              \
    do {                                                                \
        char okm_[700];                                                 \
        _snprintf_s(okm_, sizeof okm_, _TRUNCATE, __VA_ARGS__);         \
        printf("PASS %s: %s\n", name, okm_);                            \
        (*pass)++;                                                      \
    } while (0)
static uint32_t t_bits(float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

/* Tabelle fuer neue Piloten (loc_colors_rule.h, dieselbe Regel liest der Client) */
static void w897_rule(int *pass, int *fail)
{
    static uint8_t blk[0x131F0], ref[0x131F0];
    static hg_rom_t r;
    static const char *kBad[] = {
        "32 0 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1",       /* VT 32 */
        "0 4 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1",        /* Pattern 4 */
        "0 0 101 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1",      /* Wert 101 */
        "0 0 -2 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1",       /* -2 */
        "0 0 -1 -1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1",      /* Teil halb Werk */
        "0 0 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1",            /* zu wenig */
        "0 0 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 9",      /* zu viel */
        "0 0 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 x",        /* kein Wert */
        "a 0 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1",
    };
    char why[300] = "", line[LCR_LINE];
    lcr_entry e, e2, tab[LCR_MAXE];
    wchar_t p[900];
    char nm[96];
    int i, k, n;
    t_rom(&r);
    /* Rundweg */
    memset(&e, 0, sizeof e);
    e.vt = 31, e.pat = 3;
    for (i = 0; i < LCR_NV; i++) e.v[i] = (int8_t)((i * 7) % 101);
    for (i = 3; i < 6; i++) e.v[i] = -1; /* Teil 1 Werk */
    if (lcr_format_line(&e, line, sizeof line) <= 0 || lcr_parse_line(line, &e2) != 1 || memcmp(&e, &e2, sizeof e)) WHY("round trip");
    if (lcr_parse_line("   # Kommentar", &e2) != 0 || lcr_parse_line("", &e2) != 0 || lcr_parse_line("\r\n", &e2) != 0) WHY("comment/empty");
    for (i = 0; i < (int)(sizeof kBad / sizeof kBad[0]); i++)
        if (lcr_parse_line(kBad[i], &e2) != -1) WHY("bad line %d accepted", i);
    /* Schreiben wie der Haken: neuer Pilot = Werks-Pattern-0 in allen 4 Patterns, dann die Tabelle */
    for (i = 0; i < HG_NVT; i++)
        for (k = 0; k < HG_NPAT; k++) memcpy(blk + LCR_OFF + (i * 4 + k) * LCR_ENT, r.fac[i][0], LCR_ENT);
    memcpy(ref, blk, sizeof blk);
    memset(&e, 0, sizeof e);
    e.vt = 9, e.pat = 2;
    for (i = 0; i < LCR_NV; i++) e.v[i] = -1;
    e.v[0] = 12, e.v[1] = 50, e.v[2] = 87; /* Teil 0 */
    if (!lcr_apply(blk, &e, (const uint8_t *)r.fac)) WHY("apply changes bytes");
    {
        const uint8_t *q = blk + LCR_OFF + (9 * 4 + 2) * LCR_ENT;
        float f[3];
        memcpy(f, q, 12);
        if (t_bits(f[0]) != 0x3df5f6fdu || t_bits(f[1]) != 0x3f00068eu || t_bits(f[2]) != 0x3f5ebedfu)
            WHY("menu bits (%08x %08x %08x)", t_bits(f[0]), t_bits(f[1]), t_bits(f[2]));
        /* Werksteile: Werkswert dieses Patterns (VT 9 hat je Pattern eigene Werte), wie DEFAULT COLOR */
        if (memcmp(q + 12, r.fac[9][2] + 12, LCR_ENT - 12)) WHY("factory parts take the pattern's own factory value");
        if (!memcmp(r.fac[9][2] + 12, r.fac[9][0] + 12, 12)) WHY("test rom: VT 9 pattern values differ");
        /* sonst nichts geaendert */
        if (memcmp(blk, ref, LCR_OFF + (9 * 4 + 2) * LCR_ENT) || memcmp(q + LCR_ENT, ref + (q + LCR_ENT - blk), sizeof blk - (size_t)(q + LCR_ENT - blk)))
            WHY("other bytes untouched");
    }
    memcpy(blk, ref, sizeof blk);
    if (lcr_apply(blk, &e, NULL) != 1 || memcmp(blk + LCR_OFF + (9 * 4 + 2) * LCR_ENT + 12, ref + LCR_OFF + (9 * 4 + 2) * LCR_ENT + 12, LCR_ENT - 12))
        WHY("without table: factory parts keep the new pilot's value");
    /* Zusammenfuehren, Datei */
    n = 0;
    e.vt = 1, e.pat = 0;
    n = hg_lcr_merge(tab, n, LCR_MAXE, &e, 1);
    e.vt = 2;
    n = hg_lcr_merge(tab, n, LCR_MAXE, &e, 1);
    e.v[0] = 77;
    n = hg_lcr_merge(tab, n, LCR_MAXE, &e, 1);
    if (n != 2 || tab[1].v[0] != 77) WHY("merge replaces same VT/pattern");
    _snwprintf_s(p, 900, _TRUNCATE, L"%s\\ncol_test.txt", E.root);
    if (hg_lcr_save(p, tab, n, "Night \xC2\xB7 ops") != 0) WHY("save");
    memset(tab, 0, sizeof tab);
    if (hg_lcr_load(p, tab, LCR_MAXE, nm, sizeof nm) != 2 || tab[1].v[0] != 77 || strcmp(nm, "Night \xC2\xB7 ops")) WHY("load (%s)", nm);
    {
        static const char junk[] = "# x\n0 0 1\nfoo\n3 1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1 -1\n";
        lwj_write_atomic(p, junk, sizeof junk - 1);
        if (hg_lcr_load(p, tab, LCR_MAXE, nm, sizeof nm) != 1 || tab[0].vt != 3) WHY("bad lines skipped");
    }
    DeleteFileW(p);
    if (!why[0])
        GT_PASS("74af W897 new-pilot color table",
                "loc_colors_rule.h: round trip, 9 bad lines refused, menu bits, factory parts per pattern, rest untouched; merge/save/load");
    else GT_FAIL("74af W897 new-pilot color table", "%s", why);
}

/* Farbwahl: Menue-Formel, Delta E, "closest possible" */
static void w897_near(int *pass, int *fail)
{
    char why[300] = "";
    hg_near_t r;
    uint8_t c[3];
    int i, maxde = 0;
    static const uint8_t kOut[][3] = { { 255, 255, 255 }, { 0, 0, 0 }, { 0xe4, 0xe8, 0xe8 }, { 0xc2, 0xb2, 0x80 }, { 255, 0, 0 } };
    /* Menue-Farbfeld = Formel ohne Faktor (Spielbild: H0 L75 S100 -> 56,80,31) */
    hg_menu_rgb(0, 75, 100, c);
    if (c[0] != 56 || c[1] != 80 || c[2] != 31) WHY("menu formula (%u,%u,%u)", c[0], c[1], c[2]);
    hg_menu_rgb(0, 100, 0, c);
    if (c[0] != 65 || c[1] != 65 || c[2] != 65) WHY("lightest grey (%u,%u,%u)", c[0], c[1], c[2]);
    /* 2c Anzeige "Model look": Faktor nach L (Messung), Menu colors = unveraendert */
    if (fabs(hg_model_gain(lcs_n2f(0)) - 2.08) > 0.02 || fabs(hg_model_gain(lcs_n2f(50)) - 1.46) > 0.02 ||
        fabs(hg_model_gain(lcs_n2f(100)) - 1.18) > 0.02)
        WHY("model look gain (%.3f %.3f %.3f)", hg_model_gain(lcs_n2f(0)), hg_model_gain(lcs_n2f(50)), hg_model_gain(lcs_n2f(100)));
    {
        uint8_t a[3] = { 22, 26, 40 }, b[3] = { 22, 26, 40 };
        hg_look_rgb(HG_LOOK_MENU, lcs_n2f(0), a);
        hg_look_rgb(HG_LOOK_MODEL, lcs_n2f(0), b);
        if (a[0] != 22 || a[2] != 40 || b[0] != 46 || b[2] != 83) WHY("look rgb (%u,%u / %u,%u)", a[0], a[2], b[0], b[2]);
    }
    /* darstellbare Farben werden getroffen (grob/fein findet sie wieder) */
    for (i = 0; i < 60; i++) {
        const int h = (i * 37) % 100, l = (i * 53) % 101, s = (i * 29) % 101;
        hg_menu_rgb(h, l, s, c);
        hg_nearest(c, &r);
        if (r.off) WHY("reachable %d/%d/%d flagged off (dE %d)", h, l, s, r.de10);
        maxde = max(maxde, r.de10);
    }
    if (maxde > 10) WHY("reachable colors found within dE 1 (max %d)", maxde);
    /* ausserhalb des Bereichs: "closest possible", Ergebnis am Rand */
    for (i = 0; i < (int)(sizeof kOut / sizeof kOut[0]); i++) {
        hg_nearest(kOut[i], &r);
        if (!r.off || r.de10 <= HG_DE_OFF) WHY("out of range %d not flagged (dE %d)", i, r.de10);
    }
    hg_nearest(kOut[0], &r);
    if (r.l != 100) WHY("white -> lightest (L %d)", r.l);
    hg_nearest(kOut[1], &r);
    if (r.l != 0) WHY("black -> darkest (L %d)", r.l);
    /* grob/fein = volle Suche (zwei Ziele) */
    {
        static const uint8_t kT[2][3] = { { 0x5b, 0x5a, 0x32 }, { 40, 30, 60 } };
        int t;
        for (t = 0; t < 2; t++) {
            double best = 1e9;
            int h, l, s;
            hg_nearest(kT[t], &r);
            for (h = 0; h < 100; h++)
                for (l = 0; l <= 100; l++)
                    for (s = 0; s <= 100; s++) {
                        double d;
                        hg_menu_rgb(h, l, s, c);
                        d = hg_delta_e(c, kT[t]);
                        if (d < best) best = d;
                    }
            if (r.de10 > (int)(best * 10.0 + 0.5) + 5) WHY("target %d: coarse/fine dE %d vs full %.2f", t, r.de10, best);
        }
    }
    if (!why[0])
        GT_PASS("74af W897 color pick", "menu formula (game shot H0 L75 S100 = 56,80,31), 60 reachable colors hit (max dE %d.%d), "
                                       "5 out-of-range colors flagged, coarse/fine = full search", maxde / 10, maxde % 10);
    else GT_FAIL("74af W897 color pick", "%s", why);
}

int hangar_test_pixel(int x, int y);
int loc_cfg_setkey(const char *key, const char *val);
void hangar_test_slider(int part, int ch, int v);
void hangar_test_ncol_path(wchar_t *out, size_t cap);

static int t_item(const char *name)
{
    const int n = *(int *)hangar_test_state(7);
    const hg_item_t *it = (const hg_item_t *)hangar_test_state(8);
    int i;
    for (i = 0; i < n; i++)
        if (!strcmp(it[i].e.name, name)) return i;
    return -1;
}

static int t_pil_idx(const char *name)
{
    const hg_ctx_t *c = (const hg_ctx_t *)hangar_test_state(3);
    int i;
    for (i = 0; i < c->np; i++)
        if (!strcmp(c->p[i].name, name)) return i;
    return -1;
}

/* Paint shop + Farben fuer neue Piloten im Fenster */
static void w897_paint(int *pass, int *fail)
{
    char why[400] = "", root[1100], lp[1200], v[1200];
    hg_paint_t *P;
    hg_pick_t *K;
    RECT rc;
    int en, i, k, bravo, n0, nr0;
    static hg_rom_t rom;
    static lcs_doc_t cd;
    t_mods_root(root, sizeof root);
    t_rom(&rom);
    /* Dialoge des Paint shops im kleinsten Fenster: Farbwahl (mit "zuletzt benutzt" + closest possible), Details */
    {
        static const int kD[3] = { 96, 120, 144 };
        int d;
        for (d = 0; d < 3 && !why[0]; d++) {
            const int W = MulDiv(1366, kD[d], 96), Hh = MulDiv(768, kD[d], 96);
            char w[80];
            hangar_render_off(2, NULL, W, Hh, kD[d], NULL);
            hangar_test_click(T_P_SWATCH, 0);
            hangar_test_click(T_PK_CHIP, 3);
            hangar_test_click(T_D_OK, 0);
            hangar_test_click(T_P_SWATCH, 1);
            hangar_test_click(T_PK_CHIP, 6);
            {
                static const uint8_t white[3] = { 255, 255, 255 };
                hg_pick_t *K0 = (hg_pick_t *)hangar_test_state(21);
                memcpy(K0->want, white, 3);
                hg_nearest(K0->want, &K0->res);
            }
            hangar_rerender(NULL);
            _snprintf_s(w, sizeof w, _TRUNCATE, "picker @%d", kD[d]);
            if (!t_layout_ok(why, sizeof why, w)) break;
            if (!hangar_test_hit(T_D_OK, 0, &rc, NULL) || rc.bottom > Hh || !hangar_test_hit(T_PK_ALL, 0, NULL, NULL)) WHY("%s: footer/all parts visible", w);
            hangar_test_click(T_D_CANCEL, 0);
            hangar_test_click(T_P_SAVEAPPLY, 0);
            _snprintf_s(w, sizeof w, _TRUNCATE, "paint details @%d", kD[d]);
            if (!t_layout_ok(why, sizeof why, w)) break;
            if (!hangar_test_hit(T_D_OK, 0, &rc, NULL) || rc.bottom > Hh) WHY("%s: footer visible", w);
            hangar_test_click(T_D_CANCEL, 0);
        }
    }
    /* Pilots -> "Edit colors in Paint shop..." (BRAVO, VT 0, URBAN = eigene Farben) */
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    bravo = t_pil_idx("BRAVO");
    hangar_test_click(T_PILOT, bravo);
    hangar_test_click(T_CELL, 0 * 8 + 1);
    if (!hangar_test_hit(T_PAINT, -1, NULL, &en) || !en) WHY("pilots: Edit colors in Paint shop enabled");
    hangar_test_click(T_PAINT, -1); /* VT-Karte: angeklicktes Pattern */
    P = (hg_paint_t *)hangar_test_state(20);
    K = (hg_pick_t *)hangar_test_state(21);
    if (*(int *)hangar_test_state(12) != 2 || P->vt != 0 || P->pi != 1) WHY("opens Paint shop on VT 0 / URBAN (tab %d vt %d p %d)", *(int *)hangar_test_state(12), P->vt, P->pi);
    {
        const hg_ctx_t *c = (const hg_ctx_t *)hangar_test_state(3);
        lcs_pat want;
        hg_pat_to_lcs(&rom, hg_patc(c->p[bravo].d, 0, 1), 0, 1, &want);
        if (memcmp(&want, &P->pat[1], sizeof want)) WHY("start = current save of the pilot");
        for (k = 0; k < HG_NPART && P->pat[1].p[k].fac; k++) {}
        if (k == HG_NPART) WHY("BRAVO VT0 URBAN has own colors");
    }
    /* W925: der Sprung oeffnet "Edit pilot" (eigene Faelle 74bi); hier weiter mit dem Erstellen von Sammlungs-Eintraegen */
    if (!P->pmode) WHY("jump opens Edit pilot");
    hangar_test_click(HX_P_PMODE, 1);
    if (P->pmode || P->vt != 0 || P->pi != 1) WHY("switch to Make collection item keeps VT/pattern");
    /* Ansicht: Teile, Regler, Silhouette, Miniaturen */
    for (k = 0; k < HG_NPART; k++) {
        if (!hangar_test_hit(T_P_SWATCH, k, NULL, NULL) || !hangar_test_hit(T_P_SLIDER, k * 3 + 2, NULL, NULL)) WHY("part %d row", k);
        if (!hangar_test_hit(T_P_SIL, k, NULL, NULL)) WHY("silhouette area %d", k);
    }
    for (k = 0; k < HG_NPAT; k++)
        if (!hangar_test_hit(T_P_THUMB, k, NULL, NULL) || !hangar_test_hit(T_P_PAT, k, NULL, NULL)) WHY("pattern %d", k);
    /* Silhouette: Teil fehlt beim VT (synthetisch: VT 0 ohne FOOT/L SHOULDER/HEAD) -> grau; vorhandenes in Menue-Farbe */
    hangar_test_click(T_P_PAT, 0);
    P->part = 0;
    hangar_rerender(NULL);
    if (hangar_test_hit(T_P_SIL, 9, &rc, NULL)) {
        const int px = hangar_test_pixel((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
        if (px != (int)RGB(0x26, 0x2a, 0x33)) WHY("missing HEAD drawn grey (%06x)", px);
    }
    if (hangar_test_hit(T_P_SIL, 1, &rc, NULL)) {
        float f[3];
        uint8_t c[3];
        const int px = hangar_test_pixel((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
        if (P->pat[0].p[1].fac) memcpy(f, rom.fac[0][0] + 1 * 12, 12);
        else f[0] = lcs_n2f(P->pat[0].p[1].h), f[1] = lcs_n2f(P->pat[0].p[1].l), f[2] = lcs_n2f(P->pat[0].p[1].s);
        lcs_rgb(f[0], f[1], f[2], 0, c);
        {
            uint8_t m[3];
            memcpy(m, c, 3);
            hg_look_rgb(HG_LOOK_MODEL, f[1], m); /* 2c: Standard "Model look" */
            if (px != (int)RGB(m[0], m[1], m[2])) WHY("LEG A drawn in model look (%06x vs %02x%02x%02x)", px, m[0], m[1], m[2]);
        }
        hangar_test_click(T_LOOK, 1); /* "Menu colors": genau das Menue-Farbfeld */
        if (hangar_test_pixel((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2) != (int)RGB(c[0], c[1], c[2])) WHY("LEG A in menu colors");
        hangar_test_click(T_LOOK, 0);
    }
    /* Farbwahl: Palette -> genau, "fuer alle Teile" */
    nr0 = K->nrecent; /* zuletzt benutzt bleibt fuer die Sitzung (hier: 2 aus der Dialogpruefung) */
    hangar_test_click(T_P_SWATCH, 2);
    if (*(int *)hangar_test_state(6) != 5 /* DLG_PICK */) WHY("swatch opens picker");
    if (!hangar_test_hit(T_PK_CHIP, 13, NULL, NULL) || !hangar_test_hit(T_PK_ALL, 0, NULL, NULL)) WHY("picker: palette + all parts");
    hangar_test_click(T_PK_CHIP, 0); /* Olive drab */
    if (K->res.off || K->res.de10 != 0 || K->res.h != 8 || K->res.l != 25 || K->res.s != 67) WHY("palette color exact (%d/%d/%d dE %d)", K->res.h, K->res.l, K->res.s, K->res.de10);
    hangar_test_click(T_D_OK, 0);
    if (P->pat[0].p[2].fac || P->pat[0].p[2].h != 8 || P->pat[0].p[2].l != 25 || P->pat[0].p[2].s != 67 || K->nrecent != nr0 + 1 || memcmp(K->recent[0], K->want, 3))
        WHY("picker sets part 2 + recent (%d, %d)", nr0, K->nrecent);
    hangar_test_click(T_P_SWATCH, 4);
    {
        static const uint8_t white[3] = { 255, 255, 255 };
        memcpy(K->want, white, 3);
        hg_nearest(K->want, &K->res);
    }
    hangar_rerender(NULL);
    if (!K->res.off) WHY("white: closest possible");
    hangar_test_click(T_PK_ALL, 0);
    hangar_test_click(T_D_OK, 0);
    for (k = 0; k < HG_NPART; k++)
        if (P->pat[0].p[k].fac || P->pat[0].p[k].l != 100) WHY("for all parts: part %d", k);
    if (K->nrecent != nr0 + 2 || K->recent[0][0] != 255) WHY("recent: newest first (%d)", K->nrecent);
    /* Regler, Kopieren/Einfuegen/Zurueck, alle wie gewaehlt, Pattern zuruecksetzen, Pattern kopieren */
    hangar_test_slider(3, 1, 40);
    if (P->pat[0].p[3].l != 40 || P->part != 3) WHY("slider");
    hangar_test_slider(3, 2, 140);
    if (P->pat[0].p[3].s != 100) WHY("slider clamps");
    hangar_rerender(NULL);
    hangar_test_click(T_P_CPART, 3);
    hangar_test_click(T_P_PPART, 5);
    if (memcmp(&P->pat[0].p[5], &P->pat[0].p[3], sizeof(lcs_val))) WHY("copy/paste part");
    hangar_test_click(T_P_RPART, 5);
    if (!P->pat[0].p[5].fac) WHY("reset part");
    hangar_test_click(T_P_ROW, 3);
    hangar_test_click(T_P_ALL, 0);
    for (k = 0; k < HG_NPART; k++)
        if (memcmp(&P->pat[0].p[k], &P->pat[0].p[3], sizeof(lcs_val))) WHY("all like selected %d", k);
    hangar_test_click(T_P_COPYTO, 0);
    hangar_test_dd_pick(3); /* DESERT */
    hangar_test_click(T_P_COPY, 0);
    if (P->copy_to != 3 || memcmp(&P->pat[3], &P->pat[0], sizeof(lcs_pat))) WHY("copy pattern to DESERT (%d)", P->copy_to);
    /* Speichern: Livery (Made in Hangar), Schema, Speichern & anwenden */
    n0 = *(int *)hangar_test_state(7);
    strcpy_s(P->name, sizeof P->name, "Paint test");
    hangar_test_click(T_P_SAVELIV, 0);
    if (*(int *)hangar_test_state(6) != 3) WHY("save livery opens details");
    hangar_test_click(T_D_OK, 0);
    k = t_item("Paint test");
    if (*(int *)hangar_test_state(7) != n0 + 1 || k < 0) WHY("livery saved (%d -> %d)", n0, *(int *)hangar_test_state(7));
    else {
        const hg_item_t *it = (const hg_item_t *)hangar_test_state(8) + k;
        if (it->src != HG_SRC_MADE || it->kind != HG_K_LIV) WHY("made livery (%d, %d)", it->src, it->kind);
        if (hg_coll_load_cs(root, it, &cd) != 0 || cd.nl != 1 || memcmp(cd.l[0].pat, P->pat, sizeof cd.l[0].pat)) WHY("saved livery = Paint shop");
    }
    hangar_test_click(T_P_PAT, 3);
    strcpy_s(P->name, sizeof P->name, "Paint test \xC2\xB7 DESERT CAMO");
    hangar_test_click(T_P_SAVELIV, 0); /* W922: "Save as new..." - im Dialog Farbschema statt Livery */
    hangar_test_click(HX_DT_AS, 1);
    hangar_test_click(T_D_OK, 0);
    k = t_item("Paint test \xC2\xB7 DESERT CAMO");
    if (k < 0) WHY("scheme saved");
    else {
        const hg_item_t *it = (const hg_item_t *)hangar_test_state(8) + k;
        if (hg_coll_load_cs(root, it, &cd) != 0 || cd.ns != 1 || cd.s[0].pattern != 3 || memcmp(&cd.s[0].c, &P->pat[3], sizeof(lcs_pat)))
            WHY("saved scheme = pattern 3");
    }
    hangar_test_click(T_P_START, 0); /* W922: Werk als Start - Save & apply legt einen neuen Eintrag an (eigene Quelle: ueberschreibt) */
    hangar_test_dd_pick(0);
    strcpy_s(P->name, sizeof P->name, "Paint apply");
    hangar_test_click(T_P_SAVEAPPLY, 0);
    hangar_test_click(T_D_OK, 0);
    if (*(int *)hangar_test_state(6) != 1 || *(int *)hangar_test_state(25) != t_item("Paint apply")) WHY("save & apply opens apply with the new item");
    hangar_test_click(T_D_CANCEL, 0);
    /* Sammlung: "Edit a copy" (Mod; W922: der importierte "Desert Fox" aus Fall e ist ein eigener Eintrag) */
    hangar_test_click(T_NAV, 1);
    {
        const int ni = *(int *)hangar_test_state(7);
        const hg_item_t *its = (const hg_item_t *)hangar_test_state(8);
        for (k = 0; k < ni && (strcmp(its[k].e.name, "Desert Fox") || its[k].src != HG_SRC_MOD); k++) {
        }
        if (k >= ni) k = -1;
    }
    hangar_test_click(T_C_ITEM, k);
    if (!hangar_test_hit(T_C_EDIT, k, NULL, &en) || !en) WHY("collection: edit a copy enabled");
    hangar_test_click(T_C_EDIT, k);
    if (*(int *)hangar_test_state(12) != 2 || strcmp(P->name, "Copy of Desert Fox")) WHY("edit a copy (%s)", P->name);
    /* Start from: Werk */
    hangar_test_click(T_P_START, 0);
    hangar_test_dd_pick(0);
    for (k = 0; k < HG_NPART; k++)
        if (!P->pat[0].p[k].fac || !P->pat[2].p[k].fac) WHY("start from factory");
    /* erste Ablage in eine Sammlung, deren Ordner es noch nicht gibt (frische Installation) */
    {
        static hg_item_t fi[4];
        char fr[1100], id[LML_ID_MAX];
        _snprintf_s(fr, sizeof fr, _TRUNCATE, "%s\\fresh897\\packs\\mods", E.root8);
        memset(&cd, 0, sizeof cd);
        strcpy_s(cd.name, sizeof cd.name, "Fresh");
        cd.ns = 1;
        strcpy_s(cd.s[0].name, sizeof cd.s[0].name, "Fresh");
        cd.s[0].vt = LCS_ANY;
        for (k = 0; k < HG_NPART; k++) cd.s[0].c.p[k].fac = 1;
        if (hg_coll_add_cs(fr, &cd, HG_SRC_MADE, "", "", id, sizeof id) != 0 || hg_coll_scan(fr, NULL, fi, 4) != 1)
            WHY("save into a new collection folder");
    }
    if (!why[0]) GT_PASS("74af W897 Paint shop", "edit from save/collection copy, picker exact/closest/all parts, sliders, part tools, "
                                                 "copy pattern, silhouette missing part grey, save livery/scheme as Made, save & apply, "
                                                 "first save creates the collection folder");
    else GT_FAIL("74af W897 Paint shop", "%s", why);

    /* New pilots: Farben ueber den Haken (Tabelle + loc_wpreset_colors), Undo, Werk */
    why[0] = 0;
    {
        wchar_t tp[1200];
        static lcr_entry tab[LCR_MAXE];
        char nm[96];
        int nt;
        hangar_test_ncol_path(tp, 1200);
        DeleteFileW(tp);
        game_cfg_path(LGAME_LOC, lp, sizeof lp);
        loc_cfg_setkey("loc_wpreset_colors", "0");
        hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
        hangar_test_click(T_PILOT, -1);
        if (!hangar_test_hit(T_NEWP_LIV, 0, NULL, &en) || !en) WHY("new pilots: choose a livery offered");
        hangar_test_click(T_NEWP_LIV, 0);
        {
            const int *pil = (const int *)hangar_test_state(28);
            if (!*(int *)hangar_test_state(26) || *(int *)hangar_test_state(27) != 1) WHY("apply: new pilots + all VTs");
            for (i = 0; i < HG_MAXP; i++)
                if (pil[i]) WHY("no existing pilot selected");
        }
        hangar_test_click(T_D_OK, 0); /* Preview */
        hangar_test_click(T_D_OK, 0); /* Apply */
        v[0] = 0;
        cfg_read_key(lp, "loc_wpreset_colors", v, sizeof v);
        if (strcmp(v, "1")) WHY("loc_wpreset_colors=1 (%s; %.100s)", v, (char *)hangar_test_state(5));
        v[0] = 0;
        cfg_read_key(lp, "loc_wpreset_colors_file", v, sizeof v);
        {
            char t8[1200];
            w_to_u8(tp, t8, (int)sizeof t8);
            if (_stricmp(v, t8)) WHY("loc_wpreset_colors_file (%s)", v);
        }
        nt = hg_lcr_load(tp, tab, LCR_MAXE, nm, sizeof nm);
        if (nt != 31 * 4 || *(int *)hangar_test_state(23) != nt || !*(int *)hangar_test_state(22)) WHY("table: 31 VTs x 4 patterns (%d)", nt);
        /* wie der Client: Neuanlage (Werk Pattern 0) + Tabelle = was "Apply" an einem Piloten schreiben wuerde */
        {
            static uint8_t blk[0x131F0];
            int bad = 0;
            for (i = 0; i < HG_NVT; i++)
                for (k = 0; k < HG_NPAT; k++) memcpy(blk + LCR_OFF + (i * 4 + k) * LCR_ENT, rom.fac[i][0], LCR_ENT);
            for (i = 0; i < nt; i++) lcr_apply(blk, &tab[i], (const uint8_t *)rom.fac);
            for (i = 0; i < nt; i++) {
                lcs_pat got;
                hg_pat_to_lcs(&rom, blk + LCR_OFF + (tab[i].vt * 4 + tab[i].pat) * LCR_ENT, tab[i].vt, tab[i].pat, &got);
                for (k = 0; k < HG_NPART; k++) {
                    const int f = tab[i].v[k * 3] < 0;
                    if (f != got.p[k].fac || (!f && (got.p[k].h != tab[i].v[k * 3] || got.p[k].l != tab[i].v[k * 3 + 1] || got.p[k].s != tab[i].v[k * 3 + 2])))
                        bad++;
                }
            }
            if (bad) WHY("client rule reproduces the table (%d parts differ)", bad);
        }
        hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
        hangar_test_click(T_UNDO, 0);
        v[0] = 0;
        cfg_read_key(lp, "loc_wpreset_colors", v, sizeof v);
        if (strcmp(v, "0") || GetFileAttributesW(tp) != INVALID_FILE_ATTRIBUTES) WHY("undo: switch back, table removed (%s)", v);
        /* Schema fuer neue Piloten, dann Werk */
        hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
        hangar_test_click(T_PILOT, -1);
        hangar_test_click(T_NEWP_COL, 0);
        hangar_test_click(T_D_OK, 0);
        hangar_test_click(T_D_OK, 0);
        nt = hg_lcr_load(tp, tab, LCR_MAXE, nm, sizeof nm);
        if (nt != 31) WHY("scheme: one pattern per VT (%d)", nt);
        hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
        hangar_test_click(T_PILOT, -1);
        if (!hangar_test_hit(T_NEWP_COLFAC, 0, NULL, &en) || !en) WHY("factory offered while set");
        hangar_test_click(T_NEWP_COLFAC, 0);
        v[0] = 0;
        cfg_read_key(lp, "loc_wpreset_colors", v, sizeof v);
        if (strcmp(v, "0") || *(int *)hangar_test_state(22)) WHY("factory: switch off (%s)", v);
        hangar_test_click(T_UNDO, 0);
        v[0] = 0;
        cfg_read_key(lp, "loc_wpreset_colors", v, sizeof v);
        if (strcmp(v, "1") || hg_lcr_load(tp, tab, LCR_MAXE, nm, sizeof nm) != 31) WHY("undo factory: scheme back (%s)", v);
        hangar_test_click(T_NEWP_COLFAC, 0);
    }
    if (!why[0]) GT_PASS("74af W897 new pilots colors", "livery -> 124 VT patterns + loc_wpreset_colors[_file], client rule = table, "
                                                       "undo restores, scheme -> 31, factory off + undo");
    else GT_FAIL("74af W897 new pilots colors", "%s", why);
}

/* ------------------------------------------------------------------ 74ag: Teil 2c */
void hangar_test_share_reset(void);
void hangar_test_ws_set(int vt, int type, int slot, int val);
void hangar_test_ws_start(int src);
void hangar_test_ws_cmp(int src);
int mlib_test_rows(void);
void mlib_test_filter(int kind);
void mlib_test_select(int i);
int mlib_test_find(int kind, const char *id);

static int t_zip_has(const wchar_t *p, const char *name, const char *needle)
{
    static char b[200000];
    FILE *f = NULL;
    size_t n = 0;
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    b[n] = 0;
    { /* gespeichertes Zip: Namen und Inhalt stehen unkomprimiert im Archiv */
        size_t i, ln = strlen(name), lk = strlen(needle);
        int hn = 0, hk = 0;
        for (i = 0; i + ln <= n; i++) hn |= !memcmp(b + i, name, ln);
        for (i = 0; i + lk <= n; i++) hk |= !memcmp(b + i, needle, lk);
        return n > 30 && b[0] == 'P' && b[1] == 'K' && hn && hk;
    }
}

/* W913: Zip-Aufbau wie ihn fremde Leser (Python zipfile, Info-ZIP, GameBanana) pruefen: Endsatz am Dateiende (ohne
 * Kommentar), Zentralverzeichnis endet genau am Endsatz (Offset + Groesse), jeder Eintrag zeigt auf einen lokalen Kopf.
 * 1 = gueltig */
static int t_zip_struct_ok(const wchar_t *p)
{
    static unsigned char b[200000];
    FILE *f = NULL;
    size_t n = 0, e, cd, cs, q;
    unsigned cnt, k;
#define T_U16(x) ((unsigned)b[x] | (unsigned)b[(x) + 1] << 8)
#define T_U32(x) (T_U16(x) | T_U16((x) + 2) << 16)
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n < 22 || n >= sizeof b) return 0;
    e = n - 22;
    if (T_U32(e) != 0x06054b50u || T_U16(e + 20) != 0) return 0;
    cnt = T_U16(e + 10), cs = T_U32(e + 12), cd = T_U32(e + 16);
    if (cd + cs != e || T_U16(e + 8) != cnt) return 0;
    for (q = cd, k = 0; k < cnt; k++) {
        size_t lo;
        if (q + 46 > e || T_U32(q) != 0x02014b50u) return 0;
        lo = T_U32(q + 42);
        if (lo + 30 > cd || T_U32(lo) != 0x04034b50u) return 0;
        q += 46 + T_U16(q + 28) + T_U16(q + 30) + T_U16(q + 32);
    }
#undef T_U16
#undef T_U32
    return q == e;
}

static void w897_share(int *pass, int *fail)
{
    char why[400] = "", root[1100];
    static lwj_doc_t ws;
    static lcs_doc_t cs, back;
    hg_pack_info_t inf;
    const hg_item_t *it;
    int sel[4], rc, k, n0, en;
    wchar_t zp[900], jp[900];
    t_mods_root(root, sizeof root);
    hangar_test_share_reset();
    hangar_render_off(4, NULL, 1920, 1080, 96, NULL);
    it = (const hg_item_t *)hangar_test_state(8);
    /* Kern: Farben (Mod mit 2 Schemata + 1 Livery, eigenes Schema, Mod-Livery) */
    sel[0] = t_item("Desert Fox"), sel[1] = t_item("Paint test \xC2\xB7 DESERT CAMO"), sel[2] = t_item("Steel Wolves livery");
    if (sel[0] < 0 || sel[1] < 0 || sel[2] < 0) WHY("test collection (%d %d %d)", sel[0], sel[1], sel[2]);
    rc = hg_pack_build(root, NULL, it, sel, 3, "Pack test", "Tester", "Three items", &ws, &cs, &inf);
    if (rc != 0 || inf.ncs != 3 || inf.nws || cs.ns != 3 || cs.nl != 2 || inf.nforeign != 2 || !strstr(cs.credits, "Desert Fox by") ||
        strcmp(cs.name, "Pack test") || strcmp(cs.author, "Tester"))
        WHY("colors pack (rc %d, %d/%d, ns %d nl %d, foreign %d, %s)", rc, inf.ncs, inf.nws, cs.ns, cs.nl, inf.nforeign, cs.credits);
    if (!lcs_valid(&cs)) WHY("pack valid");
    /* gemischt = zwei Packs */
    sel[3] = t_item("Brawler sets (Juggernaut)");
    rc = hg_pack_build(root, NULL, it, sel, 4, "Mixed", "", "", &ws, &cs, &inf);
    if (rc != 2 || inf.nws != 1 || inf.ncs != 3) WHY("mixed (rc %d)", rc);
    /* Waffensaetze: derselbe VT/Typ zweimal = Konflikt */
    sel[0] = sel[1] = t_item("Brawler sets (Juggernaut)");
    rc = hg_pack_build(root, NULL, it, sel, 2, "Twice", "", "", &ws, &cs, &inf);
    if (rc != -1 || inf.conflict_vt < 0) WHY("conflict (rc %d vt %d)", rc, inf.conflict_vt);
    rc = hg_pack_build(root, NULL, it, sel, 1, "Brawler", "", "", &ws, &cs, &inf);
    if (rc != 0 || ws.n < 1 || inf.nws != 1 || lwj_pack_check(&ws) != LWJ_OK) WHY("ws pack (rc %d, %d sets)", rc, ws.n);
    if (hg_pack_build(root, NULL, it, sel, 0, "x", "", "", &ws, &cs, &inf) != 1) WHY("nothing selected");
    /* Fenster: Auswahl, Export (Zip mit README / nur Datei), Import, Upload-Seite */
    hangar_render_off(4, NULL, 1920, 1080, 96, NULL);
    if (!hangar_test_hit(T_S_EXPORT, 0, NULL, &en) || en) WHY("export grey without items");
    hangar_test_click(T_S_ITEM, t_item("Desert Fox"));
    hangar_test_click(T_S_ITEM, t_item("Steel Wolves livery"));
    if (!hangar_test_hit(T_S_EXPORT, 0, NULL, &en) || !en) WHY("export enabled");
    _snwprintf_s(zp, 900, _TRUNCATE, L"%s\\pack_test.zip", E.root);
    _snwprintf_s(jp, 900, _TRUNCATE, L"%s\\pack_test.sbcolors.json", E.root);
    wcscpy_s(g_hg_test_save, 600, zp);
    hangar_test_click(T_S_EXPORT, 0);
    if (!t_zip_has(zp, "README.txt", "Hangar > Collection > Import file...") || !t_zip_has(zp, ".sbcolors.json", "steelbound-colors"))
        WHY("zip with pack + README (%.120s)", (char *)hangar_test_state(5));
    if (!t_zip_struct_ok(zp)) WHY("zip structure: central directory ends at the end record (W913)");
    wcscpy_s(g_hg_test_save, 600, jp);
    hangar_test_click(T_S_EXPORT, 0);
    g_hg_test_save[0] = 0;
    if (lcs_read_file(jp, &back) != LCS_OK || back.ns != 2 || back.nl != 2 || !strstr(back.credits, "by")) WHY("pack file only (ns %d nl %d)", back.ns, back.nl);
    hangar_test_click(T_S_PACK, 0);
    if (strcmp((const char *)hangar_test_state(29), "https://gamebanana.com/mods/cats/52693")) WHY("upload page colors (%s)", (const char *)hangar_test_state(29));
    n0 = *(int *)hangar_test_state(7);
    wcscpy_s(g_hg_test_open, 600, zp);
    hangar_test_click(T_S_IMPORT, 0);
    g_hg_test_open[0] = 0;
    it = (const hg_item_t *)hangar_test_state(8);
    k = t_item("My pack"); /* Name aus dem Pack (Standardname im Share-Reiter) */
    if (*(int *)hangar_test_state(7) != n0 + 1 || k < 0 || it[k].src != HG_SRC_FILE) WHY("import zip -> Imported (%d -> %d, %d)", n0, *(int *)hangar_test_state(7), k);
    else if (hg_coll_load_cs(root, &it[k], &cs) != 0 || !lcs_same(&cs, &back)) WHY("imported = exported");
    /* gemischt: Export und Upload grau */
    hangar_test_click(T_NAV, 4);
    hangar_test_click(T_S_ITEM, t_item("Brawler sets (Juggernaut)"));
    if (!hangar_test_hit(T_S_EXPORT, 0, NULL, &en) || en || !hangar_test_hit(T_S_PACK, 0, NULL, &en) || en) WHY("mixed: buttons grey");
    hangar_test_click(T_S_ITEM, t_item("Desert Fox"));
    hangar_test_click(T_S_ITEM, t_item("Steel Wolves livery"));
    hangar_test_click(T_S_PACK, 0);
    if (strcmp((const char *)hangar_test_state(29), "https://gamebanana.com/mods/cats/52685")) WHY("upload page loadouts (%s)", (const char *)hangar_test_state(29));
    hangar_test_click(T_S_ITEM, t_item("Brawler sets (Juggernaut)"));
    /* Collection: "Add to a pack..." */
    hangar_test_click(T_NAV, 1);
    k = t_item("Paint test \xC2\xB7 DESERT CAMO");
    hangar_test_click(T_C_ITEM, k);
    hangar_test_click(T_C_PACK, k);
    if (*(int *)hangar_test_state(12) != 4 || !hangar_test_hit(T_S_EXPORT, 0, NULL, &en) || !en) WHY("add to a pack -> Share packs");
    hangar_test_click(T_S_ITEM, k);
    DeleteFileW(zp), DeleteFileW(jp);
    if (!why[0]) GT_OK("74ag W897 Share packs: colors/mixed/conflict/ws packs with credits, export zip (pack + README) and file only, "
                       "import zip as Imported = exported, upload opens the category page (52693 / 52685), mixed = grey, Add to a pack");
    else GT_FAIL("74ag W897 Share packs", "%s", why);

    /* Mods > Library: Art Color patterns, "Use in Hangar..." oeffnet den Eintrag in der Sammlung */
    why[0] = 0;
    {
        char id[LML_ID_MAX] = "", p8[1300];
        int row;
        w_to_u8(jp, p8, (int)sizeof p8);
        memset(&back, 0, sizeof back);
        cs = back;
        hangar_render_off(4, NULL, 1366, 768, 96, NULL);
        hangar_close();
        {
            static lcs_doc_t d1;
            wchar_t tp[900];
            char t8[1300];
            memset(&d1, 0, sizeof d1);
            strcpy_s(d1.name, sizeof d1.name, "GB colors");
            d1.ns = 1;
            strcpy_s(d1.s[0].name, sizeof d1.s[0].name, "GB colors");
            d1.s[0].vt = LCS_ANY;
            for (k = 0; k < HG_NPART; k++) d1.s[0].c.p[k].fac = 1;
            _snwprintf_s(tp, 900, _TRUNCATE, L"%s\\gb_colors.sbcolors.json", E.root);
            lcs_write_file(tp, &d1);
            w_to_u8(tp, t8, (int)sizeof t8);
            if (mlib_add_colors(t8, "GB colors", "Somebody", NULL, id, sizeof id) != 0) WHY("library add colors");
            DeleteFileW(tp);
        }
        mlib_refresh();
        mlib_test_filter(LGB_KIND_COLORS);
        row = mlib_test_find(LGB_KIND_COLORS, id);
        if (mlib_test_rows() < 1 || row < 0) WHY("Color patterns segment (%d rows, row %d)", mlib_test_rows(), row);
        mlib_test_select(row);
        on_command(ID_ML_USE, BN_CLICKED);
        {
            char want[80];
            _snprintf_s(want, sizeof want, _TRUNCATE, "col:%s", id);
            if (!hangar_is_open() || *(int *)hangar_test_state(12) != 1 || strcmp((const char *)hangar_test_state(14), want))
                WHY("Use in Hangar (open %d, %s)", hangar_is_open(), (const char *)hangar_test_state(14));
        }
        hangar_close();
        lml_remove(root, LML_K_COLORS, id);
        mlib_test_filter(ML_KIND_ALL);
        mlib_refresh();
    }
    if (!why[0]) GT_OK("74ag W897 Mods: Library kind Color patterns, Use in Hangar... opens the entry in Hangar > Collection");
    else GT_FAIL("74ag W897 Mods", "%s", why);
}

/* ------------------------------------------------------------------ 74ah: Teil 2d Weapon shop */
static void w897_weapon(int *pass, int *fail)
{
    char why[400] = "", root[1100];
    int vt, t, s, k, nvt = 0, nopt = 0, nfix = 0, en, n0, fixvt = -1, fixslot = -1;
    uint8_t ids[LWP_LIST_MAX];
    hg_wshop_t *W;
    static lwj_doc_t d;
    /* a Regel: Auswahl je Platz = genau das, was lwp_build annimmt (eine Pruefstelle) */
    for (vt = 0; vt < 32 && !why[0]; vt++) {
        lwp_vt v;
        lwp_entry f;
        if (!hg_ws_vt(vt, &v)) continue;
        nvt++;
        for (t = 0; t < 3; t++) {
            hg_ws_factory(vt, t, &f);
            if (hg_ws_check(&f, NULL) != HG_WS_OK) WHY("factory VT %d TYPE %c invalid", vt, 'A' + t);
        }
        hg_ws_factory(vt, 0, &f);
        for (s = 0; s < HG_WS_SLOTS && !why[0]; s++) {
            const int n = hg_ws_options(vt, s, ids, LWP_LIST_MAX), nmax = s < 3 ? LWP_NMAIN : s < 6 ? LWP_NSUB : 0;
            int id;
            nopt += n;
            if (s < 6 && v.fixed[s]) {
                nfix++;
                if (fixvt < 0) fixvt = vt, fixslot = s;
                if (n != 1 || ids[0] != v.factory[s]) WHY("VT %d slot %d fixed: %d options", vt, s, n);
            }
            for (k = 0; k < n; k++) { /* jede angebotene Wahl ist gueltig */
                lwp_entry e = f;
                if ((s == 0 || s == 3) && ids[k] == LWP_NONE) WHY("VT %d slot %d offers empty", vt, s);
                if (s < 6) e.w[s] = ids[k];
                else e.tank = ids[k];
                if (hg_ws_check(&e, NULL) != HG_WS_OK) WHY("VT %d slot %d option %02X rejected", vt, s, ids[k]);
            }
            for (id = 0; s < 6 && id < nmax; id++) { /* jede nicht angebotene Waffe wird abgelehnt, mit diesem Platz */
                lwp_entry e = f;
                int at;
                for (k = 0; k < n && ids[k] != id; k++) {
                }
                if (k < n) continue;
                e.w[s] = (uint8_t)id;
                if (hg_ws_check(&e, &at) == HG_WS_OK || at != s) WHY("VT %d slot %d weapon %02X accepted (at %d)", vt, s, id, at);
            }
        }
    }
    if (!why[0] && fixvt >= 0) {
        lwp_entry e;
        int at, c;
        hg_ws_factory(fixvt, 0, &e);
        e.w[fixslot] = (uint8_t)(e.w[fixslot] ^ 1);
        c = hg_ws_check(&e, &at);
        if (c != HG_WS_FIXED || at != fixslot) WHY("fixed slot reason (%d at %d)", c, at);
    }
    {
        lwp_entry e;
        int at;
        hg_ws_factory(0, 1, &e);
        e.w[3] = LWP_NONE;
        if (hg_ws_check(&e, &at) != HG_WS_EMPTY1 || at != 3) WHY("sub 1 empty reason");
    }
    if (!why[0])
        GT_PASS("74ah W897 Weapon shop rule", "%d VTs: options per slot = exactly what lwp_build accepts (%d options, %d fixed slots "
                "= factory only), every other weapon rejected at its slot, reasons fixed/empty/not allowed", nvt, nopt, nfix);
    else GT_FAIL("74ah W897 Weapon shop rule", "%s", why);

    /* b Fenster */
    why[0] = 0;
    t_mods_root(root, sizeof root);
    hangar_render_off(3, NULL, 1920, 1080, 96, NULL);
    W = (hg_wshop_t *)hangar_test_state(31);
    hangar_test_click(T_W_VT, 3); /* Juggernaut */
    if (W->vt != 3) WHY("VT pick");
    for (s = 0; s < HG_WS_SLOTS; s++) {
        lwp_vt v;
        const int fixed = hg_ws_vt(3, &v) && s < 6 && v.fixed[s];
        if (hangar_test_hit(T_W_SLOT, s, NULL, NULL) == fixed) WHY("slot %d control (fixed %d)", s, fixed);
    }
    {
        const int n = hg_ws_options(3, 1, ids, LWP_LIST_MAX);
        hangar_test_click(T_W_SLOT, 1);
        if (hangar_test_dd_n() != n) WHY("main 2 list = options (%d / %d)", hangar_test_dd_n(), n);
        hangar_test_dd_pick(n > 1 ? 1 : 0);
        if (W->e[3][0].w[1] != ids[n > 1 ? 1 : 0]) WHY("main 2 set");
    }
    hangar_test_click(T_W_TYPE, 1);
    hangar_test_click(T_W_SLOT, 6);
    hangar_test_dd_pick(hangar_test_dd_n() - 1);
    if (W->type != 1) WHY("type B");
    /* Vergleich + Uebernahme */
    hangar_test_ws_cmp(100 + t_item("Brawler sets (Juggernaut)"));
    hangar_rerender(NULL);
    if (!hangar_test_hit(T_W_USE, 2, NULL, &en)) WHY("compare use buttons");
    if (en) {
        hangar_test_click(T_W_USE, 2);
        if (!hg_ws_same(&W->e[3][2], &W->ce[3][2]) || !W->has[3][2]) WHY("use TYPE C from compare");
    }
    /* Speichern (Made) */
    n0 = *(int *)hangar_test_state(7);
    strcpy_s(W->name, sizeof W->name, "Shop test");
    if (!hangar_test_hit(T_W_SAVE, 0, NULL, &en) || !en) WHY("save enabled");
    hangar_test_click(T_W_SAVE, 0);
    hangar_test_click(T_D_OK, 0);
    k = t_item("Shop test");
    if (k < 0 || *(int *)hangar_test_state(7) != n0 + 1) WHY("saved (%d -> %d)", n0, *(int *)hangar_test_state(7));
    else {
        const hg_item_t *it = (const hg_item_t *)hangar_test_state(8) + k;
        int i, nin = 0;
        if (it->src != HG_SRC_MADE || it->kind != HG_K_WS || hg_coll_load_ws(root, NULL, it, &d) != 0) WHY("made weapon sets");
        for (vt = 0; vt < 32; vt++)
            for (t = 0; t < 3; t++) nin += hangar_test_ws_in(vt, t);
        if (d.n != nin) WHY("saved %d sets, %d in the shop", d.n, nin);
        for (i = 0; i < d.n; i++)
            if (!hg_ws_same(&d.e[i], &W->e[d.e[i].vt][d.e[i].type]) || hg_ws_check(&d.e[i], NULL) != HG_WS_OK) WHY("saved set %d differs", i);
    }
    /* ungueltig: weder speichern noch anwenden */
    n0 = *(int *)hangar_test_state(7);
    hangar_test_ws_set(3, 0, 0, 0xFF); /* Haupt 1 leer */
    /* R1: beide Speichern-Knoepfe gesperrt (Grund als Tooltip und Zeile), Klick bewirkt nichts */
    hangar_rerender(NULL);
    if (!hangar_test_hit(T_W_SAVE, 0, NULL, &en) || en || !hangar_test_hit(T_W_SAVEAPPLY, 0, NULL, &en) || en)
        WHY("invalid set: save buttons disabled");
    if (hangar_test_click(T_W_SAVE, 0) || hangar_test_click(T_W_SAVEAPPLY, 0)) WHY("disabled save buttons do nothing");
    if (*(int *)hangar_test_state(6) != 0 || *(int *)hangar_test_state(7) != n0) WHY("invalid set saved or dialog open");
    {
        static hg_ctx_t c;
        static hg_rom_t r;
        hg_tx_t tx;
        lwp_entry e;
        wchar_t hdd[800];
        t_rom(&r);
        wcscpy_s(hdd, 800, E.hdd);
        if (hg_ctx_load(&c, hdd, "TESTER", &r) == 0 && c.np > 0) {
            hg_tx_begin(&c, &tx);
            hg_ws_factory(3, 0, &e);
            e.w[0] = LWP_NONE;
            if (hg_tx_set(&c, &tx, 0, &e) != -1 || tx.changes) WHY("apply of an invalid set refused");
            hg_tx_end(&tx);
            hg_ctx_free(&c);
        } else WHY("ctx");
    }
    hangar_test_click(T_W_TYPE, 0);
    hangar_test_click(T_W_RESETT, 0);
    if (hg_ws_check(&W->e[3][0], NULL) != HG_WS_OK || W->has[3][0]) WHY("reset type");
    /* Save & apply -> Apply-Dialog mit dem neuen Eintrag */
    strcpy_s(W->name, sizeof W->name, "Shop apply");
    hangar_test_click(T_W_SAVEAPPLY, 0);
    hangar_test_click(T_D_OK, 0);
    if (*(int *)hangar_test_state(6) != 1 || *(int *)hangar_test_state(25) != t_item("Shop apply")) WHY("save & apply opens apply");
    hangar_test_click(T_D_CANCEL, 0);
    /* Sammlung -> "Edit in Weapon shop..." */
    hangar_test_click(T_NAV, 1);
    k = t_item("Brawler sets (Juggernaut)");
    hangar_test_click(T_C_ITEM, k);
    if (!hangar_test_hit(T_C_WEDIT, k, NULL, &en) || !en) WHY("collection: edit in weapon shop");
    hangar_test_click(T_C_WEDIT, k);
    if (*(int *)hangar_test_state(12) != 3 || W->vt != 3 || !W->has[3][0] || strncmp(W->name, "Copy of", 7)) WHY("weapon shop from collection (%s)", W->name);
    /* Layout im kleinsten Fenster */
    {
        static const int kD[3] = { 96, 120, 144 };
        int dd;
        for (dd = 0; dd < 3 && !why[0]; dd++) {
            char w[60];
            hangar_render_off(3, NULL, MulDiv(1366, kD[dd], 96), MulDiv(768, kD[dd], 96), kD[dd], NULL);
            hangar_test_ws_cmp(1);
            hangar_rerender(NULL);
            _snprintf_s(w, sizeof w, _TRUNCATE, "weapon shop @%d", kD[dd]);
            if (!t_layout_ok(why, sizeof why, w)) break;
        }
    }
    if (!why[0])
        GT_OK("74ah W897 Weapon shop window: VT list, slot lists = options (fixed slots locked), type B tank, compare + use type, "
              "save as Made = shop sets, invalid set neither saved nor applied (also hg_tx_set), reset, save & apply, "
              "edit a copy from the collection, layout 1366x768 at 100/125/150 %");
    else GT_FAIL("74ah W897 Weapon shop window", "%s", why);
}

/* ------------------------------------------------------------------ R1: Befunde der Sicherheitspruefung */
static int t_bk_count(const wchar_t *must, int *has)
{
    wchar_t pat[900];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int n = 0;
    if (has) *has = 0;
    _snwprintf_s(pat, 900, _TRUNCATE, L"%s\\_backup\\hangar-*", E.hdd);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        n++;
        if (has && must && !wcscmp(fd.cFileName, must)) *has = 1;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

static void t_r1_pat(lcs_pat *lp, int h0)
{
    int k;
    memset(lp, 0, sizeof *lp);
    for (k = 0; k < LCS_NPART; k++) {
        lp->p[k].h = (uint8_t)((h0 + k * 5) % 101);
        lp->p[k].l = 55;
        lp->p[k].s = 35;
    }
}

static int t_orig_has(const char *ref)
{
    static hg_orig_t o[HG_MAXO];
    const int n = hg_orig_load(E.hdd, o, HG_MAXO);
    int i;
    for (i = 0; i < n; i++)
        if (!strcmp(o[i].ref, ref)) return 1;
    return 0;
}

static void w897_r1_core(int *pass, int *fail)
{
    char why[400] = "", err[200];
    static hg_rom_t r;
    static hg_ctx_t c;
    static uint8_t f0[LWPF_SIZE], f1[LWPF_SIZE];
    hg_tx_t t;
    hg_step_t st[4];
    hg_undo_res ur;
    lcs_pat lp;
    wchar_t p[1000], bk[900];
    int i, rc, ai, has, n0;
    t_rom(&r);
    /* MUSS 1: 300 alte Sicherungen, deren Ortszeit im Namen in der Zukunft liegt und gegenlaeufig zur Nummer ist */
    _snwprintf_s(bk, 900, _TRUNCATE, L"%s\\_backup", E.hdd);
    t_rm(bk);
    CreateDirectoryW(bk, NULL);
    for (i = 0; i < 300; i++) {
        const int sec = 299 - i;
        char m[80];
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\hangar-20990101-%02d%02d%02d", bk, sec / 3600, (sec / 60) % 60, sec % 60);
        CreateDirectoryW(p, NULL);
        wcscat_s(p, 1000, L"\\manifest.txt");
        _snprintf_s(m, sizeof m, _TRUNCATE, "#label\told %d\n#seq\t%d\n", i + 1, i + 1);
        t_put(p, m, strlen(m));
    }
    hg_ctx_load(&c, E.hdd, "TESTER", &r);
    ai = -1;
    for (i = 0; i < c.np; i++)
        if (!strcmp(c.p[i].name, "AAA")) ai = i;
    if (ai < 0) WHY("pilot AAA");
    t_pilot_path(p, 1000, HG_MODE_LINK);
    t_get(p, f0, LWPF_SIZE);
    t_r1_pat(&lp, 7);
    hg_tx_begin(&c, &t);
    hg_tx_pattern(&c, &t, ai, 10, 0, &lp, 1, HG_O_MOD, "col:r1-real", "R1 real");
    rc = hg_commit(&c, &t, "r1 real", err, sizeof err);
    hg_tx_end(&t);
    if (rc != 0) WHY("commit (%d %s)", rc, err);
    if (hg_hist(E.hdd, st, 4) < 2 || strcmp(st[0].label, "r1 real") || strcmp(st[1].label, "old 300"))
        WHY("history: newest by number, not by folder time (%s / %s)", st[0].label, st[1].label);
    n0 = t_bk_count(L"hangar-20990101-000459", &has); /* Nummer 1 = aelteste */
    if (n0 != 200 || has) WHY("rotation keeps the newest 200 (%d, oldest %s)", n0, has ? "kept" : "gone");
    t_bk_count(L"hangar-20990101-000000", &has); /* Nummer 300 */
    if (!has) WHY("rotation keeps number 300");
    rc = hg_undo(E.hdd, st, &ur, err, sizeof err);
    t_get(p, f1, LWPF_SIZE);
    if (rc != 0 || strcmp(st[0].label, "r1 real") || ur.written != 1 || !ur.meta || memcmp(f0, f1, LWPF_SIZE) || t_orig_has("col:r1-real"))
        WHY("undo takes the newest step with origins (%d %s, meta %d)", rc, st[0].label, ur.meta);
    hg_ctx_free(&c);
    /* MUSS 1: Manifestzeilen passen nicht (Datei seitdem gespielt) -> Herkunft bleibt */
    hg_ctx_load(&c, E.hdd, "TESTER", &r);
    hg_tx_begin(&c, &t);
    hg_tx_pattern(&c, &t, ai, 10, 0, &lp, 1, HG_O_MOD, "col:r1-kept", "R1 kept");
    hg_commit(&c, &t, "r1 kept", err, sizeof err);
    hg_tx_end(&t);
    t_get(p, f1, LWPF_SIZE);
    f1[LWPF_HDR + 0x9000] ^= 1;
    t_put(p, f1, LWPF_SIZE);
    rc = hg_undo(E.hdd, NULL, &ur, err, sizeof err);
    if (rc != 0 || ur.changed != 1 || ur.meta || !t_orig_has("col:r1-kept")) WHY("played since: origins kept (%d, meta %d)", rc, ur.meta);
    t_put(p, f0, LWPF_SIZE);
    hg_ctx_free(&c);
    if (!why[0])
        GT_OK("74ai W897 R1 undo limit: 300 old backups (folder time against the order) - newest by number in the manifest, "
              "rotation keeps 200, undo restores the real newest step with origins; file played since -> origins kept");
    else GT_FAIL("74ai W897 R1 undo limit", "%s", why);
    /* SOLLTE 3: simulierter Schreibfehler - Sicherungskopie, Herkunftssicherung, Pilotdatei */
    why[0] = 0;
    for (i = 1; i <= 3; i++) {
        hg_step_t s0;
        const int nb = t_bk_count(NULL, NULL);
        hg_hist(E.hdd, &s0, 1);
        hg_ctx_load(&c, E.hdd, "TESTER", &r);
        t_r1_pat(&lp, 20 + i);
        hg_tx_begin(&c, &t);
        hg_tx_pattern(&c, &t, ai, 11, 0, &lp, 1, HG_O_MOD, "col:r1-fail", "R1 fail");
        g_hg_test_fail_write = i;
        rc = hg_commit(&c, &t, "r1 fail", err, sizeof err);
        g_hg_test_fail_write = 0;
        hg_tx_end(&t);
        t_get(p, f1, LWPF_SIZE);
        if (rc != -1 || memcmp(f0, f1, LWPF_SIZE)) WHY("fail %d: refused, file unchanged (%d)", i, rc);
        if (hg_hist(E.hdd, st, 1) < 1 || wcscmp(st[0].dir, s0.dir)) WHY("fail %d: no phantom undo step", i);
        if (i < 3 && t_bk_count(NULL, NULL) != nb) WHY("fail %d: backup folder removed", i);
        if (i == 3 && !strstr(err, "nothing changed")) WHY("fail 3: rolled back (%s)", err);
        if (t_orig_has("col:r1-fail")) WHY("fail %d: origins unchanged", i);
        hg_ctx_free(&c);
    }
    if (!why[0])
        GT_OK("74aj W897 R1 commit failure: simulated write error in backup copy, origins backup and pilot file - refused, "
              "file bit-identical, failed folder removed or marked (no phantom undo step), origins unchanged");
    else GT_FAIL("74aj W897 R1 commit failure", "%s", why);
    /* KANN 5: Teile, die der VT nicht hat (Test-VT 0: 3, 6, 9), bleiben im Spielstand */
    why[0] = 0;
    hg_ctx_load(&c, E.hdd, "TESTER", &r);
    {
        const uint8_t *b0 = hg_patc(c.p[ai].d, 0, 1);
        uint8_t before[HG_ENT];
        int k;
        memcpy(before, b0, HG_ENT);
        t_r1_pat(&lp, 61);
        hg_tx_begin(&c, &t);
        hg_tx_pattern(&c, &t, ai, 0, 1, &lp, 1, HG_O_MOD, "col:r1-parts", "R1 parts");
        for (k = 0; k < HG_NPART; k++) {
            const int same = !memcmp(hg_patc(t.w[ai], 0, 1) + k * 12, before + k * 12, 12);
            if (r.parts[0][k] == same) WHY("part %d: %s", k, r.parts[0][k] ? "written" : "kept");
        }
        hg_tx_end(&t);
    }
    hg_ctx_free(&c);
    if (!why[0]) GT_OK("74ak W897 R1 parts the VT does not have keep their current value in the pilot file");
    else GT_FAIL("74ak W897 R1 missing parts", "%s", why);
    /* SOLLTE 4: UTF-8-sicher kuerzen */
    why[0] = 0;
    {
        char s[40];
        strcpy_s(s, sizeof s, "ab\xC3\xA4\xC3\xB6");
        hg_u8_cut(s, 3);
        if (strcmp(s, "ab")) WHY("cut inside a 2-byte char");
        strcpy_s(s, sizeof s, "ab\xC3\xA4\xC3\xB6");
        hg_u8_cut(s, 4);
        if (strcmp(s, "ab\xC3\xA4")) WHY("cut after a whole char");
        strcpy_s(s, sizeof s, "x\xE2\x80");
        hg_u8_cut(s, 30);
        if (strcmp(s, "x")) WHY("half char at the end dropped");
        strcpy_s(s, sizeof s, "x\xF0\x9F\x98\x80");
        hg_u8_cut(s, 30);
        if (strcmp(s, "x\xF0\x9F\x98\x80")) WHY("whole 4-byte char kept");
    }
    if (!why[0]) GT_OK("74al W897 R1 UTF-8 cut only at character boundaries (inside, after, half and whole 4-byte char)");
    else GT_FAIL("74al W897 R1 UTF-8 cut", "%s", why);
}

/* MUSS 2: Neulesen bei offenem Dialog (WM_TIMER/WM_ACTIVATE/hg_open -> hg_reload) */
static void w897_r1_dialog(int *pass, int *fail)
{
    char why[400] = "", root[1100], id[64];
    static uint8_t fb[LWPF_SIZE], fa[LWPF_SIZE], g[LWPF_SIZE];
    wchar_t pc[1000], pb[1000], pa[1000], mv[1000];
    static lcs_doc_t cd;
    static hg_pack_info_t inf;
    static lwj_doc_t ws;
    static lcs_doc_t cs;
    const hg_ctx_t *c;
    int k, sel[1];
    t_mods_root(root, sizeof root);
    t_pilot_path(pc, 1000, HG_MODE_CAMP);
    t_pilot_path(pb, 1000, HG_MODE_FREE);
    t_pilot_path(pa, 1000, HG_MODE_LINK);
    t_get(pb, fb, LWPF_SIZE);
    t_get(pa, fa, LWPF_SIZE);
    /* a) Reset-Dialog fuer BRAVO offen, CHARLIE verschwindet -> Index verschiebt sich, Reset trifft trotzdem BRAVO */
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    hangar_test_click(T_PILOT, t_pil_idx("BRAVO"));
    hangar_test_click(T_VTROW, 0);
    hangar_test_click(T_RESET_VT, 0);
    if (*(int *)hangar_test_state(6) != 2) WHY("reset dialog");
    _snwprintf_s(mv, 1000, _TRUNCATE, L"%s.r1", pc);
    MoveFileW(pc, mv);
    hangar_test_reload();
    c = (const hg_ctx_t *)hangar_test_state(3);
    k = *(int *)hangar_test_state(9);
    if (*(int *)hangar_test_state(6) != 2 || k < 0 || k >= c->np || strcmp(c->p[k].name, "BRAVO")) WHY("index follows BRAVO (%d)", k);
    hangar_test_click(T_D_OK, 0);
    t_get(pb, g, LWPF_SIZE);
    if (!memcmp(g, fb, LWPF_SIZE)) WHY("reset hit BRAVO");
    t_get(pa, g, LWPF_SIZE);
    if (memcmp(g, fa, LWPF_SIZE)) WHY("AAA untouched");
    hangar_test_click(T_UNDO, 0);
    t_get(pb, g, LWPF_SIZE);
    if (memcmp(g, fb, LWPF_SIZE)) WHY("undo BRAVO");
    MoveFileW(mv, pc);
    /* b) Reset-Dialog offen, der Pilot selbst verschwindet -> Dialog zu, Meldung, nichts geschrieben */
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    hangar_test_click(T_PILOT, t_pil_idx("BRAVO"));
    hangar_test_click(T_VTROW, 0);
    hangar_test_click(T_RESET_VT, 0);
    _snwprintf_s(mv, 1000, _TRUNCATE, L"%s.r1", pb);
    MoveFileW(pb, mv);
    hangar_test_reload();
    c = (const hg_ctx_t *)hangar_test_state(3);
    k = *(int *)hangar_test_state(9);
    if (*(int *)hangar_test_state(6) != 0 || !((const char *)hangar_test_state(5))[0]) WHY("pilot gone: dialog closed with a message");
    if (k < -1 || k >= c->np) WHY("pilot index valid (%d)", k);
    if (hangar_test_click(T_D_OK, 0)) WHY("no confirm after closing");
    MoveFileW(mv, pb);
    t_get(pb, g, LWPF_SIZE);
    if (memcmp(g, fb, LWPF_SIZE)) WHY("BRAVO untouched");
    /* c) H.pilot = -1 bei offenem Reset-Dialog: kein p[-1], nichts geschrieben */
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    hangar_test_click(T_PILOT, t_pil_idx("BRAVO"));
    hangar_test_click(T_VTROW, 0);
    hangar_test_click(T_RESET_VT, 0);
    *(int *)hangar_test_state(9) = -1;
    hangar_test_click(T_D_OK, 0);
    hangar_rerender(NULL);
    t_get(pb, g, LWPF_SIZE);
    if (memcmp(g, fb, LWPF_SIZE) || *(int *)hangar_test_state(6) != 0) WHY("pilot -1: nothing written, dialog closed");
    /* d) Apply-Dialog offen, der Sammlungseintrag verschwindet -> Dialog zu, nichts geschrieben */
    memset(&cd, 0, sizeof cd);
    strcpy_s(cd.name, sizeof cd.name, "R1 vanishing");
    cd.ns = 1;
    t_lcs_scheme(&cd.s[0], "R1 vanishing", LCS_ANY, 0, 12, 40, 50);
    hg_coll_add_cs(root, &cd, HG_SRC_MADE, "", "", id, sizeof id);
    hangar_render_off(1, NULL, 1920, 1080, 96, NULL);
    k = t_item("R1 vanishing");
    if (k < 0) WHY("test item");
    hangar_test_click(T_C_APPLY, k);
    if (*(int *)hangar_test_state(6) != 1) WHY("apply dialog");
    hangar_test_click(T_D_OK, 0); /* Vorschau */
    {
        const hg_item_t *it = (const hg_item_t *)hangar_test_state(8);
        hg_coll_remove(root, &it[k]);
    }
    hangar_test_reload();
    if (*(int *)hangar_test_state(6) != 0) WHY("item gone: dialog closed");
    hangar_test_click(T_D_OK, 0);
    t_get(pb, g, LWPF_SIZE);
    if (memcmp(g, fb, LWPF_SIZE)) WHY("item gone: BRAVO untouched");
    t_get(pa, g, LWPF_SIZE);
    if (memcmp(g, fa, LWPF_SIZE)) WHY("item gone: AAA untouched");
    if (!why[0])
        GT_OK("74am W897 R1 reload with an open dialog: reset follows the pilot by file (index shift), pilot or collection "
              "entry gone -> dialog closed with a message and nothing written, pilot -1 never reaches p[-1]");
    else GT_FAIL("74am W897 R1 reload with an open dialog", "%s", why);
    /* SOLLTE 4: neutrale Credits */
    why[0] = 0;
    hangar_render_off(4, NULL, 1920, 1080, 96, NULL);
    sel[0] = t_item("Desert Fox");
    if (sel[0] < 0 || hg_pack_build(root, NULL, (const hg_item_t *)hangar_test_state(8), sel, 1, "Credits", "", "", &ws, &cs, &inf) != 0)
        WHY("pack");
    if (strncmp(cs.credits, "Includes Desert Fox by", 22) || strstr(cs.credits, "permission")) WHY("neutral credits (%s)", cs.credits);
    if (!why[0]) GT_OK("74an W897 R1 share pack credits neutral: \"Includes <item> by <author>\" without a permission claim");
    else GT_FAIL("74an W897 R1 credits", "%s", why);
}

/* W896: Piloten fuer die Faelle der LoC-Frage - 1 = frische drei Piloten, 0 = keine (Dateien geloescht). Pfad je
 * Pilot (0..2) fuer Vorher/Nachher-Vergleiche. */
void w897_t_pilots(int on)
{
    wchar_t p[1000];
    int m;
    if (on) {
        static hg_rom_t r;
        t_rom(&r);
        t_mkpilots(&r, 1);
        return;
    }
    for (m = 0; m < 3; m++) {
        t_pilot_path(p, 1000, m);
        DeleteFileW(p);
    }
}

void w897_t_pilot_path(wchar_t *out, size_t cap, int mode)
{
    t_pilot_path(out, cap, mode);
}

__declspec(noinline) void w897_gui_selftest(int *pass, int *fail)
{
    const int g0 = g_game, wp0 = g_loc_wpreset;
    if (!t_env_up()) {
        GT_FAIL("74ae W897 environment", "%s", "temp folder");
        return;
    }
    loctab_set_game(LGAME_LOC);
    w897_format(pass, fail);
    w897_rom(pass, fail);
    w897_pilots(pass, fail);
    w897_write(pass, fail);
    w897_coll(pass, fail);
    { /* Fenster-Faelle: frische Piloten */
        static hg_rom_t r;
        t_rom(&r);
        t_mkpilots(&r, 1);
    }
    w897_window(pass, fail);
    w897_rule(pass, fail); /* 2b */
    w897_near(pass, fail);
    w897_paint(pass, fail);
    w897_share(pass, fail); /* 2c */
    w897_weapon(pass, fail); /* 2d */
    w897_r1_dialog(pass, fail); /* R1 */
    w897_r1_core(pass, fail);
    w922_gui_selftest(pass, fail); /* W922 HANGAR-EDIT: gleiche Umgebung (Piloten, Sammlung) */
    w925_gui_selftest(pass, fail); /* W925 HANGAR-PILOT-EDIT */
    w936_gui_selftest(pass, fail); /* W936 HANGAR-INSIGNIA-UX: Insignia-Seite + alle Seiten ohne verdeckte Bedienelemente */
    w927_gui_selftest(pass, fail); /* W927 HANGAR-APPLY-MATRIX */
    hangar_close();
    w896_loc_selftest(pass, fail); /* W896 QUESTIONS: LoC-Frage im selben Test-Ordner (Piloten, Werkstabelle, Tabelle) */
    t_env_down();
    g_loc_wpreset = wp0;
    loctab_set_game(g0);
}

/* ------------------------------------------------------------------ Spielpruefung (Test-CLI) */
/* --hangar-apply <hdd> <image> <vt> <file.sbcolors.json> [<file.sbloadout.json>]: Werkstabelle aus dem Abbild (wie der
 * Hangar), System-Link-Pilot der Test-HDD, Livery 0 (bzw. Schema 0 in alle 4 Patterns) auf den VT, Waffensaetze des VT
 * aus der Datei; Schreiben mit Sicherung (hg_commit). Rueckgabe 0 = geschrieben. */
int w897_cli_apply(int argc, char **argv, int ai)
{
    static hg_rom_t rom;
    static hg_ctx_t c;
    static lcs_doc_t cd;
    static lwj_doc_t wd;
    wchar_t hdd[1000], p[1000];
    uint8_t *xb = NULL;
    size_t xn = 0;
    lgame_img_t gi;
    hg_tx_t t;
    char err[200];
    int vt, k, n = 0, parts = 0, rc;
    if (ai + 3 >= argc) {
        printf("usage: --hangar-apply <hdd> <image> <vt> <file.sbcolors.json> [<file.sbloadout.json>]\n");
        return 2;
    }
    u8_to_w(argv[ai], hdd, 1000);
    vt = atoi(argv[ai + 2]);
    if (lgame_xbe_bytes(argv[ai + 1], &xb, &xn) != 0) {
        printf("hangar-apply: image not readable\n");
        return 1;
    }
    memset(&gi, 0, sizeof gi);
    lgame_check_xbe(xb, xn, &gi);
    rc = gi.kind == LGAME_IMG_LOC && !gi.ver_unknown ? hg_rom_from_xbe(xb, xn, &rom) : -1;
    free(xb);
    if (rc != 0) {
        printf("hangar-apply: factory table not readable from this image (kind %d)\n", gi.kind);
        return 1;
    }
    for (k = 0; k < HG_NVT * HG_NPART; k++) parts += rom.parts[k / HG_NPART][k % HG_NPART];
    for (k = 0; k < HG_NVT; k++) n += rom.parts[k][0];
    printf("hangar-apply: factory table from the local game: %d VTs with parts, %d parts\n", n, parts);
    if (hg_ctx_load(&c, hdd, "", &rom) != 0 || c.np < 1 || !c.p[0].d) {
        printf("hangar-apply: no System Link pilot in this HDD\n");
        return 1;
    }
    u8_to_w(argv[ai + 3], p, 1000);
    if (lcs_read_file(p, &cd) != LCS_OK) {
        printf("hangar-apply: color file refused: %s\n", cd.detail);
        hg_ctx_free(&c);
        return 1;
    }
    hg_tx_begin(&c, &t);
    for (k = 0; k < HG_NPAT; k++)
        hg_tx_pattern(&c, &t, 0, vt, k, cd.nl ? &cd.l[0].pat[k] : &cd.s[0].c, 1, HG_O_FILE, "col:cli", cd.name);
    printf("hangar-apply: %s -> pilot %s VT %d: %d pattern(s) changed\n", cd.name, c.p[0].name, vt, t.changes);
    if (ai + 4 < argc) {
        int i, s = 0;
        u8_to_w(argv[ai + 4], p, 1000);
        if (lwj_read_file(p, &wd) != LWJ_OK) {
            printf("hangar-apply: weapon-set file refused: %s\n", wd.detail);
        } else {
            for (i = 0; i < wd.n; i++)
                if (wd.e[i].vt == vt) s += hg_tx_set(&c, &t, 0, &wd.e[i]) >= 0;
            hg_tx_ws_origin(&c, &t, 0, vt, HG_O_FILE, "ws:cli", wd.name);
            printf("hangar-apply: weapon sets of VT %d: %d set(s) written\n", vt, s);
        }
    }
    rc = hg_commit(&c, &t, "CLI apply", err, sizeof err);
    printf("hangar-apply: commit %d %s (changes %d)\n", rc, err, t.changes);
    hg_tx_end(&t);
    hg_ctx_free(&c);
    return rc == 0 ? 0 : 1;
}

/* W897 2b Spielpruefung: --hangar-paint-demo <image> <outdir> - im Paint shop (offscreen, Test-Klicks, eigener TEMP-Ordner)
 * mit der Werkstabelle des Abbilds eine Livery bauen (Vitzh: UPPER BODY Signal red, LEG A/B Navy aus der Palette,
 * LOWER BODY per Regler 11/100/100, STANDARD nach URBAN kopiert), als "Made in Hangar" speichern und fuer neue Piloten
 * anwenden. Ausgabe: <outdir>\paint_demo.sbcolors.json, newpilots_colors.txt, paint_demo_1920.png. Rueckgabe 0 = ok. */
int w897_cli_paint(int argc, char **argv, int ai)
{
    static hg_rom_t rom;
    static lcs_doc_t cd;
    static lcr_entry tab[LCR_MAXE];
    wchar_t out[900], p[1000], tp[1200], rp[900];
    char root[1100], png[1200], nm[96];
    uint8_t *xb = NULL;
    size_t xn = 0;
    lgame_img_t gi;
    hg_paint_t *P;
    int rc, k, nt;
    if (ai + 1 >= argc) {
        printf("usage: --hangar-paint-demo <image> <outdir>\n");
        return 2;
    }
    u8_to_w(argv[ai + 1], out, 900);
    if (lgame_xbe_bytes(argv[ai], &xb, &xn) != 0) {
        printf("paint-demo: image not readable\n");
        return 1;
    }
    memset(&gi, 0, sizeof gi);
    lgame_check_xbe(xb, xn, &gi);
    rc = gi.kind == LGAME_IMG_LOC && !gi.ver_unknown ? hg_rom_from_xbe(xb, xn, &rom) : -1;
    free(xb);
    if (rc != 0 || !t_env_up()) {
        printf("paint-demo: factory table / environment failed\n");
        return 1;
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED); /* Bild (WIC) */
    _snwprintf_s(rp, 900, _TRUNCATE, L"%s\\vt_factory_game.bin", E.root); /* nur im eigenen TEMP-Ordner */
    hg_rom_save(rp, &rom);
    wcscpy_s(g_hg_test_rom, 600, rp);
    loctab_set_game(LGAME_LOC);
    hangar_init(); /* Haken fuer "New pilots" (im Launcher beim Aufbau der LoC-Seite) */
    t_mods_root(root, sizeof root);
    hangar_render_off(2, NULL, 1920, 1080, 96, NULL);
    P = (hg_paint_t *)hangar_test_state(20);
    hangar_test_click(T_P_SWATCH, 0);
    hangar_test_click(T_PK_CHIP, 10); /* Signal red */
    hangar_test_click(T_D_OK, 0);
    for (k = 1; k <= 2; k++) {
        hangar_test_click(T_P_SWATCH, k);
        hangar_test_click(T_PK_CHIP, 12); /* Navy */
        hangar_test_click(T_D_OK, 0);
    }
    hangar_test_slider(4, 0, 11);
    hangar_test_slider(4, 1, 100);
    hangar_test_slider(4, 2, 100);
    hangar_rerender(NULL);
    hangar_test_click(T_P_COPYTO, 0);
    hangar_test_dd_pick(1); /* URBAN */
    hangar_test_click(T_P_COPY, 0);
    strcpy_s(P->name, sizeof P->name, "Paint demo");
    _snprintf_s(png, sizeof png, _TRUNCATE, "%s\\paint_demo_1920.png", argv[ai + 1]);
    hangar_rerender(png);
    k = hangar_test_click(T_P_SAVELIV, 0);
    k = k * 10 + hangar_test_click(T_D_OK, 0);
    printf("paint-demo: save clicks %02d, collection %s, status: %s\n", k, root, (char *)hangar_test_state(5));
    k = t_item("Paint demo");
    rc = 1;
    if (k >= 0 && hg_coll_load_cs(root, (const hg_item_t *)hangar_test_state(8) + k, &cd) == 0) {
        _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\paint_demo.sbcolors.json", out);
        rc = lcs_write_file(p, &cd) == 0 ? 0 : 1;
        printf("paint-demo: livery saved as Made (%s), exported %d\n", cd.l[0].name, rc);
    }
    hangar_test_click(T_NAV, 0);
    hangar_test_click(T_PILOT, -1);
    hangar_test_click(T_NEWP_LIV, 0);
    hangar_test_click(T_D_OK, 0);
    hangar_test_click(T_D_OK, 0);
    hangar_test_ncol_path(tp, 1200);
    nt = hg_lcr_load(tp, tab, LCR_MAXE, nm, sizeof nm);
    _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\newpilots_colors.txt", out);
    if (nt <= 0 || !CopyFileW(tp, p, FALSE)) rc = 1;
    {
        char t8[1200];
        w_to_u8(tp, t8, (int)sizeof t8);
        printf("paint-demo: new pilots table %s: %d entries (%s), status: %s\n", t8, nt, nm, (char *)hangar_test_state(5));
    }
    t_env_down();
    CoUninitialize();
    return rc;
}

/* W897 2d Spielpruefung: --hangar-weapon-demo <outdir> - im Weapon shop (offscreen, Test-Klicks, eigener TEMP-Ordner)
 * Vitzh TYPE A Haupt 2 / Neben 2 und TYPE B Haupt 2 auf eine andere erlaubte Waffe, als "Made in Hangar" speichern,
 * <outdir>\weapon_demo.sbloadout.json schreiben; danach Haupt 1 leer -> Speichern muss ablehnen. Rueckgabe 0 = ok. */
static int t_pick_other(int slot)
{
    hg_wshop_t *W = (hg_wshop_t *)hangar_test_state(31);
    uint8_t ids[LWP_LIST_MAX];
    const int n = hg_ws_options(W->vt, slot, ids, LWP_LIST_MAX);
    const uint8_t cur = slot < 6 ? W->e[W->vt][W->type].w[slot] : W->e[W->vt][W->type].tank;
    int k;
    for (k = 0; k < n && (ids[k] == cur || ids[k] == LWP_NONE); k++) {
    }
    if (k >= n) return -1;
    hangar_test_click(T_W_SLOT, slot);
    hangar_test_dd_pick(k);
    return ids[k];
}

int w897_cli_weapon(int argc, char **argv, int ai)
{
    static lwj_doc_t d;
    hg_wshop_t *W;
    char root[1100];
    wchar_t p[1000];
    int rc = 1, k, n0, t, s;
    if (ai >= argc) {
        printf("usage: --hangar-weapon-demo <outdir>\n");
        return 2;
    }
    if (!t_env_up()) return 1;
    loctab_set_game(LGAME_LOC);
    hangar_init();
    t_mods_root(root, sizeof root);
    hangar_render_off(3, NULL, 1920, 1080, 96, NULL);
    W = (hg_wshop_t *)hangar_test_state(31);
    hangar_test_click(T_W_VT, 0);
    hangar_test_click(T_W_TYPE, 0);
    printf("weapon-demo: Vitzh TYPE A main 2 -> %d, sub 2 -> %d\n", t_pick_other(1), t_pick_other(4));
    hangar_test_click(T_W_TYPE, 1);
    printf("weapon-demo: Vitzh TYPE B main 2 -> %d\n", t_pick_other(1));
    strcpy_s(W->name, sizeof W->name, "Weapon demo");
    n0 = *(int *)hangar_test_state(7);
    hangar_test_click(T_W_SAVE, 0);
    hangar_test_click(T_D_OK, 0);
    k = t_item("Weapon demo");
    if (k >= 0 && hg_coll_load_ws(root, NULL, (const hg_item_t *)hangar_test_state(8) + k, &d) == 0) {
        for (t = 0; t < d.n; t++) {
            printf("weapon-demo: saved %s TYPE %c:", lcs_vt_name(d.e[t].vt), 'A' + d.e[t].type);
            for (s = 0; s < 6; s++) printf(" %s", d.e[t].w[s] == LWP_NONE ? "-" : lwj_weapon_name(s >= 3, d.e[t].w[s]));
            printf(" tank %d, rule %s\n", d.e[t].tank, hg_ws_check(&d.e[t], NULL) == HG_WS_OK ? "ok" : "INVALID");
        }
        {
            wchar_t w[1000];
            u8_to_w(argv[ai], w, 1000);
            _snwprintf_s(p, 1000, _TRUNCATE, L"%s\\weapon_demo.sbloadout.json", w);
        }
        rc = lwj_pack_write(&d, "0.10", 0, p) == 0 ? 0 : 1;
        printf("weapon-demo: saved as Made (%d -> %d items), exported %d\n", n0, *(int *)hangar_test_state(7), rc);
    }
    /* ungueltig: Haupt 1 leer */
    hangar_test_click(T_W_TYPE, 0);
    hangar_test_ws_set(0, 0, 0, 0xFF);
    n0 = *(int *)hangar_test_state(7);
    hangar_test_click(T_W_SAVE, 0);
    printf("weapon-demo: invalid set (Vitzh TYPE A main 1 empty): dialog %d, items %d -> %d, status: %s\n", *(int *)hangar_test_state(6), n0,
           *(int *)hangar_test_state(7), (const char *)hangar_test_state(5));
    if (*(int *)hangar_test_state(6) != 0 || *(int *)hangar_test_state(7) != n0) rc = 1;
    t_env_down();
    return rc;
}

/* W913 COLOR-PACK: --hangar-pack-check <file.sbcolors.json> <outdir> [<image>] - Farbpaket fuer GameBanana pruefen und packen
 * (offscreen, eigener TEMP-Ordner, Test-Piloten, nie echte Spielstaende): Datei lesen (lcs_parse), Pack wie Share packs ›
 * Export (lcs_pack_write: <outdir>\pack.zip mit <name>.sbcolors.json + README.txt), Zip ueber Hangar › Import file...
 * einspielen (= Datei), als GameBanana-Mod in Mods › Library (mlib_add_colors) und "Use in Hangar..." oeffnet ihn;
 * Bilder Collection / Apply-Eintraege / Vorschau (1920 und 2560); Schema und Livery auf Test-Pilot AAA anwenden,
 * Bytes der Farbtabelle = Menue-Schreibweise, Undo stellt die Datei bitgleich her. Mit <image>: Werkstabelle aus dem
 * LoC-Abbild (nur lesen). Rueckgabe 0 = alles ok. */
/* Teile, die der VT nicht hat (Werkstabelle), schreibt der Hangar nicht - nur vorhandene Teile vergleichen; *np = Zahl */
static int t913_cmp(const hg_rom_t *r, const uint8_t *d, int vt, int pat, const lcs_pat *want, int *np)
{
    const uint8_t *p = hg_patc(d, vt, pat);
    int k, j, bad = 0;
    for (k = 0; k < LCS_NPART; k++) {
        const int v[3] = { want->p[k].h, want->p[k].l, want->p[k].s };
        if (!r->parts[vt][k]) continue;
        if (np) (*np)++;
        for (j = 0; j < 3; j++) {
            const float f = lcs_n2f(v[j]);
            if (want->p[k].fac || memcmp(p + (k * 3 + j) * 4, &f, 4)) bad++;
        }
    }
    return bad;
}

static void t913_shot(const char *out8, const char *name)
{
    char png[1200];
    _snprintf_s(png, sizeof png, _TRUNCATE, "%s\\%s_2560.png", out8, name);
    printf("pack-check: shot %s -> %s\n", name, hangar_rerender(png) == 0 ? "ok" : "FEHLER");
}

int w913_cli_pack(int argc, char **argv, int ai)
{
    static lcs_doc_t d, z;
    static hg_rom_t rom;
    static uint8_t f0[LWPF_SIZE], f1[LWPF_SIZE];
    wchar_t in[1000], out[900], zp[1000], jp[1000], pa[1000], rp[1000];
    char root[1100], id[LML_ID_MAX] = "", lid[LML_ID_MAX] = "", msg[300], t8[1300], work[1300], cand[1300], det[300];
    const char *ver;
    const hg_ctx_t *c;
    lgb_limits_t lim;
    lgb_origin_t org;
    int rc = 0, kind = 0, k, a, row, e, li;
    if (ai + 1 >= argc) {
        printf("usage: --hangar-pack-check <file.sbcolors.json> <outdir> [<image>]\n");
        return 2;
    }
    u8_to_w(argv[ai], in, 1000);
    u8_to_w(argv[ai + 1], out, 900);
    k = lcs_read_file(in, &d);
    printf("pack-check: read %s: %s, %d scheme(s), %d livery(ies), unknown keys %d %s\n", argv[ai], k == LCS_OK ? "ok" : "REFUSED",
           d.ns, d.nl, d.unknown, d.detail);
    if (k != LCS_OK || d.unknown) return 1;
    _snwprintf_s(zp, 1000, _TRUNCATE, L"%s\\pack.zip", out);
    /* Version im README wie ein ausgelieferter Launcher (Test-Build ohne Version: 0.10.0 = erste Fassung mit Farben) */
    ver = lupd_version() && lupd_version()[0] ? lupd_version() : "0.10.0";
    k = lcs_pack_write(&d, ver, 1, zp);
    printf("pack-check: Share packs export (zip, version %s): %s, zip structure %s\n", ver, k == 0 ? "ok" : "FEHLER",
           t_zip_struct_ok(zp) ? "ok" : "FEHLER");
    if (k != 0 || !t_zip_struct_ok(zp)) return 1;
    _snwprintf_s(jp, 1000, _TRUNCATE, L"%s\\pack.sbcolors.json", out);
    if (lcs_pack_write(&d, ver, 0, jp) != 0) return 1;
    if (!t_env_up()) return 1;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED); /* Bilder (WIC) */
    if (ai + 2 < argc) {
        uint8_t *xb = NULL;
        size_t xn = 0;
        lgame_img_t gi;
        memset(&gi, 0, sizeof gi);
        k = lgame_xbe_bytes(argv[ai + 2], &xb, &xn) == 0 ? (lgame_check_xbe(xb, xn, &gi), gi.kind == LGAME_IMG_LOC && !gi.ver_unknown
                                                                ? hg_rom_from_xbe(xb, xn, &rom) : -1) : -1;
        free(xb);
        _snwprintf_s(rp, 1000, _TRUNCATE, L"%s\\vt_factory_game.bin", E.root); /* nur im eigenen TEMP-Ordner */
        if (k != 0 || hg_rom_save(rp, &rom) != 0) {
            printf("pack-check: factory table from the image failed\n");
            t_env_down();
            return 1;
        }
        wcscpy_s(g_hg_test_rom, 600, rp);
        t_mkpilots(&rom, 1); /* Test-Piloten mit dieser Werkstabelle (sonst gelten ihre Muster als eigene) */
        printf("pack-check: factory table from the local game image, test pilots rebuilt\n");
    } else {
        t_rom(&rom);
    }
    loctab_set_game(LGAME_LOC);
    hangar_init();
    t_mods_root(root, sizeof root);
    /* 1) Hangar › Collection › Import file... mit der Zip */
    k = hg_coll_import(root, zp, id, sizeof id, &kind, msg, sizeof msg);
    printf("pack-check: Hangar import of the zip: %s (kind %d) %s\n", k == 0 && kind == HG_K_COL ? "ok" : "FEHLER", kind, msg);
    if (k != 0 || kind != HG_K_COL) rc = 1;
    /* 2) GameBanana-Weg wie der Download (launcher_gui_gbanana.c): Zip -> genau eine .sbcolors.json (lgb_prepare_file),
     * strenger Leser, Mods › Library (Art Colors) mit Herkunft; dann Use in Hangar... */
    w_to_u8(zp, t8, (int)sizeof t8);
    _snprintf_s(work, sizeof work, _TRUNCATE, "%s\\gbwork", E.root8);
    CreateDirectoryA(work, NULL);
    lgb_limits_default(&lim, 0);
    lim.max_entries = LGB_SHARE_MAX_ENTRIES;
    cand[0] = det[0] = 0;
    k = lgb_prepare_file(t8, ".sbcolors.json", LCS_MAX_BYTES, work, &lim, cand, sizeof cand, det, sizeof det, NULL);
    printf("pack-check: GameBanana download path (one exchange file in the zip): rc %d %s\n", k, det);
    if (k != LGB_OK) rc = 1;
    {
        wchar_t cw[1300];
        u8_to_w(cand, cw, 1300);
        memset(&z, 0, sizeof z);
        if (k != LGB_OK || lcs_read_file(cw, &z) != LCS_OK || !lcs_same(&z, &d)) {
            printf("pack-check: file from the zip refused or different: %s\n", z.detail);
            rc = 1;
        }
    }
    memset(&org, 0, sizeof org);
    org.mod_id = 999913, org.file_id = 999913, org.installed = 1797300000; /* erfundene IDs (nur Test-Library) */
    lgb_md5_file(t8, org.md5);
    strcpy_s(org.file_name, sizeof org.file_name, "pack.zip");
    k = mlib_add_colors(cand, d.name, d.author, &org, lid, sizeof lid);
    mlib_refresh();
    mlib_test_filter(LGB_KIND_COLORS);
    row = mlib_test_find(LGB_KIND_COLORS, lid);
    printf("pack-check: Mods > Library (Colors): add %d, rows %d, row %d\n", k, mlib_test_rows(), row);
    if (k != 0 || row < 0) rc = 1;
    if (row >= 0) {
        char want[80];
        mlib_test_select(row);
        on_command(ID_ML_USE, BN_CLICKED);
        _snprintf_s(want, sizeof want, _TRUNCATE, "col:%s", lid);
        k = hangar_is_open() && *(int *)hangar_test_state(12) == 1 && !strcmp((const char *)hangar_test_state(14), want);
        printf("pack-check: Use in Hangar... opens Collection with the pack: %s\n", k ? "ok" : "FEHLER");
        if (!k) rc = 1;
        hangar_close();
    }
    mlib_test_filter(ML_KIND_ALL);
    /* 3) beide Eintraege lesen = Original */
    hangar_render_off(1, NULL, 2560, 1440, 96, NULL);
    {
        const hg_item_t *it = (const hg_item_t *)hangar_test_state(8);
        const int n = *(int *)hangar_test_state(7);
        int got = 0;
        for (k = 0; k < n; k++) {
            if (strcmp(it[k].e.name, d.name)) continue;
            memset(&z, 0, sizeof z);
            a = hg_coll_load_cs(root, &it[k], &z);
            printf("pack-check: collection item \"%s\" src %d (%s): %d schemes, %d liveries, same as file %d\n", it[k].e.name, it[k].src, !strcmp(it[k].id, lid) ? "library" : "import", z.ns, z.nl,
                   a == 0 && z.ns == d.ns && z.nl == d.nl && !memcmp(z.s, d.s, sizeof d.s[0] * d.ns) && !memcmp(z.l, d.l, sizeof d.l[0] * d.nl));
            if (a != 0 || z.ns != d.ns || z.nl != d.nl || memcmp(z.s, d.s, sizeof d.s[0] * d.ns) || memcmp(z.l, d.l, sizeof d.l[0] * d.nl)) rc = 1;
            got++;
        }
        if (got != 2) {
            printf("pack-check: expected 2 collection items (import + library), got %d\n", got);
            rc = 1;
        }
    }
    /* 4) Anwenden auf AAA (System Link) ueber Collection › Apply..., Bilder; Undo */
    t_pilot_path(pa, 1000, HG_MODE_LINK);
    t_get(pa, f0, LWPF_SIZE);
    hangar_render_off(0, NULL, 2560, 1440, 96, NULL);
    hangar_test_click(T_PILOT, t_pil_idx("AAA"));
    hangar_test_click(T_VTROW, 0); /* Vitzh */
    hangar_test_click(T_NAV, 1);
    k = -1;
    {
        const hg_item_t *it = (const hg_item_t *)hangar_test_state(8);
        const int n = *(int *)hangar_test_state(7);
        for (a = 0; a < n; a++)
            if (!strcmp(it[a].e.name, d.name) && !strcmp(it[a].id, lid)) k = a;
    }
    if (k < 0) {
        printf("pack-check: library item not in the collection\n");
        t_env_down();
        return 1;
    }
    hangar_test_click(T_C_ITEM, k);
    t913_shot(argv[ai + 1], "collection");
    e = d.ns > 2 ? 2 : 0; /* drittes Schema */
    hangar_test_click(T_C_APPLY, k);
    hangar_test_click(T_AP_ENTRY, 0);
    t913_shot(argv[ai + 1], "apply_entries");
    hangar_test_dd_pick(e);
    /* W927: aus der Collection gibt es kein "Only <VT>" mehr - wie bisher genau den VT des Schemas (sonst Vitzh) waehlen */
    hangar_test_click(HX_AP_VTMODE, 3);
    hangar_test_click(HX_AP_MNONE, 0);
    hangar_test_click_direct(HX_AP_MCELL, (d.s[e].vt >= 0 ? d.s[e].vt : 0) * 4); /* Zelle evtl. ausserhalb des Ausschnitts */
    t913_shot(argv[ai + 1], "apply_scheme");
    hangar_test_click(T_D_OK, 0); /* Vorschau */
    t913_shot(argv[ai + 1], "apply_preview");
    hangar_test_click(T_D_OK, 0); /* Apply */
    c = (const hg_ctx_t *)hangar_test_state(3);
    a = t_pil_idx("AAA");
    t_get(pa, f1, LWPF_SIZE);
    {
        int np = 0, other = 0, i;
        const int bad = a >= 0 && c->p[a].d ? t913_cmp(&rom, f1, 0, d.s[e].pattern, &d.s[e].c, &np) : 99;
        for (i = 0; i < LWPF_SIZE; i++) {
            const size_t lo = (size_t)(hg_patc(f1, 0, d.s[e].pattern) - f1);
            if ((size_t)i >= lo && (size_t)i < lo + LCR_ENT) continue;
            other += f0[i] != f1[i];
        }
        printf("pack-check: scheme \"%s\" -> AAA Vitzh %s: %d of %d values (parts of this VT x H/L/S) differ from the menu "
               "notation, %d other bytes changed, status: %s\n", d.s[e].name, lcs_pat_name(d.s[e].pattern), bad, np * 3, other,
               (const char *)hangar_test_state(5));
        if (bad || !np || other || !memcmp(f0, f1, LWPF_SIZE)) rc = 1;
    }
    hangar_test_click(T_NAV, 0);
    t913_shot(argv[ai + 1], "pilots_after_scheme");
    hangar_test_click(T_UNDO, 0);
    t_get(pa, f1, LWPF_SIZE);
    printf("pack-check: undo scheme: file %s\n", memcmp(f0, f1, LWPF_SIZE) ? "DIFFERENT" : "bit-identical");
    if (memcmp(f0, f1, LWPF_SIZE)) rc = 1;
    /* Livery (alle VTs, alle 4 Patterns) */
    li = d.nl > 0 ? 0 : -1;
    if (li >= 0) {
        int bad = 0, nvt = 0, np = 0, v, q;
        hangar_render_off(0, NULL, 2560, 1440, 96, NULL);
        hangar_test_click(T_PILOT, t_pil_idx("AAA"));
        hangar_test_click(T_VTROW, 0);
        hangar_test_click(T_NAV, 1);
        hangar_test_click(T_C_ITEM, k);
        hangar_test_click(T_C_APPLY, k);
        hangar_test_click(T_AP_ENTRY, 0);
        hangar_test_dd_pick(d.ns + li);
        hangar_test_click(HX_AP_VTMODE, 1); /* W927: alle VTs (VT-gebundene Livery waere sonst Matrix mit ihrem VT) */
        t913_shot(argv[ai + 1], "apply_livery");
        hangar_test_click(T_D_OK, 0);
        t913_shot(argv[ai + 1], "apply_livery_preview");
        hangar_test_click(T_D_OK, 0);
        t_get(pa, f1, LWPF_SIZE);
        for (v = 0; v < 32; v++) {
            if (!lcs_vt_ok(v) || !rom.parts[v][0]) continue;
            nvt++;
            for (q = 0; q < LCS_NPAT; q++) bad += t913_cmp(&rom, f1, v, q, &d.l[li].pat[q], &np);
        }
        printf("pack-check: livery \"%s\" -> AAA, %d VTs x 4 patterns: %d of %d values differ, status: %s\n", d.l[li].name, nvt, bad, np * 3,
               (const char *)hangar_test_state(5));
        if (bad || nvt < 31) rc = 1;
        hangar_test_click(T_NAV, 0);
        t913_shot(argv[ai + 1], "pilots_after_livery");
        hangar_test_click(T_UNDO, 0);
        t_get(pa, f1, LWPF_SIZE);
        printf("pack-check: undo livery: file %s\n", memcmp(f0, f1, LWPF_SIZE) ? "DIFFERENT" : "bit-identical");
        if (memcmp(f0, f1, LWPF_SIZE)) rc = 1;
    }
    /* 5) Bilder Paint shop (Model look, Silhouette) je Schema/Livery: Eintrag wie "Edit a copy" in den Paint shop laden,
     * Vorschau-VT = VT mit den meisten Teilen (Werkstabelle); nur Anzeige, nichts gespeichert */
    {
        hg_paint_t *P;
        char nm[64];
        int best = 0, bn = -1, v, q, j;
        for (v = 0; v < 32; v++) {
            int n = 0;
            if (!lcs_vt_ok(v)) continue;
            for (q = 0; q < LCS_NPART; q++) n += rom.parts[v][q] != 0;
            if (n > bn) bn = n, best = v;
        }
        printf("pack-check: paint shop preview VT %s (%d parts)\n", lcs_vt_name(best), bn);
        hangar_render_off(2, NULL, 2560, 1440, 96, NULL);
        P = (hg_paint_t *)hangar_test_state(20);
        for (j = 0; j < d.ns + d.nl; j++) {
            P->vt = best;
            if (j < d.ns) {
                for (q = 0; q < HG_NPAT; q++) P->pat[q] = d.s[j].c;
                P->pi = d.s[j].pattern;
                strcpy_s(P->name, sizeof P->name, d.s[j].name);
            } else {
                for (q = 0; q < HG_NPAT; q++) P->pat[q] = d.l[j - d.ns].pat[q];
                P->pi = 0;
                strcpy_s(P->name, sizeof P->name, d.l[j - d.ns].name);
            }
            P->part = 0;
            _snprintf_s(P->start, sizeof P->start, _TRUNCATE, "%s", d.name);
            _snprintf_s(nm, sizeof nm, _TRUNCATE, "paint_%02d", j + 1);
            t913_shot(argv[ai + 1], nm);
        }
    }
    lml_remove(root, LML_K_COLORS, lid);
    mlib_refresh();
    t_env_down();
    CoUninitialize();
    printf("pack-check: %s\n", rc ? "FEHLER" : "ALL OK");
    return rc;
}

/* ------------------------------------------------------------------ Bilder */
void w897_shot_state(const char *st)
{
    char root[1100];
    (void)st;
    if (!t_env_up()) return;
    t_mods_root(root, sizeof root);
    if (root[0]) {
        static hg_item_t chk[4];
        if (hg_coll_scan(root, NULL, chk, 4) == 0) t_coll(root);
    }
    show_page(P_TOOLS);
}

int w897_hangar_shot(const char *st, const char *path)
{
    static const int kSz[3][2] = { { 1366, 768 }, { 1920, 1080 }, { 2560, 1440 } };
    char out[1200], base[1100];
    size_t pl = strlen(path);
    int s, rc = 0;
    if (pl < 5 || pl - 4 >= sizeof base) return 1;
    memcpy(base, path, pl - 4);
    base[pl - 4] = 0;
    for (s = 0; s < 3; s++) {
        const int W = kSz[s][0], Hh = kSz[s][1];
        int tab = 0;
        if (strstr(st, "_coll")) tab = 1;
        if (strstr(st, "_share")) tab = 4;
        if (strstr(st, "_weapon")) tab = 3;
        g_hg_test_running = strstr(st, "_ro") ? 1 : 0;
        hangar_render_off(tab, NULL, W, Hh, 96, NULL);
        if (strstr(st, "_pilots") || strstr(st, "_ro") || strstr(st, "_apply") || strstr(st, "_preview") || strstr(st, "_reset") ||
            strstr(st, "_details") || strstr(st, "_pick")) {
            hangar_test_click(T_PILOT, 1); /* BRAVO */
            hangar_test_click(T_CELL, 0 * 8 + 3);
        }
        if (strstr(st, "_ws") || strstr(st, "_applyws")) {
            hangar_test_click(T_PILOT, 1);
            hangar_test_click(T_CELL, 0 * 8 + 4);
        }
        if (strstr(st, "_newp")) hangar_test_click(T_PILOT, -1);
        if (strstr(st, "_apply") && !strstr(st, "_applyws")) hangar_test_click(T_A_COL, 3);
        if (strstr(st, "_pick")) {
            hangar_test_click(T_A_COL, 3);
            hangar_test_click(T_AP_VTMODE, 2);
            hangar_test_click(T_AP_VTPICK, 7);
            hangar_test_click(T_AP_VTPICK, 14);
        }
        if (strstr(st, "_preview")) {
            hangar_test_click(T_A_COL, 3);
            hangar_test_click(T_AP_PILOT, 2);
            hangar_test_click(T_D_OK, 0);
        }
        if (strstr(st, "_applyws")) hangar_test_click(T_A_WS, 1);
        if (strstr(st, "_reset")) hangar_test_click(T_RESET_VT, 0);
        if (strstr(st, "_details")) hangar_test_click(T_SAVE_PAT, 3);
        if (strstr(st, "_help")) hangar_test_click(T_HELP, 0);
        if (strstr(st, "_coll")) {
            if (strstr(st, "_incl")) { /* W930: "Included with Steelbound" gewaehlt - Hinweis statt Remove, ohne Haken */
                const hg_item_t *it = (const hg_item_t *)hangar_test_state(8);
                int k;
                for (k = 0; k < *(int *)hangar_test_state(7); k++)
                    if (it[k].src == HG_SRC_INCL) {
                        strcpy_s((char *)hangar_test_state(14), HG_REF, it[k].ref);
                        break;
                    }
            } else {
                hangar_test_click(T_C_ITEM, 1);
            }
        }
        /* 2b: Paint shop (BRAVO, Vitzh URBAN = eigene Farben; synthetische Werkstabelle: VT 0 ohne FOOT/L SHOULDER/HEAD) */
        if (strstr(st, "_paint") || strstr(st, "_colorpk") || strstr(st, "_closest") || strstr(st, "_madedt")) {
            hangar_test_click(T_PILOT, 1);
            hangar_test_click(T_CELL, 0 * 8 + 1);
            hangar_rerender(NULL);
            hangar_test_click(T_PAINT, -1);
            hangar_rerender(NULL);
        }
        if (!strcmp(st, "loc_w897_paint")) { /* Bild: einige Teile aus der Palette / per Regler (Lesbarkeit "Model look") */
            static const int kPick[][2] = { { 0, 10 }, { 1, 12 }, { 2, 12 }, { 5, 0 }, { 7, 1 }, { 8, 1 }, { 10, 4 } };
            int q;
            hangar_test_click(T_P_PAT, 0);
            for (q = 0; q < (int)(sizeof kPick / sizeof kPick[0]); q++) {
                hangar_test_click(T_P_SWATCH, kPick[q][0]);
                hangar_test_click(T_PK_CHIP, kPick[q][1]);
                hangar_test_click(T_D_OK, 0);
            }
            hangar_test_slider(4, 0, 11);
            hangar_test_slider(4, 1, 100);
            hangar_test_slider(4, 2, 100);
            hangar_test_click(T_P_ROW, 0);
        }
        if (strstr(st, "_colorpk")) {
            hangar_test_click(T_P_SWATCH, 1);
            hangar_test_click(T_PK_CHIP, 12);
            hangar_test_click(T_D_OK, 0);
            hangar_rerender(NULL);
            hangar_test_click(T_P_SWATCH, 0);
            hangar_test_click(T_PK_CHIP, 10);
        }
        if (strstr(st, "_closest")) {
            static const uint8_t sand[3] = { 0xc2, 0xb2, 0x80 };
            hg_pick_t *K = (hg_pick_t *)hangar_test_state(21);
            hangar_test_click(T_P_SWATCH, 0);
            memcpy(K->want, sand, 3);
            hg_nearest(K->want, &K->res);
        }
        if (strstr(st, "_madedt")) hangar_test_click(T_P_SAVELIV, 0);
        if (strstr(st, "_npdlg") || strstr(st, "_npcolor")) {
            hangar_test_click(T_PILOT, -1);
            hangar_rerender(NULL);
            hangar_test_click(T_NEWP_LIV, 0);
        }
        /* 2c: Share packs - Farben mit Mod-Inhalt (Credits), gemischt; Menu colors */
        if (strstr(st, "_share") || strstr(st, "_mixpack")) {
            hangar_test_share_reset();
            hangar_test_click(T_NAV, 4);
            hangar_test_click(T_S_ITEM, t_item("Desert Fox"));
            hangar_test_click(T_S_ITEM, t_item("Night ops"));
            hangar_test_click(T_S_ITEM, t_item("Steel Wolves livery"));
        }
        if (strstr(st, "_mixpack")) hangar_test_click(T_S_ITEM, t_item("Brawler sets (Juggernaut)"));
        /* 2d: Weapon shop - Juggernaut aus dem Mod, Vergleich Community-Standard, ein Platz geaendert; ungueltig; Speichern */
        if (strstr(st, "_weaponcmp") || strstr(st, "_weaponbad") || strstr(st, "_weaponsave")) {
            hangar_test_ws_start(100 + t_item("Brawler sets (Juggernaut)"));
            hangar_test_ws_cmp(100 + t_item("Community Default Loadouts"));
            ((hg_wshop_t *)hangar_test_state(31))->vt = 3;
            hangar_rerender(NULL);
            hangar_test_click(T_W_SLOT, 1);
            hangar_test_dd_pick(1);
        }
        if (strstr(st, "_weaponbad")) {
            hangar_test_ws_set(3, 0, 3, 0xFF); /* Neben 1 leer - die Regel lehnt ab */
            hangar_test_click(T_W_SAVE, 0);
        }
        if (strstr(st, "_weaponsave")) hangar_test_click(T_W_SAVE, 0);
        if (strstr(st, "_menucol")) {
            hangar_test_click(T_PILOT, 1);
            hangar_test_click(T_CELL, 0 * 8 + 1);
            hangar_rerender(NULL);
            hangar_test_click(T_PAINT, -1);
            hangar_rerender(NULL);
            hangar_test_click(T_LOOK, 1);
        }
        if (strstr(st, "_npcolor")) {
            hangar_test_click(T_D_OK, 0);
            hangar_test_click(T_D_OK, 0);
            hangar_rerender(NULL);
            hangar_test_click(T_PILOT, -1);
        }
        w922_shot_steps(st); /* W922: Ablaeufe (loc_w897_x922*) */
        w925_shot_steps(st); /* W925: Ablaeufe (loc_w897_x925*) */
        w927_shot_steps(st); /* W927: Ablaeufe (loc_w897_x927*) */
        _snprintf_s(out, sizeof out, _TRUNCATE, "%s_hangar_%d.png", base, W);
        rc |= hangar_rerender(out) != 0;
        printf("shot: W897 Hangar %s %dx%d -> %s%s\n", st, W, Hh, rc ? "FEHLER " : "", out);
    }
    g_hg_test_running = 0;
    *(int *)hangar_test_state(30) = HG_LOOK_MODEL; /* Anzeige zurueck auf Model look (W922: Schalter nur auf Farbseiten) */
    hangar_close();
    t_env_down(); /* Test-Ordner weg (das Seitenbild ist schon gespeichert) */
    return rc;
}
