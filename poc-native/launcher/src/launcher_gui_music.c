/* launcher_gui_music.c - W601 BOOMBOX-OWN (#159): Seite "Music" - eigene Musik auf der BOOM BOX (SB und LoC).
 *
 * Oben: Schalter "Own music on the BOOM BOX (Experimental)" und "VT radio sound" (je Spiel, [audio] boombox_own /
 * boombox_radio in user.cfg bzw. user_loc.cfg, Standard aus = Original-Tapes) mit Erklaerung je Spiel.
 * Darunter die gemeinsame Bibliothek (<Datenordner>\music\boombox.txt, music_lib.c, auch vom Client gelesen):
 * Soundtracks (Kassetten) anlegen, umbenennen, entfernen, ordnen; Lieder per Dateiauswahl, Ordner oder Ziehen &
 * Ablegen hinzufuegen, ordnen, entfernen; Format je Lied (Kopf-Erkennung), fehlende/unbekannte Dateien markiert.
 * SB: ein Soundtrack ist das Band fuer die 8 Kassetten (Lied 1..8). Keine Dekoder im Launcher (nur Kopf lesen),
 * keine neuen Importe (Dateiauswahl/Ordnerwahl/Ziehen gab es schon). Steelbound liefert keine Musik mit. */
#include "launcher_gui_int.h"
#include "music_lib.h"

static ml_lib_t g_mus;
static int g_mus_loaded, g_mus_st = -1, g_mus_shot, g_mus_selftest;
static int g_mus_ren; /* W629: Umbenennen laeuft (Namensfeld + Save/Cancel statt der Knopfzeilen) */
static int g_mus_shot_ren; /* W629: --state music_rename */
static void mu_ren_begin(void);
static void mu_fill(void);
static int mu_save(void);
static int g_mus_fmt[ML_MAX_TRACKS]; /* Format je Lied des gewaehlten Soundtracks (Anzeige) */

#define MU_CARD1_H 128
#define MU_Y2 (CY0 + MU_CARD1_H + 12)
#define MU_CARD2_H (496 - MU_CARD1_H - 12)
#define MU_LW 236 /* linke Spalte (Soundtracks) */
#define MU_RX (CX0 + 18 + MU_LW + 18)
#define MU_RW (CW - 18 - MU_LW - 18 - 18)

void music_lib_path(char *out, size_t cap)
{
    char acp[1024], base[1100];
    if (u8_GetEnv("SB_MUSIC_LIB", out, (int)cap) > 0 && out[0]) { /* Tests: eigener Ort */
        return;
    }
    if (sb_userdata_path_peek(SB_UD_ROOT, acp, sizeof acp) == 1) {
        u8_from_acp(acp, base, sizeof base);
    } else {
        strcpy_s(base, sizeof base, g_client_dir[0] ? g_client_dir : ".");
    }
    ml_default_path(base, out, cap);
}

/* Shots/Belege: bereinigte Beispielbibliothek (erfundene Pfade, nie die echte Bibliothek oder Benutzernamen) */
void music_shot_fixture(int on)
{
    static const char *const t1[] = { "Music\\Night Drive\\Night Drive.mp3", "Music\\Night Drive\\Neon Rain.flac",
                                      "Music\\Night Drive\\Low Clouds.ogg", "Music\\Night Drive\\Tape Hiss.wav",
                                      "Music\\Night Drive\\Old Radio.wma", "Music\\Night Drive\\Missing Track.mp3" };
    int i;
    g_mus_shot = on;
    if (!on) {
        g_mus_loaded = 0;
        return;
    }
    ml_free(&g_mus);
    i = ml_add_st(&g_mus, "Night Drive");
    for (i = 0; i < 6; i++) {
        ml_add_track(&g_mus, 0, t1[i]);
    }
    ml_add_st(&g_mus, "Patrol mix");
    ml_add_track(&g_mus, 1, "Music\\Patrol\\Theme.mp3");
    g_mus.sb_tape = 1;
    g_mus_loaded = 1;
    g_mus_st = 0;
}

static int mu_fmt_of(const char *p)
{
    if (g_mus_shot) { /* Fixture: Format aus der Endung, eine Datei absichtlich "fehlt" */
        const char *d = strrchr(p, '.');
        if (strstr(p, "Missing")) return ML_FMT_MISSING;
        if (!d) return ML_FMT_UNKNOWN;
        if (!_stricmp(d, ".mp3")) return ML_FMT_MP3;
        if (!_stricmp(d, ".flac")) return ML_FMT_FLAC;
        if (!_stricmp(d, ".ogg")) return ML_FMT_OGG;
        if (!_stricmp(d, ".wav")) return ML_FMT_WAV;
        if (!_stricmp(d, ".wma")) return ML_FMT_WMA;
        return ML_FMT_UNKNOWN;
    }
    return ml_probe(p);
}

static void mu_load(void)
{
    char p[1100];
    if (g_mus_shot) {
        return;
    }
    music_lib_path(p, sizeof p);
    if (ml_load(&g_mus, p) < 0) {
        set_status_k(LT("gui.mus_st_loaderr"), 2);
    }
    g_mus_loaded = 1;
    if (g_mus_st >= g_mus.n) {
        g_mus_st = g_mus.n - 1;
    }
    if (g_mus_st < 0 && g_mus.n > 0) {
        g_mus_st = 0;
    }
}

static int mu_save(void)
{
    char p[1100];
    if (g_mus_shot) {
        return 0;
    }
    music_lib_path(p, sizeof p);
    if (ml_save(&g_mus, p) != 0) {
        set_status_k(LT("gui.mus_st_saveerr"), 2);
        return -1;
    }
    return 0;
}

static void lb_add(HWND lb, const char *u8)
{
    wchar_t w[1200];
    u8_to_w(u8, w, 1200);
    SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)w);
}

static void mu_fill(void)
{
    HWND ls = ctl(ID_MUS_STLIST), lt = ctl(ID_MUS_TRLIST);
    int i, sb = g_game != LGAME_LOC, tape = ml_sb_tape_index(&g_mus);
    char t[ML_PATH + 200];
    if (!ls || !lt) {
        return;
    }
    SendMessageW(ls, WM_SETREDRAW, FALSE, 0);
    SendMessageW(lt, WM_SETREDRAW, FALSE, 0);
    SendMessageW(ls, LB_RESETCONTENT, 0, 0);
    SendMessageW(lt, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < g_mus.n; i++) {
        _snprintf_s(t, sizeof t, _TRUNCATE, "%s%s  (%d)", sb && i == tape ? "\xE2\x98\x85 " : "", g_mus.st[i].name,
                    g_mus.st[i].n);
        lb_add(ls, t);
    }
    if (g_mus_st >= 0 && g_mus_st < g_mus.n) {
        const ml_st_t *s = &g_mus.st[g_mus_st];
        SendMessageW(ls, LB_SETCURSEL, (WPARAM)g_mus_st, 0);
        for (i = 0; i < s->n; i++) {
            char dn[ML_NAME], slot[48] = "";
            int f = g_mus_fmt[i] = mu_fmt_of(s->t[i]);
            ml_display_name(s->t[i], dn, sizeof dn);
            if (sb && g_mus_st == tape && i < ML_SB_SLOTS) {
                _snprintf_s(slot, sizeof slot, _TRUNCATE, LT("gui.mus_slot"), i + 1);
            }
            if (!slot[0]) {
                _snprintf_s(slot, sizeof slot, _TRUNCATE, "%02d", i + 1);
            }
            _snprintf_s(t, sizeof t, _TRUNCATE, "%s  %s   \xC2\xB7  %s", slot, dn,
                        f == ML_FMT_MISSING ? LT("gui.mus_bad_missing")
                        : f == ML_FMT_UNKNOWN ? LT("gui.mus_bad_fmt") : ml_fmt_name(f));
            lb_add(lt, t);
        }
    } /* W629: Namensfeld fuellt nur mu_ren_begin (sonst ueberschriebe ein Neuzeichnen die Eingabe) */
    SendMessageW(ls, WM_SETREDRAW, TRUE, 0);
    SendMessageW(lt, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(ls, NULL, TRUE);
    InvalidateRect(lt, NULL, TRUE);
}

void music_build_controls(HWND w)
{
    int y = MU_Y2 + 44;
    mk(w, K_TOGGLE, ID_MUS_ON, P_MUSIC, CX0 + 18, CY0 + 44, 400, 28, LT("gui.mus_on"), 0);
    mk(w, K_TOGGLE, ID_MUS_RADIO, P_MUSIC, CX0 + CW - 18 - 230, CY0 + 44, 230, 28, LT("gui.mus_radio"), 0);
    /* links: Soundtracks. W629 (Nutzer 30.11.): Liste so hoch wie die Liederliste; Umbenennen direkt (Knopf
     * "Rename", Doppelklick oder F2): Namensfeld an Stelle der Knopfzeile, darunter Save/Cancel, Enter/Esc. */
    mk(w, K_LIST, ID_MUS_STLIST, P_MUSIC, CX0 + 18, y, MU_LW, 210, "", 0);
    mk(w, K_EDIT, ID_MUS_NAME, P_MUSIC, CX0 + 18, y + 218, MU_LW, 28, "", 0);
    mk(w, K_BTN, ID_MUS_STNEW, P_MUSIC, CX0 + 18, y + 218, 76, 28, LT("gui.mus_new"), 0);
    mk(w, K_BTN, ID_MUS_STREN, P_MUSIC, CX0 + 18 + 80, y + 218, 76, 28, LT("gui.mus_rename"), 0);
    mk(w, K_BTN, ID_MUS_STDEL, P_MUSIC, CX0 + 18 + 160, y + 218, 76, 28, LT("gui.mus_stdel"), 0);
    mk(w, K_BTN, ID_MUS_STUP, P_MUSIC, CX0 + 18, y + 252, 40, 28, "\xE2\x86\x91", 0);
    mk(w, K_BTN, ID_MUS_STDN, P_MUSIC, CX0 + 18 + 44, y + 252, 40, 28, "\xE2\x86\x93", 0);
    mk(w, K_BTN, ID_MUS_TAPE, P_MUSIC, CX0 + 18 + 88, y + 252, MU_LW - 88, 28, LT("gui.mus_tape"), 0);
    mk(w, K_ACCENT, ID_MUS_RENOK, P_MUSIC, CX0 + 18, y + 252, (MU_LW - 6) / 2, 28, LT("gui.mus_ren_ok"), 0);
    mk(w, K_BTN, ID_MUS_RENCANCEL, P_MUSIC, CX0 + 18 + (MU_LW - 6) / 2 + 6, y + 252, MU_LW - (MU_LW - 6) / 2 - 6, 28,
       LT("gui.mus_ren_cancel"), 0);
    if (ctl(ID_MUS_NAME)) {
        SendMessageW(ctl(ID_MUS_NAME), EM_LIMITTEXT, ML_NAME - 1, 0);
    }
    /* rechts: Lieder */
    mk(w, K_LIST, ID_MUS_TRLIST, P_MUSIC, MU_RX, y, MU_RW, 210, "", 0);
    mk(w, K_BTN, ID_MUS_ADDF, P_MUSIC, MU_RX, y + 218, 120, 28, LT("gui.mus_addf"), 0);
    mk(w, K_BTN, ID_MUS_ADDD, P_MUSIC, MU_RX + 124, y + 218, 120, 28, LT("gui.mus_addd"), 0);
    mk(w, K_BTN, ID_MUS_TRDEL, P_MUSIC, MU_RX + 248, y + 218, 74, 28, LT("gui.mus_del"), 0);
    mk(w, K_BTN, ID_MUS_TRUP, P_MUSIC, MU_RX + MU_RW - 76, y + 218, 36, 28, "\xE2\x86\x91", 0);
    mk(w, K_BTN, ID_MUS_TRDN, P_MUSIC, MU_RX + MU_RW - 36, y + 218, 36, 28, "\xE2\x86\x93", 0);
}

void music_relabel(void)
{
    ui_settext(ctl(ID_MUS_ON), LT("gui.mus_on"));
    ui_settext(ctl(ID_MUS_RADIO), LT("gui.mus_radio"));
    ui_settext(ctl(ID_MUS_STNEW), LT("gui.mus_new"));
    ui_settext(ctl(ID_MUS_STREN), LT("gui.mus_rename"));
    ui_settext(ctl(ID_MUS_STDEL), LT("gui.mus_stdel"));
    ui_settext(ctl(ID_MUS_RENOK), LT("gui.mus_ren_ok"));
    ui_settext(ctl(ID_MUS_RENCANCEL), LT("gui.mus_ren_cancel"));
    ui_settext(ctl(ID_MUS_TAPE), LT("gui.mus_tape"));
    ui_settext(ctl(ID_MUS_ADDF), LT("gui.mus_addf"));
    ui_settext(ctl(ID_MUS_ADDD), LT("gui.mus_addd"));
    ui_settext(ctl(ID_MUS_TRDEL), LT("gui.mus_del"));
    if (g_mus_loaded) {
        mu_fill();
    }
}

int music_visible(const uictl_t *u, int page)
{
    if (u->id == ID_MUS_NAME || u->id == ID_MUS_RENOK || u->id == ID_MUS_RENCANCEL) { /* W629: nur beim Umbenennen */
        return page == P_MUSIC && g_mus_ren;
    }
    if (u->id == ID_MUS_STNEW || u->id == ID_MUS_STREN || u->id == ID_MUS_STDEL || u->id == ID_MUS_STUP ||
        u->id == ID_MUS_STDN) { /* W629: weichen dem Namensfeld */
        return page == P_MUSIC && !g_mus_ren;
    }
    if (u->id == ID_MUS_TAPE) {
        return page == P_MUSIC && g_game != LGAME_LOC && !g_mus_ren; /* Band fuer die 8 Kassetten gibt es nur in SB */
    }
    return -1;
}

/* W629: Umbenennen beginnen (Knopf, Doppelklick, F2; nach "New" sofort): Namensfeld mit dem Namen, alles markiert */
static void mu_ren_begin(void)
{
    HWND e = ctl(ID_MUS_NAME);
    if (g_mus_st < 0 || g_mus_st >= g_mus.n || !e) {
        set_status(LT("gui.mus_ren_nosel"));
        return;
    }
    g_mus_ren = 1;
    ui_settext(e, g_mus.st[g_mus_st].name);
    ui_refresh_visibility();
    if (g_o.shot == 0) {
        SetFocus(e);
    }
    SendMessageW(e, EM_SETSEL, 0, -1);
    set_status(LT("gui.mus_ren_how"));
    redraw_all();
}

/* W629: Umbenennen beenden (save = Name uebernehmen). Leerer Name: Hinweis, Feld bleibt offen. 1 = beendet. */
static int mu_ren_end(int save)
{
    if (!g_mus_ren) {
        return 1;
    }
    if (save && g_mus_st >= 0 && g_mus_st < g_mus.n) {
        char nm[ML_NAME], t[ML_NAME + 120];
        size_t k;
        ui_gettext(ctl(ID_MUS_NAME), nm, sizeof nm);
        for (k = strlen(nm); k > 0 && (nm[k - 1] == ' ' || nm[k - 1] == '\t'); k--) {
            nm[k - 1] = '\0';
        }
        if (!nm[0]) {
            set_status_k(LT("gui.mus_ren_empty"), 2);
            return 0;
        }
        strcpy_s(g_mus.st[g_mus_st].name, sizeof g_mus.st[g_mus_st].name, nm);
        mu_save();
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.mus_ren_done"), nm);
        set_status_k(t, 1);
    } else {
        set_status(LT("gui.mus_ren_undo"));
    }
    g_mus_ren = 0;
    ui_refresh_visibility();
    if (g_o.shot == 0 && ctl(ID_MUS_STLIST)) {
        SetFocus(ctl(ID_MUS_STLIST));
    }
    mu_fill();
    redraw_all();
    return 1;
}

/* W629: Tasten aus der Nachrichtenschleife (Enter/Esc im Namensfeld, F2 in der Soundtrack-Liste). 1 = verbraucht. */
int music_key(HWND focus, WPARAM vk)
{
    if (g_page != P_MUSIC || !focus) {
        return 0;
    }
    if (g_mus_ren && focus == ctl(ID_MUS_NAME) && (vk == VK_RETURN || vk == VK_ESCAPE)) {
        mu_ren_end(vk == VK_RETURN);
        return 1;
    }
    if (!g_mus_ren && vk == VK_F2 && focus == ctl(ID_MUS_STLIST)) {
        mu_ren_begin();
        return 1;
    }
    return 0;
}

int music_renaming(void) { return g_mus_ren; }

void music_page_shown(void)
{
    if (g_mus_ren) { /* W629: Seitenwechsel bricht das Umbenennen ab */
        g_mus_ren = 0;
        ui_refresh_visibility();
    }
    if (g_o.shot == 2 && !g_mus_shot && !g_mus_selftest) { /* --ui-shot: nie die echte Bibliothek (Pfade/Benutzername) zeigen */
        music_shot_fixture(1);
    }
    if (!g_mus_loaded || !g_mus_shot) {
        mu_load();
    }
    mu_fill();
    if (g_mus_shot_ren && g_mus_shot && g_mus.n > 0) { /* W629: Bild mit offenem Namensfeld (Name wird getippt) */
        g_mus_st = 0;
        mu_fill();
        mu_ren_begin();
        ui_settext(ctl(ID_MUS_NAME), "Night Drive (live)");
    }
}

void music_shot_rename(int on)
{
    g_mus_shot_ren = on;
}

void music_from_settings(const launcher_settings_t *s)
{
    ui_set_checked(ID_MUS_ON, s->boombox_own ? 1 : 0);
    ui_set_checked(ID_MUS_RADIO, s->boombox_radio ? 1 : 0);
}

void music_to_settings(launcher_settings_t *s)
{
    s->boombox_own = ui_checked(ID_MUS_ON) ? 1 : 0;
    s->boombox_radio = ui_checked(ID_MUS_RADIO) ? 1 : 0;
}

void paint_music(void)
{
    char t[1400], p[1100];
    int y2 = MU_Y2;
    card(CX0, CY0, CW, MU_CARD1_H, LT("gui.mus_card"));
    label(F_TINY, LT(g_game == LGAME_LOC ? "gui.mus_txt_loc" : "gui.mus_txt_sb"), CX0 + 18, CY0 + 78, CW - 36, 46,
          C_DIM);
    card(CX0, y2, CW, MU_CARD2_H, LT("gui.mus_lib"));
    if (g_mus_st >= 0 && g_mus_st < g_mus.n) {
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.mus_tracks"), g_mus.st[g_mus_st].name);
    } else {
        strcpy_s(t, sizeof t, LT(g_mus.n ? "gui.mus_nosel" : "gui.mus_empty"));
    }
    label1(F_SMALL, t, MU_RX, y2 + 14, MU_RW, 22, C_DIM);
    if (g_mus_shot) {
        strcpy_s(p, sizeof p, "%LOCALAPPDATA%\\Steelbound\\music\\boombox.txt");
    } else {
        music_lib_path(p, sizeof p);
    }
    label(F_TINY, LT("gui.mus_hint"), MU_RX, y2 + 44 + 252, MU_RW, 34, C_FAINT);
    _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.mus_path"), p);
    label1(F_TINY, t, CX0 + 18, y2 + MU_CARD2_H - 26, CW - 36, 16, C_FAINT);
}

/* ---- Hinzufuegen ---- */
static int mu_add_file(const char *u8, int *bad)
{
    if (!ml_ext_ok(u8)) {
        (*bad)++;
        return 0;
    }
    return ml_add_track(&g_mus, g_mus_st, u8) >= 0 ? 1 : 0;
}

static int mu_add_dir(const char *dir, int depth, int *bad)
{
    wchar_t pat[1200];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int added = 0;
    char d8[1100];
    _snprintf_s(d8, sizeof d8, _TRUNCATE, "%s\\*", dir);
    u8_to_w(d8, pat, 1200);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        char nm[600], full[1700];
        if (fd.cFileName[0] == L'.') {
            continue;
        }
        w_to_u8(fd.cFileName, nm, sizeof nm);
        _snprintf_s(full, sizeof full, _TRUNCATE, "%s\\%s", dir, nm);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth < 2) {
                added += mu_add_dir(full, depth + 1, bad);
            }
        } else if (ml_ext_ok(full)) {
            added += mu_add_file(full, bad);
        }
    } while (FindNextFileW(h, &fd) && g_mus.st[g_mus_st].n < ML_MAX_TRACKS);
    FindClose(h);
    return added;
}

int music_add_paths_u8(const char *const *paths, int n)
{
    int k, added = 0, bad = 0;
    char t[300];
    if (!g_mus_loaded) {
        mu_load();
    }
    if (g_mus.n == 0) { /* erster Soundtrack entsteht beim ersten Hinzufuegen */
        g_mus_st = ml_add_st(&g_mus, LT("gui.mus_st_def"));
    }
    if (g_mus_st < 0 || g_mus_st >= g_mus.n) {
        g_mus_st = 0;
    }
    for (k = 0; k < n; k++) {
        if (is_dir_u8(paths[k])) {
            added += mu_add_dir(paths[k], 0, &bad);
        } else {
            added += mu_add_file(paths[k], &bad);
        }
    }
    if (added) {
        mu_save();
        _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.mus_st_added"), added);
        set_status_k(t, 1);
    } else {
        set_status_k(LT(g_mus.st[g_mus_st].n >= ML_MAX_TRACKS ? "gui.mus_st_full" : "gui.mus_st_none"), 2);
    }
    mu_fill();
    redraw_all();
    return added;
}

void music_drop(HDROP hd)
{
    UINT n = DragQueryFileW(hd, 0xFFFFFFFF, NULL, 0), k;
    char **v = (char **)calloc(n ? n : 1, sizeof *v);
    int m = 0;
    for (k = 0; v && k < n; k++) {
        wchar_t w[MAX_PATH * 2];
        if (DragQueryFileW(hd, k, w, MAX_PATH * 2) && (v[m] = (char *)malloc(ML_PATH)) != NULL) {
            w_to_u8(w, v[m], ML_PATH);
            m++;
        }
    }
    DragFinish(hd);
    if (v && m) {
        music_add_paths_u8((const char *const *)v, m);
    }
    for (k = 0; v && k < (UINT)m; k++) {
        free(v[k]);
    }
    free(v);
}

static void mu_pick_files(void)
{
    OPENFILENAMEW ofn;
    wchar_t *buf, filter[200], title[160];
    if (g_o.shot != 0) { /* Offscreen-/Testbetrieb: kein Dialog */
        printf("[browse] music files\n");
        return;
    }
    buf = (wchar_t *)calloc(32768, sizeof(wchar_t));
    if (!buf) {
        return;
    }
    memcpy(filter, L"Music (mp3, ogg, flac, wav, wma)\0*.mp3;*.ogg;*.oga;*.flac;*.wav;*.wma\0\0",
           sizeof L"Music (mp3, ogg, flac, wav, wma)\0*.mp3;*.ogg;*.oga;*.flac;*.wav;*.wma\0\0");
    u8_to_w(LT("gui.mus_addf"), title, 160);
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = 32768;
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        /* eine Datei: voller Pfad; mehrere: Ordner \0 Datei \0 Datei \0\0 */
        const wchar_t *dir = buf, *f = buf + wcslen(buf) + 1;
        char *v[256];
        int m = 0;
        if (!*f) {
            v[m] = (char *)malloc(ML_PATH);
            if (v[m]) {
                w_to_u8(dir, v[m], ML_PATH);
                m++;
            }
        }
        for (; *f && m < 256; f += wcslen(f) + 1) {
            wchar_t full[1200];
            _snwprintf_s(full, 1200, _TRUNCATE, L"%s\\%s", dir, f);
            v[m] = (char *)malloc(ML_PATH);
            if (v[m]) {
                w_to_u8(full, v[m], ML_PATH);
                m++;
            }
        }
        if (m) {
            music_add_paths_u8((const char *const *)v, m);
        }
        while (m > 0) {
            free(v[--m]);
        }
    }
    free(buf);
}

static void mu_pick_dir(void)
{
    BROWSEINFOW bi;
    LPITEMIDLIST pidl;
    wchar_t wd[MAX_PATH], title[160];
    if (g_o.shot != 0) {
        printf("[browse] music folder\n");
        return;
    }
    memset(&bi, 0, sizeof bi);
    bi.hwndOwner = g_hwnd;
    u8_to_w(LT("gui.mus_pick"), title, 160);
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        if (SHGetPathFromIDListW(pidl, wd)) {
            char d[ML_PATH];
            const char *v[1];
            w_to_u8(wd, d, sizeof d);
            v[0] = d;
            music_add_paths_u8(v, 1);
        }
        CoTaskMemFree(pidl);
    }
}

int music_command(int id, int code)
{
    HWND lt = ctl(ID_MUS_TRLIST);
    int ti = lt ? (int)SendMessageW(lt, LB_GETCURSEL, 0, 0) : -1;
    if ((id < ID_MUS_ON || id > ID_MUS_TRDN) && id != ID_MUS_RENOK && id != ID_MUS_RENCANCEL) {
        return 0;
    }
    if (!g_mus_loaded) {
        mu_load();
    }
    if (id == ID_MUS_STLIST) {
        if (code == LBN_SELCHANGE) {
            int s = (int)SendMessageW(ctl(ID_MUS_STLIST), LB_GETCURSEL, 0, 0);
            if (g_mus_ren && s != g_mus_st) {
                mu_ren_end(0); /* W629: anderer Soundtrack gewaehlt = Umbenennen abgebrochen */
            }
            if (s >= 0 && s < g_mus.n) {
                g_mus_st = s;
                mu_fill();
                redraw_all();
            }
        } else if (code == LBN_DBLCLK && !g_mus_ren) {
            mu_ren_begin(); /* W629: Doppelklick = umbenennen */
        }
        return 1;
    }
    if (id == ID_MUS_RENOK || id == ID_MUS_RENCANCEL) { /* W629 */
        if (code == BN_CLICKED) {
            mu_ren_end(id == ID_MUS_RENOK);
        }
        return 1;
    }
    if (id == ID_MUS_TRLIST || id == ID_MUS_NAME) {
        return 1;
    }
    if (code != BN_CLICKED) {
        return 1;
    }
    switch (id) {
    case ID_MUS_ON:
        ui_set_checked(ID_MUS_ON, !ui_checked(ID_MUS_ON));
        set_status_k(LT(ui_checked(ID_MUS_ON) ? "gui.mus_st_on" : "gui.mus_st_off"), 1);
        break;
    case ID_MUS_RADIO:
        ui_set_checked(ID_MUS_RADIO, !ui_checked(ID_MUS_RADIO));
        set_status_k(LT(ui_checked(ID_MUS_RADIO) ? "gui.mus_st_radio_on" : "gui.mus_st_radio_off"), 1);
        break;
    case ID_MUS_STNEW: { /* W629: neuer Soundtrack mit Vorgabenamen, gleich im Umbenennen (Name direkt tippen) */
        char nm[ML_NAME];
        int s;
        _snprintf_s(nm, sizeof nm, _TRUNCATE, "%s %d", LT("gui.mus_st_def"), g_mus.n + 1);
        s = ml_add_st(&g_mus, nm);
        if (s < 0) {
            set_status_k(LT("gui.mus_st_stfull"), 2);
        } else {
            g_mus_st = s;
            mu_save();
            mu_fill();
            mu_ren_begin();
            return 1;
        }
        break;
    }
    case ID_MUS_STREN: /* W629: Namensfeld oeffnen (vorher: Text aus einem immer sichtbaren Feld uebernehmen) */
        mu_ren_begin();
        return 1;
    case ID_MUS_STDEL:
        if (g_mus_st >= 0 && g_mus_st < g_mus.n) {
            ml_del_st(&g_mus, g_mus_st);
            if (g_mus_st >= g_mus.n) {
                g_mus_st = g_mus.n - 1;
            }
            mu_save();
        }
        break;
    case ID_MUS_STUP:
    case ID_MUS_STDN:
        if (g_mus_st >= 0) {
            g_mus_st = ml_move_st(&g_mus, g_mus_st, id == ID_MUS_STUP ? -1 : 1);
            mu_save();
        }
        break;
    case ID_MUS_TAPE:
        if (g_mus_st >= 0 && g_mus_st < g_mus.n) {
            char t[300];
            g_mus.sb_tape = g_mus_st + 1;
            mu_save();
            _snprintf_s(t, sizeof t, _TRUNCATE, LT("gui.mus_st_tape"), g_mus.st[g_mus_st].name);
            set_status_k(t, 1);
        }
        break;
    case ID_MUS_ADDF:
        mu_pick_files();
        return 1;
    case ID_MUS_ADDD:
        mu_pick_dir();
        return 1;
    case ID_MUS_TRDEL:
        if (g_mus_st >= 0 && ti >= 0 && ml_del_track(&g_mus, g_mus_st, ti) == 0) {
            mu_save();
            mu_fill();
            if (ti >= g_mus.st[g_mus_st].n) {
                ti--;
            }
            SendMessageW(lt, LB_SETCURSEL, (WPARAM)ti, 0);
            redraw_all();
            return 1;
        }
        set_status(LT("gui.mus_st_nosel"));
        return 1;
    case ID_MUS_TRUP:
    case ID_MUS_TRDN:
        if (g_mus_st >= 0 && ti >= 0) {
            int nt = ml_move_track(&g_mus, g_mus_st, ti, id == ID_MUS_TRUP ? -1 : 1);
            if (nt != ti) {
                mu_save();
            }
            mu_fill();
            SendMessageW(lt, LB_SETCURSEL, (WPARAM)nt, 0);
            redraw_all();
        }
        return 1;
    }
    mu_fill();
    redraw_all();
    return 1;
}

#if SB_LAUNCHER_SELFTEST /* W939 V9: Selbsttest/Testzugriffe nur im Test-Launcher */
#include "launcher_gui_music_test.inc"
#endif
