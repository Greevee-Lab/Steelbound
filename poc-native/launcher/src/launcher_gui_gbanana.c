/* launcher_gui_gbanana.c - W650 PACK-MGR: Packs-Seite mit zwei Unterpunkten in der Leiste (wie Graphics/Display):
 * "Installed" (bisherige Seite, unveraendert) und "Community (GameBanana)" (dieser Teil).
 *
 * Community: Liste aus dem oeffentlichen Katalog auf GameBanana (Suche, neutrale Sortierung, Seiten), Detail mit
 * Beschreibung (Text, kein HTML), Credits, Lizenz, Dateiauswahl (neueste vorgewaehlt), Links "Ansehen"/"Melden" (Seite
 * auf GameBanana, kein eigenes Formular), Installieren/Aktualisieren mit Fortschritt und Abbruch. Steelbound hostet,
 * kuratiert und laedt nichts hoch. Netz nur nach Oeffnen dieses Reiters bzw. auf Knopfdruck - die Seite "Installed"
 * fragt nie etwas ab (Selbsttest W650). Netzarbeit in Hintergrund-Threads (Ergebnis per WM_APP_GB), Installation
 * selbst (Rueckfragen, packs.json) im Fenster-Thread. Kern ohne Fenster: launcher_gbanana.c. */
#include "launcher_gui_int.h"
#include "launcher_gbanana.h"
#include "launcher_update.h"
#include <time.h>

int g_pk_tab;    /* 0 Installed, 1 Community */
int g_gbc_sync;  /* Selbsttest: Auftraege sofort im Fenster-Thread */
static lgb_transport_fn g_gbc_tr; /* Selbsttest: Attrappen-Transport (NULL = WinHTTP) */
static void *g_gbc_tctx;

enum { J_OPEN = 1, J_LIST, J_DETAIL, J_INSTALL, J_UPDCHK, J_THUMBS };

typedef struct {
    int kind, gen, game;
    /* Eingaben */
    int cfg_id, cat, sort, page, mod_id;
    char search[128];
    char cache[1100], work[1100], pdir[1100];
    long long max_bytes;
    lgb_file_t file;
    int ninst;
    char inst_id[PK_MAXN][128];
    char inst_path[PK_MAXN][1200];
    int nupd;
    lgb_origin_t upd_org[PK_MAXN];
    char thumb_url[LGB_PERPAGE][300];
    int thumb_mod[LGB_PERPAGE];
    /* Ergebnisse */
    int rc;
    lgb_game_t gs;
    lgb_list_t list;
    lgb_detail_t det;
    char cand[1200], detail[600], cand_md5[33], match_md5[33];
    sb_pack_info_t info;
    int match;
    int upd_mod[PK_MAXN], upd_have[PK_MAXN], nupd_res;
    unsigned char *thumb_data[LGB_PERPAGE];
    size_t thumb_n[LGB_PERPAGE];
} gbc_job_t;

typedef struct {
    uint32_t *px;
    int w, h, mod;
} gbc_img_t;

static struct {
    int game;               /* Spiel des Zustands (-1 = nie) */
    int opened;             /* Reiter in dieser Sitzung fuer dieses Spiel geoeffnet */
    lgb_game_t gs;
    int list_busy, list_err, det_busy, det_err;
    int gen_list, gen_det, gen_thumb, gen_inst;
    lgb_list_t list;
    int page, sort;
    char search[128];
    int sel;                /* Zeile */
    int rowfmt[LGB_PERPAGE];/* -1 unbekannt, 0 kein Pack-Format, 1 installierbar */
    lgb_detail_t det;
    int det_mod;
    int fidx[LGB_MAXFILES], nf; /* Kombi-Eintrag -> Datei */
    int installing;
    volatile LONG cancel;
    volatile LONG64 prog_done, prog_total;
    volatile LONG phase;    /* 0 Download, 1 Pruefen */
    ULONGLONG prog_t;
    gbc_img_t img[LGB_PERPAGE];
    int upd_mod[PK_MAXN], nupd, upd_checked, upd_busy;
    char note[300];         /* Hinweis unter der Liste (z. B. Update-Pruefung) */
} G = { -1 };

/* ------------------------------------------------------------------ */
/* Texte                                                               */
/* ------------------------------------------------------------------ */
static const char *const kGbErrKey[LGB_E_N] = {
    NULL, "gui.gb_err_net", "gui.gb_err_busy", "gui.gb_err_http", "gui.gb_err_host", "gui.gb_err_redir",
    "gui.gb_err_toobig", "gui.gb_err_badjson", "gui.gb_err_cancel", "gui.gb_err_size", "gui.gb_err_md5",
    "gui.gb_err_io", "gui.gb_err_format", "gui.gb_err_zip", "gui.gb_err_unsafe", "gui.gb_err_deny",
    "gui.gb_err_bomb", "gui.gb_err_nopack", "gui.gb_err_multi", "gui.gb_err_check", "gui.gb_err_game",
    "gui.gb_err_unavail"
};

static const char *gbc_err_text(int e)
{
    return e > 0 && e < LGB_E_N && kGbErrKey[e] ? LT(kGbErrKey[e]) : LT("gui.gb_err_net");
}

static const char *const kSortKey[LGB_SORT_N] = { "gui.gb_sort_upd", "gui.gb_sort_new", "gui.gb_sort_dl",
                                                  "gui.gb_sort_name" };

static void gbc_date(long long ts, char *out, size_t cap)
{
    struct tm t;
    time_t tt = (time_t)ts;
    if (ts <= 0 || gmtime_s(&t, &tt) != 0) {
        strcpy_s(out, cap, "?");
        return;
    }
    strftime(out, cap, "%Y-%m-%d", &t);
}

static void gbc_size(long long n, char *out, size_t cap)
{
    if (n >= 1024LL * 1024LL) {
        _snprintf_s(out, cap, _TRUNCATE, "%.1f MB", (double)n / (1024.0 * 1024.0));
    } else {
        _snprintf_s(out, cap, _TRUNCATE, "%lld KB", (n + 1023) / 1024);
    }
}

/* ------------------------------------------------------------------ */
/* Unterpunkte (Leiste) + Sichtbarkeit                                 */
/* ------------------------------------------------------------------ */
int pk_tab_of(int id)
{
    if (id >= ID_GB_FIRST && id <= ID_GB_LAST) {
        return 1;
    }
    return 0;
}

int gbc_visible(const uictl_t *u, int page)
{
    int known = G.gs.state == LGB_GS_FOUND || G.gs.state == LGB_GS_CFG;
    if (u->id < ID_GB_FIRST || u->id > ID_GB_LAST) {
        return -1;
    }
    if (page != P_PACKS || g_pk_tab != 1) {
        return 0;
    }
    switch (u->id) {
    case ID_GB_REFRESH:
        return 1;
    case ID_GB_HOWTO:
        return G.opened && (G.gs.state == LGB_GS_NONE || G.gs.state == LGB_GS_AMBIG);
    case ID_GB_SEARCH: case ID_GB_GO: case ID_GB_SORT: case ID_GB_LIST: case ID_GB_PREV: case ID_GB_NEXT:
    case ID_GB_UPDCHK:
        return known;
    case ID_GB_VIEW: case ID_GB_REPORT:
        return known && G.sel >= 0 && G.sel < G.list.n;
    case ID_GB_FILE: case ID_GB_INSTALL:
        return known && G.sel >= 0 && G.sel < G.list.n && G.det_mod == G.list.mods[G.sel].id && !G.det_busy &&
               G.nf > 0;
    case ID_GB_CANCEL:
        return G.installing;
    }
    return -1;
}

static void gbc_vis(void)
{
    ui_refresh_visibility();
    redraw_all();
}

void gbc_page_shown(void);

void pk_tab_open(int tab)
{
    int i;
    g_pk_tab = tab == 1 ? 1 : 0;
    show_page(P_PACKS); /* ruft gbc_page_shown (Netz nur im Reiter Community) */
    for (i = 0; i < PK_NTAB; i++) {
        if (ctl(ID_NAVSUB_PK0 + i)) {
            InvalidateRect(ctl(ID_NAVSUB_PK0 + i), NULL, FALSE);
        }
    }
    redraw_all();
}

/* ------------------------------------------------------------------ */
/* Pfade + Einstellungen                                               */
/* ------------------------------------------------------------------ */
static void gbc_root(char *out, size_t cap) /* <Packs-Ordner>/gamebanana (Cache, Temp) */
{
    char pj[1100], *s;
    packs_json_path(pj, sizeof pj);
    for (s = pj; *s; s++) {
        if (*s == '\\') {
            *s = '/';
        }
    }
    s = strrchr(pj, '/');
    if (s) {
        *s = '\0';
    }
    _snprintf_s(out, cap, _TRUNCATE, "%s/gamebanana", pj);
}

static int gbc_cfg_int(const char *key)
{
    char v[64];
    ui_cfg_load_str(g_client_dir, key, v, sizeof v);
    return atoi(v);
}

static int gbc_game_idx(void)
{
    return g_game == LGAME_LOC ? 1 : 0;
}

static long long gbc_max_bytes(void)
{
    int mb = gbc_cfg_int("packs.gb_max_mb");
    return (long long)(mb > 0 ? mb : 2048) * 1024LL * 1024LL;
}

/* ------------------------------------------------------------------ */
/* Auftraege (Thread bzw. sofort im Selbsttest)                        */
/* ------------------------------------------------------------------ */
static void gbc_client(lgb_client_t *c, volatile LONG *cancel)
{
    const char *v = lupd_version();
    lgb_client_init(c, v && v[0] ? v : "dev");
    c->cancel = cancel;
    if (g_gbc_tr) {
        c->tr = g_gbc_tr;
        c->tctx = g_gbc_tctx;
        c->sleep_ms = NULL;
    }
}

static void gbc_nosleep(DWORD ms, volatile LONG *cancel)
{
    (void)ms;
    (void)cancel;
}

static void gbc_prog(void *ctx, long long done, long long total)
{
    ULONGLONG now = GetTickCount64();
    (void)ctx;
    InterlockedExchange64(&G.prog_done, done);
    InterlockedExchange64(&G.prog_total, total);
    if (!g_gbc_sync && now - G.prog_t > 200) {
        G.prog_t = now;
        PostMessageW(g_hwnd, WM_APP_GB, 1, 0);
    }
}

static void gbc_rmtree_files(const char *dir) /* Arbeitsordner leeren (nur Dateien) */
{
    u8_find_t fd;
    char pat[1200];
    _snprintf_s(pat, sizeof pat, _TRUNCATE, "%s/*", dir);
    if (u8_find_first(pat, &fd)) {
        do {
            if (!(fd.attr & FILE_ATTRIBUTE_DIRECTORY)) {
                char p[1400];
                _snprintf_s(p, sizeof p, _TRUNCATE, "%s/%s", dir, fd.name);
                u8_DeleteFile(p);
            }
        } while (u8_find_next(&fd));
        u8_find_close(&fd);
    }
}

static void gbc_job_run(gbc_job_t *j)
{
    lgb_client_t c;
    gbc_client(&c, j->kind == J_INSTALL ? &G.cancel : NULL);
    if (g_gbc_tr) {
        c.sleep_ms = gbc_nosleep;
    }
    switch (j->kind) {
    case J_OPEN:
        lgb_resolve_game(&c, j->game == LGAME_LOC, j->cfg_id, j->cache, time(NULL), &j->gs);
        j->rc = j->gs.state == LGB_GS_ERR ? j->gs.err : LGB_OK;
        if (j->gs.id > 0) {
            j->rc = lgb_list(&c, j->gs.id, j->cat, j->search, j->sort, j->page, &j->list);
        }
        break;
    case J_LIST:
        j->rc = lgb_list(&c, j->gs.id, j->cat, j->search, j->sort, j->page, &j->list);
        break;
    case J_DETAIL:
        j->rc = lgb_profile(&c, j->mod_id, &j->det);
        break;
    case J_UPDCHK: {
        int i, k;
        static lgb_detail_t d; /* nur ein Update-Auftrag gleichzeitig (G.upd_busy) */
        j->rc = LGB_OK;
        for (i = 0; i < j->nupd; i++) {
            int seen = 0;
            for (k = 0; k < j->nupd_res; k++) {
                seen |= j->upd_mod[k] == j->upd_org[i].mod_id;
            }
            if (seen || j->upd_org[i].mod_id <= 0) {
                continue;
            }
            j->upd_mod[j->nupd_res] = j->upd_org[i].mod_id;
            if (lgb_files(&c, j->upd_org[i].mod_id, &d) != LGB_OK) {
                j->rc = LGB_E_NET;
                j->upd_have[j->nupd_res++] = 0;
                continue;
            }
            j->upd_have[j->nupd_res++] = lgb_update_file(&j->upd_org[i], &d) >= 0;
        }
        break;
    }
    case J_THUMBS: {
        int i;
        for (i = 0; i < LGB_PERPAGE; i++) {
            char *b = NULL;
            size_t n = 0;
            if (!j->thumb_url[i][0]) {
                continue;
            }
            if (lgb_get_mem(&c, j->thumb_url[i], LGB_K_IMG, 512u * 1024u, &b, &n) == LGB_OK) {
                j->thumb_data[i] = (unsigned char *)b;
                j->thumb_n[i] = n;
            }
        }
        break;
    }
    case J_INSTALL: {
        char dl[1300], acp[1300], reason[64], det[300];
        lgb_limits_t lim;
        lcfg_mkdir_p(j->work);
        gbc_rmtree_files(j->work);
        _snprintf_s(dl, sizeof dl, _TRUNCATE, "%s/dl_%d.part", j->work, j->file.id);
        InterlockedExchange(&G.phase, 0);
        j->rc = lgb_download(&c, &j->file, dl, j->max_bytes, gbc_prog, NULL);
        if (j->rc != LGB_OK) {
            break;
        }
        InterlockedExchange(&G.phase, 1);
        if (!g_gbc_sync) {
            PostMessageW(g_hwnd, WM_APP_GB, 1, 0);
        }
        lgb_limits_default(&lim, j->max_bytes);
        j->rc = lgb_prepare(dl, j->file.name, j->work, &lim, j->cand, sizeof j->cand, j->detail, sizeof j->detail,
                            &G.cancel);
        if (j->rc != LGB_OK) {
            break;
        }
        if (strcmp(j->cand, dl) == 0) { /* .sbpack direkt: unter festem Namen pruefen */
            char cp[1300];
            wchar_t w1[1300], w2[1300];
            _snprintf_s(cp, sizeof cp, _TRUNCATE, "%s/candidate.sbpack", j->work);
            u8_to_w(dl, w1, 1300);
            u8_to_w(cp, w2, 1300);
            if (!MoveFileExW(w1, w2, MOVEFILE_REPLACE_EXISTING)) {
                j->rc = LGB_E_IO;
                break;
            }
            strcpy_s(j->cand, sizeof j->cand, cp);
        } else {
            u8_DeleteFile(dl);
        }
        /* gleiche Pruefung wie "+ Add pack..." (Spielversion folgt nach dem Eintragen, wie dort) */
        u8_to_acp(j->cand, acp, sizeof acp);
        if (sb_pack_check(acp, NULL, reason, sizeof reason, det, sizeof det) == 0) {
            _snprintf_s(j->detail, sizeof j->detail, _TRUNCATE, "%s %s", reason, det);
            j->rc = LGB_E_CHECK;
            break;
        }
        if (!sb_pack_info(acp, &j->info) || !j->info.id[0]) {
            j->rc = LGB_E_CHECK;
            break;
        }
        /* Falsches Spiel: LoC-Pack im SB-Reiter oder umgekehrt (game.family) */
        if ((j->game == LGAME_LOC && strcmp(j->info.family, SB_GAMEVER_LOC_FAMILY) != 0) ||
            (j->game != LGAME_LOC && strcmp(j->info.family, SB_GAMEVER_LOC_FAMILY) == 0)) {
            j->rc = LGB_E_GAME;
            break;
        }
        lgb_md5_file(j->cand, j->cand_md5);
        {
            int i;
            j->match = -1;
            for (i = 0; i < j->ninst; i++) {
                if (strcmp(j->inst_id[i], j->info.id) == 0) {
                    j->match = i;
                    if (!is_dir_u8(j->inst_path[i])) {
                        lgb_md5_file(j->inst_path[i], j->match_md5);
                    }
                    break;
                }
            }
        }
        break;
    }
    }
    lgb_client_free(&c);
}

static void gbc_apply(gbc_job_t *j);

static DWORD WINAPI gbc_thread(LPVOID p)
{
    gbc_job_t *j = (gbc_job_t *)p;
    gbc_job_run(j);
    if (!PostMessageW(g_hwnd, WM_APP_GB, 0, (LPARAM)j)) {
        free(j);
    }
    return 0;
}

static void gbc_start(gbc_job_t *j)
{
    HANDLE h;
    if (g_gbc_sync) {
        gbc_job_run(j);
        gbc_apply(j);
        return;
    }
    h = CreateThread(NULL, 0, gbc_thread, j, 0, NULL);
    if (!h) {
        j->rc = LGB_E_IO;
        gbc_apply(j);
        return;
    }
    CloseHandle(h);
}

static gbc_job_t *gbc_new(int kind)
{
    gbc_job_t *j = (gbc_job_t *)calloc(1, sizeof(gbc_job_t));
    if (j) {
        j->kind = kind;
        j->game = g_game == LGAME_LOC ? LGAME_LOC : LGAME_SB;
        j->cat = gbc_cfg_int(g_game == LGAME_LOC ? "packs.gb_cat_loc" : "packs.gb_cat_sb");
        j->sort = G.sort;
        j->page = G.page < 1 ? 1 : G.page;
        strcpy_s(j->search, sizeof j->search, G.search);
        j->gs = G.gs;
    }
    return j;
}

/* ------------------------------------------------------------------ */
/* Zustand                                                             */
/* ------------------------------------------------------------------ */
static void gbc_imgs_free(void)
{
    int i;
    for (i = 0; i < LGB_PERPAGE; i++) {
        free(G.img[i].px);
        memset(&G.img[i], 0, sizeof G.img[i]);
    }
}

static void gbc_reset_game(void)
{
    gbc_imgs_free();
    G.game = g_game == LGAME_LOC ? LGAME_LOC : LGAME_SB;
    G.opened = 0;
    memset(&G.gs, 0, sizeof G.gs);
    memset(&G.list, 0, sizeof G.list);
    memset(&G.det, 0, sizeof G.det);
    G.det_mod = 0;
    G.nf = 0;
    G.sel = -1;
    G.page = 1;
    G.list_err = G.det_err = 0;
    G.list_busy = G.det_busy = 0;
    G.nupd = 0;
    G.upd_checked = 0;
    G.note[0] = '\0';
    G.gen_list++;
    G.gen_det++;
    G.gen_thumb++;
}

static void gbc_list_fill(void)
{
    HWND lb = ctl(ID_GB_LIST);
    int i;
    if (!lb) {
        return;
    }
    g_updating++;
    SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
    ListBox_ResetContent(lb);
    for (i = 0; i < G.list.n; i++) {
        SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)i);
    }
    ListBox_SetCurSel(lb, G.sel);
    SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lb, NULL, FALSE);
    g_updating--;
}

static void gbc_file_fill(void)
{
    HWND cb = ctl(ID_GB_FILE);
    int i, pre = lgb_newest_file(&G.det), selc = 0;
    G.nf = 0;
    if (!cb) {
        return;
    }
    g_updating++;
    ComboBox_ResetContent(cb);
    if (!G.det.trashed && !G.det.withheld) {
        for (i = 0; i < G.det.nfiles && G.nf < LGB_MAXFILES; i++) {
            char t[300], sz[32], dt[32];
            const lgb_file_t *f = &G.det.files[i];
            if (!lgb_file_installable(f)) {
                continue;
            }
            gbc_size(f->size, sz, sizeof sz);
            gbc_date(f->t_added, dt, sizeof dt);
            _snprintf_s(t, sizeof t, _TRUNCATE, "%s (%s, %s)", f->name, sz, dt);
            combo_add(cb, t);
            if (i == pre) {
                selc = G.nf;
            }
            G.fidx[G.nf++] = i;
        }
    }
    ComboBox_SetCurSel(cb, G.nf ? selc : -1);
    g_updating--;
}

static int gbc_file_sel(void) /* Index in G.det.files oder -1 */
{
    int k = ctl(ID_GB_FILE) ? ComboBox_GetCurSel(ctl(ID_GB_FILE)) : -1;
    return k >= 0 && k < G.nf ? G.fidx[k] : -1;
}

/* installierte Packs mit Herkunft dieses Mods (fuer Knopftext) */
static int gbc_installed_mod(int mod_id)
{
    int i;
    for (i = 0; i < g_pk_n; i++) {
        if (packs_gb_mod(i) == mod_id) {
            return i;
        }
    }
    return -1;
}

int gbc_update_for_mod(int mod_id)
{
    int i;
    for (i = 0; i < G.nupd; i++) {
        if (G.upd_mod[i] == mod_id) {
            return 1;
        }
    }
    return 0;
}

static void gbc_install_label(void)
{
    int mod = G.sel >= 0 && G.sel < G.list.n ? G.list.mods[G.sel].id : 0;
    int inst = mod ? gbc_installed_mod(mod) : -1;
    ui_settext(ctl(ID_GB_INSTALL), LT(inst >= 0 && gbc_update_for_mod(mod) ? "gui.gb_update"
                                      : inst >= 0 ? "gui.gb_reinstall" : "gui.gb_install"));
    if (ctl(ID_GB_INSTALL)) {
        EnableWindow(ctl(ID_GB_INSTALL), !G.installing);
    }
}

static void gbc_thumbs_start(void)
{
    gbc_job_t *j;
    int i, any = 0;
    gbc_imgs_free();
    G.gen_thumb++;
    j = gbc_new(J_THUMBS);
    if (!j) {
        return;
    }
    j->gen = G.gen_thumb;
    for (i = 0; i < G.list.n; i++) {
        strcpy_s(j->thumb_url[i], sizeof j->thumb_url[i], G.list.mods[i].thumb);
        j->thumb_mod[i] = G.list.mods[i].id;
        any |= G.list.mods[i].thumb[0] != 0;
    }
    if (!any) {
        free(j);
        return;
    }
    gbc_start(j);
}

static void gbc_detail_start(void)
{
    gbc_job_t *j;
    if (G.sel < 0 || G.sel >= G.list.n) {
        return;
    }
    if (G.det_mod == G.list.mods[G.sel].id && !G.det_err) {
        gbc_file_fill();
        gbc_install_label();
        gbc_vis();
        return;
    }
    j = gbc_new(J_DETAIL);
    if (!j) {
        return;
    }
    G.det_busy = 1;
    G.det_err = 0;
    G.det_mod = G.list.mods[G.sel].id;
    memset(&G.det, 0, sizeof G.det);
    G.nf = 0;
    j->gen = ++G.gen_det;
    j->mod_id = G.det_mod;
    gbc_vis();
    gbc_start(j);
}

static void gbc_list_start(int kind)
{
    gbc_job_t *j = gbc_new(kind);
    if (!j) {
        return;
    }
    if (kind == J_OPEN) {
        char root[1100];
        gbc_root(root, sizeof root);
        lcfg_mkdir_p(root);
        _snprintf_s(j->cache, sizeof j->cache, _TRUNCATE, "%s/games.cache", root);
        j->cfg_id = gbc_cfg_int(g_game == LGAME_LOC ? "packs.gb_game_loc" : "packs.gb_game_sb");
    }
    G.list_busy = 1;
    G.list_err = 0;
    j->gen = ++G.gen_list;
    gbc_vis();
    gbc_start(j);
}

static void gbc_upd_start(void)
{
    gbc_job_t *j;
    int i;
    if (G.upd_busy) {
        return;
    }
    j = gbc_new(J_UPDCHK);
    if (!j) {
        return;
    }
    for (i = 0; i < g_pk_n && j->nupd < PK_MAXN; i++) {
        lgb_origin_t o;
        if (packs_gb_origin(i, &o)) {
            j->upd_org[j->nupd++] = o;
        }
    }
    if (!j->nupd) {
        free(j);
        G.upd_checked = 1;
        return;
    }
    G.upd_busy = 1;
    gbc_start(j);
}

/* Reiter Community gezeigt (bzw. Packs-Seite mit diesem Reiter). Nie auf "Installed". */
void gbc_page_shown(void)
{
    if (G.game != (g_game == LGAME_LOC ? LGAME_LOC : LGAME_SB)) {
        gbc_reset_game();
    }
    if (g_page != P_PACKS || g_pk_tab != 1) {
        return;
    }
    gbc_list_fill();
    if (!G.opened) {
        G.opened = 1;
        gbc_list_start(J_OPEN); /* Spielseite finden (Konfig/24-h-Cache/Suche) + erste Seite */
    } else {
        gbc_vis();
    }
}

/* Spieltausch (SB <-> LoC) waehrend eines Auftrags: Ergebnis gehoert zum alten Spiel */
static int gbc_job_current(const gbc_job_t *j)
{
    return j->game == (g_game == LGAME_LOC ? LGAME_LOC : LGAME_SB) && G.game == j->game;
}

/* ------------------------------------------------------------------ */
/* Installation (Fenster-Thread)                                       */
/* ------------------------------------------------------------------ */
static void gbc_install_finish(gbc_job_t *j)
{
    char pdir[1100], name[300], dest[1500], q[900], oldver[40] = "";
    int k = j->match, dec, replace_idx = -1;
    wchar_t w1[1300], w2[1500];
    lgb_origin_t o;
    if (k >= 0) {
        const sb_pack_scan_t *s = NULL;
        int i;
        for (i = 0; i < g_pk_n; i++) { /* Index kann sich verschoben haben: ueber die id suchen */
            s = packs_scan_at(i);
            if (s && strcmp(s->id, j->info.id) == 0) {
                replace_idx = i;
                strcpy_s(oldver, sizeof oldver, s->version);
                break;
            }
        }
    }
    dec = lgb_install_decide(replace_idx >= 0, oldver, j->match_md5, j->info.version, j->cand_md5);
    if (dec == LGB_INST_SAME) {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.gb_same"), j->info.name, j->info.version);
        set_status_k(q, 1);
        u8_DeleteFile(j->cand);
        return;
    }
    if (dec == LGB_INST_UPGRADE || dec == LGB_INST_REINSTALL) {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.gb_ask_replace"), j->info.name, oldver, j->info.version);
        if (!ui_confirm(q, LT("gui.gb_install"))) {
            u8_DeleteFile(j->cand);
            set_status(LT("gui.gb_err_cancel"));
            return;
        }
    } else if (dec == LGB_INST_DOWNGRADE) {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.gb_ask_older"), j->info.version, oldver);
        if (!ui_confirm(q, LT("gui.gb_install"))) {
            u8_DeleteFile(j->cand);
            set_status(LT("gui.gb_err_cancel"));
            return;
        }
    }
    packs_dir_u8(pdir, sizeof pdir);
    lcfg_mkdir_p(pdir);
    if (replace_idx >= 0 && packs_is_local_file(replace_idx)) {
        strcpy_s(name, sizeof name, packs_file_at(replace_idx)); /* gleiche Datei ersetzen, Eintrag bleibt */
    } else {
        int n = 0;
        _snprintf_s(name, sizeof name, _TRUNCATE, "%s.sbpack", j->info.id);
        for (;;) { /* fremde Datei gleichen Namens nie ueberschreiben */
            int used = 0, i;
            _snprintf_s(dest, sizeof dest, _TRUNCATE, "%s/%s", pdir, name);
            for (i = 0; i < g_pk_n; i++) {
                used |= _stricmp(packs_file_at(i), name) == 0;
            }
            if (!used && u8_GetFileAttributes(dest) == INVALID_FILE_ATTRIBUTES) {
                break;
            }
            _snprintf_s(name, sizeof name, _TRUNCATE, "%s-gb%d%s%d.sbpack", j->info.id, j->file.id, n ? "-" : "",
                        n);
            if (++n > 20) {
                set_status_k(LT("gui.pk_nocopy"), 2);
                u8_DeleteFile(j->cand);
                return;
            }
        }
    }
    _snprintf_s(dest, sizeof dest, _TRUNCATE, "%s/%s", pdir, name);
    u8_to_w(j->cand, w1, 1300);
    u8_to_w(dest, w2, 1500);
    if (!MoveFileExW(w1, w2, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH)) {
        set_status_k(LT("gui.pk_nocopy"), 2);
        u8_DeleteFile(j->cand);
        return;
    }
    memset(&o, 0, sizeof o);
    o.mod_id = j->mod_id;
    o.file_id = j->file.id;
    o.t_file = j->file.t_added;
    strcpy_s(o.md5, sizeof o.md5, j->file.md5);
    strcpy_s(o.file_name, sizeof o.file_name, j->file.name);
    strcpy_s(o.pack_id, sizeof o.pack_id, j->info.id);
    strcpy_s(o.pack_version, sizeof o.pack_version, j->info.version);
    o.installed = (long long)time(NULL);
    lgb_origin_write(dest, &o);
    packs_put_file(name, replace_idx); /* packs.json: ersetzen (Position/Aktiv bleiben) oder anhaengen, pruefen */
    {
        int i;
        for (i = 0; i < G.nupd; i++) { /* dieses Update ist erledigt */
            if (G.upd_mod[i] == j->mod_id) {
                G.upd_mod[i] = G.upd_mod[--G.nupd];
                break;
            }
        }
    }
    gbc_install_label();
    _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.gb_show_inst"), j->info.name, j->info.version);
    if (ui_confirm(q, LT("gui.gb_install"))) {
        pk_tab_open(0); /* Auswahl steht auf dem neuen Pack (packs_put_file) */
    } else {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.gb_installed_ok"), j->info.name, j->info.version);
        set_status_k(q, 1);
    }
}

static void gbc_apply(gbc_job_t *j)
{
    int cur = gbc_job_current(j);
    switch (j->kind) {
    case J_OPEN:
    case J_LIST:
        if (!cur || j->gen != G.gen_list) {
            break;
        }
        G.list_busy = 0;
        if (j->kind == J_OPEN) {
            G.gs = j->gs;
        }
        G.list_err = j->rc;
        if (j->rc == LGB_OK) {
            int i;
            G.list = j->list;
            G.sel = -1;
            for (i = 0; i < LGB_PERPAGE; i++) {
                G.rowfmt[i] = -1;
            }
            gbc_list_fill();
            gbc_thumbs_start();
            if (j->kind == J_OPEN && !G.upd_checked && (G.gs.state == LGB_GS_FOUND || G.gs.state == LGB_GS_CFG)) {
                gbc_upd_start(); /* Update-Pruefung nur hier (Reiter Community), nie im Hintergrund */
            }
        }
        gbc_vis();
        break;
    case J_DETAIL:
        if (!cur || j->gen != G.gen_det) {
            break;
        }
        G.det_busy = 0;
        G.det_err = j->rc;
        if (j->rc == LGB_OK) {
            int i;
            G.det = j->det;
            for (i = 0; i < G.list.n; i++) {
                if (G.list.mods[i].id == j->mod_id) {
                    G.rowfmt[i] = lgb_installable_count(&G.det) > 0;
                }
            }
            InvalidateRect(ctl(ID_GB_LIST), NULL, FALSE);
        }
        gbc_file_fill();
        gbc_install_label();
        gbc_vis();
        break;
    case J_THUMBS:
        if (cur && j->gen == G.gen_thumb) {
            int i;
            for (i = 0; i < LGB_PERPAGE; i++) {
                int w = 0, h = 0;
                uint32_t *px;
                if (!j->thumb_data[i]) {
                    continue;
                }
                px = img_decode_mem(j->thumb_data[i], j->thumb_n[i], &w, &h, 1024);
                if (px) {
                    G.img[i].px = px;
                    G.img[i].w = w;
                    G.img[i].h = h;
                    G.img[i].mod = j->thumb_mod[i];
                }
            }
            if (ctl(ID_GB_LIST)) {
                InvalidateRect(ctl(ID_GB_LIST), NULL, FALSE);
            }
        }
        {
            int i;
            for (i = 0; i < LGB_PERPAGE; i++) {
                free(j->thumb_data[i]);
            }
        }
        break;
    case J_UPDCHK:
        G.upd_busy = 0;
        if (cur) {
            int i;
            G.nupd = 0;
            for (i = 0; i < j->nupd_res; i++) {
                if (j->upd_have[i]) {
                    G.upd_mod[G.nupd++] = j->upd_mod[i];
                }
            }
            G.upd_checked = 1;
            if (j->rc != LGB_OK && !G.nupd) {
                strcpy_s(G.note, sizeof G.note, gbc_err_text(j->rc));
            } else if (G.nupd) {
                _snprintf_s(G.note, sizeof G.note, _TRUNCATE, LT("gui.gb_upd_n"), G.nupd);
            } else {
                strcpy_s(G.note, sizeof G.note, LT("gui.gb_upd_none"));
            }
            packs_refresh(0); /* Zeichen "Update verfuegbar" im Reiter Installed */
            gbc_install_label();
        }
        gbc_vis();
        break;
    case J_INSTALL:
        G.installing = 0;
        InterlockedExchange(&G.cancel, 0);
        if (!cur) {
            if (j->cand[0]) {
                u8_DeleteFile(j->cand);
            }
            set_status_k(LT("gui.gb_switched"), 2);
        } else if (j->rc != LGB_OK) {
            char t[900];
            if (j->rc == LGB_E_GAME) {
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gb_err_game"),
                            LT(j->game == LGAME_LOC ? "gui.gb_game_sb" : "gui.gb_game_loc"));
            } else if (j->detail[0]) {
                _snprintf_s(t, sizeof t, _TRUNCATE, "%s (%s)", gbc_err_text(j->rc), j->detail);
            } else {
                strcpy_s(t, sizeof t, gbc_err_text(j->rc));
            }
            if (j->cand[0]) {
                u8_DeleteFile(j->cand);
            }
            set_status_k(t, 2);
        } else {
            gbc_install_finish(j);
        }
        gbc_install_label();
        gbc_vis();
        break;
    }
    free(j);
}

void gbc_msg(WPARAM wp, LPARAM lp)
{
    if (wp == 1) { /* Fortschritt */
        if (g_page == P_PACKS && g_pk_tab == 1) {
            redraw_all();
        }
        return;
    }
    if (lp) {
        gbc_apply((gbc_job_t *)lp);
    }
}

static void gbc_install_start(void)
{
    gbc_job_t *j;
    int fi = gbc_file_sel(), i;
    char root[1100];
    if (G.installing || fi < 0 || G.sel < 0 || G.sel >= G.list.n) {
        return;
    }
    j = gbc_new(J_INSTALL);
    if (!j) {
        return;
    }
    j->file = G.det.files[fi];
    j->mod_id = G.det_mod;
    j->max_bytes = gbc_max_bytes();
    gbc_root(root, sizeof root);
    _snprintf_s(j->work, sizeof j->work, _TRUNCATE, "%s/tmp", root);
    for (i = 0; i < g_pk_n && j->ninst < PK_MAXN; i++) { /* Abbild der installierten Packs (id -> Datei) */
        const sb_pack_scan_t *s = packs_scan_at(i);
        if (!s) {
            continue;
        }
        strcpy_s(j->inst_id[j->ninst], sizeof j->inst_id[0], s->id);
        packs_full_path(i, j->inst_path[j->ninst], sizeof j->inst_path[0]);
        j->ninst++;
    }
    G.installing = 1;
    InterlockedExchange(&G.cancel, 0);
    InterlockedExchange64(&G.prog_done, 0);
    InterlockedExchange64(&G.prog_total, j->file.size);
    j->gen = ++G.gen_inst;
    gbc_install_label();
    gbc_vis();
    gbc_start(j);
}

static void gbc_open_url(const char *url)
{
    wchar_t w[400];
    if (!lgb_url_ok(url, -1)) {
        return;
    }
    if (g_o.shot != 0 || g_in_gui_selftest) {
        printf("[gb] oeffnen: %s\n", url);
        return;
    }
    u8_to_w(url, w, 400);
    ShellExecuteW(g_hwnd, L"open", w, NULL, NULL, SW_SHOWNORMAL);
}

int gbc_command(int id, int code)
{
    if (id >= ID_NAVSUB_PK0 && id < ID_NAVSUB_PK0 + PK_NTAB) {
        if (code == BN_CLICKED) {
            pk_tab_open(id - ID_NAVSUB_PK0);
        }
        return 1;
    }
    if (id < ID_GB_FIRST || id > ID_GB_LAST) {
        return 0;
    }
    switch (id) {
    case ID_GB_REFRESH:
        lgb_cache_clear(); /* bewusst neu abfragen (10-min-Cache umgehen) */
        G.opened = 1;
        gbc_list_start(G.gs.state == LGB_GS_FOUND || G.gs.state == LGB_GS_CFG ? J_LIST : J_OPEN);
        break;
    case ID_GB_GO:
        ui_gettext(ctl(ID_GB_SEARCH), G.search, sizeof G.search);
        trim_u8(G.search);
        G.page = 1;
        gbc_list_start(J_LIST);
        break;
    case ID_GB_SORT:
        if (code == CBN_SELCHANGE && !g_updating) {
            int s = ComboBox_GetCurSel(ctl(ID_GB_SORT));
            G.sort = s >= 0 && s < LGB_SORT_N ? s : 0;
            G.page = 1;
            gbc_list_start(J_LIST);
        }
        break;
    case ID_GB_PREV:
    case ID_GB_NEXT: {
        int pages = (G.list.total + LGB_PERPAGE - 1) / LGB_PERPAGE;
        int np = G.page + (id == ID_GB_NEXT ? 1 : -1);
        if (np >= 1 && (np <= pages || id == ID_GB_PREV)) {
            G.page = np;
            gbc_list_start(J_LIST);
        }
        break;
    }
    case ID_GB_LIST:
        if (code == LBN_SELCHANGE && !g_updating) {
            G.sel = ListBox_GetCurSel(ctl(ID_GB_LIST));
            gbc_detail_start();
            gbc_install_label();
            redraw_all();
        }
        break;
    case ID_GB_FILE:
        if (code == CBN_SELCHANGE) {
            redraw_all();
        }
        break;
    case ID_GB_INSTALL:
        gbc_install_start();
        break;
    case ID_GB_CANCEL:
        InterlockedExchange(&G.cancel, 1);
        break;
    case ID_GB_UPDCHK:
        lgb_cache_clear();
        gbc_upd_start();
        break;
    case ID_GB_VIEW:
    case ID_GB_REPORT:
        if (G.sel >= 0 && G.sel < G.list.n) {
            char u[200];
            if (id == ID_GB_VIEW) {
                lgb_mod_url(G.list.mods[G.sel].id, u, sizeof u);
            } else {
                lgb_report_url(G.list.mods[G.sel].id, u, sizeof u);
            }
            gbc_open_url(u);
        }
        break;
    case ID_GB_HOWTO:
        gbhelp_open();
        break;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Anlegen, Texte                                                      */
/* ------------------------------------------------------------------ */
void gbc_build(HWND w)
{
    HWND c;
    int y0 = CY0 + PK_BAND_S, i;
    mk(w, K_NAV, ID_NAVSUB_PK0, PG_ALL, 12, TITLE_H + 16, NAV_W - 24, GFXSUB_H, LT("gui.pk_tab_inst"), 0);
    mk(w, K_NAV, ID_NAVSUB_PK0 + 1, PG_ALL, 12, TITLE_H + 16, NAV_W - 24, GFXSUB_H, LT("gui.pk_tab_comm"), 0);
    mk(w, K_BTN, ID_GB_REFRESH, P_PACKS, CX0 + PKL_W - 18 - 96, y0 + 9, 96, 28, LT("gui.gb_refresh"), 0);
    mk(w, K_EDIT, ID_GB_SEARCH, P_PACKS, CX0 + 18, y0 + 44, 186, 30, "", 0);
    mk(w, K_BTN, ID_GB_GO, P_PACKS, CX0 + 18 + 192, y0 + 44, 70, 30, LT("gui.gb_search"), 0);
    c = mk(w, K_COMBO, ID_GB_SORT, P_PACKS, CX0 + PKL_W - 18 - 104, y0 + 44, 104, 30, "", 0);
    for (i = 0; i < LGB_SORT_N; i++) {
        combo_add(c, LT(kSortKey[i]));
    }
    ComboBox_SetCurSel(c, 0);
    mk(w, K_PKLIST, ID_GB_LIST, P_PACKS, CX0 + 18, y0 + 84, PKL_W - 36, GB_LIST_H, "", 0);
    mk(w, K_BTN, ID_GB_PREV, P_PACKS, CX0 + 18, y0 + GB_FOOT_Y, 40, 28, "\xE2\x80\xB9", 0);
    mk(w, K_BTN, ID_GB_NEXT, P_PACKS, CX0 + 18 + 150, y0 + GB_FOOT_Y, 40, 28, "\xE2\x80\xBA", 0);
    mk(w, K_BTN, ID_GB_UPDCHK, P_PACKS, CX0 + PKL_W - 18 - 140, y0 + GB_FOOT_Y, 140, 28, LT("gui.gb_updchk"), 0);
    mk(w, K_BTN, ID_GB_HOWTO, P_PACKS, CX0 + 18, y0 + 196, 220, 30, LT("gui.gb_howto"), 0);
    mk(w, K_COMBO, ID_GB_FILE, P_PACKS, PKR_X + 18, y0 + GB_FILE_Y, PKR_W - 36, 30, "", 0);
    mk(w, K_ACCENT, ID_GB_INSTALL, P_PACKS, PKR_X + 18, y0 + GB_FILE_Y + 62, PKR_W - 36, 32, LT("gui.gb_install"), 0);
    mk(w, K_BTN, ID_GB_CANCEL, P_PACKS, PKR_X + PKR_W - 18 - 84, y0 + GB_FILE_Y + 102, 84, 26, LT("gui.gb_cancel"), 0);
    mk(w, K_BTN, ID_GB_VIEW, P_PACKS, PKR_X + 18, y0 + GB_LINK_Y, PKR_W - 36, 28, LT("gui.gb_view"), 0);
    mk(w, K_BTN, ID_GB_REPORT, P_PACKS, PKR_X + 18, y0 + GB_LINK_Y + 32, PKR_W - 36, 28, LT("gui.gb_report"), 0);
}

void gbc_lang(void)
{
    int i;
    HWND c = ctl(ID_GB_SORT);
    ui_settext(ctl(ID_NAVSUB_PK0), LT("gui.pk_tab_inst"));
    ui_settext(ctl(ID_NAVSUB_PK0 + 1), LT("gui.pk_tab_comm"));
    ui_settext(ctl(ID_GB_REFRESH), LT("gui.gb_refresh"));
    ui_settext(ctl(ID_GB_GO), LT("gui.gb_search"));
    ui_settext(ctl(ID_GB_UPDCHK), LT("gui.gb_updchk"));
    ui_settext(ctl(ID_GB_HOWTO), LT("gui.gb_howto"));
    ui_settext(ctl(ID_GB_CANCEL), LT("gui.gb_cancel"));
    ui_settext(ctl(ID_GB_VIEW), LT("gui.gb_view"));
    ui_settext(ctl(ID_GB_REPORT), LT("gui.gb_report"));
    gbc_install_label();
    if (c) {
        g_updating++;
        ComboBox_ResetContent(c);
        for (i = 0; i < LGB_SORT_N; i++) {
            combo_add(c, LT(kSortKey[i]));
        }
        ComboBox_SetCurSel(c, G.sort);
        g_updating--;
    }
}

/* ------------------------------------------------------------------ */
/* Zeichnen                                                            */
/* ------------------------------------------------------------------ */
/* Bild (32bpp) eingepasst (contain) in ein Rechteck einer Zeichenflaeche */
static void gbc_blit(canvas_t *c, const gbc_img_t *im, int x, int y, int w, int h)
{
    int dw, dh, ox, oy, yy, xx;
    if (!im->px || im->w <= 0 || im->h <= 0 || w <= 0 || h <= 0) {
        return;
    }
    if ((long long)im->w * h > (long long)im->h * w) {
        dw = w;
        dh = (int)((long long)im->h * w / im->w);
    } else {
        dh = h;
        dw = (int)((long long)im->w * h / im->h);
    }
    ox = x + (w - dw) / 2;
    oy = y + (h - dh) / 2;
    for (yy = 0; yy < dh; yy++) {
        int sy = (int)((long long)yy * im->h / dh), ty = oy + yy;
        if (ty < 0 || ty >= c->h) {
            continue;
        }
        for (xx = 0; xx < dw; xx++) {
            int sx = (int)((long long)xx * im->w / dw), tx = ox + xx;
            if (tx >= 0 && tx < c->w) {
                c->px[(size_t)ty * c->w + tx] = im->px[(size_t)sy * im->w + sx] | 0xFF000000u;
            }
        }
    }
}

void gbc_draw_row(const DRAWITEMSTRUCT *d)
{
    canvas_t c;
    int i = (int)d->itemID, w = d->rcItem.right - d->rcItem.left, h = d->rcItem.bottom - d->rcItem.top;
    int sel = (d->itemState & ODS_SELECTED) != 0, gray;
    const lgb_mod_t *m;
    char t[300], dt[32];
    memset(&c, 0, sizeof c);
    if (i < 0 || i >= G.list.n || w <= 0 || h <= 0 || !cv_make(&c, w, h)) {
        return;
    }
    m = &G.list.mods[i];
    gray = G.rowfmt[i] == 0;
    GdiFlush();
    cv_fill(&c, 0, 0, w, h, C_INPUT, 255, 0);
    if (sel) {
        cv_fill(&c, 0, 0, w, h, RGB(255, 255, 255), 18, SX(5));
        cv_fill(&c, 0, SX(6), SX(3), h - SX(12), C_ACCENT, 255, SX(1));
    }
    { /* Vorschaubild (oder Platzhalter) */
        int tx = SX(10), ty = SX(6), tw = SX(GB_THUMB_W), th = h - SX(12);
        cv_fill(&c, tx, ty, tw, th, RGB(40, 45, 54), 255, SX(3));
        if (G.img[i].px && G.img[i].mod == m->id) {
            GdiFlush();
            gbc_blit(&c, &G.img[i], tx, ty, tw, th);
        }
    }
    {
        int nx = SX(GB_THUMB_W + 20), nw = w - nx - SX(8);
        int inst = gbc_installed_mod(m->id) >= 0;
        cv_text(&c, g_f[F_SMALL], m->name, nx, SX(4), nw, SX(18), gray ? C_FAINT : C_TEXT,
                DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        gbc_date(m->t_mod > 0 ? m->t_mod : m->t_added, dt, sizeof dt);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gb_by"), m->submitter[0] ? m->submitter : "?", dt);
        cv_text(&c, g_f[F_TINY], t, nx, SX(22), nw, SX(14), C_DIM,
                DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (gray) {
            strcpy_s(t, sizeof t, LT("gui.gb_nofmt"));
        } else if (inst && gbc_update_for_mod(m->id)) {
            strcpy_s(t, sizeof t, LT("gui.gb_upd_avail"));
        } else if (inst) {
            strcpy_s(t, sizeof t, LT("gui.gb_is_inst"));
        } else {
            _snprintf_s(t, sizeof t, _TRUNCATE, "%s%s%s", m->cat_name, m->version[0] ? " \xC2\xB7 v" : "", m->version);
        }
        cv_text(&c, g_f[F_TINY], t, nx, SX(36), nw, SX(14),
                gray ? C_WARN : inst && gbc_update_for_mod(m->id) ? C_ACCENT_HI : inst ? C_OK : C_FAINT,
                DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if (gray) {
        cv_fill(&c, 0, 0, w, h, C_INPUT, 90, 0);
    }
    cv_fill(&c, SX(8), h - 1, w - SX(16), 1, RGB(255, 255, 255), 12, 0);
    GdiFlush();
    BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, w, h, c.dc, 0, 0, SRCCOPY);
    cv_free(&c);
}

static int gbc_line(int font, const char *t, int x, int y, int w, COLORREF col)
{
    label1(font, t, x, y, w, 16, col);
    return y + 17;
}

void paint_gbc(void)
{
    int y0 = CY0 + PK_BAND_S, x = PKR_X + 18, w = PKR_W - 36, y;
    int known = G.gs.state == LGB_GS_FOUND || G.gs.state == LGB_GS_CFG;
    char t[900];
    /* Band: Herkunft + Verantwortung (Community-Inhalte, nicht von Steelbound geprueft) + Experimental */
    L_fill(CX0, CY0, CW, PK_BAND_H, C_WARN, 26, 8);
    L_ring(CX0, CY0, CW, PK_BAND_H, C_WARN, 100, 8);
    label(F_TINY, LT("gui.gb_band"), CX0 + 14, CY0 + 3, CW - 28, PK_BAND_H - 4, C_TEXT);
    /* links: Liste */
    card(CX0, y0, PKL_W, GB_CARD_H, LT("gui.gb_title"));
    if (!G.opened || (G.list_busy && !known)) {
        label1(F_SMALL, LT("gui.gb_loading"), CX0 + 18, y0 + 52, PKL_W - 36, 20, C_DIM);
    } else if (!known) {
        int amb = G.gs.state == LGB_GS_AMBIG, err = G.gs.state == LGB_GS_ERR;
        label(F_SEMI, LT(err ? "gui.gb_unreach" : amb ? "gui.gb_ambig" : "gui.gb_nopage"), CX0 + 18, y0 + 52,
              PKL_W - 36, 44, C_TEXT);
        label(F_SMALL, err ? gbc_err_text(G.gs.err) : LT(amb ? "gui.gb_ambig_txt" : "gui.gb_nopage_txt"), CX0 + 18,
              y0 + 98, PKL_W - 36, 92, C_DIM);
    } else {
        int pages = (G.list.total + LGB_PERPAGE - 1) / LGB_PERPAGE;
        if (G.list_busy) {
            label1(F_TINY, LT("gui.gb_loading"), CX0 + 18 + 70, y0 + GB_FOOT_Y + 6, 76, 16, C_DIM);
        } else {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gb_page"), G.page, pages < 1 ? 1 : pages);
            L_text(F_TINY, t, CX0 + 18 + 44, y0 + GB_FOOT_Y, 102, 28, C_DIM,
                   DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        }
        if (G.list_err) {
            label(F_SMALL, gbc_err_text(G.list_err), CX0 + 28, y0 + 100, PKL_W - 56, 60, C_WARN);
        } else if (!G.list_busy && G.list.n == 0) {
            label1(F_SMALL, LT("gui.gb_empty"), CX0 + 28, y0 + 100, PKL_W - 56, 20, C_DIM);
        }
        if (G.note[0]) {
            label1(F_TINY, G.note, CX0 + 18, y0 + GB_FOOT_Y + 32, PKL_W - 36, 16, C_DIM);
        }
    }
    /* rechts: Detail */
    card(PKR_X, y0, PKR_W, GB_CARD_H, NULL);
    if (!known || G.sel < 0 || G.sel >= G.list.n) {
        label1(F_CARD, LT("gui.gb_detail"), x, y0 + 12, w, 24, C_TEXT);
        label(F_SMALL, LT("gui.gb_select"), x, y0 + 46, w, 120, C_DIM);
        return;
    }
    {
        const lgb_mod_t *m = &G.list.mods[G.sel];
        char dt[32];
        label1(F_CARD, m->name, x, y0 + 12, w, 24, C_TEXT);
        gbc_date(m->t_mod > 0 ? m->t_mod : m->t_added, dt, sizeof dt);
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gb_by"), m->submitter[0] ? m->submitter : "?", dt);
        y = gbc_line(F_TINY, t, x, y0 + 40, w, C_DIM);
        if (G.det_busy) {
            gbc_line(F_TINY, LT("gui.gb_loading"), x, y, w, C_DIM);
            return;
        }
        if (G.det_err || G.det_mod != m->id) {
            label(F_SMALL, gbc_err_text(G.det_err ? G.det_err : LGB_E_NET), x, y + 4, w, 60, C_WARN);
            return;
        }
        if (G.det.license[0]) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gb_lic"), G.det.license);
        } else {
            strcpy_s(t, sizeof t, LT("gui.gb_lic_none"));
        }
        y = gbc_line(F_TINY, t, x, y, w, C_DIM);
        if (G.det.credits[0]) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gb_credits"), G.det.credits);
            label(F_TINY, t, x, y, w, 30, C_DIM);
            y += 32;
        }
        label(F_TINY, G.det.text[0] ? G.det.text : LT("gui.gb_nodesc"), x, y + 2, w, y0 + GB_FILE_Y - 8 - (y + 2),
              C_TEXT);
        if (G.nf == 0) {
            label(F_SEMI, LT("gui.gb_nofmt"), x, y0 + GB_FILE_Y, w, 20, C_WARN);
            label(F_TINY, LT("gui.gb_nofmt_txt"), x, y0 + GB_FILE_Y + 22, w, 60, C_DIM);
        } else {
            int fi = gbc_file_sel();
            if (fi >= 0) {
                const lgb_file_t *f = &G.det.files[fi];
                char sz[32];
                gbc_size(f->size, sz, sizeof sz);
                gbc_date(f->t_added, dt, sizeof dt);
                _snprintf_s(t, sizeof t, _TRUNCATE, "%s%s%s%s%s", f->version[0] ? "v" : "", f->version,
                            f->version[0] && f->desc[0] ? " \xC2\xB7 " : "", f->desc, "");
                gbc_line(F_TINY, t[0] ? t : f->name, x, y0 + GB_FILE_Y + 36, w, C_DIM);
            }
        }
        if (G.installing) { /* Fortschritt */
            long long dn = G.prog_done, tt = G.prog_total;
            int bw = w - 92, fill = tt > 0 ? (int)((long long)bw * (dn > tt ? tt : dn) / tt) : 0;
            char a[32], b[32];
            int yy = y0 + GB_FILE_Y + 102;
            L_fill(x, yy + 9, bw, 8, RGB(60, 66, 78), 255, 4);
            L_fill(x, yy + 9, fill, 8, C_ACCENT, 255, 4);
            gbc_size(dn, a, sizeof a);
            gbc_size(tt, b, sizeof b);
            if (G.phase == 1) {
                strcpy_s(t, sizeof t, LT("gui.gb_checking"));
            } else {
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gb_dl"), a, b);
            }
            gbc_line(F_TINY, t, x, yy + 22, w, C_DIM);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Selbsttest-Haken                                                    */
/* ------------------------------------------------------------------ */
#if SB_LAUNCHER_SELFTEST
void gbc_test_transport(lgb_transport_fn fn, void *ctx)
{
    g_gbc_tr = fn;
    g_gbc_tctx = ctx;
}

void gbc_test_reset(void)
{
    gbc_reset_game();
    G.game = -1;
    G.sort = 0;
    G.search[0] = '\0';
    G.installing = 0;
    G.upd_busy = 0;
    lgb_cache_clear();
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
    G.prog_done = done;
    G.prog_total = total;
    G.phase = 0;
}
#endif
