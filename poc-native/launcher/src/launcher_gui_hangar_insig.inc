/* launcher_gui_hangar_insig.inc - W928 HANGAR-INSIGNIA (GitHub #270, Teil 2 #271): Seite "Insignia" im Hangar.
 * Eingebunden in launcher_gui_hangar.c (nutzt dessen Bausteine: btn/check/seg/dropdown/hcard, Treffer, Dialograhmen,
 * Rueckfrage bei ungespeicherten Aenderungen). Ersetzt den W554-Dialog: dieselbe Zeichen-Komponente (launcher_insig_ed.c),
 * dieselben Datei-Regeln (launcher_insig.c: Sicherung, atomar, Pruefung, Signatur 0, nur ohne laufendes Spiel).
 *
 *  - Links: die 100 Plaetze des Spiels als Raster mit Vorschau (leer gestrichelt, beschaedigt rot, bearbeiteter Platz
 *    Akzentrahmen), Haken je Platz fuer den Pack-Export; darueber die Leiste "Packs" (W936: Alle/Keine, Zaehler bzw. Hinweis
 *    auf die Haken, "Export selected as pack..." / "Import pack...").
 *  - W936: alles in Karten mit festem Raster (Speichern-Leiste oben, Werkzeug-Karten rechts), siehe "Zeichnen der Seite".
 *  - Mitte: Zeichenflaeche (Zoom je Fenstergroesse, Raster), Maus links = Farbe, rechts = Grund.
 *  - Rechts (scrollt): Bild importieren/exportieren, Import-Vorschau (Modus, Farben, Kontrast/Helligkeit), Werkzeuge,
 *    Farben (R/G/B nur die 64 Spielwerte), Vorschau 1:1/2x, Platz-Aktionen Copy to / Swap with / Clear slot (rot).
 *  - Kopf: Save to slot NN (Primaer), Save to another slot..., Revert, Undo slot change (jede Platz-Aenderung - Speichern,
 *    Kopieren, Tauschen, Leeren, Pack-Import - einzeln rueckgaengig; Rohbytes im Speicher, auch beschaedigte Dateien).
 *  - Insignien sind pilotunabhaengig (LOC_BOOT 104.1: kein Bezug zur Pilotdatei) - Speichern braucht keinen Piloten.
 * Tasten wie W575 ueber die Tastenkuerzel-Tabelle (hangar_key, kein GetKeyState). ASCII-Quelltext, Texte gui.ins_ / ipk_ /
 * ipx_ / ipi_. Es werden keine Eingaben aufgezeichnet. */

#define INS_STEPS 8

HWND hangar_test_window(int tab);
int hangar_test_click(int id, int arg);
int hangar_render_off(int tab, const char *ref, int w, int h, int dpi, const char *png);
int hangar_rerender(const char *png);

typedef struct {
    char label[120];
    int n;
    int slot[INSIG_SLOTS];
    long len[INSIG_SLOTS]; /* -1 = Platz war leer */
    uint8_t *data[INSIG_SLOTS];
} ins_step_t;

static struct {
    int init;
    insig_ed_t ed;
    int slot;                           /* bearbeiteter Platz */
    int src;                            /* 1 = Bild stammt aus dem gespeicherten Platz */
    int demo;                           /* Bilder/Test ohne Test-HDD: Beispielplaetze, nie echte Spielstaende */
    unsigned char present[INSIG_SLOTS], bad[INSIG_SLOTS], mark[INSIG_SLOTS];
    insig_t *thumb;                     /* INSIG_SLOTS Vorschauen */
    wchar_t hdd[1024];
    RECT cv;                            /* Zeichenflaeche */
    int drag;                           /* 1 = linke, 2 = rechte Taste zieht auf der Flaeche */
    ins_step_t step[INS_STEPS + 1]; /* + 1 Platz fuer den Schritt in Arbeit (begin..commit/drop) */
    int nstep;
    /* Pack-Import */
    ipk_doc_t *pk;
    unsigned char pk_sel[IPK_MAX];
    int pk_mode;                        /* 0 freie Plaetze, 1 gewaehlte Plaetze */
    int pk_slot[IPK_MAX];
    /* Pack-Export */
    char px_name[96], px_author[96], px_desc[1004];
} I;

const char *g_ins_last_status; /* Selbsttest: letzte Meldung */

static void ins_status(const char *u8, int kind)
{
    g_ins_last_status = u8;
    hg_status(u8 ? u8 : "", kind);
}

static int ins_running(void)
{
    return client_running(); /* W573: nur die eigene sb_ldr.exe (Mutex), wie der W554-Editor */
}

static void ins_blit(const insig_t *in, int x, int y, int side)
{
    static uint32_t argb[INSIG_PX];
    int xx, yy;
    const int x0 = max(x, (int)H.clip.left), y0 = max(y, (int)H.clip.top);
    const int x1 = min(x + side, (int)H.clip.right), y1 = min(y + side, (int)H.clip.bottom);
    if (!H.cv.px || side <= 0 || x0 >= x1 || y0 >= y1) return;
    insig_argb(in, argb);
    GdiFlush();
    for (yy = y0; yy < y1; yy++) {
        uint32_t *row = H.cv.px + (size_t)yy * (size_t)H.cv.w;
        const int sy = (yy - y) * INSIG_H / side;
        for (xx = x0; xx < x1; xx++) row[xx] = argb[sy * INSIG_W + (xx - x) * INSIG_W / side] & 0xFFFFFFu;
    }
}

/* ---------------------------------------------------------------- Plaetze */

static void ins_demo_slots(void)
{
    int k;
    memset(I.present, 0, sizeof I.present);
    memset(I.bad, 0, sizeof I.bad);
    for (k = 0; k < 4; k++) {
        ied_demo(&I.thumb[k]);
        I.present[k] = 1;
    }
    { /* Variante 1: gespiegelt */
        int x, y;
        for (y = 0; y < INSIG_H; y++)
            for (x = 0; x < INSIG_W / 2; x++) {
                uint8_t *a = &I.thumb[1].idx[y * INSIG_W + x], *b = &I.thumb[1].idx[y * INSIG_W + INSIG_W - 1 - x], c = *a;
                *a = *b;
                *b = c;
            }
    }
    I.thumb[2].pal[7] = insig_color_snap(0xFF2F6FB8u);
    I.thumb[2].pal[11] = insig_color_snap(0xFFE8E8E8u);
    I.thumb[3].pal[7] = insig_color_snap(0xFF5A6B2Fu);
    I.thumb[3].pal[3] = insig_color_snap(0xFFB02020u);
    I.present[7] = I.bad[7] = 1;
    insig_default(&I.thumb[7]);
}

static void ins_rescan(void)
{
    int s;
    if (!I.thumb) return;
    if (I.demo) {
        ins_demo_slots();
        return;
    }
    insig_scan(I.hdd, I.present);
    for (s = 0; s < INSIG_SLOTS; s++) {
        I.bad[s] = 0;
        if (!I.present[s]) continue;
        {
            const insig_err_t e = insig_load(I.hdd, s, &I.thumb[s]);
            if (e != INSIG_OK && e != INSIG_E_SIG) {
                I.bad[s] = 1;
                insig_default(&I.thumb[s]);
            }
        }
    }
}

static void ins_steps_free(void)
{
    int k, j;
    for (k = 0; k < I.nstep; k++)
        for (j = 0; j < I.step[k].n; j++) free(I.step[k].data[j]);
    memset(I.step, 0, sizeof I.step);
    I.nstep = 0;
}

static void ins_state_reset(void)
{
    ied_free(&I.ed);
    free(I.thumb);
    free(I.pk);
    ins_steps_free();
    memset(&I, 0, sizeof I);
}

/* Platz laden (gespeichert) bzw. neues leeres Abzeichen auf einem leeren Platz */
static void ins_load(int s)
{
    static char m[300];
    insig_t t;
    I.slot = s;
    I.src = 0;
    if (I.demo) {
        ied_reset(&I.ed, I.present[s] && !I.bad[s] ? &I.thumb[s] : NULL);
        I.src = I.present[s] && !I.bad[s];
        return;
    }
    if (!I.present[s]) {
        ied_reset(&I.ed, NULL);
        _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_emptyslot2"), s);
        ins_status(m, 1);
        return;
    }
    {
        const insig_err_t e = insig_load(I.hdd, s, &t);
        if (e == INSIG_OK || e == INSIG_E_SIG) {
            int k;
            for (k = 0; k < INSIG_NCOL; k++) t.pal[k] = insig_color_snap(t.pal[k]); /* fremde Werte rasten */
            ied_reset(&I.ed, &t);
            I.src = 1;
            ins_status(LT(e == INSIG_E_SIG ? "gui.ins_st_foreign" : "gui.ins_st_loaded"), 1);
        } else {
            ied_reset(&I.ed, NULL);
            ins_status(LT("gui.ins_st_badfile"), 2);
        }
    }
}

/* Erstes Oeffnen der Seite: Zustand, Plaetze lesen, ersten belegten Platz laden */
static void ins_ensure(void)
{
    int s;
    if (I.init) return;
    if (ied_init(&I.ed) != 0) return;
    I.thumb = (insig_t *)calloc(INSIG_SLOTS, sizeof(insig_t));
    if (!I.thumb) return;
    I.demo = H.shot && !g_ins_test_hdd[0]; /* Bilder ohne Test-HDD: nie die echten Spielstaende */
    insig_hdd_dir(I.hdd, 1024);
    strcpy_s(I.px_name, sizeof I.px_name, LT("gui.ipx_def_name"));
    if (H.tag[0] && strcmp(H.tag, "-") && lwj_head_ok(LWJ_F_AUTHOR, H.tag)) strcpy_s(I.px_author, sizeof I.px_author, H.tag);
    I.init = 1;
    ins_rescan();
    for (s = 0; s < INSIG_SLOTS && (!I.present[s] || I.bad[s]); s++) {
    }
    ins_load(s < INSIG_SLOTS ? s : 0);
    if (s >= INSIG_SLOTS) ins_status(LT("gui.ins_st_new"), 1);
    if (!H.shot && ins_running()) ins_status(LT("gui.ins_st_running_open"), 3);
}

static int ins_marked(void)
{
    int s, n = 0;
    for (s = 0; s < INSIG_SLOTS; s++) n += I.mark[s] && I.present[s] && !I.bad[s];
    return n;
}

/* ---------------------------------------------------------------- Platz-Rueckgaengig (Rohbytes) */

static void ins_step_drop(ins_step_t *st)
{
    int k;
    for (k = 0; st && k < st->n; k++) free(st->data[k]);
    if (st) memset(st, 0, sizeof *st);
}

/* Schritt anlegen: alter Inhalt der Plaetze (Rohbytes, auch beschaedigt) im Arbeitsplatz I.step[I.nstep] (es gibt
 * INS_STEPS + 1). Rueckgabe Schritt oder NULL - dann ist nichts belegt und kein alter Schritt verworfen (Nachtrag 1,
 * W931 KANN 4: frueher Abbruch ohne Speicherleck; der aelteste Schritt faellt erst in ins_step_commit weg). */
static ins_step_t *ins_step_begin(const int *slots, int n, const char *label)
{
    static uint8_t buf[INSIG_RAW_MAX + 1];
    ins_step_t *st = &I.step[I.nstep];
    int k;
    memset(st, 0, sizeof *st);
    strcpy_s(st->label, sizeof st->label, label);
    for (k = 0; k < n; k++) {
        const long l = insig_slot_bytes(I.hdd, slots[k], buf, sizeof buf - 1);
        if (l == -2) { /* groesser als INSIG_RAW_MAX: nicht sicher rueckgaengig zu machen */
            ins_step_drop(st);
            return NULL;
        }
        st->slot[st->n] = slots[k];
        st->len[st->n] = l >= 0 ? l : -1;
        if (l >= 0) {
            st->data[st->n] = (uint8_t *)malloc(l ? (size_t)l : 1);
            if (!st->data[st->n]) {
                ins_step_drop(st);
                return NULL;
            }
            memcpy(st->data[st->n], buf, (size_t)l);
        }
        st->n++;
    }
    return st;
}

/* Schritt gilt: erst jetzt bei vollem Verlauf den aeltesten verwerfen */
static void ins_step_commit(void)
{
    I.nstep++;
    if (I.nstep > INS_STEPS) {
        ins_step_drop(&I.step[0]);
        memmove(I.step, I.step + 1, sizeof(ins_step_t) * INS_STEPS);
        memset(&I.step[INS_STEPS], 0, sizeof(ins_step_t));
        I.nstep = INS_STEPS;
    }
}

static int ins_slot_undo(void)
{
    static char m[300];
    ins_step_t *st;
    wchar_t bk[900];
    char err[64];
    int k, fails = 0;
    if (!I.nstep) return 1;
    if (ins_running()) {
        ins_status(LT("gui.ins_st_running"), 2);
        return 2;
    }
    st = &I.step[I.nstep - 1];
    for (k = 0; k < st->n; k++) {
        const int s = st->slot[k];
        if (st->len[k] < 0) fails += insig_remove(I.hdd, s, bk, 900, err, sizeof err) != 0;
        else fails += insig_save_bytes(I.hdd, s, st->data[k], (size_t)st->len[k], bk, 900, err, sizeof err) != 0;
    }
    _snprintf_s(m, sizeof m, _TRUNCATE, LT(fails ? "gui.ins_st_undo_fail" : "gui.ins_st_undone"), st->label);
    ins_step_drop(st);
    I.nstep--;
    ins_rescan();
    if (!I.ed.dirty) ins_load(I.slot);
    ins_status(m, fails ? 2 : 1);
    return fails ? 1 : 0;
}

/* ---------------------------------------------------------------- Speichern / Platz-Aktionen */

/* Bild in Platz s speichern (ask: belegten fremden Platz erst bestaetigen). 0 ok, 1 Fehler, 2 Spiel laeuft, 3 Vorschau,
 * 4 abgebrochen */
static int ins_save_to(int s, int ask)
{
    static char m[400];
    wchar_t bk[900];
    char err[64], lab[120];
    ins_step_t *st;
    if (ins_running()) {
        ins_status(LT("gui.ins_st_running"), 2);
        return 2;
    }
    if (I.ed.imp_on) {
        ins_status(LT("gui.ins_lv_impnote"), 3);
        return 3;
    }
    if (s < 0 || s >= INSIG_SLOTS) return 1;
    if (ask && s != I.slot && I.present[s]) {
        _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_ovw_q"), s);
        if (!hg_confirm(m, LT("gui.hg_tab_insig"))) return 4;
    }
    _snprintf_s(lab, sizeof lab, _TRUNCATE, LT("gui.ins_step_save"), s);
    st = ins_step_begin(&s, 1, lab);
    if (!st || insig_save(I.hdd, s, &I.ed.cur, bk, 900, err, sizeof err) != 0) {
        ins_step_drop(st);
        _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_savefail"), st ? err : "undo");
        ins_status(m, 2);
        return 1;
    }
    ins_step_commit();
    I.slot = s;
    I.src = 1;
    I.ed.dirty = 0;
    ins_rescan();
    _snprintf_s(m, sizeof m, _TRUNCATE, LT(bk[0] ? "gui.ins_st_saved_bk" : "gui.ins_st_saved"), s);
    ins_status(m, 1);
    return 0;
}

int insig_gui_save(void)
{
    ins_ensure();
    return ins_save_to(I.slot, 0);
}

static void ins_revert(void)
{
    if (I.ed.imp_on) ied_import_end(&I.ed, 0);
    ins_load(I.slot);
}

static int ins_dirty(void)
{
    return I.init && (I.ed.dirty || I.ed.imp_on);
}

/* Kopieren (move 0) bzw. Tauschen/Verschieben (move 1) des bearbeiteten Platzes mit t */
static void ins_copy_swap(int t, int move)
{
    static char m[300];
    static uint8_t a[INSIG_RAW_MAX + 1], b[INSIG_RAW_MAX + 1];
    const int s = I.slot;
    int sl[2] = { s, t }, fails = 0;
    long la, lb;
    wchar_t bk[900];
    char err[64], lab[120];
    ins_step_t *st;
    if (t < 0 || t >= INSIG_SLOTS || t == s || !I.present[s] || ins_dirty()) return;
    if (ins_running()) {
        ins_status(LT("gui.ins_st_running"), 2);
        return;
    }
    if (!move && I.present[t]) {
        _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_ovw_q"), t);
        if (!hg_confirm(m, LT("gui.hg_tab_insig"))) return;
    }
    la = insig_slot_bytes(I.hdd, s, a, sizeof a - 1);
    lb = insig_slot_bytes(I.hdd, t, b, sizeof b - 1);
    if (la < 0 || lb == -2) return;
    _snprintf_s(lab, sizeof lab, _TRUNCATE, LT(move ? "gui.ins_step_swap" : "gui.ins_step_copy"), s, t);
    st = ins_step_begin(sl, 2, lab);
    if (!st) {
        ins_status(LT("gui.ins_st_undo_none"), 2);
        return;
    }
    fails += insig_save_bytes(I.hdd, t, a, (size_t)la, bk, 900, err, sizeof err) != 0;
    if (move) {
        if (lb >= 0) fails += insig_save_bytes(I.hdd, s, b, (size_t)lb, bk, 900, err, sizeof err) != 0;
        else fails += insig_remove(I.hdd, s, bk, 900, err, sizeof err) != 0;
    }
    ins_step_commit();
    ins_rescan();
    if (move) {
        _snprintf_s(m, sizeof m, _TRUNCATE, LT(lb >= 0 ? "gui.ins_st_swapped" : "gui.ins_st_moved"), s, t);
        ins_load(t); /* der Platz folgt dem Bild */
    } else {
        _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_copied"), s, t);
    }
    if (fails) _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_savefail"), err);
    ins_status(m, fails ? 2 : 1);
}

static void ins_clear_slot(void)
{
    static char m[300];
    const int s = I.slot;
    wchar_t bk[900];
    char err[64], lab[120];
    ins_step_t *st;
    if (!I.present[s] || ins_dirty()) return;
    if (ins_running()) {
        ins_status(LT("gui.ins_st_running"), 2);
        return;
    }
    _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_clear_q"), s);
    if (!hg_confirm(m, LT("gui.ins_clearslot"))) return;
    _snprintf_s(lab, sizeof lab, _TRUNCATE, LT("gui.ins_step_clear"), s);
    st = ins_step_begin(&s, 1, lab);
    if (!st || insig_remove(I.hdd, s, bk, 900, err, sizeof err) != 0) {
        ins_step_drop(st);
        _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_savefail"), st ? err : "undo");
        ins_status(m, 2);
        return;
    }
    ins_step_commit();
    ins_rescan();
    ins_load(s);
    _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_cleared"), s);
    ins_status(m, 1);
}

/* ---------------------------------------------------------------- Bild-Import/Export */

static void ins_imp_status(void)
{
    static char t[400]; /* g_ins_last_status merkt sich den Zeiger */
    const insig_imp_info_t *f = &I.ed.imp_info;
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ins_st_preview2"),
                LT(f->mode == INSIG_MODE_LOGO ? (I.ed.imp_mode ? "gui.ins_m_logo" : "gui.ins_m_autologo")
                                              : (I.ed.imp_mode ? "gui.ins_m_photo" : "gui.ins_m_autophoto")),
                LT(f->bg == INSIG_BG_ALPHA ? "gui.ins_bg_alpha" : f->bg == INSIG_BG_EDGE ? "gui.ins_bg_edge" : "gui.ins_bg_none"));
    ins_status(t, 1);
}

/* Import starten: Bild (Vorschau, erst "Apply import" aendert das Abzeichen) oder Rohdatei (direkt, rueckgaengig). */
int insig_import_path(const wchar_t *path)
{
    uint32_t *px = NULL;
    int w = 0, h = 0, rc;
    insig_t raw;
    insig_err_t e;
    ins_ensure();
    if (I.ed.imp_on) ied_import_end(&I.ed, 0);
    e = insig_read_raw(path, &raw);
    if (e == INSIG_OK || e == INSIG_E_SIG) { /* Rohdatei (auch von einer Xbox: wird beim Speichern neu signiert) */
        ied_set_raw(&I.ed, &raw);
        ins_status(LT(e == INSIG_E_SIG ? "gui.ins_st_rawsig" : "gui.ins_st_raw"), 1);
        return 0;
    }
    rc = insig_decode_file_ex(path, I.ed.imp_sharp, INSIG_IMPORT_WORK, &px, &w, &h); /* W560: 512 */
    if (rc != 0) {
        ins_status(LT("gui.ins_st_imgbad"), 2);
        return rc;
    }
    ied_import_start(&I.ed, px, w, h, path);
    ins_imp_status();
    return 0;
}

static int ins_file_dialog(int save, wchar_t *file, DWORD cap, int pack)
{
    OPENFILENAMEW ofn;
    wchar_t title[128];
    static const wchar_t kOpen[] = L"Images and insignia files (*.png;*.bmp;*.jpg;*.jpeg;*.gif;*.insignia)\0"
                                   L"*.png;*.bmp;*.jpg;*.jpeg;*.gif;*.insignia;INSIGNIA*\0All files (*.*)\0*.*\0";
    static const wchar_t kSave[] = L"PNG image (*.png)\0*.png\0Raw insignia file (*.insignia)\0*.insignia\0";
    static const wchar_t kPack[] = L"Insignia pack (*.zip)\0*.zip\0";
    if (H.shot || g_in_gui_selftest) return 0;
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = H.w;
    ofn.lpstrFile = file;
    ofn.nMaxFile = cap;
    ofn.lpstrFilter = pack ? kPack : save ? kSave : kOpen;
    ofn.nFilterIndex = 1;
    ofn.lpstrDefExt = pack ? L"zip" : L"png";
    u8_to_w(LT(pack ? (save ? "gui.ins_pexport" : "gui.ins_pimport") : save ? "gui.ins_export" : "gui.ins_import"), title, 128);
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
}

/* ---------------------------------------------------------------- Befehle (IDI_*, auch aus der Tastenkuerzel-Tabelle) */

static void ins_cmd(int id)
{
    ins_ensure();
    if (!I.init) return;
    if (id >= IDI_TOOL0 && id < IDI_TOOL0 + IED_T_N) {
        I.ed.tool = id - IDI_TOOL0;
    } else if (id >= IDI_ACOL0 && id < IDI_ACOL0 + 8) { /* W575: Tasten 1..8 = erste Farbzeile */
        I.ed.col = id - IDI_ACOL0;
    } else if (id == IDI_GRID) {
        I.ed.grid = !I.ed.grid;
    } else if (id == IDI_UNDO || id == IDI_REDO) {
        ied_undo(&I.ed, id == IDI_REDO);
    } else if (id == IDI_FLIPH || id == IDI_FLIPV || id == IDI_ROT || (id >= IDI_SHL && id <= IDI_SHR)) {
        static const int kOp[] = { IED_SHL, IED_SHU, IED_SHD, IED_SHR };
        ied_transform(&I.ed, id == IDI_FLIPH ? IED_FLIPH : id == IDI_FLIPV ? IED_FLIPV : id == IDI_ROT ? IED_ROT : kOp[id - IDI_SHL]);
    } else if (id == IDI_CLEAR) {
        ied_clear(&I.ed);
    } else if (id == IDI_IMPORT) {
        wchar_t f[1024] = L"";
        if (I.ed.imp_on) ied_import_end(&I.ed, 0);
        if (ins_file_dialog(0, f, 1024, 0)) insig_import_path(f);
    } else if (id == IDI_EXPORT) {
        wchar_t f[1024];
        if (I.ed.imp_on) return;
        _snwprintf_s(f, 1024, _TRUNCATE, L"insignia_%02d.png", I.slot);
        if (ins_file_dialog(1, f, 1024, 0))
            ins_status(LT(insig_export_path(f, &I.ed.cur) == 0 ? "gui.ins_st_exported" : "gui.ins_st_exportfail"), 1);
    } else if (id == IDI_SAVE) {
        ins_save_to(I.slot, 0);
    } else if (id == IDI_IMP_OK || id == IDI_IMP_NO) {
        const int on = I.ed.imp_on;
        ied_import_end(&I.ed, id == IDI_IMP_OK);
        if (on) ins_status(id == IDI_IMP_OK ? LT("gui.ins_st_imported") : "", 1);
    } else if (id >= IDI_MODE0 && id < IDI_MODE0 + 3) { /* W560: Auto / Logo / Foto */
        I.ed.imp_mode = id - IDI_MODE0;
        if (I.ed.imp_on) {
            ied_import_recalc(&I.ed);
            ins_imp_status();
        }
    } else if (id == IDI_OWNPAL || id == IDI_SHARP) {
        if (id == IDI_OWNPAL) I.ed.imp_own = !I.ed.imp_own;
        else I.ed.imp_sharp = !I.ed.imp_sharp;
        if (I.ed.imp_on && id == IDI_SHARP && I.ed.imp_path[0]) { /* Skalierung neu dekodieren */
            uint32_t *px = NULL;
            int w, h;
            if (insig_decode_file_ex(I.ed.imp_path, I.ed.imp_sharp, INSIG_IMPORT_WORK, &px, &w, &h) == 0) {
                free(I.ed.imp_px);
                I.ed.imp_px = px;
                I.ed.imp_w = w;
                I.ed.imp_h = h;
            }
        }
        if (I.ed.imp_on) {
            ied_import_recalc(&I.ed);
            ins_imp_status();
        }
    }
}

/* ---------------------------------------------------------------- Maus auf der Zeichenflaeche */

static int ins_px(int mx, int my, int *x, int *y)
{
    const int side = I.cv.right - I.cv.left;
    if (side <= 0) return 0;
    *x = (mx - I.cv.left) * INSIG_W / side;
    *y = (my - I.cv.top) * INSIG_H / side;
    if (mx < I.cv.left) *x = -1; /* ganzzahlige Division rundet zur Null */
    if (my < I.cv.top) *y = -1;
    return *x >= 0 && *x < INSIG_W && *y >= 0 && *y < INSIG_H;
}

/* msg: WM_LBUTTONDOWN/WM_RBUTTONDOWN (auf der Flaeche), WM_MOUSEMOVE, WM_LBUTTONUP/WM_RBUTTONUP. 1 = verarbeitet */
static int ins_mouse(UINT msg, int mx, int my)
{
    int x, y;
    if (!I.init) return 0;
    if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) {
        if (!ins_px(mx, my, &x, &y) || I.ed.imp_on) return 0;
        ied_down(&I.ed, x, y, msg == WM_RBUTTONDOWN);
        I.drag = I.ed.down ? (msg == WM_RBUTTONDOWN ? 2 : 1) : 0;
        return 1;
    }
    if (msg == WM_MOUSEMOVE && I.drag) {
        ins_px(mx, my, &x, &y); /* ausserhalb: Komponente klemmt an den Rand */
        ied_move(&I.ed, x, y);
        return 1;
    }
    if ((msg == WM_LBUTTONUP || msg == WM_RBUTTONUP) && I.drag) {
        ied_up(&I.ed);
        I.drag = 0;
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- Auswahllisten */

static void ins_slot_label(int s, char *t, size_t cap)
{
    _snprintf_s(t, cap, _TRUNCATE, LT(s == I.slot ? "gui.ins_slot_cur" : I.bad[s] ? "gui.ins_slot_bad"
                                       : I.present[s] ? "gui.ins_slot_saved" : "gui.ins_slot_empty"), s);
}

/* Liste fuellen (dd_open); Rueckgabe Zahl, -1 = nicht von dieser Seite */
static int ins_dd_fill(int id, int arg)
{
    int n = 0, k;
    if (id == HX_I_RGB) {
        const uint32_t c = I.ed.cur.pal[I.ed.col];
        const int sh = arg == 0 ? 16 : arg == 1 ? 8 : 0;
        for (k = 0; k < 64; k++) {
            _snprintf_s(H.dd_txt[n], sizeof H.dd_txt[n], _TRUNCATE, "%u", ied_chan_value(k));
            H.dd_en[n++] = k + 1;
        }
        H.dd_sel = ied_chan_index((c >> sh) & 0xFF);
        return n;
    }
    if (id == HX_I_IMPSL) {
        const int cur = arg ? I.ed.imp_bri : I.ed.imp_con;
        for (k = -50; k <= 50; k += 10) {
            _snprintf_s(H.dd_txt[n], sizeof H.dd_txt[n], _TRUNCATE, k > 0 ? "+%d" : "%d", k);
            if (k == cur) H.dd_sel = n;
            H.dd_en[n++] = k + 100;
        }
        return n;
    }
    if (id == HX_I_COPY || id == HX_I_SWAP || id == HX_I_SAVEAS || id == HX_II_SLOT) {
        for (k = 0; k < INSIG_SLOTS && n < HG_DDMAX; k++) {
            ins_slot_label(k, H.dd_txt[n], sizeof H.dd_txt[n]);
            H.dd_en[n] = k == I.slot && id != HX_II_SLOT ? 0 : k + 1;
            if (id == HX_II_SLOT && arg >= 0 && arg < IPK_MAX && I.pk_slot[arg] == k) H.dd_sel = n;
            n++;
        }
        return n;
    }
    return -1;
}

static int ins_dd_pick(int id, int arg, int v)
{
    switch (id) {
    case HX_I_RGB: {
        const uint32_t c = I.ed.cur.pal[I.ed.col];
        uint32_t r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
        const uint32_t nv = ied_chan_value(v - 1);
        if (arg == 0) r = nv;
        else if (arg == 1) g = nv;
        else b = nv;
        ied_set_color(&I.ed, 0xFF000000u | (r << 16) | (g << 8) | b);
        return 1;
    }
    case HX_I_IMPSL:
        if (arg) I.ed.imp_bri = v - 100;
        else I.ed.imp_con = v - 100;
        if (I.ed.imp_on) {
            ied_import_recalc(&I.ed);
            ins_imp_status();
        }
        return 1;
    case HX_I_COPY: ins_copy_swap(v - 1, 0); return 1;
    case HX_I_SWAP: ins_copy_swap(v - 1, 1); return 1;
    case HX_I_SAVEAS: ins_save_to(v - 1, 1); return 1;
    case HX_II_SLOT:
        if (arg >= 0 && arg < IPK_MAX) I.pk_slot[arg] = v - 1;
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- Pack-Export */

static void ins_pexport_open(void)
{
    wchar_t w[1100];
    if (!ins_marked()) {
        ins_status(LT("gui.ins_pexport_none"), 3);
        return;
    }
    H.dlg = DLG_IEXPORT;
    H.dlg_want = H.dlg_used = 0;
    H.so[SR_DLG] = 0;
    if (H.w) {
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

static int ins_pdoc_from_marks(ipk_doc_t *d)
{
    int s;
    memset(d, 0, sizeof *d);
    strcpy_s(d->name, sizeof d->name, I.px_name);
    strcpy_s(d->author, sizeof d->author, I.px_author);
    strcpy_s(d->desc, sizeof d->desc, I.px_desc);
    clean_text(d->name, 80);
    clean_text(d->author, 80);
    for (s = 0; s < INSIG_SLOTS; s++) {
        ipk_entry_t *e;
        if (!I.mark[s] || !I.present[s] || I.bad[s]) continue;
        e = &d->e[d->n++];
        e->in = I.thumb[s]; /* gespeicherte Fassung (Vorschau = Datei) */
        e->slot = s;
        e->ok = 1;
        _snprintf_s(e->name, sizeof e->name, _TRUNCATE, LT("gui.ipx_ename"), s);
    }
    return d->n;
}

/* Nachtrag 1 (W931 KANN 2): Grund, warum der Export gesperrt ist (Dialogfuss und Statuszeile gleich); NULL = ok */
static const char *ins_pcheck_text(int ck, const ipk_doc_t *d, char *buf, size_t cap)
{
    int i;
    switch (ck) {
    case 0: return NULL;
    case 1: return LT("gui.hg_dt_need");
    case 5: return LT("gui.ins_pexport_none");
    case 6:
        for (i = 0; i < d->n; i++)
            if (d->e[i].ok && !insig_valid(&d->e[i].in)) break;
        _snprintf_s(buf, cap, _TRUNCATE, LT("gui.ipx_bad_colors"), i < d->n ? d->e[i].slot : 0);
        return buf;
    default: return LT("gui.ipx_bad_text");
    }
}

static void ins_pexport_do(void)
{
    static char m[700];
    ipk_doc_t *d = (ipk_doc_t *)malloc(sizeof(ipk_doc_t));
    wchar_t path[MAX_PATH] = L"";
    char fn[120], p8[MAX_PATH * 3];
    const char *v = lupd_version();
    int rc;
    if (!d) return;
    ins_pdoc_from_marks(d);
    rc = ipk_check(d);
    if (rc != 0) { /* nicht still abbrechen: Grund in die Statuszeile, Dialog bleibt offen */
        ins_status(ins_pcheck_text(rc, d, m, sizeof m), 2);
        free(d);
        return;
    }
    lwj_slug(d->name, fn, sizeof fn - 6);
    strcat_s(fn, sizeof fn, ".zip");
    if (g_ins_test_pack[0]) {
        wcscpy_s(path, MAX_PATH, g_ins_test_pack);
    } else {
        u8_to_w(fn, path, MAX_PATH);
        if (!ins_file_dialog(1, path, MAX_PATH, 1)) {
            free(d);
            return;
        }
    }
    rc = ipk_write(d, v && v[0] ? v : "0.10", path);
    WideCharToMultiByte(CP_UTF8, 0, path, -1, p8, (int)sizeof p8, NULL, NULL);
    {
        const char *b = strrchr(p8, '\\');
        if (rc == 0) _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_pexported"), b ? b + 1 : p8, d->n);
        else strcpy_s(m, sizeof m, LT("gui.ins_st_pexport_fail"));
    }
    H.dlg = DLG_NONE;
    if (H.w) share_to_edits();
    ins_status(m, rc == 0 ? 1 : 2);
    free(d);
}

static void ins_edits_read(void) /* Exportdialog: Felder aus den EDIT-Fenstern */
{
    wchar_t w[1100];
    if (!H.w || H.dlg != DLG_IEXPORT) return;
    GetWindowTextW(H.ed_iname, w, 1100);
    w_to_u8(w, I.px_name, (int)sizeof I.px_name);
    GetWindowTextW(H.ed_iauth, w, 1100);
    w_to_u8(w, I.px_author, (int)sizeof I.px_author);
    GetWindowTextW(H.ed_idesc, w, 1100);
    w_to_u8(w, I.px_desc, (int)sizeof I.px_desc);
}

static void dlg_iexport(void)
{
    int x, y, w = S(760), h = S(620), yy, lx, fx, fw, s, k = 0, cols, tile = S(44), nm = ins_marked(), ck;
    char t[400];
    static char whyb[300]; /* Fusszeilentext kann ueber den Zeichenaufruf hinaus gebraucht werden */
    const char *why;
    ipk_doc_t *chk;
    dlg_frame(&x, &y, &w, &h, LT("gui.ipx_title"), LT("gui.hg_tab_insig"));
    lx = x + S(18);
    fx = lx + S(150);
    fw = x + w - S(18) - fx;
    yy = y + S(68);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ipx_count"), nm);
    htext1(HF_BODY, t, lx, yy, w - S(36), S(24), HC_TEXT);
    yy += S(30);
    cols = max(1, (w - S(36)) / (tile + S(6)));
    for (s = 0; s < INSIG_SLOTS; s++) { /* Vorschau der gewaehlten (hoechstens zwei Reihen) */
        if (!I.mark[s] || !I.present[s] || I.bad[s]) continue;
        if (k < cols * 2) {
            const int tx = lx + (k % cols) * (tile + S(6)), ty = yy + (k / cols) * (tile + S(6));
            hfill(tx - 1, ty - 1, tile + 2, tile + 2, HC_LINE, 255, 0);
            ins_blit(&I.thumb[s], tx, ty, tile);
        }
        k++;
    }
    yy += (k > cols ? 2 : 1) * (tile + S(6)) + S(8);
    htext1(HF_SMALL, LT("gui.ipx_name"), lx, yy, S(140), S(32), HC_MUTED);
    editbox(fx, yy, fw, S(32), I.px_name, NULL, H.ed_iname, &H.ed_iname_r, &H.ed_iname_on, 0);
    yy += S(42);
    htext1(HF_SMALL, LT("gui.ipx_author"), lx, yy, S(140), S(32), HC_MUTED);
    editbox(fx, yy, fw, S(32), I.px_author, NULL, H.ed_iauth, &H.ed_iauth_r, &H.ed_iauth_on, 0);
    yy += S(42);
    htext1(HF_SMALL, LT("gui.ipx_desc"), lx, yy, S(140), S(32), HC_MUTED);
    editbox(fx, yy, fw, S(72), I.px_desc, NULL, H.ed_idesc, &H.ed_idesc_r, &H.ed_idesc_on, 1);
    yy += S(82);
    if (ins_dirty() && I.mark[I.slot]) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ipx_note_dirty"), I.slot);
        note(lx, yy, w - S(36), note_h(t, w - S(36)), t, 1);
        yy += note_h(t, w - S(36)) + S(8);
    }
    note(lx, yy, w - S(36), note_h(LT("gui.ipx_note"), w - S(36)), LT("gui.ipx_note"), 0);
    yy += note_h(LT("gui.ipx_note"), w - S(36)) + S(8);
    H.dlg_want = yy - y + S(16) + S(58);
    chk = (ipk_doc_t *)malloc(sizeof(ipk_doc_t));
    ck = 5;
    why = LT("gui.ins_pexport_none");
    if (chk) {
        ins_pdoc_from_marks(chk);
        ck = ipk_check(chk);
        why = ins_pcheck_text(ck, chk, whyb, sizeof whyb);
        free(chk);
    }
    dlg_foot(x, y, w, h, LT("gui.ipx_ok"), ck == 0, 0, why);
}

/* ---------------------------------------------------------------- Pack-Import */

/* Pack oeffnen und den Dialog zeigen. 0 = Dialog offen, sonst IPK_E_* (Meldung in der Statuszeile) */
static int ins_pimport_open(const wchar_t *path)
{
    static char m[600];
    char det[200];
    int rc, i;
    ins_ensure();
    if (!I.init) return IPK_E_IO;
    if (!I.pk) I.pk = (ipk_doc_t *)malloc(sizeof(ipk_doc_t));
    if (!I.pk) return IPK_E_IO;
    rc = ipk_read(path, I.pk, det, sizeof det);
    if (rc != IPK_OK) {
        _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_pack_bad"), LT(ipk_err_key(rc)), det[0] ? " \xE2\x80\x93 " : "",
                    det);
        ins_status(m, 2);
        return rc;
    }
    ins_rescan();
    for (i = 0; i < I.pk->n; i++) {
        I.pk_sel[i] = (unsigned char)I.pk->e[i].ok;
        I.pk_slot[i] = I.pk->e[i].slot >= 0 ? I.pk->e[i].slot : -1;
    }
    { /* gewaehlte Plaetze vorbelegen: Hinweis bzw. naechster freier */
        int plan[IPK_MAX];
        unsigned char all[IPK_MAX];
        memset(all, 1, sizeof all);
        ipk_plan_free(I.pk, all, I.present, plan);
        for (i = 0; i < I.pk->n; i++)
            if (I.pk_slot[i] < 0) I.pk_slot[i] = plan[i] >= 0 ? plan[i] : 0;
    }
    I.pk_mode = 0;
    H.dlg = DLG_IIMPORT;
    H.dlg_want = H.dlg_used = 0;
    H.so[SR_DLG] = 0;
    return 0;
}

/* Ziele der gewaehlten Eintraege; Rueckgabe Zahl, *nocc = belegte Ziele, *dup = doppelt gewaehlter Platz (-1 = keiner) */
static int ins_pimport_plan(int *out, int *nocc, int *dup)
{
    int i, n = 0;
    unsigned char seen[INSIG_SLOTS];
    *nocc = 0;
    *dup = -1;
    if (!I.pk) return 0;
    if (I.pk_mode == 0) return ipk_plan_free(I.pk, I.pk_sel, I.present, out);
    memset(seen, 0, sizeof seen);
    for (i = 0; i < I.pk->n; i++) {
        out[i] = -1;
        if (!I.pk_sel[i] || !I.pk->e[i].ok) continue;
        out[i] = I.pk_slot[i];
        if (out[i] < 0 || out[i] >= INSIG_SLOTS) {
            out[i] = -1;
            continue;
        }
        if (seen[out[i]] && *dup < 0) *dup = out[i];
        seen[out[i]] = 1;
        *nocc += I.present[out[i]];
        n++;
    }
    return n;
}

static int ins_pimport_do(void)
{
    static char m[600];
    int plan[IPK_MAX], sl[IPK_MAX], i, n, nocc, dup, ns = 0, fails = 0;
    char lab[120], list[300] = "", err[64];
    wchar_t bk[900];
    ins_step_t *st;
    if (!I.pk) return 1;
    n = ins_pimport_plan(plan, &nocc, &dup);
    if (!n || dup >= 0) return 1;
    if (ins_running()) {
        ins_status(LT("gui.ins_st_running"), 2);
        return 2;
    }
    if (nocc) {
        _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ipi_ovw_q"), nocc);
        if (!hg_confirm(m, LT("gui.ipi_title"))) return 4;
    }
    for (i = 0; i < I.pk->n; i++)
        if (plan[i] >= 0) sl[ns++] = plan[i];
    _snprintf_s(lab, sizeof lab, _TRUNCATE, LT("gui.ins_step_pack"), ns);
    st = ins_step_begin(sl, ns, lab);
    if (!st) {
        ins_status(LT("gui.ins_st_undo_none"), 2);
        return 1;
    }
    for (i = 0; i < I.pk->n; i++) {
        char t[8];
        if (plan[i] < 0) continue;
        fails += insig_save(I.hdd, plan[i], &I.pk->e[i].in, bk, 900, err, sizeof err) != 0;
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s%02d", list[0] ? ", " : "", plan[i]);
        if (strlen(list) + strlen(t) + 4 < sizeof list) strcat_s(list, sizeof list, t);
        else if (!strstr(list, "...")) strcat_s(list, sizeof list, ", ...");
    }
    ins_step_commit();
    ins_rescan();
    if (!ins_dirty()) ins_load(I.slot);
    H.dlg = DLG_NONE;
    if (fails) _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_savefail"), err);
    else _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_pimported"), ns, list);
    ins_status(m, fails ? 2 : 1);
    return fails ? 1 : 0;
}

static void dlg_iimport(void)
{
    static const char *seg_t[2];
    int x, y, w = S(820), h = S(700), yy, lx, i, off, cy, rh = S(56), listh, nsel = 0, nok = 0, plan[IPK_MAX], nocc, dup, n;
    char t[400];
    const ipk_doc_t *d = I.pk;
    if (!d) {
        H.dlg = DLG_NONE;
        return;
    }
    seg_t[0] = LT("gui.ipi_mode_free");
    seg_t[1] = LT("gui.ipi_mode_pick");
    dlg_frame(&x, &y, &w, &h, LT("gui.ipi_title"), d->name);
    lx = x + S(18);
    yy = y + S(64);
    if (d->author[0]) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ipi_by"), d->author);
        htext1(HF_SMALL, t, lx, yy, w - S(36), S(22), HC_MUTED);
        yy += S(24);
    }
    if (d->desc[0]) {
        const int dh = min(hth(HF_SMALL, d->desc, w - S(36)), S(54));
        set_clip(lx, yy, w - S(36), dh);
        htextw(HF_SMALL, d->desc, lx, yy, w - S(36), HC_MUTED);
        clip_all();
        yy += dh + S(6);
    }
    for (i = 0; i < d->n; i++) {
        nok += d->e[i].ok;
        nsel += I.pk_sel[i] && d->e[i].ok;
    }
    n = ins_pimport_plan(plan, &nocc, &dup);
    seg(lx, yy, S(32), seg_t, 2, I.pk_mode, HX_II_MODE, 1);
    btn(x + w - S(18) - S(80), yy + S(3), S(80), S(26), LT("gui.hg_none"), HX_II_ALL, 0, BS_MINI, 1, NULL);
    btn(x + w - S(18) - S(168), yy + S(3), S(80), S(26), LT("gui.hg_all"), HX_II_ALL, 1, BS_MINI, 1, NULL);
    yy += S(40);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ipi_count"), nsel, nok, ipk_free_count(I.present));
    if (nok < d->n) {
        char t2[100];
        _snprintf_s(t2, sizeof t2, _TRUNCATE, LT("gui.ipi_invalid"), d->n - nok);
        strcat_s(t, sizeof t, " \xC2\xB7 ");
        strcat_s(t, sizeof t, t2);
    }
    htext1(HF_SMALL, t, lx, yy, w - S(36), S(22), HC_TEXT);
    yy += S(28);
    listh = max(S(120), y + h - S(58) - S(52) - yy);
    H.dlg_want = yy - y + d->n * rh + S(8) + S(52) + S(58);
    hfill(lx, yy, w - S(36), listh, HC_INPUT, 255, S(6));
    off = scroll_begin(SR_DLG, lx, yy, w - S(36), listh);
    cy = yy + S(4) - off;
    for (i = 0; i < d->n; i++) {
        const ipk_entry_t *e = &d->e[i];
        const int ry = cy + i * rh, cx = lx + S(10);
        int tx;
        if (ry + rh < yy || ry > yy + listh) continue;
        if (e->ok) check(cx, ry + (rh - S(26)) / 2, S(26), "", I.pk_sel[i], HX_II_ENT, i, 1, 0, HC_TEXT);
        else htext1(HF_BODY, "\xE2\x9C\x95", cx + S(2), ry, S(20), rh, HC_ERR);
        hfill(cx + S(30) - 1, ry + S(4) - 1, S(48) + 2, S(48) + 2, e->ok ? HC_LINE : HC_ERR, 255, 0);
        if (e->ok) ins_blit(&e->in, cx + S(30), ry + S(4), S(48));
        else hfill(cx + S(30), ry + S(4), S(48), S(48), HC_PANEL, 255, 0);
        tx = cx + S(90);
        htext1(HF_BODY, e->name, tx, ry + S(6), S(300), S(22), e->ok ? HC_TEXT : HC_MUTED);
        if (!e->ok) strcpy_s(t, sizeof t, LT(ipk_why_key(e->why)));
        else if (e->slot >= 0) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ipi_hint"), e->slot);
        else t[0] = 0;
        htext1(HF_TINY, t, tx, ry + S(28), S(300), S(20), e->ok ? HC_DIM : HC_ERR);
        if (e->ok && I.pk_sel[i]) { /* Ziel */
            const int dx = lx + w - S(36) - S(250);
            if (I.pk_mode == 1) {
                char l[100];
                const int s = I.pk_slot[i];
                if (s >= 0 && s < INSIG_SLOTS) ins_slot_label(s, l, sizeof l);
                else strcpy_s(l, sizeof l, "-");
                dropdown(dx, ry + (rh - S(32)) / 2, S(236), S(32), l, HX_II_SLOT, i, 1);
                if (s >= 0 && s < INSIG_SLOTS && I.present[s]) /* wird ersetzt */
                    htext1(HF_TINY, LT("gui.ipi_replace"), dx - S(110), ry, S(104), rh, HC_WARN);
            } else {
                if (plan[i] >= 0) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ipi_to"), plan[i]);
                else strcpy_s(t, sizeof t, LT("gui.ipi_nofree"));
                htext(HF_SMALL, t, dx, ry, S(236), rh, plan[i] >= 0 ? HC_OK : HC_WARN, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
            }
        }
        hline(lx + S(6), ry + rh - 1, w - S(48), 1, HC_LINE2);
    }
    scroll_end(SR_DLG, d->n * rh + S(8));
    yy += listh + S(8);
    if (dup >= 0) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ipi_dup"), dup);
    else if (nocc) _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ipi_occ"), nocc);
    else strcpy_s(t, sizeof t, LT(I.pk_mode ? "gui.ipi_note_pick" : "gui.ipi_note_free"));
    htext(HF_SMALL, t, lx, yy, w - S(36), S(40), dup >= 0 || nocc ? HC_WARN : HC_MUTED, DT_WORDBREAK);
    {
        char ok[80];
        _snprintf_s(ok, sizeof ok, _TRUNCATE, LT("gui.ipi_ok"), n);
        dlg_foot(x, y, w, h, ok, n > 0 && dup < 0, 0, n > 0 && dup < 0 ? NULL : dup >= 0 ? t : LT("gui.ipi_none"));
    }
}

/* ---------------------------------------------------------------- Klicks */

/* 1 = verarbeitet */
static int ins_click(int id, int arg)
{
    if (H.dlg == DLG_IEXPORT && (id == HX_D_OK || id == HX_D_CANCEL)) {
        if (id == HX_D_OK) {
            ins_edits_read();
            ins_pexport_do();
        } else {
            H.dlg = DLG_NONE;
            if (H.w) share_to_edits();
        }
        return 1;
    }
    if (H.dlg == DLG_IIMPORT && (id == HX_D_OK || id == HX_D_CANCEL)) {
        if (id == HX_D_OK) ins_pimport_do();
        else H.dlg = DLG_NONE;
        return 1;
    }
    switch (id) {
    case HX_I_CMD: ins_cmd(arg); return 1;
    case HX_I_SLOT:
        if (arg == I.slot || arg < 0 || arg >= INSIG_SLOTS) return 1;
        if (ins_dirty() && !leave_check(2, LV_CLICK, id, arg)) return 1;
        ins_load(arg);
        return 1;
    case HX_I_MARK:
    case HX_I_MARKALL: {
        static char m[300];
        int s;
        if (id == HX_I_MARK && arg >= 0 && arg < INSIG_SLOTS) I.mark[arg] = !I.mark[arg];
        if (id == HX_I_MARKALL)
            for (s = 0; s < INSIG_SLOTS; s++) I.mark[s] = (unsigned char)(arg && I.present[s] && !I.bad[s]);
        if (ins_marked()) _snprintf_s(m, sizeof m, _TRUNCATE, LT("gui.ins_st_marked"), ins_marked()); /* W936: Statuszeile */
        else strcpy_s(m, sizeof m, LT("gui.ins_st_marked0"));
        ins_status(m, 1);
        return 1;
    }
    case HX_I_PAL: if (arg >= 0 && arg < INSIG_NCOL) I.ed.col = arg; return 1;
    case HX_I_IMPMODE: ins_cmd(IDI_MODE0 + arg); return 1;
    case HX_I_CLEARSLOT: ins_clear_slot(); return 1;
    case HX_I_SLOTUNDO: ins_slot_undo(); return 1;
    case HX_I_REVERT: ins_revert(); ins_status("", 1); return 1;
    case HX_I_PEXPORT: ins_pexport_open(); return 1;
    case HX_I_PIMPORT: {
        wchar_t f[1024] = L"";
        if (g_ins_test_pack[0]) wcscpy_s(f, 1024, g_ins_test_pack);
        else if (!ins_file_dialog(0, f, 1024, 1)) return 1;
        ins_pimport_open(f);
        return 1;
    }
    case HX_II_ENT: if (arg >= 0 && arg < IPK_MAX) I.pk_sel[arg] = !I.pk_sel[arg]; return 1;
    case HX_II_ALL: {
        int i;
        for (i = 0; I.pk && i < I.pk->n; i++) I.pk_sel[i] = (unsigned char)(arg && I.pk->e[i].ok);
        return 1;
    }
    case HX_II_MODE: I.pk_mode = arg; return 1;
    case HX_I_CANVAS: return 1; /* Zeichnen laeuft ueber Maus-Nachrichten (ins_mouse) */
    }
    return 0;
}

/* ---------------------------------------------------------------- Zeichnen der Seite */

/* W936 (Nutzer 18.12. "buendiger mit Struktur"): die Seite besteht aus Karten mit festem Raster - Speichern-Leiste oben,
 * links Plaetze mit Pack-Leiste, rechts Werkzeug-Karten (Bild, Werkzeuge, Farben, Vorschau, Platz). Gleiche Knopfbreiten je
 * Reihe, buendige Kanten (letzte Spalte endet am Kartenrand), einheitliche Abstaende. */
#define INS_PAD S(12)  /* Innenabstand der Karten */
#define INS_GAP S(6)   /* Abstand im Raster */
#define INS_CGAP S(10) /* Abstand zwischen Karten */
#define INS_HEAD S(38) /* Titelzeile einer Karte */
#define INS_BH S(30)   /* Knopfhoehe in den Karten */

/* Knopf fuer Karten/Leisten: gesperrt flach auf dunklerem Grund (HC_PANEL waere auf der Karte unsichtbar), ohne Rahmen */
static void ins_btn(int x, int y, int w, int h, const char *t, int id, int arg, int style, int en, const char *tip)
{
    if (en) {
        btn(x, y, w, h, t, id, arg, style, 1, tip);
        return;
    }
    hfill(x, y, w, h, HC_INPUT, 255, S(6));
    htext(style == BS_PRIMARY ? HF_SEMI : style == BS_MINI ? HF_TINY : HF_SMALL, t, x + S(4), y, w - S(8), h, HC_DIM,
          DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);
    hit_add(x, y, w, h, id, arg, 0, tip);
}

/* Karte mit Titel; Rueckgabe Oberkante des Inhalts */
static int ins_card(int x, int y, int w, int h, const char *title)
{
    hcard(x, y, w, h);
    htext1(HF_SEMI, title, x + INS_PAD, y + S(9), w - INS_PAD * 2, S(22), HC_TEXT);
    return y + INS_HEAD;
}

/* Spalten fuer gleich breite Zellen: maxc, wenn jede Beschriftung passt, sonst halbiert (4 -> 2 -> 1) */
static int ins_cols(int iw, const char *const *lab, int n, int maxc)
{
    int c, i;
    for (c = maxc; c > 1; c /= 2) {
        const int cw = (iw - (c - 1) * INS_GAP) / c;
        for (i = 0; i < n && (!lab[i] || htw(HF_SEMI, lab[i]) + S(14) <= cw); i++) {
        }
        if (i == n) return c;
    }
    return 1;
}

/* Zelle i im Raster (cols Spalten, Zeilenhoehe bh); die letzte Spalte endet buendig am rechten Rand */
static void ins_cell(int x, int y, int iw, int cols, int i, int bh, int *cx, int *cy, int *cw)
{
    const int w = (iw - (cols - 1) * INS_GAP) / cols, c = i % cols;
    *cx = x + c * (w + INS_GAP);
    *cy = y + (i / cols) * (bh + INS_GAP);
    *cw = c == cols - 1 ? x + iw - *cx : w;
}

static int ins_rows_h(int n, int cols, int bh)
{
    return ((n + cols - 1) / cols) * (bh + INS_GAP) - INS_GAP;
}

/* Zustand des Platzes ("Slot 07 - saved") und seine Farbe */
static COLORREF ins_state_text(char *st, size_t cap)
{
    const int dirty = I.ed.imp_on || I.ed.dirty;
    _snprintf_s(st, cap, _TRUNCATE,
                LT(dirty ? "gui.ins_cur_dirty" : I.bad[I.slot] ? "gui.ins_cur_bad" : I.src ? "gui.ins_cur_saved" : "gui.ins_cur_new"),
                I.slot);
    return dirty ? HC_WARN : I.bad[I.slot] ? HC_ERR : HC_TEXT;
}

/* Speichern-Leiste (Karte ueber die ganze Breite, wie die Werkzeugleiste der Shops): Hauptknopf "Save to slot NN" ganz
 * rechts, davor "Save to another slot...", abgesetzt (Trennstrich) Undo slot change / Revert - Reihenfolge wie Weapon/Paint
 * shop (W922/W925). Stufen nach Breite:
 *   0: [Zustand ........ Undo  Revert | Save to another slot  Save to slot]
 *   1: Zustand steht in der Titelzeile; [Undo  Revert ............ Save to another slot  Save to slot]
 *   2: zwei Zeilen: [Zustand ........ Save to another slot  Save to slot], darunter Undo/Revert rechtsbuendig
 *   3: Zustand in der Titelzeile; zwei Zeilen wie 2 ohne Zustand
 * draw 0 = nur messen. Rueckgabe Hoehe, *mode = Stufe */
static int ins_savebar(int x, int y, int w, int draw, int *mode_out)
{
    const int run = ins_running(), bh = S(32), padx = S(14), pady = S(8), rgap = S(8), sep = S(21);
    char sv[80], st[160], tip[300];
    int ws, wsa, wr, wu, ga, gb, stw, rows, mode, h, by, bx;
    const COLORREF sc = ins_state_text(st, sizeof st);
    _snprintf_s(sv, sizeof sv, _TRUNCATE, LT("gui.ins_save_to"), I.slot);
    ws = btn_w(sv, BS_PRIMARY);
    wsa = max(S(150), htw(HF_SMALL, LT("gui.ins_saveas")) + S(44));
    wr = btn_w(LT("gui.ins_revert"), BS_NORMAL);
    wu = btn_w(LT("gui.ins_slotundo"), BS_NORMAL);
    ga = wu + rgap + wr;
    gb = wsa + rgap + ws;
    stw = htw(HF_SEMI, st);
    if (padx + stw + S(24) + ga + sep + gb + padx <= w) mode = 0, rows = 1;
    else if (padx + ga + S(24) + gb + padx <= w) mode = 1, rows = 1;
    else if (padx + stw + S(24) + gb + padx <= w) mode = 2, rows = 2;
    else mode = 3, rows = 2;
    if (mode_out) *mode_out = mode;
    h = pady * 2 + rows * bh + (rows - 1) * rgap;
    if (!draw) return h;
    hcard(x, y, w, h);
    hfill(x, y + S(8), S(4), h - S(16), sc == HC_TEXT ? HC_ACC : sc, 255, S(2));
    by = y + pady;
    if (mode == 0 || mode == 2) htext1(HF_SEMI, st, x + padx, by, stw + S(4), bh, sc);
    /* Speichern (rechts) */
    {
        const char *stip = run ? LT("gui.ins_st_running") : I.ed.imp_on ? LT("gui.ins_lv_impnote") : LT("gui.ins_save_tip");
        const char *atip = run ? LT("gui.ins_st_running") : I.ed.imp_on ? LT("gui.ins_lv_impnote") : LT("gui.ins_saveas_tip");
        bx = x + w - padx - ws;
        ins_btn(bx, by, ws, bh, sv, HX_I_CMD, IDI_SAVE, BS_PRIMARY, !run && !I.ed.imp_on && (I.ed.dirty || !I.src), stip);
        bx -= wsa + rgap;
        dropdown(bx, by, wsa, bh, LT("gui.ins_saveas"), HX_I_SAVEAS, 0, !run && !I.ed.imp_on);
        if (H.nhit > 0 && H.hit[H.nhit - 1].id == HX_I_SAVEAS) H.hit[H.nhit - 1].tip = atip;
    }
    /* Undo/Revert (sekundaer): 0 abgesetzt links davon, 1 links am Rand, 2/3 eine Zeile tiefer rechtsbuendig */
    if (mode == 0) {
        bx -= sep;
        hfill(bx + sep / 2, by + S(6), 1, bh - S(12), HC_LINE, 255, 0);
        bx -= ga;
    } else if (mode == 1) {
        bx = x + padx + S(6);
    } else {
        by += bh + rgap;
        bx = x + w - padx - ga;
    }
    if (I.nstep) _snprintf_s(tip, sizeof tip, _TRUNCATE, LT("gui.ins_slotundo_tip"), I.step[I.nstep - 1].label);
    else strcpy_s(tip, sizeof tip, LT("gui.ins_st_undo_empty"));
    ins_btn(bx, by, wu, bh, LT("gui.ins_slotundo"), HX_I_SLOTUNDO, 0, BS_NORMAL, I.nstep > 0 && !run, tip);
    ins_btn(bx + wu + rgap, by, wr, bh, LT("gui.ins_revert"), HX_I_REVERT, 0, BS_NORMAL, ins_dirty() && I.src, LT("gui.ins_revert_tip"));
    return h;
}

/* Leiste "Packs" ueber dem Platz-Raster (W936, Nutzer: "Wo erstelle ich aus mehreren Insignias ein Pack?"): Titel + Alle/Keine,
 * ohne Auswahl ein Hinweis auf die Haken, mit Auswahl Zaehler + kurzer Satz (gleiche Hoehe in beiden Faellen - das Raster
 * springt nicht), "Export selected as pack..." (aus ohne Auswahl, Tooltip sagt warum; zu schmal: Kurzform), "Import pack...".
 * draw 0 = nur messen. Rueckgabe Hoehe */
static int ins_packbar(int x, int y, int w, int nm, int nsaved, int draw)
{
    const int ip = S(10), iw = w - ip * 2, bh = INS_BH, mb = S(24);
    const int mw = max(S(50), max(btn_w(LT("gui.hg_all"), BS_MINI), btn_w(LT("gui.hg_none"), BS_MINI)));
    const int one = htw(HF_SEMI, LT("gui.ins_pk_title")) + S(10) + mw * 2 + S(6) <= iw; /* Titel und Alle/Keine in einer Zeile */
    const char *hint = LT("gui.ins_pk_hint"), *hint2 = LT("gui.ins_pk_hint2"), *ex = LT("gui.ins_pexport");
    char cnt[160];
    int hint_h, cnt_h, side, h, cy, bw;
    _snprintf_s(cnt, sizeof cnt, _TRUNCATE, LT("gui.ins_h_marked"), nm);
    cnt_h = hth(HF_SMALL, cnt, iw);
    hint_h = max(hth(HF_TINY, hint, iw), cnt_h + hth(HF_TINY, hint2, iw));
    bw = (iw - INS_GAP) / 2;
    side = bw >= max(btn_w(ex, BS_NORMAL), btn_w(LT("gui.ins_pimport"), BS_NORMAL));
    if (!side && btn_w(ex, BS_NORMAL) > iw) ex = LT("gui.ins_pexport_s");
    h = ip + mb + S(6) + (one ? 0 : mb + S(6)) + hint_h + S(10) + (side ? bh : bh * 2 + INS_GAP) + ip;
    if (!draw) return h;
    hfill(x, y, w, h, RGB(0x1a, 0x22, 0x30), 255, S(7));
    hring(x, y, w, h, RGB(0x2b, 0x3a, 0x52), 255, S(7), 1);
    cy = y + ip;
    htext1(HF_SEMI, LT("gui.ins_pk_title"), x + ip, cy, one ? iw - mw * 2 - S(12) : iw, mb, HC_TEXT);
    if (!one) cy += mb + S(6);
    ins_btn(x + w - ip - mw * 2 - S(6), cy, mw, mb, LT("gui.hg_all"), HX_I_MARKALL, 1, BS_MINI, nsaved > 0, LT("gui.ins_markall_tip"));
    ins_btn(x + w - ip - mw, cy, mw, mb, LT("gui.hg_none"), HX_I_MARKALL, 0, BS_MINI, nm > 0, LT("gui.ins_marknone_tip"));
    cy += mb + S(6);
    if (nm) {
        htext(HF_SMALL, cnt, x + ip, cy, iw, cnt_h, HC_ACC2, DT_WORDBREAK);
        htext(HF_TINY, hint2, x + ip, cy + cnt_h, iw, hint_h - cnt_h, HC_MUTED, DT_WORDBREAK);
    } else {
        htext(HF_TINY, hint, x + ip, cy, iw, hint_h, RGB(0xb9, 0xcb, 0xe4), DT_WORDBREAK);
    }
    cy += hint_h + S(10);
    if (!side) bw = iw;
    ins_btn(x + ip, cy, bw, bh, ex, HX_I_PEXPORT, 0, BS_NORMAL, nm > 0, LT(nm ? "gui.ins_pexport_tip" : "gui.ins_pexport_none"));
    if (side) ins_btn(x + w - ip - bw, cy, bw, bh, LT("gui.ins_pimport"), HX_I_PIMPORT, 0, BS_NORMAL, 1, LT("gui.ins_pimport_tip"));
    else ins_btn(x + ip, cy + bh + INS_GAP, bw, bh, LT("gui.ins_pimport"), HX_I_PIMPORT, 0, BS_NORMAL, 1, LT("gui.ins_pimport_tip"));
    return h;
}

static void ins_slots_card(int x, int y, int w, int h)
{
    const int tw = S(58), th = S(76), pad = S(10), nm = ins_marked();
    int cols, s, off, cy, gy, gh, nsaved = 0, ph, gx, full, rows;
    char t[200];
    hcard(x, y, w, h);
    for (s = 0; s < INSIG_SLOTS; s++) nsaved += I.present[s];
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.ins_h_nsaved"), nsaved);
    htext1(HF_SEMI, LT("gui.ins_h_slots"), x + INS_PAD, y + S(9), w / 2, S(22), HC_TEXT);
    htext(HF_TINY, t, x + w / 2, y + S(9), w / 2 - INS_PAD, S(22), HC_MUTED, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    cols = max(1, (w - pad * 2 - S(8)) / tw);
    rows = (INSIG_SLOTS + cols - 1) / cols;
    gx = x + (w - S(8) - cols * tw) / 2; /* Raster mittig (gleiche Raender links/rechts, Platz fuer den Rollbalken) */
    ph = ins_packbar(x + pad, y, w - pad * 2, nm, nsaved, 0);
    /* wenig Hoehe (z. B. 150 %): Pack-Leiste und Raster scrollen gemeinsam, sonst bliebe vom Raster keine ganze Zeile */
    full = h - INS_HEAD - ph - S(14) < th * 3 / 2;
    if (full) {
        gy = y + INS_HEAD;
        gh = y + h - gy - S(6);
        off = scroll_begin(SR_ISLOTS, x + S(4), gy, w - S(8), gh);
        ph = ins_packbar(x + pad, gy - off, w - pad - S(16), nm, nsaved, 1); /* rechts frei fuer den Rollbalken */
        cy = gy - off + ph + S(8);
    } else {
        ins_packbar(x + pad, y + INS_HEAD, w - pad * 2, nm, nsaved, 1);
        gy = y + INS_HEAD + ph + S(8);
        gh = y + h - gy - S(6);
        off = scroll_begin(SR_ISLOTS, x + S(4), gy, w - S(8), gh);
        cy = gy - off;
    }
    for (s = 0; s < INSIG_SLOTS; s++) {
        const int tx = gx + (s % cols) * tw, ty = cy + (s / cols) * th, bx = tx + (tw - S(48)) / 2, cur = s == I.slot;
        const int hot = is_hot(HX_I_SLOT, s);
        if (ty + th < gy || ty > gy + gh) continue;
        if (cur || hot) hfill(tx + S(1), ty, tw - S(2), th - S(2), cur ? HC_ROWSEL : HC_HOVER, 255, S(6));
        if (I.present[s] && !I.bad[s]) {
            hfill(bx - 1, ty + S(4) - 1, S(48) + 2, S(48) + 2, HC_LINE, 255, 0);
            ins_blit(cur && I.init ? &I.ed.cur : &I.thumb[s], bx, ty + S(4), S(48));
        } else if (I.bad[s]) {
            hfill(bx, ty + S(4), S(48), S(48), RGB(0x3a, 0x18, 0x16), 255, 0);
            hring(bx, ty + S(4), S(48), S(48), HC_ERR, 255, 0, 1);
            htext(HF_H3, "!", bx, ty + S(4), S(48), S(48), HC_ERR, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        } else {
            if (cur && I.init && I.ed.dirty) ins_blit(&I.ed.cur, bx, ty + S(4), S(48)); /* neu gezeichnet, noch nicht gespeichert */
            else htext(HF_MINI, LT("gui.ins_tile_empty"), bx, ty + S(4), S(48), S(48), HC_DIM, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            hdash(bx, ty + S(4), S(48), S(48), HC_LINE);
        }
        if (cur) hring(bx - S(3), ty + S(1), S(54), S(54), HC_ACC, 255, S(3), 2);
        _snprintf_s(t, sizeof t, _TRUNCATE, "%02d%s", s, cur && ins_dirty() ? " *" : "");
        htext(HF_TINY, t, tx, ty + S(54), tw, S(18), cur ? HC_TEXT : HC_MUTED, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
        _snprintf_s(t, sizeof t, _TRUNCATE,
                    LT(I.bad[s] ? "gui.ins_tile_tip_bad" : I.present[s] ? "gui.ins_tile_tip_saved" : "gui.ins_tile_tip_empty"), s);
        hit_add(tx, ty, tw, th - S(2), HX_I_SLOT, s, 1, t);
        if (I.present[s] && !I.bad[s]) { /* Haken fuer den Pack-Export (in der Kachel, oben links) */
            const int cb = S(16), cx = tx + S(3), cyy = ty + S(2);
            hfill(cx, cyy, cb, cb, I.mark[s] ? HC_ACC : HC_INPUT, 255, S(4));
            hring(cx, cyy, cb, cb, is_hot(HX_I_MARK, s) ? HC_SEL : HC_LINE, 255, S(4), 1);
            if (I.mark[s]) {
                int i;
                for (i = 0; i < S(3); i++) hfill(cx + S(4) + i, cyy + S(8) + i, S(2), S(2), RGB(0x1a, 0x12, 0x05), 255, 0);
                for (i = 0; i < S(7); i++) hfill(cx + S(7) + i, cyy + S(10) - i, S(2), S(2), RGB(0x1a, 0x12, 0x05), 255, 0);
            }
            hit_add(cx, cyy, cb, cb, HX_I_MARK, s, 1, LT("gui.ins_mark_tip"));
        }
    }
    scroll_end(SR_ISLOTS, (full ? ph + S(8) : 0) + rows * th);
}

static void ins_canvas(int x, int y, int w, int h)
{
    const insig_t *in = ied_shown(&I.ed);
    int side = min(w, h), z, k;
    z = max(2, side / INSIG_W);
    side = z * INSIG_W;
    x += max(0, (w - side) / 2);
    I.cv.left = x;
    I.cv.top = y;
    I.cv.right = x + side;
    I.cv.bottom = y + side;
    hfill(x - S(2), y - S(2), side + S(4), side + S(4), I.ed.imp_on ? HC_ACC : HC_LINE, 255, 0);
    ins_blit(in, x, y, side);
    if (I.ed.grid && z >= 4) { /* Raster: feine Linien, jede 8. etwas heller */
        for (k = 1; k < INSIG_W; k++) {
            const int p = x + k * z;
            const COLORREF gc = (k % 8) ? RGB(32, 36, 44) : RGB(96, 104, 120);
            hfill(p, y, 1, side, gc, 255, 0);
            hfill(x, y + k * z, side, 1, gc, 255, 0);
        }
    }
    hit_add(x, y, side, side, HX_I_CANVAS, 0, !I.ed.imp_on, NULL);
    if (I.ed.imp_on) htext(HF_SMALL, LT("gui.ins_imp_on"), x, y + side + S(8), side, S(44), HC_ACC2, DT_WORDBREAK);
    else if (hth(HF_TINY, LT("gui.ins_keys"), side) <= S(40)) /* Tastenhinweis nur, wenn er ganz passt (sonst Tooltip) */
        htext(HF_TINY, LT("gui.ins_keys"), x, y + side + S(8), side, S(40), HC_DIM, DT_WORDBREAK);
    if (!I.ed.imp_on) hit_add(x, y + side + S(4), side, S(44), HX_TIP, 0, 1, LT("gui.ins_keys"));
}

/* Werkzeug-Karten der rechten Spalte (W936): Bild | Import-Vorschau | Werkzeuge | Farben | Vorschau | Platz. Jede Karte hat
 * Titel, Innenabstand INS_PAD und ein Raster gleich breiter Zellen (4 Spalten, schmal 2). Rueckgabe Gesamthoehe */
static int ins_tools(int x, int y, int w)
{
    static const char *const kTool[IED_T_N] = { "gui.ins_t_pen", "gui.ins_t_erase", "gui.ins_t_fill", "gui.ins_t_pick",
                                                "gui.ins_t_line", "gui.ins_t_rect", "gui.ins_t_elli" };
    static const char *const kKey[IED_T_N + 1] = { "P", "E", "F", "I", "L", "R", "O", "G" };
    static const char *mode_t[3];
    const int bh = INS_BH, run = ins_running(), busy = ins_dirty(), cur_ok = I.present[I.slot] && !I.bad[I.slot];
    const int iw = w - INS_PAD * 2, ix = x + INS_PAD;
    int cy = y, k, ch, cx, cyy, cw, top, cols;
    char t[200];
    static char ktip[IED_T_N + 1][80];
    /* Bild: Import / Export, zwei gleich breite Zellen */
    {
        const char *lab[2];
        lab[0] = LT("gui.ins_import");
        lab[1] = LT("gui.ins_export");
        cols = ins_cols(iw, lab, 2, 2);
        ch = INS_HEAD + ins_rows_h(2, cols, bh) + INS_PAD;
        top = ins_card(x, cy, w, ch, LT("gui.ins_sec_image"));
        ins_cell(ix, top, iw, cols, 0, bh, &cx, &cyy, &cw);
        ins_btn(cx, cyy, cw, bh, lab[0], HX_I_CMD, IDI_IMPORT, BS_NORMAL, 1, LT("gui.ins_import_tip"));
        ins_cell(ix, top, iw, cols, 1, bh, &cx, &cyy, &cw);
        ins_btn(cx, cyy, cw, bh, lab[1], HX_I_CMD, IDI_EXPORT, BS_NORMAL, !I.ed.imp_on, LT("gui.ins_export_tip"));
        cy += ch + INS_CGAP;
    }
    if (I.ed.imp_on) { /* Import-Vorschau: Modus, Farben, Regler, Uebernehmen/Verwerfen */
        const int lw = max(htw(HF_SMALL, LT("gui.ins_con")), htw(HF_SMALL, LT("gui.ins_bri"))) + S(14);
        const char *lab[2];
        lab[0] = LT("gui.ins_imp_ok");
        lab[1] = LT("gui.ins_imp_no");
        mode_t[0] = LT("gui.ins_mode_auto");
        mode_t[1] = LT("gui.ins_mode_logo");
        mode_t[2] = LT("gui.ins_mode_photo");
        cols = ins_cols(iw, lab, 2, 2);
        ch = INS_HEAD + bh + S(8) + S(26) * 2 + S(6) + 2 * (bh + INS_GAP) + S(6) + ins_rows_h(2, cols, S(34)) + INS_PAD;
        top = ins_card(x, cy, w, ch, LT("gui.ins_sec_imp"));
        seg(ix, top, bh, mode_t, 3, I.ed.imp_mode, HX_I_IMPMODE, 1);
        top += bh + S(8);
        top += check(ix, top, iw, LT("gui.ins_ownpal"), I.ed.imp_own, HX_I_CMD, IDI_OWNPAL, 1, 0, HC_TEXT);
        top += check(ix, top, iw, LT("gui.ins_sharp"), I.ed.imp_sharp, HX_I_CMD, IDI_SHARP, 1, 0, HC_TEXT) + S(6);
        for (k = 0; k < 2; k++) {
            _snprintf_s(t, sizeof t, _TRUNCATE, (k ? I.ed.imp_bri : I.ed.imp_con) > 0 ? "+%d" : "%d", k ? I.ed.imp_bri : I.ed.imp_con);
            htext1(HF_SMALL, LT(k ? "gui.ins_bri" : "gui.ins_con"), ix, top, lw, bh, HC_MUTED);
            dropdown(ix + lw, top, min(S(120), iw - lw), bh, t, HX_I_IMPSL, k, 1);
            top += bh + INS_GAP;
        }
        top += S(6);
        ins_cell(ix, top, iw, cols, 0, S(34), &cx, &cyy, &cw);
        ins_btn(cx, cyy, cw, S(34), lab[0], HX_I_CMD, IDI_IMP_OK, BS_PRIMARY, 1, NULL);
        ins_cell(ix, top, iw, cols, 1, S(34), &cx, &cyy, &cw);
        ins_btn(cx, cyy, cw, S(34), lab[1], HX_I_CMD, IDI_IMP_NO, BS_NORMAL, 1, NULL);
        cy += ch + INS_CGAP;
    } else { /* Werkzeuge: 8 Zeichen-Werkzeuge + 8 Bearbeiten-Zellen (die letzten zwei je zwei Pfeile), gleiches Raster */
        const char *lab[16];
        int c2, cols2;
        for (k = 0; k < IED_T_N; k++) lab[k] = LT(kTool[k]);
        lab[7] = LT("gui.ins_grid");
        lab[8] = LT("gui.ins_undo");
        lab[9] = LT("gui.ins_redo");
        lab[10] = LT("gui.ins_fliph");
        lab[11] = LT("gui.ins_flipv");
        lab[12] = LT("gui.ins_rot");
        lab[13] = LT("gui.ins_clear");
        lab[14] = lab[15] = NULL; /* Pfeile */
        /* Spalten je Gruppe (4, schmal 2): eine 2er-Zelle deckt genau zwei 4er-Zellen samt Abstand - Kanten bleiben buendig */
        cols = ins_cols(iw, lab, 8, 4);
        cols2 = min(cols, ins_cols(iw, lab + 8, 8, 4));
        ch = INS_HEAD + ins_rows_h(8, cols, bh) + S(17) + ins_rows_h(8, cols2, bh) + INS_PAD;
        top = ins_card(x, cy, w, ch, LT("gui.ins_tools"));
        for (k = 0; k < 8; k++) {
            const int on = k < IED_T_N ? I.ed.tool == k : I.ed.grid;
            _snprintf_s(ktip[k], sizeof ktip[k], _TRUNCATE, LT("gui.ins_key_tip"), kKey[k]);
            ins_cell(ix, top, iw, cols, k, bh, &cx, &cyy, &cw);
            ins_btn(cx, cyy, cw, bh, lab[k], HX_I_CMD, k < IED_T_N ? IDI_TOOL0 + k : IDI_GRID, on ? BS_PRIMARY : BS_NORMAL, 1, ktip[k]);
        }
        top += ins_rows_h(8, cols, bh) + S(8);
        hfill(ix, top, iw, 1, HC_LINE, 255, 0);
        top += S(9);
        {
            static const int kCmd[6] = { IDI_UNDO, IDI_REDO, IDI_FLIPH, IDI_FLIPV, IDI_ROT, IDI_CLEAR };
            const int en[6] = { I.ed.nu > 0, I.ed.nr > 0, 1, 1, 1, 1 };
            for (k = 0; k < 6; k++) {
                ins_cell(ix, top, iw, cols2, k, bh, &cx, &cyy, &cw);
                ins_btn(cx, cyy, cw, bh, lab[8 + k], HX_I_CMD, kCmd[k], BS_NORMAL, en[k], k == 5 ? LT("gui.ins_clear_tip") : NULL);
            }
            for (k = 0; k < 2; k++) { /* Pfeile: Zelle 7 = links/rechts, Zelle 8 = hoch/runter */
                static const char *const kA[4] = { "\xE2\x86\x90", "\xE2\x86\x92", "\xE2\x86\x91", "\xE2\x86\x93" };
                static const int kS[4] = { IDI_SHL, IDI_SHR, IDI_SHU, IDI_SHD };
                ins_cell(ix, top, iw, cols2, 6 + k, bh, &cx, &cyy, &cw);
                c2 = (cw - S(4)) / 2;
                ins_btn(cx, cyy, c2, bh, kA[k * 2], HX_I_CMD, kS[k * 2], BS_NORMAL, 1, LT("gui.ins_shift_tip"));
                ins_btn(cx + cw - c2, cyy, c2, bh, kA[k * 2 + 1], HX_I_CMD, kS[k * 2 + 1], BS_NORMAL, 1, LT("gui.ins_shift_tip"));
            }
        }
        cy += ch + INS_CGAP;
    }
    /* Farben: 2 x 8 Felder ueber die ganze Innenbreite, gewaehlt = Akzentrahmen, Feld 0 = Grund; R/G/B als drei Zellen */
    {
        const insig_t *in = ied_shown(&I.ed);
        const char *hint = LT("gui.ins_colours_hint"), *rh = LT("gui.ins_rgb_hint");
        const int sw = (iw - 7 * INS_GAP) / 8, sh = S(26), hh = hth(HF_TINY, hint, iw), rhh = hth(HF_TINY, rh, iw);
        static const char *const kL[3] = { "R", "G", "B" };
        const uint32_t c = I.ed.cur.pal[I.ed.col];
        ch = INS_HEAD + hh + S(8) + 2 * (sh + INS_GAP) + S(4) + bh + S(6) + rhh + INS_PAD;
        top = ins_card(x, cy, w, ch, LT("gui.ins_colours"));
        htext(HF_TINY, hint, ix, top - S(4), iw, hh, HC_DIM, DT_WORDBREAK);
        top += hh + S(4);
        for (k = 0; k < INSIG_NCOL; k++) {
            const int px = ix + (k % 8) * (sw + INS_GAP), py = top + (k / 8) * (sh + INS_GAP);
            const int pw = k % 8 == 7 ? ix + iw - px : sw; /* letzte Spalte buendig */
            const uint32_t pc = in->pal[k];
            hfill(px - S(2), py - S(2), pw + S(4), sh + S(4), k == I.ed.col ? HC_ACC : HC_LINE, 255, S(3));
            hfill(px, py, pw, sh, RGB((pc >> 16) & 0xFF, (pc >> 8) & 0xFF, pc & 0xFF), 255, 0);
            if (k == 0)
                htext(HF_MINI, LT("gui.ins_bg"), px, py, pw, sh, ((pc >> 8) & 0xFF) > 140 ? RGB(0, 0, 0) : RGB(255, 255, 255),
                      DT_SINGLELINE | DT_VCENTER | DT_CENTER);
            hit_add(px, py, pw, sh, HX_I_PAL, k, 1, k == 0 ? LT("gui.ins_bg_tip") : NULL);
        }
        top += 2 * (sh + INS_GAP) + S(4);
        for (k = 0; k < 3; k++) {
            ins_cell(ix, top, iw, 3, k, bh, &cx, &cyy, &cw);
            _snprintf_s(t, sizeof t, _TRUNCATE, "%u", (c >> (k == 0 ? 16 : k == 1 ? 8 : 0)) & 0xFF);
            htext1(HF_SMALL, kL[k], cx, cyy, S(14), bh, HC_MUTED);
            dropdown(cx + S(18), cyy, cw - S(18), bh, t, HX_I_RGB, k, !I.ed.imp_on);
        }
        top += bh + S(6);
        htext(HF_TINY, rh, ix, top, iw, rhh, HC_DIM, DT_WORDBREAK);
        cy += ch + INS_CGAP;
    }
    /* Vorschau 1:1 und 2x (echte Bildschirmpixel) */
    {
        const insig_t *in = ied_shown(&I.ed);
        ch = INS_HEAD + INSIG_H * 2 + INS_PAD;
        top = ins_card(x, cy, w, ch, LT("gui.ins_preview"));
        hfill(ix - 1, top - 1, INSIG_W + 2, INSIG_H + 2, HC_LINE, 255, 0);
        ins_blit(in, ix, top, INSIG_W);
        hfill(ix + INSIG_W + S(12) - 1, top - 1, INSIG_W * 2 + 2, INSIG_H * 2 + 2, HC_LINE, 255, 0);
        ins_blit(in, ix + INSIG_W + S(12), top, INSIG_W * 2);
        cy += ch + INS_CGAP;
    }
    /* Platz: Copy to | Swap with, darunter Clear slot (rot) in der ersten Zelle, Hinweis */
    {
        const int en = cur_ok && !busy && !run, en2 = I.present[I.slot] && !busy && !run; /* Tauschen/Leeren auch beschaedigt */
        const char *why = run ? LT("gui.ins_st_running") : busy ? LT("gui.ins_slot_busy_tip") : !cur_ok ? LT("gui.ins_slot_none_tip") : NULL;
        const char *why2 = run ? LT("gui.ins_st_running") : busy ? LT("gui.ins_slot_busy_tip") : !I.present[I.slot] ? LT("gui.ins_slot_none_tip") : NULL;
        const char *lab[3];
        const int nh = hth(HF_TINY, LT("gui.ins_slot_note"), iw);
        lab[0] = LT("gui.ins_copyto");
        lab[1] = LT("gui.ins_swap");
        lab[2] = LT("gui.ins_clearslot");
        cols = ins_cols(iw - S(30), lab, 3, 2); /* Auswahlfelder: Pfeil rechts braucht Platz */
        ch = INS_HEAD + ins_rows_h(cols == 2 ? 4 : 3, cols, bh) + S(10) + nh + INS_PAD;
        top = ins_card(x, cy, w, ch, LT("gui.ins_sec_slot"));
        ins_cell(ix, top, iw, cols, 0, bh, &cx, &cyy, &cw);
        dropdown(cx, cyy, cw, bh, lab[0], HX_I_COPY, 0, en);
        if (H.nhit > 0) H.hit[H.nhit - 1].tip = why ? why : LT("gui.ins_copy_tip"); /* 18.12.: Tooltip am Feld selbst (keine HX_TIP-Flaeche darueber) */
        ins_cell(ix, top, iw, cols, 1, bh, &cx, &cyy, &cw);
        dropdown(cx, cyy, cw, bh, lab[1], HX_I_SWAP, 0, en2);
        if (H.nhit > 0) H.hit[H.nhit - 1].tip = why2 ? why2 : LT("gui.ins_swap_tip");
        ins_cell(ix, top, iw, cols, 2, bh, &cx, &cyy, &cw);
        ins_btn(cx, cyy, cw, bh, lab[2], HX_I_CLEARSLOT, 0, BS_DANGER, en2, why2 ? why2 : LT("gui.ins_clearslot_tip"));
        top += ins_rows_h(cols == 2 ? 4 : 3, cols, bh) + S(10);
        htext(HF_TINY, LT("gui.ins_slot_note"), ix, top, iw, nh, HC_DIM, DT_WORDBREAK);
        cy += ch;
    }
    return cy - y;
}

static void view_insig(int x, int y, int w, int h)
{
    int yy, cl, cr, cm, bodyh, tw, k, bar, mode;
    ins_ensure();
    if (!I.init) return;
    /* Kopf: Titel (schmal: daneben der Zustand des Platzes); Einleitung rechts neben dem Titel bzw. darunter (nur bei genug
     * Hoehe, sonst Tooltip am Titel); Speichern-Leiste */
    tw = htw(HF_H2, LT("gui.hg_tab_insig"));
    htext1(HF_H2, LT("gui.hg_tab_insig"), x, y, tw + S(4), S(28), HC_TEXT);
    yy = y + S(36);
    bar = ins_savebar(x, yy, w, 0, &mode);
    if (mode == 1 || mode == 3) { /* Zustand in der Titelzeile */
        char st[160];
        const COLORREF sc = ins_state_text(st, sizeof st);
        htext1(HF_SEMI, st, x + tw + S(16), y, w - tw - S(16), S(28), sc == HC_TEXT ? HC_MUTED : sc);
    }
    {
        const int lx = mode ? x : x + tw + S(20), lw = mode ? w : w - tw - S(20), lh = hth(HF_SMALL, LT("gui.ins_h_lead"), lw);
        /* Einleitung: breit (Stufe 0) rechts neben dem Titel, sonst darunter */
        if (h - (mode ? lh + S(8) : max(0, lh - S(26))) - S(36) - bar >= S(420)) {
            htextw(HF_SMALL, LT("gui.ins_h_lead"), lx, mode ? yy : y + S(3), lw, HC_MUTED);
            yy = mode ? yy + lh + S(8) : max(yy, y + S(3) + lh + S(10));
        } else { /* Hinweis am Titel (Maus darueber) */
            hit_add(x, y, tw + S(4), S(28), HX_TIP, 0, 1, LT("gui.ins_h_lead"));
        }
    }
    yy += ins_savebar(x, yy, w, 1, NULL) + S(12);
    bodyh = y + h - yy;
    /* Spalten: Plaetze | Zeichenflaeche | Werkzeuge (scrollt) */
    cl = max(S(210), min(S(290), w * 26 / 100)); /* 210: Pack-Leiste mit Titel + Alle/Keine passt auch bei 150 % */
    cr = max(S(250), min(S(420), w * 34 / 100));
    cm = w - cl - cr - S(32);
    {
        const int side = min(cm, bodyh - S(48)), z = max(2, side / INSIG_W), need = z * INSIG_W;
        if (cm > need) { /* Rest an die rechte Spalte (hoechstens 460) */
            k = min(cm - need, S(460) - cr);
            if (k > 0) cr += k, cm -= k;
        }
    }
    ins_slots_card(x, yy, cl, bodyh);
    ins_canvas(x + cl + S(16), yy, cm, bodyh - S(48));
    {
        const int rx = x + w - cr, off = scroll_begin(SR_ITOOLS, rx, yy, cr, bodyh);
        const int ch = ins_tools(rx, yy - off, cr - S(12));
        scroll_end(SR_ITOOLS, ch + S(4));
    }
}

/* ---------------------------------------------------------------- Rueckfrage (Shop 2), Schluessel, Selbsttest */

static void ins_leave_text(char *name, size_t cap)
{
    _snprintf_s(name, cap, _TRUNCATE, LT("gui.ins_lv_name"), I.slot);
}

static int ins_cur_slot(void)
{
    return I.slot;
}

static int ins_can_save(void) /* Rueckfrage "Save to slot": nicht mit offener Import-Vorschau */
{
    return I.init && !I.ed.imp_on;
}

static void ins_on_activate(void)
{
    if (I.init && !I.demo && H.tab == TAB_INSIG) ins_rescan();
}

/* W575: Tastenkuerzel der Seite Insignia (Nachrichtenschleife, nur das Hangarfenster selbst, nicht in Textfeldern). */
static HACCEL s_ins_acc;
int hangar_key(MSG *m)
{
    if (!H.w || m->hwnd != H.w || m->message != WM_KEYDOWN || H.tab != TAB_INSIG || H.dlg != DLG_NONE || H.dd_open) return 0;
    if (!s_ins_acc) s_ins_acc = insig_acc_create();
    return s_ins_acc && TranslateAcceleratorW(H.w, s_ins_acc, m) ? 1 : 0;
}

/* Hangar auf der Seite Insignia oeffnen und den Import-Dialog fuer dieses Pack zeigen (Mods > Library "Apply"). */
int hangar_insig_pack(const wchar_t *path)
{
    hangar_open(HANGAR_TAB_INSIG, NULL);
    if (!H.w && !H.shot) return IPK_E_IO;
    H.dd_open = 0;
    H.dlg = DLG_NONE; /* offene Rueckfrage/Dialog: der Import-Dialog ersetzt ihn (nichts wird geschrieben) */
    H.lv.on = 0;
    H.tab = TAB_INSIG;
    {
        const int rc = ins_pimport_open(path);
        hg_invalidate();
        return rc;
    }
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_gui_hangar_insig_test.inc"
#endif

/* --insig-shot (Bilder): Hangar auf der Seite Insignia offscreen mit Beispielplaetzen; state: edit | import |
 * import_logo | export | pack (Import-Dialog mit erzeugtem Pack). Datei <out>/w928_insignia_<state>_<lang>_<dpi>.png */
int insig_shot(const char *state, const char *out_dir, const char *lang, int dpi)
{
    char path[1200];
    int rc, W = MulDiv(1366, dpi, 96), Hh = MulDiv(768, dpi, 96);
    const char *st = state && state[0] ? state : "edit";
    { /* Pruefbilder: echte Fenstergroesse in Pixeln (z. B. 1366x728 bei 144 dpi = Arbeitsflaeche 1366 x 768 bei 150 %) */
        char px[40];
        int pw, ph;
        if (u8_GetEnv("SB_INSIG_SHOT_PX", px, sizeof px) > 0 && sscanf_s(px, "%dx%d", &pw, &ph) == 2 && pw >= 640 && ph >= 400 &&
            pw <= 8000 && ph <= 5000)
            W = pw, Hh = ph;
    }
#if SB_LAUNCHER_SELFTEST
    g_ins_test_hdd[0] = 0; /* Bilder nach einem Selbsttest-Fall: Beispielplaetze statt Test-HDD */
#endif
    hangar_render_off(TAB_INSIG, NULL, W, Hh, dpi, NULL);
    if (I.init) ins_state_reset();
    ins_ensure(); /* Beispielplaetze (H.shot, keine Test-HDD) */
    if (strcmp(st, "nomark") != 0) I.mark[0] = I.mark[2] = I.mark[3] = 1; /* W936: nomark = Pack-Leiste mit Hinweis */
    if (strcmp(st, "help") == 0) H.dlg = DLG_HELP; /* W936: Hilfe mit dem Insignia-Punkt */
    if (strncmp(st, "import", 6) == 0) {
        static uint32_t img[200 * 120];
        const int logo = strcmp(st, "import_logo") == 0, iw = logo ? 200 : 160, ih = 120;
        uint32_t *px = (uint32_t *)malloc((size_t)iw * ih * 4);
        if (logo) insig_test_logo(img, 0);
        else insig_test_photo(img);
        if (px) {
            memcpy(px, img, (size_t)iw * ih * 4);
            ied_import_start(&I.ed, px, iw, ih, L"");
            ins_imp_status();
        }
    } else if (strcmp(st, "export") == 0) {
        ins_pexport_open();
    } else if (strcmp(st, "pack") == 0) {
        int i;
        if (!I.pk) I.pk = (ipk_doc_t *)calloc(1, sizeof(ipk_doc_t));
        if (I.pk) {
            memset(I.pk, 0, sizeof *I.pk);
            strcpy_s(I.pk->name, sizeof I.pk->name, "Iron Lions emblems");
            strcpy_s(I.pk->author, sizeof I.pk->author, "Example");
            strcpy_s(I.pk->desc, sizeof I.pk->desc, "Six squad insignias for a clan night.");
            for (i = 0; i < 6; i++) {
                ipk_entry_t *e = &I.pk->e[I.pk->n++];
                e->in = I.thumb[i % 4];
                e->ok = i != 4;
                e->why = i == 4 ? IPK_W_COLORS : IPK_W_OK;
                e->slot = i == 1 ? 3 : -1;
                _snprintf_s(e->name, sizeof e->name, _TRUNCATE, "Squad %c", 'A' + i);
                I.pk_sel[i] = (unsigned char)e->ok;
                I.pk_slot[i] = 4 + i;
            }
            I.pk_mode = 0;
            H.dlg = DLG_IIMPORT;
            H.dlg_want = H.dlg_used = 0;
        }
    }
    _snprintf_s(path, sizeof path, _TRUNCATE, "%s/w928_insignia_%s_%s_%d.png", out_dir, st, lang && lang[0] ? lang : "en",
                dpi * 100 / 96);
    rc = hangar_rerender(path);
    printf("insig-shot: %s%s\n", rc == 0 ? "" : "FEHLER ", path);
    return rc;
}
