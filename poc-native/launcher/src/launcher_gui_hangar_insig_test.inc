/* launcher_gui_hangar_insig_test.inc - Testzugriffe Hangar-Seite Insignia (insig_test_*).
 * W939 V9: mechanisch aus launcher_gui_hangar_insig.inc verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_gui_hangar_insig.inc). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

int hangar_test_reveal(int id, int arg); /* W936 */
/* Selbsttest-Zugriff (launcher_gui_test_insig.c, launcher_gui_insig.h) */
HWND insig_test_open(HWND owner)
{
    HWND w;
    (void)owner;
    if (H.w) hangar_close();
    w = hangar_test_window(TAB_INSIG);
    if (!w) return NULL;
    if (I.init) ins_state_reset();
    ins_ensure();
    hg_render();
    return w;
}
void insig_test_close(void)
{
    hangar_close();
}
void insig_test_reset(void) /* W936: Seitenzustand verwerfen (naechstes Zeichnen liest die Plaetze neu) */
{
    if (I.init) ins_state_reset();
}
insig_t *insig_test_cur(void) { return &I.ed.cur; }
int insig_test_import_on(void) { return I.ed.imp_on; }
void insig_test_cmd(int id) { ins_cmd(id); }
void insig_test_mouse(int tool, int x0, int y0, int x1, int y1, int col)
{ /* Werkzeugweg wie mit der Maus (Mitte der Zellen, ueber die Trefferliste der Seite) */
    int side, ax, ay, bx, by;
    hg_render();
    side = I.cv.right - I.cv.left;
    if (side <= 0) return;
    ax = I.cv.left + x0 * side / INSIG_W + side / INSIG_W / 2;
    ay = I.cv.top + y0 * side / INSIG_H + side / INSIG_H / 2;
    bx = I.cv.left + x1 * side / INSIG_W + side / INSIG_W / 2;
    by = I.cv.top + y1 * side / INSIG_H + side / INSIG_H / 2;
    hangar_test_click(HX_I_PAL, col);
    hangar_test_click(HX_I_CMD, IDI_TOOL0 + tool);
    if (H.w) { /* echter Weg ueber die Fensternachrichten (Fenster ausserhalb des Bildschirms, ohne Aktivieren) */
        SendMessageW(H.w, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(ax, ay));
        SendMessageW(H.w, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(bx, by));
        SendMessageW(H.w, WM_LBUTTONUP, 0, MAKELPARAM(bx, by));
    } else {
        ins_mouse(WM_LBUTTONDOWN, ax, ay);
        ins_mouse(WM_MOUSEMOVE, bx, by);
        ins_mouse(WM_LBUTTONUP, bx, by);
    }
}
int insig_test_slot(int s)
{
    hangar_test_click(HX_I_SLOT, s);
    return I.slot;
}
/* Auswahlliste id/arg oeffnen (Klick) und den Eintrag mit Wert val waehlen. 1 = gewaehlt */
int insig_test_dd(int id, int arg, int val)
{
    int k;
    hangar_test_reveal(id, arg); /* W936: Platz-Karte liegt unten in der rollbaren Werkzeugspalte */
    if (!hangar_test_click(id, arg) || !H.dd_open) return 0;
    for (k = 0; k < H.dd_n; k++)
        if (H.dd_en[k] == val) {
            dd_pick(k);
            hg_render();
            return 1;
        }
    H.dd_open = 0;
    return 0;
}
int insig_test_saveas(int s)
{
    return insig_test_dd(HX_I_SAVEAS, 0, s + 1) ? I.slot : -1;
}
int insig_test_dirty(void) { return I.ed.dirty; }
const insig_imp_info_t *insig_test_import_info(void) { return &I.ed.imp_info; } /* W560 */
void insig_test_import_set(int mode, int contrast, int bright)
{ /* W560: Regler wie per Klick (Modus, Auswahl) */
    ins_click(HX_I_IMPMODE, mode >= 0 && mode < 3 ? mode : 0);
    I.ed.imp_con = contrast;
    ins_dd_pick(HX_I_IMPSL, 1, bright + 100);
}
/* W928: weitere Zugriffe fuer die neuen Faelle */
int insig_test_state(int what, int arg)
{
    switch (what) {
    case 0: return I.slot;
    case 1: return arg >= 0 && arg < INSIG_SLOTS ? I.present[arg] : -1;
    case 2: return arg >= 0 && arg < INSIG_SLOTS ? I.bad[arg] : -1;
    case 3: return I.nstep;
    case 4: return ins_marked();
    case 5: return H.dlg == DLG_IEXPORT ? 1 : H.dlg == DLG_IIMPORT ? 2 : H.dlg == DLG_LEAVE ? 3 : H.dlg;
    case 6: return I.pk ? I.pk->n : -1;
    case 7: return I.pk_mode;
    case 8: return H.tab;
    case 9: return arg >= 0 && arg < IPK_MAX ? I.pk_sel[arg] : -1;
    case 10: return I.demo;
    }
    return -1;
}
void insig_test_pk_slot(int i, int s)
{
    if (i >= 0 && i < IPK_MAX) I.pk_slot[i] = s;
}
void insig_test_px(const char *name, const char *author, const char *desc)
{
    if (name) strcpy_s(I.px_name, sizeof I.px_name, name);
    if (author) strcpy_s(I.px_author, sizeof I.px_author, author);
    if (desc) strcpy_s(I.px_desc, sizeof I.px_desc, desc);
    if (H.w && H.dlg == DLG_IEXPORT) {
        wchar_t w[1100];
        H.in_edit_sync = 1;
        u8_to_w(I.px_name, w, 1100);
        SetWindowTextW(H.ed_iname, w);
        u8_to_w(I.px_author, w, 1100);
        SetWindowTextW(H.ed_iauth, w);
        u8_to_w(I.px_desc, w, 1100);
        SetWindowTextW(H.ed_idesc, w);
        H.in_edit_sync = 0;
    }
}
int insig_test_click(int id, int arg) /* W936: vorher ins Bild rollen (Karten der rechten Spalte, Raster) wie ein Nutzer */
{
    hangar_test_reveal(id, arg);
    return hangar_test_click(id, arg);
}
int insig_test_rescan(void) /* Plaetze neu lesen und neu zeichnen (Trefferliste aktuell) */
{
    ins_rescan();
    hg_render();
    return 0;
}
