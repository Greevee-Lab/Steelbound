/* launcher_gui_wpreset.c - W873 LOADOUT-DEFAULTS (#263, Nutzer 13.12.): Werkzeug-Karte "Community default loadouts"
 * auf LoC > Tools (dritte Karte, vor dem internen Testpartner).
 *  - Schalter "Use for new pilots": loc_wpreset=0/1 in user_loc.cfg (liest der Client, loc_wpreset.c; vorgemerkt, solange
 *    die Datei fehlt, wie W473). Standard LWPL_DEFAULT_ON (aus, bis der Nutzer entscheidet). Kein Preset, nicht
 *    Experimental (aendert nur die Vorbelegung neuer Piloten, keine Darstellung).
 *  - "Apply now": Tabelle in die vorhandenen Piloten schreiben (launcher_wpreset.c) - nur ohne laufendes Spiel, mit
 *    Rueckfrage, Sicherung vorher. "Undo": juengste Sicherung zurueck (nur unveraenderte Dateien).
 *  - Tabelle fehlt (<Programmordner>\data\loc_loadouts_community.txt): Schalter und Apply grau, Hinweis in der Karte.
 * ASCII-Quelltext; Texte in lang/*.lang (gui.wpl_*). */
#include "launcher_gui_int.h"
#include "launcher_wpreset.h"
#include "loc_wpreset.h"
#include "launcher_wpjson.h" /* W892 */

int wpx_active(lwj_doc_t *d); /* W892 launcher_gui_wpshare.c: aktive Konfiguration (0 Community, 1 eigene, -1 keine) */

int g_loc_wpreset = LWPL_DEFAULT_ON;
static int s_wpl_pending;         /* 1 = Wert wartet auf user_loc.cfg (wird beim ersten Speichern nachgetragen) */

int loc_cfg_setkey(const char *key, const char *val); /* launcher_gui_loc.c: user_loc.cfg (2 = Datei fehlt) */

/* W892: mitgelieferte Community-Tabelle (Programmordner) */
void wpl_default_path(wchar_t *out, size_t cap)
{
    char p[1200];
    if (g_wpl_test_table[0]) {
        wcscpy_s(out, cap, g_wpl_test_table);
        return;
    }
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s\\%s", g_client_dir, LOC_WPRESET_TABLE_REL);
    u8_to_w(p, out, (int)cap);
}

/* W892: aktive Tabelle (eigene nach Import, sonst die mitgelieferte; launcher_gui_wpshare.c) */
void wpl_table_path(wchar_t *out, size_t cap)
{
    wpx_table_path(out, cap);
}

/* Tabelle vorhanden und mit mindestens einem Eintrag lesbar */
int wpl_table_ok(void)
{
    static lwp_entry e[LWPL_MAXE];
    wchar_t p[1200];
    int bad;
    wpl_table_path(p, 1200);
    return lwpl_table_load(p, e, LWPL_MAXE, &bad) > 0;
}

void wpl_hdd(wchar_t *out, size_t cap)
{
    char d[1200];
    wchar_t w[1200];
    if (g_wpl_test_hdd[0]) {
        wcscpy_s(out, cap, g_wpl_test_hdd);
        return;
    }
    loctab_data_dir(d, sizeof d);
    strcat_s(d, sizeof d, "\\hdd_LOC"); /* wie der Startweg: hdd_root=<loc>\hdd, Client haengt _LOC an */
    u8_to_w(d, w, 1200);
    lwpl_active_hdd(w, out, cap);
}

static int wpl_running(void)
{
    return g_wpl_test_running >= 0 ? g_wpl_test_running : client_running();
}

static int wpl_confirm(const char *text)
{
    return g_wpl_confirm_auto >= 0 ? g_wpl_confirm_auto : ui_confirm(text, LT("gui.wpl_title"));
}

/* W892: fuer launcher_gui_wpshare.c */
int wpl_is_running(void)
{
    return wpl_running();
}

int wpl_confirm_q(const char *text)
{
    return wpl_confirm(text);
}

/* Wert aus user_loc.cfg (letzte Zeile gewinnt, nur genau 0/1). */
void wpl_load(void)
{
    char lp[1200], line[256];
    FILE *f = NULL;
    g_loc_wpreset = LWPL_DEFAULT_ON;
    s_wpl_pending = 0;
    game_cfg_path(LGAME_LOC, lp, sizeof lp);
    if (u8_fopen_s(&f, lp, "r") != 0 || !f) return;
    while (fgets(line, sizeof line, f)) {
        const size_t kl = strlen(LWPL_KEY);
        const char *v = line + kl + 1;
        if (strncmp(line, LWPL_KEY "=", kl + 1) == 0 && (v[0] == '0' || v[0] == '1') &&
            (v[1] == 0 || v[1] == '\r' || v[1] == '\n' || v[1] == ' '))
            g_loc_wpreset = v[0] == '1';
    }
    fclose(f);
}

static int wpl_save(void)
{
    const int r = loc_cfg_setkey(LWPL_KEY, g_loc_wpreset ? "1" : "0");
    s_wpl_pending = r == 2;
    return r < 0 ? -1 : 0;
}

/* W897: Verfuegbarkeit der frueheren Kartenknoepfe (die Wege bleiben ohne Knopf: Hangar, Mods > Library, Tests).
 * 1 = der Befehl wuerde etwas tun. */
int wpl_avail(int id)
{
    wchar_t w[1200];
    if (id == ID_LOC_WPRESET || id == ID_LOC_WPAPPLY) return wpl_table_ok();
    if (id == ID_LOC_WPUNDO) {
        wpl_hdd(w, 1200);
        return lwpl_undo_find(w, NULL, 0);
    }
    if (id == ID_LOC_WPDEFAULT) return wpx_table_path(w, 1200); /* eigene Konfiguration aktiv -> Standard waehlbar */
    return 1;
}

/* W897 HANGAR: Schalter "Use for new pilots" setzen (Zeile "New pilots" im Hangar). 0 = ok (auch vorgemerkt). */
int wpl_set_on(int on)
{
    g_loc_wpreset = on ? 1 : 0;
    return wpl_save();
}

/* nach dem Speichern der LoC-Datei (lnet_mission_flush): vorgemerkten Wert nachtragen */
void wpl_flush(void)
{
    if (s_wpl_pending) wpl_save();
    wpx_flush();        /* W892: loc_wpreset_file */
    hangar_cfg_flush(); /* W897 2b: loc_wpreset_colors[_file] */
}

void wpl_sync_ui(void)
{
    const int ok = wpl_table_ok();
    wchar_t hdd[1200];
    int undo;
    wpl_hdd(hdd, 1200);
    undo = lwpl_undo_find(hdd, NULL, 0);
    if (ctl(ID_LOC_WPRESET)) {
        if (ui_checked(ID_LOC_WPRESET) != (ok && g_loc_wpreset)) ui_set_checked(ID_LOC_WPRESET, ok && g_loc_wpreset);
        if (!IsWindowEnabled(ctl(ID_LOC_WPRESET)) != !ok) EnableWindow(ctl(ID_LOC_WPRESET), ok ? TRUE : FALSE);
    }
    if (ctl(ID_LOC_WPAPPLY) && !IsWindowEnabled(ctl(ID_LOC_WPAPPLY)) != !ok)
        EnableWindow(ctl(ID_LOC_WPAPPLY), ok ? TRUE : FALSE);
    if (ctl(ID_LOC_WPUNDO) && !IsWindowEnabled(ctl(ID_LOC_WPUNDO)) != !undo)
        EnableWindow(ctl(ID_LOC_WPUNDO), undo ? TRUE : FALSE);
    wpx_sync_ui(); /* W892 */
}

/* Kartentext: aktive Konfiguration (Name, Autor, Saetze) + Nennung, ohne Tabelle der Hinweis (W892) */
const char *wpl_card_text(char *buf, size_t cap)
{
    return wpx_card_text(buf, cap);
}

static void wpl_apply_click(void)
{
    static lwp_entry e[LWPL_MAXE];
    static lwj_doc_t act;
    wchar_t tp[1200], hdd[1200], bk[MAX_PATH + 100];
    char q[2400], err[160], bk8[1200], hdd8[1200], prev[1200];
    lwpl_res r;
    int ne, bad, rc;
    if (wpl_running()) {
        set_status_k(LT("gui.wpl_running"), 2);
        return;
    }
    wpl_table_path(tp, 1200);
    ne = lwpl_table_load(tp, e, LWPL_MAXE, &bad);
    if (ne <= 0) {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.wpl_missing"), LOC_WPRESET_TABLE_REL);
        set_status_k(q, 2);
        return;
    }
    wpl_hdd(hdd, 1200);
    w_to_u8(hdd, hdd8, sizeof hdd8);
    if (wpx_active(&act) < 0) strcpy_s(act.name, sizeof act.name, "-");
    _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.wpl_apply_q"), act.name, hdd8);
    if (!wpl_confirm(q)) return;
    if (wpl_running()) { /* Spiel waehrend der Rueckfrage gestartet */
        set_status_k(LT("gui.wpl_running"), 2);
        return;
    }
    wpx_key_value(prev, sizeof prev);
    rc = lwpl_apply(hdd, e, ne, bk, MAX_PATH + 100, &r, err, sizeof err);
    if (rc == 0) wpx_keep_prev(bk, prev); /* W892: Undo stellt auch die aktive Konfiguration wieder her (hier gleich) */
    w_to_u8(bk, bk8, sizeof bk8);
    if (rc == 0) {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.wpl_done"), r.written, r.set, bk8);
        set_status_k(q, 1);
    } else if (rc == 1) {
        set_status_k(LT(r.files ? "gui.wpl_same" : "gui.wpl_none"), 0);
    } else {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.wpl_fail"), err);
        set_status_k(q, 2);
    }
    wpl_sync_ui();
}

static void wpl_undo_click(void)
{
    wchar_t hdd[1200], bk[MAX_PATH + 100];
    char q[2400], err[160], bk8[1200];
    lwpl_res r;
    int rc;
    if (wpl_running()) {
        set_status_k(LT("gui.wpl_running"), 2);
        return;
    }
    wpl_hdd(hdd, 1200);
    if (!lwpl_undo_find(hdd, bk, MAX_PATH + 100)) {
        set_status_k(LT("gui.wpl_undo_none"), 0);
        wpl_sync_ui();
        return;
    }
    if (!wpl_confirm(LT("gui.wpl_undo_q"))) return;
    rc = lwpl_undo(hdd, bk, MAX_PATH + 100, &r, err, sizeof err);
    if (rc == 0) wpx_undo_after(bk); /* W892: vorher aktive Konfiguration zurueck */
    w_to_u8(bk, bk8, sizeof bk8);
    if (rc == 0 && r.changed == 0) {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.wpl_undo_done"), r.written);
        set_status_k(q, 1);
    } else if (rc == 0) {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.wpl_undo_kept"), r.written, r.changed, bk8);
        set_status_k(q, 0);
    } else if (rc == 1) {
        set_status_k(LT("gui.wpl_undo_none"), 0);
    } else {
        _snprintf_s(q, sizeof q, _TRUNCATE, LT("gui.wpl_fail"), err);
        set_status_k(q, 2);
    }
    wpl_sync_ui();
}

int wpl_command(int id, int code)
{
    if (id == ID_LOC_HANGAR || id == ID_LOC_HANGAR_PLAY) { /* W897: Karte "Hangar"; W914: Knopf auf Spielen */
        if (code == BN_CLICKED) hangar_open(HANGAR_TAB_PILOTS, NULL);
        return 1;
    }
    if (wpx_command(id, code)) return 1; /* W892: Import/Export/Community/Default */
    if (id != ID_LOC_WPRESET && id != ID_LOC_WPAPPLY && id != ID_LOC_WPUNDO) return 0;
    if (code != BN_CLICKED) return 1;
    if (id == ID_LOC_WPRESET) {
        if (!wpl_table_ok()) {
            wpl_sync_ui();
            return 1;
        }
        g_loc_wpreset = !g_loc_wpreset;
        if (wpl_save() < 0) set_status_k(LT("gui.loc_save_err"), 2);
        wpl_sync_ui();
    } else if (id == ID_LOC_WPAPPLY) {
        wpl_apply_click();
    } else {
        wpl_undo_click();
    }
    return 1;
}

int wpl_visible(int id, int page)
{
    const int x = wpx_visible(id, page); /* W892 */
    if (id == ID_LOC_HANGAR) return g_game == LGAME_LOC && page == P_TOOLS; /* W897 */
    if (x >= 0) return x;
    if (id != ID_LOC_WPRESET && id != ID_LOC_WPAPPLY && id != ID_LOC_WPUNDO) return -1;
    return g_game == LGAME_LOC && page == P_TOOLS;
}

/* dritte Werkzeug-Karte (Index WPL_CARD in kTools, launcher_gui_iface.c). W897: die Karte "VT configuration" (W873/W892:
 * Apply now, Undo, Use for new pilots, Import/Export, Create VT pack, Mod manager, Community default) ist im Hangar
 * aufgegangen; hier bleibt nur "Open Hangar...". Die Befehle (ID_LOC_WP*) bleiben als Wege ohne Knopf (Hangar, Tests). */
void wpl_build(HWND w)
{
    const int y = TL_CARD_Y(WPL_CARD);
    mk(w, K_ACCENT, ID_LOC_HANGAR, P_TOOLS, CX0 + CW - 18 - 160, y + 40, 160, 32, LT("gui.hg_open"), 0);
    hangar_init();
    wpl_load();
    wpl_sync_ui();
}

/* Sprachwechsel */
void wpl_relabel(void)
{
    if (ctl(ID_LOC_HANGAR)) ui_settext(ctl(ID_LOC_HANGAR), LT("gui.hg_open")); /* W897 */
    if (ctl(ID_LOC_WPAPPLY)) ui_settext(ctl(ID_LOC_WPAPPLY), LT("gui.wpl_apply"));
    if (ctl(ID_LOC_WPUNDO)) ui_settext(ctl(ID_LOC_WPUNDO), LT("gui.wpl_undo"));
    if (ctl(ID_LOC_WPRESET)) ui_settext(ctl(ID_LOC_WPRESET), LT("gui.wpl_toggle"));
    wpx_relabel(); /* W892 */
}
