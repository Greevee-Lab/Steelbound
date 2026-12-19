/* launcher_gui_test_w936.c - W936 HANGAR-INSIGNIA-UX: Selbsttest (Faelle 74bs-74bt)
 *  74bs Insignia-Seite buendig und strukturiert (Nutzer 18.12.): Speichern-Leiste in der Reihenfolge der Shops (Hauptknopf
 *       "Save to slot NN" ganz rechts, "Save to another slot..." daneben, Undo/Revert davor bzw. darunter), Werkzeug-Karten mit
 *       gleich breiten Zellen und buendigen Kanten, Pack-Leiste ueber dem Platz-Raster ("Export selected as pack..." aus ohne
 *       Auswahl, Tooltip sagt warum; Zaehler/Statuszeile), Hilfe nennt die Packs - EN/DE, 100/125/150 %, kleinster Bildschirm.
 *  74bt alle Hangar-Seiten: kein Bedienelement unter einer Tooltip-Flaeche (hangar_test_tip_covered = 0), Treffer ueberlappen
 *       sich nicht und liegen im Fenster - EN/DE, 100/125/150 %.
 * Laeuft in der W897-Umgebung (Piloten, Sammlung); die Insignia-Seite nutzt im Bild-/Testmodus nur Beispielplaetze. */
#include "launcher_gui_int.h"
#include "launcher_gui_hangar_hx.h"
#include "launcher_gui_insig.h"

int hangar_render_off(int tab, const char *ref, int w, int h, int dpi, const char *png);
int hangar_rerender(const char *png);
int hangar_test_click(int id, int arg);
int hangar_test_hit(int id, int arg, RECT *r, int *en);
int hangar_test_nhit(void);
const RECT *hangar_test_hitr(int i, int *id);
const char *hangar_test_hit_tip(int id, int arg);
int hangar_test_tip_covered(int *first);
int hangar_test_reveal(int id, int arg);
void hangar_close(void);
extern const char *g_ins_last_status;

#define WHY(...)                                                                \
    do {                                                                        \
        if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, __VA_ARGS__);     \
    } while (0)

enum { T_TAB_N = 6, T_TAB_INSIG = 5 }; /* TAB_* in launcher_gui_hangar.c */
static const int kD[3] = { 96, 120, 144 };

/* Treffer innerhalb des Fensters, nur verschachtelt ueberdeckt (wie t_layout in W922/W925) */
static int t_layout(char *why, size_t cap, const char *what, int W, int Hh)
{
    const int n = hangar_test_nhit();
    int i, k;
    for (i = 0; i < n; i++) {
        int id, id2;
        const RECT *a = hangar_test_hitr(i, &id);
        if (id == HX_BLOCK || id == HX_DD_CLOSE || id == HX_TIP || id == HX_SCROLLBAR) continue;
        if (a->left < 0 || a->top < 0 || a->right > W || a->bottom > Hh || a->right <= a->left || a->bottom <= a->top) {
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

static int t_r(int id, int arg, RECT *r, int *en)
{
    int e = 0;
    const int ok = hangar_test_hit(id, arg, r, &e);
    if (en) *en = e;
    return ok;
}

/* wie t_r, vorher ins Bild rollen (kleine Fenster: die Werkzeugspalte rollt; x aendert sich dabei nicht) */
static int t_rv(int id, int arg, RECT *r, int *en)
{
    hangar_test_reveal(id, arg);
    return t_r(id, arg, r, en);
}

/* Fenstergroessen: logisch 1366 x 768 (wie W925) und der echte kleinste Bildschirm 1366 x 728 Pixel (Taskleiste) */
static void t_size(int sz, int dd, int *W, int *Hh)
{
    *W = sz ? 1366 : MulDiv(1366, kD[dd], 96);
    *Hh = sz ? 728 : MulDiv(768, kD[dd], 96);
}

/* ------------------------------------------------------------------ 74bs Insignia-Seite */
static void w936_insig(int *pass, int *fail)
{
    char why[500] = "", lang0[8], w[96];
    wchar_t hdd0[1024];
    int lg, dd, sz;
    wcscpy_s(hdd0, 1024, g_ins_test_hdd);
    g_ins_test_hdd[0] = 0; /* Beispielplaetze (Bildmodus), nie echte Spielstaende */
    strcpy_s(lang0, sizeof lang0, sb_lang_code());
    for (lg = 0; lg < 2 && !why[0]; lg++) {
        sb_lang_set(lg ? "de" : "en");
        for (sz = 0; sz < 2 && !why[0]; sz++)
            for (dd = 0; dd < 3 && !why[0]; dd++) {
                RECT sv, sa, rv, un, ex, im, all, none, t0, tg, ix, ie, s0, rc, cp;
                int W, Hh, en = 0, k, nc, fid = -1, wmin = 1 << 30, wmax = 0;
                const char *tip;
                t_size(sz, dd, &W, &Hh);
                hangar_render_off(T_TAB_INSIG, NULL, W, Hh, kD[dd], NULL);
                insig_test_reset(); /* frischer Seitenzustand (Beispielplaetze 0-3, 7 beschaedigt, nichts gewaehlt) */
                hangar_rerender(NULL);
                _snprintf_s(w, sizeof w, _TRUNCATE, "insignia %s %dx%d @%d", lg ? "de" : "en", W, Hh, kD[dd]);
                if (insig_test_state(10, 0) != 1) WHY("%s: demo slots", w);
                /* Speichern-Leiste: Save ganz rechts, Save to another slot links daneben (gleiche Zeile), Undo links von Revert;
                 * in einer Zeile mit Save stehen Undo/Revert links vom Auswahlfeld, sonst darunter */
                if (!why[0] && (!t_r(HX_I_CMD, IDI_SAVE, &sv, NULL) || !t_r(HX_I_SAVEAS, 0, &sa, NULL) || !t_r(HX_I_REVERT, 0, &rv, NULL) ||
                                !t_r(HX_I_SLOTUNDO, 0, &un, NULL)))
                    WHY("%s: save bar incomplete", w);
                if (!why[0] && (sa.right > sv.left || sa.top != sv.top || un.right > rv.left || un.top != rv.top))
                    WHY("%s: save bar order", w);
                if (!why[0] && (rv.top == sv.top ? rv.right > sa.left : rv.top <= sv.bottom)) WHY("%s: undo/revert position", w);
                if (!why[0] && (sv.right < W - MulDiv(80, kD[dd], 96))) WHY("%s: save not at the right edge", w);
                /* Pack-Leiste ueber dem Raster */
                if (!why[0] && (!t_r(HX_I_PEXPORT, 0, &ex, NULL) || !t_r(HX_I_PIMPORT, 0, &im, NULL) || !t_r(HX_I_MARKALL, 1, &all, NULL) ||
                                !t_r(HX_I_MARKALL, 0, &none, NULL)))
                    WHY("%s: pack bar incomplete", w);
                /* Platz 0 kann bei sehr wenig Hoehe erst nach dem Rollen sichtbar sein (Leiste und Raster scrollen gemeinsam) */
                if (!why[0] && t_r(HX_I_SLOT, 0, &s0, NULL) && (ex.bottom > s0.top || im.bottom > s0.top)) WHY("%s: pack bar above the slot grid", w);
                if (!why[0] && (all.bottom > ex.top || none.left < all.right || (ex.top != im.top && ex.left != im.left)))
                    WHY("%s: pack bar layout", w);
                t_r(HX_I_MARKALL, 0, NULL, &en);
                if (!why[0] && en) WHY("%s: None must be off without selection", w);
                hangar_test_click(HX_I_MARKALL, 1);
                if (!why[0] && insig_test_state(4, 0) != 4) WHY("%s: all = saved, undamaged slots (%d)", w, insig_test_state(4, 0));
                hangar_test_click(HX_I_MARKALL, 0);
                tip = hangar_test_hit_tip(HX_I_PEXPORT, 0);
                t_r(HX_I_PEXPORT, 0, NULL, &en);
                if (!why[0] && (en || insig_test_state(4, 0) != 0 || !tip || strcmp(tip, LT("gui.ins_pexport_none"))))
                    WHY("%s: export without selection must be off with the reason as tooltip", w);
                if (!why[0] && (!g_ins_last_status || strcmp(g_ins_last_status, LT("gui.ins_st_marked0")))) WHY("%s: status none", w);
                hangar_test_reveal(HX_I_MARK, 2); /* 150 %: Leiste und Raster rollen gemeinsam */
                hangar_test_click(HX_I_MARK, 2);
                t_r(HX_I_PEXPORT, 0, NULL, &en);
                if (!why[0] && (!en || insig_test_state(4, 0) != 1 || !g_ins_last_status || !strchr(g_ins_last_status, '1')))
                    WHY("%s: tick enables export + status", w);
                /* Werkzeug-Karten: Zellen gleich breit, linke/rechte Kante buendig mit der Bild-Karte */
                if (!why[0] && (!t_rv(HX_I_CMD, IDI_IMPORT, &ix, NULL) || !t_rv(HX_I_CMD, IDI_EXPORT, &ie, NULL) ||
                                !t_rv(HX_I_CMD, IDI_TOOL0, &t0, NULL) || !t_rv(HX_I_CMD, IDI_GRID, &tg, NULL)))
                    WHY("%s: tools incomplete", w);
                if (!why[0] && (abs(t0.left - ix.left) > 1 || abs(tg.right - ie.right) > 1))
                    WHY("%s: tool grid not flush (%d/%d, %d/%d)", w, t0.left, ix.left, tg.right, ie.right);
                for (k = 0; k < 7 && !why[0]; k++) {
                    RECT r;
                    if (t_rv(HX_I_CMD, IDI_TOOL0 + k, &r, NULL)) wmin = min(wmin, r.right - r.left), wmax = max(wmax, r.right - r.left);
                }
                if (!why[0] && wmax - wmin > 4) WHY("%s: tool cells differ in width (%d..%d)", w, wmin, wmax);
                if (!why[0] && (!t_rv(HX_I_CMD, IDI_UNDO, &rc, NULL) || abs(rc.left - ix.left) > 1)) WHY("%s: edit row not flush", w);
                if (!why[0] && (!t_rv(HX_I_COPY, 0, &cp, NULL) || abs(cp.left - ix.left) > 1)) WHY("%s: slot card not flush", w);
                /* Ueberlappung, Fenster, Tooltip-Flaechen */
                if (!why[0]) t_layout(why, sizeof why, w, W, Hh);
                nc = hangar_test_tip_covered(&fid);
                if (!why[0] && nc) WHY("%s: %d control(s) under a tooltip area (first id %d)", w, nc, fid);
                /* Hilfe nennt die Insignia-Packs und passt ins Fenster */
                if (!why[0]) {
                    RECT ok;
                    hangar_test_click(HX_HELP, 0);
                    if (!t_r(HX_D_OK, 0, &ok, NULL) || ok.bottom > Hh) WHY("%s: help does not fit", w);
                    /* kleinster Fall (1366 x 728 Pixel bei 150 %): Text rollt im Dialog statt ueber den Rahmen (SR_DLG = 5) */
                    if (!why[0] && sz && dd == 2 && !t_r(HX_SCROLLBAR, 5, NULL, NULL)) WHY("%s: help text must scroll", w);
                    hangar_test_click(HX_D_OK, 0);
                }
            }
        if (!why[0] && !strstr(LT("gui.hg_help_insig"), LT("gui.ins_pexport"))) WHY("help text does not name %s", LT("gui.ins_pexport"));
    }
    sb_lang_set(lang0);
    insig_test_reset();
    wcscpy_s(g_ins_test_hdd, 1024, hdd0);
    if (!why[0])
        GT_OK("74bs W936 Insignia page: save bar like the shops (Save to slot right, Save to another slot next to it, Undo/Revert "
              "before/below), tool cards with equal cells flush left/right, pack bar above the slots (export off without "
              "selection with reason, counter, status), help names packs and scrolls on small screens; EN/DE 100/125/150 %, 1366x768 and 1366x728 px");
    else GT_FAIL("74bs W936 Insignia page", "%s", why);
}

/* ------------------------------------------------------------------ 74bt alle Hangar-Seiten */
static void w936_tabs(int *pass, int *fail)
{
    char why[500] = "", lang0[8], w[96];
    wchar_t hdd0[1024];
    int lg, dd, sz, tab;
    wcscpy_s(hdd0, 1024, g_ins_test_hdd);
    g_ins_test_hdd[0] = 0;
    strcpy_s(lang0, sizeof lang0, sb_lang_code());
    for (lg = 0; lg < 2 && !why[0]; lg++) {
        sb_lang_set(lg ? "de" : "en");
        for (sz = 0; sz < 2 && !why[0]; sz++)
            for (dd = 0; dd < 3 && !why[0]; dd++)
                for (tab = 0; tab < T_TAB_N && !why[0]; tab++) {
                    int W, Hh, nc, fid = -1;
                    t_size(sz, dd, &W, &Hh);
                    hangar_render_off(tab, NULL, W, Hh, kD[dd], NULL);
                    _snprintf_s(w, sizeof w, _TRUNCATE, "tab %d %s %dx%d @%d", tab, lg ? "de" : "en", W, Hh, kD[dd]);
                    nc = hangar_test_tip_covered(&fid);
                    if (nc) WHY("%s: %d control(s) under a tooltip area (first id %d)", w, nc, fid);
                    if (!why[0] && !sz) t_layout(why, sizeof why, w, W, Hh); /* Ueberlappung: Groesse wie W925 */
                }
    }
    sb_lang_set(lang0);
    insig_test_reset();
    wcscpy_s(g_ins_test_hdd, 1024, hdd0);
    if (!why[0])
        GT_OK("74bt W936 all Hangar pages: no control under a tooltip area, no overlapping hits; EN/DE 100/125/150 %");
    else GT_FAIL("74bt W936 all Hangar pages", "%s", why);
}

/* ------------------------------------------------------------------ Einstieg (aus w897_gui_selftest, Umgebung steht) */
void w936_gui_selftest(int *pass, int *fail)
{
    w936_insig(pass, fail);
    w936_tabs(pass, fail);
    hangar_close();
}
