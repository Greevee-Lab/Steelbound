/* launcher_gui_gbanana.c - W650 PACK-MGR: Packs-Seite mit zwei Unterpunkten in der Leiste (wie Graphics/Display):
 * "Installed" (bisherige Seite, unveraendert) und "Community (GameBanana)" (dieser Teil).
 *
 * Community: Liste aus dem oeffentlichen Katalog auf GameBanana (Suche, neutrale Sortierung, Seiten), Detail mit
 * Beschreibung (Text, kein HTML), Credits, Lizenz, Dateiauswahl (neueste vorgewaehlt), Links "Ansehen"/"Melden" (Seite
 * auf GameBanana, kein eigenes Formular), Installieren/Aktualisieren mit Fortschritt und Abbruch. Steelbound hostet,
 * kuratiert und laedt nichts hoch. Netz nur nach Oeffnen dieses Reiters bzw. auf Knopfdruck - die Seite "Installed"
 * fragt nie etwas ab (Selbsttest W650). Netzarbeit in Hintergrund-Threads (Ergebnis per WM_APP_GB), Installation
 * selbst (Rueckfragen, packs.json) im Fenster-Thread. Kern ohne Fenster: launcher_gbanana.c.
 *
 * W892 SHARE: Auswahl der Art in der Titelzeile (Texture packs / Controls / VT configurations, letztere nur LoC). Die Art
 * eines Eintrags steht in seiner Kategorie (Nachtrag 2: "Controls", "Loadouts"/"VT configurations", alles andere =
 * Texturpaket; lgb_list_kind, Katalog clientseitig geblaettert). Konfig packs.gb_cat_* gewinnt (serverseitig gefiltert,
 * wie bisher). Keine Eintraege der Art: Hinweis statt Liste.
 * Laden = Zip mit genau einer .sbcontrols bzw. .sbloadout.json (lgb_prepare_file, gleiche Download-Regeln wie Packs),
 * danach derselbe Weg wie Import... auf der Karte (ctrl_import_path bzw. wpx_import_file: Parser, Vorschau, Anwenden).
 * Die Knoepfe "Community..." der Karten oeffnen diesen Reiter mit ihrer Art (gbc_open_kind).
 *
 * W894 MODS (Nutzer 14.12.): Dieser Teil ist jetzt Mods > Browse (eigener Hauptpunkt, Unterpunkte Browse / Library).
 * Art-Auswahl All / Texture packs / Controls / VT configurations (All = jede Art, in SB ohne VT-Konfigurationen). Ein
 * Download landet in der Library und wird NICHT angewendet: Steuerung -> neues lokales Profil user_* (nicht gewaehlt) +
 * Eintrag mods/controls/gb<mod>-<file>; VT-Konfiguration -> Eintrag mods/vtconfigs/...; Texturpaket wie bisher in
 * Packs > Installed. Danach ein Hinweis mit Knopf in den Fachbereich. Alle Pruefungen aus W892 bleiben (Groessen,
 * Zip-Form, Parser, Zeichenregeln, Sperre gegen verschachtelte Dialoge). Update-Pruefung fuer alle Arten mit
 * GameBanana-Quelle (Library > Check for updates; beim ersten Oeffnen von Browse wie bisher einmal). */
#include "launcher_gui_int.h"
#include "launcher_gbanana.h"
#include "launcher_update.h"
#include "launcher_ctrl.h"
#include "launcher_wpjson.h"
#include "launcher_colors.h"
#include "launcher_modlib.h"
#include "launcher_insig_pack.h" /* W928 */
#include <time.h>

static const char *const kKindExt[LGB_KIND_N] = { ".sbpack", ".sbcontrols", ".sbloadout.json", ".sbcolors.json", ".zip" };
#define GBC_UPD_MAX 64 /* W894: Update-Pruefung ueber Packs + Library (Mods mit GameBanana-Quelle) */

int g_mod_tab;    /* W894: 0 Browse, 1 Library */
static lgb_transport_fn g_gbc_tr; /* Selbsttest: Attrappen-Transport (NULL = WinHTTP) */
static void *g_gbc_tctx;

enum { J_OPEN = 1, J_LIST, J_DETAIL, J_INSTALL, J_UPDCHK, J_THUMBS };

typedef struct {
    int kind, gen, game;
    /* Eingaben */
    int cfg_id, cat, sort, page, mod_id;
    int gkind, nocat;      /* W892: Art, keine Eintraege dieser Art auf der Spielseite */
    char search[128];
    char cache[1100], work[1100], pdir[1100];
    long long max_bytes;
    lgb_file_t file;
    char mod_name[128], mod_author[64], mod_ver[32]; /* W894: fuer den Library-Eintrag (aus der Liste) */
    int ninst;
    char inst_id[PK_MAXN][128];
    char inst_path[PK_MAXN][1200];
    int nupd;
    lgb_origin_t upd_org[GBC_UPD_MAX];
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
    int upd_mod[GBC_UPD_MAX], upd_have[GBC_UPD_MAX], nupd_res;
    lgb_file_t upd_file[GBC_UPD_MAX]; /* W894: neueste Datei je Mod mit Update (Library > Download update) */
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
    int upd_mod[GBC_UPD_MAX], nupd, upd_checked, upd_busy;
    lgb_file_t upd_file[GBC_UPD_MAX]; /* W894 */
    char note[300];         /* Hinweis unter der Liste (z. B. Update-Pruefung) */
    int kind;               /* W892: LGB_KIND_*; W894: LGB_KIND_ALL = jede Art */
    int nocat;              /* W892: Spielseite ohne Eintraege dieser Art */
    int capped;             /* W892 Nachtrag 2: Katalog groesser als der Abruf (Liste unvollstaendig) */
    int inst_kind;          /* W894: Art des laufenden Downloads (Fortschritt auch in der Library) */
    int inst_mod;
} G = { -1, .kind = LGB_KIND_ALL };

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
                                                  "gui.gb_sort_likes", "gui.gb_sort_name" }; /* W894 N2: + Most liked */
/* W894 N2: Segment-Leiste der Arten (Index 0 = All, dann LGB_KIND_* + 1), gleiche Texte in der Library */
const char *const g_mods_seg_key[MODS_SEG_N] = { "gui.seg_all", "gui.seg_tex", "gui.seg_ctrl", "gui.seg_vt", "gui.seg_col",
                                                 "gui.seg_ins" };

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
int mod_tab_of(int id)
{
    if (GB_IS(id)) {
        return 0;
    }
    if (ML_IS(id)) {
        return 1;
    }
    return -1;
}

int gbc_visible(const uictl_t *u, int page)
{
    int known = G.gs.state == LGB_GS_FOUND || G.gs.state == LGB_GS_CFG;
    if (!GB_IS(u->id)) {
        return -1;
    }
    if (page != P_MODS || g_mod_tab != 0) {
        return 0;
    }
    if (mods_seg_id(u->id) >= 0) { /* W894 N2: Segmente immer sichtbar (Leiste springt nie); VT nur in LoC */
        return mods_seg_id(u->id) < MODS_SEG_VIS;
    }
    switch (u->id) {
    case ID_GB_REFRESH:
    case ID_GB_SEARCH:
    case ID_GB_SORT:
        return 1;
    case ID_GB_CLEAR: /* "x" nur mit Text im Suchfeld */
        return ctl(ID_GB_SEARCH) && GetWindowTextLengthW(ctl(ID_GB_SEARCH)) > 0;
    case ID_GB_LIST: /* sonst steht an ihrer Stelle eine Zeile (Laden/leer/Fehler/offline) */
        return known && G.list.n > 0 && !G.list_err;
    case ID_GB_HOWTO:
        return G.opened && (G.gs.state == LGB_GS_NONE || G.gs.state == LGB_GS_AMBIG);
    case ID_GB_PREV: case ID_GB_NEXT:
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

void mod_tab_open(int tab)
{
    int i;
    g_mod_tab = tab == 1 ? 1 : 0;
    show_page(P_MODS); /* ruft gbc_page_shown (Netz nur in Browse) bzw. mlib_page_shown */
    for (i = 0; i < MOD_NTAB; i++) {
        if (ctl(ID_NAVSUB_MOD0 + i)) {
            InvalidateRect(ctl(ID_NAVSUB_MOD0 + i), NULL, FALSE);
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

/* W892: Liste der Art. Konfig-Kategorie (packs.gb_cat_*) -> Server filtert; sonst Art aus den Eintraegen (Nachtrag 2). */
static void gbc_job_list(lgb_client_t *c, gbc_job_t *j)
{
    if (j->cat > 0) {
        j->rc = lgb_list(c, j->gs.id, j->cat, j->search, j->sort, j->page, &j->list);
        return;
    }
    j->rc = lgb_list_kind(c, j->gs.id, j->gkind, j->search, j->sort, j->page, &j->list);
    j->nocat = j->rc == LGB_OK && (j->gkind == LGB_KIND_CONTROLS || LGB_KIND_LOC_ONLY(j->gkind)) &&
               j->list.total == 0 && !j->search[0] && !j->list.capped; /* W894: nicht bei All */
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
            gbc_job_list(&c, j);
        }
        break;
    case J_LIST:
        gbc_job_list(&c, j);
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
            k = lgb_update_file(&j->upd_org[i], &d);
            if (k >= 0) {
                j->upd_file[j->nupd_res] = d.files[k]; /* W894: Library > Download update */
            }
            j->upd_have[j->nupd_res++] = k >= 0;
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
        if (j->gkind == LGB_KIND_INSIG) { /* W928: das Pack (Zip) selbst ist die Austauschdatei; Pruefung danach mit
                                           * ipk_read (Zip-Regeln W913, Manifest, jede Insignie) im Fenster-Thread */
            wchar_t w1[1300], w2[1300];
            unsigned char mg[4] = { 0 };
            FILE *f = NULL;
            if (u8_fopen_s(&f, dl, "rb") == 0 && f) {
                if (fread(mg, 1, 4, f) != 4) mg[0] = 0;
                fclose(f);
            }
            _snprintf_s(j->cand, sizeof j->cand, _TRUNCATE, "%s/candidate.sbinsignia.zip", j->work); /* fester Name */
            u8_to_w(dl, w1, 1300);
            u8_to_w(j->cand, w2, 1300);
            if (memcmp(mg, "PK\x03\x04", 4) != 0) j->rc = LGB_E_FORMAT;
            else if (!MoveFileExW(w1, w2, MOVEFILE_REPLACE_EXISTING)) j->rc = LGB_E_IO;
            if (j->rc != LGB_OK) j->cand[0] = 0;
            u8_DeleteFile(dl);
            break;
        }
        if (j->gkind != LGB_KIND_PACK) { /* W892: genau eine Austauschdatei; Inhalt prueft danach der Datei-Import */
            lim.max_entries = LGB_SHARE_MAX_ENTRIES;
            j->rc = lgb_prepare_file(dl, kKindExt[j->gkind],
                                     j->gkind == LGB_KIND_LOADOUT  ? LWJ_MAX_BYTES
                                     : j->gkind == LGB_KIND_COLORS ? LCS_MAX_BYTES
                                                                   : LCX_MAX_BYTES,
                                     j->work, &lim, j->cand, sizeof j->cand, j->detail, sizeof j->detail, &G.cancel);
            u8_DeleteFile(dl);
            break;
        }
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
    if (!g_gbc_tr && gui_offscreen()) {
        /* W894: Bild-Laeufe und Selbsttests gehen nie ins Netz (seit Browse die erste Unterseite von Mods ist, oeffnen
         * die Seitenrundgaenge sie) - ohne Attrappe ist GameBanana "nicht erreichbar" */
        j->rc = LGB_E_NET;
        if (j->kind == J_OPEN) {
            j->gs.state = LGB_GS_ERR;
            j->gs.err = LGB_E_NET;
        }
        gbc_apply(j);
        return;
    }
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
        j->gkind = G.kind;
        if (G.kind == LGB_KIND_ALL) { /* W894: jede Art (SB ohne VT-Konfigurationen), ohne Kategorie-Filter */
            j->gkind = g_game == LGAME_LOC ? LGB_KIND_ALL : LGB_KIND_ALL_NOVT;
            j->cat = 0;
        } else if (G.kind == LGB_KIND_PACK) {
            j->cat = gbc_cfg_int(g_game == LGAME_LOC ? "packs.gb_cat_loc" : "packs.gb_cat_sb");
        } else if (G.kind == LGB_KIND_COLORS) { /* W897 2c: Art aus den Eintraegen (Kategorie "Color Pattern") */
            j->cat = gbc_cfg_int("packs.gb_cat_colors");
        } else { /* W892: Konfig gewinnt, sonst Art aus den Eintraegen */
            j->cat = gbc_cfg_int(G.kind == LGB_KIND_LOADOUT ? "packs.gb_cat_loadouts"
                                 : g_game == LGAME_LOC  ? "packs.gb_cat_controls_loc"
                                                        : "packs.gb_cat_controls_sb");
        }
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

static void gbc_kind_fill(void);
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
    G.nocat = 0;
    G.capped = 0;
    if (LGB_KIND_LOC_ONLY(G.kind) && G.game != LGAME_LOC) {
        G.kind = LGB_KIND_ALL; /* W894: SB kennt keine VT-Konfigurationen -> All */
    }
    gbc_kind_fill(); /* W894: Arten je Spiel (SB ohne VT-Konfigurationen) */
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

/* W894: Art einer Listenzeile (bei All aus dem Eintrag, sonst die gewaehlte Art) */
static int gbc_row_kind(int i)
{
    int k = G.kind >= 0 ? G.kind : (i >= 0 && i < G.list.n ? G.list.mods[i].kind : LGB_KIND_PACK);
    if (k < 0 || k >= LGB_KIND_N || (LGB_KIND_LOC_ONLY(k) && g_game != LGAME_LOC)) {
        k = LGB_KIND_PACK;
    }
    return k;
}

/* W894: Eintrag dieses Mods schon in der Library (Pack installiert bzw. Steuerung/VT-Paket geladen) */
static int gbc_in_library(int kind, int mod)
{
    return kind == LGB_KIND_PACK ? gbc_installed_mod(mod) >= 0 : mlib_has_gb(kind, mod);
}

static void gbc_install_label(void)
{
    int mod = G.sel >= 0 && G.sel < G.list.n ? G.list.mods[G.sel].id : 0, kind = gbc_row_kind(G.sel);
    int inst = mod ? gbc_in_library(kind, mod) : 0;
    const int bund = mod && !inst && kind != LGB_KIND_PACK && mlib_bundled_mod(kind, mod); /* W895 */
    const int upd = (inst || bund) && gbc_update_for_mod(mod);
    if (bund && !upd) { /* W895: mitgeliefert - kein Download, nur Hinweis */
        ui_settext(ctl(ID_GB_INSTALL), LT("gui.gb_bundled"));
        if (ctl(ID_GB_INSTALL)) EnableWindow(ctl(ID_GB_INSTALL), FALSE);
        return;
    }
    ui_settext(ctl(ID_GB_INSTALL), LT(kind != LGB_KIND_PACK ? (upd ? "gui.gb_dl_update" : inst ? "gui.gb_dl_again"
                                                                                                : "gui.gb_download")
                                      : upd                   ? "gui.gb_update"
                                      : inst                  ? "gui.gb_reinstall"
                                                              : "gui.gb_install"));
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
    for (i = 0; i < g_pk_n && j->nupd < GBC_UPD_MAX; i++) {
        lgb_origin_t o;
        if (packs_gb_origin(i, &o)) {
            j->upd_org[j->nupd++] = o;
        }
    }
    /* W894: dazu Steuerungen/VT-Pakete der Library mit GameBanana-Quelle (je Mod die neueste geladene Datei) */
    j->nupd += mlib_gb_origins(j->upd_org + j->nupd, GBC_UPD_MAX - j->nupd);
    if (!j->nupd) {
        free(j);
        G.upd_checked = 1;
        return;
    }
    G.upd_busy = 1;
    gbc_start(j);
}

/* W894: Library > Check for updates (Netz nur auf Knopfdruck) */
void gbc_upd_check(void)
{
    if (G.game != (g_game == LGAME_LOC ? LGAME_LOC : LGAME_SB)) {
        gbc_reset_game();
    }
    lgb_cache_clear();
    G.note[0] = '\0';
    gbc_upd_start();
    if (!G.upd_busy) { /* nichts mit GameBanana-Quelle */
        strcpy_s(G.note, sizeof G.note, LT("gui.ml_upd_nothing"));
    }
    mlib_refresh();
}

int gbc_upd_state(char *note, size_t cap) /* 1 = Pruefung laeuft; note = letzte Meldung */
{
    if (note && cap) strcpy_s(note, cap, G.game == (g_game == LGAME_LOC ? LGAME_LOC : LGAME_SB) ? G.note : "");
    return G.upd_busy;
}

/* Library > Download update: neueste Datei des Mods (aus der letzten Pruefung) ueber denselben Weg wie Browse */
static void gbc_install_file(int kind, int mod_id, const lgb_file_t *f, const char *name, const char *author,
                             const char *ver);
int gbc_lib_update(int kind, int mod_id, const char *name, const char *author)
{
    int i;
    for (i = 0; i < G.nupd; i++) {
        if (G.upd_mod[i] == mod_id) {
            gbc_install_file(kind, mod_id, &G.upd_file[i], name, author, G.upd_file[i].version);
            return 1;
        }
    }
    return 0;
}

int gbc_busy_mod(long long *done, long long *total, int *phase) /* laufender Download: Mod-ID, sonst 0 */
{
    *done = G.prog_done;
    *total = G.prog_total;
    *phase = G.phase;
    return G.installing ? G.inst_mod : 0;
}

/* Reiter Browse gezeigt. Nie in der Library (W894) und nie in Packs. */
void gbc_page_shown(void)
{
    if (G.game != (g_game == LGAME_LOC ? LGAME_LOC : LGAME_SB)) {
        gbc_reset_game();
    }
    if (g_page != P_MODS || g_mod_tab != 0) {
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
    mlib_refresh(); /* W894: Library bildet das Pack ab */
    _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.gb_show_inst"), j->info.name, j->info.version);
    if (ui_confirm(q, LT("gui.gb_install"))) {
        show_page(P_PACKS); /* W894: Packs > Installed (Auswahl steht auf dem neuen Pack, packs_put_file) */
    } else {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.gb_installed_ok"), j->info.name, j->info.version);
        set_status_k(q, 1);
    }
}

/* W892 Nachtrag 3: Austausch-Dialoge nicht verschachteln. Jede Modalschleife (Auswahl, Pack-Ersteller, Rueckfragen,
 * Dateidialoge) verteilt auch WM_APP_GB; ein fertiger Download darf dann keinen zweiten Import-Dialog oeffnen.
 * Offen = g_share_busy (Import/Export/Pack laufen) oder Hauptfenster gesperrt (jede modale Rueckfrage mit Besitzer).
 * Ein Download wird dann zurueckgestellt (eine Datei, neben dem Arbeitsordner, den der naechste Download leert) und
 * nach dem Schliessen angeboten (share_leave bzw. WM_ENABLE des Hauptfensters); ein zweiter wird verworfen. */
int g_share_busy;
typedef struct {
    int gkind, game;
    char path[1300];
    lgb_origin_t org;                         /* W894: Herkunft fuer den Library-Eintrag */
    char name[128], author[64], ver[32];
} gbc_share_t;
static gbc_share_t s_share_pend;

int share_dialog_open(void)
{
    return g_share_busy > 0 || (g_hwnd && !IsWindowEnabled(g_hwnd));
}

void share_enter(void)
{
    g_share_busy++;
}

void gbc_share_kick(void)
{
    if (s_share_pend.path[0] && g_hwnd) {
        PostMessageW(g_hwnd, WM_APP_GB, 2, 0);
    }
}

void share_leave(void)
{
    if (g_share_busy > 0) {
        g_share_busy--;
    }
    if (!g_share_busy) {
        gbc_share_kick();
    }
}

int gbc_share_pending(void) /* Selbsttest */
{
    return s_share_pend.path[0] != 0;
}

/* W894: geladene Austauschdatei in die Library (NICHT anwenden): Steuerung = Parser wie Import... -> neues lokales Profil
 * (nicht gewaehlt) + Eintrag; VT-Konfiguration = strenger Leser -> Eintrag. Danach Hinweis mit Sprung in den Fachbereich.
 * Die Kandidatendatei wird immer geloescht (die Library hat ihre eigene Kopie). */
static void gbc_share_body(const gbc_share_t *p)
{
    char q[1400], msg[900], id[LML_ID_MAX] = "";
    int rc = 1;
    mlib_prepare(); /* Nachtrag 1 (10): Uebernahme vor dem neuen Profil (sonst galte es als eigenes) */
    if (p->gkind == LGB_KIND_CONTROLS) {
        char prof[64] = "";
        int made = 0;
        if (mlib_gb_profile(p->org.mod_id, p->org.file_id, prof, sizeof prof)) {
            rc = 0; /* dieselbe Datei schon geladen, Profil vorhanden: kein zweites Profil */
        } else {
            rc = ctrl_add_profile(p->path, prof, sizeof prof, msg, sizeof msg);
            made = rc == 0;
        }
        if (rc == 0) {
            rc = mlib_add_controls(p->path, prof, p->name, p->author, p->ver, &p->org, p->game == LGAME_LOC, id, sizeof id);
            if (rc != 0) {
                strcpy_s(msg, sizeof msg, LT("gui.ml_err_store"));
                if (made) { /* Nachtrag 1 (11): kein verwaistes Profil - das eben angelegte wieder entfernen */
                    char pp[1200];
                    if (lctrl_input_profile_path(g_client_dir, prof, pp, sizeof pp) == 0) u8_DeleteFile(pp);
                    refresh_ctrl_profiles(NULL);
                }
            }
        }
        if (rc == 0) {
            mlib_refresh();
            _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.ml_dl_controls"), p->name, prof);
            if (ui_confirm(q, LT("gui.ml_dl_title"))) {
                ctl_tab_open(0); /* nur hinspringen - gewaehlt wird dort (bzw. Library > Use...) */
                _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.ml_dl_done"), p->name);
                set_status_k(msg, 1);
            } else {
                _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.ml_dl_done"), p->name);
                set_status_k(msg, 1);
            }
        }
    } else if (p->game == LGAME_LOC && p->gkind == LGB_KIND_INSIG) { /* W928: Insignien-Pack (strenger Leser wie Import) */
        ipk_doc_t *d = (ipk_doc_t *)calloc(1, sizeof *d);
        wchar_t w[1300];
        char det[200] = "";
        u8_to_w(p->path, w, 1300);
        if (!d) {
            strcpy_s(msg, sizeof msg, LT("gui.ml_err_store"));
        } else if ((rc = ipk_read(w, d, det, sizeof det)) != IPK_OK) {
            _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.ins_st_pack_bad"), LT(ipk_err_key(rc)), det[0] ? " \xE2\x80\x93 " : "", det);
            rc = 1;
        } else {
            rc = mlib_add_insig(p->path, p->name[0] ? p->name : d->name, p->author[0] ? p->author : d->author, &p->org, id, sizeof id);
            if (rc != 0) strcpy_s(msg, sizeof msg, LT("gui.ml_err_store"));
        }
        free(d);
        if (rc == 0) {
            mlib_refresh();
            _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.ml_dl_ins"), p->name);
            if (ui_confirm(q, LT("gui.ml_dl_title"))) {
                mlib_insig_apply(id); /* Hangar > Insignia, Import-Dialog */
            } else {
                _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.ml_dl_done"), p->name);
                set_status_k(msg, 1);
            }
        }
    } else if (p->game == LGAME_LOC && p->gkind == LGB_KIND_COLORS) { /* W897 2c: Farben (strenger Leser wie Import) */
        lcs_doc_t *d = (lcs_doc_t *)calloc(1, sizeof *d);
        wchar_t w[1300];
        u8_to_w(p->path, w, 1300);
        if (!d) {
            strcpy_s(msg, sizeof msg, LT("gui.ml_err_store"));
        } else if ((rc = lcs_read_file(w, d)) != LCS_OK) {
            _snprintf_s(msg, sizeof msg, _TRUNCATE, "%s%s%s", LT(lcs_err_key(rc)), d->detail[0] ? " " : "", d->detail);
            rc = 1;
        } else {
            rc = mlib_add_colors(p->path, p->name, p->author, &p->org, id, sizeof id);
            if (rc != 0) strcpy_s(msg, sizeof msg, LT("gui.ml_err_store"));
        }
        free(d);
        if (rc == 0) {
            char ref[80];
            mlib_refresh();
            _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.ml_dl_col"), p->name);
            _snprintf_s(ref, sizeof ref, _TRUNCATE, "col:%s", id);
            if (ui_confirm(q, LT("gui.ml_dl_title"))) {
                hangar_open(1, ref); /* Hangar > Collection, Eintrag gewaehlt */
            } else {
                _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.ml_dl_done"), p->name);
                set_status_k(msg, 1);
            }
        }
    } else if (p->game == LGAME_LOC) {
        lwj_doc_t *d = (lwj_doc_t *)calloc(1, sizeof *d);
        wchar_t w[1300];
        u8_to_w(p->path, w, 1300);
        if (!d) {
            strcpy_s(msg, sizeof msg, LT("gui.ml_err_store"));
        } else if ((rc = lwj_read_file(w, d)) != LWJ_OK) { /* gleiche Pruefung wie Import... */
            _snprintf_s(msg, sizeof msg, _TRUNCATE, "%s%s%s", LT(lwj_err_key(rc)), d->detail[0] ? " " : "", d->detail);
            rc = 1;
        } else {
            rc = mlib_add_vtconfig(p->path, p->name, p->author, &p->org, id, sizeof id);
            if (rc != 0) strcpy_s(msg, sizeof msg, LT("gui.ml_err_store"));
        }
        free(d);
        if (rc == 0) {
            char ref[80];
            mlib_refresh();
            _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.ml_dl_vt"), p->name);
            _snprintf_s(ref, sizeof ref, _TRUNCATE, "ws:%s", id);
            if (ui_confirm(q, LT("gui.ml_dl_title"))) {
                hangar_open(1, ref); /* W897 2c: Hangar > Collection statt der alten VT-Karte */
            } else {
                _snprintf_s(msg, sizeof msg, _TRUNCATE, LT("gui.ml_dl_done"), p->name);
                set_status_k(msg, 1);
            }
        }
    }
    if (rc != 0) {
        set_status_k(msg, 2);
    }
    u8_DeleteFile(p->path);
}

/* Nachtrag 1 (6): unter der W892-Sperre (Rueckfragen hier sind Dialoge - ein weiterer fertiger Download wartet) */
static void gbc_share_run(const gbc_share_t *p)
{
    share_enter();
    gbc_share_body(p);
    share_leave();
}

static void gbc_share_finish(gbc_job_t *j)
{
    wchar_t w1[1300], w2[1300];
    gbc_share_t now;
    memset(&now, 0, sizeof now);
    now.gkind = j->gkind;
    now.game = j->game;
    strcpy_s(now.path, sizeof now.path, j->cand);
    now.org.mod_id = j->mod_id;
    now.org.file_id = j->file.id;
    now.org.t_file = j->file.t_added;
    strcpy_s(now.org.md5, sizeof now.org.md5, j->file.md5);
    strcpy_s(now.org.file_name, sizeof now.org.file_name, j->file.name);
    now.org.installed = (long long)time(NULL);
    strcpy_s(now.name, sizeof now.name, j->mod_name);
    strcpy_s(now.author, sizeof now.author, j->mod_author);
    strcpy_s(now.ver, sizeof now.ver, j->file.version[0] ? j->file.version : j->mod_ver);
    if (!share_dialog_open()) {
        gbc_share_run(&now);
        return;
    }
    if (s_share_pend.path[0]) { /* schon eine zurueckgestellt: diese verwerfen */
        u8_DeleteFile(j->cand);
        set_status_k(LT("gui.gb_share_busy"), 2);
        return;
    }
    now.path[0] = 0;
    _snprintf_s(now.path, sizeof now.path, _TRUNCATE, "%s_pending%s", j->work, kKindExt[j->gkind]);
    u8_to_w(j->cand, w1, 1300);
    u8_to_w(now.path, w2, 1300);
    if (!MoveFileExW(w1, w2, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        u8_DeleteFile(j->cand);
        set_status_k(LT("gui.gb_share_busy"), 2);
        return;
    }
    s_share_pend = now;
    set_status_k(LT("gui.gb_share_later"), 1);
}

/* WM_APP_GB w = 2: zurueckgestellte Datei anbieten, sobald kein Dialog mehr offen ist (sonst weiter warten) */
static void gbc_share_offer(void)
{
    gbc_share_t p;
    if (!s_share_pend.path[0] || share_dialog_open()) {
        return;
    }
    p = s_share_pend;
    s_share_pend.path[0] = 0;
    if ((p.game == LGAME_LOC) != (g_game == LGAME_LOC)) { /* Spiel gewechselt: verwerfen */
        u8_DeleteFile(p.path);
        set_status_k(LT("gui.gb_switched"), 2);
        return;
    }
    gbc_share_run(&p);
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
        G.nocat = j->nocat;
        G.capped = j->rc == LGB_OK && j->list.capped;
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
                gbc_upd_start(); /* Update-Pruefung beim ersten Oeffnen von Browse (W894: alle Arten) bzw. auf
                                  * Knopfdruck in der Library, nie im Hintergrund */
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
                    G.upd_file[G.nupd] = j->upd_file[i];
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
        mlib_refresh(); /* W894: Zeichen in der Library */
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
            } else if (j->gkind != LGB_KIND_PACK && (j->rc == LGB_E_NOPACK || j->rc == LGB_E_MULTI)) {
                _snprintf_s(t, sizeof t, _TRUNCATE, LT(j->rc == LGB_E_MULTI ? "gui.gb_err_multifile" : "gui.gb_err_nofile"),
                            kKindExt[j->gkind]);
            } else if (j->detail[0]) {
                _snprintf_s(t, sizeof t, _TRUNCATE, "%s (%s)", gbc_err_text(j->rc), j->detail);
            } else {
                strcpy_s(t, sizeof t, gbc_err_text(j->rc));
            }
            if (j->cand[0]) {
                u8_DeleteFile(j->cand);
            }
            set_status_k(t, 2);
        } else if (j->gkind != LGB_KIND_PACK) {
            gbc_share_finish(j);
        } else {
            gbc_install_finish(j);
        }
        gbc_install_label();
        mlib_refresh(); /* W894: Fortschritt/Knopf in der Library zuruecksetzen */
        gbc_vis();
        break;
    }
    free(j);
}

void gbc_msg(WPARAM wp, LPARAM lp)
{
    if (wp == 1) { /* Fortschritt (W894: Browse und Library zeigen ihn) */
        if (g_page == P_MODS) {
            redraw_all();
        }
        return;
    }
    if (wp == 2) { /* W892 N3: zurueckgestellter Download */
        gbc_share_offer();
        return;
    }
    if (lp) {
        gbc_apply((gbc_job_t *)lp);
    }
}

/* W894: Download einer Datei (Browse oder Library > Download update). kind = konkrete Art (nie All). */
static void gbc_install_file(int kind, int mod_id, const lgb_file_t *f, const char *name, const char *author,
                             const char *ver)
{
    gbc_job_t *j;
    int i;
    char root[1100];
    if (G.installing || !f || kind < 0 || kind >= LGB_KIND_N || (LGB_KIND_LOC_ONLY(kind) && g_game != LGAME_LOC)) {
        return;
    }
    if (G.game != (g_game == LGAME_LOC ? LGAME_LOC : LGAME_SB)) {
        gbc_reset_game();
    }
    j = gbc_new(J_INSTALL);
    if (!j) {
        return;
    }
    j->gkind = kind;
    j->file = *f;
    j->mod_id = mod_id;
    lml_name_clean(name, j->mod_name, sizeof j->mod_name, 80); /* Netztext: nur gueltige Zeichen, Laenge wie Library */
    if (!j->mod_name[0]) _snprintf_s(j->mod_name, sizeof j->mod_name, _TRUNCATE, "GameBanana %d", mod_id);
    lml_name_clean(author, j->mod_author, sizeof j->mod_author, 60);
    for (i = 0; ver && ver[i] && i < (int)sizeof j->mod_ver - 1; i++) {
        j->mod_ver[i] = (unsigned char)ver[i] >= 0x20 && (unsigned char)ver[i] < 0x7F ? ver[i] : '?';
    }
    j->mod_ver[i] = 0;
    j->max_bytes = j->gkind != LGB_KIND_PACK ? LGB_SHARE_MAX_DL : gbc_max_bytes(); /* W892: Austausch klein */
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
    G.inst_kind = kind;
    G.inst_mod = mod_id;
    InterlockedExchange(&G.cancel, 0);
    InterlockedExchange64(&G.prog_done, 0);
    InterlockedExchange64(&G.prog_total, j->file.size);
    j->gen = ++G.gen_inst;
    gbc_install_label();
    mlib_refresh();
    gbc_vis();
    gbc_start(j);
}

static void gbc_install_start(void)
{
    const int fi = gbc_file_sel();
    const lgb_mod_t *m;
    if (G.installing || fi < 0 || G.sel < 0 || G.sel >= G.list.n) {
        return;
    }
    m = &G.list.mods[G.sel];
    gbc_install_file(gbc_row_kind(G.sel), G.det_mod, &G.det.files[fi], m->name, m->submitter, m->version);
}

void gbc_open_url(const char *url) /* W894: auch Library > View on GameBanana (eine Stelle, Allowlist) */
{
    wchar_t w[400];
    if (!lgb_url_ok(url, -1)) {
        return;
    }
    if (gui_offscreen()) {
        printf("[gb] oeffnen: %s\n", url);
        return;
    }
    u8_to_w(url, w, 400);
    ShellExecuteW(g_hwnd, L"open", w, NULL, NULL, SW_SHOWNORMAL);
}

/* W892: Arten je Spiel (LoC: drei, SB: ohne VT-Konfigurationen), davor "All"; W894 N2: Segment-Leiste statt
 * Auswahl - gewaehltes Segment markiert, Breiten je Spiel (3 bzw. 4 Segmente ueber die Kartenbreite) */
static void gbc_kind_fill(void)
{
    const int nseg = MODS_SEG_VIS;
    int i;
    mods_seg_layout(ID_GB_SEG0, nseg);
    for (i = 0; i < MODS_SEG_N; i++) {
        ui_set_checked(MODS_SEG_ID(ID_GB_SEG0, i), i == (G.kind >= 0 && G.kind < nseg - 1 ? G.kind + 1 : 0));
    }
}

/* Art wechseln: Liste/Detail leeren, bei bekannter Spielseite neu laden (Netz nur, wenn der Reiter offen ist). */
static void gbc_set_kind(int kind, int load)
{
    int changed;
    if (kind < LGB_KIND_ALL || kind >= LGB_KIND_N || (LGB_KIND_LOC_ONLY(kind) && g_game != LGAME_LOC)) {
        kind = LGB_KIND_ALL;
    }
    changed = kind != G.kind;
    G.kind = kind;
    gbc_kind_fill();
    if (changed) {
        gbc_imgs_free();
        memset(&G.list, 0, sizeof G.list);
        memset(&G.det, 0, sizeof G.det);
        G.det_mod = 0;
        G.nf = 0;
        G.sel = -1;
        G.page = 1;
        G.list_err = G.det_err = 0;
        G.nocat = 0;
        G.note[0] = '\0';
        G.gen_list++;
        G.gen_det++;
        G.gen_thumb++;
        G.list_busy = G.det_busy = 0; /* W894: ein laufender Auftrag gehoert zur alten Art (gen) - sonst bliebe "busy"
                                       * stehen und "Mod manager..." startete keine neue Liste */
        gbc_list_fill();
    }
    if (load && changed && G.opened && g_page == P_MODS && g_mod_tab == 0) {
        gbc_list_start(G.gs.state == LGB_GS_FOUND || G.gs.state == LGB_GS_CFG ? J_LIST : J_OPEN);
    }
    gbc_install_label();
    gbc_vis();
}

/* W892/W894: Mods > Browse mit dieser Art oeffnen ("Mod manager..." der Fachbereiche) */
void gbc_open_kind(int kind)
{
    if (G.game != (g_game == LGAME_LOC ? LGAME_LOC : LGAME_SB)) {
        gbc_reset_game();
    }
    gbc_set_kind(kind, 0);
    mod_tab_open(0); /* oeffnet Browse (erstes Oeffnen: Spielseite + Liste der Art) */
    if (G.opened && !G.list_busy && G.list.n == 0 && !G.nocat && !G.list_err) {
        gbc_list_start(G.gs.state == LGB_GS_FOUND || G.gs.state == LGB_GS_CFG ? J_LIST : J_OPEN);
    }
}

int gbc_kind(void) /* W894: gewaehlte Art in Browse (LGB_KIND_ALL = jede) */
{
    return G.kind;
}

/* W894 N2: Enter im Suchfeld (bzw. "x" nach einer Suche): Suche uebernehmen, erste Seite laden (Netz auf Tastendruck) */
void gbc_search_submit(void)
{
    ui_gettext(ctl(ID_GB_SEARCH), G.search, sizeof G.search);
    trim_u8(G.search);
    G.page = 1;
    gbc_list_start(J_LIST);
}

int gbc_command(int id, int code)
{
    if (id >= ID_NAVSUB_MOD0 && id < ID_NAVSUB_MOD0 + MOD_NTAB) {
        if (code == BN_CLICKED) {
            mod_tab_open(id - ID_NAVSUB_MOD0);
        }
        return 1;
    }
    if (!GB_IS(id)) {
        return 0;
    }
    if (mods_seg_id(id) >= 0) { /* W894 N2: Segment = Art (0 All, dann LGB_KIND_*) */
        if (code == BN_CLICKED) {
            const int k = mods_seg_id(id) - 1;
            gbc_set_kind(k >= 0 && k < LGB_KIND_N ? k : LGB_KIND_ALL, 1);
        }
        return 1;
    }
    switch (id) {
    case ID_GB_REFRESH:
        lgb_cache_clear(); /* bewusst neu abfragen (10-min-Cache umgehen) */
        G.det_mod = 0;                    /* W892: auch die Detailseite (Dateien, Groesse, MD5) neu laden */
        G.opened = 1;
        gbc_list_start(G.gs.state == LGB_GS_FOUND || G.gs.state == LGB_GS_CFG ? J_LIST : J_OPEN);
        break;
    case ID_GB_SEARCH: /* W894 N2: "x" erscheint/verschwindet mit dem Text (Suche selbst mit Enter) */
        if (code == EN_CHANGE && !g_updating) {
            gbc_vis();
        }
        break;
    case ID_GB_CLEAR: /* leert das Feld; war gesucht, kommt die ungefilterte Liste (Knopfdruck) */
        if (code == BN_CLICKED) {
            g_updating++;
            ui_settext(ctl(ID_GB_SEARCH), "");
            g_updating--;
            if (G.search[0]) {
                gbc_search_submit();
            }
            gbc_vis();
            if (ctl(ID_GB_SEARCH)) {
                SetFocus(ctl(ID_GB_SEARCH));
            }
        }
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
    /* W894: Unterpunkte von Mods (Browse / Library); Elemente von Browse auf P_MODS (vorher Packs > Community) */
    mk(w, K_NAV, ID_NAVSUB_MOD0, PG_ALL, 12, TITLE_H + 16, NAV_W - 24, GFXSUB_H, LT("gui.mod_tab_browse"), 0);
    mk(w, K_NAV, ID_NAVSUB_MOD0 + 1, PG_ALL, 12, TITLE_H + 16, NAV_W - 24, GFXSUB_H, LT("gui.mod_tab_lib"), 0);
    /* W894 N2: ruhige Werkzeugleiste (launcher_gui_mods.c): Titelzeile "Sort" + Auswahl + Refresh-Symbol, Suchfeld volle
     * Breite (Lupe, Platzhalter, "x"; Enter sucht), Segment-Leiste der Arten, darunter die Liste */
    mk(w, K_BTN, ID_GB_REFRESH, P_MODS, CX0 + PKL_W - 18 - MODS_BAR_H, y0 + 8, MODS_BAR_H, MODS_BAR_H,
       LT("gui.gb_refresh"), 0);
    c = mk(w, K_COMBO, ID_GB_SORT, P_MODS, CX0 + PKL_W - 18 - MODS_BAR_H - 8 - MODS_SORT_W, y0 + 8, MODS_SORT_W,
           MODS_BAR_H, "", 0);
    for (i = 0; i < LGB_SORT_N; i++) {
        combo_add(c, LT(kSortKey[i]));
    }
    ComboBox_SetCurSel(c, 0);
    if (mk(w, K_EDIT, ID_GB_SEARCH, P_MODS, CX0 + 18, y0 + MODS_SEARCH_Y, PKL_W - 36, MODS_BAR_H, "", 0)) {
        wchar_t cue[200];
        u8_to_w(LT("gui.gb_search_ph"), cue, 200);
        SendMessageW(ctl(ID_GB_SEARCH), EM_SETCUEBANNER, TRUE, (LPARAM)cue);
        SendMessageW(ctl(ID_GB_SEARCH), EM_LIMITTEXT, 100, 0);
    }
    mk(w, K_BTN, ID_GB_CLEAR, P_MODS, CX0 + PKL_W - 18 - 32, y0 + MODS_SEARCH_Y + 3, 28, MODS_BAR_H - 6,
       LT("gui.mods_clear"), 0);
    for (i = 0; i < MODS_SEG_N; i++) {
        mk(w, K_SEG, MODS_SEG_ID(ID_GB_SEG0, i), P_MODS, CX0 + 18 + i * 92, y0 + MODS_SEG_Y, 88, MODS_BAR_H, LT(g_mods_seg_key[i]),
           0);
    }
    gbc_kind_fill();
    mk(w, K_PKLIST, ID_GB_LIST, P_MODS, CX0 + 18, y0 + MODS_LIST_Y, PKL_W - 36, GB_LIST_H, "", 0);
    mk(w, K_BTN, ID_GB_PREV, P_MODS, CX0 + 18, y0 + GB_FOOT_Y, 40, 28, "\xE2\x80\xB9", 0);
    mk(w, K_BTN, ID_GB_NEXT, P_MODS, CX0 + 18 + 150, y0 + GB_FOOT_Y, 40, 28, "\xE2\x80\xBA", 0);
    mk(w, K_BTN, ID_GB_HOWTO, P_MODS, CX0 + 32, y0 + MODS_LIST_Y + 150, 220, 30, LT("gui.gb_howto"), 0);
    mk(w, K_COMBO, ID_GB_FILE, P_MODS, PKR_X + 18, y0 + GB_FILE_Y, PKR_W - 36, 30, "", 0);
    mk(w, K_ACCENT, ID_GB_INSTALL, P_MODS, PKR_X + 18, y0 + GB_FILE_Y + 62, PKR_W - 36, 32, LT("gui.gb_install"), 0);
    mk(w, K_BTN, ID_GB_CANCEL, P_MODS, PKR_X + PKR_W - 18 - 84, y0 + GB_FILE_Y + 102, 84, 26, LT("gui.gb_cancel"), 0);
    mk(w, K_BTN, ID_GB_VIEW, P_MODS, PKR_X + 18, y0 + GB_LINK_Y, PKR_W - 36, 28, LT("gui.gb_view"), 0);
    mk(w, K_BTN, ID_GB_REPORT, P_MODS, PKR_X + 18, y0 + GB_LINK_Y + 32, PKR_W - 36, 28, LT("gui.gb_report"), 0);
}

void gbc_lang(void)
{
    int i;
    HWND c = ctl(ID_GB_SORT);
    ui_settext(ctl(ID_NAVSUB_MOD0), LT("gui.mod_tab_browse"));
    ui_settext(ctl(ID_NAVSUB_MOD0 + 1), LT("gui.mod_tab_lib"));
    ui_settext(ctl(ID_GB_REFRESH), LT("gui.gb_refresh"));
    ui_settext(ctl(ID_GB_CLEAR), LT("gui.mods_clear"));
    for (i = 0; i < MODS_SEG_N; i++) {
        ui_settext(ctl(MODS_SEG_ID(ID_GB_SEG0, i)), LT(g_mods_seg_key[i]));
    }
    if (ctl(ID_GB_SEARCH)) { /* Platzhalter */
        wchar_t cue[200];
        u8_to_w(LT("gui.gb_search_ph"), cue, 200);
        SendMessageW(ctl(ID_GB_SEARCH), EM_SETCUEBANNER, TRUE, (LPARAM)cue);
    }
    ui_settext(ctl(ID_GB_HOWTO), LT("gui.gb_howto"));
    ui_settext(ctl(ID_GB_CANCEL), LT("gui.gb_cancel"));
    ui_settext(ctl(ID_GB_VIEW), LT("gui.gb_view"));
    ui_settext(ctl(ID_GB_REPORT), LT("gui.gb_report"));
    gbc_kind_fill(); /* W892 */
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

/* Vorschaubild der Zeile (Rueckruf aus mods_paint_row) */
static void gbc_row_thumb(canvas_t *c, int x, int y, int w, int h, void *ctx)
{
    const int i = (int)(INT_PTR)ctx;
    if (i >= 0 && i < LGB_PERPAGE && G.img[i].px && G.img[i].mod == G.list.mods[i].id) {
        gbc_blit(c, &G.img[i], x, y, w, h);
    }
}

/* W894 N2: Zeile wie die Library (launcher_gui_mods.c): Bild, Titel, "von Autor - Datum", Art-Chip, Likes/Aufrufe,
 * Status rechts ("In your library" / "Installed" / "Update available"; nicht installierbar abgeblendet) */
void gbc_draw_row(const DRAWITEMSTRUCT *d)
{
    canvas_t c;
    int i = (int)d->itemID, w = d->rcItem.right - d->rcItem.left, h = d->rcItem.bottom - d->rcItem.top;
    const lgb_mod_t *m;
    char sub[300], dt[32], st[200] = "";
    mods_row_t r;
    int rk, inst, upd, bund;
    memset(&c, 0, sizeof c);
    if (i < 0 || i >= G.list.n || w <= 0 || h <= 0 || !cv_make(&c, w, h)) {
        return;
    }
    m = &G.list.mods[i];
    rk = gbc_row_kind(i);
    inst = gbc_in_library(rk, m->id); /* W894: Pack installiert bzw. Steuerung/VT-Paket in der Library */
    bund = !inst && rk != LGB_KIND_PACK && mlib_bundled_mod(rk, m->id); /* W895: mit Steelbound ausgeliefert */
    upd = (inst || bund) && gbc_update_for_mod(m->id);
    gbc_date(m->t_mod > 0 ? m->t_mod : m->t_added, dt, sizeof dt);
    _snprintf_s(sub, sizeof sub, _TRUNCATE, LT("gui.gb_by"), m->submitter[0] ? m->submitter : "?", dt);
    memset(&r, 0, sizeof r);
    r.title = m->name;
    r.sub = sub;
    r.kind = rk;
    r.likes = m->likes;
    r.views = m->views;
    r.gray = G.rowfmt[i] == 0;
    r.glyph = 0xE8B9; /* Bild */
    if (r.gray) {
        strcpy_s(st, sizeof st, LT(rk != LGB_KIND_PACK ? "gui.gb_nofmt_share" : "gui.gb_nofmt")); /* W892 */
        r.status_col = C_WARN;
    } else if (inst) {
        strcpy_s(st, sizeof st, LT(upd ? "gui.gb_upd_avail" : rk == LGB_KIND_PACK ? "gui.gb_is_inst" : "gui.gb_in_lib"));
        r.status_col = upd ? C_ACCENT_HI : C_OK;
    } else if (bund) { /* W895 */
        strcpy_s(st, sizeof st, LT(upd ? "gui.gb_upd_avail" : "gui.gb_bundled"));
        r.status_col = upd ? C_ACCENT_HI : C_OK;
    }
    r.status = st;
    GdiFlush();
    mods_paint_row(&c, w, h, (d->itemState & ODS_SELECTED) != 0, &r, gbc_row_thumb, (void *)(INT_PTR)i);
    GdiFlush();
    BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, w, h, c.dc, 0, 0, SRCCOPY);
    cv_free(&c);
}

static int gbc_line(int font, const char *t, int x, int y, int w, COLORREF col)
{
    label1(font, t, x, y, w, 16, col);
    return y + 17;
}

/* W894 N2: was an der Stelle der Liste steht, wenn sie keine Zeilen zeigt (eine Zeile, die Leiste bleibt) */
int gbc_msg_state(void)
{
    const int known = G.gs.state == LGB_GS_FOUND || G.gs.state == LGB_GS_CFG;
    if (!G.opened || (G.list_busy && !known)) return GBC_MSG_LOADING;
    if (!known) return GBC_MSG_NOPAGE;
    if (G.list_err) return GBC_MSG_ERROR;
    if (G.list.n > 0) return GBC_MSG_NONE;
    if (G.list_busy) return GBC_MSG_LOADING;
    return G.nocat ? GBC_MSG_NOCAT : GBC_MSG_EMPTY;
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
    /* links: Liste (W894 N2: Werkzeugleiste aus Kindfenstern, "Sort" davor; statt leerer Liste eine Zeile) */
    card(CX0, y0, PKL_W, GB_CARD_H, LT("gui.gb_title_k"));
    L_text(F_TINY, LT("gui.mods_sort"), CX0 + PKL_W - 18 - MODS_BAR_H - 8 - MODS_SORT_W - 64, y0 + 8, 58, MODS_BAR_H,
           C_DIM, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    {
        const int lx = CX0 + 18, ly = y0 + MODS_LIST_Y, lw = PKL_W - 36, lh = GB_LIST_H;
        const int st = gbc_msg_state();
        if (st == GBC_MSG_LOADING) {
            mods_paint_msg(lx, ly, lw, lh, NULL, LT("gui.gb_loading"), C_DIM);
        } else if (st == GBC_MSG_NOPAGE) {
            const int amb = G.gs.state == LGB_GS_AMBIG, err = G.gs.state == LGB_GS_ERR;
            mods_paint_msg(lx, ly, lw, lh, LT(err ? "gui.gb_unreach" : amb ? "gui.gb_ambig" : "gui.gb_nopage"),
                           err ? gbc_err_text(G.gs.err) : LT(amb ? "gui.gb_ambig_txt" : "gui.gb_nopage_txt"), C_DIM);
        } else if (st == GBC_MSG_ERROR) {
            mods_paint_msg(lx, ly, lw, lh, NULL, gbc_err_text(G.list_err), C_WARN);
        } else if (st == GBC_MSG_NOCAT) { /* W892: keine Eintraege dieser Art (Kategorie fehlt oder leer) */
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gb_nocat"),
                        G.kind == LGB_KIND_LOADOUT ? "Loadouts" : G.kind == LGB_KIND_COLORS ? "Color Pattern"
                        : G.kind == LGB_KIND_INSIG ? "Insignia" : "Controls");
            mods_paint_msg(lx, ly, lw, lh, NULL, t, C_DIM);
        } else if (st == GBC_MSG_EMPTY) {
            if (G.search[0]) {
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gb_empty_q"), G.search);
            } else {
                strcpy_s(t, sizeof t, LT(G.kind == LGB_KIND_PACK ? "gui.gb_empty" : G.kind == LGB_KIND_ALL ? "gui.gb_empty_all"
                                                                                                         : "gui.gb_empty_share"));
            }
            mods_paint_msg(lx, ly, lw, lh, NULL, t, C_DIM);
        }
        if (known) {
            int pages = (G.list.total + LGB_PERPAGE - 1) / LGB_PERPAGE;
            if (G.list_busy && G.list.n > 0) {
                label1(F_TINY, LT("gui.gb_loading"), CX0 + 18 + 70, y0 + GB_FOOT_Y + 6, 76, 16, C_DIM);
            } else {
                _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gb_page"), G.page, pages < 1 ? 1 : pages);
                L_text(F_TINY, t, CX0 + 18 + 44, y0 + GB_FOOT_Y, 102, 28, C_DIM, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
            }
            if (G.note[0] || G.capped) { /* W892 Nachtrag 2: Katalog nur teilweise geholt -> Suche empfehlen */
                label1(F_TINY, G.note[0] ? G.note : LT("gui.gb_capped"), CX0 + 18, y0 + GB_FOOT_Y + 32, PKL_W - 36, 16,
                       C_DIM);
            }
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
        if (G.det.downloads > 0 || G.det.likes > 0) { /* W894 N2: Downloads/Likes der Profilseite (falls geliefert) */
            char a[64] = "", b[64] = "";
            if (G.det.downloads > 0) _snprintf_s(a, sizeof a, _TRUNCATE, LT("gui.gb_dls"), G.det.downloads);
            if (G.det.likes > 0) _snprintf_s(b, sizeof b, _TRUNCATE, LT("gui.gb_likes"), G.det.likes);
            _snprintf_s(t, sizeof t, _TRUNCATE, "%s%s%s", a, a[0] && b[0] ? " \xC2\xB7 " : "", b);
            y = gbc_line(F_TINY, t, x, y, w, C_DIM);
        }
        if (G.det.credits[0]) {
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.gb_credits"), G.det.credits);
            label(F_TINY, t, x, y, w, 30, C_DIM);
            y += 32;
        }
        label(F_TINY, G.det.text[0] ? G.det.text : LT("gui.gb_nodesc"), x, y + 2, w, y0 + GB_FILE_Y - 8 - (y + 2),
              C_TEXT);
        if (G.nf == 0) {
            const int sh = gbc_row_kind(G.sel) != LGB_KIND_PACK; /* W892; W894: Art der Zeile */
            label(F_SEMI, LT(sh ? "gui.gb_nofmt_share" : "gui.gb_nofmt"), x, y0 + GB_FILE_Y, w, 20, C_WARN);
            label(F_TINY, LT(sh ? "gui.gb_nofmt_share_txt" : "gui.gb_nofmt_txt"), x, y0 + GB_FILE_Y + 22, w, 60, C_DIM);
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
        if (G.installing && G.inst_mod == m->id) { /* Fortschritt (W894: nur beim Mod, der laedt) */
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

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_gui_gbanana_test.inc"
#endif
