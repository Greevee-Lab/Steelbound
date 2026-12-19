/* launcher_gui_hangar_test.inc - Testzugriffe Hangar (hangar_test_*).
 * W939 V9: mechanisch aus launcher_gui_hangar.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_gui_hangar.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* Selbsttest: echtes Fenster ausserhalb des Bildschirms (ohne Aktivieren). Rueckgabe HWND oder NULL. */
HWND hangar_test_window(int tab)
{
    hg_open(tab, NULL, 1);
    return H.w;
}
/* W930 (#272) Selbsttest: "Included with Steelbound" (Waffensaetze) entfernen wie im Hangar versuchen - dieselbe Liste
 * wie der Hangar. Rueckgabe hg_coll_remove (-1 = abgelehnt, erwartet), -2 = kein solcher Eintrag. */
int hangar_test_incl_remove(void)
{
    char root[1100];
    wchar_t incl[1200];
    hg_item_t *it = (hg_item_t *)calloc(HG_MAXI, sizeof *it);
    int i, n, r = -2;
    if (!it) return -2;
    coll_paths(root, sizeof root, incl);
    n = hg_coll_scan(root, incl[0] ? incl : NULL, it, HG_MAXI);
    for (i = 0; i < n; i++)
        if (it[i].src == HG_SRC_INCL && it[i].kind == HG_K_WS) {
            r = hg_coll_remove(root, &it[i]);
            break;
        }
    free(it);
    return r;
}
/* Treffer suchen und "klicken" (erster Treffer mit id/arg; arg -999 = beliebig). 1 = geklickt */
int hangar_test_click(int id, int arg)
{
    int i;
    hg_render();
    for (i = 0; i < H.nhit; i++)
        if (H.hit[i].id == id && (arg == -999 || H.hit[i].arg == arg)) {
            if (!H.hit[i].en) return 0;
            hg_click_hit(i);
            hg_render();
            return 1;
        }
    return 0;
}

/* W936 Selbsttest: Treffer id/arg ins Bild holen wie ein Nutzer - liegt er in keinem sichtbaren Bereich, werden die
 * Rollbereiche der Seite schrittweise gerollt (halbe Hoehe), bis er erscheint; sonst bleiben die Rollstaende wie vorher.
 * 1 = sichtbar */
int hangar_test_reveal(int id, int arg)
{
    int sr, i, so0[SR_N];
    hg_render();
    for (i = 0; i < H.nhit; i++)
        if (H.hit[i].id == id && H.hit[i].arg == arg) return 1;
    memcpy(so0, H.so, sizeof so0);
    for (sr = 0; sr < SR_N; sr++) {
        const int vh = H.sr[sr].bottom - H.sr[sr].top;
        int off;
        if (vh <= 0 || H.sh[sr] <= vh) continue;
        for (off = 0; off <= H.sh[sr] - vh + vh / 2; off += max(1, vh / 2)) {
            H.so[sr] = off;
            hg_render();
            for (i = 0; i < H.nhit; i++)
                if (H.hit[i].id == id && H.hit[i].arg == arg) return 1;
        }
        H.so[sr] = so0[sr];
    }
    hg_render();
    return 0;
}

/* 18.12.: bedienbare Treffer, deren Mitte von einer spaeter gezeichneten Tooltip-Flaeche (HX_TIP) verdeckt ist - der
 * Klick landet dann beim Tooltip (Insignia: Copy to / Swap with gingen nicht auf). Rueckgabe Anzahl, erste id in *first */
int hangar_test_tip_covered(int *first)
{
    int i, n = 0;
    hg_render();
    if (first) *first = -1;
    for (i = 0; i < H.nhit; i++) {
        const hhit_t *h = &H.hit[i];
        int j;
        if (!h->en || h->id == HX_TIP || h->id == HX_BLOCK || h->id == HX_SCROLLBAR || h->id == HX_DD_CLOSE) continue;
        j = hit_at((h->r.left + h->r.right) / 2, (h->r.top + h->r.bottom) / 2);
        if (j > i && H.hit[j].id == HX_TIP) {
            if (first && *first < 0) *first = h->id;
            n++;
        }
    }
    return n;
}

int hangar_test_hit(int id, int arg, RECT *r, int *en) /* 1 = vorhanden */
{
    int i;
    for (i = 0; i < H.nhit; i++)
        if (H.hit[i].id == id && (arg == -999 || H.hit[i].arg == arg)) {
            if (r) *r = H.hit[i].r;
            if (en) *en = H.hit[i].en;
            return 1;
        }
    return 0;
}

int hangar_test_nhit(void)
{
    return H.nhit;
}

const RECT *hangar_test_hitr(int i, int *id)
{
    if (i < 0 || i >= H.nhit) return NULL;
    if (id) *id = H.hit[i].id;
    return &H.hit[i].r;
}

/* W936: Tooltip des ersten Treffers id/arg (NULL = keiner bzw. ohne Tooltip) */
const char *hangar_test_hit_tip(int id, int arg)
{
    int i;
    for (i = 0; i < H.nhit; i++)
        if (H.hit[i].id == id && H.hit[i].arg == arg) return H.hit[i].tip;
    return NULL;
}

/* W896 Selbsttest: Knopf ueber den echten Klickweg (0 = nichts, 1 = OK/Weiter im Dialog, 2 = Abbrechen, 3 = Undo last
 * apply), danach Zustand des Apply-Dialogs. Rueckgabe 1 = Apply-Dialog offen. */
int hangar_test_q(int op, int *npil, int *newp, int *wsscope)
{
    int i, n = 0;
    if (op == 1) hg_click(HX_D_OK, 0);
    else if (op == 2) hg_click(HX_D_CANCEL, 0);
    else if (op == 3) hg_click(HX_UNDO, 0);
    for (i = 0; i < HG_MAXP; i++) n += H.ap.pil[i] != 0;
    if (npil) *npil = n;
    if (newp) *newp = H.ap.newp;
    if (wsscope) *wsscope = H.ap.wsscope;
    return H.dlg == DLG_APPLY;
}

/* Testzugriffe auf den Zustand */
void *hangar_test_state(int what)
{
    switch (what) {
    case 0: return &H.ap;
    case 1: return &H.rs;
    case 2: return &H.dt;
    case 3: return &H.ctx;
    case 4: return &H.rom;
    case 5: return H.status;
    case 6: return &H.dlg;
    case 7: return &H.ni;
    case 8: return H.it;
    case 9: return &H.pilot;
    case 10: return &H.vt;
    case 11: return &H.el;
    case 12: return &H.tab;
    case 13: return &H.ro;
    case 14: return H.selref;
    case 15: return &H.kind;
    case 16: return &H.origin;
    case 17: return H.q;
    case 18: return &H.has_last;
    case 19: return &H.dd_open;
    case 20: return &H.P;      /* 2b: Paint shop */
    case 21: return &H.PK;     /* 2b: Farbwahl */
    case 22: return &H.ncol_on;
    case 23: return &H.ncol_n;
    case 24: return H.ncol_name;
    case 25: return &H.ap.item;  /* Apply-Dialog: Eintrag, neue Piloten, VT-Wahl, Piloten */
    case 26: return &H.ap.newp;
    case 27: return &H.ap.vtmode;
    case 28: return H.ap.pil;
    case 29: return H.last_url;  /* 2c */
    case 30: return &s_look;
    case 31: return &H.W;        /* 2d */
    case 32: return s_cord;      /* W922 N2: Reihenfolge der Karten (nach dem Zeichnen), Sortierung, Schliessen freigegeben */
    case 33: return &H.csort;
    case 34: return &H.close_req;
    }
    return NULL;
}

/* 2d Test: Platz eines Satzes direkt setzen (auch ungueltig - prueft, dass Speichern/Anwenden ablehnt) */
void hangar_test_ws_set(int vt, int type, int slot, int val)
{
    if (vt < 0 || vt >= 32 || type < 0 || type > 2 || slot < 0 || slot >= HG_WS_SLOTS) return;
    ws_setval(&H.W.e[vt][type], slot, (uint8_t)val);
    H.W.e[vt][type].vt = (uint8_t)vt, H.W.e[vt][type].type = (uint8_t)type;
    H.W.has[vt][type] = 1;
    H.W.drop[vt][type] = 0;
}

/* W925 Test: Export-Dialog ("Edit pilot") offen? Auswahl (VTs, Typen, Livery/Schema, Pattern); Name setzen */
int hangar_test_export(uint32_t *vts, int *types, int *kind, int *pat)
{
    if (vts) *vts = H.dt.vts;
    if (types) *types = H.dt.types;
    if (kind) *kind = H.dt.kind;
    if (pat) *pat = H.dt.pat;
    return H.dlg == DLG_DETAILS && H.dt.mode == DT_PEXPORT;
}

void hangar_test_dt_name(const char *n)
{
    strcpy_s(H.dt.name, sizeof H.dt.name, n);
}

/* W925 Test: "Undo last save" im Pilot-Modus moeglich (shop 0 Weapon, 1 Paint) */
int hangar_test_pe_undo(int shop)
{
    return pe_can_undo(shop);
}

/* W922 N2 Test: Schliessen anfragen wie WM_CLOSE (1 = darf schliessen, sonst Rueckfrage offen) */
int hangar_test_close(void)
{
    H.close_req = 0;
    return leave_close_ok();
}

/* W922 Test: Satz (vt, type) im Pack, wie Speichern ihn nimmt */
int hangar_test_ws_in(int vt, int type)
{
    return ws_in(vt, type);
}

/* 2d Test: Start from / Compare with wie die Auswahlliste (1 Werk, 2+i Pilot, 100+i Eintrag) */
void hangar_test_ws_start(int src)
{
    ws_start(src);
}

void hangar_test_ws_cmp(int src)
{
    static uint8_t h2[32][3];
    if (ws_load(src, H.W.ce, H.W.cok, h2, H.W.cmp_name, sizeof H.W.cmp_name)) H.W.cmp = src;
}

/* 2c Test: Auswahl in Share packs leeren */
void hangar_test_share_reset(void)
{
    s_nsh = 0;
}

/* 2b Test: Regler wie gezogen setzen (Teil, Kanal 0..2, Wert) */
void hangar_test_slider(int part, int ch, int v)
{
    paint_set(part, ch, v);
}

/* 2b Test: Bildpunkt der Leinwand (nach hangar_render_off) als RGB, -1 = ausserhalb */
int hangar_test_pixel(int x, int y)
{
    uint32_t v;
    if (!H.cv.px || x < 0 || y < 0 || x >= H.cv.w || y >= H.cv.h) return -1;
    v = H.cv.px[(size_t)y * (size_t)H.cv.w + (size_t)x];
    return (int)RGB((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
}

/* 2b Test: Zielordner der Tabelle fuer neue Piloten */
void hangar_test_ncol_path(wchar_t *out, size_t cap)
{
    ncol_path(out, cap);
}

void hangar_test_reload(void)
{
    hg_reload(1);
}

void hangar_test_dd_pick(int k)
{
    dd_pick(k);
}

int hangar_test_dd_n(void)
{
    return H.dd_n;
}

/* W927 Test: Klick ohne Trefferflaeche (Matrix-Zellen ausserhalb des sichtbaren Ausschnitts), danach neu zeichnen */
void hangar_test_click_direct(int id, int arg)
{
    hg_click(id, arg);
    hg_render();
}

/* W927 Test: Apply-Dialog - VT-Kontext, wsscope, vtmode, gezeigter VT; Zelle angehakt / Zustand (-1 kein Pilot, 0 gleich,
 * 1 neu, 2 geaendert) / vorhanden; Zaehler (Rueckgabe angehakt, *tot vorhanden) */
int hangar_test_ap_mode(int *vtctx, int *wsscope, int *vtmode, int *vt)
{
    if (vtctx) *vtctx = H.ap.vtctx;
    if (wsscope) *wsscope = H.ap.wsscope;
    if (vtmode) *vtmode = H.ap.vtmode;
    if (vt) *vt = H.ap.vt;
    return H.dlg == DLG_APPLY;
}

int hangar_test_ap_cell(int vt, int col, int what)
{
    return what == 0 ? ap_mon(vt, col) : what == 1 ? ap_mstate(vt, col) : ap_mhas(vt, col);
}

int hangar_test_ap_count(int *tot)
{
    return ap_mcount(tot);
}
