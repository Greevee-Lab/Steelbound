/* launcher_gui_test_w927.c - W927 HANGAR-APPLY-MATRIX: Selbsttest (Faelle 74bm-74bq) und Bilder (--ui-shot tools --state
 * loc_w897_x927*). Laeuft in der Umgebung von launcher_gui_test_w897.c (eigener TEMP-Ordner, erfundene Werkstabelle,
 * Testpiloten CHARLIE/BRAVO/AAA, erfundene Sammlung, kein Netz, kein Fenster auf dem Bildschirm).
 *  m Kontext: Apply aus der Collection ohne "Only <VT>" (Waffensaetze: All / Choose, Farben: All / Choose, VT-gebundenes
 *    Schema = Matrix mit seinem VT), aus Pilots mit gewaehltem VT bleibt "Only <VT>" (+ Typ-Umleitung)
 *  n "All VTs in the item" wendet alle Saetze an (jeder gewaehlte Pilot, andere VTs unveraendert), Undo bytegleich
 *  o Matrix: genau die Haken werden geschrieben (Zelle, ganze Zeile), andere Saetze und nicht gewaehlte Piloten
 *    bytegleich; Zustaende neu/geaendert/gleich = unabhaengig nachgerechnet; Changed only; nichts angehakt = Apply aus
 *  p Farben: Livery-Matrix (VT x Pattern) schreibt genau die angehakten Patterns, Zustand danach "gleich"; gebundenes
 *    Schema nur in seinen VT
 *  q Layout 1366x768 bei 100/125/150 % (EN, DE): Matrix mit 31 VTs (Community-Standard) und Livery-Matrix
 * ASCII-Quelltext. */
#include "launcher_gui_int.h"
#include "launcher_hangar.h"
#include "launcher_gui_hangar_hx.h"
#include "launcher_wpreset.h"
#include "loc_wpreset_file.h"
#include "launcher_wpjson.h"

int hangar_render_off(int tab, const char *ref, int w, int h, int dpi, const char *png);
int hangar_rerender(const char *png);
int hangar_test_click(int id, int arg);
int hangar_test_hit(int id, int arg, RECT *r, int *en);
int hangar_test_nhit(void);
const RECT *hangar_test_hitr(int i, int *id);
void *hangar_test_state(int what);
void hangar_test_reload(void);
void hangar_test_dd_pick(int k);
void hangar_test_click_direct(int id, int arg);
int hangar_test_ap_mode(int *vtctx, int *wsscope, int *vtmode, int *vt);
int hangar_test_ap_cell(int vt, int col, int what);
int hangar_test_ap_count(int *tot);
void w897_t_pilots(int on);
void w897_t_pilot_path(wchar_t *out, size_t cap, int mode);

#define WHY(...)                                                                \
    do {                                                                        \
        if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__);     \
    } while (0)

enum { M_CHARLIE = 0, M_BRAVO = 1, M_AAA = 2 }; /* Pilotdateien (w897_t_pilot_path) */
enum { ST_SAME = 0, ST_NEW = 1, ST_CHG = 2 };
#define WS_SHOT "BRAVO \xC2\xB7 my sniper sets" /* Bilder: Waffensaetze VT 0, 6, 13, 14 (Sammlung der Bild-Umgebung) */
#define WS_ITEM "W927 sets"                          /* Selbsttest: eigener Eintrag, VT 0, 6, 13, 14 je A/B/C */
#define CS_BOUND "W927 bound schemes"                /* Selbsttest: Schemata fuer Vitzh (URBAN) und Decider (URBAN) */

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

static const hg_ctx_t *t_c(void)
{
    return (const hg_ctx_t *)hangar_test_state(3);
}

static int t_dlg(void)
{
    return *(int *)hangar_test_state(6);
}

static int t_pil(const char *name) /* Index im Hangar */
{
    const hg_ctx_t *c = t_c();
    int i;
    for (i = 0; i < c->np; i++)
        if (!strcmp(c->p[i].name, name)) return i;
    return -1;
}

static int t_read(int m, uint8_t *b)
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

static int t_en(int id, int arg)
{
    int en = 0;
    return hangar_test_hit(id, arg, NULL, &en) && en;
}

static int t_has(int id, int arg)
{
    return hangar_test_hit(id, arg, NULL, NULL);
}

/* nur die Piloten der Maske (Bit = Hangar-Index) im Apply-Dialog anhaken */
static void t_only(unsigned mask)
{
    const int *pil = (const int *)hangar_test_state(28);
    int i;
    for (i = 0; i < t_c()->np; i++)
        if (!!pil[i] != !!((mask >> i) & 1u)) hangar_test_click(HX_AP_PILOT, i);
}

/* Sammlung -> Eintrag waehlen -> Apply to pilots... */
static void t_apply_from_coll(const char *name)
{
    const int k = t_item(name);
    hangar_test_click(HX_NAV, 1);
    if (k < 0) return;
    strcpy_s((char *)hangar_test_state(14), HG_REF, t_it(k)->ref);
    hangar_rerender(NULL);
    hangar_test_click_direct(HX_C_APPLY, k); /* Knopf evtl. unter dem sichtbaren Teil der Detailspalte */
}

static void t_fresh(void)
{
    w897_t_pilots(1); /* Testpiloten neu */
    hangar_render_off(1, NULL, 1920, 1080, 96, NULL);
    hangar_test_reload();
}

static size_t t_set_off(int vt, int type)
{
    return LWPF_HDR + LWP_OFF + (size_t)vt * LWP_VT_BYTES + (size_t)type * LWP_SET_U16 * 2;
}

/* alle abweichenden Bytes in [lo[i], lo[i]+len) ; 1 = ja (any: mindestens eins weicht ab, wenn need_any) */
static int t_diff_only(const uint8_t *a, const uint8_t *b, const size_t *lo, size_t len, int nr, int need_any, size_t *bad)
{
    size_t i;
    int k, any = 0;
    for (i = 0; i < LWPF_SIZE; i++) {
        int in = 0;
        if (a[i] == b[i]) continue;
        any = 1;
        for (k = 0; k < nr && !in; k++) in = i >= lo[k] && i < lo[k] + len;
        if (!in) {
            if (bad) *bad = i;
            return 0;
        }
    }
    return any || !need_any;
}

/* Zustand einer WS-Zelle unabhaengig nachgerechnet (Piloten-Maske = Hangar-Index), wie im Brief: gleich bei allen ->
 * gleich; einer mit eigenem abweichenden Satz -> geaendert; sonst neu */
static int t_ws_state(const lwj_doc_t *d, int vt, int ty, unsigned mask)
{
    const hg_ctx_t *c = t_c();
    int i, k, st = -1;
    const lwp_entry *pe = NULL;
    for (k = 0; k < d->n; k++)
        if (d->e[k].vt == vt && d->e[k].type == ty) pe = &d->e[k];
    if (!pe) return -1;
    for (i = 0; i < c->np; i++) {
        lwp_entry e[3];
        int ok[3], s;
        if (!((mask >> i) & 1u) || !c->p[i].d) continue;
        hg_sets_read(c->p[i].d, vt, e, ok);
        if (ok[ty] && hg_ws_same(&e[ty], pe)) s = ST_SAME;
        else s = ok[ty] && hg_set_factory(c->p[i].d, vt, ty) ? ST_NEW : ST_CHG;
        if (st < 0 || s == ST_CHG || (s == ST_NEW && st == ST_SAME)) st = s;
    }
    return st;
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

/* Selbsttest-Eintrag: die Saetze VT 0, 6, 13, 14 aus BRAVOs Spielstand, TYPE B = TYPE C mit dem Tank von A (damit
 * BRAVO je VT "gleich" und meist "geaendert" hat). 1 = ok */
static int t_seed(const char *root)
{
    static lwj_doc_t d;
    static const int kVt[4] = { 0, 6, 13, 14 };
    static uint8_t b[LWPF_SIZE];
    char id[LML_ID_MAX];
    int i, t;
    if (t_item(WS_ITEM) >= 0) return 1;
    if (!t_read(M_BRAVO, b)) return 0;
    memset(&d, 0, sizeof d);
    strcpy_s(d.name, sizeof d.name, WS_ITEM);
    for (i = 0; i < 4; i++) {
        lwp_entry e[3];
        int ok[3];
        hg_sets_read(b, kVt[i], e, ok);
        if (!ok[0] || !ok[1] || !ok[2]) return 0;
        e[1] = e[2];
        e[1].tank = e[0].tank;
        for (t = 0; t < 3; t++) {
            e[t].vt = (uint8_t)kVt[i], e[t].type = (uint8_t)t;
            d.e[d.n++] = e[t];
        }
    }
    if (hg_coll_add_ws(root, &d, HG_SRC_MADE, "", "", id, sizeof id) != 0) return 0;
    if (t_item(CS_BOUND) < 0) {
        static lcs_doc_t cd;
        int k, j;
        memset(&cd, 0, sizeof cd);
        strcpy_s(cd.name, sizeof cd.name, CS_BOUND);
        cd.ns = 3; /* Vitzh, Decider, jeder VT */
        for (j = 0; j < 3; j++) {
            strcpy_s(cd.s[j].name, sizeof cd.s[j].name, j == 2 ? "W927 any" : j ? "W927 Decider" : "W927 Vitzh");
            cd.s[j].vt = j == 2 ? LCS_ANY : j ? 7 : 0;
            cd.s[j].pattern = 1;
            for (k = 0; k < LCS_NPART; k++) {
                cd.s[j].c.p[k].h = (uint8_t)((40 + k * 5 + j * 9) % 101);
                cd.s[j].c.p[k].l = (uint8_t)(70 - j * 10);
                cd.s[j].c.p[k].s = (uint8_t)((12 + k * 3) % 101);
            }
        }
        if (hg_coll_add_cs(root, &cd, HG_SRC_MADE, "", "", id, sizeof id) != 0) return 0;
    }
    hangar_test_reload();
    return t_item(WS_ITEM) >= 0 && t_item(CS_BOUND) >= 0;
}

/* ------------------------------------------------------------------ m Kontext */
static void w927_context(int *pass, int *fail)
{
    char why[400] = "";
    int vtctx = -1, wss = -1, vtm = -1, vt = -1, tot = 0, n;
    t_fresh();
    /* Waffensaetze aus der Collection */
    t_apply_from_coll(WS_ITEM);
    if (t_dlg() != 1 || !hangar_test_ap_mode(&vtctx, &wss, NULL, NULL)) WHY("ws: apply dialog");
    else if (vtctx != 0 || wss != 1) WHY("ws from collection: no VT context, All VTs default (%d, %d)", vtctx, wss);
    else if (t_has(HX_AP_WSSCOPE, 0) || t_has(HX_AP_WSFROM, -999)) WHY("ws from collection: no 'Only <VT>' / type mapping");
    else if (!t_en(HX_AP_WSSCOPE, 1) || !t_en(HX_AP_WSSCOPE, 2)) WHY("ws from collection: All + Choose offered");
    else if (t_has(HX_AP_MCELL, -999)) WHY("ws from collection: matrix only after Choose");
    hangar_test_click(HX_AP_WSSCOPE, 2);
    n = hangar_test_ap_count(&tot);
    if (!why[0] && (n != 12 || tot != 12 || !t_en(HX_AP_MCELL, 6 * 4 + 1) || t_has(HX_AP_MROW, 3)))
        WHY("ws matrix: 4 VTs x 3 = all ticked (%d/%d), rows only for VTs of the item", n, tot);
    hangar_test_click(HX_D_CANCEL, 0);
    /* Farben aus der Collection: Livery (alle VTs), gebundenes Schema (Matrix mit dessen VT), freies Schema (alle) */
    t_apply_from_coll("Steel Wolves livery");
    hangar_test_ap_mode(&vtctx, NULL, &vtm, NULL);
    if (!why[0] && (vtctx != 0 || vtm != 1 || t_has(HX_AP_VTMODE, 0) || t_has(HX_AP_VTMODE, 2) || !t_en(HX_AP_VTMODE, 3)))
        WHY("livery from collection: All 31 / Choose, no Only (%d, %d)", vtctx, vtm);
    hangar_test_click(HX_D_CANCEL, 0);
    t_apply_from_coll(CS_BOUND);
    hangar_test_ap_mode(&vtctx, NULL, &vtm, &vt);
    n = hangar_test_ap_count(&tot);
    if (!why[0] && (vtm != 3 || vt != 0 || n != 1 || tot != 31 || !hangar_test_ap_cell(0, 0, 0)))
        WHY("bound scheme (Vitzh): matrix with its VT only (%d, vt %d, %d/%d)", vtm, vt, n, tot);
    hangar_test_click(HX_AP_ENTRY, 0);
    hangar_test_dd_pick(1); /* W927 Decider */
    hangar_test_ap_mode(NULL, NULL, &vtm, &vt);
    n = hangar_test_ap_count(NULL);
    if (!why[0] && (vtm != 3 || vt != 7 || n != 1 || !hangar_test_ap_cell(7, 0, 0))) WHY("other bound scheme: its VT (%d, vt %d, %d)", vtm, vt, n);
    hangar_test_click(HX_AP_ENTRY, 0);
    hangar_test_dd_pick(2); /* W927 any */
    hangar_test_ap_mode(NULL, NULL, &vtm, NULL);
    if (!why[0] && (vtm != 1 || t_has(HX_AP_VTMODE, 0))) WHY("free scheme from collection: All 31 VTs (%d)", vtm);
    hangar_test_click(HX_D_CANCEL, 0);
    /* aus Pilots mit gewaehltem VT: wie bisher */
    hangar_test_click(HX_NAV, 0);
    hangar_test_click(HX_PILOT, t_pil("AAA"));
    hangar_test_click(HX_VTROW, 0);
    hangar_test_click(HX_A_WS, 0);
    hangar_test_ap_mode(&vtctx, &wss, NULL, NULL);
    if (!why[0] && (t_dlg() != 1 || vtctx != 1 || !t_has(HX_AP_WSSCOPE, 0) || t_has(HX_AP_WSSCOPE, 2)))
        WHY("ws from Pilots (VT): Only <VT> kept, no matrix (%d, %d)", vtctx, wss);
    else if (!why[0] && wss == 0 && !t_has(HX_AP_WSFROM, 0)) WHY("ws from Pilots: type mapping kept");
    hangar_test_click(HX_D_CANCEL, 0);
    hangar_test_click(HX_CELL, 0 * 8 + 3);
    hangar_test_click(HX_A_COL, 3);
    hangar_test_ap_mode(&vtctx, NULL, &vtm, NULL);
    if (!why[0] && (t_dlg() != 1 || vtctx != 1 || !t_has(HX_AP_VTMODE, 0) || !t_has(HX_AP_VTMODE, 2) || t_has(HX_AP_VTMODE, 3)))
        WHY("colors from Pilots (VT): Only/All/Pick kept (%d, %d)", vtctx, vtm);
    hangar_test_click(HX_D_CANCEL, 0);
    if (!why[0])
        GT_OK("74bm W927 apply from Collection without 'Only <VT>': weapon sets All VTs (default) / Choose (matrix 4 VTs x A/B/C), "
              "livery/free scheme All 31 / Choose, bound scheme = matrix with its VT; from Pilots with a VT the old choice stays");
    else GT_FAIL("74bm W927 context", "%s", why);
}

/* ------------------------------------------------------------------ n All */
static void w927_all(int *pass, int *fail)
{
    static uint8_t b0[3][LWPF_SIZE], b1[LWPF_SIZE];
    static lwj_doc_t d;
    char why[400] = "", root[1100];
    int m, k, vt, t, i;
    t_fresh();
    k = t_item(WS_ITEM);
    if (k < 0 || mlib_root(root, sizeof root) != 0 || hg_coll_load_ws(root, NULL, t_it(k), &d) != 0 || d.n != 12) {
        GT_FAIL("74bn W927 All", "item %d", k);
        return;
    }
    for (m = 0; m < 3; m++) t_read(m, b0[m]);
    t_apply_from_coll(WS_ITEM);
    hangar_test_click(HX_AP_PALL, 0);
    t_only((1u << t_pil("CHARLIE")) | (1u << t_pil("AAA")));
    hangar_test_click(HX_D_OK, 0);
    hangar_test_click(HX_D_OK, 0);
    if (t_dlg() != 0) WHY("apply closes the dialog (%s)", (char *)hangar_test_state(5));
    for (m = 0; m < 3 && !why[0]; m++) {
        if (!t_read(m, b1)) {
            WHY("read %d", m);
            break;
        }
        if (m == M_BRAVO) {
            if (memcmp(b0[m], b1, LWPF_SIZE)) WHY("unticked pilot BRAVO byte-identical");
            continue;
        }
        for (vt = 0; vt < 32; vt++) {
            lwp_entry a[3], b[3];
            int oa[3], ob[3], inp = 0;
            if (!hg_vt_has_sets(vt)) continue;
            hg_sets_read(b1, vt, a, oa);
            hg_sets_read(b0[m], vt, b, ob);
            for (i = 0; i < d.n; i++)
                if (d.e[i].vt == vt) {
                    inp = 1;
                    if (!oa[d.e[i].type] || !hg_ws_same(&a[d.e[i].type], &d.e[i])) WHY("pilot %d VT %d type %c = item", m, vt, 'A' + d.e[i].type);
                }
            if (!inp)
                for (t = 0; t < 3; t++)
                    if (memcmp(b1 + t_set_off(vt, t), b0[m] + t_set_off(vt, t), LWP_SET_U16 * 2)) WHY("pilot %d VT %d not in item changed", m, vt);
        }
    }
    hangar_test_click(HX_UNDO, 0);
    for (m = 0; m < 3 && !why[0]; m++)
        if (!t_read(m, b1) || memcmp(b0[m], b1, LWPF_SIZE)) WHY("undo: pilot %d byte-identical", m);
    if (!why[0])
        GT_OK("74bn W927 'All VTs in the item' from the Collection writes all 12 sets (type X -> type X) to the ticked pilots, "
              "other VTs and the unticked pilot byte-identical, Undo byte-identical");
    else GT_FAIL("74bn W927 All", "%s", why);
}

/* ------------------------------------------------------------------ o Matrix, Zustaende, Changed only */
static void w927_matrix(int *pass, int *fail)
{
    static uint8_t b0[3][LWPF_SIZE], b1[LWPF_SIZE];
    static lwj_doc_t d;
    static const int kVt[4] = { 0, 6, 13, 14 };
    char why[400] = "", root[1100];
    int m, k, i, t, n, tot, en = 1, nst[3] = { 0, 0, 0 };
    unsigned mask;
    size_t lo[8], bad = 0;
    RECT r;
    t_fresh();
    k = t_item(WS_ITEM);
    if (k < 0 || mlib_root(root, sizeof root) != 0 || hg_coll_load_ws(root, NULL, t_it(k), &d) != 0) {
        GT_FAIL("74bo W927 matrix", "%s", "item");
        return;
    }
    for (m = 0; m < 3; m++) t_read(m, b0[m]);
    mask = (1u << t_pil("CHARLIE")) | (1u << t_pil("AAA"));
    t_apply_from_coll(WS_ITEM);
    t_only(mask);
    hangar_test_click(HX_AP_WSSCOPE, 2);
    /* Zustaende = unabhaengig nachgerechnet (zwei Piloten zusammengefasst, dann jeder einzeln) */
    for (i = 0; i < 4 && !why[0]; i++)
        for (t = 0; t < 3; t++) {
            const int want = t_ws_state(&d, kVt[i], t, mask), got = hangar_test_ap_cell(kVt[i], t, 1);
            if (want != got) WHY("state VT %d type %c: %d, expected %d", kVt[i], 'A' + t, got, want);
            if (got >= 0 && got < 3) nst[got]++;
        }
    t_only(1u << t_pil("BRAVO")); /* BRAVO: Eintrag stammt aus BRAVOs Saetzen -> gleich */
    for (i = 0; i < 4 && !why[0]; i++)
        for (t = 0; t < 3; t++) {
            const int want = t_ws_state(&d, kVt[i], t, 1u << t_pil("BRAVO")), got = hangar_test_ap_cell(kVt[i], t, 1);
            if (want != got) WHY("state BRAVO VT %d type %c: %d, expected %d", kVt[i], 'A' + t, got, want);
            if (got >= 0 && got < 3) nst[got]++;
        }
    if (!why[0] && (!nst[ST_SAME] || !(nst[ST_NEW] + nst[ST_CHG]))) WHY("states cover same and new/changed (%d/%d/%d)", nst[0], nst[1], nst[2]);
    t_only(mask);
    /* None -> Apply aus mit Hinweis; dann Zelle (6, B), Zelle (13, C), Zeile 14 */
    hangar_test_click(HX_AP_MNONE, 0);
    n = hangar_test_ap_count(&tot);
    if (!why[0] && (n != 0 || !hangar_test_hit(HX_D_OK, 0, NULL, &en) || en)) WHY("nothing ticked: Preview off (%d, en %d)", n, en);
    hangar_test_click(HX_AP_MCELL, 6 * 4 + 1);
    hangar_test_click_direct(HX_AP_MCELL, 13 * 4 + 2);
    hangar_test_click_direct(HX_AP_MROW, 14);
    n = hangar_test_ap_count(&tot);
    if (!why[0] && (n != 5 || tot != 12)) WHY("5 of 12 ticked (%d of %d)", n, tot);
    if (!why[0] && (!hangar_test_ap_cell(14, 0, 0) || !hangar_test_ap_cell(14, 2, 0) || hangar_test_ap_cell(6, 0, 0)))
        WHY("row = whole VT, others unticked");
    hangar_test_click_direct(HX_AP_MROW, 14); /* alle an -> Zeile aus */
    if (!why[0] && hangar_test_ap_count(NULL) != 2) WHY("row toggles off");
    hangar_test_click_direct(HX_AP_MROW, 14);
    hangar_test_click(HX_D_OK, 0); /* Vorschau */
    hangar_test_click(HX_D_OK, 0); /* Apply */
    if (!why[0] && t_dlg() != 0) WHY("apply (%s)", (char *)hangar_test_state(5));
    lo[0] = t_set_off(6, 1), lo[1] = t_set_off(13, 2), lo[2] = t_set_off(14, 0), lo[3] = t_set_off(14, 1), lo[4] = t_set_off(14, 2);
    for (m = 0; m < 3 && !why[0]; m++) {
        lwp_entry e[3];
        int ok[3];
        if (!t_read(m, b1)) {
            WHY("read %d", m);
            break;
        }
        if (m == M_BRAVO) {
            if (memcmp(b0[m], b1, LWPF_SIZE)) WHY("unticked pilot BRAVO byte-identical");
            continue;
        }
        if (!t_diff_only(b0[m], b1, lo, LWP_SET_U16 * 2, 5, 0, &bad)) WHY("pilot %d: byte 0x%zx outside the ticked sets changed", m, bad);
        for (i = 0; i < d.n && !why[0]; i++) {
            const lwp_entry *pe = &d.e[i];
            const int on = (pe->vt == 6 && pe->type == 1) || (pe->vt == 13 && pe->type == 2) || pe->vt == 14;
            hg_sets_read(b1, pe->vt, e, ok);
            if (on && (!ok[pe->type] || !hg_ws_same(&e[pe->type], pe))) WHY("pilot %d VT %d type %c = item", m, pe->vt, 'A' + pe->type);
        }
    }
    if (!why[0]) {
        static uint8_t f1[LWPF_SIZE];
        t_read(M_AAA, f1);
        hangar_test_click(HX_UNDO, 0);
        for (m = 0; m < 3 && !why[0]; m++)
            if (!t_read(m, b1) || memcmp(b0[m], b1, LWPF_SIZE)) WHY("undo: pilot %d byte-identical", m);
        if (!memcmp(f1, b0[M_AAA], LWPF_SIZE)) WHY("matrix apply changed AAA at all");
    }
    /* Changed only: AAA bekommt (0, A); danach ist die Zelle "gleich" und Changed only laesst sie aus */
    if (!why[0]) {
        const int pa = t_pil("AAA");
        int want = 0;
        t_apply_from_coll(WS_ITEM);
        t_only(1u << pa);
        hangar_test_click(HX_AP_WSSCOPE, 2);
        hangar_test_click(HX_AP_MNONE, 0);
        hangar_test_click(HX_AP_MCELL, 0);
        hangar_test_click(HX_D_OK, 0);
        hangar_test_click(HX_D_OK, 0);
        t_apply_from_coll(WS_ITEM);
        t_only(1u << pa);
        hangar_test_click(HX_AP_WSSCOPE, 2);
        if (hangar_test_ap_cell(0, 0, 1) != ST_SAME) WHY("after apply (0, A) is 'same' (%d)", hangar_test_ap_cell(0, 0, 1));
        hangar_test_click(HX_AP_MCHG, 0);
        for (i = 0; i < 4; i++)
            for (t = 0; t < 3; t++) {
                const int st = t_ws_state(&d, kVt[i], t, 1u << pa);
                want += st != ST_SAME;
                if (!why[0] && hangar_test_ap_cell(kVt[i], t, 0) != (st != ST_SAME)) WHY("changed only: VT %d type %c", kVt[i], 'A' + t);
            }
        if (!why[0] && (hangar_test_ap_count(NULL) != want || want < 1 || want > 11)) WHY("changed only = %d cells (%d)", want, hangar_test_ap_count(NULL));
        hangar_test_click(HX_AP_MALL, 0);
        hangar_test_click(HX_D_OK, 0);
        hangar_test_click(HX_D_OK, 0);
        t_apply_from_coll(WS_ITEM);
        t_only(1u << pa);
        hangar_test_click(HX_AP_WSSCOPE, 2);
        hangar_test_click(HX_AP_MCHG, 0);
        n = hangar_test_ap_count(NULL);
        if (!why[0] && (n != 0 || !hangar_test_hit(HX_D_OK, 0, &r, &en) || en)) WHY("all same: changed only = 0, Preview off (%d)", n);
        hangar_test_click(HX_D_CANCEL, 0);
        hangar_test_click(HX_UNDO, 0);
        hangar_test_click(HX_UNDO, 0);
        if (!t_read(M_AAA, b1) || memcmp(b0[M_AAA], b1, LWPF_SIZE)) WHY("two undos: AAA byte-identical");
    }
    if (!why[0])
        GT_OK("74bo W927 matrix: states new/changed/same = recomputed (two pilots and one), None = Preview off, cell/row ticks -> "
              "exactly those 5 sets written to CHARLIE+AAA (all other bytes and BRAVO byte-identical), Undo byte-identical, "
              "Changed only skips 'same' sets (all same -> nothing ticked, Preview off)");
    else GT_FAIL("74bo W927 matrix", "%s", why);
}

/* ------------------------------------------------------------------ p Farben */
static void w927_colors(int *pass, int *fail)
{
    static uint8_t b0[LWPF_SIZE], b1[LWPF_SIZE], o0[LWPF_SIZE];
    const hg_rom_t *rom = (const hg_rom_t *)hangar_test_state(4);
    char why[400] = "";
    int pa, st0, st1, n;
    size_t lo[2], bad = 0;
    t_fresh();
    if (!rom || !rom->ok) {
        GT_FAIL("74bp W927 colors", "%s", "factory table");
        return;
    }
    pa = t_pil("AAA");
    t_read(M_AAA, b0);
    t_read(M_BRAVO, o0);
    t_apply_from_coll("Steel Wolves livery");
    t_only(1u << pa);
    hangar_test_click(HX_AP_VTMODE, 3);
    hangar_test_click(HX_AP_MNONE, 0);
    hangar_test_click_direct(HX_AP_MCELL, 7 * 4 + 1);  /* Decider URBAN */
    hangar_test_click_direct(HX_AP_MCELL, 0 * 4 + 3);  /* Vitzh DESERT */
    n = hangar_test_ap_count(NULL);
    st0 = hangar_test_ap_cell(7, 1, 1);
    if (n != 2) WHY("2 patterns ticked (%d)", n);
    if (!why[0] && st0 != (hg_pat_factory(rom, b0, 7, 1) ? ST_NEW : ST_CHG)) WHY("state Decider URBAN %d", st0);
    hangar_test_click(HX_D_OK, 0);
    if (!hg_pat_factory(rom, b0, 7, 1) || !hg_pat_factory(rom, b0, 0, 3)) hangar_test_click_direct(HX_AP_OVW, 0); /* eigene Farben */
    hangar_test_click(HX_D_OK, 0);
    t_read(M_AAA, b1);
    lo[0] = (size_t)(hg_patc(b1, 7, 1) - b1), lo[1] = (size_t)(hg_patc(b1, 0, 3) - b1);
    if (!why[0] && !t_diff_only(b0, b1, lo, HG_ENT, 2, 1, &bad)) WHY("only the 2 ticked patterns changed (byte 0x%zx)", bad);
    t_read(M_BRAVO, b1);
    if (!why[0] && memcmp(o0, b1, LWPF_SIZE)) WHY("BRAVO byte-identical");
    t_apply_from_coll("Steel Wolves livery");
    t_only(1u << pa);
    hangar_test_click(HX_AP_VTMODE, 3);
    st1 = hangar_test_ap_cell(7, 1, 1);
    if (!why[0] && (st1 != ST_SAME || hangar_test_ap_cell(0, 3, 1) != ST_SAME)) WHY("after apply: 'same' (%d)", st1);
    hangar_test_click(HX_D_CANCEL, 0);
    hangar_test_click(HX_UNDO, 0);
    t_read(M_AAA, b1);
    if (!why[0] && memcmp(b0, b1, LWPF_SIZE)) WHY("undo livery byte-identical");
    /* gebundenes Schema: W927 Vitzh -> nur Vitzh, Pattern des Schemas (URBAN) */
    t_apply_from_coll(CS_BOUND);
    t_only(1u << pa);
    hangar_test_click(HX_D_OK, 0);
    if (!hg_pat_factory(rom, b0, 0, 1)) hangar_test_click_direct(HX_AP_OVW, 0); /* AAA Vitzh URBAN: eigene Farben */
    hangar_test_click(HX_D_OK, 0);
    t_read(M_AAA, b1);
    lo[0] = (size_t)(hg_patc(b1, 0, 1) - b1);
    if (!why[0] && !t_diff_only(b0, b1, lo, HG_ENT, 1, 1, &bad)) WHY("bound scheme: only Vitzh URBAN (byte 0x%zx, %.100s)", bad, (char *)hangar_test_state(5));
    hangar_test_click(HX_UNDO, 0);
    t_read(M_AAA, b1);
    if (!why[0] && memcmp(b0, b1, LWPF_SIZE)) WHY("undo scheme byte-identical");
    if (!why[0])
        GT_OK("74bp W927 colors: livery matrix (VT x pattern) writes exactly the 2 ticked patterns (state new/changed before, "
              "same after), other pilot byte-identical; bound scheme from the Collection only into its VT; Undo byte-identical");
    else GT_FAIL("74bp W927 colors", "%s", why);
}

/* ------------------------------------------------------------------ q Layout */
static void w927_layout(int *pass, int *fail)
{
    static const int kD[3] = { 96, 120, 144 };
    char why[400] = "", lang0[8];
    int lg, dd;
    strcpy_s(lang0, sizeof lang0, sb_lang_code());
    for (lg = 0; lg < 2 && !why[0]; lg++) {
        sb_lang_set(lg ? "de" : "en");
        for (dd = 0; dd < 3 && !why[0]; dd++) {
            const int W = MulDiv(1366, kD[dd], 96), Hh = MulDiv(768, kD[dd], 96);
            char w[80];
            RECT r;
            int s;
            for (s = 0; s < 2 && !why[0]; s++) {
                hangar_render_off(1, NULL, W, Hh, kD[dd], NULL);
                t_apply_from_coll(s == 0 ? LWJ_COMM_NAME : "Steel Wolves livery");
                if (t_dlg() != 1) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "%s: no apply dialog", s ? "livery" : "community");
                    break;
                }
                hangar_test_click(s == 0 ? HX_AP_WSSCOPE : HX_AP_VTMODE, s == 0 ? 2 : 3);
                hangar_rerender(NULL);
                _snprintf_s(w, sizeof w, _TRUNCATE, "%s matrix %s @%d", s ? "livery" : "weapon", lg ? "de" : "en", kD[dd]);
                if (!hangar_test_hit(HX_D_OK, 0, &r, NULL) || r.bottom > Hh || !t_has(HX_AP_MALL, 0) || !t_has(HX_AP_MCHG, 0) ||
                    !t_has(HX_AP_MCOL, s ? 3 : 2) || !t_layout(why, sizeof why, w)) {
                    if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, "%s: controls", w);
                    break;
                }
                hangar_test_click(HX_D_OK, 0); /* Vorschau */
                _snprintf_s(w, sizeof w, _TRUNCATE, "%s preview %s @%d", s ? "livery" : "weapon", lg ? "de" : "en", kD[dd]);
                if (!hangar_test_hit(HX_D_OK, 0, &r, NULL) || r.bottom > Hh || !t_layout(why, sizeof why, w)) {
                    if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, "%s: dialog", w);
                    break;
                }
                hangar_test_click(HX_D_CANCEL, 0);
            }
        }
    }
    sb_lang_set(lang0);
    if (!why[0])
        GT_OK("74bq W927 layout 1366x768 at 100/125/150 % (EN, DE): weapon-set matrix with 31 VTs (scrolls) and livery matrix "
              "(4 patterns) with All/None/Changed only and column ticks, previews - no overlap, footer inside");
    else GT_FAIL("74bq W927 layout", "%s", why);
}

/* ------------------------------------------------------------------ Einstieg (aus w897_gui_selftest, Umgebung steht) */
void w927_gui_selftest(int *pass, int *fail)
{
    char root[1100];
    w897_t_pilots(1);
    hangar_render_off(1, NULL, 1920, 1080, 96, NULL);
    hangar_test_reload();
    if (mlib_root(root, sizeof root) != 0 || !t_seed(root)) {
        GT_FAIL("74bm W927 environment", "%s", "test item");
        hangar_close();
        return;
    }
    w927_context(pass, fail);
    w927_all(pass, fail);
    w927_matrix(pass, fail);
    w927_colors(pass, fail);
    w927_layout(pass, fail);
    {
        int k = t_item(WS_ITEM);
        if (k >= 0) hg_coll_remove(root, t_it(k));
        hangar_test_reload();
        k = t_item(CS_BOUND);
        if (k >= 0) hg_coll_remove(root, t_it(k));
    }
    w897_t_pilots(1);
    hangar_close();
}

/* ------------------------------------------------------------------ Bilder (Ablaeufe fuer das Review)
 * loc_w897_x927a  Collection -> Apply (Waffensaetze "BRAVO · my sniper sets"): All VTs in the item (Standard)
 * loc_w897_x927b  ... Choose VTs and types: Matrix, CHARLIE + AAA, einige Haken aus
 * loc_w897_x927c  ... Matrix mit 31 VTs (Community-Standard), Changed only fuer BRAVO
 * loc_w897_x927d  ... Vorschau der Matrix-Auswahl
 * loc_w897_x927e  Collection -> Apply Livery: Choose VTs and patterns (Matrix 4 Patterns)
 * loc_w897_x927f  Collection -> Apply gebundenes Schema (Arctic Wolf, Vitzh): Matrix mit seinem VT
 * loc_w897_x927g  Pilots (VT gewaehlt) -> Apply weapon sets: "Only Vitzh" bleibt
 * loc_w897_x927h  Matrix ohne Haken: Hinweis, Preview aus */
void w927_shot_steps(const char *st)
{
    const char *x = strstr(st, "x927");
    if (!x) return;
    w897_t_pilots(1);
    hangar_test_reload();
    switch (x[4]) {
    case 'a':
    case 'b':
    case 'd':
    case 'h':
        t_apply_from_coll(WS_SHOT);
        t_only((1u << t_pil("CHARLIE")) | (1u << t_pil("AAA")));
        if (x[4] == 'a') return;
        hangar_test_click(HX_AP_WSSCOPE, 2);
        if (x[4] == 'h') {
            hangar_test_click(HX_AP_MNONE, 0);
            return;
        }
        hangar_test_click(HX_AP_MCELL, 0 * 4 + 2);
        hangar_test_click(HX_AP_MCELL, 6 * 4 + 0);
        hangar_test_click_direct(HX_AP_MROW, 13);
        if (x[4] == 'd') hangar_test_click(HX_D_OK, 0);
        return;
    case 'c':
        t_apply_from_coll(LWJ_COMM_NAME);
        t_only(1u << t_pil("BRAVO"));
        hangar_test_click(HX_AP_WSSCOPE, 2);
        hangar_test_click(HX_AP_MCHG, 0);
        return;
    case 'e':
        t_apply_from_coll("Steel Wolves livery");
        t_only((1u << t_pil("BRAVO")) | (1u << t_pil("AAA")));
        hangar_test_click(HX_AP_VTMODE, 3);
        hangar_test_click(HX_AP_MCOL, 2);
        return;
    case 'f':
        t_apply_from_coll("Arctic Wolf pack");
        t_only(1u << t_pil("BRAVO"));
        return;
    case 'g':
        hangar_test_click(HX_NAV, 0);
        hangar_test_click(HX_PILOT, t_pil("BRAVO"));
        hangar_test_click(HX_VTROW, 0);
        hangar_test_click(HX_A_WS, 0);
        return;
    }
}
