/* launcher_gui_gbanana_test.inc - Testzugriffe Mods > Browse (gbc_test_*).
 * W939 V9: mechanisch aus launcher_gui_gbanana.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_gui_gbanana.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* ------------------------------------------------------------------ */
/* Selbsttest-Haken                                                    */
/* ------------------------------------------------------------------ */
int gbc_test_busy(void) /* W894 Nachtrag 1: Liste/Details laden noch (Hintergrund-Auftrag) */
{
    return G.list_busy || G.det_busy;
}

int gbc_test_mod(int i, int *id, int *likes, int *views) /* W894 N2: Zeile i der Liste; 1 = vorhanden */
{
    if (i < 0 || i >= G.list.n) return 0;
    *id = G.list.mods[i].id;
    *likes = G.list.mods[i].likes;
    *views = G.list.mods[i].views;
    return 1;
}

int gbc_test_sort(void) /* W894 N2 */
{
    return G.sort;
}

void gbc_test_transport(lgb_transport_fn fn, void *ctx)
{
    g_gbc_tr = fn;
    g_gbc_tctx = ctx;
}

void gbc_test_reset(void)
{
    G.kind = LGB_KIND_ALL; /* W892; W894: Standard All */
    gbc_reset_game();
    G.game = -1;
    G.sort = 0;
    G.search[0] = '\0';
    G.installing = 0;
    G.upd_busy = 0;
    lgb_cache_clear();
}

int gbc_test_kind(int *nocat, int *gid) /* W892: Art, keine Eintraege der Art, Spiel-ID */
{
    *nocat = G.nocat;
    *gid = G.gs.id;
    return G.kind;
}

int gbc_test_state(int *gs, int *nlist, int *sel, int *nf, int *installing)
{
    *gs = G.opened ? G.gs.state : -1;
    *nlist = G.list.n;
    *sel = G.sel;
    *nf = G.nf;
    *installing = G.installing;
    return G.list_err;
}

void gbc_test_select(int row)
{
    if (ctl(ID_GB_LIST)) {
        ListBox_SetCurSel(ctl(ID_GB_LIST), row);
    }
    G.sel = row;
    gbc_detail_start();
    gbc_install_label();
}

int gbc_test_rowfmt(int row)
{
    return row >= 0 && row < LGB_PERPAGE ? G.rowfmt[row] : -2;
}

int gbc_test_update_known(int mod)
{
    return gbc_update_for_mod(mod);
}

/* Fortschritt fuer Belege (ohne echten Download) */
void gbc_test_progress(int on, long long done, long long total)
{
    G.installing = on;
    G.inst_mod = on && G.sel >= 0 && G.sel < G.list.n ? G.list.mods[G.sel].id : 0; /* W894 */
    G.prog_done = done;
    G.prog_total = total;
    G.phase = 0;
}
