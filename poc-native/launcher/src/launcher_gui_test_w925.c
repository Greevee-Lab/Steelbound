/* launcher_gui_test_w925.c - W925 HANGAR-PILOT-EDIT: Selbsttest (Faelle 74bi-74bl) und Bilder (--ui-shot tools --state
 * loc_w897_x925*). Laeuft in der Umgebung von launcher_gui_test_w897.c (eigener TEMP-Ordner, erfundene Werkstabelle,
 * Testpiloten CHARLIE/BRAVO/AAA, erfundene Sammlung, kein Netz, kein Fenster auf dem Bildschirm).
 *  i Weapon shop "Edit pilot": Pilots -> "Edit weapon sets in Weapon shop..." laedt Pilot und VT, keine Sammlungs-Knoepfe;
 *    2 VTs aendern, Save to pilot schreibt genau deren Saetze (alle anderen Bytes und die anderen Piloten bytegleich),
 *    Sicherung + Undo-Schritt, Herkunft Own, "Undo last save" stellt bytegleich her; Konflikt (Spielstand inzwischen
 *    geaendert) und laufendes Spiel schreiben nichts
 *  j Paint shop "Edit pilot": Pilots -> Paint shop laedt Pilot/VT/Pattern, VT-Wechsel behaelt die Arbeit, Save to pilot
 *    schreibt nur die geaenderten Teile (12 Byte je Teil), Undo bytegleich
 *  k Export to collection: Vorschlag = geaenderte VTs, Auswahl (VTs, TYPE A/B/C bzw. Livery/Schema + Pattern) -> neuer
 *    eigener Eintrag mit genau der Auswahl, Pilot bytegleich, Arbeit im Shop bleibt
 *  l Moduswechsel Pilot <-> Collection mit Rueckfrage (Cancel / Discard / Save to pilot), Start from ohne Spielstaende,
 *    Layout 1366x768 bei 100/125/150 % EN/DE (Shops, Export-Dialoge, Pilots-Karten)
 * ASCII-Quelltext. */
#include "launcher_gui_int.h"
#include "launcher_hangar.h"
#include "launcher_gui_hangar_hx.h"
#include "launcher_wpreset.h"
#include "loc_wpreset_file.h"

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
void hangar_test_slider(int part, int ch, int v);
int hangar_test_export(uint32_t *vts, int *types, int *kind, int *pat);
void hangar_test_dt_name(const char *n);
int hangar_test_pe_undo(int shop);
void w897_t_pilots(int on);
void w897_t_pilot_path(wchar_t *out, size_t cap, int mode);

#define WHY(...)                                                                \
    do {                                                                        \
        if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__);     \
    } while (0)

enum { T_DLG_LEAVE = 6, T_DLG_DETAILS = 3 }; /* DLG_* in launcher_gui_hangar.c */
enum { M_CHARLIE = 0, M_BRAVO = 1, M_AAA = 2 }; /* Pilotdateien (w897_t_pilot_path) */

/* ------------------------------------------------------------------ Hilfen */
static int t_item(const char *name)
{
    const int n = *(int *)hangar_test_state(7);
    const hg_item_t *it = (const hg_item_t *)hangar_test_state(8);
    int i;
    for (i = 0; i < n; i++)
        if (!strcmp(it[i].e.name, name)) return i;
    return -1;
}

static const hg_item_t *t_it(int k)
{
    return k >= 0 ? (const hg_item_t *)hangar_test_state(8) + k : NULL;
}

static hg_wshop_t *t_w(void)
{
    return (hg_wshop_t *)hangar_test_state(31);
}

static hg_paint_t *t_p(void)
{
    return (hg_paint_t *)hangar_test_state(20);
}

static const hg_ctx_t *t_c(void)
{
    return (const hg_ctx_t *)hangar_test_state(3);
}

static int t_tab(void)
{
    return *(int *)hangar_test_state(12);
}

static int t_dlg(void)
{
    return *(int *)hangar_test_state(6);
}

static int t_pil(const char *name) /* Index im Hangar (Reihenfolge der Pilotliste) */
{
    const hg_ctx_t *c = t_c();
    int i;
    for (i = 0; i < c->np; i++)
        if (!strcmp(c->p[i].name, name)) return i;
    return -1;
}

static int t_read(int m, uint8_t *b) /* Pilotdatei m (M_*) lesen; 1 = ok */
{
    wchar_t p[1000];
    FILE *f = NULL;
    size_t n = 0;
    w897_t_pilot_path(p, 1000, m);
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    n = fread(b, 1, LWPF_SIZE, f);
    fclose(f);
    return n == LWPF_SIZE;
}

static int t_write(int m, const uint8_t *b)
{
    wchar_t p[1000];
    FILE *f = NULL;
    size_t n = 0;
    w897_t_pilot_path(p, 1000, m);
    if (_wfopen_s(&f, p, L"wb") != 0 || !f) return 0;
    n = fwrite(b, 1, LWPF_SIZE, f);
    fclose(f);
    return n == LWPF_SIZE;
}

/* juengster nicht rueckgaengig gemachter Hangar-Schritt: Ordner der Sicherung (L"" = keiner) */
static void t_last(wchar_t *dir, size_t cap)
{
    hg_step_t st;
    wchar_t p[1000], *q;
    w897_t_pilot_path(p, 1000, 0);
    q = wcsstr(p, L"\\TDATA");
    if (q) *q = 0;
    if (hg_hist(p, &st, 1) > 0) wcscpy_s(dir, cap, st.dir);
    else dir[0] = 0;
}

/* alle abweichenden Bytes liegen in den Bereichen [lo[i], lo[i]+len[i]); Rueckgabe 1 = ja und mindestens eins weicht ab */
static int t_diff_only(const uint8_t *a, const uint8_t *b, const size_t *lo, const size_t *len, int nr, size_t *bad)
{
    size_t i;
    int k, any = 0;
    for (i = 0; i < LWPF_SIZE; i++) {
        int in = 0;
        if (a[i] == b[i]) continue;
        any = 1;
        for (k = 0; k < nr && !in; k++) in = i >= lo[k] && i < lo[k] + len[k];
        if (!in) {
            if (bad) *bad = i;
            return 0;
        }
    }
    return any;
}

static size_t t_ws_off(int vt)
{
    return LWPF_HDR + LWP_OFF + (size_t)vt * LWP_VT_BYTES;
}

static size_t t_part_off(const uint8_t *d, int vt, int p, int k)
{
    return (size_t)(hg_patc(d, vt, p) - d) + (size_t)k * 12;
}

/* einen freien Platz des VT (TYPE A) auf eine andere erlaubte Waffe stellen; 1 = geaendert */
static int t_change_vt(int vt)
{
    static const int kSlot[4] = { 1, 4, 2, 5 };
    hg_wshop_t *W = t_w();
    uint8_t ids[LWP_LIST_MAX];
    int i, k;
    lwp_vt v;
    if (!hg_ws_vt(vt, &v)) return 0;
    if (!hangar_test_click(HX_W_VT, vt)) return 0;
    hangar_test_click(HX_W_TYPE, 0);
    for (i = 0; i < 4; i++) {
        const int s = kSlot[i], n = hg_ws_options(vt, s, ids, LWP_LIST_MAX);
        const uint8_t cur = W->e[vt][0].w[s];
        if (v.fixed[s] || n < 2) continue;
        for (k = 0; k < n && (ids[k] == cur || ids[k] == LWP_NONE); k++) {
        }
        if (k >= n) continue;
        if (!hangar_test_click(HX_W_SLOT, s)) return 0;
        hangar_test_dd_pick(k);
        return W->e[vt][0].w[s] == ids[k];
    }
    return 0;
}

/* zwei VTs (mit Saetzen) aendern, ab start; Rueckgabe Zahl, vts[] */
static int t_change_two(int start, int vts[2])
{
    int vt, n = 0;
    for (vt = start; vt < 32 && n < 2; vt++)
        if (vt != 4 && t_change_vt(vt)) vts[n++] = vt;
    return n;
}

static int t_en(int id, int arg) /* Treffer vorhanden und bedienbar */
{
    int en = 0;
    return hangar_test_hit(id, arg, NULL, &en) && en;
}

static int t_layout(char *why, size_t cap, const char *what)
{
    const int n = hangar_test_nhit();
    int i, k;
    for (i = 0; i < n; i++) {
        int id, id2;
        const RECT *a = hangar_test_hitr(i, &id);
        if (id == HX_BLOCK || id == HX_DD_CLOSE || id == HX_TIP || id == HX_SCROLLBAR) continue;
        if (a->left < 0 || a->top < 0 || a->right <= a->left || a->bottom <= a->top) {
            _snprintf_s(why, cap, _TRUNCATE, "%s: hit %d (id %d) outside", what, i, id);
            return 0;
        }
        for (k = i + 1; k < n; k++) {
            const RECT *b = hangar_test_hitr(k, &id2);
            RECT x;
            if (id2 == HX_BLOCK || id2 == HX_DD_CLOSE || id2 == HX_TIP || id2 == HX_SCROLLBAR) continue;
            if (IntersectRect(&x, a, b) && !EqualRect(&x, a) && !EqualRect(&x, b) && (x.right - x.left) > 2 && (x.bottom - x.top) > 2) {
                _snprintf_s(why, cap, _TRUNCATE, "%s: hits %d (id %d) and %d (id %d) overlap", what, i, id, k, id2);
                return 0;
            }
        }
    }
    return 1;
}

/* Pilots -> BRAVO, VT vt; dann Sprung (HX_WSHOP 0 / HX_PAINT -1) */
static void t_jump(int id, int vt, int cell)
{
    hangar_test_click(HX_NAV, 0);
    hangar_test_click(HX_PILOT, t_pil("BRAVO"));
    if (cell >= 0) hangar_test_click(HX_CELL, vt * 8 + cell);
    else hangar_test_click(HX_VTROW, vt);
    hangar_test_click(id, id == HX_PAINT ? -1 : 0);
}

/* ------------------------------------------------------------------ i Weapon shop "Edit pilot" */
static void w925_weapon(int *pass, int *fail)
{
    static uint8_t b0[LWPF_SIZE], b1[LWPF_SIZE], o0[LWPF_SIZE], o2[LWPF_SIZE], x[LWPF_SIZE];
    char why[400] = "";
    hg_wshop_t *W;
    int vts[2] = { -1, -1 }, t, pi;
    wchar_t s0[600], s1[600];
    size_t lo[2], len[2], bad = 0;
    w897_t_pilots(1); /* frische Piloten */
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    W = t_w();
    pi = t_pil("BRAVO");
    hangar_test_click(HX_PILOT, pi);
    hangar_test_click(HX_VTROW, 6); /* BRAVO: VT 6 mit eigenen Saetzen */
    if (!t_en(HX_WSHOP, 0)) WHY("pilots: Edit weapon sets in Weapon shop");
    hangar_test_click(HX_WSHOP, 0);
    if (t_tab() != 3 || !W->pmode || W->vt != 6) WHY("jump opens Weapon shop in Edit pilot on VT 6 (tab %d mode %d vt %d)", t_tab(), W->pmode, W->vt);
    {
        lwp_entry e[3];
        int ok[3];
        hg_sets_read(t_c()->p[pi].d, 6, e, ok);
        for (t = 0; t < 3; t++)
            if (ok[t] && !hg_ws_same(&e[t], &W->e[6][t])) WHY("sets of the save loaded (type %d)", t);
    }
    if (hangar_test_hit(HX_W_SAVE, 0, NULL, NULL) || hangar_test_hit(HX_W_SAVENEW, 0, NULL, NULL) ||
        hangar_test_hit(HX_W_SAVEAPPLY, 0, NULL, NULL) || hangar_test_hit(HX_W_MODE, 0, NULL, NULL))
        WHY("Edit pilot: no collection buttons / pack contents");
    if (!hangar_test_hit(HX_W_TOPILOT, 0, NULL, NULL) || t_en(HX_W_TOPILOT, 0)) WHY("Save to pilot off until something changed");
    if (!t_en(HX_W_PILOT, 0) || !t_en(HX_W_EXPORT, 0) || !t_en(HX_W_PMODE, 1)) WHY("pilot choice / export / mode switch");
    /* 17.12. Nutzer: Klick auf die Pilot-Auswahl muss die Liste oeffnen (fehlte in hg_click_hit) - alle drei Piloten */
    if (!hangar_test_click(HX_W_PILOT, 0) || hangar_test_dd_n() < 3) WHY("pilot choice opens a list of all pilots (%d)", hangar_test_dd_n());
    hangar_test_click(HX_DD_CLOSE, -999);
    if (t_change_two(5, vts) != 2) WHY("change two VTs");
    if (!t_read(M_BRAVO, b0) || !t_read(M_CHARLIE, o0) || !t_read(M_AAA, o2)) WHY("read pilots");
    t_last(s0, 600);
    if (!t_en(HX_W_TOPILOT, 0)) WHY("Save to pilot on after changes");
    hangar_test_click(HX_W_TOPILOT, 0);
    if (!t_read(M_BRAVO, b1)) WHY("read after save");
    lo[0] = t_ws_off(vts[0]), lo[1] = t_ws_off(vts[1]), len[0] = len[1] = LWP_VT_BYTES;
    if (!t_diff_only(b0, b1, lo, len, 2, &bad)) WHY("only the sets of VT %d/%d written (byte 0x%zx)", vts[0], vts[1], bad);
    {
        lwp_entry e[3];
        int ok[3], k;
        for (k = 0; k < 2; k++) {
            hg_sets_read(b1, vts[k], e, ok);
            if (!ok[0] || !hg_ws_same(&e[0], &W->e[vts[k]][0])) WHY("VT %d TYPE A = shop", vts[k]);
        }
    }
    if (!t_read(M_CHARLIE, x) || memcmp(x, o0, LWPF_SIZE) || !t_read(M_AAA, x) || memcmp(x, o2, LWPF_SIZE)) WHY("other pilots byte-identical");
    t_last(s1, 600);
    if (!s1[0] || !wcscmp(s0, s1)) WHY("one new backup / undo step");
    pi = t_pil("BRAVO");
    if (hg_cell_origin(t_c(), pi, vts[0], HG_SLOT_WS, NULL) != HG_O_OWN) WHY("origin Own - in game");
    if (t_en(HX_W_TOPILOT, 0) || !W->pmode) WHY("after save: nothing unsaved, still Edit pilot");
    if (!hangar_test_pe_undo(0) || !t_en(HX_PE_UNDO, 0)) WHY("Undo last save offered");
    hangar_test_click(HX_PE_UNDO, 0);
    if (!t_read(M_BRAVO, x) || memcmp(x, b0, LWPF_SIZE)) WHY("Undo last save: byte-identical");
    t_last(s1, 600);
    if (hangar_test_hit(HX_PE_UNDO, 0, NULL, NULL) || wcscmp(s0, s1)) WHY("undo step used");
    {
        lwp_entry e[3];
        int ok[3];
        hg_sets_read(b0, vts[0], e, ok);
        if (!hg_ws_same(&e[0], &W->e[vts[0]][0])) WHY("shop reloaded after undo");
    }
    /* Konflikt: der Spielstand aendert sich nach dem Oeffnen (Spiel, Apply) - nichts schreiben, Arbeit bleibt */
    if (!t_change_vt(vts[0])) WHY("change again");
    memcpy(x, b0, LWPF_SIZE);
    {
        lwp_entry e = W->e[vts[0]][0];
        int sk, bk, ck;
        e.vt = (uint8_t)vts[0], e.type = 0;
        lwpf_apply(x, &e, 1, NULL, &sk, &bk, &ck);
    }
    t_write(M_BRAVO, x);
    hangar_test_reload();
    hangar_test_click(HX_W_TOPILOT, 0);
    if (!t_read(M_BRAVO, b1) || memcmp(b1, x, LWPF_SIZE) || !strstr((const char *)hangar_test_state(5), "changed since"))
        WHY("conflict: nothing written (%s)", (const char *)hangar_test_state(5));
    if (!t_en(HX_W_TOPILOT, 0)) WHY("conflict: work kept");
    /* Spiel laeuft: Save to pilot aus */
    t_write(M_BRAVO, b0);
    g_hg_test_running = 1;
    hangar_test_reload();
    hangar_rerender(NULL);
    if (t_en(HX_W_TOPILOT, 0)) WHY("game running: Save to pilot off");
    g_hg_test_running = 0;
    hangar_test_reload();
    hangar_test_click(HX_W_PMODE, 1); /* verwerfen (Umgebung: ohne Rueckfrage) */
    if (!why[0])
        GT_OK("74bi W925 Weapon shop Edit pilot: Pilots -> Weapon shop loads pilot/VT, Save to pilot writes only the changed "
              "sets (other bytes and pilots byte-identical, backup + undo step, origin Own), Undo last save byte-identical, "
              "conflict and running game write nothing");
    else GT_FAIL("74bi W925 Weapon shop Edit pilot", "%s", why);
}

/* ------------------------------------------------------------------ j Paint shop "Edit pilot" */
static int t_pick_vt(int not_vt) /* zweiten VT der Auswahl "Editing VT" waehlen (nicht not_vt, nicht 4); Rueckgabe VT */
{
    hg_paint_t *P = t_p();
    int k;
    for (k = 0; k < 8; k++) {
        hangar_test_click(HX_P_VT, 0);
        if (k >= hangar_test_dd_n()) return -1;
        hangar_test_dd_pick(k);
        if (P->vt != not_vt && P->vt != 4) return P->vt;
    }
    return -1;
}

static void w925_paint(int *pass, int *fail)
{
    static uint8_t b0[LWPF_SIZE], b1[LWPF_SIZE], o0[LWPF_SIZE], o2[LWPF_SIZE], x[LWPF_SIZE];
    char why[400] = "";
    hg_paint_t *P;
    int pi, v2;
    wchar_t s0[600], s1[600];
    size_t lo[2], len[2], bad = 0;
    float f[3];
    w897_t_pilots(1);
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    P = t_p();
    t_jump(HX_PAINT, 0, 1); /* BRAVO, VT 0, URBAN (eigene Farben) */
    pi = t_pil("BRAVO");
    if (t_tab() != 2 || !P->pmode || P->vt != 0 || P->pi != 1) WHY("jump opens Paint shop in Edit pilot (tab %d mode %d vt %d p %d)", t_tab(), P->pmode, P->vt, P->pi);
    {
        lcs_pat want;
        hg_pat_to_lcs((const hg_rom_t *)hangar_test_state(4), hg_patc(t_c()->p[pi].d, 0, 1), 0, 1, &want);
        if (memcmp(&want, &P->pat[1], sizeof want)) WHY("colors of the save loaded");
    }
    if (hangar_test_hit(HX_P_SAVE, 0, NULL, NULL) || hangar_test_hit(HX_P_SAVENEW, 0, NULL, NULL) || hangar_test_hit(HX_P_START, 0, NULL, NULL))
        WHY("Edit pilot: no collection buttons");
    if (!hangar_test_hit(HX_P_TOPILOT, 0, NULL, NULL) || t_en(HX_P_TOPILOT, 0)) WHY("Save to pilot off until something changed");
    hangar_test_slider(0, 1, 30); /* VT 0 URBAN: Teil 0, L 30 */
    v2 = t_pick_vt(0);
    if (v2 < 0) WHY("second VT");
    hangar_test_click(HX_P_PAT, 2);
    hangar_test_slider(1, 0, 50); /* zweiter VT, Pattern 2: Teil 1, H 50 */
    hangar_test_click(HX_P_VT, 0);
    {
        int k, n = hangar_test_dd_n();
        for (k = 0; k < n; k++) { /* zurueck auf VT 0 */
            hangar_test_dd_pick(k);
            if (P->vt == 0) break;
            hangar_test_click(HX_P_VT, 0);
        }
    }
    if (P->vt != 0 || P->pat[1].p[0].fac || P->pat[1].p[0].l != 30) WHY("VT switch keeps the work of VT 0");
    if (!t_read(M_BRAVO, b0) || !t_read(M_CHARLIE, o0) || !t_read(M_AAA, o2)) WHY("read pilots");
    t_last(s0, 600);
    if (!t_en(HX_P_TOPILOT, 0)) WHY("Save to pilot on");
    hangar_test_click(HX_P_TOPILOT, 0);
    t_read(M_BRAVO, b1);
    lo[0] = t_part_off(b0, 0, 1, 0), lo[1] = t_part_off(b0, v2, 2, 1), len[0] = len[1] = 12;
    if (!t_diff_only(b0, b1, lo, len, 2, &bad)) WHY("only the 2 changed parts written (byte 0x%zx)", bad);
    memcpy(f, hg_patc(b1, 0, 1), 12);
    if (lcs_f2n(f[1]) != 30) WHY("VT 0 URBAN part 0 L 30");
    memcpy(f, hg_patc(b1, v2, 2) + 12, 12);
    if (lcs_f2n(f[0]) != 50) WHY("VT %d pattern 2 part 1 H 50", v2);
    if (!t_read(M_CHARLIE, x) || memcmp(x, o0, LWPF_SIZE) || !t_read(M_AAA, x) || memcmp(x, o2, LWPF_SIZE)) WHY("other pilots byte-identical");
    t_last(s1, 600);
    if (!s1[0] || !wcscmp(s0, s1)) WHY("one new backup / undo step");
    if (hg_cell_origin(t_c(), t_pil("BRAVO"), v2, 2, NULL) != HG_O_OWN) WHY("origin Own - in game");
    if (t_en(HX_P_TOPILOT, 0) || !t_en(HX_PE_UNDO, 1)) WHY("after save: nothing unsaved, Undo last save");
    hangar_test_click(HX_PE_UNDO, 1);
    if (!t_read(M_BRAVO, x) || memcmp(x, b0, LWPF_SIZE)) WHY("Undo last save: byte-identical");
    {
        lcs_pat want;
        hg_pat_to_lcs((const hg_rom_t *)hangar_test_state(4), hg_patc(b0, 0, 1), 0, 1, &want);
        if (memcmp(&want, &P->pat[1], sizeof want)) WHY("shop reloaded after undo");
    }
    if (!why[0])
        GT_OK("74bj W925 Paint shop Edit pilot: Pilots -> Paint shop loads pilot/VT/pattern, VT switch keeps the work, Save to "
              "pilot writes only the 2 changed parts (12 bytes each, other pilots byte-identical, origin Own), Undo last save "
              "byte-identical");
    else GT_FAIL("74bj W925 Paint shop Edit pilot", "%s", why);
}

/* ------------------------------------------------------------------ k Export to collection */
static void w925_export(int *pass, int *fail, const char *root)
{
    static uint8_t b0[LWPF_SIZE], x[LWPF_SIZE];
    static lwj_doc_t wd;
    static lcs_doc_t cd;
    char why[400] = "";
    hg_wshop_t *W;
    hg_paint_t *P;
    uint32_t vts = 0;
    int types = 0, kind = 0, pat = 0, cv[2] = { -1, -1 }, k, i, n, extra = -1, vt;
    lwp_vt v;
    w897_t_pilots(1);
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    W = t_w();
    P = t_p();
    t_jump(HX_WSHOP, 6, -1);
    if (t_change_two(7, cv) != 2) WHY("change two VTs");
    t_read(M_BRAVO, b0);
    hangar_test_click(HX_W_EXPORT, 0);
    if (!hangar_test_export(&vts, &types, NULL, NULL)) WHY("export dialog");
    if (vts != ((1u << cv[0]) | (1u << cv[1])) || types != 7) WHY("proposal = changed VTs, A/B/C (%08x %d)", vts, types);
    for (vt = 0; vt < 7 && extra < 0; vt++)
        if (vt != 4 && hg_ws_vt(vt, &v)) extra = vt;
    hangar_test_click(HX_EX_VT, extra); /* ein ungeaenderter VT dazu */
    hangar_test_click(HX_EX_TYPE, 1);   /* ohne TYPE B */
    hangar_test_export(&vts, &types, NULL, NULL);
    if (vts != ((1u << cv[0]) | (1u << cv[1]) | (1u << extra)) || types != 5) WHY("selection (%08x %d)", vts, types);
    hangar_test_dt_name("W925 export ws");
    hangar_test_click(HX_D_OK, 0);
    k = t_item("W925 export ws");
    if (k < 0 || t_it(k)->src != HG_SRC_MADE || t_it(k)->kind != HG_K_WS) WHY("new own weapon item");
    else if (hg_coll_load_ws(root, NULL, t_it(k), &wd) != 0 || wd.n != 6) WHY("item = 3 VTs x A/C (%d)", wd.n);
    else
        for (i = 0; i < wd.n; i++)
            if (!((vts >> wd.e[i].vt) & 1u) || wd.e[i].type == 1 || !hg_ws_same(&wd.e[i], &W->e[wd.e[i].vt][wd.e[i].type]))
                WHY("set %d = shop selection", i);
    if (!t_read(M_BRAVO, x) || memcmp(x, b0, LWPF_SIZE)) WHY("weapon export: pilot byte-identical");
    if (!W->pmode || !t_en(HX_W_TOPILOT, 0)) WHY("work in the shop stays (unsaved)");
    hangar_test_click(HX_W_PMODE, 1); /* verwerfen */
    /* Paint shop: zwei VTs geaendert -> Livery je VT bzw. Schema eines Patterns */
    t_jump(HX_PAINT, 0, 1);
    hangar_test_slider(0, 1, 33);
    {
        int v2 = t_pick_vt(0);
        hangar_test_click(HX_P_PAT, 2);
        hangar_test_slider(2, 2, 70);
        hangar_test_click(HX_P_EXPORT, 0);
        if (!hangar_test_export(&vts, NULL, &kind, NULL) || vts != ((1u << 0) | (1u << v2)) || kind != HG_K_LIV)
            WHY("paint proposal = changed VTs, livery (%08x %d)", vts, kind);
        hangar_test_dt_name("W925 export liv");
        hangar_test_click(HX_D_OK, 0);
        k = t_item("W925 export liv");
        if (k < 0 || hg_coll_load_cs(root, t_it(k), &cd) != 0 || cd.nl != 2 || cd.ns != 0) WHY("livery item, 2 VTs");
        else
            for (i = 0; i < 2; i++)
                if (cd.l[i].vt < 0 || memcmp(cd.l[i].pat, P->ppat[cd.l[i].vt], sizeof cd.l[i].pat) || !strstr(cd.l[i].name, "W925 export liv"))
                    WHY("livery %d = shop colors", i);
        hangar_test_click(HX_P_EXPORT, 0);
        hangar_test_click(HX_DT_AS, 1); /* Farbschema */
        hangar_test_click(HX_DT_PAT, 0);
        hangar_test_dd_pick(2);
        hangar_test_click(HX_EX_VT, v2); /* nur VT 0 */
        hangar_test_export(&vts, NULL, &kind, &pat);
        if (vts != 1u || kind != HG_K_COL || pat != 2) WHY("scheme selection (%08x %d %d)", vts, kind, pat);
        hangar_test_dt_name("W925 export col");
        hangar_test_click(HX_D_OK, 0);
        k = t_item("W925 export col");
        if (k < 0 || hg_coll_load_cs(root, t_it(k), &cd) != 0 || cd.ns != 1 || cd.nl != 0 || cd.s[0].pattern != 2 || cd.s[0].vt != 0 ||
            memcmp(&cd.s[0].c, &P->ppat[0][2], sizeof cd.s[0].c) || strcmp(cd.s[0].name, "W925 export col"))
            WHY("scheme item = VT 0 pattern 2");
    }
    if (!t_read(M_BRAVO, x) || memcmp(x, b0, LWPF_SIZE)) WHY("paint export: pilot byte-identical");
    /* leere Auswahl: Export aus */
    hangar_test_click(HX_P_EXPORT, 0);
    hangar_test_click(HX_EX_NONE, 0);
    if (t_en(HX_D_OK, 0)) WHY("nothing selected: Export off");
    hangar_test_click(HX_D_CANCEL, 0);
    hangar_test_click(HX_P_PMODE, 1);
    {
        static const char *const kN[3] = { "W925 export ws", "W925 export liv", "W925 export col" };
        for (n = 0; n < 3; n++)
            if ((k = t_item(kN[n])) >= 0) {
                hg_coll_remove(root, t_it(k));
                hangar_test_reload();
            }
    }
    if (!why[0])
        GT_OK("74bk W925 Export to collection: proposal = changed VTs, chosen VTs/types -> new own item with exactly that "
              "(3 VTs x A/C), paint: livery per VT or one scheme (pattern), empty choice refused, pilot byte-identical, work kept");
    else GT_FAIL("74bk W925 Export to collection", "%s", why);
}

/* ------------------------------------------------------------------ l Moduswechsel, Start from, Layout */
static void w925_mode(int *pass, int *fail, const char *root)
{
    static const int kD[3] = { 96, 120, 144 };
    static uint8_t b0[LWPF_SIZE], x[LWPF_SIZE];
    char why[400] = "", lang0[8];
    hg_wshop_t *W;
    hg_paint_t *P;
    const int lv0 = g_hg_test_leave;
    int vts[2], k, nws = 0, lg, dd;
    (void)root;
    w897_t_pilots(1);
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    W = t_w();
    P = t_p();
    g_hg_test_leave = -1; /* echte Rueckfrage */
    t_jump(HX_WSHOP, 6, -1);
    t_change_vt(6);
    hangar_test_click(HX_W_PMODE, 1);
    if (t_dlg() != T_DLG_LEAVE || !W->pmode) WHY("pilot -> collection asks");
    if (!t_en(HX_D_OK, 0) || !t_en(HX_LV_DISCARD, 0)) WHY("leave: Save to pilot / Discard");
    hangar_test_click(HX_D_CANCEL, 0);
    if (t_dlg() || !W->pmode || !t_en(HX_W_TOPILOT, 0)) WHY("cancel keeps the work");
    hangar_test_click(HX_W_PMODE, 1);
    hangar_test_click(HX_LV_DISCARD, 0);
    if (t_dlg() || W->pmode || W->sref[0]) WHY("discard -> Make collection item");
    /* Start from: Werk + Waffensatz-Eintraege, keine Spielstaende */
    for (k = 0; k < *(int *)hangar_test_state(7); k++) nws += t_it(k)->kind == HG_K_WS;
    hangar_test_click(HX_W_START, 0);
    if (hangar_test_dd_n() != 1 + nws) WHY("Start from without game saves (%d vs %d)", hangar_test_dd_n(), 1 + nws);
    *(int *)hangar_test_state(19) = 0;
    t_change_vt(6);
    hangar_test_click(HX_W_PMODE, 0); /* Sammlung -> Pilot fragt ebenfalls */
    if (t_dlg() != T_DLG_LEAVE) WHY("collection -> pilot asks");
    hangar_test_click(HX_LV_DISCARD, 0);
    if (!W->pmode) WHY("discard -> Edit pilot");
    /* Rueckfrage -> Save to pilot: schreibt, dann Wechsel; "Undo last apply" (Fusszeile) nimmt es zurueck */
    t_read(M_BRAVO, b0);
    hangar_test_click(HX_W_VT, 6);
    t_change_vt(6);
    hangar_test_click(HX_W_PMODE, 1);
    hangar_test_click(HX_D_OK, 0);
    if (W->pmode || !t_read(M_BRAVO, x) || !memcmp(x, b0, LWPF_SIZE)) WHY("leave: Save to pilot writes, then switches");
    hangar_test_click(HX_UNDO, 0);
    if (!t_read(M_BRAVO, x) || memcmp(x, b0, LWPF_SIZE)) WHY("Undo last apply restores");
    /* Paint shop: Wechsel mit Rueckfrage */
    t_jump(HX_PAINT, 0, 1);
    hangar_test_slider(0, 1, 44);
    hangar_test_click(HX_P_PMODE, 1);
    if (t_dlg() != T_DLG_LEAVE) WHY("paint: pilot -> collection asks");
    hangar_test_click(HX_LV_DISCARD, 0);
    if (P->pmode) WHY("paint: discard -> collection");
    hangar_test_click(HX_P_START, 0);
    if (hangar_test_dd_n() < 1 || hangar_test_dd_n() > 1 + *(int *)hangar_test_state(7)) WHY("paint start list");
    *(int *)hangar_test_state(19) = 0;
    g_hg_test_leave = lv0;
    /* Layout im kleinsten Fenster, EN/DE: Shops im Pilot-Modus (mit Undo last save), Export-Dialoge, Pilots-Karten */
    strcpy_s(lang0, sizeof lang0, sb_lang_code());
    for (lg = 0; lg < 2 && !why[0]; lg++) {
        sb_lang_set(lg ? "de" : "en");
        for (dd = 0; dd < 3 && !why[0]; dd++) {
            char w[80];
            const int Hh = MulDiv(768, kD[dd], 96);
            RECT r;
            hangar_render_off(0, NULL, MulDiv(1366, kD[dd], 96), Hh, kD[dd], NULL);
            hangar_test_click(HX_PILOT, t_pil("BRAVO"));
            hangar_test_click(HX_CELL, 6 * 8 + 4);
            _snprintf_s(w, sizeof w, _TRUNCATE, "pilots %s @%d", lg ? "de" : "en", kD[dd]);
            if (!hangar_test_hit(HX_WSHOP, 1, NULL, NULL) || !t_layout(why, sizeof why, w)) {
                WHY("%s: Edit in Weapon shop", w);
                break;
            }
            hangar_test_click(HX_WSHOP, 1);
            t_change_two(5, vts);
            hangar_test_click(HX_W_TOPILOT, 0);
            t_change_vt(vts[0]);
            hangar_rerender(NULL);
            _snprintf_s(w, sizeof w, _TRUNCATE, "weapon pilot %s @%d", lg ? "de" : "en", kD[dd]);
            if (!t_en(HX_W_TOPILOT, 0) || !t_en(HX_PE_UNDO, 0) || !t_en(HX_W_EXPORT, 0) || !t_layout(why, sizeof why, w)) {
                WHY("%s: toolbar", w);
                break;
            }
            hangar_test_click(HX_W_EXPORT, 0);
            _snprintf_s(w, sizeof w, _TRUNCATE, "weapon export %s @%d", lg ? "de" : "en", kD[dd]);
            if (!hangar_test_hit(HX_D_OK, 0, &r, NULL) || r.bottom > Hh || !hangar_test_hit(HX_EX_TYPE, 2, NULL, NULL) ||
                !t_layout(why, sizeof why, w)) {
                WHY("%s: dialog", w);
                break;
            }
            hangar_test_click(HX_D_CANCEL, 0);
            hangar_test_click(HX_PE_UNDO, 0); /* Spielstand zurueck (Arbeit verworfen) */
            t_jump(HX_PAINT, 0, 1);
            hangar_test_slider(0, 1, 37);
            hangar_test_click(HX_P_TOPILOT, 0);
            hangar_test_slider(1, 1, 38);
            hangar_rerender(NULL);
            _snprintf_s(w, sizeof w, _TRUNCATE, "paint pilot %s @%d", lg ? "de" : "en", kD[dd]);
            if (!t_en(HX_P_TOPILOT, 0) || !t_en(HX_PE_UNDO, 1) || !t_en(HX_P_PMODE, 1) || !t_layout(why, sizeof why, w)) {
                WHY("%s: toolbar", w);
                break;
            }
            hangar_test_click(HX_P_EXPORT, 0);
            hangar_test_click(HX_DT_AS, 1);
            _snprintf_s(w, sizeof w, _TRUNCATE, "paint export %s @%d", lg ? "de" : "en", kD[dd]);
            if (!hangar_test_hit(HX_D_OK, 0, &r, NULL) || r.bottom > Hh || !t_en(HX_DT_PAT, 0) || !t_layout(why, sizeof why, w)) {
                WHY("%s: dialog", w);
                break;
            }
            hangar_test_click(HX_D_CANCEL, 0);
            hangar_test_click(HX_PE_UNDO, 1);
            hangar_test_click(HX_P_PMODE, 1);
            _snprintf_s(w, sizeof w, _TRUNCATE, "paint collection %s @%d", lg ? "de" : "en", kD[dd]);
            if (!t_en(HX_P_SAVENEW, 0) || !t_layout(why, sizeof why, w)) {
                WHY("%s: collection toolbar", w);
                break;
            }
        }
    }
    sb_lang_set(lang0);
    if (!why[0])
        GT_OK("74bl W925 mode switch Edit pilot <-> Make collection item asks on unsaved changes (Cancel keeps, Discard, "
              "Save to pilot then switch), Start from without game saves; layout 1366x768 at 100/125/150 % (EN, DE): shops "
              "in Edit pilot with Undo last save, export dialogs, Pilots cards");
    else GT_FAIL("74bl W925 mode switch / layout", "%s", why);
}

/* ------------------------------------------------------------------ Einstieg (aus w897_gui_selftest, Umgebung steht) */
void w925_gui_selftest(int *pass, int *fail)
{
    char root[1100];
    if (mlib_root(root, sizeof root) != 0) {
        GT_FAIL("74bi W925 environment", "%s", "mods root");
        return;
    }
    w925_weapon(pass, fail);
    w925_paint(pass, fail);
    w925_export(pass, fail, root);
    w925_mode(pass, fail, root);
    w897_t_pilots(1);
    hangar_close();
}

/* ------------------------------------------------------------------ Bilder (Ablaeufe fuer das Review)
 * loc_w897_x925a  Pilots: VT-Karte mit "Edit weapon sets in Weapon shop..." (BRAVO, Juggernaut)
 * loc_w897_x925b  Weapon shop "Edit pilot" nach dem Sprung, 2 VTs geaendert (ungespeichert)
 * loc_w897_x925c  ... nach "Save to pilot": Statuszeile, "Undo last save"
 * loc_w897_x925d  ... "Export to collection..." (Auswahl VTs/Typen)
 * loc_w897_x925e  ... Moduswechsel mit ungespeicherten Aenderungen: Rueckfrage (Save to pilot / Discard)
 * loc_w897_x925f  Paint shop "Edit pilot" nach dem Sprung, Teile geaendert
 * loc_w897_x925g  ... nach "Save to pilot"
 * loc_w897_x925h  ... "Export to collection..." (Livery/Schema, VTs)
 * loc_w897_x925i  Weapon shop "Make collection item" ("Saves to your collection") */
void w925_shot_steps(const char *st)
{
    const char *x = strstr(st, "x925");
    int vts[2];
    if (!x) return;
    w897_t_pilots(1);
    hangar_test_reload();
    if (x[4] == 'a') {
        hangar_test_click(HX_NAV, 0);
        hangar_test_click(HX_PILOT, t_pil("BRAVO"));
        hangar_test_click(HX_VTROW, 3);
        return;
    }
    if (x[4] >= 'b' && x[4] <= 'e') {
        t_jump(HX_WSHOP, 6, -1);
        t_change_two(6, vts);
        hangar_test_click(HX_W_VT, 6);
        if (x[4] == 'c') hangar_test_click(HX_W_TOPILOT, 0);
        if (x[4] == 'd') hangar_test_click(HX_W_EXPORT, 0);
        if (x[4] == 'e') {
            g_hg_test_leave = -1;
            hangar_test_click(HX_W_PMODE, 1);
        }
        return;
    }
    if (x[4] >= 'f' && x[4] <= 'h') {
        t_jump(HX_PAINT, 0, 1);
        hangar_test_slider(0, 1, 30);
        hangar_test_slider(2, 0, 8);
        hangar_test_slider(2, 2, 60);
        if (x[4] == 'g') hangar_test_click(HX_P_TOPILOT, 0);
        if (x[4] == 'h') hangar_test_click(HX_P_EXPORT, 0);
        return;
    }
    if (x[4] == 'i') {
        hangar_test_click(HX_NAV, 3);
        hangar_test_click(HX_W_PMODE, 1);
    }
}
