/* launcher_gui_modlib_test.inc - Testzugriffe Mods > Library (mlib_test_*).
 * W939 V9: mechanisch aus launcher_gui_modlib.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_gui_modlib.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* Selbsttest (W894): VT-Paket ueber den bisherigen Weg anwenden (Karte, Auswahl-Dialog) - "Use in Hangar..." wendet seit
 * W897 2c nichts mehr direkt an */
void mlib_test_vt_apply(const char *id)
{
    show_page(P_TOOLS);
    ml_vt_apply(id);
}
/* ------------------------------------------------------------------ Selbsttest-Haken */
int mlib_test_rows(void)
{
    return M.nvis;
}

/* Zeile i der sichtbaren Liste: Art, Quelle (0 lokal, 1 GameBanana, 2 Ordner), in use, update; 0 = ok */
int mlib_test_row(int i, int *kind, int *src, int *in_use, int *update, char *id, size_t cap, char *prof, size_t pcap)
{
    const ml_row_t *r;
    if (i < 0 || i >= M.nvis) return 1;
    r = &M.r[M.vis[i]];
    *kind = r->kind;
    *src = r->src;
    *in_use = r->in_use;
    *update = r->update;
    if (id) strcpy_s(id, cap, r->kind == LGB_KIND_PACK ? r->pack_file : r->id);
    if (prof) strcpy_s(prof, pcap, r->profile);
    return 0;
}

int mlib_test_find(int kind, const char *id) /* Index in der sichtbaren Liste, -1 = fehlt */
{
    int i;
    for (i = 0; i < M.nvis; i++) {
        const ml_row_t *r = &M.r[M.vis[i]];
        if (r->kind == kind && strcmp(r->kind == LGB_KIND_PACK ? r->pack_file : r->id, id) == 0) return i;
    }
    return -1;
}

void mlib_test_select(int i)
{
    M.sel = i >= 0 && i < M.nvis ? M.vis[i] : -1;
    ml_labels(); /* wie bei LBN_SELCHANGE */
    if (ctl(ID_ML_LIST)) ListBox_SetCurSel(ctl(ID_ML_LIST), i);
    ui_refresh_visibility();
}

void mlib_test_filter(int kind)
{
    M.filter = kind;
    ml_filter_fill();
    mlib_refresh();
}

int mlib_test_filter_n(void) /* N2: sichtbare Segmente der Art-Leiste */
{
    int i, n = 0;
    for (i = 0; i < MODS_SEG_N; i++) n += mlib_visible(MODS_SEG_ID(ID_ML_SEG0, i), P_MODS) == 1;
    return n;
}
