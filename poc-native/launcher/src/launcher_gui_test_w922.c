/* launcher_gui_test_w922.c - W922 HANGAR-EDIT: Selbsttest (Faelle 74ba-74bg) und Bilder (--ui-shot tools --state
 * loc_w897_x922*). Laeuft in der Umgebung von launcher_gui_test_w897.c (eigener TEMP-Ordner, erfundene Werkstabelle,
 * Testpiloten AAA/BRAVO/CHARLIE, erfundene Sammlung, kein Netz, kein Fenster auf dem Bildschirm).
 *  a Library: Ueberschreiben mit Sicherung (lml_replace), Undo genau einmal, alter Eintrag ohne "modified",
 *    Herkunft/Erstelldatum bleiben, Mods/Mitgeliefertes nie, Mod-Update laesst eigene Eintraege in Ruhe
 *  b Weapon shop "Only my changes": Community-Standard als Start, 3 VTs geaendert -> 3 VTs im Pack (je A/B/C),
 *    "Whole configuration" wie bisher, leeres Pack nicht speicherbar, Save as new -> eigener Eintrag als neue Quelle
 *  c Weiterbearbeiten: Collection-Karte "Edit", VT dazu, VT entfernen, Save ueberschreibt, Undo last save einmal
 *  d Schreibgeschuetzte Quellen: Mod, Mitgeliefertes, Pilot, Werk - nur "Save as new..." ("Copy of ...")
 *  e Teil-Paket: auf alle Piloten anwenden (andere VTs unveraendert), teilen (Share packs), importieren
 *  f Paint shop: Save (Schema/Livery, mehrere Schemata), Undo, Save as new (Livery/Schema), Mod nur als Start
 *  g Farbanzeige-Schalter nur auf Farbseiten, Wahl bleibt; Layout der Werkzeugleisten 1366x768 bei 100/125/150 %
 * ASCII-Quelltext. */
#include "launcher_gui_int.h"
#include "launcher_hangar.h"
#include "launcher_gui_hangar_hx.h"
#include "launcher_wpreset.h"
#include "loc_wpreset_file.h"
#include "loc_wpreset_names.h"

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
void hangar_test_ws_start(int src);
void hangar_test_slider(int part, int ch, int v);
int hangar_test_ws_in(int vt, int type);

#define WHY(...)                                                                \
    do {                                                                        \
        if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__);     \
    } while (0)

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

static int t_item_src(const char *name, int src) /* gleicher Name aus verschiedener Herkunft (Mod "Desert Fox" vs. Import) */
{
    const int n = *(int *)hangar_test_state(7);
    const hg_item_t *it = (const hg_item_t *)hangar_test_state(8);
    int i;
    for (i = 0; i < n; i++)
        if (!strcmp(it[i].e.name, name) && it[i].src == src) return i;
    return -1;
}

static const hg_item_t *t_it(int k)
{
    return k >= 0 ? (const hg_item_t *)hangar_test_state(8) + k : NULL;
}

/* Eintrag in der Sammlung waehlen (wie ein Klick auf die Karte, auch wenn sie ausserhalb des sichtbaren Bereichs liegt) */
static void t_select(int k)
{
    if (k < 0) return;
    strcpy_s((char *)hangar_test_state(14), HG_REF, ((const hg_item_t *)hangar_test_state(8))[k].ref);
    hangar_rerender(NULL);
}

static hg_wshop_t *t_w(void)
{
    return (hg_wshop_t *)hangar_test_state(31);
}

static int t_tab(void)
{
    return *(int *)hangar_test_state(12);
}

static int t_dlg(void)
{
    return *(int *)hangar_test_state(6);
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
    hangar_test_click(HX_W_VT, vt);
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

static int t_vt_count(void) /* VTs im Pack */
{
    int vt, n = 0;
    for (vt = 0; vt < 32; vt++) n += hangar_test_ws_in(vt, 0) || hangar_test_ws_in(vt, 1) || hangar_test_ws_in(vt, 2);
    return n;
}

static int t_set_count(void)
{
    int vt, t, n = 0;
    for (vt = 0; vt < 32; vt++)
        for (t = 0; t < 3; t++) n += hangar_test_ws_in(vt, t);
    return n;
}

static uint32_t t_doc_vts(const lwj_doc_t *d)
{
    uint32_t m = 0;
    int i;
    for (i = 0; i < d->n; i++) m |= 1u << d->e[i].vt;
    return m;
}

static int t_bits(uint32_t m)
{
    int n = 0;
    for (; m; m &= m - 1) n++;
    return n;
}

/* Treffer duerfen sich nur verschachtelt ueberdecken (wie t_layout_ok in W897) */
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

static size_t t_read(const char *u8, char *buf, size_t cap)
{
    FILE *f = NULL;
    size_t n;
    if (u8_fopen_s(&f, u8, "rb") != 0 || !f) return 0;
    n = fread(buf, 1, cap, f);
    fclose(f);
    return n;
}

static void t_entry_path(const char *root, const hg_item_t *it, const char *file, char *out, size_t cap)
{
    _snprintf_s(out, cap, _TRUNCATE, "%s/%s/%s/%s", root, lml_kind_dir(it->lkind), it->id, file);
}

/* ------------------------------------------------------------------ a Library */
static void w922_lib(int *pass, int *fail, const char *root)
{
    static lwj_doc_t d;
    static char b1[LWJ_MAX_BYTES + 1], b2[LWJ_MAX_BYTES + 1];
    char why[400] = "", id[LML_ID_MAX], p[1300], tp[1300];
    lml_entry_t e, e2, gb;
    wchar_t w[1300];
    size_t n1, n2;
    int k;
    /* eigener Eintrag (alt: ohne "modified") */
    memset(&d, 0, sizeof d);
    strcpy_s(d.name, sizeof d.name, "W922 lib");
    hg_ws_factory(0, 0, &d.e[0]);
    d.e[0].vt = 0, d.e[0].type = 0;
    d.n = 1;
    if (hg_coll_add_ws(root, &d, HG_SRC_MADE, "", "", id, sizeof id) != 0) WHY("add");
    {
        static char eb[LML_ENTRY_MAX + 1];
        _snprintf_s(p, sizeof p, _TRUNCATE, "%s/vtconfigs/%s/entry.json", root, id);
        n1 = t_read(p, eb, LML_ENTRY_MAX);
        eb[n1] = 0;
        if (!n1 || strstr(eb, "\"modified\"")) WHY("new entry without modified");
        if (lml_entry_parse(eb, n1, &e) != LML_OK || e.modified != 0 || e.src != LML_SRC_MADE) WHY("old entry (no modified) parses");
    }
    /* Ueberschreiben: Sicherung, modified, Herkunft/Anlage bleiben */
    _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s/w922_payload.json", root);
    u8_to_w(tp, w, 1300);
    d.e[0].type = 1;
    strcpy_s(d.name, sizeof d.name, "W922 lib v2");
    lwj_write_file(w, &d);
    e2 = e;
    strcpy_s(e2.name, sizeof e2.name, "W922 lib v2");
    e2.modified = 1797300000;
    if (lml_prev_exists(root, LML_K_VTCONFIG, id)) WHY("no backup before the first save");
    if (lml_replace(root, LML_K_VTCONFIG, id, &e2, tp) != LML_OK) WHY("replace");
    if (!lml_prev_exists(root, LML_K_VTCONFIG, id)) WHY("backup after save");
    {
        static lml_item_t li[LML_MAX];
        int bad, i, m = lml_scan(root, LML_K_VTCONFIG, li, LML_MAX, &bad);
        for (i = 0; i < m && strcmp(li[i].id, id); i++) {
        }
        if (i >= m || strcmp(li[i].e.name, "W922 lib v2") || li[i].e.modified != 1797300000 || li[i].e.added != e.added ||
            li[i].e.src != LML_SRC_MADE)
            WHY("replaced entry (name, modified, added, origin)");
    }
    /* Herkunft oder Anlage anders: abgelehnt */
    e2.added = e.added + 1;
    if (lml_replace(root, LML_K_VTCONFIG, id, &e2, tp) != LML_E_FIELD) WHY("other added refused");
    e2.added = e.added;
    e2.src = LML_SRC_GAME;
    if (lml_replace(root, LML_K_VTCONFIG, id, &e2, tp) != LML_E_FIELD) WHY("other origin refused");
    /* Undo: alter Stand zurueck, danach keine Sicherung mehr */
    if (lml_restore_prev(root, LML_K_VTCONFIG, id) != LML_OK) WHY("restore");
    if (lml_prev_exists(root, LML_K_VTCONFIG, id) || lml_restore_prev(root, LML_K_VTCONFIG, id) == LML_OK) WHY("undo only once");
    lml_payload_path(root, LML_K_VTCONFIG, id, p, sizeof p);
    u8_to_w(p, w, 1300);
    if (lwj_read_file(w, &d) != LWJ_OK || d.n != 1 || d.e[0].type != 0) WHY("payload restored");
    {
        static lml_item_t li[LML_MAX];
        int bad, i, m = lml_scan(root, LML_K_VTCONFIG, li, LML_MAX, &bad);
        for (i = 0; i < m && strcmp(li[i].id, id); i++) {
        }
        if (i >= m || strcmp(li[i].e.name, "W922 lib") || li[i].e.modified != 0) WHY("entry restored");
    }
    /* Mods und Mitgeliefertes: nie ueberschreiben; ein Mod-Update laesst eigene Eintraege in Ruhe */
    memset(&gb, 0, sizeof gb);
    gb.kind = LML_K_VTCONFIG, gb.loc = 1, gb.src = LML_SRC_GB, gb.mod_id = 9922, gb.file_id = 9923, gb.added = 1797000000;
    strcpy_s(gb.name, sizeof gb.name, "W922 mod");
    strcpy_s(gb.md5, sizeof gb.md5, "0123456789abcdef0123456789abcdef");
    {
        char gid[LML_ID_MAX];
        lml_payload_path(root, LML_K_VTCONFIG, id, p, sizeof p);
        n1 = t_read(p, b1, LWJ_MAX_BYTES);
        if (lml_add(root, &gb, tp, gid, sizeof gid) != LML_OK) WHY("mod add");
        gb.file_date = 5;
        if (lml_add(root, &gb, tp, gid, sizeof gid) != LML_OK) WHY("mod update");
        if (lml_replace(root, LML_K_VTCONFIG, gid, &gb, tp) != LML_E_FIELD) WHY("mod never overwritten");
        n2 = t_read(p, b2, LWJ_MAX_BYTES);
        if (!n1 || n1 != n2 || memcmp(b1, b2, n1)) WHY("mod update left the own item alone");
        lml_remove(root, LML_K_VTCONFIG, gid);
    }
    /* Entfernen nimmt die Sicherung mit (Ordner leer -> weg) */
    lml_replace(root, LML_K_VTCONFIG, id, &e, tp);
    lml_remove(root, LML_K_VTCONFIG, id);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/vtconfigs/%s", root, id);
    u8_to_w(p, w, 1300);
    if (GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES) WHY("remove deletes the backup too");
    u8_to_w(tp, w, 1300);
    DeleteFileW(w);
    (void)k;
    if (!why[0])
        GT_OK("74ba W922 Library: own item overwritten with one backup (origin/added kept, modified set), old entry without "
              "\"modified\" read, undo exactly once, other origin/added refused, mods never overwritten, mod update leaves own "
              "items alone, remove takes the backup");
    else GT_FAIL("74ba W922 Library", "%s", why);
}

/* ------------------------------------------------------------------ b Only my changes / c Weiterbearbeiten */
static int s_vts[4];

static void w922_mine(int *pass, int *fail, const char *root)
{
    static lwj_doc_t d;
    hg_wshop_t *W;
    char why[400] = "";
    int kc, k, i, vt, t, en, n;
    hangar_render_off(3, NULL, 1920, 1080, 96, NULL);
    W = t_w();
    kc = t_item(LWJ_COMM_NAME);
    if (kc < 0) WHY("community item");
    else {
        hangar_test_ws_start(100 + kc);
        hangar_rerender(NULL);
        if (!hangar_test_hit(HX_W_SAVE, 0, NULL, &en) || en) WHY("included: Save shown but off (read-only)");
        if (!hangar_test_hit(HX_W_SAVENEW, 0, NULL, &en) || en) WHY("nothing changed: Save as new disabled");
        if (strncmp(W->name, "Copy of", 7)) WHY("name suggestion Copy of (%s)", W->name);
        if (t_vt_count() != 0) WHY("no change -> empty pack (%d)", t_vt_count());
        /* 3 VTs aendern */
        for (n = 0, vt = 0; vt < 32 && n < 3; vt++)
            if (W->bsrc[vt][0] && W->bsrc[vt][1] && W->bsrc[vt][2] && t_change_vt(vt)) s_vts[n++] = vt;
        if (n < 3) WHY("3 VTs changed (%d)", n);
        if (t_vt_count() != 3) WHY("only my changes: 3 VTs in the pack (%d)", t_vt_count());
        if (t_set_count() != 9) WHY("each changed VT with A/B/C (%d sets)", t_set_count());
        for (i = 0; i < 3; i++)
            for (t = 1; t < 3; t++)
                if (!hg_ws_same(&W->e[s_vts[i]][t], &W->base[s_vts[i]][t])) WHY("unchanged types keep the source");
        hangar_test_click(HX_W_MODE, 1);
        {
            int whole = 0;
            for (vt = 0; vt < 32; vt++)
                for (t = 0; t < 3; t++) whole += W->has[vt][t];
            if (!W->whole || t_set_count() != whole || t_vt_count() <= 3) WHY("whole configuration = as before (%d / %d)", t_set_count(), whole);
        }
        hangar_test_click(HX_W_MODE, 0);
        if (W->whole || t_vt_count() != 3) WHY("back to only my changes");
        /* Save as new -> eigener Eintrag, danach Quelle */
        strcpy_s(W->name, sizeof W->name, "W922 my three");
        if (!hangar_test_click(HX_W_SAVENEW, 0) || t_dlg() != 3) WHY("save as new opens details");
        hangar_test_click(HX_D_OK, 0);
        k = t_item("W922 my three");
        if (k < 0) WHY("saved (%s)", (char *)hangar_test_state(5));
        else {
            const hg_item_t *it = t_it(k);
            if (it->src != HG_SRC_MADE || it->nvts != 3 || it->nsets != 9) WHY("made item with 3 VTs (%d VTs, %d sets)", it->nvts, it->nsets);
            if (hg_coll_load_ws(root, NULL, it, &d) != 0 || t_doc_vts(&d) != ((1u << s_vts[0]) | (1u << s_vts[1]) | (1u << s_vts[2])))
                WHY("item holds exactly the 3 changed VTs");
            if (strcmp(W->sref, it->ref) || !hangar_test_hit(HX_W_SAVE, 0, NULL, &en) || en) WHY("own item is the new source (Save off until changed)");
            if (t_vt_count() != 3) WHY("pack after saving = the item (%d)", t_vt_count());
        }
    }
    /* Werk als Start: ein VT geaendert -> dieser VT mit A/B/C */
    hangar_test_ws_start(1);
    for (vt = 0; vt < 32 && !t_change_vt(vt); vt++) {
    }
    if (t_vt_count() != 1 || t_set_count() != 3) WHY("factory start: 1 VT with A/B/C (%d, %d)", t_vt_count(), t_set_count());
    hangar_test_click(HX_W_RESETVT, 0);
    hangar_rerender(NULL);
    if (t_vt_count() != 0 || !hangar_test_hit(HX_W_SAVENEW, 0, NULL, &en) || en) WHY("empty pack cannot be saved");
    if (!why[0])
        GT_OK("74bb W922 Weapon shop only my changes: Community default as start, 3 VTs changed -> 3 VTs x A/B/C in the pack "
              "(not the whole table), whole configuration = previous behaviour, Save as new -> own item = new source, factory "
              "start 1 VT, empty pack not saveable");
    else GT_FAIL("74bb W922 Weapon shop only my changes", "%s", why);
}

static void w922_edit(int *pass, int *fail, const char *root)
{
    static lwj_doc_t d;
    hg_wshop_t *W;
    char why[400] = "", ref[HG_REF];
    int k, kb, en, vt4 = -1, vt;
    long long added;
    hangar_render_off(1, NULL, 1920, 1080, 96, NULL);
    W = t_w();
    k = t_item("W922 my three");
    kb = t_item("Brawler sets (Juggernaut)");
    if (k < 0 || kb < 0) {
        GT_FAIL("74bc W922 Edit / Save / Undo last save", "%s", "items missing");
        return;
    }
    strcpy_s(ref, sizeof ref, t_it(k)->ref);
    added = t_it(k)->e.added;
    if (!hangar_test_hit(HX_C_CEDIT, k, NULL, &en) || !en) WHY("card of own item: Edit");
    hangar_test_click(HX_C_ORIGIN, 4); /* Mods */
    if (!hangar_test_hit(HX_C_ITEM, kb, NULL, NULL) || hangar_test_hit(HX_C_CEDIT, kb, NULL, NULL)) WHY("card of a mod: no Edit");
    hangar_test_click(HX_C_ORIGIN, 0);
    hangar_test_click(HX_C_CEDIT, k);
    if (t_tab() != 3 || strcmp(W->sref, ref) || strcmp(W->name, "W922 my three")) WHY("Edit opens the Weapon shop on the item");
    if (t_vt_count() != 3) WHY("own item: its VTs stay in (%d)", t_vt_count());
    /* VT dazu, VT entfernen, umbenennen, Save */
    for (vt = 0; vt < 32 && vt4 < 0; vt++)
        if (vt != s_vts[0] && vt != s_vts[1] && vt != s_vts[2] && t_change_vt(vt)) vt4 = vt;
    hangar_test_click(HX_W_VT, s_vts[0]);
    hangar_test_click(HX_W_RESETVT, 0);
    if (hangar_test_ws_in(s_vts[0], 0) || t_vt_count() != 3) WHY("remove VT from item (%d)", t_vt_count());
    strcpy_s(W->name, sizeof W->name, "W922 my three v2");
    if (!hangar_test_click(HX_W_SAVE, 0)) WHY("Save");
    k = t_item("W922 my three v2");
    if (k < 0 || strcmp(t_it(k)->ref, ref)) WHY("Save overwrites the same item (%s)", (char *)hangar_test_state(5));
    else {
        const hg_item_t *it = t_it(k);
        if (it->e.added != added || it->src != HG_SRC_MADE || it->e.modified <= 0) WHY("origin/added kept, modified set");
        if (hg_coll_load_ws(root, NULL, it, &d) != 0 ||
            t_doc_vts(&d) != ((1u << s_vts[1]) | (1u << s_vts[2]) | (1u << vt4)))
            WHY("item = old VTs + new VT - removed VT");
        if (!strstr((char *)hangar_test_state(5), "apply")) WHY("status: apply again (%s)", (char *)hangar_test_state(5));
        if (t_item("W922 my three") >= 0) WHY("no second item");
    }
    /* Undo last save: einmal */
    if (!hangar_test_hit(HX_UNDOSAVE, HG_US_WEAPON, NULL, &en) || !en) WHY("Undo last save offered");
    hangar_test_click(HX_UNDOSAVE, HG_US_WEAPON);
    k = t_item("W922 my three");
    if (k < 0) WHY("undo restores name");
    else if (hg_coll_load_ws(root, NULL, t_it(k), &d) != 0 ||
             t_doc_vts(&d) != ((1u << s_vts[0]) | (1u << s_vts[1]) | (1u << s_vts[2])) || t_it(k)->e.modified != 0)
        WHY("undo restores content");
    hangar_rerender(NULL);
    if (hangar_test_hit(HX_UNDOSAVE, HG_US_WEAPON, NULL, NULL)) WHY("undo only once");
    if (!hangar_test_ws_in(s_vts[0], 0) || strcmp(W->name, "W922 my three")) WHY("shop reloads the restored item");
    /* Save & apply... mit eigenem Eintrag: ueberschreiben + Apply (alle VTs des Eintrags) */
    t_change_vt(vt4 >= 0 ? vt4 : 0);
    hangar_test_click(HX_W_SAVEAPPLY, 0);
    if (t_dlg() != 1 || *(int *)hangar_test_state(25) != t_item("W922 my three")) WHY("save & apply: apply dialog on the same item");
    hangar_test_click(HX_D_CANCEL, 0);
    hangar_test_click(HX_UNDOSAVE, HG_US_WEAPON);
    if (!why[0])
        GT_OK("74bc W922 Edit / Save / Undo last save: Edit on the card of own items only, Save overwrites the same item "
              "(old VTs + added VT - removed VT, origin/added kept, modified set, no second item, status: apply again), "
              "Undo last save once (content and name back, shop reloads), Save & apply on own item");
    else GT_FAIL("74bc W922 Edit / Save / Undo last save", "%s", why);
}

/* ------------------------------------------------------------------ d Schreibgeschuetzte Quellen */
static void w922_readonly(int *pass, int *fail, const char *root)
{
    static char b1[LWJ_MAX_BYTES + 1], b2[LWJ_MAX_BYTES + 1];
    hg_wshop_t *W;
    char why[400] = "", p[1300];
    int kb, kc, en, vt;
    size_t n1, n2;
    hangar_render_off(3, NULL, 1920, 1080, 96, NULL);
    W = t_w();
    kb = t_item("Brawler sets (Juggernaut)");
    kc = t_item(LWJ_COMM_NAME);
    if (kb < 0 || kc < 0) {
        GT_FAIL("74bd W922 read-only sources", "%s", "items missing");
        return;
    }
    if (hg_coll_own(t_it(kb)) || hg_coll_own(t_it(kc))) WHY("mod/included are not own");
    if (!hg_coll_own(t_it(t_item("W922 my three"))) || !hg_coll_own(t_it(t_item("W922 arctic")))) WHY("made/imported are own");
    t_entry_path(root, t_it(kb), lml_payload_name(LML_K_VTCONFIG), p, sizeof p);
    n1 = t_read(p, b1, LWJ_MAX_BYTES);
    {
        lwp_entry e;
        hg_ws_factory(3, 0, &e);
        e.vt = 3;
        if (hg_coll_save_ws(root, t_it(kb), &e, 1, "x") == 0) WHY("mod overwrite refused (core)");
    }
    hangar_test_ws_start(100 + kb);
    t_change_vt(3);
    hangar_rerender(NULL);
    if (!hangar_test_hit(HX_W_SAVE, 0, NULL, &en) || en || !hangar_test_hit(HX_W_SAVENEW, 0, NULL, &en) || !en) WHY("mod: only Save as new");
    if (strncmp(W->name, "Copy of", 7)) WHY("mod: name Copy of");
    strcpy_s(W->name, sizeof W->name, "W922 from mod");
    hangar_test_click(HX_W_SAVENEW, 0);
    hangar_test_click(HX_D_OK, 0);
    n2 = t_read(p, b2, LWJ_MAX_BYTES);
    if (t_item("W922 from mod") < 0 || !n1 || n1 != n2 || memcmp(b1, b2, n1)) WHY("save as new from a mod: new item, mod unchanged");
    /* Pilot und Werk: nur Start */
    for (vt = 0; vt < 2; vt++) {
        hangar_test_ws_start(vt ? 2 : 1);
        t_change_vt(0);
        hangar_rerender(NULL);
        if (!hangar_test_hit(HX_W_SAVE, 0, NULL, &en) || en || W->sref[0]) WHY("%s: Save off", vt ? "pilot" : "factory");
    }
    hg_coll_remove(root, t_it(t_item("W922 from mod")));
    if (!why[0])
        GT_OK("74bd W922 read-only sources: mods/included never own (core refuses), made/imported own, mod/pilot/factory start "
              "offer only Save as new (Copy of ...), the mod file stays byte-identical");
    else GT_FAIL("74bd W922 read-only sources", "%s", why);
}

/* ------------------------------------------------------------------ e Teil-Paket anwenden / teilen / importieren */
static void w922_partial(int *pass, int *fail, const char *root)
{
    static lwj_doc_t d, ws, d2;
    static lcs_doc_t cs;
    static uint8_t before[HG_MAXP][LWPF_SIZE];
    hg_pack_info_t inf;
    const hg_ctx_t *c;
    char why[400] = "", id[LML_ID_MAX], msg[200], tp[1300];
    wchar_t w[1300];
    int k, i, vt, t, np, kind, sel;
    hangar_render_off(1, NULL, 1920, 1080, 96, NULL);
    k = t_item("W922 my three");
    if (k < 0 || hg_coll_load_ws(root, NULL, t_it(k), &d) != 0) {
        GT_FAIL("74be W922 partial pack", "%s", "item missing");
        return;
    }
    c = (const hg_ctx_t *)hangar_test_state(3);
    np = c->np;
    for (i = 0; i < np; i++)
        if (c->p[i].d) memcpy(before[i], c->p[i].d, LWPF_SIZE);
    t_select(k);
    hangar_test_click(HX_C_APPLY, k);
    if (t_dlg() != 1) WHY("apply dialog");
    hangar_test_click(HX_AP_PALL, 0);
    {
        const int *pil = (const int *)hangar_test_state(28);
        for (i = 0; i < np; i++)
            if (c->p[i].d && !pil[i]) WHY("All pilots ticks pilot %d", i);
    }
    hangar_test_click(HX_AP_WSSCOPE, 1);
    hangar_test_click(HX_D_OK, 0);
    hangar_test_click(HX_D_OK, 0);
    c = (const hg_ctx_t *)hangar_test_state(3);
    for (i = 0; i < np && !why[0]; i++) {
        if (!c->p[i].d) continue;
        for (vt = 0; vt < 32; vt++) {
            lwp_entry a[3], b[3];
            int oa[3], ob[3], inp = 0;
            if (!hg_vt_has_sets(vt)) continue;
            hg_sets_read(c->p[i].d, vt, a, oa);
            hg_sets_read(before[i], vt, b, ob);
            for (t = 0; t < d.n; t++)
                if (d.e[t].vt == vt) {
                    inp = 1;
                    if (!oa[d.e[t].type] || !hg_ws_same(&a[d.e[t].type], &d.e[t])) WHY("pilot %d VT %d TYPE %c = pack", i, vt, 'A' + d.e[t].type);
                }
            if (!inp)
                for (t = 0; t < 3; t++)
                    if (oa[t] != ob[t] || (oa[t] && !hg_ws_same(&a[t], &b[t]))) WHY("pilot %d VT %d not in the pack changed", i, vt);
        }
    }
    hangar_test_click(HX_UNDO, 0);
    /* teilen: Pack = genau die Saetze des Eintrags */
    sel = k;
    k = t_item("W922 my three");
    sel = k;
    if (hg_pack_build(root, NULL, (const hg_item_t *)hangar_test_state(8), &sel, 1, "W922 share", "Tester", "", &ws, &cs, &inf) != 0 ||
        ws.n != d.n || lwj_pack_check(&ws) != LWJ_OK)
        WHY("share pack = the item's %d sets (%d)", d.n, ws.n);
    /* importieren: Teil-Datei -> Eintrag mit 3 VTs */
    _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s/w922_part.sbloadout.json", root);
    u8_to_w(tp, w, 1300);
    if (lwj_pack_write(&ws, "0.10", 0, w) != 0 || hg_coll_import(root, w, id, sizeof id, &kind, msg, sizeof msg) != 0 || kind != HG_K_WS)
        WHY("import partial pack (%s)", msg);
    hangar_test_reload();
    k = t_item("W922 share");
    if (k < 0 || t_it(k)->nvts != 3 || t_it(k)->src != HG_SRC_FILE || hg_coll_load_ws(root, NULL, t_it(k), &d2) != 0 || d2.n != d.n)
        WHY("imported item with 3 VTs");
    else hg_coll_remove(root, t_it(k));
    DeleteFileW(w);
    if (!why[0])
        GT_OK("74be W922 partial pack: All pilots in Apply, the 3-VT item applied to every pilot (pack VTs set, every other VT "
              "byte-equal), undo; Share packs = exactly the item's sets; import of the partial file = item with 3 VTs");
    else GT_FAIL("74be W922 partial pack", "%s", why);
}

/* ------------------------------------------------------------------ f Paint shop */
static void w922_paint(int *pass, int *fail, const char *root)
{
    static lcs_doc_t cd, c0;
    hg_paint_t *P;
    char why[400] = "", ref[HG_REF];
    int k, en;
    long long added;
    uint8_t l0;
    hangar_render_off(1, NULL, 1920, 1080, 96, NULL);
    P = (hg_paint_t *)hangar_test_state(20);
    k = t_item("W922 night");
    if (k < 0 || hg_coll_load_cs(root, t_it(k), &c0) != 0) {
        GT_FAIL("74bf W922 Paint shop", "%s", "item missing");
        return;
    }
    strcpy_s(ref, sizeof ref, t_it(k)->ref);
    added = t_it(k)->e.added;
    t_select(k);
    hangar_test_click(HX_C_EDIT, k);
    if (t_tab() != 2 || strcmp(P->sref, ref) || P->skind != HG_K_COL || strcmp(P->name, "W922 night")) WHY("Edit: own scheme in the Paint shop");
    if (!hangar_test_hit(HX_P_SAVE, 0, NULL, &en) || en) WHY("own scheme: Save (off until changed)");
    l0 = c0.s[0].c.p[0].l;
    hangar_test_slider(0, 1, l0 == 77 ? 78 : 77);
    hangar_test_click(HX_P_SAVE, 0);
    k = t_item("W922 night");
    if (k < 0 || strcmp(t_it(k)->ref, ref) || hg_coll_load_cs(root, t_it(k), &cd) != 0 || cd.ns != 1 || cd.nl != 0 ||
        cd.s[0].c.p[0].l == l0 || cd.s[0].pattern != c0.s[0].pattern || t_it(k)->e.added != added || t_it(k)->e.modified <= 0)
        WHY("Save overwrites the scheme (%s)", (char *)hangar_test_state(5));
    if (!hangar_test_hit(HX_UNDOSAVE, HG_US_PAINT, NULL, &en) || !en) WHY("Undo last save in the Paint shop");
    hangar_test_click(HX_UNDOSAVE, HG_US_PAINT);
    k = t_item("W922 night");
    if (k < 0 || hg_coll_load_cs(root, t_it(k), &cd) != 0 || cd.s[0].c.p[0].l != l0 || P->pat[P->pi].p[0].l != l0) WHY("undo: scheme and shop back");
    /* Save as new: Livery */
    strcpy_s(P->name, sizeof P->name, "W922 paint new");
    hangar_test_click(HX_P_SAVENEW, 0);
    if (t_dlg() != 3 || !hangar_test_hit(HX_DT_AS, 0, NULL, NULL) || !hangar_test_hit(HX_DT_AS, 1, NULL, NULL)) WHY("save as new: livery/scheme choice");
    hangar_test_click(HX_DT_AS, 0);
    hangar_test_click(HX_D_OK, 0);
    k = t_item("W922 paint new");
    if (k < 0 || t_it(k)->kind != HG_K_LIV || t_it(k)->src != HG_SRC_MADE || strcmp(P->sref, t_it(k)->ref) || P->skind != HG_K_LIV)
        WHY("new livery = new source");
    hangar_rerender(NULL);
    if (!hangar_test_hit(HX_P_SAVE, 0, NULL, NULL)) WHY("Save on the new livery");
    if (k >= 0) hg_coll_remove(root, t_it(k));
    /* Imported (3 Schemata): Save ersetzt nur das geoeffnete */
    hangar_test_reload();
    k = t_item("W922 arctic");
    if (k >= 0 && hg_coll_load_cs(root, t_it(k), &c0) == 0) {
        hangar_test_click(HX_NAV, 1);
        t_select(k);
        hangar_test_click(HX_C_EDIT, k);
        hangar_test_slider(1, 2, c0.s[0].c.p[1].s == 33 ? 34 : 33);
        if (!hangar_test_click(HX_P_SAVE, 0)) WHY("imported: Save");
        k = t_item("W922 arctic");
        if (k < 0 || hg_coll_load_cs(root, t_it(k), &cd) != 0 || cd.ns != 3 || memcmp(&cd.s[1], &c0.s[1], sizeof cd.s[1]) ||
            memcmp(&cd.s[2], &c0.s[2], sizeof cd.s[2]) || cd.s[0].c.p[1].s == c0.s[0].c.p[1].s)
            WHY("only the opened scheme replaced, the other 2 kept");
        hangar_test_click(HX_UNDOSAVE, HG_US_PAINT);
    } else WHY("imported item");
    /* Mod: nur Start */
    k = t_item_src("Desert Fox", HG_SRC_MOD);
    hangar_test_click(HX_NAV, 1);
    t_select(k);
    hangar_test_click(HX_C_EDIT, k);
    if (P->sref[0] || !hangar_test_hit(HX_P_SAVE, 0, NULL, &en) || en || strcmp(P->name, "Copy of Desert Fox")) WHY("mod: only a start (Copy of)");
    if (!why[0])
        GT_OK("74bf W922 Paint shop: Edit own scheme, Save overwrites (pattern/added kept, modified set), Undo last save, Save as "
              "new with livery/scheme choice -> new source, imported 3-scheme item keeps the other schemes, mod only as start");
    else GT_FAIL("74bf W922 Paint shop", "%s", why);
}

/* ------------------------------------------------------------------ g Farbschalter, Layout */
static void w922_look(int *pass, int *fail)
{
    static const int kD[3] = { 96, 120, 144 };
    char why[400] = "";
    int tab, dd, k, lg;
    char lang0[8];
    RECT r;
    int *look = (int *)hangar_test_state(30);
    hangar_render_off(0, NULL, 1920, 1080, 96, NULL);
    for (tab = 0; tab < 5; tab++) {
        const int want = tab <= 2;
        hangar_test_click(HX_NAV, tab);
        if (hangar_test_hit(HX_LOOK, 0, &r, NULL) != want) WHY("tab %d: color switch %s", tab, want ? "shown" : "hidden");
        else if (want && r.top < 52) WHY("tab %d: switch not in the header", tab);
    }
    hangar_test_click(HX_NAV, 1);
    hangar_test_click(HX_LOOK, 1);
    hangar_test_click(HX_NAV, 3);
    hangar_test_click(HX_NAV, 2);
    if (*look != HG_LOOK_MENU) WHY("choice kept across pages");
    hangar_test_click(HX_LOOK, 0);
    hangar_test_click(HX_NAV, 1);
    k = t_item("W922 night");
    t_select(k);
    hangar_test_click(HX_C_APPLY, k);
    if (hangar_test_hit(HX_LOOK, 0, NULL, NULL)) WHY("apply with colors: no switch (17.12., uses the page choice)");
    hangar_test_click(HX_D_CANCEL, 0);
    k = t_item("W922 my three");
    t_select(k);
    hangar_test_click(HX_C_APPLY, k);
    if (hangar_test_hit(HX_LOOK, 0, NULL, NULL)) WHY("apply weapon sets: no switch");
    hangar_test_click(HX_D_CANCEL, 0);
    /* Werkzeugleisten mit eigenem Eintrag (Save + Save as new + Save & apply + Undo last save) im kleinsten Fenster, EN/DE */
    strcpy_s(lang0, sizeof lang0, sb_lang_code());
    for (lg = 0; lg < 2 && !why[0]; lg++) {
        sb_lang_set(lg ? "de" : "en");
        for (dd = 0; dd < 3 && !why[0]; dd++) {
            char w[80];
            hangar_render_off(1, NULL, MulDiv(1366, kD[dd], 96), MulDiv(768, kD[dd], 96), kD[dd], NULL);
            k = t_item("W922 my three");
            t_select(k);
            hangar_test_click(HX_C_WEDIT, k);
            t_change_vt(0);
            hangar_test_click(HX_W_SAVE, 0); /* danach mit "Undo last save" */
            t_change_vt(1);
            hangar_rerender(NULL);
            _snprintf_s(w, sizeof w, _TRUNCATE, "weapon shop own %s @%d", lg ? "de" : "en", kD[dd]);
            if (!hangar_test_hit(HX_W_SAVE, 0, NULL, NULL) || !hangar_test_hit(HX_UNDOSAVE, HG_US_WEAPON, NULL, NULL) ||
                !t_layout(why, sizeof why, w)) {
                WHY("%s: Save / Undo last save", w);
                break;
            }
            hangar_test_click(HX_NAV, 1);
            k = t_item("W922 night");
            t_select(k);
            hangar_test_click(HX_C_EDIT, k);
            _snprintf_s(w, sizeof w, _TRUNCATE, "paint shop own %s @%d", lg ? "de" : "en", kD[dd]);
            if (!hangar_test_hit(HX_P_SAVE, 0, NULL, NULL) || !t_layout(why, sizeof why, w)) {
                WHY("%s: Save", w);
                break;
            }
            hangar_test_click(HX_NAV, 1);
            _snprintf_s(w, sizeof w, _TRUNCATE, "collection %s @%d", lg ? "de" : "en", kD[dd]);
            if (!t_layout(why, sizeof why, w)) break;
        }
    }
    sb_lang_set(lang0);
    *look = HG_LOOK_MODEL;
    if (!why[0])
        GT_OK("74bg W922 color switch only on Pilots/Collection/Paint shop (in the page, not the header), choice kept across "
              "pages, in Apply with colors only; toolbars with Save/Save as new/Save & apply/Undo fit 1366x768 at 100/125/150 % (EN, DE)");
    else GT_FAIL("74bg W922 color switch / layout", "%s", why);
}

/* ------------------------------------------------------------------ h Nachtrag 2: Rueckfrage, Save-Zustand, Mehrfachauswahl */
int hangar_test_close(void);

static int t_change_any(void) /* irgendeinen VT ausserhalb des Packs aendern; VT oder -1 */
{
    int vt;
    for (vt = 31; vt >= 0; vt--)
        if (!hangar_test_ws_in(vt, 0) && !hangar_test_ws_in(vt, 1) && !hangar_test_ws_in(vt, 2) && t_change_vt(vt)) return vt;
    return -1;
}

static void w922_n2(int *pass, int *fail, const char *root)
{
    hg_wshop_t *W;
    hg_paint_t *P;
    char why[400] = "", ref[HG_REF];
    int k, en, n0, i;
    const int lv0 = g_hg_test_leave;
    g_hg_test_leave = -1; /* echte Rueckfrage (im Hangar gezeichnet) */
    hangar_render_off(1, NULL, 1920, 1080, 96, NULL);
    W = t_w();
    P = (hg_paint_t *)hangar_test_state(20);
    k = t_item("W922 my three");
    if (k < 0) {
        GT_FAIL("74bh W922 N2 unsaved changes / selection", "%s", "item missing");
        g_hg_test_leave = lv0;
        return;
    }
    strcpy_s(ref, sizeof ref, t_it(k)->ref);
    t_select(k);
    hangar_test_click(HX_C_WEDIT, k);
    if (!hangar_test_hit(HX_W_SAVE, 0, NULL, &en) || en) WHY("clean: Save off");
    t_change_any();
    hangar_rerender(NULL);
    if (!hangar_test_hit(HX_W_SAVE, 0, NULL, &en) || !en) WHY("changed: Save on");
    /* Seitenwechsel: Rueckfrage, Cancel bleibt, Discard verwirft und wechselt */
    hangar_test_click(HX_NAV, 1);
    if (t_dlg() != 6 || t_tab() != 3) WHY("leaving the shop asks (dlg %d tab %d)", t_dlg(), t_tab());
    hangar_test_click(HX_D_CANCEL, 0);
    if (t_dlg() != 0 || t_tab() != 3 || !memcmp(W->e, W->base, sizeof W->e)) WHY("Cancel stays with the changes");
    hangar_test_click(HX_NAV, 1);
    hangar_test_click(HX_LV_DISCARD, 0);
    if (t_tab() != 1 || memcmp(W->e, W->base, sizeof W->e)) WHY("Discard drops the changes and goes on");
    /* Start from wechseln: Rueckfrage, Save ueberschreibt den eigenen Eintrag und wechselt dann */
    hangar_test_click(HX_NAV, 3);
    t_change_any();
    hangar_test_click(HX_W_START, 0);
    hangar_test_dd_pick(0); /* Factory equipment */
    if (t_dlg() != 6 || strcmp(W->sref, ref)) WHY("start from: asks first");
    hangar_test_click(HX_D_OK, 0);
    k = t_item("W922 my three");
    if (k < 0 || t_it(k)->e.modified <= 0 || W->sref[0] || t_dlg() != 0) WHY("Save then start from factory (%s)", (char *)hangar_test_state(5));
    if (k >= 0) hg_coll_undo_save(root, t_it(k));
    hangar_test_reload();
    /* fremde Quelle: Save as new... aus der Rueckfrage, danach geht es weiter */
    hangar_test_ws_start(100 + t_item(LWJ_COMM_NAME));
    t_change_any();
    strcpy_s(W->name, sizeof W->name, "W922 from leave");
    hangar_test_click(HX_NAV, 1);
    hangar_test_click(HX_D_OK, 0);
    if (t_dlg() != 3) WHY("Save as new... opens details");
    hangar_test_click(HX_D_OK, 0);
    if (t_item("W922 from leave") < 0 || t_tab() != 1 || t_dlg() != 0) WHY("saved as new, then the page change");
    /* Paint shop: Edit eines anderen Eintrags und Schliessen fragen nach */
    k = t_item("W922 night");
    t_select(k);
    hangar_test_click(HX_C_EDIT, k);
    hangar_test_slider(2, 1, P->pat[P->pi].p[2].l == 50 ? 51 : 50);
    hangar_test_click(HX_NAV, 1);
    if (t_dlg() != 6) WHY("paint: leaving asks");
    hangar_test_click(HX_D_CANCEL, 0);
    hangar_test_click(HX_P_START, 0);
    hangar_test_dd_pick(0); /* Werksfarben */
    if (t_dlg() != 6) WHY("paint: start from asks");
    hangar_test_click(HX_LV_DISCARD, 0);
    if (P->sref[0] || t_dlg() != 0) WHY("paint: discard, then the factory start");
    hangar_test_click(HX_NAV, 1); /* sauber: keine Rueckfrage */
    if (t_tab() != 1) WHY("clean shop: no question");
    t_select(t_item("W922 night"));
    hangar_test_click(HX_C_EDIT, t_item("W922 night"));
    hangar_test_slider(2, 1, 13);
    if (hangar_test_close() || t_dlg() != 6) WHY("close asks");
    hangar_test_click(HX_LV_DISCARD, 0);
    if (!*(int *)hangar_test_state(34)) WHY("close after discard");
    /* Umbenennen: Zeile 2 nennt es (Save aktiv, Name anders) */
    strcpy_s(P->name, sizeof P->name, "W922 night renamed");
    hangar_rerender(NULL);
    if (!hangar_test_hit(HX_P_SAVE, 0, NULL, &en) || !en) WHY("rename: Save on");
    strcpy_s(P->name, sizeof P->name, "W922 night");
    /* Sammlung: Sortierung, Mehrfachauswahl + eine Rueckfrage */
    hangar_test_click(HX_NAV, 1);
    hangar_test_click(HX_C_SORT, 0);
    hangar_test_dd_pick(1); /* Name */
    hangar_rerender(NULL);
    {
        const int *ord = (const int *)hangar_test_state(32);
        const hg_item_t *it = (const hg_item_t *)hangar_test_state(8);
        const int ni = *(int *)hangar_test_state(7);
        if (*(int *)hangar_test_state(33) != 1) WHY("sort by name");
        for (i = 1; i < ni; i++)
            if (_stricmp(it[ord[i - 1]].e.name, it[ord[i]].e.name) > 0) WHY("cards in name order");
    }
    hangar_test_click(HX_C_SORT, 0);
    hangar_test_dd_pick(0);
    { /* W930 (#272): "Included with Steelbound" - kein Haken, kein Entfernen (Detail, Auswahl, Kern) */
        int ki;
        strcpy_s((char *)hangar_test_state(17), 128, LWJ_COMM_NAME); /* nur diese Karte sichtbar (gezeichnet) */
        hangar_rerender(NULL);
        ki = t_item(LWJ_COMM_NAME);
        if (ki < 0 || t_it(ki)->src != HG_SRC_INCL || !hangar_test_hit(HX_C_ITEM, ki, NULL, NULL)) {
            WHY("W930: Included card missing (%d)", ki);
        } else {
            t_select(ki);
            if (hangar_test_hit(HX_C_SEL, ki, NULL, NULL) || hangar_test_click(HX_C_SEL, ki)) WHY("W930: Included can be ticked");
            if (hangar_test_hit(HX_C_RMSEL, 0, NULL, NULL)) WHY("W930: Remove selected offered for Included");
            if (hangar_test_hit(HX_C_REMOVE, -999, NULL, NULL)) WHY("W930: Remove offered in the Included detail");
            if (hg_coll_removable(t_it(ki)) || hg_coll_remove(root, t_it(ki)) != -1) WHY("W930: core removes Included");
            hangar_rerender(NULL);
            if (t_item(LWJ_COMM_NAME) < 0) WHY("W930: Included gone");
        }
        ((char *)hangar_test_state(17))[0] = 0;
        hangar_rerender(NULL);
    }
    n0 = *(int *)hangar_test_state(7);
    strcpy_s((char *)hangar_test_state(17), 128, "W922"); /* Suche: nur die eigenen Testeintraege sichtbar */
    hangar_rerender(NULL);
    hangar_test_click(HX_C_SEL, t_item("W922 from leave"));
    hangar_test_click(HX_C_SEL, t_item("W922 arctic"));
    if (!hangar_test_hit(HX_C_RMSEL, 0, NULL, &en) || !en) WHY("Remove selected offered");
    hangar_test_click(HX_C_RMSEL, 0);
    if (*(int *)hangar_test_state(7) != n0 - 2 || t_item("W922 from leave") >= 0 || t_item("W922 arctic") >= 0)
        WHY("2 items removed with one question (%d -> %d)", n0, *(int *)hangar_test_state(7));
    if (hangar_test_hit(HX_C_RMSEL, 0, NULL, NULL)) WHY("selection cleared");
    ((char *)hangar_test_state(17))[0] = 0;
    g_hg_test_leave = lv0;
    if (!why[0])
        GT_OK("74bh W922 N2: Save off until something changed and off for foreign sources, unsaved changes ask on page change "
              "/ start from / close in both shops (Cancel stays, Discard drops, Save overwrites, Save as new... "
              "continues after saving), rename enables Save, collection sort by name, remove 2 selected items with one question; "
              "W930: Included has no tick and no Remove (detail, selection, core)");
    else GT_FAIL("74bh W922 N2 unsaved changes / selection", "%s", why);
}

/* eigene Farb-Eintraege fuer die Faelle: Schema (Made in Hangar) und importiertes Paket mit 3 Schemata */
static int t_seed(const char *root)
{
    static lcs_doc_t cd;
    char id[LML_ID_MAX], tp[1300], msg[200];
    wchar_t w[1300];
    int i, k, kind;
    memset(&cd, 0, sizeof cd);
    strcpy_s(cd.name, sizeof cd.name, "W922 night");
    cd.ns = 1;
    for (i = 0; i < 3; i++) {
        lcs_scheme *sc = &cd.s[i];
        _snprintf_s(sc->name, sizeof sc->name, _TRUNCATE, "W922 scheme %d", i + 1);
        sc->vt = i == 0 ? LCS_ANY : i * 7;
        sc->pattern = i;
        for (k = 0; k < LCS_NPART; k++) {
            sc->c.p[k].h = (uint8_t)((60 + k * 3 + i * 10) % 101);
            sc->c.p[k].l = (uint8_t)(20 + i * 20);
            sc->c.p[k].s = (uint8_t)(25 + k);
        }
    }
    strcpy_s(cd.s[0].name, sizeof cd.s[0].name, "W922 night");
    if (hg_coll_add_cs(root, &cd, HG_SRC_MADE, "Synthetic test scheme.", "", id, sizeof id) != 0) return 0;
    cd.ns = 3;
    strcpy_s(cd.name, sizeof cd.name, "W922 arctic");
    strcpy_s(cd.author, sizeof cd.author, "Friend");
    _snprintf_s(tp, sizeof tp, _TRUNCATE, "%s/w922_arctic.sbcolors.json", root);
    u8_to_w(tp, w, 1300);
    if (lcs_write_file(w, &cd) != 0) return 0;
    k = hg_coll_import(root, w, id, sizeof id, &kind, msg, sizeof msg);
    DeleteFileW(w);
    if (k != 0) return 0;
    return 1;
}

/* ------------------------------------------------------------------ Einstieg (aus w897_gui_selftest, Umgebung steht) */
void w922_gui_selftest(int *pass, int *fail)
{
    char root[1100];
    if (mlib_root(root, sizeof root) != 0 || !t_seed(root)) {
        GT_FAIL("74ba W922 environment", "%s", "mods root / test items");
        return;
    }
    w922_lib(pass, fail, root);
    w922_mine(pass, fail, root);
    w922_edit(pass, fail, root);
    w922_readonly(pass, fail, root);
    w922_partial(pass, fail, root);
    w922_paint(pass, fail, root);
    w922_n2(pass, fail, root); /* Nachtrag 2 */
    w922_look(pass, fail);
    hangar_close();
}

/* ------------------------------------------------------------------ Bilder (typische Ablaeufe fuer das Review)
 * loc_w897_x922a  Weapon shop: Community-Standard als Start, 3 VTs geaendert ("3 VT(s) with your changes ...")
 * loc_w897_x922b  ... Save as new... (Dialog)
 * loc_w897_x922c  Collection: neuer eigener Eintrag mit "Edit" auf der Karte
 * loc_w897_x922d  Weapon shop: eigener Eintrag (Edit) - VT dazu, VT entfernen -> Save / Save as new / Undo
 * loc_w897_x922e  ... nach Save: Statuszeile, "Undo last save"
 * loc_w897_x922f  ... Save & apply...: Apply-Dialog, "All pilots"
 * loc_w897_x922g  Paint shop: eigenes Schema (Edit) - Save / Save as new, Farbschalter in der Seite
 * loc_w897_x922h  Paint shop: Save as new... (Livery oder Schema)
 * loc_w897_x922i  Pilots: Farbschalter in der Seite, Kopfzeile ohne
 * loc_w897_x922j  N2: Rueckfrage "Discard unsaved changes" beim Seitenwechsel
 * loc_w897_x922k  N2: Collection mit Mehrfachauswahl (Remove selected...) und Sortierung */
void w922_shot_steps(const char *st)
{
    char root[1100];
    hg_wshop_t *W = t_w();
    hg_paint_t *P = (hg_paint_t *)hangar_test_state(20);
    const char *x = strstr(st, "x922");
    int k, vt, n;
    if (!x || mlib_root(root, sizeof root) != 0) return;
    /* Eintraege aus der vorigen Bildgroesse weg (jede Groesse zeigt denselben Ablauf) */
    while ((k = t_item("My sniper tweaks")) >= 0) {
        hg_coll_remove(root, t_it(k));
        hangar_test_reload();
    }
    if (x[4] == 'i') {
        hangar_test_click(HX_NAV, 0);
        return;
    }
    if (x[4] == 'k') { /* N2: Mehrfachauswahl + Sortierung */
        hangar_test_click(HX_NAV, 1);
        hangar_test_click(HX_C_SORT, 0);
        hangar_test_dd_pick(2); /* Last changed */
        hangar_test_click(HX_C_SEL, t_item("Night ops"));
        hangar_test_click(HX_C_SEL, t_item("BRAVO \xC2\xB7 my sniper sets"));
        return;
    }
    if (x[4] == 'g' || x[4] == 'h') {
        hangar_test_click(HX_NAV, 1);
        k = t_item("Night ops");
        t_select(k);
        hangar_test_click(HX_C_EDIT, k);
        hangar_test_slider(0, 1, 30);
        hangar_test_slider(3, 1, 26);
        hangar_test_click(HX_P_ROW, 3);
        if (x[4] == 'h') {
            strcpy_s(P->name, sizeof P->name, "Night ops (dark legs)");
            hangar_test_click(HX_P_SAVENEW, 0);
        }
        return;
    }
    /* Weapon shop: Community-Standard -> 3 VTs */
    hangar_test_click(HX_NAV, 3);
    k = t_item(LWJ_COMM_NAME);
    if (k < 0) return;
    hangar_test_ws_start(100 + k);
    for (n = 0, vt = 0; vt < 32 && n < 3; vt++)
        if (W->bsrc[vt][0] && t_change_vt(vt)) n++;
    hangar_test_click(HX_W_TYPE, 0);
    strcpy_s(W->name, sizeof W->name, "My sniper tweaks");
    if (x[4] == 'a') return;
    if (x[4] == 'j') { /* N2: Seitenwechsel mit ungespeicherten Aenderungen -> Rueckfrage */
        g_hg_test_leave = -1;
        hangar_test_click(HX_NAV, 1);
        return;
    }
    hangar_test_click(HX_W_SAVENEW, 0);
    if (x[4] == 'b') return;
    hangar_test_click(HX_D_OK, 0);
    hangar_test_click(HX_NAV, 1);
    k = t_item("My sniper tweaks");
    t_select(k);
    if (x[4] == 'c') return;
    hangar_test_click(HX_C_CEDIT, k);
    for (vt = 31; vt >= 0 && !t_change_vt(vt); vt--) { /* ein weiterer VT */
    }
    for (vt = 0; vt < 32 && !(hangar_test_ws_in(vt, 0) && W->bin[vt][0]); vt++) {
    }
    if (vt < 32) {
        hangar_test_click(HX_W_VT, vt);
        hangar_test_click(HX_W_RESETVT, 0); /* einen VT aus dem Eintrag nehmen */
    }
    if (x[4] == 'd') return;
    if (x[4] == 'e') {
        hangar_test_click(HX_W_SAVE, 0);
        return;
    }
    hangar_test_click(HX_W_SAVEAPPLY, 0);
    hangar_test_click(HX_AP_PALL, 0);
}
